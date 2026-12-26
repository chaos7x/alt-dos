/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * guihelp.c - Hilfedateien aus Programmen der Oberflaeche (atgui.h)
 *
 * Eigener Teil der Kundenbibliothek, nur wer ihn braucht, bindet ihn ein.
 * Angezeigt wird mit WINHELP.EXE (docs/WINHELP.md "Eigene Hilfe").
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#include "../build/guinat.h"
#include "atguiint.h"

BOOL GuiWinHelp(HWND h, const char *file, WORD cmd, DWORD data)
{
    CALL(WinHelp); gw(h); gfdat(file, slen(file) + 1); gw(cmd); gw(HIWORD(data)); gw(LOWORD(data));
    return RW();
}

/* Hilfe zu AT-DOS: eine Datei je Sprache, den Namen tauscht nls/en/guihelp.po */
static WORD topic;

BOOL GuiHelp(HWND h, WORD t)
{
    return GuiWinHelp(h, "ATDOSDE.HLP", HELP_CONTEXT, t);
}

static BOOL hook(HWND h, WORD m, WORD wp)
{
    if ((m == WM_COMMAND && wp == GUI_IDHELP) || (m == WM_KEYDOWN && wp == VK_F1)) {
        GuiHelp(h, topic & 0x7FFF);
        return 1;
    }
    return 0;
}

static BOOL hookmenu(HWND h, WORD m, WORD wp)   /* F1 gehoert dem Programm */
{
    return m == WM_COMMAND && hook(h, m, wp);
}

void GuiHelpKey(WORD t)
{
    topic = t;
    gui_hook = hook;
}

void GuiHelpMenu(HMENU m, WORD t, BOOL f1)
{
    topic = t;
    gui_hook = f1 ? hook : hookmenu;
    GuiAppendMenu(m, MF_STRING, GUI_IDHELP, f1 ? "&Inhalt\tF1" : "&Inhalt");
}
