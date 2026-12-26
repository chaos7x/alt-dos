/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLEAUT32.DLL: VARIANT umwandeln (docs/WIN32S.md "Stand C1"). Alles geht
 * ueber conv(); die Var...From...-Funktionen sind Zeilen einer Liste. Zahlen
 * <-> Text rechnet CRTDLL.DLL (sprintf, strtod), sie wird erst dann
 * geladen. DECIMAL und die Rechenfunktionen (VarAdd ...) fehlen.
 * Eigener Code nach der veroeffentlichten Schnittstelle (oleauto.h).
 */
#include "ole.h"
#include "oa.h"

#define ALPHABOOL 2
#define LOCALBOOL 0x10
#define TIMEONLY  1                     /* VAR_TIMEVALUEONLY              */
#define DATEONLY  2                     /* VAR_DATEVALUEONLY              */

/* x87 rundet beim Speichern zur naechsten geraden Zahl, wie verlangt */
void d2i(const double *d, __int64 *i);
#pragma aux d2i = "fld qword ptr [eax]" "fistp qword ptr [edx]" __parm [__eax] [__edx] __modify __exact []
void i2d(const __int64 *i, double *d);
#pragma aux i2d = "fild qword ptr [eax]" "fstp qword ptr [edx]" __parm [__eax] [__edx] __modify __exact []

typedef int (__cdecl *SPRF)(char *, const char *, ...);
typedef double (__cdecl *STOD)(const char *, char **);
static SPRF sprf;
static STOD stod;
static BOOL crt(void)
{
    HMODULE h;
    if (!stod && (h = LoadLibraryA("CRTDLL.DLL")) != 0) {
        sprf = (SPRF)GetProcAddress(h, "sprintf");
        stod = (STOD)GetProcAddress(h, "strtod");
    }
    return stod && sprf;
}

/* ---- Text ---------------------------------------------------------------------- */
static HRESULT bstr(const char *s, VAR *o)
{
    WCHAR w[128];
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, w, 128);
    o->u.p = SysAllocStringLen(w, n > 0 ? n - 1 : 0);
    return o->u.p ? S_OK : E_OUTOFMEMORY;
}
static void loc(u32 lc, u32 fl, LCTYPE t, char *b, int n, const char *def)
{
    if (!GetLocaleInfoA(lc ? lc : LOCALE_USER_DEFAULT, t | (fl & LOCALE_NOUSEROVERRIDE), b, n))
        lstrcpynA(b, def, n);
}
static HRESULT r8str(double d, const char *f, u32 lc, u32 fl, VAR *o)
{
    char b[48], s[8], c[56];
    int i, k;
    if (!crt())
        return E_OUTOFMEMORY;
    sprf(b, f, d);
    if (b[0] == '-' && b[1] == '0' && !b[2])
        b[0] = '0', b[1] = 0;
    loc(lc, fl, LOCALE_SDECIMAL, s, sizeof(s), ".");
    for (i = k = 0; b[i]; i++)
        if (b[i] == '.')
            c[k++] = s[0];
        else if (b[i] == 'E') {         /* E+020 der Laufzeit -> E+20     */
            c[k++] = b[i++];
            c[k++] = b[i];
            if (b[i + 1] == '0' && b[i + 2] && b[i + 3])
                i++;
        } else
            c[k++] = b[i];
    c[k] = 0;
    return bstr(c, o);
}
static HRESULT cystr(__int64 v, u32 lc, u32 fl, VAR *o)
{
    char b[32], s[8];
    u32 h, l, r, i, n = sizeof(b), k;
    BOOL neg = v < 0;
    if (neg)
        v = -v;
    h = ((u32 *)&v)[1];
    l = (u32)v;
    loc(lc, fl, LOCALE_SDECIMAL, s, sizeof(s), ".");
    b[--n] = 0;
    for (i = k = 0; h || l || i < 5; i++) {     /* 64 Bit durch 10        */
        r = h % 10;
        h /= 10;
        {
            u32 a = (r << 16) | (l >> 16), c;
            c = ((a % 10) << 16) | (l & 0xFFFF);
            l = ((a / 10) << 16) | (c / 10);
            r = c % 10;
        }
        if (i == 4 && k)
            b[--n] = s[0];
        if (r || k || i >= 4) {
            b[--n] = (char)('0' + r);
            k = 1;
        }
    }
    if (neg)
        b[--n] = '-';
    return bstr(b + n, o);
}
static BOOL is_num(u8 c) { return c >= '0' && c <= '9'; }
static BOOL is_let(u8 c) { return (c | 32) >= 'a' && (c | 32) <= 'z' || c >= 0xC0; }
static void ansi(const WCHAR *w, char *b, int n)
{
    if (!WideCharToMultiByte(CP_ACP, 0, w, -1, b, n, 0, 0))
        b[n - 1] = 0;
}
/* Zahl im Format des Landes: Leerzeichen, Vorzeichen vorn oder hinten,
   Klammern, Waehrung, Tausenderpunkte, Exponent, &H und &O */
static HRESULT str_num(const WCHAR *w, u32 lc, u32 fl, double *d)
{
    char b[128], o[140], dec[8], th[8], cur[8], *p = b;
    int k = 1, dig = 0, neg = 0, par = 0, pt = 0, n;
    if (!w)
        return TYPEMIS;
    ansi(w, b, sizeof(b));
    b[sizeof(b) - 1] = 0;
    loc(lc, fl, LOCALE_SDECIMAL, dec, sizeof(dec), ".");
    loc(lc, fl, LOCALE_STHOUSAND, th, sizeof(th), ",");
    loc(lc, fl, LOCALE_SCURRENCY, cur, sizeof(cur), "$");
    n = lstrlenA(cur);
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '&' && ((p[1] | 32) == 'h' || (p[1] | 32) == 'o')) {
        u32 v = 0, base = (p[1] | 32) == 'h' ? 16 : 8, c;
        for (p += 2; *p && *p != ' '; p++, dig++) {
            c = is_num(*p) ? *p - '0' : (*p | 32) - 'a' + 10;
            if (c >= base || dig > 10)
                return TYPEMIS;
            v = v * base + c;
        }
        *d = (double)(long)v;
        return dig ? S_OK : TYPEMIS;
    }
    for (; *p; p++) {
        if (is_num(*p)) {
            if (dig && p[-1] == ' ' && (u8)th[0] != 0xA0)
                return TYPEMIS;
            o[k++] = *p;
            dig++;
        } else if (*p == dec[0] && !pt) {
            o[k++] = '.';
            pt = 1;
        } else if ((*p == '-' || *p == '+') && !neg) {
            neg = *p == '-' ? 2 : 1;
        } else if (*p == '(' && !par && !dig)
            par = 1;
        else if (*p == ')' && par == 1)
            par = 2;
        else if (n && CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, p, n, cur, n) == 2)
            p += n - 1;
        else if (th[0] && (*p == th[0] || (u8)th[0] == 0xA0 && *p == ' ') && dig && !pt)
            ;
        else if ((*p | 32) == 'e' && dig && (is_num(p[1]) || (p[1] == '-' || p[1] == '+') && is_num(p[2]))) {
            o[k++] = 'e';
            o[k++] = *++p;
            while (is_num(p[1]))
                o[k++] = *++p;
        } else if (*p != ' ' && *p != '\t')
            return TYPEMIS;
        if (k > 130)
            return OVERFL;
    }
    if (!dig || par == 1)
        return TYPEMIS;
    o[k] = 0;
    o[0] = neg == 2 || par ? '-' : '+';
    if (!crt())
        return E_OUTOFMEMORY;
    *d = stod(o, 0);
    return S_OK;
}

/* ---- Datum: Tage seit dem 30.12.1899, Uhrzeit als Bruchteil ------------------------ */
static long days(int y, int m, int d)
{
    if (m < 3)
        y--, m += 12;
    return 365L * y + y / 4 - y / 100 + y / 400 + (153 * m - 457) / 5 + d - 693900L;
}
static void ymd(long n, SYSTEMTIME *t)
{
    long z = n + 693899L, y = z / 366, r;       /* Jahr beginnt im Maerz  */
#define JAHRE(y) (365L * (y) + (y) / 4 - (y) / 100 + (y) / 400)
    while (JAHRE(y + 1) <= z)
        y++;
    z -= JAHRE(y);
    r = (5 * z + 2) / 153;
    t->wDay = (WORD)(z - (153 * r + 2) / 5 + 1);
    t->wMonth = (WORD)(r < 10 ? r + 3 : r - 9);
    t->wYear = (WORD)(y + (r >= 10));
    t->wDayOfWeek = (WORD)((n + 7000006L) % 7);
}
static double betrag(double d) { return d < 0 ? -d : d; }
OL_(185) OL int WINAPI VariantTimeToSystemTime(double d, SYSTEMTIME *t)
{
    __int64 i;
    double f;
    long n, s;
    if (!(d > -657435.0 && d < 2958466.0))
        return FALSE;
    f = d - 0.5;
    if (d < 0)
        f = d + 0.5;
    d2i(&f, &i);                        /* ganzer Teil zur Null hin       */
    n = (long)i;
    if (betrag((double)n) > betrag(d))
        n += d < 0 ? 1 : -1;
    if (betrag(d) - betrag((double)n) >= 1.0)
        n += d < 0 ? -1 : 1;
    f = betrag(d - (double)n) * 86400.0;
    d2i(&f, &i);
    s = (long)i;
    if (s >= 86400L) {
        s = 0;
        n++;
    }
    ymd(n, t);
    t->wHour = (WORD)(s / 3600);
    t->wMinute = (WORD)(s / 60 % 60);
    t->wSecond = (WORD)(s % 60);
    t->wMilliseconds = 0;
    return TRUE;
}
OL_(184) OL int WINAPI SystemTimeToVariantTime(SYSTEMTIME *t, double *d)
{
    long n;
    double f;
    int y = t->wYear;
    if (y < 30)
        y += 2000;
    else if (y < 100)
        y += 1900;
    if (y > 9999 || t->wMonth < 1 || t->wMonth > 12 || t->wDay > 31 || t->wHour > 23 || t->wMinute > 59 ||
        t->wSecond > 59)
        return FALSE;
    n = days(y, t->wMonth, t->wDay);
    f = (double)(t->wHour * 3600L + t->wMinute * 60 + t->wSecond) / 86400.0;
    *d = n < 0 ? (double)n - f : (double)n + f;
    return TRUE;
}
OL_(13) OL int WINAPI VariantTimeToDosDateTime(double d, u16 *dd, u16 *dt)
{
    SYSTEMTIME t;
    if (!VariantTimeToSystemTime(d, &t) || t.wYear < 1980 || t.wYear > 2099)
        return FALSE;
    *dd = (u16)(t.wDay | t.wMonth << 5 | (t.wYear - 1980) << 9);
    *dt = (u16)(t.wSecond / 2 | t.wMinute << 5 | t.wHour << 11);
    return TRUE;
}
OL_(14) OL int WINAPI DosDateTimeToVariantTime(u16 dd, u16 dt, double *d)
{
    SYSTEMTIME t;
    t.wDay = dd & 31;
    t.wMonth = dd >> 5 & 15;
    t.wYear = (dd >> 9) + 1980;
    t.wSecond = (dt & 31) * 2;
    t.wMinute = dt >> 5 & 63;
    t.wHour = dt >> 11;
    return t.wYear <= 2099 && SystemTimeToVariantTime(&t, d);
}
static HRESULT datestr(double d, u32 lc, u32 fl, VAR *o)
{
    SYSTEMTIME t;
    char b[100];
    int n = 0;
    BOOL day, tim;
    if (!VariantTimeToSystemTime(d, &t))
        return E_INVALIDARG;
    lc = lc ? lc : LOCALE_USER_DEFAULT;
    tim = t.wHour || t.wMinute || t.wSecond;
    day = !(d > -1.0 && d < 1.0);
    if (fl & DATEONLY)
        day = 1, tim = 0;
    if (fl & TIMEONLY)
        day = 0;
    if (day)
    {                                   /* zwei Stellen nur 1930-2029     */
        char f[40], g[44];
        int i, k;
        loc(lc, fl, LOCALE_SSHORTDATE, f, sizeof(f), "M/d/yyyy");
        for (i = k = 0; f[i]; i++) {
            g[k++] = f[i];
            if (f[i] == 'y' && f[i + 1] == 'y' && f[i + 2] != 'y' && (!i || f[i - 1] != 'y') &&
                (t.wYear < 1930 || t.wYear > 2029))
                g[k++] = 'y', g[k++] = 'y';
        }
        g[k] = 0;
        n = GetDateFormatA(lc, 0, &t, g, b, 60);
    }
    if (day && !n) {                    /* vor 1601 kennt sie nichts      */
        char o[4], s[8];
        loc(lc, fl, LOCALE_IDATE, o, sizeof(o), "0");
        loc(lc, fl, LOCALE_SDATE, s, sizeof(s), "/");
        n = wsprintfA(b, "%u%s%u%s%u", o[0] == '0' ? t.wMonth : o[0] == '1' ? t.wDay : t.wYear, s,
                      o[0] == '1' ? t.wMonth : o[0] == '0' ? t.wDay : t.wMonth, s, o[0] == '2' ? t.wDay : t.wYear) + 1;
    }
    if (tim || !day) {
        if (n)
            b[n - 1] = ' ';
        GetTimeFormatA(lc, 0, &t, 0, b + n, 40);
    }
    return bstr(b, o);
}
/* Datum lesen: Zahlen und Monatsname in der Folge des Landes, Uhrzeit mit
   Doppelpunkten, AM/PM */
static HRESULT str_date(const WCHAR *w, u32 lc, u32 fl, double *d)
{
    char b[100], m[40], am[12], pm[12], *p = b, *q;
    int v[3], nv = 0, h[3], nh = 0, mon = 0, mpos = 0, ap = 0, i, k, l, year4 = -1;
    SYSTEMTIME t;
    if (!w)
        return TYPEMIS;
    ansi(w, b, sizeof(b));
    b[sizeof(b) - 1] = 0;
    loc(lc, fl, LOCALE_S1159, am, sizeof(am), "AM");
    loc(lc, fl, LOCALE_S2359, pm, sizeof(pm), "PM");
    h[1] = h[2] = v[2] = 0;
    while (*p) {
        if (is_num(*p)) {
            for (k = l = 0; is_num(*p) && l < 5; p++, l++)
                k = k * 10 + *p - '0';
            if (l == 5)
                return TYPEMIS;
            for (q = p; *q == ' '; q++)
                ;
            if (*q == ':' && nh < 2 || nh && p - l > b && p[-l - 1] == ':') {
                if (nh == 3)
                    return TYPEMIS;
                h[nh++] = k;
            } else if (nv < 3) {
                if (l > 2 || k > 31)
                    year4 = nv;
                v[nv++] = k;
            } else
                return TYPEMIS;
        } else if (is_let(*p)) {
            for (q = p; is_let(*q); q++)
                ;
            l = q - p;
            if (nh && (l == lstrlenA(am) && CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, p, l, am, l) == 2 ||
                       l <= 2 && (*p | 32) == 'a'))
                ap = 1;
            else if (nh && (l == lstrlenA(pm) && CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, p, l, pm, l) == 2 ||
                            l <= 2 && (*p | 32) == 'p'))
                ap = 2;
            else {
                if (l < 3 || mon)
                    return TYPEMIS;
                for (k = 0; k < 24 && !mon; k++) {
                    loc(k < 12 ? lc : 0x409, fl, LOCALE_SMONTHNAME1 + k % 12, m, sizeof(m), "?");
                    if (lstrlenA(m) >= l && CompareStringA(LOCALE_USER_DEFAULT, NORM_IGNORECASE, p, l, m, l) == 2)
                        mon = k % 12 + 1;
                }
                if (!mon)
                    return TYPEMIS;
                mpos = nv;
            }
            p = q;
        } else if (*p == ' ' || *p == '.' || *p == '/' || *p == '-' || *p == ',' || *p == ':')
            p++;
        else
            return TYPEMIS;
    }
    if (nh == 1 || nh && (h[0] > 23 || h[1] > 59 || h[2] > 59 || ap && h[0] > 12) || !nh && !nv ||
        nv == 1 && !mon || nv + (mon != 0) > 3)
        return TYPEMIS;
    if (ap && h[0] == 12)
        h[0] = 0;
    GetLocalTime(&t);
    if (nv) {
        char o[4];
        loc(lc, fl, LOCALE_IDATE, o, sizeof(o), "0");
        k = o[0] - '0';                 /* 0 MTJ, 1 TMJ, 2 JMT            */
        if (mon) {                      /* Monat als Wort: Tag und Jahr   */
            i = nv == 2 && year4 == 0 ? 1 : 0;
            t.wMonth = (WORD)mon;
            t.wDay = (WORD)v[i];
            if (nv == 2)
                t.wYear = (WORD)v[!i];
            else if (year4 == 0)
                t.wYear = (WORD)v[0], t.wDay = 1;
            (void)mpos;
        } else {
            if (nv == 3 && year4 == 0)
                k = 2;
            else if (nv == 3 && year4 == 2 && k == 2)
                k = 0;
            i = nv == 3 && k == 2;
            t.wMonth = (WORD)v[k == 1 ? 1 : i];
            t.wDay = (WORD)v[k == 1 ? 0 : i + 1];
            if (nv == 3)
                t.wYear = (WORD)v[k == 2 ? 0 : 2];
            if (t.wMonth > 12 && t.wDay <= 12) {
                i = t.wMonth;
                t.wMonth = t.wDay;
                t.wDay = (WORD)i;
            }
        }
        if (t.wYear < 100)
            t.wYear += t.wYear < 30 ? 2000 : 1900;
        if (t.wMonth < 1 || t.wMonth > 12 || t.wDay < 1 ||
            t.wDay > days(t.wYear + t.wMonth / 12, t.wMonth % 12 + 1, 1) - days(t.wYear, t.wMonth, 1))
            return TYPEMIS;
    } else {
        t.wYear = 1899;
        t.wMonth = 12;
        t.wDay = 30;
    }
    t.wHour = (WORD)(nh ? h[0] + (ap == 2 ? 12 : 0) : 0);
    t.wMinute = (WORD)(nh ? h[1] : 0);
    t.wSecond = (WORD)(nh ? h[2] : 0);
    if (fl & TIMEONLY)
        t.wYear = 1899, t.wMonth = 12, t.wDay = 30;
    if (fl & DATEONLY)
        t.wHour = t.wMinute = t.wSecond = 0;
    return SystemTimeToVariantTime(&t, d) ? S_OK : TYPEMIS;
}

/* ---- Umwandeln ------------------------------------------------------------------- */
static HRESULT str_bool(const WCHAR *w, u32 lc, u32 fl, u16 *b)
{
    char s[20];
    double d;
    HRESULT r;
    if (!w)
        return TYPEMIS;
    ansi(w, s, sizeof(s));
    s[19] = 0;
    if (!lstrcmpiA(s, "True") || !lstrcmpiA(s, "#TRUE#") || !lstrcmpiA(s, "Wahr"))
        *b = 0xFFFF;
    else if (!lstrcmpiA(s, "False") || !lstrcmpiA(s, "#FALSE#") || !lstrcmpiA(s, "Falsch"))
        *b = 0;
    else {
        if ((r = str_num(w, lc, fl, &d)) < 0)
            return r;
        *b = d != 0 ? 0xFFFF : 0;
    }
    return S_OK;
}
/* s ohne BYREF und Feld -> *o der Art vt */
static HRESULT conv(const VAR *s, u16 vt, u32 lc, u32 fl, VAR *o)
{
    double d = 0;
    __int64 i = 0;
    long lo = 0, hi = 0;
    int isint = 1;                      /* i gilt, sonst d                */
    HRESULT r;
    VAR t;
    char b[16];
    o->vt = vt;
    o->u.l[0] = o->u.l[1] = 0;
    if (s->vt == vt)
        return VariantCopy(o, s);
    if (vt == T_NULL && s->vt != T_ERROR)
        return S_OK;
    if (vt == T_EMPTY || vt == T_NULL || vt == T_ERROR)
        return TYPEMIS;
    switch (s->vt) {
    case T_EMPTY:
        if (vt == T_BSTR)
            return bstr("", o);
        if (vt == T_DISP || vt == T_UNK)
            return TYPEMIS;
        return vt == T_DEC || !vt_size(vt) ? BADTYPE : S_OK;
    case T_NULL: case T_ERROR:
        return TYPEMIS;
    case T_I2:                 i = *(short *)&s->u; break;
    case T_I4: case T_INT:     i = *(long *)&s->u; break;
    case T_I1:                 i = *(signed char *)&s->u; break;
    case T_UI1:                i = *(u8 *)&s->u; break;
    case T_UI2:                i = *(u16 *)&s->u; break;
    case T_UI4: case T_UINT:   i = *(u32 *)&s->u; break;
    case T_BOOL:
        i = *(short *)&s->u ? -1 : 0;
        if (vt == T_BSTR && (fl & (ALPHABOOL | LOCALBOOL)))
            return bstr((fl & LOCALBOOL) && PRIMARYLANGID(LANGIDFROMLCID(lc ? lc : GetUserDefaultLCID())) == LANG_GERMAN ?
                        (i ? "Wahr" : "Falsch") : i ? "True" : "False", o);
        if (vt == T_UI1 || vt == T_UI2 || vt == T_UI4 || vt == T_UINT) {
            o->u.l[0] = (u32)i;
            return S_OK;
        }
        break;
    case T_R4:                 d = *(float *)&s->u; isint = 0; break;
    case T_R8: case T_DATE:    d = *(double *)&s->u; isint = 0; break;
    case T_CY:
        i2d((__int64 *)&s->u, &d);
        d /= 10000.0;
        isint = 0;
        break;
    case T_BSTR:
        if (vt == T_BOOL)
            return str_bool(s->u.p, lc, fl, (u16 *)&o->u);
        if (vt == T_DATE)
            return str_date(s->u.p, lc, fl, (double *)&o->u);
        if (vt == T_DISP || vt == T_UNK)
            return TYPEMIS;
        if ((r = str_num(s->u.p, lc, fl, &d)) < 0)
            return r;
        isint = 0;
        break;
    case T_UNK: case T_DISP:
        if (vt == T_UNK || vt == T_DISP) {
            static const GID disp = { 0x20400, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
            static const GID unk = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
            if (!s->u.p)
                return S_OK;
            return C3(s->u.p, 0, vt == T_UNK ? &unk : &disp, &o->u.p) < 0 ? TYPEMIS : S_OK;
        }
        if (s->vt == T_UNK || !s->u.p)
            return TYPEMIS;
        t.vt = 0;                       /* Standardeigenschaft            */
        if (disp_value(s->u.p, lc, &t) < 0)
            return TYPEMIS;
        r = t.vt == T_DISP || t.vt == T_UNK || t.vt & 0xF000 ? TYPEMIS : conv(&t, vt, lc, fl, o);
        VariantClear(&t);
        return r;
    default:
        return BADTYPE;
    }
    if (isint)
        i2d(&i, &d);
    switch (vt) {
    case T_BOOL:
        *(u16 *)&o->u = d != 0 ? 0xFFFF : 0;
        return S_OK;
    case T_R4:
        if (d > 3.40282357e38 || d < -3.40282357e38)
            return OVERFL;
        *(float *)&o->u = (float)d;
        return S_OK;
    case T_R8:
        *(double *)&o->u = d;
        return S_OK;
    case T_DATE:
        if (!(d > -657435.0 && d < 2958466.0))
            return OVERFL;
        *(double *)&o->u = d;
        return S_OK;
    case T_CY:
        d *= 10000.0;
        if (!(d > -9.2233720368547758e18 && d < 9.2233720368547758e18))
            return OVERFL;
        d2i(&d, (__int64 *)&o->u);
        return S_OK;
    case T_BSTR:
        if (s->vt == T_DATE)
            return datestr(d, lc, fl, o);
        if (s->vt == T_CY)
            return cystr(*(__int64 *)&s->u, lc, fl, o);
        if (!isint)
            return r8str(d, s->vt == T_R4 ? "%.7G" : "%.15G", lc, fl, o);
        wsprintfA(b, s->vt == T_UI4 || s->vt == T_UINT ? "%lu" : "%ld", (u32)i);
        return bstr(b, o);
    case T_I2:  lo = -32768L; hi = 32767; break;
    case T_I1:  lo = -128; hi = 127; break;
    case T_UI1: hi = 255; break;
    case T_UI2: hi = 65535L; break;
    case T_I4: case T_INT:
        if (!(d >= -2147483648.5 && d < 2147483647.5))
            return OVERFL;
        break;
    case T_UI4: case T_UINT:
        if (isint)
            break;                      /* negative Zahlen Bit fuer Bit   */
        if (!(d >= -0.5 && d < 4294967295.5))
            return OVERFL;
        break;
    case T_DISP: case T_UNK:
        return TYPEMIS;
    default:
        return BADTYPE;
    }
    if (hi && !(d >= lo - 0.5 && d < hi + 0.5))
        return OVERFL;
    if (!isint)
        d2i(&d, &i);
    if (hi && (i < lo || i > hi))
        return OVERFL;
    o->u.l[0] = (u32)i;
    return S_OK;
}
OL_(147) OL HRESULT WINAPI VariantChangeTypeEx(VAR *d, VAR *s, LCID lc, u16 fl, u16 vt)
{
    VAR t, o;
    HRESULT r;
    if (!d || !s)
        return E_INVALIDARG;
    if (vt & T_BYREF)
        return BADTYPE;
    if (s->vt == vt)
        return VariantCopy(d, s);
    t.vt = 0;
    if (s->vt & T_BYREF) {
        if ((r = VariantCopyInd(&t, s)) < 0)
            return r;
        s = &t;
    }
    if ((s->vt ^ vt) & T_ARRAY || s->vt & T_ARRAY && s->vt != vt)
        r = TYPEMIS;
    else if ((r = conv(s, vt, lc, fl, &o)) >= 0) {
        if ((r = VariantClear(d)) >= 0)
            *d = o;
        else
            VariantClear(&o);
    }
    VariantClear(&t);
    return r;
}
OL_(12) OL HRESULT WINAPI VariantChangeType(VAR *d, VAR *s, u16 fl, u16 vt)
{
    return VariantChangeTypeEx(d, s, LOCALE_USER_DEFAULT, fl, vt);
}

/* ---- Var...From... ------------------------------------------------------------------
   V1/V2 ein Wert mit 4/8 Byte, V3/V4 dasselbe mit Land und Schaltern (zu und
   von Text), V5 Objekt mit Land. tools/w32exp.py liest die Zeilen mit */
static HRESULT one(u16 from, u32 a, u32 b, u32 lc, u32 fl, u16 to, void *out)
{
    VAR s, o;
    HRESULT r;
    if (!out)
        return E_INVALIDARG;
    s.vt = from;
    s.u.l[0] = a;
    s.u.l[1] = b;
    if (from == T_BOOL && to == T_BSTR && !(fl & LOCALBOOL))
        fl |= ALPHABOOL;
    if ((r = conv(&s, to, lc, fl, &o)) >= 0)
        cpy(out, &o.u, vt_size(to));
    return r;
}
#define V1(n, name, from, to) HRESULT WINAPI name(u32 a, void *o) { return one(from, a, 0, 0, 0, to, o); }
#define V2(n, name, from, to) HRESULT WINAPI name(u32 a, u32 b, void *o) { return one(from, a, b, 0, 0, to, o); }
#define V3(n, name, from, to) HRESULT WINAPI name(u32 a, u32 lc, u32 fl, void *o) { return one(from, a, 0, lc, fl, to, o); }
#define V4(n, name, from, to) HRESULT WINAPI name(u32 a, u32 b, u32 lc, u32 fl, void *o) { return one(from, a, b, lc, fl, to, o); }
#define V5(n, name, from, to) HRESULT WINAPI name(u32 a, u32 lc, void *o) { return one(from, a, 0, lc, 0, to, o); }
V1(48, VarI2FromUI1, T_UI1, T_I2)
V1(49, VarI2FromI4, T_I4, T_I2)
V1(50, VarI2FromR4, T_R4, T_I2)
V2(51, VarI2FromR8, T_R8, T_I2)
V2(52, VarI2FromCy, T_CY, T_I2)
V2(53, VarI2FromDate, T_DATE, T_I2)
V3(54, VarI2FromStr, T_BSTR, T_I2)
V5(55, VarI2FromDisp, T_DISP, T_I2)
V1(56, VarI2FromBool, T_BOOL, T_I2)
V1(58, VarI4FromUI1, T_UI1, T_I4)
V1(59, VarI4FromI2, T_I2, T_I4)
V1(60, VarI4FromR4, T_R4, T_I4)
V2(61, VarI4FromR8, T_R8, T_I4)
V2(62, VarI4FromCy, T_CY, T_I4)
V2(63, VarI4FromDate, T_DATE, T_I4)
V3(64, VarI4FromStr, T_BSTR, T_I4)
V5(65, VarI4FromDisp, T_DISP, T_I4)
V1(66, VarI4FromBool, T_BOOL, T_I4)
V1(68, VarR4FromUI1, T_UI1, T_R4)
V1(69, VarR4FromI2, T_I2, T_R4)
V1(70, VarR4FromI4, T_I4, T_R4)
V2(71, VarR4FromR8, T_R8, T_R4)
V2(72, VarR4FromCy, T_CY, T_R4)
V2(73, VarR4FromDate, T_DATE, T_R4)
V3(74, VarR4FromStr, T_BSTR, T_R4)
V5(75, VarR4FromDisp, T_DISP, T_R4)
V1(76, VarR4FromBool, T_BOOL, T_R4)
V1(78, VarR8FromUI1, T_UI1, T_R8)
V1(79, VarR8FromI2, T_I2, T_R8)
V1(80, VarR8FromI4, T_I4, T_R8)
V1(81, VarR8FromR4, T_R4, T_R8)
V2(82, VarR8FromCy, T_CY, T_R8)
V2(83, VarR8FromDate, T_DATE, T_R8)
V3(84, VarR8FromStr, T_BSTR, T_R8)
V5(85, VarR8FromDisp, T_DISP, T_R8)
V1(86, VarR8FromBool, T_BOOL, T_R8)
V1(88, VarDateFromUI1, T_UI1, T_DATE)
V1(89, VarDateFromI2, T_I2, T_DATE)
V1(90, VarDateFromI4, T_I4, T_DATE)
V1(91, VarDateFromR4, T_R4, T_DATE)
V2(92, VarDateFromR8, T_R8, T_DATE)
V2(93, VarDateFromCy, T_CY, T_DATE)
V3(94, VarDateFromStr, T_BSTR, T_DATE)
V5(95, VarDateFromDisp, T_DISP, T_DATE)
V1(96, VarDateFromBool, T_BOOL, T_DATE)
V1(98, VarCyFromUI1, T_UI1, T_CY)
V1(99, VarCyFromI2, T_I2, T_CY)
V1(100, VarCyFromI4, T_I4, T_CY)
V1(101, VarCyFromR4, T_R4, T_CY)
V2(102, VarCyFromR8, T_R8, T_CY)
V2(103, VarCyFromDate, T_DATE, T_CY)
V3(104, VarCyFromStr, T_BSTR, T_CY)
V5(105, VarCyFromDisp, T_DISP, T_CY)
V1(106, VarCyFromBool, T_BOOL, T_CY)
V3(108, VarBstrFromUI1, T_UI1, T_BSTR)
V3(109, VarBstrFromI2, T_I2, T_BSTR)
V3(110, VarBstrFromI4, T_I4, T_BSTR)
V3(111, VarBstrFromR4, T_R4, T_BSTR)
V4(112, VarBstrFromR8, T_R8, T_BSTR)
V4(113, VarBstrFromCy, T_CY, T_BSTR)
V4(114, VarBstrFromDate, T_DATE, T_BSTR)
V3(115, VarBstrFromDisp, T_DISP, T_BSTR)
V3(116, VarBstrFromBool, T_BOOL, T_BSTR)
V1(118, VarBoolFromUI1, T_UI1, T_BOOL)
V1(119, VarBoolFromI2, T_I2, T_BOOL)
V1(120, VarBoolFromI4, T_I4, T_BOOL)
V1(121, VarBoolFromR4, T_R4, T_BOOL)
V2(122, VarBoolFromR8, T_R8, T_BOOL)
V2(123, VarBoolFromDate, T_DATE, T_BOOL)
V2(124, VarBoolFromCy, T_CY, T_BOOL)
V3(125, VarBoolFromStr, T_BSTR, T_BOOL)
V5(126, VarBoolFromDisp, T_DISP, T_BOOL)
V1(130, VarUI1FromI2, T_I2, T_UI1)
V1(131, VarUI1FromI4, T_I4, T_UI1)
V1(132, VarUI1FromR4, T_R4, T_UI1)
V2(133, VarUI1FromR8, T_R8, T_UI1)
V2(134, VarUI1FromCy, T_CY, T_UI1)
V2(135, VarUI1FromDate, T_DATE, T_UI1)
V3(136, VarUI1FromStr, T_BSTR, T_UI1)
V5(137, VarUI1FromDisp, T_DISP, T_UI1)
V1(138, VarUI1FromBool, T_BOOL, T_UI1)
