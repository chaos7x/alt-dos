/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * vidblk.c - Huelle um die Bilddekoder von libavcodec (FFmpeg) als
 * Dekoderblock (codec.h, CX_V*), docs/CODEC-AVV.md. Welche Dekoder ein Block
 * enthaelt, legt build-avv.sh fest (liste.h).
 *
 * Pakete kommen in Stuecken (CX_VFEED mit CP_START/CP_END) und werden hier
 * gesammelt; ein Strom ohne Paketgrenzen (CV_STREAM) laeuft durch den Parser
 * von libavcodec. Zeiten sind Bildnummern und wandern mit dem Bild.
 */
#include <stddef.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavcodec/codec_internal.h"
#include "libavutil/cpu.h"
#include "libavutil/imgutils.h"
#include "libavutil/mem.h"
#include "libavutil/pixdesc.h"
#include "libavutil/channel_layout.h"
#include "libavcodec/internal.h"
#include "../codec.h"

#define VO_RGB
#define VO_MMX
#include "../vidout.h"
#include "liste.h"                      /* DECS: D(name, kennung, tag)       */

#define D(n, id, tag) extern const FFCodec ff_##n##_decoder;
DECS
#undef D
static const struct { const FFCodec *c; unsigned id, tag; } decs[] = {
#define D(n, id, tag) { &ff_##n##_decoder, id, tag },
DECS
#undef D
};

void heap_init(void *p, unsigned n);
unsigned heap_peak(void);
extern int mem_sse;                     /* ssemem.c                          */

#define MAXPKT 0x800000u                /* ein Bild hoechstens 8 MB          */

static void *jb[5];                     /* abort()                           */
static AVCodecContext *cx;
static AVCodecParserContext *ps;
static AVFrame *fr;
static AVPacket *pk;
static unsigned char *acc;              /* Strom ohne Paketgrenzen           */
static unsigned acap, alen, apos;
/* Pakete auf Vorrat: Ring in Byte, jedes am Stueck. Ein Film mit 70 Mbit/s
   braucht mehr, als der Rufer in seinen Segmenten halten kann */
#define NPK 256
static struct pkt { unsigned off, len; int key; long long pts; } pq[NPK];
static unsigned char *ring;
static unsigned rcap, prd, pwr;         /* naechstes Paket; das wird gesammelt */
static int open_pk;                     /* pq[pwr] ist angefangen            */
/* Bilder auf Vorrat, fertig dekodiert */
#define NFQ 6
static AVFrame *fq[NFQ];
static unsigned nfq, fqcap;
static unsigned hdrw, hdrh;             /* Groesse laut Datei                */
static long long apts;                  /* AV_NOPTS_VALUE                    */
static int full, eof, sent, have;       /* Strom: Rest; Ende gemeldet; Ende
                                           weitergereicht; Bild in fr        */
static int resync;                      /* bis zum naechsten I-Bild          */
static long long rspts;                 /* seit diesem Paket                 */
static int held, drain;                 /* pk wartet, bis der Dekoder leer ist */
static int clean;                       /* so viele Bilder mit fehlendem Ver-
                                           gleichsbild noch weglassen        */
#define CLEAN 64
static int fresh, ipk;                  /* naechstes Paket ist das erste nach dem
                                           Leeren; pk ist ein I-Bild         */
static int half;                        /* erstes Halbbild ist durch: 1 oben,
                                           2 unten; +4 = ausgelassen; 0 = keins */
static int second;                      /* pk ist das zweite                 */
static int lead;                        /* Bilder mit Zeiten davor fallen aus */
static long long kpts;                  /* Zeit des I-Bilds, mit dem der leere
                                           Dekoder anfing                    */
static long long lastpts, sentdts;     /* sentdts: Zeit des letzten Pakets  */
static int bydts;                       /* CV_DTS                            */
static unsigned errs, shown;
static unsigned *side;                  /* Farbtabelle aus dem Behaelter     */
static struct vidout vo;
static unsigned pal[256];
static unsigned char *tmp;              /* Zeilen nach 8 Bit bzw. 0rgb       */
static unsigned tmpw;

#define LX(p) ((int)((p)[0] | (p)[1] << 8 | (p)[2] << 16 | (unsigned)(p)[3] << 24))

static int cpu_ok(void)                 /* gebaut fuer den i686: CMOV        */
{
    unsigned a, b, c, d;
    __asm__("pushfl; pop %0; mov %0,%1; xor $0x200000,%0; push %0; popfl; pushfl; pop %0;"
            "push %1; popfl" : "=&r"(a), "=&r"(b));
    if (!((a ^ b) & 0x200000))
        return 0;
    __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(0));
    if (!a)
        return 0;
    __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(1));
    return d >> 15 & 1;
}

/* Farben aus dem Kopf: QuickTime (der ganze Eintrag aus stsd) oder hinter dem
   BITMAPINFOHEADER */
static void colors(void)
{
    const unsigned char *x = cx->extradata, *p;
    unsigned n = (unsigned)cx->extradata_size, d = (unsigned)cx->bits_per_coded_sample, i, c;
    int gray;
#define BE(q) ((unsigned)(q)[0] << 8 | (q)[1])
    if (!d)
        return;
    gray = d >> 5 & 1;
    d &= 31;
    if (d > 8 || !d)                    /* 32 Bit: keine Tafel               */
        return;
    c = 1u << d;
    if (n < 86 || (unsigned)LX(x + 4) != cx->codec_tag) {
        if (n < 4 || !(side = av_mallocz(1024)))
            return;
        if (c * 4 > n)
            c = n / 4;
        for (i = 0, p = x + n - c * 4; i < c; i++, p += 4)
            side[i] = 0xFF000000u | (unsigned)LX(p);
        return;
    }
    if (!(side = av_mallocz(1024)))
        return;
    i = BE(x + 84);
    if (gray && d > 1 && i)
        for (i = 0; i < c; i++)
            side[i] = 0xFF000000u | 0x10101u * (255 - i * 255 / (c - 1));
    else if (i && d == 8) {             /* die uebliche Tafel des Macintosh  */
        static const unsigned char q[10] = { 0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11 };
        for (i = 0; i < 215; i++)
            side[i] = 0xFF000000u | (5 - i / 36) * 51 << 16 | (5 - i / 6 % 6) * 51 << 8 | (5 - i % 6) * 51;
        for (i = 0; i < 10; i++) {
            side[215 + i] = 0xFF000000u | q[i] << 16;
            side[225 + i] = 0xFF000000u | q[i] << 8;
            side[235 + i] = 0xFF000000u | q[i];
            side[245 + i] = 0xFF000000u | q[i] * 0x10101u;
        }
        side[255] = 0xFF000000u;
    } else if (i) {
        static const unsigned q[] = {
            0xFFFFFF, 0xFCF305, 0xFF6402, 0xDD0806, 0xF20884, 0x4600A5, 0x0000D4, 0x02ABEA,
            0x1FB714, 0x006411, 0x562C05, 0x90713A, 0xC0C0C0, 0x808080, 0x404040, 0x000000 };
        for (i = 0; i < c; i++)
            side[i] = 0xFF000000u | (c == 16 ? q[i] : 0x10101u * (255 - i * 255 / (c - 1)));
    } else {
        c = BE(x + 92);
        for (i = BE(x + 88), p = x + 94; i <= c && i < 256 && p + 8 <= x + n; i++, p += 8)
            side[i] = 0xFF000000u | p[2] << 16 | p[4] << 8 | p[6];
    }
#undef BE
}

static int rot;                         /* CV_ROT                            */
static void line8(const AVPixFmtDescriptor *d, int c, unsigned y, unsigned char *o, unsigned w);

/* Der Speicher reicht nicht fuer Dekoder und Vorrat (malloc in avlibc.c fragt):
   ein Bild aus dem Vorrat opfern, und kuenftig weniger davon halten */
extern int (*heap_low)(void);
extern int heap_top;
static int low(void)
{
    if (!nfq)
        return 0;
    av_frame_unref(fq[--nfq]);
    fqcap = nfq;
    return 1;
}

/* Bildspeicher der grossen Dekoder wie avcodec_default_get_buffer2, aber ohne
   dessen Sammelstelle: die behaelt jedes Bild, das frei wird, und bei UHD fehlte
   der Speicher dann den Tabellen des Dekoders. Scheitert der Vorrat, leert
   libavcodec das Bild samt Format und Groesse; ein zweiter Versuch damit
   "gelang" ohne Speicher, und der Dekoder schrieb nach Adresse 0 (01.01.2027) */
static int big(const AVCodecContext *c)
{
    return c->codec_id == AV_CODEC_ID_HEVC || c->codec_id == AV_CODEC_ID_H264 ||
           c->codec_id == AV_CODEC_ID_VVC;
}
/* die uebrigen: geopferte Bilder liegen in der Sammelstelle, also noch einmal */
static int getpool(AVCodecContext *c, AVFrame *f, int flags)
{
    AVFrame *k = NULL;
    unsigned n = nfq;
    int e;
    if (n && (k = av_frame_alloc()) && av_frame_copy_props(k, f) >= 0) {
        k->format = f->format;
        k->width = f->width;
        k->height = f->height;
    } else
        av_frame_free(&k);
    e = avcodec_default_get_buffer2(c, f, flags);
    if (e == AVERROR(ENOMEM) && k && nfq < n) {
        av_frame_unref(f);
        if (av_frame_copy_props(f, k) >= 0) {
            f->format = k->format;
            f->width = k->width;
            f->height = k->height;
            e = avcodec_default_get_buffer2(c, f, flags);
        }
    }
    av_frame_free(&k);
    return e;
}
static int getbuf(AVCodecContext *c, AVFrame *f, int flags)
{
    int w = f->width, h = f->height, al[AV_NUM_DATA_POINTERS], ls[4], i, bad;
    ptrdiff_t lp[4];
    size_t sz[4];
    if (!big(c))
        return getpool(c, f, flags);
    avcodec_align_dimensions2(c, &w, &h, al);
    do {
        if ((i = av_image_fill_linesizes(ls, f->format, w)) < 0)
            return i;
        w += w & ~(w - 1);              /* naechste Zweierpotenz als Teiler  */
        for (i = bad = 0; i < 4; i++)
            bad |= ls[i] % al[i];
    } while (bad);
    for (i = 0; i < 4; i++)
        lp[i] = ls[i];
    if ((i = av_image_fill_plane_sizes(sz, f->format, h, lp)) < 0)
        return i;
    memset(f->data, 0, sizeof(f->data));
    f->extended_data = f->data;
    for (i = bad = 0; i < 4; i++)       /* alle Ebenen in einem Stueck       */
        bad += (int)((sz[i] + 64 + 31) & ~31u);
    if (!(f->buf[0] = av_buffer_alloc(bad))) {
        av_frame_unref(f);
        return AVERROR(ENOMEM);
    }
    for (i = bad = 0; i < 4 && sz[i]; i++) {
        f->linesize[i] = ls[i];
        f->data[i] = f->buf[0]->data + bad;
        bad += (int)((sz[i] + 64 + 31) & ~31u);
    }
    return f->data[0] ? 0 : AVERROR(EINVAL);
}

static int start(struct codec_vreq *r)
{
    const FFCodec *c = NULL;
    unsigned i;
    int f;
    if (!cpu_ok() || r->wlen < 0x10000)
        return CR_BAD;
    nfq = 0;
    heap_low = low;
    heap_top = 0;
    heap_init(r->work, r->wlen);
    cx = NULL; ps = NULL; fr = NULL; pk = NULL; acc = NULL; tmp = NULL; side = NULL;
    acap = alen = apos = tmpw = 0;
    full = eof = sent = have = resync = held = drain = clean = ipk = half = second = 0;
    fresh = 1;
    kpts = AV_NOPTS_VALUE;
    if (r->opt & CV_STREAM)             /* beginnt oft mitten in der Sendung */
        clean = CLEAN;
    prd = pwr = nfq = 0;
    open_pk = 0;
    fqcap = NFQ;
    ring = NULL;
    memset(fq, 0, sizeof(fq));
    rcap = r->wlen / 12;
    rcap = rcap > 0x1000000 ? 0x1000000 : rcap;
    apts = lastpts = sentdts = AV_NOPTS_VALUE;
    bydts = (r->opt & CV_DTS) != 0;
    rot = (r->opt & CV_ROTM) >> 12;
    errs = shown = 0;
    memset(&vo, 0, sizeof(vo));
    for (i = 0; i < sizeof(decs) / sizeof(decs[0]) && !c; i++)
        if (decs[i].id == r->format)
            c = decs[i].c;
    if (!c)
        return CR_BAD;
    i--;
    /* SSE nur, wenn das System die Register beim Taskwechsel sichert */
    av_force_cpu_flags(-1);
    f = av_get_cpu_flags();
    if (!(r->opt & CV_SSE))
        f &= AV_CPU_FLAG_MMX | AV_CPU_FLAG_CMOV;
    av_force_cpu_flags(f & ~AV_CPU_FLAG_FORCE);
    mem_sse = (f & AV_CPU_FLAG_SSE2) != 0;
    if (!(cx = avcodec_alloc_context3(&c->p)) || !(fr = av_frame_alloc()) ||
        !(pk = av_packet_alloc()))
        return CR_BAD;
    heap_top = big(cx);
    cx->thread_count = 1;
    cx->get_buffer2 = getbuf;
    cx->width = cx->coded_width = (int)r->width;
    cx->height = cx->coded_height = (int)r->height;
    hdrw = r->width;
    hdrh = r->height;
    cx->codec_tag = decs[i].tag;
    cx->pkt_timebase = (AVRational){ 1, 25 };
    cx->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT | AV_CODEC_FLAG_COPY_OPAQUE;
    cx->err_recognition = 0;
    if (r->opt & CV_BPP)                /* AVI: BITMAPINFOHEADER             */
        if (r->inlen >= 40) {
            cx->bits_per_coded_sample = r->in[14] | r->in[15] << 8;
            cx->codec_tag = (unsigned)LX(r->in + 16);
            if (LX(r->in + 8) < 0)
                cx->height = cx->coded_height = -LX(r->in + 8);
            r->in += 40;
            r->inlen -= 40;
        }
    if (r->inlen) {
        if (!(cx->extradata = av_mallocz(r->inlen + AV_INPUT_BUFFER_PADDING_SIZE)))
            return CR_BAD;
        memcpy(cx->extradata, r->in, r->inlen);
        cx->extradata_size = (int)r->inlen;
        if (r->opt & CV_BPP)
            colors();
    }
    if (r->opt & CV_STREAM)
        if (!(ps = av_parser_init(c->p.id)))
            return CR_BAD;
    if (avcodec_open2(cx, &c->p, NULL) < 0)
        return CR_BAD;
    return CR_OK;
}

static int room(unsigned n)
{
    unsigned char *p;
    unsigned c;
    if (alen + n + AV_INPUT_BUFFER_PADDING_SIZE <= acap)
        return 1;
    if (alen + n > MAXPKT)
        return 0;
    c = (alen + n + AV_INPUT_BUFFER_PADDING_SIZE) * 5 / 4 + 0x8000;
    if (!(p = av_malloc(c)))
        return 0;
    if (alen)
        memcpy(p, acc, alen);
    av_free(acc);
    acc = p;
    acap = c;
    return 1;
}

static long long t64(struct cod_t64 t) { return (long long)((unsigned long long)t.hi << 32 | t.lo); }

/* Stueck eines Pakets in den Ring; kein Platz: used bleibt 0 */
static void feedpk(struct codec_vreq *r)
{
    struct pkt *p = &pq[pwr % NPK];
    unsigned lo, need, cap;
    unsigned char *q;
    if (!r->inlen && !(r->opt & (CP_START | CP_END)))
        return;                         /* nur CP_LAST                       */
    if (!open_pk || r->opt & CP_START) {
        if (pwr - prd >= NPK - 1)
            return;
        if (!open_pk)
            p->off = pwr == prd ? 0 : (pq[(pwr - 1) % NPK].off + pq[(pwr - 1) % NPK].len +
                                       AV_INPUT_BUFFER_PADDING_SIZE + 15) & ~15u;
        p->len = 0;
        p->key = r->opt & CP_KEY;
        p->pts = r->opt & CP_PTS ? t64(r->pts) : AV_NOPTS_VALUE;
        open_pk = 1;
    }
    need = p->len + r->inlen + AV_INPUT_BUFFER_PADDING_SIZE;
    if (!ring || (pwr == prd && need > rcap)) {     /* groesser als der Ring */
        cap = need <= rcap ? rcap : need + need / 4;
        q = need > MAXPKT ? NULL : av_malloc(cap);
        if (!q && need <= MAXPKT && cap > need)
            q = av_malloc(cap = need > 0x40000 ? need : 0x40000);
        if (!q) {
            errs++;                     /* dieses Paket faellt aus           */
            p->len = 0;
            r->used = r->inlen;
            return;
        }
        if (ring)
            memcpy(q, ring + p->off, p->len);
        av_free(ring);
        ring = q;
        rcap = cap;
        p->off = 0;
    }
    lo = pwr == prd ? ~0u : pq[prd % NPK].off;
    if (lo != ~0u && p->off <= lo) {    /* schon wieder von vorn             */
        if (p->off + need > lo)
            return;
    } else if (p->off + need > rcap) {
        if (lo != ~0u && need > lo)
            return;
        memmove(ring, ring + p->off, p->len);
        p->off = 0;
    }
    q = ring + p->off + p->len;
    memcpy(q, r->in, r->inlen);
    memset(q + r->inlen, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    p->len += r->inlen;
    r->used = r->inlen;
    if (r->opt & CP_END) {
        open_pk = 0;
        if (p->len)
            pwr++;
    }
}

static void feed(struct codec_vreq *r)
{
    if (r->opt & CP_LAST)
        eof = 1;
    if (r->opt & CP_SIDE) {             /* AVI: Farbtabelle ab jetzt         */
        unsigned i, a, n;
        if (!side)
            side = av_mallocz(1024);
        if (r->inlen >= 4 && side) {
            a = r->in[0];
            n = r->in[1] ? r->in[1] : 256;
            for (i = 0; i < n && a + i < 256 && 8 + i * 4 <= r->inlen; i++)
                side[a + i] = 0xFF000000u | r->in[4 + i * 4] << 16 | r->in[5 + i * 4] << 8 |
                              r->in[6 + i * 4];
        }
        r->used = r->inlen;
        return;
    }
    if (!ps) {
        feedpk(r);
        return;
    }
    if (r->opt & CP_GAP) {              /* ein angefangenes Bild waere zerrissen */
        av_parser_close(ps);
        ps = av_parser_init(cx->codec_id);
        alen = apos = 0;
        full = half = second = 0;
        apts = AV_NOPTS_VALUE;
        if (!ps) {
            errs++;
            r->used = r->inlen;
            return;
        }
        if (!fresh) {
            resync = 1;
            rspts = r->opt & CP_PTS ? t64(r->pts) : AV_NOPTS_VALUE;
        }
    }
    if (full || alen - apos > 0x40000)
        return;                         /* erst dekodieren                   */
    if (apos) {
        memmove(acc, acc + apos, alen - apos);
        alen -= apos;
        apos = 0;
    }
    /* auch wenn apts noch wartet: sonst verloere dieses Bild seine Zeit */
    if (r->opt & CP_PTS) {
        if (alen) {                     /* der Rest davor gehoert dazu nicht: */
            full = 1;                   /* erst durch den Parser             */
            return;
        }
        apts = t64(r->pts);
    }
    if (!room(r->inlen)) {
        errs++;
        alen = 0;
        r->used = r->inlen;
        return;
    }
    memcpy(acc + alen, r->in, r->inlen);
    alen += r->inlen;
    memset(acc + alen, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    r->used = r->inlen;
}

/* was darf der Dekoder auslassen? Danach muss jedes Bild stimmen, sobald
   wieder alle gefragt sind: worauf noch jemand verweist, faellt nur bis zu
   einem I-Bild weg */
static int fields(const unsigned char *d, int n);
static void skips(const struct codec_vreq *r, long long pts)
{
    enum AVDiscard d = AVDISCARD_DEFAULT;
    if (r->opt & CV_SKIPREF && !resync && !fresh) {
        resync = 1;
        rspts = pts;
    }
    if (second) {                       /* wie das erste                     */
        cx->skip_frame = half & 4 ? AVDISCARD_ALL : d;
        half = 0;
        return;
    }
    /* VC-1: in Halbbildern verweisen auch B-Bilder auf B-Bilder */
    if (r->opt & CV_CATCH && cx->codec_id != AV_CODEC_ID_VC1 && pts != AV_NOPTS_VALUE && pts < t64(r->pts))
        d = AVDISCARD_NONREF;
    /* CV_SKIPBI ("alle B-Bilder") genauso: in H.264, HEVC und VVC verweisen andere
       auf B-Bilder, in HEVC sind selbst die "P-Bilder" B - ohne sie wird das
       Bild grau. In MPEG-1/2/4 verweist auf ein B-Bild ohnehin niemand */
    if (r->opt & (CV_SKIPB | CV_SKIPBI))
        d = AVDISCARD_NONREF;
    if (resync)
        d = AVDISCARD_NONKEY;
    /* offene Gruppe: Bilder vor dem I-Bild, mit dem der leere Dekoder anfing,
       verweisen auf die Gruppe davor. H.264 dekodiert sie trotzdem, auf grauem
       oder altem Speicher, und nennt sie heil (01.01.2027) */
    if (!fresh && pts != AV_NOPTS_VALUE && pts > kpts)
        lead = 0;
    if (lead && !fresh && pts != AV_NOPTS_VALUE && pts < kpts) {
        half |= half ? 4 : 0;
        d = AVDISCARD_ALL;
    } else if (half) {
        if ((d == AVDISCARD_NONREF && !fields(pk->data, pk->size)) ||
            (d == AVDISCARD_NONKEY && !(pk->flags & AV_PKT_FLAG_KEY))) {
            d = AVDISCARD_ALL;
            half |= 4;
        } else
            d = AVDISCARD_DEFAULT;
    }
    cx->skip_frame = d;
    cx->skip_loop_filter = r->opt & (CV_SKIPB | CV_SKIPBI) ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
}

/* H.264 in Halbbildern (1080i): Der Parser liefert jedes als eigenes Paket. Beide
   muessen dasselbe Schicksal haben. Fiel nur eines aus, weil sich zwischendurch
   aenderte, was auszulassen ist, oder nur das zweite keine Vergleiche traegt,
   setzte der Dekoder fremde Haelften zusammen: Kloetzchen (01.01.2027) */
static int fields(const unsigned char *d, int n)    /* 1 = traegt Vergleiche */
{
    int i, c;
    for (i = 0; i + 3 < n; i++)
        if (!d[i] && !d[i + 1] && d[i + 2] == 1) {
            c = d[i + 3];
            if ((c & 31) >= 1 && (c & 31) <= 5)
                return c >> 5 & 3;
            i += 3;
        }
    return 1;
}
/* H.264: I-Bild mit Kopf (SPS) davor. Sender lassen IDR und den Hinweis
   "recovery point" mitunter ganz weg, der Parser nennt dann nie ein
   Schluesselbild, und nach CV_SKIPREF kaeme kein Bild mehr (01.01.2027) */
static int ihead(const unsigned char *d, int n)
{
    int i, c, sps = 0;
    for (i = 0; i + 3 < n; i++) {
        if (d[i] || d[i + 1] || d[i + 2] != 1)
            continue;
        c = d[i + 3] & 31;
        if (c == 7)
            sps = 1;
        else if (c >= 1 && c <= 5)
            break;
        i += 3;
    }
    return sps;
}

/* ein Paket an libavcodec: 1 = etwas getan, 0 = nichts da */
static int push(struct codec_vreq *r)
{
    int n;
    if (held) {
        held = 0;
        goto send;
    }
    if (ps) {
        unsigned char *d;
        int len;
        while (apos < alen || eof) {
            n = av_parser_parse2(ps, cx, &d, &len, acc ? acc + apos : NULL, (int)(alen - apos),
                                 apts, AV_NOPTS_VALUE, 0);
            apts = AV_NOPTS_VALUE;
            if (n > 0)
                apos += (unsigned)n;
            if (apos >= alen) {
                apos = alen = 0;
                full = 0;
            }
            if (len > 0) {
                pk->data = d;
                pk->size = len;
                pk->pts = ps->pts;
                pk->flags = ps->key_frame == 1 ? AV_PKT_FLAG_KEY : 0;
                ipk = ps->pict_type == AV_PICTURE_TYPE_I;
                if (ipk && !pk->flags && cx->codec_id == AV_CODEC_ID_H264 && ihead(d, len))
                    pk->flags = AV_PKT_FLAG_KEY;
                second = 0;
                if (cx->codec_id == AV_CODEC_ID_H264) {
                    int k = ps->picture_structure == AV_PICTURE_STRUCTURE_TOP_FIELD ? 1 :
                            ps->picture_structure == AV_PICTURE_STRUCTURE_BOTTOM_FIELD ? 2 : 0;
                    second = k && (half & 3) == 3 - k;
                    if (!second)
                        half = k;
                }
                goto send;
            }
            if (n <= 0 && !alen)
                break;
            if (n <= 0) {               /* kommt nicht weiter                */
                apos = alen = 0;
                full = 0;
            }
        }
        if (!eof)
            return 0;
    } else if (prd != pwr) {
        struct pkt *p = &pq[prd % NPK];
        pk->data = ring + p->off;
        pk->size = (int)p->len;
        pk->pts = p->pts;
        pk->flags = p->key ? AV_PKT_FLAG_KEY : 0;
        if (side) {
            unsigned char *s = av_packet_new_side_data(pk, AV_PKT_DATA_PALETTE, 1024);
            if (s)
                memcpy(s, side, 1024);
        }
        goto send;
    } else if (!eof)
        return 0;
    if (sent)
        return 0;
    sent = 1;
    pk->data = NULL;
    pk->size = 0;
    avcodec_send_packet(cx, NULL);
    return 1;
send:
    /* Ende des Auslassens: das I-Bild beginnt neu. Erst gibt der Dekoder her,
       was er noch hat, dann wird er geleert - sonst dekodiert er die Bilder
       davor in der Zeit (offene Gruppe), deren Vergleichsbilder fehlen */
    if (resync && pk->flags & AV_PKT_FLAG_KEY && !drain && !second) {
        held = drain = 1;
        avcodec_send_packet(cx, NULL);
        return 1;
    }
    drain = 0;
    skips(r, pk->pts);
    if (fresh) {
        fresh = 0;
        kpts = ipk ? pk->pts : AV_NOPTS_VALUE;
        lead = cx->codec_id == AV_CODEC_ID_H264 && kpts != AV_NOPTS_VALUE;
    }
    sentdts = pk->pts;
    if (avcodec_send_packet(cx, pk) < 0)
        errs++;
    pk->data = NULL;
    pk->size = 0;
    av_packet_unref(pk);
    if (!ps)
        prd++;
    return 1;
}

/* kennt vidout.h diese Ablage selbst? */
static int direct(void)
{
    switch (fr->format) {
    case AV_PIX_FMT_YUV420P: case AV_PIX_FMT_YUVJ420P: case AV_PIX_FMT_YUVA420P:
    case AV_PIX_FMT_YUV422P: case AV_PIX_FMT_YUVJ422P: case AV_PIX_FMT_YUVA422P:
    case AV_PIX_FMT_YUV444P: case AV_PIX_FMT_YUVJ444P: case AV_PIX_FMT_YUVA444P:
        return 1;
    }
    return 0;
}

static int describe(struct codec_vreq *r)
{
    const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(fr->format);
    unsigned i;
    if (!d || d->flags & AV_PIX_FMT_FLAG_HWACCEL || fr->width < 1 || fr->height < 1 ||
        fr->width > 4096 || fr->height > 4096)
        return 0;
    r->width = (cod_u32)fr->width;
    r->height = (cod_u32)fr->height;
    /* VP6 nennt nur ganze Bloecke, das Bild steht in der Datei */
    if (cx->codec_id == AV_CODEC_ID_VP6 || cx->codec_id == AV_CODEC_ID_VP6F ||
        cx->codec_id == AV_CODEC_ID_VP6A) {
        if (hdrw && r->width - hdrw < 16)
            r->width = hdrw;
        if (hdrh && r->height - hdrh < 16)
            r->height = hdrh;
    }
    r->anum = fr->sample_aspect_ratio.num > 0 && fr->sample_aspect_ratio.den > 0 ?
              (cod_u32)fr->sample_aspect_ratio.num : 1;
    r->aden = r->anum == 1 && fr->sample_aspect_ratio.num <= 0 ? 1 :
              (cod_u32)fr->sample_aspect_ratio.den;
    for (i = 0; i < 4; i++) {
        r->plane[i] = fr->data[i];
        r->pitch[i] = (cod_u32)fr->linesize[i];
    }
    r->depth = (cod_u32)d->comp[0].depth;
    r->layout = !direct() ? CVL_CONV : d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL) ? CVL_RGB :
                d->log2_chroma_h ? CVL_420 : d->log2_chroma_w ? CVL_422 : CVL_444;
    r->matrix = fr->colorspace == AVCOL_SPC_BT709 ? 2 :
                fr->colorspace == AVCOL_SPC_UNSPECIFIED && fr->height >= 720 ? 2 : 1;
    r->range = fr->color_range == AVCOL_RANGE_JPEG || fr->format == AV_PIX_FMT_YUVJ420P ||
               fr->format == AV_PIX_FMT_YUVJ422P || fr->format == AV_PIX_FMT_YUVJ444P;
    r->type = fr->pict_type == AV_PICTURE_TYPE_I ? CVT_I : fr->pict_type == AV_PICTURE_TYPE_B ?
              CVT_B : CVT_P;
    return 1;
}

/* Bild in fr um rot Viertel im Uhrzeigersinn drehen (Filme vom Telefon): 8 Bit
   je Punkt genuegen, 4:2:0 und 4:4:4 bleiben, anderes dreht nur um 180 Grad
   oder gar nicht. 0 = blieb, wie es ist */
static int turn(void)
{
    const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(fr->format);
    AVFrame *o;
    unsigned w = (unsigned)fr->width, h = (unsigned)fr->height, c, x, y, cw, ch;
    unsigned char *a, *q;
    int st, sp, f;
    if (!d || d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_HWACCEL) ||
        d->nb_components < 3 || d->log2_chroma_w > 1 || d->log2_chroma_h > d->log2_chroma_w ||
        (rot != 2 && d->log2_chroma_w != d->log2_chroma_h) || w > 4096 || h > 4096)
        return 0;
    if (!(o = av_frame_alloc()))
        return 0;
    f = d->log2_chroma_h ? AV_PIX_FMT_YUV420P : d->log2_chroma_w ? AV_PIX_FMT_YUV422P : AV_PIX_FMT_YUV444P;
    o->format = f;
    o->width = rot & 1 ? (int)h : (int)w;
    o->height = rot & 1 ? (int)w : (int)h;
    if (!(a = av_malloc(w + 64)) || av_frame_get_buffer(o, 0) < 0) {
        av_free(a);
        av_frame_free(&o);
        return 0;
    }
    for (c = 0; c < 3; c++) {
        cw = c ? (w + (1u << d->log2_chroma_w) - 1) >> d->log2_chroma_w : w;
        ch = c ? (h + (1u << d->log2_chroma_h) - 1) >> d->log2_chroma_h : h;
        st = o->linesize[c];
        for (y = 0; y < ch; y++) {
            line8(d, (int)c, c ? y << d->log2_chroma_h : y, a, w);
            q = o->data[c];
            if (rot == 1)
                q += ch - 1 - y, sp = st;
            else if (rot == 2)
                q += (int)(ch - 1 - y) * st + (int)cw - 1, sp = -1;
            else
                q += y + (int)(cw - 1) * st, sp = -st;
            for (x = 0; x < cw; x++, q += sp)
                *q = a[x];
        }
    }
    av_free(a);
    o->pts = fr->pts;
    o->pict_type = fr->pict_type;
    o->colorspace = fr->colorspace == AVCOL_SPC_UNSPECIFIED ?
                    (h >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M) : fr->colorspace;
    o->color_range = fr->format == AV_PIX_FMT_YUVJ420P || fr->format == AV_PIX_FMT_YUVJ422P ||
                     fr->format == AV_PIX_FMT_YUVJ444P ? AVCOL_RANGE_JPEG : fr->color_range;
    o->sample_aspect_ratio = fr->sample_aspect_ratio;
    if (rot & 1 && fr->sample_aspect_ratio.num > 0) {
        o->sample_aspect_ratio.num = fr->sample_aspect_ratio.den;
        o->sample_aspect_ratio.den = fr->sample_aspect_ratio.num;
    }
    av_frame_unref(fr);
    av_frame_move_ref(fr, o);
    av_frame_free(&o);
    return 1;
}

/* Bild in fr melden; 0 = liegt vor der gesuchten Stelle */
static int ready(struct codec_vreq *r)
{
    long long t = fr->pts;
    /* nur die Reihenfolge der Datei bekannt: gezeigt wird, was der Dekoder nach
       diesem Paket herausgibt, um seine Verzoegerung frueher */
    if (bydts)
        t = sent || sentdts == AV_NOPTS_VALUE ? AV_NOPTS_VALUE :
            sentdts - (cx->has_b_frames > 0 ? cx->has_b_frames : 0);
    if (t < 0 && t != AV_NOPTS_VALUE) {
        if (!bydts)
            return 0;                   /* vor dem Anfang (Schnittliste)     */
        if (lastpts == AV_NOPTS_VALUE)
            t = 0;
    }
    if (t == AV_NOPTS_VALUE || (lastpts != AV_NOPTS_VALUE && t <= lastpts && t > lastpts - 64))
        t = lastpts == AV_NOPTS_VALUE ? 0 : lastpts + 1;
    /* nach einem Sprung: Bilder, deren Vergleichsbild fehlt, nicht zeigen */
    if (clean) {
        /* ab dem I-Bild selbst ist alles da, auch ohne dass es jemand verspricht */
        if (fr->flags & AV_FRAME_FLAG_CORRUPT &&
            (kpts == AV_NOPTS_VALUE || fr->pts == AV_NOPTS_VALUE || fr->pts < kpts)) {
            clean--;
            return 0;
        }
        clean = 0;
    }
    lastpts = t;
    /* ohne Kennzeichen am Paket (sonst push): das erste I-Bild danach */
    if (resync && (fr->flags & AV_FRAME_FLAG_KEY || fr->pict_type == AV_PICTURE_TYPE_I) &&
        (rspts == AV_NOPTS_VALUE || fr->pts == AV_NOPTS_VALUE || fr->pts >= rspts))
        resync = 0;
    if (r->opt & CV_CATCH && t < t64(r->pts))
        return 0;
    if (rot)
        turn();
    if (!describe(r)) {
        errs++;
        return 1;
    }
    r->pts.lo = (cod_u32)t;
    r->pts.hi = (cod_u32)(t >> 32);
    r->made = have = 1;
    r->serial = ++shown;
    r->errors = errs;
    return 1;
}

/* ein Bild vom Dekoder nach fr */
static int decode1(struct codec_vreq *r)
{
    int n;
    r->made = 0;
    for (;;) {
        n = avcodec_receive_frame(cx, fr);
        if (n >= 0) {
            if (!ready(r))
                continue;
            return CR_OK;
        }
        if (n == AVERROR_EOF && drain) {
            avcodec_flush_buffers(cx);
            resync = 0;
            fresh = 1;
            clean = CLEAN;
            push(r);                    /* das I-Bild                        */
            continue;
        }
        if (n == AVERROR_EOF)
            return CR_END;
        if (n != AVERROR(EAGAIN))
            errs++;
        if (!push(r))
            return eof && sent ? CR_END : CR_MORE;
        /* zu langsam: zwischendurch nachsehen lassen */
        if (r->opt & (CV_SKIPB | CV_SKIPREF) && cx->skip_frame != AVDISCARD_DEFAULT) {
            if (avcodec_receive_frame(cx, fr) >= 0 && !ready(r))
                continue;
            return CR_OK;
        }
    }
}

/* Vorrat: ausgeben bzw. um ein Bild fuellen. fr bleibt dabei das gezeigte */
static int decode(struct codec_vreq *r)
{
    AVFrame *f;
    unsigned i, k = nfq;
    int n, h;
    r->made = 0;
    if (!(r->opt & CV_AHEAD)) {
        while (nfq) {
            f = fq[0];
            for (i = 1; i < nfq; i++)
                fq[i - 1] = fq[i];
            fq[--nfq] = fr;
            av_frame_unref(fr);
            fr = f;
            if (r->opt & CV_CATCH && fr->pts < t64(r->pts))
                continue;
            if (describe(r)) {
                r->pts.lo = (cod_u32)fr->pts;
                r->pts.hi = (cod_u32)(fr->pts >> 32);
                r->made = have = 1;
                r->serial = ++shown;
                r->errors = errs;
            }
            return CR_OK;
        }
        return decode1(r);
    }
    if (nfq >= fqcap)
        return CR_FULL;
    if (!fq[nfq] && !(fq[nfq] = av_frame_alloc()))
        return CR_FULL;
    f = fr;
    h = have;
    fr = fq[nfq];
    n = decode1(r);
    if (nfq < k) {                      /* getbuf hat Bilder geopfert        */
        fq[k] = fq[nfq];
        fq[nfq] = fr;
    }
    if (r->made) {
        fr->pts = (long long)((unsigned long long)r->pts.hi << 32 | r->pts.lo);
        nfq++;
        shown--;
        r->made = 0;
    } else
        av_frame_unref(fr);
    fr = f;
    have = h;
    return n;
}

/* ---- Umrechnen: alles, was vidout.h nicht unmittelbar kennt, wird zeilenweise
   auf 8 Bit mit halb so breiter Farbe bzw. auf 0rgb gebracht ------------- */

static void line8(const AVPixFmtDescriptor *d, int c, unsigned y, unsigned char *o, unsigned w)
{
    const AVComponentDescriptor *k = &d->comp[c];
    int sh = c == 1 || c == 2 ? d->log2_chroma_w : 0, down = k->depth - 8;
    const unsigned char *s = fr->data[k->plane] + (int)(c == 1 || c == 2 ?
                             y >> d->log2_chroma_h : y) * fr->linesize[k->plane] + k->offset;
    unsigned x, n = (w + (1u << sh) - 1) >> sh, st = (unsigned)k->step;
    unsigned v;
    if (down <= 0 && k->depth == 8)
        for (x = 0; x < n; x++, s += st)
            o[x] = *s;
    else if (d->flags & AV_PIX_FMT_FLAG_BE)
        for (x = 0; x < n; x++, s += st) {
            v = (s[0] << 8 | s[1]) >> k->shift;
            o[x] = (unsigned char)(down >= 0 ? v >> down : v << -down);
        }
    else if (k->depth + k->shift > 8)
        for (x = 0; x < n; x++, s += st) {
            v = *(const unsigned short *)s >> k->shift;
            if (down < 0) {             /* RGB555 und dergleichen            */
                v &= (1u << k->depth) - 1;
                o[x] = (unsigned char)(v << -down | v >> (k->depth + down));
            } else {
                v = (v & ((1u << k->depth) - 1)) >> down;
                o[x] = (unsigned char)v;
            }
        }
    else
        for (x = 0; x < n; x++, s += st) {
            v = (*s >> k->shift) & ((1u << k->depth) - 1);
            o[x] = (unsigned char)(v * 255 / ((1u << k->depth) - 1));
        }
}
/* Farbzeile von sh auf halbe (to = 1) bzw. volle Breite dehnen, von hinten */
static void widen(unsigned char *o, unsigned w, int sh, int to)
{
    unsigned x = (w + (1u << to) - 1) >> to;
    while (x--)
        o[x] = o[x >> (sh - to)];
}

static int draw(struct codec_vreq *r)
{
    const AVPixFmtDescriptor *d;
    struct codec_vreq t;
    unsigned w, i, y, x, last = ~0u, n;
    unsigned char *a, *b, *c;
    if (!have || !fr->data[0])
        return CR_BAD;
    d = av_pix_fmt_desc_get(fr->format);
    r->width = (cod_u32)fr->width;
    r->height = (cod_u32)fr->height;
    if (direct()) {
        r->depth = 8;
        r->layout = d->log2_chroma_h ? CVL_420 : d->log2_chroma_w ? CVL_422 : CVL_444;
        return (int)vo_draw(&vo, r);
    }
    w = r->width;
    n = (w + 15) & ~15u;
    if (tmpw < n) {
        av_free(tmp);
        tmpw = 0;
        if (!(tmp = av_malloc(n * 5 + 64)))
            return CR_BAD;
        tmpw = n;
    }
    a = tmp; b = tmp + tmpw; c = b + tmpw;
    t = *r;
    t.depth = 8;
    t.dh = t.rows = t.height = 1;
    t.y0 = 0;
    t.outlen = r->dpitch;
    if (d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL)) {
        unsigned *q = (unsigned *)(((unsigned)tmp + tmpw + 15) & ~15u);
        if (r->rows > r->outlen / (r->dpitch ? r->dpitch : 1) || r->y0 + r->rows > r->dh || !r->dh)
            return CR_BAD;
        t.layout = CVL_RGB;
        t.depth = 32;
        t.plane[0] = (void *)q;
        for (i = 0; i < r->rows; i++) {
            y = r->dh == r->height ? r->y0 + i : (r->y0 + i) * r->height / r->dh;
            if (y != last) {
                last = y;
                if (d->flags & AV_PIX_FMT_FLAG_PAL) {
                    const unsigned char *s = fr->data[0] + (int)y * fr->linesize[0];
                    const unsigned *p = (const unsigned *)fr->data[1];
                    for (x = 0; x < w; x++)
                        q[x] = p[s[x]];
                } else {
                    static const unsigned char sft[3] = { 16, 8, 0 };
                    memset(q, 0, w * 4);
                    for (n = 0; n < 3; n++) {
                        line8(d, d->nb_components < 3 ? 0 : (int)n, y, a, w);
                        for (x = 0; x < w; x++)
                            q[x] |= (unsigned)a[x] << sft[n];
                    }
                }
            }
            t.out = r->out + i * r->dpitch;
            /* Raster haengt von der Zeile ab */
            t.dh = t.height = 4;
            t.y0 = (r->y0 + i) & 3;
            t.pitch[0] = 0;
            if (vo_rgb(&vo, &t, pal) != CR_OK)
                return CR_BAD;
        }
        return CR_OK;
    }
    if (r->rows > r->outlen / (r->dpitch ? r->dpitch : 1) || r->y0 + r->rows > r->dh || !r->dh)
        return CR_BAD;
    t.layout = d->log2_chroma_w || d->nb_components < 3 ? CVL_422 : CVL_444;
    t.plane[0] = a; t.plane[1] = b; t.plane[2] = c;
    t.pitch[0] = t.pitch[1] = t.pitch[2] = 0;
    if (d->nb_components < 3)
        memset(b, 128, tmpw), memset(c, 128, tmpw);
    for (i = 0; i < r->rows; i++) {
        y = r->dh == r->height ? r->y0 + i : (r->y0 + i) * r->height / r->dh;
        if (y != last) {
            last = y;
            line8(d, 0, y, a, w);
            if (d->nb_components >= 3) {
                line8(d, 1, y, b, w);
                line8(d, 2, y, c, w);
                if (d->log2_chroma_w > 1) {
                    widen(b, w, d->log2_chroma_w, 1);
                    widen(c, w, d->log2_chroma_w, 1);
                }
            }
        }
        t.out = r->out + i * r->dpitch;
        t.dh = t.height = 4;
        t.y0 = (r->y0 + i) & 3;
        if (vo_draw(&vo, &t) != CR_OK)
            return CR_BAD;
    }
    return CR_OK;
}

void abort(void) { __builtin_longjmp(jb, 1); }

int codec_main(struct codec_vreq *r)
{
    static int dead = 1;
    int n;
    r->used = r->made = 0;
    if (__builtin_setjmp(jb)) {
        dead = 1;
        return CR_BAD;
    }
    if (r->fn == CX_VOPEN) {
        n = start(r);
        dead = n != CR_OK;
        r->errors = 0;
        __asm__("emms");
        return n;
    }
    if (dead)
        return CR_BAD;
    switch (r->fn) {
    case CX_VFEED:
        feed(r);
        return CR_OK;
    case CX_VDECODE:
        n = decode(r);
        __asm__("emms");
        return n;
    case CX_VFLUSH:
        /* HEVC behaelt fertige Bilder sonst ueber das Leeren hinaus */
        while (avcodec_receive_frame(cx, fr) >= 0)
            ;
        avcodec_flush_buffers(cx);
        if (ps) {
            av_parser_close(ps);
            ps = av_parser_init(cx->codec_id);
        }
        av_frame_unref(fr);
        while (nfq)
            av_frame_unref(fq[--nfq]);
        alen = apos = 0;
        prd = pwr = 0;
        open_pk = 0;
        av_packet_unref(pk);
        full = eof = sent = have = resync = held = drain = half = second = 0;
        fresh = 1;
        clean = CLEAN;
        fqcap = NFQ;
        apts = lastpts = AV_NOPTS_VALUE;
        return CR_OK;
    case CX_VDRAW:
        return draw(r);
    case 99:                            /* Pruefstand: Speicherbedarf        */
        r->made = heap_peak();
        return CR_OK;
    }
    return CR_BAD;
}
