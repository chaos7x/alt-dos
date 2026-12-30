/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PIFEDIT - PIF-Editor der Oberflaeche (docs/DOSBOX.md "PIF-Dateien")
 *
 * Nach dem Vorbild von Windows 3.1 (erweiterter Modus), eigener Entwurf:
 * Programm, Titel, Parameter, Verzeichnis, Speichergrenzen und Anzeige
 * eines DOS-Programms, dazu, was nur die DOS-Box von AT-DOS kennt (DPMI-
 * Grenze, DOS-Version, DOS-Kern, SHARE, weitere Zeilen der DOSBOX.INI).
 * Gezeigt wird nur, was auch wirkt; die uebrigen Angaben einer Datei aus
 * Windows (Vorrang, Bildschirmports, Tasten) bleiben beim Speichern stehen.
 * Ausgewertet werden die Dateien in CONHOST und CMD (pif.c).
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "pif.h"
#include "acc.h"

#define TITLE "PIF-Editor"

#define ID_NEW    9
#define ID_OPEN   10
#define ID_SAVE   11
#define ID_SAVEAS 12
#define ID_EXIT   13
#define ID_ABOUT  14

#define E_PROG    100                   /* Eingabefelder am Stueck        */
#define E_TITLE   101
#define E_PAR     102
#define E_DIR     103
#define E_KB      104
#define E_EMS     105
#define E_XMS     106
#define E_DPMI    107
#define E_X       108
#define E_LAST    108
#define C_VER     110
#define C_KERN    111
#define R_WIN     120
#define R_FULL    121
#define K_EXIT    122
#define K_ACT     123
#define K_IDLE    124
#define K_SHARE   125
#define B_FIND    130

static HWND hmain;
static HFONT hf;
static struct pif pf;
static BYTE fb[PIF_MAX];                /* die geladene Datei             */
static WORD fn;                         /* ihre Laenge, 0 = neu           */
static char file[FAPI_PATHLEN];         /* ANSI, "" = ohne Namen          */
static BYTE dirty, filling;
static char t[FAPI_PATHLEN], x[PIF_XLEN + 160];
static char mdos[] = "C:\\DOS\\MDOS";  /* dort liegen die DOS-Kerne     */
static char kstd[32];                   /* "ATDOSCM.SYS (Standard)"       */
static const char filt[] = "PIF-Dateien (*.PIF)|*.PIF|Alle Dateien (*.*)|*.*";

static void warn(const char *s)
{
    GuiMessageBox(hmain, s, TITLE, MB_OK | MB_ICONEXCLAMATION);
}
static void caption(void)
{
    static char c[80];
    scopy(c, TITLE, sizeof(c));
    scat(c, " - ", sizeof(c));
    scat(c, file[0] ? base_name(file) : "(Unbenannt)", sizeof(c));
    GuiSetWindowText(hmain, c);
}
static void num(char *d, WORD v)
{
    char b[6];
    short i = 5;
    if (v == PIF_NOLIM) {
        scopy(d, "-1", 4);
        return;
    }
    b[5] = 0;
    do
        b[--i] = (char)('0' + v % 10);
    while ((v /= 10) != 0);
    scopy(d, b + i, 6);
}
static void focus(short id)             /* Feld anwaehlen, Inhalt markiert */
{
    GuiSetFocus(GuiGetDlgItem(hmain, id));
    GuiSendDlgItemMessage(hmain, id, EM_SETSEL, 0, 0xFFFF0000UL);
}
/* Zahl aus dem Feld: 0 = falsch (Meldung, Feld angewaehlt) */
static short get_num(short id, WORD lo, WORD hi, const char *msg, unsigned short *v)
{
    unsigned long n = 0;
    short i;
    GuiGetDlgItemText(hmain, id, t, 12);
    if (same(t, "-1")) {
        *v = PIF_NOLIM;
        return 1;
    }
    for (i = 0; t[i] >= '0' && t[i] <= '9' && i < 6; i++)
        n = (n << 3) + (n << 1) + (t[i] - '0');
    if (i && !t[i] && n >= lo && n <= hi) {
        *v = (unsigned short)n;
        return 1;
    }
    warn(msg);
    focus(id);
    return 0;
}
/* Schluessel k aus x herausnehmen, Wert (gross) nach d ("" = fehlt) */
static void take(const char *k, char *d, WORD max)
{
    WORD i, j, n = slen(k), e;
    d[0] = 0;
    for (i = 0; x[i]; ) {
        while (x[i] == ' ')
            i++;
        for (e = i; x[e] && x[e] != ' '; e++)
            ;
        for (j = 0; j < n && up(x[i + j]) == k[j]; j++)
            ;
        if (j == n && x[i + j] == '=') {
            for (j = i + n + 1, n = 0; j < e; j++)
                if (n < max - 1)
                    d[n++] = up(x[j]);
            d[n] = 0;
            while (x[e] == ' ')
                e++;
            for (j = i; (x[j] = x[e]) != 0; j++, e++)
                ;
            return;
        }
        i = e;
    }
}
static void put_key(const char *k, const char *v)
{
    if (x[0])
        scat(x, " ", sizeof(x));
    scat(x, k, sizeof(x));
    scat(x, "=", sizeof(x));
    scat(x, v, sizeof(x));
}
static void set_text(short id, const char *oem)
{
    GuiOemToAnsi(oem, t);
    GuiSetDlgItemText(hmain, id, t);
}
static void get_text(short id, char *d, WORD max)
{
    GuiGetDlgItemText(hmain, id, t, max);
    GuiAnsiToOem(t, t);
    scopy(d, skip(t), max);
}
static void set_num(short id, WORD v)
{
    num(t, v);
    GuiSetDlgItemText(hmain, id, t);
}
/* Eintrag 0 der Liste = Vorgabe; fehlt der Wert darin, anhaengen */
static void pick(short id, const char *v)
{
    HWND c = GuiGetDlgItem(hmain, id);
    if (!v[0])
        GuiSendMessage(c, CB_SETCURSEL, 0, 0);
    else if ((short)GuiSendMessageStr(c, CB_SELECTSTRING, (WORD)-1, v) < 0) {
        GuiSendMessageStr(c, CB_ADDSTRING, 0, v);
        GuiSendMessageStr(c, CB_SELECTSTRING, (WORD)-1, v);
    }
}

/* pf -> Fenster */
static void show(void)
{
    static char v[16];
    filling = 1;
    set_text(E_PROG, pf.prog);
    set_text(E_TITLE, pf.title);
    set_text(E_PAR, pf.par);
    set_text(E_DIR, pf.dir);
    set_num(E_KB, pf.kb);
    set_num(E_EMS, pf.ems);
    set_num(E_XMS, pf.xms);
    GuiCheckDlgButton(hmain, R_FULL, pf.fl & PF_FULL ? 1 : 0);
    GuiCheckDlgButton(hmain, R_WIN, pf.fl & PF_FULL ? 0 : 1);
    GuiCheckDlgButton(hmain, K_EXIT, pf.fl & PF_EXIT ? 1 : 0);
    GuiCheckDlgButton(hmain, K_ACT, pf.fl & PF_ACTIVE ? 1 : 0);
    GuiCheckDlgButton(hmain, K_IDLE, pf.fl & PF_IDLE ? 1 : 0);
    scopy(x, pf.x, sizeof(x));
    take("DPMI_MEMORY_LIMIT", v, 6);
    GuiSetDlgItemText(hmain, E_DPMI, v[0] ? v : "-1");
    take("DOS_VERSION", v, 6);
    pick(C_VER, v);
    take("DOS_KERNEL", v, 13);
    GuiSetDlgItemText(hmain, C_KERN, v[0] ? v : kstd);
    take("SHARE", v, 4);
    GuiCheckDlgButton(hmain, K_SHARE, !same(v, "OFF"));
    set_text(E_X, x);
    GuiFlush();
    filling = dirty = 0;
    caption();
}
static short kern_there(const char *n)
{
    static struct fapi_dirent e;
    WORD i;
    for (i = 0; i < 400 && !FAPI_FAILED(DosFindEntry(&e, i, mdos)); i++)
        if (same(e.name, n))
            return 1;
    return 0;
}
/* DOS-Kern aus der Liste oder von Hand -> v (13), "" = Standard; 0 = falsch */
static short get_kern(char *v)
{
    static char k[32];
    WORD i, n;
    v[0] = 0;
    get_text(C_KERN, k, sizeof(k));
    for (n = slen(k); n && k[n - 1] == ' '; )
        k[--n] = 0;
    for (i = 0; k[i] && up(k[i]) == up(kstd[i]); i++)
        ;                               /* same() endet am Leerzeichen    */
    if (!n || (!k[i] && !kstd[i]))
        return 1;
    for (i = 0; k[i]; i++) {
        k[i] = up(k[i]);
        if (k[i] <= ' ' || k[i] == '\\' || k[i] == ':' || k[i] == ';' || k[i] == '/')
            n = 99;
    }
    if (n > 12 || n < 5 || (!same(k + n - 4, ".SYS") && !same(k + n - 4, ".IMG"))) {
        warn("DOS-Kern: Name einer Datei in \\DOS\\MDOS mit der Endung .SYS oder .IMG.");
        GuiSetFocus(GuiGetDlgItem(hmain, C_KERN));
        return 0;
    }
    if (!kern_there(k) &&
        GuiMessageBox(hmain, "Diesen DOS-Kern gibt es in \\DOS\\MDOS nicht. Trotzdem eintragen?",
                      TITLE, MB_YESNO | MB_ICONQUESTION) != IDYES) {
        GuiSetFocus(GuiGetDlgItem(hmain, C_KERN));
        return 0;
    }
    scopy(v, k, 13);
    return 1;
}
/* Fenster -> pf; 0 = etwas ist falsch */
static short collect(void)
{
    static struct pif n;
    static char v[16], kern[13];
    unsigned short d;
    WORD i;

    get_text(E_PROG, n.prog, sizeof(n.prog));
    if (!n.prog[0]) {
        warn("Der Dateiname des Programms fehlt.");
        focus(E_PROG);
        return 0;
    }
    if (pif_name(n.prog)) {
        warn("Hier geh\xF6rt das DOS-Programm hin, nicht eine PIF-Datei.");
        focus(E_PROG);
        return 0;
    }
    get_text(E_TITLE, n.title, sizeof(n.title));
    get_text(E_PAR, n.par, sizeof(n.par));
    get_text(E_DIR, n.dir, sizeof(n.dir));
    if (!get_num(E_KB, 256, 640, "Konventioneller Speicher: 256 bis 640 KB, oder -1 f\xFCr so viel "
                 "wie m\xF6glich.", &n.kb) ||
        !get_num(E_EMS, 0, 32768U, "EMS-Speicher: 0 bis 32768 KB, oder -1 f\xFCr so viel wie "
                 "m\xF6glich.", &n.ems) ||
        !get_num(E_XMS, 0, 63424U, "XMS-Speicher: 0 bis 63424 KB, oder -1 f\xFCr so viel wie "
                 "m\xF6glich.", &n.xms) ||
        !get_num(E_DPMI, 0, 1024, "DPMI-Speicher: 0 bis 1024 MB, oder -1 f\xFCr keine Grenze.", &d))
        return 0;
    if (!get_kern(kern))
        return 0;
    n.fl = PF_386;
    if (GuiIsDlgButtonChecked(hmain, R_FULL)) n.fl |= PF_FULL;
    if (GuiIsDlgButtonChecked(hmain, K_EXIT)) n.fl |= PF_EXIT;
    if (GuiIsDlgButtonChecked(hmain, K_ACT)) n.fl |= PF_ACTIVE;
    if (GuiIsDlgButtonChecked(hmain, K_IDLE)) n.fl |= PF_IDLE;
    get_text(E_X, x, PIF_XLEN);
    for (i = 0; x[i]; i++)              /* Trennzeichen ist das Leerzeichen */
        if (x[i] == ';' || x[i] == ',')
            x[i] = ' ';
    for (i = slen(x); i && x[i - 1] == ' '; )
        x[--i] = 0;
    take("DPMI_MEMORY_LIMIT", v, 6);    /* die Felder darueber gelten     */
    take("DOS_VERSION", v, 6);
    take("DOS_KERNEL", v, 13);
    take("SHARE", v, 4);
    if (d != PIF_NOLIM) {
        num(v, d);
        put_key("DPMI_MEMORY_LIMIT", v);
    }
    if ((short)GuiSendDlgItemMessage(hmain, C_VER, CB_GETCURSEL, 0, 0) > 0) {
        GuiGetDlgItemText(hmain, C_VER, v, 6);
        put_key("DOS_VERSION", v);
    }
    if (kern[0])
        put_key("DOS_KERNEL", kern);
    if (!GuiIsDlgButtonChecked(hmain, K_SHARE))
        put_key("SHARE", "OFF");
    if (slen(x) >= PIF_XLEN) {
        warn("Die weiteren Einstellungen sind zu lang.");
        focus(E_X);
        return 0;
    }
    scopy(n.x, x, sizeof(n.x));
    for (i = 0; i < sizeof(pf); i++)
        ((char *)&pf)[i] = ((char *)&n)[i];
    return 1;
}

/* ---- Datei -------------------------------------------------------------- */
static void neu(void)
{
    file[0] = 0;
    fn = 0;
    pif_new(&pf);
    show();
}
static void load(const char *a)                 /* a: ANSI                */
{
    static char o[FAPI_PATHLEN];
    WORD n;
    GuiAnsiToOem(a, o);
    n = pif_load(o, fb, &pf);
    if (n <= 1) {
        warn(n ? "Das ist keine g\xFCltige PIF-Datei." : "Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.");
        neu();
        return;
    }
    scopy(file, a, sizeof(file));
    fn = n;
    show();
}
static short save(short as)                     /* 1 = steht in der Datei */
{
    static char nm[FAPI_PATHLEN], o[FAPI_PATHLEN];
    WORD h, n, w, i;
    if (!collect())
        return 0;
    scopy(nm, file, sizeof(nm));
    if (as || !nm[0]) {
        if (!nm[0]) {                           /* Vorschlag: PROGRAMM.PIF */
            GuiOemToAnsi(pf.prog, t);
            scopy(nm, base_name(t), sizeof(nm) - 5);
            for (i = 0; nm[i] && nm[i] != '.'; i++)
                ;
            scopy(nm + i, ".PIF", 5);
        }
        if (!GuiFileDialog(hmain, 1, "Speichern unter", filt, nm, sizeof(nm)) || !nm[0])
            return 0;
        i = slen(nm) - slen(base_name(nm));     /* ohne Endung: .PIF      */
        while (nm[i] && nm[i] != '.')
            i++;
        if (!nm[i])
            scat(nm, ".PIF", sizeof(nm));
    }
    if (!(n = pif_build(&pf, fb, fn))) {
        warn("Die PIF-Datei w\xFCrde zu gro\xDF.");
        return 0;
    }
    fn = n;
    GuiAnsiToOem(nm, o);
    h = DosCreate(o);
    w = 0;
    if (!FAPI_FAILED(h)) {
        w = DosWrite(h, fb, n);
        if (FAPI_FAILED(DosClose(h)))
            w = 0;
    }
    if (w != n) {
        warn("Die Datei l\xE4\xDFt sich nicht schreiben.");
        return 0;
    }
    scopy(file, nm, sizeof(file));
    dirty = 0;
    caption();
    return 1;
}
static short may_go(void)
{
    short r;
    if (!dirty)
        return 1;
    r = GuiMessageBox(hmain, "Die \xC4nderungen sind nicht gespeichert. Jetzt speichern?", TITLE,
                      MB_YESNOCANCEL | MB_ICONQUESTION);
    return r == IDNO || (r == IDYES && save(0));
}
static void browse(void)
{
    static char f[FAPI_PATHLEN];
    WORD n;
    f[0] = 0;
    if (!GuiFileDialog(hmain, GFD_SHORTNAME, "Durchsuchen",
                       "DOS-Programme|*.EXE;*.COM;*.BAT|Alle Dateien (*.*)|*.*", f, sizeof(f)) || !f[0])
        return;
    if (slen(f) > 63) {
        warn("Der Pfad ist zu lang, eine PIF-Datei fa\xDFt 63 Zeichen.");
        return;
    }
    GuiSetDlgItemText(hmain, E_PROG, f);
    GuiGetDlgItemText(hmain, E_DIR, t, 66);
    if (!t[0]) {                                /* Verzeichnis dazu       */
        n = slen(f) - slen(base_name(f));
        if (n > 3)
            n--;
        f[n] = 0;
        GuiSetDlgItemText(hmain, E_DIR, f);
    }
    dirty = 1;
}

/* ---- Fenster ------------------------------------------------------------ */
static HWND ctl(const char *cls, const char *s, DWORD st, short x0, short y, short w, short h, WORD id)
{
    HWND c = GuiCreateWindow(0, cls, s, WS_CHILD | WS_VISIBLE | st, x0, y, w, h, hmain, id, 0);
    GuiSendMessage(c, WM_SETFONT, hf, 0);
    return c;
}
#define LX 10                           /* Beschriftung, Felder           */
#define FX0 150
#define ROW 25
static void fld(const char *s, short y, short w, WORD id, WORD max)
{
    ctl("STATIC", s, SS_LEFT, LX, y + 3, FX0 - LX - 4, 16, 0xFFFF);
    GuiSendMessage(ctl("EDIT", "", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, FX0, y, w, 21, id),
                   EM_LIMITTEXT, max, 0);
}
static void group(const char *s, short x0, short y, short w, short h)
{
    ctl("BUTTON", s, BS_GROUPBOX, x0, y, w, h, 0xFFFF);
}
static void memfield(const char *s, const char *unit, short x0, short y, WORD id)
{
    ctl("STATIC", s, SS_LEFT, x0, y + 3, 82, 16, 0xFFFF);
    GuiSendMessage(ctl("EDIT", "", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, x0 + 84, y, 52, 21, id),
                   EM_LIMITTEXT, 5, 0);
    ctl("STATIC", unit, SS_LEFT, x0 + 140, y + 3, 24, 16, 0xFFFF);
}
static HWND combo(DWORD st, short x0, short y, short w, WORD id)
{
    return ctl("COMBOBOX", "", WS_VSCROLL | WS_TABSTOP | st, x0, y, w, 130, id);
}
/* Liste der DOS-Kerne: zuerst der Standard (ATDOSCM.SYS, ausser DOSBOX.INI
   nennt unter [*] einen anderen), dann *.IMG und ATDOSCM.SYS aus \DOS\MDOS;
   das Feld nimmt auch einen Namen von Hand */
static void kernels(HWND c)
{
    static struct fapi_dirent e;
    static char ini[] = "C:\\DOS\\MDOS\\DOSBOX.INI";
    static char std[13];
    WORD i, n;
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", t, sizeof(t))) && t[1] == ':')
        ini[0] = mdos[0] = t[0];
    GuiGetProfile(ini, "*", "DOS_IMAGE", "ATDOSCM.SYS", t, 13);
    GuiGetProfile(ini, "*", "DOS_KERNEL", t, std, sizeof(std));
    for (i = 0; std[i] > ' ' && std[i] != ';'; i++)
        std[i] = up(std[i]);
    std[i] = 0;
    if (!kern_there(std))               /* fehlt er, startet der Kernel   */
        scopy(std, "FREEDOS.IMG", sizeof(std));     /* FreeDOS (box_load) */
    scopy(kstd, std, sizeof(kstd));
    scat(kstd, " (Standard)", sizeof(kstd));
    GuiSendMessage(c, CB_LIMITTEXT, sizeof(kstd) - 1, 0);
    GuiSendMessageStr(c, CB_ADDSTRING, 0, kstd);
    for (i = 0; i < 400 && !FAPI_FAILED(DosFindEntry(&e, i, mdos)); i++) {
        n = slen(e.name);
        if (n > 4 && n < 13 && !same(e.name, std) &&
            (same(e.name + n - 4, ".IMG") || same(e.name, "ATDOSCM.SYS")))
            GuiSendMessageStr(c, CB_ADDSTRING, 0, e.name);
    }
}
static void build(void)
{
    static const char *const ver[] = { "Vorgabe", "3.30", "4.00", "5.00", "6.00", "6.22", "7.10" };
    WORD i;
    HWND c;
    short y = 10;
    fld("&Programmdatei:", y, 230, E_PROG, 63);
    ctl("BUTTON", "Du&rchsuchen...", BS_PUSHBUTTON | WS_TABSTOP, FX0 + 238, y - 1, 104, 23, B_FIND);
    fld("&Titel des Fensters:", y += ROW, 230, E_TITLE, 30);
    fld("P&arameter:", y += ROW, 230, E_PAR, 64);
    ctl("STATIC", "? = beim Start fragen", SS_LEFT, FX0 + 238, y + 3, 110, 16, 0xFFFF);
    fld("Anfangs&verzeichnis:", y += ROW, 230, E_DIR, 64);

    y += ROW + 4;
    group("Speicher (-1 = so viel wie m\xF6glich)", LX - 2, y, 490, 74);
    memfield("&Konventionell:", "KB", LX + 8, y + 18, E_KB);
    memfield("&EMS:", "KB", LX + 8, y + 44, E_EMS);
    memfield("&XMS:", "KB", LX + 250, y + 18, E_XMS);
    memfield("DP&MI:", "MB", LX + 250, y + 44, E_DPMI);

    y += 80;
    group("Anzeige", LX - 2, y, 130, 82);
    ctl("BUTTON", "&Fenster\0", BS_AUTORADIOBUTTON | WS_TABSTOP | WS_GROUP, LX + 8, y + 20, 110, 18, R_WIN);
    ctl("BUTTON", "V&ollbild\0\0\0", BS_AUTORADIOBUTTON, LX + 8, y + 42, 110, 18, R_FULL);
    ctl("BUTTON", "Ausf\xFChrung", BS_GROUPBOX | WS_GROUP, LX + 136, y, 352, 82, 0xFFFF);
    ctl("BUTTON", "Fenster beim &Beenden des Programms schlie\xDF" "en",
        BS_AUTOCHECKBOX | WS_TABSTOP, LX + 146, y + 18, 334, 18, K_EXIT);
    ctl("BUTTON", "Fenster ohne R\xFC" "ckfrage sch&lie\xDF" "en",
        BS_AUTOCHECKBOX | WS_TABSTOP, LX + 146, y + 38, 334, 18, K_ACT);
    ctl("BUTTON", "Leerlauf erkennen (spart Rechen&zeit)",
        BS_AUTOCHECKBOX | WS_TABSTOP, LX + 146, y + 58, 334, 18, K_IDLE);

    y += 88;
    group("DOS-Box von AT-DOS", LX - 2, y, 490, 74);
    ctl("STATIC", "DOS-Vers&ion:", SS_LEFT, LX + 8, y + 21, 82, 16, 0xFFFF);
    c = combo(CBS_DROPDOWNLIST, LX + 92, y + 17, 80, C_VER);
    for (i = 0; i < sizeof(ver) / sizeof(ver[0]); i++)
        GuiSendMessageStr(c, CB_ADDSTRING, 0, ver[i]);
    ctl("STATIC", "DOS-Ker&n:\0\0", SS_LEFT, LX + 186, y + 21, 62, 16, 0xFFFF);
    kernels(combo(CBS_DROPDOWN | CBS_AUTOHSCROLL, LX + 250, y + 17, 162, C_KERN));
    ctl("BUTTON", "&SHARE", BS_AUTOCHECKBOX | WS_TABSTOP, LX + 420, y + 19, 62, 18, K_SHARE);
    ctl("STATIC", "&Weitere:", SS_LEFT, LX + 8, y + 48, 82, 16, 0xFFFF);
    GuiSendMessage(ctl("EDIT", "", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, LX + 92, y + 45, 386, 21, E_X),
                   EM_LIMITTEXT, PIF_XLEN - 1, 0);
}
static void menu(void)
{
    HMENU m = GuiCreateMenu(), p = GuiCreatePopupMenu();
    GuiAppendMenu(p, MF_STRING, ID_NEW, "&Neu");
    GuiAppendMenu(p, MF_STRING, ID_OPEN, "\xD6&ffnen...");
    GuiAppendMenu(p, MF_STRING, ID_SAVE, "&Speichern\tStrg+S");
    GuiAppendMenu(p, MF_STRING, ID_SAVEAS, "Speichern &unter...");
    GuiAppendMenu(p, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(p, MF_STRING, ID_EXIT, "&Beenden");
    GuiAppendMenu(m, MF_POPUP, p, "&Datei");
    p = GuiCreatePopupMenu();
    GuiHelpMenu(p, HLP_PIFEDIT, 1);
    GuiAppendMenu(p, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(p, MF_STRING, ID_ABOUT, "In&fo...");
    GuiAppendMenu(m, MF_POPUP, p, "&Hilfe");
    GuiSetMenu(hmain, m);
}
static void command(WORD id, WORD code)
{
    static char f[FAPI_PATHLEN];
    if (id >= E_PROG && id <= E_LAST) {
        if (code == EN_CHANGE && !filling)
            dirty = 1;
        return;
    }
    if (id == C_VER || id == C_KERN) {
        if ((code == CBN_SELCHANGE || code == CBN_EDITCHANGE) && !filling)
            dirty = 1;
        return;
    }
    if (id >= R_WIN && id <= K_SHARE) {
        dirty = 1;
        return;
    }
    switch (id) {
    case ID_NEW:
        if (may_go()) {
            neu();
            GuiSetFocus(GuiGetDlgItem(hmain, E_PROG));
        }
        break;
    case ID_OPEN:
        if (!may_go())
            break;
        f[0] = 0;
        if (GuiFileDialog(hmain, 0, "\xD6" "ffnen", filt, f, sizeof(f)) && f[0])
            load(f);
        break;
    case ID_SAVE: save(0); break;
    case ID_SAVEAS: save(1); break;
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); break;
    case ID_ABOUT: GuiAbout(hmain, TITLE, "Einstellungen f\xFCr DOS-Programme", 0); break;
    case B_FIND: browse(); break;
    }
}
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static HWND foc;
    long r;
    switch (m) {
    case WM_CTLCOLOR:
        if ((r = acc_gray(wp, lp)) == 0)
            break;
        return r;
    case WM_ACTIVATE:                   /* Feld wie vor dem Wechsel       */
        if (!wp)
            foc = GuiGetFocus();
        break;
    case WM_SETFOCUS:
        GuiSetFocus(foc && foc != h && GuiIsWindow(foc) ? foc : GuiGetDlgItem(h, E_PROG));
        return 0;
    case WM_COMMAND:
        command(wp, HIWORD(lp));
        return 0;
    case WM_QUERYENDSESSION:
        return may_go();
    case WM_CLOSE:
        if (may_go())
            GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    static LOGFONT lf;
    static MSG mg;
    static char a[FAPI_ARGLEN + 2];
    RECT w, c;
    char *p;
    DosGetArgs(a);
    if (!GuiInit("PIFEDIT")) {
        puts("PIFEDIT l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    lf.lfHeight = -11;
    lf.lfWeight = FW_NORMAL;
    lf.lfPitchAndFamily = 0x22;
    scopy(lf.lfFaceName, "Helv", sizeof(lf.lfFaceName));
    hf = GuiCreateFontIndirect(&lf);
    GuiRegisterClass("PifEdit", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "PifEdit", TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX | WS_CLIPCHILDREN, 50, 20, 520, 420, 0, 0, 0);
    menu();
    build();
    GuiGetWindowRect(hmain, &w);        /* Rahmen dazurechnen             */
    GuiGetClientRect(hmain, &c);
    GuiSetWindowPos(hmain, 0, 0, 0, (w.right - w.left) - c.right + 506,
                    (w.bottom - w.top) - c.bottom + 366, SWP_NOMOVE | SWP_NOZORDER);
    p = skip(a);
    if (*p == '"') {
        p++;
        a[slen(a) - (a[slen(a) - 1] == '"')] = 0;
    }
    if (*p) {
        GuiOemToAnsi(p, p);
        load(p);
    } else
        neu();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(GuiGetDlgItem(hmain, E_PROG));
    while (GuiGetMessage(&mg, 0, 0, 0)) {
        if (mg.message == WM_KEYDOWN && mg.wParam == 'S' && GuiGetKeyState(VK_CONTROL) < 0) {
            save(0);
            continue;
        }
        if (GuiIsDialogMessage(hmain, &mg))
            continue;
        GuiTranslateMessage(&mg);
        GuiDispatchMessage(&mg);
    }
    GuiDeleteObject(hf);
    GuiTerm();
    DosExit(0);
}
