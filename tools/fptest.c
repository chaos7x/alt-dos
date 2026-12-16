/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Gegenprobe des x87-Emulators (drivers/fpcore.c) gegen den echten x87
 * des Wirts (x86-64 Linux):
 *
 *   gcc -O1 -o /tmp/fptest tools/fptest.c drivers/fpcore.c drivers/fptrans.c
 *   /tmp/fptest [Anzahl] [Startwert] [Befehl-Hex]
 *
 * Je Versuch: zufaelliger Zustand (Kontrollwort mit RC/PC/Masken, Stapel
 * mit Sonderwerten), ein zufaelliger Befehl (alle D8-DF-Formen, Speicher-
 * operand mit passenden Zufallswerten). Der Wirt laedt den Zustand per
 * FRSTOR, fuehrt den Befehl aus und sichert per FNSAVE; der Emulator
 * rechnet dasselbe. Verglichen werden Register, Statuswort, Tags und der
 * geschriebene Speicher; Abweichungen werden ausgegeben. Transzendente
 * Befehle (F0-F3, F9, FB, FE, FF) vergleicht -t mit Toleranz in ulp.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../drivers/fpcore.h"

static unsigned long long rs = 88172645463325252ULL;
static unsigned long long rnd64(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return rs;
}
static unsigned rn(unsigned n) { return (unsigned)(rnd64() % n); }

/* interessanter 80-Bit-Wert */
static void gen80(u8 *p)
{
    unsigned long long m = rnd64();
    unsigned e, k = rn(24);
    if (rn(4) == 0)                             /* Rundungsgrenzen         */
        m = (m & ~0xFFFFFFFFFFULL) | (rn(2) ? 0xFFFFFFFFFFULL >> rn(40) : 1ULL << rn(40));
    if (rn(6) == 0)
        m &= 0xFFFFFFFF00000000ULL << rn(32);
    m |= 1ULL << 63;
    switch (k) {
    case 0: e = 0; m = 0; break;                            /* Null    */
    case 1: e = 0; m >>= 1 + rn(63); break;                 /* Denormal */
    case 2: e = 0x7FFF; m = 1ULL << 63; break;              /* Unendl. */
    case 3: e = 0x7FFF; m |= 1ULL << 62; break;             /* QNaN    */
    case 4: e = 0x7FFF; m &= ~(1ULL << 62); if (!(m << 2)) m |= 1; break; /* SNaN */
    case 5: e = 1 + rn(0x7FFE); m &= ~(1ULL << 63); break;  /* Unnormal */
    case 6: e = rn(2) ? 0x7FFF : 0; m &= ~(1ULL << 63) & (rn(2) ? ~0ULL : 0); if (e == 0) m |= 1ULL << 63; break;
    case 7: case 8: e = 1 + rn(40); break;                  /* sehr klein */
    case 9: e = 0x7FFE - rn(40); break;                     /* sehr gross */
    case 10: e = 0x3FFF + rn(64); m &= ~0ULL << (63 - rn(64)); break; /* Ganzzahlen */
    case 11: e = 0x3F80 - rn(30) + 0x7F * 0 ; break;        /* um 2^-126 */
    case 12: e = 0x3C01 - 5 + rn(10); break;                /* um 2^-1022 */
    case 13: e = 0x3FFF + 127 - 3 + rn(6); break;           /* um FLT_MAX */
    case 14: e = 0x3FFF + 1023 - 3 + rn(6); break;
    case 15: e = 0x3FFF - 126 - 23 - 3 + rn(30); break;     /* float-Denormal */
    case 16: e = 0x3FFF - 1022 - 52 - 3 + rn(60); break;
    default: e = 0x3FFF - 70 + rn(140);
    }
    memcpy(p, &m, 8);
    e |= rn(2) << 15;
    p[8] = (u8)e;
    p[9] = (u8)(e >> 8);
}

static void genmem(u8 *b, int esc, int reg)
{
    int i;
    for (i = 0; i < 108; i++)
        b[i] = (u8)rnd64();
    if (esc == 0 || (esc == 1 && reg < 4)) {    /* m32real                 */
        unsigned v = (unsigned)rnd64(), k = rn(8);
        if (k == 0) v &= 0x807FFFFF;
        if (k == 1) v |= 0x7F800000;
        if (k == 2) v = (v & 0x80000000) | 0x7F800000;
        if (k == 3) v &= 0x80000000;
        if (k == 4) v = (v & 0x803FFFFF) | 0x7F800000;
        memcpy(b, &v, 4);
    } else if (esc == 4 || (esc == 5 && reg < 4)) {
        unsigned long long v = rnd64(), k = rn(8);
        if (k == 0) v &= 0x800FFFFFFFFFFFFFULL;
        if (k == 1) v |= 0x7FF0000000000000ULL;
        if (k == 2) v = (v & 0x8000000000000000ULL) | 0x7FF0000000000000ULL;
        if (k == 3) v &= 0x8000000000000000ULL;
        if (k == 4) v = (v & 0x8007FFFFFFFFFFFFULL) | 0x7FF0000000000000ULL;
        memcpy(b, &v, 8);
    } else if (esc == 3 && reg == 5) {
        gen80(b);
    } else if (esc == 7 && reg == 4) {          /* BCD                     */
        for (i = 0; i < 9; i++)
            b[i] = (u8)(rn(10) | rn(10) << 4);
        b[9] &= 0x80;
        if (rn(3) == 0)
            for (i = rn(9); i < 9; i++)
                b[i] = 0;
    } else if (rn(3) == 0) {                    /* kleine Ganzzahlen       */
        int v = (int)rn(200) - 100;
        memset(b, v < 0 ? 0xFF : 0, 8);
        memcpy(b, &v, 2);
    }
}

typedef void (*jfn)(void *img, void *mem, void *ax);
static u8 *jit;

/* frstor [rdi]; <befehl>; fnsave [rdi]; mov [rdx],ax; ret */
static void run_host(u8 *img, u8 *mem, u16 *ax, int esc, int modrm)
{
    u8 *p = jit;
    *p++ = 0xDD; *p++ = 0x27;                   /* frstor [rdi]            */
    *p++ = 0xD8 + esc;
    *p++ = modrm < 0xC0 ? (u8)((modrm & 0x38) | 0x06) : (u8)modrm; /* [rsi] */
    *p++ = 0xDD; *p++ = 0x37;                   /* fnsave [rdi]            */
    *p++ = 0x66; *p++ = 0x89; *p++ = 0x02;      /* mov [rdx], ax           */
    *p++ = 0xC3;
    ((jfn)jit)(img, mem, ax);
}

static int skip(int esc, int modrm)
{
    int reg = (modrm >> 3) & 7;
    if (modrm < 0xC0) {
        if ((esc == 1 && reg == 1) || (esc == 3 && (reg == 1 || reg == 4 || reg == 6)) ||
            (esc == 5 && (reg == 1 || reg == 5)) || (esc == 7 && reg == 1))
            return 1;                           /* undefiniert bzw. SSE3   */
        return 0;
    }
    if (esc == 1 && reg == 7 && modrm != 0xF8 && modrm != 0xFA && modrm != 0xFC && modrm != 0xFD)
        return 2;                               /* transzendent            */
    if (esc == 1 && reg == 6 && modrm <= 0xF3)
        return 2;
    if (esc == 1 && (modrm == 0xD1 || (modrm >= 0xD2 && modrm <= 0xD7) ||
                     modrm == 0xE2 || modrm == 0xE3 || modrm == 0xE6 || modrm == 0xE7 || modrm == 0xEF))
        return 1;                               /* reserviert              */
    if (esc == 2 && modrm != 0xE9)
        return 1;                               /* FCMOV (P6)              */
    if (esc == 3 && modrm >= 0xC0 && !(modrm >= 0xE2 && modrm <= 0xE3))
        return 1;                               /* FCMOV/FUCOMI, FENI...   */
    if (esc == 7 && modrm >= 0xE8)
        return 1;                               /* FUCOMIP/FCOMIP          */
    if (esc == 7 && modrm >= 0xE1 && modrm <= 0xE7)
        return 1;
    if (esc == 3 && modrm >= 0xE4)
        return 1;
    if (esc == 5 && reg >= 6)
        return 1;
    if (esc == 6 && reg == 3 && modrm != 0xD9)
        return 1;
    return 0;
}

static void fx2str(char *s, const u8 *p)
{
    sprintf(s, "%02X%02X:%02X%02X%02X%02X%02X%02X%02X%02X", p[9], p[8], p[7], p[6],
            p[5], p[4], p[3], p[2], p[1], p[0]);
}

/* groesster Abstand der Register in Einheiten der letzten Stelle; -1 =
   nicht vergleichbar */
static long ulpcmp(const u8 *a, const u8 *b)
{
    long mx = 0;
    int j;
    for (j = 0; j < 8; j++) {
        const u8 *p = a + 28 + 10 * j, *q = b + 28 + 10 * j;
        unsigned long long ma, mb;
        unsigned ea, eb;
        __int128 ka, kb, d;
        if (!memcmp(p, q, 10))
            continue;
        memcpy(&ma, p, 8);
        memcpy(&mb, q, 8);
        ea = p[8] | p[9] << 8;
        eb = q[8] | q[9] << 8;
        if ((ea ^ eb) & 0x8000)
            return -1;
        ea &= 0x7FFF;
        eb &= 0x7FFF;
        if (ea == 0x7FFF || eb == 0x7FFF)
            return -1;
        ka = ((__int128)ea << 63) + (ea ? (__int128)(ma & ~(1ULL << 63)) : (__int128)ma);
        kb = ((__int128)eb << 63) + (eb ? (__int128)(mb & ~(1ULL << 63)) : (__int128)mb);
        d = ka > kb ? ka - kb : kb - ka;
        if (d > 1000)
            return -1;
        if ((long)d > mx)
            mx = (long)d;
    }
    return mx;
}

static void dump(const char *t, const u8 *b, int n)
{
    if (n == 108) {
        int j;
        char s1[32];
        printf("  %s: CW %02X%02X SW %02X%02X TW %02X%02X", t, b[1], b[0], b[5], b[4], b[9], b[8]);
        for (j = 0; j < 8; j++) {
            fx2str(s1, b + 28 + 10 * j);
            printf(" %s", s1);
        }
        printf("\n");
        return;
    }
    {
    int i;
    printf("  %s:", t);
    for (i = 0; i < n; i++)
        printf("%02X", b[n - 1 - i]);
    printf("\n");
    }
}

int main(int argc, char **argv)
{
    long n = argc > 1 ? atol(argv[1]) : 100000, i, bad = 0;
    int only = argc > 3 ? (int)strtol(argv[3], 0, 16) : -1;
    int trans = getenv("FPTRANS") ? atoi(getenv("FPTRANS")) : 0;
    long inexact = 0, maxulp = 0;
    static struct fctx f;
    static u8 img[108], img2[108], mem[128], mem2[128], mem0[128];
    if (argc > 2)
        rs ^= strtoull(argv[2], 0, 0) * 0x9E3779B97F4A7C15ULL;
    jit = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    for (i = 0; i < n; i++) {
        int esc, modrm, k, ms, nw, nst, j, diff = 0;
        u16 ax = 0x1234, ax2 = 0x1234, cw;
        u8 b0[108];
        do {
            esc = rn(8);
            modrm = rn(2) ? rn(0xC0) & 0x38 : 0xC0 + rn(64);
            if (only >= 0) {
                esc = (only >> 8) & 7;
                modrm = only & 0xFF;
                if (modrm < 0xC0)
                    modrm &= 0x38;
                if (skip(esc, modrm) == 1)
                    return 2;
                break;
            }
        } while (skip(esc, modrm) == 1 || (skip(esc, modrm) == 2 && !trans) ||
                 (trans == 2 && skip(esc, modrm) != 2));
        if (getenv("FPDBG"))
            fprintf(stderr, "%02X %02X\n", 0xD8 + esc, modrm);
        /* Ausgangszustand */
        fx_init(&f);
        cw = 0x037F;
        if (rn(2)) cw = (cw & ~0x0C00) | (rn(4) << 10);
        if (rn(2)) cw = (cw & ~0x0300) | (rn(4) << 8);
        if (rn(4) == 0) cw &= ~(1 << rn(6));
        if (rn(8) == 0) cw &= ~0x3F & ~(rn(64));
        f.cw = cw;
        f.sw = (u16)(rn(8) << 11);
        if (rn(3) == 0) f.sw |= (u16)(rn(0x40) & cw & 0x3F);   /* alte, maskierte */
        nst = rn(10);
        f.tw = 0xFFFF;
        for (j = 0; j < 8; j++) {
            u8 v[10];
            gen80(v);
            memcpy(f.r[j].w, v, 10);
        }
        for (j = 0; j < (nst > 8 ? 8 : nst); j++) {
            int p = ((f.sw >> 11) + j) & 7;
            f.tw &= ~(3 << (2 * p));
        }
        if (rn(5) == 0) {                       /* Luecken                 */
            int p = rn(8);
            f.tw |= 3 << (2 * p);
        }
        /* FRSTOR-Bild des Ausgangszustands */
        fx_exec(&f, 5, 0x30, b0, FXM_PM | FXM_O32, &ax);
        fx_exec(&f, 5, 0x20, b0, FXM_PM | FXM_O32, &ax);
        memcpy(img, b0, 108);
        if (esc == 5 && modrm == 0x20) {        /* FRSTOR: Zufallsbild     */
            genmem(mem, 1, 0);
        }
        ms = modrm < 0xC0 ? fx_msize(esc, (modrm >> 3) & 7, FXM_PM | FXM_O32) : 0;
        genmem(mem, esc, (modrm >> 3) & 7);
        if (esc == 5 && modrm == 0x20) {
            memcpy(mem, b0, 108);               /* gueltiges Bild          */
            for (j = 0; j < 8; j++)
                gen80(mem + 28 + 10 * j);
            mem[4] = 0;                          /* keine anstehenden Ausn. */
            mem[5] &= 0x7F;
        }
        if (esc == 1 && modrm == 0x20) {
            memcpy(mem, b0, 28);
            mem[4] &= 0x40;
            mem[5] &= 0x7F;
        }
        if (esc == 1 && modrm == 0x28) {
            mem[1] = (mem[1] & 0x0F) | 0x00;
            mem[0] |= 0x40;
            if (rn(2)) mem[0] |= 0x3F;
        }
        memcpy(mem0, mem, 128);
        memcpy(mem2, mem, 128);
        run_host(img, mem, &ax, esc, modrm);
        nw = fx_exec(&f, esc, modrm, mem2, FXM_PM | FXM_O32, &ax2);
        fx_exec(&f, 5, 0x30, img2, FXM_PM | FXM_O32, &ax2);
        /* Zeiger (IP/DP) nicht vergleichen */
        for (k = 0; k < 108; k++) {
            if (k >= 12 && k < 28)
                continue;
            if (img[k] != img2[k])
                diff = 1;
        }
        if (diff && esc == 1 && modrm == 0xF9) {
            /* FYL2XP1 ausserhalb |x| < 1 - sqrt2/2: undefiniert */
            unsigned e0 = (b0[37] << 8 | b0[36]) & 0x7FFF;
            int top = (b0[5] >> 3) & 7, tg = (b0[8] | b0[9] << 8) >> (2 * top) & 3;
            if (tg != 3 && e0 >= 0x3FFD && e0 != 0x7FFF)
                diff = 0;
        }
        if (diff == 1 && skip(esc, modrm) == 2) {
            /* transzendent: Register bis 2 Einheiten der letzten Stelle,
               C1 (Rundungsrichtung) frei */
            long u = ulpcmp(img, img2);
            diff = 0;
            if (((img[4] ^ img2[4]) | ((img[5] ^ img2[5]) & ~0x02)) || img[8] != img2[8] ||
                img[9] != img2[9] || img[0] != img2[0] || img[1] != img2[1] || u < 0 || u > 2)
                diff = 1;
            else {
                inexact++;
                if (u > maxulp)
                    maxulp = u;
            }
        }
        if (ms & FXS_ST) {
            int len = ms & 0xFF;
            for (k = 0; k < len; k++) {
                if ((esc == 1 && modrm == 0x30) || (esc == 5 && modrm == 0x30))
                    if (k >= 12 && k < 28)
                        continue;
                if (mem[k] != mem2[k])
                    diff = 2;
            }
            (void)nw;
        }
        if (modrm == 0xE0 && esc == 7 && ax != ax2)
            diff = 3;
        if (diff) {
            char s1[32];
            bad++;
            if (bad > 40)
                printf("#%ld %02X %02X  cw %04X  (Abweichung %d) kurz\n", i, 0xD8 + esc, modrm, cw, diff);
            if (bad <= 40) {
                printf("#%ld %02X %02X  cw %04X  (Abweichung %d)\n", i, 0xD8 + esc, modrm, cw, diff);
                dump("vorher ", b0, 108);
                if (modrm < 0xC0)
                    dump("mem    ", mem0, (ms & 0xFF) ? ms & 0xFF : 10);
                dump("x87    ", img, 108);
                dump("emu    ", img2, 108);
                if (ms & FXS_ST) {
                    dump("mem x87", mem, ms & 0xFF);
                    dump("mem emu", mem2, ms & 0xFF);
                }
                fx2str(s1, b0 + 28);
                (void)s1;
            }
        }
    }
    if (trans)
        printf("transzendent: %ld nicht bitgleich (hoechstens %ld Einheiten)\n", inexact, maxulp);
    printf("%ld Versuche, %ld Abweichungen\n", n, bad);
    return bad != 0;
}
