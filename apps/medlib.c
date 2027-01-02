/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * medlib.c - Medien-Bibliothek, siehe medlib.h und docs/MEDIEN.md
 *
 * Fuenf Threads je Film, solange er laeuft:
 *   Leser   liest die Datei voraus und verteilt die Stuecke auf die Spuren
 *   Dekoder dekodiert auf Vorrat und rechnet um
 *   Bild    zeigt zur rechten Zeit
 *   Ton     dekodiert in einen Ring
 *   Karte   schreibt den Ring in die Soundkarte (zeitkritisch); daraus kommt
 *           die Uhr
 * Springen und Weiterspielen beenden sie und fangen neu an; bei Pause bleiben
 * Leser und Bild stehen, damit Einzelbilder sofort kommen.
 */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "medlib.h"
#include "util.h"
#include "../codec/muldiv.h"
#include "../codec/timecode.h"

enum { T_READ, T_VIDEO, T_AUDIO, T_CARD, T_DEC };      /* Reihenfolge wie md.live   */

#define VREQ(m) ((struct codec_vreq __far *)(m)->va.req)

#ifdef FAPI32                           /* 7.x                               */
#include "med32.h"
#else
#define MD_BARRIER()
static void seg_copy(unsigned ds, unsigned si, unsigned es, unsigned di, unsigned n);
#pragma aux seg_copy = "push ds" "mov ds,ax" "mov es,dx" "cld" "shr cx,1" "rep movsw" \
    "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__ax] [__si] [__dx] [__di] [__cx] __modify [__es __si __di __cx];
#endif

/* Wer einen Film mit Ton offen hat, haelt dieses gemeinsame Segment: die
   Vorschau nimmt sich dann vom Laufwerk hoechstens ein Viertel der Zeit, sonst
   reicht ein Netzlaufwerk nicht fuer beide und der Ton setzt aus */
#ifndef FAPI32
static const char runname[] = "\\SHAREMEM\\MEDLIB.RUN";
static unsigned med_mark(void)          /* 0 = ging nicht                    */
{
    unsigned s = DosAllocShrSeg(16, runname);
    if (FAPI_FAILED(s))                 /* noch ein Film ist offen           */
        s = DosGetShrSeg(runname);
    return FAPI_FAILED(s) ? 0 : s;
}
#define med_unmark(s) DosFreeSeg(s)
static int med_marked(void)
{
    unsigned s = DosGetShrSeg(runname);
    if (FAPI_FAILED(s))
        return 0;
    DosFreeSeg(s);
    return 1;
}
#endif
static int rcall(struct md *m, unsigned fn)
{
    if (m->nearkey)
        m->rq.pace = med_marked() ? 3 : 0;
    m->rq.fn = fn;
    return m->rd.fn((struct rdr_req __far *)&m->rq);
}

/* ---- Zeiten -------------------------------------------------------------- */
unsigned long md_fms(struct md *m, unsigned long f)
{
    unsigned long d = m->vt.tden, q, r;
    if (!d)
        return 0;
    q = muldiv(f, 1, d);                /* f * tnum passt nicht immer        */
    r = f - muldiv(q, d, 1);
    return muldiv(muldiv(q, m->vt.tnum, 1), 1000, 1) +
           muldiv(muldiv(r, m->vt.tnum, 1), 1000, d);
}
unsigned long md_msf(struct md *m, unsigned long ms)
{
    unsigned long f = muldiv(ms, m->vt.tden, muldiv(m->vt.tnum, 1000, 1));
    if (md_fms(m, f + 1) <= ms)         /* md_fms rundet ab                  */
        f++;
    return f;
}
static unsigned fps(struct md *m)
{
    return tc_base(m->vt.fnum, m->vt.fden);
}
void md_tctext(struct md *m, unsigned long frame, char *o)
{
    unsigned i, v;
    unsigned long t = tc_make(tc_count(m->vt.tcode, m->vt.tcflags, fps(m)) + frame,
                              m->vt.tcflags, fps(m));
    for (i = 0; i < 4; i++) {
        v = (unsigned)(t >> 24) & 255;
        t <<= 8;
        *o++ = (char)('0' + v / 10 % 10);
        *o++ = (char)('0' + v % 10);
        *o++ = i == 3 ? 0 : i == 2 && tc_drop(fps(m), m->vt.tcflags) ? ';' : ':';
    }
}
int md_tcframe(struct md *m, const char *s, unsigned long *frame)
{
    unsigned long t = 0, n, b;
    unsigned v, i;
    for (i = 0; *s; i++) {              /* von rechts: fehlende vorn sind 0  */
        for (v = 0; *s >= '0' && *s <= '9'; s++)
            if ((v = v * 10 + (*s - '0')) > 99)
                return 0;
        t = t << 8 | v;
        if (*s) {
            if (*s != ':' && *s != ';' && *s != '.' || !s[1])
                return 0;
            s++;
        }
    }
    if (!i || i > 4 || ((unsigned)t & 255) >= fps(m) || ((unsigned)(t >> 8) & 255) > 59 ||
        ((unsigned)(t >> 16) & 255) > 59)
        return 0;
    n = tc_count(t, m->vt.tcflags, fps(m));
    b = tc_count(m->vt.tcode, m->vt.tcflags, fps(m));
    if (n < b || (m->frames && n - b >= m->frames))
        return 0;
    *frame = n - b;
    return 1;
}

/* Ton: was die Karte gespielt hat, in ms ab base */
static unsigned long where(struct md *m)
{
#ifdef FAPI32                           /* der Kernel weiss es genau         */
    unsigned long v = m->put, l, r = m->lrate;
    if (r) {
        l = AudLeft();
        v = m->ms0 + (v > l ? muldiv(v - l, 1000, r) : 0);
        if (v > m->heardms)               /* beides aendert sich nebenher: nie */
            m->heardms = v;               /* zurueck                           */
    }
    return m->base + m->heardms;
#else
    unsigned long p, q;
    long l;
    do {                                /* zwei Worte: der Schreiber kann
                                           dazwischen kommen                 */
        p = m->played;
        l = m->left;
        q = m->lrate ? (unsigned)(DosQTicks() - m->lt) : 0;
    } while (p != m->played || l != m->left);
    q = muldiv(q, m->lrate, 100);
    q = l > (long)q ? muldiv(l - q, 1000, m->lrate) : 0;
    return m->base + (p > q ? p - q : 0);
#endif
}
static unsigned long now(struct md *m)
{
    if (m->clock)
        return m->clock(m);
    if (!m->aend)
        return m->sound ? where(m) : m->base;
    return m->sys0 + muldiv((unsigned)(DosQTicks() - m->syst), 10, 1);
}
static void sysclock(struct md *m, unsigned long ms)
{
    m->sys0 = ms;
    m->syst = DosQTicks();
}

/* ---- Warteschlange ------------------------------------------------------- */
#define CHUNK 0x8000U
struct rec { unsigned len, flags; unsigned long pts; };

static void q_reset(struct md_q *q)
{
    q->w = q->r = q->eof = 0;
    q->off = 0;
    q->fill[0] = 0;
}
static int q_kb(struct md_q *q)         /* ungefaehr                         */
{
    unsigned char w = q->w;
    return ((w - q->r) & (MD_NCH - 1)) * 32 + (int)(q->fill[w] >> 10) - (int)(q->off >> 10);
}
/* von der anderen Seite aus gefragt, aendert daher nichts */
static int q_empty(struct md_q *q)
{
    return q->r == q->w && q->off >= q->fill[q->r];
}
static int q_seg(struct md_q *q, unsigned i)
{
    if (!q->seg[i]) {
        unsigned s = DosAllocSeg(CHUNK);
        if (FAPI_FAILED(s))
            return 0;
        q->seg[i] = s;
    }
    return 1;
}
static int q_put(struct md *m, struct md_q *q)
{
    unsigned w = q->w, n = q->fill[w], len = m->rq.len, x;
    struct rec __far *p;
    if (!q_seg(q, w))
        return 0;
    if (len + sizeof(struct rec) > CHUNK - n) {
        x = (w + 1) & (MD_NCH - 1);
        if (x == q->r || !q_seg(q, x))
            return 0;
        q->fill[x] = 0;
        q->w = (unsigned char)x;
        w = x;
        n = 0;
    }
    p = (struct rec __far *)MK_FP(q->seg[w], n);
    p->len = len;
    p->flags = m->rq.pflags;
    p->pts = m->rq.pts.lo;
    seg_copy(m->tmp, 0, q->seg[w], n + sizeof(struct rec), len);
    q->fill[w] = n + sizeof(struct rec) + ((len + 1) & ~1U);
    return 1;
}
static struct rec __far *q_get(struct md_q *q)
{
    for (;;) {
        if (q->off < q->fill[q->r])
            return (struct rec __far *)MK_FP(q->seg[q->r], q->off);
        if (q->r == q->w)
            return 0;
        q->off = 0;
        q->r = (unsigned char)((q->r + 1) & (MD_NCH - 1));
    }
}
static void q_next(struct md_q *q, struct rec __far *p)
{
    q->off += sizeof(struct rec) + ((p->len + 1) & ~1U);
}
static void q_free(struct md_q *q)
{
    unsigned i;
    for (i = 0; i < MD_NCH; i++)
        if (q->seg[i]) {
            DosFreeSeg(q->seg[i]);
            q->seg[i] = 0;
        }
}

/* ---- Threads ------------------------------------------------------------- */
static struct md *volatile boot;
struct md *md_booted(void)
{
    struct md *m = boot;
    boot = 0;
    return m;
}
int md_start(struct md *m, unsigned t, void (*fn)(void), void *sp)
{
#ifdef FAPI32
    static const unsigned char prio[] = { 10, 11, 9, 13, 7 };   /* normal: 8 */
#else
    m->th[t].ip = (unsigned)fn;
    m->th[t].cs = m->th[t].ss = m->th[t].ds = 0;
    m->th[t].sp = (unsigned)sp;
#endif
    m->live[t] = 1;
    while (boot)                        /* ein anderer Film startet gerade   */
        DosSleep(1);
    boot = m;
#ifdef FAPI32
    if (!med_thread(fn, sp, prio[t])) {
#else
    if (FAPI_FAILED(DosCreateThread(&m->th[t]))) {
#endif
        boot = 0;
        m->live[t] = 0;
        m->err = CB_NOMEM;
        return 0;
    }
    while (boot)
        DosSleep(1);
    return 1;
}
/* Leser und Ton rechnen wenig, duerfen aber nicht auf das Bild warten */
void md_prty(unsigned cls, int delta)
{
#ifdef FAPI32                           /* steht schon in md_start           */
    (void)cls, (void)delta;
#else
    struct fapi_prty pr;
    pr.scope = PRTYS_THREAD;
    pr.cls = (unsigned char)cls;
    pr.delta = (signed char)delta;
    pr.rsv = 0;
    pr.id = 0xFFFF;
    DosSetPrty(&pr);
#endif
}
void md_leave(struct md *m, unsigned t)
{
#ifdef FAPI32
    med_end(&m->live[t]);
#else
    m->live[t] = 0;
    DosExitThread(0);
#endif
}

static void reader(void)
{
    struct md *m = md_booted();
    struct md_q *q, *o;
    unsigned n, off = 0;
    unsigned char r = 0, turn = 0;
    int v, a;
    md_prty(0, 2);
    while (!m->halt) {
        a = m->hasa && m->playing && !m->aend;
        v = m->hasv && !m->vend;
        if (!(v && q_kb(&m->vq) < m->vkb) && !(a && q_kb(&m->aq) < 48)) {
            DosSleep(20);
            continue;
        }
        m->rq.buf = (unsigned char __far *)MK_FP(m->tmp, 0);
        m->rq.bufsize = RD_MINBUF;
        m->rq.mask = (v ? 1UL << m->vno : 0) | (a ? 1UL << m->ano : 0);
        m->rq.pflags = 0;
        /* Bilder darf der Leser nur ueberspringen, wenn es sonst den Ton trifft */
        m->rq.now = v && a && m->sound && m->vready && q_kb(&m->aq) < 12 ? now(m) : 0;
        rcall(m, RD_NEXT);
        if (!m->rq.len)
            break;
        q = &m->aq;
        o = &m->vq;
        if (m->rq.ntracks && m->hasv && m->rq.track == m->vno) {
            q = &m->vq;
            o = &m->aq;
        } else if (!a)
            continue;
        for (n = 0; !m->halt && !q_put(m, q); ) {
            /* eine Spur laeuft ueber, die andere bekommt nichts. Meist nur kurz:
               In einer dunklen Szene sind die Bilder winzig, der Dekoder nimmt
               Sekunden davon auf einmal ab, und der Ton fuellt seine Schlange;
               ein UHD-Bild von einigen MB fuellt die des Bildes. Erst wenn die
               volle zwei Sekunden lang niemand leert (ein Dekoder, der noch an
               einem Bild rechnet, zaehlt nicht), ist die Datei so nicht zu
               spielen; dann gilt die leere als zu Ende */
            if (!q_empty(o) || q->r != r || q->off != off)
                n = 0;
            else if (q == &m->vq && m->turn == turn && m->live[T_DEC])
                ;
            else if (n++ >= 100)
                o->eof = 1;
            turn = m->turn;
            r = q->r;
            off = q->off;
            DosSleep(20);
        }
    }
    m->vq.eof = m->aq.eof = 1;
    md_leave(m, T_READ);
}

/* ---- Bild ---------------------------------------------------------------- */
static unsigned vcall(struct md *m, unsigned fn)
{
    VREQ(m)->size = sizeof(struct codec_vreq);
    VREQ(m)->work = (cod_ptr)m->va.work;
    return cbx_run(&m->va, fn);
}
/* Der Bildvorrat ist fast voll und der Ton geht aus: Die Dekodierung kommt
   nicht nach, und solange liest niemand weiter. Dann bis zum naechsten I-Bild
   weglassen, sonst gaelte der Ton als zu Ende (reader). Der Leser schreibt
   nebenher, darum erst nur nachsehen. Der Dekoder muss es wissen (Ergebnis =
   CV_*), sonst dekodiert er mit fehlenden Vergleichsbildern: Kloetzchen */
static unsigned keyskip(struct md *m)
{
    struct md_q *q = &m->vq;
    unsigned char r = q->r;
    unsigned off = q->off, n = 0;
    struct rec __far *p;
    for (;;) {
        if (off >= q->fill[r]) {
            if (r == q->w)
                return 0;
            off = 0;
            r = (unsigned char)((r + 1) & (MD_NCH - 1));
            continue;
        }
        p = (struct rec __far *)MK_FP(q->seg[r], off);
        if (n++ && (p->flags & (CP_KEY | CP_START)) == (CP_KEY | CP_START))
            break;
        off += sizeof(struct rec) + ((p->len + 1) & ~1U);
    }
    q->off = off;
    q->r = r;
    m->gap = 1;
    return CV_SKIPREF;
}
/* naechstes Stueck geben: 0 = gerade keins da, oder der Dekoder hat (CF_AHEAD)
   keinen Platz. *part: so viel vom Stueck hat er schon, 0xFFFF = alles gegeben */
static int feed(struct md *m, unsigned *part)
{
    struct codec_vreq __far *q = VREQ(m);
    struct rec __far *p;
    unsigned n = 0;
    if (*part == 0xFFFF)
        return 0;
    p = q_get(&m->vq);
    if (!p) {
        if (!m->vq.eof || (p = q_get(&m->vq)) != 0)
            return 0;
        q->opt = CP_LAST;
    } else {
        n = p->len - *part;
        seg_copy(FP_SEG(p), FP_OFF(p) + sizeof(struct rec) + *part, m->va.insel, 0, n);
        q->opt = *part ? p->flags & ~CP_PTS : p->flags;
        q->opt &= ~CP_LAST;
        if (m->gap)
            q->opt |= CP_GAP;
        q->pts.lo = p->pts;
    }
    q->pts.hi = q->pts.lo & 0x80000000UL ? 0xFFFFFFFFUL : 0;    /* vor dem Anfang */
    q->in = (cod_ptr)m->va.in;
    q->inlen = n;
    vcall(m, CX_VFEED);
    if (q->used || !n)
        m->gap = 0;
    if (!p) {
        *part = 0xFFFF;
        return 1;
    }
    n = (unsigned)q->used;
    *part += n;
    if (*part >= p->len) {
        *part = 0;
        q_next(&m->vq, p);
        return 1;
    }
    return n || !(m->va.head.flags & CF_AHEAD);
}
/* zuletzt geliefertes Bild in Puffer b umrechnen */
static void draw(struct md *m, unsigned b)
{
    struct codec_vreq __far *q = VREQ(m);
    unsigned s, k, y;
    for (s = y = 0; s < m->pic.nseg; s++, y += k) {
        k = m->pic.h - y;
        if (k > m->pic.rps)
            k = m->pic.rps;
        q->dw = m->pic.w;
        q->dh = m->pic.h;
        q->y0 = y;
        q->rows = k;
        q->dpitch = m->pic.pitch;
        q->dfmt = m->pic.fmt;
#ifdef FAPI32                           /* gleich an Ort und Stelle          */
        q->out = (cod_ptr)cbx_ptr(&m->va, m->pic.sel[b * m->pic.nseg + s]);
        q->outlen = k * m->pic.pitch;
#else
        q->out = m->va.pcm;
        q->outlen = 0x10000UL;
#endif
        if (vcall(m, CX_VDRAW) != CR_OK)
            return;
#ifndef FAPI32
        seg_copy(m->va.pcmsel, 0, m->pic.sel[b * m->pic.nseg + s], 0, k * m->pic.pitch);
#endif
    }
}
/* Zeigen, sobald es Zeit ist: eigener Thread, damit ein Bild, an dem der Dekoder
   lange rechnet, das vorige nicht aufhaelt */
static void video(void)
{
    struct md *m = md_booted();
    unsigned first = 1, b;
    md_prty(0, 2);
    while (!m->halt) {
        if (m->aend && !m->clock)       /* DosQTicks laeuft nach 655 s um    */
            if ((unsigned)(DosQTicks() - m->syst) >= 1000) {
                m->syst += 1000;
                m->sys0 += 10000;
            }
        b = m->pb0;
        if (m->pin != m->pout) {
            if (first || (m->playing ? md_fms(m, m->prn[b]) <= now(m) : m->steps != 0)) {
                if (!first && !m->playing)
                    m->steps--;
                if (first && m->aend)
                    sysclock(m, m->base);
                first = 0;
                m->pic.cur = b;
                m->cur = m->prn[b];
                m->shown = DosQTicks();
                m->show(m);
                m->vready = 1;
                m->pb0 = (unsigned char)((b + 1) % m->pic.nbuf);
                m->pout++;
                continue;
            }
        } else if (m->vdone && m->pin == m->pout) {  /* in dieser Folge lesen */
            m->vready = 1;
            m->steps = 0;
            if (m->playing || first)
                break;                  /* zu Ende                           */
        }
        DosSleep(10);
    }
    md_leave(m, T_VIDEO);
}
/* Dekodieren und umrechnen. Sind die Puffer voll, legt ein Block mit CF_AHEAD
   weitere Bilder und Daten bei sich auf Vorrat */
static void decode(void)
{
    struct md *m = md_booted();
    unsigned long next = m->target, t, due;
    unsigned part = 0, need = 1, rc, opt, late = 0, jump = 0, left = 0, cost = 0, wait = 0, head = m->pb0;
    while (!m->halt && !m->vdone) {
        m->turn++;
        if ((unsigned char)(m->pin - m->pout) >= m->pic.nbuf - 1) {
            rc = CR_FULL;
            /* angehalten lohnt es nicht: weiter geht es mit md_play, das neu anfaengt */
            if (m->playing && m->va.head.flags & CF_AHEAD) {
                VREQ(m)->opt = CV_AHEAD;
                rc = vcall(m, CX_VDECODE);
                if (rc != CR_OK && feed(m, &part))
                    rc = CR_OK;
            }
            if (rc != CR_OK)
                DosSleep(10);
            continue;
        }
        /* dem Ton gehen die Daten aus, obwohl Platz waere: erst den Leser (und das
           Netz) rechnen lassen, aber nicht mehr als 50 ms je Bild */
        if (m->playing && m->sound && !m->aend && !m->aq.eof && wait < 5 &&
            q_kb(&m->aq) < 4 && q_kb(&m->vq) + 64 < (int)m->vkb) {
            wait++;
            DosSleep(10);
            continue;
        }
        wait = 0;
        /* auch wenn es eilt: Daten abnehmen, sonst steht der Leser an einer vollen
           Warteschlange und der Ton hinter den Bildern kommt nicht */
        if (m->va.head.flags & CF_AHEAD)
            for (rc = 0; rc < 32 && feed(m, &part); rc++)
                ;
        opt = 0;
        if (need) {
            opt = m->nearkey ? CV_SKIPB : CV_CATCH;
            VREQ(m)->pts.lo = m->target;
            VREQ(m)->pts.hi = 0;
        } else if (m->playing) {
            /* zu spaet: auslassen, bis es wieder aufgeholt ist - pendelte es um
               die Grenze, kaeme jedes Bild zu spaet und keins waere zu sehen */
            t = now(m);
            due = md_fms(m, next);
            if (t <= due)
                late = 0;
            else if (t > due + (m->va.head.flags & CF_AHEAD ? 3000 : 1500) || (m->sound && !m->aend &&
                     q_kb(&m->vq) > MD_NCH * 24 && q_kb(&m->aq) < 4))
                late = CV_SKIPREF | CV_SKIPB;
            else if (t > due + 500)
                late = CV_SKIPBI | CV_SKIPB;
            else if (t > due + 60 && !late)
                late = CV_SKIPB;
            opt = late;
        }
        opt |= jump;
        left |= opt & (CV_SKIPB | CV_SKIPREF);
        VREQ(m)->opt = opt;
        rc = vcall(m, CX_VDECODE);
        if (rc == CR_OK)
            jump = 0;
        if (rc == CR_MORE) {
            if (!part && m->sound && !m->aend && q_kb(&m->vq) > MD_NCH * 24 &&
                q_kb(&m->aq) < 4)
                jump = keyskip(m);
            if (!feed(m, &part))
                DosSleep(10);
            continue;
        }
        if (rc != CR_OK) {
            m->vend = m->vdone = 1;
            break;
        }
        if (!VREQ(m)->made)
            continue;
        need = 0;
        t = VREQ(m)->pts.lo;
        /* RT_VFR: Luecken gehoeren zum Film, ausser wir liessen gerade aus */
        if (t > next && (left || !(m->vt.flags & RT_VFR)))
            m->dropped += t - next;
        left = 0;
        next = t + 1;
        /* zu spaet: nicht umrechnen, aber einige je Sekunde doch zeigen, vier, wenn
           das Umrechnen teuer ist */
        if (m->vready && m->playing && now(m) > md_fms(m, next) + 40 &&
            (unsigned)(DosQTicks() - m->shown) < (cost > 2 ? 25 : 8)) {
            m->dropped++;
            continue;
        }
        rc = DosQTicks();
        draw(m, head);
        cost = DosQTicks() - rc;
        m->prn[head] = t;
        head = (head + 1) % m->pic.nbuf;
        m->pin++;
    }
    m->vdone = 1;
    md_leave(m, T_DEC);
}

/* ---- Ton ----------------------------------------------------------------- */
/* hoechstens MD_NRING - 1 Stuecke, dicht hintereinander in den 64 KB: was ein
   Dekoder liefert, ist oft viel kuerzer als outmax (PCM mit 96 kHz) */
#define RNEXT(i) ((unsigned char)(((i) + 1) & (MD_NRING - 1)))

#ifdef FAPI32
/* Der Kernel sagt, wie viel noch nicht zu hoeren war; zu schaetzen ist nichts. put
   zaehlt Werte je Kanal seit AudOpen, ms0 die Zeit davor */
static void card(void)
{
    struct md *m = md_booted();
    struct fapi_audfmt cur;
    unsigned k, n, o, on = 0, dry = 0, gone = 0;
    cur.rate = 0;
    while (!m->halt && !m->halta && !gone) {
        if (m->rhead == m->rtail) {
            if (m->rend)
                break;
            if (on && !dry && !AudLeft()) {
                dry = 1;
                m->gaps++;
            }
            DosSleep(10);
            continue;
        }
        k = m->rtail;
        if (!on || m->rfmt[k].rate != cur.rate || m->rfmt[k].channels != cur.channels) {
            if (on) {
                AudDrain();
                m->heardms = m->ms0 += muldiv(m->put, 1000, cur.rate);
                m->lrate = 0;
                AudClose();
            }
            cur.rate = m->rfmt[k].rate;
            cur.channels = m->rfmt[k].channels;
            cur.bits = 16 | AUD_NOWAIT;
            on = !FAPI_FAILED(AudOpen(&cur));
            m->put = 0;
            if (!on) {
                gone = 1;               /* belegt oder Format unmoeglich     */
                break;
            }
            m->lrate = cur.rate;
        }
        dry = 0;
        for (o = 0; o < m->rlen[k] && !m->halt && !m->halta; o += n) {
            n = AudWrite(MK_FP(m->aa.pcmsel, m->roff[k] + o), m->rlen[k] - o);
            if (FAPI_FAILED(n)) {
                gone = 1;
                break;
            }
            m->put += n >> cur.channels;
            if (n)
                m->sound = 1;
            else
                DosSleep(10);           /* voll                              */
        }
        m->rtail = RNEXT(m->rtail);
    }
    if (on && !m->halt && !m->halta && !gone)
        AudDrain();
    m->played = where(m) - m->base;
    sysclock(m, m->base + m->played);   /* weiter nach der Uhr des Rechners  */
    m->aend = 1;
    m->lrate = 0;
    if (on)
        AudClose();
    if (gone)
        m->err = MDE_NOAUD;
    md_leave(m, T_CARD);
}
#else
/* oeffnet die Karte selbst (sie gehoert dem Thread) */
static void card(void)
{
    struct md *m = md_booted();
    struct fapi_audfmt cur;
    long full = 0;
    unsigned long smp = 0, ms0 = 0;     /* Werte seit dem Formatwechsel      */
    unsigned k, n, on = 0, dry = 0, nfull = 0, gone = 0;
    cur.rate = 0;
    m->lt = DosQTicks();
    md_prty(PRTYC_TIMECRITICAL, 0);
    while (!m->halt && !m->halta) {
        n = DosQTicks();
        k = n - m->lt;
        if (on)
            m->left -= (long)k * (cur.rate / 100);
        m->lt = n;
        if (m->rhead == m->rtail && m->rend)
            break;
        /* Ein leerer Ring allein ist noch keine Pause (der Puffer des Treibers
           fasst je nach Format mehr), ein voller keine Entwarnung: rechnet
           der andere Thread, kommt dieser hier nur alle 50 ms dran */
        if (on && !dry && m->left + (long)(cur.rate / 100) < 0) {
            dry = 1;
            m->gaps++;
        }
        if (m->rhead == m->rtail) {
            DosSleep(10);
            continue;
        }
        k = m->rtail;
        if (!on || m->rfmt[k].rate != cur.rate || m->rfmt[k].channels != cur.channels) {
            if (on) {
                AudDrain();
                AudClose();
            }
            cur.rate = m->rfmt[k].rate;
            cur.channels = m->rfmt[k].channels;
            cur.bits = 16;
            on = !FAPI_FAILED(AudOpen(&cur));
            m->left = full = 0;
            nfull = 0;
            ms0 = m->played;
            smp = 0;
            m->lrate = cur.rate;
            m->lt = DosQTicks();
            if (!on) {
                gone = 1;               /* belegt oder Format unmoeglich     */
                break;
            }
        }
        dry = 0;
        if (FAPI_FAILED(fapi_far(FAPI_AUDIO, m->aa.pcmsel, AUD_WRITE,
                                 m->roff[k], m->rlen[k]))) {
            gone = 1;
            break;
        }
        if (m->left < 0)
            m->left = 0;
        m->left += m->rlen[k] >> cur.channels;
        smp += m->rlen[k] >> cur.channels;
        m->played = ms0 + muldiv(smp, 1000, cur.rate);
        n = DosQTicks();
        if (n - m->lt >= 2) {           /* gewartet: Puffer ist voll         */
            m->left -= (long)(n - m->lt) * (cur.rate / 100);
            m->lt = n;
            if (nfull < 8) {            /* nur anfangs gelernt: die erste
                                           Pause kann auch der andere Thread
                                           gewesen sein                      */
                nfull++;
                if (m->left > full)
                    full = m->left;
            }
            if (m->left > full >> 1)    /* gleicht nur Gangunterschiede aus:
                                           nach einer Pause wartet der Treiber
                                           auch mit fast leerem Puffer       */
                m->left = full;
        }
        m->sound = 1;
        m->rtail = RNEXT(m->rtail);
    }
    if (on) {
        if (!m->halt && !m->halta && !gone)
            AudDrain();
        AudClose();
    }
    if (gone)
        m->err = MDE_NOAUD;
    m->left = 0;
    sysclock(m, m->base + m->played);   /* weiter nach der Uhr des Rechners  */
    m->aend = 1;
    md_leave(m, T_CARD);
}
#endif
#define RTOP(n) ((unsigned short)(0U - (n)))    /* letzte Stelle fuer n Byte */
/* Platz fuer ein Stueck bis outmax? stellt rpos um */
static int ring_room(struct md *m)
{
    unsigned n = (unsigned)m->aa.head.outmax, t;
    if (RNEXT(m->rhead) == m->rtail)
        return 0;
    if (m->rhead == m->rtail) {         /* leer                              */
        if (m->rpos > RTOP(n))
            m->rpos = 0;
        return 1;
    }
    t = m->roff[m->rtail];
    if (m->rpos > t) {
        if (m->rpos <= RTOP(n))
            return 1;
        if (n > t)
            return 0;
        m->rpos = 0;
        return 1;
    }
    return m->rpos < t && t - m->rpos >= n;
}
static void ring_put(struct md *m, unsigned n, unsigned rate, unsigned chans)
{
    unsigned w = m->rhead;
    m->roff[w] = m->rpos;
    m->rlen[w] = n;
    m->rfmt[w].rate = rate;
    m->rfmt[w].channels = (unsigned char)chans;
    m->rpos += (n + 15) & ~15U;         /* 0: genau am Ende, gleich neu      */
    MD_BARRIER();
    m->rhead = RNEXT(w);
}
/* warten, bis das naechste Stueck hineinpasst; ist der Ring das erste Mal
   voll und das erste Bild da, geht es los. 0 = aufhoeren */
#define ASTOP(m) ((m)->halt || (m)->halta)
static int ring_wait(struct md *m, unsigned char *run)
{
    while (!ASTOP(m)) {
        if (ring_room(m))
            return 1;
        if (*run) {
            if (!m->live[T_CARD])
                return 0;
        } else if (m->vready || !m->hasv) {
            *run = 1;
            if (!md_start(m, T_CARD, card, m->stkw + sizeof(m->stkw)))
                return 0;
        }
        DosSleep(10);
    }
    return 0;
}
/* Ton beginnt erst d Werte spaeter: das schon dekodierte Stueck beiseite und
   Stille davor */
static void silence(struct md *m, unsigned long d, unsigned n, unsigned rate, unsigned k,
                    unsigned char *run)
{
    unsigned s = DosAllocSeg(n), i, j;
    if (FAPI_FAILED(s))
        return;
    seg_copy(m->aa.pcmsel, m->rpos, s, 0, n);
    while (d && ring_wait(m, run)) {
        i = d > n >> k ? n >> k : (unsigned)d;
        d -= i;
        i <<= k;
        for (j = 0; j < i; j += 2)
            *(unsigned short __far *)MK_FP(m->aa.pcmsel, m->rpos + j) = 0;
        ring_put(m, i, rate, k);
    }
    if (ring_wait(m, run))
        seg_copy(s, 0, m->aa.pcmsel, m->rpos, n);
    DosFreeSeg(s);
}
static void audio(void)
{
    struct md *m = md_booted();
    struct codec_req __far *q = m->aa.req;
    struct rec __far *p;
    unsigned have = 0, off = 0, part = 0, i, n, k, got = 0, eof = 0, packet, t, more = 0;
    unsigned inmin = (unsigned)m->aa.head.inmin, haspts = !m->rq.ntracks;
    unsigned long pos = m->apos, d;     /* Stelle des naechsten Werts        */
    unsigned char run = 0, idle = 0;
    int rc;
    md_prty(0, 1);
    packet = m->rq.ntracks ? m->at.flags & RT_PACKET : m->rq.flags & RF_PACKET;
    while (!ASTOP(m)) {
        if (!eof && (packet ? !have : have < inmin)) {
            if (have && off)            /* Rest nach vorn                    */
                seg_copy(m->aa.insel, off, m->aa.insel, 0, have);
            off = 0;
            while ((p = q_get(&m->aq)) != 0) {
                if (!haspts) {
                    if (!(p->flags & CP_PTS)) {
                        q_next(&m->aq, p);
                        continue;
                    }
                    haspts = 1;
                    pos = p->pts;
                }
                n = p->len - part;
                more = !(p->flags & CP_END) && m->rq.ntracks ? CD_PART : 0;
                if (n > m->aa.inlen - have)
                    n = m->aa.inlen - have;
                seg_copy(FP_SEG(p), FP_OFF(p) + sizeof(struct rec) + part, m->aa.insel, have, n);
                have += n;
                part += n;
                if (part >= p->len) {
                    part = 0;
                    q_next(&m->aq, p);
                }
                if (packet || have >= inmin)
                    break;
            }
            /* eof zuerst lesen, dann noch einmal nachsehen */
            if (!p && m->aq.eof && !q_get(&m->aq))
                eof = 1;
            for (i = 0; i < CODEC_PAD; i++)
                ((char __far *)MK_FP(m->aa.insel, have))[i] = 0;
            if (!eof && (packet ? !have : have < inmin)) {
                DosSleep(10);           /* der Leser kommt nicht nach        */
                continue;
            }
        }
        if (m->measure)
            m->rpos = 0;
        else if (!ring_wait(m, &run))
            break;
        q->work = (cod_ptr)m->aa.work;
        q->in = (cod_ptr)(m->aa.in + off);
        q->inlen = have;
        q->out = (cod_ptr)(m->aa.pcm + m->rpos);
        q->opt = eof ? CD_LAST : packet ? more : 0;
        t = DosQTicks();
        rc = cbx_run(&m->aa, CX_DECODE);
        m->ticks += (unsigned)(DosQTicks() - t);
        i = (unsigned)q->used;          /* unten noch gebraucht: 0 = nichts  */
        off += i;
        have -= i;
        n = (unsigned)q->made;
        k = (unsigned)q->chans;         /* 1, 2: zugleich Schiebeweite       */
        if (n) {
            if (!m->at.rate)            /* weiss nur der Dekoder             */
                m->at.rate = q->rate;
            m->heard = 1;
            m->smp += n >> k;
            /* pos und atarget zaehlen in der Rate der Spur; der Dekoder darf
               eine andere liefern (halbiert). Der Ton darf vor dem Bild
               beginnen, pos ist dann kleiner als 0 */
            if (!got) {
                d = muldiv(n >> k, m->at.rate, q->rate);
                if ((long)(pos + d - m->atarget) <= 0) {
                    pos += d;           /* ganz davor                        */
                    n = 0;
                } else if ((long)(pos - m->atarget) < 0) {  /* mitten darin              */
                    i = (unsigned)muldiv(m->atarget - pos, q->rate, m->at.rate) << k;
                    if (i >= n)
                        i = n - (1 << k);
                    seg_copy(m->aa.pcmsel, m->rpos + i, m->aa.pcmsel, m->rpos, n - i);
                    n -= i;
                    got = 1;
                } else {
                    d = pos - m->atarget;
                    if (d > m->at.rate >> 6 && !m->measure)
                        silence(m, muldiv(d, q->rate, m->at.rate), n, (unsigned)q->rate, k, &run);
                    got = 1;
                }
            }
            if (n && !m->measure && !ASTOP(m))
                ring_put(m, n, (unsigned)q->rate, k);
        }
        if (rc == CR_END || rc == CR_BAD)
            break;
        if (eof && !have && !n && !i && ++idle > 4)
            break;                      /* der Dekoder findet kein Ende      */
        if (rc == CR_MORE && !q->used) {
            if (eof)
                break;
            if (have && (packet || have >= inmin)) {
                off++;                  /* darf nicht vorkommen              */
                have--;
            }
        }
    }
    m->rend = 1;
    while (!run && !m->measure && !ASTOP(m) && m->rhead != m->rtail) {
        if (m->vready || !m->hasv) {    /* kuerzer als der Ring              */
            run = 1;
            md_start(m, T_CARD, card, m->stkw + sizeof(m->stkw));
        } else
            DosSleep(10);
    }
    if (!run) {                         /* nichts zu hoeren                  */
        sysclock(m, m->base);
        m->aend = 1;
    }
    md_leave(m, T_AUDIO);
}

/* ---- Anfangen und Aufhoeren ---------------------------------------------- */
void md_halt(struct md *m)
{
    m->halt = 1;
    while (m->live[0] || m->live[1] || m->live[2] || m->live[3] || m->live[4])
        DosSleep(10);
    m->halt = 0;
}
/* Springen und los: Bild frame oder (ohne Bild) ms */
static unsigned run(struct md *m, unsigned long frame, unsigned long ms, int play)
{
    unsigned long want;
    unsigned r;
    md_halt(m);
    m->err = 0;
    if (m->x) {
        m->base = ms;
        r = m->x->run(m, ms, play);
        if (r)                          /* sonst hat der Thread evtl. schon einen */
            m->err = r;
        m->state = r ? MDS_STOP : play ? MDS_PLAY : MDS_PAUSE;
        return r;
    }
    if (m->hasv) {
        if (m->frames && frame >= m->frames)
            frame = m->frames - 1;
        m->target = frame;
        ms = md_fms(m, frame);
    }
    if (!m->seek)
        ms = m->target = 0;             /* nur an den Anfang                 */
    m->base = ms;
    if (m->hasv)                        /* dort sind wir, auch wenn das Bild noch
                                           auf sich warten laesst            */
        m->cur = m->target;
    m->rq.buf = (unsigned char __far *)MK_FP(m->tmp, 0);
    m->rq.bufsize = RD_MINBUF;
    m->atarget = ms ? muldiv(ms, m->at.rate, 1000) : 0;
    if (m->rq.ntracks) {
        want = m->hasv ? m->target :
               muldiv(ms, m->at.tden, muldiv(m->at.tnum, 1000, 1));
        m->rq.track = m->hasv ? m->vno : m->ano;
        m->rq.pts.lo = want;
        m->rq.pts.hi = 0;
        rcall(m, RD_SEEKT);
        m->apos = 0;
    } else {
        m->rq.pos = m->atarget;
        rcall(m, RD_SEEK);
        m->apos = m->rq.pos;
    }
    q_reset(&m->vq);
    q_reset(&m->aq);
    if (m->hasa)
        cbx_run(&m->aa, CX_FLUSH);
    if (m->hasv)
        vcall(m, CX_VFLUSH);
    m->halta = m->steps = m->vready = m->sound = m->gap = m->back = 0;
    m->rhead = m->rtail = m->rend = 0;
    m->rpos = m->lrate = 0;
    m->played = 0;
    m->left = 0;
#ifdef FAPI32
    m->put = m->heardms = m->ms0 = 0;
#endif
    m->vend = !m->hasv;
    m->pin = m->pout = m->vdone = 0;
    m->pb0 = m->hasv ? (unsigned char)((m->pic.cur + 1) % m->pic.nbuf) : 0;
    m->shown = DosQTicks();
    m->aend = !(m->hasa && play);
    m->playing = (unsigned char)play;
    sysclock(m, ms);
    m->state = play ? MDS_PLAY : MDS_PAUSE;
    if (md_start(m, T_READ, reader, m->stk[0] + sizeof(m->stk[0])) &&
        (!m->hasv || (md_start(m, T_DEC, decode, m->stk[1] + sizeof(m->stk[1])) &&
                      md_start(m, T_VIDEO, video, m->stks + sizeof(m->stks)))) &&
        (m->aend || md_start(m, T_AUDIO, audio, m->stka + sizeof(m->stka))))
        return 0;
    md_halt(m);
    m->state = MDS_STOP;
    return m->err;
}

unsigned long md_ms(struct md *m)
{
    unsigned long t = m->base;
    if (m->hasv)
        return md_fms(m, m->cur);
    if (m->x && m->state == MDS_PLAY)
        t = m->x->where(m);
    else if (m->state == MDS_PLAY)
        t = m->aend ? m->base + m->played : now(m);
    return m->total && t > m->total ? m->total : t;
}
unsigned md_play(struct md *m)
{
    if (m->state == MDS_PLAY || m->state == MDS_EMPTY)
        return 0;
    if (m->state == MDS_END) {
        m->item = m->first;
        return run(m, 0, 0, 1);
    }
    return run(m, m->cur, m->base, 1);
}
void md_pause(struct md *m)
{
    if (m->state != MDS_PLAY)
        return;
    m->base = md_ms(m);
    if (m->x) {
        m->x->pause(m);
        m->state = MDS_PAUSE;
        return;
    }
    m->halta = 1;                       /* Bild und Leser bleiben stehen     */
    m->playing = 0;
    while (m->live[T_AUDIO] || m->live[T_CARD])
        DosSleep(10);
    m->state = MDS_PAUSE;
}
unsigned md_goto(struct md *m, unsigned long f)
{
    if (m->state == MDS_EMPTY)
        return 0;
    return run(m, f, m->hasv ? 0 : f, m->state == MDS_PLAY);
}
unsigned md_seek(struct md *m, unsigned long ms)
{
    if (m->total && ms > m->total)
        ms = m->total;
    return md_goto(m, m->hasv ? md_msf(m, ms) : ms);
}
unsigned md_item(struct md *m, unsigned n)
{
    if (m->state == MDS_EMPTY || n < m->first || n > m->items)
        return 0;
    m->item = (unsigned char)n;
    return run(m, 0, 0, m->state == MDS_PLAY);
}
void md_step(struct md *m, int n)
{
    if (!m->hasv || !n)
        return;
    md_pause(m);
    if (n > 0 && n < 8 && m->live[T_VIDEO]) {
        m->steps += (unsigned char)n;
        return;
    }
    if (m->state != MDS_PAUSE)          /* STOP, END                         */
        m->state = MDS_PAUSE;
    /* Zurueck heisst vom I-Bild davor neu dekodieren. Den laufenden Schritt nicht
       abbrechen, sonst kaeme bei gehaltener Taste nie ein Bild, und der Rechner
       taete nichts anderes mehr (01.01.2027): md_poll holt ihn nach */
    if (n < 0 && n > -8 && m->live[T_VIDEO] && !m->vready) {
        m->back = (unsigned char)(m->back - n > 2 ? 2 : m->back - n);
        return;
    }
    md_goto(m, n < 0 && m->cur < (unsigned long)-(long)n ? 0 : m->cur + (long)n);
}
unsigned md_poll(struct md *m)
{
    if (m->x) {
        if (m->state == MDS_PLAY && m->x->poll(m)) {
            m->base = m->total;
            md_halt(m);
            m->state = MDS_END;
        }
        return m->state;
    }
    if (m->back && (m->vready || !m->live[T_VIDEO])) {
        unsigned char n = m->back;
        m->back = 0;
        if (m->state == MDS_PAUSE)
            md_goto(m, m->cur < n ? 0 : m->cur - n);
    }
    if (m->state == MDS_PLAY && !m->live[T_VIDEO] && !m->live[T_AUDIO] &&
        !m->live[T_CARD] && m->aend) {
        m->base = md_ms(m);
        md_halt(m);
        m->state = MDS_END;
    }
    return m->state;
}

/* ---- Oeffnen und Schliessen ---------------------------------------------- */
#ifdef FAPI32
#define MD_PICSEG(n) med_pic(n)
#else
#define MD_PICSEG(n) DosAllocShrSeg(n, 0)
#endif
static void pic_free(struct md *m)
{
    unsigned s;
    for (s = 0; s < MD_NSEL; s++)
        if (m->pic.sel[s]) {
            DosFreeSeg(m->pic.sel[s]);
            m->pic.sel[s] = 0;
        }
    m->pic.nseg = 0;
}
static unsigned pic_new(struct md *m)
{
    unsigned w = (unsigned)m->vt.width, h = (unsigned)m->vt.height, b, s, k, y;
    if (m->maxw && m->maxh && (w > m->maxw || h > m->maxh)) {
        k = (unsigned)muldiv(h, m->maxw, w);
        if (k > m->maxh) {
            w = (unsigned)muldiv(w, m->maxh, h);
            h = m->maxh;
        } else {
            w = m->maxw;
            h = k;
        }
        w = w ? w : 1;
        h = h ? h : 1;
    }
    for (;;) {
        m->pic.pitch = (w * ((m->fmt + 7) >> 3) + 3) & ~3U;
#ifdef FAPI32                           /* hoechstens ein Stueck je Bild     */
        m->pic.rps = h;
#else
        m->pic.rps = 0xFFFFU / m->pic.pitch;
#endif
        if (m->pic.rps > h)
            m->pic.rps = h;
        m->pic.nseg = (h + m->pic.rps - 1) / m->pic.rps;
        if (m->pic.nseg <= MD_NSEL / 2 && h <= 2048)
            break;
        w -= w >> 4;                    /* mehr nimmt die Oberflaeche nicht  */
        h -= h >> 4;
    }
    m->pic.w = w;
    m->pic.h = h;
    m->pic.fmt = m->fmt;
    m->pic.cur = 0;
    m->pic.nbuf = m->pic.nseg <= MD_NSEL / MD_NBUF ? MD_NBUF : 2;
    m->vkb = (unsigned long)m->vt.width * m->vt.height > 640UL * 480 ? 1536 : 128;
    for (b = 0; b < m->pic.nbuf; b++)
        for (s = y = 0; s < m->pic.nseg; s++, y += m->pic.rps) {
            k = h - y > m->pic.rps ? m->pic.rps : h - y;
            k = MD_PICSEG(k * m->pic.pitch);
            if (FAPI_FAILED(k)) {
                pic_free(m);
                return CB_NOMEM;
            }
            m->pic.sel[b * m->pic.nseg + s] = k;
        }
    return 0;
}
unsigned md_format(struct md *m, unsigned fmt)
{
    unsigned r, play = m->state == MDS_PLAY;
    if (!m->hasv)
        return 0;
    md_halt(m);
    pic_free(m);
    m->fmt = fmt;
    r = pic_new(m);
    if (r) {
        m->hasv = 0;
        m->verr = r;
        m->state = MDS_STOP;
        return r;
    }
    return run(m, m->cur, 0, play);
}

void md_close(struct md *m)
{
    md_halt(m);
    if (m->x)
        m->x->close(m);
    m->x = 0;
    cbx_close(&m->va);
    cbx_close(&m->aa);
    q_free(&m->vq);
    q_free(&m->aq);
    pic_free(m);
    if (m->run)
        med_unmark(m->run);
    m->run = 0;
    if (m->tmp)
        DosFreeSeg(m->tmp);
    if (m->rst)
        DosFreeSeg(m->rst);
    cs_rdfree(&m->rd);
    if (m->file)
        DosClose(m->file);
    m->file = m->rst = m->tmp = 0;
    m->hasv = m->hasa = m->state = 0;
}

/* HE-AAC? Angaben in tmp:rq.off: Art 5 oder 29, oder hinten angehaengt (2B7h);
   ohne Hinweis moeglich, wenn die Rate so niedrig ist. AV.COD kann davon nur die
   untere Haelfte der Hoehen, AVAAC.COD (wo es da ist) alles */
static int he_aac(struct md *m, struct rdr_track *t)
{
    unsigned char __far *p = (unsigned char __far *)MK_FP(m->tmp, m->rq.off);
    unsigned n = m->rq.len;
    if (t->format != CODEC_ID('a','a','c',' '))
        return 0;
    return t->rate <= 24000 || (n >= 2 && (p[0] >> 3 == 5 || p[0] >> 3 == 29)) ||
           (n >= 5 && p[2] == 0x56 && p[3] == 0xE5 && p[4] & 0x80);
}

/* Dekoder fuer die Spur t suchen und mit den Angaben in tmp:rq.off beginnen */
static unsigned decoder(struct md *m, struct cb_ctx *c, struct rdr_track *t, const char *dec)
{
    char id[5];
    unsigned i, r = CS_NODEC;
    struct codec_vreq __far *q;
    for (i = 0; i < 4; i++)             /* Kennung ohne die Leerzeichen      */
        id[i] = ((char *)&t->format)[i] == ' ' ? 0 : ((char *)&t->format)[i];
    id[4] = 0;
    if (!dec && he_aac(m, t))
        id[3] = 'h';
again:
    for (i = 0; i < cs_nmod; i++) {
        if (!dec && (cs_mods[i].kind != 'D' || !cs_has(cs_mods[i].what, id)))
            continue;
        cs_path(cs_mod_path, dec ? dec : cs_mods[i].file);
        c->pix = t->kind == RK_VIDEO ? t->width * t->height : 0;
        r = cbx_load(c, cs_mod_path);
        if (r == CB_NOFILE && !dec && !cs_mods[i].own) {
            r = CS_NODEC;               /* mitgeliefert, aber nicht auf jeder
                                           Installation: weitersuchen        */
            continue;
        }
        if (!r && (m->rq.len > c->inlen || !(c->head.flags & CF_VIDEO) != (t->kind != RK_VIDEO) ||
                   (t->kind == RK_AUDIO && c->head.outmax > 0x8000UL)))
            r = CB_FORMAT;
        if (!r) {
            seg_copy(m->tmp, m->rq.off, c->insel, 0, m->rq.len);
            if (t->kind == RK_AUDIO)
                r = cbx_start(c, m->aopt, t->format, t->rate, (unsigned)t->chans, 0, m->rq.len);
            else {
                q = (struct codec_vreq __far *)c->req;
                q->size = sizeof(*q);
                q->work = (cod_ptr)c->work;
                q->in = (cod_ptr)c->in;
                q->inlen = m->rq.len;
                q->format = t->format;
                q->dur.lo = t->dur ? t->dur : 1;
                q->width = t->width;
                q->height = t->height;
                q->wlen = c->wlen;
                q->opt = (c->sse ? CV_SSE : 0) | (t->flags & RT_PACKET ? 0 : CV_STREAM) |
                         (t->flags & RT_BMIH ? CV_BPP : 0) | (t->flags & RT_DTS ? CV_DTS : 0) |
                         CV_ROT(t->rot & 3);
                r = cbx_run(c, CX_VOPEN) == CR_OK ? 0 : CB_FORMAT;
            }
        }
        if (!r)
            *(t->kind == RK_VIDEO ? &m->vmod : &m->amod) = (unsigned char)i;
        if (!r || dec)
            break;
        cbx_close(c);
    }
    if (r)
        cbx_close(c);
    if (r && id[3] == 'h' && !dec && he_aac(m, t)) {
        id[3] = 0;                      /* AVAAC.COD fehlt                   */
        goto again;
    }
    return r;
}

static unsigned reader_find(struct md *m, const char *e)
{
    struct rdr_info ri;
    unsigned i, k, pass, bad = 0;
    /* erst die Leser mit passender Endung, dann die uebrigen */
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < cs_nmod; i++) {
            if (cs_mods[i].kind != 'R' || !cs_mods[i].what[0] ||
                cs_has(cs_mods[i].what, e) != !pass)
                continue;
            cs_path(cs_mod_path, cs_mods[i].file);
            k = cs_rdload(&m->rd, cs_mod_path, &ri);
            if (k) {
                bad = k;
                continue;
            }
            m->rst = DosAllocSeg(ri.state);
            if (FAPI_FAILED(m->rst)) {
                m->rst = 0;
                return CB_NOMEM;
            }
            for (k = 0; k < ri.state; k++)
                ((char __far *)MK_FP(m->rst, 0))[k] = 0;
            for (k = 0; k < sizeof(m->rq); k++)
                ((char *)&m->rq)[k] = 0;
            m->rq.size = sizeof(m->rq);
            m->rq.file = m->file;
            m->rq.flags = pass ? 0 : RO_EXT;
            m->rq.state = MK_FP(m->rst, 0);
            m->rq.buf = (unsigned char __far *)MK_FP(m->tmp, 0);
            m->rq.bufsize = RD_MINBUF;
            k = rcall(m, RD_OPEN);
            if (k == RDR_OK) {
                scopy(m->rname, ri.name, sizeof(m->rname));
                m->rmod = (unsigned char)i;
                return 0;
            }
            if (k == RDR_EMPTY)
                return CS_EMPTY;
            DosFreeSeg(m->rst);
            m->rst = 0;
            cs_rdfree(&m->rd);
        }
    return bad ? bad : CS_UNKNOWN;
}

static void clear(void *p, unsigned n)
{
    char *c = p;
    while (n--)
        *c++ = 0;
}
/* Bildgroesse steht nicht im Behaelter (DivX 3 in .MPG): den Anfang dekodieren,
   bis der Dekoder sie nennt. Danach steht der Leser wieder am Anfang */
static unsigned vsize(struct md *m)
{
    struct codec_vreq __far *q = VREQ(m);
    unsigned i, rc = CR_MORE;
    for (i = 0; i < 400 && rc != CR_END && rc != CR_BAD; i++) {
        q->opt = 0;
        q->pts.lo = q->pts.hi = 0;
        rc = vcall(m, CX_VDECODE);
        if (rc == CR_OK && q->width && q->height) {
            m->vt.width = q->width;
            m->vt.height = q->height;
            break;
        }
        if (rc != CR_MORE)
            continue;
        m->rq.buf = (unsigned char __far *)MK_FP(m->tmp, 0);
        m->rq.bufsize = RD_MINBUF;
        m->rq.mask = 1UL << m->vno;
        rcall(m, RD_NEXT);
        q->inlen = m->rq.len > m->va.inlen ? m->va.inlen : m->rq.len;
        seg_copy(m->tmp, 0, m->va.insel, 0, (unsigned)q->inlen);
        q->in = (cod_ptr)m->va.in;
        q->opt = m->rq.pflags;
        q->pts = m->rq.pts;
        vcall(m, CX_VFEED);
    }
    m->rq.pos = 0;
    rcall(m, RD_SEEK);
    vcall(m, CX_VFLUSH);
    return m->vt.width && m->vt.height && m->vt.width <= 4096 && m->vt.height <= 4096 ? 0 : MDE_SIZE;
}
unsigned md_open(struct md *m, const char *path)
{
    struct rdr_track t;
    unsigned i, r, x;
    md_close(m);
    clear(&m->vt, sizeof(m->vt));
    clear(&m->at, sizeof(m->at));
    m->total = m->frames = m->cur = m->dropped = m->base = m->target = 0;
    m->ticks = m->smp = 0;
    m->rname[0] = 0;
    m->fkb = 0;
    m->verr = m->aerr = m->gaps = m->heard = m->seek = 0;
    m->items = m->item = m->first = 0;
    m->chan = AUDMIX_WAVE;
    m->err = 0;
    for (i = 0; m->exts && m->exts[i]; i++) {
        m->x = m->exts[i];
        r = m->x->open(m, path);
        if (!r) {
            m->item = m->first;
            m->state = MDS_STOP;
            return 0;
        }
        m->x = 0;
        if (r != CS_UNKNOWN)
            return m->err = r;
    }
    m->file = DosOpen(path);
    if (FAPI_FAILED(m->file)) {
        m->file = 0;
        return m->err = CS_FILE;
    }
    m->zz[0] = m->zz[1] = 0;            /* ab Ende: Laenge der Datei         */
    if (!FAPI_FAILED(DosSetFilePtrL(m->file, m->zz, 2)))
        m->fkb = m->zz[1] << 22 | (m->zz[0] + 1023 >> 10);
    cs_list();
    m->tmp = DosAllocSeg(RD_MINBUF);
    r = CB_NOMEM;
    if (FAPI_FAILED(m->tmp)) {
        m->tmp = 0;
        goto bad;
    }
    r = reader_find(m, cs_ext(path));
    if (r)
        goto bad;
    m->seek = m->rq.flags & RF_SEEK ? 1 : 0;
    m->ntracks = m->rq.ntracks;
    if (!m->rq.ntracks) {               /* Leser 1.0: eine Tonspur           */
        m->ntracks = 1;
        m->at.kind = RK_AUDIO;
        m->at.format = m->rq.format;
        m->at.rate = m->at.tden = m->rq.rate;
        m->at.tnum = 1;
        m->at.chans = m->rq.chans;
        m->at.bitrate = m->rq.bitrate;
        m->at.total.lo = m->rq.total;
        m->aerr = decoder(m, &m->aa, &m->at, m->dec);
        m->hasa = !m->aerr;
    } else
        for (i = 0; i < m->ntracks && i < 32; i++) {
            m->rq.track = i;
            m->rq.buf = (unsigned char __far *)MK_FP(m->tmp, 0);
            m->rq.bufsize = RD_MINBUF;
            ((struct rdr_track __far *)m->rq.buf)->size = sizeof(t);
            m->rq.len = 0;
            if (rcall(m, RD_TRACK) != RDR_OK)
                continue;
            t = *(struct rdr_track __far *)m->rq.buf;
            /* die erste spielbare Spur jeder Art */
            if (t.kind == RK_VIDEO && m->show && !m->hasv) {
                m->vt = t;
                m->vno = i;
                x = t.rot & 1;
                m->verr = t.width > 4096 || t.height > 4096 || !t.tden ? MDE_SIZE :
                          decoder(m, &m->va, &m->vt, 0);
                if (!m->verr && x) {    /* der Dekoder dreht das Bild        */
                    m->vt.width = t.height;
                    m->vt.height = t.width;
                    m->vt.anum = t.aden;
                    m->vt.aden = t.anum;
                }
                if (!m->verr && (!t.width || !t.height))
                    m->verr = vsize(m);
                if (!m->verr)
                    m->verr = pic_new(m);
                if (m->verr)
                    cbx_close(&m->va);
                m->hasv = !m->verr;
            } else if (t.kind == RK_AUDIO && !m->hasa && !m->mute) {
                m->at = t;
                m->ano = i;
                m->aerr = decoder(m, &m->aa, &m->at, m->dec);
                m->hasa = !m->aerr;
            }
        }
    r = m->verr ? m->verr : m->aerr ? m->aerr : MDE_NONE;
    if (!m->hasv && !m->hasa)
        goto bad;
    if (m->hasv) {
        m->frames = m->vt.total.lo;
        m->total = m->frames ? md_fms(m, m->frames) : 0;
    } else
        m->total = m->at.rate && m->at.total.lo ? muldiv(m->at.total.lo, 1000, m->at.rate) : 0;
    if (!m->mute && m->hasv)
        m->run = med_mark();
    m->err = 0;
    m->state = MDS_STOP;
    return 0;
bad:
    md_close(m);
    return m->err = r;
}
