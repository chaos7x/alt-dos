/* SPDX-License-Identifier: GPL-2.0-or-later AND bzip2-1.0.6 */
/*
 * bzip2 packen (siehe bz2.h: GEAENDERTE FASSUNG von libbzip2 1.0.8,
 * Copyright (C) 1996-2019 Julian Seward, LICENSES/bzip2-1.0.6.txt).
 *
 * Sortieren (blocksort.c), MTF und Huffman (compress.c, huffman.c) wie im
 * Original, das Ergebnis ist bei gleicher Blockgroesse bitgleich. Felder
 * liegen in Segmenten: PT = ptr/fmap/mtfv (4 Byte je Zeichen), BL = block,
 * dahinter quadrant, bzw. eclass (4 Byte), FT = ftab/bhtab (65.537 x 4).
 * Reicht der Speicher nicht einmal fuer 100.000 Zeichen (DOS, 640 KB),
 * werden die Bloecke kleiner; dann ohne FT und nur mit dem sparsamen
 * Sortierer (fallbackSort) - das Format erlaubt das jedem Entpacker.
 */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "bz2.h"
#include "arcutil.h"

#define OVER 34                         /* BZ_N_OVERSHOOT               */
#define OSZ  2048
#define RUNA 0
#define RUNB 1

struct ework {
    bu32 crctab[256];                   /* vorn, wie in bz2.c            */
    bu8  ob[OSZ];
    unsigned pt[BZ_SEGS], bl[BZ_SEGS], ft[6];
    bu8  inuse[256], seq[256];
    bu32 freq[BZ_ALPHA];                /* mtfFreq                       */
    bu8  len[BZ_GROUPS][BZ_ALPHA];
    union {
        struct {                        /* Huffman                       */
            bu32 code[BZ_GROUPS][BZ_ALPHA];
            bu32 rfreq[BZ_GROUPS][BZ_ALPHA];
            bu32 pack[3][BZ_ALPHA];     /* je zwei Laengen, 16 + 16 Bit  */
            bu32 weight[BZ_ALPHA * 2];
            short parent[BZ_ALPHA * 2];
            bu16 heap[BZ_ALPHA + 2];
        } h;
        struct {                        /* Sortieren                     */
            bu32 cstart[256], cend[256];
            bu16 order[256];
            bu8  done[256];
            bi32 slo[100], shi[100];
            unsigned sd[100];
            bu32 cnt[257], cnt2[256];
        } s;
        bu8  yy[256];
    } u;
};
#define E  ((struct ework *)bz_work)
typedef char ework_ok[sizeof(struct ework) <= BZ_WORK ? 1 : -1];
#define PT E->pt
#define BL E->bl
#define FT E->ft
#define H  E->u.h
#define S  E->u.s

bu32 bz_blk;
static unsigned npt, nbl, nft, xsel;
static bu8 __far *sel;
static bu32 nblock, nmtf, bcrc, ccrc, origp, qbase;
static bi32 budget;
static unsigned op, inch, inlen;
static bu32 bsb;                        /* Bits, linksbuendig           */
static unsigned bsn;
static int err, started, big;
static char lev;

/* ---- Bits schreiben -------------------------------------------------------- */
static void obyte(unsigned c)
{
    E->ob[op++] = (bu8)c;
    if (op == OSZ) {
        if (!err && bz_write(E->ob, op))
            err = BZ_EWRITE;
        bz_nout += op;
        op = 0;
    }
}

static void bsw(unsigned n, unsigned v)         /* n = 1 .. 16           */
{
    bsb |= (bu32)(v << (16 - n)) << 8 << (8 - bsn);
    bsn += n;
    while (bsn >= 8) {
        obyte((unsigned)(bsb >> 24));
        bsb <<= 8;
        bsn -= 8;
    }
}

static void bsw32(bu32 v)
{
    bsw(16, (unsigned)(v >> 16));
    bsw(16, (unsigned)v);
}

/* ---- Speicher --------------------------------------------------------------- */
static void drop_all(void)
{
    bz_drop(PT, npt);
    bz_drop(BL, nbl);
    bz_drop(FT, nft);
    npt = nbl = nft = 0;
}

/* Segmente fuer n Elemente zu 4 Byte, das letzte nur so gross wie noetig */
static int get_tab(unsigned *tab, unsigned *cnt, bu32 n)
{
    unsigned k = (unsigned)(n >> 14), r = (unsigned)n & 16383, s;

    while (*cnt < k) {
        if (bz_grow(tab, *cnt))
            return 1;
        ++*cnt;
    }
    if (r) {
        s = DosAllocSeg(r << 2);
        if (FAPI_FAILED(s) || !s)
            return 1;
        tab[(*cnt)++] = s;
    }
    return 0;
}

static int get_all(bu32 n, int withft)
{
    unsigned s;

    big = withft;
    if (withft) {
        while (nft < 4 && !bz_grow(FT, nft))
            nft++;
        s = nft == 4 ? DosAllocSeg(256) : 0;    /* ftab[65536], bhtab-Rand */
    } else
        s = DosAllocSeg((unsigned)(n >> 3) + 32);       /* nur bhtab      */
    if (FAPI_FAILED(s) || !s) {
        drop_all();
        return 1;
    }
    FT[nft++] = s;
    if (!get_tab(PT, &npt, n + 2) && !get_tab(BL, &nbl, n + OVER))
        return 0;
    drop_all();
    return 1;
}

int bz_open(int level)
{
    unsigned i, k = level ? level : 9;
    bu32 kb;

    for (i = 0; i < BZ_SEGS; i++)
        PT[i] = BL[i] = 0;
    for (i = 0; i < 6; i++)
        FT[i] = 0;
    npt = nbl = nft = 0;
    xsel = DosAllocSeg(BZ_MAXSEL);
    if (FAPI_FAILED(xsel) || !xsel) {
        xsel = 0;
        return BZ_EMEM;
    }
    sel = MK_FP(xsel, 0);
    if (!level) {                       /* 8 Byte je Zeichen + FT        */
        kb = bz_freekb();
        while (k > 1 && (bz_100k(k) >> 7) + 512 > kb)
            k--;
    }
    for (; k; k--)
        if (!get_all(bz_100k(k), 1))
            break;
    bz_blk = bz_100k(k);
    if (!k)
        for (bz_blk = 98304UL, k = 1; ; bz_blk -= 4096) {
            if (bz_blk < 8192) {
                bz_close();
                return BZ_EMEM;
            }
            if (!get_all(bz_blk, 0))
                break;
        }
    lev = (char)('0' + k);
    bz_crcinit();
    bz_nin = bz_nout = 0;
    op = 0;
    bsb = 0;
    bsn = 0;
    err = 0;
    started = 0;
    ccrc = 0;
    nblock = 0;
    bcrc = 0xFFFFFFFFUL;
    inch = 256;
    inlen = 0;
    for (i = 0; i < 256; i++)
        E->inuse[i] = 0;
    return BZ_OK;
}

void bz_close(void)
{
    drop_all();
    if (xsel)
        DosFreeSeg(xsel);
    xsel = 0;
}

/* ======================================================================== */
/* Sortieren (blocksort.c)                                                  */
/* ======================================================================== */
static void swap32(bu32 a, bu32 b)
{
    bu32 __far *p = bz_p32(PT, a);
    bu32 __far *q = bz_p32(PT, b);
    bu32 t = *p;
    *p = *q;
    *q = t;
}

static void vswap(bu32 a, bu32 b, bu32 n)
{
    while (n--)
        swap32(a++, b++);
}

#ifdef CPU386                           /* bzenc386.asm                   */
/* Aufteilen beim Schnellsortieren: Aufbau fest, siehe dort */
struct part {
    unsigned pt, bl;
    bu32 med;
    bi32 unlo, unhi, ltlo, gthi;
    bu32 d;
};
void bz_part32(struct part *p);         /* nach eclass                    */
void bz_partb32(struct part *p);        /* nach dem Zeichen an Stelle + d */
struct ecl {
    unsigned pt, bl, ft;
    bu32 n, h;
};
void bz_ecl32(struct ecl *e);
static struct part pq;
#endif

/* ---- fallbackSort: O(N log(N)^2), fuer Wiederholungen und kleine Bloecke -- */
#define ECL(i)  (*bz_p32(BL, *bz_p32(PT, i)))

static void fsimple(bi32 lo, bi32 hi)
{
    bi32 i, j;
    bu32 tmp, ec, v;
    unsigned step;

    for (step = hi - lo > 3 ? 4 : 1; step; step = step == 4 ? 1 : 0)
        for (i = hi - step; i >= lo; i--) {
            tmp = *bz_p32(PT, i);
            ec = *bz_p32(BL, tmp);
            for (j = i + step; j <= hi; j += step) {
                v = *bz_p32(PT, j);
                if (ec <= *bz_p32(BL, v))
                    break;
                *bz_p32(PT, j - step) = v;
            }
            *bz_p32(PT, j - step) = tmp;
        }
}

#define smin(a, b) ((a) < (b) ? (a) : (b))

static void fqsort(bi32 lost, bi32 hist)
{
    bi32 unlo, unhi, ltlo, gthi, n, m, lo, hi;
    bu32 med;
#ifndef CPU386
    bu32 v;
#endif
    unsigned sp = 0, r = 0;

    S.slo[sp] = lost;
    S.shi[sp++] = hist;
    while (sp) {
        lo = S.slo[--sp];
        hi = S.shi[sp];
        if (hi - lo < 10) {
            if (hi > lo)
                fsimple(lo, hi);
            continue;
        }
        r = (r * 7621 + 1) & 32767;
        n = r % 3;
        med = ECL(n == 0 ? lo : n == 1 ? (lo + hi) >> 1 : hi);
#ifdef CPU386
        pq.pt = (unsigned)PT;
        pq.bl = (unsigned)BL;
        pq.med = med;
        pq.unlo = pq.ltlo = lo;
        pq.unhi = pq.gthi = hi;
        bz_part32(&pq);
        unlo = pq.unlo;
        unhi = pq.unhi;
        ltlo = pq.ltlo;
        gthi = pq.gthi;
#else
        unlo = ltlo = lo;
        unhi = gthi = hi;
        for (;;) {
            for (; unlo <= unhi; unlo++) {
                v = ECL(unlo);
                if (v == med)
                    swap32(unlo, ltlo++);
                else if (v > med)
                    break;
            }
            for (; unlo <= unhi; unhi--) {
                v = ECL(unhi);
                if (v == med)
                    swap32(unhi, gthi--);
                else if (v < med)
                    break;
            }
            if (unlo > unhi)
                break;
            swap32(unlo++, unhi--);
        }
#endif
        if (gthi < ltlo)
            continue;
        n = smin(ltlo - lo, unlo - ltlo);
        vswap(lo, unlo - n, n);
        m = smin(hi - gthi, gthi - unhi);
        vswap(unlo, hi - m + 1, m);
        n = lo + unlo - ltlo - 1;
        m = hi - (gthi - unhi) + 1;
        if (n - lo > hi - m) {          /* das Groessere zuunterst      */
            S.slo[sp] = lo; S.shi[sp++] = n;
            S.slo[sp] = m;  S.shi[sp++] = hi;
        } else {
            S.slo[sp] = m;  S.shi[sp++] = hi;
            S.slo[sp] = lo; S.shi[sp++] = n;
        }
    }
}

/* Kopfbits: ein Bit je Zeichen, hier in 16-Bit-Worten */
static const bu16 bit1[16] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024,
                               2048, 4096, 8192, 16384, 32768U };
#define BH(i)      (*bz_p16(FT, (i) >> 4))
#define BIT(i)     bit1[(unsigned)(i) & 15]
#define SET_BH(i)  BH(i) |= BIT(i)
#define CLR_BH(i)  BH(i) &= ~BIT(i)

/* naechste Stelle ab k, an der das Kopfbit nicht (inv = 0) bzw. doch
   (inv = FFFFh) gesetzt ist; die Marken hinter dem Block halten sie auf */
static bu32 bh_scan(bu32 k, unsigned inv)
{
    unsigned w = (BH(k) ^ inv) | (BIT(k) - 1);
    while (w == 0xFFFF) {
        k = (k | 15) + 1;
        w = BH(k) ^ inv;
    }
    k &= ~15UL;
    while (w & 1) {
        w >>= 1;
        k++;
    }
    return k;
}

static void fallback(void)
{
    bu32 i, k, h, l, r, c, c1, notdone;
#ifndef CPU386
    bu32 j;
#endif
    unsigned n;

    for (n = 0; n < 257; n++)
        S.cnt[n] = 0;
    for (i = 0; i < nblock; i++)
        S.cnt[*bz_p8(BL, i)]++;
    for (n = 0; n < 256; n++)
        S.cnt2[n] = S.cnt[n];
    for (n = 1; n < 257; n++)
        S.cnt[n] += S.cnt[n - 1];
    for (i = 0; i < nblock; i++)
        *bz_p32(PT, --S.cnt[*bz_p8(BL, i)]) = i;
    for (i = 0; i <= nblock + 64; i += 16)
        BH(i) = 0;
    for (n = 0; n < 256; n++)
        SET_BH(S.cnt[n]);
    for (i = nblock; i < nblock + 64; i += 2) {
        SET_BH(i);
        CLR_BH(i + 1);
    }
    for (h = 1; ; ) {
#ifdef CPU386
        static struct ecl ec;
        ec.pt = (unsigned)PT;
        ec.bl = (unsigned)BL;
        ec.ft = (unsigned)FT;
        ec.n = nblock;
        ec.h = h;
        bz_ecl32(&ec);
#else
        for (i = j = 0; i < nblock; i++) {
            if (BH(i) & BIT(i))
                j = i;
            k = *bz_p32(PT, i);
            k = k >= h ? k - h : k + nblock - h;
            *bz_p32(BL, k) = j;
        }
#endif
        notdone = 0;
        for (r = 0; ; r++) {            /* r = hinter dem letzten Fach   */
            k = bh_scan(r, 0);          /* erstes Fach mit mehr als einem */
            l = k - 1;
            if (k > nblock)
                break;
            r = bh_scan(k, 0xFFFF) - 1;
            if (r >= nblock)
                break;
            notdone += r - l + 1;
            fqsort(l, r);
            c = 0xFFFFFFFFUL;
            for (i = l; i <= r; i++) {
                c1 = ECL(i);
                if (c != c1) {
                    SET_BH(i);
                    c = c1;
                }
            }
        }
        h <<= 1;
        if (h > nblock || !notdone)
            break;
    }
    for (i = 0, n = 0; i < nblock; i++) {       /* Block wiederherstellen */
        while (!S.cnt2[n])
            n++;
        S.cnt2[n]--;
        *bz_p8(BL, *bz_p32(PT, i)) = (bu8)n;
    }
}

/* ---- mainSort: schnell bei gewoehnlichen Daten ---------------------------- */
#define QUAD(i) (*bz_p16(BL, qbase + (i)))
#define BLK(i)  (*bz_p8(BL, i))

#ifdef CPU386
int bz_gt32(const unsigned *bl, const bu32 *i, const bu32 *j);  /* bzenc386.asm */
/* Runden zu 8 Zeichen samt quadrant: 0/1 = entschieden, 2 = diese Runde
   in C (Segmentgrenze), 3 = ganz herum gleich. Aufbau fest */
struct gtq { bu32 i, j, n, q; bi32 k, budget; unsigned bl; };
int bz_gtq32(const unsigned *bl, struct gtq *g);
#endif

#ifdef CPU386                           /* Einfuegen, Aufbau fest        */
struct ins {
    unsigned pt, bl;
    bu32 v, d, h, lo, j, w;
};
void bz_ins32(struct ins *p);
#endif
int bz_gt(bu32 i, bu32 j);

int bz_gt(bu32 i, bu32 j)               /* mainGtU: Folge i > Folge j?  */
{
    unsigned n, a, b;
    bi32 k;

#ifdef CPU386
    n = bz_gt32(BL, &i, &j);
    if (n != 2)
        return n;
#endif
    for (n = 12; n; n--, i++, j++) {
        a = BLK(i);
        b = BLK(j);
        if (a != b)
            return a > b;
    }
    k = nblock + 8;
#ifdef CPU386
    for (;;) {
        static struct gtq g;
        g.i = i;
        g.j = j;
        g.n = nblock;
        g.q = qbase;
        g.k = k;
        g.budget = budget;
        n = bz_gtq32(BL, &g);
        budget = g.budget;
        if (n == 3)
            return 0;
        if (n != 2)
            return n;
        i = g.i;
        j = g.j;
        k = g.k;
#else
    do {
#endif
        for (n = 8; n; n--, i++, j++) {
            a = BLK(i);
            b = BLK(j);
            if (a != b)
                return a > b;
            a = QUAD(i);
            b = QUAD(j);
            if (a != b)
                return a > b;
        }
        if (i >= nblock)
            i -= nblock;
        if (j >= nblock)
            j -= nblock;
        k -= 8;
        budget--;
#ifdef CPU386
        if (k < 0)
            return 0;
    }
#else
    } while (k >= 0);
    return 0;
#endif
}

static const bu32 incs[14] = { 1, 4, 13, 40, 121, 364, 1093, 3280, 9841,
                               29524UL, 88573UL, 265720UL, 797161UL, 2391484UL };

static void msimple(bi32 lo, bi32 hi, unsigned d)
{
    bi32 i, j, h, n = hi - lo + 1;
#ifdef CPU386
    static struct ins p;
    bu32 v;
#else
    bu32 v, w;
#endif
    unsigned hp = 0, m;

    if (n < 2)
        return;
#ifdef CPU386
    p.pt = (unsigned)PT;
    p.bl = (unsigned)BL;
    p.d = d;
#endif
    while (incs[hp] < n)
        hp++;
    while (hp--) {
        h = incs[hp];
        for (i = lo + h, m = 0; i <= hi; i++) {
            v = *bz_p32(PT, i);
#ifdef CPU386
            p.v = v + d;
            p.h = h;
            p.lo = lo + h;
            p.j = i;
            bz_ins32(&p);
            j = p.j;
#else
            j = i;
            while (bz_gt((w = *bz_p32(PT, j - h)) + d, v + d)) {
                *bz_p32(PT, j) = w;
                j -= h;
                if (j <= lo + h - 1)
                    break;
            }
#endif
            *bz_p32(PT, j) = v;
            if (++m == 3) {
                m = 0;
                if (budget < 0)
                    return;
            }
        }
    }
}

static unsigned blkat(bu32 i, unsigned d)
{
    return BLK(*bz_p32(PT, i) + d);
}

static unsigned med3(unsigned a, unsigned b, unsigned c)
{
    unsigned t;
    if (a > b) { t = a; a = b; b = t; }
    if (b > c) {
        b = c;
        if (a > b) b = a;
    }
    return b;
}

static void mqsort(bi32 lost, bi32 hist)
{
    static bi32 nlo[3], nhi[3];
    static unsigned nd[3];
    bi32 unlo, unhi, ltlo, gthi, n, m, lo, hi;
    unsigned sp = 0, d, med, v, i;

    S.slo[0] = lost;
    S.shi[0] = hist;
    S.sd[sp++] = 2;
    while (sp) {
        lo = S.slo[--sp];
        hi = S.shi[sp];
        d = S.sd[sp];
        if (hi - lo < 20 || d > 14) {
            msimple(lo, hi, d);
            if (budget < 0)
                return;
            continue;
        }
        med = med3(blkat(lo, d), blkat(hi, d), blkat((lo + hi) >> 1, d));
#ifdef CPU386
        pq.pt = (unsigned)PT;
        pq.bl = (unsigned)BL;
        pq.med = med;
        pq.d = d;
        pq.unlo = pq.ltlo = lo;
        pq.unhi = pq.gthi = hi;
        bz_partb32(&pq);
        unlo = pq.unlo;
        unhi = pq.unhi;
        ltlo = pq.ltlo;
        gthi = pq.gthi;
#else
        unlo = ltlo = lo;
        unhi = gthi = hi;
        for (;;) {
            for (; unlo <= unhi; unlo++) {
                v = blkat(unlo, d);
                if (v == med)
                    swap32(unlo, ltlo++);
                else if (v > med)
                    break;
            }
            for (; unlo <= unhi; unhi--) {
                v = blkat(unhi, d);
                if (v == med)
                    swap32(unhi, gthi--);
                else if (v < med)
                    break;
            }
            if (unlo > unhi)
                break;
            swap32(unlo++, unhi--);
        }
#endif
        if (gthi < ltlo) {
            S.slo[sp] = lo;
            S.shi[sp] = hi;
            S.sd[sp++] = d + 1;
            continue;
        }
        n = smin(ltlo - lo, unlo - ltlo);
        vswap(lo, unlo - n, n);
        m = smin(hi - gthi, gthi - unhi);
        vswap(unlo, hi - m + 1, m);
        n = lo + unlo - ltlo - 1;
        m = hi - (gthi - unhi) + 1;
        nlo[0] = lo;    nhi[0] = n;     nd[0] = d;
        nlo[1] = m;     nhi[1] = hi;    nd[1] = d;
        nlo[2] = n + 1; nhi[2] = m - 1; nd[2] = d + 1;
        for (v = 0; v < 3; v++) {       /* 0-1, 1-2, 0-1: groesstes zuerst */
            i = v == 1;
            if (nhi[i] - nlo[i] < nhi[i + 1] - nlo[i + 1]) {
                n = nlo[i]; nlo[i] = nlo[i + 1]; nlo[i + 1] = n;
                n = nhi[i]; nhi[i] = nhi[i + 1]; nhi[i + 1] = n;
                m = nd[i]; nd[i] = nd[i + 1]; nd[i + 1] = (unsigned)m;
            }
        }
        for (v = 0; v < 3; v++) {
            S.slo[sp] = nlo[v];
            S.shi[sp] = nhi[v];
            S.sd[sp++] = nd[v];
        }
    }
}

#define SETMASK 0x200000UL
#define FTAB(i) (*bz_p32(FT, i))
#define FT2(a, b) (*(bu32 __far *)MK_FP(FT[(a) >> 6], ((a) << 10) + ((b) << 2)))

static bu32 bigfreq(unsigned b)
{
    return FTAB((bu32)(b + 1) << 8) - FT2(b, 0);
}

static void mainsort(void)
{
    bu32 i, j, k, lo, hi;
    unsigned n, ss, s, h, v, m;
    bu32 __far *q;

    for (i = 0; i <= 65536UL; i++)
        FTAB(i) = 0;
    s = BLK(0) << 8;
    for (i = nblock; i--; ) {
        QUAD(i) = 0;
        s = (s >> 8) | (BLK(i) << 8);
        FTAB(s)++;
    }
    for (n = 0; n < OVER; n++) {
        BLK(nblock + n) = BLK(n);
        QUAD(nblock + n) = 0;
    }
    for (i = 0, k = 0; i <= 65536UL; i++) {
        q = bz_p32(FT, i);
        k += *q;
        *q = k;
    }
    s = BLK(0) << 8;
    for (i = nblock; i--; ) {
        s = (s >> 8) | (BLK(i) << 8);
        q = bz_p32(FT, s);
        j = --*q;
        *bz_p32(PT, j) = i;
    }
    for (n = 0; n < 256; n++) {         /* kleinstes grosses Fach zuerst */
        S.done[n] = 0;
        S.order[n] = n;
    }
    h = 364;
    do {
        h = (h - 1) / 3;
        for (n = h; n < 256; n++) {
            v = S.order[n];
            lo = bigfreq(v);
            for (m = n; m >= h && bigfreq(S.order[m - h]) > lo; m -= h)
                S.order[m] = S.order[m - h];
            S.order[m] = v;
        }
    } while (h != 1);

    for (n = 0; n < 256; n++) {
        ss = S.order[n];
        for (v = 0; v < 256; v++)       /* Schritt 1                     */
            if (v != ss) {
                lo = FT2(ss, v);
                if (!(lo & SETMASK)) {
                    hi = FTAB(((bu32)ss << 8) + v + 1) & ~SETMASK;
                    if (hi > lo + 1) {
                        mqsort(lo, hi - 1);
                        if (budget < 0)
                            return;
                    }
                    FT2(ss, v) = lo | SETMASK;
                }
            }
        for (v = 0; v < 256; v++) {     /* Schritt 2                     */
            S.cstart[v] = FT2(v, ss) & ~SETMASK;
            S.cend[v] = FTAB(((bu32)v << 8) + ss + 1) & ~SETMASK;       /* + 1 */
        }
        for (i = FT2(ss, 0) & ~SETMASK; i < S.cstart[ss]; i++) {
            k = *bz_p32(PT, i);
            k = k ? k - 1 : nblock - 1;
            v = BLK(k);
            if (!S.done[v])
                *bz_p32(PT, S.cstart[v]++) = k;
        }
        hi = FTAB((bu32)(ss + 1) << 8) & ~SETMASK;
        for (i = hi; i > S.cend[ss]; ) {
            k = *bz_p32(PT, --i);
            k = k ? k - 1 : nblock - 1;
            v = BLK(k);
            if (!S.done[v])
                *bz_p32(PT, --S.cend[v]) = k;
        }
        for (v = 0; v < 256; v++)
            FT2(v, ss) |= SETMASK;
        S.done[ss] = 1;
        if (n < 255) {                  /* Schritt 3: quadrant           */
            lo = FT2(ss, 0) & ~SETMASK;
            hi -= lo;
            for (h = 0; (hi >> h) > 65534UL; h++)
                ;
            for (j = hi; j--; ) {
                k = *bz_p32(PT, lo + j);
                v = (unsigned)(j >> h);
                QUAD(k) = v;
                if (k < OVER)
                    QUAD(k + nblock) = v;
            }
        }
    }
}

static void blocksort(void)
{
    bu32 i;

    if (nblock < 10000 || !big)
        fallback();
    else {
        qbase = (nblock + OVER + 1) >> 1;
        budget = (nblock << 3) + nblock;        /* workFactor 30        */
        mainsort();
        if (budget < 0)
            fallback();
    }
    for (i = 0; *bz_p32(PT, i); i++)
        ;
    origp = i;
}

/* ======================================================================== */
/* MTF und Huffman (compress.c, huffman.c)                                  */
/* ======================================================================== */
static void put_mtf(unsigned v)
{
    *bz_p16(PT, nmtf) = v;
    nmtf++;
    E->freq[v]++;
}

static void put_run(bu32 n)
{
    if (n)
        for (n--; ; n = (n - 2) >> 1) {
            put_mtf((unsigned)n & 1 ? RUNB : RUNA);
            if (n < 2)
                break;
        }
}

static unsigned genmtf(void)            /* -> Zahl der Zeichen + 2      */
{
    bu8 *yy = E->u.yy;
    unsigned n, k, c, a, b;
    bu32 i, j, run = 0;

    for (n = 0, k = 0; n < 256; n++)
        if (E->inuse[n])
            E->seq[n] = (bu8)k++;
    for (n = 0; n <= k + 1; n++)
        E->freq[n] = 0;
    for (n = 0; n < k; n++)
        yy[n] = (bu8)n;
    nmtf = 0;
    for (i = 0; i < nblock; i++) {
        j = *bz_p32(PT, i);
        j = j ? j - 1 : nblock - 1;
        c = E->seq[BLK(j)];
        if (yy[0] == c) {
            run++;
            continue;
        }
        put_run(run);
        run = 0;
        a = yy[0];
        for (n = 1; (b = yy[n]) != c; n++) {
            yy[n] = (bu8)a;
            a = b;
        }
        yy[n] = (bu8)a;
        yy[0] = (bu8)c;
        put_mtf(n + 1);
    }
    put_run(run);
    put_mtf(k + 1);
    return k + 2;
}

static void upheap(unsigned z)
{
    bu16 *hp = H.heap;
    unsigned t = hp[z];
    bu32 w = H.weight[t];
    while (w < H.weight[hp[z >> 1]]) {
        hp[z] = hp[z >> 1];
        z >>= 1;
    }
    hp[z] = t;
}

static void downheap(unsigned nheap)
{
    bu16 *hp = H.heap;
    unsigned z = 1, y, t = hp[1];
    bu32 w = H.weight[t];
    for (;;) {
        y = z << 1;
        if (y > nheap)
            break;
        if (y < nheap && H.weight[hp[y + 1]] < H.weight[hp[y]])
            y++;
        if (w < H.weight[hp[y]])
            break;
        hp[z] = hp[y];
        z = y;
    }
    hp[z] = t;
}

static void codelens(bu8 *len, const bu32 *freq, unsigned alpha, unsigned maxlen)
{
    unsigned nodes, nheap, a, b, i, j, n1, n2, toolong;
    int k;

    for (i = 0; i < alpha; i++)
        H.weight[i + 1] = (freq[i] ? freq[i] : 1) << 8;
    for (;;) {
        nodes = alpha;
        nheap = 0;
        H.heap[0] = 0;
        H.weight[0] = 0;
        H.parent[0] = -2;
        for (i = 1; i <= alpha; i++) {
            H.parent[i] = -1;
            H.heap[++nheap] = i;
            upheap(nheap);
        }
        while (nheap > 1) {
            n1 = H.heap[1];
            H.heap[1] = H.heap[nheap--];
            downheap(nheap);
            n2 = H.heap[1];
            H.heap[1] = H.heap[nheap--];
            downheap(nheap);
            nodes++;
            H.parent[n1] = H.parent[n2] = (short)nodes;
            a = (unsigned)H.weight[n1] & 0xFF;
            b = (unsigned)H.weight[n2] & 0xFF;
            H.weight[nodes] = ((H.weight[n1] & ~0xFFUL) + (H.weight[n2] & ~0xFFUL)) |
                              (1 + (a > b ? a : b));
            H.parent[nodes] = -1;
            H.heap[++nheap] = nodes;
            upheap(nheap);
        }
        toolong = 0;
        for (i = 1; i <= alpha; i++) {
            for (j = 0, k = i; (k = H.parent[k]) >= 0; j++)
                ;
            len[i - 1] = (bu8)j;
            if (j > maxlen)
                toolong = 1;
        }
        if (!toolong)
            return;
        for (i = 1; i <= alpha; i++)
            H.weight[i] = (1 + (H.weight[i] >> 9)) << 8;
    }
}

static void sendmtf(unsigned alpha)
{
    static unsigned cost[6];
    static bu8 pos[6];
    unsigned t, v, i, j, n, ngroups, nsel, iter, npart, bt, bc, k;
    int gs, ge;
    bu32 left, rem, tf, af, vec, g;
    bu8 *len;
    bu16 __far *q;

    for (t = 0; t < BZ_GROUPS; t++)
        for (v = 0; v < alpha; v++)
            E->len[t][v] = 15;
    ngroups = nmtf < 200 ? 2 : nmtf < 600 ? 3 : nmtf < 1200 ? 4 : nmtf < 2400 ? 5 : 6;

    rem = nmtf;                         /* erste Tabellen               */
    gs = 0;
    for (npart = ngroups; npart; npart--) {
        tf = au_div(rem, npart, 0);
        ge = gs - 1;
        af = 0;
        while (af < tf && ge < (int)alpha - 1)
            af += E->freq[++ge];
        if (ge > gs && npart != ngroups && npart != 1 && ((ngroups - npart) & 1))
            af -= E->freq[ge--];
        for (v = 0; v < alpha; v++)
            E->len[npart - 1][v] = (bu8)((int)v >= gs && (int)v <= ge ? 0 : 15);
        gs = ge + 1;
        rem -= af;
    }

    nsel = 0;
    for (iter = 0; iter < 4; iter++) {
        for (t = 0; t < ngroups; t++)
            for (v = 0; v < alpha; v++)
                H.rfreq[t][v] = 0;
        for (t = 0; t < 3; t++)
            for (v = 0; v < alpha; v++)
                H.pack[t][v] = ((bu32)E->len[2 * t + 1][v] << 16) | E->len[2 * t][v];
        nsel = 0;
        for (g = 0, left = nmtf; left; g += n, left -= n) {
            static bu16 grp[BZ_GSIZE];
            static bu32 c01, c23, c45;
            n = left > BZ_GSIZE ? BZ_GSIZE : (unsigned)left;
            c01 = c23 = c45 = 0;
            for (i = 0; i < n; i++) {
                v = grp[i] = *bz_p16(PT, g + i);
                c01 += H.pack[0][v];
                c23 += H.pack[1][v];
                c45 += H.pack[2][v];
            }
            cost[0] = (unsigned)c01; cost[1] = (unsigned)(c01 >> 16);
            cost[2] = (unsigned)c23; cost[3] = (unsigned)(c23 >> 16);
            cost[4] = (unsigned)c45; cost[5] = (unsigned)(c45 >> 16);
            bc = cost[0];
            bt = 0;
            for (t = 1; t < ngroups; t++)
                if (cost[t] < bc) {
                    bc = cost[t];
                    bt = t;
                }
            sel[nsel++] = (bu8)bt;
            for (i = 0; i < n; i++)
                H.rfreq[bt][grp[i]]++;
        }
        for (t = 0; t < ngroups; t++)
            codelens(E->len[t], H.rfreq[t], alpha, 17);
    }

    for (t = 0; t < ngroups; t++)       /* Codes                         */
        for (vec = 0, k = 1; k <= 17; k++, vec <<= 1)
            for (i = 0; i < alpha; i++)
                if (E->len[t][i] == k)
                    H.code[t][i] = vec++;

    for (i = 0, v = 0; i < 16; i++)     /* benutzte Zeichen             */
        for (j = 0; j < 16; j++)
            if (E->inuse[i * 16 + j])
                v |= 0x8000U >> i;
    bsw(16, v);
    for (i = 0; i < 16; i++)
        if (v & (0x8000U >> i)) {
            for (j = 0, k = 0; j < 16; j++)
                if (E->inuse[i * 16 + j])
                    k |= 0x8000U >> j;
            bsw(16, k);
        }

    bsw(3, ngroups);
    bsw(15, nsel);
    for (i = 0; i < ngroups; i++)
        pos[i] = (bu8)i;
    for (i = 0; i < nsel; i++) {
        v = sel[i];
        for (j = 0; pos[j] != v; j++)
            bsw(1, 1);
        bsw(1, 0);
        for (; j; j--)
            pos[j] = pos[j - 1];
        pos[0] = (bu8)v;
    }

    for (t = 0; t < ngroups; t++) {     /* Codelaengen                   */
        len = E->len[t];
        k = len[0];
        bsw(5, k);
        for (i = 0; i < alpha; i++) {
            for (; k < len[i]; k++)
                bsw(2, 2);
            for (; k > len[i]; k--)
                bsw(2, 3);
            bsw(1, 0);
        }
    }

    for (g = 0, left = nmtf, j = 0; left; j++) {        /* Daten         */
        t = sel[j];
        len = E->len[t];
        n = left > BZ_GSIZE ? BZ_GSIZE : (unsigned)left;
        left -= n;
        for (; n; n--, g++) {
            q = bz_p16(PT, g);
            v = *q;
            k = len[v];
            vec = H.code[t][v];
            if (k > 16)
                bsw(k - 16, (unsigned)(vec >> 16));
            bsw(k > 16 ? 16 : k, (unsigned)vec);
        }
    }
}

/* ---- Bloecke ---------------------------------------------------------------- */
static void head(void)
{
    if (!started) {
        started = 1;
        bsw(16, 0x425A);
        bsw(8, 'h');
        bsw(8, lev);
    }
}

static void doblock(void)
{
    unsigned i;

    head();
    if (!nblock)
        return;
    bcrc = ~bcrc;
    ccrc = ((ccrc << 1) | (ccrc >> 31)) ^ bcrc;
    blocksort();
    bsw(16, 0x3141);
    bsw(16, 0x5926);
    bsw(16, 0x5359);
    bsw32(bcrc);
    bsw(1, 0);
    bsw(8, (unsigned)(origp >> 16));
    bsw(16, (unsigned)origp);
    sendmtf(genmtf());
    nblock = 0;
    bcrc = 0xFFFFFFFFUL;
    for (i = 0; i < 256; i++)
        E->inuse[i] = 0;
}

static void addrun(void)                /* Lauf inch x inlen in den Block */
{
    unsigned i, c = inch;
    bu32 r = bcrc;

    for (i = inlen; i; i--)
        r = (r << 8) ^ bz_crctab[(unsigned)(r >> 24) ^ c];
    bcrc = r;
    E->inuse[c] = 1;
    for (i = inlen > 4 ? 4 : inlen; i; i--) {
        BLK(nblock) = (bu8)c;
        nblock++;
    }
    if (inlen >= 4) {
        E->inuse[inlen - 4] = 1;
        BLK(nblock) = (bu8)(inlen - 4);
        nblock++;
    }
}

int bz_feed(const bu8 *p, unsigned n)
{
    unsigned c;

    bz_nin += n;
    while (n-- && !err) {
        if (nblock >= bz_blk - 19)      /* wie das Original: der laufende */
            doblock();                  /* Lauf gehoert zum naechsten     */
        c = *p++;
        if (c != inch || inlen == 255) {
            if (inch < 256)
                addrun();
            inch = c;
            inlen = 1;
        } else
            inlen++;
    }
    return err;
}

int bz_end(void)
{
    if (nblock >= bz_blk - 19)
        doblock();
    if (inch < 256)
        addrun();
    inch = 256;
    doblock();
    bsw(16, 0x1772);
    bsw(16, 0x4538);
    bsw(16, 0x5090);
    bsw32(ccrc);
    if (bsn)
        bsw(8 - bsn, 0);
    if (op && !err && bz_write(E->ob, op))
        err = BZ_EWRITE;
    bz_nout += op;
    op = 0;
    return err;
}
