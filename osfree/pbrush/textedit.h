/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md).
*/
/*
 * textedit.h - Text tool (C89, Win16)
 */

#ifndef TEXTEDIT_H
#define TEXTEDIT_H

#include <windows.h>

void   TextEdit_Begin(int x, int y);        /* Eingabefeld am Bildpunkt */
void   TextEdit_End(BOOL bDraw);            /* ins Bild zeichnen oder weg */
HWND   TextEdit_Wnd(void);                  /* 0 = nicht offen          */
void   TextEdit_Changed(void);              /* EN_CHANGE                */
HBRUSH TextEdit_CtlColor(HDC hdc);
void   TextEdit_ChooseFont(HWND hwnd);

#endif
