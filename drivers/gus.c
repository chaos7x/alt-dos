/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GUS.SYS - Gravis Ultrasound, Ultrasound MAX und ACE (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=GUS.SYS [/A:220] [/I:7] [/D:1] [/NOMPU]
 *
 * Die Karte spielt nur aus ihrem eigenen Speicher (GF1, 256 KB bis 1 MB):
 * der Ringpuffer von audlib.h liegt dort noch einmal, jeder volle
 * Abschnitt geht per DMA hinueber (AUD_SEGFULL). Zwei Stimmen laufen im
 * Kreis ueber den ganzen Ring. Stereo liegt darin verschachtelt (links,
 * rechts, ...): bei 44100 Hz macht eine Stimme genau zwei Schritte je
 * Ausgabewert und trifft so nur ihre Seite - Stereo spielt die Karte
 * deshalb immer mit 44100 Hz, andere Raten rechnet audlib.h um. Mono geht
 * mit jeder Rate bis 44100 Hz (beide Stimmen spielen dasselbe).
 * Eine dritte, stumme Stimme laeuft im Takt eines Viertelabschnitts und
 * meldet sich je Durchlauf mit einem Interrupt; dabei wird die Stelle der
 * ersten Stimme gelesen (kein Auseinanderlaufen moeglich).
 *
 * Aufnahme: 8 Bit, mono/stereo. MIDI: die eigene Schnittstelle der Karte
 * (6850), falls keine MPU-401 da ist. FM hat die Karte nicht - an 388h
 * antwortet sie nur mit den Zeitgebern der AdLib-Nachbildung.
 * Gesucht wird an 220h, 240h, 260h, 210h, 230h, 250h; IRQ (7, 5, 11, 12,
 * 15, 9, 3) und DMA (1, 3) stellt der Treiber ein.
 *
 * Register und Ablauf nach Linux sound/isa/gus (Jaroslav Kysela,
 * GPL-2.0-or-later), Code eigen. 286-tauglich.
 */
#define AUD_NAME "GUS.SYS"
#define AUD_MAIN
#define AUD_NOFM
#define AUD_OWNDMA
#define AUD_SYNTH
static void up_add(unsigned k);
#define AUD_SEGFULL(k)  up_add(k)
static int  syn_on(void);
static void syn_midi(unsigned char b);
#define AUD_MIDIRX                      /* eigener MIDI-Eingang          */
static void syn_reset(void);
#define syn_cmd(q)      1
#include "audlib.h"

#define G_IRQST   (base + 0x006)        /* Ursache des Interrupts        */
#define G_LATCH   (base + 0x00B)        /* IRQ/DMA (Bit 6 von base)      */
#define G_MIDIC   (base + 0x100)        /* MIDI: Steuerung/Status        */
#define G_MIDID   (base + 0x101)
#define G_VOICE   (base + 0x102)        /* Stimme waehlen                */
#define G_REG     (base + 0x103)        /* Register waehlen              */
#define G_DLO     (base + 0x104)        /* Daten 16 Bit                  */
#define G_DHI     (base + 0x105)        /* Daten 8 Bit                   */
#define G_DRAM    (base + 0x107)

#define V_TICK    2                     /* stumme Stimme fuer den Takt   */

static unsigned char mixr;              /* base: Eingaenge, Ausgang      */
static unsigned char rev;               /* Ausfuehrung (base + 506h)     */
static unsigned char midi_ok;
static unsigned char vol = 100;
static unsigned char last_seg;          /* zuletzt gemeldeter Abschnitt  */
static unsigned char rec_seg;
/* Abschnitte, die noch in die Karte muessen (Ring) */
static volatile unsigned char up_q[16], up_r, up_w, up_busy;

unsigned inpw(unsigned port);
#pragma aux inpw = "in ax,dx" __parm [__dx] __value [__ax];
void outpw(unsigned port, unsigned v);
#pragma aux outpw = "out dx,ax" __parm [__dx] [__ax];
unsigned getf_cli(void);                /* Flags merken, CLI             */
#pragma aux getf_cli = "pushf" "pop ax" "cli" __value [__ax];
void setf(unsigned f);
#pragma aux setf = "push ax" "popf" __parm [__ax];

/* ---- GF1 -------------------------------------------------------------- */
/* Immer mit CLI: Stimm- und Registerwahl teilt sich der Interrupt */
static void w8(unsigned char reg, unsigned char v)
{
    outp(G_REG, reg);
    outp(G_DHI, v);
}

static void w16(unsigned char reg, unsigned v)
{
    outp(G_REG, reg);
    outpw(G_DLO, v);
}

static unsigned char r8(unsigned char reg)
{
    outp(G_REG, reg);
    return (unsigned char)inp(G_DHI);
}

static unsigned r16(unsigned char reg)
{
    outp(G_REG, reg);
    return inpw(G_DLO);
}

static void gdelay(void)                /* ein paar Zyklen des GF1       */
{
    unsigned k;
    for (k = 0; k < 8; k++)
        inp(G_DRAM);
}

/* Register, die der GF1 selbst aendert, zweimal schreiben (Handbuch) */
static void w8s(unsigned char reg, unsigned char v)
{
    w8(reg, v);
    gdelay();
    w8(reg, v);
}

static void waddr(unsigned char reg, unsigned a)       /* a in Werten    */
{
    w16(reg, a >> 7);
    w16((unsigned char)(reg + 1), a << 9);
}

static void voice_off(unsigned v)
{
    outp(G_VOICE, (unsigned char)v);
    w8s(0x00, 0x03);
    w8s(0x0D, 0x03);
    w16(0x09, 0);
    gdelay();
    w16(0x09, 0);
}

/* 0-100 -> 4 Bit Exponent, 8 Bit Mantisse */
static unsigned gvol(void)
{
    unsigned a = vol * 655u, e = 15;
    if (!vol)
        return 0;
    while (!(a & 0x8000)) {
        a <<= 1;
        e--;
    }
    return (e << 12) | ((a >> 3) & 0x0FF0);
}

static void set_vol(void)
{
    unsigned v;
    for (v = 0; v < 2; v++) {
        outp(G_VOICE, (unsigned char)v);
        w16(0x09, gvol());
        gdelay();
        w16(0x09, gvol());
    }
}

/* ---- DMA: ein Abschnitt, ohne Auto-Init ------------------------------- */
static void dma_seg(unsigned k)
{
    unsigned c = adma & 3, n = SEG - 1;
    unsigned long a = bphys + k * SEG;
    outp(0x0A, (unsigned char)(4 | c));
    outp(0x0C, 0);
    outp(0x0B, (unsigned char)((recording ? 0x44 : 0x48) | c));
    outp(c * 2, (unsigned char)a);
    outp(c * 2, (unsigned char)(a >> 8));
    outp(page8[c], (unsigned char)(a >> 16));
    outp(c * 2 + 1, (unsigned char)n);
    outp(c * 2 + 1, (unsigned char)(n >> 8));
    outp(0x0A, (unsigned char)c);
}

/* naechsten Abschnitt in die Karte schicken (mit CLI) */
static void up_go(void)
{
    unsigned k;
    if (up_busy || up_r == up_w)
        return;
    k = up_q[up_r];
    up_r = (unsigned char)((up_r + 1) & 15);
    up_busy = 1;
    w8(0x41, 0);
    r8(0x41);
    dma_seg(k);
    w16(0x42, (k * SEG) >> 4);
    w8(0x41, (unsigned char)(0x21 | (cur.b16 ? 0x40 : 0x80)));  /* 8 Bit: Vorzeichen */
}

static void up_add(unsigned k)
{
    unsigned fl = getf_cli();
    if (((up_w + 1) & 15) != up_r) {
        up_q[up_w] = (unsigned char)k;
        up_w = (unsigned char)((up_w + 1) & 15);
    }
    up_go();
    setf(fl);
}

/* Uebertragung in die Karte abbrechen (mit CLI): Aufnahme und Wiedergabe
   teilen sich den DMA-Kanal, ein halber Abschnitt liesse up_busy stehen */
static void up_kill(void)
{
    w8(0x41, 0);
    r8(0x41);
    dma_ch = (unsigned char)adma;
    dma_stop();
    up_r = up_w = up_busy = 0;
}

static void rec_go(void)
{
    w8(0x49, 0);
    r8(0x49);
    dma_seg(rec_seg);
    w8(0x49, (unsigned char)(0xA1 | (cur.ch == 2 ? 2 : 0)));
}

/* ---- Format und Ablauf ------------------------------------------------ */
static int hw_fmt(struct afmt *f, int rec)
{
    unsigned d, v;
    if (f->rate > 44100u)
        f->rate = 44100u;
    if (rec) {                          /* Teiler von 617400 Hz          */
        f->b16 = 0;
        d = div32(617400UL + (f->rate >> 1), f->rate);
        v = div32(617400UL, d);
        d = v > f->rate ? v - f->rate : f->rate - v;
        return d > (v >> 6);
    }
    if (f->ch == 2)
        f->rate = 44100u;
    return 0;
}

static void hw_start(void)
{
    unsigned len, step, v, q, o, k;
    unsigned char c;

    if (recording) {
        cli();
        up_kill();
        outp(base, (unsigned char)((mixr & ~1) | 4));   /* Eingaenge an  */
        w8(0x48, (unsigned char)(div32(617400UL + (cur.rate >> 1), cur.rate) - 2));
        rec_seg = 0;
        rec_go();
        sti();
        return;
    }
    len = (NSEG * SEG) >> cur.b16;
    /* Schritt in 1/1024 je Ausgabewert (14 Stimmen: 44100 Hz) */
    step = div32(((unsigned long)cur.rate << 10) + 22050, 44100u) & ~1u;
    if (cur.ch == 2)
        step = 0x800;
    c = (unsigned char)(0x08 | (cur.b16 ? 4 : 0));      /* im Kreis      */
    last_seg = 0;
    for (v = 0; v < 3; v++) {
        voice_off(v);
        q = v == V_TICK ? len / (NSEG * 4) : len;
        o = v == 1 && cur.ch == 2;      /* rechts: ein Wert weiter; mono */
        w16(0x01, step);                /* spielen beide dasselbe        */
        w8(0x0C, (unsigned char)(v ? 15 : 0));
        waddr(0x02, o);
        waddr(0x04, o + q);
        waddr(0x0A, o);
    }
    set_vol();
    for (k = 0; k < 2; k++) {
        for (v = 0; v < 3; v++) {
            outp(G_VOICE, (unsigned char)v);
            w8(0x00, (unsigned char)(v == V_TICK ? c | 0x20 : c));
        }
        gdelay();
    }
}

static void hw_stop(void)
{
    unsigned v, fl = getf_cli();
    if (recording) {
        w8(0x49, 0);
        r8(0x49);
        outp(base, mixr);
        dma_ch = (unsigned char)adma;
        dma_stop();
    } else {
        up_kill();
        for (v = 0; v < 3; v++)
            voice_off(v);
    }
    setf(fl);
}

/* Abschnitt, den die erste Stimme gerade spielt */
static unsigned cur_seg(void)
{
    unsigned hi, lo, p;
    outp(G_VOICE, 0);
    do {
        hi = r16(0x8A) & 0x1FFF;
        lo = r16(0x8B);
    } while (hi != (r16(0x8A) & 0x1FFF));
    p = ((hi << 7) | (lo >> 9)) << cur.b16;
    for (hi = 0; p >= SEG && hi < NSEG - 1; hi++)
        p -= SEG;
    return hi;
}

static int hw_ack(void)
{
    unsigned char s, tick = 0, done = 0, n;
    for (n = 0; n < 20 && ((s = (unsigned char)inp(G_IRQST)) & 0xE2) != 0; n++) {
        if (s & 2)
            mi_rx();                    /* MIDI-Eingang (6850)           */
        if (s & 0x80) {
            if (r8(0x41) & 0x40) {      /* Abschnitt ist in der Karte    */
                up_busy = 0;
                up_go();
            }
            if ((r8(0x49) & 0x40) && recording) {
                rec_seg = (unsigned char)((rec_seg + 1) & (NSEG - 1));
                rec_go();
                done = 1;
            }
        }
        if (s & 0x60) {
            r8(0x8F);                   /* quittiert eine Stimme         */
            tick = 1;
        }
    }
    if (tick && playing && cur_seg() != last_seg) {
        last_seg = (unsigned char)((last_seg + 1) & (NSEG - 1));
        done = 1;
    }
    return done;
}

/* Der GF1 hat keinen Mixer: Lautstaerke der Stimmen */
static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    if (ch != AUDMIX_MASTER && ch != AUDMIX_WAVE)
        return -1;
    if (v != 0xFFFF) {
        vol = (unsigned char)(v > 100 ? 100 : v);
        if (playing)
            set_vol();
    }
    *res = vol;
    return 0;
}

/* ---- MIDI (6850) ------------------------------------------------------ */
static void mi_rx(void)
{
    unsigned n;
    if (caps & AUDCAP_MPU401) {         /* doch eine MPU-401 daneben     */
        for (n = 0; n < 256 && !(inp(mpu + 1) & 0x80); n++)
            mi_put((unsigned char)inp(mpu));
        return;
    }
    if (midi_ok)
        for (n = 0; n < 64 && (inp(G_MIDIC) & 1); n++)
            mi_put((unsigned char)inp(G_MIDID));
}

static void mi_ctl(int on)              /* Interrupt beim Empfang        */
{
    if (syn_on()) {
        outp(G_MIDIC, 0);               /* erst aus dem Ruecksetzen heraus */
        if (on)
            outp(G_MIDIC, 0x80);
    }
}

static int syn_on(void)
{
    return midi_ok && !(caps & AUDCAP_MPU401);
}

static void syn_midi(unsigned char b)
{
    unsigned n;
    for (n = 0; n < 30000u && !(inp(G_MIDIC) & 2); n++)
        ;
    outp(G_MIDID, b);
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

/* ---- Einrichten ------------------------------------------------------- */
static void wait_us(void)               /* mindestens 160 us             */
{
    unsigned k;
    for (k = 0; k < 400; k++)
        inp(0x61);
}

/* Regler der ICS2101 (Ausfuehrung 3.5/3.7) */
static void ics(unsigned char dev, unsigned char v)
{
    unsigned char k;
    for (k = 0; k < 4; k++) {
        outp(base + 0x506, (unsigned char)((dev << 3) | k));
        outp(base + 0x106, (unsigned char)(k >= 2 ? v : k + 1));
    }
}

static void hw_setup(void)
{
    static const unsigned char ibit[16] = {
        0, 0, 0, 3, 0, 2, 0, 4, 0, 1, 0, 5, 6, 0, 0, 7
    };
    unsigned char d = (unsigned char)((adma == 1 ? 1 : 2) | 0x40), i;
    unsigned k, c, fl = getf_cli();

    mixr = 0x01;                        /* Eingaenge aus, Ausgang an     */
    outp(base + 0x0F, 5);
    outp(base, mixr);
    outp(G_LATCH, 0);
    outp(base + 0x0F, 0);
    for (k = 0; k < 2; k++) {           /* zweimal, wie im Handbuch      */
        wait_us();
        outp(base, mixr);
        outp(G_LATCH, d);
        outp(base, (unsigned char)(mixr | 0x40));
        outp(G_LATCH, (unsigned char)(ibit[irq] | 0x40));
    }
    gdelay();
    mixr |= 0x08;                       /* IRQ- und DMA-Leitungen an     */
    outp(base, mixr);
    outp(G_VOICE, 0);

    w8(0x4C, 0);                        /* GF1 zuruecksetzen             */
    wait_us();
    w8(0x4C, 1);
    wait_us();
    outp(G_MIDIC, 3);
    inp(G_IRQST);
    w8(0x41, 0);
    w8(0x45, 0);
    w8(0x49, 0);
    w8(0x0E, 0xC0 | (14 - 1));          /* 14 Stimmen: 44100 Hz          */
    for (k = 0; k < 32; k++)
        voice_off(k);
    r8(0x41);
    r8(0x49);
    inp(G_IRQST);
    for (k = 0; k < 40 && (r8(0x8F) & 0xC0) != 0xC0; k++)
        ;
    wait_us();
    w8(0x4C, 7);                        /* Interrupts und Wandler an     */
    wait_us();
    up_r = up_w = up_busy = 0;
    if (midi_ok) {
        outp(G_MIDIC, 0);               /* MIDI: normaler Betrieb        */
        if (mi_on)
            outp(G_MIDIC, 0x80);
    }
    if (rev >= 5 && rev <= 9)
        for (i = 0; i < 6; i++)         /* Mikrofon 0, Leitung, CD, GF1, -, gesamt */
            ics(i, (unsigned char)(i == 0 ? 0 : 127));
    if (rev == 10 || rev == 11) {       /* MAX: der GF1 geht durch den   */
        outp(base + 0x106, (unsigned char)(0x40 | ((base >> 4) & 15)));
        c = base + 0x10C;               /* Mischer des CS4231            */
        for (k = 0; k < 60000u && (inp(c) & 0x80); k++)
            ;
        for (i = 2; i <= 5; i++) {      /* AUX 1 = GF1, AUX 2 = CD: 0 dB */
            outp(c, i);
            outp(c + 1, 0x08);
        }
    }
    setf(fl);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void poke(unsigned bank, unsigned char v)
{
    w16(0x43, 0);
    w8(0x44, (unsigned char)(bank << 2));
    outp(G_DRAM, v);
}

static unsigned char peek(unsigned bank)
{
    w16(0x43, 0);
    w8(0x44, (unsigned char)(bank << 2));
    return (unsigned char)inp(G_DRAM);
}

/* erst lesen: Interruptursache (2x6h), Stimme und Register (3x2h, 3x3h)
   antworten nur bei der Ultrasound alle drei (die Sound Blaster hat bei
   2x6h nur einen Schreibport, eine NE2000 an 340h dort nichts). Dann das
   Reset-Register und der Speicher. -> KB auf der Karte */
static unsigned gus_detect(void)
{
    unsigned n;
    if (inp(G_IRQST) == 0xFF || inp(G_VOICE) == 0xFF || inp(G_REG) == 0xFF)
        return 0;
    w8(0x4C, 0);
    wait_us();
    if (r8(0x4C) & 7)
        return 0;
    w8(0x4C, 1);
    wait_us();
    if ((r8(0x4C) & 7) != 1)
        return 0;
    for (n = 0; n < 4; n++)             /* Baenke zu 256 KB              */
        poke(3 - n, (unsigned char)(0xAC - n));
    for (n = 0; n < 4 && peek(n) == (unsigned char)(0xA9 + n); n++)
        ;
    return n * 256;
}

static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ports[6] = { 0x220, 0x240, 0x260, 0x210, 0x230, 0x250 };
    static const unsigned char irqs[] = { 7, 5, 11, 12, 15, 9, 3, 0 };
    static const unsigned char dmas[] = { 2, 4, 0 };
    const char __far *a;
    unsigned i, kb = 0;
    char *p;

    if ((a = arg(r->args, 'A')) != 0) {
        base = hexval(a);
        kb = gus_detect();
    } else
        for (i = 0; i < 6 && !kb; i++) {
            base = ports[i];
            kb = gus_detect();
        }
    if (!kb) {
        dputs("GUS.SYS: keine Gravis Ultrasound gefunden\n");
        return -1;
    }
    if (claim(RES_IO, base, 16) || claim(RES_IO, base + 0x100, 8) || aud_res(r, irqs, dmas))
        return -1;
    rev = (unsigned char)inp(base + 0x506);
    midi_ok = (unsigned char)!has_opt(r->args, "NOMPU");
    p = scat(name, "Gravis Ultrasound");
    if (rev == 10 || rev == 11)
        p = scat(p, " MAX");
    p = scat(p, ", ");
    p = udec(p, kb);
    scat(p, " KB");
    caps = AUDCAP_PCM | AUDCAP_REC | (midi_ok ? AUDCAP_MIDIIN : 0);
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
