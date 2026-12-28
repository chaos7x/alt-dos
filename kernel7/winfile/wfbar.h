/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Werkzeugleiste und Statuszeile von WINFILE (wfbar.c)
 *
 * Namen und Nummern wie in COMCTL32, aber nur, was WINFILE davon benutzt. */
#ifndef WFBAR_H
#define WFBAR_H

typedef struct {
    int  iBitmap;               /* Bild; beim Trenner seine Breite, 0 = schmal */
    int  idCommand;
    BYTE fsState, fsStyle;
    DWORD dwData;
} TBBUTTON;
#define TBSTATE_CHECKED     1
#define TBSTATE_PRESSED     2
#define TBSTATE_ENABLED     4
#define TBSTYLE_BUTTON      0
#define TBSTYLE_SEP         1
#define TB_ENABLEBUTTON     (WM_USER + 1)       /* id, an */
#define TB_CHECKBUTTON      (WM_USER + 2)       /* id, an */
#define TB_ADDBUTTONS       (WM_USER + 20)      /* Anzahl, TBBUTTON * */
#define SB_SETTEXT          (WM_USER + 1)       /* Teil | SBT_NOBORDERS, Text */
#define SB_SETPARTS         (WM_USER + 4)       /* Anzahl, int * rechte Raender */
#define SB_SIMPLE           (WM_USER + 9)       /* 1 = nur ein Text, der Teil 255 */
#define SBT_NOBORDERS       0x0100

/* liegt oben im Hauptfenster; Hilfetext eines Knopfs: helpbase + id */
HWND CreateToolbarEx(HWND parent, DWORD style, int id, int nbitmaps, unsigned bitmap, unsigned helpbase);
HWND CreateStatusWindow(DWORD style, const char *text, HWND parent, int id);
/* WM_MENUSELECT: Hilfetext in die Statuszeile. Untermenues der Leiste main haben
 * MH_POPUP + Stelle, alles andere MH_MYITEMS + id */
void MenuHelp(WPARAM wp, LPARAM lp, HMENU main, HWND status);
#endif
