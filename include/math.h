#ifndef SHIONN_MATH_H
#define SHIONN_MATH_H

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wgnu-include-next"
#endif
#include_next <math.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#include <stdint.h>

int64_t shionn_math_abs(int64_t value);
int64_t shionn_math_min(int64_t left, int64_t right);
int64_t shionn_math_max(int64_t left, int64_t right);
double shionn_math_sqrt(double value);
double shionn_math_pow(double base, double exponent);

#endif
