/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * Protokoll zwischen GUI.EXE (Server) und FX-Programmen der Oberflaeche
 * (Kundenbibliothek apps/atgui.c) - docs/GUI-NATIV.md.
 *
 * Kennwort eines Eintrags in einer Warteschlange: (Vertreter << 8) | GQ_*,
 * Daten = Stelle eines Rahmens im gemeinsamen Segment (Doppelwort, oben 0;
 * bei GQ_BATCH oben das Ende des Buendels).
 */
#ifndef GUIPROTO_H
#define GUIPROTO_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define GN_QUEUE    "\\QUEUES\\ATGUI"
#define GN_MAGIC    0x4E47          /* "GN"                              */
#define GN_VERSION  1
#define GN_SEGSIZE  32768u          /* gemeinsames Segment je Kunde       */
#define GN_BATCH    256u            /* Buendel 256..4095                  */
#define GN_BATCHEND 4096u
#define GN_CSTACK   4096u           /* Rahmen des Kunden ab hier          */
#define GN_SAREA    24576u          /* Rahmen des Servers (Fernprozeduren) */
#define GN_PROCSEL  0x0002u         /* Selektor einer Fernprozedur: nie ein
                                       gueltiges Codesegment; Offset =
                                       (Vertreter << 8) | Kennung        */
#define GN_NPROC    64              /* Prozeduren je Kunde                */

/* Kunde -> Server */
#define GQ_CONNECT  1               /* Daten = Kopf (Offset 0)            */
#define GQ_CALL     2               /* Rahmen                             */
#define GQ_BATCH    3               /* Daten = Anfang | Ende << 16        */
#define GQ_PROCRET  4               /* Rahmen der Fernprozedur fertig     */
#define GQ_BYE      5               /* Ende; Daten = 0 oder Fehlercode    */
#define GQ_NOMEM    6               /* kein Speicher fuer die Verbindung:
                                       der Server meldet es, das Programm
                                       endet (23.12.2026)                 */
#define GQ_EXEC     7               /* Programm starten (CMD, 6.8): oben der
                                       Selektor auf struct gnexec, keine
                                       Verbindung noetig                  */
/* Server -> Kunde */
#define GQ_REPLY    0x81            /* Aufruf fertig (Rahmen)             */
#define GQ_PROC     0x82            /* Fernprozedur aufrufen (Rahmen)     */
#define GQ_QUIT     0x83            /* Vertreter weg (ExitWindows ...):
                                       Programm beenden                  */

/* Kopf bei Offset 0 des gemeinsamen Segments */
struct gnhdr {
    unsigned short magic, version;
    unsigned short csel;            /* Selektor beim Kunden               */
    unsigned short ssel;            /* -> Selektor beim Server            */
    unsigned short px;              /* -> Nummer des Vertreters           */
    unsigned short hinst;           /* -> hInstance des Vertreters        */
    unsigned short ok;              /* -> 1 = verbunden                   */
    char           queue[32];       /* Schlange des Kunden                */
    char           name[10];        /* Programmname (fuer Fensterliste)   */
};

/* GQ_EXEC: Win16-/Win32-Programm aus der Befehlszeile; Texte OEM */
struct gnexec {
    unsigned short magic, version;
    unsigned short res;             /* 0 = laeuft noch, > 31 gestartet, sonst
                                       der Fehler von WinExec (2, 8, ...) */
    char           dir[264];        /* aktuelles Verzeichnis, mit Laufwerk */
    char           cmd[392];        /* voller Pfad und Argumente          */
};                                  /* 662 Byte                           */

/* Rahmen: Aufruf (fn = GA_*) bzw. Fernprozedur (fn = Kennung) */
struct gnfr {
    unsigned short fn;
    unsigned short nw;              /* Worte in w[]                       */
    unsigned short size;            /* ganzer Rahmen mit Daten (gerade)   */
    unsigned short done;            /* Server: Fernprozedur fertig        */
    unsigned long  res;             /* Ergebnis                           */
    unsigned short w[1];            /* Pascal-Reihenfolge                 */
};
#define GN_FRHDR    12              /* Bytes vor w[]                      */

/* GnTaskInfo (Task-Manager, 09.12.2026): Task i der Oberflaeche */
struct gtask {
    unsigned char  used;
    unsigned char  kind;            /* GT_WIN16 / GT_FX                   */
    unsigned char  hung;            /* 1 = keine Rueckmeldung (5 s)       */
    unsigned char  rsv;
    unsigned short pid;             /* FX: Prozess, Win16: FFFFh          */
    unsigned short main;            /* Hauptfenster (0 = keins sichtbar)  */
    char           name[9];
    unsigned char  rsv2;
    char           title[48];       /* Titel des Hauptfensters (ANSI) -
                                       direkt aus der Fensterliste, ohne
                                       WM_GETTEXT an ein haengendes Programm */
};                                  /* 66 Byte                            */
#define GT_WIN16    0
#define GT_FX       1

/* ExitWindows(rc): Windows 3.1 EW_REBOOTSYSTEM startet den Rechner neu;
   AT-DOS ergaenzt Herunterfahren und "ohne Rueckfrage" (Kernel faehrt
   schon herunter, ein Programm hat abgelehnt, der Benutzer will trotzdem) */
#define EW_REBOOTSYSTEM     0x43
#define EW_ATDOS_POWEROFF   0x44
#define EW_ATDOS_FORCE      0x45

#pragma pack(pop)

#endif
