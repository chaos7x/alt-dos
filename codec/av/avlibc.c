/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * avlibc.c - das Wenige aus der C-Bibliothek, das libavcodec in einem
 * Dekoderblock braucht (keine Betriebssystem-Aufrufe): Speicher aus einem
 * festen Stueck, Zeichenketten, Mathematik ueber den x87. Dateien, Uhr und
 * Umgebung gibt es nicht; was nie gerufen wird, endet in abort().
 */
#include <stddef.h>
#include <stdarg.h>

typedef unsigned char  u8;
typedef unsigned int   u32;
typedef unsigned long long u64;

/* ---- Speicher: verkettete Stuecke, erste Luecke, beim Freigeben verschmelzen.
   Kopf 16 Byte, damit alles durch 16 teilbar bleibt */
struct blk { u32 len; u32 used; struct blk *next, *prev; };
static struct blk *first;
static u32 used, peak;
extern u8 _end[];

void heap_init(void *p, unsigned n)
{
    u32 a = ((u32)p + 15) & ~15u;
    first = (struct blk *)a;
    first->len = (n - (a - (u32)p) - sizeof(*first)) & ~15u;
    first->used = 0;
    first->next = first->prev = 0;
    used = peak = 0;
}
unsigned heap_peak(void) { return peak; }

#ifdef HEAP_LOW                         /* Bilddekoder (vidblk.c): gibt etwas
                                           her, 0 = nichts mehr              */
int (*heap_low)(void);
int heap_top;                           /* alles unter 8 MB von oben         */
#endif
void *malloc(size_t n)
{
    struct blk *b, *r;
    if (n > 0x4000000)
        return 0;
    n = n ? (n + 15) & ~15u : 16;
#ifdef HEAP_LOW
nochmal:
    /* Bilder von unten, alles Kleinere von oben: sonst zerstueckeln die Tabellen
       des Dekoders die Luecken, und bei UHD passt kein Bild mehr hinein */
    if (heap_top && n < 0x800000) {
        for (r = 0, b = first; b; b = b->next)
            if (!b->used && b->len >= n)
                r = b;
        if (r) {
            if (r->len >= n + sizeof(*r) + 16) {
                b = (struct blk *)((u8 *)(r + 1) + r->len - n);
                b--;
                b->len = n;
                b->next = r->next;
                b->prev = r;
                if (b->next)
                    b->next->prev = b;
                r->next = b;
                r->len -= n + sizeof(*b);
                r = b;
            }
            r->used = 1;
            used += r->len + sizeof(*r);
            if (used > peak)
                peak = used;
            return r + 1;
        }
        goto voll;
    }
#endif
    for (b = first; b; b = b->next) {
        if (b->used || b->len < n)
            continue;
        if (b->len >= n + sizeof(*b) + 16) {
            r = (struct blk *)((u8 *)(b + 1) + n);
            r->len = b->len - n - sizeof(*b);
            r->used = 0;
            r->next = b->next;
            r->prev = b;
            if (r->next)
                r->next->prev = r;
            b->next = r;
            b->len = n;
        }
        b->used = 1;
        used += b->len + sizeof(*b);
        if ((u32)(b + 1) + b->len - (u32)first > peak)
            peak = (u32)(b + 1) + b->len - (u32)first;
        return b + 1;
    }
#ifdef HEAP_LOW
voll:
    if (heap_low && heap_low())
        goto nochmal;
#endif
    return 0;
}
static void join(struct blk *b)
{
    struct blk *n = b->next;
    if (n && !n->used) {
        b->len += n->len + sizeof(*n);
        b->next = n->next;
        if (b->next)
            b->next->prev = b;
    }
}
void free(void *p)
{
    struct blk *b = (struct blk *)p - 1;
    if (!p)
        return;
    b->used = 0;
    used -= b->len + sizeof(*b);
    join(b);
    if (b->prev && !b->prev->used)
        join(b->prev);
}
void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    u32 k = n >> 2;
    __asm__ volatile("rep movsl; mov %3,%%ecx; and $3,%%ecx; rep movsb"
                     : "+D"(d), "+S"(s), "+c"(k) : "r"(n) : "memory");
    return r;
}
void *memmove(void *d, const void *s, size_t n)
{
    u8 *a = d;
    const u8 *b = s;
    if (a <= b || a >= b + n)
        return memcpy(d, s, n);
    while (n--)
        a[n] = b[n];
    return d;
}
void *memset(void *d, int c, size_t n)
{
    void *r = d;
    u32 k = n >> 2;
    __asm__ volatile("rep stosl; mov %3,%%ecx; and $3,%%ecx; rep stosb"
                     : "+D"(d), "+c"(k) : "a"((c & 255) * 0x01010101u), "r"(n) : "memory");
    return r;
}
void *calloc(size_t a, size_t b)
{
    void *p = malloc(a * b);
    return p ? memset(p, 0, a * b) : 0;
}
void *realloc(void *p, size_t n)
{
    void *q;
    u32 o = p ? ((struct blk *)p - 1)->len : 0;
    if (p && o >= n && n)
        return p;
    q = malloc(n);
    if (q && p) {
        memcpy(q, p, o < n ? o : n);
        free(p);
    }
    return q;
}
int posix_memalign(void **p, size_t a, size_t n)
{
    return a > 16 || !(*p = malloc(n)) ? 12 : 0;    /* nie mit MMX/SSE       */
}

/* ---- Zeichenketten */
int memcmp(const void *a, const void *b, size_t n)
{
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}
void *memchr(const void *a, int c, size_t n)
{
    const u8 *x = a;
    for (; n; n--, x++)
        if (*x == (u8)c)
            return (void *)x;
    return 0;
}
size_t strlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return p - s;
}
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n && *a && *a == *b; n--)
        a++, b++;
    return n ? (u8)*a - (u8)*b : 0;
}
int strcmp(const char *a, const char *b) { return strncmp(a, b, 0x7FFFFFFF); }
char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return 0;
    }
}
size_t strcspn(const char *s, const char *r)
{
    size_t n = 0;
    while (s[n] && !strchr(r, s[n]))
        n++;
    return n;
}
size_t strspn(const char *s, const char *r)
{
    size_t n = 0;
    while (s[n] && strchr(r, s[n]))
        n++;
    return n;
}
char *strstr(const char *a, const char *b)
{
    size_t n = strlen(b);
    for (; *a; a++)
        if (!strncmp(a, b, n))
            return (char *)a;
    return n ? 0 : (char *)a;
}
char *strcpy(char *d, const char *s)
{
    memcpy(d, s, strlen(s) + 1);
    return d;
}
int vsnprintf(char *b, size_t n, const char *f, va_list v)
{
    if (n)                              /* nur fuer Meldungen, die keiner liest */
        *b = 0;
    return 0;
}
int snprintf(char *b, size_t n, const char *f, ...)
{
    if (n)
        *b = 0;
    return 0;
}
void *bsearch(const void *k, const void *b, size_t n, size_t s,
              int (*c)(const void *, const void *))
{
    size_t lo = 0, hi = n, m;
    int r;
    while (lo < hi) {
        m = (lo + hi) / 2;
        r = c(k, (const char *)b + m * s);
        if (!r)
            return (char *)b + m * s;
        if (r < 0)
            hi = m;
        else
            lo = m + 1;
    }
    return 0;
}
static int err;
void qsort(void *b, size_t n, size_t s, int (*c)(const void *, const void *))
{
    size_t g, i, j, k;                  /* Shell                             */
    char *p, *q, t;
    for (g = n / 2; g; g /= 2)
        for (i = g; i < n; i++)
            for (j = i; j >= g; j -= g) {
                p = (char *)b + (j - g) * s;
                q = (char *)b + j * s;
                if (c(p, q) <= 0)
                    break;
                for (k = 0; k < s; k++)
                    t = p[k], p[k] = q[k], q[k] = t;
            }
}
int *__errno_location(void) { return &err; }
char *getenv(const char *n) { return 0; }

/* ---- 64-Bit-Division (libgcc der Verteilung ist fuer den i686 gebaut) */
u64 __udivmoddi4(u64 a, u64 b, u64 *m)
{
    u64 q = 0, r = 0;
    int i;
    if (!(b >> 32)) {                   /* zwei DIV genuegen                 */
        u32 d = (u32)b, h = (u32)(a >> 32), l = (u32)a, qh = 0, ql, t = h;
        if (h >= d) {
            qh = h / d;
            t = h % d;
        }
        __asm__("divl %4" : "=a"(ql), "=d"(t) : "0"(l), "1"(t), "rm"(d));
        if (m)
            *m = t;
        return (u64)qh << 32 | ql;
    }
    for (i = 63; i >= 0; i--) {
        r = r << 1 | ((a >> i) & 1);
        if (r >= b) {
            r -= b;
            q |= 1ULL << i;
        }
    }
    if (m)
        *m = r;
    return q;
}
int __ctzdi2(long long a) { return (u32)a ? __builtin_ctz((u32)a) : 32 + __builtin_ctz((u32)(a >> 32)); }
u64 __udivdi3(u64 a, u64 b) { return __udivmoddi4(a, b, 0); }
u64 __umoddi3(u64 a, u64 b) { u64 m; __udivmoddi4(a, b, &m); return m; }
long long __divmoddi4(long long a, long long b, long long *m)
{
    u64 r, q = __udivmoddi4(a < 0 ? -(u64)a : a, b < 0 ? -(u64)b : b, &r);
    if (m)
        *m = a < 0 ? -(long long)r : (long long)r;
    return (a < 0) != (b < 0) ? -(long long)q : (long long)q;
}
long long __divdi3(long long a, long long b) { return __divmoddi4(a, b, 0); }
long long __moddi3(long long a, long long b) { long long m; __divmoddi4(a, b, &m); return m; }

/* ---- Mathematik (Tabellen beim Oeffnen; genau genug fuer float) */
typedef long double ld;
#define X1(op, x) ({ ld r_; __asm__(op : "=t"(r_) : "0"((ld)(x))); r_; })
static ld l2(ld x) { ld r; __asm__("fyl2x" : "=t"(r) : "0"(x), "u"((ld)1) : "st(1)"); return r; }
static ld e2(ld x)                      /* 2^x */
{
    ld i, r;
    __asm__("fld %%st; frndint; fsubr %%st,%%st(1); fxch; f2xm1; fld1; faddp; fscale"
            : "=t"(r), "=u"(i) : "0"(x) : "st(7)", "st(6)");
    return r;
}
static ld ln2(void) { ld r; __asm__("fldln2" : "=t"(r)); return r; }
static ld at2(ld y, ld x) { ld r; __asm__("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)"); return r; }
double sin(double x) { return X1("fsin", x); }
double cos(double x) { return X1("fcos", x); }
void sincos(double x, double *s, double *c) { *s = X1("fsin", x); *c = X1("fcos", x); }
float sinf(float x) { return X1("fsin", x); }
float cosf(float x) { return X1("fcos", x); }
void sincosf(float x, float *s, float *c) { *s = X1("fsin", x); *c = X1("fcos", x); }
double tan(double x) { return X1("fsin", x) / X1("fcos", x); }
double sqrt(double x) { return X1("fsqrt", x); }
float sqrtf(float x) { return X1("fsqrt", x); }
double fabs(double x) { return X1("fabs", x); }
double atan2(double y, double x) { return at2(y, x); }
double atan(double x) { return at2(x, 1); }
double asin(double x) { return at2(x, X1("fsqrt", (1 - (ld)x) * (1 + (ld)x))); }
double acos(double x) { return at2(X1("fsqrt", (1 - (ld)x) * (1 + (ld)x)), x); }
double log(double x) { return l2(x) * ln2(); }
double log2(double x) { return l2(x); }
float log2f(float x) { return l2(x); }
double exp2(double x) { return e2(x); }
float exp2f(float x) { return e2(x); }
double exp(double x) { return e2(x / ln2()); }
float expf(float x) { return e2(x / ln2()); }
double log10(double x) { return l2(x) * (ld)0.30102999566398119521L; }
float log10f(float x) { return l2(x) * (ld)0.30102999566398119521L; }
float logf(float x) { return l2(x) * ln2(); }
float atan2f(float y, float x) { return at2(y, x); }
float atanf(float x) { return at2(x, 1); }
double floor(double x)
{
    ld r = X1("frndint", x);
    return r > x ? r - 1 : r;
}
float floorf(float x) { return floor(x); }
float ceilf(float x) { return -floor(-x); }
double ceil(double x) { return -floor(-x); }
double trunc(double x) { return x < 0 ? ceil(x) : floor(x); }
double round(double x) { return x < 0 ? -floor(0.5 - x) : floor(x + 0.5); }
double pow(double x, double y)
{
    if (y == 0)
        return 1;
    if (x == 0)
        return 0;
    if (x < 0)
        return ((long long)y & 1) ? -e2(y * l2(-x)) : e2(y * l2(-x));
    return e2(y * l2(x));
}
float powf(float x, float y) { return pow(x, y); }
double cbrt(double x) { return x == 0 ? 0 : x < 0 ? -e2(l2(-x) / 3) : e2(l2(x) / 3); }
float cbrtf(float x) { return cbrt(x); }
double scalbn(double x, int n) { ld r; __asm__("fscale" : "=t"(r) : "0"((ld)x), "u"((ld)n)); return r; }
double ldexp(double x, int n) { return scalbn(x, n); }
float ldexpf(float x, int n) { return scalbn(x, n); }
double hypot(double x, double y) { return X1("fsqrt", (ld)x * x + (ld)y * y); }
double sinh(double x) { return (exp(x) - exp(-x)) / 2; }
double cosh(double x) { return (exp(x) + exp(-x)) / 2; }
double tanh(double x) { return sinh(x) / cosh(x); }
double frexp(double x, int *e)
{
    int k = 0;
    if (x != 0)
        k = (int)floor(l2(x < 0 ? -(ld)x : (ld)x)) + 1;
    *e = k;
    return scalbn(x, -k);
}

/* ---- gibt es im Block nicht */
void abort(void);
void *stderr;
#define NO(f) int f(void) { abort(); return 0; }
/* aacdec: Fassung des Kodierers aus dem Text, nur fuer einen alten Fehler */
int __isoc99_sscanf(const char *s, const char *f, ...) { return 0; }
NO(__xpg_strerror_r) NO(clock) NO(clock_gettime) NO(fclose)
NO(fcntl64) NO(fdopen) NO(fprintf) NO(fputs) NO(fread) NO(gettimeofday)
NO(gmtime_r) NO(iconv_close) NO(iconv_open) NO(iconv) NO(isatty) NO(localtime_r) NO(mktime)
NO(open64) NO(setvbuf) NO(strftime) NO(strtod) NO(strtol) NO(strtoll)
NO(strtoul) NO(strtoull)
float fminf(float a, float b) { return a < b ? a : b; }
float fmaxf(float a, float b) { return a > b ? a : b; }
