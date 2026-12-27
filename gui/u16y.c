/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - was einem Win16-Programm zu Windows 3.1 noch fehlte (6.8,
 * docs/WIN16-TEST.md "Luecken bis zur 6.8"): Blinken, Mausgrenzen,
 * systemmodale Fenster, Zeichensperre, gesperrte Bildlaufpfeile, Ziehen
 * von Dateien (WM_DROPFILES), Netzlaufwerke ueber WNet*, Pfadnamen.
 * Werte und Rueckgaben nach dem Vergleich mit Windows 3.11 (R_GAP).
 *
 * Modell large mit -zc -zt0 wie k16x.c: nichts in DGROUP. Was die
 * Oberflaeche davon beachten muss, steht in ulim und wnd.sbdis (gui.h).
 */
#include "gui.h"

WORD  API GlobalFree(WORD h);
LPVOID API GlobalLock(WORD h);
BOOL  API GlobalUnlock(WORD h);
WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
DWORD API _lwrite(WORD h, LPCSTR p, WORD n);
WORD  API f_shut(WORD h);
WORD  API GetTempFileName(BYTE drv, LPCSTR pre, WORD uniq, LPSTR buf);
WORD  API WNetGetUser(LPSTR user, WORD FAR *n);
BOOL  API DeleteFile(LPCSTR p);
void  API GetCursorPos(POINT FAR *p);
HWND  API SetActiveWindow(HWND h);
HWND  API GetActiveWindow(void);
HWND  cap_set(HWND h);                          /* user.c                */
DWORD API GetTickCount(void);
BOOL  API Yield(void);
short API lstrcmpi(LPCSTR a, LPCSTR b);

/* ---- Fenster ------------------------------------------------------------- */
/* Titel umschalten (inv) oder so zeichnen, wie das Fenster steht; Ergebnis
   ist der Zustand vorher. DefWindowProc merkt ihn in w->sized (NCA_*) */
BOOL API FlashWindow(HWND h, BOOL inv)
{
    struct wnd FAR *w = wptr(h);
    int echt, war;
    if (!w)
        return 0;
    echt = GetActiveWindow() == h;
    war = w->sized & NCA ? (w->sized & NCA_ON) != 0 : echt;
    send_msg(h, 0x0086, inv ? !war : echt, 0);  /* WM_NCACTIVATE         */
    return war;
}

void API ClipCursor(const RECT FAR *r)
{
    POINT p;
    ulim.clip_on = r != 0;
    if (!r)
        return;
    ulim.clip = *r;
    ulim.clip_t = cur_task;
    GetCursorPos(&p);
    mou_clip(&p.x, &p.y);
}
void API GetClipCursor(LPRECT r)
{
    if (ulim.clip_on)
        *r = ulim.clip;
    else {
        r->left = r->top = 0;
        r->right = SCR_W;
        r->bottom = SCR_H;
    }
}

HWND API GetSysModalWindow(void) { return wptr(ulim.sysm) ? ulim.sysm : 0; }
HWND API SetSysModalWindow(HWND h)
{
    HWND o = GetSysModalWindow();
    ulim.sysm = wptr(h) ? h : 0;
    if (ulim.sysm && GetActiveWindow() != h)
        SetActiveWindow(h);
    return o;
}
/* wie systemmodal, aber nur einmal zur Zeit */
BOOL API LockInput(WORD rsv, HWND h, BOOL lock)
{
    (void)rsv;
    if (lock) {
        if (GetSysModalWindow() || !wptr(h))
            return 0;
        SetSysModalWindow(h);
    } else
        ulim.sysm = 0;
    return 1;
}
/* fuer Debugger: wartet die Task auf eine Antwort? Hier nie zu sehen */
BOOL API QuerySendMessage(WORD h1, WORD h2, WORD h3, MSG FAR *m)
{
    (void)h1; (void)h2; (void)h3; (void)m;
    return 0;
}

BOOL API LockWindowUpdate(HWND h)
{
    HWND o = ulim.lk;
    if (h) {
        if (o || !wptr(h))
            return 0;
        ulim.lk = h;
        ulim.lk_used = 0;
        win_gen++;                              /* Beschneidung neu      */
        return 1;
    }
    if (!o)
        return 0;
    ulim.lk = 0;
    win_gen++;
    if (ulim.lk_used && wptr(o)) {              /* jemand wollte zeichnen */
        WORD i;
        for (i = 0; i < ww_top; i++)
            if (ww[i].used && ww[i].visible && (HW(i) == o || IsChild(o, HW(i)))) {
                ww[i].need_ncpaint = 1, ww[i].ncsub = 0, pend_any = 1;
                InvalidateRect(HW(i), 0, 1);
            }
    }
    return 1;
}

/* bar 0 waagerecht, 1 senkrecht, 2 Steuerelement, 3 beide; fl: 1 links/
   oben, 2 rechts/unten gesperrt -> geaendert? */
BOOL API EnableScrollBar(HWND h, WORD bar, WORD fl)
{
    struct wnd FAR *w = wptr(h);
    WORD m, v;
    if (!w || bar > 3 || fl > 3)
        return 0;
    m = bar == 3 ? 15 : (bar == 2 ? w->style & 1 : bar) ? 12 : 3;
    v = (fl | fl << 2) & m;
    if (v == (w->sbdis & m) || (v && !(v & ~w->sbdis)))
        return 0;                               /* war schon so gesperrt */
    w->sbdis = w->sbdis & ~m | v;
    if (bar == 2) {
        EnableWindow(h, fl != 3);
        InvalidateRect(h, 0, 0);
    } else
        w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    return 1;
}

/* Tasten oder Mausklicks in der eigenen Schlange? */
BOOL API GetInputState(void)
{
    struct wtask *k;
    WORD i;
    if (cur_task < 0)
        return 0;
    k = &wt[cur_task];
    for (i = k->qh; i != k->qt; i = (i + 1) % NQ) {
        WORD m = TQ(k)[i].message;
        if ((m >= 0x0100 && m <= 0x0108) || (m > 0x0200 && m <= 0x0209))
            return 1;
    }
    return 0;
}

/* Zieht der Benutzer (Maus mehr als 2 Punkte weg) oder klickt er nur? */
BOOL API DragDetect(HWND h, POINT p)
{
    static MSG m;
    HWND oc = cap_set(h);
    BOOL r = 0;
    while (user_get_msg(&m, 0, 0, 0, 1, 1)) {
        if (m.message == 0x0202 || (m.message == 0x0100 && m.wParam == 0x1B))
            break;
        if (m.message == 0x0200) {
            short dx = m.pt.x - p.x, dy = m.pt.y - p.y;
            if (dx > 2 || dx < -2 || dy > 2 || dy < -2) {
                r = 1;
                break;
            }
        } else if (m.message < 0x0100 || m.message > 0x0209)
            DispatchMessage(&m);
    }
    if (m.message == 0x0012)                    /* WM_QUIT behalten      */
        PostQuitMessage(m.wParam);
    cap_set(wptr(oc) ? oc : 0);
    return r;
}

/* 0 = alles, 1 = GDI, 2 = USER */
WORD API GetFreeSystemResources(WORD what)
{
    return what == 1 ? gdi_freep() : sys_res();
}

/* Knoepfe SEB_*: 1 OK, 2 Abbrechen, 3 Ja, 4 Nein, 5 Wiederholen,
   6 Beenden, 7 Ignorieren, 8 Schliessen, Bit 15 = Vorgabe. Der eigene
   Meldungskasten kennt nur die ueblichen Gruppen -> 1..3 */
short API SysErrorBox(LPCSTR text, LPCSTR cap, WORD b1, WORD b2, WORD b3)
{
    static const BYTE seb[8] = { 0, 1, 2, 6, 5, 7, 3, 4 };      /* ID* -> SEB_* */
    WORD b[3], i, k = 0, t = 0, r;
    b[0] = b1; b[1] = b2; b[2] = b3;
    for (i = 0; i < 3; i++) {
        if (b[i] & 0x8000)
            t = i << 8;                         /* MB_DEFBUTTON2/3       */
        b[i] &= 0x7FFF;
        if (b[i] < 16)
            k |= 1u << b[i];
    }
    k &= ~1u;
    if (k == (1u << 5 | 1u << 6 | 1u << 7)) t |= 2;
    else if (k == (1u << 2 | 1u << 3 | 1u << 4)) t |= 3;
    else if (k == (1u << 3 | 1u << 4)) t |= 4;
    else if (k == (1u << 2 | 1u << 5)) t |= 5;
    else if (k & (k - 1)) t |= 1;               /* sonst OK, Abbrechen   */
    r = MessageBox(0, text, cap, 0x1000 | 0x0010 | t);
    for (i = 0; i < 3; i++)
        if (r < 8 && b[i] == seb[r])
            return i + 1;
    return r == 2 && b[1] ? 2 : 1;
}

/* ---- Pfadnamen ----------------------------------------------------------- */
WORD API OpenPathName(LPCSTR p, WORD mode) { return _lopen(p, mode); }
short API DeletePathName(LPCSTR p) { return DeleteFile(p) ? 0 : -1; }

/* ---- Ziehen von Dateien --------------------------------------------------
   HDROP: { WORD Laenge 8; POINT Stelle; BOOL ausserhalb des Clients; Namen
   mit Null, am Ende eine zweite Null } im Speicher, den WM_DROPFILES
   uebergibt; der Datei-Manager legt ihn an (GnDropFiles in wheel.c) */
void API DragAcceptFiles(HWND h, BOOL on)
{
    struct wnd FAR *w = wptr(h);
    if (w)
        w->exstyle = on ? w->exstyle | 0x10 : w->exstyle & ~0x10UL;
}
/* n = 0xFFFF: Zahl; sonst Name i, immer die volle Laenge zurueck */
WORD API DragQueryFile(WORD hd, WORD i, LPSTR buf, WORD n)
{
    WORD FAR *p = GlobalLock(hd);
    LPCSTR s;
    WORD k = 0;
    if (!p)
        return 0;
    for (s = (LPCSTR)p + p[0]; *s; s += fstrlen(s) + 1, k++)
        if (k == i)
            break;
    if (i != 0xFFFF) {
        k = *s ? fstrlen(s) : 0;
        if (k && buf && n)
            fstrncpy(buf, s, n);
    }
    GlobalUnlock(hd);
    return k;
}
BOOL API DragQueryPoint(WORD hd, POINT FAR *pt)
{
    WORD FAR *p = GlobalLock(hd);
    BOOL r;
    if (!p)
        return 0;
    pt->x = p[1];
    pt->y = p[2];
    r = !p[3];
    GlobalUnlock(hd);
    return r;
}
void API DragFinish(WORD hd) { GlobalFree(hd); }

/* ---- WNet*: Laufwerke und Drucker von NET USE ----------------------------
   Ohne TCP/IP antwortet alles wie Windows ohne Netz (Faehigkeiten 0,
   WN_NOT_SUPPORTED). Verbinden laeuft ueber NET.EXE, die auch den Dienst
   startet. Durchsuchen- und Verbindungsdialog gibt es nicht. */
#define WN_NOT_SUPPORTED  0x01
#define WN_NET_ERROR      0x02
#define WN_MORE_DATA      0x03
#define WN_BAD_VALUE      0x05
#define WN_NOT_CONNECTED  0x30
#define WN_OPEN_FILES     0x31
#define WN_BAD_NETNAME    0x32
#define WN_BAD_LOCALNAME  0x33
#define WN_ALREADY        0x34
static struct { struct fapi_netif nif; struct fapi_ufsreg rg; char cl[240]; } nw;
static WORD nw_err;
static char nw_f[144], nw_u[40];
#define NSEL    SELOF((void FAR *)&nw)
#define NOFF(m) OFFOF((void FAR *)&nw.m)

static int net_ok(void)
{
    nw.nif.ifc = 0;
    return !NK_FAILED(fapi_sel(NKD_NET, NSEL, NET_IFINFO, NOFF(nif), sizeof(nw.nif)));
}
static BYTE upc(BYTE c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
/* "X:" oder "LPT1[:]" -> Nummer wie bei UFS_*, FFFFh = ungueltig */
static WORD net_dev(LPCSTR s)
{
    if (upc(s[0]) >= 'A' && upc(s[0]) <= 'Z' && s[1] == ':' && !s[2])
        return upc(s[0]) - 'A';
    if (upc(s[0]) == 'L' && upc(s[1]) == 'P' && upc(s[2]) == 'T' && s[3] >= '1' && s[3] <= '3' &&
        (!s[4] || (s[4] == ':' && !s[5])))
        return UFS_LPT + (s[3] - '1');
    return 0xFFFF;
}
static int net_info(WORD d)                     /* verbunden? -> nw.rg   */
{
    return !fapi_sel(FAPI_UFS, NSEL, UFS_INFO, d, NOFF(rg));
}
static WORD ne(WORD r)
{
    if (r && r != WN_NOT_SUPPORTED)
        nw_err = r;
    return r;
}
static WORD net_pre(LPCSTR dev, WORD FAR *d)
{
    if (!net_ok())
        return WN_NOT_SUPPORTED;
    *d = net_dev(dev);
    return *d == 0xFFFF ? WN_BAD_LOCALNAME : 0;
}

WORD API WNetGetCaps(WORD n)
{
    if (!net_ok())
        return 0;
    switch (n) {
    case 1:  return 0x030A;                     /* WNNC_SPEC_VERSION     */
    case 2:  return 0x0200;                     /* Art: LAN Manager      */
    case 3:  return 0x0100;                     /* Version des Treibers  */
    case 4:  return 1;                          /* WNetGetUser           */
    case 6:  return 1 | 2 | 4;                  /* Add, Cancel, Get      */
    case 10: return 1 | 2;                      /* GetError, -Text       */
    }
    return 0;
}
WORD API WNetGetConnection(LPSTR dev, LPSTR name, WORD FAR *n)
{
    WORD d, r = net_pre(dev, &d), k;
    if (r)
        return ne(r);
    if (!net_info(d))
        return ne(WN_NOT_CONNECTED);
    k = fstrlen(nw.rg.name) + 1;
    if (k > *n) {
        *n = k;
        return ne(WN_MORE_DATA);
    }
    fstrncpy(name, nw.rg.name, k);
    *n = k;
    return 0;
}
static void cl_add(LPCSTR s)
{
    WORD k = fstrlen(nw.cl);
    if (k + 1 < sizeof(nw.cl))
        fstrncpy(nw.cl + k, s, sizeof(nw.cl) - k);
}
WORD API WNetAddConnection(LPSTR name, LPSTR pw, LPSTR dev)
{
    WORD d, r = net_pre(dev, &d), h;
    DWORD t0;
    if (r)
        return ne(r);
    if (name[0] != '\\' || name[1] != '\\' || fstrlen(name) >= sizeof(nw.rg.name))
        return ne(WN_BAD_NETNAME);
    if (net_info(d))
        return ne(WN_ALREADY);
    /* das Kennwort steht nie in der Befehlszeile (Task-Manager), sondern in
       einer Datei, die NET.EXE am Ende loescht - auch wenn es nicht klappt */
    if (!GetTempFileName(0, "nw", 0, nw_f) || (h = _lcreat(nw_f, 0)) == 0xFFFF)
        return ne(WN_NET_ERROR);
    if (pw)
        _lwrite(h, pw, fstrlen(pw));
    f_shut(h);
    GetWindowsDirectory(nw.cl, 80);
    if (nw.cl[fstrlen(nw.cl) - 1] != '\\')
        cl_add("\\");
    cl_add("NET.EXE USE ");
    cl_add(dev);
    cl_add(" \"");
    cl_add(name);
    cl_add("\" /NOSAVE /K:");
    cl_add(nw_f);
    h = 40;
    if (pw && pw[0] && !WNetGetUser(nw_u, &h)) {
        cl_add(" /USER:");
        cl_add(nw_u);
    }
    r = fapi_sel(NK_EXECPGM, NSEL, NOFF(cl), EXEC_DETACH, 0);
    for (t0 = GetTickCount(); !r && GetTickCount() - t0 < 65000UL; ) {
        if (net_info(d))
            return 0;
        if ((h = _lopen(nw_f, 0)) == 0xFFFF)    /* NET ist fertig        */
            return net_info(d) ? 0 : ne(WN_NET_ERROR);
        f_shut(h);
        fapi_call(NK_SLEEP, 50, 0, 0);
        Yield();
    }
    DeletePathName(nw_f);
    return ne(WN_NET_ERROR);
}
/* dev: Laufwerk, Drucker oder \\Rechner\Freigabe. Offene Dateien haelt der
   Kernel fest, erzwingen (force) geht nicht */
WORD API WNetCancelConnection(LPSTR dev, BOOL force)
{
    WORD d, r, k;
    (void)force;
    if (dev[0] == '\\') {
        if (!net_ok())
            return WN_NOT_SUPPORTED;
        for (d = 0; d < UFS_LPT + 3; d = d == 25 ? UFS_LPT : d + 1)
            if (net_info(d) && !lstrcmpi(nw.rg.name, dev))
                break;
        if (d == UFS_LPT + 3)
            return ne(WN_NOT_CONNECTED);
    } else if ((r = net_pre(dev, &d)) != 0)
        return ne(r);
    r = fapi_sel(FAPI_UFS, NSEL, UFS_DEL, d, 0);
    if (!r)                                     /* der Dienst raeumt noch auf */
        for (k = 0; k < 50 && net_info(d); k++)
            fapi_call(NK_SLEEP, 100, 0, 0);
    return ne(r == NK_E_INUSE ? WN_OPEN_FILES : r ? WN_NOT_CONNECTED : 0);
}
WORD API WNetGetError(WORD FAR *e)
{
    if (!net_ok())
        return WN_NOT_SUPPORTED;
    *e = nw_err;
    return 0;
}
WORD API WNetGetErrorText(WORD e, LPSTR buf, WORD FAR *n)
{
    LPCSTR s;
    if (!net_ok())
        return WN_NOT_SUPPORTED;
    s = e == WN_NOT_CONNECTED ? "Das Laufwerk ist nicht verbunden." :
        e == WN_OPEN_FILES ? "Auf dem Laufwerk sind noch Dateien offen." :
        e == WN_BAD_NETNAME ? "Der Netzwerkname ist ung\xFCltig." :
        e == WN_BAD_LOCALNAME ? "Der Laufwerks- oder Druckername ist ung\xFCltig." :
        e == WN_ALREADY ? "Das Laufwerk ist schon verbunden." :
        "Der Rechner, die Freigabe oder das Kennwort stimmt nicht.";
    fstrncpy(buf, s, *n);
    *n = fstrlen(buf) + 1;
    return 0;
}
WORD API WNetDeviceMode(HWND h) { (void)h; return WN_NOT_SUPPORTED; }
WORD API WNetBrowseDialog(HWND h, WORD art, LPSTR p) { (void)h; (void)art; (void)p; return WN_NOT_SUPPORTED; }
WORD API WNetConnectionDialog(HWND h, WORD art) { (void)h; (void)art; return WN_NOT_SUPPORTED; }
