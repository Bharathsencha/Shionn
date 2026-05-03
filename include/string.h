#ifndef SHIONN_STRING_H
#define SHIONN_STRING_H

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wgnu-include-next"
#endif
#include_next <string.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#include <stdint.h>

int64_t shionn_string_len(const char *value);
int64_t shionn_string_eq(const char *left, const char *right);
const char *shionn_string_concat(const char *left, const char *right);

#endif
