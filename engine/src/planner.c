#include "planner.h"
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------- modelo de custos
 * Unidade: "leitura de uma pagina sequencial" = 1.
 * Tudo isto e deliberadamente simples, para o resultado ser facil de explicar. */
#define ROWS_PER_PAGE 100.0
#define CPU_TUPLE     0.01    /* avaliar um filtro numa linha */
#define HASH_TUPLE    0.02    /* inserir/pesquisar uma linha numa hash table */
#define INDEX_HEIGHT  3.0     /* descer a B-Tree */
#define INDEX_TUPLE   0.5     /* ler uma linha via indice (acesso aleatorio) */
#define LOOKUP_COST   1.5     /* uma pesquisa por indice dentro de um Nested Loop */
#define SORT_FACTOR   0.001   /* custo de ordenar: n * log2(n) * factor */
#define DEFAULT_SEL   0.33    /* seletividade quando nao ha estatisticas */
#define MAX_TBL       (SQL_MAX_JOINS + 1)
#define MAX_CONJ      64
#define PERM_LIMIT    5       /* acima disto nao se testam todas as ordens de JOIN */

/* ------------------------------------------------------------- catalogo */

static void add_table(Catalog *c, const char *name, long nrows, int ncols, const ColStat *cols) {
    TableStat *t = &c->tables[c->ntables++];
    t->name = name; t->nrows = nrows; t->ncols = ncols;
    memcpy(t->cols, cols, (size_t)ncols * sizeof *cols);
}

void catalog_demo(Catalog *c) {
    memset(c, 0, sizeof *c);
    add_table(c, "users", 10000, 5, (ColStat[]){
        {"id", 10000, 1, 1, 10000, 1}, {"name", 9000, 0, 0, 0, 0}, {"age", 80, 1, 18, 90, 0},
        {"city", 50, 0, 0, 0, 0}, {"email", 10000, 0, 0, 0, 0}});
    add_table(c, "orders", 50000, 5, (ColStat[]){
        {"id", 50000, 1, 1, 50000, 1}, {"user_id", 10000, 0, 0, 0, 0}, {"total", 5000, 1, 1, 1000, 0},
        {"status", 4, 0, 0, 0, 0}, {"created_at", 3000, 0, 0, 0, 0}});
    add_table(c, "products", 2000, 4, (ColStat[]){
        {"id", 2000, 1, 1, 2000, 1}, {"name", 2000, 0, 0, 0, 0}, {"category_id", 40, 0, 0, 0, 0},
        {"price", 500, 1, 1, 500, 0}});
    add_table(c, "categories", 40, 2, (ColStat[]){{"id", 40, 1, 1, 40, 1}, {"name", 40, 0, 0, 0, 0}});
}

const TableStat *catalog_find(const Catalog *c, const char *table) {
    for (int i = 0; i < c->ntables; i++) if (strcmp(c->tables[i].name, table) == 0) return &c->tables[i];
    return NULL;
}

static int col_index(const TableStat *t, const char *name) {
    for (int i = 0; i < t->ncols; i++) if (strcmp(t->cols[i].name, name) == 0) return i;
    return -1;
}

int catalog_set_index(Catalog *c, const char *spec, int on) {
    char tbl[64], col[64];
    if (sscanf(spec, "%63[^.].%63s", tbl, col) != 2) return 0;
    for (int i = 0; i < c->ntables; i++) {
        if (strcmp(c->tables[i].name, tbl)) continue;
        int j = col_index(&c->tables[i], col);
        if (j < 0) return 0;
        c->tables[i].cols[j].indexed = on;
        return 1;
    }
    return 0;
}

void catalog_to_json(const Catalog *c, FILE *out) {
    fputs("{\"tables\":[", out);
    for (int i = 0; i < c->ntables; i++) {
        const TableStat *t = &c->tables[i];
        fprintf(out, "%s{\"name\":\"%s\",\"rows\":%ld,\"columns\":[", i ? "," : "", t->name, t->nrows);
        for (int j = 0; j < t->ncols; j++)
            fprintf(out, "%s{\"name\":\"%s\",\"distinct\":%.0f,\"indexed\":%s}", j ? "," : "", t->cols[j].name,
                    t->cols[j].ndistinct, t->cols[j].indexed ? "true" : "false");
        fputs("]}", out);
    }
    fputs("]}", out);
}

/* ------------------------------------------------------------- contexto */

typedef struct { const TableStat *ts; const char *alias; } QT;

typedef struct {
    const SqlExpr *e;
    unsigned mask;          /* tabelas referenciadas (1 bit por tabela da query) */
    int equi;               /* a.x = b.y entre tabelas diferentes */
    int lt, lc, rt, rc;
    double sel;
} Conj;

typedef struct {
    const Catalog *cat;
    int use_idx;
    SqlArena *a;
    QT t[MAX_TBL]; int n;
    Conj cj[MAX_CONJ]; int ncj;
    jmp_buf jb;
    char *err; size_t errsz;
} Ctx;

static void pfail(Ctx *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->err, c->errsz, fmt, ap);
    va_end(ap);
    longjmp(c->jb, 1);
}

static void resolve(Ctx *c, const SqlExpr *e, int *ti, int *ci) {
    if (e->table) {
        for (int i = 0; i < c->n; i++) {
            if (strcmp(c->t[i].alias, e->table)) continue;
            int j = col_index(c->t[i].ts, e->name);
            if (j < 0) pfail(c, "a tabela '%s' nao tem a coluna '%s'", c->t[i].ts->name, e->name);
            *ti = i; *ci = j;
            return;
        }
        pfail(c, "tabela ou alias desconhecido '%s'", e->table);
    }
    int found = 0;
    for (int i = 0; i < c->n; i++) {
        int j = col_index(c->t[i].ts, e->name);
        if (j >= 0) { *ti = i; *ci = j; found++; }
    }
    if (!found) pfail(c, "coluna desconhecida '%s'", e->name);
    if (found > 1) pfail(c, "coluna ambigua '%s' (existe em varias tabelas, usa tabela.coluna)", e->name);
}

static unsigned mask_of(Ctx *c, const SqlExpr *e) {
    if (!e) return 0;
    switch (e->kind) {
    case EX_COL: { if (strcmp(e->name, "*") == 0) return 0; int ti, ci; resolve(c, e, &ti, &ci); return 1u << ti; }
    case EX_BIN: return mask_of(c, e->l) | mask_of(c, e->r);
    case EX_NOT: return mask_of(c, e->l);
    default: return 0;
    }
}

static int is_lit(const SqlExpr *e) { return e->kind == EX_NUM || e->kind == EX_STR; }
static int is_cmp(SqlBinOp op) { return op != OP_AND && op != OP_OR; }

/* coluna <op> literal (ou literal <op> coluna, com o operador invertido) */
typedef struct { int ok, ti, ci; SqlBinOp op; const SqlExpr *lit; } ColLit;

static ColLit col_lit(Ctx *c, const SqlExpr *e) {
    ColLit r = {0};
    if (e->kind != EX_BIN || !is_cmp(e->op)) return r;
    const SqlExpr *col = NULL, *lit = NULL;
    SqlBinOp op = e->op;
    if (e->l->kind == EX_COL && is_lit(e->r)) { col = e->l; lit = e->r; }
    else if (e->r->kind == EX_COL && is_lit(e->l)) {
        col = e->r; lit = e->l;
        if (op == OP_LT) op = OP_GT; else if (op == OP_GT) op = OP_LT;
        else if (op == OP_LE) op = OP_GE; else if (op == OP_GE) op = OP_LE;
    } else return r;
    resolve(c, col, &r.ti, &r.ci);
    r.ok = 1; r.op = op; r.lit = lit;
    return r;
}

static double clampd(double x) { return x < 0.0001 ? 0.0001 : x > 1 ? 1 : x; }

/* ------------------------------------------------------- seletividade */

static double sel_expr(Ctx *c, const SqlExpr *e) {
    switch (e->kind) {
    case EX_NOT: return clampd(1 - sel_expr(c, e->l));
    case EX_BIN: {
        if (e->op == OP_AND) return clampd(sel_expr(c, e->l) * sel_expr(c, e->r));
        if (e->op == OP_OR) { double a = sel_expr(c, e->l), b = sel_expr(c, e->r); return clampd(a + b - a * b); }
        ColLit cl = col_lit(c, e);
        if (cl.ok) {
            const ColStat *cs = &c->t[cl.ti].ts->cols[cl.ci];
            double nd = cs->ndistinct < 1 ? 1 : cs->ndistinct;
            if (cl.op == OP_EQ) return clampd(1 / nd);
            if (cl.op == OP_NE) return clampd(1 - 1 / nd);
            if (cs->has_range && cl.lit->kind == EX_NUM && cs->max > cs->min) {
                double v = cl.lit->num, span = cs->max - cs->min;
                double f = (cl.op == OP_LT || cl.op == OP_LE) ? (v - cs->min) / span : (cs->max - v) / span;
                return clampd(f);
            }
            return DEFAULT_SEL;
        }
        if (e->l->kind == EX_COL && e->r->kind == EX_COL && e->op == OP_EQ) {
            int t1, c1, t2, c2;
            resolve(c, e->l, &t1, &c1); resolve(c, e->r, &t2, &c2);
            double n1 = c->t[t1].ts->cols[c1].ndistinct, n2 = c->t[t2].ts->cols[c2].ndistinct;
            return clampd(1 / (n1 > n2 ? n1 : n2));
        }
        if (e->l->kind == EX_NUM && e->r->kind == EX_NUM) {      /* literal contra literal: avalia-se */
            double a = e->l->num, b = e->r->num;
            int t = e->op == OP_EQ ? a == b : e->op == OP_NE ? a != b : e->op == OP_LT ? a < b
                  : e->op == OP_LE ? a <= b : e->op == OP_GT ? a > b : a >= b;
            return t ? 1 : 0.0001;
        }
        return e->op == OP_EQ ? 0.1 : DEFAULT_SEL;
    }
    default: return 0.5;
    }
}

static void flatten(Ctx *c, const SqlExpr *e) {
    if (!e) return;
    if (e->kind == EX_BIN && e->op == OP_AND) { flatten(c, e->l); flatten(c, e->r); return; }
    if (c->ncj >= MAX_CONJ) pfail(c, "condicoes a mais (max %d)", MAX_CONJ);
    Conj *j = &c->cj[c->ncj++];
    j->e = e;
    j->mask = mask_of(c, e);
    if (e->kind == EX_BIN && e->op == OP_EQ && e->l->kind == EX_COL && e->r->kind == EX_COL) {
        resolve(c, e->l, &j->lt, &j->lc); resolve(c, e->r, &j->rt, &j->rc);
        j->equi = j->lt != j->rt;
    }
    j->sel = sel_expr(c, e);
}

/* ------------------------------------------------------------- nos */

static PlanNode *mkn(Ctx *c, PlanKind k, double cost, double rows, const char *fmt, ...) {
    PlanNode *n = sql_arena_alloc(c->a, sizeof *n);
    n->kind = k; n->cost = cost; n->rows = rows < 1 ? 1 : rows;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(n->detail, sizeof n->detail, fmt, ap);
    va_end(ap);
    return n;
}

static PlanNode *with(PlanNode *n, PlanNode *a, PlanNode *b) {
    n->kid[0] = a; n->kid[1] = b; n->nkids = b ? 2 : a ? 1 : 0;
    return n;
}

static void conj_text(const Conj *j, char *buf, size_t n) {
    char t[128];
    sql_expr_str(j->e, t, sizeof t);
    if (j->e->kind == EX_BIN && j->e->op == OP_OR) snprintf(buf, n, "(%s)", t);
    else snprintf(buf, n, "%s", t);
}

static PlanNode *filter_over(Ctx *c, PlanNode *child, const int *idx, int cnt, double out_rows) {
    char d[160] = "", t[140];
    for (int i = 0; i < cnt; i++) {
        conj_text(&c->cj[idx[i]], t, sizeof t);
        if (i) strncat(d, " AND ", sizeof d - strlen(d) - 1);
        strncat(d, t, sizeof d - strlen(d) - 1);
    }
    return with(mkn(c, PL_FILTER, child->cost + child->rows * CPU_TUPLE, out_rows, "%s", d), child, NULL);
}

/* ------------------------------------------------- acesso a uma tabela */

typedef struct { PlanNode *plan; double out_rows, localsel; } Base;

static Base base_plan(Ctx *c, int ti) {
    const TableStat *ts = c->t[ti].ts;
    int loc[MAX_CONJ], nl = 0;
    double sel = 1;
    for (int j = 0; j < c->ncj; j++)
        if (c->cj[j].mask == (1u << ti)) { loc[nl++] = j; sel *= c->cj[j].sel; }
    sel = clampd(sel);
    double nrows = (double)ts->nrows, out = nrows * sel;

    double pages = ceil(nrows / ROWS_PER_PAGE);
    PlanNode *seq = mkn(c, PL_SEQ_SCAN, pages < 1 ? 1 : pages, nrows,
                        strcmp(c->t[ti].alias, ts->name) ? "%s %s" : "%s", ts->name, c->t[ti].alias);
    seq->rows = nrows;                                   /* nao arredondar para cima */
    PlanNode *best = nl ? filter_over(c, seq, loc, nl, out) : seq;

    if (c->use_idx) {
        for (int k = 0; k < nl; k++) {
            ColLit cl = col_lit(c, c->cj[loc[k]].e);
            if (!cl.ok || cl.op == OP_NE || !ts->cols[cl.ci].indexed) continue;
            double matched = nrows * c->cj[loc[k]].sel;
            if (matched < 1) matched = 1;
            double cost = INDEX_HEIGHT + matched * INDEX_TUPLE;
            if (cost >= best->cost) continue;
            char t[128];
            sql_expr_str(c->cj[loc[k]].e, t, sizeof t);
            PlanNode *ix = mkn(c, PL_INDEX_SCAN, cost, matched, "%s(%s): %s", ts->name, ts->cols[cl.ci].name, t);
            int rest[MAX_CONJ], nr = 0;
            for (int m = 0; m < nl; m++) if (m != k) rest[nr++] = loc[m];
            best = nr ? filter_over(c, ix, rest, nr, out) : ix;
        }
    }
    Base b = {best, out < 1 ? 1 : out, sel};
    return b;
}

/* ------------------------------------------------------------- joins */

static PlanNode *build_joins(Ctx *c, const Base *base, const int *perm) {
    PlanNode *cur = base[perm[0]].plan;
    unsigned mask = 1u << perm[0];
    unsigned long long applied = 0;

    for (int k = 1; k < c->n; k++) {
        int ti = perm[k];
        unsigned nb = 1u << ti;
        int key = -1, extra[MAX_CONJ], ne = 0;
        for (int j = 0; j < c->ncj; j++) {
            const Conj *q = &c->cj[j];
            if ((q->mask & (q->mask - 1)) == 0) continue;      /* filtro local: ja esta no plano base da tabela */
            if ((applied >> j) & 1 || !(q->mask & nb) || (q->mask & ~(mask | nb))) continue;
            if (q->equi && key < 0) key = j; else extra[ne++] = j;
            applied |= 1ull << j;
        }
        const TableStat *rts = c->t[ti].ts;
        const Base *rb = &base[ti];
        double jsel = 1, rcol_nd = 1;
        int rcol = -1;
        char kt[128] = "produto cartesiano";
        if (key >= 0) {
            const Conj *q = &c->cj[key];
            int rc = q->lt == ti ? q->lc : q->rc, lt = q->lt == ti ? q->rt : q->lt, lc = q->lt == ti ? q->rc : q->lc;
            rcol = rc;
            rcol_nd = rts->cols[rc].ndistinct;
            double ln = c->t[lt].ts->cols[lc].ndistinct;
            jsel = 1 / (ln > rcol_nd ? ln : rcol_nd);
            sql_expr_str(q->e, kt, sizeof kt);
        }
        double jr = cur->rows * rb->out_rows * jsel;
        if (jr < 1) jr = 1;

        PlanNode *best = NULL;
        if (key >= 0) {   /* hash join */
            double cost = cur->cost + rb->plan->cost + (cur->rows + rb->plan->rows) * HASH_TUPLE;
            best = with(mkn(c, PL_HASH_JOIN, cost, jr, "%s", kt), cur, rb->plan);
        }
        if (key >= 0 && c->use_idx && rts->cols[rcol].indexed) {   /* nested loop com pesquisa no indice */
            PlanNode *lk = mkn(c, PL_INDEX_LOOKUP, cur->rows * LOOKUP_COST, jr / rb->localsel, "%s(%s) x %.0f pesquisas",
                               rts->name, rts->cols[rcol].name, cur->rows);
            PlanNode *inner = lk;
            if (rb->localsel < 1) {
                int loc[MAX_CONJ], nl = 0;
                for (int j = 0; j < c->ncj; j++) if (c->cj[j].mask == nb) loc[nl++] = j;
                inner = filter_over(c, lk, loc, nl, jr);
            }
            double cost = cur->cost + inner->cost;
            if (!best || cost < best->cost) best = with(mkn(c, PL_NESTED_LOOP, cost, jr, "%s", kt), cur, inner);
        }
        double ncost = cur->cost + cur->rows * rb->plan->cost;     /* nested loop simples */
        if (!best || ncost < best->cost) best = with(mkn(c, PL_NESTED_LOOP, ncost, jr, "%s", kt), cur, rb->plan);

        cur = best;
        mask |= nb;
        if (ne) {
            double s = 1;
            for (int i = 0; i < ne; i++) s *= c->cj[extra[i]].sel;
            cur = filter_over(c, cur, extra, ne, cur->rows * clampd(s));
        }
    }
    int rest[MAX_CONJ], nr = 0;
    double s = 1;
    for (int j = 0; j < c->ncj; j++)
        if (c->cj[j].mask == 0 && c->cj[j].sel < 1) { rest[nr++] = j; s *= c->cj[j].sel; }   /* tautologias nao filtram */
    if (nr) cur = filter_over(c, cur, rest, nr, cur->rows * clampd(s));
    return cur;
}

static void search_orders(Ctx *c, const Base *base, int *perm, int k, PlanNode **best) {
    if (k == c->n) {
        PlanNode *p = build_joins(c, base, perm);
        if (!*best || p->cost < (*best)->cost) *best = p;
        return;
    }
    for (int i = k; i < c->n; i++) {
        int t = perm[k]; perm[k] = perm[i]; perm[i] = t;
        search_orders(c, base, perm, k + 1, best);
        t = perm[k]; perm[k] = perm[i]; perm[i] = t;
    }
}

/* ------------------------------------------------------------- entrada */

static void add_table_ref(Ctx *c, const SqlTableRef *r) {
    const TableStat *ts = catalog_find(c->cat, r->name);
    if (!ts) pfail(c, "tabela desconhecida '%s'", r->name);
    const char *al = r->alias ? r->alias : r->name;
    for (int i = 0; i < c->n; i++)
        if (strcmp(c->t[i].alias, al) == 0) pfail(c, "o nome '%s' aparece duas vezes (usa aliases diferentes)", al);
    c->t[c->n].ts = ts; c->t[c->n].alias = al; c->n++;
}

int plan_select(const Catalog *cat, const SqlSelect *q, int use_indexes, SqlArena *arena,
                PlanNode **out, char *err, size_t errsz) {
    Ctx *c = sql_arena_alloc(arena, sizeof *c);
    c->cat = cat; c->use_idx = use_indexes; c->a = arena; c->err = err; c->errsz = errsz;
    if (errsz) err[0] = '\0';
    if (setjmp(c->jb)) return 0;

    add_table_ref(c, &q->from);
    for (int i = 0; i < q->n_joins; i++) add_table_ref(c, &q->joins[i].table);

    for (int i = 0; i < q->n_items; i++) {
        const SqlSelItem *it = &q->items[i];
        if (it->star && it->star_table) {
            int ok = 0;
            for (int t = 0; t < c->n; t++) if (strcmp(c->t[t].alias, it->star_table) == 0) ok = 1;
            if (!ok) pfail(c, "tabela ou alias desconhecido '%s'", it->star_table);
        } else if (!it->star) mask_of(c, it->expr);
    }
    for (int i = 0; i < q->n_joins; i++) flatten(c, q->joins[i].on);
    flatten(c, q->where);
    for (int i = 0; i < q->n_order; i++) {
        const SqlExpr *e = q->order[i].expr;
        int is_alias = 0;
        if (e->kind == EX_COL && !e->table)
            for (int k = 0; k < q->n_items; k++) if (q->items[k].alias && strcmp(q->items[k].alias, e->name) == 0) is_alias = 1;
        if (!is_alias) mask_of(c, e);
    }

    Base base[MAX_TBL];
    int perm[MAX_TBL];
    for (int i = 0; i < c->n; i++) { base[i] = base_plan(c, i); perm[i] = i; }

    PlanNode *root = NULL;
    if (c->n <= PERM_LIMIT) search_orders(c, base, perm, 0, &root);
    else root = build_joins(c, base, perm);

    if (q->n_order) {
        char d[160] = "", t[64];
        for (int i = 0; i < q->n_order; i++) {
            sql_expr_str(q->order[i].expr, t, sizeof t);
            if (i) strncat(d, ", ", sizeof d - strlen(d) - 1);
            strncat(d, t, sizeof d - strlen(d) - 1);
            if (q->order[i].desc) strncat(d, " DESC", sizeof d - strlen(d) - 1);
        }
        double r = root->rows;
        root = with(mkn(c, PL_SORT, root->cost + r * log2(r < 2 ? 2 : r) * SORT_FACTOR, r, "%s", d), root, NULL);
    }
    if (q->limit >= 0) {
        double r = root->rows < (double)q->limit ? root->rows : (double)q->limit;
        root = with(mkn(c, PL_LIMIT, root->cost, r < 1 && q->limit > 0 ? 1 : r, "%ld", q->limit), root, NULL);
    }
    *out = root;
    return 1;
}

/* ------------------------------------------------------------- saida */

const char *plan_kind_name(PlanKind k) {
    static const char *N[] = {"Seq Scan", "Index Scan", "Filter", "Hash Join", "Nested Loop", "Index Lookup", "Sort", "Limit"};
    return N[k];
}

static void jstr(const char *s, FILE *out) {
    fputc('"', out);
    for (; *s; s++) { if (*s == '"' || *s == '\\') fputc('\\', out); fputc(*s, out); }
    fputc('"', out);
}

void plan_to_json(const PlanNode *n, FILE *out) {
    fprintf(out, "{\"kind\":\"%s\",\"detail\":", plan_kind_name(n->kind));
    jstr(n->detail, out);
    fprintf(out, ",\"cost\":%.2f,\"rows\":%.0f,\"children\":[", n->cost, n->rows);
    for (int i = 0; i < n->nkids; i++) { if (i) fputc(',', out); plan_to_json(n->kid[i], out); }
    fputs("]}", out);
}

static void print_rec(const PlanNode *n, int depth, FILE *out) {
    fprintf(out, "%*s%s%s  %s  (custo=%.2f linhas=%.0f)\n", depth * 4, "", depth ? "-> " : "", plan_kind_name(n->kind),
            n->detail, n->cost, n->rows);
    for (int i = 0; i < n->nkids; i++) print_rec(n->kid[i], depth + 1, out);
}

void plan_print(const PlanNode *n, FILE *out) { print_rec(n, 0, out); }
