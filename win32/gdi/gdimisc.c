/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: selten gebrauchte Funktionen von GDI32 und USER32, in 32 Bit
 * auf die vorhandenen gesetzt (docs/WIN32S.md "Stand C1"). KERNEL32.DLL
 * (win32/k32w95.c) laedt die DLL erst beim ersten Aufruf. Eigener Code.
 */
#include "w32gdi.h"

void cpymem(void *d, const void *s, u32 n)
{
    u8 *a = d;
    const u8 *b = s;
    if (a > b && a < b + n)
        while (n--)
            a[n] = b[n];
    else
        while (n--)
            *a++ = *b++;
}
/* Watcom ruft das beim Umwandeln in eine ganze Zahl: Nachkommastellen weg */
#pragma aux __CHP "*"
void __declspec(naked) __CHP(void)
{
    __asm {
        push    eax
        fnstcw  word ptr [esp]
        fwait
        push    dword ptr [esp]
        or      word ptr [esp], 0C00h
        fldcw   word ptr [esp]
        frndint
        fldcw   word ptr [esp+4]
        fwait
        add     esp, 4
        pop     eax
        ret
    }
}

int w2a(LPCWSTR w, int n, char *b, int nb)
{
    return WideCharToMultiByte(CP_ACP, 0, w, n, b, nb, 0, 0);
}

/* ---- Kurven ------------------------------------------------------------------ */
#define STEPS 24
/* Bezier als Linienzug; first = Anfangspunkt mit zeichnen */
/* a + b + c + d = 13824; bezogen auf den ersten Punkt bleibt alles in 32 Bit */
static long bez_sum(long p, long q, long r, long s, long a, long b, long c, long d)
{
    long v, lo = q - p, m = r - p, n = s - p;
    (void)a;
    if (lo > 50000L || lo < -50000L || m > 50000L || m < -50000L || n > 50000L || n < -50000L)
        return p + MulDiv(lo, b, 13824) + MulDiv(m, c, 13824) + MulDiv(n, d, 13824);
    v = lo * b + m * c + n * d;
    return p + (v < 0 ? -((6912 - v) / 13824) : (v + 6912) / 13824);
}
static BOOL bezier(HDC dc, const POINT *p, DWORD n)     /* n = 1 + 3k     */
{
    POINT o[STEPS + 1];
    DWORD i;
    int k;
    for (i = 0; i + 3 < n; i += 3) {
        const POINT *q = p + i;
        for (k = 0; k <= STEPS; k++) {  /* 24*24*24*32767 < 2^31          */
            long t = k, s = STEPS - k;
            long a = s * s * s, b = 3 * s * s * t, c = 3 * s * t * t, d = t * t * t;
            /* erst die Summe runden: einzeln gerundet zittert die Kurve  */
            o[k].x = bez_sum(q[0].x, q[1].x, q[2].x, q[3].x, a, b, c, d);
            o[k].y = bez_sum(q[0].y, q[1].y, q[2].y, q[3].y, a, b, c, d);
        }
        if (!Polyline(dc, o, STEPS + 1))
            return FALSE;
    }
    return TRUE;
}
static BOOL emf_stelle(HDC dc, int x, int y)
{
    POINT p;
    p.x = x; p.y = y;
    return w32path(dc, 8, &p) != 0;
}
static BOOL emf_punkte(HDC dc, u32 t, const POINT *p, DWORD n)
{
    u32 k[5] = { 0, 0, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0 };
    k[4] = n;
    return emf_roh(dc, t, k, 5, p, n * sizeof(POINT));
}
OL BOOL WINAPI PolyBezier(HDC dc, const POINT *p, DWORD n)
{
    if (n < 4 || n % 3 != 1)
        return FALSE;
    if (emf_dc(dc))
        return emf_punkte(dc, EMR_POLYBEZIER, p, n);
    return pfad_offen(dc) ? pfad_bez(dc, p, n, FALSE) : bezier(dc, p, n);
}
OL BOOL WINAPI PolyBezierTo(HDC dc, const POINT *p, DWORD n)
{
    POINT q[4];
    DWORD i;
    if (!n || n % 3 || !GetCurrentPositionEx(dc, &q[0]))
        return FALSE;
    if (emf_dc(dc))                     /* Stelle setzt nur emf_stelle    */
        return emf_punkte(dc, EMR_POLYBEZIERTO, p, n) && emf_stelle(dc, p[n - 1].x, p[n - 1].y);
    if (pfad_offen(dc)) {
        pfad_bez(dc, p, n, TRUE);       /* die Figur geht weiter          */
        return pfad_stelle(dc, p[n - 1].x, p[n - 1].y);
    }
    for (i = 0; i < n; i += 3) {
        q[1] = p[i];
        q[2] = p[i + 1];
        q[3] = p[i + 2];
        if (!bezier(dc, q, 4))
            return FALSE;
        q[0] = q[3];
    }
    return MoveToEx(dc, q[0].x, q[0].y, 0);
}
OL BOOL WINAPI PolylineTo(HDC dc, const POINT *p, DWORD n)
{
    while (n--) {
        if (!LineTo(dc, p->x, p->y))
            return FALSE;
        p++;
    }
    return TRUE;
}
OL BOOL WINAPI PolyDraw(HDC dc, const POINT *p, const BYTE *t, int n)
{
    POINT s;
    int i;
    if (!GetCurrentPositionEx(dc, &s))
        return FALSE;
    for (i = 0; i < n; i++)
        switch (t[i] & ~PT_CLOSEFIGURE) {
        case PT_MOVETO:
            MoveToEx(dc, p[i].x, p[i].y, 0);
            s = p[i];
            break;
        case PT_LINETO:
            LineTo(dc, p[i].x, p[i].y);
            if (t[i] & PT_CLOSEFIGURE)
                LineTo(dc, s.x, s.y);
            break;
        case PT_BEZIERTO:
            if (i + 2 >= n)
                return FALSE;
            PolyBezierTo(dc, p + i, 3);
            i += 2;
            if (t[i] & PT_CLOSEFIGURE)
                LineTo(dc, s.x, s.y);
            break;
        default:
            return FALSE;
        }
    return TRUE;
}
int arc_dir = AD_COUNTERCLOCKWISE;       /* eine fuer alle DCs     */
OL int WINAPI SetArcDirection(HDC dc, int d)
{
    int o = arc_dir;
    if (d != AD_CLOCKWISE && d != AD_COUNTERCLOCKWISE)
        return 0;
    if (emf_dc(dc))
        emf_roh(dc, EMR_SETARCDIRECTION, (u32 *)&d, 1, 0, 0);
    arc_dir = d;
    return o;
}
OL int WINAPI GetArcDirection(HDC dc) { (void)dc; return arc_dir; }
/* Punkt auf der Ellipse in Richtung (x, y): genau genug fuer die Linie zum
   Anfang und die neue Stelle am Ende */
static void on_ell(int l, int t, int r, int b, int x, int y, POINT *o)
{
    double cx = (l + r) / 2.0, cy = (t + b) / 2.0, a = (r - l) / 2.0, c = (b - t) / 2.0, dx, dy, z, n;
    int i;
    dx = a ? (x - cx) / a : 0;
    dy = c ? (y - cy) / c : 0;
    z = dx * dx + dy * dy;
    if (z <= 0) {
        o->x = r;
        o->y = (int)cy;
        return;
    }
    n = z > 1 ? z : 1;                  /* Wurzel nach Newton             */
    for (i = 0; i < 40; i++)
        n = (n + z / n) / 2;
    o->x = (int)(cx + a * dx / n + 32768.5) - 32768;
    o->y = (int)(cy + c * dy / n + 32768.5) - 32768;
}
OL BOOL WINAPI ArcTo(HDC dc, int l, int t, int r, int b, int x1, int y1, int x2, int y2)
{
    POINT p;
    BOOL ok;
    if (emf_dc(dc)) {
        u32 k[8];
        k[0] = l; k[1] = t; k[2] = r - 1; k[3] = b - 1;
        k[4] = x1; k[5] = y1; k[6] = x2; k[7] = y2;
        on_ell(l, t, r, b, x2, y2, &p);
        return emf_roh(dc, EMR_ARCTO, k, 8, 0, 0) && emf_stelle(dc, p.x, p.y);
    }
    if (pfad_offen(dc)) {
        pfad_bogen(dc, l, t, r, b, x1, y1, x2, y2, 3);
        on_ell(l, t, r, b, x2, y2, &p);
        return pfad_stelle(dc, p.x, p.y);
    }
    on_ell(l, t, r, b, x1, y1, &p);
    LineTo(dc, p.x, p.y);
    if (arc_dir == AD_CLOCKWISE)
        ok = Arc(dc, l, t, r, b, x2, y2, x1, y1);
    else
        ok = Arc(dc, l, t, r, b, x1, y1, x2, y2);
    on_ell(l, t, r, b, x2, y2, &p);
    MoveToEx(dc, p.x, p.y, 0);
    return ok;
}
/* Sinus in Grad ueber die Reihe */
static double sine(double g)
{
    double x, s, t;
    int i;
    while (g > 180) g -= 360;
    while (g < -180) g += 360;
    x = g * 0.017453292519943295;
    s = t = x;
    for (i = 2; i < 24; i += 2) {
        t = -t * x * x / (i * (i + 1.0));
        s += t;
    }
    return s;
}
OL BOOL WINAPI AngleArc(HDC dc, int x, int y, DWORD rad, FLOAT a, FLOAT sw)
{
    int i, n = (int)((sw < 0 ? -sw : sw) / 6) + 1;
    for (i = 0; i <= n; i++) {
        double g = a + sw * i / n, r = (double)(long)rad;
        LineTo(dc, x + (int)(r * sine(g + 90) + 32768.5) - 32768, y - (int)(r * sine(g) + 32768.5) + 32768);
    }
    return TRUE;
}
OL HPEN WINAPI ExtCreatePen(DWORD st, DWORD w, const LOGBRUSH *b, DWORD n, const DWORD *u)
{
    (void)n; (void)u;
    if (!b)
        return 0;
    if ((st & PS_STYLE_MASK) > PS_INSIDEFRAME)
        st = PS_SOLID;                  /* USERSTYLE, ALTERNATE           */
    if (b->lbStyle == BS_NULL)
        st = PS_NULL;
    return CreatePen(st & PS_STYLE_MASK, w, b->lbStyle == BS_PATTERN ? 0 : b->lbColor);
}
OL BOOL WINAPI SetMiterLimit(HDC dc, FLOAT n, FLOAT *o)
{
    (void)dc; (void)n;
    if (o)
        *o = 10.0f;
    return TRUE;
}
OL BOOL WINAPI GetMiterLimit(HDC dc, FLOAT *o) { (void)dc; *o = 10.0f; return TRUE; }

/* ---- Regionen: Rechtecke vereinigen ---------------------------------------------- */
OL HRGN WINAPI ExtCreateRegion(const XFORM *x, DWORD n, const RGNDATA *d)
{
    HRGN r, t;
    DWORD i;
    const RECT *q;
    if (!d || n < d->rdh.dwSize || d->rdh.iType != RDH_RECTANGLES)
        return 0;
    q = (const RECT *)d->Buffer;
    r = CreateRectRgn(0, 0, 0, 0);
    for (i = 0; i < d->rdh.nCount; i++, q++) {
        RECT c = *q;
        if (x) {
            c.left = (int)(q->left * x->eM11 + x->eDx);
            c.right = (int)(q->right * x->eM11 + x->eDx);
            c.top = (int)(q->top * x->eM22 + x->eDy);
            c.bottom = (int)(q->bottom * x->eM22 + x->eDy);
        }
        t = CreateRectRgnIndirect(&c);
        CombineRgn(r, r, t, RGN_OR);
        DeleteObject(t);
    }
    return r;
}
/* Zerlegen: Zeilen und darin Stuecke, gleiche Zeilen zusammengefasst. Fragt
   nur PtInRegion und RectInRegion, haengt also nicht vom Aufbau ab */
static DWORD scan(HRGN h, const RECT *b, RECT *o, DWORD max)
{
    DWORD n = 0, row = 0, rn = 0, k;
    int y, x, x0;
    RECT c[64];
    for (y = b->top; y < b->bottom; y++) {
        k = 0;
        for (x = b->left; x < b->right && k < 64; ) {
            while (x < b->right && !PtInRegion(h, x, y))
                x++;
            if (x == b->right)
                break;
            for (x0 = x; x < b->right && PtInRegion(h, x, y); x++)
                ;
            SetRect(&c[k++], x0, y, x, y + 1);
        }
        if (k && k == rn && row + rn == n) {
            for (rn = 0; rn < k && o && row + rn < max && o[row + rn].left == c[rn].left &&
                         o[row + rn].right == c[rn].right && o[row + rn].bottom == y; rn++)
                ;
            if (rn == k) {
                while (rn)
                    o[row + --rn].bottom = y + 1;
                rn = k;
                continue;
            }
        }
        row = n;
        for (rn = 0; rn < k; rn++, n++)
            if (o && n < max)
                o[n] = c[rn];
    }
    return n;
}
OL DWORD WINAPI GetRegionData(HRGN h, DWORD n, LPRGNDATA d)
{
    RECT b, *t = 0;
    int k = GetRgnBox(h, &b);
    DWORD c = 1, need, i;
    if (!k)
        return 0;
    if (k == NULLREGION)
        c = 0;
    else if (k == COMPLEXREGION) {
        if (!(t = HeapAlloc(GetProcessHeap(), 0, 4096 * sizeof(RECT))))
            return 0;
        c = scan(h, &b, t, 4096);
        if (c > 4096)
            c = 4096;
    }
    need = sizeof(RGNDATAHEADER) + c * sizeof(RECT);
    if (d && n >= need) {
        d->rdh.dwSize = sizeof(RGNDATAHEADER);
        d->rdh.iType = RDH_RECTANGLES;
        d->rdh.nCount = c;
        d->rdh.nRgnSize = c * sizeof(RECT);
        d->rdh.rcBound = b;
        for (i = 0; i < c; i++)
            ((RECT *)d->Buffer)[i] = t ? t[i] : b;
    } else if (d)
        need = 0;
    if (t)
        HeapFree(GetProcessHeap(), 0, t);
    return need;
}

/* ---- Bilder -------------------------------------------------------------------------- */
/* Maske an: Vordergrund-ROP, Maske aus: Hintergrund-ROP */
OL BOOL WINAPI MaskBlt(HDC d, int x, int y, int w, int h, HDC s, int sx, int sy, HBITMAP m, int mx, int my, DWORD rop)
{
    HDC a, b, c;
    HBITMAP ba, bb, oa, ob, oc;
    DWORD fore = rop & 0xFFFFFFUL, back = (rop >> 8) & 0xFF0000UL;
    COLORREF tx, bk;
    if (!m)
        return BitBlt(d, x, y, w, h, s, sx, sy, fore);
    a = CreateCompatibleDC(d);
    b = CreateCompatibleDC(d);
    c = CreateCompatibleDC(d);
    ba = CreateCompatibleBitmap(d, w, h);
    bb = CreateCompatibleBitmap(d, w, h);
    oa = SelectObject(a, ba);
    ob = SelectObject(b, bb);
    oc = SelectObject(c, m);
    SelectObject(a, GetCurrentObject(d, OBJ_BRUSH));
    SelectObject(b, GetCurrentObject(d, OBJ_BRUSH));
    BitBlt(a, 0, 0, w, h, d, x, y, SRCCOPY);            /* a: Vordergrund  */
    BitBlt(a, 0, 0, w, h, s, sx, sy, fore);
    BitBlt(b, 0, 0, w, h, d, x, y, SRCCOPY);            /* b: Hintergrund  */
    if (back != 0xAA0000UL)
        BitBlt(b, 0, 0, w, h, s, sx, sy, back == 0xCC0000UL ? SRCCOPY : back);
    tx = SetTextColor(a, 0);
    bk = SetBkColor(a, 0xFFFFFF);
    BitBlt(a, 0, 0, w, h, c, mx, my, SRCAND);
    SetTextColor(b, 0);                 /* auch einfarbig: DSna statt     */
    SetBkColor(b, 0xFFFFFF);            /* vertauschter Farben            */
    BitBlt(b, 0, 0, w, h, c, mx, my, 0x00220326);
    SetTextColor(a, tx);
    SetBkColor(a, bk);
    BitBlt(a, 0, 0, w, h, b, 0, 0, SRCPAINT);
    BitBlt(d, x, y, w, h, a, 0, 0, SRCCOPY);
    SelectObject(a, GetStockObject(WHITE_BRUSH));
    SelectObject(b, GetStockObject(WHITE_BRUSH));
    SelectObject(a, oa);
    SelectObject(b, ob);
    SelectObject(c, oc);
    DeleteDC(a);
    DeleteDC(b);
    DeleteDC(c);
    DeleteObject(ba);
    DeleteObject(bb);
    return TRUE;
}
/* nur ohne Drehung */
OL BOOL WINAPI PlgBlt(HDC d, const POINT *p, HDC s, int sx, int sy, int w, int h, HBITMAP m, int mx, int my)
{
    (void)mx; (void)my;
    if (m || p[0].y != p[1].y || p[0].x != p[2].x)
        return FALSE;
    return StretchBlt(d, p[0].x, p[0].y, p[1].x - p[0].x, p[2].y - p[0].y, s, sx, sy, w, h, SRCCOPY);
}
OL BOOL WINAPI SetColorAdjustment(HDC dc, const COLORADJUSTMENT *a) { (void)dc; (void)a; return FALSE; }
OL BOOL WINAPI GetColorAdjustment(HDC dc, LPCOLORADJUSTMENT a) { (void)dc; (void)a; return FALSE; }

/* ---- Text ------------------------------------------------------------------------------------ */
OL BOOL WINAPI TextOutW(HDC dc, int x, int y, LPCWSTR s, int n)
{
    char b[512];
    return TextOutA(dc, x, y, b, w2a(s, n > 512 ? 512 : n, b, sizeof(b)));
}
OL BOOL WINAPI ExtTextOutW(HDC dc, int x, int y, UINT o, const RECT *r, LPCWSTR s, UINT n, const INT *dx)
{
    char b[512];
    return ExtTextOutA(dc, x, y, o, r, b, s && n ? w2a(s, n > 512 ? 512 : n, b, sizeof(b)) : 0, dx);
}
OL BOOL WINAPI GetTextExtentPoint32W(HDC dc, LPCWSTR s, int n, LPSIZE z)
{
    char b[512];
    return GetTextExtentPoint32A(dc, b, w2a(s, n > 512 ? 512 : n, b, sizeof(b)), z);
}
OL BOOL WINAPI GetTextExtentPointW(HDC dc, LPCWSTR s, int n, LPSIZE z) { return GetTextExtentPoint32W(dc, s, n, z); }
OL BOOL WINAPI GetTextMetricsW(HDC dc, LPTEXTMETRICW t)
{
    TEXTMETRICA a;
    if (!GetTextMetricsA(dc, &a))
        return FALSE;
    CopyMemory(t, &a, 44);              /* bis tmDigitizedAspectY gleich  */
    t->tmFirstChar = a.tmFirstChar;
    t->tmLastChar = a.tmLastChar;
    t->tmDefaultChar = a.tmDefaultChar;
    t->tmBreakChar = a.tmBreakChar;
    t->tmItalic = a.tmItalic;
    t->tmUnderlined = a.tmUnderlined;
    t->tmStruckOut = a.tmStruckOut;
    t->tmPitchAndFamily = a.tmPitchAndFamily;
    t->tmCharSet = a.tmCharSet;
    return TRUE;
}
OL BOOL WINAPI GetCharWidthFloatA(HDC dc, UINT a, UINT b, PFLOAT o)
{
    INT w[256];
    UINT i;
    if (b < a || b - a > 255 || !GetCharWidth32A(dc, a, b, w))
        return FALSE;
    for (i = 0; i <= b - a; i++)
        o[i] = (FLOAT)w[i] / 16;        /* so dokumentiert                */
    return TRUE;
}
OL BOOL WINAPI GetCharABCWidthsFloatA(HDC dc, UINT a, UINT b, LPABCFLOAT o)
{
    ABC w;
    INT k;
    UINT i;
    for (i = a; i <= b; i++, o++) {
        if (!GetCharABCWidthsA(dc, i, i, &w)) {
            if (!GetCharWidth32A(dc, i, i, &k))
                return FALSE;
            w.abcA = w.abcC = 0;
            w.abcB = k;
        }
        o->abcfA = (FLOAT)w.abcA;
        o->abcfB = (FLOAT)w.abcB;
        o->abcfC = (FLOAT)w.abcC;
    }
    return TRUE;
}
OL DWORD WINAPI GetKerningPairsA(HDC dc, DWORD n, LPKERNINGPAIR p) { (void)dc; (void)n; (void)p; return 0; }
OL UINT WINAPI GetOutlineTextMetricsA(HDC dc, UINT n, LPOUTLINETEXTMETRICA p) { (void)dc; (void)n; (void)p; return 0; }
OL int WINAPI ExtEscape(HDC dc, int e, int n, LPCSTR in, int no, LPSTR out)
{
    (void)no;
    return Escape(dc, e, n, in, out);
}
OL int WINAPI DrawEscape(HDC dc, int e, int n, LPCSTR in) { (void)dc; (void)e; (void)n; (void)in; return 0; }
OL int WINAPI DeviceCapabilitiesExA(LPCSTR d, LPCSTR v, LPCSTR p, int c, LPSTR o, const DEVMODEA *m)
{
    (void)d; (void)v; (void)p; (void)c; (void)o; (void)m;
    return -1;
}

/* ---- USER32 ------------------------------------------------------------------------------------ */
OL int WINAPI MessageBoxW(HWND h, LPCWSTR s, LPCWSTR t, UINT f)
{
    char a[1024], b[128];
    a[1023] = b[127] = 0;
    if (s)
        w2a(s, -1, a, 1023);
    if (t)
        w2a(t, -1, b, 127);
    return MessageBoxA(h, s ? a : 0, t ? b : 0, f);
}
OL HWND WINAPI CreateMDIWindowA(LPCSTR c, LPCSTR t, DWORD st, int x, int y, int w, int h, HWND par, HINSTANCE i, LPARAM l)
{
    MDICREATESTRUCTA m;
    m.szClass = c;
    m.szTitle = t;
    m.hOwner = i;
    m.x = x;
    m.y = y;
    m.cx = w;
    m.cy = h;
    m.style = st;
    m.lParam = l;
    return (HWND)SendMessageA(par, WM_MDICREATE, 0, (LPARAM)&m);
}
/* Text, Symbol oder Bild; grau als Relief (hell versetzt, dunkel davor) */
OL BOOL WINAPI DrawStateA(HDC dc, HBRUSH br, DRAWSTATEPROC f, LPARAM l, WPARAM wp, int x, int y, int w, int h, UINT fl)
{
    UINT ty = fl & 15;
    if (ty == DST_COMPLEX)
    {
        POINT o;
        BOOL r;
        if (!f)
            return FALSE;
        OffsetViewportOrgEx(dc, x, y, &o);      /* der Rueckruf zeichnet ab 0,0   */
        r = f(dc, l, wp, w, h);
        SetViewportOrgEx(dc, o.x, o.y, 0);
        return r;
    }
    if (ty == DST_TEXT || ty == DST_PREFIXTEXT) {
        RECT r;
        int m = SetBkMode(dc, TRANSPARENT);
        COLORREF o = GetTextColor(dc);
        UINT k = DT_SINGLELINE | (ty == DST_TEXT ? DT_NOPREFIX : 0);
        SetRect(&r, x, y, x + (w ? w : 2000), y + (h ? h : 200));
        if (fl & DSS_DISABLED) {
            OffsetRect(&r, 1, 1);
            SetTextColor(dc, GetSysColor(COLOR_BTNHIGHLIGHT));
            DrawTextA(dc, (LPCSTR)l, wp ? (int)wp : -1, &r, k);
            OffsetRect(&r, -1, -1);
            SetTextColor(dc, GetSysColor(COLOR_BTNSHADOW));
        }
        DrawTextA(dc, (LPCSTR)l, wp ? (int)wp : -1, &r, k);
        SetTextColor(dc, o);
        SetBkMode(dc, m);
        return TRUE;
    }
    if (ty == DST_ICON || ty == DST_BITMAP) {
        HDC a = CreateCompatibleDC(dc), b;
        HBITMAP bm, ob, obb;
        BITMAP i;
        if (ty == DST_ICON) {
            if (!(fl & (DSS_DISABLED | DSS_MONO))) {
                DeleteDC(a);
                return DrawIcon(dc, x, y, (HICON)l);
            }
            i.bmWidth = i.bmHeight = 32;
            bm = CreateCompatibleBitmap(dc, 32, 32);
            ob = SelectObject(a, bm);
            PatBlt(a, 0, 0, 32, 32, WHITENESS);
            DrawIcon(a, 0, 0, (HICON)l);
        } else {
            if (!GetObjectA((HBITMAP)l, sizeof(i), &i)) {
                DeleteDC(a);
                return FALSE;
            }
            bm = 0;
            ob = SelectObject(a, (HBITMAP)l);
        }
        if (fl & (DSS_DISABLED | DSS_MONO)) {
            HBITMAP mono = CreateBitmap(i.bmWidth, i.bmHeight, 1, 1, 0);
            COLORREF t = GetTextColor(dc), k = GetBkColor(dc);
            HBRUSH q;
            int p;
            b = CreateCompatibleDC(dc);
            obb = SelectObject(b, mono);
            SetBkColor(a, 0xFFFFFF);    /* weiss = Grund                  */
            BitBlt(b, 0, 0, i.bmWidth, i.bmHeight, a, 0, 0, SRCCOPY);
            SetTextColor(dc, 0);
            SetBkColor(dc, 0xFFFFFF);
            for (p = fl & DSS_MONO ? 0 : 1; p >= 0; p--) {
                q = SelectObject(dc, fl & DSS_MONO ? br : GetSysColorBrush(p ? COLOR_BTNHIGHLIGHT : COLOR_BTNSHADOW));
                BitBlt(dc, x + p, y + p, i.bmWidth, i.bmHeight, b, 0, 0, 0xB8074AUL);   /* PSDPxax */
                SelectObject(dc, q);
            }
            SetTextColor(dc, t);
            SetBkColor(dc, k);
            SelectObject(b, obb);
            DeleteDC(b);
            DeleteObject(mono);
        } else
            BitBlt(dc, x, y, i.bmWidth, i.bmHeight, a, 0, 0, SRCCOPY);
        SelectObject(a, ob);
        DeleteDC(a);
        if (bm)
            DeleteObject(bm);
        return TRUE;
    }
    return FALSE;
}
/* Tasten an das Fenster mit dem Fokus */
OL void WINAPI keybd_event(BYTE vk, BYTE sc, DWORD fl, DWORD ex)
{
    HWND h = GetFocus();
    (void)ex;
    if (h)
        PostMessageA(h, fl & KEYEVENTF_KEYUP ? WM_KEYUP : WM_KEYDOWN, vk,
                     1 | (u32)sc << 16 | (fl & KEYEVENTF_KEYUP ? 0xC0000000UL : 0));
}
OL void WINAPI mouse_event(DWORD fl, DWORD x, DWORD y, DWORD d, DWORD ex)
{
    (void)fl; (void)x; (void)y; (void)d; (void)ex;
}
BOOL WINAPI GdiMain(HINSTANCE h, DWORD why, void *res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(h);
    return TRUE;
}
