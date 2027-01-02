/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Ton (Aud..., Fm..., Midi..., DosBeep) und Ton-CDs */
#include "lib.h"

static int32_t h[5] = { -1, -1, -1, -1, -1 };   /* NKSO_* */
static uint8_t opened, nowait, frame;

static int32_t get(unsigned art)
{
    if (h[art] < 0)
        h[art] = nk2(NK_CREATE, NKO_SOUND, art);
    return h[art];
}

static unsigned drop(unsigned art)
{
    if (h[art] >= 0)
        nk1(NK_CLOSE, h[art]);
    h[art] = -1;
    return 0;
}

static unsigned err(int32_t r)
{
    return r == NK_E_BUSY ? FAPI_ERR_INUSE : r < 0 ? FAPI_ERROR : (unsigned)r;
}

static unsigned open(unsigned art)
{
    return h[art] >= 0 ? FAPI_ERR_INUSE : get(art) < 0 ? err(h[art]) : 0;
}

static unsigned out(unsigned art, const void *b, unsigned n, uint32_t at)
{
    return h[art] < 0 ? FAPI_ERROR : err(nk5(NK_WRITE, NK_U(h[art]), NK_U(b), n, at, at));
}

unsigned AudOpen(const struct fapi_audfmt *f)
{
    struct nk_sndfmt n;
    int32_t r;
    if (opened)
        return FAPI_ERR_INUSE;
    n.rate = f->rate;
    n.channels = f->channels;
    n.bits = f->bits & ~(AUD_SMALL | AUD_NOWAIT);
    n.buffer = f->bits & AUD_SMALL ? 60 : 0;
    nowait = (f->bits & AUD_NOWAIT) != 0;
    frame = (uint8_t)(n.channels * (n.bits / 8));
    if (get(NKSO_PCM) < 0)
        return FAPI_ERROR;
    r = nk3(NK_SOUND, h[0], NKS_FORMAT, &n);
    opened = r >= 0;
    if (r < 0)
        drop(0);
    return err(r);
}

unsigned AudWrite(const void *b, unsigned n)
{
    return opened ? out(0, b, n, nowait ? NK_TRY : NK_POS) : FAPI_ERROR;
}

unsigned AudLeft(void)
{
    int32_t r = opened ? nk2(NK_SOUND, h[0], NKS_LEFT) : 0;
    return r > 0 ? (unsigned)r / frame : 0;
}

unsigned AudDrain(void)
{
    return opened ? err(nk2(NK_SOUND, h[0], NKS_DRAIN)) : FAPI_ERROR;
}

unsigned AudClose(void)
{
    opened = 0;
    return drop(NKSO_PCM);
}

unsigned AudRecOpen(const struct fapi_audfmt *f)
{
    struct nk_sndfmt n = { f->rate, f->channels, f->bits & ~(AUD_SMALL | AUD_NOWAIT), 0 };
    unsigned r = open(NKSO_REC);
    if (r)
        return r;
    r = err(nk3(NK_SOUND, h[NKSO_REC], NKS_FORMAT, &n));
    if (r)
        drop(NKSO_REC);
    return r;
}

static unsigned in(unsigned art, void *b, unsigned n, uint32_t at)
{
    int32_t r;
    if (h[art] < 0)
        return FAPI_ERROR;
    r = nk5(NK_READ, NK_U(h[art]), NK_U(b), n, at, at);
    return r == NK_E_IO ? 0 : err(r);
}

static unsigned shut(unsigned art)
{
    unsigned r = h[art] < 0 ? FAPI_ERROR : err(nk2(NK_SOUND, h[art], NKS_LOST));
    drop(art);
    return r;
}

unsigned AudRead(void *b, unsigned n) { return in(NKSO_REC, b, n, NK_POS); }
unsigned AudRecClose(void) { return shut(NKSO_REC); }
unsigned AudMidiInOpen(void) { return open(NKSO_MIDIIN); }
unsigned AudMidiRead(void *b, unsigned n) { return in(NKSO_MIDIIN, b, n, NK_TRY); }
unsigned AudMidiInClose(void) { return shut(NKSO_MIDIIN); }

/* Handle nur fuer eine Frage */
static unsigned ask(uint32_t op, uint32_t a, uint32_t b)
{
    int32_t r = get(NKSO_PCM);
    if (r >= 0)
        r = nk4(NK_SOUND, h[0], op, a, b);
    if (!opened)
        drop(NKSO_PCM);
    return err(r);
}

unsigned AudMixer(unsigned c, unsigned v)
{
    return ask(NKS_MIXER, c, v == 0xFFFF ? 0xFFFFFFFFUL : v);
}

unsigned AudInfo(char *b)
{
    struct nk_sndinfo i;
    unsigned r = ask(NKS_INFO, NK_U(&i), 0);
    if (!r)
        lib_cp437(b, 64, i.name, lib_len(i.name));
    return r;
}

unsigned AudCaps(void)
{
    struct nk_sndinfo i;
    unsigned r = ask(NKS_INFO, NK_U(&i), 0);
    return r ? r : i.caps;              /* NKSC_* wie AUDCAP_* */
}

unsigned FmOpen(void) { return open(NKSO_FM); }
unsigned FmClose(void) { return drop(NKSO_FM); }
unsigned FmWrite(const struct fapi_fmreg *r, unsigned n)
{
    return FAPI_FAILED(out(NKSO_FM, r, n * 4, NK_POS)) ? FAPI_ERROR : 0;
}
unsigned MidiOpen(void) { return open(NKSO_MIDI); }
unsigned MidiClose(void) { return drop(NKSO_MIDI); }
unsigned MidiWrite(const void *b, unsigned n)
{
    return FAPI_FAILED(out(NKSO_MIDI, b, n, NK_POS)) ? FAPI_ERROR : 0;
}

unsigned DosBeep(unsigned hz, unsigned ms)
{
    return err(nk4(NK_SOUND, 0, NKS_BEEP, hz, ms));
}

/* --- Ton-CDs: Antworten so roh wie von den Laufwerken (fapi_abi.h) ------------ */

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void give(struct fapi_cdaudio *q, const void *b, uint32_t n)
{
    if (n > q->len)
        n = q->len;
    memcpy((void *)q->buf, b, n);
    q->len = (unsigned short)n;
}

static unsigned toc(unsigned d, struct fapi_cdaudio *q)
{
    struct nk_cdtoc t;
    uint8_t b[804] = { 0 }, *p = b + 4;
    int32_t r = nk3(NK_CD, 'A' + d, NKCD_TOC, &t);
    unsigned i, n = t.last - t.first + 1u;
    if (r)
        return r == NK_E_DENIED || r == NK_E_NOTFOUND ? FAPI_ERR_DENIED : lib_err(r);
    for (i = 0; i <= n; i++, p += 8) {
        p[1] = (uint8_t)(0x10 | (i < n && t.data[i] ? 4 : 0));
        p[2] = (uint8_t)(i < n ? t.first + i : 0xAA);
        be32(p + 4, i < n ? t.start[i] : t.end);
    }
    n = (unsigned)(p - b) - 2;
    b[0] = (uint8_t)(n >> 8);
    b[1] = (uint8_t)n;
    b[2] = t.first;
    b[3] = t.last;
    give(q, b, n + 2);
    return 0;
}

unsigned DosCdAudio(unsigned d, unsigned fn, struct fapi_cdaudio *q)
{
    static const uint8_t op[] = { NKCD_TOC, NKCD_PLAY, NKCD_PAUSE, NKCD_RESUME, NKCD_STOP,
                                  NKCD_STATE, NKCD_LOAD };
    static const uint8_t code[] = { 0x15, 0x11, 0x12, 0x13, 0x14 };
    struct nk_cdstate s;
    uint8_t b[16] = { 0 };
    int32_t r;

    if (d > 25)
        return FAPI_ERR_DENIED;
    if (fn > CDA_CLOSE)
        return FAPI_ERROR;
    if (fn == CDA_TOC)
        return toc(d, q);
    r = fn == CDA_STATUS ? nk3(NK_CD, 'A' + d, NKCD_STATE, &s)
                         : nk4(NK_CD, 'A' + d, op[fn], q ? q->a : 0, q ? q->b : 0);
    if (r)
        return r == NK_E_DENIED || r == NK_E_NOTFOUND ? FAPI_ERR_DENIED : lib_err(r);
    if (fn == CDA_STATUS) {
        b[1] = code[s.state];
        b[3] = 12;
        b[4] = 1;
        b[5] = 0x10;
        b[6] = (uint8_t)s.track;
        b[7] = 1;
        be32(b + 8, s.pos);
        be32(b + 12, s.rel);
        give(q, b, sizeof b);
    }
    return 0;
}

unsigned DosEject(unsigned d)
{
    int32_t r = d > 25 ? NK_E_NOTFOUND : nk3(NK_CD, 'A' + d, NKCD_EJECT, 0);
    return r == NK_E_NOTFOUND ? FAPI_ERR_DENIED : r == NK_E_BUSY ? FAPI_ERR_INUSE : lib_err(r);
}
