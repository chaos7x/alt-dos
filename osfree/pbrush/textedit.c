/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): neu geschrieben -
   das Werkzeug war nicht angeschlossen. Ein Eingabefeld waechst mit dem
   Text; beim Abschliessen kommt er durchsichtig ins Bild.
*/
/*
 * textedit.c - Text tool (C89, Win16)
 */

#include "paint.h"
#include "textedit.h"
#include "canvas.h"
#include "palette.h"
#include "tools.h"
#include <commdlg.h>
#include <string.h>

#define MAX_TEXT 1000

extern PALETTE g_Palette;

static HWND    s_hEdit;
static HFONT   s_hFontEdit;             /* in der Vergroesserung        */
static HBRUSH  s_hbrBack;
static POINT   s_pt;                    /* Bildpunkt links oben         */
static LOGFONT s_lf;
static BOOL    s_bFont;
static char    s_szText[MAX_TEXT + 2];

HWND TextEdit_Wnd(void) { return s_hEdit; }

static HFONT MakeFont(int nZoom)
{
    LOGFONT lf;
    if (!s_bFont)
    {
        s_bFont = TRUE;
        memset(&s_lf, 0, sizeof(s_lf));
        s_lf.lfHeight = -16;
        s_lf.lfWeight = FW_NORMAL;
        lstrcpy(s_lf.lfFaceName, "Arial");
    }
    lf = s_lf;
    lf.lfHeight *= nZoom;
    return CreateFontIndirect(&lf);
}

static UINT s_uFmt = DT_LEFT | DT_TOP | DT_NOPREFIX | DT_EXPANDTABS | DT_NOCLIP;

/* Feld so gross wie der Text, mindestens ein paar Zeichen */
void TextEdit_Changed(void)
{
    HDC hdc;
    HGDIOBJ hOld;
    RECT rc, rcWnd;
    int n, cx;

    if (!s_hEdit) return;
    n = GetWindowText(s_hEdit, s_szText, MAX_TEXT);
    if (!n || s_szText[n - 1] == '\n')  /* leere letzte Zeile zaehlt    */
        lstrcpy(s_szText + n, "X");
    hdc = GetDC(s_hEdit);
    hOld = SelectObject(hdc, s_hFontEdit);
    SetRect(&rc, 0, 0, 32000, 32000);
    DrawText(hdc, s_szText, -1, &rc, s_uFmt | DT_CALCRECT);
    cx = LOWORD(GetTextExtent(hdc, "MMM", 3));
    SelectObject(hdc, hOld);
    ReleaseDC(s_hEdit, hdc);
    rc.right += cx;                     /* Platz zum Weitertippen       */
    rc.bottom += 4;
    GetWindowRect(s_hEdit, &rcWnd);
    if (rcWnd.right - rcWnd.left != rc.right || rcWnd.bottom - rcWnd.top != rc.bottom)
        SetWindowPos(s_hEdit, NULL, 0, 0, rc.right, rc.bottom, SWP_NOMOVE | SWP_NOZORDER);
}

void TextEdit_Begin(int x, int y)
{
    POINT pt;
    RECT rc;

    TextEdit_End(TRUE);
    s_pt.x = x;
    s_pt.y = y;
    pt = s_pt;
    Canvas_ImageToCanvas(&g_Canvas, &pt);
    s_hFontEdit = MakeFont(g_Canvas.nZoom);
    s_hbrBack = CreateSolidBrush(Palette_GetBackColor(&g_Palette));
    s_hEdit = CreateWindow("EDIT", "", WS_CHILD | ES_LEFT | ES_MULTILINE | ES_WANTRETURN |
                           ES_AUTOVSCROLL | ES_AUTOHSCROLL, pt.x, pt.y, 40, 20,
                           g_Canvas.hWnd, (HMENU)IDC_TEXTEDIT, g_hInst, NULL);
    if (!s_hEdit)
    {
        DeleteObject(s_hFontEdit);
        DeleteObject(s_hbrBack);
        return;
    }
    SendMessage(s_hEdit, EM_LIMITTEXT, MAX_TEXT - 2, 0L);
    SendMessage(s_hEdit, WM_SETFONT, (WPARAM)s_hFontEdit, 0L);
    TextEdit_Changed();
    /* Das Feld rueckt den Text ein: so verschieben, dass er da steht,
       wo er spaeter im Bild steht */
    SendMessage(s_hEdit, EM_GETRECT, 0, (LPARAM)(LPRECT)&rc);
    SetWindowPos(s_hEdit, NULL, pt.x - rc.left, pt.y - rc.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(s_hEdit, SW_SHOW);
    SetFocus(s_hEdit);
}

void TextEdit_End(BOOL bDraw)
{
    HWND hEdit = s_hEdit;
    int n;

    if (!hEdit) return;
    s_hEdit = NULL;
    n = GetWindowText(hEdit, s_szText, MAX_TEXT);
    DestroyWindow(hEdit);
    DeleteObject(s_hFontEdit);
    DeleteObject(s_hbrBack);
    if (bDraw && n)
    {
        HFONT hFont = MakeFont(1);
        HGDIOBJ hOld;
        HDC hdc = g_Canvas.hdcMem;
        RECT rc;

        Undo_Save();
        hOld = SelectObject(hdc, hFont);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, Palette_GetForeColor(&g_Palette));
        SetRect(&rc, s_pt.x, s_pt.y, s_pt.x + 8000, s_pt.y + 8000);
        DrawText(hdc, s_szText, -1, &rc, s_uFmt);
        SelectObject(hdc, hOld);
        SetTextColor(hdc, RGB(0, 0, 0));
        DeleteObject(hFont);
        SetDirty(TRUE);
    }
    Canvas_Invalidate(&g_Canvas);
}

HBRUSH TextEdit_CtlColor(HDC hdc)
{
    SetTextColor(hdc, Palette_GetForeColor(&g_Palette));
    SetBkColor(hdc, Palette_GetBackColor(&g_Palette));
    return s_hbrBack;
}

void TextEdit_ChooseFont(HWND hwnd)
{
    static CHOOSEFONT cf;
    HFONT hOld;

    DeleteObject(MakeFont(1));          /* Vorgabe einsetzen            */
    memset(&cf, 0, sizeof(cf));
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner = hwnd;
    cf.lpLogFont = &s_lf;
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS;
    cf.rgbColors = Palette_GetForeColor(&g_Palette);
    if (!ChooseFont(&cf))
        return;
    Palette_SetForeColor(&g_Palette, cf.rgbColors);
    if (s_hEdit)
    {
        hOld = s_hFontEdit;
        s_hFontEdit = MakeFont(g_Canvas.nZoom);
        SendMessage(s_hEdit, WM_SETFONT, (WPARAM)s_hFontEdit, 1L);
        DeleteObject(hOld);
        TextEdit_Changed();
        SetFocus(s_hEdit);
    }
}
