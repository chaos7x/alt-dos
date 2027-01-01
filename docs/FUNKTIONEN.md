<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# AT-DOS – Funktionen im Einzelnen

Die technische Gesamtliste zu AT-DOS: was läuft, Programmformat,
FAPI-Tabelle, Gerätetreiber, Speicher, Bauen und Start von Festplatte.
Die allgemeinverständliche Einführung steht im [README](../README.md),
der Verlauf der Versionen in [VERSIONEN.md](VERSIONEN.md).

Zweige (Stand 31.12.2026): `main` = Weiterarbeit der 386-Linie an 6.10 (was
davon nicht im Release `v6.9` steckt, nennt
[VERSIONEN.md](VERSIONEN.md)). `6.0` bis `6.9` = freigegebene Fassungen
(neueste: `v6.9`; ein Push baut das jeweilige Release). `5.x` =
Weiterarbeit der 286-Linie (freigegeben: `5.0` bis `5.8.2`, neueste: `v5.8.2`).

## Was läuft

- Setup-CD wie Windows NT/2000 (6.6, 21.12.2026): `atdos-cd.iso` startet
  per El Torito ohne Diskettenabbild (`boot/cdboot.asm`, ISO 9660 als
  Micro-FSD), der Kernel nimmt die CD als Startlaufwerk (IDE.SYS +
  ISO9660.IFS), SETUP kopiert alle Disketten ohne Wechsel; bei
  eingerichteter Platte „Zum Starten von CD eine Taste drücken“, sonst nach
  5 s Start von der Platte. Einzelheiten unter „Bauen“ („Setup-CD“).
- Programme als 386-Code (6.6): FAPI-Programme werden auf `main` für den
  386 übersetzt (16 Bit, segmentiert); der Kernel erhält beim FAPI-Aufruf
  und bei Signalen die oberen Registerhälften und FS/GS, gebundene
  Programme verlangen unter MS-DOS einen 80386. Die 286-Linie übersetzt
  dieselbe Quelle weiter für den 286. Die Kryptographie rechnet dort mit
  32-Bit-Registern (`crypt386.asm`: SHA-256, X25519/Ed25519, Montgomery
  für RSA/ECDSA, AES-GCM; `sha5386.asm`: SHA-384/512) – auf dem 386DX/40
  SHA-512 19×, SHA-256 10×, AES-GCM 6×, X25519 und ECDSA 4×, RSA 2×
  schneller; die Packprogramme ebenso (`arc386.asm`: CRC-32 und der
  LZMA-Bereichscodierer – 7ZDEC 1,8×, GUNZIP 2×). Ein 486 oder neuer wird beim Start erkannt (MSD,
  UNAME), der Kernel nimmt dann INVLPG statt den ganzen TLB zu leeren;
  Mindestanforderung bleibt der 386.
- Standard-FAT12-Diskette: Der Kernel ist die Datei `ATDOS.SYS` (versteckt,
  System), die wie einst `IO.SYS` als erste Datei zusammenhängend liegt
- Diskettentreiber im Kernel (Controller 765/82077, DMA-Kanal 2, IRQ 6) –
  im Protected Mode gibt es kein BIOS mehr. Laufwerke A: und B: mit Typ
  aus dem CMOS, Formate 360 KB, 720 KB, 1,2 MB, 1,44 MB und 2,88 MB (auch
  360 KB im 1,2-MB-Laufwerk mit Doppelschritt); das Format erkennt der
  Treiber beim Einlegen über die Datenrate, den Wechsel über die
  Wechselleitung. Spurpuffer: gelesen wird spurweise, geschrieben am Ende
  jedes Aufrufs in zusammenhängenden Stücken. Spuren formatieren (FAPI 70)
- NE-Programme und DLLs (6.x, Grundlage für die GUI): Programme im
  Format von OS/2 1.x (z. B. Open Watcom `format os2`) laufen neben den
  FX-Programmen, DLLs werden einmal geladen und von allen Programmen
  geteilt (Selektoren wie bei OS/2 1.x in allen Tasks gleich), Importe
  über Ordinalzahl und Namen; fehlt eine DLL, nennt DMESG sie. DLLs
  bekommen ihre Startroutine (einmal oder je Programm), DLLs mit
  Instanzdaten eigene Datensegmente je Programm, Ressourcen über
  DosGetResource; ab 6.5 auch zur Laufzeit wie OS/2 1.x (DosLoadModule,
  DosGetProcAddr, DosFreeModule – auch aus FX-Programmen)
- OS/2-1.x-Textprogramme (Stufe 1 seit 21.12.2026 auf `main`,
  `docs/OS2-1X.md`): DOSCALLS.DLL, VIOCALLS.DLL, KBDCALLS.DLL,
  MOUCALLS.DLL, NLS.DLL und MSG.DLL in `\DOS\SYSTEM` übersetzen die
  Aufrufe von OS/2 1.x auf die FAPI (Dateien, Verzeichnisse, Suchen,
  Speicher, Prozesse, Zeit, Infosegmente, Bildschirm über den logischen
  Puffer, Tastatur, Länderangaben); Umgebung und Befehlszeile beim Start
  wie OS/2. Fehlt eine Funktion, meldet das Programm
  „OS/2-Schicht: DOSCALLS.nn fehlt“. Test `\DEMO\OS2TEST`; seit
  Stufe 2/3 auch QUECALLS.DLL und SESMGR.DLL (system()/spawn der
  Watcom-Laufzeit, Test `\DEMO\CLIBTEST`) und gebundene Programme
  (Family API) nativ – fehlt eine DLL oder Funktion, läuft ihr DOS-Teil
  in der Box; `BOUND=BOX` in CONFIG.SYS nimmt immer die Box; seit Stufe 4
  Threads, Signale (Strg+C), Abmeldeliste, Semaphoren, Module zur
  Laufzeit, gemeinsame Segmente, Pipes und die Maus (Test
  `\DEMO\OS2THR`); seit 6.8 (Stufe 5) Named Pipes (`NAMPIPES.DLL`),
  Zeitgeber, Meldungsdateien (`OSO001.MSG` auf Diskette 7), Umgebung und
  PATH bei DosExecPgm, zurückgehaltene Signale, DosSetVec und gepackte
  Programmdateien (EXEPACK) – mit ARJ, LH16, ZOO, ARC, Microsoft LIB und
  fünf Editoren geprüft (Test `\DEMO\OS2NEU`); dazu Tastaturmonitor,
  vererbte Handles, `LIBPATH=` und serielle Anschlüsse über DosDevIOCtl:
  Microsoft C 6.0 samt Programmer's WorkBench und QuickHelp, Fortran 5.1
  und BASIC PDS 7.1 laufen als OS/2-Programme, Microsoft C/C++ 7.0 mit
  CodeView in der DOS-Box (`docs/DOSBOX.md`)
- Semaphoren wie OS/2 1.x (ab 6.5): RAM-Semaphoren (ein Doppelwort im
  Programm) und Systemsemaphoren `\SEM\name` zwischen Programmen, mit
  Frist, Besitzer und Zähler (DosSemRequest), Warten auf eine von mehreren
  (DosMuxSemWait); endet der Besitzer, erfährt es der nächste. Test
  `\DEMO\SEMTEST`
- Gemeinsame Segmente wie OS/2 1.x (ab 6.5): benannt (`\SHAREMEM\name`,
  DosAllocShrSeg/DosGetShrSeg) oder an ein anderes Programm weitergegeben
  (DosGiveSeg); RAM-Semaphoren darin gelten zwischen den Programmen. Test
  `\DEMO\SHRTEST`
- Named Pipes wie OS/2 1.x (ab 6.5): ein Dienst legt `\PIPE\name` an
  (DosMakeNmPipe, mehrere Instanzen für mehrere Kunden), Kunden öffnen den
  Namen wie eine Datei; Byte- oder Nachrichtenbetrieb, Frage/Antwort in
  einem Aufruf (DosTransactNmPipe, DosCallNmPipe). Test `\DEMO\NPTEST`
- Threads wie OS/2 1.x (ab 6.5): DosCreateThread startet weitere Threads
  im eigenen Programm; sie teilen Speicher, Handles, Umgebung und
  Verzeichnisse und laufen präemptiv. Signale gehen an den ersten Thread,
  DosExit oder eine Ausnahme beendet den ganzen Prozess. TASKMAN, PS,
  PSTREE und TOP zeigen Threads. Test `\DEMO\THRTEST`. Die Win16-
  Oberfläche spielt Ton in einem eigenen Thread – er reißt nicht mehr ab,
  wenn ein Programm lange rechnet
- Warteschlangen, Prioritäten und Zeitgeber wie OS/2 1.x (ab 6.5):
  `\QUEUES\name` mit FIFO/LIFO/Priorität (Einträge reichen einen
  Fernzeiger weiter, Lesen wartet auf Wunsch), Prioritätsklassen
  Leerlauf/normal/zeitkritisch mit 32 Stufen je Thread, Prozess oder
  Prozessbaum (wer 3 s nicht drankam, geht einmal vor), Zeitgeber, die
  einmal oder regelmäßig eine Systemsemaphore freigeben. Test
  `\DEMO\IPCTEST`
- Bis zu 96 Programme gleichzeitig (ab 6.5, vorher 8), davon bis zu 8
  DOS-Boxen, und 32 Sitzungen. `TASKS=` in CONFIG.SYS legt die Zahl fest
  (16–96, wie `THREADS=` bei OS/2; ohne Angabe 32 unter 8 MB, 64 unter
  32 MB, sonst 96). Ein Platz kostet erst Speicher, wenn er benutzt wird:
  Kernelstapel und Taskbereich (TSS, LDT, Befehlszeile, Umgebung …) je
  Task in eigenen Seiten. PS, TOP, KILL, PSTREE, TASKMAN und UPTIME zeigen
  alle Plätze
- Mausrad und rechte Maustaste (6.8, 26.12.2026): PS/2-, serielle und
  USB-Mäuse mit Rad; in der Oberfläche rollt das Rad das Fenster unter dem
  Zeiger, auch in Win16-Programmen, die kein Rad kennen, dazu in LESS,
  EDIT, FM, REGEDIT und CFDISK im Textmodus und in DOS-Programmen mit
  CuteMouse-Erweiterung. Die rechte Taste öffnet in den eigenen Programmen,
  in Eingabefeldern und auf Titelleisten ein Kontextmenü
  (`docs/GUI-NATIV.md` „Mausrad und rechte Maustaste“)
- Freie Maus in virtuellen Maschinen (6.10): Unter VMware, QEMU und Proxmox
  wandert der Zeiger ohne Fangen zwischen AT-DOS und dem übrigen Bildschirm,
  ohne Einstellung; nur DOS-Programme in Grafik im Vollbild fangen ihn wie
  bisher (`docs/TREIBER.md` „Freie Maus“; geprüft in QEMU, nicht in VMware)
- Grafische Oberfläche mit Windows-3.x-Programmen (6.x, erster Stand):
  `GUI Programm.EXE` startet die Oberfläche in einer Grafiksitzung (VGA
  640×480×16) und darin ein Win16-Programm. Seit 6.8 genügt in CMD der
  Name des Programms: Läuft die Oberfläche, öffnet es sich dort (auch aus
  dem CMD-Fenster, aus Stapeldateien und mit Win32-Programmen), sonst
  startet sie mit (`docs/GUI-NATIV.md` „Programme starten“). Alle Win16-Programme laufen
  wie unter Windows 3.x kooperativ in einem Prozess mit gemeinsamer LDT;
  KERNEL, USER und GDI sind eigener Code (Fenster mit CUA-Rahmen,
  Nachrichten, Maus und Tastatur, Zeichnen direkt in den Bildspeicher
  (Menüs, Verschieben, Bildlauf und BitBlt vom Bildschirm über die
  VGA-Latches), Text,
  Linien, Rechtecke, Ellipsen, Knöpfe, MessageBox, Zeitgeber, lokale
  Halde, Dateien und INT 21h der Programme), dazu Menüs mit Untermenüs
  und Tasten-
  kürzeln, Bildlaufleisten, EDIT-Feld mit Zwischenablage, Dialoge aus
  Ressourcen, Listen sowie Öffnen-/Speichern-/Suchen-Dialoge (COMMDLG).
  Stürzt ein Win16-Programm mit einer Ausnahme ab (#GP, #SS, #PF …),
  beendet die Oberfläche wie Windows 3.1 nur dieses Programm und meldet
  „Anwendungsfehler“ (Kernel: FAPI_SEGCTL `SEG_XCPTHND`). Programme, die
  den Selektor 0040h fest laden (wie unter Windows 3.x erlaubt), bekommen
  das Abbild des BIOS-Datenbereichs; CMOS-Ports und CLI/STI laufen wie
  unter Windows (`gui/w16gp.c`); INT 1Ah liefert Takt,
  Uhrzeit und Datum.
  Notepad aus Windows 3.1 läuft damit vollständig; dazu Bitmaps
  (Speicher-DCs, BitBlt, LoadBitmap) und Abbildungsmodi – die freien
  osFree-Programme Minesweeper, Clock, Reversi und Taskman laufen, mit MDI,
  Symbolen und INI-Dateien auch der osFree-Programm-Manager (startet
  Programme per WinExec; `GUI` ohne Angabe nimmt wie Windows die Shell
  aus `[boot] shell=` der SYSTEM.INI; Fenster minimieren/maximieren,
  Systemmenü mit Verschieben/Größe ändern per Tastatur, Mauszeiger mit
  Formen (I-Balken, Sanduhr, Größenpfeile, Zeiger der Programme,
  WM_SETCURSOR, WM_GETMINMAXINFO); Standarddialoge auf den Vorlagen von Wine mit COMBOBOX;
  OLECLI ohne Server, OLE 2 zum Starten mit Verbunddateien, Speicherströmen,
  Anmeldung der Klassen, Querruf zu Servern in anderen Tasks (EXE-Server
  per /Embedding) und Einbetten mit Standard-Handler und Bildcache
  (OleCreate/OleLoad/OleDraw, zeichnet ohne Server), OLE-Zwischenablage
  (OleSetClipboard mit verzögertem Liefern über Tasks hinweg,
  OleFlushClipboard, OleCreateFromData), Moniker (Datei, Element,
  zusammengesetzt) mit ROT für alle Tasks, BindMoniker, Aufzählern und
  IParseDisplayName, statische Objekte (Metadatei, DIB), Verknüpfungen
  (OleCreateLink*, IOleLink, Strom „\1Ole“), Ziehen und Ablegen
  (DoDragDrop, auch zwischen Programmen), In-Place-Aktivierung
  (Server-Fenster im Container, gemeinsames Menü, OleTranslateAccelerator;
  Excel-5-Tabelle, WordArt 2 und MS Graph 5 In-Place in Word 6 mit den eingebauten
  OLE-DLLs),
  Benachrichtigungshalter (CreateOleAdviseHolder/CreateDataAdviseHolder),
  OLE-Automatisierung (OLE2DISP: BSTR, VARIANT, VariantChangeType mit
  allen Var*From*, SafeArray, aktive Objekte, Standard-IDispatch mit
  CreateDispTypeInfo/DispInvoke; OLE2NLS: Gebietsschema,
  CompareString, LCMapString; TYPELIB: Typbibliotheken im SLTG-Format
  lesen, auch die .OLB von Office, ITypeLib/ITypeInfo/ITypeComp)
  (COMPOBJ/OLE2/STORAGE/OLE2DISP/OLE2NLS/TYPELIB eingebaut,
  echte DLLs von Office gehen vor), Atome, Steuerelement SCROLLBAR, Aufrufspur mit
  Rückgaben über `SET GUITRACE=1` – Write aus Windows 3.1 läuft; der
  Programm-Manager aus Windows 3.1 legt Gruppen und Programme an, holt
  die Symbole aus den Programmen, startet sie und lädt seine .GRP-Dateien
  wieder: Symbole als Speicherblöcke wie unter Windows, Regionen,
  Schreibmarke, verworfene Speicherblöcke, ExitWindows; Bildlaufleisten
  nur bei Bedarf, proportionale Beschriftungen in Dialogen, Zuordnungen
  Dokument → Programm aus WIN.INI, Symbole zwischen Gruppen ziehen;
  MMSYSTEM mit sndPlaySound, MessageBeep-Klängen und waveOut über die
  Ton-FAPI, waveIn (Aufnahme, 6.6), midiOut über MPU-401 oder FM, midiIn (6.8,
  mit echtem MIDI-Gerät nicht getestet, `docs/MULTIMEDIA.md`),
  einstellbarer MIDI-Mapper und Klangbank der AWE32/64 (6.8, Systemsteuerung), MCI
  (waveaudio mit record/save, sequencer, cdaudio, avivideo mit AVI in
  RLE8, MS Video 1 und Cinepak samt Ton, 6.6) und mmio, MSVIDEO (DrawDib,
  Video für Windows 1.1; seit 6.8 mit Dekompressoren IC* und MCIWnd) – Medienplayer und
  Klangrecorder aus Windows 3.1 spielen;
  DLLs zur Laufzeit mit LibEntry, LZEXPAND, VER – die Systemsteuerung aus
  Windows 3.1 öffnet alle Bereiche; TrueType-Schriften mit eigenem
  Rasterer – Write und ChooseFont benutzen Arial, Times New Roman usw.;
  der Datei-Manager aus Windows 3.1 läuft: Baum, Dateiliste, Kopieren,
  Umbenennen, Löschen, Verzeichnis anlegen, alle Dateiangaben mit
  waagerechtem Blättern, „kein Datenträger“ bei leerem Laufwerk; der
  Lader lädt importierte DLLs selbst nach, löst Importe über Namen auf und
  setzt die Prologe exportierter DLL-Funktionen wie Windows, dazu WIN87EM (auch Gleitkomma-Befehle in Emulator-Form, INT 34h–3Dh),
  Catch/Throw und Fenster-Eigenschaften, dazu die Registrierungsdatenbank
  von Windows 3.1 (SHELL Reg*, Ablage `%WINDIR%\ATREG.REG`, übernimmt eine
  vorhandene REG.DAT; `GUI /REG Datei.REG` trägt .REG-Dateien ein wie
  `REGEDIT /S` (Programme, die `REGEDIT [/S] Datei` per WinExec starten,
  bekommen dasselbe, 15.12.2026; ohne Datei startet REGEDIT.EXE); innen schon benannte, typisierte Werte wie Win95/NT,
  Ablage im Format REGEDIT4) – Excel 5 registriert seine Typbibliothek und startet
  VBA (MMSYSTEM-Zeitgeber über timeSetEvent) und läuft bis zum leeren Arbeitsblatt, Word 6 bis zum leeren Dokument, die LDT eines Programms wächst bei Bedarf von 512 über 2048 bis 7.600 Einträge (nur die GUI braucht sie);
  TrueType-Schriftressourcen wie Windows 3.1: .FOT aus WIN.INI `[fonts]`,
  AddFontResource, CreateScalableFontResource, VER liest Ressourcen und
  Versionsdaten – der Schriftarten-Bereich der Systemsteuerung erkennt
  TrueType-Schriften, „Schriftarten hinzufügen“ listet die Schriften
  eines Verzeichnisses; Rasterschriften .FON wie MS Sans Serif/MS Serif (Größenwahl, Vergrößern, nachgebildetes Fett/Kursiv, Tabulatoren und Umbruch punktgleich mit Windows 3.1); Metadateien (Aufzeichnen Satz für Satz wie Windows 3.1, Regionen, Paletten, Bitmaps als DIB, Datei-Metadateien, Abspielen), OpenType .OTF mit
  TrueType- und CFF-Umrissen, Adobe Type 1 .PFB/.PFA wie ATM
  samt Multiple Master und ATM.INI, CID-OpenType; TrueType mit eigenem
  Bytecode-Interpreter gehintet wie Windows 3.1, Type 1/CFF senkrecht
  an Blue Zones und Stielen ausgerichtet, Kursiv/Fett nachgebildet);
  Programme aus Borland-Werkzeugen/Delphi 1 (iterierte Datensegmente,
  Code aus eigenen Blöcken über PrestoChangoSelector) – die freie Shell
  Calmira II startet mit Taskleiste und Startmenü; Delphi 1.0
  selbst läuft samt Debugger und Datenbank (6.8); GetWinFlags meldet
  den erweiterten Modus mit der echten CPU (Paint Shop Pro 3.11 verlangt
  einen 386, WordPerfect 6.0 den erweiterten Modus); Fensterprozeduren
  der eingebauten Klassen lassen sich direkt aufrufen (WordPerfect 6.0); Ressourcen mit
  Namen auch über die Namenstabelle aus Windows 3.0 (mIRC-Setup); DLLs,
  die sich gegenseitig importieren (MS Setup Toolkit, Lotus-Setup);
  StarOffice 4.0 (Text, Tabelle, Präsentation, Drucken) und WordPerfect
  6.0 samt Drucken (6.8);
  bis zu 128 Eingabefelder gleichzeitig (Aldus PageMaker 5.0 installiert
  und startet); selbstladende Programme mit eigenem Lader und eigenen
  Ressourcen-Ladern (das Setup von CorelDRAW 5 installiert von CD
  einschließlich Programmgruppe, CorelDRAW startet bis ins Hauptfenster;
  Segmente bei Bedarf, späte Bindung bei DLL-Kreisen); INI-Dateien bis 64 KB; bis 7.600
  Speicherblöcke (LDT-Einträge) für alle Win16-Programme zusammen.
  Beispiel
  `\DEMO\HELLOW.EXE`; Stand und Grenzen in `docs/GUI-WIN16.md`
- Seit 6.8 liegt die Win16-Schicht in `\DOS\SYSTEM\WIN16.DLL` und wird erst
  mit dem ersten Windows-Programm geladen; wer nur eigene Programme benutzt,
  spart rund 300 KB (`docs/GUI-WIN16.md` „WIN16.DLL“)
- Programme der 7.x (6.10): FAPI32-Programme (ELF, 32 Bit) starten
  unverändert ab einem 386, auch mit Fenstern. `FAPI32S.EXE` (Text) und
  `FAPI32W.EXE` (Fenster) bilden dafür Kernelaufrufe und Anzeigedienst der 7.x
  nach (`docs/FAPI32S.md`)
- Win32s, Stufe W4 und Netz (6.8): 32-Bit-Windows-Programme (PE) laufen über
  `WIN32S.DLL` und die eigene `KERNEL32.DLL` in einem eigenen, geschützten
  64-MB-Fenster, mit Ausnahmebehandlung und TLS; dazu USER32, GDI32,
  ADVAPI32, SHELL32 und COMDLG32 (rund 460 Funktionen, Dialoge, Menüs,
  Ressourcen), die eigenen `CRTDLL.DLL` und `COMCTL32.DLL` (Statuszeile,
  Werkzeugleiste, Kurzhinweise, Bildlisten, Registerkarten), WINMM, DDEML, Drucken, Haken
  und Universal Thunk. FreeCell, WinImage (Disketten lesen, schreiben,
  formatieren), SPlot und TechGraf laufen, MIDI JukeBox 2 startet. OLE geht
  über `OLE32.DLL`, `OLEAUT32.DLL` und `OLEDLG.DLL` mit dem eingebauten
  OLE 2: 16- und 32-Bit-Programme betten ineinander ein und bearbeiten an
  Ort und Stelle. Ins Netz kommen sie über `WSOCK32.DLL` (NCSA Mosaic 2.1
  lädt Webseiten), formatierten Text (RTF) zeigt und bearbeitet
  `RICHED32.DLL`. `COMCTL32.DLL` hat auch Listen, Bäume, Karteireiter,
  Spaltenköpfe und Assistenten wie Windows 95; Dialoge und Menüs dürfen
  `DIALOGEX`/`MENUEX` sein. Prüfprogramme `\DEMO\W32TEST.EXE`,
  `W32KTEST.EXE`, `W32UTEST.EXE`, `W32CTEST.EXE`, `W32VTEST.EXE`,
  `W32LTEST.EXE`, `W32OTEST.EXE`, `W32NTEST.EXE`, `W32RTEST.EXE`,
  `W32ATEST.EXE`, `W32GTEST.EXE`, `W32TTEST.EXE` und `W32PTEST.EXE`
  (`docs/WIN32S.md`). Pipes, Textprogramme mit umgelenkter Ausgabe und
  vererbte Handles gehen seit 28.12.2026; damit übersetzt Visual C++ 1.5
  mit „Build“ direkt in der Oberfläche
- Dateidialoge zeigen wie Windows 3.1 den Weg zum aktuellen Verzeichnis als
  Ordnerbaum mit Symbolen, auch Laufwerke haben Symbole (`docs/GUI-WIN16.md`
  „Ordnerbaum und Symbole“)
- Programme für Windows 95 (6.8, erste Stufen): 32-Bit-Programme sehen lange
  Dateinamen, der Dateidialog kann Mehrfachauswahl und eigene Felder der
  Programme. Threads laufen nebeneinander, auch wenn einer rechnet
  (`SET W32TICK=0` schaltet das Unterbrechen ab). Ob ein Programm Windows 95
  oder Win32s gemeldet bekommt, entscheidet der Kopf der EXE oder „Meldet
  Windows 95“ im Programm-Manager. Programme
  können Ordner aus einem Baum wählen lassen, Pfade und Bézierkurven zeichnen
  und EMF-Bilder aufzeichnen, die auch andere Programme lesen. WinZip 6.3,
  HTML Notepad und elf weitere wie PolyView, UltraEdit und WinImage 3.0 sind
  bedient (`docs/WIN32S.md` „Stand C1 und C2“ bis „Nachtest in 86Box“). Mit der
  eigenen `WING32.DLL` laufen Spiele und Abspieler, die WinG brauchen
- Die Oberfläche läuft seit 6.6 auch mit 2 MB RAM (mit
  Auslagerungsdatei): der NE-Lader lädt Segment für Segment in den
  auslagerbaren Programmbereich
- Eigene Programme der Oberfläche als FX-Prozesse (6.5, wie Programme am
  Presentation Manager von OS/2): GUI.EXE ist Server, Win16 nur ein
  Teilsystem darauf. Ein Programm verbindet sich über die Warteschlange
  `\QUEUES\ATGUI` und ein gemeinsames Segment (Bibliothek `apps/atgui.c`,
  Kopf `apps/atgui.h`, Funktionen `Gui…`); je Programm führt ein Vertreter
  in GUI.EXE die Aufrufe aus, Fenster- und Dialogprozeduren laufen im
  Programm selbst. Aufrufe ohne Ergebnis werden gebündelt, ein Umlauf
  kostet in QEMU ~0,1 ms. Texte ANSI, `GuiOemToAnsi` für FAPI-Namen. Endet
  ein Programm hart, verschwinden seine Fenster. `mkfx --gui` markiert
  solche Programme, die GUI startet sie ohne eigene Sitzung. In CMD genügt
  der Name: Läuft die Oberfläche nicht, startet sie mit (6.9, 30.12.2026,
  auch für Win16; über SSH kommt eine Meldung). Test
  `\DEMO\GTEST.EXE`; Entwurf `docs/GUI-NATIV.md`. Seit 23.12.2026 (6.7)
  mit Zwischenablage (`apps/guiclip.c`: Text, eigene Formate, Blöcke über
  64 KB, auf Abruf) und `GuiUnregisterClass`, Test `\DEMO\CLIPTEST.EXE`
- Shell „Programme“ (`PROGMAN.EXE`, bis 03.12.2026 `PROGRAMM.EXE`, 6.5,
  eigener Entwurf, FX-Prozess; die eigenen GUI-Programme tragen die
  Dateinamen von Windows 3.1, damit Aufrufe aus Windows-Programmen sie
  finden – eine vorhandene Windows-Installation geht beim Suchen vor;
  alte Einträge in ATPROG.INI werden umgesetzt):
  `GUI` ohne Angabe startet sie. Gruppen als MDI-Fenster mit Symbolen,
  Starten per Doppelklick oder Eingabe (Win16-, FX- und DOS-Programme,
  Textprogramme in eigener Sitzung), Neu/Eigenschaften/Löschen,
  Ausführen, Fenster anordnen, Strg+F6 nächste Gruppe, Oberfläche
  beenden; Ablage `ATPROG.INI` in `\DOS` (Windows-Verzeichnis,
  bei alten Installationen `\DOS\GUI`, `docs/SYSTEM-DATEN.md`); Symbole
  (eigene Zeichnungen, `tools/mkicons.py`) seit 17.12.2026 im Programm
  selbst (Ressourcenteil im FX-Format, „Programmformat“), keine .ICO-Dateien
  mehr. Seit 21.12.2026 wie der Programm-Manager von Windows 3.1:
  Gruppendateien (.GRP) und PROGMAN.INI übernehmen (beim ersten Start von
  selbst), `[Restrictions]` (NoRun, NoClose, NoSaveSettings, NoFileMenu,
  EditLevel), Eigenschaften mit Arbeitsverzeichnis, Tastenkombination
  (überall gültig, `GuiSetHotKey`), Als Symbol, Durchsuchen und Anderes
  Symbol, Autostart-Gruppe (`docs/GUI-NATIV.md`); Ausführen mit
  Durchsuchen und Als Symbol (6.7). Datei/„Standardgruppen
  wiederherstellen“ ergänzt fehlende Gruppen und Programme der
  Grundausstattung, eigene bleiben (6.7). Gruppe „Verwaltung“ wie bei
  Windows NT (6.7): Festplatten-, Geräte- und Task-Manager, Systeminfo
  (seit 6.8 „Diagnose“), seit 6.9 auch der Registrierungs-Editor.
  Seit 24.12.2026 dürfen
  Einträge auch auf Dokumente zeigen (`Beispiel.XLS`): sie öffnen das
  zugeordnete Programm und zeigen dessen Symbol; läuft es schon, bekommt
  es die Datei per DDE (Excel 5). Dieselbe Mappe in zwei Excel: das zweite
  öffnet sie wie unter Windows 3.1 schreibgeschützt (`docs/GUI-WIN16.md`
  „Freigabe“). Auf der Platte und Setup-Diskette 3
- Info-Fenster mit Speicher (6.7, 24.12.2026): Hilfe/Info im
  Programm-Manager und `ShellAbout` der Win16-Programme zeigen Version,
  Prozessor, Arbeitsspeicher gesamt und frei, freie Auslagerung und die
  freien Systemressourcen (`docs/GUI-NATIV.md` „Info-Fenster“); seit
  26.12.2026 (6.8) mit dem echten Prozessornamen („Pentium II“),
  seit 30.12.2026 (6.9) mit der Build-Nummer hinter der Version
- Zubehör aus osFree (21.12.2026, `osfree/README.md`): Kartei
  (`CARDFILE.EXE`) und Paintbrush (`PBRUSH.EXE`) – echte Win16-Programme –,
  Reversi (`REVERSI.EXE`) und Minesweeper (`WINMINE.EXE`), seit 6.9
  (30.12.2026) eigene Programme der Oberfläche auf Deutsch und Englisch.
  Quelltext im Repository (BSD-3-Clause bzw. LGPL-2.1-or-later). Im
  Programm-Manager unter „Zubehör“ und „Spiele“. Auf der Platte und
  Setup-Diskette 8 (Paintbrush 5). Kartei und (seit 6.8) Paintbrush sind deutsch, mit
  `SET LANG=EN` Paintbrush englisch
- Paintbrush seit 6.8 (26.12.2026) weitgehend neu: Text mit
  Schriftwahl, Kurve, Vieleck, freie Auswahl, Sprühdose, Farbe aufnehmen,
  Lupe (2/4/8-fach mit Raster), Auswahl verschieben/kopieren (Strg),
  Rückgängig, Bild umkehren/spiegeln/drehen/Größe, Öffnen und Speichern
  (1/4/8/24 Bit, liest auch RLE und OS/2-Bitmaps, bis 2048×2048),
  Drucken, Nachfrage bei Änderungen
- Neues Zubehör (6.8, 26.12.2026, eigene Programme, Setup-Diskette 3,
  `docs/GUI-NATIV.md` „Zubehör 6.8“): Zeichentabelle (`CHARMAP.EXE`),
  Ablage-Betrachter (`CLIPBRD.EXE`, liest und schreibt `.CLP`, seit 6.9
  FAPI statt Win16), Solitär
  (`SOL.EXE`), Terminal (`TERMINAL.EXE`, COM1–COM9, VT100, XMODEM,
  seit 27.12.2026 auch SSH und Telnet mit gespeicherten Verbindungen),
  Kalender (`CALENDAR.EXE`, Termine, Wecker, liest und schreibt `.CAL`),
  Makrorecorder (`RECORDER.EXE`, Tasten und Maus aufzeichnen und auf ein
  Tastenkürzel abspielen), Objekt-Manager (`PACKAGER.EXE`, eine Datei oder
  einen Befehl als Symbol in ein Dokument einfügen, OLE 2 und OLE 1),
  Schreibprogramm (`WRITE.EXE`, Schriften, Absätze, Bilder, Kopf-/Fußzeile,
  Drucken, liest und schreibt `.WRI`)
- Serieller Empfang mit Puffer (6.8, 26.12.2026): COM1–COM4 sammeln über den
  Interrupt je 4 KB, 16550 mit Warteschlange, auf Wunsch RTS/CTS
  (`docs/TREIBER.md` „Serielle Anschlüsse“)
- Druck-Taste (6.8, 26.12.2026): Druck legt in der Oberfläche den ganzen
  Bildschirm, Alt+Druck das aktive Fenster als Bild in die Zwischenablage
  (`docs/GUI-NATIV.md` „Druck-Taste“); im DOS-Vollbild bekommt sie weiter
  die Box
- „Dateien“ (`WINFILE.EXE`, vorher `DATEIEN.EXE`, 6.5, nach dem Vorbild des Datei-Managers von
  Microsoft – MIT-Quelltext – und der Fassung von H. Schinagl, eigener
  Code, FX-Prozess mit langen Namen): Laufwerksleiste, mehrere
  Verzeichnisfenster (MDI) mit Ordnerbaum, eigener Dateiliste (Symbole,
  Spalten, Mehrfachauswahl mit Umschalt/Strg) und verschiebbarer Teilung,
  Statuszeile wie WINFILE, im Baum hinter dem Laufwerk das Dateisystem wie
  bei NT (`C:\ - FAT32`, 6.9); Ziehen und Ablegen zwischen Fenstern, auf
  Ordner, Laufwerke und Programme (Strg kopiert, Alt/Umschalt verschiebt);
  Menüs Datei/Datenträger/Verzeichnisse/Ansicht/Optionen/Fenster wie
  WINFILE: Öffnen, Bearbeiten (F12), Verschieben (F7), Kopieren (F8),
  Zwischenablage (Strg+C/X/V), Löschen, Umbenennen (F2), Eigenschaften
  (Alt+Eingabe), Ausführen, Zuordnen (WIN.INI), Verzeichnis erstellen,
  Suchen (Strg+F), Dateien auswählen, Cmd Shell (Strg+K), Gehe zu
  (Strg+G), Datenträger kopieren/benennen/formatieren
  (seit 30.12.2026 Dialog wie NT: Laufwerk, Kapazität nach Laufwerksart,
  Bezeichnung, Dateisystem, QuickFormat, mit Fortschritt); Ansicht Name/alle/
  bestimmte Angaben, Sortierung nach Name/Typ/Größe/Datum (natürliche
  Sortierung), Angaben auswählen (Muster, Typen, versteckte); Optionen
  Bestätigen, Leisten, Symbol nach Programmstart, Einstellungen und
  Fenster in `ATFILE.INI`
- „Notizen“ (`NOTEPAD.EXE`, vorher `NOTIZEN.EXE`, 6.5, eigener Entwurf, FX-Prozess): Texteditor
  auf dem EDIT-Feld des Kerns (bis 60 KB), Öffnen/Speichern (unter) über
  die Standarddialoge, Rückgängig, Zwischenablage, Alles markieren,
  Suchen/Weitersuchen (F3), Zeichensatz DOS (Codepage, Vorgabe) oder
  Windows (ANSI), LF-Dateien werden beim Laden zu CR LF, Nachfrage bei
  Änderungen (auch beim Beenden der Oberfläche); seit 6.8 Drucken
  (Dateiname als Kopf-, Seitenzahl als Fußzeile) und Uhrzeit/Datum (F5)
- Uhr, Rechner, Systeminfo (`CLOCK.EXE`, `CALC.EXE`, `SYSINFO.EXE`, 6.5,
  eigene Entwürfe, FX-Prozesse): Zifferblatt mit drei Zeigern und Datum
  (ohne Flackern über ein Speicherbild), Taschenrechner mit Dezimal-
  arithmetik ohne Gleitkomma (36 Stellen, 12 hinter dem Komma; Maus und
  Tastatur; Punkt vor Strich und Klammern, x^y, Wurzel, 1/x,
  Prozent, Speicher, Zwischenablage; seit 6.8 Ansicht „Wissenschaftlich“:
  Winkelfunktionen samt Umkehrung in Grad/Bogenmaß/Neugrad, ln, log, e^x,
  10^x, gebrochene Potenzen, n! bis 24, Mod, Int, Hex/Okt/Bin mit 32 Bit
  und And/Or/Xor/Not/Lsh/Rsh). Systeminfo ist seit 6.8 die
  „Diagnose“: zehn Seiten zu Version, System, Anzeige, Laufwerken,
  Speicher, Treibern, Diensten, Ressourcen (IRQ, DMA, Ports, PCI),
  Umgebung und Netzwerk, dazu ein Bericht als Textdatei
  (`docs/GUI-NATIV.md` „Diagnose“); mit ECC-Speicher am Intel 440BX/GX
  zeigt die Seite „Speicher“, wie viele Fehler berichtigt wurden und in
  welcher Speicherbank (`DEVICE=ECC.SYS`, `docs/TREIBER.md`
  „ECC-Speicher“)
- Befehlszeile und DOS-Box im Fenster der Oberfläche (6.6, `CONHOST.EXE`,
  wie DOS-Fenster im erweiterten Modus von Windows 3.x): „Befehlszeile“ und
  „DOS-Box“ aus PROGMAN und jedes Text-/DOS-Programm über WinExec laufen in
  einem Fenster; Tasten gehen an die Sitzung, solange ihr Fenster den Fokus
  hat; Alt+Eingabe schaltet ins Vollbild und zurück. DOS-Programme in 320×200
  mit 256 Farben (Modus 13h) und CGA laufen seit 6.10 auch im Fenster, samt Maus
  (`docs/DOSBOX.md` „Grafik im Fenster“), andere Grafik geht von selbst
  ins Vollbild; EXIT schließt das Fenster (FAPI 6Fh, `EXEC_WINDOW`);
  die Maus wirkt im Fenster wie im Vollbild (Programme mit MouOpen und
  INT 33h der DOS-Box, z. B. MSD; `VW_MOUSE`, 18.12.2026)
- Systemsteuerung (`CONTROL.EXE`, 6.6, eigener Entwurf, FX-Prozess):
  Farben (Schemata, seit 6.7 auch eigene, jedes Element einzeln, seit 6.9
  auch „Redmond“; Menüs und Dialoge folgen seitdem dem Schema), Desktop
  (6.7: Hintergrundbild, Muster, Bildschirmschoner mit `ATSAVER.SCR`,
  Blinkrate), Maus (seit 6.7 Zeigergeschwindigkeit, Doppelklick, Tasten
  tauschen), Tastatur (Verzögerung, Wiederholrate), Datum/Uhrzeit,
  Ländereinstellungen (WIN.INI `[intl]` und COUNTRY= in der CONFIG.SYS;
  Euro-Länder mit EUR, € mit AltGr+E),
  Anschlüsse (6.7: COM1–COM4, `[ports]`), Klang (Ereignissen Klänge zuordnen wie Windows 3.1, eigene
  Systemklänge, Lautstärke; `docs/MULTIMEDIA.md`), Schriftarten (Anzeigenamen wie
  Windows 3.1 aus der Schriftdatei bzw. WIN.INI `[fonts]`, TrueType in
  `\DOS\FONTS`, Core Fonts laden), Drucker (Standarddrucker, Anschluss
  je Drucker); Ablage in WIN.INI mit den Schlüsseln von
  Windows 3.1, die GUI übernimmt sie beim Start; Anzeige (6.6) wie
  „Eigenschaften von Anzeige“ bei Windows 98/2000: Farben (16, 256, High
  Color mit 16 Bit je Punkt) und Bildschirmbereich (640×480 bis
  1920×1200, was die Karte über VESA meldet;
  seit 6.7 nur Modi, deren Bildschirmkopie höchstens ein Achtel des
  Arbeitsspeichers belegt, mit Hinweis) mit Bild des Bildschirms,
  „Erweitert…“ mit allen Modi der Karte, Umstellen sofort ohne Neustart,
  15 s zum Bestätigen, sonst zurück; Ablage wie bei Windows NT in der
  Registry (`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VESA\
  Device0`, `DefaultSettings.BitsPerPel`/`XResolution`/`YResolution`)
  Seit 6.7/5.7 auch „System“ (Auslagerungsdatei, Platten-Cache, Sprache
  der Programme) und „Netzwerk“ (Adresse oder DHCP, DNS, Rechnername,
  Firewall) in `CTLSYS.EXE` – beide ändern nur ihre Zeilen in der
  CONFIG.SYS (alte Fassung `CONFIG.BAK`); „System“ öffnet in 6.7 auch den
  Geräte-Manager (`DEVMGR.EXE`); 6.8/5.8: Desktop, Schriftarten und Cursor
  in `CTLDESK.EXE` (Fenster ausgefüllt ziehen, Raster, Rahmenbreite,
  Alt+Tab ohne Kasten, Symbolabstand, vier Schoner mit Kennwort,
  Schriftmuster, TrueType aus/nur TrueType, Schemata und eigene Dateien
  für Mauszeiger), Konsole (Farben, Zeilen, Cursor, Vollbild) und Dienste
  (`RUN=`-Programme starten, beenden, abschalten) in `CTLSYS.EXE`, Geräte
  (nur 6.8, ruft den Geräte-Manager), Domänenbeitritt über
  „Netzwerk“, „Domäne...“ (KINIT und DOMJOIN, `docs/GUI-NATIV.md`
  „Ausbau 6.8“);
  fremde Win16-Module (`.CPL`) aus `\DOS\SYSTEM` über den Helfer
  `CPLRUN.EXE`, `docs/GUI-NATIV.md`.
- Klangrecorder (`SOUNDREC.EXE`, 6.6, eigener Entwurf nach dem Vorbild
  von Windows 3.1, FX-Prozess, Gruppe Zubehör): WAV öffnen, abspielen,
  aufnehmen (Audio-FAPI, 11025 Hz/8 Bit/mono, bis 512 KB), vor/nach der
  Stelle löschen, lauter/leiser/umkehren, speichern; `docs/MULTIMEDIA.md`
- Medienplayer (`PLAYER.EXE`, 6.10, eigener Entwurf, FX-Prozess, Gruppe
  Zubehör, Diskette 8), ersetzt die Medienwiedergabe `MEDIA.EXE` der 6.6
  bis 6.9: MPEG-1-Filme (`.MPG`, Video-CD), AVI mit DivX 3, MS-MPEG4 v2,
  Cinepak, Video 1, RLE oder unkomprimiert, Musikdateien (MP3, M4A, FLAC, WAV
  usw.), MIDI (`.MID`, `.RMI`) und Audio-CDs; Vollbild, Einzelbild vor und
  zurück; von der Setup-CD außerdem MP4, MOV, MKV und WebM mit MPEG-4, MPEG-2, VP8, VP9,
  ProRes, DV und vielen anderen Bildformaten, H.264 und HEVC nur aus dem eigenen Bau
  (`AVPAT=1`, Patente, `docs/CODEC-AVV.md`; eigene Module `docs/CODEC-BAUEN.md`); Timecode, Sprung auf Zeit oder Bild, Lautstärke, Codec-Informationen, Dekoder mit MMX; `PLAYER Datei` bzw.
  `PLAYER cdda:` spielt gleich; `docs/MEDIEN.md`
- Vorschaubilder von Filmen im Datei-Manager (6.10): Feld unter dem
  Verzeichnisbaum, geholt von `THUMB.EXE` im Hintergrund, abschaltbar; liest
  gebremst, solange ein Film mit Ton läuft;
  `docs/MEDIEN.md` „Vorschaubilder“
- Druck-Manager (`PRINTMAN.EXE`, 6.6, eigener Entwurf nach dem Vorbild
  von Windows 3.1, FX-Prozess): Warteschlange von PRINT je Anschluss mit
  Drucker (Standarddrucker mit „(Standard)“) und Zustand
  (Druckt/Angehalten/Bereit), Aufträge mit Titel,
  Größe und Fortschritt; Anhalten, Fortsetzen, Löschen
- Hilfe (`WINHELP.EXE`, 6.6, eigener Nachbau, FX-Prozess, Diskette 4):
  zeigt Hilfedateien von Windows 3.0 und 3.1 (`.HLP`, LZ77, Phrasen, Bilder,
  Tabellen), Sprünge und Popups (auch in andere Dateien), Suchen über
  Stichwörter, Zurück, Bisher, Blättern, eigene Knöpfe und die üblichen
  Makros, Bilder aus Office-DLLs (SHARERES/T3EWCLASS), klickbare Stellen
  in Bildern (SHG), Kopieren und Drucken des
  Themas; Win16-Programme rufen sie über `WinHelp()` (F1) auf, die
  Aufträge holt WINHELP mit der Kernfunktion `GnHelpReq` ab; Aufruf von
  Hand `WINHELP datei [-i nummer | -k stichwort]`; Makros der Themen
  (Office-Ratgeber) seit 23.12.2026 – `docs/WINHELP.md`. Seit 6.8 eigene
  Hilfe zu allen Programmen der Oberfläche, deutsch und englisch, über F1
  oder das Menü „Hilfe“ (`ATDOSDE.HLP`/`ATDOSEN.HLP`, Diskette 7,
  Texte in `hlp/`, Übersetzer `tools/mkhlp.py`, ebenda „Eigene Hilfe“)
- Task-Manager (`TASKMGR.EXE`, 6.6, eigener Entwurf nach dem Vorbild von
  Windows NT, FX-Prozess): **Strg+Umschalt+Esc** in der Oberfläche öffnet
  ihn (läuft er schon, kommt er nach vorn; ebenso Strg+Esc, Alt+Tab
  wechselt wie Windows 3.1 mit Kasten zwischen den Programmen); Karten „Anwendungen“
  (Programme der Oberfläche mit Status „Läuft“/„Keine Rückmeldung“, Task
  beenden – hängt das Programm, nach Rückfrage sofort –, Wechseln zu,
  Neuer Task), „Prozesse“ (alle Prozesse des Kernels mit PID, Art,
  Sitzung, CPU-Anteil, Speicher, Priorität; Prozess beenden mit Rückfrage,
  Priorität über die rechte Maustaste) und „Leistung“ (CPU-Auslastung und
  Speicher mit Verlauf, Speicher, Platten-Cache, Auslagerung, Prozesse,
  Threads, Laufzeit; die Speicherauslastung zählt den Platten-Cache seit
  22.12.2026 nicht mit, wie MEM ihn getrennt zeigt), Statuszeile, Aktualisierung 0,5/1/4 s oder angehalten;
  zeichnet je Takt nur Geändertes (auf dem 386DX GUI.EXE 2 % statt 27 %
  im Leerlauf).
  Hängt die Oberfläche selbst (liest die Taste 3 s nicht) oder drückt man
  zweimal, kommt der Text-Task-Manager TASKMAN
- Registrierungsdatenbank als Dienst wie NT (`docs/REGISTRY.md`, Stufe 1):
  `REGSRV.EXE` (startet beim ersten Bedarf von selbst wie der wineserver
  von Wine; `RUN=REGSRV.EXE` geht weiter) hält den Baum von NT
  (`\Registry\Machine\SYSTEM`, `SOFTWARE`, `HARDWARE`,
  `\Registry\User\.DEFAULT`; `HKEY_CLASSES_ROOT` und
  `CurrentControlSet` als Verweise) mit UTF-16-Namen, Zeit je Schlüssel,
  allen Werttypen und flüchtigen Schlüsseln; Programme sprechen ihn über
  `\PIPE\REGISTRY` (Bibliothek `apps/regcli.c` mit Win32-Namen
  `RegOpenKeyEx` usw.). Ablage je Hive als Text im Format von Wine in
  `\DOS\SYSTEM\CONFIG\SYSTEM.REG`/`SOFTWARE.REG`/`DEFAULT.REG`, sicher
  geschrieben (.NEW, dann umbenennen) 2 s nach einer Änderung und beim
  Herunterfahren; beim ersten Start wird `ATREG.REG` der Oberfläche
  übernommen. `REG QUERY|ADD|DELETE|IMPORT|EXPORT|FLUSH` wie bei NT
  (REGEDIT4 und REGEDIT von Windows 3.1 lesen, REGEDIT4 schreiben),
  `REGSRV /STOP` sichert und beendet. `REGEDIT.EXE` (15.12.2026,
  `docs/REGEDIT.md`): `/S`, `/E`, `/D` auf der Kommandozeile, ohne
  Datei Baum und Werte zum Ansehen und Bearbeiten (alle Werttypen,
  Umbenennen, Suchen, Import/Export) – im Textmodus wie FM, in der
  Oberfläche als Fenster; Win16-Programme, die REGEDIT ohne Datei
  starten, bekommen es. Die Oberfläche ist Kunde, sobald
  der Dienst läuft (sonst wie bisher ATREG.REG). Stufe 2: WIN.INI-
  Abschnitte der Systemsteuerung (Farben, Maus, Tastatur, Land, Klang)
  liegen wie bei NT unter `HKEY_CURRENT_USER\Control Panel`; die
  Registry gilt, die WIN.INI wird für Win16-Programme mitgeführt
- IFS-Schicht; FAT12 und FAT16 stecken wie bei OS/2 fest im Kernel, mit
  Unterverzeichnissen, Partitionstabelle und 32-Bit-Sektornummern
- Schreiben auf FAT12/16 (Diskette, IDE, SCSI): anlegen, schreiben,
  löschen, Verzeichnisse anlegen/entfernen, umbenennen und verschieben.
  Daten gehen sofort auf den Datenträger, die FAT am Ende jeder Operation in
  beide Kopien; Zeitstempel aus der CMOS-Uhr. Gewechselte Disketten
  werden neu eingelesen, Schreibschutz wird erkannt
- Parallele Plattenzugriffe (6.0, Phase 6): Sperren je Laufwerk und je
  Treiber statt einer Kernelsperre – Kopieren auf verschiedene Laufwerke
  läuft gleichzeitig, siehe „Treiber mit Interrupt“
- FAT32 (6.0): Partitionen vom Typ 0Bh/0Ch werden eingehängt, gelesen
  und beschrieben, lange Namen dort immer im Windows-95-Format (VFAT);
  Sauber-Bit (FAT[1] Bit 27) und FSInfo wie Windows 95/98. CHKDSK nennt
  das Dateisystem und prüft FAT32 mit `UFAT32.EXE` (Ketten, Größen,
  Querverbindungen, verlorene Ketten -> FILEnnnn.CHK, FAT-Kopien; die FAT
  bleibt auf der Platte, Bitmaps in eigenen Segmenten). UNDELETE,
  DEFRAG (auch `/U`) und der Oberflächentest `CHKDSK /R` (bzw. SCANDISK)
  gehen auf FAT32 ebenso über `UFAT32.EXE`. `FORMAT X:
  /FS:FAT32 [/Q] [/V:Name]` legt FAT32 an (Clustergröße wie Windows 98,
  ohne /Q mit Oberflächentest, seit 6.10 mit bis zu 32 KB je Auftrag). FDISK fragt beim Erstellen einer
  primären Partition oder eines logischen Laufwerks nach dem Dateisystem
  (FAT, FAT32 – 0Bh, über 8 GB 0Ch –, HPFS 07h, ext2 83h), FORMAT nimmt es dann
  ohne /FS von selbst. `SYS` macht FAT32-Partitionen startfähig (Bootsektor mit
  zweitem Teil in Sektor 2, LBA-Erweiterungen des BIOS, sonst CHS).
  `CONVERT X: /FS:FAT32 [/V]` wandelt eine FAT16-Partition an Ort und
  Stelle in FAT32 um, ohne Daten zu löschen (wie CVT.EXE von Windows 98,
  auch das Startlaufwerk im Betrieb): erst CHKDSK, dann `UFAT32
  /CONVERT` – kleinere Zuordnungseinheiten (Tabelle wie FORMAT), die
  Daten bleiben liegen, nur der künftige FAT-Bereich und der feste Stamm
  werden in freie Cluster kopiert; Partitionstyp 06h/04h -> 0Bh,
  0Eh -> 0Ch, Startcode von AT-DOS wird zum FAT32-Startcode. Bis zur
  Rückfrage ändert es nichts; lange Namen im EA-Format werden dabei in
  VFAT-Einträge übertragen (wie Windows 95/98 sie liest) und `EA DATA. SF`
  gelöscht – mit `LONGNAMES=EA` in der CONFIG.SYS bleiben sie in der
  EA-Datei, und FAT32 benutzt dann ebenfalls das EA-Format (bei AUTO,
  wenn im Stamm eine `EA DATA. SF` liegt). `CONVERT X: /FS:FAT16 [/V]`
  wandelt umgekehrt eine FAT32-Partition bis etwa 2 GB zurück in FAT16
  (größere Zuordnungseinheiten; erst werden Dateien so geordnet, dass je
  neue Zuordnungseinheit nur eine Datei liegt – unterbrechbar, das
  Laufwerk bleibt dabei FAT32 –, dann FAT, Stamm mit 512 Einträgen,
  Bootsektor und Partitionstyp 0Bh -> 06h, 0Ch -> 0Eh; lange Namen im
  EA-Format bleiben, VFAT-Namen ebenso; `/LFN:VFAT` bzw. `/LFN:EA`
  zusammen mit `/FS:` legt die Form der langen Namen danach fest, in
  beide Richtungen; den geänderten Partitionstyp liest der Kernel gleich
  neu ein, hin und zurück geht ohne Neustart; ist das Laufwerk belegt –
  etwa das Startlaufwerk mit Auslagerungsdatei –, merkt CONVERT es wie NT
  für den nächsten Start vor, wandelt dann um und startet neu). `CONVERT X: /GROW` (6.7, 24.12.2026) lässt das
  Dateisystem (FAT12/16/32, HPFS, ext2, ext3) auf die Größe seiner
  Partition wachsen, ohne Daten zu löschen, mit `/FS:FAT32 /GROW` bei
  FAT16 über dessen Grenze hinaus; das Startlaufwerk beim nächsten
  Neustart (`UGROW.EXE`, Diskette 6, `docs/WERKZEUGE.md` „UGROW“).
  `CONVERT X: /LFN:VFAT` bzw.
  `/LFN:EA` wandelt die langen Namen eines FAT-Laufwerks (FAT12/16/32,
  auch Disketten) nachträglich in die eine oder andere Form (hin und
  zurück; Zeichen außerhalb CP437 werden beim Weg nach EA zu `_`; der
  feste Stamm von FAT12/16 wächst nicht – passt etwas nicht, bleibt alles,
  wie es war; `/LFN:EA` ohne VFAT-Namen legt eine leere `EA DATA. SF`
  als Merker an, damit neue lange Namen auch bei `LONGNAMES=AUTO` und
  FAT32 ins EA-Format kommen). Umleitungen nehmen Namen in Anführungszeichen
  (`echo x > "Brief an Hans.txt"`)
- Gerätetreiber als Dateien: `CONFIG.SYS` lädt per `DEVICE=` Ring-0-Treiber,
  die über DevHlp mit dem Kernel sprechen. Dabei: `AHA154X.SYS` (Adaptec
  AHA-1540/1542, SCSI, Busmaster mit Mailboxen; läuft auch mit dem
  kompatiblen BusLogic BT-545C) und `IDE.SYS` (bis zu
  acht IDE-Geräte: primärer und sekundärer Kanal, seit 6.7 auch der dritte
  und vierte am ISA-Bus und PCI-Karten, unten; PIO, LBA oder CHS für
  Platten ohne LBA; ATAPI-CD-ROMs als Einheit; dazu MFM/RLL-Platten am
  WD1003 und ESDI am WD1007, Geometrie aus der Tabelle des BIOS) – beide lesen und schreiben,
  CD-ROMs (2048-Byte-Blöcke) nur lesen
- Die mitgelieferte `CONFIG.SYS` nennt alle Einstellungen mit Erklärung
  (Treiberschalter, Cache, lange Namen, Land/Codepage, Boxen); was nicht
  gebraucht wird, steht als `REM`-Beispiel darin.
- F8 beim Start wie bei MS-DOS 6 (auch schon während der BIOS-Meldungen
  getippt; danach wartet der Kernel eine Sekunde): jede Zeile der
  `CONFIG.SYS` wird mit `[J,N]?` gefragt, dann „AUTOEXEC.CMD ausführen“
  und jede ihrer Zeilen (`REM` nicht); Esc führt den Rest ohne Fragen
  aus. CMD bekommt dafür vom Kernel `/STEP`. Eine `CONFIG.SYS` über
  8 KB wird mit Meldung übergangen (vorher still).
- F5 beim Start wie bei MS-DOS 6 (Notstart, `docs/NOTSTART.md`): nur die
  `BASEDEV=`-Zeilen der `CONFIG.SYS` gelten (Plattentreiber), kein
  ISA-PnP, keine Auslagerungsdatei, `CMD.EXE /P` ohne `AUTOEXEC.CMD`,
  Variable `NOTSTART=1`, „Notstart“ in der Statuszeile; die DOS-Box
  liest `DOSBOX.INI`, ihre `CONFIG.SYS` und die `AUTOEXEC.BAT` nicht.
  `BASEDEV=` wie bei OS/2: Treiber, die vor allen anderen Zeilen geladen
  werden (die mitgelieferte `CONFIG.SYS` lädt die Plattentreiber so).
  Findet sich danach die Startpartition nicht (Treiber fehlt oder
  scheitert), hängt der Kernel das Startlaufwerk über INT 13h des BIOS
  ein (langsam, aber das System kommt hoch).
- `CONFIG.SYS` wie MS-DOS: `DEVICE=`, `DEVICEHIGH=` (auch mit `/L:`),
  `IFS=`, `FILES=` (Tabelle offener Dateien, 8–218, Vorgabe 20),
  `CACHE=kb[,s[,max]]` (Platten-Cache wie SMARTDRV, aber im Kernel wie
  bei OS/2: Festplatten schreiben s Sekunden verzögert, Vorgabe 5, `,0`
  sofort. Geht dabei etwas verloren, erfährt es seit 6.8 das Programm
  (`FAPI_ERR_WRITE`, `docs/KERNEL.md` „Schreibfehler“). Dynamisch wie bei Windows NT (6.0): kb ist die Mindestgröße
  (ohne Angabe nach Speicher, z. B. 128 KB bei 2 MB), darüber wächst der
  Cache in freien Speicher bis max (ohne Angabe halber Speicher,
  höchstens 32 MB; `CACHE=1024,5,1024` = feste Größe), lässt immer 1/8
  des Speichers (512 KB–4 MB) frei und gibt saubere 4-KB-Seiten ab,
  sobald ein Programm oder eine DOS-Box Speicher braucht; DPMI/XMS der
  Boxen zählen den abgebbaren Teil als frei. MEM zeigt Größe, Spanne,
  „verfügbar“ und Trefferquote; `BUFFERS=` gilt nur noch als
  Untergrenze), `SWAPPATH=[X:]\Verzeichnis [KB]` (6.1, wie OS/2:
  Auslagerungsdatei `SWAPPER.DAT` für die DOS-Boxen; ohne Angabe auf
  Rechnern bis 16 MB in `\SWAP` des Startlaufwerks (eigenes Verzeichnis:
  nicht im Stamm, nicht bei den Systemdateien), doppelte
  RAM-Größe, 2–8 MB, bei wenig Platz auf der Platte weniger;
  `SWAPPATH=OFF` schaltet ab. Legt der Kernel das
  Verzeichnis selbst an, ist es seit 6.9 versteckt und System; BACKUP, ZIP,
  TAR, LHA und 7ZA lassen `SWAPPER.DAT` weg (`is_swapfile` in
  `apps/util.h`). Den Code der DOS-Box
  (98 KB) lädt der Kernel seit 27.12.2026 erst mit der ersten Box aus
  `\DOS\SYSTEM\BOXCODE.BIN` (Diskette 7, gehört zur `ATDOS.SYS` aus
  demselben Bau); `BOXCODE=RESIDENT` lädt ihn gleich beim Start
  (`docs/BOXCODE-BEDARF.md`). Reicht der Speicher
  nicht – auch nicht, nachdem der Platten-Cache abgegeben hat –, gehen
  selten benutzte Seiten der Boxen in die Datei und kommen beim nächsten
  Zugriff zurück; so laufen z. B. sechs Boxen auf einem 4-MB-Rechner,
  drei auf 2 MB. MEM zeigt Größe und Belegung. Seit 6.6 liegen auch die
  Segmente der Programme in 4-KB-Seiten (Programmbereich bei 1–2 GB
  linear): neue Segmente bekommen ihre Seiten erst beim ersten Zugriff,
  selten benutzte Seiten gehen in die Datei und kommen beim nächsten
  Zugriff zurück – kein Segment braucht mehr Speicher am Stück; die
  Segment-Auslagerung wie OS/2 1.x gibt es nur noch auf `5.x`), `LONGNAMES=AUTO|VFAT|EA`, `DOSSTART=SESSION`, `BOUND=BOX` (gebundene Programme immer in der Box), `TASKS=` (Programme gleichzeitig, 16–96), `DOS=HIGH,UMB`, `RMSIZE=` und `EMS_FRAME_LOCATION=NONE` (für die DOS-Boxen, wie bei OS/2); `STACKS=`, `FCBS=`, `BREAK=`, `LASTDRIVE=`, `DOS=`, `SHELL=`,
  `COUNTRY=nnn` (Land wie MS-DOS: Datum, Uhrzeit, Tausendertrenner in CMD
  und FM, auch in der DOS-Box; je Sitzung mit `SET COUNTRY=nnn` änderbar),
  `CODEPAGE=850,437` (wie OS/2: vorbereitete Codepages, die erste gilt ab
  dem Start; `CHCP 437`/`CHCP 850` schaltet um – seit 6.6 je Sitzung wie
  OS/2, neue Sitzungen erben sie; Zeichensatz und Tasten folgen der
  Sitzung vorn, dazu Umsetzung langer Dateinamen und die Codepage der
  DOS-Box;
  vorhanden: 437, 850, 852, 857, 858, 860, 863, 865, 866, 737,
  Zeichensätze aus FreeDOS cpidos in `\DOS\SYSTEM\CPnnn.FNT`),
  `SET=` und die Menübefehle von MS-DOS 6 werden angenommen bzw.
  übergangen, Zeilen mit `;` sind Kommentare
- Nachladbare Dateisysteme: `IFS=` in `CONFIG.SYS`. Erstes Modul ist
  `ISO9660.IFS` für CD-ROMs an IDE (ATAPI) und am Adaptec; jedes CD-Laufwerk
  bekommt einen Buchstaben, ein CD-Wechsel wird bei jedem Zugriff erkannt.
  Joliet-CDs (Windows 95) zeigen lange Namen in Originalschreibung (auch
  Umlaute), ebenso CDs nach ISO 9660:1999 (Namen bis 207 Zeichen) und
  Unix-CDs mit Rock Ridge (Namen bis 255 Zeichen, UTF-8, auch tiefe
  Verzeichnisse); gibt es mehrere, gilt Joliet; ältere Programme bekommen 8.3-Ersatznamen wie Windows
  (`BRIEFA~1.TXT`), beide Namen gehen in Pfaden. `VOL` zeigt die
  Bezeichnung der CD. Audio-CDs (6.7) zeigen ihre Titel als `Spur01.WAV`
  … zum Kopieren und Abspielen (`docs/MULTIMEDIA.md`)
- HPFS-Partitionen (6.6, lesen und schreiben): `IFS=HPFS.IFS`
  hängt Partitionen vom Typ 07h mit HPFS (wie OS/2 1.2) als eigene
  Laufwerke ein – lange Namen in Originalschreibung, Verzeichnisse mit
  tausenden Einträgen (B-Baum), zerstückelte Dateien, `VOL`/`LABEL`,
  freier Platz, Anlegen, Kopieren, Löschen, MD/RD, Umbenennen, ATTRIB;
  ältere Programme und die DOS-Box bekommen 8.3-Ersatznamen
  (`EIN~1A39.DAT`), beide Namen gehen in Pfaden. Nachladbare Dateisysteme
  bekommen dafür eine Plattenschnittstelle (Partitionen anbieten, Blöcke
  schreiben, Schreibbefehle). `tools/mkhpfs.py` legt HPFS-Abbilder an,
  `tools/hpfsck.py` prüft sie. `CHKDSK X: [/F]` und `FORMAT X: /FS:HPFS`
  über `UHPFS.EXE` (Bitmaps, Dnode-Bäume, Fnodes, Bereiche; FORMAT setzt
  den Partitionstyp 07h, auch zurück nach FAT).
  **Start von HPFS** (6.6): eigener 8-KB-Bootblock mit Micro-FSD wie
  bei OS/2 (`boot/hpfsboot.asm`) lädt `ATDOS.SYS`, CONFIG.SYS und die
  Treiber; `HPFS.IFS` kommt dann von selbst. `SYS C:` und
  `FORMAT C: /FS:HPFS /S` machen eine HPFS-Partition startfähig,
  `build/atdos-hpfs.img` ist eine fertige Startplatte.
  **CONVERT FAT ↔ HPFS** (6.6): `CONVERT X: /FS:HPFS` wandelt FAT12/16/32
  an Ort und Stelle in HPFS (Daten bleiben liegen, lange Namen aus VFAT
  oder `EA DATA. SF` werden HPFS-Namen), `CONVERT X: /FS:FAT16` bzw. `/FS:FAT32` ein HPFS
  zurück (Kurznamen + VFAT-Namen; `/NOEA` gibt erweiterte Attribute
  auf); bis kurz vor Schluss bleibt das alte Dateisystem heil, das
  Startlaufwerk wird beim Neustart umgewandelt. **SETUP** lässt das
  Dateisystem aus einer Liste wählen wie Windows NT (beibehalten, FAT,
  FAT32, HPFS, ext2, ext3, in HPFS umwandeln; 17.12.2026). Einzelheiten in
  `docs/HPFS-NTFS.md`
- Linux-Partitionen lesen, exFAT lesen (6.6; schreiben nur mit
  `EXFAT_RW=1 ./build.sh` – Microsoft-Patente bis 2028, siehe
  `docs/EXFAT-BOOT.md`; exFAT ist nach der 2019 offengelegten
  Spezifikation selbst geschrieben):
  `IFS=EXT.IFS` hängt ext2, ext3 und ext4 ein (Extents,
  64 Bit, htree-Verzeichnisse, Löcher, Verweise); ext2 ohne Journal
  auch schreibend (12.12.2026: Bitmaps, indirekte Blöcke, htree-
  Verzeichnisse, Zeiten in UTC über `TZ`, `/RO`, `/UID:n /GID:n`;
  `docs/EXT-SCHREIBEN.md`), ext3 schreibend mit Journal (eine
  Transaktion je Auftrag, Datenmodus `ordered`, Linux spielt sie nach),
  ext4 nur lesend; symbolischen Links folgt es seit 6.8, auf ext2/ext3
  lassen sich harte und symbolische anlegen (FM, `DosSymLink`), DIR
  zeigt `<SYMLINK>` mit dem Ziel – ein offenes Journal
  nach einem Absturz unter Linux spielt das Modul beim Einhängen nach, `IFS=EXFAT.IFS` exFAT
  auf Platten und USB-Sticks (FAT-Ketten und zusammenhängende Dateien,
  Bitmap, Eintragssätze mit Prüfsumme und NameHash) – Namen in der
  Codepage der Sitzung, 8.3-Ersatznamen für ältere Programme und die
  DOS-Box, Kopien auf FAT/HPFS behalten den Unicode-Namen. CHKDSK prüft
  ext2/ext3 über `UEXT.EXE` (Inodes, Blocklisten, Verzeichnisse und
  htree, Erreichbarkeit, Verweiszähler, Bitmaps, seit 6.9 auch das
  Journal selbst, Löschzeiten und einzelne Inode-Felder; `/F` repariert,
  spielt ein offenes Journal nach, AUTOCHECK für unsauberes ext2) und
  exFAT über `UEXFAT.EXE` (Bootbereich, Eintragssätze, Ketten, Bitmap;
  `/F` repariert, nur mit `EXFAT_RW`). `FORMAT X: /FS:EXT2` bzw.
  `/FS:EXT3 [/Q] [/V:Name]` legt ext2/ext3 an wie mke2fs (ebenfalls
  `UEXT.EXE`; Blöcke 1 KB unter 512 MB, sonst 4 KB; ext3 mit Journal;
  Partitionstyp danach 83h; bis 128 GB), ohne /FS auf einer 83h-
  Partition EXT2; FDISK bietet „4. ext2“ an. Auf Diskette 1
  (seit 17.12.2026 abends, vorher 5; `FC.EXE` dafür auf 5) und in `\DOS\SYSTEM`; Einzelheiten in `docs/DATEISYSTEME.md`.
  Das Modul hieß bis 17.12.2026 `EXT2.IFS` (CHKDSK-Hilfe `UEXT2.EXE`),
  eine alte Zeile `IFS=EXT2.IFS` gilt weiter
- Start von ext2/ext3 (6.6, 17.12.2026): `SYS X:` bzw. `FORMAT X:
  /FS:EXT3 /S` schreibt den Startcode (`boot/extboot.asm`: Sektor 0/1
  der Partition, Micro-FSD im Inode 5, über `UEXT /BOOT`), der Kernel
  lädt `EXT.IFS` vor allen Treibern. ext4 (Extents) startet nicht.
  Start von exFAT ebenso (`boot/exfatboot.asm` im Startbereich, `SYS`
  über `UEXFAT /BOOT`), aber nur im Bau mit `EXFAT_RW` (ein
  Startlaufwerk muss beschreibbar sein). `docs/EXT-SCHREIBEN.md`,
  `docs/EXFAT-BOOT.md`
- **CONVERT FAT ↔ ext2/ext3** (6.6, 17.12.2026): `CONVERT X: /FS:EXT2`
  bzw. `/FS:EXT3` wandelt FAT12/16/32 an Ort und Stelle um (Daten
  bleiben liegen, Blockgröße = Cluster, höchstens 4 KB; lange Namen aus
  VFAT oder `EA DATA. SF` werden UTF-8-Namen, Zeiten UTC, Bezeichnung
  bleibt). Bis kurz vor Schluss bleibt FAT heil; reicht der Platz nicht,
  bleibt es FAT. Das Startlaufwerk wird beim Neustart umgewandelt und
  startet danach von ext. Hilfsprogramm `UEXTCV.EXE` (Diskette 5,
  `\DOS\SYSTEM`), schaltet `IFS=EXT.IFS` ein. Zurück mit `CONVERT X:
  /FS:FAT16` bzw. `/FS:FAT32` (Dateien bleiben liegen, wo Block und
  Cluster passen; Verweise/Gerätedateien nur mit `/NOEA`, sie
  entfallen). Zwischen HPFS und ext2/ext3 geht es nur in zwei Schritten
  über FAT32, bis 260 MB über FAT16 – CONVERT nennt dann beide Befehle
  (6.9, 29.12.2026). `docs/EXT-SCHREIBEN.md`
- USB-Sticks (6.6: `DEVICE=UHCI.SYS` allein; seit 21.12.2026 auf `main`
  `USBD.SYS`, dann Host-Treiber, dann `USBSTOR.SYS`) – eigener kleiner USB-Stapel für
  UHCI-Controller (Intel PIIX3/PIIX4, VIA; P3B-F), USB-Massenspeicher
  (Bulk-Only, SCSI) als Wechselplatte, Ein- und Ausstecken im Betrieb;
  ein Stick bekommt seinen Buchstaben erst, wenn er steckt (der erste
  freie hinter Platten und CD), `EJECT X:` meldet ihn ab und gibt den
  Buchstaben frei, ebenso das Abziehen (17.12.2026); FAT12/16/32 oder exFAT
  (`IFS=EXFAT.IFS`), seit 6.10 in Aufträgen bis 32 KB (Schreiben 4- bis
  7-mal so schnell, `docs/OPTIMIERUNG.md`). Seit 6.7 (21.12.2026) aufgeteilt wie bei OS/2:
  `USBD.SYS` (USB-Kern, Hubs), Host-Treiber `UHCI.SYS`, `OHCI.SYS`,
  `EHCI.SYS` (USB 2.0, langsame Geräte an den Begleiter, seit 6.9 auch
  hinter USB-2.0-Hubs; ungeprüft) und seit 6.10 `XHCI.SYS` (USB 3, auch in
  VMware und Proxmox; geprüft in QEMU, 31.12.2026), Klassentreiber
  `USBSTOR.SYS` (Sticks), `USBHID.SYS` (USB-Tastatur und -Maus),
  `USBSER.SYS` (USB-seriell-Adapter mit FTDI-Chip als COM5 aufwärts,
  23.12.2026) und `USBPRINT.SYS` (USB-Drucker mit PCL oder PostScript als
  LPT1–3, 6.9, 28.12.2026);
  Einzelheiten in `docs/USB.md` und `docs/TREIBER.md`
- PC-Cards (17.12.2026, in 86Box geprüft seit 29.12.2026 mit Cirrus PD6722,
  PD6729 am PCI und Vadem VG-469): `BASEDEV=PCMCIA.SYS` vor
  `IDE.SYS`/`NE2000.SYS` richtet an Intel-82365SL-kompatiblen Sockeln
  ATA-Karten als IDE-Kanal (170h bzw. 1F0h) und NE2000-kompatible
  Netzkarten an 300h ein, seit 6.9 auch 3Com 3C589 (`3C509.SYS`) und die
  SCSI-Karte Adaptec APA-1460 (`AIC6360.SYS`); SETUP und `SETUP /HW`
  tragen ihn seit 6.9 selbst ein. `NE2000.SYS /P:300`
  nimmt dafür auch Karten ohne PROM-Kennung „WW“. Einzelheiten und
  Grenzen in `docs/TREIBER.md` „PCMCIA“
- Unicode-Dateinamen verlustfrei (Stufe 1): Namen mit Zeichen außerhalb
  von CP437 (Japanisch, Kyrillisch, Griechisch …) sehen Programme mit `_`
  an diesen Stellen, Kopieren (COPY, XCOPY, FM), Verschieben und der
  Weg von einer Joliet-CD auf FAT behalten aber das Original – der Kernel
  merkt es sich je Task, wenn ein Programm den Namen liest, und schreibt
  es beim Anlegen unter genau diesem Namen. Auf EA-Laufwerken stehen
  solche Namen als UTF-16 in `EA DATA. SF`; `CONVERT /LFN` überträgt sie
  in beide Richtungen ohne Verlust. Alle Zeichen von CP437 (auch α, ░,
  ∞) werden jetzt richtig nach Unicode umgesetzt (vorher nur Latin-1)
- Lange Namen, Stufe 1: VFAT-Namen (Windows 95) werden gelesen – in
  Verzeichnislisten, als Pfadteil (`CD "Eigene Dateien"`, Anführungszeichen
  halten Namen mit Leerzeichen zusammen) und beim Löschen/Umbenennen mit
  aufgeräumt; Pfade bis 260 Zeichen. Wie bei OS/2 1.2 sehen nur Programme
  mit dem Merker „kann lange Namen“ (`FX_FLAG_LONGNAMES`, bisher COMMAND)
  lange Namen, alle anderen 8.3-Kurznamen (`EIGENE~1`).
- Lange Namen in der Oberfläche (6.8): „Öffnen“ und „Speichern unter“
  zeigen sie auch für Win16-Programme; das Programm bekommt den 8.3-Namen,
  neue Dateien behalten den eingetippten langen Namen. Programme mit
  eigenen Dialogen (Word) bleiben bei 8.3 (`docs/GUI-WIN16.md` „Lange
  Dateinamen in den Dateidialogen“)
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
- Lange Namen beim Speichern über eine Zwischendatei (Win16-Office, DOS-
  Programme) bleiben erhalten – Tunneling wie Windows 95/NT (VFAT und EA)
- `AIC7XXX.SYS`: Adaptec AHA-2940 / 2940 Ultra (UW) / 2944UW (PCI,
  AIC-7870/7880) – Platten, Wechselplatten, CD, mit PCI-Interrupt
  (`/NOIRQ` = Abfragebetrieb); Wide-Karten (2940W/UW, 2944UW) mit
  IDs 0–15 und 16 Bit je Gerät (WDTR), `/NOWIDE` bleibt schmal. Die
  Geräte dürfen sich während eines Befehls vom Bus trennen (IDENTIFY mit
  Trennerlaubnis, Wiederauswahl per Interrupt): eine CD, die gerade sucht,
  hält die Platte am selben Adaptec nicht mehr auf – jedes Gerät hat
  seine eigene Sperre im Kernel. `/NODISC` schaltet das ab
  Seit 6.7 auch Ultra2 (AIC-7890/7896: AHA-2940U2W, 2930U2, 3950U2) und
  mehrere Karten bzw. Kanäle: je Karte oder Kanal eine Zeile
  `BASEDEV=AIC7XXX.SYS`, jede nimmt den nächsten freien. Seit 6.8 auch am
  EISA-Bus: AHA-2740/2742, 2740W, 2744W (AIC-7770), an der 274xT Kanal A;
  `/I:11` legt den IRQ fest, wenn die EISA-Einrichtung keinen nennt
- `AM53C974.SYS` (6.7): AMD 53C974, Tekram DC-390 (PCI) – Platten,
  Wechselplatten, CD, CD-Audio, DMA und PCI-Interrupt; `/NOIRQ`, `/ID:n`.
  SETUP schaltet ihn frei, wenn die Karte da ist
- `BUSLOGIC.SYS` (6.8): BusLogic BT-946/948/956/958 (PCI) im 32-Bit-
  Betrieb, Wide-Geräte (IDs 0–15), PCI-Interrupt; `/NOIRQ`, `/P:330` für
  BT-445 (VL-Bus) und BT-74x (EISA). SETUP schaltet ihn frei
- `QLOGIC.SYS` (6.8): QLogic ISP1020/1040/1080/1240/1280/10160/12160
  (PCI), Wide-Geräte und zweiter Kanal; braucht das eingeschaltete BIOS der
  Karte (lädt deren Firmware); `/NOIRQ`, `/ID:n`. SETUP schaltet ihn frei
- `AHA1740.SYS` (6.8): Adaptec AHA-1740/1740A/1742A/1744 (EISA) im
  erweiterten Modus, 32-Bit-Busmaster; `/I:9`–`/I:15` nennt den IRQ, wenn
  die EISA-Einrichtung keinen kennt, `/NOIRQ`, `/ID:n`. SETUP schaltet ihn
  frei. Im Standardmodus ist die Karte eine AHA-1542 (`AHA154X.SYS`)
- `WD33C93.SYS` (6.8, Diskette 4): Maynard 16-Bit-SCSI mit WD33C93 (ISA,
  Port 360h/370h) – Platten, Wechselplatten, CD; ohne DMA und Interrupt,
  daher eher langsam; `/P:370`, `/ID:n`
- `AIC6360.SYS` (6.7): Adaptec AIC-6360 am ISA-Bus – AHA-1510/1520/1522,
  AVA-1502/1505, Iomega ZIP Zoom, auf 340h oder 140h – ohne DMA, mit
  Interrupt; `/P:`, `/I:9-12`, `/ID:n`, `/NOIRQ`. 286-tauglicher Code
- `AHCI.SYS`: SATA-Platten und -CD/DVD am AHCI-Controller (Intel ab
  ICH6, QEMU `-M q35` bzw. `-device ahci`, Proxmox/VirtualBox/VMware mit
  SATA) – LBA48, Wechselplatten, EJECT, DMA über den Controller, PCI-
  Interrupt (`/NOIRQ` = Abfragebetrieb), jeder Port mit eigener Sperre
  (zwei Platten arbeiten gleichzeitig). Start von einer SATA-Platte geht
  über das BIOS (SeaBIOS kann es); entladbar mit `DEVLOAD /U AHCI`
- VirtIO (6.3, QEMU/Proxmox mit i440fx; Legacy-Schnittstelle der
  Spezifikation 1.0, `drivers/virtio.h`): `VIOBLK.SYS` für virtio-blk-
  Platten (je Platte eigene Sperre, Lesen bis 16 Sektoren am Stück, FLUSH,
  schreibgeschützte Platten, PCI-Interrupt oder `/NOIRQ`; Start von der
  VirtIO-Platte über das INT 13h von SeaBIOS) und `VIONET.SYS` für
  virtio-net (16 Empfangs-, 8 Sendepuffer, MAC und Verbindung aus der
  Gerätekonfiguration). `VIOSCSI.SYS` (6.6) für virtio-scsi, die
  Vorgabe neuer Proxmox-VMs („VirtIO SCSI“ und „VirtIO SCSI single“):
  Platten, Wechselplatten und CD-ROMs, Suche über Ziele und LUNs, je
  Controller eine Sperre, Start und Installation über SETUP.
  Die übrigen SCSI-Controller von QEMU, Proxmox und VMware (6.10):
  `PVSCSI.SYS` (VMware Paravirtual), `MPTSCSI.SYS` (LSI Logic Parallel und
  SAS), `MEGASAS.SYS` (MegaRAID SAS); je bis zu vier Controller, `/NOIRQ`,
  SETUP erkennt sie (`docs/TREIBER.md`, geprüft in QEMU).
  `NVME.SYS` (6.10) für NVMe-SSDs und die NVMe-Platte der VMs: bis zu vier
  Controller, `/NOIRQ`, Setup und Start über das BIOS (ebenda, geprüft in QEMU).
  `VIOSER.SYS` (6.6) für virtio-serial mit den benannten Ports, darauf
  der Gastagent `QEMUGA.EXE` (`RUN=` in CONFIG.SYS) für Proxmox/QEMU:
  IP-Adressen in der Übersicht, Herunterfahren und Neustart über die
  Oberfläche, `guest-ping`, `-info`, `-get-osinfo`, `-get-host-name`,
  `-network-get-interfaces`, `-fsfreeze-*`; seit 6.10 auch `-set-time`
  (Proxmox: `sync-time-on-resume`), `-get-time`, `-get-timezone`,
  `-get-fsinfo` (Laufwerke und Belegung), `-get-vcpus`, `-get-users`,
  `-fsfreeze-freeze` schreibt vor einer Sicherung den Cache auf die
  Platten, und SETUP trägt Treiber und Agent selbst ein (`docs/TREIBER.md`
  „Gastagent in der 6.10“). Programme sprechen den Treiber über DosDevIOCtl an.
  `VIORNG.SYS` (6.6) für virtio-rng: 64 Byte Zufall des Wirts beim Start
  und nach dem Aufwachen in den Entropie-Pool (DosRandom, TLS/SSH).
  `VIOBAL.SYS` (6.6) für virtio-balloon: gibt dem Wirt Speicher ab und
  holt ihn zurück (der Platten-Cache gibt dafür ab, eine Reserve von
  max(2 MB, RAM/16) bleibt), meldet frei/gesamt/verfügbar/Cache für die
  Anzeige in Proxmox; QEMUGA fragt ihn jede Sekunde. Seit 6.6 nehmen
  alle sechs Treiber auch reine VirtIO-1.0-Geräte ohne Legacy-Teil (q35
  mit PCIe-Ports, `disable-legacy=on`) über die Register im Speicher-BAR;
  PCI-Geräte teilen sich dabei IRQs (bis drei Treiber je IRQ). Alle
  entladbar mit `DEVLOAD /U`
- Netzwerk (6.2, erste Stufe; Entwurf `docs/NETZWERK.md`):
  `RTL8139.SYS` für Realtek RTL8139/8139C/8139C+ (PCI; QEMU
  `-device rtl8139`, 86Box, Proxmox) mit IRQ und Busmaster,
  `NE2000.SYS` für NE1000/NE2000 und Nachbauten (ISA, RTL8019AS, PCI-
  Klone wie RTL8029; sucht 300h, 280h, 320h, 340h, 360h, 240h und den
  IRQ selbst, `/P:300 /I:3` legt fest, `/NOIRQ` = Abfragebetrieb),
  `WD8003.SYS` für Western Digital/SMC WD8003E/EB/W und WD8013EBT/EP/W
  (ISA, 8 und 16 Bit, Puffer im oberen Speicher, `/M:D000` legt ihn
  fest, wo die Karte ihn nicht selbst meldet) und `3C503.SYS` für die
  3Com EtherLink II (ISA, IRQ 2/3/4/5 per Software, `/AUI`) und
  `3C509.SYS` für die 3Com EtherLink III (3C509/3C509B, ISA,
  seit 6.9 auch PC Card 3C589, sucht über die ID-Sequenz der Karte, auch neben ISA-PnP) – alle drei
  286-tauglich – und `PCNETISA.SYS` für AMD PCnet-ISA/ISA+/ISA II
  (Am79C960/961/961A, Busmaster über einen DMA-Kanal, `/P:` `/I:` `/D:`)
  sowie PCnet-32 (VLB) und `E100.SYS` für Intel PRO/100 (8255x: 82557/
  82558/82559/82559ER/82550/82551 und die 82562 der ICH-Chipsätze, PCI,
  sucht selbst) und `TULIP.SYS` für DEC 21040/21041/21140/21143 (PCI,
  auch die ältere Netzwerkkarte von Hyper-V/Virtual PC und QEMU
  `tulip`) und `RHINE.SYS` für VIA Rhine I/II/III (VT86C100A, VT6102 –
  auch in den Südbrücken VT8233/8235/8237 –, VT6105/VT6105M, PCI) und
  `EPIC.SYS` für SMC EtherPower II (EPIC/100 83C170/83C175, PCI) und
  `DP83815.SYS` für National DP83815/DP83816 (Netgear FA311/FA312, PCI),
  alle auf Setup-Diskette 4 (6.6),
  `PCNET.SYS` für AMD PCnet-PCI (Am79C970/970A/971/972/973/975 – die
  Karte von VMware, VirtualBox, QEMU `-device pcnet` und 86Box) und
  `E1000.SYS` für Intel PRO/1000 (8254x, z. B. 82540EM/82545EM – QEMU/
  Proxmox `e1000`, VirtualBox, VMware; seit 6.7 auch 82574L = `e1000e`,
  PCI Express; Register über den Speicher-BAR), seit 6.10 `VMXNET3.SYS` für
  die VMXNET3 von VMware (Fusion, Workstation, ESXi, auch QEMU und Proxmox),
  alle drei mit IRQ und Busmaster, `/NOIRQ`, `/PROMISC`, entladbar; darüber
  `TCPIP.SYS` mit ARP, IPv4, ICMP und DHCP-Client –
  `DEVICE=TCPIP.SYS [/IP:a.b.c.d/n /GW:x /DNS:x[,y]] [/HOST:name]`
  (ohne /IP holt er die Adresse per DHCP; /DNS gilt auch dann). `IPCONFIG [/ALL] [/RELEASE]
  [/RENEW]` und `PING [-t] [-n n] [-l Größe] [-w ms] [-i TTL] Ziel` wie
  bei Windows; AT-DOS antwortet selbst auf ARP und PING. Beide lassen
  sich mit DEVLOAD laden und (erst TCPIP, dann die Karte) entladen.
  Stufe 2a: Sockets für Programme (Handles wie Dateien – DosRead/
  DosWrite/DosClose gehen, am Programmende schließt der Kernel sie), UDP,
  DNS-Auflöser mit Cache und Suffix aus DHCP (`NSLOOKUP Name`, `PING
  Name`), `NC -u Rechner Port [Text]` / `NC -u -l Port` zum Testen.
  Firewall ab Werk an (`DEVICE=TCPIP.SYS /NOFW` schaltet sie ab):
  eingehend nur Antworten auf eigene Anfragen, PING nur aus dem eigenen
  Netz, geschlossene Ports schweigen. Stufe 2b: TCP (Verbinden,
  Lauschen/Annehmen, Slow Start, schnelles Wiederholen, Nagle,
  verzögertes ACK, RTO nach Jacobson) – `NC Rechner Port [Text]`,
  `NC -l Port`, `NC r p < DATEI` / `> DATEI`. Firewall-Regeln je
  Programm: `FIREWALL ALLOW NC.EXE TCP 5556 FROM LOCAL` (Protokoll TCP/
  UDP/ICMP/ANY, Ports von-bis, Herkunft Netz/n, LOCAL oder ANY; Lauschen
  allein öffnet nichts), seit 6.6 wie iptables auch `DENY` (erste
  passende Regel gilt), ausgehend `ALLOW|DENY OUT … [TO Netz]` mit
  `POLICY OUT ALLOW|DENY` und `FIREWALL SAVE` (laufende Regeln in die
  Datei); `FIREWALL` zeigt Zustand, Zähler und Regeln,
  `FIREWALL ON|OFF`, `LOG ON|OFF`, `DELETE n`, `CLEAR`; Regeln stehen in
  `\DOS\SYSTEM\FIREWALL.INI` (AUTOEXEC.CMD lädt sie mit `FIREWALL /LOAD
  /Q`; REGSRV spiegelt sie in die Registry, `Services\ATFW\Parameters`;
  auf Domänenrechnern gehen Regeln und Einstellungen der
  Gruppenrichtlinie vor, siehe GPUPDATE), Abgewiesenes gedrosselt im DMESG. `NETSTAT [-a]` zeigt
  Verbindungen und offene Ports mit Programm, `IPCONFIG /WAIT[:s]` wartet
  in Stapeldateien auf die DHCP-Adresse (IPv4). Härtung: Anfangsfolgenummern
  und Absenderports zufällig (Zufall aus Takt und Netzverkehr), höchstens
  4 halboffene Verbindungen (gegen SYN-Fluten), RST nur mit genau
  passender Folgenummer (sonst ACK zur Prüfung, RFC 5961), keine IP-
  Optionen, Absender 0/127/Multicast/eigene Adresse verworfen, kein
  Echo auf Rundruf; DHCP- und DNS-Antworten nur auf eigene Anfrage
  (Kennung und Port zufällig), bei SYN-Fluten wird ein zufälliger
  halboffener Eintrag geopfert. Geprüft mit dem Störsender
  `tools/netfuzz.py` (über 30.000 verstümmelte Rahmen in QEMU). `SELECT` wartet auf bis zu 8 Handles zugleich –
  `NC -l -k Port` nimmt damit bis zu 7 Verbindungen gleichzeitig an
  (Eingegangenes mit Absender, getippte Zeilen an alle). Geprüft in QEMU und 86Box
  (386DX/40 mit NE2000, P3B-F mit RTL8139). IPv6 (neben IPv4, ab Werk
  an, `DEVICE=TCPIP.SYS /NOIPV6` schaltet ab): link-lokale Adresse aus
  der MAC (EUI-64) mit Prüfung auf Doppelte (DAD), Router-Anfrage und
  -Werbung, globale Adresse per SLAAC, Standard-Router und DNS-Server
  aus der Werbung (RDNSS), Neighbor Discovery, PING beantworten und
  senden, UDP, TCP und DNS (AAAA) über IPv6; Programme sehen dieselben
  Sockets – ein `AF_INET6`-Socket nimmt auch IPv4 (`::ffff:a.b.c.d`).
  IPCONFIG zeigt die IPv6-Adressen, PING/NC/NSLOOKUP nehmen IPv6-
  Adressen und Namen (`-4`/`-6` wählt die Familie), FIREWALL-Regeln
  nehmen IPv6-Netze (`FROM fd00::/8`, `LOCAL` = link-lokal oder eigenes
  Präfix). Seit 6.6 auch Pfad-MTU (ICMP „zerlegen nötig“/Packet Too
  Big senken die Segmentgröße von TCP), Zusammensetzen von Fragmenten
  (IPv4 und IPv6, bis 8 KB), MLDv2 (für Switches mit MLD-Snooping) und
  DHCPv6 zustandslos (DNS-Server und Suffix, wenn der Router keinen
  RDNSS nennt). Noch nicht: Datenschutzadressen, DHCPv6-Adressen
- `WGET` holt Dateien über HTTP/1.1 (Bedienung wie GNU wget): `-O Datei`
  (`-O -` = Standardausgabe), `-P Verzeichnis`, `-c` setzt eine
  abgebrochene Datei fort (Range), `-q`, `-S` (Kopfzeilen), `-T s`,
  `-4`/`-6`; Content-Length oder chunked, bis zu 5 Weiterleitungen,
  Fortschritt mit KB/s, Dateiname aus der URL (auch lang, `%20` wird
  Leerzeichen); vorhandene Dateien nur mit `-O`/`-c`. ERRORLEVEL wie
  GNU wget (3 Datei, 4 Netz, 5 TLS, 8 Fehlerantwort). https:// (6.3)
  über den eigenen TLS-1.2-Client `apps/tls.c` (ECDHE mit X25519,
  AES-128-GCM, Extended Master Secret, SNI; Zertifikate mit RSA oder
  ECDSA P-256/P-384), der den Server prüft wie GNU wget: Signatur des
  Schlüsselaustauschs (RSA PKCS#1 v1.5 und PSS, ECDSA), Kette bis zu einer
  Wurzel aus `\DOS\SYSTEM\CACERT.PEM` (Liste von Mozilla über curl,
  MPL-2.0, `certs/`), Name (subjectAltName, sonst CN, auch `*.`) und
  Gültigkeit; `--ca-certificate=Datei` nimmt eine andere Liste,
  `--no-check-certificate` lässt die Prüfung weg. Weiterleitungsziele bis
  511 Zeichen (SourceForge leitet auf lange Spiegel-URLs um)
- Auslagerung: behoben, dass auf IDE-Platten von jeder ausgelagerten Seite
  nur der erste Sektor in der Datei ankam; dazu eine Verklemmung und zwei
  Wettläufe beim Auslagern unter Last
- Auslagerung: Win16-Codesegmente werden wie Daten ausgelagert und
  verschoben, auch vom laufenden Programm; beim Zurückholen darf das
  Programm eigene Segmente abgeben, die es gerade nicht benutzt (das
  Office-4.2c-Setup lief mit 4 MB sonst in einen Abbruch der Oberfläche)
- Auslagerung: braucht ein Programm ausgelagerten Code oder Daten zurück und
  hält ein anderes gerade den Speicher mitten in einer Plattenoperation,
  wartet der Kernel, statt das Programm abzubrechen; der Platten-Cache
  behält eine Untergrenze (Office 4.2c installiert jetzt mit 4 MB)
- Auslagerung: ein Programm darf auch bei neuen Anforderungen und beim
  Zurückholen aus dem Kernel eigene Segmente abgeben, solange ein Viertel
  der Auslagerungsdatei frei bleibt – Word 6 und Excel 5 aus Office 4.2c
  laufen damit auf 4 MB (Excel mit `SWAPPATH=C:\SWAP 16384`)
- Auslagerung seitenweise auch für Programme (Programmbereich 1–2 GB,
  Seiten erst beim ersten Zugriff, kalte Seiten in `SWAPPER.DAT`); die
  Segment-Auslagerung bleibt nur auf `5.x` – Word 6 und Excel 5 auf 4 MB
- Auslagerung auf Vorrat (6.7): im Leerlauf schreibt der Kernel kalte,
  geänderte Seiten schon in die Auslagerungsdatei; wird der Speicher knapp,
  sind sie ohne Warten frei (`docs/SPEICHER.md`)
- `SWAPPINESS=0–100` in der CONFIG.SYS (6.9, wie `vm.swappiness` von Linux,
  Wunsch des Nutzers): so viel Prozent seiner Höchstgröße steht dem
  Platten-Cache bei knappem Speicher zu; bis dahin werden kalte Seiten
  von Programmen und DOS-Boxen vor ihm ausgelagert. Vorgabe 0: der Cache
  gibt zuerst ab, wie bisher. Im Betrieb über PROCFS:
  `ECHO 30 > P:\SYS\VM\SWAPPINESS`. Braucht die Auslagerungsdatei
  (`docs/SPEICHER.md` „SWAPPINESS“)
- DOS-Boxen bei vollem Speicher (6.6.1): der Kernel lagert dafür auch
  Programme aus, statt den Start abzulehnen oder die Box abzubrechen; dabei
  behoben: nach einem gescheiterten Box-Start konnten andere Programme
  Daten verlieren
- Bis zu 256 Fenster und Steuerelemente für alle Programme zusammen (6.7/5.7,
  vorher 96): die Tabelle wächst bei Bedarf (`docs/SPEICHER.md`)
- Programmstart bei vollem Speicher (6.7/5.7): der Kernel schafft auch für
  seine eigenen Tabellen Platz; reicht es trotzdem nicht, meldet die
  Oberfläche das, statt dass ein Programm still verschwindet
- Win16: Laden bei Bedarf wie Windows (LOADONCALL) – Codesegmente ohne
  PRELOAD liest die Oberfläche erst beim ersten Aufruf (Segment „nicht
  vorhanden“, der Kernel meldet den Zugriff über FAPI_SEGCTL `SEG_NPHND`);
  Excel 5 mit 4 MB in 12 statt 18 s bis zur Mappe. `SET GUILAZY=0` lädt
  wieder alles beim Start
  Lässt sich ein Segment nicht lesen (CD entfernt), fragt die Oberfläche
  Wiederholen/Abbrechen; Abbrechen beendet nur das Programm (31.12.2026)
- Win16: Code verwerfen wie Windows (DISCARDABLE) – bei Speichermangel gibt
  der Kernel kalte Codesegmente ganz frei statt sie auszulagern, der
  nächste Aufruf lädt sie neu aus der EXE (FAPI_SEGCTL `SEG_DISCARD`)
- NE-Lader: DLL-Segmente liegen nach dem Laden im Programmbereich (Seiten
  einzeln, auslagerbar) statt am Stück
- Win16 nach dem Umfang von Wine (Ordinalzahlen aus den 16-Bit-Specs von
  Wine 2002): Selektorfunktionen (AllocSelector, SetSelectorBase/Limit,
  PrestoChangoSelector, AllocCStoDSAlias …), große Blöcke über 64 KB
  (GlobalAlloc mit `__AHINCR`-Kacheln), Metadateien aufzeichnen und
  abspielen, Pfade, Bögen/Kreisausschnitte/abgerundete Rechtecke,
  Bézierkurven, FloodFill, echtes SaveDC/RestoreDC, Kommunikation über
  OpenComm/ReadComm/WriteComm, Zeichenhilfen aus Windows 95 (DrawEdge,
  DrawFrameControl, DrawState), Systemzeitgeber, Profile-Abschnitte;
  Testprogramm `\DEMO\W16TEST.EXE` (schreibt W16TEST.TXT)
- Win16-Testreihe (`docs/WIN16-TEST.md`): `tools/w16cov.py` misst die
  Abdeckung gegen das Windows-3.1-SDK (1.262 von 1.375 Exporten) und
  prüft Importe echter Programme; die Vergleichstests R_KRNL/R_USER
  sowie R_MSG (Nachrichtenfolgen um Fokus, Capture, Kombinationsfeld)
  R_CTL (Standardsteuerelemente) und R_DLG (Dialog-Manager)
  (`build/w16ref.img`, `RUNALL /X`) laufen unter Windows 3.1 und AT-DOS,
  `tools/w16cmp.py` vergleicht mit den Sollwerten in `tests/win16/soll/`
- Win16, Rest zu Windows 3.1 (6.8, 27.12.2026, Messreihe R_GAP):
  Schriftdaten (GetGlyphOutline, GetOutlineTextMetrics, GetKerningPairs,
  GetFontData, ABC-Breiten), Menüs mit MF_OWNERDRAW, Bitmaps, Spalten und
  eigenen Häkchen, DTR/RTS/Break der seriellen Anschlüsse, WNet* über NET
  USE, ClipCursor/SetCursorPos, LockInput, LockWindowUpdate; Dateien aus
  dem Datei-Manager auf Programme ziehen (`docs/WIN16-TEST.md` „Lücken bis
  zur 6.8“, `docs/GUI-NATIV.md` „Dateien auf Programme ziehen“)
- Win16: Werkzeuge des Windows-3.1-SDK laufen (Spy, DDESpy, HeapWalk,
  Stress, ZoomIn, Dialog-/Bild-/Schrift-/Hotspot-Editor, DBWin) –
  Steuerelemente holen ihre Farben per WM_CTLCOLOR, Fenster mit
  CW_USEDEFAULT bekommen Lage und Größe wie unter Windows 3.1, Importe
  gehen nach Modulname; aus den SDK-Beispielen: Dialoge ohne Besitzer an
  der Lage der Vorlage, PC_EXPLICIT-Paletten, „\a“/MF_HELP rechtsbündig
  in der Menüleiste, Listen-Bildlaufleiste nur bei Bedarf, Zeiger und
  WM_MOUSEMOVE, wenn ein Fenster unter der Maus erscheint; Hauptfenster
  immer mit Titel, Kind-Titelleisten inaktiv, maximiertes MDI-Kind mit
  „Rahmen - [Kind]“, Systemfeld und Wiederherstellen-Knopf in der
  Menüleiste des Rahmens, SetWindowsHook(WH_MSGFILTER) liefert die Kennung;
  aus den DDK-Prüfprogrammen (DTA, PRNTTEST): Rasteroperationen mit 16
  Farben auf den Ebenenbits wie Windows, GetBitmapBits/SetBitmapBits
  mit vier Ebenen, EnumObjects (Bildschirm und Drucker), Alt+Buchstabe
  in Kind-Dialogen öffnet das Menü des Hauptfensters, Druck in eine
  Datei legt sie erst mit der ersten Ausgabe an
- Win16-Module nach Wine: WINSOCK (Windows Sockets 1.1 über die Sockets
  des Kernels, blockierende Aufrufe ohne stehende Oberfläche,
  WSAAsyncSelect), DDEML (auf echten DDE-Nachrichten – spricht auch mit
  dem eingebauten Programm-Manager), TOOLHELP (Halden, Module, Tasks,
  Speicher lesen, Meldungen über NotifyRegister – das Setup von Access 2.0
  wartet so auf seine Hilfsprogramme), SOUND (Notenschlange über den PC-Lautsprecher),
  KEYBOARD/DISPLAY/MOUSE-Abfragen, MMSYSTEM-Rest (Joystick, AUX,
  PlaySound, DriverCallback, mmTask), Registry-Aufrufe von Windows 95
  (RegQueryValueEx & Co.), MapSL/MapLS, __0040H mit laufendem Takt
- Win16: Lernprogramme von Microsoft (CBT), etwa die Kurzübersicht von Excel 5: Haken
  systemweit, WH_JOURNALPLAYBACK, WH_JOURNALRECORD (6.8), InSendMessage/ReplyMessage (`docs/GUI-WIN16.md`)
- Win16: Access 2.0 (Setup, NWIND.MDB öffnen, Tabellen, Formulare) – Haken WH_CBT/
  WH_CALLWNDPROC (MFC 2.x), WM_SETREDRAW, GlobalAlloc in 32-Byte-Schritten;
  Aufklapplisten in Formularen (WM_NCHITTEST/HTTRANSPARENT, Mausfang für schon
  wartende Klicks, GetKeyState nach abgeholten Nachrichten, SWP_NOACTIVATE;
  SWP_NOREDRAW beim Zeigen/Verstecken macht nichts ungültig, Klick
  aktiviert erst nach WM_MOUSEACTIVATE, MA_NOACTIVATE wird beachtet;
  CS_SAVEBITS stellt das Bild unter Popups zurück, Nachrichten an
  zerstörte Fenster entfallen, neue Bitmap gleicher Größe behält wie in
  Windows den alten Inhalt (vier zuletzt gelöschte gemerkt, dazu zwei große in Streifen für High/True Color), auch Klicks in
  die Bildlaufleiste aktivieren erst nach WM_MOUSEACTIVATE)
- Win16: Drucken – eingebauter Drucker „AT-DOS Laserdrucker“ (Treiber ATPCL):
  Druckerkontext als einfarbige Seitenbitmap (A4/Letter, 75/150/300 dpi, hoch/quer),
  Ausgabe als PCL-Raster (HP LaserJet) an LPTn (auch Netzdrucker per NET USE) oder
  in eine Datei; CreateDC/CreateIC, Escape (STARTDOC, NEWFRAME, NEXTBAND …),
  StartDoc/StartPage/EndPage/EndDoc/AbortDoc/SetAbortProc/ResetDC, PrintDlg mit
  den Dialogen „Drucken“ und „Druckereinrichtung“, ExtDeviceMode/
  DeviceCapabilities im eingebauten Modul ATPCL; Graustufen (6.6): farbige
  Flächen und Bilder werden wie bei den Druckertreibern von Windows
  gerastert (8×8 geordnet), StretchDIBits direkt aus den DIB-Farben;
  zweiter Drucker „AT-DOS Farbdrucker“ (6.6): PCL 5c (HP Color LaserJet/
  DeskJet) in drei Ebenen Cyan/Magenta/Gelb, gerastert, Wahl über den
  Gerätenamen und die Druckereinrichtung; Druckerwahl je Auftrag in der
  Druckereinrichtung, Anschluss je Drucker; dritter Drucker „AT-DOS
  PostScript-Drucker“ (6.6): PostScript Level 2 (DSC 3.0) als Rasterbild,
  einfarbig oder farbig (`Color=1`, dmColor), PASSTHROUGH/
  POSTSCRIPT_PASSTHROUGH/EPSPRINTING wie PSCRIPT.DRV; Spooler (6.6):
  Aufträge an LPTn/COMn gehen in eine Spooldatei und über PRINT an den
  Drucker, das Programm ist sofort wieder frei (abschaltbar in der
  Systemsteuerung, `[windows] Spooler=no`); seit 17.12.2026 (6.7)
  Druck-DDI 1.0: die Druckersprachen stecken in Druckmodulen `*.PDR` in
  `\DOS\SYSTEM` (`PCL.PDR` Laser- und Farbdrucker, `PS.PDR` PostScript,
  NE-DLLs über DosLoadModule, `include/pdi.h`), die Druckerliste kommt
  aus den Modulen; ein neuer Drucker braucht nur ein Modul (`docs/DDI.md`);
  seit 26.12.2026 (6.8) Nadeldrucker mit 9 und 24 Nadeln für Epson (ESC/P)
  und IBM Proprinter (`DOTMATRX.PDR`): 180/90 dpi bzw. 216/144/72 dpi,
  Endlospapier 12 Zoll, Querformat, Kopien, bei Epson farbig mit
  Farbband (`Color=1`), `docs/GUI-WIN16.md` „Nadeldrucker“
- Win16: WinG 1.0 als eingebautes Modul WING (WinGCreateDC/-Bitmap/-BitBlt/
  -StretchBlt, Farbtabellen, Halbtonpalette in der Anordnung von WinG) auf
  DIB-Abschnitten, auch über 64 KB; dazu INT 31h (DPMI-Selektoren) für
  Win16-Programme und 32-Bit-Codesegmente. Die Beispiele des WinG-SDK CUBE,
  DOGGIE, HALFTONE, TIMEWING und PALANIM laufen
- GUI mit True Color (32 Bit je Punkt über VESA, wählbar in der
  Systemsteuerung „Anzeige“) neben 16 Farben, 256 Farben und High Color
- Gemusterte Flächen und Farbverläufe (Excel, PowerPoint) füllt seit 6.8
  die Grafikkarte selbst, mit jedem Treiber, der Bereiche kopieren kann
  (`docs/OPTIMIERUNG.md` B28)
- Matrox Millennium, Mystique und Millennium II (6.6): `DEVICE=MGA.SYS`
  gibt der GUI die 2D-Einheit der Karte – Rechtecke füllen und Bereiche
  auf dem Bildschirm kopieren (Fenster verschieben, Rollen) in 256
  Farben, High und True Color; den Modus stellt weiter das VESA-BIOS
  ein; dazu der Mauszeiger in Hardware (TVP3026 bzw. DAC der Mystique),
  beim Sitzungswechsel aus- und eingeschaltet; `/R:75` stellt die
  Bildwiederholrate über die PLL der Karte ein (50–160 Hz, statt der
  60 Hz des BIOS); in 6.7 zeichnet die Karte auch Text und Bitmaps
  selbst, ohne Kopie des Bildes im Speicher (`SET GUIKARTE=0`: wie
  bisher); eigener Modus 1152×864 in 8, 15, 16 und 32 Bit, den
  das BIOS der Karten nicht kennt (Zeitgebung und Takt stellt der
  Treiber, 75 Hz). Einzelheiten in `docs/TREIBER.md`. In 6.9 zeichnet
  das Modul `MGA.GDR` in Ring 3 ohne Kernelaufruf (`SET GUIRING3=0`:
  wie bisher der Treiber, `docs/DDI.md` „Zweiteilige Grafiktreiber“);
  ebenso `W32.GDR`, `CL.GDR`, `S3V.GDR` und `M64.GDR` zu den vier
  folgenden Treibern. Schräge Linien zeichnet seit 6.9 die Karte selbst
  (Matrox, S3 ViRGE, ATI Mach64, Tseng W32p; Cirrus aus Stücken)
- Win16-Programme in getrenntem Speicherbereich (6.9): Haken in den
  Eigenschaften des Programms wie bei Windows NT oder für alle mit
  `SET WIN16PROC=1`, Vorgabe aus. Hängt ein solches Programm, bleiben die
  Oberfläche und die übrigen Programme bedienbar; Aufrufe werden etwas
  langsamer (`docs/ZWEI-PROZESSE.md`)
- Tseng ET4000/W32, W32i, W32p (6.6): `DEVICE=W32.SYS` gibt der GUI den
  Beschleuniger der Karte (Rechtecke füllen, Bereiche kopieren) in 256
  Farben, High und True Color und in 256 Farben den Mauszeiger als
  Sprite; Aufträge wie bei `MGA.SYS` (Grafik-DDI). Ab 6.7 zeichnet die
  Karte auch Text und Bitmaps selbst. Einzelheiten in `docs/TREIBER.md`
- Cirrus Logic GD5426 bis GD5480 (6.6): `DEVICE=CIRRUS.SYS` gibt der GUI
  den BitBLT der Karte (Rechtecke füllen, Bereiche kopieren) und den
  Mauszeiger in Hardware, in 256 Farben, High Color und (ab GD5434) True
  Color; nur Ports und das Fenster bei A0000h, ohne linearen Bildspeicher.
  Ab 6.7 zeichnet die Karte auch Text und Bitmaps selbst.
  Einzelheiten in `docs/TREIBER.md`
- S3 Trio3D/2X, ViRGE, ViRGE/DX, ViRGE/VX, ViRGE/GX2 (6.7):
  `DEVICE=S3VIRGE.SYS` gibt der GUI die 2D-Einheit der Karte (Rechtecke
  füllen, Bereiche kopieren, Filmzeilen verdoppeln) und den Mauszeiger in
  Hardware, in 256 Farben, High und True Color; die Karte arbeitet neben
  der CPU (`DDI_SYNC`) und zeichnet auch Text und Bitmaps. SETUP erkennt sie über die PCI-Kennung.
  Einzelheiten in `docs/TREIBER.md`
- Ältere S3: 801/805, 928, Vision864 bis 968, Trio32, Trio64, Trio64V+,
  Trio64V2 (6.9, ISA, VLB und PCI): `DEVICE=S3.SYS` gibt der GUI die
  2D-Einheit der Karte (Flächen, Kopieren, Text, Bitmaps, schräge Linien),
  den Mauszeiger in Hardware (nicht 964/968) und am PCI-Bus den linearen
  Bildspeicher, den das BIOS dieser Karten nicht anbietet. SETUP erkennt
  sie. Einzelheiten in `docs/TREIBER.md`
- 3dfx Voodoo Banshee, Voodoo3 1000 bis 3500, Velocity 100/200 (6.9, PCI und
  AGP): `DEVICE=TDFX.SYS` gibt der GUI die 2D-Einheit der Karte (Flächen,
  Kopieren, Text, Bitmaps, schräge Linien, Verknüpfungen) und den Mauszeiger
  in Hardware, in 256 Farben, High und True Color. Kein 3D. SETUP erkennt
  sie. Einzelheiten in `docs/TREIBER.md`
- ATI Mach64 GX bis 3D Rage XL (6.7, PCI und AGP): `DEVICE=MACH64.SYS`
  gibt der GUI die 2D-Einheit der Karte (Flächen, Kopieren, Text und
  Bitmaps, neben der CPU) und den Mauszeiger in Hardware, in 256 Farben
  und High Color (True Color bieten die BIOS dieser Karten nur mit 24 Bit
  je Punkt an, das kennt die GUI nicht). SETUP erkennt sie über die
  PCI-Kennung. Einzelheiten in `docs/TREIBER.md`
- VMware SVGA II (6.9, Fusion, Workstation, ESXi): `DEVICE=VMSVGA.SYS`
  gibt der GUI den Mauszeiger des Gastgebers, Kopien durch die Karte und
  Auflösungen bis 1920×1080. SETUP erkennt sie über die PCI-Kennung.
  Geprüft in QEMU, in VMware selbst noch nicht. Einstellungen der VM in
  `docs/VMWARE.md`, Einzelheiten in `docs/TREIBER.md`
- VMware-Werkzeuge (6.10, 31.12.2026): `DEVICE=VMTOOLS.SYS` und
  `RUN=VMTOOLS.EXE` übernehmen die Uhrzeit vom Wirt (auch nach dem Aufwachen),
  schalten sauber aus und starten neu, teilen die Zwischenablage (Text, 16 KB)
  und passen die Auflösung der Oberfläche dem Fenster an; VMware erfährt
  IP-Adressen und Rechnernamen. Schalter `/NOTIME`, `/NOPOWER`, `/NOCLIP`,
  `/NORES`, `/NOINFO`, `/V`. SETUP trägt beides ein, wenn es VMware
  erkennt. Geprüft in QEMU mit nachgebauter Gegenstelle, in VMware
  selbst nur das Ausschalten (`docs/VMWARE.md`)
- Grafik-DDI (6.6, 17.12.2026): eine feste, versionierte Schnittstelle
  für alle 2D-Treiber – Programme rufen DosDevIOCtl an `DISPLAY$`, der
  Kernel reicht an den angemeldeten Grafiktreiber weiter; `DDI_INFO`
  meldet Version, Fähigkeiten und Farbtiefen. Die GUI kennt keine
  Treibernamen mehr, eine neue Karte braucht nur einen Treiber.
  Regeln und die übrigen Klassen (Platte, Netz, Drucker) in `docs/DDI.md`.
  Ab 6.9 verknüpft die Karte auch selbst (UND, ODER, XOR …), so gehen
  Symbole, Masken, Muster und der Hintergrund unter Menüs nicht mehr über
  die CPU; gestreckte Bilder rechnet die Oberfläche zeilenweise
- Programme in Englisch (6.7, 23.12.2026): Frage am Anfang von SETUP,
  Systemsteuerung „System“ oder `SET LANG=EN` in der
  CONFIG.SYS oder an der Eingabeaufforderung; ohne die Zeile deutsch. Der
  Kernel setzt die Texte beim Laden ein, das kostet keinen Speicher.
  Übersetzt: alle Textprogramme und die Oberfläche samt Meldungsfenstern
  und Datei-Dialogen (auch für Win16-Programme), der Kernel (Start- und
  Absturzmeldungen, Statuszeile), die Treiber und Dateisystem-Module,
  die Erklärungen in CONFIG.SYS und CONFIG.TXT –
  `docs/MEHRSPRACHIG.md`
- Schnellere Videos (6.7, 22.12.2026): Bilder gehen ohne Umweg in den
  Grafikspeicher, Matrox, ET4000/W32 und Cirrus verdoppeln beim
  Vergrößern gleiche Zeilen selbst (`DDI_ROWS`); je Bild 20- bis 85-mal
  schneller, Werte in `docs/MULTIMEDIA.md` „Schnellere Ausgabe“
- GUI mit 256 Farben: Palettenverwaltung wie Windows 3.x (RealizePalette
  belegt die Hardware-Palette, AnimatePalette, PALETTEINDEX,
  SYSPAL_NOSTATIC, WM_PALETTECHANGED/WM_QUERYNEWPALETTE)
- Win16-Registeraufrufe: keybd_event/mouse_event (Eingaben einspeisen),
  SwitchStackTo/SwitchStackBack, HandleParamError, NetBIOSCall
- Win16-GDI: GetDCState/SetDCState, CreateDIBSection (DIB-Abschnitte bis
  64 KB, 1/4/8/24 Bit), GetDIBits
- Win16: Excel 5 zeigt und übernimmt Zellinhalte – WM_ACTIVATEAPP/
  WM_NCACTIVATE, eigene DCs (CS_OWNDC), Regionen aus mehreren Rechtecken,
  SelectClipRgn mit Region, ScrollDC meldet den neu zu zeichnenden Bereich,
  SetWindowPos ordnet Kindfenster nach dem gewünschten Rang
- Win16: Excel 5 öffnet Dateien über Strg+O – bis 96 Regionen statt 24
  (Excel hält 24 dauerhaft, der Dialog brauchte eine weitere)
- Win16: PowerPoint 4 mit Symbolleisten und grauen 3D-Dialogen – Kind-
  Dialoge behalten Stil und Rahmen der Vorlage, Dialoge haben 30 Zusatzbytes
  (DLGWINDOWEXTRA), Fensterbytes bis 64, MoveWindow ohne Änderung schickt
  keine Meldungen, WM_NCCALCSIZE an Programmfenster, Hälften von
  GWL_STYLE per Get/SetWindowWord; Arial/Times New Roman/Courier New
  erscheinen in der Schriftliste, wenn es sie über den Ersatz gibt;
  Rahmen-Statics verdecken nichts mehr, die gewählte Clip-Region eines DC
  bleibt bei Fensteränderungen erhalten; Schriftgrößen und Textmaße
  richten sich nach dem Abbildungsmodus
- Start von Word und Excel (6.9, 29.12.2026): gemerkte Dateisuchen, Lesen
  direkt aus dem Plattencache, Schriftbreiten aus der Schriftdatei; Word
  startet auf dem 486 in rund 60 % der Zeit, Dokumente öffnen dreimal so
  schnell (`docs/OPTIMIERUNG.md` „Office-Start gegen NT 3.51“)
- Office-Tempo (6.7/5.7, 24.12.2026): gerechnete TrueType-Zeichen bleiben
  in `\DOS\SYSTEM\GLYPHS.DAT` über den Neustart erhalten (darf gelöscht
  werden), Zeichnen mit 256 Farben, INI-Abfragen und Namenssuche auf HPFS
  schneller (`docs/OPTIMIERUNG.md` „Office auf dem 386“)
- TrueType-Tempo (12.12.2026): acht Schriftplätze statt vier,
  Glyphenspeicher wächst bei Bedarf, Zeichenbreiten ab 48 Punkten je em
  ohne Rastern, Tabellenverzeichnis und Schriftersatz gemerkt –
  PowerPoint 4 auf dem 386DX/40 mit 4 MB: neue Folie in ~23 s statt
  ~5½ Minuten, Tippen ohne verlorene Zeichen (`docs/GUI-WIN16.md`
  „PowerPoint 4 auf dem 386“)
- Win16: IsBadCodePtr nimmt auch ausgelagerte Codesegmente (Excel hielt sie
  sonst für Segmentnummern), GetFreeSpace zählt die Auslagerungsdatei mit,
  die Suche nach der Datenträgerbezeichnung (Attribut 08h) liefert die
  Bezeichnung; neu für PowerPoint 4: GetTextAlign, Paletten ändern,
  GetNearestPaletteIndex, SetDIBitsToDevice, GetFontData (meldet Fehler),
  CreateDialogIndirectParam, IsMenu, GetMessageExtraInfo,
  Zwischenablage-Betrachter
- Win16: RLE-DIBs (BI_RLE8/BI_RLE4) auch über 64 KB, zeilenweise direkt in
  die Bitmap (CreateDIBitmap, StretchDIBits, SetDIBits); SetDIBits und
  SetDIBitsToDevice in Bändern (nur `n` Zeilen ab `start`)
- Win16: GetModuleHandle findet die eingebauten Module auch mit Endung
  („GDI.EXE“), Enter drückt einen Knopf mit dem Fokus auch aus einer
  eigenen Klasse
- Win16: Fensterklassen sind wie unter Windows 3.1 lokal je Modul (das
  Office-4.3-Setup meldete sonst „CustomAction-Objekt: Ungültiger
  DLL-Datenwert“); Enter in Dialogen nimmt wie Windows auch einen
  Standardknopf aus einer eigenen Klasse (Installationsart im Setup)
- Gerasterte Pinsel im 16-Farben-Betrieb wie der VGA-Treiber von Windows
  3.1: Pinselfarben außerhalb der 16 Grundfarben werden aus zwei Grundfarben
  im 4x4-Raster gemischt (Farbverläufe in Setup-Programmen ohne Streifen)
- Win16-Musterpinsel (CreatePatternBrush, CreateDIBPatternBrush,
  Schraffuren) mit echtem 8×8-Muster und SetBrushOrg; PatBlt mit allen
  Rasteroperationen (PowerPoints gepunktete Platzhalterrahmen)
- Freie Schriften (`fonts/`, Setup-Diskette 4, `\DOS\FONTS`): AT Sans, AT
  Serif, AT Mono je in vier Schnitten – Teilmenge der Liberation Fonts 2.1.5
  (SIL OFL 1.1, wegen des reservierten Namens umbenannt, `tools/mkfonts.py`),
  massgleich mit Arial, Times New Roman und Courier New. Verlangt ein
  Programm eine fehlende Schrift (Arial, Helvetica, Times New Roman, Courier
  New, Verdana, Georgia …), nimmt die GUI das Gegenstück; eigene Zuordnungen
  in WIN.INI `[FontSubstitutes]` wie bei Windows. Die Core Fonts (COREFONT)
  gehen vor
- `COREFONT [/Y] [/S:Verz] [/K] [/Z:Ziel]` installiert die „Core fonts for
  the Web“ von Microsoft wie `ttf-mscorefonts-installer` von Debian: lädt
  die elf unveränderten Pakete (`arial32.exe` …) per WGET von SourceForge
  (über HTTP, HTTPS als Rückfall – die Prüfsumme sichert jedes Paket), prüft SHA-256 gegen die Liste von Debian,
  entpackt den CAB im Paket mit einem eigenen LZX-Entpacker
  (`apps/lzx.c`) und legt die 30 TrueType-Dateien nach `\DOS\FONTS`.
  Vorher zeigt es den Lizenzhinweis und fragt (`/Y` nimmt an); `/S:` nimmt
  schon geladene Pakete aus einem Verzeichnis. Die Schriften selbst liegen
  AT-DOS nicht bei
- `SMBCLI` (6.3) holt und legt Dateien auf Windows-/Samba-Freigaben ab
  (Bedienung angelehnt an smbclient): `SMBCLI \\Rechner\Freigabe
  [-U Benutzer[%Kennwort]] [-W Domäne] [-k] [-c "Befehl; Befehl"]
  [-p Port] [-4|-6]`, Befehle dir/ls, cd, pwd, get, put, del, md, rd, lcd, help,
  quit (auch aus einer umgeleiteten Eingabe). SMB 2.0.2/2.1 und (6.4)
  SMB 3.0/3.0.2/3.1.1, Anmeldung
  NTLMv2 in SPNEGO (ohne `-U` als Gast) oder mit `-k` per Kerberos
  (Ticket von KINIT), signiert mit HMAC-SHA256 (SMB 2, wenn der Server es
  verlangt) bzw. AES-GMAC/-CMAC (SMB 3, als Benutzer immer); verlangt der
  Server oder die Freigabe Verschlüsselung, AES-128/-256 mit GCM oder CCM
  (gilt auch für `NET USE`); die Signaturen des Servers werden geprüft,
  bei SMB 3.0/3.0.2 dazu VALIDATE_NEGOTIATE; Namen CP437 <-> UTF-16, Dateien bis 4 GB in
  Stücken zu 16 KB. ERRORLEVEL 0 ok, 1 Befehl gescheitert, 2 Aufruf,
  4 Netz/Anmeldung
- `NET USE X: \\Rechner\Freigabe [Kennwort|*] [/USER:[Domäne\]Name]`
  (6.3) verbindet eine Freigabe als Laufwerk, `NET USE` zeigt die
  Verbindungen, `NET USE X: /DELETE` trennt. Bedient wird das Laufwerk
  von einem losgelösten SMBCLI im Ring 3 (FAPI 93 DosUfs, wie FUSE); alle
  Programme und die DOS-Boxen sehen es wie eine Platte (lange Namen,
  8.3-Ersatznamen für alte Programme); bricht die Verbindung ab, verbindet
  der Dienst beim nächsten Zugriff selbst neu, offene Dateien bleiben offen;
  ohne Kennwort und `/USER:` mit Kerberos, wenn KINIT Tickets abgelegt hat;
  CHKDSK meldet „kann Netzlaufwerke nicht prüfen“, DosQFSInfo setzt dafür
  `FSI_REMOTE`)
- Lesen von Netzlaufwerken mit großem Empfangsfenster und Vorauslesen (6.10):
  bei 2 ms Laufzeit, etwa im WLAN, rund siebenmal so schnell wie vorher
  (`docs/NETZWERK.md` „Lesen von Netzlaufwerken“).
- Schreiben auf Netzlaufwerke voraus (6.10): bis zu drei Blöcke zu 16 KB
  unterwegs, bei 2 ms Laufzeit gut doppelt so schnell; Fehler des Servers meldet
  das nächste Schreiben, `DosBufReset` oder das Schließen („Schreiben auf
  Netzlaufwerke“ ebenda).
- TCP mit Fensterskalierung (6.10): ab 16 MB Speicher 256 KB Empfang und 128 KB
  Senden je Verbindung, ab 32 MB zwölf Blöcke zugleich; 20 MB bei 20 ms Laufzeit
  lesen in 6 statt 19 s („Netzlaufwerke an schnellen Leitungen“ ebenda).
- Netzlaufwerke im WLAN (6.10): TCP mit SACK (nur das Verlorene kommt noch einmal),
  ab 64 MB freiem Speicher 1 MB Empfang, 512 KB Senden, 60 Blöcke zugleich und
  ein Rahmenring für ganze Schübe; Signatur und Verschlüsselung mit AES-NI, wo die
  CPU es hat. In QEMU mit WLAN-artiger Leitung drei- bis viermal so schnell
  („Im WLAN: Schübe und Verluste“ ebenda).
- Weniger CPU-Last beim Kopieren übers Netz (6.10): `COPY`, `XCOPY`, `MOVE`, FM und der
  Datei-Manager arbeiten in 16-KB-Stücken, `E1000.SYS` sammelt Rahmen und braucht weniger
  Interrupts („Systemzeit am Kabel“ ebenda).
- Verschlüsselte Netzlaufwerke schneller (6.10): AES-GCM läuft auf Prozessoren mit AES-NI
  in ganzen Puffern.
- Mehrere Netzlaufwerke zugleich (6.10): bis zu vier Verbindungen mit großem Puffer,
  Vorauslesen an bis zu vier Stellen; Lesen bleibt auch schnell, wenn daneben ein
  Programm rechnet (ebenda). `DIR` zeigt dort die echte Größe von Dateien über 4 GB,
  FM und der Datei-Manager „> 4 GB“. Die Statuszeile des
  Datei-Managers nennt freien Platz ab 10 Mio. KB in MB.
- `NET USE LPT1: \\Rechner\Drucker` (6.3) leitet LPT1–LPT3 (und PRN) auf
  eine Druckfreigabe um, wie NT: alles, was Programme an LPTn schreiben
  (`COPY Datei LPT1`, `ECHO … > PRN`, INT 17h aus der DOS-Box), geht über
  SMBCLI als Druckauftrag an den Server. Ein Auftrag endet beim Schließen
  des Handles, bei DOS-Programmen (die LPTn offen halten) nach 15 s ohne
  Daten. `NET USE` zeigt die Umleitung, `NET USE LPT1 /D` hebt sie auf.
- Netzwerkdrucker über TCP/IP (6.9, 28.12.2026, `LPR.EXE`, Diskette 7):
  `NET USE LPT2: tcp://Rechner` (Port 9100, roh), `lpr://Rechner/Schlange`
  (LPD, Port 515) oder `ipp://Rechner/ipp/print` (IPP, Port 631,
  unverschlüsselt) leitet den Anschluss für alle Programme und DOS-Boxen
  um, gemerkt wie jede andere Verbindung. Einzelne Dateien druckt `LPR
  Ziel Datei …` (auch `LPR -S Rechner -P Schlange Datei`), `LPR -Q Ziel`
  zeigt die Warteschlange. Der Drucker muss die Daten verstehen (PCL,
  PostScript, Text). `docs/NETZWERK.md` „Netzwerkdrucker über TCP/IP“
- `NET USE … /PERSISTENT:YES|NO` (6.3) merkt Verbindungen wie Windows für
  Workgroups/NT (Vorgabe ja, allein gesetzt nur die Vorgabe) in
  `\DOS\SYSTEM\NETUSE.LST` – ohne Kennwort, seit 6.6 von REGSRV in
  `HKCU\Network\<L>` gespiegelt wie bei NT; `NET USE` zeigt gemerkte,
  nicht verbundene als „Getrennt“, `NET USE X: /DELETE` vergisst sie,
  `NET USE /RESTORE` stellt sie her (mit Kerberos ohne Rückfrage, mit
  `/USER:` fragt es nach dem Kennwort). LOGON ruft es nach dem
  Heimlaufwerk; das Heimlaufwerk selbst wird nicht gemerkt.
- Weitere NET-Befehle wie unter Windows (6.4, nur Arbeitsplatz – Server-
  befehle wie SHARE/SESSION/START gibt es nicht): `NET` zeigt die Syntax,
  `NET HELP [Befehl]` bzw. `NET Befehl /?`, `NET HELPMSG Nummer` (häufige
  Windows-/LAN-Manager-Fehlernummern), `NET CONFIG [WORKSTATION]`
  (Rechner, Benutzer, Domäne, Karten mit MAC/Adresse, Version), `NET
  STATISTICS [WORKSTATION]` (Zähler der Karten, Netzlaufwerke), `NET TIME
  [\\Rechner | /DOMAIN[:Name]] [/SET [/Y]]` (Uhrzeit aus der SMB2-
  Aushandlung ohne Anmeldung, Zeitzone aus TZ wie SNTP, ohne Rechner der
  Anmeldeserver), `NET VIEW \\Rechner [/ALL] [/USER:…]` (Freigaben über
  DCE/RPC srvsvc, mit Laufwerksbuchstaben verbundener Freigaben),
  `NET USER [Name] /DOMAIN`, `NET GROUP [Gruppe] /DOMAIN`, `NET ACCOUNTS
  /DOMAIN` (nur lesend per LDAP mit dem Kerberos-Ticket, in `NET1.EXE`
  wie bei Windows). NET.EXE liegt seit 14.12.2026 auf Setup-Diskette 5
  (Diskette 3 war voll), NET1.EXE auf Diskette 3 als Hilfsprogramm in
  `\DOS\SYSTEM`.
- Bereichssperren über das Netz (6.3): Sperren von DOS-Programmen in der
  Box (INT 21h 5Ch) und von FAPI-Programmen (DosFileLock) auf NET-USE-
  Laufwerken gehen an den SMB-Server – ein zweiter Rechner sieht sie
  (Fehler 21h beim Sperren und beim Lesen/Schreiben im gesperrten Bereich),
  wie bei dBase/Clipper/Paradox im Netz
- Freigabemodi über das Netz (6.3): „Schreiben/Lesen/alles verweigern“
  beim Öffnen (INT 21h 3Dh/6Ch Bits 4–6 in der Box, `OPEN_DENY*` bei
  DosOpen/DosCreate) gehen als ShareAccess an den SMB-Server; ohne Angabe
  darf beim Lesen jeder alles, beim Schreiben dürfen andere nur lesen –
  zwei Schreiber auf verschiedenen Rechnern gibt es dann nicht, wie lokal.
  Konflikt: „wird gerade benutzt“ (Box 20h)
- Freier Platz über 2 GB (6.3): DIR zeigt ihn ab 2 GB in MB (FAT32 über
  4 GB lief vorher über, Netzlaufwerke standen bei 2 GB), FAPI
  `DosFreeSpaceKB`, SMBCLI meldet die KB des Servers
- CMD: Strg+C an der Eingabezeile verwirft sie wie bei COMMAND.COM (`^C`,
  neue Eingabeaufforderung) – vorher geschah nichts (6.3)
- CMD: Strg+D in leerer Eingabezeile beendet den Befehlsinterpreter wie
  `EXIT` (wie die Shells unter Linux); steht schon etwas in der Zeile,
  geschieht nichts, die erste Shell (`/P`) bleibt (6.8); ebenso
  `COMMAND.COM` (FreeCOM) in der DOS-Box, die sich damit schließt
- `KINIT [Name[@REALM]] [/KDC:Adresse]`, `KINIT /R`, `KLIST`, `KDESTROY` (6.3):
  Anmeldung an einer Domäne (Active Directory, Samba-AD, MIT) mit
  Kerberos v5, aes256-cts-hmac-sha1-96 (rc4-hmac als Rückfall für
  Konten ohne AES-Schlüssel), KDC über TCP 88; Tickets in
  `%TEMP%\KRB5CC.DAT` (oder `%KRB5CCNAME%`), die Uhr kommt vom KDC
- `DOMJOIN Name [/OU:DN]`, `DOMJOIN /LEAVE` (6.3): Rechner einer
  Active-Directory-Domäne beitreten (Rechnerkonto per LDAP mit SASL/GSSAPI
  und verschlüsselter Verbindung, Probe-Anmeldung als `Name$`), Daten in
  `\DOS\SYSTEM\DOMAIN.KEY`; vorher `KINIT` mit einem Konto, das Rechner
  anlegen darf. `DOMJOIN /RENEW [/Q]` wechselt das Maschinenkennwort
  (der Rechner meldet sich selbst an, kein Administrator nötig); LOGON tut
  das nach 30 Tagen von selbst, ein unterbrochener Wechsel wird beim
  nächsten Lauf abgeschlossen
- 127.0.0.1, `localhost` und die eigene Adresse (6.8): Programme auf
  demselben Rechner erreichen sich über TCP und UDP, `docs/NETZWERK.md`
  „Schleife“. HOSTS gilt auch für Win16- und Win32-Programme.
- `HOSTS` und `HOSTNAME` wie `/etc/hosts` und `/etc/hostname` (6.3):
  `\DOS\SYSTEM\HOSTS` (oder `%ETC%\HOSTS` wie OS/2 TCP/IP) mit Zeilen
  `Adresse Name [Namen]` gilt vor dem DNS für alle Netzprogramme, sofort
  nach dem Ändern; `HOSTNAME [Name | /LOAD [/Q]]` zeigt bzw. setzt den
  Rechnernamen (Datei `HOSTNAME`, TCPIP.SYS meldet ihn per DHCP,
  `COMPUTERNAME` in der Umgebung), AUTOEXEC.CMD lädt ihn beim Start
- `PS`, `KILL`, `PSTREE`, `TOP` (23.11.2026, Bedienung wie procps):
  `PS [-e] [-f] [-l] [-p PID]` bzw. `PS aux` (PID = Platz im Kernel,
  TTY = Sitzung, TIME = Rechenzeit, ELAPSED, Zustand R/S/D, DOS-Boxen
  markiert), `KILL PID|Name ...` (beendet mit allem, was das Programm
  gestartet hat; `-9`/`-s` angenommen), `PSTREE [-p] [-a]`, `TOP [-d s]
  [-b] [-n Runden]` (Vollbild nach %CPU, Last, Speicher, Auslagerung;
  `k` beendet). Der Kernel zählt dafür die Rechenzeit je Task im
  Scheduler (FAPI_PROC `PROC_INFO2`). Auf Setup-Diskette 3 und der Platte.
- `LSOF` (6.8, 27.12.2026, Bedienung und Spalten wie unter Unix, eigener
  Code): welches Programm welche Dateien offen hat und in welchem Ordner es
  steht – genau das hält einen Ordner gegen `RD` und `DELTREE` fest.
  `LSOF C:\DATEN` nennt nur, was diesen Ordner samt Inhalt festhält, ebenso
  mit einer Datei oder einem Laufwerk (`LSOF D:`); `-p PID`, `-c Name`,
  `-i` (Netz), `-t` (nur PIDs), `-o` (Stelle statt Größe), `--all` (auch
  CON). Zeigt auch Pipes, Geräte, gesperrte Laufwerke, Dateien der
  DOS-Boxen, der Oberfläche (Win16-Programme unter GUI.EXE) und des Kernels.
  Rückgabewert 0 = gefunden, 1 = nichts. Braucht kein PROCFS
  (`docs/WERKZEUGE.md` „LSOF“). Setup-Diskette 2.
- `DIFF` und `PATCH` (23.11.2026, Bedienung wie GNU): `DIFF [-u|-U n]
  [-q] [-s] [-i] [-b] [-w] [-r] [-N] [-a] A B` vergleicht zeilenweise
  (Myers-Verfahren, eigene Umsetzung; normale und vereinheitlichte Form,
  Verzeichnisse mit „Nur in …“, Binärdateien), `PATCH [-p n] [-R] [-b]
  [--dry-run] [-i Patch] [Datei]` wendet vereinheitlichte Diffs an (auch
  aus git), sucht verschobene Abschnitte, Abgelehntes in `Datei.rej`,
  Zeilenenden wie in der Datei. Je Datei bis 256 KB / 16.000 Zeilen.
  Ein kaputter oder zu großer Abschnitt lässt die Datei unverändert.
  Geprüft: Ausgabe gleich GNU diff, ein dort erzeugter Patch über 3.000
  Zeilen hin und mit `-R` zurück bytegleich.
- Kleinwerkzeuge (23.11.2026, Setup-Diskette 3): `WHERE [/R Verz] [/Q]
  [/F] [/T] Muster` wie Windows (PATH, .COM/.EXE/.CMD/.BAT; `which` in
  LINUX.MAC), `DU [-s] [-a] [-h] [-c]`, `DF [-h] [-T]`, `TOUCH [-c] [-d
  Datum Zeit] [-r Bezug]`, `TEE [-a]`, `XARGS [-n] [-I {}] [-t] [-r]`,
  `SEQ [-w] [-s]`, `SLEEP 1.5`/`2m`, `SHARE` (nur Meldung: Freigabemodi macht der Kernel; für Setup-Programme, die SHARE.EXE suchen), `TIMEOUT /T s [/NOBREAK]` wie
  Windows, `UPTIME [-p] [-s]` (Last aus der Rechenzeit), `FREE [-m|-h]`,
  `UNAME [-a]`, `BASE64 [-d] [-w]`, `SHA256SUM` (wie MD5SUM/SHA1SUM, mit
  `-c`), `SED` (Teilmenge von GNU sed: s mit g/p/I/n, y, d, p, q, =, a,
  i, c, Adressen und Bereiche, `!`, BRE und `-E`, `[[:alpha:]]`,
  Zeilen bis 8.191 Zeichen, Rückverweise, `-n`,
  `-i`; eigene Regex-Maschine), `HEXEDIT Datei` (Vollbild, Hex und Text,
  Suchen, Gehe zu, bis 256 KB). Geprüft in QEMU, SED/BASE64/SHA256SUM
  gleich den GNU-Werkzeugen.
- Netzwerkzeuge (23.11.2026): `TRACERT [-d] [-h Hops] [-w ms] Ziel` wie
  Windows (ICMP mit wachsender TTL, Namen per PTR), `ARP -a [-6]`
  (Nachbar-Cache aus TCPIP.SYS, neu `NET_NEIGH`), `ROUTE PRINT` (Schnitt-
  stellen, IPv4- und IPv6-Routen aus den Adressen der Karten), `WHOIS
  [-h Server] Abfrage` (folgt „refer:“ von whois.iana.org), `CURL` wie
  curl: `-o/-O`, `-X`, `-H`, `-d` (auch `@Datei`), `-I`, `-i`, `-L`,
  `-u`, `-A`, `-e`, `-f`, `-s/-S`, `-v`, `-w "%{http_code}"`, `-k`,
  `-m`, http und https (TLS wie WGET). Geprüft in QEMU gegen Testserver.
- `DIG` und `NSLOOKUP` (23.11.2026), DNS-Abfragen mit eigenem Auflöser
  (`apps/dnsq.h`: UDP mit EDNS0, bei abgeschnittener Antwort TCP;
  A, AAAA, CNAME, MX, NS, SOA, PTR, TXT, SRV, CAA, ANY …):
  `DIG [@Server] [-p Port] [-x Adresse] Name [Typ] [+short] [+tcp]
  [+noall +answer] …` mit der Ausgabe von BIND-dig, `NSLOOKUP
  [-type=Typ] [-port=n] Name|Adresse [Server]` mit der Ausgabe des
  nslookup von Windows (Server, „Nicht autorisierende Antwort“, Aliases).
  HOSTNAME, DIG und NSLOOKUP sind gebunden und laufen auch in der DOS-
  Box mit Netz: der Stub reicht FAPI_NET über INT E0h 23h an den Kernel
  (Sockets dort mit eigener Kennung). Geprüft: QEMU und 86Box 386DX/40
  (NE2000) gegen einen DNS-Testserver, nativ und in der Box
- `LOGON [Name] [/NOHOME] [/NOGPO] [/Q]` (6.3): Anmeldung an der Domäne beim Start
  (Zeile in AUTOEXEC.CMD) – Kennwort abfragen, Ticket holen, den DC über
  den Rechnerschlüssel aus `DOMAIN.KEY` prüfen (ein falscher KDC fällt
  auf), `USERNAME`, `USERDOMAIN`, `USERDNSDOMAIN`, `LOGONSERVER` in der
  Umgebung des aufrufenden CMD setzen und das Heimlaufwerk des Kontos
  (homeDrive/homeDirectory aus dem AD) mit `NET USE` verbinden
  (`HOMEDRIVE`, `HOMESHARE`, `HOMEPATH`). KINIT ohne `@REALM` nimmt die
  Domäne aus `DOMAIN.KEY`, sonst den DNS-Suffix von DHCP
- `GPUPDATE [/TARGET:COMPUTER|USER] [/R] [/V] [/Q]` (6.6):
  Registrierungsrichtlinien wie NT (`Registry.pol` der Computer- und
  Benutzerseite -> `HKLM\Software\Policies` bzw. `HKCU\Software\Policies`,
  beide werden geleert und neu geschrieben; Rechnerseite über das Konto
  aus `DOMAIN.KEY` mit eigenem Rechnerticket, auch ohne Anmeldung:
  `GPUPDATE /TARGET:COMPUTER` beim Start) und Laufwerkszuordnungen aus den
  Gruppenrichtlinien der Domäne (Gruppenrichtlinien-Einstellungen,
  `Drives.xml`) und Druckerverbindungen (`Printers.xml`: freigegebene
  Drucker per `NET USE LPTn`, Anschluss aus der GPO oder die erste
  freie LPT, „Als Standard“ setzt den Anschluss des Standarddruckers) – GPOs der Domäne und der OUs über dem Konto per LDAP
  (`gPLink`, Vererbung blockiert, erzwungen, Benutzerteil aus,
  Sicherheitsfilter über die DACL), `Drives.xml` per `SMBCLI -k` aus
  SYSVOL, Aktionen Erstellen/Ersetzen/Aktualisieren/Löschen mit
  Zielgruppen (Gruppe, Benutzer, Sammlung mit UND/ODER/NICHT) über
  `NET USE`. LOGON ruft es nach dem Heimlaufwerk auf (`/NOGPO` schaltet
  es ab), `/R` zeigt nur an wie `gpresult /r`. Erster Abnehmer der
  Richtlinien ist FIREWALL: `…\Microsoft\WindowsFirewall` (Domänenprofil
  EnableFirewall, DefaultOutboundAction, AllowLocalPolicyMerge,
  LogDroppedPackets, FirewallRules im Format `v2.x|Action=…|Dir=…|…`)
  geht vor FIREWALL.INI, solche Regeln (`G`) und Einstellungen lassen
  sich nicht von Hand ändern. Weitere Abnehmer wie Windows: DisableCMD
  (CMD: 2 sperrt neue Eingabeaufforderungen, 1 auch Stapeldateien; die
  Start-Shell bleibt), DisableRegistryTools (REG), DisableTaskMgr
  (TASKMGR, TASKMAN), W32Time Type/NtpServer (SNTP: NoSync, NT5DS =
  Domänencontroller, NTP)
- Mehrere Domänencontroller (6.3): KINIT, LOGON, DOMJOIN und NET USE
  kennen alle DCs der Domäne (Adressen des Domänennamens im DNS);
  antwortet der beim Beitritt gemerkte nicht, nehmen sie nach 4 s den
  nächsten. Die DCs kommen auch aus dem SRV-Satz `_kerberos._tcp`
  (TCPIP.SYS fragt SRV, `NET_FAM_SRV`), NET USE weicht beim Ticket für
  den Server ebenfalls aus
- Tickets erneuern (6.3): `KINIT /R` erneuert das Ticket ohne Kennwort
  (bis 7 Tage), NET USE erneuert es selbst, wenn weniger als eine Stunde
  bleibt
- `FTP` wie das ftp von MS-DOS/Windows: `FTP [-n] [-v] [-i] [-d] [-A]
  [-4|-6] [-s:Datei] [Rechner [Port]]`, Befehle open, close, user, ls,
  dir, cd, cdup, lcd, pwd, get/recv, put/send, mget, mput, delete,
  mdelete, mkdir, rmdir, rename, binary, ascii, type, size, prompt, hash,
  passive, verbose, debug, status, quote/literal, bye/quit, help
  (eindeutig abkürzbar). Passiv als Vorgabe (PASV, bei IPv6 EPSV),
  `passive` schaltet auf aktiv (PORT/EPRT – braucht eine Firewall-Regel
  für FTP.EXE). Platzhalter bei mget/mdelete wertet FTP selbst aus (wie
  Unix: `d1*` trifft `d1.dat`). Ausgaben gehen nach STDOUT (umleitbar),
  `-s:Datei` oder umgeleitete Eingabe für Skripte
- `TELNET [-4|-6] [-b] [-e] Rechner [Port]`: Terminal mit ANSI-Farben,
  Optionen ECHO, SUPPRESS-GO-AHEAD, Terminaltyp „ANSI“, Fenstergröße
  (NAWS); ohne ECHO des Servers Zeilenbetrieb mit eigenem Echo (SMTP,
  POP3 …). Pfeil-, Bild-, Pos1/Ende- und F1–F4-Tasten als VT100-Folgen,
  `-b` sendet ^H statt DEL. Strg+] beendet
- `SSH [-p Port] [-l Benutzer] [-i Schlüsseldatei] [-4|-6] [-v] [-t]
  [Benutzer@]Rechner [Befehl]` (6.3): Anmeldung über SSH-2 – curve25519-sha256 (strenger
  Schlüsseltausch gegen „Terrapin“), Hostschlüssel ssh-ed25519,
  ecdsa-sha2-nistp256/384, rsa-sha2-512/256, Verschlüsselung aes128/256-gcm
  oder aes128/256-ctr mit hmac-sha2-256(-etm), Anmeldung mit Schlüsseldatei
  (6.9, siehe `SSHKEY`), Kennwort oder keyboard-interactive. Ohne Befehl ein Terminal wie xterm im Vollbild
  (Farben, Rollbereiche, Liniengrafik, UTF-8 -> CP437), mit Befehl geht
  die Ausgabe auf STDOUT (umleitbar) und der Rückgabewert wird ERRORLEVEL.
  `~.` am Zeilenanfang trennt. Bekannte Rechner in
  `\DOS\SYSTEM\SSHHOSTS.TXT` (oder `%SSH_HOSTS%`, Fingerabdruck SHA256
  wie OpenSSH), beim ersten Mal wird nachgefragt
- `SSHKEY` (6.9, wie `ssh-keygen`): legt einen Schlüssel ssh-ed25519 an,
  auf Wunsch mit Passphrase, im Format von OpenSSH. Vorgabe
  `\DOS\SYSTEM\SSHID.KEY` (oder `%SSH_KEY%`) und daneben `SSHID.PUB`; diese
  Datei nehmen SSH, SFTP und SCP von selbst, eine andere mit `-i Datei`. Auf
  den Server kommt sie mit
  `SSH karl@rechner "cat >> .ssh/authorized_keys" < C:\DOS\SYSTEM\SSHID.PUB`.
  `-l` Fingerabdruck, `-y` öffentlicher Schlüssel, `-p` Passphrase ändern,
  `-R Rechner` vergisst einen bekannten Rechner. Schlüssel von `ssh-keygen`
  gehen ebenso, aber nur ed25519. Setup-Diskette 2
- `SFTP [-P Port] [-l Benutzer] [-i Datei] [-b Datei] [Benutzer@]Rechner` (6.3):
  Dateien über SSH (SFTP 3): ls/dir, cd, pwd, lcd, lpwd, get, put, mget,
  mput, rm, mkdir, rmdir, rename, chmod, `!Befehl`, bye
- `SCP [-r] [-O] [-q] [-v] [-4|-6] [-P Port] [-i Datei] Quelle... Ziel` (6.9, seit
  5.8 auch auf dem 286): Dateien über SSH kopieren, eine Seite ist
  `[Benutzer@]Rechner:Pfad` (IPv6 `[fe80::1]:Pfad`; ein einzelner Buchstabe
  vor dem Doppelpunkt ist ein Laufwerk). `*` und `?` auf beiden Seiten,
  `-r` Verzeichnisse mit Inhalt. Läuft über SFTP; bietet der Server das
  nicht oder mit `-O`, über das alte scp-Verfahren. ERRORLEVEL 0, 1 (eine
  Datei scheiterte), 255 (Verbindung). Dateizeiten übernimmt es nicht
- `SSHD` (6.9): SSH-Server mit Kommandozeile, SFTP und SCP. Startet nie von
  selbst: `SSHD /USER Name` (mit `/DOMAIN` ein Konto der Domäne), `SSHD /KEY
  Name Datei`, dann `SSHD /ON`; `/LIST`, `/DEL`, `/NEWKEY`, `/OFF`,
  Einstellungen `SSHD.INI`. EDIT, FM und die DOS-Box laufen auch über das Netz
  (`docs/SSH-SERVER.md`). Setup-Diskette 8
- `TCPDUMP [-i Karte] [-c n] [-w Datei | -r Datei] [Schalter] [Filter]`
  (6.9): zeigt den Netzverkehr wie `tcpdump`, mit Filtern (`host`, `net`,
  `port`, `src`, `dst`, `tcp`, `udp`, `icmp`, `arp`, `and`, `or`, `not` …).
  Erklärt ARP, IPv4/IPv6, ICMP, TCP, UDP, DNS und DHCP; `-w` speichert
  pcap-Dateien für Wireshark, `-r` liest sie. Eine Anzeige zur Zeit.
  Setup-Diskette 5
- `SNTP [Server] [/N] [/Q] [/W:s] [-4|-6]` stellt die Uhr aus dem Netz
  (SNTP, Server aus `%NTPSERVER%`, sonst pool.ntp.org; `/N` nur
  anzeigen). Zeitzone über `TZ` im POSIX-Format wie Unix/DJGPP, z. B.
  `SET TZ=EST5EDT,M3.2.0,M11.1.0`; ohne TZ Mitteleuropa mit Sommerzeit
  (`CET-1CEST,M3.5.0,M10.5.0/3`). Die Uhr hält wie bei DOS Ortszeit,
  gestellt wird auf die volle Sekunde; Beispiel in AUTOEXEC.CMD
- `DIR /O` sortiert wie MS-DOS (`N`, `E`, `S`, `D`, `G`, `-` kehrt um; `/O`
  allein = `GN`), `DIRCMD` gilt auch in CMD, `DIR C*` heißt `C*.*`,
  unbekannte Schalter werden gemeldet, `DIR /?` zeigt die Schalter;
  `DIR /S` zeigt auch alle Unterverzeichnisse (je Verzeichnis mit
  Treffern Kopf und Summe, am Ende „Anzahl angezeigter Dateien“; mit
  `/B` die vollen Pfade)
- Umleitung und Pipes auch für DOS-Programme aus CMD: `prog > datei`,
  `>>`, `prog < datei` und `a | prog | b` – die Box bekommt dafür statt
  CON die Geräte `ATIN$`/`ATOUT$`/`ATERR$` (ATBOX.SYS), die über den
  Kernel in die Handles des Aufrufers lesen und schreiben. Ein DOS-
  Programm, das als Teil einer Pipe im Hintergrund läuft, übernimmt den
  Bildschirm nicht mehr. Programme, die direkt in den Bildschirmspeicher
  oder über das BIOS schreiben, lassen sich wie unter MS-DOS nicht umleiten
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
  Seite, `AUTOEXEC.BAT`, `.BAT` und `SHELL=` gehören der DOS-Box.
  `RUN=Programm [Argumente]` (bis acht Zeilen) startet wie bei OS/2
  Dienste losgelöst beim Start – ohne Tastatur, Ein- und Ausgaben nach
  NUL, ohne Pfad im Stamm, in `\DOS\COMMAND`, `\DOS` und `\DOS\SYSTEM` gesucht; sie
  erscheinen in `TASKMAN /L` (z. B. `RUN=PRINT.EXE /WORK`)
- Der Befehlsinterpreter heißt `CMD.EXE` (bis 6.0 `COMMAND.EXE`), wie bei
  OS/2 und NT – `COMMAND.COM` gehört der DOS-Box. Eine alte CONFIG.SYS mit
  `PROTSHELL=COMMAND.EXE` startet trotzdem (der Kernel nimmt dann `CMD.EXE /P`)
- `CMD.EXE`: Zeileneditor und Befehlsspeicher wie DOSKEY eingebaut
  (Pfeil auf/ab, links/rechts, Pos1/Ende, Einfg/Entf, F3, Esc, Bild auf/ab;
  `DOSKEY /HISTORY` listet die letzten Befehle, seit 6.9 rund 8 KB statt 16 Stück; steht schon Text da, holt Pfeil auf nur Befehle, die so anfangen, Bild auf zeigt sie als Liste zum Auswählen); Makros wie MS-DOS 6: `DOSKEY name=text` mit
  `$1`–`$9`, `$*`, `$T`, `$G`/`$G$G`/`$L`/`$B`, `DOSKEY name=` löscht,
  `/MACROS` zeigt, `/MACROFILE=datei` lädt Zeilen `name=text`; nur für
  getippte Zeilen, je Sitzung, mit START gestartete CMD-Sitzungen erben
  sie; `\DOS\LINUX.MAC` bringt die gewohnten Namen von Linux mit – `ll`,
  `la`, `ls`, `..`, `pwd`, `cp`, `mv`, `rm`, `clear`, `diff`, `man`,
  `free`, `ps`, `kill`, `bg` (= DETACH), `jobs` (= TASKMAN /L), `uname`,
  `history`, `nano`/`vi`, `mc` –, nicht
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
  heißt „n oder größer“ wie bei MS-DOS, `CMD /C` reicht den Wert durch –, `CALL`, `SHIFT`, `%0`–`%9`, `%NAME%` – seit 28.12.2026 (6.8) wie bei OS/2 und NT auch an der Eingabezeile, Unbekanntes bleibt dort stehen –), `AUTOEXEC.BAT`
  beim Start (`CMD /P`), `CMD /C`; Programme werden wie bei
  COMMAND.COM erst im aktuellen Verzeichnis, dann über `PATH` gesucht
  (`.COM`, `.EXE`, `.CMD`, `.BAT` in dieser Reihenfolge; `.COM` wird als
  MS-DOS-Programm erkannt),
  Umleitung `<`, `>`, `>>` und Pipes `|` (echte Pipes, alle Teile laufen
  gleichzeitig), `RD`, `REN` (auch `*` und `?` wie MS-DOS), `CLS`, `VER` (mit Build-Nummer), `ECHO`, `START`, `SHUTDOWN` (`/H` anhalten, `/NOW` ohne Rückfrage, `/T:n` nach n Sekunden Countdown – Esc bricht ab, `/R`
  neu starten; auch `POWEROFF`, `REBOOT` = `SHUTDOWN /R`: schließt alle Dateien, leert die
  Platten-Caches und schaltet den Rechner aus – über ACPI (S5, Tabellen
  liest der Kernel selbst), sonst über das APM des BIOS, sonst Meldung wie
  bisher; `APM=OFF` in der CONFIG.SYS schaltet das Ausschalten ab,
  `ACPI=OFF` nimmt nur APM), `HILFE`, `EXIT`; andere Eingaben
  starten das gleichnamige Programm, auch mit Pfad.
  Stapelsprache vollständig wie MS-DOS 6.22 und OS/2 CMD: dazu `FOR %%v IN
  (Satz) DO` (Platzhalter werden zu Dateinamen; an der Eingabe `%v`),
  `GOTO :EOF`, `SETLOCAL`/`ENDLOCAL` (Umgebung, Laufwerk und Verzeichnis;
  am Dateiende automatisch), `EXTPROC` in der ersten Zeile, Verketten mit
  `&`, `&&`, `||` und `^` zum Maskieren, Argumente in Anführungszeichen
  bleiben ein Wort; Strg+C fragt „Stapelverarbeitung abbrechen (J/N)?“.
  Seit 6.9 (30.12.2026) auch die Schreibweise von NT: `IF … ELSE`,
  Klammerblöcke `( … )` auch über mehrere Zeilen, `CALL :Marke`,
  `EXIT /B [n]`, `%*`, `%~dpnxz1` und `%%~nI`, `%ERRORLEVEL%`, `%CD%`,
  Fehlerkanal `2>`, `2>>`, `2>&1`, `>&2` (Meldungen von CMD selbst; die
  meisten Programme schreiben Fehler noch auf die normale Ausgabe); an der
  Eingabe `CD -` (voriges Verzeichnis) und `TEXTE\` (hineinwechseln),
  `docs/WERKZEUGE.md` „CMD wie NT und 4DOS“.
  Außerdem `TRUENAME` (echter Pfad hinter SUBST/JOIN), `BREAK`, `VERIFY`,
  `CHCP`, `CTTY COM1` (Bedienung über die serielle Leitung), `KEYS
  ON|OFF|LIST`, `LH`, `EXEC Programm` (wie bash: das Programm tritt an die Stelle von CMD, Sitzung und Umleitungen bleiben; DosExecPgm `EXEC_REPLACE`), `EXIT n` (wie NT: Rückgabewert an den Aufrufer, z. B. `CMD /C EXIT 7`), `DETACH` (Programm im Hintergrund, ohne Konsole: es nimmt keine Tasten weg, liest von der Tastatur Dateiende wie `< NUL`; bei `DETACH Prog > Datei` gehört die Umleitung dem Programm, die Meldung von CMD kommt auf den Bildschirm), `CD A:\X` von C:
  aus (jedes Programm merkt sich das Verzeichnis weiterer Laufwerke),
  `PROMPT $E` für ANSI-Farben; `DIR` zeigt JOIN-Verzeichnisse als
  `<JUNCTION>`. Aus FreeCOM/NT (eigener Code): `PUSHD`/`POPD`/`DIRS`,
  `CD /D` und `CDD`, `HISTORY [n]`, `ALIAS` (= DOSKEY-Makros), `WHICH`
  (Makro, interner Befehl oder Programm mit Pfad), `BEEP [Hz [ms]]`,
  `TITLE`, `SET /A` (Rechnen wie NT, 32 Bit), `SET /P` (Eingabe),
  `SET /E` (erste Zeile einer Befehlsausgabe), `IF /I`, `IF DEFINED`,
  `EQU NEQ LSS LEQ GTR GEQ`, `FOR /D /R /L /F` (`tokens= delims= skip=
  eol= usebackq`, Dateien, Text, Befehle) und geschachteltes FOR (3
  Ebenen), `CALL /Y` (Stapeldatei schrittweise), `COPY /Y /-Y /V /A /B`
  mit `COPYCMD` (an der Eingabe Rückfrage vor dem Überschreiben),
  `DEL /P /Q /S`, `DATE /T`, `TIME /T`, `DIR /L`
- Werkzeuge wie MS-DOS 5/6 (Schalter und Meldungen wie dort): `ATTRIB`
  (`+R -A … /S`, `/D` listet auch Verzeichnisse auf, 28.12.2026), `XCOPY` (`/S /E /A /M /P /I /K /Y` – `/I` wie NT: fehlendes Ziel ist ein Verzeichnis, ebenso ein Ziel mit `\` am Ende –, Datum bleibt erhalten, Schreibschutz wird wie bei NT nur mit `/K` übernommen – Kopien von CD sind sonst schreibgeschützt),
  `MOVE`, `DELTREE`, `TREE` (`/F /A`), `LABEL`, `CHOICE` (`/C /N /S /T`,
  ERRORLEVEL), `SORT` (`/R /+n`), `FC` (Text mit Resynchronisation wie
  MS-DOS, `/B /C /N /nnnn`, Platzhalter wie `FC A:\*.* C:\ZIEL` oder
  `*.TXT *.BAK`); in COMMAND dazu `VOL`, `DATE`, `TIME`.
- `FORMAT X: [/V[:Name]] [/Q] [/S] [/F:Größe] [/FS:FAT]` wie MS-DOS, gebaut wie OS/2:
  FORMAT startet `U<Dateisystem>.EXE /FORMAT` aus `\DOS\SYSTEM` (für FAT
  `UFAT.EXE`). Disketten (2,88 MB, 1,44 MB, 1,2 MB, 720 KB, 360 KB; `/F:`
  wie MS-DOS: 360, 720, 1.2, 1.44, 2.88) und Partitionen
  (FAT12 bei Typ 01h, sonst FAT16 mit den Clustergrößen von MS-DOS 6);
  Disketten werden ohne `/Q` Spur für Spur formatiert, danach wird jeder
  Sektor gelesen und Fehlerhaftes gesperrt. Das Startlaufwerk wird nicht formatiert.
  Unformatierte Partitionen bekommen trotzdem einen Buchstaben.
  Reihenfolge nach Platte und Partition, seit 6.9 für alle Dateisysteme
  gleich (vorher standen ext und exFAT hinten).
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
- Drucker: Gerätenamen `PRN`, `LPT1`–`LPT3` und `NUL` in jedem Verzeichnis
  (`COPY BRIEF.TXT PRN`, `DIR > LPT1`); der Kernel gibt über den Parallel-
  port aus (Abfragebetrieb, andere Tasks laufen, solange der Drucker
  belegt ist; nach 30 s „nicht bereit“)
- `MODE COMn:b,p,d,s,P` bzw. `MODE COMn BAUD= PARITY= DATA= STOP= RETRY=`,
  `MODE LPTn:80|132,6|8,P` und `MODE` (alle Geräte) wie MS-DOS; `COM1`–`COM4`
  und `AUX` sind Gerätenamen (`COPY DATEI COM1`), `COM5`–`COM9` ebenso,
  wenn ein Treiber sie anmeldet (USB-seriell, 6.7). Den Port einer seriellen
  Maus gibt der Kernel nicht her
- `PRINT [/D:Gerät] [/T] [/N:"Titel"] [Datei [/C] [/P] ...]` wie MS-DOS:
  Warteschlange `\DOS\SYSTEM\PRINT.QUE`, gedruckt wird von einem
  Hintergrund-Task (`PRINT /WORK`), `/T` und `/C` brechen auch den
  laufenden Druck ab; `/H:Gerät`/`/R:Gerät` halten einen Anschluss an
  bzw. setzen ihn fort (6.6, Druck-Manager)
- `BACKUP Quelle Ziel: [/S] [/M] [/A] [/F] [/D:Datum [/T:Zeit]] [/L]` und
  `RESTORE Lw1: Lw2:[Pfad[Datei]] [/S] [/P] [/B] [/A] [/E] [/L] [/M] [/N] [/D]`
  im Format von MS-DOS 3.3–5.0 (`BACKUP.nnn`/`CONTROL.nnn`, Dateien über
  Disketten geteilt): RESTORE von MS-DOS liest unsere Sicherungen, unser
  RESTORE die von MS-DOS. Lange Namen (EA, VFAT, FAT32, CD) stehen in
  `NAMES.nnn` und kommen mit unserem RESTORE zurück, auch Zeichen außerhalb
  der Codepage (Griechisch, Kyrillisch …: dritte Spalte in UTF-8); `/F:Größe`
  formatiert auch eine Diskette mit anderem Format neu (`FORMAT /BACKUP`
  ohne Rückfrage). Sichert BACKUP von MS-DOS in der Box, bekommt die
  Diskette ihre Bezeichnung „BACKUP  nnn“
- `AT [Kennung] [/DELETE [/YES]]`, `AT Zeit [/INTERACTIVE] [/EVERY:Tag,… |
  /NEXT:Tag,…] "Befehl"` wie NT: Wochentage (Mo–So, auch M T W Th F S Su)
  und Monatstage, ohne Angabe einmal (heute, sonst morgen); Aufträge in
  `\DOS\SYSTEM\AT.LST`, abgearbeitet vom Dienst `AT /SERVICE` (Ring 3, ohne
  Konsole; `RUN=AT.EXE /SERVICE` in der CONFIG.SYS, AT startet ihn auch
  selbst), Befehl über `COMSPEC /C` losgelöst bzw. mit `/INTERACTIVE` in
  eigener Sitzung, verpasste Zeiten bis 60 min nachgeholt, Protokoll
  `\DOS\SYSTEM\AT.LOG`
- `DEFRAG [X:] [/F | /U] [/V]` wie MS-DOS 6: Verteiler, die Arbeit macht
  `UFAT /DEFRAG` – fragmentierte Dateien zusammenlegen, mit `/F` (Vorgabe)
  Dateien in Lücken weiter vorn schieben; je Datei erst kopieren, dann neue
  Kette, dann Verzeichniseintrag, dann alte Kette frei (Absturz kostet
  nichts); Verzeichnisse bleiben an ihrem Platz
- `MSD [/S [Datei]]` Systemdiagnose wie MSD von MS-DOS 6, seit 27.12.2026
  (6.8) auch im Aussehen: 14 Knöpfe mit Schatten und je zwei Zeilen
  Kurzangabe (Computer, Speicher, Video, Netzwerk, Betriebssystem,
  Maus/Tastatur, andere Geräte; Laufwerke, LPT, COM, Oberfläche,
  IRQ-Status mit Besitzer, Programme, Treiber mit Ports/DMA), Einzelheiten
  im rollenden Fenster, Menüleiste (Bericht speichern, AUTOEXEC.CMD und
  CONFIG.SYS ansehen, MEM, DMESG, neu einlesen, Schwarzweiß mit F5);
  Buchstaben, Pfeile, Maus mit Rad. Grafikkarte mit Namen (PCI-Kennung,
  sonst Video-BIOS), Maus und Tastatur an USB mit `USBHID.SYS`, USB-Geräte
  aus `USBD.SYS`; `/S` als Bericht auf die Standardausgabe oder in die
  Datei; Prozessor mit Namen, Familie und Modell aus CPUID (6.8); in der
  DOS-Box zeigt „Speicher“ die Karte A000–FFFF (ROM, RAM, EMS-Rahmen,
  UMBs) mit konventionellem Speicher, XMS, UMB, EMS und DPMI, dazu
  Grafikkarte, PCI-Geräte und VESA über das PCI-/Video-BIOS (28.12.2026),
  ab 6.9 auch USB-Geräte
- `TASKMAN [/L | /K Nummer|Name]` Taskmanager: zeigt Programme und
  DOS-Boxen (Sitzung, Zustand, Größe, Befehlszeile), Entf bzw. `/K`
  beendet einen Task samt allem, was er gestartet hat – z. B. eine
  hängende DOS-Box in einer anderen Sitzung; geschützt sind TASKMAN, seine
  Aufrufer und die Shell der ersten Sitzung. **Strg+Umschalt+Esc** (wie
  Windows NT) holt ihn von überall nach vorn, auch über eine hängende Box; in der Oberfläche
  öffnet die Taste den grafischen Task-Manager `TASKMGR.EXE`, TASKMAN nur,
  wenn die Oberfläche hängt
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
- Packprogramme (eigener Deflate-Kern nach RFC 1951, kein fremder Code;
  auf Setup-Diskette 2, gebunden – laufen auch unter MS-DOS und in den
  Boxen): `GZIP`/`GUNZIP [-d -c -k -f -l -t -v -1..-9] [Datei…]` wie GNU
  gzip (`BRIEF.TXT` -> `BRIEF.TXT.gz`, ohne Datei als Filter, mehrteilige
  `.gz`), `TAR -c|-t|-x [-v -z|-j|-J -k] [-f Archiv] [-C Verz] [Name…]` wie GNU
  tar (`tar xzvf a.tgz`, ustar mit langen Namen über 100 Zeichen, gzip,
  bzip2 und xz werden beim Lesen erkannt), `ZIP [-r -j -0..-9 -q] Archiv Datei…` (ergänzt
  vorhandene Archive) und `UNZIP [-l -v -t -o -n -j -q -d Ziel] Archiv
  [Name…]` wie Info-ZIP (PKZIP 2.x: gespeichert und Deflate)
- `BZIP2`/`BUNZIP2`/`BZCAT [-d -z -t -c -k -f -s -v -q -1..-9] [Datei…]`
  (6.8, 27.12.2026, Wunsch des Nutzers): bzip2 1.0.8 von Julian Seward
  (Lizenz `LICENSES/bzip2-1.0.6.txt`), für 64-KB-Segmente umgebaut, gleiche
  Ausgabe wie das Original. Ohne `-1`…`-9` so große Blöcke, wie der freie
  Speicher erlaubt (Packen braucht das Achtfache der Blockgröße, Entpacken
  das Vierfache, mit `-s` das Zweieinhalbfache). Gebunden: läuft auch unter
  MS-DOS und in der Box, dort Blöcke zu 45–60 KB, Entpacken großer Blöcke
  über XMS. Auf 8.3-Laufwerken `BRIEF.TXT` -> `BRIEF.BZ2`, `.TAR` ->
  `.TBZ`. `TAR -j` (Endungen `.tbz`, `.tbz2`, `.bz2`). Setup-Diskette 7,
  `docs/WERKZEUGE.md` „bzip2“
- `XZ`/`UNXZ`/`XZCAT [-d -t -l -c -k -f -v -q -0..-9] [--check=…] [Datei…]`
  (6.8, 27.12.2026, Auswahl des Nutzers): xz-Format, eigener Code auf dem
  LZMA-Kern von 7ZA/7ZDEC. Liest auch `.lzma`, mehrere Blöcke und Ströme,
  die Filter x86 und Delta, alle Prüfsummen (CRC32, CRC64, SHA-256); schreibt
  LZMA2 mit CRC64 (`--check=crc32|none`), Linux entpackt es. Auf
  8.3-Laufwerken `BRIEF.TXT` -> `BRIEF.XZ`, `.TAR` -> `.TXZ`. `TAR -J`
  (Endungen `.txz`, `.xz`; beim Lesen erkannt, startet `XZ.EXE` nebenher).
  Unter MS-DOS und in der Box nur Entpacken: Packen braucht mehr als die
  640 KB. Setup-Diskette 7, `docs/WERKZEUGE.md` „xz“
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
  (eigener LZMA-Kern `lzma.c`). Wörterbuch im Speicher bis 16 MB, wenn
  er reicht; sonst über eine Zwischendatei mit kleinem Ring – so entpackt
  es jedes Archiv. Nicht: BCJ2, PPMd,
  Verschlüsselung
- `7ZA a [-r] [-mx=0..9] [-q] [-y] Archiv[.7Z] [Datei…]` legt 7z-Archive
  an (eigener LZMA-Packer `lzmaenc.c`, Wörterbuch nach Stufe 128 KB
  (1–3), 512 KB (4–5), 1 MB (6), 2 MB (7), 4 MB (8–9), kleiner bei wenig
  Speicher – Bedarf etwa das Dreifache; fester Ordner,
  Namen UTF-16, Datum, Attribute; `-mx=0` speichert); `x e l t` ruft
  7ZDEC. 32-Bit-Programme (PE, LE/LX von DOS/4GW, ELF) kommen in einen
  eigenen Ordner mit BCJ-x86-Filter davor (auch mit DOS/4GW gebundene
  wie DOOM.EXE). 7-Zip liest die Archive. Nur
  neue Archive (`-y` überschreibt), noch kein gepackter Kopf
- Kleine Werkzeuge nach Linux (6.8, 27.12.2026, Auswahl des Nutzers, eigener
  Code, Setup-Diskette 7 (WATCH 5); bis auf STAT, WATCH und LSPCI gebunden, laufen also
  auch unter MS-DOS; `Befehl /?` zeigt die Schalter):
  `FILE` nennt die Art von Dateien nach ihrem Inhalt (Programme samt
  Zielsystem, Archive, Bilder mit Maßen, Klänge, Texte samt Zeichensatz und
  Zeilenenden, Platten- und CD-Abbilder);
  `ICONV [-f von] [-t nach] [-c] [-u|-d]` setzt Zeichensätze um (UTF-8,
  UTF-16, ISO-8859-1/-15, Windows-1252, DOS-Codepages; die Eingabe wird ohne
  `-f` erkannt, z. B. `ICONV LIESMICH.TXT` für Texte aus dem Netz);
  `SPLIT` teilt Dateien (`-b 1440K` für Disketten, zurück mit `CAT`),
  `CMP` vergleicht Byte für Byte, `COMM` sortierte Listen, `PASTE` setzt
  Dateien nebeneinander, `COLUMN -t` richtet Tabellen aus, `NL` nummeriert,
  `FOLD` bricht um, `TAC` dreht die Reihenfolge der Zeilen;
  `STAT` zeigt Angaben zu Dateien (`-c` Format) und Laufwerken (`-f`),
  `WATCH [-n s] [-d] Befehl` wiederholt einen Befehl und hebt Änderungen
  hervor;
  `LSPCI [-n|-nn] [-v] [-k] [-s Stelle] [-d Kennung]` listet die PCI-Geräte
  mit Namen, `-k` nennt den Treiber (geladen oder nur vorhanden). Die Namen
  teilt es mit dem Geräte-Manager; liegt eine `PCI.IDS` (pci-ids.ucw.cz) in
  `\DOS` oder `\DOS\SYSTEM`, zeigt es alle. `docs/WERKZEUGE.md`
  „Kleine Werkzeuge nach Linux“
- `DD [if=Quelle] [of=Ziel] [bs=n] [count=n] [skip=n] [seek=n] [conv=…]
  [status=…] [-y]` (6.9): blockweise kopieren wie `dd`, auch ganze Laufwerke
  (`A:`, `D:`) und Platten (`HD0`, `HD1` …, gezählt wie in FDISK, aber ab 0),
  dazu `ZERO`, `RANDOM`, `NUL`. `DD if=A: of=DISK1.IMG` liest eine Diskette
  ein, `DD if=DISK1.IMG of=A:` schreibt sie. Vor dem Überschreiben eines
  Laufwerks fragt es nach (`-y` nicht); das Laufwerk, von dem AT-DOS läuft,
  lehnt es ab. Setup-Diskette 4
- Textwerkzeuge nach dem Vorbild von GNU, alle auch in Pipes:
  `HEAD [-n N] [-c N] [-q|-v] [Datei…]` (Anfang, Vorgabe 10 Zeilen),
  `TAIL [-n N|+N] [-c N] [-f] [Datei…]` (Ende; `-f` bleibt dran und zeigt,
  was andere Programme anhängen – Taste beendet), `WC [-l -w -c -m -L]`
  (Zeilen, Wörter, Bytes, Summenzeile), `UNIQ [-c] [-d|-u] [-i] [Ein
  [Aus]]` (gleiche Nachbarzeilen, meist hinter `SORT`) und `TR [-c -d -s]
  Satz1 [Satz2]` (Zeichen ersetzen/löschen, Bereiche `a-z`, `\r`,
  `[:upper:]` …), z. B. `TYPE BRIEF.TXT | TR -d \r` oder
  `SORT < NAMEN.TXT | UNIQ -c`; `CAT [-A -b -e -E -n -s -t -T -v]
  [Datei…]` hängt Dateien aneinander (Platzhalter, `-` = Standardeingabe,
  nummerieren, Leerzeilen zusammenfassen, Steuerzeichen sichtbar);
  `STRINGS [-f] [-n N] [-t d|o|x] [-o] [-w] [-e s|S|l|b] [Datei…]` wie
  GNU strings: lesbare Zeichenketten in Programmen und anderen
  Binärdateien (Mindestlänge, Stelle in der Datei, `-e l` UTF-16);
  `MD5SUM`/`SHA1SUM [-b] [--tag] [Datei…]` bilden Prüfsummen wie GNU,
  `-c Liste [--quiet] [--status] [-w] [--ignore-missing]` prüft sie
  (auch Listen von Linux mit `/`), ERRORLEVEL 1 bei Abweichung;
  `HEXDUMP [-C|-b|-c|-d|-o|-x] [-n n] [-s n] [-v]` wie util-linux und
  `XXD [-a -b -c n -e -g n -i -l n -o n -p -r -s n -u] [Ein [Aus]]` wie
  xxd – `XXD -r` wandelt zurück und überschreibt in einer vorhandenen
  Datei nur die Stellen der Zeilen (Patchen: `XXD -r PATCH.TXT PROG.EXE`);
  `DMESG [-c -C -d -t -T -r -x -w -W] [-l Stufen] [-n Zeilen]` zeigt die
  Kernelmeldungen (Ring von 8 KB, seit 6.8 ab 8 MB RAM 16 KB, ab 32 MB
  32 KB) mit der Zeit seit dem Start in Sekunden (`[   32.10]`): Startzeilen,
  Treiber, abgebrochene Programme und DOS-Boxen, seit 27.12.2026 nach dem
  Vorbild von Linux auch Speicherkarte, CPU, PCI-Geräte, Platten und
  Laufwerke, Port/IRQ/DMA je Treiber, Lese- und Schreibfehler, APM-Schlaf.
  Jede Zeile hat eine Stufe (emerg bis debug): `-l warn+` zeigt Warnungen
  und Schwereres, `-x` nennt sie, `-T` Datum und Uhrzeit, `-d` Abstände,
  `-w` wartet auf neue Meldungen, `-W` zeigt nur neue. Anders als bei
  Linux ist `-n` die Zahl der letzten Zeilen. Läuft seit 6.9 auch in der
  DOS-Box (gebunden, auch aus MSD). `DMESG > LOG.TXT` nach einem
  Fehler. Nach einer Kernel-Panik genügt eine Taste: Meldung, Task und
  das Ende des DMESG-Rings landen beim nächsten Start in
  `\DOS\SYSTEM\PANIC.LOG` (über den Speicher oder, wenn das BIOS ihn
  beim Neustart löscht, über die vorbereitete Datei `PANIC.DAT`, die
  direkt über den Plattentreiber beschrieben wird – wie das Absturzabbild
  von NT)
- PROCFS-Laufwerk (23.11.2026, Vorbild `/proc` von Linux): der
  Zustand des Kernels als Textdateien, nur lesend (bis auf Stellwerte,
  seit 6.9 `SYS\VM\SWAPPINESS`), jede Datei beim
  Öffnen frisch erzeugt. Gedacht für Fehlersuche und Stapeldateien
  (`TYPE P:LOCKS` aus einer zweiten Sitzung, wenn etwas hängt; `COPY P:*.*
  A:\` für eine Fehlermeldung). Seit 6.7 nach dem Aufbau von Linux, seit
  27.12.2026 (6.8, Wunsch des Nutzers) mit allem, wofür AT-DOS die Daten
  hat, in den Namen und Formaten von Linux (eigener Code):
  - Rechner: `CPUINFO`, `MTRR`, `INTERRUPTS`, `IOPORTS`, `DMA`, `IOMEM`
    (BIOS-Speicherkarte, darin Kernelteile und Treiber; Bildspeicher,
    Karten-ROMs, Speicherbereiche der PCI-Karten), `PCI`, `BUS\PCI\DEVICES`,
    `BUS\USB\DEVICES`, `BUS\INPUT\DEVICES`, `TTY\DRIVER\SERIAL`,
    `ASOUND\CARDS`, `FB`, `DRIVER\RTC`, `APM`
  - System: `VERSION`, `CMDLINE`, `UPTIME`, `DEVICES`, `FILESYSTEMS`,
    `MOUNTS`, `PARTITIONS`, `SWAPS`, `MODULES` (Treiber, bis 6.7 die DLLs),
    `SYS\KERNEL\*` (`HOSTNAME`, `OSTYPE`, `PID_MAX` …), `SYS\FS\FILE-NR`,
    `FILE-MAX`, `SYS\VM\SWAPPINESS` (6.9, beschreibbar), `SYSVIPC\SHM|SEM|MSG`, `DMESG`, `KMSG` (mit `<Stufe>`)
  - Last: `LOADAVG`, `STAT` (letzte Zahl der Prozessorzeile: DOS-Boxen;
    dazu `btime`, `processes`), `VMSTAT`, `MEMINFO`, `BUDDYINFO`, `DISKSTATS`
  - je Prozess ein Verzeichnis mit seiner Nummer, dazu `SELF` für den
    Aufrufer: `STATUS`, `STAT`, `STATM`, `COMM`, `CMDLINE`, `ENVIRON`, `CWD`,
    `ROOT`, `FD` (offene Handles, dieselbe Abfrage wie `LSOF`, Stellen über 4 GB seit 6.10), `LIMITS`,
    `WCHAN`, `MOUNTS`, `TASK\<Thread>`, `MAPS` (Segmente mit Selektor,
    Größe, Rechten, Seiten im RAM und ausgelagert, bei DLLs Name und
    Segmentnummer – damit findet man zu CS:IP einer Schutzverletzung die
    Stelle); seit 6.10 (01.01.2027) `EXE` (voller Pfad), `IO` (gelesene und
    geschriebene Bytes, Aufrufe, Bytes an die Laufwerke), `SCHEDSTAT`,
    `SMAPS_ROLLUP`, `TASK\<Thread>\CHILDREN` und die Taskwechsel in `STATUS`
  - Netz: `NET\DEV` (seit 6.8 mit Bytes), `NET\TCP`, `TCP6`, `UDP`, `UDP6`,
    `ARP`, `ROUTE`, `IF_INET6`, `SOCKSTAT`, `PNP`, dazu lesbar `ADDR`,
    `NDISC` und `SOCKETS` (leer ohne TCPIP.SYS); seit 6.10 (01.01.2027) `SNMP`,
    `SNMP6` und `NETSTAT` (Pakete, Fehler, Verbindungen, Wiederholungen, Verluste),
    `TCPINFO` (je Verbindung wie `ss -ti`: Fenster und Puffer in Byte, Laufzeit in ms,
    Skalierung, wiederholte Segmente) und die hinteren Felder von `TCP`
  - Netzlaufwerke: `FS\CIFS\DEBUGDATA` (SMB-Dialekt, Signatur, Verschlüsselung,
    Blockgröße, neu verbunden), `FS\CIFS\STATS` (Aufträge je Art, gescheiterte,
    Bytes, Wartezeit), seit 6.10
  - Abgleich mit Linux (6.10, 01.01.2027): `CONSOLES` (Sitzungen), `TTY\DRIVERS`,
    `NET\IPV6_ROUTE`, `NET\SOCKSTAT6`, `SYS\NET\IPV4\IP_DEFAULT_TTL`,
    `IP_FORWARD`, `IP_LOCAL_PORT_RANGE`, `SYS\DEV\CDROM\INFO`,
    `SYS\KERNEL\RANDOM\BOOT_ID` und `UUID`; nur AT-DOS: `NET\FIREWALL`
    (Regeln mit Treffern). Bewusst nicht dabei ist, wozu AT-DOS nichts hat oder
    nichts weiß: cgroups, Namensräume, PSI, NUMA, Slab, Softirqs, `kallsyms`,
    `kcore`, `keys` und `scsi/scsi` (die Treiber melden keine Modellnamen)
  - nur AT-DOS: `TASKS` (gehaltene Sperren, Warten, ungenutzter
    Kernelstapel), `CACHE`, `KSEG` (Kernelsegmente mit Besitzer), `DRIVERS`,
    `BLKDEV`, `DRIVES`, `FILES` (Dateitabelle), `BOXES` (virtueller PIC,
    Takt, DPMI, XMS je DOS-Box), `DLLS`, `PIPES`, `PROFILE`

  Anders als bei Linux: `LOCKS` sind die Sperren des Kernels (keine
  Dateisperren), `FD`, `CWD` und `ROOT` sind Textdateien statt Links und
  Verzeichnissen, `major` ist die Nummer des Blockgeräts, und wofür AT-DOS
  keine Zahl führt, steht 0. `IO` zählt Dateizugriffe der FAPI-Programme, nicht
  die der Programme in einer DOS-Box, und `write_bytes` bei dem, der den
  Cache schreibt. Der Code liegt in `\DOS\SYSTEM\PROCFS.BIN`
  (Diskette 7) und wird nur mit `SET PROCFS=` geladen (rund 56 KB samt
  Puffer); die Datei gehört zu genau einer `ATDOS.SYS`.

  Die Dateigröße steht wie bei Linux mit 0 im Verzeichnis. Programme der
  DOS-Box erreichen lange Namen gekürzt (`INTERRUP`, `DISKSTAT`). Ab Werk aus,
  eingeschaltet mit `SET PROCFS=P:` (beliebiger Buchstabe) in der CONFIG.SYS;
  `SET PROCFS=C:\PROC` (12.12.2026) hängt es ohne Laufwerksbuchstaben als
  Verzeichnis ein (wie JOIN, das Verzeichnis legt der Start leer und mit
  dem Attribut System an – `DIR` zeigt es erst mit `/A` als
  `<JUNCTION> PROC [PROCFS]`, `DIR /S` steigt nicht hinein, `CD PROC`
  geht; JOIN zeigt `PROCFS => C:\PROC`)
- `MOUNT=Bezeichnung,X:\Pfad` in der CONFIG.SYS (12.12.2026, Wunsch des
  Nutzers: Einhängen wie `/home`): die Partition mit dieser Bezeichnung
  (oder Seriennummer `XXXX-XXXX`) erscheint als Verzeichnis, ihr
  Laufwerksbuchstabe wird frei; bis zu drei Zeilen. Das Verzeichnis
  legt der Start an, es muss leer sein. `DIR` zeigt `<JUNCTION> DATEN
  [MOUNT]`, `JOIN` `MOUNT => C:\DATEN`, die Startmeldung (DMESG)
  „MOUNT=… - war D:“. Ist die Partition unsauber, bleibt sie für
  AUTOCHECK/CHKDSK auf ihrem Buchstaben und wird beim nächsten Start
  eingehängt. Grenzen: CHKDSK, FORMAT, LABEL und DEFRAG erreichen sie
  nur ohne die Zeile; `DIR` zeigt den freien Platz des Gastlaufwerks.
  Seit 6.7 (24.12.2026) auch `MOUNT=Bezeichnung,X:` (fester Buchstabe;
  hat ihn schon ein anderes Laufwerk, tauschen beide) und
  `MOUNT=Bezeichnung,-` (kein Buchstabe, die Partition bleibt unsichtbar);
  zusammen bis zu neun Zeilen, davon höchstens drei als Verzeichnis oder
  ohne Buchstaben. `DISKMAN` trägt die Zeilen ein.
- Stichproben für die Zeitmessung (6.6, 12.12.2026): `SET PROFILE=ON` in
  der CONFIG.SYS (zusätzlich zu `SET PROCFS=`) legt einen Ring von
  65.520 Byte an; der Zeitgeber trägt bei jedem Takt (100 je Sekunde)
  CS:IP des unterbrochenen Codes ein, ~163 s Verlauf. Die Datei
  `PROFILE` im PROCFS liefert ihn binär, älteste Stichprobe zuerst
  (je 4 Byte CS, IP); das Öffnen friert den Ring ein. Auswerten mit
  `tools/profsym.py` (Leerlauf je 2 s, häufigste Stellen, GUI.EXE über
  `build/gui.map`). Ohne die Zeile kostet es nichts außer einem
  Vergleich im Zeitgeber.
- `FM [Verz1 [Verz2]]`, der AT-DOS-Dateimanager: zwei Verzeichnisfenster
  nebeneinander (Tab wechselt), Einfg/Grau + - * markieren, F3 Ansehen
  im eigenen Betrachter nach dem Vorbild von mcview (beliebig große
  Dateien, F2 Umbruch, F4 Hex, F5 Gehe zu Zeile/Offset, F7 Suchen mit
  Hervorhebung, `n` weiter), F4 Bearbeiten (EDIT), F5 Kopieren, F6 Verschieben/Umbenennen,
  F7 Verzeichnis, F8 Löschen (Verzeichnisse mit Inhalt; Kopieren,
  Verschieben und Löschen lassen sich mit Esc oder dem Knopf abbrechen,
  eine halb kopierte Datei wird entfernt), Alt+F1/F2
  Laufwerk, versteckte und System-Dateien wie bei mc ab Werk sichtbar
  (Alt+. schaltet sie ab und wieder an), Strg+O zeigt den Bildschirm der Sitzung, Befehlszeile unten
  (Tippen, Eingabe; Strg+Eingabe übernimmt den Namen), Maus (auch die
  Knöpfe in den Dialogen), lange Namen; seit 6.8 Menüleiste (F9, Alt,
  Maus), Sortieren mit Strg+F3–F7, Strg+U tauscht die Fenster, ░
  kennzeichnet versteckte und System-Dateien, eingehängte Laufwerke
  (MOUNT=, JOIN) sind vor Löschen und Verschieben geschützt, Links auf
  ext2/ext3 anlegen und verfolgen
- ANSI wie bei OS/2 fest in der Bildschirmausgabe (kein ANSI.SYS nötig):
  Cursor, Löschen, Farben; `ANSI [ON|OFF]` je Sitzung
- Leere Disketten- und CD-Laufwerke melden „Laufwerk nicht bereit - keine
  Diskette/CD eingelegt“ (CD: der Treiber fragt per REQUEST SENSE nach;
  eine anlaufende CD wartet er bis 10 s ab)
- `TEMP` und `TMP` stehen wie bei Windows von Anfang an in der Umgebung
  (`X:\TEMP` auf dem Startlaufwerk, beim Start von Diskette `C:\TEMP`,
  wenn es C: gibt; `SET TEMP=` in CONFIG.SYS geht vor). `CMD /P` legt
  das Verzeichnis beim Start an
- `FDISK [/STATUS | /MBR | /?]` wie MS-DOS 5/6: primäre und erweiterte
  Partitionen, logische Laufwerke, aktive Partition, löschen, anzeigen;
  beim Erstellen Wahl FAT/FAT32/HPFS, HPFS-Partitionen erscheinen als
  „PRI HPFS“ mit Bezeichnung und Buchstaben;
  `/MBR` erneuert den Startcode (der MBR von AT-DOS lädt über LBA und die
  BIOS-Geometrie). Logische Laufwerke in erweiterten Partitionen hängt der
  Kernel beim Start ein, auch auf Platten von MS-DOS. Aktiv kann seit 6.6
  auch ein logisches Laufwerk sein (Eingabe des Buchstabens, Kennung wie
  DR-DOS 7: erweiterte Partition und EBR des Laufwerks 80h) – der
  AT-DOS-MBR folgt dann der EBR-Kette; FDISK bietet an, fremden
  MBR-Startcode zu ersetzen.
- `CFDISK` (6.7) teilt Festplatten im Vollbild auf, Bedienung nach Art von
  cfdisk unter Linux: alle Platten mit Partitionen und freiem Platz auf
  einer Seite, unten Typ, Dateisystem, Bezeichnung, Einhängepunkt
  (Buchstabe, JOIN-Verzeichnis) und freier Platz. Neu (FAT, FAT32, HPFS,
  ext2; logische Laufwerke legen die erweiterte Partition selbst an),
  Löschen, Aktiv, Typ (auch als Hexzahl); Tasten oder Maus, 25 bis 50
  Zeilen. Geschrieben wird erst nach „Schreiben“ und Eintippen von `JA`,
  danach gilt die Aufteilung **ohne Neustart** (`DRVL_RESCAN`); nur wenn
  ein geändertes Laufwerk benutzt wird, startet CFDISK beim Beenden neu.
  Seit 24.12.2026 geht das auch auf der Platte, von der AT-DOS läuft:
  gesperrt werden nur Laufwerke, die wegfallen (`DRV_OPEN_TABLE`). Mehr
  als 24 logische Laufwerke nur zum Ansehen. FDISK bleibt daneben; beide nutzen `apps/partlib.c` (`docs/WERKZEUGE.md` „CFDISK“).
- **GPT** (6.7, 24.12.2026): Festplatten mit GUID-Partitionstabelle –
  mehr als vier gleichrangige Partitionen. AT-DOS hängt sie ein, CFDISK,
  DISKMAN und SETUP legen sie an, FORMAT und CONVERT passen die Kennung
  an, und BIOS-PCs starten davon (`boot/gptmbr.asm`). Eine vergrößerte
  VM-Platte wird erkannt. Grenzen: 2 TB je Platte, 24 Partitionen je
  Platte in den Werkzeugen, kein UEFI-Start; DosQFSInfo setzt `FSI_GPT`
  (`docs/WERKZEUGE.md` „GPT“).
- `DISKMAN` (6.7, 24.12.2026), der Festplatten-Manager der Oberfläche: ein
  Balken je Festplatte, darunter ihre Partitionen; anlegen, löschen,
  aktiv setzen, Typ ändern, formatieren (FAT, FAT32, HPFS, ext2, ext3)
  und einhängen – fester Buchstabe, Ordner oder keiner, sofort und
  dauerhaft (`MOUNT=`). „Verlängern“ lässt eine
  Partition samt Dateisystem in den freien Platz dahinter wachsen, ohne
  Datenverlust (C: beim Neustart). Alles wird erst vorgemerkt, lässt sich
  zurücknehmen und kommt mit „Anwenden“ auf die Platte. Die Höhe des
  Plattenbereichs lässt sich mit der Maus ziehen (6.9). Programm-Manager,
  Gruppe „Verwaltung“ (neue Installationen), Diskette 7 (`docs/WERKZEUGE.md`
  „DISKMAN“).
- `DEVMGR` (6.7, 24.12.2026), der Geräte-Manager der Oberfläche: was im
  Rechner steckt als Baum – nach Typ, nach Verbindung oder nach
  Ressourcen –, Geräte ohne Treiber unter „Andere Geräte“; Eigenschaften
  mit Treiberdatei, E/A-Bereichen, IRQ, DMA und wer sie mitbenutzt. Zeigt
  nur an, geändert wird nichts. Gruppe „Verwaltung“ und Systemsteuerung,
  „System“, Diskette 7
  (`docs/WERKZEUGE.md` „DEVMGR“).
- `CFGEDIT` (6.8, 26.12.2026) bearbeitet die CONFIG.SYS im Fenster: ein
  Eintrag je Zeile mit Kästchen zum Abschalten, Erklärung aus der Datei,
  ändern, neu, löschen, Reihenfolge; Kommentare bleiben, die alte Fassung
  wird `CONFIG.BAK`. Gruppe „Verwaltung“ und Systemsteuerung, „System“,
  Diskette 6 (`docs/WERKZEUGE.md` „CFGEDIT“).
- `PIFEDIT [Datei.PIF]` (6.8, 27.12.2026), der PIF-Editor: Programm, Titel,
  Parameter, Verzeichnis, Speicher (konventionell, XMS, EMS, DPMI),
  Fenster oder Vollbild, DOS-Version und DOS-Kern eines DOS-Programms.
  PIF-Dateien, auch die von Windows 3.x, starten aus der Oberfläche und
  aus CMD (`docs/DOSBOX.md` „PIF-Dateien und PIFEDIT“). Diskette 7.
- `SYS [Quelle:] Ziel: [/A]` überträgt `ATDOS.SYS`, `CMD.EXE`, `\DOS\SYSTEM`,
  `CHKDSK.EXE` und (falls fehlend) `CONFIG.SYS`/`AUTOEXEC.CMD`, dazu den
  Startcode in den Bootsektor. `ATDOS.SYS` schreibt SYS auf Platten am
  Stück (seit 18.12.2026, wie OS/2 OS2KRNL): alte Datei erst löschen,
  dann die volle Größe vorab mit DosNewSize reservieren – FAT, HPFS und
  exFAT suchen dafür einen freien Lauf (`IFSM_PREALLOC`), ext belegt wie
  bisher. SETUP ruft SYS vor allen anderen Dateien; mit `/A` zusätzlich alle Programme aus
  `\DOS` und `\DOS\COMMAND`, die DOS-Box (`\DOS\MDOS`), die Klangbänke
  (`\DOS\SYSTEM\SFBANK`), die Schriften (`\DOS\FONTS`), eine alte
  `\DOS\GUI` und `\DEMO` – vollständige Installation. Was Win16-Programme
  in `\DOS` und `\DOS\SYSTEM` abgelegt haben (DLL, DRV, TTF, FON, HLP …
  und Programme mit NE-/PE-Kopf), nimmt SYS nicht mit (seit 14.12.2026).
  Eigene Dateien dieser Art stehen in `own_ne` (`apps/task_sys.c`),
  `tools/syscheck.py` prüft das beim Bauen (28.12.2026: die Hilfe der
  Oberfläche, `W32GDI.DLL`, `WING32.DLL`, `MONCALLS.DLL` und
  `NAMPIPES.DLL` fehlten auf dem Ziel, `SHA256SUM.EXE` hieß dort
  `SHA256~1.EXE`).
  `ATSYS` (unter MS-DOS) kopiert dieselben Verzeichnisse (ohne diesen
  Filter); Systemdateien (z. B. eine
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
  Auslagerungsdatei und `LOOP=` kommen dann erst nach der Prüfung,
  im selben Start.
- Sitzungen wie bei OS/2: jedes per `START` gestartete Programm hat einen
  eigenen Bildschirm, **Alt+Esc** wechselt, **Strg+C** bricht ab,
  **Strg+Alt+Entf** schließt alle Dateien, leert die Platten-Caches und
  startet neu; hängt ein Programm, nach spätestens 5 s trotzdem (zweimal
  drücken: sofort). In der Oberfläche (6.6) zeigt es wie Windows NT einen
  Dialog „Task-Manager / Neu starten / Herunterfahren / Abbrechen“; vor
  Neustart und Ausschalten werden alle Programme gefragt (Notizen, Word:
  „Speichern?“), „Abbrechen“ dort lässt alles laufen. Zweimal binnen 3 s
  oder hängt die Oberfläche (liest die Taste 3 s nicht): geordneter
  Neustart wie bisher. `SHUTDOWN` aus einer Textsitzung fragt die
  Programme der Oberfläche ebenso
- Tastaturtreiber (IRQ 1) mit LEDs für Num, Feststell und Rollen, deutsche Belegung mit Umlauten und AltGr fest
  eingebaut; `KEYB US`, `GB`, `FR`, `SP`, `IT`, `DK`, `NO`, `SV`, `PL`
  (Polnisch für Programmierer, AltGr + Buchstabe) lädt andere Belegungen aus
  `.KBL`-Dateien. Die Belegungen sind Unicode (vier Ebenen: normal,
  Umschalt, AltGr, Umschalt+AltGr; Feststelltaste auch für Umlaute und
  Akzentbuchstaben); der Kernel leitet daraus die Zeichen der aktiven
  Codepage ab, auch nach `CHCP`. `KEYB DK,865` stellt die Codepage gleich
  mit um; fehlen Zeichen in der Codepage, sagt KEYB wie viele
- A20 über den Tastaturcontroller, GDT/IDT, Wechsel per `LMSW`
- PIC auf 20h/28h umgelegt, Systemtakt 100 Hz
- FAPI-Call-Gate (Selektor 0023h) von Ring 3 nach Ring 0
- je Task ein 286-TSS und eine eigene LDT, Ring 3, IOPL 0
- Speicherverwaltung in 4-KB-Seiten bis knapp 4 GB (6.0; was ein 32-Bit-
  Adressraum ohne PAE erreicht – auf einer VM mit 4 GB meist 3–3,5 GB,
  der Rest liegt oberhalb 4 GB): Speicherkarte des
  BIOS per INT 15h E820h (Lücken werden ausgespart), sonst E801h bzw.
  88h; Segmente auch oberhalb 16 MB, per `DosAllocSeg`/`DosFreeSeg`,
  Aufräumen bei Task-Ende; ISA-DMA-Puffer bleiben unter 16 MB
- VESA für FAPI-Programme (6.0): Modi mit linearem Bildspeicher bis
  1024×768×32 (VBE 2.0/3.0, FAPI VioVesa), auf älteren Karten mit
  VBE 1.2 (ET4000, Cirrus, frühe S3) über das umschaltbare 64-KB-Fenster
  bei A0000h – für Programme gleich (`VESA` zeigt „linear“/„Fenster“);
  bei ET4000(/W32) und Cirrus GD54xx schaltet der Kernel das Fenster
  direkt in der Karte um statt über das BIOS (auch getrennte Lese-/
  Schreibfenster wie bei den Tseng-BIOS). Den Modus stellt der Kernel
  wie OS/2 1.x über einen kurzen Ausflug in den Real Mode mit dem Video-
  BIOS ein; das Programm sieht das Bild über ein 64-KB-Fenster, das
  VioSetPlane weiterschiebt (passt zu 286-Programmen). Sitzungswechsel
  wie bei VGA-Grafik (Bild und Palette gesichert, im Hintergrund wird
  weitergezeichnet). Mauszeiger (MouShowPtr) zeichnet der Kernel wie
  bei VGA in allen Farbtiefen, Koordinaten in Bildpunkten bis zum
  Bildrand. `VESA` listet die Modi, `\DEMO\VDEMO [Breite [Bit]]` zeigt
  einen Modus, linke Maustaste malt
- Paging (6.0): der Kernel bildet beim Start allen RAM 1:1 über
  Seitentabellen ab und schaltet den Seitenmechanismus des 386 ein –
  Grundlage für Speicherschutz je Seite, DOS-Boxen und virtuellen
  Speicher; ein Seitenfehler meldet die Adresse. Der Kernel selbst sieht
  den Speicher ab 2 GB (Alias), so gehört der Bereich 0–4 MB frei der
  jeweiligen DOS-Box. Der Alias reicht bis knapp 2 GB; Speicher darüber
  erreicht der Kernel über umlegbare Seitenfenster und nutzt ihn für
  DOS-Boxen (auch XMS/EMS/DPMI) und den Platten-Cache
- präemptiver Scheduler (6.0) mit Hardware-Taskwechsel (`JMP` auf TSS):
  der Takt-Interrupt unterbricht ein Programm nach seiner Zeitscheibe
  (50 ms), auch wenn es nur rechnet; im Kernel wird nicht unterbrochen,
  gewechselt wird beim Rücksprung ins Programm (wie OS/2 1.x). Test:
  `\DEMO\BUSY [Runden] [/W]` rechnet ohne FAPI-Aufrufe – andere Sitzungen
  bleiben bedienbar, Strg+C bricht ab
- Joystick (Gameport 201h): in der DOS-Box vorn direkt durchgereicht
  (Spiele messen die Achsen selbst mit echter Zeit), hinten „kein
  Joystick“; INT 15h AH=84h liefert Tasten und Achsen (in µs). Eigene
  Programme lesen ihn über `DosJoystick`, `\DEMO\JOYTEST` zeigt ihn an
- DOS-Boxen (6.0, Phase 3 Stufen 1–2): ein `.COM`-Programm läuft im
  V86-Modus des 386 in einer eigenen virtuellen Maschine – mit eigenem
  erstem MB (640 KB, eigenes Seitenverzeichnis), präemptiv wie jedes
  Programm, geschützt: ein Absturz beendet nur die Box. Der Bildschirm
  der Box (B800) ist der Puffer ihrer Sitzung (Vollbild, 80x25): direktes
  Schreiben kostet nichts, auch im Hintergrund. Virtueller Takt (INT 8/
  1Ch, 18,2 Hz), virtuelle Tastatur (INT 9, Port 60h/64h), virtueller PIC
  (EOI, Maske; nach `STI` kommt ein Interrupt wie bei der CPU erst nach
  dem nächsten Befehl – Digger setzte darauf; stellt ein Programm den
  Zeitgeber schneller, kommt jeder INT 8 von einem echten Takt-Interrupt,
  ohne Zittern – wichtig für Lautsprecher-Ton); Warteschleifen an 3DAh (Strahlrücklauf), 61h und am PIT
  hängen nicht. BIOS: INT 10h (Textmodus, Cursor, Rollen, Zeichen,
  Zeichenketten), 11h, 12h, 15h, 16h, 1Ah (Takt, Uhrzeit, Datum); DOS
  (bis zum FreeDOS-Kern in Stufe 3) nur Zeichen/Text/Handle 1–2/
  Vektoren/Datum/Uhrzeit/Version/Ende. Endet eine Box in der Sitzung von
  COMMAND, bleibt ihr Text stehen. Alt+Esc und Strg+C bleiben beim
  Kernel. Tests: `\DEMO\HALLO [Text] [/W]`, `\DEMO\BOXTEST` (wie ein
  Spiel: B800, INT 1Ch, INT 9, 3DAh; Esc beendet), auch mit `START`
- Messung für den eigenen Box-Kern (Stufe 0 von `docs/DOSKERN.md`,
  21.11.2026): `\DEMO\DOSBENCH Pfad\ [n]` misst Zeiten je Dateizugriff
  über reine INT-21h-Aufrufe (groß/klein lesen und schreiben, Seek,
  viele Dateien, Attribute, Suche), `\DEMO\DOSSTRUC` gibt die inneren
  Strukturen des laufenden DOS aus (Liste der Listen, SDA, SFT, CDS, DPB,
  MCB, PSP; Bezug MS-DOS 6.22 in `docs/dosstruc/`). `tools/dosbench.sh`
  lässt beides unter FreeDOS und MS-DOS direkt und in beiden Boxen laufen
  (dazu DOOM `-timedemo`); Ergebnis in `docs/DOSKERN.md`.
- Eigener Box-Kern (21.11.2026, `docs/DOSKERN.md`): `\DOS\MDOS\ATDOSCM.SYS`
  (Quelltext `atdoscm/`) ist ein eigener DOS-Kern für die Box nach dem
  Vorbild NTVDM – Strukturen wie MS-DOS 4.0 (PSP, MCB, SFT, CDS, SDA,
  LoL), die Dateiarbeit macht das DEM im Kernel über eine Falle (INT E0h
  30h). Der Kernel lädt ihn ohne Abbild direkt (`load_cm`). **Seit Stufe 5
  die Vorgabe** für alle DOS-Boxen; FreeDOS oder ein MS-DOS-Abbild gibt es
  weiter über `\DOS\MDOS\DOSBOX.INI` (`DOS_KERNEL=FREEDOS.IMG` bzw.
  `NAME.IMG`, unter `[*]` oder je Programm). DOS=HIGH wie MS-DOS 5: der
  Code liegt in der HMA, unten nur Daten und Eingänge (619 KB frei mit
  EMS-Rahmen in QEMU, 627 KB in 86Box mit UMBs; A20 beim Programmstart
  aus wie FreeDOS, für EXEPACK), UMBs wie DOS=UMB, MSCDEX, FCB, DPB-Liste;
  BIOSCMP im DOS-Teil gleich MS-DOS 6.22 (`tools/bioscmp.sh`). Geprüft:
  FreeCOM, MEM (FreeDOS und MS-DOS), FIND, Digger, DOOM 1.9 mit Sound
  Blaster, CheckIt SysInfo, MS-DOS-MEM (zeigt wie unter MS-DOS „MSDOS 14K“
  und die UMBs), INT 2Fh 12xxh und 21h 5Eh/5Fh wie MS-DOS, INT 24h (kritischer Fehler
  mit Abfrage), INT 25h/26h und 7305h wie MS-DOS 7 (Schreiben nur nach
  Laufwerkssperre 440Dh 4Ah, FAT32 nur über 7305h; `LOCK`/`UNLOCK` wie MS-DOS 7), lange Dateinamen wie Windows 95 (INT 21h 71xxh, auch in den alten
  Aufrufen; FreeCOM `DIR /LFN`), 440Dh 0871h, eigene CONFIG.SYS der Box
  (`\DOS\MDOS\CONFIG.SYS`: DEVICE=/DEVICEHIGH= für Zeichentreiber wie
  ANSI.SYS), LOADHIGH in den oberen Speicher, DOSKEY von MS-DOS, als
  zweite Shell COMMAND.COM 4.0 aus den MIT-Quellen von Microsoft
  (`COMMAND4`, deutsch, auf Setup-Diskette 5 und der Platte; `msdos4/`).
  GW-BASIC aus den MIT-Quellen von Microsoft (Fassung osFree/TK Chia,
  JWasm) als `\DOS\MDOS\GWBASIC.EXE` auf Setup-Diskette 5 und der Platte
  (21.12.2026, `gwbasic/`, neu bauen mit `tools/gwbasic.sh`).
  Netz in der Box (23.11.2026, Teil 1): mit NET USE oder Rechnernamen
  meldet sich der Box-Kern wie ein DOS mit Microsoft-Network-Redirector
  (INT 2Fh 1100h/B800h, 21h 5E00h Rechnername, 5F02h listet die NET-USE-
  Laufwerke und -Drucker mit UNC, 4409h meldet sie fern); ohne Netz
  bleibt alles wie vorher. Geprüft: QEMU und 86Box 386DX/40 (NE2000).
  MSD von MS-DOS nennt die Box seit 6.8 „MS-DOS 6.22“ (vorher „Non MS-DOS
  6.22“; `docs/DOSKERN.md`).
  MSD 2.11 von MS-DOS (23.11.2026, gemessen über eine Spur der INT-
  Aufrufe): zeigt jetzt „MS-NET Compatible“ mit Rechnername – dafür
  beantwortet der Box-Kern INT 2Ah AH=00h (Netz installiert) –, NET-USE-
  Laufwerke als „Remote Drive“ (4408h/440Dh scheitern für sie wie unter
  einem Redirector), B: (das BIOS-Ausstattungswort der Box meldet jetzt
  zwei Diskettenlaufwerke, wenn AT-DOS B: hat; INT 13h 08h für A:/B:
  aus CMOS 10h) und die Festplattenparameter (INT 41h/46h zeigten auf
  Code-Stummel).
- Vergleichstest der Box (18.11.2026): `\DEMO\BIOSCMP Datei [X:]` (auch auf Diskette 2) ruft
  rund 180 BIOS- und DOS-Dienste auf und schreibt die Ergebnisse in eine
  Datei; `tools/bioscmp.sh` lässt es unter FreeDOS direkt und in der Box
  laufen und vergleicht. Bestandsliste, Funde und erwartete Unterschiede:
  `docs/BOX-BIOS.md`. Behoben dabei: Dateidatum (5701h) und Attribut beim
  Anlegen blieben nicht erhalten, 5Bh überschrieb vorhandene Dateien,
  Fehlercodes 03h/05h/10h wie DOS, Diskettenparameter (INT 1Eh), INT 10h
  1Ch/1007h/1008h/1015h/1017h/101Ah, INT 13h 01h, INT 14h/17h-Status,
  INT 15h C0h/90h/2400h, INT 16h 09h/0Ah
- SHARE in der DOS-Box (beide Linien): der Redirector teilt eine Datei,
  die ein Programm mehrfach öffnet, über einen Handle von AT-DOS (Größe
  stimmt in allen Handles), prüft die Freigabemodi und Bereichssperren
  (5Ch); INT 2Fh 1000h meldet SHARE als geladen
- Die AT-DOS-Laufwerke gelten in der DOS-Box als lokale Laufwerke
  (IOCTL 4408h/4409h/440Dh, Seriennummer 6900h wie MS-DOS); die FCB-Suche
  findet wie MS-DOS keine versteckten Dateien mehr (Korrektur im
  FreeDOS-Kern, `freedos/patches/`)
- CheckIt Pro 1.11 läuft in der DOS-Box (19.11.2026): Prozessor-, Cache-
  und Speichertests mit Privilegbefehlen (CR0 lesen, INVD) wie unter
  EMM386, Schreiben auf ROM verpufft, virtuelle Register für Parallel-
  und serielle Ports (Drucken auch direkt über die Ports), CMOS-Kopie je
  Box, Weckzeit (INT 1Ah 06h), zweiter PIC; Disketten ohne 55AAh im
  Bootsektor werden gelesen (wie MS-DOS). Details: `docs/BOX-BIOS.md`
- Drucken aus der DOS-Box: INT 17h (also auch `PRN`, `COPY datei PRN`
  und das Drucken aus Programmen) geht über das LPT-Gerät von AT-DOS.
  In 86Box ohne Drucker: LPT1 auf „Generic Text Printer“, „Generic ESC/P
  2 Dot-Matrix“ oder „Generic PostScript Printer“ (PDF) stellen
- DOS-Box mit FreeDOS (6.0, Phase 3 Stufe 3, erster Schritt): **DOSBOX**
  öffnet eine Sitzung, in der der FreeDOS-Kern mit FreeCOM (deutsch)
  läuft – gestartet wie auf einem echten PC vom Bootsektor eines
  Diskettenabbilds (`\DOS\MDOS\FREEDOS.IMG`, Laufwerk A: der Box, nur
  lesend). Jedes andere Startabbild (`.IMG`) lässt sich ebenso mit
  `START` starten. EXIT beendet die Box, Strg+C gehört dem DOS darin.
  Eine Box, die nur auf Tasten wartet, gibt die CPU ab. Alle
  AT-DOS-Laufwerke ab C: sind in der Box da (Redirector wie bei einem
  Netzlaufwerk, über die Dateifunktionen des Kernels – auch CD, SUBST,
  JOIN): DIR, CD, MD, RD, COPY, REN, DEL, TYPE, Umleitung, Programme
  von C: starten, Dateien zum Lesen und Schreiben öffnen, kürzen und
  verlängern. CD-Laufwerke (auch ISO-Abbilder über LOOP) meldet die Box
  wie MSCDEX 2.21 (INT 2Fh 15xxh: Laufwerke, Version, VTOC, Sektoren
  lesen, Gerätaufträge wie Status, Größe, READ LONG) – für CD-Spiele und
  Installationsprogramme, die nach MSCDEX fragen; keine CD-Audio-
  Wiedergabe.
- MS-DOS statt FreeDOS in der DOS-Box (wie „OS/2 für Windows“ mit der
  vorhandenen Windows-Kopie; AT-DOS liefert kein Microsoft-DOS mit):
  **MKDOSIMG** `Quelle: [Werkzeuge] [/N:NAME.IMG]` baut unter AT-DOS aus
  der eigenen Kopie ein Startabbild `\DOS\MDOS\NAME.IMG` (so klein wie
  möglich, meist 360 KB). Quelle ist ein
  Laufwerk mit dem DOS: Startdiskette oder Festplatte mit installiertem
  MS-DOS 4.0–6.22 bzw. PC DOS (auch ein Plattenabbild über LOOP). Kopiert
  werden IO.SYS/MSDOS.SYS bzw. IBMBIO.COM/IBMDOS.COM, COMMAND.COM,
  COUNTRY.SYS, dazu BOXSHELL und ATBOX.SYS und eine eigene CONFIG.SYS; der
  Startsektor ist ein eigener (`boot/mdosboot.asm`), der der Quelle wird
  nicht gebraucht. Die Programme des DOS (`Quelle:\DOS` von selbst, sonst
  das angegebene Verzeichnis) landen in `\DOS\MDOS\NAME\`, vorn im PATH
  der Box, dort auch COMMAND.COM (COMSPEC). `DOS_IMAGE=NAME.IMG` in
  `DOSBOX.INI` wählt es für alle Programme (`[*]`), eines (`[PROG.EXE]`)
  oder die Befehlszeile (`[COMMAND.COM]`). Der Redirector kennt die
  Eigenheiten von MS-DOS (Platzhalter bei REN, FCB-Dateien, Rückgabe von
  6Ch); mit MS-DOS 6.22 in QEMU (Abbild aus Disketten und aus einer
  Festplatte mit installiertem DOS, DIR, COPY/XCOPY/REN/DEL auf den
  AT-DOS-Laufwerken, FCB-Programme, BIOSCMP wie unter echtem MS-DOS 6.22)
  und in 86Box (386DX/40, 4 MB, ohne Diskette: Abbild aus einem Platten-
  abbild über LOOP gebaut, Start, DIR, MEM, `COMMAND /C`) geprüft. PC DOS
  hat denselben Kern (IBM-Lizenz des MS-DOS-Quelltexts) und wird gleich
  behandelt. `tools/doscmp.sh` vergleicht jede Version direkt und in der
  Box: MS-DOS 5.0, 6.0, 6.20, 6.22 und PC DOS 5.0, 6.3, 2000 geprüft
  (QEMU), DOS-Teil gleich. Offen: MEM von MS-DOS zeigt auf knappen Maschinen bei
  XMS „Verwendet“ falsch (`docs/BOX-BIOS.md`)
- DOS-Programme direkt aus CMD.EXE wie bei NT: `.COM`, `.BAT` und `.EXE`
  ohne FX-Kopf startet der Kernel in einer FreeDOS-Box in derselben
  Sitzung (Vollbild, im aktuellen Laufwerk und Verzeichnis), CMD wartet,
  danach steht die Ausgabe im Fenster und ERRORLEVEL ist gesetzt. Das gilt
  für jeden Programmstart (auch START, FM, Stapeldateien). `COMMAND` bzw.
  `COMMAND.COM` öffnet die DOS-Befehlszeile in derselben Sitzung (EXIT kehrt
  zurück), `COMMAND /C befehl` führt einen DOS-Befehl aus. Mit
  `DOSSTART=SESSION` in CONFIG.SYS bekommt wie bei OS/2 jedes DOS-Programm
  eine eigene Sitzung. Die Box bleibt danach geparkt offen (wie NTVDM bei
  NT): FreeDOS startet nur beim ersten DOS-Programm eines Befehlsinterpreters,
  jedes weitere läuft ohne neuen Start; endet der Befehlsinterpreter, wird
  ihr Speicher frei (seit 6.9 nur, was die Programme benutzen, mit COMMAND.COM ≈ 250 KB, vorher ≈ 750 KB); MEM zeigt ihn als „DOS-Boxen“. In der Box
  sind A:/B: die Disketten von AT-DOS (das Startabbild braucht sie nach dem
  Start nicht mehr), PATH ist `X:\DOS\MDOS;X:\DOS\COMMAND` (X: = Startlaufwerk;
  `\DOS\MDOS` ist wie `\OS2\MDOS` bei OS/2 das Verzeichnis der DOS-Seite,
  dort liegen auch COMMAND.COM und das MEM von FreeDOS, das XMS, EMS und
  UMB der Box zeigt), die interaktive Box führt `X:\AUTOEXEC.BAT`
  aus, wenn es sie gibt (FreeDOS, DOS ab 6.0); direkt gestartete Programme
  und COMMAND.COM von DOS 5 bekommen deren Zeilen `PATH`, `SET` und
  `PROMPT` (mit `%NAME%`, ohne `SET COMSPEC`) von BOXSHELL – Setup-
  Programme wie das von Word tragen dort ihren Pfad ein. Eine hängende Box beendet **Strg+Alt+Ende**
  (Strg+C gehört dem DOS darin)
- XMS 3.0 in jeder DOS-Box vom Kernel (wie VXMS bei OS/2, kein HIMEM in
  der Box): bis 2 MB Speicherblöcke je Box (Anlegen, Kopieren, Sperren,
  32-Bit-Funktionen 88h/89h/8Eh/8Fh), A20 je Box. `DOS=HIGH,UMB` in der
  CONFIG.SYS von AT-DOS gilt für alle Boxen: FreeDOS lädt sich in die HMA
  (48 KB mehr konventioneller Speicher) und bekommt die freien Lücken
  zwischen C8000 und EFFFF als UMBs (`LH`, `DEVICEHIGH`); `RMSIZE=` setzt
  den konventionellen Speicher je Box (256–640 KB). Eine Box kostet damit
  ≈ 820 KB
- EMS 4.0 in jeder DOS-Box (wie VEMM bei OS/2, kein EMM386; seit 6.3 im
  Modul `VEMS.SYS`, ohne das Modul meldet INT 67h „kein EMS“):
  Seitenrahmen in der ersten freien 64-KB-Lücke ab C8000 (vor den UMBs),
  Vorgabe 2 MB je Box, bis 32 MB (`EMS_MEMORY_LIMIT`), Erkennung über `EMMXXXX0` am INT-67h-
  Vektor und als Gerät. XMS und EMS zählen den freien Platz der
  Auslagerungsdatei mit (mit 4 MB RAM je Box bis rund 9 MB), Seiten
  werden erst beim ersten Zugriff belegt. Auch
  55h/56h (Seiten einblenden und springen bzw. aufrufen).
  `EMS_FRAME_LOCATION=NONE` in der CONFIG.SYS (wie OS/2): kein EMS, der
  Rahmen bleibt als UMB frei (64 KB mehr). Ist keine 64-KB-Lücke frei
  (VMware), liegt der Rahmen seit 6.10 über den ROMs der Steckkarten, die in
  der Box niemand braucht; `EMS_FRAME_LOCATION=C800` bis `E000` gibt die Lage
  von Hand vor (`docs/DOSBOX.md` „EMS-Rahmen ohne freie Lücke“). DMESG nennt
  die Lage und was sie überdeckt („EMS-Rahmen CC00h, überdeckt CC00-CDFF“)
- DPMI 0.9 in jeder DOS-Box vom Kernel (wie VDPMI bei OS/2), seit 6.8
  mit den Speicheraufrufen aus DPMI 1.0 (Adressen reservieren, Seiten
  einzeln zusagen: BCC32 und TLINK32 von Borland C++ 4.52), seit 6.9 dem
  erweiterten Ausnahmerahmen (0210h–0213h) und eingeblendetem Geräte- und
  DOS-Speicher (0508h/0509h) – DOS/4GW
  (1.95, 2.01a), DOS/32A, DJGPP (Boom 2.02 mit Allegro) und andere Extender laufen
  darauf; seit 6.8 auch Programme, die INT 21h im Protected Mode direkt
  rufen: Borland Pascal 7.0 und Borland C++ 3.1 samt Oberfläche und den
  damit übersetzten DPMI-Programmen (`docs/DOSBOX.md` „INT 21h aus dem
  Protected Mode“); dazu die Erweiterung „MS-DOS“ (LDT-Alias) für den Windows-Kern:
  Windows 3.x im Standardmodus startet über `WINLDR.COM` statt DOSX.EXE
  (ab 2 MB RAM mit Auslagerungsdatei; reicht der Speicher nicht, meldet
  WINLDR das wie DOSX)
  (der Box-Kern ersetzt den Aufruf von DOSX.EXE selbst; das SETUP von
  der CD läuft bis nach dem Kopieren durch, Programme lassen sich unter
  Windows starten und beenden, die Maus geht über MOUSE.DRV – siehe
  docs/DOSKERN.md; mehr Farben über VBESVGA.DRV, das man selbst
  installiert – geprüft bis 1024×768 mit 32 Bit samt Sitzungswechsel,
  siehe docs/WIN31-GRAFIK.md; Ton über den Sound-Blaster-Treiber von
  Windows auf der virtuellen SB);
  erste Stufe:
  16- und 32-Bit-Programme, Moduswechsel, Deskriptoren (0000h–000Ch),
  DOS-Speicher (0100h/0101h), Vektoren (0200h–0205h), Real Mode aufrufen
  (0300h–0302h), Speicher bis 1 GB Adressraum (0501h–0503h),
  Gerätespeicher einblenden (0800h/0801h, z. B. linearer Bildspeicher
  einer VBE-2.0-Karte, auch oberhalb 2 GB; RAM nie), virtuelles
  IF; andere Interrupts gehen an den Handler des Programms oder an DOS
  im Real Mode, Ende mit INT 21h 4Ch aus dem Protected Mode; dazu
  Ausnahme-Handler (0202h/0203h), Callbacks (0303h/0304h) und Raw Switch
  (0306h). Mit DOS/4G läuft DOOM 1.2 (Shareware) durch die ganze
  Initialisierung; Takt und Tastatur gehen auch an die Handler im
  Protected Mode – **DOOM 1.2 läuft** (Demo, Menü, Spiel)
- Grafik in DOS-Boxen (virtuelle VGA, Stufe 1): ein Grafikmodus (INT 10h
  00h, VESA 4F02h) gibt der Box im Vordergrund die echte Karte – Modus-
  wechsel über das Video-BIOS der Karte, Bildspeicher A0000–BFFFF und
  Ports 3B0h–3DFh direkt (CGA, EGA, VGA, SVGA-Modi des BIOS). Beim
  Sitzungswechsel sichert der Kernel alle Register, Palette und die vier
  Ebenen (256 KB). Stufe 2: Boxen in 320×200×256 (13h) und den CGA-
  Modi 4–6 laufen im Hintergrund weiter (wie VVGA bei OS/2): sie
  schreiben in einen Schatten, Palette, CRTC und die übrigen VGA-Register
  bildet der Kernel nach; beim Zurückholen kommt das Bild mit allem, was
  hinten gezeichnet wurde. Planare Modi (12h, EGA, Mode X) laufen hinten
  weiter, solange das Programm einfach schreibt (eine Ebene über die Map
  Mask – der Kernel blendet die Ebene im Puffer ein). SVGA-Modi (VESA)
  laufen hinten ebenfalls weiter: über das Bank-Fenster (INT 10h 4F05h
  bildet der Kernel hinten nach) oder über den linearen Bildspeicher
  eines DPMI-Programms (DPMI 0800h) schreibt die Box in die Sicherung
  ihres Bildes. Latch-Kopien (Schreibmodus 1, z. B. DOOM in Mode Y),
  Palette und Register im SVGA-Modus und die meisten Aufrufe des Video-
  BIOS halten die Box an, bis sie wieder vorn ist – Modus abfragen und
  Palette/Attribute über INT 10h (0Fh, 1000h–1017h) bildet der Kernel
  hinten nach. Test: `START \DEMO\BGTEST [4|10|12]` (eine Zeile je Takt,
  bei Zeile 100 Farbe auf Rot), wegschalten, nach ein paar
  Sekunden zurück. EGA und CGA (6.3): deren Register kann man nicht
  lesen – mit `DEVICE=VEGA.SYS` bzw. `DEVICE=VCGA.SYS` (wie bei OS/2)
  schreibt ein Grafikmodul jeden Zugriff der Box mit; dann gibt es Box-
  Grafik mit Sitzungswechsel und Hintergrund (EGA planar 0Dh/0Eh/10h,
  CGA-Modi 4–6). Ohne Modul bleibt die Box auf diesen Karten im Text. AWE32/64: Spiele mit eigenem AWE-Treiber sprechen den
Wavetable-Chip (EMU8000, 620h/A20h/E20h) im Vordergrund direkt an,
hinten ist er stumm. Ein virtueller MPU-401 (330h, UART-Betrieb) gibt
die MIDI-Daten der Box an den MPU-401 der Karte weiter; die Box im
Vordergrund hat Vorrang vor MIDI-Programmen. SVGA-Modi (VESA, auch über das Bank-Fenster) sichert
  der Kernel beim Wechsel über VBE 4F04h samt Bildspeicher und stellt sie
  beim Zurückholen wieder her, einschließlich der eingestellten Bank
  (Test: `START \DEMO\BANKT`, VBETEST; hinten weiterzeichnen: `START \DEMO\SVBG`). Virtueller Zeitgeber: Kanal 0 tickt mit der Rate,
  die das Programm einstellt (Spiele stellen oft 100–1000 Hz ein), der
  Zähler läuft nach echter Zeit; Kanal 2 und Port 61h (PC-Lautsprecher)
  gehen im Vordergrund an die echte Hardware, ebenso der AdLib-Chip
  (388h, FM-Musik; FM-Programme wie PLAY pausieren solange und spielen
  danach weiter). Virtuelle Sound Blaster 16 (220h, DMA 1/5, IRQ 5/7, DSP 4.05,
  16 Bit/Stereo, Mixer; seit 6.3 im Modul `VSB.SYS`, mit AdLib, MPU-401 und AWE):
  digitaler Ton der Box geht über SB16.SYS an die echte Karte (DOOM-
  Effekte, Sprache in Day of the Tentacle; OPL auch an 220h/228h, DSP
  E2h), `BLASTER=A220 I5 D1 H5 T6` steht in der Umgebung. Dazu SB-Pro-
  Stereo (Mixer 0Eh, SB-Pro-Lautstärken 04h/22h/26h/28h/2Eh), MIDI über
  die DSP (38h, UART 34h–37h) und Aufnahme (24h/2Ch/98h/99h, SB16 mit
  Eingabe-Bit) – Aufnahme liefert Stille im richtigen Takt mit IRQ. Die Box wartet beim
  Ton nie auf die Karte (`AUD_NOWAIT`); auf CPUs ohne VME/PVI (386/486)
  kosten die Fallen für CLI/STI/Ports weniger als früher – DOOM 1.9 mit
  Sound Blaster auf einem DX4-100 (86Box) braucht für `-timedemo demo1`
  5091 statt 7123 Takte, unter FreeDOS direkt 4686 (im genaueren
  Interpreter-Modus von 86Box: 4452 gegen 4182, also gut 6 % langsamer). Datum und
  Zeit in der Box deutsch (COUNTRY.SYS von FreeDOS). Wie beim echten
  BIOS: Tastaturpuffer im BIOS-Datenbereich (INT 16h AH=05h, Programme
  lesen ihn direkt), INT 10h AH=1Bh, INT 21h 36h mit echter Clusterzahl,
  FINDFIRST ohne Treffer 12h, Suchzustand im DTA wie DOS (verschachtelte
  Suchen) – Lotus Works 3.0 und Word 5.5 installieren sich damit von
  Diskette (Lotus in QEMU und 86Box, Word in QEMU geprüft). Maus in der Box
  (seit 6.3 im Modul `VMOUSE.SYS`, ohne das Modul meldet INT 33h „kein
  Treiber“) über INT 33h wie MOUSE.COM von Microsoft (Reset, Zeiger, Position,
  Tasten, Grenzen, Mickeys, Ereignis-Rückruf 0Ch/14h – auch für DPMI-Programme
  im Protected Mode (DOS-Extender), Version 24h mit Art und IRQ der echten Maus – MSD
  erkennt sie) und über die Zeigegeräte-Schnittstelle des PS/2-BIOS
  (INT 15h C2xxh, Pakete an den Rückruf aus C207h wie das BIOS; die nimmt
  MOUSE.DRV von Windows); im Textmodus zeichnet AT-DOS den Zeiger, in Grafikmodi
  fehlt er noch (Position und Tasten stimmen). CMOS (Port 70h/71h) meldet
  der Box ihren eigenen erweiterten Speicher (MEM/MSD von MS-DOS), INT 10h
  1003h (Blinken/helle Hintergründe) wirkt. Ein Textmodus gibt die Karte zurück. Schreibt ein
  BIOS in sein ROM, bekommt die Box eine eigene Kopie der Seite (wie
  Schatten-RAM)
- Konventioneller Speicher der Box: FreeDOS in der HMA, Dateien und
  Laufwerkstabelle in UMBs, BOXSHELL verlegt sich selbst in eine UMB –
  bis 627 KB frei (unter MS-DOS 6.22 mit QEMM ~635 KB)
- `\DOS\MDOS\DOSBOX.INI`: Einstellungen je DOS-Programm (je Start gehen
  PIF-Dateien und `SET BOXINI=` vor, seit 6.8; dort auch `RMSIZE=KB`) – `[*]` für alle,
  `[NAME.EXT]` für eines (geht vor); `XMS_MEMORY_LIMIT=KB` (0–63424,
  Vorgabe 2048), `EMS_MEMORY_LIMIT=KB` (0–32768, Vorgabe 2048; 0 oder
  `EMS_FRAME_LOCATION=NONE` beim Anlegen der Box: kein Seitenrahmen,
  64 KB mehr oberer Speicher), je `-1`
  = so viel wie möglich (MS-DOS-MEM zeigt in der Box die XMS-Größe:
  BOXSHELL trägt sie in LoL+45h ein),
  `DPMI_MEMORY_LIMIT=MB` (wie OS/2, `-1` = keine Grenze; Vorgabe keine,
  für Windows 64 MB – mit mehr wird Windows im Standardmodus nach DOS-
  Eingabeaufforderungen langsam, unter MS-DOS genauso; DPMI 0800h blendet
  Gerätespeicher mindestens 16 MB groß ab 768 MB linear ein – Treiber von
  Windows greifen über das Angeforderte hinaus),
  `DOS_VERSION=n.nn` (SETVER.LST geht vor); Hilfen der Nachbildung für
  DPMI-Programme, Vorgabe `ON`, bei einem störrischen Programm `OFF`:
  `POPF_PATCH` (POPF nach CLI wird zur Falle, damit das virtuelle IF
  stimmt), `SB_IRQ_IDLE` (SB-Leitung ohne Handler ruht),
  `IF_WATCHDOG` (IF gilt nach 3 Takten ohne STI wieder als an), `PVI`
  (ab Pentium: CLI/STI ohne Falle – DPMI-Programme über CR4.PVI, sonst
  über CR4.VME wie OS/2 2.11/Windows 95; `OFF` schaltet beides ab),
  `IDLE_SENSITIVITY=n` (0–100 wie OS/2, Vorgabe 75, 100 = aus: wer im
  Takt öfter leer die Tastatur, die Uhr, die ruhende Maus oder den
  Strahlrücklauf abfragt,
  gibt die Zeitscheibe ab; auf dem 386 gilt ein Drittel der Schwelle; ohne
  Angabe nicht bei Spielen mit eigenem Takt im Vordergrund; wer dabei in den Textbildschirm schreibt – wie der Norton
  Commander, der vor jedem Zeichen auf den Rücklauf wartet –, gilt nicht
  als untätig), `ADLIB_COPY=ON` (Vorgabe aus: der Kernel schreibt die AdLib-
  Register der Box von Anfang an mit, damit ihre Instrumente zurückkommen,
  wenn zwischendurch ein FAPI-Programm wie `PLAY /FM` gespielt hat; ohne
  Angabe nur, wenn beim Zugriff der Box schon eines FM offen hat – das
  Mitschreiben kostet Fallen; Test `\DEMO\OPLTEST`), `HW_TIMER=ON`
  (Vorgabe aus: der echte Zeitgeber läuft vorn mit dem Takt des
  Programms auch unter 100 Hz, jeder Takt-Interrupt kommt von der
  Hardware statt aus dem 100-Hz-Raster – für Spiele mit Ton über den
  PC-Lautsprecher wie Digger). Wird vor jedem
  Programm neu gelesen; was beim Start der Box gilt (`DOS=`, `RMSIZE=`),
  steht in der CONFIG.SYS
- `SETVER [Datei n.nn] [/DELETE] [/QUIET]` wie MS-DOS 5/6: Versionstabelle
  für DOS-Programme in den Boxen (`\DOS\MDOS\SETVER.LST` des
  Startlaufwerks, Text „NAME.EXT n.nn“). Jede neue Box lädt sie, das DOS
  darin meldet dem Programm auf INT 21h 30h die eingetragene Version
  (ohne Eintrag 7.10). Läuft unter AT-DOS und in der Box FreeDOS-Kern und FreeCOM stehen unter der GPL
  und sind aus dem Quelltext gebaut (`freedos/README.txt`,
  `tools/freedos.sh`)
- Ausnahmen in Anwendungen beenden nur den Task, nicht das System
- Koprozessor (287/287XL) je Task: jedes Programm hat seinen eigenen
  287-Zustand, getauscht erst, wenn ein anderes Programm wirklich rechnet
  (#NM nach dem Taskwechsel, wie OS/2); ein 287-Fehler (IRQ 13) beendet
  nur das Programm. Test: `\DEMO\FPUTEST [Start [Schritte]] [/W] [/E]`
  zweimal gleichzeitig
- Ohne Koprozessor (386 ohne 387, seit 15.12.2026): der Kernel setzt
  MSW.EM, DOS-Boxen (V86 und DPMI) laufen ESC-Befehle ins Leere wie auf
  echter Hardware – die übliche Probe meldet „keine FPU“ und das
  Programm nimmt seinen Emulator; vorher brach die Box mit #NM ab.
  FAPI- und Win16-Programme, die rechnen, brechen ohne Emulator ab.
  Test `\DEMO\FPUPROB.COM`
- x87-Emulator (6.6, 16.12.2026): `DEVICE=EMU387.SYS [/NB] [/F]`
  rechnet ohne 387 jeden ESC-Befehl nach (#NM bei MSW.EM, DevHlp
  `DH_FPUEMU` 42) – für FAPI-Programme, Win16 (auch GUI.EXE selbst) und
  DOS-Boxen samt DPMI mit 16/32 Bit; ganz wie ein 387 (Rundung,
  Ausnahmen, Stapelfehler, FSIN bis FYL2XP1), nur ohne Fehler-Interrupt.
  Mit 387 lädt er nicht (`/F` erzwingt es und schaltet den 387 ab, `/NB`
  lässt DOS-Boxen aus). SETUP trägt ihn ohne 387 ein. Test:
  `\DEMO\FPT.EXE` und `\DEMO\FPTV86.COM` geben dieselbe Prüffolge hex
  aus (`docs/OPTIMIERUNG.md` D3)

**MODE CON LINES=25|43|50** stellt die Zeilenzahl der eigenen Sitzung um
(wie OS/2: jede Sitzung hat ihre eigene, beim Wechsel stellt der Kernel die
Karte um). 43 und 50 Zeilen nur mit VGA: 350 bzw. 400 Rasterzeilen mit dem
8x8-Zeichensatz aus dem ROM der Karte; `MODE CON` zeigt den Zustand,
`MODE CO80` geht zurück auf 25. EDIT, LESS, MORE und `DIR /P` nutzen alle
Zeilen.

**MODE CON RATE=r DELAY=d** stellt die Tastaturwiederholung ein wie bei
MS-DOS (RATE 1–32 = 2 bis 30 Zeichen/s, DELAY 1–4 = ¼ bis 1 s; eines von
beiden darf allein stehen). Gilt für die ganze Tastatur (Befehl F3h);
`MODE CON` zeigt Rate und Verzögerung. DOS-Programme in der Box stellen
sie über INT 16h AX=0305h (nur im Vordergrund) und fragen sie mit 0306h ab.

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
Text (`/V /C /N /I`, wie MS-DOS), **MEM** zeigt den Arbeitsspeicher als kurze Übersicht (passt auf einen Bildschirm), mit `/F` als volle Tabelle wie das MEM von FreeDOS, aufgeschlüsselt nach Kernel, Kernel-Tabellen, Treibern und Dateisystemen, Taskverwaltung, Sitzungen, Seitentabellen, Programmen, DLLs, AllocSeg, gemeinsamen Segmenten, Platten-Cache und DOS-Boxen, dazu konventionell/erweitert und die Auslagerungsdatei; `/C` listet wie MS-DOS die Programme mit Code, Daten und AllocSeg (geteilter Code mit `*`), `/P` hält nach jeder Bildschirmseite an (6.5/5.6; vorher war `/C` „ohne Platten-Cache“; in der DOS-Box gilt das FreeDOS-MEM aus `\DOS\MDOS`), **TASKA**
zählt und gibt per `DosYield()` ab (schön mit `START TASKA` im Hintergrund),
**TASKB** fordert zehn Segmente zu 64 KB an, prüft sie, gibt die Hälfte frei
und überlässt den Rest dem Kernel, **TASKC** versucht direkt nach B800:0000 zu
schreiben und wird per #GP beendet.

## Programmformat

FAPI-Programme sind `.EXE`-Dateien mit einem MZ-Stub vorn: Unter MS-DOS
gestartet, meldet er nur „Diese FAPI-Anwendung kann nicht im Real Mode
ausgeführt werden.“
Denselben Hinweis tragen seit 6.8 auch die NE- und PE-Dateien des Systems
(GUI.EXE, WIN16.DLL, WIN32S.DLL, die OS/2-DLLs, die Druckmodule, KERNEL32.DLL
und die übrigen 32-Bit-DLLs; `tools/nestub.asm`, `option stub=` in build.sh)
statt „This is an OS/2 executable“ aus wlink. Win16-Programme wie Kartei
und Paintbrush behalten den Hinweis auf Windows, denn dort laufen sie auch.

**Gebundene Programme laufen auch unter MS-DOS** – wie die Family API von
OS/2 mit `BIND`: Statt der Meldung tragen sie den FAPI-Stub (`stub/`,
knapp 11 KB) mit sich, der unter MS-DOS 3.1 und neuer (ab 80286) das
Programmabbild als 64-KB-Segment zurechtlegt und jeden FAPI-Aufruf in
DOS-, BIOS- und Maustreiber-Aufrufe übersetzt (Dateien, Verzeichnisse,
Umgebung, Programmstart, Tastatur, Bildschirm samt VioGetBuf und
Vollbild, VGA-Grafik 13h/12h/Mode X, Maus über INT 33h, Strg+C als
SIG_BREAK). Dieselbe Datei läuft also unter AT-DOS und unter MS-DOS.
Gebunden sind MORE, FIND, GREP, LESS, SORT, FC, COMP, CUT, HEAD, TAIL,
WC, UNIQ, TR, CAT, STRINGS, MD5SUM, SHA1SUM, HEXDUMP, XXD, EXPAND, COMPRESS, GZIP, GUNZIP, BZIP2, BUNZIP2, BZCAT, XZ, UNXZ, XZCAT, FILE, ICONV, SPLIT, CMP, COMM, PASTE, COLUMN, NL, FOLD, TAC, TAR, ZIP, UNZIP, UNARJ, UNZOO, UNLHA, LHA, ARJ, ZOO, 7ZDEC, 7ZA, EDIT, FM, TREE, ATTRIB, XCOPY, MOVE,
DELTREE, CHOICE, REPLACE, LABEL, MSD, SETVER und die Demo GRAFIK
(`BINDAPPS` in build.sh, `mkfx.py --bind`) – sie laufen damit auch in
den DOS-Boxen.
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
bei OS/2, jede hat nur ihr eigenes Datensegment. Die IFS-Module (`.IFS`)
haben seit 6.6 dasselbe Format (FX 2, Code und Daten je bis 64 KB, ohne
Teilen); Gerätetreiber (`.SYS`) sind FX 1 (ein Segment). `tools/mkfx.py` erzeugt die
Dateien aus dem Watcom-Abbild.

**Symbole im Programm** (6.6/5.6, 17.12.2026, Wunsch des Nutzers): FX 2
kann hinter dem Abbild einen Ressourcenteil tragen (`FX_FLAG_RES`,
`res_off` im Kopf, „RS“ + Einträge Typ/Kennung/Offset/Länge,
`include/fx.h`); Typ `FXR_ICON` ist eine ganze .ICO-Datei. Der Lader
liest ihn nicht (ältere Lader sehen nur Nullen im aufgefüllten Kopf),
Programm und Sprachteile bleiben unter 65.280 Byte (`load_image`, mkfx prüft),
Symbole dürfen seit 6.7 dahinter liegen.
`mkfx.py --res=A.ICO,B.ICO` hängt die Symbole an (build.sh `icons_of`);
ExtractIcon (`gui/icon.c`) liest sie wie aus NE-Dateien – n-tes Symbol,
0xFFFF = Anzahl – und sucht Namen ohne Pfad wie beim Laden (Windows-,
SYSTEM-Verzeichnis, PATH). Symbole: PROGMAN.EXE 0 Programm-Manager,
1 Gruppe, 2 Standard, 3 Befehlszeile, 4 DOS-Box; CONTROL.EXE 0 und
1–9 die Bereiche; WINFILE, NOTEPAD, CLOCK, CALC, SYSINFO, PRINTMAN,
WINHELP, SOUNDREC, CDPLAYER, MEDIA je eins. Spart Diskette 3 die 22 .ICO-Dateien
(je 766 Byte, 22 Cluster).

SETUP löscht beim Aktualisieren die alten .ICO-Dateien aus `\DOS` und
`\DOS\GUI` (Wunsch des Nutzers, 23.12.2026; 6.7 und 5.7) – nur die
mitgelieferten: Name, Größe und CRC-32 müssen zu einer Fassung passen, die
`tools/mkicons.py` je erzeugt hat (`old_ico` in task_setup.c). Eigene und
geänderte Symbole bleiben, auch unter gleichem Namen. Programmgruppen mit
alten Verweisen behalten ihre Symbole (`docs/GUI-NATIV.md`). Geprüft in
QEMU: Aktualisieren von der Setup-CD, Windows-Verzeichnis `\DOS` und
`\DOS\GUI`, `fsck.fat` sauber.

Dateinamen seit 24.12.2026 englisch (Wunsch des Nutzers; 6.7 und 5.7,
6.6/5.6 unverändert): DRUCKMAN -> PRINTMAN, KLANGREC -> SOUNDREC, CDSPIEL ->
CDPLAYER, SCHONER.SCR -> ATSAVER.SCR; Klänge GLOCKE -> BELL, HINWEIS ->
NOTICE, STOPP -> STOP, FRAGE -> QUESTION, STERN -> STAR, ATENDE -> ATEND;
`\DEMO`: GRAFIK -> GRAPHICS, FARBEN -> COLORS, MAUSTEST -> MOUSETST, HALLO
-> HELLO (nur 6.7), HALLOW -> HELLOW, KLANG.WAV -> SOUND.WAV. Beim
Aktualisieren löscht SETUP die alten Fassungen (`old_names`), wenn die neue
da ist und die alte sicher von uns stammt (FX-Kopf bzw. CRC-32). PROGMAN
übersetzt alte Gruppeneinträge beim Laden (`renamed`) und stellt einmal
WIN.INI `[sounds]`/`[Extensions]` und SYSTEM.INI `SCRNSAVE.EXE` um
(`ren_ini`, Merker `Names=1` in ATPROG.INI) – nicht, wenn die alte Datei
noch da ist (eigener Klang des Nutzers). Auch die INI-Dateien sind
umbenannt (Entscheidung des Nutzers, 24.12.2026): PROGRAMM.INI ->
ATPROG.INI, DATEIEN.INI -> ATFILE.INI; nicht PROGMAN.INI/WINFILE.INI, die
gehören Windows, wenn WINDIR dorthin zeigt (PROGMAN übernimmt daraus
Gruppen). GUI.EXE gibt alten Dateien beim Start den neuen Namen
(`windir` in gui/ini.c), solange es die neue noch nicht gibt; Abschnitte
und Schlüssel bleiben. Geprüft in QEMU: Aktualisieren von 6.6.2 bzw. 5.6.1
über die Setup-CD, `fsck.fat` sauber.

Aktualisieren von 6.6 (Gesamttest der 6.7, 24.12.2026): eine aktive Zeile
`IFS=EXT2.IFS` (Name des Moduls bis 6.6) bleibt aktiv – vorher erkannte
SETUP sie nicht als `EXT.IFS` und schrieb das Modul nur als REM, ext-
Laufwerke fehlten danach. Die alten Dateien `EXT2.IFS` und `UEXT2.EXE`
löscht SETUP wie die umbenannten Programme. Schaltet es `VNETBIOS.SYS`
ein und gibt es keine Zeile `RUN=NETBIOS.EXE` (auch nicht als REM), kommt
sie hinter den Treiberteil. Geprüft in QEMU: 6.6.2 von CD eingerichtet,
eigene Zeilen in CONFIG.SYS, WIN.INI und SYSTEM.INI, dann über die
Setup-CD aktualisiert.

## SDK und DDK

`build.sh` baut `build/atdos-sdk-6.7.zip` (6.7, seit 23.12.2026): Header,
Bibliotheken, MKFX für DOS, Windows und Linux, sechs Beispiele und sieben
Treibervorlagen mit Makefiles für Open Watcom. Damit entstehen Programme
und Treiber ohne den Quellbaum, auch in AT-DOS selbst (Open Watcom in der
DOS-Box). Dazu die Referenz aller FAPI-Aufrufe (`docs/FAPI-REFERENZ.md`,
im Archiv `dok\fapi.txt`) und der Oberfläche (`docs/GUI-REFERENZ.md`,
`dok\gui.txt`) sowie das Handbuch für Treiber und Module
(`docs/TREIBER-HANDBUCH.md`, im Archiv `ddk\treiber.txt`). Das Archiv liegt am Release `latest-6.x`, Einstieg ist
`LIESMICH.TXT`, Einzelheiten `docs/SDK-DDK.md`.

## FAPI (Stand 21.12.2026)

Dateinamen und Pfade nehmen bis 260 Zeichen an (wie bei OS/2), auch wenn FAT
selbst nur 8.3 kennt.

Aufrufe mit „(intern)“ gehören den mitgelieferten Werkzeugen und Diensten
(`@INTERN` in `include/fapi_abi.h`): die Nummer bleibt belegt, die Form
darf sich ändern. Alle anderen sind öffentlich und behalten ihre Bedeutung
(`docs/SDK-DDK.md`). `tools/sdkcheck.py` bricht den Bau ab, wenn Tabelle
und Header auseinanderlaufen. Namen mit OS/2-Signatur stehen in
`apps/fapios2.h`, alle übrigen in `apps/fapi.h`. Ausführlich mit
Fehlerwerten und Beispielen: `docs/FAPI-REFERENZ.md`.

| AX | Funktion        | Argumente                       |
|----|-----------------|---------------------------------|
| 0  | DosGetVersion   | → AX = Haupt << 8 \| Neben * 10 (`FAPI_VERSION`, 6.6: 063Ch) |
| 1  | VioWrtStr       | BX = String, CX = Zeile<<8\|Spalte |
| 2  | DosYield        | –                               |
| 3  | DosExit         | BX = Rückgabewert 0–255 (ERRORLEVEL); `main` ohne DosExit liefert 0 |
| 4  | DosSleep        | BX = Millisekunden              |
| 5  | DosMemInfo      | BX = `struct fapi_meminfo` (KB), CX = dessen Größe: ab 6.0 mit 32-Bit-Feldern `total_kb32`/`free_kb32` (CX ≥ 18) und `box_kb` (Speicher der DOS-Boxen, CX ≥ 22) (CX = 0: alte 10 Byte, Werte über 64 MB gekappt) Ab 6.5/5.6 mit CX ≥ 62 (`MEMINFO_V65`) dazu die Gruppen `drv_kb`, `ktab_kb`, `task_kb`, `ses_kb`, `pgt_kb`, `dll_kb`, `shr_kb` und `conv_kb`/`conv_free_kb` (der Kernel zählt sie beim Aufruf aus seinen Tabellen; MEM zeigt den Rest). |
| 6  | DosAllocSeg     | BX = Größe, 0 = 64 KB → AX = Selektor |
| 7  | DosFreeSeg      | BX = Selektor                   |
| 8  | KbdCharIn       | → AX = Zeichen \| Scancode<<8   |
| 9  | KbdPeek         | wie 8, wartet nicht, 0 = nichts |
| 10 | VioWrtTTY       | BX = Text, CX = Länge           |
| 11 | VioCls          | –                               |
| 12 | DosExecPgm/DosExecPgmEnv | BX = Befehlszeile, CX = 0 warten / 1 eigene Sitzung / 2 nebenher in dieser Sitzung (Teil einer Pipe, behält die Konsole) / 3 `EXEC_DETACH` losgelöst: ohne Konsole – Eingabe von der Konsole wird NUL (Dateiende), KbdCharIn/MouOpen melden `FAPI_ERR_NOCON` (FFF3h), KbdPeek nichts; Kinder in derselben Sitzung erben es / 4 `EXEC_WINDOW` (s. FAPI 6Fh) / 5 `EXEC_REPLACE` wie `execve`: das neue Programm tritt an die Stelle des Aufrufers (Elternteil, Sitzung, Handles, Umgebung, Verzeichnis), der Aufrufer endet, kehrt nur mit Fehler zurück (gebunden unter MS-DOS: warten, dann mit dem Rückgabewert enden). Seit 6.6 mit \| `EXEC_PID` (100h) bei 1/2/3: Ergebnis `EXEC_PIDRET` (4000h) \| PID (Platz + 1, wie DosGetPID der OS/2-Schicht); bei 2/3 merkt sich der Kernel das Ende für `FAPI_CWAIT`. Seit 6.8 mit \| `EXEC_ENV` (200h): DX = eigene Umgebung für das Kind (`NAME=WERT\0…\0\0`, höchstens 1.024 Byte) |
| 13 | DosGetArgs      | BX = Puffer (81 Bytes)          |
| 14 | DosOpen         | BX = Pfad, CX = 0 lesen / 2 lesen+schreiben (`DosOpenRW`, Datei muss da sein), dazu `OPEN_DENY*` (Bits 4–6 wie INT 21h 3Dh, wirkt beim SMB-Server) → Handle |
| 15 | DosRead         | BX = Handle, CX = Puffer, DX = Länge → Bytes |
| 16 | DosClose        | BX = Handle                     |
| 17 | DosFindEntry    | BX = `struct fapi_dirent`, CX = Nummer, DX = Verzeichnis (0 = aktuelles); CX Bit 15 (`FIND_SNAME`): Puffer `struct fapi_dirent_s` mit 8.3-Namen; Bit 14 (`FIND_LNAME`, 6.8): lange Namen auch ohne Merker |
| 18 | KbdSetLayout    | BX = `.KBL`-Daten (Version 1: 278 Bytes CP437, Version 2: 728 Bytes Unicode), 0 = eingebaute → Anzahl Zeichen, die die aktive Codepage nicht hat / FAPI_ERROR |
| 19 | KbdGetLayout    | BX = Puffer (4 Bytes) für die Kennung |
| 20 | DosChDir        | BX = Pfad                       |
| 21 | DosQCurDir/DosQCurDirD | BX = Puffer (130 Bytes) → z. B. `C:\DOS`; CX Bit 15 (`CURDIR_LNAME`, 6.8): lange Namen auch ohne Merker, Puffer 263 Bytes |
| 22 | DosSelectDisk   | BX = Laufwerk (0 = A:)          |
| 23 | DosQCurDisk     | → AX = Laufwerk                 |
| 24 | DosCreate/DosAppend | BX = Pfad, CX = 0 / 1 anhängen, dazu `OPEN_DENY*` → Handle (legt an oder kürzt auf 0) |
| 25 | DosWrite        | BX = Handle, CX = Puffer, DX = Länge → Bytes |
| 26 | DosDelete       | BX = Pfad                       |
| 27 | DosMkDir        | BX = Pfad                       |
| 28 | DosRmDir        | BX = Pfad (muss leer sein)      |
| 29 | DosMove         | BX = alter, CX = neuer Pfad (gleiches Laufwerk) |
| 30 | DosFreeSpace/DosFreeSpaceKB/DosFreeSpaceGeo | BX = Laufwerk, CX = Puffer (4 Bytes) → freie Bytes (bei 4 GB gekappt); BX \| `FREESPACE_KB` (8000h, 6.3): 8 Bytes = Bytes, dann KB (bis 4 TB); BX \| `FREESPACE_GEO` (4000h, 6.8): 14 Bytes, dazu Cluster (4) und Sektoren je Cluster (2, 0 = kein FAT) |
| 31 | DosShutdown     | BX = 0 anhalten, 1 Neustart (kehrt nicht zurück) |
| 32 | DosSetSigHandler | BX = Weiche (0 = abmelden), CX = `SIG_BREAK` \| `SIG_SHUTDOWN` – in C: `DosSetSigHandler(fn, maske)`; BX = 0 mit CX = `SIG_IGNORE` \| `SIG_BREAK` (6.5): Strg+C ignorieren, die Taste kommt als gewöhnliche Taste an (GUI) |
| 33 | DosSigReturn (intern) | Handler fertig (macht die Weiche in `fapi.h`) |
| 34 | DosGetEnv/DosScanEnv | BX = Name, CX = Puffer, DX = Länge → Länge des Werts |
| 35 | DosSetEnv/DosSetEnvCaller | BX = `NAME=WERT` (leerer Wert löscht), CX = 1 (`ENV_CALLER`): in der Umgebung des Aufrufers |
| 36 | DosEnvEntry     | BX = Nummer, CX = Puffer, DX = Länge → n-ter Eintrag |
| 37 | DosGetDateTime  | BX = Puffer (4 Bytes): Datum, Uhrzeit im FAT-Format |
| 38 | DosDup2         | BX = Handle (FFFFh = Konsole), CX = Standard-Handle 0–2 |
| 39 | DosDup/DosDupHandle/DosInheritHandle | BX = Handle → neues Handle auf dasselbe; CX = `DUP_INHERIT`/`DUP_NOINHERIT` (`DosInheritHandle`, 6.8): stattdessen festlegen, ob Kinder BX unter derselben Nummer erben |
| 40 | DosPipe/DosMakePipe | BX = Puffer (2 Worte) → Lese-, Schreib-Handle |
| 41 | VioWrtStrAtt    | wie VioWrtStr, DX = Farbattribut |
| 42 | DosQHandType    | BX = Handle → 0 Datei, 1 Pipe, 2 Konsole, 3 Laufwerk |
| 43 | DosOpenDrive    | BX = Laufwerk, CX = 0 lesen / 1 exklusiv (Sperre) (+ 2 `DRV_OPEN_LBA`: DosSeek-Stelle in Sektoren, für über 4 GB) → Handle; Sektoren mit DosRead/DosWrite |
| 44 | DosSeek/DosChgFilePtr | BX = Handle, CX = Zeiger auf Position (4 Bytes), DX = 0 ab Anfang, 1 ab hier, 2 ab Ende (Abstand mit Vorzeichen, seit 21.12.2026); hinter dem Dateiende gilt das Ende, die neue Stelle steht danach dort |
| 47 | DosSetFInfo     | BX = Pfad, CX = struct fapi_finfo: Attribute und/oder Datum/Uhrzeit setzen |
| 48 | DosSetDateTime  | BX = Datum, Uhrzeit (FAT-Format) → Echtzeituhr stellen |
| 49 | DosLabel        | BX = Laufwerk, CX = Ausgabe (Bezeichnung, Seriennummer), DX = neue Bezeichnung oder 0 |
| 46 | DosQChildRC     | → Rückgabewert des zuletzt beendeten Kindes (255 = Ausnahme oder Strg+C); BX = 1: dazu Bit 8 = vom System abgebrochen |
| 45 | DosQFSInfo      | BX = Laufwerk, CX = Puffer: Dateisystem-Name, Sektoren, Sektorgröße, Flags; BX \| `QFS_HIDDEN` (100h, 6.7) auch für Laufwerke, die JOIN oder `MOUNT=` als Verzeichnis eingehängt hat, `QFS_NOPROBE` (200h, 6.7) ohne nach der Diskette zu sehen |
| 50 | VioSetMode      | BX = 1 Vollbild (alle Zeilen ohne Titel- und Statusleiste), 0 normal → Zeilenzahl; der normale Inhalt wird gesichert und am Ende wiederhergestellt; mit `VIOSM_KEEP` (2, 6.8) bleibt statt dessen der Inhalt des Vollbilds stehen |
| 51 | VioSetCurPos    | BX = Zeile << 8 \| Spalte (Zeile FFh = Cursor aus); BX = FFFEh fragt ab → Zeile << 8 \| Spalte, Bit 15 = aus (seit 21.12.2026) |
| 52 | KbdShift        | → Umschalttasten jetzt: 1 Umschalt, 2 Strg, 4 Alt, 8 AltGr |
| 53 | VioSetLines     | BX = Bildschirmzeilen der eigenen Sitzung: 25, 43, 50 (nur VGA), 0 = fragen → Zeilen; löscht den Bildschirm, nicht im Vollbild |
| 54 | VioGetRows      | → Zeilen, die das Programm beschreiben kann (normal Bildschirm − 2, Vollbild alle) |
| 55 | DosShutdownHold | nach SIG_SHUTDOWN: Herunterfahren aufhalten, weil das Programm den Benutzer fragt; Sitzung kommt nach vorn, der Kernel wartet bis zum Programmende (sonst 5 s) |
| 56 | MouOpen         | → Anzahl Maustasten (0 = keine Maus); Ereignisse für die eigene Sitzung an, Zeiger zunächst aus |
| 57 | MouReadEvent    | BX = Puffer (Tasten, Zeile, Spalte; mit MOU_XY zusätzlich x, y; seit 6.8 `wheel` = Rasten des Mausrads, > 0 abwärts), CX = MOU_WAIT (1) warten \| MOU_PEEK (8) nur nachsehen: neuestes Ereignis, bleibt in der Schlange \| MOU_XY (2) 8 statt 4 Byte \| MOU_TIME (4, 6.6) 10 Byte, dazu Takt beim Eintreffen (100 Hz, untere 16 Bit) → 0 Ereignis, 1 keins; Zeile/Spalte als Textzelle der Sitzung, Zeile FFh = Titel-/Statusleiste; x/y in Grafiksitzungen in Bildpunkten (12h 640×480, 13h 320×200), sonst Mickeys (8 je Spalte, 16 je Zeile) |
| 58 | MouShowPtr      | BX = 1 Mauszeiger zeigen (invertierte Zelle), 0 verbergen; seit 6.7 BX = 2 (`MOU_ACCEL`) Beschleunigung setzen (CX = Stufe 0–2 << 14 \| Schwelle 2 << 7 \| Schwelle 1, 0 = aus), BX = 3 (`MOU_ISFG`) nur fragen; seit 6.8 BX = 4 (`MOU_SETXY`) Zeiger nach CX/DX versetzen; alle liefern 1, wenn die Sitzung vorn ist |
| 59 | DosClipPut      | BX = Selektor (0 = eigenes Datensegment), CX = Offset, DX = Länge → gespeichert (bis 16 KB); Zwischenablage für alle Sitzungen |
| 60 | DosClipGet      | BX = Selektor (0 = eigenes), CX = Offset, DX = Platz → Länge des Inhalts |
| 61 | VioGetBuf       | → Selektor auf den Bildschirmpuffer der eigenen Sitzung (logischer Puffer wie bei OS/2 1.x; Zelle = Zeichen \| Attribut << 8, Zeile r ab r·160) |
| 62 | VioShowBuf      | BX = erste, CX = letzte Zeile: fertige Zeilen zeigen (Schreiben in den Puffer allein zeigt nichts) |
| 63 | VioSetGfx       | BX = 13h: VGA-Grafik 320×200×256, 12h: 640×480×16 (vier Ebenen), 58h (`VIO_MODEX`): Mode X 320×240×256 unverkettet mit zwei Seiten, 0 = zurück auf Text (nur VGA) |
| 64 | VioGetPhysBuf   | → Selektor auf das Bild (64 KB, Punkt x,y bei y·320+x); beim Sitzungswechsel sichert der Kernel Bild und Palette und biegt den Selektor in den Puffer um – das Programm zeichnet weiter |
| 65 | VioSetPal       | BX = erster Eintrag, CX = Anzahl, DX = Puffer (je R, G, B, 0–63) |
| 67 | DosDiskInfo (intern) | BX = Platte (0 = erste Festplatte), CX = Puffer: Sektoren, Sektorgröße, Treiber, Einheit, Zahl der Laufwerke darauf |
| 70 | DosFmtTrack (intern) | BX = Handle aus DosOpenDrive (Diskette, mit Sperre), CX = struct fapi_fmttrack (Zylinder, Kopf, Format als Sektorzahl 720/1440/2400/2880/5760) → 0, FAPI_ERR_WP, FAPI_ERROR |
| 74 | DosComCtl       | BX = COM 0–8 (ab 4 Treiber, 6.7) oder 10h+LPT 0–2, CX = struct fapi_comcfg (Teiler, LCR, Wiederholen – Bit 1: Lesen ohne Warten –, Status), DX = 1 einstellen / 0 abfragen / 2 (`COM_LINES`, 6.8) nur DTR, RTS, Break → 0, FAPI_ERROR, FAPI_ERR_INUSE (Port gehört einem Treiber), FAPI_ERR_DENIED (Einstellung kann der Anschluss nicht) |
| 73 | DosSysInfo      | BX = struct fapi_sysinfo, CX = 1 ohne BIOS-Namen (schneller): Prozessor (286/386+), Koprozessor, VGA, BIOS-Datum/-Modell/-Name, Video-BIOS-Name, COM/LPT-Ports, Speicher, Kernelgröße, freigegebene IRQs, Treiber, Diskettentypen |
| 71 | DosSubst (intern) | BX = Laufwerk, CX = Pfad oder 0 (aufheben) → 0, FAPI_ERROR, FAPI_ERR_INUSE |
| 72 | DosQSubst (intern) | BX = Laufwerk, CX = Puffer (130 Byte) → "C:\DOS" oder FAPI_ERROR |
| 75 | DosJoin (intern) | BX = Laufwerk, CX = leeres Verzeichnis (wird angelegt, wenn es fehlt) oder 0 (aufheben) → 0, FAPI_ERROR, FAPI_ERR_INUSE, FAPI_ERR_DENIED (nicht leer) |
| 76 | DosQJoin (intern) | BX = Laufwerk, CX = Puffer → "C:\CDROM" oder FAPI_ERROR |
| 77 | DosCacheInfo (intern) | BX = struct fapi_cacheinfo, CX = Größe (0 = 5.0) → Größe des Platten-Caches (KB), Frist für verzögertes Schreiben (s), Treffer/Fehltreffer, ungeschriebene Blöcke; ab CX = 18 Mindest-/Höchstgröße des dynamischen Caches |
| 79 | Aud*            | Ton (FAPI_AUDIO), BX = Unterfunktion: AudOpen (CX = struct fapi_audfmt: Rate, Kanäle, Bits; Bits | `AUD_SMALL` = kurzer Puffer, Abschnitte ~1/32 s statt 4 KB, `AUD_NOWAIT` = AudWrite wartet nie, was nicht passt, fällt weg – für DOS-Boxen), AudWrite (CX = Puffer, DX = Länge, wartet auf Platz), AudDrain, AudClose, AudMixer (CX = Regler, DX = 0–100 oder FFFFh), AudInfo (Name der Karte), AudCaps, FmOpen/FmWrite (OPL-Register direkt)/FmClose, MidiOpen/MidiWrite (rohe MIDI-Bytes)/MidiClose, AweCmd (AUD_AWE, CX = struct fapi_awecmd: SoundFont-Bank laden – Info, Zonen, Presets, Samples), Aufnahme (6.6, `AUDCAP_REC`): AudRecOpen (Format wie AudOpen), AudRead (CX = Puffer, DX = Länge → Bytes, wartet auf den ersten vollen Abschnitt), AudRecClose (→ verlorene Abschnitte) – einer zur Zeit, solange er aufnimmt, spielt niemand; MIDI-Eingang (6.8, `AUDCAP_MIDIIN`): AudMidiInOpen, AudMidiRead (CX = Puffer, DX = Länge → Bytes, wartet nie), AudMidiInClose (→ verlorene Bytes). Zu hören ist das Programm der Vordergrund-Sitzung, sonst das zuletzt geöffnete; die anderen laufen stumm im Echtzeittempo weiter |
| 80 | DosQTicks       | → Systemtakt (100 Hz), untere 16 Bit – Zeitmessung für Spieler und Spiele |
| 81 | DosBusInfo (intern) | BX = 0 PCI-Gerät / 1 Belegungsliste / 2 ISA-PnP-Gerät, CX = Nummer, DX = struct fapi_pcidev, fapi_res bzw. fapi_pnpdev → 0, FAPI_ERROR am Ende (MSD) |
| 83 | VioVesa         | BX = 0 (`VESA_MODE`): CX = n → n-ter brauchbare VESA-Modus mit linearem Bildspeicher (8/15/16/24/32 Bit, bis 16 MB Bild, bis 11.12.2026 3,4 MB) oder bei VBE 1.2 mit 64-KB-Fenster (ohne 24 Bit; `model` Bit 7 = `VESA_BANKED`; ab 6.6 meldet ein „16-Bit“-Modus mit 5 Bit Grün als 15) in `struct fapi_vesamode` bei DX (Nummer, Breite, Höhe, Byte je Zeile, Bit, Farbmodell, Bildspeicher der Karte, VBE-Version), Fehler hinter dem letzten; BX = 1 (`VESA_SET`): CX = Modusnummer einstellen (DX wie oben). Danach VioGetPhysBuf = 64-KB-Fenster aufs Bild, VioSetPlane(n) = n-ter 64-KB-Abschnitt, VioSetPal für 8 Bit, VioSetGfx(0) = zurück auf Text. Sitzungswechsel sichert das Bild, im Hintergrund zeichnet das Programm in den Puffer; BX = 2 (`VESA_SETNS`, 6.6): wie VESA_SET ohne Sicherung (kein Puffer fürs ganze Bild) – hinten scheitert VioSetPlane, das erste danach liefert 1 = alles neu zeichnen (die GUI) |
| 82 | DosNewSize      | BX = Handle (schreibend), CX = Zeiger auf neue Größe (4 Byte) → 0: kürzen oder mit Nullen verlängern (wie OS/2) |
| 85 | –               | in 6.0 frei (in 5.1/5.2 DosRBox, Kompatibilitätsbox) |
| 86 | DosGetCp / DosSetCp / DosCpList | BX = 0: Codepage der eigenen Sitzung → AX; BX = FFFFh, CX = Platz: vorbereitete Codepage aus `CODEPAGE=` (0 = Ende); sonst BX = Codepage der eigenen Sitzung einschalten (437 immer, sonst nur vorbereitete; steht die Sitzung vorn, lädt es den Zeichensatz; Dateinamen folgen) → 0 / FAPI_ERROR |
| 87 | DosEject        | BX = Laufwerk (0 = A:): Medium auswerfen (CD, ZIP, MO; Treiberbefehl `DRV_EJECT` = START STOP UNIT mit LoEj; USB-Stick: abgemeldet, Buchstabe frei) → FAPI_ERR_INUSE (Dateien offen), FAPI_ERR_DENIED (kein Wechseldatenträger oder Treiber kann es nicht) |
| 88 | DosLoadDriver / DosUnloadDriver / DosDrvInfo (intern) | BX = 0 (`DRVL_LOAD`): CX = „voller Pfad [Argumente]“, DX = 1 (`DRVL_IFS`) für ein IFS-Modul → Treiberplatz; neue Blockgeräte bekommen die nächsten freien Buchstaben, CDs nach einem IFS-Modul; FAPI_ERR_EXIST (schon geladen), FAPI_ERR_FULL (kein Platz), FAPI_ERR_NOTREADY (kein Gerät gefunden), FAPI_ERROR (Datei fehlt/kein Treiber). BX = 1 (`DRVL_INFO`): CX = Platz → `struct fapi_drvinfo` bei DX (Name, Art, Geräte, Laufwerke als Bitmaske), Fehler hinter dem letzten Platz. BX = 2 (`DRVL_UNLOAD`): CX = Name (mit oder ohne Endung) → 0, FAPI_ERR_INUSE (Dateien offen, aktuelles Laufwerk eines Programms, SUBST/JOIN, Ton offen), FAPI_ERR_DENIED (Startlaufwerk oder Treiber kennt `DRV_DEINIT` nicht), FAPI_ERROR (nicht geladen). BX = 3 (`DRVL_DDI`, 6.6): CX = Platz → `struct drv_info` (`include/drv.h`, 44 Byte: Klasse, Bus, Fähigkeiten, Beschreibung, Port, IRQ, DMA, PCI-Ort) bei DX, wie der Treiber sie auf `DRV_INFO` gemeldet hat; FAPI_ERR_NOTREADY (Treiber ohne `DRV_INFO`) – `docs/DDI.md`. BX = 4 (`DRVL_RESCAN`, 6.7, `DosRescanDisk`): CX = Platte (0 = erste) → Partitionstabelle neu einlesen; unveränderte Partitionen behalten ihren Buchstaben, neue bekommen freie, weggefallene werden abgemeldet; FAPI_ERR_INUSE (ein wegfallendes Laufwerk wird benutzt, dann bleibt alles beim Alten). BX = 5 (`DRVL_ASSIGN`, 6.7, `DosAssignDrive`): CX = Laufwerk einer Partition (0 = A:, auch verdeckt ab 26), DX = neuer Buchstabe (2 = C:) oder `ASSIGN_NONE` (FFh, kein Buchstabe) → 0, FAPI_ERR_EXIST (Buchstabe belegt), FAPI_ERR_FULL (schon drei ohne Buchstaben), FAPI_ERR_INUSE (Laufwerk wird benutzt), FAPI_ERROR (Wechselplatte, als Ordner eingehängt); gilt bis zum Neustart, dauerhaft mit `MOUNT=` |
| 89 | DosLoop (intern) | BX = 0 (`LOOP_ATTACH`): CX = Pfad der Datei, DX = Laufwerk (2 = C: … 25, 0 = nächster freier), dazu `LOOP_RO` (100h) = nur lesend → erstes Laufwerk; FAPI_ERR_INUSE (zum Schreiben offen), FAPI_ERR_EXIST (Buchstabe belegt), FAPI_ERR_FULL (kein Platz), FAPI_ERR_FRAG (FFF8h, über 8.188 Stücke), FAPI_ERR_DENIED (nicht auf FAT/CD, dynamische VHD), FAPI_ERR_NOTREADY (kein Dateisystem im Abbild). BX = 1 (`LOOP_DETACH`): CX = Laufwerk → 0, FAPI_ERR_INUSE. BX = 2 (`LOOP_INFO`): CX = Platz 0–7 → `struct fapi_loopinfo` bei DX (Laufwerke, Blöcke, Blockgröße, Stücke, Art – 1 ISO, 2 Abbild, 3 Platte, 4 VHD, 5 `LOOPK_DBL` DoubleSpace/DriveSpace, Bit 7 `LOOPK_RO` = nur lesend –, Laufwerk und Pfad der Datei). BX = 3 (`LOOP_BOOTLATE`): Auslagerungsdatei und LOOP= nachholen, die wegen einer Prüfung beim Start ausgelassen wurden (CMD /P nach AUTOCHECK) → 0, FAPI_ERROR (nichts ausgelassen) |
| 90 | DosKlog (intern) | Kernelmeldungen (`DMESG`): BX = Puffer, CX = Länge, DX = Stelle ab der ältesten → kopierte Bytes; CX = 0 → Länge des Protokolls (8 bis 32 KB, mindestens `KLOG_SIZE`); CX = 0, DX = `KLOG_SEQ` (6.8) → Zahl aller je geschriebenen Bytes, untere 16 Bit; CX = 0, DX = FFFFh → löschen. Steht am Zeilenanfang statt `[` das Byte 10h + n, ist n die Stufe |
| 91 | DosNet          | Netzwerk (6.2, `TCPIP.SYS`): BX = `NET_*`, CX = Parameterblock, DX = dessen Größe; ohne Stapel FAPI_ERR_NONET (FFF7h). `NET_IFINFO` (1): `struct fapi_netif` mit vorgegebener Karte → Name, MAC, Verbindung, Adressen (immer 16 Byte, IPv4 als ::ffff:a.b.c.d, mit Präfixlänge und Herkunft), Gateways, DNS, DHCP-Server und Lease, Zähler, Rechnername; FAPI_ERROR hinter der letzten Karte. `NET_PING` (2): `struct fapi_ping` (Ziel, Größe, Frist in ms, Folgenummer, TTL) → Laufzeit, TTL, Absender, ICMP-Typ/-Code; FAPI_ERR_TIMEOUT (FFF6h). `NET_DHCP` (3): `struct fapi_netcmd` (Karte, 0 erneuern, 1 freigeben) `NET_RESOLVE` (4): `struct fapi_resolve` (Name → bis 4 Adressen, TTL; Zahlenadressen direkt; Familie 0 = A, mit globaler IPv6-Adresse erst AAAA, `AF_INET`/`AF_INET6` nur A bzw. AAAA) → 0, FAPI_ERROR (unbekannt), FAPI_ERR_TIMEOUT. `NET_FWCTL` (5): `struct fapi_fwctl` – `FW_GET` (Zustand, Zähler, Regel idx), `FW_SET`, `FW_ADD` (`struct fapi_fwrule`: Programm, Protokoll, Ports, Netz/Präfix oder FWR_LOCAL → Nummer), `FW_DEL`, `FW_CLEAR`, `FW_LOG`. `NET_SOCKLIST` (6): `struct fapi_sockinfo` für Platz idx (Art, TCP-Zustand, Adressen, Ports, Programm, Pufferfüllung) → 0, FAPI_ERROR dahinter. `NET_HOSTNAME` (7, 6.3): `struct fapi_hostname` – Rechnername setzen (A-Z, 0-9, `-`, bis 31 Zeichen), eine gebundene DHCP-Adresse wird gleich erneuert (Option 12). `NET_STATS` (9, 6.10): `struct fapi_netstat` – Zähler `NST_*` seit dem Laden. `NET_TCPINFO` (10, 6.10): `struct fapi_tcpinfo` für Platz idx – Fenster, Laufzeit, Wiederholungen. `NET_SELECT` (1Eh): `struct fapi_select` (Anzahl bis 8, Frist in ms – 0 nur nachsehen, FFFFh ohne Frist –, je Eintrag Handle und gewünscht SEL_READ/SEL_WRITE) → Zahl der bereiten Einträge (0 = Frist um), in `ready` SEL_READ/SEL_WRITE/SEL_ERR; lauschende Sockets sind lesebereit, wenn eine Verbindung zum Annehmen wartet. Sockets wie BSD, Handles wie Dateien: `NET_SOCKET` (10h, `struct fapi_socket`: Familie AF_INET/AF_INET6, Art SOCK_DGRAM oder SOCK_STREAM) → Handle; `NET_BIND`/`CONNECT`/`LISTEN`/`ACCEPT` (ACCEPT → neues Handle)/`SEND`/`RECV`/`SENDTO`/`RECVFROM`/`SHUTDOWN`/`GETNAME`/`GETPEER`/`SETOPT`/`GETOPT` (11h–1Dh) mit `struct fapi_sockio` (Handle, Puffer, Länge, Merker, Frist in ms, `struct fapi_sockaddr` mit Länge/Familie wie sockaddr_in6, Port in Netzbytefolge); FAPI_ERR_AGAIN (FFF5h) nicht blockierend, FAPI_ERR_RESET (FFF4h). |
| 92 | DosRandom       | Entropie (6.3): BX = Puffer, CX = Länge (bis 34) → Pool des Kernels (8 Doppelworte, gemischt aus dem PIT-Zähler und Takt bei jedem Hardware-Interrupt außer dem Takt – Tastatur, Platten, Netz, Maus –, dahinter die Zahl der Ereignisse; seit 6.6 auch Zufall des Wirts über VIORNG.SYS) → Bytes; roh, vor Gebrauch hashen (`tls_random` in apps/tls.c) |
| 93 | DosUfs (intern) | Dateisystem in Ring 3 (6.3, NET USE): BX = UFS_REG (CX = Laufwerk + `\\Rechner\Freigabe`), UFS_GET (CX = Auftrag, DX = Datenpuffer 16 KB, wartet), UFS_PUT (Antwort), UFS_DEL (CX = Laufwerk, Dienst beenden), UFS_INFO (CX = Laufwerk, DX = Ziel), UFS_GETT (wie GET, höchstens rq.n Sekunden → UFSOP_IDLE); Laufwerk `UFS_LPT` (80h) + n = Drucker LPTn+1 (Aufträge UFSOP_WRITE/CLOSE je Handle); seit 6.10 UFSOP_SYNC, UFS_LAZY, UFS_LOST (Schreiben voraus) |
| 94 | DosFileLock     | Bereichssperre (6.3, wie OS/2 DosSetFileLocks): BX = Handle, CX = `struct fapi_lock` (Stelle, Länge, `LOCK_UNLOCK`/`LOCK_SHARED`) → 0, FAPI_ERR_LOCKED (FFF2h: von anderem gesperrt bzw. nicht gesperrt). Auf NET-USE-Laufwerken sperrt der Server (SMB2 LOCK), lokal immer 0. Lesen/Schreiben in einen fremd gesperrten Bereich meldet ebenfalls FAPI_ERR_LOCKED |
| 95 | DosJoystick     | Gameport (6.4): BX = `struct fapi_joy` → 0 (Tasten Bit 0–3 = gedrückt, vier Achsen in µs bis zum Ende der Messung, FFFFh = nicht angeschlossen), FAPI_ERROR ohne Gameport. Misst über den PIT, höchstens 3 ms mit gesperrten Interrupts (`\DEMO\JOYTEST [/1]`) |
| 96 | KbdRate         | Wiederholrate (6.4): BX = Byte für Tastaturbefehl F3h (Bit 0–4 Rate 0 = 30/s … 31 = 2/s, Bit 5–6 Verzögerung 250–1000 ms), FFFFh = nur abfragen → AX = bisheriger Wert (`MODE CON RATE=/DELAY=`) |
| 97 | DosBeep         | Ton am PC-Lautsprecher (6.4, wie OS/2): BX = Hz (37–32767), CX = Dauer in ms (auf 10 ms gerundet), wartet so lange (CMD `BEEP`) |
| 98 | VioSetTitle     | Titel der eigenen Sitzung in der Titelzeile (6.4, CMD `TITLE`): BX = Text (bis 40 Zeichen), 0 oder leer = wieder der Programmname |
| 99 | DosUniName (intern) | Unicode-Original eines Namens (6.3, BACKUP/RESTORE): BX = 0 lesen / 1 merken, CX = Pfadteil wie das Programm ihn sieht (Fremdes als `_`), DX = UTF-16 (bis 255 Zeichen + 0); Lesen liefert, was der Kernel diesem Task zuletzt zu dem Namen gab -> Zeichenzahl (0 = keins), Merken: legt der Task den Namen danach an, schreibt FAT das Original |
| 100 | DosGetResource | Ressource eines NE-Moduls (6.4, wie OS/2 1.x): BX = Modulkennung (0 = eigenes Programm, sonst von DosGetModHandle bzw. AX beim DLL-Start), CX = Typ, DX = Kennung (je als Zahl) -> neues Segment mit den Daten (DosFreeSeg gibt es frei), FFFFh = nicht da |
| 101 | DosGetModHandle | Kennung einer DLL des eigenen Programms (6.4): BX = Name ohne `.DLL` -> Kennung, 0 = nicht geladen |
| 102 | DosSegCtl (intern) | Segmente für einen Lader im Ring 3 (GUI): BX = 0 Datensegment CX wird Code (gleicher Selektor), 1 zurück zu Daten, 2 Größe ändern (CX = Segment, DX = Größe, Inhalt bleibt), 3 Handler für INT n aus dem Programm (CX:DX, Stapel: n, IP, CS, FLAGS), 4 Handler für #NP auf ein Segment mit P = 0 (CX:DX, Stapel: Selektor, IP des Befehls, CS, FLAGS – IRET wiederholt ihn), 5 Segment CX auf „nicht vorhanden“ (0/1 setzen P wieder), 6 Codesegment CX verwerfbar (der Kernel gibt es bei Speichermangel frei, der #NP-Handler lädt es neu), 7 `SEG_ALIAS` (CX = Selektor → neuer Alias-Eintrag), 8 `SEG_GETDESC`/9 `SEG_SETDESC` (CX = Selektor, DX = `struct fapi_segdesc`: Basis roh, Grenze, Zugriff; Setzen nur auf Alias-Einträgen, Bereich muss in eigenen Segmenten liegen), 10 `SEG_NEWSEL` (CX = Anzahl → Selektoren ohne Speicher), 11 `SEG_HUGE` (CX:DX = Größe → erster von n Selektoren im Abstand 8), 12 `SEG_XCPTHND` (DX = `struct fapi_xcpt_reg`: Handler und eigener Stapel für Ausnahmen aus Ring 3, die sonst den Prozess beenden; SS:SP zeigt dann auf `struct fapi_xcpt_info`, danach ist er aus – CX = 0 schaltet ab), 13 und 14 frei (bis 6.7 `SEG_SEL40`, `SEG_OS2ENV`), 15 `SEG_FRESH` (CX = eigenes Datensegment: Inhalt verwerfen, Seiten frei, beim nächsten Zugriff genullt; Zusage bleibt, seit 24.12.2026), 16 `SEG_PTRHND` (CX:DX = Handler der Oberfläche für den Mauszeiger, während ein Win16-Programm rechnet; Stapel: 0, IP, CS, FLAGS – seit 24.12.2026), 17 `SEG_W32WIN` (CX = Plätze zu 64 KB → flacher Code-, flacher Daten- und 16-Bit-Selektor eines Win32-Fensters, `docs/WIN32S.md`), 18 `SEG_W32MEM` (CX = flacher Datenselektor, DX = `struct fapi_w32mem`: Seiten darin belegen, freigeben, Zugriff ändern oder prüfen, seit 26.12.2026 mit `W32M_SEG` ein 16-Bit-Datenselektor darauf, `W32M_*`), 19 `SEG_GPHND` (CX:DX = Handler für #GP aus 16-Bit-Code, Stapel: Fehlercode, IP des Befehls, CS, FLAGS; CX = 1 aus dem Handler: nicht zuständig, seit 25.12.2026) und 20 `SEG_W32TICK` (CX:DX = 32-Bit-Adresse, 0 aus: rechnet der Prozess in 32-Bit-Code eines Fensters, macht der Takt höchstens 25-mal je Sekunde dort weiter; Stapel: EIP, CS, EFLAGS, zurück mit IRETD, seit 26.12.2026) |
| 103 | DosLoadModule/DosFreeModule/DosGetProcAddr/DosGetModName | DLLs zur Laufzeit (6.5, wie OS/2 1.x, auch für FX-Programme): BX = 0 laden (CX = Name, ohne Pfad gesucht im aktuellen Verzeichnis, Verzeichnis des NE-Programms, `\DOS\SYSTEM`, `\DOS`; DX = Wort für die Kennung; Start-Routinen laufen vor der Rückkehr, Fehler dort -> FFFBh), 1 freigeben (CX = Kennung, gezählt), 2 Einsprung (CX = `struct fapi_procaddr`: Ordinalzahl oder Name -> Selektor:Offset), 3 Pfad (CX = Kennung, DX = Puffer; Kennung 0 = das eigene Programm, bei NE seit 6.6, bei FX seit 6.10 – GUI.EXE lädt damit verworfene eigene Codesegmente nach) |
| 104 | DosCreateSem/DosOpenSem/DosCloseSem/DosSemSet/DosSemClear/DosSemWait/DosSemSetWait/DosSemRequest/DosMuxSemWait | Semaphoren (6.5, wie OS/2 1.x): BX = 0 anlegen, 1 öffnen (DX = `\SEM\name`), 2 schließen, 3 setzen, 4 freigeben, 5 warten, 6 setzen + warten, 7 nehmen (Besitzer mit Zähler; 1 = Vorbesitzer endete ohne Freigabe), 8 auf eine von bis zu 16 warten; CX = `struct fapi_sem` (Kennung, Frist in ms) bzw. `struct fapi_muxsem`. RAM-Semaphore = Fernzeiger auf ein Doppelwort im eigenen Speicher, Systemsemaphore = Kennung aus Anlegen/Öffnen (32 im System). Frist abgelaufen FFF6h, Signal steht an FFF1h |
| 105 | DosAllocShrSeg/DosGetShrSeg/DosGiveSeg | gemeinsame Segmente (6.5, wie OS/2 1.x): BX = 0 anlegen (CX = Größe, 0 = 64 KB; DX = `\SHAREMEM\name` oder 0 = ohne Namen), 1 holen (DX = Name), 2 einem anderen Task geben (CX = Selektor, DX = Task) -> Selektor (bei 2: der im anderen Task gilt). Jeder Task hat seinen eigenen Selektor, DosFreeSeg/Programmende gibt ihn ab, der letzte den Speicher; im System 32 mit Namen und (seit 6.10) 192 ohne |
| 107 | DosCreateThread/DosExitThread/DosSuspendThread/DosSuspendThreadReq/DosResumeThread/DosThreadSelf/DosThreadState | Threads (6.5, wie OS/2 1.x): BX = 0 anlegen (CX = `struct fapi_thread`: Einsprung, Stapel, DS) -> Nummer, 1 eigenen Thread beenden (der erste beendet den Prozess), 2 eigene Nummer, 3 Zustand (CX = Nummer), 4 anhalten, 5 fortsetzen, 6 (6.8) anhalten, sobald der laufende Aufruf fertig ist. Ein Thread belegt einen Taskplatz |
| 108 | DosCreateQueue/DosOpenQueue/DosCloseQueue/DosWriteQueue/DosReadQueue/DosPeekQueue/DosPurgeQueue/DosQueryQueue/DosQueue | Warteschlangen (6.5, wie OS/2 1.x): BX = 0 anlegen (DX = `\QUEUES\name`, `order` FIFO/LIFO/PRIORITY), 1 öffnen, 2 schließen (der Besitzer löscht sie), 3 schreiben (`request`, `len`, `data` als Fernzeiger, `prty` 0–15), 4 lesen (`elem` 0 = erster, sonst der von PEEK gezeigte; `ms` warten, 0 = nicht, FFFFFFFFh = ewig), 5 ansehen, 6 leeren, 7 Zahl der Einträge; CX = `struct fapi_queue`. Lesen und Leeren nur der Besitzer, höchstens 24 Schlangen (bis 6.6 16) zu 64 Einträgen |
| 109 | DosSetPrty/DosGetPrty | Prioritäten (6.5, wie OS/2 1.x): BX = 0 setzen (CX = `struct fapi_prty`: Bereich Prozess/Prozessbaum/Thread, Klasse 1 Leerlauf, 2 normal, 3 zeitkritisch, 0 = bleibt, Stufe ± 31, Kennung FFFFh = eigener Thread), 1 abfragen -> Klasse << 8 \| Stufe. DOS-Boxen bleiben normal |
| 110 | DosTimerAsync/DosTimerStart/DosTimerStop/DosTimer | Zeitgeber (6.5, wie OS/2 1.x): BX = 0 einmal, 1 regelmäßig, 2 anhalten; CX = `struct fapi_timer` (`ms`, `sem` = Systemsemaphore aus DosCreateSem, `ht` Kennung zurück). Bei Ablauf wird die Semaphore freigegeben; höchstens 16 Zeitgeber, sie enden mit dem Prozess |
| 111 | VioWin (6.6) (intern) | Textsitzung im Fenster der GUI: BX = 0 `VW_INFO` (DX = `struct fapi_viowin`: Zeilen, Cursor, Grafik, Fokus, Vollbild, Task, Titel), 1 `VW_GETBUF` -> Selektor auf den Textpuffer, 2 `VW_FOCUS` (CX = Sitzung \| 8000h: Tasten an die Sitzung, ohne: zurück, 7FFFh: von jeder Sitzung zurück an die GUI), 3 `VW_FULL` Vollbild, 4 `VW_FONT` (4096 Byte 8x16-Zeichensatz der Codepage nach DX), 5 `VW_MOUSE` (Maus im Fenster: CX = Sitzung \| Tasten << 8, DX = Zeile << 8 \| Spalte), 6 `VW_LINES` (6.8: DX = 43 oder 50 Zeilen, der Inhalt bleibt), 7 `VW_FRONT` (6.8: Sitzung des Aufrufers nach vorn), 8 `VW_OVER` (6.8: Sitzung des Aufrufers als Mischbild vor eine DOS-Box, CX = Task der Box \| 8000h an, ohne: aus), 9 `VW_GFX` (6.8: Grafik einer Box lesen, DX = `struct fapi_viogfx`), beide `docs/REELMAGIC.md`, 10 `VW_KEY` (6.9: Taste in die Sitzung, DX = Zeichen \| Scancode << 8, `VW_BREAK` = Strg+C, `FAPI_ERR_AGAIN` = voll), 11 `VW_SNAP` (6.9: Bildschirm am Stück, DX = `struct fapi_viosnap`), beide `docs/SSH-SERVER.md`, 12 `VW_GSTAT` (6.10: geänderte Seiten der Box-Grafik, DX = `struct fapi_viogst`, löscht die Merker), 13 `VW_GMOUSE` (6.10: wie `VW_MOUSE` für eine Box in Grafik, DX = `struct fapi_viogmou`, 640 x 200). Die Fernzeiger in `VW_GFX` und `VW_SNAP` müssen auf Speicher des Programms zeigen, sonst `FAPI_ERROR` (Prüfung `tests/box/gfxt.c`). Die Sitzung startet DosExecPgm mit `EXEC_WINDOW` (4, -> 8000h \| Sitzung); nur ihr Wirt darf sie bedienen |
| 112 | DosPower (6.6) | Energieverwaltung über APM (POWER.EXE): BX = 0 `PWR_QUERY` (CX = `struct fapi_power`, DX = Größe: Version, verbunden/aus/befolgt/Anforderung offen, Netz, Akku, Ladestand, Restminuten, Schlafphasen, Dauer der letzten, letztes BIOS-Ereignis, Treiber ohne Wiederaufnahme); 1 `PWR_STANDBY`, 2 `PWR_SUSPEND` → kehrt nach dem Aufwachen mit 0 zurück, FAPI_ERR_DENIED (kein APM, `APM=OFF`), FAPI_ERR_NOTREADY (BIOS lehnt ab), FAPI_ERR_INUSE; 3 `PWR_EVENTS` (CX = 1/0) Anforderungen des BIOS befolgen/abweisen |
| 113 | DosDevIOCtl (6.6) | Anforderung an einen geladenen Treiber (wie DosDevIOCtl in OS/2): BX = `struct fapi_devioctl` (Treibername wie `VIOSER.SYS`, Endung darf fehlen; `fn`, `len`, `buf` = Puffer im eigenen DS) → der Treiber bekommt `DRV_IOCTL` (10) mit `struct drv_ioc`, `len` kommt zurück; FAPI_ERR_NOTREADY (Treiber: nicht bereit), FAPI_ERROR (kein solcher Treiber, IFS-Modul, Befehl unbekannt). Erster Nutzer: VIOSER.SYS (`VSER_*` in `fapi_abi.h`), dazu VIOBAL.SYS und die Grafik-DDI: Name `DISPLAY$` = der mit `DH_GFXREG` angemeldete Grafiktreiber (MGA.SYS, W32.SYS, CIRRUS.SYS; `DDI_*`, früher `MGA_*`, `docs/DDI.md`) |
| 114 | DosCdAudio (6.6) | CD-Audio (`FAPI_CDAUDIO`): BX = Laufwerk, CX = `CDA_TOC` 0 / `CDA_PLAY` 1 (a = erster Block, b = Ende ausschließlich) / `CDA_PAUSE` 2 / `CDA_RESUME` 3 / `CDA_STOP` 4 / `CDA_STATUS` 5 / `CDA_CLOSE` 6 (Lade einziehen), DX = `struct fapi_cdaudio` (a, b, Länge, Puffer im DS); TOC = Antwort von READ TOC (Format 0, LBA, Länge aus den Spuren), STATUS = 16 Byte Unterkanal Q (Byte 1 Audiozustand 11h spielt, 12h Pause, 13h fertig, Byte 6 Spur, 8–11 absolute, 12–15 relative Stelle) → 0, FAPI_ERR_NOTREADY (keine CD), FAPI_ERR_DENIED (kein CD-Laufwerk oder Treiber ohne `DRV_CDAUDIO`) |
| 115 | NetBIOS-Brücke (6.6) (intern) | `FAPI_NBQ` 73h, nur für den Dienst `NETBIOS.EXE`: BX = `NBQ_REG` 1 (anmelden, ein Prozess) / `NBQ_GET` 2 (nächsten Auftrag holen, wartet `timeout` ms ohne Kernelsperre; `NBQF_GONE` = Box beendet) / `NBQ_XFER` 3 (`len` Byte Box-Speicher bei `lin` <-> DX:`off`, `dir` 1 = in die Box) / `NBQ_DONE` 4 (NCB zurück in die Box, wartende Box läuft weiter) / `NBQ_DEL` 5, CX = `struct fapi_nbq` (Auftrag, Box, NCB-Kopie 64 Byte) → 0, FAPI_ERR_INUSE, FAPI_ERR_TIMEOUT, FAPI_ERR_INTR. Box-Seite: Modul ruft `VS_NBQ` (`NBQ_POST` mit BX für POST/`NBQ_WAIT`/`NBQ_GONE`/`NBQ_PROG`), `docs/NETBIOS-BOX.md` |
| 116 | DosQFileInfo/DosSetFileInfo (6.7) | `FAPI_FHINFO` 74h, Datei-Info über das Handle (wie OS/2): BX = Handle, CX = `struct fapi_fhinfo` (`mask`, `attr`, `date`, `time` im FAT-Format, `size`), DX = 0 abfragen (Datum aus dem Verzeichnis bzw. das schon gesetzte, jetzige Größe) / 1 setzen (`mask` 1 Attribut, 2 Datum/Uhrzeit; das Dateisystem trägt es beim Schließen ein) → 0, FAPI_ERROR (kein Datei-Handle) |
| 117 | DosCWait (6.7) | `FAPI_CWAIT` 75h, auf ein Kind warten (wie OS/2): BX = `struct fapi_cwait` (`pid` 0 = irgendeins, sonst PID; zurück `pid` und `rcab` = Rückgabewert, Bit 8 vom System abgebrochen), CX = 0 warten / `CW_NOWAIT` 1 → 0, FAPI_ERR_AGAIN (läuft noch), FAPI_ERR_INTR, FAPI_ERROR (kein solches Kind). Nur Kinder aus `DosExecPgm` mit `EXEC_BG`/`EXEC_DETACH` \| `EXEC_PID`; ohne Kernelsperre |
| 118 | DosHardLink/DosSymLink/DosReadLink/DosLinkCaps (6.8) | `FAPI_LINK` 76h, Links auf ext2/ext3: BX = `LNK_HARD` 1 (CX = vorhandene Datei, DX = neuer Name) / `LNK_SYM` 2 (CX = Ziel, relativ zum Ort des Links oder absolut auf demselben Laufwerk, DX = neuer Name) / `LNK_READ` 3 (CX = Link, DX = Puffer `FAPI_PATHLEN` → Ziel) / `LNK_CAPS` 4 (CX = Pfad → Bits `LNKC_HARD` 1, `LNKC_SYM` 2: was sich dort anlegen lässt). DosFindEntry meldet Links mit `DIRA_LINK` (40h). Einzelheiten `docs/EXT-SCHREIBEN.md` „Links“ |
| 119 | DosBufReset (6.8) | `FAPI_BUFRESET` 77h, Geschriebenes auf den Datenträger (wie OS/2): BX = Handle oder `BUFR_ALL` FFFFh (alle Dateien des Programms) → 0, FAPI_ERR_WRITE (FFF0h: seit dem Öffnen oder der letzten Meldung ging etwas verloren), FAPI_ERROR (kein Handle). BX = `BUFR_COUNT` FFFEh: alles schreiben → Zähler aller Schreibfehler, für Dateien, die schon geschlossen sind (vorher und nachher fragen, so macht es XCOPY). BX = `BUFR_LAST` FFFDh (Oberfläche): ohne zu schreiben → Laufwerk + 1 des letzten Schreibfehlers, 0 = keiner. DosWrite und DosClose melden FAPI_ERR_WRITE ebenso, `docs/KERNEL.md` „Schreibfehler“ |
| 120 | DosSetFilePtrL (6.10) | `FAPI_SEEKL` 78h, wie DosSeek mit 64 Bit: BX = Handle, CX = zwei `unsigned long` (unten, oben), DX = 0 ab Anfang, 1 ab hier, 2 ab Ende (Abstand mit Vorzeichen); die neue Stelle steht danach dort, hinter dem Ende das Ende. DosRead liest ab dort und zählt über 4 GB weiter. Dateien über 4 GB kennt nur das Netzlaufwerk, nur lesend (DosWrite → FAPI_ERR_FULL); nennt ein Dateisystem die echte Größe nicht → FAPI_ERROR |
| 106 | DosMakeNmPipe/DosConnectNmPipe/DosDisConnectNmPipe/DosPeekNmPipe/DosWaitNmPipe/DosTransactNmPipe/DosCallNmPipe/DosQNmPipeState | Named Pipes (6.5, wie OS/2 1.x): BX = 0 Instanz anlegen (CX = `\PIPE\name`, DX = 1 Nachrichtenbetrieb) -> Handle, 1 auf einen Kunden warten, 2 Kunden abhängen, 3 nachsehen (DX = `struct fapi_nppeek`: Daten, Füllstand, Zustand), 4 warten, bis eine Instanz lauscht (DX = Zeiger auf Frist in ms), 5 Nachricht hin und Antwort zurück (DX = `struct fapi_nptrans`), 6 dasselbe mit Öffnen und Schließen (CX = Name, DX = `struct fapi_npcall`), 7 (6.8) Betriebsart setzen und alles über die Instanz abfragen (DX = `struct fapi_npstate`: nicht warten, Nachrichten als Bytestrom lesen, Vorgabefrist, Seite, Instanzen, Zustand). Seit 6.8 bei 0 außerdem DX \| 2 nur zum Diener, \| 4 nur zum Kunden, Bits 8–15 Höchstzahl der Instanzen. Der Kunde öffnet den Namen mit DosOpen; Lesen, Schreiben, Schließen wie bei Dateien. 8 Instanzen, 2 KB je Richtung |
| 84 | DosProc         | BX = 0 (`PROC_INFO`): CX = Tasknummer → `struct fapi_proc` bei DX (Zustand, Art FAPI/DOS-Box/ruhende Box, Sitzung, Aufrufer, Merker eigener/geschützt, Größe, Name, Anfang der Befehlszeile), Fehler hinter dem letzten Platz; BX = 1 (`PROC_KILL`): Task CX beenden (Rückgabewert 255 wie Strg+C) → FAPI_ERR_DENIED für den eigenen Task, seine Aufrufer und die Shell der ersten Sitzung BX = 3 (`PROC_INFO3`, 6.5/5.6, MEM /C): wie PROC_INFO2, dahinter `code_kb`, `data_kb`, `alloc_kb`, `nseg` und `shared` (mit wie vielen Tasks der Code geteilt ist) aus der LDT des Programms, bei einer DOS-Box ihre Seiten im Speicher in `alloc_kb` und `kb` (6.9); BX = 6 (`PROC_FILES`, 6.8, LSOF): CX = Prozess oder FFFFh (alle, zuletzt der Kernel), DX = `struct fapi_ofile`, `next` anfangs 0: je Aufruf ein offenes Handle oder aktuelles Verzeichnis, Fehler hinter dem letzten |
| 78 | VioSetAnsi      | BX = 1 an, 0 aus, 2 abfragen → bisheriger Zustand; ANSI-Folgen (ESC[…H/f/A–D/s/u/J/K/m) in der TTY-Ausgabe der eigenen Sitzung, wie OS/2 |
| 68 | DosOpenDisk (intern) | BX = Platte, CX = DRV_OPEN_* → Handle auf die ganze Platte ab Sektor 0 (für FDISK); mit Sperre nur, wenn darauf nichts offen ist; `DRV_OPEN_LBA \| DRV_OPEN_TABLE` (8, 6.7): ohne Sperre, schreibt nur Sektoren außerhalb der eingehängten Laufwerke (Partitionstabellen, freier Platz) oder in selbst gesperrten |
| 66 | VioSetPlane     | VESA (VioVesa): BX = 64-KB-Abschnitt des Bildes, den das Fenster aus VioGetPhysBuf zeigt. Modus 12h: BX = Ebene 0–3 (Farbbit) zum Schreiben und Lesen; Mode X: Ebene x & 3, Punkt bei Seite + y·80 + x/4 (Seite 0 bei 0, Seite 1 bei 19200); im Hintergrund zeigt der Selektor auf die Ebene im Puffer. Ab 6.6: BX = 100h (`VIOPL_DIRECT`, `VioDirect`), CX = `struct fapi_gdir` – Direktzeichnen in 12h: vorn gehören dem Programm die Register 3C4h/3C5h/3CEh/3CFh und der ganze Bildspeicher, hinten wartet ein Portzugriff, bis die Sitzung vorn ist; `busy`/`lost`/`gen` wie in `fapi_abi.h` (die GUI zeichnet damit ohne Schattenbild) |
| 69 | VioSetPage      | Mode X: BX = sichtbare Seite 0/1; im Vordergrund wartet der Aufruf auf den Strahlrücklauf, danach kann das Programm in die andere Seite zeichnen |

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
(`C:\DOS;C:\` mit dem Startlaufwerk) und alles, was die `CONFIG.SYS` mit `SET` festlegt.

Fehler sind Werte ab FFF0h: FFFFh nicht gefunden/unzulässig, FFFEh
schreibgeschützt, FFFDh voll, FFFCh existiert schon, FFFBh Zugriff
verweigert (Attribut, Verzeichnis nicht leer), FFFAh in Benutzung (offene
Datei, aktuelles Verzeichnis eines Programms).

### OS/2-Namen (6.7)

Die FAPI bleibt bei Nummern, Registern und Ergebnis in AX; sie rückt nur
sanft an die Family API von OS/2 1.x heran (Entscheidung des Nutzers,
21.12.2026, Bericht „FAPI und OS/2-Family-API: Abgleich“). Regeln:

- **Neue FAPI-Aufrufe** bekommen den OS/2-Namen und, wo es geht, die
  Bedeutung und Reihenfolge der Parameter von OS/2 1.x (so schon
  Semaphoren, Threads, Warteschlangen, Module, Named Pipes, seit 6.7
  `FAPI_FHINFO` und `FAPI_CWAIT`). Nummern nur hinten anhängen.
- **Fehler**: `FAPI_OS2ERR(r, allg)` in `include/fapi_abi.h` bildet die
  FAPI-Fehler auf OS/2-Nummern ab (eine Tabelle für die OS/2-1.x-Schicht
  und `apps/fapios2.h`).
- **`apps/fapios2.h`**: OS/2-Signaturen als kleine Funktionen über die
  vorhandenen Nummern, nur für Programme, die sie einbinden
  (`DosChgFilePtr`, `DosMakePipe`, `DosDupHandle`, `DosScanEnv`,
  `DosQFileInfo`/`DosSetFileInfo` Stufe 1, `DosCWait`, dazu
  `DosReadFar`/`DosWriteFar` für ferne Puffer und Längen über 7FFFh –
  die FAPI nimmt Puffer relativ zu DS, die Hülle setzt DS für den Aufruf
  auf das Segment des Puffers). Wo ein FAPI-Name schon etwas anderes
  bedeutet, bleibt die FAPI-Form; die OS/2-Form gibt es dann nur über die
  OS/2-1.x-Schicht (`docs/OS2-1X.md`). Test: `\DEMO\OS2NTEST.EXE`.

| FAPI | OS/2 1.x | Unterschied |
|---|---|---|
| `DosOpen(name)`, `DosCreate`, `DosAppend` | `DosOpen` (8 Parameter) | drei Aufrufe statt einem |
| `DosRead`/`DosWrite` | gleich | Puffer relativ zu DS, höchstens 7FFFh (`DosReadFar`/`DosWriteFar`) |
| `DosSeek` | `DosChgFilePtr` | Hülle in `fapios2.h` |
| `DosFileLock` | `DosFileLocks` | ein Bereich je Aufruf |
| `DosFindEntry` | `DosFindFirst`/`Next`/`Close` | Index statt Suchhandle |
| `DosSetFInfo` (Pfad), `FAPI_FHINFO` | `DosSetPathInfo`, `DosQ/SetFileInfo` | FAT-Datum statt Strukturen |
| `DosGetArgs` | `DosGetEnv` (Befehlszeile) | eigener Aufruf |
| `DosGetEnv(name, …)` | `DosScanEnv` | **gleicher Name, andere Bedeutung** – Hülle `DosScanEnv` |
| `DosPipe` | `DosMakePipe` | Hülle in `fapios2.h` |
| `DosDup`/`DosDup2` | `DosDupHandle` | Hülle in `fapios2.h` |
| `DosExecPgm` + `DosQChildRC` | `DosExecPgm` (`RESULTCODES`), `DosCWait` | PID über `EXEC_PID`, `FAPI_CWAIT` |
| `DosSetSigHandler(fn, mask)` | `DosSetSigHandler` je Signal | eine Weiche für alle Signale |
| `FAPI_SEM`/`THREAD`/`MODULE`/`QUEUE`/`SHRSEG`/`NPIPE`/`TIMER` | `DosSem*`, `DosCreateThread`, `DosLoadModule`, `DosCreateQueue`, `DosAllocShrSeg`, `DosMakeNmPipe`, `DosTimer*` | Unterfunktionen statt eigener Einsprünge, Bedeutung wie OS/2 |
| `VioWrtStr`/`VioWrtStrAtt`, `VioCls` | `VioWrtCharStr`/`…Att`, `VioScrollUp` | gekürzt, kein VIO-Handle |
| `VioSetMode(0/1)`, `VioSetLines` | `VioSetMode` mit `VIOMODEINFO` | Schalter statt Struktur |
| `KbdCharIn`, `MouReadEvent` | gleich, mit `KBDKEYINFO`/`MOUEVENTINFO` | Ergebnis in Registern |

### Native API (6.7, Stufen N0–N4, Regel N5)

Die Subsysteme – OS/2-1.x-Schicht (`os2/`), DOS-Box (`kernel/dem.c`,
`redir.c`) und Win16/GUI (`gui/`) – nennen Kernelaufrufe nicht mehr als
`FAPI_*`, sondern über die neutralen Namen aus `include/natapi.h`
(21.12.2026, Entscheidung des Nutzers, Konzept `docs/NATIVE-API-6X.md`).
Die Namen sind nur zweite Namen der FAPI-Nummern – keine neue
Schnittstelle, kein Byte Code; alle Programme, DLLs, GUI.EXE und der
Kernel sind bis auf den Versionstext bytegleich gebaut.

- **Klassen** jedes der 117 FAPI-Aufrufe stehen in `natapi.h`: **N**
  nativ (`NK_OPEN`, `NK_THREAD` …), **D** Dienst (`NKD_VIOWRTSTR`,
  `NKD_AUDIO` … – Konsole, Grafik, Ton, Netz), **H** Haus (Umgebung,
  aktuelles Laufwerk/Verzeichnis) und **V** Verwaltung (Treiber,
  Laufwerke, Energie) bleiben `FAPI_*`. Fehler heißen `NK_E_*`,
  `NK_ERROR`, `NK_FAILED(r)`; `include/fapi_err.h` setzt sie je
  Subsystem um.
- **Neue FAPI-Aufrufe** entstehen neutral, als Klasse N ohne Subsystem-
  Wissen im Kernel (Regel N5, Entscheidung des Nutzers, 21.12.2026; N6
  `NkWaitMulti` ist nur vorgemerkt), und bekommen in `natapi.h` eine
  Klasse, sonst bricht
  der Bau ab (`tools/nkcheck.py` in build.sh). Die Prüfung bricht auch
  ab, wenn ein Subsystem einen N- oder D-Aufruf oder einen Fehler als
  `FAPI_*` schreibt.
- `tools/nkcheck.py -v` listet, welche H- und V-Aufrufe jedes Subsystem
  noch braucht (direkt oder über die Makros aus `apps/fapi.h`) – die
  Liste dessen, was es in 7.x selbst halten oder über die
  Verwaltungsschnittstelle tun muss.

## Gerätetreiber

Dateisystem-Module (`IFS=`) sind gleich aufgebaut, melden bei der
Initialisierung ihre Medienklassen und werden danach mit `struct ifs_req`
aufgerufen (`include/ifsmod.h`); Blöcke lesen sie über DevHlp `DH_BLKREAD`.

Module der DOS-Box (6.3, Entwurf `docs/VDD.md`, wie die VDDs von OS/2
2.0): ein Treiber (`.SYS` wie bei OS/2: `VCOM.SYS`, `VSB.SYS`) meldet sich mit `DH_VDDREG` (`include/vdd.h`)
für Ports und Interrupts der Box an, die der Kernel nicht selbst
nachbildet, und bekommt Ereignisse (Box angelegt, beendet, geparkt);
Dienste über `DH_VDDSVC` (Speicher der Box lesen, FAPI im Namen der
Box). PIC, Zeitgeber, CMOS, Tastatur und BIOS-Grundlage bleiben im
Kernel. Erstes Modul: `VCOM.SYS` – COM1–4 und LPT1–3 der Box (Register,
INT 14h/17h), Ausgabe über COMn/LPTn; `DEVICE=VCOM.SYS`, entladbar.
Zweites: `VSB.SYS` – der Ton der Box (Sound Blaster bis SB16 an 220h mit
DMA 1/5 und IRQ 5/7, Mixer, AdLib/OPL, MPU-401, EMU8000 der AWE),
Ausgabe über SB16.SYS; `DEVICE=VSB.SYS`, ohne das Modul hat die Box keine
Sound Blaster. Dafür meldet ein Modul virtuelle IRQ-Leitungen, einen
Takt-Rückruf, Ports in der I/O-Bitmap und Hardware, die es der Box vorn
gibt (`VS_IRQ`, `VS_TICK`, `VS_IOPERM`, `VS_FGRES`, `VS_AUD`).
Drittes: `VEMS.SYS` – EMS 4.0 der Box (INT 67h, Verwaltung im Modul,
Seiten über `VS_PGALLOC`/`VS_MAP`/`VS_COPY` wie VDHAllocPages/
VDHMapPages bei OS/2); den Seitenrahmen wählt weiter der Kernel.
Viertes: `VMOUSE.SYS` – der Maustreiber der Box (INT 33h und INT 15h
C2xxh, Position,
Grenzen und Zähler im Modul, Maus der Sitzung über `VS_MOUSE`); den
Ereignis-Rückruf stellt der Kernel zu (`VS_CBARM` wie VDHPushFarCall bei
OS/2: das Modul setzt Segment:Offset, der Kernel fragt mit `VDD_CBQ` nach,
ob etwas ansteht – im V86-Modus, aus dem Takt und für DPMI-Programme im
PM; mit `a3` = 1 als Rückruf des PS/2-BIOS mit vier Worten auf dem
Stapel). Module gleichzeitig (`NVDD`): 8.
Als Zusatzpaket (`rmagic/`, 6.8): `VRMAGIC.SYS` mit `FMPDRV.EXE` und dem
Spieler `RMAGIC.EXE` – die MPEG-Karte ReelMagic für DOS-Spiele, Film und Ton
in Software, ab etwa Pentium II flüssig (`docs/REELMAGIC.md`).
Grafikmodule `VEGA.SYS`/`VCGA.SYS` (nur auf EGA- bzw. CGA-Karten): Ports
der Box mit Rohgrafik bleiben gesperrt und gehen ans Modul, das die
Register mitschreibt (`VDDF_VEGA`/`VDDF_VCGA`, Ereignisse VSAVE/VREST,
`VS_VREGS`). Treiberplätze (`NDRV`): 24 (seit 25.12.2026, davor 16, in 6.3: 12), CONFIG.SYS bis 8 KB, seit 14.12.2026 bis 16 KB (darüber Meldung „größer als 16 KB – übergangen“; CONTROL, CONVERT und SETUP schreiben eine zu große Datei nicht mehr abgeschnitten zurück).

Befehle: `DRV_INIT`, `DRV_READ`, `DRV_WRITE` (je ein Block über den
DMA-Puffer; meldet der Treiber beim INIT in `count` neben der
Höchstzahl je READ (Bits 0–5) das Bit `DRV_CNT_WMULTI` (40h, seit 6.6),
nimmt WRITE ebenso `count` Blöcke – IDE.SYS und AHA154X.SYS; die
Auslagerung schreibt dann eine Seite in einem Auftrag, der Platten-Cache
seit 6.7 bis 16 Sektoren, seit 6.10 bis 64 (32 KB, ab 16 MB RAM), wenn der
Treiber `DRV_BIGCNT` in `lba` meldet: MPTSCSI, PVSCSI, MEGASAS, NVME, VIOSCSI,
VIOBLK, AHCI, IDE, AHA154X, AIC7XXX, BUSLOGIC, NCR8XX, USBSTOR; auf Wechselplatten schreibt FAT
sofort, aber ebenso am Stück; mit `DRV_CNT_CDRUN`, 80h, liest der Kernel CDs zu
32 KB je Befehl – IDE, AIC7XXX, seit 6.7 AHA154X) und `DRV_FLUSH` (Schreib-Cache der Platten leeren: IDE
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
weiter; die Interruptroutine weckt ihn), `DH_DMABUF` (Puffer für ISA-DMA),
`DH_KSEG` (gewöhnliches Kernelsegment bis 64 KB, z. B. für Tabellen),
`DH_PHYSMAP` (Geräteregister im Speicher – PCI-MMIO, auch über 2 GB – als
Selektor einblenden, ungecacht; z. B. AHCI), `DH_KLOG` (Text nur ins DMESG, auch aus der Interruptroutine), `DH_ENTROPY` (6.6: Bytes in den Pool von DosRandom mischen, VIORNG.SYS), `DH_PAGES` (6.6: einzelne Seiten holen/zurückgeben, Speicherstand; VIOBAL.SYS; 6.9: beschreiben, AWE64D.SYS), `DH_GFXFG` (6.6: Sitzung + 1, wenn die des Aufrufers vorn ist und ihr Grafikbild auf der Karte steht, sonst 0; mit BX = 1 die Sitzung + 1 immer; MGA.SYS), `DH_GFXREG` (6.6: Grafiktreiber an-/abmelden; er bekommt dann `DRV_GFX` bei jedem Wechsel des VESA-Bilds, MGA.SYS), `DH_TZ` (6.6: Wert von `TZ` aus der Umgebung des Aufrufers in den Puffer BX, Größe CX -> Länge; EXT.IFS), `DH_BLKSYNC` (6.6: Blockcache auf die Platte, Schranke fürs Journal; BX = 1 nur vergessen, welcher Sektor im DMA-Puffer steht), `DH_GFXMODE` (6.6: Grafiktreiber meldet bis zu 4 eigene VESA-Modi an, `struct gfx_xmode` mit Grundmodus des BIOS; Programme sehen sie als Modus 3E00h + i hinter denen des BIOS, der Kernel schaltet den Grundmodus ein, `DRV_GFX` meldet die Nummer; MGA.SYS: 1152×864), `DH_VERSION` (6.7: Version des Kernels bzw. der Treiberschnittstelle, `DHV_KERNEL`/`DHV_DDI`; ältere Kernel antworten FFFFh).
Dazu: `DH_BLKWRITE` (6.6: Block eines anderen Geräts schreiben, für
IFS-Module), `DH_CPTAB`/`DH_UNINOTE` (Codepage-Tabelle und verlustbehaftete
Namen, IFS-Module), `DH_MOUREG`/`DH_MOUEVENT`/`DH_MOUEVENT2` (Maus an-/abmelden, Ereignis, mit Rad
melden), `DH_KBDLOCK` (Tastatur-IRQ sperren, solange der Maustreiber mit
dem Controller spricht), `DH_AUDREG` (Audiogerät anmelden), `DH_FPUEMU`
(x87-Emulator) und seit 21.12.2026 für USB (`docs/USB.md`) `DH_IDCREG`/
`DH_ATTACHDD` (Aufrufe zwischen Treibern), `DH_POLL` (Nachlauf für
Treiber) und `DH_KBDEVENT` (Tastatur, die nicht am 8042 hängt), seit
23.12.2026 `DH_COMREG` (serielle Anschlüsse COM5–9 an-/abmelden,
`include/comddi.h`, `docs/DDI.md`), seit 24.12.2026 `DH_CDDA`
(Spurverzeichnis und Audiorahmen einer CD lesen, ISO9660.IFS), seit 6.8
`DH_PHYSFREE` (Eingeblendetes wieder ausblenden, NCR5380.SYS). Die
übrigen stehen unten bei Netz, Box-Modulen und Busdiensten; maßgeblich ist
`include/drv.h`.

Netzwerk (6.2, `include/net.h`): eine Karte meldet sich mit `DH_NETREG`
(MAC, MTU, Merkmale, ferne Einsprünge für Senden und Steuerung), der
Stapel mit `DH_NETPROTO`. Der Kernel kennt keine Protokolle und
vermittelt nur: im IRQ holt die Karte mit `DH_NETRX` einen Platz im
Empfangsring des Stapels, kopiert den Rahmen einmal dorthin und meldet
ihn mit `DH_NETRXDONE`; die Protokollarbeit macht ein Nachlauf, den der
Scheduler ruft (antwortet auch, wenn kein Programm das Netz benutzt).
Gesendet wird über `DH_NETSEND` direkt in den Sendepuffer der Karte.
Seit 6.6 (18.12.2026) kann sich ein zweiter Abnehmer mit `DH_NETTAP`
(43, `struct net_tap`) an eine Karte hängen: `VNE2000.SYS`, die
virtuelle NE2000 der DOS-Boxen (300h, IRQ 3, eigene MAC je Box). Der
Kernel verteilt nach der Zieladresse zwischen AT-DOS und den Boxen, die
Karte läuft dafür im Promiscuous-Modus; Rahmen zwischen AT-DOS und den
Boxen gehen direkt, ohne Karte. In der Box laufen Packet Driver
(NE2000.COM) und MS Network Client 3.0 mit DOS TCP/IP gegen Samba – im
eigenen Box-Kern ATDOSCM wie unter MS-DOS 6.22 (QEMU, 86Box n386;
`docs/DOSBOX.md` „Netzwerkkarte in der Box“).
NetBIOS (INT 5Ch) in jeder Box ohne MS Client: Box-Modul
`VNETBIOS.SYS` (`drivers/vnetbios.c`, Diskette 5, 21.12.2026, Konzept
`docs/NETBIOS-BOX.md`). Stufe N2a: Erkennung (ungültiger Befehl 7Fh ->
03h; Vektor EF00:1170 statt im BIOS-Segment, sonst hält Microsofts
Erkennung wie MSD es für „kein NetBIOS“), RESET, ADAPTER STATUS des
eigenen Adapters, ADD/ADD GROUP/DELETE NAME im Namenstisch der Box,
SESSION STATUS, CANCEL, UNLINK. Stufe N2b: Dienst `NETBIOS.EXE`
(`apps/task_netbios.c`, Diskette 5, `RUN=NETBIOS.EXE` in CONFIG.SYS,
endet gleich ohne TCPIP.SYS) über die Kernelbrücke `FAPI_NBQ`
(`kernel/nbq.c`): Namen der Boxen im Netz anmelden (Rundruf wie
Windows 3 × 750 ms, auf Wunsch WINS `/WINS:a.b.c.d`), verteidigen,
Abfragen und Knotenstatus beantworten (`nmblookup -A` zeigt die Namen
aller Boxen und den Rechnernamen), FIND NAME und ADAPTER STATUS fremder
Rechner (eigene Boxen, `LMHOSTS`, WINS, Rundruf); Befehle ohne Warten
laufen im Hintergrund (NCB_CPLT FFh bis fertig). Stufe N2c: Datagramme
(SEND/RECEIVE DATAGRAM und BROADCAST, NBT-Datagrammdienst UDP 138, an
eigene Boxen direkt, ins Netz direkt oder als Rundruf), CANCEL offener
Empfänge. Stufe N2d: Sitzungen (CALL, LISTEN, SEND, CHAIN SEND,
RECEIVE, RECEIVE ANY, HANG UP, SESSION STATUS) über TCP 139 und zwischen
zwei Boxen, POST-Routinen bei Befehlen ohne Warten (Kernel ruft sie in
der Box mit ES:BX = NCB, `kernel/nbq.c`/`v86.c`). Stufe N2e: Win16-Programme
erreichen denselben Dienst über `NetBIOSCall` (KERNEL.103,
`gui/netbios.c`, gemeinsames Segment `\SHAREMEM\NETBIOS`, POST aus der
Hauptschleife der GUI; Prüfprogramm `NBW16.EXE`). FAPI- und OS/2-Programme
über `NetBios*` wie beim LAN Manager für OS/2 (NetBiosOpen/Close/Submit/
Enum/GetInfo; `apps/nbapi.c` bzw. NETAPI.DLL, ohne Warten mit Semaphore in
NCB_POST; Prüfprogramme `NBFTEST.EXE`, `NBOS2.EXE`). MSD 2.11 zeigt das Netz der Box als
„LANMAN 3.00“ (21h 5F44h NetWkstaGetInfo im Box-Kern ATDOSCM),
seit 24.12.2026 auch „Server Connection: Established“, solange der Server antwortet (5F4Ch
NetServerEnum, 5F3Fh NetRemoteTOD, `docs/DOSKERN.md`) und seit 6.9 „Mailslot
Support: Yes“. Kurznachrichten (6.9, 29.12.2026, `docs/NETBIOS-BOX.md`
Abschnitt 14): `NET SEND Name Text`, `NET NAME`, `POPUP.EXE` (Fenster
„Nachrichten“, ohne Oberfläche im Textmodus), verständigt sich mit WinPopup
von Windows für Workgroups; Mailslots für FAPI-Programme
(`DosMakeMailslot` …, `apps/nbapi.h`) und in der Box (21h 5F4Dh–5F52h).
Unbekannte Box-Interrupts gehen seit
21.12.2026 an ein Modul, das den Vektor angemeldet hat (`v86.c` `svc`).

Treiber mit Interrupt: Während ein Task in einem Treiber auf das Gerät
wartet, gibt er seit 6.0 die Kernelsperre ab (Phase 6): andere Tasks
arbeiten auf anderen Laufwerken weiter – XCOPY auf die SCSI-Platte, eine
CD-Kopie und eine DOS-Box auf der IDE-Platte laufen wirklich
gleichzeitig, CMD bleibt daneben bedienbar. Geschützt wird je Laufwerk
(FAT12/16 teilen sich eine Sperre, FAT32 und CDs haben je eine) und je
Treiber, bei `IDE.SYS` je Kanal (primär und sekundär arbeiten
gleichzeitig); jeder Task hat eigenen DMA-Puffer, FAT-Cache und Schreibpuffer,
und was eine Operation über einen Plattenzugriff hinweg hält, tauscht
der Kernel bei Bedarf aus. Strg+C, der Taskmanager und SHUTDOWN warten,
bis eine laufende Plattenoperation fertig ist. `IDE.SYS` benutzt IRQ 14/15
(Abschalten mit `DEVICE=IDE.SYS /NOIRQ`); bleibt der Interrupt aus, obwohl
das Gerät fertig ist, fragt der Kanal nach drei Fehltreffern wieder ab.
Busmaster-DMA (6.0): sitzt der IDE-Controller am PCI (PIIX3/4 wie im
ASUS P3B-F, QEMU) im Kompatibilitätsmodus und hat das BIOS der Platte
einen DMA-Modus eingestellt, überträgt `IDE.SYS` per READ/WRITE DMA
direkt in den Puffer (PRD-Tabelle, Startmeldung „Busmaster-DMA“);
`/NODMA` schaltet es ab, `/DMA` stellt selbst einen Modus ein, wenn das
BIOS keinen gesetzt hat (SeaBIOS/QEMU): am Intel PIIX4 UDMA bis Modus 2
(Platte und Chipsatz), sonst Multiword-DMA 2; die Startmeldung nennt den
Modus. Nach Fehlern geht die Platte auf PIO zurück. CD-ROMs bleiben bei
PIO. Platten über 128 GB (LBA48) werden ganz genutzt – bis 2 TB, weil
der Kernel Sektoren mit 32 Bit zählt; Startmeldung „… GB (LBA48)“.
MSD zeigt die APM-Version des BIOS.
`POWER` (6.6, Diskette 4) zeigt den APM-Zustand (Version, Netz/Akku,
Ladestand, Schlafphasen) und legt den Rechner mit `POWER STANDBY` bzw.
`POWER SUSPEND` schlafen; nach dem Aufwachen laufen Platte, Netzkarte,
Maus und Bild weiter, die Uhr wird nachgestellt. Anforderungen des BIOS
(Taste, Deckel, Zeitgeber im Setup) befolgt der Kernel, sobald kein
Programm mitten in einer Operation steckt; `POWER EVENTS OFF` weist sie
ab. Geprüft in QEMU und 86Box (P3B-F, echter Schlaf).
`EJECT X:` wirft CDs (IDE/ATAPI, SCSI) und SCSI-Wechselplatten (ZIP, MO)
aus, solange dort keine Datei offen ist. Einen USB-Stick meldet es ab
(„X: abgemeldet, der USB-Stick kann jetzt entfernt werden.“): Puffer
geschrieben, Anschluss aus, der Buchstabe ist frei, bis der Stick neu
gesteckt wird.
`CDPLAY [X:] [n [m]] | STOP | PAUSE | WEITER | ZU` spielt Audio-CDs
(6.6): ohne Angabe Inhalt und Zustand, `n` spielt ab Spur n (bis zum
Ende oder bis Spur m), der Ton läuft im Laufwerk und kommt über das
CD-Kabel in die Soundkarte (`MIXER CD`). In der Oberfläche spielt der
CD-Spieler `CDPLAYER` (Zubehör) Audio-CDs mit Spurliste und Knöpfen;
Win16-Programme erreichen die CD über MCI `cdaudio`, DOS-Programme der
Box über MSCDEX (`docs/MULTIMEDIA.md`). Ab 6.7 stehen die Titel auch als
Dateien im CD-Laufwerk: `COPY D:\SPUR03.WAV C:\MUSIK`.
`DEVLOAD Treiber [Argumente]` lädt einen Gerätetreiber (`.SYS`, wie
`DEVICE=`) oder ein Dateisystem (`.IFS`, wie `IFS=`) im laufenden Betrieb
nach – wie `modprobe` unter Linux. Ein Name ohne Pfad wird im aktuellen
Verzeichnis, dann in `\DOS\SYSTEM` und `\DOS` des Startlaufwerks gesucht.
Neue Platten und Partitionen bekommen die nächsten freien Laufwerks-
buchstaben, CD-Laufwerke ebenso, sobald ein CD-Dateisystem geladen ist.
`DEVLOAD /L` zeigt die geladenen Treiber mit ihren Laufwerken (und
darunter, was der Treiber über `DRV_INFO` meldet: Beschreibung, Port,
IRQ, DMA, PCI-Ort; seit 17.12.2026 alle Treiber, `docs/DDI.md`),
`DEVLOAD /U Name` entlädt einen (wie `rmmod`) – nur wenn auf seinen
Laufwerken nichts offen ist, kein Programm dort sein aktuelles Laufwerk
hat, kein SUBST/JOIN darauf zeigt und (beim Tontreiber) kein Programm
spielt. Entladen lassen sich heute fast alle Treiber und die
IFS-Module; die USB-Treiber (USBD, UHCI, OHCI, EHCI, XHCI, USBSTOR, USBHID,
USBSER), EMU387, VEGA und VCGA lehnen ab. Beim nächsten Laden bekommen die Laufwerke
wieder die freien Buchstaben. In `LINUX.MAC` heißen die drei `modprobe`,
`lsmod` und `rmmod`.
`LOOP [X:] Datei [/RO]` hängt eine Datei als Laufwerk ein (6.1) – ein CD-Abbild (`.ISO`, braucht `ISO9660.IFS`, unter AT-DOS ohne
MSCDEX), ein Disketten- oder Partitionsabbild (`.IMG`/`.IMA`), ein
Plattenabbild mit Partitionstabelle (je Partition ein Buchstabe) oder
eine feste VHD (z. B. aus 86Box). Die Datei darf auf FAT12/16/32 oder
auf einer CD liegen und zerstückelt sein (bis 8.188 Stücke); gelesen
und geschrieben wird über den Platten-Cache des Trägers. Disketten-,
Platten- und VHD-Abbilder sind beschreibbar (Stufe 2), außer mit `/RO`,
bei schreibgeschützter Datei oder auf einer CD; ISOs immer nur lesend.
Bei DoubleSpace/DriveSpace-Containern zählt das Attribut R nicht (MS-DOS
und Windows legen sie schreibgeschützt an) – nur `/RO`.
Solange die Datei eingehängt ist, lässt sie sich nicht öffnen zum
Schreiben, löschen oder umbenennen. `LOOP` zeigt die eingehängten
Dateien und ob sie beschreibbar sind, `LOOP X: /D` hängt aus (setzt
vorher das Sauber-Bit). In CONFIG.SYS hängt `LOOP=[X:,]Datei[,/RO]`
(bis zu acht Zeilen) beim Start ein; höchstens acht Abbilder zugleich. Auch komprimierte Laufwerke von
MS-DOS 6.0–6.22 (`DBLSPACE.nnn` von DoubleSpace, `DRVSPACE.nnn` von
DriveSpace) lassen sich so einhängen, lesen und schreiben (`LOOP` zeigt
„gepackt“): neue Cluster werden im Format des Containers gepackt (DS bzw.
JM), gelöschte Dateien geben ihren Platz im Container frei, ein voller
Container meldet „Datenträger voll“ (schon bevor ein neuer Cluster nicht
mehr ungepackt hineinpasst – das Dateisystem innen bleibt stimmig). Der angezeigte freie Platz ist der
des inneren Laufwerks (ohne Schätzung der Packrate). Ebenso DriveSpace 3
(Windows 95 Plus!/98, große Laufwerke bis 2 GB mit 32-KB-Clustern):
gelesen werden alle Arten (JM, SQ, ungepackt, zerstückelte Cluster),
geschrieben wird JM; jeder solche Container braucht 64 KB zusätzlich
(ein unter Windows 98 angelegter Container mit 2 GB innen in 86Box
gelesen, beschrieben und von ScanDisk unter Windows 98 fehlerfrei
geprüft, auch mit UltraPack/HiPack umgepackt).
`PACKDISK /CREATE Datei MB [/DS3|/DBL] [/RATIO:n] [/V:Name]` legt einen
leeren Container an (DriveSpace-6.22-Format bis 512 MB, mit `/DS3`
DriveSpace-3-Format bis 2047 MB, mit `/DBL` DoubleSpace-Format von
MS-DOS 6.0/6.20 – Kennung „MSDSP6.0“, Version 0, gepackt wird im
DS-Verfahren; das innere Laufwerk wird mit der
geschätzten Packrate, Vorgabe 2:1, größer angelegt; Superblock Feld für
Feld wie bei Containern von MS-DOS 6.22 bzw. Windows 98: Kennung
„MSDBL6.0“, FAT 16/32 Sektoren hinter dem Bootblock, Datenbeginn auf
Clustergrenze, FAT immer 256 Sektoren, innen zwei FATs gemeldet, dcluster daraus, Höchstgröße 512 bzw. 2048 MB im Superblock mit BITFAT/MDFAT dafür, Bootblock an derselben Stelle wie bei MS-DOS bzw. Windows 98, Datenträgerbyte hinter dem Bootblock und im MDR-Sektor, mit `/DS3` innen immer 2 GB und BITFAT-Bits hinter dem Datenbereich bis zum Wortende belegt wie Windows 98; `PACKDISK /CMP Vorlage Datei` vergleicht die Verwaltungssektoren zweier Container), `PACKDISK /CHECK
Datei [/F]` prüft einen nicht eingehängten Container (MDFAT gegen BITFAT
und FAT, Überschneidungen, verlorene Cluster), zeigt Packrate und
geschätzten freien Platz und behebt mit `/F` Fehler in BITFAT/MDFAT; `/V` zeigt die ersten Abweichungen mit Cluster und MDFAT-Eintrag
und zählt die Packart (Kopf JM/DS) aller gepackten Cluster, dazu die
ersten 96 Byte des Superblocks, Bootblock und FAT-Anfang. `PACKDISK /COMPRESS X: [/DS3|/DBL] [/RATIO:n] [/RESERVE:MB] [/Y]` zieht ein
Laufwerk (nicht das Startlaufwerk) Datei für Datei in `X:\DRVSPACE.000`
(mit `/DBL` `X:\DBLSPACE.000`) um: der Container beginnt mit dem freien Platz und wächst, sobald die
gelöschten Originale Platz gemacht haben; eine Datei liegt immer ganz auf
einer Seite, ein abgebrochener Lauf setzt mit demselben Aufruf fort;
Systemdateien im Stamm (Startdateien) bleiben auf dem Laufwerk.
Schalter und
Dateiname dürfen in beliebiger Reihenfolge stehen (`PACKDISK C:\X.CVF
/V /CHECK`). Geschrieben
wird in der Packart, die der Container schon enthält (MS-DOS 6.22 legt
auch DriveSpace-Container mit der Kennung „MSDBL6.0“ an). In 86Box
geprüft: unter AT-DOS in einen Container von MS-DOS 6.22 geschrieben,
ScanDisk von MS-DOS meldet danach keine Fehler.
Höchstens 4 zugleich; DOS-Boxen
sehen die Laufwerke über den Redirector, auch zum Schreiben – auch eine
schon laufende Box sieht ein später eingehängtes Laufwerk beim nächsten
Programm. Ein beschreibbar eingehängtes Abbild kann sonst niemand öffnen. In
`LINUX.MAC`: `mount` und `umount`. Auf Setup-Diskette 2.
`NCR5380.SYS` spricht ISA-SCSI-Karten mit NCR 5380/53C400 ohne Busmaster an:
Trantor T130B (Ports 350h/340h/250h/240h, `/P:340` legt fest) und seit 6.8
die Karten mit Registern im Speicherfenster ihres BIOS (C800h–DC00h,
`/M:D800` legt fest): Trantor T128 und T130, Longshine LCS-6821N, Rancho
RT1000B, Corel LS2000.
Busdienste (6.0): Der Kernel durchsucht beim Start den PCI-Bus
(Mechanismus 1, bei frühen Intel-Boards wie dem ASUS PCI/I-486SP3
auch Mechanismus 2; auch hinter PCI-PCI-Brücken; auf ISA-Rechnern wird
CF8h nur gelesen) und stellt Treibern Suche und Konfigurationszugriff
als DevHlp bereit (`DH_PCIFIND`, `DH_PCICLASS`, `DH_PCIREAD`,
`DH_PCIWRITE`, wie OEMHLP$ bei OS/2). Treiber melden ihre Ports,
DMA-Kanäle und IRQs in einer Belegungsliste an (`DH_CLAIM`); ein
Bereich gehört nur einem Treiber. MSD zeigt PCI-Geräte und Belegung.
ISA Plug and Play (6.0): vor der ersten `DEVICE=`-Zeile isoliert der
Kernel alle PnP-Karten (z. B. Sound Blaster 16/AWE32 PnP), gibt ihnen
eine Kartennummer und schaltet jedes logische Gerät mit der ersten
passenden Konfiguration ein (Ports, die frei sind; IRQ und DMA, die kein
PCI-Gerät, COM-Port oder Systemteil hat). Was ein PnP-BIOS schon
eingeschaltet hat, bleibt so. Danach finden die Treiber die Karte wie
eine feste ISA-Karte. Die Startmeldung und MSD (Computer) zeigen jedes
Gerät mit Kennung und Einstellung; `PNP=OFF` in der CONFIG.SYS schaltet
es ab.
`NCR8XX.SYS` (6.0, braucht einen 386) spricht PCI-SCSI-Controller mit
NCR/Symbios 53C810, 815, 820, 825, 860, 875, 895, 895A und 896 an: findet
die Karte über den PCI-Dienst des Kernels, I/O-Basis aus
BAR 0, und lässt den SCRIPTS-Prozessor der Karte jeden Befehl selbst
abarbeiten (Auswahl, IDENTIFY, Befehl, Daten per Busmaster direkt in den
Kernelpuffer, Status, Trennen und Wiederauswahl). Platten und CD-ROMs
an den IDs 0–6 (`/ID:n` legt die eigene ID fest, Vorgabe 7), mit dem PCI-Interrupt
(`/NOIRQ`: Abfragebetrieb). Wechselplatten (ZIP, JAZ, MO, SyQuest)
bekommen immer einen Laufwerksbuchstaben, auch ohne Medium beim Start;
ein Wechsel wird wie bei der Diskette erkannt (Partition 4 der ZIP-
Disketten und Medien ohne Partitionstabelle gehen beide) – ebenso am
Adaptec/BusLogic (`AHA154X.SYS`) und am Trantor T130B (`NCR5380.SYS`).
`MOUSE.SYS` sucht eine PS/2-Maus (IRQ 12), dann eine serielle (Microsoft,
Logitech mit dritter Taste) an COM1/COM2, zuletzt die Busmaus (Microsoft InPort an 23Ch/238h, Logitech an 23Ch; IRQ wird gesucht, `/IRQ:n` legt ihn fest) (`/PS2`, `/COM1`, `/COM2`, `/BUS` legt fest), seit 6.8 mit Mausrad (`/NOWHEEL` ohne), seit 6.10 frei beweglich in virtuellen Maschinen (`/NOVM` ohne), und meldet ihre Bewegungen
dem Kernel; Programme lesen sie über MouOpen/MouReadEvent, der Zeiger ist
eine invertierte Textzelle (`\DEMO\MOUSETST.EXE` zeigt die Ereignisse).
In Sitzungen ohne eigenes Mausprogramm arbeitet die Maus wie gpm unter
Linux: linke Taste ziehen markiert Text, rechte oder mittlere Taste fügt
ihn ein, als wäre er getippt. Die Zwischenablage gilt für alle Sitzungen
und für EDIT (DosClipPut/DosClipGet); es gibt sie auch ohne Maus (seit
16.12.2026 mit der ersten Sitzung angelegt, vorher erst mit dem
Maustreiber – ohne Maus ging Kopieren/Einfügen in Eingabefeldern der
Oberfläche nicht).
`SB16.SYS` spielt Ton über eine Sound Blaster (SB16: 8/16 Bit, mono/stereo
bis 44,1 kHz; SB/SB Pro: 8 Bit, anderes rechnet er seit 6.8 um) per Auto-Init-DMA in vier
Abschnitten (Interrupt je Abschnitt); sucht an
220h–280h, IRQ und DMA liest er beim SB16 aus dem Mixer (`/A:220 /I:5 /D:1
/H:5` legt fest), dazu die FM-Synthese (OPL2/AdLib oder OPL3 an 388h) und
MIDI über einen MPU-401 (330h, `/M:300` legt fest) – auch auf Karten ohne
Sound Blaster. Seit 6.8 gibt es dazu `WSS.SYS` (Windows Sound System),
`PAS16.SYS` (Pro Audio Spectrum 16/Plus), `ESS.SYS` (ESS ES688/ES1688 mit
16 Bit) und `GUS.SYS` (Gravis Ultrasound, auch MAX), auf Diskette 4 bzw. 5 (ESS, GUS, seit 6.10);
seit 6.9 für PCI `ES137X.SYS` (Ensoniq AudioPCI, Sound Blaster PCI 64/128),
`AC97.SYS` (Ton auf der Hauptplatine, Intel) `HDA.SYS` (HD Audio),
`CMI8X38.SYS` (C-Media CMI8338/8738), `SOLO1.SYS` (ESS Solo-1), `AWE64D.SYS`
(Sound Blaster AWE64D, MIDI über `AWELOAD Datei.SF2`), `AU8830.SYS` (Aureal Vortex 2) und `YMF7XX.SYS` (Yamaha
YMF724 bis 754, nur in 86Box) auf Diskette 8;
SETUP erkennt die Karte (`docs/TREIBER.md` „Ältere Soundkarten“).
`PLAY Datei` spielt WAV, VOC, MIDI (über den MPU-401, mit
`/FM` oder ohne MPU über eigene FM-Instrumente) und IMF (AdLib-Musik aus
Spielen, `/R:700`) – Beispiele in `\DEMO`: `SOUND.WAV`, `ODE.MID`,
`ODE.IMF` (Ode an die Freude) –, dazu (6.9, 30.12.2026) MP3 und
MP2 über den 32-Bit-Dekoder `\DOS\SYSTEM\MP3.COD` (`/H` halbe Abtastrate,
`/M` Mono, `/T` Rechenzeit messen, `docs/CODEC.md`), ebenso M4A (AAC-LC,
ALAC), AAC, FLAC, Ogg Vorbis, Opus und WMA 1/2 über `\DOS\SYSTEM\AV.COD` (libavcodec aus
FFmpeg 8.0, LGPL-2.1+, braucht einen 486 mit Koprozessor, flüssig ab
Pentium, `docs/CODEC-AV.md`). Beide spielt auch der Medienplayer, mit
Zeit und Springen. Welche Dateileser (`*.RDR`) und Dekoder (`*.COD`) es
gibt, zeigt und ändert `CODECS` (`/ADD`, `/OFF`, `/DEL`; Registry
`…\Control\MediaCodecs`, `docs/CODEC.md` „Codec-Dienst“). Verdichtete
WAV-Dateien (MS- und IMA-ADPCM, A-law, u-law, MP3) spielen beide ebenso
(`WAVE.COD`), auch WAV und AIFF mit PCM bis 32 Bit und Gleitkomma, bis
acht Kanäle und über 48 kHz (ausgegeben wird 16 Bit Stereo), dazu seit 6.10
den Ton von Filmen (`.MPG`, `MPEG.RDR`; `.AVI`, `AVI.RDR`, auch AC-3, `docs/MEDIEN.md`); Win16-Programme bekommen dieselben Dekoder über den Audio
Compression Manager (`MSACM.DLL`, nur dekodieren). Dieselben Formate
nehmen auch der Ton von AVI-Videos, `waveOut`, MCI und die Systemklänge
(`WAVEDEC.DLL`), und die Systemsteuerung verwaltet die Module mit dem Symbol
„Codecs“ (`CTLCODEC.EXE`, `docs/CODEC.md`); `MIXER [Regler Wert]`
stellt die Lautstärke (MASTER, WAVE, FM, CD, LINE, MIC); sie bleibt seit
6.9 über den Neustart erhalten (`\DOS\SYSTEM\MIXER.INI`,
`docs/MULTIMEDIA.md` „Lautstärke merken“). AWE32/64: den
Wavetable-Chip (EMU8000) erkennt `SB16.SYS` mit; `AWELOAD [Datei.SBK|.SF2]`
lädt eine SoundFont-Bank (1 oder 2, auch große GS-Bänke für Karten mit
2 MB und mehr) (z. B. `SYNTHGM.SBK` von den Creative-
Treiberdisketten – liegt nicht bei; Ablage `\DOS\SYSTEM\SFBANK`, Vorgabe
`SFBANK\SYNTHGM.SBK`, ein Name ohne Pfad wird auch dort gesucht) in
die Karte, danach spielt MIDI (PLAY und der MPU-401 der DOS-Boxen) über
den AWE als General-MIDI-Synthesizer (mit Hall/Chorus, CC 91/93, und
Vibrato über das Modulationsrad); `AWELOAD /U` gibt die Bank frei
(AWELOAD kommt von Diskette 2 auf die Festplatte, die Bänke nicht). Seit
6.8 geht das auch in der Oberfläche: Systemsteuerung, „Klang“,
„Klangbank…“ (`CTLAWE.EXE`, `docs/MULTIMEDIA.md` „Stufe 8“).
`SB16.SYS /MPU` schickt MIDI stattdessen an einen externen Synthesizer.
Mehrere Programme
dürfen gleichzeitig Ton ausgeben: zu hören ist die Vordergrund-Sitzung
(Spiele), sonst das zuletzt gestartete (Musik im Hintergrund).
`AHA154X.SYS` liest den IRQ aus der Konfiguration der Karte (Befehl 0Bh,
Anzeige beim Start) und schläft, bis die Karte die Eingangs-Mailbox
beschrieben hat; ebenfalls mit Rückfall und `/NOIRQ`. Beide Treiber melden
gescheiterte Versuche mit Status (IDE) bzw. Host-/Zielstatus (SCSI) in
Sitzung 1.

`IDE.SYS` findet seit 6.7 außer den beiden festen Kanälen auch PCI-
Controller im nativen Modus (CMD 646/648/649, Promise Ultra33 bis
Ultra133 TX2; Ports und IRQ aus der PCI-Konfiguration, IRQ geteilt) und
den dritten und vierten Kanal am ISA-Bus (1E8h/3EEh IRQ 11, 168h/36Eh
IRQ 10; andere IRQs mit `/I3:n` und `/I4:n`), zusammen höchstens acht
Geräte. `/NOEXT` beschränkt ihn auf die ersten beiden Kanäle. Seit 6.8
auch HighPoint HPT366/368/370/371/372/374 (PCI, PIO) und mit `/CMD640` der
CMD 640 am VL-Bus (zweiter Kanal, Vorauslesen des Chips aus).
Busmaster-DMA benutzt er dort, wo das BIOS der Karte einen Modus
eingestellt hat (CMD 648/649, Promise TX2); an den TX2-Karten stellt
`/DMA` ihn selbst ein. CMD 646 und ältere Promise-Karten laufen mit PIO.
Der CMD 640 (PCI) verliert Daten, wenn er vorausliest oder beide Kanäle
gleichzeitig arbeiten: der Treiber schaltet das Vorauslesen ab und lässt
die Kanäle nacheinander arbeiten.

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

    ./build.sh      # -> build/atdos-fd.img, build/atdos-fd2.img … atdos-fd8.img (je 1,44 MB),
                    #    build/atdos-cd.iso, build/atdos-hd.img und build/atdos-hd600.vhd

Verteilt wird AT-DOS wie MS-DOS 6 auf **Setup-Disketten** – inzwischen
acht – oder als Setup-CD (unten). Aufteilung (Stand 29.12.2026,
maßgeblich sind die Listen in build.sh):

| Diskette | Inhalt |
|---|---|
| 1 `atdos-fd.img` | startfähig, zugleich Notfalldiskette: System, Grundwerkzeuge, SETUP, Treiber für Platten, Ton, Box und gängige Netzkarten, ISO 9660, HPFS und ext |
| 2 `atdos-fd2.img` | DOS-Box (`\DOS\MDOS`), Zeichensätze, Packprogramme, GNU-Textwerkzeuge, SSH/SFTP, LOOP/PACKDISK, `\DEMO` |
| 3 `atdos-fd3.img` | GUI.EXE, Druckmodule (`.PDR`), FREEDOS.IMG und COMMAND.COM 4.0 |
| 4 `atdos-fd4.img` | Schriften der Oberfläche, WINHELP, TASKMGR, weitere Werkzeuge (REG, SED …), weitere Netzkarten, VirtIO-Dienste, MGA |
| 5 `atdos-fd5.img` | TCPIP und Netzprogramme, USB, exFAT, W32/CIRRUS/S3VIRGE/MACH64, EMU387, PCMCIA, ECC, VNE2000, NetBIOS, OS/2-DLLs, GW-BASIC, NOTEPAD (seit 22.12.2026), übrige GUI-Programme |
| 6 `atdos-fd6.img` | seit 23.12.2026 (Platz für die englischen Texte): PROGMAN, BACKUP/RESTORE, Domänenanmeldung (LOGON, KINIT), DIG, COREFONT, Systemklänge, seit 6.9 SNTP und UPTIME; seit 6.8 WIN16.DLL, seit 6.9 W16PROC |
| 7 `atdos-fd7.img` | seit 26.12.2026 (6.8, die anderen waren voll): Zubehör der Oberfläche – WRITE, RECORDER, CALENDAR, TERMINAL, CHARMAP, SOL, CLIPBRD, PACKAGER, CTLMIDI, CTLAWE, die Hilfe ATDOSDE.HLP/ATDOSEN.HLP; dazu DISKMAN und DEVMGR, seit 6.10 `VMTOOLS.SYS` und `VMTOOLS.EXE` |
| 8 `atdos-fd8.img` | seit 29.12.2026 (6.9, die anderen waren voll): `S3.SYS` und `S3.GDR` für die älteren S3-Karten, `VMSVGA.SYS`, `TDFX.SYS` und `TDFX.GDR` für 3dfx; von den anderen herüber, damit dort wieder Platz ist: Ton und Medien (PLAY, MIXER, SOUNDREC, CDPLAYER, MEDIA, CODECS, CTLCODEC, die Dekoder), SSH-Server, CURL, TCPDUMP, WHOIS, NC, WATCH, POPUP, DOMJOIN, GPUPDATE, Kartei, Reversi, Minesweeper; Neues hierher |
| `\DISK9` | keine Diskette, nur auf der Setup-CD (6.10, 31.12.2026): die Bild- und Tondekoder aus libavcodec und die Leser für MP4, MKV, FLV, TS, WMV, Ogg, RealMedia, MXF, APE und Musepack (rund 8 MB, `docs/CODEC-AVV.md`); SETUP kopiert sie ab 486 mit Koprozessor und genug Platz |

In der 6.10 umgezogen, weil `ATDOS.SYS` und die Medienteile wuchsen: `TREE.EXE`
auf Diskette 2, `WHOIS.EXE` auf 7 (mit `VMTOOLS` auf 5), `AVI.RDR` auf 4,
`TOP.EXE` auf 4 (`TCPIP.SYS` und `SMBCLI.EXE` auf 5 wuchsen).

Alle tragen im Stamm `SETUP.ID` (Nummer, belegte KB je Diskette –
so viele Zahlen, wie es Disketten gibt; SETUP fragt sie der Reihe nach ab;
seit 28.12.2026 in der zweiten Zeile `V`, Version und Zahl der Dateien,
z. B. `V6.8 63`). Startet man von Diskette 1, ruft `AUTOEXEC.CMD`
**SETUP** auf (F3 = Eingabeaufforderung):

1. Ziellaufwerk suchen (bei mehreren wählen); fehlt eine Partition, startet
   SETUP FDISK (danach Neustart, SETUP läuft von selbst weiter). Danach
   wählt man wie beim Setup von Windows NT das Dateisystem (seit
   17.12.2026): beibehalten, mit FAT, FAT32, HPFS, ext2 oder ext3
   formatieren oder FAT in HPFS umwandeln; `EXT.IFS` liegt dafür auf
   Diskette 1, eine vorhandene Linux-Partition (83h) wird so auch Ziel.
   exFAT ist kein Ziel (Patente). Einzelheiten in `docs/EXT-SCHREIBEN.md`
   „SETUP: Dateisystem wählen“.
   Seit 15.12.2026 lädt SETUP dafür `HPFS.IFS` von Diskette 1 (dort
   auch `UHPFS.EXE`, `HPFSBOOT.BIN`, `UEXT.EXE`) und richtet AT-DOS
   direkt auf HPFS ein oder aktualisiert es dort; vorher fehlte UHPFS
   auf Diskette 1 und SETUP fragte immer wieder nach dem Formatieren
   (vom Nutzer gemeldet). Scheitert ein Werkzeug, bleibt seine Meldung
   bis zur EINGABETASTE stehen.
2. Hardware suchen (seit 14.12.2026 aus `\DOS\SYSTEM\HW.LST`): erst die
   PCI-Kennungen aller Geräte mit der Liste vergleichen (lädt nichts;
   VirtIO-Platten werden gleich geladen, damit das Ziel sichtbar ist),
   dann Treiber mit Erkennung ISA probeweise laden wie DEVLOAD (der
   Treiber liest erst und bleibt nur, wenn er ein Gerät findet; Netzkarten
   nur, bis eine gefunden ist). ESC überspringt die ISA-Suche. Vor jedem
   Versuch steht der Treiber in `\DOS\SYSTEM\SETUPHW.LOG` des Ziels;
   hängt der Rechner, lässt der nächste Lauf ihn aus und sagt es (Datei
   löschen = wieder versuchen). Treiber späterer Disketten (WD8003, 3C503,
   3C509, PCNETISA auf Diskette 4) probiert SETUP nach dem Kopieren vom
   Ziel aus und schreibt `CONFIG.SYS` dann noch einmal.
   `CONFIG.SYS` schreiben: alles bleibt wie auf der Diskette (alle
   Schlüsselwörter mit Erklärung), nur zwischen `REM @TREIBER x@` und
   `REM @ENDE@` stehen die gefundenen Treiber samt Erklärung (Blöcke aus
   `\DOS\CONFIG.TXT`): Treiber mit Erkennung AN, wenn geladen oder per
   PCI erkannt; PCI/ISA, wenn erkannt; die erste Netzkarte und dann
   TCPIP; USB-Treiber bei gefundenem USB-Controller (seit 25.12.2026,
   `docs/USB.md`); HAND nur als REM, wenn die PCI-Kennung passt
   (VirtIO-Dienste); eine erkannte Matrox (MGA) seit 22.12.2026 aktiv; Box-Module immer; Dateisysteme ISO9660 aktiv, die übrigen
   als REM (HPFS aktiv bei Umwandeln oder HPFS-Ziel, EXT aktiv, wenn SETUP es geladen hat). In QEMU mit RTL8139: 5,4 statt 7,9 KB.
   Dazu `AUTOEXEC.CMD` (ohne den SETUP-Aufruf); danach `SYS`.
3. Diskette 1 kopieren, die Disketten 2 bis 7 der Reihe nach anfordern
   und kopieren (Fortschrittsbalken, Fehler: Wiederholen/Überspringen), Diskette 1 zurück, Neustart.
   Seit 28.12.2026 (vom Nutzer angestoßen) lässt SETUP dabei nichts mehr
   still aus: Passt die Diskette nicht, nennt die Abfrage den Grund (keine
   Diskette, keine Setup-Diskette oder nicht lesbar, falsche Nummer, andere
   Version). Ein Kopierfehler nennt ihn ebenso; nach Wiederholen oder
   Überspringen fragt SETUP wieder nach der richtigen Diskette, falls sie
   nicht mehr im Laufwerk liegt. Nach jeder Diskette vergleicht es die Zahl der gefundenen
   Dateien mit `SETUP.ID` (unlesbares Verzeichnis: Wiederholen oder ohne
   den Rest weiter). Was fehlt, steht am Ende als Liste, und die letzte
   Seite sagt „nicht vollständig“. F3 wirkt auch mitten im Kopieren
   sofort und fragt nach (J/N). Beim Start von Diskette blieb A: nach
   einem Zugriff ohne Diskette bis zum Neustart ausgehängt („Datei nicht
   gefunden“ trotz eingelegter Diskette) – der Kernel hängt sie jetzt beim
   nächsten Zugriff ein. Geprüft in QEMU (sieben Disketten, Setup-CD) und
   in 86Box (386DX/40, Diskette mit defektem Sektor im Verzeichnis).

**Setup-CD** (seit 21.12.2026, Wunsch des Nutzers: „wie NT/2000“):
`build/atdos-cd.iso` enthält im Stamm Diskette 1 und in `\DISK2` bis
`\DISK8` die übrigen Disketten (je mit `SETUP.ID`); SETUP erkennt das an
`\DISK2\SETUP.ID` und kopiert alles ohne Diskettenwechsel. Die CD
startet per El Torito **ohne Diskettenabbild** wie Windows NT: der
Startblock `boot/cdboot.asm` (2 KB, 286-Code) liest ISO 9660 per INT 13h/42h
als Micro-FSD (Tabelle bei B200h wie beim HPFS-Bootblock), lädt
`ATDOS.SYS` und für den Vorlader `CONFIG.SYS`, `IDE.SYS`, `ISO9660.IFS` usw.;
danach liest der Kernel die CD mit IDE.SYS (bzw. AHCI/SCSI) und
`ISO9660.IFS` und erkennt die Start-CD am Primary Volume Descriptor
(Größe und Erstellungszeit, im Ersatz-BPB bei 7C00h). Die CD bleibt hinter
den Platten (meist D:), die Platte wird C:, TEMP zeigt auf C:, ohne
Auslagerungsdatei. Wie bei NT: ist die Platte schon startfähig (aktive
Partition, Startsektor mit 55AAh), fragt die CD „Zum Starten von CD eine
Taste drücken“ und startet nach 5 s von der Platte – eine Platte ohne
Startcode (MBR oder aktive Partition, etwa von Linux angelegt) zählt nicht
als startfähig (31.12.2026), eine frisch mit
FDISK angelegte, leere Partition startet ohne Rückfrage wieder von CD.
Eine USB-Tastatur geht seit 27.12.2026 an dieser Abfrage (über das BIOS)
und im Setup von der CD (`docs/USB.md` „USB-Tastatur beim Start der
Setup-CD“).
Seit 6.9 darf das CD-Laufwerk auch an einem PCI-SCSI-Controller hängen, wie
in VMs üblich: `CONFIG.SYS` der CD nennt deren Treiber mit
`BASEDEV=/PCI:Hersteller:Gerät,... NAME.SYS`, geladen wird nur, was da ist
(`docs/NOTSTART.md` „BASEDEV=“). Vorher hielt der Start dort mit
„Startpartition nicht gefunden“ an.
Startet der Rechner zuerst von der Platte (Award-BIOS des P3B-F in
Vorgabe), meldet der MBR dann „Kein Betriebssystem“; SETUP weist vor FDISK
darauf hin, das CD-Laufwerk im BIOS nach vorn zu stellen (INT 18h aus dem
MBR half dort nicht: „PRESS A KEY TO REBOOT“, 24.12.2026).
Den Startsektor liest die CD per LBA und, wenn dort nichts Startfähiges
steht, noch einmal per CHS: dasselbe BIOS liefert bei Tabellen mit 16
Köpfen per LBA nur Nullen, die Frage fiel aus und Setup begann nach jedem
Neustart von vorn (24.12.2026, 86Box P3B-F: Update von 6.6.2 über CD).
Der Startblock verlässt sich nicht auf die Laufwerksnummer vom BIOS
(28.12.2026, vom Nutzer gemeldet): das BIOS des Adaptec AHA-1542CF (2.11)
startet CDs ohne Emulation, übergibt in DL aber 06h, obwohl die CD 80h bzw.
hinter einer Platte 81h ist. Nach der Taste kam „Lesefehler auf der CD“.
`cd_find` prüft DL an der Kennung `CD001` in Block 16 und sucht die CD
sonst ab 80h. Geprüft: QEMU (leer, mit startfähiger Platte), 86Box AHA-1542CF
(`asus386` 386DX/40 mit leerer Platte; `gw286ct` mit der 5.8, startfähige,
leere und keine Platte) und P3B-F mit ATAPI-CD, je bis SETUP.
Mit zwei Platten am AHA-1542CF meldet das Karten-BIOS die CD zwar, gibt ihr
in Vorgabe aber keine Laufwerksnummer („INSERTED AS“ fehlt) und startet
ohne Rückfrage die Platte: in SCSISelect (Strg+A) unter „Advanced
Configuration Options“ „BIOS Support for More Than 2 Drives“ auf „Enabled“
stellen, dann ist die CD 82h (28.12.2026, 86Box `mr286` 16 MB, bis SETUP).
Am Ende zählt SETUP von CD 5 Sekunden herunter und startet dann von
selbst neu (EINGABE sofort, F3 Eingabeaufforderung; seit 24.12.2026, vom
Nutzer gemeldet – vorher wartete die Seite trotz des Textes endlos auf
EINGABE); von Disketten wartet es weiter, bis die Diskette heraus ist.
Das Abbild baut `tools/mkiso.py` (eigener Code, ISO 9660 Stufe 1 plus
Joliet für lange Namen, Boot-Katalog; die CI braucht kein weiteres
Paket; seit 31.12.2026 mit 300 KB Auslauf hinter den Daten, damit niemand
beim Vorauslesen hinter das Ende greift). SETUP gehört seitdem zu den Programmen mit langen Namen
(`LFNAPPS`) – vorher kam z. B. `SHA256SUM.EXE` von Diskette wie von CD
als `SHA256~1.EXE` auf die Platte.
Geprüft: QEMU (SeaBIOS) und 86Box P3B-F (Award, ATAPI-CD am zweiten
IDE-Kanal, 16 MB): leere Platte -> Start von CD, FDISK, Neustart von CD,
FAT formatieren, Kopieren, Neustart mit Rückfrage, Start von Platte,
CHKDSK sauber; Taste gedrückt -> Setup von CD über dem eingerichteten
System.

**Diskette 1 + Setup-CD** (25.12.2026, Wunsch des Nutzers): der Adaptec
AHA-154xC und die meisten Rechner der 286/386/486-Zeit starten nicht von
CD (der AHA-1542CF kann es, siehe oben). SETUP von Diskette 1 fragt
deshalb nach der Begrüßung, ob es von den
Disketten oder von der Setup-CD einrichten soll (`ask_medium` in
`apps/task_setup.c`; nach der PCI-Erkennung, damit auch CDs an
nachgeladenen Controllern dabei sind). Liegt die passende CD schon im
Laufwerk, ist sie vorgewählt; fehlt sie, bittet SETUP darum. Danach kommt
alles von der CD, Diskette 1 bleibt für den Neustart nach FDISK liegen
und wird erst am Ende entfernt. Die CD muss zur Version der Diskette
passen (Bezeichnung `ATDOS_6_7`), sonst lehnt SETUP sie ab – ein
Baustand derselben Version darf abweichen. `SETUP D:` von Hand geht
weiter. Geprüft: QEMU (leere Platte bis zum Start von C:, CD
nachgelegt, CD anderer Version, Weg über Disketten, englisch) und 86Box
(`asus386`, 386DX/40, 8 MB, AHA-154xC mit Platte und SCSI-CD: leere
Platte bis zum Start von C:). Dessen BIOS startet in Vorgabe C: vor A: und
bleibt nach FDISK bei „Kein Betriebssystem“ stehen; SETUP weist vor FDISK
darauf hin, A: im BIOS nach vorn zu stellen.

Ist schon ein AT-DOS da, wird es aktualisiert (seit 14.12.2026): in der
`CONFIG.SYS` bleibt alles Eigene, nur die Treiberteile werden neu (alte
Fassung `CONFIG.BAK`); `CONFIG.NEW` ist die frische Fassung der Diskette
zum Vergleich (neue Schlüsselwörter), `AUTOEXEC.CMD` bleibt, die neue
heißt `AUTOEXEC.NEW`. Seit 6.10 bleiben auch geänderte `FIREWALL.INI`,
`HOSTS`, `DOSBOX.INI`, `LINUX.MAC` und die `CONFIG.SYS` der Box
(`docs/SYSTEM-DATEN.md` „Eigene Einstellungen beim Aktualisieren“). Eigene Treiberzeilen – aktiv und anders als die
Vorgabe in CONFIG.TXT, etwa mit Schaltern (`TCPIP.SYS /IP:…`,
`NE2000.SYS /P:320`) oder ein von Hand eingeschalteter Treiber – bleiben
beim Aktualisieren an, mit ihren Schaltern; Vorgabezeilen entscheidet
die Erkennung. Eine CONFIG.SYS ohne Marken (vor 6.6) wird dabei umgestellt:
Zeilen bekannter Treiber (auch REM und DEVICEHIGH=) und Erklärungen, die
wörtlich in CONFIG.TXT stehen, fallen weg, die Treiberteile mit Marken
kommen an die Stelle der ersten Treiberzeile; unbekannte Treiber und
eigene Kommentare bleiben, wo sie waren. `atdos-hd.img` enthält dasselbe
wie die Disketten mit der vollen CONFIG.SYS (alle Treiber, mit Marken –
`SETUP /HW` kürzt sie auf die gefundenen). SYS nimmt auch ohne /A
`\DOS\CONFIG.TXT` mit (für `SETUP /HW`; HW.LST liegt in `\DOS\SYSTEM`). Geprüft in QEMU:
Aktualisieren einer CONFIG.SYS von vor 6.6 mit `TCPIP /IP:…`,
`NE2000 /P:320` und eigenem Treiber/Kommentar (alles erhalten, nicht
gefundene Vorgabetreiber weg, 7,8 -> 5,5 KB, `fsck.fat` sauber) und
Neuinstallation unverändert. Diskette 1 hatte danach noch 1 KB frei
(seit 17.12.2026 wieder mehr, nächster Absatz).

Platz auf Diskette 1 (17.12.2026, Entscheidung des Nutzers: das Kern-OS
bleibt auf Diskette 1, Zusatzwerkzeuge wandern): die Netzprogramme
(`PING`, `IPCONFIG`, `NETSTAT`, `WGET`, `FTP`, `SNTP`, `SMBCLI`) samt
`TCPIP.SYS` sowie `FM`, `LESS`, `MSD`, `PLAY` und `MIXER` liegen auf
Diskette 5 (`MSD` seit 27.12.2026 auf Diskette 7); die Netzkartentreiber
bleiben für die Erkennung auf Diskette 1. Danach 257 KB frei auf 1, 399 KB auf 5. Geprüft in QEMU:
SETUP mit allen fünf Disketten auf eine leere FAT16-Platte (E1000 und
TCPIP erkannt), Start von der Platte, `IPCONFIG` mit Adresse. Messung
für später (Packen mit `lzh.c` brächte auf 1 rund 190 KB, über alle
Disketten etwa eine ganze; DMF 1,68 MB lohnt nicht; der gebundene
DOS-Stub bleibt, die Box braucht ihn).

Treiberliste (seit 14.12.2026): alle Treiber und Dateisystem-Module stehen
mit Erklärung, Zeile, Klasse, Erkennung (AN/PCI/ISA/NETZ/USB/NOFPU/HAND) und
PCI-Kennungen in `tools/treiber.def`. `tools/mkhw.py` erzeugt daraus beim
Bauen die volle `CONFIG.SYS` (die Vorlage im Repository hat nur Marken
`REM @TREIBER GERAETE@`/`IFS@`), `\DOS\CONFIG.TXT` (alle Treiber als
Nachschlagewerk) und `\DOS\SYSTEM\HW.LST` (eine Zeile je Treiber für
SETUP); es bricht ab bei Treiberzeilen in der Vorlage, fehlenden Treibern
in build.sh oder einer CONFIG.SYS über 16 KB. Die erzeugte CONFIG.SYS ist
bis auf die Marken `REM @TREIBER x@ …`/`REM @ENDE@` um jeden Treiberteil
gleich der bisherigen; `CONFIG.TXT` trennt die Blöcke durch Leerzeilen.

`DEVICE=MOUSE.SYS` bleibt seit dem 21.12.2026 immer in der CONFIG.SYS,
auch wenn SETUP keine Maus findet (vorher fiel die Zeile weg, eine später
angeschlossene Maus wurde nie mehr gesucht); ohne Maus entlädt sich der
Treiber beim Start wieder. Geprüft in 86Box (386DX/40, 4 MB): `SETUP /HW`
ohne COM-Schnittstelle, danach mit – Maus an COM1 erkannt.

**SETUP /HW** (seit 14.12.2026) auf dem eingerichteten System, z. B. nach
einem Kartentausch: dieselbe Suche (PCI, ISA mit Protokoll; bei /HW auch
Treiber mit Erkennung AN, die nicht geladen sind), dann ersetzt es nur,
was in der `CONFIG.SYS` zwischen den Marken steht – eigene Zeilen
außerhalb bleiben, die alte Fassung wird `CONFIG.BAK`; eigene Schalter
an gefundenen Treibern bleiben. Ohne Marken (CONFIG.SYS vor 6.6) stellt
es um wie beim Aktualisieren. Von einer SYS-Installation ohne SETUP.EXE:
`A:\DOS\COMMAND\SETUP /HW` (arbeitet auf dem Startlaufwerk). Seit 6.9 lädt es die
neuen Treiber gleich, siehe „Laden ohne Neustart“.
Geprüft in QEMU (Setup von den Disketten mit RTL8139 bzw. NE2000 am ISA-Bus,
vorbelegtes Protokoll mit hängendem NE2000: ausgelassen und gemeldet,
`SETUP /HW` nach Kartentausch RTL8139 -> NE2000, `fsck.fat` sauber) und in
86Box (386DX/40, AHA-154xC, NE2000 ISA 300h/IRQ 3: `SETUP /HW` findet
AHA154X, NE2000 und TCPIP, die übrigen ISA-Proben ohne Hänger; CONFIG.SYS
8,1 -> 5,2 KB).

Mehrere aktive Zeilen desselben Treibers (je Karte oder Kanal eine, z. B.
`AIC7XXX.SYS`) und Treiber, die HW.LST nicht kennt, bleiben seit 6.9
(28.12.2026) auch innerhalb der Marken stehen; vorher behielten `/HW` und
das Aktualisieren nur die erste und warfen fremde Treiber dort weg.

**Neue PCI-Karten beim Start** (6.9, Entscheidung des Nutzers, 28.12.2026:
„Beim Start erkennen und anbieten“): `CMD /P` ruft vor der AUTOEXEC.CMD
`\DOS\SYSTEM\NEWHW.EXE` auf (`apps/task_newhw.c`, 10 KB, Diskette 1), aber
nur bei vorhandenem PCI-Bus. Es vergleicht die Karten mit
`\DOS\SYSTEM\PCI.LST` (Zeilen `vvvv:dddd ccsspp`, vom letzten Start) und
sucht zu einer neuen in HW.LST einen Treiber, der nicht geladen ist:

    Neue Hardware gefunden:
      VIA VT83C572/82C586 (USB-Controller), Treiber UHCI.SYS
    Treiber in die CONFIG.SYS eintragen und laden (J/N)?

- **J:** `SETUP /HW /NEU Treiber …` trägt ohne Dialog nur diese Treiber ein,
  bei USB dazu `USBD.SYS` und die Klassentreiber, bei der ersten Netzkarte
  `TCPIP.SYS`; alte Fassung `CONFIG.BAK`, danach lädt es sie gleich
  (nächster Absatz). Sonst bleibt der Zustand jeder Treiberzeile samt Schaltern; nur der PCI-Treiber einer
  ausgebauten Karte wird zur REM-Zeile, wenn er keine Schalter hat.
- **N** oder ESC: die Karte gilt als bekannt, die Frage kommt nicht wieder
  (`SETUP /HW` geht weiter jederzeit).
- 30 Sekunden keine Taste: der Start läuft weiter, die Frage kommt beim
  nächsten Mal wieder.

Ohne `PCI.LST` (erster Start) legt es die Liste nur an und fragt nicht.
Karten ohne passenden Treiber und Treiber mit Erkennung `HAND` meldet es
nicht. Es läuft nicht im Notstart (F5), bei Einzelschritt (F8) und beim Start
von Diskette oder CD. Eine zweite gleiche Karte und ISA-Karten erkennt es
nicht. Geprüft in QEMU (UHCI, OHCI, RTL8139: neu, J, N, keine Antwort,
unverändert, ausgebaut, zwei auf einmal, Wechsel UHCI -> OHCI, englisch,
eigene Schalter, zwei AIC7XXX-Zeilen und fremder Treiber bleiben) und in
86Box (486SP3C, DX2-66, 16 MB, AHA-2940U: erster Start ohne USB-Karte still,
dann VIA VT83C572 -> UHCI, danach getauscht gegen OPTi 82C861 -> OHCI,
UHCI als REM; jedes Mal nach dem Neustart USB-Stick als D:).

**Laden ohne Neustart** (6.9, 30.12.2026, Wunsch des Nutzers): `NEWHW` und
`SETUP /HW` schreiben erst die `CONFIG.SYS` auf die Platte und laden dann
wie `DEVLOAD` alles, was darin neu aktiv ist, in der Reihenfolge des Starts
(`BASEDEV=` zuerst; `load_new` in `apps/task_setup.c`):

- USB: `USBD.SYS`, Host-Treiber und Klassentreiber; Platten bekommen gleich
  ihre Laufwerke. NEWHW gibt dann `ERRORLEVEL` 4 zurück, und `CMD /P` prüft
  sie wie beim Start. Beim nächsten Start können die Buchstaben andere sein.
- Netz: `TCPIP.SYS` nimmt eine weitere oder getauschte Karte im Betrieb an,
  DHCP läuft von selbst. `SETUP /HW` holt nach dem ersten Laden die Zeilen
  `HOSTNAME /LOAD` und `FIREWALL /LOAD` der AUTOEXEC.CMD nach; ein mit
  `RUN=` eingetragener Dienst NETBIOS startet ebenfalls nach.
- Ton: der Kernel kennt nur eine Soundkarte; wie beim Start gilt die, deren
  Zeile weiter vorn steht, ein anderer Treiber macht dafür Platz.

Ein **Neustart** wird nur noch angeboten, wenn ein Treiber sich nicht laden
lässt oder es im Betrieb nicht geht (`EMU387.SYS`), seit 6.10 nicht mehr für
einen Plattencontroller am PCI-Bus ohne Laufwerk (`LN_NODEV`); die `CONFIG.SYS` ist dann
schon fertig, **N** arbeitet ohne den Treiber weiter. Treiber ausgebauter
Karten bleiben bis zum nächsten Start im Speicher.
Eine ISA-Karte und eine PCI-Karte dürfen nicht denselben IRQ haben: im BIOS
den IRQ der ISA-Karte für „Legacy ISA“ reservieren, sonst hängt der Rechner
(gemessen mit AHA-154x und DC-390 auf IRQ 11, mit und ohne Neustart gleich).
Geprüft in QEMU (UHCI mit Stick, RTL8139 mit DHCP und PING, Tausch gegen
E1000 mit 4 MB, zweite Karte PCnet, Platten an VirtIO und AM53C974 samt
CHKDSK, SB16 -> ES1370, VMSVGA mit Oberfläche, zerstörter Treiber
mit J, N und ohne Antwort, englisch, `SETUP /HW` mit NE2000 am ISA-Bus und
mit E1000 und AM53C974) und in 86Box: P3B-F mit Stick, S3 Trio3D,
ES1371 und RTL8139 auf einmal, danach Matrox Millennium und DC-390 mit
Platte (Dateien geschrieben, CHKDSK sauber); 386DX/40 mit 4 MB und NE2000
über `SETUP /HW`.

`CONFIG.SYS` auf der Diskette lädt beide Plattentreiber; was keine Hardware
findet, wird wieder entladen.

Im Stammverzeichnis liegen nur `ATDOS.SYS`, `CMD.EXE`, `CONFIG.SYS`,
`AUTOEXEC.CMD` (und auf Diskette 1 `ATSYS.COM` und `SETUP.ID`). Wie bei OS/2 (`\OS2`,
`\OS2\BOOT`, `\OS2\DLL`) getrennt:

- `\DOS\COMMAND` – was man in der Befehlszeile aufruft: `LESS`, `GREP`, `XCOPY`,
  `CHKDSK` … (seit 6.10, vorher in `\DOS`; Suchpfad
  `X:\DOS\COMMAND;X:\DOS;X:\`, SETUP und SYS räumen die alten Dateien weg,
  `docs/SYSTEM-DATEN.md` „Textprogramme“)
- `\DOS` – die Programme der Oberfläche, zugleich Windows-Verzeichnis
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

In 86Box als Diskette A: einlegen, beliebige Maschine ab 386 mit VGA
(für den 286 gibt es die Linie `5.x`).

## Zusatz-CD mit freien DOS-Programmen

`tools/mkzusatz.py` (6.8, 27.12.2026, Wunsch des Nutzers) baut eine eigene
Daten-CD mit 21 freien DOS-Programmen aus dem Archiv von FreeDOS 1.4, die in
der DOS-Box laufen: DEBUG, Insight, NASM, FASM, Regina REXX (mit DOS/32A
statt DOS4GW), Lua, bc, Lynx, Links, der Packet-Treiber NE2000,
NANSI.SYS, Doszip, DosView und die Spiele Zmiy, Sudoku86, Vitetris, Wing,
Kraptor, Mirror Magic, Dungeon Crawl und NetHack. Auf der CD: `\PROG`
(Programme mit Lizenztext), `\QUELLEN` (Quelltexte), `LIESMICH.TXT` und
`INSTALL.CMD`, das alles nach `C:\ZUSATZ` kopiert.

    python3 tools/mkzusatz.py build/zusatz.iso

Fertig zum Herunterladen: Release `zusatz-1`
(<https://github.com/chaos7x/alt-dos/releases/tag/zusatz-1>), getrennt von
den AT-DOS-Releases und nie das neueste. Es entsteht über den Workflow
`.github/workflows/zusatz.yml` (nur von Hand, Text in
`docs/releases/zusatz-1.md`); für eine neue Fassung `docs/releases/zusatz-2.md`
anlegen und ihn mit `zusatz-2` starten, Vorhandenes überschreibt er nicht.

Im Repository liegt nur die Liste mit Prüfsummen, kein fremdes Programm; die
CD gehört nicht zu den Setup-Disketten. bzip2 von FreeDOS steht nur noch auf
`zusatz-1`, seit 27.12.2026 hat AT-DOS ein eigenes (`BZIP2`). Neue
Programme nur, wenn sie in der Box laufen, der Quelltext beiliegt und die
Lizenz die Weitergabe erlaubt (kein GPL-3-only, kein DOS4GW).
`tools/mkiso.py` legt dafür ohne `--boot` eine reine Daten-CD an.

## Zusatz-Programme auf der Setup-CD

Seit 27.12.2026 (6.8, Wunsch des Nutzers: „Auswahl-Menü um Setup“) liegen
dieselben 21 Programme und das ReelMagic-Paket (`docs/REELMAGIC.md`) auch auf
`atdos-cd.iso`, im Verzeichnis `\ZUSATZ`. Die Setup-Disketten bleiben ohne.
Das Auswahlmenü ist `\ZUSATZ\ADDONS.EXE` (`apps/task_addons.c`), nur auf der
CD; SETUP ruft es auf:

- **Neu einrichten oder aktualisieren:** die Seite „Setup ist bereit“ hat
  zwei Punkte, „AT-DOS einrichten“ (vorgewählt) und „Zusatz-Tools
  installieren ...“ (6.9, Wunsch des Nutzers, 28.12.2026; in 6.8 kam die
  Liste immer; `ready_menu` in `apps/task_setup.c`). Erst der zweite öffnet
  die Liste zum Ankreuzen (nach Gruppen, Größe je Programm, benötigter und
  freier Platz; nichts vorgewählt) und kehrt danach auf die Seite zurück.
  `ADDONS X: /PICK` legt die Auswahl als `X:\ADDONS.SEL` ab (beim nächsten
  Öffnen wieder angekreuzt), nach den Dateien von AT-DOS kopiert
  `ADDONS X: /COPY` und löscht sie. Von den Setup-Disketten gibt es den Punkt
  nicht, sie enthalten keine Zusatz-Tools.
- **AT-DOS ist schon auf der Platte:** nach der Begrüßung fragt SETUP erst,
  was geschehen soll: AT-DOS einrichten oder aktualisieren, nur
  Zusatz-Programme, Computer neu starten (`cd_menu`).
- **Im laufenden System:** `D:\ZUSATZ\ADDONS` (Laufwerk der CD). Das Ziel
  sucht es selbst und fragt nur bei mehreren Laufwerken mit AT-DOS.

Ziel ist `\ZUSATZ\NAME`, bei ReelMagic wie mit dessen `INSTALL` `\RMAGIC`,
`\DOS\SYSTEM\VRMAGIC.SYS` und eine Zeile in der `CONFIG.SYS`. LYNX und LINKS
nehmen den Packet-Treiber NE2000 mit. Was schon da ist, hat einen Haken, wird
aber nicht vorgewählt (Spielstände und Einstellungen würden überschrieben);
nur ReelMagic ist dann vorgewählt, weil der Treiber zum Kernel passen muss.
Beim Aktualisieren merkt SETUP es deshalb auch ohne Besuch der Liste vor
(`ADDONS X: /KEEP`) und sagt das auf der Seite „Setup ist bereit“.

Gebaut wird `\ZUSATZ` von `tools/mkzusatz.py --setup`: Programme, Quelltexte
(`\ZUSATZ\QUELLEN`), `LIESMICH.TXT`/`README.TXT` und die Liste `ADDONS.LST`
(Gruppen und englische Titel in `GRUPPEN`). build.sh nimmt nur Pakete, die in
`build/zusatz` liegen; `ZUSATZ=1 ./build.sh` lädt fehlende, `ZUSATZ=0` lässt
alles weg. Die CI lädt mit Zwischenspeicher. Fehlt ein Paket oder stimmt seine
Prüfsumme nicht, baut die CD ohne die FreeDOS-Programme weiter (nur
ReelMagic) und der Lauf zeigt eine Warnung. Die CD ist damit rund 112 MB groß
(vorher 9), knapp die Hälfte davon Quelltexte.

Geprüft in QEMU: leere Platte mit FAT und HPFS, deutsch und englisch (alle 23
Pakete), Inhalte gegen die CD verglichen, `fsck.fat` und `hpfsck.py` sauber,
NetHack von der Platte; nachträglich über das Menü; Aktualisieren mit
Umwandlung in HPFS; Diskette 1 mit CD; zu wenig Platz; CD ohne die
FreeDOS-Programme. Reine Programmlogik, daher ohne 86Box.
Der Punkt „Zusatz-Tools installieren ...“ (6.9) in QEMU: neu mit und ohne
Auswahl, deutsch und englisch, Aktualisieren mit vorhandenem ReelMagic,
Diskette 1 (Seite wie bisher, ohne den Punkt).

## Start von Festplatte

Der Bootsektor der Partition (`boot/hdboot.asm`) sucht `ATDOS.SYS` im
Stammverzeichnis und folgt der FAT-Kette – die Datei darf also zerstückelt
liegen. Gelesen wird per BIOS über CHS; Sektoren hinter Zylinder 1023
(ab knapp 8 GB) lesen MBR, FAT16- und HPFS-Bootsektor seit 6.6 über die
LBA-Erweiterung (INT 13h/42h) – alte BIOS ohne sie bleiben beim CHS-Weg
(der FAT32-Bootsektor nutzt LBA schon immer, wenn das BIOS es kann).
AT-DOS startet auch von einem logischen Laufwerk: über den eigenen MBR
(FDISK, aktives logisches Laufwerk) oder jeden fremden Bootmanager; SYS
berichtigt dafür den Partitionsanfang im Bootsektor
(`docs/HPFS-NTFS.md` „Start von einem logischen Laufwerk“).

Die Plattentreiber stehen in `CONFIG.SYS` auf eben der Platte, die sie erst
lesbar machen. Wie bei OS/2 liest der Kernel deshalb noch im Real Mode über
das BIOS `CONFIG.SYS` und alle `DEVICE=`-Dateien vor (höchstens 30 KB, aus dem
Stammverzeichnis, `\DOS\SYSTEM` oder `\DOS`). Danach erkennt er die Startpartition an Startsektor
und Seriennummer; sie wird immer `C:` (die übrigen Laufwerke rücken in ihrer Reihenfolge nach) und das erste Laufwerk der Programme. `A:` wird dann
erst beim ersten Zugriff eingehängt.

Zwei Wege auf die Platte:

- **SETUP** von den Setup-Disketten oder der Setup-CD `atdos-cd.iso`
  (siehe „Bauen“); startet der Rechner nicht von CD, genügen Diskette 1
  und die CD. Liegt das Ziel auf der ersten Platte und hat deren
  MBR keinen Startcode (Partition nicht mit FDISK angelegt, z. B. mit
  mtools oder Linux), fragt SETUP vor dem Kopieren und schreibt dann den
  Standard-Startcode über `FDISK /MBR`; die Partitionstabelle bleibt
  (21.12.2026, Entscheidung des Nutzers). Erkannt wird das Ziel am
  gleichen Startsektor, nicht am BPB-Feld „versteckte Sektoren“ (das
  setzen fremde Formatierer oft auf 0, SYS berichtigt es erst). Ist
  auf der ersten Platte keine Partition aktiv, setzt SETUP das Ziel
  ohne Frage aktiv; eine schon aktive Partition bleibt, wie sie ist
  (21.12.2026, Entscheidung des Nutzers).
- **Fertige Platte:** `build/atdos-hd.img` (im Release als
  `atdos-hd.zip`), 63 MB, Geometrie 130 Zylinder / 16 Köpfe / 63 Sektoren.
  In 86Box als IDE-Platte einhängen und im BIOS-Setup als Typ „User“ mit
  dieser Geometrie eintragen.
- **Fertige Platte mit 600 MB als VHD:** `build/atdos-hd600.vhd` (im
  Release als `atdos-vhd.zip`), derselbe Inhalt, FAT16 mit 16-KB-
  Clustern, Geometrie 1219/16/63. Dynamische VHD: die Datei ist nur so
  groß wie der Inhalt (rund 10 MB) und wächst beim Schreiben. Für 86Box,
  VirtualBox, Hyper-V und QEMU (`-drive file=atdos-hd600.vhd,format=vpc`).
  Gebaut mit `tools/mkvhd.py` (Rohabbild -> VHD, Geometrie in der
  Fußzeile wie in der Partitionstabelle). HPFS: `CONVERT C: /FS:HPFS`.
  In 86Box geprüft (P3B-F, IDE-Master 1219/16/63): Start, C: FAT16
  599 MB über IDE.SYS, Schreiben + CHKDSK sauber, danach liest
  qemu-img die gewachsene Datei (18 MB), fsck.fat sauber.
- **Vorhandene FAT16-Partition:** Unter MS-DOS von der AT-DOS-Diskette
  `ATSYS D:` aufrufen. Es kopiert alle Dateien der Diskette (auch die
  versteckte `ATDOS.SYS`) ins Stammverzeichnis, dazu `\DOS`, `\DOS\COMMAND`, `\DOS\SYSTEM` und `\DEMO`, und ersetzt
  den Code im Bootsektor; der BPB bleibt. Laufwerke mit `IO.SYS`, `MSDOS.SYS` oder
  `IBMBIO.COM` lehnt es ab. Danach muss die Partition aktiv sein (FDISK) und
  die Platte die erste Festplatte des BIOS.

Achtung: `ATSYS` überschreibt eine vorhandene `CONFIG.SYS` im Stammverzeichnis.

