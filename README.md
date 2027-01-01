# alt-dos – AT-DOS 5.9.1 (Zweig `5.9`, Release `v5.9.1`; Weiterarbeit auf `5.x`): grafische Oberfläche mit Windows-3.1-Programmen auf dem 286

Was in der 5.9 neu ist, steht in `docs/releases/5.9.md`, die Korrekturen der
5.9.1 in `docs/releases/5.9.1.md`.

**AT-DOS** ist ein Hobby-Betriebssystem aus einer alternativen Zeitlinie.
1986 zeigte Microsoft mit dem „Multitasking-DOS 4.0“ einen eigenen Weg zu
mehreren gleichzeitig laufenden Programmen, verfolgte ihn dann aber nicht
weiter und setzte zusammen mit IBM auf OS/2. AT-DOS fragt: Was wäre, wenn
diese Linie weitergeführt worden wäre?

- **AT-DOS 5.0–5.3** läuft auf dem **286** im Protected Mode. Es bietet
  mehrere Sitzungen, eine eigene Programmschnittstelle (FAPI, die einzige
  Brücke zur Hardware), nachladbare Treiber und Dateisysteme, lange
  Dateinamen und einen Platten-Cache im Kernel. Dazu kommen Werkzeuge im
  Stil von MS-DOS 6 (EDIT, FDISK, FORMAT, CHKDSK, XCOPY, …) und GNU (LESS,
  GREP, CUT, TAIL, …), ein Dateimanager, VGA-Grafik und Ton über die Sound
  Blaster. Version 5.1 bringt eine Kompatibilitätsbox wie OS/2 1.x:
  FreeDOS im echten Real Mode, mit Zugriff auf die AT-DOS-Laufwerke.
- **AT-DOS 6.0** nutzt den **386**: Paging, präemptives Multitasking und
  mehrere DOS-Boxen im V86-Modus. Jede Box hat XMS, EMS, DPMI, eine
  virtuelle VGA und eine virtuelle Sound Blaster, darin laufen Spiele wie
  DOOM. Dazu kommen FAT32, VESA-Grafik, PCI-SCSI (NCR 53C8xx),
  IDE-Busmaster, APM und Speicher bis knapp 4 GB. Der Kernel bleibt dabei
  bewusst 16 Bit und schlank; Programme bleiben 16 Bit und laufen auf
  beiden Linien.

Getestet wird in QEMU, Bochs und vor allem in **86Box**, auf
nachgebildeten Maschinen vom 286 mit SCAT-Chipsatz bis zum ASUS P3B-F.
Geschrieben in C (Open Watcom) und Assembler (NASM), Lizenz
**GPL-2.0-or-later**. „AT“ steht doppelt: für die Rechnerklasse, die es
voraussetzt, und für die Alternative – wie bei DR-DOS und PC-DOS.

Dieser Zweig (`5.x`) ist die Weiterarbeit an der 286-Linie (5.1 plus
Rückportierungen aus 6.0/6.1/6.2). AT-DOS 5.5 (Zweig `5.5`, Release
`v5.5`, freigegeben 20.11.2026) = 5.4 plus das Netzwerk aus 6.2: `NE2000.SYS`,
`TCPIP.SYS` (IPv4/IPv6, TCP, UDP, DHCP, DNS, Firewall), PING, IPCONFIG,
NSLOOKUP, NC, NETSTAT, FIREWALL, WGET, FTP, TELNET, SNTP – nur auf der
Festplatte –, dazu DETACH ohne Konsole und XCOPY /I. AT-DOS 5.4 steht im Zweig `5.4` (Release
`v5.4`): 5.3.2 plus Speicherverwaltung wie OS/2 1.x (Code verwerfen,
Segmente verschieben, `SWAPPATH=`), LOOP mit DoubleSpace/DriveSpace,
PACKDISK, DEVLOAD, DMESG, STRINGS, MD5SUM/SHA1SUM, HEXDUMP/XXD. AT-DOS
5.3.2 (5.3.1 plus `DIR /S`) steht im Zweig `5.3.2` (Release `v5.3.2`), 5.3.1 (Fehlerbehebungen) im Zweig
`5.3.1` (Release `v5.3.1`), AT-DOS 5.3 im Zweig `5.3` (Release
`v5.3`): 5.2 plus die Packprogramme (GZIP, TAR, ZIP, LHA, ARJ, ZOO, 7z),
CAT und `\DOS\LINUX.MAC`. 5.2 steht im Zweig `5.2` (`v5.2`), 5.1 in `5.1`,
5.0 in `5.0`; AT-DOS 6.0 (386) ist fertig: Zweig `6.0`, Release `v6.0`.

## Was läuft

- IPC wie OS/2 1.x (5.6, aus 6.5): Semaphoren (RAM und
  `\SEM\`), gemeinsame Segmente (`\SHAREMEM\`), Named Pipes (`\PIPE\`),
  Warteschlangen (`\QUEUES\`), Prioritäten und Zeitgeber – im dritten
  Codesegment KTEXT3. Threads gibt es auf dem 286 nicht (ein Thread je
  Task). Tests `\DEMO\SEMTEST`, `SHRTEST`, `NPTEST`, `IPCTEST` (Diskette 2 und Platte).
- NE-Lader (5.6, aus 6.3/6.5): Programme und DLLs im NE-Format
  (OS/2 1.x, Windows; Open Watcom `format os2`), Importe über Ordinalzahl
  und Namen, Start-Routinen der DLLs, Ressourcen (DosGetResource),
  DosLoadModule/DosGetProcAddr und FAPI_SEGCTL für den Lader der GUI
  (INT n aus Ring 3 an einen eigenen Handler über den #GP des 286; seit
  16.12.2026 auch Laden bei Bedarf, Ausnahme-Handler, Selektoren).
  Höchstens 8 DLLs zugleich (Tabelle 32 KB, erst mit der ersten DLL).
- OS/2-1.x-Schicht (5.7, aus 6.7): Textprogramme für OS/2 1.x und
  gebundene Programme (Family API) laufen nativ, die Bibliotheken
  DOSCALLS, VIOCALLS, KBDCALLS, MOUCALLS, NLS, MSG, QUECALLS und SESMGR
  liegen in `\DOS\SYSTEM`. Ohne Threads und ohne Presentation Manager
  (`docs/OS2-1X.md`).
- Grafische Oberfläche (5.6, aus 6.5): `GUI` startet den Server mit
  640×480 und der Shell „Programme“ – mit 256 Farben auf ET4000 (auch
  W32) und Cirrus (der Kernel stellt die Karte selbst ein, Modus
  `VIO_SVGA8`, ohne BIOS), auf anderen Karten über VESA 1.2 im
  Video-BIOS (z. B. Trident 8900D), sonst VGA mit 16 Farben; `SET GUICOLORS=16`
  erzwingt 16, `\DEMO\COLORS.EXE` zeigt die Palette; auf ET4000/W32
  (`DEVICE=W32.SYS`) und Cirrus ab GD5426 (`DEVICE=CIRRUS.SYS`)
  zeichnet die 2D-Einheit der Karte mit, der Mauszeiger kommt aus der
  Hardware; eigene Programme
  als FX-Prozesse und Win16-Programme (NE) im GUI-Prozess, Beispiel
  `\DEMO\HELLOW.EXE`. Seit dem GUI-Rückport aus 6.6 (16.12.2026,
  `docs/VERSIONEN.md`) dieselbe Oberfläche wie auf main: Programm-
  Manager, Dateimanager, Editor, Uhr, Rechner, Befehlszeile im Fenster (5.7, Alt+Eingabe: Vollbild),
  Systemsteuerung (seit 5.7 mit Hintergrundbild, Bildschirmschoner und
  eigenen Farbschemata; seit 5.8 Domänenbeitritt, Schriftmuster, Cursor,
  Konsole, Dienste, Schoner mit Kennwort), Diagnose (5.8), Task-Manager, Druck-Manager, Hilfe (WINHELP),
  Registrierungs-Editor, Kartei und Reversi (5.7, aus osFree), seit 5.8 auch Schreibprogramm, Paintbrush, Zeichentabelle, Terminal (seriell, SSH, Telnet), Kalender, Makrorecorder, Objekt-Manager, Ablage, Solitär, Minesweeper und CONFIG.SYS-Editor, Hilfe mit F1, Mausrad und Kontextmenüs, OLE 2, der Win16-Teil liegt in `WIN16.DLL` und wird erst mit dem ersten Windows-Programm geladen (5.8), ein
  abstürzendes Win16-Programm reißt die Oberfläche nicht mit; Windows-
  Verzeichnis `\DOS`, freie Schriften in `\DOS\FONTS`. Das Symbol „DOS-Box“ startet die
  Kompatibilitätsbox in eigener Sitzung oder holt die laufende nach vorn
  (wie bei OS/2 1.x). Auf dem 286 ohne Tonthread (die Hauptschleife
  füttert den Ton nach); Strg+C ist in der Oberfläche eine Taste
  (SIG_IGNORE). Auf den weiteren Setup-Disketten und der Platte.
- Windows-Freigaben (nach 5.5, aus 6.3; bewusst außerhalb der Zeitlinie,
  Wunsch des Nutzers – Datenaustausch übers Netz; Setup-Diskette 2 und Festplatte):
  `SMBCLI \\Rechner\Freigabe -U Name%Kennwort` (SMB 2.0.2 bis 3.1.1,
  NTLMv2 oder Kerberos, Signatur und Verschlüsselung wie unter 6.3) und
  `NET USE E: \\Rechner\Freigabe Kennwort /USER:Name` – das Laufwerk
  bedient ein losgelöstes SMBCLI im Ring 3 (FAPI 93, `DosUfs`), Programme
  und die Kompatibilitätsbox sehen ein normales Laufwerk. Dazu `NET`
  (USE, VIEW, TIME, CONFIG, STATISTICS, HELP), `NET1` (USER/GROUP/ACCOUNTS
  /DOMAIN), `KINIT`/`KLIST`/`KDESTROY`, `DOMJOIN`, `LOGON`, `HOSTNAME`,
  `GPUPDATE` (Gruppenrichtlinien: Laufwerke, Drucker, Firewall,
  `Software\Policies` für CMD, REG, TASKMAN, SNTP). Registrierung wie
  unter 6.x: `REG`, der Dienst `REGSRV` startet bei Bedarf, Dateien in
  `\DOS\SYSTEM\CONFIG`; `REGEDIT` (15.12.2026, von main 6.6,
  `docs/REGEDIT.md`): `/S`, `/E`, `/D` auf der Kommandozeile, sonst Baum
  und Werte zum Bearbeiten im Textmodus wie FM bzw. als Fenster in der
  Oberfläche.
  Auf dem 286 bestimmt die Signatur je Nachricht das Tempo; mit
  `NET USE … /NOSIGN` bzw. `SMBCLI … -m SMB2` bietet AT-DOS nur SMB 2.x an
  und signiert nur, wenn der Server es verlangt (`server signing` nicht
  `mandatory`; ein Samba-AD-DC verlangt es immer). Seit 5.10 rechnet SMBCLI
  die Signatur von SMB 3.1.1 (AES-CMAC) in 286-Assembler und liest voraus:
  500 KB in 16 statt 69 s (286/25 MHz, NE2000, 86Box). Ältere Werte vom SCAT
  (286/25 MHz, NE2000): 1 MB herunter ohne Signatur 38 s, SMB 2.1 mit
  Signatur 252 s, SMB 3.1.1 mit GMAC ~9 min; 300 KB hinauf 8 s bzw. 68 s.
  Bis zu vier Netzlaufwerke, auch Z:. CMD: Strg+C verwirft die
  Eingabezeile wie bei COMMAND.COM. DIR zeigt freien Platz ab 2 GB in MB
  (`DosFreeSpace` mit `FREESPACE_KB`). Unterschiede zu 6.3:
  keine Freigabemodi beim Server und keine Bereichssperren (DosFileLock);
  der wartende Auftrag hält die eine Kernelsperre (kooperativ). Die
  Kompatibilitätsbox sieht Netzlaufwerke wie alle AT-DOS-Laufwerke, auch
  solche, die erst nach ihrem Start verbunden oder getrennt werden
  (RBSHELL gleicht die Laufwerke vor jedem Programm, bei Laufwerkswechsel
  und höchstens einmal je Sekunde an der Eingabezeile ab).
- Setup-Disketten wie 6.x (nach 5.5): `dos5.img` ist startfähig und
  zugleich Notfalldiskette (System, Werkzeuge, Treiber, Kompatibilitäts-
  box) und startet `SETUP`; `dos5-2.img` (ff.) trägt den Rest (Zeichen-
  sätze, Packprogramme, Netzwerkzeuge, Demos). SETUP sucht die Platte
  (FDISK, FORMAT bei Bedarf), sucht die Hardware nach
  `\DOS\SYSTEM\HW.LST` (Treiber probeweise am ISA-Bus, Esc überspringt,
  Protokoll `SETUPHW.LOG` – ein Treiber, bei dem der Rechner hing, wird
  beim nächsten Lauf ausgelassen) und schreibt in die CONFIG.SYS nur die
  gefundenen Treiber (alle mit Erklärung in `\DOS\CONFIG.TXT`), dann
  SYS und Kopieren aller Disketten. Ein vorhandenes AT-DOS wird
  aktualisiert: eigene Zeilen und Schalter bleiben, nur die Treiberteile
  zwischen `REM @TREIBER x@` und `REM @ENDE@` werden neu (CONFIG.BAK).
  `SETUP /HW` sucht nach einem Kartentausch auf dem eingerichteten System
  neu. PLAY, MIXER und AWELOAD liegen seitdem auf Diskette 2.

- Netzwerk (5.5, aus 6.2; Treiber auf Setup-Diskette 1, Werkzeuge auf Diskette 2):
  `NE2000.SYS` für NE1000/NE2000 und Nachbauten (ISA; sucht 300h, 280h,
  320h, 340h, 360h, 240h und den IRQ selbst, `/P:300 /I:3` legt fest,
  `/NOIRQ` = Abfragebetrieb), seit 5.7 auch `WD8003.SYS` (WD8003/WD8013),
  `3C503.SYS`, `3C509.SYS` (3Com EtherLink II/III) und `PCNETISA.SYS` (AMD
  PCnet-ISA), darüber `TCPIP.SYS` mit ARP, IPv4, IPv6
  (SLAAC, ND), ICMP, UDP, TCP, DHCP-Client, DNS und Firewall (ab Werk an:
  eingehend nur Antworten und Regeln) – `DEVICE=TCPIP.SYS [/IP:a.b.c.d/n
  /GW:x /DNS:x] [/HOST:name] [/NOFW] [/NOIPV6]`. Werkzeuge wie unter 6.2:
  `IPCONFIG`, `PING`, `NSLOOKUP`, `NC`, `NETSTAT`, `FIREWALL` (Regeln in
  `\DOS\SYSTEM\FIREWALL.INI`; wie iptables mit `DENY`, ausgehend
  `ALLOW|DENY OUT … [TO Netz]`, `POLICY OUT`, `SAVE`), `WGET`, `FTP`, `TELNET`, `SNTP`,
  seit 5.8 auch `SSH`, `SFTP` und `SCP` (verschlüsselt, Anmeldung auf einem
  286 mit 25 MHz in gut fünf Sekunden). Programme
  sehen Sockets als Handles (FAPI 91, `DosNet`) – dieselben EXE-Dateien
  laufen auf beiden Linien. Den Nachlauf des Stapels ruft der Scheduler
  (5.x ist kooperativ: ein Programm, das ohne FAPI-Aufrufe rechnet, hält
  auch das Netz an). Ein Programm mit `DETACH` bekommt keine Konsole mehr
  (Eingabe = NUL), nimmt also keine Tasten weg; `XCOPY /I` wie unter NT.

- Standard-FAT12-Diskette: Der Kernel ist die Datei `ATDOS.SYS` (versteckt,
  System), die wie einst `IO.SYS` als erste Datei zusammenhängend liegt
- Diskettentreiber im Kernel (Controller 765/82077, DMA-Kanal 2, IRQ 6) –
  im Protected Mode gibt es kein BIOS mehr. Laufwerke A: und B: mit Typ
  aus dem CMOS, Formate 360 KB, 720 KB, 1,2 MB, 1,44 MB und 2,88 MB (auch
  360 KB im 1,2-MB-Laufwerk mit Doppelschritt); das Format erkennt der
  Treiber beim Einlegen über die Datenrate, den Wechsel über die
  Wechselleitung. Spurpuffer: gelesen wird spurweise, geschrieben am Ende
  jedes Aufrufs in zusammenhängenden Stücken. Spuren formatieren (FAPI 70)
- IFS-Schicht; FAT12 und FAT16 stecken wie bei OS/2 fest im Kernel, mit
  Unterverzeichnissen, Partitionstabelle und 32-Bit-Sektornummern
- Schreiben auf FAT12/16 (Diskette, IDE, SCSI): anlegen, schreiben,
  löschen, Verzeichnisse anlegen/entfernen, umbenennen und verschieben.
  Daten gehen sofort auf den Datenträger, die FAT am Ende jeder Operation in
  beide Kopien; Zeitstempel aus der CMOS-Uhr. Gewechselte Disketten
  werden neu eingelesen, Schreibschutz wird erkannt
- Gerätetreiber als Dateien: `CONFIG.SYS` lädt per `DEVICE=` Ring-0-Treiber,
  die über DevHlp mit dem Kernel sprechen. Dabei: `AHA154X.SYS` (Adaptec
  AHA-1540/1542, SCSI, Busmaster mit Mailboxen; läuft auch mit dem
  kompatiblen BusLogic BT-545C) und `IDE.SYS` (bis zu
  vier IDE-Platten an primärem und sekundärem Kanal, PIO, LBA oder CHS für
  Platten ohne LBA; ATAPI-CD-ROMs als Einheit; dazu MFM/RLL-Platten am
  WD1003 und ESDI am WD1007, Geometrie aus der Tabelle des BIOS) – beide lesen und schreiben,
  CD-ROMs (2048-Byte-Blöcke) nur lesen. 5.2 (aus 6.0): IDE-Platten über
  128 GB mit LBA48; Wechselplatten (ZIP, MO) an `AHA154X.SYS` und
  `NCR5380.SYS` auch ohne Medium beim Start, Wechsel wird erkannt;
  `EJECT X:` wirft CDs und Wechselplatten aus (FAPI DosEject);
  Bei Speichermangel verwirft der Kernel (5.4) den Code ruhender Programme
  und lädt ihn bei Bedarf aus der EXE nach (wie OS/2 1.x, Windows 3.x),
  und schiebt Datensegmente zusammen, wenn kein Stück am Stück frei ist;
  Datensegmente ruhender Programme lagert er in `SWAPPER.DAT` aus (wie OS/2
  1.x, `MEMMAN=SWAP,MOVE`; MEM zeigt Größe und Belegung): bis 8 MB RAM legt er
  die Datei seit der 5.8 selbst an (8 MB in `\SWAP` des Startlaufwerks),
  `SWAPPATH=C:\SWAP 4096` nennt Ort und Größe, `SWAPPATH=OFF` schaltet ab;
  `LOOP Datei [X:] [/RO]` (5.4) hängt eine Datei als Laufwerk ein – ISO,
  Disketten- und Plattenabbilder, feste VHD, DoubleSpace/DriveSpace-
  Container (lesen und schreiben, DriveSpace 3 eingeschlossen) –, `LOOP X: /D`
  hängt aus, `LOOP` listet; `LOOP=` in der CONFIG.SYS beim Start;
  `PACKDISK /CREATE Datei MB [/DS3|/DBL]`, `/CHECK Datei [/F]`,
  `/COMPRESS X:` legt Container an, prüft und packt Laufwerke;
  `MEMMAN=NOSWAP` in der CONFIG.SYS schaltet das ab;
  `DEVLOAD [/L] [/U] Treiber [Argumente]` (5.4) lädt Treiber und IFS-Module zur
  Laufzeit wie modprobe (neue Laufwerke bekommen die nächsten freien
  Buchstaben), `/U` entlädt sie wieder (SB16, MOUSE, IDE, AHA154X, NCR5380,
  IFS-Module; nicht den Treiber des Startlaufwerks), `/L` listet; bis zu zehn
  Treiber, ihr Startcode wird nach dem Laden freigegeben
- Die mitgelieferte `CONFIG.SYS` nennt alle Einstellungen mit Erklärung
  (Treiberschalter, Cache, lange Namen, Land/Codepage, Boxen); was nicht
  gebraucht wird, steht als `REM`-Beispiel darin.
- F8 beim Start wie bei MS-DOS 6 (auch schon während der BIOS-Meldungen
  getippt; danach wartet der Kernel eine Sekunde): jede Zeile der
  `CONFIG.SYS` wird mit `[J,N]?` gefragt, dann „AUTOEXEC.CMD ausführen“
  und jede ihrer Zeilen (`REM` nicht); Esc führt den Rest ohne Fragen
  aus. `CONFIG.SYS` bis 16 KB (vorher 4, dann 8 KB – eine größere wird
  mit Meldung übergangen); SETUP schreibt nie abgeschnitten zurück.
- F5 beim Start (Notstart wie MS-DOS 6): nur die `BASEDEV=`-Zeilen der
  `CONFIG.SYS` gelten (Treiber für das Startlaufwerk, wie OS/2 – sie
  werden auch sonst vor allen anderen Zeilen geladen), keine
  Auslagerungsdatei, CMD.EXE ohne AUTOEXEC.CMD, die Kompatibilitätsbox
  ohne DOSBOX.INI und AUTOEXEC.BAT; „Notstart“ in der Statuszeile.
- `CONFIG.SYS` wie MS-DOS: `DEVICE=`, `DEVICEHIGH=` (auch mit `/L:`),
  `IFS=`, `FILES=` (Tabelle offener Dateien, 8–255, Vorgabe 20),
  `CACHE=kb[,s[,max]]` (Platten-Cache wie SMARTDRV, aber im Kernel wie bei OS/2:
  bis 8 MB im erweiterten Speicher, Festplatten schreiben s Sekunden
  verzögert, Vorgabe 5, `,0` sofort; dynamisch wie bei NT: kb ist die
  Mindestgröße (ohne Angabe nach Speicher, z. B. 128 KB bei 2 MB), im
  Leerlauf wächst der Cache in freien Speicher bis max (Vorgabe halber
  Speicher, höchstens 8 MB; 1/8 des Speichers, mindestens 512 KB, bleibt
  frei); braucht ein Programm den Speicher, gibt er saubere
  16-KB-Stücke ab; MEM zeigt Größe, Spanne, „verfügbar“ und Trefferquote; `BUFFERS=` gilt nur noch als
  Untergrenze), `LONGNAMES=AUTO|VFAT|EA`; `STACKS=`, `FCBS=`, `BREAK=`, `LASTDRIVE=`, `DOS=`, `SHELL=`,
  `COUNTRY=nnn` (5.2: Land wie MS-DOS: Datum, Uhrzeit, Tausendertrenner in
  CMD und FM, auch in der Kompatibilitätsbox; je Sitzung mit `SET
  COUNTRY=nnn` änderbar), `CODEPAGE=850,437` (5.2, wie OS/2: vorbereitete
  Codepages, die erste gilt ab dem Start; `CHCP 437`/`CHCP 850` schaltet
  die eigene Sitzung um, wie OS/2 je Sitzung: START erbt sie, beim
  Sitzungswechsel folgen Zeichensatz und Tasten – Zeichensatz auf dem Bildschirm, Umsetzung langer Dateinamen und die
  Codepage der Box; vorhanden: 437, 850, 852, 857, 858, 860, 863, 865,
  866, 737, Zeichensätze aus FreeDOS cpidos in `\DOS\SYSTEM\CPnnn.FNT`),
  `SET=` und die Menübefehle von MS-DOS 6 werden angenommen und
  übergangen, Zeilen mit `;` sind Kommentare
- Nachladbare Dateisysteme: `IFS=` in `CONFIG.SYS`. Erstes Modul ist
  `ISO9660.IFS` für CD-ROMs an IDE (ATAPI) und am Adaptec; jedes CD-Laufwerk
  bekommt einen Buchstaben, ein CD-Wechsel wird bei jedem Zugriff erkannt.
  Joliet-CDs (Windows 95) zeigen lange Namen in Originalschreibung (auch
  Umlaute), ebenso CDs nach ISO 9660:1999 (Namen bis 207 Zeichen) und
  Unix-CDs mit Rock Ridge (Namen bis 255 Zeichen, UTF-8, auch tiefe
  Verzeichnisse; 5.2); gibt es mehrere, gilt Joliet; ältere Programme bekommen 8.3-Ersatznamen wie Windows
  (`BRIEFA~1.TXT`), beide Namen gehen in Pfaden. `VOL` zeigt die
  Bezeichnung der CD
- HPFS (wie OS/2, Rückport von 6.6, 14.12.2026): `IFS=HPFS.IFS` hängt
  Partitionen vom Typ 07h ein, lesend und schreibend, mit langen Namen,
  Bezeichnung und Seriennummer; nicht sauber abgemeldete Laufwerke prüft
  der Start (AUTOCHECK); `UHPFS.EXE` prüft (CHKDSK) und formatiert
  (`FORMAT X: /FS:HPFS`), `CONVERT X: /FS:HPFS` bzw. `/FS:FAT16` wandelt
  ohne Datenverlust um; AT-DOS startet auch von HPFS (`SYS X:` schreibt
  den Bootblock, Testabbild `build/atdos-hpfs.img`); FDISK legt
  HPFS-Partitionen an, SETUP bietet FAT und HPFS in einer Liste an
- Lange Namen, Stufe 1: VFAT-Namen (Windows 95) werden gelesen – in
  Verzeichnislisten, als Pfadteil (`CD "Eigene Dateien"`, Anführungszeichen
  halten Namen mit Leerzeichen zusammen) und beim Löschen/Umbenennen mit
  aufgeräumt; Pfade bis 260 Zeichen. Wie bei OS/2 1.2 sehen nur Programme
  mit dem Merker „kann lange Namen“ (`FX_FLAG_LONGNAMES`, bisher COMMAND)
  lange Namen, alle anderen 8.3-Kurznamen (`EIGENE~1`).
- Lange Namen, Stufe 2: auf VFAT-Laufwerken (`LONGNAMES=VFAT` in
  CONFIG.SYS oder `AUTO`, wenn im Stamm schon lange Einträge stehen)
  legen `MD`, `COPY`, `REN` lange Namen wie Windows 95 an (Kurzname
  `NAME~1.EXT`); kleingeschriebene 8.3-Namen bekommen wie bei Windows NT
  nur das Kleinschreibungsbit
- Lange Namen, Stufe 3: auf allen anderen FAT-Laufwerken (`LONGNAMES=EA`
  oder `AUTO`) eigenes Format wie bei IBM/OS/2, aber FAT32-fest: die Datei
  `EA DATA. SF` im Stamm hält zu jeder Datei (Verzeichniscluster + 8.3-Name
  als Rückverweis) den langen Namen; im Verzeichniseintrag steht nichts,
  MS-DOS sieht nur Kurznamen und eine versteckte Datei. XCOPY und MOVE
  kopieren lange Namen mit; Befehlszeilen bis 127 Zeichen; `DIR /B`, `/W`
- Lange Namen, Stufe 4: CHKDSK prüft VFAT-Ketten und die Sätze in
  `EA DATA. SF` und räumt mit `/F` verwaiste lange Namen auf (z. B. nach
  Umbenennen mit einem alten DOS-Werkzeug). EDIT zeigt lange Namen in der
  Dateiliste, die Tab-Ergänzung setzt Anführungszeichen wie bash
- Laufwerke `A:`, `B:` (Disketten), `C:`, `D:` … für jede FAT-Partition
- Start von Diskette oder von einer FAT16-Partition (IDE oder SCSI), siehe
  „Start von Festplatte“
- Programmlader für das eigene FX-Format. Beim Start läuft der
  Befehlsinterpreter aus `PROTSHELL=` (Vorgabe `CMD.EXE /P`), der
  `AUTOEXEC.CMD` abarbeitet. Wie bei OS/2 gehören `.CMD`-Dateien der nativen
  Seite, `AUTOEXEC.BAT` und `SHELL=` bleiben der DOS-Box (ab 6.0) vorbehalten;
  `.BAT` führt CMD.EXE bis dahin trotzdem aus
- Der Befehlsinterpreter heißt `CMD.EXE` (früher `COMMAND.EXE`), wie bei
  OS/2 und NT. Eine alte CONFIG.SYS mit `PROTSHELL=COMMAND.EXE` startet
  trotzdem (der Kernel nimmt dann `CMD.EXE /P`)
- `CMD.EXE`: Zeileneditor und Befehlsspeicher wie DOSKEY eingebaut
  (Pfeil auf/ab, links/rechts, Pos1/Ende, Einfg/Entf, F3, Esc, Bild auf/ab;
  `DOSKEY /HISTORY` listet die letzten Befehle, seit 5.9 rund 8 KB statt 16 Stück; steht schon Text
  da, holt Pfeil auf nur Befehle, die so anfangen, Bild auf zeigt sie als Liste zum Auswählen); Makros wie MS-DOS 6: `DOSKEY name=text` mit
  `$1`–`$9`, `$*`, `$T`, `$G`/`$G$G`/`$L`/`$B`, `DOSKEY name=` löscht,
  `/MACROS` zeigt, `/MACROFILE=datei` lädt Zeilen `name=text`; nur für
  getippte Zeilen, je Sitzung, mit START gestartete CMD-Sitzungen erben
  sie; `\DOS\LINUX.MAC` (5.3) bringt die gewohnten Namen von Linux mit –
  `ll`, `la`, `ls`, `..`, `pwd`, `cp`, `mv`, `rm`, `clear`, `diff`, `man`,
  `free`, `ps`, `kill`, `uname`, `history`, `nano`/`vi`, `mc` –, nicht
  aktiv, Beispiel in AUTOEXEC.CMD). **Tab** vervollständigt
  wie bash: erstes Wort aus internen Befehlen und Programmen im PATH, sonst
  Dateien und Verzeichnisse; mehrdeutig ergänzt den gemeinsamen Anfang,
  zweites Tab listet die Möglichkeiten.
  Befehlsinterpreter mit `DIR` (Verzeichnisse zuerst, `/A` alle bzw.
  `/A:HSDRA` mit `-` wie MS-DOS, `/P`, Muster, freier Platz), `CD`,
  Laufwerkswechsel, `TYPE`, `COPY` und `DEL` (auch mit `*` und `?`; COPY
  erhält Datum/Uhrzeit und verkettet mit `A+B [Ziel]`), `HELP [Befehl]`, `MD`,
  `SET`, `PATH`, `PROMPT` (`$P $G $N $D $T $V $_ …`), Stapeldateien (`.BAT`
  mit `@`, `ECHO ON/OFF`, `ECHO.`, `REM`, `PAUSE`, `GOTO`, `IF [NOT]
  EXIST/==/ERRORLEVEL` – Programme liefern Rückgabewerte, `IF ERRORLEVEL n`
  heißt „n oder größer“ wie bei MS-DOS, `CMD /C` reicht den Wert durch –, `CALL`, `SHIFT`, `%0`–`%9`, `%NAME%`), `AUTOEXEC.BAT`
  beim Start (`CMD /P`), `CMD /C`; Programme werden wie bei
  COMMAND.COM erst im aktuellen Verzeichnis, dann über `PATH` gesucht
  (`.EXE`, `.CMD`, `.BAT`; `.COM` wird als MS-DOS-Programm erkannt),
  Umleitung `<`, `>`, `>>` und Pipes `|` (echte Pipes, alle Teile laufen
  gleichzeitig), `RD`, `REN` (mit Platzhaltern wie MS-DOS: `ren *.txt *.bak`), `CLS`, `VER` (mit Build-Nummer), `ECHO`, `START`, `SHUTDOWN` (`/H` anhalten, `/R`
  neu starten, `/NOW` ohne Rückfrage, `/T:n` Countdown, Esc bricht ab; auch `POWEROFF`, `REBOOT` = `SHUTDOWN /R`: schließt alle Dateien, leert die
  Platten-Caches), `HILFE`, `EXIT`; andere Eingaben
  starten das gleichnamige Programm, auch mit Pfad.
  Stapelsprache vollständig wie MS-DOS 6.22 und OS/2 CMD: dazu `FOR %%v IN
  (Satz) DO` (Platzhalter werden zu Dateinamen; an der Eingabe `%v`),
  `GOTO :EOF`, `SETLOCAL`/`ENDLOCAL` (Umgebung, Laufwerk und Verzeichnis;
  am Dateiende automatisch), `EXTPROC` in der ersten Zeile, Verketten mit
  `&`, `&&`, `||` und `^` zum Maskieren, Argumente in Anführungszeichen
  bleiben ein Wort; Strg+C fragt „Stapelverarbeitung abbrechen (J/N)?“.
  Seit 5.9 auch die Schreibweise von NT: `IF … ELSE`, Klammerblöcke `( … )`
  auch über mehrere Zeilen, `CALL :Marke`, `EXIT /B [n]`, `%*`, `%~dpnxz1`
  und `%%~nI`, `%ERRORLEVEL%`, `%CD%`, Fehlerkanal `2>`, `2>>`, `2>&1`, `>&2`
  (Meldungen von CMD selbst; die meisten Programme schreiben Fehler noch auf
  die normale Ausgabe); an der Eingabe `CD -` (voriges Verzeichnis),
  `TEXTE\` (hineinwechseln) und Strg+D in leerer Zeile wie `EXIT`, auch in
  `COMMAND.COM` der Box; `docs/WERKZEUGE.md` „CMD wie NT und 4DOS“.
  Außerdem `TRUENAME` (echter Pfad hinter SUBST/JOIN), `BREAK`, `VERIFY`,
  `CHCP`, `CTTY COM1` (Bedienung über die serielle Leitung), `KEYS
  ON|OFF|LIST`, `LH`, `DETACH` (Programm im Hintergrund), `CD A:\X` von C:
  aus (jedes Programm merkt sich das Verzeichnis weiterer Laufwerke),
  `PROMPT $E` für ANSI-Farben; `DIR` zeigt JOIN-Verzeichnisse als
  `<JUNCTION>`
- Werkzeuge wie MS-DOS 5/6 (Schalter und Meldungen wie dort): `ATTRIB`
  (`+R -A … /S`, `/D` listet auch Verzeichnisse auf, 28.12.2026), `XCOPY` (`/S /E /A /M /P /K /Y`, Datum bleibt erhalten, Schreibschutz wird wie bei NT nur mit `/K` übernommen – Kopien von CD sind sonst schreibgeschützt),
  `MOVE`, `DELTREE`, `TREE` (`/F /A`), `LABEL`, `CHOICE` (`/C /N /S /T`,
  ERRORLEVEL), `SORT` (`/R /+n`), `FC` (Text mit Resynchronisation wie
  MS-DOS, `/B /C /N /nnnn`, Platzhalter und Verzeichnisse wie COMP); in COMMAND dazu `VOL`, `DATE`, `TIME`.
- `FORMAT X: [/V[:Name]] [/Q] [/S] [/F:Größe] [/FS:FAT]` wie MS-DOS, gebaut wie OS/2:
  FORMAT startet `U<Dateisystem>.EXE /FORMAT` aus `\DOS\SYSTEM` (für FAT
  `UFAT.EXE`). Disketten (2,88 MB, 1,44 MB, 1,2 MB, 720 KB, 360 KB; `/F:`
  wie MS-DOS: 360, 720, 1.2, 1.44, 2.88) und Partitionen
  (FAT12 bei Typ 01h, sonst FAT16 mit den Clustergrößen von MS-DOS 6);
  Disketten werden ohne `/Q` Spur für Spur formatiert, danach wird jeder
  Sektor gelesen und Fehlerhaftes gesperrt. Das Startlaufwerk wird nicht formatiert.
  Unformatierte Partitionen bekommen trotzdem einen Buchstaben.
  Wechselplatten (ZIP, MO) bekommen wie unter MS-DOS das Datenträgerbyte F0h.
  Auf Wechselplatten setzt AT-DOS keinen Merker „nicht sauber abgemeldet“ (wie bei Disketten).
  FDISK legt Partitionen wie MS-DOS nur über ganze Zylinder bis zum letzten an, den das BIOS meldet.
- `DISKCOPY [A: [B:]] [/V]` wie MS-DOS: alle Diskettenformate, mit einem
  Laufwerk über Diskettenwechsel, in mehreren Durchgängen, wenn der
  Speicher nicht reicht; unformatierte oder anders formatierte Ziel-
  disketten werden beim Kopieren formatiert, die Kopie bekommt eine neue
  Seriennummer
- `UNDELETE [Pfad][Muster] [/LIST] [/ALL]` wie MS-DOS 5 (ohne Löschschutz):
  Verteiler wie CHKDSK, die Arbeit macht `UFAT /UNDELETE` – Startcluster
  frei, dann Startcluster + nächste freie Cluster; erstes Zeichen wird
  abgefragt (`/ALL`: `#`)
- `CHKDSK /R` (wie Windows NT): Oberflächentest, defekte freie Cluster
  werden gesperrt, belegte verlegt (Lesbares gerettet); `SCANDISK X:` ruft
  `CHKDSK X: /F /R`
- Unicode-Dateinamen verlustfrei (5.2, aus 6.0): Namen mit Zeichen außerhalb
  von CP437 (Japanisch, Kyrillisch, Griechisch …) sehen Programme mit `_`
  an diesen Stellen, Kopieren (COPY, XCOPY, FM), Verschieben und der
  Weg von einer Joliet-CD auf FAT behalten aber das Original – der Kernel
  merkt es sich je Task, wenn ein Programm den Namen liest, und schreibt
  es beim Anlegen unter genau diesem Namen. Auf EA-Laufwerken stehen
  solche Namen als UTF-16 in `EA DATA. SF`; `CONVERT /LFN` überträgt sie
  in beide Richtungen ohne Verlust
- `CONVERT X: /LFN:VFAT | /LFN:EA` (5.2, aus 6.0): lange Namen eines
  FAT-Laufwerks zwischen `EA DATA. SF` und VFAT-Einträgen (Windows 95)
  umwandeln – vorher läuft CHKDSK, die Arbeit macht `UFAT /LFN:…`
  (Verzeichnisse und EA-Datei bis 512 KB, Zuordnungseinheiten bis 32 KB);
  `/FS:FAT32` gibt es erst in 6.0
- Drucker: Gerätenamen `PRN`, `LPT1`–`LPT3` und `NUL` in jedem Verzeichnis
  (`COPY BRIEF.TXT PRN`, `DIR > LPT1`); der Kernel gibt über den Parallel-
  port aus (Abfragebetrieb, andere Tasks laufen, solange der Drucker
  belegt ist; nach 30 s „nicht bereit“)
- `MODE COMn:b,p,d,s,P` bzw. `MODE COMn BAUD= PARITY= DATA= STOP= RETRY=`,
  `MODE LPTn:80|132,6|8,P` und `MODE` (alle Geräte) wie MS-DOS; `COM1`–`COM4`
  und `AUX` sind Gerätenamen (`COPY DATEI COM1`). Den Port einer seriellen
  Maus gibt der Kernel nicht her
- `PRINT [/D:Gerät] [/T] [Datei [/C] [/P] ...]` wie MS-DOS: Warteschlange
  `\DOS\SYSTEM\PRINT.QUE`, gedruckt wird von einem Hintergrund-Task
  (`PRINT /WORK`), `/T` und `/C` brechen auch den laufenden Druck ab
- `DEFRAG [X:] [/F | /U] [/V]` wie MS-DOS 6: Verteiler, die Arbeit macht
  `UFAT /DEFRAG` – fragmentierte Dateien zusammenlegen, mit `/F` (Vorgabe)
  Dateien in Lücken weiter vorn schieben; je Datei erst kopieren, dann neue
  Kette, dann Verzeichniseintrag, dann alte Kette frei (Absturz kostet
  nichts); Verzeichnisse bleiben an ihrem Platz
- Kernel über 1 MB (Vorbereitung 5.1): mit mindestens 512 KB erweitertem
  Speicher kopiert sich der Kernel beim Start (noch im Real Mode, per
  BIOS-Blockkopie) nach 1 MB; der konventionelle Speicher ab 64 KB wird
  frei (der Kernel liegt hinter der HMA)
- AT-DOS-Laufwerke gelten in der Kompatibilitätsbox als lokale (IOCTL
  4408h/4409h/440Dh, 6900h wie MS-DOS); FCB-Suche ohne versteckte Dateien
  (Korrektur im FreeDOS-Kern, `freedos/patches/`)
- SHARE in der Kompatibilitätsbox: eine mehrfach geöffnete Datei teilt
  sich einen Handle von AT-DOS, Freigabemodi und Bereichssperren (5Ch)
  wie mit SHARE.EXE, INT 2Fh 1000h meldet SHARE als geladen
- Vergleichstest der Box (18.11.2026): `\DEMO\BIOSCMP Datei [X:]` (auch auf der Diskette) ruft
  rund 180 BIOS- und DOS-Dienste auf, `tools/bioscmp.sh X rbox`
  vergleicht FreeDOS direkt mit der Kompatibilitätsbox
  (`docs/BOX-BIOS.md`). Behoben dabei im Redirector: Dateidatum (5701h)
  und Attribut beim Anlegen, 5Bh, Fehlercodes 03h/05h/10h wie DOS
- Umgebung der Kompatibilitätsbox (5.5): RBSHELL übernimmt aus
  `X:\AUTOEXEC.BAT` des Startlaufwerks die Zeilen `PATH`, `SET` und
  `PROMPT` (mit `%NAME%`, ohne `SET COMSPEC`) – COMMAND.COM führt sie
  in der Box nicht aus, Setup-Programme wie das von Word tragen dort ihren
  Pfad ein. `BLASTER` kommt aus den Einstellungen, die SB16.SYS gefunden
  hat (z. B. `A220 I5 D1 H5 P330 T6`); eine eigene `SET BLASTER`-Zeile
  geht vor.
- MSCDEX in der Kompatibilitätsbox (5.5): CD-Laufwerke von AT-DOS
  melden sich in der Box über INT 2Fh 15xxh wie unter MSCDEX 2.21
  (Laufwerke, Treiberkopf, VTOC, absolut lesen, Geräteaufträge) – für
  Spiele und Installationsprogramme, die MSCDEX abfragen. Kein CD-Audio.
- Dateien über den Redirector der Kompatibilitätsbox lassen sich jetzt
  auch in den EMS-Seitenrahmen, UMBs und die HMA lesen (5.5) – Lotus
  Works 3.0 lädt seine Overlays so und lief vorher nur ohne EMS-Treiber.
- A20 in der Kompatibilitätsbox (5.5): RBHMA schaltet A20 wie HIMEM
  wirklich um – mit Programmen, die mit EXEPACK gepackt sind (z. B.
  Lotus Works 3.0), kam sonst „Packed file is corrupt“ oder ein Hänger.
- `RBOX [Abbild.IMG | Datei.COM | /C Befehl]` (5.1): Kompatibilitätsbox im
  echten Real Mode mit FreeDOS (8086-Bau, startet von `\DOS\MDOS\FREEDOS.IMG`;
  COMMAND.COM kommt aus `X:\DOS\MDOS` des Startlaufwerks, dann sind A:/B:
  in der Box die Disketten von AT-DOS – fehlt die Datei, bleibt A: das
  Abbild, nur lesend); `PATH` der Box beginnt mit `X:\DOS\MDOS`, dort liegt
  auch das MEM von FreeDOS (deutsch) – wie `\OS2\MDOS` bei OS/2: MEM in
  der Box zeigt den DOS-Speicher, MEM in AT-DOS den eigenen; die Maus
  bedient in der Box CuteMouse (FreeDOS, dieselbe Maus wie MOUSE.SYS,
  PS/2 oder seriell), solange die Box vorn ist; FreeDOS liegt in der HMA,
  COMMAND.COM lagert sich per XMS aus (`RBHMA.SYS`, XMS-Blöcke im
  erweiterten Speicher von AT-DOS, `RBXMS=` in KB, Vorgabe 1024; rund
  605 KB frei); EMS gibt es in der Box über eine echte EMS-Karte: im
  Startabbild liegt `LTEMM.EXE` (EMS-4.0-Treiber für die Lo-tech-Karte und
  Nachbauten, BSD-Lizenz, `ltemm/HERKUNFT.txt`, für AT-DOS bis 4080 KB je
  Karte), in dessen CONFIG.SYS als `REM DEVICE=A:\LTEMM.EXE /p:D000
  /i:260` – REM entfernen (`LOOP C:\DOS\MDOS\FREEDOS.IMG`, EDIT, `LOOP X:
  /D`), Seitenrahmen auf einen freien Bereich (nicht C800h–CFFFh beim
  SCAT); kleine Lesezugriffe über die
  Netzlaufwerke puffert RBSHELL (1 KB je Ausflug statt eines Bytes – MEM
  von FreeDOS startet dadurch schnell); vom Startabbild liest RBOX nur, was
  FreeDOS braucht (120 statt 720 KB), und gibt diese Stücke bei
  Speichermangel wieder ab. Mit `PROTECTONLY=NO` in der
  CONFIG.SYS lädt AT-DOS die Box wie OS/2 1.x gleich beim Start (die
  640 KB bleiben ihr fest, CMD /P startet `RBOX /P` in eigener Sitzung,
  nach dem ersten Prompt geht es von selbst zurück zu AT-DOS; Alt+Esc
  wechselt danach sofort, EXIT und Strg+Alt+Entf starten sie neu) – AT-DOS steht, solange sie vorn ist; Alt+Esc wechselt
  zurück in die Sitzungen und wieder hinein, EXIT oder Strg+Alt+Entf
  beendet sie. GW-BASIC liegt in `\DOS\MDOS` (5.7). `RMSIZE=384` (256–640, Vorgabe 640) gibt der Box weniger
  Speicher und lässt AT-DOS den Rest – mit `PROTECTONLY=NO` 256 KB mehr. Die AT-DOS-Laufwerke ab C: erscheinen in der Box als
  Netzlaufwerke (RBOX erledigt die Zugriffe); Platten direkt und der
  erweiterte Speicher bleiben für die Box unsichtbar. Die Box beginnt im
  aktuellen Verzeichnis und hat dieselbe Tastaturbelegung wie AT-DOS (KEYB).
  Rückweg auf dem 386 per PE löschen, auf dem 286 per Prozessor-Reset
  (`RBRESET=FAULT` per Dreifachfehler wie OS/2); `RBOX \DEMO\RBTEST.COM`
  testet ohne DOS. Die anderen Programme laufen weiter, während die Box vorn
  ist – nur, wenn dort ein Programm Rechenzeit will (wer auf Tasten
  wartet, zählt nicht): je 2 BIOS-Takte (386) bzw. 4 (286) ein kurzer
  Ausflug, `RBSLICE=n` in der CONFIG.SYS, 0 = aus. Grafik und Zustand des 287 überstehen Alt+Esc.
  Messen: `RBOX \DEMO\RBTIME`
- MS-DOS statt FreeDOS in der Kompatibilitätsbox (wie auf 6.x): **MKDOSIMG**
  `Quelle: [Werkzeuge] [/N:NAME.IMG]` baut aus der eigenen DOS-Kopie
  (Startdiskette oder Festplatte mit installiertem MS-DOS 4.0–6.22 bzw.
  PC DOS) `\DOS\MDOS\NAME.IMG` (so klein wie möglich, meist 360 KB – die
  Box hält es im Speicher), COMMAND.COM und Werkzeuge kommen nach
  `\DOS\MDOS\NAME\`; LTEMM.EXE kommt mit, in der CONFIG.SYS des Abbilds
  steht `REM DEVICE=A:\LTEMM.EXE /p:D000 /i:260` (REM weg mit Lo-tech-Karte);
  `DOS_IMAGE=NAME.IMG` unter `[*]` in
  `\DOS\MDOS\DOSBOX.INI` wählt es für RBOX (oder `RBOX NAME.IMG`). In
  QEMU mit MS-DOS 5.0/6.0/6.20/6.22 und PC DOS 5.0/6.3/2000 geprüft
  (BIOSCMP), in 86Box auf dem SCAT (286) mit MS-DOS 5.00.
- `TASKMAN [/L | /K Nummer|Name]` Taskmanager (aus 6.0): Vollbild mit der
  Liste der Programme, Entf beendet mit Rückfrage; auch mit
  Strg+Umschalt+Esc. Kooperativ: ein Programm, das ohne FAPI-Aufruf
  rechnet, gibt den Prozessor nie ab – dagegen hilft auch TASKMAN nicht
- `MSD [/S]` Systemdiagnose wie MSD von MS-DOS 6: Knöpfe mit Kurzangabe
  (Computer, Speicher, Video, Betriebssystem, Maus, Laufwerke, LPT, COM,
  IRQ-Status, Treiber), Einzelheiten im Fenster, Bedienung mit Buchstaben,
  Pfeilen oder Maus; `/S` als Bericht auf die Standardausgabe; lange
  Werte (PATH) werden umbrochen, die Maus-Seite nennt Anschluss und IRQ
  (5.2, aus 6.0 – Version aus dem Kernel, dieselbe Quelle wie dort)
- `SUBST [X: [Y:]Pfad] | X: /D` wie MS-DOS: der Kernel setzt X:-Pfade auf
  das Verzeichnis um; Programme sehen X: (aktuelles Verzeichnis, Eingabeaufforderung)
- `JOIN [X: [Y:]Pfad] | X: /D` wie MS-DOS 3.1–5.0: hängt ein Laufwerk in ein
  leeres Verzeichnis ein (Gegenstück zu SUBST, im Kernel statt in COMMAND –
  CHKDSK, FORMAT usw. sehen weiter das echte Laufwerk)
- `DISKCOMP [A: [B:]]` (Disketten Spur für Spur, Seriennummer zählt
  nicht), `COMP [Daten1] [Daten2] [/D /A /L /N=n /C]` (Byte für Byte, bis
  10 Unterschiede, Muster wie `*.BAK`), `REPLACE Quelle [Ziel] [/A /P /R
  /S /U /W]` und `EXPAND Datei … Ziel` (entpackt SZDD-Dateien wie `*.EX_`
  von Microsoft-Disketten, der Name kommt aus dem Kopf zurück) wie MS-DOS;
  dazu `COMPRESS [/R] Quelle [Ziel]` wie aus den Microsoft-Entwickler-
  paketen (packt ins SZDD-Format, `/R` macht `BRIEF.TX_`)
- `CUT -c|-b|-f LISTE [-d X] [-s] [--complement] [--output-delimiter=T]
  [Datei…]` nach dem Vorbild von GNU cut (Zeichen oder Felder je Zeile,
  auch in Pipes: `DIR /B | CUT -c1-8`)
- Packprogramme (5.3, aus 6.0; eigener Deflate-Kern nach RFC 1951, kein fremder Code;
  nur auf der Platte, gebunden – laufen auch unter MS-DOS und in den
  Boxen): `GZIP`/`GUNZIP [-d -c -k -f -l -t -v -1..-9] [Datei…]` wie GNU
  gzip (`BRIEF.TXT` -> `BRIEF.TXT.gz`, ohne Datei als Filter, mehrteilige
  `.gz`), `TAR -c|-t|-x [-v -z -k] [-f Archiv] [-C Verz] [Name…]` wie GNU
  tar (`tar xzvf a.tgz`, ustar mit langen Namen über 100 Zeichen, gzip
  wird beim Lesen erkannt), `ZIP [-r -j -0..-9 -q] Archiv Datei…` (ergänzt
  vorhandene Archive) und `UNZIP [-l -v -t -o -n -j -q -d Ziel] Archiv
  [Name…]` wie Info-ZIP (PKZIP 2.x: gespeichert und Deflate)
- Entpacker für ältere DOS-Archive (eigener Kern `lzh.c`): `UNARJ`,
  `UNZOO` und `UNLHA [e|x|l|v|t] [-l -v -t -o -n -j -q -d Ziel] Archiv
  [Ziel\] [Name…]` – jedes erkennt ARJ, ZOO und LHA am Inhalt, auch in
  selbstentpackenden `.EXE`/`.COM`. ARJ Methode 0–4, ZOO gespeichert/
  LZW/lh5, LHA/LHarc/LArc lh0/lh1/lh4–lh7/lz4/lzs/lz5 (Kopfstufen 0–2);
  `unarj e a.arj c:\ziel\` wie das Original
- `LHA` und `ARJ` legen solche Archive auch an (eigener Packer `lzhenc.c`):
  `LHA a|u|f|m|d [-r] [-o5|-o6|-o7|-z] [-h1|-h2] Archiv [Datei…]` und
  `ARJ a|u|f|m|d [-r] [-m0..-m3] Archiv [Datei…]` – hinzufügen, nur
  Neueres, nur Vorhandenes erneuern, verschieben, löschen; `x e l v t`
  wie UNLHA/UNARJ. Was nicht kleiner wird, wird gespeichert. Die
  Archive lesen LHA 2.x/lhasa bzw. ARJ 2.x/3.x
- `ZOO a|u|f|m|d [-r] [-z] Archiv[.ZOO] [Datei…]` legt ZOO-Archive an und
  pflegt sie (immer lh5 wie `zoo ah`, Zusätze am Befehl wie `ah` werden
  angenommen); alte Einträge, auch LZW, bleiben erhalten, gelöschte
  fallen beim Neuaufbau weg; `x e l v t` wie UNZOO
- `7ZDEC [e|x|l|t] [-l -t -o -n -j -q -d Ziel] Archiv[.7Z] [Ziel\]
  [Name…]` entpackt 7z-Archive von 7-Zip (Copy, LZMA, LZMA2, BCJ x86,
  Delta; gepackter Kopf, feste und einzelne Ordner) und `.LZMA`-Dateien
  (eigener LZMA-Kern `lzma.c`). Wörterbuch im Speicher bis knapp 1 MB
  (5.x: 16 LDT-Einträge je Programm); größere über eine Zwischendatei –
  so entpackt es jedes Archiv. Nicht: BCJ2, PPMd,
  Verschlüsselung
- `7ZA a [-r] [-mx=0..9] [-q] [-y] Archiv[.7Z] [Datei…]` legt 7z-Archive
  an (eigener LZMA-Packer `lzmaenc.c`, Wörterbuch auf 5.x 128 KB – mehr
  Segmente erlaubt die LDT von 5.x nicht, 6.0 nimmt bis 4 MB; fester Ordner,
  Namen UTF-16, Datum, Attribute; `-mx=0` speichert); `x e l t` ruft
  7ZDEC. 32-Bit-Programme (PE, LE/LX von DOS/4GW, ELF) kommen in einen
  eigenen Ordner mit BCJ-x86-Filter davor (auch mit DOS/4GW gebundene
  wie DOOM.EXE). 7-Zip liest die Archive. Nur
  neue Archive (`-y` überschreibt), noch kein gepackter Kopf
- Textwerkzeuge nach dem Vorbild von GNU, alle auch in Pipes:
  `HEAD [-n N] [-c N] [-q|-v] [Datei…]` (Anfang, Vorgabe 10 Zeilen),
  `TAIL [-n N|+N] [-c N] [-f] [Datei…]` (Ende; `-f` bleibt dran und zeigt,
  was andere Programme anhängen – Taste beendet), `WC [-l -w -c -m -L]`
  (Zeilen, Wörter, Bytes, Summenzeile), `UNIQ [-c] [-d|-u] [-i] [Ein
  [Aus]]` (gleiche Nachbarzeilen, meist hinter `SORT`) und `TR [-c -d -s]
  Satz1 [Satz2]` (Zeichen ersetzen/löschen, Bereiche `a-z`, `\r`,
  `[:upper:]` …), z. B. `TYPE BRIEF.TXT | TR -d \r` oder
  `SORT < NAMEN.TXT | UNIQ -c`; `CAT [-A -b -e -E -n -s -t -T -v]
  [Datei…]` (5.3) hängt Dateien aneinander (Platzhalter, `-` =
  Standardeingabe, nummerieren, Leerzeilen zusammenfassen, Steuerzeichen
  sichtbar); aus 6.1 (5.4): `STRINGS [-f] [-n N] [-t d|o|x] [-o] [-w]
  [-e s|S|l|b] [Datei…]` wie GNU strings, `MD5SUM`/`SHA1SUM [-b] [--tag]
  [-c Liste] [Datei…]` wie GNU, `HEXDUMP [-C|-b|-c|-d|-o|-x] [-n n]
  [-s n] [-v]` wie util-linux und `XXD [-a -b -c n -e -g n -i -l n -o n
  -p -r -s n -u] [Ein [Aus]]` wie xxd (`XXD -r` patcht); `DMESG [-c] [-C]
  [-n Zeilen]` zeigt die letzten 8 KB der Kernelmeldungen mit der Zeit
  seit dem Start (Startzeilen, Treiber, abgebrochene Programme)
- Weitere Werkzeuge aus 6.3 (auf der Platte bzw. den Setup-Disketten):
  `DIFF` (normal und `-u`), `PATCH`, `SED`, `HEXEDIT`, `WHERE`, `DU`, `DF`,
  `TOUCH`, `TEE`, `XARGS`, `SEQ`, `SLEEP`, `TIMEOUT`, `BASE64`,
  `SHA256SUM`, `FREE`, `UNAME`, `WHOIS`, `DIG` (wie BIND-dig), `NSLOOKUP`
  wie unter Windows, `AT` (Zeitplaner wie NT: `AT 14:30 /EVERY:Mo "Befehl"`,
  Dienst `AT /SERVICE` startet von selbst);
  `PS`, `KILL`, `PSTREE`, `TOP`, `UPTIME` (Rechenzeit je Programm);
  `SHARE` (Platzhalter für Setups, die die Datei verlangen; Dateisperren
  macht AT-DOS selbst);
  Netz: `ARP`, `TRACERT`, `ROUTE PRINT`, `CURL` (nur http – TLS gibt es
  erst ab 6.3 für den 386)
- CMD mit den Befehlen aus FreeCOM/NT (aus 6.3): `PUSHD`/`POPD`/`DIRS`,
  `HISTORY`, `ALIAS`, `WHICH`, `CDD`, `SET /P /A`, `IF /I`, `IF DEFINED`,
  Vergleiche `EQU NEQ LSS LEQ GTR GEQ`, `FOR /D /R /L /F`, `COPY /Y /V`,
  `DEL /P /Q /S`, `DATE /T`, `TIME /T`, `DIR /L`, `BEEP`, `TITLE`
- `RUN=Programm` in der CONFIG.SYS startet Dienste losgelöst wie bei OS/2
  (bis 8 Zeilen; ab Werk der AT-Zeitplandienst); die Tastatur-LEDs für Num,
  Feststell und Rollen folgen den Tasten; `MODE CON RATE=n DELAY=n` stellt die
  Tastaturwiederholung
- `BACKUP` und `RESTORE` im Format von MS-DOS 3.3–5.0 (lange Namen in
  `NAMES.nnn`, auch Namen außerhalb der Codepage)
- Netzdrucker: `NET USE LPT1: \\server\drucker` leitet LPT1–3/PRN an
  eine SMB-Druckfreigabe, seit 5.9 auch an Netzwerkdrucker:
  `tcp://Rechner[:9100]`, `lpr://Rechner/Schlange`, `ipp://Rechner/ipp/print`.
  `LPR Ziel Datei …` druckt ohne Umleitung, `LPR -Q lpr://Rechner/Schlange`
  zeigt die Warteschlange. Der Drucker muss die Daten verstehen (PCL,
  PostScript, Text)
- `DD [if=Quelle] [of=Ziel] [bs=n] [count=n] [skip=n] [seek=n] [conv=…]
  [status=…] [-y]` (5.9): blockweise kopieren wie `dd`, auch ganze Laufwerke
  (`A:`, `D:`) und Platten (`HD0`, `HD1` …), dazu `ZERO`, `RANDOM`, `NUL`.
  `DD if=A: of=DISK1.IMG` liest eine Diskette ein, `DD if=DISK1.IMG of=A:`
  schreibt sie. Vor dem Überschreiben eines Laufwerks fragt es nach (`-y`
  nicht); das Startlaufwerk lehnt es ab
- Absturzprotokoll: eine Kernel-Panik schreibt Meldung, Task und die
  letzten Kernelmeldungen auf die Startplatte; der nächste Start hängt sie
  an `\DOS\SYSTEM\PANIC.LOG` und nennt sie unter den Startmeldungen
- `FM [Verz1 [Verz2]]`, der AT-DOS-Dateimanager (5.8: Menüleiste mit F9 oder
  Alt, Sortierung, Attribute): zwei Verzeichnisfenster
  nebeneinander (Tab wechselt), Einfg/Grau + - * markieren, F3 Ansehen
  im eigenen Betrachter nach dem Vorbild von mcview (beliebig große
  Dateien, F2 Umbruch, F4 Hex, F5 Gehe zu Zeile/Offset, F7 Suchen mit
  Hervorhebung, `n` weiter), F4 Bearbeiten (EDIT), F5 Kopieren, F6 Verschieben/Umbenennen,
  F7 Verzeichnis, F8 Löschen (Verzeichnisse mit Inhalt; Kopieren,
  Verschieben und Löschen lassen sich mit Esc oder dem Knopf abbrechen,
  eine halb kopierte Datei wird entfernt), Alt+F1/F2
  Laufwerk, Strg+O zeigt den Bildschirm der Sitzung, Befehlszeile unten
  (Tippen, Eingabe; Strg+Eingabe übernimmt den Namen), Maus (auch die
  Knöpfe in den Dialogen), lange Namen
- ANSI wie bei OS/2 fest in der Bildschirmausgabe (kein ANSI.SYS nötig):
  Cursor, Löschen, Farben; `ANSI [ON|OFF]` je Sitzung
- Leere Disketten- und CD-Laufwerke melden „Laufwerk nicht bereit - keine
  Diskette/CD eingelegt“ (CD: der Treiber fragt per REQUEST SENSE nach;
  eine anlaufende CD wartet er bis 10 s ab)
- `TEMP` und `TMP` stehen wie bei Windows von Anfang an in der Umgebung
  (`X:\TEMP` auf dem Startlaufwerk, beim Start von Diskette `C:\TEMP`,
  wenn es C: gibt; `SET TEMP=` in CONFIG.SYS geht vor). `CMD /P` legt
  das Verzeichnis beim Start an
- `FDISK [/STATUS] [/MBR]` wie MS-DOS 5/6: primäre und erweiterte
  Partitionen, logische Laufwerke, aktive Partition, löschen, anzeigen;
  `/MBR` erneuert den Startcode (der MBR von AT-DOS lädt über LBA und die
  BIOS-Geometrie). Logische Laufwerke in erweiterten Partitionen hängt der
  Kernel beim Start ein, auch auf Platten von MS-DOS.
- `CFDISK` (5.7) teilt Festplatten im Vollbild auf, Bedienung nach Art von
  cfdisk unter Linux: alle Platten mit Partitionen und freiem Platz auf
  einer Seite, unten Typ, Dateisystem, Bezeichnung, Einhängepunkt
  (Buchstabe, JOIN-Verzeichnis) und freier Platz. Neu (FAT, HPFS;
  logische Laufwerke legen die erweiterte Partition selbst an),
  Löschen, Aktiv, Typ (auch als Hexzahl); Tasten oder Maus, 25 bis 50
  Zeilen. Geschrieben wird erst nach „Schreiben“ und Eintippen von `JA`,
  danach gilt die Aufteilung **ohne Neustart** (`DRVL_RESCAN`); nur wenn
  ein geändertes Laufwerk benutzt wird, startet CFDISK beim Beenden neu.
  Platten mit offenen Dateien (Auslagerungsdatei), GPT oder mehr als 24
  logischen Laufwerken nur zum Ansehen. FDISK bleibt daneben; beide
  nutzen `apps/partlib.c` (`docs/WERKZEUGE.md` „CFDISK“).
- `SYS [Quelle:] Ziel: [/A]` überträgt `ATDOS.SYS`, `CMD.EXE`, `\DOS\SYSTEM`,
  `CHKDSK.EXE` und (falls fehlend) `CONFIG.SYS`/`AUTOEXEC.CMD`, dazu den
  Startcode in den Bootsektor; mit `/A` zusätzlich alle Programme aus
  `\DOS`, die DOS-Box (`\DOS\MDOS`), die Klangbänke
  (`\DOS\SYSTEM\SFBANK`) und `\DEMO` – vollständige Installation. `ATSYS`
  (unter MS-DOS) kopiert dieselben Verzeichnisse; Systemdateien (z. B. eine
  dorthin gelegte `SWAPPER.DAT`) lassen beide aus. Disketten nur leer (`FORMAT A: /S`). Der
  Diskettenbootsektor meldet „Keine Systemdiskette“, wenn `ATDOS.SYS` fehlt.
- `CHKDSK [X:] [/F] [/V]` wie MS-DOS: prüft FAT, Ketten, Dateigrößen,
  Querverbindungen und verlorene Zuordnungseinheiten; `/F` repariert
  (verlorene Ketten als `FILEnnnn.CHK`, Größen, FAT-Kopien). CHKDSK kennt
  selbst kein Dateisystem: Es fragt den Kernel (`DosQFSInfo`) und startet
  `U<Dateisystem>.EXE` aus dem PATH, für FAT also `UFAT.EXE` – wie
  `UFAT.DLL`/`UHPFS.DLL` bei OS/2. Ein neues Dateisystem bringt sein `.IFS`
  und sein `U….EXE` mit. Für `/F` wird das Laufwerk gesperrt; geht das nicht
  (Dateien offen), merkt CHKDSK es wie Windows NT für den nächsten Start vor
  (`\AUTOCHK.LST`), `CMD /P` prüft dann vor `AUTOEXEC.CMD`.
  Querverbindungen behebt `/F` wie ScanDisk: Der gemeinsame Rest wird für
  die zweite Datei in freie Cluster kopiert. ERRORLEVEL wie bei NT: 0 keine
  Fehler, 1 behoben, 3 nicht behoben oder nicht prüfbar. GREP liefert wie
  GNU grep 0/1/2 (Treffer/keiner/Fehler), FIND wie MS-DOS 6 ebenso.
  Wie bei NT und OS/2 merkt sich jede FAT16-Platte, ob sie sauber
  abgemeldet wurde (FAT[1] Bit 15, wie Windows 95/NT; MS-DOS stört es
  nicht): beim ersten Schreiben gelöscht, bei `SHUTDOWN`, `POWEROFF` und
  Strg+Alt+Entf gesetzt. Fehlt es beim Start, prüft `CMD /P` die Platte
  mit `CHKDSK /F`. `AUTOCHECK=CD` in der CONFIG.SYS beschränkt das auf
  bestimmte Laufwerke, `AUTOCHECK=` ohne Buchstaben schaltet es ab.
- Sitzungen wie bei OS/2: jedes per `START` gestartete Programm hat einen
  eigenen Bildschirm, **Alt+Esc** wechselt, **Strg+C** bricht ab,
  **Strg+Alt+Entf** schließt alle Dateien, leert die Platten-Caches und
  startet neu; hängt ein Programm, nach spätestens 5 s trotzdem (zweimal
  drücken: sofort)
- Tastaturtreiber (IRQ 1), deutsche Belegung mit Umlauten und AltGr fest
  eingebaut; `KEYB US`, `GB`, `FR`, `SP`, `IT`, `DK`, `NO`, `SV`, `PL`
  (Polnisch für Programmierer, AltGr + Buchstabe) lädt andere Belegungen aus
  `.KBL`-Dateien (5.2). Die Belegungen sind Unicode (vier Ebenen: normal,
  Umschalt, AltGr, Umschalt+AltGr; Feststelltaste auch für Umlaute und
  Akzentbuchstaben); der Kernel leitet daraus die Zeichen der aktiven
  Codepage ab, auch nach `CHCP`. `KEYB DK,865` stellt die Codepage gleich
  mit um; fehlen Zeichen in der Codepage, sagt KEYB wie viele. Die
  Kompatibilitätsbox bekommt die Zeichen der aktiven Codepage, zeigt sie
  aber mit dem Zeichensatz des Video-BIOS (437)
- A20 über den Tastaturcontroller, GDT/IDT, Wechsel per `LMSW`
- PIC auf 20h/28h umgelegt, Systemtakt 100 Hz
- FAPI-Call-Gate (Selektor 0023h) von Ring 3 nach Ring 0
- je Task ein 286-TSS und eine eigene LDT, Ring 3, IOPL 0
- Speicherverwaltung über die vollen 16 MB in 256-Byte-Einheiten,
  Segmente per `DosAllocSeg`/`DosFreeSeg`, Aufräumen bei Task-Ende
- kooperativer Scheduler mit Hardware-Taskwechsel (`JMP` auf TSS)
- Ausnahmen in Anwendungen beenden nur den Task, nicht das System
- Koprozessor (287/287XL) je Task: jedes Programm hat seinen eigenen
  287-Zustand, getauscht erst, wenn ein anderes Programm wirklich rechnet
  (#NM nach dem Taskwechsel, wie OS/2); ein 287-Fehler (IRQ 13) beendet
  nur das Programm. Test: `\DEMO\FPUTEST [Start [Schritte]] [/W] [/E]`
  zweimal gleichzeitig

**MODE CON LINES=25|43|50** stellt die Zeilenzahl der eigenen Sitzung um
(wie OS/2: jede Sitzung hat ihre eigene, beim Wechsel stellt der Kernel die
Karte um). 43 und 50 Zeilen nur mit VGA: 350 bzw. 400 Rasterzeilen mit dem
8x8-Zeichensatz aus dem ROM der Karte; `MODE CON` zeigt den Zustand,
`MODE CO80` geht zurück auf 25. EDIT, LESS, MORE und `DIR /P` nutzen alle
Zeilen.

Programme auf der Diskette: **EDIT** ist ein Bildschirm-Editor wie MS-DOS
EDIT (Vollbild, Menüs mit Alt oder F10, Markieren mit Umschalt,
Umschalt+Entf/Strg+Einfg/Umschalt+Einfg, Strg+Y, Suchen/Weitersuchen (F3)/
Ändern, Strg+S; Text bis 512 KB, Tabulatoren werden zu Leerzeichen;
Dialoge mit Tab und Pfeiltasten; Öffnen mit Dateiliste, Verzeichniswechsel
und Mustern wie `*.TXT`; beim Herunterfahren fragt EDIT, ob geänderter Text
gespeichert werden soll).
Alt+Taste liefert wie beim BIOS Zeichen 0 und den Scancode, Alt allein
`KEY_ALT` (3800h). **LESS** zeigt Text an und blättert vor und
zurück nach dem Vorbild von GNU less (Bild/Pfeile, `g G`, `123g`, `/` `?`
`n N` mit Hervorhebung, `-N` Zeilennummern, `-i`, `h` Hilfe; aus Datei oder
Pipe), **GREP** sucht mit regulären Ausdrücken nach dem
Vorbild von GNU grep (`-i -v -n -c -l -h -H -r -s -E`, `. * + ? ^ $ [..] |`,
Platzhalter in Dateinamen, erkennt Binärdateien), **MORE** blättert seitenweise, **FIND** sucht
Text (`/V /C /N /I`, wie MS-DOS), **MEM** zeigt den Arbeitsspeicher als kurze Übersicht (passt auf einen Bildschirm), mit `/F` als volle Tabelle wie das MEM von FreeDOS, aufgeschlüsselt nach Kernel, Kernel-Tabellen, Treibern und Dateisystemen, Taskverwaltung, Sitzungen, Seitentabellen, Programmen, DLLs, AllocSeg, gemeinsamen Segmenten, Platten-Cache und DOS-Boxen, dazu konventionell/erweitert und die Auslagerungsdatei; `/C` listet wie MS-DOS die Programme mit Code, Daten und AllocSeg (geteilter Code mit `*`), `/D` (5.7) listet jeden Block unter 640 KB mit Adresse, Größe, Besitzer und ob er fest liegt, beweglich ist (zieht um, wenn die DOS-Box den Platz braucht) oder als Platten-Cache abgegeben wird, `/P` hält nach jeder Bildschirmseite an (6.5/5.6; vorher war `/C` „ohne Platten-Cache“; in der Box gilt das FreeDOS-MEM aus `\DOS\MDOS`), **TASKA**
zählt und gibt per `DosYield()` ab (schön mit `START TASKA` im Hintergrund),
**TASKB** fordert zehn Segmente zu 64 KB an, prüft sie, gibt die Hälfte frei
und überlässt den Rest dem Kernel, **TASKC** versucht direkt nach B800:0000 zu
schreiben und wird per #GP beendet.

## Programmformat

FAPI-Programme sind `.EXE`-Dateien mit einem MZ-Stub vorn: Unter MS-DOS
gestartet, meldet er nur „Diese FAPI-Anwendung kann nicht im Real Mode
ausgeführt werden.“

**Gebundene Programme laufen auch unter MS-DOS** – wie die Family API von
OS/2 mit `BIND`: Statt der Meldung tragen sie den FAPI-Stub (`stub/`,
knapp 11 KB) mit sich, der unter MS-DOS 3.1 und neuer (ab 80286) das
Programmabbild als 64-KB-Segment zurechtlegt und jeden FAPI-Aufruf in
DOS-, BIOS- und Maustreiber-Aufrufe übersetzt (Dateien, Verzeichnisse,
Umgebung, Programmstart, Tastatur, Bildschirm samt VioGetBuf und
Vollbild, VGA-Grafik 13h/12h/Mode X, Maus über INT 33h, Strg+C als
SIG_BREAK). Dieselbe Datei läuft also unter AT-DOS und unter MS-DOS.
Gebunden sind GZIP, GUNZIP, TAR, ZIP, UNZIP, UNARJ, UNZOO, UNLHA, LHA, ARJ, ZOO, 7ZDEC, 7ZA, CAT, STRINGS, MD5SUM, SHA1SUM, HEXDUMP, XXD, MORE, FIND, GREP, LESS, SORT, FC, COMP, CUT, HEAD, TAIL,
WC, UNIQ, TR, EXPAND, COMPRESS, EDIT, FM, TREE, ATTRIB, XCOPY, MOVE,
DELTREE, CHOICE, REPLACE, LABEL, MSD und die Demos GRAFIK, MOUSETST,
FPUTEST (`BINDAPPS` in build.sh, `mkfx.py --bind`) – sie laufen damit
auch in RBOX.
Unter DOS nicht möglich: Sitzungen, Pipes im Kernel, Laufwerke als Ganzes
(CHKDSK, FORMAT, FDISK), SUBST/JOIN, lange Namen. Möglich macht es der
Gate-Zeiger: Programme rufen die FAPI über `call far [2]`, der Zeiger am
Anfang von crt0 zeigt unter AT-DOS auf das Call-Gate 0023:0000, unter DOS
trägt der Stub seine Übersetzung ein.

Dahinter folgt der FX-Kopf mit der Signatur `CH` – nach dem Vorbild von MZ,
den Initialen von Mark Zbikowski (siehe `include/fx.h`), mit
Größe von Code, Daten, BSS und Stack sowie dem Einsprung. Code und Daten
sind getrennte Segmente (je bis 64 KB); läuft ein Programm mehrfach (z. B.
COMMAND in jeder Sitzung), teilen sich alle Instanzen das Codesegment wie
bei OS/2, jede hat nur ihr eigenes Datensegment. `tools/mkfx.py` erzeugt die
Dateien aus dem Watcom-Abbild.

**Symbole im Programm** (5.6, 17.12.2026, wie main 0dbbc38, Wunsch des
Nutzers): FX 2 kann hinter dem Abbild einen Ressourcenteil tragen
(`FX_FLAG_RES`, `res_off` im Kopf, „RS“ + Einträge Typ/Kennung/Offset/
Länge, `include/fx.h`); Typ `FXR_ICON` ist eine ganze .ICO-Datei. Der
Lader liest ihn nicht, die Datei bleibt unter 65.280 Byte. `mkfx.py
--res=A.ICO,B.ICO` hängt die Symbole an (build.sh `icons_of`);
ExtractIcon (`gui/icon.c`) liest sie wie aus NE-Dateien und sucht Namen
ohne Pfad wie beim Laden. PROGMAN.EXE trägt 0 Programm-Manager, 1 Gruppe,
2 Standard, 3 Befehlszeile, 4 DOS-Box; CONTROL.EXE 0 und 1–9 die
Bereiche; WINFILE, NOTEPAD, CLOCK, CALC, SYSINFO, PRINTMAN,
WINHELP je eins. Keine
.ICO-Dateien mehr in `\DOS`; alte PROGRAMM.INI-Einträge mit .ICO-Namen
finden das Symbol im Programm.

## FAPI (Stand Meilenstein 9)

Dateinamen und Pfade nehmen bis 260 Zeichen an (wie bei OS/2), auch wenn FAT
selbst nur 8.3 kennt.

| AX | Funktion        | Argumente                       |
|----|-----------------|---------------------------------|
| 0  | DosGetVersion   | → AX = 0500h                    |
| 1  | VioWrtStr       | BX = String, CX = Zeile<<8\|Spalte |
| 2  | DosYield        | –                               |
| 3  | DosExit         | BX = Rückgabewert 0–255 (ERRORLEVEL); `main` ohne DosExit liefert 0 |
| 4  | DosSleep        | BX = Millisekunden              |
| 5  | DosMemInfo      | BX = `struct fapi_meminfo` (KB) Ab 6.5/5.6 mit CX ≥ 62 (`MEMINFO_V65`) dazu die Gruppen `drv_kb`, `ktab_kb`, `task_kb`, `ses_kb`, `pgt_kb`, `dll_kb`, `shr_kb` und `conv_kb`/`conv_free_kb` (der Kernel zählt sie beim Aufruf aus seinen Tabellen; MEM zeigt den Rest). |
| 6  | DosAllocSeg     | BX = Größe, 0 = 64 KB → AX = Selektor |
| 7  | DosFreeSeg      | BX = Selektor                   |
| 8  | KbdCharIn       | → AX = Zeichen \| Scancode<<8   |
| 9  | KbdPeek         | wie 8, wartet nicht, 0 = nichts |
| 10 | VioWrtTTY       | BX = Text, CX = Länge           |
| 11 | VioCls          | –                               |
| 12 | DosExecPgm      | BX = Befehlszeile, CX = 0 warten / 1 eigene Sitzung |
| 13 | DosGetArgs      | BX = Puffer (81 Bytes)          |
| 14 | DosOpen         | BX = Pfad → Handle              |
| 15 | DosRead         | BX = Handle, CX = Puffer, DX = Länge → Bytes |
| 16 | DosClose        | BX = Handle                     |
| 17 | DosFindEntry    | BX = `struct fapi_dirent`, CX = Nummer, DX = Verzeichnis (0 = aktuelles); CX Bit 14 (`FIND_LNAME`, 5.8): lange Namen auch ohne Merker |
| 18 | KbdSetLayout    | BX = `.KBL`-Daten (Version 1: 278 Bytes CP437, Version 2: 728 Bytes Unicode), 0 = eingebaute → Anzahl Zeichen, die die aktive Codepage nicht hat / FAPI_ERROR |
| 19 | KbdGetLayout    | BX = Puffer (4 Bytes) für die Kennung; mit CX >= 278 die ganze aktive Belegung im .KBL-Format (für die Box von 5.1) |
| 20 | DosChDir        | BX = Pfad                       |
| 21 | DosQCurDir      | BX = Puffer (130 Bytes) → z. B. `C:\DOS`; CX Bit 15 (`CURDIR_LNAME`, 5.8): lange Namen auch ohne Merker, Puffer 263 Bytes |
| 22 | DosSelectDisk   | BX = Laufwerk (0 = A:)          |
| 23 | DosQCurDisk     | → AX = Laufwerk                 |
| 24 | DosCreate       | BX = Pfad → Handle (legt an oder kürzt auf 0) |
| 25 | DosWrite        | BX = Handle, CX = Puffer, DX = Länge → Bytes |
| 26 | DosDelete       | BX = Pfad                       |
| 27 | DosMkDir        | BX = Pfad                       |
| 28 | DosRmDir        | BX = Pfad (muss leer sein)      |
| 29 | DosMove         | BX = alter, CX = neuer Pfad (gleiches Laufwerk) |
| 30 | DosFreeSpace    | BX = Laufwerk, CX = Puffer (4 Bytes) → freie Bytes |
| 31 | DosShutdown     | BX = 0 anhalten, 1 Neustart (kehrt nicht zurück) |
| 32 | DosSetSigHandler | BX = Weiche (0 = abmelden), CX = `SIG_BREAK` \| `SIG_SHUTDOWN` – in C: `DosSetSigHandler(fn, maske)` |
| 33 | DosSigReturn    | Handler fertig (macht die Weiche in `fapi.h`) |
| 34 | DosGetEnv       | BX = Name, CX = Puffer, DX = Länge → Länge des Werts |
| 35 | DosSetEnv       | BX = `NAME=WERT` (leerer Wert löscht) |
| 36 | DosEnvEntry     | BX = Nummer, CX = Puffer, DX = Länge → n-ter Eintrag |
| 37 | DosGetDateTime  | BX = Puffer (4 Bytes): Datum, Uhrzeit im FAT-Format |
| 38 | DosDup2         | BX = Handle (FFFFh = Konsole), CX = Standard-Handle 0–2 |
| 39 | DosDup          | BX = Handle → neues Handle auf dasselbe |
| 40 | DosPipe         | BX = Puffer (2 Worte) → Lese-, Schreib-Handle |
| 41 | VioWrtStrAtt    | wie VioWrtStr, DX = Farbattribut |
| 42 | DosQHandType    | BX = Handle → 0 Datei, 1 Pipe, 2 Konsole, 3 Laufwerk |
| 43 | DosOpenDrive    | BX = Laufwerk, CX = 0 lesen / 1 exklusiv (Sperre) → Handle; Sektoren mit DosRead/DosWrite |
| 44 | DosSeek         | BX = Handle, CX = Zeiger auf Position (4 Bytes) |
| 47 | DosSetFInfo     | BX = Pfad, CX = struct fapi_finfo: Attribute und/oder Datum/Uhrzeit setzen |
| 48 | DosSetDateTime  | BX = Datum, Uhrzeit (FAT-Format) → Echtzeituhr stellen |
| 49 | DosLabel        | BX = Laufwerk, CX = Ausgabe (Bezeichnung, Seriennummer), DX = neue Bezeichnung oder 0 |
| 46 | DosQChildRC     | → Rückgabewert des zuletzt beendeten Kindes (255 = Ausnahme oder Strg+C) |
| 45 | DosQFSInfo      | BX = Laufwerk, CX = Puffer: Dateisystem-Name, Sektoren, Sektorgröße, Flags; DX = 1: dazu Sektoren je Cluster und Clusterzahl (`fapi_fsinfo2`); BX \| `QFS_HIDDEN` (100h, 5.7) auch für Laufwerke, die JOIN als Verzeichnis eingehängt hat; BX \| `QFS_NOPROBE` (200h, 5.7) ohne nach der Diskette zu sehen |
| 50 | VioSetMode      | BX = 1 Vollbild (alle Zeilen ohne Titel- und Statusleiste), 0 normal → Zeilenzahl; der normale Inhalt wird gesichert und am Ende wiederhergestellt |
| 51 | VioSetCurPos    | BX = Zeile << 8 \| Spalte (Zeile FFh = Cursor aus) |
| 52 | KbdShift        | → Umschalttasten jetzt: 1 Umschalt, 2 Strg, 4 Alt, 8 AltGr |
| 53 | VioSetLines     | BX = Bildschirmzeilen der eigenen Sitzung: 25, 43, 50 (nur VGA), 0 = fragen → Zeilen; löscht den Bildschirm, nicht im Vollbild |
| 54 | VioGetRows      | → Zeilen, die das Programm beschreiben kann (normal Bildschirm − 2, Vollbild alle) |
| 55 | DosShutdownHold | nach SIG_SHUTDOWN: Herunterfahren aufhalten, weil das Programm den Benutzer fragt; Sitzung kommt nach vorn, der Kernel wartet bis zum Programmende (sonst 5 s) |
| 56 | MouOpen         | → Anzahl Maustasten (0 = keine Maus); Ereignisse für die eigene Sitzung an, Zeiger zunächst aus |
| 57 | MouReadEvent    | BX = Puffer (Tasten, Zeile, Spalte; mit MOU_XY zusätzlich x, y), CX = MOU_WAIT (1) warten \| MOU_XY (2) 8 statt 4 Byte → 0 Ereignis, 1 keins; Zeile/Spalte als Textzelle der Sitzung, Zeile FFh = Titel-/Statusleiste; x/y in Grafiksitzungen in Bildpunkten (12h 640×480, 13h 320×200), sonst Mickeys (8 je Spalte, 16 je Zeile) |
| 58 | MouShowPtr      | BX = 1 Mauszeiger zeigen (invertierte Zelle), 0 verbergen |
| 59 | DosClipPut      | BX = Selektor (0 = eigenes Datensegment), CX = Offset, DX = Länge → gespeichert (bis 16 KB); Zwischenablage für alle Sitzungen |
| 60 | DosClipGet      | BX = Selektor (0 = eigenes), CX = Offset, DX = Platz → Länge des Inhalts |
| 61 | VioGetBuf       | → Selektor auf den Bildschirmpuffer der eigenen Sitzung (logischer Puffer wie bei OS/2 1.x; Zelle = Zeichen \| Attribut << 8, Zeile r ab r·160) |
| 62 | VioShowBuf      | BX = erste, CX = letzte Zeile: fertige Zeilen zeigen (Schreiben in den Puffer allein zeigt nichts) |
| 63 | VioSetGfx       | BX = 13h: VGA-Grafik 320×200×256, 12h: 640×480×16 (vier Ebenen), 58h (`VIO_MODEX`): Mode X 320×240×256 unverkettet mit zwei Seiten, 0 = zurück auf Text (nur VGA) |
| 64 | VioGetPhysBuf   | → Selektor auf das Bild (64 KB, Punkt x,y bei y·320+x); beim Sitzungswechsel sichert der Kernel Bild und Palette und biegt den Selektor in den Puffer um – das Programm zeichnet weiter |
| 65 | VioSetPal       | BX = erster Eintrag, CX = Anzahl, DX = Puffer (je R, G, B, 0–63) |
| 67 | DosDiskInfo     | BX = Platte (0 = erste Festplatte), CX = Puffer: Sektoren, Sektorgröße, Treiber, Einheit, Zahl der Laufwerke darauf |
| 70 | DosFmtTrack     | BX = Handle aus DosOpenDrive (Diskette, mit Sperre), CX = struct fapi_fmttrack (Zylinder, Kopf, Format als Sektorzahl 720/1440/2400/2880/5760) → 0, FAPI_ERR_WP, FAPI_ERROR |
| 74 | DosComCtl       | BX = COM 0–3 oder 10h+LPT 0–2, CX = struct fapi_comcfg (Teiler, LCR, Wiederholen, Status), DX = 1 einstellen / 0 abfragen → 0, FAPI_ERROR, FAPI_ERR_INUSE (Port gehört einem Treiber) |
| 73 | DosSysInfo      | BX = struct fapi_sysinfo, CX = 1 ohne BIOS-Namen (schneller): Prozessor (286/386+), Koprozessor, VGA, BIOS-Datum/-Modell/-Name, Video-BIOS-Name, COM/LPT-Ports, Speicher, Kernelgröße, freigegebene IRQs, Treiber, Diskettentypen |
| 71 | DosSubst        | BX = Laufwerk, CX = Pfad oder 0 (aufheben) → 0, FAPI_ERROR, FAPI_ERR_INUSE |
| 72 | DosQSubst       | BX = Laufwerk, CX = Puffer (130 Byte) → "C:\DOS" oder FAPI_ERROR |
| 75 | DosJoin         | BX = Laufwerk, CX = leeres Verzeichnis (wird angelegt, wenn es fehlt) oder 0 (aufheben) → 0, FAPI_ERROR, FAPI_ERR_INUSE, FAPI_ERR_DENIED (nicht leer) |
| 76 | DosQJoin        | BX = Laufwerk, CX = Puffer → "C:\CDROM" oder FAPI_ERROR |
| 77 | DosCacheInfo    | BX = struct fapi_cacheinfo, CX = Größe (0 = alte Form ohne min/max) → Größe des Platten-Caches (KB), Frist für verzögertes Schreiben (s), Treffer/Fehltreffer, ungeschriebene Blöcke |
| 79 | Aud*            | Ton (FAPI_AUDIO), BX = Unterfunktion: AudOpen (CX = struct fapi_audfmt: Rate, Kanäle, Bits), AudWrite (CX = Puffer, DX = Länge, wartet auf Platz), AudDrain, AudClose, AudMixer (CX = Regler, DX = 0–100 oder FFFFh), AudInfo (Name der Karte), AudCaps, FmOpen/FmWrite (OPL-Register direkt)/FmClose, MidiOpen/MidiWrite (rohe MIDI-Bytes)/MidiClose, AUD_BLASTER (14, 5.5: Einstellungen der Karte als BLASTER-Text für die Kompatibilitätsbox). Zu hören ist das Programm der Vordergrund-Sitzung, sonst das zuletzt geöffnete; die anderen laufen stumm im Echtzeittempo weiter |
| 84 | DosProc         | Taskmanager (wie 6.0): BX = PROC_INFO (CX = Platz, DX = struct fapi_proc: Zustand, Sitzung, Aufrufer, Größe, Name, Befehlszeile) oder PROC_KILL (beenden wie Strg+C; nicht der Aufrufer, seine Aufrufer und die Shell der ersten Sitzung) BX = 3 (`PROC_INFO3`, 6.5/5.6, MEM /C): wie PROC_INFO2, dahinter `code_kb`, `data_kb`, `alloc_kb`, `nseg` und `shared` (mit wie vielen Tasks der Code geteilt ist) aus der LDT des Programms. BX = 4 (`PROC_MEMMAP`, 5.7, MEM /D): CX = Plätze in DX = `struct fapi_memblk[]` → Zahl der Blöcke unter 640 KB (Einheiten zu 256 Byte, Art, Besitzer, beweglich/abgebbar); BX = 5 (`PROC_MEMNAME`): CX = Art << 8 \| Nummer, DX = Name des Besitzers (32 Zeichen) |
| 85 | DosRBox         | 5.1-Kompatibilitätsbox: BX = RB_LOAD (CX = Selektor, DX = Länge eines .COM), RB_BOOT (CX = Größe eines Diskettenabbilds in KB), RB_IMG (CX = Puffer, DX = Länge: nächstes Stück des Abbilds), RB_RUN (CX = Registerpuffer oder 0, DX = 1 vorher setzen; Box im Real Mode laufen lassen → RB_SWITCH Alt+Esc, RB_EXIT Ende, Rückgabewert in AH, RB_CALL INT E0h mit gefülltem Puffer), RB_REGS (CX = struct fapi_rbregs, DX = 0 holen/1 setzen), RB_MEM (CX = struct fapi_rbmem: Speicher der Box lesen/schreiben), RB_FREE |
| 86 | DosGetCp / DosSetCp / DosCpList | BX = 0: aktive Codepage → AX; BX = FFFFh, CX = Platz: vorbereitete Codepage aus `CODEPAGE=` (0 = Ende); sonst BX = Codepage einschalten (437 immer, sonst nur vorbereitete; lädt den Zeichensatz, Dateinamen folgen) → 0 / FAPI_ERROR (5.2) |
| 87 | DosEject        | BX = Laufwerk (0 = A:): Medium auswerfen (CD, ZIP, MO; Treiberbefehl `DRV_EJECT` = START STOP UNIT mit LoEj) → FAPI_ERR_INUSE (Dateien offen), FAPI_ERR_DENIED (kein Wechseldatenträger oder Treiber kann es nicht) (5.2) |
| 88 | DosLoadDriver / DosUnloadDriver / DosDrvInfo | BX = 0 (`DRVL_LOAD`): CX = „voller Pfad [Argumente]“, DX = 1 (`DRVL_IFS`) für ein IFS-Modul → Treiberplatz; neue Blockgeräte bekommen die nächsten freien Buchstaben, CDs nach einem IFS-Modul; FAPI_ERR_EXIST (schon geladen), FAPI_ERR_FULL (kein Platz), FAPI_ERR_NOTREADY (kein Gerät gefunden), FAPI_ERROR (Datei fehlt/kein Treiber). BX = 1 (`DRVL_INFO`): CX = Platz → `struct fapi_drvinfo` bei DX (Name, Art, Geräte, Laufwerke als Bitmaske), Fehler hinter dem letzten Platz. BX = 2 (`DRVL_UNLOAD`): CX = Name (mit oder ohne Endung) → 0, FAPI_ERR_INUSE (Dateien offen, aktuelles Laufwerk eines Programms, SUBST/JOIN, Ton offen), FAPI_ERR_DENIED (Startlaufwerk), FAPI_ERR_NOTREADY (Treiber kennt `DRV_DEINIT` nicht), FAPI_ERROR (nicht geladen) | (5.. BX = 4 (`DRVL_RESCAN`, 5.7, `DosRescanDisk`): CX = Platte (0 = erste) → Partitionstabelle neu einlesen; unveränderte Partitionen behalten ihren Buchstaben, neue bekommen freie, weggefallene werden abgemeldet; FAPI_ERR_INUSE (ein wegfallendes Laufwerk wird benutzt, dann bleibt alles beim Alten) |
| 90 | DosKlog         | Kernelmeldungen (`DMESG`): BX = Puffer, CX = Länge, DX = Stelle ab der ältesten → kopierte Bytes; CX = 0 → Länge des Protokolls (bis 8 KB, `KLOG_SIZE`); CX = 0, DX = FFFFh → löschen | (5.4)
| 91 | DosNet          | Netzwerk (5.5/6.2, `TCPIP.SYS`): BX = `NET_*`, CX = Parameterblock, DX = dessen Größe; ohne Stapel FAPI_ERR_NONET (FFF7h). `NET_IFINFO` (1): `struct fapi_netif` mit vorgegebener Karte → Name, MAC, Verbindung, Adressen (immer 16 Byte, IPv4 als ::ffff:a.b.c.d, mit Präfixlänge und Herkunft), Gateways, DNS, DHCP-Server und Lease, Zähler, Rechnername; FAPI_ERROR hinter der letzten Karte. `NET_PING` (2): `struct fapi_ping` (Ziel, Größe, Frist in ms, Folgenummer, TTL) → Laufzeit, TTL, Absender, ICMP-Typ/-Code; FAPI_ERR_TIMEOUT (FFF6h). `NET_DHCP` (3): `struct fapi_netcmd` (Karte, 0 erneuern, 1 freigeben) `NET_RESOLVE` (4): `struct fapi_resolve` (Name → bis 4 Adressen, TTL; Zahlenadressen direkt; Familie 0 = A, mit globaler IPv6-Adresse erst AAAA, `AF_INET`/`AF_INET6` nur A bzw. AAAA) → 0, FAPI_ERROR (unbekannt), FAPI_ERR_TIMEOUT. `NET_FWCTL` (5): `struct fapi_fwctl` – `FW_GET` (Zustand, Zähler, Regel idx), `FW_SET`, `FW_ADD` (`struct fapi_fwrule`: Programm, Protokoll, Ports, Netz/Präfix oder FWR_LOCAL → Nummer), `FW_DEL`, `FW_CLEAR`, `FW_LOG`. `NET_SOCKLIST` (6): `struct fapi_sockinfo` für Platz idx (Art, TCP-Zustand, Adressen, Ports, Programm, Pufferfüllung) → 0, FAPI_ERROR dahinter. `NET_SELECT` (1Eh): `struct fapi_select` (Anzahl bis 8, Frist in ms – 0 nur nachsehen, FFFFh ohne Frist –, je Eintrag Handle und gewünscht SEL_READ/SEL_WRITE) → Zahl der bereiten Einträge (0 = Frist um), in `ready` SEL_READ/SEL_WRITE/SEL_ERR; lauschende Sockets sind lesebereit, wenn eine Verbindung zum Annehmen wartet. Sockets wie BSD, Handles wie Dateien: `NET_SOCKET` (10h, `struct fapi_socket`: Familie AF_INET/AF_INET6, Art SOCK_DGRAM oder SOCK_STREAM) → Handle; `NET_BIND`/`CONNECT`/`LISTEN`/`ACCEPT` (ACCEPT → neues Handle)/`SEND`/`RECV`/`SENDTO`/`RECVFROM`/`SHUTDOWN`/`GETNAME`/`GETPEER`/`SETOPT`/`GETOPT` (11h–1Dh) mit `struct fapi_sockio` (Handle, Puffer, Länge, Merker, Frist in ms, `struct fapi_sockaddr` mit Länge/Familie wie sockaddr_in6, Port in Netzbytefolge); FAPI_ERR_AGAIN (FFF5h) nicht blockierend, FAPI_ERR_RESET (FFF4h). | (5.5)
| 92 | DosRandom       | Entropie (nach 5.5, aus 6.3): BX = Puffer, CX = Länge (bis 34) → Pool des Kernels (16 Worte, gemischt aus PIT-Zähler und Takt bei Tastatur- und Geräte-Interrupts), dahinter die Zahl der Ereignisse; roh, vor Gebrauch hashen |
| 93 | DosUfs          | Dateisystem in Ring 3 (nach 5.5, aus 6.3, NET USE): BX = UFS_REG (CX = Laufwerk + `\\Rechner\Freigabe`), UFS_GET (CX = Auftrag, DX = Datenpuffer 16 KB, wartet), UFS_PUT (Antwort), UFS_DEL (CX = Laufwerk, Dienst beenden), UFS_INFO (CX = Laufwerk, DX = Ziel). Das Laufwerk meldet in DosQFSInfo `FSI_REMOTE` |
| 82 | DosNewSize      | BX = Handle (schreibend), CX = Zeiger auf neue Größe (4 Byte): kürzen oder mit Nullen verlängern; DosOpen mit CX = OPEN_RW öffnet zum Lesen und Schreiben |
| 80 | DosQTicks       | → Systemtakt (100 Hz), untere 16 Bit – Zeitmessung für Spieler und Spiele |
| 78 | VioSetAnsi      | BX = 1 an, 0 aus, 2 abfragen → bisheriger Zustand; ANSI-Folgen (ESC[…H/f/A–D/s/u/J/K/m) in der TTY-Ausgabe der eigenen Sitzung, wie OS/2 |
| 68 | DosOpenDisk     | BX = Platte, CX = DRV_OPEN_* → Handle auf die ganze Platte ab Sektor 0 (für FDISK); mit Sperre nur, wenn darauf nichts offen ist |
| 66 | VioSetPlane     | Modus 12h: BX = Ebene 0–3 (Farbbit) zum Schreiben und Lesen; Mode X: Ebene x & 3, Punkt bei Seite + y·80 + x/4 (Seite 0 bei 0, Seite 1 bei 19200); im Hintergrund zeigt der Selektor auf die Ebene im Puffer |
| 69 | VioSetPage      | Mode X: BX = sichtbare Seite 0/1; im Vordergrund wartet der Aufruf auf den Strahlrücklauf, danach kann das Programm in die andere Seite zeichnen |
| 100 | DosGetResource | Ressource eines NE-Moduls (5.6 aus 6.3, wie OS/2 1.x): BX = Modulkennung (0 = eigenes Programm, sonst von DosGetModHandle bzw. AX beim DLL-Start), CX = Typ, DX = Kennung (je als Zahl) -> neues Segment mit den Daten (DosFreeSeg gibt es frei), FFFFh = nicht da |
| 101 | DosGetModHandle | Kennung einer DLL des eigenen Programms (6.3): BX = Name ohne `.DLL` -> Kennung, 0 = nicht geladen |
| 102 | DosSegCtl | Segmente für einen Lader im Ring 3 (GUI): BX = 0 Datensegment CX wird Code (gleicher Selektor), 1 zurück zu Daten, 2 Größe ändern (CX = Segment, DX = Größe, Inhalt bleibt), 3 Handler für INT n aus dem Programm (CX:DX, Stapel: n, IP, CS, FLAGS); seit 16.12.2026 wie 6.6 auch 4 Handler für #NP (Laden bei Bedarf), 5 Code P = 0, 7 Alias, 8/9 Deskriptor lesen/setzen, 10 neue Selektoren, 11 Block über 64 KB, 12 Ausnahme-Handler, 13 Ersatz für Selektor 0040h; 6 (verwerfen) nicht |
| 103 | DosLoadModule/DosFreeModule/DosGetProcAddr/DosGetModName | DLLs zur Laufzeit (5.6 aus 6.5, wie OS/2 1.x, auch für FX-Programme): BX = 0 laden (CX = Name, ohne Pfad gesucht im aktuellen Verzeichnis, Verzeichnis des NE-Programms, `\DOS\SYSTEM`, `\DOS`; DX = Wort für die Kennung; Start-Routinen laufen vor der Rückkehr, Fehler dort -> FFFBh), 1 freigeben (CX = Kennung, gezählt), 2 Einsprung (CX = `struct fapi_procaddr`: Ordinalzahl oder Name -> Selektor:Offset), 3 Pfad (CX = Kennung, DX = Puffer) |
| 104 | DosCreateSem/DosOpenSem/DosCloseSem/DosSemSet/DosSemClear/DosSemWait/DosSemSetWait/DosSemRequest/DosMuxSemWait | Semaphoren (5.6 aus 6.5, wie OS/2 1.x): BX = 0 anlegen, 1 öffnen (DX = `\SEM\name`), 2 schließen, 3 setzen, 4 freigeben, 5 warten, 6 setzen + warten, 7 nehmen (Besitzer mit Zähler; 1 = Vorbesitzer endete ohne Freigabe), 8 auf eine von bis zu 16 warten; CX = `struct fapi_sem` (Kennung, Frist in ms) bzw. `struct fapi_muxsem`. RAM-Semaphore = Fernzeiger auf ein Doppelwort im eigenen Speicher, Systemsemaphore = Kennung aus Anlegen/Öffnen (32 im System). Frist abgelaufen FFF6h, Signal steht an FFF1h |
| 105 | DosAllocShrSeg/DosGetShrSeg/DosGiveSeg | gemeinsame Segmente (5.6 aus 6.5, wie OS/2 1.x): BX = 0 anlegen (CX = Größe, 0 = 64 KB; DX = `\SHAREMEM\name` oder 0 = ohne Namen), 1 holen (DX = Name), 2 einem anderen Task geben (CX = Selektor, DX = Task) -> Selektor (bei 2: der im anderen Task gilt). Jeder Task hat seinen eigenen Selektor, DosFreeSeg/Programmende gibt ihn ab, der letzte den Speicher; 32 im System |
| 108 | DosCreateQueue/DosOpenQueue/DosCloseQueue/DosWriteQueue/DosReadQueue/DosPeekQueue/DosPurgeQueue/DosQueryQueue | Warteschlangen (5.6 aus 6.5, wie OS/2 1.x): BX = 0 anlegen (DX = `\QUEUES\name`, `order` FIFO/LIFO/PRIORITY), 1 öffnen, 2 schließen (der Besitzer löscht sie), 3 schreiben (`request`, `len`, `data` als Fernzeiger, `prty` 0–15), 4 lesen (`elem` 0 = erster, sonst der von PEEK gezeigte; `ms` warten, 0 = nicht, FFFFFFFFh = ewig), 5 ansehen, 6 leeren, 7 Zahl der Einträge; CX = `struct fapi_queue`. Lesen und Leeren nur der Besitzer, höchstens 16 Schlangen zu 64 Einträgen |
| 109 | DosSetPrty/DosGetPrty | Prioritäten (5.6 aus 6.5, wie OS/2 1.x): BX = 0 setzen (CX = `struct fapi_prty`: Bereich Prozess/Prozessbaum/Thread, Klasse 1 Leerlauf, 2 normal, 3 zeitkritisch, 0 = bleibt, Stufe ± 31, Kennung FFFFh = eigener Thread), 1 abfragen -> Klasse << 8 \| Stufe. DOS-Boxen bleiben normal |
| 110 | DosTimerAsync/DosTimerStart/DosTimerStop | Zeitgeber (5.6 aus 6.5, wie OS/2 1.x): BX = 0 einmal, 1 regelmäßig, 2 anhalten; CX = `struct fapi_timer` (`ms`, `sem` = Systemsemaphore aus DosCreateSem, `ht` Kennung zurück). Bei Ablauf wird die Semaphore freigegeben; höchstens 16 Zeitgeber, sie enden mit dem Prozess |
| 111 | VioWin (5.7) (intern) | Textsitzung im Fenster der GUI: BX = 0 `VW_INFO` (DX = `struct fapi_viowin`: Zeilen, Cursor, Grafik, Fokus, Vollbild, Task, Titel), 1 `VW_GETBUF` -> Selektor auf den Textpuffer, 2 `VW_FOCUS` (CX = Sitzung \| 8000h: Tasten an die Sitzung, ohne: zurück), 3 `VW_FULL` Vollbild, 4 `VW_FONT` (4096 Byte 8x16-Zeichensatz der Codepage nach DX), 5 `VW_MOUSE` (Maus im Fenster: CX = Sitzung \| (Tasten \| Rasten des Rads << 3) << 8, DX = Zeile << 8 \| Spalte), 6 `VW_LINES` (5.8: DX = 43 oder 50 Zeilen, der Inhalt bleibt). Die Sitzung startet DosExecPgm mit `EXEC_WINDOW` (4, -> 8000h \| Sitzung); nur ihr Wirt darf sie bedienen |
| 106 | DosMakeNmPipe/DosConnectNmPipe/DosDisConnectNmPipe/DosPeekNmPipe/DosWaitNmPipe/DosTransactNmPipe/DosCallNmPipe | Named Pipes (5.6 aus 6.5, wie OS/2 1.x): BX = 0 Instanz anlegen (CX = `\PIPE\name`, DX = 1 Nachrichtenbetrieb) -> Handle, 1 auf einen Kunden warten (DX = Frist in ms, 0 = ewig), 2 Kunden abhängen, 3 nachsehen (DX = `struct fapi_nppeek`: Daten, Füllstand, Zustand), 4 warten, bis eine Instanz lauscht (DX = Zeiger auf Frist in ms), 5 Nachricht hin und Antwort zurück (DX = `struct fapi_nptrans`), 6 dasselbe mit Öffnen und Schließen (CX = Name, DX = `struct fapi_npcall`), 7 `DosQNmPipeState` (5.8, DX = `struct fapi_npstate`: Zustand abfragen, `NPM_NOWAIT` = diese Seite wartet nie). Der Kunde öffnet den Namen mit DosOpen; Lesen, Schreiben, Schließen wie bei Dateien. 8 Instanzen, 2 KB je Richtung |
| 107 | DosExitThread | Threads: auf 5.x nur 1 (Task beenden), 2 (eigene Nummer = Task) und 3 (Zustand); Anlegen meldet FAPI_ERROR – ein Thread je Task (5.6) |

Handles 0, 1, 2 sind Standardeingabe, -ausgabe und -fehler (Vorgabe:
Konsole), eigene Dateien beginnen bei 3. Gestartete Programme erben die
Standard-Handles; `DosCreate` mit CX = 1 hängt an (`>>`). `DosExecPgm` mit
CX = 2 startet in derselben Sitzung im Hintergrund (für Pipes). Pipes
puffern im Kernel 2 KB; der Schreiber wartet bei vollem, der Leser bei
leerem Puffer, ein Leser ohne Schreiber bekommt das Dateiende.

Signale wie bei OS/2: Ein Programm kann Strg+C (`SIG_BREAK`) und das
Herunterfahren (`SIG_SHUTDOWN`) abfangen. Der Kernel stellt sie beim
nächsten Rücksprung aus der FAPI zu; wartende Aufrufe wie `KbdCharIn`
kehren dafür vorzeitig zurück. `SHUTDOWN` gibt solchen Programmen bis zu
5 s zum Aufräumen und beendet dann alle Programme regulär. TASKA zeigt es.

Jedes Programm hat eine eigene Umgebung (1 KB) und erbt sie von dem
Programm, das es startet. Die Systemumgebung enthält `COMSPEC`, `PATH`
(`C:\DOS\COMMAND;C:\DOS;C:\` mit dem Startlaufwerk) und alles, was die `CONFIG.SYS` mit `SET` festlegt.

Fehler sind Werte ab FFF0h: FFFFh nicht gefunden/unzulässig, FFFEh
schreibgeschützt, FFFDh voll, FFFCh existiert schon, FFFBh Zugriff
verweigert (Attribut, Verzeichnis nicht leer), FFFAh in Benutzung (offene
Datei, aktuelles Verzeichnis eines Programms).

## Gerätetreiber

Dateisystem-Module (`IFS=`) sind gleich aufgebaut, melden bei der
Initialisierung ihre Medienklassen und werden danach mit `struct ifs_req`
aufgerufen (`include/ifsmod.h`); Blöcke lesen sie über DevHlp `DH_BLKREAD`.

Befehle: `DRV_INIT`, `DRV_READ`, `DRV_WRITE` (je ein Block über den
DMA-Puffer; meldet der Treiber beim INIT in `count` neben der
Höchstzahl je READ (Bits 0–5) das Bit `DRV_CNT_WMULTI` (40h, wie 6.6),
nimmt WRITE ebenso `count` Blöcke – IDE.SYS und AHA154X.SYS; die
Auslagerung schreibt dann einen 4-KB-Platz in einem Auftrag) und `DRV_FLUSH` (Schreib-Cache der Platten leeren: IDE
`FLUSH CACHE`, SCSI `SYNCHRONIZE CACHE`).

Treiber sind FX-Dateien mit gesetztem Treiber-Flag und laufen in Ring 0 mit
eigenem Code- und Datensegment. Der Kernel ruft ihre Strategieroutine mit
einer Anforderung (`struct drv_req`) auf, Treiber erreichen den Kernel über
DevHlp – angelehnt an die Treiber von OS/2 1.x. Schnittstelle:
`include/drv.h`. Die Hardware-Erkennung liest immer erst: Der Adaptec-Treiber
erkennt die Karte am Bitmuster der Register, bevor er etwas schreibt, und
übergeht so etwa den MPU-401 einer Sound Blaster auf Port 330h.

DevHlp-Funktionen: `DH_PUTS` (Text ins Startprotokoll), `DH_TICKS`
(Systemtakt), `DH_DELAY` (warten), `DH_BLKREAD` (Block eines anderen
Geräts lesen, für IFS-Module), `DH_BIOSDISK` (Plattentabelle des BIOS hinter
INT 41h/46h, vom Kernel beim Start im Real Mode gesichert), `DH_SETIRQ`/
`DH_UNSETIRQ` (IRQ belegen: der Kernel ruft die Routine des Treibers mit
dessen DS und schickt danach das EOI), `DH_PROCBLOCK`/`DH_PROCRUN` (Task
schläft im Treiber bis zum Ereignis oder zur Frist, andere Tasks laufen
weiter; die Interruptroutine weckt ihn).

Treiber mit Interrupt: Während ein Task in einem Treiber schläft, hält er
die Kernelsperre – Dateisystem, Sektor-Cache, DMA-Puffer und Laufwerke
gehören in der Zeit ihm. Andere Programme rechnen weiter und dürfen
Bildschirm, Tastatur, Umgebung, Konsole und Pipes benutzen; ein
Dateizugriff wartet, bis die Sperre frei ist. `IDE.SYS` benutzt IRQ 14/15
(Abschalten mit `DEVICE=IDE.SYS /NOIRQ`); bleibt der Interrupt aus, obwohl
das Gerät fertig ist, fragt der Kanal nach drei Fehltreffern wieder ab.
Ab einem 386 mit PCI-Bus (vor allem virtuelle Maschinen, 5.9) gibt es dazu
`AHCI.SYS` für SATA-Platten und -CDs, `MPTSCSI.SYS` für LSI Logic (SCSI/SAS), `E1000.SYS` und
`PCNET.SYS` für Netzkarten Intel PRO/1000 und AMD PCnet und `ES137X.SYS` für
Soundkarten Ensoniq AudioPCI (`docs/TREIBER.md` „Virtuelle Maschinen“).
`NCR5380.SYS` (in Arbeit) spricht SCSI-Karten mit NCR 5380/53C400 an,
zunächst den Trantor T130B (Ports 350h/340h/250h/240h, `/P:340` legt fest),
Byte für Byte per PIO.
`MOUSE.SYS` sucht eine PS/2-Maus (IRQ 12), dann eine serielle (Microsoft,
Logitech mit dritter Taste) an COM1/COM2, zuletzt die Busmaus (Microsoft InPort an 23Ch/238h, Logitech an 23Ch; IRQ wird gesucht, `/IRQ:n` legt ihn fest) (`/PS2`, `/COM1`, `/COM2`, `/BUS` legt fest) und meldet ihre Bewegungen
und seit 5.8 das Mausrad (PS/2 und seriell, `/NOWHEEL` schaltet es ab) dem Kernel; Programme lesen sie über MouOpen/MouReadEvent, der Zeiger ist
eine invertierte Textzelle (`\DEMO\MOUSETST.EXE` zeigt die Ereignisse).
In Sitzungen ohne eigenes Mausprogramm arbeitet die Maus wie gpm unter
Linux: linke Taste ziehen markiert Text, rechte oder mittlere Taste fügt
ihn ein, als wäre er getippt. Die Zwischenablage gilt für alle Sitzungen
und für EDIT (DosClipPut/DosClipGet).
`EMU387.SYS` rechnet auf Rechnern ohne 287 die Gleitkommabefehle von
Programmen und Win16-Programmen nach (x87-Emulator aus 6.6, `/F` auch mit
287 zum Prüfen; SETUP trägt ihn ohne 287 ein).
`SB16.SYS` spielt Ton über eine Sound Blaster (SB16: 8/16 Bit, mono/stereo
bis 44,1 kHz; SB/SB Pro: 8 Bit mono bis 22 kHz) per Auto-Init-DMA; sucht an
220h–280h, IRQ und DMA liest er beim SB16 aus dem Mixer (`/A:220 /I:5 /D:1
/H:5` legt fest), dazu die FM-Synthese (OPL2/AdLib oder OPL3 an 388h) und
MIDI über einen MPU-401 (330h, `/M:300` legt fest) – auch auf Karten ohne
Sound Blaster. `PLAY Datei` spielt WAV, VOC, MIDI (über den MPU-401, mit
`/FM` oder ohne MPU über eigene FM-Instrumente) und IMF (AdLib-Musik aus
Spielen, `/R:700`) – Beispiele in `\DEMO`: `SOUND.WAV`, `ODE.MID`,
`ODE.IMF` (Ode an die Freude) –, `MIXER [Regler Wert]`
stellt die Lautstärke (MASTER, WAVE, FM, CD, LINE, MIC) und merkt sie über
den Neustart (`\DOS\SYSTEM\MIXER.INI`, seit 5.9). Mehrere Programme
dürfen gleichzeitig Ton ausgeben: zu hören ist die Vordergrund-Sitzung
(Spiele), sonst das zuletzt gestartete (Musik im Hintergrund).
Wavetable der AWE32/AWE64 (EMU8000, 5.2 aus 6.0): `SB16.SYS` richtet ihn
ein, `AWELOAD [Datei.SBK|.SF2] [/U]` lädt eine SoundFont-Bank (Vorgabe
`\DOS\SYSTEM\SFBANK\SYNTHGM.SBK` von den Creative-Disketten, nicht dabei;
ein Name ohne Pfad wird auch in `SFBANK` gesucht) –
danach spielt MIDI auf dem EMU8000 (`SB16.SYS /MPU`: weiter an den
MPU-401 für einen externen Synthesizer).
`AHA154X.SYS` liest den IRQ aus der Konfiguration der Karte (Befehl 0Bh,
Anzeige beim Start) und schläft, bis die Karte die Eingangs-Mailbox
beschrieben hat; ebenfalls mit Rückfall und `/NOIRQ`. Beide Treiber melden
gescheiterte Versuche mit Status (IDE) bzw. Host-/Zielstatus (SCSI) in
Sitzung 1.

`IDE.SYS` und ältere Controller: Der WD1003 (MFM/RLL) hat die Register der
IDE-Platten, kennt aber kein IDENTIFY und bricht es ab. Dann nimmt der
Treiber die Geometrie aus der BIOS-Tabelle (nur primärer Kanal, Platte
80h/81h), stellt sie mit INITIALIZE DRIVE PARAMETERS (91h) ein und prüft
sie, indem er den ersten und den letzten Sektor der ersten Spur liest. Der
WD1007 (ESDI) liefert IDENTIFY mit der Rohgeometrie; das BIOS stellt oft
etwas weniger ein. Bei Platten ohne LBA und ohne gültige aktuelle Geometrie
(IDENTIFY-Wort 53) gilt deshalb die des BIOS, wenn sie in die Platte passt.

## Speicher

| linear           | Inhalt                          |
|------------------|---------------------------------|
| 08000h – 087FFh  | DMA-Puffer für Laufwerke (2 KB, ein CD-Block) |
| ab 10000h        | Kernel: Code (bis 64 KB), direkt dahinter Daten samt Stacks (bis 64 KB) |
| Kernelende – 9FFFFh | frei, Speicherverwaltung     |
| A0000h – FFFFFh  | Systembereich (Video, ROMs)     |
| ab 100000h       | frei, Speicherverwaltung        |

## Bauen

Benötigt NASM, mtools und Open Watcom 2.0 (`WATCOM` gesetzt, `wcc`/`wlink`
im PATH):

    ./build.sh      # -> build/dos5.img, dos5-2.img ff. (Setup-Disketten, 1,44 MB), build/atdos-hd.img und build/atdos-hd600.vhd

`CONFIG.SYS` auf der Diskette lädt beide Plattentreiber; was keine Hardware
findet, wird wieder entladen.

Im Stammverzeichnis liegen nur `ATDOS.SYS`, `CMD.EXE`, `CONFIG.SYS`,
`AUTOEXEC.CMD` (und auf der Diskette `ATSYS.COM`). Wie bei OS/2 (`\OS2`,
`\OS2\BOOT`, `\OS2\DLL`) getrennt:

- `\DOS` – Programme der Oberfläche und Windows-Verzeichnis (`WIN.INI`)
- `\DOS\COMMAND` – Textprogramme wie `LESS`, `GREP`, `XCOPY`, `CHKDSK`
  (seit 5.10, vorher in `\DOS`)
- `\DOS\SYSTEM` – was das System nachlädt: Treiber (`.SYS`), Dateisysteme
  (`.IFS`), Prüfprogramme für CHKDSK (`UFAT.EXE`), Tastaturbelegungen (`.KBL`)
- `\DEMO` – die Testprogramme `TASKA`–`TASKC`

Treiber in `DEVICE=`/`IFS=` ohne Pfad sucht der Kernel im Stamm, in
`\DOS\SYSTEM` und (ältere Installationen) in `\DOS`; `KEYB` sucht die
`.KBL` genauso, CHKDSK sein `U*.EXE` zuerst fest in `\DOS\SYSTEM`.

Das Image ist eine normale FAT12-Diskette und lässt sich unter MS-DOS, mit
mtools oder unter jedem anderen System lesen. `ATDOS.SYS` ist versteckt
(`DIR /A` zeigt sie) und muss die erste Datei bleiben; beim Austauschen
also nicht einfach überschreiben, sondern das Image neu bauen.

In 86Box als Diskette A: einlegen, beliebige 286-Maschine mit VGA.

## Start von Festplatte

Der Bootsektor der Partition (`boot/hdboot.asm`) sucht `ATDOS.SYS` im
Stammverzeichnis und folgt der FAT-Kette – die Datei darf also zerstückelt
liegen. Gelesen wird per BIOS mit CHS; liegt ein Sektor hinter Zylinder
1023, nehmen MBR, Bootsektor und das Vorladen des Kernels INT 13h/42h
(LBA), sofern das BIOS es kann – alte BIOS wie das des SCAT bleiben beim
CHS-Weg. Starten lässt sich auch ein logisches Laufwerk: ist im MBR die
erweiterte Partition aktiv, folgt der AT-DOS-MBR der EBR-Kette zum ersten
Glied mit 80h (wie DR-DOS 7); FDISK aktiviert logische Laufwerke per
Buchstabe, SYS setzt den Partitionsanfang im Bootsektor absolut.

Die Plattentreiber stehen in `CONFIG.SYS` auf eben der Platte, die sie erst
lesbar machen. Wie bei OS/2 liest der Kernel deshalb noch im Real Mode über
das BIOS `CONFIG.SYS` und alle `DEVICE=`-Dateien vor (höchstens 30 KB, aus dem
Stammverzeichnis, `\DOS\SYSTEM` oder `\DOS`). Danach erkennt er die Startpartition an Startsektor
und Seriennummer; sie wird immer `C:` (die übrigen Laufwerke rücken in ihrer Reihenfolge nach) und das erste Laufwerk der Programme. `A:` wird dann
erst beim ersten Zugriff eingehängt.

Zwei Wege auf die Platte:

- **Fertige Platte:** `build/atdos-hd.img` (im Release als
  `atdos-hd.zip`), 63 MB, Geometrie 130 Zylinder / 16 Köpfe / 63 Sektoren.
  In 86Box als IDE-Platte einhängen und im BIOS-Setup als Typ „User“ mit
  dieser Geometrie eintragen.
- **Fertige Platte mit 600 MB als VHD:** `build/atdos-hd600.vhd` (ab 5.7,
  im Release als `atdos-vhd.zip`), derselbe Inhalt, FAT16 mit
  16-KB-Clustern, Geometrie 1219 / 16 / 63. Dynamische VHD: die Datei ist
  nur so groß wie die belegten Blöcke (rund 10 MB) und wächst beim
  Schreiben. Für 86Box (IDE, Geometrie steht in der Datei; im BIOS-Setup
  dieselben Werte eintragen, beim MR BIOS reicht `?` im Feld „Type“) und QEMU
  (`-drive file=atdos-hd600.vhd,format=vpc`). Gebaut mit `tools/mkvhd.py`.
- **Vorhandene FAT16-Partition:** Unter MS-DOS von der AT-DOS-Diskette
  `ATSYS D:` aufrufen. Es kopiert alle Dateien der Diskette (auch die
  versteckte `ATDOS.SYS`) ins Stammverzeichnis, dazu `\DOS`, `\DOS\SYSTEM` und `\DEMO`, und ersetzt
  den Code im Bootsektor; der BPB bleibt. Laufwerke mit `IO.SYS`, `MSDOS.SYS` oder
  `IBMBIO.COM` lehnt es ab. Danach muss die Partition aktiv sein (FDISK) und
  die Platte die erste Festplatte des BIOS.

Achtung: `ATSYS` überschreibt eine vorhandene `CONFIG.SYS` im Stammverzeichnis.

## Lizenz

GPL-2.0-or-later (GNU General Public License, Version 2 oder neuer), wie
der FreeDOS-Kernel – siehe [LICENSE](LICENSE). Jede Quelldatei trägt eine
`SPDX-License-Identifier`-Zeile.

Wer Programme für AT-DOS schreibt, darf deren Lizenz frei wählen: Header,
Startcode und Bibliotheken für Programme tragen die Ausnahme
[eCos-exception-2.0](LICENSES/eCos-exception-2.0.txt). Für Treiber gilt
sie nicht, die bleiben GPL.
