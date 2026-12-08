# BIOS und DOS in der Box – Bestandsliste und Vergleichstest

Stand 18.11.2026. Anlass: Lotus Works 3.0 und Word 5.5 scheiterten an
Stellen, an denen die Box anders antwortete als echtes DOS/BIOS. Diese
Liste hält fest, was die Box selbst beantwortet, was ans echte BIOS geht
und wo sie bewusst anders ist – damit Programme der Zeit nicht wieder
über dieselben Dinge stolpern.

## Vergleichstest BIOSCMP

`tools/bioscmp.asm` -> `\DEMO\BIOSCMP.COM` (nur auf der Platte), 8086-Code:
ruft rund 180 BIOS- und DOS-Dienste so auf, wie Programme der Zeit es
tun, und schreibt Register, Flags und Puffer zeilenweise in eine Datei
(`BIOSCMP Ausgabe [Laufwerk:]`; auf dem Laufwerk wird `\BCT` angelegt
und wieder entfernt). Werte, die sich auch zwischen zwei echten Rechnern
unterscheiden (Uhrzeit, Segmente, Speichergröße), gibt es nicht aus.

`tools/bioscmp.sh [Verzeichnis] [rbox]` lässt es in QEMU zweimal laufen:
unter FreeDOS direkt (Bezug: echtes BIOS, FreeDOS auf eigener FAT16) und
in der Box (6.x: DOS-Box über `command /c`; 5.x mit `rbox`: Kompatibili-
tätsbox, eingetippt über den QEMU-Monitor), danach `diff`. In 86Box von
Hand: Platte mit einem MBR, der den Startsektor der Diskette lädt
(BIOS startet sonst von C:), FreeDOS-Diskette mit `a:\bioscmp c:\ref.txt
c:` in AUTOEXEC.BAT; danach normal starten, in der Box dasselbe.

Unter echtem MS-DOS 6.22 lässt sich BIOSCMP genauso starten – das wäre
der dritte Bezug (FreeDOS selbst weicht an Stellen von MS-DOS ab).

Geprüft (18.11.2026): QEMU (SeaBIOS) 6.x und 5.x, 86Box 386DX/40
(AMI-BIOS, Cirrus GD5434) 6.x, 86Box SCAT 286 (5.x, Kompatibilitätsbox im
echten Real Mode).

## Bezug MS-DOS 6.22 (vom Nutzer, 18.11.2026)

`docs/bioscmp/msdos622.txt` (ohne SHARE) und `msdos622-share.txt` (mit
SHARE), MS-DOS 6.22 ohne EMM386 in 86Box (P3B-F), Testlaufwerk C: FAT16.
Für einen Vergleich mit der Box nur den DOS-Teil ab Zeile 67 nehmen
(BIOS und Maschine sind andere). Was MS-DOS anders macht als FreeDOS
(und damit als die Box):

| Fall | MS-DOS 6.22 | FreeDOS/Box | Folge |
|---|---|---|---|
| Freigabekonflikt beim Öffnen (SHARE) | 05h | Box gab 20h | **übernommen**: 05h |
| FCB-Suche 11h mit normalem FCB | findet keine versteckten Dateien | FreeDOS fand sie (fcbfns.c: `wAttr = D_ALL`) | **behoben** im FreeDOS-Kern der Boxen (`freedos/patches/fcb-search.patch`) |
| 59h nach „Pfad fehlt“ | Klasse 08h, Aktion 03h, Ort 02h | 0/0/0 | FreeDOS, unkritisch |
| 5Ah Zwischendatei | 9 Zeichen Name | 8 | unkritisch |
| 3300h BREAK | aus | an (Box-CONFIG) | Einstellung |
| 4408h/4409h/440Dh/6900h/440Ah | lokales Laufwerk | Box war Netzlaufwerk | **übernommen**: lokal |
| 2F 1400h NLSFUNC | nicht geladen | FreeDOS eingebaut | unkritisch |

Mit SHARE stimmt die Box sonst überein: Größe über zwei Handles, Sperren
(0/21h), INT 2Fh 1000h = FFh. Bei MS-DOS ruft ein Konflikt im Kompati-
bilitätsmodus INT 24h auf („Unzulässige SHARE-Operation …“) – die Box
nicht.

## Gefunden und behoben

Redirector (6.x `kernel/redir.c`, 5.x `apps/rbox_redir.c`):

| Fall | vorher | jetzt (wie DOS) |
|---|---|---|
| Datum/Uhrzeit per 5701h, dann Schließen | ging verloren (Datum des Schließens) | bleibt (SFT-Merker 4000h -> beim Schließen eingetragen) |
| Anlegen mit Attribut (3Ch/5Bh/6Ch, CX) | Attribut fiel weg | bleibt (versteckt/System/R) |
| 5Bh auf vorhandene Datei | überschrieb sie | Fehler 50h |
| Öffnen/Löschen/Attribut, Verzeichnis fehlt | 02h | 03h |
| FINDFIRST, Verzeichnis fehlt | 12h | 03h |
| MKDIR auf Vorhandenes, RENAME auf Vorhandenes | 50h | 05h |
| RMDIR des aktuellen Verzeichnisses | 05h/20h | 10h (CDS über SDA+282h) |

Dazu schon vorher an diesem Tag: Suchzustand im DTA (verschachtelte
Suchen), FINDFIRST ohne Treffer 12h, Namen als 8+3-Felder, Clusterzahl
bei 36h – siehe CLAUDE.md (Lotus Works, Word 5.5).

BIOS der DOS-Box (6.x `kernel/v86.c`):

| Dienst | vorher | jetzt |
|---|---|---|
| INT 1Eh (Diskettenparameter) | zeigte auf Stummel-Code | F000:0800 |
| Tabelle bei F000:0800 | ein Byte verschoben (Sektorgröße fehlte) | AF 02 25 02 12 1B FF 6C F6 0F 08 |
| INT 1Dh/1Fh/43h | Stummel | Zeiger des echten BIOS |
| INT 10h 1007h/1008h/1015h/1017h/101Ah | fehlten | Textpalette, Attribut-, Randregister |
| INT 10h 1Ch (Zustand sichern) | fehlte | BIOS-Daten (128 Byte) |
| INT 10h 12h BL=10h | CL fehlte | CL = 9 (Schalter) |
| INT 10h 1Bh, statische Tabelle | Byte 8/9 vertauscht | wie die echten Video-BIOSe (02 08) |
| INT 13h 01h | Fehler | letzter Status (BDA 441h) |
| INT 14h Status | fehlte (Register unverändert) | „Sendepuffer leer“, Senden läuft ab |
| INT 17h | Ausdrucke gingen verloren | Zeichen über das LPT-Gerät des Kernels (`lpt_out`), Status 90h |
| INT 15h C0h | fehlte | Tabelle F000:0890 (AT, Modell FCh) |
| INT 15h 90h/91h | CF = 1 | CF = 0 |
| INT 15h 2400h–2403h | fehlten | A20 wie über XMS |
| INT 16h 09h/0Ah/0306h | fehlten | Fähigkeiten 30h, MF2-Kennung, Rate |

## CheckIt Pro 1.11 in der Box (19.11.2026)

Diagnoseprogramm von 1993 (vom Nutzer, nur zum Testen, nicht im
Repository), prüft die Hardware über Ports, CMOS und Privilegbefehle –
gut, um die Nachbildung auszureizen. Bezug: FreeDOS direkt auf derselben
Maschine (QEMU, 86Box 386DX/40). Behoben:

| Fund | vorher | jetzt |
|---|---|---|
| Diskette ohne 55AAh im Bootsektor (Kopierprogramm „DUPLICAT“) | Laufwerk leer (fat.c verlangte 55AAh) | wie MS-DOS: Sprungbefehl EBh/E9h genügt (beide Linien) |
| `MOV EAX,CR0` in V86 (Prozessorerkennung) | #GP, Box abgebrochen | MOV r32,CR0/CR2/CR3/DRn liefert wie EMM386 Werte (CR0 80000011h), Schreiben wirkt nicht |
| INVD/WBINVD/CLTS (Cache-Test) | #GP | ohne Wirkung |
| Schreiben auf F000:0000 (RAM-Probe im oberen Speicher) | #PF, Box abgebrochen | verpufft wie beim ROM (`rom_skip`: Befehl decodiert und übersprungen; Stummelseite bleibt heil) |
| Parallelport-Register 378h–37Ah | FFh („0P“) | Datenlatch, Status DFh, Steuerregister; Strobe druckt über LPTn des Kernels |
| COM-Register (8250) | FFh („1 Baud“) | Teiler/LCR/MCR/IER/SCR behalten den Wert, Loopback, Senden über COMn; INT 14h 01h sendet |
| CMOS schreiben (Weckregister 01h/03h/05h, Status B, ab 0Eh) | verworfen („Clock: None“, „DIP Switches“, „XT“) | Kopie je Box, Uhr läuft weiter |
| INT 1Ah 06h/07h (Weckzeit) | fehlte („Alarm Function FAILED“) | Weckzeit je Box, INT 4Ah zur Zeit |
| zweiter PIC (A0h/A1h) | FFh („IRQ controller #2 failed“) | Maske A1h (Anfang FFh), ICW-Folgen an 20h/A0h verstellen keine Masken, OCW3 0Bh: 20h liefert den virtuellen ISR (DOS/4GW trennt so IRQ und Ausnahme – ohne fehlten die DOOM-Effekte) |
| 0417h/0418h bei jeder Zustellung neu geschrieben | Speichertest: „Bad Bits“ dort | nur noch bei Änderung des Tastaturzustands |
| geparkte Box zählt ihren Takt nicht | DOS-Zeit 17 s hinter der Uhr | nach langer Pause 46Ch aus der Echtzeituhr neu |

Zweiter Durchgang (19.11.2026, Nachfrage des Nutzers: auch die Menüs
Memory, DOS, Windows, Performance; dazu sein MS-DOS-6.22-Startabbild als
Bezug auf derselben 86Box-386 – als 1,2-MB-Kopie, weil das CMOS der VM
A: als 5¼" führt und IO.SYS sonst hängt):

| Fund | MS-DOS 6.22 | Box vorher | jetzt |
|---|---|---|---|
| COMSPEC (DOS Details, Umgebung) | A:\COMMAND.COM | fehlte (BOXSHELL startet Programme direkt) | X:\DOS\MDOS\COMMAND.COM |
| INT 15h C0h, ID-Bytes | FC, 01 (IBM AT 339) | FC, 00 (feste Tabelle) | Modell/Untermodell/Revision aus der Tabelle des BIOS (F000:E6F5), ohne EBDA- und 4Fh-Merkmal |
| LPT bidirektional | Yes | No | Steuerbit 5 = Eingabe: Daten lesen FFh |
| COM nach dem Start | 2400 Baud | 9600 | 2400, 8N1 |
| Ctrl-Break | Off | On | BREAK=OFF in der CONFIG.SYS der Box |
| MSCDEX 1501h | – | Nullzeiger als Treiberkopf | Kopf „MSCD001“ (C800h) bei F000:0AE0 |

Dritter Durchgang (19.11.2026): zweite Diskette des Nutzers mit ASPI4DOS/
ASPICD/MSCDEX (CONFIG.SYS: `DEVICE=A:\ASPI4DOS.SYS /P334` – der Adaptec
der VM liegt auf 334h –, `DEVICE=A:\ASPICD.SYS /D:ASPICD0`; AUTOEXEC.BAT:
`MSCDEX /D:ASPICD0 /L:E`; COMMAND.COM der Diskette war nicht 6.22, auf der
Kopie ersetzt), im CMOS der VM A: auf 1,44 MB und das Koprozessor-Bit
gesetzt. Prüfprogramm (CDS, IOCTL, 1500h/150Bh/1501h, 36h) unter MS-DOS
und in der Box:

| | MSCDEX 2.23 | Box vorher | jetzt |
|---|---|---|---|
| CDS-Pfad / Flags / Offset | `\\E.\A.` / C080h / 7 | `E:\` / C000h / 2 | wie MSCDEX (BOXSHELL `cds_sync` fragt den Kernel per 150Bh) |
| 4408h / 4409h | Fehler 1 / 1000h | gleich | gleich |
| 1501h | Kopf „ASPICD0“, Laufwerk 05, 1 Einheit | Nullzeiger | Kopf „MSCD001“, Laufwerk, Einheiten |
| 36h (frei) | 0 | Platz der Platte (Laufwerk falsch gelesen) | 0, Größe aus dem PVD |

Die CheckIt-Laufwerksliste zeigt das CD auch unter MS-DOS als „Network“
– der vermeintliche Fehler ist das Originalverhalten. Redirector: Namen
`\\X.\A.\…` werden in `get_fn` zu `X:\…`, 0Ch nimmt den Laufwerksbuch-
staben aus Stelle 2 des CDS-Pfads. Koprozessor: auch mit gesetztem CMOS-
Bit FAILED unter MS-DOS (das AMI-BIOS findet den 387 von 86Box selbst
nicht) – 86Box. Geprüft in QEMU und 86Box 386DX/40 (CD am Adaptec: CD
wechseln, Programm starten, TYPE, COPY, DIR), BIOSCMP unverändert.

Unverändert und gleich wie unter MS-DOS: Koprozessor FAILED in 86Box
(also 86Box), Uhrabstand ~2 s, doppelte Listeneinträge nach Bild↓ (Eigenheit
von CheckIt). Das CD-ROM als „Network“ ist wie unter MS-DOS (siehe dritter
Durchgang). NumLock (vorher in der Box immer aus) behoben: der Kernel
übernimmt den Startzustand des BIOS (0040:0017 Bit 5), die Num-Taste schaltet,
die Box sieht NumLock/Feststelltaste in 0417h. Performance: CPU-Benchmark in
86Box 11.467 Einheiten (32,5 × XT); in QEMU läuft er nie durch (FreeDOS
direkt hängt dort, die Box beendet SYSINFO) – QEMU-Eigenheit. Platten-
Benchmark: „nicht vorhanden“ (keine BIOS-Platten), Video läuft.

Ergebnis danach: SYSINFO (alle Seiten), Systemplatine (CPU, PIC, Uhr,
Weckzeit, DMA), serieller und Parallelport, Drucker (Ausgabe kommt an),
Speicher (konventionell, EMS, Video), Video bestehen in QEMU und 86Box.
Erwartet/übersprungen: „Protected Mode“ (in V86 nicht möglich),
erweiterter Speicher (gehört XMS, wie unter HIMEM), Festplatte (keine
BIOS-Platten in der Box), Diskette 0 = 360-KB-Startabbild. Nicht der Box
zuzurechnen: „Interrupt Bug“ nur in QEMU (TCG lässt nach `POP SS` mit TF
den Einzelschritt sofort zu; in 86Box bestanden), „Numerical Processor
FAILED“ nur in 86Box (387-Nachbildung; der Test hängt dort unter FreeDOS
direkt sogar), FreeDOS direkt bricht ohne `STACKS=` mit „Stack overflow“
ab – die Box nicht (Stapel des Monitors).

## MS-DOS als DOS der Box (19.11.2026)

Wunsch des Nutzers (wie „OS/2 für Windows“): die eigene MS-DOS-Kopie statt
FreeDOS in der Box. `MKDOSIMG` (apps/task_mkdosimg.c) baut das Startabbild,
`DOS_IMAGE=` in DOSBOX.INI wählt es. Quelle ist ein Laufwerk (Diskette
oder Festplatte mit installiertem DOS, auch über LOOP); der Startsektor
ist ein eigener (`boot/mdosboot.asm`, Ladeprotokoll von DOS 4.0–6.22 wie
MSBOOT.ASM/MSLOAD.ASM von MS-DOS 4.0: 3 Sektoren IO.SYS nach 0070:0000,
CH Media, DL Laufwerk, AX:BX erster Datensektor, DS:SI INT-1Eh-Tabelle).
COMSPEC zeigt auf `\DOS\MDOS\NAME\COMMAND.COM` – A: ist nach dem Start
das Diskettenlaufwerk von AT-DOS, nicht das Abbild (mit einer MS-DOS-
Diskette im Laufwerk fiel das zuerst nicht auf). PC DOS (BH = 00h bei
INT 21h 30h, IBMBIO.COM/IBMDOS.COM) gilt wie MS-DOS, ungeprüft (kernel.c `ini_noframe` liest es mit,
`load_mdos`; eine geparkte Box wird nur wiederverwendet, wenn sie dasselbe
Abbild hat – `box_same`). BOXSHELL fragt das DOS (INT 21h 30h, BH = FDh
FreeDOS) und meldet es mit der SDA (INT E0h 11h, BL); INT E0h 22h liefert
den Namen des Abbilds (Unterverzeichnis der Werkzeuge im PATH).
Abweichungen von FreeDOS, die der Redirector (redir.c, `ms_dos[t]`) jetzt
beachtet – gefunden mit MS-DOS 6.22 des Nutzers (Disketten und ein
vollständiges C:\DOS; nur zum Testen, nicht im Repository):

- 1105h (CHDIR) und andere bekommen Pfade mit `\` am Ende (XCOPY: „Pfad
  nicht gefunden“) – `get_fn` schneidet ihn ab.
- REN mit Platzhaltern geht an den Redirector (FreeDOS löst sie selbst
  auf) – `ren_wild` nach den Regeln von MS-DOS.
- FCB-Dateien: DOS setzt sf_mode Bit 15 vor dem Öffnen (bleibt stehen),
  prüft danach sf_PID (SFT+31h), das es für Netzdateien nicht selbst
  einträgt.
- 6Ch: der Aktionscode gehört in CX des Aufrufers (MS-DOS liest ihn vom
  Stapel: user_SP SDA+264h, user_SS SDA+266h, CX bei +4).
- Die Shell (SHELL=BOXSHELL) bekommt unter MS-DOS keine Umgebung (PSP:2Ch
  = 0); BOXSHELL baut sie selbst und setzt COMSPEC/PATH.
- XMS: CMOS 30h/31h, XMS 08h und die 4309h-Tabelle melden während eines
  Programms dieselbe Größe (Merker `xms_snap` beim ersten CMOS-Lesen), auch
  wenn der Platten-Cache derweil Speicher abgibt.

Versionen (19.11.2026, deutsche Startdisketten des Nutzers, nur zum
Testen): `tools/doscmp.sh` vergleicht BIOSCMP unter dem DOS direkt mit
der Box (Abbild per MKDOSIMG unter AT-DOS aus derselben Diskette). MS-DOS
5.0, 6.0, 6.20, 6.22 und PC DOS 5.0, 6.3, 2000 (meldet sich als 7.00
Revision 1; das PC DOS 7.0 von 1995 ist ungeprüft): DOS-Teil gleich, übrig nur
die bekannten Abweichungen (Box-BIOS, XMS/EMS/SHARE/Maus der Box, Bezugs-
platte ohne SHARE). PC DOS ab 6.30 meldet bei 4409h Bit 14 (48C2h statt
08C2h) – BOXSHELL tut das bei OEM 00h ab 6.30 auch (`a4409`). PC DOS
6.3/2000 meldeten bei 6Ch „angelegt“ (CX = 2) als „geöffnet“ (1): MS-DOS
löscht nach dem Aufruf 112Eh den Merker EXTOPEN_ON (SDA+2D6h, Ablauf
nachgelesen in OPEN.ASM/FILE.ASM von MS-DOS 4.0), PC DOS nicht – dann
trägt es selbst `action_opened` in CX ein. Der Redirector löscht ihn jetzt
selbst (`ext_act`); SDA vor dem Aufruf bei beiden gleich (dump über Port
E9h). In QEMU geprüft: PC DOS 6.3 und 2000 melden 1/2/3 richtig, MS-DOS
5.0/6.22 und PC DOS 5.0 unverändert.

Erledigt (21.11.2026): MEM von MS-DOS zeigte bei „Erweiterung (XMS)“ eine
Gesamtgröße unter der freien („Verwendet“ negativ), je größer der obere
Speicher, desto deutlicher (86Box DX4-100 mit 92 K UMB: 2.020 K gesamt,
2.048 K frei; in QEMU ohne EMS-Rahmen, 68 K UMB, nachgestellt). MEM nimmt
die Gesamtgröße nicht aus dem CMOS, sondern rechnet 1 MB + Summe der
HIMEM-Tabelle (4309h) − konventionell − oberer Speicher − reserviert:
wie bei EMM386 nimmt es an, die UMBs kämen aus dem erweiterten Speicher.
`xms_table` (v86.c) trägt den oberen Speicher der Box (UMB-Seiten ohne
EMS-Rahmen) deshalb als gesperrten, belegten Block ein, wie ihn EMM386
unter HIMEM hält. Danach: XMS gesamt = frei + 64 K (die HMA, wie unter
echtem MS-DOS), „Insg. Speicher“ unverändert, die UMBs gehen bei
„Reserviert“ ab. FreeDOS-MEM zeigt dasselbe. Geprüft: QEMU mit und ohne
EMS-Rahmen, 86Box DX4-100; BIOSCMP unverändert.

## Bestand: BIOS der DOS-Box (6.x)

Im Textmodus beantwortet die Box die Video-Aufrufe selbst; schaltet ein
Programm auf Grafik (oder VESA), geht jedes INT 10h ans echte Video-BIOS
(Rohbetrieb, siehe CLAUDE.md „Virtuelle VGA“).

| INT | nachgebildet | Bemerkung |
|---|---|---|
| 08h/1Ch | Takt, 46Ch, virtueller PIT | schneller Takt für Spiele |
| 09h | Tastatur, Puffer 41Eh, Port 60h | INT 15h/4Fh ruft der Stummel nicht |
| 10h | 00–03, 05–0A, 0E, 0F, 1003, 1007, 1008, 1015, 1017, 101A, 11 (30), 12 (10), 13, 1A, 1B, 1C; 4Fxx über das Video-BIOS | 04 (Lichtgriffel), 0B, 0C/0D (Punkte, nur Grafik), 1010/1012 im Text ohne Wirkung |
| 11h, 12h | aus dem BDA | ein Diskettenlaufwerk, 640 KB bzw. RMSIZE |
| 13h | Laufwerk 0 = Startabbild (nur lesen) | keine Festplatten, B: fehlt |
| 14h | Status „Sendepuffer leer“, 01h sendet über COMn | kein Empfang (Maus über INT 33h) |
| 15h | 4Fh, 86h, 88h (0), 90h/91h, 2400h–2403h, C0h | C1h (keine EBDA), C2xx (PS/2-Maus), E801h, E820h, 53xx (APM): Fehler wie ein BIOS ohne |
| 16h | 00–02, 05, 09, 0A, 10–12, 0306h | 03 (Rate setzen) ohne Wirkung |
| 17h | 00–02: Zeichen über LPTn des Kernels, Status 90h bzw. 30h ohne Port | Handle bleibt bis zum Ende der Box offen |
| 18h/19h | Box beenden | |
| 1Ah | 00–04, 06/07 (Weckzeit, INT 4Ah), B1xx (PCI lesend) | 05 (Datum setzen) ohne Wirkung |
| 1Eh | Diskettenparameter F000:0800 | |
| 33h | Maus (Kernel) | |
| 67h | EMS 4.0 (Kernel) | |
| 70h–77h | über die Stummel | |

Bewusste Abweichungen vom echten BIOS (im Vergleich erwartet): keine
Festplatten (75h = 0, INT 13h 80h Fehler), A: ist das 360-KB-Startabbild,
INT 15h 88h = 0 (XMS statt erweitertem Speicher wie unter HIMEM), Maus,
EMS und XMS sind da, INT 2Fh 1100h meldet den Redirector.

Kompatibilitätsbox (5.x): echtes BIOS im Real Mode. Eigen sind nur
INT 13h (Startabbild), INT 15h (88h/87h/89h/E801h/E820h abgelehnt, 4Fh
für Alt+Esc und die Tastaturbelegung von RBSHELL – ein direkter Aufruf
mit einem Tastencode legt wie KEYB das Zeichen in den Puffer) und INT 8.

## Bestand: Redirector (INT 2Fh 11xxh)

| Unterfunktion | 6.x/5.x |
|---|---|
| 01 RMDIR, 03 MKDIR, 05 CHDIR | ja |
| 06 CLOSE (mit Datum/Attribut), 07 COMMIT | ja |
| 08 READ, 09 WRITE (0 Byte = Größe setzen) | ja |
| 0A LOCK/UNLOCK (BL), SHARE | ja, je Datei der Box |
| 0C freier Platz (echte Clusterzahl) | ja |
| 0E/0F Attribut setzen/holen | ja |
| 11 RENAME, 13 DELETE (Platzhalter) | ja |
| 16 OPEN, 17 CREATE (auch 5Bh), 2E erweitert (6Ch) | ja |
| 1B/1C FINDFIRST/NEXT (Zustand im DTA) | ja |
| 21 SEEK vom Ende | ja |
| 1D/22 Prozessende | „erledigt“ |
| 23/25/2D (Qualify, Spool, Extended Attributes) | nicht – DOS macht es selbst |

## Offene Punkte – Entscheidung des Nutzers

1. ~~Dieselbe Datei zweimal zum Schreiben öffnen~~ – erledigt mit SHARE
   im Redirector (18.11.2026, Wunsch des Nutzers „SHARE als Stub“): öffnet
   die Box eine Datei noch einmal, teilen sich beide SFTs den Handle von
   AT-DOS (Stelle je SFT, Größe nur einmal – DOS ohne SHARE meldet dort die
   alte Größe, BIOSCMP „SHARE Größe“: Bezug 200, Box 250). Freigabemodi
   (Bits 4–6) gegen die anderen Öffnungen der Box -> 05h (wie MS-DOS), Bereichssperren
   110Ah je Datei (Überschneidung/nicht gesperrt 21h, Tabelle voll 24h),
   INT 2Fh 1000h meldet SHARE (BOXSHELL/RBSHELL), 10A0h–10A6h des
   FreeDOS-Kerns für lokale Dateien (nur das Startabbild) „erlaubt“.
   Je Box 12 (6.x) bzw. 16 (5.x) Dateien in der Tabelle, darüber ohne
   Freigabeprüfung wie vorher; 4 bzw. 8 Sperren. Kompatibilitätsmodus gilt
   innerhalb der Box als „nichts verbieten“ (eine Box ist für AT-DOS ein
   Task); zwischen Boxen und FAPI-Programmen gelten die Regeln von AT-DOS.
2. ~~Box-Laufwerke als Netzlaufwerke~~ – erledigt (18.11.2026,
   Entscheidung des Nutzers „LW als lokal melden“): BOXSHELL/RBSHELL
   fangen INT 21h 4408h, 4409h, 440Ah (Handle), 440Dh 0860h/0866h/0846h,
   440Eh/440Fh und 6900h/6901h für AT-DOS-Laufwerke ab, bevor FreeDOS sie
   als Netzlaufwerk ablehnt; die Werte (fest/Wechsel, Aufteilung,
   Seriennummer, Bezeichnung, FAT12/16/32, Medienbyte) holt der Kernel
   (6.x INT E0h 21h -> redir.c `redir_dinfo`, 5.x INT E0h 18h -> RBOX
   `dinfo`). 4409h meldet 08C2h wie MS-DOS, 440Ah löscht Bit 15, Setzen
   der Seriennummer (0846h/6901h) 05h. CD-ROMs und leere Laufwerke bleiben
   Netzlaufwerke (MSCDEX-Art). INT 2Fh 1100h meldet den Redirector weiter
   (ohne ihn ginge nichts).
3. ~~Drucken aus der Box~~ – erledigt (18.11.2026): INT 17h 00h geht
   über das LPT-Gerät des Kernels (FAPI OPEN/WRITE auf `LPTn` im Task
   der Box). Geprüft in QEMU (`-parallel file:`) und 86Box (386DX/40,
   „Generic Text Printer“ an LPT1: `echo … > prn` und `copy datei prn`
   aus der Box landen in `printer\*.txt` des VM-Ordners). Zum Testen ohne
   Drucker in 86Box: LPT1 = Generic Text Printer (Textdateien), Generic
   ESC/P 2 Dot-Matrix (Seiten als Bilder) oder Generic PostScript
   Printer (PDF, braucht Ghostscript auf dem Rechner). Die Kompatibili-
   tätsbox (5.x) druckt über das echte BIOS direkt auf den Port.

Platz: `redir.c` liegt seitdem in KTEXT4 (ruft nur ferne Funktionen),
KTEXT3 (v86.c) hat wieder rund 6,8 KB frei.

## Prozessor in der Box (20.11.2026)

Vom Nutzer gemeldet: MSD 2.11 nennt in der Box auf dem P3B-F (Pentium II)
„80386“. Der Monitor bildete POPFD (66 9D) nach, warf aber das obere Wort
der Flags weg – AC (Bit 18, Kennung 486) und ID (Bit 21, Kennung CPUID)
ließen sich nie umschalten. Jetzt übernimmt er beide Bits in die echten
EFLAGS der Box; auf dem 386 hält die CPU AC fest bei 0, also bleibt die
Erkennung dort richtig (CR0.AM ist aus, AC löst keine Ausrichtungsfehler
aus). Geprüft mit einem Testprogramm (AC/ID umschalten) und MSD: QEMU
`-cpu 486`/`pentium`/`pentium2` (MSD: „Pentium(TM)“ bzw. „Unknown“ –
MSD 2.11 kennt Familie 6 nicht), 86Box P3B-F (CPUID, MSD „Unknown“) und
386DX/40 (386, MSD „80386“).

CheckIt Pro brachte beim Nutzer 86Box 7.0 auf dem Mac (Apple M1) zum
Absturz – nur unter AT-DOS: `fatal()` im Dynarec („alloc_reg -
host_regs[c].version != ir_reg.version“), danach stürzt Qt beim Beenden
ab. Das ist eine interne Prüfung des ARM64-Codegenerators von 86Box; in
der Box laufen andere Befehlsfolgen durch den Recompiler (Fallen, VME).
Ausweg: Dynarec der VM ausschalten (genauer Interpreter). Nachtrag
(20.11.2026): Unter MS-DOS mit EMM386 (auch V86) kein Absturz, unter AT-DOS
auch mit `PVI=OFF`; auf einem x86-64-Rechner lief CKINFO hier ohne
Absturz. In 86Box-Build 11050 ist der Fehler weg (vom Nutzer
bestätigt) – Fehler in 86Box, behoben.

### Erledigt (30.11.2026): drei LPT in MSD

Vom Nutzer gemeldet (Box mit ATDOSCM.SYS, 86Box P3B-F mit einem
Druckeranschluss): MSD zeigte „LPT Ports: 3“, LPT2/LPT3 mit Adresse 0000h
und „On Line/Paper Out/Busy: Yes“. INT 11h meldete richtig einen Drucker;
MSD fragt aber jeden Anschluss per INT 17h AH=02h ab. Unser INT 17h (VCOM.SYS
und der Rückfall in v86.c ohne Modul) gab auch für Anschlüsse ohne Adresse
im BIOS-Datenbereich den Status 30h zurück. Das BIOS kehrt dort sofort
zurück und lässt AH unverändert – jetzt ebenso. Auch mit FreeDOS in der
Box so (Ursache war nicht der Box-Kern). Geprüft: QEMU (MSD /S: 3 -> 1)
und 86Box P3B-F (MSD /S in der Box: „LPT Ports: 1“).

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **Vergleichstest BIOSCMP** (Wunsch des Nutzers, 18.11.2026: „das BIOS
  komplett durchgehen“, abgestimmt: Vergleichstest + Bestandsliste):
  `tools/bioscmp.asm` (8086, `\DEMO\BIOSCMP.COM`) + `tools/bioscmp.sh`
  (QEMU: FreeDOS direkt gegen Box, `diff`; `rbox` für 5.x über den
  QEMU-Monitor eingetippt), Liste und Funde in `docs/BOX-BIOS.md`. In
  86Box von Hand: Platte mit einem Ketten-MBR, der den Startsektor der
  Diskette lädt (das AMI-BIOS des 386 startet sonst von C:), FreeDOS-
  Diskette als Bezug; SCAT ohne Festplatte im BIOS: beide Läufe auf B:.
  Behoben (6.x redir.c/v86.c, fat.c `IFS_F_TIME`/`IFS_F_ATTR` über
  kernel.c `kf_hmeta`, 5.x rbox_redir.c mit Pfad je Handle): Datum aus
  5701h und Attribut beim Anlegen gingen beim Schließen verloren, 5Bh
  überschrieb (FreeDOS schickt 1117h mit Attribut | 100h), Fehlercodes
  03h/05h/10h, INT 1Eh zeigte auf Code und die Tabelle bei F000:0800 war
  um ein Byte verschoben (alter Fehler), INT 10h/13h/14h/15h/16h/17h-
  Lücken. Geprüft: QEMU 6.x/5.x, 86Box 386DX/40 (6.x) und SCAT (5.x);
  Word 5.5 und Lotus Works danach in QEMU wie vorher, Word-Dateien
  behalten ihr Datum (1991). Lehre: SeaVGABIOS ist kein Maßstab (INT 10h
  1Bh Zeilen 24 statt 25) – mehrere echte BIOSe vergleichen. Offen
  (Entscheidung des Nutzers, s. Liste): zweimal schreibend öffnen,
  Laufwerke als „fern“ (4409h). Drucken aus der Box danach erledigt
  (Vorschlag des Nutzers: Dateidrucker in 86Box): v86.c `lpt_out` –
  INT 17h 00h über FAPI OPEN/WRITE auf `LPTn` im Task der Box (Handle
  `lpt_h[t]` bis zum Ende der Box), Status 90h/30h; in QEMU
  (`-parallel file:`) und 86Box 386DX/40 (`lpt1_device = text_prt` in
  `[Ports (COM & LPT)]`, Ausgabe in `printer\` des VM-Ordners) geprüft.
  VBE-Abfrage 4F00h in der Box (vom Nutzer gemeldet, 19.11.2026: MSD 2.11
  brach bei „MSD is examining your system“ ab, #UD bei 0000:0043, auch
  mit FreeDOS; per git bisect auf 791fe04 zurückgeführt): `vbe_box`
  schrieb immer 512 Byte zurück – nur mit „VBE2“ vorn im Puffer sind es
  512, sonst 256 (MSD legt 256 an, der Rest traf seine Daten). In QEMU
  und 86Box (P3B-F, ET4000/W32p: Video-Seite zeigt VESA 1.02) geprüft.
  Platz: `redir.c` nach KTEXT4 (K4MODS, nur ferne Aufrufe – dmpobj),
  KTEXT3 danach 58.741 Byte. BIOSCMP liegt auch auf Diskette 2
  (\DEMO, DEMOFILES) zum Testen unter MS-DOS.
  SHARE danach (Wunsch des Nutzers, „SHARE als Stub“): im Redirector
  (redir.c `sh[NTASK][12]`/`lk[NTASK][4]`, DGROUP danach 64.872 Byte –
  ~660 frei!; 5.x rbox_redir.c `sh[16]`/`lk[8]`): gleiche Datei (Hash
  des vollen Pfads) -> gleicher Kernel-Handle, SFT+0Bh = E000h | Platz;
  wird ein lesend geteilter Handle zum Schreiben gebraucht, schließt und
  öffnet ihn der Redirector neu (RW); Freigabe-Zähler rd/wr/dr/dw aus dem
  Modus im SFT (+2), Sperren über 110Ah (FreeDOS: BL = entsperren, DS:DX
  -> Stelle/Länge, CX = 1). BOXSHELL/RBSHELL: INT 2Fh 1000h -> FFh,
  10A0h–10A6h -> 0 (FreeDOS fragt sie dann für lokale Dateien).
  Tabellen leert redir_sda (Start der Box). Geprüft in QEMU (BIOSCMP
  6.x/5.x: 20h bei Konflikt, Größe über zwei Handles, Sperren 0/21h),
  Word 5.5 danach wieder vollständig installiert. Reine Programmlogik –
  kein 86Box-Lauf.
  Bezug MS-DOS 6.22 (vom Nutzer, mit und ohne SHARE):
  `docs/bioscmp/msdos622*.txt`; daraus übernommen: Freigabekonflikt beim
  Öffnen 05h statt 20h (beide Linien). FreeDOS-Abweichung gefunden: FCB-
  Suche mit normalem FCB findet versteckte Dateien (fcbfns.c `wAttr =
  D_ALL`) – offen (Kern neu bauen).
  Danach (Entscheidung des Nutzers, „FCB-Fehler beheben und LW als lokal
  melden“): FreeDOS-Kern beider Linien neu gebaut mit
  `freedos/patches/fcb-search.patch` (normales FCB sucht mit Attribut 0
  statt D_ALL; tools/freedos.sh wendet ihn an, README.txt nennt es).
  BOXSHELL/RBSHELL fangen die Laufwerks-IOCTL (4408h/4409h/440Ah/440Dh
  60h/66h/46h/440Eh/440Fh/6900h/6901h) für AT-DOS-Laufwerke ab, Werte
  vom Kernel (6.x INT E0h 21h -> redir.c `redir_dinfo`; 5.x INT E0h 18h
  -> RBOX `dinfo` – 20h–25h ist dort XMS von RBHMA und geht am Programm
  vorbei an den Kernel!). Geprüft: BIOSCMP in QEMU (6.x/5.x) und 86Box
  386DX/40 (6.x, zweimal gleich) und SCAT (5.x, Diskette B: als Wechsel-
  medium FAT12) – DOS-Teil gleich MS-DOS 6.22 bis auf Version, Box-eigene
  Treiber und Kleinigkeiten von FreeDOS (59h-Klasse, 5Ah-Länge); Word 5.5
  in QEMU vollständig. Ein automatischer Lauf auf dem 386 endete einmal
  mit „Stapelverarbeitung abbrechen“ ohne Ergebnis, zweimal danach nicht
  – Ursache offen (vermutlich das F1 gegen die CMOS-Meldung, das in die
  Box ging).
  Platz danach (Wunsch des Nutzers, „Kernel freischaufeln“): die Tabellen
  je Box des Redirectors (Suchverzeichnisse 2,5 KB, SHARE 1,9 KB) liegen
  in einem Kernelsegment für alle Boxen (`struct rbx`, `RBX(t)`, angelegt
  in redir_sda beim ersten Start einer Box; ohne Platz ist der Redirector
  aus), Pfade für FAPI über `fn_dir` (Kontext). DGROUP 64.872 -> 60.502
  Byte. Weitere Kandidaten in v86.c: `dp_mem` 1,5 KB, `sb_buf` 1 KB,
  `xh`/`dp_patch` je 768 Byte.

- **CheckIt Pro 1.11 in der DOS-Box** (Upload des Nutzers, 19.11.2026,
  „zum Ausreizen der DOS-Emulation“; nur zum Testen, nicht im
  Repository): Funde und Ergebnis in `docs/BOX-BIOS.md`. Behoben: fat.c
  nimmt Bootsektoren ohne 55AAh mit Sprung EBh/E9h (beide Linien;
  DUPLICAT-Disketten); v86.c `monitor` 0F 20–23 (MOV r32,CRn/DRn lesen,
  Schreiben verworfen), 0F 06/08/09 ohne Wirkung; `rom_skip` (Befehl
  bei Schreibfehler auf Seite F0 decodieren und überspringen); `lpt_reg`/
  `com_reg` (virtuelle LPT-/8250-Register je Box, Basis aus dem BDA,
  Ausgabe über `lpt_out` = FAPI LPTn/COMn); CMOS-Kopie `cmos_ov` (ab 0Eh,
  01h/03h/05h, 0Bh); INT 1Ah 06h/07h (`alrm`, INT 4Ah aus inject);
  `vimr2`/`picw` (zweiter PIC, ICW-Folgen); 0417h nur bei Änderung
  (`shf_last`); `account` stellt 46Ch nach mehr als 1 s Pause aus der
  Echtzeituhr. Absturzmeldung der Box zeigt jetzt 8 Befehlsbytes bei
  CS:IP (`trc_code`) – so war `0F 20 C0` sofort zu sehen. Geprüft: QEMU
  und 86Box 386DX/40 (SYSINFO, Platinen-, Port-, Drucker-, Speicher-,
  Videotest), BIOSCMP unverändert, DOOM 1.9 Timedemo. Lehre: SYSINFO.EXE
  ist gepackt – Befehle nur zur Laufzeit lesbar (Spur über Port E9h mit
  Codebytes).
  Danach DOOM-Effekte kaputt (vom Nutzer gemeldet: „hängt im Echo, dann
  nichts“, Musik heil): DOS/4GW unterscheidet bei Vektor 08h–0Fh Hard-
  ware-IRQ und Ausnahme über OCW3 0Bh + ISR lesen an 20h/A0h. Port 20h
  lieferte immer 00h; vorher rettete es das FFh von A0h (Port gab es
  nicht), mit 00h dort hielt DOS/4GW den SB-IRQ nicht mehr für einen.
  Jetzt OCW3 nachgebildet (`pic_isr`: 20h liest danach `visr`, IRR = 0;
  A0h 00h, kein zweiter PIC), Maske A1h beginnt mit FFh. Gefunden per
  Halbierung des Commits mit `-timedemo demo1` und WAV-Mitschnitt (gute
  Läufe haben leise Abschnitte, kaputte einen Dauerbrei; Lehre: zwei
  QEMU gleichzeitig verfälschten einzelne Läufe – nur Ergebnisse aus
  wiederholten Läufen zählen). Geprüft: QEMU (2 Läufe), 86Box DX4-100.
  Vom Nutzer in 86Box bestätigt (19.11.2026): DOOM mit Effekten,
  Kurztest mit ein paar Schüssen.
  Zweiter Durchgang mit allen Menüs und MS-DOS 6.22 des Nutzers als
  Bezug (86Box 386, Ketten-MBR, Abbild als 1,2-MB-Kopie – CMOS sagt 5¼"):
  BOXSHELL setzt COMSPEC (fehlte bei direkt gestarteten Programmen),
  INT 15h C0h übernimmt Modell/Untermodell/Revision von F000:E6F5,
  LPT bidirektional, COM 2400 Baud, BREAK=OFF in freedos/CONFIG.SYS,
  MSCDEX 1501h mit Treiberkopf bei F000:0AE0. Der Koprozessorfehler
  tritt unter MS-DOS auf derselben VM genauso auf (86Box). Lehre: in
  SYSINFO öffnet Esc wieder das zuletzt benutzte Menü – Tastenfolgen
  dort enden sonst auf „Exit to DOS“.
  NumLock (Wunsch des Nutzers, 19.11.2026): kbd.c kannte keine Num-
  Taste – Ziffernblock gab immer Pfeile, `-`/`+`/`/` fehlten, Pause
  (E1 1D 45) setzte Strg. Jetzt `num` (Start aus 0040:0017 Bit 5 im
  Real Mode, start.asm `bios_kbf`), 45h schaltet, Ziffern bei NumLock
  ungleich Umschalt, Dezimalzeichen `,` bei GR/SP/DK/NO/SV/PL (`kp_dec`),
  E1-Folge übersprungen; KbdShift meldet `KBDSHIFT_NUM`/`_CAPS` (20h/
  40h wie BIOS), bios_shift schreibt sie in 0417h der Box. In QEMU (SeaBIOS: aus) und 86Box 386 (AMI: an,
  Box `20`, nach Num `00`) geprüft.
  Tastatur-LEDs (Wunsch des Nutzers, 23.11.2026): kbd.c `led_go` schickt
  bei Num/Feststell/Rollen ED + Wert (Bit 0 Rollen, 1 Num, 2 Feststell);
  die Antworten FA/FE fängt `led_ack` am Anfang von kbd_irq ab (gehen nicht
  an die Box), FE = nochmal (bis 3), ohne Antwort gilt der Auftrag nach
  0,5 s als erledigt; Tasten während des Auftrags -> danach nochmal
  (`led_more`). Feststell/Rollen beim Start aus 0040:0017 (die LEDs stehen
  schon so), `KBDSHIFT_SCROLL` 10h, bios_shift trägt Bit 4 in die Box.
  Geprüft: QEMU (`-trace ps2_set_ledstate`: 2, 6, 7, 3) und 86Box 386
  (Tasten danach normal).
  Dritter Durchgang mit MSCDEX 2.23 des Nutzers (ASPI4DOS /P334, ASPICD):
  CD-Laufwerke der Box haben jetzt eine CDS wie MSCDEX (`\\X.\A.`,
  C080h, Offset 7; BOXSHELL `cds_sync` fragt INT E0h 200Bh), redir.c
  `get_fn` macht daraus `X:\…`, 0Ch liest den Buchstaben an Stelle 2 und
  meldet für CDs 0 frei und die Größe aus dem PVD (`cd_size`). CheckIt
  nennt das CD auch unter MS-DOS „Network“. Testfalle: mtools verweigert
  ein Abbild, dessen FAT16-Sauber-Bit gelöscht ist („Error reading FAT“)
  – `MTOOLS_SKIP_CHECK=1`.
