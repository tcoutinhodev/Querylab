#ifndef DBLENS_PLANNER_H
#define DBLENS_PLANNER_H

#include "sql.h"

#define PL_MAX_TABLES 16
#define PL_MAX_COLS   16

/* Estatisticas de uma coluna, como as que um motor real guarda (ANALYZE). */
typedef struct {
    const char *name;
    double ndistinct;       /* valores distintos */
    int has_range;          /* so para colunas numericas */
    double min, max;
    int indexed;            /* existe um indice (B-Tree) nesta coluna */
} ColStat;

typedef struct {
    const char *name;
    long nrows;
    int ncols;
    ColStat cols[PL_MAX_COLS];
} TableStat;

typedef struct { int ntables; TableStat tables[PL_MAX_TABLES]; } Catalog;

void catalog_demo(Catalog *c);                                /* users, orders, products, categories */
const TableStat *catalog_find(const Catalog *c, const char *table);
int  catalog_set_index(Catalog *c, const char *table_col, int on);  /* "orders.total"; 1 = ok */
void catalog_to_json(const Catalog *c, FILE *out);

typedef enum {
    PL_SEQ_SCAN, PL_INDEX_SCAN, PL_FILTER, PL_HASH_JOIN, PL_NESTED_LOOP,
    PL_INDEX_LOOKUP, PL_SORT, PL_LIMIT
} PlanKind;

typedef struct PlanNode {
    PlanKind kind;
    char detail[160];
    double cost;            /* custo acumulado (inclui os filhos) */
    double rows;            /* linhas estimadas na saida */
    int nkids;
    struct PlanNode *kid[2];
} PlanNode;

const char *plan_kind_name(PlanKind k);

/* Escolhe o plano mais barato. use_indexes = 0 ignora todos os indices (para comparar).
 * Em erro (tabela/coluna desconhecida) devolve 0 e escreve a mensagem em err. */
int  plan_select(const Catalog *cat, const SqlSelect *q, int use_indexes, SqlArena *arena,
                 PlanNode **out, char *err, size_t errsz);

void plan_to_json(const PlanNode *n, FILE *out);
void plan_print(const PlanNode *n, FILE *out);    /* texto indentado, estilo EXPLAIN */

#endif
