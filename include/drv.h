/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - Schnittstelle zwischen Kernel und Geraetetreibern
 *
 * Geraetetreiber sind Dateien (.SYS) im FX-Format mit gesetztem Flag
 * FX_FLAG_DRIVER. Sie laufen in Ring 0 mit eigenem Code- und Datensegment
 * und werden ueber DEVICE= in der CONFIG.SYS geladen.
 *
 * Kernel -> Treiber: Fernaufruf der Strategieroutine, DS = Treiberdaten,
 *                    ES:BX = Anforderung (struct drv_req), SS = Kernelstack.
 * Treiber -> Kernel: Fernaufruf von DevHlp (Adresse in der INIT-Anforderung),
 *                    AX = Funktion, BX/CX/DX = Argumente, Rueckgabe in AX.
 *
 * Das Treiberabbild beginnt mit struct drv_header.
 */
#ifndef DRV_H
#define DRV_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define DRV_SIG         "DRV1"

struct drv_header {
    char           sig[4];          /* "DRV1"                           */
    unsigned short strategy;        /* Einsprung (near, Treibersegment) */
};

#define DRV_INIT        0           /* Geraet suchen, Einheiten melden  */
#define DRV_READ        1           /* count Bloecke lesen (512, CD 2048 Bytes) */
#define DRV_WRITE       2           /* einen Block schreiben (nur 512); mit
                                       DRV_CNT_WMULTI count Bloecke */
#define DRV_FLUSH       3           /* Schreib-Cache aller Geraete leeren.
                                       Ab 6.8 zaehlt das Ergebnis: DRV_ERR_IO
                                       = Daten sind vielleicht nicht auf der
                                       Platte, lba = Bitmaske der Einheiten
                                       (0 = keine Angabe). Kennt die Platte
                                       den Befehl nicht: DRV_OK          */
#define DRV_AUDIO       4           /* Audio: ES:BX = struct aud_req     */
#define DRV_MEDIA       5           /* Wechselplatte: Medium da? -> status OK
                                       oder NOTREADY, count = 1 gewechselt
                                       (seit der letzten Frage), lba = Sektoren */

#define DRV_EJECT       6           /* Medium auswerfen (CD, ZIP, MO):
                                       START STOP UNIT mit LoEj -> OK,
                                       sonst ERR_CMD (kann es nicht)      */

#define DRV_DEINIT      7           /* Treiber wird entladen (DEVLOAD /U):
                                       Hardware anhalten, Interrupts der
                                       Karte aus -> DRV_OK; IRQ, Belegungen,
                                       Kernelsegmente und Speicher gibt der
                                       Kernel danach selbst frei. Wer den
                                       Befehl nicht kennt (DRV_ERR_CMD),
                                       bleibt geladen. */
#define DRV_SUSPEND     8           /* Energieverwaltung (6.6, APM): der
                                       Rechner schlaeft gleich - Karte
                                       anhalten, Interrupts der Karte aus,
                                       Busmaster stoppen -> DRV_OK       */
#define DRV_RESUME      9           /* nach dem Aufwachen: Geraet wieder
                                       einrichten (Register, Ringpuffer,
                                       Interrupt), als waere es eben
                                       zurueckgesetzt -> DRV_OK. Treiber,
                                       die beides nicht kennen
                                       (DRV_ERR_CMD), nennt POWER        */
#define DRV_IOCTL       10          /* FAPI_DEVIOCTL (6.6): struct drv_ioc,
                                       Puffer des Programms als Fernzeiger;
                                       nicht warten -> DRV_OK, DRV_ERR_CMD
                                       (unbekannt), DRV_ERR_NOTREADY      */
#define DRV_GFX         11          /* 6.6, an den Grafiktreiber
                                       (DH_GFXREG): unit = 1: Sitzung
                                       count - 1 steht vorn im VESA-Modus
                                       lba (Nummer), blocks[0] = Breite |
                                       Hoehe << 16, blocks[1] = Byte je
                                       Zeile | Bit << 16 - das BIOS hat
                                       den Modus eben eingestellt (eigene
                                       Zeitgebung, Zeiger herstellen);
                                       unit = 0: das Bild geht gleich weg
                                       (Wechsel, Text, Schlaf) - Zeiger
                                       aus; lba = 3 (6.9): als Naechstes
                                       stellt das BIOS einen anderen Modus
                                       ein - Eigenes an der Karte (DH_GFXLIN)
                                       zuruecknehmen. Nicht warten -> DRV_OK */
#define DRV_CDAUDIO     12          /* 6.6, CD-Audio (FAPI_CDAUDIO): count
                                       = CDA_* (fapi_abi.h), lba = a,
                                       blocks[0] = b, blocks[1] = Laenge
                                       der Daten (TOC, STATUS) in den
                                       Puffer -> DRV_OK, DRV_ERR_CMD (kein
                                       CD / kann es nicht), DRV_ERR_IO,
                                       DRV_ERR_NOTREADY. CDB baut
                                       drivers/cdaudio.h fuer alle        */
#define CDA_READ        0x80        /* 6.7, nur Kernel -> Treiber: lba =
                                       erster Rahmen, blocks[0] = Anzahl,
                                       blocks[1] = Anzahl * CDA_FRAME: roh
                                       nach buf_sel:buf_off/buf_phys
                                       (READ CD BEh, nur Audiospuren)     */
#define CDA_FRAME       2352        /* ein Rahmen = 1/75 s, 16 Bit stereo */
#define DRV_INFO        13          /* 6.6, DDI (docs/DDI.md): buf_sel:buf_off
                                       = struct drv_info (Ring-0-Zeiger,
                                       genullt), der Treiber fuellt so viel,
                                       wie er kennt -> DRV_OK. Der Kernel
                                       fragt einmal nach DRV_INIT und merkt
                                       es sich; nicht warten, keine Hardware
                                       anfassen. DRV_ERR_CMD: Treiber vor
                                       der DDI (Version 1 ohne Angaben)  */
#define DRV_MAXUNITS    8

#define DRV_OK          0
#define DRV_ERR_NODEV   1           /* kein Geraet gefunden             */
#define DRV_ERR_IO      2           /* Lese-/Schreibfehler              */
#define DRV_ERR_CMD     3           /* unbekannter Befehl               */
#define DRV_ERR_WP      4           /* schreibgeschuetzt                */
#define DRV_ERR_NOTREADY 5          /* kein Medium im Laufwerk (CD)     */
#define DRV_ERR_CHANGED 6           /* Medium gewechselt (Unit Attention):
                                       der Kernel haengt neu ein          */
#define DRV_BS_REMOVABLE 0x8000     /* INIT bsize: Wechselplatte (ZIP, MO):
                                       Einheit auch ohne Medium, DRV_MEDIA */
#define DRV_BS_HOTPLUG  0x0001      /* 6.6, mit DRV_BS_REMOVABLE: Geraet zum
                                       Einstecken (USB-Stick) - Buchstabe
                                       erst, wenn es steckt (hinter den
                                       festen Laufwerken), nach EJECT oder
                                       Abziehen wieder frei; Blockgroesse
                                       512. DRV_EJECT meldet das Geraet ab,
                                       bis es neu gesteckt wird.         */
#define DRV_BS_GROUP(n) ((n) << 12)  /* INIT bsize: Sperrgruppe 0-7 (Bits
                                       12-14) - Einheiten verschiedener
                                       Gruppen (IDE-Kanal, SCSI-Ziel) duerfen
                                       gleichzeitig im Treiber sein; der
                                       Treiber nimmt REQ nur beim Eintritt */

struct drv_req {
    unsigned char  cmd;
    unsigned char  unit;
    unsigned short status;          /* DRV_OK oder DRV_ERR_*            */
    unsigned long  lba;             /* READ/WRITE: Sektornummer;
                                       INIT: 0, Rueckgabe Hoechstzahl je
                                       Auftrag, wenn sie ueber 63 liegt
                                       (64-127, 6.10; in count steht dann
                                       weiter die fuer aeltere Kernel)   */
    unsigned long  buf_phys;        /* physische Adresse des Puffers    */
    unsigned short buf_off, buf_sel;    /* derselbe Puffer, Ring-0-Zeiger;
                                       INIT-Rueckgabe in buf_off (DRV_KEEP,
                                       dcrt0): Ende des Laufzeitteils, der
                                       Rest (ITEXT) wird freigegeben     */
    unsigned long  base;            /* INIT: lineare Basis des Treibers */
    unsigned short devhlp_off, devhlp_sel;  /* INIT: Einsprung DevHlp   */
    unsigned char  units;           /* INIT: Anzahl Einheiten (Rueckgabe) */
    unsigned char  count;           /* READ: Bloecke am Stueck (0 = 1);
                                       INIT: Rueckgabe Hoechstzahl je READ
                                       (0 = 1, alte Treiber) in den Bits
                                       0-5, dazu DRV_CNT_*                */
    unsigned long  blocks[DRV_MAXUNITS];    /* INIT: Sektoren je Einheit */
    unsigned short bsize[DRV_MAXUNITS];     /* INIT: Blockgroesse, 0 = 512 (CD: 2048) */
    char           args[81];        /* INIT: Argumente aus CONFIG.SYS   */
};

/* INIT-Rueckgabe in count: Faehigkeiten neben der Hoechstzahl */
#define DRV_BIGCNT      64          /* 6.10: INIT lba - 32 KB je Auftrag,
                                       fuer Busmaster ohne eigene Grenze  */
#define DRV_CNT_WMULTI  0x40        /* 6.6: WRITE nimmt count Bloecke (bis
                                       zur Hoechstzahl) wie READ; ohne das
                                       Bit schickt der Kernel je Block einen */
#define DRV_CNT_CDRUN   0x80        /* CD: Bloecke am Stueck lesen        */

/* DevHlp-Funktionen */
#define DH_BLKWRITE     34          /* 6.6, IFS-Module: BX = Blockgeraet, CX/DX =
                                       LBA unten/oben: DMA-Puffer -> Block
                                       -> AX = 0 ok, 1 = Fehler/schreibgesch. */
#define DH_ENTROPY      35          /* 6.6: BX = Bytes (DS des Treibers), CX =
                                       Anzahl: in den Entropie-Pool mischen
                                       (FAPI_RANDOM; VIORNG.SYS) -> AX = 0 */
#define DH_PAGES        36          /* 6.6: BX = 0: eine Seite holen (DX =
                                       unsigned long im DS <- Seitennummer,
                                       0 = keine; Cache gibt ab), 1: Seite
                                       *DX zurueckgeben, 2: DX = 3 x
                                       unsigned long <- RAM, frei,
                                       verfuegbar (KB) -> AX = 0 ok
                                       (VIOBAL.SYS). 6.9 (DDI 1.12): 3 =
                                       beschreiben, DX = 3 x unsigned long:
                                       Seite, Versatz | Laenge << 16 (nicht
                                       ueber 4096), Quelle als Fernzeiger
                                       (AWE64D.SYS) */
#define DH_GFXFG        37          /* 6.6: -> AX = Sitzung + 1, wenn die
                                       Sitzung des aufrufenden Tasks vorn
                                       ist und die Karte ihr Grafikbild
                                       haelt, sonst 0 (MGA.SYS: nur dann
                                       zeichnen); BX = 1: Sitzung + 1
                                       auch, wenn sie hinten liegt */
#define DH_GFXREG       38          /* 6.6: BX = 1: Treiber bekommt
                                       DRV_GFX bei jedem Wechsel eines
                                       VESA-Bildes (einer je System,
                                       der letzte gewinnt), 0: abmelden
                                       -> AX = 0 */
#define DH_TZ           39          /* 6.6, IFS-Module: BX = Puffer (DS des
                                       Treibers), CX = Groesse: Wert von TZ
                                       aus der Umgebung des aufrufenden
                                       Tasks (POSIX, wie SNTP) -> AX = Laenge,
                                       0 = keine TZ (Vorgabe Mitteleuropa) */
#define DH_BLKSYNC      40          /* 6.6, IFS-Module: BX = 0 verzoegert
                                       Geschriebenes aller Platten jetzt
                                       schreiben (Schranke fuer ein Journal,
                                       docs/EXT-SCHREIBEN.md); BX = 1 nur
                                       vergessen, welcher Sektor im DMA-
                                       Puffer steht (das Modul hat ihn
                                       selbst beschrieben) -> AX = 0;
                                       ab 6.8 BX = 2 | Geraet << 8, DX:CX =
                                       erster Sektor der Partition: ging dort
                                       seit der letzten Frage beim verzoeger-
                                       ten Schreiben etwas verloren? -> AX =
                                       1 ja (aeltere Kernel: immer 0)    */
#define DH_GFXMODE      41          /* 6.6, Grafiktreiber: BX = Tabelle
                                       struct gfx_xmode (DS des Treibers),
                                       CX = Anzahl (bis GFX_NXMODE): eigene
                                       VESA-Modi, die das BIOS nicht kennt.
                                       Programme sehen sie als Modus
                                       GFX_XMODE + i hinter denen des BIOS;
                                       der Kernel schaltet dafuer den
                                       Grundmodus ein, DRV_GFX meldet die
                                       Nummer GFX_XMODE + i, der Treiber
                                       stellt Zeitgebung und Zeilenlaenge
                                       um -> AX = 0                      */
#define DH_FPUEMU       42          /* 6.6, x87-Emulator (EMU387.SYS): BX =
                                       Einsprung im Treibercode (fern,
                                       dcrt0 fent0: ES:BX = struct
                                       emu_req), CX = EMU_* -> AX = 0
                                       angemeldet, 1 = es gibt einen 387,
                                       2 = schon einer da. Der Kernel ruft
                                       ihn bei jedem ESC-Befehl (#NM,
                                       MSW.EM) mit IF = 1; er darf ueber
                                       Seitenfehler schlafen. Nicht
                                       entladbar. */
#define DH_IDCREG       44          /* 6.7, Aufrufe zwischen Treibern (IDC,
                                       wie OS/2 AttachDD): BX = Name, 8
                                       Zeichen mit Leerzeichen (DS), CX =
                                       Einsprung im Treibercode (fent0..4)
                                       -> AX = 0, 1 = Name belegt/voll    */
#define DH_ATTACHDD     45          /* 6.7: BX = Name (8 Zeichen, DS), CX =
                                       struct idc_ent (DS) -> AX = 0 und
                                       ip/cs/ds gesetzt, 1 = unbekannt. Der
                                       Aufrufer ruft dann fern mit DS =
                                       ds, ES:BX = Struktur (usblib.h
                                       idc_call), Rueckgabe in AX         */
#define DH_POLL         46          /* 6.7: Nachlauf fuer Treiber: BX =
                                       Einsprung (fent0..4, ES:BX = struct
                                       net_run), CX = Abstand in Takten
                                       (1 = jeder Takt); BX = 0 meldet ab.
                                       Der Kernel ruft ihn aus dem
                                       Scheduler und aus dem Takt (wie den
                                       Netz-Nachlauf) auf eigenem Stapel,
                                       mit IF = 1; er darf NICHT schlafen
                                       (kein ProcBlock/Delay). -> AX = 0,
                                       1 = Tabelle voll                   */
#define DH_KBDEVENT     47          /* 6.7: Tastatur, die nicht am
                                       Tastaturcontroller haengt (USB-HID):
                                       BX = Scancode Satz 1, mit Vorsatz
                                       als E0xxh; 0 = nur abfragen. Geht
                                       wie IRQ 1 an Belegung, Sitzungs-
                                       wechsel und DOS-Boxen. -> AL = LEDs
                                       (1 Rollen, 2 Num, 4 Feststell), AH
                                       = Wiederholrate wie Befehl F3h     */
#define DH_VERSION      48          /* 6.7: BX = DHV_KERNEL -> AX = Version
                                       des Kernels wie DosGetVersion (Haupt
                                       << 8 | Neben * 10), DHV_DDI -> AX =
                                       DRV_VERSION des Kernels. Kernel vor
                                       6.7 kennen den Aufruf nicht und
                                       antworten wie auf jede unbekannte
                                       Nummer FFFFh. Geht schon in INIT und
                                       aus der Interruptroutine           */
#define DHV_KERNEL      0
#define DHV_DDI         1
#define DH_MEMERR       54          /* 6.9 (DDI 1.9): Treiber ueberwacht den
                                       Speicher (ECC.SYS). BX = Einsprung
                                       (fent0..4), 0 meldet ab. Der Kernel
                                       ruft ihn beim NMI, ES:BX = Platz fuer
                                       64 Zeichen: Rueckgabe 0 = Speicher in
                                       Ordnung, 1 = falsche Daten gelesen,
                                       Grund steht als Text dort - der Kernel
                                       haelt dann an, ohne den Platten-Cache
                                       zu schreiben. Findet der Treiber den
                                       Fehler selbst (Nachlauf), loest er
                                       INT 2 aus. -> AX = 0, 1 = belegt   */
#define DH_GFXMAP       55          /* 6.9 (DDI 1.10, vorlaeufig), Grafik-
                                       treiber: Selektor BX von DH_PHYSMAP
                                       (Register, kein Bus-Master!) fuer den
                                       Aufrufer einblenden, CX = Platz (0, 1)
                                       -> AX = Selektor seiner LDT, 0 = geht
                                       nicht (Sitzung hinten, kein VESA-Modus,
                                       Bild wird gesichert). Verlaesst die
                                       Sitzung den Vordergrund, legt der Kernel
                                       den Selektor auf unbenutzten Speicher
                                       mit Grenze FFFFh - bis zum naechsten
                                       DH_GFXMAP. BX = 0: beide zurueck, vor
                                       DH_PHYSFREE                        */
#define DH_GFXLIN       56          /* 6.9 (DDI 1.11, vorlaeufig), Grafik-
                                       treiber: die Karte kann linearen Bild-
                                       speicher, ihr BIOS (VBE 1.2) kennt nur
                                       das Fenster bei A0000h. DX:CX = Adresse,
                                       BX = Groesse in KB. Der Kernel meldet
                                       die Modi dann als linear; der Treiber
                                       schaltet ihn bei DRV_GFX unit = 1 mit
                                       Bit 14 in lba ein, bei unit = 0, lba = 3
                                       wieder aus -> AX = 0.
                                       BX = 0: abmelden -> AX = 1: geht nicht,
                                       eine Sitzung benutzt ihn (DRV_DEINIT
                                       dann ablehnen)                     */
#define DRV_VERSION     0x010E      /* dieser Kopfdatei: Haupt << 8 | Neben.
                                       Neben steigt mit jedem neuen DRV_*,
                                       DH_* oder Feld, Haupt nur bei einem
                                       Bruch (docs/DDI.md)                */
#define DH_CDDA         50          /* 6.7, IFS-Module: Audio-CD lesen (DDI
                                       1.2). BX Bits 0-7 = Blockgeraet;
                                       Bit 15: TOC (READ TOC Format 0, LBA)
                                       in den DMA-Puffer; sonst CX/DX =
                                       Rahmen unten/oben, Bit 14 = Haelfte:
                                       1176 Byte Ton in den DMA-Puffer,
                                       Bits 8-13 = Rahmen, die gleich
                                       danach kommen -> AX = 0 ok, 1 =
                                       Fehler, 2 = Laufwerk/Treiber kann
                                       es nicht                           */
#define CDDA_TOC        0x8000u
#define CDDA_HALF       0x4000u
struct idc_ent {                    /* DH_ATTACHDD                        */
    unsigned short ip, cs, ds;
};
#define EMU_FORCE       1           /* auch mit 387 (Test): Kernel schaltet
                                       ihn ab - fpu_ok 0, MSW.EM          */
#define EMU_NOBOX       2           /* DOS-Boxen nicht: dort ESC weiter
                                       ueberspringen (wie ohne Emulator)  */
struct emu_req {
    unsigned short status;          /* <- 0 weiter, 1 = Ausnahme 7 an das
                                       Programm (Box: ueberspringen)      */
    unsigned short flags;           /* EMR_*                              */
    unsigned short task;            /* Taskplatz                          */
    unsigned short regs_off, regs_sel;  /* Registerrahmen struct emu_regs */
    unsigned short st_off, st_sel;  /* Zustand des Tasks, 96 Byte (TD_FPU) */
    unsigned short vsel;            /* EMR_VM: Selektor auf linear 0 bis
                                       10FFEFh der Box                    */
};
#define EMR_VM          1           /* Befehl aus einer DOS-Box (V86)     */
#define EMR_NEW         2           /* erster Befehl des Tasks: FNINIT    */
struct emu_regs {                   /* start.asm exc7, unten zuerst       */
    unsigned short gs, fs, es, ds;  /* aus V86: 0, dann v* unten          */
    unsigned long  edi, esi, ebp, kesp, ebx, edx, ecx, eax;
    unsigned long  eip, cs, eflags; /* der Ausnahme                       */
    unsigned long  esp, ss;         /* Ring 3 bzw. V86                    */
    unsigned long  ves, vds, vfs, vgs;  /* nur aus V86                    */
};
#define GFX_XMODE       0x3E00u     /* erste Nummer eines Zusatzmodus     */
#define GFX_NXMODE      10          /* bis 6.8: 4, 6.9: 8                 */
struct gfx_xmode {
    unsigned short base;            /* VBE-Modus des BIOS als Grundlage
                                       (gleiche Farbtiefe); ab 6.9 auch 0:
                                       den sucht der Kernel               */
    unsigned short width, height, pitch;
    unsigned char  bpp;             /* 0 (ab 6.10): Platz ist leer        */
    unsigned char  res;
};
#define DH_PUTS         0           /* BX = Text (DS des Treibers) ins Startprotokoll */
#define DH_TICKS        1           /* -> AX = Systemtakt (100 Hz), untere 16 Bit */
#define DH_DELAY        2           /* BX = Takte warten                */
#define DH_BLKREAD      3           /* BX = Blockgeraet, CX = LBA unten, DX = LBA oben
                                       (6.7: BX Bits 8-15 = Bloecke, die gleich
                                       danach kommen; der Kernel liest sie voraus)
                                       -> Block im DMA-Puffer, AX = 0 ok   */
#define DH_BIOSDISK     4           /* BX = Platte 0/1 (BIOS 80h/81h), CX = Ziel
                                       (16 Byte, DS des Treibers) -> Tabelle
                                       hinter INT 41h/46h vom Start; AX = 0 ok,
                                       1 = BIOS kennt so viele Platten nicht */
#define DH_SETIRQ       5           /* BX = IRQ (3-15, nicht 6; | IRQ_SHARE:
                                       teilbar, bis 3 Treiber - jede Routine
                                       prueft ihr Geraet), CX = Einsprung
                                       im Treibercode (fern, endet mit RETF;
                                       dcrt0: irq_entry) -> AX = 0 ok,
                                       1 = belegt/ungueltig. Der Kernel ruft ihn
                                       mit DS = Treiberdaten, AX = IRQ, bei
                                       gesperrten Interrupts, und schickt danach
                                       das EOI an den PIC. */
#define IRQ_SHARE       0x100
#define DH_UNSETIRQ     6           /* BX = IRQ: wieder maskieren, freigeben */
#define DH_PROCBLOCK    7           /* BX = Ereignis (frei waehlbar, je Treiber
                                       eindeutig), CX = Frist in Takten (0 = keine).
                                       Mit CLI rufen, nachdem die Bedingung
                                       geprueft ist: der Task schlaeft, andere
                                       laufen weiter. Kehrt mit STI zurueck;
                                       AX = 0 geweckt, 1 = Frist abgelaufen */
#define DH_PROCRUN      8           /* BX = Ereignis: alle darauf schlafenden
                                       Tasks wecken (auch aus der Interrupt-
                                       routine) -> AX = Anzahl */
#define DH_MOUREG       9           /* BL = Anzahl Maustasten, BH = Art wie
                                       INT 33h 24h (1 Bus, 2 seriell, 3 InPort,
                                       4 PS/2; 0 = unbekannt), CX = IRQ: Maus anmelden.
                                       Ein Treiber ohne Blockgeraete meldet
                                       beim INIT units = 0 und DRV_OK */
#define DH_MOUEVENT     10          /* aus der Interruptroutine: BX = Tasten
                                       (MOU_* aus fapi_abi.h), CX = dx, DX = dy
                                       (Mickeys, vorzeichenbehaftet, dy > 0
                                       nach unten) */
#define DH_MOUEVENT2    52          /* 6.8 (DDI 1.5): wie DH_MOUEVENT, dazu im
                                       oberen Byte von BX die Rasten des
                                       Mausrads (vorzeichenbehaftet, > 0 = zum
                                       Benutzer hin, nach unten). Ein Kernel
                                       davor antwortet FFFFh und tut nichts.
                                       -> AX = 0, seit 6.10 (DDI 1.13, auch
                                       DH_MOUEVENT) MOUR_ABS, wenn die Sitzung
                                       vorn auch Stellen annimmt         */
#define DH_MOUABS       57          /* 6.10 (DDI 1.13), wie DH_MOUEVENT2 fuer
                                       Zeiger, die ihre Stelle nennen (virtuelle
                                       Maschine, Tablett): CX = x, DX = y, 0-
                                       FFFFh ueber das ganze Bild. -> AX = 0
                                       oder MOUR_REL: die Sitzung vorn (DOS-Box
                                       in Grafik) will Schritte, nur die Tasten
                                       wurden uebernommen                */
#define MOUR_REL        1
#define MOUR_ABS        2
#define DH_KBDLOCK      11          /* BX Bit 0 = 1: Tastatur-IRQ 1 maskieren
                                       (der Treiber spricht selbst mit dem
                                       Tastaturcontroller, z. B. PS/2-Maus
                                       erkennen), 0: freigeben; Takt laeuft
                                       weiter. Bit 1: AUX-Kanal (PS/2-Maus) ist
                                       an - IRQ 1 laesst Bytes mit Statusbit 5
                                       liegen (beim AT-Controller heisst das Bit
                                       etwas anderes, daher nur auf Ansage) */

#define DH_DMABUF       12          /* BX = Bytes: Puffer fuer ISA-DMA (ohne
                                       64-KB-Grenze, unter 16 MB), CX = 4 Byte
                                       im Treiber-DS fuer die physische
                                       Adresse -> AX = Selektor, 0 = keiner */
#define DH_AUDREG       13          /* Treiber ist das Audiogeraet (FAPI_AUDIO
                                       kommt als DRV_AUDIO an). BX = 0
                                       anmelden -> 0, 1 = ein anderer spielt
                                       gerade; BX = 1 (6.8) nur fragen: 1 =
                                       ein anderer Tontreiber ist gemeldet */
/* PCI (6.0): der Kernel durchsucht den Bus beim Start; loc = Bus << 8 |
   Geraet << 3 | Funktion. Ohne PCI liefern die Aufrufe FFFFh/1. */
#define DH_PCIFIND      14          /* BX = Hersteller, CX = Geraet (FFFFh =
                                       jedes), DX = n (0 = erstes) -> AX = loc,
                                       FFFFh = keins                     */
#define DH_PCICLASS     15          /* BX = Klasse << 8 | Unterklasse (FFh =
                                       jede), DX = n -> AX = loc, FFFFh   */
#define DH_PCIREAD      16          /* BX = loc, CX = Register (Doppelwort),
                                       DX = 4 Byte im Treiber-DS <- Wert
                                       -> AX = 0, 1 = kein PCI           */
#define DH_PCIWRITE     17          /* BX = loc, CX = Register | Groesse << 8
                                       (1, 2, 4 Byte), DX = 4 Byte im
                                       Treiber-DS mit dem Wert -> AX = 0  */
#define DH_CLAIM        18          /* BX = RES_*, CX = Anfang, DX = Laenge:
                                       Ports/DMA anmelden (Belegungsliste,
                                       MSD) -> AX = 0 ok, 1 = gehoert schon
                                       einem anderen Treiber, 2 = voll.
                                       IRQs traegt DH_SETIRQ selbst ein.
                                       Scheitert INIT, loescht der Kernel
                                       die Eintraege des Treibers.       */
#define RES_IO          1
#define RES_DMA         2
#define RES_IRQ         3
#define RES_MEM         4               /* seit DDI 1.3: Speicher unter 1 MB,
                                           Anfang als Segment, Laenge in
                                           Paragraphen                      */
#define RES_PCI         5               /* seit DDI 1.3: ganzes PCI-Geraet
                                           (Anfang = loc, Laenge 1), wenn es
                                           keine Ports hat: haelt nur eine
                                           zweite Zeile desselben Treibers ab,
                                           MSD und DEVMGR zeigen es nicht   */
#define DH_CPTAB        21          /* IFS-Module: BX = 0 -> Selektor, 1 -> Offset
                                       der Unicode-Tabelle der aktiven Codepage
                                       (80h-FFh, 128 Worte); Selektor 0 = CP437 */
#define DH_UNINOTE      20          /* IFS-Module: BX = Name (CP437, im DS),
                                       CX = derselbe Name als UCS-2 (je
                                       Zeichen ein Wort), DX = Laenge in
                                       Zeichen. Der Kernel merkt sich das
                                       Original fuer den laufenden Task
                                       (Kopien auf FAT bekommen es) -> 0 */
#define DH_PHYSMAP      22          /* BX = Bytes (0 = 64 KB), CX/DX = physische
                                       Adresse unten/oben: Register eines
                                       Geraets (PCI-Speicher-BAR) ohne Cache
                                       einblenden -> AX = Selektor, 0 = kein
                                       Platz (32 Seiten fuer alle Treiber).
                                       Gilt in jedem Adressraum, auch in der
                                       Interruptroutine. DEVLOAD /U gibt es
                                       frei. */
#define DH_PHYSFREE     51          /* BX = Selektor von DH_PHYSMAP: wieder
                                       ausblenden (seit DDI 1.3), z. B. bei
                                       der Suche nach einer Karte -> AX = 0,
                                       1 = gehoert dem Treiber nicht.
                                       Danach nicht mehr benutzen.       */
#define DH_KLOG         31          /* BX = Text (DS des Treibers), CX = Laenge:
                                       nur ins Protokoll (DMESG), nicht auf
                                       den Bildschirm - auch aus dem IRQ.
                                       Seit 6.8: beginnt der Text mit "<n>",
                                       ist n die Stufe (0-7 wie Linux: 3
                                       Fehler, 4 Warnung, 6 Hinweis)      */
#define DH_KSEG         19          /* BX = Bytes (0 = 64 KB): Kernelsegment
                                       ohne DMA-Bedingung (genullt), z. B.
                                       Tabellen -> AX = Selektor, 0 = keiner
                                       (die GDT-Plaetze sind knapp: NKSEG) */

/* Audio (DRV_AUDIO): der Kernel waehlt, wessen Ton zu hoeren ist, der
   Treiber spielt einen Datenstrom */
struct aud_req {
    unsigned char  cmd;             /* DRV_AUDIO                        */
    unsigned char  fn;              /* AR_*                             */
    unsigned short status;          /* DRV_OK oder DRV_ERR_*            */
    unsigned short a1, a2, a3;
    unsigned short sel, off, len;   /* WRITE/INFO: Puffer des Programms */
    unsigned short result;
};
/* DRV_INFO: wer der Treiber ist und was er kann. Neues nur hinten, size
   sagt, wie viel der Treiber kennt (DDI-Regeln, docs/DDI.md). */
struct drv_info {
    unsigned short version;         /* DRVI_VERSION                     */
    unsigned short size;            /* gelieferte Byte                  */
    unsigned char  cls;             /* DRVC_*                           */
    unsigned char  bus;             /* DRVB_*                           */
    unsigned short caps;            /* DRVF_*                           */
    char           desc[32];        /* "Adaptec AHA-154x", mit 0         */
    unsigned short io;              /* Basisport, 0 = keiner/MMIO       */
    unsigned char  irq;             /* 0 = Abfragebetrieb               */
    unsigned char  dma;             /* ISA-DMA-Kanal, FFh = keiner      */
    unsigned short pci;             /* PCI-Ort (Bus << 8 | Geraet << 3 |
                                       Funktion), FFFFh = kein PCI       */
};
#define DRVI_VERSION    0x0100      /* 1.0                              */
#define DRVC_OTHER      0
#define DRVC_DISK       1           /* Blockgeraete (Platte, CD, USB)    */
#define DRVC_NET        2
#define DRVC_DISPLAY    3
#define DRVC_AUDIO      4
#define DRVC_INPUT      5
#define DRVC_SERIAL     6           /* serielle Anschluesse (6.7)         */
#define DRVC_PRINTER    7           /* Drucker (6.9)                      */
#define DRVB_OTHER      0
#define DRVB_ISA        1
#define DRVB_PCI        2           /* auch VirtIO                      */
#define DRVB_USB        3
#define DRVF_IRQ        0x0001      /* arbeitet mit Interrupt            */
#define DRVF_DMA        0x0002      /* Busmaster oder ISA-DMA            */
#define DRVF_FLUSH      0x0004      /* DRV_FLUSH                        */
#define DRVF_MEDIA      0x0008      /* DRV_MEDIA                        */
#define DRVF_EJECT      0x0010      /* DRV_EJECT                        */
#define DRVF_CDAUDIO    0x0020      /* DRV_CDAUDIO                      */
#define DRVF_SUSPEND    0x0040      /* DRV_SUSPEND/DRV_RESUME           */
#define DRVF_DEINIT     0x0080      /* DRV_DEINIT (DEVLOAD /U)          */
#define DRVF_IOCTL      0x0100      /* DRV_IOCTL                        */

struct drv_ioc {
    unsigned char  cmd;             /* DRV_IOCTL                        */
    unsigned char  fn;              /* Funktion (je Treiber)            */
    unsigned short status;          /* DRV_OK oder DRV_ERR_*            */
    unsigned short len;             /* Puffergroesse -> Ergebnis        */
    unsigned short off, sel;        /* Puffer des Programms             */
};

#define AR_CHECK        0           /* a1 = Rate, a2 = Kanaele, a3 = Bits: geht das? */
#define AR_START        1           /* Format einstellen (Wiedergabe beginnt mit
                                       den ersten Daten)                 */
#define AR_WRITE        2           /* sel:off, len -> result = Bytes; wartet,
                                       bis Platz im Puffer ist           */
#define AR_DRAIN        3           /* warten, bis alles gespielt ist    */
#define AR_STOP         4           /* sofort aufhoeren                  */
#define AR_MIXER        5           /* a1 = AUDMIX_*, a2 = 0-100 / FFFFh -> result */
#define AR_INFO         6           /* sel:off <- Name der Karte (64 Byte) */
#define AR_CAPS         7           /* -> result = AUDCAP_*              */
#define AR_FMWRITE      8           /* sel:off = struct fapi_fmreg[], len = Anzahl */
#define AR_FMRESET      9           /* OPL stumm und auf Null            */
#define AR_MIDIWRITE    10          /* sel:off, len Bytes an den MPU-401 */
#define AR_MIDIRESET    11          /* alle Noten aus, Controller zurueck */
#define AR_AWE          12          /* sel:off, len = struct fapi_awecmd + Daten */
#define AR_RECSTART     13          /* Aufnahme: a1 Rate, a2 Kanaele, a3 Bits
                                       (| AUD_SMALL); beendet Wiedergabe */
#define AR_READ         14          /* sel:off, len -> result = Bytes (wartet
                                       auf den ersten vollen Abschnitt)  */
#define AR_RECSTOP      15          /* -> result = verlorene Abschnitte  */
/* MIDI-Eingang (6.8, nur wenn AR_CAPS AUDCAP_MIDIIN meldet) */
#define AR_MIDIIN       16          /* a1 = 1 Empfang an (Puffer leer), 0 aus
                                       -> result = verlorene Bytes       */
#define AR_MIDIREAD     17          /* sel:off, len -> result = Bytes; wartet
                                       nie (0 = nichts da)               */

#pragma pack(pop)

#endif
