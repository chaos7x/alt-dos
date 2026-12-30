/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * REGEDIT.EXE in der Oberflaeche (docs/REGEDIT.md, Stufe 3): Fenster mit
 * Schluesselbaum links und Werten rechts, Menues und Dialoge. Eigener
 * Entwurf im Stil der uebrigen GUI-Programme; Kern (Baum, Werte, Suchen)
 * aus task_regedit.c (regedit.h). Texte ANSI (rc_oem(0)).
 *
 * Tasten wie im Textmodus: Eingabe/F4 aendern bzw. auf-/zuklappen,
 * Pfeil rechts/links und +/- im Baum, Tab wechselt die Seite, F2
 * umbenennen, F3 weitersuchen, Strg+F suchen, F5 aktualisieren, F6 neue
 * Zeichenfolge, F7 neuer Schluessel, Entf/F8 loeschen. Die Tasten werden
 * in der eigenen Nachrichtenschleife abgefangen wie Zugriffstasten.
 */
#define FAPI_NO_IMPL
#include <i86.h>
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#include "regedit.h"

#define ID_TREE   100
#define ID_VALS   101
#define ID_STAT   102
#define ID_TEXT   10

enum { C_IMPORT = 200, C_EXPORT, C_EXPALL, C_QUIT, C_EDIT, C_NEWKEY, C_NEWSZ,
       C_NEWEXP, C_NEWMULTI, C_NEWDW, C_NEWQW, C_NEWBIN, C_DEL, C_REN,
       C_RELOAD, C_FIND, C_NEXT, C_ABOUT };

#ifndef WM_SETREDRAW
#define WM_SETREDRAW 0x000B
#endif
#define LBS_USETABSTOPS 0x0080L
#define LBS_NOINTEGRALHEIGHT 0x0100L
#define LB_SETTABSTOPS (WM_USER + 19)
#define VK_INSERT 0x2D
#define WS_EX_CLIENTEDGE 0

static HWND hmain, htree, hvals, hstat;
static unsigned tcur, vnode = 0xFFFF;
static char row[200], tb[RE_PATH], nb[RE_NAME], fnd[80];
static const char cap[] = "Registrierungs-Editor";
#define FILTER "Registrierungsdateien (*.REG)|*.REG|Alle Dateien|*.*"

/* ---- Listen ---------------------------------------------------------- */
static void tree_row(unsigned i)
{
    unsigned k = 0, j, d = re_node[i].depth * 3;
    const char __far *s = re_nm(i);
    if (d > 60)
        d = 60;
    for (j = 0; j < d; j++)
        row[k++] = ' ';
    row[k++] = re_node[i].fl & RN_OPEN ? '-' : re_node[i].fl & RN_KIDS ? '+' : ' ';
    row[k++] = ' ';
    for (j = 0; s[j] && k < sizeof(row) - 3; j++)
        row[k++] = s[j];
    if (re_node[i].fl & RN_LINK) {
        row[k++] = ' ';
        row[k++] = '\xBB';              /* Verweis                       */
    }
    row[k] = 0;
}

static void tree_fill(void)
{
    unsigned i;
    GuiSendMessage(htree, WM_SETREDRAW, 0, 0);
    GuiSendMessage(htree, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < re_nn; i++) {
        tree_row(i);
        GuiSendMessageStr(htree, LB_ADDSTRING, 0, row);
    }
    GuiSendMessage(htree, LB_SETCURSEL, tcur, 0);
    GuiSendMessage(htree, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(htree, 0, 1);
}

static void tree_set(unsigned i)        /* eine Zeile neu                */
{
    tree_row(i);
    GuiSendMessage(htree, LB_DELETESTRING, i, 0);
    GuiSendMessageStr(htree, LB_INSERTSTRING, i, row);
}

/* RE_NOTABS: Listenfelder ohne Tabstopps (GUI von 5.x vor dem
   GUI-Rueckport, LB_SETTABSTOPS meldet dort nur Erfolg) */
#ifdef RE_NOTABS
static int tabs_ok = 0;
#else
static int tabs_ok = 1;
#endif

static unsigned sep(char *row, unsigned k)  /* Spaltentrenner */
{
    if (tabs_ok)
        row[k++] = '\t';
    else {
        row[k++] = ' ';
        row[k++] = ' ';
        row[k++] = ' ';
    }
    row[k] = 0;
    return k;
}

static void vals_fill(void)
{
    unsigned i;
    int sel = (int)GuiSendMessage(hvals, LB_GETCURSEL, 0, 0);
    if (vnode != tcur) {
        re_vload(tcur);
        vnode = tcur;
        sel = 0;
    }
    GuiSendMessage(hvals, WM_SETREDRAW, 0, 0);
    GuiSendMessage(hvals, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < re_nv; i++) {
        unsigned k;
        if (!i)
            scopy(row, "(Standard)", sizeof(row));
        else
            re_fname((char __far *)re_vn(i), row, 60);
        k = slen(row);
        k = sep(row, k);
        re_type(re_val[i].type, row + k);
        k = slen(row);
        k = sep(row, k);
        re_fname((char __far *)re_vt(i), row + k, sizeof(row) - k);
        GuiSendMessageStr(hvals, LB_ADDSTRING, 0, row);
    }
    if (sel < 0 || sel >= (int)re_nv)
        sel = 0;
    GuiSendMessage(hvals, LB_SETCURSEL, sel, 0);
    GuiSendMessage(hvals, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(hvals, 0, 1);
    re_path(tcur, tb);
    GuiSetWindowText(hstat, tb);
}

static unsigned vcur(void)
{
    int s = (int)GuiSendMessage(hvals, LB_GETCURSEL, 0, 0);
    return s < 0 ? 0 : (unsigned)s;
}

static void select_val(const char *vn)
{
    int v = re_vfind(vn);
    if (v >= 0)
        GuiSendMessage(hvals, LB_SETCURSEL, v, 0);
}

static void go(unsigned n)              /* Baum neu, Knoten n waehlen    */
{
    tcur = n;
    vnode = 0xFFFF;
    tree_fill();
    vals_fill();
}

static void toggle(unsigned i)
{
    unsigned n0 = re_nn, k;
    if (re_node[i].fl & RN_OPEN) {
        re_collapse(i);
        GuiSendMessage(htree, WM_SETREDRAW, 0, 0);
        for (k = n0 - re_nn; k; k--)
            GuiSendMessage(htree, LB_DELETESTRING, i + 1, 0);
    } else {
        if (re_expand(i)) {
            GuiMessageBox(hmain, "Der Schl\xFCssel l\xE4\xDFt sich nicht \xF6" "ffnen.", cap,
                          MB_OK | MB_ICONEXCLAMATION);
            return;
        }
        GuiSendMessage(htree, WM_SETREDRAW, 0, 0);
        for (k = i + 1; k < i + 1 + (re_nn - n0); k++) {
            tree_row(k);
            GuiSendMessageStr(htree, LB_INSERTSTRING, k, row);
        }
    }
    tree_set(i);
    GuiSendMessage(htree, LB_SETCURSEL, i, 0);
    GuiSendMessage(htree, WM_SETREDRAW, 1, 0);
    GuiInvalidateRect(htree, 0, 1);
}

/* ---- Meldungen ------------------------------------------------------- */
static void error(long e, const char *what)
{
    static char m[RE_PATH + 80];
    scopy(m, what, sizeof(m));
    scat(m, "\r\n\r\n", sizeof(m));
    scat(m, e == ERROR_SERVICE_NOT_ACTIVE ? "Der Dienst REGSRV antwortet nicht." :
            e == ERROR_FILE_NOT_FOUND ? "Nicht gefunden." :
            e == ERROR_ACCESS_DENIED ? "Zugriff verweigert." :
            e == ERROR_ALREADY_EXISTS ? "Der Name ist schon vergeben." :
            e == ERROR_BADKEY ? "Ung\xFCltiger Name." :
            e == ERROR_OUTOFMEMORY ? "Zu wenig Speicher." :
            e == ERROR_INVALID_PARAMETER ? "Ung\xFCltige Eingabe." : "Fehler.", sizeof(m));
    GuiMessageBox(hmain, m, cap, MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Mehrzeiliger Dialog (RE_EDIT, Zeilen mit \n) -------------------- */
static const char *ml_hint;
static long ml_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    HWND e = GuiGetDlgItem(h, ID_TEXT);
    (void)lp;
    if (m == WM_INITDIALOG) {
        unsigned i = 0, k;
        GuiSetDlgItemText(h, 11, ml_hint);
        GuiSendMessage(e, EM_LIMITTEXT, RE_EMAX - 1, 0);
        while (RE_EDIT[i]) {            /* in Stuecken, \n -> \r\n       */
            for (k = 0; RE_EDIT[i] && k < sizeof(row) - 3; i++) {
                if (RE_EDIT[i] == '\n')
                    row[k++] = '\r';
                row[k++] = RE_EDIT[i];
            }
            row[k] = 0;
            GuiSendMessageStr(e, EM_REPLACESEL, 0, row);
        }
        GuiSendMessage(e, EM_SETSEL, 0, 0);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            unsigned o = 0, r;
            do {
                r = GuiGetTextPart(e, o, row, sizeof(row));
                if (o + r >= RE_EMAX)
                    r = RE_EMAX - 1 - o;
                for (m = 0; m < r; m++)
                    RE_EDIT[o + m] = row[m];
                o += r;
            } while (r == sizeof(row) && o < RE_EMAX - 1);
            RE_EDIT[o] = 0;
        }
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

static int medit(const char *title, const char *hint)
{
    static BYTE t[500];
    struct dlgb d;
    ml_hint = hint;
    DlgBegin(&d, t, sizeof(t), WS_POPUP | WS_CAPTION | WS_SYSMENU, 40, 30, 260, 160, title);
    DlgItem(&d, 8, 6, 244, 10, 11, SS_LEFT, "STATIC", "");
    DlgItem(&d, 8, 18, 244, 116, ID_TEXT, ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
            ES_WANTRETURN | WS_VSCROLL | WS_HSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 76, 140, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 134, 140, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    return GuiDialogBox(t, d.n, hmain, ml_proc, 0) == IDOK;
}

/* ---- Befehle --------------------------------------------------------- */
static int is_strt(DWORD t) { return t == REG_SZ || t == REG_EXPAND_SZ; }

static void edit_val(unsigned v)
{
    DWORD t;
    unsigned n;
    long e;
    char vn[RE_NAME];
    if (v >= re_nv)
        return;
    re_fname((char __far *)re_vn(v), vn, sizeof(vn));
    if (!re_val[v].set) {
        t = REG_SZ;
        n = 0;
    } else if ((e = re_load_val(tcur, vn, &t, &n)) != 0) {
        error(e, v ? vn : "(Standard)");
        return;
    }
    if (t == REG_LINK) {
        GuiMessageBox(hmain, "Verweise lassen sich hier nicht \xE4ndern.", cap,
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!re_fits(t, n)) {
        GuiMessageBox(hmain, "Der Wert ist zu lang zum Bearbeiten.", cap,
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    re_d2t(t, n, RE_EDIT, RE_EMAX);
    for (;;) {
        unsigned l = 0;
        while (RE_EDIT[l])
            l++;
        scopy(row, v ? vn : "(Standard)", 80);  /* ml_proc benutzt row   */
        if ((is_strt(t) && l < RE_PATH - 1 && !re_lines()) || t == REG_DWORD || t == REG_QWORD) {
            re_fname(RE_EDIT, tb, sizeof(tb));
            if (!GuiInputBox(hmain, row, is_strt(t) ? "Wert:" :
                             "Wert (0x... hexadezimal, sonst dezimal):", tb, sizeof(tb)))
                return;
            for (l = 0; tb[l]; l++)
                RE_EDIT[l] = tb[l];
            RE_EDIT[l] = 0;
        } else if (!medit(row, t == REG_MULTI_SZ ? "Eine Zeichenfolge je Zeile:" :
                          is_strt(t) ? "Wert:" : "Bytes hexadezimal (00 1F A0 ...):"))
            return;
        if (!re_t2d(t, RE_EDIT, &n))
            break;
        error(ERROR_INVALID_PARAMETER, row);
    }
    if ((e = re_store_val(tcur, vn, t, n)) != 0)
        error(e, row);
    vnode = 0xFFFF;
    vals_fill();
    select_val(vn);
}

static void new_val(DWORD t)
{
    unsigned n;
    long e;
    HKEY_T h;
    DWORD tt;
    re_newname(tcur, 0, nb);
    if (!GuiInputBox(hmain, "Neuer Wert", "Name:", nb, sizeof(nb)) || !nb[0])
        return;
    if (!re_open(tcur, 0, &h) && !rc_query(h, nb, &tt, 0, 0)) {
        error(ERROR_ALREADY_EXISTS, nb);
        return;
    }
    re_t2d(t, (t == REG_DWORD || t == REG_QWORD) ? "0" : "", &n);
    if ((e = re_store_val(tcur, nb, t, n)) != 0) {
        error(e, nb);
        return;
    }
    vnode = 0xFFFF;
    vals_fill();
    select_val(nb);
    GuiSetFocus(hvals);
    edit_val(vcur());
}

static void new_key(void)
{
    HKEY_T h, c;
    long e;
    re_newname(tcur, 1, nb);
    if (!GuiInputBox(hmain, "Neuer Schl\xFCssel", "Name:", nb, sizeof(nb)) || !nb[0])
        return;
    if ((e = re_open(tcur, 0, &h)) != 0 || (e = rc_create(h, nb, 0, 0, &c, 0)) != 0) {
        error(e, nb);
        return;
    }
    re_path(tcur, tb);
    scat(tb, "\\", sizeof(tb));
    scat(tb, nb, sizeof(tb));
    re_reload(tcur);
    go(re_goto(tb));
    GuiSetFocus(htree);
}

static int in_vals(void) { return GuiGetFocus() == hvals; }

static void do_delete(void)
{
    long e;
    if (!in_vals()) {
        unsigned p;
        if (!re_node[tcur].depth) {
            GuiMessageBox(hmain, "Hauptschl\xFCssel lassen sich nicht l\xF6schen.", cap,
                          MB_OK | MB_ICONINFORMATION);
            return;
        }
        re_fname((char __far *)re_nm(tcur), nb, sizeof(nb));
        scopy(tb, "Schl\xFCssel \"", sizeof(tb));
        scat(tb, nb, sizeof(tb));
        scat(tb, "\" samt allen Unterschl\xFCsseln l\xF6schen?", sizeof(tb));
        if (GuiMessageBox(hmain, tb, cap, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        if ((e = re_del_key(tcur)) != 0) {
            error(e, nb);
            return;
        }
        p = re_parent(tcur);
        re_reload(p);
        go(p);
    } else {
        HKEY_T h;
        unsigned v = vcur();
        if (v >= re_nv || !re_val[v].set)
            return;
        re_fname((char __far *)re_vn(v), nb, sizeof(nb));
        scopy(tb, "Wert \"", sizeof(tb));
        scat(tb, v ? nb : "(Standard)", sizeof(tb));
        scat(tb, "\" l\xF6schen?", sizeof(tb));
        if (GuiMessageBox(hmain, tb, cap, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        if ((e = re_open(tcur, 0, &h)) != 0 || (e = rc_delval(h, nb)) != 0)
            error(e, nb);
        vnode = 0xFFFF;
        vals_fill();
    }
}

static void do_rename(void)
{
    long e;
    if (!in_vals()) {
        HKEY_T rk;
        const char __far *rest;
        unsigned p;
        if (!re_node[tcur].depth)
            return;
        re_fname((char __far *)re_nm(tcur), nb, sizeof(nb));
        if (!GuiInputBox(hmain, "Schl\xFCssel umbenennen", "Neuer Name:", nb, sizeof(nb)) || !nb[0])
            return;
        re_path(tcur, tb);
        rc_root(tb, &rk, &rest);
        if ((e = rc_rename(rk, rest, nb)) != 0) {
            error(e, nb);
            return;
        }
        p = re_parent(tcur);
        re_path(p, tb);
        scat(tb, "\\", sizeof(tb));
        scat(tb, nb, sizeof(tb));
        re_reload(p);
        go(re_goto(tb));
    } else {
        static char old[RE_NAME];
        unsigned v = vcur();
        if (!v || v >= re_nv)
            return;
        re_fname((char __far *)re_vn(v), old, sizeof(old));
        scopy(nb, old, sizeof(nb));
        if (!GuiInputBox(hmain, "Wert umbenennen", "Neuer Name:", nb, sizeof(nb)) || !nb[0])
            return;
        if (same(nb, old) && slen(nb) == slen(old))
            return;
        if ((e = re_ren_val(tcur, old, nb)) != 0) {
            error(e, nb);
            return;
        }
        vnode = 0xFFFF;
        vals_fill();
        select_val(nb);
    }
}

static void refresh(void)
{
    unsigned i, o = 0, l, n;
    static char cur[RE_PATH];
    re_path(tcur, cur);
    for (i = 0; i < re_nn; i++)
        if (re_node[i].fl & RN_OPEN) {
            re_path(i, tb);
            l = slen(tb) + 1;
            if (o + l >= RE_EMAX)
                break;
            for (n = 0; n < l; n++)
                RE_EDIT[o + n] = tb[n];
            o += l;
        }
    re_roots();
    for (i = 0; i < o; i += l) {
        re_fname(RE_EDIT + i, tb, sizeof(tb));
        l = slen(tb) + 1;
        re_expand(re_goto(tb));
    }
    go(re_goto(cur));
}

static void do_import(void)
{
    DWORD n;
    long e;
    tb[0] = 0;
    if (!GuiFileDialog(hmain, 0, "Registrierung importieren", FILTER, tb, sizeof(tb)) || !tb[0])
        return;
    if ((e = rc_import(tb, &n)) != 0) {
        error(e, tb);
        return;
    }
    refresh();
    scat(tb, "\r\n\r\nwurde in die Registrierung eingetragen.", sizeof(tb));
    GuiMessageBox(hmain, tb, cap, MB_OK | MB_ICONINFORMATION);
}

static void do_export(int all)
{
    HKEY_T h = HKEY_ROOT_NT;
    long e;
    scopy(tb, "EXPORT.REG", sizeof(tb));
    if (!GuiFileDialog(hmain, 1, all ? "Alles exportieren" : "Zweig exportieren", FILTER,
                       tb, sizeof(tb)) || !tb[0])
        return;
    if (!all && (e = re_open(tcur, 0, &h)) != 0) {
        error(e, "Exportieren");
        return;
    }
    if ((e = rc_export(h, tb)) != 0)
        error(e, tb);
}

static int no_brk(void) { return 0; }

static void do_find(int again)
{
    static char vn[RE_NAME];
    int r;
    unsigned v = vcur();
    if (!again || !fnd[0])
        if (!GuiInputBox(hmain, "Suchen", "Suchen nach (Schl\xFCssel, Wertnamen, Zeichenfolgen):",
                         fnd, sizeof(fnd)) || !fnd[0])
            return;
    re_path(tcur, nb);
    scopy(row, nb, sizeof(row));
    if (in_vals() && v < re_nv)
        re_fname((char __far *)re_vn(v), vn, sizeof(vn));
    {
        static char path[RE_PATH], from[RE_PATH], fv[RE_NAME];
        re_path(tcur, from);
        scopy(fv, vn, sizeof(fv));
        r = re_search(fnd, from, in_vals() && v < re_nv ? fv : 0, path, vn, no_brk);
        if (r <= 0) {
            GuiMessageBox(hmain, "Die Suche ist am Ende der Registrierung angekommen.", cap,
                          MB_OK | MB_ICONINFORMATION);
            return;
        }
        go(re_goto(path));
    }
    if (vn[0]) {
        select_val(vn);
        GuiSetFocus(hvals);
    } else
        GuiSetFocus(htree);
}

static void command(WORD c)
{
    switch (c) {
    case C_IMPORT: do_import(); break;
    case C_EXPORT: do_export(0); break;
    case C_EXPALL: do_export(1); break;
    case C_QUIT:   GuiDestroyWindow(hmain); break;
    case C_EDIT:
        if (in_vals())
            edit_val(vcur());
        else
            toggle(tcur);
        break;
    case C_NEWKEY: new_key(); break;
    case C_NEWSZ:  new_val(REG_SZ); break;
    case C_NEWEXP: new_val(REG_EXPAND_SZ); break;
    case C_NEWMULTI: new_val(REG_MULTI_SZ); break;
    case C_NEWDW:  new_val(REG_DWORD); break;
    case C_NEWQW:  new_val(REG_QWORD); break;
    case C_NEWBIN: new_val(REG_BINARY); break;
    case C_DEL:    do_delete(); break;
    case C_REN:    do_rename(); break;
    case C_RELOAD: refresh(); break;
    case C_FIND:   do_find(0); break;
    case C_NEXT:   do_find(1); break;
    case C_ABOUT:
        GuiMessageBox(hmain, "AT-DOS Registrierungs-Editor\r\n\r\nBearbeitet die "
                      "Registrierung \xFC" "ber den Dienst REGSRV.\r\nREGEDIT /T zeigt "
                      "dasselbe im Textmodus.", cap, MB_OK | MB_ICONINFORMATION);
        break;
    }
}

/* Tasten vor dem Verteilen abfangen (wie Zugriffstasten) -> 1 erledigt */
static int hotkey(MSG *m)
{
    HWND f = GuiGetFocus();
    WORD k = m->wParam;
    if (f != htree && f != hvals)
        return 0;
    if (m->message == WM_CHAR) {
        if (k == 6) { command(C_FIND); return 1; }            /* Strg+F */
        if (k == 9) { GuiSetFocus(f == htree ? hvals : htree); return 1; }
        if (k == 13) { command(C_EDIT); return 1; }
        if (f == htree && (k == '+' || k == '-')) {
            if ((k == '+') != !!(re_node[tcur].fl & RN_OPEN))
                toggle(tcur);
            return 1;
        }
        return 0;
    }
    if (m->message != WM_KEYDOWN)
        return 0;
    switch (k) {
    case VK_F2: command(C_REN); return 1;
    case VK_F3: command(C_NEXT); return 1;
    case VK_F4: command(C_EDIT); return 1;
    case VK_F5: command(C_RELOAD); return 1;
    case VK_F6:
    case VK_INSERT: command(C_NEWSZ); return 1;
    case VK_F7: command(C_NEWKEY); return 1;
    case VK_F8:
    case VK_DELETE: command(C_DEL); return 1;
    case VK_RIGHT:
        if (f != htree)
            return 0;
        if (!(re_node[tcur].fl & RN_OPEN))
            toggle(tcur);
        else if (tcur + 1 < re_nn && re_node[tcur + 1].depth > re_node[tcur].depth) {
            tcur++;
            GuiSendMessage(htree, LB_SETCURSEL, tcur, 0);
            vals_fill();
        }
        return 1;
    case VK_LEFT:
        if (f != htree) {
            GuiSetFocus(htree);
            return 1;
        }
        if (re_node[tcur].fl & RN_OPEN)
            toggle(tcur);
        else if (re_node[tcur].depth) {
            tcur = re_parent(tcur);
            GuiSendMessage(htree, LB_SETCURSEL, tcur, 0);
            vals_fill();
        }
        return 1;
    }
    return 0;
}

static void layout(void)
{
    RECT r;
    short w, h;
    GuiGetClientRect(hmain, &r);
    w = r.right / 3;
    if (w < 120)
        w = 120;
    h = r.bottom - 20;
    GuiMoveWindow(htree, 0, 0, w, h, 1);
    GuiMoveWindow(hvals, w + 3, 0, r.right - w - 3, h, 1);
    GuiMoveWindow(hstat, 2, h + 3, r.right - 4, 15, 1);
}

static HMENU build_menu(void)
{
    HMENU mb = GuiCreateMenu(), m;
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, C_IMPORT, "&Importieren...");
    GuiAppendMenu(m, MF_STRING, C_EXPORT, "&Zweig exportieren...");
    GuiAppendMenu(m, MF_STRING, C_EXPALL, "&Alles exportieren...");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, C_QUIT, "&Beenden");
    GuiAppendMenu(mb, MF_POPUP, m, "&Registrierung");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, C_EDIT, "\xC4&ndern\tEingabe");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, C_NEWKEY, "Neuer &Schl\xFCssel\tF7");
    GuiAppendMenu(m, MF_STRING, C_NEWSZ, "Neue &Zeichenfolge\tF6");
    GuiAppendMenu(m, MF_STRING, C_NEWEXP, "Neue &erweiterbare Zeichenfolge");
    GuiAppendMenu(m, MF_STRING, C_NEWMULTI, "Neue &mehrteilige Zeichenfolge");
    GuiAppendMenu(m, MF_STRING, C_NEWDW, "Neuer &DWORD-Wert");
    GuiAppendMenu(m, MF_STRING, C_NEWQW, "Neuer &QWORD-Wert");
    GuiAppendMenu(m, MF_STRING, C_NEWBIN, "Neuer &Bin\xE4rwert");
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, C_DEL, "&L\xF6schen\tEntf");
    GuiAppendMenu(m, MF_STRING, C_REN, "&Umbenennen\tF2");
    GuiAppendMenu(mb, MF_POPUP, m, "&Bearbeiten");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, C_RELOAD, "&Aktualisieren\tF5");
    GuiAppendMenu(mb, MF_POPUP, m, "&Ansicht");
    m = GuiCreatePopupMenu();
    GuiAppendMenu(m, MF_STRING, C_FIND, "&Suchen...\tStrg+F");
    GuiAppendMenu(m, MF_STRING, C_NEXT, "&Weitersuchen\tF3");
    GuiAppendMenu(mb, MF_POPUP, m, "&Suchen");
    m = GuiCreatePopupMenu();
    GuiHelpMenu(m, HLP_REGEDIT, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, C_ABOUT, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m, "&?");
    return mb;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_CREATE: {
        static const short tabs[2] = { 64, 120 };
        hmain = h;
        htree = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER |
                                WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
                                0, 0, 10, 10, h, ID_TREE, 0);
        hvals = GuiCreateWindow(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_BORDER |
                                WS_VSCROLL | LBS_NOTIFY | LBS_USETABSTOPS |
                                LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
                                0, 0, 10, 10, h, ID_VALS, 0);
        hstat = GuiCreateWindow(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                0, 0, 10, 10, h, ID_STAT, 0);
        GuiSendMessageBuf(hvals, LB_SETTABSTOPS, 2, (void *)tabs, sizeof(tabs), 0);
        return 0;
    }
    case WM_SIZE:
        if (htree)
            layout();
        return 0;
    case WM_SETFOCUS:
        if (htree)
            GuiSetFocus(htree);
        return 0;
    case WM_COMMAND:
        if (wp == ID_TREE) {
            int s = (int)GuiSendMessage(htree, LB_GETCURSEL, 0, 0);
            if (HIWORD(lp) == LBN_SELCHANGE && s >= 0 && (unsigned)s != tcur) {
                tcur = (unsigned)s;
                vals_fill();
            } else if (HIWORD(lp) == LBN_DBLCLK && s >= 0)
                toggle((unsigned)s);
            return 0;
        }
        if (wp == ID_VALS) {
            if (HIWORD(lp) == LBN_DBLCLK)
                edit_val(vcur());
            return 0;
        }
        if (wp >= C_IMPORT && wp <= C_ABOUT)
            command(wp);
        return 0;
    case WM_CONTEXTMENU:                /* Liste: Eintrag ist gewaehlt    */
        if (wp == htree || wp == hvals)
            GuiContextMenu(h, 1, lp);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

#define LASTKEY "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit"

int re_gui_main(const char *start)
{
    MSG msg;
    (void)start;
    GuiRegisterClass("AtRegedit", mainproc, CS_HREDRAW | CS_VREDRAW,
                     GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "AtRegedit", cap, WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 560, 340, 0, build_menu(), 0);
    tb[0] = 0;
    tcur = 0;
    if (!rc_get_str(LASTKEY, "LastKey", tb, sizeof(tb)) && tb[0] == 'H')
        tcur = re_goto(tb);
    layout();
    go(tcur);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(htree);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (hotkey(&msg))
            continue;
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    re_path(tcur, tb);
    rc_set_str(LASTKEY, "LastKey", tb);
    GuiTerm();
    return 0;
}
