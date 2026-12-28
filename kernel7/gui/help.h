/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Hilfe aufrufen (helpreq.c), auch aus Programmen ohne Gui... */
#ifndef K7_HELP_H
#define K7_HELP_H
#include <stdint.h>
#include "../../include/athelp.h"

/* Auftrag HELP_* (atgui.h) an WINHELP, 0 = startet nicht */
int help_send(const char *file, unsigned cmd, uint32_t data);
/* Thema HLP_* der Hilfe zu AT-DOS, 0 = Liste der Stichwoerter */
int help_topic(unsigned t);

#endif
