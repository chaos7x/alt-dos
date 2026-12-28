/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): neue Befehle,
   Auswahl, Rueckgaengig, Drucken, deutsche und englische Texte.
*/
/*
 * paint.h - Common definitions for Paint (C89, Win16)
 */

#ifndef PAINT_H
#define PAINT_H

#include <windows.h>
#include "../athelp16.h"

/* Menu identifiers */
#define IDM_FILE_NEW       100
#define IDM_FILE_OPEN      101
#define IDM_FILE_SAVE      102
#define IDM_FILE_SAVEAS    103
#define IDM_FILE_EXIT      104
#define IDM_FILE_PRINT     105

#define IDM_EDIT_COPY      200
#define IDM_EDIT_PASTE     201
#define IDM_EDIT_CLEAR     202
#define IDM_EDIT_SELECTALL 203
#define IDM_EDIT_FORECOLOR 204
#define IDM_EDIT_BACKCOLOR 205
#define IDM_EDIT_UNDO      206
#define IDM_EDIT_CUT       207
#define IDM_EDIT_FONT      208

#define IDM_WIDTH_FIRST    310      /* 310..314: Linienstaerke      */
#define IDM_WIDTH_LAST     314
#define IDM_FILLSHAPES     320

#define IDM_IMAGE_INVERT   400
#define IDM_IMAGE_FLIPH    401
#define IDM_IMAGE_FLIPV    402
#define IDM_IMAGE_ROT90    403
#define IDM_IMAGE_ROT180   404
#define IDM_IMAGE_ROT270   405
#define IDM_IMAGE_SIZE     406
#define IDM_IMAGE_CLEAR    407

#define IDM_VIEW_ZOOM1     500
#define IDM_VIEW_ZOOM2     501
#define IDM_VIEW_ZOOM4     502
#define IDM_VIEW_ZOOM8     503
#define IDM_VIEW_GRID      504
#define IDM_VIEW_PALETTE   506
#define IDM_VIEW_TOOLBOX   507

#define IDM_HELP_ABOUT     800

#define IDD_SIZE           1000
#define IDC_WIDTH          101
#define IDC_HEIGHT         102

#define IDC_TEXTEDIT       50       /* Eingabefeld des Textwerkzeugs    */

/* Tool codes: Reihenfolge der Knoepfe (IDM_TB_FREESEL + n, toolbox.h) */
#define TOOL_FREESEL   0
#define TOOL_SELECT    1
#define TOOL_ERASER    2
#define TOOL_FILL      3
#define TOOL_COLORPICK 4
#define TOOL_ZOOM      5
#define TOOL_PEN       6
#define TOOL_BRUSH     7
#define TOOL_AIRBRUSH  8
#define TOOL_TEXT      9
#define TOOL_LINE      10
#define TOOL_BEZIER    11
#define TOOL_RECT      12
#define TOOL_SHAPE     13
#define TOOL_ELLIPSE   14
#define TOOL_RRECT     15

/* Custom cursor identifiers */
#define IDC_PEN_CURSOR      2001
#define IDC_FILL_CURSOR     2002
#define IDC_COLOR_CURSOR    2003
#define IDC_ZOOM_CURSOR     2004
#define IDC_AIRBRUSH_CURSOR 2007

/* Global variables */
extern HINSTANCE g_hInst;
extern HWND      g_hMainWnd;
extern int       g_nTool;
extern int       g_nWidth;          /* Linienstaerke                    */
extern BOOL      g_bFillShapes;     /* Formen mit Hintergrundfarbe      */
extern BOOL      g_bDirty;          /* seit dem Speichern geaendert     */
extern BOOL      g_bEnglish;        /* SET LANG=EN                      */

#define T(de, en) (g_bEnglish ? (en) : (de))

void SetDirty(BOOL bDirty);
void Paint_Error(LPCSTR lpszText);

#endif
