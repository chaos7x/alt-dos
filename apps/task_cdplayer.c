/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CDPLAYER - CD-Spieler der Oberflaeche (docs/MULTIMEDIA.md Stufe 3)
 *
 * Eigener Entwurf: oben eine Anzeige (Spur, Zeit in der Spur, Zustand),
 * darunter die Spuren der CD als Liste (Doppelklick spielt), dazu
 * Knoepfe Zurueck, Wiedergabe, Pause, Stopp, Vor, Auswerfen. Der Ton
 * laeuft im Laufwerk und kommt ueber das CD-Kabel in die Soundkarte;
 * das Programm steuert nur ueber FAPI_CDAUDIO (wie CDPLAY.EXE) und
 * fragt zweimal je Sekunde den Zustand ab. Ohne CD sieht es alle zwei
 * Sekunden nach, ob eine eingelegt wurde. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"

#define ID_ZURUECK  1
#define ID_PLAY     2
#define ID_PAUSE    3
#define ID_STOP     4
#define ID_VOR      5
#define ID_AUSWURF  6
#define ID_LISTE    10
#define ID_ENDE     20
#define ID_INFO     21

#define AW 330                          /* Breite der Anzeige            */
#define AH 44

static const char app[] = "CD-Spieler";
static HWND hmain, hlist, hbtn[6];
static unsigned drv = 0xFFFF;           /* Laufwerk, FFFF = keins        */
static struct fapi_cdaudio q;
static unsigned char buf[808];
static unsigned long st[100], lead;     /* Anfang je Spur, Auslauf       */
static unsigned char ctl[100], first, last, have;
static unsigned char ast = 0x15, cur;   /* Audiostatus, aktuelle Spur    */
static unsigned long rel;               /* Stelle in der Spur (Bloecke)  */
static unsigned char tick;

static unsigned cd(unsigned fn, unsigned long a, unsigned long b, unsigned n)
{
    q.a = a;
    q.b = b;
    q.len = n;
    q.buf = (unsigned)buf;
    return fapi_call(FAPI_CDAUDIO, drv, fn, (unsigned)&q);
}
static unsigned long be32(unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
/* Bloecke als m:ss nach t */
static char *mmss(char *t, unsigned long f)
{
    unsigned s = 0, m = 0;
    while (f >= 4500UL) {
        f -= 4500UL;
        m++;
    }
    while (f >= 75) {
        f -= 75;
        s++;
    }
    if (m >= 10)
        *t++ = (char)('0' + m / 10 % 10);
    *t++ = (char)('0' + m % 10);
    *t++ = ':';
    *t++ = (char)('0' + s / 10);
    *t++ = (char)('0' + s % 10);
    *t = 0;
    return t;
}

/* erstes CD-Laufwerk (wie CDPLAY) */
static void find_drive(void)
{
    unsigned d, rc;
    for (d = 2; d < 26; d++) {
        drv = d;
        rc = cd(CDA_STATUS, 0, 0, 16);
        if (!FAPI_FAILED(rc) || rc == FAPI_ERR_NOTREADY)
            return;
        if (rc == FAPI_ERROR && !FAPI_FAILED(cd(CDA_TOC, 0, 0, 4)))
            return;
    }
    drv = 0xFFFF;
}

/* Inhaltsverzeichnis lesen und die Liste fuellen */
static void load_toc(void)
{
    unsigned n, i;
    unsigned char *e;
    char t[40], *p;
    have = 0;
    GuiSendMessage(hlist, LB_RESETCONTENT, 0, 0);
    if (drv == 0xFFFF || FAPI_FAILED(cd(CDA_TOC, 0, 0, sizeof(buf))))
        return;
    n = q.len;
    first = buf[2];
    last = buf[3];
    if (n < 12 || !first || last < first || last - first > 98)
        return;
    lead = 0;
    for (e = buf + 4; e + 8 <= buf + n; e += 8) {
        if (e[2] == 0xAA)
            lead = be32(e + 4);
        else if (e[2] >= first && e[2] <= last) {
            st[e[2] - first] = be32(e + 4);
            ctl[e[2] - first] = e[1];
        }
    }
    if (!lead)
        return;
    have = 1;
    for (i = 0; i <= (unsigned)(last - first); i++) {
        p = t;
        *p++ = 'S'; *p++ = 'p'; *p++ = 'u'; *p++ = 'r'; *p++ = ' ';
        if (first + i >= 10)
            *p++ = (char)('0' + (first + i) / 10);
        *p++ = (char)('0' + (first + i) % 10);
        *p++ = ' '; *p++ = ' '; *p++ = ' ';
        if (first + i < 10)
            *p++ = ' ';
        p = mmss(p, (i < (unsigned)(last - first) ? st[i + 1] : lead) - st[i]);
        if (ctl[i] & 4) {
            *p++ = ' '; *p++ = '('; *p++ = 'D'; *p++ = 'a'; *p++ = 't'; *p++ = 'e'; *p++ = 'n';
            *p++ = ')';
        }
        *p = 0;
        GuiSendMessageStr(hlist, LB_ADDSTRING, 0, t);
    }
    GuiSendMessage(hlist, LB_SETCURSEL, 0, 0);
}

static void status(void)
{
    if (drv == 0xFFFF || !have || FAPI_FAILED(cd(CDA_STATUS, 0, 0, 16))) {
        ast = 0x15;
        return;
    }
    ast = buf[1];
    if (ast == 0x11 || ast == 0x12) {
        cur = buf[6];
        rel = (buf[12] & 0x80) ? 0 : be32(buf + 12);
    } else if (ast != 0x11)
        cur = 0;
}

static void enable(void)
{
    GuiEnableWindow(hbtn[0], have && cur);
    GuiEnableWindow(hbtn[1], have && ast != 0x11);
    GuiEnableWindow(hbtn[2], have && (ast == 0x11 || ast == 0x12));
    GuiEnableWindow(hbtn[3], have && (ast == 0x11 || ast == 0x12));
    GuiEnableWindow(hbtn[4], have && cur && cur < last);
    GuiEnableWindow(hbtn[5], drv != 0xFFFF);
}

static void play_from(unsigned char tr)
{
    if (!have || tr < first || tr > last)
        return;
    if (ctl[tr - first] & 4) {          /* Datenspur: die naechste       */
        while (tr <= last && (ctl[tr - first] & 4))
            tr++;
        if (tr > last)
            return;
    }
    if (!FAPI_FAILED(cd(CDA_PLAY, st[tr - first], lead, 0))) {
        ast = 0x11;
        cur = tr;
        rel = 0;
    }
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    RECT r;
    HBRUSH b;
    char t[40], *p;
    r.left = 8;
    r.top = 8;
    r.right = 8 + AW;
    r.bottom = 8 + AH;
    b = GuiCreateSolidBrush(RGB(0, 0, 0));
    GuiFillRect(dc, &r, b);
    GuiDeleteObject(b);
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSetTextColor(dc, RGB(0, 255, 0));
    p = t;
    if (drv == 0xFFFF)
        scopy(t, "Kein CD-Laufwerk", sizeof(t));
    else if (!have)
        scopy(t, "Keine Audio-CD eingelegt", sizeof(t));
    else if (cur) {
        *p++ = '['; *p++ = (char)('0' + cur / 10); *p++ = (char)('0' + cur % 10);
        *p++ = ']'; *p++ = ' '; *p++ = ' ';
        p = mmss(p, rel);
        scopy(p, ast == 0x12 ? "   Pause" : "", 10);
    } else {
        *p++ = '['; *p++ = (char)('0' + first / 10); *p++ = (char)('0' + first % 10);
        *p++ = '-'; *p++ = (char)('0' + last / 10); *p++ = (char)('0' + last % 10);
        *p++ = ']'; *p++ = ' '; *p++ = ' ';
        mmss(p, lead - st[0]);
    }
    r.top += 4;
    GuiDrawTextB(dc, t, -1, &r, DT_CENTER | DT_SINGLELINE);
    if (drv != 0xFFFF) {
        r.top += 18;
        t[0] = 'L'; t[1] = 'a'; t[2] = 'u'; t[3] = 'f'; t[4] = 'w'; t[5] = 'e';
        t[6] = 'r'; t[7] = 'k'; t[8] = ' '; t[9] = (char)('A' + drv); t[10] = ':'; t[11] = 0;
        GuiSetTextColor(dc, RGB(0, 160, 0));
        GuiDrawTextB(dc, t, -1, &r, DT_CENTER | DT_SINGLELINE);
    }
    GuiEndPaint(h, &ps);
}

static void show(void)
{
    static RECT r = { 8, 8, 8 + AW, 8 + AH };
    GuiInvalidateRect(hmain, &r, 0);
    enable();
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const char *lab[6] = { "|<<", "Spielen", "Pause", "Stopp", ">>|", "Auswurf" };
    short i;
    switch (m) {
    case WM_CREATE:
        for (i = 0; i < 6; i++)
            hbtn[i] = GuiCreateWindow(0, "BUTTON", lab[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      8 + i * 55, 8 + AH + 6, 53, 24, h, ID_ZURUECK + i, 0);
        hlist = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER |
                                WS_VSCROLL | LBS_NOTIFY, 8, 8 + AH + 36, AW, 120, h, ID_LISTE, 0);
        GuiSetTimer(h, 1, 500);
        return 0;
    case WM_TIMER: {
        unsigned char oa = ast, oc = cur;
        unsigned long orl = rel;
        if (drv == 0xFFFF || !have) {   /* ohne CD: alle 2 s nachsehen   */
            if (++tick % 4)
                return 0;
            if (drv == 0xFFFF)
                find_drive();
            load_toc();
            status();
            show();
            return 0;
        }
        status();
        if (ast == 0x15 && have && FAPI_FAILED(cd(CDA_TOC, 0, 0, 4))) {
            load_toc();                 /* CD heraus                      */
            show();
            return 0;
        }
        if (ast != oa || cur != oc || rel != orl)
            show();
        if (cur && cur != oc)
            GuiSendMessage(hlist, LB_SETCURSEL, cur - first, 0);
        return 0;
    }
    case WM_COMMAND:
        if (wp != ID_LISTE)
            GuiSetFocus(hlist);
        switch (wp) {
        case ID_LISTE:
            if (HIWORD(lp) == LBN_DBLCLK)
                play_from((unsigned char)(first + (short)GuiSendMessage(hlist, LB_GETCURSEL, 0, 0)));
            break;
        case ID_PLAY:
            if (ast == 0x12)
                cd(CDA_RESUME, 0, 0, 0);
            else {
                i = (short)GuiSendMessage(hlist, LB_GETCURSEL, 0, 0);
                play_from((unsigned char)(first + (i < 0 ? 0 : i)));
            }
            break;
        case ID_PAUSE:
            cd(ast == 0x12 ? CDA_RESUME : CDA_PAUSE, 0, 0, 0);
            break;
        case ID_STOP:
            cd(CDA_STOP, 0, 0, 0);
            cur = 0;
            break;
        case ID_ZURUECK:                /* in der Spur: an den Anfang    */
            play_from((unsigned char)(rel >= 150 || cur <= first ? cur : cur - 1));
            break;
        case ID_VOR:
            play_from((unsigned char)(cur + 1));
            break;
        case ID_AUSWURF:
            cd(CDA_STOP, 0, 0, 0);
            fapi_call(FAPI_EJECT, drv, 0, 0);
            have = 0;
            cur = 0;
            GuiSendMessage(hlist, LB_RESETCONTENT, 0, 0);
            break;
        case ID_ENDE:
            GuiSendMessage(h, WM_CLOSE, 0, 0);
            return 0;
        case ID_INFO:
#ifdef FAPI32               /* je ganz: nls.py sucht den Text am Stueck */
            GuiMessageBox(h, "CD-Spieler der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Spielt Audio-CDs im CD-Laufwerk. Der Ton kommt\n"
                          "\xFC" "ber die Soundkarte (Lautst\xE4rke\n"
                          "in der Systemsteuerung oder mit MIXER CD).\n\n"
                          "Doppelklick auf eine Spur spielt sie. Die CD spielt\n"
                          "weiter, wenn das Programm endet.",
                          app, MB_OK | MB_ICONINFORMATION);
#else
            GuiMessageBox(h, "CD-Spieler der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Spielt Audio-CDs im CD-Laufwerk. Der Ton kommt\n"
                          "\xFC" "ber das CD-Kabel in die Soundkarte (Lautst\xE4rke\n"
                          "in der Systemsteuerung oder mit MIXER CD).\n\n"
                          "Doppelklick auf eine Spur spielt sie. Die CD spielt\n"
                          "weiter, wenn das Programm endet.",
                          app, MB_OK | MB_ICONINFORMATION);
#endif
            return 0;
        }
        status();
        show();
        return 0;
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2;
    if (!GuiInit("CDPLAYER")) {
        puts("CDPLAYER l\x84uft nur in der Oberfl\x84" "che (GUI). Ohne Oberfl\x84" "che: CDPLAY.\r\n");
        DosExit(1);
    }
    GuiRegisterClass("CDPlayer", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_PLAY, "&Spielen");
    GuiAppendMenu(m1, MF_STRING, ID_PAUSE, "&Pause");
    GuiAppendMenu(m1, MF_STRING, ID_STOP, "S&topp");
    GuiAppendMenu(m1, MF_STRING, ID_AUSWURF, "&Auswerfen");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiHelpMenu(m2, HLP_CDPLAYER, 1);
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&CD");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    hmain = GuiCreateWindow(0, "CDPlayer", app, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 80, 80, AW + 24, AH + 36 + 120 + 56, 0, mb, 0);
    find_drive();
    load_toc();
    status();
    enable();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hlist);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
