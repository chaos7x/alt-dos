/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mxf.c - Dateileser MXF.RDR (codec/reader.h 1.2, docs/MEDIEN.md): Aufnahmen aus
 * Kameras und Schnittplaetzen (XDCAM, P2, IMX, DNxHD, ProRes ...). Nach SMPTE
 * ST 377-1 (Aufbau), ST 379-2 (Generic Container), ST 390 (OP-Atom), ST 382
 * (Ton) und ST 386 (D-10); Kennungen nachgelesen in FFmpeg (mxfdec.c, mxf.c).
 *
 * Bild und Ton liegen je Bild abwechselnd (OP1a) oder am Stueck in einem Clip
 * (OP-Atom); beide Arten gehen auch gemischt. Gesprungen wird ueber die
 * Indextabellen, die in der Datei bleiben: hier stehen nur ihre Stellen und ein
 * Ausschnitt von 128 Bildern. Fehlen sie oder passen sie nicht, laeuft der Leser
 * die Datei ab. Der Timecode kommt aus dem Material-Paket, sonst vom Band.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef signed char s8;
typedef cod_u32 u32;
typedef unsigned short u16;
#define ID CODEC_ID
#include "vseq.h"
#include "avcihdr.h"

#define NONE    0xFFFFFFFFUL
#define NEG(x)  ((x) & 0x80000000UL)
#define NTRK    18
#define NPART   384
#define NSEG    384
#define NENT    128
#define NOBJ    136
#define NREF    200
#define HEAD    1024

/* Zaehlweise der Bilder */
#define M_ALL   0                       /* jedes fuer sich                   */
#define M_GOP   1                       /* MPEG-2: Nummer in der Bildgruppe  */
#define M_TAB   2                       /* Reihenfolge aus der Indextabelle  */
#define M_DTS   3                       /* nur die der Datei bekannt         */

struct trk {
    u8  kind, aes, clip, seen;          /* RK_*; 1 = AES3 in 32 Bit (D-10)   */
    u32 num;                            /* die letzten 4 Byte des Schluessels */
    u32 format, dur, fnum, fden;        /* Laenge in Einheiten von fnum/fden */
    u32 rate, cnt;                      /* Ton: laufende Zahl der Werte      */
    u16 chans, bits, align;
    u32 at, len;                        /* Clip: Inhalt                      */
    u32 cu;                             /* Clip: naechstes Bild bzw. Byte    */
};
struct part { u32 pos, off; u16 sid; }; /* erstes Stueck, Stelle im Strom    */
struct seg  { u32 at, start, dur, cbe; u16 esz, sid; };
/* waehrend des Oeffnens: die Saetze der Kopfdaten, die etwas sagen */
struct uid { u32 a, b; };
struct obj {
    u8  type, n;                        /* letztes Byte der Art; Verweise    */
    u16 ref;
    struct uid id;
    u32 v[12];
};
#include "rdfile.h"
struct st {
    u32 end, base, foot;                /* base: so viel steht davor         */
    u16 ntrk, np, ns, bsid;
    struct trk t[NTRK];
    struct vseq v;
    u32 w, h, dw, dh, asp, asq;         /* gespeichert, gezeigt, Seiten      */
    u32 lab;                            /* Bildformat: Byte 12-15            */
    u8  intl, mode, vclip, strm;        /* strm: mehrere Bilder je Stueck    */
    u32 tcode, tcflags, org;            /* org: so viele Bilder Vorlauf      */
    /* ein Stueck der Datei */
    u32 pos;                            /* naechstes                         */
    u32 kpos, pay, left, n;             /* Schluessel, Inhalt; Bildnummer    */
    u32 gop, pts;
    u16 cur, hn;                        /* Spur; Byte in b                   */
    u8  start, key, gone, lax;
    /* Index: Bilder lo bis hi - 1 */
    u32 itot, lo, hi, csize;            /* csize: Bild im Clip ohne Index    */
    s8  to[NENT], kf[NENT];
    u8  fl[NENT];
    u32 eo[NENT];
    union {
        struct {
            struct part p[NPART];
            struct seg  s[NSEG];
        } x;
        struct {
            struct obj o[NOBJ];
            struct uid r[NREF];
            u16 no, nr;
        } m;
    } u;
    u8  b[HEAD];
    struct rdfile f;
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static unsigned b2(const u8 RD_FAR *p) { return (unsigned)p[0] << 8 | p[1]; }
static u32 b4(const u8 RD_FAR *p) { return (u32)b2(p) << 16 | b2(p + 2); }
/* 8 Byte, zu gross oder unbekannt: NONE */
static u32 b8(const u8 RD_FAR *p) { return b4(p) ? NONE : b4(p + 4); }
static u32 rat(u32 a, u32 b, u32 c) { return c ? muldiv(a, b, c) : 0; }

/* Schluessel und Laenge bei pos: 0 = keins. s->b hat danach den Schluessel */
#define K_ESS   1
#define K_META  2                       /* Kopfdaten                         */
#define K_IDX   3
#define K_PART  4
#define K_FILL  5
#define K_RIP   6
#define K_ELSE  7
static int klv(S *s, u32 pos)
{
    BUF *b = s->b;
    unsigned i, n;
    u32 l;
    if (pos >= s->end || rdf(s, pos, b, 25) < 17 ||
        (b4(b) != 0x060E2B34UL && (!s->lax || b[16] != 0x88)))
        return 0;
    s->kpos = pos;
    l = b[16];
    n = 0;
    if (l & 0x80) {
        n = (unsigned)l & 0x7F;
        if (n > 8)
            return 0;
        for (i = 0, l = 0; i < n; i++) {
            if (l >> 24)
                l = NONE;
            else
                l = l << 8 | b[17 + i];
        }
    }
    s->pay = pos + 17 + n;
    if (s->pay >= s->end)
        return 0;
    if (l > s->end - s->pay)            /* abgeschnitten                     */
        l = s->end - s->pay;
    s->left = l;
    s->pos = s->pay + l;
    if (b[0] != 6 || b4(b) != 0x060E2B34UL)
        return K_ELSE;                  /* Avid: Eigenes in den Kopfdaten    */
    if (b[4] == 1 && b[5] == 2)
        return (b4(b + 8) == 0x0D010301UL || b4(b + 8) == 0x0E040301UL) ? K_ESS : K_ELSE;
    if (b[4] == 1 && b[5] == 1 && b4(b + 8) == 0x03010210UL)
        return K_FILL;
    if (b[4] == 2 && b4(b + 8) == 0x0D010201UL) {
        if (b[5] == 0x53 && b[13] == 0x10)
            return K_IDX;
        if (b[13] == 0x11)
            return K_RIP;
        return b[13] >= 2 && b[13] <= 4 ? K_PART : K_META;      /* 5: Primer */
    }
    if (b[4] == 2 && b[5] == 0x53 && b4(b + 8) == 0x0D010101UL)
        return K_META;
    return K_ELSE;
}
/* hinter einer kaputten Stelle weitersuchen, hoechstens 4 MB */
static int again(S *s)
{
    u32 e = s->pos + 0x400000UL;
    unsigned i, n;
    s->pos++;
    while (s->pos < e) {
        n = rdf(s, s->pos, s->b, 512);
        if (n < 25)
            return 0;
        for (i = 0; i + 6 <= n; i++)
            if (s->b[i] == 6 && s->b[i + 1] == 14 && b4(s->b + i) == 0x060E2B34UL &&
                (s->b[i + 4] == 1 || s->b[i + 4] == 2)) {
                s->pos += i;
                return 1;
            }
        s->pos += n - 5;
    }
    return 0;
}

/* ---- Kopfdaten ----------------------------------------------------------- */
#define O_TRACK 0x3B                    /* v: Nummer, TrackID, Rate n, d     */
#define O_SEQ   0x0F                    /* v: Art, Laenge                    */
#define O_CLIP  0x11                    /* v: Art, Laenge, Start, Paket a, b, TrackID */
#define O_TC    0x14                    /* v: Start, Grundzahl, Drop         */
#define O_MAT   0x36                    /* Paket: v 0, 1 = Kennung           */
#define O_SRC   0x37                    /*        v 2, 3 = Beschreibung      */
#define O_MULTI 0x44
#define O_PIC   0x27                    /* Bild: v siehe set(); alle Arten   */
#define O_SND   0x42                    /* Ton                               */
#define DV_LINK 0
#define DV_CONT 1                       /* Behaelter, Byte 12-15             */
#define DV_DUR  2
#define DV_COD  3                       /* Format, Byte 8-11 und 12-15       */
#define DV_COD2 4
#define DV_W    5                       /* Ton: Rate                         */
#define DV_H    6                       /*      Kanaele                      */
#define DV_DW   7                       /*      Bit                          */
#define DV_DH   8                       /*      Byte je Wert aller Kanaele   */
#define DV_ASP  9
#define DV_ASQ  10
#define DV_LAY  11
#define MM s->u.m

static void uidof(const u8 RD_FAR *p, unsigned n, struct uid RD_FAR *q)
{
    q->a = q->b = 0;
    for (; n >= 8; n -= 8, p += 8) {
        q->a = (q->a << 5 | q->a >> 27) ^ b4(p);
        q->b = (q->b << 7 | q->b >> 25) ^ b4(p + 4);
    }
}
static void refs(S *s, struct obj RD_FAR *o, u32 at, u32 len)
{
    u32 n;
    if (len < 8 || rdf(s, at, s->b + 64, 8) < 8)
        return;
    n = b4(s->b + 64);
    if (b4(s->b + 68) != 16)
        return;
    o->ref = MM.nr;
    o->n = 0;
    for (at += 8; n && MM.nr < NREF && o->n < 255; n--, at += 16) {
        if (rdf(s, at, s->b + 64, 16) < 16)
            break;
        uidof(s->b + 64, 16, &MM.r[MM.nr++]);
        o->n++;
    }
}
static u32 num(const u8 RD_FAR *p, unsigned n)
{
    return n >= 8 ? b8(p) : n >= 4 ? b4(p) : n == 2 ? b2(p) : n ? p[0] : 0;
}
static void set(S *s, unsigned type)    /* einen Satz lesen                  */
{
    struct obj RD_FAR *o;
    BUF *b = s->b + 32;
    u32 p = s->pay, e = s->pos;
    unsigned t, n, i, d;
    switch (type) {
    case 0x28: case 0x29: case 0x51: type = O_PIC; break;
    case 0x47: case 0x48: type = O_SND; break;
    case O_TRACK: case O_SEQ: case O_CLIP: case O_TC: case O_MAT: case O_SRC:
    case O_MULTI: case O_PIC: case O_SND: break;
    default: return;
    }
    if (MM.no >= NOBJ)
        return;
    o = &MM.o[MM.no];
    for (i = 0; i < 12; i++)
        o->v[i] = 0;
    o->type = (u8)type;
    o->n = 0;
    d = type == O_PIC || type == O_SND || type == O_MULTI;
    while (e - p >= 4 && p < e) {
        if (rdf(s, p, b, 4) < 4)
            break;
        t = b2(b);
        n = b2(b + 2);
        p += 4;
        if (n > e - p)
            break;
        i = n > 32 ? 32 : n;
        if ((t == 0x4403 || t == 0x1001) && (type == O_MAT || type == O_SRC || type == O_SEQ))
            refs(s, o, p, n);
        else if (t == 0x3F01 && type == O_MULTI)
            refs(s, o, p, n);
        else if (t < 0x8000U && i && rdf(s, p, b, i) == i) {
            if (t == 0x3C0A && n == 16)
                uidof(b, 16, &o->id);
            else if (type == O_MAT || type == O_SRC) {
                if (t == 0x4401 && n == 32)
                    uidof(b, 32, (struct uid RD_FAR *)&o->v[0]);
                else if (t == 0x4701 && n == 16)
                    uidof(b, 16, (struct uid RD_FAR *)&o->v[2]);
            } else if (type == O_TRACK) {
                if (t == 0x4804)
                    o->v[0] = num(b, n);
                else if (t == 0x4801)
                    o->v[1] = num(b, n);
                else if (t == 0x4B01 && n == 8) {
                    o->v[2] = b4(b);
                    o->v[3] = b4(b + 4);
                } else if (t == 0x4803 && n == 16)
                    uidof(b, 16, (struct uid RD_FAR *)&o->v[4]);
                else if (t == 0x4B02)
                    o->v[6] = num(b, n);
            } else if (type == O_SEQ || type == O_CLIP || type == O_TC) {
                if (t == 0x0202)
                    o->v[type == O_TC ? 3 : 1] = num(b, n);
                else if (t == 0x0201 && n == 16 && type != O_TC)
                    o->v[0] = b[0] == 6 ? (b[11] == 2 ? b[12] : 9) :
                              b4(b + 8) == 0x78E1EBE1UL ? 2 : b4(b + 8) == 0x6F3C8CE1UL ? 1 : 0;
                else if (t == 0x1201)
                    o->v[2] = num(b, n);
                else if (t == 0x1101 && n == 32)
                    uidof(b, 32, (struct uid RD_FAR *)&o->v[3]);
                else if (t == 0x1102)
                    o->v[5] = num(b, n);
                else if (type == O_TC && t >= 0x1501 && t <= 0x1503)
                    o->v[t - 0x1501] = num(b, n);
            } else if (d) {
                if (t == 0x3006)
                    o->v[DV_LINK] = num(b, n);
                else if (t == 0x3004 && n == 16)
                    o->v[DV_CONT] = b4(b + 12);
                else if (t == 0x3002)
                    o->v[DV_DUR] = num(b, n);
                else if ((t == 0x3201 || t == 0x3D06) && n == 16) {
                    o->v[DV_COD] = b4(b + 8);
                    o->v[DV_COD2] = b4(b + 12);
                } else if (type == O_PIC) {
                    i = t == 0x3203 ? DV_W : t == 0x3202 ? DV_H : t == 0x3209 ? DV_DW :
                        t == 0x3208 ? DV_DH : t == 0x320C ? DV_LAY : 0;
                    if (i)
                        o->v[i] = num(b, n);
                    else if (t == 0x320E && n == 8) {
                        o->v[DV_ASP] = b4(b);
                        o->v[DV_ASQ] = b4(b + 4);
                    }
                } else if (type == O_SND) {
                    if (t == 0x3D03 && n == 8)
                        o->v[DV_W] = rat(b4(b), 1, b4(b + 4));
                    else if (t == 0x3D07)
                        o->v[DV_H] = num(b, n);
                    else if (t == 0x3D01)
                        o->v[DV_DW] = num(b, n);
                    else if (t == 0x3D0A)
                        o->v[DV_DH] = num(b, n);
                }
            }
        }
        p += n;
    }
    MM.no++;
}
static struct obj RD_FAR *find(S *s, const struct uid RD_FAR *q)
{
    unsigned i;
    for (i = 0; i < MM.no; i++)
        if (MM.o[i].id.a == q->a && MM.o[i].id.b == q->b && (q->a || q->b))
            return &MM.o[i];
    return 0;
}
/* Bestandteil k der Spur, kind = O_CLIP oder O_TC */
static struct obj RD_FAR *comp(S *s, struct obj RD_FAR *t, unsigned kind)
{
    struct obj RD_FAR *q = find(s, (struct uid RD_FAR *)&t->v[4]), RD_FAR *c;
    unsigned i;
    if (!q || q->type == kind)
        return q;
    if (q->type != O_SEQ)
        return 0;
    for (i = 0; i < q->n; i++) {
        c = find(s, &MM.r[q->ref + i]);
        if (c && c->type == kind)
            return c;
    }
    return 0;
}
static u32 format(struct obj RD_FAR *o)
{
    u32 a = o->v[DV_COD], b = o->v[DV_COD2], c = o->v[DV_CONT];
    unsigned k = (unsigned)(b >> 24);
    if (o->type == O_SND) {
        if (a == 0x04020201UL && k == 0x7E)
            return ID('p','c','m','b');
        if (a == 0x04020202UL) {
            if (k == 3) {
                k = (u16)(b >> 8);
                return k == 0x0101 ? ID('a','l','a','w') : k == 0x0201 ? ID('a','c','3',' ') :
                       k == 0x0205 || k == 0x0204 || k == 0x0206 ? ID('m','p','3',' ') :
                       k == 0x0301 ? ID('a','d','t','s') : 0;
            }
            return k == 4 ? ID('a','d','t','s') : 0;
        }
        if (c >> 16 == 0x0204 && !a)
            return ID('m','p','3',' ');
        return ID('p','c','m',' ');
    }
    if (a == 0x04010202UL) {
        if (k == 1) {
            k = (unsigned)(b >> 16) & 255;
            if (k >= 0x30 && k < 0x40)
                return ID('h','2','6','4');
            return k < 0x20 ? ID('m','p','g','2') : k < 0x30 ? ID('m','p','4','v') : 0;
        }
        if (k == 2)
            return ID('d','v','s','d');
        if (k == 4)
            return ID('w','v','c','1');
        if (k == 0x71)
            return ID('d','n','x','h');
        if (k == 3) {
            k = (unsigned)(b >> 16) & 255;
            return k == 1 ? ID('m','j','p','2') : k == 2 ? ID('d','n','x','h') :
                   k == 6 ? ID('p','r','o','r') : k == 9 ? ID('f','f','v','1') : 0;
        }
    }
    if (a == 0x04010201UL) {
        if (b == 0x01020201UL)
            return ID('v','2','1','0');
        return b == 0x01020102UL ? ID('Y','U','Y','2') : ID('U','Y','V','Y');
    }
    if (a == 0x0E040201UL)
        return b >> 16 == 0x0204 ? ID('d','n','x','h') : b >> 16 == 0x0211 ? ID('p','r','o','r') : 0;
    k = (unsigned)(c >> 16);
    if (c >> 24 != 2)
        return 0;
    k &= 255;
    return k == 1 || k == 4 ? ID('m','p','g','2') : k == 2 ? ID('d','v','s','d') :
           k == 5 ? ID('U','Y','V','Y') : k == 0x0C ? ID('m','j','p','2') :
           k == 0x10 ? ID('h','2','6','4') : k == 0x11 ? ID('d','n','x','h') :
           k == 0x12 ? ID('w','v','c','1') : k == 0x1C ? ID('p','r','o','r') :
           k == 0x23 ? ID('f','f','v','1') : 0;
}
static void addtrk(S *s, struct obj RD_FAR *pk, struct obj RD_FAR *d, int only)
{
    struct trk RD_FAR *t = &s->t[s->ntrk];
    struct obj RD_FAR *k = 0, RD_FAR *o, RD_FAR *q;
    unsigned i, c;
    if (!d || (d->type != O_PIC && d->type != O_SND) || s->ntrk >= NTRK)
        return;
    for (i = 0; i < pk->n && !k; i++) {
        o = find(s, &MM.r[pk->ref + i]);
        if (!o || o->type != O_TRACK)
            continue;
        if (d->v[DV_LINK] ? o->v[1] == d->v[DV_LINK] : only) {
            q = find(s, (struct uid RD_FAR *)&o->v[4]);
            if (!d->v[DV_LINK] && q && q->v[0] && q->v[0] != (d->type == O_PIC ? 1 : 2))
                continue;
            k = o;
        }
    }
    if (!k || !(t->format = format(d)))
        return;
    t->num = k->v[0];
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].num == t->num && t->num)
            return;
    t->fnum = k->v[2];
    t->fden = k->v[3];
    if (!t->fnum || !t->fden || NEG(t->fnum) || NEG(t->fden)) {
        t->fnum = 25;
        t->fden = 1;
    }
    while (t->fden >= 10000 || t->fnum > 200000UL) {    /* krumm geschrieben */
        t->fnum = rat(t->fnum, 1, 10);
        t->fden = rat(t->fden, 1, 10);
        if (!t->fden)
            t->fden = 1;
    }
    q = find(s, (struct uid RD_FAR *)&k->v[4]);
    t->dur = q ? q->v[1] : 0;
    if (!t->dur || t->dur == NONE)
        t->dur = d->v[DV_DUR] == NONE ? 0 : d->v[DV_DUR];
    /* Byte 14, bei einigen 15: 2 = am Stueck */
    c = (u16)d->v[DV_CONT];
    i = (unsigned)(d->v[DV_CONT] >> 16);
    t->clip = i == 0x0206 ? (c >> 8 == 2 || c >> 8 == 4) :
              i == 0x0202 || i == 0x0204 || i == 0x0210 ? (c & 255) == 2 :
              i == 0x0205 ? (c & 3) == 2 : i == 0x0201 ? 0 : c >> 8 == 2;
    if (d->type == O_SND) {
        t->kind = RK_AUDIO;
        t->rate = d->v[DV_W];
        t->chans = (u16)d->v[DV_H];
        t->bits = (u16)d->v[DV_DW];
        t->align = (u16)d->v[DV_DH];
        if (!t->rate || t->rate > 192000UL)
            t->rate = 48000UL;
        if (!t->chans || d->v[DV_H] > 32)
            t->chans = 1;
        if (!t->bits || t->bits > 32)
            t->bits = 16;
        i = (t->bits + 7 >> 3) * t->chans;
        if (t->align < i || t->align > t->chans << 2 || t->align % t->chans)
            t->align = i;
        if (t->format == ID('a','l','a','w'))
            t->align = t->chans;
        else
            t->bits = t->align / t->chans << 3;
    } else {
        t->kind = RK_VIDEO;
        if (s->w)                       /* nur ein Bild                      */
            return;
        s->org = k->v[6] < 1000 ? k->v[6] : 0;
        s->intl = d->v[DV_LAY] == 1 || d->v[DV_LAY] == 3;
        i = d->v[DV_LAY] == 1;
        s->w = d->v[DV_W];
        s->h = d->v[DV_H] << i;
        s->dw = d->v[DV_DW] ? d->v[DV_DW] : s->w;
        s->dh = d->v[DV_DH] ? d->v[DV_DH] << i : s->h;
        if (!s->w || s->w > 8192 || !s->h || s->h > 8192)
            s->w = s->h = 1;
        s->asp = d->v[DV_ASP];
        s->asq = d->v[DV_ASQ];
        s->lab = d->v[DV_COD] == 0x04010202UL ? d->v[DV_COD2] : 0;
    }
    s->ntrk++;
}
static void timecode(S *s)
{
    struct obj RD_FAR *o, RD_FAR *t, RD_FAR *c, RD_FAR *tc = 0;
    unsigned i, j, k, m;
    u32 n, add = 0, a, base;
    /* Material-Paket, dann das Band samt Einstieg, dann irgendeins */
    for (m = 0; m < 3 && !tc; m++)
        for (i = 0; i < MM.no && !tc; i++) {
            o = &MM.o[i];
            if (o->type != (m ? O_SRC : O_MAT))
                continue;
            for (j = 0; j < o->n && !tc; j++) {
                t = find(s, &MM.r[o->ref + j]);
                if (t && t->type == O_TRACK)
                    tc = comp(s, t, O_TC);
            }
            if (!tc || m != 1)
                continue;
            /* wo steigt der Film in dieses Paket ein? */
            for (k = 0, c = 0; k < MM.no; k++) {
                c = &MM.o[k];
                if (c->type == O_CLIP && c->v[3] == o->v[0] && c->v[4] == o->v[1] && c->v[2] &&
                    c->v[2] != NONE)
                    break;
            }
            if (k < MM.no)
                add = c->v[2];
        }
    if (!tc || !tc->v[1] || tc->v[1] > 120 || tc->v[0] == NONE)
        return;
    base = tc->v[1];
    n = tc->v[0] + add;
    if (n >= s->org)                    /* Vorlauf wird mitgezeigt           */
        n -= s->org;
    a = tc->v[2] && (base == 30 || base == 60) ? base == 60 ? 4 : 2 : 0;
    if (a) {                            /* ausgelassene Nummern              */
        u32 q = a == 4 ? 35964UL : 17982, r;
        r = rat(n, 1, q);
        c = 0;
        m = (unsigned)(n - muldiv(r, q, 1));
        n += muldiv(r, 9, 1) << (a == 4 ? 2 : 1);
        if (m >= a)
            n += ((m - (unsigned)a) / (a == 4 ? 3596U : 1798U)) << (a == 4 ? 2 : 1);
        s->tcflags = CTC_DROP;
    }
    s->tcflags |= CTC_VALID;
    k = (unsigned)base;
    i = (unsigned)(n - muldiv(rat(n, 1, k), k, 1));
    n = rat(n, 1, k);
    n -= muldiv(rat(n, 1, 86400UL), 86400UL, 1);
    a = rat(n, 1, 3600);
    j = (unsigned)(n - muldiv(a, 3600, 1));
    /* 50p mit 25er Timecode: der Player zaehlt jedes Bild */
    if (s->ntrk && s->t[0].kind == RK_VIDEO && rat(s->t[0].fnum, 1, s->t[0].fden) + 1 >= base << 1)
        i <<= 1;
    s->tcode = a << 24 | (u32)(j / 60) << 16 | (unsigned)(j % 60) << 8 | i;
}
/* Kopfdaten ab pos lesen und die Spuren daraus machen */
static void head(S *s, u32 pos)
{
    struct obj RD_FAR *o, RD_FAR *d;
    unsigned i, j, k, p;
    MM.no = MM.nr = 0;
    s->pos = pos;
    s->lax = 1;
    while ((k = klv(s, s->pos)) == K_META || k == K_FILL || k == K_ELSE)
        if (k == K_META && s->b[13] == 1)
            set(s, s->b[14]);
    s->lax = 0;
    for (p = O_PIC; p; p = p == O_PIC ? O_SND : 0)      /* Bild zuerst       */
        for (i = 0; i < MM.no; i++) {
            o = &MM.o[i];
            if (o->type != O_SRC || !(d = find(s, (struct uid RD_FAR *)&o->v[2])))
                continue;
            if (d->type == p)
                addtrk(s, o, d, 1);
            else if (d->type == O_MULTI)
                for (j = 0; j < d->n; j++) {
                    struct obj RD_FAR *q = find(s, &MM.r[d->ref + j]);
                    if (q && q->type == p)
                        addtrk(s, o, q, 0);
                }
        }
    timecode(s);
}

/* ---- Abschnitte und Index ------------------------------------------------ */
static void segment(S *s)
{
    struct seg RD_FAR *g = &s->u.x.s[s->ns];
    BUF *b = s->b + 32;
    u32 p = s->pay, e = s->pos, c, d;
    unsigned t, n, i;
    if (s->ns >= NSEG)
        return;
    g->at = g->start = g->dur = g->cbe = 0;
    g->esz = g->sid = 0;
    while (e - p >= 4 && p < e) {
        if (rdf(s, p, b, 16) < 4)
            break;
        t = b2(b);
        n = b2(b + 2);
        p += 4;
        switch (t) {
        case 0x3F0C: g->start = b8(b + 4); break;
        case 0x3F0D: g->dur = b8(b + 4); break;
        case 0x3F05: g->cbe = b4(b + 4); break;
        case 0x3F07: g->sid = (u16)b4(b + 4); break;
        case 0x3F0A:
            c = b4(b + 4);
            d = b4(b + 8);
            if (d < 11 || d > 255 || c > 0x100000UL || p + 8 >= e)
                break;
            g->esz = (u16)d;
            g->at = p + 8;
            if (!g->dur || g->dur > c)
                g->dur = c;
            if (muldiv(c, d, 1) > e - p - 8) {  /* laenger, als n sagen kann */
                g->dur = 0;
                break;
            }
            if (n < 65528U && muldiv(c, d, 1) + 8 > n)
                p += muldiv(c, d, 1) + 8 - n;
            break;
        }
        p += n;
    }
    if (g->start == NONE || (!g->cbe && (!g->at || !g->dur)))
        return;
    if (g->cbe)
        g->at = 0;
    if (g->dur == NONE)
        g->dur = 0;
    for (i = 0; i < s->ns; i++)         /* am Ende steht oft alles noch mal  */
        if (s->u.x.s[i].start == g->start && s->u.x.s[i].sid == g->sid) {
            if (s->u.x.s[i].dur < g->dur || (!s->u.x.s[i].dur && g->at))
                s->u.x.s[i] = *g;
            return;
        }
    s->ns++;
}
/* einen Abschnitt lesen; Ergebnis: Stelle des vorigen */
static u32 partition(S *s, u32 pos)
{
    struct part RD_FAR *p = &s->u.x.p[s->np];
    u32 prev, hb, ib, off, at, stop;
    unsigned sid, k;
    if (klv(s, pos) != K_PART || rdf(s, s->pay, s->b + 32, 64) < 64)
        return NONE;
    prev = b8(s->b + 32 + 16);
    hb = b8(s->b + 32 + 32);
    ib = b8(s->b + 32 + 40);
    off = b8(s->b + 32 + 52);
    sid = (unsigned)b4(s->b + 32 + 60);
    at = s->pos;
    if ((k = klv(s, at)) == K_FILL)
        at = s->pos;
    if (hb && hb < s->end - at && klv(s, at + hb))
        at += hb;
    stop = at + (ib == NONE ? 0 : ib);
    s->pos = at;
    for (;;) {
        k = klv(s, s->pos);
        if (k == K_IDX) {

            segment(s);
        } else if (k != K_FILL && k != K_META && !(k == K_ELSE && s->pos <= stop))
            break;
    }
    if (sid && off != NONE && k && k != K_PART && k != K_RIP && s->np < NPART) {
        p->pos = s->kpos;
        p->off = off;
        p->sid = (u16)sid;
        s->np++;
    }
    return prev == NONE ? NONE : prev + s->base;
}
static void partitions(S *s, u32 first)
{
    u32 n, l, i, st, p, q;
    unsigned k;
    s->np = s->ns = 0;
    if (s->end > 64 && rdf(s, s->end - 4, s->b, 4) == 4 && (l = b4(s->b)) < s->end && l > 32 &&
        klv(s, s->end - l) == K_RIP) {
        n = rat(s->left - 4, 1, 12);
        st = rat(n, 1, NPART) + 1;
        q = s->pay;
        for (i = 0; i < n; i += st) {
            if (rdf(s, q + (i << 3) + (i << 2), s->b, 12) < 12)
                break;
            p = b8(s->b + 4);
            if (p < s->end - s->base)
                partition(s, p + s->base);
        }
        if (st > 1 && s->foot)          /* dort steht gern der ganze Index   */
            partition(s, s->foot);
        if (s->np)
            return;
    }
    if (s->foot)                        /* sonst rueckwaerts vom Ende        */
        for (p = s->foot, k = 0; p < s->end && k < NPART - 1; k++) {
            q = partition(s, p);
            if (q >= p)
                break;
            p = q;
        }
    for (k = 0; k < s->np && s->u.x.p[k].off; k++)
        ;
    if (k == s->np)
        partition(s, first);
}
/* Bilder um x in den Ausschnitt holen; 0 = steht nicht im Index */
static int ent(S *s, u32 x)
{
    struct seg RD_FAR *g = 0;
    u32 a, i;
    unsigned k, j;
    if (x >= s->itot)
        return 0;
    if (x >= s->lo && x < s->hi && (x - s->lo >= 17 || !s->lo) &&
        (s->hi - x > 17 || s->hi == s->itot))
        return 1;
    a = x > 40 ? x - 40 : 0;
    s->lo = s->hi = a;
    for (i = a, j = 0; j < NENT && i < s->itot; i++, j++) {
        if (!g || i < g->start || i - g->start >= g->dur) {
            for (k = 0, g = 0; k < s->ns; k++)
                if (s->u.x.s[k].at && i >= s->u.x.s[k].start &&
                    i - s->u.x.s[k].start < s->u.x.s[k].dur &&
                    (s->u.x.s[k].sid == s->bsid || !s->u.x.s[k].sid)) {
                    g = &s->u.x.s[k];
                    break;
                }
        }
        s->eo[j] = NONE;
        s->to[j] = s->kf[j] = 0;
        s->fl[j] = 0;
        if (g && rdf(s, g->at + muldiv(i - g->start, g->esz, 1), s->b + 64, 11) == 11) {
            s->to[j] = (s8)s->b[64];
            s->kf[j] = (s8)s->b[65];
            s->fl[j] = s->b[66];
            s->eo[j] = b8(s->b + 67);
        }
        s->hi = i + 1;
    }
    return x < s->hi && s->eo[(unsigned)(x - s->lo)] != NONE;
}
static u32 cbe(S *s)
{
    unsigned k;
    for (k = 0; k < s->ns; k++)
        if (s->u.x.s[k].cbe && (s->u.x.s[k].sid == s->bsid || !s->u.x.s[k].sid))
            return s->u.x.s[k].cbe;
    return 0;
}
/* Stelle von Bild x (Reihenfolge der Datei) im Strom, NONE = unbekannt */
static u32 offs(S *s, u32 x)
{
    u32 c;
    if (s->itot)
        return ent(s, x) ? s->eo[(unsigned)(x - s->lo)] : NONE;
    c = cbe(s);
    if (!c && s->vclip)
        c = s->csize;
    return c ? muldiv(x, c, 1) : NONE;
}
static u32 filepos(S *s, u32 off)       /* Strom -> Datei, dort beginnt ein KLV */
{
    unsigned i, k = 0xFFFF;
    u32 p;
    for (i = 0; i < s->np; i++)
        if (s->u.x.p[i].sid == s->bsid && s->u.x.p[i].off <= off &&
            (k == 0xFFFF || s->u.x.p[i].off > s->u.x.p[k].off))
            k = i;
    if (k == 0xFFFF)
        return NONE;
    p = s->u.x.p[k].pos + (off - s->u.x.p[k].off);
    k = klv(s, p);
    return k == K_ESS || k == K_ELSE || k == K_FILL ? p : NONE;
}

/* ---- Bild ---------------------------------------------------------------- */
/* Anfang des Bilds in b (hn Byte): I-Bild? MPEG-2: Nummer dazu nach pts */
static void look(S *s)
{
    u32 f = s->t[0].format;
    unsigned i, k, c, n = s->hn, sps = 0;
    s->key = s->mode == M_ALL;
    s->pts = s->n;
    if (s->mode == M_ALL)
        return;
    for (i = vcode(s->b, 0, n); i < n; i = vcode(s->b, i, n)) {
        k = s->b[i];
        c = i + 2 < n ? b2(s->b + i + 1) : 0;
        if (f == ID('m','p','g','2')) {
            if (k == 0xB8)
                s->gop = s->n;
            else if (!k) {
                s->key = (c >> 3 & 7) == 1;
                if (s->mode == M_GOP && s->gop != NONE)
                    s->pts = s->gop + (c >> 6);
                break;
            }
        } else if (f == ID('h','2','6','4')) {
            c = k & 31;
            if (c == 7)
                sps = 1;
            else if (c == 5) {
                s->key = 1;
                break;
            } else if (c == 1 || c == 2) {
                k = i + 1 < n ? s->b[i + 1] : 0;
                /* first_mb = 0, Scheibe I */
                s->key = sps && k & 0x80 && ((k >> 4 & 7) == 3 || (k & 127) == 8);
                break;
            }
        } else if (f == ID('h','e','v','c')) {
            c = k >> 1 & 63;
            if (c < 32) {
                s->key = c >= 16 && c <= 21;
                break;
            }
        } else if (f == ID('m','p','4','v')) {
            if (k == 0xB6) {
                s->key = !(c >> 14);
                break;
            }
        } else if (k == 0x0F) {
            s->key = 1;
            break;
        }
    }
    if (s->mode == M_TAB && ent(s, s->n)) {     /* wird gezeigt als Bild ... */
        i = (unsigned)(s->n - s->lo);
        for (k = i > 16 ? i - 16 : 0; k < i + 17 && k < (unsigned)(s->hi - s->lo); k++)
            if ((int)k + s->to[k] == (int)i) {
                s->pts = s->lo + k;
                break;
            }
    }
}
/* MPEG-4 (XDCAM-Vorschau): Bilder im Stueck zaehlen */
static u32 vops(S *s, u32 p, u32 left)
{
    u32 c = 0;
    unsigned i, n;
    while (left > 3 && (n = rdf(s, p, s->b, left < HEAD ? (unsigned)left : HEAD)) > 3) {
        for (i = 0; i + 3 < n; i++)
            if (s->b[i + 2] == 1 && s->b[i + 3] == 0xB6 && !s->b[i] && !s->b[i + 1])
                c++;
        p += n - 3;
        left -= n - 3;
    }
    return c;
}
/* naechstes Bild im Clip: pay, left, n; 0 = Ende */
static int vframe(S *s)
{
    struct trk RD_FAR *t = &s->t[0];
    u32 a, b;
    s->n = t->cu;
    a = offs(s, t->cu);
    if (a >= t->len || a == NONE)
        return 0;
    b = offs(s, t->cu + 1);
    if (b > t->len || b <= a)
        b = t->len;
    t->cu++;
    s->pay = t->at + a;
    s->left = b - a;
    s->cur = 0;
    return 1;
}
static u32 t2v(S *s, struct trk RD_FAR *t, u32 cnt)     /* Werte -> Bilder   */
{
    return rat(cnt, s->t[0].fnum, muldiv(t->rate, s->t[0].fden, 1));
}
static u32 v2t(S *s, struct trk RD_FAR *t, u32 n)
{
    return rat(n << 1, muldiv(t->rate, s->t[0].fden, 1), s->t[0].fnum) + 1 >> 1;
}
/* naechstes Stueck mit Bild oder Ton, abwechselnd: cur, pay, left, n */
static int elem(S *s)
{
    unsigned i, k, best;
    u32 num, m, x;
    for (;;) {
        /* Clips: die Spur, die am weitesten zurueckliegt */
        for (i = 0, best = NTRK, m = NONE; i < s->ntrk; i++) {
            struct trk RD_FAR *t = &s->t[i];
            if (!t->clip || !t->len)
                continue;
            x = t->kind == RK_VIDEO ? t->cu : t->cu >= t->len ? NONE :
                s->t[0].kind == RK_VIDEO ? t2v(s, t, t->cnt) : t->cnt;
            if (x < m) {
                m = x;
                best = i;
            }
        }
        if (best < NTRK && (s->gone || m <= s->n)) {
            struct trk RD_FAR *t = &s->t[best];
            if (t->kind == RK_VIDEO) {
                if (vframe(s))
                    return 1;
                t->len = 0;             /* zu Ende                           */
                continue;
            }
            x = 0x6000 / t->align;
            x = muldiv(x, t->align, 1);
            s->cur = (u16)best;
            s->pay = t->at + t->cu;
            s->left = t->len - t->cu < x ? t->len - t->cu : x;
            t->cu += s->left;
            return 1;
        }
        if (s->gone)
            return 0;
        k = klv(s, s->pos);
        if (!k) {
            if (s->pos + 17 >= s->end || !again(s)) {
                s->gone = 1;
                if (best == NTRK)
                    return 0;
            }
            continue;
        }
        if (k != K_ESS || !s->left)
            continue;
        num = b4(s->b + 12);
        for (i = 0; i < s->ntrk && s->t[i].num != num; i++)
            ;
        if (i == s->ntrk || s->t[i].clip)
            continue;
        s->cur = (u16)i;
        s->t[i].aes = (num >> 24 == 0x06 || num >> 24 == 0x16) && (num >> 8 & 255) == 0x10;
        if (!i && s->t[0].kind == RK_VIDEO) {
            s->n = s->t[0].cu;
            s->t[0].cu += s->strm ? vops(s, s->pay, s->left) : 1;
        }
        return 1;
    }
}
static void rewind(S *s, u32 pos, u32 n)        /* alles auf Bild n          */
{
    unsigned i;
    s->pos = pos;
    s->gone = 0;
    s->start = 0;
    s->left = 0;
    s->n = n;
    s->gop = NONE;
    for (i = 0; i < s->ntrk; i++) {
        struct trk RD_FAR *t = &s->t[i];
        if (t->kind == RK_VIDEO) {
            t->cu = n;
            continue;
        }
        t->cnt = s->t[0].kind == RK_VIDEO ? v2t(s, t, n) : n;
        if (t->clip) {
            t->cu = muldiv(t->cnt, t->align, 1);
            if (t->cu > t->len)
                t->cu = t->len;
        }
    }
}

/* ---- Oeffnen ------------------------------------------------------------- */
static u32 sniff(const u8 RD_FAR *b, unsigned n)
{
    u32 a = b4(b), k;
    unsigned i;
    if (n < 32)
        return 0;
    if (a == 0x00000280UL || (a == 0x00000388UL && !(b[4] & 0xF0)))
        return ID('d','n','x','h');
    if (b4(b + 4) == 0x69637066UL)
        return ID('p','r','o','r');
    if (a == 0xFF4FFF51UL)
        return ID('m','j','p','2');
    if (a >> 8 == 0x1F0700UL)
        return ID('d','v','s','d');
    if (a >> 16 == 0xFFD8)
        return ID('m','j','p','g');
    i = vcode(b, 0, n);
    if (i > 8 || i >= n)
        return 0;
    k = b[i];
    if (k == 0xB3 || k == 0xB8)
        return ID('m','p','g','2');
    if (k == 0xB0 || k == 0xB5 || k == 0xB6)
        return ID('m','p','4','v');
    if (k == 0x0F)
        return ID('w','v','c','1');
    if ((k == 0x40 || k == 0x42 || k == 0x46) && b[i + 1] == 1)
        return ID('h','e','v','c');
    if (k == 9 || (k & 0x9F) == 7)
        return ID('h','2','6','4');
    return 0;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    unsigned i, j, k, n, st, atom;
    u32 first, start, num, f;
    struct trk RD_FAR *t;
    if (r->size < RDR_REQMIN + 4)
        return RDR_NOTMINE;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    /* Kopf: bis zu 64 KB davor sind erlaubt */
    for (first = 0; ; first += 500) {
        n = rdf(s, first, s->b, 512);
        for (i = 0; i + 14 <= n; i++)
            if (s->b[i] == 6 && b4(s->b + i) == 0x060E2B34UL && b4(s->b + i + 4) >> 16 == 0x0205 &&
                b4(s->b + i + 8) == 0x0D010201UL && s->b[i + 12] == 1 && s->b[i + 13] == 2)
                break;
        if (i + 14 <= n)
            break;
        if (n < 512 || !(r->flags & RO_EXT) || first > 65536UL)
            return RDR_NOTMINE;
    }
    first += i;
    s->base = first;
    if (klv(s, first) != K_PART || rdf(s, s->pay, s->b + 32, 80) < 80)
        return RDR_NOTMINE;
    atom = b4(s->b + 32 + 72) == 0x0D010201UL && s->b[32 + 76] == 0x10;
    st = s->b[14];
    s->foot = b8(s->b + 32 + 24);
    start = s->pos;
    s->foot = s->foot && s->foot < s->end - s->base ? s->foot + s->base : 0;
    /* steht noch nicht im Kopf: letzter Eintrag im Verzeichnis der Abschnitte */
    if (!s->foot && s->end > 64 && rdf(s, s->end - 4, s->b, 4) == 4 && b4(s->b) < s->end &&
        klv(s, s->end - b4(s->b)) == K_RIP && s->left >= 16 &&
        rdf(s, s->pos - 12, s->b, 8) == 8 && (s->foot = b8(s->b)) < s->end - s->base)
        s->foot += s->base;
    if (s->foot >= s->end)
        s->foot = 0;
    /* offene Kopfdaten: am Ende stehen die richtigen */
    if (s->foot && klv(s, s->foot) != K_PART)
        s->foot = 0;
    if (s->foot && (st & 1) && klv(s, s->foot) == K_PART)
        head(s, s->pos);
    if (!s->ntrk)
        head(s, start);
    if (!s->ntrk && s->foot && klv(s, s->foot) == K_PART)
        head(s, s->pos);
    if (!s->ntrk)
        return RDR_EMPTY;
    /* welche davon gibt es in der Datei? */
    partitions(s, first);
    t = &s->t[0];
    s->pos = s->np ? s->u.x.p[0].pos : start;
    for (i = 0; i < s->np; i++)
        if (s->u.x.p[i].pos < s->pos)
            s->pos = s->u.x.p[i].pos;
    first = s->pos;
    s->hn = 0;
    for (n = 0, k = 0; n < 300 && k < s->ntrk; ) {
        i = klv(s, s->pos);
        if (!i) {
            if (s->pos + 17 >= s->end || !again(s))
                break;
            n += 20;
            continue;
        }
        if (i != K_ESS)
            continue;
        n++;
        num = b4(s->b + 12);
        i = (unsigned)(num >> 24);
        j = i == 5 || i == 0x15 || i == 0x18 ? RK_VIDEO : i == 6 || i == 0x16 ? RK_AUDIO : 0;
        for (i = 0; i < s->ntrk && s->t[i].num != num; i++)
            ;
        if (i == s->ntrk) {             /* Nummer fehlt in den Kopfdaten     */
            for (i = 0; i < s->ntrk && (s->t[i].kind != j || s->t[i].seen ||
                                        (s->t[i].num && s->ntrk > 1)); i++)
                ;
            if (i == s->ntrk)
                continue;
            s->t[i].num = num;
        }
        if (s->t[i].seen || !s->left)
            continue;
        s->t[i].seen = 1;
        k++;
        if (atom)
            s->t[i].clip = 1;
        if (s->t[i].kind == RK_AUDIO) { /* Angabe fehlt: laenger als 4 s ?   */
            if (s->left > muldiv(muldiv(s->t[i].rate, s->t[i].align, 1), 4, 1))
                s->t[i].clip = 1;
        } else if (s->left > 0x4000000UL)
            s->t[i].clip = 1;
        s->t[i].at = s->pay;
        s->t[i].len = s->left;
        if (!i || !s->bsid)             /* in welchem Strom?                 */
            for (j = 0, num = 0; j < s->np; j++)
                if (s->u.x.p[j].pos <= s->kpos && s->u.x.p[j].pos >= num) {
                    num = s->u.x.p[j].pos;
                    s->bsid = s->u.x.p[j].sid;
                }
        if (!i && t->kind == RK_VIDEO) {
            s->hn = (u16)rdf(s, s->pay, s->b, s->left < HEAD ? (unsigned)s->left : HEAD);
            f = sniff(s->b, s->hn);
            if (f && !(f == ID('m','p','g','2') && t->format == ID('m','p','4','v')) &&
                t->format != ID('v','2','1','0') && t->format != ID('U','Y','V','Y') &&
                t->format != ID('Y','U','Y','2'))
                t->format = f;
            vfind(&s->v, t->format, s->b, s->hn);
            for (j = vcode(s->b, 0, s->hn); j < s->hn && s->b[j] && s->b[j] != 0xB8; )
                j = vcode(s->b, j, s->hn);
            s->key = j < s->hn && s->b[j];      /* MPEG-2 mit Bildgruppen    */
        }
    }
    for (i = j = 0; i < s->ntrk; i++)   /* der Rest liegt in anderen Dateien */
        if (s->t[i].seen) {
            if (i != j)
                s->t[j] = s->t[i];
            j++;
        }
    if ((s->ntrk = (u16)j) == 0)
        return RDR_EMPTY;
    /* Index: nur, was zu diesem Strom gehoert */
    for (i = 0; i < s->ns; i++) {
        struct seg RD_FAR *g = &s->u.x.s[i];
        if (g->at && (g->sid == s->bsid || !g->sid) && g->start + g->dur > s->itot)
            s->itot = g->start + g->dur;
    }
    if (t->kind == RK_VIDEO) {
        f = t->format;
        s->strm = f == ID('m','p','4','v') && !t->clip &&
                  vops(s, t->at, t->len < 65536UL ? t->len : 65536UL) > 1;
        s->vclip = t->clip;
        if (t->dur && t->clip)
            s->csize = rat(t->len, 1, t->dur);
        if (t->dur < s->itot)           /* auch der Vorlauf                  */
            t->dur = s->itot;
        if (f == ID('m','p','g','2'))
            s->mode = s->key ? M_GOP : M_DTS;
        else if (f == ID('h','2','6','4') || f == ID('h','e','v','c')) {
            s->mode = M_DTS;
            if (f == ID('h','2','6','4') && s->lab >> 16 == 0x0132)
                s->mode = M_ALL;        /* AVC-Intra                         */
            else if (ent(s, 0))
                for (i = 0; i < (unsigned)(s->hi - s->lo); i++)
                    if (s->to[i])
                        s->mode = M_TAB;
        } else if (f == ID('m','p','4','v') || f == ID('w','v','c','1'))
            s->mode = M_DTS;
        if (!s->v.w) {
            s->v.w = s->w;
            s->v.h = s->h;
        }
        if (s->asp && s->asq && s->asp < 100000UL && s->asq < 100000UL && s->dw && s->dw <= 8192 &&
            s->dh && s->dh <= 8192) {
            s->v.anum = muldiv(s->asp, s->dh, 1);
            s->v.aden = muldiv(s->asq, s->dw, 1);
        }
    }
    for (i = 0; i < s->ntrk; i++)
        if (!s->t[i].clip)
            s->t[i].len = 0;
    s->foot = first;                    /* ab hier Anfang des Inhalts        */
    rewind(s, first, 0);
    r->ntracks = s->ntrk;
    r->off = r->len = 0;
    r->flags = RF_SEEK;
    r->format = 0;
    return RDR_OK;
}

static void le(BUF *p, u32 v, unsigned n)
{
    while (n--) {
        *p++ = (u8)v;
        v >>= 8;
    }
}
static int r_track(S *s, struct rdr_req RD_FAR *r)
{
    struct rdr_track RD_FAR *q = (struct rdr_track RD_FAR *)r->buf;
    BUF *x = r->buf + sizeof(*q);
    struct trk RD_FAR *t;
    const u8 RD_FAR *a = 0;
    unsigned i, n = 0;
    u32 f;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 0x400)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q) + 64; i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->num;
    f = q->format = t->format;
    r->off = sizeof(*q);
    r->len = 0;
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        q->total.lo = rat(t->dur, muldiv(t->rate, t->fden, 1), t->fnum);
        if (f == ID('p','c','m',' ') || f == ID('p','c','m','b') || f == ID('a','l','a','w')) {
            if (t->clip)
                q->total.lo = rat(t->len, 1, t->align);
            le(x, f == ID('a','l','a','w') ? 6 : 1, 2);
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            le(x + 8, muldiv(t->rate, t->align, 1), 4);
            le(x + 12, t->align, 2);
            le(x + 14, t->bits, 2);
            r->len = 18;
        }
        return RDR_OK;
    }
    q->flags = (s->strm ? 0 : RT_PACKET) | RT_BMIH | (s->mode == M_DTS ? RT_DTS : 0);
    q->total.lo = t->dur;
    q->tnum = q->fden = t->fden;
    q->tden = q->fnum = t->fnum;
    q->width = s->v.w;
    q->height = s->v.h;
    q->anum = s->v.anum ? s->v.anum : 1;
    q->aden = s->v.aden ? s->v.aden : 1;
    q->dur = 1;
    q->tcode = s->tcode;
    q->tcflags = s->tcflags;
    le(x + 4, s->v.w, 4);
    le(x + 8, s->v.h, 4);
    le(x + 12, 1, 2);
    le(x + 14, 24, 2);
    if (f == ID('U','Y','V','Y') || f == ID('Y','U','Y','2')) {
        q->format = ID('r','a','w','v');
        le(x + 14, 16, 2);
    }
    le(x + 16, f, 4);
    if (f == ID('h','2','6','4') && s->mode == M_ALL) { /* P2: Koepfe fehlen */
        i = (s->lab >> 8 & 255) == 0x21;                /* Klasse 50         */
#define AV(p) (a = p, n = sizeof(p))
        if (s->v.h > 720) {
            if (i && s->intl) AV(avci50_1080i);
            else if (i) AV(avci50_1080p);
            else if (s->intl) AV(avci100_1080i);
            else AV(avci100_1080p);
        } else if (i) AV(avci50_720p);
        else AV(avci100_720p);
        for (i = 0; i < n; i++)
            x[40 + i] = a[i];
    }
    le(x, 40, 4);
    r->len = (u16)(40 + n);
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    unsigned n, i, j, k, c, m;
    u32 a;
    r->len = r->pflags = 0;
    while (!s->left) {
        if (!elem(s)) {
            s->left = 0;
            r->pflags = CP_LAST;
            return;
        }
        t = &s->t[s->cur];
        if (t->kind == RK_VIDEO) {
            if (r->mask && !(r->mask >> s->cur & 1)) {
                s->left = 0;
                continue;
            }
            s->hn = (u16)rdf(s, s->pay, s->b, s->left < HEAD ? (unsigned)s->left : HEAD);
            look(s);
        } else {
            a = t->cnt;
            s->key = 1;
            if (t->aes) {               /* 4 Byte Kopf, immer 8 Kanaele      */
                if (s->left <= 4) {
                    s->left = 0;
                    continue;
                }
                s->pay += 4;
                s->left = s->left - 4 & ~31UL;
                t->cnt += s->left >> 5;
            } else if (t->format == ID('p','c','m',' ') || t->format == ID('p','c','m','b') ||
                       t->format == ID('a','l','a','w'))
                t->cnt += rat(s->left, 1, t->align);
            else if (s->t[0].kind == RK_VIDEO)
                a = v2t(s, t, s->n);
            s->pts = a;
            if (r->mask && !(r->mask >> s->cur & 1)) {
                s->left = 0;
                continue;
            }
        }
        s->start = 1;
    }
    t = &s->t[s->cur];
    r->track = s->cur;
    if (s->start) {
        r->pflags = CP_START | CP_PTS | (s->key ? CP_KEY : 0);
        r->pts.lo = s->pts;
        r->pts.hi = 0;
        s->start = 0;
    }
    n = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
    if (s->left < n)
        n = (unsigned)s->left;
    n = rdf(s, s->pay, r->buf, n);
    s->pay += n;
    s->left = n ? s->left - n : 0;
    if (t->aes && t->kind == RK_AUDIO) {
        c = t->chans > 8 ? 8 : t->chans;
        m = t->bits >> 3;
        for (i = k = 0; i + 32 <= n; i += 32)
            for (j = 0; j < c; j++) {
                a = (u32)b2(r->buf + i + (j << 2)) << 16 | b2(r->buf + i + (j << 2) + 2);
                /* Byte liegen verkehrt herum; Wert in Bit 4 bis 27 */
                a = (a >> 24 | (a >> 8 & 0xFF00) | (a & 0xFF00) << 8 | a << 24) << 4;
                if (m > 3)
                    r->buf[k++] = 0;
                if (m > 2)
                    r->buf[k++] = (u8)(a >> 8);
                if (m > 1)
                    r->buf[k++] = (u8)(a >> 16);
                r->buf[k++] = (u8)(a >> 24);
            }
        n = k;
    }
    r->len = (u16)n;
    if (!n)
        r->pflags = CP_LAST;
    else if (!s->left)
        r->pflags |= CP_END;
}

/* ---- Springen ------------------------------------------------------------ */
/* Bild k holen und ansehen: I-Bild, das nicht hinter d gezeigt wird? */
static int good(S *s, u32 k, u32 d, u32 RD_FAR *pos)
{
    u32 p = s->foot;
    unsigned i;
    if (!s->vclip) {
        p = offs(s, k);
        if (p == NONE || (p = filepos(s, p)) == NONE)
            return 0;
    } else if (offs(s, k) == NONE)
        return 0;
    rewind(s, p, k);
    *pos = p;
    for (i = 0; i < 64; i++) {
        if (!elem(s))
            return 0;
        if (!s->cur)
            break;
    }
    if (s->cur || s->n != k)
        return 0;
    s->hn = (u16)rdf(s, s->pay, s->b, s->left < HEAD ? (unsigned)s->left : HEAD);
    look(s);
    return s->key && s->pts <= d;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    u32 d, k, p, at = 0, best, bp;
    unsigned i, j;
    if (r->track >= s->ntrk)
        return RDR_ERR;
    t = &s->t[r->track];
    d = NEG(r->pts.hi) ? 0 : r->pts.lo;
    if (s->t[0].kind != RK_VIDEO) {     /* nur Ton                           */
        rewind(s, s->foot, s->t[0].clip ? d : 0);
        if (!s->t[0].clip) {
            struct trk RD_FAR *a = &s->t[0];
            for (p = s->pos; elem(s); p = s->pos) {
                if (s->cur)
                    continue;
                k = a->aes ? s->left >> 5 : rat(s->left, 1, a->align);
                if (a->cnt + k > d || !k) {
                    break;
                }
                a->cnt += k;
            }
            d = a->cnt;
            rewind(s, p, d);
            for (i = 0; i < s->ntrk; i++)
                s->t[i].cnt = d;
        } else
            d = t->cnt;
        r->pts.lo = d;
        r->pts.hi = 0;
        return RDR_OK;
    }
    if (t->kind == RK_AUDIO)
        d = t2v(s, t, d);
    if (s->t[0].dur && d >= s->t[0].dur)
        d = s->t[0].dur - 1;
    if (s->vclip)
        s->t[0].len = s->t[0].len ? s->t[0].len : s->end - s->t[0].at;
    best = NONE;
    bp = s->foot;
    k = d;
    if (s->mode == M_TAB && ent(s, d) && !NEG(d + (u32)(long)s->to[(unsigned)(d - s->lo)]))
        k = d + (u32)(long)s->to[(unsigned)(d - s->lo)];
    for (i = 0; i < 600; i++) {
        if (s->itot && k >= s->itot)
            k = s->itot - 1;
        if (s->strm || offs(s, k) == NONE)
            break;
        if (s->itot && s->mode != M_ALL) {      /* der Index nennt es        */
            j = (unsigned)(k - s->lo);
            if (s->kf[j] < 0 && (u32)-(int)s->kf[j] <= k)
                k -= (u32)-(int)s->kf[j];
        }
        if (good(s, k, d, &p)) {
            best = k;
            bp = p;
            at = s->pts;
            break;
        }
        if (!k)
            break;
        k--;
    }
    if (best == NONE && !s->vclip) {    /* ohne Index: ablaufen              */
        rewind(s, s->foot, 0);
        best = 0;
        for (p = s->pos; elem(s); p = s->pos) {
            if (!s->cur) {
                s->hn = (u16)rdf(s, s->pay, s->b, s->left < HEAD ? (unsigned)s->left : HEAD);
                look(s);
                if (s->key && s->pts <= d) {
                    best = s->n;
                    bp = p;
                    at = s->pts;
                }
                if (s->n > d)
                    break;
            }
        }
    } else if (best == NONE)
        best = 0;
    rewind(s, bp, best);
    if (t->kind == RK_AUDIO)
        at = v2t(s, t, at);
    r->pts.lo = at;
    r->pts.hi = 0;
    return RDR_OK;
}

/* ---- Einsprung ----------------------------------------------------------- */
static void scpy(char RD_FAR *d, const char RD_FAR *t)
{
    while ((*d++ = *t++) != 0)
        ;
}
#ifndef __linux__
short __far __pascal __export RDRENTRY(struct rdr_req __far *r)
#else
short RDRENTRY(struct rdr_req *r)
#endif
{
    S *s = (S *)r->state;
    if (r->fn != RD_INFO)
        s->f.pace = r->size >= sizeof(*r) ? r->pace : 0;
    switch (r->fn) {
    case RD_INFO: {
        struct rdr_info RD_FAR *q = (struct rdr_info RD_FAR *)r->buf;
        q->abi = RDR_ABI;
        q->state = sizeof(struct st);
        scpy(q->name, "AT-DOS MXF");
        scpy(q->exts, "MXF");
        return RDR_OK; }
    case RD_OPEN:
        return (short)r_open(s, r);
    case RD_TRACK:
        return (short)r_track(s, r);
    case RD_NEXT:
        r_next(s, r);
        return RDR_OK;
    case RD_SEEKT:
        return (short)r_seek(s, r);
    case RD_SEEK:                       /* an den Anfang                     */
        r->pts.lo = r->pts.hi = 0;
        r->track = 0;
        r_seek(s, r);
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
