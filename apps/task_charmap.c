/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CHARMAP - Zeichentabelle der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild der Zeichentabelle von Windows 3.1: alle
 * 224 Zeichen einer Schrift in 7 Zeilen zu 32, das gewaehlte vergroessert,
 * solange die Maustaste gedrueckt ist oder die Pfeiltasten wandern. Dopp-
 * elklick oder "Auswaehlen" haengt es an die Zeichenfolge, "Kopieren" legt
 * sie in die Zwischenablage. Unten steht, wie man das Zeichen tippt.
 * Zuletzt benutzte Schrift in WIN.INI [MSUCE] Font= wie Windows.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"

#define ID_FONT  10
#define ID_TEXT  11
#define ID_CLOSE 12
#define ID_SEL   13
#define ID_COPY  14

#define GX   8                          /* Tabelle                        */
#define GY   38
#define CW   17                         /* Abstand der Gitterlinien       */
#define CH   19
#define GW   (32 * CW + 1)
#define GH   (7 * CH + 1)
#define ZW   40                         /* Lupe                           */
#define ZH   44

static HWND hmain, hfont, htext;
static HFONT fcell, fzoom, fedit;
static BYTE sel = ' ', zoom, sym;
static char list[4096], face[32], line[200];

static const char *tail(const char *s) { return s + slen(s) + 1; }

static void cell(BYTE c, RECT *r)
{
    c -= 32;
    r->left = GX + (c & 31) * CW + 1;
    r->top = GY + (c >> 5) * CH + 1;
    r->right = r->left + CW - 1;
    r->bottom = r->top + CH - 1;
}

static void zoomrect(RECT *r)
{
    cell(sel, r);
    r->left += CW / 2 - ZW / 2;
    r->top += CH / 2 - ZH / 2;
    if (r->left < 2) r->left = 2;
    if (r->left > GX + GW + 4 - ZW) r->left = GX + GW + 4 - ZW;
    r->right = r->left + ZW;
    r->bottom = r->top + ZH;
}

static void one(HDC dc, BYTE c, const RECT *r)
{
    char s[2];
    s[0] = (char)c;
    s[1] = 0;
    GuiDrawTextB(dc, s, 1, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void drawcell(HDC dc, BYTE c)
{
    RECT r;
    cell(c, &r);
    GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
    one(dc, c, &r);
    if (c == sel) {
        if (GuiGetFocus() == hmain)
            GuiInvertRect(dc, &r);
        else
            GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    }
}

static void drawzoom(HDC dc)
{
    RECT r, s;
    zoomrect(&r);
    s.left = r.left + 3; s.top = r.top + 3;
    s.right = r.right + 3; s.bottom = r.bottom + 3;
    GuiFillRect(dc, &s, GuiGetStockObject(GRAY_BRUSH));
    GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
    GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    GuiSelectObjectB(dc, fzoom);
    r.left++; r.top++; r.right--; r.bottom--;
    one(dc, sel, &r);
    GuiSelectObjectB(dc, fcell);
}

/* "Taste: a" bzw. "Taste: Alt+0228" */
static void drawkey(HDC dc)
{
    static RECT r = { GX, GY + GH + 8, GX + GW, GY + GH + 26 };
    scopy(line, "Tastenanschlag: ", sizeof(line));
    if (sel == ' ')
        scat(line, "Leertaste", sizeof(line));
    else {
        char *p = line + slen(line);
        if (sel >= 127) {
            scopy(p, "Alt+0", 8);
            p += 5;
            *p++ = (char)('0' + sel / 100);
            *p++ = (char)('0' + sel / 10 % 10);
            *p++ = (char)('0' + sel % 10);
        } else
            *p++ = (char)sel;
        *p = 0;
    }
    GuiFillRect(dc, &r, GuiGetStockObject(LTGRAY_BRUSH));
    GuiSetBkMode(dc, TRANSPARENT);
    GuiDrawTextB(dc, line, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
}

static void paint(HDC dc)
{
    WORD i;
    RECT r;
    HPEN pen = GuiGetStockObject(BLACK_PEN);
    HFONT old;
    GuiSelectObjectB(dc, pen);
    r.left = GX; r.top = GY; r.right = GX + GW; r.bottom = GY + GH;
    GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
    for (i = 0; i <= 32; i++) {
        GuiMoveTo(dc, GX + i * CW, GY);
        GuiLineTo(dc, GX + i * CW, GY + GH);
    }
    for (i = 0; i <= 7; i++) {
        GuiMoveTo(dc, GX, GY + i * CH);
        GuiLineTo(dc, GX + GW, GY + i * CH);
    }
    GuiSetBkMode(dc, TRANSPARENT);
    old = GuiSelectObject(dc, fcell);
    for (i = 32; i < 256; i++)
        drawcell(dc, (BYTE)i);
    if (zoom)
        drawzoom(dc);
    GuiSelectObjectB(dc, old);
    drawkey(dc);
}

/* Auswahl wechseln; z: Lupe zeigen. Unter der Lupe wird neu gemalt */
static void select(BYTE c, BYTE z)
{
    RECT r;
    HDC dc;
    HFONT old;
    BYTE o = sel;
    if (zoom) {
        zoomrect(&r);
        r.right += 3;
        r.bottom += 3;
        sel = c;
        zoom = z;
        GuiInvalidateRect(hmain, &r, 1);
        GuiUpdateWindow(hmain);
    }
    sel = c;
    zoom = z;
    dc = GuiGetDC(hmain);
    GuiSetBkMode(dc, TRANSPARENT);
    old = GuiSelectObject(dc, fcell);
    if (o != c)
        drawcell(dc, o);
    drawcell(dc, c);
    if (z)
        drawzoom(dc);
    GuiSelectObjectB(dc, old);
    drawkey(dc);
    GuiReleaseDC(hmain, dc);
}

static HFONT mkfont(short h, BYTE cs)
{
    static LOGFONT lf;
    lf.lfHeight = h;
    lf.lfWeight = 400;
    lf.lfCharSet = cs;
    scopy(lf.lfFaceName, face, sizeof(lf.lfFaceName));
    return GuiCreateFontIndirect(&lf);
}

static void set_face(const char *name)
{
    const char *p;
    BYTE cs = 0;
    HFONT o1 = fcell, o2 = fzoom, o3 = fedit;
    scopy(face, name, sizeof(face));
    for (p = list; *p; p = tail(p + 1))
        if (same_full(p + 1, face))
            cs = (BYTE)(*p & GFL_SYMBOL ? 2 : *p & GFL_OEM ? 255 : 0);
    sym = cs;
    fcell = mkfont(-13, cs);
    fzoom = mkfont(-30, cs);
    fedit = mkfont(-13, cs);
    GuiSendMessage(htext, WM_SETFONT, fedit, 1);
    if (o1) {
        GuiDeleteObject(o1);
        GuiDeleteObject(o2);
        GuiDeleteObject(o3);
    }
    GuiInvalidateRect(hmain, 0, 1);
}

static void fill_fonts(void)
{
    const char *p;
    short i;
    GuiFontList(list, sizeof(list));
    for (p = list; *p; p = tail(p + 1))
        GuiSendMessageStr(hfont, CB_ADDSTRING, 0, p + 1);
    GuiGetProfile("WIN.INI", "MSUCE", "Font", "", face, sizeof(face));
    i = face[0] ? (short)GuiSendMessageStr(hfont, CB_SELECTSTRING, (WORD)-1, face) : -1;
    if (i < 0)
        i = (short)GuiSendMessageStr(hfont, CB_SELECTSTRING, (WORD)-1, "Symbol");
    if (i < 0) {
        i = 0;
        GuiSendMessage(hfont, CB_SETCURSEL, 0, 0);
    }
    GuiGetWindowText(hfont, line, sizeof(line));
    set_face(line);
}

static void add_char(void)
{
    char s[2];
    s[0] = (char)sel;
    s[1] = 0;
    GuiSendMessageStr(htext, EM_REPLACESEL, 0, s);
}

static void copy(void)
{
    WORD n = GuiGetWindowText(htext, line, sizeof(line));
    if (!n) {                                   /* nichts gesammelt: das  */
        line[0] = (char)sel;                    /* markierte Zeichen      */
        line[1] = 0;
        n = 1;
    }
    if (!GuiOpenClipboard(hmain))
        return;
    GuiEmptyClipboard();
    GuiSetClipboardData(sym == 255 ? CF_OEMTEXT : CF_TEXT, line, n + 1);
    GuiCloseClipboard();
}

static int hit(DWORD lp, BYTE clip)
{
    short x = (short)LOWORD(lp) - GX, y = (short)HIWORD(lp) - GY;
    if (clip) {
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x >= 32 * CW) x = 32 * CW - 1;
        if (y >= 7 * CH) y = 7 * CH - 1;
    } else if (x < 0 || y < 0 || x >= 32 * CW || y >= 7 * CH)
        return -1;
    return 32 + y / CH * 32 + x / CW;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    short c;
    switch (m) {
    case WM_CREATE:
        hmain = h;
        GuiCreateChild("STATIC", "&Schriftart:", SS_LEFT | WS_CHILD | WS_VISIBLE, GX, 12, 78, 18, h, 0xFFFF);
        hfont = GuiCreateWindow(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP |
                                CBS_DROPDOWNLIST | 0x100L, 88, 8, 190, 200, h, ID_FONT, 0);
        GuiCreateChild("STATIC", "&Zeichenfolge:", SS_LEFT | WS_CHILD | WS_VISIBLE, 292, 12, 96, 18, h, 0xFFFF);
        htext = GuiCreateWindow(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP |
                                ES_AUTOHSCROLL, 392, 7, GX + GW - 392, 24, h, ID_TEXT, 0);
        GuiSendMessage(htext, EM_LIMITTEXT, sizeof(line) - 1, 0);
        GuiCreateChild("BUTTON", "Aus&w\xE4hlen", BS_PUSHBUTTON | WS_TABSTOP | WS_CHILD | WS_VISIBLE,
                       GX + GW - 276, GY + GH + 28, 88, 26, h, ID_SEL);
        GuiCreateChild("BUTTON", "&Kopieren", BS_PUSHBUTTON | WS_TABSTOP | WS_CHILD | WS_VISIBLE,
                       GX + GW - 182, GY + GH + 28, 88, 26, h, ID_COPY);
        GuiCreateChild("BUTTON", "Schlie\xDF" "en", BS_PUSHBUTTON | WS_TABSTOP | WS_CHILD | WS_VISIBLE,
                       GX + GW - 88, GY + GH + 28, 88, 26, h, ID_CLOSE);
        fill_fonts();
        return 0;
    case WM_PAINT:
        paint(GuiBeginPaint(h, &ps));
        GuiEndPaint(h, &ps);
        return 0;
    case WM_CTLCOLOR:
        if (HIWORD(lp) == CTLCOLOR_BTN || HIWORD(lp) == CTLCOLOR_STATIC)
            return acc_gray(wp, lp);
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        select(sel, 0);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        c = hit(lp, 0);
        if (c < 0)
            return 0;
        GuiSetFocus(h);
        if (m == WM_LBUTTONDBLCLK) {
            select((BYTE)c, 0);
            add_char();
            return 0;
        }
        GuiSetCapture(h);
        select((BYTE)c, 1);
        return 0;
    case WM_MOUSEMOVE:
        if (zoom && (wp & 1)) {
            c = hit(lp, 1);
            if (c != sel)
                select((BYTE)c, 1);
        }
        return 0;
    case WM_LBUTTONUP:
        GuiReleaseCapture();
        if (zoom)
            select(sel, 0);
        return 0;
    case WM_KEYDOWN:
        c = sel;
        switch (wp) {
        case VK_LEFT: c--; break;
        case VK_RIGHT: c++; break;
        case VK_UP: c -= 32; break;
        case VK_DOWN: c += 32; break;
        case VK_HOME: c = 32; break;
        case VK_END: c = 255; break;
        default: return 0;
        }
        if (c >= 32 && c < 256)
            select((BYTE)c, 1);
        return 0;
    case WM_CHAR:
        if (wp > ' ' && wp < 256)
            select((BYTE)wp, 1);
        return 0;
    case WM_COMMAND:
        switch (wp) {
        case ID_FONT:
            if (HIWORD(lp) == CBN_SELCHANGE) {
                c = (short)GuiSendMessage(hfont, CB_GETCURSEL, 0, 0);
                if (c >= 0) {
                    line[0] = 0;
                    GuiSendMessageBuf(hfont, CB_GETLBTEXT, c, line, 40, 1);
                    set_face(line);
                }
            }
            return 0;
        case ID_SEL:
        case IDOK: add_char(); return 0;
        case ID_COPY: copy(); return 0;
        case ID_CLOSE:
        case IDCANCEL: GuiPostMessage(h, WM_CLOSE, 0, 0); return 0;
        }
        break;
    case WM_DESTROY:
        GuiWriteProfile("WIN.INI", "MSUCE", "Font", face);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    MSG msg;
    if (!GuiInit("CHARMAP")) {
        puts("CHARMAP l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("CharMap", mainproc, CS_DBLCLKS, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiCreateWindow(0, "CharMap", "Zeichentabelle", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                    WS_MINIMIZEBOX, 30, 60, GX + GW + 10, GY + GH + 84, 0, 0, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hmain);
    GuiHelpKey(HLP_CHARMAP);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        /* Pfeile gehoeren der Tabelle, sonst Tabulator usw. wie im Dialog */
        if (msg.hwnd == hmain && (msg.message == WM_KEYDOWN || msg.message == WM_KEYUP) &&
            msg.wParam >= VK_END && msg.wParam <= VK_DOWN) {
            GuiDispatchMessage(&msg);
            continue;
        }
        if (msg.hwnd == hmain && msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            add_char();
            continue;
        }
        if (GuiIsDialogMessage(hmain, &msg))
            continue;
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
