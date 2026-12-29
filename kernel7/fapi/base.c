/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Start und Ende, Zeichen, Fehler, Speicher, Zeit */
#include "lib.h"

static const char *args;
void main(void);

void _start(const char *a, const char *env, uint32_t env_len)
{
    args = a;
    lib_env_init(env, env_len);
    main();
    DosExit(0);
}

void DosExit(unsigned rc) { nk_exit((int32_t)(rc & 0xFF)); }

unsigned DosGetArgs(char *buf)
{
    lib_cp437(buf, FAPI_ARGLEN, args, lib_len(args));
    return 0;
}

void *memset(void *d, int c, size_t n)
{
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}
__attribute__((weak)) size_t strlen(const char *s)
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
void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    uint32_t k = n >> 2;
    __asm__ volatile("rep movsl; mov %3, %%ecx; rep movsb"
                     : "+D"(d), "+S"(s), "+c"(k) : "r"(n & 3) : "memory");
    return r;
}
void *memmove(void *d, const void *s, size_t n)
{
    char *a = (char *)d + n - 1;
    const char *b = (const char *)s + n - 1;
    if ((char *)d <= (const char *)s || (char *)d >= (const char *)s + n)
        return memcpy(d, s, n);         /* aufwaerts ist dann sicher */
    __asm__ volatile("std; rep movsb; cld" : "+D"(a), "+S"(b), "+c"(n) : : "memory", "cc");
    return d;
}
unsigned lib_len(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}
char lib_up(char c)
{
    if (c >= 'a' && c <= 'z')
        return (char)(c - 32);
    if ((uint8_t)c < 128)
        return c;
    return (char)uni_cp437(uni_up(cp437_uni((uint8_t)c)));
}

unsigned lib_utf8(char *d, unsigned max, const char *s)
{
    unsigned n = 0;
    for (; *s; s++) {
        if (n + 4 > max)
            return 0;
        n += utf8_put(d + n, cp437_uni((uint8_t)*s));
    }
    d[n] = 0;
    return n;
}
void lib_cp437(char *d, unsigned max, const char *s, uint32_t n)
{
    while (n && --max) {
        uint16_t u = utf8_get(&s, &n);
        uint8_t c = u < 128 ? (uint8_t)u : uni_cp437(u);
        *d++ = (char)(c ? c : '?');
    }
    *d = 0;
}

unsigned lib_err(int32_t r)
{
    static const uint16_t t[] = {
        [-NK_E_NOCALL] = 1, [-NK_E_ARG] = 87, [-NK_E_PTR] = 487,
        [-NK_E_HANDLE] = 6, [-NK_E_NOMEM] = 8, [-NK_E_TIMEOUT] = 640,
        [-NK_E_NOTFOUND] = 2, [-NK_E_FORMAT] = 193, [-NK_E_DENIED] = 5,
        [-NK_E_INTR] = 95, [-NK_E_IO] = 30, [-NK_E_EXISTS] = 80,
        [-NK_E_FULL] = 112, [-NK_E_BUSY] = 32, [-NK_E_NOTEMPTY] = 5,
        [-NK_E_VOLUME] = 17, [-NK_E_PIPE] = 109, [-NK_E_NOMEDIA] = 21,
        [-NK_E_NONET] = 1231, [-NK_E_RESET] = 1236,
    };
    if (r >= 0)
        return (unsigned)r;
    r = -r;
    return FAPI_ERR(r < (int)(sizeof t / sizeof *t) ? t[r] : 1);
}

/* --- Speicher ----------------------------------------------------------- */

unsigned DosAllocMem(unsigned long n)
{
    return lib_err(nk3(NK_MEM_ALLOC, 0, n, NKP_R | NKP_W));
}
unsigned DosFreeMem(unsigned a) { return lib_err(nk2(NK_MEM_FREE, a, 0)); }

/* --- Zeit --------------------------------------------------------------- */

static const uint8_t tage[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

static unsigned monat(unsigned m, unsigned y)
{
    return tage[m] + (m == 1 && !(y & 3) && y != 2100);
}
static unsigned jahr(unsigned y) { return y & 3 || y == 2100 ? 365 : 366; }

unsigned lib_fat(uint32_t t)
{
    unsigned d = t / 86400, s = t % 86400, y = 1970, m = 0, n;
    for (; d >= (n = jahr(y)); y++)
        d -= n;
    for (; d >= (n = monat(m, y)); m++)
        d -= n;
    if (y < 1980)
        return 0;
    return ((y - 1980) << 9 | (m + 1) << 5 | (d + 1)) << 16 |
           s / 3600 << 11 | s / 60 % 60 << 5 | s % 60 / 2;
}
uint32_t lib_unix(unsigned date, unsigned time)
{
    unsigned y, m = (date >> 5 & 15) - 1, d = (date & 31) - 1, i, h = time >> 11,
             mi = time >> 5 & 63, s = (time & 31) * 2, to = 1980 + (date >> 9 & 127);
    if (m > 11 || d >= monat(m, to) || h > 23 || mi > 59 || s > 59 || to > 2105)
        return 0;
    for (y = 1970; y < to; y++)
        d += jahr(y);
    for (i = 0; i < m; i++)
        d += monat(i, to);
    return d * 86400 + h * 3600 + mi * 60 + s;
}

unsigned DosGetDateTime(void *v)
{
    uint16_t *p = v;
    struct nk_sysinfo i;
    unsigned t;
    nk1(NK_SYSINFO, &i);
    t = lib_fat(i.time);
    p[0] = (unsigned short)(t >> 16);
    p[1] = (unsigned short)t;
    return 0;
}
unsigned DosSetDateTime(const unsigned short *p)
{
    uint32_t t = lib_unix(p[0], p[1]);
    return t ? lib_err(nk1(NK_SETTIME, t)) : FAPI_ERR_ARG;
}
unsigned lib_ticks(uint64_t us)         /* 100 Hz */
{
    uint32_t hi = (uint32_t)(us >> 32), lo = (uint32_t)us;
    __asm__("divl %2" : "+a"(lo), "+d"(hi) : "r"(10000));   /* < 497 Tage */
    return lo;
}
unsigned DosQTicks(void)
{
    uint64_t us;
    nk1(NK_CLOCK, &us);
    return lib_ticks(us);
}
unsigned DosYield(void) { return lib_err(nk0(NK_YIELD)); }

unsigned DosSleep(unsigned ms)
{
    if (lib_brk < 0)
        nk_sleep(ms);
    else if (!nk_wait1(lib_brk, ms))
        lib_brk_call();
    return 0;
}

unsigned DosRandom(void *b, unsigned n) { return lib_err(nk2(NK_RANDOM, b, n)); }

unsigned DosShutdown(unsigned restart)
{
    unsigned r = lib_err(nk1(NK_SHUTDOWN, restart ? NKD_REBOOT : NKD_HALT));
    while (!r)
        nk_sleep(NK_FOREVER);
    return r;
}

/* --- Codepage: bisher nur eine ------------------------------------------ */

unsigned DosGetCp(void) { return 437; }
unsigned DosCpList(unsigned i) { return i ? FAPI_ERR_ARG : 437; }
unsigned DosSetCp(unsigned cp) { return cp == 437 ? 0 : FAPI_ERR_NOSUPPORT; }
