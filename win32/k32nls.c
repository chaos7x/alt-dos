/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Zeichensaetze, Sprache, Vergleich, Datum und Zahl.
 * Codepages 1252, 437 und 850 (Tabellen aus Python erzeugt); Unicode ohne
 * eigene Tabellen nur, was darin vorkommt. docs/WIN32S.md.
 */
#include "k32.h"

/* 80h-FFh */
static const u16 t1252[128] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    0x00A0, 0x00A1, 0x00A2, 0x00A3, 0x00A4, 0x00A5, 0x00A6, 0x00A7,
    0x00A8, 0x00A9, 0x00AA, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x00AF,
    0x00B0, 0x00B1, 0x00B2, 0x00B3, 0x00B4, 0x00B5, 0x00B6, 0x00B7,
    0x00B8, 0x00B9, 0x00BA, 0x00BB, 0x00BC, 0x00BD, 0x00BE, 0x00BF,
    0x00C0, 0x00C1, 0x00C2, 0x00C3, 0x00C4, 0x00C5, 0x00C6, 0x00C7,
    0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CC, 0x00CD, 0x00CE, 0x00CF,
    0x00D0, 0x00D1, 0x00D2, 0x00D3, 0x00D4, 0x00D5, 0x00D6, 0x00D7,
    0x00D8, 0x00D9, 0x00DA, 0x00DB, 0x00DC, 0x00DD, 0x00DE, 0x00DF,
    0x00E0, 0x00E1, 0x00E2, 0x00E3, 0x00E4, 0x00E5, 0x00E6, 0x00E7,
    0x00E8, 0x00E9, 0x00EA, 0x00EB, 0x00EC, 0x00ED, 0x00EE, 0x00EF,
    0x00F0, 0x00F1, 0x00F2, 0x00F3, 0x00F4, 0x00F5, 0x00F6, 0x00F7,
    0x00F8, 0x00F9, 0x00FA, 0x00FB, 0x00FC, 0x00FD, 0x00FE, 0x00FF,
};
static const u16 t437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};
static const u16 t850[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00F8, 0x00A3, 0x00D8, 0x00D7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x00AE, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x00C1, 0x00C2, 0x00C0,
    0x00A9, 0x2563, 0x2551, 0x2557, 0x255D, 0x00A2, 0x00A5, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x00E3, 0x00C3,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x00A4,
    0x00F0, 0x00D0, 0x00CA, 0x00CB, 0x00C8, 0x0131, 0x00CD, 0x00CE,
    0x00CF, 0x2518, 0x250C, 0x2588, 0x2584, 0x00A6, 0x00CC, 0x2580,
    0x00D3, 0x00DF, 0x00D4, 0x00D2, 0x00F5, 0x00D5, 0x00B5, 0x00FE,
    0x00DE, 0x00DA, 0x00DB, 0x00D9, 0x00FD, 0x00DD, 0x00AF, 0x00B4,
    0x00AD, 0x00B1, 0x2017, 0x00BE, 0x00B6, 0x00A7, 0x00F7, 0x00B8,
    0x00B0, 0x00A8, 0x00B7, 0x00B9, 0x00B3, 0x00B2, 0x25A0, 0x00A0,
};

static u32 oemcp = 437;
static LCID lcid = 0x409;

const u16 *cp_tab(u32 cp)
{
    switch (cp) {
    case CP_ACP: case CP_THREAD_ACP: case 1252: return t1252;
    case CP_OEMCP: return oemcp == 850 ? t850 : t437;
    case 437: return t437;
    case 850: return t850;
    }
    return 0;
}
u16 a2w(u8 c) { return c < 0x80 ? c : t1252[c - 0x80]; }
/* -> Zeichen in der Codepage; fehlt es, der Grundbuchstabe, sonst '?' */
static int find(u16 w, const u16 *t)
{
    int i;
    if (w < 0x80)
        return w;
    for (i = 0; i < 128; i++)
        if (t[i] == w)
            return i + 0x80;
    return -1;
}
static const char base_c0[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
int w2a(u16 w, const u16 *t)
{
    int c = find(w, t);
    if (c >= 0)
        return c;
    if (w >= 0xC0 && w <= 0xFF)
        return base_c0[w - 0xC0];
    switch (w) {
    case 0x2018: case 0x2019: case 0xB4: return '\'';
    case 0x201C: case 0x201D: case 0x201E: return '"';
    case 0x2013: case 0x2014: return '-';
    case 0x2022: return 7;
    case 0xA0: return ' ';
    }
    return '?';
}
u16 up_w(u16 c)
{
    if (c < 0x80)
        return c >= 'a' && c <= 'z' ? c - 32 : c;
    if (c >= 0xE0 && c <= 0xFE)
        return c == 0xF7 ? c : c - 32;
    switch (c) {
    case 0xFF: return 0x178;
    case 0x153: case 0x161: return c - 1;
    case 0x17E: return 0x17D;
    }
    if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2)
        return c - 32;
    return c;
}
u16 lo_w(u16 c)
{
    if (c < 0x80)
        return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c >= 0xC0 && c <= 0xDE)
        return c == 0xD7 ? c : c + 32;
    switch (c) {
    case 0x178: return 0xFF;
    case 0x152: case 0x160: return c + 1;
    case 0x17D: return 0x17E;
    }
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2)
        return c + 32;
    return c;
}
static u16 ctype1(u16 c)
{
    u16 r = 0;
    if (c < 0x20 || c == 0x7F || (c >= 0x80 && c < 0xA0))
        return C1_CNTRL | (c >= 9 && c <= 13 ? C1_SPACE : 0) | (c == 9 ? C1_BLANK : 0);
    if (c == ' ' || c == 0xA0)
        return C1_SPACE | C1_BLANK;
    if (c >= '0' && c <= '9')
        return C1_DIGIT | C1_XDIGIT;
    if (up_w(c) != c || c == 0xDF || c == 0x192)
        r = C1_LOWER | C1_ALPHA;
    else if (lo_w(c) != c)
        r = C1_UPPER | C1_ALPHA;
    else if (c < 0x2000 && c >= 0x100)
        r = C1_ALPHA;
    else
        r = C1_PUNCT;
    if ((c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
        r |= C1_XDIGIT;
    return r;
}

/* ---- Codepages -------------------------------------------------------------- */
K32 UINT WINAPI GetACP(void) { return 1252; }
K32 UINT WINAPI GetOEMCP(void) { return oemcp; }
K32 BOOL WINAPI IsValidCodePage(UINT cp) { return cp_tab(cp) != 0 && cp > 3; }
K32 BOOL WINAPI IsDBCSLeadByte(BYTE c) { (void)c; return FALSE; }
K32 BOOL WINAPI IsDBCSLeadByteEx(UINT cp, BYTE c) { (void)cp; (void)c; return FALSE; }
K32 BOOL WINAPI GetCPInfo(UINT cp, LPCPINFO i)
{
    if (!cp_tab(cp))
        return fail(ERROR_INVALID_PARAMETER);
    mset(i, 0, sizeof(*i));
    i->MaxCharSize = 1;
    i->DefaultChar[0] = '?';
    return TRUE;
}
K32 int WINAPI MultiByteToWideChar(UINT cp, DWORD fl, LPCSTR s, int n, LPWSTR d, int m)
{
    const u16 *t = cp_tab(cp);
    int i;
    (void)fl;
    if (!t || !s || !n || (m && !d)) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (n < 0)
        n = slen(s) + 1;
    if (!m)
        return n;
    if (m < n) {
        err(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    for (i = 0; i < n; i++)
        d[i] = (u8)s[i] < 0x80 ? s[i] : t[(u8)s[i] - 0x80];
    return n;
}
K32 int WINAPI WideCharToMultiByte(UINT cp, DWORD fl, LPCWSTR s, int n, LPSTR d, int m,
                                   LPCCH def, LPBOOL used)
{
    const u16 *t = cp_tab(cp);
    int i, c;
    (void)fl;
    if (!t || !s || !n || (m && !d)) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (used)
        *used = FALSE;
    if (n < 0)
        n = lstrlenW(s) + 1;
    if (!m)
        return n;
    if (m < n) {
        err(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    for (i = 0; i < n; i++) {
        c = find(s[i], t);
        if (c < 0) {
            c = def ? (u8)*def : w2a(s[i], t);
            if (used && (def || c == '?'))
                *used = TRUE;
        }
        d[i] = (char)c;
    }
    return n;
}

/* ---- Vergleich und Abbildung -------------------------------------------------- */
/* Gewicht wie bei Windows: Satzzeichen, Ziffern, Buchstaben; Akzente erst,
   wenn sonst alles gleich ist, danach klein vor gross */
struct key { const char *s; u32 n; u8 more; };  /* more: 2. Buchstabe von ss, ae */
static u32 weight(struct key *k)        /* Grund << 16 | Akzent << 8 | gross */
{
    u16 w, u;
    u32 up;
    if (k->more) {
        w = k->more;
        k->more = 0;
        return ((u32)w + 0x200) << 16;
    }
    if (!k->n)
        return 0;
    k->n--;
    w = a2w(*k->s++);
    u = up_w(w);
    up = u == w && lo_w(w) != w;
    if (u < 0x80)
        return (u32)(u >= 'A' && u <= 'Z' ? u + 0x200 : u >= '0' && u <= '9' ? u + 0x180 : u + 1) << 16 | up;
    if (w == 0xDF) {
        k->more = 'S';
        return (u32)('S' + 0x200) << 16; /* gleich ss */
    }
    if (u == 0xC6 || u == 0x152) {
        k->more = 'E';
        return (u32)((u == 0xC6 ? 'A' : 'O') + 0x200) << 16 | 0x100 | up;
    }
    if (u >= 0xC0 && u <= 0xDD && u != 0xD7)
        return (u32)(base_c0[u - 0xC0] + 0x200) << 16 | (u32)((u & 15) + 2) << 8 | up;
    if (u == 0x160 || u == 0x17D || u == 0x178)
        return (u32)((u == 0x160 ? 'S' : u == 0x178 ? 'Y' : 'Z') + 0x200) << 16 | 0x1F00 | up;
    return (u32)(u < 0x100 ? u : 0x100 + (u & 0x7F)) << 16 | up;
}
K32 int WINAPI CompareStringA(LCID l, DWORD fl, LPCSTR a, int na, LPCSTR b, int nb)
{
    struct key x, y;
    u32 p, q;
    int sec = 0, cas = 0;
    (void)l;
    if (!a || !b) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    x.s = a; x.n = na < 0 ? slen(a) : na; x.more = 0;
    y.s = b; y.n = nb < 0 ? slen(b) : nb; y.more = 0;
    for (;;) {
        do
            p = weight(&x);
        while (p && (fl & NORM_IGNORESYMBOLS) && p >> 16 < 0x180);
        do
            q = weight(&y);
        while (q && (fl & NORM_IGNORESYMBOLS) && q >> 16 < 0x180);
        if (p >> 16 != q >> 16)
            return p >> 16 < q >> 16 ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
        if (!p && !q)
            break;
        if (!sec)
            sec = (int)(p >> 8 & 0xFF) - (int)(q >> 8 & 0xFF);
        if (!cas)
            cas = (int)(p & 1) - (int)(q & 1);
    }
    if (fl & NORM_IGNORENONSPACE)
        sec = 0;
    if (fl & NORM_IGNORECASE)
        cas = 0;
    if (!sec)
        sec = cas;
    return sec < 0 ? CSTR_LESS_THAN : sec ? CSTR_GREATER_THAN : CSTR_EQUAL;
}
/* Unicode-Fassungen: ueber die ANSI-Fassung, soweit es Zeichen dort gibt */
static char *narrow(LPCWSTR s, int *n)
{
    char *b;
    int i, k = *n < 0 ? lstrlenW(s) : *n;
    if (!(b = HeapAlloc(heap0, 0, k + 1)))
        return 0;
    for (i = 0; i < k; i++)
        b[i] = (char)w2a(s[i], t1252);
    b[k] = 0;
    *n = k;
    return b;
}
K32 int WINAPI CompareStringW(LCID l, DWORD fl, LPCWSTR a, int na, LPCWSTR b, int nb)
{
    char *x, *y;
    int r = 0;
    if (!a || !b) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    x = narrow(a, &na);
    y = narrow(b, &nb);
    if (x && y)
        r = CompareStringA(l, fl, x, na, y, nb);
    HeapFree(heap0, 0, x);
    HeapFree(heap0, 0, y);
    return r;
}
static int map(DWORD fl, u16 (*get)(const void *, int), const void *s, int n,
               void (*put)(void *, int, u16), void *d, int m)
{
    int i;
    u16 c;
    if (fl & LCMAP_SORTKEY) {           /* Bytes: Grund, 1, Akzent, 1, Gross */
        struct key k;
        u8 *o = d;
        int pass, len = 0;
        u32 w;
        char *t = HeapAlloc(heap0, 0, n + 1);
        if (!t)
            return 0;
        for (i = 0; i < n; i++)
            t[i] = (char)w2a(get(s, i), t1252);
        while (n && !t[n - 1])
            n--;
#define OUT(v) { if (len < m) o[len] = (u8)(v); len++; }
        for (pass = 0; pass < 3; pass++) {
            k.s = t; k.n = n; k.more = 0;
            while ((w = weight(&k)) != 0)
                if (pass == 0) {
                    OUT((w >> 24) + 2);
                    OUT((w >> 16 & 0xFF) < 2 ? 2 : w >> 16);
                } else if (pass == 1 && !(fl & NORM_IGNORENONSPACE)) {
                    OUT((w >> 8 & 0xFF) + 2);
                } else if (pass == 2 && !(fl & NORM_IGNORECASE))
                    OUT((w & 1) + 2);
            OUT(pass < 2 ? 1 : 0);
        }
        HeapFree(heap0, 0, t);
        if (m && len > m) {
            err(ERROR_INSUFFICIENT_BUFFER);
            return 0;
        }
        return len;
    }
    if (!m)
        return n;
    if (m < n) {
        err(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    for (i = 0; i < n; i++) {
        c = get(s, i);
        put(d, i, fl & LCMAP_UPPERCASE ? up_w(c) : fl & LCMAP_LOWERCASE ? lo_w(c) : c);
    }
    return n;
}
static u16 g_a(const void *s, int i) { return a2w(((const u8 *)s)[i]); }
static u16 g_w(const void *s, int i) { return ((const u16 *)s)[i]; }
static void p_a(void *d, int i, u16 c) { ((char *)d)[i] = (char)w2a(c, t1252); }
static void p_w(void *d, int i, u16 c) { ((u16 *)d)[i] = c; }
K32 int WINAPI LCMapStringA(LCID l, DWORD fl, LPCSTR s, int n, LPSTR d, int m)
{
    (void)l;
    return map(fl, g_a, s, n < 0 ? slen(s) + 1 : n, p_a, d, m);
}
K32 int WINAPI LCMapStringW(LCID l, DWORD fl, LPCWSTR s, int n, LPWSTR d, int m)
{
    (void)l;
    return map(fl, g_w, s, n < 0 ? lstrlenW(s) + 1 : n, p_w, d, m);
}
static BOOL ctypes(DWORD t, u16 (*get)(const void *, int), const void *s, int n, u16 *o)
{
    int i;
    u16 c;
    for (i = 0; i < n; i++) {
        c = ctype1(get(s, i));
        if (t == CT_CTYPE2)
            c = c & C1_ALPHA ? C2_LEFTTORIGHT : c & C1_DIGIT ? C2_EUROPENUMBER :
                c & C1_SPACE ? C2_WHITESPACE : c & C1_CNTRL ? 0 : C2_OTHERNEUTRAL;
        else if (t == CT_CTYPE3)
            c = c & C1_ALPHA ? C3_ALPHA : c & C1_PUNCT ? C3_SYMBOL : 0;
        else if (t != CT_CTYPE1)
            return fail(ERROR_INVALID_PARAMETER);
        *o++ = c;
    }
    return TRUE;
}
K32 BOOL WINAPI GetStringTypeExA(LCID l, DWORD t, LPCSTR s, int n, LPWORD o)
{
    (void)l;
    return ctypes(t, g_a, s, n < 0 ? slen(s) + 1 : n, o);
}
K32 BOOL WINAPI GetStringTypeA(LCID l, DWORD t, LPCSTR s, int n, LPWORD o)
{
    return GetStringTypeExA(l, t, s, n, o);
}
K32 BOOL WINAPI GetStringTypeW(DWORD t, LPCWCH s, int n, LPWORD o)
{
    return ctypes(t, g_w, s, n < 0 ? lstrlenW(s) + 1 : n, o);
}
K32 BOOL WINAPI GetStringTypeExW(LCID l, DWORD t, LPCWCH s, int n, LPWORD o)
{
    (void)l;
    return GetStringTypeW(t, s, n, o);
}

/* ---- Sprache ------------------------------------------------------------------- */
K32 LCID WINAPI GetUserDefaultLCID(void) { return lcid; }
K32 LCID WINAPI GetSystemDefaultLCID(void) { return lcid; }
K32 LCID WINAPI GetThreadLocale(void) { return lcid; }
K32 BOOL WINAPI SetThreadLocale(LCID l) { (void)l; return TRUE; }
K32 LANGID WINAPI GetUserDefaultLangID(void) { return (LANGID)lcid; }
K32 LANGID WINAPI GetSystemDefaultLangID(void) { return (LANGID)lcid; }
K32 LCID WINAPI ConvertDefaultLocale(LCID l) { return l & 0x3FF ? (l >> 10 ? l : l | 0x400) : lcid; }
K32 BOOL WINAPI IsValidLocale(LCID l, DWORD f)
{
    (void)f;
    return (l & 0x3FF) == 7 || (l & 0x3FF) == 9;
}

static const char *const day_de[] = { "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag",
    "Samstag", "Sonntag" };
static const char *const day_en[] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
    "Saturday", "Sunday" };
static const char *const mon_de[] = { "Januar", "Februar", "M\xE4rz", "April", "Mai", "Juni", "Juli",
    "August", "September", "Oktober", "November", "Dezember" };
static const char *const mon_en[] = { "January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December" };
/* aus WIN.INI [intl], wenn die Sprache die des Benutzers ist */
static const struct { u16 t; const char *ini, *de, *en; } loc[] = {
    { LOCALE_SLIST, "sList", ";", "," },
    { LOCALE_IMEASURE, "iMeasure", "0", "1" },
    { LOCALE_SDECIMAL, "sDecimal", ",", "." },
    { LOCALE_STHOUSAND, "sThousand", ".", "," },
    { LOCALE_IDIGITS, "iDigits", "2", "2" },
    { LOCALE_ILZERO, "iLzero", "1", "1" },
    { LOCALE_SCURRENCY, "sCurrency", "DM", "$" },
    { LOCALE_SMONDECIMALSEP, "sDecimal", ",", "." },
    { LOCALE_SMONTHOUSANDSEP, "sThousand", ".", "," },
    { LOCALE_ICURRDIGITS, "iCurrDigits", "2", "2" },
    { LOCALE_ICURRENCY, "iCurrency", "3", "0" },
    { LOCALE_INEGCURR, "iNegCurr", "8", "0" },
    { LOCALE_SDATE, "sDate", ".", "/" },
    { LOCALE_STIME, "sTime", ":", ":" },
    { LOCALE_SSHORTDATE, "sShortDate", "dd.MM.yyyy", "M/d/yy" },
    { LOCALE_SLONGDATE, "sLongDate", "dddd, d. MMMM yyyy", "dddd, MMMM dd, yyyy" },
    { LOCALE_ITIME, "iTime", "1", "0" },
    { LOCALE_ITLZERO, "iTLZero", "1", "0" },
    { LOCALE_S1159, "s1159", "", "AM" },
    { LOCALE_S2359, "s2359", "", "PM" },
    { LOCALE_ILANGUAGE, 0, "0407", "0409" },
    { LOCALE_SLANGUAGE, 0, "Deutsch (Deutschland)", "English (United States)" },
    { LOCALE_SENGLANGUAGE, 0, "German", "English" },
    { LOCALE_SABBREVLANGNAME, 0, "DEU", "ENU" },
    { LOCALE_SNATIVELANGNAME, 0, "Deutsch", "English" },
    { LOCALE_ICOUNTRY, 0, "49", "1" },
    { LOCALE_SCOUNTRY, 0, "Deutschland", "United States" },
    { LOCALE_SENGCOUNTRY, 0, "Germany", "United States" },
    { LOCALE_SABBREVCTRYNAME, 0, "DEU", "USA" },
    { LOCALE_SNATIVECTRYNAME, 0, "Deutschland", "United States" },
    { LOCALE_IDEFAULTLANGUAGE, 0, "0407", "0409" },
    { LOCALE_IDEFAULTCOUNTRY, 0, "49", "1" },
    { LOCALE_IDEFAULTCODEPAGE, 0, "850", "437" },
    { LOCALE_IDEFAULTANSICODEPAGE, 0, "1252", "1252" },
    { LOCALE_SNATIVEDIGITS, 0, "0123456789", "0123456789" },
    { LOCALE_SGROUPING, 0, "3;0", "3;0" },
    { LOCALE_SMONGROUPING, 0, "3;0", "3;0" },
    { LOCALE_SINTLSYMBOL, 0, "DEM", "USD" },
    { LOCALE_IINTLCURRDIGITS, 0, "2", "2" },
    { LOCALE_SPOSITIVESIGN, 0, "", "" },
    { LOCALE_SNEGATIVESIGN, 0, "-", "-" },
    { LOCALE_ICALENDARTYPE, 0, "1", "1" },
    { LOCALE_IFIRSTDAYOFWEEK, 0, "0", "6" },
    { LOCALE_IFIRSTWEEKOFYEAR, 0, "2", "0" },
};
int WINAPI GetLocaleInfoA(LCID l, LCTYPE t, LPSTR d, int n);
/* Bild der Uhrzeit aus iTime, iTLZero und sTime, wie die Systemsteuerung es
   einstellt */
static void time_pic(LCID l, u32 fl, char *b)
{
    char h[4], z[4], s[8];
    u32 k = 0, o = fl & LOCALE_NOUSEROVERRIDE;
    char c;
    GetLocaleInfoA(l, LOCALE_ITIME | o, h, sizeof(h));
    GetLocaleInfoA(l, LOCALE_ITLZERO | o, z, sizeof(z));
    if (!GetLocaleInfoA(l, LOCALE_STIME | o, s, sizeof(s)))
        scpy(s, ":", 2);
    c = h[0] == '1' ? 'H' : 'h';
    b[k++] = c;
    if (z[0] == '1')
        b[k++] = c;
    scpy(b + k, s, 8);
    k += slen(s);
    b[k++] = 'm';
    b[k++] = 'm';
    scpy(b + k, s, 8);
    k += slen(s);
    b[k++] = 's';
    b[k++] = 's';
    b[k] = 0;
    if (c == 'h')
        scpy(b + k, " tt", 4);
}
/* Stellen im Datumsbild: 'd', 'M', 'y' */
static u32 pic_n(const char *b, char c)
{
    u32 n = 0;
    while (*b && *b != c)
        b++;
    while (b[n] == c)
        n++;
    return n;
}
static char pic_ord(const char *b)      /* 0 MTJ, 1 TMJ, 2 JMT            */
{
    for (; *b; b++)
        if (*b == 'M' || *b == 'd' || *b == 'y')
            return *b == 'M' ? '0' : *b == 'd' && pic_n(b, 'd') < 3 ? '1' : *b == 'y' ? '2' : pic_ord(b + pic_n(b, 'd'));
    return '1';
}
static BOOL german(LCID l) { return ((l & 0x3FF ? l : lcid) & 0x3FF) == 7; }

K32 int WINAPI GetLocaleInfoA(LCID l, LCTYPE t, LPSTR d, int n)
{
    BOOL de = german(l), user = !(t & LOCALE_NOUSEROVERRIDE) && (!(l & 0x3FF) || (l & 0xFFFF) == lcid);
    char b[80];
    const char *s = 0;
    u32 i, k;
    t &= 0xFFFF;
    if (t >= LOCALE_SDAYNAME1 && t < LOCALE_SDAYNAME1 + 7)
        s = (de ? day_de : day_en)[t - LOCALE_SDAYNAME1];
    else if (t >= LOCALE_SABBREVDAYNAME1 && t < LOCALE_SABBREVDAYNAME1 + 7)
        s = scpy(b, (de ? day_de : day_en)[t - LOCALE_SABBREVDAYNAME1], de ? 3 : 4);
    else if (t >= LOCALE_SMONTHNAME1 && t < LOCALE_SMONTHNAME1 + 12)
        s = (de ? mon_de : mon_en)[t - LOCALE_SMONTHNAME1];
    else if (t >= LOCALE_SABBREVMONTHNAME1 && t < LOCALE_SABBREVMONTHNAME1 + 12)
        s = scpy(b, (de ? mon_de : mon_en)[t - LOCALE_SABBREVMONTHNAME1], 4);
    else if (t == LOCALE_SMONTHNAME13 || t == LOCALE_SABBREVMONTHNAME13)
        s = "";
    else if (t == LOCALE_STIMEFORMAT) {
        time_pic(l, user ? 0 : LOCALE_NOUSEROVERRIDE, b);
        s = b;
    } else if (t == LOCALE_IDATE || t == LOCALE_ILDATE || t == LOCALE_ICENTURY || t == LOCALE_IDAYLZERO ||
               t == LOCALE_IMONLZERO) {
        GetLocaleInfoA(l, (t == LOCALE_ILDATE ? LOCALE_SLONGDATE : LOCALE_SSHORTDATE) |
                       (user ? 0 : LOCALE_NOUSEROVERRIDE), b, sizeof(b));
        b[0] = t == LOCALE_IDATE || t == LOCALE_ILDATE ? pic_ord(b) :
               t == LOCALE_ICENTURY ? '0' + (pic_n(b, 'y') > 2) :
               '0' + (pic_n(b, t == LOCALE_IDAYLZERO ? 'd' : 'M') > 1);
        b[1] = 0;
        s = b;
    } else
        for (i = 0; i < sizeof(loc) / sizeof(loc[0]); i++)
            if (loc[i].t == t) {
                s = de ? loc[i].de : loc[i].en;
                if (user && loc[i].ini) {
                    GetProfileStringA("intl", loc[i].ini, s, b, sizeof(b));
                    s = b;
                }
                break;
            }
    if (!s) {
        err(ERROR_INVALID_FLAGS);
        return 0;
    }
    k = slen(s) + 1;
    if (!n)
        return k;
    if ((u32)n < k) {
        err(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    scpy(d, s, n);
    return k;
}
K32 int WINAPI GetLocaleInfoW(LCID l, LCTYPE t, LPWSTR d, int n)
{
    char b[80];
    int k = GetLocaleInfoA(l, t, b, sizeof(b));
    return k ? MultiByteToWideChar(CP_ACP, 0, b, k, d, n) : 0;
}

/* Wochentag aus dem Datum, 0 = Montag: wDayOfWeek zaehlt wie bei Windows
   nicht, manche Programme lassen es leer */
static u32 wday(const SYSTEMTIME *t)
{
    static const u8 add[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    u32 y = t->wYear - (t->wMonth < 3), m = t->wMonth ? (t->wMonth - 1U) % 12 : 0;
    return (y + y / 4 - y / 100 + y / 400 + add[m] + t->wDay + 6) % 7;
}
/* Bild wie "dddd, d. MMMM yyyy" oder "HH:mm:ss tt" fuellen */
static int picture(LCID l, const SYSTEMTIME *t, const char *f, BOOL date, char *d, int n)
{
    char o[160], v[40];
    u32 k = 0, c, r, x;
    BOOL de = german(l);
    while (*f && k < sizeof(o) - 42) {
        if (*f == '\'') {
            for (f++; *f && k < sizeof(o) - 42; ) {
                if (*f == '\'') {
                    if (f[1] != '\'')
                        break;
                    f++;
                }
                o[k++] = *f++;
            }
            if (*f)
                f++;
            continue;
        }
        for (r = 1; f[r] == *f; r++)
            ;
        c = *f;
        v[0] = 0;
        x = 0xFFFFFFFFUL;
        if (date) {
            if (c == 'd') {
                if (r < 3)
                    x = t->wDay;
                else
                    GetLocaleInfoA(l, (r == 3 ? LOCALE_SABBREVDAYNAME1 : LOCALE_SDAYNAME1) +
                                   wday(t), v, sizeof(v));
            } else if (c == 'M') {
                if (r < 3)
                    x = t->wMonth;
                else
                    GetLocaleInfoA(l, (r == 3 ? LOCALE_SABBREVMONTHNAME1 : LOCALE_SMONTHNAME1) +
                                   t->wMonth - 1, v, sizeof(v));
            } else if (c == 'y') {
                if (r > 2) {
                    ord_name(v, t->wYear);
                    mcpy(v, v + 1, slen(v));
                } else
                    x = t->wYear % 100;
            } else if (c == 'g')
                ;
            else {
                o[k++] = (char)c;
                f++;
                continue;
            }
        } else {
            if (c == 'H')
                x = t->wHour;
            else if (c == 'h')
                x = t->wHour % 12 ? t->wHour % 12 : 12;
            else if (c == 'm')
                x = t->wMinute;
            else if (c == 's')
                x = t->wSecond;
            else if (c == 't') {
                GetLocaleInfoA(l, t->wHour < 12 ? LOCALE_S1159 : LOCALE_S2359, v, sizeof(v));
                if (r == 1)
                    v[1] = 0;
            } else {
                o[k++] = (char)c;
                f++;
                continue;
            }
        }
        if (x != 0xFFFFFFFFUL) {
            c = 0;
            if (x > 9 || r > 1)
                v[c++] = (char)('0' + x / 10);
            v[c++] = (char)('0' + x % 10);
            v[c] = 0;
        }
        scpy(o + k, v, sizeof(v));
        k += slen(v);
        f += r;
    }
    (void)de;
    o[k++] = 0;
    if (!n)
        return k;
    if ((u32)n < k) {
        err(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    mcpy(d, o, k);
    return k;
}
K32 int WINAPI GetDateFormatA(LCID l, DWORD fl, const SYSTEMTIME *t, LPCSTR f, LPSTR d, int n)
{
    SYSTEMTIME now;
    char b[80];
    if (!t) {
        GetLocalTime(&now);
        t = &now;
    }
    if (!f) {
        GetLocaleInfoA(l, (fl & DATE_LONGDATE ? LOCALE_SLONGDATE : LOCALE_SSHORTDATE) |
                       (fl & LOCALE_NOUSEROVERRIDE), b, sizeof(b));
        f = b;
    }
    return picture(l, t, f, TRUE, d, n);
}
/* Teile aus dem Bild nehmen, samt dem Trenner davor. f darf b sein       */
static const char *time_cut(const char *f, u32 fl, char *b, u32 max)
{
    u32 k = 0, sep = 0;                 /* sep: Laenge nach dem letzten Teil */
    BOOL q = FALSE;
    for (; *f && k < max - 1; f++) {
        char c = *f;
        if (c == '\'')
            q = !q;
        if (!q && (c == 's' && (fl & (TIME_NOSECONDS | TIME_NOMINUTESORSECONDS)) ||
                   c == 'm' && (fl & TIME_NOMINUTESORSECONDS) ||
                   c == 't' && (fl & TIME_NOTIMEMARKER))) {
            k = sep;
            continue;
        }
        if (c == 'h' && !q && (fl & TIME_FORCE24HOURFORMAT))
            c = 'H';
        b[k++] = c;
        if (!q && (c == 'h' || c == 'H' || c == 'm' || c == 's' || c == 't'))
            sep = k;
    }
    b[k] = 0;
    return b;
}
K32 int WINAPI GetTimeFormatA(LCID l, DWORD fl, const SYSTEMTIME *t, LPCSTR f, LPSTR d, int n)
{
    SYSTEMTIME now;
    char b[80];
    if (!t) {
        GetLocalTime(&now);
        t = &now;
    }
    if (!f) {
        time_pic(!(l & 0x3FF) || (l & 0xFFFF) == lcid ? 0 : l,
                 (fl & LOCALE_NOUSEROVERRIDE) | (!(l & 0x3FF) || (l & 0xFFFF) == lcid ? 0 : LOCALE_NOUSEROVERRIDE), b);
        f = b;
    }
    if (fl & (TIME_NOSECONDS | TIME_NOMINUTESORSECONDS | TIME_NOTIMEMARKER | TIME_FORCE24HOURFORMAT))
        f = time_cut(f, fl, b, sizeof(b));
    return picture(l, t, f, FALSE, d, n);
}

void nls_init(void)
{
    const char *l = env_get("LANG");
    u32 land;
    SysInfo();
    if (INFO->oemcp == 850)             /* aktive Codepage                */
        oemcp = 850;
    land = GetProfileIntA("intl", "iCountry", 49);
    lcid = land == 49 ? 0x407 : land == 43 ? 0xC07 : land == 41 ? 0x807 : land == 44 ? 0x809 : 0x409;
    if (l && (l[0] | 32) == 'e' && lcid != 0x809)
        lcid = 0x409;
}
