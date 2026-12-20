/* REPL do motor: le comandos em stdin, responde com uma linha de JSON por comando.
 * Comandos: insert N | delete N | search N | reset | parse <sql>
 *            plan <sql> | index add|drop tabela.coluna | catalog
 * Usado pelo servidor de desenvolvimento enquanto nao ha build WASM. */
#include "btree.h"
#include "sql.h"
#include "planner.h"
#include <stdio.h>
#include <string.h>

#define MAX_PATH 64

static void emit(const char *op, int key, int ok, const int *path, int len, size_t splits_delta, const BTree *t) {
    printf("{\"op\":\"%s\",\"key\":%d,\"ok\":%d,\"splits_delta\":%zu,\"path\":[", op, key, ok, splits_delta);
    for (int i = 0; i < len; i++) printf("%s%d", i ? "," : "", path[i]);
    fputs("],\"state\":", stdout);
    bt_dump_json(t, stdout);
    puts("}");
    fflush(stdout);
}

static void json_str(const char *s) {
    putchar('"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { putchar('\\'); putchar(c); }
        else if (c < 0x20) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

static void do_parse(const char *sql) {
    SqlArena arena;
    SqlStmt *st = NULL;
    char err[256];
    sql_arena_init(&arena);
    fputs("{\"op\":\"parse\",", stdout);
    if (sql_parse(sql, &arena, &st, err, sizeof err)) {
        fputs("\"ok\":1,\"ast\":", stdout);
        sql_stmt_to_json(st, stdout);
    } else {
        fputs("\"ok\":0,\"error\":", stdout);
        json_str(err);
    }
    puts("}");
    fflush(stdout);
    sql_arena_free(&arena);
}

static Catalog g_cat;

/* Planeia com os indices do catalogo e sem eles (referencia), para mostrar o ganho. */
static void do_plan(const char *sql) {
    SqlArena arena;
    SqlStmt *st = NULL;
    PlanNode *with = NULL, *without = NULL;
    char err[256];
    sql_arena_init(&arena);
    fputs("{\"op\":\"plan\",", stdout);
    if (!sql_parse(sql, &arena, &st, err, sizeof err)) { fputs("\"ok\":0,\"error\":", stdout); json_str(err); }
    else if (st->kind != ST_SELECT) { fputs("\"ok\":0,\"error\":", stdout); json_str("so ha plano para SELECT"); }
    else if (!plan_select(&g_cat, &st->u.select, 1, &arena, &with, err, sizeof err)) { fputs("\"ok\":0,\"error\":", stdout); json_str(err); }
    else {
        plan_select(&g_cat, &st->u.select, 0, &arena, &without, err, sizeof err);
        fputs("\"ok\":1,\"plan\":", stdout);
        plan_to_json(with, stdout);
        fputs(",\"baseline\":", stdout);
        plan_to_json(without, stdout);
    }
    puts("}");
    fflush(stdout);
    sql_arena_free(&arena);
}

static void do_index(const char *args) {
    char verb[8], spec[96];
    int ok = sscanf(args, "%7s %95s", verb, spec) == 2 &&
             (strcmp(verb, "add") == 0 || strcmp(verb, "drop") == 0) &&
             catalog_set_index(&g_cat, spec, strcmp(verb, "add") == 0);
    printf("{\"op\":\"index\",\"ok\":%d,\"catalog\":", ok);
    catalog_to_json(&g_cat, stdout);
    puts("}");
    fflush(stdout);
}

int main(void) {
    catalog_demo(&g_cat);
    BTree t;
    bt_init(&t);
    char line[512];
    emit("reset", 0, 1, NULL, 0, 0, &t);
    while (fgets(line, sizeof line, stdin)) {
        if (strncmp(line, "parse ", 6) == 0) { do_parse(line + 6); continue; }
        if (strncmp(line, "plan ", 5) == 0) { do_plan(line + 5); continue; }
        if (strncmp(line, "index ", 6) == 0) { do_index(line + 6); continue; }
        if (strncmp(line, "catalog", 7) == 0) { fputs("{\"op\":\"catalog\",\"catalog\":", stdout); catalog_to_json(&g_cat, stdout); puts("}"); fflush(stdout); continue; }
        char cmd[16];
        int key = 0, path[MAX_PATH];
        int n = sscanf(line, "%15s %d", cmd, &key);
        if (n < 1) continue;
        if (strcmp(cmd, "reset") == 0) {
            bt_free(&t);
            bt_init(&t);
            emit("reset", 0, 1, NULL, 0, 0, &t);
        } else if (n == 2 && strcmp(cmd, "insert") == 0) {
            int len = bt_search_path(&t, key, path, MAX_PATH);
            size_t before = t.splits;
            int ok = bt_insert(&t, key);
            emit("insert", key, ok, path, len, t.splits - before, &t);
        } else if (n == 2 && strcmp(cmd, "delete") == 0) {
            int len = bt_search_path(&t, key, path, MAX_PATH);
            size_t before = t.splits;
            int ok = bt_delete(&t, key);
            emit("delete", key, ok, path, len, before - before, &t);
        } else if (n == 2 && strcmp(cmd, "search") == 0) {
            int len = bt_search_path(&t, key, path, MAX_PATH);
            emit("search", key, bt_search(&t, key), path, len, 0, &t);
        } else {
            puts("{\"error\":\"comando invalido\"}");
            fflush(stdout);
        }
    }
    bt_free(&t);
    return 0;
}
