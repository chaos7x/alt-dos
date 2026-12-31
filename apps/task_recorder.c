/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RECORDER - Makrorecorder der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild des Recorders von Windows 3.1: zeichnet
 * Tasten und Maus auf und spielt sie auf Tastendruck wieder ab. Aufnahme
 * und Wiedergabe macht die Oberflaeche (gui/journal.c, GuiJournal*), hier
 * stehen die Makros, ihre Fenster und die Bedienung.
 *
 * Abgespielt wird stueckweise: ein Stueck endet, wo die Aufzeichnung das
 * Fenster wechselt, und nach Tasten mit Strg oder Alt (sie koennen ein
 * anderes Makro starten). Vor jedem Stueck wird das Fenster gesucht und
 * nach vorn geholt; ist es noch nicht da, wartet der Recorder.
 *
 * Dateiformat .REC: eigenes (das von Windows 3.1 ist nicht dokumentiert):
 * Kopf (16 Byte), dann je Makro struct meta und sein Segment.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"

#define ID_LIST   10
#define ID_NEW    20
#define ID_OPEN   21
#define ID_MERGE  22
#define ID_SAVE   23
#define ID_SAVEAS 24
#define ID_EXIT   25
#define ID_RUN    30
#define ID_RECORD 31
#define ID_DEL    32
#define ID_PROP   33
#define ID_KEYS   40
#define ID_MIN    41
#define ID_PREF   42
#define ID_INFO   50

#define T_FIND    2                     /* Zeitgeber: Fenster suchen      */
#define T_END     3                       /* Klick auf das Symbol           */
#define FIND_MS   250
#define FIND_N    40                    /* 10 s                           */
#define WM_ENDREC (WM_USER + 100)       /* Klick auf den Recorder         */

#undef MK_FP
#ifdef FAPI32
#define MK_FP(s, o) ((void *)((s) + (o)))
#else
#define MK_FP(s, o) ((void __far *)((unsigned long)(s) << 16 | (WORD)(o)))
#endif
typedef unsigned short U2;              /* in Dateien, auch in der 7.x    */
#define WM_SETREDRAW 0x000B

#define NMAC      48
#define NWIN      32                    /* Fenster je Makro               */
#define WDESC     128                   /* WORD Laenge, Beschreibung      */
#define DESC      256
#define WLEN      124
#define NOWIN     0xFF
#define DEEP      5                     /* Makros in Makros               */

/* ein Ereignis; mt: 0 = Taste, sonst Mausmeldung - 01FFh */
struct ev { BYTE mt, sh; U2 k; short x, y; U2 t; BYTE win, pad; };
#define EVMAX     5000

/* fl */
#define F_ANY     1                     /* Wiedergabe in jedem Programm   */
#define F_FAST    2
#define F_LOOP    4
#define F_NEST    8
#define F_SCREEN  16                    /* Stellen auf dem Bildschirm     */

struct meta {
    char name[41];
    BYTE fl;
    U2 key;                             /* GuiSetHotKey                   */
    U2 nwin, nev;
    U2 sel;                             /* DESC, nwin * WDESC, nev * ev   */
    U2 pad[2];
};
#ifdef FAPI32                           /* dort eine Adresse              */
#define SEL(m)       ((WORD)(m)->sel | (WORD)(m)->pad[0] << 16)
#define SETSEL(m, v) ((m)->sel = (U2)(v), (m)->pad[0] = (U2)((v) >> 16))
#else
#define SEL(m)       ((m)->sel)
#define SETSEL(m, v) ((m)->sel = (v))
#endif
static struct meta mac[NMAC];
static WORD nmac;
static const BYTE magic[8] = { 'A', 'T', 'R', 'E', 'C', 26, 1, 0 };

static HWND hmain, hlist;
static HMENU mmacro, mopt;
static char file[FAPI_PATHLEN], ofile[FAPI_PATHLEN], line[300];
static BYTE dirty, keys_on = 1, usemin = 1;
static WORD pfl;                        /* Vorgaben: F_*                  */
static WORD pmouse;                     /* 0 Klicks+Ziehen, 1 alles, 2 nichts */

static void err(const char *s) { GuiMessageBox(hmain, s, "Makrorecorder", MB_OK | MB_ICONEXCLAMATION); }

/* ---- Tastennamen ------------------------------------------------------ */
static const struct { BYTE vk; const char *n; } knam[] = {
    { 0x08, "R\xFC" "cktaste" }, { 0x09, "Tab" }, { 0x0D, "Eingabe" }, { 0x20, "Leertaste" },
    { 0x21, "Bild auf" }, { 0x22, "Bild ab" }, { 0x23, "Ende" }, { 0x24, "Pos1" },
    { 0x25, "Links" }, { 0x26, "Oben" }, { 0x27, "Rechts" }, { 0x28, "Unten" },
    { 0x2D, "Einfg" }, { 0x2E, "Entf" }
};
#define NKN (sizeof(knam) / sizeof(knam[0]))
#define NKEY (36 + 12 + NKN)            /* A-Z, 0-9, F1-F12, uebrige      */
static BYTE key_at(WORD i)
{
    return (BYTE)(i < 26 ? 'A' + i : i < 36 ? '0' + i - 26 : i < 48 ? 0x70 + i - 36 : knam[i - 48].vk);
}
static void vkname(BYTE vk, char *b)
{
    WORD i;
    b[0] = 0;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        b[0] = (char)vk;
        b[1] = 0;
    } else if (vk >= 0x70 && vk < 0x7C) {
        b[0] = 'F';
        *acc_num(b + 1, vk - 0x6F, 0) = 0;
    } else
        for (i = 0; i < NKN; i++)
            if (knam[i].vk == vk)
                scopy(b, knam[i].n, 20);
}
static void keyname(WORD k, char *b)
{
    b[0] = 0;
    if (!k)
        return;
    if (k & 0x200) scat(b, "Strg+", 48);
    if (k & 0x400) scat(b, "Alt+", 48);
    if (k & 0x100) scat(b, "Umschalt+", 48);
    vkname((BYTE)k, b + slen(b));
}

/* ---- Makros ----------------------------------------------------------- */
#define P(sel, o) ((BYTE __far *)MK_FP(sel, o))
#define EVOFF(nw) (DESC + (nw) * WDESC)
static struct ev __far *evp(const struct meta *m, WORD i)
{
    return (struct ev __far *)P(SEL(m), EVOFF(m->nwin) + i * sizeof(struct ev));
}
static WORD mbytes(const struct meta *m) { return EVOFF(m->nwin) + m->nev * sizeof(struct ev); }
static void fcpy(BYTE __far *d, const BYTE __far *s, WORD n) { while (n--) *d++ = *s++; }

static void hotkeys(WORD on)            /* alle an- oder abmelden         */
{
    WORD i;
    GuiSetHotKey(hmain, 0xFFFF, 0);
    for (i = 0; on && i < nmac; i++)
        if (mac[i].key)
            GuiSetHotKey(hmain, i + 1, mac[i].key);
}
static void fill(WORD sel)
{
    WORD i;
    GuiSendMessage(hlist, WM_SETREDRAW, 0, 0);
    GuiSendMessage(hlist, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < nmac; i++) {
        keyname(mac[i].key, line);
        scat(line, "\t", sizeof(line));
        scat(line, mac[i].name[0] ? mac[i].name : "(ohne Namen)", sizeof(line));
        GuiSendMessageStr(hlist, LB_ADDSTRING, 0, line);
    }
    if (nmac)
        GuiSendMessage(hlist, LB_SETCURSEL, sel < nmac ? sel : nmac - 1, 0);
    GuiSendMessage(hlist, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(hlist, 0, 1);
    hotkeys(keys_on);
}
static void title(void)
{
    char *p, *b;
    if (!file[0]) {
        GuiSetWindowText(hmain, "Makrorecorder");
        return;
    }
    for (p = b = file; *p; p++)
        if (*p == '\\' || *p == ':') b = p + 1;
    scopy(line, "Makrorecorder - ", sizeof(line));
    scat(line, b, sizeof(line));
    GuiSetWindowText(hmain, line);
}
static void drop(WORD i)
{
    DosFreeSeg(SEL(&mac[i]));
    nmac--;
    for (; i < nmac; i++)
        fcpy((BYTE __far *)&mac[i], (BYTE __far *)&mac[i + 1], sizeof(mac[0]));
}

/* ---- Datei ------------------------------------------------------------ */
static BYTE fb[512];
static BOOL fio(WORD h, WORD sel, WORD o, WORD n, BYTE wr)
{
    WORD k;
    while (n) {
        k = n > sizeof(fb) ? sizeof(fb) : n;
        if (wr) {
            fcpy((BYTE __far *)fb, P(sel, o), k);
            if (DosWrite(h, fb, k) != k) return 0;
        } else {
            if (DosRead(h, fb, k) != k) return 0;
            fcpy(P(sel, o), (BYTE __far *)fb, k);
        }
        o += k;
        n -= k;
    }
    return 1;
}
static BOOL write_rec(void)
{
    static BYTE hd[16];
    WORD h, i, ok;
    GuiAnsiToOem(file, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) return 0;
    for (i = 0; i < 8; i++) hd[i] = magic[i];
    *(U2 *)(hd + 8) = nmac;
    *(U2 *)(hd + 10) = sizeof(struct meta);
    ok = DosWrite(h, hd, 16) == 16;
    for (i = 0; i < nmac && ok; i++)
        ok = DosWrite(h, &mac[i], sizeof(mac[0])) == sizeof(mac[0]) &&
             fio(h, SEL(&mac[i]), 0, mbytes(&mac[i]), 1);
    if (FAPI_FAILED(DosClose(h)))
        ok = 0;
    return ok;
}
/* gelesenes Makro pruefen: Texte beendet, Fenster vorhanden */
static BOOL valid(struct meta *m)
{
    WORD i, n;
    struct ev __far *e;
    m->name[sizeof(m->name) - 1] = 0;
    *P(SEL(m), DESC - 1) = 0;
    for (i = 0; i < m->nwin; i++) {
        n = *(U2 __far *)P(SEL(m), DESC + i * WDESC);
        if (n < 3 || n > WLEN || *P(SEL(m), DESC + i * WDESC + 1 + n)) return 0;
    }
    for (i = 0; i < m->nev; i++) {
        e = evp(m, i);
        if (e->mt > 10 || (e->win != NOWIN && e->win >= m->nwin)) return 0;
    }
    return 1;
}
/* anhaengen -> 0 gelesen, 1 nicht zu oeffnen, 2 falsch, 3 zu gross */
static WORD read_rec(const char *f)
{
    static BYTE hd[16];
    struct meta *m;
    WORD h, i, j, n, r = 0;
    GuiAnsiToOem(f, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h)) return 1;
    if (DosRead(h, hd, 16) != 16) r = 2;
    for (i = 0; i < 8 && !r; i++)
        if (hd[i] != magic[i]) r = 2;
    if (!r && *(U2 *)(hd + 10) != sizeof(struct meta)) r = 2;
    n = *(U2 *)(hd + 8);
    for (i = 0; i < n && !r; i++) {
        if (nmac == NMAC) { r = 3; break; }
        m = &mac[nmac];
        if (DosRead(h, m, sizeof(*m)) != sizeof(*m) || m->nwin > NWIN || !m->nev || m->nev > EVMAX) {
            r = 2;
            break;
        }
        j = DosAllocSeg(mbytes(m));
        if (FAPI_FAILED(j)) { r = 3; break; }
        SETSEL(m, j);
        if (!fio(h, SEL(m), 0, mbytes(m), 0) || !valid(m)) {
            DosFreeSeg(SEL(m));
            r = 2;
            break;
        }
        if ((m->key & 0xFF) == 0 || !(m->key & 0x600)) m->key = 0;
        for (j = 0; j < nmac; j++)      /* Kuerzel schon vergeben         */
            if (mac[j].key == m->key) m->key = 0;
        nmac++;
    }
    DosClose(h);
    return r;
}
static void clear(void)
{
    while (nmac) drop(nmac - 1);
}
#define FILT "Makros|*.REC|Alle Dateien|*.*"
static BOOL save_file(BYTE as)
{
    static char f[FAPI_PATHLEN], old[FAPI_PATHLEN];
    scopy(f, file, sizeof(f));
    if (as || !f[0])
        if (!GuiFileDialog(hmain, 1, "Makros speichern", FILT, f, sizeof(f)))
            return 0;
    scopy(old, file, sizeof(old));
    scopy(file, f, sizeof(file));
    if (!write_rec()) {
        scopy(file, old, sizeof(file));
        err("Die Datei l\xE4\xDFt sich nicht schreiben.");
        return 0;
    }
    dirty = 0;
    title();
    return 1;
}
static BOOL ask_save(void)              /* 0 = Abbrechen                  */
{
    short k;
    if (!dirty) return 1;
    k = GuiMessageBox(hmain, "Die \xC4nderungen speichern?", "Makrorecorder", MB_YESNOCANCEL | MB_ICONQUESTION);
    return k == IDNO || (k == IDYES && save_file(0));
}
static void open_file(const char *f, BYTE merge)
{
    static char g[FAPI_PATHLEN];
    WORD e;
    scopy(g, f, sizeof(g));
    if (!merge) clear();
    e = read_rec(g);
    if (e)
        err(e == 1 ? "Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen." :
            e == 2 ? "Die Datei enth\xE4lt keine Makros des Recorders oder ist besch\xE4" "digt." :
            "Kein Platz f\xFCr alle Makros.");
    if (merge)
        dirty = 1;
    else {
        scopy(file, e ? "" : g, sizeof(file));
        dirty = 0;
    }
    title();
    fill(0);
}

/* ---- Eigenschaften ---------------------------------------------------- */
#define DLG (WS_POPUP | WS_CAPTION | WS_SYSMENU)
#define CK (BS_AUTOCHECKBOX | WS_TABSTOP)
#define CB (CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP)
#define LT(x, y, cx, t) DlgItem(&d, x, y, cx, 9, 0xFFFF, SS_LEFT, "STATIC", t)
#define ED(x, y, cx, cy, id, st) DlgItem(&d, x, y, cx, cy, id, (st) | WS_BORDER | WS_TABSTOP, "EDIT", "")
#define D_NAME  20
#define D_KEY   21
#define D_SHIFT 22
#define D_CTRL  23
#define D_ALT   24
#define D_TO    25
#define D_SPEED 26
#define D_LOOP  27
#define D_NEST  28
#define D_MOUSE 29
#define D_REL   30
#define D_DESC  31
#define D_START 32                      /* 32-34 Aufnahme beenden         */

static BYTE tpl[1400];
static struct meta *dm;                 /* bearbeitetes Makro             */
static WORD didx;                       /* sein Platz, NMAC = neu         */
static char ddesc[DESC];
static WORD dmouse;

static void combo(HWND h, WORD id, const char *a, const char *b, const char *c, WORD sel)
{
    HWND x = GuiGetDlgItem(h, id);
    GuiSendMessageStr(x, CB_ADDSTRING, 0, a);
    GuiSendMessageStr(x, CB_ADDSTRING, 0, b);
    if (c) GuiSendMessageStr(x, CB_ADDSTRING, 0, c);
    GuiSendMessage(x, CB_SETCURSEL, sel, 0);
}
static WORD csel(HWND h, WORD id) { return (WORD)GuiSendMessage(GuiGetDlgItem(h, id), CB_GETCURSEL, 0, 0); }

/* gemeinsame Felder von Aufzeichnen, Eigenschaften und Vorgaben */
static void playfields(struct dlgb *d, short x, short y)
{
    DlgItem(d, x, y, 36, 9, 0xFFFF, SS_LEFT, "STATIC", "&In:");
    DlgItem(d, x + 38, y - 2, 92, 50, D_TO, CB, "COMBOBOX", "");
    DlgItem(d, x, y + 16, 36, 9, 0xFFFF, SS_LEFT, "STATIC", "&Tempo:");
    DlgItem(d, x + 38, y + 14, 92, 50, D_SPEED, CB, "COMBOBOX", "");
}
static void setplay(HWND h, WORD fl)
{
    combo(h, D_TO, "demselben Programm", "jedem Programm", 0, (fl & F_ANY) != 0);
    combo(h, D_SPEED, "schnell", "wie aufgezeichnet", 0, !(fl & F_FAST));
}
static WORD getplay(HWND h)
{
    return (csel(h, D_TO) ? F_ANY : 0) | (csel(h, D_SPEED) ? 0 : F_FAST);
}
static void recfields(struct dlgb *d, short x, short y)
{
    DlgItem(d, x, y, 36, 9, 0xFFFF, SS_LEFT, "STATIC", "&Maus:");
    DlgItem(d, x + 38, y - 2, 92, 60, D_MOUSE, CB, "COMBOBOX", "");
    DlgItem(d, x, y + 16, 36, 9, 0xFFFF, SS_LEFT, "STATIC", "Be&zug:");
    DlgItem(d, x + 38, y + 14, 92, 50, D_REL, CB, "COMBOBOX", "");
}
static void setrec(HWND h, WORD fl)
{
    combo(h, D_MOUSE, "Klicken und Ziehen", "alles", "nichts", pmouse);
    combo(h, D_REL, "Fenster", "Bildschirm", 0, (fl & F_SCREEN) != 0);
}

static long propproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i, k;
    HWND c;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        GuiSendMessage(GuiGetDlgItem(h, D_NAME), EM_LIMITTEXT, sizeof(dm->name) - 1, 0);
        GuiSendMessage(GuiGetDlgItem(h, D_DESC), EM_LIMITTEXT, DESC - 1, 0);
        GuiSetDlgItemText(h, D_NAME, dm->name);
        GuiSetDlgItemText(h, D_DESC, ddesc);
        c = GuiGetDlgItem(h, D_KEY);
        GuiSendMessageStr(c, CB_ADDSTRING, 0, "(keine)");
        for (i = k = 0; i < NKEY; i++) {
            vkname(key_at(i), line);
            GuiSendMessageStr(c, CB_ADDSTRING, 0, line);
            if (key_at(i) == (BYTE)dm->key) k = i + 1;
        }
        GuiSendMessage(c, CB_SETCURSEL, k, 0);
        GuiCheckDlgButton(h, D_SHIFT, (dm->key & 0x100) != 0);
        GuiCheckDlgButton(h, D_CTRL, !dm->key || (dm->key & 0x200));
        GuiCheckDlgButton(h, D_ALT, (dm->key & 0x400) != 0);
        setplay(h, dm->fl);
        GuiCheckDlgButton(h, D_LOOP, (dm->fl & F_LOOP) != 0);
        GuiCheckDlgButton(h, D_NEST, (dm->fl & F_NEST) != 0);
        if (didx == NMAC)
            setrec(h, dm->fl);
        return 1;
    case WM_COMMAND:
        if (wp == IDCANCEL) {
            GuiEndDialog(h, 0);
            return 1;
        }
        if (wp != IDOK)
            break;
        k = csel(h, D_KEY);
        if (k && k != 0xFFFF) {
            k = key_at(k - 1);
            if (GuiIsDlgButtonChecked(h, D_SHIFT)) k |= 0x100;
            if (GuiIsDlgButtonChecked(h, D_CTRL)) k |= 0x200;
            if (GuiIsDlgButtonChecked(h, D_ALT)) k |= 0x400;
            if (!(k & 0x600)) {
                GuiMessageBox(h, "Zum Tastenk\xFCrzel geh\xF6rt Strg oder Alt.", "Makrorecorder",
                              MB_OK | MB_ICONEXCLAMATION);
                return 1;
            }
            for (i = 0; i < nmac; i++)
                if (i != didx && mac[i].key == k) {
                    GuiMessageBox(h, "Dieses Tastenk\xFCrzel hat schon ein anderes Makro.",
                                  "Makrorecorder", MB_OK | MB_ICONEXCLAMATION);
                    return 1;
                }
        } else
            k = 0;
        GuiGetDlgItemText(h, D_NAME, line, sizeof(dm->name));
        if (!k && !line[0]) {
            GuiMessageBox(h, "Das Makro braucht einen Namen oder ein Tastenk\xFCrzel.",
                          "Makrorecorder", MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        scopy(dm->name, line, sizeof(dm->name));
        dm->key = k;
        GuiGetDlgItemText(h, D_DESC, ddesc, DESC);
        dm->fl = (BYTE)((dm->fl & F_SCREEN) | getplay(h) | (GuiIsDlgButtonChecked(h, D_LOOP) ? F_LOOP : 0) |
                 (GuiIsDlgButtonChecked(h, D_NEST) ? F_NEST : 0));
        if (didx == NMAC) {
            dmouse = csel(h, D_MOUSE);
            dm->fl = (BYTE)((dm->fl & ~F_SCREEN) | (csel(h, D_REL) ? F_SCREEN : 0));
        }
        GuiEndDialog(h, 1);
        return 1;
    }
    return 0;
}
static short prop(struct meta *m, WORD i)
{
    struct dlgb d;
    short y = i == NMAC ? 38 : 0;
    dm = m;
    didx = i;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 20, 14, 276, 134 + y,
             y ? "Makro aufzeichnen" : "Makroeigenschaften");
    LT(8, 7, 60, "&Name:");
    ED(8, 17, 206, 12, D_NAME, ES_AUTOHSCROLL);
    DlgItem(&d, 8, 34, 118, 48, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Tastenk\xFCrzel");
    DlgItem(&d, 14, 45, 60, 90, D_KEY, CB, "COMBOBOX", "");
    DlgItem(&d, 14, 64, 34, 11, D_CTRL, CK, "BUTTON", "&Strg");
    DlgItem(&d, 48, 64, 26, 11, D_ALT, CK, "BUTTON", "A&lt");
    DlgItem(&d, 76, 64, 48, 11, D_SHIFT, CK, "BUTTON", "&Umschalt");
    DlgItem(&d, 130, 34, 138, 60, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Wiedergabe");
    playfields(&d, 135, 46);
    DlgItem(&d, 135, 79, 48, 11, D_LOOP, CK, "BUTTON", "&Endlos");
    DlgItem(&d, 183, 79, 82, 11, D_NEST, CK, "BUTTON", "Ma&kros im Makro");
    if (y) {
        DlgItem(&d, 130, 96, 138, 42, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Aufzeichnung");
        recfields(&d, 135, 107);
    }
    LT(8, 86, 60, "&Beschreibung:");
    ED(8, 96, y ? 118 : 260, y ? 70 : 32, D_DESC, ES_MULTILINE | ES_AUTOVSCROLL);
    DlgItem(&d, 220, 6, 48, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", y ? "Starten" : "OK");
    DlgItem(&d, 220, 24, 48, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    return GuiDialogBox(tpl, d.n, hmain, propproc, 0);
}

static long prefproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        setplay(h, pfl);
        setrec(h, pfl);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL)
        GuiEndDialog(h, 0);
    if (m == WM_COMMAND && wp == IDOK) {
        pfl = getplay(h) | (csel(h, D_REL) ? F_SCREEN : 0);
        pmouse = csel(h, D_MOUSE);
        GuiEndDialog(h, 1);
    }
    return 0;
}
static void put_int(const char *key, WORD v)
{
    char b[8];
    *acc_num(b, v, 0) = 0;
    GuiWriteProfile("RECORDER.INI", "Recorder", key, b);
}
static void prefs(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 30, 30, 206, 82, "Vorgaben");
    playfields(&d, 8, 10);
    recfields(&d, 8, 46);
    DlgItem(&d, 150, 7, 48, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "OK");
    DlgItem(&d, 150, 25, 48, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (!GuiDialogBox(tpl, d.n, hmain, prefproc, 0))
        return;
    put_int("Flags", pfl);
    put_int("Mouse", pmouse);
}

/* ---- Aufzeichnen ------------------------------------------------------ */
static struct meta rm;                  /* entstehendes Makro, nwin = NWIN */
static WORD rwin;                       /* benutzte Fenster               */
static HWND rh[NWIN];                   /* zuletzt unter diesem Handle    */
static BYTE rec, rmouse, rbtn, rfull, asking;
static BYTE rfirst;                     /* noch kein Ereignis             */
static DWORD rt;

static BYTE win_id(HWND h)
{
    static char w[WLEN];
    WORD i, j, n;
    BYTE __far *p;
    if (!h) return NOWIN;
    for (i = 0; i < rwin; i++)
        if (rh[i] == h) return (BYTE)i;
    n = GuiJournalWindow(h, w, WLEN);
    if (n < 3 || n > WLEN) return NOWIN;
    for (i = 0; i < rwin; i++) {        /* gleiche Beschreibung           */
        p = P(SEL(&rm), DESC + i * WDESC);
        if (*(U2 __far *)p != n) continue;
        for (j = 0; j < n && p[2 + j] == (BYTE)w[j]; j++) ;
        if (j == n) {
            rh[i] = h;
            return (BYTE)i;
        }
    }
    if (rwin == NWIN) return NOWIN;
    p = P(SEL(&rm), DESC + rwin * WDESC);
    *(U2 __far *)p = n;
    fcpy(p + 2, (BYTE __far *)w, n);
    rh[rwin] = h;
    return (BYTE)rwin++;
}
static void rec_read(void)
{
    static GUIJOURNAL b[16];
    GUIJOURNAL *g;
    struct ev __far *e;
    WORD n, i;
    DWORD t;
    BYTE was;
    while ((n = GuiJournalRead(b, 16)) != 0)
        for (i = 0; i < n; i++) {
            g = &b[i];
            if (!rfirst) {
                rt = g->t;
                rfirst = 1;
            }
            if (g->msg != WM_KEYDOWN) {
                was = rbtn;
                rbtn = (BYTE)g->k;
                if (rmouse == 2 || (g->msg == WM_MOUSEMOVE && !rmouse && !g->k))
                    continue;
                /* Loslassen, dessen Druecken nicht dazugehoert */
                if (rmouse != 1 && g->msg != WM_MOUSEMOVE && !g->k && !was)
                    continue;
            }
            if (rm.nev == EVMAX) {
                if (!rfull) GuiPostMessage(hmain, WM_ENDREC, 0, 0);
                rfull = 1;
                continue;
            }
            e = evp(&rm, rm.nev++);
            e->mt = (BYTE)(g->msg == WM_KEYDOWN ? 0 : g->msg - 0x1FF);
            e->sh = (BYTE)g->sh;
            e->k = g->k;
            e->win = win_id(g->top);
            e->pad = 0;
            e->x = (short)g->pl;
            e->y = (short)g->ph;
            if (!(rm.fl & F_SCREEN) && e->win != NOWIN) {
                e->x -= g->ox;
                e->y -= g->oy;
            }
            t = g->t - rt;
            rt = g->t;
            e->t = t > 0xFFFFUL ? 0xFFFF : (U2)t;
        }
}
static void rec_go(void)
{
    rec = 1;
    rfirst = rbtn = 0;
    GuiSetWindowText(hmain, "Aufnahme\0");
    if (!GuiJournalRecord(hmain)) {
        rec = 0;
        DosFreeSeg(SEL(&rm));
        title();
        err("Es zeichnet schon ein anderes Programm auf.");
        return;
    }
    if (usemin)
        GuiShowWindow(hmain, SW_MINIMIZE);
}
static void rec_new(void)
{
    WORD i;
    if (nmac == NMAC) {
        err("Kein Platz f\xFCr weitere Makros.");
        return;
    }
    for (i = 0; i < sizeof(rm); i++) ((BYTE *)&rm)[i] = 0;
    rm.fl = (BYTE)pfl;
    ddesc[0] = 0;
    if (!prop(&rm, NMAC))
        return;
    rm.nwin = NWIN;
    i = DosAllocSeg(EVOFF(NWIN) + EVMAX * sizeof(struct ev));
    if (FAPI_FAILED(i)) {
        err("Zu wenig Speicher.");
        return;
    }
    SETSEL(&rm, i);
    rmouse = (BYTE)dmouse;
    rwin = 0;
    rfull = 0;
    rec_go();
}
static void rec_keep(void)              /* fertig: passend umkopieren     */
{
    WORD i;
    struct meta *m = &mac[nmac];
    if (!rm.nev) {
        DosFreeSeg(SEL(&rm));
        err("Es wurde nichts aufgezeichnet.");
        return;
    }
    fcpy((BYTE __far *)m, (BYTE __far *)&rm, sizeof(*m));
    m->nwin = rwin;
    i = DosAllocSeg(mbytes(m));
    if (FAPI_FAILED(i)) {
        DosFreeSeg(SEL(&rm));
        err("Zu wenig Speicher.");
        return;
    }
    SETSEL(m, i);
    fcpy(P(SEL(m), 0), (BYTE __far *)ddesc, DESC);
    fcpy(P(SEL(m), DESC), P(SEL(&rm), DESC), rwin * WDESC);
    for (i = 0; i < m->nev; i++)
        fcpy((BYTE __far *)evp(m, i), (BYTE __far *)evp(&rm, i), sizeof(struct ev));
    DosFreeSeg(SEL(&rm));
    nmac++;
    dirty = 1;
    fill(nmac - 1);
}
static long stopproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiCheckDlgButton(h, D_START, 1);
        if (rfull) GuiEnableWindow(GuiGetDlgItem(h, D_START + 1), 0);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        for (i = 0; i < 3 && !GuiIsDlgButtonChecked(h, D_START + i); i++) ;
        GuiEndDialog(h, wp == IDCANCEL && !rfull ? 2 : i + 1);
    }
    return 0;
}
static void play_stop(void);
static void rec_stop(void)
{
    struct dlgb d;
    short r;
    if (!rec || asking)
        return;
    asking = 1;
    play_stop();
    rec_read();
    GuiJournalRecord(0);
    title();
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 60, 50, 186, 64, "Makrorecorder");
    DlgItem(&d, 8, 8, 118, 11, D_START, BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, "BUTTON", "Makro &speichern");
    DlgItem(&d, 8, 23, 118, 11, D_START + 1, BS_AUTORADIOBUTTON, "BUTTON", "Aufzeichnung &fortsetzen");
    DlgItem(&d, 8, 38, 118, 11, D_START + 2, BS_AUTORADIOBUTTON, "BUTTON", "Aufzeichnung &verwerfen");
    DlgItem(&d, 130, 7, 48, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "OK");
    DlgItem(&d, 130, 25, 48, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (rfull)
        DlgItem(&d, 8, 53, 170, 9, 0xFFFF, SS_LEFT, "STATIC", "Das Makro ist voll.");
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiJournalFind("RECORDER\0Recorder\0", 19);          /* nach vorn      */
    r = GuiDialogBox(tpl, d.n, hmain, stopproc, 0);
    asking = 0;
    if (r == 2) {
        rec_go();
        return;
    }
    rec = 0;
    if (r == 1)
        rec_keep();
    else
        DosFreeSeg(SEL(&rm));
    GuiSetFocus(hlist);
}

/* ---- Abspielen -------------------------------------------------------- */
static BYTE play;
static WORD cur, pos, tries, sp;
static struct { WORD cur, pos; } stk[DEEP];
static short lx, ly;                    /* letztes Druecken (Tempo schnell) */
static WORD gap;

static void play_stop(void)
{
    if (!play) return;
    play = 0;
    GuiKillTimer(hmain, T_FIND);
    GuiJournalPlay(hmain, 0, 0);
}
static void play_err(const char *why, const char *what)
{
    play_stop();
    scopy(line, "Das Makro wurde abgebrochen.\n\n", sizeof(line));
    scat(line, why, sizeof(line));
    if (what) scat(line, what, sizeof(line));
    err(line);
}
static void feed(void)
{
    static GUIJOURNAL b[64];
    static char w[WLEN];
    GUIJOURNAL *g;
    struct meta *m;
    struct ev __far *e;
    BYTE __far *p;
    HWND top;
    WORD n, id, i;
    if (!play) return;
    for (;;) {
        m = &mac[cur];
        if (pos < m->nev) break;
        if (m->fl & F_LOOP)
            pos = 0;
        else if (sp) {
            cur = stk[--sp].cur;
            pos = stk[sp].pos;
        } else {
            play_stop();
            return;
        }
    }
    id = evp(m, pos)->win;
    if (id != NOWIN && !(m->fl & F_ANY)) {
        p = P(SEL(m), DESC + id * WDESC);
        n = *(U2 __far *)p;
        fcpy((BYTE __far *)w, p + 2, n);
        top = GuiJournalFind(w, n);
        if (!top) {
            if (++tries <= FIND_N) {
                GuiSetTimer(hmain, T_FIND, FIND_MS);
                return;
            }
            for (i = 0; w[i]; i++) ;    /* Programm, Klasse, Titel        */
            for (i++; w[i]; i++) ;
            play_err("Dieses Fenster ist nicht offen: ", w[i + 1] ? w + i + 1 : w);
            return;
        }
    } else
        top = GuiGetActiveWindow();
    tries = 0;
    GuiKillTimer(hmain, T_FIND);
    for (n = 0; n < 64 && pos < m->nev; ) {
        e = evp(m, pos);
        if (e->win != id) break;
        g = &b[n++];
        pos++;
        g->msg = e->mt ? e->mt + 0x1FF : WM_KEYDOWN;
        g->pl = e->x;
        g->ph = e->y;
        g->k = e->k;
        g->sh = e->sh;
        if (!(m->fl & F_SCREEN) && id != NOWIN) g->sh |= GJE_REL;
        g->top = top;
        g->t = e->t;
        if (m->fl & F_FAST) {
            g->t = 0;
            gap = gap + e->t < gap ? 0xFFFF : gap + e->t;
            if (e->mt == 2 || e->mt == 5 || e->mt == 8) {
                /* zweimal dieselbe Stelle, aber kein Doppelklick */
                if (gap > 500 && e->x - lx < 5 && lx - e->x < 5 && e->y - ly < 5 && ly - e->y < 5)
                    g->t = 550;
                lx = e->x;
                ly = e->y;
                gap = 0;
            }
        }
        if (!e->mt && (e->sh & (KBDSHIFT_CTRL | KBDSHIFT_ALT)))
            break;
    }
    if (!GuiJournalPlay(hmain, b, n))
        play_err("Es spielt schon ein anderes Programm ab.", 0);
}
static void run(WORD i)
{
    if (i >= nmac || asking)
        return;
    if (play) {                         /* Kuerzel aus einem Makro        */
        if ((mac[cur].fl & F_NEST) && sp < DEEP) {
            stk[sp].cur = cur;
            stk[sp++].pos = pos;
            cur = i;
            pos = 0;
        }
        return;
    }
    if (rec && !(rm.fl & F_NEST))
        return;
    if (!rec && (usemin || (mac[i].fl & F_ANY)) && !GuiIsIconic(hmain))
        GuiShowWindow(hmain, SW_MINIMIZE);
    play = 1;
    cur = i;
    pos = sp = tries = 0;
    lx = ly = -100;
    gap = 0xFFFF;
    feed();
}

/* ---- Fenster ---------------------------------------------------------- */
static WORD sel(void) { return (WORD)GuiSendMessage(hlist, LB_GETCURSEL, 0, 0); }

static void about(void)
{
    GuiAbout(hmain, "Makrorecorder", "Zeichnet Tasten und Maus auf und spielt sie ab.",
             GuiExtractIcon("RECORDER.EXE", 0));
}
static void command(WORD id)
{
    static char f[FAPI_PATHLEN];
    WORD i = sel();
    if (id == ID_NEW || id == ID_OPEN || id == ID_MERGE || id == ID_DEL)
        play_stop();                    /* das laufende Makro koennte weg */
    switch (id) {
    case ID_NEW:
        if (ask_save()) {
            clear();
            file[0] = dirty = 0;
            title();
            fill(0);
        }
        break;
    case ID_OPEN:
    case ID_MERGE:
        if (id == ID_OPEN && !ask_save())
            break;
        f[0] = 0;
        if (GuiFileDialog(hmain, 0, id == ID_OPEN ? "\xD6" "ffnen" : "Dazuladen", FILT, f, sizeof(f)))
            open_file(f, id == ID_MERGE);
        break;
    case ID_SAVE: save_file(0); break;
    case ID_SAVEAS: save_file(1); break;
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); break;
    case ID_RUN: run(i); break;
    case ID_RECORD: rec_new(); break;
    case ID_DEL:
        if (i < nmac && GuiMessageBox(hmain, "Das markierte Makro l\xF6schen?", "Makrorecorder",
                                      MB_YESNO | MB_ICONQUESTION) == IDYES) {
            drop(i);
            dirty = 1;
            fill(i);
        }
        break;
    case ID_PROP:
        if (i >= nmac) break;
        fcpy((BYTE __far *)ddesc, P(SEL(&mac[i]), 0), DESC);
        if (prop(&mac[i], i)) {
            fcpy(P(SEL(&mac[i]), 0), (BYTE __far *)ddesc, DESC);
            dirty = 1;
            fill(i);
        }
        break;
    case ID_KEYS:
        keys_on = !keys_on;
        hotkeys(keys_on);
        put_int("Shortcuts", keys_on);
        break;
    case ID_MIN:
        usemin = !usemin;
        put_int("Minimize", usemin);
        break;
    case ID_PREF: prefs(); break;
    case ID_INFO: about(); break;
    }
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD g;
    switch (m) {
    case WM_SIZE:
        if (hlist && wp != 1)
            GuiMoveWindow(hlist, -1, -1, LOWORD(lp) + 2, HIWORD(lp) + 2, 1);
        return 0;
    case WM_SETFOCUS:
        if (!GuiIsIconic(h)) GuiSetFocus(hlist);
        return 0;
    case 0x0013:                        /* WM_QUERYOPEN                   */
    case 0x0021:                        /* WM_MOUSEACTIVATE               */
    case 0x00A1:                        /* WM_NCLBUTTONDOWN               */
        if (rec && !asking) {           /* Klick auf den Recorder         */
            GuiPostMessage(h, WM_ENDREC, 0, 0);
            if (m == 0x0013) return 0;
        }
        break;
    case WM_ACTIVATE:                   /* Klick auf das Symbol: Maus     */
        if (wp && rec && !asking && GuiIsIconic(h)) {   /* steht darauf   */
            static RECT r;
            static POINT p;
            GuiGetWindowRect(h, &r);
            GuiGetCursorPos(&p);
            if (p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom)
                GuiSetTimer(h, T_END, 200);     /* erst nach dem Loslassen: */
        }                               /* sonst bliebe der Zugrahmen   */
        break;
    case WM_ENDREC:
        rec_stop();
        return 0;
    case WM_JOURNAL:
        if (wp == JN_DATA) rec_read();
        if (wp == JN_STOP) rec_stop();
        if (wp == JN_EMPTY) feed();
        if (wp == JN_BREAK && play) play_err("Strg+Untbr wurde gedr\xFC" "ckt.", 0);
        return 0;
    case WM_TIMER:
        if (wp == T_END && GuiGetKeyState(1) >= 0) {
            GuiKillTimer(h, T_END);
            rec_stop();
        }
        if (wp == T_FIND) {
            GuiKillTimer(h, T_FIND);
            feed();
        }
        return 0;
    case WM_HOTKEY:
        run(wp - 1);
        return 0;
    case WM_INITMENUPOPUP:
        g = sel() < nmac ? MF_ENABLED : MF_GRAYED;
        GuiEnableMenuItem(mmacro, ID_RUN, g);
        GuiEnableMenuItem(mmacro, ID_DEL, g);
        GuiEnableMenuItem(mmacro, ID_PROP, g);
        GuiCheckMenuItem(mopt, ID_KEYS, keys_on ? MF_CHECKED : 0);
        GuiCheckMenuItem(mopt, ID_MIN, usemin ? MF_CHECKED : 0);
        return 0;
    case WM_CONTEXTMENU:
        if (!rec) GuiContextMenu(h, 1, lp);
        return 0;
    case WM_COMMAND:
        if (rec) return 0;
        if (wp == ID_LIST) {
            if (HIWORD(lp) == LBN_DBLCLK) run(sel());
            return 0;
        }
        command(wp);
        return 0;
    case WM_QUERYENDSESSION:
        return ask_save();
    case WM_CLOSE:
        if (asking) return 0;
        if (rec) {
            GuiJournalRecord(0);
            rec = 0;
            DosFreeSeg(SEL(&rm));
        }
        play_stop();
        if (ask_save()) GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        hotkeys(0);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static HMENU popup(HMENU mb, const char *name)
{
    HMENU m = GuiCreatePopupMenu();
    GuiAppendMenu(mb, MF_POPUP, m, name);
    return m;
}
#define MI(m, id, t) GuiAppendMenu(m, MF_STRING, id, t)
#define MS(m) GuiAppendMenu(m, MF_SEPARATOR, 0, 0)

/* -h ^+F5: Makro mit diesem Kuerzel gleich starten (^ Strg, + Umschalt,
   % Alt; Taste als Zeichen, F1-F12 oder ihr Name) */
static WORD parse_key(const char *s)
{
    static char n[24], o[24];
    WORD k = 0, i;
    for (; *s == '^' || *s == '+' || *s == '%'; s++)
        k |= *s == '^' ? 0x200 : *s == '+' ? 0x100 : 0x400;
    GuiOemToAnsi(s, o);
    for (i = 0; i < NKEY; i++) {
        vkname(key_at(i), n);
        if (same(n, o)) return k | key_at(i);
    }
    return 0;
}

void main(void)
{
    static char args[FAPI_ARGLEN], a[128];
#ifdef FAPI32
    static int tab = 92;
#else
    static short tab = 92;
#endif
    HMENU mb, m;
    MSG msg;
    WORD key = 0, i;
    char *p;
    if (!GuiInit("RECORDER")) {
        puts("RECORDER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    pfl = GuiGetProfileInt("RECORDER.INI", "Recorder", "Flags", F_FAST) & (F_ANY | F_FAST | F_SCREEN);
    pmouse = GuiGetProfileInt("RECORDER.INI", "Recorder", "Mouse", 0);
    if (pmouse > 2) pmouse = 0;
    keys_on = GuiGetProfileInt("RECORDER.INI", "Recorder", "Shortcuts", 1) != 0;
    usemin = GuiGetProfileInt("RECORDER.INI", "Recorder", "Minimize", 1) != 0;
    GuiRegisterClass("Recorder", mainproc, 0, 6, 0, 0);
    mb = GuiCreateMenu();
    m = popup(mb, "&Datei");
    MI(m, ID_NEW, "&Neu");
    MI(m, ID_OPEN, "&\xD6" "ffnen...");
    MI(m, ID_SAVE, "&Speichern");
    MI(m, ID_SAVEAS, "Speichern &unter...");
    MI(m, ID_MERGE, "&Dazuladen...");
    MS(m);
    MI(m, ID_EXIT, "&Beenden");
    m = mmacro = popup(mb, "&Makro");
    MI(m, ID_RUN, "&Ausf\xFChren");
    MI(m, ID_RECORD, "Auf&zeichnen...");
    MI(m, ID_DEL, "&L\xF6schen\tEntf");
    MS(m);
    MI(m, ID_PROP, "&Eigenschaften...");
    m = mopt = popup(mb, "&Optionen");
    MI(m, ID_KEYS, "&Tastenk\xFCrzel");
    MI(m, ID_MIN, "&Symbol nach Programmstart");
    MS(m);
    MI(m, ID_PREF, "&Vorgaben...");
    m = popup(mb, "&Hilfe");
    GuiHelpMenu(m, HLP_RECORDER, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    MI(m, ID_INFO, "I&nfo...");
    hmain = GuiCreateWindow(0, "Recorder", "Makrorecorder", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            70, 60, 400, 240, 0, mb, 0);
    hlist = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_BORDER | 0x0100L |
                            LBS_NOTIFY | LBS_USETABSTOPS, -1, -1, 394, 200, hmain, ID_LIST, 0);
    GuiSendMessageBuf(hlist, LB_SETTABSTOPS, 1, &tab, sizeof(tab), 0);
    DosGetArgs(args);
    p = word(skip(args), a, sizeof(a));
    if (same(a, "-h") || same(a, "/h")) {
        p = word(skip(p), a, sizeof(a));
        key = parse_key(a);
        word(skip(p), a, sizeof(a));
    } else if (*skip(args) != '"')      /* ein Name, auch mit Leerzeichen */
        scopy(a, skip(args), sizeof(a));
    {
        RECT r;
        GuiShowWindow(hmain, key ? SW_MINIMIZE : SW_SHOWNORMAL);
        GuiGetClientRect(hmain, &r);
        if (!key)
            GuiMoveWindow(hlist, -1, -1, r.right + 2, r.bottom + 2, 1);
    }
    GuiUpdateWindow(hmain);
    if (a[0]) {
        GuiOemToAnsi(a, line);
        open_file(line, 0);
    } else
        fill(0);
    GuiSetFocus(hlist);
    for (i = 0; key && i < nmac; i++)
        if (mac[i].key == key) {
            run(i);
            break;
        }
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.hwnd == hlist && !rec) {
            if (msg.wParam == VK_RETURN) { command(ID_RUN); continue; }
            if (msg.wParam == VK_DELETE) { command(ID_DEL); continue; }
        }
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
