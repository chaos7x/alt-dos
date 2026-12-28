/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md).
*/
/*
 * file.h - BMP files and printing (C89, Win16)
 */

#ifndef FILE_H
#define FILE_H

#include <windows.h>

BOOL LoadBMP(LPCSTR lpszFile);              /* ersetzt das Bild         */
BOOL SaveBMP(LPCSTR lpszFile, int nBits);   /* 1, 4, 8 oder 24          */
int  File_ScreenBits(void);
void PrintImage(HWND hwnd, LPCSTR lpszTitle);

#endif
