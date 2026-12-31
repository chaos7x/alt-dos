/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * pcmout.h - Ausgabe der Dekoder auf das bringen, was die Karten spielen
 * (6.9, docs/CODEC.md "Mehrkanal und hohe Abtastraten"): mehr als zwei
 * Kanaele zu Stereo mischen, Raten ueber 48 kHz halbieren (Tiefpass mit 39
 * Stuetzstellen, 50 dB), auf 16 Bit runden. Fuer WAVE.COD und AV.COD.
 *
 * Werte kommen mit 20 Bit (+-2^19), so bleibt jede Summe in 32 Bit: Gewichte
 * mit 11 Bit, ihre Betraege zusammen hoechstens 2048 (Mischen) und 3324
 * (Tiefpass).
 */
#ifndef PCMOUT_H
#define PCMOUT_H

#define PO_CH    8                      /* mehr nimmt keiner an              */
#define PO_HALF  3                      /* bis 384 kHz                       */
#define PO_N     39
#define PO_MAX   0x7FFFF
#define PO_CLIP(v) ((v) > PO_MAX ? PO_MAX : (v) < -PO_MAX - 1 ? -PO_MAX - 1 : (v))

struct po_half { int at, odd; int h[2 * PO_N]; };
struct pcmout {
    unsigned src, ch, half;             /* Kanaele vorher, nachher; so oft
                                           wird halbiert                     */
    int l[PO_CH], r[PO_CH];
    struct po_half z[2][PO_HALF];
};

/* Lautsprecher in der Reihenfolge der Kanaele, Bits wie dwChannelMask */
static unsigned po_mask(unsigned ch)
{
    static const unsigned short m[PO_CH + 1] = { 0, 4, 3, 7, 0x33, 0x37, 0x3F, 0x70F, 0x63F };
    return ch <= PO_CH ? m[ch] : 0;
}
static unsigned po_shift(unsigned rate) /* -> Halbierungen; > PO_HALF: nein  */
{
    unsigned n;
    for (n = 0; rate > 48000; n++)
        rate >>= 1;
    return n;
}
static void po_flush(struct pcmout *o)
{
    unsigned c, i, k;
    for (c = 0; c < 2; c++)
        for (i = 0; i < PO_HALF; i++) {
            o->z[c][i].at = o->z[c][i].odd = 0;
            for (k = 0; k < 2 * PO_N; k++)
                o->z[c][i].h[k] = 0;
        }
}
static int po_init(struct pcmout *o, unsigned ch, unsigned mask, unsigned rate)
{
    /* vorn 1, Mitte und hinten 0,7071, hinten Mitte 0,5 (je in 1/10000),
       der Tiefbass entfaellt */
    static const unsigned short wl[11] = { 10000, 0, 7071, 0, 7071, 0, 10000, 0, 5000, 7071, 0 },
                                wr[11] = { 0, 10000, 7071, 0, 0, 7071, 0, 10000, 5000, 0, 7071 };
    unsigned i, b, n, suml = 0, sumr = 0;
    if (!ch || ch > PO_CH)
        return 0;
    o->src = ch;
    o->ch = ch > 2 ? 2 : ch;
    o->half = po_shift(rate);
    if (o->half > PO_HALF)
        return 0;
    for (n = 0, b = mask & 0x7FF; b; b &= b - 1)
        n++;
    if (n != ch)
        mask = po_mask(ch);
    for (i = b = 0; i < ch; i++, b++) {
        while (b < 11 && !(mask >> b & 1))
            b++;
        o->l[i] = b < 11 ? wl[b] : 0;
        o->r[i] = b < 11 ? wr[b] : 0;
        suml += o->l[i];
        sumr += o->r[i];
    }
    if (suml < sumr)                    /* beide Seiten gleich laut          */
        suml = sumr;
    if (suml < 10000)
        suml = 10000;
    for (i = 0; i < ch; i++) {
        o->l[i] = o->l[i] * 2048 / (int)suml;
        o->r[i] = o->r[i] * 2048 / (int)suml;
    }
    po_flush(o);
    return 1;
}

/* ein Wert in die Stufe; jeder zweite ergibt einen -> 1, *v */
static int po_step(struct po_half *z, int *v)
{
    static const short c[10] = { 650, -207, 113, -71, 45, -29, 18, -10, 5, -2 };
    const int *p;
    int i, s;
    z->h[z->at] = z->h[z->at + PO_N] = *v;
    if (++z->at == PO_N)
        z->at = 0;
    z->odd ^= 1;
    if (z->odd)
        return 0;
    p = z->h + z->at + PO_N / 2;        /* aeltester bei at, Mitte           */
    s = p[0] * 1024 + 1024;
    for (i = 0; i < 10; i++)
        s += (p[2 * i + 1] + p[-2 * i - 1]) * c[i];
    s >>= 11;
    *v = PO_CLIP(s);
    return 1;
}

/* x = ein Wert je Kanal (20 Bit) -> Werte in 16 Bit nach q (0 oder o->ch) */
static unsigned po_put(struct pcmout *o, const int *x, short *q)
{
    int v[2];
    unsigned c, i, k = 1;
    if (o->src > 2) {
        v[0] = v[1] = 1024;
        for (i = 0; i < o->src; i++) {
            v[0] += x[i] * o->l[i];
            v[1] += x[i] * o->r[i];
        }
        v[0] >>= 11;
        v[1] >>= 11;
    } else {
        v[0] = x[0];
        v[1] = o->src == 2 ? x[1] : 0;
    }
    for (c = 0; c < o->ch; c++) {
        for (i = 0; i < o->half && (k = po_step(&o->z[c][i], &v[c])) != 0; i++)
            ;
        if (k) {
            v[c] = (v[c] + 8) >> 4;
            q[c] = (short)(v[c] > 32767 ? 32767 : v[c]);
        }
    }
    return k ? o->ch : 0;
}
#endif
