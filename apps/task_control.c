/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CONTROL - Systemsteuerung der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf, FX-Prozess. Fenster mit Symbolen wie die Gruppen der
 * Shell; Doppelklick oder Eingabe oeffnet den Bereich:
 *   Farben        Farbschema -> SetSysColors + WIN.INI [colors]
 *   Anzeige       Aufloesung/Farben -> ChangeDisplay + SYSTEM.INI [display]
 *   Maus          Doppelklick, Tasten tauschen -> WIN.INI [windows]
 *   Tastatur      Wiederholrate/-verzoegerung -> FAPI KbdRate + WIN.INI
 *   Datum/Uhrzeit DosSetDateTime (Format des Landes)
 *   Land          COUNTRY= in der CONFIG.SYS (gilt nach dem Neustart)
 *   Klang         Lautstaerke (AudMixer), Warnton -> WIN.INI
 *   Schriftarten  TrueType-Schriften in \DOS\FONTS, Core Fonts laden
 *   Drucker       Standarddrucker, Anschluss je Drucker -> WIN.INI [windows]
 *                 device=, [devices], [PrinterPorts] (eingebaute Drucker
 *                 von GUI.EXE, Treiber ATPCL, gui/print.c)
 * Die Schluessel in WIN.INI sind die von Windows 3.1 (MAIN.CPL liest und
 * schreibt dieselben); GUI.EXE uebernimmt sie beim Start.
 */
#include "fapi.h"
#include "atgui.h"
#include "country.h"

#define NAPP    9
#define CW      112                     /* Zelle eines Symbols            */
#define CH      64
#define COLS    4
#define ROWS    ((NAPP + COLS - 1) / COLS)
#define ID_ITEM 100                     /* Menue: 100 + Bereich           */
#define ID_ENDE 200
#define ID_INFO 201

static HWND hmain;
static HICON ico[NAPP];
static short sel;
static char windir[80], line[300], tmp[300];
static BYTE tpl[1200];

static const char *const app_name[NAPP] = {
    "Farben", "Anzeige", "Maus", "Tastatur", "Datum/Uhrzeit", "Land", "Klang",
    "Schriftarten", "Drucker" };

/* ---- kleine Hilfen ------------------------------------------------------ */
static short slen(const char *s) { short n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, const char *s, short n)
{
    while (--n > 0 && *s)
        *d++ = *s++;
    *d = 0;
}
static void scat(char *d, const char *s) { scpy(d + slen(d), s, 300); }
static char *num(char *d, WORD v)
{
    char t[6];
    short n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}
static WORD atou(const char *s)
{
    WORD v = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return v;
}
static short upc(char c) { return c >= 'a' && c <= 'z' ? c - 32 : (BYTE)c; }

static void okcancel(struct dlgb *d, short y, short w)
{
    DlgItem(d, w / 2 - 54, y, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(d, w / 2 + 4, y, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Abbrechen");
}
static void lb_add(HWND h, short id, const char *s)
{
    GuiSendMessageStr(GuiGetDlgItem(h, id), LB_ADDSTRING, 0, s);
}
static short lb_cur(HWND h, short id)
{
    return (short)GuiSendDlgItemMessage(h, id, LB_GETCURSEL, 0, 0);
}
/* Regler (waagerechte Bildlaufleiste) */
static void sb_init(HWND h, short id, short lo, short hi, short v)
{
    HWND c = GuiGetDlgItem(h, id);
    GuiSetScrollRange(c, SB_CTL, lo, hi, 0);
    GuiSetScrollPos(c, SB_CTL, v, 1);
}
/* WM_HSCROLL im Dialog: neue Stellung des Reglers (lo..hi), -1 = keiner */
static short sb_move(HWND h, WORD wp, DWORD lp, short lo, short hi, short page)
{
    HWND c = HIWORD(lp);
    short v = GuiGetScrollPos(c, SB_CTL);
    (void)h;
    switch (wp) {
    case SB_LINEUP: v--; break;
    case SB_LINEDOWN: v++; break;
    case SB_PAGEUP: v -= page; break;
    case SB_PAGEDOWN: v += page; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: v = (short)LOWORD(lp); break;
    case SB_LEFT: v = lo; break;
    case SB_RIGHT: v = hi; break;
    default: return -1;
    }
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    GuiSetScrollPos(c, SB_CTL, v, 1);
    return v;
}
static void win_int(const char *key, WORD v)
{
    num(tmp, v);
    GuiWriteProfile("WIN.INI", "windows", key, tmp);
}

/* ---- Farben ------------------------------------------------------------ */
/* Schemata in der Reihenfolge der COLOR_-Nummern (COLORREF 00BBGGRR) */
#define NSCH 6
static const char *const sch_name[NSCH] = {
    "AT-DOS (Vorgabe)", "Ozean", "Petrol", "W\xFCste", "Graustufen",
    "Hoher Kontrast" };
static const DWORD sch[NSCH][21] = {
    { 0xC0C0C0UL, 0x808000UL, 0x800000UL, 0xFFFFFFUL, 0xFFFFFFUL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0xC0C0C0UL,
      0xC0C0C0UL, 0x800000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0x000000UL, 0xFFFFFFUL },
    { 0xC0C0C0UL, 0x800000UL, 0x808000UL, 0xFFFFFFUL, 0xFFFFFFUL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0xC0C0C0UL,
      0x808000UL, 0x808000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0x000000UL, 0xFFFFFFUL },
    { 0xC0C0C0UL, 0x808000UL, 0x808000UL, 0xC0C0C0UL, 0xFFFFFFUL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0x808000UL, 0xC0C0C0UL,
      0xC0C0C0UL, 0x808000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0x000000UL, 0xFFFFFFUL },
    { 0xC0C0C0UL, 0x004080UL, 0x000080UL, 0xC0C0C0UL, 0xFFFFFFUL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0xC0C0C0UL,
      0xC0C0C0UL, 0x000080UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0x000000UL, 0xFFFFFFUL },
    { 0xC0C0C0UL, 0x808080UL, 0x000000UL, 0xC0C0C0UL, 0xFFFFFFUL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0xC0C0C0UL,
      0x808080UL, 0x808080UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0x000000UL, 0xFFFFFFUL },
    { 0x000000UL, 0x000000UL, 0x800080UL, 0x000000UL, 0x000000UL, 0x000000UL,
      0xFFFFFFUL, 0xFFFFFFUL, 0xFFFFFFUL, 0xFFFFFFUL, 0xFFFFFFUL, 0x808080UL,
      0x000000UL, 0x008000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x00FF00UL,
      0x000000UL, 0xFFFFFFUL, 0xFFFFFFUL } };
static const char *const col_key[21] = {
    "Scrollbar", "Background", "ActiveTitle", "InactiveTitle", "Menu", "Window",
    "WindowFrame", "MenuText", "WindowText", "TitleText", "ActiveBorder",
    "InactiveBorder", "AppWorkspace", "Hilight", "HilightText", "ButtonFace",
    "ButtonShadow", "GrayText", "ButtonText", "InactiveTitleText", "ButtonHilight" };
static short cur_sch;

static long d_farben(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < NSCH; i++)
            lb_add(h, 11, sch_name[i]);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, cur_sch, 0);
        return 1;
    }
    if (m == WM_COMMAND && wp == 11 && HIWORD(lp) == LBN_DBLCLK)
        wp = IDOK;
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK && (i = lb_cur(h, 11)) >= 0)
            cur_sch = i;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_farben(void)
{
    struct dlgb d;
    static short idx[21];
    char *p;
    short i, k;
    for (k = 0; k < NSCH; k++) {                /* welches gilt gerade?   */
        for (i = 0; i < 21 && GuiGetSysColor(i) == sch[k][i]; i++)
            ;
        if (i == 21)
            break;
    }
    cur_sch = k < NSCH ? k : 0;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 40, 180, 110,
             "Farben");
    DlgItem(&d, 8, 6, 164, 10, 0xFFFF, SS_LEFT, "STATIC", "&Farbschema:");
    DlgItem(&d, 8, 18, 164, 64, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    okcancel(&d, 88, 180);
    if (GuiDialogBox(tpl, d.n, hmain, d_farben, 0) != IDOK)
        return;
    for (i = 0; i < 21; i++)
        idx[i] = i;
    GuiSetSysColors(21, idx, sch[cur_sch]);
    for (i = 0; i < 21; i++) {
        DWORD c = sch[cur_sch][i];
        p = num(tmp, (WORD)(c & 255));
        *p++ = ' ';
        p = num(p, (WORD)((c >> 8) & 255));
        *p++ = ' ';
        num(p, (WORD)((c >> 16) & 255));
        GuiWriteProfile("WIN.INI", "colors", col_key[i], tmp);
    }
}

/* ---- Maus -------------------------------------------------------------- */
static short m_dbl, m_swap;

static long d_maus(HWND h, WORD m, WORD wp, DWORD lp)
{
    short v;
    if (m == WM_INITDIALOG) {
        sb_init(h, 11, 1, 20, m_dbl);
        GuiCheckDlgButton(h, 12, m_swap);
        return 1;
    }
    if (m == WM_HSCROLL) {
        if ((v = sb_move(h, wp, lp, 1, 20, 4)) >= 0)
            m_dbl = v;
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            m_swap = GuiIsDlgButtonChecked(h, 12) != 0;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_maus(void)
{
    struct dlgb d;
    WORD ms = GuiGetDoubleClickTime();
    short osw;
    if (ms < 100) ms = 100;
    if (ms > 2000) ms = 2000;
    m_dbl = 21 - ms / 100;                      /* 1 langsam .. 20 schnell */
    osw = m_swap = GuiSwapMouseButton(0);
    GuiSwapMouseButton(osw);
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 40, 200, 96,
             "Maus");
    DlgItem(&d, 8, 6, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "&Doppelklickgeschwindigkeit:");
    DlgItem(&d, 8, 30, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "Langsam");
    DlgItem(&d, 152, 30, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Schnell");
    DlgItem(&d, 8, 18, 184, 10, 11, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 50, 184, 12, 12, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "Linke und rechte &Taste vertauschen");
    okcancel(&d, 74, 200);
    if (GuiDialogBox(tpl, d.n, hmain, d_maus, 0) != IDOK)
        return;
    ms = (21 - m_dbl) * 100;
    GuiSetDoubleClickTime(ms);
    GuiSwapMouseButton(m_swap);
    win_int("DoubleClickSpeed", ms);
    win_int("SwapMouseButtons", m_swap);
}

/* ---- Tastatur ---------------------------------------------------------- */
static short k_spd, k_dly;

static long d_tast(HWND h, WORD m, WORD wp, DWORD lp)
{
    short v;
    if (m == WM_INITDIALOG) {
        sb_init(h, 11, 0, 3, 3 - k_dly);
        sb_init(h, 12, 0, 31, k_spd);
        return 1;
    }
    if (m == WM_HSCROLL) {
        HWND c = HIWORD(lp);
        if (c == GuiGetDlgItem(h, 11)) {
            if ((v = sb_move(h, wp, lp, 0, 3, 1)) >= 0)
                k_dly = 3 - v;
        } else if ((v = sb_move(h, wp, lp, 0, 31, 4)) >= 0) {
            k_spd = v;
            KbdRate((k_dly << 5) | (31 - k_spd));   /* gleich probieren  */
        }
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_tast(void)
{
    struct dlgb d;
    WORD old = KbdRate(0xFFFF);
    k_spd = 31 - (old & 31);
    k_dly = (old >> 5) & 3;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 40, 200, 132,
             "Tastatur");
    DlgItem(&d, 8, 6, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "&Verz\xF6gerung vor der Wiederholung:");
    DlgItem(&d, 8, 18, 184, 10, 11, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 30, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "Lang");
    DlgItem(&d, 152, 30, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Kurz");
    DlgItem(&d, 8, 46, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "&Wiederholrate:");
    DlgItem(&d, 8, 58, 184, 10, 12, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 70, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "Langsam");
    DlgItem(&d, 152, 70, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Schnell");
    DlgItem(&d, 8, 86, 50, 10, 0xFFFF, SS_LEFT, "STATIC", "&Probieren:");
    DlgItem(&d, 60, 84, 132, 12, 13, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    okcancel(&d, 110, 200);
    if (GuiDialogBox(tpl, d.n, hmain, d_tast, 0) != IDOK) {
        KbdRate(old);
        return;
    }
    KbdRate((k_dly << 5) | (31 - k_spd));
    win_int("KeyboardSpeed", k_spd);
    win_int("KeyboardDelay", k_dly);
}

/* ---- Datum/Uhrzeit ------------------------------------------------------ */
static char t_date[16], t_time[16];

/* Zahlen in der Reihenfolge des Landes lesen: v[0..2] */
static short three(const char *s, WORD *v)
{
    short k;
    for (k = 0; k < 3; k++) {
        while (*s && (*s < '0' || *s > '9'))
            s++;
        if (!*s)
            return k;
        v[k] = atou(s);
        while (*s >= '0' && *s <= '9')
            s++;
    }
    return 3;
}

static long d_zeit(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 11, t_date);
        GuiSetDlgItemText(h, 12, t_time);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            GuiGetDlgItemText(h, 11, t_date, sizeof(t_date));
            GuiGetDlgItemText(h, 12, t_time, sizeof(t_time));
        }
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_zeit(void)
{
    struct dlgb d;
    static WORD dt[2];
    WORD v[3], y, mo, dd, hh, mi, ss;
    short n;
    DosGetDateTime(dt);
    ctry_date(t_date, dt[0]);
    ctry_time(t_time, dt[1], 1);
    ctry_dpat(tmp);
    scpy(line, "&Datum (", sizeof(line));
    scat(line, tmp);
    scat(line, "):");
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 40, 190, 80,
             "Datum/Uhrzeit");
    DlgItem(&d, 8, 10, 90, 10, 0xFFFF, SS_LEFT, "STATIC", line);
    DlgItem(&d, 100, 8, 82, 12, 11, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 30, 90, 10, 0xFFFF, SS_LEFT, "STATIC", "&Uhrzeit:");
    DlgItem(&d, 100, 28, 82, 12, 12, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    okcancel(&d, 56, 190);
    if (GuiDialogBox(tpl, d.n, hmain, d_zeit, 0) != IDOK)
        return;
    if (three(t_date, v) != 3)
        goto bad;
    if (ctry.dfmt == 0) { mo = v[0]; dd = v[1]; y = v[2]; }
    else if (ctry.dfmt == 2) { y = v[0]; mo = v[1]; dd = v[2]; }
    else { dd = v[0]; mo = v[1]; y = v[2]; }
    if (y < 100)
        y += y < 80 ? 2000 : 1900;
    n = three(t_time, v);
    if (n < 2)
        goto bad;
    hh = v[0]; mi = v[1]; ss = n == 3 ? v[2] : 0;
    if (ctry.h12) {                             /* 12 Stunden: a/p       */
        const char *p;
        for (p = t_time; *p; p++)
            if (upc(*p) == 'P' && hh < 12) hh += 12;
            else if (upc(*p) == 'A' && hh == 12) hh = 0;
    }
    if (y < 1980 || y > 2107 || mo < 1 || mo > 12 || dd < 1 || dd > 31 ||
        hh > 23 || mi > 59 || ss > 59)
        goto bad;
    dt[0] = ((y - 1980) << 9) | (mo << 5) | dd;
    dt[1] = (hh << 11) | (mi << 5) | (ss / 2);
    if (!FAPI_FAILED(DosSetDateTime(dt)))
        return;
bad:
    GuiMessageBox(hmain, "Datum oder Uhrzeit ung\xFCltig.", "Datum/Uhrzeit",
                  MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Land --------------------------------------------------------------- */
static const char *const land_name[CTRY_N] = {
    "USA", "Kanada (franz\xF6sisch)", "Lateinamerika", "Russland", "Griechenland",
    "Niederlande", "Belgien", "Frankreich", "Spanien", "Ungarn", "Italien",
    "Schweiz", "Tschechoslowakei", "\xD6sterreich", "Gro\xDF" "britannien",
    "D\xE4nemark", "Schweden", "Norwegen", "Polen", "Deutschland", "Brasilien",
    "Australien", "T\xFCrkei", "Portugal", "Finnland", "Tschechien", "Slowakei" };
static short l_sel;

static long d_land(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < CTRY_N; i++) {
            char *p;
            scpy(line, land_name[i], 40);
            p = line + slen(line);
            *p++ = ' '; *p++ = '(';
            if (ctry_tab[i].code < 100) *p++ = '0';
            if (ctry_tab[i].code < 10) *p++ = '0';
            p = num(p, ctry_tab[i].code);
            *p++ = ')'; *p = 0;
            lb_add(h, 11, line);
        }
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, l_sel, 0);
        return 1;
    }
    if (m == WM_COMMAND && wp == 11 && HIWORD(lp) == LBN_DBLCLK)
        wp = IDOK;
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK && (short)(i = lb_cur(h, 11)) >= 0)
            l_sel = i;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

/* COUNTRY=nnn in X:\CONFIG.SYS ersetzen oder anhaengen (bis 60 KB; eine
   groessere Datei bleibt unberuehrt - frueher wurde sie hinter 8 KB
   abgeschnitten und so zurueckgeschrieben) */
static short cfg_country(WORD code)
{
    WORD h, n, sel, i, ls, k;
    char __far *b;
    static char path[] = "C:\\CONFIG.SYS";
    static char nl[24];
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[1] == ':')
        path[0] = tmp[0];
    sel = DosAllocSeg(0);
    if (FAPI_FAILED(sel))
        return 0;
    b = (char __far *)((unsigned long)sel << 16);
    n = 0;
    h = DosOpen(path);
    if (!FAPI_FAILED(h)) {
        for (;;) {                              /* ueber DS-Puffer lesen */
            WORD r = DosRead(h, tmp, 256);
            if (FAPI_FAILED(r) || !r)
                break;
            if (n > 61440U) {                   /* zu gross: nichts aendern */
                DosClose(h);
                DosFreeSeg(sel);
                return 0;
            }
            for (i = 0; i < r; i++)
                b[n + i] = tmp[i];
            n += r;
        }
        DosClose(h);
    }
    scpy(nl, "COUNTRY=", sizeof(nl));
    if (code < 100) scat(nl, "0");
    if (code < 10) scat(nl, "0");
    num(nl + slen(nl), code);
    k = slen(nl);
    for (ls = 0; ls < n; ) {                    /* Zeile COUNTRY= suchen */
        for (i = ls; i < n && (b[i] == ' ' || b[i] == '\t'); i++)
            ;
        if (n - i >= 8) {
            static const char key[] = "COUNTRY";
            short j;
            for (j = 0; j < 7 && upc(b[i + j]) == key[j]; j++)
                ;
            if (j == 7) {
                WORD e = i + 7, rest;
                while (e < n && b[e] == ' ') e++;
                if (e < n && b[e] == '=') {
                    for (e = ls; e < n && b[e] != '\r' && b[e] != '\n'; e++)
                        ;
                    rest = n - e;               /* Zeile ls..e ersetzen  */
                    if (k > e - ls) {           /* laenger: nach hinten  */
                        WORD d2 = k - (e - ls);
                        for (j = (short)rest - 1; j >= 0; j--)
                            b[e + d2 + j] = b[e + j];
                        n += d2;
                    } else {
                        WORD d2 = (e - ls) - k;
                        for (j = 0; j < (short)rest; j++)
                            b[ls + k + j] = b[e + j];
                        n -= d2;
                    }
                    for (j = 0; j < (short)k; j++)
                        b[ls + j] = nl[j];
                    goto write;
                }
            }
        }
        while (ls < n && b[ls] != '\n')
            ls++;
        ls++;
    }
    if (n && b[n - 1] != '\n') { b[n++] = '\r'; b[n++] = '\n'; }
    for (i = 0; i < k; i++)
        b[n++] = nl[i];
    b[n++] = '\r'; b[n++] = '\n';
write:
    h = DosCreate(path);
    if (FAPI_FAILED(h)) {
        DosFreeSeg(sel);
        return 0;
    }
    for (i = 0; i < n; i += k) {                /* ueber DS-Puffer        */
        k = n - i > 256 ? 256 : n - i;
        for (ls = 0; ls < k; ls++)
            tmp[ls] = b[i + ls];
        DosWrite(h, tmp, k);
    }
    DosClose(h);
    DosFreeSeg(sel);
    return 1;
}

static void a_land(void)
{
    struct dlgb d;
    WORD i;
    l_sel = CTRY_DE;
    for (i = 0; i < CTRY_N; i++)
        if (ctry_tab[i].code == ctry.code)
            l_sel = i;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 30, 190, 130,
             "Land");
    DlgItem(&d, 8, 6, 174, 10, 0xFFFF, SS_LEFT, "STATIC", "&Land (Datum, Uhrzeit, Zahlen):");
    DlgItem(&d, 8, 18, 174, 76, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 8, 96, 174, 10, 0xFFFF, SS_LEFT, "STATIC",
            "Gilt nach dem Neustart (CONFIG.SYS).");
    okcancel(&d, 110, 190);
    if (GuiDialogBox(tpl, d.n, hmain, d_land, 0) != IDOK ||
        ctry_tab[l_sel].code == ctry.code)
        return;
    if (!cfg_country(ctry_tab[l_sel].code))
        GuiMessageBox(hmain, "CONFIG.SYS l\xE4\xDF" "t sich nicht schreiben.", "Land",
                      MB_OK | MB_ICONEXCLAMATION);
    else
        GuiMessageBox(hmain, "Das Land ist in der CONFIG.SYS eingetragen und gilt "
                      "nach dem n\xE4" "chsten Start.", "Land", MB_OK);
}

/* ---- Klang -------------------------------------------------------------- */
/* Wie der Klang der Systemsteuerung von Windows 3.1: links die Ereignisse
   aus WIN.INI [sounds] (Schluessel=Datei,Beschreibung), rechts die
   WAV-Dateien eines Verzeichnisses (Vorgabe das Windows-Verzeichnis \DOS)
   mit [..], Unterverzeichnissen und Laufwerken; Wahl einer Datei ordnet sie
   dem markierten Ereignis zu, <keine> schreibt "none". "Test" spielt die
   Datei ueber MMSYSTEM in GUI.EXE (sndPlaySound). "Systemklaenge
   aktivieren" ist [windows] Beep= (aus: MessageBeep bleibt still, Start
   und Ende der Oberflaeche klingen trotzdem - wie Windows 3.1). Darunter
   die Lautstaerke des Mischers. Liegt eine Datei im Windows-Verzeichnis,
   steht nur ihr Name in der WIN.INI (wie bei Windows), sonst der Pfad. */
#define K_NEV   24
#define K_FILE  0                               /* LB_SETITEMDATA rechts  */
#define K_DIR   1
#define K_NONE  2
#define K_DRV   3
static const BYTE mix_ch[3] = { AUDMIX_MASTER, AUDMIX_WAVE, AUDMIX_FM };
static WORD mix_old[3];
static short beep, k_n, k_cur, k_card;
static char k_key[K_NEV][24], k_file[K_NEV][80], k_desc[K_NEV][40];
static char k_dir[80];
static struct fapi_dirent fe;

static short k_ieq(const char *a, const char *b)
{
    while (*a && upc(*a) == upc(*b))
        a++, b++;
    return !*a && !*b;
}
/* Datei des Ereignisses mit Pfad -> tmp (leer: keine) */
static void k_path(short e)
{
    const char *f = k_file[e];
    short i;
    tmp[0] = 0;
    if (!f[0] || k_ieq(f, "none"))
        return;
    for (i = 0; f[i] && f[i] != '\\' && f[i] != ':'; i++)
        ;
    if (!f[i]) {                                /* nur der Name: Windows- */
        scpy(tmp, windir, sizeof(tmp));         /* Verzeichnis            */
        scat(tmp, "\\");
    }
    scat(tmp, f);
}
static void k_files(HWND h)
{
    static struct fapi_fsinfo fs;
    short n, l, d;
    long i;
    GuiSendDlgItemMessage(h, 22, LB_RESETCONTENT, 0, 0);
    i = GuiSendMessageStr(GuiGetDlgItem(h, 22), LB_ADDSTRING, 0, "<keine>");
    if (i >= 0)
        GuiSendDlgItemMessage(h, 22, LB_SETITEMDATA, (WORD)i, K_NONE);
    for (n = 0; n < 400 && !FAPI_FAILED(DosFindEntry(&fe, n, k_dir)); n++) {
        if (fe.attr & 0x08)
            continue;
        l = slen(fe.name);
        if (fe.attr & 0x10) {
            if (fe.name[0] == '.' && !fe.name[1])
                continue;
            line[0] = '[';
            GuiOemToAnsi(fe.name, line + 1);
            line[120] = 0;
            scat(line, "]");
            d = K_DIR;
        } else {
            if (l < 5 || fe.name[l - 4] != '.' || upc(fe.name[l - 3]) != 'W' ||
                upc(fe.name[l - 2]) != 'A' || upc(fe.name[l - 1]) != 'V')
                continue;
            GuiOemToAnsi(fe.name, line);
            line[120] = 0;
            d = K_FILE;
        }
        i = GuiSendMessageStr(GuiGetDlgItem(h, 22), LB_ADDSTRING, 0, line);
        if (i >= 0)
            GuiSendDlgItemMessage(h, 22, LB_SETITEMDATA, (WORD)i, d);
    }
    for (d = 2; d < 26; d++)                    /* Laufwerke ab C:        */
        if (!FAPI_FAILED(DosQFSInfo(d, &fs))) {
            scpy(line, "[-c-]", 8);
            line[2] = (char)('a' + d);
            i = GuiSendMessageStr(GuiGetDlgItem(h, 22), LB_ADDSTRING, 0, line);
            if (i >= 0)
                GuiSendDlgItemMessage(h, 22, LB_SETITEMDATA, (WORD)i, K_DRV);
        }
    GuiOemToAnsi(k_dir, line);
    line[60] = 0;
    GuiSetDlgItemText(h, 23, line);
}
/* Auswahl rechts zur Datei des markierten Ereignisses */
static void k_show(HWND h)
{
    short i, l;
    long r = -1;
    if (k_cur < 0 || k_cur >= k_n)
        return;
    k_path(k_cur);
    if (!tmp[0])
        r = GuiSendMessageStr(GuiGetDlgItem(h, 22), LB_FINDSTRING, 0xFFFF, "<keine>");
    else {
        for (i = l = 0; tmp[i]; i++)
            if (tmp[i] == '\\')
                l = i;
        tmp[l] = 0;
        GuiOemToAnsi(k_dir, line);
        if (k_ieq(tmp, line))
            r = GuiSendMessageStr(GuiGetDlgItem(h, 22), LB_FINDSTRING, 0xFFFF, tmp + l + 1);
    }
    GuiSendDlgItemMessage(h, 22, LB_SETCURSEL, (WORD)r, 0);
}
static void k_play(void)
{
    if (k_cur < 0 || k_cur >= k_n || !k_card)
        return;
    k_path(k_cur);
    if (tmp[0])
        GuiPlaySound(tmp, SND_ASYNC | SND_NODEFAULT);
    else
        GuiPlaySound(0, 0);
}
/* Wahl rechts: Datei zuordnen bzw. Verzeichnis/Laufwerk wechseln */
static void k_pick(HWND h, short dbl)
{
    short i = lb_cur(h, 22), l;
    WORD d;
    if (i < 0)
        return;
    d = (WORD)GuiSendDlgItemMessage(h, 22, LB_GETITEMDATA, i, 0);
    GuiSendMessageBuf(GuiGetDlgItem(h, 22), LB_GETTEXT, i, line, 120, 1);
    if (d == K_DIR || d == K_DRV) {
        if (!dbl)
            return;
        if (d == K_DRV) {
            k_dir[0] = (char)upc(line[2]);
            k_dir[1] = ':';
            k_dir[2] = '\\';
            k_dir[3] = 0;
        } else if (line[1] == '.' && line[2] == '.') {
            for (i = l = 0; k_dir[i]; i++)
                if (k_dir[i] == '\\')
                    l = i;
            k_dir[l < 3 ? 3 : l] = 0;           /* "C:\" bleibt           */
        } else {
            l = slen(line);
            line[l - 1] = 0;
            if (k_dir[slen(k_dir) - 1] != '\\')
                scat(k_dir, "\\");
            if (slen(k_dir) + l < (short)sizeof(k_dir))
                scat(k_dir, line + 1);          /* (ANSI = OEM bei ASCII)  */
        }
        k_files(h);
        k_show(h);
        return;
    }
    if (k_cur < 0 || k_cur >= k_n)
        return;
    if (d == K_NONE)
        scpy(k_file[k_cur], "none", sizeof(k_file[0]));
    else {
        GuiOemToAnsi(k_dir, tmp);
        if (k_ieq(tmp, windir) ||
            (slen(tmp) == slen(windir) + 1 && tmp[slen(tmp) - 1] == '\\'))
            tmp[0] = 0;                         /* im Windows-Verzeichnis */
        else if (tmp[slen(tmp) - 1] != '\\')
            scat(tmp, "\\");
        scat(tmp, line);
        scpy(k_file[k_cur], tmp, sizeof(k_file[0]));
    }
    if (dbl)
        k_play();
}

static long d_klang(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i, v;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 3; i++) {
            v = (short)AudMixer(mix_ch[i], 0xFFFF);
            if (FAPI_FAILED((WORD)v)) {
                GuiEnableWindow(GuiGetDlgItem(h, 11 + i), 0);
                v = 0;
            }
            sb_init(h, 11 + i, 0, 100, v);
        }
        GuiCheckDlgButton(h, 15, beep);
        for (i = 0; i < k_n; i++) {
            long r = GuiSendMessageStr(GuiGetDlgItem(h, 21), LB_ADDSTRING, 0,
                                       k_desc[i][0] ? k_desc[i] : k_key[i]);
            if (r >= 0)
                GuiSendDlgItemMessage(h, 21, LB_SETITEMDATA, (WORD)r, i);
        }
        k_files(h);
        GuiSendDlgItemMessage(h, 21, LB_SETCURSEL, 0, 0);
        k_cur = k_n ? (short)GuiSendDlgItemMessage(h, 21, LB_GETITEMDATA, 0, 0) : -1;
        k_show(h);
        if (!k_card)
            GuiEnableWindow(GuiGetDlgItem(h, 24), 0);
        return 1;
    }
    if (m == WM_HSCROLL) {
        HWND c = HIWORD(lp);
        for (i = 0; i < 3 && c != GuiGetDlgItem(h, 11 + i); i++)
            ;
        if (i < 3 && (v = sb_move(h, wp, lp, 0, 100, 10)) >= 0)
            AudMixer(mix_ch[i], v);             /* gleich hoeren          */
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (wp == 21 && (HIWORD(lp) == LBN_SELCHANGE || HIWORD(lp) == LBN_DBLCLK)) {
        i = lb_cur(h, 21);
        if (i >= 0) {
            k_cur = (short)GuiSendDlgItemMessage(h, 21, LB_GETITEMDATA, i, 0);
            k_show(h);
            if (HIWORD(lp) == LBN_DBLCLK)
                k_play();
        }
        return 1;
    }
    if (wp == 22 && (HIWORD(lp) == LBN_SELCHANGE || HIWORD(lp) == LBN_DBLCLK)) {
        k_pick(h, HIWORD(lp) == LBN_DBLCLK);
        return 1;
    }
    if (wp == 24) {
        k_play();
        return 1;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        if (wp == IDOK)
            beep = GuiIsDlgButtonChecked(h, 15) != 0;
        if (k_card)
            GuiPlaySound(0, 0);                 /* Test anhalten          */
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

/* WIN.INI [sounds] lesen: Schluessel, Datei, Beschreibung */
static void k_load(void)
{
    static char keys[700];
    WORD o;
    short i;
    k_n = 0;
    keys[0] = keys[1] = 0;
    GuiGetProfile("WIN.INI", "sounds", 0, "", keys, sizeof(keys) - 1);
    for (o = 0; o < sizeof(keys) - 1 && keys[o] && k_n < K_NEV; o += slen(keys + o) + 1) {
        GuiGetProfile("WIN.INI", "sounds", keys + o, "", tmp, sizeof(tmp));
        scpy(k_key[k_n], keys + o, sizeof(k_key[0]));
        for (i = 0; tmp[i] && tmp[i] != ','; i++)
            ;
        scpy(k_desc[k_n], tmp[i] ? tmp + i + 1 : "", sizeof(k_desc[0]));
        tmp[i] = 0;
        scpy(k_file[k_n], tmp, sizeof(k_file[0]));
        k_n++;
    }
}

static void a_klang(void)
{
    struct dlgb d;
    static char info[64];
    short i;
    for (i = 0; i < 3; i++)
        mix_old[i] = AudMixer(mix_ch[i], 0xFFFF);
    GuiGetProfile("WIN.INI", "windows", "Beep", "yes", tmp, sizeof(tmp));
    beep = upc(tmp[0]) != 'N' && tmp[0] != '0';
    k_card = !FAPI_FAILED(AudInfo(info));
    if (!k_card)
        scpy(info, "Keine Soundkarte (DEVICE=SB16.SYS)", sizeof(info));
    k_load();
    scpy(k_dir, windir, sizeof(k_dir));
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 16, 272, 214,
             "Klang");
    DlgItem(&d, 8, 4, 256, 10, 0xFFFF, SS_LEFT, "STATIC", info);
    DlgItem(&d, 8, 18, 120, 10, 0xFFFF, SS_LEFT, "STATIC", "&Ereignisse:");
    DlgItem(&d, 8, 28, 124, 84, 21, LBS_NOTIFY | LBS_SORT | WS_VSCROLL | WS_BORDER | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 140, 18, 120, 10, 0xFFFF, SS_LEFT, "STATIC", "&Dateien:");
    DlgItem(&d, 140, 28, 124, 84, 22, LBS_NOTIFY | LBS_SORT | WS_VSCROLL | WS_BORDER | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 140, 113, 124, 10, 23, SS_LEFT, "STATIC", "");
    DlgItem(&d, 8, 116, 124, 12, 15, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "&Systemkl\xE4nge aktivieren");
    DlgItem(&d, 214, 126, 50, 14, 24, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Test");
    DlgItem(&d, 8, 146, 60, 10, 0xFFFF, SS_LEFT, "STATIC", "&Gesamt:");
    DlgItem(&d, 70, 146, 194, 10, 11, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 160, 60, 10, 0xFFFF, SS_LEFT, "STATIC", "D&igital:");
    DlgItem(&d, 70, 160, 194, 10, 12, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 174, 60, 10, 0xFFFF, SS_LEFT, "STATIC", "&FM-Musik:");
    DlgItem(&d, 70, 174, 194, 10, 13, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    okcancel(&d, 192, 272);
    if (GuiDialogBox(tpl, d.n, hmain, d_klang, 0) != IDOK) {
        for (i = 0; i < 3; i++)
            if (!FAPI_FAILED(mix_old[i]))
                AudMixer(mix_ch[i], mix_old[i]);
        return;
    }
    GuiWriteProfile("WIN.INI", "windows", "Beep", beep ? "yes" : "no");
    for (i = 0; i < k_n; i++) {
        scpy(line, k_file[i], sizeof(line));
        if (k_desc[i][0]) {
            scat(line, ",");
            scat(line, k_desc[i]);
        }
        GuiWriteProfile("WIN.INI", "sounds", k_key[i], line);
    }
}

/* ---- Schriftarten ------------------------------------------------------- */
/* Liste wie die Systemsteuerung von Windows 3.1: Anzeigename mit Art,
   z. B. "Arial Fett (TrueType)", nicht der Dateiname (vom Nutzer
   gemeldet). Quellen: TrueType-/OpenType-Dateien in \DOS\FONTS (Name aus
   der Tabelle 'name' der Datei: vollstaendiger Name, nameID 4, sonst
   Familie, nameID 1; Microsoft UTF-16BE vor Macintosh, Deutsch vor
   Englisch) und die Eintraege in WIN.INI [fonts] (Schluessel ist schon der
   Anzeigename, z. B. von Windows oder Office eingetragen). Die Liste ist
   sortiert; je Eintrag haelt LB_SETITEMDATA die Stelle in f_pool: Datei-
   name in \DOS\FONTS bzw. mit F_INI der Schluessel in [fonts]. Entfernen
   loescht die Datei bzw. nur den Schluessel (wie Windows 3.1 ohne
   "Schriftdatei auch loeschen"). */
#define F_POOL  2400
#define F_INI   0x8000
static char f_dir[80], f_pool[F_POOL], f_keys[1600];
static WORD f_used;
static BYTE f_buf[256];

static WORD f_be16(const BYTE *p) { return (WORD)p[0] << 8 | p[1]; }
static int f_at(short h, unsigned long pos, BYTE *b, WORD n)
{
    return FAPI_FAILED(DosSeek(h, &pos)) || DosRead(h, b, n) != n;
}

/* Anzeigename aus der Tabelle 'name' einer TrueType-Datei -> out (ANSI),
   0 = gefunden */
static int f_ttname(const char *path, char *out, WORD n)
{
    short h;
    WORD i, k, c, nt, so, best = 0, bl = 0, bo = 0, pid, lang, id, sc;
    unsigned long o = 0;
    out[0] = 0;
    if (FAPI_FAILED(h = DosOpen(path)))
        return -1;
    if (f_at(h, 0, f_buf, 12))
        goto aus;
    nt = f_be16(f_buf + 4);                     /* Tabellenverzeichnis    */
    for (i = 0; i < nt && i < 64 && !o; i++) {
        if (f_at(h, 12 + (WORD)(i * 16), f_buf, 16))
            goto aus;
        if (f_buf[0] == 'n' && f_buf[1] == 'a' && f_buf[2] == 'm' && f_buf[3] == 'e')
            o = (unsigned long)f_be16(f_buf + 8) << 16 | f_be16(f_buf + 10);
    }
    if (!o || f_at(h, o, f_buf, 6))
        goto aus;
    c = f_be16(f_buf + 2);
    so = f_be16(f_buf + 4);
    for (i = 0; i < c && i < 300; i += k) {     /* Saetze zu je 12 Byte   */
        k = c - i < 20 ? c - i : 20;
        if (f_at(h, o + 6 + (WORD)(i * 12), f_buf, k * 12))
            goto aus;
        for (nt = 0; nt < k; nt++) {
            const BYTE *r = f_buf + nt * 12;
            pid = f_be16(r);
            lang = f_be16(r + 4);
            id = f_be16(r + 6);
            if (id != 4 && id != 1)
                continue;
            if (pid == 3)                       /* Microsoft, UTF-16BE    */
                sc = lang == 0x0407 ? 6 : lang == 0x0409 ? 5 : 4;
            else if (pid == 1 && !f_be16(r + 2))
                sc = 2;                         /* Macintosh Roman        */
            else
                continue;
            if (id == 4)                        /* voller Name zuerst     */
                sc += 8;
            if (sc > best) {
                best = sc; bl = f_be16(r + 8); bo = f_be16(r + 10);
            }
        }
    }
    if (!best)
        goto aus;
    if (bl > sizeof(f_buf))
        bl = sizeof(f_buf);
    if (f_at(h, o + so + bo, f_buf, bl))
        goto aus;
    pid = (best & 7) >= 4;                      /* UTF-16BE               */
    for (i = k = 0; i < bl && k + 1 < n; i += pid ? 2 : 1) {
        WORD u = pid ? f_be16(f_buf + i) : f_buf[i];
        if (!pid && u >= 0x80)
            u = '?';                            /* Mac Roman ausserhalb ASCII */
        else if (u == 0x2019)
            u = '\'';
        else if (u > 0xFF)
            u = '?';
        if (u >= 0x20)
            out[k++] = (char)u;
    }
    out[k] = 0;
aus:
    DosClose(h);
    return out[0] ? 0 : -1;
}

/* Eintrag in die Liste, s merkt sich die Stelle (Datei bzw. Schluessel) */
static void f_add(HWND h, const char *txt, const char *s, WORD flag)
{
    WORD l = slen(s) + 1;
    long i;
    if (f_used + l > F_POOL)
        return;
    scpy(f_pool + f_used, s, l);
    i = GuiSendMessageStr(GuiGetDlgItem(h, 11), LB_ADDSTRING, 0, txt);
    if (i >= 0)
        GuiSendDlgItemMessage(h, 11, LB_SETITEMDATA, (WORD)i, f_used | flag);
    f_used += l;
}

/* Dateiname ohne Pfad */
static const char *f_base(const char *p)
{
    const char *b = p;
    for (; *p; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    return b;
}
static int f_same(const char *a, const char *b)
{
    while (*a && upc(*a) == upc(*b))
        a++, b++;
    return !*a && !*b;
}

static void f_fill(HWND h)
{
    WORD n, l, c = 0, o;
    const char *x;
    GuiSendDlgItemMessage(h, 11, LB_RESETCONTENT, 0, 0);
    f_used = 0;
    /* DosFindEntry nimmt ein Verzeichnis, kein Muster (vorher stand hier
       \\*.TTF - die Liste blieb immer leer, vom Nutzer gemeldet) */
    for (n = 0; c < 200 && !FAPI_FAILED(DosFindEntry(&fe, n, f_dir)); n++) {
        if (fe.attr & 0x18)                     /* Verzeichnis, Bezeichnung */
            continue;
        l = slen(fe.name);
        if (l < 5 || fe.name[l - 4] != '.')
            continue;
        x = fe.name + l - 3;
        if (!((upc(x[0]) == 'T' || upc(x[0]) == 'O') && upc(x[1]) == 'T' &&
              upc(x[2]) == 'F'))                /* TrueType und OpenType  */
            continue;
        scpy(tmp, f_dir, sizeof(tmp));
        scat(tmp, "\\");
        scat(tmp, fe.name);
        if (f_ttname(tmp, line, 120)) {         /* keine Namenstabelle    */
            GuiOemToAnsi(fe.name, line);
            line[120] = 0;
        }
        scat(line, " (TrueType)");             /* auch .OTF: nur mit TrueType-Umrissen */
        f_add(h, line, fe.name, 0);
        c++;
    }
    /* WIN.INI [fonts]: Schluessel = Anzeigename; schon oben gezeigte
       Dateien aus \DOS\FONTS nicht doppelt */
    f_keys[0] = f_keys[1] = 0;
    GuiGetProfile("WIN.INI", "fonts", 0, "", f_keys, sizeof(f_keys) - 1);
    for (o = 0; o < sizeof(f_keys) - 1 && f_keys[o] && c < 300; o += slen(f_keys + o) + 1) {
        GuiGetProfile("WIN.INI", "fonts", f_keys + o, "", tmp, sizeof(tmp));
        if (!tmp[0])
            continue;
        x = f_base(tmp);
        for (n = 0; n < f_used; n += slen(f_pool + n) + 1)
            if (f_same(f_pool + n, x))
                break;
        if (n < f_used)
            continue;
        f_add(h, f_keys + o, f_keys + o, F_INI);
        c++;
    }
    if (!c)
        lb_add(h, 11, "(keine - Core Fonts laden)");
}

static long d_schr(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    WORD d;
    (void)lp;
    if (m == WM_INITDIALOG) {
        f_fill(h);
        return 1;
    }
    if (m == WM_COMMAND && wp == 21) {          /* Core Fonts laden       */
        if (GuiWinExec("COREFONT.EXE", SW_SHOWNORMAL) < 32)
            GuiMessageBox(h, "COREFONT.EXE fehlt (Setup-Diskette 3).", "Schriftarten",
                          MB_OK | MB_ICONEXCLAMATION);
        return 1;
    }
    if (m == WM_COMMAND && wp == 22) {          /* entfernen              */
        if ((i = lb_cur(h, 11)) < 0)
            return 1;
        GuiSendMessageBuf(GuiGetDlgItem(h, 11), LB_GETTEXT, i, tmp, 120, 1);
        if (tmp[0] == '(')
            return 1;
        d = (WORD)GuiSendDlgItemMessage(h, 11, LB_GETITEMDATA, i, 0);
        if ((d & ~F_INI) >= f_used)
            return 1;
        scpy(line, "Schriftart ", sizeof(line));
        scat(line, tmp);
        if (d & F_INI)
            scat(line, " aus WIN.INI [fonts] entfernen?");
        else {
            scat(line, " entfernen?\nDie Datei ");
            GuiOemToAnsi(f_pool + d, tmp);
            scat(line, tmp);
            scat(line, " wird gel\xF6scht.");
        }
        if (GuiMessageBox(h, line, "Schriftarten", MB_YESNO | MB_ICONEXCLAMATION) != IDYES)
            return 1;
        if (d & F_INI)
            GuiWriteProfile("WIN.INI", "fonts", f_pool + (d & ~F_INI), 0);
        else {
            scpy(line, f_dir, sizeof(line));
            scat(line, "\\");
            scat(line, f_pool + d);
            if (FAPI_FAILED(DosDelete(line)))
                GuiMessageBox(h, "Die Datei ist in Benutzung (Oberfl\xE4" "che neu starten).",
                              "Schriftarten", MB_OK | MB_ICONEXCLAMATION);
        }
        f_fill(h);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_schr(void)
{
    struct dlgb d;
    scpy(f_dir, "C:\\DOS\\FONTS", sizeof(f_dir));
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[1] == ':')
        f_dir[0] = tmp[0];
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 30, 240, 140,
             "Schriftarten");
    DlgItem(&d, 8, 6, 224, 10, 0xFFFF, SS_LEFT, "STATIC", "&Installierte Schriftarten:");
    DlgItem(&d, 8, 18, 164, 84, 11, WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_SORT, "LISTBOX", "");
    DlgItem(&d, 178, 18, 54, 14, 21, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Laden...");
    DlgItem(&d, 178, 36, 54, 14, 22, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Entfernen");
    DlgItem(&d, 8, 104, 224, 10, 0xFFFF, SS_LEFT, "STATIC",
            "Neue Schriften gelten nach dem Neustart der Oberfl\xE4" "che.");
    DlgItem(&d, 95, 120, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "Schlie\xDF" "en");
    GuiDialogBox(tpl, d.n, hmain, d_schr, 0);
}

/* ---- Hauptfenster ------------------------------------------------------- */
/* ---- Anzeige ------------------------------------------------------------ */
/* Aufloesung und Farbtiefe wie "Eigenschaften von Anzeige" bei Windows 98:
   Bild des Bildschirms (Fenster darin so gross, wie es bei der gewaehlten
   Aufloesung waere), Farben als Klappliste mit Farbleiste, Bildschirm-
   bereich als Regler "Weniger - Mehr", "Erweitert..." wie bei Windows 2000
   (Grafikkarte und Modi). 256 Farben und High Color (16 Bit je Punkt) gehen
   ueber VESA (Modi, die die Karte meldet); 16 Farben nur 640x480 (VGA).
   Uebernehmen stellt sofort um, danach 15 s Zeit zum Bestaetigen, sonst
   zurueck. Ablage wie Windows NT in der Registry: HKEY_LOCAL_MACHINE\System\
   CurrentControlSet\Services\VESA\Device0, DefaultSettings.BitsPerPel/
   XResolution/YResolution (GUI.EXE liest sie beim Start, SYSTEM.INI
   [display] nur noch als Rueckfall). Farben: 0 = 16, 1 = 256, 2 = HC,
   3 = True Color (32 Bit). */
#define NRES 16
static WORD r_w[NRES], r_h[NRES];
static BYTE r_f[NRES];                   /* Bit 1: 256 Farben, 2: High Color, 3: True Color */
static short r_n, a_res, a_col;          /* Liste, Wahl                     */
static short o_res, o_col;               /* gilt gerade                     */
static BYTE c_has[4], c_n, c_idx[4];     /* Farben in der Klappliste        */
static const char *const col_name[4] = { "16 Farben", "256 Farben", "High Color (16 Bit)",
                                         "True Color (32 Bit)" };
#define COL_BITS(c) ((c) == 3 ? 32 : (c) == 2 ? 16 : (c) ? 8 : 4)
static short wait_s;
/* Ablage wie Windows NT: DefaultSettings.* unter dem Dienst des Treibers */
static const char k_dev[] =
    "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\VESA\\Device0";
static struct fapi_vesamode vm;
/* a * b / c ohne Bibliothek (Ergebnis < 65536) und a * b als DWORD */
WORD muldiv(WORD a, WORD b, WORD c);
#pragma aux muldiv = "mul dx" "div cx" parm [ax] [dx] [cx] value [ax] modify [dx];
DWORD mulw(WORD a, WORD b);
#pragma aux mulw = "mul dx" parm [ax] [dx] value [dx ax];

/* Ab 256 Farben haelt GUI.EXE eine Kopie des Bildschirms im Speicher
   (Breite x Hoehe x Byte je Punkt). Modi, deren Kopie mehr als ein Achtel
   des Arbeitsspeichers braucht, bietet die Liste nicht an (Entscheidung
   des Nutzers, 22.12.2026, docs/OPTIMIERUNG.md A9); der laufende Modus
   bleibt immer drin. Auf 5.x zaehlt ausserdem wie beim Start (gdi.c
   gdi_room), was frei ist. Rueckgabe in KB, mem_lim = etwas fehlt */
static BYTE mem_lim;
static struct fapi_meminfo mi;
static DWORD copy_kb(WORD w, WORD h, short c)
{
    DWORD n = mulw(w, h);
    if (c == 0)
        return 0;
    if (c >= 2) n += n;
    if (c == 3) n += n;
    return (n + 1023) >> 10;
}
static DWORD copy_max(void)
{
    DWORD m;
    mi.total_kb32 = 0;
    if (FAPI_FAILED(DosMemInfo(&mi)) || !mi.total_kb32)
        return 0xFFFFFFFFUL;
    m = ((mi.total_kb32 + 1023) >> 10) << 7;    /* volle MB, davon 1/8  */
#ifndef CPU386
    {
        static struct fapi_cacheinfo ci;
        DWORD fr = mi.free_kb32 + copy_kb(GuiGetSystemMetrics(0),
                                          GuiGetSystemMetrics(1), o_col);
        if (!FAPI_FAILED(DosCacheInfo(&ci)) && ci.kb > ci.min_kb)
            fr += ci.kb - ci.min_kb;
        fr = fr > 768 ? fr - 768 : 0;           /* GUI_ROOM_KB in gdi.c */
        if (fr < m)
            m = fr;
    }
#endif
    return m;
}

static void res_scan(void)
{
    WORD i, k, j, bp;
    BYTE f;
    DWORD lim;
    r_n = 1;
    r_w[0] = 640; r_h[0] = 480; r_f[0] = 0;
    for (i = 0; i < 128 && !FAPI_FAILED(VioVesa(VESA_MODE, i, &vm)); i++) {
        if (vm.bpp == 8 && (vm.model & 0x7F) == 4)
            f = 2;
        else if ((vm.bpp == 16 || vm.bpp == 15) && (vm.model & 0x7F) == 6)
            f = 4;                      /* High Color (5-6-5 oder 5-5-5) */
        else if (vm.bpp == 32 && (vm.model & 0x7F) == 6)
            f = 8;                      /* True Color                    */
        else
            continue;
        if (vm.width < 640 || vm.height < 480 || vm.width > 1920 || vm.height > 1200)
            continue;
        for (k = 0; k < (WORD)r_n && (r_w[k] != vm.width || r_h[k] != vm.height); k++)
            ;
        if (k < (WORD)r_n) {
            r_f[k] |= f;
            continue;
        }
        if (r_n >= NRES)
            continue;
        for (k = r_n; k > 0 && mulw(r_w[k - 1], r_h[k - 1]) > mulw(vm.width, vm.height); k--) {
            r_w[k] = r_w[k - 1];
            r_h[k] = r_h[k - 1];
            r_f[k] = r_f[k - 1];
        }
        r_w[k] = vm.width;
        r_h[k] = vm.height;
        r_f[k] = f;
        r_n++;
    }
    bp = GuiGetDeviceCaps(0, 12);
    o_col = bp >= 32 ? 3 : bp >= 16 ? 2 : bp >= 8 ? 1 : 0;
    if (o_col == 1)                     /* 256 ueber VIO_SVGA8 (ohne VESA) */
        r_f[0] |= 2;
    j = GuiGetSystemMetrics(0);
    lim = copy_max();
    mem_lim = 0;
    for (i = k = 0; k < (WORD)r_n; k++) {       /* zu grosse Modi weg   */
        for (f = 1; f < 4; f++)
            if ((r_f[k] & (1 << f)) && copy_kb(r_w[k], r_h[k], f) > lim &&
                (f != (BYTE)o_col || r_w[k] != j ||
                 r_h[k] != (WORD)GuiGetSystemMetrics(1))) {
                r_f[k] &= ~(1 << f);
                mem_lim = 1;
            }
        if (k && !r_f[k])                       /* 640x480: 16 Farben   */
            continue;
        r_w[i] = r_w[k];
        r_h[i] = r_h[k];
        r_f[i++] = r_f[k];
    }
    r_n = i;
    for (o_res = 0, k = 0; k < (WORD)r_n; k++)
        if (r_w[k] == j && r_h[k] == (WORD)GuiGetSystemMetrics(1))
            o_res = k;
    c_has[0] = 1;
    c_has[1] = c_has[2] = c_has[3] = 0;
    for (k = 0; k < (WORD)r_n; k++) {
        if (r_f[k] & 2) c_has[1] = 1;
        if (r_f[k] & 4) c_has[2] = 1;
        if (r_f[k] & 8) c_has[3] = 1;
    }
    for (c_n = 0, k = 0; k < 4; k++)
        if (c_has[k])
            c_idx[c_n++] = (BYTE)k;
}
/* gibt es Farben c bei Aufloesung k? */
static short res_ok(short k, short c)
{
    return c == 0 ? k == 0 : (r_f[k] & (c == 1 ? 2 : c == 2 ? 4 : 8)) != 0;
}

static void fill(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br = GuiCreateSolidBrush(c);
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}
/* 3D-Kante: hell oben/links, dunkel unten/rechts */
static void edge3(HDC dc, short l, short t, short r, short b, DWORD hi, DWORD lo)
{
    fill(dc, l, t, r, t + 1, hi);
    fill(dc, l, t, l + 1, b, hi);
    fill(dc, l, b - 1, r, b, lo);
    fill(dc, r - 1, t, r, b, lo);
}

/* Bildschirm mit Fenster: Breite des Fensters ~ 400 Punkte der Aufloesung */
static long anz_bild(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    short w, ht, ml, mr, mb, sl, st, sr, sb, fw, fh, fx, fy;
    if (m == WM_ERASEBKGND)
        return 1;
    if (m != WM_PAINT)
        return GuiDefWindowProc(h, m, wp, lp);
    dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &c);
    w = c.right; ht = c.bottom;
    fill(dc, 0, 0, w, ht, GuiGetSysColor(5));      /* wie der Dialog    */
    ml = w / 8; mr = w - w / 8; mb = ht * 4 / 5;
    fill(dc, ml, 0, mr, mb, 0xC0C0C0UL);                /* Gehaeuse     */
    edge3(dc, ml, 0, mr, mb, 0xFFFFFFUL, 0x000000UL);
    edge3(dc, ml + 1, 1, mr - 1, mb - 1, 0xDFDFDFUL, 0x808080UL);
    sl = ml + 9; st = 9; sr = mr - 9; sb = mb - 12;
    edge3(dc, sl - 1, st - 1, sr + 1, sb + 1, 0x808080UL, 0xFFFFFFUL);
    fill(dc, sl, st, sr, sb, GuiGetSysColor(1));        /* Desktop      */
    /* Fenster 400x300 bei der gewaehlten Aufloesung, verkleinert */
    fw = (short)muldiv(sr - sl, 400, r_w[a_res]);
    fh = (short)muldiv(sb - st, 300, r_h[a_res]);
    fx = sl + (sr - sl) / 8; fy = st + (sb - st) / 8;
    fill(dc, fx, fy, fx + fw, fy + fh, 0xC0C0C0UL);
    edge3(dc, fx, fy, fx + fw, fy + fh, 0xFFFFFFUL, 0x000000UL);
    fill(dc, fx + 2, fy + 2, fx + fw - 2, fy + 2 + fh / 8 + 1, GuiGetSysColor(2));
    fill(dc, fx + 2, fy + fh / 8 + 5, fx + fw - 2, fy + fh - 2, 0xFFFFFFUL);
    fill(dc, sr - 7, sb + 4, sr - 3, sb + 6, 0x00C000UL);   /* Lampe    */
    fill(dc, w / 2 - w / 12, mb, w / 2 + w / 12, ht - 6, 0x808080UL);   /* Fuss */
    fill(dc, w / 2 - w / 4, ht - 6, w / 2 + w / 4, ht, 0xC0C0C0UL);
    edge3(dc, w / 2 - w / 4, ht - 6, w / 2 + w / 4, ht, 0xFFFFFFUL, 0x000000UL);
    GuiEndPaint(h, &ps);
    return 0;
}

/* Farbleiste: 16 Grundfarben bzw. Regenbogen */
static const DWORD vga16[16] = {
    0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL, 0x800000UL, 0x800080UL,
    0x808000UL, 0xC0C0C0UL, 0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL,
    0xFF0000UL, 0xFF00FFUL, 0xFFFF00UL, 0xFFFFFFUL };
static DWORD hue(short i, short n)              /* 0..n-1 -> Farbe     */
{
    WORD k = muldiv(i, 1530, n), s = k / 255, v = k % 255, r, g, b;
    switch (s) {
    case 0: r = 255; g = v; b = 0; break;
    case 1: r = 255 - v; g = 255; b = 0; break;
    case 2: r = 0; g = 255; b = v; break;
    case 3: r = 0; g = 255 - v; b = 255; break;
    case 4: r = v; g = 0; b = 255; break;
    default: r = 255; g = 0; b = 255 - v; break;
    }
    return (DWORD)r | ((DWORD)g << 8) | ((DWORD)b << 16);
}
static long anz_farb(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT c;
    HDC dc;
    short i, n;
    if (m == WM_ERASEBKGND)
        return 1;
    if (m != WM_PAINT)
        return GuiDefWindowProc(h, m, wp, lp);
    dc = GuiBeginPaint(h, &ps);
    GuiGetClientRect(h, &c);
    n = a_col == 3 ? 128 : a_col == 2 ? 64 : a_col ? 32 : 16;
    for (i = 0; i < n; i++)
        fill(dc, (short)muldiv(c.right, i, n), 0, (short)muldiv(c.right, i + 1, n),
             c.bottom, a_col ? hue(i, n) : vga16[i]);
    GuiEndPaint(h, &ps);
    return 0;
}

static void anz_show(HWND h)
{
    short n;
    char *p = num(tmp, r_w[a_res]);
    *p++ = ' '; *p++ = 'x'; *p++ = ' ';
    p = num(p, r_h[a_res]);
    scpy(p, " Bildpunkte", 20);
    GuiSetDlgItemText(h, 14, tmp);
    GuiSetScrollPos(GuiGetDlgItem(h, 13), SB_CTL, a_res, 1);
    for (n = 0; n < c_n && c_idx[n] != a_col; n++)
        ;
    GuiSendDlgItemMessage(h, 11, CB_SETCURSEL, n, 0);
    GuiInvalidateRect(GuiGetDlgItem(h, 10), 0, 0);
    GuiInvalidateRect(GuiGetDlgItem(h, 12), 0, 0);
    GuiEnableWindow(GuiGetDlgItem(h, 15), a_res != o_res || a_col != o_col);
}

/* Rueckfrage nach dem Umstellen, zurueck nach 15 s */
static long d_keep(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        wait_s = 15;
        GuiSetTimer(h, 1, 1000);
        return 1;
    }
    if (m == WM_TIMER) {
        char *p = num(tmp, --wait_s > 0 ? wait_s : 0);
        scpy(p, " Sekunden bis zur alten Einstellung.", 40);
        GuiSetDlgItemText(h, 11, tmp);
        if (wait_s <= 0) {
            GuiKillTimer(h, 1);
            GuiEndDialog(h, IDNO);
        }
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDYES || wp == IDNO || wp == IDCANCEL)) {
        GuiKillTimer(h, 1);
        GuiEndDialog(h, wp == IDYES ? IDYES : IDNO);
        return 1;
    }
    return 0;
}

/* gewaehlte Einstellung einstellen und bestaetigen lassen; 1 = gilt */
static short anz_apply(HWND h)
{
    struct dlgb d;
    static BYTE kt[400];
    short r;
    if (a_res == o_res && a_col == o_col)
        return 1;
    r = GuiChangeDisplay(COL_BITS(a_col), r_w[a_res], r_h[a_res]);
    if (r) {
        GuiMessageBox(h, "Diese Einstellung l\xE4\xDFt sich mit der Grafikkarte nicht "
                      "verwenden (oder es fehlt Arbeitsspeicher). Die alte Einstellung "
                      "bleibt.", "Anzeige", MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    DlgBegin(&d, kt, sizeof(kt), WS_POPUP | WS_CAPTION, -1, -1, 200, 64,
             "Anzeige");
    DlgItem(&d, 8, 6, 184, 10, 0xFFFF, SS_LEFT, "STATIC",
            "M\xF6" "chten Sie diese Einstellung beibehalten?");
    DlgItem(&d, 8, 20, 184, 10, 11, SS_LEFT, "STATIC",
            "15 Sekunden bis zur alten Einstellung.");
    DlgItem(&d, 46, 42, 50, 14, IDYES, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "&Ja");
    DlgItem(&d, 104, 42, 50, 14, IDNO, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Nein");
    if (GuiDialogBox(kt, d.n, h, d_keep, 0) != IDYES) {
        GuiChangeDisplay(COL_BITS(o_col), r_w[o_res], r_h[o_res]);
        return 0;
    }
    o_res = a_res;
    o_col = a_col;
    GuiRegSetDword(k_dev, "DefaultSettings.BitsPerPel", COL_BITS(a_col));
    GuiRegSetDword(k_dev, "DefaultSettings.XResolution", r_w[a_res]);
    GuiRegSetDword(k_dev, "DefaultSettings.YResolution", r_h[a_res]);
    return 1;
}

/* "Erweitert...": Grafikkarte und alle Modi, die sie ueber VESA meldet */
static long d_erw(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i;
    char *p;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 128 && !FAPI_FAILED(VioVesa(VESA_MODE, i, &vm)); i++) {
            p = num(tmp, vm.width);
            scpy(p, " x ", 4);
            p = num(p + 3, vm.height);
            scpy(p, ", ", 3);
            p = num(p + 2, vm.bpp);
            scpy(p, " Bit, ", 8);
            p += 6;
            scpy(p, (vm.model & 0x7F) == 4 ? "Palette" : "direkt", 10);
            p += slen(p);
            scpy(p, vm.model & VESA_BANKED ? " (Fenster)" : " (linear)", 12);
            lb_add(h, 11, tmp);
        }
        if (!i)
            lb_add(h, 11, "keine VESA-Modi (nur VGA)");
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
static void anz_erw(HWND h)
{
    struct dlgb d;
    static BYTE et[500];
    DlgBegin(&d, et, sizeof(et), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 200, 150,
             "Erweiterte Eigenschaften");
    DlgItem(&d, 8, 6, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "Grafikkarte:");
    DlgItem(&d, 8, 16, 184, 10, 0xFFFF, SS_LEFT, "STATIC", line + 22);   /* ohne "Standardbildschirm an " */
    DlgItem(&d, 8, 32, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "&Modi der Karte (VESA):");
    DlgItem(&d, 8, 44, 184, 80, 11, WS_BORDER | WS_VSCROLL | WS_TABSTOP, "LISTBOX", "");
    DlgItem(&d, 75, 130, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    GuiDialogBox(et, d.n, h, d_erw, 0);
}

static long d_anz(HWND h, WORD m, WORD wp, DWORD lp)
{
    short v;
    if (m == WM_INITDIALOG) {
        for (v = 0; v < c_n; v++)
            GuiSendMessageStr(GuiGetDlgItem(h, 11), CB_ADDSTRING, 0, col_name[c_idx[v]]);
        sb_init(h, 13, 0, r_n - 1, a_res);
        anz_show(h);
        return 1;
    }
    if (m == WM_HSCROLL) {
        if ((v = sb_move(h, wp, lp, 0, r_n - 1, 1)) >= 0 && v != a_res) {
            a_res = v;
            if (!res_ok(a_res, a_col))          /* Farben hier nicht: die */
                a_col = res_ok(a_res, 3) && a_col == 3 ? 3 :    /* beste  */
                        res_ok(a_res, 2) && a_col >= 2 ? 2 :
                        res_ok(a_res, 1) ? 1 : res_ok(a_res, 2) ? 2 : res_ok(a_res, 3) ? 3 : 0;
            anz_show(h);
        }
        return 1;
    }
    if (m == WM_COMMAND && wp == 11 && HIWORD(lp) == CBN_SELCHANGE) {
        v = (short)GuiSendDlgItemMessage(h, 11, CB_GETCURSEL, 0, 0);
        if (v >= 0 && v < c_n && c_idx[v] != a_col) {
            short k;
            a_col = c_idx[v];
            if (!res_ok(a_res, a_col)) {        /* naechste Aufloesung,   */
                for (k = a_res; k >= 0 && !res_ok(k, a_col); k--)   /* die */
                    ;                           /* es mit diesen Farben gibt */
                if (k < 0)
                    for (k = a_res; k < r_n && !res_ok(k, a_col); k++)
                        ;
                a_res = k < r_n ? k : 0;
            }
            anz_show(h);
        }
        return 1;
    }
    if (m == WM_COMMAND && wp == 16) {          /* Erweitert...           */
        anz_erw(h);
        return 1;
    }
    if (m == WM_COMMAND && wp == 15) {          /* Uebernehmen            */
        anz_apply(h);
        a_res = o_res; a_col = o_col;
        anz_show(h);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK && !anz_apply(h)) {
            a_res = o_res; a_col = o_col;
            anz_show(h);
            return 1;
        }
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static void a_anz(void)
{
    struct dlgb d;
    static BYTE reg;
    char *p;
    res_scan();
    a_res = o_res;
    a_col = o_col;
    if (!reg) {
        GuiRegisterClass("AnzBild", anz_bild, 0, 0, 0, 0);
        GuiRegisterClass("AnzFarb", anz_farb, 0, 0, 0, 0);
        reg = 1;
    }
    /* wie Windows 2000: "Bildschirm: Standardbildschirm an <Karte>" */
    scpy(line, "Standardbildschirm an ", 300);
    p = line + slen(line);
    if (!FAPI_FAILED(VioVesa(VESA_MODE, 0, &vm)) && vm.version) {
        scpy(p, "VESA ", 8);
        p += 5;
        *p++ = (char)('0' + ((vm.version >> 8) & 15));
        *p++ = '.';
        *p++ = (char)('0' + (vm.version & 15));  /* Nebenversion binaer */
        scpy(p, " (", 4);
        p = num(p + 2, vm.mem_kb);
        scpy(p, " KB)", 8);
    } else
        scpy(p, "VGA", 8);
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 224, 224,
             "Anzeige");
    DlgItem(&d, 56, 6, 112, 84, 10, 0, "AnzBild", "");
    DlgItem(&d, 8, 96, 60, 10, 0xFFFF, SS_LEFT, "STATIC", "Bildschirm:");
    DlgItem(&d, 8, 106, 208, 10, 0xFFFF, SS_LEFT, "STATIC", line);
    DlgItem(&d, 6, 122, 104, 58, 0xFFFF, BS_GROUPBOX, "BUTTON", "Farben");
    DlgItem(&d, 12, 136, 92, 48, 11, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            "COMBOBOX", "");
    DlgItem(&d, 12, 158, 92, 10, 12, 0, "AnzFarb", "");
    DlgItem(&d, 114, 122, 104, 58, 0xFFFF, BS_GROUPBOX, "BUTTON", "Bildschirmbereich");
    DlgItem(&d, 120, 136, 92, 10, 13, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 120, 148, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "Weniger");
    DlgItem(&d, 172, 148, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Mehr");
    DlgItem(&d, 118, 164, 96, 10, 14, SS_CENTER, "STATIC", "");
    if (mem_lim)
        DlgItem(&d, 8, 182, 150, 18, 0xFFFF, SS_LEFT, "STATIC",
                "Gr\xF6\xDF" "ere Modi brauchen mehr Arbeitsspeicher.");
    DlgItem(&d, 162, 184, 56, 14, 16, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "&Erweitert...");
    DlgItem(&d, 50, 204, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 106, 204, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Abbrechen");
    DlgItem(&d, 162, 204, 56, 14, 15, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "\xDC" "&bernehmen");
    GuiDialogBox(tpl, d.n, hmain, d_anz, 0);
}

/* ---- Drucker ----------------------------------------------------------- */
/* wie "Drucker" der Systemsteuerung von Windows 3.1, fuer die eingebauten
   Drucker der GUI: Standarddrucker und Anschluss je Drucker */
#define NPRN 3
static const char *const prn_name[NPRN] = { "AT-DOS Laserdrucker", "AT-DOS Farbdrucker",
                                            "AT-DOS PostScript-Drucker" };
#define NPORT 6
static const char *const prn_ports[NPORT] = { "LPT1:", "LPT2:", "LPT3:", "COM1:", "COM2:", "FILE:" };
static char pr_port[NPRN][8];
static short pr_def, pr_spool;

static void pr_text(short i)
{
    scpy(line, prn_name[i], sizeof(line));
    scat(line, " an ");
    scat(line, pr_port[i]);
}
static void pr_showdef(HWND h)
{
    pr_text(pr_def);
    GuiSetDlgItemText(h, 10, line);
}
static void pr_selport(HWND h, short i)
{
    short k;
    for (k = 0; k < NPORT; k++)
        if (upc(pr_port[i][0]) == prn_ports[k][0] && upc(pr_port[i][1]) == prn_ports[k][1] &&
            upc(pr_port[i][2]) == prn_ports[k][2] && pr_port[i][3] == prn_ports[k][3])
            GuiSendDlgItemMessage(h, 12, CB_SETCURSEL, k, 0);
}
static long d_druck(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i, k;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < NPRN; i++) {
            pr_text(i);
            lb_add(h, 11, line);
        }
        for (k = 0; k < NPORT; k++)
            GuiSendMessageStr(GuiGetDlgItem(h, 12), CB_ADDSTRING, 0, prn_ports[k]);
        GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, pr_def, 0);
        pr_selport(h, pr_def);
        pr_showdef(h);
        GuiCheckDlgButton(h, 14, pr_spool);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    i = lb_cur(h, 11);
    if (wp == 11 && HIWORD(lp) == LBN_SELCHANGE && i >= 0) {
        pr_selport(h, i);
        return 1;
    }
    if (wp == 12 && HIWORD(lp) == CBN_SELCHANGE && i >= 0) {
        k = (short)GuiSendDlgItemMessage(h, 12, CB_GETCURSEL, 0, 0);
        if (k >= 0 && k < NPORT) {
            scpy(pr_port[i], prn_ports[k], sizeof(pr_port[i]));
            pr_text(i);
            GuiSendDlgItemMessage(h, 11, LB_DELETESTRING, i, 0);
            GuiSendMessageStr(GuiGetDlgItem(h, 11), LB_INSERTSTRING, i, line);
            GuiSendDlgItemMessage(h, 11, LB_SETCURSEL, i, 0);
            if (i == pr_def)
                pr_showdef(h);
        }
        return 1;
    }
    if ((wp == 13 || (wp == 11 && HIWORD(lp) == LBN_DBLCLK)) && i >= 0) {
        pr_def = i;                             /* Als Standarddrucker    */
        pr_showdef(h);
        return 1;
    }
    if (wp == IDOK || wp == IDCANCEL) {
        if (wp == IDOK)
            pr_spool = GuiIsDlgButtonChecked(h, 14) != 0;
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
static void a_druck(void)
{
    struct dlgb d;
    short i, k;
    GuiGetProfile("WIN.INI", "windows", "device", "AT-DOS Laserdrucker,ATPCL,LPT1:",
                  tmp, sizeof(tmp));
    pr_def = 0;
    for (i = 0; i < NPRN; i++) {
        for (k = 0; prn_name[i][k] && upc(prn_name[i][k]) == upc(tmp[k]); k++)
            ;
        if (!prn_name[i][k] && tmp[k] == ',')
            pr_def = i;
    }
    for (i = 0; i < NPRN; i++) {                /* "ATPCL,LPT1:"          */
        GuiGetProfile("WIN.INI", "devices", prn_name[i], "ATPCL,LPT1:", tmp, sizeof(tmp));
        for (k = 0; tmp[k] && tmp[k] != ','; k++)
            ;
        scpy(pr_port[i], tmp[k] && tmp[k + 1] ? tmp + k + 1 : "LPT1:", sizeof(pr_port[i]));
    }
    GuiGetProfile("WIN.INI", "windows", "Spooler", "yes", tmp, sizeof(tmp));
    pr_spool = upc(tmp[0]) != 'N' && tmp[0] != '0';
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 220, 146,
             "Drucker");
    DlgItem(&d, 8, 6, 204, 10, 0xFFFF, SS_LEFT, "STATIC", "Standarddrucker:");
    DlgItem(&d, 16, 18, 196, 10, 10, SS_LEFT, "STATIC", "");
    DlgItem(&d, 8, 34, 204, 10, 0xFFFF, SS_LEFT, "STATIC", "&Installierte Drucker:");
    DlgItem(&d, 8, 46, 204, 30, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 8, 82, 44, 10, 0xFFFF, SS_LEFT, "STATIC", "A&nschluss:");
    DlgItem(&d, 54, 80, 60, 60, 12, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            "COMBOBOX", "");
    DlgItem(&d, 124, 79, 88, 14, 13, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Als &Standarddrucker");
    DlgItem(&d, 8, 100, 204, 12, 14, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "&Druck-Manager verwenden (Spooler)");
    okcancel(&d, 124, 220);
    if (GuiDialogBox(tpl, d.n, hmain, d_druck, 0) != IDOK)
        return;
    for (i = 0; i < NPRN; i++) {
        scpy(line, "ATPCL,", sizeof(line));
        scat(line, pr_port[i]);
        GuiWriteProfile("WIN.INI", "devices", prn_name[i], line);
        scat(line, ",15,45");
        GuiWriteProfile("WIN.INI", "PrinterPorts", prn_name[i], line);
    }
    scpy(line, prn_name[pr_def], sizeof(line));
    scat(line, ",ATPCL,");
    scat(line, pr_port[pr_def]);
    GuiWriteProfile("WIN.INI", "windows", "device", line);
    GuiWriteProfile("WIN.INI", "windows", "Spooler", pr_spool ? "yes" : "no");
}

static void open_app(short i)
{
    switch (i) {
    case 0: a_farben(); break;
    case 1: a_anz(); break;
    case 2: a_maus(); break;
    case 3: a_tast(); break;
    case 4: a_zeit(); break;
    case 5: a_land(); break;
    case 6: a_klang(); break;
    case 7: a_schr(); break;
    case 8: a_druck(); break;
    }
}

static void cell(short i, RECT *r)
{
    r->left = (i % COLS) * CW;
    r->top = (i / COLS) * CH;
    r->right = r->left + CW;
    r->bottom = r->top + CH;
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    RECT r, t;
    short i;
    GuiGetClientRect(h, &r);
    GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < NAPP; i++) {
        cell(i, &r);
        if (ico[i])
            GuiDrawIcon(dc, r.left + (CW - 32) / 2, r.top + 6, ico[i]);
        t = r;
        t.top += 42;
        t.bottom = t.top + 16;
        if (i == sel) {
            short w = (short)LOWORD(GuiGetTextExtent(dc, app_name[i], -1)) + 4;
            RECT q = t;
            q.left = t.left + (CW - w) / 2;
            q.right = q.left + w;
            GuiFillRect(dc, &q, GuiGetStockObject(BLACK_BRUSH));
            GuiSetTextColor(dc, 0xFFFFFFUL);
        } else
            GuiSetTextColor(dc, 0x000000UL);
        GuiDrawTextB(dc, app_name[i], -1, &t, DT_CENTER | DT_SINGLELINE);
    }
    GuiEndPaint(h, &ps);
}

static void select(HWND h, short i)
{
    RECT r;
    if (i < 0 || i >= NAPP || i == sel)
        return;
    cell(sel, &r);
    GuiInvalidateRect(h, &r, 0);
    sel = i;
    cell(sel, &r);
    GuiInvalidateRect(h, &r, 0);
}

static short hit(short x, short y)
{
    short i = (y / CH) * COLS + x / CW;
    return x >= 0 && x < COLS * CW && i < NAPP ? i : -1;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    switch (m) {
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
        select(h, hit((short)LOWORD(lp), (short)HIWORD(lp)));
        return 0;
    case WM_LBUTTONDBLCLK:
        if ((i = hit((short)LOWORD(lp), (short)HIWORD(lp))) >= 0) {
            select(h, i);
            open_app(i);
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_LEFT) select(h, sel - 1);
        else if (wp == VK_RIGHT) select(h, sel + 1);
        else if (wp == VK_UP) select(h, sel - COLS);
        else if (wp == VK_DOWN) select(h, sel + COLS);
        else if (wp == VK_RETURN) open_app(sel);
        return 0;
    case WM_COMMAND:
        if (wp >= ID_ITEM && wp < ID_ITEM + NAPP) {
            select(h, wp - ID_ITEM);
            open_app(wp - ID_ITEM);
        } else if (wp == ID_ENDE)
            GuiDestroyWindow(h);
        else if (wp == ID_INFO)
            GuiMessageBox(h, "Systemsteuerung f\xFCr AT-DOS\n\nEinstellungen der "
                          "Oberfl\xE4" "che und des Systems.", "Info", MB_OK);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2;
    RECT w, c;
    short i;
    if (!GuiInit("CONTROL")) {
        puts("CONTROL l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    ctry_init();
    GuiGetWindowsDirectory(windir, sizeof(windir) - 16);
    for (i = 0; i < NAPP; i++) {
        scpy(line, windir, sizeof(line));
        scat(line, "\\CONTROL.EXE");          /* Symbole im Programm:  */
        ico[i] = GuiExtractIcon(line, i + 1);   /* 0 CONTROL, 1.. Bereiche */
        if (ico[i] <= 1)                        /* (build.sh icons_of)   */
            ico[i] = GuiExtractIcon("CONTROL.EXE", i + 1);
        if (ico[i] <= 1)
            ico[i] = GuiLoadIcon(IDI_APPLICATION);
    }
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    for (i = 0; i < NAPP; i++) {
        scpy(line, app_name[i], sizeof(line));
        scat(line, "...");
        GuiAppendMenu(m1, 0, ID_ITEM + i, line);
    }
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, 0, ID_ENDE, "&Beenden");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Einstellungen");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, 0, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    GuiRegisterClass("Systemsteuerung", mainproc, CS_DBLCLKS, 0, 0, 0);
    hmain = GuiCreateWindow(0, "Systemsteuerung", "Systemsteuerung",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            120, 60, COLS * CW + 8, ROWS * CH + 50, 0, mb, 0);
    GuiGetWindowRect(hmain, &w);
    GuiGetClientRect(hmain, &c);
    GuiSetWindowPos(hmain, 0, 0, 0, (w.right - w.left) - c.right + COLS * CW,
                    (w.bottom - w.top) - c.bottom + ROWS * CH, SWP_NOMOVE | SWP_NOZORDER);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}
