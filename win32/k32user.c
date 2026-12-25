/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Funktionen von USER32, die nur rechnen - der Lader
 * (k32ldr.c export) nimmt sie auch fuer USER32. docs/WIN32S.md
 */
#include "k32.h"

/* ---- Rechtecke ------------------------------------------------------------------ */
K32 BOOL WINAPI SetRect(LPRECT r, int l, int t, int rr, int b)
{
    r->left = l; r->top = t; r->right = rr; r->bottom = b;
    return TRUE;
}
K32 BOOL WINAPI SetRectEmpty(LPRECT r) { return SetRect(r, 0, 0, 0, 0); }
K32 BOOL WINAPI CopyRect(LPRECT d, const RECT *s)
{
    return SetRect(d, s->left, s->top, s->right, s->bottom);
}
K32 BOOL WINAPI IsRectEmpty(const RECT *r) { return r->right <= r->left || r->bottom <= r->top; }
K32 BOOL WINAPI InflateRect(LPRECT r, int x, int y)
{
    return SetRect(r, r->left - x, r->top - y, r->right + x, r->bottom + y);
}
K32 BOOL WINAPI OffsetRect(LPRECT r, int x, int y)
{
    return SetRect(r, r->left + x, r->top + y, r->right + x, r->bottom + y);
}
K32 BOOL WINAPI PtInRect(const RECT *r, POINT p)
{
    return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}
K32 BOOL WINAPI EqualRect(const RECT *a, const RECT *b)
{
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}
#define MAX_(a, b) ((a) > (b) ? (a) : (b))
#define MIN_(a, b) ((a) < (b) ? (a) : (b))
K32 BOOL WINAPI IntersectRect(LPRECT d, const RECT *a, const RECT *b)
{
    if (IsRectEmpty(a) || IsRectEmpty(b) || a->left >= b->right || b->left >= a->right ||
        a->top >= b->bottom || b->top >= a->bottom) {
        SetRectEmpty(d);
        return FALSE;
    }
    return SetRect(d, MAX_(a->left, b->left), MAX_(a->top, b->top),
                   MIN_(a->right, b->right), MIN_(a->bottom, b->bottom));
}
K32 BOOL WINAPI UnionRect(LPRECT d, const RECT *a, const RECT *b)
{
    if (IsRectEmpty(a)) {
        if (IsRectEmpty(b)) {
            SetRectEmpty(d);
            return FALSE;
        }
        return CopyRect(d, b);
    }
    if (IsRectEmpty(b))
        return CopyRect(d, a);
    return SetRect(d, MIN_(a->left, b->left), MIN_(a->top, b->top),
                   MAX_(a->right, b->right), MAX_(a->bottom, b->bottom));
}
K32 BOOL WINAPI SubtractRect(LPRECT d, const RECT *a, const RECT *b)
{
    RECT t, r;
    CopyRect(&r, a);
    if (IntersectRect(&t, a, b)) {
        if (EqualRect(&t, &r)) {
            SetRectEmpty(d);
            return FALSE;
        }
        if (t.top == r.top && t.bottom == r.bottom) {
            if (t.left == r.left)
                r.left = t.right;
            else if (t.right == r.right)
                r.right = t.left;
        } else if (t.left == r.left && t.right == r.right) {
            if (t.top == r.top)
                r.top = t.bottom;
            else if (t.bottom == r.bottom)
                r.bottom = t.top;
        }
    }
    CopyRect(d, &r);
    return !IsRectEmpty(d);
}

/* ---- Zeichen ------------------------------------------------------------------------ */
K32 LPSTR WINAPI CharNextA(LPCSTR p) { return (LPSTR)(*p ? p + 1 : p); }
K32 LPSTR WINAPI CharPrevA(LPCSTR a, LPCSTR p) { return (LPSTR)(p > a ? p - 1 : a); }

/* ---- wsprintf: %[-][#][0][Breite][.Stellen][h|l]{c C d i u x X s S p}, hoechstens
   1024 Zeichen ------------------------------------------------------------------------- */
#define FMAX 1024
K32 int WINAPI wvsprintfA(LPSTR out, LPCSTR f, va_list ap)
{
    u32 n = 0;
#define EMIT(c) do { if (n < FMAX - 1) out[n++] = (char)(c); } while (0)
    while (*f) {
        char b[16], c, sgn[3];
        const char *s;
        const WCHAR *ws = 0;
        u32 left = 0, alt = 0, zero = 0, w = 0, prec = 0, hp = 0, len, sl = 0, z, v, base, i, lng = 0;
        if (*f != '%') {
            EMIT(*f++);
            continue;
        }
        if (*++f == '%') {
            EMIT(*f++);
            continue;
        }
        for (;; f++)
            if (*f == '-') left = 1;
            else if (*f == '#') alt = 1;
            else if (*f == '0') zero = 1;
            else break;
        for (; *f >= '0' && *f <= '9'; f++)
            w = w * 10 + (*f - '0');
        if (*f == '.')
            for (f++, hp = 1; *f >= '0' && *f <= '9'; f++)
                prec = prec * 10 + (*f - '0');
        while (*f == 'l' || *f == 'h')
            lng = *f++;
        if (!(c = *f))
            break;
        f++;
        z = 0;
        switch (c) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'p':
            v = va_arg(ap, u32);
            if (lng == 'h')
                v = c == 'd' || c == 'i' ? (u32)(long)(short)v : (u16)v;
            if ((c == 'd' || c == 'i') && (long)v < 0) {
                sgn[sl++] = '-';
                v = 0 - v;
            }
            if (c == 'p') {
                hp = 1;
                prec = 8;
                c = 'X';
            }
            base = c == 'x' || c == 'X' ? 16 : 10;
            if (alt && base == 16) {
                sgn[sl++] = '0';
                sgn[sl++] = c;
            }
            i = sizeof(b);
            do {
                u32 d = v % base;
                b[--i] = (char)(d < 10 ? '0' + d : (c == 'x' ? 'a' : 'A') + d - 10);
            } while ((v /= base) != 0);
            s = b + i;
            len = sizeof(b) - i;
            if (hp && prec > len)
                z = prec - len;
            else if (zero && !left && !hp && w > len + sl)
                z = w - len - sl;
            break;
        case 'c': case 'C':
            b[0] = (char)va_arg(ap, u32);
            s = b;
            len = b[0] != 0;
            break;
        case 's': case 'S':
            s = va_arg(ap, const char *);
            if (lng == 'l' || (c == 'S' && lng != 'h')) {
                ws = (const WCHAR *)s;
                if (!ws)
                    ws = L"(null)";
                for (len = 0; ws[len] && !(hp && len >= prec); len++)
                    ;
            } else {
                if (!s)
                    s = "(null)";
                for (len = 0; !(hp && len >= prec) && s[len]; len++)
                    ;
            }
            break;
        default:                        /* unbekannt: das Zeichen selbst  */
            EMIT(c);
            continue;
        }
        w = w > len + sl + z ? w - len - sl - z : 0;
        if (!left)
            for (; w; w--)
                EMIT(' ');
        for (i = 0; i < sl; i++)
            EMIT(sgn[i]);
        while (z--)
            EMIT('0');
        for (i = 0; i < len; i++)
            if (ws) {
                char m = '?';
                WideCharToMultiByte(CP_ACP, 0, ws + i, 1, &m, 1, 0, 0);
                EMIT(m);
            } else
                EMIT(s[i]);
        for (; w; w--)
            EMIT(' ');
    }
    out[n] = 0;
    return (int)n;
}
K32 int WINAPIV wsprintfA(LPSTR out, LPCSTR f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = wvsprintfA(out, f, ap);
    va_end(ap);
    return n;
}

/* ---- lParam der DDE-Nachrichten: zwei Werte in einem Block (Nachrichten zwischen
   Win32-Programmen; die Umsetzung zu Win16-Partnern fehlt noch) ------------------------ */
#define DDE_ACK     0x3E4
#define DDE_ADVISE  0x3E2
#define DDE_DATA    0x3E5
#define DDE_EXECUTE 0x3E8
#define DDE_POKE    0x3E7
K32 LPARAM WINAPI PackDDElParam(UINT m, UINT_PTR lo, UINT_PTR hi)
{
    HGLOBAL h;
    u32 *p;
    if (m == DDE_EXECUTE)
        return hi;
    if (m != DDE_ACK && m != DDE_ADVISE && m != DDE_DATA && m != DDE_POKE)
        return MAKELONG(lo, hi);
    if ((h = GlobalAlloc(GMEM_MOVEABLE, 8)) == 0 || (p = GlobalLock(h)) == 0)
        return 0;
    p[0] = lo;
    p[1] = hi;
    GlobalUnlock(h);
    return (LPARAM)h;
}
K32 BOOL WINAPI UnpackDDElParam(UINT m, LPARAM l, UINT_PTR *lo, UINT_PTR *hi)
{
    u32 a = (u32)l & 0xFFFF, b = (u32)l >> 16, *p;
    if (m == DDE_EXECUTE) {
        a = 0;
        b = l;
    } else if (m == DDE_ACK || m == DDE_ADVISE || m == DDE_DATA || m == DDE_POKE) {
        if (!l || (p = GlobalLock((HGLOBAL)l)) == 0)
            return FALSE;
        a = p[0];
        b = p[1];
        GlobalUnlock((HGLOBAL)l);
    }
    if (lo)
        *lo = a;
    if (hi)
        *hi = b;
    return TRUE;
}
K32 BOOL WINAPI FreeDDElParam(UINT m, LPARAM l)
{
    if (l && (m == DDE_ACK || m == DDE_ADVISE || m == DDE_DATA || m == DDE_POKE))
        return !GlobalFree((HGLOBAL)l);
    return TRUE;
}
K32 LPARAM WINAPI ReuseDDElParam(LPARAM l, UINT von, UINT m, UINT_PTR lo, UINT_PTR hi)
{
    FreeDDElParam(von, l);
    return PackDDElParam(m, lo, hi);
}
