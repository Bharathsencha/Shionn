#include "codegen.h"

#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct Symbol {
    char *name;
    ValueType type;
    int is_mutable;
    LLVMValueRef alloca_value;
    struct Symbol *next;
} Symbol;

typedef struct BreakTarget {
    LLVMBasicBlockRef block;
    struct BreakTarget *prev;
} BreakTarget;

typedef struct {
    LLVMModuleRef module;
    LLVMBuilderRef builder;
    LLVMContextRef context;
    LLVMValueRef printf_fn;
    LLVMValueRef exit_fn;
    LLVMValueRef current_fn;
    Symbol *symbols;
    BreakTarget *break_targets;
    Program *program;
    const char *source_path;
    int had_error;
} Codegen;

typedef struct {
    LLVMValueRef value;
    ValueType type;
} TypedValue;

typedef struct {
    const char *language_name;
    const char *runtime_name;
    ValueType return_type;
    ValueType args[3];
    unsigned arg_count;
} RuntimeBuiltin;

static const RuntimeBuiltin runtime_builtins[] = {
    {"abs", "shionn_math_abs", TYPE_INT, {TYPE_INT}, 1},
    {"min", "shionn_math_min", TYPE_INT, {TYPE_INT, TYPE_INT}, 2},
    {"max", "shionn_math_max", TYPE_INT, {TYPE_INT, TYPE_INT}, 2},
    {"sqrt", "shionn_math_sqrt", TYPE_DOUBLE, {TYPE_DOUBLE}, 1},
    {"pow", "shionn_math_pow", TYPE_DOUBLE, {TYPE_DOUBLE, TYPE_DOUBLE}, 2},
    {"len", "shionn_string_len", TYPE_INT, {TYPE_STRING}, 1},
    {"str_eq", "shionn_string_eq", TYPE_BOOL, {TYPE_STRING, TYPE_STRING}, 2},
    {"str_concat", "shionn_string_concat", TYPE_STRING, {TYPE_STRING, TYPE_STRING}, 2},
};

static const size_t runtime_builtin_count = sizeof(runtime_builtins) / sizeof(runtime_builtins[0]);

static LLVMTypeRef llvm_type(Codegen *cg, ValueType type) {
    switch (type) {
        case TYPE_DOUBLE: return LLVMDoubleTypeInContext(cg->context);
        case TYPE_STRING: return LLVMPointerType(LLVMInt8TypeInContext(cg->context), 0);
        case TYPE_BOOL: return LLVMInt1TypeInContext(cg->context);
        case TYPE_INT:
        default: return LLVMInt64TypeInContext(cg->context);
    }
}

static char *xstrdup(const char *s) {
    char *out = strdup(s);
    if (!out) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return out;
}

static void codegen_error(Codegen *cg, int line, const char *message) {
    fprintf(stderr, "%s:%d: codegen error: %s\n", cg->source_path, line, message);
    cg->had_error = 1;
}

static Symbol *find_symbol(Codegen *cg, const char *name) {
    for (Symbol *sym = cg->symbols; sym; sym = sym->next) {
        if (strcmp(sym->name, name) == 0) return sym;
    }
    return NULL;
}

static LLVMValueRef create_entry_alloca(Codegen *cg, const char *name, ValueType type) {
    LLVMBasicBlockRef entry = LLVMGetEntryBasicBlock(cg->current_fn);
    LLVMBuilderRef tmp = LLVMCreateBuilderInContext(cg->context);
    LLVMValueRef first = LLVMGetFirstInstruction(entry);
    if (first) LLVMPositionBuilderBefore(tmp, first);
    else LLVMPositionBuilderAtEnd(tmp, entry);
    LLVMValueRef alloca_value = LLVMBuildAlloca(tmp, llvm_type(cg, type), name);
    LLVMDisposeBuilder(tmp);
    return alloca_value;
}

static Symbol *add_symbol(Codegen *cg, const char *name, ValueType type, int is_mutable) {
    Symbol *existing = find_symbol(cg, name);
    if (existing) return existing;
    Symbol *sym = calloc(1, sizeof(*sym));
    if (!sym) exit(1);
    sym->name = xstrdup(name);
    sym->type = type;
    sym->is_mutable = is_mutable;
    sym->alloca_value = create_entry_alloca(cg, name, type);
    sym->next = cg->symbols;
    cg->symbols = sym;
    return sym;
}

static void free_symbols(Symbol *symbols) {
    while (symbols) {
        Symbol *next = symbols->next;
        free(symbols->name);
        free(symbols);
        symbols = next;
    }
}

static int ensure_dir(const char *path) {
    if (mkdir(path, 0775) == 0) return 0;
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return 0;
    perror(path);
    return 1;
}

static int ensure_parent_dirs(const char *path) {
    char *copy = xstrdup(path);
    for (char *p = copy + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (ensure_dir(copy) != 0) {
            free(copy);
            return 1;
        }
        *p = '/';
    }
    free(copy);
    return 0;
}

static void push_break_target(Codegen *cg, LLVMBasicBlockRef block) {
    BreakTarget *target = calloc(1, sizeof(*target));
    if (!target) exit(1);
    target->block = block;
    target->prev = cg->break_targets;
    cg->break_targets = target;
}

static void pop_break_target(Codegen *cg) {
    BreakTarget *target = cg->break_targets;
    if (!target) return;
    cg->break_targets = target->prev;
    free(target);
}

static LLVMValueRef as_bool(Codegen *cg, TypedValue value) {
    if (value.type == TYPE_BOOL) return value.value;
    if (value.type == TYPE_DOUBLE) {
        return LLVMBuildFCmp(cg->builder, LLVMRealONE, value.value,
                             LLVMConstReal(LLVMDoubleTypeInContext(cg->context), 0.0), "tobool");
    }
    if (value.type == TYPE_STRING) {
        return LLVMBuildICmp(cg->builder, LLVMIntNE, value.value,
                             LLVMConstNull(LLVMPointerType(LLVMInt8TypeInContext(cg->context), 0)), "tobool");
    }
    return LLVMBuildICmp(cg->builder, LLVMIntNE, value.value,
                         LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), "tobool");
}

static LLVMValueRef default_value(Codegen *cg, ValueType type) {
    if (type == TYPE_DOUBLE) {
        return LLVMConstReal(LLVMDoubleTypeInContext(cg->context), 0.0);
    }
    if (type == TYPE_STRING) {
        return LLVMConstNull(LLVMPointerType(LLVMInt8TypeInContext(cg->context), 0));
    }
    if (type == TYPE_BOOL) {
        return LLVMConstInt(LLVMInt1TypeInContext(cg->context), 0, 0);
    }
    return LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1);
}

static TypedValue cast_value(Codegen *cg, TypedValue value, ValueType target) {
    if (value.type == target) return value;
    if (target == TYPE_DOUBLE && value.type == TYPE_INT) {
        value.value = LLVMBuildSIToFP(cg->builder, value.value, LLVMDoubleTypeInContext(cg->context), "todouble");
        value.type = TYPE_DOUBLE;
    } else if (target == TYPE_INT && value.type == TYPE_BOOL) {
        value.value = LLVMBuildZExt(cg->builder, value.value, LLVMInt64TypeInContext(cg->context), "toint");
        value.type = TYPE_INT;
    } else if (target == TYPE_BOOL) {
        value.value = as_bool(cg, value);
        value.type = TYPE_BOOL;
    }
    return value;
}

static TypedValue codegen_expr(Codegen *cg, Expr *expr);

static const RuntimeBuiltin *find_runtime_builtin(const char *name) {
    for (size_t i = 0; i < runtime_builtin_count; i++) {
        if (strcmp(runtime_builtins[i].language_name, name) == 0) {
            return &runtime_builtins[i];
        }
    }
    return NULL;
}

static unsigned expr_list_count(ExprList *args) {
    unsigned count = 0;
    for (; args; args = args->next) count++;
    return count;
}

static unsigned param_list_count(FunctionParam *params) {
    unsigned count = 0;
    for (; params; params = params->next) count++;
    return count;
}

static Function *find_function_decl(Codegen *cg, const char *name) {
    for (Function *fn = cg->program->functions; fn; fn = fn->next) {
        if (strcmp(fn->name, name) == 0) return fn;
    }
    return NULL;
}

static TypedValue codegen_binary(Codegen *cg, Expr *expr) {
    TypedValue left = codegen_expr(cg, expr->as.binary.left);
    TypedValue right = codegen_expr(cg, expr->as.binary.right);
    TokenKind op = expr->as.binary.op;
    int use_double = left.type == TYPE_DOUBLE || right.type == TYPE_DOUBLE;
    if (use_double) {
        left = cast_value(cg, left, TYPE_DOUBLE);
        right = cast_value(cg, right, TYPE_DOUBLE);
    }
    if (op == TOK_EQ || op == TOK_NEQ || op == TOK_LT || op == TOK_LTE || op == TOK_GT || op == TOK_GTE) {
        LLVMValueRef value;
        if (use_double) {
            LLVMRealPredicate pred = LLVMRealOEQ;
            if (op == TOK_NEQ) pred = LLVMRealONE;
            else if (op == TOK_LT) pred = LLVMRealOLT;
            else if (op == TOK_LTE) pred = LLVMRealOLE;
            else if (op == TOK_GT) pred = LLVMRealOGT;
            else if (op == TOK_GTE) pred = LLVMRealOGE;
            value = LLVMBuildFCmp(cg->builder, pred, left.value, right.value, "cmptmp");
        } else {
            LLVMIntPredicate pred = LLVMIntEQ;
            if (op == TOK_NEQ) pred = LLVMIntNE;
            else if (op == TOK_LT) pred = LLVMIntSLT;
            else if (op == TOK_LTE) pred = LLVMIntSLE;
            else if (op == TOK_GT) pred = LLVMIntSGT;
            else if (op == TOK_GTE) pred = LLVMIntSGE;
            value = LLVMBuildICmp(cg->builder, pred, left.value, right.value, "cmptmp");
        }
        return (TypedValue){value, TYPE_BOOL};
    }
    if (use_double) {
        if (op == TOK_PLUS) return (TypedValue){LLVMBuildFAdd(cg->builder, left.value, right.value, "addtmp"), TYPE_DOUBLE};
        if (op == TOK_MINUS) return (TypedValue){LLVMBuildFSub(cg->builder, left.value, right.value, "subtmp"), TYPE_DOUBLE};
        if (op == TOK_STAR) return (TypedValue){LLVMBuildFMul(cg->builder, left.value, right.value, "multmp"), TYPE_DOUBLE};
        if (op == TOK_SLASH) return (TypedValue){LLVMBuildFDiv(cg->builder, left.value, right.value, "divtmp"), TYPE_DOUBLE};
    } else {
        if (op == TOK_PLUS) return (TypedValue){LLVMBuildAdd(cg->builder, left.value, right.value, "addtmp"), TYPE_INT};
        if (op == TOK_MINUS) return (TypedValue){LLVMBuildSub(cg->builder, left.value, right.value, "subtmp"), TYPE_INT};
        if (op == TOK_STAR) return (TypedValue){LLVMBuildMul(cg->builder, left.value, right.value, "multmp"), TYPE_INT};
        if (op == TOK_SLASH) return (TypedValue){LLVMBuildSDiv(cg->builder, left.value, right.value, "divtmp"), TYPE_INT};
    }
    codegen_error(cg, expr->line, "unsupported binary operator");
    return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
}

static LLVMValueRef find_function_value(Codegen *cg, const char *name) {
    return LLVMGetNamedFunction(cg->module, name);
}

static TypedValue codegen_runtime_call(Codegen *cg, Expr *expr, const RuntimeBuiltin *builtin) {
    unsigned arg_count = expr_list_count(expr->as.call.args);
    if (arg_count != builtin->arg_count) {
        codegen_error(cg, expr->line, "wrong number of arguments for builtin");
        return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
    }

    LLVMValueRef args[3];
    ExprList *arg_node = expr->as.call.args;
    for (unsigned i = 0; i < arg_count; i++) {
        TypedValue arg = codegen_expr(cg, arg_node->expr);
        arg = cast_value(cg, arg, builtin->args[i]);
        if (arg.type != builtin->args[i]) {
            codegen_error(cg, expr->line, "argument type does not match builtin");
        }
        args[i] = arg.value;
        arg_node = arg_node->next;
    }

    LLVMValueRef fn = LLVMGetNamedFunction(cg->module, builtin->runtime_name);
    if (!fn) {
        codegen_error(cg, expr->line, "runtime builtin was not declared");
        return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
    }

    LLVMValueRef value = LLVMBuildCall2(cg->builder, LLVMGlobalGetValueType(fn), fn, args, arg_count, "builtincall");
    if (builtin->return_type == TYPE_BOOL) {
        value = LLVMBuildICmp(cg->builder, LLVMIntNE, value,
                              LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), "boolcall");
    }
    return (TypedValue){value, builtin->return_type};
}

static TypedValue codegen_user_call(Codegen *cg, Expr *expr, Function *decl, LLVMValueRef fn) {
    unsigned arg_count = expr_list_count(expr->as.call.args);
    unsigned param_count = param_list_count(decl->params);
    if (arg_count != param_count) {
        codegen_error(cg, expr->line, "wrong number of arguments for function");
        return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
    }

    LLVMValueRef *args = NULL;
    if (arg_count > 0) {
        args = calloc(arg_count, sizeof(LLVMValueRef));
        if (!args) exit(1);
    }

    ExprList *arg_node = expr->as.call.args;
    FunctionParam *param = decl->params;
    for (unsigned i = 0; i < arg_count; i++) {
        TypedValue arg = codegen_expr(cg, arg_node->expr);
        arg = cast_value(cg, arg, param->type);
        if (arg.type != param->type) {
            codegen_error(cg, expr->line, "argument type does not match function parameter");
        }
        args[i] = arg.value;
        arg_node = arg_node->next;
        param = param->next;
    }

    LLVMValueRef value = LLVMBuildCall2(cg->builder, LLVMGlobalGetValueType(fn), fn, args, arg_count, "calltmp");
    free(args);
    return (TypedValue){value, decl->return_type};
}

static TypedValue codegen_expr(Codegen *cg, Expr *expr) {
    if (!expr) return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
    switch (expr->kind) {
        case EXPR_INT:
            return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), (unsigned long long)expr->as.int_value, 1), TYPE_INT};
        case EXPR_DOUBLE:
            return (TypedValue){LLVMConstReal(LLVMDoubleTypeInContext(cg->context), expr->as.double_value), TYPE_DOUBLE};
        case EXPR_STRING:
            return (TypedValue){LLVMBuildGlobalStringPtr(cg->builder, expr->as.string_value, "str"), TYPE_STRING};
        case EXPR_VAR: {
            Symbol *sym = find_symbol(cg, expr->as.var_name);
            if (!sym) {
                codegen_error(cg, expr->line, "unknown variable");
                return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
            }
            return (TypedValue){LLVMBuildLoad2(cg->builder, llvm_type(cg, sym->type), sym->alloca_value, expr->as.var_name), sym->type};
        }
        case EXPR_BINARY:
            return codegen_binary(cg, expr);
        case EXPR_CALL: {
            const RuntimeBuiltin *builtin = find_runtime_builtin(expr->as.call.name);
            if (builtin) {
                return codegen_runtime_call(cg, expr, builtin);
            }
            LLVMValueRef fn = find_function_value(cg, expr->as.call.name);
            Function *decl = find_function_decl(cg, expr->as.call.name);
            if (!fn || !decl) {
                codegen_error(cg, expr->line, "unknown function");
                return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
            }
            return codegen_user_call(cg, expr, decl, fn);
        }
    }
    return (TypedValue){LLVMConstInt(LLVMInt64TypeInContext(cg->context), 0, 1), TYPE_INT};
}

static void build_printf(Codegen *cg, const char *format, LLVMValueRef *values, unsigned count) {
    LLVMValueRef fmt = LLVMBuildGlobalStringPtr(cg->builder, format, "fmt");
    LLVMValueRef *args = calloc(count + 1, sizeof(LLVMValueRef));
    if (!args) exit(1);
    args[0] = fmt;
    for (unsigned i = 0; i < count; i++) args[i + 1] = values[i];
    LLVMBuildCall2(cg->builder, LLVMGlobalGetValueType(cg->printf_fn), cg->printf_fn, args, count + 1, "");
    free(args);
}

static void codegen_print(Codegen *cg, ExprList *args) {
    for (ExprList *node = args; node; node = node->next) {
        TypedValue tv = codegen_expr(cg, node->expr);
        if (tv.type == TYPE_DOUBLE) {
            build_printf(cg, "%g", &tv.value, 1);
        } else if (tv.type == TYPE_STRING) {
            build_printf(cg, "%s", &tv.value, 1);
        } else if (tv.type == TYPE_BOOL) {
            tv = cast_value(cg, tv, TYPE_INT);
            build_printf(cg, "%ld", &tv.value, 1);
        } else {
            build_printf(cg, "%ld", &tv.value, 1);
        }
        if (node->next) build_printf(cg, " ", NULL, 0);
    }
    build_printf(cg, "\n", NULL, 0);
}

static void codegen_stmt_list(Codegen *cg, Stmt *stmt);

static void codegen_for(Codegen *cg, Stmt *stmt) {
    if (stmt->as.for_stmt.init) {
        codegen_stmt_list(cg, stmt->as.for_stmt.init);
    }

    LLVMBasicBlockRef cond_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "for.cond");
    LLVMBasicBlockRef body_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "for.body");
    LLVMBasicBlockRef post_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "for.post");
    LLVMBasicBlockRef end_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "for.end");

    if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) {
        LLVMBuildBr(cg->builder, cond_bb);
    }

    LLVMPositionBuilderAtEnd(cg->builder, cond_bb);
    if (stmt->as.for_stmt.condition) {
        LLVMValueRef cond = as_bool(cg, codegen_expr(cg, stmt->as.for_stmt.condition));
        LLVMBuildCondBr(cg->builder, cond, body_bb, end_bb);
    } else {
        LLVMBuildBr(cg->builder, body_bb);
    }

    LLVMPositionBuilderAtEnd(cg->builder, body_bb);
    push_break_target(cg, end_bb);
    codegen_stmt_list(cg, stmt->as.for_stmt.body);
    pop_break_target(cg);
    if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) {
        LLVMBuildBr(cg->builder, post_bb);
    }

    LLVMPositionBuilderAtEnd(cg->builder, post_bb);
    if (stmt->as.for_stmt.post) {
        codegen_stmt_list(cg, stmt->as.for_stmt.post);
    }
    if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) {
        LLVMBuildBr(cg->builder, cond_bb);
    }

    LLVMPositionBuilderAtEnd(cg->builder, end_bb);
}

static void codegen_switch(Codegen *cg, Stmt *stmt) {
    TypedValue switch_value = codegen_expr(cg, stmt->as.switch_stmt.value);
    LLVMBasicBlockRef end_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "switch.end");

    if (!stmt->as.switch_stmt.cases) {
        LLVMBuildBr(cg->builder, end_bb);
        LLVMPositionBuilderAtEnd(cg->builder, end_bb);
        return;
    }

    LLVMBasicBlockRef first_cmp = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "switch.cmp");
    LLVMBuildBr(cg->builder, first_cmp);
    LLVMBasicBlockRef cmp_bb = first_cmp;

    push_break_target(cg, end_bb);
    for (SwitchCase *case_node = stmt->as.switch_stmt.cases; case_node; case_node = case_node->next) {
        LLVMBasicBlockRef body_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "switch.case");
        LLVMBasicBlockRef next_cmp = case_node->next
            ? LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "switch.cmp")
            : end_bb;

        LLVMPositionBuilderAtEnd(cg->builder, cmp_bb);
        TypedValue case_value = codegen_expr(cg, case_node->value);
        case_value = cast_value(cg, case_value, switch_value.type);
        LLVMValueRef matches;
        if (switch_value.type == TYPE_DOUBLE) {
            matches = LLVMBuildFCmp(cg->builder, LLVMRealOEQ, switch_value.value, case_value.value, "switchmatch");
        } else {
            matches = LLVMBuildICmp(cg->builder, LLVMIntEQ, switch_value.value, case_value.value, "switchmatch");
        }
        LLVMBuildCondBr(cg->builder, matches, body_bb, next_cmp);

        LLVMPositionBuilderAtEnd(cg->builder, body_bb);
        codegen_stmt_list(cg, case_node->body);
        if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) {
            LLVMBuildBr(cg->builder, end_bb);
        }
        cmp_bb = next_cmp;
    }
    pop_break_target(cg);
    LLVMPositionBuilderAtEnd(cg->builder, end_bb);
}

static void codegen_assert(Codegen *cg, Stmt *stmt) {
    TypedValue cond = codegen_expr(cg, stmt->as.assert_stmt.condition);
    LLVMValueRef ok = as_bool(cg, cond);
    LLVMBasicBlockRef pass_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "assert.pass");
    LLVMBasicBlockRef fail_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "assert.fail");
    LLVMBuildCondBr(cg->builder, ok, pass_bb, fail_bb);
    LLVMPositionBuilderAtEnd(cg->builder, fail_bb);
    const char *msg = stmt->as.assert_stmt.message ? stmt->as.assert_stmt.message : "assertion failed";
    LLVMValueRef msg_value = LLVMBuildGlobalStringPtr(cg->builder, msg, "assertmsg");
    LLVMValueRef line_value = LLVMConstInt(LLVMInt64TypeInContext(cg->context), (unsigned long long)stmt->line, 0);
    LLVMValueRef values[] = {line_value, msg_value};
    build_printf(cg, "assert failed at line %ld: %s\n", values, 2);
    LLVMValueRef exit_code = LLVMConstInt(LLVMInt32TypeInContext(cg->context), 1, 0);
    LLVMBuildCall2(cg->builder, LLVMGlobalGetValueType(cg->exit_fn), cg->exit_fn, &exit_code, 1, "");
    LLVMBuildUnreachable(cg->builder);
    LLVMPositionBuilderAtEnd(cg->builder, pass_bb);
}

static void codegen_stmt(Codegen *cg, Stmt *stmt) {
    switch (stmt->kind) {
        case STMT_LET: {
            TypedValue value = codegen_expr(cg, stmt->as.let_stmt.value);
            ValueType type = stmt->as.let_stmt.explicit_type == TYPE_VOID ? value.type : stmt->as.let_stmt.explicit_type;
            Symbol *sym = add_symbol(cg, stmt->as.let_stmt.name, type, stmt->as.let_stmt.is_mutable);
            value = cast_value(cg, value, type);
            LLVMBuildStore(cg->builder, value.value, sym->alloca_value);
            break;
        }
        case STMT_ASSIGN: {
            Symbol *sym = find_symbol(cg, stmt->as.assign_stmt.name);
            if (!sym) {
                codegen_error(cg, stmt->line, "assignment to unknown variable");
                break;
            }
            if (!sym->is_mutable) {
                codegen_error(cg, stmt->line, "assignment to immutable variable");
                break;
            }
            TypedValue value = codegen_expr(cg, stmt->as.assign_stmt.value);
            if (stmt->as.assign_stmt.op != TOK_ASSIGN) {
                TypedValue current = {LLVMBuildLoad2(cg->builder, llvm_type(cg, sym->type), sym->alloca_value, "loadtmp"), sym->type};
                Expr fake;
                memset(&fake, 0, sizeof(fake));
                fake.kind = EXPR_BINARY;
                fake.line = stmt->line;
                fake.as.binary.op = stmt->as.assign_stmt.op == TOK_PLUS_ASSIGN ? TOK_PLUS :
                                    stmt->as.assign_stmt.op == TOK_MINUS_ASSIGN ? TOK_MINUS :
                                    stmt->as.assign_stmt.op == TOK_STAR_ASSIGN ? TOK_STAR : TOK_SLASH;
                Expr left;
                Expr right;
                memset(&left, 0, sizeof(left));
                memset(&right, 0, sizeof(right));
                left.kind = EXPR_INT;
                right.kind = EXPR_INT;
                fake.as.binary.left = &left;
                fake.as.binary.right = &right;
                int use_double = current.type == TYPE_DOUBLE || value.type == TYPE_DOUBLE;
                if (use_double) {
                    current = cast_value(cg, current, TYPE_DOUBLE);
                    value = cast_value(cg, value, TYPE_DOUBLE);
                    if (fake.as.binary.op == TOK_PLUS) value.value = LLVMBuildFAdd(cg->builder, current.value, value.value, "addassign");
                    else if (fake.as.binary.op == TOK_MINUS) value.value = LLVMBuildFSub(cg->builder, current.value, value.value, "subassign");
                    else if (fake.as.binary.op == TOK_STAR) value.value = LLVMBuildFMul(cg->builder, current.value, value.value, "mulassign");
                    else value.value = LLVMBuildFDiv(cg->builder, current.value, value.value, "divassign");
                    value.type = TYPE_DOUBLE;
                } else {
                    if (fake.as.binary.op == TOK_PLUS) value.value = LLVMBuildAdd(cg->builder, current.value, value.value, "addassign");
                    else if (fake.as.binary.op == TOK_MINUS) value.value = LLVMBuildSub(cg->builder, current.value, value.value, "subassign");
                    else if (fake.as.binary.op == TOK_STAR) value.value = LLVMBuildMul(cg->builder, current.value, value.value, "mulassign");
                    else value.value = LLVMBuildSDiv(cg->builder, current.value, value.value, "divassign");
                    value.type = TYPE_INT;
                }
            }
            value = cast_value(cg, value, sym->type);
            LLVMBuildStore(cg->builder, value.value, sym->alloca_value);
            break;
        }
        case STMT_PRINT:
            codegen_print(cg, stmt->as.print_args);
            break;
        case STMT_ASSERT:
            codegen_assert(cg, stmt);
            break;
        case STMT_EXPR:
            codegen_expr(cg, stmt->as.expr_stmt);
            break;
        case STMT_RETURN: {
            Function *decl = find_function_decl(cg, LLVMGetValueName(cg->current_fn));
            ValueType return_type = decl ? decl->return_type : TYPE_INT;
            if (!stmt->as.return_expr) {
                LLVMBuildRet(cg->builder, default_value(cg, return_type));
                break;
            }
            TypedValue value = codegen_expr(cg, stmt->as.return_expr);
            value = cast_value(cg, value, return_type);
            if (value.type != return_type) {
                codegen_error(cg, stmt->line, "return type does not match function");
                break;
            }
            LLVMBuildRet(cg->builder, value.value);
            break;
        }
        case STMT_IF: {
            LLVMValueRef cond = as_bool(cg, codegen_expr(cg, stmt->as.if_stmt.condition));
            LLVMBasicBlockRef then_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "if.then");
            LLVMBasicBlockRef else_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "if.else");
            LLVMBasicBlockRef cont_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "if.end");
            LLVMBuildCondBr(cg->builder, cond, then_bb, stmt->as.if_stmt.else_body ? else_bb : cont_bb);
            LLVMPositionBuilderAtEnd(cg->builder, then_bb);
            codegen_stmt_list(cg, stmt->as.if_stmt.then_body);
            if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) LLVMBuildBr(cg->builder, cont_bb);
            if (stmt->as.if_stmt.else_body) {
                LLVMPositionBuilderAtEnd(cg->builder, else_bb);
                codegen_stmt_list(cg, stmt->as.if_stmt.else_body);
                if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) LLVMBuildBr(cg->builder, cont_bb);
            }
            LLVMPositionBuilderAtEnd(cg->builder, cont_bb);
            break;
        }
        case STMT_WHILE: {
            LLVMBasicBlockRef cond_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "while.cond");
            LLVMBasicBlockRef body_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "while.body");
            LLVMBasicBlockRef end_bb = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "while.end");
            LLVMBuildBr(cg->builder, cond_bb);
            LLVMPositionBuilderAtEnd(cg->builder, cond_bb);
            LLVMValueRef cond = as_bool(cg, codegen_expr(cg, stmt->as.while_stmt.condition));
            LLVMBuildCondBr(cg->builder, cond, body_bb, end_bb);
            LLVMPositionBuilderAtEnd(cg->builder, body_bb);
            push_break_target(cg, end_bb);
            codegen_stmt_list(cg, stmt->as.while_stmt.body);
            pop_break_target(cg);
            if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) LLVMBuildBr(cg->builder, cond_bb);
            LLVMPositionBuilderAtEnd(cg->builder, end_bb);
            break;
        }
        case STMT_FOR:
            codegen_for(cg, stmt);
            break;
        case STMT_SWITCH:
            codegen_switch(cg, stmt);
            break;
        case STMT_BREAK:
            if (!cg->break_targets) {
                codegen_error(cg, stmt->line, "break used outside loop or switch");
                break;
            }
            LLVMBuildBr(cg->builder, cg->break_targets->block);
            break;
    }
}

static void codegen_stmt_list(Codegen *cg, Stmt *stmt) {
    for (; stmt; stmt = stmt->next) {
        if (LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) break;
        codegen_stmt(cg, stmt);
    }
}

static void declare_runtime(Codegen *cg) {
    LLVMTypeRef i8ptr = LLVMPointerType(LLVMInt8TypeInContext(cg->context), 0);
    LLVMTypeRef printf_params[] = {i8ptr};
    LLVMTypeRef printf_type = LLVMFunctionType(LLVMInt32TypeInContext(cg->context), printf_params, 1, 1);
    cg->printf_fn = LLVMAddFunction(cg->module, "printf", printf_type);
    LLVMTypeRef exit_params[] = {LLVMInt32TypeInContext(cg->context)};
    LLVMTypeRef exit_type = LLVMFunctionType(LLVMVoidTypeInContext(cg->context), exit_params, 1, 0);
    cg->exit_fn = LLVMAddFunction(cg->module, "exit", exit_type);

    for (size_t i = 0; i < runtime_builtin_count; i++) {
        LLVMTypeRef params[3];
        for (unsigned j = 0; j < runtime_builtins[i].arg_count; j++) {
            params[j] = llvm_type(cg, runtime_builtins[i].args[j]);
        }
        ValueType abi_return_type = runtime_builtins[i].return_type == TYPE_BOOL ? TYPE_INT : runtime_builtins[i].return_type;
        LLVMTypeRef fn_type = LLVMFunctionType(llvm_type(cg, abi_return_type),
                                               params, runtime_builtins[i].arg_count, 0);
        LLVMAddFunction(cg->module, runtime_builtins[i].runtime_name, fn_type);
    }
}

static void declare_functions(Codegen *cg, Program *program) {
    for (Function *fn = program->functions; fn; fn = fn->next) {
        unsigned param_count = param_list_count(fn->params);
        LLVMTypeRef *params = NULL;
        if (param_count > 0) {
            params = calloc(param_count, sizeof(LLVMTypeRef));
            if (!params) exit(1);
        }
        FunctionParam *param = fn->params;
        for (unsigned i = 0; i < param_count; i++) {
            params[i] = llvm_type(cg, param->type);
            param = param->next;
        }
        LLVMTypeRef fn_type = LLVMFunctionType(llvm_type(cg, fn->return_type), params, param_count, 0);
        LLVMAddFunction(cg->module, fn->name, fn_type);
        free(params);
    }
}

static void emit_function(Codegen *cg, Function *fn) {
    cg->current_fn = LLVMGetNamedFunction(cg->module, fn->name);
    cg->symbols = NULL;
    LLVMBasicBlockRef entry = LLVMAppendBasicBlockInContext(cg->context, cg->current_fn, "entry");
    LLVMPositionBuilderAtEnd(cg->builder, entry);
    FunctionParam *param = fn->params;
    unsigned index = 0;
    while (param) {
        LLVMValueRef llvm_param = LLVMGetParam(cg->current_fn, index);
        LLVMSetValueName(llvm_param, param->name);
        Symbol *sym = add_symbol(cg, param->name, param->type, 0);
        LLVMBuildStore(cg->builder, llvm_param, sym->alloca_value);
        param = param->next;
        index++;
    }
    codegen_stmt_list(cg, fn->body);
    if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(cg->builder))) {
        LLVMBuildRet(cg->builder, default_value(cg, fn->return_type));
    }
    free_symbols(cg->symbols);
    cg->symbols = NULL;
}

static char *object_path_for(const char *output_path) {
    const char *relative = output_path;
    if (strncmp(relative, "bin/", 4) == 0) {
        relative += 4;
    } else if (relative[0] == '/') {
        const char *base = strrchr(relative, '/');
        relative = base ? base + 1 : relative;
    }
    size_t len = strlen("obj/") + strlen(relative) + strlen(".o") + 1;
    char *path = malloc(len);
    if (!path) exit(1);
    snprintf(path, len, "obj/%s.o", relative);
    return path;
}

static char *ir_path_for(const char *source_path) {
    const char *base = strrchr(source_path, '/');
    base = base ? base + 1 : source_path;
    const char *dot = strrchr(base, '.');
    size_t stem_len = dot && dot > base ? (size_t)(dot - base) : strlen(base);
    size_t len = strlen("llvm/") + stem_len + strlen(".ll") + 1;
    char *path = malloc(len);
    if (!path) exit(1);
    snprintf(path, len, "llvm/%.*s.ll", (int)stem_len, base);
    return path;
}

static int emit_ir(Codegen *cg, const char *source_path) {
    if (ensure_dir("llvm") != 0) return 1;

    char *ir_path = ir_path_for(source_path);
    char *error = NULL;
    if (LLVMPrintModuleToFile(cg->module, ir_path, &error) != 0) {
        fprintf(stderr, "LLVM IR emit error: %s\n", error);
        LLVMDisposeMessage(error);
        free(ir_path);
        return 1;
    }
    printf("wrote LLVM IR: %s\n", ir_path);
    free(ir_path);
    return 0;
}

static int emit_object(Codegen *cg, const char *object_path) {
    LLVMInitializeNativeTarget();
    LLVMInitializeNativeAsmPrinter();
    LLVMInitializeNativeAsmParser();
    char *triple = LLVMGetDefaultTargetTriple();
    LLVMSetTarget(cg->module, triple);
    char *error = NULL;
    LLVMTargetRef target;
    if (LLVMGetTargetFromTriple(triple, &target, &error) != 0) {
        fprintf(stderr, "LLVM target error: %s\n", error);
        LLVMDisposeMessage(error);
        LLVMDisposeMessage(triple);
        return 1;
    }
    LLVMTargetMachineRef machine = LLVMCreateTargetMachine(target, triple, "generic", "",
                                                           LLVMCodeGenLevelDefault,
                                                           LLVMRelocPIC,
                                                           LLVMCodeModelDefault);
    if (!machine) {
        fprintf(stderr, "failed to create LLVM target machine\n");
        LLVMDisposeMessage(triple);
        return 1;
    }
    if (LLVMTargetMachineEmitToFile(machine, cg->module, (char *)object_path, LLVMObjectFile, &error) != 0) {
        fprintf(stderr, "LLVM emit error: %s\n", error);
        LLVMDisposeMessage(error);
        LLVMDisposeTargetMachine(machine);
        LLVMDisposeMessage(triple);
        return 1;
    }
    LLVMDisposeTargetMachine(machine);
    LLVMDisposeMessage(triple);
    return 0;
}

int codegen_emit_executable(Program *program, const char *source_path, const char *output_path) {
    Codegen cg;
    memset(&cg, 0, sizeof(cg));
    cg.source_path = source_path;
    cg.context = LLVMContextCreate();
    cg.module = LLVMModuleCreateWithNameInContext("shionn", cg.context);
    cg.builder = LLVMCreateBuilderInContext(cg.context);
    cg.program = program;
    declare_runtime(&cg);
    declare_functions(&cg, program);
    for (Function *fn = program->functions; fn; fn = fn->next) {
        emit_function(&cg, fn);
    }
    if (!LLVMGetNamedFunction(cg.module, "main")) {
        fprintf(stderr, "%s: missing func main()\n", source_path);
        cg.had_error = 1;
    }
    char *verify_error = NULL;
    if (!cg.had_error && LLVMVerifyModule(cg.module, LLVMReturnStatusAction, &verify_error) != 0) {
        fprintf(stderr, "LLVM verification error: %s\n", verify_error);
        LLVMDisposeMessage(verify_error);
        cg.had_error = 1;
    }
    char *object_path = object_path_for(output_path);
    int status = cg.had_error ? 1 : emit_ir(&cg, source_path);
    if (status == 0) {
        if (ensure_parent_dirs(object_path) != 0) {
            status = 1;
        }
    }
    if (status == 0) {
        status = emit_object(&cg, object_path);
    }
    if (status == 0) {
        size_t cmd_len = strlen(object_path) + strlen(output_path) + 128;
        char *cmd = malloc(cmd_len);
        if (!cmd) exit(1);
        snprintf(cmd, cmd_len, "clang \"%s\" obj/math.o obj/string.o -lm -o \"%s\"", object_path, output_path);
        status = system(cmd);
        free(cmd);
        if (status != 0) status = 1;
    }
    free(object_path);
    LLVMDisposeBuilder(cg.builder);
    LLVMDisposeModule(cg.module);
    LLVMContextDispose(cg.context);
    return status;
}
