/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - DDEML.DLL (Dynamic Data Exchange Management Library) nach
 * dem Umfang von Wine (docs/GUI-WIN16.md "Win16 nach Wine"; Aufrufe aus
 * dlls/user/ddeml.spec von Wine-20020228, X11-Lizenz, nur nachgelesen;
 * Code eigen, Protokoll nach der DDE-Beschreibung des Windows-3.1-SDK).
 *
 * Wie bei Windows liegt DDEML auf den gewoehnlichen DDE-Nachrichten
 * (WM_DDE_INITIATE ... WM_DDE_TERMINATE): jede Instanz hat ein
 * unsichtbares Horchfenster, jede Unterhaltung ein eigenes Fenster der
 * Klasse "#DDEML" (user.c). So reden DDEML-Programme auch mit Programmen,
 * die DDE direkt sprechen, und mit dem eingebauten Programm-Manager
 * (ddeprog.c). Die Rueckrufe laufen in der Task des Fensters (die
 * Nachrichten werden dort ausgeliefert), synchrone Auftraege warten mit
 * PeekMessage nur auf DDE-Nachrichten.
 *
 * Kennungen: HSZ = globales Atom, HDDEDATA = Selektor eines globalen
 * Blocks (Kopf 12 Byte: Format, Atom des Eintrags, Merker, Groesse, dann
 * die Daten), HCONV = Fenster der Unterhaltung, HCONVLIST = Listennummer.
 */
#include "gui.h"

WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
DWORD API GlobalSize(WORD h);
WORD  API GlobalReAlloc(WORD h, DWORD size, WORD flags);
WORD  API GlobalAddAtom(LPCSTR s);
WORD  API GlobalDeleteAtom(WORD a);
WORD  API GlobalGetAtomName(WORD a, LPSTR buf, short n);
HWND  API CreateWindow(LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                       short cx, short cy, HWND parent, HMENU menu, WORD hinst, LPVOID param);
BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
LONG  API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
BOOL  API PeekMessage(MSG FAR *m, HWND h, WORD lo, WORD hi, WORD rem);
BOOL  API IsWindow(HWND h);
BOOL  API Yield(void);
DWORD API GetTickCount(void);
long  send_msg(HWND h, WORD m, WORD wp, DWORD lp);

#define WM_DDE_INITIATE  0x03E0
#define WM_DDE_TERMINATE 0x03E1
#define WM_DDE_ADVISE    0x03E2
#define WM_DDE_UNADVISE  0x03E3
#define WM_DDE_ACK       0x03E4
#define WM_DDE_DATA      0x03E5
#define WM_DDE_REQUEST   0x03E6
#define WM_DDE_POKE      0x03E7
#define WM_DDE_EXECUTE   0x03E8

#define XTYPF_NOBLOCK       0x0002
#define XTYPF_NODATA        0x0004
#define XTYPF_ACKREQ        0x0008
#define XTYP_ERROR          0x8002
#define XTYP_ADVDATA        0x4010
#define XTYP_ADVREQ         0x2022
#define XTYP_ADVSTART       0x1030
#define XTYP_ADVSTOP        0x8040
#define XTYP_EXECUTE        0x4050
#define XTYP_CONNECT        0x1062
#define XTYP_CONNECT_CONFIRM 0x8072
#define XTYP_XACT_COMPLETE  0x8080
#define XTYP_POKE           0x4090
#define XTYP_REGISTER       0x80A2
#define XTYP_REQUEST        0x20B0
#define XTYP_DISCONNECT     0x80C2
#define XTYP_UNREGISTER     0x80D2
#define XTYP_WILDCONNECT    0x20E2
#define XTYP_MASK           0x00F0

#define DDE_FACK            0x8000
#define DDE_FBUSY           0x4000
#define DDE_FDEFERUPD       0x4000
#define DDE_FACKREQ         0x8000
#define DDE_FRELEASE        0x2000
#define DDE_FREQUESTED      0x1000

#define DMLERR_NO_ERROR             0
#define DMLERR_ADVACKTIMEOUT        0x4000
#define DMLERR_BUSY                 0x4001
#define DMLERR_DATAACKTIMEOUT       0x4002
#define DMLERR_DLL_NOT_INITIALIZED  0x4003
#define DMLERR_DLL_USAGE            0x4004
#define DMLERR_EXECACKTIMEOUT       0x4005
#define DMLERR_INVALIDPARAMETER     0x4006
#define DMLERR_MEMORY_ERROR         0x4008
#define DMLERR_NOTPROCESSED         0x4009
#define DMLERR_NO_CONV_ESTABLISHED  0x400A
#define DMLERR_POKEACKTIMEOUT       0x400B
#define DMLERR_POSTMSG_FAILED       0x400C
#define DMLERR_REENTRANCY           0x400D
#define DMLERR_SERVER_DIED          0x400E
#define DMLERR_UNADVACKTIMEOUT      0x4010

#define APPCMD_CLIENTONLY   0x0010L
#define APPCMD_FILTERINITS  0x0020L
#define CBF_SKIP_CONNECT_CONFIRMS   0x00040000L
#define CBF_SKIP_REGISTRATIONS      0x00080000L
#define CBF_SKIP_UNREGISTRATIONS    0x00100000L
#define CBF_SKIP_DISCONNECTS        0x00200000L
#define DNS_REGISTER    1
#define DNS_UNREGISTER  2
#define DNS_FILTERON    4
#define DNS_FILTEROFF   8
#define HDATA_APPOWNED  1
#define TIMEOUT_ASYNC   0xFFFFFFFFUL
#define QID_SYNC        0xFFFFFFFFUL

/* Zustaende einer Unterhaltung (CONVINFO wConvst) */
#define XST_CONNECTED   2
#define XST_INIT1       3
#define ST_CONNECTED    1
#define ST_ADVISE       2
#define ST_ISLOCAL      4
#define ST_CLIENT       0x10
#define ST_TERMINATED   0x20

static const char __far k_cls[] = "#DDEML";

/* ---- Instanzen ----
   32 statt 8 und fern (DGROUP knapp): das Setup von KwikDraw ruft fuer
   jede Gruppe und jedes Symbol DdeInitialize ohne DdeUninitialize, beim
   neunten kam DMLERR_DLL_USAGE ("DDE Init failed"); Windows 3.1 setzt
   dort keine so kleine Grenze */
#define NIN 32
#define NSV 4
static struct inst {
    BYTE  used;
    short task;
    void FAR *cb;
    DWORD af;
    WORD  err;
    HWND  lsn;                          /* Horchfenster                  */
    WORD  sv[NSV];                      /* angemeldete Dienste (Atome)   */
    BYTE  filter;
} __far in[NIN];

/* ---- Unterhaltungen ---- */
#define NCV 24
static struct conv {
    BYTE  used, client, dead;
    BYTE  ii;                           /* Instanz                       */
    HWND  hw, peer;
    WORD  svc, topic;                   /* Atome                         */
    DWORD user;
    WORD  list;                         /* HCONVLIST (0 = keine)         */
    /* laufender Auftrag (Kunde) */
    WORD  wait;                         /* erwartete Antwort: WM_DDE_*   */
    WORD  wtype, witem, wfmt;
    BYTE  done, ok, nodata;
    WORD  sent;                         /* Datenblock von POKE/ADVISE    */
    WORD  rdata;                        /* Ergebnis (Datenblock)         */
    WORD  rstat;
    DWORD xid;                          /* asynchron: Kennung            */
    WORD  lasterr;
} cv[NCV];
static DWORD xid_next = 1;
static WORD  list_next = 1;
static WORD  cur_conn;                  /* DdeConnect: Unterhaltung im Aufbau */
static BYTE  cur_many;                  /* DdeConnectList: alle annehmen */

/* ---- Verbindungen (WM_DDE_ADVISE): used 1 = Server, LK_CLI = beim Kunden
   (DDE_DATA ohne Daten nennt das Format nicht, der Kunde muss es wissen) ---- */
#define NLK 64
#define LK_CLI 2
static struct link {
    BYTE  used, nodata, ackreq;
    BYTE  cvi;
    WORD  item, fmt;
    WORD  seq;                          /* Reihenfolge des Anlegens      */
} __far lk[NLK];

static struct inst FAR *inst_of(DWORD id)
{
    WORD i = (WORD)id;
    if (!i || i > NIN || !in[i - 1].used)
        return 0;
    return (struct inst FAR *)&in[i - 1];
}

static short conv_of(DWORD h)
{
    short i;
    if (!h)
        return -1;
    for (i = 0; i < NCV; i++)
        if (cv[i].used && cv[i].hw == (HWND)h)
            return i;
    return -1;
}

static void seterr(BYTE ii, WORD e) { in[ii].err = e; }

/* Verbindung des Kunden zu einem Posten suchen (-1 = keine) */
short API DdeCmpStringHandles(DWORD a, DWORD b);
static short lk_client(short i, WORD item, WORD fmt)
{
    short k, b = -1;
    for (k = 0; k < NLK; k++)                   /* die juengste           */
        if (lk[k].used == LK_CLI && lk[k].cvi == i && (!fmt || lk[k].fmt == fmt) &&
            (!item || !DdeCmpStringHandles(lk[k].item, item)) &&
            (b < 0 || lk[k].seq > lk[b].seq))
            b = k;
    return b;
}
static WORD lk_seq(void)
{
    short k;
    WORD m = 0;
    for (k = 0; k < NLK; k++)
        if (lk[k].used && lk[k].seq > m)
            m = lk[k].seq;
    return m + 1;
}
static short lk_new(void)
{
    short k;
    for (k = 0; k < NLK; k++)
        if (!lk[k].used)
            return k;
    return -1;
}
static BOOL lk_any(short i)
{
    short k;
    for (k = 0; k < NLK; k++)
        if (lk[k].used && lk[k].cvi == i)
            return 1;
    return 0;
}
static void lk_set(short k, BYTE used, short i, WORD item, WORD fmt)
{
    static char s[256];
    lk[k].seq = lk_seq();
    lk[k].used = used;
    lk[k].cvi = (BYTE)i;
    lk[k].fmt = fmt;
    lk[k].item = GlobalGetAtomName(item, s, sizeof(s)) ? GlobalAddAtom(s) : 0;
}
static void lk_free(short k)
{
    if (lk[k].item)
        GlobalDeleteAtom(lk[k].item);
    lk[k].item = 0;
    lk[k].used = 0;
}

/* Rueckruf der Instanz ii: in der Task des Aufrufers (die Nachrichten der
   Fenster einer Instanz kommen in ihrer Task an) */
static DWORD call_cb(BYTE ii, WORD type, WORD fmt, HWND hc, WORD h1, WORD h2,
                     WORD hd, DWORD d1, DWORD d2)
{
    WORD a[14];
    DWORD af = in[ii].af;
    if (!in[ii].cb)
        return 0;
    if ((type == XTYP_CONNECT_CONFIRM && (af & CBF_SKIP_CONNECT_CONFIRMS)) ||
        (type == XTYP_REGISTER && (af & CBF_SKIP_REGISTRATIONS)) ||
        (type == XTYP_UNREGISTER && (af & CBF_SKIP_UNREGISTRATIONS)) ||
        (type == XTYP_DISCONNECT && (af & CBF_SKIP_DISCONNECTS)))
        return 0;
    a[0] = type;
    a[1] = fmt;
    a[2] = 0; a[3] = hc;
    a[4] = 0; a[5] = h1;
    a[6] = 0; a[7] = h2;
    a[8] = 0; a[9] = hd;
    a[10] = HIWORD(d1); a[11] = LOWORD(d1);
    a[12] = HIWORD(d2); a[13] = LOWORD(d2);
    return (DWORD)call16f(in[ii].cb, cur_task >= 0 ? wt[cur_task].hinst : gui_ds,
                          14, (const WORD FAR *)a);
}

/* ---- Datenbloecke ---- */
struct dhdr { WORD fmt, item, flags, pad; DWORD size; };
#define DH(h)   ((struct dhdr FAR *)MKFP((h) | 7, 0))
#define DPTR(h) ((BYTE FAR *)MKFP((h) | 7, sizeof(struct dhdr)))

static BOOL dh_ok(WORD h)
{
    return h && (DWORD)GlobalSize(h) >= sizeof(struct dhdr) &&
           DH(h)->size + sizeof(struct dhdr) <= GlobalSize(h);
}

static WORD dh_new(const BYTE FAR *src, DWORD n, WORD item, WORD fmt, WORD fl)
{
    WORD h;
    if (n > 0xFFF0UL - sizeof(struct dhdr))
        return 0;
    h = GlobalAlloc(0x2042, n + sizeof(struct dhdr));   /* DDESHARE | ZEROINIT */
    if (!h)
        return 0;
    DH(h)->fmt = fmt;
    DH(h)->item = item;
    DH(h)->flags = fl;
    DH(h)->size = n;
    if (src && n)
        fmemcpy(DPTR(h), src, (WORD)n);
    return h;
}

DWORD API DdeCreateDataHandle(DWORD id, const BYTE FAR *src, DWORD n, DWORD off,
                              DWORD item, WORD fmt, WORD fl)
{
    struct inst FAR *p = inst_of(id);
    WORD h;
    if (!p)
        return 0;
    h = dh_new(src ? src + (WORD)off : 0, n, (WORD)item, fmt, fl);
    if (!h)
        p->err = DMLERR_MEMORY_ERROR;
    return h;
}

DWORD API DdeAddData(DWORD hd, const BYTE FAR *src, DWORD n, DWORD off)
{
    WORD h = (WORD)hd;
    DWORD need = off + n;
    if (!dh_ok(h) || need > 0xFFF0UL - sizeof(struct dhdr))
        return 0;
    if (need > DH(h)->size) {
        if (need + sizeof(struct dhdr) > GlobalSize(h)) {
            WORD nh = GlobalReAlloc(h, need + sizeof(struct dhdr), 0x42);
            if (!nh)
                return 0;
            h = nh;
        }
        DH(h)->size = need;
    }
    if (src && n)
        fmemcpy(DPTR(h) + (WORD)off, src, (WORD)n);
    return h;
}

DWORD API DdeGetData(DWORD hd, BYTE FAR *dst, DWORD max, DWORD off)
{
    WORD h = (WORD)hd;
    DWORD n;
    if (!dh_ok(h) || off > DH(h)->size)
        return 0;
    n = DH(h)->size - off;
    if (!dst)
        return n;
    if (n > max)
        n = max;
    fmemcpy(dst, DPTR(h) + (WORD)off, (WORD)n);
    return n;
}

BYTE FAR * API DdeAccessData(DWORD hd, DWORD FAR *size)
{
    WORD h = (WORD)hd;
    if (!dh_ok(h))
        return 0;
    if (size)
        *size = DH(h)->size;
    return DPTR(h);
}
BOOL API DdeUnaccessData(DWORD hd) { return dh_ok((WORD)hd); }
BOOL API DdeFreeDataHandle(DWORD hd)
{
    WORD h = (WORD)hd;
    if (!dh_ok(h))
        return 0;
    GlobalFree(h);
    return 1;
}

/* Datenblock -> DDEDATA (WM_DDE_DATA/WM_DDE_POKE): Merker, Format, Daten */
static WORD dh_to_dde(WORD h, WORD flags)
{
    WORD g;
    DWORD n = DH(h)->size;
    BYTE FAR *p;
    g = GlobalAlloc(0x2042, n + 4);
    if (!g)
        return 0;
    p = (BYTE FAR *)GlobalLock(g);
    *(WORD FAR *)p = flags;
    *(WORD FAR *)(p + 2) = DH(h)->fmt;
    fmemcpy(p + 4, DPTR(h), (WORD)n);
    return g;
}
/* DDEDATA -> Datenblock */
static WORD dde_to_dh(WORD g, WORD item, WORD FAR *flags)
{
    BYTE FAR *p;
    DWORD n;
    if (!g || GlobalSize(g) < 4)
        return 0;
    p = (BYTE FAR *)GlobalLock(g);
    n = GlobalSize(g) - 4;
    if (flags)
        *flags = *(WORD FAR *)p;
    /* Text: nur bis zur ersten 0 (die Groesse ist oft gerundet) */
    if (*(WORD FAR *)(p + 2) == 1) {
        DWORD k;
        for (k = 0; k < n && p[4 + (WORD)k]; k++)
            ;
        if (k < n)
            n = k + 1;
    }
    return dh_new(p + 4, n, item, *(WORD FAR *)(p + 2), 0);
}

/* ---- Zeichenketten ---- */
DWORD API DdeCreateStringHandle(DWORD id, LPCSTR s, short cp)
{
    (void)cp;
    if (!inst_of(id) || !s)
        return 0;
    return GlobalAddAtom(s);
}
BOOL API DdeFreeStringHandle(DWORD id, DWORD hsz)
{
    (void)id;
    return hsz ? GlobalDeleteAtom((WORD)hsz) == 0 : 1;
}
BOOL API DdeKeepStringHandle(DWORD id, DWORD hsz)
{
    static char t[256];
    (void)id;
    if (!hsz || !GlobalGetAtomName((WORD)hsz, t, sizeof(t)))
        return 0;
    GlobalAddAtom(t);
    return 1;
}
DWORD API DdeQueryString(DWORD id, DWORD hsz, LPSTR buf, DWORD n, short cp)
{
    static char t[256];
    WORD k;
    (void)id; (void)cp;
    k = hsz ? GlobalGetAtomName((WORD)hsz, t, sizeof(t)) : 0;
    t[k] = 0;
    if (!buf)
        return k;
    if (n)
        fstrncpy(buf, t, (WORD)(n > 256 ? 256 : n));
    return k < n ? k : n ? n - 1 : 0;
}
short API DdeCmpStringHandles(DWORD a, DWORD b)
{
    static char s[256], t[256];
    short r;
    if (a == b)
        return 0;
    if (!a || !b)
        return a ? 1 : -1;
    GlobalGetAtomName((WORD)a, s, sizeof(s));
    GlobalGetAtomName((WORD)b, t, sizeof(t));
    r = fstricmp(s, t);
    return r < 0 ? -1 : r > 0 ? 1 : 0;
}

/* ---- Fenster ---- */
static HWND mkwnd(void)
{
    HWND h = CreateWindow(k_cls, "", 0x80000000UL, 0, 0, 0, 0, 0, 0, 0, 0);
    return h;
}

static short conv_new(BYTE ii, BYTE client, WORD svc, WORD topic)
{
    short i;
    HWND h;
    for (i = 0; i < NCV && cv[i].used; i++)
        ;
    if (i == NCV || (h = mkwnd()) == 0)
        return -1;
    fmemset((void FAR *)&cv[i], 0, sizeof(cv[0]));
    cv[i].used = 1;
    cv[i].client = client;
    cv[i].ii = ii;
    cv[i].hw = h;
    cv[i].svc = svc;
    cv[i].topic = topic;
    return i;
}

static void conv_free(short i)
{
    short k;
    for (k = 0; k < NLK; k++)
        if (lk[k].used && lk[k].cvi == i)
            lk_free(k);
    if (IsWindow(cv[i].hw))
        DestroyWindow(cv[i].hw);
    if (!cv[i].client) {                        /* aus accept            */
        if (cv[i].svc) GlobalDeleteAtom(cv[i].svc);
        if (cv[i].topic) GlobalDeleteAtom(cv[i].topic);
    }
    cv[i].used = 0;
}

/* ---- Anmelden ---- */
WORD API DdeInitialize(DWORD FAR *id, void FAR *cb, DWORD af, DWORD res)
{
    short i;
    (void)res;
    if (!id)
        return DMLERR_INVALIDPARAMETER;
    if (*id) {                                  /* Merker aendern        */
        struct inst FAR *p = inst_of(*id);
        if (!p)
            return DMLERR_INVALIDPARAMETER;
        p->af = af;
        return 0;
    }
    for (i = 0; i < NIN && in[i].used; i++)
        ;
    if (i == NIN)
        return DMLERR_DLL_USAGE;
    fmemset((void FAR *)&in[i], 0, sizeof(in[0]));
    in[i].used = 1;
    in[i].task = (short)cur_task;
    in[i].cb = cb;
    in[i].af = af;
    in[i].filter = (af & APPCMD_FILTERINITS) != 0;
    if (!(af & APPCMD_CLIENTONLY)) {
        in[i].lsn = mkwnd();
        if (!in[i].lsn) {
            in[i].used = 0;
            return DMLERR_DLL_USAGE;
        }
    }
    *id = i + 1;
    return 0;
}

BOOL API DdeUninitialize(DWORD id)
{
    struct inst FAR *p = inst_of(id);
    short i;
    if (!p)
        return 0;
    for (i = 0; i < NCV; i++)
        if (cv[i].used && cv[i].ii == (BYTE)(id - 1)) {
            if (IsWindow(cv[i].peer) && !cv[i].dead)
                PostMessage(cv[i].peer, WM_DDE_TERMINATE, cv[i].hw, 0);
            conv_free(i);
        }
    if (p->lsn && IsWindow(p->lsn))
        DestroyWindow(p->lsn);
    p->used = 0;
    return 1;
}

/* Instanzen einer Task beim Ende freigeben (krnl.c ueber ws_task_end) */
void dde_task_end(int t)
{
    short i;
    for (i = 0; i < NIN; i++)
        if (in[i].used && in[i].task == t)
            DdeUninitialize(i + 1);
}

WORD API DdeGetLastError(DWORD id)
{
    struct inst FAR *p = inst_of(id);
    WORD e;
    if (!p)
        return DMLERR_DLL_NOT_INITIALIZED;
    e = p->err;
    p->err = 0;
    return e;
}

/* XTYP_REGISTER/XTYP_UNREGISTER an alle Instanzen (auch die eigene), wie
   Windows nachgereicht ueber das Horchfenster (R_IPC "NameService.Folge");
   wParam = eigene Referenz auf das Atom des Dienstes */
#define WM_DMLREG 0x03F0
static void reg_note(WORD type, WORD svc)
{
    short i;
    static char s[256];
    for (i = 0; i < NIN; i++)
        if (in[i].used && in[i].lsn && IsWindow(in[i].lsn) &&
            GlobalGetAtomName(svc, s, sizeof(s))) {
            WORD a = GlobalAddAtom(s);
            if (!PostMessage(in[i].lsn, WM_DMLREG, a, type))
                GlobalDeleteAtom(a);
        }
}

/* ungueltige Unterhaltung: Fehler bei allen Instanzen der Task */
static void seterr_task(WORD e)
{
    short i;
    for (i = 0; i < NIN; i++)
        if (in[i].used && in[i].task == (short)cur_task)
            in[i].err = e;
}

DWORD API DdeNameService(DWORD id, DWORD hsz1, DWORD hsz2, WORD cmd)
{
    struct inst FAR *p = inst_of(id);
    short i;
    (void)hsz2;
    if (!p)
        return 0;
    if (cmd & DNS_FILTERON)
        p->filter = 1;
    if (cmd & DNS_FILTEROFF)
        p->filter = 0;
    if (cmd & DNS_REGISTER) {
        for (i = 0; i < NSV && p->sv[i]; i++)
            ;
        if (i == NSV) {
            p->err = DMLERR_DLL_USAGE;
            return 0;
        }
        p->sv[i] = (WORD)hsz1;
        DdeKeepStringHandle(id, hsz1);
        if (!(cmd & DNS_FILTEROFF))             /* wie Windows: Anmelden  */
            p->filter = 1;                      /* filtert INITIATE       */
        reg_note(XTYP_REGISTER, (WORD)hsz1);
    }
    if (cmd & DNS_UNREGISTER)
        for (i = 0; i < NSV; i++)
            if (!hsz1 || p->sv[i] == (WORD)hsz1) {
                if (p->sv[i]) {
                    reg_note(XTYP_UNREGISTER, p->sv[i]);
                    GlobalDeleteAtom(p->sv[i]);
                }
                p->sv[i] = 0;
            }
    return 1;
}

BOOL API DdeEnableCallback(DWORD id, DWORD hc, WORD cmd)
{
    (void)hc; (void)cmd;
    return inst_of(id) != 0;
}

/* ---- Verbinden (Kunde) ---- */
static void ack_atoms(DWORD lp)
{
    if (LOWORD(lp)) GlobalDeleteAtom(LOWORD(lp));
    if (HIWORD(lp)) GlobalDeleteAtom(HIWORD(lp));
}

/* INITIATE an alle (SendMessage HWND_BROADCAST) - die Antworten kommen
   ueber WM_DDE_ACK an cv[ci].hw, bevor SendMessage zurueckkehrt */
static short connect_one(BYTE ii, WORD svc, WORD topic, WORD list)
{
    short ci = conv_new(ii, 1, svc, topic);
    WORD as, at;
    if (ci < 0) {
        seterr(ii, DMLERR_MEMORY_ERROR);
        return -1;
    }
    cv[ci].list = list;
    cur_conn = ci + 1;
    cur_many = list != 0;
    {
        static char s[256];
        as = 0; at = 0;
        if (svc && GlobalGetAtomName(svc, s, sizeof(s)))
            as = GlobalAddAtom(s);
        if (topic && GlobalGetAtomName(topic, s, sizeof(s)))
            at = GlobalAddAtom(s);
    }
    SendMessage(0xFFFF, WM_DDE_INITIATE, cv[ci].hw, MAKELONG(as, at));
    if (as) GlobalDeleteAtom(as);
    if (at) GlobalDeleteAtom(at);
    cur_conn = 0;
    cur_many = 0;
    if (!cv[ci].peer) {
        conv_free(ci);
        seterr(ii, DMLERR_NO_CONV_ESTABLISHED);
        return -1;
    }
    /* CONVINFO nach dem Verbinden wie Windows 3.1 (R_IPC "Info.Kunde"):
       Delphi 1.0 nimmt sein Abfrageformat aus wFmt */
    cv[ci].wfmt = 1;                            /* CF_TEXT               */
    cv[ci].wtype = XTYP_CONNECT;
    return ci;
}

DWORD API DdeConnect(DWORD id, DWORD svc, DWORD topic, void FAR *ctx)
{
    struct inst FAR *p = inst_of(id);
    short ci;
    (void)ctx;
    if (!p)
        return 0;
    ci = connect_one((BYTE)(id - 1), (WORD)svc, (WORD)topic, 0);
    return ci < 0 ? 0 : cv[ci].hw;
}

DWORD API DdeConnectList(DWORD id, DWORD svc, DWORD topic, DWORD prev, void FAR *ctx)
{
    struct inst FAR *p = inst_of(id);
    WORD l;
    short ci, i;
    (void)ctx;
    if (!p)
        return 0;
    l = prev ? (WORD)prev : list_next++;
    if (!list_next)
        list_next = 1;
    ci = connect_one((BYTE)(id - 1), (WORD)svc, (WORD)topic, l);
    if (ci < 0) {
        for (i = 0; i < NCV; i++)               /* gibt es schon welche? */
            if (cv[i].used && cv[i].list == l)
                return l;
        return 0;
    }
    return l;
}

DWORD API DdeQueryNextServer(DWORD l, DWORD prev)
{
    short i, k = 0;
    if (prev)
        for (i = 0; i < NCV; i++)
            if (cv[i].used && cv[i].hw == (HWND)prev) {
                k = i + 1;
                break;
            }
    for (i = k; i < NCV; i++)
        if (cv[i].used && cv[i].list == (WORD)l && l)
            return cv[i].hw;
    return 0;
}

BOOL API DdeDisconnect(DWORD hc)
{
    short i = conv_of(hc);
    DWORD t0;
    if (i < 0) {
        seterr_task(DMLERR_NO_CONV_ESTABLISHED);
        return 0;
    }
    if (!cv[i].dead && IsWindow(cv[i].peer)) {
        static MSG m;
        PostMessage(cv[i].peer, WM_DDE_TERMINATE, cv[i].hw, 0);
        /* auf das TERMINATE der Gegenseite warten (hoechstens 1 s) */
        cv[i].wait = WM_DDE_TERMINATE;
        cv[i].done = 0;
        t0 = GetTickCount();
        while (!cv[i].done && !cv[i].dead && GetTickCount() - t0 < 1000) {
            if (PeekMessage((MSG FAR *)&m, 0, WM_DDE_INITIATE, WM_DDE_EXECUTE, 1))
                DispatchMessage((MSG FAR *)&m);
            else
                Yield();
        }
    }
    conv_free(i);
    return 1;
}

BOOL API DdeDisconnectList(DWORD l)
{
    short i;
    if (!l)
        return 0;
    for (i = 0; i < NCV; i++)
        if (cv[i].used && cv[i].list == (WORD)l)
            DdeDisconnect(cv[i].hw);
    return 1;
}

DWORD API DdeReconnect(DWORD hc) { (void)hc; return 0; }

BOOL API DdeSetUserHandle(DWORD hc, DWORD xid, DWORD user)
{
    short i = conv_of(hc);
    (void)xid;
    if (i < 0)
        return 0;
    cv[i].user = user;
    return 1;
}

static short conv_by_wnd(HWND h);
WORD API DdeQueryConvInfo(DWORD hc, DWORD xid, BYTE FAR *ci)
{
    short i = conv_of(hc);
    BYTE t[58];
    DWORD n;
    (void)xid;
    if (i < 0 || !ci)
        return 0;
    fmemset((void FAR *)t, 0, sizeof(t));
    *(DWORD FAR *)(t + 4) = cv[i].user;
    if (cv[i].client) {                         /* der Server erfaehrt   */
        *(DWORD FAR *)(t + 8) = cv[i].peer;     /* beides nicht          */
        *(DWORD FAR *)(t + 12) = cv[i].svc;
    }
    *(DWORD FAR *)(t + 16) = cv[i].svc;
    *(DWORD FAR *)(t + 20) = cv[i].topic;
    *(WORD FAR *)(t + 28) = cv[i].wfmt;
    *(WORD FAR *)(t + 30) = cv[i].wtype;
    *(WORD FAR *)(t + 32) = (cv[i].dead ? ST_TERMINATED : ST_CONNECTED) |
                            (cv[i].client ? ST_CLIENT : 0) |
                            (cv[i].client && conv_by_wnd(cv[i].peer) >= 0 ? ST_ISLOCAL : 0) |
                            (lk_any(i) ? ST_ADVISE : 0);
    *(WORD FAR *)(t + 34) = cv[i].dead ? 0 : XST_CONNECTED;
    *(WORD FAR *)(t + 36) = cv[i].lasterr;
    *(DWORD FAR *)(t + 38) = cv[i].list;
    *(WORD FAR *)(t + 42) = 16;                 /* CONVCONTEXT           */
    *(WORD FAR *)(t + 48) = 1004;               /* CP_WINANSI            */
    n = *(DWORD FAR *)ci;
    if (n < 4)
        return 0;
    if (n > sizeof(t))
        n = sizeof(t);
    *(DWORD FAR *)t = n;
    fmemcpy(ci, (void FAR *)t, (WORD)n);
    return (WORD)n;
}

/* ---- Auftraege (Kunde) ---- */
static BOOL wait_reply(short i, DWORD ms)
{
    static MSG m;
    DWORD t0 = GetTickCount();
    while (!cv[i].done) {
        if (cv[i].dead || !IsWindow(cv[i].peer))
            return 0;
        if (GetTickCount() - t0 >= ms)
            return 0;
        if (PeekMessage((MSG FAR *)&m, 0, WM_DDE_INITIATE, WM_DDE_EXECUTE, 1))
            DispatchMessage((MSG FAR *)&m);
        else
            Yield();
    }
    return 1;
}

DWORD API DdeClientTransaction(const BYTE FAR *data, DWORD n, DWORD hc, DWORD item,
                               WORD fmt, WORD type, DWORD tmo, DWORD FAR *res)
{
    short i = conv_of(hc);
    WORD g = 0, a = 0, msg, x = type & ~(XTYPF_NODATA | XTYPF_ACKREQ | XTYPF_NOBLOCK);
    WORD hd = 0, err;
    BYTE ii;
    static char s[256];
    if (res)
        *res = 0;
    if (i < 0 || !cv[i].client) {
        seterr_task(DMLERR_INVALIDPARAMETER);
        return 0;
    }
    ii = cv[i].ii;
    if (cv[i].wait) {
        seterr(ii, DMLERR_REENTRANCY);
        return 0;
    }
    if (cv[i].dead || !IsWindow(cv[i].peer)) {
        seterr(ii, DMLERR_NO_CONV_ESTABLISHED);
        return 0;
    }
    if (!fmt && (x == XTYP_REQUEST || x == XTYP_POKE || x == XTYP_ADVSTART)) {
        seterr(ii, DMLERR_INVALIDPARAMETER);
        return 0;
    }
    if (x == XTYP_ADVSTOP && lk_client(i, (WORD)item, fmt) < 0 && lk_new() >= 0) {
        seterr(ii, DMLERR_NOTPROCESSED);        /* gibt es nicht         */
        return 0;
    }
    cv[i].lasterr = 0;
    if (item && GlobalGetAtomName((WORD)item, s, sizeof(s)))
        a = GlobalAddAtom(s);
    /* Daten: Zeiger mit Laenge oder (n = -1) ein Datenblock */
    if (x == XTYP_EXECUTE || x == XTYP_POKE) {
        WORD src = 0;
        if (n == 0xFFFFFFFFUL)
            src = (WORD)(DWORD)data;
        else
            src = dh_new(data, n, (WORD)item, fmt, 0);
        if (!src) {
            seterr(ii, DMLERR_MEMORY_ERROR);
            return 0;
        }
        if (x == XTYP_EXECUTE) {                /* Befehle: Text ohne Kopf */
            DWORD k = DH(src)->size;
            g = GlobalAlloc(0x2042, k + 1);
            if (g)
                fmemcpy((void FAR *)GlobalLock(g), DPTR(src), (WORD)k);
        } else {
            DH(src)->fmt = fmt;
            g = dh_to_dde(src, DDE_FRELEASE);
        }
        if (n != 0xFFFFFFFFUL || !(DH(src)->flags & HDATA_APPOWNED))
            GlobalFree(src);
        if (!g) {
            seterr(ii, DMLERR_MEMORY_ERROR);
            return 0;
        }
    }
    switch (x) {
    case XTYP_REQUEST:
        msg = WM_DDE_REQUEST;
        PostMessage(cv[i].peer, msg, cv[i].hw, MAKELONG(fmt, a));
        break;
    case XTYP_EXECUTE:
        msg = WM_DDE_EXECUTE;
        PostMessage(cv[i].peer, msg, cv[i].hw, MAKELONG(0, g));
        break;
    case XTYP_POKE:
        msg = WM_DDE_POKE;
        PostMessage(cv[i].peer, msg, cv[i].hw, MAKELONG(g, a));
        break;
    case XTYP_ADVSTART: {
        BYTE FAR *p;
        msg = WM_DDE_ADVISE;
        g = GlobalAlloc(0x2042, 4);
        if (!g)
            return 0;
        p = (BYTE FAR *)GlobalLock(g);
        *(WORD FAR *)p = (type & XTYPF_NODATA ? DDE_FDEFERUPD : 0) |
                         (type & XTYPF_ACKREQ ? DDE_FACKREQ : 0);
        *(WORD FAR *)(p + 2) = fmt;
        PostMessage(cv[i].peer, msg, cv[i].hw, MAKELONG(g, a));
        break;
    }
    case XTYP_ADVSTOP:
        msg = WM_DDE_UNADVISE;
        PostMessage(cv[i].peer, msg, cv[i].hw, MAKELONG(fmt, a));
        break;
    default:
        if (a) GlobalDeleteAtom(a);
        seterr(ii, DMLERR_INVALIDPARAMETER);
        return 0;
    }
    cv[i].wait = msg;
    cv[i].sent = g;
    cv[i].wtype = x;
    cv[i].nodata = (type & XTYPF_NODATA) != 0;
    cv[i].witem = (WORD)item;
    cv[i].wfmt = fmt;
    cv[i].done = 0;
    cv[i].ok = 0;
    cv[i].rdata = 0;
    if (tmo == TIMEOUT_ASYNC) {                 /* Antwort ueber XACT_COMPLETE */
        cv[i].xid = xid_next++;
        if (res)
            *res = cv[i].xid;
        return 1;
    }
    cv[i].xid = 0;
    if (!wait_reply(i, tmo ? tmo : 1)) {
        cv[i].wait = 0;
        err = x == XTYP_REQUEST ? DMLERR_DATAACKTIMEOUT :
              x == XTYP_EXECUTE ? DMLERR_EXECACKTIMEOUT :
              x == XTYP_POKE ? DMLERR_POKEACKTIMEOUT :
              x == XTYP_ADVSTART ? DMLERR_ADVACKTIMEOUT : DMLERR_UNADVACKTIMEOUT;
        cv[i].lasterr = err;
        if (cv[i].dead) {
            err = DMLERR_SERVER_DIED;
            if (cv[i].used && cv[i].hw == (WORD)hc)
                conv_free(i);
        }
        seterr(ii, err);
        return 0;
    }
    cv[i].wait = 0;
    if (res)
        *res = cv[i].rstat;
    if (!cv[i].ok) {
        seterr(ii, cv[i].rstat & DDE_FBUSY ? DMLERR_BUSY : DMLERR_NOTPROCESSED);
        cv[i].lasterr = in[ii].err;
        return 0;
    }
    hd = cv[i].rdata;
    return x == XTYP_REQUEST ? hd : 1;
}

BOOL API DdeAbandonTransaction(DWORD id, DWORD hc, DWORD xid)
{
    short i = conv_of(hc);
    (void)id;
    if (i >= 0 && (!xid || cv[i].xid == xid)) {
        cv[i].wait = 0;
        cv[i].xid = 0;
    }
    return 1;
}

/* ---- Server: Unterhaltung annehmen ---- */
static BOOL svc_match(BYTE ii, WORD as)
{
    short k;
    static char s[256], t[256];
    if (!as)
        return 1;
    if (!in[ii].filter && !in[ii].sv[0])
        return 1;                               /* ohne Anmeldung: alles fragen */
    GlobalGetAtomName(as, s, sizeof(s));
    for (k = 0; k < NSV; k++)
        if (in[ii].sv[k] && GlobalGetAtomName(in[ii].sv[k], t, sizeof(t)) &&
            !fstricmp(s, t))
            return 1;
    return !in[ii].filter;
}

/* Antwort auf INITIATE: Unterhaltungsfenster anlegen und ACK schicken */
static void accept(BYTE ii, HWND client, WORD svc, WORD topic)
{
    static char s[256];
    short ci = conv_new(ii, 0, 0, 0);
    WORD as = 0, at = 0;
    if (ci < 0)
        return;
    if (svc && GlobalGetAtomName(svc, s, sizeof(s)))
        as = GlobalAddAtom(s);
    if (topic && GlobalGetAtomName(topic, s, sizeof(s)))
        at = GlobalAddAtom(s);
    cv[ci].svc = as;
    cv[ci].topic = at;
    cv[ci].peer = client;
    {
        WORD a1 = 0, a2 = 0;
        if (as && GlobalGetAtomName(as, s, sizeof(s))) a1 = GlobalAddAtom(s);
        if (at && GlobalGetAtomName(at, s, sizeof(s))) a2 = GlobalAddAtom(s);
        send_msg(client, WM_DDE_ACK, cv[ci].hw, MAKELONG(a1, a2));
    }
    call_cb(ii, XTYP_CONNECT_CONFIRM, 0, cv[ci].hw, at, as, 0, 0, 0);
}

static short conv_by_wnd(HWND h);
static void on_initiate(BYTE ii, HWND client, DWORD lp)
{
    WORD as = LOWORD(lp), at = HIWORD(lp);
    short k = conv_by_wnd(client);
    if (k >= 0 && cv[k].ii == ii)               /* nie mit sich selbst    */
        return;
    if (!svc_match(ii, as))
        return;
    if (as && at) {                             /* bestimmter Dienst + Thema */
        if (call_cb(ii, XTYP_CONNECT, 0, 0, at, as, 0, 0, 0))
            accept(ii, client, as, at);
        return;
    }
    /* Platzhalter: XTYP_WILDCONNECT liefert Paare (Dienst, Thema) */
    {
        DWORD r = call_cb(ii, XTYP_WILDCONNECT, 0, 0, at, as, 0, 0, 0);
        WORD h = (WORD)r;
        if (h && dh_ok(h)) {
            DWORD FAR *pr = (DWORD FAR *)DPTR(h);
            WORD n = (WORD)(DH(h)->size / 8);
            for (k = 0; k < (short)n && pr[2 * k]; k++)
                accept(ii, client, (WORD)pr[2 * k], (WORD)pr[2 * k + 1]);
            if (!(DH(h)->flags & HDATA_APPOWNED))
                GlobalFree(h);
        } else if (as && !at) {
            /* kein Platzhalter-Rueckruf: Dienst ohne Thema geht nicht */
        }
    }
}

/* SendMessage(HWND_BROADCAST, WM_DDE_INITIATE) (user.c): an die
   Horchfenster aller Instanzen weiterreichen */
void ddeml_initiate(HWND client, DWORD lp)
{
    short i;
    for (i = 0; i < NIN; i++)
        if (in[i].used && in[i].lsn && IsWindow(in[i].lsn) && in[i].lsn != client) {
            send_msg(in[i].lsn, WM_DDE_INITIATE, client, lp);
        }
}

/* ---- Server: Advise ---- */
static BOOL lk_hit(short k, DWORD id, DWORD topic, DWORD item)
{
    struct conv *c = &cv[lk[k].cvi];
    return lk[k].used == 1 && c->used && !c->dead && c->ii == (BYTE)(id - 1) &&
           !(topic && DdeCmpStringHandles(c->topic, topic)) &&
           !(item && DdeCmpStringHandles(lk[k].item, item));
}

/* Wie Windows 3.1 (R_IPC "PostAdvise*"): die juengste Verbindung zuerst;
   warme Verbindungen (XTYPF_NODATA) melden sich ohne XTYP_ADVREQ; dessen
   Zaehler nennt, wie oft dasselbe Format noch gefragt wird */
BOOL API DdePostAdvise(DWORD id, DWORD topic, DWORD item)
{
    struct inst FAR *p = inst_of(id);
    WORD last = 0xFFFF;
    if (!p)
        return 0;
    for (;;) {
        struct conv *c;
        short k = -1, j;
        WORD n = 0, g = 0, a;
        static char s[256];
        for (j = 0; j < NLK; j++)
            if (lk[j].seq < last && lk_hit(j, id, topic, item) &&
                (k < 0 || lk[j].seq > lk[k].seq))
                k = j;
        if (k < 0)
            break;
        last = lk[k].seq;
        c = &cv[lk[k].cvi];
        if (!lk[k].nodata) {
            WORD hd;
            for (j = 0; j < NLK; j++)
                if (lk[j].seq < last && lk[j].fmt == lk[k].fmt && !lk[j].nodata &&
                    lk_hit(j, id, topic, item))
                    n++;
            hd = (WORD)call_cb(c->ii, XTYP_ADVREQ, lk[k].fmt, c->hw, c->topic,
                               lk[k].item, 0, n, 0);
            if (!hd || !dh_ok(hd))
                continue;
            if (lk[k].used != 1 || !c->used) {  /* im Rueckruf beendet   */
                if (!(DH(hd)->flags & HDATA_APPOWNED))
                    GlobalFree(hd);
                continue;
            }
            DH(hd)->fmt = lk[k].fmt;
            g = dh_to_dde(hd, (lk[k].ackreq ? DDE_FACKREQ : 0) | DDE_FRELEASE);
            if (!(DH(hd)->flags & HDATA_APPOWNED))
                GlobalFree(hd);
            if (!g)
                continue;
        }
        a = GlobalGetAtomName(lk[k].item, s, sizeof(s)) ? GlobalAddAtom(s) : 0;
        PostMessage(c->peer, WM_DDE_DATA, c->hw, MAKELONG(g, a));
    }
    return 1;
}

/* ---- Fensterprozedur der Unterhaltungen ---- */
static short conv_by_wnd(HWND h)
{
    short i;
    for (i = 0; i < NCV; i++)
        if (cv[i].used && cv[i].hw == h)
            return i;
    return -1;
}
static short inst_by_lsn(HWND h)
{
    short i;
    for (i = 0; i < NIN; i++)
        if (in[i].used && in[i].lsn == h)
            return i;
    return -1;
}

/* Antwort auf einen Auftrag (Kunde) fertig: asynchron -> XACT_COMPLETE */
static void reply_done(short i)
{
    cv[i].done = 1;
    if (cv[i].xid && cv[i].wait) {
        DWORD x = cv[i].xid;
        WORD hd = cv[i].ok && cv[i].wtype == XTYP_REQUEST ? cv[i].rdata :
                  cv[i].ok ? 1 : 0;
        cv[i].wait = 0;
        cv[i].xid = 0;
        call_cb(cv[i].ii, XTYP_XACT_COMPLETE, cv[i].wfmt, cv[i].hw, cv[i].topic,
                cv[i].witem, hd, x, cv[i].rstat);
    }
}

static void client_msg(short i, WORD m, HWND from, DWORD lp)
{
    struct conv *c = &cv[i];
    switch (m) {
    case WM_DDE_ACK:
        if (!c->peer) {                         /* Antwort auf INITIATE  */
            c->peer = from;
            ack_atoms(lp);
            return;
        }
        if (c->peer != from) {                  /* weiterer Server       */
            ack_atoms(lp);
            if (cur_many && cur_conn == i + 1) {
                short n = conv_new(c->ii, 1, c->svc, c->topic);
                if (n >= 0) {
                    cv[n].peer = from;
                    cv[n].list = c->list;
                    return;
                }
            }
            PostMessage(from, WM_DDE_TERMINATE, c->hw, 0);
            return;
        }
        if (!c->wait)
            return;
        c->rstat = LOWORD(lp);
        c->ok = (LOWORD(lp) & DDE_FACK) != 0;
        if (c->wait == WM_DDE_EXECUTE) {
            if (HIWORD(lp))                     /* gehoert immer uns     */
                GlobalFree(HIWORD(lp));
        } else {
            if (HIWORD(lp))
                GlobalDeleteAtom(HIWORD(lp));
        }
        if ((c->wait == WM_DDE_POKE || c->wait == WM_DDE_ADVISE) && !c->ok && c->sent)
            GlobalFree(c->sent);                /* abgelehnt: gehoert wieder uns */
        c->sent = 0;
        if (c->wait == WM_DDE_ADVISE && c->ok) {
            short k = lk_client(i, c->witem, c->wfmt);
            if (k < 0 && (k = lk_new()) >= 0)
                lk_set(k, LK_CLI, i, c->witem, c->wfmt);
            if (k >= 0)
                lk[k].nodata = c->nodata;
        }
        if (c->wait == WM_DDE_UNADVISE && c->ok) {
            short k;
            while ((k = lk_client(i, c->witem, c->wfmt)) >= 0)
                lk_free(k);
        }
        reply_done(i);
        return;
    case WM_DDE_DATA: {
        WORD g = LOWORD(lp), a = HIWORD(lp), fl = 0, hd;
        hd = g ? dde_to_dh(g, a, (WORD FAR *)&fl) : 0;
        if (g && (fl & DDE_FRELEASE))
            GlobalFree(g);
        if (c->wait == WM_DDE_REQUEST && (fl & DDE_FREQUESTED)) {
            c->rdata = hd;
            c->rstat = DDE_FACK;
            c->ok = hd != 0;
            if (fl & DDE_FACKREQ)
                PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG(DDE_FACK, a));
            else if (a)
                GlobalDeleteAtom(a);
            reply_done(i);
            return;
        }
        {                                       /* Advise-Daten          */
            short k = hd ? -1 : lk_client(i, a, 0);
            DWORD r = call_cb(c->ii, XTYP_ADVDATA,
                              hd ? DH(hd)->fmt : k >= 0 ? lk[k].fmt : 0,
                              c->hw, c->topic, a, hd, 0, 0);
            if (hd)
                GlobalFree(hd);
            if (fl & DDE_FACKREQ)
                PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG((WORD)r & 0xC0FF, a));
            else if (a)
                GlobalDeleteAtom(a);
        }
        return;
    }
    case WM_DDE_TERMINATE:
        if (from != c->peer)
            return;
        if (c->wait == WM_DDE_TERMINATE) {      /* Antwort auf unser Ende */
            c->done = 1;
            c->dead = 1;
            return;
        }
        c->dead = 1;
        PostMessage(from, WM_DDE_TERMINATE, c->hw, 0);
        from = c->hw;
        call_cb(c->ii, XTYP_DISCONNECT, 0, from, 0, 0, 0, 0, 0);
        if (!c->used || c->hw != from)          /* im Rueckruf getrennt  */
            return;
        if (c->wait && !c->xid)                 /* wer wartet, sieht     */
            return;                             /* dead und gibt frei    */
        if (c->wait)
            reply_done(i);
        if (c->used && c->hw == from)           /* danach ist der Griff  */
            conv_free(i);                       /* ungueltig (R_IPC)     */
        return;
    }
}

static void server_msg(short i, WORD m, HWND from, DWORD lp)
{
    struct conv *c = &cv[i];
    WORD lo = LOWORD(lp), hi = HIWORD(lp);
    if (from != c->peer)
        return;
    switch (m) {
    case WM_DDE_REQUEST: {
        WORD hd = (WORD)call_cb(c->ii, XTYP_REQUEST, lo, c->hw, c->topic, hi, 0, 0, 0);
        WORD g = 0;
        if (hd && dh_ok(hd)) {
            DH(hd)->fmt = lo;
            g = dh_to_dde(hd, DDE_FREQUESTED | DDE_FRELEASE);
            if (!(DH(hd)->flags & HDATA_APPOWNED))
                GlobalFree(hd);
        }
        if (g)
            PostMessage(from, WM_DDE_DATA, c->hw, MAKELONG(g, hi));
        else
            PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG(0, hi));
        return;
    }
    case WM_DDE_EXECUTE: {
        WORD hd = 0, st = 0;
        if (hi) {
            LPCSTR p = (LPCSTR)GlobalLock(hi);
            DWORD k = 0, n = GlobalSize(hi);
            while (k < n && p[(WORD)k])
                k++;
            hd = dh_new((const BYTE FAR *)p, k + 1, 0, 1, 0);
        }
        if (hd) {
            st = (WORD)call_cb(c->ii, XTYP_EXECUTE, 0, c->hw, c->topic, 0, hd, 0, 0);
            GlobalFree(hd);
        }
        PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG(st & 0xC0FF, hi));
        return;
    }
    case WM_DDE_POKE: {
        WORD fl = 0, hd = dde_to_dh(lo, hi, (WORD FAR *)&fl), st = 0;
        if (hd) {
            st = (WORD)call_cb(c->ii, XTYP_POKE, DH(hd)->fmt, c->hw, c->topic, hi,
                               hd, 0, 0);
            GlobalFree(hd);
        }
        if ((st & DDE_FACK) && (fl & DDE_FRELEASE))
            GlobalFree(lo);
        PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG(st & 0xC0FF, hi));
        return;
    }
    case WM_DDE_ADVISE: {
        WORD fl = 0, fmt = 0, ok = 0;
        short k;
        if (lo && GlobalSize(lo) >= 4) {
            BYTE FAR *p = (BYTE FAR *)GlobalLock(lo);
            fl = *(WORD FAR *)p;
            fmt = *(WORD FAR *)(p + 2);
        }
        if (call_cb(c->ii, XTYP_ADVSTART, fmt, c->hw, c->topic, hi, 0, 0, 0)) {
            if ((k = lk_new()) >= 0) {
                lk_set(k, 1, i, hi, fmt);
                lk[k].nodata = (fl & DDE_FDEFERUPD) != 0;
                lk[k].ackreq = (fl & DDE_FACKREQ) != 0;
                ok = 1;
            }
        }
        if (ok && lo)
            GlobalFree(lo);
        PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG(ok ? DDE_FACK : 0, hi));
        return;
    }
    case WM_DDE_UNADVISE: {
        short k;
        for (k = 0; k < NLK; k++)
            if (lk[k].used == 1 && lk[k].cvi == i &&
                (!hi || !DdeCmpStringHandles(lk[k].item, hi)) &&
                (!lo || lk[k].fmt == lo)) {
                call_cb(c->ii, XTYP_ADVSTOP, lk[k].fmt, c->hw, c->topic, lk[k].item,
                        0, 0, 0);
                lk_free(k);
            }
        PostMessage(from, WM_DDE_ACK, c->hw, MAKELONG(DDE_FACK, hi));
        return;
    }
    case WM_DDE_ACK:                            /* auf Advise-Daten      */
        if (hi)
            GlobalDeleteAtom(hi);
        return;
    case WM_DDE_TERMINATE:
        if (c->wait == WM_DDE_TERMINATE) {      /* Antwort auf unser Ende: */
            c->done = 1;                        /* kein XTYP_DISCONNECT -  */
            c->dead = 1;                        /* der Server von Delphi   */
            return;                             /* hat sein Objekt schon   */
        }                                       /* freigegeben             */
        c->dead = 1;
        PostMessage(from, WM_DDE_TERMINATE, c->hw, 0);
        from = c->hw;
        call_cb(c->ii, XTYP_DISCONNECT, 0, from, 0, 0, 0, 0, 0);
        if (c->used && c->hw == from)           /* im Rueckruf getrennt? */
            conv_free(i);
        return;
    }
}

LONG WPROC ddeml_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    if (m == WM_DMLREG) {                       /* reg_note              */
        i = inst_by_lsn(h);
        if (i >= 0)
            call_cb((BYTE)i, (WORD)lp, 0, 0, wp, wp, 0, 0, 0);
        GlobalDeleteAtom(wp);
        return 0;
    }
    if (m >= WM_DDE_INITIATE && m <= WM_DDE_EXECUTE) {
        if (m == WM_DDE_INITIATE) {
            i = inst_by_lsn(h);
            if (i >= 0)
                on_initiate((BYTE)i, wp, lp);
            return 0;
        }
        i = conv_by_wnd(h);
        if (i >= 0) {
            if (cv[i].client)
                client_msg(i, m, wp, lp);
            else
                server_msg(i, m, wp, lp);
        }
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}
