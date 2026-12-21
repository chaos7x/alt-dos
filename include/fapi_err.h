/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Eine Fehlertabelle fuer alle Subsysteme (21.12.2026,
   docs/SUBSYSTEME-6X.md): neutrale Fehler (NK_E_* in natapi.h, gleich
   den FAPI_ERR_* in fapi_abi.h) ->
   Fehlercode von DOS bzw. OS/2. Die Nummern sind in beiden Welten
   dieselben (DOS-Erweiterte-Fehler = OS/2 ERROR_*), nur "Platte voll"
   und "unterbrochen" unterscheiden sich. Benutzt von der OS/2-1.x-
   Schicht (os2/os2lib.c), der Box (kernel/dem.c) und Win16
   (gui/krnl.c); was ein Subsystem bewusst anders meldet, steht dort
   vor dem Aufruf. In 7.x wird daraus die Tabelle "native API ->
   Subsystem" (docs/KERNEL-7X.md).

   Makro statt Funktion: Kernel, GUI und DLLs haben verschiedene
   Modelle und Segmente; r wird mehrfach ausgewertet - nur Variablen
   uebergeben. */
#ifndef FAPI_ERR_H
#define FAPI_ERR_H

#include "natapi.h"

#define FERR_OS2    0           /* OS/2 1.x (Dos*-Aufrufe)            */
#define FERR_DOS    1           /* INT 21h (Box, Win16 DOS3Call)      */

/* erweiterter Fehlercode (wie INT 21h 59h bzw. OS/2); def fuer
   NK_ERROR und alles, was die Tabelle nicht kennt */
#define FAPI_ERRCODE(r, def, welt) (                                    \
      (r) == NK_E_WP          ? 19   /* WRITE_PROTECT               */ \
    : (r) == NK_E_FULL        ? ((welt) == FERR_DOS ? 39 : 112)       \
                                      /* HANDLE_DISK_FULL/DISK_FULL  */ \
    : (r) == NK_E_EXIST       ? 80   /* FILE_EXISTS                 */ \
    : (r) == NK_E_DENIED      ? 5    /* ACCESS_DENIED               */ \
    : (r) == NK_E_INUSE       ? 32   /* SHARING_VIOLATION           */ \
    : (r) == NK_E_NOTREADY   ? 21   /* NOT_READY                   */ \
    : (r) == NK_E_LOCKED      ? 33   /* LOCK_VIOLATION              */ \
    : (r) == NK_E_INTR && (welt) == FERR_OS2 ? 95 /* INTERRUPT   */ \
    : (def))

/* Aufrufe aus DOS 2.x (3Ch, 3Dh, 39h ...) melden in AX nur die alten
   Codes; Teilungs-, Sperr- und Schreibschutzfehler werden dort zu 5
   (Zugriff verweigert), wie es Win16 bisher meldete */
#define FAPI_ERRCODE_ALT(c) \
    ((c) == 32 || (c) == 33 || (c) == 19 ? 5 : (c))

#endif
