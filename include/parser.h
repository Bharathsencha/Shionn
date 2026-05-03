#ifndef SHIONN_PARSER_H
#define SHIONN_PARSER_H

#include "lexer.h"
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    TYPE_VOID,
    TYPE_INT,
    TYPE_DOUBLE,
    TYPE_STRING,
    TYPE_BOOL
} ValueType;

typedef enum {
    EXPR_INT,
    EXPR_DOUBLE,
    EXPR_STRING,
    EXPR_VAR,
    EXPR_BINARY,
    EXPR_CALL
} ExprKind;

typedef struct Expr Expr;
typedef struct ExprList ExprList;
typedef struct Stmt Stmt;
typedef struct SwitchCase SwitchCase;
typedef struct Function Function;
typedef struct FunctionParam FunctionParam;
typedef struct Import Import;

struct ExprList {
    Expr *expr;
    ExprList *next;
};

struct Expr {
    ExprKind kind;
    ValueType type_hint;
    int line;
    union {
        long int_value;
        double double_value;
        char *string_value;
        char *var_name;
        struct {
            TokenKind op;
            Expr *left;
            Expr *right;
        } binary;
        struct {
            char *name;
            ExprList *args;
        } call;
    } as;
};

typedef enum {
    STMT_LET,
    STMT_ASSIGN,
    STMT_PRINT,
    STMT_ASSERT,
    STMT_EXPR,
    STMT_RETURN,
    STMT_IF,
    STMT_WHILE,
    STMT_FOR,
    STMT_SWITCH,
    STMT_BREAK
} StmtKind;

struct SwitchCase {
    Expr *value;
    Stmt *body;
    SwitchCase *next;
};

struct Stmt {
    StmtKind kind;
    int line;
    Stmt *next;
    union {
        struct {
            char *name;
            bool is_mutable;
            ValueType explicit_type;
            Expr *value;
        } let_stmt;
        struct {
            char *name;
            TokenKind op;
            Expr *value;
        } assign_stmt;
        ExprList *print_args;
        struct {
            Expr *condition;
            char *message;
        } assert_stmt;
        Expr *expr_stmt;
        Expr *return_expr;
        struct {
            Expr *condition;
            Stmt *then_body;
            Stmt *else_body;
        } if_stmt;
        struct {
            Expr *condition;
            Stmt *body;
        } while_stmt;
        struct {
            Stmt *init;
            Expr *condition;
            Stmt *post;
            Stmt *body;
        } for_stmt;
        struct {
            Expr *value;
            SwitchCase *cases;
        } switch_stmt;
    } as;
};

struct FunctionParam {
    char *name;
    ValueType type;
    FunctionParam *next;
};

struct Function {
    char *name;
    bool is_exported;
    ValueType return_type;
    FunctionParam *params;
    Stmt *body;
    Function *next;
};

struct Import {
    char *path;
    Import *next;
};

typedef struct {
    Import *imports;
    Function *functions;
} Program;

typedef struct {
    Lexer lexer;
    Token current;
    bool had_error;
} Parser;

void parser_init(Parser *parser, const char *source, const char *filename);
Program *parse_program(Parser *parser);
void program_free(Program *program);
ValueType parse_type_name(const char *name);

#endif
