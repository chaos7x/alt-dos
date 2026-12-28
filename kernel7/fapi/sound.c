/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Ton (Aud..., Fm..., Midi..., DosBeep) */
#include "lib.h"

static int32_t h[3] = { -1, -1, -1 };   /* NKSO_* */
static uint8_t opened, nowait;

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

unsigned AudDrain(void)
{
    return opened ? err(nk2(NK_SOUND, h[0], NKS_DRAIN)) : FAPI_ERROR;
}

unsigned AudClose(void)
{
    opened = 0;
    return drop(NKSO_PCM);
}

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
