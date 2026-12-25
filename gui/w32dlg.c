/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - COMDLG32 (Dateien, Farbe, Schrift, Drucken; ohne eigene
 * Vorlagen und Haken) und ADVAPI32 (Registrierung).
 */
#include "w32.h"

BOOL  API GetOpenFileName(BYTE FAR *o);
BOOL  API GetSaveFileName(BYTE FAR *o);
BOOL  API ChooseColor(BYTE FAR *p);
BOOL  API ChooseFont(BYTE FAR *p);
BOOL  API PrintDlg(BYTE FAR *p);
DWORD API CommDlgExtendedError(void);
short API GetFileTitle(LPCSTR path, LPSTR buf, WORD n);
LONG  API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n);
LONG  API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
LONG  API RegEnumKey(DWORD key, DWORD i, LPSTR buf, DWORD n);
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
static DWORD file_dlg(DWORD p, int save)
{
    struct ofnbuf FAR *f;
    DWORD nf, r;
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
       nicht ausser den langen Namen */
    f->b.flags = f->a.flags & 0x0027FF1FUL & ~0x40000UL;
    r = save ? GetSaveFileName((BYTE FAR *)&f->b) : GetOpenFileName((BYTE FAR *)&f->b);
    if (r) {
        WORD k = 0;
        while (k < (WORD)nf - 1 && (f->file[k] || f->file[k + 1]))
            k++;
        PUT(f->a.file, f->file, k + 2 < (WORD)nf ? k + 2 : (WORD)nf);
        if (f->a.title && f->b.ntitle)
            PUT(f->a.title, f->title, fstrlen(f->title) + 1);
        f->a.ifilter = f->b.ifilter;
        f->a.flags = (f->a.flags & ~0x401UL) | (f->b.flags & 0x401);
        f->a.ofile = f->b.ofile;
        f->a.oext = f->b.oext;
        PUT(p, &f->a, sizeof(f->a));
    }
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

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_dlgtab[] = {      /* COMDLG32               */
    F("GetOpenFileNameA", d_GetOpenFileName, 1),
    F("GetSaveFileNameA", d_GetSaveFileName, 1),
    F("GetFileTitleA", d_GetFileTitle, 3),
    F("ChooseColorA", d_ChooseColor, 1),
    F("ChooseFontA", d_ChooseFont, 1),
    F("PrintDlgA", d_PrintDlg, 1),
    F("CommDlgExtendedError", d_CommDlgExtendedError, 0),
    { 0, 0, 0 }
};
const struct w32imp __far w32_advtab[] = {      /* ADVAPI32               */
    F("RegSetValueA", a_RegSetValue, 5),
    F("RegQueryValueA", a_RegQueryValue, 4),
    F("RegEnumKeyA", a_RegEnumKey, 4),
    F("RegEnumKeyExA", a_RegEnumKeyEx, 8),
    F("RegQueryValueExA", a_RegQueryValueEx, 6),
    F("RegSetValueExA", a_RegSetValueEx, 6),
    F("RegEnumValueA", a_RegEnumValue, 8),
    F("RegQueryInfoKeyA", a_RegQueryInfoKey, 12),
    F("RegFlushKey", a_RegFlushKey, 1),
    { 0, 0, 0 }
};
