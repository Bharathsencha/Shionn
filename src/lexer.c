#include "lexer.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *copy_span(const char *start, size_t len) {
    char *out = malloc(len + 1);
    if (!out) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    memcpy(out, start, len);
    out[len] = '\0';
    return out;
}

void lexer_init(Lexer *lexer, const char *source, const char *filename) {
    lexer->source = source;
    lexer->filename = filename;
    lexer->pos = 0;
    lexer->line = 1;
    lexer->column = 1;
}

static char peek(Lexer *lexer) {
    return lexer->source[lexer->pos];
}

static char peek_next(Lexer *lexer) {
    char c = lexer->source[lexer->pos];
    return c ? lexer->source[lexer->pos + 1] : '\0';
}

static char advance(Lexer *lexer) {
    char c = lexer->source[lexer->pos++];
    if (c == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    return c;
}

static void skip_ws_and_comments(Lexer *lexer) {
    for (;;) {
        while (isspace((unsigned char)peek(lexer))) {
            advance(lexer);
        }
        if (peek(lexer) == '/' && peek_next(lexer) == '/') {
            while (peek(lexer) && peek(lexer) != '\n') {
                advance(lexer);
            }
            continue;
        }
        if (peek(lexer) == '/' && peek_next(lexer) == '*') {
            advance(lexer);
            advance(lexer);
            while (peek(lexer) && !(peek(lexer) == '*' && peek_next(lexer) == '/')) {
                advance(lexer);
            }
            if (peek(lexer)) {
                advance(lexer);
                advance(lexer);
            }
            continue;
        }
        break;
    }
}

static Token make_token(TokenKind kind, char *lexeme, int line, int column) {
    Token token;
    token.kind = kind;
    token.lexeme = lexeme;
    token.line = line;
    token.column = column;
    return token;
}

static TokenKind keyword_kind(const char *text) {
    if (strcmp(text, "let") == 0) return TOK_LET;
    if (strcmp(text, "mut") == 0) return TOK_MUT;
    if (strcmp(text, "func") == 0) return TOK_FUNC;
    if (strcmp(text, "export") == 0) return TOK_EXPORT;
    if (strcmp(text, "import") == 0) return TOK_IMPORT;
    if (strcmp(text, "if") == 0) return TOK_IF;
    if (strcmp(text, "else") == 0) return TOK_ELSE;
    if (strcmp(text, "while") == 0) return TOK_WHILE;
    if (strcmp(text, "for") == 0) return TOK_FOR;
    if (strcmp(text, "switch") == 0) return TOK_SWITCH;
    if (strcmp(text, "case") == 0) return TOK_CASE;
    if (strcmp(text, "break") == 0) return TOK_BREAK;
    if (strcmp(text, "return") == 0) return TOK_RETURN;
    return TOK_IDENT;
}

Token lexer_next(Lexer *lexer) {
    skip_ws_and_comments(lexer);
    int line = lexer->line;
    int column = lexer->column;
    char c = peek(lexer);
    if (!c) {
        return make_token(TOK_EOF, copy_span("", 0), line, column);
    }
    if (isalpha((unsigned char)c) || c == '_') {
        const char *start = lexer->source + lexer->pos;
        while (isalnum((unsigned char)peek(lexer)) || peek(lexer) == '_') {
            advance(lexer);
        }
        char *text = copy_span(start, (size_t)(lexer->source + lexer->pos - start));
        return make_token(keyword_kind(text), text, line, column);
    }
    if (isdigit((unsigned char)c)) {
        const char *start = lexer->source + lexer->pos;
        bool is_float = false;
        while (isdigit((unsigned char)peek(lexer))) advance(lexer);
        if (peek(lexer) == '.' && isdigit((unsigned char)peek_next(lexer))) {
            is_float = true;
            advance(lexer);
            while (isdigit((unsigned char)peek(lexer))) advance(lexer);
        }
        return make_token(is_float ? TOK_FLOAT : TOK_INT,
                          copy_span(start, (size_t)(lexer->source + lexer->pos - start)),
                          line, column);
    }
    if (c == '"') {
        advance(lexer);
        const char *start = lexer->source + lexer->pos;
        while (peek(lexer) && peek(lexer) != '"') {
            if (peek(lexer) == '\\' && peek_next(lexer)) advance(lexer);
            advance(lexer);
        }
        char *text = copy_span(start, (size_t)(lexer->source + lexer->pos - start));
        if (peek(lexer) == '"') advance(lexer);
        return make_token(TOK_STRING, text, line, column);
    }
    advance(lexer);
    switch (c) {
        case '(': return make_token(TOK_LPAREN, copy_span("(", 1), line, column);
        case ')': return make_token(TOK_RPAREN, copy_span(")", 1), line, column);
        case '{': return make_token(TOK_LBRACE, copy_span("{", 1), line, column);
        case '}': return make_token(TOK_RBRACE, copy_span("}", 1), line, column);
        case ',': return make_token(TOK_COMMA, copy_span(",", 1), line, column);
        case ':': return make_token(TOK_COLON, copy_span(":", 1), line, column);
        case ';': return make_token(TOK_SEMICOLON, copy_span(";", 1), line, column);
        case '+':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_PLUS_ASSIGN, copy_span("+=", 2), line, column); }
            if (peek(lexer) == '+') { advance(lexer); return make_token(TOK_PLUS_PLUS, copy_span("++", 2), line, column); }
            return make_token(TOK_PLUS, copy_span("+", 1), line, column);
        case '-':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_MINUS_ASSIGN, copy_span("-=", 2), line, column); }
            if (peek(lexer) == '-') { advance(lexer); return make_token(TOK_MINUS_MINUS, copy_span("--", 2), line, column); }
            return make_token(TOK_MINUS, copy_span("-", 1), line, column);
        case '*':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_STAR_ASSIGN, copy_span("*=", 2), line, column); }
            return make_token(TOK_STAR, copy_span("*", 1), line, column);
        case '/':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_SLASH_ASSIGN, copy_span("/=", 2), line, column); }
            return make_token(TOK_SLASH, copy_span("/", 1), line, column);
        case '=':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_EQ, copy_span("==", 2), line, column); }
            return make_token(TOK_ASSIGN, copy_span("=", 1), line, column);
        case '!':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_NEQ, copy_span("!=", 2), line, column); }
            break;
        case '<':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_LTE, copy_span("<=", 2), line, column); }
            return make_token(TOK_LT, copy_span("<", 1), line, column);
        case '>':
            if (peek(lexer) == '=') { advance(lexer); return make_token(TOK_GTE, copy_span(">=", 2), line, column); }
            return make_token(TOK_GT, copy_span(">", 1), line, column);
    }
    return make_token(TOK_EOF, copy_span("", 0), line, column);
}

const char *token_kind_name(TokenKind kind) {
    switch (kind) {
        case TOK_EOF: return "end of file";
        case TOK_IDENT: return "identifier";
        case TOK_INT: return "integer";
        case TOK_FLOAT: return "float";
        case TOK_STRING: return "string";
        case TOK_LET: return "let";
        case TOK_MUT: return "mut";
        case TOK_FUNC: return "func";
        case TOK_EXPORT: return "export";
        case TOK_IMPORT: return "import";
        case TOK_IF: return "if";
        case TOK_ELSE: return "else";
        case TOK_WHILE: return "while";
        case TOK_FOR: return "for";
        case TOK_SWITCH: return "switch";
        case TOK_CASE: return "case";
        case TOK_BREAK: return "break";
        case TOK_RETURN: return "return";
        default: return "token";
    }
}

void token_free(Token *token) {
    free(token->lexeme);
    token->lexeme = NULL;
}
