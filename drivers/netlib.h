/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Hilfen fuer Netzwerk-Treiber (Kartentreiber und TCPIP.SYS):
 * ferne Einspruenge ueber dcrt0 (fent0..4), 16-Bit-Ports, Kopieren.
 * Nur 286-Befehle (NE2000.SYS und TCPIP.SYS sollen auch auf 5.x laufen);
 * 32-Bit-Ports stehen im jeweiligen PCI-Treiber.
 */
#ifndef NETLIB_H
#define NETLIB_H
#include "../include/net.h"

/* DRV_INFO aus der Anmeldung (net_reg reg des Treibers; drvinfo.h danach
   einbinden): DDI, docs/DDI.md */
#define NET_INFO(r, bus, caps, pci) \
    drv_info_put((r), DRVC_NET, (bus), (caps) | (reg.irq ? DRVF_IRQ : 0) | DRVF_DEINIT, \
                 reg.name, reg.io, reg.irq, 0xFF, (pci))

typedef unsigned (*fent_t)(void __far *);
extern fent_t fent_fn[5];
#pragma aux fent_fn "_fent_fn"
void fent0(void);
void fent1(void);
void fent2(void);
void fent3(void);
void fent4(void);

/* Einsprung n auf f legen -> Offset fuer net_reg/net_proto */
static unsigned fent(int n, fent_t f)
{
    static void (* const tab[5])(void) = { fent0, fent1, fent2, fent3, fent4 };
    fent_fn[n] = f;
    return (unsigned)tab[n];
}

unsigned getds(void);
#pragma aux getds = "mov ax,ds" __value [__ax];
unsigned inw(unsigned port);
#pragma aux inw = "in ax,dx" __parm [__dx] __value [__ax];
void outw(unsigned port, unsigned v);
#pragma aux outw = "out dx,ax" __parm [__dx] [__ax];

/* n Bytes fern kopieren (wortweise, 286) */
void fmove(void __far *d, const void __far *s, unsigned n);
#pragma aux fmove = "push ds" "cld" "mov ds,dx" "shr cx,1" \
    "rep movsw" "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__ax __cx __si __di];

/* Sendeueberwachung (6.9): NET_WATCH vor diesem Kopf definieren und beim
   Senden rufen, full = kein Puffer frei. Bleibt es 3 s dabei, obwohl der
   Aufrufer es weiter versucht, steht der Sender: 1 = Karte neu starten.
   Zwischen zwei Versuchen kann viel Zeit liegen - auch dann ist die Karte
   haengen geblieben, sonst haette sie die Puffer laengst geleert. Nie mit
   gesperrten Interrupts, der Neustart wartet auf den Takt */
#ifdef NET_WATCH
unsigned tx_if(void);
#pragma aux tx_if = "pushf" "pop ax" "and ax,200h" __value [__ax];
static unsigned tx_at, tx_n;
static unsigned char tx_wait;
static char tx_msg[64];

static unsigned tx_stuck(unsigned full)
{
    char *p;
    if (!full) {
        tx_wait = 0;
        return 0;
    }
    if (!tx_wait) {
        tx_wait = 1;
        tx_at = ticks();
        return 0;
    }
    if ((unsigned)(ticks() - tx_at) < 300 || !tx_if())
        return 0;
    tx_wait = 0;
    tx_n++;
    if (!(tx_n & (tx_n - 1))) {         /* der 1., 2., 4. ... ins DMESG   */
        p = scat(tx_msg, "<4>" NET_WATCH ": Karte sendet nicht mehr, Neustart ");
        p = udec(p, tx_n);
        p = scat(p, "\n");
        devhlp(DH_KLOG, 0, (unsigned)tx_msg, (unsigned)(p - tx_msg));
    }
    return 1;
}
#endif

#endif
