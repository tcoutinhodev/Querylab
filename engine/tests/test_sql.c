#include "sql.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static SqlArena arena;

static SqlStmt *ok(const char *sql) {
    SqlStmt *s = NULL;
    char err[200];
    if (!sql_parse(sql, &arena, &s, err, sizeof err)) { fprintf(stderr, "falhou: %s\n  -> %s\n", sql, err); assert(0); }
    return s;
}

static void fails(const char *sql, const char *expect_in_msg) {
    SqlStmt *s = NULL;
    char err[200];
    assert(!sql_parse(sql, &arena, &s, err, sizeof err));
    if (!strstr(err, expect_in_msg)) { fprintf(stderr, "erro inesperado para: %s\n  -> %s\n", sql, err); assert(0); }
}

static char buf[512];
static const char *str(const SqlExpr *e) {
    FILE *f = tmpfile();
    sql_expr_print(e, f);
    long n = ftell(f);
    rewind(f);
    size_t r = fread(buf, 1, (size_t)n, f);
    buf[r] = '\0';
    fclose(f);
    return buf;
}
static void eq(const char *a, const char *b) { if (strcmp(a, b)) { fprintf(stderr, "esperado: %s\nobtido:   %s\n", b, a); assert(0); } }

static void test_select(void) {
    SqlSelect *q = &ok("SELECT * FROM users")->u.select;
    assert(q->n_items == 1 && q->items[0].star && !q->where && q->limit == -1);
    eq(q->from.name, "users");

    q = &ok("select U.Name AS n, age from Users u where age >= 18 and (city = 'Porto' or city = 'O''Brien') order by age desc, n limit 10;")->u.select;
    assert(q->n_items == 2);
    eq(q->items[0].expr->table, "u"); eq(q->items[0].expr->name, "name"); eq(q->items[0].alias, "n");   /* maiusculas normalizadas */
    eq(q->from.name, "users"); eq(q->from.alias, "u");
    eq(str(q->where), "age >= 18 AND (city = 'Porto' OR city = 'O''Brien')");
    assert(q->n_order == 2 && q->order[0].desc && !q->order[1].desc && q->limit == 10);

    q = &ok("SELECT u.*, o.total FROM users u JOIN orders o ON u.id = o.user_id INNER JOIN items i ON i.order_id = o.id WHERE o.total > 900")->u.select;
    assert(q->items[0].star && strcmp(q->items[0].star_table, "u") == 0);
    assert(q->n_joins == 2);
    eq(q->joins[0].table.name, "orders"); eq(str(q->joins[0].on), "u.id = o.user_id");
    eq(q->joins[1].table.alias, "i");
    eq(str(q->where), "o.total > 900");
}

static void test_precedence(void) {
    SqlSelect *q = &ok("SELECT * FROM t WHERE a = 1 OR b = 2 AND c = 3")->u.select;
    assert(q->where->kind == EX_BIN && q->where->op == OP_OR);       /* AND liga mais forte */
    assert(q->where->r->op == OP_AND);
    eq(str(q->where), "a = 1 OR b = 2 AND c = 3");

    q = &ok("SELECT * FROM t WHERE (a = 1 OR b = 2) AND c = 3")->u.select;
    assert(q->where->op == OP_AND && q->where->l->op == OP_OR);
    eq(str(q->where), "(a = 1 OR b = 2) AND c = 3");

    q = &ok("SELECT * FROM t WHERE NOT a != 1 AND b <> -2.5")->u.select;
    eq(str(q->where), "NOT a <> 1 AND b <> -2.5");
}

static void test_create_insert(void) {
    SqlCreate *c = &ok("CREATE TABLE users (id INT PRIMARY KEY, name VARCHAR(255) NOT NULL, price DECIMAL(10,2))")->u.create;
    eq(c->table, "users");
    assert(c->n_cols == 3 && c->cols[0].primary_key && c->cols[1].not_null && !c->cols[2].not_null);
    eq(c->cols[1].type, "varchar"); eq(c->cols[2].type, "decimal");

    SqlInsert *n = &ok("INSERT INTO users (id, name) VALUES (1, 'Ana'), (2, 'Rui')")->u.insert;
    assert(n->n_cols == 2 && n->n_rows == 2);
    eq(n->rows[1][1]->str, "Rui");
    assert(n->rows[0][0]->kind == EX_NUM && n->rows[0][0]->num == 1);

    n = &ok("insert into t values (-5, NULL, 'a''b')")->u.insert;
    assert(n->n_cols == 0 && n->row_len[0] == 3);
    assert(n->rows[0][0]->num == -5 && n->rows[0][1]->kind == EX_NULL);
    eq(n->rows[0][2]->str, "a'b");
}

static void test_json(void) {
    FILE *f = tmpfile();
    sql_stmt_to_json(ok("SELECT a FROM t WHERE a > 1 LIMIT 5"), f);
    long n = ftell(f);
    rewind(f);
    size_t r = fread(buf, 1, (size_t)n, f);
    buf[r] = '\0';
    fclose(f);
    assert(strstr(buf, "\"kind\":\"select\"") && strstr(buf, "\"op\":\">\"") && strstr(buf, "\"limit\":5"));
}

static void test_errors(void) {
    fails("SELEC * FROM t", "esperava SELECT, INSERT ou CREATE");
    fails("", "vazia");
    fails("SELECT FROM t", "valor ou uma coluna");
    fails("SELECT * FROM", "nome de uma tabela");
    fails("SELECT * FROM t WHERE", "valor ou uma coluna");
    fails("SELECT * FROM t WHERE a =", "valor ou uma coluna");
    fails("SELECT * FROM t WHERE (a = 1", "')'");
    fails("SELECT * FROM t WHERE a = 'abc", "sem fecho");
    fails("SELECT * FROM t extra stuff", "texto inesperado");
    fails("SELECT * FROM t LIMIT -1", "inteiro nao negativo");
    fails("SELECT * FROM t WHERE a @ 1", "caractere inesperado");
    fails("INSERT INTO t VALUES (1", "')'");
    fails("INSERT INTO t (a, b) VALUES (1)", "2 colunas");
    fails("INSERT INTO t VALUES (x)", "esperava um valor");
    fails("CREATE TABLE t (id)", "tipo da coluna");
    fails("SELECT * FROM a JOIN b", "ON");
    fails("SELECT *\nFROM", "linha 2");     /* posicao do erro */
}

int main(void) {
    sql_arena_init(&arena);
    test_select();
    test_precedence();
    test_create_insert();
    test_json();
    test_errors();
    sql_arena_free(&arena);
    printf("ok: parser SQL (select, joins, precedencia, create, insert, erros)\n");
    return 0;
}
