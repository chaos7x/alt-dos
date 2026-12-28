/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_LIBX.EXE, Hilfsprogramm des Win16-Vergleichstests R_LIB:
 * bindet R_LIB3.DLL ein, deren LibMain 0 liefert. Laeuft es trotzdem an,
 * steht danach das Atom "R_LIBX" da.
 */
#include "w16log.h"
extern WORD FAR PASCAL Lib3Get(WORD i);

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    GlobalAddAtom("R_LIBX");
    return Lib3Get(9);
}
