/* SPDX-License-Identifier: GPL-2.0-or-later AND bzip2-1.0.6 */
/*
 * bzip2 entpacken (siehe bz2.h: GEAENDERTE FASSUNG von libbzip2 1.0.8,
 * Copyright (C) 1996-2019 Julian Seward, LICENSES/bzip2-1.0.6.txt).
 *
 * Speicher waechst mit dem Block, nicht mit der Angabe im Kopf - eine
 * kleine Datei braucht auch mit -9 gepackt wenig. Drei Stufen, die naechste
 * erst, wenn die vorige nicht reicht (auch mitten im Block):
 *   M_FAST   4 Byte je Zeichen, tt[] wie im Original
 *   M_SMALL  2,5 Byte (ll16 + ll4 = "bzip2 -s")
 *   M_XMS    nur unter DOS (gebundener Stub): 5 Byte je Zeichen im XMS,
 *            je Zeichen ein Transport - langsam, geht aber mit 640 KB
 */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "bz2.h"

unsigned (*bz_read)(bu8 *buf, unsigned n);
int      (*bz_write)(const bu8 *p, unsigned n);
bu32 bz_nin, bz_nout;

#define M_FAST  0
#define M_SMALL 1
#define M_XMS   2

#define ISZ 2048
#define OSZ 4096
#define WSZ 512
#define SBUF 2048

struct dwork {
    bu32 crctab[256];                   /* vorn, wie in bz2enc.c         */
    bu8  seen[256];                     /* Folge -> Zeichen              */
    bu8  ib[ISZ], ob[OSZ], wb[WSZ], sb[SBUF];
    bu32 lim[BZ_GROUPS][22];            /* groesster Code je Laenge, links- */
    bu32 base[BZ_GROUPS][22];           /* buendig in 32 Bit                */
    bu16 perm[BZ_GROUPS][BZ_ALPHA];
    bu8  minl[BZ_GROUPS], len[BZ_ALPHA];
    bu8  mtf[256];
    bu32 cftab[257], cfcopy[257];
    unsigned tt[BZ_SEGS], ll4[8];
};
#define D ((struct dwork *)bz_work)
typedef char dwork_ok[sizeof(struct dwork) <= BZ_WORK ? 1 : -1];

/* Zufallstabelle fuer Bloecke aus bzip2 0.9.0 und aelter */
static const bu16 rnums[512] = {
    619, 720, 127, 481, 931, 816, 813, 233, 566, 247, 985, 724, 205, 454,
    863, 491, 741, 242, 949, 214, 733, 859, 335, 708, 621, 574, 73, 654,
    730, 472, 419, 436, 278, 496, 867, 210, 399, 680, 480, 51, 878, 465,
    811, 169, 869, 675, 611, 697, 867, 561, 862, 687, 507, 283, 482, 129,
    807, 591, 733, 623, 150, 238, 59, 379, 684, 877, 625, 169, 643, 105,
    170, 607, 520, 932, 727, 476, 693, 425, 174, 647, 73, 122, 335, 530,
    442, 853, 695, 249, 445, 515, 909, 545, 703, 919, 874, 474, 882, 500,
    594, 612, 641, 801, 220, 162, 819, 984, 589, 513, 495, 799, 161, 604,
    958, 533, 221, 400, 386, 867, 600, 782, 382, 596, 414, 171, 516, 375,
    682, 485, 911, 276, 98, 553, 163, 354, 666, 933, 424, 341, 533, 870,
    227, 730, 475, 186, 263, 647, 537, 686, 600, 224, 469, 68, 770, 919,
    190, 373, 294, 822, 808, 206, 184, 943, 795, 384, 383, 461, 404, 758,
    839, 887, 715, 67, 618, 276, 204, 918, 873, 777, 604, 560, 951, 160,
    578, 722, 79, 804, 96, 409, 713, 940, 652, 934, 970, 447, 318, 353,
    859, 672, 112, 785, 645, 863, 803, 350, 139, 93, 354, 99, 820, 908,
    609, 772, 154, 274, 580, 184, 79, 626, 630, 742, 653, 282, 762, 623,
    680, 81, 927, 626, 789, 125, 411, 521, 938, 300, 821, 78, 343, 175,
    128, 250, 170, 774, 972, 275, 999, 639, 495, 78, 352, 126, 857, 956,
    358, 619, 580, 124, 737, 594, 701, 612, 669, 112, 134, 694, 363, 992,
    809, 743, 168, 974, 944, 375, 748, 52, 600, 747, 642, 182, 862, 81,
    344, 805, 988, 739, 511, 655, 814, 334, 249, 515, 897, 955, 664, 981,
    649, 113, 974, 459, 893, 228, 433, 837, 553, 268, 926, 240, 102, 654,
    459, 51, 686, 754, 806, 760, 493, 403, 415, 394, 687, 700, 946, 670,
    656, 610, 738, 392, 760, 799, 887, 653, 978, 321, 576, 617, 626, 502,
    894, 679, 243, 440, 680, 879, 194, 572, 640, 724, 926, 56, 204, 700,
    707, 151, 457, 449, 797, 195, 791, 558, 945, 679, 297, 59, 87, 824,
    713, 663, 412, 693, 342, 606, 134, 108, 571, 364, 631, 212, 174, 643,
    304, 329, 343, 97, 430, 751, 497, 314, 983, 374, 822, 928, 140, 206,
    73, 263, 980, 736, 876, 478, 430, 305, 170, 514, 364, 692, 829, 82,
    855, 953, 676, 246, 369, 970, 294, 750, 807, 827, 150, 790, 288, 923,
    804, 378, 215, 828, 592, 281, 565, 555, 710, 82, 896, 831, 547, 261,
    524, 462, 293, 465, 502, 56, 661, 821, 976, 991, 658, 869, 905, 758,
    745, 193, 768, 550, 608, 933, 378, 286, 215, 979, 792, 961, 61, 688,
    793, 644, 986, 403, 106, 366, 905, 644, 372, 567, 466, 434, 645, 210,
    389, 550, 919, 135, 780, 773, 635, 389, 707, 100, 626, 958, 165, 504,
    920, 176, 193, 713, 857, 265, 203, 50, 668, 108, 645, 990, 626, 197,
    510, 357, 358, 850, 858, 364, 936, 638 };

static unsigned ip, in, op;             /* Ein- und Ausgabepuffer       */
static bu32 bb;                         /* Bits, linksbuendig           */
static unsigned live, pad;              /* gueltige Bits, davon hinter dem Ende */
static int mode, err;
static unsigned ntt, selsel;
static bu8 __far *sel;                  /* Tabelle je 50 Zeichen        */
static bu32 nblock, tpos;
static bu32 crc;
static int rnd;                         /* Block verwuerfelt            */
static unsigned rtogo, rpos;

void bz_crcinit(void)
{
    unsigned i, k;
    bu32 c;
    for (i = 0; i < 256; i++) {
        c = (bu32)i << 24;
        for (k = 0; k < 8; k++)
            c = c & 0x80000000UL ? (c << 1) ^ 0x04C11DB7UL : c << 1;
        bz_crctab[i] = c;
    }
}

int bz_grow(unsigned *tab, unsigned k)
{
    unsigned s = DosAllocSeg(0);
    if (FAPI_FAILED(s) || !s)
        return 1;
    tab[k] = s;
    return 0;
}

void bz_drop(unsigned *tab, unsigned n)
{
    while (n--)
        if (tab[n]) {
            DosFreeSeg(tab[n]);
            tab[n] = 0;
        }
}

bu32 bz_freekb(void)
{
    static struct fapi_meminfo mi;
    static struct fapi_cacheinfo ci;
    bu32 kb;
    mi.free_kb32 = 0;
    DosMemInfo(&mi);
    kb = mi.free_kb32 ? mi.free_kb32 : mi.free_kb;
    ci.kb = ci.min_kb = ci.max_kb = 0;  /* dazu, was der Cache abgibt   */
    if (!DosCacheInfo(&ci) && ci.max_kb > ci.min_kb && ci.kb > ci.min_kb)
        kb += ci.kb - ci.min_kb;
    return kb;
}

bu32 bz_100k(unsigned k)
{
    bu32 n = 0;
    while (k--)
        n += 100000UL;
    return n;
}

/* ---- Bits lesen ---------------------------------------------------------- */
static void refill(void)
{
    while (live <= 24) {
        if (ip == in) {
            ip = 0;
            in = pad ? 0 : bz_read(D->ib, ISZ);
            bz_nin += in;
        }
        if (ip < in)
            bb |= (bu32)D->ib[ip++] << (24 - live);
        else
            pad += 8;                   /* Ende: Nullen, gezaehlt       */
        live += 8;
    }
}

static unsigned bits(unsigned n)            /* 1 .. 16                      */
{
    unsigned v;
    if (live < n)
        refill();
    v = (unsigned)(bb >> 16) >> (16 - n);
    bb <<= n;
    live -= n;
    return v;
}

#define at_eof()  (live < pad)          /* mehr verbraucht als da war   */

static bu32 bits32(void)
{
    bu32 v = (bu32)bits(16) << 16;
    return v | bits(16);
}

/* ---- Ausgabe ------------------------------------------------------------- */
static void oflush(void)
{
    if (op && !err && bz_write(D->ob, op))
        err = BZ_EWRITE;
    bz_nout += op;
    op = 0;
}

/* ---- XMS (nur unter DOS) -------------------------------------------------- */
static struct { bu32 len; bu16 sh; bu32 so; bu16 dh; bu32 dto; } xm;
static void (__far *xmsfn)(void);
static bu16 xh;                         /* Handle, 0 = keins            */
static bu32 xtt;                        /* Beginn der 4-Byte-Tabelle =  */
                                        /* so viele Zeichen passen      */

unsigned xms_there(void);
#pragma aux xms_there = "mov ax,4300h" "int 2Fh" "xor ah,ah" __value [__ax] __modify [__bx __cx __dx __si __di __es];
void __far *xms_entry(void);
#pragma aux xms_entry = "mov ax,4310h" "int 2Fh" "mov dx,es" "mov ax,bx" \
    __value [__dx __ax] __modify [__bx __cx __si __di __es];
unsigned xms_call(unsigned fn, unsigned dx, void *si);
#pragma aux xms_call = "call dword ptr xmsfn" \
    __parm [__ax] [__dx] [__si] __value [__ax] __modify [__bx __cx __dx __di __es];
unsigned xms_get(unsigned kb);
#pragma aux xms_get = "mov ah,9" "call dword ptr xmsfn" "neg ax" "sbb ax,ax" "and ax,dx" \
    __parm [__dx] __value [__ax] __modify [__bx __cx __dx __si __di __es];

unsigned xms_max(void);                 /* groesster freier Block, KB    */
#pragma aux xms_max = "mov ah,8" "call dword ptr xmsfn" \
    __value [__ax] __modify [__bx __cx __dx __si __di __es];

/* DOS: der Stub traegt sein eigenes Segment in den Gate-Zeiger ein */
#define under_dos()  (*(volatile unsigned *)4 != 0x23)

static int xmove(int out, bu32 off, void __far *p, unsigned n)
{
    xm.len = n;
    if (out) {
        xm.sh = 0;  xm.so = (bu32)p;
        xm.dh = xh; xm.dto = off;
    } else {
        xm.sh = xh; xm.so = off;
        xm.dh = 0;  xm.dto = (bu32)p;
    }
    if (xms_call(0x0B00, 0, &xm) == 1)
        return 0;
    err = BZ_EMEM;
    return 1;
}

static int xms_open(bu32 nmax)
{
    unsigned kb, k;

    if (xh)
        return 0;
    if (!under_dos() || xms_there() != 0x80)
        return 1;
    xmsfn = (void (__far *)(void))xms_entry();
    xtt = nmax + 2 & ~1UL;
    kb = (unsigned)((xtt + (xtt << 2)) >> 10) + 1;
    k = xms_max();
    if (k < kb) {                       /* weniger da: kleine Dateien     */
        kb = k;                         /* passen trotzdem (204 * 5 =     */
        for (xtt = 0; k; k--)           /* 1020 Byte je KB)               */
            xtt += 204;
    }
    xh = kb ? xms_get(kb) : 0;
    return !xh;
}

static void xms_close(void)
{
    if (xh)
        xms_call(0x0A00, xh, 0);
    xh = 0;
}

/* ---- Zeichen des Blocks ablegen ------------------------------------------ */
/* Speicher reicht nicht: eine Stufe tiefer, das Bisherige mitnehmen */
static int down(bu32 nmax)
{
    bu32 i, j;
    unsigned k;

    if (mode == M_FAST) {
        for (i = 0; i < nblock; i++)    /* am Ort zusammenschieben      */
            *bz_p16(D->tt, i) = (bu8)*bz_p32(D->tt, i);
        mode = M_SMALL;
        k = (unsigned)((nblock + 32767U) >> 15);
    } else if (mode == M_SMALL && !xms_open(nmax) && nblock < xtt) {
        for (i = 0; i < nblock; i += SBUF) {
            for (j = i, k = 0; k < SBUF && j < nblock; j++)
                D->sb[k++] = (bu8)*bz_p16(D->tt, j);
            if (j < nblock || !(k & (SBUF - 1)))
                xmove(1, i, D->sb, SBUF);
        }                               /* angefangener Puffer bleibt    */
        mode = M_XMS;
        k = 0;
    } else
        return 1;
    while (ntt > k)
        bz_drop(D->tt + --ntt, 1);
    return 0;
}

static int put_run(unsigned c, bu32 n, bu32 nmax)
{
    bu32 left;
    unsigned k;

    if (n > nmax - nblock)
        return err = BZ_EDATA;
    while (n) {
        if (mode == M_XMS) {
            if (nblock >= xtt)
                return err = BZ_EMEM;
            k = (unsigned)nblock & (SBUF - 1);
            D->sb[k] = (bu8)c;
            nblock++;
            n--;
            if (k == SBUF - 1 && xmove(1, nblock - SBUF, D->sb, SBUF))
                return err;
            continue;
        }
        left = mode == M_FAST ? 16384 - ((unsigned)nblock & 16383)
                              : 32768U - ((unsigned)nblock & 32767);
        if ((unsigned)(nblock >> (mode == M_FAST ? 14 : 15)) >= ntt) {
            if (bz_grow(D->tt, ntt)) {
                if (down(nmax))
                    return err = BZ_EMEM;
            } else
                ntt++;
            continue;
        }
        if (left > n)
            left = n;
        k = (unsigned)left;
        if (mode == M_FAST) {
            bu32 __far *p = bz_p32(D->tt, nblock);
            do *p++ = c; while (--k);
        } else {
            bu16 __far *p = bz_p16(D->tt, nblock);
            do *p++ = c; while (--k);
        }
        nblock += left;
        n -= left;
    }
    return 0;
}

/* ---- Ruecktransformation vorbereiten ------------------------------------- */
static bu32 get_ll(bu32 i)
{
    unsigned h = *bz_p8(D->ll4, i >> 1);
    return *bz_p16(D->tt, i) | ((bu32)((i & 1) ? h >> 4 : h & 15) << 16);
}

static void set_ll(bu32 i, bu32 v)
{
    bu8 __far *p = bz_p8(D->ll4, i >> 1);
    unsigned h = (unsigned)(v >> 16);
    *bz_p16(D->tt, i) = (bu16)v;
    *p = (bu8)((i & 1) ? (*p & 0x0F) | (h << 4) : (*p & 0xF0) | h);
}

#ifdef CPU386
void bz_link32(const unsigned *tt, bu32 *cf, bu32 *pn);         /* bz386.asm */
void bz_walk32(const unsigned *tt, bu8 *b, unsigned n, bu32 *pos);
#endif

static int prepare_fast(void)
{
#ifdef CPU386
    bz_link32(D->tt, D->cftab, &nblock);
#else
    bu32 i;
    for (i = 0; i < nblock; i++) {
        unsigned c = (bu8)*bz_p32(D->tt, i);
        *bz_p32(D->tt, D->cftab[c]++) |= i << 8;
    }
#endif
    return 0;
}

static int prepare_small(bu32 orig, bu32 nmax)
{
    bu32 i, j, t;
    unsigned k;

    for (k = 0; k < (unsigned)((nblock + 131071UL) >> 17); k++)
        if (!D->ll4[k] && bz_grow(D->ll4, k))
            return down(nmax) ? BZ_EMEM : 1;
    for (k = 0; k < 257; k++)
        D->cfcopy[k] = D->cftab[k];
    for (i = 0; i < nblock; i++) {
        k = (bu8)*bz_p16(D->tt, i);
        set_ll(i, D->cfcopy[k]++);
    }
    i = orig;                           /* Zeiger umkehren              */
    j = get_ll(i);
    t = nblock;
    do {
        bu32 v = get_ll(j);
        set_ll(j, i);
        i = j;
        j = v;
    } while (i != orig && t--);         /* kaputte Daten: nie endlos     */
    return 0;
}

/* tt[] entsteht im XMS: 256 aufsteigende Folgen, je 256 Byte gepuffert */
static int prepare_xms(void)
{
    unsigned s, k, c, n;
    bu32 i;
    bu32 __far *q;
    bu8 *cnt = D->len;                  /* 258 Byte, hier frei          */

    k = (unsigned)nblock & (SBUF - 1);  /* Rest der Zeichen              */
    if (k)
        xmove(1, nblock - k, D->sb, (k + 1) & ~1);
    s = DosAllocSeg(0);
    if (FAPI_FAILED(s) || !s)
        return BZ_EMEM;
    for (k = 0; k < 256; k++)
        cnt[k] = 0;
    for (i = 0; i < nblock && !err; i++) {
        k = (unsigned)i & (SBUF - 1);
        if (!k)
            xmove(0, i, D->sb, SBUF);
        c = D->sb[k];
        n = cnt[c]++;
        q = MK_FP(s, c << 8);
        q[n] = (i << 8) | c;
        if (n == 63) {
            xmove(1, xtt + (D->cftab[c] << 2), q, 256);
            D->cftab[c] += 64;
            cnt[c] = 0;
        }
    }
    for (c = 0; c < 256 && !err; c++)
        if (cnt[c])
            xmove(1, xtt + (D->cftab[c] << 2), MK_FP(s, c << 8), (unsigned)cnt[c] << 2);
    DosFreeSeg(s);
    return err;
}

/* n Zeichen des Blocks in der richtigen Reihenfolge nach wb */
static void walk(unsigned n)
{
    bu8 *b = D->wb;
    static bu32 v;

    if (mode == M_FAST) {
#ifdef CPU386
        bz_walk32(D->tt, b, n, &tpos);
#else
        while (n--) {
            v = *bz_p32(D->tt, tpos);
            *b++ = (bu8)v;
            tpos = v >> 8;
        }
#endif
    } else if (mode == M_SMALL) {
        while (n--) {                   /* Zeichen = Fach in cftab      */
            unsigned lo = 0, hi = 256, m;
            do {
                m = (lo + hi) >> 1;
                if (tpos >= D->cftab[m])
                    lo = m;
                else
                    hi = m;
            } while (hi - lo != 1);
            *b++ = (bu8)lo;
            tpos = get_ll(tpos);
        }
    } else
        while (n--) {                   /* tt[p] = Nachfolger, Zeichen von p */
            if (xmove(0, xtt + (tpos << 2), &v, 4))
                return;
            *b++ = (bu8)v;
            tpos = v >> 8;
        }
}

/* Block ausgeben: vier gleiche Zeichen, dann ein Zaehler */
static void emit(void)
{
    bu32 left = nblock, c = 0xFFFFFFFFUL;
    unsigned n, i, run = 0, last = 0x100, ch, rep;
    bu8 *w = D->wb, *o = D->ob;

    while (left && !err) {
        n = left > WSZ ? WSZ : (unsigned)left;
        left -= n;
        walk(n);
        if (rnd)
            for (i = 0; i < n; i++) {
                if (!rtogo) {
                    rtogo = rnums[rpos];
                    rpos = (rpos + 1) & 511;
                }
                if (--rtogo == 1)
                    w[i] ^= 1;
            }
        for (i = 0; i < n; i++) {
            ch = w[i];
            if (run == 4) {             /* ch = Zaehler                 */
                run = 0;
                for (rep = ch, ch = last, last = 0x100; rep; rep--) {
                    if (op == OSZ)
                        oflush();
                    o[op++] = (bu8)ch;
                    c = (c << 8) ^ bz_crctab[(unsigned)(c >> 24) ^ ch];
                }
                continue;
            }
            if (ch == last)
                run++;
            else {
                last = ch;
                run = 1;
            }
            if (op == OSZ)
                oflush();
            o[op++] = (bu8)ch;
            c = (c << 8) ^ bz_crctab[(unsigned)(c >> 24) ^ ch];
        }
    }
    crc = ~c;
}

/* ---- ein Block ------------------------------------------------------------ */
/* Tabellen einer Gruppe aus D->len; Codelaengen 1 .. 20 */
static void mktable(unsigned t, unsigned alpha)
{
    static unsigned cnt[22];
    unsigned i, k, pp = 0, mn = 21, mx = 0;
    bu32 vec = 0;

    for (i = 0; i < 22; i++)
        cnt[i] = 0;
    for (i = 0; i < alpha; i++) {
        k = D->len[i];
        cnt[k]++;
        if (k < mn) mn = k;
        if (k > mx) mx = k;
    }
    for (k = mn; k <= mx; k++)
        for (i = 0; i < alpha; i++)
            if (D->len[i] == k)
                D->perm[t][pp++] = i;
    for (k = mn, pp = 0; k <= mx; k++) {
        D->base[t][k] = vec - pp;       /* Code - base = Stelle in perm  */
        vec += cnt[k];
        pp += cnt[k];
        D->lim[t][k] = (vec << (32 - k)) - 1;
        vec <<= 1;
    }
    D->lim[t][mx + 1] = 0xFFFFFFFFUL;   /* laenger gibt es nicht        */
    D->base[t][mx + 1] = 0x80000000UL;
    D->minl[t] = (bu8)mn;
}

static int block(bu32 nmax)
{
    static bu8 pos[BZ_GROUPS];
    unsigned i, j, k, t, m, ninuse, alpha, ngroups, nsel, eob, gno, gleft, c;
    int zn, curr;
    bu32 orig, run, step, z;
    bu32 *lim = 0, *base = 0;
    bu16 *perm = 0;
    bu8 *mtf = D->mtf, *seen = D->seen;

    rnd = bits(1);
    orig = (bu32)bits(8) << 16;
    orig |= bits(16);
    m = bits(16);
    for (i = 0, ninuse = 0; i < 16; i++)
        if (m & (0x8000U >> i)) {
            k = bits(16);
            for (j = 0; j < 16; j++)
                if (k & (0x8000U >> j))
                    seen[ninuse++] = (bu8)(i * 16 + j);
        }
    if (!ninuse)
        return BZ_EDATA;
    alpha = ninuse + 2;
    eob = ninuse + 1;
    ngroups = bits(3);
    nsel = bits(15);
    if (ngroups < 2 || ngroups > BZ_GROUPS || !nsel)
        return BZ_EDATA;
    for (i = 0; i < ngroups; i++)
        pos[i] = (bu8)i;
    for (i = 0; i < nsel; i++) {
        for (j = 0; bits(1); )
            if (++j >= ngroups)
                return BZ_EDATA;
        c = pos[j];
        for (; j; j--)
            pos[j] = pos[j - 1];
        pos[0] = (bu8)c;
        if (i < BZ_MAXSEL)
            sel[i] = (bu8)c;
    }
    if (nsel > BZ_MAXSEL)
        nsel = BZ_MAXSEL;
    for (t = 0; t < ngroups; t++) {
        curr = bits(5);
        for (i = 0; i < alpha; i++) {
            for (;;) {
                if (curr < 1 || curr > 20)
                    return BZ_EDATA;
                if (!bits(1))
                    break;
                curr += bits(1) ? -1 : 1;
            }
            D->len[i] = (bu8)curr;
        }
        mktable(t, alpha);
    }
    if (at_eof())
        return BZ_EEOF;

    for (i = 0; i < 256; i++)
        mtf[i] = i < ninuse ? seen[i] : 0;
    for (i = 0; i < 257; i++)
        D->cftab[i] = 0;
    nblock = 0;
    gno = gleft = 0;
    run = 0;
    step = 1;
    zn = 0;
    for (;;) {
        if (!gleft) {
            if (gno >= nsel)
                return BZ_EDATA;
            if (at_eof())
                return BZ_EEOF;
            t = sel[gno++];
            gleft = BZ_GSIZE;
            zn = D->minl[t];
            lim = D->lim[t];
            base = D->base[t];
            perm = D->perm[t];
        }
        gleft--;
        if (live < 20)
            refill();
        for (k = zn; bb > lim[k]; k++)
            ;
        z = bb >> 16;                   /* bb >> (32 - k), k <= 21       */
        if (k <= 16)
            z = (unsigned)z >> (16 - k);
        else
            z = (z << (k - 16)) | ((unsigned)bb >> (32 - k));
        z -= base[k];
        if (z >= BZ_ALPHA)
            return BZ_EDATA;
        bb <<= k;
        live -= k;
        k = perm[(unsigned)z];
        if (k < 2) {                    /* RUNA, RUNB                    */
            if (step >= 0x200000UL)
                return BZ_EDATA;
            run += k ? step << 1 : step;
            step <<= 1;
            continue;
        }
        if (run) {
            D->cftab[mtf[0] + 1] += run;
            if (put_run(mtf[0], run, nmax))
                return err;
            run = 0;
            step = 1;
        }
        if (k == eob)
            break;
        c = mtf[--k];
        do mtf[k] = mtf[k - 1]; while (--k);
        mtf[0] = (bu8)c;
        D->cftab[c + 1]++;
        if (mode == M_FAST && ((unsigned)nblock & 16383) && nblock < nmax)
            *bz_p32(D->tt, nblock++) = c;
        else if (put_run(c, 1, nmax))
            return err;
    }
    if (orig >= nblock)
        return BZ_EDATA;
    for (i = 1; i < 257; i++)
        D->cftab[i] += D->cftab[i - 1];

    if (mode == M_SMALL && (k = prepare_small(orig, nmax)) != 1) {
        if (k)
            return BZ_EMEM;
        tpos = orig;
    } else {
        if (mode == M_FAST)
            prepare_fast();
        else if (prepare_xms())
            return err ? err : BZ_EMEM;
        tpos = orig;
        if (mode == M_FAST)
            tpos = *bz_p32(D->tt, orig) >> 8;
    }
    rtogo = rpos = 0;
    emit();
    return err;
}

/* ---- Strom ---------------------------------------------------------------- */
static void shut(void)
{
    bz_drop(D->tt, ntt);
    bz_drop(D->ll4, 8);
    ntt = 0;
    if (selsel)
        DosFreeSeg(selsel);
    selsel = 0;
    xms_close();
}

static int stream(int small, int *rest)
{
    unsigned a, b, c, lev, first = 1;
    bu32 nmax, want, comb;
    int r;

    for (;; first = 0) {
        bb <<= live & 7;                /* Glied beginnt am Byte        */
        live &= ~7U;
        refill();
        if (live == pad)                /* Ende der Eingabe             */
            return first ? BZ_EEOF : BZ_OK;
        a = bits(16);
        b = bits(8);
        lev = bits(8) - '0';
        if (a != 0x425A || b != 'h' || lev < 1 || lev > 9) {
            if (first)
                return BZ_EMAGIC;
            *rest = 1;
            return BZ_OK;
        }
        if (at_eof())
            return BZ_EEOF;
        nmax = bz_100k(lev);
        if (xh && xtt < nmax)           /* groesseres Glied als bisher  */
            xms_close();
        if (mode == M_XMS && !xh)
            mode = M_SMALL;
        /* passt der groesste Block nicht frei in den Speicher, lieber
           gleich klein als staendig auslagern */
        if (mode == M_FAST && !under_dos() && (small || bz_freekb() < (nmax >> 8)))
            mode = M_SMALL;
        else if (mode == M_FAST && small)
            mode = M_SMALL;
        comb = 0;
        for (;;) {
            a = bits(16);
            b = bits(16);
            c = bits(16);
            want = bits32();
            if (at_eof())
                return BZ_EEOF;
            if (a == 0x1772 && b == 0x4538 && c == 0x5090)
                break;
            if (a != 0x3141 || b != 0x5926 || c != 0x5359)
                return BZ_EDATA;
            r = block(nmax);
            if (r)
                return r;
            if (crc != want)
                return BZ_EDATA;
            comb = ((comb << 1) | (comb >> 31)) ^ crc;
        }
        if (comb != want)
            return BZ_EDATA;
    }
}

int bz_unpack(int small, int *rest)
{
    unsigned i;
    int r;

    for (i = 0; i < BZ_SEGS; i++)
        D->tt[i] = 0;
    for (i = 0; i < 8; i++)
        D->ll4[i] = 0;
    bz_crcinit();
    ip = in = op = 0;
    bb = 0;
    live = pad = 0;
    mode = M_FAST;
    err = 0;
    ntt = 0;
    *rest = 0;
    bz_nin = bz_nout = 0;
    selsel = DosAllocSeg(BZ_MAXSEL);
    if (FAPI_FAILED(selsel) || !selsel) {
        selsel = 0;
        return BZ_EMEM;
    }
    sel = MK_FP(selsel, 0);
    r = stream(small, rest);
    oflush();
    if (!r || err == BZ_EWRITE)
        r = err;
    shut();
    return r;
}
