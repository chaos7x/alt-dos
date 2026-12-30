/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GUS.SYS - Gravis Ultrasound, Ultrasound MAX und ACE (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=GUS.SYS [/A:220] [/I:7] [/D:1] [/NOMPU]
 *
 * Wie die Karte spielt: chip/gus.h (Kartenkern fuer 6.x und 7.x). Jeder volle
 * Abschnitt des Ringpuffers von audlib.h geht per DMA in ihren Speicher
 * (AUD_SEGFULL). Stereo spielt sie immer mit 44100 Hz, andere Raten rechnet
 * audlib.h um.
 *
 * Aufnahme: 8 Bit, mono/stereo. MIDI: die eigene Schnittstelle der Karte
 * (6850), falls keine MPU-401 da ist. FM hat die Karte nicht.
 * Gesucht wird an 220h, 240h, 260h, 210h, 230h, 250h; IRQ (7, 5, 11, 12,
 * 15, 9, 3) und DMA (1, 3) stellt der Treiber ein. 286-tauglich.
 */
#define AUD_NAME "GUS.SYS"
#define AUD_MAIN
#define AUD_NOFM
#define AUD_SYNTH
#define syn_bye()       ((void)0)
static void up_add(unsigned k);
#define AUD_SEGFULL(k)  up_add(k)
static int  syn_on(void);
static void syn_midi(unsigned char b);
#define AUD_MIDIRX                      /* eigener MIDI-Eingang          */
static void syn_reset(void);
#define syn_cmd(q)      1
#include "audlib.h"
#include "chip/gus.h"

static struct gus c;
static unsigned char midi_ok;

static void up_add(unsigned k)
{
    unsigned fl = getf_cli();
    AUD_RUN(&c.s);                      /* vor hw_start der erste Aufruf */
    gus_up(&c, (unsigned char)k);
    setf(fl);
}

/* ---- Format und Ablauf ------------------------------------------------ */
static int hw_fmt(struct afmt *f, int rec)
{
    if (f->rate > 44100u)
        f->rate = 44100u;
    if (rec) {
        f->b16 = 0;
        return near_rate(f->rate, div32(GUS_RCLOCK, divisor(GUS_RCLOCK, f->rate)), 6);
    }
    if (f->ch == 2)
        f->rate = 44100u;
    return 0;
}

static void hw_start(void)
{
    unsigned fl;
    AUD_RUN(&c.s);
    c.s.div = recording ? divisor(GUS_RCLOCK, cur.rate)
                        : divisor((unsigned long)cur.rate << 10, 44100u);
    fl = getf_cli();
    gus_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    gus_stop(&c);
    setf(fl);
}

static int hw_ack(void)
{
    unsigned char s, done = 0, n;
    for (n = 0; n < 20 && (s = gus_irq(&c)) != 0; n++) {
        if (s & 2)
            mi_rx();
        done |= s;
    }
    return done & 1;
}

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x;
    if (ch > 5)
        return -1;
    x = gus_mixer(&c, (unsigned char)ch, (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    *res = x;
    return x == 0xFF ? -1 : 0;
}

/* ---- MIDI (6850) ------------------------------------------------------ */
static void mi_rx(void)
{
    static unsigned char b;
    unsigned n;
    if (caps & AUDCAP_MPU401) {         /* doch eine MPU-401 daneben     */
        for (n = 0; n < 256 && mpu_r(mpu, &b); n++)
            mi_put(b);
        return;
    }
    if (midi_ok)
        for (n = 0; n < 64 && gus_mr(&c, &b); n++)
            mi_put(b);
}

static int syn_on(void)
{
    return midi_ok && !(caps & AUDCAP_MPU401);
}

static void mi_ctl(int on)              /* Interrupt beim Empfang        */
{
    if (syn_on())
        gus_mctl(&c, (unsigned char)on);
}

static void syn_midi(unsigned char b)
{
    unsigned n;
    for (n = 0; n < 30000u && !gus_mw(&c, b); n++)
        ;
}

static void syn_reset(void)
{
    unsigned k;
    if (syn_on())
        for (k = 0; k < 16; k++) {
            syn_midi((unsigned char)(0xB0 | k));
            syn_midi(123);              /* alle Noten aus                */
            syn_midi(0);
            syn_midi(121);              /* Controller zurueck            */
            syn_midi(0);
        }
}

static void hw_setup(void)
{
    unsigned fl = getf_cli();
    c.s.nseg = NSEG;
    c.s.irq = (unsigned char)irq;
    c.s.dma = (unsigned char)adma;
    gus_setup(&c);
    if (midi_ok)
        gus_mctl(&c, mi_on);
    setf(fl);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ports[6] = { 0x220, 0x240, 0x260, 0x210, 0x230, 0x250 };
    static const unsigned char irqs[] = { 7, 5, 11, 12, 15, 9, 3, 0 };
    static const unsigned char dmas[] = { 2, 4, 0 };
    const char __far *a;
    unsigned i, ok = 0;
    char *p;

    if ((a = arg(r->args, 'A')) != 0) {
        c.s.io = hexval(a);
        ok = gus_there(&c);
    } else
        for (i = 0; i < 6 && !ok; i++) {
            c.s.io = ports[i];
            ok = gus_there(&c);
        }
    if (!ok) {
        dputs("GUS.SYS: keine Gravis Ultrasound gefunden\n");
        return -1;
    }
    base = c.s.io;
    if (claim(RES_IO, base, 16) || claim(RES_IO, base + 0x100, 8) || aud_res(r, irqs, dmas))
        return -1;
    midi_ok = (unsigned char)!has_opt(r->args, "NOMPU");
    p = scat(name, "Gravis Ultrasound");
    if (c.rev == 10 || c.rev == 11)
        p = scat(p, " MAX");
    p = scat(p, ", ");
    p = udec(p, c.kb);
    scat(p, " KB");
    caps = AUDCAP_PCM | AUDCAP_REC | (midi_ok ? AUDCAP_MIDIIN : 0);
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
