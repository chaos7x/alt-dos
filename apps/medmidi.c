/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * medmidi.c - Medien-Bibliothek: Standard-MIDI-Dateien (6.10, docs/MEDIEN.md)
 *
 * Eine Quelle nach struct md_ext (medlib.h): Format 0 und 1, auch in RIFF
 * (.RMI), Zeitbasis in Vierteln oder SMPTE, bis 1 MB. Ein Thread liest alle
 * Spuren zusammen und gibt aus, was faellig ist; er oeffnet das Geraet selbst
 * (es gehoert ihm). Springen heisst: von vorn stumm bis zur Stelle, Klaenge
 * und Regler gehen dabei hinaus, Noten nicht.
 *
 * Ausgabe wie im MCI der Oberflaeche: Einstellung des MIDI-Mappers
 * (md_midimap), ohne sie der MIDI-Anschluss (MPU-401, Wavetable), sonst die
 * FM-Synthese mit eigenen Klaengen (fmsynth.h). Zur Zeit spielt nur ein Film
 * je Programm MIDI - die Geraete gibt es auch nur einmal.
 */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "medlib.h"
#include "../codec/muldiv.h"
#include "fmsynth.h"
#ifdef FAPI32                           /* 7.x                               */
#define SEGREAD(h, s, o) DosRead(h, MK_FP(s, o), 0x4000)
#else
#define SEGREAD(h, s, o) fapi_far(FAPI_READ, s, h, o, 0x4000)
#endif

#define NSEG    32                      /* zu 32 KB                          */
#define NTRK    64

const char *md_midimap;

static struct md *own;                  /* dieser Film hat eine Datei offen  */
static unsigned seg[NSEG];
static unsigned long size;
static struct trk {
    unsigned long pos, end, next;       /* next = Zeit in Ticks              */
    unsigned char rs, done;
} trk[NTRK];
static unsigned ntrk;
static unsigned long div_, tempo, tick;
static unsigned long ms_;               /* Stand der Auswertung              */
static unsigned us_;                    /* Rest unter 1 ms                   */
static unsigned char smpte;
static unsigned long from;              /* hier soll der Thread anfangen     */
static volatile unsigned long now_;

/* ---- Ausgabe: Geraet 1 = Anschluss, 2 = FM ------------------------------ */
static unsigned char kind;              /* offene Geraete                    */
static unsigned mapsel;
static unsigned char mb[256];
static unsigned mbn;

static void port_flush(void)
{
    if (mbn)
        MidiWrite(mb, mbn);
    mbn = 0;
}
static void port(unsigned char b)
{
    mb[mbn++] = b;
    if (mbn == sizeof(mb))
        port_flush();
}
static void dev_msg(unsigned char k, unsigned char st, unsigned char d1, unsigned char d2)
{
    if (k == 1) {
        port(st);
        port(d1);
        if ((st & 0xE0) != 0xC0)
            port(d2);
    } else
        fm_msg(st, d1, d2);
}
#define MIDIMAP_READ
#define MIDIMAP_STR
#define MIDIMAP_HAVE    kind
#define MIDIMAP_OUT     dev_msg
#include "../include/midimap.h"
#define MAP ((struct midimap __far *)MK_FP(mapsel, 0))

static void msg(unsigned char st, unsigned char d1, unsigned char d2)
{
    if (mapsel)
        mm_play(MAP, st, d1, d2);
    else
        dev_msg(kind, st, d1, d2);
}
static void flush(void)
{
    if (kind & 1)
        port_flush();
    if (kind & 2)
        fm_flush();
}
static unsigned segnew(unsigned n)
{
    unsigned s = DosAllocSeg(n);
    return FAPI_FAILED(s) ? 0 : s;
}
static void map_load(void)
{
    unsigned h, b, n = 0, k;
    if (!md_midimap || FAPI_FAILED(h = DosOpen(md_midimap)))
        return;
    b = segnew(MIDIMAP_MAX + 1);
    mapsel = segnew(sizeof(struct midimap));
    if (b && mapsel) {
        while (n < MIDIMAP_MAX) {
            k = SEGREAD(h, b, n);
            if (FAPI_FAILED(k) || !k)
                break;
            n += k;
        }
        *(char __far *)MK_FP(b, n) = 0;
        for (k = 0; k < sizeof(struct midimap); k++)
            ((char __far *)MK_FP(mapsel, 0))[k] = 0;
        if (mm_build(MAP, b))
            n = 0;
    }
    DosClose(h);
    if (b)
        DosFreeSeg(b);
    if (mapsel && (n || !b)) {          /* keine Einstellung                 */
        DosFreeSeg(mapsel);
        mapsel = 0;
    }
}
static int out_open(void)
{
    unsigned c = AudCaps();
    unsigned char have = (c & AUDCAP_MPU401 ? 1 : 0) | (c & (AUDCAP_OPL2 | AUDCAP_OPL3) ? 2 : 0);
    mbn = fmn = 0;
    map_load();
    if (mapsel && !(MAP->used & have)) {        /* andere Karte als eingestellt */
        DosFreeSeg(mapsel);
        mapsel = 0;
    }
    kind = mapsel ? MAP->used & have : have & 1 ? 1 : have;
    if ((kind & 1) && FAPI_FAILED(MidiOpen()))
        kind = 0;
    if ((kind & 2) && FAPI_FAILED(FmOpen())) {
        if (kind & 1)
            MidiClose();
        kind = 0;
    }
    if (!kind)
        return 0;
    if (kind & 2)
        fm_setup(1);
    return 1;
}
static void out_close(void)
{
    unsigned char c;
    if (kind & 1)
        for (c = 0; c < 16; c++) {
            dev_msg(1, 0xB0 | c, 64, 0);        /* Pedal los                 */
            dev_msg(1, 0xB0 | c, 123, 0);       /* alle Noten aus            */
            dev_msg(1, 0xB0 | c, 121, 0);       /* Regler zurueck            */
        }
    if (kind & 2)
        all_off(0xFF);
    flush();
    if (kind & 1)
        MidiClose();
    if (kind & 2)
        FmClose();
    kind = 0;
    if (mapsel)
        DosFreeSeg(mapsel);
    mapsel = 0;
}

/* ---- Datei --------------------------------------------------------------- */
static unsigned char at(unsigned long o)
{
    return o < size ? *(unsigned char __far *)MK_FP(seg[(unsigned)(o >> 15)],
                                                    (unsigned)o & 0x7FFF) : 0;
}
static unsigned long be32(unsigned long o)
{
    return (unsigned long)at(o) << 24 | (unsigned long)at(o + 1) << 16 |
           (unsigned)at(o + 2) << 8 | at(o + 3);
}
static unsigned char get(struct trk *t)
{
    return t->pos < t->end ? at(t->pos++) : 0;
}
static unsigned long vlq(struct trk *t)
{
    unsigned long v = 0;
    unsigned char c;
    do {
        if (t->pos >= t->end)
            break;
        c = get(t);
        v = v << 7 | (c & 0x7F);
    } while (c & 0x80);
    return v & 0x0FFFFFFFUL;            /* mehr als vier Byte: kaputt        */
}
static void rewind(void)
{
    unsigned long o = 8 + be32(4), n;
    ntrk = 0;
    while (ntrk < NTRK && o < size && size - o >= 8) {
        n = be32(o + 4);
        if (n > size - o - 8)
            n = size - o - 8;
        if (be32(o) == 0x4D54726BUL) {          /* "MTrk"                    */
            struct trk *t = &trk[ntrk++];
            t->pos = o + 8;
            t->end = o + 8 + n;
            t->rs = t->done = 0;
            t->next = vlq(t);
        }
        o += 8 + n;
    }
    tick = ms_ = 0;
    us_ = 0;
    tempo = smpte ? 1000000UL : 500000UL;
}
static struct trk *first(void)
{
    struct trk *b = 0;
    unsigned i;
    for (i = 0; i < ntrk; i++)
        if (!trk[i].done && (!b || trk[i].next < b->next))
            b = &trk[i];
    return b;
}
/* ms des Zeitpunkts t (Ticks), mit set gilt er als erreicht */
static unsigned long when(unsigned long t, unsigned set)
{
    unsigned long d = muldiv(t - tick, tempo, div_), q;
    if (d < 0xFFFF0000UL)
        d += us_;
    q = muldiv(d, 1, 1000);
    if (set) {
        ms_ += q;
        us_ = (unsigned)(d - muldiv(q, 1000, 1));
        tick = t;
        return ms_;
    }
    return ms_ + q;
}
#define S_NONE  0                       /* nur rechnen                       */
#define S_CHASE 1                       /* ohne Noten                        */
#define S_PLAY  2
/* Ereignis der Spur t auswerten */
static void step(struct trk *t, unsigned how)
{
    unsigned char st, d1, d2;
    unsigned long n;
    when(t->next, 1);
    if (t->pos >= t->end) {
        t->done = 1;
        return;
    }
    st = at(t->pos);
    if (st & 0x80)
        t->pos++;
    else
        st = t->rs;
    if (st == 0xFF) {                   /* Meta: Tempo, Spurende             */
        st = get(t);
        n = vlq(t);
        if (st == 0x51 && n >= 3 && t->end - t->pos >= 3 && !smpte)
            tempo = (unsigned long)at(t->pos) << 16 | (unsigned)at(t->pos + 1) << 8 | at(t->pos + 2);
        if (st == 0x2F)
            t->done = 1;
    } else if (st == 0xF0 || st == 0xF7) {      /* System-Exklusiv           */
        n = vlq(t);
        if (n > t->end - t->pos)
            n = t->end - t->pos;
        if (how != S_NONE && (kind & 1)) {
            if (st == 0xF0)
                port(0xF0);
            for (; n; n--)
                port(get(t));
        }
    } else if (st & 0x80) {
        n = 0;
        t->rs = st;
        d1 = get(t) & 0x7F;
        d2 = (st & 0xE0) == 0xC0 ? 0 : get(t) & 0x7F;
        if (how == S_PLAY || how == S_CHASE && st >= 0xB0)
            msg(st, d1, d2);
    } else {                            /* kaputt                            */
        t->done = 1;
        return;
    }
    t->pos = n < t->end - t->pos ? t->pos + n : t->end;
    if (!t->done && t->pos < t->end)
        t->next += vlq(t);
    else
        t->done = 1;
}

/* ---- Thread -------------------------------------------------------------- */
static void player(void)
{
    struct md *m = md_booted();
    struct trk *t;
    unsigned last, k;
    md_prty(PRTYC_TIMECRITICAL, 0);
    if (!out_open()) {
        out_close();                    /* Einstellung des Mappers frei      */
        m->err = MDE_NOAUD;
        md_leave(m, 0);
    }
    rewind();
    while (!m->halt && (t = first()) != 0 && when(t->next, 0) < from)
        step(t, S_CHASE);
    flush();
    last = DosQTicks();
    while (!m->halt) {
        k = DosQTicks();
        now_ += (unsigned)(k - last) * 10UL;
        last = k;
        while (!m->halt && (t = first()) != 0 && when(t->next, 0) <= now_)
            step(t, S_PLAY);
        flush();
        if (!first() && now_ > m->total + 500)
            break;                      /* noch ausklingen lassen            */
        DosSleep(10);
    }
    out_close();
    md_leave(m, 0);
}

/* ---- Quelle -------------------------------------------------------------- */
static void m_close(struct md *m)
{
    unsigned i;
    if (own != m)
        return;
    for (i = 0; i < NSEG; i++)
        if (seg[i]) {
            DosFreeSeg(seg[i]);
            seg[i] = 0;
        }
    own = 0;
}
static unsigned m_open(struct md *m, const char *path)
{
    static unsigned char b[256];
    static unsigned long z;
    unsigned h = DosOpen(path), n, i, o = 0, r = CS_UNKNOWN;
    struct trk *t;
    if (FAPI_FAILED(h))
        return CS_UNKNOWN;              /* die Bibliothek meldet es          */
    n = DosRead(h, b, sizeof(b));
    if (FAPI_FAILED(n))
        n = 0;
    if (n > 20 && b[0] == 'R' && b[1] == 'I' && b[8] == 'R' && b[9] == 'M' && b[10] == 'I')
        while (o + 14 < n && (b[o] != 'M' || b[o + 1] != 'T' || b[o + 2] != 'h' || b[o + 3] != 'd'))
            o++;
    if (n < o + 14 || b[o] != 'M' || b[o + 1] != 'T' || b[o + 2] != 'h' || b[o + 3] != 'd')
        goto out;
    r = CB_NOMEM;
    if (own)
        goto out;
    own = m;
    z = o;
    DosSeek(h, &z);
    for (i = 0, size = 0; i < NSEG; i++) {
        if ((seg[i] = segnew(0x8000U)) == 0)
            goto bad;
        for (o = 0; o < 0x8000U; o += n) {
            n = SEGREAD(h, seg[i], o);
            if (FAPI_FAILED(n) || !n)
                break;
            size += n;
        }
        if (o < 0x8000U)
            break;
    }
    div_ = (unsigned)at(12) << 8 | at(13);
    smpte = at(12) >> 7;
    if (smpte)                          /* Ticks je Sekunde                  */
        div_ = muldiv(256 - at(12), at(13), 1);
    if (!div_)
        div_ = 96;
    rewind();
    r = CS_EMPTY;
    if (!ntrk)
        goto bad;
    while ((t = first()) != 0)
        step(t, S_NONE);
    m->total = ms_;
    m->seek = 1;
    m->chan = AUDMIX_FM;
    r = 0;
    goto out;
bad:
    m_close(m);
out:
    DosClose(h);
    return r;
}
static unsigned m_run(struct md *m, unsigned long ms, unsigned play)
{
    if (!play)
        return 0;
    from = now_ = ms;
    return md_start(m, 0, player, m->stk[0] + sizeof(m->stk[0])) ? 0 : m->err;
}
static void m_pause(struct md *m)
{
    md_halt(m);
}
static unsigned long m_where(struct md *m)
{
    unsigned long t;
    (void)m;
    do
        t = now_;
    while (t != now_);
    return t;
}
static unsigned m_poll(struct md *m)
{
    return !m->live[0];
}
const struct md_ext md_midi = { "MID RMI", m_open, m_close, m_run, m_pause, m_where, m_poll };
