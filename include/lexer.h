#ifndef SHIONN_LEXER_H
#define SHIONN_LEXER_H

#include <stddef.h>

typedef enum {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_INT,
    TOK_FLOAT,
    TOK_STRING,

    TOK_LET,
    TOK_MUT,
    TOK_FUNC,
    TOK_EXPORT,
    TOK_IMPORT,
    TOK_IF,
    TOK_ELSE,
    TOK_WHILE,
    TOK_FOR,
    TOK_SWITCH,
    TOK_CASE,
    TOK_BREAK,
    TOK_RETURN,

    TOK_LPAREN,
    TOK_RPAREN,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_COMMA,
    TOK_COLON,
    TOK_SEMICOLON,

    TOK_PLUS,
    TOK_MINUS,
    TOK_STAR,
    TOK_SLASH,
    TOK_ASSIGN,
    TOK_PLUS_ASSIGN,
    TOK_MINUS_ASSIGN,
    TOK_STAR_ASSIGN,
    TOK_SLASH_ASSIGN,
    TOK_PLUS_PLUS,
    TOK_MINUS_MINUS,

    TOK_EQ,
    TOK_NEQ,
    TOK_LT,
    TOK_LTE,
    TOK_GT,
    TOK_GTE
} TokenKind;

typedef struct {
    TokenKind kind;
    char *lexeme;
    int line;
    int column;
} Token;

typedef struct {
    const char *source;
    const char *filename;
    size_t pos;
    int line;
    int column;
} Lexer;

void lexer_init(Lexer *lexer, const char *source, const char *filename);
Token lexer_next(Lexer *lexer);
const char *token_kind_name(TokenKind kind);
void token_free(Token *token);

#endif
