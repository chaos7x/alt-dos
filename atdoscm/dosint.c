/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ATDOSCM.SYS - DOS-interne Dienste fuer Redirectoren und TSRs
 * (INT 2Fh 12xxh) und die Netzaufrufe 21h 5Eh/5Fh.
 *
 * Vorlage fuer Verhalten und Register: MS-DOS 4.0 (MIT), MACRO.ASM
 * ($UserOper, $AssignOper) und die Liste der 12xxh-Dienste.
 *
 * Netz (docs/DOSKERN.md "Netz in der Box"): hat AT-DOS eine Netzkarte
 * oder ein NET-USE-Ziel, antwortet der Box-Kern wie MS-DOS mit geladenem
 * Redirector - 2Fh 1100h/B800h, 5E00h mit dem Rechnernamen, 5F02h/05h
 * mit den NET-USE-Laufwerken und -Druckern (\\server\freigabe), 5F4Ch mit
 * den bekannten Servern, 5F3Fh prueft einen davon (NetRemoteTOD), 4409h
 * und CDS (Bit 15) melden genau diese Laufwerke als fern. Den Stand holt
 * net_sync beim Programmstart ueber DEM_NETINFO. Ohne Netz bleibt alles
 * wie MS-DOS ohne Redirector (5Eh 02h-05h, 5Fh 00h-06h: Fehler 01h).
 *
 * INT 2Fh 12xxh kommt ueber denselben Eingang wie INT 21h (entry.asm
 * i2f12): Rahmen wie SAVE_WORLD auf dem Stapel des Aufrufers.
 */
#include "cm.h"
#include "../include/nbmail.h"

struct frame __far *user_frame;         /* Rahmen des aeussersten 21h   */

static char  myname[16];                /* 5E00h/5E01h                   */
static u16   mynum;
static u8    myset;                     /* 5E01h hat den Namen gesetzt   */

/* Netz: Stand vom Kernel (DEM_NETINFO), erneuert in net_sync */
u8           net_st;                    /* 1 = Netz da (auch INT 2Ah)    */
static u16   net_dlo, net_dhi;          /* NET-USE-Laufwerke, Bit 0 = A: */
static u16   net_lpt;                   /* Drucker, Bit 0 = LPT1         */

static u8 up(u8 c)
{
    return c >= 'a' && c <= 'z' ? (u8)(c - 32) : c;
}

/* ---- Netz --------------------------------------------------------------- */
static void wksta_info(struct frame __far *f);
static void server_enum(struct frame __far *f);
static void remote_api(struct frame __far *f);
static void mail_fn(struct frame __far *f);

static int net_q(void)                  /* Stand holen, path = Name      */
{
    q.drive = 0xFFFF;
    q.path[0] = 0;
    if (dem(DEM_NETINFO)) {
        net_st = 0;
        net_dlo = net_dhi = net_lpt = 0;
        return 0;
    }
    net_st = q.act ? 1 : 0;
    net_dlo = (u16)q.pos;
    net_dhi = (u16)(q.pos >> 16);
    net_lpt = (u16)q.flags;
    return 1;
}

int net_drive(unsigned d)               /* NET-USE-Laufwerk?             */
{
    if (d >= NDRV)
        return 0;
    return ((d < 16 ? net_dlo : net_dhi) & (1u << (d & 15))) != 0;
}

void net_sync(void)                     /* Programmstart                 */
{
    unsigned d;
    net_q();
    for (d = 0; d < NDRV; d++)
        if (net_drive(d)) {
            if (drive_ok(d))
                cdstab[d].flags |= 0x8000;
        } else if (!rdr_drive(d))       /* Redirector der Box: seins     */
            cdstab[d].flags &= ~0x8000;
}

/* 5F02h/05h: Eintrag BX - erst die Laufwerke, dann die Drucker */
static void net_list(struct frame __far *f)
{
    unsigned i, k = f->bx, d, n = 0;
    net_q();
    for (d = 0; d < NDRV + 3; d++) {
        if (d < NDRV ? !net_drive(d) : !(net_lpt & (1u << (d - NDRV))))
            continue;
        if (n++ != k)
            continue;
        q.drive = d < NDRV ? d : 0x80 + (d - NDRV);
        if (dem(DEM_NETINFO))
            break;                      /* inzwischen weg                */
        if (d < NDRV) {
            B(f->ds, f->si) = (u8)('A' + d);
            B(f->ds, f->si + 1) = ':';
            B(f->ds, f->si + 2) = 0;
        } else {
            B(f->ds, f->si) = 'L';
            B(f->ds, f->si + 1) = 'P';
            B(f->ds, f->si + 2) = 'T';
            B(f->ds, f->si + 3) = (u8)('1' + d - NDRV);
            B(f->ds, f->si + 4) = 0;
        }
        for (i = 0; i < 127 && q.path[i]; i++)
            B(f->es, f->di + i) = (u8)q.path[i];
        B(f->es, f->di + i) = 0;
        f->bx = d < NDRV ? 4 : 3;       /* BH 0 = gueltig, BL Art        */
        f->cx = 0;                      /* Wert des Benutzers            */
        if (AL(f) == 0x05)
            f->bp = 0;                  /* NetBIOS-Sitzung               */
        return;
    }
    set_err(f, E_NOMORE);
}

/* ---- 21h 5Eh/5Fh -------------------------------------------------------- */
/* Eigener Redirector in der Box (MS Client ueber VNE2000: PROTMAN$ in der
   Kette)? Dann gehoeren ihm 2Fh 1100h und die Netzaufrufe 5Exxh/5Fxxh. */
int box_redir(void)
{
    return dev_of("PROTMAN$") == DV_EXT;
}

/* 5Fxxh (ausser 07h/08h) und 5E02h-5E05h an den Redirector wie MS-DOS
   ($AssignOper/$UserOper): AX des Aufrufers auf den Stapel, AX = 111Eh
   bzw. 111Fh, INT 2Fh, CF = Fehler in AX */
static void redir_pass(struct frame __far *f, unsigned fn)
{
    extern u16 bint_pw;
    struct rregs r;
    r.ax = fn;
    r.bx = f->bx;
    r.cx = f->cx;
    r.dx = f->dx;
    r.si = f->si;
    r.di = f->di;
    r.bp = f->bp;
    r.ds = f->ds;
    r.es = f->es;
    bint_pw = f->ax;
    bint(0x2F, &r);
    f->bx = r.bx;
    f->cx = r.cx;
    f->dx = r.dx;
    f->si = r.si;
    f->di = r.di;
    f->ds = r.ds;
    f->es = r.es;
    if (r.fl & FL_CF) {
        set_err(f, r.ax);
        return;
    }
    f->ax = r.ax;
    f->fl &= ~FL_CF;
}

void net_fn(struct frame __far *f)
{
    unsigned i;
    if (box_redir() && (AH(f) == 0x5F ? AL(f) != 0x07 && AL(f) != 0x08
                                      : AL(f) >= 0x02 && AL(f) <= 0x05)) {
        redir_pass(f, AH(f) == 0x5F ? 0x111E : 0x111F);
        return;
    }
    if (AH(f) == 0x5E) {
        switch (AL(f)) {
        case 0x00:                      /* Rechnername: CH = 0 ungesetzt */
            if (!myset && net_q() && q.path[0]) {
                for (i = 0; i < 15 && q.path[i]; i++)
                    B(f->ds, f->dx + i) = up((u8)q.path[i]);
                for (; i < 15; i++)
                    B(f->ds, f->dx + i) = ' ';
                B(f->ds, f->dx + 15) = 0;
                f->cx = 0x0101;         /* gueltig, NetBIOS-Nummer 1     */
                return;
            }
            for (i = 0; i < 15; i++)
                B(f->ds, f->dx + i) = (u8)myname[i];
            B(f->ds, f->dx + 15) = 0;
            f->cx = mynum;
            return;
        case 0x01:
            mynum = f->cx;
            myset = 1;
            for (i = 0; i < 15; i++)
                myname[i] = (char)B(f->ds, f->dx + i);
            return;
        case 0x02: case 0x04: case 0x05:    /* Druckereinstellung        */
            if (net_st)
                return;
            break;
        case 0x03:
            if (net_st) {
                f->cx = 0;              /* keine Einstellung             */
                return;
            }
            break;
        }
        set_err(f, E_FUNC);             /* Drucker: kein Redirector      */
        return;
    }
    if (AL(f) == 0x07 || AL(f) == 0x08) {   /* CDS in Gebrauch an/aus    */
        unsigned d = DL(f);
        if (d >= NDRV || !drive_ok(d)) {
            set_err(f, E_DRIVE);
            return;
        }
        if (AL(f) == 0x07)
            cdstab[d].flags |= 0x4000;
        else
            cdstab[d].flags &= ~0x4000;
        return;
    }
    if (net_st && AL(f) == 0x44) {      /* NetWkstaGetInfo (LAN Manager) */
        wksta_info(f);
        return;
    }
    if (net_st && (AL(f) == 0x40 || (AL(f) >= 0x4D && AL(f) <= 0x52))) {
        mail_fn(f);                     /* Nachrichten, Mailslots (6.9)  */
        return;
    }
    if (net_st && AL(f) == 0x4C) {      /* NetServerEnum                 */
        server_enum(f);
        return;
    }
    if (net_st && AL(f) == 0x3F) {      /* Aufruf auf einem Server       */
        remote_api(f);
        return;
    }
    if (net_st) {
        switch (AL(f)) {
        case 0x00:                      /* Umleitung an                  */
            BH(f) = 1;
            return;
        case 0x01:
            return;
        case 0x02: case 0x05:
            net_list(f);
            return;
        }
    }
    set_err(f, E_FUNC);                 /* kein Redirector bzw. 03h/04h  */
}

/* 21h 5F44h NetWkstaGetInfo (Enhanced DOS API des LAN Manager, wie der
   MS Client 3.0): BX = Stufe 0, 1 oder 10, CX = Groesse, ES:DI = Puffer
   -> AX 0, DX = belegte Bytes; zu klein: CF, AX 2123 (NERR_BufTooSmall),
   DX = noetig. Aufbau nach wksta_info_0/1/10 (LAN Manager 2.x, 16 Bit,
   Zeichenketten hinter der Struktur, ferne Zeiger). MSD fragt Stufe 0
   und zeigt danach Name, Gruppe und Version des Netzes. */
static u16 wk_put(u16 es, u16 *o, u16 base, const char *s)
{
    u16 p = *o;
    while (*s)
        B(es, (*o)++) = (u8)*s++;
    B(es, (*o)++) = 0;
    (void)base;
    return p;
}

static void wk_ptr(u16 es, u16 at, u16 off)
{
    W(es, at) = off;
    W(es, at + 2) = es;
}

static u16 wk_len(const char *s)        /* mit der Null                  */
{
    u16 n = 1;
    while (*s++)
        n++;
    return n;
}

/* ---- Nachrichten und Mailslots (21h 5F40h, 5F4Dh-5F52h; 6.9) ------------ */
/* Enhanced DOS API des LAN Manager, wie sie Ralf Browns Interruptliste
   beschreibt. Alles macht der Dienst NETBIOS.EXE: ueber INT 5Ch mit dem
   eigenen Befehl NBM_CMD (include/nbmail.h), VNETBIOS.SYS reicht ihn durch. */
#define NMEM 8
static struct { u16 h, off, seg; } ml_mem[NMEM];    /* 5F4Eh gibt ihn zurueck */
static u8 mncb[64];

static void mw(unsigned o, u16 v)
{
    mncb[o] = (u8)v;
    mncb[o + 1] = (u8)(v >> 8);
}
static u16 mr(unsigned o) { return mncb[o] | (u16)mncb[o + 1] << 8; }

static void m_prep(unsigned sub)
{
    unsigned i;
    for (i = 0; i < 64; i++)
        mncb[i] = 0;
    mncb[0] = NBM_CMD;
    mncb[3] = (u8)sub;
    mw(NBM_SIG, (u16)NBM_MAGIC);
    mw(NBM_SIG + 2, (u16)(NBM_MAGIC >> 16));
}
static u16 m_go(void)                   /* -> 0 / Fehlernummer           */
{
    struct rregs r;
    r.ax = 0;
    r.es = r.ds = getds();
    r.bx = (u16)mncb;
    r.cx = r.dx = r.si = r.di = r.bp = 0;
    bint(0x5C, &r);
    return mncb[1] ? NBME_NETDOWN : mr(NBM_ERR);
}
static int mail_there(void)
{
    /* Vektor im BIOS (kein VNETBIOS.SYS) oder leer: gar nicht fragen */
    u16 s = W(0, 0x5C * 4 + 2);
    if (!s || s == 0xF000)
        return 0;
    m_prep(NBM_INFO);                   /* Handle 0 gibt es nie          */
    return m_go() == NBME_HANDLE;
}
static void m_str(unsigned at, u16 seg, u16 off)    /* zweiter Puffer    */
{
    u16 n = 0;
    while (n < 80 && B(seg, off + n))
        n++;
    mw(at, n);
    mw(at + 2, off);
    mw(at + 4, seg);
}
static void mail_fn(struct frame __far *f)
{
    u16 e = 0, s = f->es, o = f->di, i, sl;
    u32 ms;
    if (!W(0, 0x5C * 4 + 2) || W(0, 0x5C * 4 + 2) == 0xF000) {
        set_err(f, NBME_NETDOWN);
        return;
    }
    switch (AL(f)) {
    case 0x40:                          /* NetMessageBufferSend          */
        s = f->ds;
        o = f->dx;
        m_prep(NBM_SEND);
        m_str(10, W(s, o + 2), W(s, o));
        mw(4, W(s, o + 4));
        mw(6, W(s, o + 6));
        mw(8, W(s, o + 8));
        e = m_go();
        break;
    case 0x4D:                          /* DosMakeMailslot               */
        m_prep(NBM_MAKE);
        m_str(10, f->ds, f->si);
        mw(NBM_P1, f->bx);
        mw(NBM_P2, f->cx);
        if ((e = m_go()) != 0)
            break;
        f->ax = mr(NBM_P0);
        for (i = 0; i < NMEM && ml_mem[i].h; i++)
            ;
        if (i < NMEM) {
            ml_mem[i].h = f->ax;
            ml_mem[i].off = o;
            ml_mem[i].seg = s;
        }
        f->fl &= ~FL_CF;
        return;
    case 0x4E:                          /* DosDeleteMailslot             */
        m_prep(NBM_DELETE);
        mw(NBM_P0, f->bx);
        if ((e = m_go()) != 0)
            break;
        for (i = 0; i < NMEM; i++)
            if (ml_mem[i].h == f->bx) {
                f->di = ml_mem[i].off;
                f->es = ml_mem[i].seg;
                ml_mem[i].h = 0;
            }
        break;
    case 0x4F:                          /* DosMailslotInfo               */
        m_prep(NBM_INFO);
        mw(NBM_P0, f->bx);
        if ((e = m_go()) != 0)
            break;
        f->ax = mr(NBM_P0);
        f->bx = mr(NBM_P1);
        f->cx = mr(NBM_P2);
        f->dx = mr(NBM_P3);
        f->si = mr(NBM_P4);
        f->fl &= ~FL_CF;
        return;
    case 0x50:                          /* DosReadMailslot               */
    case 0x51:                          /* DosPeekMailslot               */
        ms = (u32)f->dx << 16 | f->cx;
        for (;;) {                      /* in Stuecken warten: die Box   */
            sl = ms > 500 ? 500 : (u16)ms;      /* bleibt bedienbar      */
            m_prep(AL(f) == 0x50 ? NBM_READ : NBM_PEEK);
            mw(NBM_P0, f->bx);
            mw(4, o);
            mw(6, s);
            mw(8, 0xFFFF);              /* so gross, wie angelegt        */
            if (AL(f) == 0x50)
                mw(NBM_P4, sl);
            e = m_go();
            if (e != NBME_TIMEOUT || AL(f) != 0x50 || ms == sl)
                break;
            if (ms != 0xFFFFFFFFUL)
                ms -= sl;
        }
        if (e)
            break;
        f->ax = mr(NBM_P0);
        f->cx = mr(NBM_P1);
        f->dx = mr(NBM_P2);
        f->fl &= ~FL_CF;
        return;
    case 0x52:                          /* DosWriteMailslot              */
        m_prep(NBM_WRITE);
        m_str(10, f->ds, f->si);
        mw(4, W(s, o + 4));             /* erst die Frist (wartet nie)   */
        mw(6, W(s, o + 6));
        mw(8, f->cx);
        mw(NBM_P2, f->bx);
        mw(NBM_P3, f->dx);
        e = m_go();
        break;
    }
    if (e) {
        set_err(f, e);
        return;
    }
    f->ax = 0;
    f->fl &= ~FL_CF;
}

static void wksta_info(struct frame __far *f)
{
    static char cn[16], dom[16], usr[21], srv[16];
    u16 es = f->es, di = f->di, lvl = f->bx, sz, need, o, i;
    if (lvl != 0 && lvl != 1 && lvl != 10) {
        set_err(f, 124);                /* ERROR_INVALID_LEVEL           */
        return;
    }
    net_q();
    for (i = 0; i < 15 && q.path[i]; i++)
        cn[i] = (char)up((u8)q.path[i]);
    cn[i] = 0;
    for (i = 0; i < 15 && q.path2[i]; i++)
        dom[i] = (char)up((u8)q.path2[i]);
    dom[i] = 0;
    if (!dom[0])
        dom[0] = 'W', dom[1] = 'O', dom[2] = 'R', dom[3] = 'K', dom[4] = 'G',
        dom[5] = 'R', dom[6] = 'O', dom[7] = 'U', dom[8] = 'P', dom[9] = 0;
    for (i = 0; i < 20 && q.path2[32 + i]; i++)
        usr[i] = (char)up((u8)q.path2[32 + i]);
    usr[i] = 0;
    for (i = 0; i < 15 && q.path2[64 + i]; i++)
        srv[i] = (char)up((u8)q.path2[64 + i]);
    srv[i] = 0;                         /* leer = nicht angemeldet       */
    sz = lvl == 10 ? 22 : lvl == 1 ? 92 : 82;
    /* genau die Zeichenketten, die unten folgen */
    need = sz + wk_len(cn) + wk_len(usr) + wk_len(dom) + 1;
    if (lvl != 0)
        need += wk_len(dom);
    if (lvl != 10)
        need += 7 + wk_len(srv) + (lvl == 1);   /* 7: C:\DOS             */
    if (f->cx < need) {
        f->dx = need;
        set_err(f, 2123);
        return;
    }
    for (i = 0; i < sz; i++)
        B(es, di + i) = 0;
    o = di + sz;
    if (lvl == 10) {
        wk_ptr(es, di, wk_put(es, &o, di, cn));
        wk_ptr(es, di + 4, wk_put(es, &o, di, usr));
        wk_ptr(es, di + 8, wk_put(es, &o, di, dom));
        B(es, di + 12) = 3;             /* Version 3.0 wie B809h         */
        B(es, di + 13) = 0;
        wk_ptr(es, di + 14, wk_put(es, &o, di, dom));
        wk_ptr(es, di + 18, wk_put(es, &o, di, ""));
    } else {
        wk_ptr(es, di + 6, wk_put(es, &o, di, "C:\\DOS"));   /* lanroot */
        wk_ptr(es, di + 10, wk_put(es, &o, di, cn));
        wk_ptr(es, di + 14, wk_put(es, &o, di, usr));
        wk_ptr(es, di + 18, wk_put(es, &o, di, dom));
        B(es, di + 22) = 3;             /* ver_major/minor               */
        B(es, di + 23) = 0;
        W(es, di + 40) = 600;           /* keepconn (s)                  */
        W(es, di + 46) = 15;            /* maxcmds                       */
        W(es, di + 56) = 45;            /* sesstimeout (s)               */
        wk_ptr(es, di + 72, wk_put(es, &o, di, srv));  /* logon_server  */
        wk_ptr(es, di + 76, wk_put(es, &o, di, ""));   /* wrkheuristics */
        W(es, di + 80) = mail_there();  /* Mailslots (MSD fragt es)      */
        if (lvl == 1) {
            wk_ptr(es, di + 82, wk_put(es, &o, di, dom));
            wk_ptr(es, di + 86, wk_put(es, &o, di, ""));
        }
    }
    f->ax = 0;
    f->dx = (u16)(o - di);
    f->fl &= ~FL_CF;
}

/* ---- Server im Netz (21h 5F4Ch/5F3Fh) ----------------------------------- */
/* Bekannt sind die Server hinter den NET-USE-Laufwerken und der Anmelde-
   server (LOGONSERVER). Die Laufwerke stehen vorn: dort laesst sich
   nachsehen, ob der Server antwortet. */
#define NSRV    6
static char srv_nm[NSRV][16];
static u16  srv_dr[NSRV];               /* Laufwerk, FFFFh = keines      */

/* Name ohne \\, bis zum naechsten \ - von DNS-Namen nur der Rechnername,
   Adressen (Ziffer vorn) ganz */
static void srv_copy(char *out, u16 seg, u16 off)
{
    unsigned i;
    u8 c, num;
    while (B(seg, off) == '\\')
        off++;
    c = B(seg, off);
    num = c >= '0' && c <= '9';
    for (i = 0; i < 15; i++) {
        c = up(B(seg, off + i));
        if (!c || c == '\\' || (c == '.' && !num))
            break;
        out[i] = (char)c;
    }
    for (; i < 16; i++)
        out[i] = 0;
}

static unsigned srv_find(const char *n, unsigned cnt)
{
    unsigned k, i;
    for (k = 0; k < cnt; k++) {
        for (i = 0; i < 16 && srv_nm[k][i] == n[i]; i++)
            ;
        if (i == 16)
            break;
    }
    return k;
}

static unsigned srv_list(void)          /* -> Anzahl                     */
{
    unsigned d, n = 0;
    net_q();
    for (d = 0; d <= NDRV && n < NSRV; d++) {
        if (d < NDRV) {
            if (!net_drive(d))
                continue;
            q.drive = d;
            if (dem(DEM_NETINFO))
                continue;               /* inzwischen weg                */
            srv_copy(srv_nm[n], FP_SEG(q.path), FP_OFF(q.path));
        } else {
            net_q();
            srv_copy(srv_nm[n], FP_SEG(q.path2), FP_OFF(q.path2) + 64);
        }
        srv_dr[n] = d < NDRV ? d : 0xFFFF;
        if (srv_nm[n][0] && srv_find(srv_nm[n], n) == n)
            n++;
    }
    return n;
}

/* 21h 5F4Ch NetServerEnum: BL = Stufe 0/1, CX = Groesse, ES:DI = Puffer
   -> BX = eingetragen, CX = vorhanden; server_info_0 (16 Byte Name) bzw.
   _1 (dazu Version, Art, Zeiger auf Bemerkung). Reicht der Platz nicht:
   was passt, CF und AX 234 (ERROR_MORE_DATA). */
static void server_enum(struct frame __far *f)
{
    u16 es = f->es, o = f->di, left = f->cx, sz, i;
    unsigned n, k;
    if (BL(f) > 1) {
        set_err(f, 124);                /* ERROR_INVALID_LEVEL           */
        return;
    }
    sz = BL(f) ? 26 : 16;
    n = srv_list();
    for (k = 0; k < n && left >= sz; k++) {
        for (i = 0; i < 16; i++)
            B(es, o + i) = (u8)srv_nm[k][i];
        if (sz == 26) {
            B(es, o + 16) = 3;          /* Version wie B809h             */
            B(es, o + 17) = 0;
            W(es, o + 18) = 0x0003;     /* Arbeitsstation und Server     */
            W(es, o + 20) = 0;
            wk_ptr(es, o + 22, o + 15); /* leere Bemerkung: Null am Ende
                                           des Namens                    */
        }
        o += sz;
        left -= sz;
    }
    f->bx = k;
    f->cx = n;
    if (k < n) {
        set_err(f, 234);
        return;
    }
    f->ax = 0;
    f->fl &= ~FL_CF;
}

/* time_of_day_info (21 Byte) aus der Uhr des Rechners */
static void tod_info(u16 seg, u16 o)
{
    static const u16 cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    struct frame t;
    u16 y, m, d, days;
    u32 s, ms;
    t.ax = 0x2A00;
    datetime_fn((struct frame __far *)&t);
    y = t.cx;
    m = t.dx >> 8;
    d = t.dx & 0xFF;
    if (m < 1 || m > 12)
        m = 1;                          /* Uhr nicht gestellt            */
    B(seg, o + 16) = (u8)d;
    B(seg, o + 17) = (u8)m;
    W(seg, o + 18) = y;
    B(seg, o + 20) = (u8)t.ax;
    days = (y - 1970) * 365 + ((y - 1969) >> 2) + cum[m - 1] + d - 1;
    if (m > 2 && !(y & 3))
        days++;
    t.ax = 0x2C00;
    datetime_fn((struct frame __far *)&t);
    B(seg, o + 8) = (u8)(t.cx >> 8);
    B(seg, o + 9) = (u8)t.cx;
    B(seg, o + 10) = (u8)(t.dx >> 8);
    B(seg, o + 11) = (u8)t.dx;
    /* Sekunden seit 1970: Tage * 86400 = Tage * 675 * 128 (ohne __U4M) */
    s = days;
    s = ((s << 9) + (s << 7) + (s << 5) + (s << 1) + s) << 7;
    y = (t.cx >> 8) * 60 + (t.cx & 0xFF);       /* Minuten des Tages     */
    ms = y;
    s += (ms << 6) - (ms << 2) + (t.dx >> 8);
    W(seg, o) = (u16)s;
    W(seg, o + 2) = (u16)(s >> 16);
    ms = *(u32 __far *)MK_FP(0x40, 0x6C);       /* Takte zu 55 ms        */
    ms = (ms << 6) - (ms << 3) - ms;
    W(seg, o + 4) = (u16)ms;
    W(seg, o + 6) = (u16)(ms >> 16);
    W(seg, o + 12) = 0xFFFF;            /* Zeitzone unbekannt            */
    W(seg, o + 14) = 310;               /* Takt in 1/10000 s             */
}

/* 21h 5F3Fh: Netzaufruf CX auf einem Server ausfuehren. DS:BX zeigt auf
   den fernen Zeiger auf den Servernamen, davor (absteigend, Pascal-
   Reihenfolge) stehen die uebrigen Argumente. Nur 91 NetRemoteTOD: fragt
   die Uhrzeit ab und dient Programmen (MSD "Server Connection") als Probe,
   ob ein Server antwortet. Haengt am Server ein Laufwerk, geht dafuer eine
   Anfrage ueber das Netz; die Zeit selbst ist die des Rechners (SNTP bzw.
   LOGON halten sie mit dem Server gleich). */
static void remote_api(struct frame __far *f)
{
    static char n[16];
    u16 ds = f->ds, bx = f->bx;
    unsigned k, cnt;
    if (f->cx != 91) {
        set_err(f, E_FUNC);
        return;
    }
    if (W(ds, bx) | W(ds, bx + 2)) {
        srv_copy(n, W(ds, bx + 2), W(ds, bx));
        cnt = srv_list();
        k = srv_find(n, cnt);
        if (n[0] && k == cnt) {
            set_err(f, 53);             /* ERROR_BAD_NETPATH             */
            return;
        }
        if (n[0] && srv_dr[k] != 0xFFFF) {
            q.drive = srv_dr[k];
            if (dem(DEM_SPACE)) {
                set_err(f, 53);
                return;
            }
        }
    }
    if (W(ds, bx - 6) < 21) {
        set_err(f, 2123);               /* NERR_BufTooSmall              */
        return;
    }
    tod_info(W(ds, bx - 2), W(ds, bx - 4));
    f->ax = 0;
    f->fl &= ~FL_CF;
}

/* INT 2Fh 1100h/B800h/B809h (entry.asm leitet nur diese hierher) */
static void net2f(struct frame __far *f)
{
    if (!net_st)
        return;                         /* AL bleibt 0: nicht da         */
    if (box_redir())                    /* eigenes Netz in der Box: dessen
                                           Redirector antwortet selbst,
                                           NET START fragt hier          */
        return;
    if (f->ax == 0x1100)
        AL(f) = 0xFF;
    else if (f->ax == 0xB800) {
        AL(f) = 1;
        f->bx = 0x0008;                 /* Redirector                    */
    } else if (f->ax == 0xB809)
        f->ax = 0x0300;                 /* Version 3.00                  */
}

/* ---- INT 2Fh 12xxh ------------------------------------------------------ */
/* Wort auf dem Stapel des Aufrufers (ueber dem IRET-Rahmen) */
#define STK(f)  (((u16 __far *)(f))[12])

static void zf(struct frame __far *f, int set)
{
    if (set)
        f->fl |= FL_ZF;
    else
        f->fl &= ~FL_ZF;
}

static void cf(struct frame __far *f, int set)
{
    if (set)
        f->fl |= FL_CF;
    else
        f->fl &= ~FL_CF;
}

static u16 slen(u16 seg, u16 off)
{
    u16 n = 0;
    while (B(seg, off + n))
        n++;
    return n;
}

/* Dateinamen vergleichen: ohne Gross/klein, / gleich \ */
static int fname_eq(u16 s1, u16 o1, u16 s2, u16 o2)
{
    u8 a, b;
    do {
        a = up(B(s1, o1++));
        b = up(B(s2, o2++));
        if (a == '/')
            a = '\\';
        if (b == '/')
            b = '\\';
        if (a != b)
            return 0;
    } while (a);
    return 1;
}

void datetime_fn(struct frame __far *f);

static void sub21(struct frame __far *f, u16 ax)
{
    f->ax = ax;
    f->fl &= ~FL_CF;
    file_fn(f);
}

struct frame __far *int2f12_c(struct frame __far *f)
{
    unsigned i;
    u16 s, o;
    f->fl &= ~FL_CF;
    if (AH(f) != 0x12) {
        net2f(f);
        return f;
    }
    switch (AL(f)) {
    case 0x00:                          /* da                            */
        AL(f) = 0xFF;
        break;
    case 0x03:                          /* Datensegment des DOS          */
        f->ds = kseg;
        break;
    case 0x04: {                        /* Trenner normieren             */
        u8 c = (u8)STK(f);
        if (c == '/')
            c = '\\';
        AL(f) = c;
        zf(f, c == '\\');
        break;
    }
    case 0x05:                          /* Zeichen ausgeben              */
        con_out((u8)STK(f));
        break;
    case 0x08: {                        /* SFT-Verweise herunterzaehlen  */
        u16 __far *r = (u16 __far *)MK_FP(f->es, f->di);
        f->ax = *r;
        if (*r > 1)
            (*r)--;
        break;
    }
    case 0x09: case 0x0E: case 0x0F:    /* Puffer: hat der Kernel        */
        break;
    case 0x0D: {                        /* Datum/Zeit gepackt            */
        struct frame t;
        u16 d;
        t.ax = 0x2A00;
        datetime_fn((struct frame __far *)&t);
        d = ((t.cx - 1980) << 9) | ((t.dx >> 8) << 5) | (t.dx & 0xFF);
        t.ax = 0x2C00;
        datetime_fn((struct frame __far *)&t);
        f->dx = ((t.cx >> 8) << 11) | ((t.cx & 0xFF) << 5) | ((t.dx >> 8) >> 1);
        f->ax = d;
        break;
    }
    case 0x11:                          /* Namen normieren DS:SI -> ES:DI */
        s = f->ds, o = f->si;
        for (i = 0; ; i++) {
            u8 c = up(B(s, o + i));
            if (c == '/')
                c = '\\';
            B(f->es, f->di + i) = c;
            if (!c)
                break;
        }
        break;
    case 0x12:                          /* Laenge ES:DI mit Null (MISC2) */
        f->cx = slen(f->es, f->di) + 1;
        break;
    case 0x13:                          /* Zeichen gross                 */
        AL(f) = up((u8)STK(f));
        break;
    case 0x14:                          /* Fernzeiger vergleichen        */
        zf(f, f->ds == f->es && f->si == f->di);
        break;
    case 0x16:                          /* SFT-Eintrag BX -> ES:DI       */
        if (f->bx >= NSFT) {
            cf(f, 1);
            break;
        }
        f->es = kseg;
        f->di = (u16)&sftab[f->bx];
        break;
    case 0x17: {                        /* CDS des Laufwerks -> DS:SI    */
        unsigned d = STK(f);            /* wie MS-DOS bis LASTDRIVE, auch */
        if (d >= NDRV) {                /* unbenutzte: Redirectoren legen */
            cf(f, 1);                   /* dort ihr Laufwerk an (NET USE) */
            break;
        }
        drive_ok(d);
        *(u16 *)(sda + SDA_CDS) = (u16)&cdstab[d];
        *(u16 *)(sda + SDA_CDS + 2) = kseg;
        f->ds = kseg;
        f->si = (u16)&cdstab[d];
        AL(f) = (u8)d;
        break;
    }
    case 0x18:                          /* Register des Aufrufers        */
        if (user_frame) {
            f->ds = FP_SEG(user_frame);
            f->si = FP_OFF(user_frame);
        }
        break;
    case 0x1A: {                        /* Laufwerk eines Namens         */
        u8 c0 = B(f->ds, f->si), c1 = B(f->ds, f->si + 1);
        if (c0 && c1 == ':') {
            c0 = up(c0);
            AL(f) = c0 >= 'A' && c0 <= 'Z' ? (u8)(c0 - 'A' + 1) : 0xFF;
            f->si += 2;
        } else
            AL(f) = 0;
        break;
    }
    case 0x1E:                          /* Namen vergleichen             */
        zf(f, fname_eq(f->ds, f->si, f->es, f->di));
        break;
    case 0x20: {                        /* JFT-Eintrag BX -> ES:DI       */
        u16 p = cur_psp();
        if (f->bx >= W(p, 0x32)) {
            f->ax = E_HANDLE;
            cf(f, 1);
            break;
        }
        f->es = W(p, 0x36);
        f->di = W(p, 0x34) + f->bx;
        break;
    }
    case 0x21:                          /* kanonischer Name (wie 60h)    */
        sub21(f, 0x6000);
        break;
    case 0x25:                          /* Laenge DS:SI mit Null         */
        f->cx = slen(f->ds, f->si) + 1;
        break;
    case 0x26:                          /* Oeffnen: CL Modus, DS:DX      */
        sub21(f, 0x3D00 | CL(f));
        break;
    case 0x27:
        sub21(f, 0x3E00);
        break;
    case 0x28: case 0x2B:               /* Seek bzw. IOCTL: AX in BP     */
        sub21(f, f->bp);
        break;
    case 0x29:
        sub21(f, 0x3F00);
        break;
    case 0x2E: {                        /* Meldungstabellen (DOS 4.0):   */
        static u32 msgtab[5];           /* DL gerade holen, ungerade     */
        unsigned k = DL(f) >> 1;        /* setzen: 0 erweitert, 1 Parse, */
        if (k >= 5)                     /* 2 kritisch, 3 Dateisystem,    */
            break;                      /* 4 READ_DISK_PROC - COMMAND.COM */
        if (DL(f) & 1)                  /* 4.0 meldet sie an und holt    */
            msgtab[k] = ((u32)f->es << 16) | f->di;  /* sie im INT-24h- */
        else {                          /* Handler wieder (sonst kreiste */
            f->es = (u16)(msgtab[k] >> 16);          /* SYSGETMSG)      */
            f->di = (u16)msgtab[k];
        }
        break;
    }
    case 0x2C:                          /* Geraetekette hinter NUL       */
        f->bx = (u16)(devs[DV_NUL].next >> 16);
        f->ax = (u16)devs[DV_NUL].next;
        break;
    case 0x2D:                          /* erweiterter Fehler            */
        f->ax = *(u16 *)(sda + 4);
        break;
    default:
        f->ax = E_FUNC;
        cf(f, 1);
    }
    return f;
}

/* ---- INT 25h/26h (absolut lesen/schreiben) ------------------------------ */
static u32 lin(u16 seg, u16 off)
{
    return ((u32)seg << 4) + off;
}

/* Wie MS-DOS 7: AL Laufwerk (0 = A:), CX Sektoren, DX erster Sektor,
   DS:BX Puffer; CX = FFFFh: DS:BX -> Paket (DWORD Sektor, WORD Anzahl,
   DWORD Puffer). Fehler in AX (AH BIOS, AL Treiber), CF. */
static void abs_args(struct frame __far *f)
{
    q.drive = AL(f);
    if (f->cx == 0xFFFF) {
        q.pos = D(f->ds, f->bx);
        q.count = W(f->ds, f->bx + 4);
        q.buf = lin(W(f->ds, f->bx + 8), W(f->ds, f->bx + 6));
        q.flags = 1;
    } else {
        q.pos = f->dx;
        q.count = f->cx;
        q.buf = lin(f->ds, f->bx);
        q.flags = 0;
    }
}

struct frame __far *int25_c(struct frame __far *f)
{
    unsigned e;
    abs_args(f);
    e = drive_ok(q.drive) ? dem(DEM_ABSREAD) : 0x8002;
    if (e) {
        f->ax = e;
        cf(f, 1);
    } else
        cf(f, 0);
    return f;
}

/* Schreiben braucht wie unter MS-DOS 7 eine Laufwerkssperre (440Dh 4Ah),
   sonst meldet der Kernel Schreibschutz (0300h) */
struct frame __far *int26_c(struct frame __far *f)
{
    unsigned e;
    abs_args(f);
    e = drive_ok(q.drive) ? dem(DEM_ABSWRITE) : 0x8002;
    if (e) {
        f->ax = e;
        cf(f, 1);
    } else
        cf(f, 0);
    return f;
}

/* INT 21h 7305h (Windows 95 OSR2): absolut lesen/schreiben, auch FAT32.
   DL Laufwerk (0 = aktuelles), CX = FFFFh, DS:BX Paket wie INT 25h,
   SI Bit 0 = schreiben (Bits 13-15 Art der Daten: ohne Bedeutung) */
void abs7305(struct frame __far *f)
{
    unsigned e;
    if (AL(f) != 0x05 || f->cx != 0xFFFF) {
        set_err(f, AL(f) != 0x05 ? 1 : 0x57);
        return;
    }
    AL(f) = DL(f) ? DL(f) - 1 : cur_drv;
    abs_args(f);
    q.flags = 3;                        /* Paketform, ueber 7305h        */
    e = !drive_ok(q.drive) ? 0x8002 : dem(f->si & 1 ? DEM_ABSWRITE : DEM_ABSREAD);
    if (e) {
        f->ax = e;
        cf(f, 1);
    } else
        cf(f, 0);
}

/* ---- Laufwerkssperre wie MS-DOS 7 (440Dh, CH 08h oder 48h) -------------
   4Ah logisch sperren (BH Stufe 0-3), 6Ah freigeben, 6Ch Zugriffsmerker,
   70h Stand; geschachtelt gezaehlt, der Kernel sperrt beim ersten und
   gibt beim letzten frei (DEM_DLOCK). Endet das Programm, gibt term()
   seine Sperren frei - mit DX = 'LK' (LOCK.COM wie LOCK von MS-DOS 7)
   gehoert die Sperre der Shell, UNLOCK.COM hebt alle Stufen auf. 4Bh/6Bh (physisch) nur bestaetigt. */
#define LK_SHELL 0x4C4B                 /* DX = 'LK' von LOCK/UNLOCK.COM */
static u8  lk_cnt[NDRV], lk_lvl[NDRV];
static u16 lk_psp[NDRV];

void dlock_fn(struct frame __far *f, unsigned d)
{
    unsigned e;
    switch (CL(f)) {
    case 0x4A:
        if (!lk_cnt[d]) {
            q.drive = d;
            q.flags = 0;
            if ((e = dem(DEM_DLOCK)) != 0) {
                set_err(f, e);
                return;
            }
            lk_psp[d] = cur_psp();
            lk_lvl[d] = 0;
        }
        if (f->dx == LK_SHELL)          /* LOCK.COM: gehoert der Shell   */
            lk_psp[d] = W(cur_psp(), 0x16);
        if (BH(f) > lk_lvl[d])
            lk_lvl[d] = BH(f);
        lk_cnt[d]++;
        f->ax = 0;
        break;
    case 0x6A:
        if (!lk_cnt[d]) {
            set_err(f, 0x05);
            return;
        }
        if (f->dx == LK_SHELL)          /* UNLOCK.COM: alle Stufen       */
            lk_cnt[d] = 1;
        if (!--lk_cnt[d]) {
            q.drive = d;
            q.flags = 1;
            dem(DEM_DLOCK);
        }
        f->ax = 0;
        break;
    case 0x6C:                          /* Zugriffsmerker: unveraendert  */
        f->ax = 0;
        break;
    default:                            /* 70h: Stufe und Rechte         */
        f->ax = lk_cnt[d] ? lk_lvl[d] : 0xFFFF;
        f->cx = 0;
        break;
    }
}

void dlock_end(u16 psp)
{
    unsigned d;
    for (d = 0; d < NDRV; d++)
        if (lk_cnt[d] && lk_psp[d] == psp) {
            lk_cnt[d] = 0;
            q.drive = d;
            q.flags = 1;
            dem(DEM_DLOCK);
        }
}
