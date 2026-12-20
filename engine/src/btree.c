#include "btree.h"
#include <stdlib.h>
#include <string.h>

static BTNode *node_new(int leaf) {
    BTNode *n = calloc(1, sizeof *n);
    if (!n) abort();
    n->leaf = leaf;
    return n;
}

void bt_init(BTree *t) {
    t->root = node_new(1);
    t->count = 0;
    t->splits = 0;
}

static void node_free(BTNode *n) {
    if (!n) return;
    if (!n->leaf)
        for (int i = 0; i <= n->n; i++) node_free(n->kids[i]);
    free(n);
}

void bt_free(BTree *t) {
    node_free(t->root);
    t->root = NULL;
    t->count = t->splits = 0;
}

static int find_pos(const BTNode *n, int key) {
    int i = 0;
    while (i < n->n && n->keys[i] < key) i++;
    return i;
}

int bt_search(const BTree *t, int key) {
    const BTNode *n = t->root;
    while (n) {
        int i = find_pos(n, key);
        if (i < n->n && n->keys[i] == key) return 1;
        if (n->leaf) return 0;
        n = n->kids[i];
    }
    return 0;
}

/* Divide um no cheio. Devolve a chave do meio (sobe) e o novo no da direita. */
static void split(BTree *t, BTNode *n, int *mid, BTNode **right) {
    int m = n->n / 2;
    BTNode *r = node_new(n->leaf);
    *mid = n->keys[m];
    r->n = n->n - m - 1;
    memcpy(r->keys, &n->keys[m + 1], (size_t)r->n * sizeof(int));
    if (!n->leaf)
        memcpy(r->kids, &n->kids[m + 1], (size_t)(r->n + 1) * sizeof(BTNode *));
    n->n = m;
    *right = r;
    t->splits++;
}

/* Devolve 1 se o no n foi dividido (mid/right preenchidos). */
static int insert_rec(BTree *t, BTNode *n, int key, int *mid, BTNode **right) {
    int i = find_pos(n, key);
    if (n->leaf) {
        memmove(&n->keys[i + 1], &n->keys[i], (size_t)(n->n - i) * sizeof(int));
        n->keys[i] = key;
        n->n++;
    } else {
        int cmid;
        BTNode *cright;
        if (insert_rec(t, n->kids[i], key, &cmid, &cright)) {
            memmove(&n->keys[i + 1], &n->keys[i], (size_t)(n->n - i) * sizeof(int));
            memmove(&n->kids[i + 2], &n->kids[i + 1], (size_t)(n->n - i) * sizeof(BTNode *));
            n->keys[i] = cmid;
            n->kids[i + 1] = cright;
            n->n++;
        }
    }
    if (n->n > BT_MAX_KEYS) {
        split(t, n, mid, right);
        return 1;
    }
    return 0;
}

int bt_insert(BTree *t, int key) {
    if (bt_search(t, key)) return 0;
    int mid;
    BTNode *right;
    if (insert_rec(t, t->root, key, &mid, &right)) {
        BTNode *nr = node_new(0);
        nr->n = 1;
        nr->keys[0] = mid;
        nr->kids[0] = t->root;
        nr->kids[1] = right;
        t->root = nr;
    }
    t->count++;
    return 1;
}

int bt_height(const BTree *t) {
    int h = 1;
    for (const BTNode *n = t->root; !n->leaf; n = n->kids[0]) h++;
    return h;
}

static void dump_node(const BTNode *n, FILE *out) {
    fputs("{\"keys\":[", out);
    for (int i = 0; i < n->n; i++) fprintf(out, "%s%d", i ? "," : "", n->keys[i]);
    fputs("],\"children\":[", out);
    if (!n->leaf)
        for (int i = 0; i <= n->n; i++) {
            if (i) fputc(',', out);
            dump_node(n->kids[i], out);
        }
    fputs("]}", out);
}

void bt_dump_json(const BTree *t, FILE *out) {
    fprintf(out, "{\"count\":%zu,\"splits\":%zu,\"height\":%d,\"root\":", t->count, t->splits, bt_height(t));
    dump_node(t->root, out);
    fputs("}\n", out);
}
