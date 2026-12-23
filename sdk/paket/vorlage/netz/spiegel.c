/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SPIEGEL.SYS - Vorlage fuer einen Netzkartentreiber, ohne Hardware
 *
 * CONFIG.SYS (vor TCPIP.SYS):
 *   DEVICE=SPIEGEL.SYS
 *   DEVICE=TCPIP.SYS /IP:10.9.8.1/24
 *
 * Statt einer Karte steckt hier ein gedachter Nachbar am Kabel: er
 * beantwortet jede ARP-Frage und jedes PING. "PING 10.9.8.2" zeigt damit
 * den ganzen Weg Senden -> Karte -> Empfang -> Stapel. Fuer eine echte
 * Karte ersetzt man senden() und abholen() durch den Zugriff auf ihre
 * Puffer und meldet ihren IRQ an (set_irq, drvlib.h).
 *
 * Beschreibung der Schnittstelle: Kopf von net.h.
 */
#include "drvlib.h"
#include "netlib.h"
#include "drvinfo.h"

#define NQ      4                       /* wartende Rahmen                */
#define RAHMEN  1514                    /* Ethernet ohne Pruefsumme       */

static struct net_reg reg;
static struct net_pkt pkt;              /* fuer DH_NETRX (static: DS)     */
static struct net_stats stat;
static unsigned ifc = 0xFFFF;
static unsigned char q[NQ][RAHMEN];
static unsigned qlen[NQ], qrein, qraus;
static const unsigned char nachbar[6] = { 0x02, 0x41, 0x54, 0, 0, 2 };

/* Antwort des Nachbarn auf Rahmen f (n Byte) an Ort und Stelle; 0 = keine */
static int antworten(unsigned char *f, unsigned n)
{
    unsigned i, k;
    unsigned char b;

    if (n >= 42 && f[12] == 0x08 && f[13] == 0x06 && f[21] == 1) {  /* ARP */
        for (i = 0; i < 4 && f[28 + i] == f[38 + i]; i++)
            ;
        if (i == 4)                     /* Frage nach der eigenen Adresse */
            return 0;                   /* (doppelt vergeben?): schweigen */
        f[21] = 2;                      /* Antwort                        */
        for (i = 0; i < 10; i++) {      /* Absender und Ziel tauschen     */
            b = f[22 + i];
            f[22 + i] = f[32 + i];
            f[32 + i] = b;
        }
        for (i = 0; i < 6; i++)
            f[22 + i] = nachbar[i];
    } else if (n >= 42 && f[12] == 0x08 && f[13] == 0x00 && f[14] == 0x45 &&
               f[23] == 1 && f[34] == 8) {      /* ICMP-Echo ohne Optionen */
        for (i = 0; i < 4; i++) {       /* IP-Adressen tauschen aendert   */
            b = f[26 + i];              /* die Pruefsumme nicht           */
            f[26 + i] = f[30 + i];
            f[30 + i] = b;
        }
        f[34] = 0;                      /* 8 -> 0: Pruefsumme + 0800h     */
        k = (unsigned)f[36] << 8 | f[37];
        k += 0x0800;
        if (k < 0x0800)
            k++;
        f[36] = (unsigned char)(k >> 8);
        f[37] = (unsigned char)k;
    } else
        return 0;
    for (i = 0; i < 6; i++) {
        f[i] = f[6 + i];
        f[6 + i] = nachbar[i];
    }
    return 1;
}

/* Rahmen senden: ES:BX = struct net_pkt. Kopieren und sofort zurueck;
   ist kein Puffer frei, NS_FULL - der Stapel versucht es spaeter wieder. */
static unsigned senden(void __far *v)
{
    struct net_pkt __far *p = v;
    unsigned k = qrein % NQ;

    if (p->len > RAHMEN)
        return NS_ERR;
    if (qrein - qraus == NQ)
        return NS_FULL;
    fmove(q[k], MK_FP(p->sel, p->off), p->len);
    qlen[k] = p->len;
    stat.tx_ok++;
    if (antworten(q[k], p->len))
        qrein++;                        /* liegt nun als Empfang bereit   */
    return NS_OK;
}

/* Empfangenes an den Stapel. Mit IRQ steht das in der Interruptroutine;
   ohne (reg.irq = 0) ruft der Stapel je Takt NC_POLL. DH_NETRX und
   DH_NETRXDONE laufen immer mit gesperrten Interrupts. */
static void abholen(void)
{
    unsigned k;
    while (qraus != qrein) {
        k = qraus % NQ;
        cli();
        pkt.ifc = ifc;
        pkt.len = qlen[k];
        if (devhlp(DH_NETRX, 0, (unsigned)&pkt, 0) == 0) {
            fmove(MK_FP(pkt.sel, pkt.off), q[k], qlen[k]);
            devhlp(DH_NETRXDONE, 0, (unsigned)&pkt, 0);
            stat.rx_ok++;
        } else
            stat.rx_drop++;             /* Stapel hat keinen Platz        */
        sti();
        qraus++;
    }
}

/* Steuerung: ES:BX = struct net_ctl -> 0 ok, 1 unbekannt */
static unsigned steuern(void __far *v)
{
    struct net_ctl __far *c = v;
    switch (c->cmd) {
    case NC_LINK:                       /* verbunden, voll duplex, 100    */
        c->result = 1 | 2 | 10 << 8;
        return 0;
    case NC_MCAST:                      /* hier kommt ohnehin alles an    */
    case NC_PROMISC:
        return 0;
    case NC_STATS:
        if (c->len < sizeof(stat))
            return 1;
        fmove(MK_FP(c->sel, c->off), &stat, sizeof(stat));
        return 0;
    case NC_POLL:
        abholen();
        return 0;
    }
    return 1;
}

#pragma code_seg("ITEXT", "ICODE")      /* nur beim INIT                  */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned i;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    reg.version = 1;
    reg.size = sizeof(reg);
    for (i = 0; i < 5; i++)             /* eigene MAC: sonst aus der Karte */
        reg.mac[i] = nachbar[i];
    reg.mac[5] = 1;
    reg.mtu = 1500;
    reg.features = NF_MCAST;
    reg.send_off = fent(0, senden);     /* ferne Einspruenge aus dcrt0    */
    reg.ctl_off = fent(1, steuern);
    scat(reg.name, "SPIEGEL");
    reg.irq = 0;                        /* Abfragebetrieb                 */
    reg.io = 0;
    ifc = devhlp(DH_NETREG, 0, (unsigned)&reg, 0);
    if (ifc == 0xFFFF) {
        dputs("  SPIEGEL.SYS: keine Karte mehr frei\n");
        return;
    }
    dputs("  Netzkarte ohne Kabel: der Nachbar beantwortet ARP und PING\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:                      /* Name, Port, IRQ aus reg        */
        NET_INFO(r, DRVB_OTHER, DRVF_SUSPEND, 0xFFFF);
        break;
    case DRV_SUSPEND:                   /* Karte anhalten                 */
    case DRV_RESUME:                    /* Karte neu aufsetzen            */
        qraus = qrein;
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:                    /* Karte anhalten; der Kernel     */
        r->status = DRV_OK;             /* meldet sie danach selbst ab    */
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
