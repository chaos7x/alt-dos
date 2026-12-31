/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - windows.h fuer die Win16-Programme aus osfree/ als FAPI32-Programme
 *
 * Kein Win32: die Namen von Windows 3.1 zeigen auf die Aufrufe der Oberflaeche
 * (kernel7/gui/atgui.h, docs/GUI-REFERENZ.md), was sie nicht hat, steht in win.c. Nur,
 * was Kartei und Paintbrush benutzen.
 *
 * WORD und short bleiben 16 Bit (Dateiaufbauten), int, UINT und alle Griffe haben 32.
 * Wie in den Quellen erwartet, stecken Koordinaten als zwei Worte in lParam. */
#ifndef K7_WINDOWS_H
#define K7_WINDOWS_H
#include "atgui.h"
#include <stdarg.h>

typedef uint16_t w_word;
#define WORD    w_word
#undef NULL
#define NULL    0
#undef LOWORD                           /* mit Vorzeichen: Maus links vom Fenster */
#undef HIWORD
#define LOWORD(l)       ((int)(int16_t)(l))
#define HIWORD(l)       ((int)(int16_t)((uint32_t)(l) >> 16))
#define MAKELPARAM      MAKELONG
#define LOBYTE(w)       ((BYTE)(w))
#define HIBYTE(w)       ((BYTE)((w) >> 8))
#define MAKEINTRESOURCE(i) ((LPCSTR)(uintptr_t)(uint16_t)(i))
#ifndef max
#define max(a, b)       ((a) > (b) ? (a) : (b))
#define min(a, b)       ((a) < (b) ? (a) : (b))
#endif

#define FAR
#define NEAR
#define far
#define PASCAL
#define WINAPI
#define CALLBACK
#define _export
#define __export
#define VOID    void
#define CONST   const
#ifndef TRUE
#define TRUE    1
#define FALSE   0
#endif
typedef unsigned UINT, WPARAM, ATOM, HINSTANCE, HANDLE, HACCEL;
typedef struct w_rgn *HRGN;
typedef int     HFILE;
typedef long    LONG, LPARAM, LRESULT;
typedef DWORD   COLORREF;
typedef char    *LPSTR, *PSTR;
typedef const char *LPCSTR;
typedef void    *LPVOID, *HGLOBAL, *HLOCAL;
typedef BYTE    *LPBYTE;
typedef WORD    *LPWORD;
typedef DWORD   *LPDWORD;
typedef BOOL    *LPBOOL;
typedef int     *LPINT;
typedef RECT    *LPRECT, *PRECT;
typedef POINT   *LPPOINT;
typedef CREATESTRUCT *LPCREATESTRUCT;
typedef DRAWITEMSTRUCT *LPDRAWITEMSTRUCT;
typedef MINMAXINFO *LPMINMAXINFO;
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef void    (*FARPROC)(void);
typedef void    *DLGPROC;
typedef struct {
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra, cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCSTR lpszMenuName, lpszClassName;
} WNDCLASS;

#pragma pack(push, 1)
typedef struct { uint16_t bfType; uint32_t bfSize; uint16_t bfReserved1, bfReserved2; uint32_t bfOffBits; }
    BITMAPFILEHEADER;
typedef struct { uint32_t bcSize; uint16_t bcWidth, bcHeight, bcPlanes, bcBitCount; } BITMAPCOREHEADER;
typedef struct { uint32_t biSize; int32_t biWidth, biHeight; uint16_t biPlanes, biBitCount;
                 uint32_t biCompression, biSizeImage; int32_t biXPelsPerMeter, biYPelsPerMeter;
                 uint32_t biClrUsed, biClrImportant; } BITMAPINFOHEADER, *LPBITMAPINFOHEADER;
#pragma pack(pop)
typedef struct { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef BITMAPCOREHEADER *LPBITMAPCOREHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO, *LPBITMAPINFO;
typedef struct { int bmType, bmWidth, bmHeight, bmWidthBytes; BYTE bmPlanes, bmBitsPixel; void *bmBits; }
    BITMAP;
typedef struct { BYTE cBytes; char szPathName[128]; } OFSTRUCT;

/* --- Nummern, die die Oberflaeche nicht nennt */
#ifndef SM_MOUSEPRESENT
#define SM_MOUSEPRESENT 19
#endif
#define HWND_DESKTOP    0
#ifndef WHITENESS
#define WHITENESS       0x00FF0062UL
#endif
#define BI_RGB          0
#define BI_RLE8         1
#define BI_RLE4         2
#define DIB_RGB_COLORS  0
#define COLORONCOLOR    3
#define FLOODFILLSURFACE 1
#define ALTERNATE       1
#define R2_NOTXORPEN    10
#define R2_COPYPEN      13
#define CF_BITMAP       2
#define EM_GETRECT      (WM_USER + 2)
#define GMEM_FIXED      0
#define GMEM_MOVEABLE   2
#define GMEM_ZEROINIT   0x40
#define OF_READ         0
#define OF_WRITE        1
#define OF_SHARE_DENY_WRITE 0x20
#define OF_SHARE_DENY_NONE 0x40
#define HFILE_ERROR     (-1)
#define OF_CREATE       0x1000
#define OF_EXIST        0x4000
#define COLOR_BTNHIGHLIGHT 20
#define DT_TOP          0
#define DT_NOCLIP       0x100
#define PS_DOT          2
#define SW_HIDE         0
#define IDC_SIZENWSE    ((LPCSTR)32642)
#define IDC_SIZEWE      ((LPCSTR)32644)
#define IDC_SIZENS      ((LPCSTR)32645)
#define IDC_IBEAM       ((LPCSTR)32513)
#define IDC_CROSS       ((LPCSTR)32515)

/* --- dieselben Aufrufe wie in der Oberflaeche */
#define OemToAnsi       GuiOemToAnsi
#define BeginPaint      GuiBeginPaint
#define EndPaint        GuiEndPaint
#define GetDC           GuiGetDC
#define ReleaseDC       GuiReleaseDC
#define PatBlt          GuiPatBlt
#define CreateCompatibleDC GuiCreateCompatibleDC
#define CreateCompatibleBitmap GuiCreateCompatibleBitmap
#define DeleteDC        GuiDeleteDC
#define SelectObject    GuiSelectObject
#define GetStockObject  GuiGetStockObject
#define CreatePen       GuiCreatePen
#define CreateSolidBrush GuiCreateSolidBrush
#define CreateFontIndirect GuiCreateFontIndirect
#define GetDeviceCaps   GuiGetDeviceCaps
#define MoveTo          GuiMoveTo
#define LineTo          GuiLineTo
#define RoundRect       GuiRoundRect
#define Ellipse         GuiEllipse
#define Polygon         GuiPolygon
#define SetPixel        GuiSetPixel
#define FillRect        GuiFillRect
#define FrameRect       GuiFrameRect
#define InvertRect      GuiInvertRect
#define DrawText        GuiDrawText
#define TextOut         GuiTextOut
#define GetTextExtent   GuiGetTextExtent
#define GetTextMetrics  GuiGetTextMetrics
#define SetTextColor    GuiSetTextColor
#define SetBkColor      GuiSetBkColor
#define SetBkMode(d, m) (GuiSetBkMode(d, m), OPAQUE)
#define GetSysColor     GuiGetSysColor
#define GetSystemMetrics(i) ((i) == SM_MOUSEPRESENT ? 1 : GuiGetSystemMetrics(i))
#define CheckDlgButton  GuiCheckDlgButton
#define IsDlgButtonChecked GuiIsDlgButtonChecked
#define CheckMenuItem   GuiCheckMenuItem
#define EnableMenuItem  GuiEnableMenuItem
#define GetMenu         GuiGetMenu
#define ClientToScreen  GuiClientToScreen
#define ScreenToClient  GuiScreenToClient
#define GetCursorPos    GuiGetCursorPos
#define SetCursorPos    GuiSetCursorPos
#define ShowCursor      GuiShowCursor
#define SetCapture      GuiSetCapture
#define ReleaseCapture  GuiReleaseCapture
#define DefWindowProc   GuiDefWindowProc
#define DestroyWindow   GuiDestroyWindow
#define DispatchMessage GuiDispatchMessage
#define TranslateMessage GuiTranslateMessage
#define GetMessage      GuiGetMessage
#define PeekMessage     GuiPeekMessage
#define PostMessage     GuiPostMessage
#define SendMessage(h, m, w, l) GuiSendMessage(h, m, w, (DWORD)(l))
#define SendDlgItemMessage(h, i, m, w, l) GuiSendDlgItemMessage(h, i, m, w, (DWORD)(l))
#define PostQuitMessage GuiPostQuitMessage
#define EndDialog       GuiEndDialog
#define IsDialogMessage GuiIsDialogMessage
#define GetClientRect   GuiGetClientRect
#define GetWindowRect   GuiGetWindowRect
#define GetDlgItem      GuiGetDlgItem
#define GetDlgItemText  GuiGetDlgItemText
#define SetDlgItemText  GuiSetDlgItemText
#define GetWindowText   GuiGetWindowText
#define GetWindowTextLength GuiGetWindowTextLength
#define SetWindowText   GuiSetWindowText
#define GetWindowLong   GuiGetWindowLong
#define SetWindowLong(h, i, v) GuiSetWindowLong(h, i, (long)(v))
#define CallWindowProc(f, h, m, w, l) GuiCallWindowProc((DWORD)(f), h, m, w, l)
#define InvalidateRect  GuiInvalidateRect
#define UpdateWindow    GuiUpdateWindow
#define ShowWindow      GuiShowWindow
#define MoveWindow      GuiMoveWindow
#define SetWindowPos    GuiSetWindowPos
#define IsWindowVisible GuiIsWindowVisible
#define ScrollWindow    GuiScrollWindow
#define SetScrollPos    GuiSetScrollPos
#define SetScrollRange  GuiSetScrollRange
#define SetFocus        GuiSetFocus
#define GetFocus        GuiGetFocus
#define SetTimer(h, i, ms, f) GuiSetTimer(h, i, ms)
#define KillTimer       GuiKillTimer
#define MessageBox      GuiMessageBox
#define MessageBeep     GuiMessageBeep
#define OpenClipboard   GuiOpenClipboard
#define CloseClipboard  GuiCloseClipboard
#define StartPage       GuiStartPage
#define EndPage         GuiEndPage
#define StretchDIBits(d, x, y, w, h, sx, sy, sw, sh, p, bi, use, rop) \
    GuiStretchDIBits(d, x, y, w, h, sx, sy, sw, sh, p, 0, bi, 0, rop)
#define SetCursor(c)    ((void)(c))     /* es gibt nur den Pfeil */
#define LoadCursor(i, n) ((HCURSOR)1)
#define DestroyCursor(c) ((void)(c))
#define LoadIcon(i, n)  0               /* das Symbol steht in der Programmdatei */
#define MakeProcInstance(f, i) (f)
#define FreeProcInstance(f) ((void)(f))
#define ShellAbout      GuiAbout
#define GetCurrentTime  GetTickCount
#define WriteProfileString(s, k, v) GuiWriteProfile("WIN.INI", s, k, v)
#define GetProfileString(s, k, d, b, n) GuiGetProfile("WIN.INI", s, k, d, b, n)
#define WritePrivateProfileString(s, k, v, f) GuiWriteProfile(f, s, k, v)
#define GetPrivateProfileString(s, k, d, b, n, f) GuiGetProfile(f, s, k, d, b, n)
#define GetPrivateProfileInt(s, k, d, f) ((int)GuiGetProfileInt(f, s, k, d))
#define DialogBox(i, n, h, f) w_dialog(n, h, (GUIPROC)(f), 1)
#define CreateDialog(i, n, h, f) ((HWND)w_dialog(n, h, (GUIPROC)(f), 0))
#define CreateWindow(c, t, s, x, y, w, h, p, m, i, d) \
    w_create(c, t, s, x, y, w, h, p, (unsigned)(m), (DWORD)(uintptr_t)(d))
#define wsprintf        sprintf
#define wvsprintf       vsprintf
#define lstrcpy         strcpy
#define lstrlen         (int)strlen
#define lstrcmp         strcmp

/* --- gdi.c: Zeichnen in Bilder im Speicher, was nur Paintbrush braucht */
typedef struct { int cbSize; LPCSTR lpszDocName, lpszOutput; } DOCINFO;
int  StartDoc(HDC h, const DOCINFO *d);
#define EndDoc          GuiEndDoc
#define AbortDoc(h)     ((void)0)       /* DeleteDC ohne EndDoc verwirft den Auftrag */
void BitBlt(HDC h, int x, int y, int w, int hh, HDC s, int sx, int sy, DWORD rop);
void StretchBlt(HDC h, int x, int y, int w, int hh, HDC s, int sx, int sy, int sw, int sh, DWORD rop);
#define SetStretchBltMode(h, m) ((void)(h))
void Rectangle(HDC h, int l, int t, int r, int b);
int  SetROP2(HDC h, int rop);           /* nur fuer Rectangle: gestrichelter Rahmen */
void Polyline(HDC h, const POINT *p, int n);
COLORREF GetPixel(HDC h, int x, int y);
BOOL ExtFloodFill(HDC h, int x, int y, COLORREF c, UINT how);
void SetWindowOrg(HDC h, int x, int y);
int  SaveDC(HDC h);
void RestoreDC(HDC h, int n);
void IntersectClipRect(HDC h, int l, int t, int r, int b);
HRGN CreatePolygonRgn(const POINT *p, int n, int mode);
void OffsetRgn(HRGN g, int x, int y);
void FillRgn(HDC h, HRGN g, HBRUSH b);
void SelectClipRgn(HDC h, HRGN g);      /* nur fuer BitBlt */
int  w_object(HBITMAP b, BITMAP *m);
#define GetObject(h, n, p) w_object(h, (BITMAP *)(void *)(p))
int  GetDIBits(HDC h, HBITMAP b, int start, int n, void *bits, BITMAPINFO *bi, UINT use);
int  SetDIBits(HDC h, HBITMAP b, int start, int n, const void *bits, const BITMAPINFO *bi, UINT use);
void w_delete(uintptr_t h);
#define DeleteObject(h) w_delete((uintptr_t)(h))
BOOL EmptyClipboard(void);
BOOL IsClipboardFormatAvailable(UINT f);
void SetClipboardData(UINT f, HBITMAP b);       /* nur CF_BITMAP */
HBITMAP GetClipboardData(UINT f);

/* --- win.c */
int  WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show);
int  w_dialog(LPCSTR name, HWND owner, GUIPROC f, int modal);
HWND w_create(LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND parent,
              unsigned menu, DWORD param);
ATOM RegisterClass(const WNDCLASS *c);
void AdjustWindowRect(RECT *r, DWORD style, BOOL menu);
HBRUSH GetClassWord(HWND h, int i);     /* nur GCW_HBRBACKGROUND */
HBRUSH SetClassWord(HWND h, int i, HBRUSH b);
int  LoadString(HINSTANCE i, UINT id, LPSTR b, int n);
HBITMAP LoadBitmap(HINSTANCE i, LPCSTR name);
HMENU LoadMenu(HINSTANCE i, LPCSTR name);
HACCEL LoadAccelerators(HINSTANCE i, LPCSTR name);
BOOL TranslateAccelerator(HWND h, HACCEL a, MSG *m);
void SetDlgItemInt(HWND h, int id, UINT v, BOOL sign);
UINT GetDlgItemInt(HWND h, int id, BOOL *ok, BOOL sign);
void SetRect(RECT *r, int l, int t, int rr, int b);
void SetRectEmpty(RECT *r);
void OffsetRect(RECT *r, int dx, int dy);
void InflateRect(RECT *r, int dx, int dy);
BOOL IsRectEmpty(const RECT *r);
BOOL IntersectRect(RECT *d, const RECT *a, const RECT *b);
BOOL PtInRect(const RECT *r, POINT p);
DWORD GetTickCount(void);
LPSTR lstrcpyn(LPSTR d, LPCSTR s, int n);
LPSTR AnsiUpper(LPSTR s);
LPSTR GetDOSEnvironment(void);
HGLOBAL GlobalAlloc(UINT fl, DWORD n);
HGLOBAL GlobalFree(HGLOBAL h);
#define GlobalLock(h)   ((void *)(h))
#define GlobalUnlock(h) ((void)(h))
HFILE OpenFile(LPCSTR name, OFSTRUCT *of, UINT mode);
UINT _lread(HFILE h, void *p, UINT n);
UINT _lwrite(HFILE h, const void *p, UINT n);
LONG _llseek(HFILE h, LONG at, int from);
HFILE _lclose(HFILE h);
int  sprintf(char *d, const char *f, ...);
int  vsprintf(char *d, const char *f, va_list ap);
#endif
