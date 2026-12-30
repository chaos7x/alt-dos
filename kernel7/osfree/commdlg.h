/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Standarddialoge fuer die Programme aus osfree/ (commdlg.c) */
#ifndef COMMDLG_H
#define COMMDLG_H
#include "windows.h"
typedef struct {
    DWORD lStructSize;
    HWND hwndOwner;
    LPCSTR lpstrFilter;                 /* Text\0Muster\0 ... \0 */
    DWORD nFilterIndex;
    LPSTR lpstrFile;
    DWORD nMaxFile;
    LPCSTR lpstrDefExt;                 /* die Endung kommt aus dem Muster */
    DWORD Flags;
} OPENFILENAME;
#define OFN_HIDEREADONLY 0
#define OFN_OVERWRITEPROMPT 0           /* beides macht der Dialog immer */
#define OFN_FILEMUSTEXIST 0
#define OFN_PATHMUSTEXIST 0
BOOL w_file(OPENFILENAME *o, BOOL save);
#define GetOpenFileName(o) w_file(o, 0)
#define GetSaveFileName(o) w_file(o, 1)

typedef struct {
    DWORD lStructSize;
    HWND hwndOwner;
    COLORREF rgbResult, *lpCustColors;
    DWORD Flags;
} CHOOSECOLOR;
#define CC_RGBINIT      1
BOOL ChooseColor(CHOOSECOLOR *c);

typedef struct {
    DWORD lStructSize;
    HWND hwndOwner;
    LOGFONT *lpLogFont;
    DWORD Flags;
    COLORREF rgbColors;
} CHOOSEFONT;
#define CF_SCREENFONTS  0
#define CF_INITTOLOGFONTSTRUCT 0
#define CF_EFFECTS      0
#define ChooseFont(c)   GuiChooseFont((c)->hwndOwner, (c)->lpLogFont, &(c)->rgbColors)

typedef struct {
    DWORD lStructSize;
    HWND hwndOwner;
    HGLOBAL hDevMode, hDevNames;
    HDC hDC;
    WORD nCopies;
    DWORD Flags;
} PRINTDLG;
#define PD_RETURNDC     0
#define PD_NOPAGENUMS   0
#define PD_NOSELECTION  0
#define PD_HIDEPRINTTOFILE 0
#define PrintDlg(p)     (((p)->hDC = GuiCreateDC(0, "", 0)) != 0)       /* Standarddrucker */
#define CommDlgExtendedError() 1
#endif
