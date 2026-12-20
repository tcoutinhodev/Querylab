/* Gera estatisticas reais do motor em JSON (para os graficos do PDF em docs/pdf).
 * Uso: build/querylab-stats > stats.json */
#include "btree.h"
#include "planner.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int count_nodes(const BTNode *n) {
    int c = 1;
    if (!n->leaf) for (int i = 0; i <= n->n; i++) c += count_nodes(n->kids[i]);
    return c;
}

static void jstr(const char *s) {
    putchar('"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') { putchar('\\'); putchar(*s); }
        else if (*s == '\n') fputs("\\n", stdout);
        else putchar(*s);
    }
    putchar('"');
}

typedef struct { const char *label, *sql, *index; } Case;

static void plan_text(char *buf, const char *sql, const char *index, int use_idx, double *cost, const char **kind) {
    Catalog cat;
    catalog_demo(&cat);
    if (index) catalog_set_index(&cat, index, 1);
    SqlArena a;
    SqlStmt *s;
    PlanNode *p;
    char err[200];
    sql_arena_init(&a);
    if (!sql_parse(sql, &a, &s, err, sizeof err) || !plan_select(&cat, &s->u.select, use_idx, &a, &p, err, sizeof err)) {
        fprintf(stderr, "erro: %s\n", err);
        exit(1);
    }
    FILE *f = tmpfile();
    plan_print(p, f);
    long n = ftell(f);
    rewind(f);
    size_t r = fread(buf, 1, n < 2047 ? (size_t)n : 2047, f);
    buf[r] = 0;
    fclose(f);
    *cost = p->cost;
    *kind = plan_kind_name(p->kind);
    sql_arena_free(&a);
}

int main(void) {
    static const int marks[] = {1, 3, 10, 30, 100, 300, 1000, 3000, 10000, 30000, 100000};
    BTree t;
    bt_init(&t);
    srand(2026);
    fputs("{\"btree\":[", stdout);
    int mi = 0, n = 0;
    while (mi < (int)(sizeof marks / sizeof *marks)) {
        if (bt_insert(&t, rand())) n++;
        if (n == marks[mi]) {
            printf("%s{\"n\":%d,\"height\":%d,\"splits\":%zu,\"nodes\":%d}", mi ? "," : "", n, bt_height(&t), t.splits, count_nodes(t.root));
            mi++;
        }
    }
    bt_free(&t);

    static const Case cases[] = {
        {"Filtro por idade", "SELECT * FROM users WHERE age = 30", "users.age"},
        {"Pedidos muito caros", "SELECT * FROM orders WHERE total > 990", "orders.total"},
        {"Pedidos caros (10%)", "SELECT * FROM orders WHERE total > 900", "orders.total"},
        {"JOIN de 1 utilizador", "SELECT * FROM users u JOIN orders o ON u.id = o.user_id WHERE u.id = 5", "orders.user_id"},
        {"JOIN com filtro", "SELECT u.name FROM users u JOIN orders o ON u.id = o.user_id WHERE o.total > 900", "orders.user_id"},
    };
    fputs("],\"planner\":[", stdout);
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        double c0, c1;
        const char *k0, *k1;
        char t0[2048], t1[2048];
        plan_text(t0, cases[i].sql, cases[i].index, 0, &c0, &k0);
        plan_text(t1, cases[i].sql, cases[i].index, 1, &c1, &k1);
        printf("%s{\"label\":", i ? "," : ""); jstr(cases[i].label);
        fputs(",\"sql\":", stdout); jstr(cases[i].sql);
        fputs(",\"index\":", stdout); jstr(cases[i].index);
        printf(",\"cost_plain\":%.2f,\"cost_idx\":%.2f,\"kind_plain\":", c0, c1); jstr(k0);
        fputs(",\"kind_idx\":", stdout); jstr(k1);
        fputs(",\"plan_plain\":", stdout); jstr(t0);
        fputs(",\"plan_idx\":", stdout); jstr(t1);
        putchar('}');
    }
    puts("]}");
    return 0;
}
