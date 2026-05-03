#include "parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *xstrdup(const char *s) {
    char *out = strdup(s);
    if (!out) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return out;
}

static void advance(Parser *parser) {
    token_free(&parser->current);
    parser->current = lexer_next(&parser->lexer);
}

void parser_init(Parser *parser, const char *source, const char *filename) {
    lexer_init(&parser->lexer, source, filename);
    parser->current.lexeme = NULL;
    parser->had_error = false;
    parser->current = lexer_next(&parser->lexer);
}

static void error_at(Parser *parser, const char *message) {
    fprintf(stderr, "%s:%d:%d: parse error: %s near '%s'\n",
            parser->lexer.filename, parser->current.line, parser->current.column,
            message, parser->current.lexeme);
    parser->had_error = true;
}

static bool match(Parser *parser, TokenKind kind) {
    if (parser->current.kind != kind) return false;
    advance(parser);
    return true;
}

static bool expect(Parser *parser, TokenKind kind, const char *message) {
    if (parser->current.kind == kind) {
        advance(parser);
        return true;
    }
    error_at(parser, message);
    return false;
}

static Expr *new_expr(ExprKind kind, int line) {
    Expr *expr = calloc(1, sizeof(*expr));
    if (!expr) exit(1);
    expr->kind = kind;
    expr->type_hint = TYPE_VOID;
    expr->line = line;
    return expr;
}

static Stmt *new_stmt(StmtKind kind, int line) {
    Stmt *stmt = calloc(1, sizeof(*stmt));
    if (!stmt) exit(1);
    stmt->kind = kind;
    stmt->line = line;
    return stmt;
}

static ExprList *expr_list_append(ExprList *list, Expr *expr) {
    ExprList *node = calloc(1, sizeof(*node));
    if (!node) exit(1);
    node->expr = expr;
    if (!list) return node;
    ExprList *tail = list;
    while (tail->next) tail = tail->next;
    tail->next = node;
    return list;
}

ValueType parse_type_name(const char *name) {
    if (strcmp(name, "int") == 0) return TYPE_INT;
    if (strcmp(name, "float") == 0 || strcmp(name, "double") == 0) return TYPE_DOUBLE;
    if (strcmp(name, "string") == 0 || strcmp(name, "str") == 0) return TYPE_STRING;
    if (strcmp(name, "bool") == 0) return TYPE_BOOL;
    return TYPE_VOID;
}

static Expr *parse_expression(Parser *parser);
static Stmt *parse_statement(Parser *parser);
static Stmt *parse_block(Parser *parser);
static Stmt *parse_for_post(Parser *parser);

static ExprList *parse_argument_list(Parser *parser) {
    ExprList *args = NULL;
    if (parser->current.kind == TOK_RPAREN) return args;
    do {
        args = expr_list_append(args, parse_expression(parser));
    } while (match(parser, TOK_COMMA));
    return args;
}

static Expr *parse_primary(Parser *parser) {
    int line = parser->current.line;
    if (parser->current.kind == TOK_INT) {
        Expr *expr = new_expr(EXPR_INT, line);
        expr->as.int_value = strtol(parser->current.lexeme, NULL, 10);
        advance(parser);
        return expr;
    }
    if (parser->current.kind == TOK_FLOAT) {
        Expr *expr = new_expr(EXPR_DOUBLE, line);
        expr->as.double_value = strtod(parser->current.lexeme, NULL);
        advance(parser);
        return expr;
    }
    if (parser->current.kind == TOK_STRING) {
        Expr *expr = new_expr(EXPR_STRING, line);
        expr->as.string_value = xstrdup(parser->current.lexeme);
        advance(parser);
        return expr;
    }
    if (parser->current.kind == TOK_IDENT) {
        char *name = xstrdup(parser->current.lexeme);
        advance(parser);
        if (match(parser, TOK_LPAREN)) {
            Expr *expr = new_expr(EXPR_CALL, line);
            expr->as.call.name = name;
            expr->as.call.args = parse_argument_list(parser);
            expect(parser, TOK_RPAREN, "expected ')' after call arguments");
            return expr;
        }
        Expr *expr = new_expr(EXPR_VAR, line);
        expr->as.var_name = name;
        return expr;
    }
    if (match(parser, TOK_LPAREN)) {
        Expr *expr = parse_expression(parser);
        expect(parser, TOK_RPAREN, "expected ')' after expression");
        return expr;
    }
    error_at(parser, "expected expression");
    return new_expr(EXPR_INT, line);
}

static int precedence(TokenKind kind) {
    switch (kind) {
        case TOK_EQ:
        case TOK_NEQ:
        case TOK_LT:
        case TOK_LTE:
        case TOK_GT:
        case TOK_GTE:
            return 10;
        case TOK_PLUS:
        case TOK_MINUS:
            return 20;
        case TOK_STAR:
        case TOK_SLASH:
            return 30;
        default:
            return -1;
    }
}

static Expr *parse_binary(Parser *parser, int min_prec) {
    Expr *left = parse_primary(parser);
    for (;;) {
        TokenKind op = parser->current.kind;
        int prec = precedence(op);
        if (prec < min_prec) break;
        int line = parser->current.line;
        advance(parser);
        Expr *right = parse_binary(parser, prec + 1);
        Expr *binary = new_expr(EXPR_BINARY, line);
        binary->as.binary.op = op;
        binary->as.binary.left = left;
        binary->as.binary.right = right;
        left = binary;
    }
    return left;
}

static Expr *parse_expression(Parser *parser) {
    return parse_binary(parser, 0);
}

static void consume_optional_semicolon(Parser *parser) {
    match(parser, TOK_SEMICOLON);
}

static Stmt *parse_let(Parser *parser) {
    int line = parser->current.line;
    expect(parser, TOK_LET, "expected 'let'");
    bool is_mutable = match(parser, TOK_MUT);
    Stmt *head = NULL;
    Stmt *tail = NULL;
    char **names = NULL;
    ValueType *types = NULL;
    size_t count = 0;
    do {
        if (parser->current.kind != TOK_IDENT) {
            error_at(parser, "expected variable name");
            break;
        }
        names = realloc(names, sizeof(char *) * (count + 1));
        types = realloc(types, sizeof(ValueType) * (count + 1));
        names[count++] = xstrdup(parser->current.lexeme);
        types[count - 1] = TYPE_VOID;
        advance(parser);
        if (match(parser, TOK_COLON)) {
            if (parser->current.kind != TOK_IDENT) error_at(parser, "expected type name");
            else types[count - 1] = parse_type_name(parser->current.lexeme);
            advance(parser);
        }
    } while (match(parser, TOK_COMMA));
    expect(parser, TOK_ASSIGN, "expected '=' in variable declaration");
    for (size_t i = 0; i < count; i++) {
        Stmt *stmt = new_stmt(STMT_LET, line);
        stmt->as.let_stmt.name = names[i];
        stmt->as.let_stmt.is_mutable = is_mutable;
        stmt->as.let_stmt.explicit_type = types[i];
        stmt->as.let_stmt.value = parse_expression(parser);
        if (!head) head = stmt;
        else tail->next = stmt;
        tail = stmt;
        if (i + 1 < count) expect(parser, TOK_COMMA, "expected ',' between initializer values");
    }
    free(names);
    free(types);
    consume_optional_semicolon(parser);
    return head ? head : new_stmt(STMT_LET, line);
}

static Stmt *parse_assignment_after_name(Parser *parser, char *name, int line, bool consume_semicolon) {
    if (parser->current.kind == TOK_ASSIGN || parser->current.kind == TOK_PLUS_ASSIGN ||
        parser->current.kind == TOK_MINUS_ASSIGN || parser->current.kind == TOK_STAR_ASSIGN ||
        parser->current.kind == TOK_SLASH_ASSIGN) {
        TokenKind op = parser->current.kind;
        advance(parser);
        Stmt *stmt = new_stmt(STMT_ASSIGN, line);
        stmt->as.assign_stmt.name = name;
        stmt->as.assign_stmt.op = op;
        stmt->as.assign_stmt.value = parse_expression(parser);
        if (consume_semicolon) consume_optional_semicolon(parser);
        return stmt;
    }
    if (parser->current.kind == TOK_PLUS_PLUS || parser->current.kind == TOK_MINUS_MINUS) {
        TokenKind op = parser->current.kind;
        advance(parser);
        Stmt *stmt = new_stmt(STMT_ASSIGN, line);
        stmt->as.assign_stmt.name = name;
        stmt->as.assign_stmt.op = op == TOK_PLUS_PLUS ? TOK_PLUS_ASSIGN : TOK_MINUS_ASSIGN;
        stmt->as.assign_stmt.value = new_expr(EXPR_INT, line);
        stmt->as.assign_stmt.value->as.int_value = 1;
        if (consume_semicolon) consume_optional_semicolon(parser);
        return stmt;
    }
    Expr *expr = new_expr(EXPR_VAR, line);
    expr->as.var_name = name;
    Stmt *stmt = new_stmt(STMT_EXPR, line);
    stmt->as.expr_stmt = expr;
    if (consume_semicolon) consume_optional_semicolon(parser);
    return stmt;
}

static Stmt *parse_print(Parser *parser, int line) {
    expect(parser, TOK_LPAREN, "expected '(' after print");
    Stmt *stmt = new_stmt(STMT_PRINT, line);
    stmt->as.print_args = parse_argument_list(parser);
    expect(parser, TOK_RPAREN, "expected ')' after print arguments");
    consume_optional_semicolon(parser);
    return stmt;
}

static Stmt *parse_assert(Parser *parser, int line) {
    expect(parser, TOK_LPAREN, "expected '(' after assert");
    Stmt *stmt = new_stmt(STMT_ASSERT, line);
    stmt->as.assert_stmt.condition = parse_expression(parser);
    if (match(parser, TOK_COMMA)) {
        if (parser->current.kind != TOK_STRING) {
            error_at(parser, "assert message must be a string literal");
        } else {
            stmt->as.assert_stmt.message = xstrdup(parser->current.lexeme);
            advance(parser);
        }
    }
    expect(parser, TOK_RPAREN, "expected ')' after assert");
    consume_optional_semicolon(parser);
    return stmt;
}

static Stmt *parse_if(Parser *parser) {
    int line = parser->current.line;
    expect(parser, TOK_IF, "expected 'if'");
    Expr *condition = parse_expression(parser);
    Stmt *then_body = parse_block(parser);
    Stmt *else_body = NULL;
    if (match(parser, TOK_ELSE)) {
        if (parser->current.kind == TOK_IF) {
            else_body = parse_if(parser);
        } else {
            else_body = parse_block(parser);
        }
    }
    Stmt *stmt = new_stmt(STMT_IF, line);
    stmt->as.if_stmt.condition = condition;
    stmt->as.if_stmt.then_body = then_body;
    stmt->as.if_stmt.else_body = else_body;
    return stmt;
}

static Stmt *parse_while(Parser *parser) {
    int line = parser->current.line;
    expect(parser, TOK_WHILE, "expected 'while'");
    if (match(parser, TOK_LPAREN)) {
        Expr *condition = parse_expression(parser);
        expect(parser, TOK_RPAREN, "expected ')' after while condition");
        Stmt *stmt = new_stmt(STMT_WHILE, line);
        stmt->as.while_stmt.condition = condition;
        stmt->as.while_stmt.body = parse_block(parser);
        return stmt;
    }
    Stmt *stmt = new_stmt(STMT_WHILE, line);
    stmt->as.while_stmt.condition = parse_expression(parser);
    stmt->as.while_stmt.body = parse_block(parser);
    return stmt;
}

static Stmt *parse_for(Parser *parser) {
    int line = parser->current.line;
    expect(parser, TOK_FOR, "expected 'for'");
    expect(parser, TOK_LPAREN, "expected '(' after for");

    Stmt *init = NULL;
    if (!match(parser, TOK_SEMICOLON)) {
        if (parser->current.kind == TOK_LET) {
            init = parse_let(parser);
        } else {
            init = parse_for_post(parser);
            expect(parser, TOK_SEMICOLON, "expected ';' after for initializer");
        }
    }

    Expr *condition = NULL;
    if (parser->current.kind != TOK_SEMICOLON) {
        condition = parse_expression(parser);
    }
    expect(parser, TOK_SEMICOLON, "expected ';' after for condition");

    Stmt *post = NULL;
    if (parser->current.kind != TOK_RPAREN) {
        post = parse_for_post(parser);
    }
    expect(parser, TOK_RPAREN, "expected ')' after for clause");

    Stmt *stmt = new_stmt(STMT_FOR, line);
    stmt->as.for_stmt.init = init;
    stmt->as.for_stmt.condition = condition;
    stmt->as.for_stmt.post = post;
    stmt->as.for_stmt.body = parse_block(parser);
    return stmt;
}

static Stmt *parse_switch(Parser *parser) {
    int line = parser->current.line;
    expect(parser, TOK_SWITCH, "expected 'switch'");
    Expr *value = parse_expression(parser);
    expect(parser, TOK_LBRACE, "expected '{' after switch value");

    SwitchCase *head = NULL;
    SwitchCase *tail = NULL;
    while (parser->current.kind != TOK_RBRACE && parser->current.kind != TOK_EOF) {
        expect(parser, TOK_CASE, "expected 'case'");
        SwitchCase *case_node = calloc(1, sizeof(*case_node));
        if (!case_node) exit(1);
        case_node->value = parse_expression(parser);
        case_node->body = parse_block(parser);
        if (!head) head = case_node;
        else tail->next = case_node;
        tail = case_node;
    }
    expect(parser, TOK_RBRACE, "expected '}' after switch");

    Stmt *stmt = new_stmt(STMT_SWITCH, line);
    stmt->as.switch_stmt.value = value;
    stmt->as.switch_stmt.cases = head;
    return stmt;
}

static Stmt *parse_for_post(Parser *parser) {
    if (parser->current.kind != TOK_IDENT) {
        error_at(parser, "expected for clause statement");
        return new_stmt(STMT_EXPR, parser->current.line);
    }
    int line = parser->current.line;
    char *name = xstrdup(parser->current.lexeme);
    advance(parser);
    return parse_assignment_after_name(parser, name, line, false);
}

static Stmt *parse_statement(Parser *parser) {
    if (parser->current.kind == TOK_LET) return parse_let(parser);
    if (parser->current.kind == TOK_IF) return parse_if(parser);
    if (parser->current.kind == TOK_WHILE) return parse_while(parser);
    if (parser->current.kind == TOK_FOR) return parse_for(parser);
    if (parser->current.kind == TOK_SWITCH) return parse_switch(parser);
    if (parser->current.kind == TOK_BREAK) {
        Stmt *stmt = new_stmt(STMT_BREAK, parser->current.line);
        advance(parser);
        consume_optional_semicolon(parser);
        return stmt;
    }
    if (parser->current.kind == TOK_RETURN) {
        Stmt *stmt = new_stmt(STMT_RETURN, parser->current.line);
        advance(parser);
        if (parser->current.kind != TOK_RBRACE) stmt->as.return_expr = parse_expression(parser);
        consume_optional_semicolon(parser);
        return stmt;
    }
    if (parser->current.kind == TOK_IDENT) {
        int line = parser->current.line;
        char *name = xstrdup(parser->current.lexeme);
        advance(parser);
        if (strcmp(name, "print") == 0 && parser->current.kind == TOK_LPAREN) {
            free(name);
            return parse_print(parser, line);
        }
        if (strcmp(name, "assert") == 0 && parser->current.kind == TOK_LPAREN) {
            free(name);
            return parse_assert(parser, line);
        }
        return parse_assignment_after_name(parser, name, line, true);
    }
    error_at(parser, "expected statement");
    advance(parser);
    return new_stmt(STMT_EXPR, parser->current.line);
}

static Stmt *parse_block(Parser *parser) {
    expect(parser, TOK_LBRACE, "expected '{'");
    Stmt *head = NULL;
    Stmt *tail = NULL;
    while (parser->current.kind != TOK_RBRACE && parser->current.kind != TOK_EOF) {
        Stmt *stmt = parse_statement(parser);
        if (!head) head = stmt;
        else tail->next = stmt;
        tail = stmt;
        while (tail && tail->next) tail = tail->next;
    }
    expect(parser, TOK_RBRACE, "expected '}'");
    return head;
}

static FunctionParam *parse_function_params(Parser *parser) {
    FunctionParam *head = NULL;
    FunctionParam *tail = NULL;
    if (parser->current.kind == TOK_RPAREN) return NULL;
    do {
        if (parser->current.kind != TOK_IDENT) {
            error_at(parser, "expected parameter name");
            return head;
        }
        FunctionParam *param = calloc(1, sizeof(*param));
        if (!param) exit(1);
        param->name = xstrdup(parser->current.lexeme);
        param->type = TYPE_INT;
        advance(parser);
        if (match(parser, TOK_COLON)) {
            if (parser->current.kind != TOK_IDENT) {
                error_at(parser, "expected parameter type");
            } else {
                ValueType type = parse_type_name(parser->current.lexeme);
                if (type == TYPE_VOID) error_at(parser, "unknown parameter type");
                else param->type = type;
                advance(parser);
            }
        }
        if (!head) head = param;
        else tail->next = param;
        tail = param;
    } while (match(parser, TOK_COMMA));
    return head;
}

static Function *parse_function(Parser *parser, bool is_exported) {
    expect(parser, TOK_FUNC, "expected 'func'");
    if (parser->current.kind != TOK_IDENT) {
        error_at(parser, "expected function name");
        return NULL;
    }
    Function *fn = calloc(1, sizeof(*fn));
    if (!fn) exit(1);
    fn->name = xstrdup(parser->current.lexeme);
    fn->is_exported = is_exported;
    advance(parser);
    expect(parser, TOK_LPAREN, "expected '(' after function name");
    fn->params = parse_function_params(parser);
    expect(parser, TOK_RPAREN, "expected ')' after function parameters");
    fn->return_type = TYPE_INT;
    if (match(parser, TOK_COLON)) {
        if (parser->current.kind != TOK_IDENT) {
            error_at(parser, "expected function return type");
        } else {
            ValueType type = parse_type_name(parser->current.lexeme);
            if (type == TYPE_VOID) error_at(parser, "unknown function return type");
            else fn->return_type = type;
            advance(parser);
        }
    }
    fn->body = parse_block(parser);
    return fn;
}

Program *parse_program(Parser *parser) {
    Program *program = calloc(1, sizeof(*program));
    if (!program) exit(1);
    Function *tail = NULL;
    Import *import_tail = NULL;
    while (parser->current.kind != TOK_EOF) {
        if (match(parser, TOK_IMPORT)) {
            if (parser->current.kind == TOK_STRING) {
                Import *import = calloc(1, sizeof(*import));
                if (!import) exit(1);
                import->path = xstrdup(parser->current.lexeme);
                if (!program->imports) program->imports = import;
                else import_tail->next = import;
                import_tail = import;
                advance(parser);
            } else {
                error_at(parser, "expected import path string");
            }
            consume_optional_semicolon(parser);
            continue;
        }
        bool is_exported = match(parser, TOK_EXPORT);
        Function *fn = parse_function(parser, is_exported);
        if (fn) {
            if (!program->functions) program->functions = fn;
            else tail->next = fn;
            tail = fn;
        }
    }
    if (parser->had_error) {
        program_free(program);
        return NULL;
    }
    token_free(&parser->current);
    return program;
}

static void expr_free(Expr *expr);
static void switch_case_free(SwitchCase *case_node);
static void expr_list_free(ExprList *list) {
    while (list) {
        ExprList *next = list->next;
        expr_free(list->expr);
        free(list);
        list = next;
    }
}

static void stmt_free(Stmt *stmt) {
    while (stmt) {
        Stmt *next = stmt->next;
        switch (stmt->kind) {
            case STMT_LET:
                free(stmt->as.let_stmt.name);
                expr_free(stmt->as.let_stmt.value);
                break;
            case STMT_ASSIGN:
                free(stmt->as.assign_stmt.name);
                expr_free(stmt->as.assign_stmt.value);
                break;
            case STMT_PRINT:
                expr_list_free(stmt->as.print_args);
                break;
            case STMT_ASSERT:
                expr_free(stmt->as.assert_stmt.condition);
                free(stmt->as.assert_stmt.message);
                break;
            case STMT_EXPR:
                expr_free(stmt->as.expr_stmt);
                break;
            case STMT_RETURN:
                expr_free(stmt->as.return_expr);
                break;
            case STMT_IF:
                expr_free(stmt->as.if_stmt.condition);
                stmt_free(stmt->as.if_stmt.then_body);
                stmt_free(stmt->as.if_stmt.else_body);
                break;
            case STMT_WHILE:
                expr_free(stmt->as.while_stmt.condition);
                stmt_free(stmt->as.while_stmt.body);
                break;
            case STMT_FOR:
                stmt_free(stmt->as.for_stmt.init);
                expr_free(stmt->as.for_stmt.condition);
                stmt_free(stmt->as.for_stmt.post);
                stmt_free(stmt->as.for_stmt.body);
                break;
            case STMT_SWITCH:
                expr_free(stmt->as.switch_stmt.value);
                switch_case_free(stmt->as.switch_stmt.cases);
                break;
            case STMT_BREAK:
                break;
        }
        free(stmt);
        stmt = next;
    }
}

static void expr_free(Expr *expr) {
    if (!expr) return;
    switch (expr->kind) {
        case EXPR_STRING:
            free(expr->as.string_value);
            break;
        case EXPR_VAR:
            free(expr->as.var_name);
            break;
        case EXPR_BINARY:
            expr_free(expr->as.binary.left);
            expr_free(expr->as.binary.right);
            break;
        case EXPR_CALL:
            free(expr->as.call.name);
            expr_list_free(expr->as.call.args);
            break;
        default:
            break;
    }
    free(expr);
}

static void switch_case_free(SwitchCase *case_node) {
    while (case_node) {
        SwitchCase *next = case_node->next;
        expr_free(case_node->value);
        stmt_free(case_node->body);
        free(case_node);
        case_node = next;
    }
}

void program_free(Program *program) {
    if (!program) return;
    Import *import = program->imports;
    while (import) {
        Import *next = import->next;
        free(import->path);
        free(import);
        import = next;
    }
    Function *fn = program->functions;
    while (fn) {
        Function *next = fn->next;
        FunctionParam *param = fn->params;
        while (param) {
            FunctionParam *param_next = param->next;
            free(param->name);
            free(param);
            param = param_next;
        }
        free(fn->name);
        stmt_free(fn->body);
        free(fn);
        fn = next;
    }
    free(program);
}
