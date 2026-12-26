/* SPDX-License-Identifier: GPL-2.0-or-later */
/* W32GDI.DLL: gemeinsam (docs/WIN32S.md "Stand C1") */
#ifndef W32GDI_H
#define W32GDI_H
#define STRICT 1
#include <windef.h>
#undef DECLSPEC_IMPORT                  /* PolyBezier usw. stehen hier      */
#define DECLSPEC_IMPORT
#include <windows.h>
#define OL                              /* Export (tools/w32exp.py --ol)  */
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;
#undef CopyMemory
#undef MoveMemory
#define CopyMemory cpymem
#define MoveMemory cpymem
void cpymem(void *d, const void *s, u32 n);
int  w2a(LPCWSTR w, int n, char *b, int nb);
/* Pfade (gdipath.c) */
extern int arc_dir;
BOOL pfad_offen(HDC dc);
BOOL pfad_bez(HDC dc, const POINT *p, DWORD n, BOOL to);
void pfad_bogen(HDC dc, int l, int t, int r, int b, int x1, int y1, int x2, int y2, int art);
BOOL pfad_stelle(HDC dc, int x, int y);
u32  w32path(HDC dc, u32 op, void *b);  /* zur 16-Bit-Seite (g16x.c)      */
/* Metadateien (gdiemf.c, gdiwmf.c) */
BOOL emf_dc(HDC dc);
BOOL emf_roh(HDC dc, u32 type, const u32 *h, u32 nh, const void *d, u32 nd);
u8  *wmf2emf(const u8 *w, u32 n, BOOL kopf, const RECT *frame, HDC dc, u32 *len, u32 *saetze, u32 *griffe);
/* SHELL32 (gdishell.c, gdibrows.c): Eintrag einer ITEMIDLIST */
typedef struct { u16 cb; u8 art; char name[1]; } ID;
#define NX(p) ((ID *)((u8 *)(p) + (p)->cb))
BOOL de(void);                          /* deutsche Texte?                */
u32  idlen(const ID *p);
ID  *idcat(const ID *a, const ID *b, u32 nb);
const ID *letzter(const ID *p);
void idname(const ID *p, char *o);
void sh_kinder(const ID *id, u32 fl, void (*f)(void *arg, ID *voll), void *arg);
u32  sh_attr(const ID *id, u32 want);
#endif
