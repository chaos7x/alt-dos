/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (21. und 26.12.2026, osfree/README.md): deutsche
   und englische Menues, alle Menuepunkte angeschlossen (Bild, Ansicht,
   Farbe taten nichts), Dialoge der COMMDLG, Drucken, Rueckgaengig,
   Nachfrage vor dem Verwerfen, Datei als Argument.
*/
/*
 * paint.c - Main module for Paint (C89, Win16)
 */

#include "paint.h"
#include "canvas.h"
#include "toolbox.h"
#include "textedit.h"
#include "palette.h"
#include "file.h"
#include "clipboard.h"
#include "tools.h"
#include <commdlg.h>
#include <string.h>

#define CY_PALETTE 52
#define MAX_FILE   144

HINSTANCE g_hInst;
HWND      g_hMainWnd;
int       g_nTool = TOOL_PEN;
int       g_nWidth = 1;
BOOL      g_bFillShapes, g_bDirty, g_bEnglish;
TOOLBOX   g_Toolbox;
PALETTE   g_Palette;

static char s_szFile[MAX_FILE];         /* leer = unbenannt             */
static int  s_nBits;                    /* Format beim Speichern, 0 = Bildschirm */
static BOOL s_bShowTools = TRUE, s_bShowPalette = TRUE;
static const int s_anWidth[5] = { 1, 2, 4, 6, 8 };

LRESULT CALLBACK MainWndProc(HWND, UINT, WPARAM, LPARAM);
BOOL CALLBACK SizeDlgProc(HWND, UINT, WPARAM, LPARAM);

void Paint_Error(LPCSTR lpszText)
{
    MessageBox(g_hMainWnd, lpszText, "Paintbrush", MB_OK | MB_ICONEXCLAMATION);
}

static LPCSTR FileTitle(void)
{
    char* p = strrchr(s_szFile, '\\');
    if (!s_szFile[0]) return T("(unbenannt)", "(untitled)");
    return p ? p + 1 : s_szFile;
}

static void UpdateTitle(void)
{
    char buf[MAX_FILE + 20];
    wsprintf(buf, "Paintbrush - %s", FileTitle());
    SetWindowText(g_hMainWnd, buf);
}

void SetDirty(BOOL bDirty) { g_bDirty = bDirty; }

static void Layout(void)
{
    RECT rc;
    int cxTools = s_bShowTools ? CX_TOOLBAR : 0, cyPal = s_bShowPalette ? CY_PALETTE : 0;
    GetClientRect(g_hMainWnd, &rc);
    if (rc.right <= cxTools || rc.bottom <= cyPal) return;      /* Symbol */
    Toolbox_Reposition(&g_Toolbox, rc.right, rc.bottom - cyPal);
    MoveWindow(g_Canvas.hWnd, g_Toolbox.side == 0 ? cxTools : 0, 0,
               rc.right - cxTools, rc.bottom - cyPal, TRUE);
    MoveWindow(g_Palette.hWnd, 0, rc.bottom - CY_PALETTE, rc.right, CY_PALETTE, TRUE);
}

static void SelectTool(int n)
{
    Tool_Finish();
    if (n != TOOL_SELECT && n != TOOL_FREESEL)
        Sel_Drop();
    g_nTool = n;
    Toolbox_CheckButton(&g_Toolbox, IDM_TB_FREESEL + n);
    SetFocus(g_hMainWnd);
}

/* ---------- Dateien ---------- */
static BOOL AskFile(BOOL bSave, char* pszName, int* pnBits)
{
    static OPENFILENAME of;
    static const char szFmtDe[] = "Bitmap mit 16 Farben (*.BMP)\0*.BMP\0"
        "Bitmap mit 256 Farben (*.BMP)\0*.BMP\0Bitmap mit 24 Bit (*.BMP)\0*.BMP\0"
        "Bitmap schwarzwei\xDF (*.BMP)\0*.BMP\0";
    static const char szFmtEn[] = "16 color bitmap (*.BMP)\0*.BMP\0"
        "256 color bitmap (*.BMP)\0*.BMP\0" "24-bit bitmap (*.BMP)\0*.BMP\0"
        "Monochrome bitmap (*.BMP)\0*.BMP\0";
    static const char szOpenDe[] = "Bilder (*.BMP)\0*.BMP\0Alle Dateien (*.*)\0*.*\0";
    static const char szOpenEn[] = "Pictures (*.BMP)\0*.BMP\0All files (*.*)\0*.*\0";
    static const int anBits[4] = { 4, 8, 24, 1 };
    int i;

    memset(&of, 0, sizeof(of));
    of.lStructSize = sizeof(of);
    of.hwndOwner = g_hMainWnd;
    of.lpstrFilter = bSave ? T(szFmtDe, szFmtEn) : T(szOpenDe, szOpenEn);
    of.nFilterIndex = 1;
    if (bSave)
        for (i = 0; i < 4; i++)
            if (anBits[i] == *pnBits) of.nFilterIndex = i + 1;
    of.lpstrFile = pszName;
    of.nMaxFile = MAX_FILE;
    of.lpstrDefExt = "BMP";
    of.Flags = OFN_HIDEREADONLY | (bSave ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST
                                         : OFN_FILEMUSTEXIST);
    if (!(bSave ? GetSaveFileName(&of) : GetOpenFileName(&of)))
        return FALSE;
    if (bSave && of.nFilterIndex >= 1 && of.nFilterIndex <= 4)
        *pnBits = anBits[(int)of.nFilterIndex - 1];
    return TRUE;
}

/* offene Eingaben ins Bild, bevor es gespeichert, gedruckt ... wird */
static void Settle(void)
{
    Tool_Finish();
    Sel_Drop();
}

static BOOL DoSave(BOOL bAs)
{
    char szName[MAX_FILE];
    int nBits = s_nBits ? s_nBits : File_ScreenBits();

    Settle();
    lstrcpy(szName, s_szFile);
    if ((bAs || !szName[0]) && !AskFile(TRUE, szName, &nBits))
        return FALSE;
    if (!SaveBMP(szName, nBits))
        return FALSE;
    lstrcpy(s_szFile, szName);
    s_nBits = nBits;
    SetDirty(FALSE);
    UpdateTitle();
    return TRUE;
}

/* -> darf das Bild verworfen werden? */
static BOOL AskSave(void)
{
    char buf[MAX_FILE + 80];
    Settle();
    if (!g_bDirty) return TRUE;
    wsprintf(buf, T("%s wurde ge\xE4ndert.\n\nJetzt speichern?",
                    "%s has changed.\n\nSave it now?"), FileTitle());
    switch (MessageBox(g_hMainWnd, buf, "Paintbrush", MB_YESNOCANCEL | MB_ICONQUESTION))
    {
    case IDYES: return DoSave(FALSE);
    case IDNO:  return TRUE;
    }
    return FALSE;
}

/* biBitCount der Datei, damit "Speichern" das Format behaelt */
static int FileBits(LPCSTR lpszFile)
{
    BYTE b[30];
    OFSTRUCT of;
    HFILE hf = OpenFile(lpszFile, &of, OF_READ | OF_SHARE_DENY_NONE);
    int n = 0;
    if (hf == HFILE_ERROR) return 0;
    if (_lread(hf, (LPSTR)b, 30) == 30) n = b[14] == 12 ? b[24] : b[28];
    _lclose(hf);
    return n;
}

static void DoOpen(LPCSTR lpszFile)
{
    OFSTRUCT of;
    if (!LoadBMP(lpszFile)) return;
    /* ganzer Pfad: der Dateidialog wechselt das Verzeichnis */
    if (OpenFile(lpszFile, &of, OF_EXIST) != HFILE_ERROR)
    {
        OemToAnsi(of.szPathName, of.szPathName);
        lpszFile = of.szPathName;
    }
    lstrcpyn(s_szFile, lpszFile, MAX_FILE);
    AnsiUpper(s_szFile);
    s_nBits = FileBits(lpszFile);
    SetDirty(FALSE);
    UpdateTitle();
    Canvas_SetZoom(&g_Canvas, 1, 0, 0);
}

static void PickColor(BOOL bBack)
{
    static CHOOSECOLOR cc;
    static COLORREF acrCustom[16];
    memset(&cc, 0, sizeof(cc));
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = g_hMainWnd;
    cc.lpCustColors = acrCustom;
    cc.rgbResult = bBack ? g_Palette.crBack : g_Palette.crFore;
    cc.Flags = CC_RGBINIT;
    if (!ChooseColor(&cc)) return;
    if (bBack) Palette_SetBackColor(&g_Palette, cc.rgbResult);
    else       Palette_SetForeColor(&g_Palette, cc.rgbResult);
}

BOOL CALLBACK SizeDlgProc(HWND hdlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    int cx, cy;
    BOOL a, b;
    switch (msg)
    {
    case WM_INITDIALOG:
        SetDlgItemInt(hdlg, IDC_WIDTH, g_Canvas.cxImage, FALSE);
        SetDlgItemInt(hdlg, IDC_HEIGHT, g_Canvas.cyImage, FALSE);
        return TRUE;
    case WM_COMMAND:
        if (wParam == IDOK)
        {
            cx = GetDlgItemInt(hdlg, IDC_WIDTH, &a, FALSE);
            cy = GetDlgItemInt(hdlg, IDC_HEIGHT, &b, FALSE);
            if (!a || !b || cx < 1 || cy < 1 || cx > MAX_IMAGE || cy > MAX_IMAGE)
            {
                MessageBox(hdlg, T("Breite und H\xF6he von 1 bis 2048 Punkten eingeben.",
                                   "Enter a width and height from 1 to 2048 pixels."),
                           "Paintbrush", MB_OK | MB_ICONEXCLAMATION);
                return TRUE;
            }
            EndDialog(hdlg, IDOK);
            if (cx != g_Canvas.cxImage || cy != g_Canvas.cyImage)
            {
                Undo_Save();
                if (Canvas_ResizeImage(&g_Canvas, cx, cy))
                    SetDirty(TRUE);
            }
        }
        else if (wParam == IDCANCEL)
            EndDialog(hdlg, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static BOOL CopySelection(void)
{
    HBITMAP hbm = Sel_GetBitmap();
    if (hbm && Clipboard_Copy(g_hMainWnd, hbm))
        return TRUE;
    Paint_Error(T("Der Bereich lie\xDF sich nicht kopieren.", "Cannot copy the area."));
    return FALSE;
}

static void Command(WORD id)
{
    HWND hEdit = TextEdit_Wnd();
    HBITMAP hbm;

    if (id >= IDM_TB_FREESEL && id < IDM_TB_FREESEL + NUM_TOOLS)
    {
        SelectTool(id - IDM_TB_FREESEL);
        return;
    }
    if (id >= IDM_WIDTH_FIRST && id <= IDM_WIDTH_LAST)
    {
        g_nWidth = s_anWidth[id - IDM_WIDTH_FIRST];
        return;
    }
    if (hEdit)                          /* Bearbeiten gilt dem Text     */
        switch (id)
        {
        case IDM_EDIT_UNDO:  SendMessage(hEdit, WM_UNDO, 0, 0L); return;
        case IDM_EDIT_CUT:   SendMessage(hEdit, WM_CUT, 0, 0L); return;
        case IDM_EDIT_COPY:  SendMessage(hEdit, WM_COPY, 0, 0L); return;
        case IDM_EDIT_PASTE:
            if (IsClipboardFormatAvailable(CF_TEXT))
            {
                SendMessage(hEdit, WM_PASTE, 0, 0L);
                return;
            }
            break;
        case IDM_EDIT_CLEAR: SendMessage(hEdit, WM_CLEAR, 0, 0L); return;
        case IDM_EDIT_FONT:  TextEdit_ChooseFont(g_hMainWnd); return;
        }
    if (id >= IDM_IMAGE_INVERT && id <= IDM_IMAGE_CLEAR)
        Settle();

    switch (id)
    {
    case IDM_FILE_NEW:
        if (!AskSave()) break;
        Undo_Free();
        PatBlt(g_Canvas.hdcMem, 0, 0, g_Canvas.cxImage, g_Canvas.cyImage, WHITENESS);
        s_szFile[0] = 0;
        s_nBits = 0;
        SetDirty(FALSE);
        UpdateTitle();
        Canvas_SetZoom(&g_Canvas, 1, 0, 0);
        break;
    case IDM_FILE_OPEN:
    {
        char szName[MAX_FILE];
        szName[0] = 0;
        if (AskSave() && AskFile(FALSE, szName, NULL))
            DoOpen(szName);
        break;
    }
    case IDM_FILE_SAVE:   DoSave(FALSE); break;
    case IDM_FILE_SAVEAS: DoSave(TRUE); break;
    case IDM_FILE_PRINT:
        Settle();
        UpdateWindow(g_Canvas.hWnd);
        PrintImage(g_hMainWnd, FileTitle());
        break;
    case IDM_FILE_EXIT:   SendMessage(g_hMainWnd, WM_CLOSE, 0, 0L); break;

    case IDM_EDIT_UNDO:
        Tool_Finish();
        if (!Undo_Swap()) MessageBeep(0);
        break;
    case IDM_EDIT_CUT:
        if (!g_bHasSelection) break;
        if (CopySelection())            /* sonst waere er verloren      */
            Sel_Clear();
        break;
    case IDM_EDIT_COPY:
        if (g_bHasSelection) CopySelection();
        break;
    case IDM_EDIT_PASTE:
        hbm = Clipboard_Paste(g_hMainWnd);
        if (!hbm)
        {
            Paint_Error(T("In der Zwischenablage ist kein Bild.", "There is no picture on the Clipboard."));
            break;
        }
        SelectTool(TOOL_SELECT);
        Sel_Paste(hbm);
        break;
    case IDM_EDIT_CLEAR:  Sel_Clear(); break;
    case IDM_EDIT_SELECTALL:
        SelectTool(TOOL_SELECT);
        Sel_SelectAll();
        break;
    case IDM_EDIT_FORECOLOR: PickColor(FALSE); break;
    case IDM_EDIT_BACKCOLOR: PickColor(TRUE); break;
    case IDM_EDIT_FONT:   TextEdit_ChooseFont(g_hMainWnd); break;
    case IDM_FILLSHAPES:  g_bFillShapes = !g_bFillShapes; break;

    case IDM_IMAGE_INVERT: Image_Invert(); break;
    case IDM_IMAGE_FLIPH:  Undo_Save(); Image_Flip(TRUE); break;
    case IDM_IMAGE_FLIPV:  Undo_Save(); Image_Flip(FALSE); break;
    case IDM_IMAGE_ROT90:  Image_Rotate(90); break;
    case IDM_IMAGE_ROT180: Image_Rotate(180); break;
    case IDM_IMAGE_ROT270: Image_Rotate(270); break;
    case IDM_IMAGE_CLEAR:  Image_Clear(); break;
    case IDM_IMAGE_SIZE:
    {
        FARPROC fp = MakeProcInstance((FARPROC)SizeDlgProc, g_hInst);
        DialogBox(g_hInst, T("GROESSE", "SIZE"), g_hMainWnd, (DLGPROC)fp);
        FreeProcInstance(fp);
        break;
    }

    case IDM_VIEW_ZOOM1: Tool_Finish(); Canvas_SetZoom(&g_Canvas, 1, 0, 0); break;
    case IDM_VIEW_ZOOM2: Tool_Finish(); Canvas_SetZoom(&g_Canvas, 2, 0, 0); break;
    case IDM_VIEW_ZOOM4: Tool_Finish(); Canvas_SetZoom(&g_Canvas, 4, 0, 0); break;
    case IDM_VIEW_ZOOM8: Tool_Finish(); Canvas_SetZoom(&g_Canvas, 8, 0, 0); break;
    case IDM_VIEW_GRID:  Canvas_SetGrid(&g_Canvas, !g_Canvas.bGrid); break;
    case IDM_VIEW_TOOLBOX:
        s_bShowTools = !s_bShowTools;
        Toolbox_Show(&g_Toolbox, s_bShowTools);
        Layout();
        break;
    case IDM_VIEW_PALETTE:
        s_bShowPalette = !s_bShowPalette;
        ShowWindow(g_Palette.hWnd, s_bShowPalette ? SW_SHOW : SW_HIDE);
        Layout();
        break;

    case AT_IDHELP:
        AtHelp(g_hMainWnd, HLP_PBRUSH);
        break;

    case IDM_HELP_ABOUT:
        MessageBox(g_hMainWnd,
                   T("Paintbrush f\xFCr AT-DOS\n\nNach \x84Paint 3.0\x93 aus osFree, das auf\n"
                     "ReactOS Paint beruht (LGPL).",
                     "Paintbrush for AT-DOS\n\nBased on Paint 3.0 from osFree,\n"
                     "derived from ReactOS Paint (LGPL)."),
                   "Info", MB_OK | MB_ICONINFORMATION);
        break;
    }
}

static void Check(HMENU hMenu, WORD id, BOOL b)
{
    CheckMenuItem(hMenu, id, MF_BYCOMMAND | (b ? MF_CHECKED : MF_UNCHECKED));
}

static void InitMenu(HMENU hMenu)
{
    BOOL bSel = g_bHasSelection || TextEdit_Wnd() != NULL;
    UINT f = bSel ? MF_ENABLED : MF_GRAYED;
    int i;
    EnableMenuItem(hMenu, IDM_EDIT_CUT, f);
    EnableMenuItem(hMenu, IDM_EDIT_COPY, f);
    EnableMenuItem(hMenu, IDM_EDIT_CLEAR, f);
    EnableMenuItem(hMenu, IDM_EDIT_PASTE, IsClipboardFormatAvailable(CF_BITMAP) ||
                   (TextEdit_Wnd() && IsClipboardFormatAvailable(CF_TEXT)) ? MF_ENABLED : MF_GRAYED);
    for (i = 0; i < NUM_TOOLS; i++)
        Check(hMenu, IDM_TB_FREESEL + i, i == g_nTool);
    for (i = 0; i < 5; i++)
        Check(hMenu, IDM_WIDTH_FIRST + i, s_anWidth[i] == g_nWidth);
    Check(hMenu, IDM_FILLSHAPES, g_bFillShapes);
    for (i = 0; i < 4; i++)
        Check(hMenu, IDM_VIEW_ZOOM1 + i, g_Canvas.nZoom == 1 << i);
    Check(hMenu, IDM_VIEW_GRID, g_Canvas.bGrid);
    Check(hMenu, IDM_VIEW_TOOLBOX, s_bShowTools);
    Check(hMenu, IDM_VIEW_PALETTE, s_bShowPalette);
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
        g_hMainWnd = hwnd;
        if (!Canvas_Init(&g_Canvas, hwnd, g_hInst) || !Toolbox_Init(&g_Toolbox, hwnd, g_hInst) ||
            !Palette_Init(&g_Palette, hwnd, g_hInst))
            return -1;
        SelectTool(TOOL_PEN);
        Layout();
        return 0;

    case WM_SIZE:
        Layout();
        return 0;

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_LEFT:  SendMessage(g_Canvas.hWnd, WM_HSCROLL, SB_LINEUP, 0L); break;
        case VK_RIGHT: SendMessage(g_Canvas.hWnd, WM_HSCROLL, SB_LINEDOWN, 0L); break;
        case VK_UP:    SendMessage(g_Canvas.hWnd, WM_VSCROLL, SB_LINEUP, 0L); break;
        case VK_DOWN:  SendMessage(g_Canvas.hWnd, WM_VSCROLL, SB_LINEDOWN, 0L); break;
        case VK_PRIOR: SendMessage(g_Canvas.hWnd, WM_VSCROLL, SB_PAGEUP, 0L); break;
        case VK_NEXT:  SendMessage(g_Canvas.hWnd, WM_VSCROLL, SB_PAGEDOWN, 0L); break;
        }
        return 0;

    case WM_INITMENU:
        InitMenu((HMENU)wParam);
        return 0;

    case WM_COMMAND:
        Command(wParam);
        return 0;

    case WM_CLOSE:
        if (AskSave())
            DestroyWindow(hwnd);
        return 0;

    case WM_QUERYENDSESSION:
        return AskSave();

    case WM_DESTROY:
        Tool_Cancel();
        Undo_Free();
        Canvas_Free(&g_Canvas);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

/* SET LANG=EN wie bei den Programmen des Systems */
static BOOL IsEnglish(void)
{
    LPSTR p = GetDOSEnvironment();
    for (; *p; p += lstrlen(p) + 1)
        if (p[0] == 'L' && p[1] == 'A' && p[2] == 'N' && p[3] == 'G' && p[4] == '=')
            return (p[5] | 32) == 'e' && (p[6] | 32) == 'n';
    return FALSE;
}

int PASCAL WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    WNDCLASS wc;
    MSG msg;
    HACCEL hAccel;
    int n, cx = GetSystemMetrics(SM_CXSCREEN), cy = GetSystemMetrics(SM_CYSCREEN);

    g_hInst = hInstance;
    g_bEnglish = IsEnglish();

    if (!hPrevInstance)
    {
        memset(&wc, 0, sizeof(wc));
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = MainWndProc;
        wc.hInstance = hInstance;
        wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(1));
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = GetStockObject(LTGRAY_BRUSH);
        wc.lpszClassName = "PaintClass";
        if (!RegisterClass(&wc) || !RegisterCanvasClass(hInstance)) return FALSE;
    }

    if (cx > 640)                       /* sonst den ganzen Bildschirm  */
    {
        cx = 640;
        cy = 480;
    }
    g_hMainWnd = CreateWindow("PaintClass", "Paintbrush",
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                              cx < 640 ? 0 : CW_USEDEFAULT, 0, cx, cy, NULL,
                              LoadMenu(hInstance, T("MENUE", "MENUEN")), hInstance, NULL);
    if (!g_hMainWnd) return FALSE;
    UpdateTitle();
    ShowWindow(g_hMainWnd, nCmdShow);
    UpdateWindow(g_hMainWnd);
    hAccel = LoadAccelerators(hInstance, "TASTEN");

    while (*lpCmdLine == ' ') lpCmdLine++;
    if (*lpCmdLine == '"')              /* "C:\Lange Datei.BMP"         */
    {
        for (n = 0; lpCmdLine[n + 1] && lpCmdLine[n + 1] != '"'; n++)
            lpCmdLine[n] = lpCmdLine[n + 1];
        lpCmdLine[n] = 0;
    }
    if (*lpCmdLine) DoOpen(lpCmdLine);

    while (GetMessage(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
        {
            if (Tool_Cancel()) continue;
        }
        /* im Textfeld gehoeren Strg+C, Entf ... dem Text */
        if (!(TextEdit_Wnd() && msg.hwnd == TextEdit_Wnd()) &&
            TranslateAccelerator(g_hMainWnd, hAccel, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return msg.wParam;
}
