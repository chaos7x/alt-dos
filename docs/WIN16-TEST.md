# Testreihe für die Win16-API (Konzept 11.12.2026, Stand 17.12.2026)

Frage des Nutzers (11.12.2026): „Gibt es eigentlich ein Test-Tool, ob wir
die Win16-API überhaupt fehlerfrei eingebaut haben?“ – Antwort: Nein.
Microsoft hat für Windows 3.x nie eine Konformitätsreihe herausgegeben,
die Tests von Wine (`winetest`, ab 2002) prüfen fast nur Win32, und das
frühe Wine (1993–2002) hatte unter `libtest` nur Vorführprogramme ohne
Sollwerte. Brauchbar vom frühen Wine sind die Exportlisten
(`.spec`-Dateien). Die Sollwerte müssen von echtem Windows 3.1 kommen.

Dieses Dokument plant die Testreihe (freigegeben 11.12.2026).

`XW_TEST.EXE` (`gui/demo/xw_test.c`, 29.12.2026) gehört nicht zur Reihe:
es misst und prüft den Übergang zu getrennten Win16-Programmen
(`docs/ZWEI-PROZESSE.md`).

Was man für einen Lauf braucht (Windows 3.1, 86Box, woher die ROMs kommen),
steht kurz in `tests/durchsicht/README.md`.

## Was es schon gibt

- `\DEMO\W16TEST.EXE` (`gui/demo/w16test.c`, ~1.300 Zeilen): Funktions-
  prüfung der Ergänzungen seit „Win16 nach Wine“ (Selektoren, große
  Blöcke, Profile, Metadateien, Pfade, DDEML, TOOLHELP, WINSOCK, Drucken,
  DIB, Scrollen …), schreibt `W16TEST.TXT` mit „OK“/„FEHLER“, zuletzt
  148 OK. Grenzen:
  - Die Sollwerte hat AT-DOS selbst festgelegt, nicht Windows. Beispiel:
    „fremder Speicher abgelehnt“ (`SetSelectorBase(s, 10000h)` muss 0
    liefern) – Windows 3.1 setzt die Basis ohne Prüfung. Das ist eine
    gewollte Abweichung, aber der Test sagt nicht, dass es eine ist.
  - Es bindet Funktionen von Windows 95 (FindFirstFile, RegCreateKey,
    DrawEdge, MapSL …) fest ein – unter echtem Windows 3.1 lädt es gar
    nicht. Ein Gegenlauf ist so unmöglich.
- `SET GUITRACE=2`: Spur jedes Imports mit Rückgabe im GUI.LOG
  (`docs/GUI-WIN16.md`), F10 Fensterliste, F11 Vollspur.
- `gui/ordinals.txt` + `tools/mkexp.py`: Exporttabellen; `tools/w16imp.py`
  liest Importe aus OMF-Objekten.
- Abgleich mit den Specs von Wine (Stand 28.02.2002) am 07.12.2026
  („Win16 nach Wine“): damals 965 von 1213 Ordinalzahlen umgesetzt.

## Stand heute (gemessen 17.12.2026, main 982b679)

Kurz: **Vom Windows-3.1-SDK fehlt nichts, was ein Programm braucht, und
alle Messreihen außer den Bildpunkt-Sonderfällen stimmen mit Windows 3.1
überein.** Die Zahl „fehlt“ unten liest sich schlimmer, als sie ist: sie
zählt Exporte, die nur Windows selbst intern benutzt.

### Abdeckung (`tools/w16cov.py`)

Spalte SDK = Exporte der Importbibliotheken des Windows-3.1-SDK (über
Open Watcom), „Konst“ = umgesetzt, liefert aber einen festen Wert
(gewollt, z. B. GetVersion, GetCaretBlinkTime, leere Hilfen wie
EnableDos), Wine = echte Funktionen in wine-20020228.

| Modul | SDK | umgesetzt | davon Konst | fehlt | Wine echt | umgesetzt |
|---|---:|---:|---:|---:|---:|---:|
| KERNEL | 237 | 212 | 17 | 25 | 346 | 243 |
| USER | 411 | 390 | 9 | 21 | 459 | 427 |
| GDI | 283 | 248 | 0 | 35 | 299 | 275 |
| MMSYSTEM | 133 | 133 | 4 | 0 | 163 | 160 |
| WINSOCK | 48 | 47 | 0 | 1 | 48 | 48 |
| OLECLI | 55 | 47 | 0 | 8 | 12 | 12 |
| DDEML | 38 | 27 | 0 | 11 | 27 | 27 |
| TOOLHELP | 35 | 32 | 0 | 3 | 32 | 29 |
| COMMDLG | 26 | 19 | 0 | 7 | 20 | 19 |
| SHELL | 26 | 21 | 0 | 5 | 25 | 22 |
| KEYBOARD, SOUND, LZEXPAND, OLESVR, VER, WIN87EM | 72 | 70 | 8 | 2 | 61 | 61 |
| STRESS | 11 | 0 | 0 | 11 | 11 | 0 |
| DISPLAY, MOUSE, SYSTEM, WING | – | – | – | – | 29 | 29 |
| **Summe** | **1375** | **1246** | **38** | **129** | **1532** | **1352** |

Was unter „fehlt“ steht (129):

- **Gerätetreiber-Innenleben** (GDI 35): `DM*` (die eingebauten Hilfen
  für Druckertreiber, `DMBITBLT` …), `ENGINE*` (TrueType-Maschine für
  Treiber), Spooler-Interna (`SpoolFile`, `QueryJob`), `ShrinkGDIHeap`.
  Programme rufen sie nicht; AT-DOS hat eigene Treiber.
- **Interna von KERNEL/USER** (46, darunter die wenigen Lücken unten):
  WinOldAp-Haken für DOS-Fenster, Debugger-Haken (`RegisterPtrace`, `CVWBreak`), `InitTask1`, `BuildPDB`,
  `EMSCopy`, `HARDWARE_EVENT`, alte Namen wie `OldExitWindows`.
- **Fensterprozeduren und WEP** der DLLs (DDEML, COMMDLG, SHELL,
  LZEXPAND, WINSOCK): Einsprünge, die nur die DLL selbst benutzt.
- **STRESS.DLL** (11): Prüfhilfe des SDK, nimmt Programmen absichtlich
  Speicher weg; für Anwender ohne Nutzen.
- **Bewusst ausgelassen**: KERNEL `CallProcInstance` (nur mit
  Registerübergabe aus Windows selbst), USER `GetNextQueueWindow`.

Die „wenigen echten Lücken“ von hier (OpenPathName, LockInput, ClassFirst,
AboutDlgProc, acht OLECLI-Funktionen …) sind seit 27.12.2026 geschlossen,
ebenso alles, was bis dahin nur eine Konstante lieferte und von
Programmen gerufen wird: Abschnitt „Lücken bis zur 6.8“. Stand seitdem:
1.262 von 1.375 SDK-Exporten, 36 davon konstant.

Gegenüber dem 11.12. kaum Bewegung in den Zahlen (1.241 → 1.242), weil
die Arbeit seitdem im Verhalten lag, nicht in neuen Namen. Dazu kamen
Module, die nicht im Windows-3.1-SDK stehen und deshalb in der Tabelle
fehlen: **OLE 2** eingebaut (`OLE2` 75 Exporte, `COMPOBJ` 32, `STORAGE`
7, `OLE2DISP` 106, `OLE2NLS` 8, `TYPELIB` 6, Zahlen aus
`gui/ordinals.txt`), dazu WINHELP.EXE (`docs/WINHELP.md`) und
Multimedia (`docs/MULTIMEDIA.md`, seit 18.12.2026 auch `MSVIDEO` mit 27
Exporten).

### Verhalten: Vergleich mit Windows 3.1 (`tools/w16cmp.py`)

AT-DOS-Lauf in QEMU (`-m 16`, `atdos-hd.img`, `build/w16ref.img` als A:,
`GUI A:\RUNALL /X`, knapp zwei Minuten), verglichen mit den Sollwerten
aus WfW 3.11 in `tests/win16/soll/`. „frei/gewollt“ = Abweichung mit
Begründung in `tests/win16/abweich.txt`.

| Messreihe | Inhalt | gleich | frei/gewollt | ungeklärt |
|---|---|---:|---:|---:|
| R_KRNL | Atome, Speicher, Profile, Dateien, Module, TOOLHELP | 259 | 2 | 0 |
| R_USER | Fenster, Klassen, Tastatur, Menüs, Symbole | 337 | 9 | 0 |
| R_MSG | Nachrichtenfolgen (Fokus, Capture, MDI, Fensterlage) | 404 | 26 | 0 |
| R_CTL | Standardsteuerelemente | 553 | 35 | 0 |
| R_DLG | Dialog-Manager | 222 | 1 | 0 |
| R_GDI | Zeichnen pixelgenau | 3.060 | 8 | 0 |
| R_TXT | Text und Schriften | 606 | 12 | 0 |
| R_MF | Metadateien | 312 | 1 | 0 |
| R_PRN | Drucker-DCs | 129 | 3 | 0 |
| R_PAL | Paletten (16 Farben) | 144 | 1 | 0 |
| R_IPC | Zwischenablage, Haken, DDE, DDEML, Registrierung | 323 | 1 | 0 |
| R_DISP | OLE-Automatisierung | 1.446 | 8 | 0 |
| R_GAP | Restliche Lücken (mit Arial, 27.12.2026) | 353 | 22 | 0 |
| R_GD2 | GDI, zweite Reihe: Stifte, Abbildung, Füllen, Vielecke, Regionen, SaveDC, Paletten, große Metadateien (30.12.2026) | 321 | 11 | 0 |
| R_US2 | USER, zweite Reihe: Menüs, Textfelder, Listen, Knöpfe, Fenster, Bildlauf, Meldungsfenster (30.12.2026) | 315 | 1 | 0 |
| R_KR2 | KERNEL, zweite Reihe: globaler Speicher, Dateien, OpenFile, Suche, INT 21h, lokale Halde, Zwischenablage (30.12.2026) | 160 | 5 | 0 |
| R_PR2 | Standarddialoge, Druckdialog, Druckaufträge, TrueType-Testschrift `R_ZUS.TTF` aus `tools/mkttf.py` (31.12.2026) | 300 | 38 | 0 |
| R_OL2 | OLE 2: Verbunddateien, Medien, Bildspeicher, Benachrichtigungen, Moniker, Datum (31.12.2026) | 414 | 18 | 0 |
| R_MM | Multimedia: mmio, WAV, MIDI, Zeitgeber, MCI als Text und als Befehl (31.12.2026) | 399 | 97 | 0 |
| R_STG | OLE 2: Verbunddateien, Registrierung (Soll seit 31.12.2026) | 150 | 3 | 0 |
| R_LIB | Startcode und Ende von DLLs (LibEntry, WEP), Nummern, Ressourcen, Klassen | 28 | 0 | 0 |
| R_WAIT | Was WaitMessage weckt, TaskSwitch, Fokus neben einem aktiven fremden Programm, Zeitgeber | 52 | 0 | 0 |
| **Summe** | | **10.261** | **302** | **0** |

Die letzten 20 ungeklärten Werte (Ellipsen mit breitem Stift) sind seit
24.12.2026 erledigt (Abschnitte „Ringe“ und „Bögen“ unter „Stand Stufe 4“).
Nicht im Lauf oben, weil sie einen eigenen Aufbau brauchen:
R_PAL8 (256 Farben, zuletzt 5 gewollt, 0 ungeklärt), R_OLE/
R_OLESV (OLE 2, Teile 1–8 wie WfW 3.11) und R_TLB (Typbibliotheken,
0 ungeklärt); `w16cmp.py` meldet für R_PAL8 deshalb „kein
Ist-Protokoll“.

Dazu die Prüfsteine mit echten Programmen (Teil C, `docs/GUI-WIN16.md`):
Office 4.3c mit OLE 2 In-Place, VBA in Excel 5 ohne Microsofts DLLs,
Access 2.0, PowerPoint, die WfW-Beigaben und die Shareware-Liste.

### Erste Messung (11.12.2026, main e6c6e92, ersetzt)

Am ersten Tag der Testreihe zählte `mkexp.py` gegen die 16-Bit-Specs von
wine-20020228 (alle Ordinalzahlen einschließlich Wines eigener
Stummel): 1.393 von 2.036 Ordinalzahlen vorhanden, 171 „fehlten“ – fast
alle Windows-95-/98-Erweiterungen (Win32-Thunks, BiDi, `SetLayout`).
Ergebnis damals wie heute: **Der Umfang ist da; die Frage war, ob sich
die Funktionen wie Windows 3.1 verhalten.** Das beantworten seitdem die
Messreihen oben.

## Drei Werkzeuge

### A. Abdeckung (`tools/w16cov.py`, klein)

- Liest `gui/ordinals.txt` und die erzeugte `exp_all.h`, vergleicht mit
  einer Liste der Windows-3.1-Exporte. Quelle der Liste: die Specs von
  wine-20020228 (X11, GPL-verträglich), beim Bauen nicht nötig – die
  Liste wird einmal als `tools/w16exports.txt` (Modul, Nummer, Name,
  Kennzeichen 3.1/95/BiDi/Stummel) abgelegt. Namen und Nummern sind
  Schnittstellenangaben, kein Code.
- Zweite Betriebsart: **Importe echter Programme**. `w16cov.py --ne
  DATEI…` liest die Import-Tabellen von NE-EXE/-DLL (Modulverweise +
  Ordinal-/Namensimporte) und meldet, welche davon AT-DOS nicht exportiert
  oder nur als Stummel hat. Für Office, die SDK-Beispiele, Spiele – die
  Programme bleiben unter `/tmp/claude-0`, ins Repo kommt nur das Werkzeug.
- Stummel kenntlich machen: statt einer Markierung von Hand erkennt
  `w16cov.py` sie selbst – Rumpf leer oder nur `return <Konstante>;`
  (Spalte „Konst“; darunter auch gewollt feste Werte wie GetVersion).

### B. Vergleichstests W16REF (Kern der Testreihe)

Eigene Win16-Programme, die **Werte protokollieren statt sie zu bewerten**.
Dieselbe EXE läuft unter echtem Windows 3.1 und unter AT-DOS, ein Skript
vergleicht die Protokolle.

**Bauweise**
- Open Watcom, `w16crt.asm` und `w16imp.py` wie HELLOW/W16TEST, also ohne
  Watcom-Bibliothek. Fest eingebunden werden **nur Exporte von Windows
  3.1**; alles aus Windows 95 holt der Test über `GetProcAddress` und
  protokolliert „fehlt“, wenn es nicht da ist. So lädt die EXE unter 3.0,
  3.1, WfW 3.11, 95 und AT-DOS.
- Mehrere kleine EXEs statt einer großen (ein Absturz kostet nur einen
  Bereich, und unter 3.1 bleibt jede unter 64 KB Code): `R_KRNL` (Speicher,
  Selektoren, Atome, Profile, Dateien, Ressourcen, Module), `R_USER`
  (Fenster, Klassen, Nachrichten, Rechtecke, Zeitgeber, Zwischenablage,
  Caret), `R_CTL` (Steuerelemente: EDIT, LISTBOX, COMBOBOX, BUTTON,
  SCROLLBAR, STATIC, MDI), `R_DLG` (Dialoge, Dialogeinheiten,
  IsDialogMessage, Tabulator/Fokus), `R_GDI` (Abbildungsmodi, Regionen,
  Clipping, Zeichnen, Bitmaps/DIB, Paletten, Schrift­maße), `R_MISC`
  (COMMDLG ohne Benutzer, SHELL, VER, LZEXPAND, MMSYSTEM ohne Ton).
- Alle fünf rufen dieselbe Protokollschicht `gui/demo/w16log.c`.

**Protokoll** (`R_xxx.LOG`, Text, eine Zeile je Fall)

    USER.GetWindowRect.overlapped  10,10,210,160
    USER.SetWindowText.len         5
    USER.msgseq.CreateWindow       WM_GETMINMAXINFO WM_NCCREATE WM_NCCALCSIZE WM_CREATE
    GDI.LPtoDP.MM_LOMETRIC         (100,100)->(38,-38)
    KRNL.GlobalSize.65537          65568

- Werte, die naturgemäß schwanken (Handles, Selektoren, Zeiten), nicht
  roh schreiben, sondern als Eigenschaft: `ok`/`0`, gerade/ungerade,
  „gleich wie Fall X“, Unterschied zweier Zeitpunkte gerundet.
- Bildschirmabhängiges (Systemmetriken, Schriftmaße der Systemschrift)
  in eine eigene Gruppe `env.*`; der Vergleich stellt sie nur gegenüber.
- **Nachrichtenfolgen** (wie die msg-Tests des heutigen Wine, eigener
  Code): eine Fensterprozedur und ein WH_CALLWNDPROC-Haken zeichnen jede
  Nachricht mit wParam-Kurzform auf, z. B. bei CreateWindow, ShowWindow,
  SetFocus, MoveWindow, DestroyWindow, Dialog anlegen, Menü öffnen, Edit
  tippen (über `PostMessage(WM_CHAR)`). Hier liegen die Fehler, die Office
  sichtbar macht und die einzeln schwer zu finden sind.
- **GDI pixelgenau**: gezeichnet wird in eine Speicher-Bitmap (1 Bit und
  4 Bit), `GetDIBits` holt die Bits, ins Protokoll kommt eine CRC-32 je
  Fall, bei Abweichung zusätzlich `R_GDI_nn.BMP`. Text nur mit eigener
  Bitmap-Schrift oder getrennt als Maße (GetTextExtent, GetTextMetrics),
  weil die Schriften verschieden sind.
- **Grenzwerte**: Nullzeiger/Handle 0, leere und gekippte Rechtecke,
  Längen 0 und 65535, Koordinaten ±32767 – jeweils Rückgabewert und,
  wo es eine gibt, `GetLastError`-Ersatz (unter 3.1 nur Rückgabewert und
  ggf. Debug-Ausgabe).

**Vergleich** (`tools/w16cmp.py SOLL.LOG IST.LOG`)
- Zeilenweise nach Schlüssel, Ausgabe: gleich / abweichend / nur in einem.
- `tests/win16/abweich.txt`: **gewollte Abweichungen** mit Begründung,
  z. B. `KRNL.SetSelectorBase.fremd` (Schutz, Windows prüft nicht),
  Werte, die aus der Speicherverwaltung kommen. Was dort steht, zählt
  nicht als Fehler, wird aber ausgewiesen.
- Rückgabe 0 nur, wenn keine ungeklärte Abweichung bleibt.

**Sollwerte**
- Quelle (Entscheidung des Nutzers, 11.12.2026: „Windows 3.1 sollte die
  Werte liefern“): die vorhandene Kopie des Nutzers – Windows für
  Workgroups 3.11 deutsch (CD-Abbild) auf MS-DOS 6.22 (Disketten-
  abbilder), beides Uploads des Nutzers, nur unter `/tmp/claude-0`. USER
  und GDI von WfW 3.11 sind die von Windows 3.1 (Version 3.10). WfW 3.11
  läuft nur im erweiterten Modus. Die ersten Sollwerte (11.12.2026)
  stammen aus QEMU (386, 16 MB) – die Tests sind Programmlogik ohne
  Hardwarebezug; ein Gegenlauf in 86Box `n386` (386DX/40, 4 MB) folgt,
  wenn dort Abweichungen auffallen. Kopf jedes Soll-Protokolls nennt Fassung und Modus; sollte später
  ein reines 3.1 dazukommen, dient es als Gegenprobe (wo beide abweichen,
  wird der Wert in `abweich.txt` als „frei“ geführt).
- Automatischer Lauf: `build/w16ref.img` (Diskette mit den R_*.EXE und
  `RUNALL.EXE`, der die Tests nacheinander startet und mit `/X` am Ende
  `ExitWindows` ruft), unter Windows `WIN A:\RUNALL.EXE /X` an der
  DOS-Eingabe; danach holt `mcopy` die Protokolle aus dem Abbild. Die
  Protokolle liegen neben der EXE.
- Die Soll-Protokolle (`tests/win16/soll/*.LOG`) kommen ins Repo: sie sind
  die Ausgabe unserer eigenen Programme, nur Zahlen und Nachrichtennamen,
  kein Code oder Bild von Microsoft. Kopf jeder Datei: Windows-Version,
  Modus, Maschine, Datum.
- AT-DOS-Seite: dieselbe Diskette als A:, `GUI A:\RUNALL` (QEMU genügt,
  Programmlogik).
  Weil QEMU in der CI schon installiert ist, kann die CI den AT-DOS-Lauf
  später headless mitmachen und gegen die Sollwerte prüfen (Regressions-
  schutz; Stufe 5).

### C. Prüfsteine (ohne eigene Sollwerte)

- Programme: Notepad, Write, Paintbrush, Kartei, PROGMAN, Datei-Manager,
  Office 4.x (Word 6, Excel 5, PowerPoint 4, Access 2), die Beispiele des
  Windows-3.1-SDK und aus Petzold (*Programming Windows 3.1*) – alles nur
  unter `/tmp/claude-0`, fremder Code und fremde Programme nie ins Repo.
- Ablauf je Programm: `w16cov.py --ne` (deckt AT-DOS die Importe?), dann
  Start mit GUITRACE=2, Bildschirmfoto gegen eines unter Windows 3.1
  (Fenster an fester Stelle, gleiche Auflösung) – die Unterschiede sind
  Hinweise, keine Prüfung.
- Spurvergleich mit Wine: der heutige Wine startet Win16-Programme noch
  (32-Bit-Wine), `WINEDEBUG=+relay` gibt eine Aufrufspur. Gegenüber der
  GUITRACE-Spur zeigt sie, wo AT-DOS andere Wege nimmt (z. B. anderer
  Rückgabewert, danach ein anderer Zweig). Nur Werkzeug zur Fehlersuche;
  Wine ist selbst kein Maßstab.
- Freie Programme aus Archivspiegeln (14.12.2026, Simtel/CICA/SUNET,
  27 Programme, Liste und Ergebnisse im Projektbericht, Dateien nur unter
  `/tmp/claude-0`): daraus behoben Selektor 0040h und INT 1Ah (ClipStack,
  WPlany), DDEML mit 32 Instanzen (KwikDraw-Setup), LoadResource über
  64 KB (Setup von Yeah Write), Farbrotation mit Hintergrundpalette
  (Winfract), Schrift im DC vor WM_DRAWITEM (ACDSee),
  Delphi-TMemo mit eigenem Datenblock (PM16), WM_SIZE-Art beim ersten
  Zeigen und WM_QUERYOPEN (Calmira), Desktop-Fenster, ScrollDC in
  Speicher-DCs und StretchBlt ohne Streckung (WNeko), OLE 2 Stufe 1
  (TextPad, KwikDraw), Verbunddateien mit eigenem Test `gui/demo/r_stg.c`
  (R_STG.EXE: eigene Datei und echte Office-Dateien lesen/kopieren,
  Ergebnis mit `olefile` gegengeprüft; Soll seit 31.12.2026 aus Windows
  3.11 mit den OLE-2-DLLs, `tests/durchsicht/README.md`), Freigabe offener Dateien mit
  `gui/demo/r_shr.c` (R_SHR.EXE, einzeln starten, nicht in RUNALL: braucht
  unter Windows SHARE und die OLE-2-DLLs; Soll `R_SHR.LOG`),
  Querruf zwischen Tasks mit `gui/demo/r_ole.c` und
  dem Testserver `gui/demo/r_olesv.c` (R_OLE.EXE startet R_OLESV.EXE,
  Protokolle R_OLE.LOG/R_OLESV.LOG; Teil 2 bettet über den
  Standard-Handler ein, speichert, lädt und zeichnet ohne Server;
  Teil 3 prüft die OLE-Zwischenablage, R_OLESV liest sie mit Verb 1 aus
  seiner Task; Teil 4 Moniker, ROT und Binden, R_OLESV bindet mit
  Verb 2 aus seiner Task; Teil 5 Verknüpfungen; Teil 6 Ziehen und Ablegen;
  Teil 7 In-Place-Aktivierung, R_OLESV mit Verb -5; Teil 8 OLE-Automatisierung (RegisterActiveObject/GetActiveObject, allein mit `R_OLE /8`; WfW 3.11 und AT-DOS gleich, 15.12.2026, seit OLE2DISP eingebaut ist auch ohne Microsofts DLL);
  ebenfalls ohne Soll) –
  `docs/GUI-WIN16.md`.

Dateien, Sperren und Programmende prüft `gui/demo/r_fil.c` (29.12.2026,
R_FIL.EXE, einzeln starten, nicht in RUNALL: braucht unter Windows SHARE;
Soll `R_FIL.LOG` aus Windows 3.11 mit SHARE von MS-DOS 6.22). Frei ist nur
die Größe der Sperrtabelle (Windows 20, AT-DOS 2.048, bis 30.12.2026 32). `R_FIL /N` prüft von
Hand „Laufwerk nicht bereit“ mit laufendem Zeitgeber. AT-DOS gleich in
QEMU und 86Box (386DX/40, 4 MB).

### D. Vorlage: die Win32-Tests von Wine

Frage des Nutzers (11.12.2026): „Kann man aus den Win32-Tests etwas für
Win16 ableiten?“ – Ja, als **Vorlage für die Testfälle**, nicht als
Sollwerte. USER32 und GDI32 von Windows 95/98 sind über weite Strecken
die alten 16-Bit-USER/GDI mit Thunks davor. Was die Tests dort prüfen
(Nachrichtenfolgen, Steuerelemente, Regionen, Abbildungsmodi), gilt im
Kern auch für 3.1. Gesehen im heutigen Wine (master vom 10.12.2026).

- **Was sich lohnt** (nach Nutzen für AT-DOS):
  - `dlls/user32/tests/msg.c` (~22.000 Zeilen): Nachrichtenfolgen als
    Tabellen (`WmCreateOverlappedSeq` usw.) für Fenster anlegen, zeigen,
    verschieben, Fokus, Aktivierung, MDI, Dialoge, Menüs, Bildlaufleisten.
    Wichtigste Quelle für `R_USER`/`R_DLG`. Rund 100 Stellen unterscheiden
    Win9x und NT (`broken()`, `optional`): **die Win9x-Variante ist
    meist die, die 3.1 näher ist.**
  - `user32/tests/win.c` (SetWindowPos, Z-Reihenfolge, Stile, Eltern/
    Besitzer), `dialog.c` (Fokus, Tabulator, DM_GETDEFID,
    IsDialogMessage), `edit.c`, `listbox.c`, `combo.c`, `static.c`,
    `scroll.c`, `menu.c` – für `R_CTL`. `class.c`, `clipboard.c`,
    `text.c` (DrawText), `uitools.c` (DrawEdge, Rechtecke), `wsprintf.c`,
    `dde.c`, `resource.c`.
  - `dlls/gdi32/tests/mapping.c` (Abbildungsmodi, LPtoDP, Rundung),
    `clipping.c` (Regionen, ExtSelectClipRgn), `dc.c` (SaveDC/RestoreDC),
    `bitmap.c`/`dib.c` (GetDIBits, BitBlt mit ROPs, Formate), `brush.c`,
    `pen.c`, `palette.c`, `metafile.c` (Metadatei-Sätze, auch WMF von
    16 Bit), `path.c` – für `R_GDI`.
  - `dlls/kernel32/tests/profile.c` (Profil-Randfälle: Leerzeichen,
    fehlende Abschnitte, Puffer zu klein), `atom.c`, `toolhelp.c` –
    für `R_KRNL`.
  - `dlls/comdlg32/tests/filedlg.c`, `printdlg.c`, `fontdlg.c`;
    `dlls/winmm/tests/mmio.c`, `mci.c`, `timer.c` – für `R_MISC`.
- **Wenig brauchbar**: `kernel32/tests` sonst (Threads, virtueller
  Speicher, Prozesse – Win32), `comctl32/tests` (gibt es unter 3.1
  nicht), alles mit Unicode, `font.c` (TrueType-Feinheiten von NT).
  16-Bit-Tests (krnl386, user.exe16) hat Wine bis heute keine.
- **Vorgehen**: je Wine-Testdatei die Fälle auswählen, die auf 3.1
  passen, als eigene Fälle im Protokollformat von Teil B neu schreiben
  (Watcom, 16 Bit, `FAR`-Zeiger, WM_-Nummern von 3.1). Die Wine-Erwartung
  ist nur ein Hinweis, Sollwert bleibt der Lauf unter Windows 3.1.
  Weicht 3.1 von Wine ab, ist das kein Fehler, sondern der Normalfall.
- **Lizenz**: die Wine-Tests stehen unter LGPL 2.1+. Übernommen werden
  Ideen und Abläufe (welche Aufrufe in welcher Reihenfolge, welche
  Randwerte), der Code wird selbst geschrieben; jede R_*-Quelle nennt
  im Kopf die Wine-Testdateien, aus denen Fälle stammen („Fälle nach
  Wine dlls/user32/tests/msg.c, LGPL, eigener Code“).

## Stufen

1. **Abdeckung**: `tools/w16cov.py` mit `w16exports.txt`, Erkennung der
   Stummel, Importliste für Office und Notepad/Write. Klein, reine
   Programmlogik. **Erledigt** (11.12.2026, Abschnitt unten).
2. **Gerüst**: `w16log.c`, `R_KRNL` und `R_USER` (ohne Nachrichtenfolgen),
   `RUNALL`, `build/w16ref.img`, `w16cmp.py`; erste Sollwerte aus
   Windows 3.1. W16TEST bleibt als Funktionstest bestehen. **Erledigt**
   (11.12.2026, Abschnitt unten).
3. **Nachrichtenfolgen und Steuerelemente**: `R_CTL`, `R_DLG`, Folgen in
   `R_USER`, Fälle nach Wine `msg.c`, `win.c`, `dialog.c` (Teil D).
   Vermutlich die meisten Funde. **Erledigt** (12.–17.12.2026, alle
   0 ungeklärt, Abschnitt „Stand Stufe 3“).
4. **GDI pixelgenau**: `R_GDI` mit CRC und BMP bei Abweichung.
   **Begonnen** (12.12.2026, Abschnitt „Stand Stufe 4“); dazu R_TXT,
   R_MF, R_PRN, R_PAL, R_IPC, R_DISP, R_TLB. Alle 0
   ungeklärt (24.12.2026, zuletzt die Ringe in R_GDI).
5. **Automatik**: Lauf in der CI (QEMU headless) gegen die Sollwerte;
   `R_MISC`. Offen; von Hand geht der Lauf heute in knapp zwei Minuten
   (Abschnitt „Stand heute“).

Jede Stufe endet mit der Liste der Abweichungen; behoben wird danach
getrennt, je Fund ein Commit mit dem Testfall, der ihn zeigt.

## Stand Stufe 1 (11.12.2026)

- `tools/w16exports.txt`: 2.098 Exporte aus den Importbibliotheken von
  Open Watcom (Spalte SDK = Windows-3.1-SDK, 1.375) und den 16-Bit-Specs
  von wine-20020228 (Spalte Wine echt/stub). Neu erzeugen mit
  `w16cov.py --make-list WINE-QUELLEN WATCOM/lib286/win`.
- `tools/w16cov.py` (ohne Argumente): je Modul SDK-Exporte, umgesetzt,
  nur Konstante, fehlend. Stand main 4e3891e: **1.241 von 1.375
  SDK-Exporten umgesetzt**, 47 davon geben nur eine Konstante zurück,
  134 fehlen. Die fehlenden sind fast alle intern (WEP, DM*-Treiber-
  funktionen, Fensterprozeduren von DDEML/COMMDLG, WinOldAp-Haken,
  STRESS.DLL ganz). Auffällig und von Programmen genutzt: KERNEL
  `OpenPathName`/`DeletePathName`, `CallProcInstance`; USER
  `QuerySendMessage`, `LockInput`; TOOLHELP `ClassFirst`/`ClassNext`;
  OLECLI `OleQueryName`, `OleLockServer`/`OleUnlockServer`,
  `OleExecute`, `OleCreateInvisible`, `OleRequestData`,
  `OleSetColorScheme`, `OleQueryClientVersion`; SHELL
  `AboutDlgProc`.
- `w16cov.py --ne DATEI…`: liest Importe aus NE-Dateien (Nummer und
  Name). Geprüft mit 25 Programmen aus WfW 3.11 (Notepad, Write,
  Paintbrush, Kartei, Rechner, Datei-Manager, Programm-Manager, Uhr,
  Solitär, Minesweeper, Systemsteuerung, Terminal, Zeichentabelle,
  WinHelp, Medienwiedergabe, Klangrecorder, Druck-Manager, Zwischen-
  ablage, Objekt-Packager, Recorder, SysEdit, RegEdit, Hearts, TaskMan,
  PIF-Editor): alle Importe aus eingebauten Modulen sind da, bis auf
  `KERNEL.76 DeletePathName` (Druck-Manager). Nur-Konstante in diesen
  Programmen: GetVersion, GetWinFlags, CloseClipboard,
  GetClipboardOwner, GetCaretBlinkTime, InSendMessage,
  GetMessageExtraInfo, GetInternalIconHeader, midi-/waveInGetNumDevs –
  Kandidaten für die Vergleichstests. Die Dateien liegen nur unter
  `/tmp/claude-0` (KWAJ-gepackt auf der CD, entpackt mit libmspack).
  Neu aufgesetzt am 15.12.2026 (DOS-Dateien mit libmspack entpackt,
  Endung aus dem Namen ergänzt, da KWAJ sie nicht speichert; Abbild und
  FAT16 per mtools, `fdisk /mbr` und `sys c:` von Disk 1, WfW Express):
  R_MSG und R_TXT ergaben dort exakt die alten Sollwerte. Neue Fälle:
  R_MSG „MDI.raus.Leisten“, „MDI2.*“ (Bildlaufleisten des MDI-Clients),
  R_TXT „Ausmass.leer.tt/sys/ansivar“.

## Stand Stufe 2 (11.12.2026)

- Gebaut von build.sh: `gui/demo/w16log.c` (Protokoll, jede Zeile sofort
  angehängt, damit ein Hänger nichts verliert), `r_krnl.c` (Atome,
  lstr*, Global*/Local*, Profile, Dateien, Module, Catch/Throw, MulDiv,
  seit 15.12.2026 Gleitkomma-Befehle in Emulator-Form mit WIN87EM
  `KERNEL.FpEmu`),
  `r_user.c` (Rechtecke, Ansi*/lstrcmp, wsprintf, Klassen, Fenster,
  Nachrichten ohne Folgen, Menüs, Zwischenablage, Edit-Meldungen bei
  WM_SETTEXT/EM_REPLACESEL (seit 12.12.2026, Sollwerte aus Windows 3.1
  Standardmodus in der AT-DOS-Box, eigene Kopfzeile im Soll-Protokoll),
  KEYBOARD, `env.*`),
  `runall.c`; dazu `build/w16ref.img`. `w16cov.py --check31` bricht den
  Bau ab, wenn ein Test etwas importiert, das Windows 3.1 nicht hat.
- Sollwerte in `tests/win16/soll/` (WfW 3.11 deutsch, s. o.), gewollte
  und freie Abweichungen in `tests/win16/abweich.txt`. Vergleich:
  `tools/w16cmp.py tests/win16/soll VERZEICHNIS-MIT-IST-LOGS`.
- Erster Vergleich (main + Stufe 2): **251 Fälle gleich, 2 frei,
  42 Abweichungen**, alle reproduzierbar:
  - KERNEL: `AddAtom("")` gibt C000h statt 0; `GlobalFlags` ohne
    GMEM_DISCARDABLE (100h); `LocalSize(100)` = 102 (behoben 27.12.2026);
    `GetPrivateProfileString` schneidet führende Leerzeichen in
    Anführungszeichen ab, Schlüsselliste ohne zweite Null am Ende und
    bei zu kleinem Puffer falsch abgeschnitten; `GetPrivateProfileInt`
    liest „0x10“ als 0 statt 16 und gibt bei reinem Text den
    Vorgabewert statt 0;
    `MulDiv` bei Überlauf/Division durch 0 −32768 statt 32767.
  - USER: `AnsiUpper` lässt Umlaute klein; `lstrcmp` vergleicht nach
    Bytewerten statt nach Sprache (a < B, Umlaute); `OemToAnsi` ohne
    § (15h -> A7h); wsprintf ohne `#` und mit `+` anders, `%hs` falsch
    (verschiebt die folgenden Argumente); `GetClassInfo` liefert
    style/cbClsExtra/cbWndExtra nicht (eigene und Systemklassen);
    `GetClassWord(0)` 0; Fensterstil ohne WS_CLIPSIBLINGS bei
    überlappten Fenstern; `GW_CHILD`/`GW_HWNDNEXT` in umgekehrter
    Reihenfolge (neuestes Kind zuerst statt ältestes);
    `GetMenuState` beim Trenner ohne MF_DISABLED; Zwischenablage:
    `GetClipboardOwner`/`GetOpenClipboardWindow` leer, zweites
    `CloseClipboard` meldet Erfolg, `GetClipboardData` bei geschlossener
    Ablage nicht 0, CF_TEXT ohne abgeleitetes CF_OEMTEXT.
  - KEYBOARD: `VkKeyScan` kennt ä und @ (AltGr) der deutschen Belegung
    nicht; `GetKeyNameText` in gemischter statt Großschreibung.
- Behoben wird danach getrennt, je Fund ein Commit mit dem Testfall.

### Behoben (Freigabe des Nutzers, 12.12.2026)

- Geschwisterliste der Kinder wie Windows: neue Kinder hinten,
  `GW_CHILD` = zuerst angelegtes, `GW_HWNDNEXT` = das danach
  (eigenes Feld `zl` neben dem Malrang `z`, `gui/user2.c`); überlappte
  Fenster bekommen `WS_CLIPSIBLINGS`.
- Klassen: `GetClassInfo` liefert cbClsExtra; Klassenbytes (bis 16)
  über Get/SetClassWord/-Long ab 0, `GCW_CBWNDEXTRA`/`GCW_CBCLSEXTRA`,
  `SetClassWord(GCW_STYLE)`; Button/Edit/ListBox mit Stil und
  Fensterbytes von Windows 3.1 (CS_DBLCLKS: der Knopf nimmt
  WM_LBUTTONDBLCLK wie einen Klick).
- wsprintf: `#` (0x/0X vor x/X), `h` als Größenangabe (`%hs`),
  unbekannte Art wie Windows als Text (`%+d` -> „+d“).
- Zeichenketten: `lstrcmp`/`lstrcmpi` nach Sprache (Buchstaben hinter
  Satzzeichen, ä beim a, a vor B, dann Akzent, dann groß vor klein),
  `AnsiUpper`/`AnsiLower` mit Latin-1 (ß bleibt), `OemToAnsi` setzt
  die Bildzeichen 14h/15h in ¶/§ um.
- Zwischenablage: offen/zu und Besitzer wie Windows (`OpenClipboard`
  eines anderen Fensters scheitert, solange sie offen ist; zweites
  `CloseClipboard` 0; `GetClipboardData` nur bei offener Ablage;
  `GetClipboardOwner`/`GetOpenClipboardWindow`), Text als CF_TEXT und
  CF_OEMTEXT gezählt und aufgezählt.
- `GetMenuState`: Trenner melden wie unter Windows MF_DISABLED mit.
- `MulDiv`: Überlauf und Division durch 0 sättigen nach dem Vorzeichen
  auf 32767/−32768 (vorher immer −32768).
- Profile: führende Leerzeichen eines Werts bleiben (nur hinten wird
  gekürzt); Schlüsselliste mit zweiter Null am Ende und Länge wie
  Windows, bei zu kleinem Puffer nur ganze Namen und n − 2;
  `GetPrivateProfileInt` liest 0x.. sedezimal und gibt bei Text ohne
  Zahl 0 statt der Vorgabe.
- `AddAtom("")`/`GlobalAddAtom("")` geben 0 wie Windows.
- `GlobalFlags` meldet GMEM_DISCARDABLE (0100h) für Blöcke, die so
  angelegt oder per GMEM_MODIFY so markiert sind. `LocalSize` rundet
  bei festen Blöcken auf 102 statt 100 – als „frei“ in `abweich.txt`
  (eigene Halde, zugesichert ist nur ≥ angefordert).
- KEYBOARD: `VkKeyScan` mit der deutschen Belegung von KBDGR (Umschalt,
  AltGr = 6xxh, VK_OEM-Nummern, z. B. ä = DEh, @ = 651h).
- `GetKeyNameText` in Großbuchstaben wie KBDGR („EINGABE“, „UMSCHALT“).

**Gegenprobe Windows 3.11** (12.12.2026, Upload des Nutzers: Windows
3.11 deutsch ohne Netz, MS-DOS 6.22, QEMU 386 16 MB): im erweiterten
Modus und im Standardmodus (`WIN /S`) liefern R_KRNL und R_USER
genau die Werte von WfW 3.11, auch die Gruppe USER.Edit und die
Umgebung (`env.*`); nur WinFlags unterscheidet sich (0C29h/0419h).
Die Sollwerte gelten damit für Windows 3.1x insgesamt, die frei
geführten Fälle bleiben frei. Protokolle in
`tests/win16/gegenprobe/w311-386/` und `w311-std/`; Vergleich mit
`tools/w16cmp.py tests/win16/soll tests/win16/gegenprobe/w311-std`.

Stand nach den Korrekturen (12.12.2026, main): R_KRNL 130 gleich,
R_USER 194 gleich, 3 frei (Klassenatom, Codepage der Einrichtung,
LocalSize), **0 ungeklärt**.

## Stand Stufe 3 (12.12.2026)

Nachrichtenfolgen, begonnen mit dem Fall, den die Excel-Arbeit offen
ließ (Fokus, Capture, Kombinationsfeld; `docs/GUI-WIN16.md`
„Schriftauswahl mit der Maus“).

- `gui/demo/r_msg.c` -> `R_MSG.EXE` (auf `build/w16ref.img`, von RUNALL
  gestartet): eine eigene Fensterklasse und Unterklassen (SetWindowLong
  + CallWindowProc, wie Excel sie baut) schreiben jede Nachricht als
  `Fenster:NACHRICHT(Argumente)` in eine Folge; Fenster P (oben), A/B
  (Edit), C (Kombinationsfeld CBS_DROPDOWN), E (dessen Feld), D (Knopf),
  Q (zweites oberes Fenster), `?` = noch unbekannt, `0` = keins.
  Zeichnen und Zeitgeber bleiben draußen. Fälle: Anlegen, SetFocus
  zwischen Feldern und ins/aus dem Kombinationsfeld, SetCapture/
  ReleaseCapture, Klick (WM_LBUTTONDOWN/UP), SetWindowText am
  Kombinationsfeld, CB_SHOWDROPDOWN (auch mit Fokus, dann Fokus weg),
  EnableWindow, Aktivieren, Zerstören. Je Fall dazu „danach“: Fokus,
  Capture, aktives Fenster. Idee nach Wines `msg.c`, Code eigen.
  Gruppe `USER.Expose` (15.12.2026, Fund aus 1-2-3 R5): welche Fenster
  ungültig werden, wenn ein Enkel C verschwindet, wieder erscheint oder
  weiterrückt (GetUpdateRect von Hauptfenster G und Kind P) – Windows
  3.1 macht nur P ungültig, nie G; beim Zeigen P unter C und C ganz.
  Gruppe `USER.Nest` (15.12.2026, Fund aus WordPerfect 6.0): ein
  Fenster legt in WM_NCCREATE ein weiteres an; danach sieht es in
  WM_NCCREATE und WM_CREATE weiter sein eigenes `lpCreateParams`.
- Lehre beim Bau: Fensterprozeduren mit `__export`, Unterklassen über
  `MakeProcInstance`; ein zu kleiner Puffer in `stop()` überschrieb
  hInstance auf dem Stapel – Windows legte danach keine Fenster mehr an,
  AT-DOS schon (prüft hInstance nicht).
- Sollwerte `tests/win16/soll/R_MSG.LOG` (WfW 3.11), Gegenprobe Windows
  3.11 erweitert und Standardmodus: gleich.
- `tools/w16cmp.py` setzt die Stücke einer Folge (`.1`, `.2` …) wieder
  zusammen; `Folge:<Muster>` in `abweich.txt` nimmt einzelne Einträge vor
  dem Vergleich heraus (bisher nur 0009h, eine nicht dokumentierte
  interne Nachricht von Windows).

Erster Vergleich: 34 Fälle gleich, 36 abweichend, Lauf brach bei
CB_SHOWDROPDOWN ab (unsere Klappliste lief als modale Schleife). Behoben
(je Fund ein Commit):

- **Kombinationsfeld wie Windows 3.1** (`gui/combo.c`, `gui/edit.c`):
  das Feld trägt `ES_COMBOBOX`; verliert es den Fokus, schickt es statt
  EN_KILLFOCUS die interne 041Bh(0,0) an das Kombinationsfeld, das sich
  selbst WM_LBUTTONUP(0, −1, −1) schickt, eine offene Liste schließt
  (CBN_CLOSEUP), EM_SETSEL(0,0) ans Feld gibt und CBN_KILLFOCUS meldet.
  CBN_SETFOCUS folgt auf EN_SETFOCUS des Feldes (davor EM_SETSEL alles);
  WM_SETFOCUS/WM_KILLFOCUS des Kombinationsfelds selbst melden nichts,
  wenn es ein Feld hat. CB_SHOWDROPDOWN öffnet und schließt ohne
  Schleife (CBN_DROPDOWN, Text des Feldes in der Liste suchen,
  CBN_CLOSEUP), ein Klick in die offene Liste wählt und schließt.
  Genau diese Folge (041Bh, WM_LBUTTONUP(−1,−1), CBN_KILLFOCUS) hatte
  Excels XLCOMBO in Windows bekommen und bei uns nicht.
  Danach 48 gleich, 18 abweichend.
- **Aktivieren, Fokus, Sperren, Zerstören** (`gui/user.c`): Aktivieren
  schickt synchron (aus der Hauptschleife der GUI und an Fenster anderer
  Tasks weiter gepostet) in der Folge von Windows: altes Fenster
  WM_NCACTIVATE(0)/WM_ACTIVATE(0), WM_ACTIVATEAPP(0)/(1) bei
  Programmwechsel, neues WM_NCACTIVATE(1)/WM_ACTIVATE(1), dann der Fokus
  aufs neue Fenster (wie DefWindowProc), WM_QUERYNEWPALETTE nur auf
  Palettengeräten. Bleibt kein Fenster, meldet sich das alte ab und der
  Fokus geht verloren. SetFocus auf ein Fenster eines nicht aktiven
  obersten Fensters aktiviert es erst. EnableWindow: WM_CANCELMODE,
  Fokus und Capture weg beim Sperren, WM_ENABLE bei jedem Wechsel.
  DestroyWindow: WM_PARENTNOTIFY(WM_DESTROY) an die Eltern, verstecken
  (Kind mit WM_SHOWWINDOW(0) – das schickt ShowWindow(SW_HIDE) jetzt
  immer), Fokus an den Elternteil bzw. Aktivierung des nächsten
  Fensters, eigene Popups zuerst, dann WM_DESTROY von oben nach unten und
  WM_NCDESTROY von unten nach oben. Danach 55 gleich, 11 abweichend.
  (GUI.EXE wuchs dabei; TIMEOUT.EXE und UPTIME.EXE liegen jetzt auf
  Setup-Diskette 4, weil REGSRV.EXE nicht mehr auf Diskette 3 passte.)

- **Anlegen** (`gui/user.c`, `gui/edit.c`, `gui/combo.c`): Kinder melden
  sich nach WM_CREATE (und WM_SIZE/WM_MOVE) mit WM_PARENTNOTIFY(WM_CREATE)
  bei den Eltern, vor dem Zeigen; Feld und Liste des Kombinationsfelds
  trugen dafür WS_EX_NOPARENTNOTIFY (seit R_CTL nicht mehr nötig, s. u.). Ein einzeiliges Feld mit Text meldet beim
  Anlegen EN_UPDATE/EN_CHANGE (mehrzeilig nicht, neuer Fall
  „CreateWindow.EDIT.mehrzeilig“). ShowWindow schickt WM_SHOWWINDOW(1)
  vor dem Aktivieren. Danach 60 gleich, 9 abweichend.

- **Fensterlage** (`gui/user.c`, `gui/combo.c`, 12.12.2026, nach R_CTL
  und R_DLG): WM_WINDOWPOSCHANGING/-CHANGED (`wpos_msg`, statische
  WINDOWPOS-Struktur, nur synchron an Fenster des laufenden Tasks) beim
  Zeigen (43h bzw. 57h für Kinder und ohne Aktivieren, CHANGED mit
  1804h dazu, vor WM_SIZE/WM_MOVE), beim Verstecken (97h/1897h; im
  DestroyWindow eines Hauptfensters ohne WM_SHOWWINDOW), beim Aktivieren
  eines verdeckten Hauptfensters (3h/1803h nach dem Abmelden des alten,
  nicht wenn es nur durch Verstecken des oberen nach vorn kommt) und
  beim Zuklappen des Kombinationsfelds (36h, WM_NCCALCSIZE, 1837h, dann
  liest es das Feld mit WM_GETTEXTLENGTH/WM_GETTEXT vor CBN_CLOSEUP).
  WM_GETMINMAXINFO vor WM_NCCREATE bei Hauptfenstern (Popups nur mit
  WS_THICKFRAME). SetFocus auf ein inaktives Hauptfenster setzt den
  Fokus nach dem Aktivieren noch einmal (KILLFOCUS/SETFOCUS an sich
  selbst), auf ein Kind nicht (R_DLG). Frei: WM_GETTEXT beim Zeichnen
  der Titelleiste (hängt am Zeitpunkt des Neuzeichnens) und die interne
  Nachricht 0009h. Danach R_MSG 63 gleich, 7 frei, 0 ungeklärt.
- **SetWindowPos/MoveWindow** (`wpos_geo` in `gui/user.c`, 12.12.2026,
  neue Fälle „MoveWindow.*“/„SetWindowPos.*“ in R_MSG): WM_WINDOWPOSCHANGING
  mit den Flags (MoveWindow: 14h, ohne Neuzeichnen 1Ch), bei
  Hauptfenstern mit Größe WM_GETMINMAXINFO, WM_NCCALCSIZE ohne
  SWP_NOSIZE oder mit SWP_FRAMECHANGED – auch wenn sich nichts ändert;
  bei Kindern ohne SWP_NOACTIVATE WM_CHILDACTIVATE; WM_WINDOWPOSCHANGED
  nur bei einer Änderung (oder neuem Rang), mit dazugerechneten 1/2
  (Größe/Lage gleich), 800h (Arbeitsbereich gleich groß), 1000h
  (Arbeitsbereich nicht verschoben); danach WM_MOVE, dann WM_SIZE. Die
  GUI schickt WM_MOVE/WM_SIZE selbst (Windows: DefWindowProc auf
  WM_WINDOWPOSCHANGED). Kinder werden in der Reihenfolge der
  Geschwisterliste zerstört (wie GW_CHILD/GW_HWNDNEXT). Frei:
  `USER.Seq.Lage.A` (eigener Rahmen, Arbeitsbereich 1 Pixel tiefer).
  R_MSG 83 gleich, 11 frei, 0 ungeklärt; Gegenprobe Windows 3.11
  gleich. Weiter offen: Änderungen des Programms an der Struktur
  wertet die GUI nicht aus.
- **Minimieren, Maximieren, Wiederherstellen, Verschieben** (`wnd_state`,
  `kbd_track`, `cur_pending` in `gui/user.c`, 12.12.2026, auf Wunsch des
  Nutzers; neue Fälle „ShowWindow.P.min/restore1/max/restore2“,
  „SysCommand.P.max/restore/move/size“ in R_MSG; WM_SIZE und
  WM_SYSCOMMAND zeigen jetzt wParam): ShowWindow eines sichtbaren
  Fensters schickt wie Windows 3.1 WM_WINDOWPOSCHANGING,
  WM_GETMINMAXINFO, WM_NCCALCSIZE, WM_WINDOWPOSCHANGED, WM_MOVE und
  WM_SIZE mit der Art (1 Symbol, 2 maximiert). Flags: Minimieren
  170h/130h (vorher WM_KILLFOCUS(0), danach bei SW_MINIMIZE das nächste
  Fenster aktiv und WM_WINDOWPOSCHANGING(13h) ans Symbol), aus dem
  Symbol WM_QUERYOPEN, 120h/120h mit dem Aktivieren dazwischen und
  WM_ACTIVATE(1) am Ende, Maximieren/zurück 20h/24h. Verschieben und
  Größe ändern (Tastatur über das Systemmenü wie mit der Maus) enden
  wie Windows mit WM_ENTERSIZEMOVE (0231h) … SetWindowPos nach oben
  (SWP_NOSIZE beim Verschieben; WM_WINDOWPOSCHANGED rechnet NOZORDER
  dazu) … WM_EXITSIZEMOVE (0232h). Das Ziehen mit der Maus läuft in der
  Hauptschleife der GUI; bei Win16-Fenstern merkt sie das Ergebnis vor
  (`mv_req`), der Task führt es beim nächsten Nachrichtenholen mit
  derselben Folge aus, FX-Programme werden direkt verschoben. Gepostete
  WM_KEYDOWN nimmt die Tastaturschleife wie Tasten (so misst R_MSG).
  Frei: Mauszeiger-Nachrichten nach dem Maximieren (WM_NCHITTEST,
  WM_SETCURSOR, WM_MOUSEMOVE), das aktive Fenster nach dem Minimieren
  (Windows: Programm-Manager) und `USER.Seq.Lage.P` (Windows rückt je
  Pfeiltaste 9 Pixel, AT-DOS 8). Beim Rauchtest gefunden und behoben:
  ein Fenster, das über den Bildschirmrand ragte, zeichnete den
  überstehenden Teil auf der anderen Seite (`clip_window` begrenzt jetzt
  auf den Bildschirm); ein mehrzeiliges Eingabefeld der Größe 0 × 0
  (Notepad als Symbol, Fokus beim Anklicken) rollte den Text aus dem
  Bild. R_MSG 89 gleich, 21 frei, 0 ungeklärt; Gegenprobe Windows 3.11
  (erweitert und Standardmodus) gleich, auch die 9 Pixel. (GUI.EXE wuchs
  dabei; SHARE.EXE liegt jetzt auf Setup-Diskette 4.)

### Steuerelemente (R_CTL)

Auf Wunsch des Nutzers (12.12.2026: „Erst R_CTL/R_DLG“) vor dem
Fenstersystem: `gui/demo/r_ctl.c` -> `R_CTL.EXE` prüft die
Standardsteuerelemente über ihre Nachrichten, Rückgabewerte und
WM_COMMAND-Meldungen an ein Elternfenster (`id/Code`): EDIT (EM_SETSEL
mit Sonderwerten, EM_REPLACESEL, Undo, EM_LIMITTEXT, Ausschneiden/
Kopieren/Einfügen, Zeilenfunktionen mehrzeilig, ES_UPPERCASE/
ES_LOWERCASE/ES_PASSWORD/ES_READONLY), LISTBOX (Einfügen, Suchen,
Auswahl, Item-Daten, Klick und Tasten, sortiert, Mehrfachauswahl),
COMBOBOX (Klappliste und Feld), BUTTON (alle zehn Stile:
WM_GETDLGCODE, BM_SETCHECK, BM_GETSTATE, Klick, Leertaste,
Optionsgruppen), SCROLLBAR (Steuerelement und Fensterleisten), STATIC,
dazu GetDlgItemInt/SetDlgItemText/SendDlgItemMessage. Sollwerte
`tests/win16/soll/R_CTL.LOG` (WfW 3.11, 357 Fälle), Gegenprobe Windows
3.11 erweitert und Standardmodus (`tests/win16/gegenprobe/`): gleich.

Erster Vergleich: 261 gleich, 94 abweichend. Behoben (je Fund ein
Commit):

- **Knöpfe** (`gui/dlg.c`): BN_CLICKED wird gesendet statt gepostet
  (das Elternfenster hat die Meldung, wenn WM_LBUTTONUP zurückkehrt);
  auch der Gruppenrahmen reagiert auf geschickte Mausnachrichten wie
  unter Windows. BM_SETCHECK wirkt nicht bei Druckknöpfen,
  Gruppenrahmen, BS_USERBUTTON und Eigenzeichnern, nur 3STATE kennt 2
  (sonst wird jeder Wert ungleich 0 zu 1). BM_GETSTATE meldet zusätzlich
  60h, solange die Maus den Knopf verfolgt (Windows: 6Ch nach
  WM_LBUTTONDOWN). Leertaste drückt bei WM_KEYDOWN und klickt bei
  WM_KEYUP; der Dialog-Manager schickt für Pfeile in Optionsgruppen und
  Kürzel beides. Danach 303 gleich, 52 abweichend.
- **Eingabefeld** (`gui/edit.c`): EM_REPLACESEL lässt sich nicht
  rückgängig machen (EM_CANUNDO danach 0); EM_SETSEL mit Anfang −1
  hebt die Markierung auf und lässt die Schreibmarke stehen;
  EM_LINEINDEX außerhalb liefert FFFFh (WORD −1); ES_UPPERCASE/
  ES_LOWERCASE wandeln Text beim Anlegen, Setzen und Tippen um
  (AnsiUpperBuff/AnsiLowerBuff); EM_GETPASSWORDCHAR (0422h) neu.
  Gewollt bleibt ES_READONLY: Windows 3.1 fügt per WM_CHAR geschickte
  Zeichen trotzdem ein, AT-DOS nicht (`abweich.txt`). Danach 319
  gleich, 34 abweichend.
- **Liste und Kombinationsfeld** (`gui/dlg.c`, `gui/combo.c`,
  `gui/user.c`): LB_INSERTSTRING hinter dem Ende liefert LB_ERR;
  LB_FINDSTRING mit leerem Text LB_ERR; LB_SETCURSEL/CB_SETCURSEL
  außerhalb liefern LB_ERR und lassen die Auswahl stehen; sortiert wird
  nach Sprache (lstrcmpi: „a“ und „A“ gleich, „ä“ zwischen „A“ und
  „b“), Gleiche kommen davor; LB_SETSEL setzt bei Mehrfachauswahl die
  Schreibmarke, LB_GETCURSEL liefert sie; LB_SETTOPINDEX blättert nicht
  über die letzte Seite. Kombinationsfeld: WM_SETTEXT bei
  CBS_DROPDOWNLIST tut nichts, WM_GETTEXTLENGTH liefert dort CB_ERR,
  CB_SETCURSEL markiert den Text im Feld nicht, CB_SETEXTENDEDUI wird
  gemerkt; das Feld trägt ES_NOHIDESEL und ES_AUTOHSCROLL nur mit
  CBS_AUTOHSCROLL. WM_PARENTNOTIFY geht wie in Windows 3.1 nur an den
  Elternteil, nicht die Kette hinauf – Feld und Liste des
  Kombinationsfelds brauchen dafür kein WS_EX_NOPARENTNOTIFY mehr
  (R_MSG unverändert). Frei: Rückgabe von LB_SETITEMDATA und
  CB_LIMITTEXT (Windows liefert Reste aus den Argumenten); gewollt:
  WS_BORDER am Feld (bei uns zeichnet das Feld den Rahmen). Danach 340
  gleich, 9 abweichend.
- **Bildlauf und GetDlgItemInt** (`gui/user.c`, `gui/dlg.c`): Leisten
  beginnen mit 0..0, nur Fenster mit WS_HSCROLL/WS_VSCROLL (oder eine
  per ShowScrollBar neu gezeigte Leiste) mit 0..100; SetScrollRange mit
  Anfang > Ende wird übergangen. GetDlgItemInt: Leerzeichen hinter der
  Zahl ist ein Fehler (Wert bleibt), Überlauf liefert 0 mit Fehler.
  Danach R_CTL 349 gleich, 6 gewollt/frei, 0 ungeklärt.

### Dialog-Manager (R_DLG)

`gui/demo/r_dlg.c` -> `R_DLG.EXE` baut Dialoge aus einer Vorlage im
Speicher (Win16-Format, CreateDialogIndirect/DialogBoxIndirect) mit
Text, Eingabefeldern, einer Optionsgruppe (ein Feld gesperrt), einem
unsichtbaren Knopf und OK/Abbrechen/Hilfe. Geprüft: Folge beim Anlegen
(WM_INITDIALOG mit TRUE/FALSE, mit SetFocus, unsichtbar), Klasse, Stil,
DWL_*, GetNextDlgTabItem/GetNextDlgGroupItem von jedem Element,
Tasten über IsDialogMessage (Tab, Pfeile, Leertaste, Enter, Esc,
Alt+Buchstabe, Buchstabe ohne Alt) mit Fokus und WM_COMMAND danach,
DM_GETDEFID/DM_SETDEFID und die Knopfstile, WM_NEXTDLGCTL, WM_CLOSE,
DestroyWindow, modal mit EndDialog. Die Dialogprozedur schreibt eine
Folge (`*.Seq.<Fall>`). Sollwerte `tests/win16/soll/R_DLG.LOG` (WfW
3.11). Lehren aus dem Bau: DM_GETDEFID/DM_SETDEFID sind WM_USER+0/+1 –
eigene Nachrichten der Dialogprozedur müssen höher liegen;
GetNextDlgTabItem(Dialog, NULL, …) stürzt unter Windows 3.1 ab.

Erster Vergleich: 94 gleich, 61 abweichend. Behoben (12.12.2026,
`gui/dlg.c`, `gui/user.c`, `gui/edit.c`):

- Standardknopf wie Windows 3.1: der Dialog merkt sich die Kennung
  (DM_GETDEFID liefert MAKELONG(id, 534Bh), DM_SETDEFID setzt sie auch
  für Kennungen ohne Knopf). Bekommt ein Druckknopf über den
  Dialog-Manager den Fokus, wird er DEFPUSHBUTTON, bei anderen
  Elementen wieder der Knopf mit der gemerkten Kennung; SetFocus allein
  ändert keine Stile.
- Enter: Kennung des fokussierten Knopfs nur, wenn er DEFPUSHBUTTON ist,
  sonst die gemerkte (auch 999 ohne Knopf); ist der Standardknopf
  gesperrt, nichts. Mehrzeiliges Feld ohne ES_WANTRETURN gibt Tab, Esc
  und Enter ab (WM_GETDLGCODE mit der MSG in lParam), der Fokus geht
  dabei an den Standardknopf.
- Alt+Buchstabe auf einen Druckknopf klickt ihn, ohne den Fokus zu
  bewegen. GetNextDlgGroupItem mit Umlauf wie Windows. WM_NEXTDLGCTL
  (vor, zurück, gezielt; Eingabefeld markiert alles).
- Optionsfeld meldet BN_CLICKED bei WM_SETFOCUS, wenn es nicht gewählt
  ist und nicht von der Maus kommt (wie Windows 3.1 und Wine button.c).
- WM_CLOSE schickt kein IDCANCEL, wenn Abbrechen gesperrt ist.
  DialogBoxIndirect ohne Vorlage liefert 0. Der Dialogstil behält die
  DS_*-Bits und bekommt WS_CLIPSIBLINGS.
- SetFocus auf ein Kind eines unsichtbaren Hauptfensters aktiviert es
  (am 24.12.2026 berichtigt, bis dahin stand hier das Gegenteil; siehe
  „Verst“ unten).
- EndDialog ohne Modalschleife versteckt den Dialog (Windows: danach
  unsichtbar, nicht aktiv, Fokus weg; DestroyWindow schickt dann kein
  EN_KILLFOCUS mehr). Der Fall misst dazu den Zustand vorher und
  hängt eine Unterklasse an das Eingabefeld.
- Platz des Dialogs wird erst mit WM_NCDESTROY frei.
- **Verst** (R_MSG und R_DLG, 24.12.2026): Excel 5 gibt im Dialog
  Extras > Makro dem Eingabefeld den Fokus, solange der Dialog noch
  unsichtbar ist, und zeigt ihn danach mit SWP_NOACTIVATE. Windows 3.1
  aktiviert ein unsichtbares Fenster schon beim SetFocus (Folge wie beim
  sichtbaren, dazu WM_WINDOWPOSCHANGING 3h an das Fenster und 13h an den
  Besitzer); in einem Dialog geht der Fokus dabei gleich an das gemeinte
  Feld, nicht erst an das erste (`dlg_want`). EnableWindow(FALSE) nimmt
  nur dem gesperrten Fenster selbst den Fokus, nicht seinen Kindern.
  Vorher blieb der Makro-Dialog inaktiv, und nach Esc ging jede Taste
  ins Leere.

Gewollt bleibt `USER.Dlg.Edit.Stil` (Eingabefeld behält WS_BORDER,
siehe R_CTL). Danach R_DLG 157 gleich, 1 gewollt, 0 ungeklärt. Gegenprobe
Windows 3.11 erweitert und Standardmodus (`tests/win16/gegenprobe/`):
gleich, ebenso R_KRNL mit dem neuen Fall unten und R_MSG.

### GetTempFileName mit TF_FORCEDRIVE (R_KRNL)

Auf Bitte der Sitzung, die das Setup von Office 4.2c in Gang bringt
(12.12.2026): `R_KRNL` wechselt mit INT 21h 3Bh nach `C:\RTMPDIR` und
ruft `GetTempFileName(TF_FORCEDRIVE | 'C', "COM", 0, buf)`, einmal mit
dem bisherigen und einmal mit C: als aktuellem Laufwerk, dazu mit
festem Wert 4321h und mit Laufwerk 0. Windows 3.1 liefert den Namen
ohne Pfad `C:~COMxxxx.TMP` (Rückgabe = die vier Ziffern), legt die
Datei im aktuellen Verzeichnis von C: an (nicht im Stamm); fester Wert
`C:~COM4321.TMP`, Rückgabe 4321h; Laufwerk 0 gibt den vollen Pfad
(TEMP). AT-DOS (`gui/krnl.c`, efec67b) antwortet gleich.

### Leerzeichen in INI-Zeilen, Konstanten aus GetProcAddress (R_KRNL, 14.12.2026)

Auf Bitte der Sitzung mit den selbstladenden Programmen (CorelDRAW 5):
`R_KRNL` schreibt `R_KRNL.INI` mit `[Roh]` von Hand (`A = eins`,
`B=  zwei`, `C =drei  `, ` D = vier`, Tabs, leerer Wert) und liest mit
GetPrivateProfileString. Windows 3.1 kürzt Schlüssel und Wert vorn und
hinten (Leerzeichen und Tabs), `F =` gibt „“. Ein mit
WritePrivateProfileString geschriebenes `"  neun"` steht so in der
Datei (`I=  neun`), kommt bis zum Leeren des Zwischenspeichers
ungekürzt zurück, danach gekürzt – das Erste ist als „frei“ eingetragen
(auch das ältere `Get.leerzeichen`). `GetProcAddress` für Konstanten
(KERNEL 113 `__AHSHIFT`, 114 `__AHINCR`, auch über den Namen, 183
`__0000H`) liefert FFFFh:Wert. AT-DOS: `gui/ini.c` `key_find`,
`gui/krnl.c` `GetProcAddress` mit `w16_const`.

### Systemklassen über ihr Atom (R_USER)

Auf den Fund der Office-Sitzung (Graph-AutoKonvertierung, 12.12.2026):
`R_USER` fragt `GetClassInfo(0, MAKEINTATOM(8000h..8004h))`, vergleicht
die Prozedur von 8002h mit der von „#32770“ und legt mit dem Atom ein
Fenster an. Windows 3.1 nimmt alle fünf Atome an; 8002h ist die
Dialogklasse (Stil 2808h, 30 Fensterbytes), GetClassName liefert
„#32770“. AT-DOS bildet 8000h (Aufklappmenü) und 8002h ab; Desktop,
Umschalter und Symboltitel (8001h/8003h/8004h) haben hier keine
Fensterklasse (frei). R_USER 203 gleich, 5 frei, 0 ungeklärt.

### Symbole: dasselbe Handle, viele zugleich (R_USER „USER.Icon“)

Auf den Fund des Nutzers mit PowerPoint 4 (24.12.2026, weiße
Standardfenster statt der Symbole, `docs/GUI-WIN16.md`). Gemessen unter
Windows 3.11: LoadIcon liefert für dieselbe Ressource dasselbe Handle,
DestroyIcon darauf gibt FALSE und das Symbol bleibt benutzbar; 120 Symbole
aus CreateIcon zugleich gehen. AT-DOS gleich. R_USER bringt dafür zwei
Symbole als Ressource mit (`gui/demo/r_user.rc`).

### Fokus während WM_KILLFOCUS, Platzhalter der Dateisuche (WinVN)

Aus dem Programmtest mit WinVN 0.99 (12.12.2026, Regel des Nutzers:
USER-Fehler aus Programmtests wandern in die Testreihe):

- R_MSG „SetFocus.B.GetFocusInKill/nochmalInKill/PinKill“: Windows 3.1
  setzt den neuen Fokus schon vor WM_KILLFOCUS – GetFocus liefert dort
  das neue Fenster, ein erneutes SetFocus darauf kehrt sofort zurück
  (WinVN tat das und lief bei uns bis zum Stapelüberlauf); setzt das
  Programm den Fokus dort woandershin, bekommt das ursprüngliche Ziel
  WM_KILLFOCUS, aber nie WM_SETFOCUS. `SetFocus` in `gui/user.c` jetzt
  ebenso.
- R_KRNL „File.Suche.*“ (INT 21h 4Eh/4Fh in C:\RWILD): „*.“ und auch „*“
  finden nur Namen ohne Endung, „?HNE.“ passt auf OHNE, „M*.“ nicht auf
  MIT.TXT. `wmatch` in `gui/krnl.c` behandelt Muster ohne Punkt und „*.“
  jetzt wie DOS (vorher passten beide auf alles).

R_MSG 96 gleich, R_KRNL 153 gleich, beide 0 ungeklärt.

### Klassen anderer Module, hInstance aus WinExec (R_USER, R_CLS2)

Aus dem Programmtest mit Eudora Light 1.5.4 (12.12.2026): ISINST30 aus
dem Setup (InstallShield 3) legt ein Fenster einer Klasse an, die es
selbst nicht angemeldet hat; SETUP.EXE hatte eine gleichnamige lokale
Klasse. `find_class` fiel auf sie zurück, nach dem Ende von SETUP.EXE
rief ISINST30 eine tote Fensterprozedur. Neuer Testfall „USER.Class2“:
R_USER meldet die lokale Klasse „R_Lokal“ und die globale „R_Global“
(CS_GLOBALCLASS) an und startet das zweite Modul `gui/demo/r_cls2.c`
(`R_CLS2.EXE`, nur auf `build/w16ref.img`), das sein Ergebnis per
SendMessage zurückmeldet. Windows 3.1: GetClassInfo (mit eigener
Instanz und mit 0) und CreateWindow finden die lokale Klasse des
anderen Moduls nicht, die globale schon; R_CLS2 darf „R_Lokal“ selbst
anmelden und benutzt dann seine eigene Prozedur. `find_class` sucht
jetzt wie Windows: eigene Instanz, andere Instanz desselben Moduls
(nicht bei FX-Programmen, deren Klassen der Instanz gehören), dann
globale Klassen und Systemklassen.

Nebenbei: Startet ein mit WinExec gestartetes Programm gleich selbst
eines (R_USER startet R_CLS2, bevor es zum ersten Mal wartet), gab
WinExec dem ersten Aufrufer die hInstance des Enkels zurück
(`ts_hinst` in `gui/krnl.c` überschrieben). RUNALL hielt R_USER damit
beim Ende von R_CLS2 für beendet und startete R_MSG zu früh (zwei
Abweichungen um Fokus und Aktivierung). `task_start` stellt den Wert
vor der Rückkehr wieder her. Alle fünf Tests 0 ungeklärt (R_USER 213
gleich), Gegenprobe Windows 3.11 erweitert und Standardmodus gleich.

### Tastenvorlauf (R_USER „KEYBOARD.Vorlauf“, PowerPoint)

Fund eines anderen Kollegen des Nutzers (12.12.2026): PowerPoint verlor auf dem 386DX/40
mit 4 MB Zeichen, wenn man schneller tippte, als es arbeitete (aus
„ ppt hallo welt“ wurde „ t lowe“). Das Zeichen jeder Taste wartete in
einem Ring mit 8 Plätzen auf TranslateMessage, ein neuer Druck derselben
Taste machte den älteren Eintrag ungültig. R_USER schickt jetzt per
keybd_event Tasten, ohne zwischendurch Nachrichten zu holen, und
übersetzt danach. Windows 3.1: alle 11 Zeichen von „ppt hallo w“ kommen
an; eine Taste ohne TranslateMessage (wie ein Kürzel) gibt kein Zeichen,
die gleiche Taste danach schon („xxy“ -> „xy“); wird eine WM_KEYDOWN
erst nach der nächsten übersetzt, kommen die Zeichen in der Reihenfolge
der Aufrufe („bac“). Vorher bei uns „ halow“ bzw. „abc“.
Jetzt bekommt jede Tastennachricht eine eigene Zeit, das Zeichen hängt an
der Zeit seiner WM_KEYDOWN und TranslateMessage sucht genau diese (32
Plätze, der älteste weicht). Das Zeichen reiht sich vor der nächsten
Eingabe ein, hinter schon übersetzten Zeichen. R_USER 217 gleich,
Gegenprobe Windows 3.11 gleich. In 86Box (asus386, 386DX/40, 4 MB,
AHA-154xC, PowerPoint 4.0 aus dem Office 4.3c des Nutzers) kam
„ppt hallo welt“ mit 0,3 s und „schnell getippt ppp lll“ mit 0,06 s
Abstand ganz an.

### Klick auf ein MDI-Kind (R_MSG „MDI.*“, PowerPoint), leere Liste (R_CTL)

Ein Klick in eine PowerPoint-Folie brachte die Ausnahme 13 in GUI.EXE
(12.12.2026, QEMU): PowerPoint unterklasst den MDI-Client, und wir
schickten ihm beim Klick aus der Hauptschleife WM_MDIACTIVATE. R_MSG
legt jetzt einen Rahmen mit zwei MDI-Kindern an, unterklasst den Client
und klickt per `mouse_event` in das hintere Kind. Windows 3.1: das Kind
wird aktiv, der Client bekommt **kein** WM_MDIACTIVATE. Bei uns vorher
„ja“ (und die Nachricht kam nicht im Task des Programms an); jetzt
gleich. R_MSG 100 gleich.
Auf Bitte des Kollegen (WordPerfect) misst R_CTL `LB_GETITEMRECT` bei
leerer Liste: Windows 3.1 liefert für Index 0 ein Rechteck (1, links/
oben 0), für Index 1 LB_ERR – wie bei uns. R_CTL 353 gleich.

### Aufklapplisten in Access 2.0 (R_MSG „USER.Durch.*“, 17.12.2026)

Vom Nutzer gemeldet (Video, 86Box): im Nordwind-Formular „Artikel“
öffnen die Pfeile von Lieferant/Kategorie keine Liste, F4 auch nicht.
R_CTL hatte das nicht fangen können: es prüft nur die COMBOBOX von
USER, Access zeichnet seine Listen selbst (Klassen OKttbx, ODCombo) und
hängt an Dingen, die R_MSG bis dahin nicht maß. Mit SPY in WfW 3.11
gemessen und in R_MSG nachgebaut (MDI-Kind K, darin Bereichsfenster S
mit HTTRANSPARENT, darin Feld E mit Fokus; Klick per `mouse_event`
auf S; K zeigt in WM_LBUTTONDOWN eine Liste P mit `SetWindowPos`
(SWP_SHOWWINDOW | SWP_NOACTIVATE), fängt die Maus und wartet mit
`GetKeyState` auf das Loslassen). Windows 3.1:
- WM_NCHITTEST geht an S; HTTRANSPARENT gibt den Klick an K weiter.
- Klick in das schon aktive MDI-Kind lässt den Fokus im Feld.
- `SetWindowPos` mit SWP_NOACTIVATE zeigt P, ohne es zu aktivieren.
- Das schon wartende WM_LBUTTONUP geht an P (Fang gilt beim Abholen),
  `GetKeyState(VK_LBUTTON)` meldet die Taste gedrückt, bis es abgeholt
  ist.
Bei uns vorher: kein WM_NCHITTEST, Klick an S; SetFocus auf das Kind
(Access hielt das für ein Verlassen des Feldes); P wurde aktiviert
(Access schließt die Liste dann über seinen CBT-Haken); LBUTTONUP an K,
Taste sofort oben. Jetzt alle zwölf Werte gleich (QEMU), Access öffnet
die Listen und übernimmt die Auswahl.
Gegenprobe Windows 3.11 (erweitert und `WIN /S`, VM 17.12.2026 neu
aufgesetzt): R_MSG gleich, auch die zwölf neuen Werte.

Nachtrag 18.12.2026: nach der Auswahl blieb das Feld leer (vom Nutzer
gemeldet). Access versteckt sein Eingabefeld mit SWP_HIDEWINDOW |
SWP_NOREDRAW und lässt dessen Bild als Feldinhalt stehen. Neue Werte
„USER.Expose.nr.*“ in R_MSG (Soll aus WfW 3.11): Verstecken und Zeigen
eines Kindfensters mit SWP_NOREDRAW machen weder es noch sein
Elternfenster ungültig, das Bild bleibt stehen (`GetPixel` auf dem
Rahmen), ebenso beim Verstecken eines nicht aktiven Popups über dem
Hauptfenster. Bei uns waren Eltern- bzw. Hauptfenster vorher ungültig;
jetzt alle sieben Werte gleich. Gegenprobe Windows 3.11 (erweitert und
`WIN /S`): gleich.

Zweiter Nachtrag 18.12.2026: neue Werte „USER.Durch.Auswahl.*“ – ein
zweiter Klick in die offene Liste P, deren Prozedur auf WM_MOUSEACTIVATE
MA_NOACTIVATE antwortet: P bekommt WM_MOUSEACTIVATE und WM_LBUTTONDOWN,
wird aber nicht aktiv, das Hauptfenster bleibt es. Bei uns aktivierte
die Hauptschleife P vorher schon beim Klick. Soll aus WfW 3.11, AT-DOS
gleich, Gegenprobe Windows 3.11 (erweitert und `WIN /S`) gleich.

Dritter Nachtrag 21.12.2026: „USER.Expose.popup.*“ (Popup ohne
CS_SAVEBITS versteckt: Grund darunter sofort ungültig und gelöscht),
„USER.Expose.sb.*“ (Popup mit CS_SAVEBITS: Bild darunter kommt zurück;
verworfen, wenn darunter per GetDC in den Bereich gezeichnet oder etwas
ungültig wurde, nicht bei Zeichnen daneben oder einem DC ohne Ausgabe)
und „USER.Post.tot.*“ (gepostete Nachricht an ein danach zerstörtes
Fenster wird nicht mehr abgeholt). Anlass Access 2.0. Soll aus WfW 3.11,
AT-DOS gleich, Gegenprobe Windows 3.11 (erweitert und `WIN /S`) gleich.
Dazu „GDI.NeuBitmap.*“: eine neue kompatible Bitmap gleicher Größe hat
den Inhalt der eben gelöschten (grau), eine kleinere ist schwarz.

Nachtrag 23.12.2026: „USER.Expose.sb.kind.*“ (Kind eines versteckten
Popups mit CS_SAVEBITS verstecken, zeigen, ändern: darunter wird nichts
ungültig, das Bild kommt danach zurück). Soll aus WfW 3.11, AT-DOS
gleich, Gegenprobe Windows 3.11 (erweitert und `WIN /S`) gleich.

Vierter Nachtrag 21.12.2026: „USER.Durch.Bild.*“ – Klick in die
Bildlaufleiste der offenen Liste P (MA_NOACTIVATE): P bekommt
WM_MOUSEACTIVATE mit HTVSCROLL (7) und WM_LBUTTONDOWN (513), dazu
WM_VSCROLL, wird aber nicht aktiv. Soll aus WfW 3.11, AT-DOS gleich,
Gegenprobe Windows 3.11 (erweitert und `WIN /S`) gleich.

Nachtrag 24.12.2026: „USER.Seq.Oben.*“ (vom Nutzer gemeldet, Excel 5:
Auswahllisten der Symbolleiste gingen per Maus nicht wieder zu). Ein
Popup ohne Besitzer liegt über dem aktiven Fenster, dann Klick ins
Hauptfenster (Kind mit MA_NOACTIVATE bzw. ohne), SetActiveWindow und
BringWindowToTop: Ein schon aktives Fenster bekommt kein neues
WM_ACTIVATE, Klick und SetActiveWindow lassen auch die Reihenfolge, nur
BringWindowToTop holt es nach vorn. Soll aus Windows 3.11 (erweitert),
AT-DOS gleich. Mausbewegung, WM_NCHITTEST und WM_SETCURSOR sind hier
ausgeblendet.

## Stand Stufe 4 (12.12.2026)

`gui/demo/r_gdi.c` (`R_GDI.EXE`, in RUNALL) zeichnet jeden Fall auf zwei
Bitmaps 64×48: einfarbig (`.m`, CreateBitmap 1 Bit) und
bildschirmgleich (`.f`, 16 Farben). Je Fall PatBlt WHITENESS, SaveDC,
zeichnen, RestoreDC, Objekte löschen; dann GetDIBits (1 bzw. 4 Bit),
CRC-32 ins Protokoll („CRC #nnn“) und das Bild als `GDI\nnn{m,f}.BMP`
neben die EXE (build.sh legt `GDI` auf `build/w16ref.img` an).
`tools/w16gdi.py SOLL IST aus.png [nnn ...]` zählt die abweichenden
Punkte und malt Soll | Ist | Unterschied (Dateinamen ohne Rücksicht auf
Groß-/Kleinschreibung: Windows schreibt `001M.BMP`). Dazu Zahlengruppen
GDI.Map (Abbildungsarten), GDI.Rgn (Regionen), GDI.Farbe und GDI.Farbtab
(GetNearestColor über ein Gitter 9×9×9).

Fälle: Punkte, Linien (auch Beschneiden bei großen Koordinaten), Stifte
(Breite 3/5, Stile, NULL/INSIDEFRAME), ROP2, Rectangle, RoundRect,
Ellipse, Arc, Chord, Pie, Polygon (ALTERNATE/WINDING), Polyline/
PolyPolygon, Vollpinsel in 432 Farben („Raster.0–8“), Schraffuren,
Musterpinsel, PatBlt, FrameRect/InvertRect, ExtTextOut OPAQUE, BitBlt
(ROPs, farbig, einfarbig), StretchBlt, DIBs (4/1 Bit, SetDIBits),
FloodFill, Abbildungen, Regionen (Füllen, Beschneiden).

Erster Vergleich: 112 gleich, 273 ungeklärt. Gefunden und behoben:

- **Hänger**: Linien mit Koordinaten über 16.383 liefen in `cline` in
  eine Endlosschleife (Überlauf in `short`) – jetzt `long`.
- **Gerasterte Vollpinsel** (16 Farben und einfarbig) wie der
  VGA-Treiber von Windows 3.1, aus den 432 Farbmustern abgeleitet und
  punktgenau nachgeprüft (Regel bei `wd_pat` in gdi.c): 8×8-Bayer,
  dunkle und helle Punkte getrennt, einfarbig (R + 2G + B + 4) / 16
  weiße Punkte, 16 und 48 mit eigenem Muster. Vorher mischten wir zwei
  Farben in 4×4.
- **Nächste Farbe** (GetNearestColor, Stifte, Text): Windows 3.1 nimmt
  keine Abstandsregel, sondern stuft nach Helligkeit und Farbton (etwa
  (96,160,255) -> Weiß, (96,224,255) -> Türkis). Eine geschlossene Regel
  fand sich nicht; `rgb2c_calc` nimmt jetzt die gemessene Tabelle
  (Gitter 0, 32, …, 255, Zwischenwerte zum nächsten Gitterpunkt).
- **Einfarbig**: weiß sind die Grundfarben 7 (Hellgrau), 10, 11, 13, 14,
  15, jede andere Farbe über die nächste der 16 (vorher Summe ≥ 384:
  Dunkelgrau wurde weiß, Hellgrün schwarz). GetNearestColor beachtet den
  DC (einfarbige Bitmap -> 0 oder FFFFFFh).
- **GetDIBits 4 Bit**: Farbtabelle in der Reihenfolge von Windows (7 =
  808080h, 8 = C0C0C0h).
- **SaveDC/RestoreDC** sichern auch Füllart, RelAbs, StretchBlt-Art,
  Bogenrichtung und Zeichenabstand; RestoreDC liefert die Stufe.
- **Abbilden** (LPtoDP/DPtoLP und alle Zeichenwege) rundet wie Windows
  (halbe weg von 0) statt abzuschneiden.

Zweiter Schritt (12./13.12.2026):

- **Linien**: die Nebenachse rückt erst, wenn die genaue Lage die Mitte
  überschritten hat (Gleichstand bleibt), `LSTEP` in gdi.c.
- **SetPixel** liefert die Farbe, die der Punkt jetzt hat (einfarbig
  schwarz/weiß), außerhalb -1.
- **Breite Stifte**: an jedem Punkt der dünnen Linie ein Quadrat w × w,
  Endpunkt eingeschlossen (waagerecht/senkrecht punktgleich, schräg ist
  Windows je Zeile einen Punkt breiter – offen); Rectangle mit breitem
  Stift mittig auf dem Rand, PS_INSIDEFRAME innen.
- **ROP2**: alle 16 Arten (vorher nur Kopie, XOR, NOT), auch für die
  Pinselfüllung von Rectangle/Ellipse (Windows wendet die ROP2 dort an).
- **Ellipse**: zuerst als Näherung (Halbachsen (w − ½)/2, |dy| ≤
  yk(dx) + 0,4 oder |dx| ≤ xk(dy) + 0,4; genaue Regel weiter unten);
  Rand = Punkte mit einem Nachbarn draußen. Große und mittlere Ellipsen
  punktgleich, sehr kleine (3×3, 5×9) weichen in den Ecken ab; ohne
  Stift 1 kleiner, flacher als 2 Punkte zeichnet Windows nichts.

Diskette 3 war mit dem größeren GUI.EXE voll – TOUCH und TEE liegen
jetzt auf Diskette 4.

Regionen (13.12.2026): CreateEllipticRgn baut die Zeilen der Ellipse
wie Ellipse ohne Stift (vorher ein Rechteck; Box und PtInRegion jetzt
gleich), höchstens NCLIP (24) Rechtecke – darüber verschmelzen die
ähnlichsten Nachbarzeilen. CombineRgn fasst aneinanderstoßende
Rechtecke zusammen (zwei Hälften ergeben SIMPLEREGION wie bei Windows).
Offen: CreateRoundRectRgn (noch Rechteck), FrameRgn.
RoundRect zeichnet jetzt wie Ellipse (gleicher Rand, gleiche Füllung):
die Ecken sind Viertel einer Ellipse (ew + 2) × (eh + 2), größer als
das Rechteck wird zur Ellipse (R_GDI RoundRect: 977 -> 10 abweichende
Punkte, vorher Polygon aus Bogenpunkten).

Bögen (13.12.2026; Endpunkte und Füllung seit 24.12.2026 genauer, siehe
„Bögen“ unten; `arc_draw` in gdi.c, R_GDI Arc/Chord/Pie
punktgleich): Rand der Ellipse wie Ellipse; Anfangs- und Endpunkt ist
der Randpunkt, der dem Strahl von der ganzzahligen Mitte
((l + r − 1)/2, (t + b − 1)/2) zum angegebenen Punkt am nächsten liegt;
der Bogen sind die Randpunkte gegen den Uhrzeigersinn vom Anfangs- bis
einschließlich Endpunkt. Arc lässt den Endpunkt weg (wie LineTo), Chord
ebenso und zieht vom letzten Punkt die Sehne zum Anfang (Endpunkt
eingeschlossen), Pie zieht Anfang -> Mitte -> Endpunkt. Gefüllt werden
die Ellipsenpunkte streng innerhalb von Sehne bzw. Keil, der Stift
darüber. Gleicher Anfangs- und Endstrahl = ganze Ellipse. Dabei
berichtigt: der Rand der oberen Ellipsenhälfte war nur einen Punkt
breit (Nachbar oben/unten draußen = Maximum, nicht Minimum der
Nachbarzeilen); RoundRect damit punktgleich. Pfade (BeginPath) nehmen
Bögen weiter als Vieleck auf. Stand: R_GDI 337 gleich, 2 frei,
46 ungeklärt.

Ellipse genau (13.12.2026, `ell_l`/`ex_build` in gdi.c): Windows 3.1
zeichnet nach dem Mittelpunktverfahren mit ganzen Halbachsen
a = (w′ − 1)/2, b = (h′ − 1)/2 der ungeraden Größe (w′ = w bzw. w − 1);
bei gerader Breite oder Höhe wird die Mittelspalte bzw. -zeile doppelt
gezeichnet, flache Ellipsen (b = 0) sind eine volle Zeile. Damit sind
alle gemessenen Größen von 3×3 bis 32×44 punktgleich (vorher Näherung
|dy| ≤ yk(dx) + 0,4, falsch bei 20×20 und den kleinen); über 1023 Punkte
bleibt die Näherung. Rectangle unter 2 Punkten Breite oder Höhe zeichnet
nichts. Diskette 3 war wieder voll – DU und DF liegen jetzt auf
Diskette 4. Stand: R_GDI 343 gleich, 2 frei, 40 ungeklärt.

Regionen, zweiter Schritt (13.12.2026): CreateRoundRectRgn baut die
Zeilen wie die elliptische Region mit Ecken einer Ellipse (w + 1) ×
(h + 1) (vorher ein Rechteck); FrameRgn ist die Region ohne den Teil,
der um w nach links/rechts und h nach oben/unten verschoben noch ganz in
ihr liegt (vorher vier Streifen um die Box). Eine Region (und die
Beschneidung je DC) fasst jetzt 48 statt 24 Rechtecke (`NCLIP`): bei 24
fielen nach ExcludeClipRect bzw. CombineRgn XOR ganze Teile weg
(Rgn.Clip ohne untere Ellipse, Rgn.Fuellen ohne XOR-Teil); GUI.EXE wird
dadurch ~13 KB größer, DGROUP nicht (`clip_sub` kopiert in ein fernes
Feld; dabei zwei Felder berichtigt, die ohne zweites `__far` in DGROUP
lagen: `rgt2` mit 386 Byte). Rgn.Fuellen 500 -> 50, Rgn.Clip
149 -> 18 abweichende Punkte; Rest: Windows macht die untere Hälfte
elliptischer Regionen je Seite einen Punkt breiter als die obere (Regel
noch nicht gefunden). WHERE und TRACERT liegen jetzt auf Diskette 4.

Pinsel bei PatBlt/BitBlt (13.12.2026): Rasteroperationen mit einem
gerasterten Vollpinsel (etwa GRAY_BRUSH) nehmen jetzt das Raster wie
PATCOPY – ohne Quelle über `pat_core`, mit Quelle in `fast_row` über
das ausgerichtete Muster (`pat_prep`, `blt_pd`). Vorher galt die
nächste Vollfarbe (PATINVERT mit Grau tat einfarbig nichts, DPa
schwärzte). R_GDI PatBlt und BitBlt.ROPs punktgleich; Stand R_GDI
345 gleich, 2 frei, 38 ungeklärt.

DrawFocusRect (13.12.2026) ist gepunktet wie bei Windows 3.1: jeder
zweite Punkt (x + y ungerade) wird invertiert, die vier Kanten sind
voll, die Ecken kippen dabei zweimal (vorher durchgehend invertiert).
InvertRect nimmt gekippte Rechtecke an. R_GDI FrameRect.InvertRect
punktgleich; Stand 347 gleich, 2 frei, 36 ungeklärt.

Vielecke (13.12.2026): ALTERNATE/WINDING nach Windows 3.1 – WINDING
zählt die Umlaufzahl (Kantenrichtung je Schnittpunkt), vorher galt
immer gerade/ungerade. Gefüllt wird mit gerastertem Pinsel wie bei
den übrigen Formen. PolyPolygon füllt alle Ringe in einem Durchgang
und schließt die Ringe nicht (Windows 3.1 zieht weder für Füllung noch
für den Umriss eine Schlusskante); bis 32 Ringe, darüber und bei
Pfadaufzeichnung Ring für Ring über Polygon. R_GDI PolyPolygon
punktgleich, Polygon.WINDING bis auf 2 Punkte auf der Schlusskante
(Gleichstandsregel steiler Linien nach oben, offen); Stand 349 gleich,
2 frei, 34 ungeklärt. Geprüft in QEMU (Programmlogik).

Strecken (13.12.2026): neuer Messfall `GDI.Stretch.*` in R_GDI (1.904
Zuordnungen, in WfW 3.11 gemessen): je Quellbreite S (2–16) und
Zielbreite D (1–40) die Nummer des Quellpunkts je Zielpunkt, waagrecht
und senkrecht, farbig, einfarbig (mono → mono, farbig → mono, mono →
farbig), gespiegelt, BLACKONWHITE/WHITEONBLACK und StretchDIBits. Regel
(`sm_e`/`sm_grp` in gdi.c): Zielpunkt d nimmt floor((d S + e) / D).
Farbig: Strecken e = S/2 − 1 (senkrecht + 1), Stauchen e = S − D/2
(senkrecht − 1), also der letzte Punkt der Gruppe. Ist eine Seite
einfarbig: Strecken e = D mod S (senkrecht (S − 1)/2), Stauchen der
erste Punkt der Gruppe mit f = S mod D (senkrecht (D − 1)/2). D = S + 1:
e = S − 1, D = S − 1: e = 0. Gespiegelt (Vorzeichen von Ziel und Quelle
verschieden, auch nur eine Achse): beide Achsen nach der farbigen Regel
ohne Sonderfälle, Ziel x + w + 1 .. x, Quelle von rechts.
BLACKONWHITE/WHITEONBLACK fassen beim Stauchen die Gruppe mit UND bzw.
ODER zusammen (16 Farben in der Bitfolge des VGA-Treibers, dort ist 7 =
808080 und 8 = C0C0C0). Dazu: StretchDIBits auf eine einfarbige Bitmap
wandelt die Farbtabelle wie Windows (weiß = 7, A, B, D, E, F, vorher fast
alles schwarz); ExtFloodFill mit gerastertem Pinsel füllt die ganze
Fläche (vorher eine Zeile); Schraffur waagrecht/senkrecht in Zeile bzw.
Spalte 4 (vorher 3). SetDIBitsToDevice auf eine Speicher-DC: Windows
3.1 (VGA-Treiber) liefert −1 und zeichnet nichts, AT-DOS zeichnet –
`gewollt` in `abweich.txt`, R_GDI ruft es dafür in eine eigene Bitmap.
Stand R_GDI 2.262 gleich, 8 frei/gewollt, 19 ungeklärt. Geprüft in QEMU
(Programmlogik); Gegenprobe Windows 3.11 für `GDI.Stretch.*` noch nicht
gelaufen.

Linien (13.12.2026): neue Messfälle `GDI.Linie.*` (Gleichstand je
Richtung) und `GDI.Stil.*` (Linienstile in 11 Lagen, Folge von LineTo,
einfarbige Stift- und Lückenfarbe). Gleichstand: als wäre die Linie von
oben nach unten gezogen, dort ohne Schritt – nach unten bleibt die
Nebenachse, nach oben springt sie (`LSTEP_INIT`, e startet bei 1).
Behebt die letzten Punkte von Polygon.ALTERNATE/WINDING und die Linie
in Map.ANISO. Stile (`sline`): Muster aus 8 Bit (PS_DASH E7h, PS_DOT
55h, PS_DASHDOT 27h, PS_DASHDOTDOT 57h, Bit 0 zuerst), ein Bit = 12
Einheiten; flache Linien (4 dy ≤ 3 dx) zählen 3 je Schritt in x, steile
4 je Schritt in y ab −4; jedes LineTo beginnt neu; Lücken bei OPAQUE in
der Hintergrundfarbe – einfarbig nimmt Windows dafür das Rot-Bit der
nächsten der 16 Farben in seiner Nummerierung (C0C0C0 schwarz, 808080
weiß; eine Eigenheit des VGA-Treibers, nachgebildet). Stand R_GDI 2.346
gleich, 8 frei/gewollt, 13 ungeklärt. Geprüft in QEMU (Programmlogik).

Regionen (13.12.2026): Die untere Hälfte gefüllter Ellipsen ohne Rand
(elliptische und runde Regionen, Ellipse mit NULL-Stift) ist bei
Windows 3.1 je Seite einen Punkt breiter, aber nie breiter als die Zeile
darüber: halbe Breite = min(oben[dy] + 1, oben[dy − 1]) mit der
Tabelle des Mittelpunktverfahrens (`ell_bot` in `ell_l`). FrameRgn
nimmt auch die schrägen Verschiebungen (w, hh) weg – sonst fehlen die
Innenecken runder Regionen. Rgn.Clip, Rgn.Fuellen und die NULL-Ellipse
in Stift.Null.Inside damit punktgleich; Stand R_GDI 2.350 gleich, 8
frei/gewollt, 9 ungeklärt. Geprüft in QEMU (Programmlogik).

Breite Stifte (13.12.2026): schräge Linien setzen wie bisher an jedem
Punkt ein Quadrat w × w, ab dem zweiten Punkt aber in der Hauptrichtung
einen Punkt länger zum Anfang hin (Windows ist je Zeile einen Punkt
breiter), und der Gleichstand macht anders als bei dünnen Linien immer
einen Schritt (`wline`). Gemessen nur an flachen Linien nach rechts
unten (Stift.3/.5); steile Linien sind entsprechend in y verlängert –
angenommen, nicht gemessen. Stand R_GDI 2.354 gleich, 8 frei/gewollt,
5 ungeklärt (INSIDEFRAME-Ellipse, ROP2.rot.f, Ellipse in Map.ANISO).
Geprüft in QEMU (Programmlogik).

Ellipse mit breitem Stift (13.12.2026): Ring = gefüllte Ellipse minus
die um die Stiftbreite verkleinerte (innen der Pinsel), bei
PS_INSIDEFRAME im Rechteck, sonst mittig auf dem Rand wie bei
Rectangle. Stift.Null.Inside bis auf zwei Punkte gleich: Windows nimmt
bei gerader Breite rechts in der unteren Hälfte je einen Punkt anders
(außen Zeile 43 einen weniger, innen Zeile 40 einen mehr) – Regel aus
dem einen Fall nicht ableitbar, bleibt ungeklärt. RoundRect mit
breitem Stift unverändert (Rahmen 1 Punkt). Geprüft in QEMU.

ROP2 mit 16 Farben (13.12.2026): XOR und die seltenen ROP2 rechnen mit
den Farbnummern in der Zählung von Windows (7 = 808080, 8 = C0C0C0,
`sw78` vor und nach der Verknüpfung) – XOR mit 808080 ergab sonst die
Gegenfarbe (ROP2.rot.f). XOR auf 16-Farben-Zielen geht dafür Punkt für
Punkt. Stand R_GDI 2.355 gleich, 4 ungeklärt. Geprüft in QEMU.

Ellipsengrößen (13.12.2026): neue Messfälle `GDI.EllMap.*` (Ellipse in
acht Abbildungen, je Zeile linker/rechter Rand) und `GDI.EllSize.w.h`
(140 Größen von 5×5 bis 62×47, linker Rand je Zeile). Die Abbildung
war nicht schuld an Map.ANISO: die Ellipse 23×17 sieht in MM_TEXT
genauso aus. Das Mittelpunktverfahren wechselt bei Windows in den
steilen Teil, sobald b²(2x − 1) ≥ a²(2y − 1) (vorher a²(2y − 1) ≤
2b²(x + 1)); damit 138 von 140 Größen und Map.ANISO gleich. Offen:
die flachen 8×5 und 29×9 (Windows dort in der Mitte einen Punkt
breiter) und die zwei Punkte in Stift.Null.Inside. Stand R_GDI 2.503
gleich, 8 frei/gewollt, 4 ungeklärt. Geprüft in QEMU (Programmlogik);
Gegenprobe Windows 3.11 (erweitert und Standardmodus, 13.12.2026):
alle 2.515 R_GDI-Werte, auch `GDI.Stretch.*`, `GDI.Linie.*`,
`GDI.Stil.*`, `GDI.EllMap.*` und `GDI.EllSize.*`, gleich WfW 3.11.

Restfälle Ellipse (13.12.2026): neue Messfälle `GDI.EllFlach.*` (190
flache und schmale Größen), `GDI.EllRechts.*` (rechter Rand gerader
Breiten, 72 Größen) und `GDI.EllRing.*` (24 Ellipsen mit breitem
Stift: Breite 3/5, PS_SOLID/PS_INSIDEFRAME, je Zeile Außen- und
Lochränder). Ergebnis: Ellipsen mit drei Zeilen (b = 1) hat Windows
außen je einen Punkt kürzer als die Mitte (`ex_build`); der rechte Rand
ist bei allen geraden Breiten der Spiegel des linken. Offen (37
ungeklärt): fünf kleine Größen des Mittelpunktverfahrens (7/8×5–6,
9/10×9–10, 16×11–12, 29×9–10, 7/8×32 – keine Variante der
Entscheidungsregel trifft sie, ohne andere zu brechen), Ringe mit
PS_SOLID (Windows zieht den Rand offenbar als breiten Pfad, weder
Ellipse minus Ellipse noch Quadrate entlang des Randes passen) und je
zwei Punkte rechts unten bei kleinen INSIDEFRAME-Ringen; große
INSIDEFRAME-Ringe (33×44, 40×30, 50×20) gleich. Geprüft in QEMU;
Gegenprobe Windows 3.11 (beide Modi): alle 2.801 R_GDI-Werte gleich.

Messprogramm R_ELL und Linienstile an Bögen (17.12.2026, Fahrplan
Schritt 5 auf `main`): `gui/demo/r_ell.c` (`R_ELL.EXE` auf
`build/w16ref.img`, nicht in RUNALL) misst ohne Bilder. `/X`: alle
Ellipsen 1–72 × 1–64 (je Zeile linker und rechter Rand, 4.224 Größen)
und 288 Ringe mit breitem Stift (PS_SOLID/PS_INSIDEFRAME, Breite 2–7);
`/S`: Ellipse, Arc (vier Anfänge), Chord, Pie, RoundRect und Rectangle
mit PS_DASH/DOT/DASHDOT/DASHDOTDOT, je Zeile als Hex. Befunde:
das Mittelpunktverfahren trifft 1.113 von 1.152 ungeraden Größen, die
übrigen weichen nur im flachen Teil ab; ein Modell „oberer Lauf von
(0, b) mit x-Schritten, steiler Lauf von (a, 0) mit y-Schritten,
Vereinigung“ erklärt alle Größen außer a = 1, offen bleibt, wo beide
Läufe enden (kein Steigungs-, 45°-, Zeilen- oder Begegnungskriterium
passt) – die Ellipsen-Grundregel bleibt deshalb wie sie ist
(Entscheidung des Nutzers, 17.12.2026). Ringe: die Unterseite ist je
Seite einen Punkt breiter wie bei `ell_bot`.
Linienstile an Ellipse und Bögen (umgesetzt, `ell_sty` in gdi.c): der
Rand zählt als Punktfolge gegen den Uhrzeigersinn ab dem Anfangspunkt
(Ellipse: rechts auf der Mittelzeile, bei gerader Höhe der oberen),
dort −1, je Schritt +3, wenn die Zeile bleibt, sonst +4; ein Bit des
Musters = 12 wie bei Linien. Trifft alle gemessenen gestrichelten
Ellipsen und Bögen, deren voller Rand schon gleich ist, außer
100 × 90 (wenige Punkte) und Bögen mit Anfang mitten in der oberen bzw.
unteren Zeile von 44 × 36 (je ein Punkt). Sehne, Keilkanten,
Rectangle und RoundRect seit 24.12.2026 ebenso („Gestrichelte Kanten“
unten). Geprüft in QEMU (Programmlogik), R_MF „Linien“ gleich.
Ebenso aus R_ELL und R_MF „Flaechen“ (17.12.2026): Chord zieht die
Sehne ab dem Endpunkt, wenn dieser genau auf dem Strahl oder davor
liegt, sonst ab dem letzten Bogenpunkt (STY.5.0.44.36; seit 24.12.2026
abgelöst durch genaue Endpunkte, „Bögen“ unten); Vieleck-Füllung
rundet die Kante je Zeile auf floor(x + ½), also halbe Punkte immer nach
rechts (vorher von der Ecke weg; `pfill`, jetzt in GDI2_TEXT); Ellipsen
2 Punkte breit sind über die ganze Höhe 2 breit (`ex_build` a = 0,
vorher 4 breit in der Mitte). R_ELL /X danach: 156 von 4.224 Größen
anders (vorher 217). Die beiden letzten R_MF-Bilder hängen nur noch an
der Grundregel (Ecken 10 × 10 im RoundRect, Pie 24 × 24).

Gemessene Tabelle für die Grundregel (18.12.2026, Entscheidung des
Nutzers: Tabelle statt weiterer Regelsuche): Das Mittelpunktverfahren
in `ex_build` trifft bei den ungeraden Größen bis 71 × 63 (a ≤ 35,
b ≤ 31) alle bis auf 39; deren abweichende Zeilen (66 Einträge zu je
a, b, dy, halbe Breite, 264 Byte fern) stehen in `ex_ftab`, `ex_fix`
(GDI2_TEXT) setzt sie nach dem Verfahren ein. Gerade Größen folgen
daraus (Mittelspalte/-zeile doppelt), 1 Punkt breit oder hoch zeichnet
nichts. Damit R_ELL /X: alle 4.224 Größen wie WfW 3.11 (vorher 156
anders); RING 232 von 288 anders (vorher 240). RUNALL: R_MF 0
ungeklärt, R_GDI 20 (nur noch Ringe mit breitem Stift, dazu zwei Punkte
in Stift.Null.Inside); alle übrigen Reihen 0. Größere Ellipsen bleiben
beim Verfahren (Näherung). Geprüft in QEMU (Programmlogik).

Ringe (24.12.2026, `shp_lr`/`shp_ring` in gdi.c): Ellipse und RoundRect
mit breitem Stift sind bei Windows 3.1 doch Form minus Loch (im Loch der
Pinsel) – nur gibt es drei Arten von Formen, alle aus derselben Tabelle
der halben Breiten T[d] (`ex_build`, d = Zeilen ab der Mitte):

- **Dünner Rand**: Halbachsen (w − 1)/2 und (h − 1)/2; bei gerader Größe
  ist die Mittelspalte/-zeile doppelt.
- **Region, NULL-Stift, breiter PS_SOLID-Stift** (außen und Loch):
  Halbachsen w/2 und h/2, abgerundet; bei gerader Größe *fehlt* die
  Mittelspalte/-zeile. Untere Hälfte je Seite T[d] + 1, höchstens
  T[d − 1].
- **Breiter PS_INSIDEFRAME-Stift**: wie der dünne Rand, nur rechts unten
  endet die Form anders. Ungerade Höhe: in der ersten Zeile mit
  T[d] − T[d + 1] ≥ 2 reicht sie rechts nur bis T[d + 1] + 1. Läuft die
  Ellipse oben in eine Spitze aus (T[b] = 0), fehlen bei ungerader Breite
  die Spitzen, und rechts unten endet sie einen Punkt früher. 5 × 9 folgt
  keiner Regel und steht als Einzelfall im Code. RoundRect hat diese
  Eigenheit nicht.

PS_SOLID der Breite p: außen w + p − 1 ab −p/2, Loch w − p − 1 ab
−p/2 + p; Ecken (cw ± p)/2. Ist die Ecke kleiner als der Stift, hat das
Loch gerade Ecken und ist 1 größer. PS_INSIDEFRAME: Loch w − 2p, Ecken
(cw − 2p)/2. Die Ecken von RoundRect haben immer die Halbachsen cw/2 und
ch/2, gleich ob dünner Stift, NULL-Stift oder Region (vorher cw + 2 bzw.
cw + 1). RoundRect mit breitem Stift zeichnete vorher nur 1 Punkt.

Neue Messungen: `R_ELL /Rm` (m = 0–7: Ellipsen 2–46 × 2–46 je Stift)
und `/Kmg` (RoundRect mit Ecken 1–36 × 1–36, m = Stift, g = Größe), dazu
48 Fälle `GDI.Formen.*` in R_GDI. Verglichen mit Windows 3.11 in QEMU:
16.200 Ellipsen, 7.776 RoundRects und R_ELL /X (4.224 dünne Ellipsen,
288 Ringe) ohne Abweichung; RUNALL R_GDI 2.915 gleich, 8 frei/gewollt,
**0 ungeklärt**. Die neuen R_GDI-Werte sind im erweiterten und im
Standardmodus gleich. Programmlogik, daher nur QEMU. Nicht gemessen:
Formen über 71 × 63 (Näherung wie bisher).

#### Bögen, Sehnen, Tortenstücke und breite Linien (24.12.2026)

Arc, Chord und Pie zeichnen jetzt auch mit breitem Stift wie Windows 3.1
(vorher 1 Punkt breit), dazu dünn mit genauen Endpunkten (`arc_draw`,
`arc_ends`, `arc_wide`, `wline`, `rline` in gdi.c). Regeln, alle an
Windows 3.11 gemessen:

- **Randfolge**: die Randpunkte der dünnen Ellipse gegen den
  Uhrzeigersinn, die Mitte ist ganzzahlig ((w − 1)/2, (h − 1)/2).
- **Endpunkte**: von den beiden Randpunkten, zwischen denen der Strahl
  Mitte–Zielpunkt durchgeht, zählt der, der dem *Zielpunkt* näher liegt;
  bei Gleichstand am Anfang der hintere, am Ende der vordere. Dünne Arcs
  und Chords lassen den Endpunkt weg. Liegen die Strahlen dicht
  beieinander, entscheiden sie (nicht die Randpunkte), ob der Bogen fast
  ganz herum geht oder leer ist. Zielpunkt gleich Mitte oder Rechteck bis
  2 Punkte: nichts.
- **Breiter Stift**: der Stift an jedem Randpunkt, Endpunkt inbegriffen.
  Bis Breite 5 ist er ein Quadrat, an schrägen Schritten ist die untere
  Stelle zum oberen Punkt hin 1 breiter; ab 6 ist er rund (Tabelle
  `pn_tab` für 6–24, darüber die Form einer Region). PS_INSIDEFRAME: um
  p/2 kleineres Rechteck, gleiche Mitte. Sehne und Keilkanten sind breite
  Linien; jeder Bildpunkt wird nur einmal gezeichnet (Maske, R2_NOT).
- **Breite Linien**: bis Breite 5 der eckige Stift wie oben. Ab 6 runde
  Enden, dazwischen links und rechts je die dünne Linie, verschoben um
  den Berührpunkt des Stifts; der hängt nur von der Steigung ab
  (Grenzen ½, 1, 2; `ln_tab`).
- **Fläche** von Chord und Pie: das Vieleck aus den Randpunkten (Pie dazu
  die Mitte), auch ohne Stift und dann nicht 1 kleiner. Vieleck-Kanten,
  die flacher als 45° sind, gehen je Zeile bis zum letzten Punkt der
  Kante in dieser Zeile, die erste Zeile hat nur den Eckpunkt (`pfill`).
- Rectangle mit breitem Stift behält eckige Ecken.

Messungen: `R_ELL /Bf` (feste Winkel), `/Zg` (je 900 zufällige kleine
Bögen mit Grenzfällen), `/Lg` (je 900 zufällige Linien, Stift 2–24), dazu
84 Fälle `GDI.Bogen.*` in R_GDI. Ergebnis gegen Windows 3.11 in QEMU:
alle 43.500 Bildzeilen der festen Winkel gleich; von 2.700 zufälligen
Bögen 28 anders (meist
PS_INSIDEFRAME in Rechtecken, die kleiner als der Stift sind; vor den
gestrichelten Kanten 68); Linien bis
Breite 5 alle gleich, ab 6 rund 93 % gleich, der Rest in einzelnen Zeilen
1 Punkt. RUNALL ohne ungeklärte Fälle, die neuen Werte sind im
erweiterten und im Standardmodus gleich. Programmlogik, daher nur QEMU.
Offen: Stifte über 24 (Näherung).

**Gestrichelte Kanten** (24.12.2026, `sline`/`sl_c` in gdi.c): Windows
zählt das Muster über die Ecken weiter, statt an jeder Kante neu zu
beginnen – bei Polyline, Polygon, Rectangle, Chord, Pie und RoundRect;
nur LineTo beginnt immer bei 0.
- Flache Linie: je Punkt +3. Steile (4·dy > 3·dx): je Zeile +4, nach dem
  ersten Punkt einmal −1. Ein Bit des Musters = 12, Umlauf 96.
- Steil, aber breiter als hoch: die dx − dy Schritte ohne neue Zeile
  zählen auch je 4, bei Linien nach links am Anfang, nach rechts am Ende.
- Rectangle beginnt links oben im Uhrzeigersinn; Chord: Bogen, dann Sehne
  vom End- zum Anfangspunkt; Pie: Bogen, Kante zur Mitte, Kante zum
  Anfang; RoundRect wie die Ellipse ab der rechten Seite am Ende der
  oberen Ecke gegen den Uhrzeigersinn (`ell_sty`).

Gegen Windows 3.11 in QEMU gemessen: 900 zufällige Rechtecke und 900
geschlossene Linienzüge gleich, von 900 zufälligen Linienzügen aus drei
Punkten 898; `R_ELL /S` von 411 auf 37 andere Zeilen (31 davon Ellipse
100 × 90, der Rest ein Punkt je Zeile, vor allem Pie 20 × 20). Dazu 60
Fälle `GDI.Kanten.*` in R_GDI, im erweiterten und im Standardmodus
gleich. Programmlogik, daher nur QEMU.

Gegenprobe (13.12.2026): Windows 3.11 im erweiterten und im
Standardmodus liefert für R_GDI dieselben Bilder und Werte wie WfW 3.11
(385 gleich), `tests/win16/gegenprobe/`. Auf Bitte der
Programmtest-Sitzung neu gemessen: INT 21h 4Eh/4Fh (R_KRNL
„KERNEL.File.Find.AX.*“: Erfolg AX = 0, kein Treffer/Ende CF + 18,
fehlender Pfad CF + 3) und GetClassWord mit GCW_CBWNDEXTRA/
GCW_CBCLSEXTRA (R_USER) – AT-DOS gleich.

### Text und Schriften (R_TXT, 14.12.2026)

Auftrag des Nutzers (13.12.2026): die Testreihe erst in die Breite –
Text/Schriften, Metadateien, Drucker-DCs, Paletten, Zwischenablage/DDE/
OLE/Hooks –, die übrigen Ellipsenpunkte von R_GDI zum Schluss.
`gui/demo/r_txt.c` (`R_TXT.EXE`, in RUNALL) lädt per AddFontResource
eine eigene Rasterschrift `R_TEST.FON` neben der EXE, die build.sh mit
`tools/mkfon.py` erzeugt (NE-Bibliothek mit FONTDIR und vier FONT-
Ressourcen im FNT-2.0-Format: RTProp 10 und 16 Punkte hoch, RTProp fett
10, RTFix 12 mit fester Breite; Zeichen sind Muster aus dem Zeichencode,
jedes anders, Breiten verschieden). So zeichnen Windows und AT-DOS
dieselben Zeichenbilder, und Text lässt sich punktgenau vergleichen.
Gemessen: Schriftwahl über CreateFont (63 Anfragen: Höhen, negative
Höhen, 0, Gewichte 100–900, kursiv/unterstrichen/durchgestrichen) mit
GetTextMetrics/GetTextFace/GetTextExtent, GetCharWidth, Zeichenabstand,
Blocksatz, Tabulatoren, DrawText DT_CALCRECT, EnumFonts und 15 Bilder
(TextOut mit Ausrichtung und TA_UPDATECP, Hintergrund, Farben,
ExtTextOut mit Rechteck und Abständen, künstlich fett/kursiv/
unterstrichen, vergrößert, Ersatzzeichen, Beschnitt, DrawText,
TabbedTextOut, Umbruch).

Erster Vergleich: 55 gleich, 87 ungeklärt. Regeln von Windows 3.1, alle
gemessen und umgesetzt (`gui/ttf.c` rs_realize/rs_glyph, `gui/gdi.c`,
`gui/misc.c`, `gui/user.c`):
- **Größe**: jede Größe der Familie wird ganzzahlig vergrößert, Faktor
  = verlangte Höhe / Höhe der Datei, gerundet (x,5 ab), 1–8; es gilt
  die größte, die nicht höher ist als verlangt, sonst die kleinste
  (lfHeight < 0 vergleicht ohne internen Abstand, 0 wie -16).
  Waagrecht höchstens fünffach; Abstände und Seitenverhältnis
  (`tmDigitizedAspect`) wachsen mit.
- **Gewicht**: bei gleicher Höhe der kleinere Abstand zum verlangten
  Gewicht, 150 weniger, wenn fett nachgebildet wird (verlangt ≥ 200 mehr
  als die Datei; `tmWeight` + 300, Ziffern + 1, Überhang 1). Auf einer
  schon fetten Datei ändert das nur die Maße (Windows-Eigenheit).
- **Kursiv nachgebildet**: Zeile y um (Höhe − 1 − y) / 2 nach rechts,
  Überhang (Höhe − 1) / 2; Unter- und Durchstreichen werden mitgeschert,
  ihre Länge = Breite + fetter Überhang; beide Linien zugleich möglich.
- **Maße**: `tmDefaultChar`/`tmBreakChar` = erstes Zeichen + Wert der
  Datei, `tmPitchAndFamily` roh aus der Datei, `tmUnderlined`/
  `tmStruckOut` FFh, GetTextFace der echte Name; Zeichen außerhalb des
  Bereichs (auch < 32) zeichnen und messen als Ersatzzeichen;
  GetTextExtent("") = 0/0 und mit Überhang, GetCharWidth je Zeichen
  mit Überhang. AddFontResource liefert die Zahl der Größen.
- **Zeichenabstand**: positiv hinter jedem Zeichen, negativ nicht hinter
  dem letzten. **Blocksatz**: Rest über einen Fehlerterm ab n / 2 + 1
  (Abzug je Leerzeichen, Zusatzpunkt bei ≤ 0); TextOut führt ihn über
  den Aufruf hinaus fort, GetTextExtent nicht.
- **TA_UPDATECP mit TA_RIGHT** setzt die Position nach links;
  ExtTextOut mit Abständen richtet nach der Summe ohne den letzten plus
  dessen Breite aus; bei OPAQUE wird die Zeichenzelle auch zusätzlich zu
  ETO_OPAQUE gefüllt (mit ETO_CLIPPED beschnitten).
- **Tabulatoren** (TabbedTextOut/GetTabbedTextExtent): ohne Tabelle und
  hinter dem letzten Stopp alle 8 × gerundete mittlere Breite von A–Z,
  a–z; ein einzelner Wert ist der Abstand, gerechnet vorzeichenlos (ein
  Ursprung rechts vom Text landet daher auf 65536 mod Abstand).
  DrawText DT_EXPANDTABS nimmt dagegen 8 × `tmAveCharWidth` (DT_TABSTOP:
  Hochbyte, die anderen Schalter im Hochbyte gelten dann nicht).
- **DrawText DT_WORDBREAK**: passt das Leerzeichen am Umbruch noch in
  die Zeile, gehört es zu ihr, sonst beginnt die nächste Zeile damit
  (DT_CALCRECT zählt es trotzdem zur Breite); zu lange Wörter werden
  nicht geteilt; zentriert wird abgerundet.

Fall „Höhe 200 bei RTFix“ (Windows weicht auf Arial aus) ist nicht im
Test. Stand: R_TXT 239 gleich, 0 ungeklärt; die übrigen Tests
unverändert (R_GDI 37 ungeklärt wie zuvor). Gegenprobe Windows 3.11
(erweitert und Standard): alle 239 R_TXT-Werte gleich. Geprüft in QEMU
(Programmlogik), Rauchtest Notepad.

Stand nach dem ersten Schritt: R_GDI 303 gleich, 2 frei (RectInRegion/RectVisible
„teils“: Windows liefert 0101h), 80 ungeklärt. Offen: Stifte (Breite,
Stile, Bresenham-Regel bei Gleichstand), ROP2, Ellipsen/Bögen/RoundRect
und elliptische Regionen, WINDING, PolyPolygon, Schraffuren, BitBlt-ROPs
mit Pinsel, StretchBlt-Arten, SetDIBitsToDevice auf Speicher-DCs
(Windows: -1), FloodFill, SetPixel-Rückgabe auf einfarbigen Bitmaps,
CombineRgn mit nebeneinanderliegenden Rechtecken (Windows:
SIMPLEREGION). Geprüft in QEMU (Programmlogik), Sollwerte aus WfW 3.11.

### Metadateien (R_MF, 14.12.2026)

`gui/demo/r_mf.c` (`R_MF.EXE`, in RUNALL) zeichnet zehn Metadateien auf
(Zustand, Linien, Flächen, Text mit `R_TEST.FON`, Beschneidung,
Regionen, Bitmaps/Musterpinsel, Palette, skaliert, Datei) und gibt jede
über GetMetaFileBits Wort für Wort aus (Kopf, je Satz Nummer, Länge,
Werte; DIB-Sätze ganz), dazu die Rückgaben der Aufrufe auf dem
Metadatei-DC, EnumMetaFile (Satzfolge, belegte Plätze der Handle-
Tabelle) und das Abspielen als Bild wie in R_GDI (`MF\nnnm.BMP`/`f`).
Zufall bei Windows maskiert der Test: Bytes hinter der Null im
Schriftnamen, Wort 2 von META_CREATEREGION (Zähler), Füllbytes der
DIB-Zeilen. GetMetaFile auf eine fehlende Datei hält Windows 3.1 trotz
SetErrorMode an – nicht im Test.

Gemessen (Regeln wie Windows 3.1, umgesetzt in `gui/g16x.c`/`gdi.c`):
- Ein Metadatei-DC zeichnet nichts (`dcv[].used` = 2, `dptr` liefert 0).
  Set-Aufrufe, SaveDC/RestoreDC, Offset/Scale-Aufrufe, Clip-Aufrufe,
  Zeichnen und RealizePalette liefern 1; Abfragen (GetMapMode, GetBkColor,
  GetCurrentPosition, GetTextExtent …) 0; GetDeviceCaps nur TECHNOLOGY =
  5 (DT_METAFILE). SelectObject liefert das vorher gewählte Objekt der
  Art (am Anfang BLACK_PEN, WHITE_BRUSH, SYSTEM_FONT). FrameRgn kennt
  Windows 3.1 dort nicht: 0, kein Satz.
- Neu aufgezeichnet: SetPolyFillMode (0106), SetRelAbs (0105),
  SetTextCharacterExtra (0108), SetTextJustification (020A),
  Offset-/ScaleWindow/Viewport (020F, 0211, 0410, 0412), OffsetClipRgn
  (0220), TextOut als 0521 (nicht ExtTextOut), PolyPolygon als 0538,
  FillRgn/PaintRgn/InvertRgn (0228/012B/012A), SelectClipRgn als
  CREATEREGION + SELECTOBJECT (die Region vergisst Windows danach – kein
  DeleteObject-Satz), BitBlt/StretchBlt als DIBBITBLT/DIBSTRETCHBLT mit
  der ganzen Quellbitmap als DIB (ohne Quelle 0940 mit einem Wort mehr),
  Musterpinsel als DIBCREATEPATTERNBRUSH (0142), Paletten (00F7 + 0234,
  DEFAULT_PALETTE mit den 20 Grundfarben), DeleteObject (01F0, Platz
  wird frei; feste Objekte nicht).
- CREATEFONTINDIRECT nimmt LOGFONT nur bis zum Namen: (Länge + 21) / 2
  Worte. CREATEREGION: Streifen gleicher x-Werte von oben nach unten
  (Zahl, y0, y1, x-Paare, Zahl), Kopf 0, 6, Zähler, 0, Bytes = Worte · 2
  + 2, Streifen, größte Zahl, Hülle.
- Datei-Metadateien: das Handle hat im Kopf Art 2 (CloseMetaFile mit
  Namen, GetMetaFile, CopyMetaFile in eine Datei), die Datei Art 1;
  CopyMetaFile in den Speicher aus einer Datei-Metadatei zählt im Kopf 3
  Worte mehr.
- Abspielen: DIBBITBLT/DIBSTRETCHBLT ohne DIB erst ab Länge > 12 bzw. 13
  erkennen; Musterpinsel aus dem DIB; Regionen aus den Streifen;
  SELECTOBJECT einer Region = SelectClipRgn.
- Nebenbei im GDI: TA_RIGHT zieht den Überhang (künstlich fett) mit ab;
  WINDING mit offenen Ringen, deren Umlauf nicht auf 0 zurückkehrt,
  füllt bis zur letzten Kante; PATINVERT mit NULL_BRUSH ändert nichts.

Stand: 308 gleich, 1 gewollt (eigene Systemschrift bei GetObject),
4 ungeklärt – nur Bildpunkte, die zu den GDI-Sonderfällen am Schluss
gehören: gestrichelte Bögen (PS_DOT auf Arc, Windows zählt anders als
bei Linien), Endpunkt einer Sehne bei gerader Ellipsenhöhe, ein
Gleichstand auf einer steilen Kante. Seit 17.12.2026 zählen gestrichelte
Bögen wie Windows (`ell_sty`, Abschnitt „Stand Stufe 4“): 310 gleich,
2 ungeklärt (Bild „Flaechen“: nur noch die Ellipsen-Grundregel bei
10 × 10 und 24 × 24; Sehne und Vieleck-Füllung dort berichtigt). Gegenprobe Windows 3.11 erweitert
und Standard: alle 313 Werte gleich.

### Drucker-DCs (R_PRN, 14.12.2026)

`gui/demo/r_prn.c` nimmt den Vorgabedrucker aus `[windows] device=`.
In der WfW-VM ist dafür „HP LaserJet Series II“ (HPPCL.DRV, UNIDRV.DLL
von der WfW-CD, `spooler=no`, Anschluss LPT1:) eingerichtet; unter
AT-DOS ist es der eingebaute „AT-DOS Laserdrucker“. Was am Treiber
hängt (Seitengröße, Ränder, RASTERCAPS, Schriften, QUERYESCSUPPORT je
Escape), steht als Umgebung (`env.`) nur gegenübergestellt; verglichen
werden die treiberunabhängigen Regeln. Ausgaben gehen über
`DOCINFO.lpszOutput` in Dateien auf A:.

Gemessen und umgesetzt (`gui/print.c`, `gui/gdi.c`):

- CreateDC/CreateIC mit unbekanntem Treiber geben 0 – bekannt sind
  ATPCL und jeder Treiber aus `[devices]`.
- Ablauf: StartPage ohne Auftrag 1, EndPage ohne StartPage davor −1
  (NEWFRAME dagegen immer), StartDoc bei offenem Auftrag 0, EndDoc und
  AbortDoc ohne Auftrag (auch doppelt, nach AbortDoc) 1, Escape STARTDOC
  auf einem Auskunfts-DC 1.
- GetNearestColor auf dem einfarbigen Drucker liefert Grau mit der
  Helligkeit (5R + 9G + 2B) / 16 (rot → 4F4F4F).
- QUERYESCSUPPORT auf dem Bildschirm kennt nur sich selbst.
- DeviceCapabilities mit unbekannter Nummer −1.

Gewollt/frei: RC_BANDING (die ganze Seite ist eine Bitmap), der
Gerätename, und ResetDC quer tauscht die Fläche nicht genau (Ränder wie
PCL am logischen Blatt).

Dazu (Bitte der Sitzung mit den selbstladenden Programmen) in R_KRNL
INT 21h 4300h: „C:\“, „A:\“, „C:\.“ und ein Verzeichnis liefern 10h,
„C:“ und „C:\DOS\“ Fehler 3, fehlende Datei 2, fehlender Pfad 3 –
`gui/krnl.c` antwortet jetzt gleich.

### Paletten (R_PAL, 14.12.2026)

`gui/demo/r_pal.c` prüft logische Paletten (Anlegen, Einträge, Größe,
nächster Index, AnimatePalette), die Standardpalette, die Systempalette
(GetSystemPaletteEntries, SetSystemPaletteUse), Realisieren im Vorder-
und Hintergrund, PALETTEINDEX in Pinseln/GetNearestColor/SetPixel und
DIB_PAL_COLORS. Je nach RC_PALETTE schreibt es `R_PAL.LOG` (16 Farben)
oder `R_PAL8.LOG` (256 Farben). Sollwerte für 256 Farben stammen aus
einer Kopie der WfW-VM mit SVGA256.DRV (VDDSVGA.386, VGADIB.3GR von der
CD, `[svga256.drv] resolution=1`), die nur mit QEMU `-vga cirrus`
startet; das Bild ist dort verzerrt, die Werte stimmen.

Gemessen und umgesetzt (`gui/gdi.c`, `gui/g16x.c`), 16 Farben:

- DEFAULT_PALETTE hat 20 Einträge in der Reihenfolge von Windows
  (0–7 Grundfarben, C0DCC0, A6CAF0, FFFBF0, A0A0A4, 808080, dann die
  hellen); DeleteObject darauf liefert TRUE.
- CreatePalette nur mit Version 300h und mindestens einem Eintrag.
- AnimatePalette ändert nur PC_RESERVED-Einträge und nur, wenn die
  Palette schon einmal realisiert wurde (auch ohne Palettengerät).
- GetNearestPaletteIndex(PALETTEINDEX(n)) liefert n; GetNearestColor
  mit PALETTEINDEX geht über die gewählte Palette des DC zur nächsten
  Gerätefarbe, ein Index hinter dem Ende nimmt Eintrag 0.
- Get-/SetSystemPaletteUse ohne RC_PALETTE 0 (Set ändert nichts).
- GetSystemPaletteEntries mit 16 Farben in der VGA-Folge von Windows
  (7 = 808080h, 8 = C0C0C0h), wie schon GetDIBits mit 4 Bit; GetDIBits
  mit 8 Bit aus einer 16-Farben-Bitmap ebenso.
- GetDIBits mit DIB_PAL_COLORS füllt die Farbtabelle mit dem nächsten
  Eintrag der gewählten Palette je Gerätefarbe.
- Windows hängt bei GetPaletteEntries mit Anzahl 0 oder ohne Puffer –
  im Test nicht aufrufen.

Frei: zwei Rasterpunkte eines Mischpinsels (`GetDIBits.PAL.Zeile`).
Gegenprobe Windows 3.11 in beiden Modi gleich (ResizePalette lässt neue
Einträge ungefüllt – im Test nur die alten).

256 Farben (`R_PAL8.LOG`, AT-DOS mit `[display] BitsPerPixel=8` in
`C:\DOS\SYSTEM.INI`, QEMU `-m 16`): 111 gleich, 5 gewollt. Die
Systempalette zeigt nach außen die Plätze von Windows 3.1 (Entscheidung
des Nutzers, 14.12.2026): feste Farben 0–9 und 246–255 (mit C0DCC0,
A6CAF0, FFFBF0, A0A0A4), freie Plätze 10–245; `gui/pal.c` bildet sie
mit `pal_w2h`/`pal_h2w` auf die Karte ab, die ihren Aufbau behält
(Grundfarben 0–15, Würfel ab 16, Grau 232–250, Zusatzfarben 251–254,
255 Weiß). Gemessen und umgesetzt:

- RealizePalette vergibt freie Plätze in Windows-Reihenfolge ab 10, im
  Vorder- und im Hintergrund; vergebene Plätze bleiben belegt, auch nach
  DeleteObject. Reicht es im Vordergrund nicht, beginnt die Vergabe von
  vorn (Vordergrund hat Vorrang), im Hintergrund gilt die nächste Farbe.
- Rückgabe: Zahl der Einträge, deren Platz sich geändert hat (zweites
  Realisieren 0); WM_PALETTECHANGED nur bei geändertem DAC.
- PC_EXPLICIT nennt einen Windows-Platz; SYSPAL_NOSTATIC gibt 1–254
  frei, zurück auf STATIC stellt die festen Farben wieder her.
- SetPixel mit PALETTEINDEX/PALETTERGB liefert FF000000h + Platz;
  PALETTERGB nimmt den nächsten Eintrag der Palette des DC.
- GetDIBits mit 8 Bit aus einer 256-Farben-Bitmap: Punkte als
  Windows-Platz; DIB_PAL_COLORS-Tabelle = Eintrag, der auf dem Platz
  liegt, sonst 0.
- In den freien Plätzen steht anfangs bei Windows, was der Treiber
  hinterlässt; der Test zeigt unveränderte freie Plätze als „=“.

Gewollt: RGB-Farben ohne Palette nimmt AT-DOS aus dem Würfel (Windows
nur aus den 20 festen Farben), und weil die Karte Platz 255 als Weiß für
UND-Masken braucht, bleibt Windows-Platz 245 weiß (ein freier Platz
weniger, NOSTATIC rückt die Einträge dahinter einen Platz weiter).

Dazu misst R_USER für die Sitzung mit den Archivprogrammen (Calmira,
WNeko) WM_QUERYOPEN (SW_SHOWMINNOACTIVE schickt keins, SW_SHOWNORMAL
fragt, 0 lässt das Fenster als Symbol) und das Desktop-Fenster
(Klasse „#32769“, Atom 8001h, sichtbar); 7 Werte sind dort noch offen.

### Zwischenablage, Haken, DDE (R_IPC, 14.12.2026)

`gui/demo/r_ipc.c` schreibt `R_IPC.LOG` mit vier Gruppen; Soll aus WfW
3.11 (einzeln: `win a:\r_ipc.exe /x`). Ergebnis: 133 gleich, 1 gewollt.

- **IPC.Clip**: SetClipboardData/EmptyClipboard nur bei offener Ablage;
  Formate in Setz-Reihenfolge, CF_OEMTEXT kommt beim Schließen hinzu
  (offen 3, danach 4 Formate); verzögertes Liefern einmal über
  WM_RENDERFORMAT an den Besitzer; EmptyClipboard schickt dem alten
  Besitzer WM_DESTROYCLIPBOARD; wird der Besitzer mit verzögerten
  Formaten zerstört, bekommt er WM_RENDERALLFORMATS, danach gibt es
  keinen Besitzer; SetClipboardViewer schickt dem neuen Betrachter
  WM_DRAWCLIPBOARD, CloseClipboard nur nach einer Änderung dem ersten;
  ChangeClipboardChain auf den Kopf setzt nur um (Rückgabe 1, keine
  Nachricht), sonst WM_CHANGECBCHAIN an den Kopf. GetPriorityClipboard-
  Format ohne Treffer -1, auch mit leerer Liste.
- **IPC.Hook**: Haken derselben Art, jüngster zuerst; WH_GETMESSAGE
  (wParam = entnommen, auch PeekMessage PM_NOREMOVE, nicht bei
  gesendeten Nachrichten, der Haken darf die MSG ändern);
  WH_CALLWNDPROC nur bei SendMessage, wParam 0, nicht bei
  DispatchMessage; WH_KEYBOARD nicht für gepostete Tasten; WH_CBT mit
  CREATEWND, ACTIVATE, SETFOCUS, MINMAX, SYSCOMMAND, DESTROYWND
  (SW_SHOWMAXIMIZED aktiviert); WH_MSGFILTER in der Dialogschleife
  (MSGF_DIALOGBOX); Unhook* mit unbekannter Kennung 0. Nicht gemessen:
  Minimieren (Windows legt ein Titelfenster für das Symbol an, CREATE/
  DESTROY) und ein Verbot von HCBT_CREATEWND (Windows 3.1 stürzt dabei
  selbst in USER ab).
- **IPC.DDE**: globale Atome (Groß/klein gleich, Zähler, „#123“);
  WM_DDE_INITIATE an HWND_BROADCAST erreicht auch Fenster der eigenen
  Task (nur das rufende nicht); REQUEST/DATA, POKE/ACK, TERMINATE.
- **IPC.DDEML**: zwei Instanzen einer Task; DdeNameService meldet
  XTYP_REGISTER/UNREGISTER nachgereicht an alle Instanzen und schaltet
  den Filter ein (Verbinden mit unbekanntem Dienst scheitert,
  DMLERR_NO_CONV_ESTABLISHED); eine Instanz verbindet sich nie mit sich
  selbst; DdeDisconnect auf eine ungültige Unterhaltung setzt 400Ah.

Gewollt: DdeGetData(h, NULL, 0, 0) liefert bei Windows die Blockgröße
(auf 32 Byte gerundet, 28 für 5 Byte), bei AT-DOS die Datengröße.


### OLE-Automatisierung (R_DISP, 15.12.2026)

`gui/demo/r_disp.c` prüft OLE2DISP und OLE2NLS: ruft CoInitialize, lädt
OLE2DISP.DLL/OLE2NLS.DLL mit LoadLibrary und holt alles mit
GetProcAddress (so testet derselbe Test Microsofts DLLs und die
eingebauten). Teil 1 BSTR, Teil 2 VARIANT (Init/Clear/Copy/CopyInd), Teil
3 VariantChangeType über 28 Quellen × 11 Ziele samt VT_BYREF und
unerlaubten Zielen, Teil 4 SafeArray (Kopf, Grenzen, Elemente,
Zeichenketten/VARIANT als Elemente, Kopie, Beschreibung von Hand, Redim),
Teil 5 Var*From* einzeln (Gleitkomma, Währung, Datum, Texte mit
deutschem und englischem Gebietsschema), Teil 6 OLE2NLS
(GetLocaleInfoA 0407/0409, CompareStringA mit allen Schaltern,
LCMapStringA), Teil 7 Automatisierungsobjekt (CreateDispTypeInfo aus
eigenem INTERFACEDATA, DispGetIDsOfNames, ITypeInfo::GetNames,
CreateStdDispatch, IDispatch::Invoke mit Umwandlung, benannten
Argumenten, Eigenschaft setzen/lesen, double, VARIANT als Wert,
VT_BYREF und Fehlerfällen; Methoden des Testobjekts FAR CDECL mit
`__loadds`). Die Ziffer auf der Befehlszeile wählt einen Teil. Zeiger
in Speicherabzügen gibt der Test als `50 50 50 50` aus (sie hängen an der
Speicherverwaltung). Soll aus WfW 3.11 mit Microsofts DLLs aus Office
4.3c (`win c:\rd\r_disp.exe`). Ergebnis: 1448 gleich, 6 frei bzw.
gewollt (ungesetzte Bytes bei SysAllocStringLen(NULL)/SysReAllocStringLen
ohne Quelle und hinter einem VT_BYREF-Wert, Datum ohne Jahr nimmt das
laufende Jahr, Sortierschlüssel mit eigenen Gewichten), 0 ungeklärt.
### Typbibliotheken (R_TLB, 15.12.2026)

`gui/demo/r_tlb.c` prüft TYPELIB: lädt TYPELIB.DLL und OLE2DISP.DLL
mit LoadLibrary (derselbe Test für Microsofts DLLs und die eingebauten),
dann die Bibliothek von der Befehlszeile (`R_TLB DATEI`). Geprüft werden
LHashValOfNameSys, LoadTypeLib (fehlende Datei, zweites Laden liefert
dasselbe Objekt), GetLibAttr/GetDocumentation, RegisterTypeLib mit
QueryPathOfRegTypeLib/LoadRegTypeLib, je Typ (die ersten 60 und die
letzten 6) TYPEATTR, FUNCDESC/VARDESC samt Parametern und TYPEDESC,
GetNames, Hilfetexte und -kontexte, Konstanten, Verweise und geerbte
Schnittstellen (auch in eine andere Bibliothek), bei Modulen GetDllEntry
und AddressOfMember, dann IsName/FindName, Bind/BindType der Bibliothek
und der Typen (auch Anwendungsobjekt samt AddressOfMember −2) und
GetIDsOfNames. Zeiger in Speicherabzügen erscheinen als `50 50 50 50`.

Die Bibliotheken stammen aus Office 4.3c (STDOLE.TLB, VBAEN/VBADE.OLB,
XLEN50/XLDE50.OLB) und liegen nur zum Testen unter /tmp – deshalb gibt
es hier kein Soll im Repository (es enthält deren Typdaten). Soll aus
WfW 3.11 mit Microsofts TYPELIB.DLL (`win c:\rd\r_tlb.exe
c:\rd\DATEI`, die Excel-Bibliothek braucht dort rund 4 Minuten).
Ergebnis: alle fünf gleich bis auf die Umgebung (DOS-Version im Kopf,
HELPDIR aus der Office-Registrierung der WfW-VM vor dem Hilfedateinamen),
0 ungeklärt. Dazu Excel 5 mit eingebautem TYPELIB (TYPELIB.DLL aus dem
Suchweg genommen): ein deutsches VBA-Makro mit `Bereich("A1").Wert` und
`MeldungsDlg` läuft wie mit Microsofts DLL.

### Funde aus den Werkzeugen des Windows-3.1-SDK (15.12.2026)

Die SDK-Werkzeuge (Spy, DDESpy, HeapWalk, Stress, ZoomIn, Dialog-,
Bild-, Schrift- und Hotspot-Editor, DBWin) liefen nebeneinander im
Debug-Windows 3.1 (SDK-Debugdateien in einer W3.11-VM, Ausgabe über
COM1) und unter AT-DOS – nur unter /tmp, nichts davon im Repository.
Daraus neue Messfälle:

- **USER.Ctl.Farbe** (R_CTL): Steuerelemente fragen beim Zeichnen den
  Elternteil per WM_CTLCOLOR – Edit (Art 1) und Liste/Klappliste (Art 2)
  zweimal (WM_ERASEBKGND und WM_PAINT), Knöpfe/Kästchen/Optionsfelder/
  Gruppenrahmen (3), Text (6) und Bildlaufleiste (5) einmal. Der Pinsel
  füllt den Grund (Edit, Liste, Feld der Klappliste, Kästchen,
  Optionsfeld, Text, Schaft der Bildlaufleiste), nicht aber Druckknöpfe
  und das Innere des Gruppenrahmens. Ein abgeschaltetes Edit bleibt
  weiß (AT-DOS zeichnete es grau – Dialog-Editor). `ctl_color` in
  dlg.c.
- **USER.CWDef** (R_USER): CW_USEDEFAULT setzt Hauptfenster in 8 Stufen
  zu je Titelhöhe + 2 (22) ab 0,0 (ein gemeinsamer Zähler, der nur bei
  Lage-Vorgabe ohne WS_POPUP weiterzählt), die Vorgabegröße reicht bis
  Bildbreite − Rahmen (636) und bis über die Symbolzeile (Bildhöhe − 72
  = 408); Popups bekommen 0,0 und Größe 0 (vorher bei AT-DOS 20 + 24·n
  und fest 480×320 – HeapWalk, DDESpy, Dialog-Editor waren zu klein).

Außerdem im Lader: Importe werden wie bei Windows über den Modulnamen
zugeordnet, nicht über den Dateinamen – STRESS.EXE (Modul „stress2“)
importiert aus STRESS.DLL, DBWIN.EXE (DBWINEXE) aus DBWIN.DLL; AT-DOS
hielt die DLL für das ladende Programm selbst und beendete beide mit
„Aufruf einer fehlenden Win16-Funktion“ (`dep_mod` in w16ldr.c).

Danach die SDK-Beispielprogramme (SAMPLES), lokal mit Open Watcom aus den
Quellen gebaut (29 von 69 im ersten Durchgang) und in beiden Systemen
nebeneinander verglichen. Daraus:

- **USER.Dlg.Lage** (R_DLG): x/y der Vorlage ist der Arbeitsbereich
  relativ zum Arbeitsbereich des Besitzers, ohne Besitzer zum Schirm –
  AT-DOS setzte besitzerlose Dialoge mittig (LOWPASS). Das Fenster steht
  links auf 8 Punkte gerundet (`(x + 4) & ~7`, Dialogklasse
  CS_BYTEALIGNWINDOW), bleibt 4 Punkte vor dem rechten und unteren
  Rand (rechts dann abgerundet) und nie unter 0 (`place_tpl` in dlg.c).
  Der Test protokolliert abgeleitete Werte, weil die Rahmenbreiten von
  AT-DOS eigene sind (Dialograhmen 3 statt 5 Punkte).
- **PAL.Explizit** (R_PAL/R_PAL8): Paletteneinträge mit PC_EXPLICIT sind
  Plätze der Systempalette; mit 16 Farben Platz mod 16 in der
  Reihenfolge von Windows (PALETTE, MYPAL zeigten schwarz bzw. einen
  Rotverlauf; `sys16` in gdi.c). 256 Farben stimmten schon.
- **USER.MenuRechts** (R_USER): Ein Eintrag der Menüleiste mit MF_HELP
  oder 08h vorn (RC macht aus „\a“ in Menüleisten 08h) steht mit allen
  folgenden rechtsbündig; 07h bleibt ein Zeichen (DRAGDROP, menu.c
  `bar_item`).
- **USER.Ctl.Owner** (R_CTL, 24.12.2026): welche WM_DRAWITEM eine Liste
  mit LBS_OWNERDRAWFIXED schickt (Einzel-, Mehrfach-, erweiterte
  Auswahl). Windows meldet jeden Wechsel sofort: Fokusrahmen weg,
  alte und neue Auswahl, Fokusrahmen hin; auch WM_PAINT rahmt die
  ODA_DRAWENTIRE so ein. Anlass: Im Setup von Office 4.2c und Access 2.0
  blieb der Balken der Optionsliste bei der ersten Zeile, es führt ihn
  nur an ODA_FOCUS nach. Mitgefunden: Einträge, die nach dem ersten Bild
  in eine Liste kamen, wurden nicht gezeichnet. Soll aus WfW 3.11.
- **USER.Ctl.Leiste** (R_CTL): Eine Liste mit WS_VSCROLL blendet die
  Leiste aus, solange alle Zeilen passen (Stil ohne WS_VSCROLL),
  LBS_DISABLENOSCROLL (1000h) hält sie; mehrzeilige Felder behalten
  ihre Leisten (DRAGDROP).
- **USER.Seq.UnterMaus** (R_MSG): Erscheint oder verschwindet ein
  Fenster unter dem Zeiger, bekommt das Fenster darunter ohne Bewegung
  WM_SETCURSOR und WM_MOUSEMOVE (INPUT zeigte „WM_MOUSEMOVE“, die
  Zeigerform der Klasse kam erst bei Bewegung). WM_NCHITTEST an
  Kindfenster schickt AT-DOS weiter nicht (Trefferstelle selbst
  ermittelt), deshalb „frei“.

Zweiter Durchgang: alle 62 Programme und 13 der 14 DLLs gebaut – die
Assembler-Teile (cmacros.inc) mit MASM aus dem DDK im MS-DOS der
Referenz-VM, BOUNCER mit einem eigenen kleinen Ersatz für SCRNSAVE.LIB;
INSTVER fehlt (DOS-Installationsprogramm plus DLL ohne Gastprogramm).
Alles nur lokal unter /tmp, nichts davon im Repository. Daraus:

- **USER.Ueberlappt** (R_USER): Hauptfenster ohne WS_CHILD/WS_POPUP
  bekommen immer WS_CAPTION, alle Fenster ohne WS_CHILD
  WS_CLIPSIBLINGS – auch Popups (EXPENSE und HFORM legen ihr Fenster
  nur mit WS_SYSMENU an, AT-DOS zeichnete weder Titel noch Menü).
  Titelleisten von Kindfenstern (nicht MDI) zeichnet Windows immer
  inaktiv, auch wenn das Hauptfenster aktiv ist (PENAPP, `nc_paint`).
- **USER.Seq.MDI2.max** (R_MSG): Ein MDI-Kind mit WS_MAXIMIZE in
  WM_MDICREATE bleibt maximiert (AT-DOS stellte es mit SW_SHOWNORMAL
  wieder her), der Rahmen heißt dann „Rahmen - [Kind]“ wie bei jedem
  maximierten aktiven Kind (MULTIPAD, `mdi_title` in mdi.c).
- **USER.Seq.MDI3** (R_MSG): Ist ein MDI-Kind maximiert, setzt
  Windows dessen Systemmenü als ersten Eintrag in die Menüleiste des
  Rahmens (Zustand 914h: Popup, Bitmap) und hängt SC_RESTORE (F120h,
  Zustand 4004h: Bitmap, rechtsbündig) hinten an; Wiederherstellen und
  Zerstören nehmen beides wieder heraus. Das Kind wird so weit nach
  oben geschoben, dass seine Titelleiste verdeckt ist, und sein
  Arbeitsbereich deckt den des MDI-Clients (`minmax` in user.c,
  `mdi_bar` in mdi.c, Bitmap-Einträge in menu.c; Befehle aus dem
  Menü reicht DefFrameProc als WM_SYSCOMMAND an das Kind). Betrifft
  MULTIPAD, Word, Excel, 1-2-3.
- **USER.Seq.MDI5, MDI6** (R_MSG, 28.12.2026, vom Nutzer mit Word 6
  gemeldet): Ein Doppelklick auf das Systemfeld schließt das MDI-Kind,
  auch wenn es maximiert ist und das Feld in der Menüleiste sitzt; der
  Rahmen bleibt. Bei uns klappte der zweite Klick dort nur das Menü zu.
  Windows schließt das Menü und schickt dem Rahmen WM_NCLBUTTONDBLCLK mit
  HTMENU. Word baut dieses Menü selbst (kein GetSystemMenu eines Kindes)
  und wertet die Nachricht selbst aus, sonst geht WM_SYSCOMMAND SC_CLOSE
  an das Kind (`bar_dbl`, `menu_ncdbl` in menu.c). Liegt der zweite Klick
  schon in der Schlange, bevor das Menü offen ist (langsamer Rechner,
  Fall „schnell“), zählt er ebenso (`menu_again`, auch für nicht
  maximierte Fenster). Zwei langsame Klicks öffnen und schließen nur das
  Menü. AT-DOS schickt die Nachricht nur bei Bild-Einträgen mit
  Klappmenü, nicht bei Texteinträgen der Leiste.
- **IPC.Hook.SetWindowsHook.MsgFilter** (R_IPC): Die alte
  Schnittstelle liefert bei WH_MSGFILTER die Kennung des neuen Hakens,
  nicht 0 (MAKEAPP prüft darauf und endete sofort); bei WH_GETMESSAGE
  bleibt es bei 0.

Gesehen, aber kein Fehler: grauer Arbeitsbereich in MDI-Programmen
(Farbschema von AT-DOS), andere Schriftbreiten (eigene Systemschrift),
TTY mit senkrechter Leiste (die OEM-Schrift 8×12 „Terminal“ fehlt,
AT-DOS nimmt 8×16), gepunkteter Bogen in OUTPUT (bekannter R_GDI-Rest),
MUSTEST (die mit Watcom gebaute MUSCROLL.DLL ruft GetSysColor mit
unsinnigen Nummern, auch unter Windows), DBWIN aus den Quellen (DLL
und Programm heißen beide DBWIN, beide Systeme lehnen die Importe ab;
das fertige DBWIN des SDK läuft). Gewollt anders: ein Programm, dem
eine DLL fehlt, startet AT-DOS trotzdem und beendet es erst beim
ersten Aufruf; Windows meldet „Datei nicht gefunden“ und startet nicht.

Dritter Durchgang: die Reste aus den SDK-Beispielen und die Prüfprogramme
des DDK (DCT_PCT: DTA, DISPTEST, PRNTTEST) in beiden Systemen – wieder
nur unter /tmp. Daraus:

- **GDI.Rop3**, **GDI.Rop3.Schirm**, **GDI.Rop3.Grau** (R_GDI): mit 16
  Farben rechnet Windows die 256 Rasteroperationen auf den rohen
  Ebenenbits, in denen 808080 = 0111 und C0C0C0 = 1000 liegt (bei AT-DOS
  Index 7 und 8 vertauscht). Sobald zwei Operanden echte Farbbits tragen
  (Ziel, nicht einfarbige Quelle, gerasterter Pinsel), vertauscht
  `blt_i` 7/8 vor und nach der Rechnung (`sw78`); der schnelle Weg
  bleibt für alles andere. DTA meldet danach „ROP3 Test Complete“.
- **GDI.BmBits** (R_GDI): GetBitmapBits/SetBitmapBits einer Bitmap mit
  vier Ebenen liefern Zeile für Zeile die Ebenen hintereinander wie
  Windows, mit derselben 7/8-Vertauschung (`bm_bits4` in gdi.c).
  Seit 26.12.2026 (6.8) auch mit 256 Farben, High und True Color sowie
  über 64 KB (`bm_bits8` in gdi.c; vorher gab es 0 bzw. ein schwarzes
  Bild, aufgefallen am Ablage-Betrachter mit `.CLP`-Dateien).
- **GDI.EnumObj** (R_GDI): EnumObjects auf dem VGA-Schirm liefert 80
  Stifte (Stil 0–4 je 16 Farben in Windows-Reihenfolge) und 221 Pinsel
  (125 Vollfarben aus den Stufen FF C0 80 40 00, dann Schraffur 5 bis 0
  mit je 16 Farben); Rückgabe ist der Wert des Rückrufs. Drucker-DCs
  liefern nur Schwarz und Weiß (10 Stifte, 14 Pinsel). Vorher fehlte die
  Funktion (DTA, PRNTTEST „Object Selection“ leer).
- **USER.Dlg.Kind.*** (R_DLG): Alt+Buchstabe in einem Kind-Dialog ohne
  passendes Kürzel öffnet das Menü des obersten Elternfensters; Windows
  schickt dabei WM_INITMENU und WM_COMMAND, kein WM_SYSCOMMAND an die
  Fensterprozedur; ohne Treffer WM_INITMENU, WM_MENUCHAR und
  WM_MENUSELECT (DTA, PRNTTEST: Hauptfenster mit Kind-Dialog). Dazu
  erzeugt keybd_event mit gedrückter Alt-Taste WM_SYSCHAR wie die
  Tastatur.
- **USER.Scroll** (R_USER): ScrollWindow auf ein unsichtbares Fenster
  tut nichts (STRESS schob Inhalt in verdeckte Fenster).
- **USER.Scroll.Aus** (R_USER): ScrollWindow mit Ausschnitt und ohne
  Rechteck verschiebt nur im Ausschnitt, alle Kinder wandern mit (auch
  versteckte), ungültig wird nur der frei gewordene Streifen (Access 2.0
  rollt so seine Tabelle; AT-DOS zeichnete alles neu). Ragt ein Kind
  vorher oder nachher aus dem Ausschnitt, zeichnet AT-DOS weiter den
  ganzen Ausschnitt neu (3 gewollte Abweichungen; Soll aus WfW 3.11).
- **IPC.Ole1** (R_IPC): OleRegisterServer prüft die Registrierung
  (`Klasse\protocol\StdFileEditing\server`) und meldet ohne Eintrag
  OLE_ERROR_CLASS; OleRevokeServer ruft Release des Servers (SRVRDEMO
  endete unter AT-DOS nicht).

Ohne eigenen Messfall: Druckknöpfe mit BS_LEFTTEXT setzen den Text links
vom Kästchen, Menüeinträge mit Tabulator stellen den Teil dahinter
linksbündig in eine gemeinsame Spalte (FontEdit, Menüs aus den
Beispielen), und ein Druckauftrag in eine Datei legt die Datei erst mit
der ersten Ausgabe an – ein abgebrochener Auftrag ohne Seite (AbortDoc
direkt nach StartDoc) lässt die Datei des vorigen stehen wie Windows
(PRNTTEST schrieb sonst 23 Byte; `lz` in print.c).

- **PRN.Schrift** (R_PRN): EnumFonts meldet skalierbare Schriften in 32
  Punkt Geviert je 96 dpi des Geräts – Schirm Arial lfHeight = tmHeight
  = 36 (interner Abstand 4), HP LaserJet mit 300 dpi 112, dort mit
  DEVICE_FONTTYPE (Art 6); lfWidth = tmAveCharWidth. AT-DOS meldete fest
  16 (PRNTTEST: „Arial 3“ statt „Arial 26“; `ef_size` in misc.c). Die
  Breiten selbst werden dort nicht verglichen (seit 24.12.2026 stimmen
  sie, `TXT.TrueType`).
- **PRN.Schrift.Drucker.Courier/.Raster** (R_PRN, 24.12.2026): Auf einem
  Drucker nennt EnumFonts keine Rasterschriften des Bildschirms, dafür
  zuerst die Geräteschrift „Courier“ (12 Punkt = 10 Zeichen/Zoll, 10
  Punkt = 12 Zeichen/Zoll, je normal und fett; HP LaserJet III an
  Windows 3.11). AT-DOS meldete dort System, MS Sans Serif … in
  Bildschirmgröße (PRNTTEST „Courier 3“). Gezeichnet wird Courier New in
  der passenden Breite (`prn_ht`), eine Höhe 0 heißt auf dem Drucker 12
  Punkt. Symbol bleibt in der Liste (Ersatz, skalierbar).

Außerdem lädt ein Symbol-Steuerelement (SS_ICON) sein Symbol aus der
Instanz der Dialogvorlage (CREATESTRUCT), nicht aus der GUI (PRNTTEST:
leeres Fenster statt „MAINICON“).

DISPTEST (Bildschirmtests aus der DOS-Box) zeigte: die Textmodi mit 80
Spalten und die Grafikmodi 13h–19h stimmen; die Modi 0/1 (40 Spalten)
gibt die Box mit 80 Spalten Zeilenlänge aus – zwei Zeilen landen in
einer – behoben (Modi 0/1 roh an die Karte, `docs/DOSBOX.md`). Helle
Hintergründe blinken in 86Box (Cirrus-BIOS) bei DISPTEST auch unter
MS-DOS 6.22 – kein Fehler der Box; QEMU zeigt sie hell.

### Maße der Schriften (24.12.2026)

Anlass: Graph 5 teilte die Achse bis 90 statt bis 100. Es richtet sich
nach der Höhe der Schrift, und die war bei uns bei fast jeder Größe um
ein bis zwei Punkte kleiner. Gemessen mit GetTextMetrics an Windows 3.11,
neue Fälle in R_TXT (352 Zeilen, alle gleich):

- **TXT.TrueType**: Arial, Times New Roman und Courier New in vier
  Schnitten, 8–127 Punkte je em und Zellenhöhen 13–72. Windows nimmt
  Aufstrich und Abstrich aus der Tabelle `VDMX` der Schrift (Bildschirm
  und Drucker), nicht gerundet aus den Schrifteinheiten. Bei einer
  Zellenhöhe gilt von unten die erste Größe, die genau passt, sonst die
  letzte vor der ersten zu hohen. `gui/ttf.c` (`hoehen`, `zelle_em`)
  liest `VDMX`; die eigenen Schriften bekommen dafür die Tabelle `ATht`
  (122 Byte je Schrift, `tools/mkfonts.py --hoehen` rechnet sie aus den
  Sollwerten). `tmExternalLeading` ist in Windows 3.1 immer 0, auch wenn
  die Schrift eine Zeilenlücke nennt. `tmAveCharWidth` war rund ein
  Drittel zu groß, weil Liberation den Mittelwert aller Zeichen einträgt;
  jetzt gilt die Formel der alten OS/2-Tabelle (a–z und Leerzeichen).
  EnumFonts nennt weiter gerundete Höhen (R_PRN).
- **TXT.Raster**: MS Sans Serif/Helv, MS Serif und Courier. Gezeichnet
  werden sie bei uns mit Arial, Times New Roman und Courier New, die Maße
  kommen aber aus `ras_tab` (ttf.c) wie bei Windows, fett wird aus dem
  normalen Schnitt nachgebildet. Dialoge mit eigener Schrift sind damit
  so groß wie unter Windows 3.11 (Word 6 „Tips und Tricks“, „Objekt
  einfügen“).

Bekannt: Mit den echten Microsoft-Schriften weichen 8 und 9 Punkte je em
um höchstens einen Punkt ab (Windows nimmt dort nicht `VDMX`). Die
fetten eigenen Schriften haben mit 11 und 12 Punkten nur einen Punkt
breite Striche (Arial zwei) und wirken dort kaum fett. Geprüft in QEMU:
RUNALL 0 ungeklärt, Word 6, Excel 5 und Graph 5 neben Windows 3.11.

### win16test von osFree (21.12.2026)

osFree hat 26 Win16-Testprogramme nach Wine-Art (`win16test`, LGPL,
Sollwerte meist Windows 98/XP, nicht 3.1). Einmal von Hand in QEMU
gegen AT-DOS laufen lassen (Quellen nur unter /tmp, nicht im Repo;
übersetzt mit Watcom, eigene WinMain, Protokoll je Test). Behoben, wo
Windows 3.1 sicher gleich ist:

- Atomtabelle (`gui/krnl.c`): 128 Einträge in einem eigenen 8-KB-Segment
  statt fester kleiner Tabelle, Namen bis 255 Zeichen, `#1234` und
  MAKEINTATOM ab C000h wie Windows, DeleteAtom gibt bei Erfolg 0 zurück.
- BuildCommDCB (`gui/u16x.c`): streng wie Windows (COMn, `:` oder
  Leerzeichen, Baudrate Pflicht, Tabulator/Fremdes = -1, fBinary,
  XON/XOFF); vorher hing die GUI bei „COM1::2400“ in einer Schleife.
- GetSystemDirectory/GetWindowsDirectory (`gui/ini.c`): zu kleiner Puffer
  bleibt leer, Antwort ist die nötige Größe (wie Windows 3.1 SDK); WINDIR
  über 52 Zeichen gilt nicht.
- CloseWindow minimiert oberste Fenster (war leer); WM_SYSCOMMAND an ein
  gesperrtes Fenster tut nichts (Minimieren/Schließen trotz Sperre);
  SetParent meldet bei obersten Fenstern den Desktop als alten Vater.

Danach sauber: atom (bis auf GetAtomName mit zu kleinem Puffer, XP-Wert),
comm16, sysdir, timer, mapping, filedlg; window bis auf 3 (GetUpdateRect
nach ShowWindow(SW_HIDE) eines Kindes, BringWindowToTop(NULL) – in 3.1
void). Offen, weil Win98/XP-Sollwerte oder unklar, ob Windows 3.1 gleich
ist: class (26, u. a. Systemklassen #32769/#32771/#32772, siehe
`abweich.txt`), combo (60, Höhen), listbox (88), dce (36, DC-Cache),
dialog (18), bitmap (7), dos_file (29, SetHandleCount/INT 21h 67h),
dosmem (15, GlobalDosAlloc), file (12), text (Tabulatoren mit negativen
Stopps, erst Windows 95), profile/str/socket16; msg und printdlg brauchen
Eingaben, sys endete mit Ausnahme 13. Diese Punkte gehören in die eigene
Testreihe (Sollwerte aus WfW 3.11), bevor etwas geändert wird.

### Fokus beim Zerstören eines Kindfensters (R_MSG „Kweg.*“, „Kakt.*“, 25.12.2026)

Das Setup von Access 2.0 zeigt seine Dialoge als Kindfenster. Nach „Setup
beenden“ und „Setup fortsetzen“ nahm der erste Dialog bei uns keine Tasten
mehr an, nur die Maus ging. In WfW 3.11 gemessen, zwei Unterschiede:

- Beim Zerstören eines Kindfensters gibt nicht das Fenster selbst den Fokus
  seines Enkels ab, sondern jedes Fenster für sich: vor seinem WM_DESTROY
  und noch einmal, nachdem seine Kinder WM_DESTROY hatten, jeweils an das
  eigene Elternfenster (`dw_focus` in user.c). Ein Dialog reicht ihn dabei
  gleich wieder an ein Feld, deshalb hat ihn am Ende niemand.
- Ein Dialog als Kindfenster merkt sich bei WM_ACTIVATE(0) und beim
  Verstecken sein Feld mit dem Fokus und gibt ihn bei WM_ACTIVATE(1) einmal
  zurück (`dlg_kidact` in dlg.c). Das Setup schickt beide Nachrichten selbst.

Dazu tragen Felder aus einer Dialogvorlage WS_EX_NOPARENTNOTIFY, der Dialog
bekommt also kein WM_PARENTNOTIFY für sie. Danach R_MSG 290 gleich, 0
ungeklärt; die übrige Testreihe unverändert (QEMU). Das Access-Setup nimmt
nach „Setup fortsetzen“ Tab, Alt+B und Eingabe an wie unter Windows 3.11.

### „Nicht kompatibel“ in der PowerPoint-Kurzübersicht (25.12.2026)

Kein Fehler: PREVIEW.EXE von PowerPoint 4.0 weigert sich, solange Excel 5
läuft, mit derselben Meldung auch unter WfW 3.11. Neben Word und PowerPoint
allein läuft sie auf beiden Systemen, die unterstrichenen Buchstaben ebenso.

### Funde aus StarOffice 4.0 und WordPerfect 6.0 (25.12.2026, 6.8)

Neue Fälle, Sollwerte aus Windows 3.11, danach 0 ungeklärt:
R_KRNL `Find.AX.Schraegstrich`; R_USER `GetWindowWord.HINSTANCE.EDIT` und
`USER.Enum.*` (Reihenfolge von EnumWindows/EnumTaskWindows/
EnumChildWindows, Enkel); R_MSG `MDI3.*`, `MDI4.*` (maximierte MDI-Kinder)
und `USER.NcAct.*` (lParam von WM_NCACTIVATE); R_CTL
`Drop.breiter.Feld`; R_TXT `ExtTextOut.Weit` und `TXT.Bestand.*`
(Bestandsschriften, Breiten gewollt anders, `abweich.txt`). Ursachen in
`docs/GUI-WIN16.md` „StarOffice 4.0 und WordPerfect 6.0“.

### Funde aus Visual Basic 4.0 (27.12.2026, 6.8)

Neue Fälle, Sollwerte aus Windows 3.11: R_KRNL `KERNEL.Tdb.*` (Task-Handle
als Selektor der TDB), `GetModuleHandle` für OLE2/COMPOBJ und `File.64K.*`
(Lesen über die Selektorgrenze); R_MSG `USER.Vb.*` (Kombinationsfeld,
WM_SYSCHAR ohne Menü, SetMenu); R_GDI `BmBits.neu.Punkte`. Gewollt anders:
WM_SIZE nach `SetMenu` an ein nie gezeigtes Fenster (`abweich.txt`).
Ursachen in `docs/GUI-WIN16.md` „Visual Basic 4.0“.

Die Reihe läuft auch in Bochs (Paket der Distribution, Abbild als Platte,
`w16ref.img` als Diskette). Das lohnt sich bei allem, was mit Selektoren
arbeitet: QEMU liest über einen Nullselektor ab Adresse 0, Bochs meldet
wie die echte CPU #GP.

## Lücken bis zur 6.8 (27.12.2026, Wunsch des Nutzers)

Vorgehen: Importe der vorhandenen Programme (`w16cov.py --ne`) gegen die
Liste der fehlenden und konstanten Exporte gehalten, zu jeder Funktion eine
Probe in `gui/demo/r_gap.c` geschrieben und die Sollwerte in Windows 3.11
aufgenommen (`tests/win16/soll/R_GAP.LOG`, rund 400 Werte). Ergebnis im
QEMU-Lauf mit Arial: 353 gleich, 22 gewollt/frei, 0 ungeklärt.

| Bereich | neu bzw. nicht mehr nur Stummel |
|---|---|
| KERNEL | `OpenPathName`, `DeletePathName`; `GlobalSize` eines freigegebenen Blocks ist 0 |
| USER | `LockInput`, `QuerySendMessage`, `LockWindowUpdate`, `EnableScrollBar`, `Get/SetSysModalWindow`, `ClipCursor`, `SetCursorPos` (versetzt auch den echten Zeiger), `FlashWindow`, `DragDetect`, `SysErrorBox`, `GetFreeSystemResources`; Menüs mit `MF_OWNERDRAW`, Bitmaps, Spalten und eigenen Häkchen; `WM_CANCELMODE` schließt ein offenes Menü |
| Seriell | `EscapeCommFunction` (DTR, RTS, Break, IRQ, Zahl der Anschlüsse), `Set/ClearCommBreak`, `fRtsDisable`/`fDtrDisable` |
| Netz | `WNetAddConnection`, `WNetCancelConnection`, `WNetGetConnection`, `WNetGetCaps`, `WNetGetUser`, `WNetGetError(Text)` über NET USE. Die Dialoge (`WNetConnectionDialog`, `WNetBrowseDialog`) melden „nicht unterstützt“ |
| SHELL | `DragAcceptFiles`, `DragQueryFile`, `DragQueryPoint`, `DragFinish`, `AboutDlgProc`; der Datei-Manager legt Dateien auf fremde Fenster (`docs/GUI-NATIV.md` „Dateien auf Programme ziehen“) |
| TOOLHELP | `ClassFirst`, `ClassNext` |
| GDI | `GetOutlineTextMetrics`, `GetKerningPairs`, `GetGlyphOutline`, `GetFontData`, echte `GetCharABCWidths`, `SetMapperFlags`, `Get/SetBitmapDimension(Ex)`, `UpdateColors` (`gui/g16y.c`, `gui/ttf.c`) |
| OLECLI | `OleQueryName`, `OleLockServer`, `OleUnlockServer`, `OleExecute`, `OleCreateInvisible`, `OleRequestData`, `OleSetColorScheme`, `OleQueryClientVersion` – wie die übrigen: OLE 1 kennt bei uns keine Objekte, die Aufrufe melden das sauber |

Geprüft: QEMU (RUNALL mit 16 Farben 0 ungeklärt; mit 256 Farben, wofür
die Sollwerte nicht gelten, alle Werte wie vor der Änderung) und 86Box, 386DX/40 mit 4 MB
(`asus386`, Maus an COM2, COM1 frei: dieselben Werte; `SetCursorPos` und
`ClipCursor` auch mit bewegter serieller Maus). Netzlaufwerke in QEMU gegen
Samba 4.19 (falsches und richtiges Kennwort, Lesen, Trennen bei offener
Datei). Ein Gerät an der seriellen Leitung, das DTR, RTS oder Break
auswertet, hing nicht daran.

Was dabei zu wissen ist:

- `WNetAddConnection` startet NET.EXE mit `/K:Datei`: das Kennwort steht
  in einer kurzlebigen Datei statt in der Befehlszeile, NET löscht sie am
  Ende, auch beim Fehler – daran erkennt der Aufrufer das Scheitern.
- Maße in `OUTLINETEXTMETRIC` rechnet Windows als `(v * ppem + upem / 2) /
  upem`, abgeschnitten; die Unterschneidung dagegen richtig gerundet.
  `GetKerningPairs` nennt die Paare in der Reihenfolge der Schrift und nur
  solche, deren beide Zeichen in ANSI vorkommen (Leerzeichen als A0h).
- Der schwarze Kasten eines Zeichens zählt Bildpunkte, deren Mitte im Umriss
  liegt, nicht jeden berührten.
- `GetGlyphOutline` mit einer Matrix nimmt Umrisse ohne Hinting; Bitmaps
  gehen bis 255 × 255 Punkte, Type-1-Schriften liefern nur Bitmaps.
- Die Schriftproben gelten für Arial. Ohne sie (AT Sans springt ein)
  schreibt R_GAP `env.fehlt GDI.TT.*`, und `w16cmp.py` lässt die Gruppe
  aus; mit Arial prüfen: `ARIAL*.TTF` nach `\DOS\FONTS` der Testplatte.
- Rest: das Hinting rundet einzelne Zwischenpunkte um 1/64 Bildpunkt anders
  als Windows, im Bild je Zeichen höchstens ein Punkt.

## Grenzen und Regeln

- Prüfstufen: die Tests sind Programmlogik, QEMU genügt für AT-DOS;
  86Box ist für den Windows-3.1-Lauf ohnehin nötig.
- Platz: R_*.EXE kommen nicht auf die Setup-Disketten (Diskette 2 ist
  voll) und nicht auf `atdos-hd.img`, nur in `build/w16ref.img`.
- Code der Tests bleibt 286-tauglich (`-2`), damit er auch auf `5.x` läuft.
- Lizenz: Wine-Specs ab 24.04.2000 bis 10.03.2002 (X11) dürfen als Liste
  übernommen werden, ältere nur lesen. Nichts aus geleakten Quellen
  (ntvdmx64, NT-Quellen). SDK- und Petzold-Beispiele nur lesen und lokal
  bauen.
- Ehrliche Grenze: auch der Vergleich prüft nur, was ein Testfall
  anfasst. Undokumentiertes Verhalten, auf das ein Programm baut, findet
  weiter nur der Prüfstein (Teil C).

## R_JRN: Aufzeichnen und Abspielen (26.12.2026)

`gui/demo/r_jrn.c` (`R_JRN.EXE` auf `w16ref.img`) braucht echte Eingaben und
läuft deshalb nicht in RUNALL: starten, in das Feld tippen und klicken, F10.
Das Programm zeichnet mit WH_JOURNALRECORD auf, leert das Feld, spielt mit
WH_JOURNALPLAYBACK ab und vergleicht den Text (`.gleich ja`). Geprüft in QEMU
mit Tasten und Maus aus dem Monitor (Groß/Klein, Satzzeichen, Umschalt+Ziffer,
ß, Rücktaste, Pfeil, Klick, Strg+Untbr). Gegen Windows 3.1 noch nicht
verglichen.

## R_PKG: Pakete des Objekt-Managers (26.12.2026)

`gui/demo/r_pkg.c` (`R_PKG.EXE` auf `w16ref.img`), kleiner OLE-2-Container
zum Bedienen von Hand, nicht in RUNALL: `GUI A:\R_PKG C:\DATEI.TXT`, dann D
Paket aus der Datei, V aus der Zwischenablage, A oder Doppelklick aktivieren,
B bearbeiten, R speichern und neu laden, S Protokollzeile. `R_PKG.LOG` nennt
Ergebnisse, Bildgröße und den Anfang des Stroms `\1Ole10Native`. Kein
Sollwert von Windows: der Objekt-Manager dort spricht OLE 1.

## Entscheidungen des Nutzers (11.12.2026)

- Konzept freigegeben.
- Sollwerte von Windows 3.1 (vorhandene Kopie: WfW 3.11 deutsch, s. o.).
- Soll-Protokolle kommen ins Repo (`tests/win16/soll/`).
- Begonnen wird mit Stufe 1 und 2.

### Funde aus Delphi 1.0 (27.12.2026, 6.8)

Neue Reihe `R_LIB` (mit `R_LIBX.EXE`, `R_LIBD.DLL`): Task, Stapel und
Reihenfolge beim Startcode fest eingebundener und mit `LoadLibrary` geladener
DLLs, auch wenn er scheitert. Neue Fälle: R_KRNL `TOOLHELP.HandleToSel.*`,
`GlobalEntry*` und `Stapel.*` (die BP-Kette muss auf dem eigenen Stapel
liegen, anderes lehnt Windows ab); R_MSG `USER.Taste.*` (Alt+Zeichen, F10,
Alt allein in Fenstern mit und ohne Menü und im Kindfenster). Ursachen in
`docs/GUI-WIN16.md` „Delphi 1.0“.

Zweiter Durchgang (28.12.2026): R_MSG `USER.Klein.*` (Fenster kleiner als
ihr Rahmen: die Breite des Arbeitsbereichs wird negativ, die Höhe nicht;
beim Anlegen fragt WM_NCCALCSIZE in Bildkoordinaten) und R_CTL
`USER.Ctl.ListRand.*` (Listenfelder wachsen beim Anlegen ringsum um einen
Punkt). Dabei half ein kleines Mithörprogramm mit WH_CALLWNDPROC, das unter
Windows und AT-DOS dieselben Nachrichten eines fremden Fensters aufschreibt.

Vierter Durchgang (28.12.2026): R_IPC `IPC.DDEML.Info.*` (CONVINFO auf beiden
Seiten, heiße und warme Verbindungen, Auflegen durch Server und Kunden), R_MSG
`USER.MenuBuchstabe.*` und `USER.MenuLeiste.Tasten` (Tasten über `keybd_event`),
R_TXT `TXT.Ausmass.calc.*` (Umbruch mit `&`), R_DLG `USER.Dlg.Nummer` und
`USER.Dlg.Daten`, R_LIB `USER.Klasse.Speicherblock`. Neue Reihe `R_WAIT`:
startet sich selbst ein zweites Mal und zählt, was dessen `WaitMessage`
zurückkehren lässt (Nachrichten ja; `PostEvent`, `DirectedYield`,
`SendMessage` und `TaskSwitch` nein) und dass `TaskSwitch` zurückkehrt.

Fünfter Durchgang (28.12.2026, OLE 1 im Objekt-Manager): R_WAIT `USER.Fremd.*`
(wer oben liegt, aktiv ist und den Fokus hat, wenn ein Programm neben einem
aktiven fremden SetFocus, SetActiveWindow, BringWindowToTop oder ShowWindow
ruft) und `USER.Timer.*` (ein Zeitgeber geht mit seinem Fenster), R_KRNL
`KERNEL.Gross.*` (Zeigerprüfungen in einem Block über 64 KB).
