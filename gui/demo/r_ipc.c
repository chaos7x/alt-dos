/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_IPC.EXE (docs/WIN16-TEST.md, Stufe 4):
 * Zwischenablage (Besitzer, verzoegertes Liefern, Betrachterkette,
 * Formatfolge), Haken (WH_GETMESSAGE, WH_CALLWNDPROC, WH_CBT,
 * WH_MSGFILTER, WH_KEYBOARD, Kette und CallNextHookEx), DDE ueber
 * Nachrichten (WM_DDE_INITIATE an alle, REQUEST/DATA, POKE, TERMINATE,
 * globale Atome) und DDEML (zwei Instanzen derselben Task: Dienst,
 * Verbindung, REQUEST/POKE/EXECUTE, Fehler, Rueckrufe).
 * Folgen werden als Zeichenketten protokolliert. Ideen nach Wines
 * user32-Tests (clipboard.c, hook.c, dde.c; LGPL), Code eigen.
 */
#include "w16log.h"
#include <dde.h>
#include <ddeml.h>
#include <shellapi.h>

static HINSTANCE inst;
static char s[300];
static char q[300];                     /* Folge (Zeichenkette)          */
static int qn;

static void q_add(LPCSTR t)
{
    if (qn + lstrlen(t) + 2 < (int)sizeof(q)) {
        if (qn)
            q[qn++] = ' ';
        lstrcpy(q + qn, t);
        qn += lstrlen(t);
    }
}
static void q_hex(LPCSTR pre, WORD v)
{
    static char t[24];
    wsprintf(t, "%s%X", pre, v);
    q_add(t);
}
static void q_clr(void) { qn = 0; q[0] = 0; }
static void q_log(LPCSTR key) { lg_raw(key, qn ? q : "-"); q_clr(); }

static void pump(void)
{
    MSG m;
    int i;
    for (i = 0; i < 50 && PeekMessage(&m, 0, 0, 0, PM_REMOVE); i++) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
}

/* ---- Zwischenablage ------------------------------------------------- */
static HWND cA, cB, cV1, cV2;
static HWND v1next, v2next;
static int render_text;                 /* WM_RENDERFORMAT liefert Text  */
static UINT cf_priv;

static HGLOBAL mktext(LPCSTR t)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, lstrlen(t) + 1);
    LPSTR p;
    if (h && (p = GlobalLock(h)) != 0) {
        lstrcpy(p, t);
        GlobalUnlock(h);
    }
    return h;
}

LRESULT CALLBACK __export ClipProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    const char *who = h == cA ? "A" : h == cB ? "B" : h == cV1 ? "V1" : h == cV2 ? "V2" : "?";
    switch (m) {
    case WM_DESTROYCLIPBOARD:
        wsprintf(s, "%s:DESTROY", (LPSTR)who);
        q_add(s);
        return 0;
    case WM_RENDERFORMAT:
        wsprintf(s, "%s:RENDER%X", (LPSTR)who, w);
        q_add(s);
        if (render_text && w == CF_TEXT)
            SetClipboardData(CF_TEXT, mktext("spaet"));
        return 0;
    case WM_RENDERALLFORMATS:
        wsprintf(s, "%s:RENDERALL", (LPSTR)who);
        q_add(s);
        if (OpenClipboard(h)) {
            SetClipboardData(CF_TEXT, mktext("alle"));
            CloseClipboard();
        }
        return 0;
    case WM_DRAWCLIPBOARD:
        wsprintf(s, "%s:DRAW", (LPSTR)who);
        q_add(s);
        if (h == cV1 && v1next)
            SendMessage(v1next, m, w, l);
        if (h == cV2 && v2next)
            SendMessage(v2next, m, w, l);
        return 0;
    case WM_CHANGECBCHAIN:
        wsprintf(s, "%s:CHAIN%s%s", (LPSTR)who,
                 (LPSTR)((HWND)w == cV1 ? "V1" : (HWND)w == cV2 ? "V2" : "?"),
                 (LPSTR)(LOWORD(l) == 0 ? "0" : (HWND)LOWORD(l) == cV1 ? "V1" : "x"));
        q_add(s);
        if (h == cV2) {
            if ((HWND)w == v2next)
                v2next = (HWND)LOWORD(l);
            else if (v2next)
                SendMessage(v2next, m, w, l);
        }
        if (h == cV1) {
            if ((HWND)w == v1next)
                v1next = (HWND)LOWORD(l);
            else if (v1next)
                SendMessage(v1next, m, w, l);
        }
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

static HWND mkwnd(LPCSTR cls, LPCSTR t)
{
    return CreateWindow(cls, t, WS_OVERLAPPED, 0, 0, 40, 30, 0, 0, inst, NULL);
}

static void get_text(LPCSTR key, UINT f)
{
    HGLOBAL h = GetClipboardData(f);
    LPSTR p;
    if (h && (p = GlobalLock(h)) != 0) {
        lg_str(key, p);
        GlobalUnlock(h);
    } else
        lg_str(key, "(0)");
}

static void t_clip(void)
{
    UINT f;
    int n;
    UINT pri[3];
    HWND old;
    lg_group("IPC.Clip");
    cA = mkwnd("R_IpcClip", "A");
    cB = mkwnd("R_IpcClip", "B");
    cf_priv = RegisterClipboardFormat("R_IpcFormat");
    q_clr();
    /* ohne OpenClipboard */
    lg_yes("Set.ohneOpen", SetClipboardData(CF_TEXT, mktext("x")) != 0);
    lg_yes("Empty.ohneOpen", EmptyClipboard());
    /* Besitzer A: Text verzoegert, eigenes Format, Bitmap */
    OpenClipboard(cA);
    EmptyClipboard();
    q_log("Empty.erst");
    lg_yes("Set.verzoegert", SetClipboardData(CF_TEXT, 0) == 0);
    SetClipboardData(cf_priv, mktext("privat"));
    {
        HDC d = GetDC(0);
        HBITMAP b = CreateCompatibleBitmap(d, 8, 8);
        ReleaseDC(0, d);
        lg_yes("Set.Bitmap", SetClipboardData(CF_BITMAP, b) == b);
    }
    lg_num("Count.offen", CountClipboardFormats());
    CloseClipboard();
    lg_num("Count", CountClipboardFormats());
    lg_yes("Owner.A", GetClipboardOwner() == cA);
    lg_num("Avail.TEXT", IsClipboardFormatAvailable(CF_TEXT));
    lg_num("Avail.OEMTEXT", IsClipboardFormatAvailable(CF_OEMTEXT));
    lg_num("Avail.DIB", IsClipboardFormatAvailable(CF_DIB));
    lg_num("Avail.priv", IsClipboardFormatAvailable(cf_priv) != 0);
    /* Reihenfolge der Formate */
    OpenClipboard(cB);
    f = 0;
    n = 0;
    while ((f = EnumClipboardFormats(f)) != 0 && n < 10) {
        if (f == cf_priv)
            q_add("priv");
        else
            q_hex("", f);
        n++;
    }
    q_log("Enum");
    pri[0] = CF_DIB; pri[1] = CF_TEXT; pri[2] = cf_priv;
    lg_num("Priority.TEXT", GetPriorityClipboardFormat(pri, 2));
    pri[0] = CF_DIB; pri[1] = CF_PALETTE;
    lg_num("Priority.keins", GetPriorityClipboardFormat(pri, 2));
    lg_num("Priority.leer", GetPriorityClipboardFormat(pri, 0));
    /* verzoegertes Liefern beim Lesen durch B */
    render_text = 1;
    get_text("Get.verzoegert", CF_TEXT);
    q_log("Get.verzoegert.Folge");
    get_text("Get.nochmal", CF_TEXT);
    q_log("Get.nochmal.Folge");
    get_text("Get.OEMTEXT", CF_OEMTEXT);
    get_text("Get.priv", cf_priv);
    get_text("Get.fehlt", CF_DIF);
    lg_yes("OpenWindow.B", GetOpenClipboardWindow() == cB);
    lg_yes("Open.A.waehrend", OpenClipboard(cA));
    /* B leert: A bekommt WM_DESTROYCLIPBOARD, Besitzer B */
    EmptyClipboard();
    q_log("Empty.durchB");
    lg_yes("Owner.B", GetClipboardOwner() == cB);
    SetClipboardData(CF_TEXT, 0);
    CloseClipboard();
    /* Besitzer zerstoert mit verzoegertem Format: WM_RENDERALLFORMATS */
    DestroyWindow(cB);
    cB = 0;                             /* Kennung kann wiederkommen */
    q_log("Destroy.Owner");
    lg_yes("Owner.nachDestroy", GetClipboardOwner() == 0);
    OpenClipboard(cA);
    get_text("Get.nachRenderAll", CF_TEXT);
    CloseClipboard();
    q_clr();
    /* Betrachterkette */
    cV1 = mkwnd("R_IpcClip", "V1");
    cV2 = mkwnd("R_IpcClip", "V2");
    old = SetClipboardViewer(cV1);
    v1next = old;
    lg_yes("Viewer.V1.vorher0", old == 0);
    q_log("Viewer.V1.Folge");
    v2next = SetClipboardViewer(cV2);
    lg_yes("Viewer.V2.vorherV1", v2next == cV1);
    q_log("Viewer.V2.Folge");
    lg_yes("GetViewer.V2", GetClipboardViewer() == cV2);
    OpenClipboard(cA);
    EmptyClipboard();
    SetClipboardData(CF_TEXT, mktext("neu"));
    q_log("Viewer.Setzen");
    CloseClipboard();
    q_log("Viewer.Close");
    OpenClipboard(cA);
    CloseClipboard();
    q_log("Viewer.Close.ohneAenderung");
    lg_num("ChangeChain", ChangeClipboardChain(cV1, v1next));
    q_log("ChangeChain.Folge");
    lg_yes("GetViewer.nachChange", GetClipboardViewer() == cV2);
    lg_num("ChangeChain.Kopf", ChangeClipboardChain(cV2, v2next));
    q_log("ChangeChain.Kopf.Folge");
    lg_yes("GetViewer.leer", GetClipboardViewer() == 0);
    OpenClipboard(cA);
    EmptyClipboard();
    CloseClipboard();
    q_clr();
    DestroyWindow(cV1);
    DestroyWindow(cV2);
    DestroyWindow(cA);
    q_clr();
    cA = cB = cV1 = cV2 = 0;
}

/* ---- Haken ---------------------------------------------------------- */
static HHOOK hk1, hk2;
static HWND hw;
static int hk_pass;                     /* Haken 2 ruft CallNextHookEx   */
static int hk_mod;                      /* Haken aendert wParam          */
static WORD got_w;

LRESULT CALLBACK __export HookWnd(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m >= WM_USER && m < WM_USER + 10) {
        got_w = w;
        wsprintf(s, "W%X:%X", m - WM_USER, w);
        q_add(s);
        return 0;
    }
    if (m == WM_KEYDOWN) {
        q_hex("WK", w);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

LRESULT CALLBACK __export GmHook1(int c, WPARAM w, LPARAM l)
{
    MSG FAR *m = (MSG FAR *)l;
    if (m->message >= WM_USER && m->message < WM_USER + 10) {
        wsprintf(s, "G1:%d:%d:%X", c, w, m->message - WM_USER);
        q_add(s);
    }
    return CallNextHookEx(hk1, c, w, l);
}
LRESULT CALLBACK __export GmHook2(int c, WPARAM w, LPARAM l)
{
    MSG FAR *m = (MSG FAR *)l;
    if (m->message >= WM_USER && m->message < WM_USER + 10) {
        wsprintf(s, "G2:%d:%d:%X", c, w, m->message - WM_USER);
        q_add(s);
        if (hk_mod)
            m->wParam = 0x77;
    }
    return hk_pass ? CallNextHookEx(hk2, c, w, l) : 0;
}
LRESULT CALLBACK __export CwpHook(int c, WPARAM w, LPARAM l)
{
    /* Windows 3.1: lParam -> {lParam, wParam, message, hwnd} */
    struct { LPARAM lp; WPARAM wp; UINT msg; HWND hwnd; } FAR *p = (void FAR *)l;
    if (p->msg >= WM_USER && p->msg < WM_USER + 10) {
        wsprintf(s, "C:%d:%d:%X:%X", c, w, p->msg - WM_USER, p->wp);
        q_add(s);
        if (hk_mod)
            p->wp = 0x55;
    }
    return CallNextHookEx(hk1, c, w, l);
}
LRESULT CALLBACK __export CbtHook(int c, WPARAM w, LPARAM l)
{
    (void)l;
    if (c >= 0 && c <= 9) {
        static const char *const nm[10] = { "MOVESIZE", "MINMAX", "QS", "CREATE", "DESTROY",
                                            "ACTIVATE", "CLICK", "KEY", "SYSCMD", "FOCUS" };
        if (c != HCBT_SETFOCUS || (HWND)w == hw || w == 0)
            q_add(nm[c]);
    }
    return CallNextHookEx(hk1, c, w, l);
}
LRESULT CALLBACK __export KbdHook(int c, WPARAM w, LPARAM l)
{
    (void)l;
    wsprintf(s, "K:%d:%X", c, w);
    q_add(s);
    return CallNextHookEx(hk1, c, w, l);
}
static int mf_cnt, mf_code;
LRESULT CALLBACK __export MfHook(int c, WPARAM w, LPARAM l)
{
    (void)w; (void)l;
    if (!mf_cnt)
        mf_code = c;
    mf_cnt++;
    return CallNextHookEx(hk1, c, w, l);
}
BOOL CALLBACK __export HkDlg(HWND h, UINT m, WPARAM w, LPARAM l)
{
    (void)w; (void)l;
    if (m == WM_INITDIALOG) {
        PostMessage(h, WM_COMMAND, IDOK, 0);
        return TRUE;
    }
    if (m == WM_COMMAND && w == IDOK) {
        EndDialog(h, 7);
        return TRUE;
    }
    return FALSE;
}

static HHOOK hook(int id, FARPROC p)
{
    return SetWindowsHookEx(id, (HOOKPROC)MakeProcInstance(p, inst), inst, GetCurrentTask());
}

static void t_hook(void)
{
    MSG m;
    HWND t;
    lg_group("IPC.Hook");
    hw = CreateWindow("R_IpcHook", "Haken", WS_OVERLAPPEDWINDOW, 10, 10, 100, 60, 0, 0, inst, NULL);
    ShowWindow(hw, SW_SHOWNORMAL);
    pump();
    q_clr();
    /* WH_GETMESSAGE: Kette, Reihenfolge, Aendern, PeekMessage */
    hk1 = hook(WH_GETMESSAGE, (FARPROC)GmHook1);
    hk2 = hook(WH_GETMESSAGE, (FARPROC)GmHook2);
    lg_yes("SetEx", hk1 != 0 && hk2 != 0);
    lg_yes("SetEx.verschieden", hk1 != hk2);
    hk_pass = 1;
    PostMessage(hw, WM_USER + 1, 1, 0);
    GetMessage(&m, hw, 0, 0);
    DispatchMessage(&m);
    q_log("GetMsg.Kette");
    hk_pass = 0;
    PostMessage(hw, WM_USER + 1, 2, 0);
    GetMessage(&m, hw, 0, 0);
    DispatchMessage(&m);
    q_log("GetMsg.ohneNext");
    hk_pass = 1;
    hk_mod = 1;
    PostMessage(hw, WM_USER + 1, 3, 0);
    GetMessage(&m, hw, 0, 0);
    lg_hex("GetMsg.geaendert.msg", m.wParam);
    DispatchMessage(&m);
    q_log("GetMsg.geaendert");
    hk_mod = 0;
    PostMessage(hw, WM_USER + 1, 4, 0);
    PeekMessage(&m, hw, 0, 0, PM_NOREMOVE);
    q_log("Peek.NOREMOVE");
    PeekMessage(&m, hw, 0, 0, PM_REMOVE);
    DispatchMessage(&m);
    q_log("Peek.REMOVE");
    SendMessage(hw, WM_USER + 2, 5, 0);
    q_log("GetMsg.beiSend");
    lg_yes("Unhook.2", UnhookWindowsHookEx(hk2));
    lg_yes("Unhook.2.nochmal", UnhookWindowsHookEx(hk2));
    PostMessage(hw, WM_USER + 1, 6, 0);
    GetMessage(&m, hw, 0, 0);
    DispatchMessage(&m);
    q_log("GetMsg.nachUnhook");
    UnhookWindowsHookEx(hk1);
    /* WH_CALLWNDPROC */
    hk1 = hook(WH_CALLWNDPROC, (FARPROC)CwpHook);
    SendMessage(hw, WM_USER + 3, 7, 0);
    q_log("CallWnd.Send");
    hk_mod = 1;
    SendMessage(hw, WM_USER + 3, 8, 0);
    q_log("CallWnd.geaendert");
    hk_mod = 0;
    PostMessage(hw, WM_USER + 3, 9, 0);
    pump();
    q_log("CallWnd.Post");
    UnhookWindowsHookEx(hk1);
    /* WH_CBT */
    hk1 = hook(WH_CBT, (FARPROC)CbtHook);
    t = CreateWindow("R_IpcHook", "cbt", WS_OVERLAPPEDWINDOW, 20, 20, 80, 50, 0, 0, inst, NULL);
    q_log("Cbt.Create");
    ShowWindow(t, SW_SHOWNORMAL);
    q_log("Cbt.Show");
    SetFocus(hw);
    q_log("Cbt.SetFocus");
    /* Maximieren statt Minimieren: das Symbol bekaeme bei Windows 3.1 ein
       eigenes Titelfenster (CREATE/DESTROY), das es hier nicht gibt */
    ShowWindow(t, SW_SHOWMAXIMIZED);
    q_log("Cbt.Maximize");
    SetWindowPos(t, 0, 30, 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    q_log("Cbt.SetWindowPos");
    SendMessage(t, WM_SYSCOMMAND, SC_RESTORE, 0);
    q_log("Cbt.SysCommand");
    DestroyWindow(t);
    q_log("Cbt.Destroy");
    /* Verbot von HCBT_CREATEWND (Rueckgabe 1) fehlt: Windows 3.1
       stuerzt dabei selbst in USER ab (#GP 0001:3AB0, gemessen). */
    UnhookWindowsHookEx(hk1);
    /* WH_KEYBOARD mit geposteter Taste */
    hk1 = hook(WH_KEYBOARD, (FARPROC)KbdHook);
    PostMessage(hw, WM_KEYDOWN, 'Q', 0x00100001L);
    PeekMessage(&m, hw, 0, 0, PM_NOREMOVE);
    q_log("Kbd.Post.Peek");
    pump();
    q_log("Kbd.Post");
    UnhookWindowsHookEx(hk1);
    /* WH_MSGFILTER im Dialog */
    hk1 = hook(WH_MSGFILTER, (FARPROC)MfHook);
    {
        /* DLGTEMPLATE byteweise (Struktur haette Fuellbytes): Stil
           WS_POPUP|WS_CAPTION|DS_MODALFRAME, 0 Elemente, 10,10,80,40,
           kein Menue, keine Klasse, kein Titel */
        static const BYTE dt[] = { 0x80, 0, 0xC0, 0x80, 0, 10, 0, 10, 0,
                                   80, 0, 40, 0, 0, 0, 0 };
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(dt));
        void FAR *p = GlobalLock(g);
        hmemcpy(p, &dt, sizeof(dt));
        GlobalUnlock(g);
        lg_num("Filter.Dialog", DialogBoxIndirect(inst, g, hw,
               (DLGPROC)MakeProcInstance((FARPROC)HkDlg, inst)));
        GlobalFree(g);
    }
    lg_yes("Filter.gerufen", mf_cnt > 0);
    lg_num("Filter.Code", mf_code);
    UnhookWindowsHookEx(hk1);
    /* falsche Kennung, alte Schnittstelle */
    lg_yes("Unhook.falsch", UnhookWindowsHookEx((HHOOK)0x12345678L));
    {
        HOOKPROC p = (HOOKPROC)MakeProcInstance((FARPROC)GmHook1, inst);
        HOOKPROC o = SetWindowsHook(WH_GETMESSAGE, p);
        lg_yes("SetWindowsHook.alt0", o == 0);
        lg_yes("UnhookWindowsHook", UnhookWindowsHook(WH_GETMESSAGE, p));
        lg_yes("UnhookWindowsHook.nochmal", UnhookWindowsHook(WH_GETMESSAGE, p));
        /* MAKEAPP (SDK) bricht ab, wenn SetWindowsHook(WH_MSGFILTER) 0 liefert */
        o = SetWindowsHook(WH_MSGFILTER, p);
        lg_yes("SetWindowsHook.MsgFilter.alt0", o == 0);
        lg_env("SetWindowsHook.MsgFilter.Wert", (long)(DWORD)o);
        UnhookWindowsHook(WH_MSGFILTER, p);
    }
    DestroyWindow(hw);
    q_clr();
}

/* ---- DDE ueber Nachrichten ------------------------------------------ */
static HWND dS, dC, dPartner;
static ATOM aApp, aTopic;
static int acks, gotdata;

LRESULT CALLBACK __export DdeSrv(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_DDE_INITIATE:
        if (LOWORD(l) == aApp && HIWORD(l) == aTopic) {
            q_add("S:INIT");
            SendMessage((HWND)w, WM_DDE_ACK, (WPARAM)h,
                        MAKELONG(GlobalAddAtom("R_IpcDde"), GlobalAddAtom("Thema")));
        }
        return 0;
    case WM_DDE_REQUEST: {
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(DDEDATA) + 8);
        DDEDATA FAR *d = (DDEDATA FAR *)GlobalLock(g);
        wsprintf(s, "S:REQ%X", LOWORD(l));
        q_add(s);
        d->unused = 0;
        d->fResponse = 1;
        d->fRelease = 1;
        d->reserved = 0;
        d->fAckReq = 0;
        d->cfFormat = CF_TEXT;
        lstrcpy((LPSTR)d->Value, "Wert");
        GlobalUnlock(g);
        if (!PostMessage((HWND)w, WM_DDE_DATA, (WPARAM)h, MAKELONG(g, HIWORD(l))))
            GlobalFree(g);
        return 0;
    }
    case WM_DDE_POKE: {
        DDEPOKE FAR *p = (DDEPOKE FAR *)GlobalLock((HGLOBAL)LOWORD(l));
        wsprintf(s, "S:POKE:%s", p ? (LPSTR)p->Value : (LPSTR)"?");
        q_add(s);
        GlobalUnlock((HGLOBAL)LOWORD(l));
        GlobalFree((HGLOBAL)LOWORD(l));
        PostMessage((HWND)w, WM_DDE_ACK, (WPARAM)h, MAKELONG(0x8000, HIWORD(l)));
        return 0;
    }
    case WM_DDE_TERMINATE:
        q_add("S:TERM");
        PostMessage((HWND)w, WM_DDE_TERMINATE, (WPARAM)h, 0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
LRESULT CALLBACK __export DdeCli(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_DDE_ACK:
        if (!dPartner) {
            static char a[32];
            acks++;
            dPartner = (HWND)w;
            GlobalGetAtomName(LOWORD(l), a, sizeof(a));
            lg_str("Ack.App", a);
            GlobalGetAtomName(HIWORD(l), a, sizeof(a));
            lg_str("Ack.Thema", a);
            GlobalDeleteAtom(LOWORD(l));
            GlobalDeleteAtom(HIWORD(l));
            q_add("C:ACK");
        } else {
            wsprintf(s, "C:ACK%X", LOWORD(l));
            q_add(s);
            if (HIWORD(l))
                GlobalDeleteAtom(HIWORD(l));
        }
        return 0;
    case WM_DDE_DATA: {
        DDEDATA FAR *d = (DDEDATA FAR *)GlobalLock((HGLOBAL)LOWORD(l));
        gotdata++;
        if (d) {
            wsprintf(s, "C:DATA:%d%d%d:%X:%s", d->fResponse, d->fRelease, d->fAckReq,
                     d->cfFormat, (LPSTR)d->Value);
            q_add(s);
            GlobalUnlock((HGLOBAL)LOWORD(l));
            if (d->fRelease)
                GlobalFree((HGLOBAL)LOWORD(l));
        }
        GlobalDeleteAtom(HIWORD(l));
        return 0;
    }
    case WM_DDE_TERMINATE:
        q_add("C:TERM");
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

static void t_dde(void)
{
    ATOM a, b, item;
    static char t[32];
    lg_group("IPC.DDE");
    q_clr();
    /* globale Atome */
    a = GlobalAddAtom("R_IpcAtom");
    b = GlobalAddAtom("r_ipcatom");
    lg_yes("Atom.gleich", a == b);
    lg_yes("Atom.C000+", a >= 0xC000);
    lg_num("Atom.Name.len", GlobalGetAtomName(b, t, sizeof(t)));
    lg_str("Atom.Name", t);
    lg_num("Atom.Delete1", GlobalDeleteAtom(a));
    lg_yes("Atom.nachDelete1", GlobalFindAtom("R_IPCATOM") == a);
    lg_num("Atom.Delete2", GlobalDeleteAtom(a));
    lg_num("Atom.nachDelete2", GlobalFindAtom("R_IPCATOM"));
    lg_num("Atom.Zahl", GlobalAddAtom("#123"));
    lg_num("Atom.Zahl.Delete", GlobalDeleteAtom(123));
    lg_num("Atom.Zahl.Name", GlobalGetAtomName(123, t, sizeof(t)));
    lg_str("Atom.Zahl.Name.s", t);
    /* Gespraech */
    dS = CreateWindow("R_IpcDdeS", "srv", WS_OVERLAPPED, 0, 0, 10, 10, 0, 0, inst, NULL);
    dC = CreateWindow("R_IpcDdeC", "cli", WS_OVERLAPPED, 0, 0, 10, 10, 0, 0, inst, NULL);
    aApp = GlobalAddAtom("R_IpcDde");
    aTopic = GlobalAddAtom("Thema");
    acks = 0;
    dPartner = 0;
    SendMessage((HWND)-1, WM_DDE_INITIATE, (WPARAM)dC, MAKELONG(aApp, aTopic));
    lg_num("Initiate.Acks", acks);
    lg_yes("Initiate.Partner", dPartner == dS);
    q_log("Initiate");
    if (dPartner) {
        item = GlobalAddAtom("Posten");
        gotdata = 0;
        PostMessage(dPartner, WM_DDE_REQUEST, (WPARAM)dC, MAKELONG(CF_TEXT, item));
        pump();
        pump();
        lg_num("Request.Daten", gotdata);
        q_log("Request");
        {
            HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(DDEPOKE) + 8);
            DDEPOKE FAR *p = (DDEPOKE FAR *)GlobalLock(g);
            p->unused = 0;
            p->fRelease = 1;
            p->fReserved = 0;
            p->cfFormat = CF_TEXT;
            lstrcpy((LPSTR)p->Value, "abc");
            GlobalUnlock(g);
            PostMessage(dPartner, WM_DDE_POKE, (WPARAM)dC, MAKELONG(g, GlobalAddAtom("Posten")));
            pump();
            pump();
            q_log("Poke");
        }
        GlobalDeleteAtom(item);
        PostMessage(dPartner, WM_DDE_TERMINATE, (WPARAM)dC, 0);
        pump();
        pump();
        q_log("Terminate");
    }
    GlobalDeleteAtom(aApp);
    GlobalDeleteAtom(aTopic);
    lg_num("Atome.uebrig.App", GlobalFindAtom("R_IpcDde") != 0);
    lg_num("Atome.uebrig.Posten", GlobalFindAtom("Posten") != 0);
    DestroyWindow(dS);
    DestroyWindow(dC);
    q_clr();
}

/* ---- DDEML ---------------------------------------------------------- */
static DWORD idS, idC;
static HSZ hSvc, hTop, hItem;

HDDEDATA CALLBACK __export DmlCb(UINT type, UINT fmt, HCONV hc, HSZ h1, HSZ h2,
                                 HDDEDATA hd, DWORD d1, DWORD d2)
{
    (void)hc; (void)h1; (void)d1; (void)d2;
    switch (type) {
    case XTYP_REGISTER:
    case XTYP_UNREGISTER:
        if (DdeCmpStringHandles(h1, hSvc) == 0)
            q_hex("T", type);
        return 0;
    case XTYP_CONNECT:
        q_hex("T", type);
        return (HDDEDATA)(DdeCmpStringHandles(h1, hTop) == 0);
    case XTYP_REQUEST:
        q_hex("T", type);
        if (fmt == CF_TEXT && DdeCmpStringHandles(h2, hItem) == 0)
            return DdeCreateDataHandle(idS, (LPBYTE)"Wert", 5, 0, hItem, CF_TEXT, 0);
        return 0;
    case XTYP_POKE:
    case XTYP_EXECUTE: {
        static char t[16];
        DdeGetData(hd, (LPBYTE)t, sizeof(t), 0);
        wsprintf(s, "T%X:%s", type, (LPSTR)t);
        q_add(s);
        return (HDDEDATA)DDE_FACK;
    }
    }
    if (type != XTYP_REGISTER)
        q_hex("T", type);
    return 0;
}

static void t_ddeml(void)
{
    PFNCALLBACK cb = (PFNCALLBACK)MakeProcInstance((FARPROC)DmlCb, inst);
    HSZ h2;
    HCONV c;
    HDDEDATA d;
    DWORD res;
    static char t[32];
    lg_group("IPC.DDEML");
    q_clr();
    idS = idC = 0;
    lg_num("Init.S", DdeInitialize(&idS, cb, APPCLASS_STANDARD, 0));
    lg_num("Init.C", DdeInitialize(&idC, cb, APPCLASS_STANDARD, 0));
    lg_yes("Init.verschieden", idS != idC && idS && idC);
    lg_num("Init.falsch", DdeInitialize(&idS, cb, APPCLASS_STANDARD, 0));
    hSvc = DdeCreateStringHandle(idS, "R_IpcSrv", CP_WINANSI);
    hTop = DdeCreateStringHandle(idS, "Thema", CP_WINANSI);
    hItem = DdeCreateStringHandle(idS, "Posten", CP_WINANSI);
    h2 = DdeCreateStringHandle(idC, "r_ipcsrv", CP_WINANSI);
    lg_num("Hsz.Cmp.gross", DdeCmpStringHandles(hSvc, h2));
    lg_num("Hsz.Query.len", DdeQueryString(idC, h2, t, sizeof(t), CP_WINANSI));
    lg_str("Hsz.Query", t);
    lg_num("Hsz.Query.null", DdeQueryString(idC, h2, NULL, 0, CP_WINANSI));
    lg_yes("NameService", DdeNameService(idS, hSvc, 0, DNS_REGISTER) != 0);
    pump();
    q_log("NameService.Folge");
    c = DdeConnect(idC, h2, hTop, NULL);
    lg_yes("Connect", c != 0);
    q_log("Connect.Folge");
    if (c) {
        d = DdeClientTransaction(NULL, 0, c, hItem, CF_TEXT, XTYP_REQUEST, 3000, &res);
        lg_yes("Request", d != 0);
        if (d) {
            lg_num("Request.GetData.len", DdeGetData(d, NULL, 0, 0));
            DdeGetData(d, (LPBYTE)t, sizeof(t), 0);
            lg_str("Request.Daten", t);
            DdeFreeDataHandle(d);
        }
        q_log("Request.Folge");
        res = 0;
        d = DdeClientTransaction((LPBYTE)"abc", 4, c, hItem, CF_TEXT, XTYP_POKE, 3000, &res);
        lg_yes("Poke", d != 0);
        lg_hex("Poke.Ergebnis", res);
        q_log("Poke.Folge");
        res = 0;
        d = DdeClientTransaction((LPBYTE)"[x]", 4, c, 0, 0, XTYP_EXECUTE, 3000, &res);
        lg_yes("Execute", d != 0);
        lg_hex("Execute.Ergebnis", res);
        q_log("Execute.Folge");
        d = DdeClientTransaction(NULL, 0, c, hTop, CF_TEXT, XTYP_REQUEST, 3000, &res);
        lg_yes("Request.fehlt", d != 0);
        lg_hex("Request.fehlt.Fehler", DdeGetLastError(idC));
        lg_hex("Request.fehlt.Fehler2", DdeGetLastError(idC));
        q_log("Request.fehlt.Folge");
        lg_yes("Disconnect", DdeDisconnect(c));
        pump();
        q_log("Disconnect.Folge");
        lg_yes("Disconnect.nochmal", DdeDisconnect(c));
        lg_hex("Disconnect.nochmal.Fehler", DdeGetLastError(idC));
    }
    {
        HSZ hx = DdeCreateStringHandle(idC, "R_IpcNix", CP_WINANSI);
        lg_yes("Connect.fehlt", DdeConnect(idC, hx, hTop, NULL) != 0);
        lg_hex("Connect.fehlt.Fehler", DdeGetLastError(idC));
        DdeFreeStringHandle(idC, hx);
    }
    lg_yes("NameService.ab", DdeNameService(idS, hSvc, 0, DNS_UNREGISTER) != 0);
    pump();
    q_log("NameService.ab.Folge");
    DdeFreeStringHandle(idC, h2);
    DdeFreeStringHandle(idS, hSvc);
    DdeFreeStringHandle(idS, hTop);
    DdeFreeStringHandle(idS, hItem);
    lg_yes("Uninit.C", DdeUninitialize(idC));
    lg_yes("Uninit.S", DdeUninitialize(idS));
    q_clr();
}

/* ---- DDEML: Angaben zur Verbindung (CONVINFO) und warme/heisse Verbindung.
   Delphi 1.0 nimmt das Format seiner Abfrage aus CONVINFO.wFmt. ---- */
static HDDEDATA adv_rc;
static HCONV adv_srv;                           /* zuletzt beim Server */

static LPSTR ci_hsz(HSZ h)
{
    return h == 0 ? "0" : DdeCmpStringHandles(h, hSvc) == 0 ? "Dienst" :
           DdeCmpStringHandles(h, hTop) == 0 ? "Thema" :
           DdeCmpStringHandles(h, hItem) == 0 ? "Posten" : "?";
}

static void ci_log(LPCSTR was, HCONV hc, DWORD xid)
{
    static CONVINFO ci;
    static char k[40], nam[20];
    static int nr;
    WORD n;
    wsprintf(nam, "%s%d", was, nr++);           /* Namen eindeutig        */
    was = nam;
    for (n = 0; n < sizeof(ci); n++)
        ((BYTE *)&ci)[n] = 0;
    ci.cb = sizeof(ci);
    n = DdeQueryConvInfo(hc, xid, &ci);
    wsprintf(k, "%s.Laenge", was);
    lg_num(k, n);
    wsprintf(s, "%s/%s/%s/%s", ci_hsz(ci.hszSvcPartner), ci_hsz(ci.hszServiceReq),
             ci_hsz(ci.hszTopic), ci_hsz(ci.hszItem));
    wsprintf(k, "%s.Namen", was);
    lg_str(k, s);
    wsprintf(s, "%X/%X/%X/%X/%X", ci.wFmt, ci.wType, ci.wStatus, ci.wConvst,
             ci.wLastError);
    wsprintf(k, "%s.Werte", was);
    lg_str(k, s);
    wsprintf(s, "%s %s %u/%X/%X/%d/%lX/%lX", (LPSTR)(ci.hConvPartner ? "ja" : "nein"),
             (LPSTR)(ci.hConvList ? "ja" : "nein"), ci.ConvCtxt.cb, ci.ConvCtxt.wFlags,
             ci.ConvCtxt.wCountryID, ci.ConvCtxt.iCodePage, ci.ConvCtxt.dwLangID,
             ci.ConvCtxt.dwSecurity);
    wsprintf(k, "%s.Rest", was);
    lg_str(k, s);
}

/* nach einem Auftrag stehen Format, Art und Posten unter Windows auf Resten seines
   Speichers: nur Format, Merker, Zustand und Fehler vergleichen */
static void ci_kurz(LPCSTR was, HCONV hc)
{
    static CONVINFO ci;
    ci.cb = sizeof(ci);
    if (!DdeQueryConvInfo(hc, QID_SYNC, &ci)) {
        lg_str(was, "ungueltig");
        return;
    }
    wsprintf(s, "%X/%X/%X", ci.wStatus, ci.wConvst, ci.wLastError);
    lg_str(was, s);
}

HDDEDATA CALLBACK __export AdvCb(UINT type, UINT fmt, HCONV hc, HSZ h1, HSZ h2,
                                 HDDEDATA hd, DWORD d1, DWORD d2)
{
    (void)h1; (void)h2; (void)d2;
    if (type == XTYP_REGISTER || type == XTYP_UNREGISTER)
        return 0;
    wsprintf(s, "T%X/%X", type, fmt);
    if (type == XTYP_ADVREQ)
        wsprintf(s + lstrlen(s), "/%u", LOWORD(d1));
    if (type == XTYP_ADVDATA)
        wsprintf(s + lstrlen(s), "/%s", (LPSTR)(hd ? "Daten" : "leer"));
    q_add(s);
    switch (type) {
    case XTYP_CONNECT:
        return (HDDEDATA)1;
    case XTYP_CONNECT_CONFIRM:
        adv_srv = hc;
        ci_log("Bestaetigt", hc, QID_SYNC);
        return 0;
    case XTYP_ADVSTART:
        ci_log("AdvStart", hc, QID_SYNC);
        return adv_rc;
    case XTYP_REQUEST:
    case XTYP_ADVREQ:
        return DdeCreateDataHandle(idS, (LPBYTE)"Wert", 5, 0, hItem, fmt, 0);
    case XTYP_ADVDATA:
        return (HDDEDATA)DDE_FACK;
    }
    return 0;
}

static void adv_one(HCONV c, LPCSTR was, UINT fmt, UINT type)
{
    static char k[40];
    DWORD res = 0;
    HDDEDATA d = DdeClientTransaction(NULL, 0, c, hItem, fmt, type, 3000, &res);
    wsprintf(k, "%s", was);
    lg_yes(k, d != 0);
    wsprintf(k, "%s.Fehler", was);
    lg_hex(k, DdeGetLastError(idC));
    wsprintf(k, "%s.Folge", was);
    q_log(k);
}

static void t_advise(void)
{
    PFNCALLBACK cb = (PFNCALLBACK)MakeProcInstance((FARPROC)AdvCb, inst);
    HCONV c, c2;
    lg_group("IPC.DDEML.Info");
    q_clr();
    idS = idC = 0;
    DdeInitialize(&idS, cb, APPCLASS_STANDARD, 0);
    DdeInitialize(&idC, cb, APPCLASS_STANDARD, 0);
    hSvc = DdeCreateStringHandle(idS, "R_IpcAdv", CP_WINANSI);
    hTop = DdeCreateStringHandle(idS, "Thema", CP_WINANSI);
    hItem = DdeCreateStringHandle(idS, "Posten", CP_WINANSI);
    DdeNameService(idS, hSvc, 0, DNS_REGISTER);
    pump();
    c = DdeConnect(idC, hSvc, hTop, NULL);
    lg_yes("Connect", c != 0);
    if (c) {
        ci_log("Kunde", c, QID_SYNC);
        adv_rc = 0;
        adv_one(c, "Nein", CF_TEXT, XTYP_ADVSTART);
        adv_rc = (HDDEDATA)1;
        adv_one(c, "Warm0", 0, XTYP_ADVSTART | XTYPF_NODATA);
        adv_one(c, "Warm", CF_TEXT, XTYP_ADVSTART | XTYPF_NODATA);
        ci_kurz("Kunde.Warm", c);
        lg_yes("PostAdvise", DdePostAdvise(idS, hTop, hItem));
        pump();
        q_log("PostAdvise.Folge");
        adv_one(c, "Stopp", CF_TEXT, XTYP_ADVSTOP);
        adv_one(c, "Heiss", CF_TEXT, XTYP_ADVSTART);
        lg_yes("PostAdvise2", DdePostAdvise(idS, hTop, hItem));
        pump();
        q_log("PostAdvise2.Folge");
        adv_one(c, "Stopp2", CF_TEXT, XTYP_ADVSTOP);
        adv_one(c, "Abfrage", CF_TEXT, XTYP_REQUEST);
        ci_kurz("Kunde.Abfrage", c);
        adv_one(c, "Abfrage0", 0, XTYP_REQUEST);
        adv_one(c, "Senden0", 0, XTYP_POKE);
        adv_one(c, "Stopp0", 0, XTYP_ADVSTOP);
        /* zwei Verbindungen auf denselben Posten: Zaehler von XTYP_ADVREQ,
           warme zaehlen mit? */
        c2 = DdeConnect(idC, hSvc, hTop, NULL);
        adv_one(c, "Zwei.Heiss", CF_TEXT, XTYP_ADVSTART);
        adv_one(c2, "Zwei.Warm", CF_TEXT, XTYP_ADVSTART | XTYPF_NODATA);
        adv_one(c2, "Zwei.Heiss2", CF_OEMTEXT, XTYP_ADVSTART);
        ci_kurz("Zwei.Kunde", c2);
        lg_yes("PostAdvise3", DdePostAdvise(idS, hTop, hItem));
        pump();
        q_log("PostAdvise3.Folge");
        DdeDisconnect(c2);
        pump();
        q_log("Zwei.Ende");
        /* der Server legt auf (Delphi 1.0, DDESRVR schliessen) */
        lg_yes("Server.Ende", DdeDisconnect(adv_srv));
        lg_hex("Server.Ende.Fehler", DdeGetLastError(idS));
        lg_hex("Server.Ende.FehlerK", DdeGetLastError(idC));
        pump();
        q_log("Server.Ende.Folge");
        DdeDisconnect(c);
        pump();
        q_clr();
        c = DdeConnect(idC, hSvc, hTop, NULL);
        lg_yes("Server.Ende2.Verbunden", c != 0);
        adv_one(c, "Server.Ende2.Heiss", CF_TEXT, XTYP_ADVSTART);
        lg_yes("Server.Ende2", DdeDisconnect(adv_srv));
        pump();
        q_log("Server.Ende2.Folge");
        ci_kurz("Server.Ende2.Kunde", c);
        adv_one(c, "Server.Ende2.Abfrage", CF_TEXT, XTYP_REQUEST);
        lg_yes("Kunde.Ende2", DdeDisconnect(c));
        lg_hex("Kunde.Ende2.Fehler", DdeGetLastError(idC));
        pump();
        q_log("Kunde.Ende2.Folge");
    }
    DdeNameService(idS, hSvc, 0, DNS_UNREGISTER);
    pump();
    DdeFreeStringHandle(idS, hSvc);
    DdeFreeStringHandle(idS, hTop);
    DdeFreeStringHandle(idS, hItem);
    DdeUninitialize(idC);
    DdeUninitialize(idS);
    q_clr();
}

/* ---- OLE 1.0 Server (OLESVR): Anmelden nur fuer registrierte Klassen.
   SRVRDEMO (SDK) endet unter Windows sofort, solange ServerDemo nicht in
   der Registrierungsdatenbank steht. Aufruf ueber GetProcAddress, damit
   keine Importbibliothek noetig ist. ---- */
typedef WORD (FAR PASCAL *OLEREG)(LPCSTR, LPVOID, DWORD FAR *, HINSTANCE, WORD);
typedef WORD (FAR PASCAL *OLEREV)(DWORD);
static int srv_rel;
WORD CALLBACK __export SvOpen(LPVOID s, DWORD d, LPCSTR n, LPVOID FAR *o)
{ (void)s; (void)d; (void)n; (void)o; return 19; }
WORD CALLBACK __export SvCreate(LPVOID s, DWORD d, LPCSTR c, LPCSTR n, LPVOID FAR *o)
{ (void)s; (void)d; (void)c; (void)n; (void)o; return 19; }
WORD CALLBACK __export SvTmpl(LPVOID s, DWORD d, LPCSTR c, LPCSTR n, LPCSTR t, LPVOID FAR *o)
{ (void)s; (void)d; (void)c; (void)n; (void)t; (void)o; return 19; }
WORD CALLBACK __export SvEdit(LPVOID s, DWORD d, LPCSTR c, LPCSTR n, LPVOID FAR *o)
{ (void)s; (void)d; (void)c; (void)n; (void)o; return 19; }
WORD CALLBACK __export SvExit(LPVOID s) { (void)s; return 0; }
WORD CALLBACK __export SvRelease(LPVOID s) { (void)s; srv_rel++; return 0; }
WORD CALLBACK __export SvExec(LPVOID s, HGLOBAL h) { (void)s; (void)h; return 19; }

static void t_ole1(void)
{
    static FARPROC vt[7];
    static struct { FARPROC FAR *lpvtbl; } srv;
    HINSTANCE dll;
    OLEREG reg;
    OLEREV rev;
    DWORD lh;
    WORD r;
    int i;
    lg_group("IPC.Ole1");
    dll = LoadLibrary("OLESVR.DLL");
    reg = (OLEREG)GetProcAddress(dll, "OLEREGISTERSERVER");
    rev = (OLEREV)GetProcAddress(dll, "OLEREVOKESERVER");
    lg_yes("geladen", (UINT)dll > 32 && reg && rev);
    if ((UINT)dll <= 32 || !reg || !rev)
        return;
    vt[0] = MakeProcInstance((FARPROC)SvOpen, inst);
    vt[1] = MakeProcInstance((FARPROC)SvCreate, inst);
    vt[2] = MakeProcInstance((FARPROC)SvTmpl, inst);
    vt[3] = MakeProcInstance((FARPROC)SvEdit, inst);
    vt[4] = MakeProcInstance((FARPROC)SvExit, inst);
    vt[5] = MakeProcInstance((FARPROC)SvRelease, inst);
    vt[6] = MakeProcInstance((FARPROC)SvExec, inst);
    srv.lpvtbl = vt;
    RegDeleteKey(HKEY_CLASSES_ROOT, "RIpcSrv");
    lh = 0;
    r = reg("RIpcSrv", (LPVOID)&srv, &lh, inst, 0);
    lg_num("Server.unbekannt", r);
    lg_yes("Server.unbekannt.lh0", lh == 0);
    if (r == 0 || r == 1) {
        rev(lh);
        pump();
    }
    RegSetValue(HKEY_CLASSES_ROOT, "RIpcSrv", REG_SZ, "R Test", 6);
    RegSetValue(HKEY_CLASSES_ROOT, "RIpcSrv\\protocol\\StdFileEditing\\server",
                REG_SZ, "r_ipc.exe", 9);
    lh = 0;
    r = reg("RIpcSrv", (LPVOID)&srv, &lh, inst, 0);
    lg_num("Server.registriert", r);
    lg_yes("Server.registriert.lh", lh != 0);
    if (r == 0) {
        srv_rel = 0;
        r = rev(lh);
        for (i = 0; i < 20 && !srv_rel; i++)
            pump();
        lg_num("Revoke", r);
        lg_num("Revoke.Release", srv_rel);
    }
    RegSetValue(HKEY_CLASSES_ROOT, "RIpcNur", REG_SZ, "Nur Name", 8);
    lh = 0;
    r = reg("RIpcNur", (LPVOID)&srv, &lh, inst, 0);
    lg_num("Server.ohneProtokoll", r);
    if (r == 0) {
        srv_rel = 0;
        rev(lh);
        for (i = 0; i < 20 && !srv_rel; i++)
            pump();
    }
    RegDeleteKey(HKEY_CLASSES_ROOT, "RIpcSrv");
    RegDeleteKey(HKEY_CLASSES_ROOT, "RIpcNur");
    FreeLibrary(dll);
}

/* ---- Registrierung (SHELL.DLL): leere und ungewoehnliche Schluessel.
   Graph 5 ruft beim Start RegCreateKey(HKEY_CLASSES_ROOT, NULL, ...) und
   traegt seine Klassennamen nur ein, wenn das gelingt (24.12.2026). ---- */
static void rg_mk(LPCSTR k, HKEY h, LPCSTR sub)
{
    static char b[60];
    HKEY r = 0x7777;
    lstrcpy(b, k);
    lg_num(b, RegCreateKey(h, sub, &r));
    lstrcat(b, ".Schluessel");
    lg_str(b, r == 0x7777 ? "unveraendert" : !r ? "0" :
           r == h ? "derselbe" : "neu");
    if (r && r != 0x7777 && r != h)
        RegCloseKey(r);
}
static void rg_op(LPCSTR k, HKEY h, LPCSTR sub)
{
    static char b[60];
    HKEY r = 0x7777;
    lstrcpy(b, k);
    lg_num(b, RegOpenKey(h, sub, &r));
    lstrcat(b, ".Schluessel");
    lg_str(b, r == 0x7777 ? "unveraendert" : !r ? "0" :
           r == h ? "derselbe" : "neu");
    if (r && r != 0x7777 && r != h)
        RegCloseKey(r);
}
static void rg_q(LPCSTR k, HKEY h, LPCSTR sub)
{
    static char b[60], v[40];
    LONG n = sizeof(v), e;
    lstrcpy(v, "alt");
    e = RegQueryValue(h, sub, v, &n);
    lstrcpy(b, k);
    lg_num(b, e);
    lstrcat(b, ".Wert");
    lg_str(b, v);
}
static void t_reg(void)
{
    HKEY h = 0;
    lg_group("SHELL.Reg");
    RegDeleteKey(HKEY_CLASSES_ROOT, "RRegTst");
    rg_op("Open.fehlt", HKEY_CLASSES_ROOT, "RRegTst");
    rg_op("Open.NULL", HKEY_CLASSES_ROOT, NULL);
    rg_op("Open.leer", HKEY_CLASSES_ROOT, "");
    rg_mk("Create.NULL", HKEY_CLASSES_ROOT, NULL);
    rg_mk("Create.leer", HKEY_CLASSES_ROOT, "");
    rg_mk("Create.Strich", HKEY_CLASSES_ROOT, "\\");
    rg_mk("Create.vorn", HKEY_CLASSES_ROOT, "\\RRegTst\\Vorn");
    rg_op("Create.vorn.Open", HKEY_CLASSES_ROOT, "RRegTst\\Vorn");
    rg_mk("Create.hinten", HKEY_CLASSES_ROOT, "RRegTst\\Hinten\\");
    rg_op("Create.hinten.Open", HKEY_CLASSES_ROOT, "RRegTst\\Hinten");
    rg_mk("Create.doppelt", HKEY_CLASSES_ROOT, "RRegTst\\Zwei\\\\Drei");
    rg_op("Create.doppelt.Open", HKEY_CLASSES_ROOT, "RRegTst\\Zwei\\Drei");
    rg_mk("Create.falsch", 0x12345678L, "RRegTst");
    rg_op("Open.falsch", 0x12345678L, "RRegTst");
    lg_num("Create.Unter", RegCreateKey(HKEY_CLASSES_ROOT, "RRegTst\\Unter", &h));
    rg_mk("Unter.Create.NULL", h, NULL);
    rg_mk("Unter.Create.leer", h, "");
    rg_op("Unter.Open.NULL", h, NULL);
    rg_op("Unter.Open.leer", h, "");
    lg_num("Unter.Set.NULL", RegSetValue(h, NULL, REG_SZ, "eins", 4));
    rg_q("Unter.Query.NULL", h, NULL);
    lg_num("Unter.Set.leer", RegSetValue(h, "", REG_SZ, "zwei", 4));
    rg_q("Unter.Query.leer", h, "");
    lg_num("Unter.Set.Typ", RegSetValue(h, "Typ", 3, "drei", 4));
    lg_num("Unter.Set.lang", RegSetValue(h, "Kurz", REG_SZ, "vierfuenf", 4));
    rg_q("Unter.Query.lang", h, "Kurz");
    rg_q("Unter.Query.fehlt", h, "Fehlt");
    rg_q("Unter.Query.vorn", h, "\\Kurz");
    rg_q("Unter.Query.hinten", h, "Kurz\\");
    lg_num("Unter.Set.hinten", RegSetValue(h, "Hinten\\", REG_SZ, "x", 1));
    rg_q("Unter.Set.hinten.Query", h, "Hinten");
    lg_num("Unter.Set.vorn", RegSetValue(h, "\\Vorn", REG_SZ, "x", 1));
    rg_q("Unter.Set.vorn.Query", h, "Vorn");
    lg_num("Unter.Delete.hinten", RegDeleteKey(h, "Kurz\\"));
    lg_num("Unter.Delete.NULL", RegDeleteKey(h, NULL));
    rg_q("Unter.Delete.NULL.Query", HKEY_CLASSES_ROOT, "RRegTst\\Unter\\Kurz");
    lg_num("Unter.Close", RegCloseKey(h));
    lg_num("Set.NULL.Wurzel", RegSetValue(HKEY_CLASSES_ROOT, NULL, REG_SZ, "", 0));
    lg_num("Close.Wurzel", RegCloseKey(HKEY_CLASSES_ROOT));
    lg_num("Delete.fehlt", RegDeleteKey(HKEY_CLASSES_ROOT, "RRegFehlt"));
    lg_num("Delete.Baum", RegDeleteKey(HKEY_CLASSES_ROOT, "RRegTst"));
    rg_op("Delete.Baum.Open", HKEY_CLASSES_ROOT, "RRegTst\\Unter");
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static WNDCLASS wc;
    (void)hp; (void)show;
    inst = hi;
    lg_open(hi, "R_IPC");
    SetErrorMode(SEM_NOOPENFILEERRORBOX);
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpfnWndProc = ClipProc;
    wc.lpszClassName = "R_IpcClip";
    RegisterClass(&wc);
    wc.lpfnWndProc = HookWnd;
    wc.lpszClassName = "R_IpcHook";
    RegisterClass(&wc);
    wc.lpfnWndProc = DdeSrv;
    wc.lpszClassName = "R_IpcDdeS";
    RegisterClass(&wc);
    wc.lpfnWndProc = DdeCli;
    wc.lpszClassName = "R_IpcDdeC";
    RegisterClass(&wc);
    t_clip();
    t_hook();
    t_dde();
    t_ddeml();
    t_advise();
    t_ole1();
    t_reg();
    lg_close();
    if (cmd && (cmd[0] == '/' || cmd[0] == '-') && (cmd[1] == 'x' || cmd[1] == 'X'))
        ExitWindows(0, 0);
    return 0;
}
