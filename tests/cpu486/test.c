/* SPDX-License-Identifier: GPL-2.0-or-later
 * Pruefprogramm der 486-Kette (docs/BUILD-32.md): ruft die Teile der libgcc,
 * die der Compiler von sich aus braucht, und vergleicht mit festen Werten.
 * Ausgabe auf Bildschirm und Port E9h. Mit -march=i686 gebaut muss es auf
 * dem 486 mit "Ungueltiger Befehl" enden - die Gegenprobe. Dazu probiert
 * probe() neuere Befehle einzeln: lehnt die CPU (oder der Emulator) sie ab? */
typedef unsigned long long u64;
typedef unsigned int u32;

static volatile unsigned short *vid = (void *)0xB8000;
static int col, row, bad, n;

static inline void outb(unsigned short p, unsigned char v)
{ __asm__ volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }

static void out(const char *s)
{
    for (; *s; s++) {
        outb(0xE9, *s);
        if (*s == '\n') { col = 0; row++; continue; }
        vid[row * 80 + col++] = 0x0700 | (unsigned char)*s;
    }
}

static void hex(u32 v)
{
    char b[9];
    for (int i = 7; i >= 0; i--, v >>= 4) b[i] = "0123456789ABCDEF"[v & 15];
    b[8] = 0;
    out(b);
}

static void dec(int v)
{
    char b[2] = { '0' + v % 10, 0 };
    if (v > 9) dec(v / 10);
    out(b);
}

void ud_c(u32 eip)
{
    const unsigned char *p = (void *)eip;
    out("Ungueltiger Befehl bei "); hex(eip); out(": ");
    hex(p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]);
    out("\nENDE ABBRUCH\n");
    outb(0xF4, 2);
}

static void is(const char *name, u64 got, u64 want)
{
    n++;
    if (got == want) return;
    bad++;
    out(name); out(": "); hex(got >> 32); hex(got); out(" statt ");
    hex(want >> 32); hex(want); out("\n");
}

/* volatile: nichts beim Uebersetzen ausrechnen */
static volatile u64 a = 0xFEDCBA9876543210ULL, b = 0x12345678ULL;
static volatile long long s = -1234567890123456789LL, t = 1000003;
static volatile u32 x = 0x00F0A000, one = 1;
static volatile int sh = 37;
static volatile double d = -1.5e15, e = 0.1;
static volatile float f = 3.0e18f;

/* ohne Zweige: hier nimmt GCC ab i686 CMOV */
static __attribute__((noinline)) int mx(int p, int q) { return p > q ? p : q; }

/* Adresse hinter dem probierten Befehl; start.asm setzt sie bei Ausnahme 6
 * auf 0 und macht dort weiter */
volatile u32 ud_skip;

#define PROBE(name, ins) do { \
    static u32 m[2]; \
    __asm__ volatile("movl $1f, ud_skip\n\t" ins "\n1:" \
        : : "D"(m) : "eax", "ebx", "ecx", "edx", "cc", "memory"); \
    out(" " name); out(ud_skip ? "=ja" : "=nein"); ud_skip = 0; \
    } while (0)

static __attribute__((noinline)) void probe(void)
{
    out("CPU kennt:");
    PROBE("BSWAP", "bswap %%eax");
    PROBE("CPUID", "xorl %%eax,%%eax; cpuid");
    PROBE("RDTSC", "rdtsc");
    PROBE("CMPXCHG8B", "cmpxchg8b (%%edi)");
    PROBE("CMOV", "cmovne %%ecx,%%eax");
    PROBE("FCOMI", "fldz; fcomip %%st(0),%%st");
    out("\n         ");
    PROBE("NOPL", "nopl (%%edi)");
    PROBE("ENDBR32", ".byte 0xF3,0x0F,0x1E,0xFB");
    PROBE("MMX", "movd %%eax,%%mm0; emms");
    __asm__ volatile("fninit");
    out("\n");
}

void main(void)
{
    volatile u32 v = 5;
    for (int i = 0; i < 80 * 25; i++) vid[i] = 0x0720;
    out("AT-DOS 7.x, Pruefprogramm der GCC-Kette, Ziel " ZIEL "\n");
    is("max", mx(x, sh), 0x00F0A000);
    is("udivdi3", a / b, 0xE00000077ULL);
    is("umoddi3", (a / b) * b + a % b, a);
    is("divdi3", s / t, (u64)-1234564186430LL);
    is("moddi3", (s / t) * t + s % t, s);
    is("muldi3", a * b, 0x3D70A3D70B88D780ULL);
    is("ashldi3", b << sh, 0x12345678ULL << 37);
    is("lshrdi3", a >> sh, 0xFEDCBA9876543210ULL >> 37);
    is("ashrdi3", s >> sh, (u64)(-1234567890123456789LL >> 37));
    is("popcount", __builtin_popcountll(a), 32);
    is("clz", __builtin_clzll(b), 35);
    is("ctz", __builtin_ctzll(a), 4);
    is("ffs", __builtin_ffsll(a), 5);
    is("parity", __builtin_parity(x), 0);
    is("bswap", __builtin_bswap64(a), 0x1032547698BADCFEULL);
    is("fixdfdi", (long long)d, (u64)-1500000000000000LL);
    is("fixunssfdi", (u64)f, 0x29A2240000000000ULL);
    is("floatdidf", (long long)((double)s * e) / 1000000, (u64)-123456789012LL);
    is("floatundidf", (u64)((double)(a >> 12)), a >> 12);
    is("cmpxchg", __sync_val_compare_and_swap(&v, 5, 9) * 16 + v, 0x59);
    is("xadd", __sync_fetch_and_add(&v, one) * 16 + v, 0x9A);
    dec(n); out(" Pruefungen, "); dec(bad); out(" Fehler\n");
    probe();
    out(bad ? "ENDE FEHLER\n" : "ENDE OK\n");
    outb(0xF4, bad ? 1 : 0);
}
