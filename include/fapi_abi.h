/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * FAPI - Family API, Aufrufschnittstelle (AT-DOS 5.0/6.0, alternative Zeitlinie)
 *
 * Anwendungen laufen in Ring 3 und haben keinen Zugriff auf Hardware,
 * I/O-Ports oder fremden Speicher. Der einzige Weg nach unten ist das
 * FAPI-Call-Gate im GDT:
 *
 *     call far FAPI_GATE:0000
 *
 *     AX = Funktionsnummer, BX/CX/DX = Argumente, Rueckgabe in AX
 *     Zeiger-Argumente sind near und beziehen sich auf das DS des Aufrufers.
 *
 * Oeffentlich ist jeder Aufruf, der nicht hier als intern steht: er
 * behaelt Nummer, Bedeutung und Strukturen (docs/SDK-DDK.md). Interne
 * Aufrufe gehoeren den mitgelieferten Werkzeugen und Diensten; ihre
 * Nummer bleibt belegt, ihre Form darf sich aendern. Die Zeilen
 * "@INTERN" liest tools/sdkcheck.py - Format beibehalten.
 *
 * @INTERN FAPI_SIGRETURN FAPI_DISKINFO FAPI_OPENDISK FAPI_FMTTRACK
 * @INTERN FAPI_SUBST FAPI_QSUBST FAPI_JOIN FAPI_QJOIN FAPI_CACHEINFO
 * @INTERN FAPI_BUSINFO FAPI_DRIVER FAPI_LOOP FAPI_KLOG FAPI_UFS
 * @INTERN FAPI_UNINAME FAPI_SEGCTL FAPI_VIOWIN FAPI_NBQ
 */
#ifndef FAPI_ABI_H
#define FAPI_ABI_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define FAPI_GATE           0x23    /* GDT-Eintrag 4, RPL 3            */

#define FAPI_GETVERSION     0x00    /* -> AX = 0x060A (Major<<8|Minor)  */
#define FAPI_VIOWRTSTR      0x01    /* BX = String, CX = Zeile<<8|Spalte */
#define FAPI_YIELD          0x02    /* CPU kooperativ abgeben           */
#define FAPI_EXIT           0x03    /* Task beenden, BX = Rueckgabewert (0-255) */
#define FAPI_SLEEP          0x04    /* BX = Millisekunden               */
#define FAPI_MEMINFO        0x05    /* BX = Puffer fuer struct fapi_meminfo,
                                       CX = dessen Groesse (0 = alte 10 Byte) */
#define FAPI_ALLOCSEG       0x06    /* BX = Groesse (0 = 64 KB) -> Selektor */
#define FAPI_FREESEG        0x07    /* BX = Selektor                    */
#define FAPI_KBDCHARIN      0x08    /* -> AX = Zeichen | Scancode << 8  */
#define FAPI_KBDPEEK        0x09    /* wie KBDCHARIN, wartet nicht, 0 = nichts */
#define FAPI_VIOWRTTTY      0x0A    /* BX = Text, CX = Laenge           */
#define FAPI_VIOCLS         0x0B    /* Bildschirm der Sitzung loeschen  */
#define FAPI_EXECPGM        0x0C    /* BX = Befehlszeile, CX = EXEC_*   */
#define FAPI_GETARGS        0x0D    /* BX = Puffer (FAPI_ARGLEN Bytes)  */
#define FAPI_OPEN           0x0E    /* BX = Dateiname, CX = OPEN_* -> Handle */
#define OPEN_READ           0       /* nur lesen (alle alten Programme) */
#define OPEN_RW             2       /* lesen und schreiben, Datei muss da sein,
                                       allein offen; Position 0, nicht gekuerzt */
#define OPEN_SHARE_MASK     0x70    /* | Freigabe wie INT 21h 3Dh Bits 4-6
                                       (6.3): gilt beim Server von NET-USE-
                                       Laufwerken (lokal bleibt die Regel
                                       oben); auch fuer FAPI_CREATE CX     */
#define OPEN_DENYALL        0x10    /* andere duerfen nichts              */
#define OPEN_DENYWRITE      0x20    /* andere duerfen lesen               */
#define OPEN_DENYREAD       0x30    /* andere duerfen schreiben           */
#define OPEN_DENYNONE       0x40    /* andere duerfen alles               */
#define FAPI_READ           0x0F    /* BX = Handle, CX = Puffer, DX = Laenge -> Bytes */
#define FAPI_CLOSE          0x10    /* BX = Handle                      */
#define FAPI_FINDENTRY      0x11    /* BX = struct fapi_dirent, CX = Nummer,
                                       DX = Verzeichnis (0 = aktuelles)  */
#define FIND_SNAME          0x8000  /* in CX: Puffer ist struct fapi_dirent_s,
                                       dazu der 8.3-Name (BACKUP)          */
#define FIND_LNAME          0x4000  /* in CX: lange Namen auch ohne
                                       FX_FLAG_LONGNAMES (6.8/5.8, Datei-
                                       dialoge der GUI)                    */
#define FAPI_KBDSETLAYOUT   0x12    /* BX = .KBL-Daten (278 oder 728 Bytes), 0 = eingebaut */
#define FAPI_KBDGETLAYOUT   0x13    /* BX = Puffer (4 Bytes) fuer die Kennung */
#define KBL_SIZE_BYTES      278     /* Version 1: CP437, 3 Ebenen       */
#define KBL2_SIZE_BYTES     728     /* Version 2: Unicode, 4 Ebenen
                                       (normal, Umschalt, AltGr,
                                       Umschalt+AltGr); KbdSetLayout -> Zahl
                                       der Zeichen, die die aktive Codepage
                                       nicht hat */
#define FAPI_CHDIR          0x14    /* BX = Pfad                        */
#define FAPI_QCURDIR        0x15    /* BX = Puffer -> "C:\DOS"; 130 Bytes, mit
                                       FX_FLAG_LONGNAMES bis 263 (FAPI_PATHLEN+2);
                                       CX = Laufwerk + 1 (0 = aktuelles): wie
                                       MS-DOS merkt sich jeder Task das Ver-
                                       zeichnis von bis zu 4 weiteren Laufwerken
                                       (DosChDir "A:\X" von C: aus) */
#define CURDIR_LNAME        0x8000  /* in CX: lange Namen auch ohne
                                       FX_FLAG_LONGNAMES (6.8/5.8), Puffer
                                       bis 263 Bytes                       */
#define FAPI_SELECTDISK     0x16    /* BX = Laufwerk (0 = A:)           */
#define FAPI_QCURDISK       0x17    /* -> AX = Laufwerk (0 = A:)        */
#define FAPI_CREATE         0x18    /* BX = Dateiname, CX = 0 neu/kuerzen, 1 anhaengen
                                       (| OPEN_DENY*) -> Handle */
#define FAPI_WRITE          0x19    /* BX = Handle, CX = Puffer, DX = Laenge -> Bytes */
#define FAPI_DELETE         0x1A    /* BX = Dateiname                   */
#define FAPI_MKDIR          0x1B    /* BX = Pfad                        */
#define FAPI_RMDIR          0x1C    /* BX = Pfad (Verzeichnis muss leer sein) */
#define FAPI_MOVE           0x1D    /* BX = alter Pfad, CX = neuer Pfad (gleiches Laufwerk) */
/* Signale wie OS/2 (DosSetSigHandler). Der Kernel stellt ein Signal beim
   naechsten Ruecksprung aus der FAPI zu: Er springt in die Weiche (BX, ein
   Offset im eigenen Codesegment, siehe DosSetSigHandler in apps/fapi.h)
   mit AX = Signal; die Weiche ruft den Handler und endet mit DosSigReturn,
   danach laeuft das Programm weiter, als sei der unterbrochene Aufruf
   normal zurueckgekehrt. Wartende Aufrufe (KbdCharIn, DosSleep) kehren
   dafuer vorzeitig zurueck (KbdCharIn mit 0). */
/* Die Weiche liegt im Codesegment des Aufrufs von DosSetSigHandler, sie
   laeuft mit dessen DS (6.6: der Kernel merkt sich beide - GUI.EXE ist ein
   NE-Programm mit mehreren Code- und eigenem Datensegment) */
#define FAPI_SETSIGHANDLER  0x20    /* BX = Weiche (0 = abmelden), CX = Maske SIG_* */
#define FAPI_SIGRETURN      0x21    /* Handler fertig                   */
#define SIG_BREAK           0x01    /* Strg+C                           */
#define SIG_SHUTDOWN        0x02    /* SHUTDOWN / Strg+Alt+Entf: aufraeumen, dann DosExit */
#define SIG_IGNORE          0x8000  /* in CX mit BX = 0: SIG_BREAK ignorieren (6.5,
                                       GUI: Strg+C ist dort eine Taste)  */
#define FAPI_GETENV         0x22    /* BX = Name, CX = Puffer, DX = Laenge -> Laenge des Werts */
#define FAPI_SETENV         0x23    /* BX = "NAME=WERT" (leerer Wert loescht),
                                       CX = ENV_CALLER: in der Umgebung des
                                       Aufrufers (LOGON fuer CMD)        */
#define ENV_CALLER          1
#define FAPI_ENVENTRY       0x24    /* BX = Nummer, CX = Puffer, DX = Laenge -> n-ter Eintrag */
#define FAPI_GETDATETIME    0x25    /* BX = Puffer (4 Bytes): Datum, Uhrzeit im FAT-Format */
#define FAPI_DUP2           0x26    /* BX = Handle (FFFFh = Konsole), CX = Standard-Handle 0-2 */
#define FAPI_DUP            0x27    /* BX = Handle -> neues Handle auf dasselbe */
#define DUP_INHERIT         1       /* CX: kein neues Handle, sondern: Kinder (EXEC)
                                       erben BX unter derselben Nummer -> 0 (6.8) */
#define DUP_NOINHERIT       2       /* ... wieder nicht (Vorgabe)       */
#define FAPI_PIPE           0x28    /* BX = Puffer (2 Worte) -> Lese-, Schreib-Handle */
#define FAPI_VIOWRTSTRATT   0x29    /* wie VioWrtStr, DX = Farbattribut */
#define FAPI_QHANDTYPE      0x2A    /* BX = Handle -> HT_*              */
#define HT_FILE             0
#define HT_DRIVE            3       /* DosOpenDrive                     */
#define HT_DEVICE           4       /* PRN, LPT1-3, NUL                 */
/* Laufwerk als Ganzes (wie DASD bei OS/2), fuer CHKDSK, FORMAT, LABEL.
   Lesen/Schreiben mit DosRead/DosWrite in ganzen Sektoren ab der Position
   (DosSeek, Bytes, Vielfaches der Sektorgroesse), Sektor 0 = Bootsektor
   der Partition. Exklusiv geht nur, wenn keine Datei auf dem Laufwerk
   offen ist; solange gesperrt, lehnt das Dateisystem alle Zugriffe ab.
   Beim Schliessen wird das Laufwerk neu eingelesen. */
#define FAPI_OPENDRIVE      0x2B    /* BX = Laufwerk (0 = A:), CX = DRV_OPEN_* -> Handle */
#define DRV_OPEN_READ       0       /* nur lesen, ohne Sperre           */
#define DRV_OPEN_LOCK       1       /* exklusiv, lesen und schreiben    */
#define DRV_OPEN_LBA        2       /* | : DosSeek-Stelle in Sektoren statt
                                       Byte (Laufwerke ueber 4 GB, 6.0)  */
#define DRV_OPEN_OWNER      4       /* | mit LOCK: der Sperrende darf das
                                       Laufwerk weiter ueber Dateien
                                       benutzen, eigene offene Dateien
                                       stoeren nicht (Laufwerkssperre der
                                       DOS-Box wie MS-DOS 7, 22.11.2026)  */
#define DRV_OPEN_TABLE      8       /* nur FAPI_OPENDISK, mit LBA, ohne LOCK:
                                       schreiben ohne Sperre, aber nur Sektoren
                                       ausserhalb der eingehaengten Laufwerke
                                       (MBR, EBR, freier Platz) oder in selbst
                                       gesperrten - neue Partitionen auf der
                                       Platte, von der AT-DOS laeuft (6.7)  */
/* Ganze Festplatten (FDISK): Nummer 0, 1, ... zaehlt nur Platten mit
   512-Byte-Sektoren (keine Diskette, keine CD) */
#define FAPI_DISKINFO       0x43    /* BX = Platte, CX = struct fapi_diskinfo
                                       -> 0, FAPI_ERROR = keine solche Platte */
#define FAPI_OPENDISK       0x44    /* BX = Platte, CX = DRV_OPEN_* -> Handle;
                                       Sektoren ab 0 (MBR), mit Sperre nur,
                                       wenn auf keinem ihrer Laufwerke etwas
                                       offen ist; alle bleiben bis zum
                                       Schliessen gesperrt */
struct fapi_diskinfo {
    unsigned long  sectors;
    unsigned short bsize;
    char           driver[13];      /* "IDE.SYS"                        */
    unsigned char  unit;            /* Einheit des Treibers             */
    unsigned char  nvol;            /* Laufwerksbuchstaben darauf       */
    unsigned char  rsv;             /* ganze Zylinder am Ende, die das
                                       BIOS nicht meldet (6.0)          */
    unsigned short heads, spt;      /* Geometrie des BIOS (INT 13h/08h),
                                       0 = unbekannt (Platte ohne BIOS)  */
};
/* Diskettenspur formatieren (FORMAT, DISKCOPY): BX = Handle aus
   DosOpenDrive mit DRV_OPEN_LOCK auf einem Diskettenlaufwerk, CX = struct
   fapi_fmttrack. blocks waehlt das Format (720 = 360 KB, 1440 = 720 KB,
   2400 = 1,2 MB, 2880 = 1,44 MB, 5760 = 2,88 MB), es muss zum Laufwerk
   passen; danach gilt es fuer das Laufwerk (DosQFSInfo meldet es).
   -> 0, FAPI_ERR_WP, FAPI_ERROR (Format passt nicht / Fehler) */
#define FAPI_FMTTRACK       0x46
/* SUBST: BX = Laufwerk (0 = A:), CX = Pfad (bestehendes Verzeichnis) oder
   0 = aufheben -> 0, FAPI_ERROR, FAPI_ERR_INUSE (aktuelles Laufwerk eines
   Programms). DosQSubst: BX = Laufwerk, CX = Puffer (130 Byte) -> "C:\DOS" */
/* Schnittstellen (MODE): BX = COM 0-8 oder 10h|LPT 0-2, CX = struct
   fapi_comcfg, DX = 1 einstellen / 0 abfragen -> 0, FAPI_ERROR (kein
   Anschluss), FAPI_ERR_INUSE (Port gehoert einem Treiber, z. B. Maus),
   FAPI_ERR_DENIED (Einstellung kann der Anschluss nicht). COM5-9 (4-8)
   sind Anschluesse von Treibern (6.7, include/comddi.h): base = 0,
   divisor = 0 beim Abfragen heisst schneller als 115200 Baud.
   DX = COM_LINES (6.8): nur die Leitungen, lcr = COM_DTR | COM_RTS |
   COM_BREAK; Baudrate und Format bleiben, danach steht in der Struktur der
   Stand wie beim Abfragen. DX = 1 schaltet DTR und RTS wieder ein */
#define COM_LINES           2
#define COM_DTR             1
#define COM_RTS             2
#define COM_BREAK           4       /* TxD haelt die Nulllage, bis es wieder
                                       ausgeschaltet wird                */
#define FAPI_COMCTL         0x4A
struct fapi_comcfg {
    unsigned short divisor;         /* COM: 115200 / Baud               */
    unsigned char  lcr;             /* COM: Datenbits-5 | Stopp<<2 | Paritaet (UART-LCR) */
    unsigned char  retry;           /* Bit 0: endlos warten (MODE ...,P), Bit 1: Lesen ohne Warten (Win16 ReadComm), Bit 2: RTS/CTS (6.8) */
    unsigned char  lsr, msr;        /* Status (LPT: Druckerstatus in lsr) */
    unsigned short base;            /* Portadresse                      */
};
/* Systemangaben fuer MSD: BX = struct fapi_sysinfo; CX = 1: bios_name und
   vbios_name leer lassen (das ROM abzusuchen dauert auf dem 286 0,6 s) */
#define FAPI_SYSINFO        0x49
struct fapi_sysinfo {
    unsigned char  cpu;             /* 2 = 80286, 3 = 80386, 4 = 486+   */
    unsigned char  fpu;             /* Koprozessor: 0 keiner, 1 287,
                                       2 387-Kern (287XL, 387), seit
                                       6.10: 3 dazu SSE (XMM-Register
                                       werden je Programm gesichert)    */
    unsigned char  vga;             /* VGA erkannt                      */
    unsigned char  model;           /* BIOS-Modellbyte F000:FFFE        */
    char           bios_date[9];    /* F000:FFF5, "MM/TT/JJ"            */
    unsigned char  fdtype[2];       /* Diskettenlaufwerke (CMOS-Typ)    */
    unsigned char  rsv;             /* 6.0: APM-Version (12h = 1.2, 0 = keins),
                                       Bit 7 = APM=OFF in der CONFIG.SYS */
    unsigned short equip;           /* INT 11h                          */
    unsigned short com[4], lpt[3];  /* Portadressen, 0 = keiner         */
    unsigned short conv_kb, ext_kb; /* Speicher laut BIOS               */
    unsigned short kernel_kb;       /* Kernel (Code + Daten)            */
    unsigned short irq_used;        /* Bit n: IRQ n freigegeben         */
    unsigned short uptime_s;
    char           bios_name[64];   /* laengster Text im System-BIOS    */
    char           vbios_name[64];  /* ... im Video-BIOS (C000:0000)    */
    char           drivers[6][13];  /* geladene Treiber (DEVICE=)       */
};
/* JOIN: BX = Laufwerk, CX = Pfad (leeres Verzeichnis, fehlt es, wird es
   angelegt; nicht der Stamm) oder 0 = aufheben -> 0, FAPI_ERROR,
   FAPI_ERR_INUSE (aktuelles Laufwerk eines Programms, offene Dateien,
   Ziel eines SUBST/JOIN), FAPI_ERR_DENIED (Verzeichnis nicht leer).
   Aufheben geht seit 6.7 auch fuer verdeckte Plaetze (MOUNT=, ab 27): das
   Laufwerk hat danach keinen Buchstaben, bis DRVL_ASSIGN einen vergibt.
   DosQJoin: BX = Laufwerk, CX = Puffer (FAPI_CURDIRLEN) -> "C:\CDROM" */
/* ANSI-Folgen in der TTY-Ausgabe der Sitzung (wie OS/2 VioSetAnsi):
   BX = 1 an, 0 aus, 2 nur abfragen -> bisheriger Zustand (0/1) */
#define FAPI_VIOSETANSI     0x4E
/* Ton (Treiber z. B. SB16.SYS): BX = AUD_*. Mehrere Programme duerfen
   oeffnen; zu hoeren ist das Programm der Vordergrund-Sitzung, sonst das
   zuletzt geoeffnete. Die anderen laufen im Echtzeittempo weiter, ihre
   Daten werden verworfen. */
#define FAPI_AUDIO          0x4F
#define FAPI_QTICKS         0x50    /* -> Systemtakt (100 Hz), untere 16 Bit:
                                       Zeitmessung fuer Spieler, Spiele */
/* Busangaben fuer MSD: BX = BUS_*, CX = Nummer (ab 0), DX = Puffer
   -> 0, FAPI_ERROR = keine weiteren Eintraege */
#define FAPI_BUSINFO        0x51
#define FAPI_VESA           0x53    /* BX = VESA_*, CX = Zahl, DX = Zeiger auf
                                       struct fapi_vesamode (6.0)       */
#define FAPI_NEWSIZE        0x52    /* BX = Handle (schreibend), CX = Zeiger auf neue
                                       Groesse (4 Bytes): kuerzen oder mit Nullen
                                       verlaengern (wie DosNewSize bei OS/2) */
#define FAPI_PROC           0x54    /* BX = PROC_*, CX = Tasknummer (0..), DX =
                                       struct fapi_proc (6.0, Taskmanager);
                                       PROC_FILES: offene Dateien (6.8) */
/* 0x55 = FAPI_RBOX in AT-DOS 5.1/5.2 (Kompatibilitaetsbox) - hier frei */
#define FAPI_EJECT          0x57    /* BX = Laufwerk (0 = A:): Medium auswerfen
                                       (CD, ZIP, MO) -> 0, FAPI_ERR_INUSE
                                       (Dateien offen), FAPI_ERR_DENIED (kein
                                       Wechseldatentraeger / Treiber kann es
                                       nicht), FAPI_ERROR (Fehler) */
#define FAPI_CODEPAGE       0x56    /* BX = 0: aktive Codepage -> AX; BX = FFFFh:
                                       CX = Platz in der Liste aus CODEPAGE=
                                       -> Codepage (0 = Ende); sonst BX =
                                       Codepage einschalten (437 immer, sonst
                                       nur vorbereitete) -> 0 / FAPI_ERROR */
#define FAPI_DRIVER         0x58    /* BX = DRVL_*, CX/DX siehe dort: Treiber und
                                       IFS-Module zur Laufzeit (6.0, DEVLOAD) */
#define DRVL_LOAD           0       /* CX = "Pfad [Argumente]" (voller Pfad),
                                       DX = DRVL_IFS fuer ein IFS-Modul ->
                                       Platz 0.., FAPI_ERR_EXIST (schon
                                       geladen), FAPI_ERR_FULL (kein Platz),
                                       FAPI_ERR_NOTREADY (kein Geraet
                                       gefunden), FAPI_ERR_INUSE (laeuft
                                       gerade), FAPI_ERROR (Datei fehlt oder
                                       kein Treiber). Neue Blockgeraete
                                       bekommen die naechsten freien
                                       Buchstaben, CDs nach einem IFS-Modul */
#define DRVL_INFO           1       /* CX = Platz, DX = struct fapi_drvinfo
                                       -> 0, FAPI_ERROR hinter dem letzten */
#define DRVL_UNLOAD         2       /* CX = Name ("NCR8XX.SYS" oder "NCR8XX")
                                       -> 0, FAPI_ERROR (nicht geladen),
                                       FAPI_ERR_INUSE (Dateien offen, aktuelles
                                       Laufwerk eines Programms, SUBST/JOIN,
                                       Ton offen), FAPI_ERR_DENIED (Start-
                                       laufwerk), FAPI_ERR_NOTREADY (der
                                       Treiber kennt DRV_DEINIT nicht) */
#define DRVL_IFS            1
#define DRVL_DDI            3       /* CX = Platz, DX = struct drv_info
                                       (include/drv.h, 44 Byte) -> 0,
                                       FAPI_ERR_NOTREADY (Treiber ohne
                                       DRV_INFO), FAPI_ERROR (Platz frei
                                       oder ungueltig) - docs/DDI.md   */
#define DRVL_RESCAN         4       /* CX = Platte wie bei DosDiskInfo: Partitions-
                                       tabelle neu einlesen (6.7, CFDISK).
                                       Unveraenderte Partitionen behalten ihr
                                       Laufwerk, geloeschte werden abgemeldet,
                                       neue bekommen die naechsten freien
                                       Buchstaben -> 0, FAPI_ERR_DENIED (die
                                       Startpartition ist weg oder anders),
                                       FAPI_ERR_INUSE (Laufwerk einer weg-
                                       gefallenen Partition wird benutzt, oder
                                       Platte gesperrt), beide Male bleibt
                                       alles beim Alten; FAPI_ERROR (keine
                                       solche Platte) */
#define DRVL_ASSIGN         5       /* CX = Laufwerk einer Partition (0 = A:,
                                       ab 26 verdeckt, siehe QFS_HIDDEN), DX =
                                       freier Buchstabe oder ASSIGN_NONE (kein
                                       Buchstabe, verdeckter Platz) -> 0; gilt
                                       bis zum naechsten Start (6.7, DISKMAN).
                                       FAPI_ERR_DENIED (Startlaufwerk),
                                       FAPI_ERR_INUSE (wird benutzt),
                                       FAPI_ERR_EXIST (Buchstabe belegt),
                                       FAPI_ERR_FULL (kein verdeckter Platz),
                                       FAPI_ERROR (keine Partition, noch per
                                       JOIN eingehaengt) */
#define ASSIGN_NONE         0xFF
struct fapi_drvinfo {
    char           name[13];        /* "" = Platz frei                  */
    unsigned char  kind;            /* 0 frei, 1 Treiber, 2 IFS-Modul   */
    unsigned char  units;           /* Blockgeraete des Treibers        */
    unsigned char  rsv;
    unsigned long  drives;          /* Bit n = Laufwerk 'A' + n         */
};
#define FAPI_LOOP           0x59    /* BX = LOOP_*, CX/DX siehe dort: Datei als
                                       Laufwerk (6.1, LOOP) */
#define FAPI_KLOG           0x5A    /* Kernelmeldungen (DMESG): BX = Puffer,
                                       CX = Laenge, DX = Stelle ab der
                                       aeltesten Meldung -> AX = kopierte
                                       Bytes; CX = 0 -> AX = Laenge des
                                       Protokolls; CX = 0, DX = FFFFh ->
                                       loeschen; CX = 0, DX = KLOG_SEQ
                                       (6.8) -> AX = Zahl aller je
                                       geschriebenen Bytes, untere 16 Bit.
                                       Zeile = '[' Sekunden.Hundertstel ']'
                                       Text, seit 6.8 steht statt '[' das
                                       Byte 10h + Stufe (0-7 wie Linux),
                                       wenn die Stufe nicht 6 (info) ist  */
#define KLOG_SIZE           8192u   /* Ring im Kernel, mindestens (6.8: ab
                                       8 MB 16 KB, ab 32 MB 32 KB)        */
#define KLOG_SEQ            0xFFFEu
#define FAPI_NET            0x5B    /* Netzwerk (6.2, TCPIP.SYS): BX = NET_*,
                                       CX = Parameterblock, DX = Groesse;
                                       ohne Netz FAPI_ERR_NONET */
#define FAPI_RANDOM         0x5C    /* Entropie (6.3): BX = Puffer, CX = Laenge
                                       (bis 34) -> Pool des Kernels (8
                                       Doppelworte, gemischt aus dem
                                       Zeitpunkt jedes Hardware-Interrupts
                                       ausser dem Takt, dahinter die Zahl
                                       der Ereignisse) -> AX = Bytes. Roh:
                                       vor Gebrauch hashen (apps/tls.c) */
#define FAPI_UFS            0x5D    /* Dateisystem in Ring 3 (6.3, NET USE,
                                       kernel/ufs.c): BX = UFS_*, CX/DX
                                       siehe dort */
#define UFS_REG             1       /* CX = struct fapi_ufsreg (Laufwerk,
                                       Name) -> 0, FAPI_ERR_EXIST, FULL  */
#define UFS_GET             2       /* CX = struct fapi_ufsreq, DX = Puffer
                                       (UFS_DATA): wartet auf den naechsten
                                       Auftrag -> 0; op UFSOP_QUIT = Ende */
#define UFS_PUT             3       /* CX = Antwort (status, Felder), DX =
                                       Daten (len Byte) -> 0             */
#define UFS_DEL             4       /* CX = Laufwerk: Dienst beenden lassen
                                       -> 0, FAPI_ERR_INUSE, FAPI_ERROR */
#define UFS_INFO            5       /* CX = Laufwerk, DX = struct
                                       fapi_ufsreg -> 0, FAPI_ERROR     */
#define UFS_GETT            6       /* wie UFS_GET, wartet aber hoechstens
                                       rq.n Sekunden (vom Dienst vorher
                                       gesetzt) -> op UFSOP_IDLE, wenn
                                       nichts kam (Netzdrucker: Ende eines
                                       Auftrags nach einer Frist wie NT) */
#define UFS_LPT             0x80    /* Laufwerk = UFS_LPT + n: Drucker LPTn+1
                                       statt eines Laufwerks (NET USE
                                       LPT1: \\server\drucker). Auftraege:
                                       UFSOP_WRITE (h = Handle-Kennung,
                                       pos unbenutzt), UFSOP_CLOSE (h) beim
                                       Schliessen des Handles */
#define FAPI_FILELOCK       0x5E    /* Bereichssperre (6.3, wie OS/2
                                       DosSetFileLocks): BX = Handle, CX =
                                       struct fapi_lock -> 0, FAPI_ERR_
                                       LOCKED (fremd gesperrt / nicht
                                       gesperrt). Wirkt auf NET-USE-
                                       Laufwerken beim Server; lokal immer
                                       0 (zwei Schreiber gibt es lokal nie) */
#define FAPI_JOYSTICK       0x5F    /* Gameport (6.4): BX = struct
                                       fapi_joy -> 0, FAPI_ERROR (kein
                                       Gameport). Misst die vier Achsen
                                       ueber den PIT, hoechstens 3 ms mit
                                       gesperrten Interrupts */
struct fapi_joy {
    unsigned       buttons;             /* Bit 0-3: Taste 1-4 gedrueckt   */
    unsigned       axis[4];             /* us bis Ende der Messung (X1, Y1,
                                           X2, Y2), FFFFh = nicht da     */
};
#define FAPI_KBDRATE        0x60    /* Wiederholrate (6.4): BX = Byte fuer
                                       den Tastaturbefehl F3h (Bit 0-4 Rate,
                                       0 = 30/s .. 31 = 2/s; Bit 5-6
                                       Verzoegerung 250/500/750/1000 ms),
                                       FFFFh = nur abfragen -> AX = bisher.
                                       Gilt fuer die ganze Tastatur */
#define FAPI_BEEP           0x61    /* Ton am PC-Lautsprecher (6.4, wie OS/2
                                       DosBeep): BX = Hz (37-32767), CX = ms
                                       (auf 10 ms gerundet); wartet so lange */
#define FAPI_SETTITLE       0x62    /* Titel der eigenen Sitzung (6.4, CMD
                                       TITLE): BX = Text (bis 40 Zeichen),
                                       0 bzw. "" = wieder der Programmname */
#define FAPI_UNINAME        0x63    /* Unicode-Original eines Namens (6.3,
                                       BACKUP/RESTORE): BX = 0 lesen, 1
                                       merken; CX = Name (ein Pfadteil, wie
                                       das Programm ihn sieht, Fremdes als
                                       '_'), DX = UTF-16 (bis 255 Zeichen +
                                       0). Lesen liefert das Original, das
                                       der Kernel diesem Task zuletzt zu dem
                                       Namen gab (DosFindEntry, Pfad) -> AX =
                                       Zeichen, 0 = keins; Merken: legt der
                                       Task den Namen danach an, schreibt
                                       FAT das Original */
#define FAPI_GETRES         0x64    /* Ressource eines NE-Moduls (6.4, wie
                                       DosGetResource von OS/2 1.x): BX =
                                       Modulkennung (0 = eigenes Programm,
                                       sonst FAPI_GETMOD bzw. AX beim DLL-
                                       Start), CX = Typ, DX = Kennung (je als
                                       Zahl) -> AX = Selektor eines neuen
                                       Segments mit den Daten (DosFreeSeg
                                       gibt es frei), FAPI_ERROR = nicht da */
#define FAPI_GETMOD         0x65    /* Kennung einer DLL des eigenen Tasks
                                       (6.4, wie DosGetModHandle): BX = Name
                                       (ohne .DLL) -> AX = Kennung, 0 = nicht
                                       geladen */
#define FAPI_SEGCTL         0x66    /* Segmente fuer einen Lader im Ring 3
                                       (GUI, Win16-Programme im GUI-Prozess):
                                       BX = SEG_*, CX/DX siehe dort -> 0,
                                       FAPI_ERROR */
#define SEG_TOCODE          0       /* CX = eigenes Datensegment -> Code
                                       (lesbar), gleicher Selektor. DX = 1:
                                       laeuft im rufenden Prozess, auch wenn
                                       SEG_SPLIT Programme getrennt haelt */
#define SEG_TODATA          1       /* CX = Codesegment -> wieder Daten */
#define SEG_REALLOC         2       /* CX = Datensegment, DX = neue Groesse
                                       (0 = 64 KB), Selektor bleibt, Inhalt
                                       bleibt, Neues ist 0              */
#define SEG_INTHND          3       /* CX:DX = Handler fuer INT n aus dem
                                       Programm (CX = 0 aus). Stapel beim
                                       Handler: n, IP hinter INT, CS, FLAGS
                                       - n selbst herunternehmen, IRET  */
#define SEG_NPHND           4       /* CX:DX = Handler fuer #NP (Selektor
                                       eines Segments mit P = 0 geladen,
                                       Laden bei Bedarf), CX = 0 aus. Stapel
                                       wie SEG_INTHND, statt n der Selektor;
                                       IP zeigt auf den Befehl selbst
                                       (IRET wiederholt ihn)              */
#define SEG_ABSENT          5       /* CX = eigenes Segment -> P = 0 (Zugriff
                                       gibt #NP); SEG_TOCODE/TODATA setzen
                                       P wieder                          */
#define SEG_DISCARD         6       /* CX = eigenes Codesegment im
                                       Programmbereich: verwerfbar (wie
                                       DISCARDABLE bei Windows) - braucht
                                       Speicher, gibt der Kernel es ganz
                                       frei (P = 0, nichts in die Aus-
                                       lagerungsdatei), der #NP-Handler
                                       (SEG_NPHND) laedt es neu        */
#define SEG_ALIAS           7       /* CX = eigener Selektor, DX = 0 Daten,
                                       1 Code, 2 Code im rufenden Prozess
                                       (SEG_SPLIT) -> neuer Alias-Eintrag (gleiche
                                       Basis/Grenze; frei mit DosFreeSeg) */
#define SEG_GETDESC         8       /* CX = Selektor, DS:DX = struct
                                       fapi_segdesc <- Basis, Grenze, Zugriff */
#define SEG_SETDESC         9       /* CX = eigener Alias-Eintrag, DS:DX =
                                       struct fapi_segdesc: Basis/Grenze nur
                                       in eigenem Speicher (Programmbereich),
                                       Zugriff F2h/FAh, mit P = 0 beliebig;
                                       acc Bit 14 = D (32 Bit). Eigenes
                                       Codesegment: nur D umschalten, sonst
                                       alles gleich (6.6, WinG/CMACRO32) */
#define SEG_NEWSEL          10      /* CX = Anzahl (bis 64) -> erster von CX
                                       Alias-Eintraegen am Stueck, P = 0  */
#define SEG_HUGE            11      /* CX = Groesse / 256 -> erster Selektor
                                       von Kacheln zu 64 KB (Abstand 8, wie
                                       __AHINCR, Grenze jeweils bis zum
                                       Blockende wie Windows 3.1), jede
                                       mit DosFreeSeg frei */
struct fapi_segdesc { unsigned long base, limit; unsigned short acc; };
#define SEG_XCPTHND         12      /* Ausnahme-Handler des Prozesses (6.6,
                                       wie die Schutzverletzung von Windows
                                       3.1): CX = 0 aus, sonst DS:DX = struct
                                       fapi_xcpt_reg (Handler, eigener
                                       Stapel). Eine Ausnahme aus Ring 3
                                       (#GP, #SS, #PF ...), die sonst den
                                       Prozess beendet, springt mit IF wie
                                       vorher dorthin; SS:SP zeigt auf struct
                                       fapi_xcpt_info. Danach ist der Handler
                                       aus (erneut setzen) - er kehrt nicht
                                       zurueck, sondern macht anderswo weiter
                                       oder beendet den Prozess.        */
struct fapi_xcpt_reg { unsigned short ip, cs, sp, ss; };
#define SEG_PTRHND          16      /* CX:DX = Handler der GUI, CX = 0 aus.
                                       Rechnet der Prozess im Ring 3, ohne
                                       die Maus abzuholen, springt der Takt
                                       dorthin (Stapel: 0, IP, CS, FLAGS -
                                       IRET setzt fort). Der Handler zieht
                                       den Mauszeiger nach (MOU_PEEK) und
                                       gibt auf 5.x auch ab              */
/* 13 (SEG_SEL40) und 14 (SEG_OS2ENV) gab es bis 6.7: Selektor 0040h bildet
   seit 6.8 WIN16.DLL nach (SEG_GPHND), die Umgebung von OS/2 1.x legt
   DOSCALLS.DLL an - die Nummern bleiben frei */
#define SEG_FRESH           15      /* CX = eigenes Datensegment im
                                       Programmbereich: Inhalt weg, die
                                       Seiten werden frei und kommen beim
                                       naechsten Zugriff genullt wieder;
                                       Groesse und Zusage bleiben - der
                                       Zugriff kann nicht scheitern (6.7,
                                       Arbeitspuffer der GUI) */
#define SEG_GPHND           19      /* CX:DX = Handler fuer #GP aus 16-Bit-
                                       Code (6.8; nicht INT n, dafuer
                                       SEG_INTHND), CX = 0 aus. Stapel wie
                                       SEG_NPHND, statt des Selektors der
                                       Fehlercode: der Handler bildet den
                                       Befehl nach und setzt IP dahinter,
                                       oder er meldet CX = 1 ("nicht
                                       meiner") und wiederholt ihn mit IRET
                                       - dann gilt SEG_XCPTHND           */
#define SEG_W32WIN          17      /* CX = Plaetze zu 64 KB (4-8192, vor
                                       dem 01.01.2027 1024) ->
                                       erster von drei Selektoren: flach
                                       Code, flach Daten (32 Bit, Grenze =
                                       Fensterende), letzter Platz als
                                       16-Bit-Daten (belegt). Alles andere
                                       ist nur vorgemerkt (Win32s, Probe
                                       W0); DosFreeSeg auf den zweiten gibt
                                       das Fenster frei                 */
#define SEG_W32MEM          18      /* CX = flacher Datenselektor, DS:DX =
                                       struct fapi_w32mem: Auftrag op fuer
                                       alle Seiten von off bis off + len - 1,
                                       nie die ersten 64 KB             */
struct fapi_w32mem { unsigned long off, len; unsigned short op; };
#define W32M_COMMIT         0       /* belegen (genullt beim ersten Zugriff,
                                       schon Belegtes bleibt)           */
#define W32M_FREE           1       /* freigeben                        */
#define W32M_RW             2       /* Zugriff: alles, nur lesen, keiner
                                       (nur belegte Seiten)             */
#define W32M_RO             3
#define W32M_NONE           4
#define W32M_TEST           5       /* -> 0, wenn alle beschreibbar sind */
#define W32M_SEG            6       /* belegen und einen 16-Bit-Datenselektor
                                       darauf (len hoechstens 64 KB, off muss
                                       an keiner Seite beginnen) -> Selektor,
                                       frei mit DosFreeSeg (nur er, nicht
                                       die Seiten; erst er, dann sie)   */
#define SEG_W32TICK         20      /* CX:DX = 32-Bit-Adresse im Fenster, 0 =
                                       aus. Rechnet der Prozess in 32-Bit-
                                       Code eines Fensters (SEG_W32WIN),
                                       macht der Takt hoechstens 25-mal je
                                       Sekunde dort weiter; auf dem Stapel
                                       des Programms EIP, CS, EFLAGS (je 32
                                       Bit), IRETD setzt fort. Fehlt die
                                       Stapelseite, erst beim naechsten Takt
                                       (6.8, Threads in Win32-Programmen) */
#define SEG_SPLIT           21      /* Win16-Programme in eigenem Prozess (6.9,
                                       Versuch, kernel/w16proc.c): CX =
                                       SPLIT_*, DS:DX siehe dort        */
#define SPLIT_OPEN          1       /* GUI: DS:DX = struct fapi_split     */
#define SPLIT_JOIN          2       /* W16PROC.EXE wird der zweite Prozess;
                                       danach INT CDh: kehrt erst zurueck,
                                       wenn die GUI endet                 */
#define SPLIT_KILL          3       /* GUI: das Programm, das seit der Frist
                                       rechnet, abbrechen                 */
#define SPLIT_STAT          4       /* DS:DX = struct fapi_splitstat, 0 =
                                       zweiter Prozess ist da             */
#define SPLIT_CLOSE         5       /* GUI: doch nicht (W16PROC fehlt)    */
struct fapi_split {
    unsigned short ip, cs;              /* dorthin, wenn ein Programm laenger
                                           rechnet, mit SS:SP aus save    */
    void __far *save;                   /* SS, SP der Hauptschleife       */
    void __far *late;                   /* Wort: 1 = Frist um, 2 = zweiter
                                           Prozess beendet                */
    void __far *cur;                    /* Wort: laufende Task der GUI, unter
                                           0 = Hauptschleife (wartet ohne
                                           Frist)                         */
    unsigned short fill;                /* 64-KB-Segment voller CDh       */
    unsigned short own;                 /* erster LDT-Platz der Programme */
    unsigned short ncs;                 /* ein Codeselektor der GUI       */
    unsigned char  local[32];           /* Codesegmente der GUI (Bit je LDT-
                                           Platz), die auch dort laufen   */
};
struct fapi_splitstat {
    unsigned long calls, rets;          /* Wechsel zur GUI, zum Programm  */
    unsigned long lazy, faults, late;   /* Deskriptoren uebertragen; INT n,
                                           #NP, Fehler; Fristen           */
    unsigned short ldt;                 /* LDT-Eintraege dort             */
    short w;                            /* Prozess, -1 keiner             */
};
struct fapi_xcpt_info {
    unsigned short vec, err;            /* Ausnahme, Fehlercode           */
    unsigned short ip, cs, flags, sp, ss, ds, es;   /* beim Fehler        */
    unsigned short thread;              /* 0 Hauptthread, 1 anderer       */
    unsigned long  cr2;                 /* #PF: Adresse                   */
    unsigned long  eip, esp, eflags;    /* 6.8: ungekuerzt (32-Bit-Code)  */
    unsigned long  edi, esi, ebp, ebx, edx, ecx, eax;
    unsigned short fs, gs;
};
#define FAPI_MODULE         0x67    /* DLLs zur Laufzeit (6.5, wie
                                       DosLoadModule/DosFreeModule/
                                       DosGetProcAddr/DosGetModName von
                                       OS/2 1.x, docs/FAPI-IPC.md): BX =
                                       MODULE_*, CX/DX siehe dort */
#define MODULE_LOAD         0       /* CX = Name ("FOO" sucht FOO.DLL im
                                       Programmverzeichnis, \DOS\SYSTEM,
                                       \DOS; mit ':' oder '\\' ein Pfad),
                                       DX = Wort fuer die Kennung -> 0,
                                       FAPI_ERROR (nicht da/kein NE),
                                       FAPI_ERR_FULL (kein Platz),
                                       FAPI_ERR_DENIED (Start-Routine
                                       meldete Fehler). Start-Routinen
                                       laufen vor der Rueckkehr im Ring 3 */
#define MODULE_FREE         1       /* CX = Kennung -> 0, FAPI_ERROR      */
#define MODULE_PROCADDR     2       /* CX = struct fapi_procaddr -> 0,
                                       FAPI_ERROR (nicht da)             */
#define MODULE_NAME         3       /* CX = Kennung, DX = Puffer
                                       (FAPI_PATHLEN) -> voller Pfad;
                                       Kennung 0 = eigenes Programm (NE
                                       ab 6.6, FX ab 6.10; als DOS-
                                       Programm FAPI_ERROR)              */
struct fapi_procaddr {
    unsigned short mod;             /* Kennung                           */
    unsigned short ord;             /* Ordinalzahl, 0 = Name gilt        */
    char           name[34];        /* Name (bis 33 Zeichen + 0)         */
    unsigned short off, sel;        /* -> Einsprung                      */
};
#define FAPI_SEM            0x68    /* Semaphoren (6.5, wie DosCreateSem/
                                       DosSemRequest/DosSemSet/DosSemClear/
                                       DosSemWait/DosMuxSemWait von OS/2
                                       1.x, docs/FAPI-IPC.md): BX = SEM_*,
                                       CX = struct fapi_sem (MUXWAIT:
                                       struct fapi_muxsem), DX = Name bei
                                       CREATE/OPEN. Kennung (sem): RAM-
                                       Semaphore = Fernzeiger auf ein
                                       Doppelwort im eigenen Speicher (0 =
                                       frei; kein Anlegen noetig), System-
                                       semaphore = Wert aus CREATE/OPEN.
                                       Frist ms: FFFFFFFFh = ohne, 0 = nur
                                       pruefen. -> 0, FAPI_ERROR (Kennung/
                                       Name), FAPI_ERR_TIMEOUT, _INTR
                                       (Signal wartet), _DENIED (exklusiv,
                                       gehoert einem anderen) */
#define SEM_CREATE          0       /* DX = "\SEM\name", ms = SEM_EXCL
                                       oder 0 -> sem; FAPI_ERR_EXIST,
                                       FAPI_ERR_FULL (32 im System)      */
#define SEM_OPEN            1       /* DX = Name -> sem                   */
#define SEM_CLOSE           2       /* letzter Verweis loescht sie;
                                       FAPI_ERR_INUSE = gehoert dem
                                       Aufrufer noch                     */
#define SEM_SET             3
#define SEM_CLEAR           4       /* frei, Wartende laufen weiter; nach
                                       mehrfachem REQUEST erst beim
                                       letzten                           */
#define SEM_WAIT            5       /* bis sie frei ist (nimmt sie nicht) */
#define SEM_SETWAIT         6       /* setzen, dann wie WAIT              */
#define SEM_REQUEST         7       /* warten und nehmen. Systemsemaphore:
                                       Besitzer mit Zaehler; -> 1 statt 0,
                                       wenn der Vorbesitzer endete, ohne
                                       freizugeben                       */
#define SEM_MUXWAIT         8       /* bis eine der n frei ist -> index   */
#define SEM_EXCL            1       /* CREATE: solange sie jemandem
                                       gehoert, setzt/loescht nur er     */
#define FAPI_MUXSEM_MAX     16
struct fapi_sem {
    unsigned long  sem;             /* Kennung                           */
    unsigned long  ms;              /* Frist; CREATE: SEM_*-Merker        */
};
struct fapi_muxsem {
    unsigned short n, index;        /* Anzahl, -> Nummer der freien      */
    unsigned long  ms;
    unsigned long  sem[FAPI_MUXSEM_MAX];
};
#define FAPI_SHRSEG         0x69    /* gemeinsame Segmente (6.5, wie
                                       DosAllocShrSeg/DosGetShrSeg/
                                       DosGiveSeg von OS/2 1.x): BX =
                                       SHRSEG_* -> AX = Selektor im eigenen
                                       (GIVE: im anderen) Task. Jeder Task
                                       hat seinen eigenen Selektor auf
                                       denselben Speicher; DosFreeSeg bzw.
                                       das Programmende gibt ihn ab, der
                                       letzte den Speicher. FAPI_ERROR
                                       (Name/Selektor/Task), FAPI_ERR_EXIST,
                                       FAPI_ERR_FULL (kein Speicher, LDT
                                       voll; im System 32 mit Namen, 192 ohne) */
#define SHRSEG_ALLOC        0       /* CX = Groesse (0 = 64 KB), DX =
                                       "\\SHAREMEM\\name" oder 0 (ohne
                                       Namen, nur zum Weitergeben); mit
                                       Nullen gefuellt                   */
#define SHRSEG_GET          1       /* DX = Name                          */
#define SHRSEG_GIVE         2       /* CX = eigener Selektor eines
                                       gemeinsamen Segments, DX = Task
                                       (Nummer wie DosProc) -> Selektor,
                                       der dort gilt (dem anderen Programm
                                       mitteilen)                        */
#define FAPI_NPIPE          0x6A    /* Named Pipes (6.5, wie DosMakeNmPipe/
                                       DosConnectNmPipe/DosDisConnectNmPipe/
                                       DosPeekNmPipe/DosWaitNmPipe/
                                       DosTransactNmPipe/DosCallNmPipe von
                                       OS/2 1.x): BX = NPIPE_*. Der Kunde
                                       oeffnet "\\PIPE\\name" mit DosOpen
                                       (FAPI_ERR_INUSE = keine Instanz
                                       lauscht gerade); beide Seiten lesen,
                                       schreiben und schliessen mit DosRead/
                                       DosWrite/DosClose. Lesen wartet auf
                                       Daten; 0 = Gegenseite hat geschlossen.
                                       Schreiben wartet auf Platz;
                                       FAPI_ERROR = Gegenseite weg/getrennt.
                                       8 Instanzen im System, Puffer 2 KB je
                                       Richtung */
#define NPIPE_MAKE          0       /* CX = Name, DX = NP_* -> Handle einer
                                       neuen Instanz (Diener); mehrfach mit
                                       demselben Namen = mehrere Kunden
                                       zugleich. FAPI_ERR_FULL            */
#define NPIPE_CONNECT       1       /* CX = Handle: auf einen Kunden warten
                                       -> 0, FAPI_ERR_INTR                */
#define NPIPE_DISCONNECT    2       /* CX = Handle: Kunden abhaengen (sein
                                       Handle ist dann tot), Puffer leer   */
#define NPIPE_PEEK          3       /* CX = Handle, DX = struct fapi_nppeek */
#define NPIPE_WAIT          4       /* CX = Name, DX = Zeiger auf Frist in
                                       ms (unsigned long): bis eine Instanz
                                       lauscht -> 0, FAPI_ERR_TIMEOUT,
                                       FAPI_ERROR (Name unbekannt)        */
#define NPIPE_TRANSACT      5       /* CX = Handle, DX = struct fapi_nptrans:
                                       Nachricht schreiben, Antwort lesen
                                       (nur NP_MSG)                       */
#define NPIPE_CALL          6       /* CX = Name, DX = struct fapi_npcall:
                                       oeffnen, TRANSACT, schliessen      */
#define NP_MSG              1       /* Nachrichtenbetrieb: jedes Schreiben
                                       (bis 2046 Byte) ist eine Nachricht,
                                       ein Lesen liefert hoechstens eine  */
#define NP_INBOUND          2       /* (6.8) nur Kunde -> Diener          */
#define NP_OUTBOUND         4       /* (6.8) nur Diener -> Kunde; Lesen und
                                       Schreiben in der Gegenrichtung:
                                       FAPI_ERR_DENIED                    */
                                    /* (6.8) Bits 8-15: hoechstens so viele
                                       Instanzen des Namens (0 = beliebig),
                                       darueber FAPI_ERR_INUSE            */
#define NPIPE_STATE         7       /* (6.8) CX = Handle, DX = struct
                                       fapi_npstate: Betriebsart setzen und
                                       alles ueber die Instanz abfragen   */
#define NPM_NOWAIT          1       /* diese Seite wartet nie: Lesen und
                                       CONNECT -> FAPI_ERR_AGAIN, Schreiben
                                       nimmt nur, was passt               */
#define NPM_BYTES           2       /* diese Seite liest Nachrichten als
                                       Bytestrom                          */
#define NPX_MODE            1       /* mask: mode setzen                  */
#define NPX_MS              2       /* mask: ms setzen                    */
#define NPW_DEFAULT         0xFFFFFFFEUL    /* Frist bei WAIT/CALL: die der
                                       Pipe (NPX_MS, sonst 50 ms)         */
#define NPS_DISC            1       /* Zustand: angelegt/getrennt         */
#define NPS_LISTEN          2       /* wartet auf einen Kunden            */
#define NPS_CONN            3       /* verbunden                          */
#define NPS_CLOSING         4       /* Gegenseite hat geschlossen         */
struct fapi_nppeek {
    unsigned short buf, n;          /* Puffer (eigenes DS), Groesse       */
    unsigned short got;             /* -> kopiert (bleibt in der Pipe)    */
    unsigned short avail;           /* -> Byte im Puffer der Pipe         */
    unsigned short msg;             /* -> Rest der laufenden Nachricht    */
    unsigned short state;           /* -> NPS_*                           */
};
struct fapi_nptrans {
    unsigned short wbuf, wn;        /* Nachricht                          */
    unsigned short rbuf, rn;        /* Puffer fuer die Antwort            */
    unsigned short got;             /* -> Laenge der Antwort              */
};
struct fapi_npstate {
    unsigned short mask;            /* NPX_*                              */
    unsigned short mode;            /* NPM_* dieser Seite                 */
    unsigned long  ms;              /* Vorgabefrist (Diener setzt sie)    */
    unsigned short side;            /* -> 0 Diener, 1 Kunde               */
    unsigned short flags;           /* -> NP_* wie bei MAKE               */
    unsigned short inst;            /* -> Instanzen dieses Namens         */
    unsigned short state;           /* -> NPS_*                           */
    unsigned short rest;            /* -> Rest der angelesenen Nachricht  */
    unsigned short bufsize;         /* -> Puffer je Richtung in Byte      */
    unsigned short name;            /* Puffer fuer den Namen (FAPI_PATHLEN,
                                       eigenes DS), 0 = keiner            */
    unsigned short data;            /* -> Nutzbyte zum Lesen, ohne die
                                       Laengenworte (die zaehlt avail mit) */
};
struct fapi_npcall {
    unsigned long  ms;              /* Frist, bis eine Instanz lauscht    */
    struct fapi_nptrans t;
};
#define FAPI_THREAD         0x6B    /* Threads (6.5 Stufe 6, wie DosCreateThread/
                                       DosExit/DosSuspendThread/
                                       DosResumeThread von OS/2 1.x): BX =
                                       THREAD_*. Ein Thread teilt mit seinem
                                       Prozess LDT, Speicher, Handles,
                                       Umgebung, Laufwerk und Verzeichnisse;
                                       eigen sind Register, Stapel, 287 und
                                       Kernelstapel. Signale (Strg+C,
                                       SHUTDOWN) gehen an den ersten Thread.
                                       Nummern wie DosProc (Taskplatz)    */
#define THREAD_CREATE       0       /* CX = struct fapi_thread (eigenes DS)
                                       -> Nummer des neuen Threads,
                                       FAPI_ERR_FULL (kein Platz/Speicher),
                                       FAPI_ERROR (Selektoren ungueltig,
                                       DOS-Box) */
#define THREAD_EXIT         1       /* CX = Rueckgabewert: diesen Thread
                                       beenden; der erste Thread beendet
                                       den ganzen Prozess (wie DosExit)  */
#define THREAD_SELF         2       /* -> eigene Nummer                   */
#define THREAD_STATE        3       /* CX = Nummer -> 0 beendet (oder nicht
                                       dieser Prozess), 1 laeuft, 2 wartet
                                       auf ein Kind, 3 wartet, 4 angehalten */
#define THREAD_SUSPEND      4       /* CX = Nummer (anderer Thread desselben
                                       Prozesses) -> 0, FAPI_ERR_INUSE
                                       (wartet gerade oder steckt im Kernel
                                       - spaeter nochmal) */
#define THREAD_RESUME       5       /* CX = Nummer -> 0                   */
#define THREAD_SUSPREQ      6       /* (6.8) wie SUSPEND, aber wartet der
                                       Thread im Kernel, haelt er an, sobald
                                       sein Aufruf fertig ist (wie
                                       DosSuspendThread von OS/2) -> 0    */
#define FAPI_QUEUE          0x6C    /* Warteschlangen (6.5 Stufe 7, wie
                                       DosCreateQueue/DosOpenQueue/
                                       DosWriteQueue/DosReadQueue/
                                       DosPeekQueue/DosPurgeQueue/
                                       DosCloseQueue/DosQueryQueue von OS/2
                                       1.x): BX = QUEUE_*, CX = struct
                                       fapi_queue, DX = Name (CREATE/OPEN).
                                       Nur der Prozess, der sie anlegt,
                                       liest; andere schreiben. Ein Eintrag
                                       traegt Kennwort, Laenge, Fernzeiger
                                       (meist in ein gemeinsames Segment)
                                       und Prioritaet - die Daten selbst
                                       kopiert der Kernel nicht. 16 im
                                       System, je 64 Eintraege */
#define QUEUE_CREATE        0       /* order = QUE_FIFO/LIFO/PRIORITY -> hq;
                                       FAPI_ERR_EXIST, FAPI_ERR_FULL       */
#define QUEUE_OPEN          1       /* -> hq, pid = Besitzer               */
#define QUEUE_WRITE         2       /* hq, request, len, data, prty ->
                                       0, FAPI_ERR_FULL (Schlange voll)    */
#define QUEUE_READ          3       /* hq, elem (0 = erster, sonst aus
                                       PEEK), ms (0 = nicht warten,
                                       FFFFFFFFh = ewig) -> request, len,
                                       data, prty, pid; FAPI_ERR_AGAIN (leer),
                                       FAPI_ERR_TIMEOUT, FAPI_ERR_INTR     */
#define QUEUE_PEEK          4       /* wie READ, Eintrag bleibt; elem ->
                                       Nummer des gezeigten (fuer den
                                       naechsten PEEK bzw. READ); gibt es
                                       den nicht mehr: FAPI_ERROR          */
#define QUEUE_PURGE         5       /* hq: alle Eintraege weg              */
#define QUEUE_CLOSE         6       /* hq (Besitzer: Schlange weg)         */
#define QUEUE_QUERY         7       /* hq -> Zahl der Eintraege            */
#define QUE_FIFO            0
#define QUE_LIFO            1
#define QUE_PRIORITY        2       /* hoechste prty (0-15) zuerst         */
struct fapi_queue {
    unsigned short hq;              /* Kennung                            */
    unsigned short request;         /* Kennwort des Schreibers            */
    unsigned short len;             /* Laenge der Daten                   */
    unsigned long  data;            /* Fernzeiger                         */
    unsigned char  prty;            /* 0-15                               */
    unsigned char  order;           /* CREATE: QUE_*                      */
    unsigned short pid;             /* READ/PEEK: Schreiber, OPEN: Besitzer */
    unsigned short elem;            /* READ/PEEK                          */
    unsigned long  ms;              /* READ/PEEK: Frist                   */
};
#define FAPI_PRTY           0x6D    /* Prioritaeten (6.5 Stufe 7, wie
                                       DosSetPrty/DosGetPrty): BX = PRTY_SET
                                       oder PRTY_GET, CX = struct
                                       fapi_prty. Klassen: der Scheduler
                                       nimmt immer zuerst die hoechste
                                       Klasse, darin die hoechste Stufe;
                                       wer 3 s nicht drankam, laeuft
                                       einmal (wie MAXWAIT). DOS-Boxen
                                       bleiben normal */
#define PRTY_SET            0       /* scope, cls (0 = gleich), delta, id  */
#define PRTY_GET            1       /* id -> (Klasse << 8) | Stufe         */
#define PRTYS_PROCESS       0
#define PRTYS_PROCESSTREE   1
#define PRTYS_THREAD        2
#define PRTYC_IDLE          1       /* nur wenn sonst niemand will        */
#define PRTYC_REGULAR       2
#define PRTYC_TIMECRITICAL  3
struct fapi_prty {
    unsigned char  scope, cls;
    signed char    delta;           /* Stufe -31..31 dazu, Ergebnis 0..31  */
    unsigned char  rsv;
    unsigned short id;              /* Task/Thread, FFFFh = eigener        */
};
#define FAPI_TIMER          0x6E    /* Zeitgeber (6.5 Stufe 7, wie
                                       DosTimerAsync/DosTimerStart/
                                       DosTimerStop): BX = TIMER_*, CX =
                                       struct fapi_timer. Bei Ablauf wird
                                       die Systemsemaphore freigegeben
                                       (vorher setzen, dann darauf warten).
                                       Aufloesung 10 ms, 16 im System */
#define TIMER_ASYNC         0       /* einmal nach ms -> ht               */
#define TIMER_START         1       /* alle ms -> ht                       */
#define TIMER_STOP          2       /* ht                                  */
struct fapi_timer {
    unsigned long  ms;
    unsigned long  sem;             /* Systemsemaphore (\SEM\...)        */
    unsigned short ht;              /* Kennung                            */
};
#define FAPI_VIOWIN         0x6F    /* Textsitzung im Fenster (6.6, Wirt
                                       CONHOST in der GUI): BX = VW_*, CX =
                                       Sitzung (EXEC_WINDOW), DX = Puffer */
#define VW_INFO             0       /* -> struct fapi_viowin bei DX        */
#define VW_GETBUF           1       /* -> Selektor auf den Textpuffer      */
#define VW_FOCUS            2       /* CX | 8000h: Tasten an die Sitzung,
                                       ohne: an die GUI zurueck; CX =
                                       7FFFh: von jeder Sitzung zurueck    */
#define VW_FULL             3       /* Sitzung ins Vollbild (Alt+Eingabe) */
#define VW_FONT             4       /* 8x16-Zeichensatz der Codepage, 4096
                                       Byte nach DX (CX egal)             */
#define VW_MOUSE            5       /* Maus im Fenster: CX = Sitzung |
                                       (Tasten (MOU_*) | Rasten des Rads << 3)
                                       << 8 (6.8; Rasten -15..15, > 0 nach
                                       unten), DX = Zeile << 8
                                       | Spalte unter dem Zeiger         */
#define VW_LINES            6       /* 6.8/5.8: mehr Zeilen, DX = 43 oder 50;
                                       der Inhalt bleibt. FAPI_ERROR ohne
                                       VGA und wenn es weniger wuerden     */
#define VW_FRONT            7       /* 6.8: Sitzung des Aufrufers nach vorn
                                       (GUI vor einem Start aus CMD); CX,
                                       DX egal                             */
#define VW_OVER             8       /* 6.8: Sitzung des Aufrufers als
                                       Mischbild vor eine DOS-Box (RMAGIC,
                                       docs/REELMAGIC.md): CX = Task der Box
                                       | 8000h an - die Box oder der Rufer
                                       muss vorn sein; sie rechnet hinten
                                       auf ihrem Schatten weiter und behaelt
                                       Tasten, Maus und Ton. Ohne 8000h aus,
                                       die Box kommt wieder nach vorn. Will
                                       die Box an die Karte (Moduswechsel),
                                       kommt sie von selbst nach vorn      */
#define VW_GFX              9       /* 6.8: Grafik einer Box lesen: DX =
                                       struct fapi_viogfx                 */
#define VW_KEY              10      /* 6.9: Taste in die Sitzung legen (Fern-
                                       bedienung, SSHSRV): DX = Zeichen |
                                       Scancode << 8 wie KBDCHARIN, auch ohne
                                       Fokus. VW_BREAK = Strg+C wie an der
                                       Tastatur. FAPI_ERR_AGAIN: voll       */
#define VW_BREAK            0x2E03
#define VW_SNAP             11      /* 6.9: Stand und Text der Sitzung am
                                       Stueck lesen: DX = struct fapi_viosnap */
#define VW_GSTAT            12      /* 6.10: Grafik der Box im Fenster (wie
                                       VW_INFO, CX = Sitzung): DX = struct
                                       fapi_viogst; loescht die Merker. Das
                                       Bild selbst liest VW_GFX            */
#define VWS_FULL            0xFF    /* kind: geht nur im Vollbild          */
#define VW_GMOUSE           13      /* 6.10: wie VW_MOUSE fuer eine Box in
                                       Grafik: DX = struct fapi_viogmou    */
struct fapi_viogst {
    unsigned char  kind;            /* 1 13h, 3 CGA, VWS_FULL, 0 nichts    */
    unsigned char  gen;             /* anders: Register oder Farben neu    */
    unsigned short pages;           /* beschriebene Seiten (4 KB je Bit) ab
                                       VWG_LIN seit dem letzten Aufruf     */
};
struct fapi_viogmou {
    unsigned short x, y;            /* Punkt, 640 x 200 wie INT 33h        */
};
struct fapi_viogfx {
    unsigned short task;            /* Task der Box                       */
    unsigned short len;             /* so viel kopieren (0 = nur Stand)   */
    unsigned long  off;             /* ab hier im Puffer (VWG_*)          */
    unsigned short bufo, bufs;      /* Ziel, Fernzeiger                   */
    unsigned char  gfx;             /* <- 1 = Box hat Rohgrafik           */
    unsigned char  front;           /* <- 1 Box vorn, 2 Mischbild vorn, 0 */
    unsigned char  kind;            /* <- Art des Schattens (0 keiner, 1
                                       13h, 2 Ebenen, 3 CGA, 4 SVGA)      */
    unsigned char  rsv;
    unsigned short mode;            /* <- zuletzt gesetzter BIOS-Modus    */
};
#define VWG_PLANES          0UL       /* vier Ebenen zu 64 KB             */
#define VWG_REGS            0x40000UL /* 61 Register, bei 64 Palette 3*256 */
#define VWG_LIN             0x41000UL /* Art 1 und 3: Sicht der CPU, 64 KB */
#define VWG_SIZE            0x51000UL
#define FAPI_POWER          0x70    /* Energieverwaltung ueber APM (6.6,
                                       POWER.EXE): BX = PWR_*, CX = Puffer,
                                       DX = Groesse */
#define PWR_QUERY           0       /* -> struct fapi_power bei CX         */
#define PWR_STANDBY         1       /* Bereitschaft (APM 5307h CX = 1):
                                       kehrt nach dem Aufwachen zurueck   */
#define PWR_SUSPEND         2       /* Schlaf (5307h CX = 2), ebenso;
                                       FAPI_ERR_DENIED ohne APM/APM=OFF,
                                       FAPI_ERR_NOTREADY BIOS lehnt ab    */
#define PWR_EVENTS          3       /* CX = 1/0: Anforderungen des BIOS
                                       (Taste, Deckel, Zeitgeber im
                                       BIOS-Setup) befolgen/abweisen      */
struct fapi_power {
    unsigned char  ver;             /* APM-Version (12h = 1.2), 0 = keins */
    unsigned char  flags;           /* PWRF_*                             */
    unsigned char  ac;              /* 530Ah BH: 0 Akku, 1 Netz, 2 Reserve,
                                       FFh unbekannt                      */
    unsigned char  bat;             /* BL: 0 hoch, 1 niedrig, 2 kritisch,
                                       3 laedt, FFh unbekannt/keiner      */
    unsigned char  pct;             /* CL: Ladung in %, FFh unbekannt     */
    unsigned char  noresume2;       /* noresume fuer Treiberplatz 16-23   */
    unsigned short bat_min;         /* Restlaufzeit in Minuten, FFFFh
                                       unbekannt                          */
    unsigned short nsusp;           /* Schlafphasen seit dem Start        */
    unsigned short last_s;          /* zuletzt geschlafen (Sekunden)      */
    unsigned short last_ev;         /* letztes Ereignis des BIOS (530Bh)  */
    unsigned short noresume;        /* Treiber ohne Wiederaufnahme (Bit
                                       je Treiberplatz 0-15)              */
};
#define PWRF_CONN           0x01    /* mit dem APM-BIOS verbunden         */
#define PWRF_OFF            0x02    /* APM=OFF in CONFIG.SYS              */
#define PWRF_EVENTS         0x04    /* Anforderungen des BIOS werden befolgt */
#define PWRF_PEND           0x08    /* eine Anforderung wartet            */

/* Treiberaufruf (6.6, wie DosDevIOCtl bei OS/2): BX = struct
   fapi_devioctl im DS -> 0 (len = Ergebnis), FAPI_ERROR (Treiber nicht
   geladen oder kennt die Funktion nicht), FAPI_ERR_NOTREADY (Geraet
   nicht bereit, z. B. Port ohne Gegenstelle). Der Treiber bekommt
   DRV_IOCTL mit fn und dem Puffer und darf nicht warten (Programme
   fragen mit DosSleep wieder). Funktionen je Treiber in dessen Kopf,
   VIOSER.SYS: VSER_* unten. */
#ifdef FAPI32
typedef unsigned       fapi_ptr;        /* 7.x: flache Adresse          */
#else
typedef unsigned short fapi_ptr;        /* Offset im DS des Programms   */
#endif
/* CD-Audio (6.6, Multimedia Stufe 3): BX = Laufwerk (0 = A:, CD), CX =
   CDA_*, DX = struct fapi_cdaudio (Offset im DS) -> 0, FAPI_ERR_DENIED
   (kein CD-Laufwerk / Treiber kann kein Audio), FAPI_ERR_NOTREADY (keine
   CD), FAPI_ERROR. Adressen sind logische Bloecke (LBA, 75 je Sekunde,
   Block 0 = MSF 00:02:00). Die Daten liefert das Laufwerk roh wie MMC:
   TOC (Format 0, LBA): 4 Byte Kopf (Laenge hi/lo, erste, letzte Spur),
   je Spur 8 Byte (0, ADR/Control - Bit 2 = Daten, Spur, 0, LBA hi..lo),
   zuletzt Spur AAh = Ende der CD; STATUS (Unterkanal Q, aktuelle Stelle):
   16 Byte, [1] = Zustand (11h spielt, 12h Pause, 13h fertig, 14h Fehler,
   15h/0 nichts), [5] ADR/Control, [6] Spur, [7] Index, [8..11] LBA
   absolut, [12..15] LBA in der Spur. Der Ton laeuft im Laufwerk und
   kommt ueber das CD-Kabel in die Soundkarte (Mischer: CD). */
#define FAPI_CDAUDIO        0x72
#define CDA_TOC             0       /* -> buf, len (bis 804)              */
#define CDA_PLAY            1       /* a = Start, b = Ende (ausschliesslich) */
#define CDA_PAUSE           2
#define CDA_RESUME          3
#define CDA_STOP            4       /* Laufwerke ohne STOP: Pause         */
#define CDA_STATUS          5       /* -> buf, len 16                     */
#define CDA_CLOSE           6       /* Lade einziehen (Auswerfen: FAPI_EJECT) */
struct fapi_cdaudio {
    unsigned long  a, b;
    unsigned short len;             /* Puffergroesse -> gelieferte Byte   */
    fapi_ptr       buf;             /* Puffer (Offset im DS)              */
};
#define FAPI_DEVIOCTL       0x71
struct fapi_devioctl {
    char           name[13];        /* Treiber, z. B. "VIOSER.SYS"       */
    unsigned char  fn;              /* Funktion des Treibers             */
    unsigned short len;             /* Puffergroesse -> Ergebnis         */
    unsigned short buf;             /* Puffer (Offset im DS)             */
};
/* VIOSER.SYS (virtio-serial): fn = VSER_* | Port << 4 */
#define VSER_FIND           0       /* buf = Name des Ports -> len = Port */
#define VSER_OPEN           1       /* Port oeffnen (Gast verbunden)      */
#define VSER_READ           2       /* bis len Byte lesen -> len (0 = leer) */
#define VSER_WRITE          3       /* len Byte schreiben -> len          */
#define VSER_STATE          4       /* -> len Bit 0: Gegenstelle verbunden */
#define VSER_CLOSE          5
#define VBAL_POLL           0       /* VIOBAL.SYS: Vorgabe des Wirts nachziehen,
                                       Statistik -> len = abgegebene MB
                                       (QEMUGA jede Sekunde) */
#define ECC_QUERY           0       /* ECC.SYS (6.8): buf = struct fapi_ecc,
                                       zaehlt seit dem Laden              */
struct fapi_ecc {                   /* Neues nur hinten                   */
    unsigned short size;            /* gelieferte Byte                    */
    unsigned char  mode;            /* 1 nur erkennen, 2 berichtigen,
                                       3 auch im Speicher berichtigen     */
    unsigned char  banks;           /* Bit n: Bank n hat ECC              */
    unsigned char  last;            /* Bank des letzten Fehlers, FFh = ?  */
    unsigned char  rsv;
    unsigned long  corr, uncorr;    /* berichtigt, nicht berichtigbar     */
    unsigned long  addr;            /* letzter Fehler, auf 4 KB genau,
                                       FFFFFFFFh = unbekannt              */
    unsigned long  age;             /* Sekunden seit dem letzten Fehler   */
    unsigned short bank[8];         /* Fehler je Bank                     */
};
/* Grafik-DDI (6.6, docs/DDI.md): ein Satz Auftraege fuer jede 2D-Einheit
   (MGA.SYS Matrox, W32.SYS Tseng, CIRRUS.SYS Cirrus, kuenftige Karten).
   Programme rufen den Treiber ueber den festen Namen DDI_DISPLAY - der
   Kernel reicht an den Treiber weiter, der sich mit DH_GFXREG als
   Grafiktreiber angemeldet hat; den Dateinamen muss niemand kennen.
   Koordinaten in Punkten des sichtbaren Bildes (Anfang des Bild-
   speichers). Jede Operation wartet, bis die Einheit fertig ist - ausser
   der Aufrufer hat sich mit DDI_SYNC verpflichtet, selbst zu warten.
   FAPI_ERR_NOTREADY: Karte nicht im Grafikmodus der Oberflaeche
   (Sitzung hinten) - dann wie ohne Treiber zeichnen. FAPI_ERROR bei
   einem Auftrag: wie ohne Treiber (die CPU zeichnet selbst).
   Regeln: Nummern und Strukturen aendern nie ihre Bedeutung; Neues
   kommt hinten dazu (Auftragsnummer, Feld am Ende, Faehigkeitsbit),
   DDI_VER_MIN steigt dann. Ein anderes DDI_VER_MAJ hiesse: nicht
   vertraeglich - die Oberflaeche nimmt den Treiber dann nicht. */
#define DDI_DISPLAY         "DISPLAY$"
#define DDI_VER_MAJ         1
#define DDI_VER_MIN         4           /* 1: DDI_ROWS, 2: DDI_SYNC,
                                           3: DDI_LIST, 4: DDI_MAP       */
#define DDI_VERSION         (DDI_VER_MAJ << 8 | DDI_VER_MIN)
#define DDI_INFO            0       /* -> buf: struct ddi_info (len 4: nur
                                       dev/rev wie bis 17.12.2026) -
                                       nach DDI_SETUP gilt caps fuer den
                                       eingestellten Modus               */
#define DDI_SETUP           1       /* buf: struct ddi_setup              */
#define DDI_FILL            2       /* buf: struct ddi_fill               */
#define DDI_COPY            3       /* buf: struct ddi_copy (ueberlappend) */
#define DDI_CURSOR          4       /* buf: struct ddi_cursor - Zeigerform,
                                       FAPI_ERROR = kann nicht (Modus)   */
#define DDI_CURPOS          5       /* buf: struct ddi_curpos - Maus an
                                       x, y; x = -32768: Zeiger aus. Der
                                       Treiber merkt sich beides auch
                                       hinten und stellt es beim
                                       Zurueckholen selbst her (DRV_GFX) */
#define DDI_ROWS           10       /* buf: struct ddi_rows - Zeilen
                                       verdoppeln (ab 1.1)                */
#define DDI_SYNC           11       /* warten, bis die Einheit fertig ist
                                       (ab 1.2, buf unbenutzt). Ab dem
                                       ersten Aufruf nach DDI_SETUP duerfen
                                       FILL, COPY und ROWS vor dem Ende
                                       zurueckkehren; der Aufrufer ruft
                                       DDI_SYNC, bevor er selbst in den
                                       Bildspeicher schreibt oder liest.
                                       Vor einem Sitzungswechsel wartet der
                                       Treiber (DRV_GFX)                   */
#define DDI_LIST           12       /* buf: Auftraege hintereinander, je
                                       struct ddi_lfill oder ddi_lmono mit
                                       Bildpunkten dahinter (ab 1.3).
                                       Meldet der Treiber DDIC_SYNC nicht,
                                       ist bei der Rueckkehr alles
                                       gezeichnet. Falsche Angaben: der
                                       Rest der Liste entfaellt (FAPI_ERROR,
                                       der Aufrufer zeichnet alles neu)   */
#define DDI_MAP            13       /* buf: struct ddi_map - nach DDI_SETUP
                                       (ab 1.4, VORLAEUFIG, 6.9): Register
                                       der Karte fuer den Aufrufer einblenden,
                                       ab dann zeichnet das Modul in Ring 3
                                       (*.GDR, include/gdr.h). Der Treiber
                                       nimmt bis zum naechsten DDI_SETUP
                                       keine anderen Auftraege des Aufrufers
                                       an. Verlaesst die Sitzung den Vorder-
                                       grund, zeigen die Selektoren auf
                                       unbenutzten Speicher (Grenze FFFFh),
                                       bis DDI_MAP wieder gelingt; vorher
                                       FAPI_ERR_NOTREADY                  */
/* vorgesehen, noch kein Treiber (FAPI_ERROR, Faehigkeitsbit fehlt):
   6 Strecken, 7 Musterfuellung 8x8, 8 einfarbige Bitmap aufziehen
   (Text), 9 Linie - Strukturen kommen mit dem ersten Treiber */
#define DDIC_FILL       0x0001      /* DDI_FILL                           */
#define DDIC_COPY       0x0002      /* DDI_COPY                           */
#define DDIC_CURSOR     0x0004      /* Zeiger in Hardware (DDI_CURSOR/POS) */
#define DDIC_XMODE      0x0008      /* eigene Modi (DH_GFXMODE)           */
#define DDIC_STRETCH    0x0010      /* vorgesehen                         */
#define DDIC_PATTERN    0x0020      /* vorgesehen                         */
#define DDIC_MONO       0x0040      /* vorgesehen                         */
#define DDIC_LINE       0x0080      /* DDI_LIST nimmt DDIL_LINE (6.9, vorlaeufig) */
#define DDIC_ROWS       0x0100      /* DDI_ROWS                           */
#define DDIC_SYNC       0x0200      /* DDI_SYNC: arbeitet ohne Warten      */
#define DDIC_LIST       0x0400      /* DDI_LIST                           */
#define DDIC_MAP        0x0800      /* DDI_MAP: es gibt ein Modul fuer Ring 3 */
#define DDIC_ROP        0x1000      /* DDI_LIST: Verknuepfung in fl, DDIL_COPY
                                       (6.9, vorlaeufig)                  */
#define DDIB_8          0x0001      /* Farbtiefen (ddi_info.bpps)         */
#define DDIB_15         0x0002
#define DDIB_16         0x0004
#define DDIB_24         0x0008
#define DDIB_32         0x0010
struct ddi_info {
    unsigned short dev;             /* Chip (PCI-Geraet bzw. eigene Kennung) */
    unsigned short rev;
    unsigned short ver;             /* DDI_VERSION des Treibers           */
    unsigned short size;            /* gelieferte Byte (aeltere: weniger)  */
    unsigned short caps;            /* DDIC_*                             */
    unsigned short bpps;            /* DDIB_*                             */
    unsigned short vendor;          /* PCI-Hersteller, 0 = ISA/unbekannt   */
    char           name[12];        /* Treiber, z. B. "MGA.SYS"           */
};
struct ddi_setup {
    unsigned short w, h;            /* sichtbares Bild                    */
    unsigned short pitch;           /* Byte je Zeile                      */
    unsigned short bpp;             /* 8, 15, 16, 32                      */
    unsigned short mem_kb;          /* Bildspeicher der Karte (VESA); ein
                                       Treiber darf das letzte KB fuer den
                                       Zeiger nehmen (Mystique)          */
};
struct ddi_cursor {
    short          hx, hy;          /* Hotspot                            */
    unsigned char  andm[128];       /* 32 Zeilen zu 4 Byte, links = Bit 7  */
    unsigned char  xorm[128];       /* UND 0: XOR waehlt weiss/schwarz,
                                       UND 1: XOR 1 kehrt um, 0 durchsichtig */
};
struct ddi_curpos {
    short          x, y;
};
struct ddi_fill {
    unsigned short x, y, w, h;
    unsigned long  c;               /* Punktwert                          */
};
struct ddi_copy {
    unsigned short sx, sy, dx, dy, w, h;
};
/* gestreckte Bilder: im Rechteck x, y, w, h bekommt jede Zeile y + i, deren
   Bit i (Byte i / 8, Bit i % 8) gesetzt ist, den Inhalt der Zeile darueber -
   von oben nach unten, also auch mehrfach. Bit 0 ist immer 0. Laenge des
   Puffers: 8 + (h + 7) / 8 */
struct ddi_rows {
    unsigned short x, y, w, h;
    unsigned char  bits[1];
};
/* DDI_LIST: art 1 = Flaeche, fl 0 setzen, 1 XOR; art 2 = einfarbige Bitmap
   aufziehen: h Zeilen zu ganzen Doppelworten, links = Bit 7 des ersten
   Bytes; fl 1: nur gesetzte Bits zeichnen (sonst 0 = bg). Beschnitt
   cx0..cx1-1, cy0..cy1-1, die Bitmap darf darueber hinausragen, muss aber
   ganz auf dem Bild liegen; art 3 = farbige Bitmap in der Farbtiefe des
   Modus: h Zeilen, je auf ein Doppelwort aufgefuellt.
   art 4 (nur mit DDIC_LINE) = schraege Linie, n Punkte ab x, y, alle im Bild;
   fl wie bei Flaechen, dazu DDLF_*. Je Schritt ein Punkt in der
   Hauptrichtung, e += ai; e > 0: auch einer in der Nebenrichtung, e -= ad.
   ad/ai = doppelte Strecke in Haupt-/Nebenrichtung, 0 < ai <= ad <= 32766,
   -ad < e <= 0. So bestimmt der Aufrufer Beschnitt und Gleichstand.
   Mit DDIC_ROP: fl Bit 4-7 = Verknuepfung von Farbe bzw. Bild S mit dem
   alten Punkt D (DDL_ROP), Ergebnis = Bit (S << 1 | D) der Zahl, wie die
   unteren vier Bit einer Windows-Rasteroperation: 8 UND, Eh ODER, 6 XOR,
   2 nicht S UND D ...; 0 = wie bisher (setzen bzw. fl Bit 0). Durchsichtige
   Punkte bleiben auch dann stehen. Und art 5 = Kopie im Bild, der Reihe
   nach mit den anderen, Quelle und Ziel duerfen sich ueberlappen */
#define DDIL_FILL       1
#define DDIL_MONO       2
#define DDIL_COLOR      3
#define DDIL_LINE       4
#define DDIL_COPY       5
#define DDL_ROP(r)      ((r) << 4)
#define DDLF_YMAJ       2           /* Hauptrichtung y                    */
#define DDLF_LEFT       4
#define DDLF_UP         8
struct ddi_lfill {
    unsigned char  art, fl;
    unsigned short x, y, w, h;
    unsigned long  c;
};
struct ddi_lmono {
    unsigned char  art, fl;
    unsigned short x, y, w, h;
    unsigned short cx0, cy0, cx1, cy1;
    unsigned long  fg, bg;
    /* unsigned long bits[h][(w + 31) / 32] */
};
struct ddi_lcolor {
    unsigned char  art, fl;
    unsigned short x, y, w, h;
    unsigned short res;
    /* unsigned long pix[h][(w * Byte je Punkt + 3) / 4] */
};
struct ddi_lline {
    unsigned char  art, fl;
    unsigned short x, y, n;
    short          e;
    unsigned short ai, ad;
    unsigned long  c;
};
struct ddi_lcopy {
    unsigned char  art, fl;
    unsigned short sx, sy, dx, dy, w, h;
};
/* DDI_MAP: der Treiber fuellt alles, das Modul bekommt es weitergereicht */
struct ddi_map {
    unsigned short size;            /* gelieferte Byte                    */
    unsigned short dev, rev;        /* wie ddi_info                       */
    unsigned short regs;            /* Selektor der Register (LDT)        */
    unsigned short regs_max;        /* seine Grenze, solange die Register
                                       dahinter liegen                    */
    unsigned short curs;            /* Selektor des Zeigerbilds im Bild-
                                       speicher, 0 = hat die Karte selbst  */
    unsigned short curs_off;
    unsigned long  curs_at;         /* seine Stelle im Bildspeicher       */
    unsigned short curs_ok;         /* 1 = Zeiger in Hardware moeglich,
                                       2 = ihn fuehrt weiter der Treiber:
                                       DDI_CURSOR/DDI_CURPOS an DISPLAY$,
                                       curs ist dann das zweite Fenster des
                                       Moduls (Bilddaten)                 */
    char           module[13];      /* Datei in \DOS\SYSTEM, "MGA.GDR"    */
    char           res;
};
/* alte Namen (bis 17.12.2026), gleiche Nummern und Strukturen */
#define MGA_INFO            DDI_INFO
#define MGA_SETUP           DDI_SETUP
#define MGA_FILL            DDI_FILL
#define MGA_COPY            DDI_COPY
#define MGA_CURSOR          DDI_CURSOR
#define MGA_CURPOS          DDI_CURPOS
#define mga_setup           ddi_setup
#define mga_cursor          ddi_cursor
#define mga_curpos          ddi_curpos
#define mga_fill            ddi_fill
#define mga_copy            ddi_copy
struct fapi_viowin {
    unsigned char  rows, cols;      /* Zeilen des Puffers, 80             */
    unsigned char  row, col;        /* Cursor                             */
    unsigned char  hidecur;         /* Cursor aus                         */
    unsigned char  gfx;             /* Grafikmodus (dann nur im Vollbild)  */
    unsigned char  focus;           /* Tasten gehen an die Sitzung        */
    unsigned char  full;            /* Sitzung steht im Vollbild vorn     */
    unsigned short task;            /* erster Task der Sitzung (Beenden)  */
    char           title[13];
};
struct fapi_viosnap {               /* VW_SNAP (6.9)                      */
    unsigned char  rows, cols;      /* wie fapi_viowin                    */
    unsigned char  row, col;
    unsigned char  hidecur, gfx;
    unsigned short scrolled;        /* so viele Zeilen rollten oben hinaus,
                                       seit zuletzt gefragt wurde. Mit
                                       EXEC_REMOTE wartet die Ausgabe von
                                       FAPI-Programmen, bis der Wirt sie
                                       gesehen hat                        */
    unsigned short bufo, bufs;      /* Ziel, Fernzeiger: rows * cols Worte */
};
struct fapi_thread {
    unsigned short ip, cs;          /* Einsprung; cs 0 = CS des Aufrufers */
    unsigned short sp, ss;          /* Stapel (Ruecksprung auf ihm endet
                                       den Thread nicht - THREAD_EXIT
                                       rufen); ss 0 = ds                 */
    unsigned short ds;              /* DS = ES beim Start, 0 = DS des
                                       Aufrufers */
};
struct fapi_lock {
    unsigned long  ofs, len;
    unsigned short flags;           /* LOCK_*                            */
};
#define LOCK_UNLOCK         1       /* Bereich freigeben (genau so gesperrt) */
#define LOCK_SHARED         2       /* andere duerfen lesen               */
#define UFS_DATA            16384u  /* Daten je Auftrag hoechstens        */
#define UFSOP_QUIT          0
#define UFSOP_OPEN          1       /* path, mask -> h, size, attr; ab 4 GB
                                       size FFFFFFFFh, pos/n = Groesse unten
                                       und oben (6.10); mask
                                       Bits 0-1 Zugriff (0 lesen, 2 lesen+
                                       schreiben), Bits 4-6 OPEN_DENY*,
                                       Bit 7 alte Art (Zugriff/Freigabe
                                       wie bisher: RW versuchen, alles
                                       teilen) - auch UFSOP_CREATE       */
/* Seit 7.x duerfen OPEN, STAT, CLOSE und SETINFO dazu size, attr, date, time
   und pos (eine Zahl, die sich mit dem Inhalt aendert) nennen, SPACE in h die
   Groesse in KB; die 6.10 liest bei OPEN pos und
   n als Groesse ab 4 GB (siehe oben), sonst nichts davon. Nur 7.x fragt so: CREATE nur, wenn
   es die Datei nicht gibt (sonst IFS_EXIST), MOVE mit mask 1 = Ziel ersetzen,
   SETINFO mit h = zum Schreiben offenes Handle oder 0; status -8 =
   Verbindung weg. */
#define UFSOP_READ          2       /* h, pos, n = Stelle / 4 GB, len -> Daten */
#define UFSOP_READDIR       3       /* path (Verzeichnis), n -> Daten =
                                       struct ifs_dirent                 */
#define UFSOP_STAT          4       /* path -> attr (status -1: fehlt)   */
#define UFSOP_CREATE        5       /* path, path2 = Originalname -> h   */
#define UFSOP_WRITE         6       /* h, pos, len, Daten -> len         */
#define UFSOP_CLOSE         7       /* h, mask: 1 attr, 2 date/time      */
#define UFSOP_REMOVE        8
#define UFSOP_MKDIR         9       /* path, path2 = Originalname        */
#define UFSOP_RMDIR         10
#define UFSOP_MOVE          11      /* path -> path2 (Ziel; Originalname
                                       des letzten Teils in path2 hinter
                                       der Null)                         */
#define UFSOP_SPACE         12      /* -> pos = freie Bytes (gekappt),
                                       size = freie KB (0: aus pos)     */
#define UFSOP_SETINFO       13      /* path, mask, attr, date, time      */
#define UFSOP_LABEL         14      /* -> Daten = Bezeichnung (11)       */
#define UFSOP_NAMEPATH      15      /* path, shortn -> Daten = Pfad      */
#define UFSOP_TRUNC         16      /* h, size                           */
#define UFSOP_LOCK          17      /* h, pos = Stelle, size = Laenge,
                                       mask = LOCK_* (FAPI_FILELOCK)     */
#define UFSOP_IDLE          18      /* nur UFS_GETT: Frist um, nichts kam
                                       (keine Antwort mit UFS_PUT)       */
#define UFSOP_SYNC          19      /* h: alles Angenommene schreiben, erster
                                       Fehler -> status. Kommt nur an Dienste,
                                       die schon UFS_LAZY gemeldet haben */
#define UFS_LAZY            0x4000  /* Antwort auf UFSOP_WRITE in mask: nur
                                       angenommen, noch nicht geschrieben.
                                       Jeder andere Auftrag ausser WRITE
                                       schreibt vorher alles             */
#define UFSI_SIGN           1       /* Antwort in shortn: Bit 4-15 SMB-Dialekt
                                       (0x311 << 4), dazu signiert        */
#define UFSI_GMAC           2       /* ... mit AES-GMAC statt CMAC        */
#define UFSI_ENCR           4       /* verschluesselt                     */
#define UFSI_RECON          8       /* seit der letzten Antwort neu verbunden */
#define UFS_LOST            0x8000  /* Antwort auf UFSOP_CLOSE in mask:
                                       Angenommenes ging verloren        */
struct fapi_ufsreg {
    unsigned short drive;           /* 2 = C:                            */
    unsigned short task;            /* UFS_INFO: Dienst                  */
    char           name[80];        /* z. B. \\server\freigabe        */
};
struct fapi_ufsreq {
    unsigned short op, seq;
    short          status;          /* Antwort: 0 oder IFS_* (negativ)   */
    unsigned short len;             /* Daten                             */
    unsigned long  h, pos, size;
    unsigned short n, attr, date, time, mask, shortn;   /* shortn in der
                                       Antwort: UFSI_* (6.10, 0 = unbekannt) */
    char           path[261];
    char           path2[261];
};
#define FAPI_ERR_NONET      0xFFF7  /* kein Netz (TCPIP.SYS oder Karte fehlt) */
#define FAPI_ERR_TIMEOUT    0xFFF6  /* Frist abgelaufen (keine Antwort)  */
#define NET_IFINFO          1       /* struct fapi_netif, ifc vorgeben ->
                                       0, FAPI_ERROR hinter der letzten */
#define NET_PING            2       /* struct fapi_ping: ICMP-Echo, wartet
                                       bis Antwort/Fehler/Frist -> 0,
                                       FAPI_ERR_TIMEOUT, FAPI_ERROR      */
#define NET_DHCP            3       /* struct fapi_netcmd: arg 0 erneuern,
                                       1 freigeben -> 0                  */
/* Adressen immer 16 Byte: IPv4 als ::ffff:a.b.c.d (RFC 4291) */
#define AF_INET             2
#define AF_INET6            10
struct fapi_netaddr {
    unsigned char  a[16];
    unsigned char  plen;            /* Praefixlaenge (IPv4: 96 + Maske) */
    unsigned char  kind;            /* NA_*                             */
};
#define NA_STATIC           1
#define NA_DHCP             2
#define NA_LINK             3       /* IPv6 link-lokal                  */
#define NA_SLAAC            4
#define NET_MAXADDR         4
struct fapi_netif {
    unsigned short ifc;             /* Eingabe: Karte 0..               */
    char           name[12];        /* Treiber, z. B. "RTL8139"         */
    unsigned char  mac[6];
    unsigned short mtu, irq, io;
    unsigned short link;            /* Bit 0 Verbindung, Bit 1 voll-
                                       duplex, Bits 8-15 Mbit/10        */
    unsigned short naddr;
    struct fapi_netaddr addr[NET_MAXADDR];
    unsigned char  gw4[16], gw6[16];
    unsigned char  dns[2][16];
    unsigned char  dhcp[16];        /* DHCP-Server, 0 = fest            */
    unsigned long  lease;           /* Restzeit in Sekunden             */
    unsigned long  rx_ok, tx_ok, rx_err, tx_err, rx_drop;
    char           host[32], domain[32];
};
struct fapi_ping {
    unsigned char  addr[16];        /* Ziel                             */
    unsigned short len;             /* Nutzdaten (0..1472)              */
    unsigned short timeout;         /* ms                               */
    unsigned short seq;
    unsigned short ttl_out;         /* 0 = Vorgabe 64                   */
    /* Rueckgabe */
    unsigned short rtt;             /* ms                               */
    unsigned char  ttl;
    unsigned char  type;            /* 0 Antwort, sonst ICMP-Typ (3 =
                                       unerreichbar, 11 = TTL)         */
    unsigned char  code;
    unsigned char  rsv;
    unsigned char  from[16];
};
struct fapi_netcmd {
    unsigned short ifc;
    unsigned short arg;
};
#define NET_FAM_SRV         33      /* fapi_resolve.family: SRV-Satz    */
#define NET_RESOLVE         4       /* struct fapi_resolve: Name -> Adressen
                                       (DNS, Zahlenadressen direkt) -> 0,
                                       FAPI_ERROR (unbekannt), TIMEOUT    */
#define NET_FWCTL           5       /* struct fapi_fwctl: Firewall
                                       (FIREWALL.EXE) -> 0 / Regelnummer  */
#define NET_SOCKLIST        6       /* struct fapi_sockinfo, idx vorgeben
                                       (NETSTAT) -> 0, FAPI_ERROR dahinter */
#define NET_HOSTNAME        7       /* struct fapi_hostname: Rechnername
                                       setzen (A-Z, 0-9, -, bis 31 Zeichen),
                                       gebundenes DHCP erneuert gleich   */
struct fapi_hostname {
    char           name[32];
};
/* Firewall: je Richtung gilt die erste passende Regel (ALLOW/DENY), sonst
   eingehend gesperrt (ausser Antworten), ausgehend die Vorgabe (FW_OPOL,
   ab Werk frei). Regel: Programm ("*" = jedes), Protokoll, Ports (ein-
   gehend eigener, ausgehend Zielport), Netz (eingehend Herkunft, ausgehend
   Ziel; Praefix, FWR_LOCAL = eigenes Netz der Karte). */
#define FW_GET              0       /* Zustand, Zaehler; idx < nrules: Regel */
#define FW_SET              1       /* on = 0 aus, 1 an                     */
#define FW_ADD              2       /* r -> AX = Nummer                     */
#define FW_DEL              3       /* idx                                  */
#define FW_CLEAR            4       /* alle Regeln weg                      */
#define FW_LOG              5       /* on = Abgewiesenes ins DMESG          */
#define FW_OPOL             6       /* on = ausgehend ohne Regel sperren    */
#define FWP_ANY             0
#define FWP_ICMP            1
#define FWP_TCP             6
#define FWP_UDP             17
#define FWR_LOCAL           0x01    /* Netz: eigenes Netz der Karte         */
#define FWR_DENY            0x02    /* sperren statt erlauben               */
#define FWR_OUT             0x04    /* ausgehend (Ziel statt Herkunft)      */
#define FWR_GPO             0x08    /* aus der Gruppenrichtlinie (FIREWALL; TCPIP.SYS merkt es nur) */
struct fapi_fwrule {
    char           prog[13];        /* "NC.EXE", "*" = jedes Programm   */
    unsigned char  proto;           /* FWP_*                            */
    unsigned short lo, hi;          /* Ports (ICMP: ohne Bedeutung)     */
    unsigned char  net[16];         /* Herkunft (IPv4 als ::ffff:..)    */
    unsigned char  plen;            /* Praefix (IPv4: 96 + n), 0 = alle */
    unsigned char  flags;           /* FWR_*                            */
    unsigned long  hits;            /* Treffer                          */
};
struct fapi_fwctl {
    unsigned char  op, on;          /* FW_*; Rueckgabe on = Zustand     */
    unsigned short idx;
    unsigned char  log, opol;       /* opol: Vorgabe ausgehend (FW_OPOL) */
    unsigned long  drop, pass;      /* abgewiesen / per Regel erlaubt   */
    unsigned short nrules, maxrules;
    struct fapi_fwrule r;
};
struct fapi_sockinfo {
    unsigned short idx;             /* Eingabe: Platz 0..               */
    unsigned char  type;            /* 0 frei, SOCK_STREAM, SOCK_DGRAM  */
    unsigned char  state;           /* TCP: TS_* (0 geschlossen, 1 lauscht,
                                       2 SYN gesendet, 3 SYN empfangen,
                                       4 verbunden, 5/6 FIN_WAIT1/2,
                                       7 CLOSE_WAIT, 8 CLOSING, 9 LAST_ACK,
                                       10 TIME_WAIT)                   */
    unsigned char  family, task;
    unsigned short lport, rport;    /* Hostbytefolge                    */
    unsigned char  laddr[16], raddr[16];
    char           prog[13];
    unsigned char  rsv;
    unsigned short rq, sq;          /* Bytes im Empfangs-/Sendepuffer   */
};
/* Sockets (wie BSD). Sie sind Handles: DosRead/DosWrite/DosClose gehen,
   beim Programmende schliesst der Kernel sie. SOCKET/ACCEPT -> Handle. */
#define NET_NEIGH           8       /* struct fapi_neigh, idx vorgeben ->
                                       Eintrag des Nachbar-Caches (ARP und
                                       IPv6-ND), state 0 = Platz frei;
                                       FAPI_ERROR hinter dem letzten (ARP) */
struct fapi_neigh {
    unsigned short idx;
    unsigned char  ip[16];          /* IPv4 als ::ffff:a.b.c.d          */
    unsigned char  mac[6];
    unsigned char  ifc;             /* Karte                            */
    unsigned char  state;           /* 0 frei, 1 wird gefragt, 2 bekannt */
    unsigned short age;             /* Sekunden seit dem Eintrag        */
};
/* Zaehler des Stapels seit dem Laden (6.10, PROCFS NET\\SNMP). Namen und
   Reihenfolge wie bei Linux /proc/net/snmp und netstat (RFC 2011-2013) */
#define NET_STATS           9       /* struct fapi_netstat: size vorgeben ->
                                       0; kuerzere Strukturen gehen        */
#define NST_IP              0       /* NST_IP6 ebenso ab 10               */
#define NST_IN              0       /* + NST_IP bzw. NST_IP6: empfangen   */
#define NST_HDRERR          1       /* Kopf falsch                        */
#define NST_ADDRERR         2       /* nicht an uns                       */
#define NST_NOPROTO         3       /* Protokoll unbekannt                */
#define NST_DELIVER         4       /* ausgeliefert                       */
#define NST_OUT             5       /* gesendet                           */
#define NST_NOROUTE         6       /* kein Weg                           */
#define NST_RASMREQ         7       /* Bruchstuecke                       */
#define NST_RASMOK          8       /* zusammengesetzt                    */
#define NST_RASMFAIL        9       /* unvollstaendig aufgegeben          */
#define NST_IP6             10
#define NST_ICMP            20      /* NST_ICMP6 ebenso ab 29             */
#define NST_ICIN            0       /* + NST_ICMP bzw. NST_ICMP6          */
#define NST_ICINERR         1
#define NST_ICINDEST        2       /* Ziel unerreichbar                  */
#define NST_ICINTIME        3       /* Zeit abgelaufen                    */
#define NST_ICINECHO        4
#define NST_ICINREP         5
#define NST_ICOUT           6
#define NST_ICOUTECHO       7
#define NST_ICOUTREP        8
#define NST_ICMP6           29
#define NST_TCPACTIVE       38      /* Verbindungen aufgebaut (connect)   */
#define NST_TCPPASSIVE      39      /* angenommen (SYN an einen Lauscher) */
#define NST_TCPFAIL         40      /* Aufbau gescheitert                 */
#define NST_TCPRESET        41      /* bestehende abgebrochen             */
#define NST_TCPIN           42      /* Segmente empfangen                 */
#define NST_TCPOUT          43      /* gesendet, ohne Wiederholungen      */
#define NST_TCPRETRANS      44      /* wiederholt                         */
#define NST_TCPINERR        45      /* Pruefsumme oder Kopf falsch        */
#define NST_TCPOUTRST       46
#define NST_UDPIN           47
#define NST_UDPNOPORT       48
#define NST_UDPINERR        49
#define NST_UDPOUT          50
#define NST_UDPFULL         51      /* Puffer des Sockets voll            */
#define NST_TCPTIMEOUT      52      /* Wiederholung nach Ablauf der Frist */
#define NST_TCPFASTRET      53      /* nach drei doppelten ACKs           */
#define NST_TCPOOO          54      /* hinter einer Luecke aufgehoben     */
#define NST_TCPDUP          55      /* schon Gesehenes noch einmal        */
#define NST_TCPDELACK       56      /* verzoegerte ACKs (Frist um)        */
#define NST_TCPPROBE        57      /* Fensterproben                      */
#define NST_TCPSYNDROP      58      /* halboffene geopfert                */
#define NST_FWDROP          59      /* Firewall und Rest ohne Empfaenger  */
#define NST_RXDROP          60      /* Rahmenring voll                    */
#define NST_N               61
struct fapi_netstat {
    unsigned short size;            /* Eingabe: sizeof                    */
    unsigned short n;               /* Ausgabe: gefuellte Zaehler         */
    unsigned long  v[NST_N];
};
/* Inneres einer TCP-Verbindung (6.10, wie TCP_INFO bei Linux) */
#define NET_TCPINFO         10      /* struct fapi_tcpinfo, idx wie bei
                                       NET_SOCKLIST -> 0 (state 0: kein TCP),
                                       FAPI_ERROR dahinter                */
struct fapi_tcpinfo {
    unsigned short idx;             /* Eingabe                            */
    unsigned char  state;           /* TS_*                               */
    unsigned char  retries;         /* vergebliche Wiederholungen zurzeit */
    unsigned char  rws, sws;        /* Fensterskalierung: wir, Gegenseite */
    unsigned char  dupacks, ackp;   /* ackp != 0: ACK steht aus           */
    unsigned short mss;
    unsigned short rtt, rttvar, rto;/* ms                                 */
    unsigned short timer;           /* ms bis zur Wiederholung, 0 = keine */
    unsigned short rsv;
    unsigned long  rwnd, swnd;      /* Fenster: unseres, der Gegenseite   */
    unsigned long  cwnd, ssthresh;  /* Byte                               */
    unsigned long  rbuf, sbuf;      /* Groesse der Puffer                 */
    unsigned long  rq, sq;          /* Byte darin                         */
    unsigned long  unacked;         /* unterwegs                          */
    unsigned long  rx, tx;          /* Byte empfangen, bestaetigt (32 Bit) */
    unsigned long  retrans;         /* wiederholte Segmente               */
};
#define NET_SOCKET          0x10    /* struct fapi_socket -> Handle         */
#define NET_BIND            0x11    /* struct fapi_sockio: h, addr          */
#define NET_CONNECT         0x12    /* h, addr, timeout                     */
#define NET_LISTEN          0x13    /* h, len = Warteschlange               */
#define NET_ACCEPT          0x14    /* h, timeout -> neues Handle, addr     */
#define NET_SEND            0x15    /* h, buf, len, flags -> Bytes          */
#define NET_RECV            0x16    /* h, buf, len, flags, timeout -> Bytes
                                       (0 = Gegenseite hat geschlossen)     */
#define NET_SENDTO          0x17    /* wie SEND, Ziel in addr               */
#define NET_RECVFROM        0x18    /* wie RECV, Absender nach addr         */
#define NET_SHUTDOWN        0x19    /* h, len = 0 lesen/1 schreiben/2 beides */
#define NET_GETNAME         0x1A    /* h -> addr (eigene)                   */
#define NET_GETPEER         0x1B    /* h -> addr (Gegenseite)               */
#define NET_SETOPT          0x1C    /* h, len = SO_*, flags = Wert          */
#define NET_GETOPT          0x1D    /* h, len = SO_* -> AX = Wert           */
#define NET_SELECT          0x1E    /* struct fapi_select: auf mehrere
                                       Sockets warten -> Zahl der bereiten,
                                       0 = Frist abgelaufen                */
#define NSEL_MAX            8
#define SEL_READ            0x01    /* Daten, Ende der Gegenseite, ACCEPT  */
#define SEL_WRITE           0x02    /* Platz im Sendepuffer / verbunden    */
#define SEL_ERR             0x04    /* Fehler, abgebrochen (immer gemeldet) */
struct fapi_select {
    unsigned short n;               /* Eintraege (1..NSEL_MAX)          */
    unsigned short timeout;         /* ms; 0 = nur nachsehen, FFFFh = ewig */
    struct {
        unsigned short h;           /* Handle                           */
        unsigned char  want;        /* SEL_READ | SEL_WRITE             */
        unsigned char  ready;       /* Rueckgabe                        */
    } e[NSEL_MAX];
};
#define FAPI_ERR_AGAIN      0xFFF5  /* nicht blockierend: noch nichts da   */
#define FAPI_ERR_RESET      0xFFF4  /* Verbindung abgelehnt/abgebrochen    */
#define SOCK_STREAM         1       /* TCP                                  */
#define SOCK_DGRAM          2       /* UDP                                  */
#define SO_NONBLOCK         1       /* Wert 1 = nicht blockierend           */
#define SO_RCVTIMEO         2       /* Vorgabefrist in ms (0 = ewig)        */
#define SO_BROADCAST        3       /* UDP an 255.255.255.255 erlaubt       */
#define SO_V6ONLY           4       /* AF_INET6 nimmt kein IPv4             */
/* Mitschnitt (6.9, TCPDUMP) wie der Paketsocket von Linux: NET_SOCKET mit
   AF_PACKET und SOCK_RAW, einer zur Zeit (sonst FAPI_ERR_INUSE). NET_RECV
   liefert so viele ganze Saetze (struct fapi_pkt + caplen Byte, auf gerade
   Laenge aufgefuellt), wie in den Puffer passen; er muss den laengsten
   fassen (SO_SNAPLEN + 16). Gesendet wird darueber nicht. */
#define AF_PACKET           17
#define SOCK_RAW            3
#define SO_PROMISC          0x20    /* 1 = alle Karten nehmen auch Rahmen an,
                                       die an andere Rechner gehen          */
#define SO_SNAPLEN          0x21    /* so viele Byte je Rahmen (14..1514)   */
#define SO_PKTDROP          0x22    /* nur NET_GETOPT: verlorene Rahmen     */
struct fapi_pkt {
    unsigned short len, caplen;     /* Laenge im Netz, davon hier           */
    unsigned long  ticks;           /* Takt (100 Hz) seit dem Start         */
    unsigned char  ifc;             /* Karte wie bei NET_IFINFO, ohne
                                       Bedeutung bei CAP_LO                 */
    unsigned char  dir;             /* CAP_*                                */
    unsigned short rsv;
};
#define CAP_IN              0
#define CAP_OUT             1
#define CAP_LO              2       /* Schleife: ohne Ethernet-Adressen     */
#define MSG_PEEK            0x02
/* Adresse wie BSD/RFC 3493: sockaddr_in (16 Byte) ist der Anfang von
   sockaddr_in6 (28 Byte); Port in Netzbytefolge (htons) */
struct fapi_sockaddr {
    unsigned char  len, family;     /* family AF_INET / AF_INET6        */
    unsigned short port;            /* Netzbytefolge                    */
    unsigned char  a4[4];           /* AF_INET: Adresse; AF_INET6: flowinfo */
    unsigned char  a6[16];          /* AF_INET6: Adresse                */
    unsigned long  scope;
};
struct fapi_socket {
    unsigned short family, type, proto;
};
struct fapi_sockio {
    unsigned short h;
    fapi_ptr       buf;             /* Puffer im DS des Programms       */
    unsigned short len;
    unsigned short flags;
    unsigned short timeout;         /* ms, 0 = Vorgabe des Sockets      */
    struct fapi_sockaddr addr;
};
struct fapi_resolve {
    char           name[128];
    unsigned short family;          /* 0 = beliebig, AF_INET, AF_INET6,
                                       NET_FAM_SRV: name = _dienst._proto.
                                       domaene, Adressen der Ziele nach
                                       Prioritaet (RFC 2782, 6.3)       */
    unsigned short count;           /* Rueckgabe: Adressen              */
    unsigned long  ttl;             /* Rueckgabe: Sekunden              */
    unsigned char  addr[4][16];
};
#define LOOP_ATTACH         0       /* CX = Pfad der Datei (ISO, IMG/IMA,
                                       feste VHD), DX = Laufwerk 2..25 oder 0
                                       = naechster freier, | LOOP_RO nur
                                       lesend -> erstes Laufwerk,
                                       FAPI_ERROR (fehlt, Verzeichnis),
                                       FAPI_ERR_INUSE (zum Schreiben offen),
                                       FAPI_ERR_EXIST (Buchstabe belegt),
                                       FAPI_ERR_FULL (kein Platz frei),
                                       FAPI_ERR_FRAG (zu stark zerstueckelt),
                                       FAPI_ERR_DENIED (Traeger weder FAT noch
                                       CD, dynamische VHD), FAPI_ERR_NOTREADY
                                       (kein Dateisystem im Abbild) */
#define LOOP_RO             0x100   /* ATTACH: nur lesend einhaengen    */
#define LOOP_DETACH         1       /* CX = Laufwerk -> 0, FAPI_ERROR (kein
                                       Loop-Laufwerk), FAPI_ERR_INUSE (offen,
                                       aktuell, SUBST/JOIN) */
#define LOOP_INFO           2       /* CX = Platz 0..3, DX = struct
                                       fapi_loopinfo -> 0 (drives 0 = Platz
                                       frei), FAPI_ERROR hinter dem letzten */
#define LOOP_BOOTLATE       3       /* Auslagerungsdatei und LOOP= nach-
                                       holen, die der Kernel wegen einer
                                       Pruefung beim Start ausgelassen hat
                                       (CMD /P nach AUTOCHECK) -> 0,
                                       FAPI_ERROR (nichts ausgelassen) */
#define FAPI_ERR_FRAG       0xFFF8  /* LOOP: Datei zu stark zerstueckelt  */
struct fapi_loopinfo {
    unsigned long  drives;          /* Bit n = Laufwerk 'A' + n         */
    unsigned long  blocks;          /* Bloecke des Loop-Geraets         */
    unsigned       bsize;           /* 512 oder 2048 (ISO)              */
    unsigned       extents;         /* Plattenbereiche der Datei        */
    unsigned char  cdrive;          /* Laufwerk der Datei               */
    unsigned char  kind;            /* LOOPK_*                          */
    char           path[261];       /* kanonisch, ohne Laufwerk         */
};
#define LOOPK_ISO           1
#define LOOPK_IMG           2       /* Diskette/Partition ohne Tabelle  */
#define LOOPK_DISK          3       /* Platte mit Partitionstabelle     */
#define LOOPK_VHD           4       /* feste VHD                        */
#define LOOPK_DBL           5       /* DoubleSpace/DriveSpace 6.x (CVF) */
#define LOOPK_RO            0x80    /* in kind: nur lesend              */
#define PROC_INFO           0       /* -> 0, FAPI_ERROR hinter dem letzten Platz */
#define PROC_KILL           1       /* Task beenden (wie Strg+C, aber ohne
                                       Rueckfrage an das Programm) -> 0,
                                       FAPI_ERR_DENIED (eigener Task, ein
                                       Aufrufer davon, Shell der ersten Sitzung),
                                       FAPI_ERROR (Platz frei) */
struct fapi_proc {
    unsigned char  state;           /* 0 frei, 1 laeuft, 2 wartet auf Kind,
                                       3 im Treiber                     */
    unsigned char  kind;            /* 0 FAPI-Programm, 1 DOS-Box, 2 geparkte
                                       DOS-Box (wartet auf das naechste DOS-
                                       Programm ihres Besitzers), 3 Thread */
    unsigned char  session;         /* Sitzung (0 = erste)              */
    unsigned char  parent;          /* Aufrufer, FFh = keiner           */
    unsigned char  flags;           /* PROC_SELF, PROC_PROT             */
    unsigned char  rsv;
    unsigned short kb;              /* Programmabbild (Code + Daten) in KB,
                                       DOS-Box: ihr Speicher (6.9)      */
    char           name[13];
    char           args[41];        /* Anfang der Befehlszeile          */
};
/* PROC_INFO2 (2, 6.3 PS/TOP): wie PROC_INFO, dahinter Rechenzeit */
struct fapi_proc2 {
    struct fapi_proc p;
    unsigned long  cpu;             /* Rechenzeit in Takten (100 je s)  */
    unsigned long  age;             /* Laufzeit seit dem Start in Takten */
    unsigned long  now;             /* Takte seit dem Systemstart       */
};
#define PROC_INFO2          2
/* PROC_INFO3 (3, 6.5/5.6 MEM /C): wie PROC_INFO2, dahinter der Speicher
   des Programms (nur die vorhandenen Segmente seiner LDT) */
struct fapi_proc3 {
    struct fapi_proc2 p2;
    unsigned long  code_kb;         /* Code (bei geteiltem Code: ganz)  */
    unsigned long  data_kb;         /* Daten und Stapel                 */
    unsigned long  alloc_kb;        /* DosAllocSeg; DOS-Box: ihre Seiten im
                                       Speicher (6.9)                   */
    unsigned short nseg;            /* Segmente in der LDT              */
    unsigned char  shared;          /* Code mit n anderen Tasks geteilt */
    unsigned char  rsv;
};
#define PROC_INFO3          3
/* 4 und 5 belegt: PROC_MEMMAP/PROC_MEMNAME auf 5.x (MEM /D) - hier
   FAPI_ERROR, nicht anders vergeben */
/* PROC_FILES (6, 6.8 LSOF): offene Handles und aktuelle Verzeichnisse
   aufzaehlen. CX = Prozess oder OFL_ALL, DX = struct fapi_ofile; next vor
   dem ersten Aufruf 0, danach stehen lassen -> 0, FAPI_ERROR = keiner mehr */
#define PROC_FILES          6
#define OFL_ALL             0xFFFF  /* alle Prozesse, zuletzt der Kernel */
#define OFL_KERNEL          0xFF    /* pid: gehoert dem Kernel (Auslagerungs-
                                       datei, Loop-Abbild)              */
struct fapi_ofile {
    unsigned short next;            /* Stelle der Aufzaehlung           */
    unsigned char  pid;             /* Prozess (Platz ab 0), OFL_KERNEL */
    unsigned char  kind;            /* OFK_*                            */
    unsigned short fd;              /* Handle oder OFD_*                */
    unsigned char  flags;           /* OFF_*                            */
    unsigned char  drive;           /* DIR, FILE, DRIVE: Laufwerk (0 = A:, ab
                                       26 per MOUNT= eingehaengt, DosQJoin)
                                       bzw. Platte (OFF_DISK); LPT, COM:
                                       Anschluss ab 0                   */
    unsigned char  refs;            /* Verweise auf denselben Eintrag   */
    unsigned char  rsv;             /* FILE, id > 0: Stelle / 4 GB      */
    unsigned short id;              /* PIPE*: Nummer, SOCK: Platz fuer
                                       NET_SOCKLIST, NPIPE: Platz, FILE:
                                       Groesse / 4 GB (6.10), size ist
                                       dann FFFFFFFFh                   */
    unsigned long  pos, size;       /* FILE: Stelle und Groesse         */
    char           path[261];       /* DIR, FILE: "\\DOS\\X", ohne Laufwerk;
                                       FILE hinter SUBST und JOIN;
                                       NPIPE: "\\PIPE\\NAME"          */
};
#define OFK_FILE            0
#define OFK_PIPER           1       /* Leseende einer Pipe              */
#define OFK_PIPEW           2       /* Schreibende                      */
#define OFK_CON             3
#define OFK_DRIVE           5       /* Laufwerk oder Platte als Ganzes  */
#define OFK_LPT             6
#define OFK_NUL             7
#define OFK_COM             8
#define OFK_SOCK            9
#define OFK_NPIPE           10      /* benannte Pipe                    */
#define OFK_DIR             0x40    /* aktuelles Verzeichnis            */
#define OFD_CWD             0xFFFF  /* fd: aktuelles Verzeichnis        */
#define OFD_DCWD            0xFFFE  /* ... gemerkt auf anderem Laufwerk */
#define OFD_NONE            0xFFFD  /* kein Handle (Kernel)             */
#define OFF_WRITE           1       /* zum Schreiben offen              */
#define OFF_INHERIT         2       /* vom Elternprogramm geerbt        */
#define OFF_LOCK            4       /* DRIVE: gesperrt                  */
#define OFF_DISK            8       /* DRIVE: ganze Platte              */
#define OFF_SERVER          16      /* NPIPE: Seite des Dieners         */
#define PROC_SELF           1       /* der aufrufende Task              */
#define PROC_PROT           2       /* nicht beendbar                   */
#define BUS_PCI             0       /* struct fapi_pcidev               */
#define BUS_RES             1       /* struct fapi_res (Belegungsliste) */
#define BUS_PNP             2       /* struct fapi_pnpdev (ISA-PnP)     */
struct fapi_pnpdev {
    unsigned char  csn, ldn;        /* Kartennummer, logisches Geraet   */
    unsigned char  act;             /* 1 vom Kernel eingeschaltet, 2 vom BIOS */
    unsigned char  rsv;
    unsigned char  vid[4];          /* EISA-Kennung der Karte           */
    unsigned char  lid[4];          /* ... des logischen Geraets        */
    unsigned short io[4];           /* 0 = keiner                       */
    unsigned char  irq[2];          /* 0 = keiner                       */
    unsigned char  dma[2];          /* 4 = keiner                       */
};
struct fapi_pcidev {
    unsigned short loc;             /* Bus << 8 | Geraet << 3 | Funktion */
    unsigned short vendor, device;
    unsigned char  cls, sub, progif;    /* Klasse, Unterklasse, Schnittstelle */
    unsigned char  irq;             /* Register 3Ch, FFh = keiner       */
};
struct fapi_res {
    unsigned char  type;            /* 1 Ports, 2 DMA, 3 IRQ, seit 6.8
                                       4 Speicher (Segment, Paragraphen) */
    unsigned char  rsv;
    unsigned short start, len;
    char           owner[13];       /* Treiberdatei                     */
};
#define AUD_OPEN            0       /* CX = struct fapi_audfmt -> 0, FAPI_ERROR
                                       (kein Geraet, Format geht nicht),
                                       FAPI_ERR_INUSE (alle Plaetze belegt) */
#define AUD_WRITE           1       /* CX = Puffer, DX = Laenge -> Bytes (wartet,
                                       bis sie im Puffer der Karte sind) */
#define AUD_DRAIN           2       /* warten, bis alles gespielt ist    */
#define AUD_CLOSE           3
#define AUD_MIXER           4       /* CX = AUDMIX_*, DX = 0-100 setzen,
                                       FFFFh nur abfragen -> Wert       */
#define AUD_INFO            5       /* CX = Puffer (64 Byte) <- Name der Karte */
#define AUD_CAPS            6       /* -> AUDCAP_* (was der Treiber kann)  */
/* FM-Synthese (OPL2/OPL3, AdLib-kompatibel): Register direkt, wie die
   Programme es von der AdLib kennen. Der Kernel merkt sich je Programm alle
   Register; wechselt der Vorrang, laedt er die des neuen Programms. */
#define AUD_FMOPEN          7       /* -> 0, FAPI_ERROR (kein OPL), FAPI_ERR_INUSE */
#define AUD_FMWRITE         8       /* CX = struct fapi_fmreg[], DX = Anzahl
                                       (hoechstens 512) -> 0               */
#define AUD_FMCLOSE         9
/* MIDI (MPU-401, UART-Betrieb): rohe MIDI-Bytes. Beim Wechsel des
   Vorrangs: alle Noten aus, Programm und Lautstaerke je Kanal neu. */
#define AUD_MIDIOPEN        10
#define AUD_MIDIWRITE       11      /* CX = Bytes, DX = Anzahl -> 0      */
#define AUD_MIDICLOSE       12
/* AWE32/64-Wavetable (EMU8000): Klangbank laden (AWELOAD.EXE). CX =
   struct fapi_awecmd + Daten, DX = Laenge -> 0 / FAPI_ERROR. Ist eine
   Bank geladen, spielt der Treiber MIDI auf dem EMU8000 (AUDCAP_MPU401
   wird dann mit gemeldet) - ohne Bank wie bisher an den MPU-401. */
#define AUD_AWE             13
/* Aufnahme (6.6, AUDCAP_REC): einer zur Zeit; solange sie laeuft, ist
   keine Wiedergabe zu hoeren (Schreiber laufen stumm im Echtzeittempo) */
#define AUD_RECOPEN         14      /* CX = struct fapi_audfmt -> 0, FAPI_ERROR,
                                       FAPI_ERR_INUSE (nimmt schon wer auf) */
#define AUD_READ            15      /* CX = Puffer, DX = Laenge -> Bytes (wartet
                                       auf die ersten, 0 = Karte liefert nichts) */
#define AUD_RECCLOSE        16      /* -> verlorene Abschnitte (Leser zu langsam) */
/* MIDI-Eingang (6.8, AUDCAP_MIDIIN): rohe Bytes vom Anschluss, ein
   Programm zur Zeit. Der Treiber puffert 512 Byte (etwa 160 ms). */
#define AUD_MIDIINOPEN      17      /* -> 0, FAPI_ERROR, FAPI_ERR_INUSE   */
#define AUD_MIDIREAD        18      /* CX = Puffer, DX = Laenge -> Bytes,
                                       0 = nichts da (wartet nie)        */
#define AUD_MIDIINCLOSE     19      /* -> verlorene Bytes (Leser zu langsam) */
struct fapi_awecmd {
    unsigned short op;              /* AWE_*                             */
    unsigned short n;               /* Anzahl (Zonen, Presets, Worte)    */
    unsigned long  addr;            /* AWE_SAMPLE: Wortadresse im RAM der
                                       Karte (ab 0); AWE_INFO: Ergebnis   */
};                                  /* danach die Daten                  */
#define AWE_INFO            0       /* -> addr = RAM der Karte in Worten,
                                       n = hoechstens Zonen              */
#define AWE_RESET           1       /* Bank verwerfen (MIDI wieder an den
                                       MPU-401)                          */
#define AWE_ZONES           2       /* n struct fapi_awezone anhaengen   */
#define AWE_PRESETS         3       /* n struct fapi_awepre (alle auf einmal) */
#define AWE_SAMPLE          4       /* n Worte ins RAM der Karte ab addr */
#define AWE_DONE            5       /* Bank fertig: MIDI auf den EMU8000 */
#define AWE_STATUS          6       /* (6.8) Daten: struct fapi_awestat, wird
                                       gefuellt                          */
#define AWE_NAME            7       /* (6.8) n Byte: Dateiname der Bank (OEM)
                                       fuer AWE_STATUS, vor AWE_DONE     */
/* Eine Zone: ein Sample mit allen Parametern, schon in EMU8000-Werten
   (AWELOAD rechnet sie aus dem SoundFont um) */
struct fapi_awezone {
    unsigned char  klo, khi, vlo, vhi;      /* Tasten-/Anschlagbereich   */
    unsigned long  start, lstart, lend;     /* Wortadressen: ROM ab 0,
                                               RAM ab 200000h; Schleife  */
    short          rate;            /* Tonhoehe auf der Grundtaste: 4096 je
                                       Oktave, 0 = 44,1 kHz ohne Versatz */
    unsigned char  root, scale;     /* Grundtaste; Cent je Taste / 2     */
    unsigned char  att, pan;        /* Daempfung 0-255; Pan 0 links -
                                       127 rechts, FFh = Mitte/Kanal     */
    unsigned char  excl, fixkey;    /* exklusive Klasse; feste Taste
                                       (FFh = keine)                     */
    unsigned char  cutoff, filterq, chorus, reverb;
    unsigned short moddelay, modatkhld, moddcysus, modrelease;
    unsigned short voldelay, volatkhld, voldcysus, volrelease;
    unsigned short lfo1delay, lfo2delay, pefe, fmmod, tremfrq, fm2frq2;
    unsigned char  fixvel, rsv;     /* feste Anschlagstaerke (FFh = keine) */
};
struct fapi_awepre {
    unsigned char  bank, prog;      /* Bank 128 = Schlagzeug             */
    unsigned short first, n;        /* Zonen first .. first + n - 1      */
};
struct fapi_awestat {               /* AWE_STATUS                        */
    unsigned short presets, zones;  /* 0 = keine Bank geladen            */
    unsigned short flags;           /* AWEF_*                            */
    unsigned short rsv;
    char           file[80];        /* "" = unbekannt                    */
};
#define AWEF_MPU            1       /* SB16.SYS /MPU: MIDI geht trotz Bank
                                       an den MPU-401                    */
#define AWEF_NOROM          2       /* (6.9) AWE64D.SYS: die Karte hat keine
                                       GM-ROM, Zonen mit ROM-Klaengen sind
                                       stumm                              */
#define AUDCAP_PCM          0x01    /* digitaler Ton (AUD_OPEN)          */
#define AUDCAP_OPL2         0x02
#define AUDCAP_OPL3         0x04    /* 18 Stimmen, Register 100h-1FFh    */
#define AUDCAP_MPU401       0x08
#define AUDCAP_AWE          0x10    /* Wavetable EMU8000 (AWE32/AWE64)   */
#define AUDCAP_REC          0x20    /* Aufnahme (AUD_RECOPEN)            */
#define AUDCAP_MIDIIN       0x40    /* MIDI-Eingang (AUD_MIDIINOPEN)     */
struct fapi_fmreg {
    unsigned short reg;             /* 000h-0F5h, OPL3 auch 100h-1F5h    */
    unsigned char  val, rsv;
};
#define AUDMIX_MASTER       0
#define AUDMIX_WAVE         1
#define AUDMIX_FM           2
#define AUDMIX_CD           3
#define AUDMIX_LINE         4
#define AUDMIX_MIC          5
struct fapi_audfmt {
    unsigned short rate;            /* Abtastrate, z. B. 22050           */
    unsigned char  channels;        /* 1 mono, 2 stereo                  */
    unsigned char  bits;            /* 8 (ohne Vorzeichen), 16 (mit)     */
};                                  /* | AUD_SMALL: kurzer Puffer        */
#define AUD_SMALL           0x80    /* (kleine Verzoegerung, DOS-Boxen)  */
#define AUD_NOWAIT          0x40    /* | AUD_NOWAIT: AUD_WRITE wartet nie,
                                       was nicht passt, faellt weg (Box) */
/* Platten-Cache (MEM): BX = struct fapi_cacheinfo, CX = Groesse (0 = 5.0) -> 0 */
#define FAPI_CACHEINFO      0x4D
struct fapi_cacheinfo {
    unsigned short kb;              /* Groesse, 0 = kein Cache          */
    unsigned short delay_s;         /* verzoegertes Schreiben, 0 = sofort */
    unsigned long  hits, misses;    /* Lesezugriffe aus dem Cache / von der Platte */
    unsigned short dirty;           /* Bloecke mit noch nicht geschriebenen Daten */
    unsigned short min_kb, max_kb;  /* 6.0 (CX = Groesse): dynamischer Cache */
};
#define CACHEINFO_V50 14                /* Groesse in 5.0 (CX = 0)          */
#define FAPI_JOIN           0x4B
#define FAPI_QJOIN          0x4C
#define FAPI_SUBST          0x47
#define FAPI_QSUBST         0x48
struct fapi_fmttrack {
    unsigned short cyl, head, blocks;
};
#define FAPI_SEEK           0x2C    /* BX = Handle, CX = Zeiger auf Position (4 Bytes),
                                       DX = 0 ab Anfang, 1 ab hier, 2 ab Ende
                                       (21.12.2026, Abstand mit Vorzeichen);
                                       neue Stelle steht danach dort */
#define FAPI_QCHILDRC       0x2E    /* -> Rueckgabewert des zuletzt beendeten Kindes
                                       (ERRORLEVEL); BX = 1: dazu Bit 8 = vom
                                       System abgebrochen (Strg+C, Ausnahme) */
#define FAPI_SETFINFO       0x2F    /* BX = Pfad, CX = struct fapi_finfo */
struct fapi_finfo {
    unsigned short mask;            /* 1: Attribut, 2: Datum/Uhrzeit    */
    unsigned short attr;            /* 01h RO, 02h versteckt, 04h System, 20h Archiv */
    unsigned short date, time;      /* FAT-Format                       */
};
#define FAPI_SETDATETIME    0x30    /* BX = Puffer (4 Bytes): Datum, Uhrzeit (FAT) -> Echtzeituhr */
#define FAPI_LABEL          0x31    /* BX = Laufwerk, CX = struct fapi_label (Ausgabe),
                                       DX = neue Bezeichnung (0 = nur lesen, "" = loeschen) */
struct fapi_label {
    char           label[12];
    unsigned long  serial;          /* 0 = keine                        */
};
#define FAPI_VIOSETMODE     0x32    /* BX = 1 Vollbild (alle Zeilen, ohne Titel- und
                                       Statusleiste), 0 normal (2 weniger) -> Zeilenzahl;
                                       endet das Programm, gilt wieder normal;
                                       | VIOSM_KEEP: der Inhalt des Vollbilds
                                       bleibt danach stehen (6.8)            */
#define VIOSM_KEEP          2
#define FAPI_VIOSETCURPOS   0x33    /* BX = Zeile << 8 | Spalte, Zeile FFh = Cursor aus;
                                       BX = FFFEh fragt -> Zeile << 8 | Spalte,
                                       Bit 15 = aus (21.12.2026) */
#define FAPI_KBDSHIFT       0x34    /* -> AX = KBDSHIFT_* (Zustand jetzt);
                                       BX = 1: Umschalt/Strg/Alt/AltGr beim
                                       Druecken der zuletzt mit KbdCharIn
                                       geholten Taste (6.3, GUI: Alt+F4)  */
#define FAPI_VIOSETLINES    0x35    /* BX = Bildschirmzeilen 25/43/50 (nur VGA)
                                       der eigenen Sitzung, 0 = nur fragen;
                                       loescht den Bildschirm -> Zeilen */
#define FAPI_SHUTDOWNHOLD   0x37    /* nach SIG_SHUTDOWN: Herunterfahren aufhalten,
                                       weil das Programm den Benutzer fragt; seine
                                       Sitzung kommt nach vorn, der Kernel wartet
                                       bis zum Programmende (sonst 5 s) */
#define FAPI_VIOGETROWS     0x36    /* -> Zeilen, die das Programm beschreiben
                                       kann (normal Bildschirm - 2, Vollbild alle) */
/* Maus (wie das Mou-API von OS/2): Ereignisse gehen an die Sitzung im
   Vordergrund, wenn dort ein Programm MouOpen gerufen hat. Zeile/Spalte
   sind Textzellen relativ zur Sitzung (Zeile FFh: Titel-/Statusleiste). */
#define FAPI_MOUOPEN        0x38    /* -> Anzahl Tasten, 0 = keine Maus;
                                       Ereignisse fuer diese Sitzung an,
                                       Warteschlange leer, Zeiger aus */
#define FAPI_MOUREADEVENT   0x39    /* BX = struct fapi_mouevent, CX = MOU_WAIT
                                       (warten) | MOU_XY (8 Byte mit x, y)
                                       | MOU_TIME (6.6: 10 Byte, dazu der
                                       Takt beim Eintreffen, struct
                                       fapi_mouevtime)
                                       -> 0 Ereignis, 1 keins (oder Signal) */
#define MOU_WAIT            1
#define MOU_XY              2       /* x/y: Grafik in Bildpunkten (12h
                                       640x480, 13h 320x200), Text im
                                       virtuellen Raster (8 je Spalte) */
#define MOU_TIME            4       /* 6.6: mit x/y und Zeitpunkt (Takt
                                       100 Hz, untere 16 Bit wie FAPI_QTICKS)
                                       - Doppelklick nach dem Eintreffen,
                                       nicht nach dem Abholen */
#define MOU_PEEK            8       /* nur nachsehen: das neueste Ereignis
                                       der Schlange, es bleibt darin      */
#define FAPI_MOUSHOWPTR     0x3A    /* BX = 1 Zeiger zeigen, 0 verbergen;
                                       6.7/5.7: MOU_ACCEL, MOU_ISFG */
#define MOU_ACCEL           2       /* Zeiger in der Grafik beschleunigen:
                                       CX = Stufe << 14 | Schwelle 2 << 7 |
                                       Schwelle 1 (Mickeys je Meldung, bis
                                       127); Stufe 0 aus, 1 ueber Schwelle 1
                                       doppelt, 2 dazu ueber Schwelle 2
                                       vierfach (wie MouseSpeed) */
#define MOU_ISFG            3       /* -> 1 = eigene Sitzung vorn, sonst 0 */
#define MOU_SETXY           4       /* 6.8: Zeiger versetzen, CX = x, DX = y
                                       (wie MOU_XY); -> wie MOU_ISFG, hinten
                                       ohne Wirkung                       */
/* Zwischenablage des Kernels, fuer alle Sitzungen gemeinsam (auch die
   Konsolenmaus legt markierten Text hier ab). Zeilenende CR LF oder LF. */
#define FAPI_CLIPPUT        0x3B    /* BX = Selektor (0 = eigenes Datensegment),
                                       CX = Offset, DX = Laenge -> gespeicherte
                                       Laenge (hoechstens CLIP_MAX) */
#define FAPI_CLIPGET        0x3C    /* BX = Selektor (0 = eigenes Datensegment),
                                       CX = Offset, DX = Platz -> Laenge des
                                       Inhalts (kopiert hoechstens DX Bytes) */
#define CLIP_MAX            16384
/* Logischer Bildschirmpuffer (wie VioGetBuf/VioShowBuf bei OS/2 1.x):
   Selektor auf den Puffer der eigenen Sitzung, Zelle = Zeichen | Attribut
   << 8, Zeile r ab Offset r * 160 (Zeilen wie VioGetRows). Schreiben
   allein zeigt nichts; VioShowBuf meldet fertige Zeilen. */
#define FAPI_VIOGETBUF      0x3D    /* -> Selektor (FAPI_ERROR: LDT voll) */
#define FAPI_VIOSHOWBUF     0x3E    /* BX = erste, CX = letzte Zeile zeigen */
/* Grafik (nur VGA): die Sitzung schaltet in einen Grafikmodus; Text-
   ausgaben laufen weiter in den Textpuffer und erscheinen nach der Rueck-
   kehr. Beim Sitzungswechsel sichert der Kernel Bild und Palette und biegt
   den Selektor aus VioGetPhysBuf um - das Programm zeichnet weiter. */
#define FAPI_VIOSETGFX      0x3F    /* BX = 13h (320x200x256), 12h (640x480x16),
                                       VIO_MODEX (320x240x256, 2 Seiten),
                                       0 = Text */
#define VIO_MODEX           0x58
/* 640x480x256 ueber das 64-KB-Fenster: Punkt (x,y) bei y * 640 + x,
   VioSetPlane waehlt den 64-KB-Abschnitt (0-4); im Hintergrund scheitert
   VioSetPlane, das erste danach liefert 1 = alles neu zeichnen (wie OS/2
   VioSavRedrawWait). Gebaut fuer 5.6 (ET4000, Cirrus); der Kernel dieser
   Linie lehnt ihn noch ab - die Oberflaeche nimmt dann 12h. */
#define VIO_SVGA8           0x5F
#define FAPI_VIOGETPHYSBUF  0x40    /* -> Selektor auf das Bild. 13h: 64 KB,
                                       Punkt (x,y) bei y * 320 + x. 12h: eine
                                       Ebene (VioSetPlane), 38400 Byte, Bit 7
                                       von Byte y * 80 + x / 8 = Punkt x */
#define FAPI_VIOSETPAL      0x41    /* BX = erster Eintrag, CX = Anzahl,
                                       DX = Puffer (je R, G, B, 0-63) */
#define FAPI_VIOSETPLANE    0x42    /* 12h: BX = Ebene 0-3 (Farbbit) zum
                                       Schreiben und Lesen; Mode X: Ebene
                                       x & 3, Punkt (x,y) bei Seite +
                                       y * 80 + x / 4, Seite 0 bei 0,
                                       Seite 1 bei 19200 */
/* 6.6: Direktzeichnen (12h). BX = VIOPL_DIRECT, CX = struct fapi_gdir im
   eigenen DS. Solange die Sitzung vorn ist, gehoeren dem Programm die
   Register 3C4h/3C5h (Sequencer) und 3CEh/3CFh (Graphics Controller) und
   der ganze Bildspeicher (64 KB je Ebene, hinter dem Bild 27.136 Byte
   frei); VioSetPlane ist dann nicht mehr noetig. Hinten wartet ein
   Portzugriff, bis die Sitzung wieder vorn ist. busy setzt das Programm
   fuer die Dauer einer Zeichenoperation; wechselt die Sitzung mittendrin,
   setzt der Kernel beim Zurueckholen lost (Bild neu zeichnen). gen zaehlt
   jedes Zurueckholen: gesichert wird nur das Bild, nicht der Platz
   dahinter. Aeltere Kernel lehnen BX = VIOPL_DIRECT ab. */
#define VIOPL_DIRECT        0x100
struct fapi_gdir {
    unsigned char  busy;            /* Programm: mitten im Zeichnen     */
    unsigned char  lost;            /* Kernel: Bild neu zeichnen        */
    unsigned short gen;             /* Kernel: zaehlt jedes Zurueckholen */
};
#define FAPI_VIOSETPAGE     0x45    /* Mode X: BX = sichtbare Seite 0/1;
                                       wartet vorn auf den Strahlruecklauf */
struct fapi_mouevent {
    unsigned char  buttons;         /* MOU_* gedrueckt                  */
    unsigned char  row, col;        /* Zelle, row FFh = ausserhalb      */
    signed char    wheel;           /* 6.8: Rasten des Mausrads seit dem
                                       letzten Ereignis, > 0 nach unten;
                                       davor immer 0                    */
    unsigned short x, y;            /* nur mit MOU_XY                   */
};
struct fapi_mouevtime {             /* mit MOU_TIME (6.6)               */
    struct fapi_mouevent e;
    unsigned short time;            /* Takt beim Eintreffen (100 Hz)    */
};
#define MOU_LEFT            0x01
#define MOU_RIGHT           0x02
#define MOU_MIDDLE          0x04
#define KBDSHIFT_SHIFT      0x01
#define KBDSHIFT_CTRL       0x02
#define KBDSHIFT_ALT        0x04    /* linke Alt-Taste                  */
#define KBDSHIFT_ALTGR      0x08
#define KBDSHIFT_SCROLL     0x10    /* Rollen an                        */
#define KBDSHIFT_NUM        0x20    /* NumLock an (Bits wie 0040:0017)  */
#define KBDSHIFT_CAPS       0x40    /* Feststelltaste an                */
/* Tastencodes (KbdCharIn): Alt+Taste liefert wie das BIOS Zeichen 0 und den
   Scancode; Alt allein gedrueckt und losgelassen liefert KEY_ALT. */
#define KEY_ALT             0x3800
/* Strg+Umschalt+Esc in der Oberflaeche (6.6): der Kernel reicht die Taste
   als KEY_TASKMGR an GUI.EXE im Vordergrund weiter (grafischer Task-
   Manager); liegt sie nach 3 s noch ungelesen da oder kommt sie zweimal,
   startet er den Text-Task-Manager TASKMAN */
#define KEY_TASKMGR         0x01FF
/* Strg+Alt+Entf in der Oberflaeche (6.6): wie oben an GUI.EXE (Dialog
   Task-Manager/Neu starten/Herunterfahren); ungelesen nach 3 s oder
   zweimal binnen 3 s: geordneter Neustart durch den Kernel */
#define KEY_CTRLALTDEL      0x02FF
/* Druck und Alt+Druck in der Oberflaeche (6.8): Bildschirm bzw. aktives
   Fenster als Bild in die Zwischenablage; nur an GUI.EXE im Vordergrund,
   sonst tut die Taste nichts */
#define KEY_PRTSC           0x03FF
#define KEY_ALTPRTSC        0x04FF
/* Strg+Untbr (Strg+Pause) in der Oberflaeche (6.8): bricht Aufzeichnen und
   Abspielen des Makrorecorders ab, sonst VK_CANCEL an das aktive Fenster */
#define KEY_BREAK           0x05FF
#define FAPI_QFSINFO        0x2D    /* BX = Laufwerk, CX = struct fapi_fsinfo */
struct fapi_fsinfo {
    char           fsname[10];      /* "FAT", "ISO9660" -> Pruefprogramm U<name>.EXE;
                                       "RAW" = nicht formatiert */
    unsigned long  sectors;         /* Sektoren des Laufwerks           */
    unsigned short bsize;           /* Bytes je Sektor (512, CD 2048)   */
    unsigned short flags;           /* FSI_*                            */
    unsigned long  hidden;          /* erster Sektor der Partition (BPB) */
    unsigned char  ptype;           /* Partitionstyp im MBR, 0 = keiner  */
    unsigned char  disk;            /* Platte + 1 fuer DosDiskInfo (6.3,
                                       FORMAT: BIOS-Geometrie), 0 = keine */
};
#define QFS_HIDDEN          0x100   /* BX | : auch Laufwerke, die JOIN oder
                                       MOUNT= in ein Verzeichnis eingehaengt
                                       hat (MOUNT= ab 26, DosQJoin) - 6.7  */
#define QFS_NOPROBE         0x200   /* BX | : Diskettenlaufwerk nicht ansehen
                                       (leer kostet das 0,3 s); fsname,
                                       sectors und FSI_NOMEDIA sind dann der
                                       letzte bekannte Stand - 6.7        */
#define FSI_REMOVABLE       0x01
#define FSI_READONLY        0x02
#define FSI_DIRTY           0x04    /* beim Einhaengen nicht sauber abgemeldet */
#define FSI_NOMEDIA         0x08    /* Disketten- oder CD-Laufwerk leer */
#define FSI_REMDISK         0x10    /* Wechselplatte (ZIP, MO): FORMAT nimmt F0h */
#define FSI_REMOTE          0x20    /* Netzlaufwerk (NET USE)           */
#define FSI_GPT             0x40    /* Partition einer GPT-Platte (6.7): ptype
                                       nennt nur die Art, 07h = Daten (FAT,
                                       HPFS, NTFS, exFAT)                 */
#define HT_PIPE             1
#define HT_CONSOLE          2
#define STDIN               0       /* Standard-Handles, Vorgabe Konsole */
#define STDOUT              1
#define STDERR              2
#define FAPI_ENVSIZE        1024    /* Umgebung je Programm (wie COMMAND /E:1024) */
#define FAPI_SHUTDOWN       0x1F    /* BX = 0 anhalten (ausschalten), 1 Neustart; kehrt nicht zurueck */
#define FAPI_FREESPACE      0x1E    /* BX = Laufwerk (0 = A:), CX = Puffer (4 Bytes) -> freie Bytes
                                       (bei 4 GB gekappt); BX | FREESPACE_KB:
                                       8 Bytes = Bytes, dann KB (bis 4 TB) */
#define FREESPACE_KB        0x8000
#define FREESPACE_GEO       0x4000  /* BX | : 14 Bytes = Bytes, KB, Cluster ins-
                                       gesamt (4 Bytes), Sektoren je Cluster
                                       (2; 0 = kein FAT) - 6.8            */

/* Fehler: alle Werte ab FAPI_ERR_FIRST. FAPI_ERROR heisst "nicht gefunden
   oder unzulaessig", die uebrigen sagen genauer, was schiefging. Neue
   Fehler auch in include/fapi_err.h eintragen (Uebersetzung fuer OS/2,
   Box und Win16, docs/SUBSYSTEME-6X.md). */
#define FAPI_ERROR          0xFFFF
#define FAPI_ERR_WP         0xFFFE  /* Datentraeger schreibgeschuetzt   */
#define FAPI_ERR_FULL       0xFFFD  /* Datentraeger oder Verzeichnis voll */
#define FAPI_ERR_EXIST      0xFFFC  /* Ziel gibt es schon               */
#define FAPI_ERR_DENIED     0xFFFB  /* Attribut verbietet es / nicht leer */
#define FAPI_ERR_INUSE      0xFFFA  /* Datei ist geoeffnet / Verzeichnis in Benutzung */
#define FAPI_ERR_NOTREADY   0xFFF9  /* Geraet nicht bereit (Drucker aus, Papierende) */
#define FAPI_ERR_NOCON      0xFFF3  /* losgeloest (DETACH): keine Konsole */
#define FAPI_ERR_LOCKED     0xFFF2  /* Bereich von anderem gesperrt (6.3) */
#define FAPI_ERR_INTR       0xFFF1  /* Warten abgebrochen: Signal steht an (6.5) */
#define FAPI_ERR_WRITE      0xFFF0  /* Schreibfehler: Daten sind nicht auf dem
                                       Datentraeger (6.8). Der Kernel schreibt
                                       verzoegert - die Meldung kann ein
                                       frueheres DosWrite meinen         */
#define FAPI_ERR_FIRST      0xFFF0

#include "fapiver.h"                /* FAPI_VERSION                     */
/* Textprogramme: seit 6.10 in \DOS\COMMAND, in der 7.x (noch) in \DOS */
#ifdef FAPI32
#define CMD_SUB             ""
#define DOS_CMD             "\\DOS"
#else
#define CMD_SUB             "COMMAND\\"
#define DOS_CMD             "\\DOS\\COMMAND"
#endif
#define FAPI_ARGLEN         128     /* Argumente bis 127 Zeichen (wie MS-DOS) */
#define FAPI_PATHLEN        261     /* Pfade bis 260 Zeichen + Nullbyte */
#define FAPI_CURDIRLEN      263     /* DosQCurDir-Puffer (FAPI_PATHLEN + 2) */

/* DosExecPgm */
#define EXEC_SYNC           0       /* in dieser Sitzung, Aufrufer wartet */
#define EXEC_ASYNC          1       /* eigene Sitzung, laeuft nebenher    */
#define EXEC_BG             2       /* diese Sitzung, laeuft nebenher (Pipes) */
#define EXEC_DETACH         3       /* losgeloest (DETACH): ohne Konsole, Eingabe
                                       NUL, Kbd/Mou -> FAPI_ERR_NOCON; Kinder erben */
#define EXEC_WINDOW         4       /* eigene Sitzung im Fenster (6.6): nicht
                                       nach vorn, Tasten ueber FAPI_VIOWIN;
                                       Ergebnis 8000h | Sitzung          */
#define EXEC_REPLACE        5       /* wie execve: das neue Programm tritt an
                                       die Stelle des Aufrufers (Eltern-
                                       teil, Sitzung, Handles, Umgebung,
                                       Verzeichnis); der Aufrufer endet,
                                       wer auf ihn wartet, wartet weiter
                                       auf das neue Programm. Kehrt nur
                                       mit Fehler zurueck.              */
#define EXEC_PID            0x0100  /* | EXEC_BG/DETACH/ASYNC: Ergebnis
                                       EXEC_PIDRET | PID (Platz + 1, wie
                                       DosGetPID); bei BG/DETACH merkt der
                                       Kernel den Rueckgabewert fuer
                                       FAPI_CWAIT (6.7)                  */
#define EXEC_ENV            0x0200  /* (6.8) DX = eigene Umgebung fuer das Kind:
                                       "NAME=WERT\0...\0\0" im eigenen DS,
                                       hoechstens FAPI_ENVSIZE Byte; sonst
                                       erbt es die des Aufrufers         */
#define EXEC_REMOTE         0x0400  /* (6.9) | EXEC_WINDOW: der Wirt zeigt die
                                       Sitzung nicht hier, sondern anderswo
                                       (SSHSRV); siehe VW_KEY, VW_SNAP   */
#define EXEC_PIDRET         0x4000
#define EXEC_ERR_NOTFOUND   1
#define EXEC_ERR_NOMEM      2
#define EXEC_ERR_FORMAT     3
#define EXEC_ERR_NOSLOT     4
#define EXEC_ERR_ENV        6       /* EXEC_ENV: Block unbrauchbar        */
#define EXEC_ERR_DLL        5       /* NE: Bibliothek fehlt oder passt nicht
                                       (Name im DMESG)                      */
#define EXEC_ERR_BOX        7       /* DOS-Programm: BOXCODE.BIN fehlt oder
                                       gehoert nicht zur ATDOS.SYS (6.8)    */

/*
 * Speicher aus Sicht der FAPI: ein einziger Arbeitsspeicher. Die Trennung
 * in "konventionell" und "erweitert" ist ein Real-Mode-Artefakt und wird
 * nicht nach oben gereicht; das Loch 640 KB - 1 MB verwaltet der Kernel.
 */
struct fapi_meminfo {               /* alle Angaben in KB               */
    unsigned short total_kb;        /* Arbeitsspeicher insgesamt        */
    unsigned short free_kb;         /* frei                             */
    unsigned short kernel_kb;       /* vom Kernel reserviert            */
    unsigned short apps_kb;         /* fuer Programmabbilder reserviert */
    unsigned short alloc_kb;        /* per DosAllocSeg vergeben         */
    /* ab 6.0. CX = Groesse der Struktur, wie sie das Programm kennt:
       der Kernel fuellt nur ganze Stufen (MEMINFO_V*) bis dahin, unter
       MEMINFO_V60 die 10 Byte oben. Die 16-Bit-Felder oben sind bei
       mehr als 64 MB auf FFFFh gekappt */
    unsigned long  total_kb32, free_kb32;
    unsigned long  box_kb;          /* ab 6.0 (CX >= 22): DOS-Boxen     */
    unsigned long  swap_kb;         /* ab 6.1 (CX >= 30): Auslagerungs- */
    unsigned long  swapped_kb;      /* datei und davon belegt           */
    /* 6.5/5.6 (CX >= MEMINFO_V65): woraus "belegt" besteht (MEM) */
    unsigned long  drv_kb;          /* Treiber und Dateisysteme (Abbild
                                       und ihre Kernelsegmente)         */
    unsigned long  ktab_kb;         /* Kernel-Tabellen (Kernelsegmente: Dateien,
                                       Pfade, Umgebung, Cache-Verwaltung ...) */
    unsigned long  task_kb;         /* Taskverwaltung (Taskbereich, LDT,
                                       Kernelstapel, DMA-Puffer, Kontext) */
    unsigned long  ses_kb;          /* Sitzungen (Bildschirmpuffer, Grafik) */
    unsigned long  pgt_kb;          /* Seitentabellen, Belegungs-Bitmap */
    unsigned long  dll_kb;          /* DLLs (NE), in apps_kb enthalten  */
    unsigned long  shr_kb;          /* gemeinsame Segmente (DosAllocShrSeg) */
    unsigned short conv_kb;         /* unter 640 KB vorhanden ...       */
    unsigned short conv_free_kb;    /* ... und davon frei               */
};
#define MEMINFO_V60  18             /* Groesse mit total/free_kb32      */
#define MEMINFO_V60B 22             /* dazu box_kb                      */
#define MEMINFO_V65  62             /* dazu drv_kb ... conv_free_kb (MEM) */
#define MEMINFO_V61  30             /* dazu swap_kb, swapped_kb         */

/* FAPI_VESA (6.0): VESA-Modi mit linearem Bildspeicher oder (VBE 1.2)
   umschaltbarem 64-KB-Fenster - fuer Programme gleich */
#define VESA_MODE       0       /* CX = n: n-ter brauchbare Modus, sonst Fehler */
#define VESA_SET        1       /* CX = Modusnummer: einstellen; danach
                                   VioGetPhysBuf = 64-KB-Fenster aufs Bild,
                                   VioSetPlane(n) = n-ter 64-KB-Abschnitt,
                                   VioSetPal fuer 8 Bit, VioSetGfx(0) = Text */
#define VESA_SETNS      2       /* wie VESA_SET, aber das Bild wird beim
                                   Sitzungswechsel nicht gesichert (spart den
                                   Puffer, bei 1024x768x256 768 KB): hinten
                                   scheitert VioSetPlane, das erste danach
                                   liefert 1 = alles neu zeichnen (GUI) */
#define VESA_BANKED     0x80
struct fapi_vesamode {
    unsigned short mode;            /* VBE-Modusnummer                  */
    unsigned short width, height;   /* Bildpunkte                       */
    unsigned short pitch;           /* Byte je Zeile                    */
    unsigned char  bpp;             /* 8, 15, 16, 24, 32                */
    unsigned char  model;           /* 4 = Palette, 6 = direkte Farben;
                                       | VESA_BANKED: nur ueber Fenster */
    unsigned short mem_kb;          /* Bildspeicher der Karte           */
    unsigned short version;         /* VBE-Version (BCD, z. B. 0300h)   */
};

struct fapi_dirent {                /* DosFindEntry                     */
    char           name[256];       /* Dateiname, auch fuer lange Namen */
    unsigned char  attr;            /* FAT-Attribute (10h = Verzeichnis),
                                       DIRA_LINK                         */
    unsigned long  size;
    unsigned short date, time;      /* FAT-Format                       */
};
#define DIRA_LINK           0x40    /* symbolischer Link (6.8, ext): Groesse
                                       und Zeit vom Ziel; auch auf ein
                                       Verzeichnis ohne 10h, damit niemand
                                       ungewollt hineinlaeuft             */

struct fapi_dirent_s {              /* DosFindEntry mit FIND_SNAME      */
    char           name[256];
    unsigned char  attr;
    unsigned long  size;
    unsigned short date, time;
    char           sname[13];       /* 8.3-Name, "" = name ist schon 8.3
                                       (CD-Module kennen ihn nicht: "")  */
};


/* ---- NetBIOS der DOS-Boxen (6.7, kernel/nbq.c, docs/NETBIOS-BOX.md) --- */
#define FAPI_NBQ            0x73    /* Bruecke Box-Modul VNETBIOS.SYS <->
                                       Dienst NETBIOS.EXE: BX = NBQ_*, CX =
                                       struct fapi_nbq (DS), DX = Selektor
                                       des Datensegments (NBQ_XFER)     */
#define NBQ_REG             1       /* Dienst anmelden (ein Prozess) -> 0,
                                       FAPI_ERR_INUSE                   */
#define NBQ_GET             2       /* naechsten Auftrag holen, wartet bis
                                       timeout ms (FFFFh ewig, 0 nur
                                       nachsehen) -> 0, FAPI_ERR_TIMEOUT,
                                       FAPI_ERR_INTR; ohne Kernelsperre */
#define NBQ_XFER            3       /* id, lin, len, dir: Speicher der Box
                                       des Auftrags <-> DX:off -> 0      */
#define NBQ_DONE            4       /* id, ncb: NCB in die Box zurueck,
                                       Auftrag fertig (wartende Box laeuft
                                       weiter, POST folgt) -> 0         */
#define NBQ_DEL             5       /* Dienst abmelden -> 0              */
#define NBQF_GONE           0x01    /* NBQ_GET: Box endet (id ungueltig) */
#define NBQF_WAIT           0x02    /* NBQ_GET: Box wartet (Bit 7 aus)   */
#define NBQ_NCB             64
struct fapi_nbq {
    unsigned short id;              /* Auftrag (NBQ_GET liefert ihn)     */
    unsigned short box;             /* Task der Box                      */
    unsigned short flags;           /* NBQF_*                            */
    unsigned short timeout;         /* NBQ_GET: ms                       */
    unsigned long  lin;             /* NBQ_GET: Adresse des NCB in der
                                       Box; NBQ_XFER: Adresse dort       */
    unsigned short off, len;        /* NBQ_XFER: Offset in DX, Laenge    */
    unsigned short dir;             /* NBQ_XFER: 0 Box -> Dienst, 1 zurueck */
    unsigned short res;
    unsigned char  ncb[NBQ_NCB];    /* NBQ_GET: Kopie; NBQ_DONE: Ergebnis */
};

/* ---- Angleichung an OS/2 1.x (6.7, docs/FUNKTIONEN.md "OS/2-Namen") ---- */
#define FAPI_FHINFO         0x74    /* Datei-Info ueber das Handle (wie
                                       DosQFileInfo/DosSetFileInfo): BX =
                                       Handle, CX = struct fapi_fhinfo, DX =
                                       0 abfragen, 1 setzen (nach mask; das
                                       Dateisystem traegt es beim Schliessen
                                       ein) -> 0, FAPI_ERROR             */
struct fapi_fhinfo {
    unsigned short mask;            /* setzen: 1 Attribut, 2 Datum/Uhrzeit */
    unsigned short attr;
    unsigned short date, time;      /* FAT-Format (Abfrage: Eintrag im
                                       Verzeichnis bzw. das gesetzte)    */
    unsigned long  size;            /* nur Abfrage: jetzige Groesse      */
};
#define FAPI_LINK           0x76    /* Links (6.8, ext2/ext3): BX = LNK_*, CX,
                                       DX = Pfade -> 0 oder Fehler; FAPI_ERROR
                                       auch, wenn das Dateisystem keine Links
                                       kennt. DosOpen, DosChDir & Co. folgen
                                       symbolischen Links, DosDelete und
                                       DosMove meinen den Link selbst    */
#define LNK_HARD            1       /* CX = vorhandene Datei, DX = neuer Name
                                       (gleiches Laufwerk)               */
#define LNK_SYM             2       /* CX = Ziel (relativ zum Ort des Links
                                       oder absolut auf demselben Laufwerk;
                                       muss es nicht geben), DX = neuer Name */
#define LNK_READ            3       /* CX = Link, DX = Puffer (FAPI_PATHLEN):
                                       Ziel wie gespeichert, mit '\\'; kein
                                       Link -> FAPI_ERROR                */
#define LNK_CAPS            4       /* CX = Pfad -> Bits LNKC_*, was sich dort
                                       anlegen laesst                    */
#define LNKC_HARD           1
#define LNKC_SYM            2
#define FAPI_BUFRESET       0x77    /* Geschriebenes auf den Datentraeger (6.8,
                                       wie DosBufReset): BX = Handle oder
                                       BUFR_ALL = alle Dateien des Programms;
                                       kehrt zurueck, wenn die Platte alles
                                       hat -> 0, FAPI_ERR_WRITE (etwas ging
                                       seit dem Oeffnen oder der letzten
                                       Meldung verloren), FAPI_ERROR (kein
                                       Handle)                           */
#define BUFR_ALL            0xFFFF
#define BUFR_COUNT          0xFFFE  /* alles schreiben -> Zaehler aller Schreib-
                                       fehler (0-7FFFh, mit Umlauf): vorher und
                                       nachher fragen, wenn die Dateien schon
                                       geschlossen sind (XCOPY)          */
#define BUFR_LAST           0xFFFD  /* nichts schreiben -> Laufwerk + 1 des
                                       letzten Schreibfehlers und vergessen,
                                       0 = keiner (Meldung der Oberflaeche) */
#define FAPI_SEEKL          0x78    /* wie FAPI_SEEK, aber mit 64 Bit (6.10, wie
                                       DosSetFilePtrL): BX = Handle, CX = zwei
                                       unsigned long (unten, oben), DX = 0 ab
                                       Anfang, 1 ab hier, 2 ab Ende (Abstand
                                       mit Vorzeichen); neue Stelle steht
                                       danach dort, hinter dem Ende das Ende.
                                       Ueber 4 GB nur auf Netzlaufwerken und
                                       nur lesend: wo das Dateisystem die
                                       echte Groesse nicht nennt, FAPI_ERROR;
                                       DosWrite dort FAPI_ERR_FULL       */
#define FAPI_CWAIT          0x75    /* auf ein Kind warten (wie DosCWait):
                                       BX = struct fapi_cwait, CX = CW_* ->
                                       0, FAPI_ERR_AGAIN (CW_NOWAIT, Kind
                                       laeuft noch), FAPI_ERR_INTR, FAPI_ERROR
                                       (kein solches Kind). Nur Kinder, die
                                       mit EXEC_BG/EXEC_DETACH | EXEC_PID
                                       gestartet sind; ohne Kernelsperre */
#define CW_NOWAIT           1
struct fapi_cwait {
    unsigned short pid;             /* ein: PID oder 0 = irgendeins; aus:
                                       PID des beendeten Kindes          */
    unsigned short rcab;            /* aus: Rueckgabewert, Bit 8 = vom
                                       System abgebrochen (wie QCHILDRC 1) */
};

#pragma pack(pop)

/* FAPI-Fehler -> OS/2-Fehlernummer fuer die OS/2-1.x-Schicht und
   apps/fapios2.h; allg fuer FAPI_ERROR. Die Tabelle selbst steht in
   include/fapi_err.h (eine fuer OS/2, Box und Win16) */
#include "fapi_err.h"
#define FAPI_OS2ERR(r, allg) FAPI_ERRCODE(r, allg, FERR_OS2)

#endif
