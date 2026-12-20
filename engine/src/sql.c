#include "sql.h"
#include <ctype.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ arena */

struct SqlChunk { struct SqlChunk *next; size_t used, cap; char data[]; };

void sql_arena_init(SqlArena *a) { a->head = NULL; }

void sql_arena_free(SqlArena *a) {
    while (a->head) { struct SqlChunk *n = a->head->next; free(a->head); a->head = n; }
}

static void *aalloc(SqlArena *a, size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!a->head || a->head->used + n > a->head->cap) {
        size_t cap = n > 16384 ? n : 16384;
        struct SqlChunk *c = malloc(sizeof *c + cap);
        if (!c) abort();
        c->next = a->head; c->used = 0; c->cap = cap;
        a->head = c;
    }
    void *p = a->head->data + a->head->used;
    a->head->used += n;
    memset(p, 0, n);
    return p;
}

static char *astrndup(SqlArena *a, const char *s, size_t n) {
    char *d = aalloc(a, n + 1);
    memcpy(d, s, n);
    return d;
}

/* ------------------------------------------------------------------ lexer */

typedef enum {
    TK_EOF, TK_IDENT, TK_NUM, TK_STR,
    TK_COMMA, TK_LP, TK_RP, TK_STAR, TK_DOT, TK_SEMI, TK_MINUS,
    TK_EQ, TK_NE, TK_LT, TK_LE, TK_GT, TK_GE,
    TK_SELECT, TK_FROM, TK_WHERE, TK_JOIN, TK_INNER, TK_ON, TK_AND, TK_OR, TK_NOT,
    TK_INSERT, TK_INTO, TK_VALUES, TK_CREATE, TK_TABLE, TK_ORDER, TK_BY, TK_LIMIT,
    TK_AS, TK_PRIMARY, TK_KEY, TK_ASC, TK_DESC, TK_NULL
} Tok;

static const struct { const char *w; Tok t; } KW[] = {
    {"select", TK_SELECT}, {"from", TK_FROM}, {"where", TK_WHERE}, {"join", TK_JOIN},
    {"inner", TK_INNER}, {"on", TK_ON}, {"and", TK_AND}, {"or", TK_OR}, {"not", TK_NOT},
    {"insert", TK_INSERT}, {"into", TK_INTO}, {"values", TK_VALUES}, {"create", TK_CREATE},
    {"table", TK_TABLE}, {"order", TK_ORDER}, {"by", TK_BY}, {"limit", TK_LIMIT}, {"as", TK_AS},
    {"primary", TK_PRIMARY}, {"key", TK_KEY}, {"asc", TK_ASC}, {"desc", TK_DESC}, {"null", TK_NULL},
};

typedef struct {
    SqlArena *a;
    const char *src;
    size_t pos;             /* proximo caractere a ler */
    Tok tok;                /* token atual */
    size_t tpos, tlen;      /* onde o token atual comeca e o seu tamanho */
    const char *text;       /* IDENT (minusculas) ou STR (ja sem aspas) */
    double num;
    int star_ok;            /* aceita t.* (so na lista do SELECT) */
    jmp_buf jb;
    char *err;
    size_t errsz;
} P;

static void fail(P *p, const char *fmt, ...) {
    int line = 1, col = 1;
    for (size_t i = 0; i < p->tpos && p->src[i]; i++) {
        if (p->src[i] == '\n') { line++; col = 1; } else col++;
    }
    int n = snprintf(p->err, p->errsz, "linha %d, coluna %d: ", line, col);
    if (n > 0 && (size_t)n < p->errsz) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(p->err + n, p->errsz - (size_t)n, fmt, ap);
        va_end(ap);
    }
    longjmp(p->jb, 1);
}

static void next(P *p) {
    const char *s = p->src;
    for (;;) {   /* espacos e comentarios -- */
        while (s[p->pos] && isspace((unsigned char)s[p->pos])) p->pos++;
        if (s[p->pos] == '-' && s[p->pos + 1] == '-') { while (s[p->pos] && s[p->pos] != '\n') p->pos++; }
        else break;
    }
    p->tpos = p->pos;
    p->text = NULL;
    char c = s[p->pos];
    if (!c) { p->tok = TK_EOF; p->tlen = 0; return; }

    if (isalpha((unsigned char)c) || c == '_') {
        size_t st = p->pos;
        while (isalnum((unsigned char)s[p->pos]) || s[p->pos] == '_') p->pos++;
        size_t n = p->pos - st;
        char *low = astrndup(p->a, s + st, n);
        for (size_t i = 0; i < n; i++) low[i] = (char)tolower((unsigned char)low[i]);
        p->tlen = n; p->tok = TK_IDENT; p->text = low;
        for (size_t i = 0; i < sizeof KW / sizeof *KW; i++)
            if (strcmp(low, KW[i].w) == 0) { p->tok = KW[i].t; break; }
        return;
    }
    if (isdigit((unsigned char)c)) {
        char *end;
        p->num = strtod(s + p->pos, &end);
        p->tlen = (size_t)(end - (s + p->pos));
        p->pos += p->tlen;
        p->tok = TK_NUM;
        return;
    }
    if (c == '\'') {
        size_t st = ++p->pos, n = 0;
        char *buf = aalloc(p->a, strlen(s + st) + 1);
        for (;;) {
            if (!s[p->pos]) { p->tlen = 1; fail(p, "texto sem fecho (falta a plica ')"); }
            if (s[p->pos] == '\'') {
                if (s[p->pos + 1] == '\'') { buf[n++] = '\''; p->pos += 2; continue; }
                p->pos++;
                break;
            }
            buf[n++] = s[p->pos++];
        }
        p->tlen = p->pos - p->tpos; p->tok = TK_STR; p->text = buf;
        return;
    }
    p->pos++; p->tlen = 1;
    switch (c) {
    case ',': p->tok = TK_COMMA; return;
    case '(': p->tok = TK_LP; return;
    case ')': p->tok = TK_RP; return;
    case '*': p->tok = TK_STAR; return;
    case '.': p->tok = TK_DOT; return;
    case ';': p->tok = TK_SEMI; return;
    case '-': p->tok = TK_MINUS; return;
    case '=': p->tok = TK_EQ; return;
    case '<':
        if (s[p->pos] == '=') { p->pos++; p->tlen = 2; p->tok = TK_LE; }
        else if (s[p->pos] == '>') { p->pos++; p->tlen = 2; p->tok = TK_NE; }
        else p->tok = TK_LT;
        return;
    case '>':
        if (s[p->pos] == '=') { p->pos++; p->tlen = 2; p->tok = TK_GE; } else p->tok = TK_GT;
        return;
    case '!':
        if (s[p->pos] == '=') { p->pos++; p->tlen = 2; p->tok = TK_NE; return; }
        /* fallthrough */
    default:
        fail(p, "caractere inesperado '%c'", c);
    }
}

static void describe(P *p, char *buf, size_t n) {
    if (p->tok == TK_EOF) snprintf(buf, n, "o fim da query");
    else snprintf(buf, n, "'%.*s'", (int)p->tlen, p->src + p->tpos);
}

static void expect(P *p, Tok t, const char *what) {
    if (p->tok != t) {
        char got[96];
        describe(p, got, sizeof got);
        fail(p, "esperava %s mas encontrei %s", what, got);
    }
    next(p);
}

static const char *expect_ident(P *p, const char *what) {
    if (p->tok != TK_IDENT) {
        char got[96];
        describe(p, got, sizeof got);
        fail(p, "esperava %s mas encontrei %s", what, got);
    }
    const char *t = p->text;
    next(p);
    return t;
}

/* ----------------------------------------------------------------- parser */

static SqlExpr *mk(P *p, SqlExprKind k) {
    SqlExpr *e = aalloc(p->a, sizeof *e);
    e->kind = k;
    return e;
}

static SqlExpr *parse_or(P *p);

static SqlExpr *parse_primary(P *p) {
    SqlExpr *e;
    switch (p->tok) {
    case TK_NUM: e = mk(p, EX_NUM); e->num = p->num; next(p); return e;
    case TK_MINUS:
        next(p);
        if (p->tok != TK_NUM) fail(p, "esperava um numero depois de '-'");
        e = mk(p, EX_NUM); e->num = -p->num; next(p); return e;
    case TK_STR: e = mk(p, EX_STR); e->str = p->text; next(p); return e;
    case TK_NULL: e = mk(p, EX_NULL); next(p); return e;
    case TK_IDENT: {
        e = mk(p, EX_COL);
        const char *first = p->text;
        next(p);
        if (p->tok == TK_DOT) {
            next(p);
            e->table = first;
            if (p->tok == TK_STAR && p->star_ok) { e->name = "*"; next(p); }
            else e->name = expect_ident(p, "o nome de uma coluna");
        } else e->name = first;
        return e;
    }
    case TK_LP:
        next(p);
        e = parse_or(p);
        expect(p, TK_RP, "')'");
        return e;
    default: {
        char got[96];
        describe(p, got, sizeof got);
        fail(p, "esperava um valor ou uma coluna mas encontrei %s", got);
    }
    }
    return NULL;
}

static int is_cmp(Tok t, SqlBinOp *op) {
    switch (t) {
    case TK_EQ: *op = OP_EQ; return 1;
    case TK_NE: *op = OP_NE; return 1;
    case TK_LT: *op = OP_LT; return 1;
    case TK_LE: *op = OP_LE; return 1;
    case TK_GT: *op = OP_GT; return 1;
    case TK_GE: *op = OP_GE; return 1;
    default: return 0;
    }
}

static SqlExpr *parse_cmp(P *p) {
    SqlExpr *l = parse_primary(p);
    SqlBinOp op;
    if (is_cmp(p->tok, &op)) {
        next(p);
        SqlExpr *e = mk(p, EX_BIN);
        e->op = op; e->l = l; e->r = parse_primary(p);
        return e;
    }
    return l;
}

static SqlExpr *parse_not(P *p) {
    if (p->tok == TK_NOT) {
        next(p);
        SqlExpr *e = mk(p, EX_NOT);
        e->l = parse_not(p);
        return e;
    }
    return parse_cmp(p);
}

static SqlExpr *parse_and(P *p) {
    SqlExpr *l = parse_not(p);
    while (p->tok == TK_AND) {
        next(p);
        SqlExpr *e = mk(p, EX_BIN);
        e->op = OP_AND; e->l = l; e->r = parse_not(p);
        l = e;
    }
    return l;
}

static SqlExpr *parse_or(P *p) {
    SqlExpr *l = parse_and(p);
    while (p->tok == TK_OR) {
        next(p);
        SqlExpr *e = mk(p, EX_BIN);
        e->op = OP_OR; e->l = l; e->r = parse_and(p);
        l = e;
    }
    return l;
}

static SqlTableRef parse_table_ref(P *p) {
    SqlTableRef t = {0};
    t.name = expect_ident(p, "o nome de uma tabela");
    if (p->tok == TK_AS) { next(p); t.alias = expect_ident(p, "um alias"); }
    else if (p->tok == TK_IDENT) { t.alias = p->text; next(p); }
    return t;
}

static void parse_select(P *p, SqlSelect *s) {
    s->limit = -1;
    next(p);                                   /* SELECT */
    p->star_ok = 1;
    do {
        if (s->n_items) next(p);               /* ',' */
        if (s->n_items >= SQL_MAX_ITEMS) fail(p, "demasiadas colunas no SELECT (max %d)", SQL_MAX_ITEMS);
        SqlSelItem *it = &s->items[s->n_items++];
        if (p->tok == TK_STAR) { it->star = 1; next(p); continue; }
        it->expr = parse_or(p);
        if (it->expr->kind == EX_COL && strcmp(it->expr->name, "*") == 0) {
            it->star = 1; it->star_table = it->expr->table; it->expr = NULL; continue;
        }
        if (p->tok == TK_AS) { next(p); it->alias = expect_ident(p, "um alias"); }
        else if (p->tok == TK_IDENT) { it->alias = p->text; next(p); }
    } while (p->tok == TK_COMMA);
    p->star_ok = 0;

    expect(p, TK_FROM, "FROM");
    s->from = parse_table_ref(p);

    while (p->tok == TK_JOIN || p->tok == TK_INNER) {
        if (s->n_joins >= SQL_MAX_JOINS) fail(p, "demasiados JOINs (max %d)", SQL_MAX_JOINS);
        if (p->tok == TK_INNER) next(p);
        expect(p, TK_JOIN, "JOIN");
        SqlJoin *j = &s->joins[s->n_joins++];
        j->table = parse_table_ref(p);
        expect(p, TK_ON, "ON");
        j->on = parse_or(p);
    }
    if (p->tok == TK_WHERE) { next(p); s->where = parse_or(p); }
    if (p->tok == TK_ORDER) {
        next(p);
        expect(p, TK_BY, "BY");
        do {
            if (s->n_order) next(p);
            if (s->n_order >= SQL_MAX_ORDER) fail(p, "demasiados criterios no ORDER BY (max %d)", SQL_MAX_ORDER);
            SqlOrder *o = &s->order[s->n_order++];
            o->expr = parse_primary(p);
            if (p->tok == TK_DESC) { o->desc = 1; next(p); }
            else if (p->tok == TK_ASC) next(p);
        } while (p->tok == TK_COMMA);
    }
    if (p->tok == TK_LIMIT) {
        next(p);
        if (p->tok != TK_NUM || p->num < 0 || p->num != (double)(long)p->num) fail(p, "LIMIT precisa de um inteiro nao negativo");
        s->limit = (long)p->num;
        next(p);
    }
}

static void parse_create(P *p, SqlCreate *c) {
    next(p);                                   /* CREATE */
    expect(p, TK_TABLE, "TABLE");
    c->table = expect_ident(p, "o nome da tabela");
    expect(p, TK_LP, "'('");
    do {
        if (c->n_cols) next(p);
        if (c->n_cols >= SQL_MAX_COLS) fail(p, "demasiadas colunas (max %d)", SQL_MAX_COLS);
        SqlColDef *d = &c->cols[c->n_cols++];
        d->name = expect_ident(p, "o nome de uma coluna");
        d->type = expect_ident(p, "o tipo da coluna");
        if (p->tok == TK_LP) {                 /* varchar(255), decimal(10,2): tamanho ignorado */
            next(p);
            expect(p, TK_NUM, "um numero");
            if (p->tok == TK_COMMA) { next(p); expect(p, TK_NUM, "um numero"); }
            expect(p, TK_RP, "')'");
        }
        for (;;) {
            if (p->tok == TK_PRIMARY) { next(p); expect(p, TK_KEY, "KEY"); d->primary_key = 1; }
            else if (p->tok == TK_NOT) { next(p); expect(p, TK_NULL, "NULL"); d->not_null = 1; }
            else break;
        }
    } while (p->tok == TK_COMMA);
    expect(p, TK_RP, "')'");
}

static SqlExpr *parse_literal(P *p) {
    if (p->tok == TK_NUM || p->tok == TK_MINUS || p->tok == TK_STR || p->tok == TK_NULL) return parse_primary(p);
    char got[96];
    describe(p, got, sizeof got);
    fail(p, "esperava um valor (numero, texto ou NULL) mas encontrei %s", got);
    return NULL;
}

static void parse_insert(P *p, SqlInsert *ins) {
    next(p);                                   /* INSERT */
    expect(p, TK_INTO, "INTO");
    ins->table = expect_ident(p, "o nome da tabela");
    if (p->tok == TK_LP) {
        next(p);
        do {
            if (ins->n_cols) next(p);
            if (ins->n_cols >= SQL_MAX_COLS) fail(p, "demasiadas colunas (max %d)", SQL_MAX_COLS);
            ins->cols[ins->n_cols++] = expect_ident(p, "o nome de uma coluna");
        } while (p->tok == TK_COMMA);
        expect(p, TK_RP, "')'");
    }
    expect(p, TK_VALUES, "VALUES");
    do {
        if (ins->n_rows) next(p);
        if (ins->n_rows >= SQL_MAX_ROWS) fail(p, "demasiadas linhas num INSERT (max %d)", SQL_MAX_ROWS);
        int r = ins->n_rows++, n = 0;
        expect(p, TK_LP, "'('");
        do {
            if (n) next(p);
            if (n >= SQL_MAX_COLS) fail(p, "demasiados valores (max %d)", SQL_MAX_COLS);
            ins->rows[r][n++] = parse_literal(p);
        } while (p->tok == TK_COMMA);
        expect(p, TK_RP, "')'");
        ins->row_len[r] = n;
        if (ins->n_cols && n != ins->n_cols) fail(p, "a linha tem %d valores mas foram indicadas %d colunas", n, ins->n_cols);
    } while (p->tok == TK_COMMA);
}

int sql_parse(const char *src, SqlArena *arena, SqlStmt **out, char *err, size_t errsz) {
    P p;
    memset(&p, 0, sizeof p);
    p.a = arena; p.src = src; p.err = err; p.errsz = errsz;
    if (errsz) err[0] = '\0';
    SqlStmt *st = aalloc(arena, sizeof *st);
    if (setjmp(p.jb)) return 0;
    next(&p);
    switch (p.tok) {
    case TK_SELECT: st->kind = ST_SELECT; parse_select(&p, &st->u.select); break;
    case TK_INSERT: st->kind = ST_INSERT; parse_insert(&p, &st->u.insert); break;
    case TK_CREATE: st->kind = ST_CREATE; parse_create(&p, &st->u.create); break;
    case TK_EOF: fail(&p, "a query esta vazia"); break;
    default: {
        char got[96];
        describe(&p, got, sizeof got);
        fail(&p, "esperava SELECT, INSERT ou CREATE mas encontrei %s", got);
    }
    }
    if (p.tok == TK_SEMI) next(&p);
    if (p.tok != TK_EOF) {
        char got[96];
        describe(&p, got, sizeof got);
        fail(&p, "texto inesperado depois do fim da instrucao: %s", got);
    }
    *out = st;
    return 1;
}

/* ---------------------------------------------------------------- output */

static const char *OPS[] = {"AND", "OR", "=", "<>", "<", "<=", ">", ">="};
static int prec(const SqlExpr *e) {
    if (e->kind != EX_BIN) return 9;
    return e->op == OP_OR ? 1 : e->op == OP_AND ? 2 : 3;
}

static void print_num(double v, FILE *out) {
    if (v == (double)(long long)v) fprintf(out, "%lld", (long long)v);
    else fprintf(out, "%g", v);
}

/* Destino de escrita: um FILE ou um buffer de texto. */
typedef struct { FILE *f; char *b; size_t n, len; } Sink;

static void put(Sink *k, const char *t) {
    if (k->f) { fputs(t, k->f); return; }
    for (; *t && k->len + 1 < k->n; t++) k->b[k->len++] = *t;
    k->b[k->len] = '\0';
}

static void print_e(const SqlExpr *e, int parent, Sink *k) {
    char tmp[64];
    switch (e->kind) {
    case EX_COL:
        if (e->table) { put(k, e->table); put(k, "."); }
        put(k, e->name);
        break;
    case EX_NUM:
        if (e->num == (double)(long long)e->num) snprintf(tmp, sizeof tmp, "%lld", (long long)e->num);
        else snprintf(tmp, sizeof tmp, "%g", e->num);
        put(k, tmp);
        break;
    case EX_NULL: put(k, "NULL"); break;
    case EX_STR:
        put(k, "'");
        for (const char *c = e->str; *c; c++) { tmp[0] = *c; tmp[1] = 0; if (*c == '\'') put(k, "'"); put(k, tmp); }
        put(k, "'");
        break;
    case EX_NOT:
        put(k, "NOT ");
        print_e(e->l, 3, k);
        break;
    case EX_BIN: {
        int pr = prec(e), paren = pr < parent;
        if (paren) put(k, "(");
        print_e(e->l, pr, k);
        put(k, " "); put(k, OPS[e->op]); put(k, " ");
        print_e(e->r, pr + 1, k);
        if (paren) put(k, ")");
        break;
    }
    }
}

void sql_expr_print(const SqlExpr *e, FILE *out) { Sink k = {out, NULL, 0, 0}; print_e(e, 0, &k); }

void sql_expr_str(const SqlExpr *e, char *buf, size_t n) {
    if (!n) return;
    buf[0] = '\0';
    Sink k = {NULL, buf, n, 0};
    print_e(e, 0, &k);
}

void *sql_arena_alloc(SqlArena *a, size_t n) { return aalloc(a, n); }

static void js(const char *s, FILE *out) {
    if (!s) { fputs("null", out); return; }
    fputc('"', out);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { fputc('\\', out); fputc(c, out); }
        else if (c == '\n') fputs("\\n", out);
        else if (c < 0x20) fprintf(out, "\\u%04x", c);
        else fputc(c, out);
    }
    fputc('"', out);
}

static void je(const SqlExpr *e, FILE *out) {
    if (!e) { fputs("null", out); return; }
    switch (e->kind) {
    case EX_COL: fputs("{\"type\":\"col\",\"table\":", out); js(e->table, out); fputs(",\"name\":", out); js(e->name, out); fputc('}', out); break;
    case EX_NUM: fputs("{\"type\":\"num\",\"value\":", out); print_num(e->num, out); fputc('}', out); break;
    case EX_STR: fputs("{\"type\":\"str\",\"value\":", out); js(e->str, out); fputc('}', out); break;
    case EX_NULL: fputs("{\"type\":\"null\"}", out); break;
    case EX_NOT: fputs("{\"type\":\"not\",\"expr\":", out); je(e->l, out); fputc('}', out); break;
    case EX_BIN:
        fprintf(out, "{\"type\":\"bin\",\"op\":\"%s\",\"left\":", OPS[e->op]);
        je(e->l, out); fputs(",\"right\":", out); je(e->r, out); fputc('}', out);
        break;
    }
}

static void jt(const SqlTableRef *t, FILE *out) {
    fputs("{\"name\":", out); js(t->name, out); fputs(",\"alias\":", out); js(t->alias, out); fputc('}', out);
}

void sql_stmt_to_json(const SqlStmt *s, FILE *out) {
    if (s->kind == ST_SELECT) {
        const SqlSelect *q = &s->u.select;
        fputs("{\"kind\":\"select\",\"items\":[", out);
        for (int i = 0; i < q->n_items; i++) {
            const SqlSelItem *it = &q->items[i];
            if (i) fputc(',', out);
            if (it->star) { fputs("{\"star\":true,\"table\":", out); js(it->star_table, out); fputc('}', out); }
            else { fputs("{\"expr\":", out); je(it->expr, out); fputs(",\"alias\":", out); js(it->alias, out); fputc('}', out); }
        }
        fputs("],\"from\":", out); jt(&q->from, out);
        fputs(",\"joins\":[", out);
        for (int i = 0; i < q->n_joins; i++) {
            if (i) fputc(',', out);
            fputs("{\"table\":", out); jt(&q->joins[i].table, out);
            fputs(",\"on\":", out); je(q->joins[i].on, out); fputc('}', out);
        }
        fputs("],\"where\":", out); je(q->where, out);
        fputs(",\"orderBy\":[", out);
        for (int i = 0; i < q->n_order; i++) {
            if (i) fputc(',', out);
            fputs("{\"expr\":", out); je(q->order[i].expr, out);
            fprintf(out, ",\"desc\":%s}", q->order[i].desc ? "true" : "false");
        }
        fputs("],\"limit\":", out);
        if (q->limit < 0) fputs("null", out); else fprintf(out, "%ld", q->limit);
        fputc('}', out);
    } else if (s->kind == ST_CREATE) {
        const SqlCreate *c = &s->u.create;
        fputs("{\"kind\":\"create\",\"table\":", out); js(c->table, out); fputs(",\"columns\":[", out);
        for (int i = 0; i < c->n_cols; i++) {
            if (i) fputc(',', out);
            fputs("{\"name\":", out); js(c->cols[i].name, out);
            fputs(",\"type\":", out); js(c->cols[i].type, out);
            fprintf(out, ",\"primaryKey\":%s,\"notNull\":%s}", c->cols[i].primary_key ? "true" : "false", c->cols[i].not_null ? "true" : "false");
        }
        fputs("]}", out);
    } else {
        const SqlInsert *n = &s->u.insert;
        fputs("{\"kind\":\"insert\",\"table\":", out); js(n->table, out); fputs(",\"columns\":", out);
        if (!n->n_cols) fputs("null", out);
        else { fputc('[', out); for (int i = 0; i < n->n_cols; i++) { if (i) fputc(',', out); js(n->cols[i], out); } fputc(']', out); }
        fputs(",\"rows\":[", out);
        for (int r = 0; r < n->n_rows; r++) {
            if (r) fputc(',', out);
            fputc('[', out);
            for (int i = 0; i < n->row_len[r]; i++) { if (i) fputc(',', out); je(n->rows[r][i], out); }
            fputc(']', out);
        }
        fputs("]}", out);
    }
}
