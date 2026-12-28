# Hilfe (WINHELP.EXE, 6.6)

Wunsch des Nutzers (12.12.2026): „Fehlt nicht noch winhelp?“ – bis dahin
zeigte `WinHelp()` (gui/misc.c) nur den Hinweis „Die Hilfe (WINHELP) gibt
es unter AT-DOS noch nicht“. Ziel: Hilfedateien von Windows 3.0/3.1
(`.HLP`) anzeigen, und Win16-Programme rufen sie wie unter Windows über
`WinHelp()` auf (F1, Menü „Hilfe“).

## Aufbau

- **WINHELP.EXE** ist ein eigenes Programm der Oberfläche (FX-Prozess mit
  `atgui`, wie NOTEPAD – `docs/GUI-NATIV.md`), kein Win16-Programm und
  nicht in GUI.EXE eingebaut (DGROUP von GUI.EXE ist knapp, eine
  abstürzende Hilfedatei reißt so die Oberfläche nicht mit). Der Name ist
  der von Windows, damit Programme, die `WINHELP.EXE datei` per WinExec
  starten, unser Programm finden (wie NOTEPAD, CONTROL).
- `apps/hlpfile.c` liest das Dateiformat, `apps/task_winhelp.c` zeigt an.
  Die Datei wird nicht ganz geladen (sie kann mehrere MB groß sein):
  Verzeichnis, `|SYSTEM`, `|FONT`, `|Phrases` und `|CTXOMAP` beim Öffnen,
  `|TOPIC` blockweise (Zwischenspeicher für zwei entpackte 16-KB-Blöcke in
  eigenen Segmenten), `|CONTEXT`- und `|KWBTREE`-Seiten bei Bedarf.
- **Anbindung:** `WinHelp(hwnd, datei, befehl, daten)` in GUI.EXE legt den
  Auftrag (Datei, Befehl, Daten bzw. Stichwort) in einem kleinen Puffer
  ab. Läuft schon ein Hilfefenster (Klasse `MS_WINHELP`, wie Windows),
  bekommt es eine registrierte Nachricht und holt den Auftrag über die
  neue Kernfunktion `GnHelpReq` ab; sonst startet `WinHelp()`
  `WINHELP.EXE` losgelöst, das den Auftrag beim Start abholt.
  `HELP_QUIT` schließt das Fenster, wenn kein anderes Programm es mehr
  braucht.

## Dateiformat (eigene Umsetzung)

Quellen: Beschreibungen des Formats (helpfile.txt von M. Winterhoff zu
helpdeco, „Windows Undocumented File Formats“) und der Nachbau in Wine
(`programs/winhlp32/hlpfile.c`, LGPL) – **nur als Anschauung**, kein Code
übernommen (Projektregel zu Wine). Was gebraucht wird:

- Kopf (Kennung 00035F3Fh), internes Dateisystem als B+-Baum (Seiten
  „z4“), interne Dateien mit 9-Byte-Kopf.
- `|SYSTEM`: Version (3.0 = Minor ≤ 16, 3.1 = 21; WinHelp 4 ab 33 nur,
  soweit das Format gleich ist), Blockgröße 2 KB/4 KB, LZ77 ja/nein,
  Titel, Inhaltsthema, Makros beim Öffnen.
- `|TOPIC`: Blöcke mit 12-Byte-Kopf, LZ77 (Kennbyte, 12-Bit-Abstand,
  4-Bit-Länge + 3) auf 16 KB; Verkettung über TOPICLINK, Datensätze
  Themenkopf (02h), Absatz (20h, 3.0: 01h), Tabelle (23h).
  Themenposition = (Block << 14) + Abstand, Themenoffset (für `|CONTEXT`,
  `|KWDATA`, `|CTXOMAP`) = (Block << 15) + Zeichen davor im Block.
- `|Phrases` (3.0 unverpackt, 3.1 LZ77): Bytes 1–0Fh leiten eine Phrase
  ein, ungerade Nummer = Leerzeichen danach.
- `|FONT` (altes Format): Schriftname, halbe Punkte, fett/kursiv/
  unterstrichen, Farbe.
- `|CONTEXT` (Hashwert -> Themenoffset, Hash wie WinHelp: ×43 + Zeichenwert),
  `|CTXOMAP` (Kontextnummer -> Themenoffset, für `HELP_CONTEXT`),
  `|KWBTREE`/`|KWDATA` (Stichwörter für „Suchen“), `|TTLBTREE` (Titel).
- Absätze: Abstand davor/danach, Einzug links/rechts/erste Zeile,
  Ausrichtung, Tabstopps, Rahmen; Befehle Schrift (80h), Zeilenumbruch
  (81h), Absatzende (82h), Tabulator (83h), Bild (86h–88h), Ende Sprung
  (89h), geschütztes Leerzeichen/Trennstrich (8Bh/8Ch), Makro (C8h/CCh),
  Sprung/Popup (E0h–E7h, EAh–EFh in andere Datei/Fenster).

## Stufen

1. **Lesen und Anzeigen:** Datei öffnen, Inhaltsthema zeigen, Schriften,
   Farben, Absatzformate, Zeilenumbruch, Bereich ohne Bildlauf, Bildlauf
   (Maus, Tasten), Knöpfe „Inhalt“, „Zurück“, „<<“/„>>“ (Blättern),
   Menü Datei (Öffnen, Beenden).
2. **Sprünge, Popups, Suchen, WinHelp():** Hotspots (grün, unterstrichen
   bzw. punktiert), Klick und Tab/Eingabe, Popup-Fenster, Sprung in andere
   Dateien, Verlauf („Bisher“), „Suchen“ mit Stichwortliste und
   Themenliste, `WinHelp()` mit `HELP_CONTEXT`, `HELP_CONTENTS`/
   `HELP_INDEX`, `HELP_SETCONTENTS`, `HELP_CONTEXTPOPUP`, `HELP_KEY`,
   `HELP_PARTIALKEY`, `HELP_MULTIKEY` (als Stichwort), `HELP_COMMAND`
   (nur bekannte Makros), `HELP_FORCEFILE`, `HELP_HELPONHELP`,
   `HELP_QUIT`.
3. **Bilder, Tabellen, Makros, Drucken:** Bitmaps (`lp`/`lP`, RLE/LZ77,
   auch `|bmN`), Hotspots in Bildern (SHG), Tabellen, die üblichen Makros
   (JumpId, PopupId, JumpContext, CreateButton, BrowseButtons, ExecProgram
   …), Drucken des Themas, Kopieren in die Zwischenablage.

Nicht vorgesehen: Volltextsuche (WinHelp 4/MediaView), `.CNT`-Inhalts-
dateien von Windows 95, Hall-Komprimierung (`|PhrIndex`), DLL-Makros
(RegisterRoutine) – später nach Bedarf.

## Stand (12.12.2026)

Stufe 1 und 2 umgesetzt, aus Stufe 3 Bilder, Tabellen und die üblichen
Makros (`apps/hlpfile.c`, `apps/task_winhelp.c`, `WINHELP.EXE` auf
Diskette 4 in `\DOS`):

- Hilfedateien von Windows 3.1 (Minor 21) mit und ohne LZ77, Phrasen,
  altes `|FONT`-Format; seit 15.12.2026 auch Dateien von Windows 3.0
  (Minor 15, siehe unten).
- Darstellung: Bereich ohne Bildlauf und Textbereich als eigene Fenster
  (`HlpView`), Absatzformate, Tabstopps vom Rand aus (hängender Einzug
  als stiller Tabstopp), Tabellen, Zeilenumbruch an Wörtern; Breiten
  über die neue Kernfunktion `GetCharWidth`. Bilder (`|bmN`, DIB und
  DDB, RLE/LZ77/beides) über `SetDIBitsToDevice` in Streifen, bis 16
  Bilder im Zwischenspeicher; Bilder, die sich nicht lesen lassen
  (Metadateien), als „[Bild]“.
- Sprünge und Popups (auch in andere Dateien, z. B. GLOSSARY.HLP;
  danach wird die Hauptdatei wieder geöffnet), Makro-Hotspots, Tab/
  Umschalt+Tab und Eingabe, Popup per Tastatur unter dem Hotspot.
- Knöpfe Inhalt, Suchen, Zurück, Bisher, << / >> (nur nach
  `BrowseButtons()`), eigene Knöpfe per `CreateButton` (bis 6); Makros
  JumpId/JI, PopupId/PI, JumpContext/JC, PopupContext/PC, JumpKeyword/
  JK, Contents, JumpContents, SetContents, Back, History, Search, Next,
  Prev, Exit, BrowseButtons, CreateButton/CB, DestroyButton/DB,
  EnableButton/EB, ExecProgram/EP, HelpOn.
- `WinHelp()` (gui/misc.c): bis 4 Aufträge in einem eigenen Segment
  (DGROUP von GUI.EXE wächst nicht), Pfad über `OpenFile`, Fenster der
  Klasse `MS_WINHELP` bekommt `WM_USER + 700h`, sonst Start von
  `X:\DOS\WINHELP.EXE`; WINHELP holt die Aufträge mit `GnHelpReq`.
  `HELP_QUIT` schließt erst, wenn kein Programm die Hilfe mehr braucht.
- Aufruf von Hand: `WINHELP datei [-i kontextnummer | -k stichwort]`.
- Kopieren (Bearbeiten, Strg+C, Strg+Einfg, 14.12.2026): Text des ganzen
  Themas (Kopf- und Textbereich) in die Zwischenablage, in der Codepage
  (die Ablage des Kerns ist OEM, wie `SetClipboardData` in gui/edit.c).

Office-Hilfen (14.12.2026, Hilfedateien von Office 4.3c):

- Suchen: Listenfelder der Oberfläche fassen 500 Einträge, Word hat 1.843,
  Excel 4.188 Stichwörter. Die Liste zeigt daher ein Fenster von 440
  Einträgen um die Fundstelle (`hlp_kw_enum_at`: B+-Baum bis zur Blatt-
  seite absteigen, zwei Seiten zurück) und lädt beim Tippen und am Rand
  (Pfeiltasten) nach. `hlp_kw_find` sucht ebenso ab der Fundstelle.
  Die Reihenfolge der Stichwörter ist die von `lstrcmpi` (Umlaute beim
  Grundbuchstaben); zum Absteigen genügt ein ungefährer Vergleich.
- Tabellen: mehrere Absätze einer Zelle stehen untereinander, jede Spalte
  beginnt oben in der Zeile (Inhaltsseite von Excel: Symbol links, Text
  rechts).
- Eingebettete Fenster `{ewl SHARERES, T3EWCLASS, …}` (Word, Excel): die
  Bitmap `dllres:DATEI.DLL:NAME[:x:y:b:h]` wird selbst aus der NE-Datei
  gelesen (Ressourcentabelle, RT_BITMAP, Ausschnitt; die DLL wird nicht
  geladen), gesucht neben der Hilfedatei, im Windows-Verzeichnis und in
  `SYSTEM`; Magenta gilt als durchsichtig. Ein Makro davor (`$-!makro$`)
  macht das Bild anklickbar (`%c` = Komma, `qchPath` = Hilfedatei).
  Knöpfe aus `FDefineButton` (`$$button:…`), Systembitmaps und Mauszeiger
  zeigen nichts.
- Behoben: eigene Knöpfe (`CreateButton`) lagen hinter dem Feld `hbtn` –
  `ID_BTN` 206 statt 210; je nach Speicherlage wurde dadurch das
  Fenster des Kopfbereichs versteckt.
- Makros aus DLLs (`RegisterRoutine`, z. B. `IFJ` in Excel) bleiben ohne
  Wirkung.
- Hotspots in Bildern (SHG, 14.12.2026): hinter den Bilddaten stehen
  Anzahl, Größe der Makrodaten, je Stelle 15 Byte (Art, x, y, b, h,
  Hash), dann die Makros und je Stelle Name und Ziel. Arten E2/E6
  Popup, E3/E7 Sprung, C8/CC Makro. WINHELP legt sie als unsichtbare
  Verweise über das Bild (Tab springt hin, Klick folgt). Geprüft mit
  EQNEDIT.HLP („Praktisches Beispiel“ -> Popup „Vergrößerte Ansicht“).
- Tabellen: Einträge, die nur aus Endemarken bestehen (FFh), belegen
  keinen Platz (Inhaltsseite von EQNEDIT.HLP).

- Drucken (Datei > Thema drucken, 14.12.2026): auf dem Standarddrucker
  der Oberfläche (`GuiCreateDC` mit leerem Gerätenamen, wie Win16-
  Programme über `print.c`, Spooler PRINT). Das Thema wird für die
  Breite der Seite (Rand 1/2 Zoll) in Bildpunkten des Bildschirms neu
  gesetzt und mit Druckerauflösung / Bildschirmauflösung gestreckt
  ausgegeben: Schriften in Druckergröße, Bilder in Bändern über
  `StretchDIBits`, Hotspots nicht. Seitenumbruch vor der ersten Zeile,
  die nicht mehr ganz passt; Schrift schwarz auf Schwarzweißdruckern.
  Geprüft in QEMU mit PCL-Drucker an LPT1 (`-parallel file:`):
  Inhaltsseite von WINWORD.HLP mit Bildern (1 Seite), Word-Index
  (34 Seiten).
- Grenze: Themen über 32.000 Bildpunkte Höhe (Word-Index) laufen über
  die 16-Bit-Koordinaten; am Bildschirm wie im Druck endet das Thema
  dort (Druck ~34 Seiten). Vorher übersprang der Druck solche Themen
  still.

- Dateien von Windows 3.0 (15.12.2026, Minor ≤ 16): `|TOPIC` in Blöcken
  zu 2 KB ohne LZ77; Positionen sind Abstände in `|TOPIC` samt
  Blockköpfen (ein Satz läuft über den Kopf des nächsten Blocks
  hinweg), Vor/Zurück im Satz relative Byteabstände. `hlp_link`
  schreibt sie auf feste Positionen um, ebenso die Blätter-Verweise im
  Themenkopf (dort Themennummern). Themennummern -> Position über
  `|TOMAP` (Eintrag 0 = Inhalt); Sprünge/Popups E0h/E1h tragen die
  Themennummer. `|KWDATA`, `|CTXOMAP`, `|TTLBTREE` enthalten die
  Position des Themenkopfs direkt. Absätze 01h ohne Größenangaben,
  Absatzformat 2 Byte weiter hinten; kein Kopfbereich ohne Bildlauf;
  Bilder heißen `bmN` (ohne `|`), sonst wie 3.1. Geprüft in QEMU mit
  den Hilfedateien von Windows 3.0 (deutsch, Upload des Nutzers):
  NOTEPAD.HLP (Sprung, Popup, Suchen), WINHELP.HLP und PROGMAN.HLP mit
  Bildern; alle elf Dateien lassen sich vollständig durchlaufen.
  Format nachgelesen in Wine (`winhlp32/hlpfile.c`, LGPL, nur als
  Anschauung), eigener Code.

- Makros eines Themas (23.12.2026, vom Nutzer gemeldet: Office-Ratgeber
  blieb leer): hinter dem Titel im Themenkopf stehen, je mit 0 am Ende,
  Makros, die beim Anzeigen laufen (`show_pos`). MSOFFCUE.HLP und
  MSOFFWEL.HLP (Office 4.3c) beginnen mit einem leeren Thema, das nur
  `JI("msoffcue.hlp>big",…)` enthält. Zweite Fenster gibt es nicht, der
  Sprung ersetzt das Thema im Hauptfenster; `CloseWindow` und `HelpOnTop`
  werden übergangen. Ein so übersprungenes Thema kommt nicht in „Zurück“
  und „Bisher“ (sonst führte „Zurück“ gleich wieder vorwärts). Bis 4
  Stufen, je 512 Byte in einem eigenen Segment. In Popups laufen sie nicht.
  Dazu `ChangeButtonBinding`/`CBB` und `IfThen`, dieses nur mit
  `IsWinWordHelp()`, `IsExcelHelp()`, `IsPowerHelp()`, `IsAccessHelp()`;
  `Get…Help()` liefert den Pfad (eigener Ersatz für OHELP.DLL: neben dem
  Programm aus `[Extensions]` der WIN.INI, neben der Hilfedatei, im
  Unter- oder Nachbarverzeichnis). Fehlt das Programm, geschieht nichts.
  „Zurück“ führt nach einem Makro-Sprung auch in die vorige Datei. Geprüft
  in QEMU mit MSOFFCUE, MSOFFWEL, WINWORD, MAINXL, VBA_XL und MPLAYER.HLP.

Offen (Thema am 15.12.2026 vom Nutzer abgeschlossen, Reste bei Bedarf
später): Metadateien, Themen über 32.000 Bildpunkte, Bilder links/rechts umflossen, Fenster aus
`|SYSTEM` (Größe/Lage, zweite Fenster).

## Eigene Hilfe (6.8, 26.12.2026)

Entscheidung des Nutzers, 26.12.2026: Hilfe zu den eigenen Programmen
gehört in die 6.8. Eine Datei je Sprache, `\DOS\ATDOSDE.HLP` und
`\DOS\ATDOSEN.HLP` (zusammen 85 KB, Diskette 7 und Platte), 44 Themen.

- **Texte**: `hlp/de/*.txt` und `hlp/en/*.txt` (UTF-8), dieselben Themen
  in beiden. `@thema NAME Titel`, `@stichwort a; b`, `== Zwischentitel`,
  `* Punkt`, `Begriff :: Erklärung`, `[[NAME|Text]]` Sprung,
  `{{NAME|Text}}` Popup, `**fett**`, Leerzeile trennt Absätze.
  `@nur 6` bzw. `@nur 7` bis `@alle`: nur für 5.x/6.x bzw. nur für 7.x
  (`mkhlp.py --linie 7`), auch um ganze Themen.
- **Übersetzer** `tools/mkhlp.py` (eigener Code nach „Dateiformat“ oben):
  schreibt das Format von Windows 3.1 mit LZ77, Schriften, Stichwörtern,
  Kontextnummern und `<<`/`>>`. Er bricht den Bau ab, wenn ein Verweis ins
  Leere geht oder eine Nummer aus `include/athelp.h` kein Thema hat.
- **Nummern** in `include/athelp.h` (`HLP_*`), nur hinten anhängen.
- **Programme der Oberfläche**: `guihelp.c` (`HELPAPPS` in build.sh).
  `GuiHelpMenu(menü, HLP_X, 1)` hängt „Inhalt F1“ an und bedient Menü und
  Taste ganz allein, `GuiHelpKey(HLP_X)` nur die Taste (Fenster ohne
  Menü), ein Knopf mit der Nummer `GUI_IDHELP` geht ebenso. Terminal hat
  nur den Menüpunkt, F1 gehört dort der Gegenstelle. Den Dateinamen
  tauscht `nls/en/guihelp.po`.
- **Win16-Programme** (Paintbrush, Kartei, Minesweeper, Reversi, Ablage,
  Objekt-Manager): `AtHelp()` in `osfree/w16libc.c`, Menüpunkt
  `AT_IDHELP` aus `osfree/athelp16.h`.
- Fremde Programme nehmen `GuiWinHelp()` mit eigener Datei
  (`docs/GUI-REFERENZ.md`).
- Regel: ein neues Programm der Oberfläche bekommt ein Thema in beiden
  Sprachen, und wer Tasten oder Menüs ändert, zieht den Text nach.

Nicht angeschlossen: CONHOST (F1 gehört dem Programm darin), die Bereiche
der Systemsteuerung und Dialoge (nur das Thema des Programms). Das
Lernprogramm bleibt grau, es gibt keines.

Dabei in WINHELP behoben: `<<` und `>>` lagen beim Öffnen übereinander in
der Ecke, bis jemand die Fenstergröße änderte; nach einem Klick auf einen
Knopf blätterten die Tasten nicht mehr. Neu: Buchstabe allein drückt den
Knopf (I, S, Z, B, `<`, `>`), wie bei Windows 3.1. „Hilfe benutzen“ zeigt
unser Thema statt der WINHELP.HLP von Windows.

Geprüft in QEMU: F1 bzw. Menü in 29 Programmen (15 deutsch, 14 englisch),
Sprung, Popup, Stichwortsuche, Zurück. Mit der WINHELP.EXE von Windows
selbst sind die Dateien nicht gegengeprüft.

## Prüfung

Reine Programmlogik, in QEMU geprüft (12.12.2026): NOTEPAD.HLP und
WINFILE.HLP von Windows 3.11 (Inhalt, Sprünge, Popups aus GLOSSARY.HLP,
4-Bit-Bilder, Glossar-Knopf per CreateButton, Suchen mit Stichwort- und
Themenliste, Bisher, Zurück); F1 im Editor von Windows 3.11 (NOTEPAD.EXE
als Win16-Programm) startet über `WinHelp()` unsere Hilfe mit dem
Inhalt. 14.12.2026: WINWORD.HLP, MAINXL.HLP (3,2 MB) von Office 4.3c
(Inhalt mit Symbolen aus WORDRES.DLL, Suchen „Tabelle“ in 4.188
Stichwörtern, Sprung, Schaltflächenbilder im Text); Kopieren aus der
Hilfe und Einfügen im Editor von Windows 3.11. Hilfedateien und
Programme nur zum Testen unter /tmp/claude-0,
nie ins Repository.
