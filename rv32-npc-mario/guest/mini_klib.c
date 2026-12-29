#include <klib.h>

void *memset(void *destination, int value, size_t size) {
    unsigned char *out = destination;
    while (size--) *out++ = (unsigned char)value;
    return destination;
}

void *memcpy(void *destination, const void *source, size_t size) {
    unsigned char *out = destination;
    const unsigned char *in = source;
    while (size--) *out++ = *in++;
    return destination;
}

int memcmp(const void *a, const void *b, size_t size) {
    const unsigned char *left = a, *right = b;
    for (size_t i = 0; i < size; ++i) {
        if (left[i] != right[i]) return (int)left[i] - (int)right[i];
    }
    return 0;
}

size_t strlen(const char *text) {
    const char *end = text;
    while (*end) ++end;
    return (size_t)(end - text);
}

int strcmp(const char *left, const char *right) {
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return (unsigned char)*left - (unsigned char)*right;
}

char *strcpy(char *destination, const char *source) {
    char *out = destination;
    while ((*out++ = *source++) != '\0') {}
    return destination;
}

char *strcat(char *destination, const char *source) {
    strcpy(destination + strlen(destination), source);
    return destination;
}

typedef struct {
    char *buffer;
    size_t capacity;
    size_t length;
    bool uart;
} Output;

static void emit(Output *out, char ch) {
    if (out->uart) putch(ch);
    else if (out->capacity && out->length < out->capacity - 1) out->buffer[out->length] = ch;
    ++out->length;
}

static void render_number(Output *out, unsigned value, unsigned base, bool negative, int width, char pad) {
    char digits[32];
    int count = 0;
    do {
        digits[count++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value);

    int padding = width - count - negative;
    if (pad == '0' && negative) emit(out, '-');
    for (int i = 0; i < padding; ++i) emit(out, pad);
    if (pad == ' ' && negative) emit(out, '-');
    while (count) emit(out, digits[--count]);
}

static int format(Output *out, const char *fmt, va_list args) {
    while (*fmt) {
        if (*fmt != '%') {
            emit(out, *fmt++);
            continue;
        }
        ++fmt;
        const char pad = (*fmt == '0') ? '0' : ' ';
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt++ - '0');
        }
        if (!*fmt) break;

        switch (*fmt++) {
            case 's': {
                const char *text = va_arg(args, const char *);
                if (!text) text = "(null)";
                while (*text) emit(out, *text++);
                break;
            }
            case 'c': emit(out, (char)va_arg(args, int)); break;
            case 'd': case 'i': {
                const int n = va_arg(args, int);
                const unsigned magnitude = n < 0 ? 0u - (unsigned)n : (unsigned)n;
                render_number(out, magnitude, 10, n < 0, width, pad);
                break;
            }
            case 'u': render_number(out, va_arg(args, unsigned), 10, false, width, pad); break;
            case 'x': render_number(out, va_arg(args, unsigned), 16, false, width, pad); break;
            case '%': emit(out, '%'); break;
            default: halt(2);
        }
    }
    if (!out->uart && out->capacity) {
        const size_t end = out->length < out->capacity ? out->length : out->capacity - 1;
        out->buffer[end] = '\0';
    }
    return (int)out->length;
}

int printf(const char *fmt, ...) {
    Output out = {.uart = true};
    va_list args;
    va_start(args, fmt);
    const int result = format(&out, fmt, args);
    va_end(args);
    return result;
}

int sprintf(char *buffer, const char *fmt, ...) {
    Output out = {.buffer = buffer, .capacity = SIZE_MAX};
    va_list args;
    va_start(args, fmt);
    const int result = format(&out, fmt, args);
    va_end(args);
    return result;
}
