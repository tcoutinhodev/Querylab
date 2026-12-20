#include "btree.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int prev, ordered;
static void inorder(const BTNode *n) {
    for (int i = 0; i < n->n; i++) {
        if (!n->leaf) inorder(n->kids[i]);
        if (n->keys[i] <= prev) ordered = 0;
        prev = n->keys[i];
    }
    if (!n->leaf) inorder(n->kids[n->n]);
}

static int leaf_depth(const BTNode *n) {
    if (n->leaf) return 1;
    int d = leaf_depth(n->kids[0]);
    for (int i = 1; i <= n->n; i++) assert(leaf_depth(n->kids[i]) == d); /* todas as folhas ao mesmo nivel */
    return d + 1;
}

static void check_shape(const BTNode *n, int is_root) {
    assert(n->n <= BT_MAX_KEYS);
    if (!is_root) assert(n->n >= BT_MIN_KEYS);   /* invariante principal da remocao */
    if (!n->leaf) for (int i = 0; i <= n->n; i++) check_shape(n->kids[i], 0);
}

static void check_all(BTree *t, size_t expected) {
    check_shape(t->root, 1);
    prev = -1000000; ordered = 1;
    inorder(t->root);
    assert(ordered);
    leaf_depth(t->root);
    assert(t->count == expected);
}

static void test_delete(void) {
    enum { N = 2000 };
    int keys[N];
    BTree t;
    bt_init(&t);
    for (int i = 0; i < N; i++) keys[i] = i * 2;
    for (int i = N - 1; i > 0; i--) { int j = rand() % (i + 1), x = keys[i]; keys[i] = keys[j]; keys[j] = x; }
    for (int i = 0; i < N; i++) bt_insert(&t, keys[i]);

    assert(bt_delete(&t, 1) == 0);                 /* inexistente */
    for (int i = 0; i < N / 2; i++) {
        assert(bt_delete(&t, keys[i]) == 1);
        assert(!bt_search(&t, keys[i]));
        if (i % 97 == 0) check_all(&t, N - i - 1);  /* invariantes durante o processo */
    }
    check_all(&t, N / 2);
    for (int i = N / 2; i < N; i++) assert(bt_search(&t, keys[i]));
    for (int i = 0; i < N / 2; i++) assert(bt_delete(&t, keys[i]) == 0);  /* ja removidas */

    for (int i = N / 2; i < N; i++) assert(bt_delete(&t, keys[i]) == 1);
    check_all(&t, 0);
    assert(t.root->leaf && t.root->n == 0 && bt_height(&t) == 1);
    assert(bt_insert(&t, 42) == 1 && bt_search(&t, 42));   /* arvore reutilizavel */
    bt_free(&t);
}

int main(void) {
    BTree t;
    bt_init(&t);
    assert(!bt_search(&t, 1));

    enum { N = 1000 };
    srand(42);
    int keys[N];
    for (int i = 0; i < N; i++) keys[i] = i * 3;
    for (int i = N - 1; i > 0; i--) { int j = rand() % (i + 1), x = keys[i]; keys[i] = keys[j]; keys[j] = x; }

    for (int i = 0; i < N; i++) assert(bt_insert(&t, keys[i]) == 1);
    for (int i = 0; i < N; i++) assert(bt_insert(&t, keys[i]) == 0);   /* duplicadas */
    for (int i = 0; i < N; i++) assert(bt_search(&t, keys[i]));
    assert(!bt_search(&t, 1) && !bt_search(&t, -5));

    prev = -1; ordered = 1;
    inorder(t.root);
    assert(ordered);
    assert(leaf_depth(t.root) == bt_height(&t));
    assert(t.count == N && t.splits > 0);

    printf("ok: %zu chaves, altura %d, %zu splits\n", t.count, bt_height(&t), t.splits);
    bt_free(&t);
    test_delete();
    printf("ok: remocao (2000 chaves, invariantes verificadas)\n");
    return 0;
}
