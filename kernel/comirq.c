/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - serielle Anschluesse COM1 bis COM4 (8250 bis 16550) mit
 * Empfang ueber den Interrupt (docs/TREIBER.md "Serielle Anschluesse").
 * KTEXT5; bis 6.7 fragte com_io in kernel.c nur ab: ein 8250 haelt ein
 * Zeichen, bei 9600 Baud also 1 ms - mit mehreren Tasks ging beim Empfang
 * fast alles verloren.
 *
 * Solange ein Programm den Anschluss offen hat, sammelt comi_isr in einem
 * Ring von 4 KB (eigenes Kernelsegment, erst beim ersten Oeffnen geholt)
 * und ein 16550 seine Warteschlange. Kommt der Interrupt nicht an (Karte auf
 * einer anderen Leitung), holt der Leser selbst ab wie frueher. Senden
 * bleibt Abfrage: da geht nichts verloren.
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "ifs.h"
#include "k2.h"
#include "task.h"

void __far kf_yield(void);              /* kernel.c                      */
extern unsigned short bios_ports[7];
extern unsigned pic_mask;               /* gesetztes Bit = IRQ gesperrt  */
extern unsigned short irq_hoff[48], irq_hcs[48], irq_hds[48];

#define RING 4096u
static struct {
    unsigned sel;                       /* Ring, 0 = noch keiner         */
    volatile unsigned in, out;          /* in == out: leer               */
    unsigned char opens, retry;         /* retry wie fapi_comcfg         */
    unsigned char fifo;                 /* 16550A: 16 Zeichen            */
    unsigned char mcr;
    volatile unsigned char lost;        /* LSR-Fehlerbits seit der letzten Abfrage */
} cm[4];

#define IRQ_OF(n) ((n) & 1 ? 3 : 4)
/* Leitung von einem Treiber belegt (Maus, Netzkarte)? */
static int busy(unsigned n)
{
    unsigned i = IRQ_OF(n);
    return irq_hcs[i] && irq_hcs[i] != KCODE5;
}

/* alles, was da ist, in den Ring; nur mit gesperrten Interrupts */
static void drain(unsigned n)
{
    unsigned base = bios_ports[n], nx, i;
    unsigned char s, c;
    unsigned char __far *r = MK_FP(cm[n].sel, 0);

    for (i = 0; i < 64 && ((s = inb(base + 5)) & 1) && s != 0xFF; i++) {
        cm[n].lost |= s & 0x1E;
        c = inb(base);
        nx = (cm[n].in + 1) & (RING - 1);
        if (nx == cm[n].out)
            cm[n].lost |= 2;            /* voll: wie Ueberlauf           */
        else {
            r[cm[n].in] = c;
            cm[n].in = nx;
        }
    }
    /* RTS/CTS: Gegenstelle anhalten, solange der Ring drei viertel voll ist */
    if ((cm[n].retry & 4) && (cm[n].mcr & 2) &&
        ((cm[n].in - cm[n].out) & (RING - 1)) > RING / 4 * 3) {
        cm[n].mcr &= ~2;
        outb(base + 4, cm[n].mcr);
    }
}

static void __far comi_isr(unsigned irq)
{
    unsigned n, again, k = 0;
    /* die Leitung ist flankengesteuert: erst gehen, wenn beide Anschluesse
       nichts mehr melden, sonst kommt kein weiterer Interrupt */
    do {
        again = 0;
        for (n = irq == 3; n < 4; n += 2)
            if (cm[n].opens && cm[n].sel && !(inb(bios_ports[n] + 2) & 1)) {
                drain(n);
                inb(bios_ports[n] + 6);
                again = 1;
            }
    } while (again && ++k < 32);
}

/* -> 0 oder FAPI-Fehler */
unsigned __far comi_open(unsigned n)
{
    unsigned base = bios_ports[n], i = IRQ_OF(n), f;

    if (!base)
        return FAPI_ERROR;
    if (busy(n))
        return FAPI_ERR_INUSE;
    if (cm[n].opens++)
        return 0;
    if (!cm[n].sel && !(cm[n].sel = kseg_alloc(RING)))
        return 0;                       /* kein Speicher: Abfrage        */
    cm[n].in = cm[n].out = 0;
    cm[n].lost = 0;
    /* Warteschlange an, Interrupt ab 8 Zeichen; ist sie es noch vom letzten
       Mal, bleibt liegen, was zwischendurch kam */
    outb(base + 2, (inb(base + 2) & 0xC0) == 0xC0 ? 0x81 : 0x87);
    cm[n].fifo = (inb(base + 2) & 0xC0) == 0xC0;
    if (!cm[n].fifo)
        outb(base + 2, 0);
    f = irq_off();
    irq_hoff[i] = (unsigned)comi_isr;
    irq_hds[i] = KDATA;
    irq_hcs[i] = KCODE5;
    pic_mask &= ~(1u << i);
    outb(0x21, pic_mask & 0xFF);
    cm[n].mcr = 0x0B;                   /* DTR, RTS, OUT2 = Leitung frei */
    outb(base + 4, 0x0B);
    outb(base + 3, inb(base + 3) & 0x7F);
    outb(base + 1, 1);                  /* Empfang                       */
    drain(n);
    irq_restore(f);
    return 0;
}

void __far comi_close(unsigned n)
{
    unsigned base = bios_ports[n], f;

    if (!cm[n].opens || --cm[n].opens)
        return;
    cm[n].retry &= 1;                   /* nur MODE ...,P bleibt         */
    if (!cm[n].sel)
        return;
    f = irq_off();
    outb(base + 1, 0);
    outb(base + 4, 3);
    if (!cm[n ^ 2].opens) {
        irq_hcs[IRQ_OF(n)] = 0;
        pic_mask |= 1u << IRQ_OF(n);
        outb(0x21, pic_mask & 0xFF);
    }
    irq_restore(f);
    /* die Warteschlange bleibt an, bis alles gesendet ist: aus loescht sie */
}

/* -> Bytes, -1 = nicht bereit. Senden gibt nach 30 s auf (MODE ...,P: nie),
   Lesen wartet bis 5 s auf das erste Zeichen und liefert, was da ist */
int __far comi_io(unsigned n, unsigned sel, unsigned off, unsigned len, int write)
{
    unsigned base = bios_ports[n], i = 0, spin = 0, k, f;
    unsigned char __far *p = MK_FP(sel, off);
    unsigned char __far *r = MK_FP(cm[n].sel, 0);
    unsigned long t0 = get_ticks();

    while (i < len) {
        if (write) {
            if ((inb(base + 5) & 0x20) && (!(cm[n].retry & 4) || (inb(base + 6) & 0x10))) {
                for (k = cm[n].fifo ? 16 : 1; k && i < len; k--)
                    outb(base, p[i++]);
                spin = 0;
                t0 = get_ticks();
                continue;
            }
        } else if (cm[n].sel) {
            f = irq_off();
            if (cm[n].in == cm[n].out)
                drain(n);
            irq_restore(f);
            while (i < len && cm[n].in != cm[n].out) {
                p[i++] = r[cm[n].out];
                cm[n].out = (cm[n].out + 1) & (RING - 1);
            }
            f = irq_off();
            if (!(cm[n].mcr & 2) && ((cm[n].in - cm[n].out) & (RING - 1)) < RING / 4) {
                cm[n].mcr |= 2;
                outb(base + 4, cm[n].mcr);
            }
            irq_restore(f);
        } else if (inb(base + 5) & 1)
            p[i++] = inb(base);
        if (!write && i >= len)
            break;
        if (++spin > 100 || (!write && i)) {
            if (!write && i)
                return (int)i;          /* gelesen, was da war           */
            if (get_ticks() - t0 > (write ? 3000UL : (cm[n].retry & 2) ? 0UL : 500UL) &&
                (!write || !(cm[n].retry & 1)))
                return i ? (int)i : (write ? -1 : 0);
            kf_yield();
            spin = 0;
        }
    }
    return (int)len;
}

/* FAPI_COMCTL fuer COM1-4 */
unsigned __far comi_ctl(unsigned n, unsigned sel, unsigned off, int set)
{
    struct fapi_comcfg __far *cf = MK_FP(sel, off);
    unsigned base = bios_ports[n], lcr, f;

    if (!base || (set == 1 && !cf->divisor))
        return FAPI_ERROR;
    if (busy(n))
        return FAPI_ERR_INUSE;
    f = irq_off();                      /* DLAB: der Interrupt laese den Teiler */
    if (set == COM_LINES) {
        cm[n].mcr = cm[n].mcr & ~3 | cf->lcr & 3;
        outb(base + 4, cm[n].mcr);
        outb(base + 3, inb(base + 3) & 0x3F | (cf->lcr & COM_BREAK ? 0x40 : 0));
    } else if (set) {
        outb(base + 3, (cf->lcr & 0x3F) | 0x80);
        outb(base, cf->divisor & 0xFF);
        outb(base + 1, cf->divisor >> 8);
        outb(base + 3, cf->lcr & 0x3F);
        cm[n].retry = cf->retry;
        cm[n].mcr = cm[n].opens && cm[n].sel ? 0x0B : 3;    /* DTR, RTS  */
        outb(base + 4, cm[n].mcr);
    }
    lcr = inb(base + 3);                /* zuruecklesen                  */
    outb(base + 3, lcr | 0x80);
    cf->divisor = inb(base) | ((unsigned)inb(base + 1) << 8);
    outb(base + 3, lcr & 0x7F);
    cf->lcr = (unsigned char)(lcr & 0x7F);
    cf->retry = cm[n].retry;
    cf->lsr = (unsigned char)(inb(base + 5) | cm[n].lost);
    cm[n].lost = 0;
    if (cm[n].in != cm[n].out)
        cf->lsr |= 1;
    cf->msr = (unsigned char)inb(base + 6);
    cf->base = base;
    irq_restore(f);
    return 0;
}
