/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Fensterbibliothek: MIDI-Dateien (MID, RMI) spielen
 *
 * Ein Thread fuehrt die Spuren zusammen und gibt aus, was faellig ist: ueber den
 * MPU-401, sonst ueber den OPL mit den Instrumenten von PLAY (apps/fmsynth.h, daher
 * GPL ohne Ausnahme). Springen spielt bis zur Stelle still durch, damit Programme und
 * Regler stimmen. Dazwischen sitzt der MIDI-Mapper, wenn einer eingestellt ist. */
#include "media.h"
#define FM_NO_MSG
#include "../../apps/fmsynth.h"
#include "midimap.h"

#define NTRK    64
#define MAXF    (1024 * 1024)

struct trk { uint32_t pos, end; uint32_t next; uint8_t rs, done; };
static struct {
    uint8_t *raw, *b;                   /* Datei, ab MThd */
    uint32_t n, div, ntrk;
    struct trk t[NTRK];
    uint32_t tick, tempo, tempo0;
    uint8_t smpte;                      /* die Zeit steht fest, Tempo gilt nicht */
    uint64_t us, len;                   /* Stand der Auswertung, Laenge */
    struct job j;
    uint64_t t0;                        /* Uhr bei Stelle 0 */
    uint32_t to, pos;                   /* ms */
    uint8_t kind;                       /* offen: 1 Anschluss, 2 FM */
    struct midimap *map;
    volatile uint8_t play;
    uint8_t mb[256];
    unsigned mbn;
} m;

static uint64_t now(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return t;
}
static uint32_t vlq(struct trk *k)
{
    uint32_t v = 0;
    uint8_t c = 0x80;
    while (k->pos < k->end && (c & 0x80)) {
        c = m.b[k->pos++];
        v = v << 7 | (c & 0x7F);
    }
    return v;
}
static uint32_t be32(uint32_t o)
{
    return (uint32_t)m.b[o] << 24 | (uint32_t)m.b[o + 1] << 16 | (uint32_t)m.b[o + 2] << 8 | m.b[o + 3];
}
static uint8_t next(struct trk *k) { return k->pos < k->end ? m.b[k->pos++] : 0; }
static void flush(void)
{
    if (m.kind & 2)
        fm_flush();
    if (m.mbn)
        MidiWrite(m.mb, m.mbn);
    m.mbn = 0;
}
static void put(uint8_t c)
{
    if (m.mbn == sizeof m.mb)
        flush();
    m.mb[m.mbn++] = c;
}
static void dev_msg(unsigned dev, unsigned st, unsigned d1, unsigned d2)
{
    unsigned ch = st & 15;
    if (dev == 1) {
        put((uint8_t)st);
        put((uint8_t)d1);
        if ((st & 0xE0) != 0xC0)
            put((uint8_t)d2);
        return;
    }
    switch (st & 0xF0) {
    case 0x90:
        if (d2) {
            note_on(ch, d1, d2);
            break;
        }
        /* fallthrough */
    case 0x80:
        note_off(ch, d1);
        break;
    case 0xB0:
        if (d1 == 7)
            vol[ch] = (uint8_t)d2;
        else if (d1 == 120 || d1 == 123)
            all_off(ch);
        break;
    case 0xC0:
        prog[ch] = (uint8_t)d1;
    }
}
static unsigned scale(unsigned v, unsigned pct)
{
    v = v * pct / 100;
    return v > 127 ? 127 : v;
}
static void message(unsigned st, unsigned d1, unsigned d2)
{
    struct midimap *p = m.map;
    unsigned c = st & 15, dev, to, t, was, k;
    if (!p) {
        dev_msg(m.kind, st, d1, d2);
        return;
    }
    dev = p->dev[c];
    if (!(dev & m.kind))                /* Kanal aus oder Geraet fehlt */
        return;
    to = p->ch[c];
    st &= 0xF0;
    if ((t = p->pm[c]) != 0xFF) {
        was = p->cprog[c];
        if (st == 0xC0) {
            p->cprog[c] = (uint8_t)d1;
            if (p->key[t][was] != p->key[t][d1])        /* andere Tasten: nichts haengt */
                dev_msg(dev, 0xB0 | to, 123, 0);
            dev_msg(dev, 0xC0 | to, p->prog[t][d1], 0);
            if (p->vol[t][d1] != p->avol[c]) {
                p->avol[c] = p->vol[t][d1];
                dev_msg(dev, 0xB0 | to, 7, scale(p->cvol[c], p->avol[c]));
            }
            return;
        }
        if (st == 0xB0 && d1 == 7) {
            p->cvol[c] = (uint8_t)d2;
            d2 = scale(d2, p->vol[t][was]);
        } else if (st <= 0xA0 && (k = p->key[t][was]) != 0xFF)
            d1 = p->km[k][d1];
    }
    dev_msg(dev, st | to, d1, d2);
}
static void rewind(void)
{
    uint32_t o = 8 + be32(4), len;
    m.ntrk = 0;
    while (m.n >= 8 && o <= m.n - 8 && m.ntrk < NTRK) {
        len = be32(o + 4);
        if (len > m.n - o - 8)
            len = m.n - o - 8;
        if (be32(o) == 0x4D54726B) {    /* MTrk */
            struct trk *k = &m.t[m.ntrk++];
            *k = (struct trk){ o + 8, o + 8 + len, 0, 0, 0 };
            k->next = vlq(k);
        }
        o += 8 + len;
    }
    m.tick = 0;
    m.us = 0;
    m.tempo = m.tempo0;
}
/* Zeit von m.tick bis t */
static uint32_t span(uint32_t t)
{
    uint32_t d = t - m.tick;
    return d * (m.tempo / m.div) + (uint32_t)((uint64_t)d * (m.tempo % m.div) / m.div);
}
static struct trk *first(void)
{
    struct trk *k = 0;
    uint32_t i;
    for (i = 0; i < m.ntrk; i++)
        if (!m.t[i].done && (!k || m.t[i].next < k->next))
            k = &m.t[i];
    return k;
}
/* Ereignis auswerten. out: 0 nur rechnen, 1 spielen, 2 springen (ohne Noten) */
static void step(struct trk *k, int out)
{
    uint8_t st, d1, d2 = 0;
    uint32_t len, i;
    m.us += span(k->next);
    m.tick = k->next;
    st = k->pos < k->end ? m.b[k->pos] : 0;
    if (st & 0x80)
        k->pos++;
    else
        st = k->rs;
    if (st == 0xFF) {
        d1 = next(k);
        len = vlq(k);
        if (len > k->end - k->pos)
            len = k->end - k->pos;
        if (d1 == 0x51 && len >= 3 && !m.smpte)
            m.tempo = be32(k->pos - 1) & 0xFFFFFF;
        if (d1 == 0x2F)
            k->done = 1;
        k->pos += len;
    } else if (st == 0xF0 || st == 0xF7) {
        len = vlq(k);
        if (len > k->end - k->pos)
            len = k->end - k->pos;
        if (out && (m.kind & 1)) {
            if (st == 0xF0)
                put(st);
            for (i = 0; i < len; i++)
                put(m.b[k->pos + i]);
        }
        k->pos += len;
    } else if (st >= 0x80 && st < 0xF0) {
        k->rs = st;
        d1 = next(k) & 0x7F;
        if ((st & 0xE0) != 0xC0)
            d2 = next(k) & 0x7F;
        if (out == 1 || (out && (st & 0xE0) != 0x80))
            message(st, d1, d2);
    } else
        k->done = 1;                    /* kaputt */
    if (k->pos >= k->end)
        k->done = 1;
    else if (!k->done)
        k->next += vlq(k);
}
static void run(void *who)
{
    struct trk *k;
    uint64_t t, at;
    (void)who;
    while (!m.j.stop) {
        k = first();
        t = now() - m.t0;
        at = k ? m.us + span(k->next) : (uint64_t)m.to * 1000;
        if (at > (uint64_t)m.to * 1000)
            at = (uint64_t)m.to * 1000, k = 0;
        if (at > t) {
            flush();
            at = (at - t + 999) / 1000;
            nk_wait1(m.j.wake, (uint32_t)at);
        } else if (k)
            step(k, 1);
        else
            break;
    }
    flush();
    if (!m.j.stop)
        m.play = 0;
}
static void out_close(void)
{
    if (m.kind & 1)
        MidiClose();
    if (m.kind & 2)
        FmClose();
    GuiFree(m.map);
    m.map = 0;
}
static unsigned out_open(void)
{
    unsigned r = AudCaps(), k;
    uint8_t have = FAPI_FAILED(r) ? 0 : (uint8_t)((r & AUDCAP_MPU401 ? 1 : 0) | (r & (AUDCAP_OPL2 | AUDCAP_OPL3) ? 2 : 0));
    m.map = mm_load();
    m.kind = m.map ? m.map->used & have : 0;
    if (!m.kind) {                      /* nichts eingestellt oder eine andere Karte */
        GuiFree(m.map);
        m.map = 0;
        m.kind = have & 1 ? 1 : 2;
    }
    r = m.kind & 1 ? MidiOpen() : 0;
    if (FAPI_FAILED(r))
        m.kind = 0;
    else if (m.kind & 2) {
        r = FmOpen();
        if (FAPI_FAILED(r))
            m.kind &= 1;
    }
    if (FAPI_FAILED(r)) {
        out_close();
        return r == FAPI_ERR_INUSE ? MCIERR_SEQ_PORT_INUSE : MCIERR_SEQ_PORT_NONEXISTENT;
    }
    for (k = 0; k < 16; k++)
        prog[k] = 0, vol[k] = 100;
    m.mbn = 0;
    if (m.kind & 2)
        fm_setup(1);
    return 0;
}

uint32_t sq_length(void) { return (uint32_t)(m.len / 1000); }
int sq_playing(void) { return m.play; }
uint32_t sq_where(void)
{
    uint32_t p;
    if (!m.play)
        return m.pos;
    p = (uint32_t)((now() - m.t0) / 1000);
    return p > m.to ? m.to : p;
}
/* haelt an; auch, wenn der Thread schon zu Ende ist */
void sq_halt(void)
{
    if (!m.j.who)
        return;
    m.pos = m.play ? sq_where() : m.to;
    job_ask(&m.j);
    job_wait(&m.j);
    m.j.who = 0;
    m.play = 0;
    out_close();
}
unsigned sq_play(uint32_t from, uint32_t to)
{
    struct trk *k;
    unsigned r;
    sq_halt();
    if ((r = out_open()) != 0)
        return r;
    m.to = to < sq_length() ? to : sq_length();
    m.pos = from < m.to ? from : m.to;
    rewind();
    while ((k = first()) != 0 && m.us + span(k->next) < (uint64_t)m.pos * 1000)
        step(k, 2);
    flush();
    m.t0 = now() - (uint64_t)m.pos * 1000;
    m.play = 1;
    if (job_start(&m.j, run, &m))
        return 0;
    m.play = 0;
    out_close();
    return MCIERR_OUT_OF_MEMORY;
}
void sq_close(void)
{
    sq_halt();
    GuiFree(m.raw);
    m.raw = m.b = 0;
    m.len = m.pos = 0;
}
unsigned sq_open(const char *path)
{
    struct trk *k;
    struct nk_fileinfo i;
    unsigned h = DosOpen(path);
    uint32_t o;
    if (FAPI_FAILED(h))
        return MCIERR_FILE_NOT_FOUND;
    if (nk2(NK_FILEINFO, h, &i) < 0 || i.size_hi || i.size_lo < 22 || i.size_lo > MAXF) {
        DosClose(h);
        return MCIERR_INVALID_FILE;
    }
    m.n = i.size_lo;
    m.b = m.raw = GuiAlloc(m.n);
    if (!m.b) {
        DosClose(h);
        return MCIERR_OUT_OF_MEMORY;
    }
    o = (uint32_t)file_at((int32_t)h, 0, m.b, m.n);
    DosClose(h);
    if (o && be32(0) == 0x52494646)     /* RIFF RMID: ab MThd */
        for (o = 12; o < 256 && o < m.n - 14; o++)
            if (be32(o) == 0x4D546864) {
                m.b += o;
                m.n -= o;
                break;
            }
    m.div = (uint32_t)m.b[12] << 8 | m.b[13];
    if (!o || m.n < 22 || be32(0) != 0x4D546864 || be32(4) > m.n - 8 || !m.div) {
        sq_close();
        return MCIERR_INVALID_FILE;
    }
    m.tempo0 = 500000;
    m.smpte = m.div >> 15;
    if (m.smpte) {               /* SMPTE: Ticks je Sekunde */
        m.div = (256 - (m.div >> 8)) * (m.div & 0xFF);
        m.tempo0 = 1000000;
        if (!m.div)
            m.div = 1;
    }
    rewind();
    while ((k = first()) != 0)
        step(k, 0);
    m.len = m.us;
    m.pos = 0;
    return 0;
}
