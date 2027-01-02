/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - WINFILE auf der FAPI32
 *
 * Der Datei-Manager von Microsoft (MIT, siehe README.md) ist fuer <windows.h>
 * geschrieben. Hier stehen die Typen und Namen, die er davon braucht: Fenster
 * und Zeichnen heissen in der FAPI32 fast gleich (Gui...), Dateien, Texte und
 * Ressourcen stecken in wfos.c, Werkzeugleiste und Statuszeile in wfbar.c.
 * Texte sind CP437, ein Zeichen ist ein Byte. */
#ifndef WF32_H
#define WF32_H
#include "atgui.h"
#include "help.h"

#define VOID        void
#define CONST       const
#define FAR
#define NEAR
#define far
#define near
#define PASCAL
#define cdecl
#define APIENTRY
#define CALLBACK
#define WINAPI
#define IN
#define OUT
#define TRUE        1
#define FALSE       0
#define TEXT(s)     s
/* POINTS in lParam -> POINT */
#define POINTSTOPOINT(p, l) ((p).x = GET_X(l), (p).y = GET_Y(l))
#define LOBYTE(w)   ((BYTE)(w))
#define HIBYTE(w)   ((BYTE)((w) >> 8))
#define VK_LBUTTON  1
#undef NULL
#define NULL        0               /* auch fuer HWND, HDC ...: das sind Zahlen */
typedef char TCHAR, WCHAR, CHAR, *LPTSTR, *LPWSTR, *LPSTR, *PTSTR, *PWSTR, *LPCH;
typedef const char *LPCTSTR, *LPCWSTR, *LPCSTR, *PCWSTR;
typedef unsigned char TUCHAR, *PTUCHAR, UCHAR, BOOLEAN, *PBYTE, *LPBYTE;
typedef int INT, *PINT, *LPINT, *PBOOL, *LPBOOL, INT_PTR;
typedef unsigned UINT, *PUINT, WPARAM, UINT_PTR, *PWORD, *LPWORD;
typedef unsigned short USHORT;
typedef long LONG, *PLONG, LONG_PTR, LRESULT, LPARAM;
typedef unsigned long ULONG, *PDWORD, *LPDWORD, DWORD_PTR, ULONG_PTR;
typedef void *PVOID, *LPVOID, *HANDLE, *HINSTANCE, *HMODULE, *HGLOBAL, *HLOCAL;
typedef RECT *PRECT, *LPRECT;
typedef POINT *LPPOINT;
typedef MSG *LPMSG, *PMSG;
typedef struct { int cx, cy; } SIZE;
typedef DWORD COLORREF, LCID;
struct wf_compare { WORD type, id; HWND h; WORD item1; DWORD itemData1; WORD item2; DWORD itemData2; };
typedef DRAWITEMSTRUCT *LPDRAWITEMSTRUCT;
typedef MEASUREITEMSTRUCT *LPMEASUREITEMSTRUCT, *PMEASUREITEMSTRUCT;
typedef CREATESTRUCT *LPCREATESTRUCT;
typedef long (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef union { struct { DWORD LowPart; LONG HighPart; }; long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
#define WF_INLINE static inline __attribute__((unused))

#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define MAKEWORD(a, b) ((WORD)((BYTE)(a) | (BYTE)(b) << 8))
#define MAKEINTRESOURCE(i) (i)
#define MAKELPARAM(a, b) ((LPARAM)MAKELONG(a, b))
#define GetRValue(c) ((BYTE)(c))
#define GetGValue(c) ((BYTE)((c) >> 8))
#define GetBValue(c) ((BYTE)((c) >> 16))
#ifndef max
#define max(a, b)   ((a) > (b) ? (a) : (b))
#define min(a, b)   ((a) < (b) ? (a) : (b))
#endif

/* --- Nachrichten: Packung wie in der 6.x --- */
#define GET_WM_COMMAND_ID(wp, lp)   (wp)
#define GET_WM_COMMAND_HWND(wp, lp) ((HWND)LOWORD(lp))
#define GET_WM_COMMAND_CMD(wp, lp)  (HIWORD(lp))
#define GET_WM_COMMAND_MPS(id, h, c) (WPARAM)(id), (LPARAM)MAKELONG(h, c)
#define GET_WM_VSCROLL_CODE(wp, lp) (wp)
#define GET_WM_VSCROLL_POS(wp, lp)  (LOWORD(lp))
#define GET_WM_HSCROLL_CODE(wp, lp) (wp)
#define GET_WM_HSCROLL_POS(wp, lp)  (LOWORD(lp))
#define GET_WM_MDIACTIVATE_FACTIVATE(h, wp, lp) ((HWND)LOWORD(lp) == (h))
#define GET_WM_MDIACTIVATE_HWNDACTIVATE(wp, lp) ((HWND)LOWORD(lp))
#define GET_WM_MENUSELECT_CMD(wp, lp)   ((UINT)(wp))
#define GET_WM_MENUSELECT_FLAGS(wp, lp) ((UINT)(int)(short)LOWORD(lp))
#define GET_WM_MENUSELECT_HMENU(wp, lp) ((HMENU)HIWORD(lp))
#define GET_WM_VKEYTOITEM_CODE(wp, lp)  (wp)
#define GET_WM_VKEYTOITEM_ITEM(wp, lp)  ((int)(short)HIWORD(lp))
#define GET_WM_VKEYTOITEM_HWND(wp, lp)  ((HWND)LOWORD(lp))
#define GET_WM_CHARTOITEM_CHAR(wp, lp)  ((TCHAR)LOWORD(wp))
#define GET_WM_CHARTOITEM_HWND(wp, lp)  ((HWND)LOWORD(lp))
#define GET_WM_CHARTOITEM_POS(wp, lp)   ((int)(short)HIWORD(lp))

/* erst einsetzen, dann zaehlen: GET_WM_..._MPS sind zwei Argumente */
#define SendMessage(h, m, ...)      WF_SM(h, m, __VA_ARGS__)
#define PostMessage(h, m, ...)      WF_PM(h, m, __VA_ARGS__)
#define SendDlgItemMessage(h, i, m, ...) WF_DM(h, i, m, __VA_ARGS__)
#define WF_SM(h, m, w, l)           GuiSendMessage(h, m, (WPARAM)(w), (DWORD)(l))
#define WF_PM(h, m, w, l)           GuiPostMessage(h, m, (WPARAM)(w), (DWORD)(l))
#define WF_DM(h, i, m, w, l)        GuiSendDlgItemMessage(h, i, m, (WPARAM)(w), (DWORD)(l))
#define PeekMessage         GuiPeekMessage
#define GetMessage          GuiGetMessage
#define TranslateMessage    GuiTranslateMessage
#define DispatchMessage     GuiDispatchMessage
#define PostQuitMessage     GuiPostQuitMessage
#define DefWindowProc       GuiDefWindowProc
#define DefFrameProc        GuiDefFrameProc
#define DefMDIChildProc     GuiDefMDIChildProc
#define TranslateMDISysAccel GuiTranslateMDISysAccel
#define IsDialogMessage     GuiIsDialogMessage
#define SetTimer(h, i, ms, f) GuiSetTimer(h, i, ms)
#define KillTimer           GuiKillTimer

/* --- Fenster --- */
#define SetWindowLongPtr(h, i, v) GuiSetWindowLong(h, i, (long)(v))
#define GetWindowLongPtr    GuiGetWindowLong
#define SetWindowLong(h, i, v) GuiSetWindowLong(h, i, (long)(v))
#define GetWindowLong       GuiGetWindowLong
#define DestroyWindow       GuiDestroyWindow
#define ShowWindow          GuiShowWindow
#define UpdateWindow        GuiUpdateWindow
#define MoveWindow          GuiMoveWindow
#define SetWindowPos        GuiSetWindowPos
#define GetClientRect       GuiGetClientRect
#define GetWindowRect       GuiGetWindowRect
#define InvalidateRect      GuiInvalidateRect
#define SetWindowText       GuiSetWindowText
#define GetWindowText       GuiGetWindowText
#define InternalGetWindowText GuiGetWindowText
#define SetFocus            GuiSetFocus
#define GetFocus            GuiGetFocus
#define EnableWindow        GuiEnableWindow
#define IsWindow            GuiIsWindow
#define IsWindowVisible     GuiIsWindowVisible
#define IsIconic            GuiIsIconic
#define GetParent           GuiGetParent
#define GetWindow           GuiGetWindow
#define GetDlgItem          GuiGetDlgItem
#define GetDlgItemText      GuiGetDlgItemText
#define SetDlgItemText      GuiSetDlgItemText
#define CheckDlgButton      GuiCheckDlgButton
#define IsDlgButtonChecked  GuiIsDlgButtonChecked
#define EndDialog           GuiEndDialog
#define GetActiveWindow     GuiGetActiveWindow
#define GetLastActivePopup(h) (h)
#define SetForegroundWindow GuiSetActiveWindow
#define GetDesktopWindow    GuiGetDesktopWindow
#define ScreenToClient      GuiScreenToClient
#define ClientToScreen      GuiClientToScreen
#define GetCapture          GuiGetCapture
#define SetCapture          GuiSetCapture
#define ReleaseCapture      GuiReleaseCapture
#define GetCursorPos        GuiGetCursorPos
#define SetCursorPos(x, y)  ((void)0)
#define GetKeyState         GuiGetKeyState
#define GetSystemMetrics    GuiGetSystemMetrics
#define GetSysColor         GuiGetSysColor
#define GetScrollPos        GuiGetScrollPos
#define SetScrollPos        GuiSetScrollPos
#define SetScrollRange      GuiSetScrollRange
#define WM_LBTRACKPOINT     0x0131
#define SIZEICONIC          1
#define SM_CXDOUBLECLK      36
#define SM_CYDOUBLECLK      37
#define WM_DROPOBJECT       0x022A
#define WM_QUERYDROPOBJECT  0x022B
#define WM_BEGINDRAG        0x022C
#define WM_DRAGLOOP         0x022D
#define WM_DRAGSELECT       0x022E
#define WM_DRAGMOVE         0x022F
#define WM_MOUSEFIRST       0x0200
#define WM_MOUSELAST        0x020A
#define WM_KEYFIRST         0x0100
#define WM_KEYLAST          0x0108
#define GetDoubleClickTime  GuiGetDoubleClickTime
#define MessageBox          GuiMessageBox
#define MessageBeep         GuiMessageBeep
HWND wf_dialog(unsigned id, HWND owner, WNDPROC p, LPARAM param);
int  wf_dialogbox(unsigned id, HWND owner, WNDPROC p, LPARAM param);
#define CreateDialogParam(i, id, o, p, l) wf_dialog(id, o, (WNDPROC)(p), (LPARAM)(l))
#define CreateDialog(i, id, o, p)   wf_dialog(id, o, (WNDPROC)(p), 0)
#define DialogBoxParam(i, id, o, p, l) wf_dialogbox(id, o, (WNDPROC)(p), (LPARAM)(l))
#define DialogBox(i, id, o, p)      wf_dialogbox(id, o, (WNDPROC)(p), 0)
#define CreateWindowEx(ex, c, t, s, x, y, w, h, p, m, i, l) \
    GuiCreateWindow(ex, c, t, s, x, y, w, h, p, (WORD)(uintptr_t)(m), (DWORD)(l))
#define CreateWindow(c, t, s, x, y, w, h, p, m, i, l) \
    CreateWindowEx(0L, c, t, s, x, y, w, h, p, m, i, l)
#define GWL_USERDATA        28                  /* ein Wert je Fenster, hinter denen aus winfile.h */
#define BS_AUTO3STATE       6
#define GWLP_WNDPROC        (-4)
#define GWL_ID              (-12)
#define GWLP_USERDATA       GWL_USERDATA
#define GWLP_ID             (-12)
#define GWL_HWNDPARENT      (-8)
#define GWLP_HWNDPARENT     (-8)
#define DWLP_MSGRESULT      0
#define SW_SHOWNA           8
#define SW_SHOWNOACTIVATE   4
#define SW_SHOWMINNOACTIVE  7
#define SW_NORMAL           1
#define MB_SYSTEMMODAL      0
#define MB_APPLMODAL        0
#define MB_TASKMODAL        0
#define MB_ICONSTOP         MB_ICONHAND
#define MB_ICONASTERISK     MB_ICONINFORMATION

typedef struct { UINT length, showCmd; RECT rcNormalPosition; POINT ptMinPosition; } WINDOWPLACEMENT;
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *p);

/* --- Zeichnen --- */
#define BeginPaint          GuiBeginPaint
#define EndPaint            GuiEndPaint
#define GetDC               GuiGetDC
#define ReleaseDC           GuiReleaseDC
#define FillRect            GuiFillRect
#define FrameRect           GuiFrameRect
#define DrawText            GuiDrawText
#define DrawFocusRect       GuiDrawFocusRect
#define TextOut             GuiTextOut
#define ExtTextOut(d, x, y, f, r, s, n, dx) GuiExtTextOut(d, x, y, f, r, s, n)
#define GetTextMetrics      GuiGetTextMetrics
#define SetTextColor(d, c)  wf_color(d, c, 0)
#define SetBkColor(d, c)    wf_color(d, c, 1)
DWORD wf_color(HDC d, DWORD c, int ground);     /* liefert die alte Farbe */
#define SetBkMode           GuiSetBkMode
#define SelectObject        GuiSelectObject
#define DeleteObject        GuiDeleteObject
#define GetStockObject      GuiGetStockObject
#define CreateSolidBrush    GuiCreateSolidBrush
#define GetDeviceCaps       GuiGetDeviceCaps
#define CreateFontIndirect  GuiCreateFontIndirect
#define PatBlt              GuiPatBlt
#define BitBlt              GuiBitBlt
#define CreateCompatibleDC  GuiCreateCompatibleDC
#define DeleteDC            GuiDeleteDC
#define DrawIcon            GuiDrawIcon
#define SetCursor(c)        ((HCURSOR)(c))      /* es gibt nur den Pfeil */
#define ShowCursor(on)      ((void)(on))
HFONT wf_font(int h, int weight, int italic, const char *face);
WF_INLINE BOOL GetTextExtentPoint32(HDC d, const char *s, int n, SIZE *z)
{
    DWORD e = GuiGetTextExtent(d, s, n);
    z->cx = LOWORD(e);
    z->cy = HIWORD(e);
    return 1;
}
#define GetTextExtentPoint GetTextExtentPoint32
#define ETO_GRAYED          1
#define COLOR_BTNHIGHLIGHT  20
#define COLOR_WINDOWFRAME   6
#define COLOR_GRAYTEXT      17
#define LOGPIXELSY          90
WF_INLINE void SetRect(RECT *r, int a, int b, int c, int d) { *r = (RECT){ a, b, c, d }; }
WF_INLINE void OffsetRect(RECT *r, int x, int y) { r->left += x; r->right += x; r->top += y; r->bottom += y; }
WF_INLINE void InflateRect(RECT *r, int x, int y) { r->left -= x; r->right += x; r->top -= y; r->bottom += y; }
WF_INLINE BOOL PtInRect(const RECT *r, POINT p)
{
    return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}
WF_INLINE BOOL IntersectRect(RECT *d, const RECT *a, const RECT *b)
{
    *d = (RECT){ max(a->left, b->left), max(a->top, b->top), min(a->right, b->right), min(a->bottom, b->bottom) };
    return d->left < d->right && d->top < d->bottom;
}

/* --- Menues --- */
#define GetMenu             GuiGetMenu
#define GetSubMenu          GuiGetSubMenu
#define GetMenuItemCount    GuiGetMenuItemCount
#define GetMenuItemID       GuiGetMenuItemID
#define GetMenuState        GuiGetMenuState
#define GetMenuString       GuiGetMenuString
#define CheckMenuItem       GuiCheckMenuItem
#define EnableMenuItem      GuiEnableMenuItem
#define InsertMenu(m, p, f, i, s) GuiInsertMenu(m, p, f, (WORD)(i), s)
#define DeleteMenu          GuiDeleteMenu
#define DrawMenuBar         GuiDrawMenuBar
#define GetSystemMenu(h, r) GuiGetSystemMenu(h)
#define TranslateAccelerator(h, t, m) GuiTranslateAccelerator(h, t, m)

/* --- Texte --- */
#define lstrlen(s)          ((int)lib_len(s))
unsigned lib_len(const char *s);
char *lstrcpy(char *d, const char *s);
char *lstrcat(char *d, const char *s);
int  lstrcmp(const char *a, const char *b);
int  lstrcmpi(const char *a, const char *b);
char *CharUpper(char *s);
char *CharLower(char *s);
void CharUpperBuff(char *s, unsigned n);
#define CharNext(s)         ((LPTSTR)(s) + (*(s) != 0))
char *StrChr(const char *s, int c);
char *StrRChr(const char *s, const char *end, int c);
void StrNCpy(char *d, const char *s, int n);
#define StrCpyN             StrNCpy
int  wsprintf(char *d, const char *f, ...);
int  wvsprintf(char *d, const char *f, __builtin_va_list a);
#define va_list             __builtin_va_list
#define va_start            __builtin_va_start
#define va_arg              __builtin_va_arg
#define va_end              __builtin_va_end
int  atoi(const char *s);
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
#define CopyMemory          memcpy
#define MoveMemory          wf_move
void wf_move(void *d, const void *s, unsigned n);
int  LoadString(HINSTANCE i, unsigned id, char *d, int n);
#define MulDiv(a, b, c)     ((int)((long)(a) * (b) / (c)))

/* --- Speicher --- */
#define LPTR                0
#define LMEM_FIXED          0
#define LMEM_MOVEABLE       0
#define LMEM_ZEROINIT       0
#define GHND                0
#define GMEM_MOVEABLE       0
#define GMEM_ZEROINIT       0
#define LocalAlloc(f, n)    GuiAlloc((unsigned)(n))
#define LocalReAlloc(p, n, f) GuiRealloc(p, (unsigned)(n))
WF_INLINE void *wf_free(void *p) { GuiFree(p); return 0; }
#define LocalFree(p)        wf_free((void *)(p))
#define LocalSize(p)        GuiMemSize(p)

/* --- Fehler: Nummern von OS/2 und Windows, FAPI_ERRNO --- */
DWORD GetLastError(void);
void SetLastError(DWORD e);
#define NO_ERROR                    0
#define ERROR_SUCCESS               0
#define ERROR_INVALID_FUNCTION      1
#define ERROR_FILE_NOT_FOUND        2
#define ERROR_PATH_NOT_FOUND        3
#define ERROR_ACCESS_DENIED         5
#define ERROR_INVALID_HANDLE        6
#define ERROR_NOT_ENOUGH_MEMORY     8
#define ERROR_INVALID_DRIVE         15
#define ERROR_CURRENT_DIRECTORY     16
#define ERROR_NOT_SAME_DEVICE       17
#define ERROR_NO_MORE_FILES         18
#define ERROR_WRITE_PROTECT         19
#define ERROR_NOT_READY             21
#define ERROR_SECTOR_NOT_FOUND      27
#define ERROR_WRITE_FAULT           29
#define ERROR_READ_FAULT            30
#define ERROR_GEN_FAILURE           31
#define ERROR_SHARING_VIOLATION     32
#define ERROR_LOCK_VIOLATION        33
#define ERROR_NOT_SUPPORTED         50
#define ERROR_BAD_NETPATH           53
#define ERROR_NO_NETWORK            1222
#define ERROR_NOT_CONNECTED         2250
#define ERROR_CONNECTION_UNAVAIL    1201
#define ERROR_FILE_EXISTS           80
#define ERROR_INVALID_PARAMETER     87
#define ERROR_DISK_FULL             112
#define ERROR_INVALID_NAME          123
#define ERROR_DIR_NOT_EMPTY         145
#define ERROR_BAD_PATHNAME          161
#define ERROR_ALREADY_EXISTS        183
#define ERROR_FILENAME_EXCED_RANGE  206
#define ERROR_MORE_DATA             234
#define ERROR_DIRECTORY             267
#define ERROR_UNRECOGNIZED_VOLUME   1005
#define ERROR_INTERNAL_ERROR        1359

/* --- Dateien --- */
#define MAX_PATH                260
#define FILE_ATTRIBUTE_READONLY 0x01
#define FILE_ATTRIBUTE_HIDDEN   0x02
#define FILE_ATTRIBUTE_SYSTEM   0x04
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE  0x20
#define FILE_ATTRIBUTE_NORMAL   0x80
#define FILE_ATTRIBUTE_TEMPORARY 0
#define FILE_ATTRIBUTE_COMPRESSED 0
#define FILE_ATTRIBUTE_NOT_CONTENT_INDEXED 0
#define INVALID_FILE_ATTRIBUTES (~0UL)
#define INVALID_HANDLE_VALUE    ((HANDLE)(intptr_t)-1)
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME, *LPFILETIME;  /* tief: FAT-Datum << 16 | Zeit */
typedef struct {
    DWORD dwFileAttributes;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
    char cFileName[MAX_PATH];
    char cAlternateFileName[2];         /* gibt es nicht, immer leer */
} WIN32_FIND_DATA, *LPWIN32_FIND_DATA;
HANDLE FindFirstFile(const char *name, WIN32_FIND_DATA *d);
BOOL FindNextFile(HANDLE h, WIN32_FIND_DATA *d);
BOOL FindClose(HANDLE h);
DWORD GetFileAttributes(const char *name);      /* ~0 = Fehler */
BOOL SetFileAttributes(const char *name, DWORD a);
BOOL DeleteFile(const char *name);
BOOL MoveFile(const char *from, const char *to);
BOOL CopyFile(const char *from, const char *to, BOOL keep);
BOOL CreateDirectory(const char *name, void *sec);
BOOL CreateDirectoryEx(const char *like, const char *name, void *sec);
BOOL RemoveDirectory(const char *name);
BOOL SetCurrentDirectory(const char *name);
DWORD GetCurrentDirectory(DWORD n, char *buf);
DWORD GetFullPathName(const char *name, DWORD n, char *buf, char **file);
#define DRIVE_UNKNOWN           0
#define DRIVE_NO_ROOT_DIR       1
#define DRIVE_REMOVABLE         2
#define DRIVE_FIXED             3
#define DRIVE_REMOTE            4
#define DRIVE_CDROM             5
#define DRIVE_RAMDISK           6
UINT GetDriveType(const char *root);
BOOL GetVolumeInformation(const char *root, char *vol, DWORD nvol, DWORD *serial, DWORD *maxname,
                          DWORD *flags, char *fs, DWORD nfs);
#define FS_CASE_IS_PRESERVED    2
#define FS_CASE_SENSITIVE       1
#define FS_VOL_IS_COMPRESSED    0x8000

/* --- Einstellungen --- */
#define GetPrivateProfileString(s, k, d, b, n, f) wf_getini(f, s, k, d, b, (int)(n))
#define GetPrivateProfileInt(s, k, d, f)          wf_getint(f, s, k, (int)(d))
#define WritePrivateProfileString(s, k, v, f)     wf_setini(f, s, k, v)
#define GetProfileString(s, k, d, b, n)           wf_getini("WIN.INI", s, k, d, b, (int)(n))
int  wf_getini(const char *file, const char *sec, const char *key, const char *def, char *buf, int n);
int  wf_getint(const char *file, const char *sec, const char *key, int def);
BOOL wf_setini(const char *file, const char *sec, const char *key, const char *val);

/* --- Threads ---
 * Es laeuft immer nur einer (atgui.h); ein Nebenthread gibt nur in Dateiaufrufen
 * ab, der erste nur beim Warten auf Nachrichten. */
typedef struct { void *who; int n; } CRITICAL_SECTION;
#define InitializeCriticalSection(c) ((void)((c)->who = 0, (c)->n = 0))
#define DeleteCriticalSection(c)     ((void)(c))
void EnterCriticalSection(CRITICAL_SECTION *c);
void LeaveCriticalSection(CRITICAL_SECTION *c);
typedef void (*LPTHREAD_START_ROUTINE)(void *);
HANDLE CreateThread(void *sec, DWORD stack, LPTHREAD_START_ROUTINE f, void *arg, DWORD fl, DWORD *id);
HANDLE CreateEvent(void *sec, BOOL manual, BOOL set, const char *name);
BOOL SetEvent(HANDLE h);
BOOL ResetEvent(HANDLE h);
BOOL CloseHandle(HANDLE h);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
DWORD MsgWaitForMultipleObjects(DWORD n, HANDLE *h, BOOL all, DWORD ms, DWORD mask);
#define INFINITE            0xFFFFFFFFUL
#define WAIT_OBJECT_0       0
#define WAIT_TIMEOUT        258
#define QS_ALLINPUT         0xFF
#define SetThreadPriority(h, p) ((void)0)
#define THREAD_PRIORITY_BELOW_NORMAL    0
#define THREAD_PRIORITY_ABOVE_NORMAL    0
#define THREAD_PRIORITY_NORMAL          0
#define GetCurrentThread()  ((HANDLE)0)
#define ExitThread(n)       return n

/* --- Ziehen: DragObject wie im alten USER --- */
typedef struct {
    HWND hwndSource, hwndSink;
    DWORD wFmt, dwData;
    POINT ptDrop;
    DWORD dwControlData;
} DROPSTRUCT, *LPDROPSTRUCT;
DWORD DragObject(HWND parent, HWND from, UINT fmt, DWORD data, HCURSOR cur);
#define DOF_DIRECTORY       0x8001
#define DOF_DOCUMENT        0x8002
#define DOF_EXECUTABLE      0x8000
#define DOF_MULTIPLE        0x8004
#define DO_DROPFILE         0x454C4946L

/* --- Eigenes (wfos.c) --- */
HWND wf_active(void);                   /* das Fenster vorn im Rahmen */
void wf_client_rect(HWND h, RECT *r);   /* ohne Werkzeugleiste und Statuszeile */
int  wf_error(DWORD e, char *d, int n); /* Text zu einer Fehlernummer */
BOOL wf_space(int drive, long long *free, long long *total);
BOOL wf_can_eject(int drive);
unsigned wf_eject(int drive);                   /* 0 oder FAPI_ERR_* */
DWORD wf_label(int drive, const char *neu);     /* 0 oder Fehlernummer */
const char *wf_cmdline(void);
void wf_nogui(void);
int  wf_lower(int c);
DWORD wf_ticks(void);                   /* Millisekunden seit dem Start */
char lib_up(char c);

/* Ressourcen: wfres.c, von mkres.py aus wfres.rc erzeugt */
enum { WFR_MENU, WFR_DIALOG, WFR_BITMAP, WFR_ICON };
struct wf_res { unsigned type, id, n; const void *p; };
struct wf_str { unsigned id; const char *s; };
extern const struct wf_res wf_restab[];
extern const struct wf_str wf_strtab[];
extern const struct gui_accel wf_accel[];
HICON wf_icon(unsigned id);
const void *wf_bitmap(unsigned id), *wf_menu(unsigned id);

/* --- Werkzeugleiste und Statuszeile (wfbar.c) --- */
#include "wfbar.h"
#endif
