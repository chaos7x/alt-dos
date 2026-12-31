/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OS/2-1.x-Schicht (docs/OS2-1X.md): gemeinsame Hilfen der
 * Uebersetzungs-DLLs DOSCALLS, VIOCALLS, KBDCALLS, NLS ...
 *
 * Jede DLL ist ein NE-Modul (`format os2 dll`, MULTIPLEDATA: jeder
 * Prozess hat seine eigene Kopie der Daten unter demselben Selektor).
 * Exporte sind `__far __pascal` wie bei OS/2 1.x (Argumente von links
 * nach rechts, der Aufgerufene raeumt den Stapel), `__loadds` laedt das
 * eigene Datensegment. SS ist der Stapel des Programms (-zu).
 *
 * Die FAPI nimmt Zeiger als Offset relativ zu DS beim Aufruf: fx()
 * setzt DS fuer den einen Aufruf auf den Selektor des Puffers.
 */
#ifndef OS2DLL_H
#define OS2DLL_H

#include "../include/fapi_abi.h"
#include "../include/natapi.h"
#include "../include/fapi_err.h"

/* 5.x: FAPI_OPEN kennt keine Freigabe (SHARE) - Bits weglassen, sonst
   gaelte ein lesendes Oeffnen als OPEN_RW */
#ifndef OPEN_SHARE_MASK
#define OPEN_SHARE_MASK 0
#endif

typedef unsigned short USHORT;
typedef short          SHORT;
typedef unsigned long  ULONG;
typedef long           LONG;
typedef unsigned char  UCHAR;
typedef unsigned short SEL;
typedef char __far    *PSZ;
typedef void __far    *PVOID;
typedef USHORT __far  *PUSHORT;
typedef ULONG __far   *PULONG;
typedef UCHAR __far   *PBYTE;
typedef SEL __far     *PSEL;

/* Wie bei OS/2: ein Aufruf veraendert nur AX, alle anderen Register
   bekommt das Programm zurueck. Das Startstueck von Microsoft C zaehlt
   in BX ueber DosQHandType (vorher Endlosschleife in ARJ). Wer ein
   Segment freigibt, darf ES nicht zuruecklegen, es kann gerade
   ungueltig geworden sein (der Kernel setzt es dann auf 0): API_ES. */
#pragma aux __pascal "^" parm routine [] modify exact [ax];
#define API_ES   "^" parm routine [] modify exact [ax es]
#define API      __far __pascal __loadds
#define FP_SEG(p) ((unsigned)((unsigned long)(void __far *)(p) >> 16))
#define FP_OFF(p) ((unsigned)(unsigned long)(void __far *)(p))
#define MK_FP(s, o) ((void __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))

/* FAPI-Aufruf mit DS = sel (Puffer des Programms oder eigene Daten) */
unsigned fx(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux fx = \
    0x1E                        /* push ds                     */ \
    0x8E 0xDE                   /* mov ds, si                  */ \
    0x9A 0x00 0x00 0x23 0x00    /* call far 0023:0000 (FAPI)   */ \
    0x1F                        /* pop ds                      */ \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] \
    __value [__ax] \
    __modify [__bx __cx __dx];

/* eigenes Datensegment */
unsigned my_ds(void);
#pragma aux my_ds = 0x8C 0xD8 __value [__ax];   /* mov ax, ds */
#define F(fn, a1, a2, a3) fx((fn), my_ds(), (a1), (a2), (a3))
#define OWN(p) ((unsigned)(p))                  /* naher Zeiger -> Offset */
/* dasselbe fuer Variablen auf dem Stapel des Rufers (SS != DS) */
unsigned my_ss(void);
#pragma aux my_ss = 0x8C 0xD0 __value [__ax];   /* mov ax, ss */
#define FS(fn, a1, a2, a3) fx((fn), my_ss(), (a1), (a2), (a3))
#define LOC(p) FP_OFF(p)                        /* lokale Variable -> Offset */

/* OS/2-Fehlercodes */
#define NO_ERROR                 0
#define ERROR_INVALID_FUNCTION   1
#define ERROR_FILE_NOT_FOUND     2
#define ERROR_PATH_NOT_FOUND     3
#define ERROR_TOO_MANY_OPEN_FILES 4
#define ERROR_ACCESS_DENIED      5
#define ERROR_INVALID_HANDLE     6
#define ERROR_NOT_ENOUGH_MEMORY  8
#define ERROR_INVALID_DRIVE      15
#define ERROR_CURRENT_DIRECTORY  16
#define ERROR_NO_MORE_FILES      18
#define ERROR_WRITE_PROTECT      19
#define ERROR_NOT_READY          21
#define ERROR_SHARING_VIOLATION  32
#define ERROR_LOCK_VIOLATION     33
#define ERROR_FILE_EXISTS        80
#define ERROR_INVALID_PARAMETER  87
#define ERROR_INTERRUPT          95
#define ERROR_OPEN_FAILED        110
#define ERROR_BUFFER_OVERFLOW    111
#define ERROR_DISK_FULL          112
#define ERROR_INVALID_LEVEL      124
#define ERROR_INVALID_SEGMENT_NUMBER 180
#define ERROR_ENVVAR_NOT_FOUND   203
#define ERROR_NO_DATA            232
#define ERROR_VIO_INVALID_PARMS  421
#define ERROR_KBD_INVALID_IOWAIT 445

/* FAPI-Fehler -> OS/2-Fehler; `allg` fuer NK_ERROR */
USHORT os2_err(unsigned r, USHORT allg);

/* fehlende Funktion (Stummel aus tools/os2stubs.py): Meldung auf die
   Fehlerausgabe; os2_mod = Name der DLL */
extern const char os2_mod[];
void __far __loadds os2_missing(unsigned ord);

unsigned os2_strlen(const char __far *s);

/* DOSCALLS: PID (Taskplatz + 1) und TID (1 = erster Thread) */
USHORT os2_pid(USHORT __far *parent);
USHORT os2_tid(void);

#endif
