/* SPDX-License-Identifier: GPL-2.0-or-later */
/* WIN32S.DLL (docs/WIN32S.md): gemeinsam fuer gui/w32.c (Lader,
   Ausnahmen, Dienste fuer KERNEL32.DLL) und gui/w32api.c (Funktionen) */
#ifndef W32_H
#define W32_H
#include "gui.h"
#include "w32sys.h"

#define W32_CSEG  (24 * 16)             /* Stummel der Fensterprozeduren  */

/* Kopf des Umschlags, Lage auch in w32thk.asm. 0-15 bleibt leer wie der
   Anfang eines Win16-Datensegments (Halde: ds:6) */
struct w32env {
    BYTE  null[16];
    WORD  sp;                           /* 10h 16-Bit-SP naechster Aufruf */
    WORD  dsel, csel, fsel;             /* 12h flach Daten, Code; TEB     */
    DWORD esp;                          /* 18h flacher ESP letzter Aufruf */
    WORD  gds;                          /* 1Ch                            */
    WORD  cs16;                         /* 1Eh Stummel, als Daten         */
    DWORD eret;                         /* 20h Ruecksprung im Fenster     */
    DWORD cb;                           /* 24h ESP beim letzten w32_call  */
    DWORD fn;                           /* 28h w32_entry: Ziel            */
    WORD  cs16x, ncls;                  /* 2Ch Stummel als Code, Anzahl   */
    DWORD lin;                          /* lineare Adresse des Fensters   */
    DWORD stk;                          /* Stapel belegt ab hier          */
    WORD  show;
    struct fapi_w32mem m;
};
typedef DWORD (__far __cdecl *W32FN)();
struct w32imp { const char __far *name; W32FN fn; WORD n; };

/* w32thk.asm */
void __cdecl __far w32_entry(void);
void __cdecl __far w32_ret(void);
void __cdecl __far w32_wproc(void);
long __cdecl __far w32_call(DWORD proc, WORD n, const DWORD FAR *arg);
void __cdecl __far w32_go(const void FAR *regs);
void __cdecl __far w32_cpy(WORD sel, DWORD off, void FAR *p, WORD n, WORD out);
WORD __cdecl __far w32_str(WORD sel, DWORD off, void FAR *p, WORD max);

/* w32api.c: Tabellen je DLL. name leer: nur, ob es die DLL gibt.
   -> 1 gefunden, 0 fehlt, 2 DLL unbekannt */
int w32_find(LPCSTR dll, LPCSTR name, struct w32imp FAR *out);

/* w32.c: Dienste ("W32SYS") */
extern const struct w32imp __far w32_sys[];

#define ENV ((struct w32env FAR *)MKFP(wt[cur_task].hinst, 0))
#define GET(off, p, n) w32_cpy(ENV->dsel, off, p, n, 0)
#define PUT(off, p, n) w32_cpy(ENV->dsel, off, (void FAR *)(p), n, 1)
#endif
