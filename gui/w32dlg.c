/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - COMDLG32 (Dateien, Farbe, Schrift, Drucken; eigene Vorlagen
 * und Haken nur im Dateidialog mit OFN_EXPLORER) und ADVAPI32 (Registrierung).
 */
#include "w32.h"

BOOL  API GetOpenFileName(BYTE FAR *o);
BOOL  API GetSaveFileName(BYTE FAR *o);
BOOL  API ChooseColor(BYTE FAR *p);
BOOL  API ChooseFont(BYTE FAR *p);
short API Escape(HDC h, short e, short n, LPCSTR in, LPVOID out);
short API MulDiv(short a, short b, short c);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);
BOOL  API DeleteDC(HDC h);
BOOL  API PrintDlg(BYTE FAR *p);
BOOL  API IsWindow(HWND h);
HWND  API FindText(BYTE FAR *f);
HWND  API ReplaceText(BYTE FAR *f);
void  fr_set32(DWORD (*out)(void));
void  fd_set32(DWORD (*fn)(HWND d, WORD ev, WORD wp, DWORD lp));
HWND  API CreateDialogParam(WORD hinst, LPCSTR name, HWND owner, DWORD proc, DWORD param);
HWND  API CreateDialogIndirectParam(WORD hinst, LPCSTR tpl, HWND owner, DWORD proc, DWORD param);
HWND  API GetDlgItem(HWND d, short id);
HWND  API GetWindow(HWND h, WORD c);
short API GetDlgItemText(HWND d, short id, LPSTR b, short n);
BOOL  API SetDlgItemText(HWND d, short id, LPCSTR s);
void  API GetWindowRect(HWND h, RECT FAR *r);
void  API GetClientRect(HWND h, RECT FAR *r);
BOOL  API MoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rep);
BOOL  API ShowWindow(HWND h, short cmd);
WORD  API RegisterWindowMessage(LPCSTR s);
DWORD API CommDlgExtendedError(void);
short API GetFileTitle(LPCSTR path, LPSTR buf, WORD n);
LONG  API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n);
LONG  API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
LONG  API RegEnumKey(DWORD key, DWORD i, LPSTR buf, DWORD n);
LONG  API RegOpenKey(DWORD key, LPCSTR sub, DWORD FAR *out);
LONG  API RegCreateKey(DWORD key, LPCSTR sub, DWORD FAR *out);
LONG  API RegCloseKey(DWORD key);
LONG  API RegQueryValueEx(DWORD key, LPCSTR name, DWORD FAR *res, DWORD FAR *type,
                          BYTE FAR *data, DWORD FAR *len);
LONG  API RegSetValueEx(DWORD key, LPCSTR name, DWORD res, DWORD type, const BYTE FAR *data, DWORD len);
LONG  API RegEnumValue(DWORD key, DWORD idx, LPSTR name, DWORD FAR *nlen, DWORD FAR *res,
                       DWORD FAR *type, BYTE FAR *data, DWORD FAR *dlen);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
DWORD API GlobalSize(WORD h);

/* ---- COMDLG32 ---------------------------------------------------------------- */
struct ofn32 {
    DWORD size, owner, inst, filter, cust, ncust, ifilter, file, nfile, title, ntitle, dir, cap, flags;
    WORD  ofile, oext;
    DWORD defext, data, hook, tmpl;
};
struct ofn16 {
    DWORD size; WORD owner, inst; LPCSTR filter; LPSTR cust; DWORD ncust, ifilter; LPSTR file;
    DWORD nfile; LPSTR title; DWORD ntitle; LPCSTR dir, cap; DWORD flags; WORD ofile, oext;
    LPCSTR defext; DWORD data, hook; LPCSTR tmpl;
};
struct ofnbuf {
    struct ofn32 a;
    struct ofn16 b;
    char filter[1024], cust[256], title[260], dir[260], cap[80], ext[16], file[1];
};
/* Liste von Texten, Ende ist ein leerer */
static void list(DWORD off, char FAR *b, WORD n)
{
    WORD o = 0, k;
    do {
        k = w32_str(ENV->dsel, off + o, b + o, n - 1 - o);
        o += k + 1;
    } while (k && o < n - 2);
    b[o < n ? o : n - 1] = 0;
}
/* Ergebnis des Dialogs in die OPENFILENAME des Programms */
static void fd_back(DWORD p, struct ofnbuf FAR *f)
{
    WORD k = 0, nf = (WORD)f->b.nfile;
    while (k < nf - 1 && (f->file[k] || f->file[k + 1]))
        k++;
    PUT(f->a.file, f->file, k + 2 < nf ? k + 2 : nf);
    if (f->a.title && f->b.ntitle)
        PUT(f->a.title, f->title, fstrlen(f->title) + 1);
    f->a.ifilter = f->b.ifilter;
    f->a.flags = (f->a.flags & ~0x401UL) | (f->b.flags & 0x401);
    f->a.ofile = f->b.ofile;
    f->a.oext = f->b.oext;
    PUT(p, &f->a, sizeof(f->a));
}
/* OFN_EXPLORER mit Haken oder Vorlage: ein Kinddialog unter unseren Feldern,
   der Haken ist seine Prozedur und bekommt WM_NOTIFY mit CDN_*; an unseren
   Dialog schickt er CDM_*. stc32 (45Fh) in der Vorlage steht fuer unsere
   Felder, was darunter liegt, rueckt nach oben */
static struct { DWORD p, nm; struct ofnbuf FAR *f; HWND child; } fx;
static short fx_low(HWND c, short dy)   /* Unterkante; dy: unterhalb stc32 schieben */
{
    HWND h, st = GetDlgItem(c, 0x45F);
    RECT o, r, q;
    short cap, low = 0, lim = 0;
    GetWindowRect(c, &o);
    GetClientRect(c, &r);
    cap = (o.bottom - o.top) - r.bottom;
    if (st) {
        GetWindowRect(st, &q);
        lim = q.bottom - o.top;
        dy = q.bottom - q.top;
        ShowWindow(st, 0);
    }
    for (h = GetWindow(c, 5); h; h = GetWindow(h, 2)) {
        if (h == st)
            continue;
        GetWindowRect(h, &q);
        if (st && q.top - o.top >= lim - 2) {
            MoveWindow(h, q.left - o.left, q.top - o.top - cap - dy, q.right - q.left, q.bottom - q.top, 0);
            GetWindowRect(h, &q);
        }
        if (q.bottom - o.top > low)
            low = q.bottom - o.top;
    }
    return st ? low + 4 : o.bottom - o.top;
}
static void fx_open(HWND d)
{
    struct w32env FAR *e = ENV;
    struct ofnbuf FAR *f = fx.f;
    DWORD base = e->rbase, proc = (f->a.flags & 0x20) ? w32_mkproc(f->a.hook, P_WND) : 0;
    static BYTE __far leer[18] = { 0, 4, 0, 0x50 };     /* WS_CHILD, sichtbar, DS_CONTROL */
    char nm[64];
    RECT w, c, k;
    WORD s;
    short h;
    e->rbase = f->a.inst;
    if (f->a.flags & 0x40)              /* OFN_ENABLETEMPLATE             */
        fx.child = CreateDialogParam(wt[cur_task].hinst, w32_text(f->a.tmpl, nm, sizeof(nm)), d, proc, fx.p);
    else if (f->a.flags & 0x80) {       /* ..HANDLE: Vorlage im Speicher  */
        if ((s = w32_dlg16(w32_glock(f->a.inst))) != 0) {
            fx.child = CreateDialogIndirectParam(wt[cur_task].hinst, MKFP(s, 0), d, proc, fx.p);
            seg_del(s);
        }
        w32_gunlock(f->a.inst);
    } else
        fx.child = CreateDialogIndirectParam(wt[cur_task].hinst, (LPCSTR)leer, d, proc, fx.p);
    e->rbase = base;
    if (!fx.child)
        return;
    GetWindowRect(d, &w);
    GetClientRect(d, &c);
    GetWindowRect(fx.child, &k);
    h = (f->a.flags & 0xC0) ? fx_low(fx.child, 0) : 0;
    if ((k.right -= k.left) < c.right)
        k.right = c.right;
    w.right += k.right - c.right;
    MoveWindow(d, w.left, w.top > h / 2 ? w.top - h / 2 : 0, w.right - w.left, w.bottom - w.top + h, 1);
    MoveWindow(fx.child, 0, c.bottom, k.right, h, 1);
    if (h)
        ShowWindow(fx.child, 8);
}
/* CDM_GETSPEC, _GETFILEPATH, _GETFOLDERPATH: Laenge mit 0 */
static DWORD fx_text(HWND d, WORD m, WORD n, DWORD to)
{
    char b[520];
    WORD k = 0;
    b[0] = 0;
    if (m != 0x464) {
        GetDlgItemText(d, 0x440, b, 260);
        k = fstrlen(b);
        if (m == 0x465 && k && b[k - 1] != '\\')
            b[k++] = '\\';
    }
    if (m != 0x466) {
        GetDlgItemText(d, 0x480, b + k, 259);
        if (m == 0x465 && b[k] && (b[k + 1] == ':' || b[k] == '\\'))
            fmemmove(b, b + k, fstrlen(b + k) + 1);
    }
    k = fstrlen(b) + 1;
    if (to && n) {
        if (k > n)
            b[n - 1] = 0;
        PUT(to, b, k > n ? n : k);
    }
    return k;
}
static DWORD fx_event(HWND d, WORD ev, WORD wp, DWORD lp)
{
    DWORD a[5];
    char b[260];
    switch (ev) {
    case 0x464: case 0x465: case 0x466:
        return fx_text(d, ev, wp, lp);
    case 0x468:                         /* CDM_SETCONTROLTEXT             */
        SetDlgItemText(d, wp == 0x47C ? 0x480 : wp, w32_text(lp, b, sizeof(b)));
        return 0;
    case 0x469:                         /* CDM_HIDECONTROL                */
        if ((wp = GetDlgItem(d, wp)) != 0)
            ShowWindow(wp, 0);
        return 0;
    case 0x46A:                         /* CDM_SETDEFEXT                  */
        w32_text(lp, fx.f->ext, sizeof(fx.f->ext));
        fx.f->b.defext = fx.f->ext;
        return 0;
    case 0x467:
        return 0;
    case 0u - 601:
        fx_open(d);
        break;
    case 0u - 606:
        fd_back(fx.p, fx.f);
        break;
    }
    if (!fx.child || !fx.nm)
        return 0;
    a[0] = d;                           /* OFNOTIFY                       */
    a[1] = 0;
    a[2] = (DWORD)(long)(short)ev;
    a[3] = fx.p;
    a[4] = 0;
    PUT(fx.nm, a, sizeof(a));
    lp = send_msg(fx.child, 0x4E, 0, fx.nm);
    if (ev == 0u - 606 && !lp)          /* FILEOKSTRING geht auch hier noch an den Haken (WinZip) */
        lp = send_msg(fx.child, RegisterWindowMessage("commdlg_FileNameOK"), 0, fx.p);
    return lp;
}
static DWORD file_dlg(DWORD p, int save)
{
    struct ofnbuf FAR *f;
    DWORD nf, r, hm = 0;
    WORD s;
    GET(p + 32, &nf, 4);
    if (nf > 0x4000UL)
        nf = 0x4000;
    if (!nf || !(s = seg_new(sizeof(*f) + (WORD)nf)))
        return 0;
    f = MKFP(s, 0);
    fmemset(f, 0, sizeof(*f) + (WORD)nf);
    GET(p, &f->a, sizeof(f->a));
    f->b.size = sizeof(f->b);
    f->b.owner = LOWORD(f->a.owner);
    f->b.inst = wt[cur_task].hinst;
    if (f->a.filter) {
        list(f->a.filter, f->filter, sizeof(f->filter));
        f->b.filter = f->filter;
    }
    if (f->a.cust) {
        list(f->a.cust, f->cust, sizeof(f->cust));
        f->b.cust = f->cust;
        f->b.ncust = f->a.ncust > sizeof(f->cust) ? sizeof(f->cust) : f->a.ncust;
    }
    f->b.ifilter = f->a.ifilter;
    w32_str(ENV->dsel, f->a.file, f->file, (WORD)nf);
    f->b.file = f->file;
    f->b.nfile = nf;
    if (f->a.title) {
        f->b.title = f->title;
        f->b.ntitle = f->a.ntitle > sizeof(f->title) ? sizeof(f->title) : f->a.ntitle;
    }
    if (f->a.dir)
        f->b.dir = w32_text(f->a.dir, f->dir, sizeof(f->dir));
    if (f->a.cap)
        f->b.cap = w32_text(f->a.cap, f->cap, sizeof(f->cap));
    if (f->a.defext)
        f->b.defext = w32_text(f->a.defext, f->ext, sizeof(f->ext));
    /* ohne Haken und Vorlagen; die Bits von Windows 95 kennt der Dialog
       nicht ausser den langen Namen und OFN_EXPLORER, das immer lange
       Namen meint und mehrere durch 0 trennt */
    f->b.flags = f->a.flags & 0x002BFF1FUL;     /* 20h-80h: fx_open       */
    /* ohne Haken und Vorlage nimmt Windows 95 immer den neuen Dialog, also
       lange Namen; mehrere ohne OFN_EXPLORER bleiben bei 8.3             */
    if ((f->a.flags & 0x80000UL) || !(f->a.flags & 0x2E0))
        f->b.flags |= 0x200000UL;
    if ((f->a.flags & 0x80000UL) && (f->a.flags & 0xE0)) {
        hm = w32_galloc(0x42, 20);
        fx.nm = w32_glock(hm);
        fx.p = p;
        fx.f = f;
        fx.child = 0;
        fd_set32(fx_event);
    }
    r = save ? GetSaveFileName((BYTE FAR *)&f->b) : GetOpenFileName((BYTE FAR *)&f->b);
    fd_set32(0);
    if (hm) {
        w32_gunlock(hm);
        w32_gfree(hm);
    }
    if (r)
        fd_back(p, f);
    seg_del(s);
    return r;
}
static DWORD __far __cdecl d_GetOpenFileName(DWORD p) { return file_dlg(p, 0); }
static DWORD __far __cdecl d_GetSaveFileName(DWORD p) { return file_dlg(p, 1); }
static DWORD __far __cdecl d_GetFileTitle(DWORD s, DWORD p, DWORD n)
{
    char b[260], t[260];
    short r;
    if (n > sizeof(t))
        n = sizeof(t);
    t[0] = 0;
    r = GetFileTitle(w32_text(s, b, sizeof(b)), t, (WORD)n);
    if (!r && n)
        PUT(p, t, fstrlen(t) + 1);
    return (long)r;
}
static DWORD __far __cdecl d_ChooseColor(DWORD p)
{
    DWORD a[9], cu[16];
    struct { DWORD size; WORD owner, inst; DWORD rgb; DWORD FAR *cust; DWORD fl, data, hook, tmpl; } b;
    GET(p, a, 36);
    fmemset(&b, 0, sizeof(b));
    b.size = sizeof(b);
    b.owner = LOWORD(a[1]);
    b.inst = wt[cur_task].hinst;
    b.rgb = a[3];
    b.fl = a[5] & ~0x70UL;
    if (a[4]) {
        GET(a[4], cu, 64);
        b.cust = cu;
    }
    if (!ChooseColor((BYTE FAR *)&b))
        return 0;
    if (a[4])
        PUT(a[4], cu, 64);
    PUT(p + 12, &b.rgb, 4);
    return 1;
}
#define S_LF "cccccbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
static DWORD __far __cdecl d_ChooseFont(DWORD p)
{
    struct { DWORD size, owner, dc, lf, pt, fl, rgb, data, hook, tmpl, inst, style; WORD type, pad;
             DWORD mn, mx; } a;
    struct { DWORD size; WORD owner, dc; void FAR *lf; short pt; DWORD fl, rgb, data, hook, tmpl;
             WORD inst; LPSTR style; WORD type; short mn, mx; } b;
    BYTE lf[50];
    char st[64];
    GET(p, &a, sizeof(a));
    fmemset(&b, 0, sizeof(b));
    b.size = 46;
    b.owner = LOWORD(a.owner);
    b.dc = LOWORD(a.dc);
    fmemset(lf, 0, sizeof(lf));
    if (a.lf)
        w32_get(S_LF, lf, a.lf);
    b.lf = lf;
    b.fl = a.fl & ~0x38UL;
    b.rgb = a.rgb;
    b.inst = wt[cur_task].hinst;
    st[0] = 0;
    if ((a.fl & 0x80) && a.style)       /* CF_USESTYLE                    */
        w32_text(a.style, st, sizeof(st));
    b.style = st;
    b.mn = (short)a.mn;
    b.mx = (short)a.mx;
    if (!ChooseFont((BYTE FAR *)&b))
        return 0;
    if (a.lf)
        w32_put(S_LF, lf, a.lf);
    if ((a.fl & 0x80) && a.style)
        PUT(a.style, st, fstrlen(st) + 1);
    a.pt = (long)b.pt;
    a.rgb = b.rgb;
    a.type = b.type;
    PUT(p, &a, sizeof(a));
    return 1;
}
/* Suchen und Ersetzen: das Fenster ist nicht modal, die 16-Bit-Struktur
   bleibt daher stehen; das Programm bekommt mit "commdlg_FindReplace" die
   Adresse seiner eigenen. Es gibt nur ein solches Fenster zugleich */
struct fr32 { DWORD size, owner, inst, fl, what, with; WORD nwhat, nwith; DWORD data, hook, tmpl; };
static struct { DWORD size; WORD owner, inst; DWORD fl; LPSTR what, with; WORD nwhat, nwith;
                DWORD data, hook, tmpl; } fr16;
static DWORD fr_p;
static char __far fr_txt[2][256];
static DWORD fr_back(void)
{
    struct fr32 a;
    WORD n;
    GET(fr_p, &a, sizeof(a));
    a.fl = (a.fl & 0x3300UL) | (fr16.fl & ~0x3300UL);
    PUT(fr_p + 12, &a.fl, 4);
    n = fstrlen(fr_txt[0]) + 1;
    if (a.what && n <= a.nwhat)
        PUT(a.what, fr_txt[0], n);
    n = fstrlen(fr_txt[1]) + 1;
    if (a.with && n <= a.nwith)
        PUT(a.with, fr_txt[1], n);
    return fr_p;
}
static DWORD fr_open(DWORD p, int rep)
{
    struct fr32 a;
    HWND h;
    if (fr_p && fr16.owner && IsWindow(fr16.owner) && (fr16.fl & 0x40) == 0)
        return 0;
    GET(p, &a, sizeof(a));
    fr16.size = sizeof(fr16);
    fr16.owner = LOWORD(a.owner);
    fr16.inst = wt[cur_task].hinst;
    fr16.fl = a.fl & ~0x3340UL;         /* ohne Haken und Vorlagen        */
    fr16.what = fr_txt[0];
    fr16.with = fr_txt[1];
    fr16.nwhat = a.nwhat < 256 ? a.nwhat : 256;
    fr16.nwith = a.nwith < 256 ? a.nwith : 256;
    fr_txt[0][0] = fr_txt[1][0] = 0;
    if (a.what)
        w32_text(a.what, fr_txt[0], 256);
    if (a.with)
        w32_text(a.with, fr_txt[1], 256);
    fr_p = p;
    h = rep ? ReplaceText((BYTE FAR *)&fr16) : FindText((BYTE FAR *)&fr16);
    if (h)
        fr_set32(fr_back);
    else
        fr_p = 0;
    return h;
}
static DWORD __far __cdecl d_FindText(DWORD p) { return fr_open(p, 0); }
static DWORD __far __cdecl d_ReplaceText(DWORD p) { return fr_open(p, 1); }
/* DEVMODE und DEVNAMES haben bei 3.1 und Win32 denselben Aufbau (Win32
   haengt Felder an) */
static WORD to_g16(DWORD h)
{
    DWORD n = h ? w32_gsize(h) : 0, p;
    WORD g;
    if (!n || n > 0x7FFFUL || !(g = GlobalAlloc(0x42, n)))
        return 0;
    if ((p = w32_glock(h)) != 0)
        GET(p, (void FAR *)GlobalLock(g), (WORD)n);
    w32_gunlock(h);
    return g;
}
static DWORD to_g32(WORD g, DWORD old)
{
    DWORD n = g ? GlobalSize(g) : 0, h, p;
    if (!n || n > 0x7FFFUL || !(h = w32_galloc(0x42, n)))
        return old;
    if ((p = w32_glock(h)) != 0)
        PUT(p, (void FAR *)GlobalLock(g), (WORD)n);
    w32_gunlock(h);
    if (old)
        w32_gfree(old);
    return h;
}
static DWORD __far __cdecl d_PrintDlg(DWORD p)
{
    struct { DWORD size, owner, mode, names, dc, fl; WORD r[5]; DWORD rest[8]; } a;
    struct { DWORD size; WORD owner, mode, names, dc; DWORD fl; WORD r[5]; WORD inst; DWORD rest[6]; } b;
    WORD i, ok;
    GET(p, &a, sizeof(a));
    fmemset(&b, 0, sizeof(b));
    b.size = 52;
    b.owner = LOWORD(a.owner);
    b.mode = to_g16(a.mode);
    b.names = to_g16(a.names);
    b.fl = a.fl & ~0x3F000UL;
    b.inst = wt[cur_task].hinst;
    for (i = 0; i < 5; i++)
        b.r[i] = a.r[i];
    ok = PrintDlg((BYTE FAR *)&b);
    if (ok) {
        a.mode = to_g32(b.mode, a.mode);
        a.names = to_g32(b.names, a.names);
        a.dc = b.dc;
        a.fl = (a.fl & 0x3F000UL) | b.fl;
        for (i = 0; i < 5; i++)
            a.r[i] = b.r[i];
        PUT(p, &a, 34);
    }
    if (b.mode)
        GlobalFree(b.mode);
    if (b.names)
        GlobalFree(b.names);
    return ok;
}
/* Seite einrichten: COMMDLG von 3.1 kennt nur "Drucker einrichten" - der
   Dialog waehlt Drucker, Papier und Lage, die Raender bleiben, wie sie das
   Programm uebergibt */
static DWORD __far __cdecl d_PageSetupDlg(DWORD p)
{
    struct { DWORD size, owner, mode, names, fl; long pap[2], min[4], mar[4]; } a;
    struct { DWORD size; WORD owner, mode, names, dc; DWORD fl; WORD r[5]; WORD inst; DWORD rest[6]; } b;
    WORD i, ok, mm, rx, ry;
    short off[2];
    GET(p, &a, sizeof(a));
    fmemset(&b, 0, sizeof(b));
    b.size = 52;
    b.owner = LOWORD(a.owner);
    b.fl = 0x140 | (a.fl & 0x400);      /* PRINTSETUP, RETURNDC, RETURNDEFAULT */
    if (!(a.fl & 0x400)) {
        b.mode = to_g16(a.mode);
        b.names = to_g16(a.names);
    }
    b.inst = wt[cur_task].hinst;
    ok = PrintDlg((BYTE FAR *)&b);
    if (ok) {
        a.mode = to_g32(b.mode, a.mode);
        a.names = to_g32(b.names, a.names);
        mm = a.fl & 8 ? 1 : a.fl & 4 ? 0 : GetProfileInt("intl", "iMeasure", 0) == 0;
        a.fl = (a.fl & ~0x0CUL) | (mm ? 8 : 4);
        if (b.dc && (rx = GetDeviceCaps(b.dc, 88)) != 0 && (ry = GetDeviceCaps(b.dc, 90)) != 0) {
            WORD e = mm ? 2540 : 1000;
            POINT z;
            z.x = z.y = 0;
            if (Escape(b.dc, 12, 0, 0, &z) <= 0 || !z.x) {      /* GETPHYSPAGESIZE */
                z.x = GetDeviceCaps(b.dc, 8);
                z.y = GetDeviceCaps(b.dc, 10);
            }
            a.pap[0] = ((DWORD)(WORD)z.x * e + rx / 2) / rx;        /* A3: ueber 32767 */
            a.pap[1] = ((DWORD)(WORD)z.y * e + ry / 2) / ry;
            z.x = z.y = 0;
            Escape(b.dc, 13, 0, 0, &z);                         /* GETPRINTINGOFFSET */
            off[0] = z.x;
            off[1] = z.y;
            for (i = 0; i < 4; i++) {
                long v = MulDiv(off[i & 1], e, i & 1 ? ry : rx);
                if (!(a.fl & 1))        /* PSD_MINMARGINS                 */
                    a.min[i] = v;
                if (!(a.fl & 2))        /* PSD_MARGINS                    */
                    a.mar[i] = e == 1000 ? 1000 : 2500;
            }
        }
        PUT(p, &a, sizeof(a));
    }
    if (b.dc)
        DeleteDC(b.dc);
    if (b.mode)
        GlobalFree(b.mode);
    if (b.names)
        GlobalFree(b.names);
    return ok;
}
static DWORD __far __cdecl d_CommDlgExtendedError(void) { return CommDlgExtendedError(); }

/* ---- ADVAPI32: Registrierung ---------------------------------------------------- */
#define RBUF 2048                       /* groesster Wert                 */
static DWORD __far __cdecl a_RegSetValue(DWORD key, DWORD sub, DWORD type, DWORD p, DWORD n)
{
    char s[256], v[512];
    (void)n;
    return w32_regerr(RegSetValue(key, w32_text(sub, s, sizeof(s)), type, w32_text(p, v, sizeof(v)), 0));
}
static DWORD __far __cdecl a_RegQueryValue(DWORD key, DWORD sub, DWORD p, DWORD pn)
{
    char s[256], v[512];
    LONG n = sizeof(v), max = 0;
    long e;
    v[0] = 0;
    e = RegQueryValue(key, w32_text(sub, s, sizeof(s)), v, &n);
    if (e)
        return w32_regerr(e);
    n = fstrlen(v) + 1;
    if (pn) {
        GET(pn, &max, 4);
        PUT(pn, &n, 4);
    }
    if (!p)
        return 0;
    if (max < n)
        return 234;
    PUT(p, v, (WORD)n);
    return 0;
}
static DWORD __far __cdecl a_RegEnumKey(DWORD key, DWORD i, DWORD p, DWORD n)
{
    char b[260];
    long e = RegEnumKey(key, i, b, sizeof(b));
    if (e)
        return w32_regerr(e);
    if (fstrlen(b) >= n)
        return 234;
    PUT(p, b, fstrlen(b) + 1);
    return 0;
}
static DWORD __far __cdecl a_RegEnumKeyEx(DWORD key, DWORD i, DWORD p, DWORD pn, DWORD res, DWORD c,
                                          DWORD pc, DWORD t)
{
    DWORD n, z = 0;
    (void)res; (void)t; (void)c;
    GET(pn, &n, 4);
    i = a_RegEnumKey(key, i, p, n);
    if (!i) {
        n = w32_flen(p);
        PUT(pn, &n, 4);
        if (pc)
            PUT(pc, &z, 4);
    }
    return i;
}
/* Daten nach p, *pn = Platz bzw. Laenge */
static DWORD data_out(DWORD p, DWORD pn, const void FAR *b, DWORD n)
{
    DWORD max = 0;
    if (pn) {
        GET(pn, &max, 4);
        PUT(pn, &n, 4);
    }
    if (!p)
        return 0;
    if (max < n)
        return 234;
    if (n)
        PUT(p, b, (WORD)n);
    return 0;
}
static DWORD __far __cdecl a_RegQueryValueEx(DWORD key, DWORD name, DWORD res, DWORD pt, DWORD p, DWORD pn)
{
    char s[256];
    BYTE b[RBUF];
    DWORD n = sizeof(b), t = 0;
    long e = RegQueryValueEx(key, name ? w32_text(name, s, sizeof(s)) : "", 0, &t, b, &n);
    (void)res;
    if (e)
        return w32_regerr(e);
    if (pt)
        PUT(pt, &t, 4);
    return data_out(p, pn, b, n);
}
/* neu angelegt (1) oder schon da (2): danach richten sich Programme, die
   ihre Voreinstellungen beim ersten Start eintragen */
static DWORD __far __cdecl a_RegCreateKeyEx(DWORD key, DWORD sub, DWORD res, DWORD cls, DWORD opt,
                                            DWORD sam, DWORD sec, DWORD pk, DWORD pd)
{
    char s[256];
    DWORD k, d = 1;
    long e;
    (void)res; (void)cls; (void)opt; (void)sam; (void)sec;
    w32_text(sub, s, sizeof(s));
    if (!RegOpenKey(key, s, &k)) {
        RegCloseKey(k);
        d = 2;
    }
    e = RegCreateKey(key, s, &k);
    if (e)
        return w32_regerr(e);
    PUT(pk, &k, 4);
    if (pd)
        PUT(pd, &d, 4);
    return 0;
}
static DWORD __far __cdecl a_RegSetValueEx(DWORD key, DWORD name, DWORD res, DWORD type, DWORD p, DWORD n)
{
    char s[256];
    BYTE b[RBUF];
    (void)res;
    if (n > sizeof(b))
        return 14;
    if (n)
        GET(p, b, (WORD)n);
    return w32_regerr(RegSetValueEx(key, name ? w32_text(name, s, sizeof(s)) : "", 0, type, b, n));
}
static DWORD __far __cdecl a_RegEnumValue(DWORD key, DWORD i, DWORD nm, DWORD pnm, DWORD res, DWORD pt,
                                          DWORD p, DWORD pn)
{
    char s[256];
    BYTE b[RBUF];
    DWORD n = sizeof(b), t = 0, sn = sizeof(s);
    long e = RegEnumValue(key, i, s, &sn, 0, &t, b, &n);
    (void)res;
    if (e)
        return w32_regerr(e);
    GET(pnm, &sn, 4);
    if (fstrlen(s) >= sn)
        return 234;
    PUT(nm, s, fstrlen(s) + 1);
    sn = fstrlen(s);
    PUT(pnm, &sn, 4);
    if (pt)
        PUT(pt, &t, 4);
    return data_out(p, pn, b, n);
}
static DWORD __far __cdecl a_RegQueryInfoKey(DWORD key, DWORD c, DWORD pc, DWORD res, DWORD pk, DWORD pkl,
    DWORD pcl, DWORD pv, DWORD pvl, DWORD pdl, DWORD psec, DWORD ptime)
{
    char s[260];
    BYTE b[RBUF];
    DWORD i, n, kl = 0, vl = 0, dl = 0, z[2], sn, t;
    long e;
    (void)c; (void)res;
    z[0] = z[1] = 0;
    for (i = 0; !(e = RegEnumKey(key, i, s, sizeof(s))); i++)
        if ((n = fstrlen(s)) > kl)
            kl = n;
    if (e != 259)
        return w32_regerr(e);
    if (pk)
        PUT(pk, &i, 4);
    if (pkl)
        PUT(pkl, &kl, 4);
    for (i = 0; sn = sizeof(s), n = sizeof(b), !RegEnumValue(key, i, s, &sn, 0, &t, b, &n); i++) {
        if (n > dl)
            dl = n;
        if ((n = fstrlen(s)) > vl)
            vl = n;
    }
    if (pv)
        PUT(pv, &i, 4);
    if (pvl)
        PUT(pvl, &vl, 4);
    if (pdl)
        PUT(pdl, &dl, 4);
    if (pc)
        PUT(pc, z, 4);
    if (pcl)
        PUT(pcl, z, 4);
    if (psec)
        PUT(psec, z, 4);
    if (ptime)
        PUT(ptime, z, 8);
    return 0;
}
static DWORD __far __cdecl a_RegFlushKey(DWORD key) { (void)key; return 0; }
/* Rechte an Dateien gibt es nicht (wie Win32s: FALSE) */
static DWORD __far __cdecl a_no5(void) { return 0; }
static DWORD __far __cdecl a_no3(void) { return 0; }

/* ---- SHELL32 ------------------------------------------------------------------------ */
#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_shltab[] = {      /* SHELL32                */
    { 0, 0, 0 }
};
const struct w32imp __far w32_dlgtab[] = {      /* COMDLG32               */
    F("GetOpenFileNameA", d_GetOpenFileName, 1),
    F("GetSaveFileNameA", d_GetSaveFileName, 1),
    F("GetFileTitleA", d_GetFileTitle, 3),
    F("ChooseColorA", d_ChooseColor, 1),
    F("ChooseFontA", d_ChooseFont, 1),
    F("PrintDlgA", d_PrintDlg, 1),
    F("FindTextA", d_FindText, 1),
    F("ReplaceTextA", d_ReplaceText, 1),
    F("PageSetupDlgA", d_PageSetupDlg, 1),
    F("CommDlgExtendedError", d_CommDlgExtendedError, 0),
    { 0, 0, 0 }
};
const struct w32imp __far w32_advtab[] = {      /* ADVAPI32               */
    F("RegSetValueA", a_RegSetValue, 5),
    F("RegQueryValueA", a_RegQueryValue, 4),
    F("RegEnumKeyA", a_RegEnumKey, 4),
    F("RegEnumKeyExA", a_RegEnumKeyEx, 8),
    F("RegQueryValueExA", a_RegQueryValueEx, 6),
    F("RegCreateKeyExA", a_RegCreateKeyEx, 9),
    F("RegSetValueExA", a_RegSetValueEx, 6),
    F("RegEnumValueA", a_RegEnumValue, 8),
    F("RegQueryInfoKeyA", a_RegQueryInfoKey, 12),
    F("RegFlushKey", a_RegFlushKey, 1),
    F("GetFileSecurityA", a_no5, 5),
    F("SetFileSecurityA", a_no3, 3),
    { 0, 0, 0 }
};
