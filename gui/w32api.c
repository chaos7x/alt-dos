/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - die Win32-Funktionen, die ueber die Oberflaeche und den Kern
 * von Win16 laufen: USER32, GDI32 und der Teil von KERNEL32, der nicht in
 * KERNEL32.DLL (win32/) steht. Argumente kommen als DWORD (w32thk.asm),
 * Zeiger des Programms sind Offsets im Fenster und werden nur kopiert
 * (GET, PUT, str). docs/WIN32S.md.
 *
 * Modell large mit -zc -zt0 (GXFLAGS): nichts in DGROUP.
 */
#include "w32.h"

void API OutputDebugString(LPCSTR s);
WORD API WinExec(LPCSTR cmd, WORD show);
HWND API FindWindow(LPCSTR cls, LPCSTR title);
WORD API RegisterClass(void FAR *wcp);
HWND API CreateWindowEx(DWORD ex, LPCSTR cname, LPCSTR title, DWORD style,
                        short x, short y, short cx, short cy, HWND parent,
                        HMENU menu, WORD hinst, void FAR *param);
BOOL API ShowWindow(HWND h, short cmd);
void API UpdateWindow(HWND h);
BOOL API DestroyWindow(HWND h);
BOOL API IsWindow(HWND h);
BOOL API GetMessage(MSG FAR *m, HWND h, WORD lo, WORD hi);
BOOL API TranslateMessage(const MSG FAR *m);
LONG API DispatchMessage(const MSG FAR *m);
LONG API DefWindowProc(HWND h, WORD m, WORD wp, DWORD lp);
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
LONG API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
void API PostQuitMessage(short code);
HDC  API BeginPaint(HWND h, void FAR *pv);
BOOL API EndPaint(HWND h, void FAR *pv);
HDC  API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
void API GetClientRect(HWND h, LPRECT r);
void API InvalidateRect(HWND h, const RECT FAR *r, BOOL erase);
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
short API MessageBox(HWND owner, LPCSTR text, LPCSTR cap, WORD type);
BOOL API SetWindowText(HWND h, LPCSTR s);
WORD API LoadCursor(WORD hinst, LPCSTR id);
WORD API LoadIcon(WORD hinst, LPCSTR id);
BOOL API TextOut(HDC h, short x, short y, LPCSTR s, short n);
BOOL API Rectangle(HDC h, short l, short t, short r, short b);
HGDIOBJ API GetStockObject(short i);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL API DeleteObject(HGDIOBJ o);
HBRUSH API CreateSolidBrush(DWORD color);

LPSTR API AnsiUpper(LPSTR s);
LPSTR API AnsiLower(LPSTR s);
void task_yield_to_main(void);
void API MessageBeep(WORD t);
WORD API SetErrorMode(WORD m);
WORD API GlobalAddAtom(LPCSTR s);
WORD API GlobalFindAtom(LPCSTR s);
WORD API GlobalDeleteAtom(WORD a);
WORD API GlobalGetAtomName(WORD a, LPSTR buf, short n);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
BOOL API WriteProfileString(LPCSTR sec, LPCSTR key, LPCSTR val);
short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n, LPCSTR f);
BOOL API WritePrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR f);
WORD API GetPrivateProfileSectionNames(LPSTR buf, WORD n, LPCSTR f);
WORD API GetProfileSectionNames(LPSTR buf, WORD n);
WORD API GetWindowsDirectory(LPSTR buf, WORD n);
WORD API GetSystemDirectory(LPSTR buf, WORD n);

#define START ((struct w32start FAR *)MKFP(wt[cur_task].hinst, W32E_START))

/* ---- Umsetzen ------------------------------------------------------------ */
static short co(DWORD v)                /* Koordinate, CW_USEDEFAULT      */
{
    long l = (long)v;
    if (v == 0x80000000UL)
        return (short)0x8000;
    return l > 32767 ? 32767 : l < -32767 ? -32767 : (short)l;
}
/* Text oder Nummer (MAKEINTRESOURCE) */
static LPCSTR str(DWORD off, char FAR *b, WORD n)
{
    if (off < 0x10000UL)
        return (LPCSTR)off;
    w32_str(ENV->dsel, off, b, n);
    return b;
}
static void rput(DWORD off, const RECT FAR *r)
{
    long l[4];
    l[0] = r->left; l[1] = r->top; l[2] = r->right; l[3] = r->bottom;
    PUT(off, l, 16);
}
static void rget(DWORD off, RECT FAR *r)
{
    long l[4];
    GET(off, l, 16);
    r->left = co(l[0]); r->top = co(l[1]); r->right = co(l[2]); r->bottom = co(l[3]);
}
struct msg32 { DWORD hwnd, msg, wp, lp, time; long x, y; };

#define WM_ACTIVATE_   0x0006
#define WM_NCCREATE_   0x0081
#define WM_CREATE_     0x0001
#define WM_COMMAND_    0x0111
#define WM_HSCROLL_    0x0114
#define WM_VSCROLL_    0x0115

/* Nachricht 16 -> 32 und zurueck: nur was die Win32-Fassung anders packt */
static void to32(WORD m, WORD wp, DWORD lp, DWORD FAR *w, DWORD FAR *l)
{
    *w = wp;
    *l = lp;
    switch (m) {
    case WM_COMMAND_:                   /* lp = Fenster, Meldung          */
    case WM_ACTIVATE_:                  /* lp = Fenster, verkleinert      */
        *w = MAKELONG(wp, HIWORD(lp));
        *l = LOWORD(lp);
        break;
    case WM_HSCROLL_: case WM_VSCROLL_: /* lp = Stelle, Fenster           */
        *w = MAKELONG(wp, LOWORD(lp));
        *l = HIWORD(lp);
        break;
    }
}
static void to16(WORD m, DWORD w, DWORD l, WORD FAR *wp, DWORD FAR *lp)
{
    *wp = LOWORD(w);
    *lp = l;
    switch (m) {
    case WM_COMMAND_: case WM_ACTIVATE_:
        *lp = MAKELONG(LOWORD(l), HIWORD(w));
        break;
    case WM_HSCROLL_: case WM_VSCROLL_:
        *lp = MAKELONG(HIWORD(w), LOWORD(l));
        break;
    }
}

/* CREATESTRUCT: 16 Bit (Win 3.1) und 32 Bit; vor der 32-Bit-Fassung steht
   im Umschlag der alte Zeiger, damit DefWindowProc ihn zurueckbekommt */
struct cs16 {
    DWORD param; WORD hinst, menu, parent; short cy, cx, y, x;
    DWORD style, name, cls, ex;
};
struct cs32 {
    DWORD old;
    DWORD param, hinst, menu, parent; long cy, cx, y, x;
    DWORD style, name, cls, ex;
};

/* von w32_wproc (w32thk.asm) */
long __far __pascal __loadds W32_WP(HWND h, WORD m, WORD wp, DWORD lp, DWORD proc)
{
    DWORD a[4];
    struct cs32 c;                      /* auf dem Stapel = im Umschlag   */
    a[0] = h;
    a[1] = m;
    to32(m, wp, lp, &a[2], &a[3]);
    if ((m == WM_CREATE_ || m == WM_NCCREATE_) && lp) {
        const struct cs16 FAR *s = (const struct cs16 FAR *)lp;
        c.old = lp;
        c.param = s->param; c.hinst = START->exe_base; c.menu = s->menu; c.parent = s->parent;
        c.cy = s->cy; c.cx = s->cx; c.y = s->y; c.x = s->x;
        c.style = s->style; c.name = c.cls = 0; c.ex = s->ex;
        a[3] = W32_ENV + OFFOF((void FAR *)&c.param);
    }
    return w32_call(proc, 4, a);
}

/* ---- KERNEL32: was am System haengt (der Rest in win32/) ----------------- */
static DWORD __far __cdecl k_GetTickCount(void) { return GetTickCount(); }
static DWORD __far __cdecl k_OutputDebugString(DWORD s)
{
    char b[256];
    OutputDebugString(str(s, b, sizeof(b)));
    return 0;
}
static DWORD __far __cdecl k_WinExec(DWORD cmd, DWORD show)
{
    char b[260];
    return WinExec(str(cmd, b, sizeof(b)), LOWORD(show));
}
/* andere Programme laufen lassen, bis die Zeit um ist */
static DWORD __far __cdecl k_Sleep(DWORD ms)
{
    DWORD t = GetTickCount();
    do {
        task_yield_to_main();
        if (ms > 55 && GetTickCount() - t < ms)
            DosSleep(1);
    } while (GetTickCount() - t < ms);
    return 0;
}
static DWORD __far __cdecl k_Beep(DWORD f, DWORD ms)
{
    (void)f; (void)ms;
    MessageBeep(0);
    return 1;
}
static DWORD __far __cdecl k_SetErrorMode(DWORD m) { return SetErrorMode(LOWORD(m)); }
static DWORD __far __cdecl k_GlobalAddAtom(DWORD s)
{
    char b[256];
    return GlobalAddAtom(str(s, b, sizeof(b)));
}
static DWORD __far __cdecl k_GlobalFindAtom(DWORD s)
{
    char b[256];
    return GlobalFindAtom(str(s, b, sizeof(b)));
}
static DWORD __far __cdecl k_GlobalDeleteAtom(DWORD a) { return GlobalDeleteAtom(LOWORD(a)); }
static DWORD __far __cdecl k_GlobalGetAtomName(DWORD a, DWORD p, DWORD n)
{
    char b[256];
    WORD r;
    if (n > sizeof(b))
        n = sizeof(b);
    if (!n || !(r = GlobalGetAtomName(LOWORD(a), b, (short)n)))
        return 0;
    PUT(p, b, r + 1);
    return r;
}
/* INI-Dateien: Datei 0 = WIN.INI. Ohne Schluessel kommt eine Liste mit 0
   zwischen den Namen, daher immer das ganze Ergebnis kopieren */
#define INI_MAX 2048
static DWORD __far __cdecl k_GetPrivateProfileString(DWORD sec, DWORD key, DWORD def, DWORD p,
                                                     DWORD n, DWORD f)
{
    char s[80], k[80], d[256], fn[160];
    char FAR *b;
    WORD bs;
    short r;
    if (!n)
        return 0;
    if (n > INI_MAX)
        n = INI_MAX;
    if (!(bs = seg_new((WORD)n + 2)))
        return 0;
    b = MKFP(bs, 0);
    fmemset(b, 0, (WORD)n + 2);
    d[0] = 0;
    if (def)
        str(def, d, sizeof(d));
    str(f, fn, sizeof(fn));
    if (!sec)
        r = f ? GetPrivateProfileSectionNames(b, (WORD)n, fn) : GetProfileSectionNames(b, (WORD)n);
    else if (f)
        r = GetPrivateProfileString(str(sec, s, sizeof(s)), str(key, k, sizeof(k)), d, b, (short)n, fn);
    else
        r = GetProfileString(str(sec, s, sizeof(s)), str(key, k, sizeof(k)), d, b, (short)n);
    PUT(p, b, (sec && key) || r + 2 > (short)n ? r + 1 : r + 2);
    seg_del(bs);
    return (WORD)r;
}
static DWORD __far __cdecl k_GetProfileString(DWORD sec, DWORD key, DWORD def, DWORD p, DWORD n)
{
    return k_GetPrivateProfileString(sec, key, def, p, n, 0);
}
/* Zahl wie Win16, aber 32 Bit */
static DWORD __far __cdecl k_GetPrivateProfileInt(DWORD sec, DWORD key, DWORD def, DWORD f)
{
    char s[80], k[80], b[32], fn[160];
    DWORD v = 0;
    WORD i = 0, neg;
    b[0] = 0;
    if (f)
        GetPrivateProfileString(str(sec, s, sizeof(s)), str(key, k, sizeof(k)), "", b, sizeof(b),
                                str(f, fn, sizeof(fn)));
    else
        GetProfileString(str(sec, s, sizeof(s)), str(key, k, sizeof(k)), "", b, sizeof(b));
    if (!b[0])
        return def;
    neg = b[0] == '-';
    for (i = neg; b[i] >= '0' && b[i] <= '9'; i++)
        v = (v << 3) + (v << 1) + (b[i] - '0');
    return neg ? 0 - v : v;
}
static DWORD __far __cdecl k_GetProfileInt(DWORD sec, DWORD key, DWORD def)
{
    return k_GetPrivateProfileInt(sec, key, def, 0);
}
static DWORD __far __cdecl k_WritePrivateProfileString(DWORD sec, DWORD key, DWORD v, DWORD f)
{
    char s[80], k[80], fn[160], b[512];
    LPCSTR a = str(sec, s, sizeof(s)), c = str(key, k, sizeof(k)), d = str(v, b, sizeof(b));
    return f ? WritePrivateProfileString(a, c, d, str(f, fn, sizeof(fn))) : WriteProfileString(a, c, d);
}
static DWORD __far __cdecl k_WriteProfileString(DWORD sec, DWORD key, DWORD v)
{
    return k_WritePrivateProfileString(sec, key, v, 0);
}
static DWORD __far __cdecl k_GetWindowsDirectory(DWORD p, DWORD n)
{
    char b[144];
    WORD r = GetWindowsDirectory(b, sizeof(b));
    if (r >= n)
        return r + 1;
    PUT(p, b, r + 1);
    return r;
}
static DWORD __far __cdecl k_GetSystemDirectory(DWORD p, DWORD n)
{
    char b[144];
    WORD r = GetSystemDirectory(b, sizeof(b));
    if (r >= n)
        return r + 1;
    PUT(p, b, r + 1);
    return r;
}

/* ---- USER32 -------------------------------------------------------------- */
static DWORD __far __cdecl u_RegisterClass(DWORD pwc)
{
    struct { DWORD style, proc; long cbc, cbw; DWORD hinst, icon, cur, bg, menu, name; } c;
    BYTE d[26];
    char nm[64], mn[64];
    struct w32env FAR *e = ENV;
    BYTE FAR *q;
    WORD o;
    if (e->ncls >= W32_CSEG / 16)
        return 0;
    GET(pwc, &c, sizeof(c));
    /* Stummel: push dword proc; jmp far w32_wproc */
    o = e->ncls * 16;
    q = MKFP(e->cs16, o);
    q[0] = 0x66; q[1] = 0x68;
    *(DWORD FAR *)(q + 2) = c.proc;
    q[6] = 0xEA;
    *(DWORD FAR *)(q + 7) = (DWORD)(void FAR *)w32_wproc;
    *(WORD FAR *)d = LOWORD(c.style);
    *(DWORD FAR *)(d + 2) = MAKELONG(o, e->cs16x);
    *(WORD FAR *)(d + 6) = (WORD)c.cbc;
    *(WORD FAR *)(d + 8) = (WORD)c.cbw;
    *(WORD FAR *)(d + 10) = wt[cur_task].hinst;
    *(WORD FAR *)(d + 12) = (WORD)c.icon;
    *(WORD FAR *)(d + 14) = (WORD)c.cur;
    *(WORD FAR *)(d + 16) = (WORD)c.bg;
    *(LPCSTR FAR *)(d + 18) = str(c.menu, mn, sizeof(mn));
    *(LPCSTR FAR *)(d + 22) = str(c.name, nm, sizeof(nm));
    if (!RegisterClass(d))
        return 0;
    e->ncls++;
    return 1;
}
static DWORD __far __cdecl u_CreateWindowEx(DWORD ex, DWORD cls, DWORD title, DWORD style,
    DWORD x, DWORD y, DWORD cx, DWORD cy, DWORD parent, DWORD menu, DWORD hinst, DWORD param)
{
    char cn[64], tn[128];
    LPCSTR c = str(cls, cn, sizeof(cn)), t = str(title, tn, sizeof(tn));
    (void)hinst;
    return CreateWindowEx(ex, c, t, style, co(x), co(y), co(cx), co(cy), LOWORD(parent),
                          LOWORD(menu), wt[cur_task].hinst, (void FAR *)param);
}
static DWORD __far __cdecl u_ShowWindow(DWORD h, DWORD c)
{
    /* nCmdShow kommt wie im Win16-Start vom Aufrufer (WinExec) */
    return ShowWindow(LOWORD(h), LOWORD(c) == 10 ? ENV->show : LOWORD(c));
}
static DWORD __far __cdecl u_UpdateWindow(DWORD h) { UpdateWindow(LOWORD(h)); return 1; }
static DWORD __far __cdecl u_DestroyWindow(DWORD h) { return DestroyWindow(LOWORD(h)); }
static DWORD __far __cdecl u_IsWindow(DWORD h) { return IsWindow(LOWORD(h)); }
static DWORD __far __cdecl u_GetMessage(DWORD pm, DWORD h, DWORD lo, DWORD hi)
{
    MSG m;
    struct msg32 q;
    BOOL r = GetMessage(&m, LOWORD(h), LOWORD(lo), LOWORD(hi));
    q.hwnd = m.hwnd;
    q.msg = m.message;
    to32(m.message, m.wParam, m.lParam, &q.wp, &q.lp);
    q.time = m.time;
    q.x = m.pt.x;
    q.y = m.pt.y;
    PUT(pm, &q, sizeof(q));
    return r;
}
static void mget(DWORD pm, MSG FAR *m)
{
    struct msg32 q;
    GET(pm, &q, sizeof(q));
    m->hwnd = LOWORD(q.hwnd);
    m->message = LOWORD(q.msg);
    to16(m->message, q.wp, q.lp, &m->wParam, &m->lParam);
    m->time = q.time;
    m->pt.x = (short)q.x;
    m->pt.y = (short)q.y;
}
static DWORD __far __cdecl u_TranslateMessage(DWORD pm)
{
    MSG m;
    mget(pm, &m);
    return TranslateMessage(&m);
}
static DWORD __far __cdecl u_DispatchMessage(DWORD pm)
{
    MSG m;
    mget(pm, &m);
    return DispatchMessage(&m);
}
static DWORD __far __cdecl u_DefWindowProc(DWORD h, DWORD m, DWORD w, DWORD l)
{
    WORD wp;
    DWORD lp;
    to16(LOWORD(m), w, l, &wp, &lp);
    if ((m == WM_CREATE_ || m == WM_NCCREATE_) && l >= W32_ENV)
        GET(l - 4, &lp, 4);
    return DefWindowProc(LOWORD(h), LOWORD(m), wp, lp);
}
static DWORD __far __cdecl u_SendMessage(DWORD h, DWORD m, DWORD w, DWORD l)
{
    WORD wp;
    DWORD lp;
    to16(LOWORD(m), w, l, &wp, &lp);
    return SendMessage(LOWORD(h), LOWORD(m), wp, lp);
}
static DWORD __far __cdecl u_PostMessage(DWORD h, DWORD m, DWORD w, DWORD l)
{
    WORD wp;
    DWORD lp;
    to16(LOWORD(m), w, l, &wp, &lp);
    return PostMessage(LOWORD(h), LOWORD(m), wp, lp);
}
static DWORD __far __cdecl u_PostQuitMessage(DWORD c) { PostQuitMessage(LOWORD(c)); return 0; }
struct ps16 { WORD hdc; WORD erase; RECT rc; WORD rest[10]; };
struct ps32 { DWORD hdc, erase; long l, t, r, b; DWORD restore, inc; BYTE rgb[32]; };
static DWORD __far __cdecl u_BeginPaint(DWORD h, DWORD pps)
{
    struct ps16 p;
    struct ps32 q;
    HDC dc;
    fmemset(&q, 0, sizeof(q));
    fmemset(&p, 0, sizeof(p));
    dc = BeginPaint(LOWORD(h), &p);
    q.hdc = dc;
    q.erase = p.erase;
    q.l = p.rc.left; q.t = p.rc.top; q.r = p.rc.right; q.b = p.rc.bottom;
    PUT(pps, &q, sizeof(q));
    return dc;
}
static DWORD __far __cdecl u_EndPaint(DWORD h, DWORD pps)
{
    struct ps16 p;
    struct ps32 q;
    GET(pps, &q, sizeof(q));
    fmemset(&p, 0, sizeof(p));
    p.hdc = LOWORD(q.hdc);
    p.erase = LOWORD(q.erase);
    p.rc.left = (short)q.l; p.rc.top = (short)q.t;
    p.rc.right = (short)q.r; p.rc.bottom = (short)q.b;
    return EndPaint(LOWORD(h), &p);
}
static DWORD __far __cdecl u_FindWindow(DWORD cls, DWORD title)
{
    char c[64], t[128];
    return FindWindow(str(cls, c, sizeof(c)), str(title, t, sizeof(t)));
}
static DWORD __far __cdecl u_GetDC(DWORD h) { return GetDC(LOWORD(h)); }
static DWORD __far __cdecl u_ReleaseDC(DWORD h, DWORD dc) { return ReleaseDC(LOWORD(h), LOWORD(dc)); }
static DWORD __far __cdecl u_GetClientRect(DWORD h, DWORD pr)
{
    RECT r;
    GetClientRect(LOWORD(h), &r);
    rput(pr, &r);
    return 1;
}
static DWORD __far __cdecl u_InvalidateRect(DWORD h, DWORD pr, DWORD erase)
{
    RECT r;
    if (pr)
        rget(pr, &r);
    InvalidateRect(LOWORD(h), pr ? &r : (RECT FAR *)0, erase != 0);
    return 1;
}
static DWORD __far __cdecl u_FillRect(DWORD dc, DWORD pr, DWORD b)
{
    RECT r;
    rget(pr, &r);
    return FillRect(LOWORD(dc), &r, LOWORD(b));
}
static DWORD __far __cdecl u_MessageBox(DWORD h, DWORD text, DWORD cap, DWORD type)
{
    char t[512], c[128];
    str(text, t, sizeof(t));
    return MessageBox(LOWORD(h), t, str(cap, c, sizeof(c)), LOWORD(type));
}
static DWORD __far __cdecl u_SetWindowText(DWORD h, DWORD s)
{
    char t[256];
    return SetWindowText(LOWORD(h), str(s, t, sizeof(t)));
}
static DWORD __far __cdecl u_LoadCursor(DWORD hi, DWORD id)
{
    char t[64];
    return LoadCursor(hi ? wt[cur_task].hinst : 0, str(id, t, sizeof(t)));
}
static DWORD __far __cdecl u_LoadIcon(DWORD hi, DWORD id)
{
    char t[64];
    return LoadIcon(hi ? wt[cur_task].hinst : 0, str(id, t, sizeof(t)));
}

/* CharUpper/CharLower: Text an Ort und Stelle oder ein Zeichen */
static DWORD conv(DWORD p, BOOL up)
{
    char b[65];
    WORD n;
    DWORD o = p;
    if (p < 0x10000UL)
        return (DWORD)(up ? AnsiUpper((LPSTR)p) : AnsiLower((LPSTR)p)) & 0xFF;
    do {
        n = w32_str(ENV->dsel, o, b, sizeof(b));
        up ? AnsiUpper(b) : AnsiLower(b);
        PUT(o, b, n);
        o += n;
    } while (n == sizeof(b) - 1);
    return p;
}
static DWORD __far __cdecl u_CharUpper(DWORD p) { return conv(p, 1); }
static DWORD __far __cdecl u_CharLower(DWORD p) { return conv(p, 0); }
static DWORD __far __cdecl u_CharNext(DWORD p)
{
    char c;
    GET(p, &c, 1);
    return c ? p + 1 : p;
}
static DWORD __far __cdecl u_CharPrev(DWORD a, DWORD p) { return p > a ? p - 1 : a; }

/* ---- GDI32 --------------------------------------------------------------- */
static DWORD __far __cdecl g_TextOut(DWORD dc, DWORD x, DWORD y, DWORD s, DWORD n)
{
    char t[512];
    if (n > sizeof(t))
        n = sizeof(t);
    GET(s, t, (WORD)n);
    return TextOut(LOWORD(dc), co(x), co(y), t, (short)n);
}
static DWORD __far __cdecl g_Rectangle(DWORD dc, DWORD l, DWORD t, DWORD r, DWORD b)
{
    return Rectangle(LOWORD(dc), co(l), co(t), co(r), co(b));
}
static DWORD __far __cdecl g_GetStockObject(DWORD i) { return GetStockObject(LOWORD(i)); }
static DWORD __far __cdecl g_SelectObject(DWORD dc, DWORD o) { return SelectObject(LOWORD(dc), LOWORD(o)); }
static DWORD __far __cdecl g_DeleteObject(DWORD o) { return DeleteObject(LOWORD(o)); }
static DWORD __far __cdecl g_CreateSolidBrush(DWORD c) { return CreateSolidBrush(c); }

/* ---- Tabelle: Name, Funktion, Zahl der Argumente (tools/w32cov.py) ------- */
#define D(dll) { dll, 0, 0 }
#define F(name, fn, n) { name, (W32FN)fn, n }
static const struct w32imp __far w32_tab[] = {
    D("KERNEL32"),
    F("GetTickCount", k_GetTickCount, 0),
    F("OutputDebugStringA", k_OutputDebugString, 1),
    F("WinExec", k_WinExec, 2),
    F("Sleep", k_Sleep, 1),
    F("Beep", k_Beep, 2),
    F("SetErrorMode", k_SetErrorMode, 1),
    F("GlobalAddAtomA", k_GlobalAddAtom, 1),
    F("GlobalFindAtomA", k_GlobalFindAtom, 1),
    F("GlobalDeleteAtom", k_GlobalDeleteAtom, 1),
    F("GlobalGetAtomNameA", k_GlobalGetAtomName, 3),
    F("GetProfileStringA", k_GetProfileString, 5),
    F("GetProfileIntA", k_GetProfileInt, 3),
    F("WriteProfileStringA", k_WriteProfileString, 3),
    F("GetPrivateProfileStringA", k_GetPrivateProfileString, 6),
    F("GetPrivateProfileIntA", k_GetPrivateProfileInt, 4),
    F("WritePrivateProfileStringA", k_WritePrivateProfileString, 4),
    F("GetWindowsDirectoryA", k_GetWindowsDirectory, 2),
    F("GetSystemDirectoryA", k_GetSystemDirectory, 2),
    D("USER32"),
    F("FindWindowA", u_FindWindow, 2),
    F("RegisterClassA", u_RegisterClass, 1),
    F("CreateWindowExA", u_CreateWindowEx, 12),
    F("ShowWindow", u_ShowWindow, 2),
    F("UpdateWindow", u_UpdateWindow, 1),
    F("DestroyWindow", u_DestroyWindow, 1),
    F("IsWindow", u_IsWindow, 1),
    F("GetMessageA", u_GetMessage, 4),
    F("TranslateMessage", u_TranslateMessage, 1),
    F("DispatchMessageA", u_DispatchMessage, 1),
    F("DefWindowProcA", u_DefWindowProc, 4),
    F("SendMessageA", u_SendMessage, 4),
    F("PostMessageA", u_PostMessage, 4),
    F("PostQuitMessage", u_PostQuitMessage, 1),
    F("BeginPaint", u_BeginPaint, 2),
    F("EndPaint", u_EndPaint, 2),
    F("GetDC", u_GetDC, 1),
    F("ReleaseDC", u_ReleaseDC, 2),
    F("GetClientRect", u_GetClientRect, 2),
    F("InvalidateRect", u_InvalidateRect, 3),
    F("FillRect", u_FillRect, 3),
    F("MessageBoxA", u_MessageBox, 4),
    F("SetWindowTextA", u_SetWindowText, 2),
    F("LoadCursorA", u_LoadCursor, 2),
    F("LoadIconA", u_LoadIcon, 2),
    F("CharUpperA", u_CharUpper, 1),
    F("CharLowerA", u_CharLower, 1),
    F("CharNextA", u_CharNext, 1),
    F("CharPrevA", u_CharPrev, 2),
    D("GDI32"),
    F("TextOutA", g_TextOut, 5),
    F("Rectangle", g_Rectangle, 5),
    F("GetStockObject", g_GetStockObject, 1),
    F("SelectObject", g_SelectObject, 2),
    F("DeleteObject", g_DeleteObject, 1),
    F("CreateSolidBrush", g_CreateSolidBrush, 1),
    { 0, 0, 0 }
};

int w32_find(LPCSTR dll, LPCSTR name, struct w32imp FAR *out)
{
    const struct w32imp __far *t = w32_tab;
    for (; t->name; t++)
        if (!t->fn && !fstricmp(t->name, dll)) {
            if (!name[0])
                return 1;
            while ((++t)->fn)
                if (!fstrcmp(t->name, name)) {
                    *out = *t;
                    return 1;
                }
            return 0;
        }
    return 2;
}
