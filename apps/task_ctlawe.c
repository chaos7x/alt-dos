/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CTLAWE - Klangbank fuer den Wavetable der AWE32/AWE64 laden (6.8,
 * 26.12.2026, docs/MULTIMEDIA.md "Stufe 8"): AWELOAD mit Fenster. Aufruf
 * ueber die Systemsteuerung, Bereich "Klang", Knopf "Klangbank...".
 *
 * Oben die Karte und die geladene Bank (AWE_STATUS), darunter die Baenke
 * aus \DOS\SYSTEM\SFBANK mit Name, Format und Platzbedarf der gewaehlten.
 * Gelesen und umgerechnet wird in awebank.c. Waehrend des Ladens laeuft die
 * Nachrichtenschleife weiter (step), "Abbrechen" gilt sofort.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#include "awebank.h"

#define ID_CARD     10
#define ID_CUR      11
#define ID_CURN     12
#define ID_LIST     13
#define ID_BNAME    14
#define ID_BINFO    15
#define ID_NOTE     16
#define ID_LOAD     20
#define ID_BROWSE   21
#define ID_REMOVE   22

static const char title[] = "Klangbank";
static const char FILTER[] = "Klangb\xE4nke (*.SBK;*.SF2)|*.SBK;*.SF2|Alle Dateien (*.*)|*.*";
static BYTE tpl[1400];
static char line[FAPI_PATHLEN + 40], file[FAPI_PATHLEN], dir[FAPI_PATHLEN];
static struct fapi_dirent fe;
static unsigned long ram;               /* Worte, AWE_NOCARD             */
static HWND hdlg;
static BYTE busy, stop;                 /* laedt; Abbruch verlangt       */
static short nbank;
static WORD pct_old;

/* ---- Text in line ------------------------------------------------------ */
static void ad(const char *s) { scat(line, s, sizeof(line)); }
static void adn(WORD v)
{
    char t[6];
    short n = 6;
    t[--n] = 0;
    do {
        t[--n] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    ad(t + n);
}
static void set(short id) { GuiSetDlgItemText(hdlg, id, line); }
static void setz(short id, const char *s) { GuiSetDlgItemText(hdlg, id, s); }
static WORD kb(unsigned long b) { return (WORD)((b + 1023) >> 10); }

static short is_bank(const char *n)
{
    unsigned l = slen(n);
    return l > 4 && (same(n + l - 4, ".SBK") || same(n + l - 4, ".SF2"));
}

/* ---- Anzeige ------------------------------------------------------------ */
static void enable(void)
{
    static struct fapi_awestat s;
    short sel = (short)GuiSendDlgItemMessage(hdlg, ID_LIST, LB_GETCURSEL, 0, 0);
    short on = ram != AWE_NOCARD && !busy;
    GuiEnableWindow(GuiGetDlgItem(hdlg, ID_LIST), !busy);
    GuiEnableWindow(GuiGetDlgItem(hdlg, ID_LOAD), on && nbank && sel >= 0);
    GuiEnableWindow(GuiGetDlgItem(hdlg, ID_BROWSE), on);
    GuiEnableWindow(GuiGetDlgItem(hdlg, ID_REMOVE), on && !awe_stat(&s) && s.presets);
    setz(IDCANCEL, busy ? "Abbrechen" : "Schlie\xDF" "en");
}

/* geladene Bank */
static void show_cur(void)
{
    static struct fapi_awestat s;
    if (ram == AWE_NOCARD || awe_stat(&s) || !s.presets) {
        setz(ID_CUR, "(keine)");
        setz(ID_CURN, ram == AWE_NOCARD ? "" :
             "MIDI geht an den MIDI-Anschlu\xDF oder die FM-Synthese.");
        return;
    }
    if (s.file[0])
        GuiOemToAnsi(s.file, line);
    else
        scopy(line, "(unbekannt)", sizeof(line));
    set(ID_CUR);
    line[0] = 0;
    adn(s.presets);
    ad(s.presets == 1 ? " Klang, " : " Kl\xE4nge, ");
    adn(s.zones);
    ad(s.zones == 1 ? " Zone" : " Zonen");
    if (s.flags & AWEF_MPU)
        ad(" - unbenutzt, SB16.SYS l\xE4uft mit /MPU");
    set(ID_CURN);
}

static void fill(void)
{
    HWND l = GuiGetDlgItem(hdlg, ID_LIST);
    WORD n;
    GuiSendMessage(l, LB_RESETCONTENT, 0, 0);
    nbank = 0;
    for (n = 0; n < 500 && !FAPI_FAILED(DosFindEntry(&fe, n, dir)); n++) {
        if ((fe.attr & 0x18) || !is_bank(fe.name) || slen(fe.name) > 100)
            continue;
        GuiOemToAnsi(fe.name, line);
        ad("\t");
        adn(kb(fe.size));
        ad(" KB");
        if (GuiSendMessageStr(l, LB_ADDSTRING, 0, line) >= 0)
            nbank++;
    }
    if (!nbank)
        GuiSendMessageStr(l, LB_ADDSTRING, 0, "(keine Klangbank gefunden)");
}

/* Zeile sel -> file (OEM, ganzer Pfad) */
static short pick(void)
{
    static char nm[140];
    short sel = (short)GuiSendDlgItemMessage(hdlg, ID_LIST, LB_GETCURSEL, 0, 0), i;
    if (!nbank || sel < 0)
        return 0;
    GuiSendMessageBuf(GuiGetDlgItem(hdlg, ID_LIST), LB_GETTEXT, sel, nm, sizeof(nm), 1);
    for (i = 0; nm[i] && nm[i] != '\t'; i++)
        ;
    nm[i] = 0;
    GuiAnsiToOem(nm, line);
    join(file, dir, line, sizeof(file));
    return 1;
}

/* Angaben zur gewaehlten Bank */
static void show_sel(void)
{
    setz(ID_NOTE, "");
    if (!nbank) {
        setz(ID_BNAME, "SYNTHGM.SBK liegt den Treiberdisketten der Karte bei. Kopieren Sie");
        setz(ID_BINFO, "die Datei hierher oder w\xE4hlen Sie sie mit \"Durchsuchen\".");
    } else if (!pick()) {
        setz(ID_BNAME, "");
        setz(ID_BINFO, "");
    } else if (awe_peek(file)) {
        setz(ID_BNAME, "Keine lesbare SoundFont-Datei.");
        setz(ID_BINFO, "");
    } else {
        setz(ID_BNAME, ab.name);
        scopy(line, ab.ver == 1 ? "SoundFont 1, " : "SoundFont 2, ", sizeof(line));
        adn(ab.presets);
        ad(ab.presets == 1 ? " Klang, " : " Kl\xE4nge, ");
        if (ab.smpl >> 10) {
            ad("braucht ");
            adn(kb(ab.smpl));
            ad(" KB RAM");
        } else
            ad("nur aus dem ROM der Karte");
        set(ID_BINFO);
        if (ram != AWE_NOCARD && (ab.smpl >> 1) > ram)
            setz(ID_NOTE, "Zu gro\xDF f\xFCr das RAM der Karte: h\xF6" "chstens die ROM-Kl\xE4nge gehen.");
    }
    enable();
}

/* ---- Laden --------------------------------------------------------------- */
static int step(unsigned pct)           /* Rueckruf aus awe_load         */
{
    MSG m;
    if (pct_old == 0xFFFF)              /* die alte Bank ist jetzt weg   */
        show_cur();
    if (pct != pct_old) {
        pct_old = pct;
        scopy(line, "L\xE4" "dt... ", sizeof(line));
        adn(pct);
        ad(" %");
        set(ID_NOTE);
    }
    while (GuiPeekMessage(&m, 0, 0, 0, PM_REMOVE))
        if (!GuiIsDialogMessage(hdlg, &m)) {
            GuiTranslateMessage(&m);
            GuiDispatchMessage(&m);
        }
    return stop;
}

static void warn(const char *s)
{
    GuiMessageBox(hdlg, s, title, MB_OK | MB_ICONEXCLAMATION);
}

static void load(void)                  /* file                          */
{
    int r, part;
    busy = 1;
    stop = 0;
    pct_old = 0xFFFF;
    enable();
    GuiSetFocus(GuiGetDlgItem(hdlg, IDCANCEL));
    r = awe_load(file, step);
    busy = 0;
    show_cur();
    part = ab.nofit || ab.skipped;
    show_sel();                         /* liest ab neu                  */
    GuiSetFocus(GuiGetDlgItem(hdlg, nbank ? ID_LIST : ID_BROWSE));
    switch (r) {
    case 0:
        if (part && ab.norom && !ab.nofit)
            warn("Diese Karte hat kein ROM mit Kl\xE4ngen. Alles, was die Bank von dort nimmt, fehlt.");
        else if (part)
            warn("Das RAM der Karte reicht nicht f\xFCr die ganze Bank. "
                 "Geladen sind nur die Kl\xE4nge aus dem ROM.");
        break;
    case AWE_E_CARD: warn("Keine AWE32 oder AWE64 gefunden."); break;
    case AWE_E_OPEN: warn("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen."); break;
    case AWE_E_TYPE: warn("Das ist keine SoundFont-Datei."); break;
    case AWE_E_SHORT:
    case AWE_E_FILE: warn("Die Datei ist unvollst\xE4ndig oder zu gro\xDF."); break;
    case AWE_E_SAMPLE:
    case AWE_E_PRESET: warn("Die Karte nimmt die Bank nicht an."); break;
    case AWE_E_ZONES: warn("Die Bank hat zu viele Zonen, oder der Speicher reicht nicht."); break;
    case AWE_E_EMPTY:
        if (ab.norom && !ab.nofit) {
            warn("Die Bank braucht das ROM der AWE32, diese Karte hat keines. Es ist keine Klangbank geladen.");
            break;
        }
        warn("Die Bank braucht mehr RAM, als die Karte hat. Es ist keine Klangbank geladen.");
        break;
    }
}

static long d_main(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const short tabs[1] = { 180 };
    if (m == WM_INITDIALOG) {
        RECT r;
        hdlg = h;
        GuiGetWindowRect(h, &r);
        GuiSetWindowPos(h, 0, (GuiGetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) >> 1,
                        (GuiGetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) >> 1, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER);
        GuiSendMessageBuf(GuiGetDlgItem(h, ID_LIST), LB_SETTABSTOPS, 1, (void *)tabs, 2, 0);
        if (ram == AWE_NOCARD)
            scopy(line, "Keine AWE32 oder AWE64 gefunden", sizeof(line));
        else {
            scopy(line, "Wavetable EMU8000, ", sizeof(line));
            adn((WORD)(ram >> 9));
            ad(" KB RAM");
        }
        set(ID_CARD);
        show_cur();
        fill();
        GuiSendDlgItemMessage(h, ID_LIST, LB_SETCURSEL, nbank ? 0 : 0xFFFF, 0);
        show_sel();
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    if (busy) {                         /* nur Abbrechen gilt            */
        if (wp == IDCANCEL)
            stop = 1;
        return 1;
    }
    switch (wp) {
    case ID_LIST:
        if (HIWORD(lp) == LBN_SELCHANGE)
            show_sel();
        else if (HIWORD(lp) == LBN_DBLCLK && ram != AWE_NOCARD && pick())
            load();
        return 1;
    case ID_LOAD:
        if (pick())
            load();
        return 1;
    case ID_BROWSE: {
        static char f[FAPI_PATHLEN];
        f[0] = 0;
        if (GuiFileDialog(h, 0, "Klangbank laden", FILTER, f, sizeof(f)) && f[0]) {
            GuiAnsiToOem(f, file);
            load();
        }
        return 1;
    }
    case ID_REMOVE:
        awe_unload();
        show_cur();
        enable();
        GuiSetFocus(GuiGetDlgItem(h, nbank ? ID_LIST : ID_BROWSE));
        return 1;
    case IDCANCEL:
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}

#ifndef SS_NOPREFIX
#define SS_NOPREFIX 0x80L               /* & im Dateinamen ist ein &    */
#endif
#define TXT(x, y, w, id, t) DlgItem(&d, x, y, w, 10, id, SS_LEFT | SS_NOPREFIX, "STATIC", t)
#define BTN(x, w, id, st, t) DlgItem(&d, x, 184, w, 14, id, (st) | WS_TABSTOP, "BUTTON", t)

void main(void)
{
    struct dlgb d;
    if (!GuiInit("CTLAWE")) {
        puts("CTLAWE l\x84uft nur in der Oberfl\x84" "che (GUI). Ohne Oberfl\x84" "che: AWELOAD.\r\n");
        DosExit(1);
    }
    ram = awe_ram();
    awe_path(dir, "");
    dir[slen(dir) - 1] = 0;             /* ohne \ am Ende                */
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 30, 30, 270, 204, title);
    TXT(8, 8, 50, 0xFFFF, "Karte:");
    TXT(60, 8, 202, ID_CARD, "");
    TXT(8, 20, 50, 0xFFFF, "Geladen:");
    TXT(60, 20, 202, ID_CUR, "");
    TXT(60, 30, 202, ID_CURN, "");
    GuiOemToAnsi(dir, file);
    scopy(line, "&Klangb\xE4nke in ", sizeof(line));
    ad(file);
    ad(":");
    DlgItem(&d, 8, 46, 254, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", line);
    DlgItem(&d, 8, 57, 254, 76, ID_LIST, LBS_NOTIFY | LBS_SORT | LBS_USETABSTOPS | WS_BORDER |
            WS_VSCROLL | WS_TABSTOP, "LISTBOX", "");
    TXT(8, 138, 254, ID_BNAME, "");
    TXT(8, 149, 254, ID_BINFO, "");
    TXT(8, 163, 254, ID_NOTE, "");
    BTN(8, 42, ID_LOAD, BS_DEFPUSHBUTTON, "&Laden");
    BTN(54, 60, ID_BROWSE, BS_PUSHBUTTON, "&Durchsuchen...");
    BTN(118, 46, ID_REMOVE, BS_PUSHBUTTON, "&Entfernen");
    BTN(168, 50, IDCANCEL, BS_PUSHBUTTON, "Schlie\xDF" "en");
    BTN(222, 40, GUI_IDHELP, BS_PUSHBUTTON, "&Hilfe");
    GuiHelpKey(HLP_CTLAWE);
    GuiDialogBox(tpl, d.n, 0, d_main, 0);
    GuiTerm();
    DosExit(0);
}
