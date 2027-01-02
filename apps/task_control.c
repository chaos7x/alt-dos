/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CONTROL - Systemsteuerung der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf, FX-Prozess. Fenster mit Symbolen wie die Gruppen der
 * Shell; Doppelklick oder Eingabe oeffnet den Bereich:
 *   Farben        Schemata, einzelne Farben -> SetSysColors + WIN.INI [colors]
 *   Anzeige       Aufloesung/Farben -> ChangeDisplay + SYSTEM.INI [display]
 *   Maus          Geschwindigkeit, Doppelklick, Tasten -> WIN.INI [windows]
 *   Tastatur      Wiederholrate/-verzoegerung -> FAPI KbdRate + WIN.INI
 *   Datum/Uhrzeit DosSetDateTime (Format des Landes)
 *   Laendereinst. WIN.INI [intl], COUNTRY= in der CONFIG.SYS
 *   Desktop       Muster, Hintergrundbild, Bildschirmschoner, Blinkrate
 *   Anschluesse   COM1-COM4 -> WIN.INI [ports] + DosComCtl
 *   Desktop, Schriftarten, Cursor  eigenes Programm CTLDESK.EXE (seit 6.8)
 *   Konsole, Dienste  in CTLSYS.EXE, Geraete ruft DEVMGR.EXE (seit 6.8)
 *   MIDI-Mapper  eigenes Programm CTLMIDI.EXE (seit 6.8)
 *   Codecs       eigenes Programm CTLCODEC.EXE (seit 6.9, nur ab 386)
 *   Klangbank    (Knopf unter Klang) eigenes Programm CTLAWE.EXE (seit 6.8)
 *   System, Netzwerk  eigenes Programm CTLSYS.EXE (apps/task_ctlsys.c)
 *   fremde Module .CPL-Dateien in \DOS\SYSTEM (ctl_cpl.c, CPLRUN.EXE)
 *   Klang         Lautstaerke (AudMixer, MIXER.INI), Warnton -> WIN.INI
 *   Schriftarten  TrueType-Schriften in \DOS\FONTS, Core Fonts laden
 *   Drucker       Standarddrucker, Anschluss je Drucker -> WIN.INI [windows]
 *                 device=, [devices], [PrinterPorts] (eingebaute Drucker
 *                 von GUI.EXE, Treiber ATPCL, gui/print.c)
 * Die Schluessel in WIN.INI sind die von Windows 3.1 (MAIN.CPL liest und
 * schreibt dieselben); GUI.EXE uebernimmt sie beim Start.
 */
#include "fapi.h"
#include "atgui.h"
#include "mixini.h"
#include "../include/athelp.h"
#include "country.h"
#include "../include/drv.h"

#ifdef FAPI32                           /* 7.x: was es dort schon gibt    */
#define NAPP    16
#elif defined(CPU386)
#define NAPP    19
#else
#define NAPP    17                      /* ohne Geraete-Manager und Codecs */
#endif
#define CW      112                     /* Zelle eines Symbols            */
#define CH      64
#define NALL    (NAPP + ncx)            /* eigene + fremde (.CPL)         */
#define ROWS    ((NALL + cols - 1) / cols)
#define SH      22                      /* Statuszeile                    */
#define ID_ITEM 100                     /* Menue: 100 + Bereich           */
#define ID_ENDE 200
#define ID_INFO 201

static HWND hmain;
static HMENU mset;                       /* Menue Einstellungen            */
static HICON ico[NAPP];
static short sel, cols = 4;              /* Symbole je Zeile, 5 ab 17      */
static char windir[80], line[300], tmp[300];
static BYTE tpl[2200];

#ifdef FAPI32
static const char *const app_name[NAPP] = {
    "Farben", "Maus", "Tastatur", "Datum/Uhrzeit", "L\xE4ndereinst.", "Schriftarten",
    "Desktop", "Anschl\xFCsse", "Drucker", "Klang",
    "Netzwerk", "Konsole", "Dienste\0", "Ger\xE4te", "MIDI-Mapper", "Codecs" };
static const char *const app_info[NAPP] = {
    "\xC4ndert die Farben, speichert eigene Schemata.",
    "Stellt Geschwindigkeit und Tasten der Maus ein.",
    "Stellt die Tastenwiederholung ein.",
    "Stellt Datum und Uhrzeit des Rechners.",
    "L\xE4ndereinstellungen: Datum, Zeit, Zahlen, W\xE4hrung.",
    "Zeigt, l\xE4" "dt und entfernt Schriftarten.",
    "Hintergrundbild, Muster, Bildschirmschoner.",
    "Stellt die seriellen Anschl\xFCsse ein.",
    "W\xE4hlt Standarddrucker, Anschluss und Papier.",
    "Kl\xE4nge f\xFCr Ereignisse und Lautst\xE4rke.",
    "IP-Adresse, DNS, Rechnername.",
    "Farben und Cursor der Befehlszeile.",
    "Startet und beendet Hintergrundprogramme.",
    "Zeigt Ger\xE4te und ihre Treiber.",
    "Verteilt MIDI-Kan\xE4le auf Ger\xE4te und Kl\xE4nge.",
    "Zeigt und \xE4ndert die Dekoder f\xFCr Ton und Film." };
#else
static const char *const app_name[NAPP] = {
    "Farben", "Anzeige", "Maus\0", "Tastatur", "Datum/Uhrzeit",
    "L\xE4ndereinst.", "Klang", "Schriftarten", "Drucker", "Desktop", "Anschl\xFCsse",
    "System", "Netzwerk", "Cursor", "Konsole", "Dienste\0",
#ifdef CPU386
    "Ger\xE4te",
#endif
    "MIDI-Mapper",
#ifdef CPU386
    "Codecs",
#endif
};
/* Erklaerung in der Statuszeile */
static const char *const app_info[NAPP] = {
    "\xC4ndert die Farben, speichert eigene Schemata.",
    "Stellt Aufl\xF6sung und Farben des Bildschirms ein.",
    "Stellt Geschwindigkeit und Tasten der Maus ein.",
    "Stellt die Tastenwiederholung ein.",
    "Stellt Datum und Uhrzeit des Rechners.",
    "L\xE4ndereinstellungen: Datum, Zeit, Zahlen, W\xE4hrung.",
    "Kl\xE4nge f\xFCr Ereignisse und Lautst\xE4rke.",
    "Zeigt, l\xE4" "dt und entfernt Schriftarten.",
    "W\xE4hlt Standarddrucker und Druckeranschluss.",
    "Hintergrundbild, Muster, Bildschirmschoner.",
    "Stellt die seriellen Anschl\xFCsse ein.",
#ifdef CPU386
    "Auslagerungsdatei, Platten-Cache, Sprache.",
#else
    "Auslagerungsdatei, Platten-Cache.",
#endif
    "IP-Adresse, DNS, Rechnername, Firewall.",
    "W\xE4hlt Schema und Bilder der Mauszeiger.",
    "Farben, Zeilen und Cursor der Befehlszeile.",
    "Startet und beendet Hintergrundprogramme.",
#ifdef CPU386
    "Zeigt Ger\xE4te und ihre Treiber.",
#endif
    "Verteilt MIDI-Kan\xE4le auf Ger\xE4te und Kl\xE4nge.",
#ifdef CPU386
    "Zeigt, was MP3 und andere Tonformate liest.",
#endif
};
#endif

#include "ctl_util.c"                   /* Hilfen, auch fuer CTLSYS.EXE   */
#include "ctl_cfg.c"                    /* CONFIG.SYS aendern             */

static const DWORD vga16[16] = {
    0x000000UL, 0x000080UL, 0x008000UL, 0x008080UL, 0x800000UL, 0x800080UL,
    0x808000UL, 0xC0C0C0UL, 0x808080UL, 0x0000FFUL, 0x00FF00UL, 0x00FFFFUL,
    0xFF0000UL, 0xFF00FFUL, 0xFFFF00UL, 0xFFFFFFUL };
/* ---- Farben ------------------------------------------------------------ */
/* Schemata in der Reihenfolge der COLOR_-Nummern (COLORREF 00BBGGRR) */
#define NSCH 7
static const char *const sch_name[NSCH] = {
#ifdef FAPI32                           /* das des Aussehens (look.h)     */
    "Vorgabe",
#else
    "AT-DOS (Vorgabe)",
#endif
    "Redmond", "Ozean", "Petrol", "W\xFCste", "Graustufen",
    "Hoher Kontrast" };
static const DWORD sch[NSCH][21] = {
    { 0xC0C0C0UL, 0xA56E3AUL, 0x800000UL, 0xFFFFFFUL, 0xFFFFFFUL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0xC0C0C0UL,
      0xC0C0C0UL, 0x800000UL, 0xFFFFFFUL, 0xC0C0C0UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0x000000UL, 0xFFFFFFUL },
    /* "Redmond": Farbwerte des Standardschemas von Windows 2000 (Desktop 58 110 165) */
    { 0xC8D0D4UL, 0xA56E3AUL, 0x6A240AUL, 0x808080UL, 0xC8D0D4UL, 0xFFFFFFUL,
      0x000000UL, 0x000000UL, 0x000000UL, 0xFFFFFFUL, 0xC8D0D4UL, 0xC8D0D4UL,
      0x808080UL, 0x6A240AUL, 0xFFFFFFUL, 0xC8D0D4UL, 0x808080UL, 0x808080UL,
      0x000000UL, 0xC8D0D4UL, 0xFFFFFFUL },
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
#ifdef FAPI32
#define SCH(k, i) ((k) ? sch[k][i] : GuiGetLookColor(i))
#else
#define SCH(k, i) sch[k][i]
#endif
static const char *const col_key[21] = {
    "Scrollbar", "Background", "ActiveTitle", "InactiveTitle", "Menu", "Window",
    "WindowFrame", "MenuText", "WindowText", "TitleText", "ActiveBorder",
    "InactiveBorder", "AppWorkspace", "Hilight", "HilightText", "ButtonFace",
    "ButtonShadow", "GrayText", "ButtonText", "InactiveTitleText", "ButtonHilight" };
static short cur_sch;

/* ---- Maus -------------------------------------------------------------- */
static short m_dbl, m_swap, m_spd;
/* sieben Stufen -> Schwelle 1, Schwelle 2, MouseSpeed (SPI_SETMOUSE) */
static const short m_tab[7][3] = {
    { 0, 0, 0 }, { 10, 0, 1 }, { 7, 0, 1 }, { 4, 0, 1 }, { 4, 12, 2 }, { 4, 9, 2 }, { 4, 6, 2 } };

static long d_maus(HWND h, WORD m, WORD wp, DWORD lp)
{
    short v;
    if (m == WM_INITDIALOG) {
        sb_init(h, 11, 1, 20, m_dbl);
        sb_init(h, 13, 0, 6, m_spd);
        GuiCheckDlgButton(h, 12, m_swap);
        return 1;
    }
    if (m == WM_HSCROLL) {
        if (HIWORD(lp) == GuiGetDlgItem(h, 13)) {
            if ((v = sb_move(h, wp, lp, 0, 6, 2)) >= 0 && v != m_spd) {
                m_spd = v;                      /* gleich probieren       */
                GuiSysParam(SPI_SETMOUSE, 0, m_tab[v], 6, 0);
            }
        } else if ((v = sb_move(h, wp, lp, 1, 20, 4)) >= 0)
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
    short osw, ospd, i;
    static short old[3];
    if (ms < 100) ms = 100;
    if (ms > 2000) ms = 2000;
    m_dbl = 21 - ms / 100;                      /* 1 langsam .. 20 schnell */
    osw = m_swap = GuiSwapMouseButton(0);
    GuiSwapMouseButton(osw);
    old[0] = GuiGetProfileInt("WIN.INI", "windows", "MouseThreshold1", 5);
    old[1] = GuiGetProfileInt("WIN.INI", "windows", "MouseThreshold2", 10);
    old[2] = GuiGetProfileInt("WIN.INI", "windows", "MouseSpeed", 0);
    for (m_spd = 0, i = 1; i < 7; i++)          /* naechste Stufe         */
        if (m_tab[i][2] <= old[2] && (m_tab[i][2] < old[2] ||
            (old[2] == 1 ? old[0] <= m_tab[i][0] : old[1] <= m_tab[i][1])))
            m_spd = i;
    ospd = m_spd;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 60, 40, 200, 134,
             "Maus\0");
    DlgItem(&d, 8, 6, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "&Doppelklickgeschwindigkeit:");
    DlgItem(&d, 8, 30, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "Langsam");
    DlgItem(&d, 152, 30, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Schnell");
    DlgItem(&d, 8, 18, 184, 10, 11, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 46, 184, 10, 0xFFFF, SS_LEFT, "STATIC", "&Zeigergeschwindigkeit:");
    DlgItem(&d, 8, 58, 184, 10, 13, SBS_HORZ | WS_TABSTOP, "SCROLLBAR", "");
    DlgItem(&d, 8, 70, 40, 10, 0xFFFF, SS_LEFT, "STATIC", "Langsam");
    DlgItem(&d, 152, 70, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Schnell");
    DlgItem(&d, 8, 90, 184, 12, 12, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "Linke und rechte &Taste vertauschen");
    okcancel(&d, 112, 200);
    if (GuiDialogBox(tpl, d.n, hmain, d_maus, 0) != IDOK) {
        if (m_spd != ospd)
            GuiSysParam(SPI_SETMOUSE, 0, old, 6, 0);
        return;
    }
    if (m_spd != ospd)
        GuiSysParam(SPI_SETMOUSE, 0, m_tab[m_spd], 6, 1);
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
    DlgItem(&d, 152, 30, 40, 10, 0xFFFF, SS_RIGHT, "STATIC", "Kurz\0");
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
    static unsigned short dt[2];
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
    "Niederlande", "Belgien", "Frankreich", "Spanien", "Ungarn\0", "Italien",
    "Schweiz\0\0\0\0", "Tschechoslowakei", "\xD6sterreich", "Gro\xDF" "britannien",
    "D\xE4nemark", "Schweden", "Norwegen", "Polen\0", "Deutschland", "Brasilien",
    "Australien", "T\xFCrkei", "Portugal", "Finnland", "Tschechien", "Slowakei" };
static short l_sel;

/* COUNTRY=nnn in der CONFIG.SYS ersetzen oder anhaengen -> 0 = geht nicht,
   1 = geschrieben, 2 = steht schon dort (ohne COUNTRY= gilt 49) */
static short cfg_country(WORD code)
{
    static char nl[24];
    WORD s, e, v, c;
    scpy(nl, "COUNTRY=", sizeof(nl));
    if (code < 100) scat(nl, "0");
    if (code < 10) scat(nl, "0");
    num(nl + slen(nl), code);
    if (!cfg_load())
        return 0;
    c = 49;
    if ((v = cfg_find("COUNTRY", &s, &e)) != 0) {
        while (v < e && CFGB[v] == ' ')
            v++;
        for (c = 0; v < e && CFGB[v] >= '0' && CFGB[v] <= '9'; v++)
            c = c * 10 + (CFGB[v] - '0');
    }
    if (c == code) {
        cfg_free();
        return 2;
    }
    cfg_put("COUNTRY", nl);
    return cfg_save() == CFG_OK;
}

static void run_app(const char *cmd);

/* 3D-Kante: hell oben/links, dunkel unten/rechts */
static void edge3(HDC dc, short l, short t, short r, short b, DWORD hi, DWORD lo)
{
    fill(dc, l, t, r, t + 1, hi);
    fill(dc, l, t, l + 1, b, hi);
    fill(dc, l, b - 1, r, b, lo);
    fill(dc, r - 1, t, r, b, lo);
}

#ifdef FAPI32
#include "sounds.h"                     /* Vorgaben fuer [sounds]         */
#endif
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
static BYTE mix_new[MIX_N];              /* bewegte Regler -> MIXER.INI    */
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
        i = slen(line);
        if (i && line[i - 1] == '\\')
            line[i - 1] = 0;                    /* "C:\" im Stamm         */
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
    static char o[122];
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
        } else if (line[1] == '.' && line[2] == '.' && line[3] == ']') {
            for (i = l = 0; k_dir[i]; i++)
                if (k_dir[i] == '\\')
                    l = i;
            k_dir[l < 3 ? 3 : l] = 0;           /* "C:\" bleibt           */
        } else {
            line[slen(line) - 1] = 0;
            GuiAnsiToOem(line + 1, o);          /* k_dir ist OEM           */
            l = slen(k_dir);
            if (l + slen(o) + 1 < (short)sizeof(k_dir)) {
                if (k_dir[l - 1] != '\\')
                    scat(k_dir, "\\");
                scat(k_dir, o);
            }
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
#ifndef FAPI32                          /* 7.x: noch keine Wellentabelle  */
        i = AudCaps();
        GuiEnableWindow(GuiGetDlgItem(h, 25), !FAPI_FAILED((WORD)i) && (i & AUDCAP_AWE));
#endif
        return 1;
    }
    if (m == WM_HSCROLL) {
        HWND c = HIWORD(lp);
        for (i = 0; i < 3 && c != GuiGetDlgItem(h, 11 + i); i++)
            ;
        if (i < 3 && (v = sb_move(h, wp, lp, 0, 100, 10)) >= 0)
            AudMixer(mix_ch[i], mix_new[mix_ch[i]] = (unsigned char)v);  /* gleich hoeren */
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
    if (wp == 25) {                             /* Klangbank der AWE32/64 */
        run_app("CTLAWE.EXE");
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
#ifdef FAPI32                           /* was fehlt, gilt als Vorgabe    */
    for (o = 0; o < NSNDDEF && k_n < K_NEV; o++) {
        for (i = 0; i < k_n && !k_ieq(k_key[i], snd_def[o].key); i++)
            ;
        if (i < k_n)
            continue;
        scpy(k_key[k_n], snd_def[o].key, sizeof(k_key[0]));
        scpy(k_file[k_n], snd_def[o].file, sizeof(k_file[0]));
        scpy(k_desc[k_n++], snd_def[o].desc, sizeof(k_desc[0]));
    }
#endif
}

static void a_klang(void)
{
    struct dlgb d;
    static char info[64];
    short i;
    for (i = 0; i < MIX_N; i++)
        mix_new[i] = MIX_NONE;
    for (i = 0; i < 3; i++)
        mix_old[i] = AudMixer(mix_ch[i], 0xFFFF);
    GuiGetProfile("WIN.INI", "windows", "Beep", "yes", tmp, sizeof(tmp));
    beep = upc(tmp[0]) != 'N' && tmp[0] != '0';
    k_card = !FAPI_FAILED(AudInfo(info));
    if (!k_card)
#ifdef FAPI32
        scpy(info, "Keine Soundkarte gefunden", sizeof(info));
#else
        scpy(info, "Keine Soundkarte (siehe SETUP /HW)", sizeof(info));
#endif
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
#ifndef FAPI32
    DlgItem(&d, 150, 126, 60, 14, 25, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Klangbank...");
#endif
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
    for (i = 0; i < MIX_N && mix_new[i] == MIX_NONE; i++)
        ;
    if (i < MIX_N)                              /* nur was bewegt wurde   */
        mix_save(mix_new);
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

#include "ctl_win.c"                     /* Farben, Land, Anschluesse */
#ifndef FAPI32                          /* noch keine Modi                */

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
    DlgItem(&d, 46, 42, 50, 14, IDYES, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "&Ja\0");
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

/* Name der Karte vom geladenen Grafiktreiber nach p -> Laenge, 0 = keiner */
static short card_drv(char *p)
{
#ifdef DRVL_DDI
    static struct fapi_drvinfo di;
    static struct drv_info dd;
    WORD i;
    for (i = 0; !DosDrvInfo(i, &di); i++)
        if (di.kind == 1 && !DosDrvDdi(i, &dd) && dd.cls == DRVC_DISPLAY && dd.desc[0]) {
            scpy(p, dd.desc, sizeof(dd.desc));
            return slen(p);
        }
#endif
    return 0;
}

static void a_anz(void)
{
    struct dlgb d;
    static BYTE reg;
    short k;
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
    k = card_drv(p);                            /* geladener Treiber      */
    if (!FAPI_FAILED(VioVesa(VESA_MODE, 0, &vm)) && vm.version) {
        if (!k) {
            scpy(p, "VESA ", 8);
            p += 5;
            *p++ = (char)('0' + ((vm.version >> 8) & 15));
            *p++ = '.';
            *p++ = (char)('0' + (vm.version & 15));  /* Nebenversion binaer */
        } else
            p += k;
        scpy(p, " (", 4);
        p = num(p + 2, vm.mem_kb);
        scpy(p, " KB)", 8);
    } else if (!k)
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

#endif
/* ---- Drucker ----------------------------------------------------------- */
/* wie "Drucker" der Systemsteuerung von Windows 3.1, fuer die eingebauten
   Drucker der GUI: Standarddrucker und Anschluss je Drucker */
#ifdef FAPI32                           /* die Liste kommt aus den Modulen */
#include "../kernel7/print/prn.h"
#define NPRN        ((short)prn_ndev)
#define prn_name(i) prn_devs[i].name
#define MAXPRN 16
#else
#define NPRN 7
#define MAXPRN NPRN
#define prn_name(i) prn_nm[i]
static const char *const prn_nm[NPRN] = { "AT-DOS Laserdrucker", "AT-DOS Farbdrucker",
                                            "AT-DOS PostScript-Drucker",
                                            "AT-DOS Epson 24 Nadeln", "AT-DOS Epson 9 Nadeln",
                                            "AT-DOS IBM 24 Nadeln", "AT-DOS IBM 9 Nadeln" };
#endif
#define NPORT 6
static const char *const prn_ports[NPORT] = { "LPT1:", "LPT2:", "LPT3:", "COM1:", "COM2:", "FILE:" };
static char pr_port[MAXPRN][8];
static short pr_def, pr_spool;

static void pr_text(short i)
{
    scpy(line, prn_name(i), sizeof(line));
    scat(line, " an ");
    scat(line, pr_port[i]);
}
static void pr_showdef(HWND h)
{
    pr_text(pr_def);
    GuiSetDlgItemText(h, 10, line);
}
#ifdef FAPI32
static void pr_where(HWND h, short k);
#endif
static void pr_selport(HWND h, short i)
{
    short k;
    for (k = 0; k < NPORT; k++)
        if (upc(pr_port[i][0]) == prn_ports[k][0] && upc(pr_port[i][1]) == prn_ports[k][1] &&
            upc(pr_port[i][2]) == prn_ports[k][2] && pr_port[i][3] == prn_ports[k][3])
            GuiSendDlgItemMessage(h, 12, CB_SETCURSEL, k, 0);
#ifdef FAPI32
    pr_where(h, (short)GuiSendDlgItemMessage(h, 12, CB_GETCURSEL, 0, 0));
#endif
}
#ifdef FAPI32
/* was an dem Anschluss haengt: Parallelanschluss, Drucker an USB oder im Netz */
static void pr_where(HWND h, short k)
{
    static struct fapi_ufsreg r;
    struct fapi_devinfo d;
    short n = 0;
    unsigned i;
    line[0] = 0;
    if (k >= 0 && k < 3) {
        if (!DosUfs(UFS_INFO, UFS_LPT + k, (unsigned)&r))
            scpy(line, r.name, sizeof(line));
        for (i = 0; !line[0] && !DosDevInfo(i, &d); i++) {
            if (d.cls != DEVC_PARALLEL)
                continue;
            if (d.bus == DEVB_USB) {
                if (d.unit[3] == '1' + k)
                    scpy(line, d.name[0] ? d.name : "USB-Drucker", sizeof(line));
            } else if (n++ == k)
                scpy(line, "Parallelanschluss", sizeof(line));
        }
        if (!line[0])
            scpy(line, "nicht vorhanden", sizeof(line));
    }
    GuiSetDlgItemText(h, 15, line);
}
/* Papier, Lage, Aufloesung: [Name,LPT1] in WIN.INI, wie in der 6.x der Dialog des
   Treibers */
static struct prn_set pr_s;
static long d_einr(HWND h, WORD m, WORD wp, DWORD lp)
{
    unsigned i, id;
    char *p;
    if (m == WM_INITDIALOG) {
        for (i = 0; (p = (char *)prn_paper(pr_s.d, i, &id)) != 0; i++) {
            GuiSendMessageStr(GuiGetDlgItem(h, 20), CB_ADDSTRING, 0, p);
            if (id == pr_s.paper)
                GuiSendDlgItemMessage(h, 20, CB_SETCURSEL, i, 0);
        }
        for (i = 0; pr_s.d->res[i]; i++) {
            num(line, pr_s.d->res[i]);
            scat(line, " Punkte je Zoll");
            GuiSendMessageStr(GuiGetDlgItem(h, 21), CB_ADDSTRING, 0, line);
            if (pr_s.d->res[i] == pr_s.dpi)
                GuiSendDlgItemMessage(h, 21, CB_SETCURSEL, i, 0);
        }
        GuiCheckDlgButton(h, 21 + pr_s.orient, 1);
        GuiCheckDlgButton(h, 24, pr_s.color);
        GuiEnableWindow(GuiGetDlgItem(h, 24), (pr_s.d->caps & PDC_COLOROPT) != 0);
        return 1;
    }
    (void)lp;
    if (m != WM_COMMAND || (wp != IDOK && wp != IDCANCEL))
        return 0;
    if (wp == IDOK) {
        prn_paper(pr_s.d, (unsigned)GuiSendDlgItemMessage(h, 20, CB_GETCURSEL, 0, 0), &pr_s.paper);
        pr_s.dpi = pr_s.d->res[GuiSendDlgItemMessage(h, 21, CB_GETCURSEL, 0, 0)];
        pr_s.orient = GuiIsDlgButtonChecked(h, 23) ? 2 : 1;
        pr_s.color = GuiIsDlgButtonChecked(h, 24) != 0;
        prn_geom(&pr_s);
        prn_save(&pr_s);
    }
    GuiEndDialog(h, wp);
    return 1;
}
static void a_einr(HWND h, short i)
{
    static BYTE t[900];                 /* tpl gehoert dem Dialog davor   */
    struct dlgb d;
    prn_load(&pr_s, prn_name(i));
    scpy(pr_s.port, pr_port[i], sizeof(pr_s.port));
    prn_opts(&pr_s);
    DlgBegin(&d, t, sizeof(t), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 190, 118, prn_name(i));
    DlgItem(&d, 8, 10, 50, 10, 0xFFFF, SS_LEFT, "STATIC", "&Papier:");
    DlgItem(&d, 60, 8, 122, 60, 20, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 8, 28, 50, 10, 0xFFFF, SS_LEFT, "STATIC", "&Aufl\xF6sung:");
    DlgItem(&d, 60, 26, 122, 60, 21, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    DlgItem(&d, 8, 46, 50, 10, 0xFFFF, SS_LEFT, "STATIC", "Lage:");
    DlgItem(&d, 60, 45, 60, 12, 22, BS_AUTORADIOBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "&Hochformat");
    DlgItem(&d, 122, 45, 60, 12, 23, BS_AUTORADIOBUTTON, "BUTTON", "&Querformat");
    DlgItem(&d, 60, 64, 100, 12, 24, BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, "BUTTON", "&Farbig drucken");
    okcancel(&d, 94, 190);
    GuiDialogBox(t, d.n, h, d_einr, 0);
}
#endif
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
#ifndef FAPI32
        GuiCheckDlgButton(h, 14, pr_spool);
#endif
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
#ifdef FAPI32
            pr_where(h, k);
#endif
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
#ifdef FAPI32
    if (wp == 14 && i >= 0) {
        a_einr(h, i);
        return 1;
    }
#endif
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
        for (k = 0; prn_name(i)[k] && upc(prn_name(i)[k]) == upc(tmp[k]); k++)
            ;
        if (!prn_name(i)[k] && tmp[k] == ',')
            pr_def = i;
    }
    for (i = 0; i < NPRN; i++) {                /* "ATPCL,LPT1:"          */
        GuiGetProfile("WIN.INI", "devices", prn_name(i), "ATPCL,LPT1:", tmp, sizeof(tmp));
        for (k = 0; tmp[k] && tmp[k] != ','; k++)
            ;
        scpy(pr_port[i], tmp[k] && tmp[k + 1] ? tmp + k + 1 : "LPT1:", sizeof(pr_port[i]));
        for (k = 0; pr_port[i][k] && pr_port[i][k] != ','; k++)
            ;
        pr_port[i][k] = 0;                      /* nur der erste Anschluss */
    }
    GuiGetProfile("WIN.INI", "windows", "Spooler", "yes", tmp, sizeof(tmp));
    pr_spool = upc(tmp[0]) != 'N' && tmp[0] != '0';
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, -1, -1, 220, 172,
             "Drucker");
    DlgItem(&d, 8, 6, 204, 10, 0xFFFF, SS_LEFT, "STATIC", "Standarddrucker:");
    DlgItem(&d, 16, 18, 196, 10, 10, SS_LEFT, "STATIC", "");
    DlgItem(&d, 8, 34, 204, 10, 0xFFFF, SS_LEFT, "STATIC", "&Installierte Drucker:");
    DlgItem(&d, 8, 46, 204, 56, 11, LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
            "LISTBOX", "");
    DlgItem(&d, 8, 108, 44, 10, 0xFFFF, SS_LEFT, "STATIC", "A&nschluss:");
    DlgItem(&d, 54, 106, 60, 60, 12, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            "COMBOBOX", "");
    DlgItem(&d, 124, 105, 88, 14, 13, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Als &Standarddrucker");
#ifdef FAPI32                           /* die 7.x druckt immer nebenher  */
    DlgItem(&d, 124, 123, 88, 14, 14, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Einrichten...");
    DlgItem(&d, 8, 126, 112, 18, 15, SS_LEFT | SS_NOPREFIX, "STATIC", "");
#else
    DlgItem(&d, 8, 126, 204, 12, 14, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON",
            "&Druck-Manager verwenden (Spooler)");
#endif
    okcancel(&d, 150, 220);
    if (GuiDialogBox(tpl, d.n, hmain, d_druck, 0) != IDOK)
        return;
    for (i = 0; i < NPRN; i++) {
        scpy(line, "ATPCL,", sizeof(line));
        scat(line, pr_port[i]);
        GuiWriteProfile("WIN.INI", "devices", prn_name(i), line);
        scat(line, ",15,45");
        GuiWriteProfile("WIN.INI", "PrinterPorts", prn_name(i), line);
    }
    scpy(line, prn_name(pr_def), sizeof(line));
    scat(line, ",ATPCL,");
    scat(line, pr_port[pr_def]);
    GuiWriteProfile("WIN.INI", "windows", "device", line);
#ifndef FAPI32
    GuiWriteProfile("WIN.INI", "windows", "Spooler", pr_spool ? "yes" : "no");
#endif
}

/* ---- Hauptfenster ------------------------------------------------------- */
static void run_app(const char *cmd)            /* Bereich als eigenes Programm */
{
#ifdef FAPI32                                   /* meldet sich selbst     */
    GuiWinExec(cmd, SW_SHOWNORMAL);
#else
    if (GuiWinExec(cmd, SW_SHOWNORMAL) < 32)
        GuiMessageBox(hmain, "Das Programm f\xFCr diesen Bereich fehlt (Setup-Disk. 6 bis 8).",
                      "Systemsteuerung", MB_OK | MB_ICONEXCLAMATION);
#endif
}

#ifdef FAPI32                           /* fremde Module sind 16-Bit-DLLs */
#define ncx 0
static const struct { char name[2], info[2]; HICON ico; } cx[1];
#define cpl_scan(h) ((void)(h))
static void open_app(short i)
{
    static void (*const f[NAPP])(void) = { a_farben, a_maus, a_tast, a_zeit, a_land, 0, 0,
                                           a_port, a_druck, a_klang };
    if (f[i])
        f[i]();
    else
        run_app(i == 5 ? "CTLDESK.EXE SCHRIFTEN" : i == 6 ? "CTLDESK.EXE DESKTOP" :
                i == 10 ? "CTLSYS.EXE NETZWERK" : i == 11 ? "CTLSYS.EXE KONSOLE" :
                i == 12 ? "CTLSYS.EXE DIENSTE" :
                i == 13 ? "DEVMGR.EXE" : i == 14 ? "CTLMIDI.EXE" : "CTLCODEC.EXE");
}
#else
#include "ctl_cpl.c"                    /* fremde Module (.CPL)           */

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
    case 7: run_app("CTLDESK.EXE SCHRIFTEN"); break;
    case 8: a_druck(); break;
    case 9: run_app("CTLDESK.EXE DESKTOP"); break;
    case 10: a_port(); break;
    case 11: run_app("CTLSYS.EXE SYSTEM"); break;
    case 12: run_app("CTLSYS.EXE NETZWERK"); break;
    case 13: run_app("CTLDESK.EXE CURSOR"); break;
    case 14: run_app("CTLSYS.EXE KONSOLE"); break;
    case 15: run_app("CTLSYS.EXE DIENSTE"); break;
#ifdef CPU386
    case 16: run_app("DEVMGR.EXE"); break;
    case 18: run_app("CTLCODEC.EXE"); break;
    case 17: run_app("CTLMIDI.EXE"); break;
#else
    case 16: run_app("CTLMIDI.EXE"); break;
#endif
    default: cpl_open(hmain, i - NAPP); break;
    }
}
#endif

static void cell(short i, RECT *r)
{
    r->left = (i % cols) * CW;
    r->top = (i / cols) * CH;
    r->right = r->left + CW;
    r->bottom = r->top + CH;
}

static HFONT small_font(void)                   /* MS Sans Serif 8        */
{
    static HFONT f;
    static LOGFONT lf;
    if (!f) {
        lf.lfHeight = -11;
        lf.lfWeight = 400;
        scpy(lf.lfFaceName, "MS Sans Serif", sizeof(lf.lfFaceName));
        f = GuiCreateFontIndirect(&lf);
    }
    return f;
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    RECT r, t;
    short i;
    const char *nm;
    HICON ic;
    GuiGetClientRect(h, &r);
    GuiFillRect(dc, &r, GuiGetStockObject(WHITE_BRUSH));
    GuiSetBkMode(dc, TRANSPARENT);
    for (i = 0; i < NALL; i++) {
        cell(i, &r);
        nm = i < NAPP ? app_name[i] : cx[i - NAPP].name;
        ic = i < NAPP ? ico[i] : cx[i - NAPP].ico;
        if (ic)
            GuiDrawIcon(dc, r.left + (CW - 32) / 2, r.top + 6, ic);
        t = r;
        t.top += 42;
        t.bottom = t.top + 16;
        if (i == sel) {
            short w = (short)LOWORD(GuiGetTextExtent(dc, nm, -1)) + 4;
            RECT q = t;
            if (w > CW)
                w = CW;
            q.left = t.left + (CW - w) / 2;
            q.right = q.left + w;
            GuiFillRect(dc, &q, GuiGetStockObject(BLACK_BRUSH));
            GuiSetTextColor(dc, 0xFFFFFFUL);
        } else
            GuiSetTextColor(dc, 0x000000UL);
        GuiDrawTextB(dc, nm, -1, &t, DT_CENTER | DT_SINGLELINE);
    }
    GuiGetClientRect(h, &r);                    /* Statuszeile            */
    i = r.bottom - SH;
    fill(dc, 0, i, r.right, r.bottom, GuiGetSysColor(COLOR_BTNFACE));
    fill(dc, 0, i, r.right, i + 1, 0);
    edge3(dc, 4, i + 3, r.right - 4, r.bottom - 2, GuiGetSysColor(COLOR_BTNSHADOW),
          GuiGetSysColor(20));
    r.left = 8; r.top = i + 4; r.bottom -= 2;
    GuiSetTextColor(dc, GuiGetSysColor(COLOR_BTNTEXT));
    nm = sel < NAPP ? app_info[sel] : cx[sel - NAPP].info;
    if ((short)LOWORD(GuiGetTextExtent(dc, nm, -1)) > r.right - 16)
        GuiSelectObjectB(dc, small_font());     /* lang: schmaler         */
    GuiDrawTextB(dc, nm, -1, &r, DT_SINGLELINE | DT_VCENTER);
    GuiEndPaint(h, &ps);
}

static void select(HWND h, short i)
{
    RECT r;
    if (i < 0 || i >= NALL || i == sel)
        return;
    cell(sel, &r);
    GuiInvalidateRect(h, &r, 0);
    sel = i;
    cell(sel, &r);
    GuiInvalidateRect(h, &r, 0);
    GuiGetClientRect(h, &r);
    r.top = r.bottom - SH;
    GuiInvalidateRect(h, &r, 0);
}

static short hit(short x, short y)
{
    short i = (y / CH) * cols + x / CW;
    return x >= 0 && x < cols * CW && y >= 0 && y < ROWS * CH && i < NALL ? i : -1;
}

/* Fenster auf die Zahl der Bereiche bringen */
static void fit(HWND h)
{
    RECT w, c;
    short x, y, m;
    cols = NALL > 16 ? 5 : 4;
    GuiGetWindowRect(h, &w);
    GuiGetClientRect(h, &c);
    x = (w.right - w.left) - c.right + cols * CW;
    y = (w.bottom - w.top) - c.bottom + ROWS * CH + SH;
    m = GuiGetSystemMetrics(0) - x;             /* ganz auf dem Schirm    */
    if (w.left > m) w.left = m > 0 ? m : 0;
    m = GuiGetSystemMetrics(1) - y;
    if (w.top > m) w.top = m > 0 ? m : 0;
    GuiSetWindowPos(h, 0, w.left, w.top, x, y, SWP_NOZORDER);
}
/* fremde Module suchen, Menue und Fenster nachziehen */
static void cpl_show(HWND h)
{
    static short nmenu;
    short i;
    for (i = 0; i < ncx; i++)
        GuiDestroyIcon(cx[i].ico);
    cpl_scan(h);
    while (nmenu)
        GuiDeleteMenu(mset, NAPP + --nmenu, MF_BYPOSITION);
    for (; nmenu < ncx && nmenu < 24 - NAPP; nmenu++) { /* mehr passt nicht */
        scpy(line, cx[nmenu].name, sizeof(line));
        scat(line, line[slen(line) - 1] == '.' ? ".." : "...");
        GuiInsertMenu(mset, NAPP + nmenu, MF_BYPOSITION, ID_ITEM + NAPP + nmenu, line);
    }
    if (sel >= NALL)
        sel = 0;
    fit(h);
    GuiInvalidateRect(h, 0, 0);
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
        else if (wp == VK_UP) select(h, sel - cols);
        else if (wp == VK_DOWN) select(h, sel + cols);
        else if (wp == VK_RETURN) open_app(sel);
        return 0;
    case WM_COMMAND:
        if (wp >= ID_ITEM && wp < ID_ITEM + NALL) {
            select(h, wp - ID_ITEM);
            open_app(wp - ID_ITEM);
        } else if (wp == ID_ENDE)
            GuiDestroyWindow(h);
        else if (wp == ID_INFO)
            GuiMessageBox(h, "Systemsteuerung f\xFCr AT-DOS\n\nEinstellungen der "
                          "Oberfl\xE4" "che und des Systems.", "Info", MB_OK);
        return 0;
#ifndef FAPI32
    case WM_CPLRUN:
        if (wp == 1) {                          /* Modul gelesen          */
            cpl_busy = 0;
            cpl_show(h);
        } else
            GuiMessageBox(h, "Der Bereich l\xE4\xDF" "t sich nicht \xF6" "ffnen.",
                          "Systemsteuerung", MB_OK | MB_ICONEXCLAMATION);
        return 0;
#endif
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m2;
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
    mset = GuiCreatePopupMenu();
    for (i = 0; i < NAPP; i++) {
        scpy(line, app_name[i], sizeof(line));
        scat(line, line[slen(line) - 1] == '.' ? ".." : "...");
        GuiAppendMenu(mset, 0, ID_ITEM + i, line);
    }
    GuiAppendMenu(mset, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mset, 0, ID_ENDE, "&Beenden");
    GuiAppendMenu(mb, MF_POPUP, mset, "&Einstellungen");
    m2 = GuiCreatePopupMenu();
    GuiHelpMenu(m2, HLP_CONTROL, 1);
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, 0, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    GuiRegisterClass("Systemsteuerung", mainproc, CS_DBLCLKS, 0, 0, 0);
    hmain = GuiCreateWindow(0, "Systemsteuerung", "Systemsteuerung",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            120, 60, cols * CW + 8, ROWS * CH + SH + 50, 0, mb, 0);
    fit(hmain);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    cpl_show(hmain);
#ifdef FAPI32                           /* CONTROL DRUCKER, aus dem Editor */
    DosGetArgs(line);
    for (i = 0; line[i] == ' '; i++)
        ;
    if (upc(line[i]) == 'D' && upc(line[i + 1]) == 'R')
        GuiPostMessage(hmain, WM_COMMAND, ID_ITEM + 8, 0);
#endif
    GuiRun();
    GuiTerm();
    DosExit(0);
}
