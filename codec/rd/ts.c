/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * ts.c - Dateileser TS.RDR (codec/reader.h 1.2, docs/MEDIEN.md): MPEG-
 * Transportstrom (Digitalfernsehen, AVCHD-Kameras, Blu-ray), Pakete zu 188,
 * 192 (M2TS, MTS) oder 204 Byte. Nach ITU-T H.222.0.
 *
 * Bild und Ton gehen als Strom weiter, wo ein Bild endet, findet der Dekoder. Ein
 * Bild zaehlt nach seinem Zeitstempel ab dem ersten. Einen Index gibt es nicht:
 * RD_SEEKT halbiert nach den Zeitstempeln und sucht von dort rueckwaerts das
 * naechste I-Bild am Anfang eines Pakets.
 *
 * Die Pakete der Spuren liegen einzeln durcheinander. Damit nicht jedes ein
 * eigenes Stueck wird, sammelt r_next das Bild in r->buf und den Ton daneben (sb).
 *
 * Keine Variablen ausser struct st, keine Bibliothek (wie audio.c).
 */
#include "../reader.h"
#include "../muldiv.h"
typedef unsigned char u8;
typedef cod_u32 u32;
typedef unsigned short u16;
#define ID CODEC_ID
#include "vseq.h"
#include "mpahdr.h"

#define NTRK    8
#define NONE    0xFFFFFFFFUL
#define NEG(x)  ((x) & 0x80000000UL)
#define NSIDE   8192

struct trk {
    u16 pid;
    u8  kind, st, ok, skip;             /* RK_*; stream_type; Kopf gesehen;
                                           Byte am Anfang jedes PES-Pakets   */
    u8  enc;                            /* wirklich verschluesselt           */
    u32 format, rate;
    u16 chans, bits;
    char lang[4];
};
#define RD_BIG
#include "rdfile.h"
struct st {
    u32 end, base, first;               /* erstes Paket; mit dem ersten I-Bild,
                                           beide ab Dateianfang              */
    u32 npk;                            /* Pakete in der Datei               */
    u16 psz, pre;                       /* Paketlaenge; 4 bei M2TS           */
    u16 ntrk;
    u8  vt, rt, hdmv;                   /* Bildspur, 0xFF = keine; danach wird
                                           gesprungen                        */
    struct trk t[NTRK];
    struct vseq v;
    u32 zero, last;                     /* 90 kHz                            */
    u32 kpos, kat, kend;                /* letzter Sprung: I-Bild, seine Zeit, und
                                           bis zu dieser Zeit gilt es        */
    u8  ktrk;                           /* Spur + 1, 0 = noch keiner         */
    u8  hd[128];                        /* VC-1: Folgekopf fuer den Dekoder  */
    u16 hdn;
    /* ein Paket */
    u32 pos, upos;                      /* naechstes; dieses                 */
    u16 pid;
    u8  pusi, rai, hpts, esid;
    u32 pts;
    u8 RD_FAR *p;                       /* Inhalt, bei pusi hinter dem PES-Kopf */
    u16 n;
    /* Ton neben dem Bild */
    u8  strk, spts, sready;
    u16 sn;
    u32 stime;
    u8  b[216];
    u8  sb[NSIDE];
    struct rdfile f;
};
#define S struct st RD_FAR
#define T struct trk RD_FAR
#define BUF u8 RD_FAR
#define FEND s->end
#include "rdfile.h"

static u32 b4(const u8 RD_FAR *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
static u32 stamp(const u8 RD_FAR *p)    /* untere 32 Bit der 33              */
{
    return (u32)(p[0] & 0x0E) << 29 | (u32)p[1] << 22 | (u32)(p[2] & 0xFE) << 14 |
           (unsigned)p[3] << 7 | p[4] >> 1;
}

/* Kopf eines PES-Pakets: p und n hinter den Kopf */
static void pes(S *s)
{
    BUF *p = s->p;
    BUF *q;
    BUF *e;
    unsigned h, x;
    s->hpts = 0;
    s->esid = 0;
    if (s->n < 9 || p[0] || p[1] || p[2] != 1) {
        s->pusi = 0;                    /* kein PES                          */
        s->n = 0;
        return;
    }
    h = 9 + p[8];
    if ((p[7] & 0x80) && s->n >= 14) {
        s->pts = stamp(p + 9);
        s->hpts = 1;
    }
    if (p[7] & 1 && h <= s->n) {        /* Zusatz: Kennung des Teilstroms    */
        x = p[7];
        q = p + 9;
        e = p + h;
        q += (x >> 6 == 2 ? 5 : x >> 6 == 3 ? 10 : 0) + (x & 0x20 ? 6 : 0) + (x & 0x10 ? 3 : 0) +
             (x >> 3 & 1) + (x >> 2 & 1) + (x & 2);
        if (q < e) {
            x = *q++;
            q += x & 0x80 ? 16 : 0;
            if (x & 0x40)
                q += q < e ? 1 + *q : 1;
            q += (x & 0x20 ? 2 : 0) + (x & 0x10 ? 2 : 0);
            if (x & 1 && q + 1 < e && !(q[1] & 0x80))
                s->esid = q[1];
        }
    }
    if (h > s->n)
        h = s->n;
    s->p += h;
    s->n -= (u16)h;
}
/* Paket n ab base: Grundstelle und pos dorthin */
static void go(S *s, u32 n)
{
    u32 h = muldiv(n >> 16, s->psz, 1), l = muldiv(n & 0xFFFF, s->psz, 1) + s->base, k;
    k = (h << 16) + l;
    s->pos = rdgo(s, k, (h >> 16) + (k < l));
}
/* Ende von Paket n - 1 von der Grundstelle aus, hoechstens NONE */
static u32 upto(S *s, u32 n)
{
    u32 h = muldiv(n >> 16, s->psz, 1), l = muldiv(n & 0xFFFF, s->psz, 1) + s->base, k, e;
    k = (h << 16) + l;
    e = (h >> 16) + (k < l) - s->f.bh - (k < s->f.bl);
    return e >> 31 ? 0 : e ? NONE : k - s->f.bl;
}
static unsigned track_of(S *s)
{
    unsigned i;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].pid == s->pid)
            return i;
    return 0xFF;
}
/* naechstes Paket mit Inhalt vor stop, 0 = Ende */
static int pkt(S *s, u32 stop)
{
    BUF *b = s->b;
    BUF *p = b + s->pre;
    unsigned o, i, k, bad = 0;
    for (;;) {
        if (s->pos >= stop || rdf(s, s->pos, b, s->pre + 188) < s->pre + 188)
            return 0;
        if (p[0] != 0x47) {             /* neu aufsetzen                     */
            for (;;) {
                k = rdf(s, s->pos + s->pre, b, 208);
                for (i = 0; i < k; i++) {
                    if (b[i] != 0x47)
                        continue;
                    b[210] = 0;
                    if (rdf(s, s->pos + s->pre + i + s->psz, b + 210, 1) < 1 || b[210] == 0x47)
                        break;
                }
                s->pos += i;
                if (i < k)
                    break;
                if (k < 208 || ++bad > 40000U || s->pos >= stop)
                    return 0;
            }
            if (rdf(s, s->pos, b, s->pre + 188) < s->pre + 188)
                return 0;
        }
        s->upos = s->pos;
        s->pos += s->psz;
        s->pid = (p[1] & 31) << 8 | p[2];
        if (p[1] & 0x80 || !(p[3] & 0x10) || s->pid == 0x1FFF)
            continue;                   /* gestoert, leer                    */
        o = 4;
        s->rai = 0;
        if (p[3] & 0x20) {
            o = 5 + p[4];
            if (p[4])
                s->rai = p[5] >> 6 & 1;
        }
        if (o >= 188)
            continue;
        s->pusi = p[1] >> 6 & 1;
        s->p = p + o;
        s->n = (u16)(188 - o);
        /* Aufnahmen von Bezahlsendern sind laengst entschluesselt, die Kennung
           steht aber oft noch in einigen Paketen. Ob sie stimmt, zeigt der
           Anfang eines PES-Pakets */
        if (p[3] & 0xC0) {
            i = track_of(s);
            if (i == 0xFF)
                continue;
            if (s->pusi)
                s->t[i].enc = s->n < 3 || s->p[0] || s->p[1] || s->p[2] != 1;
            if (s->t[i].enc)
                continue;
        }
        return 1;
    }
}

/* ---- Tonkoepfe ----------------------------------------------------------- */
/* Rate und Kanaele aus den ersten n Byte; f = das vermutete Format */
static int ahead(T *t, u32 f, const u8 RD_FAR *p, unsigned n)
{
    static const u32 RD_FAR ar[] = { 96000UL, 88200UL, 64000UL, 48000UL, 44100UL, 32000, 24000,
                                     22050, 16000, 12000, 11025, 8000, 7350 };
    static const u8 RD_FAR nch[] = { 2, 1, 2, 3, 3, 4, 4, 5 };
    unsigned i, v, l, r, len, k;
    struct vbits b;
    u32 x;
    for (i = 0; i + 12 <= n; i++) {
        const u8 RD_FAR *q = p + i;
        if (!i && f == ID('m','p','3',' ') && q[0] == 0x0B && q[1] == 0x77)
            f = ID('a','c','3',' ');    /* falsch bezeichnet, kommt vor      */
        if (f == ID('m','p','3',' ')) {         /* MPEG-Ton, Schicht 1-3     */
            v = q[1] >> 3 & 3;
            l = 4 - (q[1] >> 1 & 3);
            r = q[2] >> 2 & 3;
            if ((k = audkbit(q)) == 0)
                continue;
            x = r == 0 ? 44100UL : r == 1 ? 48000UL : 32000UL;
            if (v != 3)
                x >>= v == 2 ? 1 : 2;
            len = l == 1 ? (unsigned)muldiv(k, 12000UL, x) + (q[2] >> 1 & 1) << 2 :
                  (unsigned)muldiv(k, l == 3 && v != 3 ? 72000UL : 144000UL, x) + (q[2] >> 1 & 1);
            if (i + len + 4 > n || !audkbit(q + len) || (q[len + 1] ^ q[1]) & 0xFE ||
                (q[len + 2] ^ q[2]) & 0x0C)     /* der naechste passt nicht  */
                continue;
            t->format = ID('m','p','0' + l,' ');
            t->rate = x;
            t->chans = q[3] >> 6 == 3 ? 1 : 2;
            return 1;
        }
        if (f == ID('a','a','c',' ')) {
            if (q[0] != 0xFF || (q[1] & 0xF6) != 0xF0 || (k = q[2] >> 2 & 15) > 12)
                continue;
            t->rate = ar[k];
            k = (q[2] & 1) << 2 | q[3] >> 6;
            t->chans = k ? k == 7 ? 8 : k : 2;
            f = ID('a','d','t','s');
        } else if (f == ID('l','a','t','m')) {
            if (q[0] != 0x56 || (q[1] & 0xE0) != 0xE0 || q[3] & 0x80)
                continue;
            t->rate = 48000UL;
            t->chans = 2;
            vinit(&b, q + 3, n - i - 3);
            b.z = 0;
            if (!vget(&b, 2)) {
                vget(&b, 14);
                if (vget(&b, 5) < 31 && (k = (unsigned)vget(&b, 4)) < 13) {
                    t->rate = ar[k];
                    k = (unsigned)vget(&b, 4);
                    t->chans = k ? k == 7 ? 8 : k : 2;
                }
            }
        } else if (f == ID('a','c','3',' ') || f == ID('e','a','c','3')) {
            if (q[0] != 0x0B || q[1] != 0x77 || q[5] >> 3 > 16)
                continue;
            r = q[4] >> 6;
            if (q[5] >> 3 > 10) {
                f = ID('e','a','c','3');
                k = q[4] >> 1 & 7;
                if (r == 3)
                    t->rate = ar[(q[4] >> 4 & 3) + 6];
                else
                    t->rate = r == 0 ? 48000UL : r == 1 ? 44100UL : 32000;
                if (r == 3)
                    t->rate = (q[4] >> 4 & 3) == 0 ? 24000 : (q[4] >> 4 & 3) == 1 ? 22050 : 16000;
            } else {
                f = ID('a','c','3',' ');
                if (r == 3)
                    continue;
                k = q[6] >> 5;
                t->rate = r == 0 ? 48000UL : r == 1 ? 44100UL : 32000;
            }
            t->chans = nch[k];
        } else if (f == ID('d','t','s',' ')) {
            if (b4(q) != 0x7FFE8001UL)
                continue;
            k = q[8] >> 2 & 15;
            t->rate = k == 1 ? 8000 : k == 2 ? 16000 : k == 3 ? 32000 : k == 6 ? 11025 :
                      k == 7 ? 22050 : k == 8 ? 44100UL : k == 11 ? 12000 : k == 12 ? 24000 : 48000UL;
            k = (q[7] & 15) << 2 | q[8] >> 6;
            t->chans = k ? k < 5 ? 2 : k < 7 ? 3 : k < 9 ? 4 : 5 : 1;
        } else
            return 0;
        t->format = f;
        return 1;
    }
    return 0;
}
/* Kopf der Blu-ray vor PCM */
static int bdpcm(T *t, const u8 RD_FAR *p)
{
    static const u8 RD_FAR nc[] = { 0, 2, 0, 2, 4, 4, 4, 4, 6, 6, 8, 8, 0, 0, 0, 0 };
    unsigned k = p[2] & 15;
    t->chans = nc[p[2] >> 4];           /* stets eine gerade Zahl            */
    t->rate = k == 1 ? 48000UL : k == 4 ? 96000UL : k == 5 ? 192000UL : 0;
    t->bits = p[3] >> 6 == 1 ? 16 : 24;
    return t->chans && t->rate;
}
/* Anfang eines PES-Pakets ansehen, 1 = Spur beschrieben */
static int probe(S *s, T *t, BUF *b, unsigned n)
{
    static const u32 RD_FAR vf[] = { ID('h','2','6','4'), ID('h','e','v','c'), ID('m','p','g','2') };
    static const u32 RD_FAR af[] = { ID('a','c','3',' '), ID('d','t','s',' '), ID('a','a','c',' '),
                                     ID('l','a','t','m'), ID('m','p','3',' ') };
    unsigned i, j;
    if (t->kind == RK_AUDIO) {
        if (t->format == ID('p','c','m','b'))
            return n >= 4 && bdpcm(t, s->hd);
        if (t->format)
            return ahead(t, t->format, b, n);
        for (i = 0; i < 5; i++)
            if (ahead(t, af[i], b, n))
                return 1;
        return 0;
    }
    if (t->format == ID('d','r','a','c') || t->format == ID('v','v','c',' ') ||
        t->format == ID('c','a','v','s') || t->format == ID('a','v','0','1'))
        return 1;                       /* Groesse findet der Dekoder        */
    if (!t->format) {
        for (i = 0; i < 3; i++)
            if (vfind(&s->v, vf[i], b, n)) {
                t->format = vf[i];
                return 1;
            }
        return 0;
    }
    if (!vfind(&s->v, t->format, b, n))
        return 0;
    if (t->format == ID('w','v','c','1')) {     /* Koepfe bis zum ersten Bild */
        for (i = vcode(b, 0, n); i < n && b[i] != 0x0D; i = vcode(b, i, n))
            ;
        if (i > sizeof(s->hd))
            i = sizeof(s->hd);
        for (j = 0; j < i; j++)
            s->hd[j] = b[j];
        s->hdn = (u16)(i > 3 ? i - 3 : 0);
    }
    return 1;
}

/* ---- Oeffnen ------------------------------------------------------------- */
static u32 stype(S *s, T *t, BUF *d, BUF *e)
{
    BUF *q;
    u32 f = 0, reg;
    unsigned st = t->st;
    t->kind = RK_AUDIO;
    for (q = d; q + 2 <= e && q + 2 + q[1] <= e; q += 2 + q[1]) {
        if (q[0] == 0x0A && q[1] >= 3) {
            t->lang[0] = q[2];
            t->lang[1] = q[3];
            t->lang[2] = q[4];
        } else if (q[0] == 0x6A || q[0] == 0x7A)
            f = ID('a','c','3',' ');
        else if (q[0] == 0x7B)
            f = ID('d','t','s',' ');
        else if (q[0] == 5 && q[1] >= 4) {
            reg = b4(q + 2);
            if (reg == 0x41432D33UL || reg == 0x45414333UL)     /* AC-3, EAC3 */
                f = ID('a','c','3',' ');
            else if (reg >> 8 == 0x445453UL)                    /* DTS1-3    */
                f = ID('d','t','s',' ');
            else if (reg == 0x48455643UL)                       /* HEVC      */
                f = ID('h','e','v','c');
            else if (reg == 0x56432D31UL)                       /* VC-1      */
                f = ID('w','v','c','1');
            else if (reg == 0x64726163UL)                       /* drac      */
                f = ID('d','r','a','c');
        }
    }
    switch (st) {
    case 0x01: case 0x02: f = ID('m','p','g','2'); break;       /* kann beides */
    case 0x03: case 0x04: return ID('m','p','3',' ');
    case 0x0F: return ID('a','a','c',' ');
    case 0x11: return ID('l','a','t','m');
    case 0x10: f = ID('m','p','4','v'); break;
    case 0x1B: f = ID('h','2','6','4'); break;
    case 0x24: f = ID('h','e','v','c'); break;
    case 0x33: f = ID('v','v','c',' '); break;
    case 0x42: f = ID('c','a','v','s'); break;
    case 0xD1: f = ID('d','r','a','c'); break;
    case 0xEA: f = ID('w','v','c','1'); break;
    case 0x80:
        if (s->hdmv) {
            t->skip = 4;
            return ID('p','c','m','b');
        }
        f = ID('m','p','g','2');
        break;
    case 0x81: case 0x83: case 0x84: case 0x87: case 0xA1:
        return ID('a','c','3',' ');     /* 83: der Kern neben TrueHD         */
    case 0x82: case 0x85: case 0x86: case 0xA2:
        return st == 0x82 && !s->hdmv ? 0 : ID('d','t','s',' ');
    case 0x06: case 0x8A:
        if (st == 0x8A)
            f = ID('d','t','s',' ');
        break;
    default:
        return 0;
    }
    if (f == ID('m','p','g','2') || f == ID('m','p','4','v') || f == ID('h','2','6','4') ||
        f == ID('h','e','v','c') || f == ID('v','v','c',' ') || f == ID('c','a','v','s') ||
        f == ID('d','r','a','c') || f == ID('w','v','c','1'))
        t->kind = RK_VIDEO;
    return f;
}
static void clear(void RD_FAR *p, unsigned n)
{
    BUF *q = p;
    while (n--)
        *q++ = 0;
}
/* PMT: Spuren des ersten Programms mit Bild */
static void pmt(S *s, BUF *b, unsigned n)
{
    struct trk t;
    unsigned i, k, v = 0;
    BUF *e = b + n - 4;
    BUF *q;
    if (n < 16 || b[0] != 2)
        return;
    k = (b[10] & 15) << 8 | b[11];
    q = b + 12;
    if (q + k > e)
        return;
    for (; k >= 2; k -= i, q += i) {
        i = 2 + q[1];
        if (i > k)
            break;
        if (q[0] == 5 && q[1] >= 4 && b4(q + 2) == 0x48444D56UL)
            s->hdmv = 1;
    }
    q += k;
    s->ntrk = 0;
    clear(s->t, sizeof(s->t));
    while (q + 5 <= e) {
        k = (q[3] & 15) << 8 | q[4];
        if (q + 5 + k > e)
            break;
        clear(&t, sizeof(t));
        t.st = q[0];
        t.pid = (q[1] & 31) << 8 | q[2];
        t.format = stype(s, &t, q + 5, q + 5 + k);
        q += 5 + k;
        if (!t.format || (t.kind == RK_VIDEO && v))
            continue;
        if (t.kind == RK_VIDEO)
            v = 1;
        if (s->ntrk < NTRK)
            s->t[s->ntrk++] = t;
    }
}
static int hasvideo(S *s)
{
    unsigned i;
    for (i = 0; i < s->ntrk; i++)
        if (s->t[i].kind == RK_VIDEO)
            return 1;
    return 0;
}
/* Abschnitt einer Tabelle sammeln: 1 = b[0..*n) ist einer */
static int section(S *s, BUF *b, u16 RD_FAR *pid, u16 RD_FAR *n)
{
    BUF *p = s->p;
    unsigned k = s->n, i;
    if (s->pusi) {
        i = *p + 1U;
        if (i >= k)
            return 0;
        p += i;
        k -= i;
        *pid = s->pid;
        *n = 0;
    } else if (*pid != s->pid)
        return 0;
    for (i = 0; i < k && *n < 1024; i++)
        b[(*n)++] = p[i];
    if (*n < 3)
        return 0;
    k = ((b[1] & 15) << 8 | b[2]) + 3;
    if (*n < k)
        return 0;
    *n = (u16)k;
    *pid = 0xFFFF;
    return 1;
}
#define HEADN   2048
static int r_open(S *s, struct rdr_req RD_FAR *r)
{
    static const u16 RD_FAR sz[] = { 188, 192, 204 };
    BUF *b = r->buf;                    /* 0 Tabelle, 1024 PMT-Nummern, 1100
                                           Laengen, 1200 Zeiten, 2048 Koepfe */
    u16 RD_FAR *pm = (u16 RD_FAR *)(b + 1024);
    u16 RD_FAR *hn = (u16 RD_FAR *)(b + 1100);
    u32 RD_FAR *ts = (u32 RD_FAR *)(b + 1200);
    BUF *h;
    T *t;
    unsigned i, j, k, n, npm = 0, nts = 0, guess = 0, all, sec = 0, bare = 0;
    u16 spid = 0xFFFF, sn = 0;
    u32 lim, x, d, cur = NONE;
    s->f.h = r->file;
    s->end = NONE;
    s->end = fsize(s);
    s->vt = 0xFF;
    if (r->size < sizeof(struct rdr_req) || r->bufsize < RD_MINBUF)
        return RDR_NOTMINE;
    n = rdf(s, 0, b, 0x2000);
    lim = r->flags & RO_EXT ? 4096 : 208;
    for (k = 3, i = 0; k == 3 && i < lim && i + 188 <= n; i++)
        if (b[i] == 0x47)
            for (k = 0; k < 3; k++) {
                for (j = 1; j < 6 && i + j * sz[k] < n && b[i + j * sz[k]] == 0x47; j++)
                    ;
                if ((j == 6 || (j > 1 && i + j * sz[k] >= n)) && (k != 1 || i >= 4))
                    break;
            }
    if (k == 3)
        return RDR_NOTMINE;
    i--;
    s->psz = sz[k];
    s->pre = k == 1 ? 4 : 0;
    s->hdmv = k == 1;
    s->base = i - s->pre;
again:
    s->pos = s->base;
    s->first = NONE;
    clear(b, HEADN);
    for (lim = 0; lim < 60000UL && pkt(s, s->base + 0xC00000UL); lim++) {
        if (!s->pid && !guess) {
            if (!npm && section(s, b, &spid, &sn) && !b[0])
                for (i = 8; i + 8 <= sn && npm < 32; i += 4)
                    if (b[i] | b[i + 1])        /* 0 = Netz                  */
                        pm[npm++] = (b[i + 2] & 31) << 8 | b[i + 3];
            continue;
        }
        for (i = 0; i < npm && pm[i] != s->pid; i++)
            ;
        if (i < npm) {
            if (!hasvideo(s) && section(s, b, &spid, &sn)) {
                j = s->ntrk;
                if (!j || !(sec & 1U << (i & 15)))      /* jedes Programm einmal */
                    pmt(s, b, sn);
                sec |= 1U << (i & 15);
                clear(b + 1100, HEADN - 1100);
                nts = 0;
            }
            continue;
        }
        i = track_of(s);
        if (i == 0xFF) {
            if (!guess || !s->pusi || s->n < 9 || s->p[0] || s->p[1] || s->p[2] != 1 ||
                s->ntrk == NTRK)
                continue;
            k = s->p[3];
            if (k != 0xBD && k < 0xC0 || k > 0xEF)
                continue;
            i = s->ntrk++;
            clear(&s->t[i], sizeof(s->t[i]));
            s->t[i].pid = s->pid;
            s->t[i].kind = k >= 0xE0 ? RK_VIDEO : RK_AUDIO;
        }
        t = &s->t[i];
        h = b + HEADN + i * HEADN;
        if (s->pusi) {
            pes(s);
            if (!s->pusi)
                continue;
            if (t->st == 0x83 && s->esid == 0x72) {
                hn[i] = HEADN;
                continue;
            }
            if (t->skip && s->n >= 4)
                for (j = 0; j < 4; j++)
                    s->hd[j] = s->p[j];
            if (t->kind == RK_VIDEO) {
                if (!t->ok && hn[i] && probe(s, t, h, hn[i])) {
                    t->ok = 1;
                    s->first = cur;     /* damit beginnt der Film            */
                }
                if (s->hpts && t->ok && nts < 64)
                    ts[nts++] = s->pts;
                hn[i] = 0;
                if (!t->ok) {
                    cur = s->upos;
                    nts = 0;
                    bare = !s->hpts;
                    if (s->hpts)
                        ts[nts++] = s->pts;
                }
            } else if (hn[i] == HEADN)
                hn[i] = 0;
        }
        if (!t->ok && hn[i] < HEADN) {
            for (j = 0; j < s->n && hn[i] < HEADN; j++)
                h[hn[i]++] = s->p[j];
            if (t->kind == RK_AUDIO && hn[i] > 40 && probe(s, t, h, hn[i]))
                t->ok = 1;
            else if (hn[i] == HEADN && t->kind == RK_VIDEO && probe(s, t, h, hn[i])) {
                t->ok = 1;
                s->first = cur;
            }
        }
        for (i = 0, all = s->ntrk; i < s->ntrk; i++)
            all &= -(int)(s->t[i].ok && (s->t[i].kind != RK_VIDEO || nts == 64));
        if (all && (!guess || lim > 4000))
            break;
        if (nts == 64 && lim > 20000)
            break;
    }
    for (i = 0; i < s->ntrk; i++)       /* sehr kurze Datei                  */
        if (!s->t[i].ok && hn[i] && probe(s, &s->t[i], b + HEADN + i * HEADN, hn[i])) {
            s->t[i].ok = 1;
            if (s->t[i].kind == RK_VIDEO)
                s->first = cur;
        }
    for (i = k = 0; i < s->ntrk; i++)
        if (s->t[i].ok && (s->t[i].kind != RK_VIDEO || (s->first != NONE && s->vt == 0xFF))) {
            if (s->t[i].kind == RK_VIDEO)
                s->vt = (u8)k;
            s->t[k++] = s->t[i];
        }
    s->ntrk = (u16)k;
    if (!k) {
        if (guess++)
            return RDR_EMPTY;
        npm = 0;                        /* ohne Tabellen: nach den Paketen   */
        goto again;
    }
    s->rt = s->vt == 0xFF ? 0 : s->vt;
    s->pid = s->t[s->rt].pid;
    if (s->vt == 0xFF) {
        s->pos = s->first = s->base;
        while (pkt(s, s->end))
            if (s->pid == s->t[0].pid && s->pusi) {
                pes(s);
                if (s->hpts)
                    break;
            }
        s->zero = s->hpts ? s->pts : 0;
        d = 0;
    } else {                            /* Zeiten ordnen, mittlerer Abstand  */
        for (i = 1; i < nts; i++) {
            x = ts[i];
            for (j = i; j && NEG(x - ts[j - 1]); j--)
                ts[j] = ts[j - 1];
            ts[j] = x;
        }
        s->zero = nts ? ts[0] : 0;
        for (i = 1; i < nts; i++)       /* Abstaende ordnen                  */
            ts[i - 1] = ts[i] - ts[i - 1];
        for (i = 1; i + 1 < nts; i++) {
            x = ts[i];
            for (j = i; j && x < ts[j - 1]; j--)
                ts[j] = ts[j - 1];
            ts[j] = x;
        }
        d = nts > 1 ? ts[nts - 1 >> 1] : 0;
        if (d > 180000UL)
            d = 0;
        if (bare)                       /* das erste Bild hat keine Zeit     */
            s->zero -= d;
        if (s->v.fnum) {                /* der Kopf nennt die Rate: gilt, wenn
                                           die Abstaende halbe oder ganze sind */
            x = muldiv(90000UL, s->v.fden, s->v.fnum);
            j = x ? (unsigned)muldiv(d + d + (x >> 1), 1, x) : 0;
            lim = muldiv(x, j, 2);
            if (d && (!j || (lim > d ? lim - d : d - lim) > muldiv(d, 1, 12)))
                s->v.fnum = 0;
        }
        if (!s->v.fnum)
            vsnap(d ? muldiv(d, 1000, 9) : 400000UL, &s->v.fnum, &s->v.fden);
    }
    s->npk = muldiv(s->f.zh << 16 | s->f.zl >> 16, 0x10000UL, s->psz) +
             (unsigned)muldiv(s->f.zl & 0xFFFF, 1, s->psz);
    for (x = 2048; ; x <<= 2) {         /* Laenge                            */
        go(s, s->npk > x ? s->npk - x : 0);
        s->last = s->zero;
        k = 0;
        while (pkt(s, s->end))
            if (s->pid == s->t[s->rt].pid && s->pusi) {
                pes(s);
                if (s->hpts && !NEG(s->pts - s->last))
                    s->last = s->pts;
                k |= s->hpts;
            }
        if (k || s->npk <= x || x > 0x40000UL)
            break;
    }
    s->pos = rdgo(s, s->first, 0);
    s->sn = s->sready = 0;
    r->ntracks = s->ntrk;
    r->off = r->len = 0;
    r->flags = RF_SEEK;
    r->format = 0;
    return RDR_OK;
}

/* Zeit ab dem Anfang (90 kHz) -> Bildnummer bzw. Werte */
static u32 count(S *s, unsigned t, u32 d)
{
    u32 u;
    if (s->t[t].kind == RK_VIDEO) {
        u = muldiv(90000UL, s->v.fden, 1);
        return muldiv(d + muldiv(u, 1, s->v.fnum << 1), s->v.fnum, u);
    }
    return muldiv(d, s->t[t].rate, 90000UL);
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
    if (r->track >= s->ntrk || r->bufsize < sizeof(*q) + 512)
        return RDR_ERR;
    t = &s->t[r->track];
    clear(r->buf, sizeof(*q) + 64);
    q->size = sizeof(*q);
    q->kind = t->kind;
    q->id = t->pid;
    q->format = t->format;
    for (i = 0; i < 3; i++)
        q->lang[i] = t->lang[i];
    q->total.lo = count(s, r->track, s->last - s->zero);
    r->off = sizeof(*q);
    r->len = 0;
    if (t->kind == RK_AUDIO) {
        q->tnum = 1;
        q->tden = q->rate = t->rate;
        q->chans = t->chans;
        q->bits = t->bits;
        if (t->skip) {
            le(x, 1, 2);
            le(x + 2, t->chans, 2);
            le(x + 4, t->rate, 4);
            i = t->chans * (t->bits >> 3);
            le(x + 8, muldiv(t->rate, i, 1), 4);
            le(x + 12, i, 2);
            le(x + 14, t->bits, 2);
            r->len = 18;
        }
        return RDR_OK;
    }
    q->total.lo++;
    q->tnum = q->fden = s->v.fden;
    q->tden = q->fnum = s->v.fnum;
    q->width = s->v.w;
    q->height = s->v.h;
    q->anum = s->v.anum ? s->v.anum : 1;
    q->aden = s->v.aden ? s->v.aden : 1;
    q->dur = 1;
    q->flags = RT_VFR | RT_BMIH;
    le(x, 40, 4);
    le(x + 4, s->v.w, 4);
    le(x + 8, s->v.h, 4);
    le(x + 12, 1, 2);
    le(x + 14, 24, 2);
    le(x + 16, t->format, 4);
    for (i = 0; i < s->hdn; i++)
        x[40 + i] = s->hd[i];
    r->len = 40 + s->hdn;
    return RDR_OK;
}

static void setpts(S *s, struct rdr_req RD_FAR *r, unsigned t, u32 pts)
{
    pts -= s->zero;
    r->pflags |= CP_PTS;
    r->pts.hi = 0;
    if (NEG(pts)) {
        r->pts.lo = 0UL - count(s, t, 0UL - pts);
        if (r->pts.lo)
            r->pts.hi = NONE;
    } else
        r->pts.lo = count(s, t, pts);
}
static void r_next(S *s, struct rdr_req RD_FAR *r)
{
    BUF *d = r->buf;
    unsigned n = 0, max = r->bufsize > 0x7000 ? 0x7000 : r->bufsize, i, c = 0xFF;
    T *t;
    r->len = r->pflags = 0;
    s->pos -= rdroll(s, s->pos);
    if (!s->sready)
        while (n + 188 <= max && pkt(s, s->end)) {
            i = track_of(s);
            if (i == 0xFF || (r->mask && !(r->mask >> i & 1)))
                continue;
            t = &s->t[i];
            if (s->pusi)
                pes(s);
            if (i == s->vt) {
                if (s->pusi && n) {
                    s->pos = s->upos;   /* gehoert zum naechsten Stueck      */
                    break;
                }
                c = i;
                if (s->pusi) {
                    r->pflags = CP_START | (s->rai ? CP_KEY : 0);
                    if (s->hpts)
                        setpts(s, r, i, s->pts);
                }
                rdcopy(d + n, s->p, s->n);
                n += s->n;
                continue;
            }
            if (s->sn && (s->strk != i || s->pusi || s->sn + 188 > NSIDE)) {
                s->pos = s->upos;
                s->sready = 1;
                break;
            }
            if (s->pusi) {
                s->spts = s->hpts;
                s->stime = s->pts;
                if (t->st == 0x83 && s->esid == 0x72)
                    t->ok = 2;          /* TrueHD auslassen                  */
                else
                    t->ok = 1;
                if (t->skip) {
                    s->p += t->skip;
                    s->n -= s->n < t->skip ? s->n : t->skip;
                }
            } else if (!s->sn)
                s->spts = 0;
            if (t->ok == 2)
                continue;
            s->strk = (u8)i;
            rdcopy(s->sb + s->sn, s->p, s->n);
            s->sn += s->n;
        }
    if (n) {
        r->track = c;
        r->len = (u16)n;
        return;
    }
    if (!s->sn) {
        r->pflags = CP_LAST;
        return;
    }
    r->track = s->strk;
    r->len = s->sn;
    rdcopy(d, s->sb, s->sn);
    r->pflags = 0;
    if (s->spts) {
        r->pflags = CP_START;
        setpts(s, r, s->strk, s->stime);
    }
    s->sn = s->sready = s->spts = 0;
}

/* ---- Springen ------------------------------------------------------------ */
/* von from bis to das letzte I-Bild am Anfang eines PES-Pakets, dessen Zeit nicht
   hinter tgt liegt; NONE = keins. *at = seine Zeit */
static u32 keys(S *s, u32 from, u32 to, u32 tgt, u32 RD_FAR *at)
{
    T *t = &s->t[s->rt];
    u32 f = t->format, good = NONE, code = 0, up = 0, pts = 0, x;
    unsigned i, k, busy = 0, sps = 0, need = 0, c = 0, key;
    s->pos = from;
    while (pkt(s, to)) {
        if (s->pid != t->pid)
            continue;
        if (s->pusi) {
            pes(s);
            busy = s->hpts;
            code = NONE;
            sps = need = 0;
            up = s->upos;
            pts = s->pts;
            if (busy && (t->kind == RK_AUDIO || (s->rai && (f == ID('d','r','a','c') ||
                                                            f == ID('a','v','0','1'))))) {
                if (!NEG(tgt - (pts - s->zero)) || NEG(pts - s->zero)) {
                    good = up;
                    *at = pts;
                }
                busy = 0;
            }
        }
        for (i = 0; busy && i < s->n; i++) {
            k = s->p[i];
            code = code << 8 | k;
            key = 0;
            if (need) {
                if (--need)
                    continue;
                busy = 0;               /* das Bild ist erreicht             */
                if (f == ID('h','2','6','4')) {
                    /* first_mb = 0, dann die Art der Scheibe: 2 oder 7 = I  */
                    x = code << 8;
                    if (sps && x >> 31)
                        key = (x >> 28 & 7) == 3 || (x >> 24 & 127) == 8;
                } else if (f == ID('m','p','4','v'))
                    key = !(k & 0xC0);
                else if (f == ID('v','v','c',' ')) {
                    k >>= 3;
                    key = k >= 7 && k <= 10;
                    if (!key && k > 10)
                        busy = 1;       /* noch ein Kopf                     */
                }
            } else {
                if ((code & 0xFFFFFF00UL) != 0x100)
                    continue;
                c = k & 31;
                if (f == ID('h','2','6','4')) {
                    if (c == 7)
                        sps = 1;
                    else if (c == 5)
                        key = 1;
                    else if (c == 1 || c == 2)
                        need = 3;
                } else if (f == ID('h','e','v','c')) {
                    c = k >> 1 & 63;
                    key = c >= 16 && c <= 21;
                    if (c < 10)
                        busy = 0;
                } else if (f == ID('m','p','4','v'))
                    need = k == 0xB6;
                else if (f == ID('w','v','c','1')) {
                    key = k == 0x0F;
                    if (k == 0x0D)
                        busy = 0;
                } else if (f == ID('v','v','c',' '))
                    need = 1;
                else if (f == ID('c','a','v','s')) {
                    key = k == 0xB0;
                    if (k == 0xB3 || k == 0xB6)
                        busy = 0;
                } else {
                    key = k == 0xB3;
                    if (!k)
                        busy = 0;
                }
            }
            if (key) {
                busy = 0;
                x = pts - s->zero;
                if (NEG(x) || !NEG(tgt - x)) {
                    good = up;
                    *at = pts;
                }
            }
        }
    }
    return good;
}
static int r_seek(S *s, struct rdr_req RD_FAR *r)
{
    u32 tgt, lo, hi, m, w, f, good = NONE, at = s->zero;
    T *t;
    if (r->track >= s->ntrk)
        return RDR_ERR;
    t = &s->t[r->track];
    tgt = NEG(r->pts.hi) ? 0 : r->pts.lo;
    if (t->kind == RK_VIDEO)
        tgt = muldiv(tgt + tgt + 1, muldiv(45000UL, s->v.fden, 1), s->v.fnum);
    else
        tgt = muldiv(tgt, 90000UL, t->rate);
    if (tgt > 0x7FFFFFFFUL)
        tgt = 0x7FFFFFFFUL;
    if (tgt > s->last - s->zero)
        tgt = s->last - s->zero;
    /* bildweise zurueck: meist dasselbe I-Bild, nicht noch einmal suchen */
    if (s->ktrk == r->track + 1 && tgt >= s->kat - s->zero && tgt <= s->kend) {
        good = s->kpos;
        at = s->kat;
        goto found;
    }
    lo = f = muldiv(s->first - s->base, 1, s->psz);     /* in Paketen ab base */
    hi = s->npk;
    while (hi - lo > 256) {
        m = lo + (hi - lo >> 1);
        go(s, m);
        w = upto(s, hi);
        s->hpts = 0;
        while (pkt(s, w)) {
            if (s->pid != s->t[s->rt].pid || !s->pusi)
                continue;
            pes(s);
            if (s->hpts)
                break;
        }
        if (s->hpts && (NEG(s->pts - s->zero) || s->pts - s->zero <= tgt))
            lo = m;
        else
            hi = m;
        s->hpts = 0;
    }
    hi += 256;                          /* I-Bilder kommen vor ihrer Zeit    */
    for (w = 1024; ; w <<= 1) {
        go(s, lo);
        good = keys(s, s->pos, upto(s, hi), tgt, &at);
        if (good != NONE || lo <= f)
            break;
        hi = lo + 1;
        lo = lo - f > w ? lo - w : f;
    }
    if (good == NONE) {
        good = rdgo(s, s->first, 0);
        at = s->zero;
    }
    s->kpos = good;
    s->kat = at;
    s->kend = tgt;
    s->ktrk = (u8)(r->track + 1);
found:
    s->pos = good;
    s->sn = s->sready = 0;
    setpts(s, r, r->track, at);
    r->pflags = 0;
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
        scpy(q->name, "AT-DOS MPEG-TS");
        scpy(q->exts, "TS M2TS MTS M2T TP TRP MPG");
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
        s->pos = rdgo(s, s->first, 0);
        s->sn = s->sready = 0;
        r->pos = 0;
        return RDR_OK;
    }
    return RDR_ERR;
}
