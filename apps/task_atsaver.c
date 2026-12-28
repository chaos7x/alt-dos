/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ATSAVER.SCR - Bildschirmschoner der Oberflaeche (23.12.2026,
 * docs/GUI-NATIV.md "Systemsteuerung"). Eigener Entwurf, FX-Programm mit
 * der Endung .SCR; Aufruf wie bei Windows 3.1:
 *   /s [n]  laufen, bis Maus oder Taste kommen (GUI.EXE startet ihn mit /s;
 *           mit n Probelauf dieser Art, ohne Kennwort)
 *   /c [n]  einrichten (auch ohne Angabe)
 * Vier Arten (n = Art=): 0 schwarzer Schirm, 1 Sternenfeld, 2 Polygone,
 * 3 Laufzeile; in der Systemsteuerung (CTLDESK) stehen sie einzeln. CONTROL.INI
 * [Schoner.AT-DOS] Art=, Tempo= (1-10), Sterne=, Text=, Farbe=, Lage= (1 =
 * Mitte), Schutz= und Kennwort= (savepw.c). Je Takt wird nur wenig
 * gezeichnet, damit ein 286 oder 386SX nebenher weiterarbeiten kann.
 * In der 7.x (FAPI32) derselbe Text; dort liegt das Fenster vor allen anderen.
 */
#include "fapi.h"
#include "atgui.h"
#include "crypto.h"
#include "savepw.c"

#define NSTAR   100
#define NPOLY   2                       /* Vierecke ...                   */
#define NSPUR   5                       /* ... mit so vielen Bildern Spur */
#define NFARB   7

#define ini pw_ini
#define sec pw_sec
static const char *const art_name[4] = { "Schwarzer Schirm", "Sternenfeld", "Polygone",
                                         "Laufzeile" };
static const char *const farb_name[NFARB] = { "Gelb\0\0", "Wei\xDF", "Rot\0", "Gr\xFCn", "Blau",
                                              "T\xFCrkis", "Violett" };
static const DWORD farb[NFARB] = { 0x00FFFFUL, 0xFFFFFFUL, 0x0000FFUL, 0x00FF00UL, 0xFF0000UL,
                                   0xFFFF00UL, 0xFF00FFUL };
static short art, tempo, nstar, tfarb, mitte, sw, sh, mx = -1, my;
static short schutz, frag;              /* Kennwort noetig, fragt gerade  */
static char text[80];
static BYTE tpl[700];
static WORD rnd = 1;
static HFONT font;

static short slen(const char *s) { short n = 0; while (s[n]) n++; return n; }
static WORD zufall(WORD n)              /* 0..n-1                         */
{
    rnd = (rnd * 25173U + 13849U) & 0xFFFF;
    return (rnd ^ rnd >> 7) % n;
}

/* ---- Sterne: Ort in der Tiefe, je Takt naeher ---- */
static struct { short x, y, z, px, py; } st[NSTAR];
static void punkt(HDC dc, short x, short y, short g, BOOL an)
{
    GuiPatBlt(dc, x, y, g, g, an ? 0x00FF0062UL : 0x00000042UL);    /* WHITENESS/BLACKNESS */
}
static void sterne(HDC dc)
{
    short i, x, y;
    for (i = 0; i < nstar; i++) {
        if (st[i].px >= 0)
            punkt(dc, st[i].px, st[i].py, st[i].z < 20 ? 3 : st[i].z < 40 ? 2 : 1, 0);
        st[i].z -= (tempo + 1) >> 1;
        if (st[i].z > 4) {
            x = sw / 2 + st[i].x / st[i].z;
            y = sh / 2 + st[i].y / st[i].z;
        } else
            x = -1;
        if (x < 0 || y < 0 || x >= sw - 3 || y >= sh - 3) {
            st[i].x = (short)(zufall(16000) - 8000) * 2;
            st[i].y = (short)(zufall(12000) - 6000) * 2;
            st[i].z = 60 + zufall(60);
            st[i].px = -1;
            continue;
        }
        st[i].px = x;
        st[i].py = y;
        punkt(dc, x, y, st[i].z < 20 ? 3 : st[i].z < 40 ? 2 : 1, 1);
    }
}

/* ---- Polygone: Vierecke, deren Ecken an den Raendern abprallen; hinter
   dem neuen verschwindet das aelteste Bild ---- */
static struct { POINT e[NSPUR][4]; short v[4][2]; BYTE da[NSPUR]; } pg[NPOLY];
static short pk;
static void viereck(HDC dc, const POINT *e, DWORD c)
{
    HPEN p = GuiCreatePen(PS_SOLID, 1, c);
    HGDIOBJ o = GuiSelectObject(dc, p);
    GuiPolygon(dc, e, 4);
    GuiSelectObjectB(dc, o);
    GuiDeleteObject(p);
}
static short prall(short x, short *v, short g)
{
    x += *v;
    if (x < 0 || x >= g) {
        *v = (short)(2 + zufall(tempo * 2)) * (x < 0 ? 1 : -1);
        x = x < 0 ? 0 : g - 1;
    }
    return x;
}
static void polygone(HDC dc)
{
    static WORD t;
    short n = (pk + 1) % NSPUR, i, k;
    HGDIOBJ b = GuiSelectObject(dc, GuiGetStockObject(NULL_BRUSH));
    for (i = 0; i < NPOLY; i++) {
        if (pg[i].da[n])
            viereck(dc, pg[i].e[n], 0);
        for (k = 0; k < 4; k++) {
            pg[i].e[n][k].x = prall(pg[i].e[pk][k].x, &pg[i].v[k][0], sw);
            pg[i].e[n][k].y = prall(pg[i].e[pk][k].y, &pg[i].v[k][1], sh);
        }
        viereck(dc, pg[i].e[n], farb[(t / 60 + i * 3) % NFARB]);
        pg[i].da[n] = 1;
    }
    GuiSelectObjectB(dc, b);
    t++;
    pk = n;
}

/* ---- Laufzeile von rechts nach links ---- */
static short tx, ty, tw, th;
static void lauf(HDC dc)
{
    HGDIOBJ o = GuiSelectObject(dc, font);
    RECT r;
    if (!tw) {
        DWORD e = GuiGetTextExtent(dc, text, slen(text));
        tw = (short)LOWORD(e) + 8;
        th = (short)HIWORD(e);
        tx = sw;
        ty = mitte ? (sh - th) / 2 : zufall(sh - th);
    }
    tx -= 1 + tempo;
    GuiSetTextColor(dc, farb[tfarb]);
    GuiSetBkColor(dc, 0);
    GuiSetBkMode(dc, OPAQUE);
    r.left = tx + tw - 12;                      /* Rest hinter dem Text,
                                                   knapp in ihn hinein    */
    r.right = r.left + 24;
    r.top = ty;
    r.bottom = ty + th;
    GuiFillRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    GuiTextOut(dc, tx, ty, text, slen(text));   /* deckt sich sonst selbst */
    if (tx + tw + 16 < 0) {
        tx = sw;
        ty = mitte ? (sh - th) / 2 : zufall(sh - th);
    }
    GuiSelectObjectB(dc, o);
}

static void mitten(HWND h)              /* Dialog in die Bildmitte        */
{
    RECT r;
    GuiGetWindowRect(h, &r);
    GuiSetWindowPos(h, 0, (GuiGetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) >> 1,
                    (GuiGetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) >> 1, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER);
}

/* ---- Kennwort ---- */
static long d_frag(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char p[PW_MAX + 1];
    short i;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        mitten(h);
        GuiSendDlgItemMessage(h, 11, EM_LIMITTEXT, PW_MAX, 0);
        GuiSetTimer(h, 1, 30000);               /* niemand da: weiter     */
        return 1;
    case WM_TIMER:
        wp = IDCANCEL;
        break;
    case WM_SYSCOMMAND:                         /* kein zweiter Schoner   */
        return (wp & 0xFFF0) == 0xF140;
    case WM_COMMAND:
        if (wp != IDOK && wp != IDCANCEL)
            return 0;
        break;
    default:
        return 0;
    }
    if (wp == IDOK) {
        GuiGetDlgItemText(h, 11, p, sizeof(p));
        i = pw_ok(p);
        for (wp = 0; wp < PW_MAX; wp++)
            p[wp] = 0;
        if (!i) {
            GuiSetDlgItemText(h, 12, "Das Kennwort ist falsch.");
            GuiSetDlgItemText(h, 11, "");
            GuiSetFocus(GuiGetDlgItem(h, 11));
            GuiSetTimer(h, 1, 30000);
            return 1;
        }
        wp = IDOK;
    }
    GuiKillTimer(h, 1);
    GuiEndDialog(h, wp);
    return 1;
}
static void leer(void)                  /* Schirm ist schwarz: von vorn   */
{
    short i, k;
    for (i = 0; i < NSTAR; i++)
        st[i].px = -1;
    for (i = 0; i < NPOLY; i++)
        for (k = 0; k < NSPUR; k++)
            pg[i].da[k] = 0;
}
static short fragen(HWND h)             /* 1 = Kennwort stimmt            */
{
    struct dlgb d;
    short r;
    GuiKillTimer(h, 1);
    GuiShowCursor(1);
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION, -1, -1, 190, 74, art_name[art]);
    DlgItem(&d, 8, 8, 174, 10, 12, SS_LEFT, "STATIC", "Der Bildschirm ist gesperrt.");
    DlgItem(&d, 8, 28, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "&Kennwort:");
    DlgItem(&d, 50, 26, 132, 12, 11, ES_PASSWORD | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
            "EDIT", "");
    DlgItem(&d, 41, 50, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 99, 50, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    r = GuiDialogBox(tpl, d.n, h, d_frag, 0) == IDOK;
    GuiShowCursor(0);
    if (!r) {
        leer();
        mx = -1;
        GuiInvalidateRect(h, 0, 1);
        GuiSetFocus(h);
        if (art)
            GuiSetTimer(h, 1, 55);
    }
    return r;
}

static long proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    HDC dc;
    short x, y;
    switch (m) {
    case WM_TIMER:
        dc = GuiGetDC(h);
        if (art == 1) sterne(dc);
        else if (art == 2) polygone(dc);
        else if (art == 3) lauf(dc);
        GuiReleaseDC(h, dc);
        return 0;
    case WM_MOUSEMOVE:                          /* erst ab 4 Punkten      */
        x = (short)LOWORD(lp);
        y = (short)HIWORD(lp);
        if (mx < 0) {
            mx = x;
            my = y;
        }
        if (x - mx < 4 && mx - x < 4 && y - my < 4 && my - y < 4)
            return 0;
        /* weiter */
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_CLOSE:
        if (!schutz)
            GuiDestroyWindow(h);
        else if (!frag) {
            frag = 1;
            GuiPostMessage(h, WM_USER, 0, 0);
        }
        return 0;
    case WM_USER:
        if (fragen(h))
            GuiDestroyWindow(h);
        else
            frag = 0;
        return 0;
    case WM_USER + 1:                           /* gesperrt: wieder vorn  */
        if (!frag)
            GuiSetActiveWindow(h);
        return 0;
    case WM_ACTIVATE:                           /* anderes Programm vorn  */
        if (!wp && !frag)
            GuiPostMessage(h, schutz ? WM_USER + 1 : WM_CLOSE, 0, 0);
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == 0xF140)            /* laeuft schon           */
            return 0;
        break;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static void laufen(void)
{
    static LOGFONT lf;
    WORD i, k;
    HWND h;
    static unsigned short now[2];
    DosGetDateTime(now);
    rnd = now[1] | 1;
    sw = GuiGetSystemMetrics(SM_CXSCREEN);
    sh = GuiGetSystemMetrics(SM_CYSCREEN);
    leer();
    for (i = 0; i < NPOLY; i++)
        for (k = 0; k < 4; k++) {
            pg[i].e[0][k].x = zufall(sw);
            pg[i].e[0][k].y = zufall(sh);
            pg[i].v[k][0] = 2 + zufall(tempo * 2);
            pg[i].v[k][1] = 2 + zufall(tempo * 2);
        }
    lf.lfHeight = sh / 8;
    lf.lfWeight = 700;
    lf.lfFaceName[0] = 'A'; lf.lfFaceName[1] = 'r'; lf.lfFaceName[2] = 'i';
    lf.lfFaceName[3] = 'a'; lf.lfFaceName[4] = 'l';
    font = GuiCreateFontIndirect(&lf);
    GuiRegisterClass("AtSaver", proc, 0, GuiGetStockObject(BLACK_BRUSH), 0, 0);
    h = GuiCreateWindow(WS_EX_TOPMOST, "AtSaver", "Bildschirmschoner", WS_POPUP | WS_VISIBLE,
                        0, 0, sw, sh, 0, 0, 0);
    if (!h)
        return;
    GuiSetActiveWindow(h);
    GuiSetFocus(h);
    GuiUpdateWindow(h);
    GuiShowCursor(0);
    if (art)
        GuiSetTimer(h, 1, 55);
    GuiRun();
    GuiShowCursor(1);
    GuiDeleteObject(font);
}

static long d_ein(HWND h, WORD m, WORD wp, DWORD lp)
{
    HWND c;
    short i, v;
    switch (m) {
    case WM_INITDIALOG:
        mitten(h);
        c = GuiGetDlgItem(h, 10);
        GuiSetScrollRange(c, SB_CTL, 1, 10, 0);
        GuiSetScrollPos(c, SB_CTL, tempo, 1);
        if (art == 1) {
            c = GuiGetDlgItem(h, 11);
            GuiSetScrollRange(c, SB_CTL, 1, 10, 0);
            GuiSetScrollPos(c, SB_CTL, nstar / 10, 1);
        } else if (art == 3) {
            GuiSendDlgItemMessage(h, 12, EM_LIMITTEXT, sizeof(text) - 1, 0);
            GuiSetDlgItemText(h, 12, text);
            for (i = 0; i < NFARB; i++)
                GuiSendMessageStr(GuiGetDlgItem(h, 13), CB_ADDSTRING, 0, farb_name[i]);
            GuiSendDlgItemMessage(h, 13, CB_SETCURSEL, tfarb, 0);
            GuiCheckDlgButton(h, 14, mitte);
        }
        return 1;
    case WM_HSCROLL:
        c = HIWORD(lp);
        v = GuiGetScrollPos(c, SB_CTL);
        switch (wp) {
        case SB_LINEUP: v--; break;
        case SB_LINEDOWN: v++; break;
        case SB_PAGEUP: v -= 3; break;
        case SB_PAGEDOWN: v += 3; break;
        case SB_THUMBPOSITION: case SB_THUMBTRACK: v = (short)LOWORD(lp); break;
        case SB_LEFT: v = 1; break;
        case SB_RIGHT: v = 10; break;
        }
        GuiSetScrollPos(c, SB_CTL, v < 1 ? 1 : v > 10 ? 10 : v, 1);
        return 1;
    case WM_COMMAND:
        break;
    default:
        return 0;
    }
    if (wp == IDOK) {
        tempo = GuiGetScrollPos(GuiGetDlgItem(h, 10), SB_CTL);
        if (art == 1)
            nstar = GuiGetScrollPos(GuiGetDlgItem(h, 11), SB_CTL) * 10;
        else if (art == 3) {
            GuiGetDlgItemText(h, 12, text, sizeof(text));
            tfarb = (short)GuiSendDlgItemMessage(h, 13, CB_GETCURSEL, 0, 0);
            mitte = GuiIsDlgButtonChecked(h, 14) != 0;
        }
    }
    if (wp == IDOK || wp == IDCANCEL) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void put(const char *key, WORD v)
{
    char t[6], z[6];
    short n = 0, i = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n)
        z[i++] = t[--n];
    z[i] = 0;
    GuiWriteProfile(ini, sec, key, z);
}
static void einrichten(void)
{
    struct dlgb d;
    short y = 26;
    if (!art) {
        GuiMessageBox(0, "Dieser Bildschirmschoner hat nichts einzustellen.",
                      art_name[0], MB_OK | MB_ICONINFORMATION);
        return;
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 200,
             art == 1 ? 66 : art == 2 ? 50 : 100, art_name[art]);
    DlgItem(&d, 8, 10, 48, 10, 0xFFFF, SS_LEFT, "STATIC", "&Tempo:");
    DlgItem(&d, 58, 10, 134, 10, 10, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    if (art == 1) {
        DlgItem(&d, 8, 26, 48, 10, 0xFFFF, SS_LEFT, "STATIC", "&Sterne:");
        DlgItem(&d, 58, 26, 134, 10, 11, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
        y = 42;
    } else if (art == 3) {
        DlgItem(&d, 8, 28, 48, 10, 0xFFFF, SS_LEFT, "STATIC", "Te&xt:");
        DlgItem(&d, 58, 26, 134, 12, 12, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
        DlgItem(&d, 8, 46, 48, 10, 0xFFFF, SS_LEFT, "STATIC", "&Farbe:");
        DlgItem(&d, 58, 44, 60, 80, 13, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX",
                "");
        DlgItem(&d, 8, 60, 184, 12, 14, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
                "&Immer in der Bildmitte");
        y = 78;
    }
    DlgItem(&d, 46, y + 4, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 104, y + 4, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(tpl, d.n, 0, d_ein, 0) != IDOK)
        return;
    put("Tempo", tempo);
    if (art == 1)
        put("Sterne", nstar);
    if (art == 3) {
        GuiWriteProfile(ini, sec, "Text", text);
        put("Farbe", tfarb);
        put("Lage", mitte);
    }
}
static short grenz(short v, short lo, short hi) { return v < lo ? lo : v > hi ? hi : v; }

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *a = args;
    BYTE lauf_an;
    if (!GuiInit("ATSAVER")) {
        puts("ATSAVER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    while (*a == ' ')
        a++;
    if (*a == '/' || *a == '-')
        a++;
    art = GuiGetProfileInt(ini, sec, "Art", 1) & 3;
    tempo = grenz(GuiGetProfileInt(ini, sec, "Tempo", 5), 1, 10);
    nstar = grenz(GuiGetProfileInt(ini, sec, "Sterne", 40), 10, NSTAR);
    tfarb = grenz(GuiGetProfileInt(ini, sec, "Farbe", 0), 0, NFARB - 1);
    mitte = GuiGetProfileInt(ini, sec, "Lage", 0) != 0;
    GuiGetProfile(ini, sec, "Text", "AT-DOS", text, sizeof(text));
    schutz = GuiGetProfileInt(ini, sec, "Schutz", 0) && pw_ok(0);
    lauf_an = *a == 's' || *a == 'S';
    if (*a)
        a++;
    while (*a == ' ')
        a++;
    if (*a >= '0' && *a <= '3') {               /* Probe aus CTLDESK      */
        art = *a - '0';
        schutz = 0;
    }
    if (lauf_an)
        laufen();
    else
        einrichten();
    GuiTerm();
    DosExit(0);
}
