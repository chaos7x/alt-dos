/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 7: In-Place-Aktivierung (OLE2.DLL
 * OleCreateMenuDescriptor, OleSetMenuDescriptor, OleDestroyMenuDescriptor,
 * OleTranslateAccelerator, IsAccelerator).
 *
 * Beim Bearbeiten an Ort und Stelle legt der Server sein Fenster als
 * Kindfenster in das Dokument des Containers und teilt sich mit ihm die
 * Menueleiste: der Container fuellt die Gruppen Datei/Container/Fenster
 * (IOleInPlaceFrame::InsertMenus), der Server Bearbeiten/Objekt/Hilfe; die
 * sechs Gruppenbreiten stehen im OLEMENUGROUPWIDTHS. Der Menuedeskriptor
 * (OleCreateMenuDescriptor) merkt sich Leiste und Breiten;
 * OleSetMenuDescriptor haengt ihn an das Rahmenfenster des Containers.
 * Von da an gehen die Menuenachrichten des Rahmens (WM_INITMENU an beide,
 * WM_INITMENUPOPUP, WM_MENUSELECT und das WM_COMMAND eines Menuepunkts)
 * an das Fenster des Servers, sobald der Punkt in einer Gruppe des Servers
 * liegt. Windows/OLE 2 tun das ueber WH_GETMESSAGE/WH_CALLWNDPROC-Haken der
 * Task des Rahmens; hier fragen dieselben Stellen (hook_cwp, hook_getmsg
 * in gui/u16x.c) die Tabelle ip[] - das WM_COMMAND geht per SendMessage an
 * den Server (laeuft in dessen Task), das Original wird WM_NULL.
 *
 * Die Schnittstellen IOleWindow, IOleInPlaceObject, -ActiveObject,
 * -UIWindow, -Frame und -Site laufen ueber den Querruf (gui/olerpc.c);
 * der Standard-Handler (gui/oledh.c) reicht Anfragen nach ihnen an den
 * laufenden Server weiter.
 *
 * Herkunft: Ablauf nach Wine-20020228 dlls/ole32/ole2.c (OLEMenu_*,
 * OleCreateMenuDescriptor, OleSetMenuDescriptor, IsAccelerator,
 * OleTranslateAccelerator; X11-Lizenz) als Landkarte, Code eigen;
 * Nachrichten in der Form von Win16 (WM_MENUSELECT: Flags in LOWORD von
 * lParam, Menue des Popups in wParam).
 */
#include "gui.h"
#include "ole2.h"

short API GetMenuItemCount(HMENU h);
HMENU API GetSubMenu(HMENU h, short pos);
short API GetKeyState(short vk);
BOOL  API GlobalUnlock(WORD h);

#define WM_NULL          0x0000
#define WM_INITMENU      0x0116
#define WM_INITMENUPOPUP 0x0117
#define WM_MENUSELECT    0x011F
#define WM_COMMAND       0x0111
#define WM_KEYDOWN       0x0100
#define WM_CHAR          0x0102
#define WM_SYSKEYDOWN    0x0104
#define WM_SYSCHAR       0x0106
#define MF_POPUP         0x0010
#define MF_SYSMENU       0x2000
#define FVIRTKEY         0x01
#define FSHIFT           0x04
#define FCONTROL         0x08
#define FALT             0x10
#define E_UNEXPECTED     0x8000FFFFUL

/* Deskriptor (globaler Block, Griff = HOLEMENU) */
struct omd {
    long  width[6];                             /* OLEMENUGROUPWIDTHS   */
    WORD  hm;                                   /* gemeinsame Leiste    */
    HWND  frame, act;                           /* Rahmen, Server-Fenster */
    BYTE  server;                               /* letztes Popup gehoert dem Server */
};
#define NIP 8
static struct { WORD h; HWND frame; int task; } ip[NIP];   /* angehaengt */
extern WORD __far nip;                               /* auch user.c send_msg          */

static const char __far s_set[] = "OLE: Menuedeskriptor am Rahmen ";
static const char __far s_cmd[] = "OLE: Menuebefehl an den Server ";

WORD API OleCreateMenuDescriptor(WORD hm, long FAR *w)
{
    WORD h, i;
    struct omd FAR *d;
    if (!hm || !w)
        return 0;
    h = GlobalAlloc(0x2042, sizeof(struct omd));    /* SHARE|MOVEABLE|ZEROINIT */
    if (!h || (d = (struct omd FAR *)GlobalLock(h)) == 0)
        return 0;
    for (i = 0; i < 6; i++)
        d->width[i] = w[i];
    d->hm = hm;
    GlobalUnlock(h);
    return h;
}

static void ip_drop(WORD i)
{
    ip[i] = ip[--nip];
}

HRES API OleDestroyMenuDescriptor(WORD h)
{
    WORD i;
    for (i = 0; i < nip; i++)
        if (ip[i].h == h) {
            ip_drop(i);
            break;
        }
    if (h)
        GlobalFree(h);
    return S_OK;
}

HRES API OleSetMenuDescriptor(WORD h, HWND fr, HWND act, PUNK f, PUNK a)
{
    struct omd FAR *d;
    WORD i;
    (void)f; (void)a;                           /* Hilfe mit F1: nicht hier */
    if (!fr || (h && !act))
        return E_INVALIDARG;
    for (i = 0; i < nip; i++)
        if (ip[i].frame == fr)
            break;
    if (!h) {                                   /* abhaengen */
        if (i < nip)
            ip_drop(i);
        return S_OK;
    }
    if (i < nip)                                /* wie OLE 2: erst abhaengen */
        return E_FAIL;
    if (nip >= NIP || (d = (struct omd FAR *)GlobalLock(h)) == 0)
        return E_UNEXPECTED;
    d->frame = fr;
    d->act = act;
    d->server = 0;
    GlobalUnlock(h);
    ip[nip].h = h;
    ip[nip].frame = fr;
    ip[nip].task = cur_task;
    nip++;
    glogfn(s_set, fr);
    return S_OK;
}

/* Position des Popups pm in der Leiste hm (auch tiefer verschachtelt) */
static short top_pos(HMENU hm, HMENU pm, int tief)
{
    short i, n = GetMenuItemCount(hm);
    HMENU s;
    for (i = 0; i < n; i++) {
        s = GetSubMenu(hm, i);
        if (!s)
            continue;
        if (s == pm || (tief < 4 && top_pos(s, pm, tief + 1) >= 0))
            return i;
    }
    return -1;
}
/* gehoert Popup pm zu einer Gruppe des Servers (1, 3, 5)? */
static void set_server(struct omd FAR *d, HMENU pm)
{
    short p = top_pos(d->hm, pm, 0), g;
    long n = 0;
    d->server = 0;
    if (p < 0)
        return;
    for (g = 0; g < 6; g++) {
        n += d->width[g];
        if (p < n) {
            d->server = (BYTE)(g & 1);
            return;
        }
    }
}

static struct omd FAR *find(HWND h, WORD FAR *hh)
{
    WORD i;
    for (i = 0; i < nip; i++)
        if (ip[i].frame == h) {
            *hh = ip[i].h;
            return (struct omd FAR *)GlobalLock(ip[i].h);
        }
    return 0;
}

/* SendMessage an den Rahmen (aus hook_cwp) */
void ole_menu_cwp(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct omd FAR *d;
    WORD hh;
    HWND act;
    if (!nip || (m != WM_INITMENU && m != WM_INITMENUPOPUP && m != WM_MENUSELECT) ||
        (d = find(h, &hh)) == 0)
        return;
    if (m == WM_INITMENU)
        d->server = 0;                          /* neu: beide bekommen es */
    else if (m == WM_INITMENUPOPUP)
        set_server(d, (HMENU)wp);
    else if (LOWORD(lp) & MF_SYSMENU) {
        GlobalUnlock(hh);
        return;
    } else if (LOWORD(lp) & MF_POPUP)
        set_server(d, (HMENU)wp);
    act = (m == WM_INITMENU || d->server) ? d->act : 0;
    GlobalUnlock(hh);
    if (act)
        send_msg(act, m, wp, lp);
}

/* entnommene Nachricht (aus hook_getmsg): Menuebefehl des Servers */
void ole_menu_getmsg(MSG FAR *m)
{
    struct omd FAR *d;
    WORD hh;
    HWND act = 0;
    if (!nip || m->message != WM_COMMAND || m->lParam || (d = find(m->hwnd, &hh)) == 0)
        return;
    if (d->server)
        act = d->act;
    GlobalUnlock(hh);
    if (!act)
        return;
    glogfn(s_cmd, m->wParam);
    m->message = WM_NULL;                       /* der Rahmen sieht nichts */
    send_msg(act, WM_COMMAND, m->wParam, 0);
}

/* Fenster weg (Task endet): Eintraege der Task loesen */
void ole_ip_task_end(int t)
{
    WORD i = 0;
    while (i < nip)
        if (ip[i].task == t)
            ip_drop(i);
        else
            i++;
}

/* Kuerzel aus der Tabelle ha (5 Byte je Eintrag: Flags, Taste, Befehl,
   letzter mit Bit 7) - nur pruefen, nicht ausfuehren */
BOOL API IsAccelerator(WORD ha, short n, MSG FAR *m, WORD FAR *cmd)
{
    BYTE FAR *p;
    WORD i, vk, sh;
    int virt, sft, ctl, alt;
    if (cmd)
        *cmd = 0;
    if (!ha || n <= 0 || !m)
        return 0;
    if (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN)
        virt = 1;
    else if (m->message == WM_CHAR || m->message == WM_SYSCHAR)
        virt = 0;
    else
        return 0;
    p = (BYTE FAR *)GlobalLock(ha);
    if (!p)
        p = (BYTE FAR *)MKFP(ha, 0);
    vk = m->wParam;
    sh = (WORD)(m->lParam >> 24);               /* Bits aus key_event */
    sft = (sh & 2) || GetKeyState(0x10) < 0;
    ctl = (sh & 4) || GetKeyState(0x11) < 0;
    alt = (sh & 0x20) != 0;                     /* Kontextbit 29 */
    for (i = 0; i < (WORD)n; i++, p += 5) {
        BYTE fl = p[0];
        if (*(WORD FAR *)(p + 1) == vk) {
            if (virt && (fl & FVIRTKEY) && !!(fl & FSHIFT) == sft &&
                !!(fl & FCONTROL) == ctl && !!(fl & FALT) == alt)
                goto treffer;
            if (!virt && !(fl & FVIRTKEY) && (!(fl & FALT) || alt))
                goto treffer;
        }
        if (fl & 0x80)
            break;
    }
    GlobalUnlock(ha);
    return 0;
treffer:
    if (cmd)
        *cmd = *(WORD FAR *)(p + 3);
    GlobalUnlock(ha);
    return 1;
}

/* Server: Kuerzel des Containers an dessen Rahmen weitergeben.
   fi = OLEINPLACEFRAMEINFO {cb, fMDIApp, hwndFrame, haccel, cAccelEntries} */
HRES API OleTranslateAccelerator(PUNK f, void FAR *fi, MSG FAR *m)
{
    WORD FAR *i = (WORD FAR *)fi;
    WORD cmd, w[5];
    if (!f || !i || !m)
        return E_INVALIDARG;
    if (!IsAccelerator(i[3], (short)i[4], m, &cmd))
        return S_FALSE;
    w[2] = OFFOF(m); w[3] = SELOF(m); w[4] = cmd;
    return ole_meth(f, 14, 5, w);               /* IOleInPlaceFrame::TranslateAccelerator */
}
