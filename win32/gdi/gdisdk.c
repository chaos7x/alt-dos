/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: Funktionen, die erst die Beispiele aus dem Win32-SDK brauchten
 * (docs/WIN32S.md "Beispiele aus Visual C++ 4.1"): Atome des Programms,
 * Schriften mit Schriftgruppe, Datumsformate, Symbole aus dem Speicher.
 */
#include "w32gdi.h"

/* ---- Atome des Programms -------------------------------------------------------- */
struct atom { struct atom *next; u16 a, n; char s[1]; };
static struct atom *atome;
static u16 letztes = 0xBFFF;

static BOOL zahl(LPCSTR s, u32 *a)      /* MAKEINTATOM oder "#1234"       */
{
    u32 v = 0;
    if ((u32)s < 0x10000) {
        *a = (u32)s;
        return TRUE;
    }
    if (*s++ != '#' || !*s)
        return FALSE;
    for (; *s >= '0' && *s <= '9'; s++)
        if ((v = v * 10 + (*s - '0')) >= 0x10000)
            break;
    *a = v;
    return !*s;
}
static struct atom *atom(LPCSTR s, u32 a)
{
    struct atom *p;
    for (p = atome; p; p = p->next)
        if (s ? !lstrcmpiA(p->s, s) : p->a == a)
            break;
    return p;
}
static ATOM ganz(u32 a) { return a && a < 0xC000 ? (ATOM)a : 0; }
OL ATOM WINAPI FindAtomA(LPCSTR s)
{
    struct atom *p;
    u32 a;
    if (zahl(s, &a))
        return ganz(a);
    p = atom(s, 0);
    if (!p)
        SetLastError(ERROR_FILE_NOT_FOUND);
    return p ? p->a : 0;
}
OL ATOM WINAPI AddAtomA(LPCSTR s)
{
    struct atom *p;
    u32 a, n;
    if (zahl(s, &a))
        return ganz(a);
    if ((p = atom(s, 0)) != 0) {
        p->n++;
        return p->a;
    }
    n = lstrlenA(s);
    if (!n || n > 255 || !(p = HeapAlloc(GetProcessHeap(), 0, sizeof(*p) + n)))
        return 0;
    do                                  /* wie Windows ab C000h           */
        letztes = letztes == 0xFFFF || letztes < 0xC000 ? 0xC000 : letztes + 1;
    while (atom(0, letztes));
    p->a = letztes;
    p->n = 1;
    lstrcpyA(p->s, s);
    p->next = atome;
    atome = p;
    return p->a;
}
OL ATOM WINAPI DeleteAtom(ATOM a)
{
    struct atom **q, *p;
    if (a < 0xC000)
        return 0;
    for (q = &atome; (p = *q) != 0; q = &p->next)
        if (p->a == a) {
            if (!--p->n) {
                *q = p->next;
                HeapFree(GetProcessHeap(), 0, p);
            }
            return 0;
        }
    SetLastError(ERROR_INVALID_HANDLE);
    return a;
}
OL UINT WINAPI GetAtomNameA(ATOM a, LPSTR d, int n)
{
    struct atom *p;
    char b[8];
    LPCSTR s = b;
    if (n <= 0 || !a)
        return 0;
    if (a < 0xC000)
        wsprintfA(b, "#%u", a);
    else if ((p = atom(0, a)) != 0)
        s = p->s;
    else {
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }
    lstrcpynA(d, s, n);
    return lstrlenA(d);
}

/* ---- EnumFontFamiliesEx ------------------------------------------------------------ */
static void null(void *p, u32 n)
{
    u8 *b = p;
    while (n--)
        *b++ = 0;
}
struct fex { FONTENUMPROCA proc; LPARAM lp; BYTE cs; };
static int CALLBACK fex_cb(const LOGFONTA *lf, const TEXTMETRICA *tm, DWORD art, LPARAM l)
{
    const struct fex *f = (const struct fex *)l;
    ENUMLOGFONTEXA e;
    NEWTEXTMETRICEXA n;
    BYTE cs = lf->lfCharSet;
    if (f->cs != DEFAULT_CHARSET && f->cs != cs)
        return 1;
    null(&e, sizeof(e));
    null(&n, sizeof(n));
    if (art & TRUETYPE_FONTTYPE) {
        CopyMemory(&e, lf, sizeof(ENUMLOGFONTA));
        CopyMemory(&n, tm, sizeof(NEWTEXTMETRICA));
    } else {
        CopyMemory(&e, lf, sizeof(LOGFONTA));
        CopyMemory(&n, tm, sizeof(TEXTMETRICA));
    }
    lstrcpyA((char *)e.elfScript, cs == ANSI_CHARSET ? "Western" : cs == SYMBOL_CHARSET ? "Symbol" : "OEM/DOS");
    return f->proc((LOGFONTA *)&e, (TEXTMETRICA *)&n, art, f->lp);
}
OL int WINAPI EnumFontFamiliesExA(HDC dc, LPLOGFONTA lf, FONTENUMPROCA proc, LPARAM lp, DWORD fl)
{
    struct fex f;
    (void)fl;
    f.proc = proc;
    f.lp = lp;
    f.cs = lf->lfCharSet;
    return EnumFontFamiliesA(dc, lf->lfFaceName[0] ? lf->lfFaceName : 0, (FONTENUMPROCA)fex_cb, (LPARAM)&f);
}

/* ---- EnumDateFormats, EnumTimeFormats ------------------------------------------------ */
static BOOL formate(BOOL (CALLBACK *f)(LPSTR), LCID l, LCTYPE t, const char *const *w)
{
    char b[80], v[80];
    if (!GetLocaleInfoA(l, t, v, sizeof(v)))
        return FALSE;
    lstrcpyA(b, v);                     /* zuerst die eingestellte Form   */
    if (!f(b))
        return TRUE;
    for (; *w; w++)
        if (lstrcmpA(*w, v)) {
            lstrcpyA(b, *w);            /* das Programm darf hineinschreiben */
            if (!f(b))
                break;
        }
    return TRUE;
}
OL BOOL WINAPI EnumDateFormatsA(DATEFMT_ENUMPROCA f, LCID l, DWORD fl)
{
    static const char *const ks[] = { "dd.MM.yyyy", "dd.MM.yy", "d.M.yy", "yyyy-MM-dd", 0 };
    static const char *const kl[] = { "dddd, d. MMMM yyyy", "d. MMMM yyyy", "d. MMM yyyy", 0 };
    static const char *const es[] = { "M/d/yy", "M/d/yyyy", "MM/dd/yy", "yyyy-MM-dd", 0 };
    static const char *const el[] = { "dddd, MMMM dd, yyyy", "MMMM dd, yyyy", "dd MMMM, yyyy", 0 };
    BOOL d = PRIMARYLANGID(GetUserDefaultLangID()) == LANG_GERMAN;
    if (fl & DATE_LONGDATE)
        return formate((BOOL (CALLBACK *)(LPSTR))f, l, LOCALE_SLONGDATE, d ? kl : el);
    return formate((BOOL (CALLBACK *)(LPSTR))f, l, LOCALE_SSHORTDATE, d ? ks : es);
}
OL BOOL WINAPI EnumTimeFormatsA(TIMEFMT_ENUMPROCA f, LCID l, DWORD fl)
{
    static const char *const k[] = { "HH:mm:ss", "H:mm:ss", "HH:mm", 0 };
    static const char *const e[] = { "h:mm:ss tt", "hh:mm:ss tt", "H:mm:ss", 0 };
    (void)fl;
    return formate((BOOL (CALLBACK *)(LPSTR))f, l, LOCALE_STIMEFORMAT,
                   PRIMARYLANGID(GetUserDefaultLangID()) == LANG_GERMAN ? k : e);
}

/* ---- USER32 -------------------------------------------------------------------------- */
/* Ein haengendes Programm haelt in der Oberflaeche ohnehin alle auf */
OL LRESULT WINAPI SendMessageTimeoutA(HWND h, UINT m, WPARAM w, LPARAM l, UINT fl, UINT ms, LPDWORD res)
{
    LRESULT r;
    (void)fl; (void)ms;
    if (h != HWND_BROADCAST && !IsWindow(h)) {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    r = SendMessageA(h, m, w, l);
    if (res)
        *res = r;
    return 1;
}
/* Eintrag eines Verzeichnisses RT_GROUP_ICON/RT_GROUP_CURSOR, der am besten passt */
OL int WINAPI LookupIconIdFromDirectory(LPBYTE d, BOOL icon)
{
    u32 i, n, best = 0, id = 0;
    int bpp;
    HDC dc;
    if (!d || ((u16 *)d)[0] || ((u16 *)d)[1] != (icon ? 1 : 2))
        return 0;
    dc = GetDC(0);
    bpp = GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES);
    ReleaseDC(0, dc);
    n = ((u16 *)d)[2];
    for (i = 0, d += 6; i < n; i++, d += 14) {
        u32 w = icon ? d[0] : ((u16 *)d)[0], b = ((u16 *)d)[3], g;
        if (b > (u32)bpp)
            b = 0;                      /* nur, wenn es nichts anderes gibt */
        g = (w == 32 ? 256 : 1) + b;
        if (g > best) {
            best = g;
            id = ((u16 *)d)[6];
        }
    }
    return (int)id;
}
OL HICON WINAPI CreateIconFromResource(PBYTE p, DWORD n, BOOL icon, DWORD ver)
{
    BITMAPINFOHEADER *b, *k;
    BITMAP bm;
    HBITMAP hb;
    HICON h = 0;
    HDC dc;
    u8 *x, *m, *a, *c;
    u32 farb, zeile, mz, wz, i;
    int w, hh, hx = 0, hy = 0;
    (void)ver;
    if (p && !icon && n > 4) {          /* Zeiger: vorn der Zielpunkt     */
        hx = ((u16 *)p)[0];
        hy = ((u16 *)p)[1];
        p += 4;
        n -= 4;
    }
    b = (BITMAPINFOHEADER *)p;
    if (!p || n < sizeof(*b) || b->biSize != sizeof(*b))
        return 0;
    w = b->biWidth;
    hh = b->biHeight / 2;
    farb = b->biClrUsed ? b->biClrUsed : b->biBitCount <= 8 ? 1UL << b->biBitCount : 0;
    if (w <= 0 || w > 64 || hh <= 0 || hh > 64 || farb > 256 || b->biBitCount > 32)
        return 0;
    x = p + sizeof(*b) + farb * 4;
    zeile = ((w * b->biBitCount + 31) >> 5) * 4;
    m = x + zeile * hh;
    mz = ((w + 31) >> 5) * 4;
    wz = ((w + 15) >> 4) * 2;
    if (sizeof(*b) + farb * 4 + (zeile + mz) * hh > n)
        return 0;
    if (!(k = HeapAlloc(GetProcessHeap(), 0, sizeof(*b) + farb * 4)))
        return 0;
    CopyMemory(k, p, sizeof(*b) + farb * 4);
    k->biHeight = hh;
    k->biSizeImage = 0;
    if (icon) {
        dc = GetDC(0);
        hb = CreateDIBitmap(dc, k, CBM_INIT, x, (BITMAPINFO *)k, DIB_RGB_COLORS);
        ReleaseDC(0, dc);
    } else if ((hb = CreateBitmap(w, hh, 1, 1, 0)) != 0) {
        dc = CreateCompatibleDC(0);     /* Zeiger sind schwarzweiss       */
        SetDIBits(dc, hb, 0, hh, x, (BITMAPINFO *)k, DIB_RGB_COLORS);
        DeleteDC(dc);
    }
    HeapFree(GetProcessHeap(), 0, k);
    if (!hb)
        return 0;
    GetObjectA(hb, sizeof(bm), &bm);
    i = (u32)bm.bmWidthBytes * bm.bmPlanes * hh;
    if ((a = HeapAlloc(GetProcessHeap(), 0, wz * hh + i)) != 0) {
        c = a + wz * hh;
        GetBitmapBits(hb, i, c);
        for (i = 0; i < (u32)hh; i++)   /* DIB von unten, Bitmap von oben */
            CopyMemory(a + wz * i, m + mz * (hh - 1 - i), wz);
        h = icon ? CreateIcon(0, w, hh, (BYTE)bm.bmPlanes, (BYTE)bm.bmBitsPixel, a, c) :
                   (HICON)CreateCursor(0, hx, hy, w, hh, a, c);
        HeapFree(GetProcessHeap(), 0, a);
    }
    DeleteObject(hb);
    return h;
}
