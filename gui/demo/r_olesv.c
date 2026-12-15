/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_OLESV.EXE: kleiner OLE-2-Server (EXE) fuer
 * R_OLE.EXE (docs/WIN16-TEST.md). Meldet mit /Embedding seine Klasse an
 * und bietet ein Objekt mit IOleObject, IPersistStorage und IDataObject.
 * Waehrend DoVerb ruft er die Client-Site des Containers (SaveObject ->
 * der Container ruft wieder IPersistStorage::Save hier), schreibt seine
 * Task in den Strom "Daten" und in CF_TEXT - so sieht der Container, in
 * welcher Task die Methoden liefen. Verb -5 (R_OLE Teil 7): an Ort und
 * Stelle im Fenster des Containers aktivieren, mit gemeinsamem Menue.
 * Protokoll R_OLESV.LOG.
 */
#include <windows.h>
#include "w16log.h"

#pragma disable_message(309)

typedef DWORD (FAR __cdecl *MF)();
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
typedef void FAR *PU;
#define METH FAR __cdecl __loadds

static const BYTE clsid[16] = { 0x31, 0x2E, 0x4F, 0x41, 0x44, 0x54, 0x45, 0x53,
                                0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x55 };
typedef DWORD (FAR PASCAL *T_INIT)(PU);
typedef void  (FAR PASCAL *T_UNINIT)(void);
typedef DWORD (FAR PASCAL *T_REG)(const void FAR *, PU, DWORD, DWORD, DWORD FAR *);
typedef DWORD (FAR PASCAL *T_REV)(DWORD);
static T_REV pRevoke;
static DWORD regno;
static char s[120];

static int is_iid(const BYTE FAR *r, WORD n)
{
    WORD i;
    if (r[0] != (BYTE)n || r[1] != (BYTE)(n >> 8) || r[2] || r[3] || r[8] != 0xC0 || r[15] != 0x46)
        return 0;
    for (i = 4; i < 8; i++)
        if (r[i])
            return 0;
    for (i = 9; i < 15; i++)
        if (r[i])
            return 0;
    return 1;
}
static void cpy(BYTE FAR *d, const BYTE FAR *q, WORD n)
{
    while (n--)
        *d++ = *q++;
}
static void task_log(LPCSTR k)
{
    wsprintf(s, "%s.task", k);
    lg_hex(s, (DWORD)(WORD)GetCurrentTask());
}

/* ---- das Objekt: drei Schnittstellen, ein Zaehler ---- */
static struct {
    const void FAR *vt_oo, FAR *vt_ps, FAR *vt_do, FAR *vt_pf;
    const void FAR *vt_ipo, FAR *vt_ao;           /* In-Place (Verb -5) */
    WORD refs;
    PU site, sink;
} ob;

static DWORD METH qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    (void)t;
    *pv = 0;
    if (is_iid(r, 0) || is_iid(r, 0x112))
        *pv = (PU)&ob.vt_oo;
    else if (is_iid(r, 0x10A) || is_iid(r, 0x10C))
        *pv = (PU)&ob.vt_ps;
    else if (is_iid(r, 0x10E))
        *pv = (PU)&ob.vt_do;
    else if (is_iid(r, 0x10B))
        *pv = (PU)&ob.vt_pf;
    else if (is_iid(r, 0x113) || is_iid(r, 0x114))
        *pv = (PU)&ob.vt_ipo;
    else if (is_iid(r, 0x117))
        *pv = (PU)&ob.vt_ao;
    else
        return 0x80000004UL;                    /* E_NOINTERFACE */
    ob.refs++;
    return 0;
}
static DWORD METH addref(PU t) { (void)t; return ++ob.refs; }
static DWORD METH release(PU t)
{
    (void)t;
    if (--ob.refs)
        return ob.refs;
    lg_note("objekt freigegeben");
    PostQuitMessage(0);
    return 0;
}
static DWORD METH notimpl(PU t) { (void)t; return 0x80000001UL; }

/* IOleObject */
static DWORD METH oo_setsite(PU t, PU site)
{
    (void)t;
    task_log("sv.setclientsite");
    if (ob.site)
        M(ob.site, 2)(ob.site);
    ob.site = site;
    if (site)
        M(site, 1)(site);
    return 0;
}
static DWORD METH oo_hostnames(PU t, LPCSTR a, LPCSTR b)
{
    (void)t;
    lg_str("sv.hostnames", a ? a : (LPCSTR)"-");
    (void)b;
    return 0;
}
static DWORD METH oo_close(PU t, DWORD how)
{
    (void)t;
    task_log("sv.close");
    lg_hex("sv.close.art", how);
    if (ob.sink) {
        M(ob.sink, 7)(ob.sink);                 /* OnClose */
        M(ob.sink, 2)(ob.sink);
        ob.sink = 0;
    }
    if (ob.site) {
        M(ob.site, 2)(ob.site);
        ob.site = 0;
    }
    if (regno) {
        pRevoke(regno);
        regno = 0;
    }
    return 0;
}
/* Verb 1 (R_OLE Teil 3): Ablage des Containers aus dieser Task lesen -
   ueber OleGetClipboard (Stellvertreter) und die gewoehnliche Ablage
   (WM_RENDERFORMAT an den Besitzer in der anderen Task) */
typedef DWORD (FAR PASCAL *T_GETCB)(PU FAR *);
static void clip_check(void)
{
    HINSTANCE ho = LoadLibrary("OLE2.DLL");
    T_GETCB pGet = ho >= 32 ? (T_GETCB)GetProcAddress(ho, "OleGetClipboard") : 0;
    PU d = 0;
    WORD fe[9], md[6];
    DWORD r;
    LPSTR p;
    HGLOBAL h;
    lg_yes("sv.clip.proc", pGet != 0);
    if (pGet) {
        r = pGet((PU FAR *)&d);
        lg_hex("sv.clip.olegetclipboard", r);
        if (!r && d) {
            fe[0] = CF_TEXT; fe[1] = fe[2] = 0; fe[3] = 1; fe[4] = 0;
            fe[5] = fe[6] = 0xFFFF; fe[7] = 1; fe[8] = 0;
            r = M(d, 3)(d, (void FAR *)fe, (void FAR *)md);
            lg_hex("sv.clip.getdata", r);
            if (!r && (p = (LPSTR)GlobalLock((HGLOBAL)md[2])) != 0) {
                lg_raw("sv.clip.text", p);
                GlobalUnlock((HGLOBAL)md[2]);
                GlobalFree((HGLOBAL)md[2]);
            }
            M(d, 2)(d);
        }
    }
    lg_yes("sv.clip.openclipboard", OpenClipboard(0));
    h = GetClipboardData(CF_METAFILEPICT);
    lg_yes("sv.clip.mfpict", h != 0);
    h = GetClipboardData(CF_TEXT);
    p = h ? (LPSTR)GlobalLock(h) : 0;
    lg_raw("sv.clip.cftext", p ? p : (LPSTR)"-");
    if (p)
        GlobalUnlock(h);
    CloseClipboard();
    if (ho >= 32)
        FreeLibrary(ho);
}
/* Verb 2 (R_OLE Teil 4): "R_OLE.DOC!Teil1" binden - die Datei steht in
   der ROT der anderen Task, das Element liefert deren Container */
typedef DWORD (FAR PASCAL *T_BC)(DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_PARSE)(PU, LPCSTR, DWORD FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_BIND)(PU, DWORD, const void FAR *, PU FAR *);
static const BYTE iid_do[16] = { 0x0E, 1, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static void mon_check(void)
{
    HINSTANCE ho = LoadLibrary("OLE2.DLL");
    T_BC pBC = ho >= 32 ? (T_BC)GetProcAddress(ho, "CreateBindCtx") : 0;
    T_PARSE pParse = ho >= 32 ? (T_PARSE)GetProcAddress(ho, "MkParseDisplayName") : 0;
    T_BIND pBind = ho >= 32 ? (T_BIND)GetProcAddress(ho, "BindMoniker") : 0;
    PU bc = 0, m = 0, d = 0;
    DWORD r, eaten = 0;
    WORD fe[9], md[6];
    char nm[160];
    LPSTR p;
    lg_yes("sv.mon.procs", pBC && pParse && pBind);
    if (pBC && pParse && pBind) {
        pBC(0L, (PU FAR *)&bc);
        lg_dir(nm, "R_OLE.DOC");
        lstrcat(nm, "!Teil1");
        r = pParse(bc, nm, (DWORD FAR *)&eaten, (PU FAR *)&m);
        lg_hex("sv.mon.parse", r);
        if (!r) {
            r = pBind(m, 0L, (const void FAR *)iid_do, (PU FAR *)&d);
            lg_hex("sv.mon.bind", r);
            if (!r && d) {
                fe[0] = CF_TEXT; fe[1] = fe[2] = 0; fe[3] = 1; fe[4] = 0;
                fe[5] = fe[6] = 0xFFFF; fe[7] = 1; fe[8] = 0;
                r = M(d, 3)(d, (void FAR *)fe, (void FAR *)md);
                lg_hex("sv.mon.getdata", r);
                if (!r && (p = (LPSTR)GlobalLock((HGLOBAL)md[2])) != 0) {
                    lg_raw("sv.mon.text", p);
                    GlobalUnlock((HGLOBAL)md[2]);
                    GlobalFree((HGLOBAL)md[2]);
                }
                M(d, 2)(d);
            }
            M(m, 2)(m);
        }
        M(bc, 2)(bc);
    }
    if (ho >= 32)
        FreeLibrary(ho);
}
/* Verb 3 (R_OLE Teil 6): Fenster mit Ablageziel; R_OLE zieht Daten
   darauf, das IDataObject kommt ueber den Querruf */
typedef DWORD (FAR PASCAL *T_RDD)(HWND, PU);
static HINSTANCE sv_inst;
static HWND sv_wnd;
static struct { const void FAR *vt; WORD refs; } sdt;
static DWORD METH sd_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 0x122)) {
        sdt.refs++;
        *pv = t;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH sd_add(PU t) { (void)t; return ++sdt.refs; }
static DWORD METH sd_rel(PU t) { (void)t; return --sdt.refs; }
static DWORD METH sd_enter(PU t, PU d, DWORD ks, long x, long y, DWORD FAR *eff)
{
    (void)t; (void)d; (void)ks; (void)x; (void)y;
    task_log("sv.dd.enter");
    *eff &= 1;
    return 0;
}
static DWORD METH sd_over(PU t, DWORD ks, long x, long y, DWORD FAR *eff)
{
    (void)t; (void)ks; (void)x; (void)y;
    *eff &= 1;
    return 0;
}
static DWORD METH sd_leave(PU t) { (void)t; lg_note("sv.dd.leave"); return 0; }
static DWORD METH sd_drop(PU t, PU d, DWORD ks, long x, long y, DWORD FAR *eff)
{
    WORD fe[9], md[6];
    DWORD r;
    LPSTR p;
    (void)t; (void)ks; (void)x; (void)y;
    task_log("sv.dd.drop");
    fe[0] = CF_TEXT; fe[1] = fe[2] = 0; fe[3] = 1; fe[4] = 0;
    fe[5] = fe[6] = 0xFFFF; fe[7] = 1; fe[8] = 0;
    r = M(d, 3)(d, (void FAR *)fe, (void FAR *)md);
    lg_hex("sv.dd.getdata", r);
    if (!r && (p = (LPSTR)GlobalLock((HGLOBAL)md[2])) != 0) {
        lg_raw("sv.dd.text", p);
        GlobalUnlock((HGLOBAL)md[2]);
        GlobalFree((HGLOBAL)md[2]);
    }
    *eff &= 1;
    return 0;
}
static const MF vt_sdt[] = {
    (MF)sd_qi, (MF)sd_add, (MF)sd_rel, (MF)sd_enter, (MF)sd_over, (MF)sd_leave, (MF)sd_drop
};
static void dd_target(void)
{
    HINSTANCE ho = LoadLibrary("OLE2.DLL");
    T_RDD pReg = ho >= 32 ? (T_RDD)GetProcAddress(ho, "RegisterDragDrop") : 0;
    WNDCLASS wc;
    if (!sv_wnd) {
        wc.style = 0; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
        wc.hIcon = 0; wc.hCursor = 0; wc.lpszMenuName = 0;
        wc.lpfnWndProc = DefWindowProc;
        wc.hInstance = sv_inst;
        wc.hbrBackground = GetStockObject(WHITE_BRUSH);
        wc.lpszClassName = "R_OLESVDD";
        RegisterClass(&wc);
        sv_wnd = CreateWindow("R_OLESVDD", "Ziel", WS_POPUP | WS_BORDER | WS_VISIBLE, 300, 300, 100, 80,
                              0, 0, sv_inst, 0);
    }
    sdt.vt = (const void FAR *)vt_sdt;
    sdt.refs = 1;
    lg_yes("sv.dd.fenster", sv_wnd != 0);
    if (pReg)
        lg_hex("sv.dd.register", pReg(sv_wnd, (PU)&sdt));
    if (ho >= 32)
        FreeLibrary(ho);
}
/* Verb -5 (R_OLE Teil 7): an Ort und Stelle im Fenster des Containers
   aktivieren - Site fragen, Kindfenster anlegen, Menue teilen, Kuerzel
   des Containers ueber OleTranslateAccelerator weiterreichen */
typedef WORD  (FAR PASCAL *T_CMD)(HMENU, long FAR *);
typedef DWORD (FAR PASCAL *T_DMD)(WORD);
typedef DWORD (FAR PASCAL *T_OTA)(PU, void FAR *, MSG FAR *);
static const BYTE iid_ips[16] = { 0x19, 1, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static PU ips, ipf;
static WORD ipcmds;
static HWND ipw;
static HMENU iphm, ippop;
static WORD iphom, ipfi[5];
static HINSTANCE ipole;
long FAR PASCAL __export ip_wnd(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_COMMAND) {
        wsprintf(s, "sv.ip.cmd%d", ++ipcmds);
        lg_num(s, wp);
        if (ipcmds == 1)
            task_log("sv.ip.cmd");
    } else if (m == WM_INITMENU)
        lg_note("sv.ip.initmenu");
    else if (m == WM_INITMENUPOPUP)
        lg_yes("sv.ip.initmenupopup.eigenes", (HMENU)wp == ippop);
    return DefWindowProc(h, m, wp, lp);
}
static void ip_uideact(void)
{
    T_DMD pD = (T_DMD)GetProcAddress(ipole, "OleDestroyMenuDescriptor");
    if (!iphm)
        return;
    lg_hex("sv.ip.ui.setactive0", M(ipf, 8)(ipf, (PU)0, (LPCSTR)0));
    lg_hex("sv.ip.ui.setmenu0", M(ipf, 10)(ipf, (HMENU)0, (WORD)0, (HWND)0));
    lg_hex("sv.ip.ui.removemenus", M(ipf, 11)(ipf, iphm));
    lg_num("sv.ip.ui.rest", GetMenuItemCount(iphm));
    DestroyMenu(iphm);
    iphm = 0;
    pD(iphom);
    iphom = 0;
    lg_hex("sv.ip.ui.onuideactivate", M(ips, 10)(ips, (BOOL)FALSE));
}
static void ip_deact(void)
{
    if (!ips)
        return;
    ip_uideact();
    lg_hex("sv.ip.oninplacedeactivate", M(ips, 11)(ips));
    DestroyWindow(ipw);
    ipw = 0;
    M(ipf, 2)(ipf);
    M(ips, 2)(ips);
    ipf = ips = 0;
    FreeLibrary(ipole);
}
static void ip_act(PU act)
{
    T_CMD pC;
    T_OTA pT;
    HWND hp = 0;
    PU doc = 0;
    RECT pos, clip;
    long w[6];
    WNDCLASS wc;
    MSG km;
    WORD i;
    DWORD r;
    if (ips || !act)
        return;
    ipole = LoadLibrary("OLE2.DLL");
    pC = (T_CMD)GetProcAddress(ipole, "OleCreateMenuDescriptor");
    pT = (T_OTA)GetProcAddress(ipole, "OleTranslateAccelerator");
    r = M(act, 0)(act, (const void FAR *)iid_ips, (PU FAR *)&ips);
    lg_hex("sv.ip.qi.site", r);
    if (r)
        return;
    lg_hex("sv.ip.caninplaceactivate", M(ips, 5)(ips));
    lg_hex("sv.ip.oninplaceactivate", M(ips, 6)(ips));
    lg_hex("sv.ip.getwindow", M(ips, 3)(ips, (HWND FAR *)&hp));
    ipfi[0] = 10;
    r = M(ips, 8)(ips, (PU FAR *)&ipf, (PU FAR *)&doc, (RECT FAR *)&pos, (RECT FAR *)&clip, (void FAR *)ipfi);
    lg_hex("sv.ip.getwindowcontext", r);
    lg_yes("sv.ip.frame", ipf != 0);
    lg_yes("sv.ip.doc", doc != 0);
    lg_rect("sv.ip.pos", &pos);
    lg_yes("sv.ip.fi.frame", ipfi[2] == hp);
    lg_num("sv.ip.fi.accel", ipfi[4]);
    wc.style = 0; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hIcon = 0; wc.hCursor = 0; wc.lpszMenuName = 0;
    wc.lpfnWndProc = ip_wnd;
    wc.hInstance = sv_inst;
    wc.hbrBackground = GetStockObject(LTGRAY_BRUSH);
    wc.lpszClassName = "R_OLESVIP";
    RegisterClass(&wc);
    ipw = CreateWindow("R_OLESVIP", "", WS_CHILD | WS_BORDER | WS_VISIBLE, pos.left, pos.top,
                       pos.right - pos.left, pos.bottom - pos.top, hp, 0, sv_inst, 0);
    lg_yes("sv.ip.fenster", ipw != 0 && GetParent(ipw) == hp);
    lg_hex("sv.ip.onuiactivate", M(ips, 7)(ips));
    iphm = CreateMenu();
    for (i = 0; i < 6; i++)
        w[i] = 0;
    lg_hex("sv.ip.insertmenus", M(ipf, 9)(ipf, iphm, (long FAR *)w));
    lg_num("sv.ip.breite0", w[0]);
    lg_num("sv.ip.breite2", w[2]);
    ippop = CreatePopupMenu();
    AppendMenu(ippop, MF_STRING, 200, "Drehen");
    InsertMenu(iphm, (UINT)w[0], MF_BYPOSITION | MF_POPUP, (UINT)ippop, "Objekt");
    w[1] = 1;
    iphom = pC(iphm, (long FAR *)w);
    lg_yes("sv.ip.deskriptor", iphom != 0);
    lg_hex("sv.ip.setmenu", M(ipf, 10)(ipf, iphm, iphom, ipw));
    lg_hex("sv.ip.setactiveobject", M(ipf, 8)(ipf, (PU)&ob.vt_ao, (LPCSTR)"R_OLESV"));
    lg_hex("sv.ip.setstatustext", M(ipf, 12)(ipf, (LPCSTR)"Objekt aktiv"));
    km.hwnd = ipw; km.message = WM_KEYDOWN; km.wParam = VK_F5; km.lParam = 1; km.time = 0;
    km.pt.x = km.pt.y = 0;
    lg_hex("sv.ip.ota.f5", pT(ipf, (void FAR *)ipfi, &km));
    km.wParam = VK_F6;
    lg_hex("sv.ip.ota.f6", pT(ipf, (void FAR *)ipfi, &km));
}
/* IOleInPlaceObject / IOleInPlaceActiveObject */
static DWORD METH ipo_getwnd(PU t, HWND FAR *h) { (void)t; *h = ipw; return ipw ? 0 : 0x80004005UL; }
static DWORD METH ipo_deact(PU t) { (void)t; task_log("sv.ip.inplacedeactivate"); ip_deact(); return 0; }
static DWORD METH ipo_uideact(PU t) { (void)t; task_log("sv.ip.uideactivate"); ip_uideact(); return 0; }
static DWORD METH ipo_rects(PU t, RECT FAR *pos, RECT FAR *clip)
{
    (void)t; (void)clip;
    lg_rect("sv.ip.setobjectrects", pos);
    MoveWindow(ipw, pos->left, pos->top, pos->right - pos->left, pos->bottom - pos->top, TRUE);
    return 0;
}
static DWORD METH ao_ta(PU t, MSG FAR *m) { (void)t; (void)m; return 1; }
static DWORD METH ok0b(PU t, BOOL f) { (void)t; (void)f; return 0; }
static const MF vt_ipo[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)ipo_getwnd, (MF)ok0b, (MF)ipo_deact, (MF)ipo_uideact,
    (MF)ipo_rects, (MF)notimpl
};
static const MF vt_ao[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)ipo_getwnd, (MF)ok0b, (MF)ao_ta, (MF)ok0b, (MF)ok0b,
    (MF)notimpl, (MF)ok0b
};
static DWORD METH oo_doverb(PU t, long verb, void FAR *msg, PU act, long li, WORD hwnd, void FAR *rc)
{
    DWORD r;
    (void)t; (void)msg; (void)act; (void)li; (void)hwnd; (void)rc;
    task_log("sv.doverb");
    lg_num("sv.doverb.verb", verb);
    if (verb == 1) {
        clip_check();
        return 0;
    }
    if (verb == 2) {
        mon_check();
        return 0;
    }
    if (verb == 3) {
        dd_target();
        return 0;
    }
    if (verb == -5) {
        ip_act(act);
        return 0;
    }
    if (ob.site) {
        r = M(ob.site, 3)(ob.site);             /* SaveObject: Container ruft Save */
        lg_hex("sv.doverb.saveobject", r);
        r = M(ob.site, 6)(ob.site);             /* ShowObject */
        lg_hex("sv.doverb.showobject", r);
        r = M(ob.site, 7)(ob.site, TRUE);       /* OnShowWindow */
        lg_hex("sv.doverb.onshowwindow", r);
    }
    return 0;
}
static DWORD METH oo_userclsid(PU t, BYTE FAR *c)
{
    (void)t;
    cpy(c, clsid, 16);
    return 0;
}
static DWORD METH oo_usertype(PU t, DWORD f, LPSTR FAR *p)
{
    (void)t; (void)f;
    *p = 0;
    return 0x00040000UL;                        /* OLE_S_USEREG */
}
static DWORD METH oo_getextent(PU t, DWORD asp, long FAR *sz)
{
    (void)t; (void)asp;
    sz[0] = 2000;
    sz[1] = 1000;
    return 0;
}
static DWORD METH oo_advise(PU t, PU sink, DWORD FAR *conn)
{
    (void)t;
    task_log("sv.advise");
    if (ob.sink)
        M(ob.sink, 2)(ob.sink);
    ob.sink = sink;
    M(sink, 1)(sink);
    *conn = 1;
    return 0;
}
static DWORD METH oo_unadvise(PU t, DWORD c)
{
    (void)t; (void)c;
    if (ob.sink) {
        M(ob.sink, 2)(ob.sink);
        ob.sink = 0;
    }
    return 0;
}
static DWORD METH oo_misc(PU t, DWORD asp, DWORD FAR *st) { (void)t; (void)asp; *st = 0; return 0; }
static DWORD METH ok0(PU t) { (void)t; return 0; }

static const MF vt_oo[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)oo_setsite, (MF)notimpl, (MF)oo_hostnames,
    (MF)oo_close, (MF)notimpl, (MF)notimpl, (MF)notimpl, (MF)notimpl, (MF)oo_doverb,
    (MF)notimpl, (MF)ok0, (MF)ok0, (MF)oo_userclsid, (MF)oo_usertype, (MF)notimpl,
    (MF)oo_getextent, (MF)oo_advise, (MF)oo_unadvise, (MF)notimpl, (MF)oo_misc, (MF)notimpl
};

/* IPersistStorage */
static DWORD METH ps_classid(PU t, BYTE FAR *c) { (void)t; cpy(c, clsid, 16); return 0; }
static DWORD METH ps_isdirty(PU t) { (void)t; return 1; }
static DWORD METH ps_initnew(PU t, PU stg) { (void)t; (void)stg; task_log("sv.initnew"); return 0; }
static DWORD METH ps_load(PU t, PU stg) { (void)t; (void)stg; task_log("sv.load"); return 0; }
static DWORD METH ps_save(PU t, PU stg, BOOL same)
{
    PU stm = 0;
    DWORD r, got = 0;
    (void)t; (void)same;
    task_log("sv.save");
    r = M(stg, 3)(stg, (LPCSTR)"Daten", 0x1012L, 0L, 0L, (PU FAR *)&stm);
    lg_hex("sv.save.create", r);
    if (r)
        return r;
    wsprintf(s, "Server-Task %04X", (WORD)GetCurrentTask());
    r = M(stm, 4)(stm, (void FAR *)s, (DWORD)lstrlen(s), (DWORD FAR *)&got);
    lg_hex("sv.save.write", r);
    M(stm, 2)(stm);
    return r;
}
static DWORD METH ps_one(PU t, PU stg) { (void)t; (void)stg; return 0; }
static const MF vt_ps[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)ps_classid, (MF)ps_isdirty, (MF)ps_initnew,
    (MF)ps_load, (MF)ps_save, (MF)ps_one, (MF)ok0
};

/* IDataObject: nur CF_TEXT */
static DWORD METH do_getdata(PU t, WORD FAR *fe, WORD FAR *md)
{
    HGLOBAL h;
    LPSTR p;
    (void)t;
    task_log("sv.getdata");
    if (fe[0] == CF_METAFILEPICT) {             /* Bild: linke Haelfte schwarz */
        HDC mdc = CreateMetaFile(0);
        HMETAFILE mf;
        METAFILEPICT FAR *mp;
        SetWindowOrg(mdc, 0, 0);
        SetWindowExt(mdc, 2000, 1000);
        SelectObject(mdc, GetStockObject(BLACK_BRUSH));
        Rectangle(mdc, 0, 0, 1000, 1000);
        mf = CloseMetaFile(mdc);
        h = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, sizeof(METAFILEPICT));
        mp = (METAFILEPICT FAR *)GlobalLock(h);
        mp->mm = MM_ANISOTROPIC;
        mp->xExt = 2000;
        mp->yExt = 1000;
        mp->hMF = mf;
        GlobalUnlock(h);
        md[0] = 32; md[1] = 0;                  /* TYMED_MFPICT */
        md[2] = (WORD)h; md[3] = 0;
        md[4] = md[5] = 0;
        return 0;
    }
    if (fe[0] != CF_TEXT)
        return 0x80040064UL;                    /* DV_E_FORMATETC */
    wsprintf(s, "Hallo aus Task %04X", (WORD)GetCurrentTask());
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, lstrlen(s) + 1);
    p = GlobalLock(h);
    lstrcpy(p, s);
    GlobalUnlock(h);
    md[0] = 1; md[1] = 0;                       /* TYMED_HGLOBAL */
    md[2] = (WORD)h; md[3] = 0;
    md[4] = md[5] = 0;
    return 0;
}
/* IPersistFile (Binden ueber einen Dateimoniker, R_OLE Teil 4) */
static DWORD METH pf_load(PU t, LPCSTR fn, DWORD mode)
{
    (void)t; (void)mode;
    task_log("sv.pf.load");
    lg_yes("sv.pf.load.stg", lstrlen(fn) > 8 && !lstrcmpi(fn + lstrlen(fn) - 8, "OLE2.STG"));
    return 0;
}
static const MF vt_pf[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)ps_classid, (MF)ps_isdirty, (MF)pf_load, (MF)notimpl,
    (MF)ok0, (MF)notimpl
};
static const MF vt_do[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)do_getdata, (MF)notimpl, (MF)notimpl, (MF)notimpl,
    (MF)notimpl, (MF)notimpl, (MF)notimpl, (MF)notimpl, (MF)notimpl
};

/* IClassFactory */
static DWORD METH cf_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    if (is_iid(r, 0) || is_iid(r, 1)) {
        *pv = t;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH cf_one(PU t) { (void)t; return 1; }
static DWORD METH cf_create(PU t, PU outer, const BYTE FAR *riid, PU FAR *pv)
{
    (void)t;
    task_log("sv.createinstance");
    if (outer)
        return 0x80040110UL;                    /* CLASS_E_NOAGGREGATION */
    return qi(0, riid, pv);
}
static DWORD METH cf_lock(PU t, BOOL l) { (void)t; (void)l; return 0; }
static const MF vt_cf[] = { (MF)cf_qi, (MF)cf_one, (MF)cf_one, (MF)cf_create, (MF)cf_lock };
static const void FAR *cf = (const void FAR *)vt_cf;

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    HINSTANCE hc;
    T_INIT pInit;
    T_UNINIT pUninit;
    T_REG pReg;
    MSG m;
    DWORD r;
    (void)hp; (void)show;
    lg_open(hi, "R_OLESV");
    sv_inst = hi;
    lg_str("sv.befehl", cmd);
    task_log("sv.start");
    ob.vt_oo = (const void FAR *)vt_oo;
    ob.vt_ps = (const void FAR *)vt_ps;
    ob.vt_do = (const void FAR *)vt_do;
    ob.vt_pf = (const void FAR *)vt_pf;
    ob.vt_ipo = (const void FAR *)vt_ipo;
    ob.vt_ao = (const void FAR *)vt_ao;
    hc = LoadLibrary("COMPOBJ.DLL");
    if (hc < 32) {
        lg_close();
        return 0;
    }
    pInit = (T_INIT)GetProcAddress(hc, "CoInitialize");
    pUninit = (T_UNINIT)GetProcAddress(hc, "CoUninitialize");
    pReg = (T_REG)GetProcAddress(hc, "CoRegisterClassObject");
    pRevoke = (T_REV)GetProcAddress(hc, "CoRevokeClassObject");
    pInit((PU)0);
    r = pReg((const void FAR *)clsid, (PU)&cf, 4L, 0L, (DWORD FAR *)&regno);   /* LOCAL_SERVER, SINGLEUSE */
    lg_hex("sv.register", r);
    while (GetMessage(&m, 0, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    if (regno)
        pRevoke(regno);
    pUninit();
    FreeLibrary(hc);
    lg_note("ende");
    lg_close();
    return 0;
}
