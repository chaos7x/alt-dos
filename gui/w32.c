/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - 32-Bit-Programme (PE) unter der Win16-Oberflaeche, wie
 * Win32s. Probe W0: kleiner PE-Lader und die Funktionen, die
 * tests/win32/w32test.c braucht. Uebergaenge in gui/w32thk.asm.
 *
 * Jedes Programm hat ein eigenes Fenster im Programmbereich des Kernels
 * (SEG_W32WIN): flach, mit begrenztem Selektor, das EXE liegt an seiner
 * Wunschadresse. Der letzte 64-KB-Platz ist der Umschlag (w32thk.asm):
 * Kopf, TEB, 16-Bit-Stapel. Er dient zugleich als hInstance (DS) der Task.
 *
 * Modell large mit -zc -zt0 (GXFLAGS): nichts in DGROUP. Zeiger des
 * Programms sind Offsets im Fenster und werden nur kopiert (w32_cpy).
 */
#include "gui.h"

#define W32_SLOTS 1024                  /* Fenster: 64 MB                 */
#define W32_ENV   ((DWORD)(W32_SLOTS - 1) << 16)
#define W32_NIMP  256                   /* verschiedene Funktionen        */
#define W32_TEB   0x500                 /* im Umschlag                    */
#define W32_CSEG  (24 * 16)             /* Stummel der Fensterprozeduren  */

/* Kopf des Umschlags, Lage auch in w32thk.asm. 0-15 bleibt leer wie der
   Anfang eines Win16-Datensegments (Halde: ds:6) */
struct w32env {
    BYTE  null[16];
    WORD  sp, dsel, csel, fsel;
    DWORD esp;
    WORD  gds, cs16;                    /* cs16: Stummel, Daten           */
    DWORD eret;
    WORD  cs16x, ncls;                  /* ... als Code, Anzahl           */
    DWORD base, entry;
    WORD  nimp, show;
    char  cmd[128];
};
typedef DWORD (__far __cdecl *W32FN)();

void __cdecl __far w32_entry(void);
void __cdecl __far w32_ret(void);
void __cdecl __far w32_wproc(void);
long __cdecl __far w32_call(DWORD proc, WORD n, const DWORD FAR *arg);
void __cdecl __far w32_cpy(WORD sel, DWORD off, void FAR *p, WORD n, WORD out);
WORD __cdecl __far w32_str(WORD sel, DWORD off, void FAR *p, WORD max);

void full_path(LPCSTR n, LPSTR out, WORD max);
void task_exit(int t, WORD code);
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

#define ENV ((struct w32env FAR *)MKFP(wt[cur_task].hinst, 0))
#define GET(off, p, n) w32_cpy(ENV->dsel, off, p, n, 0)
#define PUT(off, p, n) w32_cpy(ENV->dsel, off, (void FAR *)(p), n, 1)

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
        c.param = s->param; c.hinst = ENV->base; c.menu = s->menu; c.parent = s->parent;
        c.cy = s->cy; c.cx = s->cx; c.y = s->y; c.x = s->x;
        c.style = s->style; c.name = c.cls = 0; c.ex = s->ex;
        a[3] = W32_ENV + OFFOF((void FAR *)&c.param);
    }
    return w32_call(proc, 4, a);
}

/* ---- KERNEL32 ------------------------------------------------------------ */
static DWORD __far __cdecl k_missing(void)
{
    glogfn("W32: fehlende Funktion gerufen, Task ", cur_task);
    return 0;
}
static DWORD __far __cdecl k_ExitProcess(DWORD rc)
{
    task_exit(cur_task, LOWORD(rc));
    return 0;
}
static DWORD __far __cdecl k_GetModuleHandle(DWORD nm) { return nm ? 0 : ENV->base; }
static DWORD __far __cdecl k_GetTickCount(void) { return GetTickCount(); }
static DWORD __far __cdecl k_GetCommandLine(void)
{
    return W32_ENV + OFFOF((void FAR *)ENV->cmd);
}
static DWORD __far __cdecl k_OutputDebugString(DWORD s)
{
    char b[128];
    OutputDebugString(str(s, b, sizeof(b)));
    return 0;
}

static DWORD __far __cdecl k_WinExec(DWORD cmd, DWORD show)
{
    char b[260];
    return WinExec(str(cmd, b, sizeof(b)), LOWORD(show));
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

/* ---- Tabelle: Name, Funktion, Zahl der Argumente ------------------------- */
struct w32imp { const char __far *name; W32FN fn; WORD n; };
#define F(name, fn, n) { name, (W32FN)fn, n }
static const struct w32imp __far w32_tab[] = {
    F("ExitProcess", k_ExitProcess, 1),
    F("GetModuleHandleA", k_GetModuleHandle, 1),
    F("GetTickCount", k_GetTickCount, 0),
    F("GetCommandLineA", k_GetCommandLine, 0),
    F("OutputDebugStringA", k_OutputDebugString, 1),
    F("WinExec", k_WinExec, 2),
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
    F("TextOutA", g_TextOut, 5),
    F("Rectangle", g_Rectangle, 5),
    F("GetStockObject", g_GetStockObject, 1),
    F("SelectObject", g_SelectObject, 2),
    F("DeleteObject", g_DeleteObject, 1),
    F("CreateSolidBrush", g_CreateSolidBrush, 1),
    F(0, k_missing, 0)
};

/* ---- Lader --------------------------------------------------------------- */
#define LB_SIZE 0x2000                  /* Lesepuffer                     */
struct pehdr {                          /* ab "PE", bis zu den Verzeichn. */
    DWORD sig;
    WORD  mach, nsec;
    DWORD time, symp, nsym;
    WORD  opt, chars;
    WORD  magic, lver;
    DWORD csize, dsize, bsize, entry, cbase, dbase;
    DWORD base, salign, falign;
    WORD  osma, osmi, uma, umi, ssma, ssmi;
    DWORD res, image, hdrs, sum;
    WORD  sub, dllch;
    DWORD stk, stkc, heap, heapc, flags, ndir;
    DWORD dir[32];                      /* RVA, Laenge                    */
};
struct pesec { char name[8]; DWORD vsize, rva, rsize, fpos, x[3], flags; };
struct ldbuf {
    char  path[260];
    DWORD pos;
    struct pehdr h;
    struct pesec s;
    struct fapi_w32mem m;
    struct fapi_segdesc d;
    char  name[64];
    BYTE  data[LB_SIZE];
};

static int rdat(WORD bs, WORD fh, DWORD pos, void FAR *p, WORD n)
{
    struct ldbuf FAR *b = MKFP(bs, 0);
    b->pos = pos;
    if (NK_FAILED(fapi_sel(NK_SEEK, bs, fh, OFFOF(&b->pos), 0)))
        return 0;
    return fapi_sel(NK_READ, bs, fh, OFFOF(p), n) == n;
}
static int commit(WORD bs, WORD dsel, DWORD off, DWORD len)
{
    struct ldbuf FAR *b = MKFP(bs, 0);
    b->m.off = off;
    b->m.len = len;
    return !NK_FAILED(fapi_sel(NK_SEGCTL, bs, SEG_W32MEM, dsel, OFFOF(&b->m)));
}
static DWORD rd4(WORD sel, DWORD off)
{
    DWORD v;
    w32_cpy(sel, off, &v, 4, 0);
    return v;
}
static void wr4(WORD sel, DWORD off, DWORD v) { w32_cpy(sel, off, &v, 4, 1); }

/* Importe aufloesen: je Funktion ein Stummel im Fenster ab stub */
static int imports(WORD bs, struct w32env FAR *e, WORD env, DWORD rva, DWORD stub)
{
    struct ldbuf FAR *b = MKFP(bs, 0);
    DWORD base = e->base, d, iat, t, v;
    W32FN FAR *tab = MKFP(env, 0x100);
    BYTE c[16];
    WORD i, n;
    int miss = 0;
    if (!rva)
        return 0;
    for (d = base + rva; rd4(e->dsel, d + 12); d += 20) {
        iat = base + rd4(e->dsel, d + 16);
        t = rd4(e->dsel, d);
        t = t ? base + t : iat;
        for (; (v = rd4(e->dsel, t)) != 0; t += 4, iat += 4) {
            if (v & 0x80000000UL)
                b->name[0] = 0;         /* nach Nummer: Probe kann es nicht */
            else
                w32_str(e->dsel, base + v + 2, b->name, sizeof(b->name));
            for (i = 0; w32_tab[i].name && fstrcmp(w32_tab[i].name, b->name); i++)
                ;
            if (!w32_tab[i].name) {
                glogfs("W32: fehlt: ", b->name);
                miss = 1;
            }
            if ((n = e->nimp) >= W32_NIMP)
                return -1;
            e->nimp++;
            tab[n] = w32_tab[i].fn;
            c[0] = 0xB8;                /* mov eax, imm32                 */
            *(WORD FAR *)(c + 1) = n | w32_tab[i].n << 10;
            *(WORD FAR *)(c + 3) = env;
            c[5] = 0x9A;                /* call far sel:off32             */
            *(WORD FAR *)(c + 6) = OFFOF((void FAR *)w32_entry);
            *(WORD FAR *)(c + 8) = 0;
            *(WORD FAR *)(c + 10) = SELOF((void FAR *)w32_entry);
            c[12] = 0xC2;               /* ret n                          */
            *(WORD FAR *)(c + 13) = w32_tab[i].n * 4;
            c[15] = 0xCC;
            v = stub + (DWORD)n * 16;
            w32_cpy(e->dsel, v, c, 16, 1);
            wr4(e->dsel, iat, v);
        }
    }
    return miss ? -1 : 0;
}

/* erster Lauf der Task: DS = GUI, Stapel = Umschlag */
static void __far w32_main(void)
{
    k_ExitProcess(w32_call(ENV->entry, 0, (DWORD FAR *)0));
}

/* Programm laden und als Task t (frei, belegt der Aufrufer) vorbereiten.
   -> 0 fertig, 1 kein PE, 2 Fehler */
int w32_load(int t, LPCSTR path, LPCSTR args, WORD show)
{
    WORD bs, fh, env = 0, dsel, i, k;
    int m, rc = 1;
    struct ldbuf FAR *b;
    struct w32env FAR *e;
    WORD FAR *st;
    DWORD pe, o, n, stk, top;
    BYTE c[16];
    struct w16mod FAR *w;
    if (!(bs = seg_new(sizeof(struct ldbuf))))
        return 2;
    b = MKFP(bs, 0);
    fstrncpy(b->path, path, sizeof(b->path));
    fh = fapi_sel(NK_OPEN, bs, OFFOF(b->path), 0, 0);
    if (NK_FAILED(fh)) {
        seg_del(bs);
        return 1;
    }
    if (!rdat(bs, fh, 0, b->data, 64) || b->data[0] != 'M' || b->data[1] != 'Z' ||
        !(pe = *(DWORD FAR *)(b->data + 60)) || !rdat(bs, fh, pe, &b->h, sizeof(b->h)) ||
        b->h.sig != 0x4550)
        goto out;
    rc = 2;
    if (b->h.mach != 0x14C || b->h.magic != 0x10B || (b->h.chars & 0x2000) ||
        b->h.nsec > 40 || b->h.base < 0x10000UL || (b->h.base & 0xFFF) ||
        b->h.image > W32_ENV || b->h.base > W32_ENV - b->h.image) {
        glogfs("W32: nicht ladbar: ", path);
        goto out;
    }
    for (m = 0; m < NMOD && wm[m].used; m++)
        ;
    if (m == NMOD)
        goto out;
    dsel = fapi_call(NK_SEGCTL, SEG_W32WIN, W32_SLOTS, 0);
    if (NK_FAILED(dsel)) {
        glogfs("W32: kein Fenster: ", path);
        goto out;
    }
    env = dsel + 16;
    e = MKFP(env, 0);
    fmemset(e, 0, 0x600);
    e->csel = dsel;
    e->dsel = dsel += 8;
    e->gds = gui_ds;
    e->base = b->h.base;
    e->entry = b->h.base + b->h.entry;
    e->show = show;
    /* Kopf und Abschnitte: Luecken zwischen ihnen bleiben unbelegt */
    n = b->h.hdrs > LB_SIZE ? LB_SIZE : b->h.hdrs;
    if (!commit(bs, dsel, e->base, n) || !rdat(bs, fh, 0, b->data, (WORD)n))
        goto fail;
    w32_cpy(dsel, e->base, b->data, (WORD)n, 1);
    for (i = 0; i < b->h.nsec; i++) {
        if (!rdat(bs, fh, pe + 24 + b->h.opt + (DWORD)i * 40, &b->s, 40))
            goto fail;
        n = b->s.vsize ? b->s.vsize : b->s.rsize;
        if (!n)
            continue;
        if (b->s.rva > b->h.image || n > b->h.image - b->s.rva ||
            !commit(bs, dsel, e->base + b->s.rva, n))
            goto fail;
        if (b->s.rsize < n)
            n = b->s.rsize;
        if (!b->s.fpos)
            n = 0;
        for (o = 0; o < n; o += k) {
            k = n - o > LB_SIZE ? LB_SIZE : (WORD)(n - o);
            if (!rdat(bs, fh, b->s.fpos + o, b->data, k))
                goto fail;
            w32_cpy(dsel, e->base + b->s.rva + o, b->data, k, 1);
        }
    }
    /* unter dem Umschlag: Stummel (4 KB) und Stapel, dazwischen frei */
    top = W32_ENV - 0x2000;
    stk = b->h.stk > 0x100000UL ? 0x100000UL : (b->h.stk + 0xFFF) & ~0xFFFUL;
    if (stk < 0x4000)
        stk = 0x4000;
    if (e->base + b->h.image > top - 0x1000 - stk ||
        !commit(bs, dsel, top, 0x2000) || !commit(bs, dsel, top - 0x1000 - stk, stk))
        goto fail;
    e->esp = top - 0x1000 - 16;
    e->eret = top + 0x1000;
    c[0] = 0xB9;                        /* mov ecx, Umschlag              */
    *(WORD FAR *)(c + 1) = env;
    *(WORD FAR *)(c + 3) = 0;
    c[5] = 0xEA;                        /* jmp far w32_ret                */
    *(WORD FAR *)(c + 6) = OFFOF((void FAR *)w32_ret);
    *(WORD FAR *)(c + 8) = 0;
    *(WORD FAR *)(c + 10) = SELOF((void FAR *)w32_ret);
    w32_cpy(dsel, e->eret, c, 12, 1);
    if (imports(bs, e, env, b->h.dir[2], top))
        goto fail;
    /* TEB: eigener Selektor, nur Ausnahmekette und Selbstzeiger */
    e->fsel = fapi_call(NK_SEGCTL, SEG_ALIAS, env, 0);
    if (NK_FAILED(e->fsel)) {
        e->fsel = 0;
        goto fail;
    }
    if (NK_FAILED(fapi_sel(NK_SEGCTL, bs, SEG_GETDESC, e->fsel, OFFOF(&b->d))))
        goto fail;
    b->d.base += W32_TEB;
    b->d.limit = 0xFF;
    if (NK_FAILED(fapi_sel(NK_SEGCTL, bs, SEG_SETDESC, e->fsel, OFFOF(&b->d))))
        goto fail;
    *(DWORD FAR *)MKFP(env, W32_TEB) = 0xFFFFFFFFUL;
    *(DWORD FAR *)MKFP(env, W32_TEB + 4) = e->esp + 16;
    *(DWORD FAR *)MKFP(env, W32_TEB + 8) = e->esp + 16 - stk;
    *(DWORD FAR *)MKFP(env, W32_TEB + 0x18) = W32_ENV + W32_TEB;
    /* Stummel der Fensterprozeduren: 16-Bit-Code, damit call_proc und
       call16 sie wie jede Win16-Prozedur rufen */
    if (!(e->cs16 = seg_new(W32_CSEG)))
        goto fail;
    e->cs16x = fapi_call(NK_SEGCTL, SEG_ALIAS, e->cs16, 1);
    if (NK_FAILED(e->cs16x)) {
        e->cs16x = 0;
        goto fail;
    }
    /* Modul ohne Segmente: Name und Pfad */
    w = &wm[m];
    fmemset(w, 0, sizeof(*w));
    w->used = w->refs = 1;
    full_path(path, w->path, sizeof(w->path));
    for (i = k = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == ':')
            k = i + 1;
    for (i = 0; i < 8 && path[k + i] && path[k + i] != '.'; i++)
        w->name[i] = path[k + i];
    fstrncpy(e->cmd, w->name, 9);
    i = fstrlen(e->cmd);
    if (args[0]) {
        e->cmd[i++] = ' ';
        fstrncpy(e->cmd + i, args, sizeof(e->cmd) - i);
    }
    /* erster Einsprung ueber tsw: DS, DI, SI, BP, dann RETF */
    st = MKFP(env, 0xFFE0);
    st[0] = gui_ds;
    st[1] = st[2] = st[3] = 0;
    st[4] = OFFOF((void FAR *)w32_main);
    st[5] = SELOF((void FAR *)w32_main);
    wt[t].used = 1;
    wt[t].poll = GetTickCount();
    wt[t].hinst = wt[t].ss = env;
    wt[t].sp = 0xFFE0;
    wt[t].hmod = m + 1;
    fstrncpy(wt[t].name, w->name, 9);
    wt[t].s_wp = show;
    wt[t].state = WT_RUN;
    rc = 0;
    goto out;
fail:
    glogfs("W32: Laden gescheitert: ", path);
    if (e->cs16)
        seg_del(e->cs16);
    if (e->fsel)
        seg_del(e->fsel);
    seg_del(e->csel);
    dsel = e->dsel;
    seg_del(env);
    seg_del(dsel);
out:
    DosClose(fh);
    seg_del(bs);
    return rc;
}

static int w32_task(int t)
{
    WORD m = wt[t].hmod;
    return m && !wm[m - 1].nseg && !wm[m - 1].seg_sel;
}

/* ist ss der flache Stapel der Task t? (gui_xcpt) */
int w32_flat(int t, WORD ss)
{
    return w32_task(t) && ((struct w32env FAR *)MKFP(wt[t].hinst, 0))->dsel == ss;
}

/* Task t (hinst = Umschlag) aufraeumen; nicht auf ihrem Stapel rufen */
void w32_end(int t)
{
    WORD env = wt[t].hinst, dsel;
    struct w32env FAR *e = MKFP(env, 0);
    if (!w32_task(t))
        return;
    seg_del(e->cs16x);
    seg_del(e->cs16);
    seg_del(e->fsel);
    seg_del(e->csel);
    dsel = e->dsel;
    seg_del(env);
    seg_del(dsel);                      /* gibt das Fenster frei          */
}
