#include "math.h"

int64_t shionn_math_abs(int64_t value) {
    return value < 0 ? -value : value;
}

int64_t shionn_math_min(int64_t left, int64_t right) {
    return left < right ? left : right;
}

int64_t shionn_math_max(int64_t left, int64_t right) {
    return left > right ? left : right;
}

double shionn_math_sqrt(double value) {
    return sqrt(value);
}

double shionn_math_pow(double base, double exponent) {
    return pow(base, exponent);
}
