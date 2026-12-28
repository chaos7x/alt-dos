/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - TrueType-Bytecode-Interpreter ("Hinting"),
 * docs/GUI-WIN16.md "TrueType-Hinting".
 * Eigene Umsetzung nach der TrueType-Spezifikation (Apple "TrueType
 * Reference Manual", Microsoft "OpenType: TrueType instructions"; die
 * Patente auf den Interpreter sind um 2010 abgelaufen). Verhalten wie der
 * Rasterer von Windows 3.1 (GETINFO meldet Version 3), schwarzweiss; wo
 * die Spezifikation und Windows auseinandergehen (MD[a]), nach dem, was
 * FreeType im Modus v35 dokumentiert (nur nachgelesen, kein Code
 * uebernommen).
 *
 * Alles liegt im Segment der Schrift (xs): Kopf mit Grafikzustand und
 * Ausfuehrung, Funktionen (FDEF/IDEF), Speicher (WS/RS), CVT (26.6),
 * Stapel, Zwielichtzone und Glyphenzone (je x/y Original und aktuell als
 * long, Merker), fpgm und prep. Die Glyphenbefehle werden aus dem
 * Puffer von ttf.c ausgefuehrt. Zwei Phantompunkte (Ursprung, Vorschub)
 * wie Windows 3.1.
 */
#ifdef FAPI32
#include "ttint32.h"                    /* 7.x: kernel7/gui/ (font.c)   */
#else
#include "gui.h"
#endif
#include "ttint.h"

/* ---- Zustand ------------------------------------------------------------ */
struct gst {                            /* Grafikzustand                */
    short pvx, pvy, fvx, fvy, dvx, dvy; /* Projektion, Freiheit, dual (2.14) */
    WORD  rp0, rp1, rp2, loop;
    BYTE  zp0, zp1, zp2, rnd, flip, inhib;
    long  mind, cutin, swci, swv;       /* 26.6                         */
    WORD  dbase, dshift;
    long  per, pha, thr;                /* SROUND                       */
};
struct zs {                             /* eine Zone                    */
    long FAR *ox, FAR *oy, FAR *cx, FAR *cy;
    BYTE FAR *fl;
    short FAR *ux, FAR *uy;             /* Glyphenzone: Original in Schrift-
                                           einheiten (FreeType "orus")  */
    WORD n;
};
struct frm { BYTE prog; WORD ip, end, cnt, fs; };
struct fdf { BYTE prog, act; WORD start, end; };
struct idf { BYTE op, prog; WORD start, end; };

#define NCALL   32
struct tih {
    WORD  ppem, upem;
    long  scl;                          /* Massstab 16.16 wie FreeType  */
    WORD  o_fdef, o_idef, o_stor, o_cvt, o_stack, o_tw, o_tws, o_gz, o_fpgm, o_prep, o_hdmx;
    WORD  nfdef, nidef, nstor, ncvt, nstack, ntw, ngz, nfpgm, nprep;
    struct gst g, gdef;
    long  fdotp;                        /* fv . pv (2.14)               */
    struct zs z[2], *z0, *z1, *z2;
    /* Ausfuehrung */
    BYTE FAR *gcode;                    /* Glyphenbefehle (Puffer ttf.c) */
    WORD  gnc;                          /* Glyphe: Zahl der Konturen    */
    WORD FAR *gends;
    BYTE  prog, err;
    WORD  ip, end, sp, ctop, op;
    struct frm cs[NCALL];
};
#define TX      0x08                    /* in fl: Punkt x beruehrt       */
#define TY      0x10                    /*        y beruehrt            */
#define ONC     0x01                    /* auf der Kurve                */

/* Der Kopf der aktuellen Schrift liegt waehrend der Arbeit in DGROUP
   (ti_use holt ihn, ti_init schreibt ihn zurueck): im Schriftsegment
   kostete jeder Zugriff ein Laden von ES, auf dem 286 rund 20 Takte,
   und der Interpreter greift je Befehl zehn- bis zwanzigmal zu. Nach
   ti_init aendert sich am Kopf nichts mehr, was bleiben muss */
static WORD xs0;                        /* 0: ti ungueltig               */
static struct tih ti;
#define C       (&ti)
static void ti_use(WORD xs)
{
    if (xs0 != xs)
        fmemcpy((void FAR *)&ti, MKFP(xs, 0), sizeof(ti));
    xs0 = xs;
}
#define G       (C->g)
#define STK     ((long FAR *)MKFP(xs0, C->o_stack))
#define CVT     ((long FAR *)MKFP(xs0, C->o_cvt))
#define STOR    ((long FAR *)MKFP(xs0, C->o_stor))
#define FDEF    ((struct fdf FAR *)MKFP(xs0, C->o_fdef))
#define IDEF    ((struct idf FAR *)MKFP(xs0, C->o_idef))

/* ---- Speicher einteilen ------------------------------------------------- */
/* Bedarf in Byte (Anordnung wie ti_layout) */
DWORD ti_size(WORD nfpgm, WORD nprep, WORD ncvt, WORD maxpts,
              WORD maxtw, WORD maxstor, WORD maxfdef, WORD maxidef, WORD maxstack)
{
    DWORD o = sizeof(struct tih) + 224, z = 21UL * (maxpts + 2);
    o += (DWORD)(maxfdef < 64 ? 64 : maxfdef) * sizeof(struct fdf);
    o += (DWORD)(maxidef > 64 ? 64 : maxidef) * sizeof(struct idf);
    o += 4UL * maxstor + 4UL * ncvt + 4UL * (maxstack + 32) + 34UL * maxtw + z;
    if (2UL * ncvt > 17UL * (maxpts + 2))
        o += 2UL * ncvt;
    return o + nfpgm + nprep;
}
int ti_layout(WORD xs, WORD nfpgm, WORD nprep, WORD ncvt, WORD maxpts,
              WORD maxtw, WORD maxstor, WORD maxfdef, WORD maxidef, WORD maxstack)
{
    struct tih FAR *h = (struct tih FAR *)MKFP(xs, 0);
    DWORD o = sizeof(struct tih);
    WORD ngz = maxpts + 2;
    if (maxfdef < 64) maxfdef = 64;
    if (maxidef > 64) maxidef = 64;
    maxstack += 32;
    fmemset((void FAR *)h, 0, sizeof(*h));
    h->nfdef = maxfdef; h->nidef = maxidef; h->nstor = maxstor; h->ncvt = ncvt;
    h->nstack = maxstack; h->ntw = maxtw; h->ngz = ngz; h->nfpgm = nfpgm; h->nprep = nprep;
    h->o_fdef = (WORD)o;  o += (DWORD)maxfdef * sizeof(struct fdf);
    h->o_idef = (WORD)o;  o += (DWORD)maxidef * sizeof(struct idf);
    h->o_stor = (WORD)o;  o += 4UL * maxstor;
    h->o_cvt = (WORD)o;   o += 4UL * ncvt;
    h->o_stack = (WORD)o; o += 4UL * maxstack;
    h->o_tw = (WORD)o;    o += 17UL * maxtw;
    h->o_tws = (WORD)o;   o += 17UL * maxtw;   /* Zwielicht nach prep   */
    h->o_gz = (WORD)o;    o += 21UL * ngz;   /* dazu ux/uy             */
    if (2UL * ncvt > 17UL * ngz)                /* cvt roh liest dorthin */
        o += 2UL * ncvt;
    h->o_hdmx = (WORD)o;  o += 224;
    h->o_fpgm = (WORD)o;  o += nfpgm;
    h->o_prep = (WORD)o;  o += nprep;
    xs0 = 0;                                    /* Kopf neu holen        */
    if (o > 0xFFF0UL)
        return -1;
    fmemset(MKFP(xs, sizeof(struct tih)), 0, (WORD)o - sizeof(struct tih));  /* Speicher, hdmx */
    return 0;
}
BYTE FAR *ti_fpgm(WORD xs) { ti_use(xs); return (BYTE FAR *)MKFP(xs, C->o_fpgm); }
BYTE FAR *ti_prep(WORD xs) { ti_use(xs); return (BYTE FAR *)MKFP(xs, C->o_prep); }
BYTE FAR *ti_cvtraw(WORD xs) { ti_use(xs); return (BYTE FAR *)MKFP(xs, C->o_gz); }
BYTE FAR *ti_hdmx(WORD xs) { ti_use(xs); return (BYTE FAR *)MKFP(xs, C->o_hdmx); }

static void zone_set(WORD z, WORD base, WORD n)
{
    struct zs *q = &C->z[z];
    q->ox = (long FAR *)MKFP(xs0, base);
    q->oy = q->ox + n;
    q->cx = q->oy + n;
    q->cy = q->cx + n;
    q->fl = (BYTE FAR *)(q->cy + n);
    q->ux = (short FAR *)(q->fl + n);   /* nur Glyphenzone (21 Byte)   */
    q->uy = q->ux + n;
}

/* Abstand zweier Originalpunkte auf dem Dualvektor. Wie FreeType v35:
   liegt keiner in der Zwielichtzone, aus den Schrifteinheiten skaliert
   (bei zusammengesetzten Glyphen ist das Original sonst schon gehintet),
   sonst aus den skalierten Originalen */
static long muldiv(long a, long b, long c);
static long dproj(long dx, long dy);
/* Schrifteinheiten -> 26.6 wie FreeType: FT_MulFix mit dem auf 16.16
   gerundeten Massstab (FT_DivFix(ppem * 64, upem)) - zwei Rundungen; mit
   einer genauen Rechnung lagen einzelne Punkte 1/64 daneben, und das
   kann ueber eine spaetere Rundung ein ganzes Pixel werden */
static long mulfix(long a, long b);
#define SCL(v)  mulfix((v), C->scl)
static BYTE g_raw;
static long odist(struct zs *a, WORD p, struct zs *b, WORD q)
{
    if (a == &C->z[0] || b == &C->z[0] || g_raw)
        return dproj(a->ox[p] - b->ox[q], a->oy[p] - b->oy[q]);
    return SCL(dproj((long)a->ux[p] - b->ux[q], (long)a->uy[p] - b->uy[q]));
}

/* ---- Rechnen ------------------------------------------------------------ */
/* MUL/DIV mit 64-Bit-Zwischenwert in gcrt.asm, je eine Fassung fuer den
   386 (6.6) und den 286 (22.12.2026) - die fruehere C-Fassung kostete im
   Interpreter den Grossteil der Rechenzeit */
#ifndef FAPI32
DWORD umd(DWORD a, DWORD b, DWORD c);
#endif
#ifdef CPU386
#pragma aux umd "umd386_" far parm [dx ax] [cx bx] [di si] value [dx ax] modify exact [ax dx]
#else
#pragma aux umd "umd286_" far parm [dx ax] [cx bx] [di si] value [dx ax] modify exact [ax dx]
#endif
/* a * b / c mit 64-Bit-Zwischenwert, gerundet */
static long muldiv(long a, long b, long c)
{
    int neg = 0;
    DWORD q;
    if (a < 0) { a = -a; neg ^= 1; }
    if (b < 0) { b = -b; neg ^= 1; }
    if (c < 0) { c = -c; neg ^= 1; }
    if (!c)
        return neg ? -0x7FFFFFFFL : 0x7FFFFFFFL;
    q = umd(a, b, c);
    return neg ? -(long)q : (long)q;
}

/* a * b / 65536 gerundet, wie muldiv(a, b, 0x10000L). Fast immer passt a
   in 16 Bit (Schrifteinheiten): dann zwei Multiplikationen statt einer
   64-Bit-Division */
#ifdef FAPI32
#define mul16(a, b) ((DWORD)(WORD)(a) * (WORD)(b))
#else
static DWORD mul16(WORD a, WORD b);
#pragma aux mul16 = "mul dx" parm [ax] [dx] value [dx ax] modify exact [ax dx];
#endif
static long mulfix(long a, long b)
{
    BYTE neg = 0;
    DWORD q;
    if (a < 0) { a = -a; neg = 1; }
    if ((DWORD)a > 0xFFFFUL)
        return muldiv(neg ? -a : a, b, 0x10000L);
    if (b < 0) { b = -b; neg ^= 1; }
    q = mul16((WORD)a, LOWORD(b));
    q = mul16((WORD)a, HIWORD(b)) + HIWORD(q) + (LOWORD(q) >> 15);
    return neg ? -(long)q : (long)q;
}

/* a * 64 / b abgeschnitten (DIV) */
static long divt(long a, long b)
{
    int neg = (a < 0) != (b < 0);
    DWORD ua = a < 0 ? -a : a, ub = b < 0 ? -b : b, q;
    if (ua < 0x2000000UL)
        q = (ua << 6) / ub;
    else
        q = (ua / ub) << 6 | ((ua % ub) << 6) / ub;
    return neg ? -(long)q : (long)q;
}

static long labs_(long v) { return v < 0 ? -v : v; }

/* Vektor (dx, dy) auf Laenge 0x4000 (2.14). Uebernommen aus FreeType
   2.13.2, src/base/ftcalc.c FT_Vector_NormLen und src/truetype/
   ttinterp.c Normalize (FreeType Project, Lizenz: FTL oder GPLv2;
   hier unter der GPLv2) - Laengenschaetzung, Newton-Schritte, 16.16 /
   4 abgeschnitten: genau so, weil die Ergebnisse von der exakten Laenge
   um 1 abweichen und das in den Punkten bis 1/64 Pixel ausmacht. Der
   Nullvektor laesst den Vektor unveraendert (wie FreeType). */
static WORD msb32(DWORD z)
{
    WORD k = 0;
    while (z >>= 1)
        k++;
    return k;
}
static void norm(long dx, long dy, short FAR *vx, short FAR *vy)
{
    DWORD x, y, u, v, l;
    long b, z, x_, y_;
    short sh;
    int sx = 1, sy = 1;
    if (!dx && !dy)
        return;
    if (dx < 0) { x = (DWORD)-dx; sx = -1; } else x = (DWORD)dx;
    if (dy < 0) { y = (DWORD)-dy; sy = -1; } else y = (DWORD)dy;
    if (!x) { *vx = 0; *vy = (short)(sy * 0x4000); return; }
    if (!y) { *vy = 0; *vx = (short)(sx * 0x4000); return; }
    l = x > y ? x + (y >> 1) : y + (x >> 1);
    sh = (short)(31 - msb32(l));
    sh -= 15 + (l >= (0xAAAAAAAAUL >> sh) ? 1 : 0);
    if (sh > 0) {
        x <<= sh; y <<= sh;
        l = x > y ? x + (y >> 1) : y + (x >> 1);
    } else {
        x >>= -sh; y >>= -sh; l >>= -sh;
    }
    b = 0x10000L - (long)l;
    x_ = (long)x; y_ = (long)y;
    do {
        u = (DWORD)(x_ + ((x_ * b) >> 16));
        v = (DWORD)(y_ + ((y_ * b) >> 16));
        z = -(long)(u * u + v * v) / 0x200;
        z = z * ((0x10000L + b) >> 8) / 0x10000L;
        b += z;
    } while (z > 0);
    *vx = (short)((sx < 0 ? -(long)u : (long)u) / 4);
    *vy = (short)((sy < 0 ? -(long)v : (long)v) / 4);
}

/* Skalarprodukt mit 2.14, gerundet wie FreeType TT_DotFix14 (negative
   Haelften zur Null) */
static long dot14(long ax, long ay, long bx, long by)
{
    long t = ax * bx + ay * by;
    t += t < 0 ? 0x1FFF : 0x2000;
    return (long)(short)HIWORD(t) * 4 + (LOWORD(t) >> 14);   /* t >> 14 */
}

static void fdp(void)
{
    long d = ((long)G.pvx * G.fvx + (long)G.pvy * G.fvy) >> 14;
    if (d > -0x400 && d < 0x400)
        d = 0x4000;
    C->fdotp = d;
}

static long proj(long dx, long dy)
{
    if (G.pvy == 0 && G.pvx == 0x4000) return dx;
    if (G.pvx == 0 && G.pvy == 0x4000) return dy;
    return dot14(dx, dy, G.pvx, G.pvy);
}
static long dproj(long dx, long dy)
{
    if (G.dvy == 0 && G.dvx == 0x4000) return dx;
    if (G.dvx == 0 && G.dvy == 0x4000) return dy;
    return dot14(dx, dy, G.dvx, G.dvy);
}

/* Punkt entlang fv um d (gemessen entlang pv) verschieben */
static void mvp(struct zs *z, WORD p, long d, int touch)
{
    if (G.fvx) {
        z->cx[p] += (G.fvx == 0x4000 && C->fdotp == 0x4000) ? d : muldiv(d, G.fvx, C->fdotp);
        if (touch) z->fl[p] |= TX;
    }
    if (G.fvy) {
        z->cy[p] += (G.fvy == 0x4000 && C->fdotp == 0x4000) ? d : muldiv(d, G.fvy, C->fdotp);
        if (touch) z->fl[p] |= TY;
    }
}

/* Runden nach dem Rundungszustand */
#define R_HG 0
#define R_G  1
#define R_DG 2
#define R_DN 3
#define R_UP 4
#define R_OFF 5
#define R_SUP 6
#define R_S45 7
static long rnd(long d)
{
    long v;
    switch (G.rnd) {
    case R_HG:
        if (d >= 0) { v = (d & -64L) + 32; if (v < 0) v = 32; }
        else { v = -(((-d) & -64L) + 32); if (v > 0) v = -32; }
        return v;
    case R_G:
        if (d >= 0) { v = (d + 32) & -64L; if (v < 0) v = 0; }
        else { v = -((-d + 32) & -64L); if (v > 0) v = 0; }
        return v;
    case R_DG:
        if (d >= 0) { v = (d + 16) & -32L; if (v < 0) v = 0; }
        else { v = -((-d + 16) & -32L); if (v > 0) v = 0; }
        return v;
    case R_DN:
        if (d >= 0) { v = d & -64L; if (v < 0) v = 0; }
        else { v = -((-d) & -64L); if (v > 0) v = 0; }
        return v;
    case R_UP:
        if (d >= 0) { v = (d + 63) & -64L; if (v < 0) v = 0; }
        else { v = -((-d + 63) & -64L); if (v > 0) v = 0; }
        return v;
    case R_OFF:
        return d;
    default:                                    /* SROUND, S45ROUND     */
        if (!G.per)
            return d;
        if (d >= 0) {
            v = d - G.pha + G.thr;
            v = G.rnd == R_SUP ? (v & -G.per) : (v / G.per) * G.per;
            v += G.pha;
            if (v < 0) v = G.pha;
        } else {
            v = -d - G.pha + G.thr;
            v = G.rnd == R_SUP ? (v & -G.per) : (v / G.per) * G.per;
            v = -(v + G.pha);
            if (v > 0) v = -G.pha;
        }
        return v;
    }
}

static void sround(long s, int s45)
{
    long gp = s45 ? 45 : 64;
    switch (s & 0xC0) {
    case 0x00: G.per = gp / 2; break;
    case 0x80: G.per = gp * 2; break;
    default:   G.per = gp; break;
    }
    switch (s & 0x30) {
    case 0x00: G.pha = 0; break;
    case 0x10: G.pha = G.per / 4; break;
    case 0x20: G.pha = G.per / 2; break;
    default:   G.pha = G.per * 3 / 4; break;
    }
    if (!(s & 15))
        G.thr = G.per - 1;
    else
        G.thr = ((s & 15) - 4) * G.per / 8;
    G.rnd = (BYTE)(s45 ? R_S45 : R_SUP);
}

/* ---- Stapel ------------------------------------------------------------- */
static long pop(void)
{
    if (!C->sp) { C->err = 1; return 0; }
    return STK[--C->sp];
}
static void push(long v)
{
    if (C->sp >= C->nstack) { C->err = 1; return; }
    STK[C->sp++] = v;
}

/* n Bytes bzw. Worte aus dem Programm auf den Stapel */
static void pushb(BYTE FAR *c, WORD n)
{
    long FAR *q = &STK[C->sp];
    if (C->sp + n > C->nstack) { C->err = 1; return; }
    c += C->ip;
    C->ip += n;
    C->sp += n;
    for (; n; n--)
        *q++ = *c++;
}
static void pushw(BYTE FAR *c, WORD n)
{
    long FAR *q = &STK[C->sp];
    if (C->sp + n > C->nstack) { C->err = 1; return; }
    c += C->ip;
    C->ip += 2 * n;
    C->sp += n;
    for (; n; n--, c += 2)
        *q++ = (short)((WORD)c[0] << 8 | c[1]);
}

static BYTE FAR *code_of(BYTE prog)
{
    if (prog == 0) return (BYTE FAR *)MKFP(xs0, C->o_fpgm);
    if (prog == 1) return (BYTE FAR *)MKFP(xs0, C->o_prep);
    return C->gcode;
}

static int pt_ok(struct zs *z, long p)
{
    if (p < 0 || p >= (long)z->n) { C->err = 1; return 0; }
    return 1;
}

static struct zs *zp(long n)
{
    if (n == 0) return &C->z[0];
    if (n == 1) return &C->z[1];
    C->err = 1;
    return &C->z[1];
}

/* Laenge eines Befehls (fuer IF/ELSE/FDEF-Ueberspringen) */
static WORD oplen(BYTE FAR *c, WORD ip, WORD end)
{
    BYTE op = c[ip];
    if (op == 0x40) return ip + 1 < end ? 2 + c[ip + 1] : 1;
    if (op == 0x41) return ip + 1 < end ? 2 + 2 * c[ip + 1] : 1;
    if (op >= 0xB0 && op <= 0xB7) return 2 + (op - 0xB0);
    if (op >= 0xB8 && op <= 0xBF) return 1 + 2 * (op - 0xB8 + 1);
    return 1;
}

/* die meisten Befehle sind ein Byte lang */
#define OPLEN(c, op, ip, end) ((op) >= 0xC0 || ((op) < 0xB0 && ((op) & 0xFE) != 0x40) ? \
    1 : oplen(c, ip, end))

/* bis zum passenden ELSE/EIF (want_else) bzw. EIF ueberspringen */
static void skip_if(int want_else)
{
    BYTE FAR *c = code_of(C->prog);
    WORD lvl = 1;
    while (C->ip < C->end) {
        BYTE op = c[C->ip];
        C->ip += OPLEN(c, op, C->ip, C->end);
        if (op == 0x58) lvl++;
        else if (op == 0x59) { if (!--lvl) return; }
        else if (op == 0x1B && lvl == 1 && want_else) return;
    }
    C->err = 1;
}

/* ---- IUP ------------------------------------------------------------- */
static void iup_run(int xd, WORD s, WORD e, WORD t1, WORD t2)
{
    /* wie FreeType v35: Lage gegen die Originale, Verhaeltnis aus den
       Schrifteinheiten */
    struct zs *z = &C->z[1];
    long FAR *o = xd ? z->ox : z->oy, FAR *c = xd ? z->cx : z->cy;
    short FAR *u = xd ? z->ux : z->uy;
    WORD ra = t1, rb = t2, p;           /* Bezugspunkte nach u geordnet */
    long o1, o2, c1, c2, d1, d2, u1, u2;
#define UV(i) (g_raw ? o[i] : (long)u[i])  /* zusammengesetzt: Original */
    if (UV(ra) > UV(rb)) { ra = t2; rb = t1; }
    o1 = o[ra]; o2 = o[rb]; c1 = c[ra]; c2 = c[rb]; u1 = UV(ra); u2 = UV(rb);
    d1 = c1 - o1; d2 = c2 - o2;
    {
        long sf = u2 != u1 ? muldiv(c2 - c1, 0x10000L, u2 - u1) : 0;  /* FT_DivFix */
    p = t1;
    for (;;) {
        p = p == e ? s : p + 1;
        if (p == t2)
            break;
        if (o[p] <= o1) c[p] = o[p] + d1;
        else if (o[p] >= o2) c[p] = o[p] + d2;
        else if (u1 == u2 || c1 == c2) c[p] = c1;
        else c[p] = c1 + mulfix(UV(p) - u1, sf);  /* FT_MulFix */
    }
    }
}
static void iup(int xd)
{
    struct zs *z = &C->z[1];
    BYTE m = xd ? TX : TY;
    WORD k, s = 0, e, p, first, last;
    for (k = 0; k < C->gnc; k++) {
        e = C->gends[k];
        if (e < s || e >= z->n - 2) break;
        for (p = s; p <= e && !(z->fl[p] & m); p++)
            ;
        if (p <= e) {
            first = last = p;
            for (p = first + 1; p <= e; p++)
                if (z->fl[p] & m) {
                    if (p > last + 1)
                        iup_run(xd, s, e, last, p);
                    last = p;
                }
            if (last == first) {                /* nur einer: verschieben */
                long FAR *o = xd ? z->ox : z->oy, FAR *c = xd ? z->cx : z->cy;
                long d = c[first] - o[first];
                for (p = s; p <= e; p++)
                    if (p != first)
                        c[p] += d;
            } else if (!(last == e && first == s))
                iup_run(xd, s, e, last, first); /* ueber das Ende       */
        }
        s = e + 1;
    }
}

/* ---- Ausfuehrung --------------------------------------------------------- */
static void reset_gs(void)
{
    G.pvx = G.fvx = G.dvx = 0x4000;
    G.pvy = G.fvy = G.dvy = 0;
    G.rp0 = G.rp1 = G.rp2 = 0;
    G.zp0 = G.zp1 = G.zp2 = 1;
    G.loop = 1;
    G.rnd = R_G;
    C->z0 = C->z1 = C->z2 = &C->z[1];
    fdp();
}

static void call_f(WORD f, WORD cnt)
{
    struct fdf FAR *d;
    if (f >= C->nfdef || !(d = &FDEF[f])->act || C->ctop >= NCALL || !cnt) {
        if (cnt) C->err = 1;
        return;
    }
    C->cs[C->ctop].prog = C->prog;
    C->cs[C->ctop].ip = C->ip;
    C->cs[C->ctop].end = C->end;
    C->cs[C->ctop].cnt = cnt;
    C->cs[C->ctop].fs = f;
    C->ctop++;
    C->prog = d->prog;
    C->ip = d->start;
    C->end = d->end;
}

/* Befehle des Programms ausfuehren; 0 gut, -1 Fehler */
static int run(BYTE prog, WORD start, WORD end)
{
    BYTE FAR *c = code_of(prog);
    BYTE cp = prog;                             /* c gehoert zu cp       */
    WORD cl = (WORD)300001UL, ch = (WORD)(300001UL >> 16) + 1;  /* hoechstens
                                                   so viele Befehle       */
    C->prog = prog; C->ip = start; C->end = end; C->ctop = 0; C->err = 0;
    for (;;) {
        BYTE op;
        WORD pos;
        long a, b, d;
        struct zs *z;
        if (C->err || (!--cl && !--ch)) {
#ifdef TIDBG
            printf("TI Fehler prog %d ip %u op %02X sp %u ctop %u\n", C->prog, C->ip, C->op, C->sp, C->ctop);
#endif
            return -1;
        }
        if (C->ip >= C->end) {
            if (!C->ctop)
                return 0;
            C->err = 1;                         /* Funktion ohne ENDF  */
            continue;
        }
        if (C->prog != cp)
            c = code_of(cp = C->prog);
        pos = C->ip;
        op = c[C->ip++];
        C->op = op;
        if (op >= 0xB0 && op <= 0xB7) {         /* PUSHB[n]            */
            WORD n = op - 0xB0 + 1;
            if (C->ip + n > C->end) return -1;
            pushb(c, n);
            continue;
        }
        if (op >= 0xB8 && op <= 0xBF) {         /* PUSHW[n]            */
            WORD n = op - 0xB8 + 1;
            if (C->ip + 2 * n > C->end) return -1;
            pushw(c, n);
            continue;
        }
        if (op >= 0xC0) {                       /* MDRP, MIRP          */
            long cvd = 0, od, cd, dist;
            WORD p, ce = 0;
            int mirp = op >= 0xE0;
            if (mirp) {
                a = pop();
                ce = (WORD)(a + 1);
                if (a + 1 < 0 || a >= (long)C->ncvt) { C->err = 1; continue; }
                cvd = a + 1 == 0 ? 0 : CVT[(WORD)a];
            }
            p = (WORD)pop();
            if (!pt_ok(C->z1, p) || !pt_ok(C->z0, G.rp0)) continue;
            if (mirp) {
                if (G.swci > 0 && labs_(cvd - G.swv) < G.swci)
                    cvd = cvd >= 0 ? G.swv : -G.swv;
                if (C->z1 == &C->z[0]) {        /* Zwielicht: anlegen  */
                    C->z1->ox[p] = C->z0->ox[G.rp0] + dot14(cvd, 0, G.fvx, 0);  /* TT_MulFix14 */
                    C->z1->oy[p] = C->z0->oy[G.rp0] + dot14(cvd, 0, G.fvy, 0);
                    C->z1->cx[p] = C->z1->ox[p];
                    C->z1->cy[p] = C->z1->oy[p];
                }
            }
            /* wie FreeType v35: MIRP aus den skalierten Originalen, MDRP
               aus den Schrifteinheiten */
            od = mirp ? dproj(C->z1->ox[p] - C->z0->ox[G.rp0], C->z1->oy[p] - C->z0->oy[G.rp0])
                      : odist(C->z1, p, C->z0, G.rp0);
            cd = proj(C->z1->cx[p] - C->z0->cx[G.rp0], C->z1->cy[p] - C->z0->cy[G.rp0]);
            if (mirp) {
                if (G.flip && ((od ^ cvd) < 0))
                    cvd = -cvd;
                if (op & 4) {
                    if (C->z0 == C->z1 && labs_(cvd - od) > G.cutin)
                        cvd = od;
                    dist = rnd(cvd);
                } else
                    dist = cvd;
            } else {
                if (G.swci > 0 && labs_(od - G.swv) < G.swci)
                    od = od >= 0 ? G.swv : -G.swv;
                dist = (op & 4) ? rnd(od) : od;
            }
            if (op & 8) {                       /* Mindestabstand      */
                if (od >= 0) { if (dist < G.mind) dist = G.mind; }
                else { if (dist > -G.mind) dist = -G.mind; }
            }
            mvp(C->z1, p, dist - cd, 1);
            G.rp1 = G.rp0;
            G.rp2 = p;
            if (op & 16)
                G.rp0 = p;
            (void)ce;
            continue;
        }
        switch (op) {
        case 0x00: case 0x01:                   /* SVTCA               */
            G.pvx = G.fvx = G.dvx = (short)(op ? 0x4000 : 0);
            G.pvy = G.fvy = G.dvy = (short)(op ? 0 : 0x4000);
            C->fdotp = 0x4000;                  /* wie fdp()            */
            break;
        case 0x02: case 0x03:                   /* SPVTCA              */
            G.pvx = G.dvx = (short)(op & 1 ? 0x4000 : 0);
            G.pvy = G.dvy = (short)(op & 1 ? 0 : 0x4000);
            fdp();
            break;
        case 0x04: case 0x05:                   /* SFVTCA              */
            G.fvx = (short)(op & 1 ? 0x4000 : 0);
            G.fvy = (short)(op & 1 ? 0 : 0x4000);
            fdp();
            break;
        case 0x06: case 0x07: case 0x08: case 0x09:   /* SPVTL, SFVTL  */
        case 0x86: case 0x87: {                 /* SDPVTL              */
            WORD p1 = (WORD)pop(), p2 = (WORD)pop();
            long ax, ay;
            short vx, vy;
            if (!pt_ok(C->z2, p1) || !pt_ok(C->z1, p2)) break;
            ax = C->z1->cx[p2] - C->z2->cx[p1];
            ay = C->z1->cy[p2] - C->z2->cy[p1];
            if (op & 1) { long t = ay; ay = ax; ax = -t; }
            norm(ax, ay, (short FAR *)&vx, (short FAR *)&vy);
            if (op == 0x08 || op == 0x09) { G.fvx = vx; G.fvy = vy; }
            else {
                G.pvx = vx; G.pvy = vy;
                if (op >= 0x86) {
                    ax = C->z1->ox[p2] - C->z2->ox[p1];
                    ay = C->z1->oy[p2] - C->z2->oy[p1];
                    if (op & 1) { long t = ay; ay = ax; ax = -t; }
                    norm(ax, ay, (short FAR *)&G.dvx, (short FAR *)&G.dvy);
                } else { G.dvx = vx; G.dvy = vy; }
            }
            fdp();
            break;
        }
        case 0x0A: case 0x0B: {                 /* SPVFS, SFVFS        */
            short y = (short)pop(), x = (short)pop();
            short vx, vy;
            norm(x, y, (short FAR *)&vx, (short FAR *)&vy);
            if (op == 0x0A) { G.pvx = G.dvx = vx; G.pvy = G.dvy = vy; }
            else { G.fvx = vx; G.fvy = vy; }
            fdp();
            break;
        }
        case 0x0C: push(G.pvx); push(G.pvy); break;       /* GPV       */
        case 0x0D: push(G.fvx); push(G.fvy); break;       /* GFV       */
        case 0x0E: G.fvx = G.pvx; G.fvy = G.pvy; fdp(); break;   /* SFVTPV */
        case 0x0F: {                            /* ISECT               */
            WORD b1 = (WORD)pop(), b0 = (WORD)pop(), a1 = (WORD)pop(), a0 = (WORD)pop(), p = (WORD)pop();
            long dax, day, dbx, dby, dx, dy, den, num;
            if (!pt_ok(C->z0, b0) || !pt_ok(C->z0, b1) || !pt_ok(C->z1, a0) ||
                !pt_ok(C->z1, a1) || !pt_ok(C->z2, p)) break;
            dax = C->z1->cx[a1] - C->z1->cx[a0]; day = C->z1->cy[a1] - C->z1->cy[a0];
            dbx = C->z0->cx[b1] - C->z0->cx[b0]; dby = C->z0->cy[b1] - C->z0->cy[b0];
            dx = C->z0->cx[b0] - C->z1->cx[a0]; dy = C->z0->cy[b0] - C->z1->cy[a0];
            den = muldiv(dax, -dby, 64) + muldiv(day, dbx, 64);
            num = muldiv(dx, -dby, 64) + muldiv(dy, dbx, 64);
            /* fast parallel (unter etwa 3 Grad): Mitte der Mitten, wie
               FreeType (tan < 1/19 ueber Kreuz- und Skalarprodukt) */
            if (19L * labs_(den) > labs_(muldiv(dax, dbx, 64) + muldiv(day, dby, 64))) {
                C->z2->cx[p] = C->z1->cx[a0] + muldiv(dax, num, den);
                C->z2->cy[p] = C->z1->cy[a0] + muldiv(day, num, den);
            } else {
                C->z2->cx[p] = (C->z1->cx[a0] + C->z1->cx[a1] + C->z0->cx[b0] + C->z0->cx[b1]) / 4;
                C->z2->cy[p] = (C->z1->cy[a0] + C->z1->cy[a1] + C->z0->cy[b0] + C->z0->cy[b1]) / 4;
            }
            C->z2->fl[p] |= TX | TY;
            break;
        }
        case 0x10: G.rp0 = (WORD)pop(); break;
        case 0x11: G.rp1 = (WORD)pop(); break;
        case 0x12: G.rp2 = (WORD)pop(); break;
        case 0x13: a = pop(); C->z0 = zp(a); G.zp0 = (BYTE)a; break;
        case 0x14: a = pop(); C->z1 = zp(a); G.zp1 = (BYTE)a; break;
        case 0x15: a = pop(); C->z2 = zp(a); G.zp2 = (BYTE)a; break;
        case 0x16: a = pop(); C->z0 = C->z1 = C->z2 = zp(a);
            G.zp0 = G.zp1 = G.zp2 = (BYTE)a; break;
        case 0x17: a = pop(); G.loop = a > 0 ? (WORD)a : 0; break;     /* SLOOP */
        case 0x18: G.rnd = R_G; break;
        case 0x19: G.rnd = R_HG; break;
        case 0x1A: G.mind = pop(); break;       /* SMD                 */
        case 0x1B: skip_if(0); break;           /* ELSE (nach IF-Teil) */
        case 0x1C:                              /* JMPR                */
            a = pop();
            C->ip = (WORD)(pos + a);
            break;
        case 0x1D: G.cutin = pop(); break;      /* SCVTCI              */
        case 0x1E: G.swci = pop(); break;       /* SSWCI               */
        case 0x1F:                              /* SSW (Schrifteinheiten) */
            G.swv = SCL(pop());
            break;
        case 0x20: a = pop(); push(a); push(a); break;    /* DUP       */
        case 0x21: pop(); break;                /* POP                 */
        case 0x22: C->sp = 0; break;            /* CLEAR               */
        case 0x23: a = pop(); b = pop(); push(a); push(b); break;  /* SWAP */
        case 0x24: push(C->sp); break;          /* DEPTH               */
        case 0x25: case 0x26: {                 /* CINDEX, MINDEX      */
            WORD k;
            a = pop();
            if (a < 1 || a > (long)C->sp) { C->err = 1; break; }
            k = C->sp - (WORD)a;
            b = STK[k];
            if (op == 0x26) {
                for (; k + 1 < C->sp; k++) STK[k] = STK[k + 1];
                C->sp--;
            }
            push(b);
            break;
        }
        case 0x27: {                            /* ALIGNPTS            */
            WORD p2 = (WORD)pop(), p1 = (WORD)pop();
            if (!pt_ok(C->z1, p1) || !pt_ok(C->z0, p2)) break;
            d = proj(C->z0->cx[p2] - C->z1->cx[p1], C->z0->cy[p2] - C->z1->cy[p1]) / 2;
            mvp(C->z1, p1, d, 1);
            mvp(C->z0, p2, -d, 1);
            break;
        }
        case 0x29: {                            /* UTP                 */
            WORD p = (WORD)pop();
            if (!pt_ok(C->z0, p)) break;
            if (G.fvx) C->z0->fl[p] &= ~TX;
            if (G.fvy) C->z0->fl[p] &= ~TY;
            break;
        }
        case 0x2A: b = pop(); a = pop(); call_f((WORD)b, a > 0 ? (WORD)a : 0); break;  /* LOOPCALL */
        case 0x2B: a = pop(); call_f((WORD)a, 1); break;  /* CALL      */
        case 0x2C: {                            /* FDEF                */
            WORD f = (WORD)pop(), s = C->ip;
            if (f >= C->nfdef) { C->err = 1; break; }
            {
                WORD i = s, e = C->end;
                BYTE o;
                for (; i < e && (o = c[i]) != 0x2D; i += OPLEN(c, o, i, e))
                    if (o == 0x2C || o == 0x89) { C->err = 1; break; }
                C->ip = i;
            }
            if (C->ip >= C->end) { C->err = 1; break; }
            FDEF[f].prog = C->prog; FDEF[f].act = 1;
            FDEF[f].start = s; FDEF[f].end = C->ip + 1;     /* mit ENDF */
            C->ip++;                            /* ENDF ueberspringen  */
            break;
        }
        case 0x2D:                              /* ENDF                */
            if (!C->ctop) { C->err = 1; break; }
            {
                struct frm *f = &C->cs[C->ctop - 1];
                if (f->cnt > 1) {               /* LOOPCALL: nochmal   */
                    f->cnt--;
                    if (f->fs < C->nfdef) {
                        C->ip = FDEF[f->fs].start;
                        C->end = FDEF[f->fs].end;
                        C->prog = FDEF[f->fs].prog;
                    } else {
                        C->ip = IDEF[f->fs - C->nfdef].start;
                        C->end = IDEF[f->fs - C->nfdef].end;
                        C->prog = IDEF[f->fs - C->nfdef].prog;
                    }
                } else {
                    C->ctop--;
                    C->prog = f->prog; C->ip = f->ip; C->end = f->end;
                }
            }
            break;
        case 0x2E: case 0x2F: {                 /* MDAP                */
            WORD p = (WORD)pop();
            if (!pt_ok(C->z0, p)) break;
            d = 0;
            if (op & 1) {
                a = proj(C->z0->cx[p], C->z0->cy[p]);
                d = rnd(a) - a;
            }
            mvp(C->z0, p, d, 1);
            G.rp0 = G.rp1 = p;
            break;
        }
        case 0x30: case 0x31:                   /* IUP                 */
            if (C->z2 == &C->z[1])
                iup(op & 1);
            break;
        case 0x32: case 0x33:                   /* SHP                 */
        case 0x34: case 0x35:                   /* SHC                 */
        case 0x36: case 0x37: {                 /* SHZ                 */
            struct zs *rz = (op & 1) ? C->z0 : C->z1;
            WORD rp = (op & 1) ? G.rp1 : G.rp2;
            long dx = 0, dy = 0;
            if (!pt_ok(rz, rp)) break;
            d = proj(rz->cx[rp] - rz->ox[rp], rz->cy[rp] - rz->oy[rp]);
            if (G.fvx) dx = muldiv(d, G.fvx, C->fdotp);
            if (G.fvy) dy = muldiv(d, G.fvy, C->fdotp);
            if (op <= 0x33) {                   /* SHP: Schleife       */
                while (G.loop--) {
                    WORD p = (WORD)pop();
                    if (!pt_ok(C->z2, p)) break;
                    C->z2->cx[p] += dx; C->z2->cy[p] += dy;
                    if (G.fvx) C->z2->fl[p] |= TX;
                    if (G.fvy) C->z2->fl[p] |= TY;
                }
                G.loop = 1;
            } else if (op <= 0x35) {            /* SHC: Kontur         */
                WORD k = (WORD)pop(), s = 0, e, p;
                if (C->z2 != &C->z[1] || k >= C->gnc) { C->err = 1; break; }
                if (k) s = C->gends[k - 1] + 1;
                e = C->gends[k];
                for (p = s; p <= e && p < C->z2->n; p++)
                    if (rz != C->z2 || p != rp) {
                        C->z2->cx[p] += dx; C->z2->cy[p] += dy;
                        if (G.fvx) C->z2->fl[p] |= TX;
                        if (G.fvy) C->z2->fl[p] |= TY;
                    }
            } else {                            /* SHZ: ganze Zone     */
                WORD p;
                z = zp(pop());
                for (p = 0; p < z->n - (z == &C->z[1] ? 2 : 0); p++)
                    if (rz != z || p != rp) {
                        z->cx[p] += dx; z->cy[p] += dy;
                    }
            }
            break;
        }
        case 0x38:                              /* SHPIX               */
            d = pop();
            while (G.loop--) {
                WORD p = (WORD)pop();
                if (!pt_ok(C->z2, p)) break;
                if (G.fvx) { C->z2->cx[p] += (d * G.fvx) >> 14; C->z2->fl[p] |= TX; }
                if (G.fvy) { C->z2->cy[p] += (d * G.fvy) >> 14; C->z2->fl[p] |= TY; }
            }
            G.loop = 1;
            break;
        case 0x39: {                            /* IP                  */
            /* wie FreeType v35: ohne Zwielicht Verhaeltnis ganz in
               Schrifteinheiten; Originalbereich 0 -> Punkt bleibt */
            long orr, crr;
            int tw = C->z0 == &C->z[0] || C->z1 == &C->z[0] || C->z2 == &C->z[0] || g_raw;
            if (!pt_ok(C->z0, G.rp1) || !pt_ok(C->z1, G.rp2)) break;
            orr = tw ? dproj(C->z1->ox[G.rp2] - C->z0->ox[G.rp1], C->z1->oy[G.rp2] - C->z0->oy[G.rp1])
                     : dproj((long)C->z1->ux[G.rp2] - C->z0->ux[G.rp1], (long)C->z1->uy[G.rp2] - C->z0->uy[G.rp1]);
            crr = proj(C->z1->cx[G.rp2] - C->z0->cx[G.rp1], C->z1->cy[G.rp2] - C->z0->cy[G.rp1]);
            while (G.loop--) {
                WORD p = (WORD)pop();
                long od, cd, nd;
                if (!pt_ok(C->z2, p)) break;
                od = tw ? dproj(C->z2->ox[p] - C->z0->ox[G.rp1], C->z2->oy[p] - C->z0->oy[G.rp1])
                        : dproj((long)C->z2->ux[p] - C->z0->ux[G.rp1], (long)C->z2->uy[p] - C->z0->uy[G.rp1]);
                cd = proj(C->z2->cx[p] - C->z0->cx[G.rp1], C->z2->cy[p] - C->z0->cy[G.rp1]);
                if (!od) nd = 0;
                else if (orr) nd = muldiv(od, crr, orr);
                else nd = cd;
                mvp(C->z2, p, nd - cd, 1);
            }
            G.loop = 1;
            break;
        }
        case 0x3A: case 0x3B: {                 /* MSIRP               */
            WORD p;
            d = pop();
            p = (WORD)pop();
            if (!pt_ok(C->z1, p) || !pt_ok(C->z0, G.rp0)) break;
            if (C->z1 == &C->z[0]) {
                C->z1->ox[p] = C->z0->ox[G.rp0];
                C->z1->oy[p] = C->z0->oy[G.rp0];
                C->z1->cx[p] = C->z0->cx[G.rp0];
                C->z1->cy[p] = C->z0->cy[G.rp0];
            }
            a = proj(C->z1->cx[p] - C->z0->cx[G.rp0], C->z1->cy[p] - C->z0->cy[G.rp0]);
            mvp(C->z1, p, d - a, 1);
            G.rp1 = G.rp0;
            G.rp2 = p;
            if (op & 1) G.rp0 = p;
            break;
        }
        case 0x3C:                              /* ALIGNRP             */
            while (G.loop--) {
                WORD p = (WORD)pop();
                if (!pt_ok(C->z1, p) || !pt_ok(C->z0, G.rp0)) break;
                d = proj(C->z1->cx[p] - C->z0->cx[G.rp0], C->z1->cy[p] - C->z0->cy[G.rp0]);
                mvp(C->z1, p, -d, 1);
            }
            G.loop = 1;
            break;
        case 0x3D: G.rnd = R_DG; break;
        case 0x3E: case 0x3F: {                 /* MIAP                */
            WORD n = (WORD)pop(), p = (WORD)pop();
            if (n >= C->ncvt || !pt_ok(C->z0, p)) { C->err = 1; break; }
            d = CVT[n];
            if (C->z0 == &C->z[0]) {
                C->z0->ox[p] = C->z0->cx[p] = dot14(d, 0, G.fvx, 0);   /* TT_MulFix14 */
                C->z0->oy[p] = C->z0->cy[p] = dot14(d, 0, G.fvy, 0);
            }
            a = proj(C->z0->cx[p], C->z0->cy[p]);
            if (op & 1) {
                if (labs_(d - a) > G.cutin)
                    d = a;
                d = rnd(d);
            }
            mvp(C->z0, p, d - a, 1);
            G.rp0 = G.rp1 = p;
            break;
        }
        case 0x40: case 0x41: {                 /* NPUSHB, NPUSHW      */
            WORD n;
            if (C->ip >= C->end) return -1;
            n = c[C->ip++];
            if (C->ip + (op == 0x41 ? 2 * n : n) > C->end) return -1;
            if (op == 0x40) pushb(c, n); else pushw(c, n);
            break;
        }
        case 0x42: b = pop(); a = pop();        /* WS                  */
            if (a < 0 || a >= (long)C->nstor) { C->err = 1; break; }
            STOR[(WORD)a] = b;
            break;
        case 0x43: a = pop();                   /* RS                  */
            if (a < 0 || a >= (long)C->nstor) { C->err = 1; break; }
            push(STOR[(WORD)a]);
            break;
        case 0x44: case 0x70: b = pop(); a = pop();   /* WCVTP, WCVTF  */
            if (a < 0 || a >= (long)C->ncvt) { C->err = 1; break; }
            CVT[(WORD)a] = op == 0x70 ? SCL(b) : b;
            break;
        case 0x45: a = pop();                   /* RCVT                */
            if (a < 0 || a >= (long)C->ncvt) { C->err = 1; break; }
            push(CVT[(WORD)a]);
            break;
        case 0x46: case 0x47: {                 /* GC                  */
            WORD p = (WORD)pop();
            if (!pt_ok(C->z2, p)) break;
            push(op & 1 ? dproj(C->z2->ox[p], C->z2->oy[p]) : proj(C->z2->cx[p], C->z2->cy[p]));
            break;
        }
        case 0x48: {                            /* SCFS                */
            WORD p;
            d = pop(); p = (WORD)pop();
            if (!pt_ok(C->z2, p)) break;
            a = proj(C->z2->cx[p], C->z2->cy[p]);
            mvp(C->z2, p, d - a, 1);
            if (C->z2 == &C->z[0]) { C->z2->ox[p] = C->z2->cx[p]; C->z2->oy[p] = C->z2->cy[p]; }
            break;
        }
        case 0x49: case 0x4A: {                 /* MD (wie Windows)    */
            WORD k = (WORD)pop(), l = (WORD)pop();   /* l in zp0, k in zp1 */
            if (!pt_ok(C->z0, l) || !pt_ok(C->z1, k)) break;
            if (op & 1)
                d = proj(C->z0->cx[l] - C->z1->cx[k], C->z0->cy[l] - C->z1->cy[k]);
            else
                d = odist(C->z0, l, C->z1, k);
            push(d);
            break;
        }
        case 0x4B: case 0x4C: push(C->ppem); break;       /* MPPEM, MPS */
        case 0x4D: G.flip = 1; break;
        case 0x4E: G.flip = 0; break;
        case 0x4F: pop(); break;                /* DEBUG               */
        case 0x50: b = pop(); a = pop(); push(a < b); break;
        case 0x51: b = pop(); a = pop(); push(a <= b); break;
        case 0x52: b = pop(); a = pop(); push(a > b); break;
        case 0x53: b = pop(); a = pop(); push(a >= b); break;
        case 0x54: b = pop(); a = pop(); push(a == b); break;
        case 0x55: b = pop(); a = pop(); push(a != b); break;
        case 0x56: a = pop(); push((rnd(a) & 127) == 64); break;   /* ODD  */
        case 0x57: a = pop(); push((rnd(a) & 127) == 0); break;    /* EVEN */
        case 0x58:                              /* IF                  */
            if (!pop()) skip_if(1);
            break;
        case 0x59: break;                       /* EIF                 */
        case 0x5A: b = pop(); a = pop(); push(a && b); break;
        case 0x5B: b = pop(); a = pop(); push(a || b); break;
        case 0x5C: a = pop(); push(!a); break;
        case 0x5D: case 0x71: case 0x72: {      /* DELTAP1..3          */
            WORD n = (WORD)pop(), k, base = G.dbase + (op == 0x71 ? 16 : op == 0x72 ? 32 : 0);
            for (k = 0; k < n && !C->err; k++) {
                WORD p = (WORD)pop();
                a = pop();
                if (!pt_ok(C->z0, p)) break;
                if (base + ((a >> 4) & 15) == C->ppem) {
                    long st = (a & 15) - 8;
                    if (st >= 0) st++;
                    mvp(C->z0, p, (st * 64) >> G.dshift, 1);
                }
            }
            break;
        }
        case 0x73: case 0x74: case 0x75: {     /* DELTAC1..3          */
            WORD n = (WORD)pop(), k, base = G.dbase + (op == 0x74 ? 16 : op == 0x75 ? 32 : 0);
            for (k = 0; k < n && !C->err; k++) {
                WORD i = (WORD)pop();
                a = pop();
                if (i >= C->ncvt) { C->err = 1; break; }
                if (base + ((a >> 4) & 15) == C->ppem) {
                    long st = (a & 15) - 8;
                    if (st >= 0) st++;
                    CVT[i] += (st * 64) >> G.dshift;
                }
            }
            break;
        }
        case 0x5E: G.dbase = (WORD)pop(); break;
        case 0x5F: G.dshift = (WORD)pop() & 15; break;
        case 0x60: b = pop(); a = pop(); push(a + b); break;
        case 0x61: b = pop(); a = pop(); push(a - b); break;
        case 0x62: b = pop(); a = pop();        /* DIV                 */
            if (!b) { C->err = 1; break; }
            push(divt(a, b));
            break;
        case 0x63: b = pop(); a = pop(); push(muldiv(a, b, 64)); break;   /* MUL */
        case 0x64: a = pop(); push(labs_(a)); break;
        case 0x65: a = pop(); push(-a); break;
        case 0x66: a = pop(); push(a & -64L); break;
        case 0x67: a = pop(); push((a + 63) & -64L); break;
        case 0x68: case 0x69: case 0x6A: case 0x6B: a = pop(); push(rnd(a)); break;
        case 0x6C: case 0x6D: case 0x6E: case 0x6F: break;   /* NROUND  */
        case 0x76: sround(pop(), 0); break;
        case 0x77: sround(pop(), 1); break;
        case 0x78: case 0x79:                   /* JROT, JROF          */
            b = pop(); a = pop();
            if ((op == 0x78) == (b != 0))
                C->ip = (WORD)(pos + a);
            break;
        case 0x7A: G.rnd = R_OFF; break;
        case 0x7C: G.rnd = R_UP; break;
        case 0x7D: G.rnd = R_DN; break;
        case 0x7E: case 0x7F: pop(); break;     /* SANGW, AA           */
        case 0x80:                              /* FLIPPT              */
            while (G.loop--) {
                WORD p = (WORD)pop();
                if (!pt_ok(C->z0, p)) break;
                C->z0->fl[p] ^= ONC;
            }
            G.loop = 1;
            break;
        case 0x81: case 0x82: {                 /* FLIPRGON, FLIPRGOFF */
            WORD h = (WORD)pop(), l = (WORD)pop(), p;
            if (!pt_ok(C->z0, h) || !pt_ok(C->z0, l)) break;
            for (p = l; p <= h; p++)
                if (op == 0x81) C->z0->fl[p] |= ONC; else C->z0->fl[p] &= ~ONC;
            break;
        }
        case 0x85: case 0x8D: pop(); break;     /* SCANCTRL, SCANTYPE  */
        case 0x88:                              /* GETINFO             */
            a = pop();
            push(a & 1 ? 3 : 0);                /* Rasterer Windows 3.1 */
            break;
        case 0x89: {                            /* IDEF                */
            WORD o = (WORD)pop(), s = C->ip, k;
            for (k = 0; k < C->nidef && IDEF[k].prog != 0xFF && IDEF[k].op != (BYTE)o; k++)
                if (!IDEF[k].end) break;
            if (k >= C->nidef) { C->err = 1; break; }
            while (C->ip < C->end && c[C->ip] != 0x2D)
                C->ip += oplen(c, C->ip, C->end);
            IDEF[k].op = (BYTE)o; IDEF[k].prog = C->prog;
            IDEF[k].start = s; IDEF[k].end = C->ip + 1;
            if (C->ip < C->end) C->ip++;
            break;
        }
        case 0x8A: {                            /* ROLL                */
            long x3 = pop(), x2 = pop(), x1 = pop();
            push(x2); push(x3); push(x1);
            break;
        }
        case 0x8B: b = pop(); a = pop(); push(a > b ? a : b); break;
        case 0x8C: b = pop(); a = pop(); push(a < b ? a : b); break;
        case 0x8E:                              /* INSTCTRL            */
            b = pop(); a = pop();
            if (C->prog == 1 && b == 1)
                G.inhib = (BYTE)(a & 1);
            break;
        default: {                              /* IDEF oder Fehler    */
            WORD k;
            for (k = 0; k < C->nidef; k++)
                if (IDEF[k].end && IDEF[k].op == op) break;
            if (k >= C->nidef || C->ctop >= NCALL) { C->err = 1; break; }
            C->cs[C->ctop].prog = C->prog; C->cs[C->ctop].ip = C->ip;
            C->cs[C->ctop].end = C->end; C->cs[C->ctop].cnt = 1;
            C->cs[C->ctop].fs = C->nfdef + k;
            C->ctop++;
            C->prog = IDEF[k].prog; C->ip = IDEF[k].start; C->end = IDEF[k].end;
            break;
        }
        }
    }
}

/* ---- Schnittstelle --------------------------------------------------- */
static int ti_setup(WORD xs, WORD ppem, WORD upem)
{
    BYTE FAR *raw;
    WORD k;
    ti_use(xs);
    C->ppem = ppem;
    C->upem = upem;
    C->scl = muldiv((long)ppem * 64, 0x10000L, upem);
    raw = (BYTE FAR *)MKFP(xs, C->o_gz);
    for (k = 0; k < C->ncvt; k++) {             /* CVT skalieren        */
        short v = (short)((WORD)raw[2 * k] << 8 | raw[2 * k + 1]);
        CVT[k] = SCL(v);
    }
    zone_set(0, C->o_tw, C->ntw);
    zone_set(1, C->o_gz, C->ngz);
    C->z[0].n = C->ntw;
    fmemset((void FAR *)C->z[0].ox, 0, 17 * C->ntw);
    C->z[1].n = 0;
    for (k = 0; k < C->nidef; k++)
        IDEF[k].end = 0;
    for (k = 0; k < C->nfdef; k++)
        FDEF[k].act = 0;
    /* Vorgaben */
    G.mind = 64; G.cutin = 68; G.swci = 0; G.swv = 0;
    G.dbase = 9; G.dshift = 3; G.flip = 1; G.inhib = 0;
    G.per = 64; G.pha = 0; G.thr = 32;
    reset_gs();
    C->sp = 0;
    if (C->nfpgm && run(0, 0, C->nfpgm))
        return -1;
    reset_gs();
    C->sp = 0;
    if (C->nprep && run(1, 0, C->nprep))
        return -1;
    C->gdef = C->g;                             /* Zustand fuer Glyphen */
    fmemcpy(MKFP(xs, C->o_tws), MKFP(xs, C->o_tw), 17 * C->ntw);
    /* prep schaltet die Glyphenbefehle ab (INSTCTRL Bit 0): bei dieser
       Groesse gar nicht hinten - auch kein gerundeter Ursprung, keine
       gerundeten Versaetze der Komponenten (wie FreeType v35; Times New
       Roman kursiv bei 9 px) */
    return C->gdef.inhib ? 1 : 0;
}

int ti_init(WORD xs, WORD ppem, WORD upem)
{
    int rc = ti_setup(xs, ppem, upem);
    fmemcpy(MKFP(xs, 0), (void FAR *)&ti, sizeof(ti));
    return rc;
}

/* Glyphe hinten. Einfach (ti_glyph): x/y in Schrifteinheiten rein,
   Phantompunkte aus lsb/adv/xmin. Zusammengesetzt (ti_comp, g_raw): x/y
   schon 26.6 = die gehinteten Komponenten, pp[] die Phantompunkte des
   Aufrufers; wie FreeType v35 sind dann Original und "orus" die Punkte
   selbst (Massstab 1, TT_Hint_Glyph: "Hinting instructions of a composite
   glyph completely refer to the (already) hinted subglyphs"). Die Punkte
   kommen unverschoben zurueck, pp[0]/pp[1] = Phantompunkte nach dem
   Hinten - verschoben wird erst die fertige Glyphe (ttf.c) */
int ti_glyph(WORD xs, short FAR *x, short FAR *y, BYTE FAR *fl, WORD n,
             WORD FAR *ends, WORD nc, BYTE FAR *ins, WORD ni,
             short lsb, WORD adv, short xmin, long FAR *pp)
{
    struct zs *z;
    WORD k;
    int rc = 0;
    ti_use(xs);
    if (n + 2 > C->ngz)
        return -1;
    z = &C->z[1];
    z->n = n + 2;
    for (k = 0; k < n; k++) {
        z->ox[k] = z->cx[k] = g_raw ? x[k] : SCL(x[k]);
        z->oy[k] = z->cy[k] = g_raw ? y[k] : SCL(y[k]);
        z->fl[k] = (BYTE)(fl[k] & ONC);
        z->ux[k] = x[k];
        z->uy[k] = y[k];
    }
    /* Phantompunkte: Ursprung und Vorschub (x gerundet) */
    if (g_raw) {
        z->ox[n] = pp[0];
        z->ox[n + 1] = pp[1];
    } else {
        z->ox[n] = SCL((long)xmin - lsb);
        z->ox[n + 1] = SCL((long)xmin - lsb + adv);
        z->ux[n] = xmin - lsb; z->ux[n + 1] = z->ux[n] + (short)adv;
    }
    z->oy[n] = z->oy[n + 1] = 0;
    z->uy[n] = z->uy[n + 1] = 0;
    z->cx[n] = (z->ox[n] + 32) & -64L;
    z->cx[n + 1] = (z->ox[n + 1] + 32) & -64L;
    z->cy[n] = z->cy[n + 1] = 0;
    z->fl[n] = z->fl[n + 1] = 0;
    fmemcpy(MKFP(xs, C->o_tw), MKFP(xs, C->o_tws), 17 * C->ntw);
    C->gcode = ins;
    C->gnc = nc;
    C->gends = ends;
    C->g = C->gdef;
    reset_gs();
    C->sp = 0;
    if (ni && !C->gdef.inhib && run(2, 0, ni)) {
        rc = -1;                                /* Fehler: ungehintet   */
        for (k = 0; k < n + 2; k++) { z->cx[k] = z->ox[k]; z->cy[k] = z->oy[k]; }
        z->cx[n] = (z->ox[n] + 32) & -64L;
        z->cx[n + 1] = (z->ox[n + 1] + 32) & -64L;
    }
    for (k = 0; k < n; k++) {
        x[k] = (short)z->cx[k];
        y[k] = (short)z->cy[k];
        fl[k] = (BYTE)((fl[k] & ~ONC) | (z->fl[k] & ONC));
    }
    pp[0] = z->cx[n];
    pp[1] = z->cx[n + 1];
    return rc;
}

int ti_comp(WORD xs, short FAR *x, short FAR *y, BYTE FAR *fl, WORD n,
            WORD FAR *ends, WORD nc, BYTE FAR *ins, WORD ni, long FAR *pp)
{
    int rc;
    g_raw = 1;
    rc = ti_glyph(xs, x, y, fl, n, ends, nc, ins, ni, 0, 0, 0, pp);
    g_raw = 0;
    return rc;
}

/* Schrifteinheiten -> 26.6 mit demselben Massstab (Versatz von Komponenten) */
long ti_scale(WORD xs, long v)
{
    ti_use(xs);
    return SCL(v);
}
