/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Native API von AT-DOS 6.x (docs/NATIVE-API-6X.md, Stufen N0/N1,
 * 21.12.2026): neutrale Namen fuer die Kernelaufrufe, auf denen die
 * Subsysteme stehen - OS/2-1.x-Schicht (os2/), DOS-Box (kernel/dem.c,
 * redir.c) und Win16/GUI (gui/). Vorbild ist die native API von 7.x
 * (docs/KERNEL-7X.md, wie ntdll bei NT).
 *
 * In 6.x gibt es keine zweite Kernelschnittstelle: jeder Name hier ist
 * nur ein zweiter Name fuer eine FAPI-Nummer (gleicher Wert, gleiche
 * Register BX/CX/DX). Kein Byte Code, kein Byte Speicher. Aufgerufen
 * wird ueber den Weg der jeweiligen Schicht (fx()/F() in os2dll.h,
 * fapi_call in GUI.EXE, kf_box_fapi in dem.c). In 7.x zeigt dieser
 * Header auf die echte native API; der Code der Schichten bleibt.
 *
 * Klassen jedes FAPI-Aufrufs (Stufe N0):
 *   N  nativ   neutral, gehoert keinem Subsystem          -> NK_*
 *   D  Dienst  Konsole, Grafik, Ton, Netz, Geraete;
 *              in 7.x eigene Dienste (CONHOST, Anzeige)  -> NKD_*
 *   H  Haus    Bequemlichkeit der FAPI fuer FX-Programme
 *              (Umgebung, aktuelles Laufwerk/Verzeichnis); in 7.x
 *              FAPI32, Subsysteme halten das dort selbst  -> FAPI_*
 *   V  Verwaltung  Systemwerkzeuge (Treiber, Laufwerke,
 *              Energie, Prozessliste); in 7.x eigene
 *              Verwaltungsschnittstelle                 -> FAPI_*
 * Subsysteme benutzen fuer N und D nur die Namen hier (tools/nkcheck.py
 * prueft das beim Bauen); H und V bleiben sichtbar als FAPI_* - das ist
 * die Liste dessen, was ein Subsystem in 7.x anders loesen muss.
 *
 * Neue FAPI-Aufrufe bekommen hier eine Klasse (sonst bricht nkcheck ab)
 * und werden, wo es geht, als N neutral entworfen (Stufe N5).
 * Die Zeilen "@H"/"@V" unten liest nkcheck.py - Format beibehalten.
 */
#ifndef NATAPI_H
#define NATAPI_H

#include "fapi_abi.h"

/* ---- N: nativ -------------------------------------------------------- */
/* System und Zeit */
#define NK_GETVERSION       FAPI_GETVERSION
#define NK_GETDATETIME      FAPI_GETDATETIME
#define NK_SETDATETIME      FAPI_SETDATETIME
#define NK_QTICKS           FAPI_QTICKS
#define NK_RANDOM           FAPI_RANDOM
/* Prozesse und Threads */
#define NK_EXECPGM          FAPI_EXECPGM
#define NK_EXIT             FAPI_EXIT
#define NK_CWAIT            FAPI_CWAIT
#define NK_LINK             FAPI_LINK
#define NK_QCHILDRC         FAPI_QCHILDRC
#define NK_THREAD           FAPI_THREAD
#define NK_PRTY             FAPI_PRTY
#define NK_YIELD            FAPI_YIELD
#define NK_SLEEP            FAPI_SLEEP
#define NK_SETSIGHANDLER    FAPI_SETSIGHANDLER
#define NK_SIGRETURN        FAPI_SIGRETURN
/* Speicher und Module */
#define NK_ALLOCSEG         FAPI_ALLOCSEG
#define NK_FREESEG          FAPI_FREESEG
#define NK_SEGCTL           FAPI_SEGCTL
#define NK_SHRSEG           FAPI_SHRSEG
#define NK_MODULE           FAPI_MODULE
#define NK_GETMOD           FAPI_GETMOD
#define NK_GETRES           FAPI_GETRES
/* Handles: Dateien, Pipes, Geraete */
#define NK_OPEN             FAPI_OPEN
#define NK_CREATE           FAPI_CREATE
#define NK_READ             FAPI_READ
#define NK_WRITE            FAPI_WRITE
#define NK_SEEK             FAPI_SEEK
#define NK_SEEKL            FAPI_SEEKL
#define NK_CLOSE            FAPI_CLOSE
#define NK_BUFRESET         FAPI_BUFRESET
#define NK_DUP              FAPI_DUP
#define NK_DUP2             FAPI_DUP2
#define NK_QHANDTYPE        FAPI_QHANDTYPE
#define NK_FHINFO           FAPI_FHINFO
#define NK_NEWSIZE          FAPI_NEWSIZE
#define NK_FILELOCK         FAPI_FILELOCK
#define NK_PIPE             FAPI_PIPE
#define NK_NPIPE            FAPI_NPIPE
#define NK_OPENDRIVE        FAPI_OPENDRIVE
#define NK_DEVIOCTL         FAPI_DEVIOCTL
/* Namensraum der Dateisysteme */
#define NK_FINDENTRY        FAPI_FINDENTRY
#define NK_DELETE           FAPI_DELETE
#define NK_MKDIR            FAPI_MKDIR
#define NK_RMDIR            FAPI_RMDIR
#define NK_MOVE             FAPI_MOVE
#define NK_SETFINFO         FAPI_SETFINFO
#define NK_QFSINFO          FAPI_QFSINFO
#define NK_FREESPACE        FAPI_FREESPACE
#define NK_LABEL            FAPI_LABEL
/* Synchronisation und Nachrichten */
#define NK_SEM              FAPI_SEM
#define NK_QUEUE            FAPI_QUEUE
#define NK_TIMER            FAPI_TIMER

/* ---- D: Dienste ------------------------------------------------------ */
/* Konsole (7.x: CONHOST) */
#define NKD_VIOWRTSTR       FAPI_VIOWRTSTR
#define NKD_VIOWRTSTRATT    FAPI_VIOWRTSTRATT
#define NKD_VIOWRTTTY       FAPI_VIOWRTTTY
#define NKD_VIOCLS          FAPI_VIOCLS
#define NKD_VIOSETMODE      FAPI_VIOSETMODE
#define NKD_VIOSETCURPOS    FAPI_VIOSETCURPOS
#define NKD_VIOSETLINES     FAPI_VIOSETLINES
#define NKD_VIOGETROWS      FAPI_VIOGETROWS
#define NKD_VIOGETBUF       FAPI_VIOGETBUF
#define NKD_VIOSHOWBUF      FAPI_VIOSHOWBUF
#define NKD_VIOSETANSI      FAPI_VIOSETANSI
#define NKD_VIOWIN          FAPI_VIOWIN
#define NKD_KBDCHARIN       FAPI_KBDCHARIN
#define NKD_KBDPEEK         FAPI_KBDPEEK
#define NKD_KBDSHIFT        FAPI_KBDSHIFT
#define NKD_KBDRATE         FAPI_KBDRATE
#define NKD_KBDSETLAYOUT    FAPI_KBDSETLAYOUT
#define NKD_KBDGETLAYOUT    FAPI_KBDGETLAYOUT
#define NKD_MOUOPEN         FAPI_MOUOPEN
#define NKD_MOUREADEVENT    FAPI_MOUREADEVENT
#define NKD_MOUSHOWPTR      FAPI_MOUSHOWPTR
#define NKD_CLIPPUT         FAPI_CLIPPUT
#define NKD_CLIPGET         FAPI_CLIPGET
/* Grafik (7.x: Anzeigedienst ueber die Grafik-DDI) */
#define NKD_VIOSETGFX       FAPI_VIOSETGFX
#define NKD_VIOGETPHYSBUF   FAPI_VIOGETPHYSBUF
#define NKD_VIOSETPAL       FAPI_VIOSETPAL
#define NKD_VIOSETPLANE     FAPI_VIOSETPLANE
#define NKD_VIOSETPAGE      FAPI_VIOSETPAGE
#define NKD_VESA            FAPI_VESA
/* Ton, Netz, Geraete */
#define NKD_AUDIO           FAPI_AUDIO
#define NKD_CDAUDIO         FAPI_CDAUDIO
#define NKD_BEEP            FAPI_BEEP
#define NKD_NET             FAPI_NET
#define NKD_NBQ             FAPI_NBQ
#define NKD_JOYSTICK        FAPI_JOYSTICK
#define NKD_COMCTL          FAPI_COMCTL

/* ---- H und V: bleiben FAPI_* (Liste fuer nkcheck.py) ----------------- */
/* @H FAPI_GETARGS FAPI_GETENV FAPI_SETENV FAPI_ENVENTRY FAPI_CHDIR
   @H FAPI_QCURDIR FAPI_SELECTDISK FAPI_QCURDISK FAPI_SETTITLE
   @H FAPI_SHUTDOWNHOLD
   @V FAPI_MEMINFO FAPI_SHUTDOWN FAPI_DISKINFO FAPI_OPENDISK
   @V FAPI_FMTTRACK FAPI_SUBST FAPI_QSUBST FAPI_SYSINFO FAPI_JOIN
   @V FAPI_QJOIN FAPI_CACHEINFO FAPI_BUSINFO FAPI_PROC FAPI_CODEPAGE
   @V FAPI_EJECT FAPI_DRIVER FAPI_LOOP FAPI_KLOG FAPI_UFS FAPI_UNINAME
   @V FAPI_POWER */

/* ---- Fehler (neutral; Umsetzung je Subsystem in fapi_err.h) ---------- */
#define NK_ERROR            FAPI_ERROR      /* allgemein / nicht gefunden */
#define NK_E_WP             FAPI_ERR_WP
#define NK_E_FULL           FAPI_ERR_FULL
#define NK_E_EXIST          FAPI_ERR_EXIST
#define NK_E_DENIED         FAPI_ERR_DENIED
#define NK_E_INUSE          FAPI_ERR_INUSE
#define NK_E_NOTREADY       FAPI_ERR_NOTREADY
#define NK_E_FRAG           FAPI_ERR_FRAG
#define NK_E_NONET          FAPI_ERR_NONET
#define NK_E_TIMEOUT        FAPI_ERR_TIMEOUT
#define NK_E_AGAIN          FAPI_ERR_AGAIN
#define NK_E_RESET          FAPI_ERR_RESET
#define NK_E_NOCON          FAPI_ERR_NOCON
#define NK_E_LOCKED         FAPI_ERR_LOCKED
#define NK_E_WRITE          FAPI_ERR_WRITE
#define NK_E_INTR           FAPI_ERR_INTR
#define NK_E_FIRST          FAPI_ERR_FIRST  /* alle Fehler sind >= dies  */
#define NK_FAILED(r)        ((unsigned short)(r) >= NK_E_FIRST)

#endif
