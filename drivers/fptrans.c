/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Transzendente Befehle des x87-Emulators: F2XM1, FYL2X, FPTAN, FPATAN,
 * FYL2XP1, FSINCOS, FSIN, FCOS. Wird von fpcore.c eingebunden (gleiche
 * statischen Hilfen). Eigener Code: Reihen in 96 Bit (un ohne Runden
 * zwischendurch, jeder Schritt mit Sticky-Bit), am Ende einmal auf 64
 * Bit nach RC gerundet; Abweichung zum x87 hoechstens wenige Einheiten
 * der letzten Stelle (tools/fptest.c -t).
 *
 *  sin/cos/tan: Rest modulo pi/2 exakt mit der 66-Bit-Naeherung von pi,
 *               die auch der x87 nimmt (C90FDAA2 2168C234 C), dann Taylor
 *               fuer |r| <= pi/4; ab |x| >= 2^63 C2 = 1, ST0 bleibt.
 *  atan:        Reduktion atan(z) = pi/6 + atan((sqrt3 z - 1)/(sqrt3 + z))
 *               fuer z > 2 - sqrt3, dann Reihe.
 *  log2:        x = 2^e * m, m in [sqrt2/2, sqrt2), ln m = 2 atanh((m-1)/(m+1)).
 *  2^x - 1:     expm1(x ln2) als Reihe.
 */

static const u16 kpi6[6]  = { 0x9707, 0x2DD9, 0x2C23, 0x6B9B, 0x91C1, 0x860A };
static const u16 ksq3[6]  = { 0x16B8, 0x92BA, 0x539D, 0xC265, 0xD742, 0xDDB3 };
static const u16 kp66[6]  = { 0x0000, 0xC000, 0xC234, 0x2168, 0xDAA2, 0xC90F };

#define V(i) (&f->v[i])

static void kset(un *u, const u16 *k, s32 e, int sticky)
{
    mcpy(u->m, k, 6);
    if (sticky)
        u->m[0] |= 1;
    u->e = e;
    u->s = 0;
    u->c = C_NORM;
}

static void uone(un *u)
{
    mclr(u->m, 6);
    u->m[5] = 0x8000;
    u->e = 0;
    u->s = 0;
    u->c = C_NORM;
}

static void uzero(un *u, int s)
{
    mclr(u->m, 6);
    u->e = 0;
    u->s = (u8)s;
    u->c = C_ZERO;
}

/* r = a * b mit vollen 96 Bit (r darf a oder b sein) */
static void umul(struct fctx *f, const un *a, const un *b, un *r)
{
    u16 *p = f->w, c;
    u32 t;
    int i, j;
    u8 s = a->s ^ b->s;
    s32 e = a->e + b->e + 1;
    if (a->c == C_ZERO || b->c == C_ZERO) {
        uzero(r, s);
        return;
    }
    mclr(p, 12);
    for (i = 0; i < 6; i++) {
        if (!a->m[i])
            continue;
        c = 0;
        for (j = 0; j < 6; j++) {
            t = mul16(a->m[i], b->m[j]) + p[i + j] + c;
            p[i + j] = (u16)t;
            c = (u16)(t >> 16);
        }
        p[i + 6] = c;
    }
    mcpy(r->m, p + 6, 6);
    r->s = s;
    r->e = e;
    r->c = C_NORM;
    norm(r);
    if (!mz(p, 6))
        r->m[0] |= 1;
}

/* r = a / b, 96 Bit (b != 0; r darf a oder b sein) */
static void udiv(struct fctx *f, const un *a, const un *b, un *r)
{
    u16 *rm = f->w, *dm = f->w + 7, *q = f->w + 14;
    unsigned i;
    u8 s = a->s ^ b->s;
    s32 e = a->e - b->e;
    if (a->c == C_ZERO) {
        uzero(r, s);
        return;
    }
    mcpy(rm, a->m, 6);
    rm[6] = 0;
    mcpy(dm, b->m, 6);
    dm[6] = 0;
    mclr(q, 6);
    for (i = 0; i < 96; i++) {                  /* q = floor(A * 2^95 / B) */
        shl(q, 6, 1);
        if (mcmp(rm, dm, 7) >= 0) {
            msub(rm, dm, 7);
            q[0] |= 1;
        }
        shl(rm, 7, 1);
    }
    mcpy(r->m, q, 6);
    r->s = s;
    r->e = e;
    r->c = C_NORM;
    norm(r);
    if (!mz(rm, 7))
        r->m[0] |= 1;
}

/* u /= k (kleine Ganzzahl) */
static void udivk(un *u, u16 k)
{
    u16 rem = 0;
    int i;
    if (u->c == C_ZERO)
        return;
    for (i = 5; i >= 0; i--) {
        u32 qr = div32(rem, u->m[i], k);
        u->m[i] = (u16)qr;
        rem = (u16)(qr >> 16);
    }
    if (rem)
        u->m[0] |= 1;
    norm(u);
}

/* r = a + b (neg: a - b); a und b bleiben */
static void uadd(struct fctx *f, const un *a, const un *b, un *r, int neg)
{
    ucp(V(6), a);
    ucp(V(7), b);
    if (neg)
        V(7)->s ^= 1;
    add_un(f, V(6), V(7), r);
}

/* Summand klein genug? (wird vorher noch addiert: Sticky fuer PE) */
static int tiny_term(const un *t, const un *s)
{
    return t->c == C_ZERO || t->e < s->e - 94;
}

/* v1 = sin(v0), v2 = cos(v0), |v0| <= pi/4 */
static void sincos_r(struct fctx *f)
{
    u16 n;
    umul(f, V(0), V(0), V(3));                  /* r^2                     */
    ucp(V(1), V(0));
    ucp(V(4), V(0));
    for (n = 1; n < 40; n++) {
        umul(f, V(4), V(3), V(4));
        udivk(V(4), (u16)((2 * n) * (2 * n + 1)));
        V(4)->s ^= 1;
        uadd(f, V(1), V(4), V(1), 0);
        if (tiny_term(V(4), V(1)))
            break;
    }
    uone(V(2));
    uone(V(4));
    for (n = 1; n < 40; n++) {
        umul(f, V(4), V(3), V(4));
        udivk(V(4), (u16)((2 * n - 1) * (2 * n)));
        V(4)->s ^= 1;
        uadd(f, V(2), V(4), V(2), 0);
        if (tiny_term(V(4), V(2)))
            break;
    }
}

/* v0 = |a| mod pi/2 (66-Bit-pi wie der x87), Rueckgabe Quadrant 0..3;
   danach |v0| <= pi/4 */
static int reduce(struct fctx *f, const un *a)
{
    u16 *rm = f->tq, *dm = f->w, *q = f->w + 8;
    int i, nb, quad;
    s32 sh;
    ucp(V(0), a);
    V(0)->s = 0;
    if (a->e < -1)                              /* |x| < 0.5               */
        return 0;
    /* x = A * 2^(e-63), P = D * 2^-65 (D 66 Bit): q = floor(A*2^(e+2)/D) */
    mcpy(dm, kp66, 6);                          /* D: 66 Bit ganz unten    */
    shr_jam(dm, 6, 30);
    mclr(rm, 6);
    mclr(q, 2);
    sh = a->e + 2;
    nb = 64 + (int)sh;
    for (i = 0; i < nb; i++) {
        u16 bit = 0;
        if (i < 64)
            bit = (a->m[2 + ((63 - i) >> 4)] >> ((63 - i) & 15)) & 1;
        shl(rm, 6, 1);
        rm[0] |= bit;
        shl(q, 2, 1);
        if (mcmp(rm, dm, 6) >= 0) {
            msub(rm, dm, 6);
            q[0] |= 1;
        }
    }
    quad = q[0] & 3;
    /* Rest > D/2: r - D, naechster Quadrant */
    mcpy(f->w + 16, rm, 6);
    shl(f->w + 16, 6, 1);
    if (mcmp(f->w + 16, dm, 6) > 0) {
        msub(dm, rm, 6);
        mcpy(rm, dm, 6);
        quad = (quad + 1) & 3;
        V(0)->s = 1;
    }
    mcpy(V(0)->m, rm, 6);
    V(0)->e = 95 - 65;
    V(0)->c = C_NORM;
    norm(V(0));
    return quad;
}

/* v1 = atan(v0) fuer v0 >= 0, v0 <= 1 */
static void atan01(struct fctx *f)
{
    u16 n;
    int red = 0;
    /* z > 2 - sqrt3 (0.2679...)? */
    if (V(0)->c != C_ZERO && (V(0)->e > -2 ||
        (V(0)->e == -2 && V(0)->m[5] > 0x8930))) {
        kset(V(5), ksq3, 0, 1);
        umul(f, V(5), V(0), V(3));              /* sqrt3 z                 */
        uone(V(4));
        uadd(f, V(3), V(4), V(3), 1);           /* sqrt3 z - 1             */
        uadd(f, V(5), V(0), V(4), 0);           /* sqrt3 + z               */
        udiv(f, V(3), V(4), V(0));
        red = 1;
    }
    ucp(V(1), V(0));
    if (V(0)->c != C_ZERO) {
        umul(f, V(0), V(0), V(3));
        ucp(V(4), V(0));
        for (n = 3; n < 200; n += 2) {
            umul(f, V(4), V(3), V(4));
            V(4)->s ^= 1;
            ucp(V(2), V(4));
            udivk(V(2), n);
            uadd(f, V(1), V(2), V(1), 0);
            if (tiny_term(V(2), V(1)))
                break;
        }
    }
    if (red) {
        kset(V(5), kpi6, -1, 1);
        uadd(f, V(1), V(5), V(1), 0);
    }
}

/* v1 = 2 atanh(v0) = ln((1+s)/(1-s)) */
static void atanh2(struct fctx *f)
{
    u16 n;
    ucp(V(1), V(0));
    if (V(0)->c != C_ZERO) {
        umul(f, V(0), V(0), V(3));
        ucp(V(4), V(0));
        for (n = 3; n < 200; n += 2) {
            umul(f, V(4), V(3), V(4));
            ucp(V(2), V(4));
            udivk(V(2), n);
            uadd(f, V(1), V(2), V(1), 0);
            if (tiny_term(V(2), V(1)))
                break;
        }
    }
    if (V(1)->c != C_ZERO)
        V(1)->e++;
}

/* Ergebnis runden und nach ST(i) */
static void tput(struct fctx *f, int i, un *u)
{
    rnd(f, u, 64, -16382, 16383, 1);
    if (!blocked(f))
        putun(f, i, u);
}

/* Operanden holen: 1 = erledigt (Stapelfehler/NaN/ungueltig) */
static int tget1(struct fctx *f)
{
    un *a = &f->a;
    if (getst(f, 0, a)) {
        if (f->cw & FX_IE)
            setreg(f, 0, &indef);
        return 1;
    }
    if (a->c == C_BAD || a->c == C_NAN) {
        if (a->c == C_BAD) {
            f->x |= FX_IE;
            un_nan(&f->r_, 1);
        } else
            nan2(f, a, 0, &f->r_);
        if (!blocked(f))
            putun(f, 0, &f->r_);
        return 1;
    }
    return (f->x & FX_DE) && !(f->cw & FX_DE);
}

static int tget2(struct fctx *f)
{
    un *a = &f->a, *b = &f->b;
    if (getst(f, 0, a) | getst(f, 1, b)) {
        if (f->cw & FX_IE) {
            setreg(f, 1, &indef);
            pop(f);
        }
        return 1;
    }
    if (pre2(f, a, b, &f->r_)) {
        if (!blocked(f)) {
            putun(f, 1, &f->r_);
            pop(f);
        }
        return 1;
    }
    return 0;                                   /* DE prueft der Aufrufer  */
}

/* unmaskiertes DE: Befehl bricht ab (nach den Pruefungen auf IE) */
static int dechk(struct fctx *f)
{
    return (f->x & FX_DE) && !(f->cw & FX_DE);
}

/* Ergebnis von ST1-Befehlen (FYL2X, FPATAN, FYL2XP1): ST1 = u, pop */
static void tput1(struct fctx *f, un *u, int exact)
{
    if (exact)
        f->c1 = 0;
    else
        rnd(f, u, 64, -16382, 16383, 1);
    if (!blocked(f)) {
        putun(f, 1, u);
        pop(f);
    }
}

static void tinval1(struct fctx *f)
{
    f->x |= FX_IE;
    f->x &= ~FX_DE;
    if (!blocked(f)) {
        setreg(f, 1, &indef);
        pop(f);
    }
}

/* log2(x) fuer x > 0 endlich nach v1 */
static void log2x(struct fctx *f, const un *x)
{
    s32 e = x->e;
    ucp(V(0), x);
    V(0)->e = 0;                                /* m in [1, 2)             */
    if (V(0)->m[5] > 0xB504 || (V(0)->m[5] == 0xB504 && V(0)->m[4] >= 0xF334)) {
        V(0)->e = -1;                           /* m > sqrt2: m/2          */
        e++;
    }
    uone(V(4));
    uadd(f, V(0), V(4), V(5), 1);               /* m - 1                   */
    uadd(f, V(0), V(4), V(4), 0);               /* m + 1                   */
    udiv(f, V(5), V(4), V(0));
    atanh2(f);                                  /* ln m                    */
    kset(V(5), kl2e, 0, 1);
    umul(f, V(1), V(5), V(1));                  /* log2 m                  */
    if (e) {
        un *t = V(5);
        s32 ae = e < 0 ? -e : e;
        mclr(t->m, 6);
        t->m[0] = (u16)ae;
        t->m[1] = (u16)(ae >> 16);
        t->s = e < 0;
        t->e = 95;
        norm(t);
        uadd(f, t, V(1), V(1), 0);
    }
    if (V(1)->c == C_NORM)
        V(1)->m[0] |= 1;                        /* x87: immer ungenau (PE) */
}

void fx_trans(struct fctx *f, int k)
{
    un *a = &f->a, *b = &f->b;
    int q;
    switch (k) {
    case 0:                                     /* F2XM1                   */
        if (tget1(f))
            return;
        if (a->c == C_ZERO)
            return;
        if (a->c == C_INF) {                    /* +inf, -inf -> -1        */
            if (a->s) {
                uone(V(1));
                V(1)->s = 1;
                putun(f, 0, V(1));
            }
            return;
        }
        if (a->e >= 0 && !(a->e == 0 && a->m[5] == 0x8000 && mz(a->m, 5))) {
            f->x |= FX_PE;                      /* |x| > 1: undefiniert;   */
            return;                             /* der x87 laesst ST0 so   */
        }
        kset(V(5), kln2, -1, 1);
        umul(f, a, V(5), V(0));                 /* t = x ln2               */
        ucp(V(1), V(0));
        ucp(V(4), V(0));
        {
            u16 n;
            for (n = 2; n < 60; n++) {
                umul(f, V(4), V(0), V(4));
                udivk(V(4), n);
                uadd(f, V(1), V(4), V(1), 0);
                if (tiny_term(V(4), V(1)))
                    break;
            }
        }
        tput(f, 0, V(1));
        return;
    case 1:                                     /* FYL2X: ST1 * log2 ST0   */
    case 9:                                     /* FYL2XP1                 */
        if (tget2(f))
            return;
        if (k == 1) {
            if (a->s && a->c != C_ZERO) {       /* x < 0                   */
                tinval1(f);
                return;
            }
            if (a->c == C_ZERO) {
                if (b->c == C_ZERO) {
                    tinval1(f);
                    return;
                }
                if (b->c != C_INF)
                    f->x |= FX_ZE;              /* y * -inf                */
                ucp(V(1), b);
                V(1)->c = C_INF;
                V(1)->s ^= 1;
                f->x &= ~FX_DE;
                tput1(f, V(1), 1);
                return;
            }
            if (a->c == C_INF) {
                if (b->c == C_ZERO) {
                    tinval1(f);
                    return;
                }
                ucp(V(1), b);
                V(1)->c = C_INF;
                tput1(f, V(1), 1);
                return;
            }
            /* x = 1? */
            if (a->e == 0 && a->m[5] == 0x8000 && mz(a->m, 5)) {
                if (b->c == C_INF) {
                    tinval1(f);
                    return;
                }
                uzero(V(1), b->s ^ 1);
                if (CW_RC(f) != 1)
                    V(1)->s = b->s;
                tput1(f, V(1), 1);
                return;
            }
            if (dechk(f))
                return;
            if (b->c == C_INF || b->c == C_ZERO) {
                /* y * log2 x: Vorzeichen von log2 x */
                int neg = a->e < 0;
                ucp(V(1), b);
                V(1)->s ^= (u8)neg;
                tput1(f, V(1), 1);
                return;
            }
            log2x(f, a);
        } else {
            if (a->c == C_INF && !a->s) {       /* y * log2(+inf)          */
                if (b->c == C_ZERO) {
                    tinval1(f);
                    return;
                }
                ucp(V(1), b);
                V(1)->c = C_INF;
                tput1(f, V(1), 1);
                return;
            }
            if (a->c == C_INF || (a->s && a->c != C_ZERO && a->e >= 0)) {
                /* ausserhalb des Bereichs: wie der x87 ungueltig */
                tinval1(f);
                return;
            }
            if (a->c == C_ZERO) {
                if (b->c == C_INF) {
                    tinval1(f);
                    return;
                }
                if (dechk(f))
                    return;
                uzero(V(1), a->s ^ b->s);
                tput1(f, V(1), 1);
                return;
            }
            if (dechk(f))
                return;
            if (b->c == C_INF || b->c == C_ZERO) {
                ucp(V(1), b);
                V(1)->s ^= a->s;
                tput1(f, V(1), 1);
                return;
            }
            /* ln(1+x) = 2 atanh(x / (2 + x)) */
            uone(V(4));
            V(4)->e = 1;
            uadd(f, V(4), a, V(4), 0);
            udiv(f, a, V(4), V(0));
            atanh2(f);
            kset(V(5), kl2e, 0, 1);
            umul(f, V(1), V(5), V(1));
        }
        umul(f, V(1), b, V(1));
        tput1(f, V(1), 0);
        return;
    case 3:                                     /* FPATAN: atan(ST1/ST0)   */
        if (tget2(f))
            return;
        {
            int sy = b->s, sx = a->s, big = 0;
            if (dechk(f))
                return;
            if (b->c == C_ZERO) {
                if (!sx) {
                    uzero(V(1), sy);
                    tput1(f, V(1), 1);
                    return;
                }
                kset(V(1), kpi, 1, 1);          /* +-pi                    */
                V(1)->s = (u8)sy;
                tput1(f, V(1), 0);
                return;
            }
            if (a->c == C_ZERO || (b->c == C_INF && a->c != C_INF)) {
                kset(V(1), kpi, 0, 1);          /* +-pi/2                  */
                V(1)->s = (u8)sy;
                tput1(f, V(1), 0);
                return;
            }
            if (b->c == C_INF) {                /* beide unendlich         */
                kset(V(1), kpi, -1, 1);         /* pi/4                    */
                if (sx) {                       /* 3pi/4                   */
                    kset(V(2), kpi, 1, 1);
                    uadd(f, V(2), V(1), V(1), 1);
                }
                V(1)->s = (u8)sy;
                tput1(f, V(1), 0);
                return;
            }
            if (a->c == C_INF) {
                if (!sx) {
                    uzero(V(1), sy);
                    tput1(f, V(1), 1);
                    return;
                }
                kset(V(1), kpi, 1, 1);
                V(1)->s = (u8)sy;
                tput1(f, V(1), 0);
                return;
            }
            /* |y| <= |x| ? */
            if (b->e > a->e || (b->e == a->e && mcmp(b->m, a->m, 6) > 0))
                big = 1;
            if (big)
                udiv(f, a, b, V(0));
            else
                udiv(f, b, a, V(0));
            V(0)->s = 0;
            if (V(0)->e >= 0)                   /* genau 1                 */
                kset(V(1), kpi, -1, 1);
            else
                atan01(f);
            if (big) {                          /* pi/2 - t                */
                kset(V(2), kpi, 0, 1);
                uadd(f, V(2), V(1), V(1), 1);
            }
            if (sx) {                           /* pi - t                  */
                kset(V(2), kpi, 1, 1);
                uadd(f, V(2), V(1), V(1), 1);
            }
            V(1)->s = (u8)sy;
            tput1(f, V(1), 0);
        }
        return;
    case 2:                                     /* FPTAN                   */
    case 11:                                    /* FSINCOS                 */
    case 14:                                    /* FSIN                    */
    case 15:                                    /* FCOS                    */
        if (empty(f, 0)) {
            stackfault(f, 0);
            if (!(f->cw & FX_IE))
                return;
            setreg(f, 0, &indef);
            if (k == 2 || k == 11) {
                dectop(f);
                setreg(f, 0, &indef);
            }
            return;
        }
        if ((k == 2 || k == 11) && !empty(f, 7)) {
            stackfault(f, 1);
            if (!(f->cw & FX_IE))
                return;
            setreg(f, 0, &indef);
            dectop(f);
            setreg(f, 0, &indef);
            return;
        }
        if (tget1(f)) {
            if ((k == 2 || k == 11) && !blocked(f)) {
                ucp(V(1), &f->r_);              /* NaN doppelt             */
                dectop(f);
                putun(f, 0, V(1));
            }
            return;
        }
        if (a->c == C_INF) {
            f->x |= FX_IE;
            if (blocked(f))
                return;
            setreg(f, 0, &indef);
            if (k == 2 || k == 11) {
                dectop(f);
                setreg(f, 0, &indef);
            }
            return;
        }
        f->sw &= ~FX_C2;
        if (a->c == C_NORM && a->e >= 63) {     /* ausserhalb: C2          */
            f->sw |= FX_C2;
            f->x &= ~FX_DE;
            return;
        }
        if (a->c == C_ZERO) {
            if (k == 15) {
                uone(V(1));
                putun(f, 0, V(1));
            } else if (k == 2 || k == 11) {
                ucp(V(1), a);
                uone(V(2));
                if (k == 11) {                  /* ST1 = sin, ST0 = cos    */
                    putun(f, 0, V(1));
                    dectop(f);
                    putun(f, 0, V(2));
                } else {
                    dectop(f);
                    putun(f, 0, V(2));
                }
            }
            return;
        }
        if (a->e <= -69) {                      /* x87: sin = tan = x,     */
            ucp(V(1), a);                       /* cos = 1, nur PE (gemessen) */
            if (k != 15)
                rnd(f, V(1), 64, -16382, 16383, 1);
            f->x |= FX_PE;
            if (k != 15 && V(1)->c == C_NORM && !(V(1)->m[5] & 0x8000))
                f->x |= FX_UE;
            f->c1 = 0;
            uone(V(2));
            if (blocked(f))
                return;
            if (k == 15)
                putun(f, 0, V(2));
            else {
                putun(f, 0, V(1));
                if (k != 14) {
                    dectop(f);
                    putun(f, 0, V(2));
                }
            }
            return;
        }
        q = reduce(f, a);
        sincos_r(f);
        /* sin x = s(q) * (q gerade ? sin r : cos r) */
        if (q & 1) {
            ucp(V(5), V(1));
            ucp(V(1), V(2));
            ucp(V(2), V(5));
            V(2)->s ^= 1;                       /* cos(r + pi/2) = -sin r  */
        }
        if (q & 2) {
            V(1)->s ^= 1;
            V(2)->s ^= 1;
        }
        if (a->s)
            V(1)->s ^= 1;                       /* sin ungerade            */
        if (k == 14) {
            tput(f, 0, V(1));
        } else if (k == 15) {
            tput(f, 0, V(2));
        } else if (k == 11) {
            un *c = &f->t2;
            ucp(c, V(2));
            tput(f, 0, V(1));
            if (blocked(f))
                return;
            {
                u16 x1 = f->x;
                u8 c1 = f->c1;
                rnd(f, c, 64, -16382, 16383, 1);
                f->x |= x1;
                if (!blocked(f)) {
                    dectop(f);
                    putun(f, 0, c);
                }
                (void)c1;
            }
        } else {                                /* tan = sin / cos         */
            if (V(0)->e < -40 && !q) {          /* winzig: r + r^3/3 direkt, */
                umul(f, V(0), V(3), V(4));      /* sonst kuerzt sich das   */
                udivk(V(4), 3);                 /* Sticky beider weg       */
                uadd(f, V(0), V(4), V(1), 0);
                if (a->s)
                    V(1)->s ^= 1;
            } else
                udiv(f, V(1), V(2), V(1));
            tput(f, 0, V(1));
            if (!blocked(f)) {
                uone(V(2));
                dectop(f);
                putun(f, 0, V(2));
            }
        }
        return;
    }
}
