/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CFGEDIT.EXE - CONFIG.SYS im Fenster bearbeiten (6.8, 26.12.2026,
 * docs/WERKZEUGE.md "CFGEDIT"): eine Zeile je Eintrag mit Kaestchen zum
 * Abschalten, aendern, neu, loeschen, Reihenfolge; unten die Erklaerung, die
 * in der Datei ueber dem Eintrag steht.
 *
 * Die Datei bleibt das Original: gearbeitet wird im Text selbst (ctl_cfg.c),
 * alles, was kein Eintrag ist, bleibt Byte fuer Byte stehen. Abgeschaltet
 * heisst "REM " davor. Ob eine REM-Zeile Eintrag oder Erklaerung ist, sagt
 * is_rem(); was sie nicht sicher erkennt, bekommt "REM @AUS@ ". Beim
 * Verschieben wandert die Erklaerung mit. Ueber die Marken REM @TREIBER x@
 * und REM @ENDE@ geht es nicht: dazwischen schreibt SETUP /HW neu.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "../include/guiproto.h"

#define TITLE "CONFIG.SYS bearbeiten"
#define WM_GETDLGCODE 0x0087
#define WM_CTLCOLOR 0x0019
#define CTLCOLOR_BTN 3

static char tmp[300];
#define upc up
#define CFG_NO_PUT
#define CFG_NO_LINE
#include "ctl_cfg.c"

#define LMAX  128                       /* wie FAPI_ARGLEN im Kernel      */
#define NENT  400
#define ROWH  16

#define ID_LIST 10
#define ID_INFO 11
#define ID_EDIT 20                      /* Knoepfe rechts, in Reihenfolge */
#define ID_NEW  21
#define ID_DEL  22
#define ID_UP   23
#define ID_DOWN 24
#define ID_SAVE 25
#define ID_ALL  30

static struct ent { WORD s, c, t, z; BYTE on; } en[NENT];
                                        /* Zeile ab s, REM bzw. Text ab c,
                                           Text ab t, Ende z ohne CR LF   */
static short ne, vw[NENT], nv, cur, top;
static BYTE all = 1, dirty, reboot;
static WORD sum0;
static const char *nl = "\r\n";         /* Zeilenende wie in der Datei    */
static HWND hmain, hlist;
static HFONT hf;
static char line[LMAX + 4], info[1600];

/* ---- Text --------------------------------------------------------------- */
static short at(WORD i, WORD z, const char *k)  /* steht k ab i?          */
{
    char __far *b = CFGB;
    for (; *k; k++, i++)
        if (i >= z || up(b[i]) != *k)
            return 0;
    return 1;
}
static WORD skipb(WORD i, WORD z)
{
    char __far *b = CFGB;
    while (i < z && (b[i] == ' ' || b[i] == '\t'))
        i++;
    return i;
}
static short keych(char c)
{
    c = up(c);
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
/* Text einer REM-Zeile ab i ein abgeschalteter Eintrag? Die Erklaerungen
   fangen auch mit dem Schluesselwort an ("REM FILES=n      offene ...",
   "REM ACPI=OFF: nur ...", "REM SET NAME=WERT legt ... z. B.:"): sie haben
   zwei Leerzeichen, ": " oder einen Satz mit ":" am Ende */
static short is_rem(WORD i, WORD z)
{
    static const char *const kw[] = { "DEVICE", "DEVICEHIGH", "BASEDEV", "IFS", "RUN", "SET",
        "FILES", "BUFFERS", "CACHE", "SWAPPATH", "SWAPPINESS", "BOXCODE", "LOOP", "LONGNAMES", "AUTOCHECK",
        "MOUNT", "COUNTRY", "CODEPAGE", "PROTSHELL", "SHELL", "TASKS", "DOS", "RMSIZE",
        "EMS_FRAME_LOCATION", "DOSSTART", "BOUND", "LIBPATH", "PNP", "APM", "ACPI", 0 };
    char __far *b = CFGB;
    WORD k, n;
    short bl = 0;
    for (k = i; k < z && keych(b[k]); k++)
        ;
    for (n = 0; kw[n] && !(slen(kw[n]) == k - i && at(i, z, kw[n])); n++)
        ;
    if (!kw[n])
        return 0;
    if (n == 5) {                       /* SET NAME=                      */
        n = skipb(k, z);
        if (n == k)
            return 0;
        for (k = n; k < z && keych(b[k]); k++)
            ;
        if (k == n)
            return 0;
    }
    if (k + 1 >= z || b[k] != '=' || b[k + 1] == ' ')
        return 0;
    for (k++; k < z; k++) {
        if (b[k] != ' ')
            continue;
        bl = 1;
        if (b[k - 1] == ':' || (k + 1 < z && b[k + 1] == ' '))
            return 0;
    }
    return !(bl && b[z - 1] == ':');
}
/* Zeile s..z -> 0 kein Eintrag, 1 aktiv, 2 abgeschaltet; *c, *t wie en[] */
static short kind(WORD s, WORD z, WORD *c, WORD *t)
{
    char __far *b = CFGB;
    WORD i = skipb(s, z);
    *c = *t = i;
    if (i >= z || b[i] == ';')
        return 0;
    if (at(i, z, "REM") && (i + 3 == z || b[i + 3] == ' ')) {
        if (at(i, z, "REM @AUS@ ")) {
            *t = i + 10;
            return 2;
        }
        *t = i + 4;
        return i + 4 < z && is_rem(i + 4, z) ? 2 : 0;
    }
    for (; i < z; i++)
        if (b[i] == '=')
            return 1;
    return 0;
}
static WORD prev(WORD s)                /* Anfang der Zeile davor         */
{
    char __far *b = CFGB;
    if (s && b[s - 1] == '\n')
        s--;
    if (s && b[s - 1] == '\r')
        s--;
    while (s && b[s - 1] != '\n' && b[s - 1] != '\r')
        s--;
    return s;
}
/* Erklaerung: REM-Zeile, die weder Eintrag noch Ueberschrift noch Marke ist */
static short is_note(WORD s)
{
    char __far *b = CFGB;
    WORD c, t, z = cfg_eol(s);
    if (kind(s, z, &c, &t) || t != c + 4 || t >= z)
        return 0;
    t = skipb(t, z);
    return t < z && b[t] != '@' && !(t + 1 < z && b[t] == b[t + 1] && (b[t] == '-' || b[t] == '='));
}
static WORD block(WORD s)               /* Eintrag mit Erklaerung darueber */
{
    WORD p;
    while (s && is_note(p = prev(s)))
        s = p;
    return s;
}
static void scan(void)
{
    WORD i, z, c, t;
    short k;
    ne = nv = 0;
    for (i = 0; i < cfg_n && ne < NENT; i = cfg_next(z)) {
        z = cfg_eol(i);
        if (!(k = kind(i, z, &c, &t)))
            continue;
        en[ne].s = i;
        en[ne].c = c;
        en[ne].t = t;
        en[ne].z = z;
        en[ne].on = k == 1;
        if (all || k == 1)
            vw[nv++] = ne;
        ne++;
    }
}
static short rd_sum(WORD *sum)          /* Pruefsumme der Datei; -1 = fehlt */
{
    WORD h = DosOpen(cfg_path), r, i, s = 0;
    if (FAPI_FAILED(h))
        return -1;
    while ((r = DosRead(h, tmp, 256)) != 0 && !FAPI_FAILED(r))
        for (i = 0; i < r; i++)
            s = ((s << 1) | (s >> 15)) + (BYTE)tmp[i];
    DosClose(h);
    *sum = s;
    return FAPI_FAILED(r) ? -1 : 0;
}

/* ---- Anzeige ------------------------------------------------------------ */
static void warn(const char *t)
{
    GuiMessageBox(hmain, t, TITLE, MB_OK | MB_ICONEXCLAMATION);
}
static void fill(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br = GuiCreateSolidBrush(c);
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}
static void get_line(struct ent *e)     /* Text -> line (ANSI)            */
{
    WORD i, n = 0;
    for (i = e->t; i < e->z && n < LMAX - 1; i++)
        line[n++] = CFGB[i];
    line[n] = 0;
    GuiOemToAnsi(line, line);
}
static void draw_row(HDC dc, short v, short w)
{
    struct ent *e = &en[vw[v]];
    RECT r;
    short y = (v - top) * ROWH, sel = v == cur;
    fill(dc, 0, y, w, y + ROWH, GuiGetSysColor(sel ? COLOR_HIGHLIGHT : COLOR_WINDOW));
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
    GuiSelectObjectB(dc, GuiGetStockObject(WHITE_BRUSH));
    GuiRectangle(dc, 4, y + 2, 16, y + 14);
    if (e->on) {                        /* Kreuz wie bei den Kaestchen    */
        GuiMoveTo(dc, 5, y + 3);
        GuiLineTo(dc, 15, y + 13);
        GuiMoveTo(dc, 14, y + 3);
        GuiLineTo(dc, 4, y + 13);
    }
    get_line(e);
    GuiSetTextColor(dc, sel ? GuiGetSysColor(COLOR_HIGHLIGHTTEXT)
                            : e->on ? GuiGetSysColor(COLOR_WINDOWTEXT) : RGB(128, 128, 128));
    r.left = 22; r.top = y; r.right = w; r.bottom = y + ROWH;
    GuiDrawTextB(dc, line, slen(line), &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}
static short vis(void)
{
    RECT r;
    GuiGetClientRect(hlist, &r);
    return r.bottom < ROWH ? 1 : r.bottom / ROWH;
}
static void inv_row(short v)
{
    RECT r;
    GuiGetClientRect(hlist, &r);
    r.top = (v - top) * ROWH;
    r.bottom = r.top + ROWH;
    GuiInvalidateRect(hlist, &r, 0);
}
static void scroll_to(short t)
{
    short m = nv - vis();
    if (t > m) t = m;
    if (t < 0) t = 0;
    if (t != top) {
        top = t;
        GuiInvalidateRect(hlist, 0, 0);
    }
    GuiSetScrollRange(hlist, SB_VERT, 0, m < 0 ? 0 : m, 0);
    GuiSetScrollPos(hlist, SB_VERT, top, 1);
}
/* Erklaerung zum Eintrag: die REM-Zeilen darueber. Stehen mehrere Eintraege
   direkt untereinander, gilt die ueber dem ersten */
static void show_info(void)
{
    char __far *b = CFGB;
    WORD s, e, i, z, n = 0;
    info[0] = 0;
    if (nv) {
        e = en[vw[cur]].s;
        while ((s = block(e)) == e && s) {
            WORD c, t, p = prev(s);
            if (!kind(p, cfg_eol(p), &c, &t))
                break;
            e = p;
        }
        for (; s < e; s = cfg_next(z)) {
            z = cfg_eol(s);
            i = skipb(skipb(s, z) + 4, z);
            if (n)
                info[n++] = ' ';
            for (; i < z && n < sizeof(info) - 2; i++)
                info[n++] = b[i];
        }
        info[n] = 0;
        GuiOemToAnsi(info, info);
    }
    GuiSetDlgItemText(hmain, ID_INFO, n ? info : nv ? "Zu diesem Eintrag steht keine "
                      "Erkl\xE4rung in der CONFIG.SYS." : "");
}
static void enable(void)
{
    short i;
    for (i = ID_EDIT; i <= ID_DOWN; i++)
        GuiEnableWindow(GuiGetDlgItem(hmain, i), i == ID_NEW || (nv &&
                        (i != ID_UP || cur) && (i != ID_DOWN || cur < nv - 1)));
    GuiEnableWindow(GuiGetDlgItem(hmain, ID_SAVE), dirty);
}
static void select(short v)
{
    if (v >= nv) v = nv - 1;
    if (v < 0) v = 0;
    if (v != cur) {
        inv_row(cur);
        cur = v;
        inv_row(cur);
        show_info();
        enable();
    }
    if (cur < top)
        scroll_to(cur);
    else if (cur >= top + vis())
        scroll_to(cur - vis() + 1);
}
/* Text geaendert: neu einlesen, Eintrag ab Stelle s (oder den danach) waehlen */
static void refresh(WORD s)
{
    scan();
    for (cur = 0; cur < nv - 1 && en[vw[cur]].z < s; cur++)
        ;
    scroll_to(cur < top ? cur : cur >= top + vis() ? cur - vis() + 1 : top);
    GuiInvalidateRect(hlist, 0, 0);
    show_info();
    enable();
}

/* ---- Aendern ------------------------------------------------------------ */
static void rem_on(WORD c)              /* Text ab c abschalten           */
{
    cfg_repl(c, c, "REM ");
    if (!is_rem(c + 4, cfg_eol(c)))
        cfg_repl(c + 4, c + 4, "@AUS@ ");
}
static void toggle(void)
{
    struct ent *e = &en[vw[cur]];
    WORD s = e->s;
    if (!nv)
        return;
    if (e->on)
        rem_on(e->c);
    else
        cfg_repl(e->c, e->t, "");
    dirty = 1;
    refresh(s);
}
/* Zeile abfragen, line = Vorgabe und Ergebnis (OEM) -> 1 */
static short ask_line(const char *t)
{
    static char l[LMAX + 4];
    short i, n;
    scopy(l, line, sizeof(l));
    for (;;) {
        if (!GuiInputBox(hmain, t, "Zeile (NAME=Wert):", l, LMAX + 2))
            return 0;
        if (slen(l) >= LMAX) {          /* der Kernel schneidet dort ab   */
            warn("Eine Zeile darf h\xF6" "chstens 127 Zeichen haben.");
            continue;
        }
        for (i = 0; l[i] == ' '; i++)
            ;
        for (n = 0; l[i]; )
            line[n++] = l[i++];
        while (n && line[n - 1] == ' ')
            n--;
        line[n] = 0;
        for (i = 0; keych(line[i]); i++)
            ;
        if (i && !(up(line[0]) == 'R' && up(line[1]) == 'E' && up(line[2]) == 'M' && i == 3)) {
            while (line[i] && line[i] != '=')
                i++;
            if (line[i]) {
                GuiAnsiToOem(line, line);
                return 1;
            }
        }
#ifdef FAPI32
        warn("So sieht eine Zeile aus: RUN=DHCP.EXE oder SET NAME=Wert.");
#else
        warn("So sieht eine Zeile aus: DEVICE=TREIBER.SYS oder SET NAME=Wert.");
#endif
    }
}
static void edit(void)
{
    struct ent *e = &en[vw[cur]];
    WORD s = e->s, c = e->c;
    if (!nv)
        return;
    if (e->z - e->t >= LMAX) {
        warn("Die Zeile ist l\xE4nger als 127 Zeichen. Bitte mit EDIT \xE4ndern.");
        return;
    }
    get_line(e);
    if (!ask_line("Eintrag \xE4ndern"))
        return;
    cfg_repl(c, e->z, line);
    if (!e->on)
        rem_on(c);
    dirty = 1;
    refresh(s);
}
static short is_mark(WORD s)            /* 1 = @TREIBER x@, 2 = @ENDE@    */
{
    WORD z = cfg_eol(s);
    return at(s, z, "REM @TREIBER ") ? 1 : at(s, z, "REM @ENDE@") ? 2 : 0;
}
static void add(void)
{
    WORD i, p;
    short in = 0;
    line[0] = 0;
    if (!ask_line("Neuer Eintrag"))
        return;
    p = nv ? cfg_next(en[vw[cur]].z) : cfg_n;
    for (i = 0; i < p; i = cfg_next(cfg_eol(i)))
        if (is_mark(i))
            in = is_mark(i) == 1;
    if (in) {                           /* im Treiberteil: dahinter, sonst
                                           wirft SETUP /HW sie weg        */
        while (i < cfg_n && is_mark(i) != 2)
            i = cfg_next(cfg_eol(i));
        p = i < cfg_n ? cfg_next(cfg_eol(i)) : cfg_n;
    }
    cfg_repl(p, p, nl);
    cfg_repl(p, p, line);
    dirty = 1;
    refresh(p);
}
static void del(void)
{
    struct ent *e = &en[vw[cur]];
    WORD s = e->s;
    if (!nv)
        return;
    cfg_repl(s, cfg_next(e->z), "");
    dirty = 1;
    refresh(s);
}
static void rev(WORD a, WORD e)         /* a..e-1 umdrehen                */
{
    char __far *b = CFGB;
    char c;
    while (a < e && a < --e) {
        c = b[a];
        b[a++] = b[e];
        b[e] = c;
    }
}
/* mit dem Nachbarn der Liste tauschen: A Mitte B -> B Mitte A. Leerzeilen,
   Ueberschriften und verdeckte Eintraege dazwischen bleiben, wo sie sind */
static void move(short dir)
{
    short o = cur + dir, u = dir < 0 ? o : cur;
    WORD a0, a1, b0, b1, i, off;
    if (!nv || o < 0 || o >= nv)
        return;
    a0 = block(en[vw[u]].s);
    a1 = cfg_next(en[vw[u]].z);
    b0 = block(en[vw[u + 1]].s);
    b1 = cfg_next(en[vw[u + 1]].z);
    for (i = a1; i < b0; i = cfg_next(cfg_eol(i)))
        if (is_mark(i)) {
            warn("Weiter geht es hier nicht: Diesen Teil mit den Treibern verwaltet SETUP /HW. "
                 "Seine Zeilen bleiben unter sich.");
            return;
        }
    off = dir < 0 ? a0 + (en[vw[u + 1]].s - b0) : b1 - (a1 - en[vw[u]].s);
    rev(a0, a1);
    rev(a1, b0);
    rev(b0, b1);
    rev(a0, b1);
    dirty = 1;
    refresh(off);
}

/* ---- Sichern ------------------------------------------------------------ */
static short save(void)                 /* 1 = steht in der Datei         */
{
    static char bak[] = "C:\\CONFIG.BAK";
    WORD s;
    short k;
    if (cfg_n > CFG_KMAX && cfg_n > cfg_n0) {
        warn("Die CONFIG.SYS w\xFCrde gr\xF6\xDF" "er als 16 KB. Es wurde nichts ge\xE4ndert.");
        return 0;
    }
    k = rd_sum(&s);
    if ((k ? cfg_n0 != 0 : s != sum0) &&
        GuiMessageBox(hmain, "Die CONFIG.SYS wurde inzwischen von einem anderen Programm "
                      "ge\xE4ndert. Trotzdem \xFC" "berschreiben?", TITLE,
                      MB_YESNO | MB_ICONEXCLAMATION) != IDYES)
        return 0;
    bak[0] = cfg_path[0];
    if (!k && copy_file(cfg_path, bak)) {
        warn("Die Sicherung CONFIG.BAK lie\xDF sich nicht schreiben. Es wurde nichts ge\xE4ndert.");
        return 0;
    }
    if (!cfg_out(cfg_path)) {
        if (!k && !copy_file(bak, cfg_path))
            warn("Die CONFIG.SYS lie\xDF sich nicht schreiben. Die alte Fassung ist "
                 "wiederhergestellt.");
        else
            warn("Die CONFIG.SYS lie\xDF sich nicht schreiben. Die alte Fassung steht in "
                 "CONFIG.BAK.");
        return 0;
    }
    dirty = 0;
    return 1;
}
static short may_close(void)
{
    return !dirty || GuiMessageBox(hmain, "Die \xC4nderungen sind nicht gespeichert. Verwerfen?",
                                   TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

/* ---- Fenster ------------------------------------------------------------ */
static void command(WORD id)
{
    switch (id) {
    case ID_EDIT: edit(); break;
    case ID_NEW: add(); break;
    case ID_DEL: del(); break;
    case ID_UP: move(-1); break;
    case ID_DOWN: move(1); break;
    case ID_ALL: {
        WORD s = nv ? en[vw[cur]].s : 0;
        all = GuiIsDlgButtonChecked(hmain, ID_ALL) == 1;
        refresh(s);
        break;
    }
    case ID_SAVE:
        if (dirty && save()) {
            reboot = 1;
            GuiDestroyWindow(hmain);
        }
        return;
    case IDCANCEL:
        if (may_close())
            GuiDestroyWindow(hmain);
        return;
    default:
        return;
    }
    GuiSetFocus(hlist);
}
static void key(WORD k)
{
    short v = vis(), ctl = GuiGetKeyState(VK_CONTROL) < 0;
    switch (k) {
    case VK_UP: if (ctl) move(-1); else select(cur - 1); break;
    case VK_DOWN: if (ctl) move(1); else select(cur + 1); break;
    case VK_PRIOR: select(cur - v + 1); break;
    case VK_NEXT: select(cur + v - 1); break;
    case VK_HOME: select(0); break;
    case VK_END: select(nv - 1); break;
    case VK_SPACE: toggle(); break;
    case VK_DELETE: del(); break;
    case 0x2D: command(ID_NEW); break;  /* Einfg                          */
    }
}
static long listproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    short i, y;
    switch (m) {
    case WM_GETDLGCODE:
        return 0x0081;                  /* Pfeile und Zeichen selbst      */
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        GuiSelectObjectB(dc, hf);
        GuiSetBkMode(dc, TRANSPARENT);
        for (i = ps.rcPaint.top / ROWH; i * ROWH < ps.rcPaint.bottom && top + i < nv; i++)
            draw_row(dc, top + i, r.right);
        y = i * ROWH;
        if (y < ps.rcPaint.bottom)
            fill(dc, 0, y, r.right, r.bottom, GuiGetSysColor(COLOR_WINDOW));
        GuiEndPaint(h, &ps);
        return 0;
    case WM_VSCROLL:
        switch (wp) {
        case SB_LINEUP: scroll_to(top - 1); break;
        case SB_LINEDOWN: scroll_to(top + 1); break;
        case SB_PAGEUP: scroll_to(top - vis() + 1); break;
        case SB_PAGEDOWN: scroll_to(top + vis() - 1); break;
        case SB_THUMBPOSITION: case SB_THUMBTRACK: scroll_to((short)LOWORD(lp)); break;
        case SB_TOP: scroll_to(0); break;
        case SB_BOTTOM: scroll_to(nv); break;
        }
        return 0;
    case WM_KEYDOWN:
        key(wp);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiSetFocus(h);
        i = top + (short)HIWORD(lp) / ROWH;
        if (i >= nv)
            return 0;
        select(i);
        if ((short)LOWORD(lp) < 20)
            toggle();
        else if (m == WM_LBUTTONDBLCLK) /* erst die Maus loslassen        */
            GuiPostMessage(hmain, WM_COMMAND, ID_EDIT, 0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

#define BTW 104                         /* Knoepfe rechts                 */
#define BTH 24
#define INFOH 74
static void layout(short w, short h)
{
    static const short by[] = { 0, 30, 60, 100, 130 };
    short lw = w - BTW - 24, lh = h - INFOH - 46, i;
    if (lw < 60) lw = 60;
    if (lh < 40) lh = 40;
    GuiMoveWindow(hlist, 8, 8, lw, lh, 1);
    GuiMoveWindow(GuiGetDlgItem(hmain, ID_ALL), 8, lh + 12, lw, 18, 1);
    GuiMoveWindow(GuiGetDlgItem(hmain, ID_INFO), 8, lh + 34, w - 16, INFOH, 1);
    for (i = 0; i < 5; i++)
        GuiMoveWindow(GuiGetDlgItem(hmain, ID_EDIT + i), lw + 16, 8 + by[i], BTW, BTH, 1);
    GuiMoveWindow(GuiGetDlgItem(hmain, ID_SAVE), lw + 16, lh - 28, BTW, BTH, 1);
    GuiMoveWindow(GuiGetDlgItem(hmain, IDCANCEL), lw + 16, lh + 2, BTW, BTH, 1);
}
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_SIZE:
        if (hlist && wp != 1) {
            layout((short)LOWORD(lp), (short)HIWORD(lp));
            scroll_to(top);
        }
        return 0;
    case WM_SETFOCUS:
        if (hlist)
            GuiSetFocus(hlist);
        return 0;
    case WM_CTLCOLOR:                   /* Kaestchen unter der Liste grau */
        if (HIWORD(lp) != CTLCOLOR_BTN)
            break;
        GuiSetBkColor(wp, RGB(192, 192, 192));
        return GuiGetStockObject(LTGRAY_BRUSH);
    case WM_COMMAND:
        if (!HIWORD(lp) || wp == ID_ALL || (wp != ID_LIST && wp != ID_INFO))
            command(wp);
        return 0;
    case WM_QUERYENDSESSION:
        return may_close();
    case WM_CLOSE:
        command(IDCANCEL);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static void ctl(const char *cls, const char *t, DWORD st, WORD id)
{
    HWND c = GuiCreateWindow(0, cls, t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | st,
                             0, 0, 10, 10, hmain, id, 0);
    GuiSendMessage(c, WM_SETFONT, hf, 0);
}

void main(void)
{
    static LOGFONT lf;
    static MSG mg;
    RECT r;
    WORD i;
    if (!GuiInit("CFGEDIT")) {
        puts("CFGEDIT l\x84uft nur in der Oberfl\x84" "che (GUI); in der Befehlszeile: "
             "EDIT \\CONFIG.SYS\r\n");
        DosExit(1);
    }
    if (!cfg_load()) {
        warn("Die CONFIG.SYS l\xE4\xDFt sich nicht lesen.");
        GuiTerm();
        DosExit(1);
    }
    cfg_dirty = 1;                      /* cfg_repl: Sicherung macht save() */
    rd_sum(&sum0);
    for (i = 0; i < cfg_n && CFGB[i] != '\n'; i++)
        ;
    if (i < cfg_n && (!i || CFGB[i - 1] != '\r'))
        nl = "\n";
    if (cfg_n && CFGB[cfg_n - 1] != '\n')
        cfg_repl(cfg_n, cfg_n, nl);
    lf.lfHeight = -11;
    lf.lfWeight = FW_NORMAL;
    lf.lfPitchAndFamily = 0x22;
    scopy(lf.lfFaceName, "Helv", sizeof(lf.lfFaceName));
    hf = GuiCreateFontIndirect(&lf);
    GuiRegisterClass("CfgEdit", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    GuiRegisterClass("CfgListe", listproc, CS_DBLCLKS, 0, 0, 0);
    hmain = GuiCreateWindow(0, "CfgEdit", TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            40, 20, 540, 420, 0, 0, 0);
    ctl("CfgListe", "", WS_BORDER | WS_VSCROLL, ID_LIST);
    ctl("BUTTON", "Abgeschaltete Eintr\xE4ge an&zeigen", BS_AUTOCHECKBOX, ID_ALL);
    ctl("BUTTON", "\xC4&ndern...", BS_PUSHBUTTON, ID_EDIT);
    ctl("BUTTON", "Ne&u...", BS_PUSHBUTTON, ID_NEW);
    ctl("BUTTON", "&L\xF6schen", BS_PUSHBUTTON, ID_DEL);
    ctl("BUTTON", "Nach &oben", BS_PUSHBUTTON, ID_UP);
    ctl("BUTTON", "Nach un&ten", BS_PUSHBUTTON, ID_DOWN);
    ctl("BUTTON", "&Speichern", BS_PUSHBUTTON, ID_SAVE);
    ctl("BUTTON", "Abbrechen", BS_PUSHBUTTON, IDCANCEL);
    ctl("EDIT", "", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY, ID_INFO);
    GuiCheckDlgButton(hmain, ID_ALL, 1);
    hlist = GuiGetDlgItem(hmain, ID_LIST);
    GuiGetClientRect(hmain, &r);
    layout(r.right, r.bottom);
    refresh(0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hlist);
    GuiHelpKey(HLP_CFGEDIT);
    while (GuiGetMessage(&mg, 0, 0, 0)) {
        if (mg.message == WM_KEYDOWN && mg.wParam == VK_RETURN && mg.hwnd == hlist) {
            command(ID_EDIT);
            continue;
        }
        if (GuiIsDialogMessage(hmain, &mg))
            continue;
        GuiTranslateMessage(&mg);
        GuiDispatchMessage(&mg);
    }
    hmain = 0;
    GuiDeleteObject(hf);
    cfg_free();
#ifdef FAPI32
    if (reboot && GuiMessageBox(0, "Die CONFIG.SYS ist gespeichert, die alte Fassung hei\xDFt "
                                "CONFIG.BAK. Die \xC4nderungen gelten nach einem Neustart.\n\n"
                                "Startet der Rechner danach nicht richtig: F5 beim Start "
                                "\xFC" "bergeht die CONFIG.SYS.\n\nJetzt neu starten?",
                                TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES)
        GuiExitWindowsRc(EW_REBOOTSYSTEM);
#else
    if (reboot && GuiMessageBox(0, "Die CONFIG.SYS ist gespeichert, die alte Fassung hei\xDFt "
                                "CONFIG.BAK. Die \xC4nderungen gelten nach einem Neustart.\n\n"
                                "Startet der Rechner danach nicht richtig: F5 beim Start "
                                "l\xE4" "dt nur die Plattentreiber (BASEDEV=).\n\nJetzt neu starten?",
                                TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES &&
        !GuiExitWindowsRc(EW_REBOOTSYSTEM))
        GuiMessageBox(0, "Ein Programm hat das Beenden abgelehnt.", TITLE,
                      MB_OK | MB_ICONINFORMATION);
#endif
    GuiTerm();
    DosExit(0);
}
