/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VNETBIOS.SYS - NetBIOS (INT 5Ch) in der DOS-Box (6.6, Konzept
 * docs/NETBIOS-BOX.md, Weg A: Box-Modul + Dienst NETBIOS.EXE)
 *
 * Stufe N2a: das Modul beantwortet INT 5Ch selbst - Erkennung (MSD und
 * andere schicken den ungueltigen Befehl 7Fh und erwarten 03h), RESET,
 * ADAPTER STATUS fuer den eigenen Adapter, Namen (ADD/ADD GROUP/DELETE)
 * im Namenstisch der Box, SESSION STATUS, CANCEL, UNLINK.
 * Ab Stufe N2b reicht es jedes gueltige NCB (LANA 0) ueber die
 * Kernelbruecke (VS_NBQ) an den Dienst NETBIOS.EXE: Namen im Netz (N2b),
 * Datagramme (N2c), spaeter Sitzungen (N2d). Mit Warten schlaeft die Box
 * bis zur Antwort, ohne Warten steht NCB_CMD_CPLT auf FFh. Laeuft kein
 * Dienst, antwortet das Modul wie in N2a (Netz: 40h bzw. 14h).
 *
 * Ein Adapter (LANA 0). NCB nach IBM NetBIOS 3.0 (64 Byte). Haengt ein
 * Programm der Box INT 5Ch selbst ein (NMTSR des MS Client), erreicht der
 * Aufruf das Modul nicht mehr - beide stoeren sich nicht.
 */
#include "drvlib.h"
#include "netlib.h"                     /* fent(): ferne Einspruenge      */
#include "drvinfo.h"
#include "../include/vdd.h"

#define NT      VDD_NTASK
#define NNAME   16                      /* Namen je Box (ohne Name 1)     */
#define NSESS   32                      /* Sitzungen je Box (Vorgabe)     */

/* NCB (IBM NetBIOS) */
#define NCB_CMD     0
#define NCB_RET     1
#define NCB_LSN     2
#define NCB_NUM     3
#define NCB_BUF     4                   /* Offset, Segment                */
#define NCB_LEN     8
#define NCB_CALL    10                  /* 16 Byte                        */
#define NCB_NAME    26                  /* 16 Byte                        */
#define NCB_POST    44
#define NCB_LANA    48
#define NCB_CPLT    49
#define NCB_SIZE    64

/* Befehle */
#define C_CALL      0x10
#define C_LISTEN    0x11
#define C_HANGUP    0x12
#define C_SEND      0x14
#define C_RECV      0x15
#define C_RECVANY   0x16
#define C_CHSEND    0x17
#define C_SENDDG    0x20
#define C_RECVDG    0x21
#define C_SENDBC    0x22
#define C_RECVBC    0x23
#define C_ADDNAME   0x30
#define C_DELNAME   0x31
#define C_RESET     0x32
#define C_ASTAT     0x33
#define C_SSTAT     0x34
#define C_CANCEL    0x35
#define C_ADDGRP    0x36
#define C_UNLINK    0x70
#define C_SENDNA    0x71
#define C_CHSENDNA  0x72
#define C_FINDNAME  0x78

/* Rueckgaben */
#define R_OK        0x00
#define R_BADLEN    0x01
#define R_BADCMD    0x03
#define R_TIMEOUT   0x05
#define R_INCOMPL   0x06
#define R_BADLSN    0x08
#define R_DUPNAME   0x0D
#define R_TABFULL   0x0E
#define R_NOFIND    0x14                /* Name nicht gefunden/keine Antwort */
#define R_BADNAME   0x15
#define R_BADNUM    0x13
#define R_CANCELD   0x24                /* Befehl war schon fertig        */
#define R_BADLANA   0x23
#define R_NETCOND   0x40                /* ungewoehnlicher Netzzustand    */

#define NS_REG      0x04                /* Namensstatus: angemeldet       */
#define NS_GROUP    0x80

static struct nament {
    char           name[16];
    unsigned char  num;                 /* 0 = frei                       */
    unsigned char  st;                  /* NS_*                           */
} nt[NT][NNAME];
static unsigned char nextnum[NT];       /* naechste Namensnummer          */
static unsigned char maxsess[NT];

static unsigned char ncb[NCB_SIZE];
static unsigned char abuf[60 + 18 * (NNAME + 1)];
static struct vdd_svc sv;
static struct vdd_reg reg;

static void box_xfer(unsigned t, unsigned fn, unsigned long lin, void *buf, unsigned len)
{
    sv.fn = fn;
    sv.task = t;
    sv.lin = lin;
    sv.buf = (unsigned)buf;
    sv.len = len;
    devhlp(DH_VDDSVC, 0, (unsigned)&sv, 0);
}

/* Kernelbruecke zum Dienst NETBIOS.EXE (VS_NBQ, kernel/nbq.c) */
static unsigned nbq(unsigned t, unsigned fn, unsigned long lin, unsigned a2,
                    unsigned a3)
{
    sv.fn = VS_NBQ;
    sv.task = t;
    sv.lin = lin;
    sv.a1 = fn;
    sv.a2 = a2;
    sv.a3 = a3;
    return devhlp(DH_VDDSVC, 0, (unsigned)&sv, 0);
}

static unsigned long lin_of(unsigned off, unsigned seg)
{
    return ((unsigned long)seg << 4) + off;
}

static unsigned w16(unsigned o)
{
    return ncb[o] | ((unsigned)ncb[o + 1] << 8);
}

/* Name 1 (fester Knotenname): 10 Nullbytes + Adapteradresse. Bis der
   Dienst (N2b) die MAC der Karte meldet, eine lokal verwaltete Adresse
   je Box (Bit 1 im ersten Byte). */
static void node_mac(unsigned t, unsigned char *m)
{
    m[0] = 0x02;
    m[1] = 'A';
    m[2] = 'T';
    m[3] = 'N';
    m[4] = 'B';
    m[5] = (unsigned char)t;
}

static int name_ok(const unsigned char *n)
{
    return n[0] != 0 && n[0] != '*';
}

static struct nament *name_find(unsigned t, const unsigned char *n)
{
    unsigned i, k;
    for (i = 0; i < NNAME; i++) {
        if (!nt[t][i].num)
            continue;
        for (k = 0; k < 16 && (unsigned char)nt[t][i].name[k] == n[k]; k++)
            ;
        if (k == 16)
            return &nt[t][i];
    }
    return 0;
}

static void box_reset(unsigned t)
{
    unsigned i;
    for (i = 0; i < NNAME; i++)
        nt[t][i].num = 0;
    nextnum[t] = 2;
    maxsess[t] = 6;                     /* Vorgabe wie IBM                */
}

static unsigned add_name(unsigned t, int group)
{
    struct nament *e;
    unsigned i, k, n;
    if (!name_ok(ncb + NCB_NAME))
        return R_BADNAME;
    if (name_find(t, ncb + NCB_NAME))
        return R_DUPNAME;
    for (i = 0; i < NNAME && nt[t][i].num; i++)
        ;
    if (i == NNAME)
        return R_TABFULL;
    e = &nt[t][i];
    for (n = nextnum[t], k = 0; k < 253; k++) {   /* Nummer 2..254, die  */
        unsigned j;                               /* nicht vergeben ist  */
        for (j = 0; j < NNAME && nt[t][j].num != n; j++)
            ;
        if (j == NNAME)
            break;
        if (++n > 254)
            n = 2;
    }
    for (k = 0; k < 16; k++)
        e->name[k] = ncb[NCB_NAME + k];
    e->num = (unsigned char)n;
    e->st = (unsigned char)(NS_REG | (group ? NS_GROUP : 0));
    nextnum[t] = (unsigned char)(n >= 254 ? 2 : n + 1);
    ncb[NCB_NUM] = e->num;
    return R_OK;
}

/* ADAPTER STATUS fuer den eigenen Adapter (Aufbau wie IBM: 60 Byte Kopf,
   dann je Name 16 + Nummer + Status) */
static unsigned astat_local(unsigned t)
{
    unsigned i, k, n, len = w16(NCB_LEN);
    unsigned char *p;
    for (i = 0; i < sizeof(abuf); i++)
        abuf[i] = 0;
    node_mac(t, abuf);
    abuf[6] = 0xFF;                     /* Steckbruecken                  */
    abuf[7] = 0xFE;                     /* Selbsttest bestanden           */
    abuf[8] = 3;                        /* NetBIOS 3.0                    */
    abuf[9] = 0;
    abuf[40] = 32;                      /* freie NCBs                     */
    abuf[42] = 32;                      /* NCBs eingestellt               */
    abuf[44] = 32;                      /* NCBs hoechstens                */
    abuf[52] = maxsess[t];              /* Sitzungen eingestellt          */
    abuf[54] = NSESS;                   /* Sitzungen hoechstens           */
    abuf[56] = 0x40;                    /* groesstes Datagramm 576 = 240h */
    abuf[57] = 0x02;
    for (p = abuf + 60, n = 0, i = 0; i < NNAME; i++) {
        if (!nt[t][i].num)
            continue;
        for (k = 0; k < 16; k++)
            p[k] = (unsigned char)nt[t][i].name[k];
        p[16] = nt[t][i].num;
        p[17] = nt[t][i].st;
        p += 18;
        n++;
    }
    abuf[58] = (unsigned char)n;
    n = 60 + 18 * n;
    if (len > n)
        len = n;
    if (len)
        box_xfer(t, VS_WR, lin_of(w16(NCB_BUF), w16(NCB_BUF + 2)), abuf, len);
    ncb[NCB_LEN] = (unsigned char)len;
    ncb[NCB_LEN + 1] = (unsigned char)(len >> 8);
    return len < n ? R_INCOMPL : R_OK;
}

static unsigned do_ncb(unsigned t)
{
    unsigned cmd = ncb[NCB_CMD] & 0x7F, k;
    struct nament *e;
    if (cmd == 0x7F)                    /* Erkennung                      */
        return R_BADCMD;
    if (ncb[NCB_LANA] != 0 && cmd != C_RESET)
        return R_BADLANA;
    switch (cmd) {
    case C_RESET:
        if (ncb[NCB_LANA] != 0)
            return R_BADLANA;
        box_reset(t);
        if (ncb[NCB_LSN])
            maxsess[t] = ncb[NCB_LSN] > NSESS ? NSESS : ncb[NCB_LSN];
        return R_OK;
    case C_ADDNAME:
        return add_name(t, 0);
    case C_ADDGRP:
        return add_name(t, 1);
    case C_DELNAME:
        e = name_find(t, ncb + NCB_NAME);
        if (!e)
            return R_BADNAME;
        e->num = 0;
        return R_OK;
    case C_ASTAT:
        if (ncb[NCB_CALL] == '*')
            return astat_local(t);
        return R_TIMEOUT;               /* fremder Adapter: N2b           */
    case C_SSTAT:                       /* keine Sitzungen (N2d)          */
        if (ncb[NCB_NAME] == '*') {
            for (k = 0; k < NNAME && !nt[t][k].num; k++)
                ;
        } else {
            e = name_find(t, ncb + NCB_NAME);
            if (!e)
                return R_BADNAME;
            k = (unsigned)(e - nt[t]);
        }
        if (w16(NCB_LEN) < 4)
            return R_INCOMPL;
        abuf[0] = k < NNAME ? nt[t][k].num : 0;
        abuf[1] = abuf[2] = abuf[3] = 0;
        box_xfer(t, VS_WR, lin_of(w16(NCB_BUF), w16(NCB_BUF + 2)), abuf, 4);
        ncb[NCB_LEN] = 4;
        ncb[NCB_LEN + 1] = 0;
        return R_OK;
    case C_CANCEL:                      /* nichts laeuft noch (N2d)       */
        return R_CANCELD;
    case C_UNLINK:
        return R_OK;
    case C_HANGUP:
    case C_SEND:
    case C_RECV:
    case C_CHSEND:
    case C_SENDNA:
    case C_CHSENDNA:
        return R_BADLSN;                /* keine Sitzungen (N2d)          */
    case C_CALL:
    case C_FINDNAME:
        return R_NOFIND;                /* ohne Dienst niemand erreichbar */
    case C_LISTEN:
    case C_RECVANY:
    case C_SENDDG:
    case C_RECVDG:
    case C_SENDBC:
    case C_RECVBC:
        return R_NETCOND;               /* Netz erst mit dem Dienst (N2b) */
    }
    return R_BADCMD;
}

#define AL_SET(v) (c->ax = (c->ax & 0xFF00) | (unsigned char)(v))
static unsigned int_fn(void __far *a)
{
    struct vdd_call __far *c = a;
    unsigned t = c->task, r, cmd, nw, id;
    unsigned long lin;
    if (t >= NT || c->fn != VDD_INT || c->port != 0x5C)
        return VDD_NOTMINE;
    if (c->val & 1)                     /* aus dem PM ohne Uebersetzung:  */
        return VDD_NOTMINE;             /* ES:BX keine Box-Adresse       */
    if (!nextnum[t])
        box_reset(t);
    lin = lin_of(c->bx, c->es);
    box_xfer(t, VS_RD, lin, ncb, NCB_SIZE);
    cmd = ncb[NCB_CMD] & 0x7F;
    if (cmd != 0x7F && (ncb[NCB_LANA] == 0 || cmd == C_RESET)) {
        /* Dienst da: er fuehrt das NCB aus (Namen im Netz, Sitzungen,
           Datagramme) und schreibt es selbst zurueck. Sonst (FFFFh: kein
           Dienst, Warteschlange voll) antwortet das Modul wie in N2a. */
        nw = ncb[NCB_CMD] & 0x80;
        id = nbq(t, NBQ_POST, lin, !nw, c->bx);  /* (BX: ES:BX fuer POST) */
        if (id != 0xFFFF) {
            if (nw) {                   /* ohne Warten: laeuft (FFh)      */
                ncb[0] = 0xFF;
                box_xfer(t, VS_WR, lin + NCB_RET, ncb, 1);
                box_xfer(t, VS_WR, lin + NCB_CPLT, ncb, 1);
                AL_SET(0);
                return 0;
            }
            r = nbq(t, NBQ_WAIT, 0, id, 0);    /* (ncb[] gilt danach nicht   */
            AL_SET(r == 0xFFFF ? R_NETCOND : r);  /* mehr: andere Box)   */
            return 0;
        }
    }
    r = do_ncb(t);
    ncb[NCB_RET] = (unsigned char)r;
    ncb[NCB_CPLT] = (unsigned char)r;
    box_xfer(t, VS_WR, lin, ncb, NCB_SIZE);
    /* ohne Dienst: auch ohne Warten bei der Rueckkehr fertig (NCB_CPLT
       gesetzt), POST ruft nur der Dienstweg (kernel/nbq.c) */
    AL_SET(r);
    return 0;
}

static unsigned event(void __far *a)
{
    struct vdd_call __far *c = a;
    unsigned t = c->task;
    if (t >= NT)
        return 0;
    if (c->fn == VDD_EV_CREATE || c->fn == VDD_EV_DESTROY)
        box_reset(t);
    if (c->fn == VDD_EV_DESTROY)        /* Dienst gibt Namen/Sitzungen frei */
        nbq(t, NBQ_GONE, 0, 0, 0);
    if (c->fn == VDD_EV_PROG)           /* alte POST-Routinen sind weg    */
        nbq(t, NBQ_PROG, 0, 0, 0);
    if (c->fn == VDD_EV_CREATE) {
        /* Vektor 5Ch: derselbe Stummel "ARPL 5Ch; IRET" bei F000:0170,
           aber ueber EF00:1170 - Microsofts Erkennung (LAN-Handbuch, MSD)
           haelt einen Vektor ins BIOS-Segment F000h fuer "kein NetBIOS"
           (wie EMS F060:0020). Ohne Modul bleibt F000:0170 = kein NetBIOS. */
        static unsigned short vec[2] = { 0x1170, 0xEF00 };
        box_xfer(t, VS_WR, 0x5CUL * 4, vec, 4);
    }
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    reg.version = VDD_VERSION;
    reg.size = sizeof(reg);
    scat(reg.name, "VNETBIOS");
    reg.flags = 0;
    reg.int_off = fent(0, int_fn);
    reg.ev_off = fent(1, event);
    reg.ints[0] = 0x5C;
    if (devhlp(DH_VDDREG, 0, (unsigned)&reg, 0)) {
        dputs("VNETBIOS.SYS: Anmeldung beim Kernel gescheitert\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    dputs("  NetBIOS (INT 5Ch) in den DOS-Boxen\n");
    r->units = 0;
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
    case DRV_INFO:
        drv_info_put(r, DRVC_NET, DRVB_OTHER, DRVF_DEINIT,
                     "NetBIOS der DOS-Boxen", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_SUSPEND:                   /* APM: keine eigene Hardware     */
    case DRV_RESUME:
    case DRV_DEINIT:                    /* DEVLOAD /U: Boxen ohne NetBIOS */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
