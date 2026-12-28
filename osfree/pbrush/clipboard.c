/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): die Ablage gehoert
   dem Fenster; Kopieren gibt eine eigene Kopie hinein.
*/
/*
 * clipboard.c - Clipboard (C89, Win16)
 */

#include "clipboard.h"
#include "canvas.h"
#include "tools.h"

/* hbm gehoert danach der Zwischenablage (bei Fehler wird sie geloescht) */
BOOL Clipboard_Copy(HWND hwnd, HBITMAP hbm)
{
    if (!hbm) return FALSE;
    if (!OpenClipboard(hwnd))
    {
        DeleteObject(hbm);
        return FALSE;
    }
    EmptyClipboard();
    SetClipboardData(CF_BITMAP, hbm);
    CloseClipboard();
    return TRUE;
}

HBITMAP Clipboard_Paste(HWND hwnd)
{
    HBITMAP hbmClip, hbmCopy = NULL, hOld;
    HDC hdcSrc;
    BITMAP bm;

    if (!OpenClipboard(hwnd)) return NULL;

    hbmClip = (HBITMAP)GetClipboardData(CF_BITMAP);
    if (hbmClip && GetObject(hbmClip, sizeof(BITMAP), (LPSTR)&bm))
    {
        hdcSrc = CreateCompatibleDC(g_Canvas.hdcMem);
        hOld = SelectObject(hdcSrc, hbmClip);
        hbmCopy = CopyBitmapPart(hdcSrc, 0, 0, bm.bmWidth, bm.bmHeight);
        SelectObject(hdcSrc, hOld);
        DeleteDC(hdcSrc);
    }

    CloseClipboard();
    return hbmCopy;
}
