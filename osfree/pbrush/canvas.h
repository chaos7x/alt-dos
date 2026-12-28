/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md).
*/
/*
 * canvas.h - Image area (C89, Win16)
 */

#ifndef CANVAS_H
#define CANVAS_H

#include <windows.h>

#define GRIP_SIZE        6
#define HIT_NONE         0
#define HIT_MIDDLE_RIGHT 5
#define HIT_LOWER_CENTER 7
#define HIT_LOWER_RIGHT  8
#define HIT_INNER        9

#define MAX_IMAGE        2048       /* Bildpunkte je Seite              */

typedef struct {
    HWND      hWnd;
    HBITMAP   hBitmap;
    HBITMAP   hbmOld;               /* Bitmap, die hdcMem mitbrachte    */
    HDC       hdcMem;
    int       cxImage, cyImage;
    int       nZoom;
    BOOL      bGrid;
    BOOL      bDrawing;
    BOOL      bLeft;                /* mit der linken Taste begonnen    */
    BOOL      bSizing;
    int       hitSizeBox;
    POINT     ptOrig;
    RECT      rcResizing;
    int       nHorzPos, nVertPos;
    int       nHorzMax, nHorzPage;
    int       nVertMax, nVertPage;
} CANVAS;

BOOL Canvas_Init(CANVAS* pCanvas, HWND hParent, HINSTANCE hInst);
void Canvas_Free(CANVAS* pCanvas);
BOOL Canvas_ResizeImage(CANVAS* pCanvas, int cx, int cy);
void Canvas_SetBitmap(CANVAS* pCanvas, HBITMAP hbm, int cx, int cy);
void Canvas_Detach(CANVAS* pCanvas);
void Canvas_Attach(CANVAS* pCanvas);
void Canvas_Invalidate(CANVAS* pCanvas);
void Canvas_InvalidateImage(CANVAS* pCanvas, const RECT* prc, int nExtra);
void Canvas_SetZoom(CANVAS* pCanvas, int nZoom, int x, int y);
void Canvas_SetGrid(CANVAS* pCanvas, BOOL bShow);
void Canvas_ImageToCanvas(CANVAS* pCanvas, POINT* pt);
void Canvas_CanvasToImage(CANVAS* pCanvas, POINT* pt);
void Canvas_GetImageRectInCanvas(CANVAS* pCanvas, RECT* rc);

BOOL RegisterCanvasClass(HINSTANCE hInst);

extern CANVAS g_Canvas;

#endif
