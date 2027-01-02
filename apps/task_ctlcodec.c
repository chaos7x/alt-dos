/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CTLCODEC - Dateileser und Dekoder fuer Ton verwalten (6.9, docs/CODEC.md
 * "Codec-Dienst"): CODECS mit Fenster, Aufruf ueber die Systemsteuerung,
 * Symbol "Codecs".
 *
 * Oben die Liste aller Module (mitgelieferte und eigene), darunter Name,
 * Datei und Faehigkeiten des gewaehlten. "Hinzufuegen" fragt das Modul
 * selbst, was es kann, und kopiert es nach \DOS\SYSTEM. Jede Aenderung gilt
 * sofort, also beim naechsten Oeffnen einer Datei. Geschrieben wird in
 * codedit.c.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#include "codedit.h"

#define ID_LIST     10
#define ID_NAME     11
#define ID_FILE     12
#define ID_WHAT     13
#define ID_NOTE     14
#define ID_ONOFF    20
#define ID_ADD      21
#define ID_REMOVE   22

#ifndef WM_SETREDRAW
#define WM_SETREDRAW 0x000B
#endif
#ifndef MB_DEFBUTTON2
#define MB_DEFBUTTON2 0x0100
#endif

static const char title[] = "Codecs";
static BYTE tpl[1400];
static char line[FAPI_PATHLEN + 120], src[FAPI_PATHLEN], dst[FAPI_PATHLEN];
static struct ce_info ci;
static HWND hdlg;

static void ad(const char *s) { scat(line, s, sizeof(line)); }
static void set(short id) { GuiSetDlgItemText(hdlg, id, line); }
static BYTE pos[CS_NMOD];               /* Zeile -> Platz in cs_mods         */
static short cur(void)                  /* Platz des gewaehlten, -1          */
{
    short z = (short)GuiSendDlgItemMessage(hdlg, ID_LIST, LB_GETCURSEL, 0, 0);
    return z < 0 || z >= (short)cs_nmod ? -1 : pos[z];
}

static short box(const char *s, WORD f) { return GuiMessageBox(hdlg, s, title, f); }
static void warn(const char *s) { box(s, MB_OK | MB_ICONEXCLAMATION); }

/* Meldung zu CE_*, 1 = Fehler */
static int bad(int r)
{
    switch (r) {
    case CE_OK:    return 0;
    case CE_OPEN:  warn("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen."); break;
    case CE_TYPE:  warn("Die Datei ist weder ein Dateileser noch ein Dekoder f\xFCr AT-DOS."); break;
    case CE_FULL:  warn("Die Liste ist voll."); break;
    case CE_WRITE: warn("CODECS.INI l\xE4\xDFt sich nicht schreiben."); break;
    case CE_REG:   warn("Der Eintrag in der Registry lie\xDF sich nicht schreiben."); break;
    default:       warn("Der Dateiname ist zu lang."); break;
    }
    return 1;
}

static void enable(short id, short on) { GuiEnableWindow(GuiGetDlgItem(hdlg, id), on); }

/* Angaben zum gewaehlten Modul */
static void show_sel(void)
{
    short i = cur(), st;
    HWND f = GuiGetFocus();
    if (i < 0)
        return;
    st = ce_state(i);
    if (st == CES_MISSING || ce_probe(cs_mods[i].file, &ci)) {
        ci.name[0] = 0;
        ci.what[0] = 0;
    }
    GuiOemToAnsi(ci.name, line);
    set(ID_NAME);
    cs_path(ce_path, cs_mods[i].file);
    GuiOemToAnsi(ce_path, line);
#ifdef FAPI32
    if (cs_mods[i].kind == 'R')         /* keine Datei                       */
        scopy(line, "in den Programmen enthalten", sizeof(line));
#endif
    set(ID_FILE);
    GuiOemToAnsi(st == CES_OFF ? ci.what : cs_mods[i].what, line);
    set(ID_WHAT);
    line[0] = 0;
    if (st == CES_MISSING)
        ad("Die Datei fehlt.");
    else if (ci.name[0] && ci.kind == 'D') {
        if (ci.cpu > 386)
            ad(ci.cpu > 486 ? "Braucht einen Pentium." : ci.fpu ?
               "Braucht einen 486 mit Koprozessor." : "Braucht einen 486.");
        else if (ci.fpu)
            ad("Braucht einen Koprozessor.");
    }
    set(ID_NOTE);
    GuiSetDlgItemText(hdlg, ID_ONOFF, st == CES_OFF ? "&Einschalten" : "&Ausschalten");
    enable(ID_REMOVE, cs_mods[i].own && st != CES_OFF);
    if (f && !GuiIsWindowEnabled(f))    /* nie auf einem grauen Knopf        */
        GuiSetFocus(GuiGetDlgItem(hdlg, ID_LIST));
}

static const char *base(const char *p)  /* ohne Verzeichnis                  */
{
    const char *q;
    for (q = p; *q; q++)
        if (*q == '\\' || *q == ':' || *q == '/')
            p = q + 1;
    return p;
}

/* Liste neu, Zeile file gewaehlt. Reihenfolge nach Art und Name, damit beim
   Schalten nichts springt (in CODECS.INI stehen die eigenen vorn) */
static int before(unsigned a, unsigned b)
{
    const char *x = base(cs_mods[a].file), *y = base(cs_mods[b].file);
    if (cs_mods[a].kind != cs_mods[b].kind)
        return cs_mods[a].kind == 'R';
    while (*x && *x == *y)
        x++, y++;
    return (BYTE)*x < (BYTE)*y;
}
static void fill(const char *file)
{
    static const char *const sts[] = { "aus", "fehlt", "eigener", "mitgeliefert" };
    static char keep[64];
    HWND l = GuiGetDlgItem(hdlg, ID_LIST);
    unsigned i, k, s, n = 0;
    scopy(keep, file, sizeof(keep));
    cs_list();
    GuiSendMessage(l, WM_SETREDRAW, 0, 0);
    GuiSendMessage(l, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < cs_nmod; i++) {
        if (!cs_mods[i].own && ce_state(i) == CES_MISSING)
            continue;                   /* z. B. nicht von der CD eingerichtet */
        for (k = n++; k && before(i, pos[k - 1]); k--)
            pos[k] = pos[k - 1];
        pos[k] = (BYTE)i;
    }
    for (k = s = 0; k < n; k++) {
        i = pos[k];
        GuiOemToAnsi(base(cs_mods[i].file), line);
        ad(cs_mods[i].kind == 'R' ? "\tDateileser\t" : "\tDekoder\t");
        ad(sts[ce_state(i)]);
        GuiSendMessageStr(l, LB_ADDSTRING, 0, line);
        if (same(cs_mods[i].file, keep))
            s = k;
    }
    GuiSendMessage(l, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(l, 0, 1);
    GuiSendMessage(l, LB_SETCURSEL, s, 0);
    show_sel();
}

static void onoff(void)
{
    static char f[64];
    short i = cur();
    if (i < 0)
        return;
    scopy(f, cs_mods[i].file, sizeof(f));
    if (ce_state(i) != CES_OFF)
        ce_off(i);
    else {
        ce_cut(i);                      /* mitgeliefert: gilt damit wieder   */
        if (bad(ce_save()))
            return;
        cs_list();
        if (ce_find(f) < cs_nmod) {
            fill(f);
            return;
        }
        if (bad(ce_add(f, ""))) {       /* eigenes: das Modul weiss es selbst */
            fill("");
            return;
        }
    }
    bad(ce_save());
    fill(f);
}

static void add(void)
{
    static char f[FAPI_PATHLEN];
    const char *n;
    unsigned h, i;
    int r;
    f[0] = 0;
#ifdef FAPI32                           /* Dateileser sind eingebunden       */
#define MUSTER "Codecs (*.COD)|*.COD|Alle Dateien (*.*)|*.*"
#else
#define MUSTER "Codecs (*.COD;*.RDR)|*.COD;*.RDR|Alle Dateien (*.*)|*.*"
#endif
    if (!GuiFileDialog(hdlg, 0, "Codec hinzuf\xFCgen", MUSTER, f, sizeof(f)) || !f[0])
        return;
    GuiAnsiToOem(f, src);
    n = base(src);
    for (i = (unsigned)(n - src); src[i]; i++)
        src[i] = up(src[i]);
    if (slen(n) >= sizeof(cs_mods[0].file)) {
        bad(CE_NAME);
        return;
    }
    if (bad(ce_probe(src, &ci)))        /* erst pruefen, dann kopieren       */
        return;
    cs_path(dst, n);
    if (!same(src, dst)) {
        h = DosOpen(dst);
        if (!FAPI_FAILED(h)) {
            DosClose(h);
            GuiOemToAnsi(n, line);
            ad(" gibt es in \\DOS\\SYSTEM schon. Ersetzen?");
            if (box(line, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return;
        }
        copy_sync = 1;
        r = copy_file(src, dst);
        if (r) {
            warn(r == -7 ? "Der Datentr\xE4ger ist voll." :
                 r == -6 || r == -2 ? "Die Datei wird gerade benutzt oder ist schreibgesch\xFCtzt." :
                 "Die Datei l\xE4\xDFt sich nicht kopieren.");
            return;
        }
    }
    if (!bad(ce_add(n, "")))
        bad(ce_save());
    fill(n);
}

static void del(void)
{
    short i = cur();
    if (i < 0 || !cs_mods[i].own)
        return;
    GuiOemToAnsi(cs_mods[i].file, line);
    ad(" aus der Liste nehmen? Die Datei selbst bleibt erhalten.");
    if (box(line, MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    ce_cut(i);
    bad(ce_save());
    fill("");
}

static long d_main(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const int tabs[2] = { 84, 144 };
    if (m == WM_INITDIALOG) {
        RECT r;
        hdlg = h;
        GuiGetWindowRect(h, &r);
        GuiSetWindowPos(h, 0, (GuiGetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) >> 1,
                        (GuiGetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) >> 1, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER);
        GuiSendMessageBuf(GuiGetDlgItem(h, ID_LIST), LB_SETTABSTOPS, 2, (void *)tabs, sizeof(tabs), 0);
        fill("");
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    switch (wp) {
    case ID_LIST:
        if (HIWORD(lp) == LBN_SELCHANGE)
            show_sel();
        else if (HIWORD(lp) == LBN_DBLCLK)
            onoff();
        return 1;
    case ID_ONOFF:
        onoff();
        return 1;
    case ID_ADD:
        add();
        return 1;
    case ID_REMOVE:
        del();
        return 1;
    case IDOK:
    case IDCANCEL:
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}

#ifndef SS_NOPREFIX
#define SS_NOPREFIX 0x80L               /* & im Dateinamen ist ein &         */
#endif
#define TXT(x, y, w, id, t) DlgItem(&d, x, y, w, 10, id, SS_LEFT | SS_NOPREFIX, "STATIC", t)
#define BTN(x, w, id, st, t) DlgItem(&d, x, 168, w, 14, id, (st) | WS_TABSTOP, "BUTTON", t)

void main(void)
{
    struct dlgb d;
    if (!GuiInit("CTLCODEC")) {
        puts("CTLCODEC l\x84uft nur in der Oberfl\x84" "che (GUI). Ohne Oberfl\x84" "che: CODECS.\r\n");
        DosExit(1);
    }
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 30, 30, 276, 188, title);
    DlgItem(&d, 8, 6, 260, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Dateileser und Dekoder f\xFCr Ton:");
    DlgItem(&d, 8, 17, 260, 84, ID_LIST, LBS_NOTIFY | LBS_USETABSTOPS | WS_BORDER |
            WS_VSCROLL | WS_TABSTOP, "LISTBOX", "");
    TXT(8, 106, 50, 0xFFFF, "Name:");
    TXT(60, 106, 208, ID_NAME, "");
    TXT(8, 118, 50, 0xFFFF, "Datei:");
    TXT(60, 118, 208, ID_FILE, "");
    TXT(8, 130, 50, 0xFFFF, "Formate:");
    DlgItem(&d, 60, 130, 208, 20, ID_WHAT, SS_LEFT | SS_NOPREFIX, "STATIC", "");  /* zwei Zeilen */
    TXT(60, 152, 208, ID_NOTE, "");
    BTN(8, 54, ID_ONOFF, BS_PUSHBUTTON, "&Ausschalten");
    BTN(66, 58, ID_ADD, BS_PUSHBUTTON, "&Hinzuf\xFCgen...");
    BTN(128, 46, ID_REMOVE, BS_PUSHBUTTON, "&Entfernen");
    BTN(178, 48, IDCANCEL, BS_DEFPUSHBUTTON, "Schlie\xDF" "en");
    BTN(230, 38, GUI_IDHELP, BS_PUSHBUTTON, "H&ilfe");
    GuiHelpKey(HLP_CTLCODEC);
    GuiDialogBox(tpl, d.n, 0, d_main, 0);
    GuiTerm();
    DosExit(0);
}
