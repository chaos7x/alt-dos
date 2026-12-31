/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * REVERSI - Brettspiel gegen den Rechner (docs/GUI-NATIV.md)
 *
 * Bis zur 6.8 ein Win16-Programm aus osFree, seit der 6.9 eigenes Programm
 * der Oberflaeche. Aussehen, Bedienung und REVERSI.INI sind geblieben, die
 * Spielstaerke auch: der Rechner steht in othello.c.
 *
 * Beim Rechnen holt oth_idle die Nachrichten ab, das Fenster bleibt also
 * bedienbar. Was dann nicht geht (neues Spiel, Beenden), bricht die Suche ab
 * und kommt danach dran (want).
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"
#include "othello.h"

#define ID_NEW   1
#define ID_HINT  2
#define ID_PASS  3
#define ID_LEVEL 10                     /* bis 13                         */
#define ID_FIRST 20                     /* 20 Spieler, 21 Computer        */
#define ID_SOUND 30
#define ID_COLOR 40                     /* bis 55                         */
#define ID_EXIT  60
#define ID_INFO  61

#define IDC_CROSS 32515
#define HTCLIENT 1
#define INI "REVERSI.INI"
#define SEC "Reversi"

static HWND hmain;
static HMENU mbar;
static struct oboard bd;
static short bx, by, ch;                /* Feldgroesse, Hoehe des Fensters */
static BYTE over, think, quit, down, sound, level, first;
static WORD want;                       /* Befehl nach dem Rechnen        */
static BYTE mark;                       /* Rahmen auf mx, my              */
static short mx, my;
static char text[64];                   /* Zeile ueber dem Brett          */
static DWORD bg;
static HPEN pgrid;
static HBRUSH bbg, bmark, bman[2];      /* Spieler, Computer              */
static HCURSOR carrow, ccross, cwait;

static const DWORD colors[16] = {
    0x000000, 0xFF0000, 0x0000FF, 0xFF00FF, 0x00FF00, 0xFFFF00, 0x00FFFF, 0xFFFFFF,
    0x808080, 0x800000, 0x000080, 0x800080, 0x008000, 0x808000, 0x008080, 0xC0C0C0 };

/* ---- Bild --------------------------------------------------------------------- */
static void rect(RECT *r, short x0, short y0, short x1, short y1)
{
    r->left = x0;
    r->top = y0;
    r->right = x1;
    r->bottom = y1;
}

static BYTE meets(const RECT *a, const RECT *b)
{
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

/* Feld x, y (0-7, Zeile 0 unten) samt der Linien rundherum */
static void cell_rect(RECT *r, short x, short y)
{
    rect(r, (x + 1) * bx, ch - (y + 2) * by - 1, (x + 2) * bx + 1, ch - (y + 1) * by);
}

static void inval(short x, short y)
{
    RECT r;
    cell_rect(&r, x, y);
    GuiInvalidateRect(hmain, &r, 0);
}

static void text_rect(RECT *r)
{
    rect(r, 0, ch - 10 * by, 10 * bx, ch - 9 * by - 1);
}

static void fill(HDC dc, short x0, short y0, short x1, short y1, HBRUSH b)
{
    RECT r;
    rect(&r, x0, y0, x1, y1);
    GuiFillRect(dc, &r, b);
}

/* Rand: Hintergrund, Schatten, die beiden schraegen Kanten des Bretts */
static void border(HDC dc, short cw)
{
    POINT p[4];
    short l = bx, r = 9 * bx, t = ch - 9 * by, b = ch - by, ex = bx / 4, ey = by / 4;
    fill(dc, 0, 0, cw, t - 1, bbg);
    fill(dc, 0, t - 1, l, ch, bbg);
    fill(dc, r + 1, t - 1, cw, ch, bbg);
    fill(dc, l, b, r + 1, ch, bbg);
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObjectB(dc, GuiGetStockObject(GRAY_BRUSH));
    p[0].x = l;      p[0].y = b;
    p[1].x = l + ex; p[1].y = b + ey;
    p[2].x = r + ex; p[2].y = b + ey;
    p[3].x = r;      p[3].y = b;
    GuiPolygon(dc, p, 4);
    p[0].x = r;      p[0].y = t;
    p[1].x = r + ex; p[1].y = t + ey;
    fill(dc, l + bx / 2, ch - 3 * by / 4 - 1, r + bx / 2 + 1, ch - by / 2,
         GuiGetStockObject(BLACK_BRUSH));
    fill(dc, r + ex, t + by / 2 - 1, r + bx / 2 + 1, ch - by / 2, GuiGetStockObject(BLACK_BRUSH));
    GuiPolygon(dc, p, 4);
}

static void cell(HDC dc, short x, short y, const RECT *r)
{
    short w = bx, h = by, l = r->left, t = r->top + 1, o = (bx < by ? bx : by) / 10;
    BYTE f = bd.f[x][y];
    GuiSelectObjectB(dc, pgrid);
    GuiSelectObjectB(dc, GuiGetStockObject(WHITE_BRUSH));
    GuiRectangle(dc, r->left, r->top, r->right, r->bottom);
    if (x == 7)                         /* Kante des Bretts               */
        fill(dc, r->right - 1, r->top + 1, r->right, r->bottom, GuiGetStockObject(BLACK_BRUSH));
    if (f != O_EMPTY) {
        short dx = w > h ? (w - h) / 2 : 0, dy = h > w ? (h - w) / 2 : 0;
        GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
        GuiSelectObjectB(dc, bman[f == O_COMPUTER]);
        GuiEllipse(dc, l + dx + o, t + dy + o, l + w - dx - o, t + h - dy - o);
    }
    if (mark && x == mx && y == my) {
        RECT q;
        rect(&q, r->left + 1, r->top + 1, r->right - 1, r->bottom - 1);
        GuiFrameRect(dc, &q, bmark);
        rect(&q, r->left + 2, r->top + 2, r->right - 2, r->bottom - 2);
        GuiFrameRect(dc, &q, bmark);
    }
}

static void paint(HDC dc, const RECT *rp)
{
    RECT r, c;
    short x, y;
    GuiGetClientRect(hmain, &c);
    rect(&r, bx, ch - 9 * by - 1, 9 * bx + 1, ch - by);
    if (rp->left < r.left || rp->top < r.top || rp->right > r.right || rp->bottom > r.bottom)
        border(dc, c.right);
    for (x = 0; x < 8; x++)
        for (y = 0; y < 8; y++) {
            cell_rect(&r, x, y);
            if (meets(&r, rp))
                cell(dc, x, y, &r);
        }
    text_rect(&r);
    if (text[0] && meets(&r, rp)) {
        r.bottom++;
        GuiSetBkMode(dc, TRANSPARENT);
        GuiSetTextColor(dc, bg == 0xFFFFFFUL ? 0 : 0xFFFFFFUL);
        GuiDrawTextB(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObjectB(dc, GuiGetStockObject(WHITE_BRUSH));
}

/* Text zeigen, # wird zu n */
static void say(const char *s, short n)
{
    char *p = text;
    RECT r;
    for (; *s; s++)
        if (*s == '#') p = acc_num(p, n, 0);
        else *p++ = *s;
    *p = 0;
    text_rect(&r);
    GuiInvalidateRect(hmain, &r, 0);
}

static void set_mark(BYTE on, short x, short y)
{
    if (mark) inval(mx, my);
    mark = on;
    mx = x;
    my = y;
    if (mark) inval(mx, my);
}

static void beep(void)
{
    if (sound) GuiMessageBeep(0);
}

static void set_bg(DWORD c)
{
    HBRUSH o = bbg;
    bg = c;
    bbg = GuiCreateSolidBrush(c);
    if (o) GuiDeleteObject(o);
}

/* ---- Einstellungen --------------------------------------------------------------- */
static void put_ini(const char *key, WORD v)
{
    static char t[8];
    acc_num(t, v, 0);
    GuiWriteProfile(INI, SEC, key, t);
}

static void save(void)
{
    static char t[12];
    short i;
    t[0] = '0';
    t[1] = 'x';
    for (i = 0; i < 8; i++)
        t[2 + i] = "0123456789abcdef"[(WORD)(bg >> (28 - 4 * i)) & 15];
    t[10] = 0;
    GuiWriteProfile(INI, SEC, "BGColor", t);
    put_ini("PlayerStarts", first);
    put_ini("Sound", sound);
    put_ini("Level", level);
}

static void load(void)
{
    static char t[16];
    char *p = t;
    DWORD v = 0;
    GuiGetProfile(INI, SEC, "BGColor", "0x00800000", t, sizeof(t));
    if (p[0] == '0' && up(p[1]) == 'X')
        p += 2;
    for (; *p; p++) {
        char c = up(*p);
        if (c >= '0' && c <= '9') v = v << 4 | (BYTE)(c - '0');
        else if (c >= 'A' && c <= 'F') v = v << 4 | (BYTE)(c - 'A' + 10);
        else break;
    }
    set_bg(v & 0xFFFFFFUL);
    first = GuiGetProfileInt(INI, SEC, "PlayerStarts", 1) != 0;
    sound = GuiGetProfileInt(INI, SEC, "Sound", 1) != 0;
    level = (BYTE)GuiGetProfileInt(INI, SEC, "Level", 0) & 3;
}

static void menu_state(void)
{
    WORD i;
    for (i = 0; i < 4; i++)
        GuiCheckMenuItem(mbar, ID_LEVEL + i, i == level ? MF_CHECKED : MF_UNCHECKED);
    for (i = 0; i < 16; i++)
        GuiCheckMenuItem(mbar, ID_COLOR + i, bg == colors[i] ? MF_CHECKED : MF_UNCHECKED);
    GuiCheckMenuItem(mbar, ID_FIRST, first ? MF_CHECKED : MF_UNCHECKED);
    GuiCheckMenuItem(mbar, ID_FIRST + 1, first ? MF_UNCHECKED : MF_CHECKED);
    GuiCheckMenuItem(mbar, ID_SOUND, sound ? MF_CHECKED : MF_UNCHECKED);
    GuiEnableMenuItem(mbar, ID_HINT, over ? MF_GRAYED : MF_ENABLED);
    GuiEnableMenuItem(mbar, ID_PASS, over ? MF_GRAYED : MF_ENABLED);
}

/* ---- Spiel ------------------------------------------------------------------------- */
int oth_idle(void)
{
    MSG m;
    while (!quit && GuiPeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) {
            quit = 1;
            break;
        }
        GuiTranslateMessage(&m);
        GuiDispatchMessage(&m);
    }
    return quit || want;
}

static void think_on(void)
{
    think = 1;
    want = 0;
    GuiSetCursor(cwait);
    GuiUpdateWindow(hmain);
}

static void think_off(void)
{
    think = 0;
    if (quit)
        GuiPostQuitMessage(0);
    else {
        GuiSetCursor(carrow);
        if (want)
            GuiPostMessage(hmain, WM_COMMAND, want, 0);
    }
    want = 0;
}

static void move(short x, short y, short who)
{
    struct oboard o;
    short i, j;
    for (i = 0; i < 64; i++)
        o.f[0][i] = bd.f[0][i];
    oth_move(&bd, x, y, who);
    beep();
    for (i = 0; i < 8; i++)
        for (j = 0; j < 8; j++)
            if (bd.f[i][j] != o.f[i][j])
                inval(i, j);
}

/* Spiel aus? */
static BYTE finished(void)
{
    short i, d = 0;
    if (!oth_pass(&bd, O_PLAYER) || !oth_pass(&bd, O_COMPUTER))
        return 0;
    for (i = 0; i < 64; i++)
        d += bd.f[0][i] == O_PLAYER ? 1 : bd.f[0][i] == O_COMPUTER ? -1 : 0;
    over = 1;
    if (!d) say("Das Spiel ist unentschieden.", 0);
    else if (d < 0) say("Sie haben um # Punkte verloren.", -d);
    else say("Sie haben um # Punkte gewonnen.", d);
    beep();
    menu_state();
    return 1;
}

static void computer(void)
{
    short x, y, i;
    think_on();
    while (oth_think(&bd, level + 2, acc_rnd, &x, &y)) {
        move(x, y, O_COMPUTER);
        if (finished() || !oth_pass(&bd, O_PLAYER))
            break;
        say("Sie m\xFCssen aussetzen.", 0);
        for (i = 0; i < 10 && !oth_idle(); i++)
            DosSleep(50);
    }
    think_off();
}

static void place(short x, short y)
{
    if (over || think)
        return;
    set_mark(mark, x, y);
    if (text[0]) say("", 0);
    if (x < 0 || x > 7 || y < 0 || y > 7 || !oth_can(&bd, x, y, O_PLAYER)) {
        beep();
        return;
    }
    move(x, y, O_PLAYER);
    if (finished())
        return;
    if (oth_pass(&bd, O_COMPUTER)) {
        beep();
        say("Ich muss aussetzen.", 0);
    } else
        computer();
}

static void hint(void)
{
    struct oboard o;
    short i, x, y;
    if (over || think)
        return;
    beep();
    for (i = 0; i < 64; i++)            /* Seiten tauschen: Zug fuer uns  */
        o.f[0][i] = bd.f[0][i] == O_EMPTY ? O_EMPTY : O_OPP(bd.f[0][i]);
    think_on();
    if (oth_think(&o, level + 2, acc_rnd, &x, &y))
        set_mark(1, x, y);
    think_off();
}

static void new_game(void)
{
    short i;
    for (i = 0; i < 64; i++)
        bd.f[0][i] = O_EMPTY;
    bd.f[3][3] = bd.f[4][4] = O_PLAYER;
    bd.f[3][4] = bd.f[4][3] = O_COMPUTER;
    over = mark = 0;
    if (bman[0] == GuiGetStockObject(BLACK_BRUSH))
        say("Sie spielen mit den schwarzen Steinen.", 0);
    else
        say("Sie spielen mit den blauen Steinen.", 0);
    menu_state();
    GuiInvalidateRect(hmain, 0, 0);
    beep();
    if (!first)
        computer();
}

/* ---- Fenster ------------------------------------------------------------------------- */
static BYTE field(short px, short py, short *x, short *y)
{
    if (bx <= 0 || by <= 0 || px < bx || ch - py < by)
        return 0;
    *x = px / bx - 1;
    *y = (ch - py) / by - 1;
    return *x < 8 && *y < 8;
}

static void key(WORD k)
{
    POINT p;
    short x = mx, y = my;
    if (over || think)
        return;
    if (!mark) {                        /* Anfang: Feld unter dem Zeiger  */
        GuiGetCursorPos(&p);
        GuiScreenToClient(hmain, &p);
        if (!field(p.x, p.y, &x, &y)) {
            if (k == VK_SPACE || k == VK_RETURN)
                return;
            x = 3;
            y = 4;
        }
    } else if (k == VK_LEFT) x = (x + 7) & 7;
    else if (k == VK_RIGHT) x = (x + 1) & 7;
    else if (k == VK_UP) y = (y + 1) & 7;
    else if (k == VK_DOWN) y = (y + 7) & 7;
    if (k == VK_HOME) { x = 0; y = 7; }
    if (k == VK_END) { x = 7; y = 0; }
    if (k == VK_SPACE || k == VK_RETURN) place(x, y);
    else set_mark(1, x, y);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    short x, y;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        GuiBeginPaint(h, &ps);
        paint(ps.hdc, &ps.rcPaint);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_SIZE:
        ch = (short)HIWORD(lp);
        bx = (short)LOWORD(lp) / 10;
        by = ch / 10;
        GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT)
            return 1;
        break;
    case WM_MOUSEMOVE:
        GuiSetCursor(think ? cwait : !over && field((short)LOWORD(lp), (short)HIWORD(lp), &x, &y) &&
                     oth_can(&bd, x, y, O_PLAYER) ? ccross : carrow);
        return 0;
    case WM_LBUTTONDOWN:
        down = !think;
        return 0;
    case WM_LBUTTONUP:
        if (!down)
            return 0;
        down = 0;
        x = y = -1;
        field((short)LOWORD(lp), (short)HIWORD(lp), &x, &y);
        set_mark(0, 0, 0);
        place(x, y);
        return 0;
    case WM_KEYDOWN:
        if (GuiGetKeyState(VK_CONTROL) < 0) {
            if (wp == 'N') GuiPostMessage(h, WM_COMMAND, ID_NEW, 0);
            else if (wp == 'H') GuiPostMessage(h, WM_COMMAND, ID_HINT, 0);
        } else if (wp == VK_ESCAPE) set_mark(0, 0, 0);
        else if (wp == VK_SPACE || wp == VK_RETURN || (wp >= VK_END && wp <= VK_DOWN)) key(wp);
        return 0;
    case WM_CLOSE:
        if (think) {
            want = ID_EXIT;
            return 0;
        }
        break;
    case WM_COMMAND:
        if (wp >= ID_LEVEL && wp < ID_LEVEL + 4) level = (BYTE)(wp - ID_LEVEL);
        else if (wp >= ID_COLOR && wp < ID_COLOR + 16) {
            set_bg(colors[wp - ID_COLOR]);
            GuiInvalidateRect(h, 0, 0);
        } else if (wp == ID_SOUND) sound = !sound;
        else if (wp == ID_FIRST || wp == ID_FIRST + 1) {
            if (first == (wp == ID_FIRST))
                return 0;
            first = wp == ID_FIRST;
            GuiPostMessage(h, WM_COMMAND, ID_NEW, 0);
        } else {
            switch (wp) {
            case ID_NEW:
                if (think) want = wp;
                else new_game();
                return 0;
            case ID_HINT:
                hint();
                return 0;
            case ID_PASS:
                if (over || think)
                    return 0;
                beep();
                say("Sie setzen aus.", 0);
                computer();
                return 0;
            case ID_EXIT:
                GuiPostMessage(h, WM_CLOSE, 0, 0);
                return 0;
            case ID_INFO:
                GuiAbout(h, "Reversi", "Nach Othello von Peter Wansch (1994), osFree",
                         GuiExtractIcon("REVERSI.EXE", 0));
                return 0;
            }
            break;
        }
        menu_state();
        save();
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

/* Fenster in die Mitte, Brett 400 x 350 */
static void fit(void)
{
    RECT w, c;
    POINT p;
    p.x = p.y = 0;
    GuiGetWindowRect(hmain, &w);
    GuiGetClientRect(hmain, &c);
    GuiClientToScreen(hmain, &p);
    GuiMoveWindow(hmain, (GuiGetSystemMetrics(SM_CXSCREEN) - 400) / 2 - (p.x - w.left),
                  (GuiGetSystemMetrics(SM_CYSCREEN) - 350) / 2 - (p.y - w.top),
                  w.right - w.left - c.right + 400, w.bottom - w.top - c.bottom + 350, 0);
}

static void menus(void)
{
    static const char *const col[16] = {
        "Schwarz", "Blau", "Rot", "Magenta", "Gr\xFCn\0", "Zyan", "Gelb\0\0", "Wei\xDF\0",
        "Dunkelgrau", "Dunkelblau", "Dunkelrot", "Violett", "Dunkelgr\xFCn", "Blaugr\xFCn",
        "Oliv\0", "Hellgrau" };
    HMENU m = GuiCreatePopupMenu(), c;
    WORD i;
    mbar = GuiCreateMenu();
    GuiAppendMenu(m, MF_STRING, ID_NEW, "&Neu\tStrg+N");
    GuiAppendMenu(m, MF_STRING, ID_HINT, "&Tipp\tStrg+H");
    GuiAppendMenu(m, MF_STRING, ID_PASS, "&Aussetzen");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_EXIT, "&Beenden");
    GuiAppendMenu(mbar, MF_POPUP, m, "&Spiel");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, ID_LEVEL, "&Anf\xE4nger");
    GuiAppendMenu(m, MF_STRING, ID_LEVEL + 1, "&Fortgeschrittener");
    GuiAppendMenu(m, MF_STRING, ID_LEVEL + 2, "&Meister");
    GuiAppendMenu(m, MF_STRING, ID_LEVEL + 3, "&Experte");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_FIRST, "&Spieler beginnt");
    GuiAppendMenu(m, MF_STRING, ID_FIRST + 1, "&Computer beginnt");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    c = GuiCreatePopupMenu();
    for (i = 0; i < 16; i++)
        GuiAppendMenu(c, MF_STRING, ID_COLOR + i, col[i]);
    GuiAppendMenu(m, MF_POPUP, c, "&Hintergrundfarbe");
    GuiAppendMenu(m, MF_STRING, ID_SOUND, "&Ton\0\0\0");
    GuiAppendMenu(mbar, MF_POPUP, m, "&Optionen");
    m = GuiCreatePopupMenu();
    GuiHelpMenu(m, HLP_REVERSI, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_INFO, "I&nfo...\0");
    GuiAppendMenu(mbar, MF_POPUP, m, "&Hilfe");
}

void main(void)
{
    HDC dc;
    if (!GuiInit("REVERSI")) {
        puts("REVERSI l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    load();
    pgrid = GuiCreatePen(PS_SOLID, 1, RGB(192, 192, 192));
    bmark = GuiCreateSolidBrush(RGB(0, 128, 0));
    dc = GuiGetDC(0);
    if (GuiGetDeviceCaps(dc, NUMCOLORS) == 2) {
        bman[0] = GuiGetStockObject(BLACK_BRUSH);
        bman[1] = GuiGetStockObject(WHITE_BRUSH);
    } else {
        bman[0] = GuiCreateSolidBrush(RGB(0, 0, 255));
        bman[1] = GuiCreateSolidBrush(RGB(255, 0, 0));
    }
    GuiReleaseDC(0, dc);
    carrow = GuiLoadCursor(IDC_ARROW);
    cwait = GuiLoadCursor(IDC_WAIT);
    ccross = GuiLoadCursor(IDC_CROSS);
    GuiRegisterClass("Reversi", mainproc, CS_HREDRAW | CS_VREDRAW, 0, 0, 0);
    menus();
    hmain = GuiCreateWindow(0, "Reversi", "Reversi", WS_OVERLAPPEDWINDOW, 116, 20, 408, 398, 0, mbar, 0);
    fit();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    new_game();
    GuiRun();
    GuiTerm();
    DosExit(0);
}
