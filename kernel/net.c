/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.2 - Netzwerk: Vermittlung zwischen Kartentreibern und Stapel
 * (KTEXT4, Entwurf docs/NETZWERK.md, Schnittstelle include/net.h)
 *
 * Der Kernel kennt keine Protokolle. Er merkt sich die angemeldeten
 * Karten (DH_NETREG) und den Stapel (DH_NETPROTO), reicht Empfang,
 * Senden und Steuerung als ferne Aufrufe zwischen ihnen weiter, ruft aus
 * dem Scheduler den Nachlauf des Stapels und leitet FAPI_NET dorthin.
 * Ohne Kernelsperre: der Kernel wird nie unterbrochen ausser durch IRQs;
 * rx/done laufen mit gesperrten Interrupts, alles andere zwischen
 * Schlafpunkten.
 */
#include "kern.h"
#include "../include/drv.h"
#include "../include/net.h"
#include "../include/fapi_abi.h"
#include "ifs.h"
#include "mem.h"
#include "task.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */

extern volatile unsigned long ticks;    /* start.asm                     */
extern int current;                     /* kernel.c: laufender Task      */

/* Fernaufruf cs:ip mit DS = ds, ES:BX = es:bx -> AX */
unsigned nf_call(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux nf_call = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

static struct net_reg nif[NNETIF];      /* Kopie der Anmeldung           */
static unsigned char nif_drv[NNETIF];   /* Treiber + 1, 0 = frei         */
/* Nachlauf auf eigenem Stapel: net_poll kommt auch aus dem Scheduler-
   Durchlauf, also auf dem Kernelstapel eines Tasks, der mitten in einem
   Plattenauftrag schlaeft (FAPI -> FAT -> Treiber -> ProcBlock -> sched).
   TCP und Kartentreiber kaemen dort oben drauf. Gemessen (86Box, 386,
   1 MB per TCP): ~400 Byte; der Rest ist fuer IRQs waehrenddessen. */
#define NSTK 512                        /* Worte                         */
static unsigned short net_stk[NSTK];

unsigned nf_call_stk(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx,
                     unsigned top);
#pragma aux nf_call_stk = \
    "mov cx,sp" "mov sp,di" "push cx" "push ds" "push bp" "push ax" "push dx" \
    "mov bp,sp" "mov ds,si" "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    "pop cx" "mov sp,cx" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] [__di] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

/* 6.7: IDC-Namen (DH_IDCREG/DH_ATTACHDD) und Nachlauf der Treiber */
#define NIDC   8
#define NDPOLL 4
static char idc_nm[NIDC][8];
static unsigned short idc_ip[NIDC];
static unsigned char idc_drv[NIDC];     /* Treiber + 1, 0 = frei         */
static unsigned short dp_ip[NDPOLL], dp_every[NDPOLL];
static unsigned long dp_last[NDPOLL];
static unsigned char dp_drv[NDPOLL];
static unsigned char dp_busy;

/* 6.9: Treiber, der den Speicher ueberwacht (DH_MEMERR) */
#define MSTK 256                        /* Worte                         */
static unsigned short me_stk[MSTK], me_ip;
static unsigned char me_drv;            /* + 1, 0 = keiner               */
static char me_txt[80];

static struct net_proto np;
static unsigned char np_drv;            /* Stapel: Treiber + 1           */
static volatile unsigned char net_pend; /* Nachlauf faellig              */
static unsigned char net_tick;          /* Stapel will je Takt laufen    */
static unsigned char net_busy;          /* Nachlauf laeuft gerade        */
static unsigned long net_last;
static struct net_pkt nl_pkt;           /* link_off                      */
static struct net_run nl_run;

#define PCS()   DRVC_SEL(np_drv - 1)
#define PDS()   DRVD_SEL(np_drv - 1)
#define CCS(i)  DRVC_SEL(nif_drv[i] - 1)
#define CDS(i)  DRVD_SEL(nif_drv[i] - 1)

static void fcopy(void __far *d, const void __far *s, unsigned n)
{
    unsigned char __far *a = d;
    const unsigned char __far *b = s;
    while (n--)
        *a++ = *b++;
}

/* Zweiter Abnehmer: Netz der DOS-Boxen (DH_NETTAP, VNE2000.SYS) */
static struct net_tap tap;
static unsigned char tap_drv;           /* Treiber + 1, 0 = keiner       */
static struct net_pkt tp_pkt;           /* Weiterreichen im Kernel       */
/* Wer alle Rahmen einer Karte will (NC_PROMISC): Bit 0 Stapel (TCPDUMP),
   Bit 1 Netz der Boxen - die Karte schaltet erst mit dem letzten zurueck */
static unsigned char prom[NNETIF];
#define TCS()   DRVC_SEL(tap_drv - 1)
#define TDS()   DRVD_SEL(tap_drv - 1)
#define TO_HOST 1                       /* Zieladresse: AT-DOS           */
#define TO_BOX  2                       /*              Boxen            */

/* Wohin gehoert ein Rahmen an Karte i (erste 6 Byte = Ziel)? */
static unsigned tap_class(unsigned i, const unsigned char __far *d)
{
    unsigned k;
    if (d[0] & 1)                       /* Rundruf, Mehrfach             */
        return TO_HOST | TO_BOX;
    for (k = 0; k < 6 && d[k] == nif[i].mac[k]; k++)
        ;
    if (k == 6)
        return TO_HOST;
    for (k = 0; k < 5 && d[k] == tap.mac[k]; k++)
        ;
    if (k == 5 && (unsigned char)(d[5] - tap.mac[5]) < tap.nmac)
        return TO_BOX;
    return 0;
}

/* Rahmen sel:off (len) an den Stapel bzw. an die Boxen - mit gesperrten
   Interrupts (wie aus dem IRQ einer Karte) */
static void tap_give(unsigned i, unsigned to, unsigned sel, unsigned off, unsigned len)
{
    unsigned f = irq_off();
    tp_pkt.ifc = i;
    tp_pkt.len = len;
    tp_pkt.sel = tp_pkt.off = 0;
    if (to == TO_HOST && np_drv) {
        nf_call(PCS(), np.rx_off, PDS(), KDATA, (unsigned)&tp_pkt);
        if (tp_pkt.sel) {
            fcopy(MK_FP(tp_pkt.sel, tp_pkt.off), MK_FP(sel, off), len);
            nf_call(PCS(), np.done_off, PDS(), KDATA, (unsigned)&tp_pkt);
            net_pend = 1;
        }
    } else if (to == TO_BOX && tap_drv) {
        nf_call(TCS(), tap.rx_off, TDS(), KDATA, (unsigned)&tp_pkt);
        if (tp_pkt.sel) {
            fcopy(MK_FP(tp_pkt.sel, tp_pkt.off), MK_FP(sel, off), len);
            nf_call(TCS(), tap.done_off, TDS(), KDATA, (unsigned)&tp_pkt);
        }
    }
    irq_restore(f);
}

static void link_tell(int i)            /* Stapel: neue Karte i          */
{
    if (!np_drv || !np.link_off)
        return;
    nl_pkt.ifc = i;
    nl_pkt.len = nl_pkt.off = nl_pkt.sel = 0;
    nf_call(PCS(), np.link_off, PDS(), KDATA, (unsigned)&nl_pkt);
}

/* DevHlp 23-30 (kernel.c devhlp_dispatch); d = Treiber des Aufrufers */
unsigned __far net_devhlp(unsigned fn, int d, unsigned dsel, unsigned bx, unsigned cx)
{
    struct net_pkt __far *p = MK_FP(dsel, bx);
    unsigned i, n;

    if (d < 0)
        return 0xFFFF;
    switch (fn) {
    case DH_NETREG: {
        const struct net_reg __far *r = MK_FP(dsel, bx);
        if (r->version != 1 || r->size < 20)
            return 0xFFFF;
        for (i = 0; i < NNETIF && nif_drv[i]; i++)
            ;
        if (i == NNETIF)
            return 0xFFFF;
        n = r->size < sizeof(struct net_reg) ? r->size : sizeof(struct net_reg);
        {
            unsigned char *z = (unsigned char *)&nif[i];
            unsigned k;
            for (k = 0; k < sizeof(struct net_reg); k++)
                z[k] = 0;
        }
        fcopy(&nif[i], r, n);
        nif_drv[i] = (unsigned char)(d + 1);
        link_tell(i);
        return i;
    }
    case DH_NETPROTO: {
        const struct net_proto __far *r = MK_FP(dsel, bx);
        unsigned char *z = (unsigned char *)&np;
        if (r->version != 1 || np_drv)
            return 1;
        for (i = 0; i < sizeof(np); i++)
            z[i] = 0;
        fcopy(&np, r, r->size < sizeof(np) ? r->size : sizeof(np));
        np_drv = (unsigned char)(d + 1);
        net_pend = 1;
        for (i = 0; i < NNETIF; i++)
            if (nif_drv[i])
                link_tell(i);
        return 0;
    }
    case DH_NETRX:                      /* Karte im IRQ: Platz holen     */
        p->sel = p->off = 0;
        if (p->ifc >= NNETIF || nif_drv[p->ifc] != d + 1)
            return 1;
        if (tap_drv && p->ifc == tap.ifc) { /* Boxen dran: erst in deren  */
            nf_call(TCS(), tap.rx_off, TDS(), dsel, bx);    /* Platz,    */
            if (p->sel)                 /* beim Fertigmelden verteilen   */
                return 0;
        }
        if (!np_drv)
            return 1;
        nf_call(PCS(), np.rx_off, PDS(), dsel, bx);
        return p->sel == 0;
    case DH_NETRXDONE:
        if (!p->sel)
            return 1;
        if (kst_sel)                    /* PROCFS: NET\\DEV              */
            KST->net[p->ifc & (NNETIF - 1)].rx += p->len;
        if (tap_drv && p->sel == TDS() && p->ifc == tap.ifc) {
            n = tap_class(p->ifc, MK_FP(p->sel, p->off));
            if ((n & TO_HOST) || (prom[p->ifc] & 1))    /* Kopie an AT-DOS */
                tap_give(p->ifc, TO_HOST, p->sel, p->off, p->len);
            if (n & TO_BOX)
                nf_call(TCS(), tap.done_off, TDS(), dsel, bx);
            return 0;
        }
        if (!np_drv)
            return 1;
        nf_call(PCS(), np.done_off, PDS(), dsel, bx);
        net_pend = 1;
        return 0;
    case DH_NETSEND:                    /* Stapel/Boxen -> Karte         */
        i = p->ifc;
        if (i >= NNETIF || !nif_drv[i] || p->len < 14)
            return NS_ERR;
        if (np_drv == d + 1) {
            if (tap_drv && i == tap.ifc &&
                ((n = tap_class(i, MK_FP(p->sel, p->off))) & TO_BOX)) {
                tap_give(i, TO_BOX, p->sel, p->off, p->len);
                if (n == TO_BOX)        /* nur fuer die Boxen            */
                    return NS_OK;
            }
        } else if (tap_drv == d + 1 && i == tap.ifc) {
            if ((n = tap_class(i, MK_FP(p->sel, p->off))) & TO_HOST) {
                tap_give(i, TO_HOST, p->sel, p->off, p->len);
                if (n == TO_HOST)       /* nur fuer AT-DOS               */
                    return NS_OK;
            } else if (prom[i] & 1)     /* Mitschnitt sieht die Boxen    */
                tap_give(i, TO_HOST, p->sel, p->off, p->len);
        } else
            return NS_ERR;
        n = nf_call(CCS(i), nif[i].send_off, CDS(i), dsel, bx);
        if (kst_sel && n == NS_OK)
            KST->net[i].tx += p->len;
        return n;
    case DH_NETTAP: {                   /* Netz der Boxen an-/abmelden   */
        const struct net_tap __far *r = MK_FP(dsel, bx);
        unsigned char *z = (unsigned char *)&tap;
        if (r->version != 1 || r->size < sizeof(tap))
            return 1;
        if (r->ifc == 0xFFFF) {
            if (tap_drv == d + 1)
                tap_drv = 0;
            return 0;
        }
        if ((tap_drv && tap_drv != d + 1) || r->ifc >= NNETIF || !nif_drv[r->ifc])
            return 1;
        i = irq_off();
        for (n = 0; n < sizeof(tap); n++)
            z[n] = 0;
        fcopy(&tap, r, sizeof(tap));
        tap_drv = (unsigned char)(d + 1);
        irq_restore(i);
        return 0;
    }
    case DH_NETCTL:
        i = ((struct net_ctl __far *)p)->ifc;
        if (i >= NNETIF || !nif_drv[i] || !nif[i].ctl_off)
            return 1;
        if (((struct net_ctl __far *)p)->cmd == NC_PROMISC) {
            n = np_drv == d + 1 ? 1 : 2;
            if (((struct net_ctl __far *)p)->arg)
                prom[i] |= (unsigned char)n;
            else
                prom[i] &= (unsigned char)~n;
            ((struct net_ctl __far *)p)->arg = prom[i] != 0;
        }
        return nf_call(CCS(i), nif[i].ctl_off, CDS(i), dsel, bx);
    case DH_NETINFO:
        if (bx >= NNETIF || !nif_drv[bx])
            return 1;
        fcopy(MK_FP(dsel, cx), &nif[bx], sizeof(struct net_reg));
        return 0;
    case DH_NETKICK:
        net_pend = 1;
        return 0;
    case DH_IDCREG:                     /* 6.7: IDC (wie OS/2 AttachDD)  */
    case DH_ATTACHDD: {
        const char __far *nm = MK_FP(dsel, bx);
        for (i = 0; i < NIDC; i++) {
            if (!idc_drv[i])
                continue;
            for (n = 0; n < 8 && idc_nm[i][n] == nm[n]; n++)
                ;
            if (n == 8)
                break;
        }
        if (fn == DH_ATTACHDD) {
            struct idc_ent __far *e = MK_FP(dsel, cx);
            if (i == NIDC)
                return 1;
            e->ip = idc_ip[i];
            e->cs = DRVC_SEL(idc_drv[i] - 1);
            e->ds = DRVD_SEL(idc_drv[i] - 1);
            return 0;
        }
        if (i < NIDC)
            return 1;                   /* Name belegt                   */
        for (i = 0; i < NIDC && idc_drv[i]; i++)
            ;
        if (i == NIDC)
            return 1;
        fcopy(idc_nm[i], nm, 8);
        idc_ip[i] = cx;
        idc_drv[i] = (unsigned char)(d + 1);
        return 0;
    }
    case DH_MEMERR:                     /* 6.9: Speicherfehler (nmi_hit) */
        if (me_drv && me_drv != d + 1)
            return 1;
        me_drv = 0;
        me_ip = bx;
        if (bx)
            me_drv = (unsigned char)(d + 1);
        return 0;
    case DH_POLL:                       /* 6.7: Nachlauf fuer Treiber    */
        for (i = 0; i < NDPOLL && dp_drv[i] != d + 1; i++)
            ;
        if (i == NDPOLL)
            for (i = 0; i < NDPOLL && dp_drv[i]; i++)
                ;
        if (i == NDPOLL)
            return 1;
        dp_drv[i] = 0;
        if (bx) {
            dp_ip[i] = bx;
            dp_every[i] = cx ? cx : 1;
            dp_last[i] = ticks;
            dp_drv[i] = (unsigned char)(d + 1);
        }
        return 0;
    }
    return 0xFFFF;
}

/* NMI (start.asm exc2): Meldung fuer panic() oder 0 = weiter. Zuerst wird
   der Treiber gefragt, der den Speicher ueberwacht (DH_MEMERR), dann Port
   61h: Bit 7 SERR#, Bit 6 IOCHK#. Kommt der NMI von keinem der beiden (Taster,
   Verwaltungsprozessor, VM), laeuft alles weiter. Eigener Stapel, denn der
   NMI trifft den Kernel ueberall */
const char *__far nmi_hit(void)
{
    static const char head[] = "KERNEL PANIC: ";
    static const char serr[] = "Speicher- oder PCI-Fehler (SERR)";
    static const char ioch[] = "Fehler auf einer ISA-Karte (IOCHK)";
    const char *s;
    unsigned i, st = inb(0x61);

    for (i = 0; head[i]; i++)
        me_txt[i] = head[i];
    if (me_drv && nf_call_stk(DRVC_SEL(me_drv - 1), me_ip, DRVD_SEL(me_drv - 1), KDATA,
                              (unsigned)&me_txt[i], (unsigned)&me_stk[MSTK]))
        return me_txt;
    if (!(st & 0xC0))
        return 0;
    for (s = st & 0x80 ? serr : ioch; *s; s++)
        me_txt[i++] = *s;
    me_txt[i] = 0;
    return me_txt;
}

/* Nachlauf der Treiber (DH_POLL) auf dem Stapel des Netz-Nachlaufs: beide
   laufen nacheinander, nie geschachtelt (net_busy/dp_busy) */
static void drv_poll(void)
{
    unsigned long now = ticks;
    unsigned i;
    if (dp_busy || net_busy)
        return;
    dp_busy = 1;
    for (i = 0; i < NDPOLL; i++)
        if (dp_drv[i] && now - dp_last[i] >= dp_every[i]) {
            dp_last[i] = now;
            nl_run.ticks = now;
            nf_call_stk(DRVC_SEL(dp_drv[i] - 1), dp_ip[i], DRVD_SEL(dp_drv[i] - 1),
                        KDATA, (unsigned)&nl_run, (unsigned)&net_stk[NSTK]);
        }
    dp_busy = 0;
}

/* Nachlauf: aus dem Scheduler (vor HLT, bei jedem Durchlauf) und aus dem
   Takt, wenn ein Programm in Ring 3 lief (preempt) */
void __far net_poll(void)
{
    unsigned long now;
    drv_poll();                         /* 6.7: Treiber (DH_POLL)        */
    if (!np_drv || net_busy)
        return;
    now = ticks;
    if (!net_pend && !(net_tick && now != net_last))
        return;
    net_busy = 1;
    net_pend = 0;
    net_last = now;
    nl_run.ticks = now;
    net_tick = (unsigned char)(nf_call_stk(PCS(), np.run_off, PDS(), KDATA,
                                           (unsigned)&nl_run,
                                           (unsigned)&net_stk[NSTK]) & 1);
    net_busy = 0;
}

unsigned seglim(unsigned sel);
#pragma aux seglim = "xor cx,cx" "lsl cx,dx" __parm [__dx] __value [__cx];

static unsigned ncall(struct net_call *c)
{
    unsigned k = 0;
    c->task = (unsigned)current;        /* Kernelstapel: SS = KDATA      */
    if (current >= 0)
        for (; k < 13 && task[current].name[k]; k++)
            c->prog[k] = task[current].name[k];
    c->prog[k] = 0;
    return nf_call(PCS(), np.call_off, PDS(), KDATA, (unsigned)c);
}

/* FAPI_NET: BX = Unterfunktion, CX = Parameterblock, DX = Groesse.
   Socket-Aufrufe tragen vorn das Handle - der Kernel setzt die Nummer des
   Sockets im Stapel ein; SOCKET/ACCEPT liefern einen Socket, der Kernel
   macht daraus ein Handle. */
unsigned __far net_fapi(unsigned usel, unsigned fn, unsigned p, unsigned n)
{
    struct net_call c;
    unsigned r, l, h;
    if (!np_drv || !np.call_off)
        return FAPI_ERR_NONET;
    if (fn >= 0x80)
        return FAPI_ERROR;
    c.fn = fn;
    c.usel = usel;
    c.p = p;
    c.n = n;
    c.sock = 0xFFFF;
    if (fn == NET_SELECT) {             /* Handles -> Sockets in einer     */
        struct fapi_select ks;          /* Kopie auf dem Kernelstapel     */
        struct fapi_select __far *u = MK_FP(usel, p);
        unsigned k;
        l = seglim(usel);
        if (!l || p > l || l - p < sizeof(ks) - 1 || n < sizeof(ks))
            return FAPI_ERROR;
        fcopy(&ks, u, sizeof(ks));
        if (!ks.n || ks.n > NSEL_MAX)
            return FAPI_ERROR;
        for (k = 0; k < ks.n; k++)
            if ((ks.e[k].h = kf_sock_id(ks.e[k].h)) == 0xFFFF)
                return FAPI_ERROR;
        c.usel = KDATA;                 /* SS = DS = KDATA im Kernel      */
        c.p = (unsigned)&ks;
        c.n = sizeof(ks);
        r = ncall(&c);
        for (k = 0; k < ks.n; k++)
            u->e[k].ready = ks.e[k].ready;
        return r;
    }
    if (fn > NET_SOCKET) {
        l = seglim(usel);
        if (!l || p >= l)
            return FAPI_ERROR;
        if ((c.sock = kf_sock_id(*(unsigned __far *)MK_FP(usel, p))) == 0xFFFF)
            return FAPI_ERROR;
    }
    r = ncall(&c);
    if ((fn == NET_SOCKET || fn == NET_ACCEPT) && r < 0xFFF0) {
        h = kf_sock_new(r);
        if (h == 0xFFFF) {
            net_sclose(r);
            return FAPI_ERR_FULL;
        }
        return h;
    }
    return r;
}

/* DosRead/DosWrite auf einem Socket-Handle (ohne Kernelsperre) */
unsigned __far net_srw(unsigned id, int wr, unsigned usel, unsigned off, unsigned n)
{
    struct net_call c;
    if (!np_drv)
        return FAPI_ERROR;
    c.fn = wr ? NETK_WRITE : NETK_READ;
    c.usel = usel;
    c.p = off;
    c.n = n;
    c.sock = id;
    return ncall(&c);
}

void __far net_sclose(unsigned id)
{
    struct net_call c;
    if (!np_drv)
        return;
    c.fn = NETK_CLOSE;
    c.usel = c.p = c.n = 0;
    c.sock = id;
    ncall(&c);
}

/* DEVLOAD /U: Karte mit angemeldetem Stapel bleibt (1 = belegt) */
int __far net_inuse(int d)
{
    int i;
    for (i = 0; i < NNETIF; i++)
        if (nif_drv[i] == d + 1 && (np_drv || (tap_drv && tap.ifc == i)))
            return 1;
    return 0;
}

/* Treiber d ist weg (entladen oder INIT gescheitert) */
void __far net_drop(int d)
{
    int i;
    for (i = 0; i < NNETIF; i++)
        if (nif_drv[i] == d + 1)
            nif_drv[i] = 0;
    if (np_drv == d + 1) {
        np_drv = 0;
        net_tick = 0;
    }
    if (tap_drv == d + 1 || (tap_drv && !nif_drv[tap.ifc]))
        tap_drv = 0;
    for (i = 0; i < NIDC; i++)          /* IDC-Namen, Nachlauf           */
        if (idc_drv[i] == d + 1)
            idc_drv[i] = 0;
    for (i = 0; i < NDPOLL; i++)
        if (dp_drv[i] == d + 1)
            dp_drv[i] = 0;
    if (me_drv == d + 1)
        me_drv = 0;
}
