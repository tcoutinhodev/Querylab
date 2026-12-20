#include "planner.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static Catalog cat;
static SqlArena arena;

static PlanNode *plan_opt(const char *sql, int use_idx) {
    SqlStmt *s;
    PlanNode *p;
    char err[200];
    assert(sql_parse(sql, &arena, &s, err, sizeof err));
    if (!plan_select(&cat, &s->u.select, use_idx, &arena, &p, err, sizeof err)) {
        fprintf(stderr, "plano falhou: %s\n  -> %s\n", sql, err);
        assert(0);
    }
    return p;
}
static PlanNode *plan(const char *sql) { return plan_opt(sql, 1); }

static void plan_fails(const char *sql, const char *msg) {
    SqlStmt *s;
    PlanNode *p;
    char err[200];
    assert(sql_parse(sql, &arena, &s, err, sizeof err));
    assert(!plan_select(&cat, &s->u.select, 1, &arena, &p, err, sizeof err));
    if (!strstr(err, msg)) { fprintf(stderr, "erro inesperado: %s\n  -> %s\n", sql, err); assert(0); }
}

static int near(double a, double b) { return fabs(a - b) < 0.01; }

/* um no nunca pode custar menos do que os seus filhos */
static void check_costs(const PlanNode *n) {
    assert(n->cost > 0 && n->rows >= 1);
    for (int i = 0; i < n->nkids; i++) { assert(n->cost >= n->kid[i]->cost - 1e-9); check_costs(n->kid[i]); }
}

static void reset(void) { catalog_demo(&cat); }

static void test_single_table(void) {
    reset();
    PlanNode *p = plan("SELECT * FROM users WHERE age = 30");
    assert(p->kind == PL_FILTER && p->kid[0]->kind == PL_SEQ_SCAN);
    assert(near(p->kid[0]->cost, 100) && near(p->cost, 200) && near(p->rows, 125));   /* 10000 / 80 idades */

    assert(catalog_set_index(&cat, "users.age", 1));
    p = plan("SELECT * FROM users WHERE age = 30");
    assert(p->kind == PL_INDEX_SCAN && near(p->cost, 3 + 125 * 0.5));
    p = plan_opt("SELECT * FROM users WHERE age = 30", 0);          /* ignorar indices */
    assert(p->kind == PL_FILTER);

    p = plan("SELECT * FROM users WHERE id = 5");                    /* chave primaria ja tem indice */
    assert(p->kind == PL_INDEX_SCAN && near(p->cost, 3.5) && near(p->rows, 1));

    p = plan("SELECT * FROM users");
    assert(p->kind == PL_SEQ_SCAN && near(p->cost, 100) && near(p->rows, 10000));
}

static void test_index_not_always_better(void) {
    reset();
    catalog_set_index(&cat, "orders.total", 1);
    /* total > 900 devolve ~10%: ler 5000 linhas por indice custa mais do que varrer tudo */
    PlanNode *p = plan("SELECT * FROM orders WHERE total > 900");
    assert(p->kind == PL_FILTER && p->kid[0]->kind == PL_SEQ_SCAN);
    /* total > 990 devolve ~1%: agora o indice compensa */
    p = plan("SELECT * FROM orders WHERE total > 990");
    assert(p->kind == PL_INDEX_SCAN && p->cost < 500);
    /* <> nunca usa indice */
    p = plan("SELECT * FROM orders WHERE total <> 5");
    assert(p->kind == PL_FILTER);
}

static void test_selectivity(void) {
    reset();
    PlanNode *p = plan("SELECT * FROM users WHERE age = 30 AND city = 'Porto'");
    assert(near(p->rows, 10000.0 / 80 / 50) || p->rows == 3);        /* independencia: 2.5 -> 3 */
    p = plan("SELECT * FROM users WHERE city = 'Porto' OR city = 'Lisboa'");
    assert(p->rows > 390 && p->rows < 410);                          /* ~ 2/50 */
    p = plan("SELECT * FROM users WHERE NOT age = 30");
    assert(p->rows > 9800);
    p = plan("SELECT * FROM users WHERE 30 = age");                  /* literal do lado esquerdo */
    assert(near(p->rows, 125));
}

static void test_joins(void) {
    reset();
    const char *q = "SELECT u.name FROM users u JOIN orders o ON u.id = o.user_id WHERE o.total > 900";
    PlanNode *p = plan(q);
    assert(p->kind == PL_HASH_JOIN && near(p->cost, 1400.10) && p->rows > 5000 && p->rows < 5010);
    check_costs(p);

    catalog_set_index(&cat, "orders.user_id", 1);
    const char *q2 = "SELECT * FROM users u JOIN orders o ON u.id = o.user_id WHERE u.id = 5";
    p = plan(q2);                                                     /* 1 utilizador: pesquisar no indice */
    assert(p->kind == PL_NESTED_LOOP && p->kid[0]->kind == PL_INDEX_SCAN && p->kid[1]->kind == PL_INDEX_LOOKUP);
    assert(near(p->cost, 5.0) && near(p->rows, 5));
    PlanNode *base = plan_opt(q2, 0);
    assert(base->cost > p->cost * 50);                               /* sem indices e muito pior */
    check_costs(p); check_costs(base);

    /* a ordem escrita nao manda: o planner comeca pela tabela filtrada */
    p = plan("SELECT * FROM orders o JOIN users u ON o.user_id = u.id WHERE u.id = 5");
    assert(p->kind == PL_NESTED_LOOP && p->kid[0]->kind == PL_INDEX_SCAN && strstr(p->kid[0]->detail, "users"));

    /* filtro local na tabela interna fica por cima do Index Lookup */
    p = plan("SELECT * FROM users u JOIN orders o ON u.id = o.user_id WHERE u.id = 5 AND o.total > 500");
    assert(p->kind == PL_NESTED_LOOP && p->kid[1]->kind == PL_FILTER && p->kid[1]->kid[0]->kind == PL_INDEX_LOOKUP);

    /* join sem condicao de ligacao: produto cartesiano */
    p = plan("SELECT * FROM categories c JOIN users u ON 1 = 1");
    assert(p->kind == PL_NESTED_LOOP && p->rows >= 400000 * 0.9 - 1);

    /* tres tabelas */
    p = plan("SELECT * FROM categories c JOIN products p ON p.category_id = c.id JOIN users u ON u.id = c.id");
    check_costs(p);
}

static void test_sort_limit(void) {
    reset();
    PlanNode *p = plan("SELECT * FROM users ORDER BY name DESC LIMIT 5");
    assert(p->kind == PL_LIMIT && near(p->rows, 5));
    assert(p->kid[0]->kind == PL_SORT && strstr(p->kid[0]->detail, "name DESC"));
    assert(p->kid[0]->cost > p->kid[0]->kid[0]->cost);
    p = plan("SELECT name AS n FROM users ORDER BY n");               /* ordenar por alias */
    assert(p->kind == PL_SORT);
}

static void test_errors(void) {
    reset();
    plan_fails("SELECT * FROM clientes", "tabela desconhecida 'clientes'");
    plan_fails("SELECT * FROM users WHERE foo = 1", "coluna desconhecida 'foo'");
    plan_fails("SELECT id FROM users u JOIN orders o ON u.id = o.user_id", "ambigua");
    plan_fails("SELECT x.id FROM users u", "alias desconhecido 'x'");
    plan_fails("SELECT u.nome FROM users u", "nao tem a coluna 'nome'");
    plan_fails("SELECT * FROM users u JOIN orders u ON 1 = 1", "duas vezes");
    plan_fails("SELECT * FROM users ORDER BY nada", "coluna desconhecida");
}

static void test_json(void) {
    reset();
    FILE *f = tmpfile();
    plan_to_json(plan("SELECT * FROM users WHERE age = 30"), f);
    char b[512];
    long n = ftell(f);
    rewind(f);
    size_t r = fread(b, 1, (size_t)n, f);
    b[r] = 0;
    fclose(f);
    assert(strstr(b, "\"kind\":\"Filter\"") && strstr(b, "\"kind\":\"Seq Scan\"") && strstr(b, "\"cost\":200.00"));
}

int main(void) {
    sql_arena_init(&arena);
    test_single_table();
    test_index_not_always_better();
    test_selectivity();
    test_joins();
    test_sort_limit();
    test_errors();
    test_json();
    sql_arena_free(&arena);
    printf("ok: planner (seletividade, indices, joins, ordem dos joins, erros)\n");
    return 0;
}
