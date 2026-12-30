/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: worauf das Tonmodul (drivers/vsb.c) spielt. In der 6.x
 * sind das der Kernel und der Chip selbst, hier NK_SOUND: der Kernel mischt, darum
 * klingt eine Box auch neben anderen Programmen und im Hintergrund weiter. */
#include "box.h"
#define VDD_FLAT
#include "../../include/vdd.h"
#include "../../include/fapi_abi.h"

static int32_t pcm = -1, midi = -1, fm = -1, spk = -1;
u8 snd_tick;                            /* VS_TICK: 1 = alle 10 ms, 2 = sofort */

unsigned box_10ms(void) { return (unsigned)(box_us64() / 10000); }

static void off(int32_t *h)
{
    if (*h >= 0)
        nk1(NK_CLOSE, *h);
    *h = -1;
}

/* --- OPL ----------------------------------------------------------------
 * Den Chip hat je nur ein Programm, und nur zum Schreiben. Status und Zeitgeber
 * (daran erkennen ihn die Spiele) bildet die Box nach. */
static u8 opl_i[2], opl_v[512], opl_on[2], opl_caps, opl_asked;
static u32 opl_t[2];                    /* seit wann der Zeitgeber laeuft, us */
static u32 opl_try;

static int opl_have(void)
{
    struct nk_sndinfo i;
    int32_t h;
    if (!opl_asked) {
        opl_asked = 1;
        h = nk2(NK_CREATE, NKO_SOUND, NKSO_PCM);
        if (h >= 0) {
            if (!nk3(NK_SOUND, h, NKS_INFO, &i))
                opl_caps = (u8)(i.caps & (NKSC_OPL2 | NKSC_OPL3));
            nk1(NK_CLOSE, h);
        }
    }
    return opl_caps;
}

static void opl_open(void)
{
    static struct nk_fmreg r[512];
    unsigned i, n = 0;
    if (fm >= 0 || (opl_try && box_us() - opl_try < 1000000))
        return;
    fm = nk2(NK_CREATE, NKO_SOUND, NKSO_FM);
    if (fm < 0) {                       /* ein anderer spielt: spaeter wieder */
        opl_try = box_us() | 1;
        return;
    }
    /* was bisher ins Leere ging; 105h zuerst, sonst gilt die zweite Bank nicht */
    if (opl_v[0x105]) {
        r[n].reg = 0x105;
        r[n++].val = opl_v[0x105];
    }
    for (i = 0; i < 512; i++)
        if (opl_v[i] && (i & 0xFF) > 4 && i != 0x105) {
            r[n].reg = (u16)i;
            r[n++].val = opl_v[i];
        }
    if (n)
        nk4(NK_WRITE, fm, r, n * sizeof *r, 0);
}

unsigned opl_in(unsigned p)
{
    u32 now = box_us();
    unsigned s = opl_caps & NKSC_OPL3 ? 0 : 6;
    if (!opl_have())
        return 0xFF;
    if (p & 1 || (p & 2 && !(opl_caps & NKSC_OPL3)))
        return opl_caps & NKSC_OPL3 ? 0 : 0xFF;
    s = opl_caps & NKSC_OPL3 ? 0 : 6;
    if (opl_on[0] && now - opl_t[0] >= (256U - opl_v[2]) * 80)
        s |= 0xC0;
    if (opl_on[1] && now - opl_t[1] >= (256U - opl_v[3]) * 320)
        s |= 0xA0;
    if (opl_v[4] & 0x40)
        s &= ~0x40U;
    if (opl_v[4] & 0x20)
        s &= ~0x20U;
    return s & 0x60 ? s : s & 0x7F;
}

void opl_out7(unsigned p, u8 v)
{
    struct nk_fmreg r;
    unsigned b = p >> 1 & 1, i;
    if (!opl_have())
        return;
    if (!(p & 1)) {
        opl_i[b] = v;
        return;
    }
    r.reg = (u16)(b << 8 | opl_i[b]);
    r.val = v;
    r.rsv = 0;
    if (r.reg >= 2 && r.reg <= 4) {
        if (r.reg == 4 && v & 0x80)     /* nur die Meldungen loeschen */
            for (i = 0; i < 2; i++)
                opl_t[i] = box_us();
        else {
            opl_v[r.reg] = v;
            if (r.reg == 4)
                for (i = 0; i < 2; i++) {
                    if (v >> i & 1 && !opl_on[i])
                        opl_t[i] = box_us();
                    opl_on[i] = v >> i & 1;
                }
        }
        return;
    }
    opl_v[r.reg] = v;
    opl_open();
    if (fm >= 0)
        nk4(NK_WRITE, fm, &r, sizeof r, 0);
}

/* --- Lautsprecher: Dauerton, 0 = still ---------------------------------- */

void snd_spk(unsigned hz)
{
    static unsigned was;
    if (hz < 20 || hz > 20000)
        hz = 0;
    if (hz == was)
        return;
    if (spk < 0 && (spk = nk2(NK_CREATE, NKO_SOUND, NKSO_SPEAKER)) < 0)
        return;
    was = hz;
    nk3(NK_SOUND, spk, NKS_TONE, hz);
}

/* Ende der Box: was noch im Puffer liegt, soll zu hoeren sein */
void snd_end(void)
{
    if (pcm >= 0)
        nk2(NK_SOUND, pcm, NKS_DRAIN);
}

/* --- VS_AUD, VS_IRQ ... ------------------------------------------------- */

static unsigned pcm_open(const struct fapi_audfmt *f)
{
    struct nk_sndfmt n;
    if (pcm < 0)
        pcm = nk2(NK_CREATE, NKO_SOUND, NKSO_PCM);
    if (pcm < 0)
        return FAPI_ERROR;
    n.rate = f->rate < 4000 ? 4000 : f->rate;
    n.channels = f->channels;
    n.bits = f->bits & 0x1F;
    n.buffer = 90;                      /* gut 65 ms Verzoegerung */
    if (nk3(NK_SOUND, pcm, NKS_FORMAT, &n) < 0) {
        off(&pcm);
        return FAPI_ERROR;
    }
    return 0;
}

static unsigned aud(unsigned fn, unsigned a, unsigned n)
{
    switch (fn) {
    case AUD_OPEN:      return pcm_open((const struct fapi_audfmt *)a);
    case AUD_WRITE:     return pcm < 0 ? 0 : (unsigned)nk4(NK_WRITE, pcm, a, n, NK_TRY);
    case AUD_CLOSE:     off(&pcm); return 0;
    case AUD_MIDIOPEN:
        if (midi < 0)
            midi = nk2(NK_CREATE, NKO_SOUND, NKSO_MIDI);
        return midi < 0 ? FAPI_ERROR : 0;
    case AUD_MIDIWRITE:
        if (midi >= 0)
            nk4(NK_WRITE, midi, a, n, 0);
        return 0;
    case AUD_MIDICLOSE: off(&midi); return 0;
    }
    return 0;                           /* FFh, FEh: wer den OPL hat */
}

unsigned snd_svc(const struct vdd_svc *k)
{
    unsigned i, r;
    switch (k->fn) {
    case VS_AUD:
        return aud(k->ffn, k->a1, k->a2);
    case VS_TICK:
        snd_tick = (u8)k->a1;
        return 0;
    case VS_IRQ:
        if (vec_def(8 + k->a1) && !dpmi_hooked(8 + k->a1))
            return 1;
        dev_irq(k->a1);
        return 0;
    case VS_VECDEF:
        for (i = r = 0; i < 8; i++)
            r |= (unsigned)(vec_def(8 + i) && !dpmi_hooked(8 + i)) << i;
        return r;
    }
    return 0;                           /* VS_IOPERM, VS_FGRES, VS_HK */
}
