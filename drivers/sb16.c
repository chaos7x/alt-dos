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
#include "chip/sb.h"

static struct sb sb;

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

/* ---- Kartenkern (chip/sb.h) ------------------------------------------ */
static int dsp_reset(void)              /* 0 = Antwort AAh                */
{
    unsigned t, k;
    sb_reset(&sb, 1);
    for (k = 0; k < 16; k++)            /* mindestens 3 us              */
        inp(sb.io + SB_RESET);
    sb_reset(&sb, 0);
    t = devhlp(DH_TICKS, 0, 0, 0);
    while ((unsigned)(devhlp(DH_TICKS, 0, 0, 0) - t) < 3)
        if (sb_ready(&sb))
            return 0;
    return -1;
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
    sb_w(&sb, 0xF2);
    for (i = 0; i < 20000; i++) {
        on = irr_now() & ~off;
        for (k = 0; k < sizeof(cand); k++)
            if (on & (1u << cand[k]))
                break;
        if (k < sizeof(cand))
            break;
    }
    inp(sb.io + SB_ACK8);               /* Interrupt quittieren          */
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
    if (sb.ver < 0x300)
        f->ch = 1;
    if (!sb.dma16)
        f->b16 = 0;
    if (sb.ver >= 0x400 && f->rate < 5000)
        f->rate = 5000;
    max = rec ? sb_maxrec(&sb, f->ch) : sb_maxrate(&sb, f->ch);
    if (f->rate > max)
        f->rate = max;
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    AUD_RUN(&sb);
    if (sb.ver < 0x400)
        sb.tc = (unsigned char)(256 - divisor(1000000UL, cur.rate << (cur.ch - 1)));
    fl = getf_cli();
    sb_start(&sb);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    unsigned char again = sb_stop(&sb);
    setf(fl);
    if (again)                          /* vor dem SB16 haelt nur das    */
        dsp_reset();                    /* sicher an                     */
}

/* mit eigenem Interrupt meldet sich beim SB16 auch die MPU-401 */
static int hw_ack(void)
{
    return sb_irq(&sb) & 3;
}

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x;
    if (ch > 5)
        return -1;
    x = sb_mixer(&sb, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    *res = x;
    return x == 0xFF ? -1 : 0;
}

/* ---- Initialisierung ------------------------------------------------ */
/* IRQ belegen. Beim SB16 steht er nur im Mixerregister 80h, ist also frei
   waehlbar: liegt auf dem eingestellten ein PCI-Geraet (P3B-F: USB und Netz
   an IRQ 5), den naechsten freien nehmen. /I: gilt immer. */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int take_irq(int fixed)
{
    static const unsigned char cand[4] = { 5, 7, 10, 9 };
    unsigned i, busy;

    if (sb.ver < 0x400 || fixed)
        return set_irq(irq, aud_irq);
    busy = pci_irqs();
    if (!(busy & (1u << irq)) && !set_irq(irq, aud_irq))
        return 0;
    for (i = 0; i < 4; i++)
        if (cand[i] != irq && !(busy & (1u << cand[i])) && !set_irq(cand[i], aud_irq)) {
            irq = cand[i];
            sb_setirq(&sb, cand[i]);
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
    unsigned i, ok = 0, maj, min, dma8, dma16;
    char *p;

    if ((a = arg(r->args, 'A')) != 0) {
        sb.io = hexval(a);
        ok = !dsp_reset();
    } else
        for (i = 0; i < 4 && !ok; i++) {
            sb.io = ports[i];
            ok = sb_there(&sb) && !dsp_reset();
        }
    if (!ok)
        return -1;
    base = sb.io;
    sb_ident(&sb);
    maj = sb.ver >> 8;
    min = sb.ver & 0xFF;
    if ((a = arg(r->args, 'V')) != 0 && hexval(a))
        sb.ver = hexval(a);             /* /V:105 - nur zum Testen: alte
                                           DSP-Version vortaeuschen      */
    /* SB Pro: nach dem Reset des DSP geht das erste Byte nach rechts (das
       Creative-Handbuch gibt deshalb vorweg ein Blindbyte aus) */
    cv_swap = (unsigned char)((sb.ver >> 8) == 3);
    dma8 = sb.dma8;
    dma16 = 0;
    if (sb.ver >= 0x400) {              /* SB16: Einstellung im Mixer    */
        dma16 = sb.dma16;
        if (sb.irq)
            irq = sb.irq;
    } else if (!arg(r->args, 'I'))
        irq = find_irq(irq);            /* vor dem SB16: IRQ nur gesteckt */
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
    sb.dma8 = (unsigned char)dma8;
    sb.dma16 = (unsigned char)dma16;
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

    p = scat(name, sb.ver >= 0x400 ? "Sound Blaster 16" :
                   sb.ver >= 0x300 ? "Sound Blaster Pro" : "Sound Blaster");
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
    if ((caps & AUDCAP_OPL3) && sb.ver >= 0x400 && (sb_mixr(&sb, 0x34) >> 3) == 0) {
        sb_mixw(&sb, 0x34, 0xC0);              /* FM-Regler auf 0: 75 %          */
        sb_mixw(&sb, 0x35, 0xC0);
    }
    if (sb.ver >= 0x400 && !has_opt(r->args, "NOAWE")) {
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
                     base, irq, sb.dma8, 0xFFFF);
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
            opl_reset(OPL3);
        if (caps & AUDCAP_AWE)
            awe_reset_all();
        if (sb.ver)
            dsp_reset();
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
