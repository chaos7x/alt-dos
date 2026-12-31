/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mpeg.c - Dateileser MPEG.RDR (codec/reader.h 1.1, docs/MEDIEN.md):
 * MPEG-1-Filme als Programmstrom (.MPG), auch in der Huelle der Video-CD
 * (.DAT: RIFF CDXA) und als reiner Videostrom (.M1V). Eigener Code nach
 * ISO/IEC 11172-1 und -2.
 *
 * Zeiten zaehlen ab dem ersten Bild: beim Bild die Bildnummer, beim Ton die
 * Werte. Einen Index der I-Bilder hat das Format nicht; RD_SEEKT grenzt die
 * Stelle ueber die Zeitstempel ein und liest dort die Bildkoepfe.
 *
 * Manche Dateien tragen statt MPEG-1 einen Bilderstrom nach MS-MPEG4 v3 (DivX 3)
 * in derselben Huelle. Er hat keine Startcodes, wo ein Bild endet, weiss nur der
 * Dekoder: Der Leser gibt ihn als Strom mit Zeitstempeln weiter (s->raw), die
 * Bildgroesse findet der Dekoder, und zum Springen beginnt er so weit davor, dass
 * sicher ein I-Bild dazwischenliegt.
 *
 * MPEG-2 (DVD: .VOB, .MPG) laeuft denselben Weg, mit Ton in AC-3, DTS und PCM aus
 * dem privaten Strom BDh. Dort kann ein Bild aus zwei Halbbildern bestehen, die
 * zusammen eins zaehlen.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;
#define MPV_FAR RD_FAR
#include "../mpvtime.h"
#include "mpahdr.h"
#include "vseq.h"

#define NTRK    8
#define WIN     64
#define NONE    0xFFFFFFFFUL
#define NEG(x)  ((x) & 0x80000000UL)

struct trk {
    u8  id, kind, code, aspect;         /* Strom; RK_*; Kennzahl der Rate    */
    u8  layer, chans, started;
    u8  mp2;                            /* Bild: MPEG-2                      */
    u32 anum, aden;
    u32 rate, bitrate;
    unsigned short w, h;
};
/* Bildkoepfe im Videostrom suchen, ueber Pakete hinweg */
struct scan {
    u32 code;                           /* letzte vier Byte                  */
    u8  what, need, got;                /* Startcode, noch zu sammeln        */
    u8  b[8];
    u8  pend, half, pty, ppt;           /* MPEG-2: Kopf wartet auf seinen Zusatz;
                                           erstes Halbbild gesehen           */
    unsigned short ptr_, htr;
    u32 pn, ppts;                       /* Zeit des Bildes im Kopf           */
    struct mpvt t;
    u8  pts;                            /* gilt fuer das naechste Bild       */
    u32 n;
    u8  unit;                           /* Kopf vor dem Bild gesehen:        */
    u32 upos, uoff;                     /* Paket und Stelle darin            */
    u8  found;
    u32 fpos, foff, fn;                 /* letztes I-Bild bis tgt            */
    u32 tgt;
};
#include "rdfile.h"
struct st {
    u8  xa, es;                         /* Video-CD; reiner Videostrom       */
    u32 fend;                           /* Dateilaenge                       */
    u32 xoff;                           /* CDXA: erster Sektor               */
    u32 end;                            /* Laenge ohne Huelle                */
    u8  b[WIN];
    u32 at;                             /* Stelle von b[0], NONE = leer      */
    unsigned short bn;
    u32 gp;                             /* naechster Kopf                    */
    /* Paket */
    u8  pid, ppts, lpcm;                /* lpcm: Format aus dem Kopf         */
    u32 pts, ppos, pay, left;           /* 90 kHz; Kopf, Daten, Rest         */
    u32 zero;                           /* Zeitstempel des ersten Bildes     */
    u8  haszero, raw;                   /* raw: DivX 3 in Paketen            */
    u32 total;                          /* Bilder                            */
    u8  force;                          /* nach dem Springen: Zeit des I-Bilds */
    u32 fn, skip;
    u8  pre;                            /* so viel vom Startcode davor steht
                                           im Paket vorher                   */
    unsigned short ntrk, vt;            /* vt: Spur, nach der gesprungen wird */
    struct trk t[NTRK];
    struct scan sc;
    struct rdfile f;
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR

#define FEND s->fend
#include "rdfile.h"

/* n (hoechstens 7000h) Byte ab pos, Huelle der Video-CD uebersprungen */
#define XSEC 2352
#define XPAY 2324
static unsigned rd(S *s, u32 pos, BUF *p, unsigned n)
{
    unsigned got = 0, k, o;
    u32 q;
    if (!s->xa)
        return rdf(s, pos, p, n);
    while (got < n) {
        q = muldiv(pos, 1, XPAY);
        o = (unsigned)(pos - muldiv(q, XPAY, 1));
        k = XPAY - o;
        if (k > n - got)
            k = n - got;
        o = rdf(s, s->xoff + muldiv(q, XSEC, 1) + 24 + o, p + got, k);
        got += o;
        pos += o;
        if (o < k)
            break;
    }
    return got;
}
/* mindestens n (bis 40) Byte ab pos im Fenster? -> Zeiger oder 0 */
static BUF *see(S *s, u32 pos, unsigned n)
{
    if (s->at == NONE || pos < s->at || pos - s->at + n > s->bn) {
        s->at = pos;
        s->bn = (unsigned short)rd(s, pos, s->b, WIN);
        if (s->bn < n) {
            if (!s->bn)
                s->at = NONE;
            return 0;
        }
    }
    return s->b + (unsigned)(pos - s->at);
}
static u32 g4(const u8 RD_FAR *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
static u32 stamp(const u8 RD_FAR *p)    /* untere 32 Bit der 33              */
{
    return (u32)(p[0] & 0x0E) << 29 | (u32)p[1] << 22 | (u32)(p[2] & 0xFE) << 14 |
           (unsigned)p[3] << 7 | p[4] >> 1;
}

/* ---- Pakete -------------------------------------------------------------- */
/* naechstes Ton- oder Bildpaket ab gp, 0 = Ende */
static int pes(S *s, u32 stop)
{
    BUF *p;
    u32 q, len, e;
    unsigned c, bad = 0;
    s->ppts = 0;
    if (s->es) {                        /* alles ein Paket, in Stuecken      */
        if (s->gp >= s->end || s->gp >= stop)
            return 0;
        s->pid = 0xE0;
        s->ppos = s->pay = s->gp;
        s->left = s->end - s->gp > 0x7000 ? 0x7000 : s->end - s->gp;
        s->gp += s->left;
        return 1;
    }
    for (;;) {
        q = s->gp;
        if (q >= stop || (p = see(s, q, 6)) == 0)
            return 0;
        if (p[0] || p[1] || p[2] != 1 || p[3] < 0xB9) {
            s->gp++;                    /* neu aufsetzen                     */
            if (++bad == 0)
                return 0;
            continue;
        }
        c = p[3];
        if (c == 0xB9) {
            s->gp += 4;
            continue;
        }
        if (c == 0xBA) {
            if ((p[4] & 0xC0) == 0x40) {        /* MPEG-2-Huelle             */
                if ((p = see(s, q, 14)) == 0)
                    return 0;
                s->gp += 14 + (p[13] & 7);
            } else
                s->gp += 12;
            continue;
        }
        len = (unsigned)p[4] << 8 | p[5];
        e = q + 6 + len;
        s->gp = e;
        if (c != 0xBD && (c < 0xC0 || c > 0xEF))
            continue;
        s->ppos = q;
        s->pid = (u8)c;
        q += 6;
        for (c = 0; c < 17 && q < e; c++, q++)  /* Fuellbyte                 */
            if ((p = see(s, q, 1)) == 0 || *p != 0xFF)
                break;
        if (q >= e || (p = see(s, q, 3)) == 0)
            continue;
        if ((*p & 0xC0) == 0x80) {      /* MPEG-2-Huelle                     */
            c = p[1];
            len = p[2];
            q += 3;
            if (c & 0x80 && (p = see(s, q, 5)) != 0) {
                s->pts = stamp(p);
                s->ppts = 1;
            }
            q += len;
        } else {
            if ((*p & 0xC0) == 0x40)
                q += 2;
            if ((p = see(s, q, 1)) == 0)
                continue;
            c = *p & 0xF0;
            if (c == 0x20 || c == 0x30) {
                if ((p = see(s, q, 5)) == 0)
                    continue;
                s->pts = stamp(p);
                s->ppts = 1;
                q += c == 0x20 ? 5 : 10;
            } else
                q++;
        }
        if (s->pid == 0xBD && (p = see(s, q, 7)) != 0) {        /* DVD: Teilstrom */
            c = *p;
            if (c == 0x0B && p[1] == 0x77)
                s->pid = 0x80;          /* AC-3 ohne Kopf davor              */
            else if ((c & 0xF0) == 0x80) {
                s->pid = (u8)c;
                q += 4;
            } else if ((c & 0xF8) == 0xA0) {
                s->pid = (u8)c;
                s->lpcm = p[5];
                q += 7;
            } else
                q = e;                  /* Untertitel und dergleichen        */
        }
        if (q >= e || q >= s->end || s->pid == 0xBD) {
            s->ppts = 0;
            continue;
        }
        if (e > s->end)
            e = s->end;
        s->pay = q;
        s->left = e - q;
        return 1;
    }
}
/* Zeitstempel -> Bildnummer, gerundet; vor dem Anfang 0 */
static u32 to_frame(S *s, u32 pts)
{
    struct trk RD_FAR *t = &s->t[s->vt];
    u32 d = pts - s->zero, u = muldiv(90000UL, mpv_fden(t->code), 1), f = mpv_fnum(t->code);
    if (NEG(d))
        return 0;
    return muldiv(d + muldiv(u, 1, f << 1), f, u);
}

/* ---- Bildkoepfe ---------------------------------------------------------- */
/* Bild mit Referenz tr, Art ty: zaehlen, 1 = I-Bild hinter tgt */
static int seen(S *s, unsigned tr, unsigned ty, int pts, u32 n)
{
    struct scan RD_FAR *c = &s->sc;
    u32 k;
    if (!s->haszero && ty == 1) {       /* erstes Bild des Films             */
        s->haszero = 1;
        s->zero = 0;
        if (pts) {
            k = muldiv(90000UL, mpv_fden(s->t[s->vt].code), 1);
            s->zero = c->ppts - muldiv(k, tr, mpv_fnum(s->t[s->vt].code));
            n = tr;
        }
    }
    if (s->haszero) {
        k = mpv_pic(&c->t, tr, pts, n);
        if (ty == 1) {
            if (k > c->tgt)
                return 1;
            c->found = 1;
            c->fpos = c->upos;
            c->foff = c->uoff;
            c->fn = k;
        }
    }
    c->unit = 0;
    return 0;
}
/* n Byte Videodaten; off = Stelle von p[0] im Paket. 1 = I-Bild hinter tgt */
static int look(S *s, const u8 RD_FAR *p, unsigned n, u32 off)
{
    struct scan RD_FAR *c = &s->sc;
    unsigned i, tr, ty, mp2 = s->t[s->vt].mp2;
    u32 code = c->code;
    for (i = 0; i < n; i++) {
        if (c->need) {
            c->b[c->got++] = p[i];
            code = code << 8 | p[i];
            if (--c->need)
                continue;
            if (c->what == 0xB8)
                mpv_gop(&c->t);
            else if (c->what == 0) {
                tr = (unsigned)c->b[0] << 2 | c->b[1] >> 6;
                ty = c->b[1] >> 3 & 7;
                if (mp2) {
                    c->pend = 1;
                    c->ptr_ = (unsigned short)tr;
                    c->pty = (u8)ty;
                } else if (seen(s, tr, ty, c->ppt, c->pn))
                    return 1;
            } else if (c->what == 0xB5 && c->pend && c->b[0] >> 4 == 8) {
                c->pend = 0;
                if ((c->b[2] & 3) != 3) {
                    if (c->half && c->htr == c->ptr_) {
                        c->half = c->unit = 0;  /* zweites Halbbild          */
                        continue;
                    }
                    c->half = 1;
                    c->htr = c->ptr_;
                } else
                    c->half = 0;
                if (seen(s, c->ptr_, c->pty, c->ppt, c->pn))
                    return 1;
            }
            continue;
        }
        code = code << 8 | p[i];
        if ((code & 0xFFFFFF00UL) != 0x100)
            continue;
        c->what = (u8)code;
        if (c->what == 0xB5 && c->pend) {
            c->got = 0;
            c->need = 3;
            continue;
        }
        if (c->what != 0 && c->what != 0xB3 && c->what != 0xB8)
            continue;
        if (!c->unit) {                 /* hier muesste der Dekoder beginnen */
            c->unit = 1;
            c->upos = s->ppos;
            c->uoff = off + i;          /* minus 3 gleich beim Benutzen      */
        }
        if (!c->what) {                 /* der Zeitstempel gehoert dazu      */
            c->ppt = c->pts;
            c->pn = c->n;
            c->ppts = s->pts;
            c->pts = 0;
        }
        c->got = 0;
        c->need = c->what == 0xB3 ? 0 : 2;
        if (c->what == 0xB8)
            c->need = 4;
    }
    c->code = code;
    return 0;
}
/* von from bis hinter stop suchen */
static void scan(S *s, u32 from, u32 stop, u32 tgt, BUF *b)
{
    struct scan RD_FAR *c = &s->sc;
    unsigned k;
    u32 off;
    c->code = NONE;
    c->need = c->pts = c->unit = c->found = 0;
    c->pend = c->half = c->ppt = 0;
    c->tgt = tgt;
    mpv_reset(&c->t, 0);
    s->gp = from;
    while (pes(s, stop)) {
        if (s->pid != s->t[s->vt].id)
            continue;
        if (s->ppts) {
            c->pts = 1;
            c->n = to_frame(s, s->pts);
        }
        for (off = 0; s->left; off += k) {
            k = s->left > 0x7000 ? 0x7000 : (unsigned)s->left;
            k = rd(s, s->pay + off, b, k);
            if (!k)
                return;
            s->left -= k;
            if (look(s, b, k, off))
                return;
        }
    }
}

/* ---- Oeffnen ------------------------------------------------------------- */
static void seqhdr(struct trk RD_FAR *t, const u8 RD_FAR *p)
{
    t->w = (unsigned short)((unsigned)p[0] << 4 | p[1] >> 4);
    t->h = (unsigned short)((unsigned)(p[1] & 15) << 8 | p[2]);
    t->aspect = p[3] >> 4;
    t->code = p[3] & 15;
    t->bitrate = muldiv(g4(p + 4) >> 14, 400, 1);
    if (t->bitrate == 104857200UL)
        t->bitrate = 0;                 /* wechselnd                         */
}
/* Kopf eines Tonrahmens in p..p+n suchen: 2 = der naechste Rahmen passt dazu */
static int audhdr(struct trk RD_FAR *t, const u8 RD_FAR *p, unsigned n)
{
    unsigned i, v, l, r, k, len, sure = 0;
    u32 rate;
    for (i = 0; i + 4 <= n && !sure; i++) {
        if ((k = audkbit(p + i)) == 0)
            continue;
        v = p[i + 1] >> 3 & 3;
        l = p[i + 1] >> 1 & 3;
        r = p[i + 2] >> 2 & 3;
        rate = r == 0 ? 44100UL : r == 1 ? 48000UL : 32000UL;
        if (v != 3)
            rate >>= v == 2 ? 1 : 2;
        /* Schicht 1: 4 * (12 * Bitrate / Rate), sonst 144 (72) * ... */
        len = l == 3 ? (unsigned)muldiv(k, 12000UL, rate) + (p[i + 2] >> 1 & 1) << 2 :
              (unsigned)muldiv(k, l == 1 && v != 3 ? 72000UL : 144000UL, rate) + (p[i + 2] >> 1 & 1);
        if (i + len + 4 <= n) {
            if (!audkbit(p + i + len) || (p[i + len + 1] ^ p[i + 1]) & 0xFE ||
                (p[i + len + 2] ^ p[i + 2]) & 0x0C)
                continue;
            sure = 1;
        } else if (t->started)
            continue;
        t->started = (u8)(1 + sure);
        t->layer = (u8)(4 - l);
        t->rate = rate;
        t->chans = p[i + 3] >> 6 == 3 ? 1 : 2;
        t->bitrate = muldiv(k, 1000UL, 1);
    }
    return t->started;
}
/* Ton im Strom BDh: AC-3, DTS, PCM */
static int subhdr(S *s, struct trk RD_FAR *t, const u8 RD_FAR *p, unsigned n)
{
    static const u8 RD_FAR nch[] = { 2, 1, 2, 3, 3, 4, 4, 5 };
    unsigned i, k;
    if (t->id >= 0xA0) {
        t->rate = s->lpcm & 0x30 ? 96000UL : 48000UL;
        t->chans = (s->lpcm & 7) + 1;
        return t->started = !(s->lpcm & 0xC0);  /* 20 und 24 Bit sind anders
                                           gepackt                           */
    }
    for (i = 0; i + 9 < n; i++) {
        if (t->id < 0x88) {
            if (p[i] != 0x0B || p[i + 1] != 0x77 || p[i + 5] >> 3 > 10 || p[i + 4] >> 6 == 3)
                continue;
            k = p[i + 4] >> 6;
            t->rate = k == 0 ? 48000UL : k == 1 ? 44100UL : 32000;
            t->chans = nch[p[i + 6] >> 5];
        } else {
            if (g4(p + i) != 0x7FFE8001UL)
                continue;
            k = p[i + 8] >> 2 & 15;
            t->rate = k == 8 ? 44100UL : k == 3 ? 32000 : 48000UL;
            k = (p[i + 7] & 15) << 2 | p[i + 8] >> 6;
            t->chans = k ? k < 5 ? 2 : k < 9 ? 3 : 5 : 1;
        }
        t->started = 2;
        return 1;
    }
    return 0;
}
/* DivX 3 in Paketen: Bildrate aus den Zeitstempeln, Laenge aus dem letzten */
#define RAWBACK 252                     /* I-Bilder hoechstens alle 250      */
static int rawvideo(S *s, unsigned v, u32 stop)
{
    struct trk RD_FAR *t = &s->t[v];
    u32 last = 0, min = NONE, d, c;
    unsigned n = 0, i;
    s->gp = 0;
    while (n < 60 && pes(s, stop)) {
        if (s->pid != t->id || !s->ppts)
            continue;
        if (!n)
            s->zero = s->pts;
        else {
            d = s->pts - last;
            if (d && d < min)
                min = d;
        }
        last = s->pts;
        n++;
    }
    for (i = 1; i < 9; i++) {
        d = muldiv(90000UL, mpv_fden(i), mpv_fnum(i));
        if (min + 3 > d && min < d + 4)
            break;
    }
    if (n < 2 || i == 9)
        return 0;
    t->code = (u8)i;
    t->aspect = 1;
    s->vt = (unsigned short)v;
    s->raw = s->haszero = 1;
    for (c = 0x40000UL; ; c <<= 2) {
        s->gp = s->end > c ? s->end - c : 0;
        while (pes(s, s->end))
            if (s->pid == t->id && s->ppts && (d = to_frame(s, s->pts) + 1) > s->total)
                s->total = d;
        if (s->total || s->end <= c)
            break;
    }
    return 1;
}
static int track_of(S *s, unsigned id)
{
    unsigned i;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].id == id)
            return (int)i;
    return -1;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *p;
    BUF *b = r->buf;
    struct trk RD_FAR *t;
    unsigned i, k, n;
    u32 c, amin = 0, stop;
    int ha = 0, v = -1;
    s->f.h = r->file;
    s->fend = NONE;
    s->fend = s->end = fsize(s);
    s->at = NONE;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;             /* Rufer kennt nur eine Tonspur      */
    if ((p = see(s, 0, 16)) == 0)
        return RDR_NOTMINE;
    if (rdf(s, 0, b, 400) == 400 && b[0] == 0x47 && b[188] == 0x47 && b[376] == 0x47)
        return RDR_NOTMINE;             /* Transportstrom: TS.RDR            */
    if (g4(p) == 0x52494646UL && g4(p + 8) == 0x43445841UL) {   /* RIFF CDXA */
        for (i = 12; i < 256; i++) {
            if ((p = see(s, i, 8)) == 0)
                return RDR_NOTMINE;
            if (g4(p) == 0x64617461UL)
                break;
        }
        s->xoff = i + 8;
        s->xa = 1;
        s->at = NONE;
        s->end = muldiv(s->fend - s->xoff, XPAY, XSEC);
        i = 0;
    }
    for (i = 0; ; i++) {                /* davor hoechstens 2 KB Nullen o.ae. */
        if (i == 2048 || (p = see(s, i, 4)) == 0)
            return RDR_NOTMINE;
        c = g4(p);
        if (c == 0x1BA || c == 0x1B3)
            break;
        if (!(r->flags & RO_EXT) && i == 4)
            return RDR_NOTMINE;
    }
    s->es = c == 0x1B3;
    s->gp = i;
    stop = s->end > 0x100000UL ? 0x100000UL : s->end;
    while (pes(s, stop)) {              /* welche Spuren gibt es?            */
        k = s->pid;
        for (i = 0; i < s->ntrk && s->t[i].id != k; i++)
            ;
        if (i == s->ntrk) {
            if (i == NTRK)
                continue;
            s->ntrk++;
            s->t[i].id = (u8)k;
            s->t[i].kind = k >= 0xE0 ? RK_VIDEO : RK_AUDIO;
        }
        t = &s->t[i];
        if (s->ppts && k < 0xE0 && (!ha || NEG(s->pts - amin))) {
            amin = s->pts;
            ha = 1;
        }
        if (t->started > (k < 0xE0) || (t->started && k < 0xC0))    /* Ton: bis es sicher ist */
            continue;
        n = s->left > 0x7000 ? 0x7000 : (unsigned)s->left;
        n = rd(s, s->pay, b, n);
        if (k < 0xC0)
            subhdr(s, t, b, n);
        else if (k < 0xE0)
            audhdr(t, b, n);
        else {
            if (!t->layer && n > 2) {   /* erstes Paket: I-Bild von DivX 3?  */
                t->layer = 1;
                if (!s->es && s->ppts && !(b[0] & 0xC0) && b[0] >> 1 &&
                    ((b[0] & 1) << 4 | b[1] >> 4) == 0x17) {
                    t->layer = 2;
                    if (stop - s->gp > 0x20000UL && s->gp < stop)
                        stop = s->gp + 0x20000UL;   /* mehr steht nicht darin */
                }
            }
            for (k = 0; k + 12 <= n; k++)
                if (!b[k] && !b[k + 1] && b[k + 2] == 1 && b[k + 3] == 0xB3) {
                    seqhdr(t, b + k + 4);
                    c = vcode(b, k + 12, n);
                    if (c < n && b[(unsigned)c] == 0xB5) {      /* MPEG-2    */
                        struct vseq v;
                        v.anum = v.aden = 0;
                        vseqmpg(&v, b + k + 4, n - k - 4, 1);
                        t->mp2 = 1;
                        t->anum = v.anum;
                        t->aden = v.aden;
                    }
                    if (t->w && t->h && t->code && t->code < 9) {
                        t->started = 1;
                        if (v < 0)
                            v = (int)i;
                    }
                    break;
                }
        }
        if (s->es)
            break;
    }
    if (v < 0)
        for (i = 0; i < s->ntrk; i++)
            if (s->t[i].kind == RK_VIDEO && !s->t[i].started && s->t[i].layer == 2 &&
                rawvideo(s, i, s->end)) {
                s->t[i].started = 1;
                v = (int)i;
                break;
            }
    for (i = k = 0; i < s->ntrk; i++)   /* leere Spuren weg                  */
        if (s->t[i].started) {
            if ((int)i == v)
                v = (int)k;
            s->t[k++] = s->t[i];
        }
    s->ntrk = (unsigned short)k;
    if (!k)
        return RDR_EMPTY;
    if (v >= 0) {
        s->vt = (unsigned short)v;
        if (s->raw)
            goto done;
        scan(s, 0, stop, 0, b);         /* erstes Bild: setzt zero           */
        if (!s->haszero)
            return RDR_EMPTY;
        if (s->es)
            scan(s, 0, s->end, NONE >> 1, b);
        else {
            for (c = 0x40000UL; ; c <<= 2) {
                scan(s, s->end > c ? s->end - c : 0, s->end, NONE >> 1, b);
                if (s->sc.t.end || s->end <= c)
                    break;
            }
        }
        s->total = s->sc.t.end;
    } else {
        s->vt = 0xFFFF;
        s->zero = amin;
        s->haszero = 1;
    }
done:
    s->gp = s->left = 0;
    s->force = 0;
    r->ntracks = s->ntrk;
    r->off = r->len = 0;
    r->flags = v >= 0 ? RF_SEEK : 0;
    r->format = 0;
    return RDR_OK;
}

static int r_track(S *s, struct rdr_req RD_FAR *r)
{
    struct rdr_track RD_FAR *q = (struct rdr_track RD_FAR *)r->buf;
    struct trk RD_FAR *t;
    BUF *p;
    unsigned i, n;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 160)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q) + 160; i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->id;
    q->bitrate = t->bitrate;
    r->len = 0;
    r->off = sizeof(*q);
    if (t->kind == RK_AUDIO) {
        q->format = t->id >= 0xC0 ? CODEC_ID('m', 'p', '0' + t->layer, ' ') :
                    t->id >= 0xA0 ? CODEC_ID('p', 'c', 'm', 'b') :
                    t->id >= 0x88 ? CODEC_ID('d', 't', 's', ' ') : CODEC_ID('a', 'c', '3', ' ');
        if (t->id >= 0xA0 && t->id < 0xC0) {    /* WAVEFORMATEX              */
            p = r->buf + sizeof(*q);
            p[0] = 1;
            p[2] = t->chans;
            p[4] = (u8)t->rate;
            p[5] = (u8)(t->rate >> 8);
            p[6] = (u8)(t->rate >> 16);
            p[12] = (u8)(t->chans << 1);
            p[14] = 16;
            r->len = 18;
        }
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = 16;
        if (s->vt != 0xFFFF)
            q->total.lo = muldiv(s->total, muldiv(t->rate, mpv_fden(s->t[s->vt].code), 1),
                                 mpv_fnum(s->t[s->vt].code));
        return RDR_OK;
    }
    q->format = CODEC_ID('m', 'p', 'g', '1');
    q->tnum = q->fden = mpv_fden(t->code);
    q->tden = q->fnum = mpv_fnum(t->code);
    q->width = t->w;
    q->height = t->h;
    q->anum = 10000;
    q->aden = mpv_aspect(t->aspect);
    q->dur = 1;
    q->total.lo = s->total;
    if (s->raw) {
        q->format = CODEC_ID('d', 'i', 'v', '3');
        q->aden = 10000;
        return RDR_OK;
    }
    if (t->mp2) {
        q->format = CODEC_ID('m', 'p', 'g', '2');
        q->anum = t->anum ? t->anum : 1;
        q->aden = t->aden ? t->aden : 1;
        q->flags = RT_VFR | RT_BMIH;
        p = r->buf + sizeof(*q);
        p[0] = 40;
        p[4] = (u8)t->w;
        p[5] = (u8)(t->w >> 8);
        p[8] = (u8)t->h;
        p[9] = (u8)(t->h >> 8);
        p[12] = 1;
        p[14] = 24;
        p[16] = 'm';
        p[17] = 'p';
        p[18] = 'g';
        p[19] = '2';
        r->len = 40;
        return RDR_OK;
    }
    /* Kopf fuer den Dekoder und Timecode der ersten Bildgruppe */
    s->gp = 0;
    p = r->buf + sizeof(*q);
    while (pes(s, s->end)) {
        if (s->pid != t->id)
            continue;
        n = rd(s, s->pay, p, s->left > 160 ? 160 : (unsigned)s->left);
        if (n > 12 && g4(p) == 0x1B3) {
            r->len = (unsigned short)n;
            for (i = 4; i + 8 <= n; i++)
                if (g4(p + i) == 0x1B8) {
                    n = p[i + 4];
                    q->tcode = (u32)(n >> 2 & 31) << 24 |
                               (u32)((n & 3) << 4 | p[i + 5] >> 4) << 16 |
                               ((p[i + 5] & 7) << 3 | p[i + 6] >> 5) << 8 |
                               ((p[i + 6] & 31) << 1 | p[i + 7] >> 7);
                    q->tcflags = CTC_VALID | (n & 0x80 ? CTC_DROP : 0);
                    r->len = (unsigned short)i;
                    break;
                }
        }
        break;
    }
    s->gp = s->left = 0;
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    unsigned n, k;
    u32 d;
    int i;
    r->len = r->pflags = 0;
    if (r->mask && s->vt < 32 && !(r->mask >> s->vt & 1)) {
        s->skip = 0;                    /* Bilder will niemand: nicht auf das
                                           I-Bild warten                     */
        s->pre = s->force = 0;
    }
    while (!s->left) {
        if (!pes(s, s->end)) {
            r->pflags = CP_LAST;
            return;
        }
        i = track_of(s, s->pid);
        if (i < 0 || (r->mask && !(r->mask >> i & 1))) {
            s->left = 0;
            continue;
        }
        if (s->skip) {                  /* Anfang des I-Bilds mitten darin   */
            if (i != (int)s->vt) {
                s->left = 0;
                continue;
            }
            d = s->skip < s->left ? s->skip : s->left;
            s->pay += d;
            s->left -= d;
            s->skip = 0;
        }
        r->pflags = CP_START;
    }
    i = track_of(s, s->pid);
    t = &s->t[i];
    r->track = (unsigned short)i;
    n = s->left > r->bufsize ? r->bufsize : (unsigned)s->left;
    if (n > 0x7000)
        n = 0x7000;
    k = 0;
    if (i == (int)s->vt && s->pre) {
        for (; k < s->pre; k++)         /* 00 00 01                          */
            r->buf[k] = k == 2;
        s->pre = 0;
        if (n > r->bufsize - k)
            n = r->bufsize - k;
    }
    n = rd(s, s->pay, r->buf + k, n);
    s->pay += n;
    s->left = n ? s->left - n : 0;
    n += k;
    r->len = (unsigned short)n;
    if (!s->left)
        r->pflags |= CP_END;
    if (i == (int)s->vt && s->raw && n) {       /* Paketgrenzen sagen nichts */
        k = r->pflags & CP_START;
        r->pflags = 0;
        if (k && s->ppts) {
            r->pflags = CP_PTS;
            r->pts.lo = to_frame(s, s->pts);
            r->pts.hi = 0;
        }
        return;
    }
    if (i == (int)s->vt && s->force) {
        r->pflags |= CP_PTS | CP_KEY;
        r->pts.lo = s->fn;
        r->pts.hi = 0;
        s->force = 0;
    } else if (r->pflags & CP_START && s->ppts) {
        r->pflags |= CP_PTS;
        r->pts.hi = 0;
        if (t->kind == RK_VIDEO)
            r->pts.lo = to_frame(s, s->pts);
        else {
            d = s->pts - s->zero;
            if (NEG(d)) {
                r->pts.lo = (u32)0 - muldiv((u32)0 - d, t->rate, 90000UL);
                r->pts.hi = r->pts.lo ? NONE : 0;
            } else
                r->pts.lo = muldiv(d, t->rate, 90000UL);
        }
    }
}

static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    u32 want = r->pts.lo, lo = 0, hi = s->end, m, back, u = 0, f = 0;
    struct trk RD_FAR *t;
    s->left = s->skip = 0;
    s->force = s->pre = 0;
    if (s->vt == 0xFFFF) {              /* nur Ton: an den Anfang            */
        s->gp = 0;
        r->pts.lo = r->pts.hi = 0;
        return RDR_OK;
    }
    if (r->track >= s->ntrk)
        return RDR_ERR;
    if (r->track != s->vt) {            /* Stelle im Ton -> Bild             */
        t = &s->t[s->vt];
        f = mpv_fnum(t->code);
        u = mpv_fden(t->code);
        t = &s->t[r->track];
        u = t->kind == RK_AUDIO ? muldiv(t->rate, u, 1) : f;
        want = muldiv(want, f, u);
    }
    if (NEG(r->pts.hi))
        want = 0;
    if (s->total && want >= s->total)
        want = s->total - 1;
    if (s->raw)
        want = want > RAWBACK ? want - RAWBACK : 0;
    if (!s->es)
        while (hi - lo > 0x20000UL) {
            m = lo + (hi - lo >> 1);
            s->gp = m;
            while (pes(s, hi) && (s->pid != s->t[s->vt].id || !s->ppts))
                ;
            if (s->left && s->ppts && s->pid == s->t[s->vt].id && s->ppos < hi &&
                to_frame(s, s->pts) <= want)
                lo = s->ppos;
            else
                hi = m;
            s->left = 0;
        }
    if (s->raw) {                       /* letztes Paket nicht hinter want   */
        s->gp = m = lo;
        s->fn = 0;
        while (want && pes(s, s->end)) {
            if (s->pid != s->t[s->vt].id || !s->ppts)
                continue;
            if ((back = to_frame(s, s->pts)) > want)
                break;
            m = s->ppos;
            s->fn = back;
        }
        s->gp = want ? m : 0;
        s->left = 0;
        r->pts.lo = u ? muldiv(s->fn, u, f) : s->fn;
        r->pts.hi = 0;
        return RDR_OK;
    }
    for (back = 0x40000UL; ; back <<= 2) {
        m = lo > back && !s->es ? lo - back : 0;
        scan(s, m, s->end, want, r->buf);
        s->left = 0;
        if (s->sc.found || !m)
            break;
    }
    if (s->sc.found) {
        s->gp = s->sc.fpos;
        if (s->es)                      /* Stuecke beginnen beliebig         */
            s->gp += s->sc.foff - 3;
        else if (s->sc.foff > 3)
            s->skip = s->sc.foff - 3;
        else
            s->pre = (u8)(3 - s->sc.foff);
        r->pts.lo = s->fn = s->sc.fn;
    } else {
        s->gp = 0;
        r->pts.lo = s->fn = 0;
    }
    s->force = (u8)(s->sc.found != 0);
    if (u)
        r->pts.lo = muldiv(r->pts.lo, u, f);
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
        struct rdr_info RD_FAR *i = (struct rdr_info RD_FAR *)r->buf;
        i->abi = RDR_ABI;
        i->state = sizeof(struct st);
        scpy(i->name, "AT-DOS MPEG");
        scpy(i->exts, "MPG MPEG MPE M1V DAT VOB M2V M2P VRO");
        return RDR_OK;
    }
    case RD_OPEN:
        return (short)r_open(s, r);
    case RD_TRACK:
        return (short)r_track(s, r);
    case RD_NEXT:
        r_next(s, r);
        return RDR_OK;
    case RD_SEEK:                       /* nur an den Anfang                 */
        s->gp = s->left = s->skip = 0;
        s->force = s->pre = 0;
        r->pos = 0;
        return RDR_OK;
    case RD_SEEKT:
        return (short)r_seek(s, r);
    }
    return RDR_ERR;
}
