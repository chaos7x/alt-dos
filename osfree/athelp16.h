/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Hilfe zu AT-DOS aus den Win16-Programmen (w16libc.c), auch fuer wrc */
#ifndef ATHELP16_H
#define ATHELP16_H
#include "../include/athelp.h"
#define AT_IDHELP 0x7FF1                /* Menuepunkt "Inhalt", F1        */
#ifndef RC_INVOKED
void AtHelp(HWND h, WORD topic);
#endif
#endif
