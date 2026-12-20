#ifndef DBLENS_BTREE_H
#define DBLENS_BTREE_H

#include <stddef.h>
#include <stdio.h>

/* Maximo de chaves por no. Pequeno de proposito: os splits sao faceis de ver. */
#define BT_MAX_KEYS 3
/* Minimo de chaves num no que nao e a raiz (arvore 2-3-4: grau minimo 2). */
#define BT_MIN_KEYS 1

typedef struct BTNode {
    int id;                                 /* id estavel, usado pela animacao */
    int n;                                  /* numero de chaves em uso */
    int leaf;                               /* 1 se for folha */
    int keys[BT_MAX_KEYS + 1];              /* +1: espaco temporario antes do split */
    struct BTNode *kids[BT_MAX_KEYS + 2];
} BTNode;

typedef struct {
    BTNode *root;
    size_t count;   /* chaves inseridas */
    size_t splits;  /* splits realizados (util para a visualizacao) */
    int next_id;    /* proximo id de no */
} BTree;

void bt_init(BTree *t);
void bt_free(BTree *t);
int  bt_insert(BTree *t, int key);          /* 1 = inserida, 0 = duplicada */
int  bt_delete(BTree *t, int key);          /* 1 = removida, 0 = nao existia */
int  bt_search(const BTree *t, int key);    /* 1 = existe */
int  bt_height(const BTree *t);
/* Escreve em ids[] os nos visitados ate encontrar a chave (ou a folha). Devolve quantos. */
int  bt_search_path(const BTree *t, int key, int *ids, int max);
void bt_dump_json(const BTree *t, FILE *out); /* estado da arvore, para o frontend */

#endif
