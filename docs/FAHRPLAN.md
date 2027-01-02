<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Fahrplan bis 7.0 und danach

Stand 15.12.2026, mit dem Nutzer besprochen und von ihm freigegeben;
ergänzt am 17.12.2026 (Abschluss der 16-Bit-Linie mit 6.7/5.7,
Win32s ans Ende von 6.x, Versionsschema 7.x–9.x, Format und Treiber
nach 6.x – grob, als Richtung gemeint) und am 22.12.2026 (Trennung von
Kernel und Subsystemen in 6.7/6.8, Versuchsversion 6.99) und am
24.12.2026 (Inhalt der 6.8, 7.x ab dem 486) und am 01.01.2027 (Etappen
der 7.0). Stand der Schritte
nachgezogen am 21.12.2026.
Dieses Dokument sagt nur, **was in welcher Reihenfolge** kommt. Wie
weit die einzelnen Arbeiten sind und wie sie geprüft wurden, steht in
den Fachdokumenten, auf die jeder Abschnitt verweist; die Einzelpunkte
stehen außerdem in CLAUDE.md unter „Offene Pläne“. Ältere Fahrpläne
(nach 6.0, 15.11.2026) stehen in `docs/LEITLINIEN.md` und sind
abgearbeitet.

## Wo wir stehen

`main` ist seit 01.01.2027 die 32-Bit-Linie **7.x** (`docs/KERNEL7-START.md`); wo unten
„`main`“ für die 6.x steht, ist heute der Zweig `6.x` gemeint.

Der Zweig `6.x` (bis 01.01.2027 `main`) ist seit 31.12.2026 AT-DOS **6.10** (Datei `VERSION`), freigegeben sind
6.9 und, für den 286, 5.9 (beide 31.12.2026).
**Die 6.9 ist freigegeben** (31.12.2026, Zweig `6.9`, eingefroren): dorthin
kommen nur noch Fehlerbehebungen, als 6.9.2 erst auf Wort des Nutzers (6.9.1 seit 01.01.2027 frei).

Die Win16-Schicht der Oberfläche ist breit aufgestellt: Jede API-Gruppe
ist in der Testreihe gegen echtes Windows 3.1/3.11 gemessen
(`docs/WIN16-TEST.md`), Office 4.x, OLE 2 bis zur In-Place-Aktivierung,
DDE und eine lange Liste echter Programme laufen (`docs/GUI-WIN16.md`).
Die Kompatibilität ist damit kaum noch das Hauptproblem; offen sind vor
allem einzelne Programmfehler und das Tempo.

Stand 23.12.2026: Schritt 1 und 2 sind bis auf Reste durch, Schritt 3
ist erledigt (`v6.6` und `v5.6` freigegeben), Schritt 4 ist erledigt (PCMCIA
seit 29.12.2026 in 86Box geprüft), und von Schritt 5 liegt auf `main` schon einiges (dort).

## Die Schritte

| # | Schritt | Kurz |
|---|---|---|
| 1 | Programmfehler und Funde | CorelDRAW, WS_FTP, 1-2-3, WordPerfect, Office In-Place, SDK/DDK, OLE2DISP |
| 2 | Tempo und Speicher | PowerPoint gegen Windows 3.1, Optimierungsliste, FPU |
| 3 | 6.6 freigeben, Rückport 5.x | Multimedia und Klangauswahl vorab (17.12.2026), Release 6.6, 6.5 als überholt, Win16-Schicht nach 5.x |
| 4 | Lücken schließen | PCMCIA, USB – alle vor 7.0 (Multimedia vorgezogen nach 3, Win32s ans Ende von 5) |
| 5 | 6.7/5.7: Abschluss der 16-Bit-Linie | Win16 vervollständigen, Pixelreste, Programmfehler-Reste, schnellere Videoausgabe (6.7 und 5.7), dann 6.8: Trennung von Kernel und Subsystemen, WIN16.DLL/WIN32S.DLL, Win32s und Win32c (nur 6.x) |
| 6 | 7.0 | 32 Bit ab dem 486, in vier Etappen: Alltag wie die 6.10, Tempo und mehrere Kerne, Windows-Programme, Dienste (dort „Etappen“) |

Die Reihenfolge der Schritte steht fest. Innerhalb eines Schritts
entscheidet der Nutzer, was zuerst kommt, wo es nicht unten steht.

### 1. Programmfehler und Funde (bis auf Reste erledigt)

Echte Programme, die unter Windows 3.1 laufen, bei uns aber noch nicht:

- **CorelDRAW 5**: startet bis zur leeren Zeichnung, Zeichnen und
  Füllen gehen (15.12.2026: eigene E/A-Prozeduren in MMSYSTEM,
  zweites Öffnen einer offenen Datei wie im DOS-Kompatibilitätsmodus,
  `docs/GUI-WIN16.md`).
- **WS_FTP**: selbstladendes Programm (Blinker-Lader); Setup
  installiert und WS_FTP.EXE startet (15.12.2026: CX nach
  EntryAddrProc, Griffe beweglicher Segmente, MakeProcInstance mit
  Stummel, `docs/GUI-WIN16.md`).
- **Lotus 1-2-3 5.0**: Setup und Programm laufen, das fehlende Gitter
  nach Enter ist behoben (15.12.2026, `docs/GUI-WIN16.md`, Nachtrag 6).
- **WordPerfect 6.0**: Setup und Start laufen (15.12.2026, gemeinsame
  CREATESTRUCT behoben, `docs/GUI-WIN16.md`).
- **Office In-Place**: OLE 2 ist bis zur In-Place-Aktivierung fertig,
  auch mit Office 4.3c geprüft (15.12.2026: Excel-Tabelle in Word 6 an
  Ort und Stelle bearbeiten, `docs/GUI-WIN16.md`).
- **Funde aus SDK und DDK von Windows 3.1**: die Prüfprogramme
  (DISPTEST/DTA gegen die Zeichenschicht, SPY, DDESPY, HEAPWALK,
  STRESS) und die Debug-Fassung von Windows als Vergleich. SDK und DDK
  sind nur Werkzeug und Nachschlagewerk, nichts davon kommt ins
  Repository.
- **Danach OLE2DISP** (OLE-Automatisierung: `IDispatch`, VARIANT,
  BSTR, Typbibliotheken), der letzte fehlende Teil von OLE 2. Stand
  15.12.2026: OLE2DISP und OLE2NLS eingebaut (BSTR, VARIANT, alle
  Umwandlungen, SafeArray, aktive Objekte, CreateDispTypeInfo/
  CreateStdDispatch/DispInvoke; `docs/GUI-WIN16.md`), am Abend auch
  TYPELIB (Typbibliotheken lesen, ITypeComp, Registrierung; VBA in
  Excel 5 läuft damit ohne Microsofts DLLs).

Prüfung wie bisher: Testreihe vor jedem Commit, Vergleich mit der
Windows-3.11-Maschine, Ablauf in `docs/WIN16-TEST.md`.

### 2. Tempo und Speicher

Ziel: AT-DOS soll Windows 3.1 nicht nur in der Kompatibilität, sondern
auch im Alltag schlagen.

- **PowerPoint gegen Windows 3.1 messen**: eine neue Folie dauert auf
  dem 386DX/40 mit 4 MB 17,7 s, unter Windows 3.1 3,5 s (rund 7 s
  Auslagerung, rund 10 s Rechenzeit der Win16-Schicht). Reihenfolge:
  Speicherbedarf gegen Windows 3.1 vergleichen, mit 8 MB nachmessen,
  dann die Rechenzeit der Zeichenschicht.
- **Optimierungsliste für den C-Code**: konkrete Stellen sammeln und
  abarbeiten – Speicherbelegung von GUI und Win16, heiße Wege (Text,
  BitBlt, `far_copy`), Kernel-Codesegment 1 entlasten (fast voll),
  Schalter von Open Watcom prüfen. **Stabilität geht vor Tempo**: keine
  riskanten Schalter oder Kniffe; jede Optimierung mit Testreihe und
  86Box geprüft. C ist Assembler vorzuziehen. Die Liste steht in
  `docs/OPTIMIERUNG.md` (15.12.2026).
- **Gleitkomma**: alle AT-DOS-Programme nutzen den Koprozessor, wenn
  einer da ist, sonst den Emulator (Watcom `-fpi`); dazu das Verhalten
  von WIN87EM auf der Win16-Seite prüfen.
- GUI.EXE als 386-Code (`-3`) bleibt zurückgestellt, bis die Messungen
  zeigen, dass es sich lohnt (CLAUDE.md, Regeln auf `main`).

Fachdokumente: `docs/SPEICHER.md`, `docs/GUI-NATIV.md` (Zeichenschicht,
Tempo), `docs/KERNEL.md` (Codesegmente).

### 3. 6.6 freigeben und Rückport nach 5.x (erledigt 23.12.2026)

- **Multimedia vor der Freigabe** (Entscheidung des Nutzers, 17.12.2026,
  vorher Schritt 4): Klang der Systemsteuerung wie Windows 3.1,
  Aufnahme, CD-Audio (MCI `cdaudio`, MSCDEX-Audio in der DOS-Box),
  Video für Windows (AVI, MCI `avivideo`) und eigene Werkzeuge
  (Klangrecorder, Medienwiedergabe) – noch in 6.6 und per Rückport in
  5.6, bevor beide freigegeben werden; dazu die Klangauswahl
  (Systemklänge) wie unter Windows 3.1. Auf `main` und im Zweig `6.6`
  umgesetzt (Stufen 1–4, 17./18.12.2026); Stufen und Stand:
  `docs/MULTIMEDIA.md`.
- **6.6 freigeben** nach dem üblichen Muster (Testfassung `test-6.6`,
  dann Zweig `6.6` = Release `v6.6`, `docs/VERSIONEN.md`) – nur auf
  das Wort des Nutzers, ebenso 5.6.
- **6.5 als überholt kennzeichnen**: das GitHub-Release 6.5 bekommt den
  Hinweis „ersetzt durch 6.6“; Release, Tag und Zweig 6.5 bleiben
  bestehen. Eine 6.5.2 gibt es nicht.
- **Win16-Schicht nach 5.x zurückportieren** (Zeichenschicht 6.6,
  Win16-API, Office-Lücken soweit ohne große LDT möglich, OLE 2 …).
  Die Merkliste steht in der CLAUDE.md des Zweigs `5.x` („Beim nächsten
  Rückport mitnehmen“). 5.x wird weiter gepflegt, bis die Win16-Schicht
  fertig ist und nichts mehr dazukommt. Prüfung auf dem 286 in 86Box
  mit 2–4 MB.

### 4. Lücken schließen (vor 7.0, erledigt)

Bereiche, die ein 16-Bit-Betriebssystem der Zeit hatte und AT-DOS noch
fehlten. Entscheidung des Nutzers (15.12.2026): **alle vor 7.0**. Stand
21.12.2026: umgesetzt, PCMCIA seit 29.12.2026 in 86Box geprüft.

- **Multimedia**: vorgezogen in Schritt 3 (vor der Freigabe von 6.6/5.6,
  `docs/MULTIMEDIA.md`).
- **PCMCIA**: `PCMCIA.SYS` (17.12.2026) für Intel 82365SL und
  ExCA-Verwandte richtet ATA- und NE2000-Karten als ISA-Geräte ein
  (wie die „Point Enabler“ der Zeit), seit 6.9 auch 3Com 3C589 und
  Adaptec APA-1460. In 86Box geprüft (29.12.2026), SETUP trägt den
  Treiber selbst ein. Offen: Modem- und
  Speicherkarten, Ein- und Ausstecken im Betrieb (`docs/TREIBER.md`
  „PCMCIA“).
- **Win32s**: verschoben ans Ende von Schritt 5 (Entscheidung des
  Nutzers, 17.12.2026).
- **USB**: erledigt für 6.7 (21.12.2026, `docs/USB.md`): USB-DDI 1.0
  mit `USBD.SYS`, Host-Treibern UHCI/OHCI/EHCI, `USBSTOR.SYS` und
  `USBHID.SYS` (Tastatur über `DH_KBDEVENT`, Maus), Hubs, `USBSER.SYS`
  (FTDI, 23.12.2026). Offen: Geräte
  hinter USB-2.0-Hubs mit 12/1,5 Mbit/s (Split), isochron.

### 5. 6.7 und 5.7: Abschluss der 16-Bit-Linie

Entscheidung des Nutzers (17.12.2026, grob): **6.7 und 5.7 sind der
Feature-Abschluss der 16-Bit-Linie.** Dazu gehören:

- **Win16 vervollständigen**, soweit es nicht schon in 6.6 kommt;
  5.7 bringt die Win16-Schicht vollständig auf den 286.
- **Programmfehler-Reste** aus Schritt 1 und die Pixelreste unten.
- **Win32s** als „I-Tüpfelchen“ ganz am Ende: Win32-Programme über die
  Win16-Schicht, wie Win32s 1.30 unter Windows 3.1 (Idee in
  `docs/GUI-WIN16.md`, „Später: Win32“). Nur 6.x, weil Win32s einen
  386 braucht. Seit dem 24.12.2026 fest für die **6.8**, mit größerem
  Umfang (Abschnitt „6.8“ unten). Win32 richtig erst mit 7.0.
- **Trennung von Kernel und Subsystemen** (vorgemerkt 22.12.2026, nur
  6.x; seit 24.12.2026 für die 6.8), Abschnitt unten.
- **Mehrsprachige Programme** (Wunsch des Nutzers, 23.12.2026, aus 7.0
  vorgezogen, 6.7 und später): `SET LANG=EN`, Stufen in
  `docs/MEHRSPRACHIG.md`.
- **Schnellere Videoausgabe** – erledigt 22.12.2026 für 6.7 und 5.7
  (Auftrag des Nutzers): Bilder gehen ohne Umweg über eine Bitmap in den
  Grafikspeicher, Matrox, ET4000/W32 und Cirrus verdoppeln beim
  Vergrößern gleiche Zeilen selbst (`DDI_ROWS`). Je Bild auf dem P3B-F
  154 -> 4 ms, auf dem 386DX/40 504 -> 11 ms, auf dem 286/25
  2300 -> 109 ms. Einzelheiten und was die Karten nicht können:
  `docs/MULTIMEDIA.md` „Schnellere Ausgabe (6.7/5.7)“.
- **GUI ohne Schattenbild ab 256 Farben** (vorgemerkt per Karte,
  22.12.2026, „Vormerken und erst messen“; nur 6.7): Ab 256 Farben
  zeichnet die GUI in eine Kopie des Bildschirms im Speicher und bringt
  sie dann auf die Karte. Die Kopie kostet Breite × Höhe × Byte je Punkt,
  bei 1024×768 True Color 3 MB – GUI.EXE wuchs damit auf 4,5 MB (Meldung
  des Nutzers, 486 DX4/100 mit 32 MB; nachgemessen in QEMU: 640×480 mit
  16 Farben 1,4 MB, 800×600 High Color 2,3 MB, 1024×768 True Color
  4,48 MB). Ohne Kopie zeichnet die GUI direkt auf die Karte, wie bei 16
  Farben schon seit 6.6. Lesen aus dem Bildspeicher ist langsam (XOR,
  Rasteroperationen, Verschieben), deshalb zuerst nur mit Beschleuniger
  (`MGA.SYS`, `W32.SYS`, `CIRRUS.SYS`) – und **vor dem Umbau das Tempo
  messen**; gebaut wird nur, wenn es mit Beschleuniger stimmt. Siehe
  „Schnellere Videoausgabe“ oben und `docs/OPTIMIERUNG.md` A9.
  **Gemessen 22.12.2026**: Die Kopie auf die Karte kostet nur rund 10 %
  der Zeichenzeit, Lesen von der Karte ist 8- bis 11-mal langsamer als
  aus dem Hauptspeicher. **Entschieden** (Nutzer, 22.12.2026): die
  Kopie bleibt, dafür bietet die Systemsteuerung bei wenig RAM keine
  großen Modi mehr an (umgesetzt in 6.7 und 5.7, `docs/OPTIMIERUNG.md`
  „A9: Messung“).
- **SDK, DDK und Programmierdoku** (Entscheidung des Nutzers,
  22.12.2026: Konzept jetzt, Paket zur 6.7): Schnittstellen aufräumen,
  Paket mit Beispielen und Treibervorlagen, Referenz für FAPI und GUI –
  `docs/SDK-DDK.md`. Aufräumen, Paket, Referenzen und Treiberhandbuch erledigt
  (23.12.2026), offen ist die Auslieferung mit der 6.7.

Schon auf `main` (Stand 21.12.2026, nicht im Zweig `6.6`, siehe
`docs/VERSIONEN.md`): USB-DDI mit Tastatur/Maus (`docs/USB.md`),
OS/2-1.x-Schicht für Textprogramme (`docs/OS2-1X.md`), NetBIOS in der
DOS-Box und als API (`docs/NETBIOS-BOX.md`), native API N0–N5
(`docs/NATIVE-API-6X.md`), Angleichung der FAPI an OS/2-Namen, Ausbau des
Programm-Managers, Zubehör aus osFree und GW-BASIC
(`docs/FUNKTIONEN.md`), DOS-Box-Code nur bei Bedarf
(`docs/BOXCODE-BEDARF.md`).

Danach gibt es auf 5.x (nach 5.7) und 6.x (nach 6.9) nur noch Pflege und Fehlerbehebungen; Neues kommt nur noch
in 7.x.

**Schnittstellen in 6.x festzurren** (Entscheidung des Nutzers,
17.12.2026): Treiberschnittstellen (`docs/DDI.md`) und APIs werden in
6.x so weit wie möglich fertig und stabil gemacht und nach 5.x
zurückportiert; 7.x übernimmt sie dann nur noch. Grund: in 6.x ist der
Rückport nach 5.x kurz (Watcom-C, 16 Bit, FX), aus 7.x (ELF, GCC,
flacher Speicher) wäre er ein halber Neubau. Nach dem Wechsel auf 7
muss an den Schnittstellen nichts mehr zurück.

#### 6.8: WIN16.DLL, WIN32S.DLL und Win32

Entscheidungen des Nutzers (24.12.2026). Begonnen am 25.12.2026 auf `main`
(Entscheidung des Nutzers: 6.7 und 5.7 sind eingefroren, die Arbeit an der .8
darf schon laufen).

- **Erledigt (25.12.2026): `WIN16.DLL`**, `docs/GUI-WIN16.md` „WIN16.DLL“.
- **Erledigt (25.12.2026): Diagnose** (`SYSINFO.EXE`, 6.8 und 5.8),
  `docs/GUI-NATIV.md` „Diagnose“.
- **Erledigt (25.12.2026): lange Dateinamen in den Dateidialogen** (6.8 und
  5.8), `docs/GUI-WIN16.md`.
- **Erledigt (26.12.2026): ältere Soundkarten** (WSS, PAS16, ESS, GUS; alle
  Sound Blaster mit jedem Format), `docs/TREIBER.md` „Ältere Soundkarten“.

- **`WIN16.DLL` und `WIN32S.DLL` als eigene Module**, geladen erst, wenn
  ein Programm sie braucht. GUI.EXE behält die eigene Oberfläche. Wer nur
  eigene Programme startet, zahlt weder für Win16 noch für Win32.
- **Win32s**, und darüber hinaus **so viel wie möglich vom Umfang von
  Windows 95** (Win32c).
- **Prüfstein ist Office 95.** Testrechner dafür ist der 386DX/40 mit
  16 MB; mit 4 MB wird nur geprüft, ob Win32s schlank bleibt. Office 95
  liegt noch nicht vor.
- **Ausnahme von der Leitlinie**: Bisher galt „flache 32-Bit-Programme
  erst mit 7.0“. In der 6.8 laufen sie in Ring 3, der Kernel bleibt
  16 Bit. 5.x bekommt nichts davon.

Stand: Die Stufen W1 bis W4 sind fertig (25.12.2026): `WIN32S.DLL` und eine
eigene `KERNEL32.DLL` mit PE-Lader, Ausnahmen und TLS, dazu USER32, GDI32 und
die kleinen DLLs, CRTDLL, COMCTL32, WINMM und Universal Thunk; OLE32,
OLEAUT32 und OLEDLG; FreeCell, WinImage, SPlot und TechGraf laufen
(`docs/WIN32S.md`). WSOCK32 seit 26.12.2026, NCSA Mosaic lädt
Webseiten. RICHED32 (RTF-Textfeld), Listen, Bäume, Karteireiter und
Spaltenköpfe in COMCTL32, Assistenten und die erweiterten Dialog- und
Menüvorlagen ebenfalls seit 26.12.2026. Für Windows-95-Programme gibt es seit
26.12.2026 ein Konzept mit Messung und den Stufen C1 bis C5 (`docs/WIN32S.md`
„Windows-95-Programme (Win32c)“). C1 und C2 sind fertig: WinZip 6.3 packt und
entpackt mit langen Namen, HTML Notepad speichert so. Threads (C3) sind
ebenfalls fertig, ebenso Ordnerwahl, Pfade, Kurven und EMF-Bilder (C4,
26.12.2026); elf fremde Programme sind bedient, auch in 86Box, dazu kam eine
eigene `WING32.DLL`. Damit ist Win32 für die 6.8 fertig (Entscheidung des Nutzers,
26.12.2026): nur noch Fehlerbehebungen. C5 (Word 95, Office 95) kommt, wenn
überhaupt, in einer späteren Version.

Vorschläge, noch nicht entschieden:

- **Reihenfolge**: erst Win32s vollständig, dann kleine Programme für
  Windows 95, dann Word 95, zuletzt das übrige Office 95. Neue Teile
  (lange Dateinamen, Registry, Threads, COMCTL32) nach dem Bedarf echter
  Programme.
- Dieselbe Reihenfolge als Stufen: kleine Funktionen (C1), lange Dateinamen
  (C2), Threads (C3), Shell und Rest (C4), Word 95 (C5).
- **Gemeldete Windows-Version je Programm einstellbar**, weil manche
  Programme unter Win32s anderes erwarten als unter Windows 95 (umgesetzt,
  ohne Eintrag entscheidet der Kopf der EXE).

#### 6.9: Umgang mit Hardwarefehlern

Entscheidungen des Nutzers (27./28.12.2026), auf `main` seit der Freigabe der
6.8:

- Funde aus dem Abgleich der Treiber mit Linux (nur gelesen, eigener Code):
  Zurücksetzen und Wiederholen bei IDE, USB-Sticks und SCSI, Netzkarten,
  Diskette, Reaktion auf ECC-Speicherfehler, bekannte Macken einzelner
  Chips. Der erste Teil, Schreibfehler bis zum Programm, ist schon in der
  6.8 (`docs/KERNEL.md` „Schreibfehler“).
- SSH-Server mit SFTP und SCP (28.12.2026 auf `main`, `docs/SSH-SERVER.md`)
  und große Linux-Werkzeuge (SSH-KEYGEN, DD, TCPDUMP), nur 6.x.
- Drucker an USB und im Netz (TCP/IP).
- MSD zeigt auch in der DOS-Box USB-Geräte.
- Neue PCI-Karten beim Start erkennen und den Treiber anbieten (`NEWHW.EXE`,
  28.12.2026, `docs/FUNKTIONEN.md`), seit 30.12.2026 ohne Neustart
  („Laden ohne Neustart“).

- Verdichteter Ton (30.12.2026 auf `main`, `docs/CODEC.md`,
  `docs/CODEC-AV.md`): MP3, AAC, ALAC, FLAC, Vorbis und ADPCM in PLAY,
  Medienwiedergabe und Win16. Dazu am selben Tag (Entscheidung des Nutzers:
  „PCM, AIFF, Opus und WMA“) PCM mit 24 und 32 Bit und Gleitkomma in beiden
  Bytefolgen, AIFF, Opus und WMA 1/2. Neue Videoformate kommen nicht in die 6.9
  (siehe 6.10).

#### 6.10: Textprogramme nach `\DOS\COMMAND` (erledigt 31.12.2026)

Entschieden am 30.12.2026, umgesetzt am 31.12.2026. Vorbild ist Windows 9x: In
`\DOS` bleiben die grafischen Programme, was für die Befehlszeile da ist, liegt
in `\DOS\COMMAND`. `\DOS\SYSTEM`, `\DOS\FONTS` und `\DOS\MDOS` bleiben. Ein
Nachsehen am neuen Ort für alte Pfade in fremden Stapeldateien gibt es
absichtlich nicht. Regel, Suchpfade, Aufräumen beim Aktualisieren und Prüfung:
`docs/SYSTEM-DATEN.md` „Textprogramme“. Auf der
286-Linie ebenso in der 5.10 (erledigt 31.12.2026).

#### 6.10: FAPI-Programme erfahren ihren eigenen Pfad (erledigt 31.12.2026)

`DosGetModName(0, b)` liefert jetzt auch FX-Programmen den vollen Pfad, bisher
ging das nur bei NE-Programmen. Damit findet ein Programm Hilfe-, Symbol- und
Einstellungsdateien neben sich, `GuiWinHelp` und `GuiExtractIcon` nehmen den
Pfad unverändert. Kein neuer Aufruf, ältere Versionen melden `FAPI_ERROR`.
Der Kernel merkt sich den Pfad beim Laden im Taskbereich (`TD_PATH`,
`fx_setpath` in `kernel/neload.c`), ohne eine Seite mehr je Task und ohne
DGROUP. Unter DOS und in der DOS-Box kommt weiter `FAPI_ERROR`. Geprüft in QEMU und in
86Box (386DX/40 mit 4 MB, P3B-F) mit `tests/sdk/reftest.c`.
Auf der 286-Linie kommt der Aufruf in die **5.10** (entschieden am 31.12.2026);
die 5.9 bekommt vorher sinnvolle Funktionen aus der 6.9.

#### 6.10: Programme der 7.x starten (FAPI32s, erledigt 31.12.2026)

Entschieden am 31.12.2026: FAPI32-Programme der 7.x laufen unverändert auf der
6.10, nach dem Muster von Win32s, Text- und Fensterprogramme
(`docs/FAPI32S.md`).

#### 6.10: Setup-CD mit einem Ordner für alle Dateien (vorgemerkt)

Wunsch des Nutzers (30.12.2026): „auf der cd sollte es egal sein. windows hatte
alles in einem verzeichnis liegen (NT)“. Heute ist die CD ein Abbild der
Disketten: Stamm = Diskette 1, dazu `\DISK2` bis `\DISK8`. Künftig liegen
alle Dateien in einem Ordner (wie `\I386` bei NT) mit einer Dateiliste; die
Aufteilung in Teile gilt nur noch für die Disketten. Noch kein Code, Beginn auf
Wort des Nutzers. Am besten zusammen mit `\DOS\COMMAND`, weil beides eine Liste
braucht, welche Datei wohin gehört. Umzubauen wäre (am Code nachgesehen,
Vorschlag):

1. **Dateiliste**: build.sh erzeugt sie aus den vorhandenen Listen
   (`DOSFILES`, `SYSFILES`, `HDDOS…`, `HDSYS…`): Name, Zielverzeichnis, Größe.
   Sie ersetzt auf der CD die `SETUP.ID` je Teil (Platzbedarf, Fortschritt,
   Prüfung auf Vollständigkeit). Gleiche Namen mit verschiedenen Zielen (heute
   `CONFIG.SYS`, `MEM.EXE` und `README.TXT`, je einmal in `\DOS\MDOS`) brauchen
   in einem gemeinsamen Ordner einen eigenen Namen auf der CD.
2. **Startfähiger Teil bleibt**: `ATDOS.SYS`, `CMD.EXE`, `CONFIG.SYS`, Treiber
   und die Werkzeuge der Eingabeaufforderung (FDISK, FORMAT, CHKDSK) findet
   das von der CD laufende System nur an ihrem üblichen Platz. Entweder liegen
   sie doppelt auf der CD, oder Stamm und `\DOS` bleiben wie heute und nur die
   Teile 2 bis 8 kommen in den Ordner.
3. **SETUP** (`apps/task_setup.c`): Kopieren nach der Liste statt nach dem
   Verzeichnisbaum (`copy_disk`, `visit`), CD an der Liste statt an
   `\DISK2\SETUP.ID` erkennen (auch in `find_cd`), „Teil n“ in der Anzeige
   fällt weg. Der Weg über Disketten bleibt daneben bestehen.
4. **Feste Pfade**: die USB-Zeilen `\DISK5\DOS\SYSTEM` in der CONFIG.SYS der CD
   (build.sh) und die übrigen Stellen mit `\DISKn`.
5. **SYS von der CD** fände damit auch `BOXCODE.BIN` und die anderen Dateien
   späterer Disketten; der Hinweis „fehlt noch BOXCODE.BIN“ gälte dann nur
   noch für Diskette 1.

Zu prüfen: Start von CD in QEMU und 86Box (P3B-F, SCSI und IDE), Einrichten
und Aktualisieren, dazu der Weg über Diskette 1 mit CD und der über alle
Disketten.

#### 6.10: Video (begonnen)

Entscheidung des Nutzers (30.12.2026): „6.9 ist für audio. Video kommt 6.10“.
Begonnen am 31.12.2026: MPEG-1, die Medien-Bibliothek und der Medienplayer sind
fertig, ebenso DivX 3, AVI, AC-3 und die Vorschaubilder im Datei-Manager (Stand `docs/MEDIEN.md`). Daneben legt die 6.10 die
Grafikschnittstelle endgültig fest (Abschnitt „Trennung von Kernel und Subsystemen“, `docs/DDI.md`).

- **Zuerst die Medien-Bibliothek** (Entscheidung des Nutzers, 30.12.2026: „Ja,
  als Anfang der 6.10“; Gedanke wie QuickTime, viel kleiner): eine FAPI-Schicht
  über dem Codec-Dienst mit Öffnen, Abspielen, Anhalten, Springen und Bild in ein
  Fenster. PLAY, der Player und die Systemklänge nutzen sie, MCI für Win16 und
  später Win32 sind dünne Hüllen darüber; die 7.x übernimmt sie als FAPI32.
  Nicht darin: Effekte und frei steckbare Bausteine. Grundlage ist
  `apps/codstr.c`, das bis zur 6.9 in PLAY und `MEDIA.EXE` eingebunden war. Dabei
  anzupassen (am Code nachgesehen, 30.12.2026):
  1. Zeitstempel und Spurnummer je Stück im Dateileser (`codec/reader.h`),
     Takt nach dem Ton.
  2. Bildausgabe in `codec/codec.h` als eigener Aufruf mit eigener Struktur;
     `struct codec_req` hat kein Größenfeld, der Block sieht nicht, welche
     Fassung der Rufer kennt. Die heutigen Dekoder bleiben unverändert.
  3. Mehrere Ströme: `AV.COD` kann nur einen je geladenem Block (`CF_ONE`),
     `codstr.c` und `codblk.c` halten eine Datei je Programm in globalen
     Variablen.
  4. Lesen auf Vorrat in eigenem Thread, weil der Dateileser auf Platte oder
     Netz wartet. Je ein Thread für Lesen, Ton und Bild, nicht einer je
     Baustein (`docs/KERNEL-7X.md` „Ideen aus Haiku“).
  5. **Bildgenau** (Wunsch des Nutzers, 30.12.2026: „Schnitt, Frame genauer
     stop“): Die Schnittstelle sieht von Anfang an genaues Anhalten und Springen
     und das Einzelbild vor und zurück vor. Zeiten als ganze Zahl in der
     Zeitbasis der Datei (Zähler/Nenner, 29,97 Bilder/s gehen in ms nicht auf),
     dazu ein Index der Schlüsselbilder; hat die Datei keinen (`.MPG`), entsteht
     er beim Durchsehen. Springen heißt: zum Schlüsselbild davor und bis zum
     Ziel dekodieren, ohne zu zeigen. Ein Bild zurück kostet ebenso viel, wenn
     die letzten Bilder nicht aufgehoben sind.
  6. **Auf Erweiterung angelegt** (Vorgabe des Nutzers, 30.12.2026: „Den Unterbau
     definitiv auf Erweiterung anlegen. Lieber zu großzügig als zu klein“), Ziel
     ist die Postproduktion in der 7.x (unten). Jede Struktur trägt Größe und
     Fassung und hat Reserven, Unbekanntes wird gemeldet statt geraten.
     Vorgesehen (Vorschlag): beliebig viele Spuren, Längen und Zeiten mit 64 Bit,
     Bildraten als Bruch, Ton über 16 Bit und mit mehr als zwei
     Kanälen, Bildformate über 8 Bit 4:2:0 hinaus. Großzügig ist die
     Schnittstelle, nicht der Speicher: Die 6.x baut und lädt nur, was sie
     braucht, und lehnt den Rest sauber ab.
  7. **Timecode** schon in der 6.10 (Nutzer, 30.12.2026: „der ist mitunter beim
     Abspielen schon wichtig“). Einzelheiten als Vorschlag: Beginn aus der Datei
     lesen, wo sie ihn nennt (bei MPEG-1 im Kopf jeder Bildgruppe, samt Marke für
     Drop-Frame), sonst ab 00:00:00:00 zählen. Der Player zeigt wahlweise Zeit
     oder Timecode und springt nach Eingabe. Bei 29,97 Bildern/s auch Drop-Frame
     (es werden nur Nummern übersprungen, keine Bilder).
  8. **AC-3** kommt mit dem Video (Entscheidung des Nutzers, 30.12.2026); der
     Dekoder steckt in derselben FFmpeg-Quelle, das Mischen auf Stereo gibt es
     schon (`codec/pcmout.h`).
- **Vorschaubilder im Dateimanager** (Nutzer, 30.12.2026: „Vorschau passt noch
  zur 6.10“): ein Bild aus dem Video über die Medien-Bibliothek (Schlüsselbild
  suchen, eines dekodieren, verkleinern). Nur auf Anforderung oder im Leerlauf,
  in eigenem Thread und abbrechbar, damit WINFILE auf langsamen Rechnern und
  Netzlaufwerken nicht stockt. Fertig 31.12.2026: Feld unter dem
  Verzeichnisbaum, eigenes Hilfsprogramm statt Thread, die letzten acht Bilder
  nur im Speicher (`docs/MEDIEN.md` „Vorschaubilder“).
- **Schneiden und Export** gehören zusammen und in die 7.x (Nutzer,
  30.12.2026: „Das erwarte ich auch nicht von der 6“, „Export gehört auch
  dazu“); kein Auftrag. Ohne neu zu verdichten geht Schneiden nur an
  Schlüsselbildern; bildgenau und für den Export in ein anderes Format braucht
  es Verdichter. Die 6.10 hält dafür nur den Platz frei: Neben Dateileser und
  Dekoder sind Dateischreiber und Verdichter als weitere Modularten in der
  Anmeldung (`CODECS.INI`, Registry) und in den Schnittstellen vorgesehen,
  gebaut werden sie dort nicht. Patente und Lizenzen je Verdichter vorher klären.
- **Postproduktion** für Video und Audio ist als Ziel der 7.x vorgemerkt (Nutzer,
  30.12.2026: „Zumindest vormerken für 7.x“); kein Auftrag. Vom Nutzer genannt:
  Proxys (kleine Arbeitskopien) und MXF als Behälter für den Austausch beim
  Schnitt, OP1a und OP-Atom. Dazu als Vorschlag, noch nicht geprüft: DNxHD und
  Motion-JPEG als Schnittformate, eine Schnittliste, die das Original nie ändert,
  Austausch über EDL, Final-Cut-XML und zuletzt AAF.
- **MPEG-1** (`.MPG`): Dekoder aus `rmagic/` (PL_MPEG, Festkomma). Pentium II/233
  in 86Box 86 % mit Ton und Farbe bei 352×240 und 1.150 kbit/s
  (`docs/REELMAGIC.md` „Last“).
- **DivX 3** (MS-MPEG4 v3): libavcodec, wie bei `AV.COD`. Pentium II/233 grob
  65–80 % bei 352×288 und 25 Bildern/s, dazu rund 1,5 MB RAM – aus gezählten
  Befehlen geschätzt, nicht in 86Box gemessen. Über die Hälfte davon ist die
  IDCT, dort lohnt sich ein eigener Kern.
- Einbau als Dateileser und Dekoder im Codec-Dienst (`docs/CODEC.md`).
- **Umfang** (Vorschlag, der Nutzer stimmt „im Prinzip“ zu, 30.12.2026): Die
  6.10 bleibt bei den Formaten der Zeit. Weitere Kandidaten aus libavcodec sind
  Indeo; einzeln weder geprüft noch zugesagt. Cinepak, Video 1 und RLE sind da.
- **H.264/HEVC** und alles, was libavcodec sonst hergibt: seit 31.12.2026 in der
  6.10 (so gewünscht, Maßstab sind VMs), `docs/CODEC-AVV.md`; Module mit laufenden
  Patenten nur im eigenen Bau. Bis dahin galt: MKV, MP4 und MOV gehören in die 7.x. Idee des Nutzers:
  später „vielleicht als Backport“ für die 6.x, gedacht für VMs. Kein Auftrag;
  vorher Rechenzeit, Speicher und Patente klären.
- **Eigener Player** auf der Medien-Bibliothek, fest für die 6.10 eingeplant
  (entschieden am 31.12.2026, auch für die 7.x), seit 31.12.2026 da: `PLAYER.EXE`. Programm der Oberfläche über die FAPI, in der 7.x über FAPI32, beide aus
  gemeinsamen Quellen. Aufbau: Menüleiste, Bild, schmale Leiste unten (wie
  MPC-HC); im Vollbild blendet sich alles aus (wie IINA). Beide dienen nur als
  Anschauung, kein Code daraus. Die 6.10 bekommt eine schlanke Fassung für die
  alten Formate, die 7.x die große mit MKV, MP4 und MOV. Er ersetzt
  `MEDIA.EXE` (entschieden und umgesetzt am 31.12.2026): dafür spielt er auch
  Cinepak, Video 1, RLE, MIDI und Audio-CDs (`docs/MEDIEN.md`).
- **Falle**: Es gibt `.MPG` mit DivX 3 in der MPEG-1-Hülle, ohne Hinweis im Kopf
  und mit Bildern, die nicht an Paketgrenzen beginnen. Kennzeichen: keine
  Startcodes 000001B3h/00h im Strom E0h. Wo das nächste Bild anfängt, zeigt nur
  der Bitstand des Dekoders (hinter einem I-Bild 17 Bit Zusatzkopf, dann auf das
  Byte aufrunden). So geprüft an 10.211 Bildern (am PC).

#### VMware-Werkzeuge (6.10, erledigt)

Entschieden am 31.12.2026: erst die freie Maus, danach der Rest, beides in die
6.10. Umgesetzt am 31.12.2026: Uhrzeit vom Wirt, sauberes Ausschalten und
Neustarten, Text über die Zwischenablage in beide Richtungen, Auflösung nach dem
Fenster (`VMTOOLS.SYS`, `VMTOOLS.EXE`; Bedienung `docs/VMWARE.md` „Werkzeuge“,
Aufbau `docs/TREIBER.md` „VMware-Werkzeuge“). In Fusion ist alles bestätigt
bis auf die Uhr, die nur mit nachgebauter Gegenstelle in QEMU geprüft ist. Gemeinsame Ordner
(HGFS) wären ein eigenes Dateisystem und deutlich mehr Arbeit, sie sind nicht
dabei. Der Kern `drivers/chip/vmrpc.h` passt auch für die 7.x.

#### 6.10: DOS-Spiele im Fenster (umgesetzt 01.01.2027)

Entschieden am 31.12.2026: 320×200 mit 256 Farben (13h) und CGA laufen im
Fenster, alle anderen Modi bleiben im Vollbild. Aufbau, Messwerte und Grenzen
in `docs/DOSBOX.md` „Grafik im Fenster“. Einschätzung der übrigen Modi, falls
später jemand weitermacht:

**Modi:**

| Modus | Aufwand | Grund |
|---|---|---|
| 13h (320×200, 256 Farben) | leicht | linearer Schatten, keine Falle beim Zeichnen |
| CGA 4–6 | leicht | ebenso |
| EGA/VGA mit 16 Farben (0Dh–12h) | mittel bis schwer | geht, solange ein Programm je Ebene schreibt; Schreibmodi 1–3, Bitmaske und mehrere Ebenen zugleich brauchen die Latches (unten) |
| Mode X / Mode Y (DOOM) | schwer | Umstellen aus 13h und Latch-Kopien |
| SVGA über VESA | schwer | Modus und Palette stecken im BIOS der Karte, das dafür nachgebildet werden müsste |

**Latches**: Sie nachzubilden heißt, Zugriffe auf A0000h per Seitenfehler zu
fangen und den Befehl selbst auszuführen. Das wurde am 12.11.2026 für Boxen
hinten bewusst nicht gebaut, weil es je Byte eine Falle kostet und sich dort
nicht lohnte. Für Spiele im Fenster fällt die Abwägung anders aus, brauchbar
wäre es aber wohl nur auf schnellen Rechnern.

#### 6.11: aus der 7.x zu übernehmen (vorgemerkt)

Die 6.10 ist eingefroren. Was in der 7.x entsteht und in die 6.x passt, kommt mit der 6.11:

- **Auswerfen im Datei-Manager** (gewünscht am 02.01.2027, in der 7.x fertig): Menüpunkt für
  USB-Sticks, CDs und Wechselplatten. Den Kernelaufruf `DosEject` und den Befehl `EJECT` hat die
  6.x schon, es fehlt nur der Menüpunkt (Vorbild `EjectDrive` in `kernel7/winfile/wfcomman.c`).

#### 6.10: Einfrieren, Durchsicht, Freigabe

Festgelegt am 01.01.2027, in dieser Reihenfolge:

1. Die DOS-Spiele im Fenster sind die letzte Neuerung, danach wird die 6.10
   eingefroren.
2. Durchsicht des TCP/IP-Stacks (`net/`, `TCPIP.SYS`), der mit der 6.10 stark
   umgebaut wurde.
3. Großer Testlauf, dann Freigabe.

Danach entsteht Neues in der 7.x. Was nach 16 Bit passt, kommt als 6.11, 6.12 …
zurück (Schritt 6 „Gemeinsame Kerne für 6.x und 7.x“).

#### Trennung von Kernel und Subsystemen (6.8, vorgemerkt)

Entscheidung des Nutzers (22.12.2026): Als letzte größere Neuerung kommt
ab 6.7 oder 6.8 die Trennung von Kernel und Subsystemen in die 6.x, so
weit sie dort geht.

**Umfang für 6.8** (Entscheidung des Nutzers, 25.12.2026, „Punkte 1 bis
4“): 1. der ganze Code der DOS-Box nur bei Bedarf – erledigt 25.12.2026,
seit 27.12.2026 als eigene Datei `BOXCODE.BIN`
(`docs/BOXCODE-BEDARF.md`); 2. Win16- und OS/2-Sonderwege aus dem Kernel in
`WIN16.DLL` und `DOSCALLS.DLL` – erledigt 25.12.2026 (`docs/KERNEL.md`
„SEG_GPHND“, `docs/OS2-1X.md`); 3. Programmstart über eine Tabelle der
Programmarten – erledigt 25.12.2026 (`docs/KERNEL.md` „Programmarten“);
4. Schnittstellen zu Konsole und Oberfläche festgeschrieben – erledigt
25.12.2026 (`docs/DDI.md` „Konsole und Oberfläche“, `tools/abicheck.py`).
Nicht für 6.8: NE-Lader und Konsole aus dem Kernel, eigenes Gate.

- **Ausgangslage**: FAPI, OS/2-1.x-Schicht und DOS-Box stehen schon
  gleichrangig auf dem Kernel, die Subsysteme rufen ihn über die Namen
  der nativen API (`docs/NATIVE-API-6X.md`). Was noch vom 7.x-Modell
  abweicht, steht in `docs/SUBSYSTEME-6X.md`.
- `fork()`/Copy-on-Write bleibt 7.x.
- **Ausnahme Win16**: Win16 und GUI bleiben ein Prozess wie unter
  Windows 3.1, mit Rücksicht auf die schwachen Prozessoren der Zeit.
  Daran ändert `WIN16.DLL` nichts: ein eigenes Modul, aber im selben
  Prozess.

**Erledigt 29.12.2026**: gebaut, gemessen und nach Entscheidung des Nutzers
ausgeschaltet in die **6.9** übernommen, mit einem Haken je Programm wie bei
NT (Aufbau, Messwerte, Grenzen: `docs/ZWEI-PROZESSE.md`). Eine eigene
Version 6.99 gibt es damit nicht. Der Rahmen, wie er vorher feststand:

**Versuchsversion 6.99: „Win16 und GUI getrennt“** (Machbarkeitsnachweis,
Idee des Nutzers, 22.12.2026; erst für 6.7/6.8 vorgemerkt, am selben Tag
als eigene Version 6.99 weit hinter die regulären gelegt, damit sich die
Trennung der GUI dort frei ausprobieren lässt): Auf Pentium und
Pentium II, eventuell auch auf dem 486, könnte auch diese Trennung
tragen. NT 3.51 hielt Fenster und Zeichnen ebenfalls in einem eigenen
Prozess. Rahmen:

- **Versuch, keine reguläre Freigabe**: 6.7 und 6.8 hängen nicht davon
  ab. Vorschlag, noch nicht entschieden: eigener Zweig `6.99`, damit
  `main` stabil bleibt.
- **Versionsnummer**: `FAPI_VERSION` rechnet Neben * 10 in ein Byte
  (build.sh), das reicht nur bis 6.25. Aus 6.99 würde 63DEh statt einer
  6.x – vor dem ersten Bau die Rechnung dafür anpassen.
- **Abschaltbar**: Standard bleibt der gemeinsame Prozess, die
  getrennte Fassung ist eine wählbare Variante.
- **Aufbau** (Vorschlag, 24.12.2026): 6.99 legt die `WIN16.DLL` der 6.8 in
  einen eigenen Prozess. Der Schnitt in 6.8 ist damit die Vorarbeit.
- **Geteilter Grafiktreiber**: war hier vorgesehen (27.12.2026), kommt
  seit der Entscheidung des Nutzers vom 28.12.2026 schon in die **6.9**, zuerst
  für Matrox. Umgesetzt und gemessen: `docs/DDI.md` „Zweiteilige
  Grafiktreiber“. Zweck ist eine gemeinsame Treiberschnittstelle mit der 7.x.
  S3, Cirrus, ATI Mach64 und Tseng W32 folgten am 29.12.2026 (Entscheidung
  des Nutzers), danach die älteren S3 und 3dfx. Endgültig festgelegt wird die
  Schnittstelle in der **6.10** (Nutzer, 29.12.2026), ohne die Trennung von
  GUI und Win16: darüber entscheidet erst der Versuch 6.99. Vor der 6.10
  build.sh anpassen, es nimmt in `VERSION` nur einstellige Nebenversionen.
- **Mindest-RAM** (Entscheidung des Nutzers, 24.12.2026): Das Setup sperrt
  unter dem Mindestwert, ein installiertes System startet mit Warnung
  weiter. Wert erst nach der Messung (`docs/KERNEL-7X.md`
  „Mindestrechner“).
- **Messen** auf 486, Pentium und Pentium II in 86Box gegen den
  gemeinsamen Prozess: Tempo, dazu der Speicherbedarf. Zu klären ist, was
  der Wechsel über die Prozessgrenze kostet und ob es reicht,
  Zeichenaufrufe zu sammeln und gebündelt zu übergeben.
- **Nutzen auch ohne Übernahme**: 7.0 bekommt genau diesen Aufbau (WOW,
  USER/GDI in Ring 3, `docs/GRAFIK-7X.md`); die Messwerte liegen dann
  vorher vor.
- **Übernahme**: Funktioniert die Trennung gut, kann sie in eine 6.8
  oder ähnliche reguläre Version einfließen (Nutzer, 22.12.2026); er
  entscheidet das nach den Messungen. Was dafür zu bauen wäre: `docs/GUI-NATIV.md` „Vorgemerkt für
  6.99“.

#### Punkt auf dem I: Pixelreste

Erledigt (24.12.2026): Die letzten pixelgenauen Abweichungen gegenüber
Windows 3.1 in den GDI-Tests (zuletzt Ellipsen mit breitem Stift in
R_GDI, Bögen mit breitem Stift) sind behoben, alle 12 Reihen 0 ungeklärt –
`docs/WIN16-TEST.md` „Ringe“, „Bögen“.

Dazu kosmetische Reste aus Office 4.3c (Entscheidung des Nutzers,
15.12.2026), die ebenfalls kein Programm behindern:

- **Makro-Dialog in Excel 5 ohne Vorauswahl**: erledigt (24.12.2026).
  Vorgewählt wird das Makro, in dem die Schreibmarke steht, wie unter
  Windows 3.11. Der Dialog war nicht aktiv, und nach dem Schließen
  gingen die Tasten verloren – so blieb die Schreibmarke stehen
  (`docs/WIN16-TEST.md` „Verst“).
- **Graph 5**: Achse (90 statt 100) erledigt (24.12.2026, Schrifthöhen
  wie Windows, `docs/WIN16-TEST.md` „Maße der Schriften“), ebenso die
  Druckerschrift „Courier 3“. Typname („Diagramm“ statt „Chart“)
  geklärt: dem Testabbild fehlte die Zeile `gra=` in der WIN.INI, die
  das Office-Setup einträgt (`docs/GUI-WIN16.md` „Graph 5: Typname“).

### 6. AT-DOS 7.0

Erst wenn die Schritte 1–5 durch sind. 7.0 soll vor allem unter QEMU
und modernen VMs laufen; die alte Hardware ist dafür zu schwach.

#### Etappen der 7.0 und danach

Entschieden am 01.01.2027. Gestrichen ist nichts, die gesammelten Punkte haben
nur eine Reihenfolge; ein Baubeginn ist das nicht. Die Etappen sind interne
Ziele: Veröffentlicht wird eine 7.0, sobald alle vier erreicht sind. Bis dahin
gibt es nur den laufenden Build `latest`.

| Etappe | Ziel | Inhalt |
|---|---|---|
| **1** | ein rundes System für VMs | alles, was die 6.10 im Alltag kann, auf dem 32-Bit-Kernel |
| **2** | schneller, Grundlagen fertig | mehrere Prozessorkerne, Grundlagen für Win32, Dekodieren mit mehreren Kernen, Grafikkarte nutzen |
| **3** | Windows-Programme | Win32: erst kleine Programme, dann Office 95 als Prüfstein; nach den ersten Win32-Programmen auch Win16 (WOW) |
| **4** | Dienste | Index-Dienst und Datenbank-Schnittstelle |
| **Nach der 7.0** | – | POSIX und X-Server, OS/2-Programme, Encodieren und Videoschnitt, mehrere Benutzer mit eigener Sitzung |

**Etappe 1 ist erreicht**, wenn der laufende Stand die 6.10 in einer VM ersetzen
kann, ohne dass etwas fehlt – außer Windows- und OS/2-Programmen. Wer Win16- oder
Win32s-Programme braucht (etwa Office 4.3), bleibt bis zum Ende der Etappe 3 bei
der 6.10. Textprogramme für OS/2 1.x laufen auch nach der 7.0 vorerst nur dort.

**Regel** (entschieden am 02.01.2027): Vor Win32 (Etappe 3) kommt alles, was zu den
Grundlagen gehört und vorher günstiger zu machen ist. Die Punkte stehen in Etappe 2 unter
„Grundlagen“; Index-Dienst, Anmeldung und `fork` für POSIX selbst kommen später.

Zuordnung der gesammelten Punkte (jederzeit änderbar):

- **Etappe 1**
  - gemeinsamer TCP/IP-Kern (damit IPv6, Firewall, Fensterskalierung, SACK) und
    gemeinsame Dateisysteme (unten „Gemeinsame Kerne“ 1 und 2), dieselben Tests
    für beide Linien (5)
  - `VMXNET3` (fertig 02.01.2027, samt Fensterskalierung im Stapel der 7.x), dazu die übrigen Treiber, denen nur die Hülle fehlt
  - der neue Medienplayer samt Medien-Bibliothek (3), auch MKV, MP4 und MOV
  - DOS-Spiele im Fenster
  - einfache Bildausgabe auf der VirtIO-Grafikkarte von Proxmox und QEMU: **schon
    da**, über deren VGA-Teil (`virtio-vga`, in Proxmox „VirtIO-GPU“); es fehlt nur
    die Karte ohne VGA-Teil (`docs/KERNEL7-START.md`)
  - die FAPI-Programme der 6.x und was sonst gegenüber der 6.x fehlt: Liste in
    `docs/KERNEL7-START.md` „Was gegenüber der 6.9 fehlt“
  - im Kernel nur **vorbereitet**, nicht gebaut: mehrere Prozessorkerne, die kleine
    HAL, mehrere Benutzer (`docs/KERNEL-7X.md` „POSIX und MultiUser“) und Änderungsmeldungen
    für Dateien, auch für einen ganzen Datenträger (braucht der Index-Dienst)
- **Etappe 2**
  - mehrere Prozessorkerne (SMP, Einzelheiten unten), dazu die kleine HAL, soweit
    sie dafür nötig ist
  - Dekodieren mit mehreren Kernen (Anlass: HEVC in UHD)
  - Grafikkarte nutzen: 3D in VMware, Beschleunigung mit VirtIO-GPU; dazu die
    gemeinsamen Kerne der Grafikkarten (4)
  - **Grundlagen** vor Win32, am Code geprüft am 02.01.2027: nichts davon gibt es in der
    7.x schon. Begründung je Punkt: `docs/KERNEL-7X.md` „Was Wine vom Kernel braucht“
    - Speicher: Dateien in den Speicher einblenden (heute nur Programmcode, aus demselben
      Cache), Speicher, den sich Programme teilen, Verweiszähler je Seite (damit auch
      Kopieren beim Schreiben), Bereiche nur reservieren, Auslagern auf Platte,
      Obergrenzen je Programm
    - Programme: FS-Basis je Thread, Ausnahmen an das Programm selbst, Handles übergeben,
      Speicher und Threads eines anderen Programms erreichen
    - benannte Objekte in einem Baum (heute haben nur Anschlüsse einen Namen)
    - Änderungsmeldungen für Dateien und ganze Datenträger
    - Benutzer und Rechte im Kernel (`docs/KERNEL-7X.md` „POSIX und MultiUser“), ohne
      Anmeldung und eigene Sitzungen
    - Registrierungsdienst mit REG und REGEDIT (`docs/REGISTRY.md`); die 7.x nimmt bisher
      INI-Dateien. Er ist ein Programm, gehört aber vor die Win32-Einstellungen
- **Etappe 3**
  - Win32-Kern von uns, große DLLs aus Wine 12 (unten), PE-Lader
  - Systemverzeichnis `\DOS\SYSTEM32`
  - WOW für Win16-Programme, nach den ersten Win32-Programmen, weil es auf Win32
    aufsetzt (`docs/KERNEL-7X.md` „Win16 und DOS-Box“); dabei die Win16-Module als
    eigene DLLs neu ansehen (unten „Vorgemerkt“)
- **Etappe 4**
  - **Index-Dienst** nach der Idee von Haiku (gewünscht am 01.01.2027): Suche über
    Name, Größe, Zeit und Dateiattribute, eigener Dienst neben dem Dateisystem,
    abschaltbar, auf dem 486 aus. Entwurf: `docs/KERNEL-7X.md` „Ideen aus Haiku“ 3
  - **Datenbank-Schnittstelle**: eigene, schlanke Aufrufe statt ODBC; zuerst
    SQLite, danach PostgreSQL und MariaDB, nur als Client. So geschnitten, dass
    die 6.x sie später übernehmen kann. Ob der Index-Dienst SQLite benutzt, ist offen
- **Nach der 7.0**
  - POSIX-Subsystem, zusammen damit der X-Server (`docs/GRAFIK-7X.md`)
  - OS/2-Programme
  - Encodieren, Schneiden und Export, Postproduktion (Schritt 5 „6.10: Video“)
  - mehrere Benutzer mit eigener Sitzung der Oberfläche

Schon da sind 32-Bit-Kernel, UEFI-Start, ELF und der Anzeigedienst
(`docs/KERNEL7-START.md`).

#### Vorgaben und Einzelheiten

- **Mindestens ein 486** (Entscheidung des Nutzers, 24.12.2026), auch für
  den Compiler; Mindest-RAM nach Messung: `docs/KERNEL-7X.md`
  „Mindestrechner“, `docs/BUILD-32.md` „Zielprozessor“.
- **Win32-Kern von uns** (KERNEL32, USER32, GDI32), große DLLs aus Wine 12
  auf stärkeren Rechnern (Entscheidung des Nutzers, 24.12.2026):
  `docs/KERNEL-7X.md` „Schichten der Programmierschnittstellen“.
- **32-Bit-Kernel**, `klock` ganz weg, Win32 (`docs/BUILD-32.md`,
  `docs/LEITLINIEN.md`).
- **WOW**: Win16-Programme als eigene Prozesse wie unter Windows NT;
  in 6.x bleiben GUI und Win16 ein Prozess wie in Windows 3.1 (getrennt
  dort nur als abschaltbarer Versuch, Schritt 5).
- **UEFI-Start**, weil neue Rechner und VMs kein BIOS (CSM) mehr
  haben.
- **Kleine HAL** (Hardware-Abstraktionsschicht), Idee, noch kein
  Konzept.
- Systemverzeichnis `\DOS\SYSTEM32` (`docs/SYSTEM-DATEN.md`).
- **ELF** als natives Format, Subsysteme und Treiber wie unten unter
  „Nach 6.x“.
- **Grafik ohne Kernel-GUI**, Anzeigedienst, X11, Zielplattformen:
  `docs/GRAFIK-7X.md`; Anforderungen an den Kernel für gleichrangige
  Subsysteme (auch POSIX): `docs/KERNEL-7X.md`.
- **Treiber**: zuerst VirtIO, AHCI, NVMe und xHCI, dann Intel PRO/1000
  und HD Audio (`docs/KERNEL-7X.md` „Reihenfolge der Treiber“).
- **Mehrere Prozessorkerne (SMP)**: fest vorgesehen (entschieden am
  01.01.2027), gebaut in Etappe 2, im Kernel vorbereitet schon in Etappe 1;
  noch kein Baubeginn. Betrifft Scheduler, Sperren, Interrupts und Treiber.
  - Zuerst prüfen, wie weit der vorhandene 7.x-Kernel dafür taugt. Bekannt
    ist: er arbeitet mit dem 8259A und schaltet den lokalen APIC beim
    UEFI-Start ab (`kernel7/`, `docs/KERNEL7-START.md`); SMP braucht
    den APIC.
  - Rechner mit einem Kern laufen weiter, ab dem 486 und ohne APIC.
  - Rückport in die 6.x: nur eine Idee, nicht fest. Vorschlag dazu,
    ungeprüft: dort höchstens weitere Kerne als reine Rechenhelfer (etwa
    für den Videodekoder), kein volles SMP.

- **Encodieren** (Bild und Ton verdichten, Dateien schreiben): feste Vorgabe für die
  7.x (01.01.2027). Welche Verdichter, ist offen; Patente und Lizenzen je
  Verdichter vorher klären. Den Platz in den Schnittstellen hält die 6.10 frei
  (Schritt 5 „6.10: Video“, „Schneiden und Export“).

#### Gemeinsame Kerne für 6.x und 7.x

Festgelegt am 01.01.2027; Beginn, sobald die 7.x nach der 6.10 weitergeht. Schon
gemeinsam sind viele Kartenkerne (`drivers/chip/`, `docs/TREIBERKERN.md`) und
die Codec-Schnittstelle. Weiter in dieser Reihenfolge:

1. **TCP/IP**: heute zwei Stacks, `net/` in der 6.x und `kernel7/net/` in der 7.x.
   Der 7.x fehlen IPv6, Firewall, Fensterskalierung und SACK.
2. **Dateisysteme** (HPFS, ext, NTFS und weitere).
3. **Medienplayer und Medien-Bibliothek**: erledigt am 02.01.2027, beide Linien
   bauen dieselben Quellen (`docs/KERNEL7-START.md` „Medienplayer und Filme im
   Fenster“). Offen in der 7.x: Vorschaubilder, `CTLCODEC`.
4. **Grafikkarten**, soweit sie noch keinen gemeinsamen Kern haben.
5. **Tests**: dieselben Prüfungen für beide Linien.

Getrennt bleiben Kernel, Speicherverwaltung und der Unterbau der Oberfläche.

Was das für TCP/IP und die Dateisysteme heißt (Einschätzung nach Blick in den
Code, noch kein Entwurf): Gemeinsam werden kann die Logik – Köpfe, Zustände,
Zeitgeber, Staukontrolle, SACK, Firewall-Regeln bzw. die Strukturen auf der
Platte. Puffer, Sperren, Warten und die Anbindung an Programme bleiben je Linie
eine Hülle: Die 6.x arbeitet mit Ringen in 64-KB-Segmenten und einem Nachlauf,
der nie schläft, die 7.x direkt im Puffer der Karte mit eigenem Thread. Grenze in
der 6.x ist die Größe: `TCPIP.SYS` belegt 61,4 von 64 KB, ein gemeinsamer Kern
darf dort also nicht wachsen, und jeder Schritt wird in beiden Linien gemessen.

Was sich aus 7.0 verwerten lässt, wird nach 6.x zurückportiert; 7.0
wird deshalb so geschnitten, dass Schnittstellen und Werkzeuge auch mit
16 Bit/Watcom gehen.

## Nach 6.x: Versionsschema und Richtung

Entscheidung des Nutzers (17.12.2026, grob, als Richtung gemeint).
**Hauptversion = neuer Unterbau, Unterversion = weitere Win32-Stufen.**
Die 7.0 selbst entsteht in den vier Etappen aus Schritt 6.
Endziel der AT-DOS-Linie ist ein Win32 auf dem Niveau von Windows 10
(Programme wie ein aktueller Firefox).

| Linie | Unterbau | Win32-Niveau |
|---|---|---|
| 7.x | 32-Bit-Kernel, UEFI, WOW für Win16 | NT 4 / 2000 bis XP |
| 8.x | x64, WOW64 | NT 6 (Vista/7) |
| 9.x | – | Windows 10 (Endziel) |

**Ausführbares Format (7.x/8.x)**: ELF ist das native Format (ELF32,
ELF64) mit der vollen GNU-Kette (GCC, binutils, gdb). Gemeinsamer
C-Code, der nach 6.x zurückportiert wird, bleibt Watcom-tauglich. Jedes
Subsystem lädt sein eigenes Format:

| Subsystem | Format |
|---|---|
| Win32 | PE |
| WOW (Win16) | NE |
| AT-DOS 16 (FAPI) | FX 2 |
| DOS-Box | MZ/COM |
| OS/2 (optional) | LX |

**Start**: über UEFI ein kleiner PE-Startlader wie der EFI-Stub von
Linux; beim BIOS-Start bleibt der eigene Bootblock.

**Treiber**: eine stabile, versionierte DDI je Klasse – Grafik, Drucker,
Platte, Netz (`docs/DDI.md`, Grafik-DDI 1.0 steht). Die DDI-Aufträge
gehen 1:1 nach 32 Bit.

**Grafik und Subsysteme** (Entscheidung des Nutzers, 19.12.2026):
Subsysteme gleichrangig wie bei NT, Win32 nicht Pflicht-Unterbau; USER/
GDI in Ring 3 wie NT 3.51, im Kernel nur der Miniport der Grafik-DDI;
neutraler Anzeigedienst, darauf Win32 und ein X-Server (kein Wayland);
Ziele Proxmox/QEMU und P3B-F mit Matrox Millennium in 86Box –
`docs/GRAFIK-7X.md`.

## Vorgemerkt, ohne festen Schritt

- **SETUP mit Dateisystemauswahl wie NT 3.51** (Entscheidung des
  Nutzers, 17.12.2026): bestehendes Dateisystem beibehalten oder ein
  anderes wählen, für alle unterstützten Dateisysteme außer exFAT
  (Patente, frühestens 2028, `docs/EXFAT-BOOT.md`). Wird im Zuge des
  Starts von ext2/ext3 umgesetzt (`docs/EXT-SCHREIBEN.md`).

- **Eingebaute Win16-Module als eigene DLLs herauslösen** (Entscheidung
  des Nutzers, 15.12.2026: erst Erfahrung sammeln, später herauslösen,
  wenn die Schicht gut läuft). Gemeint sind COMMDLG, SHELL, VER,
  LZEXPAND, DDEML, TOOLHELP, MMSYSTEM, OLECLI/OLESVR, WINSOCK und WING,
  die heute im GUI.EXE stecken; KERNEL, USER, GDI, KEYBOARD und die
  Treiber bleiben eingebaut. Gewinn: Setups sehen echte Dateien, und
  der Speicher wird nur belegt, solange ein Programm das Modul braucht
  (vorher messen, Schritt 2). Aufwand: eine innere Schnittstelle zur
  GUI (z. B. COMMDLG ruft den Dialog-Manager), ein zweiter Bauweg, auf
  5.x ebenso. Eine Datei mit niedriger Version dürfte ein Setup durch
  das Microsoft-Original ersetzen. Bis dahin melden sich eingebaute
  Module im Systemverzeichnis mit Größe 0 und Version 3.11
  (`bmod_sys`, `docs/GUI-WIN16.md`). Mit WOW in 7.0 neu ansehen. Mit
  `WIN16.DLL` in 6.8 ist zu klären, ob sie dort mit hineinkommen oder
  einzeln bleiben.
