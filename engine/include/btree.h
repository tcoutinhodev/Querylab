#ifndef DBLENS_BTREE_H
#define DBLENS_BTREE_H

#include <stddef.h>
#include <stdio.h>

/* Maximo de chaves por no. Pequeno de proposito: os splits sao faceis de ver. */
#define BT_MAX_KEYS 3

typedef struct BTNode {
    int n;                                  /* numero de chaves em uso */
    int leaf;                               /* 1 se for folha */
    int keys[BT_MAX_KEYS + 1];              /* +1: espaco temporario antes do split */
    struct BTNode *kids[BT_MAX_KEYS + 2];
} BTNode;

typedef struct {
    BTNode *root;
    size_t count;   /* chaves inseridas */
    size_t splits;  /* splits realizados (util para a visualizacao) */
} BTree;

void bt_init(BTree *t);
void bt_free(BTree *t);
int  bt_insert(BTree *t, int key);          /* 1 = inserida, 0 = duplicada */
int  bt_search(const BTree *t, int key);    /* 1 = existe */
int  bt_height(const BTree *t);
void bt_dump_json(const BTree *t, FILE *out); /* estado da arvore, para o frontend */

#endif
