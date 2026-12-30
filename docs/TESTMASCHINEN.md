<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Testmaschinen und 86Box

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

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

86Box in der Umgebung (Erlaubnis des Nutzers, 12.11.2026): Quelltext
nach /tmp/claude-0/ref/86Box (git clone), gebaut ohne Qt: apt
libsdl2-dev libfreetype-dev libpng-dev libopenal-dev libslirp-dev
libsndfile1-dev libevdev-dev libxkbcommon-dev libzstd-dev, dann `cmake
-G Ninja -DQT=OFF -DSDL2=ON -DRTMIDI=OFF -DFLUIDSYNTH=OFF`, ninja (~10
min). ROMs aus github.com/86Box/roms als sparse checkout (nur
machines/<Board>, sound/creative, video/…, floppy, hdd, scsi; 13 MB).
Welche ROM-Verzeichnisse die Prüfskripte brauchen, und fertige Skripte für
86Box: `tests/durchsicht/README.md` (30.12.2026).
Testfalle (vom Nutzer, 21.11.2026): eine im 86Box-Manager geklonte VM
behält die MAC der RTL8139 – sie steht im EEPROM `nvr/nmc93cxx_eeprom_
rtl8139c_plus_1.nvr`, nicht in der cfg; der Klon bekam per DHCP dieselbe
IP. Nach dem Klonen (86Box zu) diese Datei löschen, 86Box legt sie mit
der MAC aus der cfg neu an.
Lauf unter `Xvfb :99` mit `86Box -P <vm-Ordner> -R <roms>`, 86box.cfg
im vm-Ordner (`vid_renderer = sdl_software`), Monitor-Befehle über
stdin (fifo: fddload, screenshot, hardreset, exit), Tasten mit
`xdotool key/type --window`, Bild mit `import -window root`. Nach dem
Start meldet das BIOS einen CMOS-Fehler -> F1. Nicht ins Repository.
Der Monitor der SDL-Fassung liest stdin nur, wenn stdin und stdout ein
Terminal sind: `tail -f fifo | script -qfc "86Box ..." /dev/null`
(09.12.2026). Start von Diskette auf `asus386` mit Platte am AHA-154xC:
das BIOS startet C: zuerst – für SETUP-Tests `bios_addr = 00000` beim
Adaptec (AHA154X.SYS findet die Platte trotzdem), Diskettentyp im CMOS
auf 1,44 MB stellen.
Erster Test: 486 PVI-4SP3 (`486sp3`, Award 07/22/94, kein PnP-BIOS),
16 MB, ET4000/W32p PCI, AWE32 PnP – ISA-PnP schaltet CTL0031 (220h/
330h/388h, IRQ 5, DMA 1/5), CTL2011 (IDE 168h/36Eh, IRQ 10), CTL7001
(200h) und CTL0021 (620h) ein, SB16.SYS findet „DSP 4.13 an 220h“.
Dabei gesehen: dieses Board (Intel 420TX) nutzt PCI-Mechanismus 2
(auch PCI/I-486SP3G, 420ZX; der Nutzer nimmt meist ASUS-Boards) –
inzwischen unterstützt, s. Busdienste; FM-Erkennung meldet auf der
AWE32 „OPL2“ (behoben, s. AWE). Tippen (Vorschlag des Nutzers): zuerst
`keyb us` (über typ.py mit deutscher Zuordnung: y/z vertauscht), danach
`xdotool type` direkt – alle Zeichen inkl. \ | * " kommen richtig an.
USB in 86Box (21.12.2026, `docs/USB.md`): `keyboard_type = usb_keyboard`
und `mouse_type = usb_mouse` hängen Tastatur und Maus an den ersten
USB-Controller (dann kommt keine Taste mehr über PS/2); Sticks mit
`[USB flash drives] usb_flash_01_fn/_port`, Anschlüsse über alle
Controller durchgezählt (P3B-F: 1–2 PIIX4-UHCI, 3–4 die Karte); OHCI-
Karte mit `usb_card = opti_82c861` im Abschnitt `[Ports (COM & LPT)]`
(`via_vt83c572` = UHCI). 86Box hat kein EHCI. `usb_keyboard_port`/
`usb_mouse_port` im selben Abschnitt wählen den Anschluss; hängt die
Tastatur an der Karte, sieht das BIOS sie nicht – vorher einmal mit
PS/2-Tastatur im Setup „Halt On: All but Keyboard“ speichern. COM1 mit
einem Skript verbinden (23.12.2026): `serial1_device = stdio`, Abschnitt
`[Virtual Console (COM) #1]` mit `mode = 3`, `command = <Skript>`,
`command_terminal = 0`; das Skript öffnet `$PTY`. Ein Plattenabbild nach
hartem Ende hat FAT[1] ohne Sauber-Bit – mtools dann mit
`MTOOLS_SKIP_CHECK=1`.

COM-Schnittstellen sind in neueren 86Box-Ständen eine eigene Karte
(21.12.2026): Boards ohne eingebaute (z. B. `asus386`) brauchen im
Abschnitt `[Ports (COM & LPT)]` `serial_board = ibm_at_serial_16450`
(Einstellungen, Anschlüsse), sonst gibt es weder COM1 noch COM2 und eine
serielle Maus (`mouse_type = msserial`) bleibt ohne Wirkung. Ältere
Konfigurationen werden beim Umstieg nicht ergänzt.

Untergrenze in 86Box (vom Nutzer, 15.11.2026): `86box/386dx.cfg` (ASUS
ISA-386C `asus386`, 386DX/40, 4 MB, 387, Cirrus GD5434 ISA, AHA-154xC
mit atdos-hd.img an ID 0, AWE32) und `86box/386sx.cfg` (`arb1374`,
386SX/40, 2 MB – für Digger braucht es dort 4 MB –, ET4000/W32i,
AHA-154xC). ROMs dafür lokal per sparse checkout (machines/asus386,
machines/arb1374). Beobachtungen des Nutzers auf dem 386: FAT32 mit
4 MB ist zäh (CHKDSK lange), XCOPY aus der Box auf die Platte langsam,
zwei Plattenaufträge gleichzeitig bringen ohne DMA nichts (PIO
lastet die CPU aus).
Obergrenze in 86Box (Konfiguration: `86box/p3bf.cfg`, vom Nutzer,
15.11.2026): ASUS P3B-F (`p3bf`),
Pentium II Deschutes 233 MHz, Dynarec, 256 MB, PS/2-Tastatur und -Maus,
S3 Trio3D/2X AGP (8 MB), Sound Blaster AWE32 (28 MB Karten-RAM),
Adaptec AHA-2944UW: ID 0 `atdos-hd.img` (130/16/63), ID 1 Spiele.vhd
(4158/16/63, ~2 GB), ID 2 OS.vhd (1219/16/63, ~600 MB), ID 5 ZIP 250,
ID 6 DVD/CD; zwei 2,88-MB-Diskettenlaufwerke; Netzwerk RTL8139C+ über
pcap am echten LAN des Nutzers (dort läuft sein Samba-AD) – damit
lassen sich DHCP, TCP/IP und später die Domäne direkt testen. Der C+
kennt neben dem Deskriptorbetrieb den klassischen 8139-Betrieb
(10ECh:8139h) – der Treiber nimmt den klassischen.
Lokale Kurzfassung `p3n` (09.12.2026 neu angelegt, für den 486-Weg des
Kernels): `p3bf` wie oben, aber 8 MB, AHA-154xC mit atdos-hd.img an ID 0
(statt AHA-2944UW), ohne Netz/CD; mit der Cirrus-Karte von `n386` hängt
das Video-BIOS, mit dem Trio3D/2X nicht. Nach frischem CMOS einmal F1
(„CMOS checksum error“). Startet in 86Box hier rund 3 min. Der Trio3D/2X
braucht `video/s3` in der ROM-Teilkopie (`git sparse-checkout add
video/s3`), sonst weicht 86Box mit einer Meldung aus und bleibt stehen
(sah aus wie ein BIOS-Hänger). Variante `pc` (09.12.2026): wie `p3n`,
dazu PCnet-PCI II über SLiRP (PCNET.SYS).

- Drucker an LPT1 (10.12.2026, Varianten `n386p`/`n386s` von `n386`):
  `[Ports (COM & LPT)]` `lpt1_enabled = 1`, `lpt1_device = pcl` bzw.
  `postscript`. 86Box schreibt den Auftrag 5 s nach dem letzten Zeichen
  nach `<VM>/printer/`. Der PCL-Drucker braucht GhostPCL (`libgpcl6`),
  der PostScript-Drucker Ghostscript (`libgs`, Ubuntu `libgs10`, macOS
  `brew install ghostscript` – 86Box sucht `/opt/homebrew/lib/libgs.dylib`
  bzw. `/usr/local/lib`); damit wird aus dem Auftrag eine PDF. Ohne die
  Bibliothek legt 86Box die rohe `.pcl`/`.ps` ab und zeigt beim Start
  einen Hinweis (in der Testumgebung per Mausklick wegklicken, sonst
  schluckt er die Tasten). GhostPCL gibt es als Paket meist nicht –
  für AT-DOS reicht der PostScript-Drucker: in der Systemsteuerung
  (Drucker) „AT-DOS PostScript-Drucker“ an LPT1 wählen.

- Nadeldrucker an LPT1 (26.12.2026): `lpt1_device = dot_matrix` und Abschnitt
  `[Generic ESC/P 2 Dot-Matrix Printer #1]` mit `language = 0` (Epson
  EX-1000, 9 Nadeln) oder `3` (ESC/P 2, 24 Nadeln) und `paper_size = 1`
  (A4). 86Box braucht dafür FreeType und legt jede Seite als PNG nach
  `<VM>/printer/`, eine Seite ohne Seitenvorschub erst nach einigen
  Sekunden Ruhe. Proprinter (IBM) kennt es nicht; dafür
  `tools/nadelbild.py --ibm`.

- Zweite Referenzmaschine: 286 mit 10–12 MHz für zeitgemäße Geschwindigkeit.
  Nutzer: SCAT mit 12 MHz in 86Box bootet AT-DOS schnell.

- Testplan DOS 6.0 (bis Phase 2; ab Phase 3 siehe „Testmaschinen 6.0“
  oben): Messmaschine 386SX mit 2 MB in 86Box, sonst gleiche
  Ausstattung wie der SCAT (ET4000, Adaptec, IDE, SB16), damit Ergebnisse
  vergleichbar sind; erste Phase auf 386SX (24 Adressleitungen, 16-MB-Grenze)
  und 386DX in 86Box, danach Umstieg auf 486DX. Build mit `cpu 386` / `-3`,
  damit keine 486-Befehle (`BSWAP`, `XADD`, `CMPXCHG`, `INVD`, `WBINVD`,
  `INVLPG`) hineinrutschen.

**PCMCIA** (86Box ab Ende Dezember 2026, geprüft 29.12.2026 mit 1489f06):
Abschnitt in der cfg, dazu `BASEDEV=PCMCIA.SYS /V` vor `IDE.SYS`:

    [PCMCIA]
    controller = pcic_pd6722
    socket_a = compactflash
    socket_a_cf_image = cf.img
    socket_b = te100pc16
    socket_b_net_type = slirp

Controller: `pcic_pd6722`, `pcic_vg469` (ISA), `pcic_pd6729` (PCI, P3B-F).
Karten: `compactflash` (Abbild wie eine IDE-Platte, z. B. 130/16/63),
`te100pc16` (NE2000-artig), `3c589d`, `apa1460` (eigener SCSI-Bus hinter
denen der SCSI-Karten: neben einer AHA-154x `hdd_02_scsi_location = 1:03`,
auch im zweiten Sockel). Für CF auf dem P3B-F im
BIOS einen der beiden IDE-Kanäle abschalten. Beim APM-Schlaf hält 86Box die
VM selbst an (`pause_on_sleep`, Vorgabe 1): erst danach **einmal** `pause`
im Monitor („Unpaused.“); ein zweites hält sie wieder an.
