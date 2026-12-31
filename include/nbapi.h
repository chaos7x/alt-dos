/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * NetBios* wie der LAN Manager von OS/2 (NETAPI.DLL): NetBiosOpen,
 * NetBiosClose, NetBiosSubmit, NetBiosEnum, NetBiosGetInfo - fuer FAPI-
 * Programme (apps/nbapi.c) und die OS/2-1.x-Schicht (os2/netapi.c).
 * Ausgefuehrt wird jedes NCB vom Dienst NETBIOS.EXE wie fuer eine DOS-
 * Box, Weg und Kundenseite in include/nbw.h und include/nbwcli.h; jeder
 * Prozess ist dort ein eigener Kunde (bis 7). docs/NETBIOS-BOX.md "N2e".
 *
 * Wird als Quelltext eingebunden. Vorher definiert der Einbinder
 * NBA_F(fn, a1, a2, a3): FAPI-Aufruf mit DS = eigene Daten (Zeiger auf
 * statische Daten als naher Offset). Alle Daten hier sind statisch und
 * liegen in DS; der Helfer-Thread hat seinen Stapel ebenfalls dort
 * (SS = DS), damit nahe Zeiger auf lokale Variablen auch -zl/-ms ohne -zu
 * stimmen.
 *
 * NCB-Befehle mit Warten (Bit 7 aus) kehren fertig zurueck. Ohne Warten
 * steht in NCB_POST eine Semaphore (System- oder RAM-Semaphore, wie bei
 * NETAPI.DLL), die der Helfer-Thread freigibt, sobald das NCB fertig im
 * Programm steht; 0 = keine (dann NCB_CMD_CPLT abfragen). Verkettete NCBs
 * (NetBiosSubmit Option ungleich 0) gibt es nicht.
 */
#ifndef NBAPI_H
#define NBAPI_H
#include "fapi_abi.h"
#include "nbw.h"

#ifndef NBA_F
#error "Vor nbapi.h NBA_F(fn, a1, a2, a3) definieren (siehe oben)"
#endif

#define NBA_NERR_NETNOTSTARTED  2102    /* Dienst NETBIOS.EXE laeuft nicht */
#define NBA_NERR_BUFTOOSMALL    2123
#define NBA_ERR_INVALID_HANDLE  6
#define NBA_ERR_INVALID_PARAM   87
#define NBA_ERR_INVALID_LEVEL   124
#define NBA_ERR_MORE_DATA       234
#define NBA_DEVNAME             "NET1"

static struct fapi_sem nba_sm[2];       /* [1] Helfer-Thread              */
static char nba_stk[768];               /* Stapel des Helfer-Threads      */
static char nba_name[] = NBW_NAME;
static struct fapi_proc nba_pi;
static struct fapi_thread nba_th;
static unsigned nba_cli, nba_refs, nba_thr;

unsigned nba_sp(void);
#pragma aux nba_sp = "mov ax, sp" value [ax];
unsigned nba_ssds(void);                /* SS - DS (0: Stapel in DS)     */
#pragma aux nba_ssds = "mov ax, ss" "mov dx, ds" "sub ax, dx" value [ax] modify [dx];

static unsigned nbw_semop(unsigned fn, unsigned long sem)
{
    unsigned sp = nba_sp();
    struct fapi_sem *s = &nba_sm[!nba_ssds() && sp > (unsigned)nba_stk &&
                                 sp <= (unsigned)nba_stk + sizeof(nba_stk)];
    s->sem = sem;
    s->ms = 0xFFFFFFFFUL;
    return NBA_F(FAPI_SEM, fn, (unsigned)s, 0);
}
static unsigned nbw_getseg(void)
{
    return NBA_F(FAPI_SHRSEG, SHRSEG_GET, 0, (unsigned)nba_name);
}
static int nbw_alive(unsigned pid)
{
    return pid && !NBA_F(FAPI_PROC, PROC_INFO, pid - 1, (unsigned)&nba_pi) &&
           nba_pi.state;
}

#include "nbwcli.h"

static unsigned nba_pid(void)           /* Platz des Prozesses + 1 wie DosGetPID, auch im Thread */
{
    unsigned i;
    for (i = 0; i < 128; i++) {
        if (NBA_F(FAPI_PROC, PROC_INFO, i, (unsigned)&nba_pi))
            break;
        if (nba_pi.state && (nba_pi.flags & PROC_SELF))
            return nba_pi.kind == 3 ? nba_pi.parent + 1 : i + 1;
    }
    return 1;
}

/* Helfer-Thread: fertige Befehle ohne Warten ins Programm, Semaphore aus
   NCB_POST freigeben */
static void nba_thread(void)
{
    unsigned i;
    unsigned char __far *a;
    unsigned long post;
    struct nbw_slot __far *sl;
    for (;;) {
        nbw_semop(SEM_SET, nbw_far(&nbw_h->c[nba_cli].sem_done));
        for (i = 0; i < NBW_SLOTS; i++) {
            sl = &nbw_h->s[i];
            if (sl->st != NBWS_DONE || sl->cli != nba_cli ||
                (!sl->nowait && nbw_p[i].ncb))   /* wartet der Aufrufer selbst */
                continue;
            nbw_fin(i, &a);
            if (a && (post = *(unsigned long __far *)(a + NBWC_POST)) != 0)
                nbw_semop(SEM_CLEAR, post);
        }
        nbw_semop(SEM_WAIT, nbw_far(&nbw_h->c[nba_cli].sem_done));
    }
}

static int nba_same(const char __far *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a & 0xDF) != (*b & 0xDF))
            return 0;
    return *a == *b;
}

static unsigned nba_open(const char __far *dev, unsigned opt, unsigned short __far *ph)
{
    if (dev && *dev && !nba_same(dev, NBA_DEVNAME))
        return NBA_ERR_INVALID_PARAM;
    if (opt < 1 || opt > 3)             /* regulaer, bevorrechtigt, allein */
        return NBA_ERR_INVALID_PARAM;
    if (!nbw_open())
        return NBA_NERR_NETNOTSTARTED;
    if (!nba_cli && (nba_cli = nbw_cli_open(nba_pid())) == 0)
        return NBA_NERR_NETNOTSTARTED;  /* alle 7 Kundenplaetze belegt    */
    nba_refs++;
    if (ph)
        *ph = 1;
    return 0;
}

static unsigned nba_close(unsigned h)
{
    if (h != 1 || !nba_refs)
        return NBA_ERR_INVALID_HANDLE;
    if (--nba_refs == 0) {              /* Namen und Sitzungen vergessen  */
        nbw_lock();
        nbw_h->c[nba_cli].gen++;
        nbw_unlock();
    }
    return 0;
}

static unsigned nba_submit(unsigned h, unsigned opt, unsigned char __far *ncb)
{
    unsigned i, r;
    if (h > 1 || (h == 1 && !nba_refs))
        return NBA_ERR_INVALID_HANDLE;
    if (opt)
        return NBA_ERR_INVALID_PARAM;   /* keine Ketten                   */
    if (!nba_refs && (r = nba_open(0, 1, 0)) != 0)  /* Handle 0: erstes Geraet */
        return r;
    if (!nbw_open())
        return NBA_NERR_NETNOTSTARTED;
    if (ncb[0] & 0x80)                  /* laeuft: vor dem Abschicken, der */
        ncb[NBWC_RET] = ncb[NBWC_CPLT] = 0xFF;  /* Helfer kann schneller sein */
    r = nbw_submit(nba_cli, ncb, &i);
    if (r) {
        ncb[NBWC_RET] = ncb[NBWC_CPLT] = (unsigned char)r;
        return 0;
    }
    if (!(ncb[0] & 0x80)) {
        nbw_wait(i);
        nbw_fin(i, &ncb);
        return 0;
    }
    if (!nba_thr) {                     /* Helfer beim ersten Mal         */
        nba_thr = 1;
        nba_th.ip = (unsigned)nba_thread;
        nba_th.cs = 0;
        nba_th.sp = (unsigned)nba_stk + sizeof(nba_stk);
        nba_th.ss = 0;
        nba_th.ds = 0;
        if (NBA_F(FAPI_THREAD, THREAD_CREATE, (unsigned)&nba_th, 0) >= FAPI_ERR_FIRST)
            nba_thr = 0;
    }
    return 0;                           /* Dienst schreibt ins Segment,   */
}                                       /* der Helfer ins Programm        */

/* netbios_info_0 (17 Byte) bzw. _1 (42 Byte) des einen Geraets "NET1" */
static unsigned nba_info(unsigned level, unsigned char __far *b, unsigned cb,
                         unsigned __far *need)
{
    static const char dn[] = NBA_DEVNAME, drv[] = "NETBIOS";
    unsigned k, n = level == 0 ? 17 : 42;
    if (level > 1)
        return NBA_ERR_INVALID_LEVEL;
    *need = n;
    if (cb < n)
        return NBA_NERR_BUFTOOSMALL;
    for (k = 0; k < n; k++)
        b[k] = 0;
    for (k = 0; dn[k]; k++)
        b[k] = dn[k];
    if (level == 1) {
        for (k = 0; drv[k]; k++)
            b[17 + k] = drv[k];         /* nb1_driver_name                */
        b[26] = 0;                      /* nb1_lana_num                   */
        b[28] = 1;                      /* nb1_driver_type: NCB           */
        b[30] = nba_refs ? 1 : 0;       /* nb1_net_status: offen          */
        b[32] = 0x80; b[33] = 0x96; b[34] = 0x98;   /* 10 MBit/s          */
        b[36] = 16;                     /* nb1_max_sess                   */
        b[38] = NBW_SLOTS;              /* nb1_max_ncbs                   */
        b[40] = 16;                     /* nb1_max_names                  */
    }
    return 0;
}

static unsigned nba_enum(const char __far *srv, unsigned level, unsigned char __far *b,
                         unsigned cb, unsigned short __far *rd, unsigned short __far *tot)
{
    unsigned r, need;
    if (srv && *srv)
        return NBA_ERR_INVALID_PARAM;   /* nur der eigene Rechner         */
    r = nba_info(level, b, cb, &need);
    if (r == NBA_ERR_INVALID_LEVEL)
        return r;
    *rd = r ? 0 : 1;
    *tot = 1;
    return r ? NBA_ERR_MORE_DATA : 0;
}

static unsigned nba_getinfo(const char __far *srv, const char __far *dev, unsigned level,
                            unsigned char __far *b, unsigned cb, unsigned short __far *avail)
{
    unsigned r, need;
    if (srv && *srv)
        return NBA_ERR_INVALID_PARAM;
    if (dev && *dev && !nba_same(dev, NBA_DEVNAME))
        return NBA_ERR_INVALID_PARAM;
    r = nba_info(level, b, cb, &need);
    if (avail)
        *avail = need;
    return r;
}

#ifndef NBA_NOMAIL
/* ---- Mailslots und Kurznachrichten (6.9, include/nbmail.h) ------------- */
static unsigned char nba_mn[64];        /* NCB der Mailslot-Aufrufe (nur
                                           mit Warten; je Prozess einer)  */
static unsigned nba_w(unsigned o) { return *(unsigned short *)(nba_mn + o); }
static void nba_pw(unsigned o, unsigned v) { *(unsigned short *)(nba_mn + o) = v; }

static unsigned char __far *nba_mprep(unsigned char __far *n, unsigned sub)
{
    unsigned k;
    for (k = 0; k < 64; k++)
        n[k] = 0;
    n[0] = NBM_CMD;
    n[3] = (unsigned char)sub;
    *(unsigned long __far *)(n + NBM_SIG) = NBM_MAGIC;
    return n;
}
static void nba_mbuf(const void __far *b, unsigned len, const char __far *name)
{
    unsigned k = 0;
    *(unsigned long *)(nba_mn + NBWC_BUF) = (unsigned long)b;
    nba_pw(NBWC_LEN, len);
    if (name)
        while (name[k])
            k++;
    nba_pw(NBWC_CALL, k);
    *(unsigned long *)(nba_mn + NBWC_CALL + 2) = (unsigned long)name;
}
/* abschicken und warten -> Fehlernummer (NBME_*) */
static unsigned nba_mgo(void)
{
    unsigned r = nba_submit(0, 0, nba_mn);
    if (r)
        return r;
    if (nba_mn[NBWC_RET])               /* Dienst ohne Mailslots, voll    */
        return nba_mn[NBWC_RET] == 0x03 ? NBA_NERR_NETNOTSTARTED : NBME_MEMORY;
    return nba_w(NBM_ERR);
}

static unsigned nba_mmake(const char __far *name, unsigned msg, unsigned size,
                          unsigned short __far *ph)
{
    unsigned r;
    nba_mprep(nba_mn, NBM_MAKE);
    nba_mbuf(0, 0, name);
    nba_pw(NBM_P1, msg);
    nba_pw(NBM_P2, size);
    if ((r = nba_mgo()) == 0)
        *ph = nba_w(NBM_P0);
    return r;
}
static unsigned nba_mdel(unsigned h)
{
    nba_mprep(nba_mn, NBM_DELETE);
    nba_pw(NBM_P0, h);
    return nba_mgo();
}
/* w[0..4]: groesste Nachricht, Groesse, naechste (FFFFh: keine da), ihr
   Vorrang, Anzahl */
static unsigned nba_minfo(unsigned h, unsigned short *w)
{
    unsigned r, i;
    nba_mprep(nba_mn, NBM_INFO);
    nba_pw(NBM_P0, h);
    if ((r = nba_mgo()) == 0)
        for (i = 0; i < 5; i++)
            w[i] = nba_w(NBM_P0 + 2 * i);
    return r;
}
static unsigned nba_mread(unsigned h, unsigned sub, void __far *buf,
                          unsigned short __far *ret, unsigned short __far *next,
                          unsigned short __far *prio, unsigned long ms)
{
    static unsigned short w[5];
    unsigned r = nba_minfo(h, w);
    if (r)
        return r;
    nba_mprep(nba_mn, sub);
    nba_mbuf(buf, w[0], 0);
    nba_pw(NBM_P0, h);
    *(unsigned long *)(nba_mn + NBM_P4) = ms;
    r = nba_mgo();
    *ret = r ? 0 : nba_w(NBM_P0);
    *next = r ? 0xFFFF : nba_w(NBM_P1);
    *prio = r ? 0 : nba_w(NBM_P2);
    return r;
}
static unsigned nba_mwrite(const char __far *name, const void __far *buf,
                           unsigned len, unsigned prio, unsigned cls)
{
    nba_mprep(nba_mn, NBM_WRITE);
    nba_mbuf(buf, len, name);
    nba_pw(NBM_P2, cls);
    nba_pw(NBM_P3, prio);
    return nba_mgo();
}
static unsigned nba_msend(const char __far *to, const void __far *buf, unsigned len)
{
    nba_mprep(nba_mn, NBM_SEND);
    nba_mbuf(buf, len, to);
    return nba_mgo();
}
static unsigned nba_mnames(void __far *buf, unsigned len, unsigned short __far *n,
                           unsigned short __far *on)
{
    unsigned r;
    nba_mprep(nba_mn, NBM_NAMES);
    nba_mbuf(buf, len, 0);
    if ((r = nba_mgo()) == 0) {
        *n = nba_w(NBM_P0);
        *on = nba_w(NBM_P1);
    }
    return r;
}
static unsigned nba_malias(const char __far *name, int add)
{
    nba_mprep(nba_mn, NBM_ALIAS);
    nba_mbuf(0, 0, name);
    nba_pw(NBM_P1, add ? 1 : 0);
    return nba_mgo();
}
#endif /* NBA_NOMAIL */

#endif
