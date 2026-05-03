#include "codegen.h"
#include "parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror(path);
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    long len = ftell(file);
    rewind(file);
    char *buffer = malloc((size_t)len + 1);
    if (!buffer) {
        fclose(file);
        return NULL;
    }
    size_t read = fread(buffer, 1, (size_t)len, file);
    buffer[read] = '\0';
    fclose(file);
    return buffer;
}

static void usage(const char *argv0) {
    fprintf(stderr, "usage: %s <input.shn> [-o output]\n", argv0);
}

static char *join_import_path(const char *source_path, const char *import_path) {
    if (import_path[0] == '/') {
        char *out = strdup(import_path);
        if (!out) exit(1);
        return out;
    }

    const char *slash = strrchr(source_path, '/');
    if (!slash) {
        char *out = strdup(import_path);
        if (!out) exit(1);
        return out;
    }

    size_t dir_len = (size_t)(slash - source_path + 1);
    size_t len = dir_len + strlen(import_path) + 1;
    char *out = malloc(len);
    if (!out) exit(1);
    memcpy(out, source_path, dir_len);
    strcpy(out + dir_len, import_path);
    return out;
}

static void append_function(Program *program, Function *fn) {
    fn->next = NULL;
    if (!program->functions) {
        program->functions = fn;
        return;
    }
    Function *tail = program->functions;
    while (tail->next) tail = tail->next;
    tail->next = fn;
}

static int merge_imports(Program *program, const char *source_path) {
    for (Import *import = program->imports; import; import = import->next) {
        char *path = join_import_path(source_path, import->path);
        char *import_source = read_file(path);
        if (!import_source) {
            free(path);
            return 1;
        }

        Parser parser;
        parser_init(&parser, import_source, path);
        Program *imported = parse_program(&parser);
        if (!imported) {
            free(import_source);
            free(path);
            return 1;
        }
        if (merge_imports(imported, path) != 0) {
            program_free(imported);
            free(import_source);
            free(path);
            return 1;
        }

        Function **link = &imported->functions;
        while (*link) {
            Function *fn = *link;
            if (fn->is_exported) {
                *link = fn->next;
                append_function(program, fn);
            } else {
                link = &fn->next;
            }
        }

        program_free(imported);
        free(import_source);
        free(path);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 1;
    }
    const char *input = argv[1];
    const char *output = "bin/a.out";
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output = argv[++i];
        } else {
            usage(argv[0]);
            return 1;
        }
    }

    char *source = read_file(input);
    if (!source) return 1;

    Parser parser;
    parser_init(&parser, source, input);
    Program *program = parse_program(&parser);
    if (!program) {
        free(source);
        return 1;
    }
    if (merge_imports(program, input) != 0) {
        program_free(program);
        free(source);
        return 1;
    }

    int result = codegen_emit_executable(program, input, output);
    program_free(program);
    free(source);
    return result;
}
