/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * mp4.c - Dateileser MP4.RDR (codec/reader.h 1.2, docs/MEDIEN.md): MP4, M4V,
 * MOV und 3GP mit Bild und Ton, auch in Stuecken (moof, DASH). Dateien bis
 * 4 GB. Nach ISO 14496-12 und der QuickTime-Beschreibung.
 *
 * Jede Spur hat ihren eigenen Zeiger durch die Tabellen (stts, ctts, stsc,
 * stsz, stco, stss) bzw. durch die Stuecke; gelesen wird davon immer nur ein
 * kleines Fenster. Die Zeit eines Bildes ist seine Nummer bei der haeufigsten
 * Bilddauer der Spur.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;
typedef unsigned short u16;
#ifdef __linux__
typedef int s32;
#else
typedef long s32;
#endif

#define NTRK    8
#define NONE    0xFFFFFFFFUL
#define ID CODEC_ID
#include "tags.h"

struct tab { u32 pos, n, at; u8 rec, cnt; u8 b[192]; };  /* Tabelle: Stelle, Zeilen,
                                           Fenster ab Zeile at, Byte je Zeile */
enum { T_STTS, T_CTTS, T_STSC, T_STSZ, T_STCO, T_STSS, NTAB };
struct trk {
    u8  kind, pack, key, live;          /* RK_*; einzelne Pakete; dieses Bild
                                           vollstaendig; Eintrag gilt        */
    u32 id, format, tag, fpos, flen;    /* Angaben fuer den Dekoder          */
    u32 scale, dur;                     /* Takte je Sekunde; Laenge          */
    s32 shift;                          /* zu jeder Zeit                     */
    u32 vd, total;                      /* Dauer eines Bilds; Laenge in Werten */
    u32 rate, bitrate, anum, aden;
    u8 rot;                             /* Viertel im Uhrzeigersinn          */
    u16 chans, bits, w, h, depth;
    u8  vfr, rsv, nokey;                /* nokey: Datei nennt keine I-Bilder */
    u32 fix;                            /* alle Eintraege gleich gross       */
    u32 per;                            /* PCM: Byte je Eintrag, sonst 0     */
    u16 spp;                            /* QuickTime: Werte je Paket         */
    struct tab t[NTAB];
    /* Zeiger: der naechste Eintrag */
    u32 n, time, off, len, chunk;       /* Nummer (ab 0), Dekodierzeit, Stelle */
    u32 offh;                           /* ab Dateianfang, obere Haelfte     */
    s32 cts;
    u32 tr, tleft, tdelta;              /* stts                              */
    u32 cr, cleft;                      /* ctts                              */
    u32 sr, cin;                        /* stsc: Zeile; Rest in diesem Chunk */
    /* Stuecke: mp = moof, me = dahinter; tp/te = traf; rp = trun, rn Rest */
    u32 mp, me, tp, te, rp, rn, rfl, dlen, ddur, dfl, base, first;
    u32 xlen, xdur, xfl;                /* trex                              */
};
#define RD_BIG
#define RDSLOTS 3                       /* Bild, Ton, Tabellen               */
#include "rdfile.h"
struct st {
    u32 end;
    u32 mbl, mbh;                       /* Grundstelle der Tabellen (moov kann ganz
                                           hinten liegen); gilt ausser beim Lesen
                                           der Bilder und Toene              */
    u16 ntrk, vt;
    u8  cur, frag, cflags, rsv, lead;
    u32 run;                            /* Bild am Stueck seit dem letzten Ton */
    u32 pay, payh, left;
    u32 frag0;                          /* erstes moof                       */
    struct trk t[NTRK];
    struct rdfile f;
};
#define S struct st RD_FAR
#define T struct trk RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static u32 be(const u8 RD_FAR *p)
{
    return (u32)((unsigned)p[0] << 8 | p[1]) << 16 | ((unsigned)p[2] << 8 | p[3]);
}
static unsigned be2(const u8 RD_FAR *p) { return (unsigned)p[0] << 8 | p[1]; }
/* a / b abgerundet (keine Bibliothek) */
#define DIV(a, b) muldiv((a), 1, (b))
#define MUL(a, b) muldiv((a), (b), 1)

/* Atom bei p: Name (wie ID), *b = Inhalt, *e = Ende; 0 = keins */
static u32 atom(S *s, u32 p, u32 end, u32 RD_FAR *b, u32 RD_FAR *e)
{
    u8 RD_FAR *h = s->t[NTRK - 1].t[0].b + 160;         /* Ablage            */
    u32 n;
    if (p >= end || end - p < 8 || rdf(s, p, h, 16) < 8)
        return 0;
    n = be(h);
    *b = p + 8;
    if (n == 1) {                       /* 64 Bit                            */
        n = be(h + 8) ? NONE : be(h + 12);
        *b = p + 16;
        if (n < 16)
            return 0;
    } else if (!n)
        n = NONE;
    else if (n < 8)
        return 0;
    *e = n > end - p ? end : p + n;
    return (u32)h[4] | (u32)h[5] << 8 | (u32)h[6] << 16 | (u32)h[7] << 24;
}
/* Atom name zwischen p und end -> Inhalt oder 0, *e = Ende */
static u32 find(S *s, u32 p, u32 end, u32 name, u32 RD_FAR *e)
{
    u32 b, k;
    unsigned i;
    for (i = 0; i < 2000 && (k = atom(s, p, end, &b, e)) != 0; i++) {
        if (k == name)
            return b;
        p = *e;
    }
    return 0;
}
/* Zeile i der Tabelle -> Zeiger */
static BUF *row(S *s, struct tab RD_FAR *t, u32 i)
{
    unsigned k;
    if (i >= t->n)
        return 0;
    if (t->at == NONE || i < t->at || i - t->at >= t->cnt) {
        k = (unsigned)DIV(sizeof(t->b), t->rec);
        /* rueckwaerts lesen: Fenster davor */
        t->at = i;
        t->cnt = (u8)DIV(rdf(s, t->pos + MUL(i, t->rec), t->b, k * t->rec), t->rec);
        if (!t->cnt) {
            t->at = NONE;
            return 0;
        }
    }
    return t->b + (unsigned)(i - t->at) * t->rec;
}
static u32 cell(S *s, struct tab RD_FAR *t, u32 i, unsigned k)
{
    BUF *p = row(s, t, i);
    return p ? be(p + k) : 0;
}

/* naechstes Atom der obersten Ebene, auch hinter 4 GB; 0 = keins */
static u32 skip(S *s, u32 p, u32 e)
{
    u8 RD_FAR *h = s->t[NTRK - 1].t[0].b + 160;
    u32 n, k;
    if (!s->f.zh)
        return e;
    n = rdf(s, p, h, 16) == 16 ? be(h) : 0;
    k = 0;
    if (n == 1) {
        k = be(h + 8);
        n = be(h + 12);
    }
    if (!(n | k))
        return 0;
    p += s->f.bl;
    k += s->f.bh + (p < s->f.bl);
    n += p;
    return rdgo(s, n, k + (n < p));
}
static void off_add(T *t, u32 n)
{
    t->off += n;
    if (t->off < n)
        t->offh++;
}

/* ---- Zeiger durch die Tabellen ------------------------------------------- */
static void t_size(S *s, T *t)
{
    t->len = t->fix ? t->fix : cell(s, &t->t[T_STSZ], t->n, 0);
}
static int t_chunk(S *s, T *t)          /* an den Anfang von t->chunk        */
{
    struct tab RD_FAR *c = &t->t[T_STSC];
    BUF *p;
    if (t->chunk >= t->t[T_STCO].n)
        return 0;
    while (t->sr + 1 < c->n && cell(s, c, t->sr + 1, 0) <= t->chunk + 1)
        t->sr++;
    t->cin = cell(s, c, t->sr, 4);
    if (!t->cin || (p = row(s, &t->t[T_STCO], t->chunk)) == 0)
        return 0;
    t->offh = 0;
    if (t->t[T_STCO].rec == 8) {
        t->offh = be(p);
        p += 4;
    }
    t->off = be(p);
    return 1;
}
static u32 g4(S *s, u32 p)
{
    u8 RD_FAR *h = s->t[NTRK - 1].t[1].b + 160;
    return rdf(s, p, h, 4) == 4 ? be(h) : 0;
}
/* I-Bild, wenn die Datei es nicht sagt? H.264 und HEVC aus den Daten */
static int peek1(S *s, T *t, u32 p)
{
    u32 e = p + t->len, n, h, q;
    unsigned i, k, j;
    int avc = t->format == ID('h','2','6','4');
    if (!avc && t->format != ID('h','e','v','c'))
        return 0;
    for (i = 0; i < 12 && p < e && e - p > 6; i++) {
        n = g4(s, p);
        h = g4(s, p + 4);
        if (!n || n > e - p - 4)
            return 0;
        k = (unsigned)(h >> 24);
        if (!avc) {
            k = k >> 1 & 63;
            if (k < 32)
                return k >= 16 && k <= 21;
        } else {
            k &= 31;
            if (k == 5)
                return 1;
            if (k >= 1 && k < 5)
                return 0;
            if (k == 6)                 /* Einstieg ohne IDR (recovery point) */
                for (q = p + 5, j = 0; j < 6 && q < p + n; j++) {
                    h = g4(s, q);
                    k = (unsigned)(h >> 24);
                    if (k == 6)
                        return 1;
                    if (k > 127 || (h >> 16 & 255) == 255)
                        break;          /* lang: das Uebrige ist nur Text    */
                    q += (h >> 16 & 255) + 2;
                }
        }
        p += n + 4;
    }
    return 0;
}
static int peek(S *s, T *t)
{
    int k = peek1(s, t, rdgo(s, t->off, t->offh));
    rdbase(s, s->mbl, s->mbh);
    return k;
}
static void t_key(S *s, T *t)
{
    struct tab RD_FAR *k = &t->t[T_STSS];
    u32 lo = 0, hi = k->n, m;
    t->key = !t->nokey;
    if (!hi || t->kind != RK_VIDEO)
        return;
    if (k->at != NONE && t->n + 1 >= cell(s, k, k->at, 0))
        lo = k->at;                     /* meist im Fenster                  */
    while (lo < hi) {
        m = lo + ((hi - lo) >> 1);
        if (k->at != NONE && k->at + k->cnt > lo && k->at + k->cnt <= hi && lo >= k->at)
            m = k->at + k->cnt - 1;     /* erst im Fenster suchen            */
        if (cell(s, k, m, 0) == t->n + 1)
            return;
        if (cell(s, k, m, 0) < t->n + 1)
            lo = m + 1;
        else
            hi = m;
    }
    t->key = 0;
}
static void t_cts(S *s, T *t)
{
    while (!t->cleft && t->cr < t->t[T_CTTS].n) {
        t->cleft = cell(s, &t->t[T_CTTS], t->cr, 0);
        t->cts = (s32)cell(s, &t->t[T_CTTS], t->cr, 4);
        if (!t->cleft)
            t->cr++;
    }
    if (t->cr >= t->t[T_CTTS].n)
        t->cts = 0;
}
static void t_stts(S *s, T *t)
{
    while (!t->tleft && t->tr < t->t[T_STTS].n) {
        t->tleft = cell(s, &t->t[T_STTS], t->tr, 0);
        t->tdelta = cell(s, &t->t[T_STTS], t->tr, 4);
        if (!t->tleft)
            t->tr++;
    }
}
/* auf Eintrag n (fuer PCM darf das mitten im Chunk sein) */
static void t_goto(S *s, T *t, u32 n)
{
    struct tab RD_FAR *c = &t->t[T_STSC];
    u32 k, a, per, i;
    t->n = n;
    t->time = t->tr = t->tleft = t->cr = t->cleft = 0;
    t->cts = 0;
    /* Zeit */
    for (k = n; ; ) {
        t_stts(s, t);
        if (t->tr >= t->t[T_STTS].n)
            break;
        if (k < t->tleft) {
            t->time += MUL(k, t->tdelta);
            t->tleft -= k;
            break;
        }
        t->time += MUL(t->tleft, t->tdelta);
        k -= t->tleft;
        t->tleft = 0;
        t->tr++;
    }
    for (k = n; ; ) {
        t_cts(s, t);
        if (t->cr >= t->t[T_CTTS].n)
            break;
        if (k < t->cleft) {
            t->cleft -= k;
            break;
        }
        k -= t->cleft;
        t->cleft = 0;
        t->cr++;
    }
    /* Chunk */
    t->live = 0;
    for (t->sr = 0, a = n; t->sr < c->n; t->sr++) {
        k = cell(s, c, t->sr, 0) - 1;
        per = cell(s, c, t->sr, 4);
        if (!per)
            return;
        t->chunk = k;
        if (t->sr + 1 < c->n) {
            k = cell(s, c, t->sr + 1, 0) - 1 - k;
            if (a >= MUL(k, per)) {
                a -= MUL(k, per);
                continue;
            }
        }
        k = DIV(a, per);
        t->chunk += k;
        a -= MUL(k, per);
        break;
    }
    if (n >= t->t[T_STSZ].n || !t_chunk(s, t))
        return;
    if (t->fix)
        off_add(t, MUL(a, t->fix));
    else
        for (i = n - a; i < n; i++)
            off_add(t, cell(s, &t->t[T_STSZ], i, 0));
    t->cin -= a;
    t_size(s, t);
    t_key(s, t);
    t->live = 1;
}
/* k Eintraege weiter (k > 1 nur bei PCM, innerhalb des Chunks) */
static void t_next(S *s, T *t, u32 k)
{
    t->n += k;
    if (t->n >= t->t[T_STSZ].n) {
        t->live = 0;
        return;
    }
    t->time += MUL(t->tdelta, k);
    t->tleft = t->tleft > k ? t->tleft - k : 0;
    if (!t->tleft) {
        t->tr++;
        t_stts(s, t);
    }
    if (t->t[T_CTTS].n) {
        if (t->cleft && !--t->cleft)
            t->cr++;
        t_cts(s, t);
    }
    off_add(t, t->per ? MUL(t->len, k) : t->len);
    t->cin -= k;
    if (!t->cin) {
        t->chunk++;
        if (!t_chunk(s, t)) {
            t->live = 0;
            return;
        }
    }
    t_size(s, t);
    t_key(s, t);
}

/* ---- Zeiger durch die Stuecke (moof) ------------------------------------- */
/* Kopf eines trun bei rp (Inhalt) auswerten */
static void f_run(S *s, T *t, u32 b, u32 e)
{
    u32 q = b + 8, z;
    t->rfl = g4(s, b) & 0xFFFFFF;
    t->rn = g4(s, b + 4);
    if (t->rfl & 1) {
        t->off = t->base + g4(s, q);
        q += 4;
    }
    t->first = NONE;
    if (t->rfl & 4) {
        t->first = g4(s, q);
        q += 4;
    }
    /* nicht mehr Eintraege glauben, als ins Atom (oder in die Datei) passen */
    for (z = 0, b = t->rfl >> 8 & 15; b; b &= b - 1)
        z += 4;
    z = !z ? s->end : e > q ? DIV(e - q, z) : 0;
    if (t->rn > z)
        t->rn = z;
    t->rp = q;
}
static void f_sample(S *s, T *t)        /* Eintrag bei rp lesen              */
{
    u32 fl = t->dfl;
    t->len = t->dlen;
    t->tdelta = t->ddur;
    t->cts = 0;
    if (t->rfl & 0x100) { t->tdelta = g4(s, t->rp); t->rp += 4; }
    if (t->rfl & 0x200) { t->len = g4(s, t->rp); t->rp += 4; }
    if (t->rfl & 0x400) { fl = g4(s, t->rp); t->rp += 4; }
    if (t->rfl & 0x800) { t->cts = (s32)g4(s, t->rp); t->rp += 4; }
    if (t->first != NONE) {
        fl = t->first;
        t->first = NONE;
    }
    t->key = t->kind != RK_VIDEO || !(fl & 0x10000UL);
    t->live = 1;
}
/* naechstes traf dieser Spur ab t->tp innerhalb des moof; 0 = keins */
static int f_traf(S *s, T *t)
{
    u32 k, b, e, q, qb, qe, fl;
    while ((k = atom(s, t->tp, t->me, &b, &e)) != 0) {
        t->tp = e;
        if (k != ID('t','r','a','f') || (q = find(s, b, e, ID('t','f','h','d'), &qe)) == 0 ||
            g4(s, q + 4) != t->id)
            continue;
        fl = g4(s, q) & 0xFFFFFF;
        q += 8;
        t->base = t->mp;
        if (fl & 1) { t->base = g4(s, q + 4); q += 8; }
        if (fl & 2) q += 4;
        t->ddur = t->xdur; t->dlen = t->xlen; t->dfl = t->xfl;
        if (fl & 8) { t->ddur = g4(s, q); q += 4; }
        if (fl & 0x10) { t->dlen = g4(s, q); q += 4; }
        if (fl & 0x20) t->dfl = g4(s, q);
        if ((qb = find(s, b, e, ID('t','f','d','t'), &qe)) != 0)
            t->time = g4(s, qb) >> 24 ? g4(s, qb + 8) : g4(s, qb + 4);
        t->off = t->base;
        t->rn = 0;
        t->rp = b;                      /* hier nach trun suchen             */
        t->te = e;
        t->cr = b;                      /* Stelle in den Atomen des traf     */
        return 1;
    }
    return 0;
}
static int f_more(S *s, T *t)           /* naechster trun mit Eintraegen     */
{
    u32 k, b, e;
    for (;;) {
        while (t->te && (k = atom(s, t->cr, t->te, &b, &e)) != 0) {
            t->cr = e;
            if (k != ID('t','r','u','n'))
                continue;
            f_run(s, t, b, e);
            if (t->rn)
                return 1;
        }
        t->te = 0;
        if (t->mp && f_traf(s, t))
            continue;
        /* naechstes moof */
        k = t->mp ? t->me : s->frag0;
        for (;;) {
            t->mp = k;
            k = atom(s, t->mp, s->end, &b, &e);
            if (!k)
                return 0;
            if (k == ID('m','o','o','f'))
                break;
            k = e;
        }
        t->tp = b;
        t->me = e;
    }
}
static void f_next(S *s, T *t)
{
    t->time += t->tdelta;
    t->off += t->len;
    t->n++;
    if (!t->rn && !f_more(s, t)) {
        t->live = 0;
        return;
    }
    t->rn--;
    f_sample(s, t);
}
static void f_start(S *s, T *t, u32 mp) /* mp = 0: von vorn                  */
{
    u32 b, e;
    t->time = t->tdelta = t->len = t->rn = t->te = t->n = 0;
    t->mp = 0;
    if (mp && atom(s, mp, s->end, &b, &e)) {
        t->mp = mp;
        t->tp = b;
        t->me = e;
    }
    t->live = 0;
    f_next(s, t);
    t->n = 0;
}
static void adv(S *s, T *t, u32 k)
{
    if (s->frag)
        f_next(s, t);
    else
        t_next(s, t, k);
}

/* Bildspur ohne Angaben zur Reihenfolge beim Zeigen */
#define DTS(k) (!(k)->t[T_CTTS].n && !((k)->rfl & 0x800))

/* ---- Zeiten -------------------------------------------------------------- */
/* Zeit des Eintrags -> Bildnummer bzw. Werte; negativ = vor dem Anfang laut
   Schnittliste (nur dekodieren) */
static s32 stamp(T *t)
{
    s32 v = (s32)((u32)t->time + (u32)t->cts + (u32)t->shift);
    if (t->kind == RK_VIDEO)
        return v >= 0 ? (s32)DIV((u32)v + (t->vd >> 1), t->vd) :
               t->shift < 0 && !DTS(t) ? -(s32)DIV((u32)-v + (t->vd >> 1), t->vd) : 0;
    if (t->rate == t->scale)
        return v;
    return v < 0 ? -(s32)muldiv((u32)-v, t->rate, t->scale) : (s32)muldiv((u32)v, t->rate, t->scale);
}
static u32 ms(T *t) { return muldiv(t->time, 1000, t->scale); }

/* ---- Oeffnen ------------------------------------------------------------- */
static u32 dlen(S *s, u32 RD_FAR *p)    /* Laenge in esds, 7 Bit je Byte     */
{
    u32 v = 0, k;
    unsigned i;
    for (i = 0; i < 4; i++) {
        k = g4(s, (*p)++) >> 24;
        v = v << 7 | (k & 127);
        if (!(k & 128))
            break;
    }
    return v;
}
/* esds: Art des Stroms; fpos, flen = Angaben */
static unsigned esds(S *s, T *t, u32 p, u32 e)
{
    unsigned art = 0;
    u32 n, q;
    unsigned k, fl;
    p += 4;
    while (p < e) {
        k = (unsigned)(g4(s, p++) >> 24);
        n = dlen(s, &p);
        if (k == 3) {
            fl = (unsigned)(g4(s, p + 2) >> 24);
            p += 3;
            if (fl & 0x80) p += 2;
            if (fl & 0x40) p += 1 + (g4(s, p) >> 24);
            if (fl & 0x20) p += 2;
        } else if (k == 4) {
            art = (unsigned)(g4(s, p) >> 24);
            t->bitrate = g4(s, p + 9);
            p += 13;
        } else if (k == 5) {
            q = e - p;
            t->fpos = p;
            t->flen = n < q ? n : q;
            break;
        } else
            p += n;
    }
    return art;
}
/* Beschreibung bei p (Inhalt des Eintrags), e = Ende, c = Kennung */
static int describe(S *s, T *t, u32 p, u32 e, u32 c, BUF *b)
{
    u32 q, qe, x, k;
    unsigned n, v, art;
    t->tag = c;
    if (rdf(s, p, b, 78) < 20)
        return 0;
    if (t->kind == RK_VIDEO) {
        if (e - p < 78)
            return 0;
        t->w = (u16)be2(b + 24);
        t->h = (u16)be2(b + 26);
        t->depth = (u16)be2(b + 74);
        x = p + 78;
        t->fpos = p - 8;                /* alte Formate: der ganze Eintrag   */
        t->flen = e - t->fpos;
        t->format = c == ID('r','l','e',' ') ? c : vfour(c);
        if ((q = find(s, x, e, ID('p','a','s','p'), &qe)) != 0) {
            t->anum = g4(s, q);
            t->aden = g4(s, q + 4);
        }
        if ((q = find(s, x, e, ID('b','t','r','t'), &qe)) != 0)
            t->bitrate = g4(s, q + 8);
        k = 0;
        switch (c) {
        case ID('a','v','c','1'): case ID('a','v','c','3'): case ID('d','v','a','1'):
        case ID('d','v','a','v'): case ID('A','V','C','1'):
            t->format = ID('h','2','6','4');
            k = ID('a','v','c','C');
            break;
        case ID('h','v','c','1'): case ID('h','e','v','1'): case ID('d','v','h','1'):
        case ID('d','v','h','e'):
            t->format = ID('h','e','v','c');
            k = ID('h','v','c','C');
            break;
        case ID('v','p','0','8'):
            t->format = ID('v','p','8',' ');
            t->flen = 0;
            break;
        case ID('v','p','0','9'):
            t->format = ID('v','p','9',' ');
            t->flen = 0;
            break;
        case ID('a','v','0','1'):
            k = ID('a','v','1','C');
            break;
        case ID('v','c','-','1'):
            t->format = ID('w','v','c','1');
            k = ID('d','v','c','1');
            break;
        case ID('s','2','6','3'): case ID('h','2','6','3'):
            t->format = ID('h','2','6','3');
            t->flen = 0;
            break;
        case ID('S','V','Q','1'): case ID('s','v','q','1'):
            t->flen = 0;
            break;
        case ID('m','p','4','v'): case ID('X','V','I','D'): case ID('D','I','V','X'):
        case ID('3','I','V','2'):
            t->format = ID('m','p','4','v');
            t->flen = 0;
            if ((q = find(s, x, e, ID('e','s','d','s'), &qe)) != 0) {
                art = esds(s, t, q, qe);
                if (art == 0x6A) t->format = ID('m','p','g','2');
                else if (art >= 0x60 && art <= 0x65) t->format = ID('m','p','g','2');
                else if (art == 0x6C) t->format = ID('m','j','p','g');
            }
            break;
        case ID('j','p','e','g'): case ID('m','j','p','a'): case ID('A','V','D','J'):
            t->format = ID('m','j','p','g');
            t->flen = 0;
            break;
        case ID('m','p','g','2'): case ID('m','2','v','1'): case ID('m','p','e','g'):
        case ID('m','1','v',' '):
            t->format = ID('m','p','g','2');
            t->flen = 0;
            break;
        case ID('a','p','c','h'): case ID('a','p','c','n'): case ID('a','p','c','s'):
        case ID('a','p','c','o'): case ID('a','p','4','h'): case ID('a','p','4','x'):
            t->format = ID('p','r','o','r');
            t->flen = 0;
            break;
        case ID('A','V','d','n'): case ID('A','V','d','h'):
            t->format = ID('d','n','x','h');
            t->flen = 0;
            break;
        case ID('p','n','g',' '): case ID('t','g','a',' '): case ID('r','a','w',' '):
            t->flen = 0;
            break;
        default:
            if ((u8)c == 'd' && (u8)(c >> 8) == 'v') {  /* dvc, dvcp, dv5n ... */
                t->format = ID('d','v','s','d');
                t->flen = 0;
            } else if ((c & 0xFFFFFFUL) == (ID('m','x','5',0)) || (c & 0xFFFFFFUL) == ID('m','x','4',0) ||
                       (c & 0xFFFFFFUL) == ID('m','x','3',0) || (c & 0xFFFFUL) == ID('x','d',0,0) ||
                       (c & 0xFFFFUL) == ID('h','d',0,0)) {     /* IMX, XDCAM, HDV */
                t->format = ID('m','p','g','2');
                t->flen = 0;
            }
        }
        if (k) {
            t->flen = 0;
            if ((q = find(s, x, e, k, &qe)) != 0) {
                t->fpos = q;
                t->flen = qe - q;
                if (c == ID('v','c','-','1') && t->flen > 7) {
                    t->fpos += 7;       /* davor Angaben des Behaelters      */
                    t->flen -= 7;
                }
            }
        }
        return t->w && t->h;
    }
    /* Ton */
    v = be2(b + 8);
    t->chans = (u16)be2(b + 16);
    t->bits = (u16)be2(b + 18);
    t->rate = 0;
    if (e - p >= 28 && rdf(s, p, b, 64) >= 28)
        t->rate = be2(b + 24);
    x = p + 28;
    n = 0;                              /* QuickTime: Byte je Paket          */
    if (v == 1) {
        n = (unsigned)be(b + 28 + 8);   /* bytesPerFrame                     */
        x += 16;
    } else if (v == 2)
        x += 36;
    t->fpos = x;
    t->flen = 0;
    t->pack = 1;
    k = t->bits >> 3;
    if ((q = find(s, x, e, ID('w','a','v','e'), &qe)) != 0 && (qe = find(s, q, qe, ID('e','s','d','s'), &k)) != 0) {
        q = qe;
        qe = k;
    } else
        q = find(s, x, e, ID('e','s','d','s'), &qe);
    k = t->bits >> 3;
    switch (c) {
    case ID('m','p','4','a'):
        art = q ? esds(s, t, q, qe) : 0x40;
        t->format = art == 0x69 || art == 0x6B ? ID('m','p','3',' ') :
                    art == 0xA9 || art == 0xAC ? ID('d','t','s',' ') :
                    art == 0xA5 ? ID('a','c','3',' ') : art == 0xA6 ? ID('e','a','c','3') :
                    art == 0xAD ? ID('o','p','u','s') : ID('a','a','c',' ');
        if (t->format != ID('a','a','c',' ')) {
            t->flen = 0;
            t->pack = 0;
        }
        break;
    case ID('.','m','p','3'): case ID('m','s',0,'U'):
        t->format = ID('m','p','3',' ');
        t->pack = 0;
        break;
    case ID('.','m','p','2'):
        t->format = ID('m','p','2',' ');
        t->pack = 0;
        break;
    case ID('a','c','-','3'): case ID('s','a','c','3'):
        t->format = ID('a','c','3',' ');
        t->pack = 0;
        break;
    case ID('e','c','-','3'):
        t->format = ID('e','a','c','3');
        break;
    case ID('d','t','s','c'): case ID('d','t','s','h'): case ID('d','t','s','l'):
    case ID('d','t','s','e'):
        t->format = ID('d','t','s',' ');
        break;
    case ID('a','l','a','c'):
        t->format = c;
        if ((q = find(s, x, e, c, &qe)) != 0 ||
            ((q = find(s, x, e, ID('w','a','v','e'), &qe)) != 0 && (q = find(s, q, qe, c, &qe)) != 0)) {
            t->fpos = q - 8;            /* das ganze Atom                    */
            t->flen = qe - q + 8;
        }
        break;
    case ID('O','p','u','s'):
        t->format = ID('o','p','u','s');
        if ((q = find(s, x, e, ID('d','O','p','s'), &qe)) != 0) {
            t->fpos = q;                /* r_track macht daraus OpusHead     */
            t->flen = qe - q;
        }
        t->rate = 48000UL;
        break;
    case ID('f','L','a','C'):
        t->format = ID('f','l','a','c');
        if ((q = find(s, x, e, ID('d','f','L','a'), &qe)) != 0 && qe - q >= 42) {
            t->fpos = q + 8;            /* STREAMINFO                        */
            t->flen = 34;
        }
        break;
    case ID('s','a','m','r'): t->format = ID('a','m','r','n'); break;
    case ID('s','a','w','b'): t->format = ID('a','m','r','w'); break;
    case ID('Q','D','M','2'): case ID('Q','D','M','C'):
        t->format = lower(c);
        if ((q = find(s, x, e, ID('w','a','v','e'), &qe)) != 0) {
            t->fpos = q;
            t->flen = qe - q;
        }
        t->spp = 1;
        break;
    case ID('M','A','C','3'): case ID('M','A','C','6'): case ID('a','g','s','m'):
        t->format = lower(c);
        t->per = c == ID('a','g','s','m') ? 33 : c == ID('M','A','C','3') ? 2 : 1;
        t->spp = c == ID('a','g','s','m') ? 160 : 6;
        break;
    case ID('i','m','a','4'):
        t->format = ID('i','m','a','q');
        t->per = 34;                    /* je Kanal 34 Byte fuer 64 Werte    */
        t->spp = 64;
        k = 0;
        break;
    case ID('u','l','a','w'): case ID('a','l','a','w'):
        t->format = c;
        t->per = 1;
        break;
    case ID('r','a','w',' '):
    case ID('s','o','w','t'): t->format = ID('p','c','m',' '); t->per = k ? k : 1; break;
    case ID('N','O','N','E'):
    case ID('t','w','o','s'): t->format = ID('p','c','m','b'); t->per = k ? k : 2; break;
    case ID('i','n','2','4'): t->format = ID('p','c','m','b'); t->per = 3; break;
    case ID('i','n','3','2'):
    case ID('f','l','3','2'): t->format = ID('p','c','m','b'); t->per = 4; break;
    case ID('l','p','c','m'): t->format = ID('p','c','m',' '); t->per = k ? k : 2; break;
    default:
        t->format = lower(c);
    }
    if (v == 2 && rdf(s, p + 28, b, 40) == 40) {        /* Rate als double     */
        x = be(b + 4);
        k = be(b + 8);
        n = (unsigned)(x >> 20) & 0x7FF;
        if (n >= 1023 && n < 1023 + 21) {
            x = (x & 0xFFFFFUL) | 0x100000UL;
            t->rate = x >> (1023 + 20 - n);
        }
        t->chans = (u16)be(b + 12);
        t->bits = (u16)be(b + 20);
        if (c == ID('l','p','c','m')) {
            t->per = t->bits >> 3;
            if (be(b + 24) & 2)
                t->format = ID('p','c','m','b');
        }
    }
    if (t->spp == 1) {                  /* QDesign: steht nur in der Fassung 1 */
        t->spp = 0;
        if (v == 1 && rdf(s, p + 28, b, 12) == 12 && be(b) - 1 < 0x7FFF && be(b + 8) - 1 < 0x3FFF) {
            t->spp = (u16)be(b);
            t->per = be(b + 8);
        }
    } else if (t->per) {
        t->pack = 0;
        if (t->per == 34 || t->chans)
            t->per = MUL(t->per, t->chans ? t->chans : 1);
    }
    if (!t->chans)
        t->chans = 1;
    if (!t->rate)
        t->rate = t->scale;
    return 1;
}
static void tabs(S *s, T *t, unsigned i, u32 p, u32 e, unsigned rec, unsigned head)
{
    struct tab RD_FAR *a = &t->t[i];
    u32 n;
    a->at = NONE;
    a->rec = (u8)rec;
    a->n = 0;
    if (!p || e - p < head + 4)
        return;
    n = g4(s, p + head);
    a->pos = p + head + 4;
    a->n = n > DIV(e - a->pos, rec) ? DIV(e - a->pos, rec) : n;
}
static void track(S *s, u32 p, u32 end, u32 mscale, BUF *b)
{
    T *t = &s->t[s->ntrk];
    u32 q, e, x, xe, m, me, bl, ble, k, best;
    unsigned i;
    if (s->ntrk >= NTRK - 1)            /* der letzte Platz ist Ablage       */
        return;
    for (i = 0; i < sizeof(*t); i++)
        ((BUF *)t)[i] = 0;
    if ((q = find(s, p, end, ID('t','k','h','d'), &e)) == 0)
        return;
    t->id = g4(s, q) >> 24 ? g4(s, q + 20) : g4(s, q + 12);
    /* Abbildungsmatrix: nur ganze Vierteldrehungen, Zeile 1 ist (a, b, u) */
    q += g4(s, q) >> 24 ? 52 : 40;
    if (q + 20 <= e) {
        k = g4(s, q);
        x = g4(s, q + 4);
        if (!k && !g4(s, q + 16))
            t->rot = x == 0x10000UL ? 1 : x == 0xFFFF0000UL ? 3 : 0;
        else if (!x && k == 0xFFFF0000UL && g4(s, q + 16) == k)
            t->rot = 2;
    }
    if ((m = find(s, p, end, ID('m','d','i','a'), &me)) == 0 ||
        (q = find(s, m, me, ID('m','d','h','d'), &e)) == 0)
        return;
    if (g4(s, q) >> 24) {
        t->scale = g4(s, q + 20);
        t->dur = g4(s, q + 24) ? 0 : g4(s, q + 28);
    } else {
        t->scale = g4(s, q + 12);
        t->dur = g4(s, q + 16);
    }
    if (!t->scale || t->scale > 100000000UL || (q = find(s, m, me, ID('h','d','l','r'), &e)) == 0)
        return;
    k = g4(s, q + 8);
    t->kind = k == 0x76696465UL ? RK_VIDEO : k == 0x736F756EUL ? RK_AUDIO : 0;
    if (!t->kind || (q = find(s, m, me, ID('m','i','n','f'), &e)) == 0 ||
        (bl = find(s, q, e, ID('s','t','b','l'), &ble)) == 0 ||
        (q = find(s, bl, ble, ID('s','t','s','d'), &e)) == 0)
        return;
    k = atom(s, q + 8, e, &x, &xe);
    if (!k || !describe(s, t, x, xe, k, b))
        return;
    q = find(s, bl, ble, ID('s','t','t','s'), &e);
    tabs(s, t, T_STTS, q, e, 8, 4);
    q = find(s, bl, ble, ID('c','t','t','s'), &e);
    tabs(s, t, T_CTTS, q, e, 8, 4);
    q = find(s, bl, ble, ID('s','t','s','c'), &e);
    tabs(s, t, T_STSC, q, e, 12, 4);
    q = find(s, bl, ble, ID('s','t','s','s'), &e);
    tabs(s, t, T_STSS, q, e, 4, 4);
    t->nokey = q && !t->t[T_STSS].n;
    if ((q = find(s, bl, ble, ID('s','t','c','o'), &e)) != 0)
        tabs(s, t, T_STCO, q, e, 4, 4);
    else {
        q = find(s, bl, ble, ID('c','o','6','4'), &e);
        tabs(s, t, T_STCO, q, e, 8, 4);
    }
    if ((q = find(s, bl, ble, ID('s','t','s','z'), &e)) != 0) {
        tabs(s, t, T_STSZ, q, e, 4, 8);
        t->fix = g4(s, q + 4);
        if (t->fix)
            t->t[T_STSZ].n = g4(s, q + 8);
    }
    if (t->per) {                       /* PCM: QuickTime nennt oft 1        */
        t->fix = t->per;
        if (t->spp && t->t[T_STTS].n &&
            cell(s, &t->t[T_STTS], 0, 4) == 1) {
            /* gezaehlt sind Werte: auf Pakete umrechnen geht nur ueber die
               Chunks */
            t->t[T_STSZ].n = DIV(t->t[T_STSZ].n, t->spp);
            t->rsv = 1;
        }
    }
    /* Schnittliste: Pause am Anfang, dann ab dieser Stelle */
    if ((q = find(s, p, end, ID('e','d','t','s'), &e)) != 0 &&
        (q = find(s, q, e, ID('e','l','s','t'), &e)) != 0) {
        k = g4(s, q) >> 24;
        m = g4(s, q + 4);
        q += 8;
        for (i = 0; i < m && i < 2; i++) {
            x = k ? g4(s, q + 4) : g4(s, q);            /* Dauer             */
            xe = k ? g4(s, q + 12) : g4(s, q + 4);      /* Stelle            */
            q += k ? 20 : 12;
            if (xe == NONE) {
                if (mscale)
                    t->shift = (s32)muldiv(x, t->scale, mscale);
                continue;
            }
            t->shift = (s32)((u32)t->shift - (u32)xe);
            break;
        }
    }
    if (t->kind == RK_VIDEO) {          /* haeufigste Bilddauer              */
        best = 0;
        for (k = 0; k < t->t[T_STTS].n && k < 512; k++)
            if ((x = cell(s, &t->t[T_STTS], k, 0)) > best && cell(s, &t->t[T_STTS], k, 4)) {
                best = x;
                t->vd = cell(s, &t->t[T_STTS], k, 4);
            }
        t->vfr = t->t[T_STTS].n > 2;
        if (s->vt == 0xFFFF)
            s->vt = s->ntrk;
    }
    s->ntrk++;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *b = r->buf;
    u32 p, q, e, k, moov = 0, me = 0, mscale, mdur, x = 0, xe;
    u32 RD_FAR *me4 = (u32 RD_FAR *)(b + 0x800);        /* Ablage: letzte moof */
    unsigned i, j;
    T *t;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = 0xFFFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    for (p = 0, i = 0; i < 4000 && (k = atom(s, p, s->end, &q, &e)) != 0; i++) {
        if (!i && k != ID('f','t','y','p') && k != ID('m','o','o','v') && k != ID('m','d','a','t') &&
            k != ID('w','i','d','e') && k != ID('f','r','e','e') && k != ID('s','k','i','p') &&
            k != ID('p','n','o','t') && k != ID('s','t','y','p'))
            return RDR_NOTMINE;
        if (k == ID('m','o','o','v')) {
            moov = q;
            me = e;
            s->mbl = s->f.bl;
            s->mbh = s->f.bh;
            x = find(s, moov, me, ID('m','v','e','x'), &xe);
        } else if (k == ID('m','o','o','f') && !s->frag0)
            s->frag0 = p;
        if (moov && (s->frag0 || !x))
            break;
        p = skip(s, p, e);
        if (!p)
            break;
    }
    rdbase(s, s->mbl, s->mbh);
    me4[0] = me4[1] = me4[2] = me4[3] = 0;
    if (!moov)
        return i ? RDR_ERR : RDR_NOTMINE;
    if ((q = find(s, moov, me, ID('m','v','h','d'), &e)) == 0)
        return RDR_ERR;
    k = g4(s, q) >> 24;
    mscale = g4(s, q + (k ? 20 : 12));
    mdur = g4(s, q + (k ? 28 : 16));
    for (p = moov; (k = atom(s, p, me, &q, &e)) != 0; p = e)
        if (k == ID('t','r','a','k'))
            track(s, q, e, mscale, b);
    if (!s->ntrk)
        return RDR_EMPTY;
    x = find(s, moov, me, ID('m','v','e','x'), &xe);
    s->frag = x && s->frag0;
    for (i = j = 0; i < s->ntrk; i++) {
        t = &s->t[i];
        if (s->frag) {
            for (p = x; (k = atom(s, p, xe, &q, &e)) != 0; p = e)
                if (k == ID('t','r','e','x') && g4(s, q + 4) == t->id) {
                    t->xdur = g4(s, q + 12);
                    t->xlen = g4(s, q + 16);
                    t->xfl = g4(s, q + 20);
                } else if (k == ID('m','e','h','d') && !mdur)
                    mdur = g4(s, q + (g4(s, q) >> 24 ? 8 : 4));
            t->fix = t->per = t->spp = 0;
            f_start(s, t, 0);
            if (t->live) {
                t->vd = t->tdelta;
                /* 24000/1001 u. dgl. mit wechselnder Dauer: Mittel des ersten Stuecks */
                if (t->kind == RK_VIDEO) {
                    u32 a = t->time, m = t->mp;
                    for (k = 0; k < 300 && t->live && t->mp == m; k++)
                        f_next(s, t);
                    if (k)
                        t->vd = DIV(t->time - a + (k >> 1), k);
                    f_start(s, t, 0);
                }
            }
            if (!t->dur && mscale)
                t->dur = muldiv(mdur, t->scale, mscale);
            if (!t->dur && t->live) {   /* steht nirgends: die letzten Stuecke */
                if (!me4[0])
                    for (p = s->frag0; (k = atom(s, p, s->end, &q, &e)) != 0; p = e)
                        if (k == ID('m','o','o','f')) {
                            me4[3] = me4[2]; me4[2] = me4[1]; me4[1] = me4[0];
                            me4[0] = p;
                        }
                q = me4[3] ? me4[3] : s->frag0;
                for (f_start(s, t, q); t->live; f_next(s, t))
                    ;
                t->dur = t->time;
                f_start(s, t, 0);
            }
        } else
            t_goto(s, t, 0);
        if (!t->vd)
            t->vd = t->scale > 25 ? DIV(t->scale, 25) : 1;
        k = t->dur;
        if (t->shift < 0 && (s32)(k + (u32)t->shift) > 0 && (t->kind != RK_VIDEO || DTS(t)))
            k += t->shift;
        t->total = t->kind == RK_VIDEO ? DIV(k + (t->vd >> 1), t->vd) : muldiv(k, t->rate, t->scale);
        if (t->kind == RK_VIDEO && !s->frag && !t->vfr && t->total < t->t[T_STSZ].n)
            t->total = t->t[T_STSZ].n;
        j |= t->live;
    }
    if (!j)
        return RDR_EMPTY;
    s->cur = 0xFF;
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
    T *t;
    unsigned i;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 0x1000)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q) + 64; i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->id;
    q->format = t->format;
    q->bitrate = t->bitrate;
    q->total.lo = t->total;
    q->flags = RT_PACKET;
    r->off = sizeof(*q);
    i = t->flen > 0xF00 ? 0xF00 : (unsigned)t->flen;
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        if (!t->pack)
            q->flags = 0;
        r->len = (u16)rdf(s, t->fpos, x, i);
        if (t->format == ID('o','p','u','s') && r->len >= 11) { /* dOps -> OpusHead */
            for (i = r->len; i--; )
                x[i + 8] = x[i];
            r->len += 8;
            for (i = 0; i < 8; i++)
                x[i] = (u8)"OpusHead"[i];
            x[8] = 1;
            i = x[10]; x[10] = x[11]; x[11] = (u8)i;
            i = x[12]; x[12] = x[15]; x[15] = (u8)i;
            i = x[13]; x[13] = x[14]; x[14] = (u8)i;
            i = x[16]; x[16] = x[17]; x[17] = (u8)i;
        } else if (t->per && !t->pack) { /* WAVEFORMATEX                     */
            le(x, t->bits > 32 || t->tag == ID('f','l','3','2') ? 3 : 1, 2);
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            le(x + 8, MUL(t->rate, t->per), 4);
            le(x + 12, t->per, 2);
            le(x + 14, t->bits, 2);
            r->len = 18;
        }
        return RDR_OK;
    }
    q->tnum = q->fden = t->vd;
    q->tden = q->fnum = t->scale;
    q->width = t->w;
    q->height = t->h;
    q->rot = t->rot;
    q->anum = t->anum && t->aden ? t->anum : 1;
    q->aden = t->anum && t->aden ? t->aden : 1;
    q->dur = 1;
    q->flags |= RT_BMIH | (t->vfr ? RT_VFR : 0) | (DTS(t) ? RT_DTS : 0);
    le(x, 40, 4);
    le(x + 4, t->w, 4);
    le(x + 8, t->h, 4);
    le(x + 12, 1, 2);
    le(x + 14, t->depth, 2);
    le(x + 16, t->tag, 4);
    r->len = (u16)(40 + rdf(s, t->fpos, x + 40, i));
    return RDR_OK;
}

/* Zeit der Spur fuer die Reihenfolge. Liegt viel Bild am Stueck in der Datei,
   ehe wieder Ton kommt (Chunks von einer Sekunde sind ueblich, bei HD ueber 1 MB),
   geht der Ton zwei Sekunden voraus: sonst muss erst der ganze Bild-Chunk in
   die Warteschlange passen, und der Ton dahinter kommt zu spaet.
   Einmal gesehen, bleibt es dabei (lead): an den Chunkgrenzen liegen sie nah
   beieinander */
#define LEAD    2000                    /* ms                                */
#define FARGAP  0x20000UL               /* Byte                              */
static u32 order(S *s, T *t)
{
    u32 m = ms(t);
    /* PCM ueber 192 KB/s fuellte seine Warteschlange allein */
    if (s->lead && t->kind == RK_AUDIO &&
        (!t->per || t->rsv || !t->tdelta || muldiv(t->per, t->scale, t->tdelta) < 0x30000UL))
        return m > LEAD ? m - LEAD : 0;
    return m;
}

/* Bild gegen die Uhr der Wiedergabe (now, ms): ist es schon zu spaet, weiter
   beim ersten I-Bild, das fruehestens in einer Sekunde dran ist. Sonst laese ein zu langsames Netz Bilder, die keiner mehr sieht, und der
   Ton setzte nach jedem Chunk aus */
static void late(S *s, u32 now)
{
    T *t;
    unsigned i, k;
    for (i = 0; i < s->ntrk; i++) {
        t = &s->t[i];
        if (t->kind != RK_VIDEO || !t->live)
            continue;
        if (ms(t) + 200 >= now)
            continue;
        for (k = 0; t->live && k < 3000; k++) {
            adv(s, t, 1);
            if (t->live && ms(t) >= now + 1000 && (t->key || peek(s, t)))
                break;
        }
        s->cur = 0xFF;
    }
}

/* Solange der Ton genug Vorrat hat (now = 0): in der Reihenfolge der Datei,
   damit das Netz vorauslesen kann, hoechstens FARMS vor der Spur, die am
   weitesten zurueck ist (die Spuren koennen auch ganz hintereinander liegen) */
#define FARMS   3000                    /* ms                                */
static unsigned inorder(S *s, unsigned mask)
{
    unsigned i, n = 0xFF;
    u32 m, min = NONE;
    T *t;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].live && (!mask || mask >> i & 1) && (m = ms(&s->t[i])) < min)
            min = m;
    for (i = 0; i < s->ntrk; i++) {
        t = &s->t[i];
        if (!t->live || (mask && !(mask >> i & 1)) || ms(t) - min > FARMS)
            continue;
        if (n == 0xFF || t->offh < s->t[n].offh ||
            (t->offh == s->t[n].offh && t->off < s->t[n].off))
            n = i;
    }
    return n;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    T *t;
    u32 k, best, m;
    unsigned i, n;
    s32 v;
again:
    r->len = r->pflags = 0;
    if (!s->left) {
        if (r->size >= sizeof(*r) && r->now)
            late(s, r->now);
        /* bei der Spur bleiben, solange ihr Chunk reicht und sie nicht mehr als
           eine Sekunde voraus ist; sonst die, die am weitesten zurueck ist */
        best = NONE;
        n = 0xFF;
        if (!(r->size >= sizeof(*r) && r->now))
            n = inorder(s, r->mask);
        else
        for (i = 0; i < s->ntrk; i++) {
            if (!s->t[i].live || (r->mask && !(r->mask >> i & 1)))
                continue;
            m = order(s, &s->t[i]);
            if (m < best || (m == best && s->t[i].kind == RK_AUDIO)) {
                best = m;
                n = i;
            }
        }
        if (n == 0xFF) {
            r->pflags = CP_LAST;
            return;
        }
        if (s->cur != 0xFF && best != NONE) {
            t = &s->t[s->cur];
            if (t->live && !s->rsv && order(s, t) < best + (s->lead && t->kind == RK_VIDEO ? 1 : 1000) && (!r->mask || r->mask >> s->cur & 1))
                n = s->cur;
        }
        s->cur = (u8)n;
        t = &s->t[n];
        s->pay = t->off;
        s->payh = t->offh;
        v = stamp(t);
        r->pts.lo = (u32)v;
        r->pts.hi = v < 0 ? NONE : 0;
        s->cflags = CP_START | CP_PTS | (t->key || peek(s, t) ? CP_KEY : 0);
        k = 1;
        m = t->len;
        if (t->per && t->kind == RK_AUDIO) {    /* viele auf einmal          */
            k = DIV(r->bufsize > 0x4000 ? 0x4000 : r->bufsize, t->per);
            if (t->rsv)
                m = DIV(t->cin, t->spp), k = k > m ? m : k;
            else if (k > t->cin)
                k = t->cin;
            if (!k || t->pack)
                k = 1;
            m = MUL(k, t->per);
        }
        s->left = m;
        s->run = t->kind == RK_VIDEO ? s->run + m : 0;
        if (s->run > FARGAP)
            s->lead = 1;
        i = (unsigned)t->chunk;
        if (t->rsv) {                   /* nach Werten gezaehlt              */
            t->n += k;
            k = MUL(k, t->spp);
            t->time += k;
            off_add(t, m);
            t->cin -= k > t->cin ? t->cin : k;
            if (t->cin < t->spp) {
                t->chunk++;
                t->live = (u8)(t->n < t->t[T_STSZ].n && t_chunk(s, t));
            }
        } else
            adv(s, t, k);
        s->rsv = (u8)(s->frag ? !t->live || t->off != s->pay + m : i != (unsigned)t->chunk);
        if (!m) {
            r_next(s, r);               /* leeres Bild                       */
            return;
        }
    }
    r->track = s->cur;
    n = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
    if (s->left < n)
        n = (unsigned)s->left;
    n = rdf(s, rdgo(s, s->pay, s->payh), r->buf, n);
    rdbase(s, s->mbl, s->mbh);
    if (!n) {                           /* abgeschnitten: nur diese Spur ist
                                           zu Ende, sie kann voraus sein     */
        s->left = 0;
        s->t[s->cur].live = 0;
        goto again;
    }
    s->pay += n;
    if (s->pay < n)
        s->payh++;
    s->left -= n;
    r->len = (u16)n;
    r->pflags = s->cflags;
    s->cflags = 0;
    if (!s->left)
        r->pflags |= CP_END;
}

/* Spur auf den letzten Eintrag mit Dekodierzeit <= want, bei Bild auf das
   vollstaendige davor */
static void t_seek(S *s, T *t, u32 want)
{
    struct tab RD_FAR *k = &t->t[T_STSS];
    u32 n = 0, d, c, i, lo, hi, m, at = 0;
    if (s->frag) {
        u32 p, b, e, good = s->frag0, q, qe, te;
        /* letztes moof, das nicht spaeter beginnt; mit eigenen Zeigern lesen */
        for (p = s->frag0; (c = atom(s, p, s->end, &b, &e)) != 0; p = e) {
            if (c != ID('m','o','o','f'))
                continue;
            for (; (c = atom(s, b, e, &q, &te)) != 0; b = te) {
                if (c != ID('t','r','a','f') || (i = find(s, q, te, ID('t','f','h','d'), &qe)) == 0 ||
                    g4(s, i + 4) != t->id || (i = find(s, q, te, ID('t','f','d','t'), &qe)) == 0)
                    continue;
                d = g4(s, i) >> 24 ? g4(s, i + 8) : g4(s, i + 4);
                if (d > want)
                    goto found;
                good = p;
            }
        }
    found:
        f_start(s, t, good);
        if (t->kind == RK_VIDEO) {      /* letztes I-Bild darin              */
            m = NONE;
            for (i = 0; t->live && t->mp == good && t->time <= want; i++) {
                if (t->key || peek(s, t))
                    m = i;
                f_next(s, t);
            }
            if (m == NONE) {            /* das letzte Stueck, das mit einem beginnt */
                for (p = q = s->frag0; p < good && (c = atom(s, p, s->end, &b, &e)) != 0; p = e)
                    if (c == ID('m','o','o','f')) {
                        f_start(s, t, p);
                        if (t->live && t->mp == p && (t->key || peek(s, t)))
                            q = p;
                    }
                good = q;
                m = 0;
            }
            f_start(s, t, good);
            for (i = 0; i < m; i++)
                f_next(s, t);
        } else
            while (t->live && t->time + t->tdelta <= want)
                f_next(s, t);
        return;
    }
    for (i = 0; i < t->t[T_STTS].n; i++) {
        c = cell(s, &t->t[T_STTS], i, 0);
        d = cell(s, &t->t[T_STTS], i, 4);
        if (d && want - at < MUL(c, d)) {
            n += DIV(want - at, d);
            break;
        }
        at += MUL(c, d);
        n += c;
    }
    d = t->t[T_STSZ].n;
    if (t->rsv) {                       /* ima4: auf den Chunk               */
        t_goto(s, t, 0);
        while (t->live && t->time + t->cin <= want) {
            t->time += t->cin;
            t->n += DIV(t->cin, t->spp);
            t->chunk++;
            t->live = (u8)t_chunk(s, t);
        }
        return;
    }
    if (n >= d)
        n = d ? d - 1 : 0;
    if (t->kind == RK_VIDEO && k->n) {
        for (lo = 0, hi = k->n; hi - lo > 1; ) {
            m = lo + ((hi - lo) >> 1);
            if (cell(s, k, m, 0) <= n + 1)
                lo = m;
            else
                hi = m;
        }
        n = cell(s, k, lo, 0);
        n = n ? n - 1 : 0;
    }
    t_goto(s, t, n);
    if (t->nokey)
        for (i = 0; i < 600 && n && t->live && !peek(s, t); i++)
            t_goto(s, t, --n);
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    T *v;
    T *t;
    u32 want = r->pts.lo, w, m;
    s32 x;
    u32 k = r->track;
    unsigned i;
    s->left = 0;
    s->cur = 0xFF;
    s->rsv = 0;
    if (k >= s->ntrk)
        return RDR_ERR;
    if (r->pts.hi & 0x80000000UL)
        want = 0;
    v = &s->t[k];
    /* gewuenschte Zeit in Takten der Spur */
    w = v->kind == RK_VIDEO ? MUL(want, v->vd) : muldiv(want, v->scale, v->rate);
    x = (s32)(w - (u32)v->shift);
    m = x < 0 ? 0 : (u32)x;
    if (v->kind == RK_VIDEO) {
        /* die Zeigezeit liegt hinter der Dekodierzeit, das I-Bild darf es aber
           nicht: notfalls eins weiter zurueck */
        t_seek(s, v, m);
        if (DTS(v)) {                   /* I-Bild erscheint bis zu 3 spaeter */
            x = (s32)(m - MUL(v->vd, 3));
            t_seek(s, v, x > 0 ? (u32)x : 0);
        }
        for (i = 0; i < 64 && v->live && v->n && stamp(v) > (s32)want && v->time; i++) {
            m = v->n;                   /* kaputte Tabellen: nicht kreisen   */
            t_seek(s, v, v->time - 1);
            if (v->n >= m)
                break;
        }
    } else
        t_seek(s, v, m);
    r->pts.lo = v->live && stamp(v) > 0 ? (u32)stamp(v) : 0;
    r->pts.hi = 0;
    /* die uebrigen ab der Zeit, an der es weitergeht. Ton etwas frueher: der
       Dekoder braucht Vorlauf */
    x = (s32)((u32)v->time + (u32)v->cts + (u32)v->shift);
    w = x < 0 ? 0 : muldiv((u32)x, 1000, v->scale);
    w = w > 100 ? w - 100 : 0;
    for (i = 0; i < s->ntrk; i++) {
        if (i == k)
            continue;
        t = &s->t[i];
        x = (s32)(muldiv(w, t->scale, 1000) - (u32)t->shift);
        t_seek(s, t, x < 0 ? 0 : (u32)x);
    }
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
    unsigned i;
    if (r->fn != RD_INFO)
        s->f.pace = r->size >= sizeof(*r) ? r->pace : 0;
    switch (r->fn) {
    case RD_INFO: {
        struct rdr_info RD_FAR *q = (struct rdr_info RD_FAR *)r->buf;
        q->abi = RDR_ABI;
        q->state = sizeof(struct st);
        scpy(q->name, "AT-DOS MP4");
        scpy(q->exts, "MP4 M4V MOV QT 3GP 3G2 F4V");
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
        for (i = 0; i < s->ntrk; i++)
            if (s->frag)
                f_start(s, &s->t[i], 0);
            else
                t_goto(s, &s->t[i], 0);
        s->left = 0;
        s->cur = 0xFF;
        s->rsv = 0;
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
