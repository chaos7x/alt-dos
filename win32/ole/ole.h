/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLE32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand W4"). Das
 * eigentliche OLE 2 ist das eingebaute der Win16-Schicht (gui/ole*.c,
 * gui/stg.c); diese DLL uebersetzt zwischen seinen 16-Bit-Objekten und dem
 * Programm (olemarsh.c). In 32 Bit laufen nur Speicher, Texte und Stroeme
 * auf HGLOBAL (olemem.c), weil dort Zeiger und Griffe des Programms gelten.
 *
 * Eigener Code. Methodenfolge, Argumente und Strukturen nach der
 * veroeffentlichten Schnittstelle (Win32-SDK: objidl.h, oleidl.h).
 *
 * OL vor einer Funktion: Export (tools/w32exp.py --ol).
 */
#ifndef OLE_H
#define OLE_H
#define STRICT 1
#include <stdarg.h>
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <winnls.h>
#include <winerror.h>
#include "../../include/w32ole.h"
#undef IsEqualGUID                      /* Makro und Export zugleich      */

#define OL
#define OL_(n)                          /* feste Ordinalzahl              */
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

typedef struct { u32 d1; u16 d2, d3; u8 d4[8]; } GID;
typedef struct { u16 cf, pad; void *ptd; u32 aspect; long lindex; u32 tymed; } FMT;
typedef struct { u32 tymed; u32 h; void *rel; } MED;
typedef struct { WCHAR *name; u32 type, size[2], mt[2], ct[2], at[2], mode, locks; GID cls; u32 state, res; } STAT;
typedef struct { UINT cb; BOOL mdi; HWND frame; HACCEL acc; UINT n; } FRMINFO;

/* Methode k eines Objekts */
typedef HRESULT (WINAPI *M1)(void *);
typedef HRESULT (WINAPI *M2)(void *, u32);
typedef HRESULT (WINAPI *M3)(void *, u32, u32);
typedef HRESULT (WINAPI *M4)(void *, u32, u32, u32);
typedef HRESULT (WINAPI *M5)(void *, u32, u32, u32, u32);
#define VT(o, k) ((*(void ***)(o))[k])
#define C1(o, k)             ((M1)VT(o, k))(o)
#define C2(o, k, a)          ((M2)VT(o, k))(o, (u32)(a))
#define C3(o, k, a, b)       ((M3)VT(o, k))(o, (u32)(a), (u32)(b))
#define C4(o, k, a, b, c)    ((M4)VT(o, k))(o, (u32)(a), (u32)(b), (u32)(c))
#define C5(o, k, a, b, c, d) ((M5)VT(o, k))(o, (u32)(a), (u32)(b), (u32)(c), (u32)(d))
#define ADDREF(o)  C1(o, 1)
#define RELEASE(o) C1(o, 2)

/* gui/w32ole.c */
u32 WINAPI OtInit(void *proc);
u32 WINAPI OtCall(struct w32oc *c);
u32 WINAPI OtCopy(u32 far16, void *p, u32 n, u32 out);
u32 WINAPI OtStr(u32 far16, char *p, u32 n);
u32 WINAPI OtAlloc(u32 n);
u32 WINAPI OtFree(u32 far16);
u32 WINAPI OtWrap(void *o, u32 ifc);
u32 WINAPI OtUnwrap(u32 far16);
u32 WINAPI OtGlobal(u32 op, u32 v);

/* olemem.c */
void cpy(void *d, const void *s, u32 n);
void clr(void *d, u32 n);
int  gcmp(const void *a, const void *b);        /* 0 = gleich             */
void *tm_alloc(u32 n);                          /* CoTaskMem              */
void tm_free(void *p);
WCHAR *tm_wide(const char *s);
char *tm_ansi(const WCHAR *s);
OL void WINAPI ReleaseStgMedium(MED *m);
OL int WINAPI StringFromGUID2(const GID *g, WCHAR *s, int n);

/* olemarsh.c. Schnittstellen haben eine Kennung in einem Byte: Nummer der
   IID {0000nnnn-0000-0000-C000-000000000046}, 01nnh als 80h + nn */
#define IF_UNK  0x00
#define IF_DATA 0x8E
int  iid_code(const GID *g);                    /* -1: unbekannt          */
void iid_make(GID *g, u32 code);
enum {
#define X(name, fn, sig) N_##name,
W32OLE_LIST
#undef X
    N_ENDE
};
/* Funktion der Win16-Seite mit den Argumenten ab a */
HRESULT ol_call(int nr, u32 *a);
void ol_init(void);
void ol_done(void);
#endif
