#include "string.h"

#include <stdlib.h>

int64_t shionn_string_len(const char *value) {
    if (!value) return 0;
    return (int64_t)strlen(value);
}

int64_t shionn_string_eq(const char *left, const char *right) {
    if (!left || !right) return left == right;
    return strcmp(left, right) == 0;
}

const char *shionn_string_concat(const char *left, const char *right) {
    if (!left) left = "";
    if (!right) right = "";

    size_t left_len = strlen(left);
    size_t right_len = strlen(right);
    char *out = malloc(left_len + right_len + 1);
    if (!out) return "";

    memcpy(out, left, left_len);
    memcpy(out + left_len, right, right_len);
    out[left_len + right_len] = '\0';
    return out;
}
