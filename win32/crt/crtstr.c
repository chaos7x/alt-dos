/* SPDX-License-Identifier: GPL-2.0-or-later */
/* CRTDLL.DLL (Win32s): Speicher, Zeichenketten, Zeichenarten - crt.h */
#include "crt.h"

/* ---- Speicher ------------------------------------------------------------------ */
extern void copy_up(void *d, const void *s, u32 n);
#pragma aux copy_up = "mov eax,ecx" "shr ecx,2" "rep movsd" "mov ecx,eax" "and ecx,3" "rep movsb" \
    __parm [__edi] [__esi] [__ecx] __modify [__eax];
extern void copy_down(void *d, const void *s, u32 n);
#pragma aux copy_down = "std" "mov eax,ecx" "and ecx,3" "dec edi" "dec esi" "rep movsb" \
    "sub edi,3" "sub esi,3" "mov ecx,eax" "shr ecx,2" "rep movsd" "cld" \
    __parm [__edi] [__esi] [__ecx] __modify [__eax];
extern void fill(void *d, int c, u32 n);
#pragma aux fill = "mov ah,al" "mov edx,eax" "shl eax,16" "mov ax,dx" "mov edx,ecx" "shr ecx,2" \
    "rep stosd" "mov ecx,edx" "and ecx,3" "rep stosb" \
    __parm [__edi] [__eax] [__ecx] __modify [__eax __edx];

CRT void *C memmove(void *d, const void *s, unsigned n)
{
    if ((u32)d - (u32)s >= n)           /* davor oder ohne Ueberlappung   */
        copy_up(d, s, n);
    else
        copy_down((u8 *)d + n, (const u8 *)s + n, n);
    return d;
}
CRT void *C memcpy(void *d, const void *s, unsigned n) { return memmove(d, s, n); }
CRT void *C memset(void *d, int c, unsigned n) { fill(d, c, n); return d; }
CRT int C memcmp(const void *a, const void *b, unsigned n)
{
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x < *y ? -1 : 1;
    return 0;
}
CRT void *C memchr(const void *a, int c, unsigned n)
{
    const u8 *x = a;
    for (; n; n--, x++)
        if (*x == (u8)c)
            return (void *)x;
    return 0;
}
CRT void *C _memccpy(void *d, const void *s, int c, unsigned n)
{
    u8 *x = d;
    const u8 *y = s;
    while (n--)
        if ((*x++ = *y++) == (u8)c)
            return x;
    return 0;
}
CRT int C _memicmp(const void *a, const void *b, unsigned n)
{
    const u8 *x = a, *y = b;
    int r;
    for (; n; n--, x++, y++)
        if ((r = tolower(*x) - tolower(*y)) != 0)
            return r;
    return 0;
}
CRT void C _swab(char *s, char *d, int n)
{
    for (n >>= 1; n > 0; n--, s += 2, d += 2) {
        char c = s[0];
        d[0] = s[1];
        d[1] = c;
    }
}

/* ---- Zeichenketten --------------------------------------------------------------- */
CRT unsigned C strlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return p - s;
}
CRT char *C strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++) != 0)
        ;
    return r;
}
CRT char *C strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
CRT char *C strncpy(char *d, const char *s, unsigned n)
{
    char *r = d;
    for (; n && *s; n--)
        *d++ = *s++;
    while (n--)
        *d++ = 0;
    return r;
}
CRT char *C strncat(char *d, const char *s, unsigned n)
{
    char *r = d;
    d += strlen(d);
    for (; n && *s; n--)
        *d++ = *s++;
    *d = 0;
    return r;
}
CRT int C strncmp(const char *a, const char *b, unsigned n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b)
            return (u8)*a < (u8)*b ? -1 : 1;
        if (!*a)
            break;
    }
    return 0;
}
CRT int C strcmp(const char *a, const char *b) { return strncmp(a, b, 0xFFFFFFFFUL); }
CRT int C _strnicmp(const char *a, const char *b, unsigned n)
{
    int r;
    for (; n; n--, a++, b++) {
        if ((r = tolower((u8)*a) - tolower((u8)*b)) != 0)
            return r;
        if (!*a)
            break;
    }
    return 0;
}
CRT int C _stricmp(const char *a, const char *b) { return _strnicmp(a, b, 0xFFFFFFFFUL); }
CRT int C _strcmpi(const char *a, const char *b) { return _stricmp(a, b); }
CRT int C strcoll(const char *a, const char *b) { return strcmp(a, b); }
CRT int C _stricoll(const char *a, const char *b) { return _stricmp(a, b); }
CRT unsigned C strxfrm(char *d, const char *s, unsigned n)
{
    unsigned l = strlen(s);
    if (n)
        strncpy(d, s, n);
    return l;
}
CRT char *C strchr(const char *s, int c)
{
    for (; *s != (char)c; s++)
        if (!*s)
            return 0;
    return (char *)s;
}
CRT char *C strrchr(const char *s, int c)
{
    const char *p = s + strlen(s);
    for (; *p != (char)c; p--)
        if (p == s)
            return 0;
    return (char *)p;
}
CRT unsigned C strspn(const char *s, const char *m)
{
    const char *p = s;
    while (*p && strchr(m, *p))
        p++;
    return p - s;
}
CRT unsigned C strcspn(const char *s, const char *m)
{
    const char *p = s;
    while (*p && !strchr(m, *p))
        p++;
    return p - s;
}
CRT char *C strpbrk(const char *s, const char *m)
{
    s += strcspn(s, m);
    return *s ? (char *)s : 0;
}
CRT char *C strstr(const char *s, const char *m)
{
    unsigned n = strlen(m);
    for (; ; s++) {
        if (!strncmp(s, m, n))
            return (char *)s;
        if (!*s)
            return 0;
    }
}
CRT char *C strtok(char *s, const char *m)
{
    struct per *p = per();
    if (!s && !(s = p->tok))
        return 0;
    s += strspn(s, m);
    if (!*s)
        return p->tok = 0;
    if ((p->tok = strpbrk(s, m)) != 0)
        *p->tok++ = 0;
    return s;
}
CRT char *C _strdup(const char *s)
{
    char *p = s ? malloc(strlen(s) + 1) : 0;
    return p ? strcpy(p, s) : 0;
}
CRT char *C _strlwr(char *s) { char *p = s; for (; *p; p++) *p = (char)tolower((u8)*p); return s; }
CRT char *C _strupr(char *s) { char *p = s; for (; *p; p++) *p = (char)toupper((u8)*p); return s; }
CRT char *C _strrev(char *s)
{
    char *a = s, *b = s + strlen(s), c;
    while (a < --b) {
        c = *a;
        *a++ = *b;
        *b = c;
    }
    return s;
}
CRT char *C _strset(char *s, int c) { char *p = s; for (; *p; p++) *p = (char)c; return s; }
CRT char *C _strnset(char *s, int c, unsigned n)
{
    char *p = s;
    for (; n && *p; n--)
        *p++ = (char)c;
    return s;
}
CRT char *C _strinc(const char *s) { return (char *)s + 1; }
CRT char *C _strdec(const char *a, const char *s) { return s > a ? (char *)s - 1 : 0; }
CRT char *C _strninc(const char *s, unsigned n) { return (char *)s + n; }
CRT unsigned C _strnextc(const char *s) { return (u8)*s; }
CRT unsigned C _strncnt(const char *s, unsigned n)
{
    unsigned i;
    for (i = 0; i < n && s[i]; i++)
        ;
    return i;
}
CRT char *C _strspnp(const char *s, const char *m) { s += strspn(s, m); return *s ? (char *)s : 0; }

/* ---- Zeichenarten: im "C"-Bereich nur ASCII ---------------------------------------- */
CRTD u16 _ctype[257];
CRTD u16 *_pctype_dll = _ctype + 1;
CRTD int __mb_cur_max_dll = 1;
void str_init(void)
{
    int c;
    for (c = 0; c < 128; c++) {
        u16 m = 0;
        if (c < 32 || c == 127) m |= _CN;
        if ((c >= 9 && c <= 13) || c == 32) m |= _SP;
        if (c == 9 || c == 32) m |= _BL;
        if (c >= '0' && c <= '9') m |= _DI | _HX;
        if (c >= 'A' && c <= 'Z') m |= _UP;
        if (c >= 'a' && c <= 'z') m |= _LO;
        if ((c | 32) >= 'a' && (c | 32) <= 'f') m |= _HX;
        if (c > 32 && c < 127 && !(m & (_DI | _UP | _LO))) m |= _PU;
        if (c == 9) m &= ~_BL;          /* wie dort: Tabulator nur _SPACE */
        ctab[c + 1] = m;
    }
}
CRT int C _isctype(int c, int m) { return (unsigned)(c + 1) < 257 ? ctab[c + 1] & m : 0; }
#define T(n, m) CRT int C n(int c) { return _isctype(c, m); }
T(isalpha, _UP | _LO)
T(isupper, _UP)
T(islower, _LO)
T(isdigit, _DI)
T(isxdigit, _HX)
T(isspace, _SP)
T(ispunct, _PU)
T(isalnum, _UP | _LO | _DI)
T(isprint, _BL | _PU | _UP | _LO | _DI)
T(isgraph, _PU | _UP | _LO | _DI)
T(iscntrl, _CN)
CRT int C isleadbyte(int c) { (void)c; return 0; }
CRT int C __isascii(int c) { return (unsigned)c < 128; }
CRT int C __toascii(int c) { return c & 127; }
CRT int C __iscsymf(int c) { return c == '_' || isalpha(c); }
CRT int C __iscsym(int c) { return c == '_' || isalnum(c); }
CRT int C toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
CRT int C tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
CRT int C _toupper(int c) { return c - 32; }
CRT int C _tolower(int c) { return c + 32; }

/* ---- Mehrbyte-Zeichen: bei uns immer eins ------------------------------------------- */
CRT int C mblen(const char *s, unsigned n) { return !s || !*s || !n ? 0 : 1; }
CRT int C mbtowc(u16 *w, const char *s, unsigned n)
{
    if (!s || !n)
        return 0;
    if (w)
        MultiByteToWideChar(CP_ACP, 0, s, 1, (LPWSTR)w, 1);
    return *s ? 1 : 0;
}
CRT int C wctomb(char *s, u16 w)
{
    if (!s)
        return 0;
    return WideCharToMultiByte(CP_ACP, 0, (LPWSTR)&w, 1, s, 1, 0, 0) ? 1 : -1;
}
CRT unsigned C mbstowcs(u16 *d, const char *s, unsigned n)
{
    unsigned i;
    if (!d)
        return strlen(s);
    for (i = 0; i < n; i++)
        if (!mbtowc(d + i, s + i, 1)) {
            d[i] = 0;
            break;
        }
    return i;
}
CRT unsigned C wcstombs(char *d, const u16 *s, unsigned n)
{
    unsigned i;
    if (!d)
        return wcslen(s);
    for (i = 0; i < n; i++) {
        wctomb(d + i, s[i]);
        if (!s[i])
            break;
    }
    return i;
}
CRTD u8 _mbctype[257];
CRT int C _ismbblead(unsigned c) { (void)c; return 0; }
CRT int C _ismbbtrail(unsigned c) { (void)c; return 0; }
CRT unsigned C _mbclen(const char *s) { (void)s; return 1; }
CRT char *C _mbsinc(const char *s) { return (char *)s + 1; }
CRT char *C _mbsdec(const char *a, const char *s) { return s > a ? (char *)s - 1 : 0; }
CRT unsigned C _mbsnextc(const char *s) { return (u8)*s; }
CRT unsigned C _mbslen(const char *s) { return strlen(s); }
CRT unsigned C _mbstrlen(const char *s) { return strlen(s); }
CRT char *C _mbscpy(char *d, const char *s) { return strcpy(d, s); }
CRT char *C _mbscat(char *d, const char *s) { return strcat(d, s); }
CRT char *C _mbsncpy(char *d, const char *s, unsigned n) { return strncpy(d, s, n); }
CRT char *C _mbsnbcpy(char *d, const char *s, unsigned n) { return strncpy(d, s, n); }
CRT int C _mbscmp(const char *a, const char *b) { return strcmp(a, b); }
CRT int C _mbsicmp(const char *a, const char *b) { return _stricmp(a, b); }
CRT int C _mbsncmp(const char *a, const char *b, unsigned n) { return strncmp(a, b, n); }
CRT int C _mbsnicmp(const char *a, const char *b, unsigned n) { return _strnicmp(a, b, n); }
CRT int C _mbsnbcmp(const char *a, const char *b, unsigned n) { return strncmp(a, b, n); }
CRT int C _mbsnbicmp(const char *a, const char *b, unsigned n) { return _strnicmp(a, b, n); }
CRT char *C _mbschr(const char *s, unsigned c) { return strchr(s, c); }
CRT char *C _mbsrchr(const char *s, unsigned c) { return strrchr(s, c); }
CRT char *C _mbsstr(const char *s, const char *m) { return strstr(s, m); }
CRT char *C _mbstok(char *s, const char *m) { return strtok(s, m); }
CRT char *C _mbspbrk(const char *s, const char *m) { return strpbrk(s, m); }
CRT unsigned C _mbsspn(const char *s, const char *m) { return strspn(s, m); }
CRT unsigned C _mbscspn(const char *s, const char *m) { return strcspn(s, m); }
CRT char *C _mbslwr(char *s) { return _strlwr(s); }
CRT char *C _mbsupr(char *s) { return _strupr(s); }
CRT char *C _mbsdup(const char *s) { return _strdup(s); }

/* ---- 16-Bit-Zeichen -------------------------------------------------------------------- */
CRT unsigned C wcslen(const u16 *s)
{
    const u16 *p = s;
    while (*p)
        p++;
    return p - s;
}
CRT u16 *C wcscpy(u16 *d, const u16 *s)
{
    u16 *r = d;
    while ((*d++ = *s++) != 0)
        ;
    return r;
}
CRT u16 *C wcscat(u16 *d, const u16 *s) { wcscpy(d + wcslen(d), s); return d; }
CRT u16 *C wcsncpy(u16 *d, const u16 *s, unsigned n)
{
    u16 *r = d;
    for (; n && *s; n--)
        *d++ = *s++;
    while (n--)
        *d++ = 0;
    return r;
}
CRT u16 *C wcsncat(u16 *d, const u16 *s, unsigned n)
{
    u16 *r = d;
    d += wcslen(d);
    for (; n && *s; n--)
        *d++ = *s++;
    *d = 0;
    return r;
}
CRT int C wcsncmp(const u16 *a, const u16 *b, unsigned n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b)
            return *a < *b ? -1 : 1;
        if (!*a)
            break;
    }
    return 0;
}
CRT int C wcscmp(const u16 *a, const u16 *b) { return wcsncmp(a, b, 0xFFFFFFFFUL); }
static u16 wlow(u16 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
CRT int C _wcsnicmp(const u16 *a, const u16 *b, unsigned n)
{
    int r;
    for (; n; n--, a++, b++) {
        if ((r = wlow(*a) - wlow(*b)) != 0)
            return r;
        if (!*a)
            break;
    }
    return 0;
}
CRT int C _wcsicmp(const u16 *a, const u16 *b) { return _wcsnicmp(a, b, 0xFFFFFFFFUL); }
CRT u16 *C wcschr(const u16 *s, u16 c)
{
    for (; *s != c; s++)
        if (!*s)
            return 0;
    return (u16 *)s;
}
CRT u16 *C wcsrchr(const u16 *s, u16 c)
{
    const u16 *p = s + wcslen(s);
    for (; *p != c; p--)
        if (p == s)
            return 0;
    return (u16 *)p;
}
CRT unsigned C wcsspn(const u16 *s, const u16 *m)
{
    const u16 *p = s;
    while (*p && wcschr(m, *p))
        p++;
    return p - s;
}
CRT unsigned C wcscspn(const u16 *s, const u16 *m)
{
    const u16 *p = s;
    while (*p && !wcschr(m, *p))
        p++;
    return p - s;
}
CRT u16 *C wcspbrk(const u16 *s, const u16 *m) { s += wcscspn(s, m); return *s ? (u16 *)s : 0; }
CRT u16 *C wcsstr(const u16 *s, const u16 *m)
{
    unsigned n = wcslen(m);
    for (; ; s++) {
        if (!wcsncmp(s, m, n))
            return (u16 *)s;
        if (!*s)
            return 0;
    }
}
CRT u16 *C _wcsdup(const u16 *s)
{
    u16 *p = s ? malloc((wcslen(s) + 1) * 2) : 0;
    return p ? wcscpy(p, s) : 0;
}
CRT u16 C towupper(u16 c);
CRT u16 C towlower(u16 c);
CRT u16 *C _wcslwr(u16 *s) { u16 *p = s; for (; *p; p++) *p = towlower(*p); return s; }
CRT u16 *C _wcsupr(u16 *s) { u16 *p = s; for (; *p; p++) *p = towupper(*p); return s; }
CRT int C iswctype(u16 c, u16 m) { return c < 256 ? ctab[c + 1] & m : 0; }
CRT int C is_wctype(u16 c, u16 m) { return iswctype(c, m); }
#define W(n, m) CRT int C n(u16 c) { return iswctype(c, m); }
W(iswalpha, _UP | _LO)
W(iswupper, _UP)
W(iswlower, _LO)
W(iswdigit, _DI)
W(iswxdigit, _HX)
W(iswspace, _SP)
W(iswpunct, _PU)
W(iswalnum, _UP | _LO | _DI)
W(iswprint, _BL | _PU | _UP | _LO | _DI)
W(iswgraph, _PU | _UP | _LO | _DI)
W(iswcntrl, _CN)
CRT int C iswascii(u16 c) { return c < 128; }
CRT u16 C towupper(u16 c) { LCMapStringW(0x409, LCMAP_UPPERCASE, (LPWSTR)&c, 1, (LPWSTR)&c, 1); return c; }
CRT u16 C towlower(u16 c) { LCMapStringW(0x409, LCMAP_LOWERCASE, (LPWSTR)&c, 1, (LPWSTR)&c, 1); return c; }
