/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2: Symbole statt Inhalt (DVASPECT_ICON). Bild aus
 * Symbol und Beschriftung als METAFILEPICT (OLE2.DLL
 * OleMetaFilePictFromIconAndLabel, OleGetIconOfFile, OleGetIconOfClass);
 * der Objekt-Manager (gui/packager/) und die Dialoge "Als Symbol anzeigen"
 * benutzen es.
 *
 * Herkunft: Verhalten nach der Dokumentation des OLE-2-SDK. Der Aufbau der
 * Metadatei (Kommentar "IconOnly", dann Beschriftung, Symboldatei und
 * Nummer als weitere Kommentare) steht dort bei OleUIMetafilePictExtract...;
 * Code eigen.
 */
#include "gui.h"
#include "ole2.h"

HDC   API CreateMetaFile(LPCSTR name);
WORD  API CloseMetaFile(HDC h);
short API Escape(HDC h, short e, short n, LPCSTR in, LPVOID out);
BOOL  API DrawIcon(HDC hdc, short x, short y, WORD h);
WORD  API ExtractAssociatedIcon(WORD hinst, LPSTR file, WORD FAR *idx);
WORD  API ExtractIcon(WORD hinst, LPCSTR file, WORD idx);
BOOL  API DestroyIcon(WORD h);
short API GetSystemMetrics(short i);
short API GetDeviceCaps(HDC h, short i);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC d);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API DeleteObject(HGDIOBJ o);
DWORD API GetTextExtent(HDC h, LPCSTR s, short n);
BOOL  API TextOut(HDC h, short x, short y, LPCSTR s, short n);
short API SetBkMode(HDC h, short m);
DWORD API SetWindowOrg(HDC h, short x, short y);
DWORD API SetWindowExt(HDC h, short x, short y);
HFONT API CreateFont(short h, short w, short e, short o, short wt, BYTE it, BYTE ul,
                     BYTE so, BYTE cs, BYTE op, BYTE cp, BYTE q, BYTE pf, LPCSTR face);
BOOL  API GlobalUnlock(WORD h);
HRES  API OleRegGetUserType(const GUID16 FAR *c, DWORD form, char FAR * FAR *s);
LONG  API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);

#define MFCOMMENT 15
#define MAXLAB    80
static const char __far k_only[] = "IconOnly";
static const char __far k_face[] = "MS Sans Serif";

/* Zeile bis zur Breite 3 Symbole, umbrochen am Leerzeichen; Laenge */
static WORD piece(HDC dc, LPCSTR s, WORD mx)
{
    WORD n = fstrlen(s), k, i;
    if (LOWORD(GetTextExtent(dc, s, n)) <= mx)
        return n;
    for (k = i = 0; i < n; i++)
        if (s[i] == ' ' && LOWORD(GetTextExtent(dc, s, i)) <= mx)
            k = i;
    return k ? k : n;                           /* ein langes Wort: breiter */
}

WORD API OleMetaFilePictFromIconAndLabel(WORD ic, LPCSTR lab, LPCSTR file, WORD idx)
{
    HDC sc, dc;
    HFONT f;
    HGDIOBJ o;
    WORD FAR *mp;
    WORD h, mf, at[2], len[2], wd[2], n, i, l, w, ht, cx, cy, th, px, py;
    char num[8];
    if (!ic)
        return 0;
    if (!lab)
        lab = "";
    cx = GetSystemMetrics(11);                  /* SM_CXICON */
    cy = GetSystemMetrics(12);
    if (!(h = GlobalAlloc(0x2042, 8)))
        return 0;
    if (!(dc = CreateMetaFile(0))) {
        GlobalFree(h);
        return 0;
    }
    f = CreateFont(-11, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0x22, k_face);
    /* messen: auf dem Bildschirm, eine Metadatei kennt keine Masse */
    sc = GetDC(0);
    px = GetDeviceCaps(sc, 88);
    py = GetDeviceCaps(sc, 90);
    o = SelectObject(sc, f);
    th = HIWORD(GetTextExtent(sc, "Xg", 2));
    l = fstrlen(lab);
    if (l > MAXLAB)
        l = MAXLAB;
    w = 3 * cx;
    for (n = i = 0; n < 2 && i < l; n++) {
        at[n] = i;
        len[n] = n ? l - i : piece(sc, lab, 3 * cx);
        if (len[n] > l - i)
            len[n] = l - i;
        wd[n] = LOWORD(GetTextExtent(sc, lab + i, len[n]));
        if (wd[n] + 4 > w)
            w = wd[n] + 4;
        for (i += len[n]; i < l && lab[i] == ' '; i++)
            ;
    }
    SelectObject(sc, o);
    ReleaseDC(0, sc);
    ht = cy + 2 + (n ? n : 1) * th;

    SetWindowOrg(dc, 0, 0);
    SetWindowExt(dc, w, ht);
    DrawIcon(dc, (w - cx) / 2, 0, ic);
    Escape(dc, MFCOMMENT, sizeof(k_only), k_only, 0);
    SetBkMode(dc, 1);
    o = SelectObject(dc, f);
    for (i = 0; i < n; i++)
        TextOut(dc, (w - wd[i]) / 2, cy + 2 + i * th, lab + at[i], len[i]);
    if (file && *file) {                        /* woher das Symbol ist   */
        Escape(dc, MFCOMMENT, fstrlen(file) + 1, file, 0);
        i = 7;
        num[i] = 0;
        do {
            num[--i] = (char)('0' + idx % 10);
            idx /= 10;
        } while (idx);
        Escape(dc, MFCOMMENT, 8 - i, (LPCSTR)(num + i), 0);
    }
    mf = CloseMetaFile(dc);
    DeleteObject(f);
    if (!mf || (mp = (WORD FAR *)GlobalLock(h)) == 0) {
        GlobalFree(h);
        return 0;
    }
    mp[0] = 8;                                  /* MM_ANISOTROPIC, HIMETRIC */
    mp[1] = (WORD)((DWORD)w * 2540 / px);
    mp[2] = (WORD)((DWORD)ht * 2540 / py);
    mp[3] = mf;
    GlobalUnlock(h);
    return h;
}

/* fl: Dateiname als Beschriftung, sonst die Art des Dokuments - die kennt
   die Registrierung nur mit OLE-Klasse, dann bleibt es beim Namen */
WORD API OleGetIconOfFile(LPCSTR fn, BOOL fl)
{
    static char __far b[144];
    WORD idx = 0, ic, h, i, k = 0;
    (void)fl;
    if (!fn || !*fn)
        return 0;
    fstrncpy(b, fn, sizeof(b));
    ic = ExtractAssociatedIcon(0, b, (WORD FAR *)&idx);
    for (i = 0; b[i]; i++)
        if (b[i] == '\\' || b[i] == '/' || b[i] == ':')
            k = i + 1;
    h = OleMetaFilePictFromIconAndLabel(ic, b + k, b, idx);
    DestroyIcon(ic);
    return h;
}

WORD API OleGetIconOfClass(const GUID16 FAR *c, LPCSTR lab, BOOL tl)
{
    static char __far kb[80], __far b[160];
    char FAR *ty = 0;
    LONG l = sizeof(b);
    WORD n, i, idx = 0, ic = 0, h;
    if (!c)
        return 0;
    fstrncpy(kb, "CLSID\\", sizeof(kb));
    n = 6 + ole_gstr(c, kb + 6);
    fstrncpy(kb + n, "\\DefaultIcon", sizeof(kb) - n);
    b[0] = 0;
    if (RegQueryValue(1UL, kb, b, &l) || !b[0]) {
        fstrncpy(kb + n, "\\LocalServer", sizeof(kb) - n);
        l = sizeof(b);
        RegQueryValue(1UL, kb, b, &l);
    }
    for (n = i = 0; b[i]; i++)                  /* "DATEI,Nummer"         */
        if (b[i] == ',')
            n = i;
    if (n) {
        b[n] = 0;
        for (i = n + 1; b[i] >= '0' && b[i] <= '9'; i++)
            idx = idx * 10 + b[i] - '0';
    }
    if (b[0])
        ic = ExtractIcon(0, b, idx);
    if (ic < 2) {
        WORD z = 0;
        ic = ExtractAssociatedIcon(0, b, (WORD FAR *)&z);
    }
    if (tl || !lab) {                           /* Name der Klasse        */
        OleRegGetUserType(c, 2, &ty);
        if (tl && ty)
            lab = ty;
    }
    h = OleMetaFilePictFromIconAndLabel(ic, lab, b, idx);
    if (ty)
        ole_mfree(ty);
    DestroyIcon(ic);
    return h;
}
