/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ESS.SYS - ESS AudioDrive ES688, ES1688 und verwandte (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=ESS.SYS [/A:220] [/I:5] [/D:1]
 *
 * Der Chip verhaelt sich wie eine Sound Blaster Pro (die SB16.SYS auch
 * bedient, dann mit 8 Bit); dieser Treiber nutzt seine eigenen Register
 * ("Extended Mode"): 16 Bit stereo bis 48000 Hz ueber einen DMA-Kanal.
 * Gesucht wird an 220h, 240h, 260h, 280h, IRQ (5, 7, 10, 9) und DMA
 * (1, 0, 3) stellt der Treiber am Chip ein.
 *
 * Registerwerte nach Linux sound/isa/es1688/es1688_lib.c (Jaroslav Kysela,
 * GPL-2.0-or-later), Code eigen. 286-tauglich.
 */
#define AUD_NAME "ESS.SYS"
#define AUD_MAIN
#include "audlib.h"

static unsigned ver;                    /* 6881h = ES688, 688Bh = ES1688 */
static unsigned char r40;               /* ES1688: FM, Joystick, MPU-401 */

/* ---- Befehle und Register -------------------------------------------- */
static void cmd(unsigned char v)
{
    unsigned n;
    for (n = 0; n < 60000u && (inp(base + 0x0C) & 0x80); n++)
        ;
    outp(base + 0x0C, v);
}

static unsigned char rd(void)
{
    unsigned n;
    for (n = 0; n < 60000u && !(inp(base + 0x0E) & 0x80); n++)
        ;
    return (unsigned char)inp(base + 0x0A);
}

static void ew(unsigned char reg, unsigned char v)
{
    cmd(reg);
    cmd(v);
}

static unsigned char er(unsigned char reg)
{
    cmd(0xC0);
    cmd(reg);
    return rd();
}

static void mix_w(unsigned char reg, unsigned char v)
{
    outp(base + 4, reg);
    outp(base + 5, v);
}

static unsigned char mix_r(unsigned char reg)
{
    outp(base + 4, reg);
    return (unsigned char)inp(base + 5);
}

static int reset(void)
{
    unsigned n;
    outp(base + 6, 3);                  /* Bit 1: auch den FIFO          */
    for (n = 0; n < 16; n++)
        inp(base + 6);
    outp(base + 6, 0);
    for (n = 0; n < 60000u && !(inp(base + 0x0E) & 0x80); n++)
        ;
    if (inp(base + 0x0A) != 0xAA)
        return -1;
    cmd(0xC6);                          /* eigene Register erlauben      */
    return 0;
}

/* ---- Format und Ablauf ----------------------------------------------- */
/* Teiler fuer A1h: ueber 22 kHz 795444 Hz, sonst 397722 Hz */
static unsigned divisor(unsigned r)
{
    return div32((r > 22050 ? 795444UL : 397722UL) + (r >> 1), r);
}

static int hw_fmt(struct afmt *f, int rec)
{
    unsigned d = divisor(f->rate), v;
    v = div32((f->rate > 22050 ? 795444UL : 397722UL) + (d >> 1), d);
    if (rec) {
        d = v > f->rate ? v - f->rate : f->rate - v;
        return d > (v >> 5);            /* bis 3 %: gilt                 */
    }
    f->rate = v;
    return 0;
}

static void hw_start(void)
{
    unsigned d = divisor(cur.rate), n = 0 - SEG;

    reset();
    ew(0xA1, (unsigned char)(cur.rate > 22050 ? 256 - d : 128 - d));
    ew(0xA2, (unsigned char)(256 - div32(218293UL, cur.rate)));  /* Filter: 7,16 MHz / 82 / 0,4 */
    if (recording)
        cmd(0xD3);
    ew(0xB8, recording ? 0x0E : 0x04);  /* Auto-Init, Richtung           */
    ew(0xA8, (unsigned char)((er(0xA8) & ~3) | (3 - cur.ch)));
    ew(0xB9, 2);                        /* je Anforderung 4 Bytes        */
    if (!recording)
        ew(0xB6, cur.b16 ? 0x00 : 0x80);
    ew(0xB7, cur.b16 ? 0x71 : 0x51);
    ew(0xB7, (unsigned char)(cur.ch == 1 ? (cur.b16 ? 0xF4 : 0xD0) : (cur.b16 ? 0xBC : 0x98)));
    ew(0xB1, (unsigned char)((er(0xB1) & 0x0F) | 0x50));        /* IRQ   */
    ew(0xB2, (unsigned char)((er(0xB2) & 0x0F) | 0x50));        /* DMA   */
    if (!recording)
        cmd(0xD1);                      /* Lautsprecher an               */
    dma_start(adma);
    ew(0xA4, (unsigned char)n);         /* Abschnitt in Bytes, negativ   */
    ew(0xA5, (unsigned char)(n >> 8));
    ew(0xB8, (unsigned char)((er(0xB8) & 0xF0) | (recording ? 0x0F : 0x05)));
}

static void hw_stop(void)
{
    ew(0xB8, (unsigned char)(er(0xB8) & 0xF0));
    dma_stop();
    reset();
    inp(base + 0x0E);
}

static int hw_ack(void)
{
    unsigned char s = (unsigned char)inp(base + 0x0C);
    inp(base + 0x0E);
    /* ES1688: die MPU-401 teilt den Interrupt (Mixer 40h); Bit 0-2 des
       Status sagen, ob der Ton dabei war */
    return !r40 || (s & 7) || !(caps & AUDCAP_MPU401);
}

/* ---- Mixer (4 Bit je Seite) ------------------------------------------ */
static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    static const unsigned char reg[6] = { 0x32, 0x14, 0x36, 0x38, 0x3E, 0x1A };
    unsigned char x;
    if (ch > 5)
        return -1;
    if (v != 0xFFFF) {
        x = (unsigned char)(((v > 100 ? 100 : v) * 15 + 50) / 100);
        mix_w(reg[ch], (unsigned char)((x << 4) | x));
    }
    *res = ((mix_r(reg[ch]) >> 4) * 100 + 7) / 15;
    return 0;
}

/* ---- Einrichten ------------------------------------------------------ */
static void hw_setup(void)
{
    unsigned char i, d;
    reset();
    i = (unsigned char)(irq == 5 ? 1 : irq == 7 ? 2 : irq == 10 ? 3 : 0);
    d = (unsigned char)(adma == 3 ? 3 : adma + 1);
    ew(0xB1, (unsigned char)(0x10 | (i << 2)));
    ew(0xB2, (unsigned char)(d << 2));
    mix_w(0x1C, 0);                     /* Aufnahme: Mikrofon            */
    if (r40)
        mix_w(0x40, r40);
    reset();
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int ess_detect(void)
{
    unsigned n, k;
    unsigned char b[2];

    /* erst lesen: nur FFh an allen Leseports = nichts da */
    if (inp(base + 0x0A) == 0xFF && inp(base + 0x0C) == 0xFF && inp(base + 0x0E) == 0xFF)
        return 0;
    if (reset())
        return 0;
    cmd(0xE7);                          /* Kennung: nur ESS antwortet    */
    b[0] = b[1] = 0;
    for (n = 0, k = 0; n < 20000 && k < 2; n++)
        if (inp(base + 0x0E) & 0x80)
            b[k++] = (unsigned char)inp(base + 0x0A);
    ver = ((unsigned)b[0] << 8) | b[1];
    return (ver & 0xFFF0) == 0x6880;
}

static int hw_probe(struct drv_req __far *r)
{
    static const unsigned char irqs[] = { 5, 7, 10, 9, 0 };
    static const unsigned char dmas[] = { 2, 1, 4, 0 };
    const char __far *a;
    unsigned i;

    if ((a = arg(r->args, 'A')) != 0) {
        base = hexval(a);
        i = ess_detect();
    } else {
        for (i = 0, base = 0x220; base <= 0x280 && !i; base += 0x20)
            i = ess_detect();
        base -= 0x20;
    }
    if (!i) {
        dputs("ESS.SYS: kein ESS AudioDrive gefunden\n");
        return -1;
    }
    if (claim(RES_IO, base, 16) || aud_res(r, irqs, dmas))
        return -1;
    if (ver >= 0x6888) {                /* ES1688: FM und Joystick an    */
        r40 = 0x03;
        mix_w(0x40, r40);
        if (!has_opt(r->args, "NOMPU") && !arg(r->args, 'M') && inp(0x331) == 0xFF)
            r40 = 0x5B;                 /* 330h frei: MPU-401 dort, IRQ des Tons */
    }
    scat(name, ver >= 0x6888 ? "ESS AudioDrive ES1688" : "ESS AudioDrive ES688");
    caps = AUDCAP_PCM | AUDCAP_REC;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
