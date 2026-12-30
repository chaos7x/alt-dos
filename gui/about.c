/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Info-Fenster (SHELL.22 ShellAbout, eigene Programme:
 * GuiAbout) mit Speicher und Systemressourcen wie Windows 3.1 und NT 3.1
 * (24.12.2026, Wunsch des Nutzers, docs/GUI-NATIV.md "Info-Fenster").
 *
 * Anders als Windows 3.1 zaehlt die Auslagerungsdatei nicht zum freien
 * Speicher, sie hat eine eigene Zeile. Der Prozentwert ist echt: freier
 * Anteil der knappsten Tabelle der Oberflaeche.
 *
 * Modell large mit -zc -zt0 wie u16x.c: nichts in DGROUP.
 */
#include "gui.h"
#include "version.h"
#include "icons/atlogo.h"
#ifdef CPU386
#include "../include/cpuname.h"
static struct cpuname cn;
#endif

BOOL  API EndDialog(HWND h, short r);
BOOL  API SetDlgItemText(HWND d, short id, LPCSTR s);
LONG  API SendDlgItemMessage(HWND d, short id, WORD m, WORD wp, DWORD lp);
BOOL  API DestroyIcon(WORD h);
DWORD API GetWinFlags(void);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
DWORD free_kb(void);                    /* user2.c: samt Platten-Cache    */
extern const BYTE __far dlg_ABOUT[];

#define WM_INITDIALOG 0x0110
#define WM_COMMAND    0x0111
#define STM_SETICON   0x0400
#define ID_ICON 0x43C                   /* ico1, stc1 in commdlg.rc       */
#define ID_T(n) (0x440 + (n) - 1)

static char line[128], sep[4];
static LPCSTR a_app, a_text;
static WORD a_icon, a_res;
static struct fapi_meminfo mi;

static void add(LPCSTR s)
{
    WORD k = fstrlen(line);
    fstrncpy(line + k, s, sizeof(line) - k);
}
/* Zahl mit Tausenderpunkt (WIN.INI [intl] sThousand) */
static void add_num(DWORD v)
{
    char t[16];
    short k = 15, n = 0;
    t[k] = 0;
    do {
        if (n && n % 3 == 0 && sep[0])
            t[--k] = sep[0];
        t[--k] = (char)('0' + (WORD)(v % 10));
        v /= 10;
        n++;
    } while (v);
    add(t + k);
}
static void put_kb(HWND d, short n, DWORD kb)
{
    line[0] = 0;
    add_num(kb);
    add(" KB");
    SetDlgItemText(d, ID_T(n), line);
}

/* Systemressourcen: freier Anteil der knappsten Tabelle in Prozent -
   Fenster, Klassen, Menues, Symbole (USER), Objekte, Bitmaps, Regionen,
   Geraetekontexte (GDI). Alle gelten fuer alle Programme zusammen */
WORD sys_res(void)
{
    WORD i, n = 0, p, q;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used)
            n++;
    p = (NWMAX - n) * 25 / (NWMAX / 4);
    q = (CLS_MAX - cls_used()) * 25 / (CLS_MAX / 4);
    if (q < p) p = q;
    q = menu_freep();
    if (q < p) p = q;
    q = icon_freep();
    if (q < p) p = q;
    q = gdi_freep();
    return q < p ? q : p;
}

static BOOL FAR about_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    WORD k, n;
    (void)lp;
    switch (m) {
    case WM_INITDIALOG:
        /* "Titel#Zeile" wie Windows */
        for (n = 0; a_app[n] && a_app[n] != '#'; n++)
            ;
        fstrncpy(line, "Info \xFC" "ber ", sizeof(line));
        k = fstrlen(line);
        fstrncpy(line + k, a_app, n + 1 < sizeof(line) - k ? n + 1 : sizeof(line) - k);
        SetWindowText(d, line);
        SetDlgItemText(d, ID_T(1), a_app[n] ? a_app + n + 1 : (LPCSTR)line + k);
        SetDlgItemText(d, ID_T(2), "AT-DOS Version " ATDOS_VER " (Build " ATDOS_BUILD ")");
        SetDlgItemText(d, ID_T(3), "AT-DOS ist freie Software (GPL)");
        SetDlgItemText(d, ID_T(4), a_text);
        SendDlgItemMessage(d, ID_ICON, STM_SETICON, a_icon, 0);
        n = (WORD)GetWinFlags();
        SetDlgItemText(d, ID_T(6), n & 2 ? "Protected Mode, 286" :
                       n & 4 ? "Protected Mode, 386" : "Protected Mode, 486 oder neuer");
#ifdef CPU386
        if (!(n & 6) && cpu_name(&cn, 1)) {
            line[0] = 0;
            if (fstrlen(cn.s) < 30)     /* lange Markennamen allein       */
                add("Protected Mode, ");
            add(cn.s);
            SetDlgItemText(d, ID_T(6), line);
        }
#endif
        SetDlgItemText(d, ID_T(7), "Arbeitsspeicher:");
        SetDlgItemText(d, ID_T(9), "Davon frei:");
        SetDlgItemText(d, ID_T(11), "Auslagerung frei:");
        SetDlgItemText(d, ID_T(13), "Systemressourcen:");
        GetProfileString("intl", "sThousand", ".", sep, sizeof(sep));
        fmemset(&mi, 0, sizeof mi);
        if (!NK_FAILED(fapi_sel(FAPI_MEMINFO, SELOF((void FAR *)&mi),
                                OFFOF((void FAR *)&mi), sizeof mi, 0))) {
            put_kb(d, 8, mi.total_kb32 ? mi.total_kb32 : mi.total_kb);
            put_kb(d, 10, free_kb());
            if (mi.swap_kb)
                put_kb(d, 12, mi.swap_kb > mi.swapped_kb ? mi.swap_kb - mi.swapped_kb : 0);
            else
                SetDlgItemText(d, ID_T(12), "keine Datei");
        }
        line[0] = 0;
        add_num(a_res);
        add(" % frei");
        SetDlgItemText(d, ID_T(14), line);
        return 1;
    case WM_COMMAND:
        if (wp == 1 || wp == 2) {
            EndDialog(d, 1);
            return 1;
        }
    }
    return 0;
}

short API ShellAbout(HWND h, LPCSTR app, LPCSTR other, WORD icon)
{
    WORD own = 0;
    HWND d;
    a_app = app ? app : (LPCSTR)"AT-DOS";
    a_text = other ? other : (LPCSTR)"";
    a_res = sys_res();                          /* vor dem eigenen Fenster */
    if (!icon)
        icon = own = icon_dib(atlogo);
    a_icon = icon;
    d = dlg_tpl(dlg_ABOUT, 0, h, (IDLGPROC)about_proc, 0);
    if (d)
        dlg_run(d, h);
    if (own)
        DestroyIcon(own);
    return d != 0;
}
/* SHELL.33: der Dialog selbst; Programme haben ihn mit der eigenen Vorlage
   gerufen */
BOOL API AboutDlgProc(HWND d, WORD m, WORD wp, DWORD lp)
{
    return about_proc(d, m, wp, lp);
}
