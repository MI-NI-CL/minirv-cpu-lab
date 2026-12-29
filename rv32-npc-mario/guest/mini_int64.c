#include <stdint.h>

uint64_t __muldi3(uint64_t a, uint64_t b) {
    uint64_t result = 0;
    while (b) {
        if (b & 1) result += a;
        a <<= 1;
        b >>= 1;
    }
    return result;
}

static uint64_t divide(uint64_t dividend, uint64_t divisor, int remainder) {
    if (!divisor) return remainder ? dividend : UINT64_MAX;
    uint64_t quotient = 0;
    uint64_t bit = 1;
    while (divisor <= (dividend >> 1)) {
        divisor <<= 1;
        bit <<= 1;
    }
    while (bit) {
        if (dividend >= divisor) {
            dividend -= divisor;
            quotient |= bit;
        }
        divisor >>= 1;
        bit >>= 1;
    }
    return remainder ? dividend : quotient;
}

uint64_t __udivdi3(uint64_t dividend, uint64_t divisor) {
    return divide(dividend, divisor, 0);
}

int64_t __moddi3(int64_t dividend, int64_t divisor) {
    const uint64_t a = dividend < 0 ? 0u - (uint64_t)dividend : (uint64_t)dividend;
    const uint64_t b = divisor < 0 ? 0u - (uint64_t)divisor : (uint64_t)divisor;
    const uint64_t remainder = divide(a, b, 1);
    return (int64_t)(dividend < 0 ? 0u - remainder : remainder);
}
