/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CALC - Taschenrechner der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Grundrechenarten mit Punkt vor Strich und Klammern
 * (Ansicht: abschaltbar, dann Schritt fuer Schritt wie der Taschenrechner
 * von Windows), Potenz, Wurzel, Prozent, 1/x, Vorzeichen, Speicher
 * (MC MR MS M+), Zwischenablage. Bedienung mit Maus und Tastatur (Ziffern,
 * + - * / ^ ( ), Eingabe oder =, Esc, Entf, Ruecktaste, % , @ Wurzel,
 * R 1/x, F9 Vorzeichen, Strg+L/R/M/P Speicher wie Windows). Ohne Gleit-
 * komma (kein Laufzeitsystem, nicht jeder Rechner hat einen Koprozessor):
 * Dezimalzahlen als Ziffernfelder mit 36 Stellen, 12 davon hinter dem
 * Komma. FX-Prozess.
 *
 * Ansicht "Wissenschaftlich" (6.8): Winkelfunktionen und Umkehrung in
 * Grad/Bogenmass/Neugrad, Logarithmen, e^x, 10^x, Fakultaet, Rest, dazu
 * Hex/Okt/Bin mit 32 Bit und And/Or/Xor/Not/Schieben. Die Reihen rechnen
 * mit 24 Stellen hinter dem Komma (sc), damit 12 richtig herauskommen.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"

#ifndef WM_CTLCOLOR
#define WM_CTLCOLOR 0x0019
#define CTLCOLOR_BTN 3
#endif

#define ND   36                         /* Stellen insgesamt            */
#define SC   12                         /* davon hinter dem Komma       */

struct num { BYTE neg; BYTE d[ND]; };   /* d[0] hoechste Stelle         */

static HWND hmain, hdisp;
static struct num acc, cur;
static char entry[40];                  /* Eingabe als Text             */
static BYTE op, fresh = 1, err;
static BYTE sc = SC;                    /* Nachkommastellen beim Rechnen */

/* ---- Dezimalarithmetik ------------------------------------------------- */
static void nzero(struct num *a)
{
    WORD i;
    a->neg = 0;
    for (i = 0; i < ND; i++)
        a->d[i] = 0;
}
static void ncopy(struct num *a, const struct num *b)
{
    WORD i;
    a->neg = b->neg;
    for (i = 0; i < ND; i++)
        a->d[i] = b->d[i];
}
static int iszero(const struct num *a)
{
    WORD i;
    for (i = 0; i < ND; i++)
        if (a->d[i])
            return 0;
    return 1;
}
static int ucmp(const struct num *a, const struct num *b)   /* Betraege */
{
    WORD i;
    for (i = 0; i < ND; i++)
        if (a->d[i] != b->d[i])
            return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}
static int uadd(struct num *r, const struct num *a, const struct num *b)
{
    short i, c = 0;
    for (i = ND - 1; i >= 0; i--) {
        short s = a->d[i] + b->d[i] + c;
        c = s >= 10;
        r->d[i] = (BYTE)(s - (c ? 10 : 0));
    }
    return c;                                   /* Ueberlauf             */
}
static void usub(struct num *r, const struct num *a, const struct num *b)  /* a >= b */
{
    short i, c = 0;
    for (i = ND - 1; i >= 0; i--) {
        short s = a->d[i] - b->d[i] - c;
        c = s < 0;
        r->d[i] = (BYTE)(s + (c ? 10 : 0));
    }
}
static void nadd(struct num *r, const struct num *a, const struct num *b, BYTE neg_b)
{
    static struct num t;
    BYTE bn = (BYTE)(b->neg ^ neg_b);
    if (a->neg == bn) {
        if (uadd(&t, a, b)) err = 1;
        t.neg = a->neg;
    } else if (ucmp(a, b) >= 0) {
        usub(&t, a, b);
        t.neg = a->neg;
    } else {
        usub(&t, b, a);
        t.neg = bn;
    }
    if (iszero(&t)) t.neg = 0;
    ncopy(r, &t);
}
static void nmul(struct num *r, const struct num *a, const struct num *b)
{
    static WORD p[2 * ND];
    short i, j;
    WORD c;
    for (i = 0; i < 2 * ND; i++)
        p[i] = 0;
    for (i = ND - 1; i >= 0; i--)
        if (a->d[i])
            for (j = ND - 1; j >= 0; j--)
                p[i + j + 1] += a->d[i] * b->d[j];
    for (i = 2 * ND - 1, c = 0; i >= 0; i--) {  /* Uebertraege          */
        WORD v = p[i] + c;
        p[i] = v % 10;
        c = v / 10;
    }
    /* Ergebnis hat 2*sc Nachkommastellen: sc wegschneiden (gerundet) */
    for (i = 0; i < ND - sc; i++)               /* oben ueber ND?        */
        if (p[i]) err = 1;
    for (i = 0; i < ND; i++)
        r->d[i] = (BYTE)p[i + ND - sc];
    if (p[2 * ND - sc] >= 5) {                  /* runden                */
        static struct num one;
        nzero(&one);
        one.d[ND - 1] = 1;
        uadd(r, r, &one);
    }
    r->neg = (BYTE)(a->neg ^ b->neg);
    if (iszero(r)) r->neg = 0;
}
static void ndiv(struct num *r, const struct num *a, const struct num *b)
{
    static struct num rem, q, bb;
    short i, k, top;
    if (iszero(b)) {
        err = 1;
        return;
    }
    /* q = a * 10^sc / b: Stelle fuer Stelle; rem laeuft mit */
    nzero(&rem);
    nzero(&q);
    ncopy(&bb, b);
    bb.neg = 0;
    for (i = 0; i < ND + sc; i++) {
        top = rem.d[0];                         /* faellt links heraus   */
        for (k = 0; k < ND - 1; k++)            /* rem = rem * 10 + Ziffer */
            rem.d[k] = rem.d[k + 1];
        rem.d[ND - 1] = (BYTE)(i < ND ? a->d[i] : 0);
        k = 0;
        while (top || ucmp(&rem, &bb) >= 0) {
            if (ucmp(&rem, &bb) < 0)
                top--;                          /* geborgt               */
            usub(&rem, &rem, &bb);
            k++;
        }
        if (i < sc) {
            if (k) err = 1;                     /* zu gross              */
        } else
            q.d[i - sc] = (BYTE)k;
    }
    q.neg = (BYTE)(a->neg ^ b->neg);
    if (iszero(&q)) q.neg = 0;
    ncopy(r, &q);
}

/* Text (Ziffern, ',' oder '.', '-' vorn) -> Zahl */
static void parse(struct num *a, const char *s)
{
    WORD i, k = 0, dot = 0xFFFF, n = 0;
    static char dg[ND + 4];
    nzero(a);
    if (*s == '-') { a->neg = 1; s++; }
    for (i = 0; s[i]; i++) {
        if (s[i] == ',' || s[i] == '.') { dot = n; continue; }
        if (n < ND) dg[n++] = s[i] - '0';
    }
    if (dot == 0xFFFF) dot = n;
    /* Ganzzahlteil an Stelle ND-SC-1 ausrichten */
    for (i = 0; i < n; i++) {
        short pos = (short)(ND - SC) - (short)dot + (short)i;
        if (pos >= 0 && pos < ND)
            a->d[pos] = dg[i];
        else if (pos < 0)
            err = 1;
    }
    (void)k;
    if (iszero(a)) a->neg = 0;
}

/* Zahl -> Text mit Komma und Punkten, Nullen hinten weg */
static void format(const struct num *a, char *o)
{
    short i, first = -1, last = ND - SC - 1, k = 0, g;
    for (i = 0; i < ND - SC; i++)
        if (a->d[i]) { first = i; break; }
    if (first < 0) first = ND - SC - 1;
    for (i = ND - 1; i >= ND - SC; i--)
        if (a->d[i]) { last = i; break; }
    if (a->neg) o[k++] = '-';
    for (i = first; i < ND - SC; i++) {
        g = (ND - SC) - i;                      /* Stellen bis zum Komma */
        if (i > first && g % 3 == 0)
            o[k++] = '.';
        o[k++] = (char)('0' + a->d[i]);
    }
    if (last >= ND - SC) {
        o[k++] = ',';
        for (i = ND - SC; i <= last; i++)
            o[k++] = (char)('0' + a->d[i]);
    }
    o[k] = 0;
}

static void npowf(struct num *r, const struct num *a, const struct num *b);
/* Potenz mit ganzzahligem Exponenten */
static void npow(struct num *r, const struct num *a, const struct num *b)
{
    static struct num x, y;
    WORD e = 0, i;
    BYTE kehr;
    for (i = ND - sc; i < ND; i++)              /* gebrochen: ueber ln   */
        if (b->d[i]) { npowf(r, a, b); return; }
    for (i = 0; i < ND - sc; i++) {
        if (e > 99) { err = 1; return; }
        e = e * 10 + b->d[i];
    }
    if (e > 999) { err = 1; return; }
    ncopy(&x, a);
    nzero(&y);
    y.d[ND - sc - 1] = 1;                       /* 1                     */
    kehr = b->neg;
    if (kehr && ucmp(a, &y) < 0) {              /* 0,1^-5 = 10^5: erst   */
        ndiv(&x, &y, a);                        /* der Kehrwert, sonst   */
        kehr = 0;                               /* bleiben keine Stellen */
    }
    while (e && !err) {                         /* Quadrieren und Multiplizieren */
        if (e & 1) nmul(&y, &y, &x);
        e >>= 1;
        if (e) nmul(&x, &x, &x);
    }
    if (kehr && !err) {
        nzero(&x);
        x.d[ND - sc - 1] = 1;
        ndiv(&y, &x, &y);
    }
    ncopy(r, &y);
}
/* Wurzel nach Heron: x = (x + a/x) / 2, bis nichts mehr aendert */
static void nsqrt(struct num *r, const struct num *a)
{
    static struct num x, t, h;
    WORD i;
    if (a->neg) { err = 1; return; }
    if (iszero(a)) { nzero(r); return; }
    nzero(&h);
    h.d[ND - sc] = 5;                           /* 0,5                   */
    ncopy(&x, a);
    if (ucmp(&x, &h) < 0) {                     /* kleine Zahlen: mit 1  */
        nzero(&x);
        x.d[ND - sc - 1] = 1;
    }
    for (i = 0; i < 200 && !err; i++) {
        ndiv(&t, a, &x);
        nadd(&t, &t, &x, 0);
        nmul(&t, &t, &h);
        if (!ucmp(&t, &x) || (i && ucmp(&t, &x) > 0))
            break;                              /* sonst nur noch Runden */
        ncopy(&x, &t);
    }
    ncopy(r, &x);
}

/* ---- Funktionen (Reihen mit 24 Stellen hinter dem Komma) ---------------- */
#define HI 24
static const char C_PI[]   = "3141592653589793238462643";
static const char C_LN10[] = "2302585092994045684017991";
static const char C_LN2[]  = "693147180559945309417232";

static void nstr(struct num *a, const char *s)  /* Ziffern rechtsbuendig */
{
    short n = 0, i;
    while (s[n]) n++;
    nzero(a);
    for (i = 0; i < n; i++)
        a->d[ND - n + i] = (BYTE)(s[i] - '0');
}
static void nint(struct num *a, WORD v)         /* kleine ganze Zahl     */
{
    short i = ND - sc - 1;
    nzero(a);
    for (; v; v /= 10)
        a->d[i--] = (BYTE)(v % 10);
}
/* k Stellen nach links (k < 0: nach rechts, gerundet) */
static void shift(struct num *a, short k)
{
    short i;
    BYTE up;
    if (k >= 0) {
        for (i = 0; i < ND; i++) {
            if (i < k && a->d[i]) err = 1;
            if (i >= k) a->d[i - k] = a->d[i];
        }
        for (i = k < ND ? ND - k : 0; i < ND; i++)
            a->d[i] = 0;
        return;
    }
    k = -k;
    up = k <= ND && a->d[ND - k] >= 5;
    for (i = ND - 1; i >= 0; i--)
        a->d[i] = i >= k ? a->d[i - k] : 0;
    if (up) {
        static struct num one;
        nzero(&one);
        one.d[ND - 1] = 1;
        uadd(a, a, &one);
    }
    if (iszero(a)) a->neg = 0;
}
static void hi_on(struct num *a)  { shift(a, HI - SC); sc = HI; }
static void hi_off(struct num *a) { shift(a, SC - HI); sc = SC; }
static void nsdiv(struct num *a, WORD n)        /* durch n < 6000        */
{
    WORD i, r = 0;
    for (i = 0; i < ND; i++) {
        r = r * 10 + a->d[i];
        a->d[i] = (BYTE)(r / n);
        r %= n;
    }
}
static void trunc(struct num *a)
{
    WORD i;
    for (i = ND - sc; i < ND; i++)
        a->d[i] = 0;
    if (iszero(a)) a->neg = 0;
}
static WORD to_word(const struct num *a)        /* ganzer Teil, bis 9999 */
{
    WORD v = 0, i;
    for (i = 0; i < (WORD)(ND - sc); i++) {
        if (v > 999) return 9999;
        v = v * 10 + a->d[i];
    }
    return v;
}
static int is_int(const struct num *a)
{
    WORD i;
    for (i = ND - sc; i < ND; i++)
        if (a->d[i]) return 0;
    return 1;
}

/* Reihen: t, dann t * x2 / ((n+1)(n+2)) ... mit wechselndem Vorzeichen */
static void sincos(struct num *r, const struct num *x, BYTE cosinus)
{
    static struct num x2, t, s;
    WORD n = cosinus ? 0 : 1;
    nmul(&x2, x, x);
    if (cosinus) nint(&t, 1);
    else ncopy(&t, x);
    ncopy(&s, &t);
    while (!iszero(&t)) {
        nmul(&t, &t, &x2);
        nsdiv(&t, (n + 1) * (n + 2));
        t.neg ^= 1;
        n += 2;
        nadd(&s, &s, &t, 0);
    }
    ncopy(r, &s);
}
/* y + y^3/3 + y^5/5 ... (alt: mit wechselndem Vorzeichen) = artanh, arctan */
static void atser(struct num *r, const struct num *y, BYTE alt)
{
    static struct num y2, p, t, s;
    WORD n = 1;
    nmul(&y2, y, y);
    ncopy(&p, y);
    ncopy(&s, y);
    for (;;) {
        nmul(&p, &p, &y2);
        n += 2;
        if (alt) p.neg ^= 1;
        ncopy(&t, &p);
        nsdiv(&t, n);
        if (iszero(&t)) break;
        nadd(&s, &s, &t, 0);
    }
    ncopy(r, &s);
}
/* a > 0 mit 12 Stellen -> ln a mit 24 Stellen */
static void ln_hi(struct num *r, const struct num *a)
{
    static struct num m, u, v, w;
    short f, k, two = 0;
    if (a->neg || iszero(a)) { err = 1; return; }
    ncopy(&m, a);
    for (f = 0; !m.d[f]; f++)
        ;
    k = (ND - SC - 1) - f;                      /* a = m * 10^k          */
    shift(&m, f - (ND - HI - 1));
    sc = HI;
    if (m.d[ND - HI - 2]) {                     /* aufgerundet: 10,0     */
        shift(&m, -1);
        k++;
    }
    while (m.d[ND - HI - 1] > 1 || (m.d[ND - HI - 1] == 1 && m.d[ND - HI] >= 5)) {
        nsdiv(&m, 2);
        two++;
    }
    nint(&w, 1);
    nadd(&u, &m, &w, 1);
    nadd(&v, &m, &w, 0);
    ndiv(&u, &u, &v);
    atser(&u, &u, 0);
    nadd(&u, &u, &u, 0);                        /* ln m = 2 artanh u     */
    nstr(&w, C_LN2);
    for (; two; two--)
        nadd(&u, &u, &w, 0);
    nstr(&w, C_LN10);
    for (; k > 0; k--)
        nadd(&u, &u, &w, 0);
    for (; k < 0; k++)
        nadd(&u, &u, &w, 1);
    ncopy(r, &u);
}
/* e^x * 10^k, 0 <= x < 2,31 mit 24 Stellen -> 12 Stellen */
static void exp_hi(struct num *r, const struct num *x, short k)
{
    static struct num y, t, s;
    WORD n;
    ncopy(&y, x);
    nsdiv(&y, 8);
    nint(&s, 1);
    ncopy(&t, &s);
    for (n = 1; !iszero(&t); n++) {
        nmul(&t, &t, &y);
        nsdiv(&t, n);
        nadd(&s, &s, &t, 0);
    }
    for (n = 0; n < 3; n++)
        nmul(&s, &s, &s);
    if (k > ND) err = 1;
    else if (k < -ND) nzero(&s);
    else shift(&s, k + SC - HI);
    sc = SC;
    ncopy(r, &s);
}
/* x mit 24 Stellen = k * m + Rest, 0 <= Rest < m; -> k */
static short split(struct num *x, const struct num *m)
{
    static struct num q, p;
    WORD k;
    BYTE neg = x->neg;
    x->neg = 0;
    ndiv(&q, x, m);
    trunc(&q);
    k = to_word(&q);
    nmul(&p, &q, m);
    nadd(x, x, &p, 1);
    if (neg && !iszero(x)) {
        nadd(x, m, x, 1);
        k++;
    }
    return neg ? -(short)k : (short)k;
}
static void nexp(struct num *r, const struct num *a, BYTE zehn)
{
    static struct num x, m;
    short k;
    ncopy(&x, a);
    hi_on(&x);
    if (zehn) nint(&m, 1);
    else nstr(&m, C_LN10);
    if (!err) {
        k = split(&x, &m);
        if (zehn) {
            nstr(&m, C_LN10);
            nmul(&x, &x, &m);
        }
        if (!err) exp_hi(r, &x, k);
    }
    sc = SC;
}
static void nln(struct num *r, const struct num *a, BYTE zehn)
{
    static struct num x, m;
    ln_hi(&x, a);
    if (!err) {
        if (zehn) {
            nstr(&m, C_LN10);
            ndiv(&x, &x, &m);
        }
        hi_off(&x);
        ncopy(r, &x);
    }
    sc = SC;
}
/* a^b = e^(b ln a) */
static void npowf(struct num *r, const struct num *a, const struct num *b)
{
    static struct num l, e;
    if (iszero(a) && !b->neg) { nzero(r); return; }
    ncopy(&e, b);
    ln_hi(&l, a);
    if (!err) {
        sc = SC;                                /* b hat 12 Stellen, das */
        nmul(&e, &e, &l);                       /* Ergebnis damit 24     */
        sc = HI;
        nstr(&l, C_LN10);
        if (!err) {
            short k = split(&e, &l);
            if (!err) exp_hi(r, &e, k);
        }
    }
    sc = SC;
}
static void ncbrt(struct num *r, const struct num *a)
{
    static struct num l, m;
    BYTE neg = a->neg;
    if (iszero(a)) return;
    ncopy(&m, a);
    m.neg = 0;
    ln_hi(&l, &m);
    nsdiv(&l, 3);
    nstr(&m, C_LN10);
    if (!err) {
        short k = split(&l, &m);
        exp_hi(r, &l, k);
        r->neg = neg;
    }
    sc = SC;
}
static void nfact(struct num *r, const struct num *a)
{
    static struct num p, f;
    WORD n = to_word(a), i;
    if (a->neg || !is_int(a) || n > 24) { err = 1; return; }
    nint(&p, 1);
    for (i = 2; i <= n; i++) {
        nint(&f, i);
        nmul(&p, &p, &f);
    }
    ncopy(r, &p);
}

static BYTE unit;                       /* 0 Grad, 1 Bogenmass, 2 Neugrad */
static void halfturn(struct num *m)     /* 180, pi, 200                  */
{
    if (unit == 1) nstr(m, C_PI);
    else nint(m, unit ? 200 : 180);
}
/* f = 's', 'o', 't' */
static void ntrig(struct num *r, const struct num *a, char f)
{
    static struct num x, q, m, s, c;
    BYTE neg = a->neg, k;
    ncopy(&x, a);
    x.neg = 0;
    hi_on(&x);
    halfturn(&m);
    nsdiv(&m, 2);                               /* Viertelkreis          */
    if (err) goto aus;
    ndiv(&q, &x, &m);
    trunc(&q);
    k = (BYTE)((q.d[ND - HI - 2] * 10 + q.d[ND - HI - 1]) & 3);
    nmul(&s, &q, &m);
    nadd(&x, &x, &s, 1);
    if (unit != 1) {                            /* Rest ins Bogenmass    */
        nstr(&q, C_PI);
        nmul(&x, &x, &q);
        nsdiv(&x, unit ? 200 : 180);
    }
    sincos(&s, &x, (BYTE)(k & 1));
    sincos(&c, &x, (BYTE)!(k & 1));
    if (k >= 2 && !iszero(&s)) s.neg ^= 1;
    if ((k == 1 || k == 2) && !iszero(&c)) c.neg ^= 1;
    if (neg && !iszero(&s)) s.neg ^= 1;
    if (f == 't') ndiv(&x, &s, &c);
    else ncopy(&x, f == 's' ? &s : &c);
    hi_off(&x);
    if (!err) ncopy(r, &x);
aus:
    sc = SC;
}
static void atan_hi(struct num *x)      /* x mit 24 Stellen, >= 0        */
{
    static struct num one, t;
    BYTE inv, i;
    nint(&one, 1);
    inv = ucmp(x, &one) > 0;
    if (inv) ndiv(x, &one, x);
    for (i = 0; i < 2; i++) {                   /* zweimal halber Winkel */
        nmul(&t, x, x);
        nadd(&t, &t, &one, 0);
        nsqrt(&t, &t);
        nadd(&t, &t, &one, 0);
        ndiv(x, x, &t);
    }
    atser(x, x, 1);
    nadd(x, x, x, 0);
    nadd(x, x, x, 0);
    if (inv) {
        nstr(&t, C_PI);
        nsdiv(&t, 2);
        nadd(x, &t, x, 1);
    }
}
static void narc(struct num *r, const struct num *a, char f)
{
    static struct num x, y, one;
    BYTE neg = a->neg;
    ncopy(&x, a);
    x.neg = 0;
    if (f == 't' && x.d[0] | x.d[1] | x.d[2] | x.d[3] | x.d[4] | x.d[5] | x.d[6] |
        x.d[7] | x.d[8] | x.d[9] | x.d[10] | x.d[11]) {
        nint(&x, 1);                            /* ab 10^12: 90 Grad     */
        ndiv(&x, &x, a);
        x.neg = 0;
        hi_on(&x);
        nstr(&y, C_PI);
        nsdiv(&y, 2);
        nadd(&x, &y, &x, 1);
    } else {
        hi_on(&x);
        nint(&one, 1);
        if (f != 't') {
            if (err || ucmp(&x, &one) > 0) { err = 1; goto aus; }
            if (!ucmp(&x, &one)) {
                nstr(&x, C_PI);
                nsdiv(&x, 2);
            } else {                            /* x / Wurzel(1 - x^2)   */
                nmul(&y, &x, &x);
                nadd(&y, &one, &y, 1);
                nsqrt(&y, &y);
                ndiv(&x, &x, &y);
                if (!err) atan_hi(&x);
            }
        } else
            atan_hi(&x);
    }
    if (neg && !iszero(&x)) x.neg = 1;
    if (f == 'o') {                             /* arccos = pi/2 - arcsin */
        nstr(&y, C_PI);
        nsdiv(&y, 2);
        nadd(&x, &y, &x, 1);
    }
    if (unit != 1) {
        halfturn(&y);
        nmul(&x, &x, &y);
        nstr(&y, C_PI);
        ndiv(&x, &x, &y);
    }
    hi_off(&x);
    if (!err) ncopy(r, &x);
aus:
    sc = SC;
}
static void nmod(struct num *a, const struct num *b)
{
    static struct num q;
    ndiv(&q, a, b);
    if (err) return;
    trunc(&q);
    nmul(&q, &q, b);
    nadd(a, a, &q, 1);
}

/* ---- Zahlensysteme: 32 Bit ohne Vorzeichen ------------------------------ */
static BYTE base = 10;
static DWORD to_bits(const struct num *a)
{
    DWORD v = 0, w;
    WORD i;
    for (i = 0; i < ND - SC; i++) {
        if (v > 0x19999999UL) { err = 1; return 0; }
        w = (v << 3) + (v << 1);                /* * 10                  */
        v = w + a->d[i];
        if (v < w) { err = 1; return 0; }
    }
    return a->neg ? (DWORD)-(long)v : v;
}
static void from_bits(struct num *a, DWORD v)
{
    static struct num one;
    BYTE i;
    nint(&one, 1);
    nzero(a);
    for (i = 0; i < 32; i++) {
        uadd(a, a, a);
        if (v & 0x80000000UL) uadd(a, a, &one);
        v <<= 1;
    }
}
static BYTE bshift(void) { return (BYTE)(base == 16 ? 4 : base == 8 ? 3 : 1); }
static void fmt_bits(const struct num *a, char *o)
{
    DWORD v = to_bits(a);
    BYTE sh = bshift(), k = 0, n = (BYTE)((32 + sh - 1) / sh), i, d, an = 0;
    for (i = n; i > 0; i--) {
        d = (BYTE)((WORD)(v >> ((i - 1) * sh)) & (base - 1));
        if (d || an || i == 1) {
            if (an && base == 2 && !(i & 3)) o[k++] = ' ';
            o[k++] = (char)(d < 10 ? '0' + d : 'A' - 10 + d);
            an = 1;
        }
    }
    o[k] = 0;
}
static void bitop(char o, struct num *a, const struct num *b)
{
    DWORD x = to_bits(a), y = to_bits(b);
    if (err) return;
    if (o == '&') x &= y;
    else if (o == '|') x |= y;
    else if (o == 'X') x ^= y;
    else if (o == '<') x = y > 31 ? 0 : x << (BYTE)y;
    else x = y > 31 ? 0 : x >> (BYTE)y;
    from_bits(a, x);
}

/* ---- Rechenwerk mit Vorrang (Stapel fuer Werte und Operatoren) ---------- */
#define NST 24
static struct num vst[NST], mem;
static char ost[NST];
static short nv, no;
static BYTE have = 1;                   /* cur ist ein fertiger Operand  */
static BYTE prec_on = 1;                /* Punkt vor Strich              */
static BYTE memset_;                    /* Speicher belegt               */
static HWND hmem;
static HMENU hview;
static BYTE sci, inv;                   /* Ansicht, Umkehrfunktion       */

static short prec(char o)
{
    if (!prec_on)
        return 1;                       /* Schritt fuer Schritt          */
    switch (o) {
    case '^': return 6;
    case '*': case '/': case 'M': return 5;
    case '+': case '-': return 4;
    case '<': case '>': return 3;
    case '&': return 2;
    }
    return 1;                           /* Or, Xor                       */
}
static void apply(char o, struct num *a, const struct num *b)
{
    if (o == '+') nadd(a, a, b, 0);
    else if (o == '-') nadd(a, a, b, 1);
    else if (o == '*') nmul(a, a, b);
    else if (o == '/') ndiv(a, a, b);
    else if (o == '^') npow(a, a, b);
    else if (o == 'M') nmod(a, b);
    else bitop(o, a, b);
    if (base != 10 && !err)
        trunc(a);                       /* Hex, Oct, Bin: ganze Zahlen   */
}
/* zusammenfassen, solange oben ein Operator mit Vorrang >= p steht
   (p = 0: alles bis zur Klammer) */
static void reduce(short p, char nw)
{
    while (no && ost[no - 1] != '(' && nv >= 2 && !err) {
        char o = ost[no - 1];
        short q = prec(o);
        if (q < p || (q == p && o == '^' && nw == '^'))
            break;
        no--;
        nv--;
        apply(o, &vst[nv - 1], &vst[nv]);
    }
}
static void push_cur(void)
{
    if (nv >= NST) { err = 1; return; }
    ncopy(&vst[nv++], &cur);
}
static void clear_all(void)
{
    nzero(&acc); nzero(&cur); nv = no = 0; op = 0; err = 0; fresh = 1; have = 1;
    entry[0] = 0;
}

/* ---- Bedienung ----------------------------------------------------------- */
static void show(void)
{
    static char t[60];
    if (base != 10 && !err) {                   /* nur ganze Zahlen      */
        trunc(&cur);
        from_bits(&cur, to_bits(&cur));
    }
    if (err) {
        GuiSetWindowText(hdisp, "Fehler  ");
        return;
    }
    if (base != 10)
        fmt_bits(&cur, t);
    else if (entry[0] && !fresh) {
        WORD i, k = 0;
        for (i = 0; entry[i]; i++)
            t[k++] = entry[i] == '.' ? ',' : entry[i];
        t[k] = 0;
    } else
        format(&cur, t);
    {
        WORD n = 0;
        while (t[n]) n++;
        t[n] = ' '; t[n + 1] = ' '; t[n + 2] = 0;
    }
    GuiSetWindowText(hdisp, t);
    if (hmem)
        GuiShowWindow(hmem, memset_ ? SW_SHOW : SW_HIDE);
}

static void binop(char c)
{
    if (!have) {                                /* zwei Operatoren: ersetzen */
        if (no && nv && ost[no - 1] != '(') {
            no--;                               /* neu einordnen: 3-4*+5 */
            ncopy(&cur, &vst[--nv]);
        } else if (c == '-')
            nzero(&cur);                        /* (-5                   */
        else
            return;
    }
    push_cur();
    have = 0;
    reduce(prec(c), c);
    if (no >= NST) { err = 1; return; }
    ost[no++] = c;
    if (nv)
        ncopy(&cur, &vst[nv - 1]);              /* Zwischenergebnis zeigen */
    fresh = 1;
}

static void npow3(void)
{
    static struct num t;
    ncopy(&t, &cur);
    nmul(&cur, &cur, &cur);
    if (!err) nmul(&cur, &cur, &t);
}

#define ID_INV  180                     /* Ankreuzfeld Umkehrfunktion    */

static void key(char c)
{
    WORD n = 0;
    while (entry[n]) n++;
    if (err && c != 'C' && c != 'E')
        return;
    if (base != 10 && ((c >= '0' && c <= '9') || (c >= 1 && c <= 6))) {
        BYTE d = (BYTE)(c <= 6 ? 9 + c : c - '0');
        DWORD v;
        if (d >= base) return;
        if (fresh) { nzero(&cur); entry[0] = 0; fresh = 0; }
        v = to_bits(&cur);
        if (!(v >> (32 - bshift())))            /* passt noch eine Stelle */
            from_bits(&cur, (v << bshift()) | d);
        have = 1;
    } else if (c >= 1 && c <= 6) {
        return;                                 /* A-F nur in Hex        */
    } else if ((c >= '0' && c <= '9') || ((c == ',' || c == '.') && base == 10)) {
        if (fresh) { n = 0; entry[0] = 0; fresh = 0; }
        if (c == '.') c = ',';
        if (c == ',') {
            WORD i;
            for (i = 0; i < n; i++)
                if (entry[i] == ',') return;
            if (!n) entry[n++] = '0';
        }
        if (n < 20) {
            if (n == 1 && entry[0] == '0' && c != ',') n = 0;
            entry[n++] = c;
            entry[n] = 0;
        }
        parse(&cur, entry);
        have = 1;
    } else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^' ||
               c == 'M' || c == '&' || c == '|' || c == 'X' || c == '<' || c == '>') {
        binop(c);
    } else if (c == '(') {
        if (no >= NST) { err = 1; show(); return; }
        ost[no++] = '(';
        have = 0;
        nzero(&cur);
        fresh = 1;
    } else if (c == ')') {
        short k, open = 0;
        for (k = 0; k < no; k++)
            if (ost[k] == '(') open = 1;
        if (!open)
            return;
        push_cur();                             /* letzter Operand       */
        reduce(0, 0);
        if (no && ost[no - 1] == '(')
            no--;
        ncopy(&cur, &vst[--nv]);
        have = 1;
        fresh = 1;
    } else if (c == '=') {
        if (have || !nv)
            push_cur();
        else if (no && ost[no - 1] != '(')       /* 3 + = : Operator weg   */
            no--;
        while (no && !err) {
            reduce(0, 0);
            if (no)                             /* '(' oder Operator ohne    */
                no--;                           /* zweite Zahl: 3 + ( =      */
        }
        if (nv)
            ncopy(&cur, &vst[0]);
        nv = no = 0;
        have = 1;
        fresh = 1;
    } else if (c == 'C') {                      /* alles                */
        clear_all();
    } else if (c == 'E') {                      /* Eingabe              */
        nzero(&cur); entry[0] = 0; fresh = 1; have = 1; err = 0;
    } else if (c == 'B') {                      /* Ruecktaste           */
        if (base != 10) {
            if (!fresh) from_bits(&cur, to_bits(&cur) >> bshift());
        } else if (!fresh && n) {
            entry[n - 1] = 0;
            parse(&cur, entry);
        }
    } else if (c == 'N') {                      /* Vorzeichen           */
        if (!iszero(&cur)) cur.neg ^= 1;
        if (!fresh && base == 10) {
            if (entry[0] == '-') {
                WORD i;
                for (i = 0; entry[i]; i++) entry[i] = entry[i + 1];
            } else if (n < 21) {
                WORD i;
                for (i = n + 1; i > 0; i--) entry[i] = entry[i - 1];
                entry[0] = '-';
            }
        }
        have = 1;
    } else if (c == 'Q' || c == 'R' || c == '%') {  /* Wurzel, 1/x, Prozent */
        static struct num t;
        if (c == 'Q')
            nsqrt(&cur, &cur);
        else if (c == 'R') {
            nzero(&t);
            t.d[ND - SC - 1] = 1;
            ndiv(&cur, &t, &cur);
        } else {                                /* a + b %: b % von a    */
            nzero(&t);
            t.d[ND - SC - 3] = 1;               /* 100                   */
            if (nv && no && (ost[no - 1] == '+' || ost[no - 1] == '-'))
                nmul(&cur, &cur, &vst[nv - 1]);
            ndiv(&cur, &cur, &t);
        }
        have = 1;
        fresh = 1;
    } else if (c == 's' || c == 'o' || c == 't' || c == 'n' || c == 'g' || c == 'e' ||
               c == 'z' || c == '!' || c == 'q' || c == 'u' || c == 'w' || c == 'i' ||
               c == 'P' || c == '~') {          /* wissenschaftlich      */
        GuiSetCursor(GuiLoadCursor(IDC_WAIT));
        switch (c) {
        case 's': case 'o': case 't':
            if (inv) narc(&cur, &cur, c);
            else ntrig(&cur, &cur, c);
            inv = 0;
            GuiSendMessage(GuiGetDlgItem(hmain, ID_INV), BM_SETCHECK, 0, 0);
            break;
        case 'n': nln(&cur, &cur, 0); break;
        case 'g': nln(&cur, &cur, 1); break;
        case 'e': nexp(&cur, &cur, 0); break;
        case 'z': nexp(&cur, &cur, 1); break;
        case '!': nfact(&cur, &cur); break;
        case 'q': nmul(&cur, &cur, &cur); break;
        case 'u': npow3(); break;
        case 'w': ncbrt(&cur, &cur); break;
        case 'i': trunc(&cur); break;
        case 'P': nstr(&cur, C_PI); shift(&cur, SC - HI); break;
        case '~':
            trunc(&cur);
            from_bits(&cur, ~to_bits(&cur));
            break;
        }
        GuiSetCursor(GuiLoadCursor(IDC_ARROW));
        have = 1;
        fresh = 1;
    } else if (c == 'l') { nzero(&mem); memset_ = 0; }          /* MC */
    else if (c == 'r') { ncopy(&cur, &mem); have = 1; fresh = 1; } /* MR */
    else if (c == 'm') { ncopy(&mem, &cur); memset_ = !iszero(&mem); fresh = 1; } /* MS */
    else if (c == 'p') { nadd(&mem, &mem, &cur, 0); memset_ = !iszero(&mem); fresh = 1; } /* M+ */
    show();
}

/* Tasten wie im Windows-Rechner (nach Zeilen, 5 Spalten) */
#define NB 30
static const char *lab[NB] = {
    "C", "CE", "\xAB", "sqrt", "%",
    "MC", "7", "8", "9", "/",
    "MR", "4", "5", "6", "*",
    "MS", "1", "2", "3", "-",
    "M+", "0", "\xB1", ",", "+",
    "(", ")", "x^y", "1/x", "=" };
static const char codes[NB] = {
    'C', 'E', 'B', 'Q', '%',
    'l', '7', '8', '9', '/',
    'r', '4', '5', '6', '*',
    'm', '1', '2', '3', '-',
    'p', '0', 'N', ',', '+',
    '(', ')', '^', 'R', '=' };

/* linker Block der wissenschaftlichen Ansicht */
#define NS 30
static const char *slab[NS] = {
    "sin", "cos", "tan", "Pi", "n!",
    "ln", "e^x", "log", "10^x", "Int",
    "x\xB2", "x\xB3", "cbrt", "Mod", "Not",
    "And", "Or", "Xor", "Lsh", "Rsh",
    "A", "B", "C", "D", "E",
    "F", 0, 0, 0, 0 };
static const char scodes[NS] = {
    's', 'o', 't', 'P', '!',
    'n', 'e', 'g', 'z', 'i',
    'q', 'u', 'w', 'M', '~',
    '&', '|', 'X', '<', '>',
    1, 2, 3, 4, 5,
    6 };
static const char *rlab[7] = { "Hex", "Dez", "Okt", "Bin", "Grad", "Bogenma\xDF", "Neugrad" };
static const short rx[7] = { 0, 50, 100, 150, 204, 262, 348 };
static const short rw[7] = { 48, 48, 48, 48, 56, 84, 80 };
static const BYTE bases[4] = { 16, 10, 8, 2 };
#define ID_SCI  140                     /* Knoepfe links                 */
#define ID_RAD  170                     /* Zahlensystem, Winkelmass      */
#define ID_STD  205
#define ID_WISS 206
#define SCIW    254                     /* Breite des linken Blocks      */
#define ID_KOPIEREN 200
#define ID_EINFUEGEN 201
#define ID_VORRANG 202
#define ID_INFO 203
#define ID_ENDE 204

static void set_radio(void)
{
    WORD i;
    for (i = 0; i < 7; i++)
        GuiSendMessage(GuiGetDlgItem(hmain, ID_RAD + i), BM_SETCHECK,
                       i < 4 ? bases[i] == base : i - 4 == unit, 0);
}
static void set_enable(void)            /* nur, was das Zahlensystem kennt */
{
    WORD i;
    for (i = 0; i < 10; i++)
        GuiEnableWindow(GuiGetDlgItem(hmain, 100 + (i ? 16 - (i - 1) / 3 * 5 + (i - 1) % 3 : 21)),
                        i < base);
    GuiEnableWindow(GuiGetDlgItem(hmain, 100 + 23), base == 10);
    for (i = 0; i < 6; i++)
        GuiEnableWindow(GuiGetDlgItem(hmain, ID_SCI + 20 + i), base == 16);
}
static void set_base(BYTE b)
{
    if (!err) {
        if (b != 10) {
            trunc(&cur);
            from_bits(&cur, to_bits(&cur));
        }
    }
    base = b;
    fresh = 1;
    entry[0] = 0;
    set_radio();
    set_enable();
    show();
}
static void set_view(BYTE s)            /* Fenster umbauen               */
{
    RECT r;
    short i, x = s ? 8 + SCIW : 8, dy = s ? 28 : 0;
    if (!s && base != 10) set_base(10);
    sci = s;
    GuiGetWindowRect(hmain, &r);
    if (s && r.left + 270 + SCIW > GuiGetSystemMetrics(SM_CXSCREEN))
        r.left = GuiGetSystemMetrics(SM_CXSCREEN) - 270 - SCIW;
    GuiMoveWindow(hmain, r.left < 0 ? 0 : r.left, r.top, s ? 270 + SCIW : 270, 304 + dy, 1);
    GuiMoveWindow(hdisp, 8, 8, s ? 246 + SCIW : 246, 22, 1);
    GuiMoveWindow(hmem, s ? 480 : 8, 34, 24, 16, 1);
    for (i = 0; i < NB; i++)
        GuiMoveWindow(GuiGetDlgItem(hmain, 100 + i), x + (i % 5) * 50, 54 + dy + (i / 5) * 32,
                      46, 28, 1);
    for (i = 0; i < NS; i++)
        if (slab[i])
            GuiShowWindow(GuiGetDlgItem(hmain, ID_SCI + i), s ? SW_SHOW : SW_HIDE);
    for (i = 0; i < 7; i++)
        GuiShowWindow(GuiGetDlgItem(hmain, ID_RAD + i), s ? SW_SHOW : SW_HIDE);
    GuiShowWindow(GuiGetDlgItem(hmain, ID_INV), s ? SW_SHOW : SW_HIDE);
    GuiCheckMenuItem(hview, ID_STD, s ? MF_UNCHECKED : MF_CHECKED);
    GuiCheckMenuItem(hview, ID_WISS, s ? MF_CHECKED : MF_UNCHECKED);
    show();
}

static void copy_disp(void)
{
    static char t[60];
    WORD n = 0;
    if (err) return;
    if (base == 10) format(&cur, t);
    else fmt_bits(&cur, t);
    while (t[n]) n++;
    DosClipPut(0, t, n);
}
static void paste(void)
{
    static char t[200];
    WORD n = DosClipGet(0, t, sizeof(t) - 1), i, first = 1;
    BYTE neg = 0;                               /* Vorzeichen steht aus  */
    if (FAPI_FAILED(n)) return;
    if (n > sizeof(t) - 1) n = sizeof(t) - 1;
    for (i = 0; i < n; i++) {                   /* Zeichen wie getippt   */
        char c = t[i];
        if (c == '.' || c == ' ') continue;     /* Tausenderpunkte       */
        if (c == '-' && i + 1 < n && ((t[i + 1] >= '0' && t[i + 1] <= '9') || t[i + 1] == ',') &&
            (!have || (first && fresh && !nv))) {
            neg = 1;                            /* -5 statt "minus 5"    */
            first = 0;
            continue;
        }
        first = 0;
        if (neg && (c < '0' || c > '9') && c != ',') {
            key('N');
            neg = 0;
        }
        if (c == '\r' || c == '\n') { key('='); continue; }
        if (base == 16 && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            { key((char)((c & 15))); continue; }
        if ((c >= '0' && c <= '9') || c == ',' || c == '+' || c == '-' ||
            c == '*' || c == '/' || c == '^' || c == '(' || c == ')' || c == '=' || c == '%')
            key(c);
    }
    if (neg) key('N');
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    switch (m) {
    case WM_CREATE:
        hdisp = GuiCreateWindow(0, "STATIC", "0  ", WS_CHILD | WS_VISIBLE | WS_BORDER | SS_RIGHT,
                                8, 8, 246, 22, h, 1, 0);
        hmem = GuiCreateWindow(0, "STATIC", "M", WS_CHILD | SS_CENTER,
                               8, 34, 24, 16, h, 2, 0);
        for (i = 0; i < NB; i++)
            GuiCreateChild("BUTTON", lab[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                           8 + (i % 5) * 50, 54 + (i / 5) * 32, 46, 28, h, 100 + i);
        for (i = 0; i < NS; i++)
            if (slab[i])
                GuiCreateChild("BUTTON", slab[i], WS_CHILD | BS_PUSHBUTTON,
                               8 + (i % 5) * 50, 82 + (i / 5) * 32, 46, 28, h, ID_SCI + i);
        for (i = 0; i < 7; i++)
            GuiCreateChild("BUTTON", rlab[i], WS_CHILD | BS_RADIOBUTTON,
                           8 + rx[i], 36, rw[i], 18, h, ID_RAD + i);
        GuiCreateChild("BUTTON", "Umkehrung (arcsin ...)", WS_CHILD | BS_AUTOCHECKBOX,
                       8, 58, 240, 18, h, ID_INV);
        return 0;
    case WM_CONTEXTMENU:
        GuiContextMenu(h, 0, lp);
        return 0;
    case WM_COMMAND:
        if (wp >= 100 && wp < 100 + NB) {
            key(codes[wp - 100]);
            GuiSetFocus(h);                     /* Tasten wieder zum Fenster */
        } else if (wp >= ID_SCI && wp < ID_SCI + NS) {
            key(scodes[wp - ID_SCI]);
            GuiSetFocus(h);
        } else if (wp >= ID_RAD && wp < ID_RAD + 7) {
            if (wp < ID_RAD + 4) set_base(bases[wp - ID_RAD]);
            else {
                unit = (BYTE)(wp - ID_RAD - 4);
                set_radio();
            }
            GuiSetFocus(h);
        } else if (wp == ID_INV) {
            inv = (BYTE)GuiSendMessage(GuiGetDlgItem(h, ID_INV), BM_GETCHECK, 0, 0);
            GuiSetFocus(h);
        } else if (wp == ID_STD || wp == ID_WISS) {
            if (sci != (wp == ID_WISS)) set_view((BYTE)(wp == ID_WISS));
            GuiWriteProfile("WIN.INI", "Calc", "View", sci ? "1" : "0");
        } else if (wp == ID_KOPIEREN) copy_disp();
        else if (wp == ID_EINFUEGEN) paste();
        else if (wp == ID_VORRANG) {
            prec_on = !prec_on;
            GuiCheckMenuItem(hview, ID_VORRANG, prec_on ? MF_CHECKED : MF_UNCHECKED);
            key('C');
        } else if (wp == ID_ENDE) GuiDestroyWindow(h);
        else if (wp == ID_INFO)
            GuiMessageBox(h, "Rechner - Taschenrechner der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Punkt vor Strich und Klammern (Ansicht),\n"
                          "36 Stellen, davon 12 hinter dem Komma.\n\n"
                          "Tasten: + - * / ^ ( ) = Eingabe Esc Entf\n"
                          "% Prozent, @ Wurzel, R 1/x, F9 Vorzeichen,\n"
                          "Strg+L/R/M/P Speicher l\xF6schen/abrufen/\n"
                          "speichern/addieren.\n\n"
                          "Wissenschaftlich: S O T sin cos tan, I Umkehrung,\n"
                          "N ln, L log, P Pi, M Rest, F5-F8 Hex Dez Okt Bin.", "Info", MB_OK | MB_ICONINFORMATION);
        return 0;
    case WM_CHAR:
        if (GuiGetKeyState(VK_CONTROL) < 0)     /* Strg+Taste: KEYDOWN   */
            return 0;
        if (wp == '\r') key('=');
        else if (wp == 8) key('B');
        else if (wp == 27) key('C');
        else if (wp == '@') key('Q');
        else if (base == 16 && ((wp >= 'a' && wp <= 'f') || (wp >= 'A' && wp <= 'F')))
            key((char)(wp & 15));
        else if (wp == 'r' || wp == 'R') key('R');
        else if ((wp >= '0' && wp <= '9') || wp == ',' || wp == '.' || wp == '+' || wp == '-' ||
                 wp == '*' || wp == '/' || wp == '^' || wp == '(' || wp == ')' || wp == '=' ||
                 wp == '%')
            key((char)wp);
        else if (sci) {                         /* wie der Windows-Rechner */
            if (wp >= 'A' && wp <= 'Z') wp += 32;
            if (wp == 's' || wp == 'o' || wp == 't' || wp == 'n' || wp == '!' || wp == '&' ||
                wp == '|' || wp == '<' || wp == '>' || wp == '~')
                key((char)wp);
            else if (wp == 'l') key('g');
            else if (wp == 'p') key('P');
            else if (wp == 'm') key('M');
            else if (wp == ';') key('i');
            else if (wp == '#') key('u');
            else if (wp == 'i')
                {
                inv ^= 1;
                GuiSendMessage(GuiGetDlgItem(h, ID_INV), BM_SETCHECK, inv, 0);
            }
        }
        return 0;
    case WM_CTLCOLOR:                           /* Knoepfe mit Text: grau */
        if (HIWORD(lp) == CTLCOLOR_BTN) {
            GuiSetBkColor(wp, RGB(192, 192, 192));
            return GuiGetStockObject(LTGRAY_BRUSH);
        }
        break;
    case WM_KEYDOWN:
        if (wp == VK_DELETE) key('E');
        else if (wp == 0x78) key('N');          /* F9                    */
        else if (sci && wp >= 0x74 && wp <= 0x77)       /* F5-F8 wie Windows */
            set_base(bases[wp - 0x74]);
        else if (GuiGetKeyState(VK_CONTROL) < 0) {
            if (wp == 'L') key('l');
            else if (wp == 'R') key('r');
            else if (wp == 'M') key('m');
            else if (wp == 'P') key('p');
            else if (wp == 'C') copy_disp();
            else if (wp == 'V') paste();
        }
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m3;
    if (!GuiInit("RECHNER")) {
        puts("RECHNER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Rechner\0\0\0", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_KOPIEREN, "&Kopieren\tStrg+C");
    GuiAppendMenu(m1, MF_STRING, ID_EINFUEGEN, "&Einf\xFCgen\tStrg+V");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    hview = GuiCreatePopupMenu();
    GuiAppendMenu(hview, MF_STRING, ID_STD, "&Standard");
    GuiAppendMenu(hview, MF_STRING, ID_WISS, "&Wissenschaftlich");
    GuiAppendMenu(hview, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(hview, MF_STRING | MF_CHECKED, ID_VORRANG, "&Punkt vor Strich");
    m3 = GuiCreatePopupMenu();
    GuiHelpMenu(m3, HLP_CALC, 1);
    GuiAppendMenu(m3, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m3, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Bearbeiten");
    GuiAppendMenu(mb, MF_POPUP, hview, "&Ansicht");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Hilfe");
    hmain = GuiCreateWindow(0, "Rechner\0\0\0", "Rechner\0\0\0", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 190, 40, 270, 304, 0, mb, 0);
    set_radio();
    set_enable();
    set_view((BYTE)(GuiGetProfileInt("WIN.INI", "Calc", "View", 0) == 1));
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
