/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W16PROC.EXE - Prozess fuer den Code der Win16-Programme (6.9,
 * docs/ZWEI-PROZESSE.md). GUI.EXE startet ihn mit dem ersten
 * Win16-Programm, wenn SET WIN16PROC=1 gilt. Er meldet sich beim Kernel an
 * und gibt ihm mit INT CDh seine Register; von da an setzt der Kernel hier
 * die der Programme ein. INT CDh kehrt erst zurueck, wenn die GUI endet.
 */
#include "fapi.h"
#include "util.h"

void x_int(void);
#pragma aux x_int = 0xCD 0xCD __modify [__ax __bx __cx __dx __si __di];

void main(void)
{
    if (FAPI_FAILED(fapi_call(FAPI_SEGCTL, SEG_SPLIT, SPLIT_JOIN, 0))) {
        puts("W16PROC startet nur die Oberfl\x84" "che (SET WIN16PROC=1).\r\n");
        DosExit(1);
    }
    x_int();
}
