/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * atgui.h - Programme der Oberflaeche (FX-Prozesse, docs/GUI-NATIV.md)
 *
 * Eigene Schnittstelle zum Kern von GUI.EXE: Fenster, Nachrichten,
 * Zeichnen, Menues, Dialoge. Die Nachrichten- und Stilnummern sind die
 * bekannten (der Kern bedient damit auch das Teilsystem Win16), die
 * Funktionen heissen Gui... und nehmen nahe Zeiger ins eigene DS. Texte
 * sind ANSI (Latin-1) wie in der ganzen Oberflaeche.
 *
 * Ablauf: GuiInit(Name) -> Klassen/Fenster anlegen -> GuiRun() (oder eigene
 * Schleife mit GuiGetMessage/GuiTranslateMessage/GuiDispatchMessage).
 * Fensterprozeduren: long proc(HWND, WORD msg, WORD wp, DWORD lp).
 * Zeiger in lp (WM_CREATE, WM_GETTEXT ...) sind Fernzeiger.
 */
#ifndef ATGUI_H
#define ATGUI_H

typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;
typedef short          BOOL;
typedef WORD HWND, HDC, HMENU, HBRUSH, HPEN, HFONT, HBITMAP, HICON, HCURSOR, HGDIOBJ;
typedef long (*GUIPROC)(HWND h, WORD m, WORD wp, DWORD lp);

typedef struct { short left, top, right, bottom; } RECT;
typedef struct { short x, y; } POINT;
typedef struct { HWND hwnd; WORD message, wParam; DWORD lParam; DWORD time; POINT pt; } MSG;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore, fIncUpdate;
                 BYTE rgbReserved[16]; } PAINTSTRUCT;
typedef struct { short tmHeight, tmAscent, tmDescent, tmInternalLeading,
                 tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight;
                 BYTE tmItalic, tmUnderlined, tmStruckOut, tmFirstChar,
                 tmLastChar, tmDefaultChar, tmBreakChar, tmPitchAndFamily,
                 tmCharSet;
                 short tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY; } TEXTMETRIC;
typedef struct { short lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
                 BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet,
                 lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
                 char lfFaceName[32]; } LOGFONT;
typedef struct { DWORD lpCreateParams; WORD hInstance, hMenu, hwndParent;
                 short cy, cx, y, x; DWORD style;
                 const char __far *lpszName, __far *lpszClass; DWORD dwExStyle; } CREATESTRUCT;
typedef struct { WORD CtlType, CtlID, itemID, itemAction, itemState;
                 HWND hwndItem; HDC hDC; RECT rcItem; DWORD itemData; } DRAWITEMSTRUCT;
typedef struct { WORD CtlType, CtlID, itemID, itemWidth, itemHeight;
                 DWORD itemData; } MEASUREITEMSTRUCT;
typedef struct { POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize,
                 ptMaxTrackSize; } MINMAXINFO;

#define LOWORD(l)   ((WORD)(l))
#define HIWORD(l)   ((WORD)((DWORD)(l) >> 16))
#define MAKELONG(a, b) ((DWORD)(WORD)(a) | ((DWORD)(WORD)(b) << 16))
#define RGB(r, g, b) ((DWORD)(BYTE)(r) | ((DWORD)(BYTE)(g) << 8) | ((DWORD)(BYTE)(b) << 16))
#define CW_USEDEFAULT ((short)0x8000)

/* Nachrichten */
#define WM_CREATE 0x0001
#define WM_DESTROY 0x0002
#define WM_MOVE 0x0003
#define WM_SIZE 0x0005
#define WM_ACTIVATE 0x0006
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_ENABLE 0x000A
#define WM_SETTEXT 0x000C
#define WM_GETTEXT 0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_SYSCOLORCHANGE 0x0015
#define WM_QUERYENDSESSION 0x0011
#define WM_QUIT 0x0012
#define WM_ERASEBKGND 0x0014
#define WM_SHOWWINDOW 0x0018
#define WM_SETCURSOR 0x0020
#define WM_GETMINMAXINFO 0x0024
#define WM_DRAWITEM 0x002B
#define WM_MEASUREITEM 0x002C
#define WM_SETFONT 0x0030
#define WM_NCCREATE 0x0081
#define WM_NCDESTROY 0x0082
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSCHAR 0x0106
#define WM_INITDIALOG 0x0110
#define WM_COMMAND 0x0111
#define WM_NEXTDLGCTL 0x0028
#define WM_SYSCOMMAND 0x0112
#define WM_TIMER 0x0113
#define WM_HSCROLL 0x0114
#define WM_VSCROLL 0x0115
#define WM_INITMENU 0x0116
#define WM_INITMENUPOPUP 0x0117
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_RBUTTONDBLCLK 0x0206
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MOUSEWHEEL 0x020A            /* wp = 120 je Raste, > 0 hoch    */
#define WM_CONTEXTMENU 0x007B           /* rechte Taste: wp = Fenster, lp =
                                           Bildschirmpunkt                */
#define WM_MDICREATE 0x0220
#define WM_MDIDESTROY 0x0221
#define WM_MDIACTIVATE 0x0222
#define WM_MDITILE 0x0226
#define WM_MDICASCADE 0x0227
#define WM_MDIICONARRANGE 0x0228
#define WM_MDIGETACTIVE 0x0229
#define WM_USER 0x0400

/* Fensterstile */
#define WS_OVERLAPPED 0x00000000L
#define WS_POPUP 0x80000000L
#define WS_CHILD 0x40000000L
#define WS_MINIMIZE 0x20000000L
#define WS_VISIBLE 0x10000000L
#define WS_DISABLED 0x08000000L
#define WS_CLIPSIBLINGS 0x04000000L
#define WS_CLIPCHILDREN 0x02000000L
#define WS_MAXIMIZE 0x01000000L
#define WS_CAPTION 0x00C00000L
#define WS_BORDER 0x00800000L
#define WS_DLGFRAME 0x00400000L
#define WS_VSCROLL 0x00200000L
#define WS_HSCROLL 0x00100000L
#define WS_SYSMENU 0x00080000L
#define WS_THICKFRAME 0x00040000L
#define WS_GROUP 0x00020000L
#define WS_TABSTOP 0x00010000L
#define WS_MINIMIZEBOX 0x00020000L
#define WS_MAXIMIZEBOX 0x00010000L
#define WS_OVERLAPPEDWINDOW 0x00CF0000L
#define WS_EX_DLGMODALFRAME 0x00000001L
#define WS_EX_NOPARENTNOTIFY 0x00000004L
#define WS_EX_TOPMOST 0x00000008L
#define GWL_WNDPROC (-4)                /* GuiGet/SetWindowLong           */
#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define GWW_HWNDPARENT (-8)             /* GuiGet/SetWindowWord           */
#define GWW_ID (-12)
#define DWL_MSGRESULT 0                 /* Antwort einer Dialogprozedur   */
#define CS_VREDRAW 0x0001
#define CS_HREDRAW 0x0002
#define CS_DBLCLKS 0x0008

/* Steuerelemente */
#define BS_PUSHBUTTON 0x00L
#define BS_DEFPUSHBUTTON 0x01L
#define BS_CHECKBOX 0x02L
#define BS_AUTOCHECKBOX 0x03L
#define BS_RADIOBUTTON 0x04L
#define BS_AUTORADIOBUTTON 0x09L
#define BS_GROUPBOX 0x07L
#define BS_OWNERDRAW 0x0BL
#define ES_LEFT 0x0000L
#define ES_MULTILINE 0x0004L
#define ES_PASSWORD 0x0020L
#define ES_AUTOVSCROLL 0x0040L
#define ES_AUTOHSCROLL 0x0080L
#define ES_READONLY 0x0800L
#define ES_WANTRETURN 0x1000L
#define SS_LEFT 0x00L
#define SS_CENTER 0x01L
#define SS_RIGHT 0x02L
#define SS_ICON 0x03L
#define LBS_NOTIFY 0x0001L
#define LBS_SORT 0x0002L
#define LBS_OWNERDRAWFIXED 0x0010L
#define LBS_HASSTRINGS 0x0040L
#define LBS_EXTENDEDSEL 0x0800L
#define LBS_USETABSTOPS 0x0080L
#define LBS_STANDARD 0x00A00003L
#define DS_3DLOOK 0x0004L          /* grauer Dialog: Felder vertieft */
#define CBS_DROPDOWN 0x0002L
#define CBS_DROPDOWNLIST 0x0003L
#define CBS_AUTOHSCROLL 0x0040L
#define BN_CLICKED 0
#define EN_CHANGE 0x0300
#define LBN_SELCHANGE 1
#define LBN_DBLCLK 2
#define LBN_SETFOCUS 4
#define LB_SETTABSTOPS (WM_USER + 19)
#define LB_GETTOPINDEX (WM_USER + 15)
#define LB_SETTOPINDEX (WM_USER + 24)
#define LB_FINDSTRING (WM_USER + 16)
#define CB_GETLBTEXT (WM_USER + 8)
#define CB_SELECTSTRING (WM_USER + 13)
#define CB_SHOWDROPDOWN (WM_USER + 15)
#define CBN_DBLCLK 2
#define CBN_CLOSEUP 8
#define CBN_SELCHANGE 1
#define CBN_EDITCHANGE 5
#define BM_GETCHECK (WM_USER + 0)
#define BM_SETCHECK (WM_USER + 1)
#define EM_GETSEL (WM_USER + 0)
#define EM_SETSEL (WM_USER + 1)
#define EM_REPLACESEL (WM_USER + 18)
#define EM_GETMODIFY (WM_USER + 8)
#define EM_SETMODIFY (WM_USER + 9)
#define EM_LIMITTEXT (WM_USER + 21)
#define EM_UNDO (WM_USER + 23)
#define EM_CANUNDO (WM_USER + 22)
#define EM_EMPTYUNDOBUFFER (WM_USER + 29)
#define EM_LINEFROMCHAR (WM_USER + 25)
#define EM_LINEINDEX (WM_USER + 11)
#define EM_GETLINECOUNT (WM_USER + 10)
#define EM_SETREADONLY (WM_USER + 31)
#define WM_UNDO 0x0304
#define LB_ADDSTRING (WM_USER + 1)
#define LB_INSERTSTRING (WM_USER + 2)
#define LB_DELETESTRING (WM_USER + 3)
#define LB_RESETCONTENT (WM_USER + 5)
#define LB_SETCURSEL (WM_USER + 7)
#define LB_GETSEL (WM_USER + 8)
#define LB_GETCURSEL (WM_USER + 9)
#define LB_GETTEXT (WM_USER + 10)
#define LB_GETTEXTLEN (WM_USER + 11)
#define LB_GETCOUNT (WM_USER + 12)
#define LB_SETITEMDATA (WM_USER + 27)
#define LB_GETITEMDATA (WM_USER + 26)
#define CB_LIMITTEXT (WM_USER + 1)
#define CB_ADDSTRING (WM_USER + 3)
#define CB_GETCURSEL (WM_USER + 7)
#define CB_RESETCONTENT (WM_USER + 11)
#define CB_SETCURSEL (WM_USER + 14)
#define WM_CUT 0x0300
#define WM_COPY 0x0301
#define WM_PASTE 0x0302
#define WM_CLEAR 0x0303
/* Zwischenablage (guiclip.c) */
#define WM_RENDERFORMAT 0x0305          /* wp = Format: jetzt liefern     */
#define WM_RENDERALLFORMATS 0x0306      /* Besitzer geht: alles liefern   */
#define WM_DESTROYCLIPBOARD 0x0307
#define WM_DRAWCLIPBOARD 0x0308
#define WM_CHANGECBCHAIN 0x030D
#define CF_TEXT 1                       /* ANSI, Zeilenende CR LF         */
#define CF_BITMAP 2                     /* Griff                          */
#define CF_METAFILEPICT 3
#define CF_SYLK 4
#define CF_DIF 5
#define CF_TIFF 6
#define CF_OEMTEXT 7                    /* Codepage der DOS-Programme     */
#define CF_DIB 8
#define CF_PALETTE 9                    /* Griff                          */
#define CF_PENDATA 10
#define CF_RIFF 11
#define CF_WAVE 12

/* ShowWindow, MessageBox, Menues */
#define SW_HIDE 0
#define SW_SHOWNA 8                     /* zeigen, ohne zu aktivieren     */
#define SW_SHOWNORMAL 1
#define SWP_NOSIZE 0x0001
#define SWP_NOMOVE 0x0002
#define SWP_NOZORDER 0x0004
#define SWP_NOREDRAW 0x0008
#define SWP_NOACTIVATE 0x0010
#define SWP_FRAMECHANGED 0x0020           /* Stil neu: Rahmen neu berechnen */
#define SWP_SHOWWINDOW 0x0040
#define SWP_HIDEWINDOW 0x0080
#define SW_SHOWMINIMIZED 2
#define SW_SHOWMAXIMIZED 3
#define SW_SHOW 5
#define SW_MINIMIZE 6
#define SW_RESTORE 9
#define MB_OK 0x0000
#define MB_OKCANCEL 0x0001
#define MB_YESNOCANCEL 0x0003
#define MB_YESNO 0x0004
#define MB_ICONHAND 0x0010
#define MB_ICONQUESTION 0x0020
#define MB_ICONEXCLAMATION 0x0030
#define MB_ICONINFORMATION 0x0040
#define IDOK 1
#define IDCANCEL 2
#define IDYES 6
#define IDNO 7
#define MF_STRING 0x0000
#define MF_GRAYED 0x0001
#define MF_DISABLED 0x0002
#define MF_CHECKED 0x0008
#define MF_UNCHECKED 0x0000
#define MF_ENABLED 0x0000
#define MF_POPUP 0x0010
#define MF_SEPARATOR 0x0800
#define MF_BYCOMMAND 0x0000
#define MF_BYPOSITION 0x0400

/* Zeichnen */
#define DT_LEFT 0x0000
#define DT_CENTER 0x0001
#define DT_RIGHT 0x0002
#define DT_VCENTER 0x0004
#define DT_WORDBREAK 0x0010
#define DT_SINGLELINE 0x0020
#define DT_EXPANDTABS 0x0040
#define DT_NOPREFIX 0x0800
#define DT_CALCRECT 0x0400
#define TRANSPARENT 1
#define OPAQUE 2
#define WHITE_BRUSH 0
#define LTGRAY_BRUSH 1
#define GRAY_BRUSH 2
#define DKGRAY_BRUSH 3
#define BLACK_BRUSH 4
#define NULL_BRUSH 5
#define WHITE_PEN 6
#define BLACK_PEN 7
#define NULL_PEN 8
#define SYSTEM_FONT 13
#define ANSI_VAR_FONT 12
#define PS_SOLID 0
#define PS_DOT 2
#define COLOR_WINDOW 5
#define COLOR_WINDOWTEXT 8
#define COLOR_BTNFACE 15
#define COLOR_BTNSHADOW 16
#define COLOR_BTNTEXT 18
#define COLOR_HIGHLIGHT 13
#define COLOR_HIGHLIGHTTEXT 14
#define COLOR_APPWORKSPACE 12
#define SRCCOPY 0x00CC0020L
#define PATCOPY 0x00F00021L
#define PATINVERT 0x005A0049L
#define DSTINVERT 0x00550009L
#define BLACKNESS 0x00000042L
#define WHITENESS 0x00FF0062L
#define HORZRES 8                       /* GuiGetDeviceCaps               */
#define VERTRES 10
#define BITSPIXEL 12
#define PLANES 14
#define NUMCOLORS 24
#define LOGPIXELSX 88
#define LOGPIXELSY 90
#define FW_NORMAL 400
#define FW_BOLD 700
#define SM_CXICONSPACING 38
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CXICON 11
#define SM_CYICON 12
#define SM_CYCAPTION 4
#define SM_CYMENU 15
#define IDC_ARROW 32512
#define IDC_WAIT 32514
#define IDI_APPLICATION 32512
#define SB_HORZ 0
#define SB_VERT 1
#define SBS_HORZ 0x0000L
#define SB_CTL 2
#define SB_LEFT 6
#define SB_RIGHT 7
#define SB_LINEUP 0
#define SB_LINEDOWN 1
#define SB_PAGEUP 2
#define SB_PAGEDOWN 3
#define SB_THUMBPOSITION 4
#define SB_THUMBTRACK 5
#define SB_TOP 6
#define SB_BOTTOM 7
#define SB_ENDSCROLL 8
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_SPACE 0x20
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_ESCAPE 0x1B
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_DELETE 0x2E
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77

/* ---- Verbindung ------------------------------------------------------ */
BOOL  GuiInit(const char *name);        /* 0 = keine Oberflaeche          */
void  GuiTerm(void);
int   GuiRun(void);                     /* Nachrichtenschleife -> wParam  */
DWORD GuiProc(GUIPROC f);               /* Prozedur fuer den Server       */
WORD  GuiInstance(void);                /* hInstance beim Server          */
void  GuiFlush(void);                   /* gesammelte Aufrufe schicken    */
/* Texte der Oberflaeche sind ANSI (Latin-1), Namen aus dem FAPI OEM
   (Codepage 437/850): umrechnen, d darf gleich s sein */
void  GuiOemToAnsi(const char *s, char *d);
void  GuiAnsiToOem(const char *s, char *d);

/* ---- Fenster --------------------------------------------------------- */
WORD  GuiRegisterClass(const char *name, GUIPROC proc, WORD style,
                       HBRUSH bg, HICON icon, WORD cbwnd);
BOOL  GuiUnregisterClass(const char *name);     /* 0: noch Fenster davon   */
void  GuiCreateChild(const char *cls, const char *title, DWORD style,
                     short x, short y, short cx, short cy, HWND parent, WORD id);
HWND  GuiCreateWindow(DWORD ex, const char *cls, const char *title, DWORD style,
                      short x, short y, short cx, short cy, HWND parent,
                      WORD menu_or_id, DWORD param);
BOOL  GuiDestroyWindow(HWND h);
BOOL  GuiShowWindow(HWND h, short cmd);
void  GuiUpdateWindow(HWND h);
void  GuiMoveWindow(HWND h, short x, short y, short cx, short cy, BOOL repaint);
void  GuiSetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD fl);
void  GuiGetClientRect(HWND h, RECT *r);
void  GuiGetWindowRect(HWND h, RECT *r);
void  GuiInvalidateRect(HWND h, const RECT *r, BOOL erase);
void  GuiScrollWindow(HWND h, short dx, short dy, const RECT *r, const RECT *clip);
void  GuiSetWindowText(HWND h, const char *s);
short GuiGetWindowText(HWND h, char *buf, short n);
short GuiGetWindowTextLength(HWND h);
HWND  GuiSetFocus(HWND h);
HWND  GuiGetFocus(void);
BOOL  GuiEnableWindow(HWND h, BOOL on);
BOOL  GuiIsWindow(HWND h);
BOOL  GuiIsWindowVisible(HWND h);
BOOL  GuiIsIconic(HWND h);
BOOL  GuiIsZoomed(HWND h);
HWND  GuiGetParent(HWND h);
HWND  GuiGetDlgItem(HWND h, short id);
void  GuiSetDlgItemText(HWND h, short id, const char *s);
short GuiGetDlgItemText(HWND h, short id, char *buf, short n);
void  GuiCheckDlgButton(HWND h, short id, WORD chk);
WORD  GuiIsDlgButtonChecked(HWND h, short id);
long  GuiSendDlgItemMessage(HWND h, short id, WORD m, WORD wp, DWORD lp);
HWND  GuiGetActiveWindow(void);
HWND  GuiSetActiveWindow(HWND h);
void  GuiBringWindowToTop(HWND h);
HWND  GuiGetDesktopWindow(void);
void  GuiScreenToClient(HWND h, POINT *p);
void  GuiClientToScreen(HWND h, POINT *p);
HWND  GuiSetCapture(HWND h);
void  GuiReleaseCapture(void);
void  GuiGetCursorPos(POINT *p);
short GuiGetKeyState(short vk);
short GuiGetSystemMetrics(short i);
DWORD GuiGetSysColor(short i);
void  GuiSetSysColors(short n, const short *idx, const DWORD *val);  /* Systemsteuerung */
void  GuiSetDoubleClickTime(WORD ms);
WORD  GuiGetDoubleClickTime(void);
BOOL  GuiSwapMouseButton(BOOL on);
/* SystemParametersInfo wie Windows 3.1: pv/n Daten fuer den Server (nur
   Schreiben, SPI_SET*), ini 1 = WIN.INI, 2 = WM_WININICHANGE */
BOOL  GuiSysParam(WORD act, WORD p, const void *pv, WORD n, WORD ini);
void  GuiSetCaretBlinkTime(WORD ms);
#define SPI_SETMOUSE 0x04
#define SPI_SETSCREENSAVETIMEOUT 0x0F
#define SPI_SETSCREENSAVEACTIVE 0x11
#define SPI_SETDESKWALLPAPER 0x14
#define SPI_SETDESKPATTERN 0x15
/* seit 6.8/5.8 (Systemsteuerung "Desktop", "Cursor") */
#define SPI_SETBORDER 0x06              /* gilt ab dem naechsten GUI-Start */
#define SPI_ICONHORIZONTALSPACING 0x0D
#define SPI_SETGRIDGRANULARITY 0x13     /* Raster in 8 Punkten, 0 = aus   */
#define SPI_SETICONTITLEWRAP 0x1A
#define SPI_SETFASTTASKSWITCH 0x24
#define SPI_SETDRAGFULLWINDOWS 0x25
#define SPI_SETCURSORS 0x57             /* WIN.INI [Cursors] neu lesen    */
#define WM_WININICHANGE 0x001A
/* Anzeige wechseln (16/256 Farben, Breite, Hoehe): 0 = ok, 1 = ging
   nicht (alter Modus bleibt), -1 = Fehler */
short GuiChangeDisplay(WORD colors, WORD cx, WORD cy);
/* Registry (HKEY_LOCAL_MACHINE\..., voller Pfad): DWORD-Wert schreiben
   (0 = ok) bzw. lesen (sonst def) */
long  GuiRegSetDword(const char *path, const char *name, DWORD v);
DWORD GuiRegGetDword(const char *path, const char *name, DWORD def);
void  GuiSetScrollRange(HWND h, short bar, short lo, short hi, BOOL redraw);
short GuiSetScrollPos(HWND h, short bar, short pos, BOOL redraw);
short GuiGetScrollPos(HWND h, short bar);
long  GuiSetWindowLong(HWND h, short i, long v);
long  GuiGetWindowLong(HWND h, short i);
WORD  GuiSetWindowWord(HWND h, short i, WORD v);
WORD  GuiGetWindowWord(HWND h, short i);
long  GuiCallWindowProc(DWORD proc, HWND h, WORD m, WORD wp, DWORD lp);
long  GuiDefWindowProc(HWND h, WORD m, WORD wp, DWORD lp);
long  GuiDefFrameProc(HWND h, HWND client, WORD m, WORD wp, DWORD lp);
long  GuiDefMDIChildProc(HWND h, WORD m, WORD wp, DWORD lp);

/* ---- Nachrichten ----------------------------------------------------- */
#define PM_NOREMOVE 0x0000
#define PM_REMOVE 0x0001
BOOL  GuiGetMessage(MSG *m, HWND h, WORD lo, WORD hi);
BOOL  GuiPeekMessage(MSG *m, HWND h, WORD lo, WORD hi, WORD remove);
BOOL  GuiTranslateMessage(const MSG *m);
long  GuiDispatchMessage(const MSG *m);
long  GuiSendMessage(HWND h, WORD m, WORD wp, DWORD lp);       /* lp roh       */
long  GuiSendMessageStr(HWND h, WORD m, WORD wp, const char *s);
long  GuiSendMessageBuf(HWND h, WORD m, WORD wp, void *buf, WORD n, BOOL back);
BOOL  GuiPostMessage(HWND h, WORD m, WORD wp, DWORD lp);
void  GuiPostQuitMessage(short code);
WORD  GuiSetTimer(HWND h, WORD id, WORD ms);
BOOL  GuiKillTimer(HWND h, WORD id);
short GuiMessageBox(HWND owner, const char *text, const char *cap, WORD type);
/* Info-Fenster wie ShellAbout: Version, Speicher, Systemressourcen; text
   (oder 0) steht darunter, i = 0: Zeichen von AT-DOS */
short GuiAbout(HWND owner, const char *app, const char *text, HICON i);
void  GuiMessageBeep(WORD type);
/* Klang abspielen wie sndPlaySound (MMSYSTEM): Datei oder Schluessel aus
   WIN.INI [sounds], NULL haelt an; SND_* wie Windows */
#define SND_SYNC      0x0000
#define SND_ASYNC     0x0001
#define SND_NODEFAULT 0x0002
#define SND_LOOP      0x0008
#define SND_NOSTOP    0x0010
BOOL  GuiPlaySound(const char *name, WORD fl);
/* MCI-Befehl als Text wie mciSendString (MMSYSTEM), Antwort nach ret
   (bis n Zeichen); -> 0 oder MCIERR_*. Fehlertext mit GuiMciError. Ohne
   "wait": der Server wartet sonst mit (docs/MULTIMEDIA.md) */
DWORD GuiMciSend(const char *cmd, char *ret, WORD n);
BOOL  GuiMciError(DWORD err, char *buf, WORD n);
BOOL  GuiExitWindows(void);
BOOL  GuiExitWindowsRc(WORD rc);    /* EW_* (guiproto.h) */

/* ---- Zeichnen (ohne Ergebnis: gesammelt) ------------------------------ */
HDC   GuiBeginPaint(HWND h, PAINTSTRUCT *ps);
void  GuiEndPaint(HWND h, const PAINTSTRUCT *ps);
HDC   GuiGetDC(HWND h);
void  GuiReleaseDC(HWND h, HDC dc);
void  GuiFillRect(HDC dc, const RECT *r, HBRUSH b);
void  GuiFrameRect(HDC dc, const RECT *r, HBRUSH b);
void  GuiInvertRect(HDC dc, const RECT *r);
short GuiDrawText(HDC dc, const char *s, short n, RECT *r, WORD fmt);
void  GuiDrawTextB(HDC dc, const char *s, short n, const RECT *r, WORD fmt);
void  GuiDrawFocusRect(HDC dc, const RECT *r);
void  GuiTextOut(HDC dc, short x, short y, const char *s, short n);
DWORD GuiGetTextExtent(HDC dc, const char *s, short n);
void  GuiGetTextMetrics(HDC dc, TEXTMETRIC *tm);
void  GuiSetTextColor(HDC dc, DWORD c);
void  GuiSetBkColor(HDC dc, DWORD c);
void  GuiSetBkMode(HDC dc, short m);
HGDIOBJ GuiSelectObject(HDC dc, HGDIOBJ o);
void  GuiSelectObjectB(HDC dc, HGDIOBJ o);
void  GuiDeleteObject(HGDIOBJ o);
HGDIOBJ GuiGetStockObject(short i);
HPEN  GuiCreatePen(short style, short w, DWORD c);
HBRUSH GuiCreateSolidBrush(DWORD c);
short GuiGetDeviceCaps(HDC dc, short i);    /* 24 NUMCOLORS, 12 BITSPIXEL */
HFONT GuiCreateFontIndirect(const LOGFONT *lf);
void  GuiMoveTo(HDC dc, short x, short y);
void  GuiLineTo(HDC dc, short x, short y);
void  GuiRectangle(HDC dc, short l, short t, short r, short b);
void  GuiRoundRect(HDC dc, short l, short t, short r, short b, short w, short h);
void  GuiEllipse(HDC dc, short l, short t, short r, short b);
void  GuiPolygon(HDC dc, const POINT *p, short n);
void  GuiSetPixel(HDC dc, short x, short y, DWORD c);
void  GuiPatBlt(HDC dc, short x, short y, short w, short h, DWORD rop);
void  GuiBitBlt(HDC d, short x, short y, short w, short h, HDC s, short sx, short sy, DWORD rop);
HDC   GuiCreateCompatibleDC(HDC dc);
HBITMAP GuiCreateCompatibleBitmap(HDC dc, short w, short h);
void  GuiDeleteDC(HDC dc);

/* ---- Menues ---------------------------------------------------------- */
HMENU GuiCreateMenu(void);
HMENU GuiCreatePopupMenu(void);
void  GuiAppendMenu(HMENU m, WORD fl, WORD id, const char *s);
void  GuiInsertMenu(HMENU m, WORD pos, WORD fl, WORD id, const char *s);
void  GuiModifyMenu(HMENU m, WORD pos, WORD fl, WORD id, const char *s);
void  GuiDeleteMenu(HMENU m, WORD pos, WORD fl);
void  GuiDestroyMenu(HMENU m);
void  GuiSetMenu(HWND h, HMENU m);
HMENU GuiGetSubMenu(HMENU m, short pos);
short GuiGetMenuItemCount(HMENU m);
void  GuiCheckMenuItem(HMENU m, WORD id, WORD fl);
void  GuiEnableMenuItem(HMENU m, WORD id, WORD fl);
void  GuiDrawMenuBar(HWND h);
BOOL  GuiTrackPopupMenu(HMENU m, WORD fl, short x, short y, HWND h);
BOOL  GuiContextMenu(HWND h, short pos, DWORD lp);  /* Untermenue pos der Leiste */

/* ---- Symbole, Zeiger ------------------------------------------------- */
HCURSOR GuiLoadCursor(WORD id);
void  GuiSetCursor(HCURSOR c);
void  GuiShowCursor(BOOL on);           /* zaehlt wie ShowCursor          */
HICON GuiLoadIcon(WORD id);
HICON GuiExtractIcon(const char *file, WORD idx);
HICON GuiCmdIcon(const char *cmd);
/* globale Tastenkombination (unten VK, oben 100h Umschalt, 200h Strg,
   400h Alt; 0 = abmelden) -> WM_HOTKEY (wp = id) an h */
BOOL  GuiSetHotKey(HWND h, WORD id, WORD key);
/* WinExec mit Arbeitsverzeichnis (ANSI; leer = keins) */
WORD  GuiExecDir(const char *cmd, WORD show, const char *dir);
#ifndef WM_HOTKEY
#define WM_HOTKEY 0x0312
#endif

/* ---- Eingaben aufzeichnen und abspielen (6.8, Makrorecorder) ----------
   Aufgezeichnet wird, was Maus und Tastatur an die Fenster der Oberflaeche
   schicken, ausser an das eigene Programm. Beides meldet sich mit
   WM_JOURNAL (wp = JN_*) beim Fenster h. */
typedef struct {
    WORD  msg;                          /* WM_MOUSEMOVE..WM_MBUTTONUP, WM_KEYDOWN */
    WORD  pl, ph;                       /* Maus: Stelle auf dem Bildschirm */
    DWORD t;                            /* ms: Zeitpunkt; Abspielen: Pause davor */
    WORD  k;                            /* Taste wie KbdCharIn; Maus: Tasten */
    WORD  sh;                           /* KBDSHIFT_*, GJE_REL            */
    HWND  top;                          /* Hauptfenster                   */
    short ox, oy;                       /* dessen linke obere Ecke        */
} GUIJOURNAL;
#define GJE_REL    0x8000               /* Abspielen: pl/ph ab der Ecke von top */
#define WM_JOURNAL 0x0313
#define JN_DATA    1                    /* Aufgezeichnetes abholen        */
#define JN_STOP    2                    /* Strg+Untbr beim Aufzeichnen    */
#define JN_EMPTY   3                    /* alles abgespielt: mehr geben oder aufhoeren */
#define JN_BREAK   4                    /* Strg+Untbr: abgebrochen        */
BOOL  GuiJournalRecord(HWND h);         /* beginnen; 0 = beenden          */
WORD  GuiJournalRead(GUIJOURNAL *ev, WORD n);           /* -> Anzahl      */
/* n Ereignisse anhaengen (bis 128 warten) -> angenommen; n = 0: aufhoeren */
WORD  GuiJournalPlay(HWND h, const GUIJOURNAL *ev, WORD n);
/* Fenster beschreiben (Programm, Klasse, Titel, je mit 0; n ab 60, 124
   reichen) -> Laenge; so ein Fenster suchen und nach vorn holen -> Fenster */
WORD  GuiJournalWindow(HWND h, char *b, WORD n);
HWND  GuiJournalFind(const char *b, WORD n);
void  GuiDrawIcon(HDC dc, short x, short y, HICON i);
void  GuiDestroyIcon(HICON i);

/* ---- Dialoge --------------------------------------------------------- */
short GuiDialogBox(const void *tpl, WORD len, HWND owner, GUIPROC proc, DWORD param);
void  GuiEndDialog(HWND h, short r);
BOOL  GuiIsDialogMessage(HWND h, MSG *m);

/* ---- Fenster mit Daten, MDI ------------------------------------------ */
HWND  GuiCreateWindowD(DWORD ex, const char *cls, const char *title, DWORD style,
                       short x, short y, short cx, short cy, HWND parent,
                       WORD menu_or_id, const void *data, WORD n);
HWND  GuiCreateMDIClient(HWND frame, HMENU winmenu, WORD first, WORD id);
HWND  GuiMDICreate(HWND client, const char *cls, const char *title, short x, short y,
                   short cx, short cy, DWORD style, DWORD lparam);

/* ---- Programme, INI (im Windows-Verzeichnis der GUI), Fenster ---------- */
WORD  GuiWinExec(const char *cmd, WORD show);   /* > 31 = gestartet       */
HWND  GuiGetWindow(HWND h, WORD cmd);
HMENU GuiGetMenu(HWND h);
short GuiGetProfile(const char *file, const char *sec, const char *key,
                    const char *def, char *buf, short n);   /* key 0: Schluesselliste */
WORD  GuiGetProfileInt(const char *file, const char *sec, const char *key, short def);
BOOL  GuiWriteProfile(const char *file, const char *sec, const char *key,
                      const char *val);          /* key/val 0: loeschen  */
WORD  GuiGetWindowsDirectory(char *buf, WORD n);
short GuiGetClassName(HWND h, char *buf, short n);
BOOL  GuiIsWindowEnabled(HWND h);
BOOL  GuiOpenIcon(HWND h);
#define GW_HWNDFIRST 0
#define GW_HWNDLAST 1
#define GW_HWNDNEXT 2
#define GW_HWNDPREV 3
#define GW_OWNER 4
#define GW_CHILD 5
#define WM_MDIGETACTIVE 0x0229
#define WM_MDIMAXIMIZE 0x0225
#define WM_MDIRESTORE 0x0223
#define WM_MDINEXT 0x0224
#define WM_ENDSESSION 0x0016

/* Text eines Fensters ab off holen (grosse EDIT-Felder) -> Byte */
WORD  GuiGetTextPart(HWND h, WORD off, char *buf, WORD n);
BOOL  GuiTaskInfo(WORD i, void *g);     /* struct gtask (guiproto.h) */
BOOL  GuiEndTask(WORD i, BOOL hart);
void  GuiGetCharWidth(HDC dc, WORD first, WORD last, short *buf);
/* Dateien aus dem Datei-Manager annehmen: GuiDropAccept einmal nach dem
   Anlegen, dann holt GuiDropGet zu WM_DROPFILES (wParam) die Namen
   (Codepage, je mit 0, am Ende eine 0) -> Zahl. GuiDropFiles legt n Byte
   solcher Namen auf das Fenster unter dem Zeiger, n = 0 fragt nur -> 1 */
#define WM_DROPFILES 0x0233
void  GuiDropAccept(HWND h, BOOL on);
BOOL  GuiDropFiles(const char *names, WORD n);
WORD  GuiDropGet(WORD hdrop, char *buf, WORD n);
BOOL  GuiHelpReq(void *buf, WORD n);      /* @INTERN Auftrag von WinHelp() */
short GuiSetDIBitsToDevice(HDC dc, short x, short y, short w, short h, short xs, short ys,
                           WORD start, WORD n, const void __far *bits, WORD nbits,
                           const void __far *bi, WORD nbi);   /* zusammen <= 16 KB */
short GuiStretchDIBits(HDC dc, short x, short y, short w, short h, short xs, short ys,
                       short ws, short hs, const void __far *bits, WORD nbits,
                       const void __far *bi, WORD nbi, DWORD rop);
HDC   GuiCreateDC(const char *drv, const char *dev, const char *port);  /* Drucker */
short GuiStartDoc(HDC dc, const char *title);
short GuiStartPage(HDC dc);
short GuiEndPage(HDC dc);
short GuiEndDoc(HDC dc);
/* Oeffnen-/Speichern-Dialog: filter "Texte|*.TXT|Alle|*.*", file Vorgabe
   und Ergebnis (ANSI, voller Pfad). Lange Namen kommen im Original, wenn
   sie in n passen (seit 6.8/5.8), sonst und mit save | GFD_SHORTNAME als
   8.3-Name (fuer Befehlszeilen) */
#define GFD_SHORTNAME 2
BOOL  GuiFileDialog(HWND owner, BOOL save, const char *title, const char *filter,
                    char *file, WORD n);

/* ---- Filme (guivid.c, mit einbinden; seit 6.10) ------------------------
   Das Programm rechnet Bilder im Format des Bildschirms in gemeinsame
   Segmente (DosAllocShrSeg ohne Namen), Zeilen von oben, je rps Zeilen in
   einem Segment; die Oberflaeche zeichnet sie von dort, gestreckt auf das
   Ziel. Mit der Medien-Bibliothek (medlib.h) passt struct md_pic dazu. */
typedef struct {
    WORD slot;                          /* 0 = nicht offen                */
    WORD id;                            /* Format des Bildschirms beim Oeffnen */
    WORD skipped;                       /* Bilder, die die Oberflaeche nicht
                                           mehr schaffte                  */
} GUIVIDEO;
/* Format fuer die Bilder: 8 (Farbwuerfel r * 36 + g * 6 + b, je 0..5), 15,
   16 oder 32 Bit; *id aendert sich, wenn Aufloesung oder Palette wechseln -
   dann schliessen, neu rechnen, neu oeffnen */
WORD  GuiVideoFormat(WORD *id);
/* sel: nbuf mal je stride Selektoren des Programms */
BOOL  GuiVideoOpen(GUIVIDEO *v, HWND h, WORD w, WORD hh, WORD fmt, WORD pitch,
                   WORD rps, WORD nseg, WORD nbuf, const WORD *sel, WORD stride);
void  GuiVideoRect(GUIVIDEO *v, short x, short y, short cx, short cy);
void  GuiVideoShow(GUIVIDEO *v, WORD buf);      /* aus jedem Thread, wartet nicht
                                           auf das Zeichnen               */
BOOL  GuiVideoPaint(GUIVIDEO *v, HDC dc);       /* in WM_PAINT            */
void  GuiVideoClose(GUIVIDEO *v);
/* ein Bild mit eigenen Farben, von der Oberflaeche auf ihre umgerechnet:
   bpp 1, 4 oder 8, Zeilen von oben ab 0 in sel, 2^bpp Farben zu 4 Byte (Blau,
   Gruen, Rot, 0) ab pal im selben Segment; beides darf sich aendern */
BOOL  GuiVideoOpenPal(GUIVIDEO *v, HWND h, WORD w, WORD hh, WORD bpp, WORD pitch,
                      WORD sel, WORD pal);
/* Zeilen ya bis vor yb zeichnen; kehrt danach zurueck */
BOOL  GuiVideoDraw(GUIVIDEO *v, WORD ya, WORD yb);

/* ---- Zwischenablage (guiclip.c, mit einbinden) -------------------------
   Schreiben: Open, Empty, SetClipboardData je Format, Close. Lesen: Open,
   GetClipboardData, Close. Die Daten werden kopiert, der eigene Puffer
   bleibt frei. Text gibt es immer als CF_TEXT und CF_OEMTEXT (die Ober-
   flaeche setzt um), auch aus FAPI-Programmen und der DOS-Box. */
BOOL  GuiOpenClipboard(HWND h);                 /* 0: hat ein anderer     */
BOOL  GuiCloseClipboard(void);
BOOL  GuiEmptyClipboard(void);                  /* leeren, Besitzer werden */
BOOL  GuiSetClipboardData(WORD fmt, const void __far *p, WORD n);
/* ab 64 KB in Stuecken: off steigend ab 0, zusammen total Byte; in der
   Ablage steht es nach dem letzten Stueck */
BOOL  GuiSetClipboardPart(WORD fmt, DWORD total, DWORD off, const void __far *p, WORD n);
DWORD GuiGetClipboardSize(WORD fmt);            /* Byte, 0 = nicht da; Text mit 0
                                           am Ende, sonst ggf. aufgerundet */
WORD  GuiGetClipboardData(WORD fmt, DWORD off, void __far *buf, WORD n);  /* -> Byte */
/* CF_BITMAP/CF_PALETTE: Griff; Set mit h = 0: erst bei WM_RENDERFORMAT */
WORD  GuiSetClipboardHandle(WORD fmt, WORD h);
WORD  GuiGetClipboardHandle(WORD fmt);
BOOL  GuiIsClipboardFormatAvailable(WORD fmt);
WORD  GuiEnumClipboardFormats(WORD fmt);        /* 0 = erstes / Ende      */
short GuiCountClipboardFormats(void);
WORD  GuiRegisterClipboardFormat(const char *name);
HWND  GuiGetClipboardOwner(void);
HWND  GuiSetClipboardViewer(HWND h);            /* -> naechster der Kette */
BOOL  GuiChangeClipboardChain(HWND h, HWND next);
/* seit 6.9: Inhalt zeigen und als Bytes sichern. Bilder, Metadateien und
   Daten auf Abruf bleiben in der Oberflaeche, das Programm muss die
   Formate nicht kennen.
   Name eines eigenen Formats (GuiRegisterClipboardFormat) -> Laenge */
short GuiGetClipboardFormatName(WORD fmt, char *buf, short n);
/* Breite | Hoehe << 16 in Punkten, 0 = passt sich dem Fenster an. Nach
   jeder Groessenaenderung von h rufen */
DWORD GuiGetClipboardExtent(HWND h, WORD fmt);
/* Format in das Fenster h zeichnen, linke obere Ecke bei x, y (Bildlauf:
   negativ), clip = rcPaint -> 1 gezeichnet, 0 nicht da oder nicht
   darstellbar, -1 ein anderes Programm hat die Ablage offen */
short GuiDrawClipboard(HWND h, HDC dc, WORD fmt, short x, short y, const RECT *clip);
/* Dateiform (wie in .CLP) aller Formate, auch CF_BITMAP, CF_METAFILEPICT
   und CF_PALETTE; sonst wie Size, Data und Part. Set: das erste Stueck
   mindestens 14 Byte; 0 auch, wenn ein Bild nicht zur Anzeige passt */
DWORD GuiGetClipboardFlatSize(WORD fmt);
WORD  GuiGetClipboardFlat(WORD fmt, DWORD off, void __far *buf, WORD n);
BOOL  GuiSetClipboardFlat(WORD fmt, DWORD total, DWORD off, const void __far *p, WORD n);
#define CF_OWNERDISPLAY 0x80            /* der Besitzer zeichnet          */
#define CF_DSPTEXT 0x81                 /* Ersatzdarstellungen eigener    */
#define CF_DSPBITMAP 0x82               /* Formate                        */
#define CF_DSPMETAFILEPICT 0x83

/* ---- Schriften (guifont.c, mit einbinden) ------------------------------ */
/* alle Schriftfamilien: je Familie ein Byte Art (GFL_*, nie 0), Name, 0; am
   Ende eine 0 -> Anzahl. 4 KB reichen fuer gut 200 Schriften */
#define GFL_TRUETYPE 0x01               /* frei skalierbar                */
#define GFL_SYMBOL   0x02
#define GFL_FIXED    0x04               /* feste Breite                   */
#define GFL_OEM      0x08               /* Codepage der DOS-Programme     */
WORD  GuiFontList(char *buf, WORD n);
/* Schriftdialog: lf Vorgabe und Ergebnis (Hoehe negativ, 96 je Zoll) -> 1 = OK.
   color (oder 0): mit Unterstreichen, Durchstreichen und Farbe */
BOOL  GuiChooseFont(HWND owner, LOGFONT *lf, DWORD *color);

/* ---- Hilfe (guihelp.c, mit einbinden) ---------------------------------- */
#define HELP_CONTEXT  0x0001            /* data = Nummer des Themas       */
#define HELP_QUIT     0x0002            /* Hilfe wird nicht mehr gebraucht */
#define HELP_CONTENTS 0x0003
#define HELP_PARTIALKEY 0x0105          /* Stichwortliste, data 0         */
/* Hilfedatei (.HLP) in WINHELP.EXE zeigen, wie WinHelp() von Windows */
BOOL  GuiWinHelp(HWND h, const char *file, WORD cmd, DWORD data);
/* Programme von AT-DOS: Themen aus include/athelp.h. GuiHelpMenu haengt
   "Inhalt" an das Menue, mit f1 gilt auch die Taste; GuiHelpKey nur F1.
   Ein Knopf mit GUI_IDHELP oeffnet dasselbe Thema */
#define GUI_IDHELP    0x7FF1
BOOL  GuiHelp(HWND h, WORD topic);              /* @INTERN */
void  GuiHelpMenu(HMENU m, WORD topic, BOOL f1); /* @INTERN */
void  GuiHelpKey(WORD topic);                   /* @INTERN */

/* Text abfragen: buf ist Vorgabe und Ergebnis (ANSI), 1 = OK */
BOOL  GuiInputBox(HWND owner, const char *title, const char *label, char *buf, short n);

/* Dialogvorlage im Speicher bauen (Format wie DLGTEMPLATE von Win16) */
struct dlgb { BYTE *p; WORD n, max; BYTE *cnt; };
void  DlgBegin(struct dlgb *d, BYTE *buf, WORD max, DWORD style, short x, short y,
               short cx, short cy, const char *title);
void  DlgItem(struct dlgb *d, short x, short y, short cx, short cy, WORD id,
              DWORD style, const char *cls, const char *text);

#endif
