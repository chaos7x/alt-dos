<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Versionen und Freigaben

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

Versionsnummer an einer Stelle (10.12.2026, Wunsch des Nutzers): die
Datei `VERSION` im Stamm (eine Zeile `X.Y` oder `X.Y.Z`). build.sh prüft
die Form und erzeugt `build/atver.h` (`ATDOS_VER` „6.6“, `ATDOS_OEM`
„ATDOS6.6“ auf 8 Zeichen, `ATDOS_FAPI` 063Ch) und `build/atver.inc`
(NASM); `include/fapi_abi.h` setzt `FAPI_VERSION` daraus,
`tools/mkhpfs.py` liest `ATDOS_OEM` aus der Umgebung. Für eine neue
Version (auch X.Y.1 auf einem Freigabezweig) genügt es, `VERSION` zu
ändern; die dritte Stelle ändert `FAPI_VERSION` nicht (wie bei 5.3.1
und 6.5.1). Vorher waren es 16 Dateien (cbca925). In QEMU geprüft: VER
„AT-DOS 6.6 … FAPI-Version 6.60“, Bootsektoren und HPFS-OEM unverändert.

AT-DOS 6.7 (seit 22.12.2026 auf `main`, Entscheidung des Nutzers): `6.6` ist
eingefroren und bekommt nur noch Fehlerbehebungen, `VERSION` auf `main`
steht auf 6.7 (`FAPI_VERSION` 0646h, OEM „ATDOS6.7“). Die CI baut aus
`main` weiter nur die Vorabversion `latest`; die Releases hängen am
Zweignamen, nicht an `VERSION` – `v6.7` gibt es erst mit eigenem Zweig und
Freigabe, `test-6.6` kommt nur aus `6.6`. Seit 24.12.2026 auch GPT-Platten
samt Start auf BIOS-PCs (`docs/WERKZEUGE.md` „GPT“).

Zweige seit 01.01.2027 (entschieden am selben Tag): `main` ist die 32-Bit-Linie
7.x, die 16-Bit-Linie ab dem 386 liegt auf `6.x` (angelegt aus `main` f17fb625),
die für den 286 weiter auf `5.x`. Laufende Bauten: `latest` (7.x), `latest-6.x`
(6.x), `v5.x` (5.x). „Neueste Version“ auf GitHub bleibt die freigegebene 6.x, bis
die 7.x reif ist. Ältere Texte hier meinen mit „`main`“ die 6.x.

AT-DOS 6.10 (seit 31.12.2026 auf `main`, seit 01.01.2027 auf `6.x`, die 6.9 hat ihren eigenen Zweig):
`VERSION` auf `main` steht auf 6.10 (`FAPI_VERSION` 0664h, OEM „ATDOS610“, der
Punkt passt nicht in die acht Zeichen). VER zeigt dazu „FAPI-Version 6.100“.
Testlauf vor der Freigabe, begonnen am 01.01.2027 (Build 3604): 86Box 386DX/40 mit 4 MB
und P3B-F (Start, Kopieren, CHKDSK, DOOM 1.9 mit Ton, DOS-Grafik im Fenster mit Ton,
ReelMagic, Medienplayer), Setup von acht Disketten auf FAT und von CD auf HPFS (QEMU),
Aktualisieren von CD (VMware Fusion): kein Fehler. Dazu in QEMU ohne Abweichung: 21
Reihen Win16 und 11 Reihen Win32 gegen die Sollwerte, OS/2-Schicht, CMD, DOS-Box,
Grafik im Fenster, Tasks und Sitzungen. Zweiter Teil am 02.01.2027: Netz und
Netzlaufwerke (auch verschlüsselt, mit Trennung), USB-Sticks an allen vier
Host-Treibern, alle Plattencontroller der VMs mit eingestreuten Fehlern, Zubehör und
Hilfe (QEMU); Grafiktreiber MGA, S3, S3VIRGE, CIRRUS, MACH64 und W32 (86Box P3B-F,
Bilder gleich); Win16, Win32, OS/2, DOS-Box, Oberfläche und Netz in Nephrite, das
Segmentgrenzen prüft. Einziger Fund: abgeschnittener Text im Suchdialog der Kartei
(behoben). Aus dem Alltag in VMware Fusion kam ein Kernel-Halt beim Beenden eines
Programms, dessen Dateien noch zu schließen waren (behoben, `docs/FAPI-IPC.md`
„Ende“). Vorgesehen: `docs/FAHRPLAN.md` „6.10“. Schon auf `main`:
- Freie Maus unter VMware, QEMU und Proxmox (`docs/TREIBER.md` „Freie Maus“;
  geprüft in QEMU, nicht in VMware).
- `DosGetModName(0, b)` nennt auch FX-Programmen ihren eigenen Pfad.
- Medienplayer `PLAYER.EXE` statt Medienwiedergabe `MEDIA.EXE`: Filme (MPEG-1, DivX 3,
  alte AVI-Formate), Musik, MIDI, Audio-CD (`docs/MEDIEN.md`).
- Bilddekoder aus libavcodec mit MP4, MOV, MKV und WebM (`docs/CODEC-AVV.md`), nur auf
  der Setup-CD; H.264, HEVC und andere mit laufenden Patenten nur im eigenen Bau.
  Der Kernel sichert dafür die SSE-Register.
- FAPI32-Programme der 7.x (Text und Fenster) starten unverändert (`docs/FAPI32S.md`).
- SCSI-Controller von QEMU, Proxmox und VMware: `PVSCSI.SYS`, `MPTSCSI.SYS`,
  `MEGASAS.SYS` (`MPTSCSI.SYS` auch in 6.9 und 5.9); die Setup-CD startet auch von einem CD-Laufwerk an einem
  PCI-SCSI-Controller (das auch in 6.9 und 6.8.3; `docs/TREIBER.md`; geprüft in QEMU, nicht in VMware).
- NVMe-Platten: `NVME.SYS` samt Setup und Start über das BIOS (`docs/TREIBER.md`;
  geprüft in QEMU).
- HPFS bis 64 GB statt 32 GB (FORMAT, CHKDSK, UGROW, SETUP; auch in 6.9; `docs/HPFS-NTFS.md`).
- Gastagent für Proxmox/QEMU: Uhr stellen, Laufwerke anzeigen, Cache vor einer
  Sicherung schreiben, SETUP trägt ihn ein (`docs/TREIBER.md` „Gastagent in
  der 6.10“; geprüft in QEMU).
- USB 3: `XHCI.SYS` für neuere Rechner, VMware und Proxmox (`docs/USB.md`; geprüft in QEMU).
- EMS in der DOS-Box auch ohne freie 64-KB-Lücke (VMware): der Seitenrahmen liegt dann
  über Karten-ROMs, `EMS_FRAME_LOCATION=C800` bis `E000` (`docs/DOSBOX.md`; geprüft in
  QEMU und 86Box, nicht in VMware).
- DOS-Spiele im Fenster: 320×200 mit 256 Farben und CGA, mit Maus und Ton
  (`docs/DOSBOX.md` „Grafik im Fenster“; geprüft in QEMU und 86Box).

AT-DOS 6.9 (28. bis 31.12.2026 auf `main`, seitdem Zweig `6.9`):
`VERSION` steht dort auf 6.9 (`FAPI_VERSION` 065Ah, OEM „ATDOS6.9“).
Fehlerbehebungen für 6.8 weiter auf `main`, auf Wort des Nutzers per
`cherry-pick -x` auf `6.8`. Vorgesehen: `docs/FAHRPLAN.md` „6.9“.
**Fertig** (Testfassung und Freigabe am 31.12.2026): Zweig `6.9` = Stand der
Freigabe, eingefroren; ein Push dorthin baut per CI das Release `v6.9` (neueste,
löscht `test-6.9`), `v6.8.3` bleibt stehen. Text: `docs/releases/6.9.md`.
**6.9.1 ist fertig** (Testfassung und Freigabe am 01.01.2027, zusammen mit
5.9.1), Zweig `6.9`: 6.9 plus die Fehlerbehebungen in `TCPIP.SYS`
(f17fb625, ohne die Teile für SACK und große Ringe; `docs/NETZWERK.md`
„Durchsicht von TCPIP.SYS“) und die Meldung von PowerPoint 4 nach der
Kurzübersicht (4acd550c). Ein Push auf `6.9` baut das Release
`v6.9.1` neu (neueste), `v6.9` bleibt daneben stehen. Quellen wie Testfassung
Build 3589 (68da5286), danach nur CI und Doku. Weitere Korrekturen erst auf
Wort des Nutzers als 6.9.2. Text: `docs/releases/6.9.1.md`.
Geprüft in QEMU (reine Programmlogik): gestörte und 6.000 zufällige Rahmen,
12 MB vom und zum Netzlaufwerk, 1,5 MB mit 1 % Verlust (gleich schnell wie
6.9), Dateien gleich; `winexec.c` wie Windows 3.11, R_MSG und R_DLG 0 ungeklärt.
Letzter Testlauf der 6.9 (31.12.2026, Stand 007d9c86, Build 3332):
- QEMU, Setup-CD auf FAT32, HPFS und ext3, acht Disketten auf FAT16 mit 8 MB,
  Update von 6.8.1 und 6.7.1 (alle Dateien wie im Bau, eigene Zeilen in
  CONFIG.SYS und AUTOEXEC.CMD erhalten), Prüfung nach hartem Ausschalten.
- Win16: alle Reihen 0 ungeklärt (ohne Arial, Times und Courier, die Fälle dazu
  ausgelassen); Win32s und OS/2 wie die Sollwerte.
- Office 4.2c von CD eingerichtet: Word mit eingebetteter Excel-Tabelle, Excel
  und PowerPoint, jeweils getippt und gespeichert.
- Prüfskripte aus `tests/durchsicht` (24 Läufe: CMD, Werkzeuge, Netz, SMB, SFTP,
  Oberfläche, DOS-Box, Kernel, Packer, FAT, ext, HPFS, FDISK) ohne Befund.
- 86Box: P3B-F (Setup-CD), 486/33 mit 16 MB, AHA-2940U, Matrox Millennium II und
  AWE32 (Setup-CD samt Zusatz-Tools), 386DX/40 mit 4 MB, AHA-154xC und Cirrus
  (acht Disketten); jeweils Oberfläche und DOS-Box.
- Behoben: Cremetöne bei 256 Farben, langsamer erster Start auf ext3.
Zweiter Lauf mit allem, was danach dazukam (31.12.2026, Build 3480 und, mit der
Korrektur der Kurzübersicht von PowerPoint, Build 3488 = 0c6998d7; mit der
des gelbgrünen Desktops Build 3493 = 3a2bf8f4, dort Win16-Reihen, Farbtiefen,
Update von CD und P3B-F wiederholt):
- Prüfskripte aus `tests/durchsicht` (20 Läufe) und HPFS mit 60 und 64 GB ohne
  Befund; Win16-Reihen ohne ungeklärte Abweichung, Win32s und OS/2 wie zuvor.
- Setup in QEMU: von CD auf HPFS, acht Disketten auf FAT16, Update von 6.8.3;
  `MPTSCSI.SYS` mit zwei Platten und CD; HPFS kurz nach dem Kopieren hart
  ausgeschaltet (0 Fehler, Prüfung beim nächsten Start).
- 86Box: P3B-F, 386DX/40 mit 4 MB und 386SX/40 mit 2 MB (Kopieren, CHKDSK, auf
  dem SX auch DOS-Box und Oberfläche); auf dem P3B-F mit AWE32 WAV, MP3, FLAC,
  Vorbis, AAC, WMA und Opus.
- VMware Fusion: Aktualisieren einer 5.9 auf die 6.9 (Build 3474), Word läuft;
  PowerPoint bei 256 Farben ohne gelbgrünen Hintergrund (Build 3493).
Bekannt, in der 6.9.1 behoben: falsche Meldung von PowerPoint 4 nach dem
Beenden der Kurzübersicht (auf `main` 4acd550c).
Seit 28.12.2026 setzen die Treiber hängende Platten, Netzkarten und
Diskettencontroller zurück und wiederholen (Abgleich mit Linux 6.12, Pakete B
bis D, F, G und I: `docs/TREIBER.md` „Wenn ein Laufwerk hängt oder Fehler
meldet“, `docs/NETZWERK.md` „Wenn eine Karte nicht mehr sendet“).
Dazu Paket H: meldet der Chipsatz einen Speicherfehler, den ECC nicht
berichtigen kann, hält das System an, bevor falsche Daten auf die Platte
kommen (`docs/TREIBER.md` „ECC-Speicher“).
Seit 29.12.2026 lassen sich Win16-Programme getrennt von der Oberfläche
ausführen, je Programm mit einem Haken wie bei Windows NT oder für alle mit
`SET WIN16PROC=1` (Vorgabe aus, vorher als Versuch 6.99 geplant,
`docs/ZWEI-PROZESSE.md`).
Seit 30.12.2026 belegt eine DOS-Box ihre 640 KB erst bei Benutzung (mit
COMMAND.COM 252 statt 756 KB, `docs/DOSBOX.md`).
Seit 30.12.2026 gibt es Treiber für Soundkarten am PCI-Bus: `ES137X.SYS`,
`AC97.SYS`, `HDA.SYS`, `CMI8X38.SYS`, `SOLO1.SYS`, `AWE64D.SYS`,
`AU8830.SYS` und `YMF7XX.SYS` (Yamaha nur in 86Box, echte Karten brauchen
Yamahas Mikrocode; `docs/TREIBER.md` „Soundkarten am PCI-Bus“).
Am selben Tag: die Lautstärken aus MIXER und Systemsteuerung bleiben über den
Neustart erhalten (`docs/MULTIMEDIA.md` „Lautstärke merken“).
Ebenfalls seit 29.12.2026 ist `PCMCIA.SYS` in 86Box geprüft (vorher nur nach
Datenblatt); CompactFlash-Karten nimmt `IDE.SYS` jetzt auch im einfachen
IDE-Adapter an (`docs/TREIBER.md` „PCMCIA“). SETUP findet den Controller
selbst, dazu laufen die Netzkarte 3Com 3C589 und die SCSI-Karte Adaptec
APA-1460.
Fehler aus einer Durchsicht der Quellen (29.12.2026, auch in 6.8.2,
Win16 und `FAPI_SEEK` auch in 5.8.1; dort gibt es weder DEM noch Threads,
97288f6b, a974cc53, d905fb0b, 41dfaf81): Die DOS-Box verwechselte zwei Dateien,
deren Pfade denselben Hashwert hatten, und kürzte zu lange Verzeichnisse
beim Suchen und Löschen (`docs/DOSKERN.md`); fünf Fehler rund um Dateien
unter Win16 (`docs/GUI-WIN16.md` „Dateien, Sperren und Programmende“);
Dateizeiger und Pipes mehrerer Threads in OS/2-Programmen
(`docs/OS2-1X.md`); `FAPI_SEEK` prüfte die Adresse des Ergebnisses nur auf
Lesen.

Access 2.0 (30.12.2026, vom Nutzer gemeldet, Build 3145, auch in 6.8.2 und
5.8.1): „Anzahl der MS-DOS-Dateisperrungen überschritten“ beim Laden der
Add-Ins, Folge von d905fb0b – die Sperrtabelle mit 32 Plätzen meldet seitdem,
wenn sie voll ist. Sie wächst jetzt bis 2.048 Sperren (`docs/GUI-WIN16.md`
„Dateien, Sperren und Programmende“). Geprüft in QEMU mit R_FIL (auch 4 MB);
mit Access selbst nur beim Nutzer.

„Anzeige“ in der Systemsteuerung (30.12.2026, vom Nutzer gemeldet, auch in
6.8.2 und 5.8.1): der Bildschirm wurde beim Öffnen für Sekunden schwarz, weil
die Modi der Karte erst dann abgefragt wurden (6.x: Hunderte BIOS-Aufrufe,
bei denen eine Matrox nichts zeigt; 5.x: die Modi werden dabei probeweise
eingestellt). Die Oberfläche fragt jetzt schon beim Start, der Kernel merkt
sich die Liste (`docs/TREIBER.md`, Matrox, Nachtrag 30.12.2026).

Hinweis „Für DOS-Programme fehlt noch BOXCODE.BIN“ am Ende von SETUP
(30.12.2026, vom Nutzer gemeldet, auch in 6.8.2; 5.8 nicht betroffen): er war
falsch, SETUP kopiert die Datei gleich nach `SYS`. Geprüft in QEMU von der
Setup-CD (FAT neu und aktualisiert, HPFS), DOS-Box danach in Ordnung.

Lange Pfade beim Öffnen aus der Oberfläche (30.12.2026, vom Nutzer gemeldet:
MP3 in einem tiefen Ordner, 163 Zeichen; auch in 6.8.2 und 5.8.1): ein Programm
bekommt höchstens 127 Zeichen, der Rest samt Endung fehlte ohne Meldung.
WinExec wechselt dann in das Verzeichnis der Datei und übergibt nur den Namen
(`docs/GUI-NATIV.md` „Dateien“). Dazu waren die Puffer für Dateinamen in MCI,
Schreibprogramm, Kalender, Terminal, Makro- und Klangrecorder nur 128 Zeichen
lang, und fünf Programme nahmen vom Namen in der Befehlszeile nur den Teil bis
zum ersten Leerzeichen. Geprüft in QEMU.

Zweite Durchsicht nach gewöhnlichen Fehlern (29.12.2026, auf Wort des Nutzers
auch in 6.8.2 und 5.8.1; alle stecken auch in 6.8.1 und 5.8), dazu rund
360 Aufrufe der Textwerkzeuge mit Linux verglichen, geprüft in QEMU:
- Datenverlust: `MOVE /Y A A`, `MOVE A .` und `MOVE` mit fehlender Quelle
  löschten das vorhandene Ziel, `COPY A+B A` leerte A, SED und PATCH kürzten
  Zeilen über 1.023 Zeichen, PATCH schrieb bei einem kaputten Abschnitt die
  halb gepatchte Datei.
- Falsche Ergebnisse: `IF EXIST` (Verzeichnis mit `NUL`, Platzhalter, offene
  Dateien), `FOR %%F … DO X > %%F.TXT` schrieb in eine Datei namens
  `%F.TXT`, GREP und FIND zählten ab Zeile 655.360 falsch und übersahen
  Treffer weit rechts in langen Zeilen, DIFF hielt lange Zeilen für gleich,
  die sich erst hinten unterscheiden, `DlgDirSelectComboBox` gab
  Verzeichnisse und Laufwerke mit Klammern zurück.
- Hänger: XCOPY fragte in Stapeldateien nach, obwohl das Ziel eine Datei ist;
  SEQ lief am Ende des Zahlenbereichs endlos. Mehrere Pipes kurz
  hintereinander, deren hinterer Befehl sofort endet: „Keine Pipe mehr
  frei“, der Befehl fiel aus; CMD wartet jetzt bis 5 s.
- Schreibfehler (volle Diskette) melden jetzt auch SED, PATCH, UNIQ, TEE und
  der Registry-Dienst; TOUCH legte bei falschen Schaltern Dateien an.
Einzelheiten: `docs/WERKZEUGE.md` „Durchsicht 29.12.2026“.

Dritter Teil derselben Durchsicht (30.12.2026: DPMI, getrennter
Win16-Prozess, neue Grafik-, Ton-, USB- und Netztreiber, PCMCIA, IDE,
NetBIOS und Nachrichten):

- Aufnahme (`audlib.h`): überholte die Karte einen langsamen Leser mitten im
  Kopieren, fehlte danach ein weiterer Abschnitt, ohne gezählt zu werden.
- PCMCIA.SYS: die Meldung zu einer Modemkarte oder einer unbekannten Kartenart
  war länger als ihr Puffer und überschrieb Daten des Treibers.
- NETBIOS.EXE: mit mehr als 27 Namen passte die Antwort auf `nbtstat -A` nicht
  in ihren Puffer; jetzt höchstens 26, wie in ein Paket von 576 Byte passen.
- POPUP: nach einem vorübergehenden Fehler gab es seinen Mailslot verloren und
  bekam bis zum Neustart keine Nachrichten mehr.
- DPMI 0508h: scheiterte das Einblenden unterwegs, blieben die schon
  eingeblendeten Geräteseiten im Hintergrund sichtbar.
- 3C509/3C589: gesendete Rahmen werden auch auf echten Karten gezählt; diese
  melden nur Fehler. VIA Rhine: Sendeeinträge mit Bit 15 wie Linux und BSD.
- WSS-Chips: der Regler für die Aufnahme stellt nicht mehr auf Mikrofon um
  (nur 7.x, 6.x nimmt immer das Mikrofon).

Geprüft: 86Box P3B-F (Aufnahme SB16 mit schnellem und langsamem Leser, 3C509B,
3C589D im PCMCIA-Schacht, VT6102), QEMU (Knotenstatus, Nachrichten in einem
und mehreren Teilen, POPUP). Die Pufferüberläufe, das verlorene Wettrennen und
0508h sind am Code nachgewiesen, nicht ausgelöst.

Teil 4 (30.12.2026), Grafiktreiber Matrox, Cirrus, ATI, Tseng und S3 ViRGE:
lehnt `MGA.SYS`/`MGA.GDR` eine Auftragsliste mittendrin ab, wartet `DDI_SYNC`
jetzt trotzdem auf die Aufträge davor; vorher durfte die CPU zugleich mit der
Karte in den Bildspeicher schreiben. Die Oberfläche schickt keine solchen
Listen, im Alltag war es nicht zu sehen. In 6.8 betraf es auch `S3VIRGE.SYS`
und `MACH64.SYS`. 86Box P3B-F mit einem Prüfbau, der jede Liste am Ende
ablehnt (Millennium 6.9 und 6.8, Trio3D/2X und Rage Pro 6.8): vorher lief die
Karte bei Matrox und S3 fast immer noch, nachher nie; bei der Rage Pro war sie
auch vorher immer schon fertig.

Teil 5 (30.12.2026), SCSI- und VirtIO-Treiber, Funde:
- `VIOBLK.SYS`, `VIOSCSI.SYS`: stand der Wirt länger still als die Frist (10 s
  bzw. 30 s), blieb der abgelaufene Auftrag in der Warteschlange. Seine späte
  Antwort galt dann für den nächsten Auftrag, ab da war alles um einen
  verschoben: falsche Daten, beide FATs zerstört, COPY meldete Erfolg. Jetzt
  wird das Gerät nach einer Fristüberschreitung zurückgesetzt und der Auftrag
  wiederholt (`vio_restart` in `drivers/virtio.h`), Frist jetzt bei beiden 30 s.
- Kernel: ein Auftrag je Laufwerk hatte nur 28 Byte, CD-Befehle (`blk_cmd`)
  schreiben aber 34. Sie änderten Einheit, Status und Sektornummer im Auftrag
  des nächsten Laufwerks; wiederholte dessen Treiber gerade einen Befehl, traf
  der die falsche Platte oder den falschen Sektor. `DRQ_SIZE` ist jetzt 36, der
  Übersetzer prüft es.
- CD-Audio an `AIC7XXX.SYS`, `IDE.SYS`, `AHCI.SYS`: der zweite Versuch schickte
  den Befehl, den inzwischen ein anderes Laufwerk gebaut hatte.
- `NCR5380.SYS`: blieb ein Byte mitten in den Daten hängen, gab das Laufwerk
  den Bus nie mehr frei, jeder weitere Zugriff scheiterte bis zum Neustart.
  Jetzt Bus-Reset und Wiederholung.
- `AHA1740.SYS`: ein READ/WRITE mit zu wenig Daten galt als gut.
- FDISK nennt NTFS-Partitionen, Reversi nimmt die Stufe „Experte“ an (beides
  Hinweise aus der 7.x).

Geprüft: QEMU (VirtIO 0.9 und 1.0, Wirt 14 und 36 s angehalten, alt und neu),
86Box P3B-F mit AHA-2940U, T130B und Audio-CDs an SCSI und IDE, alt und neu mit
Prüfbauten, die den ersten CD-Versuch bzw. ein Byte scheitern lassen; AIR 54TDP
mit AHA-1740 (nur der Normalfall, zu kurze Übertragungen kennt 86Box nicht).
Bei AHCI und IDE ist der zweite Versuch am Code nachgewiesen.

Teil 6 (30.12.2026), Dateisysteme im Kernel (`fat.c`, `blkmnt.c`, `floppy.c`,
`werr.c`, `dncache.c`), Funde, alle in `fat.c`:
- Diskette: scheiterte das Schreiben der letzten Spur eines DosWrite, meldete
  der Aufruf Erfolg. COPY sagte „1 Datei(en) kopiert“, die Datei war kaputt.
- Eine offene Datei ließ sich über ihren Kurznamen (`LANGER~1.TXT`) löschen
  oder umbenennen, ihre Cluster waren dann frei. DOS-Programme kennen nur den
  Kurznamen. Jetzt „wird benutzt“ (`fat_same`).
- `MOVE "Langer Ordner" LANGER~1\U\X` schob einen Ordner in sich selbst, sein
  ganzer Inhalt war weg. Jetzt ein Fehler.
- Datenträger voll, lange Namen in `EA DATA. SF`: ein halber Satz blieb stehen,
  alle späteren langen Namen gingen verloren; MD ließ einen Ordner zurück,
  dessen Cluster frei war.
- `LONGNAMES=` wirkte nicht auf Platten aus `BASEDEV=` (sie sind vor der Zeile
  eingehängt), und mit `VFAT` waren Namen in `EA DATA. SF` nicht mehr zu sehen. Jetzt
  gilt die Zeile überall (`fat_lfncfg`), ein Laufwerk mit `EA DATA. SF` bleibt
  dabei.
- Eine Datei über 4 GB hinaus verlängern überschrieb ihren Anfang.
- Ab 999 ähnlichen langen Namen in einem Ordner bekamen alle weiteren denselben
  Kurznamen. Jetzt danach `NAxxxx~n` mit Prüfzahl wie NT.
- Namen, die mit dem Zeichen E5h beginnen (CP437 „σ“, CP850 „Õ“), waren gleich
  nach dem Anlegen unsichtbar. Jetzt steht dort 05h wie bei MS-DOS.
- Beschädigte Laufwerke: ein Ordner mit unmöglichem Startcluster schrieb außer-
  halb der Partition, eine Kette im Kreis hielt das System an, RD löschte einen
  Ordner, dessen Inhalt nicht lesbar war.

`blkmnt.c` liegt jetzt in KTEXT4 (KTEXT2 war voll). Geprüft in QEMU, alt und neu
nebeneinander, mit Schreib- und Lesefehlern aus `blkdebug`, danach `fsck.fat`.

Teil 7 (30.12.2026), Dateisystem-Module (`HPFS.IFS`, `EXT.IFS`, `EXFAT.IFS`,
`ISO9660.IFS`), `modfs.c`, `ufs.c`, `loop.c`. Funde:
- HPFS, Laufwerk fast voll: brauchte ein Eintrag mehr Platz im Verzeichnisbaum,
  als frei war, verschwanden Dateien aus dem Ordner bzw. beim MOVE die Datei
  selbst (im Test 5 von 20), dazu verlorene Sektoren. Jetzt wird der Platz
  vorher geholt (`reserve`), und scheitert es, bleibt alles, wie es war.
- HPFS: RD eines Ordners mit erweiterten Attributen (Ordner aus OS/2) ließ deren
  Sektoren belegt; ein Lesefehler wurde als „gibt es nicht“ gemerkt; `.profile`
  hieß in der DOS-Box „.“ (Kurzname fehlte, bei ext und exFAT für `.a`).
- ext2, mehr als zwei Partitionen: das zuerst beschriebene Laufwerk war danach bis
  zum Neustart schreibgeschützt und galt beim nächsten Start als nicht sauber
  (`own_is`).
- ext3: LABEL ging beim Herunterfahren verloren (stand nur im Journalpuffer).
- ext2/ext3 voll: MD und das Anlegen einer Datei ließen einen Inode ohne Namen
  zurück, Anhängen an eine Datei einen belegten Block ohne Datei.
- ext2/ext3: REN auf den Namen eines anderen harten Links derselben Datei legte
  zwei gleiche Einträge an. Jetzt „existiert bereits“.
- ext2/ext3 und CD: nach dem Setzen von Datum und Uhrzeit über das Handle
  (`DosSetFileInfo`) scheiterte das Weiterlesen derselben Datei. CDs lehnen es
  jetzt ab.
- CD mit langen Namen: `ABC~1.TXT` konnte `abc defghi.txt` öffnen statt der Datei
  mit diesem Kurznamen.
- exFAT mit Schreibteil (`EXFAT_RW`, nicht in den Abbildern): Löschen einer Datei
  über 4 GB gab nur einen Teil frei; solche Dateien sind jetzt nur lesbar.

`modfs.c`, `ufs.c` und `loop.c` ohne Fund. Geprüft in QEMU, bis auf den
Lesefehler und exFAT alt und neu nebeneinander, danach `hpfsck.py`, `e2fsck -fn`,
`fsck.exfat -n`; dazu CONVERT FAT ↔ HPFS und XCOPY hin und zurück.

Teil 8 (30.12.2026), Prüfprogramme (`UFAT`, `UFAT32`, `UHPFS`, `UEXT`, `UEXFAT`
mit CHKDSK, FORMAT, CONVERT, DEFRAG, UNDELETE) und `UGROW`. Funde:
- `CHKDSK /F` auf FAT und FAT32: war ein Sektor eines Ordners nicht lesbar oder
  waren Ordner mehr als 24 Ebenen tief, galt alles darunter als verloren und wurde
  freigegeben. Jetzt sucht CHKDSK dann nicht nach Verlorenem und sagt es; die
  Tiefe reicht bis 64. exFAT (`EXFAT_RW`) ebenso.
- `CHKDSK /F` auf FAT: im Kreis laufende Ordnerketten und ungültige
  Unterordner wurden gemeldet, aber nie behoben; mehr als 64 verwaiste
  Namensketten galten als entfernt, waren es aber nicht.
- HPFS: `CHKDSK /F` gab die bei FORMAT gefundenen fehlerhaften Sektoren wieder
  frei; CONVERT FAT nach HPFS und zurück vergaß sie auch. Datei mit mehr Platz als
  Größe (Strom weg beim Kopieren) wurde nie behoben, das Laufwerk bei jedem Start
  geprüft; jetzt wird der Rest frei (`bt_trim`).
- HPFS nach FAT: erweiterte Attribute von Ordnern gingen ohne Meldung verloren.
- FAT nach ext2/ext3: fiel die letzte, zu kurze Blockgruppe weg, stimmte die Zahl
  der Inodes nicht, `e2fsck` lehnte das Ergebnis ab.
- ext2/ext3 nach FAT brach bei Namen wie `x1Q` und `x20` ab (gleiche Prüfzahl).
- ext3 mit beschädigtem Journal und einem weiteren Fehler: der Journal-Inode war
  gelöscht, der Superblock verlangte ihn noch. Beschädigter letzter Eintrag eines
  Ordners mit weniger als 12 Byte Rest wurde nie repariert.
- Verzögerte Schreibfehler: FORMAT meldete Erfolg, obwohl Sektoren nicht
  geschrieben wurden, CONVERT, SYS und UGROW fragten auch nicht danach; CONVERT prüft jetzt vor dem letzten Schritt.
- DEFRAG auf FAT mit querverbundenen Dateien konnte Cluster verschieben, die zwei
  Dateien gehören; jetzt erst `CHKDSK /F`. Lange Namen: mehr als 1.024 Ordner bei
  `CONVERT /LFN:EA`; Dateien knapp unter 4 GB in mehreren Umwandlungen.

Geprüft in QEMU: Reparatur, Lese- und Schreibfehler (`blkdebug`), CONVERT und
DEFRAG alt gegen neu, danach alle Richtungen von CONVERT, `/GROW` für FAT, HPFS
und ext, Inhalte verglichen, `fsck.fat`, `hpfsck.py` (prüft jetzt auch die
Schadliste) und `e2fsck -fn` sauber. Schreibfehler nur bei FORMAT
nachgestellt. Nicht nachgestellt: exFAT, lost+found mit
Index, letztes HPFS-Band unter vier Sektoren.

Teil 9 (30.12.2026), Kernel: Tasks, Sperren, Handles, Signale (`kernel.c`, erste
Hälfte). Funde:
- Strg+C traf in einer Sitzung das Programm mit dem kleinsten Platz. Lief dort
  ein losgelöstes (DETACH, Dienst aus `RUN=`), endete dieses und das Programm im
  Vordergrund lief weiter, oder es geschah gar nichts. `do_break` übergeht jetzt
  Programme ohne Konsole.
- Lasen zwei Sitzungen zugleich Zeilen von der Tastatur (`COPY CON`, `SORT`),
  teilten sie sich einen Puffer: aus „hallo welt“ wurde „abcdefwelt“.
- Wurde die Datei eines laufenden Programms durch eine gleich große ersetzt, lief
  der nächste Start mit dem alten Code und den neuen Daten. Der geteilte Code
  wird jetzt auch an einer Summe über den Code erkannt (`code_sum`). Endete der
  letzte Benutzer, während ein Start auf Speicher wartete, war der Code frei.
- `SUBST X: /D` ließ das gemerkte Verzeichnis stehen, es galt für das nächste
  Ziel weiter. `RD` und `MOVE` lassen das Ziel eines SUBST jetzt stehen.
- Gemerkte Verzeichnisse anderer Laufwerke (vier Plätze je Programm): der Stamm
  belegt keinen mehr, und beim Wechsel fiel das gerade gesuchte heraus.
- `SET` benutzte ohne Kernelsperre den Puffer, in dem ein anderes Programm
  seinen Pfad hielt (`FAPI_SETENV`). Beim Starten galten Umgebung und DETACH über
  gemeinsame Variablen, während der Aufruf schlief (`exec_new`).
- DOS-Box: eine geparkte Box konnte bei Speichermangel aufgegeben werden, während
  das nächste Programm sie gerade übernahm; `BOX_PARK` schloss Dateien ohne Sperre.
- `DosOpenDisk` mit `DRV_OPEN_TABLE` hob beim Schließen fremde
  Laufwerkssperren derselben Platte auf; JOIN, EJECT und das Sperren eines
  Laufwerks hielten eine ganze Platte für das Laufwerk gleicher Nummer.

Geprüft in QEMU: Strg+C, Eingabe in zwei Sitzungen, ersetztes Programm, SUBST und
gemerkte Verzeichnisse alt gegen neu; danach DOS-Box mit Umleitung, Pipe und
eigener Sitzung, DETACH, Pipes, Oberfläche und Task-Manager. Nicht nachgestellt,
nur am Code belegt: SETENV, Start mit eigener Umgebung, geparkte Box bei
Speichermangel, freigegebener Code, Sperren ganzer Platten.

Teil 10 (30.12.2026), Kernel: Start, CONFIG.SYS, Treiberlader und Platten-Cache
(`kernel.c`, zweite Hälfte). Funde:
- `CACHE=kb,s`: Die Frist rechnete mit 18 Takten je Sekunde, der Kernel zählt aber
  100. Aus den eingestellten 5 Sekunden wurde knapp eine, aus 12 gut zwei. Jetzt
  stimmt sie: Geändertes bleibt in der Vorgabe 5 Sekunden (auf einem ausgelasteten
  Rechner bis zu 10) nur im Speicher, wie immer beschrieben und von MEM angezeigt.
  `COPY`, `XCOPY` und das Herunterfahren schreiben weiter sofort.
- `CACHE=1024, 5` mit Leerzeichen hinter dem Komma schaltete das verzögerte
  Schreiben ab.
- `SWAPPATH = C:\SWAP` mit Leerzeichen um das Gleichheitszeichen wurde ohne Meldung
  übergangen, ebenso `LIBPATH`.
- `SWAPPINESS=`: Der Cache holte sich seinen Anteil im Leerlauf fünfmal je Sekunde
  statt einmal zurück (derselbe Rechenfehler).
- Schrieb ein Programm einen Cache-Block sofort, während ein anderes ihn gerade
  schreiben wollte, zählte `bc_wb` ihn zweimal ab. Geändertes hätte dann bis zum
  nächsten Schreiben im Speicher bleiben können (nur am Code belegt).

Geprüft in QEMU: Zeit bis zum Schreiben bei 5 und 12 Sekunden und Ort der
Auslagerungsdatei alt gegen neu (`tests/durchsicht/kern/frist.py`), zwei `XCOPY`
nebeneinander mit 3, 4 und 16 MB und danach abgeschaltet (`kopie.sh`: alle Dateien
gleich, `fsck.fat` sauber), dazu die Kerneltests aus Teil 9.

Teil 11 (30.12.2026), Kernel: Speicherverwaltung und Auslagerung
(`segpg.c`, `paging.c`, `mem.c`, `vmem.c`, `swap.c`, `shrseg.c`, `VEMS.SYS`). Funde:
- Passte `SWAPPER.DAT` nicht auf die Platte, blieb sie halb angelegt liegen: ihr
  gehörte der ganze freie Platz, im Verzeichnis stand sie mit 0 Byte, und AT-DOS
  meldete nur „Keine Auslagerungsdatei“. Jetzt verschwindet sie wieder. Ohne
  `SWAPPATH=` nimmt der Start bei wenig Platz 4 oder 2 MB (512 KB bleiben frei, wie
  5.8), mit `SWAPPATH=` notfalls die Größe vom letzten Mal.
- `SWAPPATH=C:\SWAP 65532` gab 6,5 MB, `100000` gab 10 MB: ab 65.530 wurden die
  letzten Ziffern übergangen. Jetzt gelten bis 65.532 KB, Größeres wird darauf
  begrenzt.
- War der Speicher ganz zugesagt, gab das Verkleinern eines Segments nichts frei
  (`SEG_REALLOC`, also `GlobalReAlloc`): gerade dann fehlte er weiter, und beim
  Vergrößern danach stand der alte Inhalt statt Nullen darin.
- EMS, INT 67h AH=57h: Lag das Ziel überlappend hinter der Quelle, kopierte
  `VEMS.SYS` von vorn und zerstörte die Daten. Jetzt von hinten, mit der Antwort
  92h; überlappt tauschen lehnt es mit 97h ab (EMS 4.0).
- Nur am Code belegt: Nach einem Zugriff auf ein freigegebenes Segment konnte die
  CPU dessen Seite noch im TLB haben, wenn der Platz neu vergeben wurde; eine
  Seite, die während des Einlesens schon wieder hinausging, beendete das Programm;
  ein Schreibfehler der Auslagerungsdatei verlor eine derweil freigegebene Seite.

Geprüft in QEMU mit 4 MB alt gegen neu (`tests/durchsicht/kern/speicher.sh`), dazu
`kopie.sh`, die Kerneltests mit Box und Pipes und R_KRNL/R_USER mit 4 MB
(`tests/durchsicht/gui/w16.sh`, 0 ungeklärt).

Teil 12 (30.12.2026), Kernel: Semaphoren, Warteschlangen, Pipes, NetBIOS-Brücke,
Netzvermittlung, Uhr, Ton, CD-Cache. Funde, die ersten drei aus derselben Ursache
(aus Bytes zusammengesetzte Zahl, deren unteres Wort ab 8000h als negativ galt und das
obere überschrieb; im ganzen Quellbaum gesucht):
- `DIR /O:D` stellte alles mit einer Uhrzeit ab 16:00 ans Ende, das Datum galt nicht.
- Audio-CD als Dateien: Bei CDs über 7:17 Minuten fehlten Spuren oder hatten 4 GB,
  `DF` nannte 4 TB, die DOS-Box über MSCDEX ebenso. Betrifft alles seit 6.7.
- MIDI-Dateien: Hinter einer Spur von mehr als 32 KB fielen alle weiteren weg.
- Warteschlangen: `QUEUE_PEEK` hinter einem inzwischen gelesenen Eintrag wartete
  für immer; jetzt meldet es wie `QUEUE_READ`, dass es ihn nicht gibt. OS/2-Programme
  bekommen dafür 333 (`ERROR_QUE_ELEMENT_NOT_EXIST`) und bei falscher Warteart 433
  statt 340 (Zahlen aus `bseerr.h`).
- `DATE 31.02.2026` stellte die Uhr auf einen Tag, den es nicht gibt.

Geprüft alt gegen neu: Audio-CD in 86Box (P3B-F, ATAPI, `tests/durchsicht/box/audiocd.sh`,
Inhalt der hinteren Spuren verglichen), der Rest in QEMU (`tests/durchsicht/kern/zahlen.sh`,
IPCTEST, NPTEST).

Schreiben auf Netzlaufwerke (30.12.2026, vom Nutzer gemeldet, kein Rückschritt):
`TCPIP.SYS` wartete nach jedem 4-KB-Block von `COPY` rund 42 ms auf das ACK des
Servers (Nagle gegen dessen verzögertes ACK). P3B-F in 86Box: 12 MB in 17 statt
148 s, 386DX/40 mit 4 MB: 1 MB in 18 statt 30 s. Einzelheiten:
`docs/NETZWERK.md` „Schreiben auf Netzlaufwerke“.

Teil 13 (30.12.2026), DOS-Box, erste Hälfte (`v86.c` bis zum Monitor, `start.asm`):
- Wer den Cursor ausschaltet und danach Modus 3 setzt, bekam ihn nicht zurück
  (jetzt samt Cursorform und Zeichenhöhe 0485h wie beim BIOS).
- Cursor hinter dem Bild verstecken (Zeile 25 per INT 10h 02h, Position ab 2000
  oder Bit 5 von Register 0Ah am CRTC) wirkte nicht, er blinkte weiter. Der CRTC
  verstellt jetzt auch nicht mehr die Schreibposition des BIOS.
- INT 10h 1130h lieferte im Textmodus keine Adresse des Zeichensatzes, Programme
  lasen zufällige Bytes.
- VESA 4F02h mit einem Textmodus meldete aus dem Textmodus heraus einen Fehler.
- INT 13h 08h nannte mit einem Startabbild (FreeDOS, MS-DOS) eine Festplatte, die
  es nicht gibt.
- INT 16h 01h zeigte graue Tasten (Pfeile, Bild auf/ab) als E0h, 00h aber als 0.

Geprüft alt gegen neu in QEMU und in 86Box (386DX/40, P3B-F) mit
`tests/durchsicht/box/boxbios.sh`, GW-BASIC und COMMAND unverändert.
`KTEXT3` war voll, das PCI-BIOS der Box (`pci_svc`) liegt deshalb jetzt in
`boxld.c` (`KTEXT6`).

Teil 14 (30.12.2026), DOS-Box, zweite Hälfte (`v86.c` ab dem Monitor, `dem.c`,
`redir.c`, `vgagfx.c`, Box-Module, `atdoscm/`):
- DPMI: Ein 32-Bit-Programm mit 16-Bit-Codesegment stürzte ab oder hing, wenn auf
  IN/OUT ein `MOV DX,n` folgte (`dp_more` las es als 32-Bit-Befehl).
- DPMI 0300h–0302h übergab die CX Worte vom Stapel nicht; ein Callback (0303h) aus
  dem Real-Mode-Teil eines anderen überschrieb dessen Stapel; `IN EAX,DX` und
  `OUT DX,EAX` bewegten im Protected Mode nur 16 Bit und kannten die
  PCI-Konfiguration nicht; 0800h ab 256 MB hängte die Box auf.
- Nach einem Sitzungswechsel standen die Indexregister der VGA (3C4h, 3CEh, 3D4h)
  falsch: Programme, die sie nur einmal setzen, zeichneten danach Unsinn.
- Der Grafikmodus einer Box schrieb ein paar Nullbytes in fremden Speicher bei
  40000h, solange es noch keinen Puffer gab (gelesen, nicht nachgestellt); beim
  Wechsel aus einem VESA-Modus blieb dessen Bildkopie belegt.
- FCB 27h/28h mit mehr, als ins Segment passt (üblich: Satz 1 Byte, CX = FFFFh), tat
  gar nichts; 28h auf voller Diskette meldete Erfolg.
- `FOR %F IN (*.*) DO REN %F ...` fand umbenannte Dateien noch einmal.
- Höchstens vier Dateisperren je Box, jetzt 20 wie bei SHARE.
- CHDIR in einen Pfad über 66 Zeichen landete im falschen Verzeichnis (jetzt 03h).
- Lange Namen: Das Muster `*.` fand alles statt nur Namen ohne Endung.
- INT 21h 67h gab beim zweiten Vergrößern die alte Tabelle nicht frei; Strg+Z am
  Zeilenanfang lieferte Daten statt Dateiende; F5 nach über 130 Zeichen schrieb
  über seinen Puffer; EXE-Dateien, denen laut Kopf wenige Byte fehlen, starteten nicht.

Geprüft alt gegen neu in QEMU, neu in 86Box (386DX/40, P3B-F) mit
`tests/durchsicht/box/dos.sh`, dazu `tests/box/dpmi10.asm` und `insout.asm`.
Die 5.x hat diesen Code nicht. Offen: XMS 0Fh vergrößert nur an Ort und Stelle.

Teil 15 (30.12.2026), Bildschirm, Programmlader, Startcode, PnP:
- Rückschritt aus Teil 10 behoben: Mit der längeren Frist von `CACHE=` füllte beim
  Kopieren mit wenig Speicher Ungeschriebenes den ganzen Cache. Jetzt wird schon
  geschrieben, sobald mehr als die Hälfte wartet (`bc_full`). 386DX/40, 4 MB, 146
  Dateien: vor Teil 10 14 s, danach 32 s, jetzt 8 s.
- Jeder Programmstart ließ die Programmdatei offen. Auf einem Netzlaufwerk blieb
  sie am Server offen, nach 32 Starts ging dort nichts mehr auf.
- Tabulatoren in der CONFIG.SYS gehörten zum Dateinamen, der Treiber fehlte.
- `TITLE` malte bei einem Vollbildprogramm die Titelleiste in dessen erste Zeile;
  eine leere Zeile in der Maus-Markierung behielt ein Leerzeichen.
- DLLs mit mehr als acht importierten DLLs ließen sich nicht laden (jetzt 16); ein
  Verweis an Offset FFFFh des Segments las beim Lader über das Ende hinaus.
- Zwei ISA-PnP-Karten bekamen denselben 16-Bit-DMA-Kanal (5). Die zweite nimmt jetzt
  erst 7, dann 6: Karten ohne PnP kennt der Kernel an dieser Stelle nicht, und ein
  Adaptec 154x sitzt meist auf 5 oder 6. Dagegen hilft weiter nur Umstecken oder `PNP=OFF`.
- Start von FAT32 und HPFS hing, wenn das BIOS bei INT 13h/08h ES:DI verändert.

Geprüft alt gegen neu in QEMU (`kern/netz.sh`, `kern/lader.sh`, `box/es08.sh` unter
`tests/durchsicht/`) und in 86Box (386DX/40 mit 4 MB, P3B-F; PnP mit SB16 PnP
und AWE32 PnP, `box/pnp2.cfg`).

Teil 16 (30.12.2026), CMD, EDIT, FM, LESS, MSD:
- FM: Beim Verschieben auf eine vorhandene Datei löschte „Überschreiben? Nein“
  die Quelle. Ein Verzeichnis ließ sich in sich selbst kopieren (28 Ebenen tief)
  oder verschieben; jetzt gibt es eine Meldung.
- EDIT: Ausschneiden (auch Strg+Y) löschte Text, der nicht in die Zwischenablage
  passte (über 64 KB oder kein Speicher). Nach einem Lesefehler beim Laden stand nur
  der Anfang im Editor, und Speichern kürzte die Datei. Schreibfehler beim
  Schließen werden gemeldet.
- CMD: `FOR %F IN (*.TMP) DO DEL %F` ließ jede zweite Datei stehen; Namen für
  `FOR`, `COPY` und `REN` werden jetzt vorher gesammelt. `COPY *.TXT *.BAK` und
  `REN A.TXT *.BAK` gehen, `?` passt auch hinter das Namensende (`T?.X` findet `T.X`),
  `SHIFT` kennt mehr als neun Argumente. `"C:\PFAD\PROG.EXE"` und Programme mit
  Leerzeichen im Pfad starten, `CD..`, `CD\DOS`, `DIR/B` und `DIR /B/ON` ebenso.
  `DIR C:` nennt das Verzeichnis, das es zeigt; `/P` gilt auch bei `/W` und `/B`;
  `TYPE` hängt in einer Umleitung nichts an. Rückfragen und `PAUSE` nehmen die
  Antwort aus einer Pipe (`ECHO J| DEL *.*` wartete auf die Tastatur).
- Laufwerk ohne Datenträger: FM und rund 40 weitere Werkzeuge sahen dort
  einen Eintrag, den es nicht gab (den zuletzt gelesenen); CAT, MORE, FIND, GREP,
  MD5SUM und DD hielten den Fehlercode beim Lesen für eine Länge.
- LESS: `/` findet auch die oberste Zeile, `n` kommt auf der letzten Seite weiter,
  Pfeiltasten schreiben nichts in die Suche, Namen in Anführungszeichen gehen.

Geprüft alt gegen neu in QEMU (`cmd/voll.sh`, `cmd/stapel.sh` unter
`tests/durchsicht/`).

Teil 17 (30.12.2026), SETUP, FDISK, CFDISK, DISKMAN, SYS, BACKUP:
- FDISK, CFDISK und DISKMAN: Eine FAT-Partition mit der vorgeschlagenen
  Höchstgröße wurde durch das Runden auf den Zylinder größer als 2 GB, FORMAT
  lehnte sie ab. Jetzt sind es 2047 MB, und FORMAT nimmt auch die zu großen von früher.
- FDISK: Ab 64 GB stimmten die Größen nicht (100 GB erschienen als 36 GB, so groß
  wurde auch der Vorschlag). `FDISK /MBR` ging nie, wenn AT-DOS von dieser Platte
  lief. Laufwerke mit Leerzeichen oder Umlaut in der Bezeichnung ließen sich nicht
  löschen. ext2-Partitionen lassen sich aktivieren (SYS macht sie startfähig).
- Der Startcode im MBR lässt die Datenträgerkennung von Windows NT (Byte 440) stehen.
- CFDISK und DISKMAN zeigen Bezeichnung und Art auch bei startfähigen
  ext2/ext3-Partitionen.
- FORMAT nimmt `/V:"MEIN NAME"` (vorher hieß das Laufwerk `"MEIN`).
- BACKUP: Nach einem Lesefehler galt die Datei als vollständig gesichert und verlor
  das Archivbit. Jetzt Warnung, Fehlercode 4, und RESTORE stellt sie nicht her.
  `/S/M` zusammengeschrieben ließ den zweiten Schalter still weg, ein Startordner mit
  Kurznamen (`LANGER~1`) ergab eine leere Sicherung.
- `SETUP /HW` legt die alte CONFIG.SYS zurück, wenn das Schreiben scheitert.

Geprüft alt gegen neu in QEMU mit einer 100-GB-Platte (`platte/` unter
`tests/durchsicht/`). DISKMAN nutzt dieselbe Planung wie
CFDISK und lief nicht eigens.

Teil 18 (30.12.2026), Packprogramme:
- GZIP, BZIP2, XZ, ZIP, 7ZA, LHA, ARJ, ZOO: Ein Lesefehler galt als Dateiende. Das halbe
  Archiv wurde fertig geschrieben, GZIP und LHA `m` löschten danach die Quelle.
  Jetzt Meldung und Fehlercode, die Quelle bleibt, das vorhandene Archiv auch.
- ZIP: Reichte beim Ergänzen der Platz nicht oder kam Strg+C, war das ganze Archiv
  verloren. Jetzt ist es danach wie vorher.
- PACKDISK `/CHECK /F`: War ein Sektor der inneren FAT nicht lesbar, wurden die
  Dateien darin freigegeben. Jetzt bleibt der Container unverändert.
  `/COMPRESS` löscht ein Original erst, wenn die Kopie auf der Platte steht.
- 7ZDEC und XZ: 7z-Archive, die mit mehreren Threads gepackt sind (LZMA2 in
  Blöcken), brachen mit „Daten fehlerhaft“ ab.
- TAR: Ein abgeschnittenes Archiv wird gemeldet, `-C D:\ZIEL` wirkt auch auf einem
  anderen Laufwerk, `UNTER\` geht wie `UNTER` (ZIP ebenso), `ZIP -r A.ZIP .` legt
  den Inhalt ohne den Ordnernamen ab.
- EXPAND: unvollständige Dateien und volle Platte ohne halbes Ziel und mit
  Fehlercode; GZIP mit Platzhalter ließ einzelne Dateien aus.
- Unter reinem DOS meldete MOVE auf ein anderes Laufwerk seit 6.8/5.8 immer einen
  Schreibfehler (`FAPI_BUFRESET` fehlte im DOS-Stub, `stub/`), EDIT beim Speichern
  ebenso, das aber nur in den Testfassungen vom 30.12.2026.
- CFDISK: Anfang und Ende stehen unter ihrer Überschrift.

Geprüft alt gegen neu in QEMU und unter FreeDOS, Archive mit Linux gegengeprüft
(`packen/` unter `tests/durchsicht/`).

Teil 19 (30.12.2026), Netz:
- TCPIP.SYS: Nennt der Router zwei IPv6-Präfixe, wechselte die eigene Adresse mit
  jeder seiner Meldungen. Nach Strg+C während einer Namenssuche schlug jede weitere
  fehl. Zog eine Adresse auf eine andere Karte um, blieb sie bis zu mehreren Minuten
  unerreichbar. Hatte ein Programm seine Senderichtung schon geschlossen, stockte der
  Empfang; liest die Gegenseite lange nichts, bleibt die Verbindung jetzt bestehen.
- FTP: `get` einer Datei, die es auf dem Server nicht gibt, löschte die gleichnamige
  auf der Platte. Aktiver Modus holte statt des Dateinamens die eigene Portangabe.
  Abgebrochene Übertragungen galten als fertig, lange Listen endeten mit einem halben Namen.
- WGET und CURL: Weiterleitungen mit kurzem Ziel (`neu/datei`, `../x`, `//host`),
  in CURL auch solche über 127 Zeichen, Zwischenantworten (103), abgebrochene
  Übertragungen ohne Längenangabe (jetzt Fehlercode) und Fristen über 65 Sekunden.
  CURL `-d` über 2 KB meldet das.
- NC `-w` gilt auch für die Antwort, Fehler ergeben ERRORLEVEL 1. NSLOOKUP nennt
  „verweigert“ und Serverfehler. TERMINAL meldet Schreibfehler beim Empfang.
- FIREWALL `SAVE` schnitt eine Regeldatei über 4 KB ab. IPCONFIG setzt lange
  IPv6-Adressen in die nächste Zeile, NETSTAT trennt sie vom Zustand.
- TCPDUMP mit SACK und `-s`, LPR nach einem Lesefehler (nur 6.9).

Geprüft alt gegen neu in QEMU mit eigener Gegenstelle, auch 900 s ohne Abnahme
(`netz/` unter `tests/durchsicht/`).

Teil 20 (30.12.2026), Registry, SMB und Domäne:
- Registry: Zeichenketten mit Variablen und Mehrfachwerte wuchsen mit jedem Neustart um ein
  Zeichen, Werte über 21.600 Byte und 64-Bit-Zahlen kamen gekürzt zurück, und Pfade mit
  Leerzeichen gingen in der `NETUSE.LST` verloren. Ließ sich eine Datei nur halb lesen,
  schrieb der Dienst den Rest darüber; jetzt bleibt sie stehen. `REG ADD` weist
  ungültige Zahlen und Hexbytes ab, `REG QUERY` ergibt ERRORLEVEL 1, wenn es nichts findet.
- Netzlaufwerke (SMBCLI): Brach die Verbindung beim Schreiben ab, wiederholte SMBCLI bei
  verschlüsselten Freigaben den schon verschlüsselten Block, die Datei am Server war
  still beschädigt. Fehler erst beim Schließen (volle Platte, Kontingent) gingen verloren,
  ebenso Fehler beim Löschen. Ordner zeigten höchstens rund 1.500 Einträge, jetzt
  etwa 14.000. Gleich beginnende lange Namen bekommen eindeutige Kurznamen, vorher traf
  `LANGER~1.TXT` die falsche Datei. Zeiten gelten in Ortszeit, Dateien über 4 GB
  werden gemeldet, Freigaben mit Leerzeichen gehen in Anführungszeichen.
- LOGON, KINIT, NET USER, NET GROUP und GPUPDATE mit Umlauten in Namen und Kennwort
  (RC4: „Kennwort falsch“). Scheitert das Heimlaufwerk, laufen die Gruppenrichtlinien
  trotzdem (ERRORLEVEL 3). Ist SYSVOL nicht lesbar, bleiben die bisherigen
  Richtlinien, GPUPDATE meldet „nicht vollständig“.
- Mit Kerberos verbindet sich ein Netzlaufwerk nach einem Abbruch aus dem gemerkten Ticket neu.
- TCPIP.SYS: Sind alle 16 Verbindungen belegt, macht die älteste schon geschlossene
  Platz; kurz nach LOGON scheiterte sonst `NET USE`.

Geprüft alt gegen neu in QEMU, gegen Samba (offen und verschlüsselt, mit
abgeschnittener Verbindung) und eine Samba-Domäne (`reg/`, `smb/` unter `tests/durchsicht/`).

Teil 21 (30.12.2026), Zeichenschicht (GDI) gegen ein echtes Windows 3.11:
- Zeichnen mit gespiegelter oder vergrößerter Abbildung: Rechtecke, Blöcke und Linien lagen bei
  y nach oben einen Punkt daneben, `FloodFill` füllte zu wenig oder zu viel. Große
  gerasterte Flächen behielten beim Füllen Löcher, `FloodFill` fehlte in Metadateien.
  Große Flächen füllen sich auf dem 386 in Sekunden statt Minuten.
- Stifte über 255 Punkte Breite wurden dünn, Vielecke über 256 Punkte und solche mit vielen
  Teilen blieben unvollständig. Vieleckregionen sind Vielecke, vorher nur ihr Rechteck.
- `SaveDC` sichert bis 128 Stufen (vorher 16 für alle Programme zusammen) und stellt auch
  Bitmap und Region wieder her. Eine Bitmap lässt sich wie bei Windows nur in einen DC wählen,
  und mit einer gelöschten zeichnet ein DC nicht mehr auf den Bildschirm.
- Die Systemschrift beachtet Abbildung, Zeichenabstand, `lpDx` und Blocksatz.
- Metadateien und Schwarzweißbilder über 64 KB, Bilder mit Palettennummern
  (`DIB_PAL_COLORS`), 64 statt 8 Paletten gleichzeitig.
- In `gui/` gibt es keine Ausnahme, die an einem Programmnamen hängt; nach
  WIN.INI `[Compatibility]` war deshalb nichts auszulagern.

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_GD2 (vorher 106 Abweichungen, jetzt
keine ungeklärte) und alt gegen neu mit allen übrigen Reihen in QEMU, dazu 86Box
(386DX/40 mit 4 MB, P3B-F mit Matrox).

Teil 22 (30.12.2026), Fenster, Menüs, Textfelder und Dialoge gegen ein echtes Windows 3.11:
- Textfelder: sehr lange Texte (nahe 64 KB) liefen über, Rückgängig und Einfügen meldeten
  sich nicht beim Programm, Doppelklick nimmt das Leerzeichen dahinter mit.
- Listen: keine Grenze bei 500 Einträgen mehr, lange Einträge kommen ganz zurück, Meldungen
  kommen erst beim Loslassen der Maus, Umlaute beim Suchen mit der Tastatur.
- Menüs bis 250 Einträge und mit langen Texten; `ModifyMenu` gab das alte Untermenü nicht frei.
- Knöpfe: Herausziehen, Verlust des Fokus, Leertaste und Doppelklick wie unter Windows. Der
  schwarze Rand des Vorgabeknopfs lag außerhalb des Fensters und war nie zu sehen.
- Meldungsfenster: zweiter und dritter Knopf als Vorgabe, Tab, Pfeiltasten, Kürzel aus dem
  Text; zwei Programme können gleichzeitig fragen, ohne ihre Antworten zu vertauschen.
- Fenster: Reihenfolge samt zugehöriger Fenster, `SetWindowPos` hinter ein anderes Fenster,
  Aufräumen nach abgelehntem `CreateWindow`, `FindWindow` nennt das oberste.
- Bildlaufleisten mit großen Bereichen und beim Ziehen; Mausbewegungen stauen sich nicht mehr.
- `DrawText` bis 1024 Zeichen je Zeile (vorher 160), `SetCommState` mit `CBR_*` und
  Markierungs-Parität.
- In `gui/` hängt auch in diesen Dateien keine Ausnahme an einem Programmnamen.
- `RICHED32.DLL` liegt seitdem auf Diskette 8, Diskette 3 war voll.

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_US2 (316 Werte gleich, keine
Abweichung), alt gegen neu mit allen übrigen Reihen und mit Word 6, Excel 5 und
PowerPoint 4 in QEMU, dazu 86Box (386DX/40, P3B-F mit Matrox).

Teil 23 (30.12.2026), Win16-Kernel, Programmlader, Zwischenablage, DDE und Registrierung
gegen ein echtes Windows 3.11:
- Lokale Halde: ging nach dem Volllaufen nie wieder auf, doppeltes Freigeben beschädigte den
  Nachbarn, Verkleinern und Vergrößern an Ort und Stelle, verwerfbare Blöcke.
- Globaler Speicher: Blöcke bis 16 MB (vorher 4), Merkmale (verwerfbar, geteilt) je Block statt
  in einer Liste mit 16 Plätzen, `GlobalReAlloc` ändert bei einem Fehler nichts mehr.
- Dateien: `OpenFile` mit richtigen Fehlernummern, Datum, Laufwerksart; „.“ und „..“ in
  Pfaden; Attribute beim Anlegen; Zeit und Attribut über das Handle; Fehler beim Schließen
  kommen an.
- Dateisuche: bis 32 Suchen gleichzeitig, ohne sich zu stören.
- INT 21h: Datum und Uhrzeit stellen, Landesdaten, PSP, Fehlerklassen, Fehler 6 bei
  ungültigem Handle.
- Endet ein Programm oder eine DLL, bleiben keine Zeitgeber, Rückrufe und
  `MakeProcInstance`-Plätze zurück.
- Lader: Importnamen bis 127 Zeichen.
- Registrierung der Oberfläche: wird erst neben der alten Datei geschrieben und dann getauscht;
  bei voller Platte bleibt die alte.
- Zwischenablage und DDE: nicht gelieferte Formate verschwinden, abgelehnte Blöcke werden
  freigegeben.
- Ausnahmen je Programm stehen seitdem in der `WIN.INI`, `[Compatibility]`, wie bei
  Windows (`docs/GUI-WIN16.md` „Ausnahmen je Programm“).

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_KR2 (155 Werte gleich, 5 gewollt
anders, keiner ungeklärt), alt gegen neu mit allen übrigen Reihen in QEMU, dazu Word 6,
Excel 5, PowerPoint 4, Notepad und Datei-Manager, und in 86Box (386DX/40 mit 4 MB, P3B-F
mit Matrox). Mit `FILES=30` bekommt R_KR2 auf dem 386 nur 25 statt 30 Dateien auf einmal;
das ist die Grenze der CONFIG.SYS.
Nachtrag (31.12.2026): Die Prüfung auf einen leeren Namen in `OpenFile` las den Namen auch
bei `OF_REOPEN`, wo er NULL sein darf. Das Lernprogramm von Excel 5 und Word 6 (Modul
PLAY, `EXCELCBT.CBT`, „Kurzübersicht“ beim ersten Start) endete deshalb mit einer
Schutzverletzung, seit 6.8.2 und 5.8.1. Behoben; R_KR2 „OpenFile.Reopen.NULL“ stimmt mit
Windows 3.11 überein, 86Box (386DX/40, 8 MB, Excel 5) zeigt den Fehler vorher und danach
die Kurzübersicht. QEMU zeigt ihn nicht (Zugriff über den Selektor 0).
Außerdem fehlte in den Meldungsfenstern von Excel 5 das Symbol (nie vorhanden): Excel nennt
in der Vorlage nur die Nummer eines Systemsymbols und die Größe 0 × 0. Ein Symbol-Feld
(SS_ICON) sucht jetzt auch bei den Systemsymbolen und ist so groß wie das Symbol, `LoadIcon`
liefert für ein fehlendes Symbol 0 (R_DLG „Symbol.*“, Soll aus Windows 3.11; nur QEMU).
Damit war kurz (Testfassung 6.9, Build 3420) das 64 × 64 große AT-DOS-Zeichen im
Info-Fenster abgeschnitten: Das Feld nimmt seitdem die wirkliche Größe des Symbols, 32 × 32
nur noch, wenn keins gefunden wurde (QEMU, vorher und nachher; 6.8 und 5.8 nicht betroffen).

Teil 24 (31.12.2026), Schriften, Drucken und Standarddialoge der Oberfläche
gegen ein echtes Windows 3.11:
- Standarddialoge (Öffnen, Suchen, Farbe, Schrift, Drucken): Zwei Programme mit gleichzeitig
  offenen Dialogen überschrieben einander die Einstellungen; das zweite bekam „OK“ ohne
  Dateinamen. Jetzt hat jeder Dialog seinen eigenen Stand.
- Öffnen und Speichern: Pfad und „Datei gibt es nicht. Neu anlegen?“ werden geprüft wie
  verlangt, schreibgeschützte Ziele abgelehnt, eigene Dateitypen, Muster mit Pfad, Fehlernummern;
  der Dateityp lässt einen getippten Namen stehen.
- Schrift: Größe außerhalb der Grenzen und unbekannte Namen werden gemeldet.
- Zwei Druckaufträge zugleich vermischten ihre Ausgabe. Bis zu zwölf Druckerkontexte
  (vorher vier); endet ein Programm mitten im Auftrag, wird dieser verworfen.
- Hoch-/Querformat zwischen zwei Seiten (`ResetDC`) kam beim Laser- und Farbdrucker nicht an.
- Volle Platte oder ein Fehler beim Spoolen wird dem Programm gemeldet; Ausgabedateien wie
  `LPTEST.PRN` gelten nicht mehr als Anschluss.
- Drucken-Dialog: ungültige Exemplare und Seiten werden abgelehnt, Exemplare druckt entweder das
  Programm oder der Drucker, nie beide.
- TrueType: verkleinerte, gedrehte und gespiegelte Teile zusammengesetzter Zeichen; eine
  entfernte Schrift lässt sich wieder anmelden, `RemoveFontResource` meldet Unbekanntes.

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_PR2 (300 Werte gleich, 38 gewollt
anders oder von der Maschine abhängig, keiner ungeklärt), alt gegen neu mit allen übrigen
Reihen und den Druckausgaben aller sieben Drucker in QEMU (`tests/durchsicht/gui/prog.sh`), dazu
Write, Word 6 und Excel 5, und R_PR2 in 86Box (386DX/40 mit 4 MB; vier Werte zur Testschrift weichen dort ab, weil sie
im Systemordner lag und schon geladen war).

Teil 25 (31.12.2026), OLE 2 (eingebettete Objekte, Verbunddateien, Automatisierung)
gegen ein echtes Windows 3.11 mit den OLE-2-DLLs:
- Verbunddateien (das Dateiformat von Word 6 und Excel 5): Schließen und Freigeben in anderer
  Reihenfolge, geklonte Ströme, Transaktionen in Unterordnern, Kopieren in sich selbst,
  Freigabe zwischen zwei Öffnern. Ein geklonter Strom ließ ein Programm abstürzen. Beim Sichern
  auf eine volle Platte bleibt jetzt die alte Datei erhalten.
- Endet ein Programm, werden seine offenen Verbunddateien geschlossen; wer gerade auf einen
  Aufruf an dieses Programm wartet, bekommt einen Fehler, statt ewig zu warten.
- Bildspeicher eingebetteter Objekte: mehrere Darstellungen (Bild, Symbol, weitere Formate)
  je Objekt, auch beim Sichern und Laden; zwei Aufrufe fehlten ganz und führten ins Leere.
- Benachrichtigungen: Aufzählen, „nur beim Ende“ und „nur einmal“ wie Windows.
- Zwischenablage: Bitmaps und Paletten werden kopiert statt nach dem Freigeben weiterbenutzt; ein
  gescheitertes Kopieren lässt den vorigen Inhalt stehen. Beim Ziehen mit der Maus gingen
  Menübefehle und Zeitgeber anderer Fenster verloren.
- Verknüpfungen (Moniker): Dateinamen werden zusammengesetzt, relative Pfade und gemeinsame
  Verzeichnisse gebildet, mehr als acht Teile gehen.
- Datum aus Text: „1994 Dezember 15“ ergab das Jahr 3894; Uhrzeit vor dem Datum, „3 PM“,
  „24:00“ und „Mai 1994“ gehen jetzt. 23:59:59,9 gilt als Mitternacht des nächsten Tages.
- Typbibliotheken: Aufzählungen und umbenannte Typen als Argument sind Zahlen, keine Objekte.

Geprüft in QEMU gegen Windows 3.11 mit der neuen Messreihe R_OL2 und mit R_STG (564 Werte
gleich, 21 gewollt anders oder ohne Bedeutung, keiner ungeklärt), alt gegen neu mit allen
übrigen Reihen, der Typbibliothek von Excel 5, einer Excel-Tabelle in Word 6 (einbetten, kopieren,
sichern, wieder öffnen, bearbeiten) und PowerPoint 4, R_OL2 auch in 86Box (386DX/40 mit 4 MB).

Teil 26 (31.12.2026), Klang, MIDI, Video und Windows Sockets, gegen ein echtes
Windows 3.11 mit Sound Blaster 16:
- Mehrere WAV- und MIDI-Dateien dürfen gleichzeitig offen sein; bisher bekam das zweite Programm
  einen Fehler.
- Klangdateien mit ungerader Länge ließen das Programm hängen, Klänge aus dem Speicher über
  64 KB und Klänge aus Ressourcen eines Programms gingen nicht. Endet ein Programm, hört sein
  Klang auf.
- Aufnahme: Puffer über 64 KB, mehr als acht Puffer, Anhalten und Weitermachen, Aufnahme in die
  gerade gespielte Datei, volle Platte. Wer beim Öffnen kein Format angibt, bekommt einen Fehler
  statt einer Schutzverletzung (zeigte sich nur in 86Box, QEMU lässt den Zugriff durch).
- MIDI-Dateien bis knapp 64 KB (bisher 32 KB), Tempo bei SMPTE-Dateien, wiederkehrende Zeitgeber
  laufen auf Dauer nicht mehr nach.
- MCI-Befehle: Benachrichtigungen (abgebrochen, ersetzt), Fehlernummern und Bereiche wie Windows.
- Video: AVI-Dateien mit einem Füllstück vor dem ersten Bild zeigten Bildmüll; RLE8 und MS
  Video 1 an den Rändern. Endet ein Programm, werden seine Dekoder und Zeichengriffe frei.
- Windows Sockets: Während ein Programm auf das Netz wartet, bleibt sein Fenster bedienbar
  (Nachrichten werden zugestellt wie unter Windows); angenommene Verbindungen erben den
  nicht wartenden Betrieb, ein zweites `connect` meldet das Ergebnis, leere UDP-Pakete gelten nicht mehr
  als Ende der Verbindung.
- `PLAY`: Eine beschädigte VOC-Datei hielt das ganze System an.

Geprüft in QEMU gegen Windows 3.11 mit der neuen Messreihe R_MM (399 Werte gleich, 97
gewollt anders oder ohne Bedeutung, keiner ungeklärt), alt gegen neu mit allen übrigen Reihen,
Videoprogrammen und einem neuen WinSock-Prüfprogramm (34 Werte), R_MM und MMTEST samt Aufnahme
auch in 86Box (386DX/40 mit 4 MB und P3B-F, Sound Blaster 16).

Teil 27 (31.12.2026), Win32s (32-Bit-Programme unter der Oberfläche):
- Dateien: überlappendes Lesen und Schreiben (`OVERLAPPED`) beachtet die angegebene Stelle und
  meldet das Dateiende; Kopieren und Verschieben übernehmen die Attribute, die Quelle wird erst
  gelöscht, wenn das Ziel sicher auf der Platte steht; `SHFileOperation` ohne Ziel stürzte ab.
- Eine in den Speicher eingeblendete Datei wird auch dann geschrieben, wenn das Programm endet,
  ohne sie freizugeben. Ein beendetes Programm gilt erst als beendet, wenn seine Dateien
  geschlossen sind; bisher kam der Wartende manchmal zu früh und bekam „Zugriff verweigert“
  oder den Rückgabewert 0.
- DLLs mit Namen über 15 Zeichen und DLLs, denen beim Laden eine Funktion fehlt, blieben halb
  geladen zurück; lange Umgebungsvariablen verschluckten alle folgenden.
- Datum und Uhrzeit folgen den Ländereinstellungen, Zeitbilder mit `TIME_NOSECONDS` und ähnlichem
  stimmen; `ftell` nach `ungetc` und im Textbetrieb, `_searchenv`, `_ftime`.
- Zwischenablage, Metadateien und Klänge über 64 KB; Bilder mit eigener Farbaufteilung
  (`BI_BITFIELDS`); Metadateien Satz für Satz abspielen.
- Steuerelemente: Symbolleiste mit einer Lücke am Zeilenende ließ das Programm hängen, Spalten in
  Listen bei ausgeschaltetem Neuzeichnen, Eigenschaftsseiten mit kurzer Struktur, Bäume mit
  vielen Einträgen rund zehnmal schneller. RTF-Textfeld: Format des letzten Absatzes, lange Zeilen.

Geprüft in QEMU alt gegen neu mit einem neuen Prüfprogramm (`tests/durchsicht/gui/w32dur.c`, 91
Werte: bisher rund 50 falsch oder nicht erreicht, jetzt keiner), mit den elf Win32-Reihen und allen
Win16-Reihen, dazu beides für Win32 in 86Box (386DX/40 mit 4 MB und P3B-F).

Teil 28 (31.12.2026), OS/2-Programme (OS/2 1.x im Textmodus):
- Dateien: Wer hinter das Dateiende sprang und die Datei danach vergrößerte, bekam sie beim
  nächsten Schreiben wieder gekürzt. Zwei Handles aus `DosDupHandle` haben wie bei OS/2 eine
  gemeinsame Stelle. `DosOpen` mit einer Größe, die nicht auf den Datenträger passt, meldet das und
  lässt nichts zurück; Attribute wie Nur-Lesen gelten auch für neu angelegte Dateien.
- `DosCopy` auf einen vollen Datenträger meldet den Fehler und lässt keine halbe Datei liegen.
- Lange Namen und der Stamm (`C:\`) wurden bei `DosQFileMode`, `DosQPathInfo`, `DosFindFirst` und
  `DosCopy` nicht gefunden; Programme in Ordnern mit Leerzeichen starteten nicht.
- Mehrere Threads: Warteten zwei zugleich auf Warteschlangen oder auf Kindprogramme, bekam einer
  das Ergebnis des anderen. Ein ganz neuer Thread konnte sich für den ersten halten und das
  Programm beenden. `DosGetPID` nannte in einem Thread eine falsche Prozessnummer, und
  `DosExitCritSec` weckte auch Threads, die das Programm selbst angehalten hatte.
- Kindprogramme erben Named Pipes. Das Infosegment zählt die Millisekunden (bisher immer 0).
- Maus: `MouGetPtrPos` folgt dem Zeiger; ein Tastendruck während der Bewegung ging verloren.
- Bildschirm: `VioGetAnsi` und `VioGetState` antworten richtig, `VioEndPopUp` nach einem Wechsel der
  Zeilenzahl; `DosInsMessage` kürzt wie OS/2 mit Fehler 316; Größe einer CD in `DosQFSInfo`.

Geprüft in QEMU und 86Box (386DX/40 mit 4 MB und P3B-F) mit dem neuen Prüfprogramm OS2DUR (alt 32 von
57 Werten falsch, neu 0 von 61), die übrigen OS/2-Prüfprogramme unverändert.

Teil 29 (31.12.2026), Programme der Oberfläche (Dateien, Programme, Schreibprogramm, Hilfe,
Task-Manager):
- Dateien: Die Rückfrage „Datei ersetzen?“ kam nie, gleichnamige Dateien im Ziel wurden still
  überschrieben. Sie kommt jetzt, mit „Ja“, „Alle“, „Nein“ und „Abbrechen“; nach „Nein“ bleibt beim
  Verschieben auch die Quelle stehen.
- Dateien: Strg+/ und Strg+\ gingen auf der deutschen Tastatur nicht. Ein Verzeichnis ließ sich nicht
  verschieben, solange das Fenster darin stand (es blieb ein leeres zurück). Mehr als rund 150
  ausgewählte Dateien wurden abgeschnitten. Dazu: Verzeichnis in sich selbst unter neuem Namen,
  Programme mit Leerzeichen im Pfad, Ablegen auf überlappende Fenster, neue Verzeichnisse im Baum.
- Programme: Ein Befehl mit `|` war nach dem nächsten Start verstümmelt. Anführungszeichen in
  Befehlen, Auswahl in vorher leeren Gruppen, neue Symbole außerhalb des Bildes, Lage der Gruppen,
  wenn ein Setup Symbole anlegt.
- Hilfe: Von mehreren Startmakros einer Hilfedatei lief nur das erste, und nur, wenn es in den ersten
  2 KB stand; Knöpfe fehlten deshalb. Nach dem Drucken blieb der Text für das Papier umbrochen. Beim
  Ändern der Fenstergröße sprang er an den Anfang. Kurzerklärungen aus einer anderen Datei verloren
  das Thema dahinter, Sprünge in eine andere Datei das Ziel.
- Schreibprogramm: „Ausschneiden“ löscht nur noch, wenn der Text in der Ablage angekommen ist.
- Task-Manager: „Task beenden“ prüft nach der Rückfrage, ob es noch dasselbe Programm ist.

Geprüft mit nachgespielten Tasten in QEMU, alt gegen neu, dazu Hilfedateien von Windows 3.11, und in 86Box (386DX/40 mit 4 MB und
P3B-F).

Teil 30 (31.12.2026), übrige Programme der Oberfläche (Systemsteuerung, Zubehör, Spiele, Klang,
Druck-Manager):
- Notizen: Von einer Datei über 60 KB ist nur der Anfang geladen, „Speichern“ überschrieb sie trotzdem
  und schnitt sie ab. Es ist jetzt wirklich gesperrt, ebenso nach einem Lesefehler und bei Dateien mit
  Nullbytes. Lässt sich eine Datei nicht öffnen, bleibt der alte Text samt Namen stehen.
- Kartei: Beim Herunterfahren fragt sie nach ungesicherten Karten, bisher waren sie weg. Fehlt der
  Speicher für den Text einer Karte, bleibt sie stehen, statt den Text zu verlieren. „Suchen“ findet
  auch gerade erst Getipptes; „Speichern unter“ behält nach einem Fehler den alten Namen. Der
  Klangrecorder fragt beim Herunterfahren ebenso.
- PRINT und Druck-Manager: `PRINT /H:LPT1` hielt nur Aufträge an LPT1 auf, nicht die an PRN (die
  Vorgabe von PRINT). Im Druck-Manager sprang die Auswahl auf den nächsten Auftrag, sobald einer fertig
  war, „Löschen“ traf dann den falschen. Alt+Buchstabe, Tab und Entf gehen dort jetzt.
- Rechner: `3-4*+5` ergab -6 statt 4, `(-5)*2` ergab 10, Einfügen von `-5` rechnete minus 5, `0,1^-20`
  meldete einen Fehler, Hex/Okt/Bin rechneten bei Kettenrechnungen mit Bruchteilen weiter.
- Systemsteuerung: Deutschland, USA und zurück ohne Neustart ließ USA in der CONFIG.SYS stehen.
  „Anschlüsse“ stellte mit OK alle Anschlüsse um, auch nicht angefasste. Eine gesperrte CONFIG.SYS galt
  als leer. Klang: Ordner mit Umlauten. Dazu falsche Nummern der Setup-Disketten in Meldungen.
- Dateien mit Leerzeichen im Namen lassen sich jetzt auch in Notizen, Klangrecorder, Medienwiedergabe, Kartei,
  Paintbrush und Textfenster (Programme und PIF-Dateien) aus dem Datei-Manager öffnen.
- Paintbrush: „Ausschneiden“ löscht nur nach gelungenem Kopieren; jeder zweite schnelle Klick rechts
  ging verloren. Klangrecorder: Nach einer abgelehnten Datei lief der alte Klang im falschen Format.
  Solitär: Zweimal „Neu geben“ löschte den Stand nach Vegas. Makrorecorder: Löschen oder Öffnen während
  der Wiedergabe. Schreibfehler beim Schließen melden jetzt alle diese Programme.

Geprüft mit nachgespielten Tasten in QEMU, alt gegen neu, und in 86Box (386DX/40 mit 4 MB und
P3B-F).

Teil 31 (31.12.2026), kleine Werkzeuge, SFTP, DOS-Stub, ReelMagic, Gastagent:
- Namen mit Leerzeichen: Der gemeinsame Vergleich (`same` in util.c) hörte am Leerzeichen auf, „Mein
  Text.txt“ war nie gleich „Mein Text.txt“. REPLACE und TOUCH -r fanden solche Dateien nicht, MOVE konnte
  die Schreibung nicht ändern, ZIP und TAR hätten sich selbst mit eingepackt, WGET setzte nicht fort,
  Netzlaufwerke auf Freigaben mit Leerzeichen galten als fremd. Umgekehrt hielt er „Courier New“ für
  „Courier“. Jetzt vergleichen alle ganze Namen (`same_full`).
- UNDELETE fand in Ordnern mit langem Namen nie etwas (das Prüfprogramm kennt nur 8.3-Namen).
- AT: Nach langer Pause lief ein wiederkehrender Auftrag Tag für Tag nach, jetzt gleich ab heute.
- SFTP: `mget` holte nur, was in 2 KB Namen passte (93 von 300 Dateien), der Rest fehlte ohne Meldung.
- ICONV mit der Eingabe als Ausgabe leerte die Datei, jetzt lehnt es ab. BASE64, SPLIT, COREFONT und
  HEXEDIT melden Schreibfehler. In HEXEDIT verwarf jede andere Taste an der Frage „speichern?“ die
  Änderungen, und F5 machte aus der Hex-Suche eine Textsuche.
- XARGS gibt Namen mit Leerzeichen wieder in Anführungszeichen weiter. Textwerkzeuge liefen an einer
  gesperrten Stelle einer Netzdatei endlos, jetzt endet das Lesen dort.
- TIMEOUT rechnet bis 99.999 Sekunden und lehnt Unsinn ab, CHOICE endet nicht mehr bei Funktionstasten,
  UPTIME -s stimmt über den Monatswechsel, `PS -fp 5` und `DF -hT` gelten, KEYB meldet eine fehlende
  Belegung auch als Rückgabewert, PSTREE kommt mit tiefen Bäumen aus.
- Diskette 1 war voll: DISKCOMP, EJECT und VESA liegen auf Diskette 6.
- Unter reinem DOS: Schreiben von 0 Byte kürzte die Datei, Wartezeiten sprangen etwa stündlich.
- Gastagent: Auf eine zu lange Anfrage blieb die Antwort aus. ReelMagic: Ein Film bekommt seinen Ton
  zurück, wenn ein zweiter ihn abgestellt hatte; am Rand beschnittene Filme verzerren nicht.

Geprüft in QEMU, alt gegen neu (`tests/durchsicht/werkzeug/klein.sh`, `netz/sftp.sh`,
`packen/unterdos.sh`), dazu Gastagent und ein Film mit Ton. Nicht nachgestellt: gesperrte Netzdatei, zwei ReelMagic-Filme zugleich.

Nachtrag zu Teil 20 (31.12.2026): Seitdem scheiterten DEL, RD und `SMBCLI del` auf Netzlaufwerken mit
verschlüsselter Verbindung fast immer („nicht gefunden“, die Datei blieb stehen). `setinfo` in
`task_smbcli.c` setzte ein Byte des Auftrags nicht, dort stand noch der verschlüsselte Auftrag davor.
Betroffen auch 6.8.2 und 5.8.1. Geprüft in QEMU gegen Samba, alt gegen neu, mit AES-GCM, AES-CCM und
unverschlüsselt (`tests/durchsicht/smb/smb.sh`).

AT-DOS 6.8.3 ist fertig (Testfassung und Freigabe am 31.12.2026, zusammen mit 5.8.2):
Zweig `6.8` = 6.8.2 plus zehn Fehlerbehebungen von `main`, keine neuen
Funktionen: CompactFlash 848Ah in `IDE.SYS` (a5bd0643), mehrere Zeilen je
Treiber und Zeilen mit vollem Pfad in SETUP (Teil von 77a512ca, 1aedca5d), SB16-Interrupt ohne Ursache (63ecc4bd),
`StretchBlt` mit Verknüpfung (Teil von 3ed4e77e), Grundstellung der Tseng W32
(db4d565e), DosWrite ohne Schreibrecht (be711b8a), Löschen auf verschlüsselten
Netzlaufwerken (59bc9e5d), CD beim Nachladen entfernt (c90ad2e9; QEMU mit dem
Office-Setup, alt gegen neu), Setup-CD am PCI-SCSI-Controller (4a6b541c von
`6.9`; QEMU mit VirtIO SCSI, alt gegen neu), `OpenFile` mit `OF_REOPEN` ohne Namen
(8287292c; 86Box 386DX/40 mit 8 MB). Ein Push auf `6.8` baut per CI das
Release `v6.8.3` (neueste, löscht `test-6.8.3`); `v6.8.2`, `v6.8.1` und `v6.8`
bleiben daneben stehen. Quellen wie Testfassung Build 3422 (d0d7d50c), danach
nur CI und Doku. Text: `docs/releases/6.8.3.md`.
Geprüft, 6.8.2 und 6.8.3 im Vergleich: 86Box 386DX/40 mit 4 MB, CF-Karte im
PCMCIA-Steckplatz (vorher „kein Gerät gefunden“, jetzt Laufwerk D:, Kopie
gleich); QEMU SETUP /HW mit drei IDE-Zeilen und fremdem Treiber, R_GDI in 16
Bit (nur `GDI.Bild.StretchBlt.f` anders, jetzt wie 6.9), REFTEST 192 Prüfungen
ohne Fehler; 86Box P3B-F mit W32p (R_CTL, R_GD2 gleich) und Sound Blaster 16
(spielt fünf Formate; Aufnahme wie vorher, ein Format nimmt dort auch 6.8.2
nicht auf). Echte Karten nicht geprüft.
Update von 6.8.2 mit der Setup-CD (Build 3404) in QEMU, CD an IDE und an VirtIO
SCSI; 86Box n386 Start von Platte, P3B-F Setup-CD an IDE bis ins SETUP.

AT-DOS 6.8.2 ist fertig (als Testfassung seit 29.12.2026, Freigabe am
31.12.2026, zusammen mit 5.8.1): Zweig `6.8` = 6.8.1 plus die Härtung der
Netzprogramme von `main` (7bc3923c, 22e220c8, 35d24f8e, 9ce95e76, 6bb10060),
keine neuen Funktionen. An 6.8 angepasst: `ssh.c` ohne Server, die Prüfung der
Namen in `task_sftp.c`, die des DC in `task_logon.c` (auf `main` in
`sftpc.c` bzw. `krbhost.c`). Release `v6.8.2`, bis
zur 6.8.3 die neueste; `v6.8.1` und `v6.8` bleiben
daneben stehen. Quellen wie Testfassung Build 3336 (5d8b2ced), danach nur CI
und Doku. Text: `docs/releases/6.8.2.md`.
Geprüft: QEMU gegen OpenSSH, Samba (SMB 2.1 und 3.1.1, falsches Kennwort,
LOGON am DC und an einem falschen) und Testserver (SFTP-Namen, Weiterleitung,
https), dieser Teil nicht in 86Box.
Am selben Tag („Ja, alle aufnehmen“) kamen be376fa3 (PSP-Selektor der DOS-Box,
Borland Pascal/C++), 97288f6b (`FAPI_SEEK`, `AudMidiRead`), a974cc53 (DOS-Box:
gleicher Hashwert, lange Verzeichnisse), d905fb0b (Dateien und Sperren unter
Win16) und 41dfaf81 (Threads in der OS/2-Schicht) unverändert dazu. Auf `6.8`
geprüft: QEMU DEMTEST, PSP-Selektor (der Stand davor fällt bei beiden
durch), OS2RACE, OS2THR, NPTEST, REFTEST, LIBTEST, Win16-Reihen R_FIL, R_KRNL,
R_USER, R_CTL, R_DLG, R_SHR, R_IPC 0 ungeklärt; 86Box 386DX/40 mit 4 MB
(AHA-154xC): DEMTEST, PSP-Selektor, OS2RACE, R_FIL in Ordnung.
Nachtrag vom selben Tag: Die Härtung von SMBCLI (22e220c8) brach jede
Verbindung ab, wenn der Server Verschlüsselung verlangt; behoben, geprüft in
QEMU gegen Samba (AES-128-GCM, AES-128-CCM, AES-256-GCM: `ls`, `get`, `put`,
Dateien gleich; ohne Verschlüsselung weiter in Ordnung).
Dazu auf Wort des Nutzers (29.12.2026) die beiden ext-Korrekturen fa8868a6 und
004e8944 (`docs/EXT-SCHREIBEN.md`), in QEMU und 86Box geprüft.
Ebenso die zweite Durchsicht oben (439a1625, 192691c0, Pipes), in QEMU
geprüft. Gefundene Fehler kommen seitdem ohne Rückfrage in 6.8.2 und 5.8.1
(Entscheidung des Nutzers, 29.12.2026); die Freigabe bleibt auf sein Wort.
Am 30.12.2026 der Stillstand mit vier DOS-Boxen und 2 MB (`docs/BIGLOCK.md`,
5.8 nicht betroffen), auf `6.8` in QEMU und 86Box geprüft; die kürzere Suche
beim Auslagern bleibt in 6.9 (KTEXT2 ist auf `6.8` voll).
Ebenso (Entscheidung des Nutzers, 30.12.2026) der `VW_GFX`-Teil von
c57b0491 (Prüfung `tests/box/gfxt.c`), in QEMU geprüft.

AT-DOS 6.8.1 ist fertig (Auftrag des Nutzers, 28.12.2026: „mach auch eine
6.8.1 daraus“, Freigabe am selben Tag per Karte: „Beide freigeben“, zusammen
mit der 5.8): Zweig `6.8` = 6.8 plus Fehlerbehebungen von `main`, keine
neuen Funktionen: 14a5d404 Setup-CD am AHA-1542CF, 3f7d1c05 RTL8139 (ohne
die Sendeüberwachung der 6.9); nur in Teilen 52866041 (`dma_xfer` liest den
Busmaster-Status vor dem Anhalten, DF beim Schreiben ist ein Fehler),
458355eb (`NET USE /RESTORE` für Drucker), b4799ff4 (SSH mit umgeleiteter
Eingabe, Anführungszeichen) und 9bb6fbd3 (SFTP meldet Schreibfehler). Anlass
war 9cd64cea: Der Klick auf ein Programm als Symbol traf die unsichtbaren
Kindfenster darunter (Word 6), und das Systemmenü nach dem Rechtsklick
schloss sich sofort wieder. Dazu 360d36db: Doppelklick auf das Systemfeld
eines maximierten Dokuments schließt es (Word 6, vom Nutzer gemeldet). Nicht
enthalten: das Zurücksetzen hängender Laufwerke und Karten, die
Mengenprüfung bei SCSI und USB-Sticks, SSHD, SCP, neue Werkzeuge und Treiber
(6.9). Ein Push auf `6.8` baut per CI das Release `v6.8.1` (neueste, löscht
`test-6.8.1`), `v6.8` bleibt daneben stehen. Quellen wie Testfassung Build
2982 (4ac68506), danach nur CI und Doku. Text: `docs/releases/6.8.1.md`.
Geprüft: QEMU neben der 6.8 (jede fünfte DMA absichtlich um einen Sektor
verkürzt: 6.8 startet nicht einmal, 6.8.1 kopiert `\DOS` fehlerfrei; SSH,
SFTP und Netzdrucker gegen OpenSSH und Samba, SFTP dazu mit einem
Schreibfehler auf der Zielplatte) und 86Box (386DX/40 mit AHA-1542CF:
Setup-CD bis SETUP; P3B-F: UDMA 2, 371 Dateien gleich, RTL8139C+ mit DHCP
und PING). Am AHA-1542CF mit zwei Platten braucht der CD-Start in SCSISelect
„BIOS Support for More Than 2 Drives“ = Enabled (vom Nutzer auf dem 286 mit
der 5.8 bestätigt, `docs/FUNKTIONEN.md` „Setup-CD“). Symbole: Word 6 auf
`main`, NOTEPAD mit Rechtsklick neben der 6.8 (QEMU), Win16-Testreihe 16 und
256 Farben wie bei der 6.8, die neuen Sätze MDI5/MDI6 wie Windows 3.11. Word
6 hat der Nutzer mit Build 2970 (Symbol) und danach („word schließt jetzt“)
bestätigt, in 86Box nicht geprüft. Nicht nachgestellt: Gerätefehler (DF).
Drucken auf eine Netzwerkfreigabe ist nicht mit einem echten Drucker
getestet, am Testserver (Samba) schlug es wie mit der 6.8 fehl.

AT-DOS 5.9 freigegeben (entschieden am 31.12.2026): Zweig `5.9`, Release `v5.9`
(`--latest=false`), Einzelheiten in `docs/VERSIONEN.md` auf `5.x`.

AT-DOS 5.8 freigegeben (Entscheidung des Nutzers, 28.12.2026: „Beide
freigeben“): Zweig `5.8`, Release `v5.8` (`--latest=false`), Einzelheiten in
`docs/VERSIONEN.md` auf `5.x`.

AT-DOS 6.8 ist fertig (Entscheidung des Nutzers, 28.12.2026: „Ja, jetzt
freigeben“): Zweig `6.8` = Stand der Freigabe, ein Push dorthin baut per CI
das Release `v6.8` (neueste); `v6.7.1` seitdem mit `--latest=false`. Eine
eigene Testfassung gab es nicht, geprüft wurde `latest`. Quellen wie Build
2911 (9246b4d9), danach nur CI, Doku und die dritte `@FEST`-Zeile in
`gui/native.txt`. Prüfungen: „Betatest der 6.8“ weiter unten; der Nutzer hat
Setup-CD, USB-Tastatur, MSD und SSH mit Build 2900 selbst ausprobiert (86Box,
P3B-F). Im Release-Text steht auf seinen Wunsch, dass nur in 86Box und QEMU
geprüft wurde und echte Rechner eine Datensicherung brauchen. Auf dem Zweig
`6.7` steht in build.yml noch `--latest`: dort vor dem nächsten Push ändern,
sonst wird `v6.7.1` wieder die neueste. Text: `docs/releases/6.8.md`.

AT-DOS 6.8 (seit 25.12.2026 auf `main`, Entscheidung des Nutzers: 6.7 und
5.7 sind eingefroren): `VERSION` auf `main` steht auf 6.8 (`FAPI_VERSION`
0650h, OEM „ATDOS6.8“). Fehlerbehebungen für 6.7 weiter auf `main` und per
`cherry-pick -x` auf `6.7`. Inhalt: `docs/FAHRPLAN.md` „6.8“. Fertig ist die
`WIN16.DLL` (`docs/GUI-WIN16.md`), dazu die Systemsteuerung nach
Windows NT 3.51 und die Diagnose (`SYSINFO.EXE`, `docs/GUI-NATIV.md`
„Ausbau 6.8“, „Diagnose“), das Fenster für die CONFIG.SYS (`CFGEDIT.EXE`,
`docs/WERKZEUGE.md` „CFGEDIT“) und lange Namen in den Dateidialogen
(`docs/GUI-WIN16.md`), außerdem Win32s Stufe W1 bis W4
(FreeCell, WinImage, SPlot, TechGraf samt OLE und NCSA Mosaic laufen, dazu das RTF-Textfeld `RICHED32.DLL` sowie Listen und Bäume wie Windows 95 in `COMCTL32.DLL`; seit 26.12.2026 lange Dateinamen und kleine Funktionen für Windows-95-Programme, WinZip 6.3 läuft, Threads, Ordnerwahl, Pfade und EMF-Bilder, eine eigene `WING32.DLL`, `docs/WIN32S.md`), und Borland Pascal 7.0 und
Borland C++ 3.1 laufen in der DOS-Box (`docs/DOSBOX.md`), die Druck-Taste legt
Bildschirm oder Fenster in die Zwischenablage, Paintbrush ist neu und deutsch
(Text, Rückgängig, Drucken), Notizen druckt und fügt Uhrzeit/Datum ein, der
Rechner hat eine wissenschaftliche Ansicht, neu sind Zeichentabelle,
Ablage-Betrachter, Solitär, Terminal, Kalender, Makrorecorder,
Objekt-Manager und Schreibprogramm (`docs/GUI-NATIV.md`
„Zubehör 6.8“), und die Oberfläche druckt auf Nadeldruckern von Epson und
IBM (`docs/GUI-WIN16.md` „Nadeldrucker“). MIDI-Eingang und einstellbarer
MIDI-Mapper: `docs/MULTIMEDIA.md` „Stufe 5“ und „Stufe 6“ (mit echtem MIDI-
Gerät nicht getestet); Dekompressoren für fremde Programme und MCIWnd:
ebenda „Stufe 7“. Alle Programme der Oberfläche haben eine Hilfe auf Deutsch
und Englisch (F1, `docs/WINHELP.md` „Eigene Hilfe“). Der PIF-Editor
`PIFEDIT.EXE` stellt DOS-Programme einzeln ein (27.12.2026, `docs/DOSBOX.md`
„PIF-Dateien und PIFEDIT“). Die Win16-Schnittstelle schließt die letzten
Lücken zu Windows 3.1, die Programme rufen: Schriftumrisse und
Unterschneidung, selbst gezeichnete Menüs, Leitungen der seriellen
Anschlüsse, Netzlaufwerke, Dateien aus dem Datei-Manager auf Programme
ziehen (27.12.2026, `docs/WIN16-TEST.md` „Lücken bis zur 6.8“).
Das Terminal der Oberfläche verbindet auch über SSH und Telnet und merkt
sich Verbindungen (27.12.2026, `docs/GUI-NATIV.md` „Zubehör 6.8“).
`ATDOS.SYS` ist von 376 auf 278 KB geschrumpft: Der Code der DOS-Box liegt
in `\DOS\SYSTEM\BOXCODE.BIN` und wird erst mit der ersten Box geladen,
keine Funktion entfällt (27.12.2026, `docs/BOXCODE-BEDARF.md`).
Der Dateimanager FM hat eine Menüleiste, und auf ext2/ext3 folgt AT-DOS Links
und legt sie an (27.12.2026, `docs/WERKZEUGE.md`, `docs/EXT-SCHREIBEN.md`).
Die Umgebungsvariable `DOSBOX` heißt jetzt `MDOS` und nennt nur noch den Ordner
der DOS-Box (`X:\DOS\MDOS`; eigene Stapeldateien mit `%DOSBOX%` anpassen,
27.12.2026, `docs/DOSBOX.md`).

AT-DOS 6.7.1 freigegeben (Entscheidungen des Nutzers, 26.12.2026: „Ja, auch
5.7.1“, Freigabe 27.12.2026): Zweig `6.7` = 6.7 plus Fehlerbehebungen von `main`, keine neuen
Funktionen: 295164d0 lange Namen bei knappem Speicher, 2dbe8892 Textfelder
(mit etwa zehn offenen Notizen stand die Oberfläche), 6cbfcbe9 COM1–COM4
über den Interrupt, 7c9d3f26, 125d0ffa, 8d6152d5, 8d332a8f; nur in Teilen
328ef74a (`GetDIBits`, `_lwrite`), 9b56cb76 (`StretchDIBits`), 3247bbd0
(`menu_abort`), 8d670305 (keine leere Sitzung nach `START GUI`), 5a72b12b
(`PolyPolygon`), 46fcb877 (`nFilterIndex`); CLI/STI in Win16-Programmen
eigens in `ne_cmos`. Die Druckmodule liegen auf Diskette 6, Diskette 3 war
voll. Nicht enthalten: neues Zubehör, Win32, neue Treiber, der Umbau für
Borland und StarOffice. Quellen wie Testbuild 2723
(2664f2e1), danach nur CI und Doku. Ein Push auf `6.7` baut per CI das
Release `v6.7.1` (neueste, löscht `test-6.7.1`); `v6.7` bleibt stehen. Text:
`docs/releases/6.7.1.md`. Geprüft: QEMU (Win16-Testreihe mit 16 und 256
Farben ohne neue Abweichung; zwölf Notizen: 6.7 bleibt stehen, 6.7.1
nicht; `START GUI` mit 4 MB) und 86Box – 386DX/40 4 MB (12.000 Zeichen mit
9.600 Baud ohne Verlust, 6.7 verliert dabei 30) und P3B-F, Oberfläche auf
beiden. Dieselben Behebungen für den 286: 5.7.1 (`docs/VERSIONEN.md` auf
`5.x`), Release `v5.7.1`.

AT-DOS 5.7 freigegeben (Entscheidung des Nutzers, 26.12.2026: „Beide
freigeben“): Zweig `5.7`, Release `v5.7` (`--latest=false`), Einzelheiten in
`docs/VERSIONEN.md` auf `5.x`.

AT-DOS 6.7 ist fertig (Entscheidung des Nutzers, 26.12.2026: „Beide
freigeben“): Zweig `6.7` = Stand der Freigabe, ein Push dorthin baut per CI
das Release `v6.7` (neueste, löscht `test-6.7`); `v6.6.2` seitdem mit
`--latest=false`. Quellen wie Testbuild 2674 (3a6e4122), danach nur CI,
Doku und die zweite `@FEST`-Zeile. Build 2674 = 2670 plus die Korrektur für
doppelte Zeilen mit `AHCI.SYS`, `VIOBLK.SYS` und `VIOSCSI.SYS`, auf Wort des
Nutzers mit hineingenommen. Geprüft: Setup von der CD auf dem P3B-F
(86Box), AHCI und Geräte-Manager in QEMU. Auf dem Zweig `6.6` steht in
build.yml noch `--latest`: dort vor dem nächsten Push ändern, sonst wird
`v6.6.2` wieder die neueste. Text: `docs/releases/6.7.md`.

AT-DOS 6.7 zur Prüfung (Entscheidung des Nutzers, 25.12.2026: „Erst die
zwei Reste, dann Testfassung“): Zweig `6.7` = Stand von `main` nach dem
Gesamttest. Ein Push dorthin baut per CI nur die Testfassung `test-6.7`
(Vorabversion, nicht neueste); `v6.6.2` bleibt die neueste. Die Freigabe
als `v6.7` gibt nur der Nutzer. Bis dahin Fehlerbehebungen auf `main` und
per `cherry-pick -x` auf `6.7`. Text: `docs/releases/6.7.md`.
Nachgezogen am 25.12.2026: 3f505699 (Excel-Tabelle in Word) und die
Nummer von `ScrollWindow` in `gui/native.txt`, die auf `main` um zwei
verrutscht war: beim Task-Manager aus 6.6 rollte der Verlauf unter 6.7
nicht mehr (in QEMU vorher/nachher geprüft). `# @FEST` hält die
freigegebenen Nummern beim Bauen fest; seit der Freigabe von 6.7 steht dort
eine zweite Zeile hinter der letzten Funktion. Ein mit `test-6.7` Build
2488 oder früher auf `main` gebautes Programm für die Oberfläche neu
übersetzen.

Gesamttest der 6.7 (24.12.2026, `main`; Auftrag des Nutzers, die Freigabe
gibt er selbst):
- Setup: neu von Disketten (FAT16) und CD (FAT32, HPFS, ext3) in QEMU, von
  CD englisch auf leere Platte in 86Box (P3B-F); Aktualisieren von 6.6.2
  über Disketten und CD in QEMU, über CD auch im P3B-F.
- Win16-Testreihe 0 ungeklärt: QEMU, 386DX/40 mit 4 MB, P3B-F. 386SX mit
  2 MB als Rauchtest. Zwei DOS-Boxen auf dem 386DX mit 4 MB.
- Office 4.3c: Setup, Word, Excel, PowerPoint; Excel-Tabelle und Graph in
  Word mit Microsofts OLE-DLLs (QEMU, Excel-Tabelle auch P3B-F).
- OS/2-Schicht, Threads, FPU, USB (UHCI/OHCI/EHCI), DC-390, CONVERT /GROW
  (FAT16, FAT32, ext3 – Prüfung mit fsck, Inhalt gleich), GPT-Platte,
  DISKMAN, DEVMGR und Systemsteuerung auf Englisch in QEMU.
- Behoben: OLE mit fremden DLLs (Freigabe, DosDup, SendMessage),
  Plattenprüfung beim Start scheiterte an `RUN=`-Diensten, englisches
  Setup mit deutscher Tastatur, Start von CD fragte auf dem P3B-F nicht
  nach der Platte (Setup lief im Kreis), FDISK /STATUS bei GPT und ext.
- Danach behoben (25.12.2026): beim Start von Diskette 1/CD keine Zeile
  mehr für `RUN=`-Programme, die auf einer späteren Diskette liegen
  (`run_boot`; QEMU, 86Box P3B-F von CD); CHKDSK ohne /F auf HPFS, ext und
  exFAT meldete im Betrieb immer „nicht sauber abgemeldet“, weil die
  Kennung auf der Platte gesetzt ist, solange das Laufwerk eingehängt ist –
  jetzt zählt der Stand beim Einhängen (`FSI_DIRTY`; QEMU mit HPFS und
  ext3, exFAT nur gebaut; Prüfung nach hartem Ausschalten unverändert).
- Danach behoben (25.12.2026, beim Rückport auf dem 286 gefunden): Excel-
  Tabelle in Word konnte je nach Zeitverhalten abstürzen – Words OLE-Aufruf
  lief, während Excel beim Start auf eine Antwort von Word wartete; Querrufe
  kommen jetzt erst aus der Nachrichtenschleife (`send_msg`,
  `user_get_msg`). `LocalLock` meldet Griffe hinter der Segmentgrenze als
  ungültig (Excel sucht in der Halde von GDI). QEMU: Word/Excel, RUNALL 0
  ungeklärt; 86Box auf dem 286 mit 5.7.
- Danach behoben (25.12.2026): Menü öffnen stürzte bei 256 Farben und mehr je nach Zeitverhalten ab
  (vom Nutzer gemeldet: Word, Info, Systeminformation, dann „Ansicht“):
  `gdi_save` (Hintergrund unter dem Menü sichern) nahm mit `row8` das Ziel
  der letzten Ausgabe, und das konnte noch eine Bitmap des Programms sein.
  Danach hing die Oberfläche: das Menü des beendeten Programms behielt Maus
  und Tastatur, auch das OK der Fehlermeldung; `menu_task_end` gibt sie jetzt
  frei. Vor der Fehlermeldung zeichnen die übrigen Programme neu (höchstens
  2 s), damit vom beendeten nichts stehen bleibt. QEMU (Win16-
  Testreihe 0 ungeklärt) und 86Box (386DX/40, 16 MB, ET4000/W32i) mit einem
  Testprogramm: vorher Absturz und Hänger, danach nicht mehr; Word auf dem
  286 mit 5.7.
- Betatest (25.12.2026, Auftrag des Nutzers: ohne Prüfplan durchklicken,
  Build 2609): acht Fehler gefunden und behoben – Start von Windows 3.11
  mit 4 MB (`docs/DOSKERN.md`), Alt+Tab zu Programmen mit Meldung, zu
  Symbolen und zu minimierten Vollbild-Fenstern, höchstens 12 Programme,
  16 Zeitgeber, Tasten in der Meldung „Programm starten“ (alle
  `docs/GUI-NATIV.md` „Alt+Tab“), `START` eines Programms der Oberfläche
  im CMD-Fenster; dazu Textzeile in Reversi. QEMU (Win16-Testreihe 0
  ungeklärt, W32UTEST gleich), 86Box 486 DX-33 mit 4 MB.
- Betatest auf dem P3B-F (26.12.2026, 86Box, 256 MB, Setup-CD auf leere
  Platte, Trio3D/2X und Millennium II): die Plätze von `USBSTOR.SYS` ohne
  Stick standen in FDISK, CFDISK, DISKMAN und MSD als „Festplatte, nicht
  lesbar“, auch nach dem Abziehen (`count_disks` in partlib.c,
  `hot_drop`), `DIR` zeigte danach ein leeres Laufwerk; beim Umstellen von 16 Farben auf
  High Color überdeckte das leere Schattenbild, was die Karte schon
  gezeichnet hatte (`gdi_mode`, `docs/GUI-NATIV.md`); kein Ton, wenn USB
  oder Netz an IRQ 5 liegen (`docs/TREIBER.md`); MSD zeigte nur sechs
  Treiber; FDISK kündigte am Ende einen Neustart an, wartete aber auf Esc.
  Dazu die Funde aus dem Betatest der 5.7 (286): Jahrhundert 19 im CMOS
  ergab 1980 (`rtc_stamp`), CD als Slave ohne Signatur (`IDE.SYS`),
  maximierte Gruppen im Programm-Manager (`mdi_act`), Dateien (WAV/MID/AVI
  öffnen `MEDIA.EXE`, CRD und HLP zugeordnet, Suchen ohne Punkt, ganze
  Pfade, CD-Größe, auch `DF`), Endung beim Speichern (`GuiFileDialog`) und
  die Kartei (`osfree/README.md`; auch nach einem Klick
  auf die Pfeile landet Getipptes auf der Karte). Windows 3.11 in der DOS-Box, Netz und
  Ton laufen dort. QEMU: Win16-Testreihe bytegleich.
- OS/2-1.x-Textprogramme fertig (27.12.2026, Entscheidung des Nutzers:
  „Ja, Textprogramme fertig machen“, nur `main`): Named Pipes, Zeitgeber,
  Meldungsdateien, Umgebung bei DosExecPgm, Signale und DosSetVec. Mit
  echter Software kamen fünf Fehler heraus, die fast jedes mit Microsoft C
  gebaute Programm trafen (`docs/OS2-1X.md` „Stufe 5“); ARJ, LH16, ZOO,
  ARC, Microsoft LIB und fünf Editoren laufen jetzt.
- Entwicklerpakete von Microsoft (27.12.2026, Disketten des Nutzers, nur
  `main`): Microsoft C 6.0 mit Programmer's WorkBench und QuickHelp,
  Fortran 5.1, BASIC PDS 7.1 und das Programmer's Toolkit 1.0 laufen als
  OS/2-Programme (`docs/OS2-1X.md` „Mit den Entwicklerpaketen“; neu
  Tastaturmonitor, vererbte Handles, `LIBPATH=`, serielle Anschlüsse über
  DosDevIOCtl), Microsoft C/C++ 7.0 samt CodeView in der DOS-Box
  (`docs/DOSBOX.md`, Speicher oberhalb 1 MB über INT 21h im Protected
  Mode). Dabei behoben: `LocalAlloc` ließ feste Blöcke bis zu zwei Byte
  kürzer als Windows 3.1, das Setup von C/C++ 7.0 blieb deshalb stehen
  (steckt auch in 6.7.1, Kandidat für 6.7.2).
- Visual C++ 1.5 (27.12.2026, CD des Nutzers, nur `main`): Setup,
  Visual Workbench, App Studio, AppWizard und CL/NMAKE in der DOS-Box
  laufen (`docs/GUI-WIN16.md` „Visual C++ 1.5“). Dabei behoben und auch in
  6.7.1 enthalten, also Kandidaten für 6.7.2: Strukturen der Nachrichten
  auf dem Stapel, Menüname einer Klasse, Atomtabelle, Genauigkeit in
  `wsprintf`, Vorgabegröße von MDI-Kindern, Listen auf ganze Zeilen,
  Stilbits von Kind-Dialogen, eigener Rahmen, mehr als 8 Programmgruppen,
  DPMI 000Dh, dazu im Kernel: Schloss ein Programm eine von
  mehreren `DosDup`-Kopien eines Pipe-Endes, galt das ganze Ende als zu.
  Programmpfade mit `/` meldete `GetModuleFileName` ungewandelt.
  **Kernel-Panik** durch ein DPMI-Programm, das mit einem freigegebenen
  Selektor weiterläuft (CodeView 4, `docs/DOSBOX.md`). Plätze von MDI-
  Clients, Dialogen, Listen und Textfeldern blieben nach einem harten
  Programmende belegt.
  Nur 6.8: „Build“ in der Oberfläche (`docs/WIN32S.md` „Pipes und
  Textprogramme“).
- WordStar 7.0D für DOS und WordStar für Windows 2.0 (27.12.2026,
  Disketten des Nutzers, nur `main`): Die DOS-Fassung lief ohne Änderung
  (`docs/DOSBOX.md`), in der Windows-Fassung ließ sich nichts tippen
  (`docs/GUI-WIN16.md` „WordStar für Windows 2.0“). Behoben und auch in
  6.7.1 enthalten, also Kandidaten für 6.7.2: Rückgabe von Tastatur- und
  CBT-Haken, INT 21h 5Ah/5Bh aus Win16-Programmen, markiertes Muster im
  Dateidialog, WM_NCPAINT für Fenster ohne Rand.
- Delphi 1.0 (27.12.2026, Disketten des Nutzers, nur `main`): Setup,
  Umgebung, Übersetzen, Debugger und Beispiele laufen (`docs/GUI-WIN16.md`
  „Delphi 1.0“). Behoben und am Quelltext auch in 6.7.1 enthalten, also
  Kandidaten für 6.7.2: Startcode von DLLs in der neuen Task, TOOLHELP
  (Moduldatenbank, Segmentnummer, Stapelablauf), PM_NOYIELD, ungerader
  Stapelzeiger, Menü mit Alt allein und F10 aus Fenstern ohne Menü, höchstens
  16 Listen und 12 Kombinationsfelder, Lage und Rand der Listenfelder,
  weiße Dialoge bei CTL3D, `GetProcAddress` mit unbelegter Nummer (Absturz
  von ReportSmith/ODBC), Griffe aus `FindResource`, `EnumChildWindows` für
  den Desktop, INT 21h mit `/` im Pfad, Haltepunkte im laufenden
  Fensterprogramm (auch Borland C++ 4.52), Klasse über den Besitzer eines Speicherblocks (Formulare
  mit TMemo), DDEML (CONVINFO, Absturz des Servers beim Schließen), Menüs per
  Tastatur, `&` beim Umbruch, Dialogtexte als Nummer.
  Nach dem letzten Testlauf (28.12.2026, Entscheidung des Nutzers: „Noch in
  die 6.8 einbauen“): Der Objekt-Manager spricht auch OLE 1 über DDE,
  „Objekt einfügen“, Paket geht damit auch mit den OLE-DLLs von Microsoft aus
  dem Delphi-Setup (`docs/GUI-WIN16.md` „OLE 1“). Dabei behoben, am
  Quelltext auch in 6.7.1 enthalten (Kandidaten für 6.7.2): Zeitgeber
  blieben nach dem Ende ihres Fensters übrig und trafen das nächste mit
  derselben Nummer; ein neu eingefügtes Objekt war mit dem eingebauten OLE 2
  beim zweiten Öffnen leer (Datenverlust); `IsBadReadPtr` & Co. hielten
  Blöcke über 64 KB für ungültig; der gerade gezeigte OLE-Server lag hinter
  dem Container.
- Diskettenabfrage im SETUP (28.12.2026, Entscheidung des Nutzers: „Alles
  in die 6.8“): nennt den Grund, prüft die Version, listet Fehlendes am
  Ende auf, F3 mit Rückfrage; Kernel hängt A: beim Start von Diskette
  nach einem Zugriff ohne Diskette wieder ein (`docs/FUNKTIONEN.md`
  „Bauen“; steckt auch in 6.7.1, Kandidat für 6.7.2).
- Westwood Monopoly (Win32s, WinG; 27.12.2026, CD des Nutzers, nur
  `main`): Setup, Partie und Netzspiel laufen (`docs/WIN32S.md` „Westwood
  Monopoly“). Am Quelltext auch in 6.7.1 enthalten, also Kandidaten für
  6.7.2: Zeitgeber über 65.526 ms, Reihenfolge der Zeitgeber, FD_READ,
  halbe Sätze bei `send`, GetDriveType für CDs, DIB-Abschnitte.
- Visual Basic 4.0, 16 Bit (27.12.2026, CD des Nutzers, nur `main`):
  Setup, Entwicklungsumgebung, übersetzte Programme, alle 36 Beispiele,
  OLE-Automatisierung und Datenbank laufen (`docs/GUI-WIN16.md` „Visual
  Basic 4.0“). Behoben und am Quelltext auch in 6.7.1 enthalten, also
  Kandidaten für 6.7.2: Task-Handles als Selektoren, `GetCurrentTask`
  liefert 0, `GetModuleHandle` für OLE, Suche neben dem Aufrufer in
  WinExec, Startverzeichnis aus Programm- und Datei-Manager, Meldung des
  Kombinationsfelds, Stapelzugabe, WM_SYSCHAR ohne Menü, `SetMenu`, Lesen
  über 64 KB, `CreateBitmap` mit vier Ebenen.
- Terminal meldete beim ersten SSH-Versuch „Es sind zu viele Verbindungen
  offen“ (vom Nutzer gemeldet, 27.12.2026): die 40 Plätze für
  Kernelsegmente waren belegt, die Named Pipe bekam keinen mehr. Mit
  256 MB und vielen Treibern in QEMU nachgestellt; `NKSEG` 64, eigene
  Meldung dafür. Betrifft in 6.7.1 alles, was zur Laufzeit ein
  Kernelsegment braucht (Kandidat für 6.7.2).
- Terminal (28.12.2026, Fund aus der 7.x, in QEMU nachgestellt): War COM
  offen und man wählte im Verbindungsdialog SSH oder Telnet, wurde COM
  sofort getrennt, auch bei „Abbrechen“. „angehalten (XOFF)“ steht jetzt
  auch während einer Textübertragung in der Statuszeile.
- `GUI` in einer zweiten Sitzung, während die Oberfläche schon läuft
  (vom Nutzer gemeldet, 27.12.2026): fiel auf 640x480 mit 16 Farben
  zurück, eigene Programme wie der Programm-Manager bekamen keine
  Verbindung. Jetzt eine Meldung mit Hinweis auf Alt+Esc
  (`docs/GUI-NATIV.md` „Verbindung“; steckt auch in 6.7.1, Kandidat für
  6.7.2).
- Eingehängte Laufwerke (27.12.2026): DELTREE, `DEL /S`, Datei-Manager und
  PACKDISK löschten durch MOUNT=/JOIN hindurch das andere Laufwerk mit;
  jetzt bleibt es stehen, DELTREE nennt außerdem den Grund, wenn etwas
  stehen bleibt (`docs/WERKZEUGE.md`; steckt auch in 6.7.1, Kandidat für
  6.7.2: `apps/mnt.c`, DELTREE, CMD, WINFILE, PACKDISK, FM, `is_dir` in
  util.c, `in_use` in kernel.c – ohne die Teile mit `DosReadLink`).
- SSH und SFTP (27.12.2026): `DosQTicks` läuft nach 655 s um; fiel das in
  eine Wartezeit, trennte der Kunde zu früh mit „Keine Antwort vom
  Server“, und SFTP zeigte falsche Zeiten und KB/s (`apps/ssh.c`,
  `apps/task_sftp.c`; steckt auch in 6.7.1, Kandidat für 6.7.2; auf `5.x`
  ae0799b6).
- Betatest der 6.8 (27.12.2026, Auftrag des Nutzers: „etwas Beta-Tester
  spielen“ und dabei den Code durchsehen, nur `main`): Der Kalender verlor
  die offenen Termine, wenn man eine Datei öffnete, die kein Kalender ist,
  konnte beim Drucken in den falschen Tag schreiben und meldete einen
  Fehler beim Schließen der Datei nicht; „Neu“ im Terminal behielt
  Anschluß und Tempo der vorigen .TRM-Datei; „Info“ im Hilfe-Menü von 15
  Programmen hatte denselben Buchstaben wie „Inhalt“ (jetzt `I&nfo...`);
  das Mausrad schob kurze Texte ganz aus dem Eingabefeld
  (`docs/GUI-NATIV.md` „Mausrad“); „Ländereinst....“ mit vier Punkten,
  „1 Klänge“ im Klangbank-Fenster. Nur beim Lesen gefunden: der
  Makrorecorder gab Speicher nicht frei, wenn schon ein anderes Programm
  aufzeichnet, MCIWnd prüfte die Länge langer Befehle nicht.
  QEMU (Win16-Testreihe 0 ungeklärt), 86Box P3B-F mit AWE32 und
  ECC-Speicher (Klangbank mit der Maus, Speicherfehler in der Diagnose,
  Rad, Kontextmenü); Druckfehler im Kalender, die beiden nur gelesenen
  Funde und Win32-Programme nicht eigens nachgestellt.
  Zweiter Durchgang am selben Tag: Mit 4 MB ging neben einer DOS-Box
  kein zweites Fenster mit DOS-Box oder Befehlszeile mehr auf („Das
  Programm läßt sich nicht starten“): der Bildschirmpuffer der neuen
  Sitzung kam aus `mem_alloc`, das nichts auslagert – `DosExecPgm`
  schafft jetzt mit `mem_get` Platz, ebenso das Laden von .COM-Dateien
  in die Box (`docs/SPEICHER.md`; steckt auch in 6.7.1). `command` unter
  „Neuer Task“ und „Ausführen“ und aus Win16-Programmen (`WinExec`
  kennt `\DOS\MDOS`). Terminal: eingefügter Text geht vollständig durch,
  auch wenn die Gegenstelle anhält (vorher Verlust ab etwa 2 KB), ein
  Lesefehler bricht XMODEM ab, statt als Dateiende zu gelten. Kalender:
  Vorwarnung auch über Mitternacht. AVI: beschädigte Dateien (Blocklänge
  über das Dateiende, Tonformat mit Nullen) hielten die Oberfläche an.
  Ton: bei 4 bis 5,4 kHz fehlte das Ende (`drivers/audlib.h`, Frist zu
  kurz), Gravis Ultrasound bricht eine laufende Übertragung beim
  Anhalten ab, SB16 hält beim Entladen auch die Aufnahme an. Geprüft:
  Win32-Reihe (alle Programme mit 16 MB, sechs mit 4 MB) und
  Win16-Testreihe 0 ungeklärt, acht Programme samt Befehlszeile und
  DOS-Box mit 4 MB in QEMU; 86Box 386DX/40 mit 4 MB: zwei DOS-Boxen
  neben der Befehlszeile, Wiedergabe und Aufnahme mit Gravis Ultrasound
  und Sound Blaster 16 (Mitschnitt nach Tonhöhe ausgewertet). Der
  Lesefehler bei XMODEM ist nur gelesen, nicht nachgestellt.
  Dritter Teil am selben Tag, größere Programme und ältere Rechner:
  6.7.1 mit der Setup-CD aktualisiert, von sieben Disketten neu
  eingerichtet, Office 4.3c eingerichtet (Word, Excel, PowerPoint,
  Excel-Tabelle in Word, Drucken), WordPerfect 6, CorelDRAW 5,
  PageMaker 5, StarOffice 4 und Lotus 1-2-3 5 (QEMU); 86Box 486 mit
  Matrox und 4 MB sowie 386SX mit 2 MB. Dabei behoben
  (`docs/GUI-WIN16.md` „Lotus 1-2-3, StarOffice und PageMaker“): Das
  Setup von Lotus stürzte ab (seit 6.6, auch in 6.7.1), das von
  StarOffice löschte Programmdateien, PageMaker startete nicht, eine
  fehlerhafte DLL konnte beim Entladen die ganze Oberfläche beenden.
  Zuletzt mit dem PIF-Editor, der OS/2-Schicht Stufe 5 und den neuen
  Win16-Funktionen zusammen: Alt+Buchstabe öffnete in Hauptfenstern, die
  `IsDialogMessage` nutzen (PIF-Editor), weder Menü noch Systemmenü
  (`gui/dlg.c`). PIF-Datei angelegt und gestartet, Datei auf Notizen
  gezogen, OS/2-Prüfprogramme ohne Fehler (QEMU, PIF-Editor auch mit
  4 MB).
  Mit `LANG=EN` blieben kurze Menüpunkte und Felder deutsch („Neu“ in
  fünf Programmen, „Tag“, „Von“/„Bis“, „Höhe“, „Gerät“): übersetzt, und
  `tools/nls.py` meldet solche kurzen Texte jetzt beim Bauen.
  Rief eine DLL beim Laden eine Funktion, die es nicht gibt
  (unvollständig installiertes StarOffice), blieb die ganze Oberfläche
  stehen; jetzt nennt eine Meldung die fehlende Datei.
  Nachtrag, zuerst auf dem 7.x-Zweig gefunden: FDISK, CFDISK und der
  Festplatten-Manager lasen bei Datenträgern ohne Partitionstabelle
  (viele USB-Sticks) den Startcode als Tabelle; Schreiben hätte das
  Dateisystem beschädigt (`docs/WERKZEUGE.md` „Datenträger ohne
  Partitionstabelle“). Auf Netzlaufwerken zeigte ein zweites `DIR`
  Änderungen anderer Rechner nicht (SMBCLI holt die Liste jetzt neu,
  wenn sie über eine Sekunde alt ist). `COPY datei NUL` fragte nach dem
  Überschreiben. QEMU mit USB-Stick (FAT), NTFS-, exFAT-, MBR- und
  GPT-Datenträger, Netz gegen Samba; steckt auch in 6.7.1.
  Abschlussdurchgang (27.12.2026, bis dahin nicht gelesener Code): Der
  Rechner blieb bei „3 + ( =“ stehen und teilte durch Zahlen ab 10^23
  falsch; die Zwischenablage-Anzeige blieb bei Text über 64 KB stehen
  (sie zeigt jetzt die ersten 64 KB). Tastaturmonitor der OS/2-Schicht:
  leerer Puffer meldet 383 statt 381, ein lesender Thread endet nach
  DosMonClose. Win32: Linien nach `PolyBezierTo` in einem Pfad begannen
  eine neue Figur; beim Abspielen von Metafiles malte `FrameRgn` die
  ganze Fläche statt nur den Rand. NE2000 als PCI-Karte teilt ihren IRQ
  mit anderen PCI-Karten (vorher „belegt“ und Abfragebetrieb), die
  Meldung nennt jetzt die Nummer. Alles bis hier in QEMU vorher/nachher
  nachgestellt außer dem Metafile-Rand, NE2000 dazu in 86Box (P3B-F mit
  RTL8029AS). Nur beim Lesen gefunden: ein wartender Win32-Thread, den
  `TerminateThread` beendet, hinterließ Zeiger auf seinen Stapel, und ein
  angehaltener OS/2-Thread konnte beim Programmende eine Marke
  hinterlassen, die das nächste Programm auf seinem Platz anhält; dazu
  kleine Speicherlecks in `win32/gdi/`. Win32-Reihe und
  Win16-Testreihe 0 ungeklärt.
  Letzter Testlauf (28.12.2026, Stand 72327537, ab hier nur noch
  Fehlerbehebungen): Win16-Testreihe, Win32-Reihe und
  OS/2-Prüfprogramme ohne Abweichung; Windows 3.1 in der DOS-Box
  eingerichtet und bedient (QEMU, 86Box 386DX/40 mit 4 MB); Setup-CD auf
  dem P3B-F mit HPFS und allen Zusatz-Programmen, FM, PIF-Editor, MSD
  (86Box); 386SX mit 2 MB samt DOS-Box und Oberfläche (86Box); Visual
  Basic 4.0 und Delphi 1.0 eingerichtet (QEMU) und auf dem 386DX/40 mit
  8 MB je ein Programm darin gestartet (86Box); SSH im Terminal (QEMU). Das
  Setup von Westwood Monopoly lief zehnmal durch (QEMU 4 bis 64 MB,
  einmal 86Box P3B-F), der einmalige Absturz kam nicht wieder. Einziger
  Fund: MSD schnitt bei serieller Maus und Busmaus die Tastenzahl ab
  (serielle Maus in QEMU geprüft, Busmaus nur gelesen).
  Druckwarteschlange (28.12.2026, zuerst auf dem 7.x-Zweig gefunden):
  Während ein Programm die Schlange schrieb, galt sie für andere als leer.
  Ein laufender Druck brach ab und begann von vorn, gleichzeitig
  eingereihte Aufträge gingen verloren (Belastungstest in QEMU: 3 von 24
  kamen an, jetzt alle; `docs/WERKZEUGE.md` „PRINT“). Steckt laut
  Quelltext auch in 6.7.1.
  Nachprüfung nach dem OLE-Umbau (28.12.2026): Excel-Tabelle und Diagramm
  in Word 6 (QEMU, 86Box 386DX/40), Diagramm in PowerPoint 4, Zeitgeber
  und Pakete in Visual Basic 4.0: einfügen, ändern, zweimal öffnen,
  speichern, nichts verloren. Fund dabei, nicht vom Umbau: ein Rechtsklick
  auf ein Steuerelement weit unten löschte es in Visual Basic
  (Kontextmenü, `docs/GUI-WIN16.md`). Steckt laut Quelltext auch in 6.7.1.
  `SYS /A` (28.12.2026, zuerst auf dem 7.x-Zweig bemerkt) ließ die Hilfe
  der Oberfläche und vier DLLs für Win32s und OS/2 zurück und verkürzte
  `SHA256SUM.EXE`; in QEMU nachgestellt und behoben
  (`docs/FUNKTIONEN.md` „SYS“). Nur `main`.
  Danach in 86Box neu eingerichtet: 386DX/40 von den sieben Disketten
  (leeres Laufwerk und falsche Diskette gemeldet, A: danach wieder
  lesbar), P3B-F von der Setup-CD. Beide starten von der Platte samt
  Oberfläche, die kopierten Dateien sind bytegleich mit den Disketten.
- Schreibfehler (28.12.2026, Entscheidung des Nutzers: noch in die 6.8):
  Ging beim verzögerten Schreiben etwas verloren, meldeten COPY, XCOPY und
  alle anderen Programme trotzdem Erfolg. Jetzt erfährt es das Programm
  (`FAPI_ERR_WRITE`, neuer Aufruf `DosBufReset`), das Laufwerk wird beim
  nächsten Start geprüft, ext3 schreibt keinen halben Stand fest, und alle
  Plattentreiber werten das Leeren des Schreib-Cache aus. Steckt in allen
  Vorversionen; `docs/KERNEL.md` „Schreibfehler“.
  Unabhängige Nachprüfung (28.12.2026): COPY mit Platzhaltern löschte nach
  einem Fehler die zuletzt genannte Datei statt der beschädigten, bei genau
  256 verlorenen Sektoren blieb der Fehler unbemerkt, CHKDSK /F trug
  „sauber“ ein, obwohl die Korrektur nicht auf die Platte kam; alles
  behoben, CHKDSK auch in allen Vorversionen betroffen.
  CHKDSK nannte bei HPFS nur das erste Wort der Bezeichnung.
  Word speicherte nichts auf eine leere Diskette oder Platte und meldete
  auch nichts (Fund dabei, steckt laut Quelltext seit 6.6 in allen
  Fassungen, Kandidat für 6.7.2): INT 21h 4300h und 4Eh meldeten für einen
  leeren Stamm „Pfad nicht gefunden“ (3) statt „Datei nicht gefunden“
  (2 bzw. 18), `docs/GUI-WIN16.md`.
- Beispiele aus Visual C++ 4.1 (27.12.2026, Auftrag des Nutzers, nur
  `main`): 188 Programme für Win32s gebaut und gestartet, auch mit MFC;
  Funde behoben (`docs/WIN32S.md` „Beispiele aus Visual C++ 4.1“). Drei
  davon betreffen auch Win16 und stecken in 6.7.1 (dort nur am Quelltext
  geprüft): mit `RegSetValueEx` geschriebene Texte kamen verstümmelt an
  (`docs/REGISTRY.md`), Listen mit verschieden hohen Zeilen und das Bild
  eingebetteter Objekte (`docs/GUI-WIN16.md` „Funde aus den Beispielen
  von Visual C++“).

AT-DOS 6.5.1 (Entscheidung des Nutzers, 09.12.2026): Zweig `6.5.1` = 6.5
plus Korrektur von `kernel/pnp.c` (auf `main` 7277235): ein `switch` im
Startcode wurde eine Sprungtabelle, deren Offsets Watcom relativ zu ITEXT
statt zur Gruppe CGROUPI setzt (PTEXT liegt seit 6.3 davor) – jede
ISA-PnP-Karte führte beim Kaltstart zur Kernel-Panik
(`docs/INIT-SEGMENT.md`). Titel/VER/Bootsektoren „6.5.1“ (Titelzeile
zwei Zeichen weiter), `FAPI_VERSION` bleibt 0632h wie bei 5.3.1. Ein
Push auf `6.5.1` baut das Release `v6.5.1` (neueste), `v6.5` baut
seitdem mit `--latest=false`. Geprüft in 86Box (386DX/40, 3C509B im
PnP-Betrieb): Kaltstart ohne Panik.
Dazu die zweite PnP-Korrektur (main 3b0ff46, auf `6.5.1` bd067ff): die
Prüfung freier Ports las den PnP-Lese-Port mit und verlor so IRQ/DMA der
Karte; in 86Box mit der PCnet-ISA+ geprüft („ISA-PnP: ADV55AA 220h,
IRQ 5, DMA 3“).

AT-DOS 6.6.2 ist fertig (Entscheidung des Nutzers, 24.12.2026: „Jetzt
freigeben“; Quellen wie Testbuild 2442, 8d1fb87c, danach nur CI und
Doku): Zweig `6.6` = 6.6.1 plus acht Korrekturen von `main`:
b98674de Speichergröße bei falscher BIOS-Karte, 42441987 Speicherrest
beim Start der GUI, 3b2ab0ea Auswahllisten und Menüs in Excel per Maus,
f8882b99 Menü des Office-Managers, eba46182 Symboltabelle wächst,
f33734a3 Symbol von Access, f2067eb5 Treppe im Multimedia Viewer,
c8e915e4 grauer Pfeil gesperrter Kombinationsfelder. Ein Push dorthin
baut per CI das Release `v6.6.2` (neueste, löscht `test-6.6.2`); das
Release `v6.6.1` bleibt daneben stehen. Text:
`docs/releases/6.6.2.md`. Geprüft: QEMU
(Win16-Testreihe ohne neue Abweichung, 2 bis 1024 MB, 20 Starte der GUI
ohne Verlust, Excel 5) und 86Box – ASUS PCI/I-P5SP4 mit 8 MB (6.6.1 hält
dort beim Start mit „Kein Befehlsinterpreter“ an, 6.6.2 kopiert 600
Dateien und besteht CHKDSK) und 16 MB, 386DX/40 4 MB, P3B-F 8 MB
(Testreihe). Nicht enthalten: c110c4a3 (dieselbe Excel-Mappe zweimal
öffnen); 6.6.x stürzt dabei nicht ab, das zweite Excel meldet nur, es
könne die Mappe nicht finden.

AT-DOS 6.6.1 ist fertig (Entscheidung des Nutzers, 24.12.2026: „dann hauen
wir die 5.6.1 und 6.6.1 raus“; vorbereitet seit 23.12.2026, vom Nutzer als
Testbuild 2405, c9decf9d, geprüft, danach nur CI und Doku): Zweig `6.6` = 6.6 plus Korrekturen von `main`
(3a1d7424 Farben nach Alt+Esc bei 16 Farben, 2ba35bac DOS-Boxen bei
vollem Speicher samt Datenfehler, 50f208c9 Zeichensalat im Textfenster,
0dcb86bf Tasten der GUI im CMD-/DOS-Box-Fenster, 5fbc7489 Hänger der GUI
beim Nachladen von Win16-Code bei wenig Speicher, 9291bcfa IRQ und Speicher
gescheiterter Treiber freigeben (von Hand übertragen, ohne die 6.7-Dienste),
leere Hilfe im Office-Ratgeber (WINHELP, Makros der Themen), f772ad2b
GUI-Programme bei vollem Speicher ohne Fenster, 472a29a9 Programm-Manager
verschwand still, wenn ein anderes Programm ein leeres Laufwerk abfragte,
d242042c LDT-Vorrat für DLLs (PowerPoint, Druckmodul; von Hand übertragen),
bb7e7e4b SetWindowPos versteckt ohne zu deaktivieren (Access), a476f1d5
Mauszeiger als CURSORICONINFO (Office-Manager),
Ausnahme 13 der GUI beim Nachladen eigenen Codes mit 2 MB,
e6acb1e0 Tasten in Word nach „Tips und Tricks“,
Word, Excel, PowerPoint und Access zugleich (3c507684 wachsende
Fenstertabelle, dazu wachsende Klassentabelle und Palettenschleife),
Excel beim ersten Start (Haken systemweit, Kurzübersicht), letzter Dialog
des Office-Setups hinter dem Programm-Manager (`mdi_act`), veralteter
Inhalt beim Vorauslesen im Platten-Cache (f47c7378),
Segmentgrenze beim Wechsel in den Real Mode (`rm_int10`),
Symbol von Access (WM_QUERYDRAGICON), Alt+Tab-Feld ohne Nachzeichnen,
Mauszeiger läuft, während ein Win16-Programm rechnet (`SEG_PTRHND`),
Auswahllisten im Setup von Office und Access (ODA_FOCUS, gui/dlg.c);
dazu Platz für „6.6.1“ in Bootsektor und Titelzeile). Geprüft: QEMU und 86Box 386DX/40 4 MB –
SWPTEST mit 4 MB Prüfdaten und daneben DOS-Programme nacheinander:
6.6 endet mit Kernel-Panik, 6.6.1 läuft fehlerfrei durch.
Ein Push dorthin baute bis zur 6.6.2 per CI das Release `v6.6.1` (neueste);
das Release `v6.6` bleibt daneben stehen. Text: `docs/releases/6.6.1.md`.

AT-DOS 6.6 ist fertig (Entscheidung des Nutzers, 23.12.2026: „Beide
freigeben“): Zweig `6.6` = Stand der Freigabe (geprüfte Testfassung
Build 2246, fb679a9b, danach nur CI und Doku), ein Push dorthin baut per
CI das Release `v6.6` (als neuestes markiert, löscht `test-6.6`);
`v6.5.1` baut seitdem mit `--latest=false`. Release 6.5 ist als „ersetzt
durch 6.6“ gekennzeichnet (Workflow `release-hinweis.yml`), Tag und
Zweig bleiben. Text des Releases mit
allen Änderungen von 6.5 zu 6.6: `docs/releases/6.6.md` (die CI liest
ihn von dort). Vom Nutzer geprüft auf 386, 386SX, DX-33 und DX4-100
(86Box). Fehlerbehebungen für 6.6 auf `6.6` und `main` (bei Bedarf 6.6.1).

AT-DOS 6.6 zur Prüfung (16.12.2026, `docs/FAHRPLAN.md` Schritt 3): Zweig
`6.6` = Stand von `main`, ein Push dorthin baut per CI die Testfassung
`test-6.6` (Vorabversion, nicht neueste) mit allen fünf Disketten, IDE-
Platte, VHD und (seit 21.12.2026) der Setup-CD `atdos-cd.iso`. Gesamttest vorher: QEMU (Start, VER/MEM/CHKDSK, DOS-Box,
Setup von fünf Disketten auf eine leere Platte mit 8 MB, Neustart, GUI,
`fsck.fat` sauber), Win16-Testreihe RUNALL ohne neue Abweichungen (nur
die bekannten Pixelreste R_GDI 37, R_MF 4) in QEMU, 86Box 386DX/40 4 MB
AHA-154xC (dazu zwei DOS-Boxen gleichzeitig) und P3B-F 8 MB; 86Box
386SX/40 2 MB Rauchtest (Start, XCOPY, CHKDSK, Box, GUI). Zwei Funde
dabei behoben: Zwischenablage ohne Maus (5c770c1) und GUI-Start mit
2 MB nach A2 (0afccad, `docs/SPEICHER.md`). Fund des Nutzers in
`test-6.6` (17.12.2026, 86Box AIC7XXX, HPFS auf Einheit 0, FAT16 auf
Einheit 1): Diskette 1 lud `HPFS.IFS` nicht, C: fehlte; mit aktiver
Zeile kam HPFS erst als E: hinter allen FAT-Laufwerken – behoben
(Kernel lädt `IFS=HPFS.IFS` vor den Plattentreibern, Diskette 1 mit
aktiver Zeile, `docs/HPFS-NTFS.md`). Fund beim CD-Start (21.12.2026):
der 1-KB-Startstapel lief über und überschrieb `boot_f5`, `bios_pic`
und die Zeichensatz-Zeiger („Notstart“ in der Statuszeile) – kmain
läuft jetzt auf der 4-KB-Seite des Stapelfensters (`docs/KERNEL.md`),
auf `main` (912a360) und `6.6` (80bab7f); QEMU (CD, Diskette, Platte),
86Box P3B-F. Erst nach der Freigabe
durch den Nutzer kommt der Schritt für `v6.6` dazu (neueste; `v6.5.1`
dann `--latest=false`, Release 6.5 als „ersetzt durch 6.6“ markiert,
Tag und Zweig 6.5 bleiben, keine 6.5.2).

Was `6.6` und `main` unterscheidet (Stand 21.12.2026; `main` meldet sich
ebenfalls als 6.6, ist aber weiter):

- **Seit dem 17.12.2026 in `6.6` nachgezogen**: Multimedia (Systemklänge,
  Aufnahme, CD-Audio, AVI samt Cinepak und MSVIDEO), virtuelle Netzkarte
  `VNE2000.SYS`, Maus im Fenster der DOS-Box, kleinere Kernel-Tabellen,
  Setup-CD, Rückfrage zum MBR und zum Aktiv-Kennzeichen, Startstapel,
  Hänger beim Office-Setup, Korrekturen aus Access 2.0; seit 23.12.2026
  Task-Manager „Leistung“ (Säulen im Feld, ohne Flackern) und Systeminfo
  (Threads keine DOS-Boxen, BIOS-Suche nur einmal).
- **Nur auf `main`** (Ziel 6.7): Start von ext2/ext3 und exFAT und CONVERT
  FAT <-> ext (`EXT.IFS`, in `6.6` noch `EXT2.IFS`), Grafik-DDI `DISPLAY$`
  und `DRV_INFO`, Druckmodule (`.PDR`), PCMCIA, USB-DDI (USBD, OHCI, EHCI,
  USBSTOR, USBHID), USB-seriell als COM5 aufwärts (USBSER), Programm-Manager mit .GRP-Import, Eigenschaftsdialog,
  Autostart und [Restrictions], osFree-Zubehör, GW-BASIC, Zwischenablage für eigene GUI-Programme, DOS-Box-Code
  nur bei Bedarf, XMS/EMS mit Auslagerung (22.12.2026), NetBIOS (`VNETBIOS.SYS`, `NETBIOS.EXE`, `NETAPI.DLL`),
  OS/2-1.x-Schicht, FAPI-Angleichung an OS/2, native API.

AT-DOS 6.5 zur Prüfung (Entscheidung des Nutzers, 01.12.2026: „Mach erst
einmal die 6.5 zum Test fertig“): Titel/VER „AT-DOS 6.5“, `FAPI_VERSION`
0632h (VER zeigt „6.50“), Bootsektoren „6.5“. Ein Push auf `6.5` baut per
CI die Testfassung `test-6.5` (Vorabversion, nicht neueste) **mit** der
Oberfläche (WITH_GUI=1: GUI.EXE, eigene FX-Programme PROGRAMM/DATEIEN/
NOTIZEN/UHR/RECHNER/SYSINFO – auf `main` seit 03.12.2026 PROGMAN/WINFILE/
NOTEPAD/CLOCK/CALC, HALLOW, COREFONT). Erst nach der Freigabe
kommt der Schritt für `v6.5` dazu. Fehlerbehebungen dann auf `6.5` und
`main`.
Aufteilung danach (Entscheidung des Nutzers, 02.12.2026): kleine Tempo-
Verbesserungen der GUI (Laden beim Programmstart, Neuzeichnen beim
Schließen) und Fehlerbehebungen auf `6.5` und `main` -> bei Bedarf
**6.5.1** (wie 5.3.1/5.3.2); der große Umbau der Zeichenschicht (direkt
in den Bildspeicher mit den VGA-Latches statt Schattenbild, Abstand zu
Windows 3.1, `docs/GUI-NATIV.md` „Tempo gegen Windows 3.1“) nur auf
`main` für **6.6**. Seit 10.12.2026 (Wunsch des Nutzers) trägt `main`
Titel/VER/Bootsektoren „6.6“ und `FAPI_VERSION` 063Ch (VER zeigt 6.60).

AT-DOS 6.4 ist fertig (Entscheidung des Nutzers, 30.11.2026: „Ok.
Veröffentliche es.“): Zweig `6.4` = Stand der Freigabe (ohne GUI), ein
Push dorthin baut per CI das Release `v6.4` (als neuestes markiert,
löscht `test-6.4`); `v6.3` baut seitdem mit `--latest=false`.
Fehlerbehebungen für 6.4 auf `6.4` und `main`. Auf `main` ist der
IPC-Plan von 6.5 fertig (Stufen 1–7, docs/FAPI-IPC.md).

AT-DOS 6.4 zur Prüfung (Entscheidung des Nutzers, 26.11.2026: „der Stand
ohne GUI ist gut für 6.4“): Titel/VER „AT-DOS 6.4“, `FAPI_VERSION`
0628h (VER zeigt „6.40“), Bootsektoren „6.4“. Ein Push auf `6.4` baut per
CI die Testfassung `test-6.4` (Vorabversion, nicht neueste) mit
`WITH_GUI=0` (build.sh: GUI.EXE, HALLOW.EXE, COREFONT.EXE nicht auf Platte
und Disketten; gebaut werden sie trotzdem, der NE-Lader im Kernel bleibt).
Erst nach der Freigabe kommt der Schritt für `v6.4` dazu. Fehlerbehebungen
dann auf `6.4` und `main`. In QEMU geprüft: Start von Platte, VER.

AT-DOS 6.3 ist fertig (Entscheidung des Nutzers, 21.11.2026: keine
Fehler gefunden, Anmeldung am Samba-AD geht – „so wie immer“): Zweig
`6.3` = Stand der Freigabe (mit FreeDOS in der Box; der eigene Box-Kern
ATDOSCM.SYS, COMMAND.COM 4.0 und Diskette 3 kommen erst mit der nächsten
Version), ein Push dorthin baut per CI das Release `v6.3` (als neuestes
markiert, löscht `test-6.3`); `v6.2` baut seitdem mit `--latest=false`.
Fehlerbehebungen für 6.3 auf `6.3` und `main`.

AT-DOS 6.3 zur Prüfung (Wunsch des Nutzers, 21.11.2026: „Mach eine
Version noch zum testen fertig“, vor dem eigenen Box-Kern): Titel/VER
„AT-DOS 6.3“, `FAPI_VERSION` 061Eh (VER zeigt „6.30“), Bootsektoren
„6.3“. Ein Push auf `6.3` baut per CI die Testfassung `test-6.3`
(Vorabversion, nicht neueste); erst nach der Freigabe kommt der Schritt
für `v6.3` dazu. Fehlerbehebungen dann auf `6.3` und `main`. In QEMU
geprüft: Start von Platte, VER.

AT-DOS 6.2 ist fertig (Entscheidung des Nutzers, 20.11.2026: „kannst die
6.2 freigeben“): Zweig `6.2` = Stand der Freigabe, ein Push dorthin baut
per CI das Release `v6.2` (als neuestes markiert, löscht `test-6.2`);
`v6.1` baut seitdem mit `--latest=false`. Fehlerbehebungen für 6.2 auf
`6.2` und `main`.

AT-DOS 6.2 zur Prüfung (Wunsch des Nutzers, 19.11.2026: „Setz schon mal
die Version hoch und mach einen branch dazu“ – er testet, findet er
Fehler, werden sie auf `6.2` behoben und danach freigegeben): Titel/VER
„AT-DOS 6.2“, `FAPI_VERSION` 0614h (VER zeigt „6.20“), Bootsektoren
„6.2“. Ein Push auf `6.2` baut per CI die Testfassung `test-6.2`
(Vorabversion, nicht neueste, Tag ohne `v` wegen des Rulesets); erst
nach der Freigabe kommt ein Schritt für das Release `v6.2` dazu (wie
bei 6.1, als neuestes). Fehlerbehebungen dann auf `6.2` und `main`.

Rückport 6.3/6.4 -> `5.x` (Auftrag des Nutzers, 27.11.2026: „nimm das,
was aus 6.x wichtig für 5.x ist, rüber“; erledigt 28.11.2026, Einzelheiten
in der CLAUDE.md von `5.x`, Teile 1–7): Fehlerbehebungen, Kleinwerkzeuge,
DIFF/PATCH/SED, PS/KILL/TOP, CMD-Befehle aus FreeCOM, ARP/TRACERT/ROUTE/
CURL (ohne TLS), LEDs, RUN=, MODE CON RATE, BACKUP/RESTORE, Netzdrucker,
NDRV 10 + DEINIT, Treiber-Startcode freigeben, PANIC.LOG (dort nur über
die Platte). Nicht übernommen: CD-Vorauslesen, NE-Lader/GUI, IPC (nicht
entschieden).

AT-DOS 5.5 ist fertig (Entscheidung des Nutzers, 20.11.2026): Zweig
`5.5` mit dem Netz aus 6.2 für den 286, ein Push dorthin baut per CI das
Release `v5.5` (`--latest=false`). Einzelheiten in der CLAUDE.md von
`5.x`.

6.3 begonnen (Auftrag des Nutzers, 19.11.2026: „Dann kannst du mit dem
großen Umbau in 6.3 beginnen“; zu PIC/Zeitgeber/CMOS: „schauen, was an
Vorteilen überwiegt“ – Abwägung in `docs/VDD.md`: bleiben als Basis im
Kernel, Gewinn < 3 KB, heißer Pfad). Stufe 1 (Modulrahmen + VCOM.SYS)
erledigt, Stand und Prüfung in `docs/VDD.md` „Stand: Stufe 1“. Neue
Module: Treiber mit `DH_VDDREG`, Kernelseite `kernel/vdd.c` (KTEXT4),
Box-Speicher lesen über `v86_xfer(..., 1)` (`v86_copy` SCHREIBT in die
Box – beim ersten Versuch überschrieb VS_RD so den BDA der Box). Stufe 2
(Ton als `VSB.SYS`: SB16/OPL/MPU/AWE, Dienste VS_IRQ/VS_TICK/VS_IOPERM/
VS_FGRES/VS_AUD, KTEXT3 56.350 Byte) erledigt, geprüft QEMU + 86Box DX4
(DOOM-Timedemo mit Mitschnitt). Stufe 3a EMS als `VEMS.SYS` erledigt
(VS_PGALLOC/PGFREE/MAP/COPY/INFO, vdd_call mit CS:IP/SS:SP, KTEXT3
52.382 Byte, DGROUP 59.274). XMS bleibt Basis im Kernel (Abwägung in
`docs/VDD.md`: HMA/A20/UMB braucht der Start des DOS, EMBs hängen an
CMOS/4309h/DPMI-Aufteilung, Gewinn ~4–5 KB). Nächste Stufe: 4 (VGA-
Hintergrund, Maus). Module heißen
`.SYS` wie bei OS/2 und liegen in `\DOS\SYSTEM`. Stufe 4 (Grafikmodule
`VEGA.SYS`/`VCGA.SYS` für EGA/CGA, Abwägung und Stand in `docs/VDD.md`)
erledigt, geprüft 86Box 386 mit IBM-EGA und CGA (VMs `e386`/`c386`,
CMOS-Anzeige dort einstellen) und VGA-Gegenprobe (Cirrus `v386`, IBM-VGA
`i386` – Grundlage ohne VBE; Skripte `ega_bg.sh`/`ibm_bg.sh`). Dabei: `NDRV` 6 -> 12
(mit den Box-Modulen fiel ISO9660.IFS heraus!), am 25.11.2026 12 -> 16 und
NIFSMOD 2 -> 4 (mit Netz, Box-Modulen und SCSI waren 11 von 12 belegt);
Selektoren seit 6.5 Stufe 5 (feste Einträge vorn, Taskeinträge TSS/
LDT/SCR je NTASK und RWIN je NBOX am Ende – hängen nicht mehr an NTASK)
MEMMAP 148h, KCODE2 228h, VWIN 230h, KCODE3 238h, KCODE4 260h, KCODEI
268h, KIDATA 270h, KSTKPT 278h, KCODE5 288h (kern.h, mem.h, start.asm, build.sh;
kernel.c prüft beim Übersetzen);
CONFIG.SYS bis 8 KB (CFG_MAX, SETUP-Puffer). KTEXT2 63.649 Byte – voll.
Stufe 4b Maus als `VMOUSE.SYS` erledigt (INT 33h im Modul, Kernel nur
Rückruf-Zustellung `VS_CBARM`/`VDD_CBQ` wie VDHPushFarCall, `VS_MOUSE`,
`VDD_EV_PROG`, NVDD 8; geprüft QEMU + 86Box `v386` mit serieller Maus,
Bewegung/Klick per xdotool mousedown/mouseup, Testprogramme MT/MCB im
Scratch). Stufe 5 DPMI: bleibt im Kernel (Abwägung in `docs/VDD.md`, ~15 KB, hängt an jeder PM-Falle) – Modulplan damit abgeschlossen. Vorgemerkt (Nutzer, 20.11.2026): DOS-Kern wie `DOSKRNL` von OS/2 (INT 21h großteils im Kernel statt FreeDOS in der Box) – Idee, kein Plan, Abwägung in `docs/VDD.md`. Konzept (vom Nutzer freigegeben, 21.11.2026; noch kein Code): `docs/DOSKERN.md` – eigener Kern in der Box als Kompatibilitätsmodus wie NTVDM (`ATDOSCM.SYS` in `\DOS\MDOS`, direkt geladen ohne Abbild; Dateiarbeit per Falle an ein DEM aus redir.c), FreeDOS als Vorlage, MS-DOS 4.0 für Strukturen, meldet 6.22, Shells FreeCOM + COMMAND.COM 4.0 (ohne Versionsprüfung); Abbilder bleiben gleichwertig. Stufe 0 gemessen (21.11.2026, `docs/DOSKERN.md` „Stufe 0: Messung“, Werkzeuge `tools/dosbench.{asm,sh}`, `tools/dosstruc.asm`, Bezug `docs/dosstruc/`; 86Box DX4-100 und P3B-F, QEMU): Speicher und DOOM kein Grund, kleine Dateiaufrufe 10–40× teurer als direkt (~17 Fallen je Aufruf ohne VME), große Übertragungen ~7× langsamer – Ursache im Kernel, eigener Punkt. Entschieden außerdem: INT 25h/26h wie MS-DOS 7, INI-Schlüssel `DOS_KERNEL=Datei`. Testfalle: von
Diskette 1 gestartet fehlt `\DOS\MDOS` (seit 6.1 auf Diskette 2) –
DOS-Programme melden dann „Befehl oder Dateiname nicht gefunden“.

AT-DOS 6.1 ist fertig (Entscheidung des Nutzers, 17.11.2026: „dann
spricht eigentlich nichts gegen die 6.1“): Zweig `6.1` = Stand der
Freigabe, ein Push dorthin baut per CI das Release `v6.1` (als neuestes
markiert; `v6.0` baut seitdem mit `--latest=false`). Titel/VER „AT-DOS
6.1“, `FAPI_VERSION` 060Ah (VER zeigt „6.10“), Bootsektoren „6.1“.
Inhalt gegenüber 6.0: Setup-Disketten, Code verwerfen/Segmente
verschieben/auslagern, Loop, DoubleSpace/DriveSpace/PACKDISK, CONVERT
FAT32 -> FAT16 und beim Neustart, MSCDEX, AHCI, ACPI-Ausschalten, DMESG,
STRINGS/MD5SUM/SHA1SUM/HEXDUMP/XXD.

Prüfstufen (Entscheidung des Nutzers, 17.11.2026: „86Box ist das
beste, was wir haben“ – echte Hardware hat praktisch niemand mehr):
QEMU (schnell, nachsichtig), **86Box (Referenz)**, Proxmox/KVM (VMs).
In der Doku nicht „ungeprüft auf echter Hardware“ schreiben, sondern
nennen, auf welcher dieser Stufen geprüft ist.
Regel (Entscheidung des Nutzers, 18.11.2026): QEMU zum schnellen
Ausprobieren während der Arbeit; **86Box ist Pflicht vor dem Commit**,
sobald Hardware im Spiel ist (Treiber, Ports, IRQ/DMA, Zeitverhalten,
BIOS-Aufrufe, Boxen) – reine Programmlogik braucht es nicht. Commit und
Doku nennen die Stufe. Werkzeug: 86Box hier gebaut (siehe „Bauen und
testen“), VMs unter /tmp/claude-0/86b (`n386` = 386DX/40, 4 MB,
AHA-154xC, NE2000 an 300h/IRQ 10, SLiRP mit Weiterleitung 5556;
`p3n` = P3B-F mit RTL8139), `run86.sh`, `typ.py` (tippt mit deutscher
Zuordnung). Der Start dauert in 86Box ~2 min (Auslagerungsdatei).
Der SCAT (286) läuft nicht mit `main` (386-Kernel) – für ihn erst der
Rückport nach 5.x.
Umfang 6.2 (Entscheidung des Nutzers, 19.11.2026): Netz fertig machen –
WGET, FTP, TELNET, Karten PCnet und e1000, SNTP – und der 6.2-Teil von
docs/BIGLOCK.md (Sperren je Objekt, ISO9660.IFS/Redirector je
Operation). In 6.3: Module für die DOS-Box nach dem Vorbild der VDDs
von OS/2 (v86.c in KTEXT3 mit 61.980 Byte fast voll; Bestand und Vorlage in
`docs/VDD.md`), TLS, VirtIO,
SMB/Domäne.

AT-DOS 6.0 ist fertig (Entscheidung des Nutzers, 15.11.2026: „da wir
nichts mehr auf der Liste haben“): Zweig `6.0` = Stand der Freigabe, ein
Push dorthin baut per CI das Release `v6.0` (als neuestes markiert).
`main` geht weiter (Weiterarbeit nach 6.0; „latest“ ist dort die
Vorabversion). Vor der Freigabe in 86Box-master (3446231b4) nachgesehen:
die AHA-154x-Nachbildung (scsi_x54x.c) trennt weiter nicht – AHA154X.SYS
bleibt bei einem Auftrag zur Zeit. Als Nächstes im Plan (6.x): Netzwerk,
DoubleSpace (6.1), VirtIO; danach evtl. 5.4 mit DEVLOAD.

Meilensteine (Zählung des Nutzers): 7 = Werkzeuge wie MS-DOS 5/6 und
Treiber; 8 = lange Namen komplett (Stufen 1–4, EDIT), Platten-Cache im
Kernel, ANSI, JOIN, CD auf andere Laufwerke, Stapelsprache komplett
(MS-DOS 6.22 + OS/2 CMD), Dateimanager FM, DISKCOMP/COMP/REPLACE/EXPAND;
9 = 5.0 fertig: Textwerkzeuge nach GNU (CUT, HEAD, TAIL, WC, UNIQ, TR),
287 je Task, CD ohne Medium „nicht bereit“, FAPI-Programme unter MS-DOS
(gebundener Stub), gemeinsame Codesegmente (FX-Version 2), Joliet, Ton
(SB16.SYS: digital SB 1.0–SB16/AWE, FM OPL2/OPL3, MPU-401, Mixer; PLAY,
MIXER), Lizenz GPL-2.0-or-later. Zweig `5.x` = Stand 5.0 für
Fehlerbehebungen (Tag `v5.0` konnte aus der Umgebung nicht gepusht
werden – HTTP 403 –, der Nutzer legt ihn in GitHub an).

**Plan 6.0** (vom Nutzer abgestimmt): Phase 0 Umstellung (erledigt, s. u.)
-> **NCR8XX.SYS** (PCI-SCSI 53C8xx, vom Nutzer vorgezogen: sein Standard
auf PCI-Maschinen, steckt in seiner 486) -> Phase 1 Speicher (E820h,
4-KB-Seiten, Paging 1:1; erledigt) -> Phase 2 präemptiv (erledigt) +
NCR8XX mit IRQ (erledigt)
-> Phase 3 DOS-Boxen (Stufe 1 V86-Grundlage erledigt; DOS darin: **FreeDOS-Kernel** mit INT-2Fh-
Redirector auf die AT-DOS-Laufwerke, vom Nutzer gewählt; später echtes
MS-DOS aus Abbildern) -> Phase 4 EMS/XMS/DPMI, virtuelle VGA und SB,
mehrere Boxen (Rest, abgestimmt: Platz im ersten Codesegment, XMS über
3 MB je Box, IDLE_SENSITIVITY, Grafik-Boxen im Hintergrund mit Schatten,
AdLib-Registerkopie der Box, Kleinkram nach Bedarf) -> Phase 5 zuerst
Fenster statt voller Spiegelung (Kernel-Alias reicht nur für 2 GB) mit
Speicher bis ~3,5 GB (Wunsch des Nutzers: AT-DOS auf einer 4-GB-VM; heute
startet es dort schon und nutzt 1 GB), gleich danach VESA mit linearem
Bildspeicher (braucht denselben Umbau), dann FAT32 + VFAT-Schreiben,
IDE-Busmaster, APM -> Phase 6 (Entscheidung des Nutzers: Rest von Phase 2 ans Ende)
Sperren je Gerät statt der einen Kernelsperre (DMABUF, `req`,
SCRATCH-Fenster und statische FAPI-Puffer je Task/Gerät), echt parallele
Plattenzugriffe auf verschiedenen Laufwerken; danach nach `5.x` zurück.

Diskettenabbild heißt seit 6.0 `build/atdos-fd.img` (vorher `dos5.img`,
Wunsch des Nutzers), OEM-Kennung `ALTDOS60`.

Zwei Setup-Disketten + SETUP (6.1, Wunsch des Nutzers „wie MS-DOS oder
FreeDOS, das schafft Luft“; in QEMU geprüft: leere 100-MB-Platte ->
SETUP -> FDISK -> Neustart -> FORMAT -> Kopieren beider Disketten ->
Start von C: (nur gefundene Treiber vorgeladen), Inhalt gleich
atdos-hd.img, fsck sauber; zweiter Lauf mit 4 MB aktualisiert, legt
CONFIG.NEW/AUTOEXEC.NEW an): build.sh `copy_files` (Diskette 1 =
Stamm, `DOSFILES`, `SYSFILES`) und `copy_extra` (Diskette 2 = BOXFILES
-> \DOS\MDOS, CPFILES, HDDOS, DEMOFILES, KLANG.WAV, HDDEMO); die Platte
bekommt beides. Diskette 1 hat statt AUTOEXEC.CMD `build/autoexec.fd`
(+ `SETUP /START`), Bezeichnungen „AT-DOS 1“/„AT-DOS 2“, `SETUP.ID` im
Stamm „ATDOS n kb1 kb2“ (mdu, belegte KB). `apps/task_setup.c`: Quelle
= COMSPEC-Laufwerk, Ziel = erste feste Platte mit 512er-Sektoren (mehrere:
wählen), keine -> FDISK, RAW -> `FORMAT X: /Q /V:AT-DOS` (fragt J/N im
Textbetrieb), CONFIG.SYS gefiltert (DEVICE=/IFS= nicht geladener Treiber
-> `REM `, DosDrvInfo), AUTOEXEC.CMD ohne `SETUP /START`; Hardware-Erkennung (Wunsch des Nutzers, 22.11.2026): `detect` vor find_target lädt VIOBLK und die erste gefundene Netzkarte (RTL8139, PCNET, E1000, VIONET, NE2000) per DosLoadDriver von \DOS\SYSTEM der Diskette, write_cfg schaltet `REM DEVICE=x` frei (TCPIP bei Karte; nur Namen aus den Listen), in QEMU mit rtl8139 geprüft; seit 09.12.2026 (6.6) dazu `probe_late` (WD8003.SYS, 3C503.SYS, 3C509.SYS, PCNETISA.SYS, E100.SYS, TULIP.SYS, RHINE.SYS, EPIC.SYS, DP83815.SYS auf Diskette 4 `\DOS\SYSTEM`, build.sh `HDSYS4`): nach dem Kopieren aller Disketten vom Ziel geladen, wenn noch keine Karte gefunden wurde, dann filtert write_cfg die schon geschriebene CONFIG.SYS/CONFIG.NEW noch einmal (in 86Box 386DX/40 mit WD8003EB geprüft); dann `SYS A:
X:` (kopiert ATDOS.SYS, CMD, \DOS\SYSTEM), danach walk_tree über beide
Disketten (Stamm und \DOS\SYSTEM von Disk 1 übersprungen, Attribute und
Datum übernommen). Code von Wechselmedien (Diskette, CD, ZIP, Loop)
verwirft der Kernel nie (codeswap.c `removable`, Wunsch des Nutzers) –
SETUP fragt am Ende nicht mehr nach Diskette 1. Diskette 1 danach ~615 KB frei, Diskette 2 ~300 KB.
Neues Werkzeug nur auf Diskette 2: in `HDDOS`/`HDDEMO` eintragen.
KINIT.EXE (29 KB) ist am 10.12.2026 von Diskette 1 zu LOGON/KLIST/
KDESTROY auf Diskette 2 gewandert: FIREWALL.EXE (Diskette 1, lädt beim
Start die Regeln) wuchs mit der Gruppenrichtlinie und der Registry-
Bibliothek um 9 KB; Diskette 1 danach 20 KB frei.
Diskette 3 (21.11.2026, Erlaubnis des Nutzers: „wenn 2 Disketten nicht
reichen, mach mehr“): `atdos-fd3.img` mit `HDMDOS` (COMMAND4) in
\DOS\MDOS; SETUP.ID trägt so viele KB-Zahlen wie Disketten, SETUP
(`ndisk`, bis 8) fragt alle der Reihe nach ab.
CI veröffentlicht `atdos-fd2.img` und `atdos-fd3.img` mit im Release `latest`. Ungeprüft:
86Box, echte Disketten.
Diskette 5 (12.12.2026, Entscheidung des Nutzers, als EXT2.IFS mit
Journal nicht mehr auf Diskette 4 passte): `atdos-fd5.img` mit den
Dateisystem-Modulen und ihren Werkzeugen in `\DOS\SYSTEM` (build.sh
`HDSYS5`: HPFS.IFS, UHPFS.EXE, HPFSBOOT.BIN, EXT2.IFS, EXFAT.IFS,
UEXFAT.EXE, seit 12.12.2026 UEXT2.EXE); die CI lädt sie in `latest` mit hoch. In QEMU geprüft:
SETUP zeigt „alle 5 Setup-Disketten“, fragt 2–5 ab, mit F4 = HPFS
wandelt es danach um (UHPFS von Diskette 5), Neustart von HPFS.
Seit 15.12.2026 (Wunsch des Nutzers: Formatierwerkzeuge für FAT, HPFS
und ext auf die Startdiskette) liegen HPFS.IFS, UHPFS.EXE, HPFSBOOT.BIN
und UEXT2.EXE auf Diskette 1, HOSTNAME.EXE ebenfalls (AUTOEXEC.CMD ruft
es; von Diskette 1 kam sonst „Befehl oder Dateiname nicht gefunden“),
CACERT.PEM dafür auf Diskette 5. Diskette 1 danach 52 KB frei.
Seit 26.12.2026 (6.8) liegt COMP.EXE auf Diskette 2, Diskette 1 trägt
dafür BUSLOGIC.SYS, QLOGIC.SYS und AHA1740.SYS. Seit 27.12.2026 liegt
EXPAND.EXE auf Diskette 7 (der Kernel ist gewachsen, Diskette 1 war voll).

AT-DOS 5.1 ist fertig (Release `v5.1`). Zweige (Entscheidung des
Nutzers, 13.11.2026, wie bei 5.0): `5.0` und `5.1` halten den
freigegebenen Stand fest (`5.1` = Tag `v5.1`, b7a9c89), weitergearbeitet
wird in `5.x` – die Commits nach v5.1 (RBOX-XMS, DIRCMD, Laufzeit wie
uptime) gehören damit zu 5.2. AT-DOS 5.2 ist fertig (Entscheidung des Nutzers,
14.11.2026): Zweig `5.2` (b273531) – ein Push dorthin erzeugt per CI das
Release `v5.2`; `5.x` geht weiter, Fehlerbehebungen werden 5.2.1, die CI
veröffentlicht dort die Vorabversion `v5.x`. AT-DOS 5.3 ist fertig
(Entscheidung des Nutzers, 15.11.2026, „Tools sind ja hinzugekommen“):
Zweig `5.3` (a9da8ea, Release `v5.3`) = 5.2 plus Packprogramme (GZIP,
TAR, ZIP, LHA/ARJ/ZOO, 7ZDEC/7ZA), CAT, LINUX.MAC, Lesemerker in
fat_readdir; 7z dort mit 16 LDT-Einträgen (7ZA 128 KB Wörterbuch, 7ZDEC
über die Zwischendatei). AT-DOS 5.3.1 (Entscheidung des Nutzers,
15.11.2026): Zweig `5.3.1` (7acd6ae, Release `v5.3.1`) = 5.3 plus
Fehlerbehebungen aus 6.0 (Speicherleck im Treiberlader, EJECT mit
Sauber-Bit, „Wechselplatte, kein Medium“); nachgezogen (vom Nutzer
gemeldet: `dir /?` -> „Datei nicht gefunden“, auf 5.x fehlte die ganze
DIR-Überarbeitung aus 6.0) DIR /O, DIRCMD, /?, „Ungültiger Schalter“,
C* = C*.* (9537827, Zweig 5.3.1 neu gesetzt, CI baut v5.3.1 neu).
Dabei gefunden (auch 6.0): `"\x94\xE1e"` und `"\x81ber"` – Watcom
liest e/b als weitere Hex-Ziffer; Escape vor Hex-Buchstaben immer mit
`" "` trennen (Suche: `grep -rnE '\\x[0-9A-Fa-f]{3}'`). AT-DOS 5.3.2
(Entscheidung des Nutzers, 15.11.2026): Zweig `5.3.2` (aa5442f, Release
`v5.3.2`) = 5.3.1 plus DIR /S aus 6.0; die 5.x-Releases setzen seitdem
`--latest=false` („neueste“ ist `v6.0`). AT-DOS 5.4 (Entscheidung des
Nutzers, 17.11.2026): Zweig `5.4` (091c738, Release `v5.4`; nachgezogen mit den Korrekturen unten, SYS /A, LTEMM in der Kompatibilitätsbox, STACKS=9,256, Kopfzeilen 5.4) = 5.3.2 plus
Rückportierungen aus 6.1 – Code verwerfen, Segmente verschieben,
SWAPPATH= (dort nur mit Angabe), LOOP/DoubleSpace/DriveSpace/PACKDISK,
DEVLOAD, DMESG, STRINGS, MD5SUM/SHA1SUM, HEXDUMP/XXD, Maussuche, Mode-X-
Zeiger. Behoben nach dem Release (auf 5.x und main, 17.11.2026): lief
ein DriveSpace-Container beim Kopieren voll, blieben innen verlorene
Ketten (41 bzw. 50). Ursache in loop.c: scheiterte das Packen eines
gepufferten Clusters (voll), blieb er gepuffert, und jeder Zugriff auf
einen anderen Cluster (auch Verzeichnisse, Löschen der halben Kopie)
scheiterte – die FAT (direkt geschrieben) bekam die Ketten, die
Einträge nicht. Jetzt fragt fat.c `alloc_cluster` vorher `loop_room`
(Platz für den gepufferten und einen neuen Cluster, je ungepackt am
Stück – `bf_room` wie bf_alloc ohne zu belegen; sonst „voll“, nichts
belegt), und dbl_load verwirft einen Cluster, der nicht mehr passt
(nur noch beim Überschreiben mit schlechter Packbarem möglich), statt
das Laufwerk zu blockieren; alloc_cluster belegt nichts mehr, wenn
ferr schon steht. In QEMU geprüft (main 16 MB, 5.x isapc 4 MB):
2-MB-Container, XCOPY \DOS bis voll („unzureichender Speicherplatz“),
CHKDSK innen sauber, PACKDISK /CHECK, danach DEL + COPY geht, cvfchk 0
Fehler, fsck innen/außen sauber, alle Dateien gleich. `5.x` geht weiter. Tags legt die CI an (aus der
Umgebung weiter nicht geprüft). Entscheidung des Nutzers (11.11.2026): Die 5.x-Linie ist mit 5.1 vorerst
abgeschlossen. Was später aus 6.0 zurückportiert wird, wird AT-DOS 5.2
(Zweig `5.x`, dann Titel/VER „5.2“ und Release `v5.2`).
Entscheidung des Nutzers (12.11.2026): Zurückportiert wird erst, wenn
Phase 6 ganz fertig ist. Vorher alles Offene von 6.0 abarbeiten, außer
DoubleSpace (6.1): Unicode Stufe 1, Phase 6 Rest (Sperren je IDE-Kanal/
SCSI-Gerät), Ton (Aufnahme, SB-Pro-Stereo, DSP-MIDI), Platten (NCR
synchron/Wide, IDE LBA48/UDMA, EJECT), APM-Leerlauf, Grafik-Boxen hinten
(Latch-Kopien, SVGA), CD (ISO 9660:1999, Rock Ridge), Box (A:/B:, Maus-
Rückruf im DPMI), COUNTRY=/Codepages. Der DOOM-Nachbau ist ebenfalls
zurückgestellt (Entscheidung des Nutzers, 12.11.2026).
Neu im Plan für 6.0 (Wunsch des Nutzers, 14.11.2026): `AIC7XXX.SYS`
für die Adaptec-PCI-Controller AHA-2940 (AIC-7870), AHA-2940 Ultra
(AIC-7880) und AHA-2944UW, die 86Box jetzt nachbildet – siehe „Weitere
SCSI-Treiber“. Nur 6.0 (PCI, 386), nicht 5.x.
