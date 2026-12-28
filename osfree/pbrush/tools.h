/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md).
*/
/*
 * tools.h - Drawing tools, selection and undo (C89, Win16)
 */

#ifndef TOOLS_H
#define TOOLS_H

#include <windows.h>

/* Werkzeuge: Bildkoordinaten, auch ausserhalb des Bildes */
void Tool_Down(int x, int y, BOOL left);
void Tool_Move(int x, int y, BOOL left);
void Tool_Up(int x, int y, BOOL left);
void Tool_DblClk(int x, int y, BOOL left);
void Tool_Finish(void);                 /* Angefangenes abschliessen    */
BOOL Tool_Cancel(void);                 /* Angefangenes verwerfen       */
void Tool_Preview(HDC hdc);             /* Gummiband (Fensterkoord.)    */

/* Auswahl */
extern BOOL g_bHasSelection;            /* g_selRect gilt               */
extern BOOL g_bFloating;                /* liegt lose ueber dem Bild    */
extern RECT g_selRect;
void    Sel_SelectAll(void);
void    Sel_Drop(void);                 /* festkleben, Auswahl weg      */
void    Sel_Clear(void);
BOOL    Sel_Paste(HBITMAP hbm);         /* hbm gehoert danach der Auswahl */
HBITMAP Sel_GetBitmap(void);            /* Kopie fuer die Ablage        */
void    Sel_DrawFloating(HDC hdc, int xImage, int yImage);

/* Rueckgaengig (eine Stufe, nochmal = wiederherstellen) */
void Undo_Save(void);
BOOL Undo_Swap(void);
void Undo_Free(void);

/* ganzes Bild */
void Image_Invert(void);
void Image_Flip(BOOL bHorz);
void Image_Clear(void);
void Image_Rotate(int nAngle);

HBITMAP CopyBitmapPart(HDC hdcSrc, int x, int y, int cx, int cy);

#endif
