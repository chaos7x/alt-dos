/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - USER32: Funktionen mit Strukturen, Fensterworten, Menuetexten
 * und Zwischenablage. Nachrichten in w32msg.c, einfache Funktionen in
 * w32sig.h, Rechtecke und wsprintf in KERNEL32.DLL (win32/k32user.c).
 */
#include "w32.h"
BOOL API TrackPopupMenu(HMENU h, WORD fl, short x, short y, short res, HWND w, const RECT FAR *r);
BOOL API PostAppMessage(WORD t, WORD m, WORD wp, DWORD lp);

WORD  API RegisterClass(void FAR *wcp);
BOOL  API GetClassInfo(WORD hinst, LPCSTR nm, void FAR *wcp);
HWND  API CreateWindowEx(DWORD ex, LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                         short cx, short cy, HWND parent, HMENU menu, WORD hinst, void FAR *param);
BOOL  API ShowWindow(HWND h, short cmd);
HDC   API BeginPaint(HWND h, void FAR *pv);
BOOL  API EndPaint(HWND h, void FAR *pv);
LONG  API GetWindowLong(HWND h, short i);
LONG  API SetWindowLong(HWND h, short i, LONG v);
WORD  API GetWindowWord(HWND h, short i);
WORD  API SetWindowWord(HWND h, short i, WORD v);
LONG  API GetClassLong(HWND h, short i);
LONG  API SetClassLong(HWND h, short i, LONG v);
WORD  API GetClassWord(HWND h, short i);
WORD  API SetClassWord(HWND h, short i, WORD v);
short API GetClassName(HWND h, LPSTR s, short n);
WORD  API GetWindowTask(HWND h);
struct wpl { WORD len, flags, show; POINT mn, mx; RECT nr; };
BOOL  API GetWindowPlacement(HWND h, struct wpl FAR *p);
BOOL  API SetWindowPlacement(HWND h, const struct wpl FAR *p);
struct sinfo { WORD cb, mask; short mn, mx; WORD page; short pos, track; };
short API SetScrollInfo(HWND h, short bar, const struct sinfo FAR *si, BOOL redraw);
BOOL  API GetScrollInfo(HWND h, short bar, struct sinfo FAR *si);
WORD  API SetTimer(HWND h, WORD id, WORD ms, DWORD proc);
short API DialogBoxIndirectParam(WORD hinst, WORD tpl, HWND owner, DWORD proc, DWORD param);
short API DialogBoxParam(WORD hinst, LPCSTR name, HWND owner, DWORD proc, DWORD param);
HWND  API CreateDialogIndirectParam(WORD hinst, LPCSTR tpl, HWND owner, DWORD proc, DWORD param);
HMENU API LoadMenuIndirect(LPVOID tpl);
BOOL  API InsertMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s);
BOOL  API AppendMenu(HMENU h, WORD fl, WORD id, LPCSTR s);
BOOL  API ModifyMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s);
void  API MapWindowPoints(HWND from, HWND to, POINT FAR *p, WORD n);
BOOL  API SystemParametersInfo(WORD act, WORD p, void FAR *pv, WORD ini);
BOOL  API WinHelp(HWND h, LPCSTR file, WORD cmd, DWORD data);
BOOL  API SetProp(HWND h, LPCSTR name, WORD v);
WORD  API GetProp(HWND h, LPCSTR name);
WORD  API RemoveProp(HWND h, LPCSTR name);
short API GetDlgItemText(HWND d, short id, LPSTR s, short n);
BOOL  API SetDlgItemText(HWND d, short id, LPCSTR s);
WORD  API GetClipboardData(WORD f);
WORD  API SetClipboardData(WORD f, WORD h);
WORD  API CreateIcon(WORD hinst, short w, short h, BYTE planes, BYTE bpp,
                     const void FAR *andb, const void FAR *xorb);
WORD  API CreateCursor(WORD hinst, short hx, short hy, short w, short h, const void FAR *andb,
                       const void FAR *xorb);
WORD  API CopyIcon(WORD hinst, WORD h);
void  API SetSysColors(short n, const short FAR *idx, const DWORD FAR *val);
DWORD API GetTabbedTextExtent(HDC dc, LPCSTR s, short n, short nt, short FAR *tabs);
DWORD API TabbedTextOut(HDC dc, short x, short y, LPCSTR s, short n, short nt, short FAR *tabs, short org);
void  API GetKeyboardState(BYTE FAR *k);
void  API SetKeyboardState(BYTE FAR *k);
short API ToAscii(WORD vk, WORD sc, BYTE FAR *ks, DWORD FAR *out, WORD fl);
BOOL  API GrayString(HDC dc, HBRUSH br, void FAR *proc, LPCSTR s, short n, short x, short y,
                     short cx, short cy);
LPSTR API AnsiUpper(LPSTR s);
LPSTR API AnsiLower(LPSTR s);
void  API AnsiToOemBuff(LPCSTR a, LPSTR o, WORD n);
void  API OemToAnsiBuff(LPCSTR o, LPSTR a, WORD n);
short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
BOOL API GlobalUnlock(WORD h);
DWORD API GlobalSize(WORD h);

/* ---- Klassen und Fenster ---------------------------------------------------- */
#define S_WC "wlccwwwwll"
/* Menuename einer Klasse: RegisterClass merkt sich nur den Zeiger */
static LPCSTR keep(LPCSTR s)
{
    struct w32env FAR *e = PENV;
    LPSTR p;
    WORD n;
    if (!SELOF(s))
        return s;
    if (!e->names && !(e->names = seg_new(512)))
        return 0;
    p = MKFP(e->names, e->nlen);
    n = fstrlen(s) + 1;
    if (n > 512 - e->nlen)
        return 0;
    fmemcpy(p, s, n);
    e->nlen += n;
    return p;
}
static DWORD reg_class(DWORD pwc)
{
    struct { DWORD style, proc; long cbc, cbw; DWORD hinst, icon, cur, bg, menu, name; } c;
    BYTE d[26];
    char nm[64], mn[64];
    GET(pwc, &c, sizeof(c));
    w32_cv(S_WC, d, &c, 1);
    *(DWORD FAR *)(d + 2) = w32_mkproc(c.proc, P_WND);
    *(WORD FAR *)(d + 10) = wt[cur_task].hinst;
    *(LPCSTR FAR *)(d + 18) = keep(w32_text(c.menu, mn, sizeof(mn)));
    *(LPCSTR FAR *)(d + 22) = w32_text(c.name, nm, sizeof(nm));
    return *(DWORD FAR *)(d + 2) ? RegisterClass(d) : 0;
}
static DWORD __far __cdecl u_RegisterClass(DWORD p) { return reg_class(p); }
static DWORD __far __cdecl u_RegisterClassEx(DWORD p) { return reg_class(p + 4); }
static DWORD __far __cdecl u_GetClassInfo(DWORD hi, DWORD name, DWORD p)
{
    BYTE d[26], b[40];
    char nm[64];
    if (!GetClassInfo(hi ? wt[cur_task].hinst : 0, w32_text(name, nm, sizeof(nm)), d))
        return 0;
    w32_cv(S_WC, d, b, 0);
    *(DWORD FAR *)(b + 4) = w32_unproc(*(DWORD FAR *)(d + 2));
    *(DWORD FAR *)(b + 16) = hi;
    *(DWORD FAR *)(b + 32) = 0;                 /* Menuename nicht bekannt */
    *(DWORD FAR *)(b + 36) = name;
    PUT(p, b, 40);
    return 1;
}
static DWORD __far __cdecl u_CreateWindowEx(DWORD ex, DWORD cls, DWORD title, DWORD style,
    DWORD x, DWORD y, DWORD cx, DWORD cy, DWORD parent, DWORD menu, DWORD hinst, DWORD param)
{
    char cn[64], tn[256];
    struct w32env FAR *e = ENV;
    LPCSTR c = w32_text(cls, cn, sizeof(cn)), t = w32_text(title, tn, sizeof(tn));
    DWORD base = e->rbase;
    WORD cc[2], r;
    void FAR *pp = (void FAR *)param;
    if (param && SELOF(c) && !fstricmp(c, "MDICLIENT")) {   /* CLIENTCREATESTRUCT */
        w32_get("ww", cc, param);
        pp = cc;
    }
    e->rbase = hinst;                   /* Menue der Klasse               */
    r = CreateWindowEx(ex, c, t, style, w32_co(x), w32_co(y), w32_co(cx), w32_co(cy), LOWORD(parent),
                       LOWORD(menu), wt[cur_task].hinst, pp);
    e->rbase = base;
    return r;
}
static DWORD __far __cdecl u_ShowWindow(DWORD h, DWORD c)
{
    /* nCmdShow kommt wie im Win16-Start vom Aufrufer (WinExec) */
    return ShowWindow(LOWORD(h), LOWORD(c) == 10 ? ENV->show : LOWORD(c));
}
struct ps16 { WORD hdc; WORD erase; RECT rc; WORD rest[10]; };
struct ps32 { DWORD hdc, erase; long rc[4]; DWORD restore, inc; BYTE rgb[32]; };
static DWORD __far __cdecl u_BeginPaint(DWORD h, DWORD pps)
{
    struct ps16 p;
    struct ps32 q;
    HDC dc;
    fmemset(&q, 0, sizeof(q));
    fmemset(&p, 0, sizeof(p));
    dc = BeginPaint(LOWORD(h), &p);
    w32_cv("wwcccc", &p, &q, 0);
    q.hdc = dc;
    PUT(pps, &q, sizeof(q));
    return dc;
}
static DWORD __far __cdecl u_EndPaint(DWORD h, DWORD pps)
{
    struct ps16 p;
    fmemset(&p, 0, sizeof(p));
    w32_get("wwcccc", &p, pps);
    return EndPaint(LOWORD(h), &p);
}

/* ---- Fensterworte: -6, -8, -12 sind bei Win16 WORDs, -21 gibt es dort
   nicht (Eigenschaft); Prozeduren wie in w32_unproc ------------------------- */
static const char __far k_ud[] = "W32USER";
static int is_dlg(HWND h)
{
    char c[16];
    return GetClassName(h, c, sizeof(c)) && !fstrcmp(c, "#32770");
}
/* Eigenschaft mit 32 Bit: das obere Wort unter einem zweiten Namen (auch
   bei einem Atom: CTL3D merkt sich so die alte Fensterprozedur) */
WORD API GlobalGetAtomName(WORD a, LPSTR s, short n);
static LPCSTR hiname(LPCSTR s, char FAR *b)
{
    b[0] = '\1';
    if (SELOF(s))
        fstrncpy(b + 1, s, 63);
    else if (!GlobalGetAtomName(OFFOF(s), b + 1, 62))
        b[1] = 0;
    return b;
}
static DWORD prop(HWND h, LPCSTR s, DWORD v, char op)   /* g, s, r         */
{
    char b[64];
    DWORD o = MAKELONG(GetProp(h, s), GetProp(h, hiname(s, b)));
    if (op == 'g')
        return o;
    if (op == 'r') {
        RemoveProp(h, s);
        if (HIWORD(o))
            RemoveProp(h, b);
        return o;
    }
    if (HIWORD(v) || HIWORD(o))
        SetProp(h, b, HIWORD(v));
    return SetProp(h, s, LOWORD(v));
}
static DWORD __far __cdecl u_GetWindowLong(DWORD h, DWORD ix)
{
    HWND w = LOWORD(h);
    short i = (short)ix;
    LONG v;
    if (i == -6)
        return GetWindowWord(w, i) ? START->exe_base : 0;
    if (i == -8 || i == -12)
        return GetWindowWord(w, i);
    if (i == -21)
        return prop(w, k_ud, 0, 'g');
    v = GetWindowLong(w, i);
    return i == -4 || (i == 4 && is_dlg(w)) ? w32_unproc(v) : v;
}
DWORD w32_send(HWND h, DWORD m, DWORD w, DWORD l);
BOOL  API IsWindow(HWND h);
static DWORD __far __cdecl u_SetWindowLong(DWORD h, DWORD ix, DWORD v)
{
    HWND w = LOWORD(h);
    short i = (short)ix;
    DWORD o;
    if (i == -6)
        return START->exe_base;
    if (i == -8 || i == -12)
        return SetWindowWord(w, i, LOWORD(v));
    if (i == -21) {
        o = prop(w, k_ud, 0, 'g');
        prop(w, k_ud, v, 's');
        return o;
    }
    if (i == -4 || (i == 4 && is_dlg(w)))
        return w32_unproc(SetWindowLong(w, i, w32_mkproc(v, P_WND)));
    if ((i == -16 || i == -20) && IsWindow(w)) {
        /* WM_STYLECHANGING/WM_STYLECHANGED gibt es bei Win16 nicht; Listen
           wechseln daran ihre Ansicht (STYLESTRUCT, liegt flach im Stapel) */
        DWORD s[2];
        s[0] = GetWindowLong(w, i);
        s[1] = v;
        w32_send(w, 0x007C, (long)i, ENV->flat + OFFOF((void FAR *)s));
        o = SetWindowLong(w, i, s[1]);
        w32_send(w, 0x007D, (long)i, ENV->flat + OFFOF((void FAR *)s));
        return o;
    }
    return SetWindowLong(w, i, v);
}
static DWORD __far __cdecl u_GetWindowWord(DWORD h, DWORD i)
{
    return (short)i < 0 ? LOWORD(u_GetWindowLong(h, i)) : GetWindowWord(LOWORD(h), (short)i);
}
static DWORD __far __cdecl u_SetWindowWord(DWORD h, DWORD i, DWORD v)
{
    return SetWindowWord(LOWORD(h), (short)i, LOWORD(v));
}
static DWORD __far __cdecl u_GetClassLong(DWORD h, DWORD ix)
{
    short i = (short)ix;
    if (i == -16)
        return START->exe_base;
    if (i == -24)
        return w32_unproc(GetClassLong(LOWORD(h), i));
    return i < 0 && i != -8 ? GetClassWord(LOWORD(h), i) : GetClassLong(LOWORD(h), i);
}
static DWORD __far __cdecl u_SetClassLong(DWORD h, DWORD ix, DWORD v)
{
    short i = (short)ix;
    if (i == -24)
        return w32_unproc(SetClassLong(LOWORD(h), i, w32_mkproc(v, P_WND)));
    return i < 0 && i != -8 ? SetClassWord(LOWORD(h), i, LOWORD(v)) : SetClassLong(LOWORD(h), i, v);
}
static DWORD __far __cdecl u_GetClassWord(DWORD h, DWORD i) { return GetClassWord(LOWORD(h), (short)i); }
static DWORD __far __cdecl u_SetClassWord(DWORD h, DWORD i, DWORD v)
{
    return SetClassWord(LOWORD(h), (short)i, LOWORD(v));
}
static DWORD __far __cdecl u_SetProp(DWORD h, DWORD s, DWORD v)
{
    char b[64];
    return prop(LOWORD(h), w32_text(s, b, sizeof(b)), v, 's');
}
static DWORD __far __cdecl u_GetProp(DWORD h, DWORD s)
{
    char b[64];
    return prop(LOWORD(h), w32_text(s, b, sizeof(b)), 0, 'g');
}
static DWORD __far __cdecl u_RemoveProp(DWORD h, DWORD s)
{
    char b[64];
    return prop(LOWORD(h), w32_text(s, b, sizeof(b)), 0, 'r');
}
static DWORD __far __cdecl u_GetWindowThreadProcessId(DWORD h, DWORD p)
{
    DWORD t = GetWindowTask(LOWORD(h));
    DWORD g = t ? PROG((WORD)t - 1) + 1 : 0;
    if (p)
        PUT(p, &g, 4);
    return t;
}
static DWORD __far __cdecl u_IsWindowUnicode(DWORD h) { (void)h; return 0; }

#define S_WPL "wwwcccccccc"
static DWORD __far __cdecl u_GetWindowPlacement(DWORD h, DWORD p)
{
    struct wpl w;
    DWORD b[11];
    w.len = sizeof(w);
    if (!GetWindowPlacement(LOWORD(h), &w))
        return 0;
    w32_cv(S_WPL, &w, b, 0);
    b[0] = 44;
    PUT(p, b, 44);
    return 1;
}
static DWORD __far __cdecl u_SetWindowPlacement(DWORD h, DWORD p)
{
    struct wpl w;
    w32_get(S_WPL, &w, p);
    w.len = sizeof(w);
    return SetWindowPlacement(LOWORD(h), &w);
}
static DWORD __far __cdecl u_SetScrollInfo(DWORD h, DWORD bar, DWORD p, DWORD redraw)
{
    struct sinfo s;
    fmemset(&s, 0, sizeof(s));
    w32_get("wwccwc", &s, p);
    s.cb = sizeof(s);
    return (long)SetScrollInfo(LOWORD(h), LOWORD(bar), &s, LOWORD(redraw));
}
static DWORD __far __cdecl u_GetScrollInfo(DWORD h, DWORD bar, DWORD p)
{
    struct sinfo s;
    DWORD b[7];
    w32_get("wwccwc", &s, p);
    s.cb = sizeof(s);
    s.track = 0;
    if (!GetScrollInfo(LOWORD(h), LOWORD(bar), &s))
        return 0;
    w32_cv("wwccwcc", &s, b, 0);
    b[0] = 28;
    PUT(p + 8, b + 2, (s.mask & 0x10) ? 20 : 16);
    return 1;
}
static DWORD __far __cdecl u_SetTimer(DWORD h, DWORD id, DWORD ms, DWORD proc)
{
    return SetTimer(LOWORD(h), LOWORD(id), ms > 0xFFFFUL ? 0xFFFF : LOWORD(ms), w32_mkproc(proc, P_TIMER));
}

/* ---- Dialoge und Menues ------------------------------------------------------ */
/* EndDialog und PostQuitMessage: Win16 kennt nur 16 Bit Ergebnis */
DWORD w32_wide(WORD r, WORD k, DWORD v)
{
    return k && r == LOWORD(v) ? v : (long)(short)r;
}
static DWORD __far __cdecl u_EndDialog(DWORD h, DWORD r)
{
    struct w32env FAR *e = ENV;
    e->endw = 1;
    e->endv = r;
    return EndDialog(LOWORD(h), LOWORD(r));
}
static DWORD __far __cdecl u_PostQuitMessage(DWORD c)
{
    struct w32env FAR *e = ENV;
    e->quit = 1;
    e->quitv = c;
    PostQuitMessage(LOWORD(c));
    return 1;
}
static DWORD dlgend(short r)
{
    struct w32env FAR *e = ENV;
    DWORD v = w32_wide(r, e->endw, e->endv);
    e->endw = 0;
    return v;
}
static DWORD __far __cdecl u_DialogBoxParam(DWORD hi, DWORD t, DWORD own, DWORD proc, DWORD lp)
{
    struct w32env FAR *e = ENV;
    DWORD base = e->rbase;
    char nm[64];
    short r;
    e->rbase = hi;
    r = DialogBoxParam(wt[cur_task].hinst, w32_text(t, nm, sizeof(nm)), LOWORD(own),
                       w32_mkproc(proc, P_WND), lp);
    e->rbase = base;
    return dlgend(r);
}
static DWORD __far __cdecl u_LoadIcon(DWORD hi, DWORD name)
{
    struct w32env FAR *e = ENV;
    DWORD base = e->rbase, r;
    char nm[64];
    LPCSTR n = w32_text(name, nm, sizeof(nm));
    WORD inst = hi ? wt[cur_task].hinst : 0;
    e->rbase = hi;                      /* Win16 gaebe ein Ersatzsymbol   */
    r = hi && !w32_res_find(mod_of_inst(inst), MKFP(0, 14), n) ? 0 : LoadIcon(inst, n);
    e->rbase = base;
    return r;
}
static DWORD __far __cdecl u_DialogBoxIndirectParam(DWORD hi, DWORD t, DWORD own, DWORD proc, DWORD lp)
{
    struct w32env FAR *e = ENV;
    DWORD base = e->rbase;
    WORD s = w32_dlg16(t);
    short r;
    if (!s)
        return 0xFFFFFFFFUL;
    e->rbase = hi;
    r = DialogBoxIndirectParam(wt[cur_task].hinst, s, LOWORD(own), w32_mkproc(proc, P_WND), lp);
    e->rbase = base;
    seg_del(s);
    return dlgend(r);
}
static DWORD __far __cdecl u_CreateDialogIndirectParam(DWORD hi, DWORD t, DWORD own, DWORD proc, DWORD lp)
{
    struct w32env FAR *e = ENV;
    DWORD base = e->rbase;
    WORD s = w32_dlg16(t), r;
    if (!s)
        return 0;
    e->rbase = hi;
    r = CreateDialogIndirectParam(wt[cur_task].hinst, MKFP(s, 0), LOWORD(own), w32_mkproc(proc, P_WND), lp);
    e->rbase = base;
    seg_del(s);
    return r;
}
static DWORD __far __cdecl u_LoadMenuIndirect(DWORD t)
{
    WORD s = w32_menu16(t), r;
    if (!s)
        return 0;
    r = LoadMenuIndirect(MKFP(s, 0));
    seg_del(s);
    return r;
}
/* Eintrag: Text, Bitmap (Griff) oder eine Zahl fuer selbst gezeichnete */
static LPCSTR item(DWORD fl, DWORD p, char FAR *b, WORD n)
{
    if (fl & 0x900)                     /* OWNERDRAW, SEPARATOR           */
        return (LPCSTR)p;
    if (fl & 4)                         /* BITMAP                         */
        return (LPCSTR)(DWORD)LOWORD(p);
    return w32_text(p, b, n);
}
static DWORD __far __cdecl u_AppendMenu(DWORD h, DWORD fl, DWORD id, DWORD p)
{
    char b[256];
    return AppendMenu(LOWORD(h), LOWORD(fl), LOWORD(id), item(fl, p, b, sizeof(b)));
}
static DWORD __far __cdecl u_InsertMenu(DWORD h, DWORD pos, DWORD fl, DWORD id, DWORD p)
{
    char b[256];
    return InsertMenu(LOWORD(h), LOWORD(pos), LOWORD(fl), LOWORD(id), item(fl, p, b, sizeof(b)));
}
static DWORD __far __cdecl u_ModifyMenu(DWORD h, DWORD pos, DWORD fl, DWORD id, DWORD p)
{
    char b[256];
    return ModifyMenu(LOWORD(h), LOWORD(pos), LOWORD(fl), LOWORD(id), item(fl, p, b, sizeof(b)));
}
static DWORD __far __cdecl u_SetDlgItemInt(DWORD d, DWORD id, DWORD v, DWORD sgn)
{
    char b[16];
    _wsprintf(b, sgn ? "%ld" : "%lu", v);
    return SetDlgItemText(LOWORD(d), LOWORD(id), b);
}
static DWORD __far __cdecl u_GetDlgItemInt(DWORD d, DWORD id, DWORD pok, DWORD sgn)
{
    char b[32];
    DWORD v = 0, ok = 0, x;
    WORD i = 0, neg = 0;
    b[0] = 0;
    GetDlgItemText(LOWORD(d), LOWORD(id), b, sizeof(b));
    while (b[i] == ' ')
        i++;
    if (b[i] == '-' && sgn)
        neg = 1, i++;
    else if (b[i] == '+')
        i++;
    for (; b[i] >= '0' && b[i] <= '9'; i++, ok = 1) {
        x = (v << 3) + (v << 1) + (b[i] - '0');
        if (v > 0x19999999UL || x < v)
            break;
        v = x;
    }
    if (b[i] || (sgn && v > 0x7FFFFFFFUL + neg))
        ok = 0;
    if (pok)
        PUT(pok, &ok, 4);
    return !ok ? 0 : neg ? 0 - v : v;
}
static DWORD __far __cdecl u_MapWindowPoints(DWORD from, DWORD to, DWORD p, DWORD n)
{
    POINT q, z;
    WORD i;
    z.x = z.y = 0;
    MapWindowPoints(LOWORD(from), LOWORD(to), &z, 1);
    for (i = 0; i < LOWORD(n); i++, p += 8) {
        w32_get("cc", &q, p);
        q.x += z.x;
        q.y += z.y;
        w32_put("cc", &q, p);
    }
    return MAKELONG(z.x, z.y);
}

/* ---- System -------------------------------------------------------------------- */
static DWORD __far __cdecl u_SystemParametersInfo(DWORD act, DWORD p, DWORD pv, DWORD ini)
{
    char b[260];
    WORD r, a = LOWORD(act);
    if (a == 0x14 || a == 0x15)         /* Hintergrundbild, Muster        */
        return SystemParametersInfo(a, LOWORD(p), (void FAR *)w32_text(pv, b, sizeof(b)), LOWORD(ini));
    if (a == 3 || a == 4) {
        if (a == 4)
            w32_get("ccc", b, pv);
        r = SystemParametersInfo(a, LOWORD(p), b, LOWORD(ini));
        if (a == 3 && r)
            w32_put("ccc", b, pv);
        return r;
    }
    if (a == 0x30) {                    /* GETWORKAREA: der Bildschirm    */
        short API GetSystemMetrics(short i);
        RECT rc;
        rc.left = rc.top = 0;
        rc.right = GetSystemMetrics(0);
        rc.bottom = GetSystemMetrics(1);
        w32_put("cccc", &rc, pv);
        return 1;
    }
    if (a == 0x1F || a == 0x29 || a == 0x2A || a > 0x57)
        return 0;                       /* Strukturen: noch nicht         */
    *(short FAR *)b = 0;
    r = SystemParametersInfo(a, LOWORD(p), pv ? b : (char FAR *)0, LOWORD(ini));
    if (r && pv)
        w32_put("c", b, pv);
    return r;
}
static DWORD __far __cdecl u_WinHelp(DWORD h, DWORD file, DWORD cmd, DWORD data)
{
    char f[160], k[128];
    WORD c = LOWORD(cmd);
    if (c == 0x101 || c == 0x105 || c == 0x102)         /* Stichwort, Makro */
        data = (DWORD)w32_text(data, k, sizeof(k));
    else if (c == 0x201 || c == 0x203)  /* MULTIKEY, SETWINPOS: ohne      */
        data = 0, c = 3;
    return WinHelp(LOWORD(h), w32_text(file, f, sizeof(f)), c, data);
}
static DWORD __far __cdecl u_SetSysColors(DWORD n, DWORD pi, DWORD pv)
{
    short ix[32];
    DWORD v[32], t;
    WORD i;
    if (n > 32)
        n = 32;
    for (i = 0; i < LOWORD(n); i++) {
        GET(pi + 4 * i, &t, 4);
        ix[i] = (short)t;
        GET(pv + 4 * i, &v[i], 4);
    }
    SetSysColors((short)n, ix, v);
    return 1;
}
static DWORD __far __cdecl u_GetKeyboardState(DWORD p)
{
    BYTE b[256];
    GetKeyboardState(b);
    PUT(p, b, 256);
    return 1;
}
static DWORD __far __cdecl u_SetKeyboardState(DWORD p)
{
    BYTE b[256];
    GET(p, b, 256);
    SetKeyboardState(b);
    return 1;
}
static DWORD __far __cdecl u_ToAscii(DWORD vk, DWORD sc, DWORD ks, DWORD out, DWORD fl)
{
    BYTE b[256];
    DWORD o = 0;
    short r;
    GET(ks, b, 256);
    r = ToAscii(LOWORD(vk), LOWORD(sc), b, &o, LOWORD(fl));
    PUT(out, &o, 2);
    return (long)r;
}
static DWORD icon(DWORD hx, DWORD hy, DWORD w, DWORD h, DWORD pl, DWORD bpp, DWORD a, DWORD x, int cur)
{
    BYTE m[128];
    WORD na = ((LOWORD(w) + 15) >> 4) * 2 * LOWORD(h);
    void FAR *p;
    if (na > sizeof(m) || w > 64 || h > 64)
        return 0;
    GET(a, m, na);
    if (!(p = w32_far(x, (DWORD)(((LOWORD(w) * LOWORD(bpp) + 15) >> 4) * 2) * LOWORD(h) * LOWORD(pl), 1)))
        return 0;
    w = cur ? CreateCursor(wt[cur_task].hinst, LOWORD(hx), LOWORD(hy), LOWORD(w), LOWORD(h), m, p) :
              CreateIcon(wt[cur_task].hinst, LOWORD(w), LOWORD(h), (BYTE)pl, (BYTE)bpp, m, p);
    w32_fardone(0);
    return w;
}
static DWORD __far __cdecl u_CreateIcon(DWORD hi, DWORD w, DWORD h, DWORD pl, DWORD bpp, DWORD a, DWORD x)
{
    (void)hi;
    return icon(0, 0, w, h, pl, bpp, a, x, 0);
}
static DWORD __far __cdecl u_CreateCursor(DWORD hi, DWORD hx, DWORD hy, DWORD w, DWORD h, DWORD a, DWORD x)
{
    (void)hi;
    return icon(hx, hy, w, h, 1, 1, a, x, 1);
}
static DWORD __far __cdecl u_CopyIcon(DWORD h) { return CopyIcon(wt[cur_task].hinst, LOWORD(h)); }

/* ---- Text ------------------------------------------------------------------------ */
static WORD tabs_get(DWORD nt, DWORD p, short FAR *t)
{
    WORD i, n = nt > 32 ? 32 : LOWORD(nt);
    if (!p)
        return 0;
    for (i = 0; i < n; i++)
        w32_get("c", t + i, p + 4 * i);
    return n;
}
static DWORD __far __cdecl u_GetTabbedTextExtent(DWORD dc, DWORD s, DWORD n, DWORD nt, DWORD p)
{
    char b[512];
    short t[32];
    if (n == 0xFFFFFFFFUL)
        n = w32_flen(s);
    if (n > sizeof(b))
        n = sizeof(b);
    if (n)
        GET(s, b, (WORD)n);
    nt = tabs_get(nt, p, t);
    return GetTabbedTextExtent(LOWORD(dc), b, (short)n, (short)nt, nt ? t : (short FAR *)0);
}
static DWORD __far __cdecl u_TabbedTextOut(DWORD dc, DWORD x, DWORD y, DWORD s, DWORD n, DWORD nt, DWORD p,
                                           DWORD org)
{
    char b[512];
    short t[32];
    if (n == 0xFFFFFFFFUL)
        n = w32_flen(s);
    if (n > sizeof(b))
        n = sizeof(b);
    if (n)
        GET(s, b, (WORD)n);
    nt = tabs_get(nt, p, t);
    return TabbedTextOut(LOWORD(dc), w32_co(x), w32_co(y), b, (short)n, (short)nt,
                         nt ? t : (short FAR *)0, w32_co(org));
}
static DWORD __far __cdecl u_GrayString(DWORD dc, DWORD br, DWORD proc, DWORD s, DWORD n, DWORD x, DWORD y,
                                        DWORD cx, DWORD cy)
{
    char b[256];
    if (proc)                           /* eigene Ausgabe: noch nicht     */
        return 0;
    return GrayString(LOWORD(dc), LOWORD(br), 0, w32_text(s, b, sizeof(b)), (short)n, w32_co(x), w32_co(y),
                      w32_co(cx), w32_co(cy));
}
/* Text oder n Zeichen in Stuecken umwandeln: u gross, l klein, o nach OEM,
   a von OEM */
static DWORD conv(DWORD p, DWORD d, DWORD n, char how)
{
    char b[129];
    WORD k, all = n == 0xFFFFFFFFUL;
    DWORD r = 0;
    do {
        if (all)
            k = w32_str(ENV->dsel, p, b, sizeof(b));
        else {
            k = n > sizeof(b) - 1 ? sizeof(b) - 1 : (WORD)n;
            if (k)
                GET(p, b, k);
            n -= k;
        }
        b[k] = 0;
        switch (how) {
        case 'u': case 'l': {
            WORD i;
            for (i = 0; i < k; i++)
                b[i] = (char)(DWORD)(how == 'u' ? AnsiUpper((LPSTR)(DWORD)(BYTE)b[i]) :
                                                  AnsiLower((LPSTR)(DWORD)(BYTE)b[i]));
            break; }
        case 'o': AnsiToOemBuff(b, b, k); break;
        case 'a': OemToAnsiBuff(b, b, k); break;
        }
        if (k || all)
            PUT(d, b, all && k < sizeof(b) - 1 ? k + 1 : k);
        p += k;
        d += k;
        r += k;
    } while (all ? k == sizeof(b) - 1 : n != 0);
    return r;
}
#define ALL 0xFFFFFFFFUL
static DWORD chcase(DWORD p, char how)
{
    if (p < 0x10000UL)
        return (DWORD)(how == 'u' ? AnsiUpper((LPSTR)p) : AnsiLower((LPSTR)p)) & 0xFF;
    conv(p, p, ALL, how);
    return p;
}
static DWORD __far __cdecl u_CharUpper(DWORD p) { return chcase(p, 'u'); }
static DWORD __far __cdecl u_CharLower(DWORD p) { return chcase(p, 'l'); }
static DWORD __far __cdecl u_CharUpperBuff(DWORD p, DWORD n) { return conv(p, p, n, 'u'); }
static DWORD __far __cdecl u_CharLowerBuff(DWORD p, DWORD n) { return conv(p, p, n, 'l'); }
static DWORD __far __cdecl u_CharToOem(DWORD s, DWORD d) { conv(s, d, ALL, 'o'); return 1; }
static DWORD __far __cdecl u_OemToChar(DWORD s, DWORD d) { conv(s, d, ALL, 'a'); return 1; }
static DWORD __far __cdecl u_CharToOemBuff(DWORD s, DWORD d, DWORD n) { conv(s, d, n, 'o'); return 1; }
static DWORD __far __cdecl u_OemToCharBuff(DWORD s, DWORD d, DWORD n) { conv(s, d, n, 'a'); return 1; }

/* ---- Zwischenablage: Texte und andere Speicherbloecke werden zwischen der
   Halde des Programms und einem Win16-Block kopiert; Bitmap und Palette sind
   Griffe der Oberflaeche ------------------------------------------------------- */
static int is_hnd(WORD f)
{
    return f == 2 || f == 9 || f == 0x80 || f == 0x82 || (f >= 0x300 && f <= 0x3FF);
}
static DWORD __far __cdecl u_SetClipboardData(DWORD f, DWORD h)
{
    DWORD n, p;
    WORD g;
    if (!h || is_hnd(LOWORD(f)))
        return SetClipboardData(LOWORD(f), LOWORD(h));
    n = w32_gsize(h);
    if (LOWORD(f) == 3) {               /* METAFILEPICT: 16 -> 8 Byte, der */
        DWORD q[4];                     /* Griff der Metadatei ist gleich  */
        WORD FAR *w;
        if (n < 16 || !(p = w32_glock(h)))
            return 0;
        GET(p, q, 16);
        w32_gunlock(h);
        if (!(g = GlobalAlloc(0x2002, 8)))
            return 0;
        w = (WORD FAR *)GlobalLock(g);
        w[0] = LOWORD(q[0]); w[1] = w32_co(q[1]);
        w[2] = w32_co(q[2]); w[3] = LOWORD(q[3]);
        GlobalUnlock(g);
        return SetClipboardData(3, g) ? h : 0;
    }
    if (!n || n > 0xFFF0UL || !(p = w32_glock(h)))
        return 0;
    if ((g = GlobalAlloc(0x2002, n)) != 0)
        GET(p, (void FAR *)GlobalLock(g), (WORD)n);
    w32_gunlock(h);
    /* der Block des Programms bleibt: manche lesen ihn danach noch */
    return g && SetClipboardData(LOWORD(f), g) ? h : 0;
}
static DWORD __far __cdecl u_GetClipboardData(DWORD f)
{
    struct w32env FAR *e;
    WORD g = GetClipboardData(LOWORD(f));
    DWORD n, h, p;
    if (!g || is_hnd(LOWORD(f)))
        return g;
    n = GlobalSize(g);
    if (!n || n > 0xFFF0UL || !(h = w32_galloc(0x42, LOWORD(f) == 3 ? 16 : n)))
        return 0;
    if ((p = w32_glock(h)) != 0) {
        if (LOWORD(f) == 3) {
            short FAR *w = (short FAR *)GlobalLock(g);
            DWORD q[4];
            q[0] = (WORD)w[0]; q[1] = (long)w[1]; q[2] = (long)w[2]; q[3] = (WORD)w[3];
            PUT(p, q, 16);
        } else
            PUT(p, (void FAR *)GlobalLock(g), (WORD)n);
        GlobalUnlock(g);
    }
    w32_gunlock(h);
    /* gehoert dem System: die letzten vier bleiben gueltig */
    e = PENV;
    if (e->cbh[e->cbn])
        w32_gfree(e->cbh[e->cbn]);
    e->cbh[e->cbn] = h;
    e->cbn = (e->cbn + 1) & 3;
    return h;
}

static DWORD __far __cdecl u_TrackPopupMenuEx(DWORD m, DWORD fl, DWORD x, DWORD y, DWORD h, DWORD p)
{
    (void)p;                            /* freizuhaltende Flaeche         */
    return TrackPopupMenu(LOWORD(m), LOWORD(fl), LOWORD(x), LOWORD(y), 0, LOWORD(h), 0);
}
static DWORD __far __cdecl u_PostThreadMessage(DWORD t, DWORD m, DWORD w, DWORD l)
{
    if (!PostAppMessage(LOWORD(t), LOWORD(m), LOWORD(w), l)) {
        /* GetLastError: ERROR_INVALID_THREAD_ID */
        *(DWORD FAR *)MKFP(SELOF(ENV), W32E_TEB + 0x34) = 1444;
        return 0;
    }
    if (PROG(LOWORD(t) - 1) == own_task())
        w32_wpost(0, LOWORD(m), w, l);
    return 1;
}

/* ---- Tastenkuerzel: Win16 hat 5 Byte je Eintrag (Bit 7 = letzter), ACCEL 6 --- */
static DWORD __far __cdecl u_CreateAcceleratorTable(DWORD p, DWORD n)
{
    WORD g, i, a[3];
    BYTE FAR *q;
    if (!n || n > 256 || !(g = GlobalAlloc(0x40, n * 5)))
        return 0;
    q = (BYTE FAR *)GlobalLock(g);
    for (i = 0; i < (WORD)n; i++, q += 5) {
        GET(p + i * 6, a, 6);
        q[0] = (BYTE)((a[0] & 0x1F) | (i + 1 == (WORD)n ? 0x80 : 0));
        *(WORD FAR *)(q + 1) = a[1];
        *(WORD FAR *)(q + 3) = a[2];
    }
    return SELOF(GlobalLock(g));
}
static DWORD __far __cdecl u_CopyAcceleratorTable(DWORD h, DWORD p, DWORD n)
{
    const BYTE FAR *q = MKFP(LOWORD(h), 0);
    WORD i, a[3];
    if (!LOWORD(h))
        return 0;
    for (i = 0; i < 256; i++, q += 5) {
        if (p) {
            if (i >= (WORD)n)
                break;
            a[0] = q[0] & 0x1F;
            a[1] = *(const WORD FAR *)(q + 1);
            a[2] = *(const WORD FAR *)(q + 3);
            PUT(p + i * 6, a, 6);
        }
        if (q[0] & 0x80)
            return i + 1;
    }
    return i;
}
static DWORD __far __cdecl u_DestroyAcceleratorTable(DWORD h)
{
    return LOWORD(h) && !GlobalFree(LOWORD(h));
}

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_usrtab[] = {      /* USER32                 */
    F("RegisterClassA", u_RegisterClass, 1),
    F("RegisterClassExA", u_RegisterClassEx, 1),
    F("GetClassInfoA", u_GetClassInfo, 3),
    F("CreateWindowExA", u_CreateWindowEx, 12),
    F("ShowWindow", u_ShowWindow, 2),
    F("BeginPaint", u_BeginPaint, 2),
    F("EndPaint", u_EndPaint, 2),
    F("GetWindowLongA", u_GetWindowLong, 2),
    F("SetWindowLongA", u_SetWindowLong, 3),
    F("GetWindowWord", u_GetWindowWord, 2),
    F("SetWindowWord", u_SetWindowWord, 3),
    F("GetClassLongA", u_GetClassLong, 2),
    F("SetClassLongA", u_SetClassLong, 3),
    F("GetClassWord", u_GetClassWord, 2),
    F("SetClassWord", u_SetClassWord, 3),
    F("SetPropA", u_SetProp, 3),
    F("GetPropA", u_GetProp, 2),
    F("RemovePropA", u_RemoveProp, 2),
    F("GetWindowThreadProcessId", u_GetWindowThreadProcessId, 2),
    F("IsWindowUnicode", u_IsWindowUnicode, 1),
    F("GetWindowPlacement", u_GetWindowPlacement, 2),
    F("SetWindowPlacement", u_SetWindowPlacement, 2),
    F("GetScrollInfo", u_GetScrollInfo, 3),
    F("SetScrollInfo", u_SetScrollInfo, 4),
    F("SetTimer", u_SetTimer, 4),
    F("DialogBoxParamA", u_DialogBoxParam, 5),
    F("PostQuitMessage", u_PostQuitMessage, 1),
    F("EndDialog", u_EndDialog, 2),
    F("LoadIconA", u_LoadIcon, 2),
    F("DialogBoxIndirectParamA", u_DialogBoxIndirectParam, 5),
    F("CreateDialogIndirectParamA", u_CreateDialogIndirectParam, 5),
    F("LoadMenuIndirectA", u_LoadMenuIndirect, 1),
    F("AppendMenuA", u_AppendMenu, 4),
    F("InsertMenuA", u_InsertMenu, 5),
    F("ModifyMenuA", u_ModifyMenu, 5),
    F("SetDlgItemInt", u_SetDlgItemInt, 4),
    F("GetDlgItemInt", u_GetDlgItemInt, 4),
    F("MapWindowPoints", u_MapWindowPoints, 4),
    F("SystemParametersInfoA", u_SystemParametersInfo, 4),
    F("WinHelpA", u_WinHelp, 4),
    F("SetSysColors", u_SetSysColors, 3),
    F("GetKeyboardState", u_GetKeyboardState, 1),
    F("SetKeyboardState", u_SetKeyboardState, 1),
    F("ToAscii", u_ToAscii, 5),
    F("CreateIcon", u_CreateIcon, 7),
    F("CreateCursor", u_CreateCursor, 7),
    F("CopyIcon", u_CopyIcon, 1),
    F("GetTabbedTextExtentA", u_GetTabbedTextExtent, 5),
    F("TabbedTextOutA", u_TabbedTextOut, 8),
    F("GrayStringA", u_GrayString, 9),
    F("CharUpperA", u_CharUpper, 1),
    F("CharLowerA", u_CharLower, 1),
    F("CharUpperBuffA", u_CharUpperBuff, 2),
    F("CharLowerBuffA", u_CharLowerBuff, 2),
    F("CharToOemA", u_CharToOem, 2),
    F("OemToCharA", u_OemToChar, 2),
    F("CharToOemBuffA", u_CharToOemBuff, 3),
    F("OemToCharBuffA", u_OemToCharBuff, 3),
    F("TrackPopupMenuEx", u_TrackPopupMenuEx, 6),
    F("PostThreadMessageA", u_PostThreadMessage, 4),
    F("CreateAcceleratorTableA", u_CreateAcceleratorTable, 2),
    F("CopyAcceleratorTableA", u_CopyAcceleratorTable, 3),
    F("DestroyAcceleratorTable", u_DestroyAcceleratorTable, 1),
    F("SetClipboardData", u_SetClipboardData, 2),
    F("GetClipboardData", u_GetClipboardData, 1),
    { 0, 0, 0 }
};
