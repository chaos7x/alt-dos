/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Oeffnen und Speichern unter
 *
 * Aufgeteilt wie bei Windows 3.1: links Name, Dateien und Art, rechts Verzeichnis und
 * Laufwerk. Pfade innen in CP437, in den Feldern wie das Programm (ANSI oder CP437). */
#include "gi.h"

#define PL      (FAPI_PATHLEN + 4)
enum { NAME = 100, FILES, TYPE, PATH, DIRS, DRIVE };
static struct {
    char dir[PL], *file;
    const char *filter;
    int max, save, busy;
} g;

int gui_file_type;                      /* Zeile der Art, ab 1; 0 = die erste */
/* n-tes Stueck zwischen | in d; 0 = gibt es nicht */
static int piece(const char *s, int n, char *d, int max)
{
    int i = 0;
    for (; n && *s; s++)
        n -= *s == '|';
    if (n || !*s)
        return 0;
    for (; *s && *s != '|' && i < max - 1; s++)
        d[i++] = *s;
    d[i] = 0;
    return 1;
}
static int match(const char *p, const char *s)
{
    for (; *p && *p != ';'; p++, s++) {
        if (*p == '*') {
            if (p[1] == '.' && (p[2] == '*' || !p[2]) && (!p[2] || !p[3] || p[3] == ';'))
                return 1;               /* *.* */
            for (;; s++) {
                if (match(p + 1, s))
                    return 1;
                if (!*s)
                    return 0;
            }
        }
        if (!*s || (*p != '?' && upc(CHAR_IN(*p)) != upc(CHAR_IN(*s))))
            return 0;
    }
    return !*s;
}
static int wanted(const char *mask, const char *s)
{
    for (; *mask; mask++) {
        if (match(mask, s))
            return 1;
        while (*mask && *mask != ';')
            mask++;
        if (!*mask)
            break;
    }
    return 0;
}
static void full(const char *name, char *p)     /* name in CP437 zum ganzen Pfad */
{
    int n = 0;
    if (name[0] && name[1] == ':') {
        s_cpy(p, name, PL);
        return;
    }
    if (name[0] == '\\') {
        p[0] = g.dir[0];
        p[1] = ':';
        s_cpy(p + 2, name, PL - 2);
        return;
    }
    s_cpy(p, g.dir, PL);
    n = s_len(p);
    if (n && p[n - 1] != '\\' && n < PL - 1)
        p[n++] = '\\';
    s_cpy(p + n, name, PL - n);
}
static long to(HWND d, int id, unsigned m, unsigned wp, const char *s)
{
    return GuiSendMessageStr(GuiGetDlgItem(d, id), m, wp, s);
}
static void list(HWND d, const char *mask)
{
    struct fapi_dirent e;
    char t[260];
    unsigned h, r;
    HWND f = GuiGetDlgItem(d, FILES), v = GuiGetDlgItem(d, DIRS);
    send(f, WM_SETREDRAW, 0, 0);
    send(v, WM_SETREDRAW, 0, 0);
    send(f, LB_RESETCONTENT, 0, 0);
    send(v, LB_RESETCONTENT, 0, 0);
    for (r = DosFindFirst(g.dir, &h, &e); !r; r = DosFindNext(h, &e)) {
        if (e.attr & 0x0A || (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2]))))
            continue;                   /* versteckt, Bezeichnung, . und .. */
        GuiOemToAnsi(e.name, t);
        if (e.attr & 0x10)
            GuiSendMessageStr(v, LB_ADDSTRING, 0, t);
        else if (wanted(mask, e.name))
            GuiSendMessageStr(f, LB_ADDSTRING, 0, t);
    }
    DosFindClose(h);
    if (g.dir[3])
        GuiSendMessageStr(v, LB_INSERTSTRING, 0, "[..]");
    send(f, WM_SETREDRAW, 1, 0);
    send(v, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(f, 0, 1);
    GuiInvalidateRect(v, 0, 1);
    GuiOemToAnsi(g.dir, t);
    GuiSetDlgItemText(d, PATH, t);
}
static void mask_of(HWND d, char *m)    /* die gewaehlte Art */
{
    int i = (int)GuiSendDlgItemMessage(d, TYPE, CB_GETCURSEL, 0, 0);
    if (!piece(g.filter, 2 * (i < 0 ? 0 : i) + 1, m, 64))
        s_cpy(m, "*.*", 64);
}
static void show(HWND d)
{
    char m[64];
    mask_of(d, m);
    list(d, m);
}
static void drives(HWND d)
{
    struct fapi_fsinfo f;
    char t[8] = "c:";
    unsigned i;
    int n = 0;
    for (i = 0; i < 26; i++) {
        if (i > 1 && DosQFSInfo(i, &f))
            continue;                   /* Disketten immer anbieten, ohne sie anzufassen */
        t[0] = (char)('a' + i);
        to(d, DRIVE, CB_ADDSTRING, 0, t);
        if (upc(g.dir[0]) == (int)('A' + i))
            GuiSendDlgItemMessage(d, DRIVE, CB_SETCURSEL, (WORD)n, 0);
        n++;
    }
}
static int set_dir(HWND d, const char *p)       /* 0 = gibt es nicht */
{
    struct fapi_dirent e;
    struct fapi_fsinfo f;
    char t[PL];
    int n;
    s_cpy(t, p, sizeof t);
    n = s_len(t);
    while (n > 3 && t[n - 1] == '\\')
        t[--n] = 0;
    if (n > 3 ? DosQPathInfo(t, &e) || !(e.attr & 0x10) : DosQFSInfo((unsigned)upc(t[0]) - 'A', &f))
        return 0;
    s_cpy(g.dir, t, sizeof g.dir);
    if (d)
        show(d);
    return 1;
}
static void up(HWND d)
{
    char t[PL];
    int n;
    s_cpy(t, g.dir, sizeof t);
    for (n = s_len(t); n > 3 && t[n - 1] != '\\'; n--)
        ;
    t[n > 3 ? n - 1 : 3] = 0;
    set_dir(d, t);
}
static void into(HWND d)                /* das gewaehlte Verzeichnis */
{
    char t[260], p[PL];
    int i = (int)GuiSendDlgItemMessage(d, DIRS, LB_GETCURSEL, 0, 0);
    if (i < 0)
        return;
    to(d, DIRS, LB_GETTEXT, (WORD)i, t);
    if (t[0] == '[') {
        up(d);
        return;
    }
    GuiAnsiToOem(t, t);
    full(t, p);
    set_dir(d, p);
}
static void done(HWND d)
{
    struct fapi_dirent e;
    char t[PL], p[PL], m[64];
    int i, k, dot = 0;
    unsigned r;
    GuiGetDlgItemText(d, NAME, t, sizeof t);
    for (i = s_len(t); i && t[i - 1] == ' ';)
        t[--i] = 0;
    if (!*t) {
        into(d);
        return;
    }
    GuiAnsiToOem(t, t);
    for (i = 0; t[i]; i++)
        if (t[i] == '*' || t[i] == '?') {       /* neues Muster */
            for (k = i; k && t[k - 1] != '\\' && t[k - 1] != ':'; k--)
                ;
            s_cpy(m, t + k, sizeof m);
            t[k] = 0;
            if (k) {
                full(t, p);
                if (!set_dir(0, p))
                    break;
            }
            list(d, m);
            return;
        }
    full(t, p);
    r = DosQPathInfo(p, &e);
    if ((!r && e.attr & 0x10) || (p[2] == '\\' && !p[3])) {
        if (set_dir(d, p))
            GuiSetDlgItemText(d, NAME, "");
        return;
    }
    for (i = 0; p[i]; i++)
        dot = p[i] == '\\' ? 0 : p[i] == '.' ? 1 : dot;
    if (r && !dot) {                    /* Endung der Art anhaengen */
        mask_of(d, m);
        if (m[0] == '*' && m[1] == '.' && m[2] != '*') {
            for (k = 1; m[k] && m[k] != ';' && i < PL - 1; k++)
                p[i++] = m[k];
            p[i] = 0;
            r = DosQPathInfo(p, &e);
        }
    }
    GuiOemToAnsi(p, p);
    if (g.save ? !r : r) {
        char b[PL + 60];
        s_cpy(b, p, PL);
        i = s_len(b);
        s_cpy(b + i, own(g.save ? "\ngibt es schon. Ersetzen?" : "\nDatei nicht gefunden."), 60);
        if (GuiMessageBox(d, b, g.save ? "Speichern" : own("Öffnen"),
                          g.save ? MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2
                                 : MB_OK | MB_ICONEXCLAMATION) != IDYES)
            return;
    }
    if (s_len(p) >= g.max)
        return;
    s_cpy(g.file, p, g.max);
    gui_file_type = (int)GuiSendDlgItemMessage(d, TYPE, CB_GETCURSEL, 0, 0) + 1;
    GuiEndDialog(d, 1);
}
static long proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    char t[260];
    unsigned what = HIWORD(lp);
    int i;
    if (m == WM_INITDIALOG) {
        for (i = 0; piece(g.filter, 2 * i, t, sizeof t); i++)
            to(d, TYPE, CB_ADDSTRING, 0, t);
        GuiSendDlgItemMessage(d, TYPE, CB_SETCURSEL, gui_file_type ? (WORD)gui_file_type - 1 : 0, 0);
        drives(d);
        show(d);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    switch (wp) {
    case IDCANCEL:
        GuiEndDialog(d, 0);
        return 1;
    case IDOK:
        if (GuiGetFocus() == GuiGetDlgItem(d, DIRS))
            into(d);
        else
            done(d);
        return 1;
    case FILES:
        if (what == LBN_SELCHANGE || what == LBN_DBLCLK) {
            i = (int)GuiSendDlgItemMessage(d, FILES, LB_GETCURSEL, 0, 0);
            if (i >= 0) {
                to(d, FILES, LB_GETTEXT, (WORD)i, t);
                GuiSetDlgItemText(d, NAME, t);
                if (what == LBN_DBLCLK)
                    done(d);
            }
        }
        return 1;
    case DIRS:
        if (what == LBN_DBLCLK)
            into(d);
        return 1;
    case TYPE:
        if (what == CBN_SELCHANGE)
            show(d);
        return 1;
    case DRIVE:
        if (what == CBN_SELCHANGE && !g.busy) {
            char p[4] = "C:\\";
            i = (int)GuiSendDlgItemMessage(d, DRIVE, CB_GETCURSEL, 0, 0);
            if (i < 0)
                return 1;
            to(d, DRIVE, CB_GETLBTEXT, (WORD)i, t);
            p[0] = (char)upc(t[0]);
            if (!set_dir(d, p)) {
                GuiMessageBox(d, "Das Laufwerk ist nicht bereit.", "Laufwerk",
                              MB_OK | MB_ICONEXCLAMATION);
                g.busy = 1;
                t[0] = (char)(g.dir[0] | 32);
                t[1] = ':';
                t[2] = 0;
                to(d, DRIVE, CB_SELECTSTRING, (WORD)-1, t);
                g.busy = 0;
            }
        }
        return 1;
    }
    return 0;
}
BOOL GuiFileDialog(HWND owner, BOOL save, const char *title, const char *filter, char *file, WORD n)
{
    char f[PL];
    int i, k;
    HWND d;
    g.file = file;
    g.max = (int)n;
    g.filter = filter;
    g.save = save & 1;
    s_cpy(f, plain(file), sizeof f);
    for (i = k = 0; f[i]; i++)
        if (f[i] == '\\')
            k = i + 1;
    if (k) {                            /* Vorgabe mit Verzeichnis */
        char c = f[k > 3 ? k - 1 : k];
        f[k > 3 ? k - 1 : k] = 0;
        set_dir(0, f);
        f[k > 3 ? k - 1 : k] = c;
    }
    if (!g.dir[0] && DosQCurDir(g.dir))
        s_cpy(g.dir, "C:\\", sizeof g.dir);
    GuiOemToAnsi(f, f);
    d = dlg_shell(title, 480, 250, owner, proc);
    if (!d)
        return 0;
    GuiCreateChild("STATIC", "Datei&name:", WS_VISIBLE, 12, 10, 180, 16, d, 0xFFFF);
    GuiCreateChild("EDIT", f + k, WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 12, 28, 180, 22, d, NAME);
    GuiCreateChild("LISTBOX", "", WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_SORT,
                   12, 56, 180, 136, d, FILES);
    GuiCreateChild("STATIC", own("Datei&format:"), WS_VISIBLE, 12, 200, 180, 16, d, 0xFFFF);
    GuiCreateChild("COMBOBOX", "", WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 12, 218, 180, 110,
                   d, TYPE);
    GuiCreateChild("STATIC", "&Verzeichnisse:", WS_VISIBLE, 206, 10, 160, 16, d, 0xFFFF);
    GuiCreateChild("STATIC", "", WS_VISIBLE | SS_NOPREFIX, 206, 30, 160, 16, d, PATH);
    GuiCreateChild("LISTBOX", "", WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_SORT,
                   206, 56, 160, 136, d, DIRS);
    GuiCreateChild("STATIC", "&Laufwerke:", WS_VISIBLE, 206, 200, 160, 16, d, 0xFFFF);
    GuiCreateChild("COMBOBOX", "", WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 206, 218, 160, 110,
                   d, DRIVE);
    GuiCreateChild("BUTTON", "OK", WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 380, 12, 88, 26, d, IDOK);
    GuiCreateChild("BUTTON", "Abbrechen", WS_VISIBLE | WS_TABSTOP, 380, 44, 88, 26, d, IDCANCEL);
    i = dlg_modal(d, owner, 0) == 1;
    k = gui_file_type;
    gui_file_type = 0;
    return i ? k ? k : 1 : 0;
}
