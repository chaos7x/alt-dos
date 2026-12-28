/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textausgabe des Kernels und Speicherhilfen
 *
 * Formate: %s %c %d %u %x %%, Breite, 0 und - davor. Kein Zustand in
 * globalen Variablen: darf aus jedem Zusammenhang gerufen werden. */
#include "kern.h"
#include "hal.h"

struct out { char *p, *end; int n; };

static void put(struct out *o, char c)
{
    if (o->p < o->end)
        *o->p++ = c;
    o->n++;
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    struct out o = { buf, buf + (size ? size - 1 : 0), 0 };
    char tmp[24];

    for (; *fmt; fmt++) {
        int left = 0, neg = 0;
        unsigned width = 0, len, base = 10;
        char pad = ' ';
        const char *s;
        unsigned v;
        unsigned long long w;

        if (*fmt != '%') {
            put(&o, *fmt);
            continue;
        }
        fmt++;
        if (*fmt == '-') { left = 1; fmt++; }
        if (*fmt == '0') { pad = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (unsigned)(*fmt++ - '0');
        switch (*fmt) {
        case 's':
            s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            for (len = 0; s[len]; len++)
                ;
            break;
        case 'c':
            tmp[0] = (char)va_arg(ap, int);
            s = tmp;
            len = 1;
            break;
        case 'x':
            base = 16;
            /* fall through */
        case 'u':
        case 'd':
            v = va_arg(ap, unsigned);
            if (*fmt == 'd' && (int)v < 0) { neg = 1; v = 0U - v; }
            len = 0;
            do {
                tmp[sizeof tmp - 1 - len++] = "0123456789ABCDEF"[v % base];
                v /= base;
            } while (v);
            if (neg)
                tmp[sizeof tmp - 1 - len++] = '-';
            s = tmp + sizeof tmp - len;
            break;
        case 'l':                       /* nur %llu: Sektornummern */
            fmt += 2;
            w = va_arg(ap, unsigned long long);
            len = 0;
            do
                tmp[sizeof tmp - 1 - len++] = (char)('0' + w % 10);
            while (w /= 10);
            s = tmp + sizeof tmp - len;
            break;
        case 0:
            fmt--;                      /* einzelnes % am Ende */
            continue;
        default:
            put(&o, *fmt);
            continue;
        }
        for (; !left && width > len; width--)
            put(&o, pad);
        for (unsigned i = 0; i < len; i++)
            put(&o, s[i]);
        for (; left && width > len; width--)
            put(&o, ' ');
    }
    if (size)
        *o.p = 0;
    return o.n;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

void kprintf(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = kvsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof buf - 1)
        n = sizeof buf - 1;
    cons_write(buf, (size_t)n);
}

void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    size_t w = n >> 2;
    __asm__ volatile("rep movsl; movl %3, %2; andl $3, %2; rep movsb"
                     : "+&D"(d), "+&S"(s), "+&c"(w) : "r"(n) : "memory", "cc");
    return r;
}

void *memset(void *d, int c, size_t n)
{
    void *r = d;
    size_t w = n >> 2;
    uint32_t v = (uint8_t)c * 0x01010101UL;
    __asm__ volatile("rep stosl; movl %2, %1; andl $3, %1; rep stosb"
                     : "+&D"(d), "+&c"(w) : "r"(n), "a"(v) : "memory", "cc");
    return r;
}

void *memmove(void *d, const void *s, size_t n)
{
    char *a = d;
    const char *b = s;
    if (a <= b || a >= b + n)
        return memcpy(d, s, n);         /* aufwaerts ist dann sicher */
    while (n--)
        a[n] = b[n];
    return d;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = a, *q = b;
    for (; n >= 4 && *(const uint32_t *)(const void *)p == *(const uint32_t *)(const void *)q; n -= 4) {
        p += 4;
        q += 4;
    }
    for (; n; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
