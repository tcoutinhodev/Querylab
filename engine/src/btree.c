#include "btree.h"
#include <stdlib.h>
#include <string.h>

static BTNode *node_new(BTree *t, int leaf) {
    BTNode *n = calloc(1, sizeof *n);
    if (!n) abort();
    n->id = t->next_id++;
    n->leaf = leaf;
    return n;
}

void bt_init(BTree *t) {
    t->next_id = 0;
    t->root = node_new(t, 1);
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
    BTNode *r = node_new(t, n->leaf);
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
        BTNode *nr = node_new(t, 0);
        nr->n = 1;
        nr->keys[0] = mid;
        nr->kids[0] = t->root;
        nr->kids[1] = right;
        t->root = nr;
    }
    t->count++;
    return 1;
}

/* ---------- remocao (CLRS, com grau minimo 2) ---------- */

static void remove_key_at(BTNode *n, int i) {
    memmove(&n->keys[i], &n->keys[i + 1], (size_t)(n->n - i - 1) * sizeof(int));
    n->n--;
}

/* Junta kids[i], keys[i] e kids[i+1] num unico no (kids[i]). */
static void merge(BTNode *x, int i) {
    BTNode *y = x->kids[i], *z = x->kids[i + 1];
    y->keys[y->n] = x->keys[i];
    memcpy(&y->keys[y->n + 1], z->keys, (size_t)z->n * sizeof(int));
    if (!y->leaf)
        memcpy(&y->kids[y->n + 1], z->kids, (size_t)(z->n + 1) * sizeof(BTNode *));
    y->n += 1 + z->n;
    memmove(&x->keys[i], &x->keys[i + 1], (size_t)(x->n - i - 1) * sizeof(int));
    memmove(&x->kids[i + 1], &x->kids[i + 2], (size_t)(x->n - i - 1) * sizeof(BTNode *));
    x->n--;
    free(z);
}

static void borrow_from_left(BTNode *x, int i) {
    BTNode *c = x->kids[i], *l = x->kids[i - 1];
    memmove(&c->keys[1], c->keys, (size_t)c->n * sizeof(int));
    if (!c->leaf) memmove(&c->kids[1], c->kids, (size_t)(c->n + 1) * sizeof(BTNode *));
    c->keys[0] = x->keys[i - 1];
    if (!c->leaf) c->kids[0] = l->kids[l->n];
    x->keys[i - 1] = l->keys[l->n - 1];
    l->n--;
    c->n++;
}

static void borrow_from_right(BTNode *x, int i) {
    BTNode *c = x->kids[i], *r = x->kids[i + 1];
    c->keys[c->n] = x->keys[i];
    if (!c->leaf) c->kids[c->n + 1] = r->kids[0];
    x->keys[i] = r->keys[0];
    memmove(r->keys, &r->keys[1], (size_t)(r->n - 1) * sizeof(int));
    if (!r->leaf) memmove(r->kids, &r->kids[1], (size_t)r->n * sizeof(BTNode *));
    r->n--;
    c->n++;
}

static int max_key(const BTNode *n) { while (!n->leaf) n = n->kids[n->n]; return n->keys[n->n - 1]; }
static int min_key(const BTNode *n) { while (!n->leaf) n = n->kids[0]; return n->keys[0]; }

/* Pre-condicao: x tem mais que BT_MIN_KEYS chaves, ou e a raiz. A chave existe. */
static void delete_rec(BTNode *x, int key) {
    int i = find_pos(x, key);
    if (i < x->n && x->keys[i] == key) {
        if (x->leaf) { remove_key_at(x, i); return; }
        BTNode *y = x->kids[i], *z = x->kids[i + 1];
        if (y->n > BT_MIN_KEYS) {            /* substitui pelo predecessor */
            int p = max_key(y);
            x->keys[i] = p;
            delete_rec(y, p);
        } else if (z->n > BT_MIN_KEYS) {     /* ou pelo sucessor */
            int s = min_key(z);
            x->keys[i] = s;
            delete_rec(z, s);
        } else {                             /* ambos no minimo: junta e desce */
            merge(x, i);
            delete_rec(y, key);
        }
        return;
    }
    if (x->leaf) return;                     /* nao existe (ja verificado antes) */
    if (x->kids[i]->n <= BT_MIN_KEYS) {      /* garante folga antes de descer */
        if (i > 0 && x->kids[i - 1]->n > BT_MIN_KEYS) borrow_from_left(x, i);
        else if (i < x->n && x->kids[i + 1]->n > BT_MIN_KEYS) borrow_from_right(x, i);
        else if (i < x->n) merge(x, i);
        else { merge(x, i - 1); i--; }
    }
    delete_rec(x->kids[i], key);
}

int bt_delete(BTree *t, int key) {
    if (!bt_search(t, key)) return 0;
    delete_rec(t->root, key);
    if (t->root->n == 0 && !t->root->leaf) {  /* a arvore diminui de altura */
        BTNode *old = t->root;
        t->root = old->kids[0];
        free(old);
    }
    t->count--;
    return 1;
}

int bt_search_path(const BTree *t, int key, int *ids, int max) {
    int len = 0;
    const BTNode *n = t->root;
    while (n && len < max) {
        ids[len++] = n->id;
        int i = find_pos(n, key);
        if ((i < n->n && n->keys[i] == key) || n->leaf) break;
        n = n->kids[i];
    }
    return len;
}

int bt_height(const BTree *t) {
    int h = 1;
    for (const BTNode *n = t->root; !n->leaf; n = n->kids[0]) h++;
    return h;
}

static void dump_node(const BTNode *n, FILE *out) {
    fprintf(out, "{\"id\":%d,\"keys\":[", n->id);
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
    fputc('}', out);
}
