/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CTLDESK - Bereiche "Desktop", "Schriftarten" und "Cursor" der System-
 * steuerung (25.12.2026, 6.8/5.8, docs/GUI-NATIV.md "Ausbau 6.8"). Eigenes
 * Programm wie CTLSYS, weil CONTROL.EXE auf dem 286 an der Groessengrenze
 * liegt; CONTROL startet es.
 *   CTLDESK DESKTOP      Muster, Hintergrundbild, Bildschirmschoner mit
 *                        Kennwort, Fenster, Symbole, Blinkrate (ctl_desk.c)
 *   CTLDESK SCHRIFTEN    Schriftarten mit Muster, TrueType (ctl_font.c)
 *   CTLDESK CURSOR       Mauszeiger (ctl_cur.c)
 * In der 7.x (FAPI32) ohne Cursor und ohne das, was der Anzeigedienst nicht
 * kennt (Raster, Rahmenbreite, Symbolabstand, Alt+Tab, Blinkrate).
 */
#include "fapi.h"
#include "atgui.h"
#include "crypto.h"

static char windir[80], line[300], tmp[300];
static BYTE tpl[2600];
static struct fapi_dirent fe;

#define CTL_OWN
#include "ctl_util.c"
#ifdef FAPI32
int copy_file(const char *from, const char *to);        /* util.c */
#endif
#include "savepw.c"
#include "ctl_font.c"
#include "ctl_desk.c"
#ifndef FAPI32                          /* 7.x: Zeiger noch fest          */
#include "ctl_cur.c"
#endif

void main(void)
{
    static char args[FAPI_ARGLEN];
    const char *a = args;
    if (!GuiInit("CTLDESK")) {
        puts("CTLDESK l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiGetWindowsDirectory(windir, sizeof(windir));
    DosGetArgs(args);
    while (*a == ' ' || *a == '/')
        a++;
    if (upc(*a) == 'S')
        a_schr();
#ifndef FAPI32
    else if (upc(*a) == 'C')
        a_cur();
#endif
    else
        a_desk();
    GuiTerm();
    DosExit(0);
}
