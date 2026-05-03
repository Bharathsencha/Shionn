#ifndef SHIONN_CODEGEN_H
#define SHIONN_CODEGEN_H

#include "parser.h"

int codegen_emit_executable(Program *program, const char *source_path, const char *output_path);

#endif
