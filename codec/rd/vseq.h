/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * vseq.h - Bildgroesse, Bildrate und Punktform aus den Koepfen im Bildstrom
 * selbst, fuer Behaelter, die sie nicht nennen (FLV.RDR, TS.RDR, MPEG.RDR,
 * docs/MEDIEN.md): MPEG-2, H.264, HEVC. Nach ITU-T H.262, H.264 und H.265.
 * Braucht u8, u32, RD_FAR und muldiv.
 */
struct vseq {
    u32 w, h, fnum, fden, anum, aden;   /* 0 = steht nicht da                */
};
struct vbits {
    const u8 RD_FAR *p;
    unsigned n, i;                      /* Byte insgesamt, naechstes         */
    u8  c, k, z;                        /* angefangenes, Bit darin, Nullen   */
};
static unsigned vbit(struct vbits RD_FAR *b)
{
    if (!b->k) {
        if (b->z >= 2 && b->i < b->n && b->p[b->i] == 3) {  /* 00 00 03      */
            b->i++;
            b->z = 0;
        }
        b->c = b->i < b->n ? b->p[b->i] : 0;
        b->i++;
        b->z = b->c ? 0 : (u8)(b->z + 1 & 127);
        b->k = 8;
    }
    b->k--;
    return b->c >> b->k & 1;
}
static u32 vget(struct vbits RD_FAR *b, unsigned n)
{
    u32 v = 0;
    while (n--)
        v = v << 1 | vbit(b);
    return v;
}
static u32 vue(struct vbits RD_FAR *b)  /* ue(v)                             */
{
    unsigned n = 0;
    while (n < 32 && b->i <= b->n && !vbit(b))
        n++;
    return n > 31 ? 0 : ((u32)1 << n) - 1 + vget(b, n);
}
static void vinit(struct vbits RD_FAR *b, const u8 RD_FAR *p, unsigned n)
{
    b->p = p;
    b->n = n;
    b->i = 0;
    b->k = b->z = 0;
}
static u32 vcut(u32 v, u32 a, u32 b, unsigned sh)       /* v - (a + b) << sh */
{
    a = a + b << sh;
    return a < v ? v - a : v;
}
/* SPS ab dem Byte hinter dem Kopf der NAL */
static int vsps264(struct vseq RD_FAR *q, const u8 RD_FAR *p, unsigned n)
{
    static const u8 RD_FAR sar[] = { 1,1, 1,1, 12,11, 10,11, 16,11, 40,33, 24,11, 20,11, 32,11,
                                     80,33, 18,11, 15,11, 64,33, 160,99, 4,3, 3,2, 2,1 };
    struct vbits b;
    unsigned pr, c = 1, i, j, k, last, next, frm;
    u32 a, d, e;
    vinit(&b, p, n);
    pr = (unsigned)vget(&b, 8);
    vget(&b, 16);
    vue(&b);
    if (pr == 100 || pr == 110 || pr == 122 || pr == 244 || pr == 44 || pr == 83 || pr == 86 ||
        pr == 118 || pr == 128 || pr == 138 || pr == 139 || pr == 134 || pr == 135) {
        c = (unsigned)vue(&b);
        if (c == 3)
            vbit(&b);
        vue(&b);
        vue(&b);
        vbit(&b);
        if (vbit(&b))
            for (i = 0; i < (c == 3 ? 12 : 8); i++)
                if (vbit(&b))
                    for (j = 0, last = next = 8, k = i < 6 ? 16 : 64; j < k; j++) {
                        if (next) {
                            a = vue(&b);        /* se(v)                     */
                            next = last + (a & 1 ? (unsigned)(a + 1 >> 1) : 0U - (unsigned)(a >> 1)) & 255;
                        }
                        if (next)
                            last = next;
                    }
    }
    vue(&b);
    a = vue(&b);
    if (!a)
        vue(&b);
    else if (a == 1) {
        vbit(&b);
        vue(&b);
        vue(&b);
        for (a = vue(&b); a && b.i <= n; a--)
            vue(&b);
    }
    vue(&b);
    vbit(&b);
    a = vue(&b) + 1 << 4;
    d = vue(&b) + 1 << 4;
    frm = vbit(&b);
    if (!frm) {
        d <<= 1;
        vbit(&b);
    }
    vbit(&b);
    if (vbit(&b)) {
        e = vue(&b);
        a = vcut(a, e, vue(&b), c == 1 || c == 2);
        e = vue(&b);
        d = vcut(d, e, vue(&b), (c == 1) + !frm);
    }
    if (b.i > n || !a || !d || a > 8192 || d > 8192)
        return 0;
    q->w = a;
    q->h = d;
    if (!vbit(&b))                      /* VUI                               */
        return 1;
    if (vbit(&b)) {
        i = (unsigned)vget(&b, 8);
        if (i == 255) {
            q->anum = vget(&b, 16);
            q->aden = vget(&b, 16);
        } else if (i < 17) {
            q->anum = sar[i << 1];
            q->aden = sar[(i << 1) + 1];
        }
        if (!q->anum || !q->aden)
            q->anum = q->aden = 0;
    }
    if (vbit(&b))
        vbit(&b);
    if (vbit(&b)) {
        vget(&b, 4);
        if (vbit(&b))
            vget(&b, 24);
    }
    if (vbit(&b)) {
        vue(&b);
        vue(&b);
    }
    if (vbit(&b)) {
        a = vget(&b, 32);
        d = vget(&b, 32);
        if (b.i <= n && a && d && a < 0x40000000UL) {
            q->fnum = d;
            q->fden = a << 1;
        }
    }
    return 1;
}
/* SPS von HEVC, ab dem Byte hinter dem Kopf (2 Byte) */
static int vsps265(struct vseq RD_FAR *q, const u8 RD_FAR *p, unsigned n)
{
    struct vbits b;
    unsigned sub, i, c, f;
    u32 a, d, e;
    vinit(&b, p, n);
    vget(&b, 4);
    sub = (unsigned)vget(&b, 3);
    vbit(&b);
    vget(&b, 32);
    vget(&b, 32);
    vget(&b, 32);
    if (sub) {
        f = (unsigned)vget(&b, 16);
        for (i = 0; i < sub; i++, f <<= 2) {
            if (f & 0x8000U) {
                vget(&b, 32);
                vget(&b, 32);
                vget(&b, 24);
            }
            if (f & 0x4000)
                vget(&b, 8);
        }
    }
    vue(&b);
    c = (unsigned)vue(&b);
    if (c == 3)
        vbit(&b);
    a = vue(&b);
    d = vue(&b);
    if (vbit(&b)) {
        e = vue(&b);
        a = vcut(a, e, vue(&b), c == 1 || c == 2);
        e = vue(&b);
        d = vcut(d, e, vue(&b), c == 1);
    }
    if (b.i > n || !a || !d || a > 8192 || d > 8192)
        return 0;
    q->w = a;
    q->h = d;
    return 1;
}
/* Folgekopf von MPEG-1/-2 ab dem Byte hinter 00 00 01 B3; mp2: Seitenverhaeltnis
   des ganzen Bilds statt eines Punktes */
static int vseqmpg(struct vseq RD_FAR *q, const u8 RD_FAR *p, unsigned n, int mp2)
{
    unsigned a, c;
    if (n < 8)
        return 0;
    q->w = (unsigned)p[0] << 4 | p[1] >> 4;
    q->h = (unsigned)(p[1] & 15) << 8 | p[2];
    a = p[3] >> 4;
    c = p[3] & 15;
    if (!q->w || !q->h || !c || c > 8)
        return 0;
    q->fden = c == 1 || c == 4 || c == 7 ? 1001 : 1;
    q->fnum = c == 1 ? 24000UL : c == 2 ? 24 : c == 3 ? 25 : c == 4 ? 30000UL : c == 5 ? 30 :
              c == 6 ? 50 : c == 7 ? 60000UL : 60;
    if (mp2 && a >= 2 && a <= 4) {
        q->anum = muldiv(q->h, a == 2 ? 4 : a == 3 ? 16 : 221, 1);
        q->aden = muldiv(q->w, a == 2 ? 3 : a == 3 ? 9 : 100, 1);
    }
    return 1;
}
/* VOL von MPEG-4 Visual ab dem Byte hinter 00 00 01 2x */
static int vvolm4v(struct vseq RD_FAR *q, const u8 RD_FAR *p, unsigned n)
{
    static const u8 RD_FAR sar[] = { 1,1, 12,11, 10,11, 16,11, 40,33 };
    struct vbits b;
    unsigned i, a;
    u32 r, w, h;
    vinit(&b, p, n);
    vget(&b, 9);
    if (vbit(&b))
        vget(&b, 7);
    a = (unsigned)vget(&b, 4);
    if (a == 15) {
        q->anum = vget(&b, 8);
        q->aden = vget(&b, 8);
    } else if (a && a < 6) {
        q->anum = sar[a - 1 << 1];
        q->aden = sar[(a - 1 << 1) + 1];
    }
    if (vbit(&b)) {
        vget(&b, 3);
        if (vbit(&b))
            for (i = 0; i < 79; i++)
                vbit(&b);
    }
    if (vget(&b, 2))                    /* nur Rechtecke                     */
        return 0;
    vbit(&b);
    r = vget(&b, 16);
    vbit(&b);
    if (vbit(&b)) {
        for (i = 1; i < 16 && (u32)1 << i < r; i++)
            ;
        h = vget(&b, i);
        if (h) {
            q->fnum = r;
            q->fden = h;
        }
    }
    vbit(&b);
    w = vget(&b, 13);
    vbit(&b);
    h = vget(&b, 13);
    if (b.i > n || !w || !h)
        return 0;
    q->w = w;
    q->h = h;
    return 1;
}
/* Folgekopf von VC-1 (Advanced) ab dem Byte hinter 00 00 01 0F */
static int vseqvc1(struct vseq RD_FAR *q, const u8 RD_FAR *p, unsigned n)
{
    struct vbits b;
    vinit(&b, p, n);
    if (vget(&b, 2) != 3)
        return 0;
    vget(&b, 14);
    q->w = vget(&b, 12) + 1 << 1;
    q->h = vget(&b, 12) + 1 << 1;
    return b.i <= n;
}
/* naechster Startcode ab i: Stelle des Bytes dahinter, n = keiner */
static unsigned vcode(const u8 RD_FAR *p, unsigned i, unsigned n)
{
    for (; i + 3 < n; i++)
        if (p[i + 2] == 1 && !p[i + 1] && !p[i])
            return i + 3;
    return n;
}
/* Koepfe im Bildstrom mit Startcodes suchen; 1 = Groesse gefunden */
static int vfind(struct vseq RD_FAR *q, u32 fmt, const u8 RD_FAR *p, unsigned n)
{
    unsigned i, j, k;
    for (i = vcode(p, 0, n); i < n; i = vcode(p, i, n)) {
        k = p[i];
        if (fmt == CODEC_ID('h','2','6','4')) {
            if ((k & 0x9F) == 7 && vsps264(q, p + i + 1, n - i - 1))
                return 1;
        } else if (fmt == CODEC_ID('h','e','v','c')) {
            if ((k >> 1 & 63) == 33 && vsps265(q, p + i + 2, n - i > 2 ? n - i - 2 : 0))
                return 1;
        } else if (fmt == CODEC_ID('m','p','4','v')) {
            if ((k & 0xF0) == 0x20 && vvolm4v(q, p + i + 1, n - i - 1))
                return 1;
        } else if (fmt == CODEC_ID('w','v','c','1')) {
            if (k == 0x0F && vseqvc1(q, p + i + 1, n - i - 1))
                return 1;
        } else if (k == 0xB3) {
            j = vcode(p, i + 8, n);
            if (vseqmpg(q, p + i + 1, n - i - 1, j < n && p[j] == 0xB5))
                return 1;
        }
    }
    return 0;
}
/* uebliche Bildraten: d = Dauer eines Bilds in 100 ns */
static void vsnap(u32 d, u32 RD_FAR *fnum, u32 RD_FAR *fden)
{
    static const u32 RD_FAR r[] = { 25000UL, 1000, 24000UL, 1001, 24000UL, 1000, 30000UL, 1001,
        30000UL, 1000, 50000UL, 1000, 60000UL, 1001, 60000UL, 1000, 15000, 1000, 12500, 1000,
        12000, 1000, 10000, 1000, 15000, 1001, 20000, 1000, 5000, 1000 };
    unsigned i, k = 0;
    u32 x, e, m = 0xFFFFFFFFUL;
    for (i = 0; i < sizeof(r) / sizeof(r[0]); i += 2) {
        x = muldiv(10000000UL, r[i + 1], r[i]);
        e = x > d ? x - d : d - x;
        if (e < m) {
            m = e;
            k = i;
        }
    }
    if (m < muldiv(d, 1, 100)) {
        *fnum = r[k];
        *fden = r[k + 1];
        if (r[k + 1] == 1000) {
            *fnum = muldiv(r[k], 1, 100);
            *fden = 10;
        }
        return;
    }
    *fnum = 100000UL;                   /* sonst auf hundertstel Millisekunden */
    *fden = muldiv(d + 50, 1, 100);
    if (!*fden)
        *fden = 1;
}
