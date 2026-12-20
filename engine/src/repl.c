/* REPL do motor: le comandos em stdin, responde com uma linha de JSON por comando.
 * Comandos: insert N | delete N | search N | reset
 * Usado pelo servidor de desenvolvimento enquanto nao ha build WASM. */
#include "btree.h"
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

int main(void) {
    BTree t;
    bt_init(&t);
    char line[128];
    emit("reset", 0, 1, NULL, 0, 0, &t);
    while (fgets(line, sizeof line, stdin)) {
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
