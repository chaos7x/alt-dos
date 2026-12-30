/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: dieselbe Schnittstelle wie in der 6.x
 *
 * Namen, Nummern und Bedeutungen stehen nur einmal, in apps/atgui.h (Referenz:
 * docs/GUI-REFERENZ.md). Hier wird daraus die Fassung fuer 32 Bit: was dort
 * short oder WORD ist, hat 32 Bit, Zeiger sind flach. Quellen der 6.x nehmen
 * diese Datei, wenn "-Igui" vor "-I../apps" steht.
 *
 * Anders als in der 6.x: Texte sind CP437 wie ueberall in der FAPI32
 * (GuiOemToAnsi und GuiAnsiToOem kopieren nur), alles bleibt im Programm und
 * geht erst als Zeichnung an den Anzeigedienst.
 *
 * VERSUCH: noch nicht festgeschrieben. */
#ifndef ATGUI32_H
#define ATGUI32_H
#include <stdint.h>
#include <stddef.h>

#ifndef __far
#define __far
#endif
#define short int
#include "../../apps/atgui.h"
#undef short

#undef LOWORD
#undef HIWORD
#undef MAKELONG
#undef CW_USEDEFAULT
#define LOWORD(l)       ((uint16_t)(l))
#define HIWORD(l)       ((uint16_t)((uint32_t)(l) >> 16))
#define MAKELONG(a, b)  ((DWORD)((uint32_t)(uint16_t)(a) | (uint32_t)(uint16_t)(b) << 16))
#define CW_USEDEFAULT   (-32768)
#define GET_X(l)        ((int)(int16_t)LOWORD(l))
#define GET_Y(l)        ((int)(int16_t)HIWORD(l))
#define GUI_PTR(l)      ((void *)(uintptr_t)(l))

/* nur 7.x: Farbe i, wie das Aussehen sie vorgibt; LOOK_COLOR an GuiSetSysColors: wieder die */
#define LOOK_COLOR      0xFFFFFFFFUL
DWORD GuiGetLookColor(int i);
/* nur 7.x: \DOS\FONTS neu durchsehen; laesst auch die offene Schriftdatei los */
void GuiFontRescan(void);

/* --- was apps/atgui.h nicht nennt, Nummern wie Windows 3.1 --- */
#define WM_SETREDRAW    0x000B
#define WM_ACTIVATEAPP  0x001C
#define WM_CANCELMODE   0x001F
#define WM_MOUSEACTIVATE 0x0021
#define WM_CHILDACTIVATE 0x0022
#define WM_VKEYTOITEM   0x002E
#define WM_CHARTOITEM   0x002F
#define WM_COMPAREITEM  0x0039
#define WM_DELETEITEM   0x002D
#define WM_GETFONT      0x0031
#define WM_WINDOWPOSCHANGED 0x0047
#define WM_CTLCOLOR     0x0019
#define WM_GETDLGCODE   0x0087
#define WM_SYSKEYUP     0x0105
#define WM_MBUTTONDBLCLK 0x0209
#define WM_MENUSELECT   0x011F
#define WM_MENUCHAR     0x0120
#define WM_ENTERIDLE    0x0121
#define WM_PARENTNOTIFY 0x0210
#define WM_MDISETMENU   0x0230
#define DLGC_WANTARROWS 0x0001
#define DLGC_WANTTAB    0x0002
#define DLGC_WANTALLKEYS 0x0004
#define DLGC_HASSETSEL  0x0008
#define DLGC_DEFPUSHBUTTON 0x0010
#define DLGC_UNDEFPUSHBUTTON 0x0020
#define DLGC_RADIOBUTTON 0x0040
#define DLGC_WANTCHARS  0x0080
#define DLGC_STATIC     0x0100
#define DLGC_BUTTON     0x2000
#define BM_SETSTATE     (WM_USER + 3)
#define BM_SETSTYLE     (WM_USER + 4)
#define DM_GETDEFID     (WM_USER + 0)
#define DM_SETDEFID     (WM_USER + 1)
#define EM_LINELENGTH   (WM_USER + 17)
#define EM_SETPASSWORDCHAR (WM_USER + 28)
#define LB_SETSEL       (WM_USER + 6)
#define LB_SELECTSTRING (WM_USER + 13)
#define LB_GETSELCOUNT  (WM_USER + 17)
#define LB_GETSELITEMS  (WM_USER + 18)
#define LB_GETHORIZONTALEXTENT (WM_USER + 20)
#define LB_SETHORIZONTALEXTENT (WM_USER + 21)
#define LB_SETCOLUMNWIDTH (WM_USER + 22)
#define LB_GETITEMRECT  (WM_USER + 25)
#define LB_SELITEMRANGE (WM_USER + 28)
#define LB_SETCARETINDEX (WM_USER + 31)
#define LB_GETCARETINDEX (WM_USER + 32)
#define LB_SETITEMHEIGHT (WM_USER + 33)
#define LB_GETITEMHEIGHT (WM_USER + 34)
#define LB_FINDSTRINGEXACT (WM_USER + 35)
#define LB_SETANCHORINDEX (WM_USER + 61)    /* erst ab Windows 95 */
#define LB_GETANCHORINDEX (WM_USER + 62)
#define LB_ERR          (-1)
#define LB_ERRSPACE     (-2)
#define LBS_NOREDRAW    0x0004L
#define LBS_MULTIPLESEL 0x0008L
#define LBS_NOINTEGRALHEIGHT 0x0100L
#define LBS_MULTICOLUMN 0x0200L
#define LBS_WANTKEYBOARDINPUT 0x0400L
#define LBS_DISABLENOSCROLL 0x1000L
#define LBN_ERRSPACE    (-2)
#define LBN_SELCANCEL   3
#define LBN_KILLFOCUS   5
#define CBS_SIMPLE      0x0001L
#define CBS_OWNERDRAWFIXED 0x0010L
#define CBS_SORT        0x0100L
#define CBS_HASSTRINGS  0x0200L
#define CB_GETEDITSEL   (WM_USER + 0)
#define CB_SETEDITSEL   (WM_USER + 2)
#define CB_DELETESTRING (WM_USER + 4)
#define CB_GETCOUNT     (WM_USER + 6)
#define CB_GETLBTEXTLEN (WM_USER + 9)
#define CB_INSERTSTRING (WM_USER + 10)
#define CB_FINDSTRING   (WM_USER + 12)
#define CB_GETITEMDATA  (WM_USER + 16)
#define CB_SETITEMDATA  (WM_USER + 17)
#define CB_GETDROPPEDSTATE (WM_USER + 23)
#define CB_FINDSTRINGEXACT (WM_USER + 24)
#define CB_SETITEMHEIGHT (WM_USER + 19)
#define CB_ERR          (-1)
#define CBN_SETFOCUS    3
#define CBN_KILLFOCUS   4
#define CBN_EDITUPDATE  6
#define CBN_DROPDOWN    7
#define EN_SETFOCUS     0x0100
#define EN_KILLFOCUS    0x0200
#define SS_BLACKRECT    0x04L
#define SS_GRAYRECT     0x05L
#define SS_BLACKFRAME   0x07L
#define SS_GRAYFRAME    0x08L
#define SS_SIMPLE       0x0BL
#define SS_LEFTNOWORDWRAP 0x0CL
#define SS_NOPREFIX     0x80L
#define ODT_MENU        1
#define ODT_LISTBOX     2
#define ODT_COMBOBOX    3
#define ODT_BUTTON      4
#define ODA_DRAWENTIRE  1
#define ODA_SELECT      2
#define ODA_FOCUS       4
#define ODS_SELECTED    0x0001
#define ODS_GRAYED      0x0002
#define ODS_DISABLED    0x0004
#define ODS_CHECKED     0x0008
#define ODS_FOCUS       0x0010
#define DS_ABSALIGN     0x0001L
#define DS_SETFONT      0x0040L
#define DS_MODALFRAME   0x0080L
#define CTLCOLOR_MSGBOX 0
#define CTLCOLOR_EDIT   1
#define CTLCOLOR_LISTBOX 2
#define CTLCOLOR_BTN    3
#define CTLCOLOR_DLG    4
#define CTLCOLOR_SCROLLBAR 5
#define CTLCOLOR_STATIC 6
#define GCW_HBRBACKGROUND (-10)
#define SC_SIZE         0xF000
#define SC_MOVE         0xF010
#define SC_MINIMIZE     0xF020
#define SC_MAXIMIZE     0xF030
#define SC_NEXTWINDOW   0xF040
#define SC_CLOSE        0xF060
#define SC_KEYMENU      0xF100
#define SC_RESTORE      0xF120
#define SIZE_RESTORED   0
#define SIZE_MINIMIZED  1
#define SIZE_MAXIMIZED  2
#define VK_CAPITAL      0x14
#define VK_MENU         0x12
#define VK_INSERT       0x2D
#define VK_MULTIPLY     0x6A
#define VK_DIVIDE       0x6F
#define VK_F9           0x78
#define VK_F10          0x79
#define VK_F11          0x7A
#define VK_F12          0x7B
#define MK_LBUTTON      1
#define MK_RBUTTON      2
#define MK_SHIFT        4
#define MK_CONTROL      8
#define MK_MBUTTON      16
#define MF_HILITE       0x0080
#define MF_MENUBREAK    0x0040
#define MF_HELP         0x4000
#define COLOR_MENU      4
#define COLOR_GRAYTEXT  17
#define SM_CXVSCROLL    2
#define SM_CYHSCROLL    3
#define SM_CXBORDER     5
#define SM_CYBORDER     6
#define SM_CXFRAME      32
#define SM_CYFRAME      33
#define HTCLIENT        1
#define MB_RETRYCANCEL  0x0005
#define MB_ABORTRETRYIGNORE 0x0002
#define MB_DEFBUTTON2   0x0100
#define IDABORT         3
#define IDRETRY         4
#define IDIGNORE        5
#define MDITILE_VERTICAL 0
#define MDITILE_HORIZONTAL 1
#define NULL_ERASE      0

/* Quellen der 6.x: -DGUI_ANSI, dann sind alle Texte ANSI (CP1252). Bildschirm, Titel,
 * Tasten, Ablage und INI-Dateien setzt die Bibliothek um, GuiOemToAnsi und GuiAnsiToOem
 * arbeiten wie in der 6.x */
#ifdef GUI_ANSI
__attribute__((weak)) const char gui_ansi = 1;
#endif

/* Zwischenablage der FAPI: hier die der Oberflaeche */
#undef DosClipPut
#undef DosClipGet
#define DosClipPut(s, p, n) (GuiSetClipboardData(CF_OEMTEXT, (p), (n)) ? 0 : FAPI_ERROR)
unsigned gui_clip_get(char *p, unsigned n);     /* Laenge des Ganzen oder Fehler */
#define DosClipGet(s, p, n) gui_clip_get((p), (n))

/* --- nur FAPI32 --- */
void  GuiTaskSwitch(WORD i);              /* Fenster i aus GuiTaskInfo nach vorn */
/* Speicher; 0 = keiner mehr. Kleine Stuecke, grosse Bloecke nimmt DosAllocMem */
void *GuiAlloc(unsigned n);             /* mit Nullen */
void *GuiRealloc(void *p, unsigned n);
void  GuiFree(void *p);
unsigned GuiMemSize(const void *p);
/* Bitmap aus einer Bitmapdatei oder Ressource (DIB, 1, 4, 8 oder 24 Bit). map: n
 * Paare "diese Farbe wird zu jener" */
HBITMAP GuiLoadDIB(const void *dib, const DWORD *map, unsigned n);
BOOL  GuiBitmapSize(HBITMAP b, int *w, int *h);
/* Text mit Grund (ETO_OPAQUE) und Grenze (ETO_CLIPPED) in r */
#define ETO_OPAQUE      2
#define ETO_CLIPPED     4
void  GuiExtTextOut(HDC dc, int x, int y, WORD fl, const RECT *r, const char *s, int n);
/* Beschleuniger: Tabelle von struct gui_accel, die letzte hat fl & 80h */
struct gui_accel { uint8_t fl, rsv; uint16_t key, cmd; };
#define GA_VIRTKEY      1
#define GA_SHIFT        4
#define GA_CTRL         8
#define GA_ALT          16
BOOL  GuiTranslateAccelerator(HWND h, const struct gui_accel *t, const MSG *m);
BOOL  GuiTranslateMDISysAccel(HWND client, const MSG *m);
HMENU GuiLoadMenu(const void *tpl);     /* Vorlage wie MENUTEMPLATE von Win16 */
HWND  GuiCreateDialog(const void *tpl, HWND owner, GUIPROC proc, DWORD param);
int   GuiGetMenuString(HMENU m, WORD pos, char *buf, int n, WORD fl);
WORD  GuiGetMenuState(HMENU m, WORD pos, WORD fl);
WORD  GuiGetMenuItemID(HMENU m, int pos);
HMENU GuiGetSystemMenu(HWND h);
BOOL  GuiInvalidated(HWND h);           /* noch etwas zu zeichnen? */
void  GuiValidate(HWND h);

HWND  GuiGetCapture(void);
void  GuiSetCursorPos(int x, int y);    /* wirkt nur, wenn ein Fenster des Programms vorn ist */
/* Lage ohne Symbol und Vollbild, im Elternfenster; Ergebnis: 1 Symbol, 2 Vollbild */
int   GuiGetNormalRect(HWND h, RECT *r);
HWND  GuiWindowFromPoint(POINT p);      /* nur Fenster dieses Programms, 0 = keins */

/* Threads. Von allen Threads, die Fenster benutzen, laeuft immer nur einer; die
 * anderen kommen dran, wenn er auf eine Nachricht wartet oder zwischen GuiLeave
 * und GuiEnter (dort sind Gui...-Aufrufe verboten). Dafuer duerfen alle ihre
 * Daten ohne weitere Sperre teilen und jedem Fenster Nachrichten schicken. */
unsigned GuiThread(void (*f)(void *), void *arg, unsigned stack);       /* Handle */
void  GuiLeave(void);
void  GuiEnter(void);
const void *GuiSelf(void);              /* Kennung des laufenden Threads */
/* wartet auf eines der n Handles, bedient dabei keine Nachrichten: Ergebnis von
 * NK_WAIT. msg: endet auch mit n, wenn eine Nachricht da ist */
int   GuiWait(int32_t *h, unsigned n, unsigned ms, BOOL msg);

#endif
