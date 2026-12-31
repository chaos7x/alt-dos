/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SB16.SYS - Sound Blaster 1.0 bis AWE64, AdLib und MPU-401 (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=SB16.SYS [/A:220] [/I:5] [/D:1] [/H:5]
 *
 * Ohne Angabe sucht der Treiber an 220h, 240h, 260h, 280h (erst lesen:
 * liefert die Adresse nur FFh, sitzt dort nichts) und setzt den DSP
 * zurueck (Antwort AAh). Beim SB16 (DSP 4.xx) stehen IRQ und DMA in den
 * Mixer-Registern 80h/81h; aeltere Karten (DSP 1.xx-3.xx) nehmen /I und
 * /D oder den gemessenen IRQ und Kanal 1.
 *
 * Ringpuffer, Formatwandlung, Aufnahme, FM und MIDI: audlib.h. Was die
 * Karten selbst koennen (alles andere rechnet audlib um):
 *   DSP 4.xx       8/16 Bit, mono/stereo, 5000-44100 Hz
 *   DSP 3.xx (Pro) 8 Bit, mono bis 44100, stereo bis 22050 Hz (je Kanal)
 *   DSP 2.01+      8 Bit mono bis 44100 Hz (High-Speed, Befehl 90h)
 *   DSP 1.xx/2.00  8 Bit mono bis 22050 Hz; 1.xx ohne Auto-Init
 * Aufnahme: DSP 4.xx wie Wiedergabe, 3.xx mono bis 44100, stereo bis
 * 22050, 2.01+ mono bis 15000, davor bis 13000 Hz.
 * Mixer: SB16 (30h-3Ah) und SB Pro (22h-2Eh).
 */
#define AUD_NAME "SB16.SYS"
#define AUD_SYNTH
static void syn_midi(unsigned char b);
static void syn_reset(void);
static int syn_on(void);
#define syn_cmd(q) awe_cmd(q)
struct aud_req;
static int awe_cmd(struct aud_req __far *q);
#include "audlib.h"

static unsigned dma8 = 1, dma16 = 5, dspv;
static unsigned char hs;                /* High-Speed laeuft             */

static void midi_w(unsigned char v);
#include "awe.h"

static void syn_midi(unsigned char b) { awe_midi(b); }
static int syn_on(void)                 /* 1 = MIDI hierher, 2 = nur da  */
{
    return !awe_on ? 0 : use_mpu ? 2 : 1;
}
static void syn_reset(void)
{
    unsigned k;
    if (!awe_on)
        return;
    for (k = 0; k < 16; k++) {
        ch_alloff(k, 1);
        ch_reset(k);
        chn[k].prog = 0;
    }
    m_st = m_n = m_sysex = 0;
}

/* ---- DSP und Mixer -------------------------------------------------- */
static int dsp_w(unsigned char v)
{
    unsigned n;
    for (n = 0; n < 60000u; n++)
        if (!(inp(base + 0x0C) & 0x80)) {
            outp(base + 0x0C, v);
            return 0;
        }
    return -1;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int dsp_r(void)
{
    unsigned n;
    for (n = 0; n < 60000u; n++)
        if (inp(base + 0x0E) & 0x80)
            return inp(base + 0x0A);
    return -1;
}
#pragma code_seg("_TEXT", "CODE")

static int dsp_reset(unsigned b)
{
    unsigned t, k;
    base = b;
    outp(b + 6, 1);
    for (k = 0; k < 16; k++)            /* mindestens 3 us              */
        inp(b + 6);
    outp(b + 6, 0);
    t = devhlp(DH_TICKS, 0, 0, 0);
    while ((unsigned)(devhlp(DH_TICKS, 0, 0, 0) - t) < 3) {
        if ((inp(b + 0x0E) & 0x80) && inp(b + 0x0A) == 0xAA)
            return 0;
    }
    return -1;
}

static void mix_w(unsigned char reg, unsigned char v)
{
    outp(base + 4, reg);
    outp(base + 5, v);
}

static unsigned char mix_r(unsigned char reg)
{
    outp(base + 4, reg);
    return inp(base + 5);
}

/* IRQ der Karte vor dem SB16 (Steckbruecke, kein Mixerregister): DSP F2h
   loest einen 8-Bit-Interrupt aus, die Leitung bleibt bis zum Lesen von
   Basis+0Eh oben. Gesucht wird wie bei der Busmaus ueber das IRR beider
   PICs (mit gesperrten Interrupts, sonst nimmt die CPU ihn weg); genau
   eine neue Leitung unter 2/9, 3, 5, 7, 10 -> die. Sonst Vorgabe. */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned irr_now(void)
{
    outp(0x20, 0x0A);                   /* OCW3: IRR lesen              */
    outp(0xA0, 0x0A);
    return inp(0x20) | ((unsigned)inp(0xA0) << 8);
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned find_irq(unsigned def)
{
    static const unsigned char cand[] = { 9, 3, 5, 7, 10 };
    unsigned off, on = 0, i, k, n = 0, found = def;
    cli();
    off = irr_now();
    for (i = 0; i < 200; i++)
        off |= irr_now();
    dsp_w(0xF2);
    for (i = 0; i < 20000; i++) {
        on = irr_now() & ~off;
        for (k = 0; k < sizeof(cand); k++)
            if (on & (1u << cand[k]))
                break;
        if (k < sizeof(cand))
            break;
    }
    inp(base + 0x0E);                   /* Interrupt quittieren          */
    sti();
    for (k = 0; k < sizeof(cand); k++)
        if (on & (1u << cand[k])) {
            found = cand[k];
            n++;
        }
    return n == 1 ? found : def;
}
#pragma code_seg("_TEXT", "CODE")

/* ---- Format und Ablauf ----------------------------------------------- */
static int hw_fmt(struct afmt *f, int rec)
{
    unsigned max;
    if (dspv >= 0x400) {
        if (dma16 < 5)
            f->b16 = 0;
        max = 44100u;
        if (f->rate < 5000)
            f->rate = 5000;
    } else {
        f->b16 = 0;
        if (dspv < 0x300)
            f->ch = 1;
        if (dspv >= 0x300)
            max = f->ch == 2 ? 22050 : 44100u;
        else if (rec)
            max = dspv >= 0x201 ? 15000 : 13000;
        else
            max = dspv >= 0x201 ? 44100u : 22050;
    }
    if (f->rate > max)
        f->rate = max;
    return 0;
}

/* vor dem SB16: ein Abschnitt als Einzelblock (Wiedergabe DSP 1.xx,
   Aufnahme bis DSP 2.00); der 8237 laeuft im Auto-Init weiter, der
   Interrupt startet den naechsten Block */
static void single_block(void)
{
    dsp_w(recording ? 0x24 : 0x14);
    dsp_w((unsigned char)((SEG - 1) & 0xFF));
    dsp_w((unsigned char)((SEG - 1) >> 8));
}
static int is_single(void) { return dspv < (recording ? 0x201 : 0x200); }

static void hw_start(void)
{
    unsigned n = cur.rate << (cur.ch - 1);      /* Werte je Sekunde      */

    dma_start(cur.b16 ? dma16 : dma8);
    dsp_w(recording ? 0xD3 : 0xD1);     /* Lautsprecher aus/an (aeltere) */
    if (dspv >= 0x400) {
        n = (cur.b16 ? SEG / 2 : SEG) - 1;      /* Werte je Abschnitt - 1 */
        dsp_w(recording ? 0x42 : 0x41);
        dsp_w((unsigned char)(cur.rate >> 8));
        dsp_w((unsigned char)cur.rate);
        dsp_w((unsigned char)((cur.b16 ? 0xB6 : 0xC6) | (recording ? 8 : 0)));
        dsp_w((unsigned char)((cur.ch == 2 ? 0x20 : 0) | (cur.b16 ? 0x10 : 0)));
        dsp_w((unsigned char)n);
        dsp_w((unsigned char)(n >> 8));
        return;
    }
    if (dspv >= 0x300) {                /* SB Pro: Stereo im Mixer (Bit 1); */
        mix_w(0x0E, (unsigned char)((mix_r(0x0E) & ~2) | (cur.ch == 2 ? 0x22 : 0x20)));
        if (recording)                  /* Bit 5: Tiefpass aus (3,2 kHz) */
            dsp_w(cur.ch == 2 ? 0xA8 : 0xA0);
    }
    dsp_w(0x40);                        /* Zeitkonstante, gerundet       */
    dsp_w((unsigned char)(256 - div32(1000000UL + (n >> 1), n)));
    if (is_single()) {
        single_block();
        return;
    }
    dsp_w(0x48);                        /* Blockgroesse                  */
    dsp_w((unsigned char)((SEG - 1) & 0xFF));
    dsp_w((unsigned char)((SEG - 1) >> 8));
    /* Auto-Init, 8 Bit; ueber 23 kHz (Aufnahme DSP 2.01: 13 kHz) nur im
       High-Speed-Betrieb, der ausser dem Reset keine Befehle annimmt */
    hs = (unsigned char)(n > (recording && dspv < 0x300 ? 13000 : 23000));
    dsp_w(recording ? (hs ? 0x98 : 0x2C) : (hs ? 0x90 : 0x1C));
}

static void hw_stop(void)
{
    if (dspv >= 0x400) {
        dsp_w(cur.b16 ? 0xD9 : 0xDA);   /* Auto-Init beenden             */
        dsp_w(cur.b16 ? 0xD5 : 0xD0);   /* anhalten                      */
    } else {
        /* vor dem SB16: DAh (Auto-Init beenden) gibt es erst ab DSP
           2.01, D0h haelt Auto-Init bei DSP 2.00 nicht an (Sound
           Blaster 1.5 spielte in 86Box endlos weiter) - sicher ist
           nur ein Reset des DSP (Creative-Handbuch) */
        if (!hs)
            dsp_w(0xD0);
        hs = 0;
        dsp_reset(base);
        if (dspv >= 0x300)
            mix_w(0x0E, (unsigned char)(mix_r(0x0E) & ~0x22));
    }
    dma_stop();
}

static int hw_ack(void)
{
    unsigned char st;
    if (dspv >= 0x400) {
        st = mix_r(0x82);               /* welcher Interrupt?            */
        if (st & 1)
            inp(base + 0x0E);
        if (st & 2)
            inp(base + 0x0F);
        if (!(st & 3))                  /* nur die MPU-401 (MIDI-Eingang) */
            return 0;                   /* oder ohne Ursache              */
    } else {
        inp(base + 0x0E);
        if ((playing || recording) && is_single())
            single_block();             /* naechster Block               */
    }
    return 1;
}

/* ---- Mixer ---------------------------------------------------------- */
static const unsigned char sb16reg[6] = { 0x30, 0x32, 0x34, 0x36, 0x38, 0x3A };
static const unsigned char sbproreg[6] = { 0x22, 0x04, 0x26, 0x28, 0x2E, 0x00 };

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char r, x;
    if (ch > 5)
        return -1;
    if (dspv >= 0x400) {
        r = sb16reg[ch];
        if (v != 0xFFFF) {
            x = (unsigned char)(((v > 100 ? 100 : v) * 31 + 50) / 100 << 3);
            mix_w(r, x);
            if (ch != AUDMIX_MIC)
                mix_w((unsigned char)(r + 1), x);
        }
        *res = ((mix_r(r) >> 3) * 100 + 15) / 31;
        return 0;
    }
    if (dspv >= 0x300 && sbproreg[ch]) {    /* SB Pro: 4 Bit je Seite    */
        r = sbproreg[ch];
        if (v != 0xFFFF) {
            x = (unsigned char)(((v > 100 ? 100 : v) * 15 + 50) / 100);
            mix_w(r, (unsigned char)((x << 4) | x));
        }
        *res = ((mix_r(r) >> 4) * 100 + 7) / 15;
        return 0;
    }
    return -1;
}

/* ---- Initialisierung ------------------------------------------------ */
/* IRQ belegen. Beim SB16 steht er nur im Mixerregister 80h, ist also frei
   waehlbar: liegt auf dem eingestellten ein PCI-Geraet (P3B-F: USB und Netz
   an IRQ 5), den naechsten freien nehmen. /I: gilt immer. */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int take_irq(int fixed)
{
    static const unsigned char cand[4] = { 5, 7, 10, 9 };
    static const unsigned char bit[4] = { 2, 4, 8, 1 };
    unsigned i, busy;

    if (dspv < 0x400 || fixed)
        return set_irq(irq, aud_irq);
    busy = pci_irqs();
    if (!(busy & (1u << irq)) && !set_irq(irq, aud_irq))
        return 0;
    for (i = 0; i < 4; i++)
        if (cand[i] != irq && !(busy & (1u << cand[i])) && !set_irq(cand[i], aud_irq)) {
            irq = cand[i];
            mix_w(0x80, bit[i]);
            return 0;
        }
    return set_irq(irq, aud_irq);
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int init_pcm(struct drv_req __far *r)
{
    static const unsigned ports[4] = { 0x220, 0x240, 0x260, 0x280 };
    const char __far *a;
    unsigned i, b = 0, maj, min;
    unsigned char m;
    char *p;

    if ((a = arg(r->args, 'A')) != 0) {
        b = hexval(a);
        if (dsp_reset(b))
            b = 0;
    } else
        for (i = 0; i < 4 && !b; i++) {
            /* erst lesen: nur FFh an allen Leseports = nichts da */
            if (inp(ports[i] + 0x0A) == 0xFF && inp(ports[i] + 0x0C) == 0xFF &&
                inp(ports[i] + 0x0E) == 0xFF)
                continue;
            if (dsp_reset(ports[i]) == 0)
                b = ports[i];
        }
    if (!b)
        return -1;
    base = b;
    dsp_w(0xE1);                        /* DSP-Version                   */
    maj = dsp_r();
    min = dsp_r();
    dspv = (maj << 8) | min;
    if ((a = arg(r->args, 'V')) != 0 && hexval(a))
        dspv = hexval(a);               /* /V:105 - nur zum Testen: alte
                                           DSP-Version vortaeuschen      */
    /* SB Pro: nach dem Reset des DSP geht das erste Byte nach rechts (das
       Creative-Handbuch gibt deshalb vorweg ein Blindbyte aus) */
    cv_swap = (unsigned char)((dspv >> 8) == 3);
    if (dspv >= 0x400) {                /* SB16: Einstellung im Mixer    */
        m = mix_r(0x80);
        irq = (m & 1) ? 9 : (m & 2) ? 5 : (m & 4) ? 7 : (m & 8) ? 10 : irq;
        m = mix_r(0x81);
        dma8 = (m & 1) ? 0 : (m & 2) ? 1 : (m & 8) ? 3 : dma8;
        dma16 = (m & 0x20) ? 5 : (m & 0x40) ? 6 : (m & 0x80) ? 7 : 0;
    } else {
        dma16 = 0;
        if (!arg(r->args, 'I'))
            irq = find_irq(irq);        /* vor dem SB16: IRQ nur gesteckt */
    }
    if ((a = arg(r->args, 'I')) != 0)
        irq = decval(a) == 2 ? 9 : decval(a);
    if ((a = arg(r->args, 'D')) != 0)
        dma8 = decval(a);
    if ((a = arg(r->args, 'H')) != 0)
        dma16 = decval(a);
    if (dma8 > 3 || dma8 == 2 || (dma16 && (dma16 < 5 || dma16 > 7))) {
        dputs("SB16.SYS: ung\x81ltiger DMA-Kanal\n");
        return -1;
    }
    if (aud_buf())
        return -1;
    if (take_irq(arg(r->args, 'I') != 0)) {
        dputs("SB16.SYS: IRQ belegt\n");
        return -1;
    }
    claim(RES_IO, base, 16);
    claim(RES_DMA, dma8, 1);
    if (dma16)
        claim(RES_DMA, dma16, 1);

    p = scat(name, dspv >= 0x400 ? "Sound Blaster 16" :
                   dspv >= 0x300 ? "Sound Blaster Pro" : "Sound Blaster");
    p = scat(p, ", DSP ");
    p = udec(p, maj);
    p = scat(p, ".");
    if (min < 10)
        p = scat(p, "0");
    udec(p, min);
    aud_line(dma8, dma16);
    return 0;
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    char *p;
    unsigned o;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    irq = 5;
    if (aud_other())
        return;
    if (init_pcm(r) == 0) {
        caps |= AUDCAP_PCM | AUDCAP_REC;
    }
    aud_fm_init(r);
    if ((caps & AUDCAP_OPL3) && dspv >= 0x400 && (mix_r(0x34) >> 3) == 0) {
        mix_w(0x34, 0xC0);              /* FM-Regler auf 0: 75 %          */
        mix_w(0x35, 0xC0);
    }
    if (dspv >= 0x400 && !has_opt(r->args, "NOAWE")) {
        static const unsigned ap[4] = { 0x620, 0x640, 0x660, 0x680 };
        for (o = 0; o < 4 && !aw_detect(ap[o]); o++)
            ;
        if (ebase) {
            aw_init();
            caps |= AUDCAP_AWE;
            zsel = zseg[0] = devhlp(DH_KSEG, 0, AW_BYTES, 0);
            use_mpu = (unsigned char)has_opt(r->args, "MPU");
            claim(RES_IO, ebase, 4);
            claim(RES_IO, ebase + 0x400, 4);
            claim(RES_IO, ebase + 0x800, 4);
            p = scat(line, "  Wavetable EMU8000 (AWE) an ");
            p = hex(p, ebase, 3);
            p = scat(p, "h, ");
            p = udec(p, edram_kb);
            scat(p, " KB RAM\n");
            dputs(line);
            if (has_opt(r->args, "AWETEST")) {     /* Testton aus der ROM */
                aw_start(0, 0x1EEUL, 0x2B8CUL, 0x4537UL, 0xE000, 0, 128);
                delay(100);
                aw_release(0);
                delay(50);
                aw_off(0);
            }
        }
    }
    aud_mpu_init(r);
    if (!caps) {
        dputs("SB16.SYS: keine Sound Blaster, AdLib oder MPU-401 gefunden\n");
        return;
    }
    if (!(caps & AUDCAP_PCM))
        scat(name, (caps & AUDCAP_OPL3) ? "OPL3" : (caps & AUDCAP_OPL2) ? "AdLib (OPL2)" : "MPU-401");
    aud_done(r);
}
#pragma code_seg("_TEXT", "CODE")



void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_AUDIO, DRVB_ISA, DRVF_IRQ | DRVF_DMA | DRVF_DEINIT, name,
                     base, irq, dma8, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_AUDIO:
        audio();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: alles still        */
        rec_stop();
        stop_play();
        if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3))
            opl_reset();
        if (caps & AUDCAP_AWE)
            awe_reset_all();
        if (dspv)
            dsp_reset(base);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
