/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * audlib.h - gemeinsamer Teil der Tontreiber (SB16.SYS, WSS.SYS, PAS16.SYS,
 * ESS.SYS, GUS.SYS, seit 6.9 auch die PCI-Karten: AUD_PCI, unten): Ringpuffer
 * mit ISA-DMA bzw. Busmaster, Formatwandlung, Aufnahme, FM
 * (OPL2/OPL3 an 388h), MIDI (MPU-401) und die Auftraege AR_* der Ton-DDI
 * (docs/DDI.md). Bis 6.7 stand das alles in sb16.c.
 *
 * Eine neue Karte bekommt einen Kartenkern (chip/isasnd.h, auch fuer 7.x),
 * bindet die Datei ein (nach #define AUD_NAME "XYZ.SYS") und schreibt nur
 * diese Funktionen; DMA, FM und MPU-401 stehen in chip/isadma.h und opl.h:
 *
 *   int hw_fmt(struct afmt *f, int rec)
 *        f ist das gewuenschte Format; auf das naechste aendern, das die
 *        Karte kann -> 0, nicht 0 = geht nicht. Bei der Wiedergabe rechnet
 *        audlib um, bei der Aufnahme muss f unveraendert bleiben.
 *   void hw_start(void)      Karte und DMA fuer das Format cur loslaufen
 *                            lassen (AUD_RUN fuellt den Kartenkern),
 *                            recording sagt die Richtung
 *   void hw_stop(void)       anhalten, die DMA auch
 *   int  hw_ack(void)        Interrupt quittieren -> 1 = Abschnitt fertig
 *   int  hw_mixer(unsigned ch, unsigned v, unsigned *res)
 *                            AUDMIX_*, v 0-100 oder FFFFh = nur lesen
 *
 * MIDI-Eingang (6.8): kommt der Interrupt der MPU-401 ueber den der Karte,
 * genuegt es, wenn hw_ack 0 liefert, falls nur er es war - aud_irq leert
 * den Eingang immer. Eine Karte mit eigenem Anschluss (GUS) setzt AUD_MIDIRX
 * und schreibt mi_rx() und mi_ctl(an).
 *
 * Wiedergabe ueber Auto-Init-DMA in einem Puffer aus vier Abschnitten
 * (Interrupt je Abschnitt): der Schreiber fuellt reihum die Abschnitte vor
 * dem spielenden, gestartet wird mit zwei vollen; ist der naechste beim
 * Interrupt noch nicht voll, wird der Rest mit Stille aufgefuellt (kein
 * Knacken durch alte Daten). Vier statt zwei Teile, damit ein Schreiber,
 * der im selben Takt liefert wie die Karte spielt (virtuelle SB der DOS-
 * Boxen), nicht bei jedem kleinen Vorsprung warten muss.
 *
 * Formatwandlung (6.8): Programme duerfen jedes Format von 4000 bis 48000
 * Hz, 8/16 Bit, mono/stereo oeffnen; was die Karte nicht kann (Sound
 * Blaster vor dem SB16: nur 8 Bit), rechnet conv() beim Schreiben um.
 *
 * Aufnahme (6.6, docs/MULTIMEDIA.md): derselbe Puffer, Auto-Init-DMA in
 * die andere Richtung (Karte -> Speicher); der Interrupt meldet einen
 * vollen Abschnitt, AR_READ holt ab (wartet, bis einer da ist). Laeuft
 * der Leser nicht mit, wird der aelteste Abschnitt ueberschrieben.
 * Wiedergabe und Aufnahme schliessen sich aus.
 *
 * Gebaut mit -zu wie alle Treiber: SS ist der Kernelstack, also keine
 * Adressen lokaler Variablen weitergeben. Nur 286-Befehle (5.x).
 */
#ifndef AUDLIB_H
#define AUDLIB_H
#include "drvlib.h"
#include "../include/fapi_abi.h"
#include "drvinfo.h"
#ifndef DRV_SUSPEND                     /* 5.x: Kernel ohne APM-Schlaf und */
#define DRV_SUSPEND     8               /* MIDI-Eingang, Nummern wie 6.x   */
#define DRV_RESUME      9
#endif
#ifndef AR_MIDIIN
#define AR_MIDIIN       16
#define AR_MIDIREAD     17
#define AUDCAP_MIDIIN   0x40
#endif
#define HW_ITEXT                        /* gesucht wird nur beim Start    */
#include "chip/isadma.h"
#include "chip/opl.h"

#define BUFSZ   16384u
#define NSEG    4               /* Abschnitte des Puffers (Zweierpotenz) */
#define SEG     seg             /* Groesse eines Abschnitts       */
#define START   2               /* volle Abschnitte bis zum Start */
#define EV_AUD  1
#define FMTBITS(b) ((b) & ~(AUD_SMALL | AUD_NOWAIT))

#define AREQ ((struct aud_req __far *)MK_FP(req_sel, req_off))

void far_cpy(void __far *dst, const void __far *src, unsigned n);
#pragma aux far_cpy = "push ds" "mov ds,dx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__di __si __cx];
void far_set(void __far *dst, unsigned char v, unsigned n);
#pragma aux far_set = "rep stosb" __parm [__es __di] [__al] [__cx] __modify [__di __cx];
/* 32 / 16 Bit -> 16 Bit (Quotient muss passen) */
unsigned div32(unsigned long a, unsigned b);
#pragma aux div32 = "div bx" __parm [__dx __ax] [__bx] __value [__ax] __modify [__dx];

unsigned getf_cli(void);                /* Flags merken, CLI             */
#pragma aux getf_cli = "pushf" "pop ax" "cli" __value [__ax];
void setf(unsigned f);
#pragma aux setf = "push ax" "popf" __parm [__ax];

/* GUS: fertige Abschnitte in den Speicher der Karte bringen */
#ifndef AUD_SEGFULL
#define AUD_SEGFULL(k)  ((void)0)
#endif

/* Platz hinter dem Ring, auf 4 KB (PCI-Karten: Listen fuer die DMA) */
#ifndef AUD_EXTRA
#define AUD_EXTRA       0
#endif

struct afmt {
    unsigned rate;
    unsigned char ch, b16;              /* Kanaele; 1 = 16 Bit           */
};

static unsigned base, irq;
#ifdef AUD_MAIN
static unsigned adma;                   /* DMA-Kanal (AUD_MAIN)          */
#endif
static unsigned caps;                   /* AUDCAP_*                      */
#define OPL3    ((caps & AUDCAP_OPL3) != 0)
static unsigned bsel;                   /* Ringpuffer                    */
static unsigned long bphys;
static char line[128], name[64];

/* Wiedergabe: src = Format des Programms, cur = Format der Karte */
static struct afmt src, cur, want;
static unsigned seg = BUFSZ / NSEG;     /* AUD_SMALL: kurz (DOS-Boxen)   */
static unsigned char nowait;            /* AUD_NOWAIT: nie warten        */
static unsigned char cv_on;             /* src != cur: conv()            */
static unsigned char cv_swap;           /* Karte will rechts zuerst      */
static volatile unsigned char playing, play, fill, fill_full;
static volatile unsigned fill_off, irq_count, gen;
static unsigned char silence;
static struct afmt ci, co;              /* conv(): von, nach             */
/* Aufnahme */
static volatile unsigned char recording, rd_seg, rd_ready;
static volatile unsigned rd_off, rec_lost;

/* die Karte */
static int  hw_fmt(struct afmt *f, int rec);
static void hw_start(void);
static void hw_stop(void);
static int  hw_ack(void);
static int  hw_mixer(unsigned ch, unsigned v, unsigned *res);

/* Auftrag fuer den Kartenkern (chip/isasnd.h, chip/sb.h) */
#define AUD_RUN(p)  ((p)->phys = bphys, (p)->len = NSEG * SEG - 1, (p)->seg = SEG - 1, \
                     (p)->rate = cur.rate, (p)->ch = cur.ch, (p)->b16 = cur.b16, \
                     (p)->rec = recording)

/* Teiler von clk fuer Rate r und die Rate, die dabei herauskommt */
static unsigned divisor(unsigned long clk, unsigned r) { return div32(clk + (r >> 1), r); }

/* Aufnahme: v statt r gilt, wenn es hoechstens v / 2^sh daneben liegt -> 0 */
static int near_rate(unsigned r, unsigned v, unsigned sh)
{
    return (v > r ? v - r : r - v) > (v >> sh);
}

/* ---- Formatwandlung --------------------------------------------------
   Je Rahmen: lesen (vorzeichenbehaftet 16 Bit), Rate ueber einen Zaehler
   anpassen (zu viel: die letzten beiden mitteln, zu wenig: wiederholen),
   im Format der Karte ablegen. Halbe Rahmen am Ende eines Puffers und
   Rahmen, fuer die der Abschnitt keinen Platz mehr hat, bleiben fuer den
   naechsten Aufruf stehen. */
static unsigned cv_ph, cv_src, cv_dst;  /* Zaehler, halbe Raten          */
static int cv_l, cv_r;                  /* letzter Rahmen                */
static unsigned char cv_used;           /* ... ist schon ausgegeben      */
static unsigned char cv_b[4], cv_n;     /* angefangener Rahmen           */
static unsigned cv_out;                 /* abgelegte Bytes               */

static void cv_set(struct afmt *d, const struct afmt *s)
{
    d->rate = s->rate;
    d->ch = s->ch;
    d->b16 = s->b16;
}

static void cv_init(int rec)            /* rec: von der Karte ins Programm */
{
    cv_on = (unsigned char)(src.rate != cur.rate || src.ch != cur.ch || src.b16 != cur.b16 ||
                            (cv_swap && cur.ch == 2 && !rec));
    cv_set(&ci, rec ? &cur : &src);
    cv_set(&co, rec ? &src : &cur);
    cv_src = ci.rate >> 1;
    cv_dst = co.rate >> 1;
    cv_ph = 0;
    cv_l = cv_r = 0;
    cv_used = 1;
    cv_n = 0;
}

/* n Bytes ab s, Platz fuer room Bytes ab d -> verbrauchte, cv_out abgelegte */
static unsigned conv(const unsigned char __far *s, unsigned n,
                     unsigned char __far *d, unsigned room)
{
    unsigned fs = (unsigned)ci.ch << ci.b16, fd = (unsigned)co.ch << co.b16;
    unsigned used = 0, k;
    int l, r;
    const unsigned char __far *p;

    cv_out = 0;
    for (;;) {
        while (cv_ph >= cv_src) {               /* Rahmen faellig        */
            if (room - cv_out < fd)
                return used;
            l = cv_l;
            r = cv_r;
            if (co.ch == 1) {
                if (ci.ch == 2)
                    l = (l >> 1) + (r >> 1);
            } else if (cv_swap) {
                l = cv_r;
                r = cv_l;
            }
            if (co.b16) {
                *(int __far *)d = l;
                if (co.ch == 2)
                    ((int __far *)d)[1] = r;
            } else {
                d[0] = (unsigned char)(((unsigned)l >> 8) ^ 0x80);
                if (co.ch == 2)
                    d[1] = (unsigned char)(((unsigned)r >> 8) ^ 0x80);
            }
            d += fd;
            cv_out += fd;
            cv_ph -= cv_src;
            cv_used = 1;
        }
        if (cv_n || n - used < fs) {            /* Rahmen ueber die Grenze */
            for (k = cv_n; k < fs && used < n; k++)
                cv_b[k] = s[used++];
            cv_n = (unsigned char)k;
            if (k < fs)
                return used;
            cv_n = 0;
            p = (const unsigned char __far *)cv_b;
        } else {
            p = s + used;
            used += fs;
        }
        if (ci.b16) {
            l = *(const int __far *)p;
            r = ci.ch == 2 ? ((const int __far *)p)[1] : l;
        } else {
            l = (int)((unsigned)(p[0] ^ 0x80) << 8);
            r = ci.ch == 2 ? (int)((unsigned)(p[1] ^ 0x80) << 8) : l;
        }
        if (!cv_used) {                         /* uebersprungen: mitteln */
            l = (l >> 1) + (cv_l >> 1);
            r = (r >> 1) + (cv_r >> 1);
        }
        cv_l = l;
        cv_r = r;
        cv_used = 0;
        cv_ph += cv_dst;
    }
}

/* ---- Wiedergabe ----------------------------------------------------- */
static void start_play(void)
{
    hw_start();
    playing = 1;
    play = 0;                           /* fill/fill_off laufen weiter   */
}

static void stop_play(void)
{
    if (playing)
        hw_stop();
    playing = 0;
    play = 0;
    fill = 0;
    fill_off = 0;
    fill_full = 0;
    gen++;
    proc_run(EV_AUD);
}

static void mi_rx(void);
static void aud_irq(unsigned n)
{
    int k;
    if (n != irq) {                     /* eigener Interrupt der MPU-401 */
        mi_rx();                        /* (set_irq kennt je Treiber nur */
        return;                         /* eine Routine)                 */
    }
    k = hw_ack();
    mi_rx();                            /* MPU-401 am selben Interrupt   */
    if (!k)
        return;
    if (recording) {                    /* ein Abschnitt ist voll        */
        if (rd_ready < NSEG - 1)
            rd_ready++;
        else {                          /* Leser zu langsam: aeltester   */
            rd_seg = (unsigned char)((rd_seg + 1) & (NSEG - 1));    /* weg */
            rd_off = 0;
            rec_lost++;
        }
        irq_count++;
        proc_run(EV_AUD);
        return;
    }
    if (!playing)
        return;
    /* ein Abschnitt ist fertig, die DMA spielt den naechsten. War der
       Schreiber voll, wird der eben fertige frei; spielt die Karte jetzt
       den Abschnitt, den er gerade fuellt (zu spaet), Rest Stille (sonst
       klingen alte Daten nach) und weiter beim naechsten */
    play = (unsigned char)((play + 1) & (NSEG - 1));
    if (fill_full) {
        fill = (unsigned char)((fill + 1) & (NSEG - 1));
        fill_off = 0;
        fill_full = 0;
    } else if (fill == play) {
        far_set(MK_FP(bsel, fill * SEG + fill_off), silence, SEG - fill_off);
        AUD_SEGFULL(fill);
        fill = (unsigned char)((fill + 1) & (NSEG - 1));
        fill_off = 0;
    }
    irq_count++;
    proc_run(EV_AUD);
}

static void aud_write(struct aud_req __far *q)
{
    unsigned done = 0, n, out, my = gen;
    unsigned char nx, at;
    unsigned char __far *sp = MK_FP(q->sel, q->off);

    while (done < q->len) {
        if (gen != my)
            break;                      /* anderer Strom ist dran        */
        cli();
        if (fill_full && playing) {     /* warten, bis ein Abschnitt frei ist */
            if (nowait)
                break;                  /* DOS-Box: Rest verwerfen       */
            if (proc_block(EV_AUD, 150))        /* 4000 Hz, 8 Bit: 1,02 s */
                if (fill_full && gen == my)
                    break;              /* Karte steht: aufgeben         */
            continue;
        }
        sti();
        at = fill;
        out = SEG - fill_off;
        if (cv_on) {
            n = conv(sp + done, q->len - done, MK_FP(bsel, at * SEG + fill_off), out);
            out = cv_out;
        } else {
            n = out;
            if (n > q->len - done)
                n = q->len - done;
            far_cpy(MK_FP(bsel, at * SEG + fill_off), sp + done, n);
            out = n;
        }
        done += n;
        cli();
        if (fill != at) {               /* der Interrupt war schneller   */
            sti();                      /* und hat schon weitergeschaltet */
            continue;
        }
        fill_off += out;
        if (fill_off == SEG) {
            AUD_SEGFULL(fill);
            nx = (unsigned char)((fill + 1) & (NSEG - 1));
            if (playing && nx == play)
                fill_full = 1;          /* alles voll bis zum spielenden */
            else {
                fill = nx;
                fill_off = 0;
                if (!playing && fill == START)
                    start_play();       /* genug Vorlauf: los            */
            }
        }
        sti();
    }
    sti();
    q->result = done;
}

static void aud_drain(void)
{
    unsigned my = gen, wt, t, k;
    unsigned char nx;
    cli();
    if (!playing) {
        if (fill == 0 && fill_off == 0) {
            sti();
            return;
        }
        for (k = fill; k < NSEG; k++) {         /* Rest des Puffers Stille */
            far_set(MK_FP(bsel, k * SEG + fill_off), silence, SEG - fill_off);
            AUD_SEGFULL(k);
            fill_off = 0;
        }
        k = fill + 1;                           /* Abschnitte mit Daten  */
        fill = NSEG - 1;
        start_play();
        wt = irq_count + k;
    } else {
        k = (fill - play) & (NSEG - 1);         /* davor noch zu spielen */
        if (!fill_full) {                       /* Rest Stille           */
            far_set(MK_FP(bsel, fill * SEG + fill_off), silence, SEG - fill_off);
            AUD_SEGFULL(fill);
        }
        if (fill_off > 0 || fill_full) {
            k++;
            nx = (unsigned char)((fill + 1) & (NSEG - 1));
            if (nx != play) {                   /* dahinter keine alten  */
                far_set(MK_FP(bsel, nx * SEG), silence, SEG);   /* Daten */
                AUD_SEGFULL(nx);
            }
        }
        wt = irq_count + (k ? k : 1);
    }
    sti();
    t = devhlp(DH_TICKS, 0, 0, 0);
    for (;;) {
        cli();
        if ((int)(irq_count - wt) >= 0 || gen != my)
            break;
        if ((unsigned)(devhlp(DH_TICKS, 0, 0, 0) - t) > 500)
            break;                      /* hoechstens 5 s (4000 Hz: 4,1) */
        proc_block(EV_AUD, 50);
    }
    sti();
    if (gen == my)
        stop_play();
}

/* ---- Aufnahme ------------------------------------------------------- */
static void rec_stop(void)
{
    if (!recording)
        return;
    hw_stop();
    recording = 0;
    gen++;
    proc_run(EV_AUD);
}

static void rec_start(void)
{
    rd_seg = 0;
    rd_off = 0;
    rd_ready = 0;
    rec_lost = 0;
    recording = 1;
    hw_start();
}

/* volle Abschnitte abholen: wartet auf den ersten, nimmt dann, was da ist.
   Mit AUD_RECCONV (Karten mit festem Aufnahmeformat) rechnet conv() um */
static void rec_read(struct aud_req __far *q)
{
    unsigned done = 0, n, out, my = gen;
    unsigned char __far *dst = MK_FP(q->sel, q->off);
    unsigned o;
    unsigned char at;
    while (done < q->len && recording && gen == my) {
        cli();
        if (!rd_ready) {
            if (done)
                break;
            if (proc_block(EV_AUD, 150) && !rd_ready)
                break;                  /* Karte liefert nichts          */
            continue;
        }
        at = rd_seg;
        o = rd_off;
        sti();
        n = SEG - o;
#ifdef AUD_RECCONV
        if (cv_on) {
            n = conv(MK_FP(bsel, at * SEG + o), n, dst + done, q->len - done);
            out = cv_out;
            if (!n && !out)
                break;                  /* kein Platz fuer einen Rahmen  */
        } else
#endif
        {
            if (n > q->len - done)
                n = q->len - done;
            far_cpy(dst + done, MK_FP(bsel, at * SEG + o), n);
            out = n;
        }
        cli();
        if (rd_seg != at || gen != my) {    /* der Interrupt war schneller: */
            sti();                      /* dieser Abschnitt ist verloren  */
            continue;                   /* und schon gezaehlt             */
        }
        done += out;
        rd_off += n;
        if (rd_off >= SEG) {
            rd_off = 0;
            rd_seg = (unsigned char)((rd_seg + 1) & (NSEG - 1));
            rd_ready--;
        }
        sti();
    }
    sti();
    q->result = done;
}

/* ---- Format ---------------------------------------------------------- */
static int afmt_eq(const struct afmt *a, const struct afmt *b)
{
    return a->rate == b->rate && a->ch == b->ch && a->b16 == b->b16;
}

/* Rate, Kanaele, Bits -> want, was die Karte daraus macht; 0 = geht */
static int fmt_want(unsigned r, unsigned c, unsigned b, int rec)
{
    static struct afmt f;
    b = FMTBITS(b);
    if (r < 4000 || r > 48000u || (c != 1 && c != 2) || (b != 8 && b != 16))
        return -1;
    f.rate = want.rate = r;
    f.ch = want.ch = (unsigned char)c;
    f.b16 = want.b16 = (unsigned char)(b == 16);
    if (hw_fmt(&want, rec))
        return -1;
#ifdef AUD_RECCONV
    return 0;
#else
    return rec && !afmt_eq(&f, &want) ? -1 : 0;
#endif
}

/* Format uebernehmen, Laenge der Abschnitte festlegen */
static void fmt_set(struct aud_req __far *q, int rec)
{
    src.rate = q->a1;
    src.ch = (unsigned char)q->a2;
    src.b16 = (unsigned char)(FMTBITS(q->a3) == 16);
    cur.rate = want.rate;
    cur.ch = want.ch;
    cur.b16 = want.b16;
    nowait = (unsigned char)((q->a3 & AUD_NOWAIT) != 0);
    silence = cur.b16 ? 0 : 0x80;
    seg = BUFSZ / NSEG;
    if (q->a3 & AUD_SMALL) {            /* etwa 1/32 s je Abschnitt      */
        seg = (cur.rate >> 5) * cur.ch << cur.b16;
        seg = (seg + 15) & ~15u;
        if (seg < 256)
            seg = 256;
        if (seg > BUFSZ / NSEG)
            seg = BUFSZ / NSEG;
    }
    cv_init(rec);
}

/* ---- MIDI (MPU-401 im UART-Betrieb) ---------------------------------- */
static unsigned mpu = 0x330;

static void mi_put(unsigned char b);
static void midi_w(unsigned char v)
{
    static unsigned char b;
    unsigned n;
    for (n = 0; n < 30000u; n++) {
        cli();                          /* Eingang leeren, nicht vom IRQ */
        if (mpu_r(mpu, &b))             /* gestoert                      */
            mi_put(b);
        sti();
        if (mpu_w(mpu, v))
            return;
    }
}

/* ---- MIDI-Eingang (6.8) ------------------------------------------------
   Ring aus 512 Byte: der Interrupt (oder AR_MIDIREAD selbst, wenn die MPU
   keinen hat) legt ab, AR_MIDIREAD holt. Eine MPU-401 ohne FIFO haelt nur
   ein Byte (320 us) - ohne Interrupt gehen dann schnelle Folgen verloren. */
#define MIBUF   512
static unsigned char mi_buf[MIBUF];
static volatile unsigned mi_h, mi_t, mi_lost;
static volatile unsigned char mi_on;
static unsigned mpu_irq;                /* eigener Interrupt (/P)         */

static void mi_put(unsigned char b)
{
    unsigned n = (mi_h + 1) & (MIBUF - 1);
    if (!mi_on)
        return;
    if (n == mi_t) {
        mi_lost++;
        return;
    }
    mi_buf[mi_h] = b;
    mi_h = n;
}

#ifdef AUD_MIDIRX
static void mi_rx(void);
static void mi_ctl(int on);
#else
#define mi_ctl(on)      ((void)0)
static void mi_rx(void)
{
    static unsigned char b;
    unsigned n;
    if (caps & AUDCAP_MPU401)
        for (n = 0; n < 256 && mpu_r(mpu, &b); n++)
            mi_put(b);
}
#endif

static void mi_read(struct aud_req __far *q)
{
    unsigned char __far *d = MK_FP(q->sel, q->off);
    unsigned k;
    cli();
    mi_rx();
    sti();
    for (k = 0; k < q->len && mi_t != mi_h; k++) {
        d[k] = mi_buf[mi_t];
        mi_t = (mi_t + 1) & (MIBUF - 1);
    }
    q->result = k;
}

/* ---- Auftraege (Ton-DDI) --------------------------------------------- */
#ifndef AUD_SYNTH                       /* eigener Synthesizer (AWE)     */
#define syn_on()        0
#define syn_midi(b)     ((void)0)
#define syn_reset()     ((void)0)
#define syn_cmd(q)      1
#define syn_bye()       ((void)0)
#endif

static unsigned mix_res;

static void audio(void)
{
    struct aud_req __far *q = AREQ;
    unsigned k;

    q->status = DRV_OK;
    if (!(caps & AUDCAP_PCM) && q->fn <= AR_STOP) {
        q->status = DRV_ERR_CMD;
        return;
    }
    switch (q->fn) {
    case AR_CHECK:
        if (fmt_want(q->a1, q->a2, q->a3, 0))
            q->status = DRV_ERR_CMD;
        break;
    case AR_START:
        rec_stop();
        stop_play();
        if (fmt_want(q->a1, q->a2, q->a3, 0)) {
            q->status = DRV_ERR_CMD;
            break;
        }
        fmt_set(q, 0);
        break;
    case AR_WRITE:
        aud_write(q);
        break;
    case AR_DRAIN:
        aud_drain();
        break;
    case AR_STOP:
        stop_play();
        break;
    case AR_RECSTART:
        rec_stop();
        if (!(caps & AUDCAP_REC) || fmt_want(q->a1, q->a2, q->a3, 1)) {
            q->status = DRV_ERR_CMD;
            break;
        }
        stop_play();
        fmt_set(q, 1);
        rec_start();
        break;
    case AR_READ:
        rec_read(q);
        break;
    case AR_RECSTOP:
        q->result = rec_lost;
        rec_stop();
        break;
    case AR_MIXER:
        cli();                          /* Indexregister teilt sich der IRQ */
        if (hw_mixer(q->a1, q->a2, &mix_res))
            q->status = DRV_ERR_CMD;
        sti();
        q->result = mix_res;
        break;
    case AR_CAPS:                       /* mit Bank: MIDI geht auch ohne MPU */
        q->result = caps | (syn_on() ? AUDCAP_MPU401 : 0);
        break;
    case AR_FMWRITE: {
        struct fapi_fmreg __far *f = MK_FP(q->sel, q->off);
        if (!(caps & (AUDCAP_OPL2 | AUDCAP_OPL3))) {
            q->status = DRV_ERR_CMD;
            break;
        }
        for (k = 0; k < q->len; k++)
            if (f[k].reg < 0x100 || (caps & AUDCAP_OPL3))
                opl_w(f[k].reg & 0x1FF, f[k].val, OPL3);
        break;
    }
    case AR_FMRESET:
        if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3))
            opl_reset(OPL3);
        break;
    case AR_AWE:
        if (syn_cmd(q))
            q->status = DRV_ERR_CMD;
        break;
    case AR_MIDIWRITE: {
        unsigned char __far *m = MK_FP(q->sel, q->off);
        if (syn_on() == 1) {            /* Wavetable der AWE             */
            for (k = 0; k < q->len; k++)
                syn_midi(m[k]);
            break;
        }
        if (!(caps & AUDCAP_MPU401)) {
            q->status = DRV_ERR_CMD;
            break;
        }
        for (k = 0; k < q->len; k++)
            midi_w(m[k]);
        break;
    }
    case AR_MIDIRESET:
        syn_reset();
        if (caps & AUDCAP_MPU401)
            for (k = 0; k < 16; k++) {
                midi_w((unsigned char)(0xB0 | k));
                midi_w(123);            /* alle Noten aus                */
                midi_w(0);
                midi_w(121);            /* Controller zurueck            */
                midi_w(0);
            }
        break;
    case AR_MIDIIN:
        if (!(caps & AUDCAP_MIDIIN)) {
            q->status = DRV_ERR_CMD;
            break;
        }
        cli();
        mi_on = 0;
        mi_rx();                        /* Altes weg                     */
        q->result = mi_lost;
        mi_h = mi_t = mi_lost = 0;
        mi_on = (unsigned char)(q->a1 != 0);
        mi_ctl(mi_on);
        sti();
        break;
    case AR_MIDIREAD:
        if (!mi_on)
            q->status = DRV_ERR_CMD;
        else
            mi_read(q);
        break;
    case AR_INFO: {
        char __far *d = MK_FP(q->sel, q->off);
        for (k = 0; name[k] && k < 63; k++)
            d[k] = name[k];
        d[k] = 0;
        break;
    }
    default:
        q->status = DRV_ERR_CMD;
    }
}

/* ---- Initialisierung ------------------------------------------------ */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned hexval(const char __far *p)
{
    unsigned v = 0;
    for (;; p++) {
        if (*p >= '0' && *p <= '9') v = v * 16 + (*p - '0');
        else if (*p >= 'a' && *p <= 'f') v = v * 16 + (*p - 'a' + 10);
        else if (*p >= 'A' && *p <= 'F') v = v * 16 + (*p - 'A' + 10);
        else return v;
    }
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned decval(const char __far *p)
{
    unsigned v = 0;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (*p++ - '0');
    return v;
}
#pragma code_seg("_TEXT", "CODE")

/* Argument /X:wert oder (wie BLASTER) Xwert suchen -> Zeiger auf den Wert */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const char __far *arg(const char __far *s, char key)
{
    const char __far *a;
    for (a = s; *a; a++)
        if ((a[0] == key || a[0] == key + 32) &&
            (a == s || a[-1] == ' ' || a[-1] == '/' || a[-1] == '\t') &&
            (a[1] == ':' || a[1] == '=' || (a[1] >= '0' && a[1] <= '9'))) {
            /* nur /A:220, A220 - nicht /AWETEST */
            a++;
            if (*a == ':' || *a == '=')
                a++;
            return a;
        }
    return 0;
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Hat sich schon ein anderer Tontreiber gemeldet? Der zuerst geladene
   gilt (DH_AUDREG mit BX = 1 fragt nur, ab 6.8) */
static int aud_other(void)
{
    if (!devhlp(DH_AUDREG, 0, 1, 0))
        return 0;
    dputs(AUD_NAME ": ein anderer Tontreiber ist schon geladen\n");
    return 1;
}

/* Ringpuffer fuer die DMA holen */
static int aud_buf(void)
{
    bsel = devhlp(DH_DMABUF, 0, BUFSZ + AUD_EXTRA, (unsigned)&bphys);
    if (bsel)
        return 0;
    dputs(AUD_NAME ": kein Speicher f\x81r den DMA-Puffer\n");
    return -1;
}

/* FM und MIDI suchen: /NOFM, /NOMPU, /M:330, /P:9 (eigener Interrupt der
   MPU-401, nur fuer den Eingang) */
#ifndef AUD_NOFM
static void aud_fm_init(struct drv_req __far *r)
{
    unsigned o;
    if (!has_opt(r->args, "NOFM") && (o = opl_detect()) != 0) {
        caps |= o == 3 ? AUDCAP_OPL3 : AUDCAP_OPL2;
        opl_reset(OPL3);
    }
}
#endif

#ifndef AUD_NOMPU
static void aud_mpu_init(struct drv_req __far *r)
{
    const char __far *a;
    if ((a = arg(r->args, 'M')) != 0)
        mpu = hexval(a);
    if (!has_opt(r->args, "NOMPU") && mpu_detect(mpu))
        caps |= AUDCAP_MPU401 | AUDCAP_MIDIIN;
    if ((caps & AUDCAP_MPU401) && (a = arg(r->args, 'P')) != 0) {
        mpu_irq = decval(a);
        if (mpu_irq == 2)
            mpu_irq = 9;
        if (mpu_irq != irq && set_irq(mpu_irq, aud_irq)) {
            dputs(AUD_NAME ": Interrupt der MPU-401 belegt oder ung\x81ltig (/P)\n");
            mpu_irq = 0;
        }
    }
}
#endif

/* Belegung melden, FM/MIDI anzeigen, als Tongeraet anmelden */
static void aud_done(struct drv_req __far *r)
{
    char *p;
    if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3))
        claim(RES_IO, 0x388, 4);
    if (caps & AUDCAP_MPU401)
        claim(RES_IO, mpu, 2);
    if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3 | AUDCAP_MPU401)) {
        p = scat(line, "  ");
        if (caps & AUDCAP_OPL3)
            p = scat(p, "FM-Synthese OPL3 an 388h");
        else if (caps & AUDCAP_OPL2)
            p = scat(p, "FM-Synthese OPL2 (AdLib) an 388h");
        if (caps & AUDCAP_MPU401) {
            if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3))
                p = scat(p, ", ");
            p = scat(p, "MIDI MPU-401 an ");
            p = hex(p, mpu, 3);
            p = scat(p, "h");
            if (mpu_irq) {
                p = scat(p, ", IRQ ");
                p = udec(p, mpu_irq);
            }
        }
        scat(p, "\n");
        dputs(line);
    }
    if (devhlp(DH_AUDREG, 0, 0, 0))
        dputs(AUD_NAME ": Ton ist gerade in Benutzung\n");
    else
        r->status = DRV_OK;
}

#ifndef AUD_PCI
/* "  Name an 220h, IRQ 5, DMA 1[/5]" */
static void aud_line(unsigned d1, unsigned d2)
{
    char *p = scat(line, "  ");
    p = scat(p, name);
    p = scat(p, " an ");
    p = hex(p, base, 3);
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, ", DMA ");
    p = udec(p, d1);
    if (d2) {
        p = scat(p, "/");
        p = udec(p, d2);
    }
    scat(p, "\n");
    dputs(line);
}
#endif
#pragma code_seg("_TEXT", "CODE")

#ifndef AUD_PCI
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* IRQs der PCI-Geraete als Bitmaske: dort teilt eine ISA-Karte nicht */
static unsigned pci_irqs(void)
{
    unsigned n, loc, i, m = 0;
    for (n = 0; n < 32; n++) {
        loc = pci_find(0xFFFF, 0xFFFF, n);
        if (loc == 0xFFFF)
            break;
        i = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        if (i && i < 16)
            m |= 1u << i;
    }
    return m;
}
#pragma code_seg("_TEXT", "CODE")
#endif

#ifdef AUD_MAIN
#ifdef AUD_PCI
/* ---- PCI-Karten (#define AUD_PCI, 6.9) ----------------------------------
   Eigene Busmaster-DMA, Interrupt geteilt. Dazu passt AUD_RECCONV, denn die
   Karten nehmen meist nur 16 Bit stereo auf.
     hw_probe(r)  sucht mit aud_pci() und setzt name und caps
     hw_setup()   wie bei ISA; warten mit aud_pause(), hw_dead = 1: geht nicht */
static unsigned ploc = 0xFFFF, pdev;    /* Platz, Geraetekennung         */
static unsigned long pbar;              /* BAR 0, wie sie dasteht        */
static unsigned char hw_dead;           /* setzt hw_setup: Karte antwortet nicht */

/* n Takte zu 10 ms; ohne Interrupts steht der Takt, dann ueber Port 61h */
int aud_if(void);
#pragma aux aud_if = "pushf" "pop ax" "and ax,200h" __value [__ax];
static void aud_pause(unsigned n)
{
    unsigned t = devhlp(DH_TICKS, 0, 0, 0), k;
    if (aud_if()) {
        while ((unsigned)(devhlp(DH_TICKS, 0, 0, 0) - t) <= n)
            ;
        return;
    }
    while (n--)
        for (k = 0; k < 10000; k++)
            (void)inp(0x61);
}

/* x / d mit 32 Bit Ergebnis */
static unsigned long aud_div(unsigned long x, unsigned d)
{
    unsigned long h = hw_div16(x >> 16, d);
    return h << 16 | (unsigned)hw_div16(h & 0xFFFF0000UL | (unsigned)x, d);
}

/* Ports, Speicher und Busmaster an, auch nach dem Schlaf */
static void aud_pcion(void)
{
    pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) | 7, 2);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* ids: Paare Hersteller, Geraet, 0 am Ende. ports = Zahl der Ports an BAR 0,
   0 = sie liegt im Speicher -> 0 = gefunden (ploc, pdev, pbar, base, irq) */
static int aud_pci(const unsigned *ids, unsigned ports)
{
    unsigned i;
    for (i = 0; ids[i]; i += 2)
        if ((ploc = pci_find(ids[i], ids[i + 1], 0)) != 0xFFFF)
            break;
    if (!ids[i]) {
        dputs(AUD_NAME ": keine passende PCI-Karte gefunden\n");
        return -1;
    }
    pdev = ids[i + 1];
    pbar = pci_rd(ploc, 0x10);
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    if (ports) {
        base = (unsigned)pbar & 0xFFFC;
        if (!(pbar & 1) || !base) {
            dputs(AUD_NAME ": das BIOS hat der Karte keine Ports gegeben\n");
            return -1;
        }
    }
    if (!irq || irq > 15) {
        dputs(AUD_NAME ": das BIOS hat der Karte keinen IRQ gegeben\n");
        return -1;
    }
    if (ports ? claim(RES_IO, base, ports) : claim(RES_PCI, ploc, 1)) {
        dputs(AUD_NAME ": die Karte geh\x94rt schon einem anderen Treiber\n");
        return -1;
    }
    aud_pcion();
    return 0;
}

/* "  Name (00:0A) an E400h, IRQ 11" */
static void aud_line(void)
{
    char *p = scat(line, "  ");
    p = scat(p, name);
    p = scat(p, " (");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ")");
    if (base) {
        p = scat(p, " an ");
        p = hex(p, base, 4);
        p = scat(p, "h");
    }
    p = scat(p, ", IRQ ");
    p = udec(p, irq);
    scat(p, "\n");
    dputs(line);
}
#pragma code_seg("_TEXT", "CODE")
#else
/* IRQ und DMA einer frei einstellbaren Karte waehlen: /I und /D gelten
   immer, sonst das erste Freie aus den Listen (0 am Ende; DMA-Kanal + 1),
   PCI-Interrupts meidend -> irq, adma; nicht 0 = nichts frei (gemeldet) */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int aud_res(struct drv_req __far *r, const unsigned char *irqs, const unsigned char *dmas)
{
    const char __far *a;
    unsigned i, busy = pci_irqs(), fix;

    fix = 0xFF;
    if ((a = arg(r->args, 'D')) != 0)
        fix = decval(a);
    for (i = 0; dmas[i]; i++)
        if ((fix == 0xFF || dmas[i] - 1 == fix) && !claim(RES_DMA, dmas[i] - 1, 1))
            break;
    if (!dmas[i]) {
        dputs(AUD_NAME ": DMA-Kanal belegt oder ung\x81ltig (/D)\n");
        return -1;
    }
    adma = dmas[i] - 1;
    fix = 0;
    if ((a = arg(r->args, 'I')) != 0) {
        fix = decval(a);
        if (fix == 2)
            fix = 9;
        busy = 0;
    }
    for (i = 0; irqs[i]; i++)
        if ((!fix || irqs[i] == fix) && !(busy & (1u << irqs[i])) && !set_irq(irqs[i], aud_irq))
            break;
    if (!irqs[i]) {
        dputs(AUD_NAME ": IRQ belegt oder ung\x81ltig (/I)\n");
        return -1;
    }
    irq = irqs[i];
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
#endif

/* ---- Rahmen fuer Karten ohne eigenen strategy() ------------------------
   #define AUD_MAIN vor dem Einbinden; die Karte schreibt dann noch
     int  hw_probe(struct drv_req __far *r)   suchen, aud_res(), name, caps;
                                              nicht 0 = nicht da (gemeldet)
     void hw_setup(void)                      Karte einrichten (auch nach
                                              dem Schlaf), still            */
static int  hw_probe(struct drv_req __far *r);
static void hw_setup(void);

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
#if defined AUD_PCI && !defined AUD_NOMPU
    unsigned fl;
#endif

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (aud_other() || hw_probe(r) || aud_buf())
        return;
    hw_setup();
#ifdef AUD_PCI
    if (hw_dead) {
        dputs(AUD_NAME ": die Karte antwortet nicht\n");
        return;
    }
#ifndef AUD_NOFM
    aud_fm_init(r);
#endif
#ifndef AUD_NOMPU
    /* die Antworten der MPU-401 halten den Interrupt fest: suchen, bevor er
       freigegeben ist, und ohne Interrupts, falls er geteilt ist */
    fl = getf_cli();
    aud_mpu_init(r);
    setf(fl);
#endif
    if (set_irq(irq | IRQ_SHARE, aud_irq)) {    /* erst jetzt: die Karte ist still */
        dputs(AUD_NAME ": IRQ belegt\n");
        return;
    }
    aud_line();
#else
    aud_line(adma, 0);
#ifndef AUD_NOFM
    aud_fm_init(r);
#endif
#ifndef AUD_NOMPU
    aud_mpu_init(r);
#endif
#endif
    aud_done(r);
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
#ifdef AUD_PCI
        drv_info_put(r, DRVC_AUDIO, DRVB_PCI, DRVF_IRQ | DRVF_DMA | DRVF_DEINIT, name,
                     base, irq, 0xFF, ploc);
#else
        drv_info_put(r, DRVC_AUDIO, DRVB_ISA, DRVF_IRQ | DRVF_DMA | DRVF_DEINIT, name,
                     base, irq, adma, 0xFFFF);
#endif
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_AUDIO:
        audio();
        break;
    case DRV_SUSPEND:
    case DRV_DEINIT:                    /* DEVLOAD /U: alles still        */
        rec_stop();
        stop_play();
        if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3))
            opl_reset(OPL3);
        syn_reset();
        if (r->cmd == DRV_DEINIT)
            syn_bye();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
#ifdef AUD_PCI
        aud_pcion();
#endif
        hw_setup();
        if (caps & (AUDCAP_OPL2 | AUDCAP_OPL3))
            opl_reset(OPL3);
        if (caps & AUDCAP_MPU401)
            outp(mpu + 1, 0x3F);        /* wieder UART-Betrieb            */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
#endif

#endif
