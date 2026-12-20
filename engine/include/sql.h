#ifndef DBLENS_SQL_H
#define DBLENS_SQL_H

#include <stddef.h>
#include <stdio.h>

/* Limites fixos: mantem a AST simples (tudo vive numa arena). */
#define SQL_MAX_COLS  32
#define SQL_MAX_ITEMS 32
#define SQL_MAX_JOINS 8
#define SQL_MAX_ORDER 8
#define SQL_MAX_ROWS  64

/* Arena: todos os nos da AST e strings vivem aqui. Um unico sql_arena_free liberta tudo. */
typedef struct SqlArena { struct SqlChunk *head; } SqlArena;
void sql_arena_init(SqlArena *a);
void sql_arena_free(SqlArena *a);

typedef enum { EX_COL, EX_NUM, EX_STR, EX_NULL, EX_BIN, EX_NOT } SqlExprKind;
typedef enum { OP_AND, OP_OR, OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE } SqlBinOp;

typedef struct SqlExpr {
    SqlExprKind kind;
    SqlBinOp op;                    /* EX_BIN */
    const char *table, *name;       /* EX_COL (table pode ser NULL); name "*" para t.* */
    double num;                     /* EX_NUM */
    const char *str;                /* EX_STR */
    struct SqlExpr *l, *r;          /* EX_BIN (l, r) e EX_NOT (l) */
} SqlExpr;

typedef struct { const char *name, *alias; } SqlTableRef;
typedef struct { SqlTableRef table; SqlExpr *on; } SqlJoin;
typedef struct { int star; const char *star_table; SqlExpr *expr; const char *alias; } SqlSelItem;
typedef struct { SqlExpr *expr; int desc; } SqlOrder;

typedef struct {
    int n_items;  SqlSelItem items[SQL_MAX_ITEMS];
    SqlTableRef from;
    int n_joins;  SqlJoin joins[SQL_MAX_JOINS];
    SqlExpr *where;
    int n_order;  SqlOrder order[SQL_MAX_ORDER];
    long limit;   /* -1 = sem limite */
} SqlSelect;

typedef struct { const char *name, *type; int primary_key, not_null; } SqlColDef;
typedef struct { const char *table; int n_cols; SqlColDef cols[SQL_MAX_COLS]; } SqlCreate;

typedef struct {
    const char *table;
    int n_cols;  const char *cols[SQL_MAX_COLS];      /* n_cols == 0: todas as colunas */
    int n_rows;  int row_len[SQL_MAX_ROWS];
    SqlExpr *rows[SQL_MAX_ROWS][SQL_MAX_COLS];
} SqlInsert;

typedef enum { ST_SELECT, ST_INSERT, ST_CREATE } SqlStmtKind;
typedef struct {
    SqlStmtKind kind;
    union { SqlSelect select; SqlInsert insert; SqlCreate create; } u;
} SqlStmt;

/* Faz o parse de uma instrucao. Devolve 1 em sucesso (*out aponta para a arena).
 * Em erro devolve 0 e escreve em err uma mensagem com linha e coluna. */
int  sql_parse(const char *src, SqlArena *arena, SqlStmt **out, char *err, size_t errsz);

void sql_expr_print(const SqlExpr *e, FILE *out);   /* SQL legivel para um FILE */
void sql_expr_str(const SqlExpr *e, char *buf, size_t n); /* ...ou para um buffer */
void *sql_arena_alloc(SqlArena *a, size_t n);       /* memoria zerada, libertada com a arena */
void sql_stmt_to_json(const SqlStmt *s, FILE *out); /* AST em JSON, para o frontend */

#endif
