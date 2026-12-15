<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Leitlinien, Ideen und Zeitlinie

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- Aktueller Fahrplan bis 7.0 (15.12.2026): `docs/FAHRPLAN.md`.

- **Fahrplan nach 6.0** (abgearbeitet; Vorschlag, Durchsicht der Pläne 15.11.2026; die
  Stelle der GUI und von 5.4 entscheidet der Nutzer): 6.1 Loop-
  Laufwerke + Auslagerungsdatei (Entscheidung des Nutzers: vor
  DoubleSpace) + DriveSpace, fat.c-Zustand je Operation (LOOP-DBLSPACE.md,
  BIGLOCK.md); 6.2 Netzwerk, Sperren je Objekt; 6.3 VirtIO (AHCI vorher erledigt), SMB/Domäne,
  `klock` entfällt; 5.4 = 5.x mit DEVLOAD; GUI/Win16 (GUI-WIN16.md)
  Stufe 0 erst nach Klärung der offenen Entwurfsfragen dort (gemeinsame
  LDT, große LDT auf 5.x, Ring 2); `DOCS=`/`DESKTOP=` (SYSTEM-DATEN.md)
  jederzeit als kleiner Schritt. Offene Punkte stehen je Dokument unter
  „Offene Punkte“/„Offene Entwurfsfragen“.

- **Prozessoren der 6.x-Linie** (Entscheidung des Nutzers, 09.12.2026,
  nach seiner Frage, ob eine eigene 386- und danach eine finale 16-Bit-
  Fassung für den 486 Sinn ergäben): keine eigene 386-Zwischenversion –
  das ist `main` seit 6.6 (Programme als 386-Code, Rechenkerne mit 32-Bit-
  Registern); keine dritte Build-Linie für den 486. Die 6.x bleibt eine
  Linie mit Mindestanforderung 386; der Kernel erkennt den 486 beim Start
  (AC-Flag) und nimmt dann die schnelleren Wege (zuerst INVLPG statt CR3
  neu laden, `docs/KERNEL.md`), weitere nur, wenn sie in 86Box messbar
  etwas bringen. 486-Befehle nur hinter dieser Prüfung, immer mit einem
  386-Weg daneben. Die letzte 6.x ist die finale 16-Bit-Version vor 7.0;
  erst 7.0 darf den 486 voraussetzen (offen bis zur Planung von 7.0).

- Laufwerkszugriffe asynchron statt synchron (andere Tasks laufen weiter)

- Idee „AT-DOS 5.1“ (vom Nutzer zurückgestellt, DOS-Boxen in 6.0 gehen
  vor): Kompatibilitätsbox wie bei OS/2 1.x – eine einzelne
  Real-Mode-DOS-Sitzung unter 640 KB (z. B. MS-DOS 6 von der SCSI-Platte),
  Rückweg in den Real Mode per CPU-Reset mit Shutdown-Code im CMOS, Box im
  Hintergrund eingefroren. Erweiterung der Zeitlinie (Spezifikation sieht
  Altkompatibilität erst mit DOS 6.0/V86 vor).
  Entwurf (mit dem Nutzer, noch nicht begonnen): DOS in der Box ist das
  FreeDOS-Abbild wie in 6.0 (Vorschlag des Nutzers) – Festplatten sieht
  die Box nicht, A: = Abbild über einen INT-13h-Haken, AT-DOS-Laufwerke
  über den Redirector (INT 2Fh -> INT E0h); jeder Aufruf ist ein Ausflug
  in den PM (hin per LMSW, zurück per CPU-Reset/Dreifachfehler).
  Entscheidung des Nutzers: läuft 5.1 auf einem 386 oder höher, darf der
  Rückweg die schnelle 386-Variante nehmen (PE löschen; kleines Stück
  386-Code mit Laufzeitprüfung, sonst Reset). Dafür zieht der Kernel
  über 1 MB (`PROTECTONLY=NO`, `RMSIZE=` wie OS/2 1.x), 0–640 KB gehört
  der Box, kein Speichertausch. FreeDOS-Kern braucht einen 8086/286-Bau.
  AT-DOS steht vorerst, solange die Box vorn ist (später je Takt kurz
  weiter wie OS/2 1.0). Offen: Zweig/Version (5.1 auf `5.x`?).

- Codesegmente zwischen Instanzen desselben Programms teilen (FX-Kopf muss
  Code und Daten getrennt beschreiben)

- Hardware-Zeitraum DOS 6.0 (Entscheidung des Nutzers): Die Zeitlinie muss
  nicht genau stimmen. Obergrenze, bis zu der DOS laufen muss: das Board des
  Nutzers **ASUS P3B-F** (i440BX, PIIX4E, Slot 1, Pentium II/III, AGP, USB,
  APM/ACPI, bis 1 GB SDRAM, Super-I/O W83977EF; in 86Box als `p3bf`).
  Folgen für 6.0: Speicher per E820h bis 1 GB (Bitmap in 4-KB-Seiten:
  32 KB; Anheben auf 2 GB und mehr – Entscheidung des Nutzers – nach
  hinten, erst wenn das Wichtige durch ist: bis 2 GB wachsen nur Bitmap
  und Seitentabellen, darüber stößt der Kernel-Alias ab 80000000h an,
  dann Fenster statt voller Spiegelung bzw. 7.0; XMS der Boxen bekommt
  trotzdem gleich die 32-Bit-Funktionen 88h/89h/8Fh); PIIX4-IDE im Kompatibilitätsmodus wie heute, dazu Busmaster-DMA
  (SFF-8038i/UDMA); Partitionen über 2 GB -> FAT32 ist Pflicht
  (Entscheidung des Nutzers, wegen des Austauschs mit Windows 95/98),
  im Kernel neben FAT12/16 inkl. VFAT-Namen lesen; AGP-Grafik mit VBE 2.0/3.0 und
  linearem Bildspeicher oberhalb 16 MB (über Seitentabellen/Selektoren);
  Tastatur/Maus an USB über die Legacy-Emulation des BIOS (sieht aus wie
  Port 60h/64h), eigener USB-Stack (UHCI) seit 6.6 für USB-Sticks
  (`UHCI.SYS`, 11.12.2026; Tastatur/Maus weiter über das BIOS); Ausschalten über
  die 16-Bit-Protected-Mode-Schnittstelle von APM 1.2 (passt zum 16-Bit-
  Kernel, ACPI wäre zu groß); Warteschleifen immer über den PIT messen, nie
  über Befehlszählen (Pentium III ist hunderte Male schneller als der 286).
  Dazu PCI, 53C8xx, VESA VBE 1.2/2.0.
  Test des Nutzers: AT-DOS 5.0 läuft auf dem P3B-F in 86Box (IDE, Diskette,
  Tastatur, Sitzungen); nur der PCI-SCSI-Controller NCR 53C8xx wird nicht
  erkannt – erwartet, dafür gibt es noch keinen Treiber (`NCR8XX.SYS`, 6.0).

- DOS-Sitzungen in DOS 6.0 wie OS/2 2.x (MVDM), Wunsch des Nutzers:
  jede Sitzung eine eigene V86-Maschine (1 MB + HMA, präemptiv, geschützt –
  ein Absturz trifft nur die Sitzung); virtuelle Gerätetreiber (VDDs) für
  Bildschirm, Tastatur, Maus, COM/LPT, Zeitgeber, DMA fangen Ports und
  Speicher ab; eingebautes DOS in der Box, das Dateizugriffe an den Kernel
  weiterreicht (alle AT-DOS-Laufwerke sichtbar, auch FAT32/IFS, für DOS-
  Programme als 8.3); DOS-Einstellungen je Sitzung (EMS/XMS/DPMI_MEMORY_
  LIMIT, DOS_HIGH/UMB, IDLE_SENSITIVITY gegen Warteschleifen, VIDEO_
  RETRACE_EMULATION, HW_TIMER, COM_HOLD …), EMS/XMS/DPMI vom Kernel statt
  EMM386/HIMEM in der Box; „bestimmte DOS-Version“ wie VMB: echtes DOS
  (MS-DOS 6, FreeDOS) aus einem Disketten-/Plattenabbild in einer Sitzung
  starten; Windows 3.1 in einer Sitzung (WIN-OS/2-Weg), später seamless.

- Gedankenspiel des Nutzers (nicht beschlossen, nur festgehalten):
  grafische Oberfläche als **Presentation Manager nach OS/2 1.x**
  (Schnittstelle Win*/Gpi* nach Petzold „Programming the OS/2
  Presentation Manager“ 1989 und IBM PM Programming Reference, beide frei
  als PDF; EDM/2-Wiki), aber mit der **Optik und Startoberfläche von
  Windows 3.x**: Systemfarben/-bilder wie 3.1 (graue 3D-Knöpfe, blaue
  Titelleiste), Programm-Manager (Gruppen als MDI-Fenster, Symbole,
  Taskliste Strg+Esc) und Dateimanager als eigene PM-Programme darüber.
  Grundlage heute schon da: VESA mit linearem Bildspeicher für FAPI,
  Maus, Sitzungen, präemptiv. Reizvoll: schnittstellengleich mit OS/2 1.x
  + NE-Lader + DLL-Namen (PMWIN, PMGPI, DOSCALLS) -> echte OS/2-1.x-PM-
  Programme. Win16 ließe sich darauf setzen (wie Odin/WIN-OS/2 seamless):
  USER/GDI (eigen oder Wine mit einem PM-Treiber statt x11drv) bilden
  Fenster und Zeichnen auf PM ab (Ursprung oben links -> unten links,
  Nachrichten, DC -> Presentation Space); Win16-Programme sind 16-Bit-NE
  und passen direkt zum Kernel. Grafiktreiber unter dem PM: zuerst
  **VGA** 640×480×16 (läuft auf allen Maschinen, auch dem 286; ET4000 und
  Cirrus haben im BIOS kein VBE 2.0 mit linearem Bildspeicher), VESA
  dort, wo es da ist. Erste Karte mit eigenem beschleunigtem Treiber:
  **S3 Trio3D** (86C365, Wunsch des Nutzers: höchste Priorität; am
  P3B-F, VBE 2.0 mit linearem Bildspeicher, 2D-Engine der S3-Familie mit
  Trio64-kompatiblen Registern – Rechteck füllen, BitBLT, Linien, Ports
  oder MMIO –, Hardware-Mauszeiger; nur in 86Box testbar, QEMU hat keine
  S3). Danach **Cirrus 54xx** (gute Datenbücher, einfache BitBLT-
  Einheit, QEMU emuliert eine GD5446 `-vga cirrus`), dann ET4000/W32.
  Die ISA-Karten kann der Nutzer in 86Box zwischen den Maschinen
  tauschen; S3-ISA-Chips (801/805/911/924/928) teilen die 2D-Engine mit
  der Trio3D. Nachschlagewerke: Datenblätter, Linux/X.Org-Treiber (GPL,
  Herkunft vermerken), 86Box für das Registerverhalten.

- Win16, Optionen (noch nicht entschieden): 1. echtes Windows 3.1 in
  einer DOS-Sitzung (kommt mit den Sitzungen, braucht Windows-Lizenz);
  2. eigenes Win16-Teilsystem auf Basis von Wine (krnl386/user/gdi, wie
  otvdm/winevdm): Win16-Programme sind 16-Bit-PM (NE-Format) und passen
  direkt zum Kernel – NE-Lader legt die Segmente in die LDT, kein V86,
  keine Emulation; Aufwand ist USER/GDI auf einer eigenen Grafikschicht,
  die auch ein Win32-Teilsystem (Wine, 7.0) bräuchte; LGPL als abgegrenzter
  Teil; 3. ReactOS nur als Nachschlagewerk (NTVDM für DOS, WOW unfertig).
  Vorschlag: erst 1, dann 2 als eigenes Vorhaben zusammen mit Win32.

- Grafik in DOS 6.0: Video-BIOS/VESA über eine V86-Umgebung für Moduswechsel
  (allgemeiner VESA-Treiber), Spezialtreiber je Chip (ET4000 usw.) für Tempo.
  DOS-Boxen brauchen einen virtuellen Bildschirm wie VDD (Windows 3.0) bzw.
  VVGA (OS/2 2.0): Hintergrund-Box schreibt per Seitentabelle in einen
  Schatten bei A0000h–BFFFFh, VGA-Ports 3C0h–3DFh über die I/O-Bitmap
  abfangen, Kartenzustand beim Umschalten sichern/herstellen (SVGA-Erweiterungen
  je Chip). Grafik-Boxen im Hintergrund notfalls einfrieren (wie OS/2 2.0 anfangs).

- Reihenfolge nach dem ESDI-Test (abgestimmt mit dem Nutzer): 1. 43/50
  Textzeilen mit `MODE` (erledigt), 2. EDIT fertig (SIG_SHUTDOWN-Nachfrage,
  Dateiliste – erledigt), 3. Treiber mit Interrupt (DevHlp SetIRQ; IDE
  und AHA154X erledigt, Diskette offen), 4. `MOUSE.SYS`,
  danach der ISA-Bereich für 5.0 (Entscheidung des Nutzers): ISA-SCSI
  (NCR 53C400/Trantor T130B, evtl. AHA-1520/AIC-6360) und VGA-Grafik
  wie OS/2 1.x – Standardmodi (12h 640×480×16, 13h 320×200×256) direkt
  über die VGA-Register (kein BIOS im Protected Mode), FAPI-Zugang zum
  Bildspeicher für das Vordergrundprogramm (wie `VioGetPhysBuf`), beim
  Sitzungswechsel sichern oder Programm einfrieren. PCI (53C8xx) und
  VESA bleiben bei 6.0. Später: FDISK, DISKCOPY, SUBST, UNDELETE usw.,
  lange Namen auf FAT, dann 5.1.

- UEFI (Entscheidung des Nutzers: ab 7.0, mit dem 32-Bit-Kernel): Lader wechselt aus Long Mode in den 32-Bit-
  Protected-Mode. Ersatz für alles, was heute im Real Mode vom BIOS kommt
  (Speicherkarte, Plattenparameter, Zeichensätze, Vorladen von CONFIG.SYS)
  über UEFI-Dienste vor ExitBootServices. Nötig: Konsole im GOP-Framebuffer
  (oberhalb 16 MB, kein B8000h), AHCI/NVMe statt IDE, xHCI/USB-Tastatur
  (oft keine PS/2-Emulation), APIC/HPET, falls PIC/PIT fehlen. 6.0 (Ziel
  P3B-F, hat noch BIOS) braucht UEFI nicht; bis dahin laufen Boards mit
  CSM (bis ~2020) und VMs.

- Mehrsprachige Programme (Wunsch des Nutzers, für später, noch nicht
  begonnen): wie FreeDOS (Kitten/`NLSPATH`, `LANG=`) – Programme bringen
  ihre Meldungen in Deutsch und Englisch mit, gewählt über `LANG=DE|EN`
  (Systemumgebung, z. B. per `SET LANG=EN` in CONFIG.SYS; Vorgabe DE,
  sinnvoll auch aus COUNTRY= abgeleitet). Entwurf zum Abstimmen: Texte
  je Programm als Katalogdatei (`\DOS\NLS\NAME.DE`/`.EN`, Zeilen
  `Satz.Nr:Text` wie Kitten) mit deutschem Rückfall im Programm, oder
  beide Sprachen fest im Programm (kostet DGROUP – CMD, UFAT, FDISK
  sind knapp). Kernelmeldungen (Startzeilen, Fehler) zuletzt, dort ist
  DGROUP voll. Zuerst klären: Kitten-Format übernehmen (FreeDOS-Kataloge
  der Box nutzen schon NLSPATH/LANG=DE), welche Programme zuerst.
