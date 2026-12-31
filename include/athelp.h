/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * athelp.h - Kontextnummern der eigenen Hilfe (ATDOS.HLP deutsch,
 * ATDOSEN.HLP englisch; docs/WINHELP.md "Eigene Hilfe"). Die Themen heissen
 * in den Texten hlp/de und hlp/en wie hier ohne HLP_; tools/mkhlp.py prueft,
 * dass es jedes gibt.
 */
#ifndef ATHELP_H
#define ATHELP_H

#define HLP_INHALT    1
#define HLP_BEDIENUNG 2
#define HLP_WINHELP   3
#define HLP_PROGMAN   10
#define HLP_WINFILE   20
#define HLP_WF_DISK   21      /* Datentraeger formatieren */
#define HLP_CONTROL   30
#define HLP_PRINTMAN  40
#define HLP_TASKMGR   50
#define HLP_CONHOST   60
#define HLP_NOTEPAD   100
#define HLP_WRITE     110
#define HLP_PBRUSH    120
#define HLP_CARDFILE  130
#define HLP_CALENDAR  140
#define HLP_CALC      150
#define HLP_CLOCK     160
#define HLP_CHARMAP   170
#define HLP_CLIPBRD   180
#define HLP_PACKAGER  190
#define HLP_RECORDER  200
#define HLP_TERMINAL  210
#define HLP_MESSAGES  220
#define HLP_SOUNDREC  300
#define HLP_MEDIA     310      /* nur 7.x */
#define HLP_PLAYER    315
#define HLP_CDPLAYER  320
#define HLP_CTLMIDI   330
#define HLP_CTLAWE    340
#define HLP_CTLCODEC  350
#define HLP_SYSINFO   400
#define HLP_DEVMGR    410
#define HLP_DISKMAN   420
#define HLP_CFGEDIT   430
#define HLP_REGEDIT   440
#define HLP_PIFEDIT   450
#define HLP_SOL       500
#define HLP_WINMINE   510
#define HLP_REVERSI   520

#endif
