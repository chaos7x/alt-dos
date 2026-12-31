/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * WINMINE - Minesweeper (docs/GUI-NATIV.md)
 *
 * Copyright 2000 Joshua Thielen (WineMine)
 * Copyright 2003 Marcelo Duarte
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or (at
 * your option) any later version. It is distributed in the hope that it will
 * be useful, but WITHOUT ANY WARRANTY (osfree/winmine/COPYING.LIB).
 *
 * Geaendert fuer AT-DOS (30.12.2026): bis zur 6.8 das Win16-Programm aus
 * osFree, seit der 6.9 eigenes Programm der Oberflaeche. Regeln, Masse,
 * Bilder und die Eintraege in WIN.INI [WineMine] sind geblieben. Neu gefasst:
 * was ein Feld zeigt, rechnet look() aus dem Spielstand, update() zeichnet
 * nur, was sich geaendert hat, und leere Flaechen deckt open_box() ohne
 * Rekursion auf.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"
#include "../build/icons/mines.h"

#define ID_NEW    1
#define ID_LEVEL  10                    /* bis 13                         */
#define ID_MARK   20
#define ID_TIMES  21
#define ID_EXIT   60
#define ID_INFO   61

#define CTLCOLOR_DLG 4
#define MK_L 0x01
#define MK_R 0x02
#ifndef MK_SHIFT
#define MK_SHIFT 0x04
#endif
#define MK_M 0x10
#define SS_NOPREFIX 0x80L
#define COLOR_WINBG 6                   /* COLOR_WINDOW + 1               */

#define MAXC 30
#define MAXR 24
#define EDGE 5                          /* Rand                           */
#define TOP  (2 * EDGE + 23)            /* Oberkante des Felds            */
#define SEC  "WineMine"
#define INI  "WIN.INI"

/* Zustand eines Felds */
#define CLOSED 0
#define FLAG   1
#define ASK    2
#define OPEN   3
/* Bilder: 0-8 offen, dann */
#define T_BOX 9
#define T_FLAG 10
#define T_ASK 11
#define T_BANG 12
#define T_WRONG 13
#define T_MINE 14
#define T_ASKDN 15
/* Gesichter */
#define F_DOWN 0
#define F_COOL 1
#define F_DEAD 2
#define F_OOH 3
#define F_SMILE 4
/* Spiel */
#define WAITING 0
#define PLAYING 1
#define LOST 2
#define WON 3
/* Maus */
#define B_NONE 0
#define B_ONE 1                         /* linke Taste: ein Feld          */
#define B_AREA 2                        /* beide Tasten: Nachbarn         */
#define B_FACE 3
#define B_WAIT 4                        /* bis alle Tasten los sind       */

static HWND hmain;
static HMENU mbar;
static BYTE st[MAXR + 2][MAXC + 2], mine[MAXR + 2][MAXC + 2], num[MAXR + 2][MAXC + 2];
static BYTE seen[MAXR + 2][MAXC + 2];   /* gezeichnetes Bild              */
static short rows, cols, mines, level, marks;
static short left, flags, secs, game;
static short posx, posy;
static short btn, pr, pc;               /* gedruecktes Feld               */
static BYTE facedn;
static char name[3][32];
static short best[3];
static BYTE tpl[640];

static struct {
    struct {                            /* BITMAPINFOHEADER               */
        DWORD biSize;
        long biWidth, biHeight;
        unsigned short biPlanes, biBitCount;
        DWORD biCompression, biSizeImage;
        long biXPelsPerMeter, biYPelsPerMeter;
        DWORD biClrUsed, biClrImportant;
    } h;
    BYTE pal[16][4];
} bi;
static BYTE tmp[MAXC * 8 * 16];

/* ---- Bild ------------------------------------------------------------------ */
static void bi_init(void)
{
    WORD i, k;
    bi.h.biSize = sizeof(bi.h);
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 4;
    for (i = 0; i < 16; i++)
        for (k = 0; k < 3; k++)         /* Blau, Gruen, Rot               */
            bi.pal[i][k] = i == 7 ? 192 : i == 8 ? 128 : !(i & (4 >> k)) ? 0 : i > 8 ? 255 : 128;
}

static void put(HDC dc, short x, short y, short w, short h, const BYTE *p, WORD n)
{
    bi.h.biWidth = w;
    bi.h.biHeight = h;
    GuiSetDIBitsToDevice(dc, x, y, w, h, 0, 0, 0, h, p, n, &bi, sizeof(bi));
}

/* Bild des Felds */
static BYTE look(short r, short c)
{
    BYTE s = st[r][c], m = mine[r][c];
    if (s == OPEN)
        return m ? T_BANG : num[r][c];
    if (game == LOST) {
        if (s == FLAG)
            return m ? T_FLAG : T_WRONG;
        return m ? T_MINE : s == ASK ? T_ASK : T_BOX;
    }
    if (s == FLAG)
        return T_FLAG;
    if (pr && ((btn == B_ONE && r == pr && c == pc) ||
               (btn == B_AREA && r >= pr - 1 && r <= pr + 1 && c >= pc - 1 && c <= pc + 1)))
        return s == ASK ? T_ASKDN : 0;
    return s == ASK ? T_ASK : T_BOX;
}

/* Felder c0 bis c1 einer Zeile zeichnen */
static void put_row(HDC dc, short r, short c0, short c1)
{
    short n = c1 - c0 + 1, c, y, i;
    for (c = 0; c < n; c++) {
        const BYTE *s = tiles[seen[r][c0 + c] = look(r, c0 + c)];
        BYTE *d = tmp + c * 8;
        for (y = 0; y < 16; y++, d += (n - 1) * 8)
            for (i = 0; i < 8; i++)
                *d++ = *s++;
    }
    put(dc, EDGE + (c0 - 1) * 16, TOP + (r - 1) * 16, n * 16, 16, tmp, (WORD)n * 128);
}

static void put_leds(HDC dc, short x, short v)
{
    BYTE dig[3];
    short i, y, k;
    dig[0] = 10;                        /* Minus                          */
    if (v >= 0) dig[0] = (BYTE)(v / 100);
    else v = v < -99 ? 99 : -v;
    dig[1] = (BYTE)(v / 10 % 10);
    dig[2] = (BYTE)(v % 10);
    for (i = 0; i < 3; i++)
        for (y = 0; y < 23; y++)
            for (k = 0; k < 6; k++)
                tmp[y * 20 + i * 6 + k] = leds[dig[i]][y * 8 + k];
    put(dc, x, EDGE, 36, 23, tmp, 23 * 20);
}

static short width(void) { return cols * 16 + 2 * EDGE; }

static void put_time(HDC dc) { put_leds(dc, EDGE, secs); }
static void put_count(HDC dc) { put_leds(dc, width() - EDGE - 36, mines - flags); }
static void put_face(HDC dc)
{
    BYTE face = facedn ? F_DOWN : game == LOST ? F_DEAD : game == WON ? F_COOL :
                btn == B_ONE || btn == B_AREA ? F_OOH : F_SMILE;
    put(dc, width() / 2 - 12, EDGE, 24, 24, faces[face], 24 * 12);
}

static void paint(HDC dc, const RECT *p)
{
    short r, c0 = (p->left - EDGE) / 16 + 1, c1 = (p->right - 1 - EDGE) / 16 + 1;
    if (p->top < EDGE + 24) {
        put_time(dc);
        put_count(dc);
        put_face(dc);
    }
    if (c0 < 1) c0 = 1;
    if (c1 > cols) c1 = cols;
    if (c0 <= c1)
        for (r = 1; r <= rows; r++)
            if (TOP + r * 16 > p->top && TOP + (r - 1) * 16 < p->bottom)
                put_row(dc, r, c0, c1);
}

/* Zeichnen, was sich geaendert hat */
static void update(void)
{
    static short oflags;
    HDC dc = GuiGetDC(hmain);
    short r, c, a, b;
    for (r = 1; r <= rows; r++) {
        for (a = b = 0, c = 1; c <= cols; c++)
            if (look(r, c) != seen[r][c]) {
                if (!a) a = c;
                b = c;
            }
        if (a) put_row(dc, r, a, b);
    }
    if (oflags != flags) put_count(dc);
    oflags = flags;
    put_face(dc);
    GuiReleaseDC(hmain, dc);
}

/* ---- Einstellungen ------------------------------------------------------------ */
static void put_ini(const char *key, short v)
{
    static char t[8];
    char *p = t;
    if (v < 0) {
        *p++ = '-';
        v = -v;
    }
    acc_num(p, v, 0);
    GuiWriteProfile(INI, SEC, key, t);
}

static void numbered(char *k, const char *s, short i)
{
    while (*s) *k++ = *s++;
    *k++ = (char)('1' + i);
    *k = 0;
}

static void save(void)
{
    static char k[8];
    short i;
    put_ini("Xpos", posx);
    put_ini("Ypos", posy);
    put_ini("Difficulty", level);
    put_ini("Height", rows);
    put_ini("Width", cols);
    put_ini("Mines", mines);
    put_ini("Mark", marks);
    for (i = 0; i < 3; i++) {
        numbered(k, "Name", i);
        GuiWriteProfile(INI, SEC, k, name[i]);
        numbered(k, "Time", i);
        put_ini(k, best[i]);
    }
}

static short limit(short v, short lo, short hi) { return v < lo ? lo : v > hi ? hi : v; }

static void check(void)
{
    rows = limit(rows, 9, MAXR);
    cols = limit(cols, 9, MAXC);
    mines = limit(mines, 10, (cols - 1) * (rows - 1));
}

static void load(void)
{
    static char k[8];
    short i;
    posx = (short)GuiGetProfileInt(INI, SEC, "Xpos", 15);
    posy = (short)GuiGetProfileInt(INI, SEC, "Ypos", 42);
    rows = (short)GuiGetProfileInt(INI, SEC, "Height", 9);
    cols = (short)GuiGetProfileInt(INI, SEC, "Width", 9);
    mines = (short)GuiGetProfileInt(INI, SEC, "Mines", 10);
    level = limit((short)GuiGetProfileInt(INI, SEC, "Difficulty", 0), 0, 3);
    marks = GuiGetProfileInt(INI, SEC, "Mark", 1) != 0;
    for (i = 0; i < 3; i++) {
        numbered(k, "Name", i);
        GuiGetProfile(INI, SEC, k, "Niemand", name[i], sizeof(name[i]));
        numbered(k, "Time", i);
        best[i] = limit((short)GuiGetProfileInt(INI, SEC, k, 999), 0, 999);
    }
    check();
}

/* ---- Dialoge -------------------------------------------------------------------- */
static long gray(HDC dc, DWORD lp)      /* grau, nur das Textfeld weiss   */
{
    return HIWORD(lp) == CTLCOLOR_DLG ? GuiGetStockObject(LTGRAY_BRUSH) : acc_gray(dc, lp);
}

#define DLG (WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_3DLOOK)
#define TXT(x, y, w, id, s) DlgItem(&d, x, y, w, 9, id, SS_LEFT, "STATIC", s)

static void button(struct dlgb *d, short x, short y, WORD id, const char *s)
{
    DlgItem(d, x, y, 44, 14, id, (id == IDOK ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON) | WS_TABSTOP,
            "BUTTON", s);
}

static long timesproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[8];
    short i;
    if (m == WM_CTLCOLOR)
        return gray(wp, lp);
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 3; i++) {
            acc_num(t, best[i], 0);
            GuiSetDlgItemText(h, 20 + i, t);
            GuiSetDlgItemText(h, 30 + i, name[i]);
        }
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static void dlg_times(void)
{
    struct dlgb d;
    short i;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 10, 20, 176, 74, "Bestzeiten");
    TXT(8, 10, 64, 0xFFFF, "Anf\xE4nger");
    TXT(8, 22, 64, 0xFFFF, "Fortgeschrittene");
    TXT(8, 34, 64, 0xFFFF, "Experten");
    for (i = 0; i < 3; i++) {
        TXT(76, 10 + 12 * i, 18, 20 + i, "");
        DlgItem(&d, 96, 10 + 12 * i, 76, 9, 30 + i, SS_LEFT | SS_NOPREFIX, "STATIC", "");
    }
    button(&d, 66, 54, IDOK, "OK");
    GuiDialogBox(tpl, d.n, hmain, timesproc, 0);
}

static long nameproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_CTLCOLOR)
        return gray(wp, lp);
    if (m == WM_INITDIALOG) {
        GuiSendDlgItemMessage(h, 20, EM_LIMITTEXT, 31, 0);
        GuiSetDlgItemText(h, 20, name[level]);
        GuiSendDlgItemMessage(h, 20, EM_SETSEL, 0, 0x7FFF0000UL);
        GuiSetFocus(GuiGetDlgItem(h, 20));
        return 0;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            GuiGetDlgItemText(h, 20, name[level], sizeof(name[level]));
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static void dlg_name(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 10, 20, 150, 60, "Neue Bestzeit!");
    TXT(8, 8, 134, 0xFFFF, "Bitte geben Sie Ihren Namen ein:");
    DlgItem(&d, 8, 20, 134, 12, 20, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    button(&d, 53, 40, IDOK, "OK");
    GuiDialogBox(tpl, d.n, hmain, nameproc, 0);
}

static long customproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[6];
    short v[3], i, k;
    if (m == WM_CTLCOLOR)
        return gray(wp, lp);
    if (m == WM_INITDIALOG) {
        v[0] = rows;
        v[1] = cols;
        v[2] = mines;
        for (i = 0; i < 3; i++) {
            GuiSendDlgItemMessage(h, 20 + i, EM_LIMITTEXT, 3, 0);
            acc_num(t, v[i], 0);
            GuiSetDlgItemText(h, 20 + i, t);
        }
        GuiSendDlgItemMessage(h, 20, EM_SETSEL, 0, 0x7FFF0000UL);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            for (i = 0; i < 3; i++) {
                GuiGetDlgItemText(h, 20 + i, t, sizeof(t));
                for (v[i] = k = 0; t[k] >= '0' && t[k] <= '9'; k++)
                    v[i] = v[i] * 10 + t[k] - '0';
            }
            rows = v[0];
            cols = v[1];
            mines = v[2];
        }
        GuiEndDialog(h, wp == IDOK);
        return 1;
    }
    return 0;
}
static BOOL dlg_custom(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 10, 20, 126, 58, "Benutzerdefiniert");
    TXT(8, 10, 34, 0xFFFF, "&Zeilen:");
    DlgItem(&d, 44, 8, 22, 12, 20, WS_BORDER | WS_TABSTOP, "EDIT", "");
    TXT(8, 26, 34, 0xFFFF, "&Spalten:");
    DlgItem(&d, 44, 24, 22, 12, 21, WS_BORDER | WS_TABSTOP, "EDIT", "");
    TXT(8, 42, 34, 0xFFFF, "&Minen:");
    DlgItem(&d, 44, 40, 22, 12, 22, WS_BORDER | WS_TABSTOP, "EDIT", "");
    button(&d, 75, 8, IDOK, "OK");
    button(&d, 75, 26, IDCANCEL, "Abbrechen");
    return GuiDialogBox(tpl, d.n, hmain, customproc, 0) == 1;
}

/* ---- Spiel ------------------------------------------------------------------------- */
/* Fenster so gross wie das Feld; first = an die gemerkte Stelle */
static void fit(BOOL first)
{
    RECT w, c;
    POINT p;
    short x, y, cx, cy, i, sx = GuiGetSystemMetrics(SM_CXSCREEN), sy = GuiGetSystemMetrics(SM_CYSCREEN);
    for (i = 0; i < 2; i++) {           /* zweimal: Menue kann umbrechen  */
        p.x = p.y = 0;
        GuiGetWindowRect(hmain, &w);
        GuiGetClientRect(hmain, &c);
        GuiClientToScreen(hmain, &p);
        cx = w.right - w.left - c.right + width();
        cy = w.bottom - w.top - c.bottom + TOP + rows * 16 + EDGE;
        x = first ? posx - (p.x - w.left) : w.left;
        y = first ? posy - (p.y - w.top) : w.top;
        if (x > sx - cx) x = sx - cx;
        if (y > sy - cy) y = sy - cy;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        GuiMoveWindow(hmain, x, y, cx, cy, 1);
    }
}

static void new_game(void)
{
    short r, c;
    for (r = 0; r <= MAXR + 1; r++)
        for (c = 0; c <= MAXC + 1; c++)
            st[r][c] = mine[r][c] = num[r][c] = 0;
    left = rows * cols - mines;
    flags = secs = 0;
    game = WAITING;
    btn = B_NONE;
    pr = pc = 0;
    facedn = 0;
    GuiKillTimer(hmain, 1);
    GuiInvalidateRect(hmain, 0, 1);
}

static void set_level(short n)
{
    static const BYTE size[3][3] = { { 9, 9, 10 }, { 16, 16, 40 }, { 16, 30, 99 } };
    if (n == 3) {
        if (!dlg_custom())
            return;
        check();
    } else {
        rows = size[n][0];
        cols = size[n][1];
        mines = size[n][2];
    }
    GuiCheckMenuItem(mbar, ID_LEVEL + level, MF_UNCHECKED);
    level = n;
    GuiCheckMenuItem(mbar, ID_LEVEL + level, MF_CHECKED);
    new_game();
    fit(0);
}

/* Minen legen, nur nicht auf r0, c0 */
static void lay(short r0, short c0)
{
    short r, c, i, j, n = mines;
    while (n) {
        r = acc_rnd() % (WORD)rows + 1;
        c = acc_rnd() % (WORD)cols + 1;
        if (mine[r][c] || (r == r0 && c == c0))
            continue;
        mine[r][c] = 1;
        n--;
        for (i = r - 1; i <= r + 1; i++)
            for (j = c - 1; j <= c + 1; j++)
                num[i][j]++;
    }
}

/* Feld aufdecken, um eine Null herum weiter */
static void open_box(short r, short c)
{
    static unsigned short todo[MAXR * MAXC];
    short n = 0, i, j;
    if (st[r][c] == OPEN || st[r][c] == FLAG)
        return;
    st[r][c] = OPEN;
    todo[n++] = (unsigned short)(r << 8 | c);
    while (n) {
        r = todo[--n] >> 8;
        c = todo[n] & 0xFF;
        if (mine[r][c]) {
            game = LOST;
            continue;
        }
        left--;
        if (num[r][c])
            continue;
        for (i = r - 1; i <= r + 1; i++)
            for (j = c - 1; j <= c + 1; j++)
                if (i >= 1 && i <= rows && j >= 1 && j <= cols && st[i][j] != OPEN && st[i][j] != FLAG) {
                    st[i][j] = OPEN;
                    todo[n++] = (unsigned short)(i << 8 | j);
                }
    }
}

/* Nachbarn aufdecken, wenn genug Flaggen stehen */
static void open_area(short r, short c)
{
    short i, j, n = 0;
    if (st[r][c] != OPEN)
        return;
    for (i = r - 1; i <= r + 1; i++)
        for (j = c - 1; j <= c + 1; j++)
            n += st[i][j] == FLAG;
    if (n == num[r][c])
        for (i = r - 1; i <= r + 1; i++)
            for (j = c - 1; j <= c + 1; j++)
                if (i >= 1 && i <= rows && j >= 1 && j <= cols)
                    open_box(i, j);
}

static void turn(short r, short c)      /* leer -> Flagge -> ? -> leer    */
{
    if (st[r][c] == OPEN)
        return;
    if (st[r][c] == FLAG) {
        flags--;
        st[r][c] = marks ? ASK : CLOSED;
    } else if (st[r][c] == ASK)
        st[r][c] = CLOSED;
    else {
        flags++;
        st[r][c] = FLAG;
    }
}

/* nach dem Aufdecken: Spiel aus? */
static void finish(void)
{
    short r, c;
    if (game == PLAYING && !left) {
        game = WON;
        for (r = 1; r <= rows; r++)
            for (c = 1; c <= cols; c++)
                if (mine[r][c]) st[r][c] = FLAG;
        flags = mines;
    }
    if (game != PLAYING)
        GuiKillTimer(hmain, 1);
    update();
    if (game == WON && level < 3 && secs < best[level]) {
        best[level] = secs;
        save();
        dlg_name();
        save();
        dlg_times();
    }
}

/* ---- Maus ----------------------------------------------------------------------- */
static BOOL on_face(short x, short y)
{
    short l = width() / 2 - 12;
    return x >= l && x < l + 24 && y >= EDGE && y < EDGE + 24;
}

static void press(short x, short y)
{
    pr = pc = 0;
    if (x >= EDGE && y >= TOP && game < LOST) {
        pr = (y - TOP) / 16 + 1;
        pc = (x - EDGE) / 16 + 1;
        if (pr > rows || pc > cols)
            pr = pc = 0;
    }
}

static void mouse(WORD m, WORD k, short x, short y)
{
    short r, c, b = btn;
    WORD held = k & (MK_L | MK_R | MK_M);
    switch (m) {
    case WM_LBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (m == WM_LBUTTONDOWN && on_face(x, y)) {
            btn = B_FACE;
            facedn = 1;
        } else
            btn = m == WM_MBUTTONDOWN || k & (MK_R | MK_M | MK_SHIFT) ? B_AREA : B_ONE;
        break;
    case WM_RBUTTONDOWN:
        if (btn == B_ONE) btn = B_AREA;
        else if (btn == B_NONE) {
            press(x, y);
            if (pr) turn(pr, pc);
            pr = pc = 0;
            update();
            return;
        }
        break;
    case WM_MOUSEMOVE:
        if (btn == B_NONE)
            return;
        if (!held) btn = B_NONE;        /* Taste ausserhalb losgelassen   */
        else if (btn == B_FACE) {
            if (facedn == (BYTE)on_face(x, y))
                return;
            facedn = !facedn;
        } else {
            r = pr;
            c = pc;
            press(x, y);
            if (r == pr && c == pc)
                return;
        }
        break;
    default:                            /* losgelassen                    */
        if (btn == B_NONE)
            return;
        btn = held && b != B_ONE && b != B_FACE ? B_WAIT : B_NONE;
    }
    if (btn == B_ONE || btn == B_AREA) press(x, y);
    if (btn == B_NONE) {
        facedn = 0;
        GuiReleaseCapture();
    } else if (b == B_NONE)
        GuiSetCapture(hmain);
    if (m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONUP) {
        press(x, y);
        r = pr;
        c = pc;
        pr = pc = 0;
        if (b == B_FACE && on_face(x, y)) {
            new_game();
            return;
        }
        if (r && b == B_ONE && st[r][c] != FLAG) {
            if (game == WAITING) {
                game = PLAYING;
                lay(r, c);
                GuiSetTimer(hmain, 1, 1000);
            }
            open_box(r, c);
            finish();
            return;
        }
        if (r && b == B_AREA && game == PLAYING) {
            open_area(r, c);
            finish();
            return;
        }
    }
    update();
}

/* ---- Fenster ----------------------------------------------------------------------- */
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    switch (m) {
    case WM_PAINT:
        GuiBeginPaint(h, &ps);
        paint(ps.hdc, &ps.rcPaint);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_MOVE:
        if (GuiIsWindowVisible(h) && !GuiIsIconic(h)) {
            posx = (short)LOWORD(lp);
            posy = (short)HIWORD(lp);
        }
        return 0;
    case WM_TIMER:
        if (game == PLAYING && secs < 999) {
            secs++;
            dc = GuiGetDC(h);
            put_time(dc);
            GuiReleaseDC(h, dc);
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MOUSEMOVE:
        mouse(m, wp, (short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_F2)
            new_game();
        return 0;
    case WM_SYSCHAR:                    /* Alt+X                          */
        if (wp == 'x' || wp == 'X') {
            GuiPostMessage(h, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    case WM_COMMAND:
        if (wp >= ID_LEVEL && wp < ID_LEVEL + 4) {
            set_level(wp - ID_LEVEL);
            return 0;
        }
        switch (wp) {
        case ID_NEW:
            new_game();
            return 0;
        case ID_MARK:
            marks = !marks;
            GuiCheckMenuItem(mbar, ID_MARK, marks ? MF_CHECKED : MF_UNCHECKED);
            return 0;
        case ID_TIMES:
            dlg_times();
            return 0;
        case ID_EXIT:
            GuiPostMessage(h, WM_CLOSE, 0, 0);
            return 0;
        case ID_INFO:
            GuiAbout(h, "Minesweeper", "Copyright 2000 Joshua Thielen (WineMine)",
                     GuiExtractIcon("WINMINE.EXE", 0));
            return 0;
        }
        break;
    case WM_DESTROY:
        save();
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void menus(void)
{
    HMENU m = GuiCreatePopupMenu();
    mbar = GuiCreateMenu();
    GuiAppendMenu(m, MF_STRING, ID_NEW, "&Neu\tF2");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_LEVEL, "&Anf\xE4nger");
    GuiAppendMenu(m, MF_STRING, ID_LEVEL + 1, "&Fortgeschrittene");
    GuiAppendMenu(m, MF_STRING, ID_LEVEL + 2, "&Experten");
    GuiAppendMenu(m, MF_STRING, ID_LEVEL + 3, "Benutzer&definiert...");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_MARK, "&Merker (?)");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_TIMES, "Best&zeiten...");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_EXIT, "&Beenden\tAlt+X");
    GuiAppendMenu(mbar, MF_POPUP, m, "&Spiel");
    m = GuiCreatePopupMenu();
    GuiHelpMenu(m, HLP_WINMINE, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_INFO, "I&nfo...\0");
    GuiAppendMenu(mbar, MF_POPUP, m, "&Hilfe");
    GuiCheckMenuItem(mbar, ID_LEVEL + level, MF_CHECKED);
    GuiCheckMenuItem(mbar, ID_MARK, marks ? MF_CHECKED : MF_UNCHECKED);
}

void main(void)
{
    if (!GuiInit("WINMINE")) {
        puts("WINMINE l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    bi_init();
    load();
    GuiRegisterClass("mineclass", mainproc, 0, COLOR_WINBG, 0, 0);
    menus();
    hmain = GuiCreateWindow(0, "mineclass", "Minesweeper",
                            WS_POPUP | WS_BORDER | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            posx, posy, 160, 240, 0, mbar, 0);
    new_game();
    fit(1);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
