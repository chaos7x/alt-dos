/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * avi.c - Dateileser AVI.RDR (codec/reader.h 1.1, docs/MEDIEN.md): AVI-Filme,
 * auch mit mehreren Tonspuren und ueber 1 GB (OpenDML: weitere RIFF AVIX).
 *
 * Bilder zaehlen je Stueck, auch leere (das Bild davor bleibt stehen). Gesprungen
 * wird ueber den Index idx1; wo er fehlt oder zu Ende ist, laeuft der Leser die
 * Stuecke selbst ab und erkennt I-Bilder am ersten Byte. Unterwegs merkt er sich
 * alle paar hundert Eintraege den Stand aller Spuren (cp), damit der naechste
 * Sprung nicht von vorn zaehlen muss.
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;

#define NTRK    6
#define NCP     48
#define WIN     64
#define NONE    0xFFFFFFFFUL
#define NOSTR   0xFF

struct trk {
    u8  id, kind, vbr, peek;            /* Strom; RK_*; je Stueck gezaehlt;
                                           I-Bild ohne Index: PK_*           */
    u32 format, fpos, flen;             /* Angaben fuer den Dekoder          */
    u32 num, den;                       /* Ton: Einheiten -> Werte; Bild:
                                           Dauer eines Bilds                 */
    u32 unit, first, total;             /* Byte je Einheit; Wert am Anfang   */
    u32 rate, bitrate;
    unsigned short chans, bits, w, h;
    u32 n;                              /* Lesestelle in Einheiten           */
};
#define PK_ALL  0                       /* jedes                             */
#define PK_MP4  1                       /* am ersten Byte                    */
#define PK_CVID 2                       /* an der Art des ersten Streifens   */
#define PK_ONE  3                       /* nur das erste ist sicher          */
struct cp { u32 at; u8 walk; u32 pal; u32 n[NTRK]; };
struct st {
    unsigned short h, ntrk, vt;
    unsigned short pace;                /* wie in struct rdr_req             */
    u32 fp, end;                        /* fuer FAPI_SEEK; Dateilaenge       */
    u32 movi;                           /* erstes Stueck                     */
    u32 idx, idxn, base;                /* Index: Stelle, Eintraege, Bezug   */
    u32 past;                           /* erstes Stueck hinter dem Index    */
    /* Lesen */
    u32 gp, pay, left;                  /* naechstes Stueck; Rest von diesem */
    u8  cur, cflags, wait;              /* Spur; CP_*; warten auf Bild key   */
    u32 cn, key;
    /* Aufzaehler */
    u32 at, wat;                        /* Eintrag bzw. Stelle; Fenster      */
    u8  walk;
    unsigned short wn;
    u32 n[NTRK];                        /* Stand davor                       */
    u8  et, ekey, epal;                 /* Eintrag: Spur, I-Bild, Farbtabelle */
    u8  nokey;                          /* dem Index ist da nicht zu trauen  */
    u32 epp;                            /* juengste Farbtabelle davor        */
    u32 pal;                            /* diese vor dem naechsten Bild      */
    u32 epos, elen;
    unsigned short ncp, step, since;
    struct cp cp[NCP];
    struct trk t[NTRK];
    u32 bat;
    unsigned short bn;
    u8  b[WIN];
};
#define S struct st RD_FAR
#define BUF u8 RD_FAR

#if defined(__linux__)
#include <unistd.h>
static unsigned rdf(S *s, u32 pos, void *p, unsigned n)
{
    long k = pread(s->h, p, n, pos);
    return k < 0 ? 0 : (unsigned)k;
}
static u32 fsize(S *s) { return (u32)lseek(s->h, 0, SEEK_END); }
#else
static unsigned far_(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux far_ = "push ds" "mov ds,si" \
    0x9A 0x00 0x00 0x23 0x00 "pop ds" \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] __value [__ax] __modify [__bx __cx __dx __si];
#define FP_S(p) ((unsigned)((unsigned long)(void __far *)(p) >> 16))
#define FP_O(p) ((unsigned)(unsigned long)(void __far *)(p))
#define F_READ 0x0F                     /* FAPI_READ, FAPI_SEEK (fapi_abi.h) */
#define F_SEEK 0x2C
#define F_SLEEP 0x04                    /* FAPI_SLEEP, FAPI_QTICKS          */
#define F_TICKS 0x50
static unsigned rdf(S *s, u32 pos, void __far *p, unsigned n)
{
    unsigned i, t;
    s->fp = pos;
    if (pos >= s->end || far_(F_SEEK, FP_S(&s->fp), s->h, FP_O(&s->fp), 0))
        return 0;
    if (s->pace)
        t = far_(F_TICKS, FP_S(s), 0, 0, 0);
    i = far_(F_READ, FP_S(p), s->h, FP_O(p), n);
    if (s->pace && (t = far_(F_TICKS, FP_S(s), 0, 0, 0) - t) != 0)
        far_(F_SLEEP, FP_S(s), (t > 50 ? 50 : t) * 10 * s->pace, 0, 0);
    return i > n ? 0 : i;
}
static u32 fsize(S *s)
{
    s->fp = 0;
    return far_(F_SEEK, FP_S(&s->fp), s->h, FP_O(&s->fp), 2) ? 0 : s->fp;
}
#endif

/* n (bis 40) Byte ab pos im Fenster? -> Zeiger oder 0 */
static BUF *see(S *s, u32 pos, unsigned n)
{
    if (s->bat == NONE || pos < s->bat || pos - s->bat + n > s->bn) {
        s->bat = pos;
        s->bn = (unsigned short)rdf(s, pos, s->b, WIN);
        if (s->bn < n) {
            s->bat = NONE;
            return 0;
        }
    }
    return s->b + (unsigned)(pos - s->bat);
}
static unsigned w2(const u8 RD_FAR *p) { return p[0] | (unsigned)p[1] << 8; }
static u32 w4(const u8 RD_FAR *p)
{
    return (u32)w2(p + 2) << 16 | w2(p);
}
#define ID CODEC_ID
static u32 gcd(u32 a, u32 b)
{
    u32 r;
    while (b) {
        r = a - muldiv(muldiv(a, 1, b), b, 1);
        a = b;
        b = r;
    }
    return a ? a : 1;
}
/* a/b kuerzen, so genau es geht, bis a * b in 32 Bit passt (Kettenbruch) */
static void ratio(u32 RD_FAR *pa, u32 RD_FAR *pb)
{
    u32 a = *pa, b = *pb, p0 = 0, p1 = 1, q0 = 1, q1 = 0, k, r, p, q;
    while (b) {
        k = muldiv(a, 1, b);
        r = a - muldiv(k, b, 1);
        if (q1 && (k > 0xFFFFFFUL || muldiv(k, p1, 1) > 0xFFFFFFUL || muldiv(k, q1, 1) > 0xFFFFFFUL))
            break;
        p = muldiv(k, p1, 1) + p0;
        q = muldiv(k, q1, 1) + q0;
        if (p && q1 && muldiv(p, q, 0xF0000000UL))
            break;
        p0 = p1, p1 = p, q0 = q1, q1 = q;
        a = b;
        b = r;
    }
    *pa = p1;
    *pb = q1;
}

/* ---- Stuecke ------------------------------------------------------------- */
/* Kennung "01wb" -> Spur */
static u8 track_of(S *s, const u8 RD_FAR *p)
{
    unsigned i, k;
    if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9')
        return NOSTR;
    k = (p[0] - '0') * 10 + p[1] - '0';
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].id == k) {
            s->epal = p[2] == 'p' && p[3] == 'c';
            return (u8)((p[2] == 'w') == (s->t[i].kind == RK_AUDIO) ? i : NOSTR);
        }
    return NOSTR;
}
/* naechstes Stueck einer Spur ab *pos: et, epos (Kopf), elen; *pos dahinter */
static int chunk(S *s, u32 RD_FAR *pos)
{
    BUF *p;
    u32 id, n, bad = 0;
    while ((p = see(s, *pos, 12)) != 0 || (p = see(s, *pos, 8)) != 0) {
        id = w4(p);
        n = w4(p + 4);
        if (id == ID('L','I','S','T') || id == ID('R','I','F','F')) {
            id = s->bn - (unsigned)(*pos - s->bat) >= 12 ? w4(p + 8) : 0;
            if (id == ID('m','o','v','i') || id == ID('r','e','c',' ') || id == ID('A','V','I','X')) {
                *pos += 12;
                continue;
            }
        } else if ((s->et = track_of(s, p)) != NOSTR) {
            s->epos = *pos;
            s->elen = n;
            if (n > s->end - *pos - 8)  /* abgeschnitten                     */
                s->elen = s->end - *pos - 8;
            *pos += 8 + s->elen;
            if (*pos & 1 && *pos < s->end)
                ++*pos;
            return 1;
        } else if (p[0] < ' ' || p[0] > 'z' || p[1] < ' ' || p[1] > 'z' || p[2] < ' ' || p[2] > 'z') {
            if (++bad > 0x40000UL)      /* kaputt: weitersuchen              */
                return 0;
            ++*pos;
            continue;
        }
        if (n > s->end - *pos - 8)
            return 0;
        *pos += 8 + n + (n & 1);
    }
    return 0;
}
static u32 units(S *s, struct trk RD_FAR *t, u32 len)
{
    if (t->kind == RK_VIDEO)
        return !s->epal;
    if (!t->vbr)
        return t->unit > 1 ? muldiv(len, 1, t->unit) : len;
    if (!len)
        return 0;
    return t->unit > 1 ? muldiv(len + t->unit - 1, 1, t->unit) : 1;
}
/* Aufzaehler auf den Merkpunkt i */
static void enum_at(S *s, unsigned i)
{
    unsigned k;
    s->at = s->cp[i].at;
    s->walk = s->cp[i].walk;
    s->epp = s->cp[i].pal;
    s->since = 0;
    for (k = 0; k < NTRK; k++)
        s->n[k] = s->cp[i].n[k];
}
/* naechster Eintrag; b = Ablage fuer den Index. s->n: Stand davor, den Eintrag
   zaehlt der Rufer mit enum_ok dazu */
#define IDXN 1792                       /* 28 KB                             */
static int enum_next(S *s, BUF *b)
{
    BUF *p;
    unsigned i;
    for (;;) {
        if (s->walk) {
            if (!chunk(s, &s->at))
                return 0;
            switch (s->t[s->et].peek) {
            case PK_MP4:
                s->ekey = (u8)(s->elen && (p = see(s, s->epos + 8, 1)) != 0 && !(*p & 0xC0));
                break;
            case PK_CVID:
                s->ekey = (u8)(s->elen > 10 && (p = see(s, s->epos + 18, 1)) != 0 && *p == 0x10);
                break;
            case PK_ONE:
                s->ekey = !s->n[s->et];
                break;
            default:
                s->ekey = 1;
            }
            return 1;
        }
        if (s->at >= s->idxn) {
            s->walk = 1;
            s->at = s->past;
            continue;
        }
        if (s->wat == NONE || s->at < s->wat || s->at - s->wat >= s->wn) {
            s->wat = s->at;
            s->wn = (unsigned short)(rdf(s, s->idx + (s->at << 4), b, IDXN * 16) >> 4);
            if (!s->wn)
                return 0;
        }
        i = (unsigned)(s->at - s->wat) << 4;
        p = b + i;
        s->at++;
        s->et = track_of(s, p);
        if (s->et == NOSTR)
            continue;
        s->ekey = (u8)(s->nokey ? !s->n[s->et] : p[4] >> 4 & 1);
        s->epos = s->base + w4(p + 8);
        s->elen = w4(p + 12);
        return 1;
    }
}
static void enum_ok(S *s)
{
    unsigned i, k;
    if (s->epal && s->et == s->vt)
        s->epp = s->epos;
    s->n[s->et] += units(s, &s->t[s->et], s->elen);
    if (++s->since < s->step)
        return;
    s->since = 0;
    if (s->n[s->vt] <= s->cp[s->ncp - 1].n[s->vt])
        return;                         /* hier waren wir schon              */
    if (s->ncp == NCP) {
        for (i = k = 0; i < NCP; i += 2)
            s->cp[k++] = s->cp[i];
        s->ncp = (unsigned short)k;
        if (s->step < 0x4000)
            s->step <<= 1;
    }
    i = s->ncp++;
    s->cp[i].at = s->at;
    s->cp[i].walk = s->walk;
    s->cp[i].pal = s->epp;
    for (k = 0; k < NTRK; k++)
        s->cp[i].n[k] = s->n[k];
}

/* ---- Oeffnen ------------------------------------------------------------- */
static u32 vformat(struct trk RD_FAR *t, u32 c)
{
    BUF *p = (BUF *)&c;
    unsigned i;
    for (i = 0; i < 4; i++)
        if (p[i] >= 'A' && p[i] <= 'Z')
            p[i] += 32;
    if (c == ID('d','i','v','3') || c == ID('d','i','v','4') || c == ID('d','i','v','5') ||
        c == ID('d','i','v','6') || c == ID('m','p','4','3') || c == ID('m','p','g','3') ||
        c == ID('a','p','4','1') || c == ID('c','o','l','1') || c == ID('c','o','l','0'))
        c = ID('d','i','v','3');
    else if (c == ID('d','i','v','2'))
        c = ID('m','p','4','2');
    else if (!c || c == ID('r','g','b',' ') || c == ID('r','a','w',' '))
        c = ID('d','i','b',' ');
    else if (c == 1 || c == 2 || c == ID('r','l','e',' '))
        c = ID('m','r','l','e');
    else if (c == ID('m','s','v','c') || c == ID('w','h','a','m'))
        c = ID('c','r','a','m');
    t->peek = c == ID('d','i','v','3') || c == ID('m','p','4','2') ? PK_MP4 :
              c == ID('c','v','i','d') ? PK_CVID :
              c == ID('m','r','l','e') || c == ID('c','r','a','m') ? PK_ONE : PK_ALL;
    return c;
}
static u32 aformat(BUF *b, unsigned len)
{
    unsigned tag = w2(b);
    if (tag == 0xFFFE)
        tag = len >= 40 ? w2(b + 24) : 0;
    switch (tag) {
    case 1: case 3: return ID('p','c','m',' ');
    case 2:         return ID('m','s','a','d');
    case 6:         return ID('a','l','a','w');
    case 7:         return ID('u','l','a','w');
    case 0x11:      return ID('i','m','a','w');
    case 0x50:      return ID('m','p','2',' ');
    case 0x55:      return ID('m','p','3',' ');
    case 0x160:     return ID('w','m','a','1');
    case 0x161:     return ID('w','m','a','2');
    case 0x2000:    return ID('a','c','3',' ');
    }
    return 0;
}
/* strh bei q, strf bei f */
static void stream(S *s, unsigned id, u32 q, u32 f, u32 flen, BUF *b)
{
    struct trk RD_FAR *t = &s->t[s->ntrk];
    u32 type, scale, rate, start, len, size, g;
    unsigned n, i;
    if (s->ntrk == NTRK || rdf(s, q, b, 48) < 48)
        return;
    type = w4(b);
    scale = w4(b + 20);
    rate = w4(b + 24);
    start = w4(b + 28);
    len = w4(b + 32);
    size = w4(b + 44);
    if (!scale || !rate)
        return;
    n = flen > 256 ? 256 : (unsigned)flen;
    if (rdf(s, f, b, n) < n)
        return;
    for (i = 0; i < sizeof(*t); i++)
        ((BUF *)t)[i] = 0;
    t->id = (u8)id;
    if (type == ID('v','i','d','s') && n >= 40) {
        t->kind = RK_VIDEO;
        t->w = (unsigned short)w2(b + 4);
        t->h = (unsigned short)w2(b + 8);
        if (b[11] & 0x80)
            t->h = (unsigned short)-(int)t->h;
        t->format = vformat(t, w4(b + 16));
        t->num = scale;
        t->den = rate;
        ratio(&t->num, &t->den);
        t->total = len;
        t->fpos = f + 40;
        t->flen = n - 40;
        if (t->peek > PK_MP4 || t->format == ID('d','i','b',' ')) {
            t->fpos = f;                /* samt Kopf und Farbtabelle         */
            t->flen = flen > 1064 ? 1064 : flen;
        }
        if (s->vt == 0xFFFF)
            s->vt = s->ntrk;
    } else if (type == ID('a','u','d','s') && n >= 16) {
        t->kind = RK_AUDIO;
        t->format = aformat(b, n);
        t->chans = (unsigned short)w2(b + 2);
        t->rate = w4(b + 4);
        t->bitrate = muldiv(w4(b + 8), 8, 1);
        t->unit = w2(b + 12);
        t->bits = (unsigned short)w2(b + 14);
        t->fpos = f;
        t->flen = n;
        t->vbr = !size;
        if (size)
            t->unit = size;
        if (!t->rate || !t->chans || !t->unit)
            return;
        /* Werte = Einheiten * scale / rate * Abtastrate */
        g = gcd(t->rate, rate);
        t->num = muldiv(t->rate, 1, g);
        t->den = muldiv(rate, 1, g);
        g = gcd(scale, t->den);
        t->den = muldiv(t->den, 1, g);
        t->num = muldiv(t->num, muldiv(scale, 1, g), 1);
        t->first = muldiv(start, t->num, t->den);
        t->total = muldiv(len, t->num, t->den);
    } else
        return;
    s->ntrk++;
}
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    BUF *p;
    BUF *b = r->buf;
    u32 q, n, e, id, sh = 0, frames = 0, m0 = 0, m1 = 0;
    unsigned nstr = 0, i, k;
    s->h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->pal = NONE;
    s->bat = s->wat = NONE;
    s->vt = 0xFFFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    if ((p = see(s, 0, 12)) == 0 || w4(p) != ID('R','I','F','F') || w4(p + 8) != ID('A','V','I',' '))
        return RDR_NOTMINE;
    for (q = 12; q < s->end && (p = see(s, q, 12)) != 0; ) {
        id = w4(p);
        n = w4(p + 4);
        if (id == ID('L','I','S','T')) {
            id = w4(p + 8);
            if (id == ID('m','o','v','i')) {
                if (m0)
                    break;
                m0 = q + 8;             /* Bezug des Index: die Kennung      */
                s->movi = q + 12;
            } else if (id == ID('h','d','r','l') || id == ID('s','t','r','l') || id == ID('o','d','m','l')) {
                q += 12;                /* hinein                            */
                continue;
            }
        } else if (id == ID('s','t','r','h')) {
            if (n >= 48)
                sh = q + 8;
            nstr++;
        } else if (id == ID('s','t','r','f') && sh) {
            stream(s, nstr - 1, sh, q + 8, n, b);
            sh = 0;
        } else if (id == ID('d','m','l','h') && n >= 4)
            frames = w4(p + 8);
        else if (id == ID('i','d','x','1') && m0) {
            s->idx = q + 8;
            if (n > s->end - s->idx)
                n = s->end - s->idx;
            s->idxn = n >> 4;
        } else if (id == ID('R','I','F','F'))
            break;                      /* zweiter Teil                      */
        if (n > s->end - q - 8) {
            q = s->end;
            break;
        }
        q += 8 + n + (n & 1);
        if (m0 && !m1)
            m1 = q;
    }
    if (!m0)
        return s->ntrk ? RDR_EMPTY : RDR_ERR;
    if (!s->ntrk)
        return RDR_EMPTY;
    s->past = s->idxn ? q : s->end;     /* dahinter nur noch AVIX            */
    if (s->idxn) {                      /* zaehlt der Index ab movi oder ab 0? */
        e = 0;
        while (e < s->idxn && e < 64 && (rdf(s, s->idx + (e << 4), b, 16) < 16 || track_of(s, b) == NOSTR))
            e++;
        n = w4(b + 8);
        id = w4(b);
        if ((p = see(s, m0 + n, 4)) != 0 && w4(p) == id)
            s->base = m0;
        else if ((p = see(s, n, 4)) == 0 || w4(p) != id)
            s->idxn = 0;                /* unbrauchbar                       */
    }
    /* Alte Schreiber nennen oft jedes Bild vollstaendig. Bei Video 1 und RLE sieht man
       den Bildern nichts an: dann gilt nur das erste */
    if (s->idxn && s->vt != 0xFFFF && s->t[s->vt].peek == PK_ONE) {
        nstr = rdf(s, s->idx, b, 256 * 16) >> 4;
        for (i = k = 0; i < nstr; i++)
            if (track_of(s, b + (i << 4)) == s->vt && !s->epal && !(b[(i << 4) + 4] & 16))
                k++;
        s->nokey = !k;
    }
    s->step = 128;
    s->ncp = 1;
    s->cp[0].at = s->idxn ? 0 : s->movi;
    s->cp[0].walk = !s->idxn;
    s->cp[0].pal = NONE;
    for (n = 0; n < NTRK; n++)
        s->cp[0].n[(unsigned)n] = 0;
    if (s->vt != 0xFFFF && frames > s->t[s->vt].total)
        s->t[s->vt].total = frames;
    s->gp = s->movi;
    r->ntracks = s->ntrk;
    r->off = r->len = 0;
    r->flags = RF_SEEK;
    r->format = 0;
    return RDR_OK;
}

static int r_track(S *s, struct rdr_req RD_FAR *r)
{
    struct rdr_track RD_FAR *q = (struct rdr_track RD_FAR *)r->buf;
    struct trk RD_FAR *t;
    unsigned i;
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 1064)
        return RDR_ERR;
    t = &s->t[r->track];
    for (i = 0; i < sizeof(*q); i++)
        r->buf[i] = 0;
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->id;
    q->format = t->format;
    q->bitrate = t->bitrate;
    q->total.lo = t->total;
    r->off = sizeof(*q);
    r->len = (unsigned short)rdf(s, t->fpos, r->buf + sizeof(*q), (unsigned)t->flen);
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        if (t->format == ID('w','m','a','1') || t->format == ID('w','m','a','2'))
            q->flags = RT_PACKET;
        return RDR_OK;
    }
    q->tnum = q->fden = t->num;
    q->tden = q->fnum = t->den;
    q->width = t->w;
    q->height = t->h;
    q->anum = q->aden = 1;
    q->dur = 1;
    q->flags = RT_PACKET;
    return RDR_OK;
}

static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    u32 k;
    unsigned n, i;
    r->len = r->pflags = 0;
    while (!s->left) {
        if (!chunk(s, &s->gp)) {
            r->pflags = CP_LAST;
            return;
        }
        i = s->et;
        t = &s->t[i];
        s->cn = t->n;
        t->n += units(s, t, s->elen);
        if (r->mask && !(r->mask >> i & 1))
            continue;
        s->cflags = CP_START | CP_PTS;
        if (s->epal && i == s->vt)
            s->cflags = CP_START | CP_SIDE;
        else if (i == s->vt && s->wait) {
            if (s->cn < s->key)
                continue;
            s->wait = 0;
            s->cflags |= CP_KEY;
            if (s->pal != NONE) {       /* erst die Farben, dann dieses Bild */
                s->gp = s->epos;
                s->wait = 1;
                t->n = s->cn;
                see(s, s->pal, 8);
                s->epos = s->pal;
                s->elen = w4(s->b + (unsigned)(s->pal - s->bat) + 4);
                s->pal = NONE;
                s->cflags = CP_START | CP_SIDE;
            }
        }
        s->cur = (u8)i;
        s->pay = s->epos + 8;
        s->left = s->elen;
    }
    i = s->cur;
    t = &s->t[i];
    r->track = (unsigned short)i;
    k = r->bufsize > 0x7000 ? 0x7000 : r->bufsize;
    if (t->kind == RK_AUDIO) {
        n = (unsigned)k;                /* nur ganze Bloecke                 */
        if (t->format == ID('w','m','a','1') || t->format == ID('w','m','a','2')) {
            if (t->unit > 1 && t->unit < k)
                k = t->unit;
        } else if (t->unit > 1 && t->unit <= k)
            k = muldiv(muldiv(k, 1, t->unit), t->unit, 1);
    }
    n = s->left > k ? (unsigned)k : (unsigned)s->left;
    n = rdf(s, s->pay, r->buf, n);
    s->pay += n;
    s->left = n ? s->left - n : 0;
    r->len = (unsigned short)n;
    r->pflags = s->cflags;
    if (!n) {
        r->pflags = CP_LAST;
        return;
    }
    s->cflags = 0;
    if (!s->left)
        r->pflags |= CP_END;
    if (r->pflags & CP_PTS) {
        r->pts.lo = t->kind == RK_VIDEO ? s->cn : t->first + muldiv(s->cn, t->num, t->den);
        r->pts.hi = 0;
    }
}

static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    struct trk RD_FAR *t;
    struct trk RD_FAR *v;
    u32 want = r->pts.lo, kn = 0, kp = NONE, ap = NONE, at = 0, start, au;
    unsigned i, k, c;
    s->left = 0;
    s->wait = 0;
    s->pal = NONE;
    if (r->track >= s->ntrk)
        return RDR_ERR;
    if (r->pts.hi & 0x80000000UL)
        want = 0;
    if (s->vt == 0xFFFF) {              /* nur Ton: an den Anfang            */
        s->gp = s->movi;
        for (i = 0; i < NTRK; i++)
            s->t[i].n = 0;
        r->pts.lo = r->pts.hi = 0;
        return RDR_OK;
    }
    v = &s->t[s->vt];
    t = &s->t[r->track];
    if (t->kind == RK_AUDIO)            /* Stelle im Ton -> Bild             */
        want = muldiv(muldiv(want, v->den, t->rate), 1, v->num);
    if (v->total && want >= v->total)
        want = v->total - 1;
    s->wat = NONE;
    /* Merkpunkt vor want, von dort zum letzten I-Bild davor */
    for (c = s->ncp - 1; c && s->cp[c].n[s->vt] > want; c--)
        ;
    for (i = c; ; i--) {
        enum_at(s, i);
        while (enum_next(s, r->buf)) {
            if (s->et == s->vt && !s->epal) {
                if (s->n[s->vt] > want || (i < c && s->n[s->vt] >= s->cp[i + 1].n[s->vt]))
                    break;
                if (s->ekey && s->elen) {
                    kn = s->n[s->vt];
                    kp = s->epos;
                    s->pal = s->epp;
                }
            }
            enum_ok(s);
        }
        if (kp != NONE || !i)
            break;
        if (i >= s->ncp)                /* enum_ok hat ausgeduennt           */
            i = c = s->ncp - 1;
    }
    if (kp == NONE) {
        kp = s->movi;
        kn = 0;
    }
    /* Der Ton zum gewuenschten Bild kann vor dem I-Bild liegen */
    for (k = 0; k < s->ntrk && s->t[k].kind != RK_AUDIO; k++)
        ;
    for (i = 0; i < s->ncp - 1 && s->cp[i + 1].n[s->vt] <= kn; i++)
        ;
    if (i)
        i--;                            /* Vorlauf des Tons                  */
    enum_at(s, i);
    start = kp;
    if (k < s->ntrk) {
        t = &s->t[k];
        at = muldiv(muldiv(kn, v->num, 1), t->rate, v->den);
        while (enum_next(s, r->buf)) {
            if (s->epos >= kp && s->et == s->vt)
                break;
            if (s->et == k) {
                au = t->first + muldiv(s->n[k], t->num, t->den);
                if (au > at)
                    break;
                ap = s->epos;
            }
            enum_ok(s);
        }
        if (ap < start)
            start = ap;
        enum_at(s, i);
    }
    /* Stand aller Spuren an dieser Stelle */
    while (enum_next(s, r->buf) && s->epos < start)
        enum_ok(s);
    for (k = 0; k < s->ntrk; k++)
        s->t[k].n = s->n[k];
    if (start == s->movi)
        for (k = 0; k < s->ntrk; k++)
            s->t[k].n = 0;
    s->gp = start;
    s->key = kn;
    s->wait = 1;
    r->pts.lo = kn;
    if (r->track != s->vt)
        r->pts.lo = muldiv(muldiv(kn, v->num, 1), s->t[r->track].rate, v->den);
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
    unsigned i;
    if (r->fn != RD_INFO)
        s->pace = r->size >= sizeof(*r) ? r->pace : 0;
    switch (r->fn) {
    case RD_INFO: {
        struct rdr_info RD_FAR *q = (struct rdr_info RD_FAR *)r->buf;
        q->abi = RDR_ABI;
        q->state = sizeof(struct st);
        scpy(q->name, "AT-DOS AVI");
        scpy(q->exts, "AVI DIVX");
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
        s->gp = s->movi;
        s->left = s->wait = 0;
        s->pal = NONE;
        for (i = 0; i < NTRK; i++)
            s->t[i].n = 0;
        r->pos = 0;
        return RDR_OK;
    case RD_SEEKT:
        return (short)r_seek(s, r);
    }
    return RDR_ERR;
}
