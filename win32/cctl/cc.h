/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * COMCTL32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand W3"): die
 * gemeinsamen Steuerelemente von Windows 95 und Win32s 1.2x - Statuszeile,
 * Werkzeugleiste, Kurzhinweise, Drehfeld, Fortschritt, Schieber und
 * Bilderlisten. Eigener Code nach der veroeffentlichten Beschreibung
 * (commctrl.h, Win32-SDK); zeichnet nur ueber USER32 und GDI32.
 *
 * CC vor einer Funktion: Export (tools/w32exp.py --cc); eine Zahl in
 * CC_(n) ist ihre feste Ordinalzahl.
 */
#ifndef CC_H
#define CC_H
#define STRICT 1
#define WINCOMMCTRLAPI                  /* ohne dllimport */
#define _WIN32_IE 0x0400
#define _WIN32_WINNT 0x0400
#include <stdarg.h>
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winerror.h>
#include <commctrl.h>

#ifndef UDM_SETPOS32
#define UDM_SETPOS32 (WM_USER + 113)
#define UDM_GETPOS32 (WM_USER + 114)
#endif
#undef ImageList_AddIcon                /* Export und Makro zugleich      */

#define CC
#define CC_(n)
typedef unsigned char u8;

extern HINSTANCE cc_inst;
void *cc_alloc(UINT n);                 /* genullt                        */
void *cc_grow(void *p, UINT n);         /* neuer Teil genullt; p darf 0   */
void cc_free(void *p);
void cc_copy(void *d, const void *s, UINT n);
void cc_zero(void *d, UINT n);
char *cc_dup(const char *s);            /* 0 bleibt 0                     */
HFONT cc_font(void);
#define CC_CONST(s) ((DWORD)(s) >> 16 == 0)

/* Daten je Fenster: Zeiger in den Fensterbytes 0 */
#define DATA(h) ((void *)GetWindowLongA(h, 0))
LRESULT cc_notify(HWND to, HWND from, UINT code, NMHDR *n);
/* Lage am Rand des Elternfensters nach CCS_* */
void cc_align(HWND h, int cy);
/* Text der Kurzhinweise von h an tip weiterreichen */
void cc_relay(HWND tip, HWND h, UINT m, WPARAM w, LPARAM l);

LRESULT CALLBACK StatusProc(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT CALLBACK ToolProc(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT CALLBACK TipProc(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT CALLBACK UpDownProc(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT CALLBACK ProgProc(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT CALLBACK TrackProc(HWND h, UINT m, WPARAM w, LPARAM l);
#endif
