/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Hilfe aus Programmen (Gui... wie in der 6.x)
 *
 * F1 und der Menuepunkt "Inhalt" kommen ueber gui_hook (core.c) hier an, gezeigt wird
 * in WINHELP (helpreq.c). */
#include "gi.h"

static WORD topic;

BOOL GuiWinHelp(HWND h, const char *file, WORD cmd, DWORD data)
{
    if (help_send(plain(file), cmd, data))
        return 1;
    GuiMessageBox(h, "Die Hilfe (WINHELP.EXE) startet nicht.", "Hilfe", MB_OK | MB_ICONEXCLAMATION);
    return 0;
}
BOOL GuiHelp(HWND h, WORD t)
{
    if (help_topic(t))
        return 1;
    return GuiWinHelp(h, "", 0, 0);
}

static BOOL hook(HWND h, WORD m, WORD wp)
{
    if ((m == WM_COMMAND && wp == GUI_IDHELP) || (m == WM_KEYDOWN && wp == VK_F1)) {
        GuiHelp(h, topic);
        return 1;
    }
    return 0;
}
static BOOL hook_menu(HWND h, WORD m, WORD wp)  /* F1 gehoert dem Programm */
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
    gui_hook = f1 ? hook : hook_menu;
    GuiAppendMenu(m, MF_STRING, GUI_IDHELP, f1 ? "&Inhalt\tF1" : "&Inhalt");
}
