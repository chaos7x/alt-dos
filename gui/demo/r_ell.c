/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Messprogramm R_ELL.EXE (docs/WIN16-TEST.md, Stufe 4,
 * Ellipsenregel): zeichnet Ellipsen aller Groessen in eine einfarbige
 * Speicher-Bitmap und schreibt je Zeile den linken und rechten Rand.
 * Nicht in RUNALL (laeuft lange); Start "WIN A:\R_ELL.EXE /X".
 *   ELL.w.h        Ellipse(0, 0, w, h), schwarzer Stift und Pinsel
 *   RING.s.p.w.h   breiter Stift (s 0 = PS_SOLID, 1 = PS_INSIDEFRAME,
 *                  Breite p), weisser Pinsel: je Zeile aussen links,
 *                  Loch links, Loch rechts, aussen rechts
 *   STY.f.s.w.h.y  gestrichelter Stift (s = PS_*, 0 = voll) an Ellipse,
 *                  Arc, Chord, Pie, RoundRect, Rectangle (f), NULL-Pinsel:
 *                  je Zeile y die Bildzeile als Hex (Bit 7 = x 0, 1 = schwarz)
 * "R_ELL /Rm" (m = 0-7, einzeln): Formen 2-46 x 2-46, je Zeile wie RING:
 *   FORM.m.w.h     m 0 CreateEllipticRgn, 1 Ellipse mit NULL-Stift, 2 PS_SOLID
 *                  3 breit, 3 PS_SOLID 2, 4 PS_INSIDEFRAME 2, 5 PS_INSIDEFRAME 3,
 *                  6 PS_SOLID 4, 7 PS_SOLID 5
 * "R_ELL /Kmg" (m = 0-8, g = 0-3): RoundRect 42 x 40 (g & 1: 41 breit,
 *   g & 2: 39 hoch) mit Ecken 1-36 x 1-36, m wie oben (0 = CreateRoundRectRgn,
 *   8 = duenner Stift):
 *   ECKE.mg.w.h
 * Werte als Zeichen '0' + x ('-' = leer), Bild ab (4, 4).
 */
#include "w16log.h"

#define W 128
#define H 104
#define O 4

static HDC dm;
static HBITMAP bm, om;
static BYTE bits[(W / 8) * H];
static char q[4 * H + 8];
static char k[48];

static int px(int x, int y)             /* 1 = schwarz                 */
{
    return !(bits[y * (W / 8) + (x >> 3)] & (0x80 >> (x & 7)));
}

static void grab(void)
{
    GetBitmapBits(bm, (DWORD)sizeof bits, bits);
}

static char ch(int x)
{
    return (char)(x < 0 ? '-' : '0' + x);
}

/* je Zeile linker und rechter Rand (2 Zeichen) */
static void rows(int h)
{
    int x, y, n = 0, L, R;
    for (y = 0; y < h + 2 * O && y < H; y++) {
        L = R = -1;
        for (x = 0; x < W; x++)
            if (px(x, y)) {
                if (L < 0) L = x;
                R = x;
            }
        q[n++] = ch(L);
        q[n++] = ch(R);
    }
    q[n] = 0;
}

/* je Zeile aussen links, Loch links, Loch rechts, aussen rechts */
static void rings(int h)
{
    int x, y, n = 0, a[4], bl;
    for (y = 0; y < h + 2 * O && y < H; y++) {
        a[0] = a[1] = a[2] = a[3] = -1;
        for (x = 0; x < W; x++) {
            bl = px(x, y);
            if (bl && a[0] < 0) a[0] = x;
            if (bl) a[3] = x;
            if (a[0] >= 0 && !bl && a[1] < 0) a[1] = x;
            if (a[1] >= 0 && bl && x > a[1] && a[2] < 0) a[2] = x - 1;
        }
        if (a[2] < 0) a[1] = -1;
        q[n++] = ch(a[0]);
        q[n++] = ch(a[1]);
        q[n++] = ch(a[2]);
        q[n++] = ch(a[3]);
    }
    q[n] = 0;
}

static void ell(void)
{
    int w, h;
    lg_group("ELL");
    SelectObject(dm, GetStockObject(BLACK_PEN));
    SelectObject(dm, GetStockObject(BLACK_BRUSH));
    for (w = 1; w <= 72; w++)
        for (h = 1; h <= 64; h++) {
            if (w > 40 && h > 40 && ((w + h) & 1))
                continue;                       /* gross: jede zweite  */
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            Ellipse(dm, O, O, O + w, O + h);
            grab();
            rows(h);
            wsprintf(k, "%d.%d", w, h);
            lg_raw(k, q);
        }
}

static void ring(void)
{
    static const char sz[][2] = {
        { 9, 9 }, { 12, 9 }, { 13, 13 }, { 17, 11 }, { 20, 20 }, { 21, 21 },
        { 28, 15 }, { 17, 33 }, { 40, 30 }, { 50, 20 }, { 33, 44 }, { 25, 25 },
        { 31, 23 }, { 44, 33 }, { 60, 40 }, { 36, 36 }, { 15, 40 }, { 64, 25 },
        { 23, 31 }, { 27, 27 }, { 10, 30 }, { 30, 10 }, { 48, 48 }, { 55, 37 }
    };
    int i, s, p;
    lg_group("RING");
    SelectObject(dm, GetStockObject(WHITE_BRUSH));
    for (s = 0; s < 2; s++)
        for (p = 2; p <= 7; p++)
            for (i = 0; i < (int)(sizeof sz / sizeof sz[0]); i++) {
                HPEN pn = CreatePen(s ? PS_INSIDEFRAME : PS_SOLID, p, RGB(0, 0, 0));
                HPEN op = SelectObject(dm, pn);
                PatBlt(dm, 0, 0, W, H, WHITENESS);
                Ellipse(dm, O + 4, O, O + 4 + sz[i][0], O + sz[i][1]);
                SelectObject(dm, op);
                DeleteObject(pn);
                grab();
                rings(sz[i][1] + 4);
                wsprintf(k, "%d.%d.%d.%d", s, p, sz[i][0], sz[i][1]);
                lg_raw(k, q);
            }
}

/* Zeilen mit schwarzen Punkten als Hex ausgeben */
static void hexrows(LPCSTR pre)
{
    static const char hx[] = "0123456789ABCDEF";
    int x, y, n, any;
    BYTE c;
    for (y = 0; y < H; y++) {
        any = 0;
        for (x = 0; x < W / 8; x++) {
            c = (BYTE)~bits[y * (W / 8) + x];
            q[2 * x] = hx[c >> 4];
            q[2 * x + 1] = hx[c & 15];
            any |= c;
        }
        q[2 * (W / 8)] = 0;
        if (!any)
            continue;
        n = wsprintf(k, "%s.%d", pre, y);
        (void)n;
        lg_raw(k, q);
    }
}

/* Linienstile an Kurven: 0 Ellipse, 1-4 Arc (Anfang rechts, oben, links,
   unten, ganz), 5 Chord, 6 Pie, 7 RoundRect, 8 Rectangle */
static void sty(void)
{
    static const char sz[][2] = {
        { 44, 36 }, { 9, 9 }, { 13, 13 }, { 20, 20 }, { 21, 21 }, { 30, 10 },
        { 10, 30 }, { 40, 30 }, { 50, 20 }, { 17, 33 }, { 60, 40 }, { 25, 25 },
        { 64, 25 }, { 100, 90 }
    };
    char pre[32];
    int i, s, f, w, h, l, t, r, b, mx, my;
    lg_group("STY");
    SelectObject(dm, GetStockObject(NULL_BRUSH));
    for (f = 0; f <= 8; f++)
        for (s = 0; s <= 4; s++)
            for (i = 0; i < (int)(sizeof sz / sizeof sz[0]); i++) {
                HPEN pn, op;
                if (f && i > 3)
                    continue;               /* Boegen: nur 4 Groessen  */
                w = sz[i][0]; h = sz[i][1];
                l = O; t = O; r = O + w; b = O + h;
                mx = (l + r) / 2; my = (t + b) / 2;
                pn = CreatePen(s, 1, RGB(0, 0, 0));
                op = SelectObject(dm, pn);
                PatBlt(dm, 0, 0, W, H, WHITENESS);
                switch (f) {
                case 0: Ellipse(dm, l, t, r, b); break;
                case 1: Arc(dm, l, t, r, b, r, my, r, my); break;
                case 2: Arc(dm, l, t, r, b, mx, t, l, my); break;
                case 3: Arc(dm, l, t, r, b, l, my, mx, b); break;
                case 4: Arc(dm, l, t, r, b, mx, b, mx, t); break;
                case 5: Chord(dm, l, t, r, b, r, my, l, my + 3); break;
                case 6: Pie(dm, l, t, r, b, r, my, mx, t); break;
                case 7: RoundRect(dm, l, t, r, b, w / 2, h / 2); break;
                default: Rectangle(dm, l, t, r, b); break;
                }
                SelectObject(dm, op);
                DeleteObject(pn);
                grab();
                wsprintf(pre, "%d.%d.%d.%d", f, s, w, h);
                hexrows(pre);
            }
}

/* Formen mit breitem/ohne Stift und Regionen (cmd = "/Rm" bzw. "/Kmg") */
static void formen(LPSTR cmd)
{
    int ecke = cmd[1] == 'K' || cmd[1] == 'k', m = cmd[2] - '0', g = 0;
    int w, h, ww, hh, p = 1, st = PS_SOLID;
    HPEN pn, op;
    HRGN r;
    if (m < 0 || m > 8)
        return;
    if (ecke)
        g = cmd[3] - '0';
    if (m >= 2 && m < 8) {
        if (m == 4 || m == 5)
            st = PS_INSIDEFRAME;
        p = m == 2 || m == 5 ? 3 : m == 3 || m == 4 ? 2 : m - 2;
    }
    pn = CreatePen(m == 1 ? PS_NULL : st, p, RGB(0, 0, 0));
    op = SelectObject(dm, pn);
    SelectObject(dm, GetStockObject(m < 2 || m == 8 ? BLACK_BRUSH : WHITE_BRUSH));
    lg_group(ecke ? "ECKE" : "FORM");
    for (w = ecke ? 1 : 2; w <= (ecke ? 36 : 46); w++)
        for (h = ecke ? 1 : 2; h <= (ecke ? 36 : 46); h++) {
            ww = ecke ? 42 - (g & 1) : w;
            hh = ecke ? 40 - (g >> 1) : h;
            PatBlt(dm, 0, 0, W, H, WHITENESS);
            if (!m) {
                r = ecke ? CreateRoundRectRgn(O + 4, O, O + 4 + ww, O + hh, w, h)
                         : CreateEllipticRgn(O + 4, O, O + 4 + ww, O + hh);
                FillRgn(dm, r, GetStockObject(BLACK_BRUSH));
                DeleteObject(r);
            } else if (ecke)
                RoundRect(dm, O + 4, O, O + 4 + ww, O + hh, w, h);
            else
                Ellipse(dm, O + 4, O, O + 4 + ww, O + hh);
            grab();
            rings(hh);
            if (ecke)
                wsprintf(k, "%d%d.%d.%d", m, g, w, h);
            else
                wsprintf(k, "%d.%d.%d", m, w, h);
            lg_raw(k, q);
        }
    SelectObject(dm, op);
    DeleteObject(pn);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    HDC s;
    (void)hp; (void)show;
    lg_open(hi, "R_ELL");
    s = GetDC(0);
    bm = CreateBitmap(W, H, 1, 1, NULL);
    dm = CreateCompatibleDC(s);
    ReleaseDC(0, s);
    om = SelectObject(dm, bm);
    if (cmd && (cmd[0] == '/' || cmd[0] == '-') && (cmd[1] == 's' || cmd[1] == 'S'))
        sty();
    else if (cmd && cmd[0] == '/' && (cmd[1] == 'R' || cmd[1] == 'r' || cmd[1] == 'K' || cmd[1] == 'k'))
        formen(cmd);
    else {
        ell();
        ring();
    }
    SelectObject(dm, om);
    DeleteDC(dm);
    DeleteObject(bm);
    lg_close();
    if (cmd && (cmd[0] == '/' || cmd[0] == '-') && cmd[1])
        ExitWindows(0, 0);
    return 0;
}
