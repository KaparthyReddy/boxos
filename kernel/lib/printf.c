#include "lib/printf.h"

#include <stdbool.h>
#include <stdint.h>

#include "console.h"
#include "lib/string.h"

typedef struct {
    char *buf;
    size_t size;
    size_t pos;
    bool console;
} Out;

static void out_char(Out *o, char c) {
    if (o->console) {
        console_putc(c);
    } else if (o->buf && o->pos + 1 < o->size) {
        o->buf[o->pos] = c;
    }
    o->pos++;
}

static void out_pad(Out *o, int count, char c) {
    while (count-- > 0) {
        out_char(o, c);
    }
}

static void out_number(Out *o, uint32_t value, uint32_t base, bool upper, bool negative,
                       int width, bool zero, bool left) {
    char digits[32];
    int n = 0;
    if (value == 0) {
        digits[n++] = '0';
    }
    while (value != 0) {
        uint32_t d = value % base;
        digits[n++] = (char)(d < 10 ? '0' + d : (upper ? 'A' : 'a') + (d - 10));
        value /= base;
    }
    int total = n + (negative ? 1 : 0);
    int pad = width > total ? width - total : 0;
    if (left) {
        if (negative) {
            out_char(o, '-');
        }
        while (n > 0) {
            out_char(o, digits[--n]);
        }
        out_pad(o, pad, ' ');
    } else if (zero) {
        if (negative) {
            out_char(o, '-');
        }
        out_pad(o, pad, '0');
        while (n > 0) {
            out_char(o, digits[--n]);
        }
    } else {
        out_pad(o, pad, ' ');
        if (negative) {
            out_char(o, '-');
        }
        while (n > 0) {
            out_char(o, digits[--n]);
        }
    }
}

static int run_format(Out *o, const char *fmt, va_list ap) {
    while (*fmt != '\0') {
        if (*fmt != '%') {
            out_char(o, *fmt++);
            continue;
        }
        fmt++;
        bool left = false;
        bool zero = false;
        for (;; fmt++) {
            if (*fmt == '-') {
                left = true;
            } else if (*fmt == '0') {
                zero = true;
            } else {
                break;
            }
        }
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt++ - '0');
        }
        while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h') {
            fmt++;
        }
        char spec = *fmt;
        if (spec == '\0') {
            break;
        }
        fmt++;
        switch (spec) {
        case 'd':
        case 'i': {
            int v = va_arg(ap, int);
            bool neg = v < 0;
            uint32_t mag = neg ? (uint32_t)0 - (uint32_t)v : (uint32_t)v;
            out_number(o, mag, 10, false, neg, width, zero, left);
            break;
        }
        case 'u':
            out_number(o, va_arg(ap, uint32_t), 10, false, false, width, zero, left);
            break;
        case 'x':
            out_number(o, va_arg(ap, uint32_t), 16, false, false, width, zero, left);
            break;
        case 'X':
            out_number(o, va_arg(ap, uint32_t), 16, true, false, width, zero, left);
            break;
        case 'p': {
            uint32_t v = (uint32_t)(uintptr_t)va_arg(ap, void *);
            out_char(o, '0');
            out_char(o, 'x');
            out_number(o, v, 16, false, false, 8, true, false);
            break;
        }
        case 'c':
            out_char(o, (char)va_arg(ap, int));
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (s == NULL) {
                s = "(null)";
            }
            int len = (int)strlen(s);
            int pad = width > len ? width - len : 0;
            if (!left) {
                out_pad(o, pad, ' ');
            }
            while (*s != '\0') {
                out_char(o, *s++);
            }
            if (left) {
                out_pad(o, pad, ' ');
            }
            break;
        }
        case '%':
            out_char(o, '%');
            break;
        default:
            out_char(o, '%');
            out_char(o, spec);
            break;
        }
    }
    return (int)o->pos;
}

int kvprintf(const char *fmt, va_list ap) {
    Out o = {NULL, 0, 0, true};
    return run_format(&o, fmt, ap);
}

int kprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(fmt, ap);
    va_end(ap);
    return n;
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap) {
    Out o = {buf, size, 0, false};
    int n = run_format(&o, fmt, ap);
    if (buf != NULL && size > 0) {
        buf[o.pos < size ? o.pos : size - 1] = '\0';
    }
    return n;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
