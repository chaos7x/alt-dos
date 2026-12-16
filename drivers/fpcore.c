/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Rechenkern des x87-Emulators (EMU387.SYS, docs/OPTIMIERUNG.md D3).
 *
 * Bildet den 387 nach: 80-Bit-Register als Stapel, Rundung nach RC und
 * PC, die sechs Ausnahmen mit Masken, Stapelfehler, Ausnahmen beim Laden
 * und Speichern, Umgebung und Zustand in allen vier Formen (Real/Protected
 * Mode, 16/32 Bit). Eigener Code; Verhalten aus den Intel-Handbuechern
 * (387 Programmer's Reference, SDM Bd. 1 Kap. 8 und Bd. 2) und in
 * Zweifelsfaellen am echten x87 gemessen: tools/fptest.c rechnet jede
 * Operation auf dem Wirt mit dem Emulator und mit dem x87 und vergleicht
 * Ergebnis, Statuswort und C1 Bit fuer Bit.
 *
 * Der Kern hat keinen eigenen Zustand ausser struct fctx (der Treiber
 * holt den Zustand des Tasks aus TD_FPU hinein und legt ihn zurueck).
 * Alle Zwischenwerte liegen in fctx, nicht auf dem Stapel - im Treiber
 * ist SS != DS (-zu), Zeiger auf lokale Variablen waeren falsch.
 *
 * Darstellung beim Rechnen (un): Mantisse 96 Bit in m[0..5] (m[5] oben,
 * fuehrende 1 in Bit 95), Wert = m * 2^(e-95); die unteren 32 Bit sind
 * Schutzbits, Bit 0 sammelt alles darunter (Sticky). 16-Bit-Code ohne
 * 32-Bit-Multiplikation/-Division (keine Watcom-Hilfsroutinen): Wort mal
 * Wort ueber mul16, Division bitweise.
 */

#include "fpcore.h"

/* Unterlauf: der x87 stellt "winzig" nach dem Runden fest (gemessen: ein
   Denormal, das auf 2^-16382 aufrundet, meldet kein UE) */
#define FX_TINY_AFTER

#ifdef __WATCOMC__
u32 mul16(u16 a, u16 b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] __modify [__ax __dx];
/* (hi:lo) / d mit hi < d -> Rest << 16 | Quotient */
u32 div32(u16 hi, u16 lo, u16 d);
#pragma aux div32 = "div cx" __parm [__dx] [__ax] [__cx] __value [__dx __ax] __modify [__ax __dx];
#else
#define mul16(a, b) ((u32)(a) * (u32)(b))
static u32 div32(u16 hi, u16 lo, u16 d)
{
    u32 v = ((u32)hi << 16) | lo;
    return ((v % d) << 16) | (v / d);
}
#endif

#define CW_PC(f)  (((f)->cw >> 8) & 3)
#define CW_RC(f)  (((f)->cw >> 10) & 3)
#define TOP(f)    (((f)->sw >> 11) & 7)
#define PH(f, i)  ((TOP(f) + (i)) & 7)

/* ---- Wortreihen (wenigstes Wort zuerst) --------------------------------- */

static int mz(const u16 *m, int n)              /* alles 0?                 */
{
    while (n--)
        if (m[n])
            return 0;
    return 1;
}

static void mcpy(u16 *d, const u16 *s, int n)
{
    while (n--)
        *d++ = *s++;
}

static void mclr(u16 *d, int n)
{
    while (n--)
        *d++ = 0;
}

/* Strukturen kopieren (keine Struct-Zuweisungen, CLAUDE.md) */
#define ucp(d, s) mcpy((u16 *)(d), (const u16 *)(s), sizeof(un) / 2)
#define xcp(d, s) mcpy((u16 *)(d), (const u16 *)(s), 5)

/* nach rechts, herausfallende Bits nach Bit 0 (Sticky) */
static void shr_jam(u16 *m, int n, unsigned sh)
{
    u16 st = 0;
    int i, ws = sh >> 4;
    unsigned bs = sh & 15;
    if (!sh)
        return;
    if (ws >= n) {
        for (i = 0; i < n; i++) {
            st |= m[i];
            m[i] = 0;
        }
        m[0] = st != 0;
        return;
    }
    for (i = 0; i < ws; i++)
        st |= m[i];
    for (i = 0; i < n - ws; i++)
        m[i] = m[i + ws];
    for (; i < n; i++)
        m[i] = 0;
    if (bs) {
        st |= m[0] & ((1u << bs) - 1);
        for (i = 0; i < n - 1; i++)
            m[i] = (m[i] >> bs) | (u16)(m[i + 1] << (16 - bs));
        m[n - 1] >>= bs;
    }
    if (st)
        m[0] |= 1;
}

static void shl(u16 *m, int n, unsigned sh)
{
    int i, ws = sh >> 4;
    unsigned bs = sh & 15;
    if (ws >= n) {
        mclr(m, n);
        return;
    }
    if (ws) {
        for (i = n - 1; i >= ws; i--)
            m[i] = m[i - ws];
        for (; i >= 0; i--)
            m[i] = 0;
    }
    if (bs) {
        for (i = n - 1; i > 0; i--)
            m[i] = (u16)(m[i] << bs) | (m[i - 1] >> (16 - bs));
        m[0] <<= bs;
    }
}

static int mcmp(const u16 *a, const u16 *b, int n)
{
    while (n--)
        if (a[n] != b[n])
            return a[n] > b[n] ? 1 : -1;
    return 0;
}

static u16 madd(u16 *a, const u16 *b, int n)    /* a += b, Uebertrag      */
{
    u32 t;
    u16 c = 0;
    int i;
    for (i = 0; i < n; i++) {
        t = (u32)a[i] + b[i] + c;
        a[i] = (u16)t;
        c = (u16)(t >> 16);
    }
    return c;
}

static u16 msub(u16 *a, const u16 *b, int n)    /* a -= b, Borgen          */
{
    u32 t;
    u16 c = 0;
    int i;
    for (i = 0; i < n; i++) {
        t = (u32)a[i] - b[i] - c;
        a[i] = (u16)t;
        c = (u16)((t >> 16) & 1);
    }
    return c;
}

/* ---- Auspacken, Normalisieren, Runden, Einpacken ------------------------ */

static void un_nan(un *u, int s)                /* Indefinite             */
{
    mclr(u->m, 6);
    u->m[5] = 0xC000;
    u->e = 0;
    u->s = (u8)s;
    u->c = C_NAN;
}

/* auf fuehrende 1 in Bit 95; 0 -> C_ZERO */
static void norm(un *u)
{
    int w;
    unsigned b;
    u16 t;
    for (w = 5; w >= 0 && !u->m[w]; w--)
        ;
    if (w < 0) {
        u->c = C_ZERO;
        return;
    }
    u->c = C_NORM;
    if (w < 5) {
        shl(u->m, 6, (unsigned)(5 - w) << 4);
        u->e -= (s32)((5 - w) << 4);
    }
    for (b = 0, t = u->m[5]; !(t & 0x8000); t <<= 1)
        b++;
    if (b) {
        shl(u->m, 6, b);
        u->e -= b;
    }
}

/* 80-Bit-Wert -> un; Rueckgabe 1 bei Denormal (auch Pseudo-Denormal) */
int fx_unpack(const fx80 *x, un *u)
{
    u16 ex = x->w[4] & 0x7FFF;
    u->s = (u8)(x->w[4] >> 15);
    u->m[0] = u->m[1] = 0;
    mcpy(u->m + 2, x->w, 4);
    u->e = 0;
    if (ex == 0x7FFF) {
        if (!(u->m[5] & 0x8000))
            u->c = C_BAD;                       /* Pseudo-Unendlich/-NaN  */
        else if (u->m[5] == 0x8000 && mz(u->m, 5))
            u->c = C_INF;
        else
            u->c = C_NAN;
        return 0;
    }
    if (ex == 0) {
        if (mz(u->m, 6)) {
            u->c = C_ZERO;
            return 0;
        }
        u->e = -16382;
        norm(u);
        return 1;
    }
    u->e = (s32)ex - 16383;
    u->c = (u->m[5] & 0x8000) ? C_NORM : C_BAD; /* Unnormale: ungueltig    */
    return 0;
}

void fx_pack(const un *u, fx80 *x)
{
    u16 s = (u16)u->s << 15;
    switch (u->c) {
    case C_ZERO:
        mclr(x->w, 4);
        x->w[4] = s;
        break;
    case C_INF:
        mclr(x->w, 3);
        x->w[3] = 0x8000;
        x->w[4] = s | 0x7FFF;
        break;
    case C_NAN:
    case C_BAD:
        mcpy(x->w, u->m + 2, 4);
        x->w[4] = s | 0x7FFF;
        break;
    default:
        mcpy(x->w, u->m + 2, 4);
        x->w[4] = s | ((u->m[5] & 0x8000) ? (u16)(u->e + 16383) : 0);
    }
}

/* An Bit pos runden (Bits darunter fallen weg): 1 ungenau, 2 aufgerundet
   (Betrag), 4 Uebertrag aus Bit 95 (m ist dann 1000...) */
static int rnd_at(un *u, unsigned pos, unsigned rc)
{
    unsigned rb = pos - 1, w = rb >> 4, i;
    u16 bit = (u16)(1u << (rb & 15)), r, st, lsb, inc;
    int ret = 0;
    r = u->m[w] & bit;
    st = u->m[w] & (u16)(bit - 1);
    for (i = 0; i < w; i++) {
        st |= u->m[i];
        u->m[i] = 0;
    }
    u->m[w] &= (u16)~(bit | (u16)(bit - 1));
    lsb = (u->m[pos >> 4] >> (pos & 15)) & 1;
    if (!r && !st)
        return 0;
    switch (rc) {
    case 0:  inc = r && (st || lsb); break;    /* naechster, gerade       */
    case 1:  inc = u->s; break;                 /* nach -unendlich         */
    case 2:  inc = !u->s; break;                /* nach +unendlich         */
    default: inc = 0;                           /* abschneiden             */
    }
    ret = 1;
    if (inc) {
        u32 t;
        u16 c = (u16)(1u << (pos & 15));
        ret |= 2;
        for (i = pos >> 4; i < 6 && c; i++) {
            t = (u32)u->m[i] + c;
            u->m[i] = (u16)t;
            c = (u16)(t >> 16);
        }
        if (c) {
            u->m[5] = 0x8000;
            ret |= 4;
        }
    }
    return ret;
}

/* Ergebnis auf p Bit (64/53/24) und den Exponentenbereich emin..emax
   runden; setzt PE/UE/OE in f->x und f->c1. reg: Ziel ist ein Register
   (bei unmaskiertem Ueber-/Unterlauf mit verschobenem Exponenten wie der
   387), sonst Speicher (dann Rueckgabe 1 = nicht schreiben). */
static int rnd(struct fctx *f, un *u, unsigned p, s32 emin, s32 emax, int reg)
{
    unsigned rc = CW_RC(f);
    int r, tiny = 0, wrapu = 0;
    f->c1 = 0;
    if (u->c != C_NORM)
        return 0;
    if (u->e < emin) {
        if (!(f->cw & FX_UE)) {                 /* unmaskiert              */
            f->x |= FX_UE;
            if (!reg)
                return 1;
            wrapu = 1;
        } else {
            s32 d = emin - u->e;
#ifdef FX_TINY_AFTER
            /* Winzigkeit nach dem Runden: mit unbeschraenktem Exponenten
               runden und sehen, ob 2^emin erreicht wird */
            if (d == 1) {
                f->tu.s = u->s;
                mcpy(f->tu.m, u->m, 6);
                tiny = !(rnd_at(&f->tu, 96 - p, rc) & 4);
            } else
                tiny = 1;
#else
            tiny = 1;
#endif
            shr_jam(u->m, 6, d > 100 ? 100 : (unsigned)d);
            u->e = emin;
        }
    }
    r = rnd_at(u, 96 - p, rc);
    if (r & 1)
        f->x |= FX_PE;
    if (r & 2)
        f->c1 = 1;
    if (r & 4)                                  /* (aus Denormalen wird
                                                   ohne Uebertrag normal) */
        u->e++;
    if (!(u->m[5] & 0x8000) && mz(u->m, 6))
        u->c = C_ZERO;
    if (tiny && (r & 1))
        f->x |= FX_UE;
    if (wrapu) {
        u->e += 24576;
        if (u->e < emin) {                      /* auch so zu klein (FSCALE): */
            u->c = C_ZERO;                      /* x87 liefert 0           */
            mclr(u->m, 6);
            f->x |= FX_PE;
            f->c1 = 0;
        }
    }
    if (u->e > emax) {
        if (!(f->cw & FX_OE) && (!reg || u->e - 24576 <= emax)) {
            f->x |= FX_OE;
            if (!reg) {
                f->x &= ~FX_PE;                 /* nichts geschrieben      */
                f->c1 = 0;
                return 1;
            }
            u->e -= 24576;
        } else {
            f->x |= FX_OE | FX_PE;
            if (rc == 0 || (rc == 1 && u->s) || (rc == 2 && !u->s) ||
                !(f->cw & FX_OE)) {             /* unmaskiert zu gross: inf */
                u->c = C_INF;
                f->c1 = 1;
            } else {                            /* groesste endliche Zahl */
                mclr(u->m, 6);
                u->m[5] = 0xFFFF;
                u->m[4] = 0xFFFF;
                u->m[3] = 0xFFFF;
                u->m[2] = 0xFFFF;
                rnd_at(u, 96 - p, 3);
                u->e = emax;
                f->c1 = 0;
            }
        }
    }
    return 0;
}

static unsigned prec(struct fctx *f)
{
    static const u8 pt[4] = { 24, 64, 53, 64 };
    return pt[CW_PC(f)];
}

/* ---- NaN und Sonderfaelle ------------------------------------------------ */

static int is_snan(const un *u)
{
    return u->c == C_NAN && !(u->m[5] & 0x4000);
}

/* Ergebnis bei NaN-Operanden (Intel SDM Bd. 1 Tab. 4-7, x87): SNaN ->
   IE; zwei NaN -> groessere Mantisse; Ergebnis immer ruhig */
static void nan2(struct fctx *f, const un *a, const un *b, un *r)
{
    const un *s;
    if (is_snan(a) || (b && is_snan(b)))
        f->x = (f->x & ~FX_DE) | FX_IE;
    if (b && b->c == C_NAN && a->c == C_NAN) {
        int qa = !is_snan(a), qb = !is_snan(b), c;
        if (qa != qb)
            s = qa ? a : b;                     /* SNaN und QNaN: QNaN     */
        else {
            c = mcmp(a->m + 2, b->m + 2, 4);
            s = c > 0 ? a : c < 0 ? b : (a->s ? b : a);
        }
    } else
        s = (a->c == C_NAN || !b) ? a : b;
    mcpy(r->m, s->m, 6);
    r->m[5] |= 0x4000;
    r->s = s->s;
    r->e = 0;
    r->c = C_NAN;
}

/* gemeinsame Pruefung zweier Operanden: 1 = Ergebnis steht in r (NaN,
   ungueltig) */
static int pre2(struct fctx *f, const un *a, const un *b, un *r)
{
    if (a->c == C_BAD || b->c == C_BAD) {
        f->x = (f->x & ~FX_DE) | FX_IE;
        un_nan(r, 1);
        return 1;
    }
    if (a->c == C_NAN || b->c == C_NAN) {
        f->x &= ~FX_DE;
        nan2(f, a, b, r);
        return 1;
    }
    return 0;
}

/* ---- Grundrechenarten auf un --------------------------------------------- */

/* r = a + b (b->s schon umgedreht bei Subtraktion); a, b werden benutzt */
static void add_un(struct fctx *f, un *a, un *b, un *r)
{
    un *t;
    s32 d;
    if (a->c == C_INF || b->c == C_INF) {
        if (a->c == C_INF && b->c == C_INF && a->s != b->s) {
            f->x = (f->x & ~FX_DE) | FX_IE;
            un_nan(r, 1);
            return;
        }
        ucp(r, a->c == C_INF ? a : b);
        return;
    }
    if (a->c == C_ZERO && b->c == C_ZERO) {
        r->c = C_ZERO;
        r->s = a->s == b->s ? a->s : (CW_RC(f) == 1);
        mclr(r->m, 6);
        return;
    }
    if (b->c == C_ZERO) {
        ucp(r, a);
        return;
    }
    if (a->c == C_ZERO) {
        ucp(r, b);
        return;
    }
    if (a->e < b->e || (a->e == b->e && mcmp(a->m, b->m, 6) < 0)) {
        t = a;
        a = b;
        b = t;
    }
    d = a->e - b->e;
    shr_jam(b->m, 6, d > 100 ? 100 : (unsigned)d);
    ucp(r, a);
    if (a->s == b->s) {
        if (madd(r->m, b->m, 6)) {
            shr_jam(r->m, 6, 1);
            r->m[5] |= 0x8000;
            r->e++;
        }
    } else {
        msub(r->m, b->m, 6);                    /* |a| >= |b|              */
        norm(r);
        if (r->c == C_ZERO)
            r->s = CW_RC(f) == 1;
    }
}

static void mul_un(struct fctx *f, const un *a, const un *b, un *r)
{
    int i, j;
    u16 *p = f->w, c;
    u32 t;
    r->s = a->s ^ b->s;
    if (a->c == C_INF || b->c == C_INF) {
        if (a->c == C_ZERO || b->c == C_ZERO) {
            f->x = (f->x & ~FX_DE) | FX_IE;
            un_nan(r, 1);
            return;
        }
        r->c = C_INF;
        return;
    }
    if (a->c == C_ZERO || b->c == C_ZERO) {
        r->c = C_ZERO;
        mclr(r->m, 6);
        return;
    }
    mclr(p, 8);
    for (i = 0; i < 4; i++) {
        c = 0;
        for (j = 0; j < 4; j++) {
            t = mul16(a->m[2 + i], b->m[2 + j]) + p[i + j] + c;
            p[i + j] = (u16)t;
            c = (u16)(t >> 16);
        }
        p[i + 4] = c;
    }
    mcpy(r->m, p + 2, 6);
    r->e = a->e + b->e + 1;
    r->c = C_NORM;
    norm(r);
    if (p[0] | p[1])
        r->m[0] |= 1;
}

/* Rest R (5 Worte) gegen Teiler D (5 Worte): Quotientenbits in q (6
   Worte) nachschieben, n Schritte */
static void divloop(u16 *rm, const u16 *dm, u16 *q, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        shl(q, 6, 1);
        if (mcmp(rm, dm, 5) >= 0) {
            msub(rm, dm, 5);
            q[0] |= 1;
        }
        if (i + 1 < n)
            shl(rm, 5, 1);
    }
}

static void div_un(struct fctx *f, const un *a, const un *b, un *r)
{
    u16 *rm = f->w, *dm = f->w + 5;
    r->s = a->s ^ b->s;
    if (a->c == C_INF) {
        if (b->c == C_INF) {
            f->x = (f->x & ~FX_DE) | FX_IE;
            un_nan(r, 1);
        } else
            r->c = C_INF;
        return;
    }
    if (b->c == C_INF) {
        r->c = C_ZERO;
        mclr(r->m, 6);
        return;
    }
    if (b->c == C_ZERO) {
        if (a->c == C_ZERO) {
            f->x = (f->x & ~FX_DE) | FX_IE;
            un_nan(r, 1);
        } else {
            f->x = (f->x & ~FX_DE) | FX_ZE;     /* x/0: ohne DE            */
            r->c = C_INF;
        }
        return;
    }
    if (a->c == C_ZERO) {
        r->c = C_ZERO;
        mclr(r->m, 6);
        return;
    }
    mcpy(rm, a->m + 2, 4);
    rm[4] = 0;
    mcpy(dm, b->m + 2, 4);
    dm[4] = 0;
    mclr(r->m, 6);
    divloop(rm, dm, r->m, 68);                  /* floor(A * 2^67 / B)    */
    r->e = a->e - b->e - 67 + 95;
    r->c = C_NORM;
    norm(r);
    if (!mz(rm, 5))
        r->m[0] |= 1;
}

static void sqrt_un(struct fctx *f, const un *a, un *r)
{
    u16 *y = f->w, *rem = f->w + 9, *root = f->w + 15, *tr = f->tq;
    s32 t;
    int i;
    ucp(r, a);
    if (a->c == C_ZERO)
        return;
    if (a->s) {                                 /* auch -unendlich         */
        f->x = (f->x & ~FX_DE) | FX_IE;
        un_nan(r, 1);
        return;
    }
    if (a->c == C_INF)
        return;
    /* a = A * 2^t, A 64 Bit; t gerade machen, Y = A' << 70 (136 Bit) */
    t = a->e - 63;
    mclr(y, 9);
    mcpy(y, a->m + 2, 4);
    if (t & 1) {
        shl(y, 9, 1);
        t--;
    }
    shl(y, 9, 70);
    mclr(rem, 6);
    mclr(root, 6);
    for (i = 67; i >= 0; i--) {                 /* 68 Bitpaare             */
        u16 pr = (y[(2 * i) >> 4] >> ((2 * i) & 15)) & 3;
        shl(rem, 6, 2);
        rem[0] |= pr;
        mcpy(tr, root, 6);
        shl(tr, 6, 2);
        tr[0] |= 1;
        shl(root, 6, 1);
        if (mcmp(rem, tr, 6) >= 0) {
            msub(rem, tr, 6);
            root[0] |= 1;
        }
    }
    mcpy(r->m, root, 6);
    r->e = ((t - 70) >> 1) + 95;
    r->c = C_NORM;
    norm(r);
    if (!mz(rem, 6))
        r->m[0] |= 1;
}

/* ---- Register und Stapel ------------------------------------------------- */

static int empty(struct fctx *f, int i)
{
    return ((f->tw >> (2 * PH(f, i))) & 3) == 3;
}

static void setreg(struct fctx *f, int i, const fx80 *v)
{
    int p = PH(f, i);
    xcp(&f->r[p], v);
    f->tw &= ~(3u << (2 * p));
}

static void pop(struct fctx *f)
{
    f->tw |= 3u << (2 * PH(f, 0));
    f->sw = (f->sw & ~0x3800) | (((TOP(f) + 1) & 7) << 11);
}

static void dectop(struct fctx *f)
{
    f->sw = (f->sw & ~0x3800) | (((TOP(f) + 7) & 7) << 11);
}

static const fx80 indef = { { 0, 0, 0, 0xC000, 0xFFFF } };

/* Stapelfehler: IE+SF, C1 = 1 bei Ueberlauf; Rueckgabe 1, wenn unmaskiert */
static int stackfault(struct fctx *f, int over)
{
    f->x = (f->x & ~FX_DE) | FX_IE | FX_SF;
    f->c1 = (u8)over;
    return !(f->cw & FX_IE);
}

/* Operand ST(i) nach un; leer -> Stapelfehler, Rueckgabe 1 (Wert ist dann
   Indefinite). DE bei Denormal. */
static int getst(struct fctx *f, int i, un *u)
{
    if (empty(f, i)) {
        stackfault(f, 0);
        un_nan(u, 1);
        return 1;
    }
    if (fx_unpack(&f->r[PH(f, i)], u))
        f->x |= (f->x & FX_IE) ? 0 : FX_DE;
    return 0;
}

/* Ergebnis eines Befehls festschreiben: f->x ins Statuswort, C1 */
static void finish(struct fctx *f)
{
    f->sw = (f->sw & ~FX_C1) | (f->c1 ? FX_C1 : 0) | f->x;
    if (f->x & ~f->cw & 0x3F)
        f->sw |= FX_ES | FX_B;
}

/* unmaskierte Ausnahme, bei der der 387 das Ziel nicht aendert */
static int blocked(struct fctx *f)
{
    return (f->x & ~f->cw & (FX_IE | FX_DE | FX_ZE)) != 0;
}

/* un (gerundet) als Register i speichern */
static void putun(struct fctx *f, int i, const un *u)
{
    fx_pack(u, &f->tx);
    setreg(f, i, &f->tx);
}

/* ---- Laden/Speichern im Speicherformat ------------------------------------ */

/* m32/m64 -> un; Rueckgabe 1 bei Denormal */
static int ld_real(const u8 *b, int dbl, un *u)
{
    u16 hi;
    int ex, emax;
    mclr(u->m, 6);
    if (dbl) {
        hi = b[6] | (b[7] << 8);
        u->s = (u8)(hi >> 15);
        ex = (hi >> 4) & 0x7FF;
        emax = 0x7FF;
        /* 52 Bit Bruch nach m[5..2] ab Bit 94 */
        u->m[5] = ((hi & 0x0F) << 11) | (b[5] << 3) | (b[4] >> 5);
        u->m[4] = (u16)(b[4] << 11) | (b[3] << 3) | (b[2] >> 5);
        u->m[3] = (u16)(b[2] << 11) | (b[1] << 3) | (b[0] >> 5);
        u->m[2] = (u16)(b[0] << 11);
    } else {
        hi = b[2] | (b[3] << 8);
        u->s = (u8)(b[3] >> 7);
        ex = (hi >> 7) & 0xFF;
        emax = 0xFF;
        u->m[5] = ((hi & 0x7F) << 8) | b[1];
        u->m[4] = (u16)(b[0] << 8);
    }
    if (ex == emax) {
        if (mz(u->m, 6))
            u->c = C_INF;
        else
            u->c = C_NAN;
        u->m[5] |= 0x8000;
        return 0;
    }
    if (ex == 0) {
        if (mz(u->m, 6)) {
            u->c = C_ZERO;
            return 0;
        }
        /* Bruch ab Bit 94, Bit 95 = 2^emin: Wert = 0.f * 2^emin */
        u->e = dbl ? -1022 : -126;
        norm(u);
        return 1;
    }
    u->m[5] |= 0x8000;
    u->e = ex - (dbl ? 1023 : 127);
    u->c = C_NORM;
    return 0;
}

static void st_real(struct fctx *f, const un *u, int dbl, u8 *b)
{
    u16 *w = f->tq;
    int i;
    mclr(w, 4);
    if (dbl) {
        u16 ex;
        if (u->c == C_INF || u->c == C_NAN)
            ex = 0x7FF;
        else if (u->c == C_ZERO || !(u->m[5] & 0x8000))
            ex = 0;
        else
            ex = (u16)(u->e + 1023);
        if (u->c != C_INF && u->c != C_ZERO) {
            /* Bits 94..43 -> 52 Bit Bruch */
            const u16 *m = u->m;
            w[0] = (m[2] >> 11) | (u16)(m[3] << 5);
            w[1] = (m[3] >> 11) | (u16)(m[4] << 5);
            w[2] = (m[4] >> 11) | (u16)(m[5] << 5);
            w[3] = (m[5] >> 11) & 0x000F;
        }
        w[3] |= (ex << 4) | ((u16)u->s << 15);
        for (i = 0; i < 4; i++) {
            b[2 * i] = (u8)w[i];
            b[2 * i + 1] = (u8)(w[i] >> 8);
        }
    } else {
        u16 ex, f0 = 0, f1 = 0;
        if (u->c == C_INF || u->c == C_NAN)
            ex = 0xFF;
        else if (u->c == C_ZERO || !(u->m[5] & 0x8000))
            ex = 0;
        else
            ex = (u16)(u->e + 127);
        if (u->c != C_INF && u->c != C_ZERO) {
            /* Bits 94..72 -> 23 Bit */
            f1 = (u->m[5] >> 8) & 0x7F;
            f0 = (u16)(u->m[5] << 8) | (u->m[4] >> 8);
        }
        f1 |= (ex << 7) | ((u16)u->s << 15);
        b[0] = (u8)f0;
        b[1] = (u8)(f0 >> 8);
        b[2] = (u8)f1;
        b[3] = (u8)(f1 >> 8);
    }
}

/* Ganzzahl (n Byte, Zweierkomplement) -> un, exakt */
static void ld_int(const u8 *b, int n, un *u)
{
    int i;
    u16 c = 1;
    mclr(u->m, 6);
    for (i = 0; i < n; i += 2)
        u->m[2 + 4 - n / 2 + i / 2] = b[i] | (b[i + 1] << 8);
    /* steht jetzt oben ausgerichtet: m[5] = hoechstes Wort */
    u->s = (u8)(b[n - 1] >> 7);
    if (u->s) {
        for (i = 2 + 4 - n / 2; i < 6; i++) {
            u32 t = (u32)(u16)~u->m[i] + c;
            u->m[i] = (u16)t;
            c = (u16)(t >> 16);
        }
    }
    /* die Zahl steht in m[6-n/2 .. 5]: Wert = m * 2^-(96 - 8n) */
    u->e = 8 * n - 1;
    norm(u);
}

/* un -> Ganzzahl n Byte nach RC; Rueckgabe 1 = ungueltig (zu gross/NaN) */
static int st_int(struct fctx *f, const un *a, int n, u8 *b)
{
    un *u = &f->tu;
    int i, r;
    f->c1 = 0;
    if (a->c == C_NAN || a->c == C_INF || a->c == C_BAD)
        return 1;
    mclr(f->tq, 4);
    if (a->c != C_ZERO) {
        if (a->e > 63)
            return 1;
        ucp(u, a);
        shr_jam(u->m, 6, (unsigned)(63 - u->e > 100 ? 100 : 63 - u->e));
        r = rnd_at(u, 32, CW_RC(f));
        if (r & 4)
            return 1;                           /* 2^64                    */
        mcpy(f->tq, u->m + 2, 4);
    } else
        r = 0;
    /* Bereich: Betrag <= 2^(8n-1) - 1, negativ bis 2^(8n-1) */
    {
        u16 *lim = f->tq + 4;         /* tq[4..7] frei */
        mclr(lim, 4);
        lim[n / 2 - 1] = 0x8000;
        if (mcmp(f->tq, lim, 4) > 0 || (mcmp(f->tq, lim, 4) == 0 && !a->s))
            return 1;
    }
    if (r & 1)                                  /* erst ohne Ueberlauf     */
        f->x |= FX_PE;
    if (r & 2)
        f->c1 = 1;
    if (a->s) {
        u16 c = 1;
        for (i = 0; i < 4; i++) {
            u32 t = (u32)(u16)~f->tq[i] + c;
            f->tq[i] = (u16)t;
            c = (u16)(t >> 16);
        }
    }
    for (i = 0; i < n; i += 2) {
        b[i] = (u8)f->tq[i / 2];
        b[i + 1] = (u8)(f->tq[i / 2] >> 8);
    }
    return 0;
}

static void int_indef(u8 *b, int n)
{
    int i;
    for (i = 0; i < n - 1; i++)
        b[i] = 0;
    b[n - 1] = 0x80;
}

/* gepackte BCD (10 Byte) -> un */
static void ld_bcd(struct fctx *f, const u8 *b, un *u)
{
    int i, j;
    u16 *v = f->tq, c, d;
    mclr(v, 4);
    for (i = 8; i >= 0; i--)
        for (j = 1; j >= 0; j--) {
            d = (b[i] >> (4 * j)) & 15;
            c = d;
            {
                int k;
                for (k = 0; k < 4; k++) {   /* v = v * 10 + d */
                    u32 t = mul16(v[k], 10) + c;
                    v[k] = (u16)t;
                    c = (u16)(t >> 16);
                }
            }
        }
    mclr(u->m, 6);
    mcpy(u->m + 2, v, 4);
    u->s = (u8)(b[9] >> 7);
    u->e = 63;
    norm(u);
}

/* ---- Vergleich ------------------------------------------------------------ */

/* Ergebnis -1, 0, 1 oder 2 (ungeordnet); quiet: nur SNaN loest IE aus */
static int cmp_un(struct fctx *f, const un *a, const un *b, int quiet)
{
    if (a->c == C_BAD || b->c == C_BAD) {
        f->x = (f->x & ~FX_DE) | FX_IE;
        return 2;
    }
    if (a->c == C_NAN || b->c == C_NAN) {
        f->x &= ~FX_DE;
        if (!quiet || is_snan(a) || is_snan(b))
            f->x = (f->x & ~FX_DE) | FX_IE;
        return 2;
    }
    if (a->c == C_ZERO && b->c == C_ZERO)
        return 0;
    if (a->s != b->s)
        return a->c == C_ZERO ? (b->s ? 1 : -1) :
               b->c == C_ZERO ? (a->s ? -1 : 1) : (a->s ? -1 : 1);
    {
        int r;                                  /* gleiches Vorzeichen     */
        if (a->c == C_ZERO)
            r = -1;
        else if (b->c == C_ZERO)
            r = 1;
        else if (a->c == C_INF)
            r = b->c == C_INF ? 0 : 1;
        else if (b->c == C_INF)
            r = -1;
        else if (a->e != b->e)
            r = a->e > b->e ? 1 : -1;
        else
            r = mcmp(a->m, b->m, 6);
        return a->s ? -r : r;
    }
}

static void setcc(struct fctx *f, int r)
{
    f->sw &= ~(FX_C0 | FX_C2 | FX_C3);
    if (r < 0)
        f->sw |= FX_C0;
    else if (r == 0)
        f->sw |= FX_C3;
    else if (r == 2)
        f->sw |= FX_C0 | FX_C2 | FX_C3;
}

/* Vergleich festschreiben: Bedingungen setzt der x87 auch bei
   unmaskierter Ausnahme, gepoppt wird dann nicht */
static void cmpdone(struct fctx *f, int c, int pops)
{
    setcc(f, c);
    if (!blocked(f))
        while (pops--)
            pop(f);
}

/* ---- Befehle ---------------------------------------------------------------- */

void fx_init(struct fctx *f)
{
    f->cw = 0x037F;
    f->sw = 0;
    f->tw = 0xFFFF;
    f->ip = f->dp = 0;
    f->cs = f->ds = f->op = 0;
}

/* a op b, op wie Feld reg in D8: 0 add, 1 mul, 4 a-b, 5 b-a, 6 a/b, 7 b/a */
static void arith(struct fctx *f, int op, un *a, un *b, un *r)
{
    un *t;
    if (op == 5 || op == 7) {
        t = a;
        a = b;
        b = t;
        op--;
    }
    if (pre2(f, a, b, r))
        return;
    if (op == 6 && b->c == C_ZERO && a->c != C_ZERO)
        f->x &= ~FX_DE;                         /* ZE vor DE               */
    if ((f->x & FX_DE) && !(f->cw & FX_DE))
        return;                                 /* unmaskiert: nichts      */
    switch (op) {
    case 0: add_un(f, a, b, r); break;
    case 1: mul_un(f, a, b, r); break;
    case 4: b->s ^= 1; add_un(f, a, b, r); break;
    default: div_un(f, a, b, r);
    }
    if (blocked(f))
        return;
    rnd(f, r, prec(f), -16382, 16383, 1);
}

/* Konstanten (96 Bit, Sticky gesetzt: alle irrational) */
static const u16 kpi[6]  = { 0x628B, 0xC4C6, 0xC234, 0x2168, 0xDAA2, 0xC90F };
static const u16 kl2t[6] = { 0xF6FF, 0x492B, 0x8AFE, 0xCD1B, 0x784B, 0xD49A };
static const u16 kl2e[6] = { 0xFED0, 0xBE87, 0xF0BB, 0x5C17, 0x3B29, 0xB8AA };
static const u16 klg2[6] = { 0x59AC, 0x8F89, 0xF798, 0xFBCF, 0x9A84, 0x9A20 };
static const u16 kln2[6] = { 0xB398, 0xC9E3, 0x79AB, 0xD1CF, 0x17F7, 0xB172 };

static void ldconst(struct fctx *f, int k)
{
    static const u16 *const kt[7] = { 0, kl2t, kl2e, kpi, klg2, kln2, 0 };
    static const s8 ke[7] = { 0, 1, 0, 1, -2, -1, 0 };
    un *u = &f->r_;
    u->s = 0;
    u->e = ke[k];
    if (k == 0 || k == 6) {
        mclr(u->m, 6);
        u->c = k ? C_ZERO : C_NORM;
        if (!k)
            u->m[5] = 0x8000;
    } else {
        mcpy(u->m, kt[k], 6);
        u->m[0] |= 1;
        u->c = C_NORM;
        rnd(f, u, 64, -16382, 16383, 1);
        f->x &= ~FX_PE;                         /* 387: kein PE            */
        f->c1 = 0;
    }
    if (!empty(f, 7)) {
        if (stackfault(f, 1))
            return;
        dectop(f);
        setreg(f, 0, &indef);
        return;
    }
    dectop(f);
    putun(f, 0, u);
}

/* Teilrest (FPREM/FPREM1): ST0 = ST0 rem ST1. Exakt: Rest R mal Einheit
   2^sc, Quotient q bitweise (divloop). Ab d >= 64 nur ein Teilschritt
   (C2 = 1) wie beim 387: N = 32 + (d mod 32) Bit des Quotienten. */
static void prem(struct fctx *f, int ieee)
{
    un *a = &f->a, *b = &f->b, *r = &f->r_;
    u16 *rm = f->w, *dm = f->w + 5, *q = f->w + 10, *t2 = f->tq;
    s32 d, sc;
    unsigned n;
    int part = 0, c;
    if (getst(f, 0, a) | getst(f, 1, b)) {
        if (f->cw & FX_IE)
            setreg(f, 0, &indef);
        return;
    }
    f->sw &= ~(FX_C0 | FX_C1 | FX_C2 | FX_C3);
    if (pre2(f, a, b, r)) {
        if (!blocked(f))
            putun(f, 0, r);
        return;
    }
    if (a->c == C_INF || b->c == C_ZERO) {
        f->x = (f->x & ~FX_DE) | FX_IE;
        if (!blocked(f))
            setreg(f, 0, &indef);
        return;
    }
    if ((f->x & FX_DE) && !(f->cw & FX_DE))
        return;
    if (a->c == C_ZERO)
        return;                                 /* ST0 bleibt              */
    d = a->e - b->e;
    if (b->c == C_INF || d < -1 || (d == -1 && !ieee)) {
        fx80 *x = &f->r[PH(f, 0)];             /* Rest = ST0, Q = 0       */
        if (b->c == C_INF) {                    /* (gemessen: bleibt, nur  */
            if (!(x->w[4] & 0x7FFF) && (x->w[3] & 0x8000))
                x->w[4] |= 1;                   /* Pseudo-Denormale normal) */
            return;
        }
        rnd(f, a, 64, -16382, 16383, 1);        /* Denormal: UE unmaskiert */
        putun(f, 0, a);                         /* verschiebt wie sonst    */
        f->c1 = 0;
        return;
    }
    mcpy(rm, a->m + 2, 4);
    rm[4] = 0;
    mcpy(dm, b->m + 2, 4);
    dm[4] = 0;
    mclr(q, 6);
    sc = b->e - 63;
    if (d == -1) {                              /* nur FPREM1: Q = 0 oder 1 */
        shl(dm, 5, 1);
        sc--;
    } else {
        if (d >= 64) {
            n = 32 + (unsigned)(d & 31);
            part = 1;
            sc += d - (s32)n;
        } else
            n = (unsigned)d;
        divloop(rm, dm, q, n + 1);
    }
    if (ieee && !part) {                        /* auf naechsten Quotienten */
        mcpy(t2, rm, 5);
        shl(t2, 5, 1);
        c = mcmp(t2, dm, 5);
        if (c > 0 || (c == 0 && (q[0] & 1))) {
            msub(dm, rm, 5);
            mcpy(rm, dm, 5);
            a->s ^= 1;
            for (c = 0; c < 6 && !++q[c]; c++)
                ;
        }
    }
    r->s = a->s;
    mclr(r->m, 6);
    mcpy(r->m, rm, 5);
    r->e = sc + 95;
    norm(r);
    if (part)
        f->sw |= FX_C2;
    else {
        if (q[0] & 1) f->sw |= FX_C1;
        if (q[0] & 2) f->sw |= FX_C3;
        if (q[0] & 4) f->sw |= FX_C0;
    }
    rnd(f, r, 64, -16382, 16383, 1);
    f->c1 = (f->sw & FX_C1) != 0;
    if (!blocked(f))
        putun(f, 0, r);
}

/* FRNDINT auf un */
static void rndint(struct fctx *f, un *u)
{
    int r;
    if (u->c != C_NORM || u->e >= 63)
        return;
    shr_jam(u->m, 6, (unsigned)(63 - u->e > 100 ? 100 : 63 - u->e));
    r = rnd_at(u, 32, CW_RC(f));
    if (r & 1)
        f->x |= FX_PE;
    f->c1 = (r & 2) != 0;
    u->e = 63;
    if (r & 4)
        u->e = 64;
    else
        norm(u);
}

/* FSCALE: ST0 * 2^trunc(ST1) */
static void fscale(struct fctx *f)
{
    un *a = &f->a, *b = &f->b, *r = &f->r_;
    s32 n;
    if (getst(f, 0, a) | getst(f, 1, b)) {
        if (f->cw & FX_IE)
            setreg(f, 0, &indef);
        return;
    }
    if (pre2(f, a, b, r)) {
        if (!blocked(f))
            putun(f, 0, r);
        return;
    }
    if (b->c == C_INF) {
        if ((a->c == C_ZERO && !b->s) || (a->c == C_INF && b->s)) {
            f->x = (f->x & ~FX_DE) | FX_IE;
            if (!blocked(f))
                setreg(f, 0, &indef);
            return;
        }
        ucp(r, a);
        if (a->c == C_NORM)
            r->c = b->s ? C_ZERO : C_INF;
        if (!blocked(f))
            putun(f, 0, r);
        return;
    }
    if ((f->x & FX_DE) && !(f->cw & FX_DE))
        return;
    ucp(r, a);
    if (a->c != C_NORM)
        return;
    if (b->c == C_ZERO || b->e < 0)
        n = 0;
    else if (b->e > 30)
        n = b->s ? -0x10000L : 0x10000L;
    else {
        /* trunc: die oberen e+1 Bit */
        n = (s32)((((u32)b->m[5] << 16) | b->m[4]) >> (31 - (int)b->e));
        if (b->s)
            n = -n;
    }
    r->e += n;
    rnd(f, r, 64, -16382, 16383, 1);
    if (!blocked(f))
        putun(f, 0, r);
}

/* FXAM: Klasse von ST0 in C3 C2 C0, Vorzeichen in C1 */
static void fxam(struct fctx *f)
{
    const fx80 *x = &f->r[PH(f, 0)];
    u16 ex = x->w[4] & 0x7FFF, c;
    f->sw &= ~(FX_C0 | FX_C1 | FX_C2 | FX_C3);
    if (x->w[4] & 0x8000)
        f->sw |= FX_C1;
    if (empty(f, 0))
        c = FX_C3 | FX_C0;
    else if (ex == 0x7FFF)
        c = !(x->w[3] & 0x8000) ? 0 :
            (x->w[3] == 0x8000 && !x->w[2] && !x->w[1] && !x->w[0]) ?
            FX_C2 | FX_C0 : FX_C0;
    else if (ex == 0)
        c = (x->w[3] | x->w[2] | x->w[1] | x->w[0]) ? FX_C3 | FX_C2 : FX_C3;
    else
        c = (x->w[3] & 0x8000) ? FX_C2 : 0;
    f->sw |= c;
}

/* Tag aus dem Inhalt (fuer FSTENV/FSAVE) */
static u16 tags(struct fctx *f)
{
    u16 t = 0;
    int p;
    for (p = 7; p >= 0; p--) {
        const fx80 *x = &f->r[p];
        u16 ex = x->w[4] & 0x7FFF, g;
        t <<= 2;
        if (((f->tw >> (2 * p)) & 3) == 3)
            g = 3;
        else if (ex == 0x7FFF || (ex != 0 && !(x->w[3] & 0x8000)))
            g = 2;
        else if (ex == 0)
            g = (x->w[3] | x->w[2] | x->w[1] | x->w[0]) ? 2 : 1;
        else
            g = 0;
        t |= g;
    }
    return t;
}

static void put16(u8 *b, u16 v) { b[0] = (u8)v; b[1] = (u8)(v >> 8); }
static u16 get16(const u8 *b) { return b[0] | (b[1] << 8); }

/* Umgebung schreiben: 14 bzw. 28 Byte; Rueckgabe Laenge */
static int stenv(struct fctx *f, u8 *b, int mode)
{
    int i;
    for (i = 0; i < 28; i++)
        b[i] = 0;
    if (mode & FXM_O32) {
        put16(b, f->cw);
        b[2] = 0xFF; b[3] = 0xFF;
        put16(b + 4, f->sw);
        b[6] = 0xFF; b[7] = 0xFF;
        put16(b + 8, tags(f));
        b[10] = 0xFF; b[11] = 0xFF;
        if (mode & FXM_PM) {
            put16(b + 12, (u16)f->ip);
            put16(b + 14, (u16)(f->ip >> 16));
            put16(b + 16, f->cs);
            put16(b + 18, f->op & 0x7FF);
            put16(b + 20, (u16)f->dp);
            put16(b + 22, (u16)(f->dp >> 16));
            put16(b + 24, f->ds);
            b[26] = 0xFF; b[27] = 0xFF;
        } else {
            u32 l = f->ip;
            put16(b + 12, (u16)l);
            put16(b + 16, (f->op & 0x7FF) | (u16)((l >> 4) & 0xF000));
            put16(b + 18, (u16)(l >> 20));
            l = f->dp;
            put16(b + 20, (u16)l);
            put16(b + 24, (u16)((l >> 4) & 0xF000));
            put16(b + 26, (u16)(l >> 20));
            b[14] = 0xFF; b[15] = 0xFF;
            b[22] = 0xFF; b[23] = 0xFF;
        }
        return 28;
    }
    put16(b, f->cw);
    put16(b + 2, f->sw);
    put16(b + 4, tags(f));
    if (mode & FXM_PM) {
        put16(b + 6, (u16)f->ip);
        put16(b + 8, f->cs);
        put16(b + 10, (u16)f->dp);
        put16(b + 12, f->ds);
    } else {
        put16(b + 6, (u16)f->ip);
        put16(b + 8, (f->op & 0x7FF) | (u16)((f->ip >> 4) & 0xF000));
        put16(b + 10, (u16)f->dp);
        put16(b + 12, (u16)((f->dp >> 4) & 0xF000));
    }
    return 14;
}

static int ldenv(struct fctx *f, const u8 *b, int mode)
{
    u16 t;
    int s = (mode & FXM_O32) ? 4 : 2;
    f->cw = (get16(b) & 0x1F3F) | 0x0040;
    f->sw = get16(b + s);
    t = get16(b + 2 * s);
    /* nur leer/nicht leer zaehlt, der Rest folgt aus dem Inhalt */
    {
        int p;
        f->tw = 0;
        for (p = 0; p < 8; p++)
            if (((t >> (2 * p)) & 3) == 3)
                f->tw |= 3u << (2 * p);
    }
    if (mode & FXM_O32) {
        if (mode & FXM_PM) {
            f->ip = get16(b + 12) | ((u32)get16(b + 14) << 16);
            f->cs = get16(b + 16);
            f->op = get16(b + 18) & 0x7FF;
            f->dp = get16(b + 20) | ((u32)get16(b + 22) << 16);
            f->ds = get16(b + 24);
        } else {
            f->ip = get16(b + 12) | ((u32)(get16(b + 16) & 0xF000) << 4) |
                    ((u32)get16(b + 18) << 20);
            f->op = get16(b + 16) & 0x7FF;
            f->dp = get16(b + 20) | ((u32)(get16(b + 24) & 0xF000) << 4) |
                    ((u32)get16(b + 26) << 20);
        }
        return 28;
    }
    if (mode & FXM_PM) {
        f->ip = get16(b + 6);
        f->cs = get16(b + 8);
        f->dp = get16(b + 10);
        f->ds = get16(b + 12);
    } else {
        f->ip = get16(b + 6) | ((u32)(get16(b + 8) & 0xF000) << 4);
        f->op = get16(b + 8) & 0x7FF;
        f->dp = get16(b + 10) | ((u32)(get16(b + 12) & 0xF000) << 4);
    }
    return 14;
}

/* Groesse und Richtung des Speicheroperanden: Bytes | FXS_LD/FXS_ST */
int fx_msize(int esc, int reg, int mode)
{
    static const u8 sz[8][8] = {
        { 4, 4, 4, 4, 4, 4, 4, 4 },             /* D8 m32real              */
        { 4, 0, 4, 4, 14, 2, 14, 2 },           /* D9                      */
        { 4, 4, 4, 4, 4, 4, 4, 4 },             /* DA m32int               */
        { 4, 0, 4, 4, 0, 10, 0, 10 },           /* DB                      */
        { 8, 8, 8, 8, 8, 8, 8, 8 },             /* DC m64real              */
        { 8, 0, 8, 8, 94, 0, 94, 2 },           /* DD                      */
        { 2, 2, 2, 2, 2, 2, 2, 2 },             /* DE m16int               */
        { 2, 0, 2, 2, 10, 8, 10, 8 }            /* DF                      */
    };
    /* gespeichert wird: */
    static const u8 st[8] = { 0x00, 0xCC, 0x00, 0x8C, 0x00, 0xCC, 0x00, 0xCC };
    int n = sz[esc][reg];
    if (!n)
        return 0;
    if ((esc == 1 || esc == 5) && (reg == 4 || reg == 6) && (mode & FXM_O32))
        n += 14;                                /* 28 bzw. 108 Byte        */
    return n | (((st[esc] >> reg) & 1) ? FXS_ST : FXS_LD);
}

/* Speicheroperanden fuer FST/FIST/... aus un erzeugen; 1 = nicht schreiben */
static int store_real(struct fctx *f, un *u, int dbl, u8 *b)
{
    if (u->c == C_BAD) {
        f->x = (f->x & ~FX_DE) | FX_IE;
        un_nan(u, 1);
    } else if (u->c == C_NAN) {
        if (is_snan(u))
            f->x = (f->x & ~FX_DE) | FX_IE;
        u->m[5] |= 0x4000;
    } else if (rnd(f, u, dbl ? 53 : 24, dbl ? -1022 : -126, dbl ? 1023 : 127, 0))
        return 1;
    if (f->x & ~f->cw & FX_IE)
        return 1;
    st_real(f, u, dbl, b);
    return 0;
}

/* Gesamtausfuehrung eines Befehls. esc = 0..7 (D8..DF), modrm, b: Puffer
   fuer den Speicheroperanden (vom Aufrufer gelesen bzw. danach
   geschrieben, Groesse aus fx_msize), ax: fuer FSTSW AX. Rueckgabe:
   Anzahl zu schreibender Bytes (0 = nichts). */
int fx_exec(struct fctx *f, int esc, int modrm, u8 *b, int mode, u16 *ax)
{
    int reg = (modrm >> 3) & 7, rm = modrm & 7, n = 0;
    un *a = &f->a, *s = &f->b;
    f->x = 0;
    f->c1 = 0;
    if (modrm < 0xC0) {                         /* ---- Speicherformen ---- */
        switch (esc) {
        case 0: case 2: case 4: case 6:         /* Arithmetik mit Speicher */
            if (esc == 0 || esc == 4) {
                if (ld_real(b, esc == 4, s))
                    f->x |= (f->x & FX_IE) ? 0 : FX_DE;
            } else
                ld_int(b, esc == 2 ? 4 : 2, s);
            if (reg == 2 || reg == 3) {         /* FCOM/FCOMP              */
                int e1 = getst(f, 0, a);
                cmpdone(f, e1 ? 2 : cmp_un(f, a, s, 0), reg == 3);
                break;
            }
            if (getst(f, 0, a)) {
                if (f->cw & FX_IE)
                    setreg(f, 0, &indef);
                break;
            }
            arith(f, reg, a, s, &f->r_);
            if (!blocked(f))
                putun(f, 0, &f->r_);
            break;
        case 1:
            switch (reg) {
            case 0:                             /* FLD m32                 */
                if (ld_real(b, 0, s))
                    f->x |= (f->x & FX_IE) ? 0 : FX_DE;
                goto ldmem;
            case 2: case 3:                     /* FST/FSTP m32            */
                goto stmem;
            case 4:
                ldenv(f, b, mode);
                return 0;
            case 5:
                f->cw = (get16(b) & 0x1F3F) | 0x0040;
                /* mit unmaskierten anstehenden Ausnahmen ES setzen */
                if (f->sw & ~f->cw & 0x3F)
                    f->sw |= FX_ES | FX_B;
                else
                    f->sw &= ~(FX_ES | FX_B);
                return 0;
            case 6:
                n = stenv(f, b, mode);
                f->cw |= 0x3F;                  /* FSTENV maskiert alles   */
                return n;
            case 7:
                put16(b, f->cw);
                return 2;
            }
            return 0;
        case 3:
            switch (reg) {
            case 0:                             /* FILD m32                */
                ld_int(b, 4, s);
                goto ldmem;
            case 2: case 3:
                goto stmem;
            case 5:                             /* FLD m80                 */
                fx_unpack((const fx80 *)b, s);
                if (!empty(f, 7)) {
                    if (stackfault(f, 1))
                        break;
                    dectop(f);
                    setreg(f, 0, &indef);
                    break;
                }
                dectop(f);
                setreg(f, 0, (const fx80 *)b);
                break;
            case 7:                             /* FSTP m80                */
                if (empty(f, 0)) {
                    if (stackfault(f, 0))
                        break;
                    mcpy((u16 *)b, indef.w, 5);
                } else
                    mcpy((u16 *)b, f->r[PH(f, 0)].w, 5);
                pop(f);
                n = 10;
                break;
            }
            break;
        case 5:
            switch (reg) {
            case 0:
                if (ld_real(b, 1, s))
                    f->x |= (f->x & FX_IE) ? 0 : FX_DE;
                goto ldmem;
            case 2: case 3:
                goto stmem;
            case 4: {                           /* FRSTOR                  */
                int i, o = ldenv(f, b, mode);
                for (i = 0; i < 8; i++)
                    mcpy(f->r[PH(f, i)].w, (const u16 *)(b + o + 10 * i), 5);
                return 0;
            }
            case 6: {                           /* FSAVE                   */
                int i, o = stenv(f, b, mode);
                for (i = 0; i < 8; i++)
                    mcpy((u16 *)(b + o + 10 * i), f->r[PH(f, i)].w, 5);
                fx_init(f);
                return o + 80;
            }
            case 7:
                put16(b, f->sw);
                return 2;
            }
            return 0;
        case 7:
            switch (reg) {
            case 0:
                ld_int(b, 2, s);
                goto ldmem;
            case 5:
                ld_int(b, 8, s);
                goto ldmem;
            case 4:
                ld_bcd(f, b, s);
                goto ldmem;
            case 2: case 3: case 6: case 7:
                goto stmem;
            }
            return 0;
        }
        finish(f);
        return n;
ldmem:  /* s nach ST0 laden (gewandelt, SNaN -> IE) */
        if (!empty(f, 7)) {
            if (!stackfault(f, 1)) {
                dectop(f);
                setreg(f, 0, &indef);
            }
            finish(f);
            return 0;
        }
        if (s->c == C_NAN && is_snan(s)) {
            f->x = (f->x & ~FX_DE) | FX_IE;
            s->m[5] |= 0x4000;
        }
        if (!(f->x & ~f->cw & FX_IE)) {         /* (DE haelt FLD nicht auf) */
            dectop(f);
            putun(f, 0, s);
        }
        finish(f);
        return 0;
stmem:  /* ST0 speichern: esc/reg bestimmen das Format */
        {
            int pp = reg == 3 || reg == 6 || reg == 7 || (esc == 7 && reg == 7);
            int ok = 1;
            u8 *bb;
            if (empty(f, 0)) {
                if (stackfault(f, 0)) {
                    finish(f);
                    return 0;
                }
                un_nan(a, 1);
            } else
                fx_unpack(&f->r[PH(f, 0)], a);
            if (esc == 1 || esc == 5) {         /* FST m32/m64             */
                n = esc == 1 ? 4 : 8;
                if (store_real(f, a, esc == 5, b))
                    ok = 0;
            } else if (esc == 7 && reg == 6) {  /* FBSTP                   */
                n = 10;
                ok = 0;
                bb = (u8 *)f->w;                /* erst fertig, dann nach b */
                if (a->c != C_NAN && a->c != C_INF && a->c != C_BAD &&
                    !st_int(f, a, 8, bb)) {
                    /* Betrag < 10^18 ? in 18 Ziffern zerlegen */
                    u16 *v = f->tq, rr, i2;
                    int i;
                    if (a->s) {                 /* Betrag zurueckholen     */
                        u16 c = 1;
                        for (i = 0; i < 4; i++) {
                            u32 t = (u32)(u16)~v[i] + c;
                            v[i] = (u16)t;
                            c = (u16)(t >> 16);
                        }
                    }
                    for (i = 0; i < 9; i++) {
                        u16 d1, d2;
                        int k;
                        rr = 0;
                        for (k = 3; k >= 0; k--) {
                            u32 qr = div32(rr, v[k], 10);
                            v[k] = (u16)qr;
                            rr = (u16)(qr >> 16);
                        }
                        d1 = rr;
                        rr = 0;
                        for (k = 3; k >= 0; k--) {
                            u32 qr = div32(rr, v[k], 10);
                            v[k] = (u16)qr;
                            rr = (u16)(qr >> 16);
                        }
                        d2 = rr;
                        bb[i] = (u8)((d2 << 4) | d1);
                    }
                    i2 = v[0] | v[1] | v[2] | v[3];
                    if (!i2) {
                        bb[9] = a->s ? 0x80 : 0;
                        for (i = 0; i < 10; i++)
                            b[i] = bb[i];
                        ok = 1;
                    }
                }
                if (!ok) {
                    f->x = (f->x & ~(FX_DE | FX_PE)) | FX_IE;
                    f->c1 = 0;
                    if (f->cw & FX_IE) {        /* BCD-Indefinite          */
                        int i;
                        for (i = 0; i < 7; i++)
                            b[i] = 0;
                        b[7] = 0xC0;
                        b[8] = 0xFF;
                        b[9] = 0xFF;
                        ok = 1;
                    }
                }
            } else {                            /* FIST/FISTP              */
                n = esc == 3 ? 4 : (esc == 7 && reg == 7) ? 8 : 2;
                if (st_int(f, a, n, b)) {
                    f->x = (f->x & ~FX_DE) | FX_IE;
                    f->c1 = 0;
                    if (f->cw & FX_IE)
                        int_indef(b, n);
                    else
                        ok = 0;
                }
            }
            if (!ok)
                n = 0;
            if (pp && ok)
                pop(f);
            finish(f);
            return n;
        }
    }
    /* ---- Registerformen ---- */
    switch (esc) {
    case 0: case 4: case 6:
        if (esc == 6 && reg == 3 && rm != 1)
            break;                              /* DE D8..DF ausser D9     */
        if (reg == 2 || reg == 3 || (esc == 6 && reg == 3)) {
            int e1 = getst(f, 0, a), e2 = getst(f, esc == 6 && reg == 3 ? 1 : rm, s);
            cmpdone(f, (e1 || e2) ? 2 : cmp_un(f, a, s, 0), (reg == 3) + (esc == 6));
            break;
        }
        {
            int e1 = getst(f, 0, a), e2 = getst(f, rm, s), d = esc ? rm : 0;
            if (e1 || e2) {
                if (!(f->cw & FX_IE))
                    break;
                setreg(f, d, &indef);
            } else {
                arith(f, reg, a, s, &f->r_);
                if (!blocked(f))
                    putun(f, d, &f->r_);
                else
                    break;
            }
            if (esc == 6)
                pop(f);
        }
        break;
    case 1:
        if (reg == 0) {                         /* FLD ST(i)               */
            if (empty(f, rm)) {
                if (stackfault(f, 0))
                    break;
                xcp(&f->tx, &indef);
            } else if (!empty(f, 7)) {
                if (stackfault(f, 1))
                    break;
                xcp(&f->tx, &indef);
            } else
                xcp(&f->tx, &f->r[PH(f, rm)]);
            dectop(f);
            setreg(f, 0, &f->tx);
            break;
        }
        if (reg == 1) {                         /* FXCH                    */
            int p0 = PH(f, 0), p1 = PH(f, rm);
            if (empty(f, 0) || empty(f, rm)) {
                if (stackfault(f, 0))
                    break;
                if (empty(f, 0))
                    setreg(f, 0, &indef);
                if (empty(f, rm))
                    setreg(f, rm, &indef);
            }
            xcp(&f->tx, &f->r[p0]);
            xcp(&f->r[p0], &f->r[p1]);
            xcp(&f->r[p1], &f->tx);
            f->c1 = 0;
            break;
        }
        if (reg == 2)                           /* FNOP (D9 D0)            */
            break;
        if (reg == 3) {                         /* FSTP1 (undok., wie spaetere
                                                   x87 ohne Ausnahme)     */
            if (!empty(f, 0)) {
                xcp(&f->tx, &f->r[PH(f, 0)]);
                setreg(f, rm, &f->tx);
            }
            pop(f);
            break;
        }
        if (reg == 4 && (rm == 0 || rm == 1 || rm == 4)) {
            int e1 = getst(f, 0, a);
            if (rm == 4) {                      /* FTST                    */
                s->c = C_ZERO;
                s->s = 0;
                cmpdone(f, e1 ? 2 : cmp_un(f, a, s, 0), 0);
                break;
            }
            if (e1) {
                if (f->cw & FX_IE)
                    setreg(f, 0, &indef);
                break;
            }
            f->x &= ~FX_DE;
            xcp(&f->tx, &f->r[PH(f, 0)]);
            f->tx.w[4] ^= rm == 0 ? 0x8000 : (f->tx.w[4] & 0x8000);
            setreg(f, 0, &f->tx);
            break;
        }
        if (reg == 4 && rm == 5) {
            fxam(f);
            return 0;
        }
        if (reg == 5 && rm < 7) {
            ldconst(f, rm == 0 ? 0 : rm == 6 ? 6 : rm);
            break;
        }
        if (reg == 6 || reg == 7) {
            int k = (reg - 6) * 8 + rm;         /* F0..FF                  */
            switch (k) {
            case 4: {                           /* FXTRACT                 */
                if (getst(f, 0, a)) {
                    if (!(f->cw & FX_IE))
                        break;
                    setreg(f, 0, &indef);
                    dectop(f);
                    setreg(f, 0, &indef);
                    break;
                }
                if (!empty(f, 7)) {
                    if (stackfault(f, 1))
                        break;
                    setreg(f, 0, &indef);
                    dectop(f);
                    setreg(f, 0, &indef);
                    break;
                }
                if (a->c == C_BAD || a->c == C_NAN) {
                    if (a->c == C_NAN)
                        nan2(f, a, 0, &f->r_);
                    if (a->c == C_BAD) {
                        f->x = (f->x & ~FX_DE) | FX_IE;
                        un_nan(&f->r_, 1);
                    }
                    if (blocked(f))
                        break;
                    putun(f, 0, &f->r_);
                    dectop(f);
                    putun(f, 0, &f->r_);
                    break;
                }
                if ((f->x & FX_DE) && !(f->cw & FX_DE))
                    break;
                if (a->c == C_ZERO) {
                    f->x |= FX_ZE;
                    if (blocked(f))
                        break;
                    f->r_.c = C_INF;
                    f->r_.s = 1;
                    putun(f, 0, &f->r_);
                    dectop(f);
                    putun(f, 0, a);
                    break;
                }
                if (a->c == C_INF) {
                    ucp(&f->r_, a);
                    f->r_.s = 0;
                    putun(f, 0, &f->r_);
                    dectop(f);
                    putun(f, 0, a);
                    break;
                }
                {   /* Exponent als Zahl */
                    s32 e = a->e;
                    un *u = &f->r_;
                    u->s = e < 0;
                    if (e < 0)
                        e = -e;
                    mclr(u->m, 6);
                    u->m[0] = (u16)e;
                    u->m[1] = (u16)(e >> 16);
                    u->e = 95;
                    norm(u);
                    putun(f, 0, u);
                    a->e = 0;
                    dectop(f);
                    putun(f, 0, a);
                }
                break;
            }
            case 5:                             /* FPREM1                  */
                prem(f, 1);
                break;
            case 6:                             /* FDECSTP                 */
                dectop(f);
                break;
            case 7:                             /* FINCSTP                 */
                f->sw = (f->sw & ~0x3800) | (((TOP(f) + 1) & 7) << 11);
                break;
            case 8:                             /* FPREM                   */
                prem(f, 0);
                break;
            case 10: case 12:                   /* FSQRT, FRNDINT          */
                if (getst(f, 0, a)) {
                    if (f->cw & FX_IE)
                        setreg(f, 0, &indef);
                    break;
                }
                if (a->c == C_BAD || a->c == C_NAN) {
                    if (a->c == C_BAD) {
                        f->x = (f->x & ~FX_DE) | FX_IE;
                        un_nan(&f->r_, 1);
                    } else
                        nan2(f, a, 0, &f->r_);
                } else if (k == 10 && a->s && a->c != C_ZERO) {
                    f->x = (f->x & ~FX_DE) | FX_IE;   /* IE vor DE       */
                    un_nan(&f->r_, 1);
                } else if ((f->x & FX_DE) && !(f->cw & FX_DE))
                    break;
                else if (k == 10) {
                    sqrt_un(f, a, &f->r_);
                    if (!blocked(f))
                        rnd(f, &f->r_, prec(f), -16382, 16383, 1);
                } else {
                    ucp(&f->r_, a);
                    rndint(f, &f->r_);
                }
                if (!blocked(f))
                    putun(f, 0, &f->r_);
                break;
            case 13:                            /* FSCALE                  */
                fscale(f);
                break;
            default:                            /* transzendent            */
                fx_trans(f, k);
            }
        }
        break;
    case 2:
        if (modrm == 0xE9) {                    /* FUCOMPP                 */
            int e1 = getst(f, 0, a), e2 = getst(f, 1, s);
            cmpdone(f, (e1 || e2) ? 2 : cmp_un(f, a, s, 1), 2);
        }
        break;
    case 3:
        switch (modrm) {
        case 0xE2:                              /* FCLEX                   */
            f->sw &= 0x7F00;
            return 0;
        case 0xE3:                              /* FINIT                   */
            fx_init(f);
            return 0;
        }
        return 0;                               /* FENI/FDISI/FSETPM       */
    case 5:
        switch (reg) {
        case 0:                                 /* FFREE                   */
            f->tw |= 3u << (2 * PH(f, rm));
            break;
        case 1:                                 /* FXCH4                   */
            modrm = 0xC8 | rm;
            return fx_exec(f, 1, modrm, b, mode, ax);
        case 2: case 3:
fstp_reg:   /* FST/FSTP ST(i) */
            if (empty(f, 0)) {
                if (stackfault(f, 0))
                    break;
                setreg(f, rm, &indef);
            } else {
                xcp(&f->tx, &f->r[PH(f, 0)]);
                setreg(f, rm, &f->tx);
            }
            if (reg == 3 || esc != 5)
                pop(f);
            break;
        case 4: case 5: {                       /* FUCOM/FUCOMP            */
            int e1 = getst(f, 0, a), e2 = getst(f, rm, s);
            cmpdone(f, (e1 || e2) ? 2 : cmp_un(f, a, s, 1), reg == 5);
            break;
        }
        }
        break;
    case 7:
        if (modrm == 0xE0) {                    /* FSTSW AX                */
            *ax = f->sw;
            return 0;
        }
        if (reg == 0) {                         /* FFREEP                  */
            f->tw |= 3u << (2 * PH(f, rm));
            pop(f);
        } else if (reg == 1) {
            return fx_exec(f, 1, 0xC8 | rm, b, mode, ax);
        } else if (reg == 2 || reg == 3) {
            reg = 3;
            goto fstp_reg;
        }
        break;
    }
    finish(f);
    return 0;
}

/* Befehle ohne Gleitkommarechnung, die IP/DP nicht aendern */
int fx_control(int esc, int modrm)
{
    int reg = (modrm >> 3) & 7;
    if (modrm < 0xC0)
        return (esc == 1 && reg >= 4) || (esc == 5 && (reg == 4 || reg == 6 || reg == 7));
    return (esc == 3 && (modrm >= 0xE0 && modrm <= 0xE4)) ||
           (esc == 7 && modrm == 0xE0);
}

#include "fptrans.c"
