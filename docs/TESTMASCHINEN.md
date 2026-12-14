<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Testmaschinen (5.x)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

- Schreiben auf dem SCAT bestätigt: IDE-Master, IDE-Slave und Adaptec,
  danach ScanDisk unter MS-DOS ohne Fehler. Alle Platten der Testmaschine
  sind Kopien, Schreiben ist überall erlaubt. Den Adaptec emuliert QEMU
  nicht – Änderungen an `AHA154X.SYS` nur in 86Box prüfbar.

Referenzmaschine in 86Box (Konfiguration: `86box/scat-286.cfg`): GW-286CT
GEAR, SCAT-Chipsatz (C&T 82C235), SCAT-BIOS 1.5.0, 286 mit 25 MHz (genauer
Interpreter, kein Dynarec; laut cfg des Nutzers, zeitweise auch 12 MHz
probiert), 287XL, 2 MB RAM (vom Nutzer von 16 MB auf zeitgemäße Werte für
1988/89 verkleinert; MEM: 1.664 KB), vier Everex EV-159 als EMS
(zusammen 11 MB, Ports 208h/218h, 258h/268h, 2A8h/2B8h, 2E8h; von DOS 5.0
nicht genutzt, erst für V86-Sitzungen in DOS 6.0 interessant), NE2000,
Tseng ET4000/W32i, Diskette A: 3,5" 1,44 MB, SCSI Adaptec AHA-154xC
(Port 334h, IRQ 11, DMA 6, BIOS C800h), Sound Blaster 16 (220h, MPU-401 330h,
IRQ 5, DMA 1/5, DSP 4.05), ROM-Karte mit IBM BASIC für Nachbauten bei
CC000h, Diskette B: 5,25" 1,2 MB. Mit 16 MB meldete das SCAT-BIOS
640 KB + 15232 KB erweitert (384 KB Shadow-RAM für System- und Video-BIOS).
Platten (Stand der cfg): IDE am Board, Master `atdos-hd.img` (130/16/63),
Slave 100 MB (776/8/33); am Adaptec SCSI-ID 6 CD-ROM (für Adaptec-Tests
hängt der Nutzer zeitweise eine SCSI-Platte an ID 0).

- Zweite Referenzmaschine: 286 mit 10–12 MHz für zeitgemäße Geschwindigkeit.
  Nutzer: SCAT mit 12 MHz in 86Box bootet AT-DOS schnell.

- 286 mit MR BIOS (`86box/mr286.cfg`, Maschine `mr286`, 286/25, 4 MB,
  ET4000/W32i, IDE 180/16/63): Ersatz für Plattenstarts, solange der
  SCAT der Testumgebung keine Platte im CMOS hat. Beim ersten Start
  „RTC Battery Discharged“ -> Taste -> Setup, Fixed-Disk: Typ 46,
  Felder mit Rücktaste leeren, Zahl tippen, Eingabe; F10 sichert. Die
  nvr-Datei danach als `mr286.nvr.ok` aufheben. ROM-Ordner
  `roms/machines/mr286` (sparse checkout). Geprüft 14.12.2026: Start
  von Platte und vom logischen Laufwerk (Bootsektoren 5.x).

- Testplan DOS 6.0: Messmaschine 386SX mit 2 MB in 86Box, sonst gleiche
  Ausstattung wie der SCAT (ET4000, Adaptec, IDE, SB16), damit Ergebnisse
  vergleichbar sind; erste Phase auf 386SX (24 Adressleitungen, 16-MB-Grenze)
  und 386DX in 86Box, danach Umstieg auf 486DX. Build mit `cpu 386` / `-3`,
  damit keine 486-Befehle (`BSWAP`, `XADD`, `CMPXCHG`, `INVD`, `WBINVD`,
  `INVLPG`) hineinrutschen.
