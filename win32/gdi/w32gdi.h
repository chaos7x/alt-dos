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
#endif
