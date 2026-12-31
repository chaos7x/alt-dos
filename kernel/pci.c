/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.9 - PCI fuer Treiber und SETUP, geteilte Interrupts (KTEXT3).
 *
 * Aus main (kernel/bus.c, irq_set in apm.c), verkleinert: nur Mechanismus 1
 * (CF8h/CFCh), keine Belegungsliste. PCI gibt es erst ab dem 386, meist in
 * virtuellen Maschinen; auf dem 286 kehrt pci_init sofort zurueck und
 * alle Aufrufe antworten wie frueher "kein PCI".
 *
 * Der Konfigurationsraum will Zugriffe mit 32 Bit. Die wenigen 386-Befehle
 * stehen als Vorsatz 66h vor 286-Befehlen und laufen nur nach der Pruefung
 * auf einen 386. Sie erhalten die oberen Haelften aller Register: weder
 * Taskwechsel noch IRQ-Eintritt sichern sie auf 5.x (Win16-Programme mit
 * 386-Code benutzen sie).
 */
#include "kern.h"
#include "../include/drv.h"
#include "../include/fapi_abi.h"
#include "k2.h"

extern unsigned char cpu_386;

static unsigned long p_inl(unsigned port);
#pragma aux p_inl = 0x66 "push cx" 0x66 "mov cx,ax" 0x66 "in ax,dx" \
    0x66 "xchg cx,ax" "mov ax,cx" 0x66 0xC1 0xE9 0x10 "mov dx,cx" 0x66 "pop cx" \
    __parm [__dx] __value [__dx __ax] __modify __exact [__ax __dx];
static void p_outl(unsigned port, unsigned lo, unsigned hi);
#pragma aux p_outl = 0x66 "push bx" 0x66 0xC1 0xE3 0x10 "mov bx,ax" \
    0x66 "xchg ax,bx" 0x66 "out dx,ax" 0x66 "xchg ax,bx" 0x66 "pop bx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];

#define NPCI    32
static struct fapi_pcidev pci_tab[NPCI];
static unsigned npci;
static unsigned char pci_ok;
static unsigned char pci_own[NPCI];     /* Treiber + 1 (DH_CLAIM, RES_PCI) */

static void cfg_addr(unsigned loc, unsigned reg)
{
    p_outl(0xCF8, ((loc & 0xFF) << 8) | (reg & 0xFC), 0x8000 | (loc >> 8));
}

static unsigned long pci_read(unsigned loc, unsigned reg)
{
    unsigned long v;
    unsigned f = irq_off();             /* Adresse + Daten nicht trennen */
    cfg_addr(loc, reg);
    v = p_inl(0xCFC);
    irq_restore(f);
    return v;
}

/* size 1, 2 oder 4 Byte; reg darf bei 1/2 auf das Byte zeigen */
static void pci_write(unsigned loc, unsigned reg, unsigned lo, unsigned hi, unsigned size)
{
    unsigned f = irq_off();
    cfg_addr(loc, reg);
    if (size == 4)
        p_outl(0xCFC, lo, hi);
    else {
        outb(0xCFC + (reg & 3), lo);
        if (size == 2)
            outb(0xCFD + (reg & 3), lo >> 8);
    }
    irq_restore(f);
}

/* DH_PCIFIND, DH_PCICLASS, DH_PCIREAD, DH_PCIWRITE (drv.h) */
unsigned __far pci_devhlp(unsigned fn, unsigned dsel, unsigned bx, unsigned cx, unsigned dx)
{
    unsigned i;
    struct fapi_pcidev *p = pci_tab;
    unsigned short __far *v = MK_FP(dsel, dx);
    unsigned long r;

    if (fn == DH_PCIREAD || fn == DH_PCIWRITE) {
        if (!pci_ok)
            return 1;
        if (fn == DH_PCIWRITE)
            pci_write(bx, cx & 0xFF, v[0], v[1], cx >> 8);
        else {
            r = pci_read(bx, cx);
            v[0] = (unsigned)r;
            v[1] = (unsigned)(r >> 16);
        }
        return 0;
    }
    for (i = 0; i < npci; i++, p++)
        if (fn == DH_PCIFIND ? p->vendor == bx && (cx == 0xFFFF || p->device == cx)
                             : p->cls == bx >> 8 && ((bx & 0xFF) == 0xFF || p->sub == (bx & 0xFF)))
            if (dx-- == 0)
                return p->loc;
    return 0xFFFF;
}

/* FAPI_BUSINFO, BUS_PCI: Eintrag i -> 0, sonst 1 */
int __far pci_info(unsigned i, struct fapi_pcidev __far *p)
{
    if (i >= npci)
        return 1;
    far_copy(FP_SEG(p), FP_OFF(p), KDATA, (unsigned)&pci_tab[i], sizeof(*p));
    return 0;
}

/* DH_CLAIM, RES_PCI: Geraet loc fuer Treiber d -> 0 ok, 1 gehoert einem
   anderen (zweite Zeile desselben Treibers: naechste Karte) */
unsigned __far pci_claim(int d, unsigned loc)
{
    unsigned i;
    for (i = 0; i < npci; i++)
        if (pci_tab[i].loc == loc) {
            if (pci_own[i] && pci_own[i] != d + 1)
                return 1;
            pci_own[i] = (unsigned char)(d + 1);
        }
    return 0;
}

void __far pci_drop(int d)
{
    unsigned i;
    for (i = 0; i < NPCI; i++)
        if (pci_own[i] == d + 1)
            pci_own[i] = 0;
}

static void scan_bus(unsigned bus, unsigned depth)
{
    unsigned dev, fn, nfn, loc, sec;
    unsigned long id, cl, hd;
    struct fapi_pcidev *p;

    for (dev = 0; dev < 32; dev++) {
        nfn = 1;
        for (fn = 0; fn < nfn; fn++) {
            loc = (bus << 8) | (dev << 3) | fn;
            id = pci_read(loc, 0);
            if ((unsigned)id == 0xFFFF || (unsigned)id == 0)
                continue;
            hd = pci_read(loc, 0x0C);
            if (fn == 0 && (hd & 0x00800000UL))
                nfn = 8;                /* Mehrfunktionsgeraet           */
            cl = pci_read(loc, 0x08);
            /* VMware hat 33 PCI-PCI-Bruecken: sie sollen die Tabelle nicht
               fuellen, die Geraete dahinter und danach fehlten sonst */
            if (npci < ((unsigned)(cl >> 16) == 0x0604 ? NPCI / 2 : NPCI)) {
                p = &pci_tab[npci++];
                p->loc = loc;
                p->vendor = (unsigned)id;
                p->device = (unsigned)(id >> 16);
                p->cls = (unsigned char)(cl >> 24);
                p->sub = (unsigned char)(cl >> 16);
                p->progif = (unsigned char)(cl >> 8);
                p->irq = (unsigned char)pci_read(loc, 0x3C);
            }
            /* PCI-PCI-Bruecke: Bus dahinter (Register 19h) durchsuchen */
            if (((unsigned)(hd >> 16) & 0x7F) == 1 && depth < 4) {
                sec = (unsigned)(pci_read(loc, 0x18) >> 8) & 0xFF;
                if (sec > bus)
                    scan_bus(sec, depth + 1);
            }
        }
    }
}

/* einmal beim Start, vor den Treibern. Erst lesen: beim PCI-Host sind die
   Bits 0-1 von CF8h immer 0, ein ISA-Rechner liefert dort FFh - dann nichts
   schreiben (ISA-Karten dekodieren 10 Bit: CF8h waere 0F8h, der 287) */
void __far pci_init(void)
{
    unsigned long old;
    unsigned f;

    if (!cpu_386)
        return;
    f = irq_off();
    old = p_inl(0xCF8);
    if (!((unsigned)old & 3)) {
        p_outl(0xCF8, 0, 0x8000);
        pci_ok = p_inl(0xCF8) == 0x80000000UL;
        p_outl(0xCF8, (unsigned)old, (unsigned)(old >> 16));
    }
    irq_restore(f);
    if (pci_ok)
        scan_bus(0, 0);
}

/* ---- Interrupts der Treiber (DH_SETIRQ/DH_UNSETIRQ) ---------------------
   Zwei Plaetze je Leitung (start.asm irq_common ruft beide, Index Platz *
   16 + IRQ); den zweiten gibt es nur, wenn beide Treiber teilen wollen
   (IRQ_SHARE). COM1-COM4 (comirq.c) belegen Platz 0 ohne Teilen. */
extern unsigned short irq_hoff[32], irq_hcs[32], irq_hds[32];
static unsigned irq_shr;

unsigned __far irq_set(int d, unsigned irq, unsigned off)
{
    unsigned share = irq & IRQ_SHARE, b, f;

    irq &= ~IRQ_SHARE;
    /* 0 Takt, 1 Tastatur, 2 Kaskade, 6 Diskette gehoeren dem Kernel */
    if (d < 0 || irq > 15 || irq < 3 || irq == 6)
        return 1;
    b = 1u << irq;
    if (irq_hcs[irq]) {
        if (!share || !(irq_shr & b) || irq_hcs[irq] == DRVC_SEL(d) || irq_hcs[irq + 16])
            return 1;
        irq += 16;
    } else
        irq_shr = share ? irq_shr | b : irq_shr & ~b;
    f = irq_off();
    irq_hoff[irq] = off;
    irq_hds[irq] = DRVD_SEL(d);
    irq_hcs[irq] = DRVC_SEL(d);
    irq_restore(f);
    return 0;
}

/* -> 0 Leitung ist frei (maskieren), 1 nicht seine, 2 noch ein Treiber da */
unsigned __far irq_unset(int d, unsigned irq)
{
    unsigned f, k = irq;

    if (d < 0 || irq > 15)
        return 1;
    if (irq_hcs[k] != DRVC_SEL(d) && irq_hcs[k += 16] != DRVC_SEL(d))
        return 1;
    f = irq_off();
    if (k < 16) {                       /* der zweite rueckt nach        */
        irq_hoff[k] = irq_hoff[k + 16];
        irq_hds[k] = irq_hds[k + 16];
        irq_hcs[k] = irq_hcs[k + 16];
    }
    irq_hcs[irq + 16] = 0;
    irq_restore(f);
    return irq_hcs[irq] ? 2 : 0;
}
