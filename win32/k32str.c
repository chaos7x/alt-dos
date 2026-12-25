/* SPDX-License-Identifier: GPL-2.0-or-later */
/* KERNEL32.DLL (Win32s): Hilfen und lstr... - docs/WIN32S.md */
#include "k32.h"

u32 slen(const char *s) { const char *p = s; while (*p) p++; return p - s; }
char *scpy(char *d, const char *s, u32 max)
{
    char *r = d;
    while (max > 1 && *s) {
        *d++ = *s++;
        max--;
    }
    *d = 0;
    return r;
}
static int up_a(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
int sicmp(const char *a, const char *b)
{
    while (*a && up_a(*a) == up_a(*b))
        a++, b++;
    return up_a((u8)*a) - up_a((u8)*b);
}

void ord_name(char *d, u32 n)
{
    char b[12];
    int i = sizeof(b);
    b[--i] = 0;
    do
        b[--i] = (char)('0' + n % 10);
    while ((n /= 10) != 0);
    b[--i] = '#';
    scpy(d, b + i, sizeof(b));
}

extern u32 div_step(u32 h, u32 l, u32 d, u32 *q);
#pragma aux div_step = "div ecx" "mov [ebx],eax" \
    __parm [__edx] [__eax] [__ecx] [__ebx] __value [__edx] __modify [__eax __edx];
u32 div64(u32 *h, u32 *l, u32 d)
{
    u32 r = *h % d;
    *h /= d;
    return div_step(r, *l, d, l);
}

void err(u32 code) { fs_set(0x34, code); }
BOOL fail(u32 code) { err(code); return FALSE; }
K32 DWORD WINAPI GetLastError(void) { return fs_get(0x34); }
K32 VOID WINAPI SetLastError(DWORD e) { fs_set(0x34, e); }

/* wie bei Windows: ein falscher Zeiger beendet lstr... mit 0, nicht das
   Programm (dort mit einem eigenen Handler, hier vorher geprueft) */
K32 int WINAPI lstrlenA(LPCSTR s)
{
    return !s || IsBadStringPtrA(s, 0x7FFFFFFF) ? 0 : (int)slen(s);
}
K32 int WINAPI lstrlenW(LPCWSTR s)
{
    int n = 0;
    if (s)
        while (s[n])
            n++;
    return n;
}
K32 LPSTR WINAPI lstrcpyA(LPSTR d, LPCSTR s)
{
    if (!d || !s)
        return 0;
    return scpy(d, s, 0xFFFFFFFFUL);
}
K32 LPSTR WINAPI lstrcpynA(LPSTR d, LPCSTR s, int n)
{
    if (!d || !s)
        return 0;
    if (n > 0)
        scpy(d, s, n);
    return d;
}
K32 LPSTR WINAPI lstrcatA(LPSTR d, LPCSTR s)
{
    if (!d || !s)
        return 0;
    scpy(d + slen(d), s, 0xFFFFFFFFUL);
    return d;
}
K32 LPWSTR WINAPI lstrcpyW(LPWSTR d, LPCWSTR s)
{
    LPWSTR r = d;
    while ((*d++ = *s++) != 0)
        ;
    return r;
}
K32 LPWSTR WINAPI lstrcatW(LPWSTR d, LPCWSTR s) { lstrcpyW(d + lstrlenW(d), s); return d; }
static int cmp3(LPCSTR a, LPCSTR b, u32 fl)
{
    if (!a || !b)
        return a ? 1 : b ? -1 : 0;
    return CompareStringA(LOCALE_USER_DEFAULT, fl, a, -1, b, -1) - 2;
}
K32 int WINAPI lstrcmpA(LPCSTR a, LPCSTR b) { return cmp3(a, b, 0); }
K32 int WINAPI lstrcmpiA(LPCSTR a, LPCSTR b) { return cmp3(a, b, NORM_IGNORECASE); }

K32 VOID WINAPI RtlMoveMemory(VOID *d, const VOID *s, SIZE_T n)
{
    u8 *a = d;
    const u8 *b = s;
    if (a <= b || a >= b + n)
        mcpy(a, b, n);
    else
        while (n--)
            a[n] = b[n];
}
K32 VOID WINAPI RtlFillMemory(VOID *d, SIZE_T n, BYTE c) { mset(d, c, n); }
K32 VOID WINAPI RtlZeroMemory(VOID *d, SIZE_T n) { mset(d, 0, n); }

/* gerundet; bei Ueberlauf oder c = 0: -1 */
K32 int WINAPI MulDiv(int a, int b, int c)
{
    u32 h, l, d = c < 0 ? 0 - (u32)c : c, x = a < 0 ? 0 - (u32)a : a, y = b < 0 ? 0 - (u32)b : b;
    unsigned __int64 p;
    extern unsigned __int64 mul32(u32, u32);
#pragma aux mul32 = "mul edx" __parm [__eax] [__edx] __value [__edx __eax];
    if (!d)
        return -1;
    p = mul32(x, y) + (d >> 1);
    h = ((u32 *)&p)[1];
    l = (u32)p;
    if (h >= d)
        return -1;
    div64(&h, &l, d);
    if (l & 0x80000000UL)
        return -1;
    return (a ^ b ^ c) < 0 ? -(int)l : (int)l;
}
