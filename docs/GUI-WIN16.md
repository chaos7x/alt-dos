<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Plan: Grafische Oberfläche und Win16 für AT-DOS

Stand: 15.11.2026, abgestimmt mit dem Nutzer; Stil/Shell austauschbar
nachgetragen 25.11.2026. Erster Code (GUI-Prozess, KERNEL/USER/GDI für
Win16) seit 25.11.2026, siehe „Stand: GUI-Prozess“.

Dieses Dokument ist ein Verlauf (älteste Abschnitte oben). Was heute
gilt, in Kürze:

## Überblick (Stand 17.12.2026)

- **Aufteilung** (6.8): Die Win16-Schicht liegt in `WIN16.DLL` und kommt erst
  mit dem ersten Windows-Programm in den Speicher (Abschnitt „WIN16.DLL“).

- **Umfang**: vom Windows-3.1-SDK sind 1.246 von 1.375 Exporten
  umgesetzt; was fehlt, sind fast nur Interna von Windows (Treiber-
  hilfen, WinOldAp, Debugger-Haken, STRESS.DLL). Dazu eingebaut: OLE 2
  (COMPOBJ, STORAGE, OLE2, OLE2DISP, OLE2NLS, TYPELIB), COMMDLG, DDEML,
  MMSYSTEM mit Aufnahme, WinG, WINSOCK, TOOLHELP. Zahlen und Liste:
  `docs/WIN16-TEST.md` „Stand heute“.
- **Verhalten**: 12 Messreihen gegen echtes Windows 3.1 (WfW 3.11),
  7.459 Fälle gleich, 0 ungeklärt (25.12.2026, auch Ellipsen, Bögen,
  Tortenstücke und runde Ecken mit breitem Stift).
- **Programme**: Office 4.3c (Word 6, Excel 5 mit VBA, PowerPoint 4,
  Access 2.0) samt OLE 2 In-Place, Office-Setup; Beigaben von WfW 3.11
  (Notepad, Write, PROGMAN, Datei-Manager,
  Systemsteuerung …); Shareware-Prüfsteine (`docs/WIN16-TEST.md`
  Teil C). Hilfe über WINHELP.EXE (`docs/WINHELP.md`), Drucken bis
  PostScript und Druck-Manager (Abschnitt „Drucken“), Klang/MCI
  (`docs/MULTIMEDIA.md`).
- **Offen** (`docs/FAHRPLAN.md`): Rückport nach 5.x, Win32s ganz am
  Ende von 6.x.

## Entscheidungen

- **Win16 nativ** ist die Schnittstelle der GUI. Alte Windows-3.x-Programme
  laufen direkt auf AT-DOS, ohne echtes Windows 3.1 (auch nicht in einer
  DOS-Box). Win16-Programme sind 16-Bit-Protected-Mode-Programme im
  NE-Format und passen zum Kernel (LDT je Task, Selektoren, 286-Code).
- **Die ganze Win16-Schicht läuft auch unter AT-DOS 5.x**: 286-Code,
  kooperativ, ohne Paging/V86. Auf 5.x bleibt „Programme bleiben 286“.
- **Eigener Prozess**: Die GUI wird bei Bedarf gestartet (`GUI` aus CMD,
  wie `startx`), läuft in einer eigenen Grafiksitzung, Alt+Esc führt zu
  CMD und den Boxen. Beendet sich die GUI, beendet sie ihre Programme.
  Startet man ein Win16-Programm aus CMD, startet die GUI mit.
- **Kein GUI-Code im Kernel** (DGROUP ist voll). Der Kernel liefert nur
  die Grundlagen (NE-Lader, DLLs, IPC).

## Aufbau

- Wie PM 1.x und Windows 3.x, nicht wie X: kein Protokoll je Zeichen-
  aufruf (auf dem 386 zu teuer). Der GUI-Prozess besitzt Bildschirm,
  Fensterliste und Eingabe; USER und GDI sind DLLs mit gemeinsamen Daten,
  jedes Programm zeichnet unter einer Sperre selbst in den Bildspeicher.
- Grafiktreiber als DLL mit IOPL-Segment im Ring 2 (wie OS/2 1.x) – geht
  auf 286 und 386 gleich, Programme bleiben im Ring 3.
- Beim Sitzungswechsel wird das Bild nicht gesichert, die GUI zeichnet
  alle Fenster neu (480 KB bei 800×600×256 wären auf 2 MB zu viel).

### WIN16.DLL (6.8, 25.12.2026)

Entscheidung des Nutzers (24.12.2026, `docs/FAHRPLAN.md` „6.8“): Wer nur
eigene Programme startet, zahlt nicht für Win16. GUI.EXE behält die eigene
Oberfläche (Fenster, GDI, Steuerelemente, Dialoge, Drucken, Ton, Server für
FX-Programme), alles andere liegt in `\DOS\SYSTEM\WIN16.DLL`: Tasks,
KERNEL-Exporte, NE-Lader, INT 21h, Haken, Metadateien, TOOLHELP, DDEML,
WINSOCK, OLE 2, WinG. Der Prozess bleibt derselbe; für Windows-Programme
ändert sich nichts.

- **Bau**: Beides wird in einem Lauf gelinkt (gemeinsame DGROUP, direkte
  Aufrufe, keine Zwischenstücke). Der Win16-Teil bekommt eigene Segment-
  klassen: Code `W16CODE` (`-nc=` für ganze Quellen, `#pragma code_seg` in
  `krnl.c` und `w16ldr.c`), ferne Daten `W16_DATA`. Danach nimmt
  `tools/w16split.py` diese Segmente aus GUI.EXE heraus. Dort bleiben leere
  Plätze zu 1 Byte, damit Selektoren und Relokationen stehen bleiben;
  WIN16.DLL ist eine NE-Datei mit denselben Segmentnummern und Inhalt nur in
  diesen Segmenten. Die englischen Texte (`tools/nls.py`) werden mit geteilt.
- **Laden**: `w16_stubs()` merkt sich beim Start die Plätze (Grenze 0) und
  setzt sie auf „nicht vorhanden“. `task_start()` ruft `w16_need()`: Plätze
  vergrößern, Inhalt lesen, Relokationen und Texte einsetzen. Die DLL bleibt
  bis zum Ende der Oberfläche geladen; `w16_on` sagt, ob sie da ist.
- **Zusammengehören**: Beide Dateien tragen dieselbe Kennung (CRC-32 des
  ungeteilten Programms, NE-Kopf + 8). Fehlt WIN16.DLL oder passt sie nicht,
  startet das Windows-Programm nicht, und eine Meldung nennt den Grund; die
  Oberfläche läuft weiter. GUI.EXE und WIN16.DLL also immer zusammen
  austauschen.
- **Grenze**: Die Oberfläche darf nur in WIN16.DLL hineinrufen, wo das ohne
  Windows-Programm nie geschieht. `gui/win16.txt` nennt die erlaubten Aufrufe
  mit Grund, jeder andere bricht den Bau ab. Für Funktionen, die beide Seiten
  rufen (Haken, DC-Vorgaben), steht in `gui/gui.h` ein Makro mit demselben
  Namen, das ohne WIN16.DLL den Vorgabewert liefert; die Aufrufstellen sind
  unverändert. Rutscht doch ein Aufruf durch, lädt `np_load` die DLL nach und
  schreibt „WIN16.DLL aus der Oberfläche gebraucht, CS … IP …“ ins GUI.LOG.
- **Neue Quelle**: Win16-Teile in `build.sh` in `W16FILES`, sonst in die
  Liste der Oberfläche. Programmierung wie bisher.

Gemessen (25.12.2026, vorher = Stand ohne Teilung):

| | vorher | jetzt |
|---|---|---|
| GUI.EXE | 1.062 KB | 704 KB |
| WIN16.DLL | – | 365 KB |
| „Programme, DLLs“ in MEM mit Notizen, 4 und 16 MB | 1.500 KB | 1.204 KB |
| frei + abgebbarer Cache mit 4 MB | 908 KB | 1.204 KB |

Geprüft in QEMU: Win16-Testreihe (RUNALL) mit 16 MB, mit 4 MB und mit
`LANG=EN` bytegleich zum Stand davor; Word 6 mit eingebetteter Excel-Tabelle
(eingebautes OLE 2) bildgleich; 2 MB mit Minesweeper; 19 eigene Programme
samt Menüs, ohne dass WIN16.DLL geladen wurde; fehlende und fremde
WIN16.DLL. In 86Box (386DX/40, 4 MB,
AHA-154xC) alle zwölf Reihen bytegleich zum Stand davor; GUI.EXE startet dort
in 1,6 statt 2,0 s (`GUI /REG`), ein kurzes Win16-Programm samt Oberfläche
braucht mit der DLL nicht länger als vorher (2,0 gegen 2,4 s, Uhr auf 1 s
genau, je fünf Läufe).

**Für 5.8 (286) geeignet**, noch nicht übertragen: Der Schnitt liegt an
Segmentgrenzen und braucht kein Paging. `SEG_REALLOC`, `SEG_TODATA`,
`SEG_TOCODE`, `SEG_NPHND` gibt es auf 5.x. Unterschiede dort: `SEG_ABSENT`
nimmt nur Codesegmente (die beiden Datenplätze bleiben dann mit Grenze 0
stehen, ohne Folgen), und jedes Segment braucht zusammenhängenden Speicher
bis 64 KB. `w16_fetch()` legt deshalb erst alle Plätze an und gibt sie bei
Mangel wieder her, bevor es liest. Der Gewinn wiegt auf dem 286 mehr, weil
dort ganze Segmente statt einzelner Seiten ausgelagert werden.

### Verzeichnisse im Repository (abgestimmt 25.11.2026)

Eigenes Verzeichnis `gui/` auf oberster Ebene (neben `apps/`, `drivers/`,
`atdoscm/`):

```
gui/
  kernel/   KERNEL.EXE-Ersatz für Win16 (Exporte, Speicher, Module)
  user/     USER: Fenster, Nachrichten, Steuerelemente, Dialoge
  gdi/      GDI-Kern: Zeichnen, Clipping, Schriften
  style/    cua/, mini/ (fvwm2), w95/ – austauschbare Stile
  shell/    Programm-Manager-Art, Taskleiste, Dateimanager, Pager
  drv/      Grafiktreiber: vga/, et4000/, gd5434/, trio3d/
  res/      eigene Symbole, Bitmaps, Systemschrift
  include/  gemeinsame Header (Win16-Typen, Treiberschnittstelle DDI)
```

Der NE-Lader mit DLLs ist eine Grundlage des Kernels und kommt nach
`kernel/`, nicht nach `gui/`. build.sh bekommt einen eigenen Abschnitt
für die GUI (wie beim Netzwerk). Entwürfe und Bilder bleiben unter
`docs/gui/`.

### Kernel-Grundlagen (Stufe 0, für 5.x und 6.0)

1. NE-Lader mit DLLs: gemeinsamer Code, gemeinsame Datensegmente,
   Importe über Ordinalzahl/Namen. Open Watcom linkt NE direkt
   (`format windows`, `format os2`) – auch für die eigenen GUI-Programme.
2. IPC: Semaphoren, gemeinsamer Speicher; Threads später.

### Stand: NE-Lader Stufe 1 (25.11.2026, nur `main`)

Variante A (Entscheidung des Nutzers): DLL-Selektoren wie OS/2 1.x –
von oben in der LDT, in allen Tasks gleich; die gemeinsame LDT für
Win16 (Frage 1 unten) kommt später darauf.

- `kernel/neload.c` (KTEXT4, ~6 KB Code; seit 6.8 KTEXT5 und über
  `prog_kind`, `docs/KERNEL.md` „Programmarten“): `load_program` nimmt NE, wenn
  `load_image` „kein FX“ meldet; `dos_kind` hält NE nicht mehr für ein
  DOS-Programm (vorher lief der MZ-Stub „This is an OS/2 executable“ in
  der Box).
- EXE: Segment k -> LDT-Eintrag k + 1 (ab 2), Autodata mit Heap und
  Stapel (SS:SP 0 -> Stapel am Ende des Autodata wie OS/2), Start
  CS:IP/SS:SP/DS aus dem Kopf, Merker „lange Namen“ aus Byte 37h.
- DLL: einmal geladen in einer Modultabelle (Kernelsegment `ne_sel`, bis
  15 Module zu je 32 Segmenten, 8 Abhängigkeiten, Einsprung- und
  Namenstabelle). Selektoren aus `ne_sh` (Bitmap) von oben, frei in allen
  laufenden Tasks; jeder Task bekommt Alias-Einträge (`D_ALIAS`, gibt
  seg_free nicht frei), `ldt_free` in DosAllocSeg/VioGetBuf überspringt
  sie. Gesucht wird im Verzeichnis des Programms, dann `\DOS\SYSTEM`
  und `\DOS` des Startlaufwerks (`NAME.DLL`). Zähler je Modul
  (`task.nemods`); mit dem letzten Benutzer wird die DLL freigegeben.
- Relokationen: intern, Import über Ordinalzahl und Namen (resident und
  nicht resident), Typen LOBYTE/SEGMENT/FAR_ADDR/OFFSET, Ketten und
  ADDITIVE; Einsprungtabelle fest und beweglich.
- Fehlt eine DLL: `EXEC_ERR_DLL` (5), CMD meldet „Bibliothek (DLL)
  fehlt oder passt nicht“, Name im DMESG („NE: DLL nicht geladen“).
- Geprüft in QEMU mit Watcom-Programmen (`format os2`, DLL mit
  `__loadds` – ohne lädt Watcom DS nicht): Aufrufe über Ordinalzahl und
  Namen, Daten der DLL (Segmentrelokation auf DGROUP), zwei Tasks
  gleichzeitig teilen die DLL und ihre Daten (6 -> 7 -> 8), nach dem
  Ende freigegeben (MEM nach 40 Läufen gleich), fehlende DLL gemeldet;
  CMD, Box, DOS-Programme unverändert. Reine Programmlogik, kein 86Box.

### Stand: NE-Lader Stufe 2 (25.11.2026)

- **DLL-Start**: die Startroutinen (CS:IP im Kopf der DLL) laufen im
  Ring 3 vor dem Programm, Abhängigkeiten zuerst. Ein Stummel (40 Byte,
  gemeinsamer LDT-Eintrag `ne_stub`, für immer) arbeitet eine Liste ab,
  die der Lader unter SS:SP der EXE legt (je DLL Kennung, DS, Heap, IP,
  CS; dann 0 und DS:IP:CS der EXE). Register wie OS/2 1.x und Windows:
  AX = Modulkennung, CX = Heap, DS = ES = DI = Autodata. Gibt eine
  Routine AX = 0 zurück, endet das Programm mit 255 vor `main`. Global
  nur beim ersten Laden; je Task mit INITINSTANCE (Kopfbit 4) oder bei
  Instanzdaten.
- **Instanzdaten** (MULTIPLEDATA, Kopfbit 2): Autodata und nicht geteilte
  Datensegmente (ohne Segmentbit 20h) bekommt jeder Task als Kopie der
  geladenen Vorlage unter demselben Selektor (kein Alias – task_end gibt
  sie wie DosAllocSeg frei).
- **Ressourcen**: FAPI 64h `DosGetResource(h, Typ, Kennung)` liest aus
  der Ressourcentabelle des Programms (h = 0) oder einer DLL in ein neues
  Segment; FAPI 65h `DosGetModHandle(Name)` liefert die Kennung (Platz in
  der Modultabelle + 1, dieselbe wie AX beim DLL-Start). Nur Zahlen als
  Typ und Kennung (OS/2); Namen als Kennung (Win16) fehlen noch.
- Geprüft in QEMU (Watcom `format os2`, `initglobal`/`initinstance`,
  `manyautodata`, Ressourcen mit `wrc -bt=os2` und `op resource=`): eine
  globale DLL und eine MULTIPLEDATA-DLL in zwei Tasks gleichzeitig –
  globaler Start einmal, Instanzstart je Task, Zähler je Task getrennt;
  Ressourcen aus EXE und DLL, fehlende Kennung FFFFh; Start mit AX = 0
  -> ERRORLEVEL 255; MEM nach 10 Läufen gleich. KTEXT4 danach 53.123
  Byte.
- Noch nicht: Namen als Ressourcenkennung, DosLoadModule (DLL zur
  Laufzeit), Win16-Module (KERNEL/USER/GDI als eigene DLLs),
  Startregister der EXE wie OS/2 (AX = Umgebung, BX = Befehlszeile),
  Auslagern/Verwerfen von NE-Code (Code wird wie Daten behandelt), 5.x.

### Stand: GUI-Prozess (25.11.2026, Auftrag „mach mit dem kompletten Plan weiter“)

**Entscheidung zu Frage 1 (gemeinsamer Adressraum):** wie Windows 3.x im
Standard-Modus – *ein* AT-DOS-Task `GUI.EXE` mit *einer* LDT, darin alle
Win16-Programme als kooperative Tasks (Wechsel nur in GetMessage/
PeekMessage/Yield, je Task eigener Stapel im eigenen Autodata). Grund:
der Kernel hatte damals nur 8 Tasks (NTASK, Kernelstapel in DGROUP; seit 6.5 bis 96), ein Task je
Win16-Programm wäre zu eng; Win16 ist ohnehin kooperativ, und GMEM_SHARE,
DDE und Zwischenablage brauchen den gemeinsamen Adressraum. Gegenüber CMD
und den Boxen bleibt die GUI präemptiv. Wie bei Windows 3.x reißt ein
abstürzendes Win16-Programm die GUI mit.

Aufbau (`gui/`, gebaut in build.sh Abschnitt „GUI (Win16)“):

- `GUI.EXE` – NE (`format os2`, Modell medium, `-zu`: SS ≠ DS, weil die
  Exporte auf dem Stapel des Programms laufen). Kein Code aus der Watcom-
  Bibliothek (32-Bit-Mul/Div in `gcrt.asm`).
- `w16ldr.c` – NE-Lader im Ring 3: Segmente per DosAllocSeg, Code danach
  per `FAPI_SEGCTL` (66h) `SEG_TOCODE`, Relokationen (intern, Ordinal,
  additiv, Ketten), Importe aus KERNEL/USER/GDI über `exports.c`, die
  Tabellen erzeugt `tools/mkexp.py` aus den mit `API` markierten
  Funktionen und `gui/ordinals.txt` (Nummern von Windows 3.1 aus den
  Importbibliotheken von Open Watcom). Fehlt ein Import: Eintrag in
  `GUI.LOG`, Aufruf beendet das Programm. Ressourcen (FindResource-Art,
  LoadString).
- `krnl.c` – Tasks (`tsw`/`tstart` in gcrt.asm, InitTask mit Registern
  wie Windows, PSP, Autodata: Daten, Stapel, lokale Halde), Global* (ein
  Segment je Block, Handle = Selektor), Local* (Halde im Autodata des
  Aufrufers – DS aus dem `__loadds`-Rahmen), `_lopen` & Co., INT 21h der
  Programme: der Kernel leitet INT n aus Ring 3 an den Handler des
  Programms (`SEG_INTHND`, `ne_r3int` in neload.c über dpmi_trap),
  `dos_int` übersetzt in FAPI-Aufrufe (Dateien, Suche, Verzeichnisse,
  Datum/Zeit, Laufwerke, 4Ch).
- `gdi.c` – VGA 640×480×16 über VioSetGfx(12h): Schattenbild in vier
  Ebenen, `gdi_flush` bringt den geänderten Bereich auf die Karte; der
  Mauszeiger wird vom GUI-Prozess selbst gezeichnet (der Zeiger des
  Kernels stellte beim Überzeichnen alte Punkte zurück). Palette = die 16
  Grundfarben von Windows, RGB auf die nächste. Objekte (Stift, Pinsel,
  Schrift), DCs mit Clipping-Rechtecken, TextOut/ExtTextOut, Linien,
  Rechteck, Ellipse, PatBlt, Pixel. Schrift vorerst 8×16 aus
  `\DOS\SYSTEM\CP850.FNT` (FreeDOS cpidos, GPL), ANSI auf 850 umgesetzt –
  eine eigene Systemschrift fehlt noch.
- `user.c` – Fenster (CUA-Rahmen eigen: Systemfeld, Titel, Pfeilknöpfe,
  Eckmarken), Klassen, Nachrichten je Task, WM_PAINT/WM_TIMER beim
  Abholen, SendMessage über Tasks hinweg durch die Hauptschleife,
  Verschieben mit Umriss, Aktivieren, Alt+F4, Doppelklick aufs
  Systemfeld, eingebaute Klassen BUTTON und STATIC, MessageBox (modal).
- Beispiel `\DEMO\HELLOW.EXE` (`gui/demo/`, eigener Startcode
  `w16crt.asm`, Importe per `tools/w16imp.py`, ohne Watcom-Bibliothek).

Geprüft in QEMU (`GUI \DEMO\HELLOW`; ebenso ein mit der Watcom-Win16-
Bibliothek gebautes Programm, nur im Scratchpad): Fenster mit Text und
Rechteck, Klick -> MessageBox -> OK, Verschieben am Titel, Alt+F4 beendet,
GUI endet, CMD macht weiter. In 86Box geprüft (386DX/40, 4 MB, Cirrus
GD5434, AHA-154x, serielle Maus): dasselbe. Dabei behoben: Alt+F4 ging
bei schnellem Tippen verloren – der Kernel liefert Alt+F-Taste als
Scancode, Alt war beim Abholen schon los; jetzt merkt sich kbd.c die
Umschalttasten je Taste im Puffer, `FAPI_KBDSHIFT` mit BX = 1 liefert sie
für die zuletzt geholte. Lehren: CLI im Ring 3 ist #GP (Stapelwechsel
in `tsw` ohne CLI – MOV SS sperrt den nächsten Befehl); ein Task darf sein
Autodata nicht selbst freigeben, solange er darauf läuft (`task_reap` in
der Hauptschleife); WinMain ist im Modell small ein naher Aufruf.

Schriften: `COREFONT.EXE` installiert die „Core fonts for the Web“ von
Microsoft (Arial, Times New Roman, Courier New, Verdana, Georgia …) wie
Debians `ttf-mscorefonts-installer` – Pakete von SourceForge, SHA-256 wie
bei Debian, eigener LZX-Entpacker, Ziel `\DOS\FONTS`. Sie kommen nie ins
Repository und nicht auf die Disketten (Lizenz: nur unverändert weiter-
geben). Benutzt werden sie, sobald der TrueType-Rasterer steht.

### Stand: Notepad (25.11.2026)

Ziel 1 erreicht: **Notepad aus Windows 3.1 (deutsch)** läuft – Datei
öffnen über die Befehlszeile und den Öffnen-Dialog, Tippen, Markieren,
Ausschneiden/Kopieren/Einfügen, Rückgängig, Zeilenumbruch, F5 (Uhrzeit),
Suchen, Speichern und Speichern unter (CR LF), Rückfrage beim Beenden.
Neu dafür (Module jetzt KERNEL, USER, GDI, KEYBOARD, COMMDLG, SHELL;
`tools/mkexp.py` kennt `APIC` für cdecl wie wsprintf):

- `menu.c` – Menüs aus Ressourcen und per Create/Append/Insert/Modify,
  Menüleiste, Aufklappmenüs mit Untermenüs (bis vier Ebenen, seit
  15.12.2026; vorher fehlten sie, Excel 5 Einfügen > Makro ging nicht:
  Pfeil am Eintrag, rechts/Enter/Buchstabe öffnet, links/Esc schließt
  eine Ebene, die Maus öffnet beim Darüberfahren, WM_INITMENUPOPUP mit
  dem Untermenü, auch in TrackPopupMenu),
  Alt/F10/Alt+Buchstabe/Pfeile/Maus, WM_INITMENU(POPUP), Häkchen, gesperrte Einträge, Tastenkürzel
  (LoadAccelerators/TranslateAccelerator).
- Bildlaufleisten im Fensterrahmen (WS_VSCROLL/WS_HSCROLL, Pfeile,
  Seitenweise, Ziehen, Wiederholung).
- `edit.c` – EDIT-Steuerelement (ein- und mehrzeilig, Text in der lokalen
  Halde des Programms, EM_GETHANDLE/EM_SETHANDLE, Umbruch, Markierung,
  eine Stufe Rückgängig, alle EM_*-Nachrichten, die Notepad braucht);
  Kopieren/Einfügen über die Zwischenablage.
- `clipbd.c` – Zwischenablage von USER wie Windows 3.1 (R_IPC,
  14.12.2026): Formattabelle in Setz-Reihenfolge, Kennungen bleiben bis
  EmptyClipboard (dann GlobalFree/DeleteObject), verzögertes Liefern
  (WM_RENDERFORMAT, WM_RENDERALLFORMATS beim Zerstören des Besitzers),
  WM_DESTROYCLIPBOARD, CF_OEMTEXT/CF_TEXT beim Schließen ergänzt,
  Betrachterkette (WM_DRAWCLIPBOARD, WM_CHANGECBCHAIN). Text geht
  zusätzlich in die Ablage des Kernels (DosClipPut/Get, ANSI <-> OEM);
  liegt dort etwas anderes als zuletzt gesehen (FAPI-Programm,
  Eingabefeld), gilt die Ablage als neu.
- `dlg.c` – Dialoge aus Ressourcen (modal und nicht modal),
  IsDialogMessage (Tab, Enter, Esc, Alt+Buchstabe), BUTTON (Druck-,
  Kontroll-, Optionsknopf, Gruppe), STATIC, LISTBOX.
- `commdlg.c` – GetOpenFileName/GetSaveFileName (eigener Dialog mit
  Dateiliste, Verzeichnissen und Laufwerken; lange Namen seit 6.8,
  „Lange Dateinamen in den Dateidialogen“), FindText; PrintDlg & Co.
  melden „nicht vorhanden“.
- `misc.c` – AnsiToOem/OemToAnsi, wsprintf/wvsprintf,
  RegisterWindowMessage, ShellAbout, WinHelp (seit 12.12.2026 über WINHELP.EXE, `docs/WINHELP.md`), TabbedTextOut.
- Lokale Halde mit **verschiebbaren Griffen** wie LMEM_MOVEABLE:
  Grifftabelle in der Halde (Eintrag = Stelle des Blocks + Sperrzähler),
  LocalLock liefert die Stelle, LocalReAlloc verschiebt den Block und
  lässt den Griff gleich. Notepad hält sich den Griff aus EM_GETHANDLE –
  mit festen Griffen stand nach dem Vergrößern Haldenmüll in der Datei.
- Je Task ein Umgebungsblock (PSP:2Ch: leere Umgebung, Zähler,
  Programmpfad); InitTask liefert die Befehlszeile ohne führende
  Leerzeichen wie Windows.
- Tasten bleiben im Kernelpuffer, solange die Schlange der Ziel-Task
  keinen Platz für KEYDOWN/CHAR/KEYUP hat (Schlange 48 Nachrichten) –
  auf dem 386 gingen bei schnellem Tippen Zeichen verloren.
- Kernel: FAPI_SEGCTL `SEG_REALLOC` kopierte Worte statt Bytes (die
  Halde verlor beim Wachsen die obere Hälfte).

Geprüft: QEMU (16 und 4 MB) und 86Box 386DX/40 mit 4 MB, Cirrus GD5434,
AHA-154x, serielle Maus: Start mit Datei, Tippen mit 30 ms je Taste ohne
Verlust, Menü, Speichern, Beenden, Inhalt byte-genau, fsck sauber.
Notepad nur aus der Windows-Kopie des Nutzers zum Testen, nie im
Repository. Lehren: QEMU lässt Zugriffe über den Nullselektor durch (ES =
0 aus PSP:2Ch fiel erst in 86Box auf); `get_bp2()` liest `[bp+2]` als DS
des Aufrufers und gilt nur, wenn die Exportfunktion vor BP nichts weiter
sichert – in den Exporten erst `WORD ds = get_bp2();`, die Arbeit in eine
Hilfsfunktion; `MKFP(s, o)` braucht den `:>`-Operator.

Noch nicht: Bitmaps/BitBlt, eigene Schriften (TrueType), DLLs von
Programmen (LoadLibrary), Profile (INI), Größe ändern/Minimieren, Drucken,
Shell, weitere Grafiktreiber. Nächste Ziele: Write, danach (Wunsch des
Nutzers, 25.11.2026) **PROGMAN** aus Windows 3.1 als Spaß-Ziel – braucht
Profile/INI, Gruppen-Dateien, Symbole (Icons), MDI und WinExec.

### Stand: osFree-Programme als Prüfstand (25.11.2026)

Gebaut nur im Scratchpad (`wcc -bt=windows -ms -zW`, Clock mit `-fpi87`,
`wlink system windows` mit den EXPORTS aus ihren makefiles; PROGMAN:
`LANGUAGE`-Zeilen in Dialogen entfernt – der Watcom-RC nimmt sie für
Win16 nicht an). Laufen jetzt: osFree-Notepad, Reversi, Winver, Taskman,
Minesweeper (spielbar), Clock (analog). Dafür neu:

- **Stufe 1:** SetErrorMode, lstrcpyn, LoadLibrary/FreeLibrary (eingebaute
  Module; DLLs von Programmen noch nicht -> 2), WinExec (Win16 als neue
  Task), GetKBCodePage, GetTextExtentPoint, Start/EndPage (Fehler),
  EnumWindows/EnumTaskWindows/EnumChildWindows, GetLastActivePopup,
  SwitchToThisWindow, Get/SetCursorPos, ShowCursor, AdjustWindowRect,
  SystemParametersInfo (lesen). LISTBOX: LB_DELETESTRING mit ungültigem
  Index gibt LB_ERR (Taskman leert die Liste in einer Schleife bis dahin
  – vorher endlos).
- **Stufe 2, GDI mit Bitmaps:** alle Zeichenroutinen arbeiten auf einer
  Zielfläche (Bildschirm-Schatten oder Bitmap im selben Ebenenformat:
  1 Ebene einfarbig, 4 Ebenen 16 Farben, ein Segment bis 64 KB);
  CreateCompatibleDC/Bitmap, CreateBitmap(Indirect), Set/GetBitmapBits
  (einfarbig), LoadBitmap (DIB 1/4/8/24 Bit), BitBlt/StretchBlt mit allen
  256 ROPs (Ternärcode Bit für Bit, einfarbig <-> Farbe wie Windows);
  Abbildungsmodi (Fenster-/Viewport-Ursprung und -Ausdehnung, ISOTROPIC/
  ANISOTROPIC, feste Einheiten bei 96 dpi), DPtoLP/LPtoDP; Polygon füllt
  mit dem Pinsel (Gerade-Ungerade).
- Fehler bei osFree selbst (nicht bei uns): Notepad überspringt das erste
  Wort der Befehlszeile (erwartet den Programmnamen wie Win32), Reversi
  setzt seine Textzeile über den Clientbereich.
- OSFIXUP-Einträge (Gleitkomma-Emulator) überspringt der Lader wie Wine:
  benutzt wird die echte FPU. WIN87EM (`__fpmath`) fehlt noch.

- **Stufe 3, PROGMAN:** MDI in `gui/mdi.c` – interne Klasse MDICLIENT
  (Hintergrund in der Farbe APPWORKSPACE, WM_MDICREATE/DESTROY/ACTIVATE/
  GETACTIVE/NEXT/MAXIMIZE/RESTORE/TILE/CASCADE/SETMENU, Fensterliste im
  Fenstermenü), DefFrameProc, DefMDIChildProc; Geschwister haben eine
  Reihenfolge (z), überdeckte werden ausgespart und nach dem Malen des
  Elternfensters neu gezeichnet; Kinder lassen sich an ihrer Titelleiste
  ziehen. Symbole in `gui/icon.c`: LoadIcon (RT_GROUP_ICON -> passendes
  RT_ICON), CreateIcon, DestroyIcon, DrawIcon (UND-, dann XOR-Maske),
  ExtractIcon aus NE-Programmen und `.ICO`. INI-Dateien in `gui/ini.c`:
  Get/WritePrivateProfileString/Int, WIN.INI, Windows-Verzeichnis =
  `%WINDIR%` oder `X:\DOS` (bis 14.12.2026 `X:\DOS\GUI`, `docs/SYSTEM-DATEN.md`). WinExec aus einer laufenden Task springt
  jetzt direkt in die neue Task (vorher überschrieb `task_run` den
  gesicherten Stapel der Hauptschleife – #GP beim nächsten `pop ds`).
  osFree-PROGMAN (mit `-ml` gebaut – er übergibt `&cs` als nahen Zeiger
  an CreateWindow, im kleinen Modell falsch): Gruppe anlegen, Programm
  eintragen, Minesweeper per Enter starten – in QEMU geprüft.
  Nach dem ersten Test des Nutzers in 86Box (25.11.2026): Fenster lassen
  sich minimieren (Symbol mit dem Klassensymbol unten auf dem Bildschirm
  bzw. im MDI-Client, Doppelklick stellt wieder her), maximieren (Knopf
  wird zu Wiederherstellen; MDI-Kinder über WM_MDIMAXIMIZE) und haben ein
  Systemmenü (Klick aufs Feld, Alt+Leertaste; Wiederherstellen,
  Minimieren, Maximieren, Schließen, bei MDI-Kindern Nächstes –
  Verschieben/Größe per Tastatur noch grau). Dazu TrackPopupMenu,
  IsIconic/IsZoomed. Programme bekommen 8 KB mehr Stapel als im NE-Kopf
  (USER/COMMDLG laufen auf ihrem Stapel; PROGMAN meldete bei Neu →
  Programm → Durchsuchen „Stack Overflow“). Die Shell (und jedes
  Programm ohne Pfad) wird auch im Windows-Verzeichnis und im PATH
  gesucht. Dass neue Gruppen nach dem Neustart fehlen, liegt am
  osFree-PROGMAN: er schreibt die .GRP-Datei, trägt sie aber nie in
  `[Groups]` der PROGMAN.INI ein.
  `GUI` ohne Programm startet wie Windows die Shell aus `[boot] shell=`
  der SYSTEM.INI im Windows-Verzeichnis (Vorgabe PROGMAN.EXE; Anregung
  des Nutzers).
  Offen: Symbol der Einträge (osFree ruft ExtractIcon dafür nicht),
  DLLs von Programmen, WIN87EM.

### Stand: Standarddialoge auf den Vorlagen von Wine (25.11.2026)

Vorschlag nach der Frage des Nutzers, ob ReactOS für die Dialoge taugt:
der Code von ReactOS/Wine ist 32-Bit-Win32 und passt nicht, wohl aber
die **Vorlagen** der alten Dialoge im Stil von Windows 3.1 aus Wine
`dlls/comdlg32/comdlg32.rc` (OPEN_FILE, SAVE_FILE, PRINT, PRINT_SETUP,
CHOOSE_FONT, CHOOSE_COLOR, FINDDLGORD, REPLACEDLGORD; LGPL-2.1-or-later,
unter GPL-2.0-or-later weitergegeben). `gui/res/commdlg.rc` = diese
Dialoge mit den deutschen Texten aus Wine `po/de.po` (vier geändert, weil
unsere Schrift 8 Punkte breit ist), Herkunft im Kopf der Datei.
`tools/rc2dlg.py` macht beim Bauen 16-Bit-DLGTEMPLATEs daraus
(`build/cdlgtpl.h`, `__far` – eigenes Datensegment, DGROUP von GUI.EXE
hat nur noch ~2 KB frei); OWNERDRAW-Listen werden gewöhnliche.
Größe und Steuerelement-Nummern sind die von Windows, also funktionieren
auch eigene Vorlagen (`ENABLETEMPLATE[HANDLE]`) und Hooks (`ENABLEHOOK`:
der Hook bekommt jede Nachricht zuerst, WM_INITDIALOG mit der Struktur).

Dafür neu: **COMBOBOX** (`gui/combo.c`) – SIMPLE, DROPDOWN, DROPDOWNLIST;
die Einträge hält immer ein LISTBOX-Fenster (Kind bzw. verborgenes Popup),
aufgeklappt wird es wie ein Menü verfolgt (`track_on`/`track_off` in
menu.c, Maus/Tasten als MT_*); CB_* wie Win16 (WM_USER + n), CBN_* an den
Elternteil. LISTBOX kann jetzt LB_GET/SETITEMDATA und LB_FINDSTRINGEXACT,
`NLB` 16. `IsDialogMessage` nimmt Enkel (das Feld in einer COMBOBOX).
Lehren: ein Popup bekommt in CreateWindowEx im Menü-Feld 0, sonst rechnet
calc_client eine Menüzeile ab; Popups, die beim Anlegen eines Dialogs
entstehen, liegen nach dem Aktivieren des Dialogs unter ihm
(`wnd_raise` vor dem Zeigen).

Umgestellt: Öffnen/Speichern (Dateityp- und Laufwerksliste, Schreibschutz,
Hilfe nur mit OFN_SHOWHELP), Suchen, Ersetzen (neu). In QEMU geprüft:
Notepad öffnet über den Dialog, Laufwerk per Klappliste (leeres CD:
„Laufwerk nicht bereit“), Suchen findet; osFree-PROGMAN Durchsuchen mit
seinem Typfilter.

Danach Farbe, Schriftart und Drucken: **ChooseColor** mit den 48
Grundfarben wie Windows 3.1 (Werte aus Wine colordlg.c), 16 eigenen,
„Farben definieren >>“ verbreitert den Dialog (Farbfeld Ton/Sättigung,
Helligkeitsleiste, Rot/Grün/Blau und Ton/Sättigung/Helligkeit in der
Windows-Skala 0–240, gegenseitig umgerechnet); gemalt wird in WM_PAINT des
Dialogs, die STATIC-Platzhalter der Vorlage sind verborgen. Bei 16 VGA-
Farben mischen Farbfelder zeilenweise die nächste Farbe mit einer
Ausgleichsfarbe. **ChooseFont**: es gibt nur die Systemschrift – Liste
„System“, Stile Standard/Kursiv/Fett/Fett Kursiv, Größen 8–72 (nach Zahl,
CF_LIMITSIZE), Darstellung und Farbe (16 Namen) mit CF_EFFECTS, Muster;
füllt LOGFONT (Höhe für 96 dpi), iPointSize, rgbColors, nFontType.
Pfeiltasten im Feld einer COMBOBOX blättern deren Liste (edit.c reicht sie
weiter). **PrintDlg** meldet „kein Drucker eingerichtet“ (PDERR_NODEFAULTPRN,
ohne Meldung bei PD_NOWARNING/PD_RETURNDEFAULT) – Druckertreiber der
Oberfläche gibt es noch nicht. Geprüft in QEMU mit einem Testprogramm
(Scratchpad): Blau gewählt -> 0xFF0000, 11 pt fett unterstrichen -> 110/700,
Drucken -> 1008h.

### Stand: Write (25.11.2026; läuft seit 26.11.2026)

WRITE.EXE aus Windows 3.1 (deutsch, aus der Kopie des Nutzers, nur im
Scratchpad) lädt und läuft bis in WM_CREATE seines Hauptfensters, meldet
dann aber „Nicht genügend Arbeitsspeicher verfügbar“. Write wird nicht
zerlegt (Microsoft-Code); gesucht wird nur von unserer Seite aus.

Dafür neu bzw. behoben:
- **Lader**: Segmenttabelle je Modul in einem eigenen Segment statt fest
  24 Einträgen (Write hat 84 Segmente).
- **OLECLI** (`gui/ole.c`, OLE 1.0 ohne Server): Dokumente an-/abmelden
  geht, Objekte anlegen/laden meldet OLE_ERROR_GENERIC, die
  Zwischenablage hat nie ein Objekt. Registrierungsdatenbank in SHELL
  (RegOpenKey & Co.) leer (ERROR_BADKEY).
- KERNEL: Atome (eine Tabelle für lokale und globale, C000h + Platz; seit
  27.12.2026 mit Besitzer und bis 2048, „Visual C++ 1.5“),
  GetTempFileName/GetTempDrive (%TEMP%), GetInstanceData,
  **LocalHandleDelta** (KERNEL.310 – Write holt sie per GetProcAddress
  und ruft sie ungeprüft: vorher #GP bei Aufruf nach 0000:0000),
  LocalCompact liefert den größten freien Block samt Wachstum bis 64 KB,
  GlobalReAlloc mit GMEM_MODIFY ändert die Größe nicht mehr.
- Lokale Halde wie Windows auf 4 Byte ausgerichtet, Griffe verschiebbarer
  Blöcke haben Bit 1 gesetzt (Write benutzt Griffe direkt, ohne
  LocalLock).
- GDI: **TEXTMETRIC lag ab Byte 19 um eins verschoben** (tmLastChar war
  20h, Zeichensatz 30h – betraf jedes Programm mit GetTextMetrics),
  EnumFonts meldet die Rasterschriften von Windows 3.1 (System, MS Sans
  Serif, MS Serif, Courier, Small Fonts, Symbol, Terminal; gezeichnet
  wird weiter mit der Systemschrift), GetDeviceCaps vollständig (ASPECTX/
  Y, Fähigkeiten), MulDiv, SelectClipRgn(NULL), CreateIC, GetCharWidth,
  SetStretchBltMode, SetTextJustification, PlayMetaFile (ohne Wirkung).
- USER: GetSystemMetrics vollständig (vorher 0 u. a. für
  SM_CXFULLSCREEN, SM_MOUSEPRESENT), CREATESTRUCT.hMenu = geladenes
  Klassenmenü, nach WM_CREATE auch WM_MOVE (nur Kind-/Popup-Fenster, s. u.), GetUpdateRect, ScrollDC (meldet
  den ganzen Bereich als neu zu zeichnen), ChangeMenu (Windows 2.x),
  RegisterClipboardFormat, FlashWindow, InSendMessage, GetCaretBlinkTime;
  MessageBox bricht lange Zeilen an Wortgrenzen um. KEYBOARD: VkKeyScan.

**Aufrufspur** (Werkzeug für alle weiteren Programme): `SET GUITRACE=1`
vor `GUI` – jeder Import läuft dann über einen Vorschaltcode (24 Byte je
Import, eigenes Segment je Modul, danach Code), der Modul und Nummer in
einen Ring von 128 Einträgen schreibt; INT-21h-Aufrufe der Programme
kommen als `F000h|AH` dazu. Vor jeder MessageBox steht der Ring im
GUI.LOG („Aufruf (Modul<<12|Nummer)“, Modul 1 KERNEL, 2 USER, 3 GDI,
4 KEYBOARD, 5 COMMDLG, 6 SHELL, 7 OLECLI; Namen in `gui/ordinals.txt`).

Die Spur schreibt auch die Rückgaben mit (DX:AX je Aufruf, „AX …/DX …“
unter dem Eintrag): der Vorschaltcode biegt den Rücksprung ins Programm
über `tr_post` um (Schattenstapel je Task 32 tief, Tabellen in einem
eigenen Segment `tr_dseg`, nur bei GUITRACE – DGROUP von GUI.EXE ist
voll); je Task, weil ein Aufruf in einen anderen Task wechseln kann
(ShellExecute startet ein Programm, GetMessage gibt ab) – mit einem
gemeinsamen Stapel kehrte GetMessage von Notepad mit dem Rücksprung von
PROGMAN zurück (Müll als Nachricht, Hänger nur mit GUITRACE);
Catch/Throw (KERNEL 55/56) ohne Rückgabe. F12 schreibt die Spur jederzeit
ins GUI.LOG; erfolglose PeekMessage-Aufrufe und INT 21h 2Ch (Leerlauf)
kommen nicht in den Ring.

Write läuft seit 26.11.2026 (in QEMU geprüft: Start, Menüs Datei/
Bearbeiten, Tippen mit Schreibmarke und Endmarke). Gefunden mit der Spur:
1. **INT 21h 47h** (aktuelles Verzeichnis) muss wie MS-DOS bei Erfolg
   AX = 0100h liefern (undokumentiert, Wine tut es ebenso) – Write prüft
   den Wert; mit dem alten AX meldete es „Nicht genügend
   Arbeitsspeicher“ (der Hinweis aus Wine-Bug 19494, Verzeichnis, führte
   dorthin: Write fragt dort mit AX = 4743h, DL = 3).
2. Steuerelement **SCROLLBAR** fehlte (Write legt seine Bildlaufleisten
   als eigene Fenster an): jetzt Klasse `SCROLLBAR` in user.c
   (`sbctl_proc`, SBS_VERT/SBS_SIZEBOX, Meldungen WM_xSCROLL an das
   Elternfenster mit dem eigenen Griff in HIWORD(lParam), SB_CTL in
   Set/GetScrollPos/Range, ShowScrollBar).
3. **WM_SIZE/WM_MOVE**: Hauptfenster bekommen sie erst beim ersten
   ShowWindow (wie Windows, Wine `WIN_NEED_SIZE`), Kind- und Popup-Fenster
   gleich nach WM_CREATE – Writes WM_SIZE bewegte sonst Kindfenster, die
   es noch nicht gab.
4. **Gehaltene DCs**: Write holt den DC seines Dokumentfensters einmal
   beim Start (noch unsichtbar) und zeichnet später damit – Ursprung und
   Clip stammten aus dieser Zeit (leerer Clip, Text unsichtbar). Jetzt
   zählt `win_gen` jede Änderung an Lage, Rang und Sichtbarkeit; ein DC
   außerhalb von BeginPaint rechnet beim nächsten Gebrauch Ursprung und
   Clip neu (`dptr`, gdi.c). Ein mit IntersectClipRect verkleinerter Clip
   geht dabei verloren.
5. INT 21h 43h (Attribute lesen/setzen) im Win16-DOS.

Offen: Write zeichnet mit der Systemschrift (keine echten Schriftgrößen),
Drucken (kein Drucker), OLE-Objekte, CS_OWNDC als echter Klassen-DC
(Einstellungen bleiben bei uns nur im gehaltenen DC).

### Stand: PROGMAN aus Windows 3.1 (26.11.2026)

Der Programm-Manager aus Windows 3.1 (deutsch, aus der Kopie des Nutzers,
nur im Scratchpad als MSPM.EXE) läuft – in QEMU geprüft: Start (leer, ohne
PROGMAN.INI), Datei → Neu → Programmgruppe „Test“, Datei → Neu →
Programm (Notepad, Befehlszeile `notepad.exe`), das Symbol kommt aus
NOTEPAD.EXE, Enter startet Notepad; Windows beenden (Alt+F4, OK), danach
erneut gestartet: PROGMAN.INI (im Windows-Verzeichnis) nennt TEST.GRP,
die Gruppe kommt samt Symbol aus der Datei. Nichts zerlegt, gefunden mit
der Aufrufspur.

Dafür neu (rund 40 Funktionen fehlten, `gui/user2.c` neu):
- USER: GetWindow (Geschwister nach Rang), Get/SetWindowPlacement,
  Schreibmarke (CreateCaret/SetCaretPos/Show/Hide/DestroyCaret –
  invertiertes Rechteck ohne Blinken), ScrollWindow (verschiebt die
  Kinder, zeichnet neu), InvalidateRgn, DrawFocusRect, GrayString (nur
  Text), SetWindowsHook/DefHookProc (angenommen, nie gerufen),
  ExitWindows (WM_QUERYENDSESSION an alle oberen Fenster, dann Ende aller
  Tasks), IsCharAlpha(Numeric), AnsiUpperBuff, CopyIcon, DumpIcon,
  SetSysModalWindow, DragObject, CalcChildScroll (ohne Wirkung),
  GetInternalIconHeader (Stummel).
- **Symbole sind Speicherblöcke wie unter Windows**: der Griff ist der
  Selektor eines Segments im Format CURSORICONINFO (12 Byte Kopf,
  AND-Maske, Farbteil 4 Bit gepackt; `gdi_bm4`). PROGMAN holt die Bits
  über LockResource/DumpIcon und schreibt sie in die .GRP; CreateIcon
  baut sie beim Laden wieder auf.
- GDI: Regionen als ein Rechteck (CreateRectRgn(Indirect), SetRectRgn,
  CombineRgn – Vereinigung = umschließendes Rechteck –, GetRgnBox,
  OffsetRgn, PtInRegion), RectVisible.
- KERNEL: GetDriveType (über DosQFSInfo), GetNumTasks, GetFreeSpace,
  IsRomModule, LockResource; **verworfene Blöcke**: GlobalAlloc bzw.
  GlobalReAlloc mit Größe 0 und GMEM_MOVEABLE liefert einen Griff, dessen
  GlobalLock NULL ist (GlobalFlags GMEM_DISCARDED), bis GlobalReAlloc ihn
  füllt – PROGMAN legt so jede Gruppe an und lädt sie erst dann aus der
  Datei; vorher galt der leere Block als „Gruppendatei ungültig“.
- KEYBOARD: MapVirtualKey, GetKeyNameText (deutsche Tastennamen).
- SHELL: ShellExecute/FindExecutable (nur Programme, keine Zuordnungen),
  ExtractAssociatedIcon, InternalExtractIcon, DoEnvironmentSubst (ohne
  Ersetzen), DragQueryPoint, RegisterShellHook (abgelehnt).
- Exporttabellen in einem eigenen fernen Datensegment (3,3 KB aus DGROUP).

Behoben dabei:
1. **Veraltete WM_ACTIVATE/WM_SETFOCUS**: wir posten sie, Windows schickt
   sie sofort. Nach dem ersten Dialog („Neues Programmobjekt“) kam das
   WM_ACTIVATE des Hauptfensters erst an, als der zweite Dialog schon
   offen war – PROGMAN setzte den Fokus auf die Gruppe, Tippen im Dialog
   ging ins Leere. Beim Abholen fallen sie jetzt weg, wenn die Lage
   inzwischen eine andere ist.
2. **WM_PAINT ohne BeginPaint**: der Rahmen von PROGMAN kehrt bei WM_PAINT
   zurück, ohne zu zeichnen; Windows macht das Fenster nach
   DispatchMessage selbst gültig (Wine ebenso) – bei uns kam WM_PAINT
   endlos, die Hauptschleife lief nicht mehr.
3. **WinExec sucht wie Windows**: aktuelles Verzeichnis, Windows-
   Verzeichnis, Verzeichnis des aufrufenden Programms, PATH
   (`start_search`, main.c). PROGMAN wechselt vor dem Start ins
   Arbeitsverzeichnis. Dazu speichert der Lader den vollen Pfad des
   Moduls (Ressourcen werden später nachgeladen) und GUI.LOG liegt fest
   im Startverzeichnis.

Danach (26.11.2026, „die offenen Punkte vom PROGMAN“; in QEMU geprüft
mit MSPM, osFree-PROGMAN, Notepad, Write, Minesweeper):

1. Bildlaufleisten nur bei Bedarf: SetScrollRange mit lo == hi blendet
   die Leiste aus (WS_HSCROLL/WS_VSCROLL, `sb_show` rechnet den Client neu;
   EDIT/LISTBOX nehmen intern `sb_setrange` ohne das), ShowScrollBar
   schaltet sie, SetWindowPos kennt SWP_FRAMECHANGED (PROGMAN setzt den
   Stil per SetWindowLong und meldet ihn so an – vorher blieb ein grauer
   Streifen), DefWindowProc beantwortet WM_NCCALCSIZE. CalcChildScroll
   (`mdi_calcscroll` in mdi.c) zeigt die Leisten des MDI-Bereichs nur,
   wenn Kinder über den Rand ragen, nach WM_MDICREATE/-DESTROY und bei
   jedem Bewegen/Größenwechsel eines Kindes; WM_H/VSCROLL verschieben die
   Kinder. UnionRect übergeht wie Windows leere Rechtecke – PROGMAN
   beginnt mit SetRectEmpty, die Vereinigung mit (0,0,0,0) ergab eine
   Gruppe ab x = −21 und eine überflüssige Leiste unter einem Symbol.
2. Beschriftungen: Steuerelemente in Dialogen schreiben mit einer
   proportionalen Fassung der Systemschrift (Breite je Zeichen aus dem
   Bild der Schrift, `pwt` in gdi.c, Leerzeichen 4 Punkte); passt das
   erste Wort einer STATIC-Zeile nicht, rückt sie enger zusammen
   (`gfx_ptight`). Umbruch nach Punkten, Unterstreichung des Kürzels an
   der richtigen Stelle.
3. Zuordnungen: WIN.INI `[Extensions]` (`ext=prog ^.ext`), dann die
   Registrierung (`.ext` → Klasse → `shell\open\command`, `%1`; seit
   24.12.2026), sonst die Vorgaben von Windows 3.1 (TXT/INI → Notepad,
   WRI → Write, BMP → Paintbrush, HLP → Winhelp …). WIN.INI zuerst, weil
   Excel in der Registrierung nur `EXCEL.EXE -e` nennt und die Datei per
   DDE nachreicht (`ddeexec`, werten wir nicht aus); ShellExecute, FindExecutable und
   ExtractAssociatedIcon nehmen sie, gesucht wird das Programm wie bei
   WinExec (`path_find` in main.c). Ein Eintrag „TEST.TXT“ zeigt das
   Symbol von Notepad und öffnet es mit der Datei.
4. Ziehen: DragObject (USER 464) mit WM_QUERYDROPOBJECT/WM_DROPOBJECT,
   WM_DRAGLOOP/-SELECT/-MOVE, DRAGINFO in einem GlobalAlloc-Block, Esc
   bricht ab – Symbole wandern zwischen Gruppen.
5. Dialoge: GetNextDlgGroupItem, Pfeiltasten wandern innerhalb einer
   Gruppe und wählen Optionsfelder (wie Windows: auch OK → Abbrechen).

Danach alle Menübefehle durchgegangen (Eigenschaften, Kopieren,
Ausführen, Optionen, Fenster, Hilfe > Info, Windows beenden; in QEMU)
und dabei behoben:

6. Enter auf einen gesperrten Standardknopf tat so, als wäre OK
   gedrückt (PROGMAN: „Gruppendatei '' kann nicht geöffnet werden“) –
   jetzt wie Windows ohne Wirkung.
7. Satzzeichen bekamen ihren ASCII-Code als virtuelle Taste – „.“
   (2Eh) war damit VK_DELETE: Tippen im Gruppenfenster fragte „Gruppe
   löschen?“, in EDIT löschte „.“ vorher das nächste Zeichen. Jetzt
   VK_OEM_* nach deutscher Lage, Komma des Ziffernblocks VK_DECIMAL.
8. TranslateAccelerator schickt wie Windows vorher WM_INITMENU/
   WM_INITMENUPOPUP und kein WM_COMMAND, wenn der Menüpunkt danach
   gesperrt ist (Enter in einer leeren Gruppe startete Datenmüll).
9. DefWindowProc beantwortet WM_QUERYENDSESSION mit 1 – vorher lehnte
   jedes Fenster ab und „Windows beenden“ blieb ohne Wirkung.

### Stand: MMSYSTEM Stufe 1 – Ton (26.11.2026)

Wunsch des Nutzers (Reihenfolge danach: Ton, Systemsteuerung, TrueType).
`gui/mmsystem.c`, Modul MMSYSTEM (Ordinalzahlen aus der mmsystem.lib von
Open Watcom in `gui/ordinals.txt`), über die Ton-FAPI (FAPI_AUDIO) – kein
eigener Treiber, SB16.SYS bzw. jeder AUD-Treiber spielt.

- Der Kernel gibt je AT-DOS-Task nur einen Datenstrom her, die GUI ist
  ein Task: ein Strom für alle Win16-Programme, Besitzer waveOut oder
  sndPlaySound (wie ein Wave-Gerät unter Windows 3.1 ohne Mischer –
  belegt -> MMSYSERR_ALLOCATED).
- AUD_WRITE wartet, bis die Daten im Kartenpuffer sind, AUD_NOWAIT
  verwirft still – beides taugt nicht für eine kooperative Schleife.
  Deshalb zählt die GUI selbst mit: geöffnet mit AUD_SMALL, Vorrat
  höchstens drei Abschnitte, abgebaut nach den vergangenen Takten
  (Bytes je Sekunde), geschrieben wird nur, was ohne Warten passt.
  `mm_pump` aus der Hauptschleife.
- waveOut: GetNumDevs/GetDevCaps („AT-DOS Wave (FAPI)“), Open mit
  WAVE_FORMAT_QUERY und CALLBACK_WINDOW/TASK/FUNCTION (MM_WOM_OPEN/
  DONE/CLOSE), Prepare/Unprepare/Write, Schleifen (WHDR_BEGINLOOP/
  ENDLOOP, dwLoops, BreakLoop), Pause/Restart/Reset, GetPosition,
  Lautstärke über AUDMIX_WAVE, Fehlertexte deutsch. Ein Puffer ist fertig,
  wenn seine Spielzeit vorbei ist (nicht, wenn er im Kartenpuffer liegt).
  Funktionsrückrufe laufen im Zusammenhang der Task mit DS = hInstance
  (`mm_task` vor jeder Nachrichtenabfrage).
- sndPlaySound: Datei oder Speicher (SND_MEMORY), SND_ASYNC/LOOP/
  NOSTOP/NODEFAULT, NULL hält an; Namen aus WIN.INI `[sounds]` (Teil vor
  dem Komma), sonst Suche wie WinExec, sonst SystemDefault. MessageBeep
  nimmt SystemHand/Question/Exclamation/Asterisk/Default, ohne Klang den
  Piepser (FAPI_BEEP).
- Dazu timeGetTime/timeGetSystemTime/timeGetDevCaps/timeBegin/EndPeriod,
  mmsystemGetVersion 030Ah, OutputDebugStr (ins GUI.LOG); waveIn, MIDI,
  aux, joy melden kein Gerät (Stufe 2: midiOut, MCI, mmio).

Geprüft in QEMU (`-device sb16`, Mitschnitt als WAV, Auswertung je
Viertelsekunde): Testprogramm im Scratchpad spielt DING.WAV synchron
(780 Hz, 0,5 s), über waveOut 16 Puffer à 2.756 Byte 441 Hz bei 11 kHz
mit Funktionsrückruf (4 s, 16 × WOM_DONE, Close 0), dann AKKORD.WAV
asynchron (1,1 s); Notepad danach unverändert. Nicht geprüft: 86Box,
Programme aus Windows 3.1 mit Ton (Klangrecorder kommt mit Stufe 2).

### Stand: MMSYSTEM Aufnahme (17.12.2026)

waveIn* und MCI waveaudio record/save/„open new“ über die Aufnahme der
Audio-FAPI, eigener Aufnahmethread in GUI.EXE; Einzelheiten und Prüfung
in `docs/MULTIMEDIA.md` Stufe 2 (Prüfprogramm `MMTEST.EXE`).

### Stand: MMSYSTEM Stufe 2 – MIDI, MCI, mmio (26.11.2026)

Ziel: Medienwiedergabe (MPLAYER) und Klangrecorder (SOUNDREC) aus
Windows 3.1 laufen (Dateien nur im Scratchpad, nicht im Repository).
Gemeinsame Definitionen in `gui/mm.h`.

- `gui/mmmidi.c`: midiOut mit zwei Geräten – MPU-401 (AUD_MIDI*) und
  ein eigener FM-Synthesizer (Klänge wie PLAY, Tabellen `__far`), dazu
  der Mapper (FFFFh). GetNumDevs/GetDevCaps/Open/Close/ShortMsg/LongMsg/
  Reset/CachePatches/Message; Lautstärke NOTSUPPORTED. Sequenzer für
  MCI: SMF bis 48 KB (auch RIFF-RMID) in einem Segment, Tempo, Suchen,
  getrieben aus `mm_pump` nach timeGetTime.
- `gui/mmio.c`: mmioOpen (PARSE/DELETE/EXIST/CREATE/ALLOCBUF, Speicher-
  dateien), Read/Write/Seek, Puffer (Get/SetInfo, SetBuffer, Flush,
  Advance), FOURCC, InstallIOProc (eigene E/A-Prozeduren seit
  15.12.2026), Descend/Ascend/CreateChunk (RIFF).
- `gui/mci.c`: Geräte waveaudio (Wiedergabe über den Strom von Stufe 1,
  Besitzer 3) und sequencer, bis 4 offen; mciSendCommand (OPEN/CLOSE/
  PLAY/STOP/PAUSE/RESUME/SEEK/STATUS/SET/GETDEVCAPS/INFO/SYSINFO/BREAK/
  SOUND), mciSendString mit Wörtertabelle, MM_MCINOTIFY, deutsche
  Fehlertexte, mciExecute. Ohne `[mci]` in SYSTEM.INI bzw. `[mci
  extensions]` in WIN.INI nimmt `gui/ini.c` Vorgaben (WaveAudio,
  Sequencer, wav/mid/rmi), ebenso `[intl]` deutsch (SOUNDREC zeigte
  sonst „0 Sek.“ – sDecimal fehlte).
- waveIn meldet kein Gerät (Aufnahme braucht einen Eingabeweg im Kernel).
- Für MPLAYER: Dialog als Hauptfenster mit Menü und eigener Klasse aus
  der Vorlage (`gui/dlg.c`), WM_CTLCOLOR (Dialog und DefWindowProc),
  Systembitmaps der Pfeile (OBM_*, `sys_bitmap` in user.c), CREATESTRUCT
  mit relativen Koordinaten für Kindfenster, GetMessagePos,
  CreatePatternBrush/SetBrushOrg, leere Metadateien, OLESVR-Stummel.
- Spur: `SET GUITRACE=2` schreibt jeden Import sofort ins GUI.LOG
  („T xxxx“) – für Hänger ohne MessageBox. Spurkennung jetzt Modul << 11
  (Bit 15 = Aufruf ohne Rückkehr), ausgegeben wie bisher als Modul << 12.
  Gespurt werden nur Importe aus eingebauten Modulen – echte DLLs
  exportieren auch Daten, oft im Codesegment (die IIDs von COMPOBJ wurden
  sonst zum Spur-Thunk). `SET GUITRACEDLL=VBA,…` nimmt bis zu zwei echte
  DLLs dazu (Modul 14–15, Zeile „Spur-DLLs“ im GUI.LOG; nur Module mit
  Funktions-Importen nennen).

Geprüft in QEMU (`-device sb16` + AdLib, Mitschnitte): Testprogramm –
FM A4/A5 je 1 s, Sequenzer ODE.MID, MCI waveaudio AKKORD.WAV (Länge
1.130 ms), mmio schreibt und liest ein WAV; MPLAYER: Gerät Sequenzer,
Öffnen-Dialog, CANYON.MID spielt über FM, Regler läuft, Skala Zeit/
Titel; SOUNDREC lädt und spielt AKKORD.WAV (1,13 Sek.). PROGMAN und
Notepad danach unverändert. Offen: Wellenform im Klangrecorder bleibt
flach, Beschriftungen abgeschnitten (feste Schrift – kommt mit
TrueType), Aufnahme, 86Box.

### Stand: Tonthread (01.12.2026)

Auftrag des Nutzers (nach 6.5 Stufe 6, Threads): „mach Stufe 6 und danach
den Tonthread“. Vorher fütterte nur die Hauptschleife (`mm_pump`) die
Karte nach – rechnete ein Programm, ohne GetMessage zu rufen, riss der
Ton nach dem Vorrat von drei Abschnitten ab, der MIDI-Sequenzer stand.

- `gui/mmsystem.c`: beim ersten MMSYSTEM-Aufruf (`mm_init`, auch über
  `md_init`) startet `mm_thr_start` – wenn es einen Audiotreiber gibt –
  einen Thread (FAPI_THREAD, Stapel
  2 KB in eigenem Segment, DS = DGROUP der GUI). Er ruft alle 10 ms
  (ohne Ton alle 100 ms) `mm_feed`: Sequenzer weiter, Uhr, Daten für
  waveOut, sndPlaySound und MCI waveaudio – nur nachschieben, nichts
  beenden. Rückrufe, MM_WOM_DONE, Ende von sndPlaySound und MCI-
  Benachrichtigungen bleiben in `mm_pump` der Hauptschleife (sie
  fassen Fenster und Schlangen der Programme an).
- Sperre `mm_lock`/`mm_unlock`: RAM-Semaphore; der Hauptthread nimmt sie
  geschachtelt (`lk_depth` – alle Win16-Programme laufen auf ihm, ein
  Rückruf darf wieder in MMSYSTEM rufen), der Tonthread erkennt sich an
  seinem Stapelsegment. Gesperrt sind die Aufrufe, die den Zustand
  ändern: waveOutOpen/Close/Write/Reset/GetPosition, sndPlaySound,
  midiOutOpen/Close/ShortMsg/LongMsg/Reset, mciSendCommand/
  mciSendString (je eine Hülle um `name_u`), mm_pump, mm_task_end.
  Startet der Thread mitten in einer gesperrten Stelle, nimmt der
  Hauptthread die Semaphore sofort nach.
- Ohne freien Taskplatz läuft alles wie vorher aus der Hauptschleife
  (GUI.LOG „Tonthread: kein Platz“).
- Geprüft in QEMU mit SB16- und AdLib-Mitschnitt (Testprogramme nur im
  Scratchpad): sndPlaySound + 2,5 s Rechnen – vorher kein Ton, jetzt der
  ganze Klang; waveOut mit zwei Puffern – vorher 0,3 s, Lücke, 0,8 s,
  jetzt 2 s am Stück, beide Puffer WHDR_DONE; MCI-Sequenzer während 4 s
  Rechnen – vorher ein kurzer Schwall am Ende, jetzt die Musik.
  86Box 386DX/40 mit 4 MB und SB16 (ohne Mitschnitt): beide Programme
  laufen durch, GUI endet sauber, fsck sauber. Ohne Audiotreiber
  (`mm_caps` 0) startet kein Thread.

### Stand: Systemsteuerung (26.11.2026)

Ziel: CONTROL.EXE mit MAIN.CPL, SND.CPL und DRIVERS.CPL aus Windows 3.1
(nur im Scratchpad, nicht im Repository; CPLs in `WINDIR\SYSTEM`, dazu
CONTROL.INF/SETUP.INF der Windows-Diskette 1).

- **DLLs zur Laufzeit** (bisher nur eingebaute Module): LoadLibrary lädt
  über `path_find`, erkennt ein geladenes Modul auch am Pfad (der Modulname
  „MAINCPL“ ist nicht der Dateiname – sonst zweite Instanz), ruft LibEntry
  wie Windows (`call_lib` in gcrt.asm: DI = DS = hInstance, CX = Halde,
  ES:SI = 0) und gibt das Autodata als hInstance zurück; `mod_of_inst`
  ordnet hInstance (Task, Modulnummer oder DS einer DLL) dem Modul zu
  (LoadString, LoadBitmap, Dialogvorlagen …). FreeLibrary ruft WEP.
  GetProcAddress mit Namen: residente und nicht residente Namen aus der
  Datei (`w16_ord_byname`), bei eingebauten Modulen eine Namenstabelle, die
  mkexp.py erzeugt (`exp_byname`, KEYBOARD.SetSpeed). Importe aus schon
  geladenen DLLs löst der Lader auf (`w16_entry`).
- **LocalInit(DS, 0, n)** legt die Halde wie Windows in die letzten n Bytes
  des Segments (bei einer DLL hinter die statischen Daten). Vorher lag sie
  ab 16 und überschrieb die Daten der DLL – die Ländereinstellungen
  stürzten mit einem Text als Selektor ab. `lh_grow` vergrößert das Segment
  jetzt auch, wenn am Ende nur 1–7 Byte frei sind.
- **get_bp2** (DS des Aufrufers in Exporten wie LocalAlloc) liest [bp+2] –
  sichert der Export vor BP noch SI/DI, ist das falsch (LocalAlloc lief auf
  DS 0). Solche Exporte sind dünne Mäntel um eine Hilfe; build.sh prüft es
  mit `tools/bp2check.py` (wdis).
- `gui/cpl.c`: LZEXPAND (SZDD entpacken in LZCopy/CopyLZFile, sonst rohe
  Handles), VER (VerFindFile/VerInstallFile, keine Versionsdaten), Comm-
  und WNet-Stummel, installierbare Treiber (keine), DlgDirList/-Select,
  ChildWindowFromPoint, EqualRect. USER: Doppelklick im Client für
  Klassen mit CS_DBLCLKS (gab es noch nicht), Set/GetDoubleClickTime,
  SwapMouseButton, SetSysColors (WM_SYSCOLORCHANGE, neu zeichnen). GDI:
  ExcludeClipRect, FillRgn, Add/RemoveFontResource, GetRasterizerCaps
  (noch ohne TrueType). KERNEL: Find/Load/Sizeof/FreeResource,
  LocalShrink, INT 21h 2Ah mit Wochentag. Nachrichtenschlangen in einem
  eigenen Segment (`TQ`, 10 KB weniger in DGROUP).
- INI-Vorgaben ohne Abschnitt: SYSTEM.INI `[keyboard]`, `[boot]`
  language.dll, `[boot.description]`; WIN.INI `[intl]` mit leeren
  s1159/s2359, `[ports]` (LPT1–3, COM1–4, FILE:).
- GUITRACE=2 schreibt jetzt auch Rückgaben (`R`, `DX`), Formate von
  wsprintf und Profilzugriffe; GUITRACE ≥ 1 die Selektoren jedes Moduls
  (Absturzstelle CS:IP zuordnen).

Geprüft in QEMU: CONTROL zeigt alle 11 Symbole, es öffnen Farben,
Schriftarten, Anschlüsse, Maus, Desktop, Tastatur, Datum/Uhrzeit,
Ländereinstellungen (mit Beispielen für Datum, Zeit, Währung, Zahl),
Klang und Treiber; Drucker öffnet („Kein Standarddrucker“) und meldet
danach, die Informationsdatei für die Druckerliste fehle (Drucken gibt es
noch nicht).
PROGMAN und Notepad danach unverändert. Offen: 86Box (GDI.UnicodeToAnsi
und Schriftarten installieren inzwischen erledigt, s. „Schriftressourcen und
Schriftarten-Bereich“; Desktop öffnet inzwischen in unter 3 s; zu schmale
Felder s. u.).

Nachgezogen (04.12.2026, in QEMU geprüft):

- **Farben**: Vorschau und Farbpalette blieben grau. MAIN.CPL zeichnet sie
  selbst in WM_PAINT des Dialogs unter Statics mit `SS_USERITEM` (0Ah) –
  die zeichnen unter Windows nichts, unsere malten Hintergrund darüber.
  Dazu sind Statics wie unter Windows für die Maus durchsichtig
  (HTTRANSPARENT): Klicks auf Vorschau und Farbfelder gehen an den Dialog.
  Schemata und Muster kommen aus der CONTROL.INI (Setup legt sie aus
  CONTROL.SRC an; die deutsche Fassung kennt kein „Windows-Standard“, die
  Liste beginnt dann mit Arizona).
- **Klang**: Ereignisliste war leer – WIN.INI `[sounds]` fehlt ohne Setup;
  jetzt Vorgaben wie nach Setup (Standard, Hinweis, Windows-Start, Windows
  beenden, Kritischer Abbruch, Frage, Sternchen mit DING/CHORD/TADA/CHIMES);
  MessageBeep spielt sie, wenn die Dateien da sind. DlgDirList zeigte als
  Verzeichnis „c:\c:\windows“ (DosQCurDir liefert das Laufwerk schon mit).
- **Datum/Uhrzeit** zeigte „4 . 2 . 6“: die Felder sind randlose EDITs mit
  ES_CENTER, genau 8 Dialogeinheiten (zwei Ziffern) breit – unser EDIT
  zeichnete in festen 8-Punkt-Zellen mit 2 Punkten Rand und rollte. Jetzt
  zeichnen EDITs in Dialogen (Elternkette bis #32770) proportional in der
  Dialogschrift wie Windows (`e->prop` in edit.c: Zeichnen, Schreibmarke,
  Klicken, Rollen in Zeichen ab Zeilenanfang, Umbruch nach Punkten,
  ES_CENTER/ES_RIGHT); ohne WS_BORDER kein Innenrand. Notepad und andere
  Hauptfenster-EDITs bleiben bei der festen Schrift.

Nachgezogen (vom Nutzer in 86Box P3B-F gemeldet: „Schriftarten“ ->
#GP 001F:0312 in `fmemcpy`): MAIN.CPL öffnet die Dateien aus `[fonts]`
(`ARIAL.FOT` …) per OpenFile ohne Pfad – Windows sucht dann wie LoadModule
(aktuelles, Windows-, SYSTEM-Verzeichnis, Programm, PATH); unser OpenFile
suchte nur im aktuellen Verzeichnis. Danach war der Griff für die Vorschau
0, GlobalLock lieferte NULL und CreateFontIndirect(NULL) kopierte 50 Byte
ab 0000:0000 (QEMU prüft das nicht). Jetzt sucht OpenFile über `path_find`
(neu mit `WINDIR\SYSTEM`), CreateFontIndirect(NULL) gibt 0 wie Windows.
Geprüft in QEMU mit Grenzprüfung in fmemcpy (Testbau): Dialog, Auswahl,
Vorschau („AaBbCcXxYyZz 123“), keine Kopie über ein Segmentende. Offen:
die Vorschau nimmt die Systemschrift, TrueType-Schriften gelten dort als
„Bildschirm- oder Plotterschriftart“ (die .FOT wird nicht ausgewertet).

Fenstergröße am Rahmen (vom Nutzer gemeldet: PROGMAN ließ sich nicht
verkleinern): Fenster mit WS_THICKFRAME (nicht maximiert) haben am Rahmen
einen Ziehbereich (`hittest` -> `HTSIZE` | Kanten, Ecken 16 Punkte), das
Ziehen zeigt wie beim Verschieben einen Umriss (`dg_edge` in user.c),
Mindestmaß drei Titelknöpfe breit, Titel hoch; beim Loslassen `win_move`
(WM_SIZE). In QEMU geprüft: PROGMAN rechts unten größer, links und oben
kleiner. Zeigerform, Tastatur und WM_GETMINMAXINFO: siehe „Zeigerformen
und Fenstergröße“.

#### Zeigerformen und Fenstergröße (04.12.2026)

Gebaut (in QEMU geprüft mit Notepad aus Windows 3.1 und den eigenen
FX-Programmen):

- **Zeiger im Speicher wie Windows 3.1** (23.12.2026, vom Nutzer
  gemeldet): der Office-Manager MSOFFICE.EXE stürzte ab, sobald die Maus
  auf seiner Leiste stehen blieb („Ausnahme 0“). Er liest über
  LockResource(GetCursor()) die Form des Zeigers, um die Kurzhilfe
  darunter zu setzen, und teilte bei unserem eigenen Kopf durch 0. Jetzt
  steht dort ein CURSORICONINFO (12 Byte, dann UND- und XOR-Maske), wie
  bei Symbolen schon länger; Eigenes liegt hinter den Masken. R_USER
  „USER.Cursor.CurInfo.*“, Soll aus Windows 3.11; QEMU (Kurzhilfe, Word
  und PowerPoint über die Leiste) und 86Box P3B-F.
- **Auswahllisten und Menüs per Maus schließen** (24.12.2026, vom Nutzer
  gemeldet, Excel 5): der zweite Klick auf den Pfeil von Schriftart,
  Größe, Zoom oder Namenfeld ließ die Liste offen. Sie liegt ohne Besitzer
  über dem Hauptfenster; `activate()` schickte dem schon aktiven Fenster
  deshalb noch einmal WM_ACTIVATE, Excel schloss die Liste und klappte sie
  mit demselben Klick wieder auf. Jetzt wie Windows 3.1 (R_MSG
  „USER.Seq.Oben.*“). Dazu `menu_track`: war die Maus schon im
  Klappmenü, schließt ein Klick auf den Titel sofort (vorher erst der
  zweite); öffnete bloßes Darüberfahren das Menü, lässt der erste Klick
  es offen. Gegen Excel unter Windows 3.11 verglichen.
- **Menü des Office-Managers** (24.12.2026, vom Nutzer gemeldet): ein
  Klick auf das Office-Symbol der Leiste zeigte kein Menü. MSOFFICE.EXE
  ruft TrackPopupMenu schon bei WM_LBUTTONDOWN, `menu_popup` hielt die
  noch gedrückte Taste für einen Klick daneben und schloss sofort. Jetzt
  gilt der Stand der Tasten beim Aufruf (`mbtn`). Dazu nach der
  Windows-Beschreibung: kein Eintrag vorab markiert, TPM_CENTERALIGN/
  TPM_RIGHTALIGN, TPM_RIGHTBUTTON (Loslassen rechts wählt), ein Klick im
  übergebenen Rechteck schließt nicht. QEMU mit Office 4.3c (öffnen,
  Punkt wählen, daneben klicken), RUNALL zeilengleich.
- **Rechtsklick löschte ein Objekt** (28.12.2026, Betatest, Visual Basic
  4.0): Passt ein Kontextmenü unten nicht, rückt es nach oben, der Zeiger
  steht dann auf einem Eintrag, und das Loslassen der rechten Taste wählte
  ihn, bei einem Steuerelement in Visual Basic „Delete“. Gemessen unter
  Windows 3.11: der linke Rahmen gehört zu keinem Eintrag, und passt das
  Menü rechts nicht, klappt es nach links vom Zeiger auf (vorher an den
  Bildschirmrand geschoben). Beides jetzt ebenso. Bewusste Abweichung:
  das erste Loslassen am Aufrufpunkt wählt nie etwas; Windows wählt dort,
  wenn das Menü nach links klappt. QEMU (eigenes Prüfprogramm neben
  Windows 3.11, Visual Basic 4.0, Notizen), RUNALL 0 ungeklärt.
- **Mauszeiger mit Formen** (`gui/cursor.c`): vorher gab es nur den Pfeil,
  LoadCursor lieferte immer 5001h. Jetzt ist ein Zeiger ein Segment (Kennung
  `CU`, Hotspot, Zeilen, je 32 Zeilen UND-/XOR-Maske); eingebaut sind die
  elf IDC_*-Formen als eigener Entwurf (Pfeil, I-Balken, Sanduhr, Kreuz,
  Pfeil hoch, Größenpfeile in vier Richtungen und je Achse). LoadCursor mit
  Instanz liest RT_GROUP_CURSOR/RT_CURSOR (einfarbiges DIB, 32 breit
  bevorzugt), dazu CreateCursor, CopyCursor, DestroyCursor, ShowCursor
  (Zähler). gdi.c zeichnet Formen bis 32×32 mit Hotspot, auch über den
  linken/oberen Rand, mit UND/XOR wie Windows (XOR invertiert – der I-Balken
  ist auf Weiß schwarz); Hintergrund beim Direktzeichnen 5 Byte × 32 Zeilen
  je Ebene im Puffersegment (DGROUP ist voll). Die Klasse merkt hCursor
  (GetClassInfo, Get/SetClassWord GCW_HCURSOR/GCW_HICON); eingebaute Klassen
  den Pfeil, EDIT den I-Balken.
- **WM_SETCURSOR** wie Windows: die Hauptschleife kann einem Programm nicht
  synchron senden, sie merkt Fenster, Trefferstelle (HT* von Windows, auch
  HTLEFT … HTBOTTOMRIGHT) und Mausnachricht vor; der Task schickt es sich
  beim nächsten Nachrichtenabruf selbst (`cur_pending`, der Task wird dafür
  geweckt). Ein beschäftigtes Programm behält so seinen Zeiger (Sanduhr).
  DefWindowProc fragt erst das Elternfenster, dann: Arbeitsbereich =
  Klassenzeiger des Fensters unter der Maus, Rahmen = Größenpfeil, sonst
  Pfeil. Fenster ohne Task bekommen den Vorgabezeiger direkt, FX-Programme
  (über den Server) seit 22.12.2026 auch beim nächsten Nachrichtenabruf,
  aber ohne Umweg über ihre Fensterprozedur (sonst zwei Umläufe je
  Mausbewegung). Ihre Klassen haben den Pfeil (`GuiRegisterClass` kennt
  keinen Zeiger) – vorher blieb in PROGMAN und Systeminfo der Größenpfeil
  vom Rand stehen. Modal gesperrte Fenster: Pfeil.
- **WM_GETMINMAXINFO**: Vorgaben wie Windows (Maximalgröße/-lage,
  MinTrackSize drei Titelknöpfe, MaxTrackSize Bildschirm), beim Maximieren
  und beim Ziehen am Rahmen. Beim Ziehen mit der Maus fragt die Hauptschleife
  beim Drücken vor (wie WM_SETCURSOR), bis die Antwort da ist gelten die
  Vorgaben.
- **Verschieben / Größe ändern** im Systemmenü (vorher grau): Umriss mit den
  Pfeiltasten in Schritten zu 8 Punkten oder mit der Maus, Eingabe oder
  Klick übernimmt, Esc bricht ab; beim Größenändern wählt der erste Pfeil
  die Kante, die zweite Richtung macht eine Ecke daraus (wie Windows 3.1).
  Grau bei maximierten/minimierten Fenstern, „Größe ändern“ nur mit
  WS_THICKFRAME.
- Nebenbei: **Alt+Leertaste** öffnete das Systemmenü nicht – der Kernel
  liefert bei Alt das Zeichen 0, WM_SYSCHAR kam für die Leertaste nie.

Offen: farbige Zeiger (Windows 3.x kennt nur einfarbige), Verschieben von
Symbolen per Tastatur, ClipCursor.

### Stand: TrueType (26.11.2026)

Wunsch des Nutzers („Systemsteuerung und TrueType-Fonts“), eigener Code
nach der Spezifikation (Apple TrueType Reference, OpenType `glyf`/`cmap`):

- `gui/ttf.c`: sucht beim ersten Gebrauch (seit 23.12.2026 gemerkt in
  `X:\DOS\SYSTEM\FONTS.LST`, `docs/OPTIMIERUNG.md` B19) `*.TTF` in `WINDIR\SYSTEM`,
  `WINDIR` und `X:\DOS\FONTS` (dorthin legt COREFONT die Core Fonts),
  bis 240 Schriftschnitte (bis 23.12.2026 48: mit Office und den Core Fonts
  fehlten die letzten aus `X:\DOS\FONTS`, z. B. Times New Roman; die Tabelle
  wächst jetzt in Schritten von 48, `fc_room`); Familie aus `name` (ID 1), Stil aus `head.macStyle`,
  feste Breite aus `post`, Symbol aus `cmap` 3/0. Zu einer LOGFONT
  (Familie, Fett/Kursiv, Höhe – positiv Zellhöhe, negativ Geviert) wählt
  `tt_find` die beste Datei; fehlt der fette Schnitt, wird fett simuliert
  (um einen Punkt versetzt geodert).
- Raster: Punkte in 26.6 skaliert, Kurven (quadratisch) in Stücken,
  zusammengesetzte Glyphen rekursiv, Füllen nach der Nicht-Null-Regel an
  Pixelmitten, Ausfallschutz in Zeilen und Spalten (sonst fehlte z. B.
  der Querstrich des „e“ bei Times 20). Keine Hinting-Anweisungen – bei
  kleinen Größen weicher als unter Windows 3.1, aber lesbar.
- Bis 4 gerade benutzte Schriften gleichzeitig, je ein 48-KB-Segment mit
  den gerasterten Zeichen (ANSI 32–255 über die Tabelle von CP1252 nach
  Unicode, Symbolschriften über F000h + Zeichen); voll -> neu beginnen.
- GDI: CreateFont/CreateFontIndirect behalten die LOGFONT (eigenes
  Segment), TextOut/ExtTextOut (Ausrichtung, Hintergrund, unterstrichen,
  durchgestrichen), GetTextExtent, GetTextMetrics, GetCharWidth,
  GetTextFace kennen TrueType; EnumFonts/EnumFontFamilies melden die
  Familien (FontType 4), GetRasterizerCaps meldet TrueType an.
- COMMDLG ChooseFont listet die Familien, übernimmt sie in die LOGFONT
  (Symbol/feste Breite) und zeigt das Muster in der gewählten Schrift.

Geprüft in QEMU mit den Schriften von der Windows-3.1-CD (nur im
Scratchpad): Testprogramm mit Arial 10/18 fett, Times 20/30 kursiv,
Courier New unterstrichen, Arial 60, Symbol, Wingdings – Maße plausibel;
Write schreibt in Arial, ChooseFont listet alle sechs Familien, Times 20
gewählt wirkt im Text. PROGMAN unverändert. Offen: Hinting, Drehung
(lfEscapement), Unterschneidung.

#### Schriftressourcen und Schriftarten-Bereich (03.12.2026)

Gebaut (in QEMU geprüft mit CONTROL.EXE/MAIN.CPL und den Schriften der
Windows-3.1-CD, `[fonts]` wie SETUP sie einträgt; Notepad, Shell, HELLOW
unverändert):

- **.FOT** (Schriftressource von Windows 3.1): NE-Datei ohne Segmente mit
  FONTDIR (Typ 7) und Ressource 0CCh = Name der TTF-Datei (ohne Pfad neben
  der .FOT, sonst im SYSTEM-Verzeichnis). `ttf.c` liest beim ersten
  Gebrauch zuerst WIN.INI `[fonts]` (.FOT/.TTF) und danach wie bisher die
  Verzeichnisse; bis 48 Gesichter. `AddFontResource`/`RemoveFontResource`
  nehmen .FOT/.TTF zur Laufzeit auf bzw. heraus (.FON: angenommen, gezeichnet
  aus den beim Start gelesenen .FON-Dateien).
  Die Datei darf auch anders heißen als .FOT (31.12.2026): Das Setup von
  Access 2.0 meldet so seine Zierschrift an, die Überschriften der Tafeln
  beim Kopieren standen vorher in einer Ersatzschrift. Entscheidend ist
  jetzt die Ressource 0CCh; ohne sie bleibt es bei der Antwort 1.
- **CreateScalableFontResource** legt eine .FOT im Aufbau von Windows an
  (MZ, NE-Bibliothek ohne Segmente, FONTDIR mit den Maßen aus head/hhea/OS/2
  in Schrifteinheiten, Familie/voller Name/Stil aus `name`, 0CCh mit dem
  TTF-Namen, „FONTRES:Familie“). Nachgemessen an den .FOT der CD – mit
  WINGDING.TTF erzeugt stimmt sie bis auf Kleinigkeiten (dfMaxWidth,
  Stilname) überein.
- **VER**: `GetFileResourceSize`/`GetFileResource` lesen Ressourcen einer
  NE-Datei ohne sie zu laden – MAIN.CPL holt so aus der .FOT den TTF-Namen
  (ohne ihn: „Bildschirm- oder Plotterschriftart“, Größe der .FOT statt der
  TTF). Dazu `GetFileVersionInfo(Size)` (Typ 16) und `VerQueryValue`
  (Blöcke im Win16-Aufbau, Pfade wie `\StringFileInfo\040704E4\…`).
- Ergebnis: MAIN.CPL zeigt Arial als „skalierbare TrueType-Schriftart“ mit
  67 KB und Muster in Arial.
- Nebenbei: Fenstertexte bis 255 Zeichen (title[] bleibt 64 für Titel und
  Knöpfe, der volle Text je Fenster in einem eigenen Segment, `w_text`/
  `w_settext` – die Erklärung in MAIN.CPL ist 110 Zeichen lang); statische
  Texte messen beim Umbruch mit derselben Breite, mit der sie zeichnen;
  einzeilige Felder brechen nicht um, sondern setzen eng.
- COMMDLG wie Windows: der Hook bekommt WM_INITDIALOG erst nach der
  eigenen Einrichtung (alle vier Standarddialoge), Owner-Draw-Listen fremder
  Vorlagen zeichnet der Dialog selbst (Verzeichnisliste von MAIN.CPL),
  `commdlg_LBSelChangedNotify` nach Verzeichnis-/Laufwerkswechsel und
  Auswahl, `commdlg_FileNameOK` vor OK; nach Verzeichniswechsel steht das
  Muster wieder im Eingabefeld. EDIT meldet bei WM_SETTEXT EN_UPDATE/
  EN_CHANGE wie Windows.
- Werkzeug: **F11** schaltet bei `GUITRACE=1` die Vollspur (=2) ein und aus
  – nur um den interessanten Moment, sonst ist sie zu langsam. Testfalle:
  ohne `CACHE=…,0` geht beim harten Beenden von QEMU das Ende von GUI.LOG
  verloren.

„Schriftarten hinzufügen“ in MAIN.CPL (03.12.2026): die Liste blieb leer,
weil der Dialog kein WM_ENTERIDLE schickte – MAIN.CPL sucht die
Schriftartennamen genau dort („Sucht nach Schriftartennamen“). dlg.c
`dlg_run` schickt es jetzt wie Windows dem Besitzer, sobald die Schlange
leer ist (einmal je Leerlauf, nicht bei DS_NOIDLEMSG). Danach fehlte GDI.467
`UnicodeToAnsi` (nicht dokumentiert, MAIN.CPL wandelt die UCS-2-Namen der
name-Tabelle damit; Parameter Quelle, Ziel; big-endian am ersten Zeichen
erkannt, 80h–9Fh nach Windows-1252). Der Lader nennt fehlende Importe im
GUI.LOG (Modul + Ordinalzahl hex, z. B. `GDI01D3`). In QEMU: Liste in
C:\WINDOWS\SYSTEM zeigt alle Schriften („Arial (TrueType)“, „Courier 10,12,15
(VGA res)“ …), im leeren C:\WINDOWS „Es wurden keine Schriftarten gefunden“.

Excel 5, VBA (03.12.2026): die Meldung „Beim Initialisieren der VBA-
Bibliotheken ist ein Fehler aufgetreten“ kam von `timeSetEvent` (MMSYSTEM),
das bisher immer 0 lieferte – VBA.DLL legt beim Start einen Zeitgeber an
(gefunden mit `GUITRACEDLL=VBA`: VBA.1 ruft timeGetDevCaps,
timeBeginPeriod, timeSetEvent). Jetzt bis 8 Zeitgeber, einmalig oder
periodisch, Rückruf TimeProc(id, 0, dwUser, 0, 0) wie die übrigen
MMSYSTEM-Rückrufe beim Abholen von Nachrichten der anlegenden Task
(Auflösung 10 ms), timeKillEvent, frei beim Ende der Task. Excel lädt danach
VBAINTL und meldete „Nicht genügend Arbeitsspeicher, um Microsoft Excel
auszuführen“: LoadMenu scheiterte, die Menütabelle hatte 32 Plätze. Jetzt
128 Menüs in bis zu vier Segmenten zu 32 (`mts`, `MT(i)`), je 32 Einträge;
Handles ab 8000h (vorher 7000h – derselbe Bereich wie die DC-Handles).
Danach fehlte die Klasse `COMBOLBOX` (Klappliste, Excel legt sie für die
Werkzeugleisten selbst an) – jetzt eine gewöhnliche Liste. Excel zeigt
damit sein Hauptfenster mit Menüleiste und Symbolleisten (QEMU); offen:
Startbild (Bitmap zerstört gezeichnet), „Für Hilfe über die Warnung …“ in
der Statuszeile, INT 21h AX=45BFh im GUI.LOG.

Word 6 (03.12.2026, Testabbild aus den installierten Dateien der Disketten
des Nutzers, nur im Scratchpad): fehlten 21 Importe und ein Laderschritt.
- Lader: WWINTL.DLL importiert 54 Einsprünge aus WINWORD.EXE selbst.
  Windows legt das Modul des Programms vor seinen DLLs an; hier laden die
  DLLs zuerst – solche Importe merkt der Lader (`pend_add`: Selektor,
  Stelle, Art, Ordinalzahl) und trägt sie nach dem Laden des Programms
  ein (`pend_apply`, Codesegmente kurz zu Daten). `patch_chain` aus
  reloc_seg herausgelöst.
- Neu: GDI GetCharABCWidths (A = C = 0), GetGlyphOutline (GDI_ERROR),
  GetKerningPairs (0), SetAbortProc, GetBrushOrgEx, Get/SetWindow-/
  ViewportExt-/OrgEx, ScaleViewportExtEx; USER GetMessageTime,
  GetNextWindow, MapWindowPoints, ShowOwnedPopups, RedrawWindow,
  ScrollWindowEx, GetMenuCheckMarkDimensions, SetMenuItemBitmaps,
  IsCharLower, GetSystemMenu (eigenes Systemmenü je Fenster, vorher immer
  0 – Word hielt das für Speichermangel); KERNEL FreeModule; neues
  eingebautes Modul TOOLHELP (65 TaskFindHandle; Spurnummer 13,
  GUITRACEDLL deshalb 14–15).
- INT 21h 45h/46h (Handle verdoppeln – auch Excels `AX=45BFh`) und 5Ch
  (Bereich sperren über FAPI_FILELOCK; ohne: „SHARE.EXE laden“).
- Systembitmaps (eigene Zeichnung): OBM_REDUCE/ZOOM/RESTORE und gedrückt,
  OBM_CLOSE, OBM_CHECK, OBM_CHECKBOXES (4 × 3 Felder zu 13 Punkten),
  OBM_MNARROW, OBM_COMBO.
- Klassennamen bis 47 Zeichen (SDM registriert „bosa_sdm_Microsoft Word
  6.0“).
Word zeigte damit sein Hauptfenster mit Menüleiste; danach meldete ein
SDM-Dialog „Nicht ausreichender Arbeitsspeicher …“. Ursache: Word legt sein
Dokumentfenster an (Kindfenster, aber nicht in einem MDICLIENT), benennt in
dessen Systemmenü „Wechseln zu…“ (SC_TASKLIST F130h) um und zerstört das
Fenster, wenn der Punkt fehlt. Jetzt: Systemmenü wie Windows 3.1 mit
„Wechseln zu… Strg+Esc“ (startet TASKMAN.EXE), das MDI-Systemmenü nur für
Kinder eines MDICLIENT. Dabei auch: `_lwrite`/`_hwrite`/INT 21h 40h mit 0
Byte setzen die Dateigröße auf die Stelle (wie DOS; Word verlängert so seine
Hilfsdatei), Bitmaps über 64 KB (4 Ebenen) je Ebene in einem eigenen
Segment (`bpl`, `bps_sel`; CreateCompatibleBitmap in Bildschirmgröße
scheiterte). Gefunden mit der Spur (GUITRACE=2) und Meldungen in
ModifyMenu: Word wandelt in einer Schleife alle Trennstriche (Kennung 0)
um, bis ModifyMenu scheitert – diese Fehlschläge sind normal.
Word 6 läuft damit bis zum leeren Dokument („Dokument1“, Lineal,
Symbolleisten, Statuszeile; QEMU).
Danach (03.12.2026, „weiter mit Word 6, Tippen ins Dokument“): Tippen kommt
an (SW_HIDE auf das aktive Fenster aktiviert das nächste sichtbare, wie
Windows). Formatleiste: Word unterklasst seine Kombinationsfelder und ruft
`ValidateRect` mit einem Rechteck in Bildschirmkoordinaten – unser
ValidateRect erklärte das ganze Fenster für gültig, die Felder blieben
leer (Rest des Tipp-Dialogs). Jetzt nur der getroffene Teil des
Änderungsbereichs. „Nicht genügend Arbeitsspeicher“ beim Anklicken der
Formatvorlage hatte drei Ursachen: (1) Word legt mit
`SetWindowWord(GWW_HINSTANCE)` die Halde seines Eingabefelds (Klasse
OpusFedt, Oberklasse von EDIT) in ein eigenes Segment – das ignorierten
wir; EDIT nimmt jetzt die Instanz des Fensters. (2) Word schreibt nach
`GlobalSize` an die Stapelobergrenze (DS:SP des Starts), wo unser
Haldenkopf lag – die Halde beginnt jetzt 16 Byte dahinter. (3)
`IsBadCodePtr` prüft wie Windows auf ein vorhandenes Codesegment mit DPL 3
(LAR), nicht nur VERR. Dazu: Owner-Draw-Kombinationsfelder (Klappliste
meldet WM_DRAWITEM/MEASUREITEM/COMPAREITEM über das Feld mit CtlType 3 an
dessen Elternteil, DROPDOWNLIST-Feld mit ODS_COMBOBOXEDIT,
CB_SET/GETITEMHEIGHT), Klassennamen in der Schreibweise von Windows
(„ComboBox“, „Edit“ … für GetClassName). Speichern unter geht (DOK1.DOC).
Werkzeuge: `GUITRACE=1` + F10 schreibt die Fensterliste (Klasse, Stil,
Lage) ins GUI.LOG; scheitert ein WM_CREATE, steht die Klasse dabei, ein
EDIT ohne Platz schreibt den Zustand der Halde (`lh_dump`).
Klappliste der Formatvorlage/Schriftart (04.12.2026): Word holt sich nach
einem Klick auf seine Werkzeugleiste die Mausnachrichten mit Filter aus der
Schlange (`PeekMessage` mit Fenster/Bereich) – unser `user_get_msg`
ignorierte Filter, Word bekam Zeichnen/Zeitgeber und brach ab. Jetzt
Filter wie Windows (Fenster samt Kindern, Nummernbereich; passende
Nachricht auch mitten aus der Schlange; WM_PAINT/WM_TIMER nur, wenn sie
passen). Dazu schickt das Kombinationsfeld seine CBN-Meldungen sofort
(SendMessage) und misst die Klappliste erst nach CBN_DROPDOWN – Word füllt
sie dort. Beide Listen klappen auf, Word zeichnet die Einträge selbst
(Schriften mit TrueType-Zeichen), Pfeiltasten wählen; Notepad 3.1:
Laufwerksliste im Öffnen-Dialog unverändert (QEMU).
Tastatur wie Windows (04.12.2026): (1) Umschalt/Strg kommen als eigene
WM_KEYDOWN/WM_KEYUP (VK_SHIFT, VK_CONTROL; lParam mit dem Zustand danach) –
Word merkt sich daraus, ob markiert wird; vorher markierte Umschalt+Pfeil
erst ab der zweiten Taste. Der Kernel meldet sie nicht einzeln: „gedrückt“
vor der nächsten Taste, „los“ beim nächsten Tasten- oder Mausereignis
ohne sie. (2) WM_CHAR/WM_SYSCHAR entstehen erst in `TranslateMessage`
(vorn in die Schlange, vor WM_KEYUP), wie Windows – Word ruft es für
eigene Kürzel nicht auf; vorher ersetzte z. B. Strg+Umschalt+F (Fett) die
Markierung durch das Zeichen 06h. FX-Programme und Fenster der GUI
bekommen das Zeichen weiter sofort. (3) `\b` (08h) in Menütexten ist wie in
Win16 ein Trenner „Rest rechtsbündig“ (Word: „Neu...\bStrg+N“) – beim
Messen und Zeichnen wie der Tab, der Text bleibt für GetMenuString
unverändert (Word liest ihn zurück und setzt ihn neu). Geprüft QEMU: Word
markiert mit Umschalt+Pfeil, Strg+Umschalt+F/Strg+Umschalt+S, Tippen;
Notepad 3.1 Tippen mit Umlaut, Öffnen-Dialog.
Rasterschriften (04.12.2026, „weiter“): `ttf.c` liest auch .FON (NE mit
FONT-Ressourcen, FNT 2.0/3.0 – eigene Umsetzung nach der Formatbeschreibung
von Windows 3.x; Vektorschriften übergangen), je Familie und Stil ein
Gesicht (Stilbit 40h, EnumFonts meldet sie nicht doppelt als TrueType).
Beim Anfordern die größte Größe, die in die verlangte Höhe passt (sonst die
kleinste), Zeichen spaltenweise in Zeilen umgesetzt, Fett durch Verbreitern
um einen Punkt; die Schrift belegt einen der vier Plätze des Zeichencaches,
die gemerkte Höhe (`RS_LFH`) spart erneutes Öffnen der .FON. Word zeigt
Statuszeile und Text in MS Sans Serif/MS Serif wie unter Windows (QEMU,
Notepad unverändert).
OpenType (04.12.2026, Frage des Nutzers nach Adobe-Schriften und
OpenType; Reihenfolge abgestimmt: .OTF mit TrueType-Umrissen, dann Type 1
wie ATM, dann OpenType mit CFF-Umrissen): `.OTF` wird wie `.TTF` gesucht
(Verzeichnisse, WIN.INI `[fonts]`, AddFontResource, Systemsteuerung);
Dateien ohne Tabelle `glyf` (CFF, Kennung „OTTO“) weist `add_ttf` vorerst
ab. AddFontResource nimmt jetzt auch .FON. Geprüft QEMU: Word listet eine
OpenType-Datei mit TrueType-Umrissen (Arsenal SC) und zeichnet Text darin,
Inter (CFF) erscheint nicht.
Type 1 wie ATM (04.12.2026): `gui/t1.c`, eigene Umsetzung nach „Adobe Type 1
Font Format“. Gesucht wird in den Schriftverzeichnissen, in `X:\PSFONTS`
(Ablage von ATM) und über `ATM.INI` `[Fonts]` (Name=PFM,PFB). Liest `.PFB`
(Abschnitte 80h) und `.PFA` (Hex), entschlüsselt eexec (55665) und die
Zeichenbefehle (4330, lenIV). Name und Stil kommen aus der `.PFM` daneben
bzw. in `PFM\`, sonst aus FamilyName/Weight/ItalicAngle. Beim Anfordern
landen Unterprogramme und die Zeichenbefehle der Zeichen 32..255 (über
Glyphennamen nach Windows-ANSI, Symbolschriften nach ihrer eigenen
Kodierung) entschlüsselt in einem eigenen Segment je Schrift. Der Deuter
kennt hsbw/sbw, Strecken, Kurven, Unterprogramme, Flex (OtherSubrs 0–2)
und seac (Akzente). Hinweise: nur die waagerechten (s. „Ausrichtung
Type 1/CFF“). Kubische Kurven werden
als Strecken an den Rasterer von ttf.c gegeben (`tt_edge`). EnumFonts
meldet Type-1-Familien ohne TrueType-Merker. Grenzen: höchstens 64 KB
Zeichenbefehle je Schrift (später behoben), Kursiv/Fett nur aus vorhandenen
Dateien bzw. Fett durch Verbreitern. Dabei behoben: ein von Word nicht
übersetztes Kürzel (Strg+Umschalt+F) ließ seinen Eintrag im Zeichenring
stehen, das nächste F bekam dessen Steuerzeichen. Geprüft QEMU: Word mit
Bitstream Charter (Normal, Bold) und Courier 10 Pitch (Type 1 aus Xorg,
nur im Scratchpad) – Text mit Ä, Fett, 12 und 24 Punkt; Notepad
unverändert. Danach ebenso geprüft (QEMU, Testdateien im Scratchpad): eine
in `WINDOWS\ATM.INI` `[Fonts]` eingetragene Schrift außerhalb der
Suchverzeichnisse (`C:\TYPE1`, PFM in `C:\TYPE1\PFM`) erscheint unter dem
Familiennamen aus der PFM („Test Charter“, fett kursiv) und wird
gezeichnet; Courier 10 Pitch als `.PFA` (Hex) gezeichnet.
OpenType mit CFF-Umrissen (04.12.2026): ebenfalls `gui/t1.c`, eigene
Umsetzung nach Adobe TN 5176 (CFF) und TN 5177 (Type 2). `add_ttf` nimmt
sfnt-Dateien mit Tabelle `CFF ` statt `glyf` an (Gesicht Art 2). Name,
Stil, `cmap`, `hmtx` und Metriken kommen wie bei TrueType aus ttf.c. Beim
Anfordern liest `cff_load` den Top DICT (CharStrings, Private,
CharstringType), die globalen und lokalen Unterprogramme (INDEX am Stück)
und die Zeichenbefehle der 224 Zeichen in ein eigenes Segment. Der
Type-2-Deuter kennt Stiele/Hintmask (übergangen), alle Strecken- und
Kurvenbefehle, flex/hflex/hflex1/flex1, callsubr/callgsubr mit Versatz
und die einfache Arithmetik. CID-Schriften (ROS) werden abgewiesen. Die
Familien erscheinen wie unter Windows 2000 als TrueType/OpenType.
Geprüft QEMU: Word mit Inter Regular/Bold (aus Debian, nur im Scratchpad)
in 10 und 24 Punkt, Umlaut, Fett; Charter und Notepad unverändert.
Mit den ATM-Schriften aus dem 386-Abbild des Nutzers (04.12.2026; nur im
Scratchpad: ATM 3.01, `ATM.INI` mit Aachen BT, Fraktur BT von Bitstream,
Symbol, ZapfDingbats und den Multiple-Master-Schriften von Acrobat):
(1) **Multiple Master**: OtherSubrs 14–18 mischen die Master mit dem
`/WeightVector` der Schrift (Standardinstanz wie ATM ohne eigene
Einstellung). (2) **Kodierung**: `/Encoding` zählte als eigene Kodierung,
sobald das Wort irgendwo stand (MM-Schriften haben es in einer
PostScript-Prozedur) – jetzt nur bei `/Encoding n array`. (3) **Grenze
64 KB weg**: Zeichenbefehle und Unterprogramme liegen in bis zu acht
Datensegmenten je Schrift (`dalloc`, Adresse als WORD = Segment << 13 |
Stelle / 8). Adobe Serif MM (95 KB) verlor vorher 108 Zeichen. (4)
**CID-OpenType**: FDSelect (Format 0/3) und FDArray, lokale
Unterprogramme je Font-DICT (bis drei), globale Unterprogramme in einem
eigenen Segment, Zeichenbefehle über denselben Verteiler. Geprüft QEMU,
Word 6: Aachen BT normal und fett (Name und Stil aus der PFM),
Fraktur BT, Ä über seac, Symbol (αβγδπθρσ), ZapfDingbats, Adobe Sans/Serif
MM, Inter, Unifont (CID, aus Debian); Notepad unverändert. Werkzeug: ein
Prüfprogramm auf dem Rechner übersetzt `t1.c` mit gcc (Ersatz für
Segmente und Dateiaufrufe) und zeigt die Kanten eines Zeichens als Bild
– `/tmp/claude-0/t1w/h`. Behoben (04.12.2026): Unifont lief in Word zu
breit – die Schrift meldet feste Breite, in `OS/2` aber die doppelte
(CJK-)Breite 64 als Mittel, ASCII-Zellen sind 32; Word setzt Text fester
Breite nach tmAveCharWidth. Bei fester Breite gilt jetzt die Breite der
Zelle „0“ (`rf_load`). Word: „Schriftart … nicht verfügbar“ ragte über den
Bildschirm – kein MessageBox, sondern Words eigener Dialog, bemessen mit
`DrawText(DT_CALCRECT | DT_WORDBREAK)`; DrawText (user.c) misst jetzt mit
der Schrift des DC, bricht an Leerzeichen um, kennt mehrere Zeilen,
Präfix „&“ (unterstrichen), DT_EXPANDTABS, DT_EXTERNALLEADING, senkrecht
nur bei DT_SINGLELINE. Geprüft QEMU, Word 6: Meldung in zwei Zeilen,
Unifont mit richtiger Breite neben Inter.
Rasterschriften wie Windows 3.1 (14.12.2026, Win16-Testreihe R_TXT,
`docs/WIN16-TEST.md` „Text und Schriften“): Größenwahl mit ganzzahliger
Vergrößerung (bis 8-fach hoch, 5-fach breit) über alle Schnitte der
Familie, Gewicht mit nachgebildetem Fett, kursiv (Höhe − 1) / 2 statt
je 4 Zeilen ein Punkt, Ersatzzeichen, TEXTMETRIC aus dem Kopf der
Datei, EnumFonts je Größe, Zeichenabstand, Blocksatz, Tabulatoren und
DrawText-Umbruch gemessen. Der Absatz darunter beschreibt den alten
Stand.
Kursiv nachbilden (04.12.2026): verlangt das LOGFONT kursiv und hat das
Gesicht keinen kursiven Schnitt, schert der Rasterer die Umrisse um etwa
12° (x += -y · 54/256; TrueType an den Punkten, Type 1/CFF an den
Kanten), Rasterschriften verschieben ihre Zeilen nach rechts (oben am
meisten, je 4 Zeilen ein Punkt, Zeichen entsprechend breiter). Die
verwirklichte Schrift trägt das als eigenes Merkmal (`ital`), tt_realize
bekommt es in Bit 1. Geprüft QEMU, Word 6: Courier 10 Pitch (Type 1),
Inter (CFF), Arsenal SC (TrueType), MS Sans Serif (Raster).

### TrueType-Hinting (04.12.2026)

Frage des Nutzers nach den Grenzen der Schriften („kann man das fixen?“);
die Patente auf den Bytecode-Interpreter sind um 2010 abgelaufen.
`gui/ttint.c`, eigene Umsetzung nach der TrueType-Spezifikation (Apple
TrueType Reference Manual, Microsoft OpenType „TrueType instructions“).
Verhalten wie der Rasterer von Windows 3.1: GETINFO meldet Version 3,
zwei Phantompunkte (Ursprung, Vorschub), schwarzweiß. Wo Spezifikation
und Windows auseinandergehen, nach dem, was FreeType für den Modus v35
dokumentiert (nur nachgelesen).
- **Einrichten** (`tt_hint` in ttf.c beim Anfordern einer TrueType-Schrift):
  eigenes Segment je verwirklichter Schrift mit Kopf (Grafikzustand,
  Ausführung, Aufrufstapel 32), FDEF/IDEF-Tabellen, Speicher, CVT (26.6),
  Stapel, Zwielichtzone (plus Abzug nach `prep`, vor jeder Glyphe
  zurückgeholt), Glyphenzone (x/y Original und aktuell als long, Merker
  berührt/auf der Kurve), `fpgm`, `prep`, Breiten aus `hdmx` für die
  Zeichen 32..255. CVT skalieren, `fpgm` und `prep` ausführen. Scheitert
  etwas oder passt es nicht in 64 KB, bleibt die Schrift ungehintet.
- **Glyphe** (`add_simple`): Punkte in Schrifteinheiten → 26.6, Befehle
  der Glyphe ausführen, Ursprung auf den gerundeten Phantompunkt pp1,
  Vorschub aus `hdmx` oder gehintetem pp2. Zusammengesetzte Glyphen:
  jede Komponente wird mit ihren eigenen Befehlen gehintet, der Versatz
  mit ROUND_XY_TO_GRID aufs Raster gelegt; danach laufen die Befehle der
  zusammengesetzten Glyphe selbst (s. „Nachtrag“ unten).
- **Befehle**: alle der Spezifikation außer Schräglage/Graustufen
  (SANGW, AA, SCANCTRL/SCANTYPE werden geschluckt): Vektoren (auch
  schräg, SDPVTL), Runden (alle Arten, SROUND/S45ROUND), MDAP/MIAP/MDRP/
  MIRP mit Cut-in, Mindestabstand, Single Width, Auto-Flip; IP, IUP,
  SHP/SHC/SHZ/SHPIX, ALIGNRP/ALIGNPTS, ISECT, DELTAP/DELTAC, Funktionen
  und LOOPCALL, IF/ELSE, Sprünge, Speicher, Arithmetik (MulDiv mit
  64-Bit-Zwischenwert aus 16-Bit-Teilen, DIV abgeschnitten).
- **Geprüft** gegen FreeType im Modus v35 (`/tmp/claude-0/tti`: `ttint.c`
  auf dem Rechner übersetzt, `ftpts` liefert FreeTypes gehintete Punkte):
  Arial von der Windows-3.1-CD, a–z, A–Z, 0–9 bei 9–24 Pixeln – alle
  Vorschübe gleich, alle Punkte innerhalb 3/64 Pixel (Rest: FreeType
  rechnet IUP/IP mit den ungerundeten Originalkoordinaten). Gefunden
  dabei: MD mit vertauschten Punkten (W/w völlig verzerrt), Funktionsende
  ohne ENDF. In QEMU mit Word 6: Arial, Times New Roman, Courier New von
  der CD mit und ohne Hinting nebeneinander – gleichmäßige Stämme;
  Notepad unverändert.
- **Nachtrag** (04.12.2026, Aufträge des Nutzers „mach sie alle fertig“,
  „die letzten Punkte auch noch lösen“). Verglichen mit FreeType 2.13.2 im
  Modus v35 (Quelltext nur gelesen; eine Übernahme s. unten):
  - *Befehle zusammengesetzter Glyphen* (WE_HAVE_INSTRUCTIONS, `ti_comp`):
    Original, „orus“ und Ausgangslage sind die schon gehinteten Punkte der
    Komponenten, Maßstab 1, Berührt-Merker leer (FreeType: „Hinting
    instructions of a composite glyph completely refer to the (already)
    hinted subglyphs“).
  - *Ursprung wie FreeType*: keine Komponente wird um ihren eigenen
    Ursprung verschoben; die Phantompunkte wandern mit (`ph[]` in ttf.c),
    USE_MY_METRICS übernimmt die der Komponente, die fertige Glyphe wird
    am Ende einmal um pp1 verschoben. Versatz je Ebene skaliert und mit
    ROUND_XY_TO_GRID gerundet (vorher als Summe über alle Ebenen); neu
    auch Versatz über Punktnummern (ARGS_ARE_XY_VALUES = 0). Damit
    stimmt Courier „Ö“ (Trema vorher ein Pixel daneben). Geschachtelte
    zusammengesetzte Glyphen: Datensatz nach jeder Komponente neu gelesen.
  - *Originale in Schrifteinheiten* („orus“, `ux`/`uy` in der Glyphenzone,
    21 statt 17 Byte je Punkt; Größe max(maxPoints, maxCompositePoints)):
    MDRP und MD skalieren den Abstand aus den Schrifteinheiten, IP rechnet
    das Verhältnis ganz in Schrifteinheiten (Originalbereich 0: Punkt
    bleibt), IUP vergleicht mit den Originalen und nimmt das Verhältnis
    aus den Schrifteinheiten; MIRP dagegen aus den skalierten Originalen.
  - *Rundung wie FreeType*: Maßstab als 16.16 (`FT_DivFix(ppem·64,
    upem)`), skaliert wird mit `FT_MulFix` (Punkte, CVT, WCVTF, SSW,
    Phantompunkte, Versätze); IUP über DivFix/MulFix; Projektionen mit
    der Rundung von `TT_DotFix14`, Zwielicht-MIAP/MIRP mit
    `TT_MulFix14`; ISECT nimmt bei fast parallelen Geraden (unter ~3°)
    die Mitte. Normieren von Vektoren übernommen aus FreeType
    (`FT_Vector_NormLen`, Lizenz FTL/GPLv2, hier unter der GPLv2; Herkunft
    in ttint.c vermerkt) – die exakte Länge wich in 12 % der Fälle ab.
    Lehre: eine um 1/64 andere Stelle wird über eine spätere Rundung ein
    ganzes Pixel (Times „ä“ bei 20 px: Trema 5,5 px neben Punkt 30 des
    „a“, der 1/64 daneben lag).
  - *INSTCTRL*: schaltet `prep` die Glyphenbefehle ab (Times New Roman
    kursiv bei 9 px), bleibt die Größe ganz ungehintet – auch kein
    gerundeter Ursprung, keine gerundeten Versätze.
  - *Geprüft* (`/tmp/claude-0/tti/h/tth3.c` lädt wie ttf.c, `cmpp3.py`
    vergleicht mit FreeTypes Punkten): 12 Schriften der Windows-3.1-CD
    (Arial, Times New Roman, Courier New je normal/fett/kursiv/fett
    kursiv), a–z, A–Z, 0–9 und 26 Umlaute/Akzentbuchstaben bei 6–48 px –
    17.000 Glyphenbilder, davon 3 mit Punkten 1/64 daneben (Times fett
    „x“ 18/20 px, Courier fett kursiv „t“ 48 px), alle übrigen
    bitgleich. Vorher: zusammengesetzte Glyphen 150–200 von 260 falsch,
    einfache bis 3/64 daneben; QEMU mit Word 6: Arial, Times New Roman,
    Courier New mit Umlauten und Akzenten sauber.
### Ausrichtung Type 1/CFF (04.12.2026)

Punkt 4 des mit dem Nutzer abgestimmten Plans: Type-1- und CFF-Schriften
senkrecht ans Pixelraster legen („leicht“ wie die Hinter der Zeit, nur
y). Eigene Umsetzung nach den Kapiteln über Hinweise in „Adobe Type 1
Font Format“ und TN 5177 (`gui/t1.c`, Abschnitt „Ausrichtung“):
- **Blue Zones** aus `/BlueValues`, `/OtherBlues`, `/BlueScale` (Type 1,
  Klartext im Private-Teil, nur Zahlen der obersten Ebene) bzw. DICT-
  Schlüssel 6, 7, 12 9 im Private DICT (CFF, Deltas, Realzahlen über
  `creal`; bei CID je Font-DICT). Erstes Paar der BlueValues
  und alle OtherBlues sind untere Zonen (flache Kante oben), die übrigen
  obere; BlueFuzz fest 1.
- **Stiele**: hstem (Type 1, relativ zu sby, im Akzent eines seac mit
  dessen Versatz) und hstem/hstemhm (CFF, Deltas). Breite auf ganze
  Pixel, mindestens 1; liegt die untere Kante in einer unteren Zone bzw.
  die obere in einer oberen, hängt der Stiel an deren gerundeter flacher
  Kante (Überhang unter BlueScale weg, sonst gerundet), sonst mittig aufs
  Raster. Geisterstiele (−20 oben, −21 unten) nur die Kante. Überlappt
  ein Stiel einen früheren, fällt er weg (so geht CFF-hintmask ohne
  Umschalten); Type-1-Hint-Austausch (OtherSubr 3) und der Akzent eines
  seac fangen neu an. Nachtrag (04.12.2026): CFF-hintmask schaltet die
  aktiven Stiele wirklich um (Nummer je Stiel, Maske je Umschaltung, die
  Abbildung wird neu gebaut; überlappen kann ein Stiel nur noch einen
  genommenen), CID-Schriften haben Blue Zones je Font-DICT (bis drei).
  Geprüft auf dem Rechner (Inter: Glyphen mit bis zu 7 Umschaltungen
  geschlossen) und in QEMU mit Word 6: Inter bei 10, 16, 24 Punkt mit
  B, R, S, s, 8 und Umlauten sauber.
- **Abbildung**: y jedes Punkts (auch Kontrollpunkte) stückweise linear
  zwischen den Kanten, darüber/darunter wie die nächste Kante; x bleibt.
  Weil sich die Abbildung mitten im Umriss ändern kann (Hint-Austausch),
  beginnt jede Kante am schon abgebildeten Punkt (`pcx`/`pcy`, Start
  `psx`/`psy`) – vorher blieb der Umriss offen (Charter „n“ bei 19 px:
  ganze Zeile gefüllt).
- **Geprüft** auf dem Rechner (t1.c mit gcc, Zeilen je Glyphe): Bitstream
  Charter (Type 1) und Inter (CFF) bei 9–24 px – x/n/o/u/s gleiche
  x-Höhe, „O“ ohne Überhang bei 11 und 14 px, „e“ oben geschlossen,
  Querstrich von „E“/„e“ bei Inter 11 px jetzt da, „z“ volle Oberkante;
  alle übrigen Type-1-Schriften (Aachen, Fraktur, Symbol, Dingbats, MM)
  ohne Fehler; QEMU mit Word 6: Courier 10 Pitch (Type 1) und
  Inter (CFF) normal und kursiv bei 16 Punkt sauber, keine offenen Umrisse.

Excel 5 läuft mit demselben Stand bis zum leeren Arbeitsblatt („Mappe1“,
Gitter, Blattregister, Arial 10, „Bereit“; QEMU) – Startbild-Salat,
Warnung in der Statuszeile und AX=45BFh sind weg (Handle-Kopie und
Systembitmaps).

### Stand: Datei-Manager (26.11.2026)

Wunsch des Nutzers: WINFILE.EXE aus Windows 3.1 in der GUI (Datei nur im
Scratchpad, nicht zerlegt; der MIT-Quelltext von github.com/microsoft/
winfile – NT-Stand – diente nur als Nachschlagewerk für die Meldewege).
Läuft in QEMU: Laufwerksleiste (A:, C:, D: als CD über MSCDEX 150Bh),
Baum und Dateiliste mit Symbolen, Bezeichnung „[AT-DOS]“, freier und
gesamter Platz, Klick in Baum/Liste, CD-Abbild, Verzeichnis erstellen,
Kopieren (F8, Inhalt und Datum gleich), Umbenennen, Löschen mit
Rückfrage, „Alle Dateiangaben“; Baum und Liste aktualisieren sich sofort.

- LISTBOX neu (dlg.c): Owner-Draw (`LBS_OWNERDRAWFIXED/VARIABLE`,
  WM_MEASUREITEM/WM_DRAWITEM, ohne `LBS_HASSTRINGS` ist lParam von
  LB_ADDSTRING ein Datenwert, Sortieren über WM_COMPAREITEM), Mehrfach-
  auswahl (`LBS_EXTENDEDSEL`/`MULTIPLESEL`: Umschalt/Strg, LB_SETSEL,
  GETSEL, GETSELCOUNT, GETSELITEMS, SELITEMRANGE, Caret), mehrere Spalten
  (`LBS_MULTICOLUMN`, LB_SETCOLUMNWIDTH, waagerecht blättern), Zeilenhöhe
  (LB_SET/GETITEMHEIGHT), LB_GETITEMRECT; Meldungen (LBN_*) wie Windows
  per SendMessage, dazu LBN_SETFOCUS/KILLFOCUS – daran erkennt WINFILE
  den aktiven Bereich (sonst kopierte F8 das Verzeichnis statt der Datei).
- Dialoge: Buchstabe ohne Alt löst das Kürzel aus, wenn das Element mit
  dem Fokus keine Zeichen will (wie IsDialogMessage).
- INT 21h: Suchzustand im DTA (4Fh liest CX nicht, Suchen dürfen sich
  verschachteln; löscht das Programm den letzten Treffer, geht 4Fh einen
  Eintrag zurück – `del_gen` in krnl.c, 25.12.2026, sonst blieb jede
  zweite Datei liegen), 11h mit erweitertem FCB (Bezeichnung), 36h mit echter
  Gesamtgröße, 39h/3Ah, 56h, 57h (Datum über Handle: Pfad je Handle,
  Setzen wird beim Schließen nachgetragen – auch `_lclose`), 6Ch;
  INT 25h/26h melden „nicht bereit“ und lassen wie DOS die Flags auf dem
  Stapel (gcrt.asm); INT 2Fh 1500h/150Bh (CD-Laufwerke).
- `FileCDR`: der Kernel ruft nach jeder Änderung (MD, RD, Anlegen,
  Löschen, Umbenennen, Attribute) die angemeldete Funktion – Pascal
  (WORD ax, LPSTR Pfad) mit dem AX des DOS-Aufrufs (3900h, 3A00h, 3C00h,
  4100h, 4301h); ermittelt durch Probieren (die NT-Nummern FSC_* und
  die bloße DOS-Nummer lösten nichts aus, 3900h schon).
- Weiter: CreateDIBitmap, LongPtrAdd, GlobalDOSAlloc (ein Segment, kein
  Real Mode), SetHandleCount, `__ROMBIOS` (Ersatzsegment), SHELL.Find-
  EnvironmentString, WNet-Stummel (499, 523–532).
- GUITRACE=2 schreibt jetzt auch jeden INT-21h-Aufruf (`D ax`, Pfad,
  Treffer der Suche) und gepostete/eigene Nachrichten (`PM`, `SM`).

Nachgezogen (26.11.2026, in QEMU geprüft):
- Leeres Laufwerk: WINFILE schaltet mit SetErrorMode(1) die Systemfenster
  ab und prüft das Laufwerk über INT 21h 47h. 47h fragt jetzt wie MS-DOS
  das Medium (DosQFSInfo, FSI_NOMEDIA -> Fehler 15h) – WINFILE meldet
  „In Laufwerk A ist kein Datenträger eingelegt“ mit Wiederholen/
  Abbrechen. 4Eh/36h melden ebenfalls 15h, 59h liefert den letzten
  Fehler. Programme ohne SetErrorMode(1) bekommen wie unter Windows ein
  Systemfenster „Laufwerk X: ist nicht bereit“ (Wiederholen ruft neu).
- CD-Größe: DosQFSInfo meldet für CDs die Größe aus dem PVD
  (`dem_cd_size`, wie die DOS-Box) – vorher FFFFFFFFh vom Treiber, 36h
  zeigte 2 GB. 36h rechnet bei CDs in 2-KB-Clustern.
- LISTBOX: LB_SETHORIZONTALEXTENT/LB_GETHORIZONTALEXTENT mit waagerechter
  Leiste nach Bedarf (Schritt 8 Punkte), Einträge um den Versatz nach
  links (rcItem.left negativ wie Windows) – „Alle Dateiangaben“ lässt
  sich blättern. Das Jahr erscheint dort als „<6“: der bekannte Jahr-
  2000-Fehler des Datei-Managers von Windows 3.1 (Jahr - 1900 zweistellig).

- 86Box (P3B-F, vom Nutzer gemeldet): #GP in `fstrlen` beim Start –
  LB_SELECTSTRING/LB_FINDSTRING nahmen `fstrlen(lp)`, bevor sie prüften,
  ob die Liste Texte hat; bei Owner-Draw ohne LBS_HASSTRINGS ist lp ein
  Datenwert. QEMU prüft Segmentgrenzen nicht und las darüber hinweg.
  Jetzt erst die Prüfung; in 86Box P3B-F geprüft (WINFILE startet mit
  installiertem Windows 3.1 in C:\WINDOWS).

Offen: Ziehen mit der Maus, Formatieren/Diskette kopieren (INT 25h/26h),
Programme starten aus dem Datei-Manager (beim Nutzer, wenn es soweit
ist), 86Box.

### Stand: Excel 5 / Word 6 (03.12.2026, begonnen)

Disketten des Nutzers (Excel 5.0a und Word 6.0a deutsch, nur im
Scratchpad, nie ins Repository). Ohne SETUP entpackt: die Dateien sind
KWAJ (MSZIP), ein kleines Python-Werkzeug liest die INF und legt die
Dateien nach APP/ und SYSTEM/ (Testabbild: `C:\EXCEL`, `C:\WINDOWS\SYSTEM`).

Gebaut (in QEMU mit Excel geprüft; Shell, HELLOW, DOS-Box unverändert,
auch mit 4 MB):

- **DLLs laden sich selbst nach** (w16ldr.c `dep_scan`): vorher löste der
  Lader Importe nur gegen eingebaute oder schon geladene Module auf -
  Excel meldete 1.755 fehlende Importe. Jetzt wie Windows: vor dem Modul
  alle importierten Module, die nicht eingebaut sind, über LoadLibrary
  (eigene Importe zuerst, LibEntry), gesucht auch im Verzeichnis des
  ladenden Moduls (`ld_dir`); je Modul gemerkt (`dep[]`), w16_free gibt
  sie frei (`lib_release`). Modultabelle 32 statt 8 Plätze in eigenem
  Segment (DGROUP voll), Klassentabelle 96 statt 24 (ebenso).
- **Importe über Namen** (VBA exportiert so) - waren nie aufgelöst.
  Dabei: `lpos` zählt jetzt jedes Lesen mit (w16_ord_byname springt
  mitten im Laden zurück; vorher an die letzte Suchstelle - der Lader las
  die Relokationen endlos).
- **Prologe exportierter DLL-Funktionen** wie der Lader von Windows:
  `push ds; pop ax; nop` bzw. `mov ax,ds; nop` wird bei Einträgen mit
  gemeinsamen Daten zu `mov ax,DGROUP` (`fix_prologs`, Vorlage Wine
  `NE_FixupSegmentPrologs`). Vorher lief XLINTL mit dem DS von Excel.
- **Prozedur nach Selektor**: eingebaute Steuerelemente, deren Prozedur
  ein Programm ersetzt (SetWindowLong GWL_WNDPROC), und Klassen mit
  unserer Prozedur (GetClassInfo) - `call_proc` ruft direkt, wenn der
  Selektor ein Codesegment der GUI ist (`gui_code`), sonst über call16.
- **Ressourcen-DLLs ohne Segmente** (XLEN50.OLB) werden angenommen.
- **Kernel: LDT 2048 Einträge ab 15 MB** (seit 05.12.2026 wächst sie
  stattdessen je Prozess nach Bedarf, s. „LDT wächst nach Bedarf“; vorher 512; die GUI ist ein
  Task für alle Win16-Programme - Excel hat mit seinen DLLs 462
  Segmente). Taskbereich dann 6 statt 3 Seiten. Gemeinsame DLL-Einträge
  (`ne_sh`) bleiben unter 512. codeswap.c: Schleifengrenze lief in 16 Bit
  über (bei 2048 wäre sie 0 gewesen). build.sh füllt IDATA auf, wenn das
  Stapelfenster sonst nicht hinter DGROUP passt.
- Neue Funktionen (48 + 43): WIN87EM (`__fpMath` in gcrt.asm, Info/Save/
  Restore; Vorlage Wine win87em.c), KERNEL Catch/Throw (gcrt.asm),
  IsBad*Ptr, hmemcpy, _hread/_hwrite, GetCurrentPDB, LoadModule, IsTask,
  DirectedYield, GetCodeHandle u. a.; USER Get/Set/RemoveProp,
  SetWindowsHookEx (angenommen, nicht gerufen), GetClassInfo,
  GetQueueStatus, WaitMessage, FindWindow, SetParent, DeferWindowPos,
  Get/SetKeyboardState, GetUpdateRgn u. a.; KEYBOARD ToAscii; GDI
  Paletten (merken nur), StretchDIBits, SetDIBits, GetClipBox,
  ...Ex-Fassungen, Regionen als Hülle, Metadateien als Speicherblock,
  StartDoc meldet Fehler (kein Drucker). GetDIBits, timeSetEvent, Arc
  fehlten damals noch (inzwischen alle drei da).

Stand danach: Excel startet, lädt alle DLLs ohne fehlenden Import, legt
seine Fenster an und zeigte den eigenen Dialog „Eine der Objektbibliotheken
(C:\EXCEL\XLEN50.OLB) fehlt oder ist …“.

#### Registrierungsdatenbank (03.12.2026)

Die Spur zeigte: TYPELIB sucht `TypeLib\{00020813-…}`, findet nichts
(8002801Dh, nicht registriert), lädt dann XLEN50.OLB selbst und
registriert die Typbibliothek. Gebaut (in QEMU geprüft):

- `gui/reg.c`: SHELL Ordinal 1–7 (RegOpenKey, RegCreateKey, RegCloseKey,
  RegDeleteKey, RegSetValue, RegQueryValue, RegEnumKey) wie Windows 3.1 –
  nur HKEY_CLASSES_ROOT, je Schlüssel höchstens eine Zeichenkette.
  Knoten (10 Byte, bis 6.000) und Zeichenketten (bis 65.000 Byte, wird bei
  Bedarf zusammengeschoben) in je einem Segment, Handles = Knoten + 2
  (0/1 = Wurzel), Namen ohne Groß/klein, RegEnumKey in der Reihenfolge des
  Anlegens. Fehlercodes wie SHELL.H (2 BADKEY, 259 NO_MORE_ITEMS).
- Ablage `%WINDIR%\ATREG.REG`: Text (seit dem Umbau unten REGEDIT4; zuerst
  REGEDIT 3.1 `HKEY_CLASSES_ROOT\pfad = wert`), lesbar und mit EDIT zu ändern.
  Geschrieben 2 s nach einer Änderung (Hauptschleife, `reg_idle`) und am
  Ende der GUI. Fehlt sie, übernimmt die GUI eine REG.DAT von Windows 3.1
  (Kopf „SHCC3.10“, Tabelle aus Verzeichnis-/Schlüssel-/Werteinträgen,
  `.classes` auf oberster Ebene = Wurzel; Format nach der Beschreibung in
  Wine misc/registry.c, eigener Code) – die REG.DAT selbst bleibt
  unberührt.
- `GUI /REG Datei.REG` trägt eine .REG-Datei ein (wie `REGEDIT /S`) und
  endet ohne Grafik – so kommen OLE2.REG und EXCEL5.REG hinein, wie es
  SETUP täte. Trenner wie REGEDIT: erstes „ = “, sonst erstes „=“; Zeilen,
  die nicht mit HKEY_CLASSES_ROOT beginnen, sind Kommentar.
- KERNEL `AccessResource` (Datei des Moduls an der Stelle der Ressource
  geöffnet, Lesen mit _lread) und Ressourcengrößen 32 Bit: die
  Typbibliothek ist eine Ressource `TYPELIB` mit 190 KB, LoadResource
  lehnte damals über 64 KB ab (seit 14.12.2026 großer Block, unten
  „LoadResource über 64 KB“). `mod_of_inst` erkennt jetzt das hInstance einer DLL
  ohne Datensegment (seg_sel) – vorher suchte FindResource auf der .OLB im
  Modul von Excel.

**Datenaufbau wie Win95/NT** (Wunsch des Nutzers, 03.12.2026: „schon auf
mehrere Werte je Schlüssel umstellen, nach außen weiter nur Windows 3.1“):
innen gibt es jetzt eine unsichtbare Wurzel (Knoten 0), darunter die
Hauptschlüssel (heute nur `HKEY_CLASSES_ROOT`), je Schlüssel eine Liste
benannter, typisierter Werte (`struct rv`: Name, Typ REG_SZ/EXPAND_SZ/
BINARY/DWORD/…, Daten; eigenes Segment, bis 6.000 Werte; der unbenannte
Wert ist der von Windows 3.1). Nach außen unverändert die sieben Aufrufe
von SHELL: RegSetValue schreibt den unbenannten REG_SZ, RegQueryValue
liest ihn (andere Typen ergeben „“), Hauptschlüssel lassen sich nicht
löschen. Ablage `ATREG.REG` jetzt im Format **REGEDIT4** (`[Schlüssel]`,
`@="…"`, `"Name"=…`, `dword:`, `hex:`/`hex(n):` mit `\`-Fortsetzung,
`[-Schlüssel]` und `"Name"=-` löschen); gelesen werden beide Formate, auch
gemischt in einer Datei (`GUI /REG`). Geprüft in QEMU: OLE2.REG +
EXCEL5.REG + Excel-Start (857 Schlüssel, Typbibliothek wie vorher), eine
REGEDIT4-Datei mit DWORD/Binär/REG_MULTI_SZ, Löschen von Wert und
Schlüssel, `[-HKEY_CLASSES_ROOT]` abgewiesen, zweites Einlesen der
geschriebenen Datei gleich, Shell startet.

**Plan für 7.0 (Win32, noch kein Code):** die volle Registrierung von
Win32 – weitere Hauptschlüssel (`HKEY_LOCAL_MACHINE`, `HKEY_CURRENT_USER`,
`HKEY_USERS`; `HKEY_CLASSES_ROOT` dann als Sicht auf
`HKLM\Software\Classes`), die Ex-Aufrufe (RegOpenKeyEx, RegQueryValueEx,
RegSetValueEx, RegEnumValue, RegQueryInfoKey, RegNotifyChangeKeyValue)
und Zugriffsrechte – baut auf diesem Datenaufbau auf. Sie gehört dann
nicht mehr in GUI.EXE, sondern in einen eigenen Dienst (Prozess wie die
GUI, Zugriff über Warteschlange/IPC), damit Win32-, Win16- und FX-
Programme dieselbe Datenbank sehen; `HKEY_CURRENT_USER` je Benutzer
(Datei im Benutzerverzeichnis, geladen bei der Anmeldung über LOGON),
`HKLM` im Systemverzeichnis. Das Win16-SHELL ruft dann diesen Dienst.

Stand: Excel registriert die Typbibliothek (ATREG.REG danach 858 Zeilen)
und meldet „Beim Initialisieren der VBA-Bibliotheken ist ein Fehler
aufgetreten“. Offen: diese Meldung, Lage der Dialoge (rechts
abgeschnitten), Systembitmaps 7FF7/7FE2. Word braucht dazu die Module
SYSTEM und TOOLHELP (Ordinalzahlen aus Wine `dlls/kernel/system.spec`/
`toolhelp.spec`, wine-20020228). REG.DAT schreiben (für ein echtes
Windows daneben) gibt es nicht.

### Ausnahmen je Programm (30.12.2026, 6.9, Wunsch des Nutzers)

Windows 3.1 merkt sich Ausnahmen für einzelne Programme in der `WIN.INI`:
Abschnitt `[Compatibility]`, Modulname (nicht Dateiname) = Bitmaske. Hier
ebenso; `GetAppCompatFlags` liefert den Wert. Das eigene Bit:

| Bit | Wirkung |
|---|---|
| `0x01000000` | `GetWinFlags` meldet zusätzlich `WF_WINNT` (4000h) |

    [Compatibility]
    MSVC=0x01000000

Fehlt der Eintrag für `MSVC` (Visual C++), gilt er trotzdem: vorhandene
Installationen laufen nach einer Aktualisierung weiter. `MSVC=0` schaltet ihn
ab. Vorgaben stehen in `gui/ini.c` (`v_comp`), gelesen wird in `app_compat`
(`gui/k16x.c`), einmal je Programm. Neue Ausnahmen kommen dorthin und in
diese Tabelle, nie als Namensvergleich in den Code.

### Regeln für die Win16-Schicht (damit Win32 später thunken kann)

- Kern von USER/GDI getrennt von der Win16-API-Schicht (dünne Schicht
  davor, eine Win32-Schicht kommt später daneben).
- Handles sind Indizes in Tabellen (16 Bit), keine Zeiger – später 1:1
  als 32-Bit-Handles.
- Internes MSG mit 32-Bit wParam/lParam, Win16 kürzt beim Weitergeben.
- Fensterprozeduren mit Typkennung (16/32 Bit), wie Wine `winproc.c`.
- Strukturen mit festen Feldbreiten (WORD/DWORD), nie `int`.
- Eigene Treiberschnittstelle (DDI) für Grafik, unabhängig von GDI16,
  auch für ein späteres GDI32 – umgesetzt als Grafik-DDI 1.0
  (17.12.2026, `docs/DDI.md`).
- Texte intern in der Codepage, W-Aufrufe später per Umwandlung.

## Reihenfolge

1. Kernel: NE-Lader, DLLs, IPC (5.x und 6.0).
2. GDI-Kern mit VGA 640×480×16, Schriften, Maus, Clipping.
3. USER: Fenster, Nachrichten, Fokus, Steuerelemente (Knopf, Eingabe-
   feld, Liste, Bildlaufleiste, Menü, Dialog), Ressourcen.
4. Shell: Programme (Gruppen), Dateien (Baum + Liste), Fensterliste,
   Desktop.
5. Weitere Grafiktreiber (s. u.).

### Zielprogramme (aus der eigenen Windows-Kopie des Nutzers, nie ins Repository)

1. **Notepad** – NE-Lader, KERNEL, USER (Fenster, Menü, Tastenkürzel,
   EDIT, MessageBox), COMMDLG; GDI nur Text in fester Schrift.
2. **Write** – Schriften (Raster, dann TrueType), Absatzformate,
   Bildlaufleisten, Drucken (erster Druckertreiber), OLE 1 (OLECLI).
3. **Office 4.3** (Word 6, Excel 5, PowerPoint 4) zuletzt: OLE 2 (die
   OLE2-DLLs bringt Office mit), DDE, TrueType, Druckertreiber, VBA/OLE-
   Automation, COMMDLG, SHELL, TOOLHELP, WinHelp.

## Grafiktreiber

| Karte | Maschine (86Box) | Treiber | Version |
|---|---|---|---|
| VGA | alle | 640×480×16, Grundtreiber | 5.x + 6.0 |
| ET4000/W32i (W32p PCI) | SCAT, 386SX (486) | gebankt bis 800×600×256 (evtl. 1024×768), Bank über 3CDh/3CBh, Blitter, Hardware-Zeiger | 5.x + 6.0 |
| Cirrus GD5434 ISA | 386DX | gebankt (GR9), BitBLT über den Speicher, Hardware-Zeiger | 5.x + 6.0 |
| S3 Trio3D (Trio3D/2X AGP) | ab PCI, P3B-F | linearer Bildspeicher, 2D-Engine, Hardware-Zeiger | 6.0 |

Auf 5.x gibt es heute kein VESA: Bankumschaltung geht direkt über die
Chip-Register, der Moduswechsel braucht einen Ausflug in den Real Mode
(Weg der Kompatibilitätsbox, `rbox.c`/`start.asm`: CMOS-Shutdown 0Ah
beim 286, PE löschen beim 386) – nur beim Start und Sitzungswechsel.

## Look

Eigener Entwurf im gemeinsamen CUA-Look von PM 1.x und Windows 3.x:
Größenrahmen mit Eckmarken, Titelleiste blau (aktiv) / weiß (inaktiv)
mit zentriertem Titel, Systemmenü-Knopf links, Minimieren/Maximieren als
Pfeilknöpfe rechts, Menüleiste mit unterstrichenen Buchstaben, MDI-
Gruppenfenster, Fensterliste auf Strg+Esc, minimierte Programme als
Symbole. Bedienung wie damals (CUA). **Eigen** sind alle Symbole,
Bitmaps, die Systemschrift und die Namen („Programme“, „Dateien“,
„Fensterliste“) – nichts von Microsoft oder IBM übernommen.

![Programme und Dateien](gui/entwurf-cua.png)
![Fensterliste](gui/entwurf-fensterliste.png)

### Austauschbarer Stil und Shell (Wunsch des Nutzers, 25.11.2026)

Der Look hängt nicht an der Bauweise: Schnittstelle bleibt Win16 mit
eigenem GDI/USER und eigenen Treibern. Wie Rahmen, Titelleiste und
Bedienelemente aussehen, entscheidet nur der Code, der sie zeichnet –
Win95 hat es selbst so gemacht (3.1-Programme bekamen dort den 3D-
Rahmen). Deshalb:

- **Stil als eigenes Modul** (wie ein Theme): zeichnet Nicht-Client-
  Bereich (Rahmen, Titel, Knöpfe) und Steuerelemente; USER ruft es über
  eine feste Schnittstelle. Gewählt per INI, z. B. `STYLE=CUA|MINI|95`.
  - **CUA** wie oben (Vorgabe, wie PM 1.x/Windows 3.x).
  - **MINI** schlicht nach dem Vorbild von fvwm2 (Wunsch des Nutzers,
    25.11.2026: „twm ist echt gruselig, fvwm2 hat mir damals gut
    gefallen“): Rahmen mit 3D-Kante und Griffen an den Ecken, Titelleiste
    mit Knöpfen links und rechts, Menüs per Klick auf den Desktop (links
    Programme, rechts Fensterliste/Optionen), virtueller Desktop mit
    Seiten-Übersicht (Pager), Knopfleiste (wie FvwmButtons) statt
    Taskleiste, kein Desktop mit Dateien – wenig Speicher, für den 386
    mit 4 MB. Bedienkonzept nachgebaut, Bilder und Symbole eigen.
  - **95**: eigener Nachbau des Bedienkonzepts von Windows 95 – 3D-
    Rahmen, drei Knöpfe rechts, passt zeitlich zu AT-DOS 7.0 (1995).
- **Shell als eigenes, austauschbares Programm**: Programm-Manager-Art
  (Gruppen, Fensterliste auf Strg+Esc) oder Taskleiste mit Startknopf
  und Explorer-artigem Dateimanager. Die Taskleiste braucht
  Benachrichtigungen über Fenster (anlegen, aktivieren, schließen –
  wie Shell-Hooks) und Steuerelemente, die CUA nicht hat (Baumansicht,
  Liste mit Spalten, Registerkarten).
- **Eigen bleibt alles Sichtbare**: Symbole, Bitmaps, Schriften, Klänge
  und Namen – kein Code und keine Grafik von Microsoft, keine Namen wie
  „Start“ oder „Arbeitsplatz“, kein Logo.
- **Microwindows/Nano-X** (lief auf ELKS, 16-Bit-Linux, Win32-ähnliche
  API) als mögliche Vorlage für den schlichten Stil und GDI-Teile –
  Lizenz vor jeder Übernahme prüfen (in Erinnerung MPL/GPL, nicht
  nachgesehen). Win16-Programme laufen damit nicht von selbst, die
  Win16-Schicht bleibt nötig.

### Desktop und Eigene Dateien

- Gibt es `C:\Desktop`, zeigt die GUI dessen Inhalt (Ordner, Dateien,
  Verknüpfungen) als Symbole; Ziehen aus dem Dateimanager legt dort ab.
  Fehlt der Ordner, bleibt der Desktop wie bei 3.x ohne Dateien.
- `C:\Eigene Dateien`: Startordner der Datei-Dialoge.
- Lange Namen: eigene GUI-Programme bekommen den LFN-Merker; Win16-
  Programme sehen wie alle Programme ohne Merker die 8.3-Namen
  (`DESKTOP`, `EIGENE~1`), außer in den Dateidialogen (seit 6.8,
  „Lange Dateinamen in den Dateidialogen“ unten). Langer Name beim Speichern über eine
  Zwischendatei bleibt seit 10.12.2026 erhalten (Tunneling im Kernel,
  [DATEISYSTEME.md](DATEISYSTEME.md)).
- Orte über Variablen, siehe [SYSTEM-DATEN.md](SYSTEM-DATEN.md).

![Desktop mit Dateien](gui/entwurf-desktop.png)

## Wine als Vorlage

- Heutiges Wine: die 16-Bit-Teile sind nur Thunks auf USER32/GDI32
  (32 Bit flach) – für 16 Bit nicht nutzbar.
- Frühes Wine (1993–96) war ein Win16-Emulator: `windows/` ~18.700
  Zeilen, `controls/` ~11.200, `objects/` (GDI) ~10.800 (wine-960616).
  `if1632/*.spec` = Exporttabellen (USER 514, GDI 374, KERNEL 278,
  dazu COMMDLG, SHELL, TOOLHELP, OLE) – wertvoll für den NE-Lader.
  GDI hängt an X11 (~290 Aufrufe) und wird eigener Code; Steuerelemente
  und Fenster-/Nachrichten-/Dialoglogik lassen sich gut übernehmen.
  Alles muss für Watcom 16 Bit umgebaut werden.
- **Lizenz**: bis 24.04.2000 eigene Wine-Lizenz mit Freistellungsklausel
  (vermutlich GPL-unverträglich), 24.04.2000–10.03.2002 X11 (verträglich),
  danach LGPL. Stände von 1996 nur lesen; übernommen wird aus
  wine-20000430 … wine-20020228, Herkunft je Datei vermerken.

## Weitere Nachschlagewerke (vom Nutzer gefunden, 25.11.2026)

- **osFree Janus** (github.com/osfree-project/WIN16, LGPL-2.1-or-later):
  Nachbau von Windows 3.0 aus TWIN, Wine, ReactOS und HX-DOS; eigener
  KRNL286/386 direkt unter DOS, GDI fehlt noch – Aufbau passt nicht zu
  unserem, KERNEL/USER/GDI werden nicht übernommen. Brauchbar: die
  Begleitprogramme als Win16-Quelltext für Open Watcom (Notepad, eigenes
  Repository osfree-project/notepad; PROGMAN, Clock, Reversi, Taskman,
  Calc, WinFile, Write, Solitaire …; fertig laut ihrer Liste nur Clock,
  Reversi, Taskman), das .GRP-Format in `applications/progman/grpfile.c`,
  Schriften aus Wine (`resources/fonts`). Entscheidung (25.11.2026):
  unverändert als Prüfstand für unsere Schicht, nur im Scratchpad gebaut;
  Shell und Dateimanager schreiben wir selbst; ob einzelne Programme
  mitgeliefert werden, später. Erster Versuch: osFree-Notepad baut mit
  `wcc -bt=windows -ms -zW` + `wlink system windows`, scheitert bei uns an
  10 fehlenden Importen (SetErrorMode, LoadLibrary/FreeLibrary, lstrcpyn,
  GetKBCodePage, StartDoc/EndDoc, Ordinalzahl 471).
- **Program Manager II** (github.com/Vortesys/Program-Manager-II, MIT):
  Programmverwalter für Win32 (Vista+), Gruppen in der Registry – nur
  zum Nachlesen für MDI-Gruppenfenster, Symbole anordnen, Dialoge.

## Später: Win32

1. Optional ein eigenes „Win32s“ über Win16 nativ (nur 6.x, nicht 5.x):
   PE-Lader, 32-Bit-Codesegmente in der LDT, Thunks nach USER/GDI.
   Abgestimmt (Entscheidung des Nutzers, 24.12.2026): kommt in 6.8 als
   `WIN32S.DLL` neben `WIN16.DLL`, dazu so viel wie möglich vom Umfang von Windows 95;
   Prüfstein Office 95 (`docs/FAHRPLAN.md` „6.8“).
2. AT-DOS 7.0 mit 32-Bit-Kernel: Win32 mit eigenem KERNEL32, USER32 und
   GDI32, große DLLs aus Wine 12 auf stärkeren Rechnern (Entscheidung des
   Nutzers, 24.12.2026, vorher: USER32/GDI32 aus Wine; `docs/KERNEL-7X.md`
   „Schichten“), Win16 darüber wie WOW. ReactOS nur als Vorbild für die
   NT-Struktur.

## Nebenbei gewünscht

Werkzeug im Stil von sysedit/regedit für die DOS-Kompatibilität:
zuerst im Textmodus (wie FM/MSD), Oberfläche über `DOSBOX.INI`
(`[*]`, `[NAME.EXT]`, Erklärung und Wertebereich je Schlüssel) und die
Startdateien; keine Registry. Später als Win16-Programm. Noch nicht
zugesagt.

## Offene Entwurfsfragen (Durchsicht 15.11.2026)

Vor Stufe 0 klären, noch nicht entschieden:

1. **Gemeinsamer Adressraum** – entschieden (25.11.2026), siehe „Stand:
   GUI-Prozess“: ein Prozess, eine LDT, kooperativ. Ursprüngliche Frage:
   Win16 setzt eine LDT für alle Programme
   voraus (GMEM_SHARE, DDE, Zwischenablage, OLE, Datensegmente von
   USER/GDI; Office 4.3 baut darauf). AT-DOS gibt jedem Task eine eigene
   LDT. Bewährter Weg wie WOW (NT) und WIN-OS/2: alle Win16-Programme im
   GUI-Prozess als Tasks mit **einer gemeinsamen LDT**, untereinander
   kooperativ unter einer Sperre (Win16Mutex) – auch für die USER-Logik
   (Nachrichtenschlangen, Fensterliste), nicht nur fürs Zeichnen –,
   gegenüber CMD und Boxen präemptiv. Braucht im Kernel „Tasks mit
   gemeinsamer LDT“ (im Kern Threads) früher als geplant.
2. **5.x hat die große LDT nicht** (512 Einträge nur auf `main`); ein
   Win16-Programm braucht schnell Hunderte Selektoren. Win16 auf 5.x
   heißt: erst die große LDT zurückportieren (eigener Schritt in
   Stufe 0). Auf 6.0 bekommen Rechner unter 3,5 MB nur 64 Einträge
   (`nldt`) – für Win16-Tasks wieder mehr.
3. **Ring 2 für Grafiktreiber** (IOPL-Segment wie OS/2 1.x): Stapel für
   Ring 2 in jedem TSS, IOPL 2 je Task, Code-Selektoren mit DPL 2. Auf
   6.0 verdrängt `irq0` nur Ring 3 – die Prüfung muss „Ring 2 oder 3“
   werden, sonst läuft Treibercode wie Kernelcode ununterbrochen.
4. **Wine als Vorlage**: die Stände mit passender Lizenz (2000–2002)
   sind überwiegend Win32 mit 16-Bit-Thunks. Übernehmbar vor allem die
   Logik von Steuerelementen und Dialogen (umgebaut auf Watcom 16 Bit)
   und die `.spec`-Exporttabellen; sonst mit eigenem Code rechnen.
5. **Platz im Kernel**: NE-Lader in KTEXT4 (erledigt, Stufe 1), Tabellen nicht in DGROUP; die GDT-Plätze für Kernelsegmente
   (NKSEG 20) sind fast vergeben – mit Punkt 1 gehören die Segmente der
   DLLs in die gemeinsame LDT.
6. **Sperren**: auch ohne `klock` (BIGLOCK.md, 6.3) bleibt der Win16Mutex
   nötig – er sitzt im GUI-Prozess, nicht im Kernel.
7. Strg+Esc für die Fensterliste ist im Kernel frei (Alt+Esc und
   Strg+Umschalt+Esc belegt).

## Fehler aus dem Test von 6.5 (01.12.2026)

- Solitär (SOL.EXE) startet: Zeitgeber-Rückrufe (TimerProc über
  DispatchMessage) bekamen 4 statt 5 Worte – die Zeit ist ein DWORD;
  danach sprang die GUI ins Leere (#GP in gcrt.asm beim RETF). Neu in GDI:
  GetDCOrg (79), LineDDA (100), PtVisible (103). In QEMU geprüft.
- Klappfelder: MoveWindow mit voller Höhe gilt wie bei Windows als Höhe der
  Klappliste, das Fenster bleibt so hoch wie das Feld (in „Dateien“ klappte
  die Liste 160 Punkte zu tief auf).
- send_msg: wer auf eine Antwort wartet, bearbeitet derweil an ihn gesendete
  Nachrichten (wie Windows – sonst hängen zwei Tasks, die sich gegenseitig
  senden); an beendete Tasks wird nichts mehr gesendet (ExitWindows hing beim
  Abbau ihrer Fenster).
- PROGMAN beenden neben „Programme“ (#SS in GUI.EXE): vier Ursachen –
  (1) eine gesendete Nachricht galt bis zum Ende ihrer Prozedur als
  „steht an“; wartete die Prozedur (Vertreter eines FX-Programms), nahm der
  Vertreter dieselbe WM_QUERYENDSESSION wieder und wieder (102-fach
  geschachtelt) – jetzt Zustand 3 „in Arbeit“; (2) atgui.c warf Antworten
  weg, die für einen äußeren Rahmen kamen, während ein innerer Rückruf
  wartete (WM_PAINT, darin WM_ENDSESSION, darin WM_ERASEBKGND) – jetzt
  `done` im Rahmen; (3) ExitWindows beendete die anderen Tasks in seinem
  eigenen Task, das setzte cur_task um, der Aufrufer lief weiter – jetzt
  nur markieren, die Hauptschleife räumt auf; (4) GetMessage gibt nach 16
  Nachrichten ohne Abgabe einmal ab (sonst kam die Hauptschleife mit dem
  Server nie dran). Gefunden mit Protokollzeilen in gsrv.c und einer
  Kundenspur in atgui.c (CLI.LOG). In QEMU geprüft (PROGMAN starten und
  beenden neben der Shell, GUI endet sauber; Solitär; Write mit
  Öffnen-Dialog). Write im Öffnen-Dialog beim Nutzer vermutlich derselbe
  Fehler (2) – nicht nachgestellt.
- Solitär: Zahlen und Zeichen auf Karo und Herz waren schwarz (in allen
  Farbtiefen; Bildkarten richtig). SOL.EXE hat diese Karten als 1-Bit-DIB
  mit Farbtabelle Rot/Weiß, Kreuz und Pik mit Schwarz/Weiß. LoadBitmap
  legte jede 1-Bit-Bitmap einfarbig an und verlor so das Rot. Jetzt wie
  Windows (Regel nachgelesen in Wine user32 `is_dib_monochrome`):
  einfarbig nur bei Farbtabelle genau Schwarz, dann Weiß (`dib_bw`),
  sonst eine farbige Bitmap. In QEMU geprüft (16 und 256 Farben, High
  Color; 04.12.2026).

### Setup von Excel 5 / Office 4.3 (04.12.2026, Frage des Nutzers)

Das Setup der Disketten (ACME, Excel 5.0a deutsch; Office 4.3 benutzt
dasselbe) läuft unter GUI.EXE bis zum Kopieren. In QEMU geprüft mit einem
Testaufbau `C:\XLS\DISK1..DISK10` (Setup erwartet weitere Disketten als
`..\diskN` neben der ersten, sonst Diskettenwechsel; nur im Scratchpad).
Behoben auf dem Weg:

- `GetModuleUsage` nimmt wie Windows auch eine hInstance; `WinExec` gibt die
  hInstance der neuen Task zurück (vorher fest 33). Das Startprogramm
  SETUP.EXE wartet so auf ACMSETUP – vorher hielt es das Setup für beendet
  und löschte dessen Hilfsverzeichnis.
- `RegisterClass`: Klassen eines entladenen Moduls werden mit dem Modul
  abgemeldet (`user_mod_free`) – Setup lädt EXCEL_BB.DLL zweimal.
- `GetModuleHandle` nimmt Dateinamen (Pfad bzw. Grundname).
- Dialoge: `WM_CTLCOLOR` (und WM_COMPAREITEM/VKEYTOITEM/CHARTOITEM/
  QUERYDRAGICON) gibt den Wert der Dialogprozedur direkt zurück, STATIC
  fragt das Elternfenster nach Farben (CTLCOLOR_STATIC) – Setup-Dialoge
  grau statt weiß.
- Win16-Tasks bekommen die Umgebung der GUI (PATH, COMSPEC, TEMP) im PSP,
  `GetDOSEnvironment` liefert sie (vorher leer).
- SHARE: INT 2Fh AX=1000h meldet „geladen“; neu `\DOS\SHARE.EXE` (nur
  Meldung, die Freigabemodi macht der Kernel) – Setup sucht die Datei im
  PATH, um sie in die AUTOEXEC.BAT einzutragen, und bricht sonst ab.
- `WinExec` eines FX-Programms wartet (höchstens 5 s), bis es sein erstes
  Fenster zeigt, und gibt ihm den Anzeigewert mit (wie nCmdShow) – sonst
  verdeckte die später erscheinende Shell den nächsten Dialog.
- `SendMessage(HWND_BROADCAST)` gibt es jetzt; dazu ein DDE-Server
  „PROGMAN“ in GUI.EXE (`gui/ddeprog.c`): CreateGroup, ShowGroup,
  AddItem, ReplaceItem, DeleteItem, DeleteGroup und die Gruppenliste per
  WM_DDE_REQUEST. Die Befehle ändern ATPROG.INI der Shell, die laufende
  Shell liest mit `PM_RELOAD` (0450h) neu ein.
- Spur: F12 zeigt je Task die offenen Aufrufe (Schattenstapel mit
  Kennung), `OpenFile` und unbekannte Interrupts stehen mit Namen bzw. AX
  im GUI.LOG.

Danach (vom Nutzer bemerkt: Programmgruppe fehlte): AddItem schrieb leere
Einträge (der gebaute Eintrag lag im Puffer, in den item_count liest), und
ohne ATPROG.INI legte der Server nur die neue Gruppe an – die Shell
erzeugte ihre Vorgaben dann nie. Jetzt eigener Puffer und die Vorgaben der
Shell vorweg. In QEMU: ganze Installation von zehn Disketten-Verzeichnissen,
87 Dateien in C:\EXCEL, Gruppe „Microsoft Office“ mit drei Einträgen neben
Hauptgruppe und Zubehör.

„Windows neu starten“ am Ende: ExitWindowsExec (USER.246) merkt den
Befehl in einem Segment (`ewx_sel`), ruft ExitWindows und lässt nach der
Hauptschleife (`ewx_run`, gsrv.c) das Programm synchron in derselben
Sitzung laufen – bei Excel `C:\<WINDIR>\_MSRSTRT.EXE`, das
`_MSSETUP.BAT` abarbeitet und `C:\~MSSTFQF.T` löscht –, danach startet
GUI.EXE ohne Argumente (Shell, wie WIN nach dem Neustart; mit den alten
Argumenten kam Setup als Wartungsprogramm wieder). Die Warteschlange
\QUEUES\ATGUI wird vorher geschlossen. ExitWindows fragt wie Windows den
Aufrufer nicht mit WM_QUERYENDSESSION (Setup lehnte sonst ab: „nicht über
den Programm-Manager beenden“). Die neue GUI.EXE startet mit `EXEC_REPLACE`
(DosExecPgm 5, neu: wie `execve` tritt sie an die Stelle der alten, CMD
wartet auf sie; Wunsch des Nutzers „etwas moderner als OS/2“) – die alte
bleibt nicht im Speicher. Titel in
der Shell bis 40 Zeichen (vorher 23). In QEMU: Setup bis zum Ende,
danach Shell mit der Gruppe „Microsoft Office“.

Symbol in den Setup-Meldungen: seit den Systemsymbolen (08.12.2026) das
gelbe Ausrufezeichen. Dafür lag der Text der Meldung (MSSETUP.DLL, Dialog
„Fehler“ mit eigener Symbolklasse STFMBICN) über dem OK-Knopf (10.12.2026
behoben): Setup misst den Text mit DrawText, holt die Lage des Textfelds
per GetWindowRect, setzt dann den Dialog mit
`SetWindowPos(ScreenToClient(GetParent(dlg)))` „an seinen Platz“ und
rechnet erst danach das Textfeld in Dialogkoordinaten um. Die Vorlage hat
kein WS_POPUP (Stil 00C800C0h) – unter Windows ein überlappendes Fenster,
`GetParent` liefert 0 (Wine-Spur mit `+relay`: GETPARENT -> 0), der
Dialog bleibt stehen. Bei uns hatte jeder Dialog WS_POPUP und `GetParent`
den Besitzer: der Dialog rutschte um die Titelleiste des Setup-Fensters
(24 Punkte) nach oben, der Text um so viel nach unten. Jetzt wie Windows:
`dlg_from` (dlg.c) setzt WS_POPUP nur, wenn die Vorlage es hat;
`GetParent` (user.c) gibt den Besitzer nur bei WS_POPUP, sonst 0
(GWW_HWNDPARENT weiter den Besitzer). In QEMU: Setup-Meldung mit Abstand
über dem Knopf, W16TEST 148 OK, PowerPoint-Startdialog, Word Tipps und
Extras/Optionen, Excel-Formelfehler unverändert.

Office 4.2c/4.3 vom 386 mit 4 MB (05.12.2026, vom Nutzer gemeldet: zäh,
dann „Objekt-ID 278: CustomAction-Objekt: Ungültiger DLL-Datenwert“; in
QEMU mit 4 und 16 MB nachgestellt): die Meldung kam auch mit 16 MB. Die
Spur (`tr_dump` jetzt auch bei „LibEntry gescheitert“) zeigte in LibEntry
von EXCEL_BB.DLL GetSystemMetrics, GetSysColor, CreateSolidBrush,
LoadCursor, dann `RegisterClass` → 0. Unser RegisterClass behandelte jede
Win16-Klasse wie eine globale: gab es den Namen schon aus einem anderen
Modul (das Setup hat seine Billboard-Klasse), scheiterte es. Wie Windows
3.1 sind Klassen jetzt lokal je Modul (`same_mod`), ein gleicher Name ist
nur mit CS_GLOBALCLASS auf beiden Seiten ein Fehler; `find_class` nahm die
eigene Klasse schon zuerst. Danach geht das Setup bis zur Wahl der
Installationsart (QEMU 16 MB). Mit 4 MB in QEMU meldet das Setup nach der
Seriennummer „Kein Speicher“ (die 64-KB-Anforderungen der GUI scheitern;
die GUI ist dort fast allein und kann ihre eigenen Segmente nicht
auslagern – versucht und verworfen, s. CLAUDE.md „Auslagerung unter
Last“). Auf dem 386 des Nutzers kam das Setup mit 4 MB bis zur
CustomAction-Meldung, also weiter als in QEMU.

Danach (06.12.2026, Excel-5-Setup selbst in 86Box auf dem 386DX/40 mit
4 MB und AHA-154x, Wunsch des Nutzers „Probier es aus“): keine
CustomAction-Meldung mehr; Seriennummer, Zielverzeichnis, „sucht nach
bereits installierten Komponenten“ (dort ~8 Minuten), Installationsart,
Lotus-Frage, Programmgruppe gehen durch. Enter in der Installationsart
beendete das Setup (auch in QEMU): der Knopf „Standard“ ist ein eigenes
Steuerelement des Setups (Klasse `sbutton`, Stil 1); unser Dialog suchte
den Standardknopf nur unter BUTTONs und schickte ohne Fund IDOK. Jetzt wie
Windows über WM_GETDLGCODE (DLGC_DEFPUSHBUTTON, auch beim Element mit dem
Fokus; gui/dlg.c `def_button`). In QEMU mit 16 MB läuft das Setup damit
bis „Windows neu starten“, C:\EXCEL hat 11 MB. Auf dem 386 mit 4 MB fehlt
im Gruppendialog die Liste (LISTBOX nicht angelegt), beim Kopieren der
ersten Datei kommt „Kein Speicher mehr vorhanden“ (GlobalAlloc 32 KB
scheitert) – trotz 7,4 MB SWAPPER.DAT. Grund: die GUI ist fast allein, ihre
Segmente werden nicht ausgelagert, und alle Win16-Codesegmente der Setup-
DLLs bleiben geladen (Windows verwirft DISCARDABLE-Code und lädt ihn neu).

Office 4.2c von CD (06.12.2026, Hinweis des Nutzers „Ich sehe aber excel
statt Office“ – getestet war das Excel-5-Setup): auf dem 386 mit 4 MB
brach der Kernel die GUI bei der Komponentensuche ab („Ausgelagertes
Datensegment nicht zurückzuholen“). Behoben im Kernel (CLAUDE.md
„Win16-Code und Zurückholen“): Codesegmente werden ausgelagert und
verschoben, beim Zurückholen aus Ring 3 darf die GUI eigene Segmente
abgeben. Dazu im Win16-Teil: GetModuleHandle("GDI.EXE") fand die
eingebauten Module nicht (Grundname nur gegen geladene Module) – die
OLE-Registrierung meldete „Problem mit REG.DAT, SHELL.DLL oder dem
Speicher“; Enter drückt einen fokussierten Knopf mit DLGC_UNDEFPUSHBUTTON
(„m“ + Enter wählt „Minimal“). In QEMU mit 16 MB läuft „Minimal“ bis zum
Ende (Neustart der GUI, Gruppe „Microsoft Office“ mit Word, Excel,
PowerPoint), mit 4 MB bis zum Kopieren (C: des Testabbilds zu klein für
„Standard“: 71 MB). Gesehen, offen: der Optionen-Dialog von „Minimal“ ist
breiter als 640 Punkte, links bleiben Reste des vorigen Dialogs stehen;
einmal #GP bei 048F:2078 am Ende (16 MB, nicht wieder aufgetreten).

Danach mit 4 MB bis zum Ende (06.12.2026, in 86Box selbst durchgeklickt,
Auftrag des Nutzers „Probier es aus“): die zweite Komponentensuche dauerte
über eine Stunde – das Setup liest Verzeichnisse immer wieder, der Platten-
Cache war auf 0 geschrumpft und f_open suchte die Dateigröße im ganzen
Verzeichnis (jetzt Cache-Untergrenze und Größe über FAPI_SEEK; Suche in
86Box danach ~5 min). Am Ende des Kopierens kam „Problem bei der
Registrierung des OLE-Servers“: der Kernel hatte REGSRV abgebrochen, weil
er dessen verworfenen Code nicht nachladen konnte – die GUI hielt den
Speicher und stand mitten in einer Plattenoperation (Einzelheiten
CLAUDE.md „Office 4.2c mit 4 MB bis zum Ende“). Jetzt wartet das Nachladen.
Geprüft: QEMU 4 MB „Minimal“ bis zum Neustart, „Programme“ zeigt die Gruppe
Microsoft Office; 86Box 386DX/40 mit 4 MB ebenso (~40 min ab Start). Damals offen: Optionen-Dialog von „Minimal“
breiter als 640 Punkte, Symbole der Setup-Meldungen zeigen ein Fenster
statt eines Fragezeichens – beides am 12.12.2026 nicht mehr zu sehen
(QEMU 16 MB: Optionsseite passt in 640×480, „Frage zum Umstieg“ zeigt
das Fragezeichen).

Danach die installierten Programme mit 4 MB (06.12.2026, „Kannst du es
testen“): Word 6 lud nicht – der Kernel brach die GUI mit „Ausgelagertes
Datensegment nicht zurückzuholen (kein Speicher)“ ab. Der Lader liest alle
Segmente gleich (Word: 21 KB PRELOAD, 3,2 MB LOADONCALL; Excel 472 KB und
3,5 MB), die GUI hält damit fast allen Speicher, und eigene Segmente durfte
sie nur beim Zurückholen aus Ring 3 abgeben. Jetzt auch beim Zurückholen
aus Ring 0 (der Kernel fasst Programmsegmente nur über Selektoren an;
bleiben müssen das geholte und die in seinen Segmentregistern) und bei
neuen Anforderungen, solange ein Viertel der Auslagerungsdatei frei bleibt
(sonst füllte ein Programm sie, s. FRAGTEST); SEG_REALLOC hält sein
Segment dabei fest (`seg_pin`). Excel zeigte danach einen leeren Kasten:
es hält Fensterprozeduren teils als Segmentnummer:Stelle (0066h, 00B3h) und
rechnet nur um, wenn IsBadCodePtr ablehnt – das verlangte das P-Bit, ein
ausgelagertes echtes Codesegment galt so als Segmentnummer. Jetzt nur noch
Codesegment mit DPL 3 (wie Windows: nicht vorhanden heißt ladbar).
GetFreeSpace zählt den freien Platz der Auslagerungsdatei mit. call16 gibt
bei einem Zeiger ohne LDT/RPL 3 0 zurück und schreibt ihn (mit GUITRACE die
Spur) ins GUI.LOG, statt die ganze GUI mit #GP zu beenden. Die Suche mit
Attribut 08h liefert die Bezeichnung (Word zeigte „winwordexe“ im Feld
Laufwerke). Geprüft QEMU 4 MB: Word bis zum Dokument, Tippen, „Speichern
unter“ (TEST.DOC und NORMAL.DOT auf der Platte), Beenden; Excel bis zur
leeren Mappe mit `SWAPPATH=C:\SWAP 16384` (mit der Vorgabe 7 MB reicht die
Datei für das Laden aller Segmente nicht). Offen: Zellinhalte erscheinen in
Excel weder in der Zelle noch in der Bearbeitungsleiste (auch mit 8 MB,
also nicht der Speicher; erledigt 07.12.2026, s. „Excel: Zellinhalte“); Laden bei Bedarf (LOADONCALL) wie Windows –
spart bei Word/Excel über 3 MB und viel Ladezeit; PowerPoint 4: mit den
neuen Funktionen (GetTextAlign, SetPaletteEntries, AnimatePalette,
ResizePalette, GetNearestPaletteIndex, UpdateColors, GetFontData,
SetDIBitsToDevice, CreateDialogIndirectParam, IsMenu, GetMessageExtraInfo,
SetClipboardViewer, ChangeClipboardChain) startet es bis „Tips und
Tricks“, dort fehlen die Knöpfe, Felder der Symbolleisten liegen über der
Titelleiste.

Danach seitenweise (07.12.2026, Entscheidung des Nutzers: Segment-
Auslagerung nur noch für den Rückport nach 5.x): Programmsegmente liegen
in 4-KB-Seiten im Programmbereich (1–2 GB linear, `kernel/segpg.c`),
Seiten erst beim ersten Zugriff, kalte Seiten in die Auslagerungsdatei.
Die Sonderregeln oben (eigene Segmente abgeben, `seg_pin`, Warten beim
Zurückholen) entfallen damit auf `main`. Word 6 und Excel 5 laufen in QEMU
mit 4 MB. Excel meldete zuerst in einem Teil der Läufe beim Start „Nicht
genügend Arbeitsspeicher“: LoadMenu bekam kein Segment, weil die Seite für
eine neue Seitentabelle des Programmbereichs ohne Auslagern geholt wurde
(`sa_ptab`); behoben 07.12.2026, danach 6 von 6 Läufen in QEMU. In
86Box (386DX/40, 4 MB) brach GUI.EXE danach noch mit #GP in `gdi_dib` ab:
Excel lädt RLE-gepackte Bitmaps (BI_RLE4), die als ungepackt über das
Segmentende gelesen wurden – QEMU prüft die Grenze nicht. `dib_unrle`
entpackt RLE4/RLE8 jetzt vorher; Excel erreicht in 86Box die leere Mappe.
StretchDIBits/SetDIBits gehen über CreateDIBitmap und damit über denselben
Weg; seit 09.12.2026 auch über 64 KB (Abschnitt „RLE-DIBs ohne 64-KB-Grenze“).

Laden bei Bedarf (07.12.2026): wie Windows liest der Lader Codesegmente
ohne PRELOAD erst beim ersten Zugriff. w16_load legt sie an (Seiten erst
beim Zugriff), macht sie zu Code und setzt P = 0 (FAPI_SEGCTL
`SEG_ABSENT`). Der erste Aufruf gibt #NP; der Kernel (neload.c `ne_r3np`)
legt Selektor, IP, CS, FLAGS auf den Stapel des Programms und springt zum
Handler der GUI (`SEG_NPHND`, gcrt.asm `np_entry`); `np_load` öffnet die
Datei neu, liest Inhalt und Relokationen, setzt die Prologe dieses
Segments und macht es zu Code, das IRET wiederholt den Befehl. Gegen den
Lader selbst (LibEntry einer DLL läuft, während w16_load noch Köpfe hält)
sichert np_load dessen Puffer. Excel 5 mit 4 MB in QEMU: 12 statt 18 s bis
zur leeren Mappe; Word 6 bis „Tips und Tricks“ und Menüs; 86Box 386DX/40
mit 4 MB (AHA-154x): Excel bis zur leeren Mappe, 4–5 min ab dem
Einschalten. `SET GUILAZY=0`
schaltet ab.

CD beim Nachladen entfernt (31.12.2026): Lag das Programm auf einer CD,
Diskette oder einem Netzlaufwerk und ließ sich ein Segment nicht nachladen,
beendete `np_load` bisher die ganze Oberfläche (gemeldet mit dem Setup von
Office 4.3; im GUI.LOG „Laden abgebrochen“). Jetzt fragt `np_fail` (krnl.c)
wie Windows 3.1 Wiederholen/Abbrechen: Wiederholen lädt neu, Abbrechen
beendet nur das Programm. Das halb geladene Segment ist vorher wieder P = 0.
Aus der Hauptschleife (LibEntry/WEP) gilt der Aufruf als gescheitert; im Ton-
und Aufnahmethread lässt sich nicht fragen, dort endet die GUI weiterhin.
Geprüft in QEMU mit dem Office-Setup, aus dem Programm-Manager und direkt
aus CMD: CD heraus, Wiederholen ohne und mit CD, Abbrechen.

Code verwerfen (07.12.2026): Codesegmente mit dem NE-Flag DISCARDABLE
(1000h) meldet der Lader nach dem Laden mit `SEG_DISCARD`. Braucht der
Kernel Speicher und trifft seine Uhr eine kalte Seite in so einem Segment,
gibt er das ganze Segment frei, statt die Seite in die Auslagerungsdatei
zu schreiben – wie Windows 3.1 seinen DISCARDABLE-Code; der nächste
Aufruf lädt es über #NP neu aus der EXE (samt Relokationen). Ausgenommen
sind Segmente, deren Selektor gerade oben auf einem Kernelstapel des
Prozesses liegt (Rücksprung aus dem Kernel). QEMU 4 MB: Excel verwirft
beim Start 14 Segmente, Word mit Menüs 52; beide laufen weiter. 86Box
386DX/40 mit 4 MB (AHA-154x): Word bis zum Dokument, danach die Menüs
Extras, Datei, Ansicht, Format.

## LDT wächst nach Bedarf (05.12.2026)

Wunsch des Nutzers („4 MB waren damals eher Standard“): Excel/Word sollen
nicht erst ab 15 MB laufen. Vorher hatte jede LDT ab 15 MB 2048 Einträge
(12 KB mehr je benutztem Taskplatz), darunter 512. Jetzt beginnt jede LDT
mit 512 (unter 3,5 MB 64); ist sie voll, wächst sie in `ldt_free` über
`kf_ldt_grow` (kernel/shrseg.c, KTEXT5 – das erste Codesegment ist voll)
auf 512 bzw. 2048: neuer Block für den ganzen Taskbereich (TSS, LDT,
Umgebung …), Inhalt kopieren, Deskriptoren TD/TSS/LDT umsetzen, läuft der
Prozess gerade, LTR/LLDT neu (der Kernel wird nie unterbrochen, dazwischen
wechselt kein Task), ES/FS/GS neu laden, alten Block frei. Die Größe steht
im Taskbereich (`LDTN(t)`, TD_MISC + 44; freie Plätze -> 0); alle Schleifen
über LDT-Einträge (kernel.c, codeswap.c, neload.c, k2misc.c, shrseg.c)
nehmen sie. Der NE-Lader im Kernel ruft `kf_ldt_need` für EXEs mit vielen
Segmenten. Ein gewachsener Platz bleibt groß (wie die Taskbereiche sonst).
MEM zählt die echte Größe je Platz.

Geprüft QEMU: 32 MB – GUI wächst beim Laden von Excel auf 2048, Excel
startet; 4 MB – Start, Box, MEM, GUI.

**Vorrat für DLLs des Kernel-Laders** (23.12.2026): Gemeinsame Segmente
(`sh_alloc` in kernel/neload.c) brauchen einen Eintrag unter 512, der in
allen Tasks frei ist. PowerPoint belegte in der GUI alle 512, danach
scheiterte jedes DosLoadModule: das Druckmodul (PCL.PDR) fehlte, CreateIC
gab 0 zurück, und PowerPoint meldete beim Öffnen einer Präsentation wieder
„Unzureichende Systemressourcen“. `ldt_free` lässt jetzt das oberste
Achtel der Anfangsgröße (448–511 bzw. 56–63) frei und wächst vorher;
vergeben wird es nur, wenn die LDT nicht mehr wachsen kann. Geprüft in
QEMU (PowerPoint mit zwei Präsentationen, Zeilen nach Druckermaß, RUNALL)
und 86Box P3B-F.

**Nächste Grenze: Speicher.** Mit 8 MB bricht Excel beim Laden ab
(„Laden abgebrochen“, noch vor dem Wachsen der LDT): unser Lader holt alle
Segmente von EXCEL.EXE (4 MB Datei) und seinen DLLs sofort in den Speicher,
Codesegmente lassen sich nicht auslagern, und seg_out lagert Segmente des
laufenden Tasks nie aus – alles gehört aber GUI.EXE. Windows 3.1 lädt
LOADONCALL-Segmente erst beim ersten Aufruf und verwirft DISCARDABLE-Code
bei Bedarf (neu aus der EXE, Relokationen neu) – so lief Excel 5 dort ab
4 MB. Vorschlag: genau das im Win16-Lader (Eintrag „nicht vorhanden“, #NP
an den Lader der GUI, verwerfen nach dem Zugriffsbit).

## Win16 nach Wine (07.12.2026)

Auftrag des Nutzers: „Das offensichtliche was noch fehlt sollte auch noch
rein. Das was wine unterstützt.“ Grundlage: die 16-Bit-Specs von Wine
(Stand 28.02.2002, X11-Lizenz, nur als Liste gelesen, Code eigen). Vorher
waren 965 von 1213 Ordinalzahlen umgesetzt.

- `gui/ordinals.txt` hat jetzt eine vierte Spalte (C-Funktion): eine
  Funktion kann unter mehreren Namen und in mehreren Modulen stehen
  (`tools/mkexp.py`); Pascal-Stummel dürfen nur Exporte gleicher
  Argumentgröße teilen. Neue Module SOUND, SYSTEM, DDEML, WINSOCK,
  DISPLAY, MOUSE (Exporttabelle und Modulnamen in fernen Segmenten).
- DGROUP von GUI.EXE ist voll: neuer Code liegt in `gui/k16x.c`,
  `u16x.c`, `g16x.c` (und `s16x.c`, `thelp.c`, `ddeml.c`), übersetzt mit
  `GXFLAGS` (Modell large, `-zc -zt0 -zdp` – Texte im Code, Statisches in
  fernen Segmenten, DS bleibt DGROUP; ohne `-zdp` wurde DS überschrieben,
  #GP in GUI.EXE). Nahe Zeiger in DGROUP über `NP`, Rückrufe über
  `call16f`.
- Kernel: FAPI_SEGCTL 7–11 (`SEG_ALIAS`, `SEG_GETDESC`, `SEG_SETDESC`,
  `SEG_NEWSEL`, `SEG_HUGE`), Basis roh im Programmbereich; SETDESC nur auf
  Alias-Einträgen und nur innerhalb eigener Segmente (kein Weg an fremden
  Speicher); SEG_HUGE holt aufeinanderfolgende 64-KB-Plätze (`sa_new_run`)
  mit Kacheln im Abstand 8 (`__AHINCR`). COM lesen ohne Warten:
  `fapi_comcfg.retry` Bit 1.
- KERNEL: Selektoren, große Blöcke in GlobalAlloc/ReAlloc/Free/Size,
  DOS3Call/NetBIOSCall über `dos_call`, Profile-Abschnitte, Atome, Ressourcen-
  und Modulreste, Debug-Stummel wie Wine.
- USER: Systemzeitgeber, PostAppMessage, SetClassLong, Zeichenhilfen aus
  Windows 95 (DrawEdge, DrawFrameControl, DrawState, DrawAnimatedRects),
  Kommunikation (OpenComm … über COMn), Fensterreste.
- GDI: Haken `gx_hook` für Aufzeichnung (Metadateien mit den
  Satznummern von Windows, seit 14.12.2026 Satz für Satz wie Windows 3.1
  und ohne Zeichnen auf dem Metadatei-DC – `docs/WIN16-TEST.md`
  „Metadateien (R_MF)“, Pfade), PlayMetaFile/EnumMetaFile, Arc/Chord/Pie/
  RoundRect über eine Sinustabelle, PolyBezier, FloodFill, echtes
  SaveDC/RestoreDC (16 Ebenen), GetROP2, SetDCOrg, OffsetClipRgn,
  IsGDIObject.
- Test `\DEMO\W16TEST.EXE`: 26 Prüfungen (Selektoren, große Blöcke,
  Profile, Metadatei aufnehmen/abspielen, Pfade, SaveDC …), schreibt
  W16TEST.TXT und zeichnet das Ergebnis. Geprüft QEMU 4 MB (26 OK, Excel 5
  weiter bis zur Mappe in 6 s) und 86Box 386DX/40 4 MB AHA-154x (26 OK,
  Zeichnung richtig).

### Zweiter Teil: Module (07.12.2026)

- **WINSOCK** (`gui/wsock.c`, Windows Sockets 1.1, 48 Aufrufe) über die
  Sockets des Kernels: alle Sockets stehen im Kernel nicht blockierend;
  ein „blockierender“ Aufruf schaut nach und gibt sonst an die anderen
  Tasks ab (bzw. ruft den Blockier-Haken des Programms), so steht die
  Oberfläche nie. Ohne eigenen Haken stellt der Aufruf dabei Nachrichten des
  Programms zu wie `BlockingHook` in Windows (seit 31.12.2026); WM_QUIT
  bricht das Warten ab und bleibt in der Schlange. Auftrag und Datenpuffer liegen in einem fernen Segment
  (der Kernel liest nur im DS des Aufrufers, `fapi_sel`). WSAAsyncSelect
  und WSAAsyncGet* melden sich aus der Hauptschleife (`ws_poll`), die
  Get*-Aufträge werden gleich erledigt (DNS mit Frist im Kernel), die
  Nachricht kommt danach. Nur IPv4 (AF_INET), gethostbyaddr ohne
  DNS (seit 26.12.2026 Name aus HOSTS, sonst die Zahlenadresse;
  gethostbyname liest HOSTS ebenso und kennt `localhost`), Dienste und Protokolle aus
  einer kleinen Tabelle. Sockets einer Task schließen bei WSACleanup und
  beim Taskende.
- **DDEML** (`gui/ddeml.c`, 27 Aufrufe) wie bei Windows auf den
  gewöhnlichen DDE-Nachrichten: je Instanz ein Horchfenster, je
  Unterhaltung ein Fenster der Klasse `#DDEML` (user.c); SendMessage
  HWND_BROADCAST mit WM_DDE_INITIATE reicht an die Horchfenster weiter
  (`ddeml_initiate`). Damit reden DDEML-Programme auch mit Programmen,
  die DDE direkt sprechen, und mit dem eingebauten Programm-Manager
  (ddeprog.c). Synchrone Aufträge warten mit PeekMessage nur auf
  DDE-Nachrichten; asynchrone melden XTYP_XACT_COMPLETE. HSZ = globales
  Atom, HDDEDATA = globaler Block mit 12-Byte-Kopf. Seit 14.12.2026 32
  Instanzen statt 8 (Tabelle fern): das Setup von KwikDraw 3.02 (Simtel)
  ruft für die Gruppe und jedes Symbol DdeInitialize ohne
  DdeUninitialize und meldete beim neunten „DDE Init failed“; jetzt legt
  es Gruppe und fünf Symbole an (QEMU).
- **TOOLHELP** (`gui/thelp.c`, 28 Aufrufe): GlobalFirst/Next über die LDT
  der GUI (LAR, Basis über SEG_GETDESC), LocalFirst/Next/Info über die
  Halde aus krnl.c, Module und Tasks aus `wm[]`/`wt[]`, MemoryRead/Write
  mit Grenzprüfung, TerminateApp, Zähler; Stapelablauf und Benachrichtigungen
  angenommen, aber ohne Wirkung.
- **SOUND** (Notenschlange von Windows 3.0) über den PC-Lautsprecher
  (FAPI_BEEP; StartSound spielt die Schlange ab und wartet so lange),
  **KEYBOARD** (Inquire, OemKeyScan, GetKeyboardType …), **DISPLAY** und
  **MOUSE** (Treiberabfragen), SHELL DriveType (`gui/s16x.c`),
  COMMDLG-Dialogprozeduren als Exporte (commdlg.c).
- **MMSYSTEM-Rest** (`gui/mm16x.c`): Joystick über FAPI_JOYSTICK
  (joyGetPos/PosEx/DevCaps, joySetCapture mit MM_JOY*-Nachrichten aus der
  Hauptschleife), AUX = CD-Lautstärke über den Mischer der Karte,
  DriverCallback, PlaySound, MCI-Treiberhilfen, mmTask; MIDI-Eingang,
  Mixer- und midiStream-Geräte gibt es nicht („kein Gerät“). DrvOpen &
  Co. sind dieselben Funktionen wie OpenDriver (USER).
- **KERNEL** von Windows 95: RegQueryValueEx/SetValueEx/EnumValue/
  DeleteValue/FlushKey (reg.c, über REGSRV oder im eigenen Baum, Haupt-
  schlüssel 80000000h–80000005h), MapSL/MapLS/UnMapLS, GetModuleName
  (KERNEL.27), THHOOK, die Konstanten __0040H (Abbild des BIOS-Daten-
  bereichs, den die Hauptschleife fortschreibt: Takt bei 6Ch) und
  __A000H/__B800H/… (Ersatzsegment mit Nullen).
- **USER/GDI**: EnumProps, WindowFromDC, CreateIconFromResourceEx,
  CreateCursorIconIndirect, MsgWaitForMultipleObjects, OldSetDeskPattern.
- Platz: GUI.EXE wuchs um 30 KB, Setup-Diskette 3 war voll – COREFONT,
  DIFF, PATCH, SED, HEXEDIT liegen jetzt auf Diskette 4 in `\DOS`
  (build.sh `HDDOS4`).

Nicht gebaut (auch bei Wine nur „stub“ oder in GUI.EXE nicht sinnvoll):
die Gerätetreiber-Hilfen von GDI (DM*, Engine*, Spooler-Interna), interne
Haken von KERNEL/USER (SetTaskSwitchProc, WinOldAp*, BEAR*, …).
GetDCState/SetDCState und CreateDIBSection kamen danach (s. unten).

### Registeraufrufe (07.12.2026, Wunsch des Nutzers)

In `gui/gcrt.asm`; Makro `REGCALL`: alle Register sichern (PUSHA, ES,
DS), DS = DGROUP, Rahmen bei `rg_ss:rg_sp` (DS ES DI SI BP SP BX DX CX
AX), fern in den C-Teil, alles zurück. Exporte trägt `tools/mkexp.py` fest
ein (wie InitTask/Dos3Call).
- **keybd_event** (USER.289): AL = virtuelle Taste, AH Bit 7 = los, BL =
  Scancode (0: aus MapVirtualKey), BH Bit 0 = erweitert (Belegung wie Wine
  keybd_event16) -> `rg_keybd` (user.c): WM_KEYDOWN/UP bzw. SYS* bei
  gedrückter Alt-Taste an das Fokusfenster, Tastenzustand, WM_CHAR für
  Buchstaben/Ziffern/Steuerzeichen (Umschalt, Strg).
- **mouse_event** (USER.299): AX = MOUSEEVENTF_* (Bewegung, Tasten,
  8000h absolut 0..65535), BX/CX = dx/dy -> `rg_mouse` über dieselbe
  Behandlung wie die echte Maus.
- **SwitchStackTo** (KERNEL.108, Pascal seg/ptr/top): kopiert den Rahmen
  der laufenden Funktion (SP bis BP + 6, ohne ihre Argumente – wie
  Windows) ans Ende von seg:ptr, merkt den alten Stapel in seg:2 (dort
  liegt das alte BP), top/ptr bei 0Ah/0Ch/0Eh wie INSTANCEDATA.
- **SwitchStackBack** (KERNEL.109): zurück auf den gemerkten Stapel, BP =
  altes BP, alle anderen Register bleiben.
- **K327 = HandleParamError**: vermerkt Fehler und Wert im GUI.LOG und
  kehrt zurück (wie eine Warnung).
- **NetBIOSCall** (KERNEL.103) und **DebugBreak** (KERNEL.203) waren C-
  Funktionen und zerstörten Register: jetzt in Assembler. NetBIOSCall
  meldet FBh („nicht geladen“) in AL und im NCB bei ES:BX, wenn es
  beschreibbar ist. Seit 21.12.2026 (N2e) führt NetBIOSCall das NCB über
  den Dienst `NETBIOS.EXE` aus, wenn er läuft (`gui/netbios.c`,
  `docs/NETBIOS-BOX.md` Abschnitt 12).

Dabei behoben (Teil 1): FloodFill füllte bis zur Randfarbe immer wieder
dieselben Zeilen (gefüllte Punkte bleiben „füllbar“, wenn der Pinsel nicht
die Randfarbe hat) – bis zur Notbremse von 20.000 Durchgängen; auf dem 386
dauerte das Füllen von 80×50 Punkten 2 min 15 s (in QEMU fiel es nicht
auf). Jetzt Merkliste mit einem Bit je Punkt der Clip-Fläche. Lehre aus der
Fehlersuche: W16TEST schien in 86Box „zu hängen“ – es war nur langsam;
Zeitstempel (GetTickCount) in die Prüfdatei zeigten die Stelle.

W16TEST prüft Taste/Maus (Nachrichten am eigenen Fenster, Position),
SwitchStackTo/Back (SS, Rahmen auf dem neuen Stapel, Lokale danach) und
NetBIOSCall: QEMU 4 MB und 86Box 386DX/40 4 MB AHA-154x je 77 OK, Excel 5
weiter bis zur Mappe. Stand danach: von 1213
Ordinalzahlen fehlen noch 86, alle aus dieser Liste (nach dem folgenden
Abschnitt 83).

### DC-Zustand und DIB-Abschnitte (07.12.2026, Wunsch des Nutzers)

In `gui/gdi.c`:
- **GetDCState** (GDI.179): neuer DC (dc_get) mit einer Kopie des Zustands
  (Ursprung, Abbildung, Clipping, Objekte, Farben); freigeben mit DeleteDC.
  **SetDCState** (GDI.180): Zustand von src nach dst wie RestoreDC ohne
  Stapel – Fenster, Art (Speicher-DC, Neuzeichnen) und gewählte Bitmap von
  dst bleiben, Ursprung/Clip rechnet dptr neu.
- **GetDIBits** (GDI.441, vorher leer): Bitmap -> DIB mit 1/4/8/24 Bit,
  Kopf allein bei bits = 0 (Bitzahl 0 = Format der Bitmap), Farbtabelle
  schwarz/weiß, die 16 Grundfarben bzw. die Palette, Zeilen von unten
  (negative Höhe: von oben), DIB_PAL_COLORS = Nummern.
- **CreateDIBSection** (GDI.489, nur Windows 95 – WinG nutzt eigene WING.DLL): 1/4/8/24 Bit, BI_RGB,
  auch mit negativer Höhe, bis 64 KB (Kopf + Farbtabelle + Bits in einem
  eigenen Segment, Zeiger seg:off zurück, auch in GetObject als bmBits),
  höchstens 8 zugleich; Dateiabbildung (section) nicht. Unsere Bitmaps
  liegen im Format des Bildschirms (Ebenen bzw. Nummern), daher eine
  Bitmap daneben und Abgleich an festen Stellen: vor dem Zeichnen in die
  Bitmap (`tgt`) und vor jedem BitBlt/StretchBlt aus ihr Bits -> Bitmap
  (`ds_in`, nur solange die Bitmap nicht neuer ist); gezeichnet = Bitmap
  neuer, zurück bei GetMessage, PeekMessage, Yield und GetDIBits
  (`gdi_dsflush`). Zurück wird nur geschrieben, wo der Punkt nicht mehr zu
  seinem DIB-Wert passt – Farben, die die 16 Grundfarben nicht haben,
  bleiben bytegleich, Gezeichnetes bekommt die nächste Farbe der Tabelle.
  Grenze wie GdiFlush bei Win32: Gezeichnetes sieht das Programm erst nach
  dem Abgleich. Seit 27.12.2026 gilt, was das Programm zwischen zwei
  Zeichenaufrufen selbst schreibt, und der Abgleich betrifft nur die
  berührten Zeilen („Westwood Monopoly“ unten).

W16TEST prüft Zustand kopieren/übertragen, DIB-Abschnitt (Bits -> Bitmap,
Gezeichnetes in den Bits, Mischfarbe unverändert, BitBlt liest danach
geschriebene Bits, bmBits, Freigabe) und GetDIBits (Kopf, 24 Bit): QEMU
4 MB 89 OK, 86Box 386DX/40 4 MB AHA-154x 89 OK.

Lehre: der erste Bau ließ Excel 5 mit #GP an wechselnden Stellen enden,
obwohl Excel keine der neuen Funktionen rief – die drei Meldungstexte in
gdi.c (Modell medium: Texte in DGROUP) hatten DGROUP von GUI.EXE um
144 Byte wachsen lassen. Die Texte liegen jetzt fern (`glogfn`), DGROUP
ist wieder bei FDC0h; Excel danach zweimal bis zur Mappe. Neue Texte in
gdi.c/user.c/krnl.c immer `__far` anlegen. Dazu: GetDIBits schreibt bei
einer reinen Kopfabfrage (bits = 0, Bitzahl 0) keine Farbtabelle (wie
Windows – der Puffer hat oft nur Platz für den Kopf).

Test `\DEMO\W16TEST.EXE` erweitert (geprüft QEMU 4 MB mit RTL8139 und
Echo-Dienst auf dem Rechner: 71 OK; 86Box 386DX/40 4 MB AHA-154x ohne
Netz: 64 OK; DDEML mit Server und Kunde in einer
Task und mit dem Programm-Manager, TOOLHELP, SOUND, KEYBOARD, Registry,
MapSL/MapLS, WINSOCK-Hilfen, WindowFromDC).

## Excel: Zellinhalte (07.12.2026, Auftrag des Nutzers)

Excel 5 zeigte nach dem Start ein Blatt ohne Gitter, getippte Werte
erschienen nur in der Bearbeitungsleiste und waren nach Enter weg. Gesucht
mit der Vollspur (F11) und vorübergehenden Ausgaben der Argumente ins
GUI.LOG (Regionen, ExtTextOut mit Beschneidung, invalidate/BeginPaint,
SetWindowPos, Tastennachrichten). Fünf Lücken, alle in USER/GDI:

1. **Keine Aktivierungsnachrichten.** Excel bekam weder WM_ACTIVATEAPP
   noch WM_NCACTIVATE, hielt sich für inaktiv und verwarf jede Eingabe
   (Enter wie Klick auf das Häkchen); dazu kam jedes Zeichen doppelt in
   die Bearbeitungsleiste. `activate` schickt jetzt wie Windows vor
   WM_ACTIVATE: WM_ACTIVATEAPP an alle obersten Fenster beider Programme,
   wenn das aktive Programm wechselt, und WM_NCACTIVATE an das alte und
   das neue Fenster.
2. **ScrollDC war ein Platzhalter.** Excel blättert mit ScrollDC und
   zeichnet nur, was in der Aktualisierungsregion steht – die blieb leer,
   das Blatt nach jedem Blättern leer. ScrollDC verschiebt weiter keine
   Bits, meldet aber den ganzen Bereich in `rgn` und `upd`, ScrollWindowEx
   ebenso (Excel zeichnet dann alles neu – richtig, nur nicht schnell).
3. **SelectClipRgn mit Region wirkte nicht** – GetClipBox meldete das ganze
   Fenster. Jetzt: sichtbarer Bereich (bei BeginPaint nur das Neuzu-
   zeichnende), geschnitten mit der Region in Gerätepunkten.
4. **CS_OWNDC fehlte.** Excel zeichnet mit seinem gehaltenen DC; BeginPaint
   gab einen fremden DC – das Löschen einer Zelle traf das ganze Blatt.
   Klassen mit CS_OWNDC/CS_CLASSDC haben jetzt je Fenster einen eigenen DC
   (`dc_own`, gdi.c; Merker Bit 1 in `dcs.client`, DGROUP hat keinen Platz
   für ein Feld): GetDC und BeginPaint liefern ihn, BeginPaint beschneidet
   ihn, EndPaint/ReleaseDC heben das auf, DestroyWindow gibt ihn frei.
5. **SetWindowPos ignorierte den Rang.** Excels Eingabefenster über der
   Zelle (Klasse EXCEL7) wird mit HWND_TOP nach vorn geholt, lag bei uns
   aber unter dem Tabellenfenster. Für Kindfenster jetzt HWND_TOP/TOPMOST,
   HWND_BOTTOM und „hinter Fenster x“ (oberste Fenster ordnet weiter
   `activate`).

Dazu **Regionen als Rechtecklisten** (`struct clip`, bis 24 Rechtecke, fern
abgelegt): vorher war jede Region ein Rechteck, eine Differenz blieb das
ganze Rechteck – der Rahmen der aktiven Zelle („außen minus innen“) füllte
die Zelle schwarz. CombineRgn mit allen Arten, FillRgn/PaintRgn/InvertRgn,
InvalidateRgn, PtInRegion/RectInRegion und SelectClipRgn je Rechteck.
Ellipsen, Vielecke und runde Ecken bleiben die umschließenden Rechtecke.

Geprüft: QEMU 8 und 4 MB (Text, Zahl 123,5 rechtsbündig, Formel
=A1*A2+1 wird gerechnet, Blättern mit Bild auf/ab, Rahmen mit Ausfüll-
kästchen), Word 6, NOTEPAD, W16TEST 89 OK; 86Box 386DX/40 4 MB AHA-154x
(Excel: Text und Zahl in den Zellen, W16TEST 89 OK). ScrollDC verschiebt
seit 6.6 Stufe 2 die Bits über die Latches ([GUI-NATIV.md](GUI-NATIV.md)).
Fehlermeldungen von Excel
lagen teils außerhalb des Bildschirms (Lage der Dialoge) – am 10.12.2026
nachgeprüft: „Fehler in Formel“ liegt mittig.

## PowerPoint 4: Symbolleisten (07.12.2026)

PowerPoint legt jede Symbolleiste als Popup-Dialog (#32770, WS_POPUP) an
und hängt sie mit SetParent in ein Kindfenster. Windows behandelt ein so
umgehängtes Fenster wie ein Kind (Lage und Beschneidung im Eltern-
fenster), bei uns blieb es oberstes Fenster mit Bildschirmkoordinaten –
die folgenden MoveWindow-Aufrufe legten alle Leisten nach (0,0) über die
Titelleiste. SetParent macht ein Fenster mit Elternfenster jetzt zum Kind
(WS_POPUP weg, WS_CHILD dazu), ohne Elternfenster zum obersten. Geprüft
QEMU 8/4 MB: Titelleiste frei, Leisten an ihrem Platz; Excel und W16TEST
(89 OK) unverändert.

Danach (07.12.2026, „Ok. Mach“): zwei Ursachen der falschen Farben behoben.
(1) **Datensegment der Rückrufe:** call16 nahm das DS, das der Aufrufer
mitgab – meist die Instanz des Fensters. Unterklasst ein Modul Fenster
eines anderen (der 3D-Code von PowerPoint die Steuerelemente der Dialoge),
lief seine Prozedur mit fremdem DS und las Farben aus fremdem Speicher (es
kamen Teile von Pfaden aus GUI.EXE als Farbe an). Jetzt bestimmt call16 das
DS aus dem Codesegment der Prozedur (`ds_of_code`, krnl.c): DLL – ihr
Autodata, Programm – die Instanz der laufenden Task (sonst die erste des
Moduls), unbekannt – wie bisher; wie unter Windows Prolog bzw. Thunk von
MakeProcInstance. Zwischenspeicher für 8 Selektoren, verworfen beim Laden
und Freigeben von Modulen und am Taskende. Nebenbei zeigt Excel jetzt
Schriftart und -größe in seiner Symbolleiste (vorher leere Felder).
(2) **DWL_DLGPROC:** GetWindowLong/SetWindowLong mit Versatz 4 lesen bzw.
setzen bei Programmdialogen die Dialogprozedur (vorher 0 – der 3D-Code gibt
WM_CTLCOLOR darüber an die Dialogprozedur weiter). Danach zeichnet
PowerPoint die Knöpfe des Tipps-Dialogs als graue 3D-Flächen und das
Kontrollkästchen. Geprüft QEMU 8/4 MB (PowerPoint, Excel, Word, W16TEST
89 OK), 86Box 386DX/40 4 MB (W16TEST 89 OK).

Weiter offen: Beschriftungen der Knöpfe, Hintergrund der Dialoge und der
Symbolleisten blaugrün statt grau, Schaltflächen der Symbolleisten fehlen.
Noch kommen einige ungültige Farben an (Text: C690xxxx), dazu Aufrufe von
CallWindowProc mit Prozedur 0 am Symbolleisten-Dialog. Die Eigenschaften
(SetProp/GetProp) und DWL_USER arbeiten dabei richtig.

Danach (07.12.2026, „Machen wir erst Office fertig“): **Kind-Dialoge.** Die
Symbolleisten sind Dialoge mit WS_CHILD ohne Rahmen; `dlg_from` (dlg.c)
legte jeden Dialog als Popup mit Dialograhmen an. PowerPoint passt den
Halter einer Leiste an den Arbeitsbereich des Dialogs an und den Dialog an
den Halter – mit 3 Punkten Rahmen je Seite schrumpften beide in WM_SIZE
immer weiter, bis der Stapel des Programms in seine Daten lief (daher die
„ungültigen Farben“ und CallWindowProc mit 0: Atome und Farben in seinem
DS waren überschrieben). Jetzt behalten Kind-Dialoge Stil und Lage der
Vorlage im Elternfenster, Rahmen nur, wenn die Vorlage ihn verlangt
(DS_MODALFRAME, WS_DLGFRAME, WS_BORDER, WS_THICKFRAME); WS_VISIBLE der
Vorlage zeigt den Dialog nach WM_INITDIALOG wie Windows. Dazu, wie Windows:
- Klasse „#32770“ mit 30 Zusatzbytes (DLGWINDOWEXTRA); Fensterbytes bis
  64 (16 wie bisher im Fenster, der Rest fern daneben – DGROUP ist voll).
- MoveWindow/SetWindowPos: ohne Änderung keine Meldungen, WM_MOVE nur bei
  neuer Lage (bei Kindern in Koordinaten des Elternfensters statt des
  Bildschirms), WM_SIZE nur bei neuer Größe.
- Arbeitsbereich über WM_NCCALCSIZE an Fenster mit Prozedur des Programms
  (nach WM_NCCREATE); beim Verschieben des Elternfensters rücken die
  Arbeitsbereiche der Kinder nur mit.
- Get/SetWindowWord für die Hälften von GWL_STYLE/GWL_EXSTYLE (-16/-14,
  -20/-18), SetWindowLong(GWL_EXSTYLE).
- EnumFonts/EnumFontFamilies melden Arial, Times New Roman und Courier New,
  wenn es sie nur über den Ersatz gibt (ttf.c `tt_alias`) – PowerPoint nahm
  sonst „System“ für den Folientext (auch Word zeigt jetzt Times New Roman).

Ergebnis: Symbolleisten mit Schaltflächen, graue Dialoge mit Beschrif-
tungen, Startdialog, „Neue Folie“, leere Präsentation mit Platzhaltern und
Text. Geprüft QEMU 8 MB (PowerPoint, Excel, Word, Shell), 4 MB (W16TEST 89
OK), 86Box 386DX/40 4 MB (W16TEST).

Danach: **AutoLayout-Auswahl in „Neue Folie“.** Über ihr liegt ein
Rahmen-Static (SS_BLACKFRAME) mit höherem Rang; unsere Geschwister schneiden
einander immer aus (Windows nur mit WS_CLIPSIBLINGS), die Auswahl blieb ganz
weggeschnitten. Rahmen-Statics (SS_BLACKFRAME..SS_WHITEFRAME, auch
unterklasst) schneiden jetzt nicht mehr (`clip_window`), sie zeichnen nur
ihren Rand. Dazu behält ein DC die mit SelectClipRgn gewählte Region, wenn
der sichtbare Bereich neu gerechnet wird (`dcrg`/`dcrh` in gdi.c, fern) –
die Folienansicht hat einen eigenen DC (CS_OWNDC) und wählt die Region schon
in WM_CREATE. Hinweis: PowerPoint wählt beim Zeichnen absichtlich
„Arbeitsbereich minus Änderungsbereich“ (RGN_DIFF) – NULLREGION ist dort
richtig, kein Fehler.

Dazu Schriften im Abbildungsmodus wie Windows: die Höhe im LOGFONT ist
logisch und wird beim Verwirklichen nach dem Maßstab des DC in Gerätepunkte
umgerechnet; GetTextExtent, GetCharWidth, GetCharABCWidths und
GetTextMetrics liefern logische Werte, die dx-Abstände von ExtTextOut sind
logisch (gdi.c `font_tt_`, `LSX`/`DSX`). Ergebnis: leere Präsentation mit
„Titel durch Klicken hinzufügen“ und Untertitel bei 40 %, Times New Roman 24
im Schriftfeld.

Weiter offen: nach dem Öffnen der leeren Präsentation meldet PowerPoint
„Unzureichende Systemressourcen. Einige Elemente wurden nicht korrekt
gezeichnet“ (behoben 10.12.2026: WM_GETFONT an Dialoge, Abschnitt
„Lösung“ unten);
Texte im Tipps-Dialog und im Startdialog sind etwas zu breit
für ihre Felder (unsere Dialogschrift); unter einem geschlossenen Dialog
bleibt im Präsentationsfenster ein Rest stehen; das Schriftfeld der
Symbolleiste ist leer (alle drei erledigt – Dialogschrift 09.12.2026,
in QEMU am 10.12.2026 nachgeprüft: Texte passen, kein Rest nach Extras/
Optionen über einer Folie, Schriftfeld gesetzt).

Danach (08.12.2026, „weiter mit PowerPoint“): drei Lücken, die die Spur zur
Meldung aufdeckte (die Meldung selbst bleibt – Ursache weiter offen):
- **Handles eingebauter Module:** LoadLibrary gibt 100h + Nummer zurück,
  GetProcAddress und FreeLibrary nahmen nur 100h–10Fh an. Seit SOUND,
  DDEML, WINSOCK, DISPLAY, MOUSE, ATPCL und WING gibt es 21 – `GetProcAddress
  (ATPCL, "EXTDEVICEMODE")` scheiterte. Jetzt `IS_BMOD` (gui.h, bis 11Fh).
- **OpenFile mit OF_EXIST für eingebaute Module:** PowerPoint prüft den
  Druckertreiber aus WIN.INI mit `OpenFile("ATPCL.DRV", OF_EXIST)`; ohne
  Datei nahm es den Bildschirm (`Display.DRV`) als Ausgabegerät. Jetzt meldet
  OpenFile eingebaute Module wie Windows im Systemverzeichnis, PowerPoint
  richtet die Folien nach dem AT-DOS-Laserdrucker aus.
- **Systemsymbole und SS_ICON:** LoadIcon(0, IDI_HAND/QUESTION/EXCLAMATION/
  ASTERISK) gaben alle das Fenster-Symbol; jetzt eigene runde Zeichen (rot mit
  X, ?, gelb mit !, i; icon.c `icon_sys_id`, fern in `sic[]`). Ein STATIC mit
  SS_ICON zeichnete nichts – jetzt lädt es beim Anlegen das Symbol aus dem
  Text (Name der Ressource), zeichnet es, kennt STM_SETICON/STM_GETICON. Die
  eigene MessageBox zeigt die MB_ICON…-Symbole links vom Text.
- **Symboltabelle voll** (vom Nutzer gemeldet, 24.12.2026: im Dialog „Neue
  Präsentation“ stand statt der Symbole das weiße Standardfenster): die
  Tabelle in icon.c hatte 64 Plätze für alle Programme zusammen, der
  Programm-Manager belegt je Eintrag einen (bis 192), und jedes LoadIcon
  legte ein neues Symbol an, das nur ein DestroyIcon des Programms wieder
  freigab. Jetzt liegt sie in einem eigenen Segment und wächst von 64 auf
  höchstens 256 (`ic_grow`), LoadIcon gibt wie Windows 3.1 für dieselbe
  Ressource dasselbe Handle (`icn.res`), frei wird es mit dem Modul
  (`icon_mod_free` in `w16_free`), DestroyIcon darauf liefert 0.
  FreeResource/GlobalFree auf ein Symbol gehen über DestroyIcon. In QEMU
  nachgestellt mit 63 Einträgen im Programm-Manager (1024×768×32: alt ohne
  Symbole, neu vollständig), R_USER „USER.Icon“ gegen Windows 3.11.
  Grenze: jedes Symbol belegt zwei der 512 Bitmap-Plätze (`NBM`).
- **Gesperrtes Kombinationsfeld:** Pfeil grau statt schwarz wie unter
  Windows 3.1 (combo.c `tri`; Schriftlisten von PowerPoint ohne
  Präsentation).

Danach drei GDI-Fehler, die die Folienansicht sichtbar machte (ALLGEM.PPT
aus ASSIST: Hintergrund mit Verlauf blieb oben ungezeichnet, unten Streifen):
- **RectVisible** rechnete nicht über die Abbildung (Ursprung/Maßstab) –
  PowerPoint zeichnet Verläufe in MM_ANISOTROPIC als Bänder und übersprang
  319 von 421 als „unsichtbar“. Jetzt wie PtVisible über LX/LY, Ecken
  sortiert.
- **Rectangle ohne Stift** ließ auch links und oben einen Punkt aus – Windows
  füllt dann l..r-1 × t..b-1 (nur rechts/unten einen Punkt kleiner).
  Aneinanderliegende Bänder hatten so Lücken. Ecken nach der Abbildung
  sortiert (gespiegelte Y-Achse).
- **Musterpinsel** (CreatePatternBrush, CreateDIBPatternBrush) waren Stummel
  (hellgrauer Vollpinsel). Jetzt die Mischfarbe des 8×8-Musters, die unsere
  Rasterung (16 Farben) bzw. die volle Farbe zeigt; einfarbige Muster
  mischen beim Zeichnen Text- und Hintergrundfarbe des DC (`PB_MONO`).
  Der gerasterte Rand um die Folie erscheint jetzt wie unter Windows, und
  der Rest des Dialogs „Neue Folie“ oben im Präsentationsfenster ist weg.

Rasterung danach (08.12.2026): `dpick` wählte das Paar nur nach dem Abstand
des Mittelwerts – Grau kam oft als Schwarz/Weiß, Blau mit Türkis- oder
Grünpunkten. Jetzt gewichtet (R 3, G 4, B 2) und mit Aufschlag für weit
auseinanderliegende Paare (Abstand · k(16−k)/10, nach Yliluomas
Musterrasterung; Stärke offline in Python an fünf Verläufen verglichen).
Die Verläufe in ALLGEM.PPT sind tatsächlich leicht grünstichig (z. B.
RGB 7/35/113) – dort wechseln Dunkelblau+Dunkelgrün und Dunkelblau+Türkis
weiter sichtbar, rechnerisch richtig.

**Palettenschleife zwischen zwei Programmen** (23.12.2026): mit 256 Farben
blieb PowerPoint nach „Neue Folie“ stehen, sobald Excel fertig gestartet
war. `RealizePalette` nahm jeden Aufruf mit `bg` 0 als Vordergrund; beide
Programme realisieren auf WM_PALETTECHANGED hin neu, nahmen sich so die
Plätze gegenseitig weg und lösten die nächste Nachricht aus. Jetzt wie
Windows: nur das aktive Programm (Task des aktiven Fensters, also auch
seine Dialoge) ist Vordergrund, alle anderen Hintergrund (`user_palfg` in
user2.c). QEMU, R_PAL8 0 ungeklärt.

**Fenstertabelle voll** (08.12.2026): im Zoom-Dialog fehlten das Eingabefeld
neben „Prozent:“ und PowerPoints Drehfeld (Klasse `UserControl`) – die
Vorlage (POWERPNT.DLL, Dialog 80C2h) hat sie, CreateWindowEx gab still 0
zurück, weil alle 64 Plätze von `ww[]` belegt waren (PowerPoint mit
Symbolleisten und ihren Knöpfen). Die ersten 63 Zeichen jedes Fenstertexts
standen zusätzlich zum fernen Textsegment in `struct wnd` (DGROUP); jetzt
nur noch im fernen Segment (`w_text`), dafür `NWND` 96 bei kleinerem DGROUP
(FC80h -> FA00h). Eine volle Tabelle meldet das GUI.LOG einmal
(„Fenstertabelle voll“). Eine Option „Passend“ hat der Dialog in
PowerPoint 4 nicht. Die Ressourcen-Meldung bleibt danach unverändert.

Untersucht, ohne Befund: in 16 und 256 Farben dieselbe Meldung; keine GDI-,
USER- oder KERNEL-Funktion gibt im Zeitraum einen Fehler zurück (volle Spur
mit F11); GetFreeSystemResources liefert 80 %. Eine vorhandene Präsentation
(ASSIST\ALLGEM.PPT) öffnet in der Gliederungsansicht ohne Meldung – sie hängt
an der leeren neuen Präsentation (nach „Neue Folie“ in ALLGEM.PPT kommt sie
nicht, ebenso wenig bei STANDARD.PPT in 50 % und 33 %). Die waagerechten Linien unter
den Zeilen der Gliederung nach Enter treten seit den GDI-Fehlerbehebungen
(RectVisible, Rectangle) nicht mehr auf (geprüft 08.12.2026: ALLGEM.PPT,
neue Folien in der Gliederung getippt). Weiter offen: ExcludeUpdateRgn tut
nichts (gibt nur SIMPLEREGION zurück). Zur Ressourcen-Meldung zusätzlich
geprüft (Vollspur nur um das Anlegen der leeren Präsentation): BeginPaint,
GetDC, SetProp, SetTimer, Bitmaps, Pinsel, Schriften und Regionen liefern
gültige Werte; der Meldungstext (LoadString, 151 Zeichen) wird erst später
im Leerlauf geladen – PowerPoint merkt sich den Fehler offenbar beim
Zeichnen.

Ursprünglicher Befund: PowerPoint unterklasst die
Steuerelemente seiner Dialoge für einen 3D-Look (Eigenschaften über
SetProp, Prozeduren über SetWindowLong) und zeichnet sie selbst. Dabei
kommen bei SetTextColor/SetBkColor Zeiger statt Farben an (z. B. C690:06EF,
„\GUI“) – direkt nach CallWindowProc mit WM_CTLCOLOR an den Dialog und
GetWindowLong. Folge: Schaltflächen der Symbolleisten und die Knöpfe im
Tipps-Dialog fehlen, Flächen sind blaugrün, Rahmen rot. Vermutlich erwartet
der 3D-Code bei WM_CTLCOLOR mehr als nur den Pinsel in AX.

## Access 2.0 (08.12.2026, Wunsch des Nutzers)

Access 2.0 liegt auf derselben Office-CD (`ACCESS\DISK1`..`DISK9`; nur zum
Testen, nicht im Repository). Ziel: Laufwerk D: (200 MB, C: ist zu klein).
Gefunden und behoben:

- Systembitmaps: `OBM_BTNCORNERS` (32758), `OBM_BTSIZE`/`OBM_SIZE`
  (32761/32766) und die alten Nummern 32755–32767 (auf die neuen
  umgelegt) – ohne sie meldete MSACCESS.EXE „Nicht genügend Speicher“.
- Bitmap-Ressourcen über 64 KB (Startbild in MSAIN200.DLL, 82 KB):
  `big_bitmap` (gdi.c) liest sie in Streifen bis F000h Byte über
  `w16_res_read` (w16ldr.c), `dib_rows` füllt zeilenweise.
- INT 21h 1Fh/32h (DPB, Jet fragt Sektor- und Clustergröße), 5E00h
  (Rechnername – wie MS-DOS ohne Netz CH = 0) und 68h/6Ah (Datei
  festschreiben – Jet nach jedem Schreiben; ohne sie brach der
  Arbeitsgruppen-Administrator beim Anlegen von SYSTEM.MDA ab).
- GetProcAddress über Namen: die residente Namenstabelle von DAO2016.DLL
  ist über 16 KB groß (640 C++-Namen) – `ord_byname` übersprang Tabellen ab
  4000h, `DllRegisterServer` (Setup-Schritt „RegisterOCX“) fehlte.
- GetTempFileName: Jet holt zwei Namen in derselben Zeiteinheit, der erste
  ist noch offen – unser Anlegen scheiterte, der Name kam trotzdem zurück
  (Jet-Fehler −1906). Jetzt wird weitergezählt, bis das Anlegen klappt.

- Setup wartete nach WRKGADM ewig (Sanduhr): msacahbb.dll
  (`SyncEXECalloutCAH`) meldet sich mit TOOLHELP `NotifyRegister` an,
  startet WRKGADM mit WinExec und wartet auf die Meldung „Task beendet“ –
  unser NotifyRegister nahm nur an. Jetzt meldet thelp.c `th_notify`
  NFY_STARTTASK (task_start, im Zusammenhang der neuen Task),
  NFY_EXITTASK (task_exit) und NFY_DELMODULE (w16_free) an alle
  Angemeldeten (8 Plätze, Rückruf `BOOL FAR PASCAL f(WORD id, DWORD)`,
  DS über ds_of_code). Allein reichte das nicht: WRKGADM endet bei uns,
  bevor WinExec zurückkehrt (wir springen direkt in die neue Task), und
  der Rückruf erkennt das Kind am Elternteil – TASKENTRY.hTaskParent war
  immer 0. Jetzt merkt thelp.c den Elternteil je Task (`th_set_parent`,
  fernes Feld – DGROUP voll), TaskFindHandle/TaskFirst/TaskNext liefern
  ihn. Damit läuft das Setup bis „Windows neu starten“, danach startet
  die Shell neu und zeigt die Gruppe.
- CATCHBUF wie Windows (nachgelesen in Wine thunk.c): SS an Stelle 8
  (vorher 7), SP minus 4 Worte. Programme lesen den Puffer selbst.

Danach Access selbst (08.12.2026, Nachfrage des Nutzers):

- GlobalAlloc/GlobalReAlloc runden wie Windows auf 32 Byte (GlobalSize
  lieferte genau die angeforderte Größe). Access Basic (MSABC200.DLL) brach
  sonst nach dem Hauptfenster mit #GP ab (`POP DS` holte 030Bh – mit einem
  Daten-Haltepunkt über den gdb-Anschluss von QEMU gefunden, ohne den Code
  von Access anzusehen).
- Haken (u16x.c): SetWindowsHookEx merkt Art, Prozedur und Task (16
  Plätze), CallNextHookEx ruft den nächsten älteren. Gerufen werden WH_CBT
  mit HCBT_CREATEWND (CreateWindowEx vor WM_NCCREATE, Access) und
  WH_CALLWNDPROC bei jedem SendMessage (CWPSTRUCT, darf geändert werden) –
  MFC 2.x (Cue Cards, CCARD200.EXE) hängt neue Fenster so an sein
  CWnd-Objekt, ohne den Aufruf lud es den Selektor F000h. Vorher wurden
  Haken nur angenommen.
- **Freigabe** offener Dateien (24.12.2026, gemessen mit
  `gui/demo/r_shr.c` unter Windows 3.1 mit SHARE und OLE 2): Lesend mit
  „alle dürfen alles“ (40h) geht neben einem anderen Win16-Programm, das
  die Datei schreibend mit 20h/40h offen hat (`f_reopen` in gui/krnl.c,
  Kopie des Handles, durch die nicht geschrieben wird). OpenFile meldet
  eine belegte Datei mit 32 statt „nicht gefunden“; mit OF_EXIST gilt sie
  als vorhanden. `StgOpenStorage` prüft die Freigabe aus grfMode wie
  STORAGE.DLL (`sh_open` in gui/stg.c: 80030020h bzw. 80030021h) und
  lässt eine nur lesend mit Transaktion geöffnete Datei im Speicher
  ändern, erst Commit scheitert – ohne das blieb jede schreibgeschützte
  Excel-5-Mappe mit Makros leer. Grenze: nie zwei Schreibende zugleich
  und kein Schreibender neben einem Leser (Regel des Kernels).
- Verschwindet ein aktiver Dialog (WS_POPUP mit Besitzer), wird sein
  Besitzer aktiv und nicht das nächste Fenster (`activate_next`,
  24.12.2026): nach „Dateireservierung“ beim Start bekam Excels Startbild
  die Aktivierung, sein Abbau mitten im Laden endete in einer
  Schutzverletzung.
- Haken wie Windows systemweit (24.12.2026, 32 Plätze, fern): was über das
  alte SetWindowsHook angemeldet wird, gilt für alle Tasks, nur
  WH_MSGFILTER für die eigene; mit dem Ende der anmeldenden Task fallen
  ihre Haken weg. DefHookProc ruft den nächsten älteren. Neu
  WH_JOURNALPLAYBACK (`hook_journal`, aus user_get_msg bei leerer Schlange
  der Task mit dem aktiven Fenster): HC_GETNEXT/HC_SKIP, Tasten und Maus
  über die Wege von keybd_event/mouse_event, WM_QUEUESYNC meldet WH_CBT
  HCBT_QS. Echte Eingaben sperrt der Haken – anders als Windows – nicht.
  WH_JOURNALRECORD seit 6.8 (26.12.2026, `gui/journal.c`, `hook_record` in
  u16x.c): Tasten und Maus kommen als EVENTMSG in der Task des Hakens an,
  mit denselben Werten, die das Abspielen erwartet. Strg+Untbr (Kernel:
  `KEY_BREAK` 05FFh) kommt als VK_CANCEL und wird mit aufgezeichnet. Tasten
  in Konsolenfenstern (CMD, DOS-Box) gehen direkt an die Konsole und werden
  nicht aufgezeichnet. Prüfprogramm R_JRN (`docs/WIN16-TEST.md`).
  InSendMessage und ReplyMessage arbeiten jetzt wirklich. Anlass: Excel 5
  startet beim ersten Mal (EXCEL5.INI `Basics=0`) und über „? /
  Kurzübersicht“ das Lernprogramm EXCELCBT.CBT (Microsoft CBT); dessen
  CBTLIB4.DLL sah Excel nicht, Excel wartete ohne Ende auf dem Startbild.
  Dazu gehört WinExec: sendet das neue Programm schon beim Start einen
  Rundruf (SendMessage an HWND_BROADCAST, `s_bc`), bearbeitet ihn der
  Aufrufer noch in WinExec, samt dem, was derselbe Absender gleich danach
  schickt. Excel wartet danach nur noch mit GetMessage(0, 3F0h, 3FFh);
  hat es den Rundruf 03F0h dann noch nicht gesehen, nimmt es nach der
  Rückkehr aus der Kurzübersicht nichts mehr an. Falle: gilt das für alles
  Gesendete, öffnet sich der Ratgeber von Access nicht mehr (CUECARDS
  schickt gezielt an ein Fenster von Access, das erst in seiner eigenen
  Nachrichtenschleife richtig antwortet) – daher nur bei einem Rundruf.
  Geprüft in QEMU (Office 4.3c): Kurzübersicht, zurück nach Excel und
  Eingabe in eine Zelle, Access-Ratgeber, alle fünf Programme zugleich,
  RUNALL bytegleich. Offen: die Auswahl nimmt nur die Maus, nicht die
  unterstrichenen Buchstaben. Nachtrag (24.12.2026, auf dem 286 gefunden):
  Der Rundruf kann noch bei einem anderen Programm sein (Programm-Manager),
  wenn der Aufrufer wieder an die Reihe kommt – `WinExec` fragt deshalb das
  neue Programm (`s_bc` seiner Task) und nicht, ob beim Aufrufer schon etwas
  liegt.
- `mdi_act` setzt den Fokus beim Anlegen oder Aktivieren eines MDI-Kinds nur,
  wenn kein anderes Programm aktiv ist (24.12.2026). Vorher holte sich der
  Programm-Manager beim Anlegen einer Gruppe den Vordergrund, und der letzte
  Dialog des Office-Setups lag dahinter: Das Setup schien zu hängen. Geprüft
  in QEMU: Office 4.2c auf 5.x, Excel-Erststart und RUNALL auf 6.x.
- Endet ein Programm hart (Task-Manager, `KILL`, Absturz), macht
  `user_task_end` das nächste Fenster aktiv (24.12.2026). Vorher war keins
  aktiv, und Tasten samt Alt+Tab gingen ins Leere, bis man eins anklickte.
  Der Task-Manager gibt nach einer Rückfrage den Fokus an seine Liste
  zurück. Geprüft in QEMU, auf 5.6.2 auch in 86Box (`mr286`).
- GetModuleFileName für eingebaute Module (Griff 100h + n) liefert wie
  Windows die Datei im Systemverzeichnis (KRNL386.EXE, USER.EXE, GDI.EXE,
  sonst NAME.DLL) – vorher den Pfad der laufenden Task; Access las mit VER
  die Version von MSACCESS.EXE statt COMMDLG.DLL und meldete „Veraltete
  COMMDLG.DLL“.
- WS_VISIBLE wie Windows: SW_HIDE löscht das Bit im Stil, SetWindowLong/
  SetWindowWord auf den Stil gleichen die Sichtbarkeit an (`vis_sync`),
  DefWindowProc WM_SETREDRAW setzt bzw. löscht nur das Bit. Access
  versteckt beim Öffnen einer Datenbank Rahmen und Datenbankfenster mit
  SWP_HIDEWINDOW|SWP_NOREDRAW und macht sie mit WM_SETREDRAW wieder
  sichtbar – vorher blieb der Bildschirm leer.

Danach (08.12.2026, „Ok. Los“ des Nutzers):

- Fenstertitel: Access holt ihn mit GetPrivateProfileString aus
  MSACC20.INI `[Run-Time Options] TitleBar` und gibt denselben Puffer als
  Vorgabe und Ziel („Microsoft Access“ steht schon darin). Unser
  GetPrivateProfileString löschte das Ziel vorab – der Titel war leer.
  Jetzt wird erst geschrieben, wenn feststeht, was hinein kommt.
- CreateWindowEx wertet WS_MAXIMIZE/WS_MINIMIZE aus (nach WM_CREATE über
  `wnd_state`) – Access legt sein Hauptfenster bei `Maximized=1` so an.
- Öffnen-Dialog: die Laufwerksliste blieb leer, weil unsere COMMDLG beim
  Zeichnen von Kombinationsfeldern (WM_DRAWITEM) CB_GETLBTEXT mit der
  Win32-Nummer 148h schickte – unter Win16 ist es WM_USER + 8 = 408h.
  Derselbe Fehler in DlgDirListComboBox/DlgDirSelectComboBox (u16x.c).
  DlgDirSelectComboBox liefert seit 29.12.2026 `c:` und `name\` statt
  `[-c-]` und `[name]`, wie DlgDirSelect.
- Dialoge: ein Kürzel auf einer Beschriftung markiert das folgende
  Eingabefeld ganz (wie Windows; vorher hängte Tippen an „*.mdb“ an).
- TranslateMDISysAccel: Strg+F4 schließt das aktive MDI-Kind,
  Strg+F6/Strg+Tab wechselt (vorher immer 0).

Stand: Setup läuft ganz durch; MSACCESS.EXE startet maximiert mit Titel,
öffnet `D:\ACCESS\BEISPIEL\NWIND.MDB` über den Öffnen-Dialog (Laufwerke,
Verzeichnisse), zeigt Tabellen als Datenblatt und Formulare (Formular
„Artikel“ mit Datensätzen), Strg+F4 schließt sie. Berichte melden „Kein
Standarddrucker vorhanden“ – kommt mit dem Drucken. Offen: Beschriftungen
in Formularen abgeschnitten (Ersatzschrift für MS Sans Serif breiter),
Knöpfe im Willkommensbild ohne Text (Cue Cards), Abfragen nicht geprüft.
W16TEST prüft jetzt auch WinExec eines sofort endenden Programms und
NFY_EXITTASK (91 OK). Geprüft QEMU 8 MB (Setup, W16TEST, Excel, Word,
PowerPoint wie vorher).
Testumgebung /tmp/claude-0/o43: `acgo.sh` (Setup), WRKGADM allein mit
`qp.sh 'GUI D:\ACCESS\WRKGADM.EXE /ove'` auf Kopien von ta.img/acd.img.

Office-4.2c-Setup auf der 600-MB-Platte (10.12.2026, vom Nutzer in 86Box
gemeldet, in QEMU 16 MB mit `atdos-hd600.vhd` nachgestellt):
- „Pfad mit 'C:\DOS\GUI\' und 'DDEML.DLL' nicht erstellbar“ (auch
  COMMDLG.DLL): das Systemverzeichnis `C:\DOS\GUI\SYSTEM`, das
  GetSystemDirectory nennt, gab es nicht. GetSystemDirectory legt es
  beim ersten Aufruf an (gui/ini.c), wie es bei Windows immer da ist.
- INT 21h 36h meldete immer 64 Sektoren je Cluster (32 KB – als 16-Bit-
  Zahl mit Vorzeichen negativ), der DPB (32h) dazu unpassend. Jetzt
  beide gleich über `dfree()` (gui/krnl.c): Cluster höchstens 16 KB,
  so klein, dass die Clusterzahl in 16 Bit passt. Die Optionsseite zeigt
  damit den richtigen Platz (597.216 KB).
- Erledigt (15.12.2026, vom Nutzer in 86Box auf 1-GB-Platte gemeldet:
  „Erforderlich“ −1.694.831 KB, „Verfügbar“ −3.194.304 KB): die Prüfung
  danach („Laufwerk C: hat nicht genügend Speicher“) zeigte je nach
  Auswahl negative oder um Gigabyte zu hohe Werte (früher: „Verfügbar“
  2³² Byte zu niedrig, „Erforderlich“ ~1,2 GB zu hoch). INT 21h 36h war
  richtig; die Ursache lag bei den eingebauten Modulen: OpenFile
  (OF_EXIST) meldete `C:\DOS\COMMDLG.DLL` als vorhanden (eingebaute
  Module galten mit jedem Pfad als Datei im Systemverzeichnis), die
  Dateisuche (4Eh) fand sie dort aber nicht – Setup nahm den Inhalt
  seines DTA-Puffers (Stapelreste) als Größe der vorhandenen Datei.
  Jetzt wie Windows: OpenFile mit Pfad meldet ein eingebautes Modul nur
  im Systemverzeichnis (ohne Pfad wie bisher), und dort passen die
  anderen Wege dazu (`bmod_sys` in gui/krnl.c): 4Eh liefert einen
  Eintrag (Attribut 20h, 10.03.1992 3:10, Größe 0), 4300h Attribut 20h,
  GetFileVersionInfo(Size) eine VS_FIXEDFILEINFO mit 3.11.0.1000 (neuer
  als das, was Setups mitbringen – sie ersetzen die eingebauten nicht).
  Geprüft in QEMU (600-MB-Platte, 16 MB): vorher die gemeldeten Werte genau
  nachgestellt (Vollständig −1.694.831 KB), danach läuft „Vollständig“
  ohne Platzmeldung bis „Windows neu starten“ (~89 MB belegt); Win16-
  Testreihe unverändert (R_KRNL 0 ungeklärt).
  Nachtrag 12.12.2026: nicht mehr nachzustellen. In QEMU 16 MB prüft
  das Setup „Minimal“ (31.725 KB benötigt, 596.992 KB frei) und
  „Standard“ ohne Meldung und fragt danach nach der Lotus-Hilfe – auf
  der Platte mit 620 MB frei, mit 300 MB weniger frei und auf einem
  frisch gebauten `atdos-hd600.vhd`. Das gilt auch mit der GUI.EXE von
  fd76980 (vor GetTempFileName/SYSTEM.INI). Welche Änderung den
  Überschuss behoben hat, ließ sich so nicht mehr eingrenzen. Tritt er
  wieder auf, bitte Abbild und Installationsart melden.
- Knopf „Verzeichnis ändern…“ im Zielverzeichnis-Dialog war unsichtbar:
  in der Vorlage (SETUP.EXE, Dialoge 2006/2007/2009/2091) steht der
  Knopf vor dem Gruppenrahmen „Verzeichnis:“, der ihn umschließt. Der
  später angelegte Rahmen lag im Rang darüber und schnitt ihn ganz weg
  (`clip_window`). Wie bei Windows zeichnet ein Gruppenrahmen
  (BS_GROUPBOX) nur Rand und Titel: er schneidet Geschwister nicht mehr
  weg (wie schon die Rahmen-Statics) und ist für die Maus durchlässig
  (`child_at`, HTTRANSPARENT). In QEMU geprüft, DGROUP unverändert.
  Nachtrag (11.12.2026, vom Nutzer gemeldet: Knopf sichtbar, aber nur
  über die Tastatur erreichbar): die Durchlässigkeit galt nur für
  Rahmen mit der eigenen Fensterprozedur. SETUP benutzt CTL3D, das
  Knöpfe und Statics unterklasst – der unterklasste Rahmen nahm den
  Klick. Unterklasste Statics und Gruppenrahmen könnten WM_NCHITTEST
  selbst beantworten, die Hauptschleife kann es ihnen aber nicht
  synchron schicken. `child_at` gibt ihnen den Klick daher nur noch,
  wenn an der Stelle kein anderes Steuerelement liegt. In QEMU geprüft
  (Klick auf „Verzeichnis ändern…“ öffnet den Dialog), DGROUP
  unverändert (BA20h).
- Der Hänger bei „Setup sucht nach bereits installierten Komponenten“
  (beim Nutzer auf frischer Platte, Office nicht installiert, Mauszeiger
  bewegt sich noch) ließ sich nicht nachstellen: QEMU 16/256 MB; 86Box
  P3B-F mit 256 MB als Nachbau der Maschine des Nutzers (neuer 86Box-
  Stand mit funktionierendem AHA-2940UW-BIOS, alle Laufwerke am
  2940UW, ZIP leer an ID 5, CD an ID 6, E100 + TCPIP, E100 mit eigenem
  IRQ und echtem Netzverkehr über pcap mit DHCP und Broadcasts, D: mit
  6.000 Verzeichnissen); Start direkt mit GUI, aus dem Programm-Manager
  und aus Dateien – die Suche läuft jedes Mal in Sekunden durch. Sie
  liest nur Registry und WIN.INI (`AppSearch`/`SearchReg`/`SearchIni`
  in SETUP.STF). Zurückgestellt, bis GUI.LOG vom Hänger vorliegt.
- `GUI D:SETUP.EXE` bzw. „Ausführen“ mit `F:SETUP.EXE` (Laufwerk ohne
  Backslash) startete nichts und meldete nichts: WinExec und der Start
  in main.c machen den Pfad jetzt wie Windows voll (`full_path`, aktuelles
  Verzeichnis des Laufwerks). In QEMU geprüft, DGROUP unverändert.
- „Pfad mit 'C:\DOS\GUI\' und 'COMMDLG.DLL' nicht erstellbar“ blieb
  (12.12.2026, vom Nutzer erneut gemeldet; auch mit `…\SYSTEM\`), obwohl
  es beide Verzeichnisse gibt. Die Spur (GUITRACE=2) zeigt den Ablauf:
  Setup wechselt per INT 21h 3Bh ins Zielverzeichnis, ruft
  `GetTempFileName(TF_FORCEDRIVE | 'C', …)`, wechselt zurück und hängt
  das Ergebnis ab dem dritten Zeichen an das Verzeichnis an. Windows 3.1
  liefert hier einen laufwerksrelativen Namen `C:~COMxxxx.TMP` (die Datei
  entsteht im aktuellen Verzeichnis des Laufwerks, deshalb der Wechsel).
  Wir gaben `C:\~COMxxxx.TMP` im Stamm zurück – mit dem angehängten
  `\~COM…` ein doppelter Backslash. GetTempFileName (gui/krnl.c)
  antwortet jetzt wie Windows 3.1.
- „Datei 'C:\DOS\GUI\SYSTEM.INI' konnte nicht geöffnet werden“: die GUI
  beantwortet SYSTEM.INI-Abfragen aus Vorgaben (`v_tab` in gui/ini.c),
  eine Datei gab es nicht; Setup öffnet sie aber direkt, um `[386Enh]`
  und `[drivers]` zu ergänzen. `ini_sysdef()` legt sie beim Start der
  GUI an, wenn sie fehlt (Vorgaben plus leere `[386Enh]`/`[drivers]`).
  Dabei fiel in den Tastaturvorgaben `"type\04\0subtype\00\0"` auf:
  `\04` ist in C ein Oktal-Escape – der Eintrag hieß `type<04h>=subtype`,
  `oemansi.bin` fehlte; jetzt getrennt geschrieben.
- Flackern beim Kopieren (12.12.2026, vom Nutzer gemeldet): je Datei
  setzt Setup die Zeile „Zieldatei“ neu (SetDlgItemText, Neuzeichnen mit
  ExtTextOut und ETO_OPAQUE in „Helv“ = TrueType über den Ersatz).
  `tt_text` (gui/gdi.c) füllte erst das Rechteck und rasterte dann jede
  noch nicht zwischengespeicherte Glyphe – so lange stand die Zeile leer
  bzw. halb geschrieben (in einer schnellen Bildfolge aus QEMU zu sehen:
  „C:\MS“, Rest grau). Jetzt werden alle Glyphen des Textes vor dem
  Füllen gerastert, danach folgen nur noch Kopien aus dem Zwischenspeicher.
  Bildfolge in QEMU (400 Bilder, 39 Dateiwechsel): kein halb gezeichnetes
  Bild mehr (vorher eins bei 15), die Fortschrittsanzeige wächst ohne
  leere Zwischenbilder. Die Bildtafeln baut Setup selbst in Stufen auf.
  DGROUP unverändert (B980h).
- Reste im DATEIEN-Fenster, „Windows-Neustart“ wirkungslos (12.12.2026,
  vom Nutzer gemeldet, Setup aus DATEIEN gestartet): die FX-Kunden
  DATEIEN und Programme hingen nach einer verlorenen Bündel-Antwort
  (`docs/GUI-NATIV.md` „Verlorene Bündel-Antwort“), lehnten damit
  WM_QUERYENDSESSION ab und zeichneten nicht mehr. Behoben in
  apps/atgui.c und gui/gsrv.c, in QEMU geprüft. Offen danach: AUTOCONV
  (Graph-Umstellung nach dem Neustart) endet mit Ausnahme 13 bei
  001F:0102.
- AUTOCONV (Graph-AutoKonvertierung, 12.12.2026, Fund der Office-Sitzung):
  holt die Dialogklasse mit `GetClassInfo(0, MAKEINTATOM(32770))` und
  legt daraus AutoConvertDlg an; `find_class` kannte nur Atome ab C000h,
  die Klasse bekam eine zufällige Fensterprozedur (#GP 001F:0102 bzw.
  Dialog ohne Hintergrund und Reaktion). Gemessen in R_USER gegen
  WfW 3.11: Windows nimmt die Atome 8000h–8004h an, 8002h ist „#32770“
  (gleiche Prozedur, 30 Fensterbytes, Stil 2808h), CreateWindow mit dem
  Atom legt einen Dialog an. Jetzt bildet `find_class` 8000h auf das
  Aufklappmenü und 8002h auf die Dialogklasse ab, die Dialogklasse hat
  Stil 2808h; 8001h/8003h/8004h (Desktop, Umschalter, Symboltitel) gibt
  es in AT-DOS nicht (frei). Mit AUTOCONV aus dem Office 4.3c des
  Nutzers geprüft (12.12.2026, QEMU 8 MB, MSGRAPH5 mit CTL3DV2 und den
  OLE2-DLLs): der Dialog erscheint mit Hintergrund, An/Aus per Maus und
  Alt+Buchstabe, OK und Esc beenden, die Wahl gilt beim nächsten Start.
- Klassen anderer Module (12.12.2026, Eudora Light, Setup mit
  InstallShield 3): `find_class` fiel auf eine gleichnamige lokale Klasse
  eines anderen Moduls zurück; jetzt wie Windows 3.1 nur eigene,
  globale und Systemklassen (`docs/WIN16-TEST.md` „Klassen anderer
  Module“). Dabei auch WinExec berichtigt: es gab die hInstance eines
  vom neuen Programm sofort gestarteten weiteren Programms zurück.
- Verlorene Tasten in PowerPoint auf dem 386 mit 4 MB (12.12.2026, Fund
  eines anderen Kollegen des Nutzers): `key_char`/`TranslateMessage` (gui/user.c) binden
  das Zeichen jetzt an die Zeit seiner WM_KEYDOWN (jede Tastennachricht
  bekommt in `post_msg` eine eigene Zeit), 32 statt 8 Plätze, keine
  „verfällt“-Regel mehr; Reihenfolge der Zeichen wie Windows
  (`docs/WIN16-TEST.md` „Tastenvorlauf“). 86Box 386DX/40 4 MB geprüft.
- Ausnahme 13 beim Klick in eine PowerPoint-Folie (12.12.2026):
  PowerPoint unterklasst den MDI-Client. Der Klick auf ein MDI-Kind
  schickte aus der Hauptschleife WM_MDIACTIVATE an den Client, und
  `send_msg` rief eingebaute Fenster immer direkt – so lief
  PowerPoints Code auf dem Stapel der Hauptschleife. Jetzt aktiviert
  der Klick das Kind wie Windows 3.1 direkt (`mdi_click_act`, keine
  Nachricht an den Client), und `send_msg` ruft eingebaute Fenster nur
  noch direkt, solange ihre Prozedur GUI-Code ist; sonst geht es über
  den Task des Programms. R_MSG „MDI.*“, in QEMU mit PowerPoint geprüft.

## Drucken (08.12.2026, Plan des Nutzers: „erst Office fertig, danach das Drucken“)

Stand Stufe 1 (`gui/print.c`, Modell large wie k16x.c):

Seit 17.12.2026 (Druck-DDI 1.0, `docs/DDI.md`): PCL und PostScript
stehen nicht mehr in print.c, sondern in den Druckmodulen `PCL.PDR` und
`PS.PDR` (`pdr/`, `include/pdi.h`); `gui/pdi.c` lädt sie und baut die
Druckerliste. Was unten über die Ausgabe steht, gilt für die Module.

- Ein eingebauter Drucker „AT-DOS Laserdrucker“, Treibername `ATPCL`,
  Anschluss aus `[windows] device=` (Vorgabe in ini.c: `AT-DOS
  Laserdrucker,ATPCL,LPT1:`, dazu `[devices]` und `[PrinterPorts]`).
  CreateDC/CreateIC nehmen jeden Treibernamen außer DISPLAY.
- Der Druckerkontext ist ein Speicher-DC mit einer einfarbigen Bitmap in
  der Größe des bedruckbaren Bereichs (Rand 1/4 Zoll seitlich, 1/6 Zoll
  oben/unten; A4 bei 300 dpi 2380 × 3408 Punkte, ~1 MB). Dafür können
  einfarbige Bitmaps jetzt wie 256-Farben-Bitmaps über 64 KB in Streifen
  liegen (gdi.c `bm_new`, Zeilen über `TBR(p, y)`; Rechteckfüllen fällt
  dort auf Zeilen zurück). Reicht der Speicher für 300 dpi nicht, nimmt
  der Treiber 150 bzw. 75 dpi.
- Feste Schriften (Systemschrift) werden auf dem Drucker zur Grundschrift
  Courier New 12 Punkt, Rasterschriften (.FON) zur TrueType-Schrift der
  Familie (Arial, Times New Roman, Courier New) – gdi.c `dc_pfont`/
  `dc_pface`, print.c `prn_font`/`prn_face`. GetDeviceCaps meldet
  DT_RASPRINTER, 1 Bit, LOGPIXELS = Auflösung.
- EndPage/NEWFRAME schickt die Seite als PCL-Raster (ESC*t…R, Verdichtung
  2 = PackBits, leere Zeilen als ESC*b…Y) an den Anschluss über `_lcreat`
  (LPTn über den Kernel, also auch ein Netzdrucker per `NET USE LPT1`),
  `FILE:` nach `WINDIR\DRUCK.PRN`, DOCINFO.lpszOutput in diese Datei. Kein
  Spooler: gedruckt wird im Aufruf, alle 128 Zeilen kommt die
  Abbruchroutine (SetAbortProc) dran.
- Escape: QUERYESCSUPPORT, STARTDOC, NEWFRAME, NEXTBAND (ein Band = die
  Seite), ENDDOC, ABORTDOC, SETABORTPROC, GETPHYSPAGESIZE,
  GETPRINTINGOFFSET, GETSCALINGFACTOR, SETCOPYCOUNT, PASSTHROUGH,
  GETTECHNOLOGY („PCL“), GETSETPRINTORIENT, BANDINFO.
- PrintDlg (COMMDLG) mit den Vorlagen „Drucken“ (Steuerelemente wie
  Windows 3.1: rad1–3, edt1–3, cmb1, chx1/2, psh1) und
  „Druckereinrichtung“ (Hoch/Quer, A4/Letter), Hooks und eigene Vorlagen
  wie bei den anderen Dialogen, PD_RETURNDEFAULT/RETURNDC/RETURNIC,
  DEVMODE (3.1, 68 Byte) und DEVNAMES. Einstellungen in der WIN.INI im
  Abschnitt `[AT-DOS Laserdrucker,LPT1]` (Orientation, PaperSize,
  Resolution) wie bei den Treibern von Windows.
- Eingebautes Modul `ATPCL` (LoadLibrary("ATPCL.DRV")): DeviceMode (13),
  ExtDeviceMode (90), DeviceCapabilities (91).
- Dabei behoben: Ellipse lief bei Radien über ~200 Punkte über
  (a²·y² in 32 Bit) und ließ oben/unten Lücken im Rand – jetzt Wurzel mit
  4 Nachkommabits, Randzeilen waagerecht verbunden.
- Platz: CURL von Diskette 3 auf Diskette 4 (GUI.EXE wuchs).
- Abbildungsmodi mit festen Einheiten (MM_LOMETRIC … MM_TWIPS) rechnen auf
  dem Drucker mit dessen Auflösung statt 96 dpi (Access meldete sonst
  „Summe von oberem und unterem Rand … größer als die Seitenlänge“).
  Dabei gefunden (alt, auch Bildschirm): die Tabelle der Einheiten je
  Modus war um eins verschoben – MM_TWIPS hatte die Ausdehnung 0,
  MM_LOMETRIC die von HIMETRIC.
- Escape auf einem Metadatei-DC wird wie bei Windows als META_ESCAPE
  aufgezeichnet (g16x.c `gx_escape`, Rückgabe 1) und beim Abspielen außer
  MFCOMMENT weitergereicht. Access legt mit MFCOMMENT („XC“) Angaben zu
  den Berichtsteilen in seine Metadateien und liest sie zum Platzieren
  wieder – ohne lagen alle Zeilen der Vorschau übereinander am Seitenkopf.
  Die Berichtsvorschau von Access stimmt damit (QEMU).
- PeekMessage ohne Nachricht meldete TRUE, wenn im Puffer des Programms
  noch ein altes WM_QUIT stand – Access hing beim Drucken in seiner
  PeekMessage-Schleife (gefunden mit F11-Spur im Hänger). Puffer wird
  jetzt vorher gelöscht.
- Druckdialog: „Von/Bis“ mit FFFFh bleibt leer, das Füllen beim Einrichten
  wählt nicht mehr „Seiten“ (EN_CHANGE nur mit Fokus im Feld).

Geprüft in QEMU: W16TEST (neuer Teil „Drucken“: PrintDlg mit
PD_RETURNDEFAULT, StartDoc nach W16TEST.PRN, Text in Arial und in der
Grundschrift, Rechteck, Ellipse, Linie) – 96 OK; die Datei mit einem
PCL-Leser im Scratchpad (`/tmp/claude-0/prn/pcl2png.py`) als Bild
angesehen. Access 2.0: Bericht „Alphabetische Artikelliste“ in der
Vorschau richtig, gedruckt über Strg+P an LPT1 (QEMU `-parallel file:`):
drei Seiten, 128 KB PCL in 5 s, Inhalt wie die Vorschau. Neue Seiten
werden direkt in der Bitmap gelöscht (PatBlt rechnete in Twips).
Word und LPT in 86Box erledigt (10.12.2026, siehe unten „Word an LPT1
in 86Box“). Excel/PowerPoint an LPT in 86Box erledigt (10.12.2026,
siehe „Stufe 3b“ unten). Damals offen: Graustufen
(erledigt in Stufe 2a), Farbe (Stufe 2b), Druckerwahl (Stufe 2c), Stiftbreiten, INT 3Dh (FWAIT-Emulator)
wird nur übergangen.

### Word an LPT1 in 86Box (10.12.2026, 6.6)

Word 6 in QEMU (4 MB, `-parallel file:`): Text getippt, Strg+P, OK –
1227 Byte PCL, Seite mit dem Text in Times. In 86Box (386DX/40, 4 MB,
AHA-154x, `lpt1_device = pcl`) kam dagegen nichts am Drucker an: der
Spooler legte `~SPLnnnn.TMP` an und startete PRINT losgelöst, PRINT
reihte den Auftrag in PRINT.QUE ein – der zweite Prozess `PRINT /WORK`
startete neben Word nicht mehr (in 86Box sind von 4 MB 3712 KB nutzbar,
etwas weniger als in QEMU; mit einer zusätzlichen Sitzung scheiterte
schon Word beim Laden an GlobalAlloc). Ohne Word druckte derselbe Weg in
86Box vollständig (Spool-Auftrag 1158 Byte + CONFIG.SYS 342 Byte). Jetzt
druckt PRINT selbst, wenn der Hintergrund-Task nicht startet
(`docs/WERKZEUGE.md`); dabei auch behoben: bei nicht bereitem Drucker
fing PRINT den ganzen Auftrag von vorn an. Geprüft in 86Box: Word,
Strg+P, OK – 1158 Byte PCL am LPT1, als Bild „testdruck in box“ in
Times, Schlange und Spool danach leer.

Nebenbefunde aus den Läufen (kein Fehler von AT-DOS): eine nach hartem
Ende liegengebliebene Sperrdatei `~$AESENT.DOT` im START-Ordner von
Word ließ Word beim Start nach „Datei konvertieren“ und „Add-In
Dokumentvorlage ungültig“ fragen (Abbild bereinigt); nach etwa 10
Minuten fragt Word mit „Speichern unter“ nach NORMAL.DOT, weil die
Testinstallation keine hat (automatisches Speichern).

### Stufe 2a: Graustufen (09.12.2026, 6.6)

Bis Stufe 1 ging jede Farbe auf der einfarbigen Druckerseite über eine
Schwelle hell/dunkel (Summe der Kanäle ≥ 384 = weiß): Hellgrau und Gelb
verschwanden, Rot und Blau wurden schwarz, Bilder aus Farbe fast ganz
schwarz (BitBlt Farbe → einfarbig nimmt wie Windows nur die
Hintergrundfarbe als Weiß). Jetzt wie die Druckertreiber von Windows:

- Pinselflächen (FillRect, PatBlt, Rechteck-/Ellipsenfüllung – alles über
  `bfill`) auf der Druckerseite als geordnetes 8×8-Raster (Bayer-Matrix,
  Helligkeit 0,30 R + 0,59 G + 0,11 B), das Muster hängt an der Seite, so
  passen angrenzende Flächen. Rein schwarz/weiß wie bisher (`prfill` in
  gdi.c, `prn_isbm` in print.c).
- SRCCOPY aus einer Farb-Bitmap auf die Druckerseite: je Punkt gerastert
  nach Helligkeit (`pdot`); Masken (SRCAND, SRCPAINT …) behalten die Regel
  von Windows.
- StretchDIBits auf die Druckerseite liest die Farben direkt aus dem DIB
  (Farbtabelle oder 24 Bit, `prn_sdib`, GDI2_TEXT) – über eine Bitmap im
  16-Farben-Betrieb blieben von einem Verlauf nur drei Stufen. RLE,
  DIB_PAL_COLORS, andere ROPs und Spiegelung gehen den alten Weg.
- Dabei behoben: der allgemeine Weg von StretchBlt/BitBlt schnitt Zeilen
  nach 640 Punkten ab (Puffer `SCR_W`); breitere Ziele (Druckerseite
  2380 Punkte) jetzt in Stücken.

Geprüft in QEMU: W16TEST 117 OK (neu: graue Fläche gerastert – 8×8-Feld
mit 17..47 weißen Punkten –, Verlauf über 900 Punkte breit, rechts
dunkel), die PCL-Datei mit dem Leser angesehen (Fläche 50 % Grau,
Verlauf in allen Stufen).

### Stufe 2b: Farbdrucker (09.12.2026, 6.6)

Zweites Gerät „AT-DOS Farbdrucker“ am selben Treiber ATPCL (Tabelle
`devn` in print.c, gewählt über den Gerätenamen bei CreateDC/CreateIC,
DEVMODE `dmDeviceName` und die Druckereinrichtung). Ausgabe PCL 5c wie
HP Color LaserJet/DeskJet: `ESC*r-3U` (einfache Farbe, CMY), je Zeile
`ESC*b#V` Cyan, `ESC*b#V` Magenta, `ESC*b#W` Gelb, PackBits wie beim
Laserdrucker, leere Zeilen als `ESC*b#Y`.

- Seite: eine Bitmap mit einem Byte je Punkt in Streifen
  (`gdi_pagebm`, GDI2_TEXT). Im 16-Farben-Betrieb stehen darin die
  Nummern der 16 Grundfarben – vier Ebenen wären bei 150 dpi je über
  64 KB; bei 256 Farben, High/True Color das Format des Bildschirms.
  Vorgabe 150 dpi (eine A4-Seite ~2 MB bei 300 dpi), reicht der
  Speicher nicht, geht es wie beim Laserdrucker auf 150/75 dpi zurück.
- Mischfarben (Pinsel) im 16-Farben-Betrieb im Raster aus zwei
  Grundfarben wie auf dem Bildschirm (`prfill`, `dpick`); StretchDIBits
  rastert die DIB-Farben je Kanal auf die acht Ecken des Farbwürfels
  (`prn_sdib`), ein Verlauf bleibt fein.
- Ausgabe: `gdi_rowcmy` zerlegt jede Zeile in Cyan/Magenta/Gelb, je
  Kanal mit demselben 8×8-Bayer-Raster (Schwarz = alle drei Farben, wie
  bei Druckern ohne Schwarzpatrone in PCL 5c einfacher Farbe).
- GetDeviceCaps: PLANES 3, NUMCOLORS 8; DEVMODE dmColor 2.
- Druckerwahl (Grundlage für Stufe 2c): Einrichtungsdialog mit beiden
  Druckern (Standarddrucker/Bestimmter Drucker), DEVNAMES mit dem
  gewählten Gerät und DN_DEFAULTPRN, Einstellungen je Drucker im
  WIN.INI-Abschnitt `[Gerät,Anschluss]` (ExtDeviceMode DM_UPDATE
  schreibt in den Abschnitt des genannten Geräts); WIN.INI-Vorgaben
  `[devices]`/`[PrinterPorts]` nennen beide Drucker, wenn die Abschnitte
  fehlen.

Geprüft in QEMU: W16TEST 124 OK (neu: CreateDC Farbdrucker mit 8 Farben,
ExtDeviceMode mit Name und dmColor, Rot als Fläche, Orange gerastert,
PCL 5c geschrieben); die Datei mit dem erweiterten Leser
(`/tmp/claude-0/prn/pcl2png.py`, `*r-3U` und V/W-Ebenen) angesehen:
sechs Grundfarben, Orange, Verlauf Rot → Blau in vielen Stufen, Text
schwarz. Reine Programmlogik (Bitmap, Datei), daher ohne 86Box.

### Stufe 2c: Druckerwahl (09.12.2026, 6.6)

- Anschluss je Drucker wie Windows 3.1: `[devices]` Name=ATPCL,LPTn:
  (`dev_port`/`port_of` in print.c); der Standarddrucker samt Anschluss
  aus `[windows] device=`. Die Vorgaben werden bei jedem Druck neu
  gelesen (vorher einmal je GUI-Lauf) – stellt die Systemsteuerung um,
  gilt das beim nächsten Druck.
- Druckereinrichtung: „Standarddrucker (… an LPTn:)“ oder „Bestimmter
  Drucker“ mit beiden Druckern samt Anschluss; die Wahl gilt für den
  Auftrag (DEVNAMES, DEVMODE `dmDeviceName`) und bringt Auflösung und
  Anschluss des gewählten Druckers mit, Einstellungen je Drucker im
  Abschnitt `[Name,LPTn]`. Die Optionsfelder der Vorlage sind
  RADIOBUTTON (nicht AUTO) – setzt jetzt der Dialog selbst (vorher
  ließen sich Hoch/Quer nur per Vorgabe ändern). Der Druckdialog zeigt
  den gewählten Drucker nach „Einrichten…“.
- Systemsteuerung, Seite „Drucker“ (`apps/task_control.c`, Symbol
  CPDRUCK.ICO): Standarddrucker, Liste der eingebauten Drucker mit
  Anschluss (LPT1–3, COM1/2, FILE:), „Als Standarddrucker“ (auch
  Doppelklick); OK schreibt `[devices]`, `[PrinterPorts]` und
  `[windows] device=` wie die Systemsteuerung von Windows 3.1.

Geprüft in QEMU: CONTROL → Drucker → Farbdrucker an LPT2 als Standard →
WIN.INI richtig; mit dieser WIN.INI `W16TEST /P` (neu: ruft nur die
Druckereinrichtung und schreibt DEVNAMES ins Protokoll): Dialog zeigt
„(AT-DOS Farbdrucker an LPT2:)“, Bestimmter Drucker → Laserdrucker,
Querformat → DEVNAMES „AT-DOS Laserdrucker an LPT1:“, Orientation=2 in
`[AT-DOS Laserdrucker,LPT1]`; W16TEST 125 OK (neu: DEVNAMES von
PD_RETURNDEFAULT wie `[windows] device=`). Reine Programmlogik, ohne
86Box.

Nachtrag (24.12.2026, Gesamttest der 6.7): Der eingebaute Standarddrucker
galt nur, solange die WIN.INI keinen Abschnitt `[windows]` hatte. Sobald
die Systemsteuerung dort etwas ablegt (Bildschirmschoner, Maus), war kein
Drucker mehr da: Word „kein Drucker installiert“, Excel „Kann
Druckertreiber nicht laden“. `ini.c` nimmt die Vorgabe für `device=` jetzt
auch dann, solange der Schlüssel fehlt. QEMU, Office 4.3c: Druckdialog mit
„AT-DOS Laserdrucker auf LPT1:“, Druck läuft.

### Stufe 3a: PostScript-Drucker (09.12.2026, 6.6)

Plan des Nutzers (09.12.2026, 90er-Liste): PostScript und Druck-Manager.
Drittes Gerät „AT-DOS PostScript-Drucker“ am Treiber ATPCL (`devn[2]`,
`DEV_PS` in print.c). Gezeichnet wird in dieselbe Seitenbitmap wie beim
Laser- bzw. Farbdrucker; nur die Ausgabe ist PostScript:

- Auftrag nach DSC 3.0 (`%!PS-Adobe-3.0`, `%%Title` aus DOCINFO,
  `%%Pages: (atend)`, `%%BoundingBox`, Language Level 2, Clean7Bit),
  im Setup `setpagedevice` mit PageSize und NumCopies (in `stopped`,
  falls der Drucker es ablehnt). An LPT/COM folgt wie bei PSCRIPT.DRV
  ein Strg+D, in Dateien nicht.
- Je Seite ein Koordinatensystem wie PSCRIPT.DRV: Gerätepunkte, Ursprung
  oben links im bedruckbaren Bereich, y nach unten (quer: `[0 1 1 0 0 0]
  concat`, Seite um 90° gedreht auf hochkantem Papier).
- Einfarbig: `imagemask` (malt nur die schwarzen Punkte), farbig:
  DeviceRGB mit 1 Bit je Kanal aus den C/M/Y-Ebenen von `gdi_rowcmy`
  (Tabelle `spr`, 8 Punkte -> 3 Byte). Daten: RunLengthDecode (ist
  PackBits, `packbits` wird mitbenutzt) unter ASCII85Decode.
- Farbe nur beim PostScript-Drucker wählbar: WIN.INI `Color=1` im
  Abschnitt `[AT-DOS PostScript-Drucker,LPT1]` oder DEVMODE dmColor = 2;
  Vorgabe einfarbig, 300 dpi.
- Escape: GETTECHNOLOGY „PostScript“, QUERYESCSUPPORT meldet zusätzlich
  EPSPRINTING, POSTSCRIPT_DATA, POSTSCRIPT_IGNORE und
  POSTSCRIPT_PASSTHROUGH (4115). PASSTHROUGH/POSTSCRIPT_DATA/
  POSTSCRIPT_PASSTHROUGH schreiben roh in die laufende Seite (vor dem
  Rasterbild – weil `imagemask` Weiß nicht malt, bleibt das sichtbar).
  Text bleibt gerastert; echte PostScript-Schriften wären eine eigene
  Stufe.
- WIN.INI-Vorgaben (`[devices]`, `[PrinterPorts]`) und die Seite
  „Drucker“ der Systemsteuerung nennen den dritten Drucker. Eine
  vorhandene WIN.INI behält ihre Liste; CONTROL → Drucker → OK trägt ihn
  nach.
- Platz: NSLOOKUP von Diskette 3 auf Diskette 4 (GUI.EXE wuchs,
  REGSRV passte nicht mehr).

Geprüft in QEMU (16 MB): W16TEST 139 OK (neu: PostScript einfarbig mit
GETTECHNOLOGY, QUERYESCSUPPORT, PASSTHROUGH eines Kreises, zwei Seiten;
farbig und quer), W16TESTP.PS/W16TESTQ.PS mit Ghostscript 10.02 ohne
Fehler gerendert: Rechteck, Ellipse, Graustufen gerastert, Kreis aus dem
PASSTHROUGH an der richtigen Stelle, sechs Farben, Querformat gedreht,
Seite 2 mit Text. Reine Programmlogik (Datei), daher ohne 86Box.
In 86Box nachgeprüft (10.12.2026): `n386s` (386DX/40, 4 MB,
`lpt1_device = postscript`, Ghostscript 10.02), WIN.INI `[windows]
device=AT-DOS PostScript-Drucker,ATPCL,LPT1:`, Word 6 Strg+P – 86Box
machte über Ghostscript eine PDF (A4, eine Seite), Text „testdruck in
box“ an der richtigen Stelle (`docs/TESTMASCHINEN.md`).

### Stufe 3b: Spooler und Druck-Manager (09.12.2026, 6.6)

Bis hier druckte der Treiber im Aufruf (EndPage wartete auf den
Anschluss). Jetzt wie der Druck-Manager von Windows 3.1:

- Spooler (print.c `spool_open`/`spool_done`): geht ein Auftrag an
  LPTn/COMn (nicht FILE:, keine Ausgabedatei aus DOCINFO), schreibt der
  Treiber ihn nach `\DOS\SYSTEM\SPOOL\~SPLnnnn.TMP` und startet bei EndDoc
  `PRINT.EXE /D:LPTn /N:"Titel" Datei` losgelöst (`fx_detach` in
  gsrv.c, Titel in OEM, aus DOCINFO bzw. STARTDOC). Startet PRINT nicht,
  kopiert der Treiber die Datei selbst an den Anschluss. AbortDoc und
  DeleteDC ohne EndDoc löschen die Spooldatei. Ohne PRINT.EXE oder mit
  `[windows] Spooler=no` wie bisher direkt.
  Korrektur 10.12.2026 (Excel 5 auf LPT1 in 86Box, 386DX/40 4 MB: die
  Spooldatei blieb liegen, gedruckt wurde nichts): DosExecPgm meldet
  bei EXEC_DETACH/EXEC_ASYNC Fehler als EXEC_ERR_* (1..5), `fx_detach`
  und `fx_start` prüften aber mit `FAPI_FAILED` (erst ab FFF0h) – ein
  gescheiterter Start galt als gelungen, der Direktdruck entfiel. Jetzt
  zählt jeder Wert ungleich 0, GUI.LOG nennt den Code („Drucken: PRINT
  nicht gestartet, direkt n“). In 86Box danach bestätigt: Excel druckt
  „Tabelle1“ mit Zelle und Seitenzahl (708 Byte PCL, gerendert
  richtig); GUI.LOG „PRINT nicht gestartet, direkt 0002“ – PRINT
  scheitert mit 4 MB neben Excel an EXEC_ERR_NOMEM, der Direktdruck
  springt ein. Excel und PowerPoint drucken damit beide auf LPT1.
  Behoben 10.12.2026: die nie geladenen LOADONCALL-Codesegmente von Excel
  zählten 6,7 MB als Zusage; sie gelten jetzt als verwerfbar und zählen
  nicht mehr (`docs/SPEICHER.md` „Zusage und verwerfbarer Code“) – PRINT
  startet neben Excel auf 4 MB im Hintergrund (QEMU).
- PRINT (`apps/printq.h`, gemeinsam mit PRINTMAN): Titel hinter `|` in
  der Zeile, angehaltene Anschlüsse in `PRINT.HLD` (`/H:LPT1`,
  `/R:LPT1`), Fortschritt in `PRINT.STA`, Spooldateien werden nach dem
  Druck bzw. beim Entfernen gelöscht (`docs/WERKZEUGE.md`). Ein
  abgebrochener Spool-Auftrag bekommt nicht die Textzeile „Druck
  abgebrochen“ (das wäre mitten in PCL/PostScript).
- PRINTMAN.EXE (`apps/task_printman.c`, FX-Programm der Oberfläche,
  seit 17.12.2026 Diskette 5 (Diskette 4 war voll), Hauptgruppe neuer
  PROGMAN.INI mit CPDRUCK.ICO): je
  Anschluss eine Kopfzeile „Drucker an LPT1: [Druckt|Angehalten|Bereit]“
  (Name: der Standarddrucker aus `[windows] device=` mit „(Standard)“,
  wenn er an diesem Anschluss hängt, sonst der erste aus `[devices]` –
  bis 17.12.2026 immer der erste, der Laserdrucker; der Anschluss des
  Standarddruckers steht immer in der Liste), darunter die Aufträge mit Titel und Größe, beim
  laufenden „n KB von m KB“; Anhalten/Fortsetzen (Anschluss der
  gewählten Zeile), Löschen (mit Rückfrage). Liest jede Sekunde, baut
  die Liste nur bei Änderungen neu und behält die Auswahl.
- Systemsteuerung, Seite „Drucker“: „Druck-Manager verwenden (Spooler)“
  schreibt `[windows] Spooler=yes|no`.

Geprüft in QEMU (`-parallel file:`): W16TEST 141 OK (neu: Auftrag an
LPT1 über den Spooler, EndDoc nach 82 ms zurück), PRINT schrieb die
1.980 Byte PCL an LPT1, Schlange und SPOOL danach leer. Mit `PRINT
/H:LPT1` und einem zweiten Auftrag per `PRINT /N:"…"`: PRINTMAN zeigt
„[Angehalten]“ mit beiden Aufträgen (Titel, 6 KB/2 KB), Löschen
(Maus, Rückfrage Ja) nahm den Spool-Auftrag samt Datei heraus,
Fortsetzen druckte den anderen (5.809 Byte an LPT1), danach „[Bereit]“.
Systemsteuerung: Schalter sichtbar und umschaltbar. Reine
Programmlogik (Dateien, Programmstart), daher ohne 86Box; LPT selbst
ist seit 6.0 in 86Box geprüft.

### Nadeldrucker (26.12.2026, 6.8)

Wunsch des Nutzers (Lücken zu Windows 3.1). `DOTMATRX.PDR`
(`pdr/dotmatrx.c`, Diskette 3) bringt vier Drucker mit:

| Drucker | Befehle | Auflösungen (dpi) |
|---|---|---|
| AT-DOS Epson 24 Nadeln | ESC/P (LQ), `ESC * 39`/`38` | 180, 90 |
| AT-DOS Epson 9 Nadeln | ESC/P (FX), `ESC Z`/`ESC L` | 216, 144, 72 |
| AT-DOS IBM 24 Nadeln | Proprinter X24, `ESC [ g` | 180, 90 |
| AT-DOS IBM 9 Nadeln | Proprinter, `ESC Z`/`ESC L` | 216, 144, 72 |

- Gedruckt wird wie bei den anderen Druckern die fertig gerasterte Seite,
  Text also in der Schrift des Programms und nicht in der des Druckers.
- Neun Nadeln stehen 1/72 Zoll auseinander: 144 dpi braucht zwei, 216 dpi
  drei Durchgänge je Streifen. Waagerecht kommt jeder Punkt auf die
  nächste Spalte des Rasters mit 240 bzw. 120 Punkten je Zoll. Leere
  Streifen und leere Zeilenenden werden übersprungen.
- Papier A4, Letter und Endlos 8 1/2 × 12 Zoll (Seitenlänge über `ESC C`,
  am Seitenende Seitenvorschub). Querformat dreht die GUI, Kopien
  wiederholt sie (Druck-DDI 1.1, `docs/DDI.md`).
- Farbe nur bei Epson mit Farbband: `Color=1` im Abschnitt des Druckers in
  der WIN.INI oder `dmColor`, wie beim PostScript-Drucker.
- Grenzen: Ein Nadelpunkt ist etwa 1/72 Zoll dick, Graustufen laufen bei
  216 und 144 dpi daher fast schwarz zu; für Bilder 72 dpi wählen. 360 dpi
  der jüngeren 24-Nadler gibt es nicht. Breites Papier (Wagen über 8 Zoll)
  wird nicht ausgenutzt.
- Quellen: Epson ESC/P Reference Manual, Programmierhandbücher der
  Proprinter-Nachbauten von Compuprint (SP40, 4247, 4056).

`tools/nadelbild.py [--ibm] [--9] [--roh] DATEI AUSGABE` liest eine Druckdatei
streng (unbekannter Befehl = Fehler) und zeichnet die Seiten Nadelpunkt für
Nadelpunkt als PNG.

Geprüft in QEMU: W16TEST schreibt 13 Testseiten (`NE24_*`, `NE9_*`, `NI24_*`,
`NI9_*.PRN`: jede Auflösung, quer, farbig, zwei Kopien), alle mit
nadelbild.py gelesen und angesehen; W16TEST.PRN, W16TESTC.PRN, W16TESTP.PS
und W16TESTQ.PS Byte für Byte wie vorher; RUNALL 0 ungeklärt;
Systemsteuerung, Druckereinrichtung und Spooler. In 86Box (386DX/40, 4 MB)
an dessen nachgebildeten Epson EX-1000 (9 Nadeln) und ESC/P-2-Drucker (24
Nadeln): Testseiten hoch, quer, farbig und ein zweiseitiger Text aus
Notizen, dazu die Seite des IBM-Druckers mit 9 Nadeln (dieselben
Grafikbefehle). Notizen ist bei zwei Seiten (24 Nadeln,
180 dpi) nach 20–28 s wieder frei, beim Laserdrucker (300 dpi) nach
37–49 s. Die Befehle für IBM mit 24 Nadeln
kennt 86Box nicht, sie sind nur gegen Handbuch und nadelbild.py geprüft.

### Access-Rest (08.12.2026, nach dem Drucken)

- Rasterschriften (MS Sans Serif, Helv, Small Fonts, MS Serif, Tms Rmn,
  Courier): fehlt ihre .FON, nimmt ttf.c `ts_ras` die TrueType-Familie
  (Arial/Times New Roman/Courier New bzw. AT Sans/Serif/Mono) wie der
  Schriftzuordner von Windows. Vorher fiel Text in diesen Schriften auf die
  eingebaute 8×16-Schrift – die Beschriftungen in Access-Formularen waren
  abgeschnitten. Ist die .FON installiert, bleibt die Rasterschrift.
- Knöpfe mit BS_OWNERDRAW (0Bh) schicken WM_DRAWITEM (ODT_BUTTON) ans
  Elternfenster (dlg.c) – die Cue Cards von Access zeichnen ihre großen
  Knöpfe so; vorher leer.
- BitBlt aus einer Speicher-DC (beide MM_TEXT) nimmt nur, was die Bitmap
  hat; außerhalb bleibt das Ziel unverändert wie bei Windows (gdi.c). Die
  Cue Cards kopieren 281×70 Punkte aus einer DC mit einem 16×13-Symbol –
  vorher wurde der Rest schwarz und verdeckte den Text. In QEMU geprüft:
  Willkommensbild mit allen Texten.
- Abfragen laufen: „Artikel und Lieferanten“ als Datenblatt (77 Sätze)
  und in der Entwurfsansicht (Feldlisten mit Beziehung, Raster mit Feld,
  Tabelle, Sortierung, Anzeigen). Die Feldlisten (Klasse `OEcl`, Kind mit
  WS_CAPTION, eigenes WM_NCCALCSIZE) zeichnen ihren kleinen Titel in
  WM_NCPAINT selbst – das bekamen Programmfenster bei uns nie. Jetzt legt
  nc_paint (user.c) Kindfenstern mit Titelleiste und Programmprozedur nach
  dem eigenen Rahmen WM_NCPAINT in die Schlange (Merker `sized` Bit 1, in
  DispatchMessage gelöscht; DefWindowProc tut dabei nichts mehr). Unter dem
  kleineren Titel von Access bleiben ein, zwei Punktzeilen unseres Titels
  stehen. W16TEST danach 96 OK.

### WinG 1.0 (08.12.2026, Upload des Nutzers)

Das WinG-SDK (WING10.EXE, nur im Scratchpad, nicht im Repository) bringt
WING.DLL, WINGDIB.DRV und DVA.386 mit – die braucht es bei uns nicht:
`gui/wing.c` ist ein eingebautes Modul WING (Ordinalzahlen 1001–1010 aus der
Namenstabelle der WING.DLL), der Lader nimmt eingebaute Module vor einer
DLL im Programmverzeichnis. Abgebildet wie bei Wine (nur nachgelesen):
WinGDC = Speicher-DC, WinGBitmap = DIB-Abschnitt (CreateDIBSection),
WinGBitBlt/WinGStretchBlt = BitBlt/StretchBlt, WinGRecommendDIBFormat 8 Bit
oben zuerst. WinGCreateHalftonePalette baut die Halbtonpalette in der
Anordnung von WinG (20 Systemfarben auf 0–9/246–255, Würfel 6×6×6 auf
festen Plätzen, nachgelesen in HTTABLES.C des SDK) – HALFTONE rastert
selbst gegen diese Nummern, mit unserer alten Halbtonpalette kamen falsche
Farben heraus.

Nötig waren dafür:
- DIB-Abschnitte über 64 KB (Puffer in Fenstergröße): Kopf in einem eigenen
  Segment, Bits als Kacheln wie GlobalAlloc (`g_huge`, Abstand 8), Zeilen
  über die Kachelgrenze über einen fernen Zeilenpuffer (`ds_row`/`ds_rowput`).
  SetDIBColorTable/GetDIBColorTable für Abschnitte (vorher Stummel).
- Abgleich Bitmap ↔ Bits: WinG-Programme löschen den Puffer mit GDI und
  schreiben dann selbst hinein. Vorher galt die Bitmap danach als neuer, die
  Bits des Programms gingen verloren (schwarzes oder leeres Bild). Jetzt
  merkt sich `ds_dst` beim ersten GDI-Zeichnen einen Abzug der Bits; `ds_out`
  lässt Punkte stehen, die das Programm seitdem geändert hat. BitBlt aus
  einem gezeichneten Abschnitt gleicht erst ab (Bitmap → Bits → Bitmap).
- INT 31h für Win16-Programme (`dpmi31` in k16x.c: 0000–000C – Selektoren,
  Basis/Grenze/Rechte, Alias, Deskriptor lesen/schreiben). DOGGIE (32-Bit-
  Code aus FAST32 mit CMACRO32) schaltet sein Codesegment mit 000Bh/000Ch
  auf 32 Bit: Kernel SEG_SETDESC erlaubt auf eigenem Codesegment nur das
  D-Bit (acc Bit 14), alles andere muss gleich bleiben.
- CreateDIBitmap/StretchDIBits: Bits über 64 KB als großer Zeiger
  (`dib_rows`), DIB_PAL_COLORS über die in der DC gewählte Palette
  (SelectPalette merkt sie sich jetzt in einer fernen Tabelle), GetObject
  auf eine Palette liefert die Zahl der Einträge (TIMEWING/DibMapToPalette
  verlor sonst alle Punkte).
- Alt+Buchstabe auf einen Befehl der Menüleiste ohne Untermenü löst ihn wie
  Windows sofort aus (TIMEWING „Time All“); MessageBox setzt Tabulatoren um.

Geprüft in QEMU (8 MB, 16 Farben): CUBE dreht sich, DOGGIE zeigt den Hund,
HALFTONE rastert COW2.BMP, TIMEWING misst alle vier Wege (StretchBlt 62/s,
StretchDIBits 19/s, WinGStretchBlt 11/s); W16TEST 96 OK. PALANIM verlangt
256 Farben (Palettenanimation) und meldet das im 16-Farben-Betrieb wie
unter Windows.

Danach (08.12.2026, „Teste es mal“): mit 256 Farben (SYSTEM.INI
`[display] BitsPerPixel=8`) laufen CUBE, DOGGIE, HALFTONE und TIMEWING
(WinGStretchBlt 35–40/s, StretchDIBits 31/s, StretchBlt 100/s – schneller
als mit 16 Farben). PALANIM meldet auch dort „kein Palettengerät“: die
Anzeige hat eine feste 256er-Palette, RC_PALETTE/RealizePalette fehlen
(Palettenverwaltung wie Windows wäre ein eigener Schritt). In 86Box
386DX/40 (4 MB, GD5434) brach DOGGIE mit #GP ab – QEMU prüft keine
Segmentgrenzen: DOGGIE (TBLT.C/FAST32) greift mit 32-Bit-Offsets über den
ersten Selektor auf die ganze Bitmap zu. Jetzt reicht wie bei Windows 3.1
die Grenze jeder Kachel eines großen Blocks (SEG_HUGE) bis zum Blockende
(über 1 MB mit G-Bit); `sel_limit` im Kernel liest 32 Bit und kappt auf
FFFFh (LSL mit 16 Bit gäbe nur das untere Wort), DosFreeSeg zählt solche
Kacheln mit 16 Seiten, SEG_GETDESC und GetSelectorLimit melden die volle
Grenze. Danach DOGGIE in 86Box richtig, QEMU wie vorher, W16TEST 97 OK.
Tempo (10.12.2026, 6.6): `dib_rows` (gdi.c) wandelt Zeilen mit 1/4/8 Bit
je Punkt jetzt direkt in die Zielzeile (`dib_rowfast`: 256 Farben Byte für
Byte, High/True Color über die Tabelle, 16 Farben acht Punkte je Byte in
die vier Ebenen) statt Punkt für Punkt über `bm_put`; `gdi_dibhdr` merkt
die zuletzt umgerechnete Farbtabelle (bis 256 Einträge, ungültig nach
`gdi_dac`) – WinG und StretchDIBits übergeben bei jedem Bild dieselbe.
TIMEWING in QEMU (Bilder/s, verrauscht): 256 Farben StretchDIBits 14,7 ->
41, WinGStretchBlt 29 -> 35 (oben beginnend) bzw. 49 (unten beginnend);
16 Farben StretchDIBits 19 -> 36, WinG 38/42. DOGGIE, HALFTONE, CUBE mit
16 und 256 Farben unverändert.

### Palettenverwaltung (256 Farben)

Wunsch des Nutzers (08.12.2026, „Das und mehr Farben“): `gui/pal.c`
(Modell large wie g16x.c, nichts in DGROUP) – Systempalette wie der
Palettenmanager von Windows 3.x. Fest bleiben 0–15 (Grundfarben, Nummern
im Code) und 255 (Weiß); RealizePalette im Vordergrund gibt die Plätze
16–254 an die Palette (PC_RESERVED/PC_NOCOLLAPSE immer eigener Platz,
sonst zuerst eine gleiche Farbe), PC_EXPLICIT nimmt die Nummer, ist alles
voll, die nächste belegte Farbe; mit `SetSystemPaletteUse(SYSPAL_NOSTATIC)`
1–254. Hintergrund (SelectPalette mit bg) bildet nur ab. Geänderte Plätze
gehen per VioSetPal in den DAC (`gdi_dac`, verwirft auch den Farbspeicher
von rgb2c), dann WM_PALETTECHANGED an die obersten Fenster; beim Aktivieren
bekommt das Fenster WM_QUERYNEWPALETTE. AnimatePalette ändert nur
PC_RESERVED-Einträge und schreibt sie sofort in den DAC. Farben: mit
realisierter Palette sucht rgb2c in der Systempalette (gleiche Farbe auch
auf reservierten Plätzen – WinG setzt die DIB-Farben auf die animierten –,
nächste ohne reservierte), PALETTEINDEX(k) nimmt den Platz von Eintrag k
der Palette des DC (`pal_cur`, gesetzt in tgt). Wird die realisierte
Palette gelöscht oder endet ihr Task, gilt wieder die feste Palette
(SYSPAL_STATIC, alles neu gezeichnet). GetDeviceCaps meldet RC_PALETTE,
SIZEPALETTE 256, NUMRESERVED 20, COLORRES 18 und wie Windows NUMCOLORS 20
(PALANIM baut daraus seine Identitätspalette – mit 256 hatte kein Eintrag
PC_RESERVED); GetSystemPaletteEntries liefert die echte Systempalette.
Geprüft in QEMU (256 Farben): PALANIM animiert (Animation > Palette),
CUBE, DOGGIE, HALFTONE, TIMEWING wie vorher.

Seit 14.12.2026 (Testreihe R_PAL8, Entscheidung des Nutzers) gelten nach
außen die Plätze von Windows 3.1: feste Farben 0–9 und 246–255, freie
10–245, vergeben in dieser Reihenfolge auch im Hintergrund; belegte
Plätze bleiben belegt, bis der Vordergrund sie braucht oder der Task
endet; das Löschen einer Palette zeichnet nichts neu. `pal_w2h`/`pal_h2w`
übersetzen zur Karte (Plätze dort wie oben, dazu die vier
Windows-Zusatzfarben auf 251–254, Grau nur noch 232–250). Einzelheiten
und Abweichungen in `docs/WIN16-TEST.md` „Paletten“.

Seit 31.12.2026 (6.9) sucht `rgb2c` auch ohne realisierte Palette in den vier
Windows-Zusatzfarben (251–254). Vorher wurde das Creme von Windows (255,251,240)
weiß und ein ähnlicher Ton (255,251,232) grau. Gefunden mit „Claude 3.1 for
Windows“ (MIT, nur als Prüfstein), das über COM1 mit einer Gegenstelle spricht:
Bedienung, Senden und Empfangen in QEMU und 86Box (386DX/40 mit 4 MB, P3B-F) ohne
Befund. Korrektur geprüft in QEMU: R_PAL8 0 ungeklärt, R_CTL unverändert, in R_GDI
mit 256 Farben ändert sich nur ein Farbfeld (`Raster.7.f`).

## DGROUP entlastet (08.12.2026, 6.6)

DGROUP von GUI.EXE war voll (FA00h, 192 Byte frei – jede Prüfausgabe
konnte sie sprengen). Die beiden größten Tabellen liegen jetzt in fernen
Datensegmenten (`__far`, eigenes FAR_DATA-Segment je Modul):

- `ww[NWND]` (user.c, 10.368 Byte): alle Zeiger `struct wnd FAR *`
  (gui.h, `wptr()`, rund 240 Stellen in user/dlg/edit/menu/mdi/combo/
  commdlg/user2/gdi/ddeprog/u16x). Zeiger in Felder von `ww` ebenfalls
  fern (`sbp()`, `nc_clip`, `upd`, `w->extra`-Zugriffe).
- `dcv[NDC]` (gdi.c, 6.216 Byte): Zeiger `struct dcs FAR *`.

DGROUP danach B940h (FA00h -> B940h, 16,5 KB frei). Der Code wächst um
rund 6 KB (Zugriffe über ES), GUI.EXE passt deshalb nicht mehr auf
Diskette 3 – REG.EXE liegt jetzt auf Diskette 4.

Geprüft in QEMU (reine Programmlogik, kein 86Box nötig): W16TEST 96 OK,
0 FEHLER; Excel 5 und Word 6 bis zur leeren Mappe bzw. zum leeren
Dokument, PowerPoint 4 bis zur leeren Präsentation (mit der bekannten
Meldung „Unzureichende Systemressourcen“), 8 MB; Programm-Manager mit
Menü, Uhr. Alt+F4 schließt Excel/Word im Testskript nicht – mit der
alten GUI (t5-Abbild) genauso, also kein Rückschritt.

Falle: `__far` gilt je Deklarator (`struct wnd FAR *a, FAR *b`), und ein
Cast auf einen nahen Zeiger (`*(WORD *)(w->extra + 6)`) schneidet ohne
Warnung ab – nach dem Umbau alle Casts in `gui/*.c` auf nahe Zeiger
durchgesehen. Nächste Kandidaten, falls wieder Platz fehlt: `rf` (ttf,
1.988 Byte), `ob` (1.536), `bm` (1.280), `dacb` (768).

## Dialogschrift wie Windows (09.12.2026, 6.6)

Dialoge waren größer als unter Windows und ihre Texte zu breit für die
Felder („Weitere Tips…“, „Öffnen einer vorhandenen Präsentation“ in
PowerPoint abgeschnitten). Ursache: `dlg_from` übersprang `DS_SETFONT`
und rechnete fest mit 8×16 Basiseinheiten und der eingebauten
8×16-Schrift. Jetzt wie Windows 3.1 (nachgelesen in Wine-20020228
`DIALOG_CreateIndirect`, eigener Code):

- Vorlage mit `DS_SETFONT`: Schrift aus Punktgröße und Namen anlegen
  (96 dpi, Gewicht 700 – erst Windows 95 nimmt mit `DS_3DLOOK` die normale),
  Basiseinheiten aus mittlerer Breite und Höhe (`gfx_fbase`), Lage und
  Größe von Dialog und Elementen `x * bux / 4`, `y * buy / 8`; jedes
  Element und die Dialogprozedur bekommen `WM_SETFONT`; die Schrift wird
  mit dem Dialog freigegeben. `MapDialogRect` rechnet mit den Einheiten
  des Dialogs, `GetDialogBaseUnits` bleibt 8×16 (Systemschrift).
  „MS Sans Serif 8“ wird über den Ersatz zu AT Sans (Maße wie Arial):
  7×12 statt 6×13 unter Windows.
- Basiseinheit x seit 17.12.2026 wie Windows 3.1 (KB Q125681, so auch
  Wine `GdiGetCharDimensions`) aus der Breite von „A…Za…z“ / 52,
  gerundet, statt `tmAveCharWidth`: der Wert aus der OS/2-Tabelle ist
  bei echtem Arial Fett (mit Office installiert) nur 5 – die
  Systeminformation aus Word 6 (MSINFO, 330 × 180 Einheiten) war zu
  schmal, Werte und Beschriftungen abgeschnitten (vom Nutzer gemeldet).
  Jetzt 7 bei AT Sans/Arial Fett, passend zur Schrift, die gezeichnet
  wird (die schmalere Rasterschrift MS Sans Serif ergibt unter Windows
  6). Geprüft in QEMU: MSINFO zeigt alle Werte, RUNALL unverändert.
- Lässt sich die Schrift nicht verwirklichen (z. B. „MS Shell Dlg“ der
  eigenen COMMDLG-Vorlagen), bleibt alles wie bisher.
- Steuerelemente nehmen `WM_SETFONT`/`WM_GETFONT` an (`struct wnd`
  Feld `font`, `ctl_font` in dlg.c) und zeichnen damit: Knöpfe,
  Kästchen, Optionsfelder, Gruppenrahmen, statischer Text, Edit-Feld
  (Zeilenhöhe `e->lh`), Liste (Eintragshöhe), Kombinationsfeld (Feldhöhe
  Schrift + 6, gibt die Schrift an Edit und Liste weiter). Ohne Schrift
  wie bisher. Programme, die ihren Elementen selbst eine Schrift setzen,
  bekommen sie jetzt auch zu sehen.
- gdi.c: `dc_ftext`, `gfx_ftextw`, `gfx_fh`, `gfx_fbase` (Schrift 0 =
  eingebaute proportionale).

Geprüft in QEMU: PowerPoint 4 (Tipps, Startdialog), Word 6 (Öffnen,
Extras/Optionen) wie unter Windows ohne abgeschnittene Texte; W16TEST
96 OK, 0 FEHLER; eigene Dialoge (Programm-Manager „Neu“) unverändert.
DGROUP B940h -> B980h. Offen, schon vorher so (mit der GUI von 11af576
gegengeprüft): in Excel 5 erscheint nach Strg+O kein Öffnen-Dialog,
die Statuszeile meldet einen aktiven (behoben, nächster Abschnitt).

## Excel 5: Öffnen-Dialog (09.12.2026, 6.6)

Excel zeigte nach Strg+O keinen Dialog, die Statuszeile meldete aber
schon „Für Hilfe über Dialogeinstellungen …“. Die Aufrufspur (F11 um
Strg+O) zeigte: Excel legt das Dialogfenster an (CreateWindowEx), dann
liefert `CreateRectRgn` 0 – Excel bricht den Aufbau still ab. Grund: die
GDI hatte eine feste Tabelle für 24 Regionen (`NRGN`), und Excel 5 hält
nach dem Start genau 24 Regionen dauerhaft (Prüfausgabe: 24× angelegt,
kein DeleteObject, kein gescheitertes Löschen – kein Leck bei uns).
Windows 3.1 kennt keine solche Grenze (GDI-Heap).

Jetzt 96 Regionen; die Tabelle (`rg_sel`, `RG(i)`) liegt in einem
eigenen Segment, angelegt beim ersten `CreateRectRgn` (als statisches
fernes Feld wuchs GUI.EXE um 14 KB, Setup-Diskette 3 war dann voll),
die Belegung `rgu[]` fern. GUI.EXE wird dadurch 4,7 KB kleiner, DGROUP
B980h -> B970h.

Geprüft in QEMU (8 MB): Excel 5 Strg+O zeigt den Öffnen-Dialog,
Verzeichniswechsel, siebenmal öffnen/abbrechen, VBALISTE.XLS geöffnet;
Word 6 Strg+O unverändert; W16TEST 96 OK, 0 FEHLER.

## Schutzverletzung beendet nur das Programm (09.12.2026, 6.6)

Entscheidung des Nutzers (09.12.2026): statt Win16 gleich in einen eigenen
Prozess zu legen (`docs/GUI-NATIV.md` „Vorgemerkt für 6.99“, Wochen Arbeit,
alle USER/GDI-Exporte mit Zeigerumsetzung über IPC) erst der Absturzschutz
wie in Windows 3.1. Vorher beendete eine Ausnahme in einem Win16-Programm
(oder in GUI-Code, den es mit einem falschen Zeiger aufrief) die ganze
Oberfläche.

- **Selektor 0040h und INT 1Ah** (14.12.2026): ClipStack und WPlany
  (Simtel-Archiv, `docs/WIN16-TEST.md` Teil C) stürzten beim Start mit
  #GP(0040h) ab – ihr Startcode fragt die BIOS-Uhr (INT 1Ah) und lädt den
  Selektor 40h fest. GUI.EXE legt beim Start das Abbild des BIOS-
  Datenbereichs an (`bda_init` in exports.c, dasselbe wie `__0040H`); den
  Befehl bildete bis 6.7 der Kernel nach, seit 6.8 `WIN16.DLL` (nächster
  Punkt). Der
  Takt bei 0040:006C zählt jetzt wie beim BIOS ab Mitternacht (vorher ab
  GUI-Start). INT 1Ah aus Win16-Code (krnl.c `dos_int1`): AH = 0 Takt
  (CX:DX, derselbe Zähler), AH = 2/4 Uhrzeit/Datum in BCD; vorher kam
  INT 1Ah unverändert zurück. Geprüft in QEMU: beide Programme starten,
  Testreihe unverändert (nur die bekannten R_GDI-/R_MF-Reste).
- **#GP-Handler in WIN16.DLL** (6.8, 25.12.2026, `gui/w16gp.c`,
  `gui/w16gpa.asm`; Kernelseite `SEG_GPHND` in `docs/KERNEL.md`): bildet
  nach, was Windows 3.x durchlässt. Selektor 0040h: `MOV Sreg`, `POP Sreg`,
  `LES`/`LDS` mit 16-Bit-Adressen, Ziel ES/DS/FS/GS (nicht mehr SS).
  Ports 70h/71h: ein nachgebildetes CMOS (Uhr, Datum, Speicher unten und
  über 1 MB, Ausstattung; der Rest 0), kein Zugriff mehr auf das echte.
  Neu: `CLI`/`STI` beenden ein Programm nicht mehr, sie tun nichts
  (gefunden mit der neuen Prüfung). Prüfung in `R_KRNL`, Gruppen
  `KERNEL.Bios40` und `KERNEL.Cmos`, Sollwerte aus Windows 3.11.
- **MSINFO: CMOS und INT 11h/12h** (15.12.2026, vom Nutzer gemeldet):
  Word 6 „?“ → Info → „Systeminfo…“ startet MSINFO.EXE, das sofort mit
  „Ausnahme 13 bei …:4F17, Fehlercode 0000“ abbrach. Spur mit
  `qemu -d int` (nur Register, kein Zerlegen): DX = 0070h, AL = 17h –
  MSINFO liest den erweiterten Speicher direkt aus dem CMOS (Ports
  70h/71h), was Windows 3.1 durchlässt; davor fragt es INT 12h (Speicher
  unten), das unbeantwortet zurückkam. Der Kernel bildete IN/OUT auf
  70h/71h für Prozesse mit Win16-INT-Handler nach (bis 6.7, `ne_cmos` in
  neload.c: OUT 70h merkt den Index, IN 71h liest ihn mit CLI am Stück,
  OUT 71h – Schreiben ins CMOS – wird verworfen), GUI.EXE beantwortet
  INT 11h (Ausstattung 0021h) und INT 12h (640) wie 0040:0010/0013.
  Geprüft in QEMU (8 MB: 7168 KB Erweiterungsspeicher) und in 86Box
  asus386 (386DX/40, 4 MB, AHA-154xC: 3072 KB wie im BIOS).
- **DOS-Version für Win16-Programme** (30.12.2026, vom Nutzer gemeldet):
  MSINFO zeigte „MS-DOS Version: 6.0“, die DOS-Box meldet 6.22
  (`docs/DOSKERN.md`). `GetVersion` (oberes Wort 0616h) und INT 21h
  AH=30h/AX=3306h (1606h) in `gui/krnl.c` melden jetzt ebenfalls 6.22, wie
  Windows 3.1 auf MS-DOS 6.22. Geprüft in QEMU: MSINFO zeigt 6.22, `R_KRNL`
  0 ungeklärt.
- **LoadResource über 64 KB** (14.12.2026): das Setup von Yeah Write 1.5
  (Simtel-Archiv, `docs/WIN16-TEST.md` Teil C) trägt sein Archiv als
  Ressource mit 806 KB; LoadResource lieferte über 64 KB 0, das Setup
  meldete trotzdem „Installation Complete“ und kopierte nichts.
  `w16_res_load` legt solche Ressourcen jetzt wie Windows 3.1 als großen
  Block an (`g_huge`, Selektorkette im Abstand 8) und liest sie in
  32-KB-Stücken; FreeResource gibt ihn mit `g_hfree` frei. Geprüft in
  QEMU: Setup installiert 36 Dateien nach C:\YW, Yeah Write startet
  (Registrierungsdialog); Testreihe unverändert.
- **Farbrotation mit Hintergrundpalette** (14.12.2026, Winfract 18.21 mit
  256 Farben): Winfract wählt seine Palette zum Rotieren mit
  SelectPalette(…, TRUE) als Hintergrund, realisiert sie und ruft dann
  AnimatePalette. `pal_realize` bildete im Hintergrund jeden Eintrag auf
  die nächste nicht reservierte Farbe ab – die PC_RESERVED-Einträge
  landeten auf den festen Farben, AnimatePalette schrieb nichts in den DAC
  und das Bild wurde beim nächsten Zeichnen grau. Hält die Palette die
  Systempalette schon (zuletzt im Vordergrund realisiert), behalten ihre
  reservierten Einträge jetzt ihre Plätze wie unter Windows. Geprüft in
  QEMU: Farben rotieren; Testreihe unverändert.
- **Schrift im DC vor WM_DRAWITEM** (14.12.2026, ACDSee 2.1): wie Windows
  wählt die Liste (und das Feld des Kombinationsfelds) mit eigener
  Zeichnung ihre Schrift aus WM_SETFONT in den DC, bevor sie WM_DRAWITEM
  schickt. ACDSee misst die Spaltenbreiten der Dateiliste mit dieser
  Schrift und zeichnet ohne eigenes SelectObject – vorher in der
  Systemschrift, Name, Größe und Datum überlappten. Geprüft in QEMU
  (256 Farben): Spalten stehen sauber; Testreihe unverändert.
- **Delphi-TMemo mit eigenem Datenblock** (14.12.2026, Setup von PM16 1.8,
  Delphi 1): Delphi gibt mehrzeiligen Eingabefeldern einen eigenen
  GlobalAlloc-Block und reicht ihn CreateWindowEx als hInstance. Zwei
  Folgen: (1) `find_class` fand die mit HInstance angelegte Klasse TMemo
  nicht („Klasse fehlt: TMemo“, EReadError) – ein hInstance, das zu keinem
  Modul gehört, gilt jetzt wie unter Windows (GetExePtr) als die laufende
  Task. (2) Rückrufe in Code außerhalb der Module (Delphis
  MakeObjectInstance-Thunks) bekamen das hInstance des Fensters als DS;
  Delphi gibt den Block im WM_NCDESTROY frei, das POP DS am Ende der
  Fensterprozedur lief auf den freien Selektor (#GP). `ds_of_code` nimmt
  dann wie Windows das Datensegment der Task. Geprüft in QEMU: Setup
  installiert nach C:\PMOTION und zeigt die Liesmich-Datei; Testreihe
  unverändert.
- **Minimierte Fenster beim ersten Zeigen** (14.12.2026, Calmira II 3.0,
  Delphi 1): Das erste WM_SIZE nach ShowWindow trug immer SIZE_RESTORED,
  auch bei SW_SHOWMINNOACTIVE. Delphi setzt daraus WindowState auf
  wsNormal und ruft gleich ShowWindow(SW_SHOWNORMAL) nach – das schickte
  den Verknüpfungssymbolen von Calmira WM_QUERYOPEN, und Calmira startete
  jedes Ziel (dosprmpt.pif, explorer.exe). Jetzt SIZE_MINIMIZED bzw.
  SIZE_MAXIMIZED wie Windows. Außerdem wertet das Wiederherstellen die
  Antwort auf WM_QUERYOPEN aus (0: bleibt minimiert, in WfW 3.11
  gemessen), DefWindowProc antwortet 1. Geprüft in QEMU: Calmira startet
  ohne Fremdprogramme, Testreihe unverändert (41), Notepad gleich.
- **Desktop-Fenster** (14.12.2026, WNeko 1.03, das als Symbol gestartet
  auf dem Desktop läuft): GetDesktopWindow lieferte 0, WNeko las
  GWL_WNDPROC = 0 und beendete sich. Jetzt ein eigener Griff hinter den
  Plätzen von `ww[]` (`desktop` in user.c), gemessen gegen WfW 3.11:
  IsWindow/IsWindowVisible ja, GetParent 0, Klasse „#32769“, GCW_ATOM
  8001h, GWL_WNDPROC = DefWindowProc (SetWindowLong merkt einen neuen
  Wert, aufgerufen wird er nicht), GWL_STYLE 96000000h (angenommen).
  `wptr()` gibt für ihn 0 – alles, was 0 als Bildschirm nimmt (GetDC,
  GetWindowRect, GetWindow GW_CHILD, CreateWindow mit ihm als Eltern),
  bleibt so; InvalidateRect/RedrawWindow auf ihn zeichnen nur den
  Hintergrund neu, GetShellWindow bleibt 0. Dazu zwei GDI-Fehler, die
  WNeko zeigte: ScrollDC in einer Speicher-DC tat nichts (jetzt über eine
  Zwischenbitmap, Ziel = Quelle verschoben im Clip – angenommen, nicht
  gemessen; Bildschirm-DCs wie bisher), und ein ungestrecktes StretchBlt
  aus einer Speicher-DC zeichnete außerhalb der Bitmap schwarz (jetzt wie
  BitBlt). Geprüft in QEMU: die Katze folgt der Maus ohne Spur;
  Testreihe unverändert (41), Notepad gleich, Calmira wie vorher.
- **Kernel** (neload.c): FAPI_SEGCTL `SEG_XCPTHND` (12), DS:DX = `struct
  fapi_xcpt_reg` (Handler CS:IP, eigener Stapel SS:SP), Ablage im
  Taskbereich (`TXCPT`, TD_CS+40). Ausnahmen aus Ring 3 laufen über
  `dpmi_trap` -> `ne_r3int`; was bisher mit 1 (beenden) zurückkam, geht an
  `ne_r3x`: bei #PF zuerst `swap_pf` (sonst fing der Handler jedes
  Einlagern ab – erster Versuch: GUI beim Start „Ausnahme 14“), dann auf
  den Stapel des Handlers `struct fapi_xcpt_info` (Vektor, Fehlercode,
  CS:IP, FLAGS, SS:SP, DS, ES, Thread, CR2; seit 6.8 auch EIP/ESP und alle
  Register ungekürzt, für `docs/WIN32S.md`) und dorthin springen. Danach
  ist der Handler aus – er setzt ihn neu. `ne_hreset` (Fernaufruf aus
  `task_end`, statt der zwei Zuweisungen im vollen `_TEXT`) räumt alle
  drei Handler des Platzes ab, der Taskbereich wird nicht genullt.
- **GUI**: `xcpt_entry` (gcrt.asm) auf eigenem 4-KB-Stapel ruft
  `gui_xcpt` (krnl.c): läuft eine Win16-Task bzw. der Vertreter eines
  FX-Kunden (`cur_task >= 0`) im Hauptthread, wird nur sie beendet
  (`task_exit(t, 0xFF)`, NFY_EXITTASK mit FFh), `gdi_xreset` (nicht mehr
  busy, Register neu), Handler neu gesetzt; die Hauptschleife räumt auf
  und zeigt „Anwendungsfehler“ (MessageBox mit Symbol, systemmodal wie
  bei Windows 3.1). Ausnahmen in der Hauptschleife selbst oder im
  Tonthread beenden die GUI wie bisher, Text ins GUI.LOG und auf den
  Bildschirm.
- Nebenbei: der Umbruch der MessageBox rechnete ohne den Platz des
  Symbols – lange Zeilen ragten rechts aus der Box.

Geprüft: W16TEST startet sich mit `/F` (lädt den Kernelselektor 10h in
ES – QEMU prüft Zugriffe über den Nullselektor nicht, ein Schreiben nach
0000:0000 lief dort durch), Meldung erscheint, nach Eingabe läuft W16TEST
weiter und sieht NFY_EXITTASK mit FFh – QEMU und 86Box asus386
(ET4000/W32i) je 108 OK, 0 Fehler, Meldung im Bild geprüft.

## RLE-DIBs ohne 64-KB-Grenze, SetDIBits in Bändern (09.12.2026, 6.6)

- **RLE**: `dib_unrle` entpackte BI_RLE8/BI_RLE4 in ein Segment – über
  65.520 Byte ungepackt (z. B. 640x120 in 256 Farben) scheiterte
  CreateDIBitmap und damit auch StretchDIBits/SetDIBits. Jetzt entpackt
  `dib_rlebm` (gdi.c) zeilenweise in einen Zeilenpuffer und gibt jede
  fertige Zeile über `dib_rows` an die Bitmap; Sprünge (00 02 dx dy) und
  Zeilenende lassen übersprungene Punkte auf Farbe 0 wie unter Windows.
  Die Quelle wird weiter nur bis zur Segmentgrenze gelesen (LSL), bei
  großen Blöcken weiter in der nächsten Kachel (Selektor + 8).
- **SetDIBits** las immer die volle Höhe aus dem Kopf, auch wenn das
  Programm nur ein Band (`start`, `n` Zeilen) übergibt – über das Ende
  des Puffers hinaus. Jetzt wie SetDIBitsToDevice: Kopf mit Höhe `n`
  kopieren, an Zeile `Höhe - start - n` (von oben) einsetzen. RLE immer
  ganz (Windows kennt dort keine Bänder).
- **SetDIBitsToDevice** gab bei Bändern den Kopf-Puffer nicht frei und
  lieferte keinen Rückgabewert; RLE geht dort jetzt ebenfalls ganz.
- W16TEST `t_rle`: RLE8 640x120 (Läufe, Rohwerte, Sprung), StretchDIBits
  RLE8 verkleinert, RLE4 mit Wechselfarben und Rohwerten, SetDIBits mit
  Band. Achtung beim Prüfen: CreateCompatibleBitmap auf einen frischen
  Speicher-DC ist wie unter Windows einfarbig – erst ein Bildschirm-DC
  liefert eine farbige Bitmap.

Geprüft in QEMU (8 MB): W16TEST 115 OK, 0 FEHLER (die Meldung der
Instanz mit `/F` per Eingabe bestätigt); Excel 5 startet mit allen
Symbolleistenbildern (RLE4-Ressourcen). Reine Programmlogik, kein
86Box-Lauf.

## PowerPoint 4: „Unzureichende Systemressourcen“ – Stand (09.12.2026)

Die Meldung kommt weiter nach jeder neuen leeren Präsentation (auch mit
anderem AutoLayout und nach Abbrechen von „Neue Folie“), nicht beim
Öffnen einer vorhandenen. PowerPoint zeigt sie im Leerlauf (Fenster-
rundgang, IsWindowVisible/IsWindowEnabled, dann LoadString 151 Zeichen);
gesetzt wird der Merker vorher. Ausgeschlossen (Spur und gezielte
Prüfausgaben): fehlende Importe, Rückgabe 0 bei Erzeugen von Stiften,
Pinseln, Schriften, Bitmaps, Regionen und DCs, GlobalAlloc/LocalAlloc,
SetTimer, Catch/Throw (PowerPoint wirft nicht), die Treiberaufrufe
ExtDeviceMode/DeviceCapabilities über GetProcAddress (Größe und DM_COPY,
DEVMODE vollständig), GetTextMetrics der Folienschriften (Times New Roman
auf dem Drucker-IC, -183 bis -11 Punkte, Werte stimmig), SelectClipRgn
mit SIMPLEREGION bei NULL (Versuch, ohne Wirkung). GetFreeSystemResources
fragt PowerPoint nur einmal beim Start (80 %). Nicht sichtbar in der Spur
sind die Aufrufe über Zeiger aus GetProcAddress und KERNEL 91/102/55/56;
Dateizugriffe über INT 21h gibt es kaum. Nächste Idee: Leerlauf-Check
gegen Windows 3.1 in 86Box vergleichen (gleiche Folge von Aufrufen,
Unterschiede in Rückgaben).

Weiter eingegrenzt (09.12.2026, zweiter Anlauf, QEMU 8 MB):
- Die Meldung ist Text 2568 aus POWERPNT.DLL (Stringtabelle gelesen,
  nicht zerlegt); Nachbarn sind andere Ressourcen- und Schriftmeldungen
  (2397 Bildschirmpräsentation, 2569 Schriften nicht auf dem Drucker).
- Sie kommt auch mit dem leeren AutoLayout (kein Text, keine
  Platzhalter) – Schriften scheiden damit aus.
- Spur mit Stapel ausgewertet (jede Rückgabe ihrem Aufruf zugeordnet,
  nur Catch/Throw ohne Rückgabe): kein Erzeugen oder Zeichnen liefert 0
  (BitBlt, PatBlt, LineTo, Rectangle, ExtTextOut, SelectObject,
  Create*, DeleteObject/DC, ReleaseDC, FillRect, DrawText, Load*);
  verbleibende Nullen sind alte Werte (SetTextColor, SetWindowOrg,
  MoveTo …) oder Funktionen ohne Rückgabe.
- `GetDriveType` liefert in der Spur immer 0: PowerPoint fragt nur D:
  bis Z: ab, die es nicht gibt – richtig (W16TEST prüft jetzt C:/A:/Z:).
- `GetDesktopWindow` ist 0; `GetWindowRect(0)`/`GetClientRect(0)`
  liefern die Bildschirmgröße wie Windows – kein Unterschied.
- Versuche ohne Wirkung (zurückgenommen): RASTERCAPS des Bildschirms mit
  RC_GDI20_OUTPUT/DIBTODEV/STRETCHBLT/STRETCHDIB, GetFreeSystemResources
  95 statt 80 %.
- Escapes: GETTECHNOLOGY (20) auf dem Bildschirm-IC beim Start (0 wie
  ein Bildschirmtreiber), auf dem Drucker-IC QUERYESCSUPPORT,
  GETPHYSPAGESIZE, GETTECHNOLOGY – alle 1; ExtDeviceMode mit 0 und
  DM_OUT_BUFFER.
- Nebenbefund OLE2, aufgeklärt: Die drei Aufrufe nach `GetMenu` sind
  nicht `IsWindow` (USER 47), sondern USER 25 `GetProp` – OLE2 (Eintrag
  41) fragt seine Eigenschaft am Rahmenfenster und dessen Eltern ab, die
  noch niemand gesetzt hat. Rückgabe 0 ist richtig, kein Fehler.
- Nebenbefund Musterpinsel: erledigt (nächster Abschnitt); die Meldung
  bleibt auch mit echten Mustern.

Dritter Anlauf (09.12.2026, QEMU 8 MB, Spur GUITRACE=2):
- Auslöser ist der Tipps-Dialog: Variante C (`TipOfDay=0`,
  `StartupDialog=0`, sonst gleicher Ablauf mit neuer Präsentation und
  Esc in „Neue Folie“) zeigt keine Meldung, Variante B (Tipps an) zeigt sie.
- Die Meldung kommt beim ersten Leerlauf-Durchlauf nach dem Dialog
  (`GetTickCount`, `GetWindow`, `GetClassName`, `GetWindowLong`,
  `IsWindowVisible`, `IsWindow`, `IsWindowEnabled`, dann `LoadString`
  2568); die späteren Durchläufe sind gleich, PowerPoint entscheidet
  also nach einem vorher gesetzten Merker.
- Wo der Merker nicht liegt (Speicherabzüge B gegen C zum Prüfzeitpunkt):
  statischer Teil von DS (0CC7, bis 6400h, bytegleich), die vom Leerlauf
  gelesene Fensterstruktur (0CD7:D70C, nur Zeiger verschieden), Segment
  0687. Offen: die global belegten Blöcke (GlobalAlloc).
- Rückgabewerte, die nur in B vorkommen, sind Erfolgswerte
  (WritePrivateProfileString, CheckDlgButton, DrawFocusRect,
  StretchBlt …); kein Aufruf liefert nur mit Tipps 0 oder FFFF.
- Ebenfalls ohne Wirkung: `GetFreeSystemResources` (in B und C gerufen),
  `IntersectClipRect` = NULLREGION (Wine ebenso), alter fester
  Rückgabewert 2 von `ExcludeUpdateRgn`, ungültiger Bereich der
  Statusleiste (Muster auch in C).
- Wie Windows korrigiert (beheben die Meldung allein nicht):
  `GetUpdateRect` – unsichtbares Fenster (auch über einen Elternteil) hat
  keinen ungültigen Bereich; `GetUpdateRgn` – leeres Rechteck ergibt
  NULLREGION; `ExcludeUpdateRgn` echt (ungültigen Bereich aus der
  Beschneidung nehmen, Art des Rests) statt fest 2.

Vierter Anlauf (09.12.2026, QEMU 8 MB): globale Blöcke verglichen –
alle Datensegmente der LDT zum Prüfzeitpunkt als Abzug, B gegen C,
Blöcke nach Länge und Inhalt zugeordnet (die Selektoren sind ab einer
Stelle um 10h verschoben).
- Gleiche Blockstruktur (269 Blöcke, gleiche Längen); die Unterschiede
  sind verschobene Selektoren, um 28h verschobene nahe Zeiger und
  Stapelreste, die von Lauf zu Lauf wechseln. Kein Block mit einem
  Merker, der nur in B gesetzt ist.
- Gegentests (Wert in B kurz vor der Prüfung umgesetzt bzw. Funktion
  abgeschaltet), Meldung blieb jedes Mal: Dialogzähler 0CBF:7872h
  (B 2, C 1 – zählt angezeigte Dialoge), 0CBF:888Ch, 0CBF:3502h,
  `StretchBlt` (Glühbirne im Tipps-Dialog), `WritePrivateProfileString`
  (Tippnummer in POWERPNT.INI).
- Kein GDI-Aufruf liefert in B oder C einen Fehler (Erzeugen, Auswählen,
  Zeichnen, Beschneidung); `GetFreeSystemResources` gibt in beiden 80.
  Das Zeichnen der Folie fragt zwischen den Stücken `PeekMessage` (in B
  ohne Treffer, also nicht unterbrochen).
- Schließen der Tipps mit OK statt Esc ändert nichts.
Offen bleibt damit, welcher Zustand die Meldung auslöst; ohne die
Programmlogik zu zerlegen (Regel) bleibt der Vergleich mit einem echten
Windows 3.1 in 86Box (gleicher Ablauf, Spur der Rückgabewerte).

Gegenlauf (10.12.2026):
- **Echtes Windows 3.1 in 86Box** (asus386, 386DX/40, 16 MB, MS-DOS +
  Windows 3.1 + Office 4.3 aus dem Abbild des Nutzers; POWERPNT.INI wie
  im QEMU-Test: `TipOfDay=1`, `StartupDialog=0`, `AppMaxState=1`):
  Tipps → Esc, „Neue Folie“ → Esc ergibt die Folie (Titel + Aufzählung)
  **ohne Meldung**; Symbolleiste zeigt „Times New Roman“, „24“, „57%“.
  Die Meldung ist also ein Fehler unseres Teilsystems.
- **Wine 9.0** (wine32, `+relay`) taugt nicht als Maßstab: PowerPoint
  startet mit Tipps und „Neue Folie“, das Folienfenster bleibt aber leer
  (bzw. winzig), die Folie wird nie gezeichnet.
- Bei uns ohne Tipps (Variante C) sind Schriftart, Größe, Zoom und
  „Folie 1“ gesetzt wie unter Windows; in B bleiben sie leer.
- Ausgeschlossen: Aktivierung des MDI-Kinds (`m->act` bleibt das Kind,
  nichts wird zerstört, `GetFocus` in B und C gleich), Uhr
  (`GetTickCount` testweise zehnmal langsamer: Meldung bleibt).
  Die Dialoge sind nicht modal (`CreateDialogParam`, eigene Schleife mit
  `IsDialogMessage`, `DestroyWindow`).

Lösung (10.12.2026, QEMU 8 MB):
- Der Merker ist ein Byte in einem Datensegment von PowerPoint (in der
  Spur 0CBF:1ED0): Abzug beim **ersten** `IsWindowVisible` des
  Prüfmusters statt danach – PowerPoint löscht den Merker, bevor es
  `LoadString` ruft, daher fanden die früheren Abzüge (beim Aufruf nach
  `IsWindowEnabled`) nichts. B 01, C 00; in B testweise auf 0 gesetzt:
  keine Meldung.
- Wann er gesetzt wird: bei jedem Aufruf der Spur das Byte gelesen und
  Wechsel protokolliert. In C nie, in B zuerst beim Zeichnen im
  Tipps-Dialog, direkt nach `SendMessage(Dialog, WM_GETFONT)` (über die
  Unterklassen von PowerPoint/CTL3D bis zu unserer Dialogprozedur).
  Danach setzt PowerPoint ihn bei jedem weiteren Zeichnen wieder
  (Vorschauen in „Neue Folie“, Folie) und zeigt die Meldung im Leerlauf.
- Ursache: Unsere Dialogprozedur (`dlg_core`, gui/dlg.c) kannte
  `WM_GETFONT` nicht, DefWindowProc gab 0 zurück. Windows' DefDlgProc
  liefert die Schrift der Vorlage (DS_SETFONT; 0 nur bei der
  Systemschrift). Jetzt gibt `dlg_core` `w->font` zurück. Die Meldung ist
  weg, der Tipps-Dialog zeichnet seinen Text in „MS Sans Serif“; Schrift-
  und Größenfeld der Symbolleiste sind gleich nach „Neue Folie“ gesetzt.
- Nebenbei wie Windows korrigiert: `IsWindowVisible` prüft WS_VISIBLE die
  ganze Elternkette hinauf (vorher nur das Fenster selbst; PowerPoint
  fragt die Kinder des noch versteckten Folienfensters ab, Wine liefert
  dort 0).
- Weitere Unterschiede zu Wine, ohne Einfluss auf die Meldung:
  `Escape(GETTECHNOLOGY)` auf einem Metadatei-DC (wir 1, Wine 0),
  `GetDesktopWindow` (wir 0, Wine ein echtes Fenster), Wine ohne Drucker
  (PowerPoint formatiert dann nach dem Bildschirm; bei uns ohne Drucker
  getestet: Meldung blieb, also nicht die Ursache).
- Nachgezogen (10.12.2026): `GetWindow(GetDesktopWindow(), GW_CHILD)`
  liefert wie Windows das oberste Hauptfenster (vorher 0). Ein echtes
  Desktop-Fenster bleibt aus – alle Wege mit Fenster 0 (GetWindowRect,
  GetDC, Koordinaten umrechnen) verhalten sich schon wie Windows.
  GETTECHNOLOGY auf einem Metadatei-DC bleibt 1: Windows 3.1 reicht das
  Escape in die Metadatei durch, Wines 0 ist kein Beleg.
- Wine 9.0 als Vergleich taugt doch: mit den echten OLE2-DLLs
  (`WINEDLLOVERRIDES=compobj.dll16,ole2.dll16,storage.dll16,
  ole2disp.dll16,ole2nls.dll16,typelib.dll16=n` – ohne `.dll16` griff
  es nicht; Wines eigenes COMPOBJ stürzt in CoGetMalloc16 ab) zeichnet
  PowerPoint die Folie, `+relay` liefert Aufrufe mit Argumenten und
  Rückgaben zum Vergleich.

## Musterpinsel 8×8 (09.12.2026, 6.6)

`CreatePatternBrush`, `CreateDIBPatternBrush` und `CreateHatchBrush`
zeichnen jetzt das echte 8×8-Muster statt einer Mischfarbe. Die Punkte
liegen je Pinsel in einem fernen Segment (48 Plätze zu 64 COLORREF,
`pb_sel`, angelegt beim ersten Bedarf – DGROUP bleibt B9E0h); der Platz
+ 1 steht in `gobj.width`, `gobj.color` bleibt die Mischfarbe für Wege,
die weiter einfarbig füllen (Stifte, Text). Arten: Farbe (DIB 1/4/8/24
Bit, DIB_RGB_COLORS und DIB_PAL_COLORS, Farbbitmap), einfarbige Bitmap
(0 = Text-, 1 = Hintergrundfarbe des DC, beim Zeichnen gelesen), Schraffur
HS_HORIZONTAL..HS_DIAGCROSS (Pinselfarbe auf Hintergrund, bei TRANSPARENT
nur die Linien). DIB-Zeilen von unten, kleinere Muster wiederholt.

`patfill` füllt je Zielformat: Ebenen (16 Farben, einfarbig, auch direkt
im Bildspeicher über `plsel`) ein Byte je Ebene und Zeile, am
Bildschirm-x ausgerichtet; 8/16/32 Bit je Punkt. Das Muster hängt am
Ursprung des DC plus `SetBrushOrg` (jetzt echt, `GetBrushOrgEx` dazu).
Genutzt von FillRect/FillRgn, PatBlt, BitBlt ohne Quelle, Rectangle,
Ellipse, Polygon. `CreateBrushIndirect` leitet BS_HATCHED, BS_PATTERN und
BS_DIBPATTERN weiter, `GetObject` meldet den Stil (2/3/5, Schraffur in
lbHatch).

PatBlt kannte bisher nur PATCOPY, PATINVERT, BLACKNESS, WHITENESS und
DSTINVERT – jede andere ROP füllte einfach mit der Pinselfarbe. PowerPoint
zeichnet die Platzhalterrahmen mit zwei DIB-Mustern über DPa (A000C9h) und
DPo (FA0089h); die übrigen ROPs laufen jetzt über den allgemeinen Weg von
BitBlt (`blt_i`), mit Musterpinsel über `patfill` mit der ROP3. Die
Rahmen erscheinen gepunktet wie unter Windows (das zweite Muster
PowerPoints ist kein reines Schachbrett – drei Punkte je acht sind echt).

Prüfung: W16TEST `t_pat` (Schachbrett-DIB, GetObject, DPa/DPo,
SetBrushOrg, Bildschirm-DC, einfarbige Bitmap, Schraffur) – QEMU und
86Box n386 (386DX/40, 4 MB, Direktzeichnen) je 134 OK, 0 Fehler (mit
PostScript-Stand in QEMU 146 OK);
PowerPoint 4 in QEMU (gepunktete Rahmen). Hinweis für 86Box-Läufe von
W16TEST: der Dialog „Anwendungsfehler“ von t_fault (`W16TEST /F`,
gewollt) will ein Enter, sonst wartet der Test.

## InvalidateRect und Kindfenster wie Windows (09.12.2026, 6.6)

`InvalidateRect(Eltern, Rechteck)` machte bisher alle Kinder ganz
ungültig (samt Rahmen), egal wo das Rechteck lag. Jetzt wie Windows für
Eltern ohne WS_CLIPCHILDREN: nur Kinder, die das Rechteck schneiden, nur
der geschnittene Teil; den Rahmen nur, wenn das Rechteck über ihren
Client hinausreicht. Ohne Rechteck (NULL) bleibt es bei allem. Anlass:
die Leerlauflast mit offenem Task-Manager (`docs/GUI-NATIV.md`,
„Leerlauflast mit offenem Task-Manager“). QEMU: W16TEST 115 OK, Excel 5
bis zum leeren Arbeitsblatt; 86Box asus386: TASKMGR, PROGMAN.

## Schriftauswahl mit der Maus in Word 6 und Excel 5 (11.12.2026, 6.6)

Vom Nutzer gemeldet: in Word lässt sich die Schrift nicht mit der Maus
ändern, in Excel geht die Klappliste der Symbolleiste gar nicht auf.
Excel 5 baut seine Klappfelder (Klasse XLCOMBO) selbst: Edit + ListBox,
die Liste als Kind angelegt und mit `SetParent(NULL)` herausgelöst; beim
Klick füllt Excel sie, legt sie mit MoveWindow/SetWindowPos(HWND_TOP)
nach vorn, zeigt sie und hält die Maus (SetCapture).

- `SetWindowPos`: Fenster ohne Eltern mit HWND_TOP/HWND_TOPMOST kommen
  nach vorn, ohne aktiviert zu werden (die Liste lag unter dem
  Hauptfenster).
- ListBox (gui/dlg.c): merkt den Elternteil beim Anlegen (`lb.par`);
  ohne Eltern und Besitzer gehen WM_DRAWITEM/WM_MEASUREITEM und die
  LBN-Meldungen dorthin wie unter Windows 3.1 (die Schriftliste blieb
  sonst weiß).
- Kind des Desktops: unter Windows bleibt ein Kindfenster nach
  `SetParent(NULL)` ein Kind des Desktops und wird nie aktiv. SetParent
  merkt das (`sized` Bit 7, `DESK_KID`), `activate()` lässt solche
  Fenster aus – vorher nahm die Liste beim Anzeigen und Anklicken dem
  Hauptfenster die Aktivierung.
- Kein Fokus beim Klick für Win16-Programme: die GUI setzte den Fokus
  beim Klick auf ein Kindfenster selbst und postete WM_KILLFOCUS/
  WM_SETFOCUS – die kamen bei Excel erst nach seinem eigenen SetFocus
  an. Wie Windows holen sich die Steuerelemente den Fokus jetzt selbst
  in WM_LBUTTONDOWN (Knöpfe, Felder, Listen, Kombinationsfelder tun es
  bei uns auch); für eigene Programme der GUI und FX-Programme bleibt es
  wie bisher. Die Spur zeigt jetzt dieselbe Folge wie unter Windows:
  Tabelle → Feld → Liste → Tabelle, jeweils synchron.
- WH_KEYBOARD (Excel meldet ihn beim Start an, dazu WH_MSGFILTER):
  GetMessage/PeekMessage rufen den Haken für WM_KEYDOWN/KEYUP/SYSKEY*
  (HC_ACTION beim Entnehmen, HC_NOREMOVE beim Nachsehen; nicht 0 =
  verwerfen).

Geprüft in QEMU (8 MB): Word 6 – Schriftliste mit der Maus öffnen,
„Courier New“ anklicken, danach tippen: Text steht in Courier New im
Dokument. Excel 5 – Liste geht auf, zeigt die Schriften, die Auswahl
wird auf die Zelle angewendet; Zelle anklicken und tippen ohne vorheriges
Aufklappen geht wie bisher. **Offen:** nach der Auswahl mit der Maus nimmt
Excel keine Tasten mehr an (die Statuszeile bleibt bei „Ändert die
Schriftart der Markierung.“, Excel reicht die Tasten an DefWindowProc
weiter), obwohl Fokus und Aktivierung jetzt stimmen; ebenso nach Eingabe
im Feld mit Enter. Den Zustand führt Excel intern, die Spur zeigt keinen
API-Aufruf, an dem es hängt.

Weiter verfolgt (12.12.2026, Excel noch nicht behoben – „123“ nach
Schriftfeld und Zellklick kommt nicht an, Schließen endet in der
Schutzverletzung 0A9F:17BE). Vergleich mit Windows 3.1 (Standardmodus
in der AT-DOS-Box, gdb-Haltepunkte auf Excels Fensterprozeduren und auf
das Excel-Wort DS:52D8) und unserer Vollspur (F11):

- Edit-Feld: Excel legt das Feld seines XLCOMBO mit Stil 0380h an, darin
  0200h (`ES_COMBOBOX`, internes Bit der Kombinationsfelder). R_USER
  „USER.Edit“ misst in Windows 3.1: WM_SETTEXT meldet EN_UPDATE/
  EN_CHANGE bei einzeiligen Feldern immer (unsichtbar, gesperrt, ohne
  Neuzeichnen, gleicher Text, Geschwister mit ID 1000), bei mehrzeiligen
  und bei ES_COMBOBOX nie; EM_REPLACESEL meldet auch dort. `edit.c`
  macht es jetzt so – vorher meldete Excel bei jedem Füllen der Leiste
  CBN_EDITUPDATE/CBN_EDITCHANGE, die es in Windows nicht gibt. Unsere
  Folge beim Klick ins Schriftfeld gleicht jetzt der von Windows.
- GetAsyncKeyState: Bit 0 („seit der letzten Frage gedrückt“) für die
  Maustasten wie in Windows; Excel fragt so während des Aufzählens der
  Schriften nach dem Klick.
- ReleaseCapture schiebt wie Windows 3.1 eine Mausbewegung ohne Bewegung
  nach (WM_SETCURSOR, WM_MOUSEMOVE an das Fenster unter dem Zeiger).
  Excels Leerlaufschleife ruft SetCapture/ReleaseCapture gerade dafür;
  die Windows-Spur zeigt diese Bewegungen an derselben Stelle. Vorher
  blieb nach dem Schriftfeld die Sanduhr stehen, jetzt kommt das Kreuz.
- Was noch abweicht: beim Klick in die Tabelle schickt Excel in Windows
  aus seiner Unterklasse des Feldes 041Bh und WM_LBUTTONUP(-1,-1) an das
  XLCOMBO, die Symbolleiste bekommt c000Ah/c0004h (u. a. CBN_KILLFOCUS);
  bei uns reicht dieselbe Unterklasse WM_KILLFOCUS ohne einen einzigen
  API-Aufruf an das Feld weiter. Die Entscheidung fällt also an einem
  Zustand in Excels Daten, der vorher anders gesetzt wurde. DS:52D8 wird
  in beiden Systemen beim Zellklick 2; Windows löscht es bei einer der
  folgenden Mausbewegungen über der Tabelle, bei uns bleibt es – und
  solange es steht, reicht Excels Hauptschleife Tasten an DefWindowProc
  weiter (im Normalfall bearbeitet es sie nach PeekMessage selbst:
  IsWindowEnabled, dann das Zeichnen der Zelle).
- Ausprobiert ohne Wirkung auf das Hängen und daher nicht übernommen:
  Rahmen beim Aktivieren nur in den bisher verdeckten Teilen neu
  zeichnen (verhinderte ein WM_PAINT der Bearbeitungsleiste, das 52D8 früh
  setzte), GetKeyState der Maustasten zur zuletzt abgeholten Nachricht,
  Reihenfolge von WM_KILLFOCUS/WM_SETFOCUS, eine Bewegung bei gedrückter
  Taste über dem Feld.

Geprüft in QEMU (8 MB): R_USER „USER.Edit“ gleich wie Windows 3.1;
Excel 5 – Zelle anklicken und tippen geht wie bisher.

Nachrichtenfolgen mit R_MSG (12.12.2026, `docs/WIN16-TEST.md` Stufe 3):
die 041Bh und das WM_LBUTTONUP(−1,−1) schickt nicht Excel, sondern das
Edit-Feld von Windows selbst (Excels Unterklasse reicht WM_KILLFOCUS nur
weiter): ein Feld mit `ES_COMBOBOX` meldet beim Fokusverlust kein
EN_KILLFOCUS, sondern schickt 041Bh(0,0) an das Kombinationsfeld; das
schickt sich WM_LBUTTONUP(0, −1, −1), schließt eine offene Liste, setzt
EM_SETSEL(0,0) und meldet CBN_KILLFOCUS. `edit.c`/`combo.c` machen es
jetzt ebenso (Einzelheiten dort und in WIN16-TEST.md); R_MSG zeigt für
Fokus, Klick und Klappliste dieselben Folgen wie Windows 3.1. Ob Excel
damit wieder Tasten annimmt, prüft der Nutzer mit Excel.

## Borland/Delphi-1-Programme: Calmira II (12.12.2026, 6.6)

Erster freier Prüfstein aus `berichte/win16-pruefsteine.md`: die Shell
Calmira II 3.31 (Delphi 1, GPL, von calmira.de; nur unter
`/tmp/claude-0`, nicht im Repo). Drei Lücken im Lader:

- **Iterierte Segmente** (Segmentflag 0008h): der Borland-Linker legt das
  Datensegment von Delphi-1-Programmen gepackt ab, als Folge von Sätzen
  { Wiederholungen, Länge, Daten }. Der Lader las die Bytes roh ein – das
  Datensegment war Müll (Zeichenketten an falscher Stelle, LoadCursor bekam
  5001:7EC0). `seg_iter` in `gui/w16ldr.c` packt sie über ein Hilfssegment
  aus (Format wie in Wine `NE_LoadSegment` beschrieben, eigener Code).
- **Relokationskette ohne Ende**: aus dem Müll gelesene Glieder zeigten im
  Kreis, `patch_chain` lief endlos (GUI hing mit leerem Bildschirm). Die
  Kette endet jetzt auch, wenn das nächste Glied auf sich selbst zeigt oder
  außerhalb des Segments liegt (LSL) – so prüft es auch Wine.
- **PrestoChangoSelector(s, s)**: Delphis MakeObjectInstance macht den
  eigenen GlobalAlloc-Block zum Code für die Fenster-Thunks. SEG_SETDESC
  erlaubt nur Alias-Einträge, der Aufruf scheiterte still, die
  Fensterprozedur (Code-Selektor = Datensegment) gab #GP in `call_lib`.
  Bei src = dst nimmt `gui/k16x.c` jetzt SEG_TOCODE/SEG_TODATA.
- Gefunden ohne Zerlegen fremden Codes: Hänger per QEMU-Monitor
  `info registers` (CS:IP in GUI.EXE, Zuordnung über `build/gui.map` und
  `wdis`), dann die Relokationen der EXE mit einem kleinen Python-Skript
  nachgerechnet.

Geprüft in QEMU (16 MB): Calmira startet mit Taskleiste, Startknopf,
Papierkorb, Willkommensdialog und Tipp des Tages; „Read license“ öffnet
die Lizenz in Notizen (WinExec). CTL3DV2.DLL verlangt wie unter Windows
das Systemverzeichnis (`%WINDIR%\SYSTEM`, bei uns `C:\DOS\SYSTEM`, bei alten
Installationen `C:\DOS\GUI\SYSTEM`).
Testreihe RUNALL (R_KRNL, R_USER,
R_MSG, R_CTL, R_DLG) unverändert 0 ungeklärt.

## Shareware: Paint Shop Pro 3.11 (12.12.2026, 6.6)

Erster Shareware-Prüfstein (aus dem SUNET-Archiv der Winsock-Sammlung,
nicht im Repository): das Setup von Paint Shop Pro 3.11 brach mit „A
80386 or higher microprocessor is required“ ab. `GetWinFlags` und die
Konstante `__WINFLAGS` (KERNEL.178, `exp_find`) meldeten fest 0413h
(WF_CPU286). Jetzt die echte CPU aus `FAPI_SYSINFO` (WF_CPU286/386/486)
und WF_80x87 nur mit Koprozessor. Zuerst wie Windows 3.1 im Standardmodus
(WF_PMODE | WF_STANDARD, W3.11 mit `WIN /S` auf dem 486: 0419h,
`tests/win16/gegenprobe/w311-std`); seit WordPerfect 6.0 (verlangt den
erweiterten Modus, Entscheidung des Nutzers 12.12.2026) wie der
erweiterte Modus: WF_PMODE | WF_ENHANCED | WF_PAGING, auf dem 486 mit
Koprozessor 0C29h. Code `win_flags()` in `gui/k16x.c`. In QEMU geprüft: Setup kopiert nach `C:\PSP`, PSP startet,
neues Bild (MDI), Öffnen-Dialog, `GAMMA.TIF` wird angezeigt.
Auf `5.x` meldet der 286 seit 25.12.2026 den Standard-Modus (0013h/0413h,
Entscheidung des Nutzers); ab dem 386 gilt überall der erweiterte.

Setup von Access 2.0 (25.12.2026, auf dem 286 gefunden, `gui/krnl.c`):
Ausnahme 13 aus zwei Ursachen. Die MSCDEX-Abfrage (INT 2Fh 1500h/150Bh) gab
`DosQFSInfo` einen fernen Puffer, die FAPI schreibt aber nur ins eigene DS –
die Antwort überschrieb Daten der GUI, und welche Laufwerke als CD galten,
war Zufall (seit c2da482e, nicht in 6.6). Und FindFirst mit der DTA 0:0
schrieb ins Leere; `dta_ptr` nimmt dann einen eigenen Puffer. QEMU zeigt den
zweiten Fehler nicht. 86Box 386DX/40 8 MB: Setup kommt über die CD-Suche
hinaus bis zur Wahl des Verzeichnisses; Testreihe 0 ungeklärt.
Danach endete das Setup noch mit „nicht vollständig durchgeführt“: Es kopiert
Microsofts OLE 2 und lädt danach OLE2.DLL. `LoadLibrary` gab das eingebaute
Modul, `GetProcAddress` darauf aber keine Adresse mehr, weil inzwischen die
Dateien galten. Jetzt sieht `LoadLibrary` bei den OLE-Modulen neu nach
(`exp_rescan`), und ein Handle auf ein eingebautes Modul bleibt gültig
(`exp_ord`). QEMU mit dem Zweig 6.7: Setup vollständig, Access startet.

Zweiter Shareware-Prüfstein, mIRC 5.91 (16 Bit, gleiche Quelle): das
Installationsprogramm meldete „Unable to display dialog“. Es ruft
`DialogBox(hInst, "INSTALL_DLG")`, die Ressourcentabelle kennt aber nur
Zahlen – den Namen löst die **Namenstabelle** aus Windows 3.0 auf
(RT_NAMETABLE, Typ 15: je Eintrag Länge, Typ, Kennung, Typname, Name).
`w16_res_find` sucht nach einem Fehlschlag mit Namen dort (`res_nametab`
in `gui/w16ldr.c`) und dann nach der Zahl. In QEMU geprüft: Setup
installiert nach `C:\mIRC`, mIRC startet mit Über-Dialog und
Einstellungen (Baum der Kategorien).

## Lotus 1-2-3 5.0: DLL-Kreise und Geräteparameter (12.12.2026, 6.6)

Kommerzieller Prüfstein aus dem Bestand des Nutzers (CD, nicht im
Repository). Das Setup kopiert sich nach `C:\LOTUSTMP.000` und lädt dort
die DLLs des Microsoft Setup Toolkit, die sich **gegenseitig importieren**
(MSCOMSTF ↔ MSSHLSTF, LCOMSTF ↔ MSCUISTF usw.). Der Lader lädt die DLLs
eines Moduls vor dem Modul selbst; ein Kreis endete im Abbruch. Jetzt
merkt er sich die gerade ladenden Module (`ld_name`, bis 8 tief): eine
DLL, die dort steht, wird nicht noch einmal geladen, Importe aus ihr
(nach Nummer und Namen) trägt `pend_apply` nach, sobald sie fertig ist
– derselbe Weg, den vorher nur Importe einer DLL aus dem Programm
nahmen. Verweise aus einem Kreis zählen wie unter Windows mit
(`ld_ref`): das Setup gibt LCOMSTF wieder frei und holt danach MSCUISTF
über `GetModuleHandle`. Dazu `GetAspectRatioFilter` (GDI.353, 0 = kein
Filter) für MSDETSTF. Vorher brach das Setup mit „Insufficient disk
space“ ab: es fragt mit INT 21h 440Dh/0860h (Geräteparameter) den BPB
von C: ab; `dos_int1` kannte nur 4400h. Jetzt `ioctl_blk` in
`gui/krnl.c`: 4408h (wechselbar) und 440Dh/0860h mit BPB wie MS-DOS 6.22
für Platten und Disketten, CDs mit Fehler wie unter MSCDEX. In QEMU geprüft: Willkommensdialog bis „Begin
Copying Files“, Testreihe unverändert (0 ungeklärt).

## WordPerfect 6.0 für Windows (12.12.2026, 6.6)

Kommerzieller Prüfstein aus dem Bestand des Nutzers (deutsche
Disketten, nicht im Repository). Gefunden und behoben:

- Das Installationsprogramm verlangte den **erweiterten Modus** –
  `GetWinFlags` meldet ihn jetzt (siehe Paint Shop Pro oben).
- WPINST hat 44 KB Daten und 12 KB Stapel; der Lader gab jedem Programm
  8 KB Stapel dazu, die lokale Halde blieb mit 512 Byte zurück und das
  erste `LocalAlloc` scheiterte – WPINST endete stumm. Der Zuschlag ist
  jetzt höchstens die Hälfte des freien Platzes im Datensegment
  (`gui/w16ldr.c`).
- Klassennamen als Zahl-Atom (`MAKEINTATOM(10)`): `RegisterClass` und
  `find_class` führen sie wie Windows als „#10“ (`ia_str` in
  `gui/user.c`), vorher „Klasse fehlt“.
- INT 21h 1Bh/1Ch (Belegung des Laufwerks) in `dos_int1` wie 1Fh/32h.
- **Fensterprozeduren der eingebauten Klassen** (Button, Edit, ListBox
  …) laden ihr DS selbst (`WPROC` = `__far __pascal __loadds` in
  `gui/gui.h`): WordPerfect holt sie mit `GetWindowLong` und ruft sie
  direkt statt über `CallWindowProc` – mit dem eigenen DS lief der
  GUI-Code auf fremden Daten (Schutzverletzung an wechselnden Stellen).
- `LB_GETITEMRECT` mit Index 0 liefert wie Windows auch bei leerer Liste
  ein Rechteck (WordPerfect teilt durch dessen Höhe).
- `GlobalAlloc` setzt die Merker „verworfen“/„verwerfbar“ für den neuen
  Selektor immer neu – ein Selektor, den zuvor `FreeResource` freigab,
  konnte einen alten Merker erben, `GlobalLock` gab dann 0.

In QEMU geprüft: Setup („Standard“) installiert nach `C:\WPWIN60` und
`C:\WPC20`, WordPerfect startet mit Hauptfenster; Testreihe 0
ungeklärt. Offen: WordPerfect meldet danach „Initialisierung nicht
möglich“ – es fordert `GlobalAlloc(GMEM_MOVEABLE, 0)` an und bekommt
wie unter Windows einen verworfenen Block; woher die Größe 0 kommt, ist
noch nicht gefunden.

Nachtrag (12.12.2026 abends): `GetCurrentTask` liefert wie Windows (Wine)
in DX die erste Task der Liste, `LockSegment(-1)` das Datensegment des
Aufrufers statt FFFFh. WordPerfect meldet weiter „Initialisierung nicht
möglich; wahrscheinlich nicht genug Arbeitsspeicher frei“; die volle
Spur (GUITRACE=2, ~74.000 Zeilen) zeigt keine Speicherabfrage
(GetFreeSpace, GlobalCompact, INT 21h 36h/48h) und keinen Aufruf, dessen
Ergebnis die 0 erklärt. Testreihe 0 ungeklärt.

Nachtrag (15.12.2026, behoben): Ursache war `CreateWindowEx` mit einer
einzigen gemeinsamen CREATESTRUCT. WPWIN60 legt sein Hauptfenster an;
in dessen WM_NCCREATE läuft die Hilfstask MFWIN20 an und legt eigene
Fenster an – danach stand in der gemeinsamen Struktur deren
`lpCreateParams` (0), und WPWIN60 meldete sich nicht bei SHWIN20 an
(Liste je Task nach `GetCurrentTask`). Später fand SHWIN20 keinen
Eintrag für Task 2, die Tastaturbelegung zur Vorlage blieb
ungelesener Stapelinhalt, die Größe des Vorlagenteils 0. Unter Windows
liegt die Struktur auf dem Stapel des Aufrufers; jetzt hat jede
Verschachtelungstiefe einen eigenen Platz (`csv[]`, fern, 8 Plätze,
`cw_body` in `gui/user.c`). Gefunden mit gdb an der Fehlerstelle in
QEMU, gegen dieselbe Stelle in WfW 3.11 (Entscheidung des Nutzers,
15.12.2026: gezielter Blick nur an der Fehlerstelle, nichts davon ins
Repository). Test: R_MSG `USER.Nest` (CreateWindow in WM_NCCREATE,
WfW gemessen). WordPerfect 6.0 startet jetzt mit leerem Dokument
(QEMU); Testreihe 0 ungeklärt.

## PowerPoint 4 auf dem 386: Schriftplätze statt Minuten (12.12.2026, 6.6)

Vergleich auf demselben 86Box-Rechner (386DX/40, 4 MB, AHA-154xC,
`n386q`; Windows 3.1 mit VGA.DRV und SMARTDRV als `w386v`), PowerPoint 4
mit Tipps → leere Präsentation → „Neue Folie“ (Titelfolie), danach
Tippen in den Titel (Tasten alle 3 s, dann alle 0,3 s):

| Schritt | Windows 3.1 | AT-DOS vorher | AT-DOS jetzt |
|---|---|---|---|
| „Neue Folie“ → Folie fertig | ~3,5 s | ~5½ min (bei 8 MB länger) | ~23 s |
| eine Taste im Titel | < 1 s | ~10 s, Zeichen gingen verloren | < 1,5 s (Bildtakt der Messung) |
| „testdruck ppt hallo welt“ (0,3 s Abstand) | vollständig | „ t lowe“ | vollständig |

**Ursache** (Profil: CS:EIP-Stichproben über den QEMU-Monitor, dazu
Zähler in `ttf.c`): die Hälfte der Rechenzeit im Bytecode-Interpreter
(`run`, `muldiv` in `gui/ttint.c`), fast nur zum Rastern. PowerPoint
benutzt reihum sechs bis sieben Schriftgrößen – Bildschirm (40 %),
Folienvorschau, und zum Messen Times/Arial mit 133 und 183 Punkten je em
(GetTextExtent/GetCharWidth). Bei vier Plätzen mit LRU verdrängte jeder
Zugriff einen anderen: neu verwirklichen, Hinting einrichten, alle
Glyphen neu hinten und rastern. Für drei Folien zählte das Protokoll 81
Verwirklichungen und 8.551 gerasterte Glyphen (in QEMU 23 s Rasterzeit,
auf dem 386 Minuten), jetzt 22 und 159 (0,25 s). Ein 183-Punkte-Glyph
passte zudem kaum in den 48-KB-Speicher („voll: alles verwerfen“).

**Änderungen** (`gui/ttf.c`):
- `NRF` 8 statt 4. Die Zeichentabelle `gid[224]` (448 Byte je Platz) liegt
  dafür fern in `rf_gid[]` (`RGID(r)`); DGROUP sinkt um 7E0h (heute B190h).
- Glyphensegment beginnt mit Kopf + 4 KB und wächst in 4-KB-Schritten bis
  48 KB (`gc_room`, `SEG_REALLOC`); das Hinting-Segment wird nach
  `ti_layout` auf das Nötige gekürzt (vorher je Platz fest 64 KB + 48 KB –
  bei acht Plätzen zu viel für 4 MB).
- `tt_adv` (Zeichenbreite) rastert ab `TT_LINADV` = 48 Punkten je em nicht
  mehr: Breite aus `hdmx`, sonst linear aus `hmtx` wie ungehintet (Windows
  rechnet in diesen Größen ebenfalls linear).
- Tabellenverzeichnis der offenen Schriftdatei einmal lesen (`tbl` las
  vorher je Suche bis 2 × 64 Seek/Read-Aufrufe, `rf_load` sucht acht
  Tabellen); Verhältnis winAscent + winDescent je Gesicht gemerkt
  (`fc_ad`, jede positive lfHeight lud sonst die Köpfe neu); Merkliste der
  letzten acht `tt_find`-Ergebnisse – für Ersatzschriften (Arial → AT
  Sans) las jedes TextOut sonst WIN.INI `[FontSubstitutes]`; Windows liest
  den Abschnitt auch nur beim Start.
- Nebenbei: scheiterte das Aufnehmen einer Schriftdatei, öffnete der
  nächste Versuch auf demselben Platz die alte Datei nicht neu.

Die verlorenen Tasten selbst hatten eine zweite Ursache in `gui/user.c`
(Ring der ausstehenden WM_CHAR mit 8 Plätzen), behoben in 4ccc139
(„Zeichen an die eigene WM_KEYDOWN binden“). Die Messung oben lief
noch ohne diesen Fix – die Zeichen kamen trotzdem an, weil PowerPoint
jetzt schneller übersetzt, als getippt wird. Rest gegen Windows (~23 s statt
3,5 s für eine neue Folie): Regionen/Beschneidung in `gdi.c` und der
Interpreter selbst (286-Code, Segmentregister je Zugriff).

Nachtrag Platte (12.12.2026): Die Auslagerung schreibt eine Seite jetzt in
einem Auftrag (`DRV_CNT_WMULTI`, `docs/SPEICHER.md`), Dateien werden über
zusammenhängende Cluster bis 16 Sektoren am Stück gelesen
(`docs/DATEISYSTEME.md`, Cache). In QEMU je neuer Folie ~1450 Plattenbefehle statt ~5000 (Schreiben
2648 -> ~370, Lesen ~2600 -> ~1080). In 86Box: 4 MB ~21 s (vorher ~23 s); dieselbe
Maschine mit 8 MB (kaum Plattenverkehr) ~16 s. Der größere Rest ist also
Rechenzeit, nicht Platte – die Schätzung aus QEMU mit `-icount` (~2 s)
lag weit daneben, weil sie Segmentladen und Speicherzugriffe des 386 nicht
bewertet.

Geprüft: QEMU (486, 4 MB; Folie 1 pixelgleich mit vorher), 86Box `n386q`
mit 4 MB (Tabelle oben), Win16-Testreihe (nach dem Zusammenführen mit 4ccc139) 217 gleich, 5 gewollt/frei,
0 ungeklärt.

Nachtrag Rechenzeit (12.12.2026): gemessen mit Stichproben (`SET
PROFILE=ON`, `docs/KERNEL.md`, `tools/profsym.py`), 86Box `n386q` 4 MB,
Fenster der neuen Folie. Wichtig für die Auswertung: bei GUI.EXE ist der
LDT-Index die Map-Segmentnummer + 1 – die erste Auswertung lag ein
Segment daneben und hielt `__U4M` für die Farbsuche in GDI. Danach:

| Stelle | vorher | nachher |
|---|---|---|
| `__U4M`/`__I4M` (32-Bit-Multiplikation der 286-Laufzeit, gcrt.asm) | 134 | 15 |
| ttint `muldiv` (64-Bit-Zwischenwert in C, Teilen in 32 Runden) | 73 | 0 |
| Kernel `lock_waiter` (IDIV je Platz) | ~8 % | – |
| Leerlauf (Warten auf die Platte, Auslagerung) | ~500 | ~700 |

(Stichproben à 10 ms in rund 19 s.) Umgesetzt: gcrt.asm unter `CPU386`
mit 386-Befehlen (`IMUL r32`, `DIV r32`), dazu `umd386` (MUL/DIV mit
64-Bit-Zwischenwert, gleiche Rundung und Überlauf wie die C-Fassung)
für ttint.c `muldiv`; obere Hälften von EBX/ECX/ESI/EDI bleiben
erhalten, weil Win16-Code die Exporte ruft. GCFLAGS und gcrt.asm mit
`-DCPU386`, der Code bleibt `-2` (5.x baut ohne die Weiche).
`fast_row` (BitBlt in Ebenen): Mittelbytes ohne Maske für SRCCOPY,
SRCAND, SRCINVERT, SRCPAINT als `fmemcpy`/enge Schleife, Ränder einzeln.
`bm_setbits`: 4/8-Bit-Quellen auf Ebenen-Bitmaps 8 Punkte je Byte statt
je Punkt. Farbspeicher `rgb2c` mit 256 fernen Plätzen (DGROUP B210h ->
B150h), `cdist` über eine Quadrattabelle – beides kein messbarer Gewinn
(nur 286 Fehltreffer je Folie), aber kleiner in DGROUP.

Ergebnis 86Box `n386q` 4 MB, neue Folie: ~17,7 s (Mittel aus drei Läufen
17,7–18,2 s; vorher 20,6–23 s, Raster der Aufnahme 1,5 s). Windows 3.1
auf derselben Maschine ~3,5 s. Der Rest verteilt sich: ~7 s Warten auf
die Platte (PowerPoint und GUI.EXE passen mit 4 MB nicht ganz in den
Speicher), der Rechenanteil auf viele Stellen ohne großen Einzelposten
(TrueType-Interpreter `run_` ~0,5 s, `far_copy` im Kernel ~0,8 s,
`fast_row` ~0,7 s, Exportsuche, Regionen).

Geprüft: QEMU (486, 4 MB, Cirrus 256 Farben: Folie pixelgleich mit dem
Stand ohne diese Änderungen; `-vga std` 16 Farben: Arbeitsoberfläche
pixelgleich), Win16-Testreihe 0 ungeklärt außer den 80 schon offenen in
R_GDI (dort Zeile für Zeile gleich mit dem Stand vorher, auch alle
Bild-CRCs), 86Box `n386q` 4 MB (Zeiten oben, CHKDSK/`fsck.fat` sauber).

## Aldus PageMaker 5.0a: Setup (12.12.2026, 6.6)

ALDSETUP meldete gleich nach dem Start „Cannot display error message …
4642:20039“ – 20039 = 4E47h, genau das AX nach INT 21h 4Eh (FindFirst),
das wir bei Erfolg unverändert ließen. MS-DOS setzt AX dann auf 0
(`PackName` endet mit `XOR AX,AX`, nachgelesen in den MS-DOS-4.0-Quellen,
MIT), für 4Eh und 4Fh; das Setup nimmt AX als Fehlercode. Danach meldete
es „Directory doesn't exist (C:\ALDUS)“: es prüft das Laufwerk mit
FindFirst „C:\__XX“ und erwartet wie MS-DOS (ISEARCH.ASM) Fehler 18 (kein
Treffer im vorhandenen Verzeichnis); wir lieferten 2. Jetzt 18, bei
fehlendem Verzeichnis 3. Damit installiert das Setup (alles, 17 MB, aus
einem Verzeichnis mit dem Inhalt der sechs Disketten), legt die Gruppe an
und meldet „successfully installed“ (QEMU). Testreihe 0 ungeklärt.
Falle beim Testen: QEMU-`sendkey` heißt der Punkt `dot` (nicht
`period`), AltGr `alt_r`.

Start von PM5.EXE: die Steuerpalette legt mehr als 16 Eingabefelder an
(Klasse `vampTextBox` unterklasst EDIT); `gui/edit.c` hatte fest 16
Plätze in DGROUP, WM_CREATE scheiterte („ED voll“) und PM5APP stürzte
ab. Jetzt 128 Plätze in einem eigenen Segment (`ed_sel`, seg_new beim
ersten Feld; DGROUP B210h -> AEE0h). Danach Schutzverletzung beim
Zeichnen: PageMaker fragt `GetClassWord(h, GCW_CBWNDEXTRA)`; wir hatten
die Indizes verschoben (-8/-18 statt -18/-20 laut windows.h) und
lieferten 0. Jetzt startet PageMaker, Datei > Neu zeigt „Page setup“
und öffnet eine leere Seite mit Linealen und Werkzeugkasten (QEMU).
Testreihe 0 ungeklärt.

## Selbstladende NE-Module (12.12.2026, 6.6, Grundlage)

NE-Flag 0800h: das Modul lädt seine Segmente selbst (Blinker bei
WS_FTP16, fast alle EXE/DLL von CorelDRAW 5). Wie Windows 3.1 (Vorlage
Wine `NE_LoadAllSegments`, wine-20020228) liest der Lader nur Segment 1
mit Relokationen; dort steht der SELFLOADHEADER („A0“, BootApp @4,
LoadAppSeg @8, MyAlloc @16, EntryAddrProc @20, ExitProc @24, SetOwner
@36). `sl_boot` in `gui/w16ldr.c` trägt MyAlloc (KERNEL.668),
EntryAddrProc (KERNEL.667) und FarSetOwner ein, ruft
`BootApp(hModule, hFile)` und für jedes weitere Segment
`LoadAppSeg(hModule, hFile, Nummer)`; das Ergebnis ersetzt den Selektor
des Segments, Codesegmente werden Code. `hModule` ist dabei wie unter
Windows eine **Moduldatenbank**: Kopie der Kopftabellen aus der Datei,
Segmenttabelle mit 10-Byte-Einträgen (Stelle, Länge, Flags,
Mindestgröße, Handle) dahinter, Modulverweise als Modul-Handles,
OFSTRUCT mit dem Pfad bei 0Ah (`wm[].mdb`, `mod_of_inst` kennt sie).
`PatchCodeHandle` setzt jetzt die Prologe im Segment (`w16_patch`).
Die Spur-Stummel (GUITRACE) werden vor BootApp zu Code.

Nachtrag (12.12.2026 abends): `EntryAddrProc` nimmt auch die Handles
der eingebauten Module (KERNEL, USER …, 0100h ff.) und liefert dann die
Adresse wie `GetProcAddress` mit Ordinalzahl – der Lader des
CorelDRAW-5-Setups (OPTLOAD) holt sich so selbst KERNEL.15 ff. über die
Modulverweise der Moduldatenbank; vorher bekam er 0 und lief mit einem
Fernaufruf über einen Nullzeiger in die Schutzverletzung. Nach BootApp
übernimmt `sl_boot` die Handles aus der Segmenttabelle der
Moduldatenbank (legt der Lader ein Segment neu an, gilt seines) und
ruft LoadAppSeg wie Wine nicht für Segmente, die dort schon als geladen
(Flag 0004h) stehen. Unter GUITRACE bekommen die über EntryAddrProc
geholten Einsprünge eingebauter Module Spur-Stummel (`tr_entry`, eigenes
Segment mit Code-Alias). INT 21h 0Dh (Platten zurücksetzen) gelingt
jetzt (vorher Fehler 1).

Stand (QEMU): der Blinker-Lader von WS_FTP16 läuft, liest DGROUP aus der
Datei und meldet dann „BLINKER -- Error in loading module“. Der
Corel-Lader lädt DGROUP, liest Segment 2 richtig (Prüfsumme gegen die
Datei verglichen), entpackt es aber nicht und meldet „OPTLOAD -- Error
loading module“. Ursachen offen; fremde Lader werden nicht zerlegt.
GUITRACE=1 verändert den Ablauf des Corel-Laders (er liest danach gar
nicht erst) – dort GUITRACE=2 oder ohne Spur messen.

Nachtrag (14.12.2026): **Setup von CorelDRAW 5 läuft** (QEMU, von CD
`D:\SETUP.EXE` ohne Spur und aus einer Kopie mit GUITRACE=1/2) über
NSETUP, NSHELL (kopiert nach `C:\~COREL.T`), _CORINST mit den
selbstladenden DLLs bis zum Dialog „User Information“ (Name,
Seriennummer). Die Schritte, jeder mit Vorlage Wine wine-20020228 bzw.
gemessen, ohne den fremden Lader zu zerlegen:

- `EntryAddrProc` liefert für Konstanten (`__WINFLAGS` KERNEL.178,
  `__AHINCR` …) wie Wine `NE_GetEntryPointEx` FFFFh:Wert – mit 0 meldete
  OPTLOAD „Error loading module“. (`GetProcAddress` seit 14.12.2026
  ebenso.)
- BootApp und LoadAppSeg laufen wie bei Wine auf einem eigenen,
  genullten Stapelsegment von FF00h Byte (`call16s` in `gui/gcrt.asm`).
  In der Moduldatenbank steht wie bei Wine `NE_CreateSegment` nur
  Segment 1 mit Handle, als angelegt und geladen (Flags 0006h); die
  übrigen legt der Lader per MyAlloc an. Ohne das Flag lud der Lader
  von CDRUTL50.DLL sein eigenes Segment 1 neu und stürzte ab.
- `GlobalReAlloc` nimmt Codesegmente (kurz Daten, dann wieder Code):
  die Lader vergrößern ihre MyAlloc-Segmente so.
- `SelectorAccessRights` schaltet Code/Daten jetzt über
  `SEG_TODATA`/`SEG_TOCODE` um (`SEG_SETDESC` ändert nur Alias-Einträge,
  die Umschaltung war vorher wirkungslos).
- DGROUP eines selbstladenden Programms bekommt nach dem Laden Stapel
  und Halde dazu wie beim normalen Laden (`minalloc`); sonst lag beim
  Corel-Setup ein Puffer hinter der Segmentgrenze („Could not write to
  the file … COREL50.LOG“).
- **SetResourceHandler** (KERNEL.67) trägt den Lader in den Typkopf der
  Ressourcentabelle ein (Feld `resloader` wie Wine); `w16_res_load`
  ruft ihn als `Lader(hMem = 0, hModule, hRsrc)` mit `hRsrc` = Stelle
  des NAMEINFO in der Moduldatenbank. `LoadResource`, `SizeofResource`,
  `AccessResource` und `AllocResource` nehmen auch diese Form (`rs_of`
  in `gui/krnl.c`); `AllocResource` gibt mindestens die Größe der
  Ressource.
- Spur: der Rückweg der Spur-Stummel (`tr_post`) erhält jetzt die
  Flags des Aufgerufenen – vorher war CF nach DOS3Call unter GUITRACE=1
  immer 0, unter GUITRACE=2 zufällig; deshalb verhielt sich der
  Corel-Lader je nach Spur anders.

Dabei gefunden, nicht nur für selbstladende Programme:

- **Profile:** „Schlüssel = Wert“ – der Wert beginnt nach den
  Leerzeichen/Tabs hinter dem „=“ (NSHELL.LST `TmpDirName = ~corel.t`,
  sonst legte NSHELL „C:\ ~corel.t“ an). Seit 14.12.2026 gegen WfW 3.11
  gemessen (R_KRNL `Profile.Roh.*`): Windows 3.1 kürzt Schlüssel und Wert
  aus der Datei vorn und hinten immer, auch bei „Schlüssel=  Wert“; nur
  einen gerade geschriebenen Wert liefert es bis zum Neuladen ungekürzt
  aus seinem Zwischenspeicher (nicht nachgebildet, `abweich.txt`).
- **GetProcAddress** liefert für Konstanten (Segment FEh, `__AHINCR`,
  `__0000H` …) wie `EntryAddrProc` FFFFh:Wert (gemessen, R_KRNL
  `Modul.GetProcAddress.*`; vorher 0).
- **INI-Dateien bis 64 KB** (vorher 32.000 Byte; SETDATA.INI von
  CorelDRAW 5 hat 53 KB), gelesen und geschrieben in Stücken von 7000h.
- **LDT bis 7.600 Einträge** (Kernel, `NLDT_MAX`, Stufen 512 → 2048 →
  7.600; der Taskbereich wächst damit auf 64 KB): das Corel-Setup legt
  über 2.000 kleine Speicherblöcke an, bei 2.048 scheiterte GlobalAlloc
  und danach LoadString. Windows 3.1 erweitert hat 8.192.
- **VSHARE:** Das Teilen von Dateien macht der Kernel. Corel sucht in
  der SYSTEM.INI `[386Enh] device=vshare.386` und will sonst VSHARE.386
  einrichten und Windows neu starten; die GUI trägt die Zeile beim Start
  ein, wenn keine `device=`-Zeile mit „vshare“ da ist (`sys_vshare` in
  `gui/ini.c`).

Offen: WS_FTP16 (Blinker) meldet jetzt „BLINKER -- Unknown relocation
type“ beim Laden von Segment 2 (Datei richtig gelesen: Daten, Anzahl,
87 Relokationen). Vermutung: Blinker ruft EntryAddrProc nicht, sondern
liest die Einsprungtabelle des Zielmoduls selbst aus dessen
Moduldatenbank – die eingebauten Module (KERNEL 0100h …) haben keine.
Dafür bräuchten KERNEL/USER/GDI eine nachgebildete Moduldatenbank mit
Einsprungtabelle. INT 3Dh (FWAIT der Gleitkomma-Emulation) kommt im
Corel-Setup viermal und bleibt wie bei Wine ohne Wirkung.

Nachtrag (15.12.2026, behoben): Die Vermutung stimmte nicht. Blinker
ruft EntryAddrProc und prüft danach mit `JCXZ` das Register CX; bei
CX = 0 meldet er „Unknown relocation type“. Windows 3.1 liefert
CX = AX | DX (in WfW 3.11 am Blinker-Lader von WS_FTP mit gdb
gemessen: 14 Aufrufe, immer so). Unser C-Teil ließ CX zufällig stehen,
bei KERNEL.49 war es 0. Jetzt setzt der Einsprung `_EntryAddrProc`
(`gui/gcrt.asm`) CX nach dem C-Teil `EntryAddrProcC` (`gui/k16x.c`).
Ein Test in der Testreihe geht nicht: Windows 3.1 exportiert
EntryAddrProc nicht (GetProcAddress(KERNEL, 667) = 0), nur über den
Kopf eines selbstladenden Moduls ist er erreichbar. WS_FTP16 entpackt
sich jetzt und startet sein InstallShield-Setup (QEMU).

Nachtrag (15.12.2026, WS_FTP installiert): Zwei weitere Lücken, danach
installiert das Setup (InstallShield 5) WS_FTP LE bis „Installation
successful“, und `WS_FTP.EXE` startet mit dem Dialog „Session Profile“
(QEMU):

- **Griffe beweglicher Segmente**: Blinker rechnet den Selektor als
  Griff + 1 (wie Windows: beweglicher Block = Selektor − 1). MyAlloc
  lieferte den Selektor selbst, der Dialog des Entpackers bekam dann
  eine Prozeduradresse mit falschem Selektor. MyAlloc liefert bei
  MOVEABLE jetzt Griff = Selektor − 1 (`gui/k16x.c`); GlobalReAlloc
  nimmt `h | 7`, damit gerade Griffe dort ankommen (`gui/krnl.c`).
- **MakeProcInstance** gab die Prozedur selbst zurück. Windows legt
  einen Stummel „mov ax, Instanz-DS; jmp far Prozedur“ an und macht
  aus dem Prolog exportierter Prozeduren eines Programms NOPs, damit DS
  aus AX kommt. Ruft eine DLL den Rückruf direkt auf (ZDATA51.DLL von
  InstallShield 5 liest so über ISINST51), lief er mit dem DS der DLL
  und meldete einen Lesefehler (-6) – das Setup endete still. Jetzt
  bekommt eine Prozedur mit unverändertem Prolog („mov ax,ds; nop“ bzw.
  „push ds; pop ax; nop“) einen Stummel „mov ax, Instanz-DS; jmp far
  Prozedur+3“: der Prolog wird übersprungen, der Code bleibt
  unberührt; je Paar (Prozedur, Instanz) ein Stummel, höchstens 512 in
  einem eigenen Codesegment (`gui/k16x.c`). DLL-Prologe („mov ax,
  DGROUP“) und alles andere bekommen wie unter Windows die Prozedur
  selbst. call16a/c/s setzen AX = DS ohnehin, die eigenen Aufrufwege der
  GUI laufen also auch über den Stummel richtig. Gefunden mit gdb an der
  Fehlerstelle (Freigabe des Nutzers) und einer Messhülle um die
  ZDATA-Aufrufe, beides nur lokal. Testreihe unverändert, WordPerfect
  und 1-2-3 laufen weiter.

Nachtrag (15.12.2026, CorelDRAW 5 startet): CorelDRAW 5 läuft jetzt bis
zur leeren Zeichnung „UNTITLED.CDR“; Rechteck zeichnen und mit Farbe
füllen geht (QEMU). Zwei Lücken:

- **Eigene E/A-Prozeduren in MMSYSTEM**: `mmioInstallIOProc` gab immer
  0 zurück. CDRUTL50 trägt beim Start eine öffentliche Prozedur „CTMP“
  ein (`MMIO_INSTALLPROC | MMIO_PUBLICPROC`) und meldet bei 0
  „Condition #5000-WALINIT-176“. Jetzt wie Windows 3.1 (`gui/mmio.c`):
  Tabelle mit 8 Plätzen je Task bzw. öffentlich, INSTALL liefert die
  Prozedur, FINDPROC sucht erst beim Task, dann öffentlich, REMOVEPROC
  liefert die entfernte; mit dem Task, der sie eintrug, fallen sie weg.
  `mmioOpen` nimmt eine Prozedur aus `pIOProc`, `fccIOProc` oder der
  Endung vor einem „+“ im Namen („DATEI.EXT+Teil“), schickt ihr
  MMIOM_OPEN und danach READ/WRITE/SEEK/CLOSE (Pufferung wie bei
  DOS-Dateien darüber); `lDiskOffset` führt dann die Prozedur.
  `mmioSendMessage` reicht an sie weiter.
- **Zweites Öffnen einer offenen Datei**: Corel prüft das Verzeichnis
  CustomDir, indem es `TEMP.ACT` anlegt, offen lässt und gleich noch
  einmal öffnet. Unter DOS (Kompatibilitätsmodus, derselbe PSP) und
  Windows geht das, der Kernel lehnt es ab, solange die Datei zum
  Schreiben offen ist – Corel meldete „Invalid Custom Directory
  specified in corelapp.ini“. `f_open` (`gui/krnl.c`, für `_lopen`,
  `OpenFile`, INT 21h 3Dh/6Ch) nimmt bei „in Benutzung“ ohne
  Freigabebits jetzt eine Kopie des Handles, wenn derselbe Win16-Task
  die Datei schon offen hat; beide Handles bekommen eine eigene Stelle
  (vor jedem Lesen/Schreiben gesetzt), `_llseek` vom Ende fragt die
  echte Größe. Andere Tasks und Programme bekommen weiter „in
  Benutzung“. Der Kernel bleibt unverändert.

Gefunden über einen Stapelabzug in MessageBox und den Code der
Aufrufer im Speicher (Freigabe des Nutzers, nur an der Fehlerstelle,
nichts davon im Repository). Testreihe unverändert.

Nachtrag 2 (14.12.2026): **Corel-Setup läuft durch** bis „Setup is
complete“ (Name/Seriennummer, Minimum/Custom, Kopieren aller Dateien
von CD, REG-Dateien über REGLOAD, Programmgruppe „Corel5“ mit Symbolen
über DDE). Drei Lücken:

- INT 21h 4300h (Attribute) auf den Stamm „C:\“ meldete Fehler 2; das
  Setup prüft so, ob das Elternverzeichnis von `C:\COREL50` existiert
  („directory … invalid“). Jetzt Attribut 10h wie ein Verzeichnis
  (MS-DOS 4.0 liefert für den Stamm kein Fehlerergebnis; Wert in WfW
  noch nicht gemessen).
- `OpenFile(OF_EXIST)` hielt jede Datei mit dem Namen eines eingebauten
  Moduls für vorhanden (`SYSTEM.COR` = Sicherung der SYSTEM.INI ->
  „SYSTEM.DRV“); Löschen scheiterte danach („Could not remove the
  file“). Der Sonderweg gilt nur noch für .DRV/.DLL/.EXE oder ohne
  Endung.
- DDE-Programm-Manager (`gui/ddeprog.c`): Gab es noch keine
  ATPROG.INI, lieferte WM_DDE_REQUEST „PROGMAN“ eine leere Liste; das
  Setup schickt dann `[ExitProgman(0)]` und meldet „Could not start
  communication with Program Manager“. Jetzt legt die Abfrage wie
  CreateGroup erst die Vorgaben der Shell an (Hauptgruppe, Zubehör).

Für die Spur liefert `GetProcAddress` bei GUITRACE Spur-Thunks (Corels
OPTLOAD holt Einsprünge so). Offen: Nach „Don't Restart Now“ endet
CORINST mit einer Schutzverletzung in `fstrlen` (GUI-Code, Selektor
0854h) – das Setup ist zu dem Zeitpunkt fertig; Ursache noch nicht
gefunden. Dadurch fehlt danach in der WIN.INI `[CorelGraphics5]
Dir=…\CONFIG` (Abschnitt ConMain1 in SETDATA.INI, kommt nach dem
Absturz).

Nachtrag 3 (14.12.2026): **CORELDRW.EXE startet bis ins Hauptfenster**
(mit dem WIN.INI-Eintrag von Hand; danach meldet Corel „Condition
#5000-WALINIT-176“, offen). Zwei Lücken im Lader:

- **Laden bei Bedarf.** Wie Wine rief `sl_boot` LoadAppSeg sofort für
  alle Segmente. Windows lädt Segmente ohne PRELOAD erst beim ersten
  Zugriff. Corels DLLs importieren voneinander (CDRMAI50 ↔ CDRFNT50,
  CDRGFX50 ↔ CDRFNT50); beim Entpacken löst der Lader die Importe per
  EntryAddrProc auf und brach ab, weil der Modulverweis auf die noch
  nicht geladene andere DLL 0 war. Jetzt bekommen Codesegmente ohne
  PRELOAD (Flag 41h frei) nach BootApp P = 0; der #NP geht über
  `np_load` an `sl_np`, das LoadAppSeg auf einem frischen Laderstapel
  ruft. Vorher trägt es Modulverweise nach, die beim Laden 0 waren (die
  Moduldatenbank merkt sich dafür die Namensstellen hinter dem
  OFSTRUCT).
- **Späte Bindung.** Lädt eine DLL ihre eigenen Importe noch (Kreis),
  gibt es das Modul hier erst danach – Windows legt die Moduldatenbank
  vor den Importen an. Der Modulverweis bekommt dann einen Platzhalter
  FExxh; EntryAddrProc darauf liefert einen Stummel (`lb_entry`, 32
  Byte: `push ds; push ax; mov ds,GUI; mov ax,Stelle; call far
  lb_common; pop ax; pop ds; jmp far Ziel`), der beim ersten Aufruf das
  Ziel einträgt. Nur für Funktionen; exportierte Daten gingen so nicht.

Spur: Throw (KERNEL.56) nimmt jetzt die Aufrufe vom Schattenstapel, die
es verlässt (Einträge 16 Byte mit SS:SP des Rücksprungs); sonst kehrte
der nächste `tr_post` an eine alte Stelle zurück. Mit GUITRACE stürzt
CorelDRAW trotzdem noch anders ab als ohne (Schutzverletzung in Corels
Code statt der WALINIT-Meldung) – die Spur ist für Corel nur bedingt
brauchbar.

Nachtrag 4 (14.12.2026): **Setup-Ende und WIN.INI erledigt.** Die
Schutzverletzung nach „Don't Restart Now“ kam aus `WinHelp`: CORINST ruft
zum Schluss `WinHelp(…, HELP_QUIT)` mit einem alten Dateinamen-Zeiger;
Windows liest ihn bei HELP_QUIT nicht, unser WinHelp gab ihn vorher ins
Protokoll. Jetzt wird er erst nach HELP_QUIT/HELP_SETWINPOS angefasst.
Die fehlenden WIN.INI-Zeilen (`[CorelGraphics5]`, `[Extensions]`, alle
`<WIN>\win.ini`-Zeilen in SETDATA.INI) hatten eine andere Ursache:
Corel schreibt sie nur in eine vorhandene WIN.INI, und die gab es bei
uns nicht. Die GUI legt sie jetzt beim Start an, wenn sie fehlt (nur
eine Kommentarzeile – ein leeres `[windows]` hätte die virtuellen
Vorgaben für den Drucker verdeckt, R_PRN merkte es). Gefunden über den
Stapelauszug, den `gui_xcpt` bei einer Schutzverletzung jetzt ins
GUI.LOG schreibt (DS/ES, 48 Worte ab SS:SP; GUI-Rücksprünge über
build/gui.map, Selektor = LDT-Eintrag Segment + 1).
Geprüft in QEMU: Corel-Setup endet sauber, WIN.INI hat danach alle
Corel-Zeilen; Testreihe R_KRNL…R_PRN unverändert.

Nachtrag 5 (15.12.2026): **Setup von Lotus 1-2-3 5.0 läuft durch.** Vier
Funde, alle in QEMU bis „Install Complete“ geprüft (86 Programme/DLLs in
`C:\123R5MM\PROGRAMS`):
- `GetModuleHandle` nimmt auch den Dateinamen mit Endung gegen den
  Dateinamen des Moduls (Wine-Regel „base filename“): das Setup lädt
  PRFTEST.DLL (Modulname TEST) und fragt nach „PRFTEST.DLL“ – mit 0 kam
  „TOOLKIT+1105: 123+875: Error in loading DLL“. Mit Pfad gelten von den
  eingebauten Modulen nur KERNEL/USER/GDI/KEYBOARD als geladen.
- Abbruch bei 9 % („cannot transfer file(s)“): `w16_ord_byname`
  (GetProcAddress mit Namen) stellte nach dem Lesen der Namenstabelle die
  Dateistelle des Laders wieder her – auch außerhalb des Ladens, mit dem
  längst geschlossenen Handle. Die Nummer gehörte inzwischen dem Archiv,
  das Entpacken las ab 1 MB + 64 KB die falsche Stelle (gefunden über
  Prüfsummen der gelesenen Blöcke und die ATAPI-Spur von QEMU: Sektor 422
  statt 927). `lh` ist jetzt nach dem Schließen 0xFFFF (`lh_close`),
  zurückgesetzt wird nur bei offener Datei.
- „c:\dos\system\ole2.dll is in use“ bei 39 %: OpenFile(OF_EXIST) meldete
  eingebaute Module als Datei im Systemverzeichnis; für COMPOBJ/OLE2/
  STORAGE nicht mehr – die bringen Programme selbst mit, und die echte
  COMPOBJ.DLL ersetzt dann die eingebauten (`exp_olemod`).
- „error trying to start Regedit.exe“: AT-DOS hat kein REGEDIT.EXE.
  `WinExec("REGEDIT [/S] datei.reg")` trägt die Datei jetzt wie
  `GUI /REG` selbst ein, solange es keine REGEDIT.EXE gibt.

Danach startet 1-2-3 Release 5 selbst (Hauptfenster, Begrüßung, Zahlen
und Formeln rechnen). Letzter Fund: MOVIE.DLL liest mit
`GlobalLock(hModule)` in der Moduldatenbank – unter Windows ist hModule
der Selektor des NE-Kopfs im Speicher, bei uns eine kleine Zahl, und
GlobalLock gab 000F:0000 zurück (Schutzverletzung). `w16_pmdb` baut für
gewöhnliche Module bei Bedarf eine Moduldatenbank wie für die
selbstladenden (Kopf und Tabellen wie in der Datei, Segmenttabelle mit
Griffen, Modulverweise als Handles, OFSTRUCT mit Pfad), GlobalLock auf
ein Modul-Handle liefert sie. Die Jahreszahl in der Statuszeile
(„15.12.126“) ist ein Jahr-2000-Fehler von 1-2-3 selbst.

Nachtrag 6 (15.12.2026): **Vergleich mit 1-2-3 in echtem WfW 3.11.**
Die Referenz-VM (WfW 3.11 auf MS-DOS 6.22, `docs/WIN16-TEST.md`) wurde
neu aufgesetzt, 1-2-3 R5 als Kopie des installierten Baums darin
gestartet; ein kleines Messprogramm (nicht im Repository) schrieb den
Fensterbaum und die Lage der Inhaltszeile mit.
- **Reste des Dialogs „New File“ unten und rechts** (Kästchen „Create a
  plain worksheet“): der MDI-Client von 1-2-3 (Stil WS_HSCROLL|
  WS_VSCROLL) zeigte eigene Bildlaufleisten, weil das Tabellenfenster
  mit WS_MAXIMIZE über das Client-Rechteck hinausragt; sein
  Arbeitsbereich schnitt so die Bildlaufleisten von 1-2-3 ganz weg (sie
  zeichneten, aber mit leerer Beschneidung). Wie Windows 3.1 (R_MSG
  „MDI.raus.*“, „MDI2.*“): ein maximiertes Kind – auch ohne
  WM_MDIMAXIMIZE, nur mit WS_MAXIMIZE angelegt – blendet die Leisten des
  Clients aus, und Leisten gibt es nur, wenn der Client mit
  WS_HSCROLL/WS_VSCROLL angelegt wurde (`mdi_calcscroll`, `sbok`).
- GetTextExtent mit leerer Zeichenkette ist in Windows 3.1 für jede
  Schrift 0/0 (R_TXT „Ausmass.leer.*“, auch TrueType); die
  Systemschrift lieferte bei uns die Zeilenhöhe.
- **Offen: Inhaltszeile.** In Windows bleibt `panel_edit` die ganze Zeit
  16 Punkte hoch; bei uns setzt 1-2-3 sie nach dem Bestätigen einer
  Eingabe per SetWindowPos auf die Höhe -2 (Windows kappt negative
  Größen bei SetWindowPos/MoveWindow auf 0, bei CreateWindow nicht –
  gemessen). Die Höhe stammt aus einem GetTextExtent mit leerer
  Zeichenkette beim Start der Bearbeitung; warum 1-2-3 diesen Weg unter
  Windows nicht nimmt, ist ungeklärt. Probeweise ohne Wirkung: neue Lage
  in WM_WINDOWPOSCHANGING mitgeben und Änderungen übernehmen, gepostete
  Nachrichten vor Tastatureingaben ausliefern (beides wie Windows,
  aber nicht übernommen, weil es hier nichts änderte). Genauer
  (15.12.2026): 1-2-3 misst beim Start der Bearbeitung den noch leeren
  Puffer mit GetTextExtent (0/0 wie in Windows) und zieht zweimal
  SM_CYBORDER ab; die Zeile bleibt trotzdem lesbar (1-2-3 zeichnet den
  Inhalt selbst), sichtbar ist nichts davon.
- **Gitter fehlte nach Enter** (behoben 15.12.2026): 1-2-3 versteckt im
  WM_PAINT seiner Tabelle das Zellfenster, gibt die Stelle per
  ValidateRect wieder frei und zeigt es erneut. Bei uns machte das
  Verstecken eines Kindfensters jedes Fenster an der Stelle ungültig –
  auch MDI-Kind und MDI-Client darüber; die löschten beim Zeichnen ihren
  Grund über die Tabelle, die wurde wieder ungültig, und so fort (gut
  300 Runden in 10 s, Zeilenköpfe, Blattreiter und Gitter verschwanden).
  Wie Windows 3.1 (R_MSG „USER.Expose.*“) wird beim Verstecken und
  Verschieben eines Kindfensters nur sein Elternfenster ungültig
  (`expose_kid` in user.c), beim Zeigen zusätzlich das Elternfenster
  unter dem Kind.

Nachtrag 7 (15.12.2026): **Gleitkomma-Befehle in Emulator-Form
(INT 34h–3Dh).** CorelDRAW 5 führt nach dem Laden seiner Segmente
(Selbstlader) `INT 3Dh` aus – Code, der mit dem Emulator der
Microsoft-C-Laufzeit übersetzt ist (`/FPi`): der Linker macht aus
„FWAIT ESC“ über die FIxRQQ-Fixups `INT 34h`–`3Dh`, mit Koprozessor
schreibt WIN87EM sie beim ersten Ausführen in echte Befehle um. Unser
NE-Lader wendet OSFIXUPs nicht an (die Befehle bleiben echt), manche
Selbstlader tun es aber selbst. `fp_int` (`gui/k16x.c`, aus `dos_int1`
gerufen) macht es jetzt wie WIN87EM in WfW 3.11 (gemessen, R_KRNL
`KERNEL.FpEmu`): aus `CD 34+n m` wird `90 D8+n m`, aus `CD 3C e m`
`90 Präfix D8+(e&7) m` (Bits 7–6 von e: DS, CS, SS, ES), danach wird
der Befehl neu ausgeführt; `INT 3Dh` (FWAIT allein) bleibt stehen und
kehrt nur zurück. Die Meldung „Condition #5000-WALINIT-176“ von
CorelDRAW ändert das nicht (in WfW 3.11 startet CorelDRAW mit demselben
Installationsbaum und derselben Registrierung) – offen. Kurz davor sucht
Microsofts OLE2.DLL die Klassenkennung als Datei (Anmeldung als
OLE-Automatisierungsserver über RegisterActiveObject); das ist aber
nicht die Ursache: R_OLE Teil 8 (`R_OLE /8`, damals nur mit OLE2DISP.DLL)
liefert mit Microsofts DLLs in WfW 3.11 und AT-DOS dieselben Werte.
Die Spur (GUITRACE=1/2) bricht bei CorelDRAW ab, sobald Code aus einem
bei Bedarf nachgeladenen Segment (Selbstlader) einen verfolgten Import
ruft (tr_post kehrt nach 0000:0000 zurück) – auch offen.

## OLE 2 Stufe 1: Programme mit OLE 2 starten (14.12.2026, 6.6)

Freigegeben vom Nutzer („Was muss, muss.“, 14.12.2026), stufenweise:
erst starten, dann Einbetten. Anlass aus den Archivprogrammen: TextPad
3.1 meldete „OLE-Initialisierungsfehler 0xffff“ (lädt OLE2.DLL und
COMPOBJ.DLL nach), KwikDraw 3.02 (MFC 2.5 mit MFCOLEUI.DLL) fand die
Module nicht.

- **Eingebaute Module COMPOBJ, OLE2, STORAGE** (`gui/ole2.c`, mit
  `GXFLAGS`; Ordinalzahlen aus den .spec-Dateien von Wine-20020228,
  Versionsnummer 23.824 aus dessen `ole2ver.h`, Code eigen – Wine leitet
  16 Bit nur an seine 32-Bit-OLE weiter). Echt: CoBuildVersion/
  OleBuildVersion, Co/OleInitialize und -Uninitialize, CoGetMalloc
  (IMalloc über globale Blöcke), Klassenregister des Programms
  (CoRegisterClassObject, CoGetClassObject, CoCreateInstance auf eigene
  Klassen), GUID-Texte (StringFromCLSID, CLSIDFromString …),
  CoDosDateTimeToFileTime und zurück, CoFileTimeNow, OleDuplicateData,
  ReleaseStgMedium, die IIDs als Datenexporte (`ole_data`, eine Tabelle,
  kein Spur-Thunk davor). Alles andere – Einbetten, Monikers,
  Verbunddateien (StgCreateDocfile …), Zwischenablage und Ziehen über
  OLE – antwortet mit den Fehlercodes des 16-Bit-SDK (E_NOTIMPL
  80000001h, REGDB_E_CLASSNOTREG, DoDragDrop DRAGDROP_S_CANCEL) und setzt
  Ausgabezeiger auf 0; die Programme schalten diese Teile dann ab.
- **Methoden fremder Objekte** (IClassFactory, IUnknown des Programms)
  ruft `call16c` in gcrt.asm: FAR CDECL mit dem Objekt zuerst, DS des
  Zielcodes. Eigene Objekte (IMalloc) sind APIC-Funktionen.
- **Echtes OLE 2 geht vor**: Office 4.x bringt OLE2.DLL, COMPOBJ.DLL und
  STORAGE.DLL von Microsoft mit. Findet der Suchweg (Windows-,
  System-, Programmverzeichnis, PATH) eine COMPOBJ.DLL oder ist sie
  geladen, gelten alle drei Module als nicht eingebaut (`exp_builtin`,
  neu geprüft bei jedem `w16_load`) – wie „native,builtin“ bei Wine;
  GUI.LOG vermerkt „OLE 2 von Microsoft“. Gemischt geht nicht: die
  echten DLLs rufen sich über Interna.
- Diskette 3 war mit dem größeren GUI.EXE voll: SYSINFO.EXE liegt jetzt
  auf Diskette 5 (`HDDOS5`).

Geprüft in QEMU (16 MB): TextPad 3.1 installiert, startet mit der
Liesmich-Datei und „Tip des Tages“ ohne OLE-Fehler und endet sauber;
KwikDraw startet bis zum Hauptfenster, „Edit > Insert OLE Object“ zeigt
den Dialog aus MFCOLEUI (leere Liste – keine Server angemeldet), Ende
sauber; mit einer Attrappe COMPOBJ.DLL in `\DOS\SYSTEM` nimmt der
Lader die Datei statt der eingebauten Module. Testreihe unverändert
(41), Notepad pixelgleich. Stufe 2 (Verbunddateien nach Wines
`storage.c`, Registrierung der Server, Einbetten) folgt – Verbunddateien
im nächsten Abschnitt.

## OLE 2 Stufe 2: Verbunddateien und Speicherströme (14.12.2026, 6.6)

Freigabe wie Stufe 1 („nimm aus Wine alles, was hilft“). STORAGE.DLL
ist jetzt echt (`gui/stg.c`, gemeinsame Kopfdatei `gui/ole2.h`); das
Format nach [MS-CFB] und [MS-OLEDS], nachgelesen in `storage.c`/
`storage32.c` von Wine-20020228 (X11), Code eigen.

- **Verbunddateien** (StgCreateDocfile, StgOpenStorage,
  StgCreateDocfileOnILockBytes, StgOpenStorageOnILockBytes,
  StgIsStorageFile/-ILockBytes, StgSetTimes): die ganze Datei wird beim
  Öffnen in globale Blöcke gelesen (Kopf, FAT über DIFAT, Verzeichnis,
  Mini-FAT, Mini-Strom; Version 3 und 4, Bäume mit Schleifenschutz) und
  bei Commit am Stück neu geschrieben (Version 3, 512-Byte-Sektoren,
  Ströme unter 4096 Byte im Mini-Strom, Geschwisterbaum ausgeglichen
  rot-schwarz in der Sortierung von [MS-CFB]). Direkt- und
  Transaktionsmodus (Revert des Stamms liest neu), DELETEONRELEASE,
  temporäre Datei bei Namen NULL, bis 16 Dateien und 700 Einträge je
  Datei offen. IStorage (alle 18 Methoden, CopyTo/MoveElementTo über
  die Schnittstellen, also auch zwischen fremden Objekten), IStream
  (14), IEnumSTATSTG.
- **Speicherströme**: CreateStreamOnHGlobal, CreateILockBytesOnHGlobal,
  GetHGlobalFromStream/-ILockBytes; Verbunddateien auf fremden
  ILockBytes rufen deren Methoden.
- **Klasse und Format**: ReadClassStg/WriteClassStg, ReadClassStm/
  WriteClassStm, Read/WriteFmtUserTypeStg (Strom „\1CompObj“ nach
  [MS-OLEDS] 2.3.8), SetConvertStg, OleSave (wie Wine: GetClassID,
  WriteClassStg, Save, Commit). Neue Ordinalzahlen OLE2 20 ReadClassStm,
  STORAGE 6/7.
- Diskette 3 war wieder voll: CONHOST.EXE und NET.EXE liegen jetzt auf
  Diskette 5 (`HDDOS5`).
- Objekte (Speicher, Ströme, Aufzählungen) liegen in einem Vorrat von
  400 Plätzen; endet ein Programm, ohne sie freizugeben, räumt der
  nächste Aufruf sie ab.

Geprüft in QEMU mit `gui/demo/r_stg.c` (R_STG.EXE, lädt die drei Module
über LoadLibrary): Anlegen, Schreiben, Seek/SetSize, Unterspeicher,
Klasse, FmtUserType, Fehlercodes, Ändern/Umbenennen/Löschen, Speicher-
ströme, Verbunddatei auf ILockBytes, temporäre Datei; dazu vier echte
Office-Dateien aus den Testdaten von Apache POI (nur unter
/tmp/claude-0, Word/Excel bis 898 KB mit verschachteltem ObjectPool):
ganz gelesen, per CopyTo kopiert. Die geschriebenen Dateien liest
`olefile` (Python) streng ohne Befund, alle Ströme byte-gleich mit den
Vorlagen. Testreihe unverändert (42 = 41 + R_PAL8 ohne Ist), Notepad
pixelgleich.

**Anmeldung der Klassen** (`gui/olereg.c`, 14.12.2026): COMPOBJ
CLSIDFromProgID, ProgIDFromCLSID, CoGetTreatAsClass, CoTreatAsClass,
CoIsOle1Class; OLE2 GetClassFile (Klasse aus der Verbunddatei, sonst
über die Endung `.ext` -> ProgID -> CLSID), OleRegGetUserType
(AuxUserType\n, sonst voller Name), OleRegGetMiscStatus
(MiscStatus\Aspekt, sonst MiscStatus), OleRegEnumVerbs (IEnumOLEVERB
über `CLSID\{..}\Verb\n` = „Name,Menüflags,Attribute“, Namen über
den IMalloc der Task). Liest HKEY_CLASSES_ROOT aus `gui/reg.c`, also
auch, was Programme per .REG anmelden (`GUI /REG`). Schlüssel nach der
Doku des OLE-2-SDK, nachgelesen in Wine-20020228 `compobj.c`/`ole2.c`.
R_STG Teil 3 legt eine Testklasse an, fragt alles ab (auch Fehlercodes
CO_E_CLASSSTRING, REGDB_E_CLASSNOTREG, MK_E_INVALIDEXTENSION) und löscht
sie wieder; in QEMU alles wie erwartet, Testreihe 42, Notepad
pixelgleich.

**Querruf zwischen Win16-Tasks** (`gui/olerpc.c`, 15.12.2026): Ein
OLE-Server als EXE ist eine eigene Win16-Task. Alle Tasks liegen in
GUI.EXE in einem Adressraum, Zeiger gelten also überall – aber eine
Methode muss auf dem Stapel ihrer Task laufen (SS = DS des Servers, die
Methoden laden DS aus SS), ein direkter Aufruf vom Stapel des Containers
geht nicht. Wine-20020228 hilft hier nicht (`rpc.c`/`marshal.c` dort nur
Attrappe), daher eigen, nach dem Muster von SendMessage an eine andere
Task (`user.c`, `process_sent`):
- Der Container bekommt statt des Server-Objekts einen **Stellvertreter**
  (`struct px`, eine vtbl mit 24 Einsprüngen für alle Schnittstellen).
  Ein Aufruf kopiert this und die Argumentworte (cdecl, feste Zahl je
  Methode aus der Tabelle `ifs[]`) in einen Auftrag auf dem eigenen
  Stapel, hängt ihn in die Schlange der Ziel-Task (`xq[]`,
  `ole_xpend[]`) und wartet.
- Die Ziel-Task arbeitet Aufträge in `process_sent` ab, also in
  GetMessage/PeekMessage/SendMessage und beim Warten auf eigene
  Querrufe – so gehen Rückrufe während eines Aufrufs (DoVerb ->
  IOleClientSite::SaveObject im Container -> IPersistStorage::Save
  wieder im Server).
- Schnittstellen in Argumenten (IN), Ausgaben (OUT, auch mit riid und
  Felder aus IEnum::Next) und STGMEDIUM.pUnkForRelease werden je
  Schnittstelle eingepackt; kehrt ein Stellvertreter zu seiner Task
  zurück, gilt wieder das echte Objekt. QueryInterface und AddRef
  beantwortet der Stellvertreter selbst. Objekte der GUI (IStorage,
  IStream, IMalloc aus `stg.c`/`ole2.c`) laufen in jeder Task und
  werden nicht eingepackt. Abgedeckt: IUnknown, IClassFactory,
  IOleObject, IDataObject, IAdviseSink(2), IOleClientSite,
  IViewObject(2), IPersist(Storage/File/Stream), IRunnableObject,
  IOleContainer/IOleItemContainer, IEnumUnknown/FORMATETC/OLEVERB/
  STATDATA; In-Place-Schnittstellen noch nicht (E_NOINTERFACE).
- Stirbt der Server, kehren wartende Aufrufe mit RPC_E_SERVER_DIED
  zurück; beim Task-Ende verlieren seine Stellvertreter ihr Ziel und
  seine Klassen (CoRegisterClassObject) werden abgemeldet.
- **CoGetClassObject** startet jetzt Server: `InprocServer` per
  LoadLibrary und DllGetClassObject, `LocalServer` per WinExec mit
  „/Embedding“ und wartet bis 30 s, bis die Klasse angemeldet ist
  (CO_E_SERVER_EXEC_FAILURE sonst).
- Nebenbei: `gcs_hi` (Grenze der GUI-Codesegmente, `gui/main.c`) reichte
  nur bis `exports_TEXT`; `ole2`, `stg`, `olerpc` und die anderen
  GXFILES dahinter galten nicht als GUI-Code. Jetzt bis vor das erste
  ferne Datensegment (`main13_DATA`, build.sh prüft die Reihenfolge).
Test: `gui/demo/r_ole.c` (Container) mit `gui/demo/r_olesv.c` (Server,
schreibt seine Task in CF_TEXT und den Strom „Daten“): CoCreateInstance
startet R_OLESV, QueryInterface, InitNew, SetClientSite, Advise, DoVerb
mit SaveObject/ShowObject/OnShowWindow als Rückruf (jeweils in der Task
des Containers), GetUserClassID, GetExtent, GetData (Text aus der Task
des Servers), Close mit OnClose; danach enden beide sauber. In QEMU wie
erwartet, Testreihe 42, Notepad pixelgleich.

**Standard-Handler und Bildcache** (`gui/oledh.c`, 15.12.2026): OLE2
OleCreateDefaultHandler (59), CreateDataCache (69), OleCreate, OleLoad,
OleRun, OleIsRunning, OleLockRunning, OleSetContainedObject, OleDraw (58,
in C `Ole2Draw`, weil OLECLI ein OleDraw hat). Ein eingebettetes Objekt
ist im Container zuerst nur der Handler: Klasse, IStorage und ein Bild
(Metadatei aus dem Strom „\2OlePres000“, Aufbau nach der offenen
Spezifikation [MS-OLEDS] 2.3.4), das er ohne Server zeichnet
(IViewObject2::Draw, MM_ANISOTROPIC in das Rechteck). DoVerb, OleRun und
Daten, die nur der Server hat, starten den Server (CoCreateInstance,
InitNew bzw. Load auf denselben Speicher, SetClientSite, SetHostNames,
eigene Advise-Senke); dann reicht der Handler IOleObject, IDataObject
und IPersistStorage weiter und holt nach DoVerb, Update, OnSave/
OnDataChange und vor dem Speichern ein neues Bild (CF_METAFILEPICT,
Metadatei kopiert). Save schreibt danach den Bildstrom; ohne Server und
mit neuem Speicher kopiert er den alten (CopyTo). OnClose des Servers
baut die Verbindung beim nächsten Aufruf ab. Die Senke des Handlers
läuft in der Task des Servers; Client-Site und Senken des Containers
ruft er daher über `ole_tcall` in dessen Task. Innerer IUnknown für
Aggregation (Handler-DLLs), IOleCache(2) mit einem Bild (Cache, Uncache,
InitCache, SetData). ReleaseStgMedium gibt TYMED_MFPICT frei. Aufbau
nach Wine-20020228 `defaulthandler.c`/`datacache.c` als Landkarte (dort
startet der Handler keinen Server), Code eigen.
Test: R_OLE Teil 2 mit R_OLESV (liefert jetzt auch CF_METAFILEPICT,
linke Hälfte schwarz): OleCreate startet den Server, DoVerb mit
SaveObject über den Handler, OleDraw in ein Speicher-DC (links schwarz,
rechts weiß), OleSave, Close mit OnClose, danach läuft nichts mehr; die
Datei hat „\2OlePres000“ und „Daten“; OleLoad ohne Server: GetExtent
2000×1000 aus dem Bild, OleDraw gleich, GetData CF_METAFILEPICT aus dem
Cache, Server weiter aus; DoVerb startet ihn neu (Load). In QEMU wie
erwartet, Testreihe 42, Notepad pixelgleich. CLOCK.EXE auf Diskette 5
(Diskette 3 voll). Offen: Verknüpfungen (Moniker, OleCreateLink*),
OLE-Zwischenablage (seit Stufe 3, unten) und Ziehen, In-Place-Aktivierung, OLE2DISP.

**KwikDraw 3.02 bettet ein** (15.12.2026): „Edit > Insert OLE Object“
(Dialog aus MFCOLEUI.DLL) listet die Klassen jetzt ohne angehängte
CLSID – OLE2UI schreibt „Name\t{CLSID}“ in ein Listenfeld mit
LBS_USETABSTOPS und einem Tabstopp weit rechts; das Listenfeld kannte
keine Tabstopps (LB_SETTABSTOPS wurde nur bestätigt). Jetzt zeichnet
`lb_tabs` (`gui/dlg.c`) die Stücke an den Tabstopps (Dialogeinheiten
× 2 Pixel, Vorgabe alle 32 Einheiten, bis 16 Stellen im Segment des
Listenfelds, `LBTAB`). Einfügen startet KwikDraw als Server (dieselbe
Task bedient ihn, MDI-Fenster „KWIK Document in Kwik1“), Zeichnen und
„Close“ bringen das Bild zurück in den Container. Dabei behoben: das
Rechteck von IViewObject::Draw/OleDraw gilt in logischen Einheiten des
DC (KwikDraw zeichnet mit eigener Abbildung) – der Handler rechnet es
mit LPtoDP in Gerätepunkte um, bevor er MM_ANISOTROPIC setzt; vorher
lag das Bild außerhalb. In QEMU geprüft (Bildschirmfoto: Rechteck im
Objekt), R_OLE unverändert.

## OLE 2 Stufe 3: Zwischenablage (15.12.2026, 6.6)

`gui/oleclip.c`: OleSetClipboard, OleGetClipboard, OleFlushClipboard,
OleIsCurrentClipboard, OleQueryCreateFromData, OleCreateFromData.

- **Setzen**: OleSetClipboard zählt die Formate des IDataObject auf
  (EnumFormatEtc, gleiche Formate zusammengefasst) und legt sie als
  verzögerte Formate in die gewöhnliche Ablage (`clipbd.c`,
  SetClipboardData(f, 0)). Besitzer ist ein unsichtbares Fenster der
  eingebauten Klasse „#OLECLIP“ (`cl[13]` in user.c) in der Task des
  Aufrufers.
- **Liefern**: WM_RENDERFORMAT läuft in der Task des Fragenden; das
  Fenster holt die Daten über den Querruf (`ole_tcall`) in der Task des
  Objekts: HGLOBAL, Metadatei (CF_METAFILEPICT) und GDI-Objekt wie
  geliefert (gehören sie weiter dem Objekt – pUnkForRelease –, als Kopie,
  Metadatei mit CopyMetaFile), TYMED_ISTORAGE („Embedded Object“,
  „Embed Source“) als Verbunddatei auf einem HGLOBAL (ILockBytes,
  GetDataHere, sonst GetData + CopyTo), TYMED_ISTREAM ebenso.
  Programme ohne OLE lesen damit alles, was als HGLOBAL angeboten wird.
  WM_RENDERALLFORMATS (Fenster wird zerstört) liefert alles,
  WM_DESTROYCLIPBOARD gibt das Objekt frei; endet die Task, vergisst
  `ole_clip_task_end` es.
- **Lesen**: OleGetClipboard gibt der setzenden Task ihr eigenes Objekt
  zurück (anderen Tasks über einen Stellvertreter des Querrufs), sonst
  ein Objekt der GUI, das die gewöhnliche Ablage als IDataObject zeigt
  (GetData als Kopie bzw. Verbunddatei/Strom über die Kopie, Metadatei
  und Bitmap mit pUnkForRelease, EnumFormatEtc mit geschätztem TYMED,
  GetDataHere für IStorage).
- **Einfügen**: OleQueryCreateFromData meldet S_OK, wenn „Embed Source“
  oder „Embedded Object“ als IStorage da ist; OleCreateFromData kopiert
  es in den Speicher des Containers (GetDataHere, sonst GetData + CopyTo)
  und lädt es mit OleLoad – der Handler zeichnet aus dem mitgebrachten
  Bildstrom, ohne Server. Statische Objekte (OleCreateStaticFromData)
  seit 26.12.2026, siehe „OLE-Reste 6.8“.

Herkunft: Ablauf nach Wine-20020228 `dlls/ole32/clipboard.c`
(X11-Lizenz) als Landkarte, Code eigen.
Test: R_OLE Teil 3 – eigenes IDataObject (CF_TEXT, CF_METAFILEPICT,
„Embedded Object“ aus der Datei von Teil 2) in die Ablage, CF_TEXT über
GetClipboardData (verzögert geliefert), OleGetClipboard gibt das eigene
Objekt, OleCreateFromData fügt ein und zeichnet ohne Server; R_OLESV
liest mit Verb 1 die Ablage aus seiner Task (OleGetClipboard über den
Stellvertreter, GetClipboardData über WM_RENDERFORMAT zurück in die Task
von R_OLE); nach OleFlushClipboard liegen die Daten fest in der Ablage,
das Objekt ist frei (Zähler wieder 1), OleGetClipboard liefert das
GUI-Objekt (4 Formate mit CF_OEMTEXT, IStorage richtig geschätzt),
Einfügen klappt auch daraus; OleSetClipboard(NULL) leert. KwikDraw:
eingebettetes Objekt mit Edit > Copy/Paste verdoppelt (Bildschirmfoto).
In QEMU wie erwartet.

## OLE 2 Stufe 4: Moniker und laufende Objekte (15.12.2026, 6.6)

`gui/olemon.c`: CreateFileMoniker, CreateItemMoniker, CreateAntiMoniker,
CreatePointerMoniker, CreateGenericComposite, CreateBindCtx,
GetRunningObjectTable, MkParseDisplayName, BindMoniker,
MonikerRelativePathTo, MonikerCommonPrefixWith, OleSaveToStream,
OleLoadFromStream (OLE2 22, 25, 44–47 neu in `ordinals.txt`).

- **Moniker** sind Objekte der GUI (laufen in jeder Task): Datei,
  Element („!Teil1“), zusammengesetzt (bis 8 Teile, flach), Anti und
  Zeiger. IMoniker mit Anzeigename, IsEqual/Hash über den Anzeigenamen
  (Groß/klein egal), ComposeWith (Anti hebt den letzten Teil auf),
  Reduce = selbst, Inverse = Anti, RelativePathTo liefert den anderen
  (absolut, MK_S_HIM), IsSystemMoniker. Speichern als IPersistStream wie
  OLE 2 (CLSID {00000303/304/305/309-…}, Dateimoniker mit cAnti,
  ANSI-Pfad, FFFFh, DEADh und 20 Byte Rest wie in [MS-OLEDS]; ein
  Unicode-Teil aus Win32 wird beim Laden übersprungen).
- **ROT**: eine Tabelle für alle Tasks (32 Plätze), Vergleich über den
  Anzeigenamen; GetObject gibt Objekte anderer Tasks über einen
  Stellvertreter des Querrufs heraus; endet eine Task, fallen ihre
  Einträge weg (`ole_mon_task_end`).
- **Binden**: erst die ROT; sonst startet der Dateimoniker den Server
  der Dateiklasse (GetClassFile, CoCreateInstance, IPersistFile::Load
  mit grfMode aus dem Bindekontext, Objekt im Bindekontext vermerkt),
  der Elementmoniker bindet den Moniker links von sich an
  IOleItemContainer und ruft GetObject; zusammengesetzt bindet den
  letzten Teil mit dem Rest als linkem Moniker. BindToStorage öffnet
  beim Dateimoniker die Verbunddatei, beim Element GetObjectStorage.
- **MkParseDisplayName** fragt seit 26.12.2026 die Objekte über
  IParseDisplayName („OLE-Reste 6.8“); kennt es keines, bleibt es bei
  Datei bis zum ersten „!“, dann je „!“ ein Element.

Herkunft: Aufbau nach Wine-20020228 `filemoniker.c`, `itemmoniker.c`,
`compositemoniker.c`, `antimoniker.c`, `bindctx.c`, `moniker.c`
(X11-Lizenz) als Landkarte, Code eigen.
Test: R_OLE Teil 4 – Datei-, Element- und zusammengesetzter Moniker
(MKSYS 2/4/1, Anzeigename „Pfad!Teil1“), MkParseDisplayName ergibt
denselben (IsEqual, Hash), Speichern/Laden über einen Strom, Anti hebt
das Element auf; eigener IOleItemContainer unter dem Dateimoniker in
der ROT, BindMoniker auf „R_OLE.DOC!Teil1“ liefert das IDataObject aus
Teil 3; R_OLESV bindet mit Verb 2 denselben Namen aus seiner Task
(Container und Daten über den Querruf, Text der anderen Task kommt an);
nach Revoke meldet Binden MK_E_CANTOPENFILE; ein Dateimoniker auf die
Verbunddatei aus Teil 2 startet R_OLESV (jetzt mit IPersistFile) und
liefert ein IOleObject der Testklasse, BindToStorage öffnet die Datei.
In QEMU wie erwartet. CONTROL.EXE liegt seitdem auf Diskette 5
(Diskette 3 voll). Offen: Verknüpfungen (seit Stufe 5, unten),
Ziehen, In-Place-Aktivierung, OLE2DISP.

## OLE 2 Stufe 5: Verknüpfungen (15.12.2026, 6.6)

OleCreateLink (OLE2 11, neu), OleCreateLinkToFile, OleCreateLinkFromData,
OleQueryLinkFromData und IOleLink im Standard-Handler (`gui/oledh.c`):
Eine Verknüpfung ist ein Handler mit Moniker statt eigener Daten.

- **Binden**: der Handler bindet die Quelle mit BindMoniker an
  IOleObject (läuft sie, aus der ROT, sonst startet der Dateimoniker den
  Server), meldet sich als Advise-Senke an und holt das Bild; Speicher
  und Client-Site der Quelle bleiben unberührt. Close und
  UnbindSource lösen nur die Verbindung, die Quelle wird nicht
  geschlossen.
- **Speichern**: GetClassID liefert CLSID_StdOleLink {00000300-…},
  OleSave schreibt sie in den Speicher; dazu der Strom „\1Ole“ nach
  [MS-OLEDS] 2.3.3 (Version 02000001h, Flags 1, Aktualisierung,
  Größen jeweils + 4, absoluter Moniker als CLSID + Daten, -1, Klasse der
  Quelle, leerer Name, Zeiten 0) und das Bild „\2OlePres000“. OleLoad
  erkennt StdOleLink, liest Moniker und Klasse (ein relativer Moniker
  wird gelesen, aber der absolute gilt) und zeichnet ohne Quelle.
- **IOleLink**: Update-Optionen, Source-Moniker und -Anzeigename
  (setzen über MkParseDisplayName), BindToSource, BindIfRunning (nur wenn
  der Moniker in der ROT steht), GetBoundSource, UnbindSource, Update.
- **Aus Daten**: „Link Source“ (IStream mit Moniker und Klasse) aus
  einem IDataObject, z. B. der Ablage.

Herkunft: Format nach der offenen Spezifikation [MS-OLEDS]; Ablauf nach
der Dokumentation des OLE-2-SDK (Wine-20020228 hat dafür nur Attrappen),
Code eigen.
Test: R_OLE Teil 5 – OleCreateLinkToFile auf die Verbunddatei aus
Teil 2 startet R_OLESV über den Dateimoniker, Bild links schwarz,
IOleLink mit Quellname; OleSave: Klasse StdOleLink, „\1Ole“ und Bild,
kein „Daten“; Close löst; OleLoad zeichnet ohne Quelle, Update bindet
neu, UnbindSource löst; OleQueryLinkFromData/OleCreateLinkFromData über
„Link Source“ aus dem eigenen IDataObject. In QEMU wie erwartet.
Offen: Ziehen (seit Stufe 6, unten), In-Place-Aktivierung, OLE2DISP,
relative Moniker.

## OLE-Reste 6.8 (26.12.2026)

- **IEnumMoniker** (`gui/olemon.c`): `IMoniker::Enum` zählt die Teile eines
  zusammengesetzten Monikers auf, vorwärts oder rückwärts; einfache Moniker
  geben wie OLE 2 keinen Aufzähler. `IRunningObjectTable::EnumRunning`
  liefert die laufenden Objekte (die ROT merkt sich dazu den Moniker,
  bei fremden eine Kopie in der eigenen Task). Next, Skip, Reset und Clone.
- **IParseDisplayName**: `MkParseDisplayName` nimmt den längsten Dateinamen,
  den es gibt (Platte oder ROT), und gibt den Rest an das Objekt: erst das
  laufende aus der ROT, dann die Klasse der Datei, zuletzt die geladene
  Datei. Bei einem Element fragt es den Container links davon.
  `@ProgID!Name` geht an das Klassenobjekt. Versteht keines den Rest, gilt
  die alte Zerlegung an den „!“. Querruf für beide Schnittstellen in
  `gui/olerpc.c`.
- **Statische Objekte** (`gui/oledh.c`): `OleCreateStaticFromData` macht aus
  Metadatei, DIB oder Bitmap ein Objekt, das nur aus seinem Bild besteht
  (Klasse `{00000315-…}` bzw. `{00000316-…}`, eine Bitmap wird zum DIB,
  gesichert in `\2OlePres000`; beim Laden zählt auch der Strom `CONTENTS`).
  Verben hat es keine, `DoVerb` meldet `OLE_E_STATIC`.
  `OleQueryCreateFromData` meldet `OLE_S_STATIC`, wenn die Quelle nur ein
  Bild hat. Für Win32-Programme ebenso, dort auch
  `OleQueryCreateStaticFromData`.
- Nebenfund: `StretchDIBits` nahm bei DIBs mit altem Kopf
  (BITMAPCOREHEADER) eine falsche Höhe für den Ausschnitt.

Geprüft in QEMU: R_OLE Teil 9 (`t9.*`), Testreihe RUNALL ohne ungeklärte
Fälle, W32OTEST (`statisch.*`). Kein Lauf unter Windows 3.1 oder Wine, die
Erwartungen stammen aus der OLE-2-Dokumentation.

## Objekt-Manager (26.12.2026, 6.8)

`PACKAGER.EXE` (`gui/packager/`, eigener Code) ist ein OLE-2-Server für die
Klasse `Package` `{0003000C-0000-0000-C000-000000000046}`; Bedienung in
`docs/GUI-NATIV.md` „Zubehör 6.8“.

- **Anmeldung**: `gui/reg.c` (`pk_seed`) trägt die Klasse beim ersten Zugriff
  auf die Registrierung ein, wenn ihr `LocalServer` fehlt. Damit steht
  „Paket“ in den Dialogen „Objekt einfügen“. Liegen die OLE-DLLs von
  Microsoft auf der Platte, kommt `Package\protocol\StdFileEditing` dazu
  (`reg_ole1`, siehe „OLE 1“).
- **OleCreateFromFile** (`gui/oledh.c`): hat die Datei keinen OLE-Server,
  wird sie ein Paket (`IPersistFile::Load` liest sie ein).
- **Daten** im Strom `\1Ole10Native`: Länge, 2, Beschriftung, Symboldatei,
  Symbolnummer, Art (3 Datei mit Name und Inhalt, 1 Befehlszeile).
- **Verb 0** legt die Datei unter ihrem Namen in TEMP ab und öffnet sie mit
  dem zugeordneten Programm. Bis das endet, sieht der Objekt-Manager jede
  Sekunde nach Größe und Zeit; nach einer Änderung liest er sie neu ein und
  lässt den Container speichern (`SaveObject`, `OnSave`). Danach löscht er
  sie. Das Starten geschieht erst, wenn `DoVerb` zurück ist.
- **Symbole statt Inhalt** (`gui/oleicon.c`):
  `OleMetaFilePictFromIconAndLabel`, `OleGetIconOfFile` und
  `OleGetIconOfClass` waren nur Stummel. Metadatei mit Symbol, dem
  Kommentar „IconOnly“ und Beschriftung in höchstens zwei Zeilen.
- **OleCreateFromData** (`gui/oleclip.c`): bringt die Ablage keinen
  Bildstrom mit, nimmt es das Bild aus der Metadatei daneben (`InitCache`);
  vorher blieb das Objekt bis zum ersten Aktivieren leer.

Geprüft in QEMU mit R_PKG (`docs/WIN16-TEST.md`): Datei einfügen, öffnen,
ändern, zurückspeichern, Beschriftung und Symbol ändern, Speichern und
Laden, über die Zwischenablage (200.001 Byte, danach bytegleich
herausgespeichert), Befehlszeile, Datei ohne Programm, englisch. Nicht
geprüft: Office als Container und ein Vergleich mit Paketen, die Windows
selbst gespeichert hat. Ziehen von Dateien auf das Fenster geht nicht.

### OLE 1 (28.12.2026, 6.8, Entscheidung des Nutzers)

Die OLE-2-DLLs von Microsoft (das Setup von Delphi 1.0 bringt sie mit)
sprechen die Klasse `Package` nie über OLE 2 an, sondern über das Protokoll
von OLE 1, `StdFileEditing` über DDE. Den Ablauf hat ein kleines
Mithörprogramm unter Windows 3.11 am dortigen Objekt-Manager
aufgezeichnet, `PACKAGER.EXE` bildet ihn nach (`DdeProc`, unsichtbares
Fenster `PackagerDdeClass`, nur mit `-Embedding`):

1. Start mit `-Embedding`, der Kunde ruft INITIATE `Package`/`OLEsystem`.
2. EXECUTE `[StdNewDocument("Package","Name")]` oder
   `[StdEditDocument("Name")]`, dann TERMINATE.
3. INITIATE `Package`/`Name`. Der Kunde schickt beim Bearbeiten die Daten mit
   POKE `Native`, abonniert `/Save` und `/Close` je für `Native` und
   CF_METAFILEPICT und nennt mit POKE `StdHostNames` Programm und Dokument.
4. EXECUTE `[StdShowItem("")]` oder `[StdDoVerbItem("",n,TRUE,FALSE)]`.
5. Geändertes geht als DATA `/Save` (Aktualisieren) oder `/Close` (Beenden)
   zurück, danach TERMINATE. Schließt der Container zuerst, kommt
   `[StdCloseDocument]`.

„Von Datei erstellen“ startet `-Embedding DATEI`, der Dateiname ist das
Thema, der Kunde holt Bild und Daten mit REQUEST. `Native` ist der Inhalt
von `\1Ole10Native` ohne das Längenfeld. Das Programm endet erst, wenn der
Kunde TERMINATE beantwortet hat (höchstens 10 s), sonst verschwänden die
Blöcke mit den Daten. Verknüpfungen (`StdOpenDocument`) lehnt es ab.

Dabei gefunden, alle vier unabhängig vom Objekt-Manager:

- **Aktivieren fremder Fenster**: WM_ACTIVATE, WM_ACTIVATEAPP und
  WM_NCACTIVATE an ein anderes Programm schickt Windows sofort, wir legen sie
  in dessen Schlange. Wartete es gerade mit einem Nachrichtenfilter oder in
  einem OLE-Aufruf, hielt es sich noch für aktiv, gab dem neuen Objekt den
  Fokus und deckte den Server zu. `act_flush` (`gui/user2.c`) stellt sie
  dort jetzt gleich zu. R_WAIT `USER.Fremd.*`.
- **Zeitgeber** bleiben nicht länger übrig, wenn ihr Fenster oder Programm
  endet. Der des alten Objekt-Managers traf vorher das nächste Fenster mit
  derselben Nummer und schloss es. R_WAIT `USER.Timer.*`.
- **Eingebautes OLE 2**: Ein neu eingefügtes, dann geändertes und
  geschlossenes Objekt war beim nächsten Öffnen leer, wenn der Container es
  dazwischen nicht neu lud: `run` rief wieder `InitNew` statt `Load`
  (`gui/oledh.c`, `loaded`).
- **IsBadReadPtr & Co.** lasen von der Segmentgrenze nur 16 Bit, Blöcke über
  64 KB galten als ungültig, Microsofts OLE lehnte größere Pakete ab.
  R_KRNL `KERNEL.Gross.*`.

Geprüft in QEMU mit OLE2DEMO aus Delphi, je mit den Microsoft-DLLs und mit dem
eingebauten OLE 2: einfügen, importieren, aktivieren und in den Notizen
ändern, bearbeiten, „Von Datei erstellen“ mit 303.872 Byte, speichern,
öffnen, bytegleich herausgespeichert; mit den Microsoft-DLLs auch zwei Pakete
gleichzeitig und Container schließen bei offenem Objekt-Manager. R_OLE liefert
vor und nach der Änderung dieselben 474 Zeilen, Win16-Testreihe 0 ungeklärt,
Win32-Reihen A, G, K, L, O, R, T, U unverändert.

## Funde aus den Beispielen von Visual C++ (27.12.2026, 6.8)

- **Listen mit `LBS_OWNERDRAWVARIABLE`** (`gui/dlg.c`): jede Zeile hat
  ihre eigene Höhe, `WM_MEASUREITEM` kommt beim Einfügen je Eintrag und
  nicht mehr einmal beim Anlegen – ein Programm, das dort schon seinen
  Eintrag erwartet, teilte sonst durch 0. `LB_SETITEMHEIGHT` und
  `LB_GETITEMHEIGHT` gelten je Zeile, Rollen und Treffer rechnen damit.
  Kombinationsfelder legen ihre Liste weiter mit fester Höhe an.
- **Bild eingebetteter Objekte** (`gui/oledh.c` `advise`): der
  Standard-Handler meldet sich beim Server jetzt auch mit
  `IDataObject::DAdvise` an, wie der Cache von OLE 2. Vorher kam ein
  neues Bild nur bei `OnSave`, und Server, die beim Bearbeiten im
  Dokument nur `OnDataChange` melden (MFC), ließen das alte stehen.

Gegenprobe: Excel-Tabelle in Word 6 (Office 4.3c) bearbeiten und
verlassen, Win16-Testreihe 0 ungeklärt (QEMU).

## OLE 2 Stufe 6: Ziehen und Ablegen (15.12.2026, 6.6)

RegisterDragDrop, RevokeDragDrop und DoDragDrop in `gui/oleclip.c`:

- **Ziele** stehen je Fenster in einer Tabelle für alle Tasks (32
  Plätze, mit Referenz; doppelt anmelden ergibt
  DRAGDROP_E_ALREADYREGISTERED, Abmelden ohne Anmeldung
  DRAGDROP_E_NOTREGISTERED); endet eine Task, fallen ihre Ziele weg.
- **DoDragDrop** läuft in der Task der Quelle: ein unsichtbares Fenster
  der Klasse „#OLECLIP“ hält die Maus (SetCapture). Je Nachricht fragt
  die Schleife IDropSource::QueryContinueDrag (Esc, Tasten MK_*), sucht
  das Ziel unter der Maus (WindowFromPoint und die Eltern), ruft
  DragEnter/DragOver bzw. beim Wechsel DragLeave, dann GiveFeedback
  (DRAGDROP_S_USEDEFAULTCURSORS: Pfeil bzw. IDC_NO). Tasten- und
  Mausnachrichten sind nur Anlass zum Fragen, andere werden verteilt;
  WM_QUIT bricht ab und wird wieder eingestellt. Beim Ablegen ruft sie
  Drop nur, wenn das Ziel zuletzt eine Wirkung zugesagt hat, sonst
  DragLeave; ohne Ziel liefert sie DRAGDROP_S_DROP mit Wirkung 0.
- **Ziele anderer Tasks** ruft sie über einen Stellvertreter des
  Querrufs (IDropTarget, neu in der Tabelle von `olerpc.c`); das
  IDataObject reist dabei als Stellvertreter mit.

Herkunft: Ablauf nach Wine-20020228 `dlls/ole32/ole2.c` (OLEDD_*,
Fenster „WineDragDropTracker32“; X11-Lizenz) als Landkarte, Code eigen.
Test: R_OLE Teil 6 – zwei eigene Fenster, die Quelle setzt die Maus
selbst (SetCursorPos) und hält die Schleife mit WM_NULL in Gang:
Ablegen (Enter mit dem richtigen Punkt, Over, Drop mit dem Text aus
dem IDataObject, Wirkung Kopieren), Abbrechen (DragLeave,
DRAGDROP_S_CANCEL), daneben (kein Ziel, Wirkung 0), Doppel-/Abmelden;
R_OLESV meldet mit Verb 3 ein Fenster als Ziel an, Ablegen dort liefert
den Text über den Querruf. In QEMU wie erwartet.

## OLE 2 Stufe 7: In-Place-Aktivierung (15.12.2026, 6.6)

Bearbeiten an Ort und Stelle: der Server legt sein Fenster als
Kindfenster ins Dokument des Containers und teilt sich mit ihm die
Menüleiste.

- **Querruf**: IOleWindow, IOleInPlaceObject, IOleInPlaceActiveObject,
  IOleInPlaceUIWindow, IOleInPlaceFrame und IOleInPlaceSite stehen in der
  Tabelle von `olerpc.c` (GetWindowContext gibt Rahmen und Dokument als
  Stellvertreter heraus, SetActiveObject/ResizeBorder nehmen Objekte
  mit). Der Standard-Handler (`oledh.c`) reicht Anfragen nach IOleWindow,
  IOleInPlaceObject und IOleInPlaceActiveObject an den laufenden Server
  weiter.
- **Gemeinsames Menü** (`gui/oleip.c`): OleCreateMenuDescriptor merkt
  Leiste und die sechs Gruppenbreiten (OLEMENUGROUPWIDTHS, ungerade
  Gruppen gehören dem Server), OleSetMenuDescriptor hängt ihn an das
  Rahmenfenster (abhängen mit 0; zweimal anhängen ergibt E_FAIL wie OLE
  2), OleDestroyMenuDescriptor gibt ihn frei. Statt der Haken von OLE 2
  (WH_GETMESSAGE/WH_CALLWNDPROC der Rahmen-Task) fragen dieselben Stellen
  der GUI (`hook_cwp`, `hook_getmsg` in `u16x.c`) die Tabelle:
  WM_INITMENU geht an beide, WM_INITMENUPOPUP und WM_MENUSELECT (Win16:
  Flags in LOWORD von lParam) bestimmen, ob das Popup in einer Gruppe des
  Servers liegt; dann gehen sie und das WM_COMMAND des Menüpunkts
  (lParam 0) per SendMessage an das Fenster des Servers, der Rahmen sieht
  WM_NULL. Befehle aus Kürzeln (HIWORD von lParam 1) bleiben beim Rahmen.
- **Kürzel**: IsAccelerator prüft eine Kürzeltabelle (5 Byte je Eintrag,
  Umschalt/Strg/Alt wie TranslateAccelerator) ohne auszuführen;
  OleTranslateAccelerator ruft damit IOleInPlaceFrame::TranslateAccelerator
  des Containers (über den Querruf), sonst S_FALSE.

Herkunft: Ablauf nach Wine-20020228 `dlls/ole32/ole2.c` (OLEMenu_*,
OleCreateMenuDescriptor, OleSetMenuDescriptor, IsAccelerator; X11-Lizenz)
als Landkarte, Code eigen. Test: R_OLE Teil 7 – Rahmen mit Menü
Datei/Container und Kürzel F5, R_OLESV aktiviert sich mit Verb -5:
Site-Aufrufe in der richtigen Task, Kindfenster aus der Server-Task im
Rahmen, Menü „Datei, Objekt, Container“, Befehl aus dem Objekt-Menü
kommt beim Server an (nach WM_INITMENUPOPUP und nach WM_MENUSELECT),
Befehle aus Datei und aus Kürzeln beim Rahmen, F5 über
OleTranslateAccelerator beim Rahmen (Befehl 300), F6 nicht;
SetObjectRects verschiebt das Kindfenster, UIDeactivate stellt das Menü
des Containers wieder her (danach gehen alle Befehle an den Rahmen),
InPlaceDeactivate zerstört das Fenster; Referenzen enden bei 1. In QEMU
wie erwartet.
Offen: Hilfe mit F1/Umschalt+F1
(ContextSensitiveHelp), MDI-Systemkürzel in OleTranslateAccelerator.

## OLE 2 mit Office 4.3c: Excel-Tabelle in Word 6 (15.12.2026, 6.6)

Gegenprobe mit echtem Office (Office 4.3c deutsch, nur unter /tmp zum
Testen), Microsofts COMPOBJ/OLE2/STORAGE aus dem Suchweg genommen, so
dass Word 6 und Excel 5 unsere eingebauten Module nutzen. Ergebnis:
Einfügen > Objekt > Excel 5.0-Tabelle startet Excel mit /Embedding, die
Tabelle wird In-Place in Word aktiviert (Excel-Symbolleisten und
Bearbeitungsleiste im Word-Rahmen, gemischtes Menü mit „Daten“, Eingaben
gehen in die Zellen). Behoben auf dem Weg dorthin:

- **CLSIDFromString** nimmt wie OLE 2 auch ProgIDs („Excel.Sheet.5“);
  Word gibt sie so weiter (vorher „Server nicht gefunden“).
- **CoGetClassObject** wartet auf einen EXE-Server, solange dessen Task
  lebt, höchstens 3 Minuten (vorher 30 s – Excel braucht in QEMU länger).
  CoRegisterClassObject hält eine Referenz auf die Fabrik und gibt sie
  mit CoRevokeClassObject frei.
- **CoInitialize** zählt je Task: vorher bekam Excel als zweite Task
  S_FALSE und meldete „Objekte verknüpfen und einbetten (OLE) ist nicht
  möglich“.
- **Benachrichtigungshalter** (`gui/oleadv.c`, OLE2 38/39): Excel legt
  die Senken aus IOleObject::Advise und IDataObject::DAdvise darin ab.
  Ohne sie scheiterten beide mit E_OUTOFMEMORY, und Word lehnte die
  In-Place-Aktivierung ab (CanInPlaceActivate S_FALSE, Objekt öffnete
  im eigenen Excel-Fenster). Verhalten nach Wine-20020228
  `dlls/ole32/oleobj.c` (LGPL) als Landkarte, Code eigen; EnumAdvise
  gibt E_NOTIMPL.
- **Gerätekontexte** 24 → 64 Plätze (mehr erlaubt die Kennung 7xxxh
  nicht), in einem eigenen Segment, die Regionen je DC ebenso, erst bei
  Bedarf: Word und Excel halten zusammen 14 eigene DCs (CS_OWNDC) und 10
  Speicher-DCs; danach schlug BeginPaint fehl und Word meldete „Der
  Arbeitsspeicher reicht nicht aus, um die Grafik anzuzeigen“.
- **GDI-Objekte** 192 → 1024 Plätze in einem eigenen Segment (DGROUP
  dadurch 1,5 KB kleiner): CreateFontIndirect gab 0, Excel meldete
  „Nicht genügend Arbeitsspeicher“.
- **DeferWindowPos** sammelt wie Windows und setzt erst in
  EndDeferWindowPos (vorher sofort); gleiches Fenster zweimal wird
  zusammengefasst wie bei Wine.
- Mit `SET GUITRACE=1` steht der Text jeder MessageBox im GUI.LOG.

- Nach dem Deaktivieren (Esc) hängt Excel seine Leisten aus Words
  Rahmen zurück an sein unsichtbares Hauptfenster. `SetParent` legt
  dabei die alte Fläche frei (`expose`), sonst blieb sie grau, weil sich
  die Lage nicht änderte; Word zeichnet danach Leisten, Objektbild (mit
  der neuen Eingabe) und Statuszeile.
- Das leere Listenfeld links oben war Excels versteckte ComboLBox:
  Excel schickt ihr WM_SETREDRAW(TRUE), und unser DefWindowProc setzte
  dabei WS_VISIBLE. Die Liste beantwortet WM_SETREDRAW jetzt selbst wie
  in Windows (Wine `LISTBOX_SetRedraw`) und lässt die Sichtbarkeit in Ruhe.

WordArt 2 in Word 6 (Einfügen > Objekt > Microsoft WordArt 2.0) läuft
In-Place: Leiste, zusammengeführtes Menü, Eingabefenster „Geben Sie
hier Ihren Text ein“, Text ändern und „Ansicht aktualisieren“.
Nötig waren:

- Bitmap-Tabelle der GDI 128 -> 512 Plätze, fern in einem eigenen
  Segment (`bm`, wie `ob`); bei 128 scheiterte schon OBM_COMBO, Word
  meldete dann „Server-Anwendungsprogramm … nicht gefunden“. Volle
  Tabelle steht jetzt im GUI.LOG („Bitmap-Tabelle voll“).
- OLE2-Einträge OleNoteObjectVisible (87, wie CoLockObjectExternal),
  GetConvertStg (82, Bit 4 im Strom „\1Ole“) sowie
  OleConvertIStorageToOLESTREAM(Ex)/OleConvertOLESTREAMToIStorage(Ex)
  (70/71/61/62, nur für OLE-1-Partner: CONVERT10_E_OLESTREAM_FMT) und
  OleRegEnumFormatEtc (91, E_NOTIMPL). WordArt importiert sie, ohne
  Eintrag endete es mit „Aufruf einer fehlenden Win16-Funktion“.
- Fenster mit Besitzer kommen mit dem Besitzer nach vorn (`owned_up`
  in `activate`), Besitzer ist wie in Windows das oberste Fenster über
  dem angegebenen: WordArt gibt Words Dokumentfenster (ein Kind) als
  Besitzer seines Eingabefensters an, danach holt Word sich nach vorn. Ein
  aktives Fenster, über dem nur eigene liegen, gilt weiter als oben
  (`above_foreign`), sonst kam beim Maximieren ein zweites WM_ACTIVATE
  (R_MSG Seq.ShowWindow.P.max).
- Mit `SET GUITRACE=1` steht jeder OLE-Querruf zwischen Tasks im
  GUI.LOG (Schnittstelle, Methode, oberes Wort des Ergebnisses), F10
  zeigt den Besitzer jedes Fensters („w“).

Testaufbau: WORDART2.REG der CD trägt den Server als „^“ ein (ersetzt
sonst SETUP); CTL3DV2.DLL muss im Systemverzeichnis liegen, sonst
meldet WordArt „not correctly installed“ (prüft wie unter Windows).

Klick neben das Objekt (15.12.2026): Windows 3.1 schickt beim Abholen
eines Mausklicks erst WM_PARENTNOTIFY die Elternkette hinauf (Punkt je
Elternteil im eigenen Arbeitsbereich), dann WM_MOUSEACTIVATE an das
geklickte Fenster, sobald es nicht selbst das aktive ist – also auch an
Kinder des aktiven Fensters (gemessen mit SPY aus dem SDK in der
WfW-VM, Word 6 mit Microsofts OLE-DLLs). Die GUI schickte keins von
beiden; Word beendet In-Place aber an WM_MOUSEACTIVATE seines
Dokumentfensters. Jetzt merkt die Hauptschleife den Klick vor
(`click_mark`), `user_get_msg` sendet beides beim Herausnehmen
(`click_notify`), MA_ACTIVATEANDEAT/MA_NOACTIVATEANDEAT verwerfen den
Klick; DefWindowProc reicht WM_MOUSEACTIVATE eines Kindes an die Eltern
weiter, sonst MA_ACTIVATE (Titel: MA_NOACTIVATE). Aktiviert hat die
Hauptschleife wie bisher schon vorher. Nur für Fenster von Win16-Tasks,
nur Klicks in den Arbeitsbereich. QEMU: Excel-Tabelle in Word,
Klick darunter – Word zeigt wieder eigene Menüs und Leisten, Objekt
mit Griffen wie in WfW; Testreihe, R_OLE und Notepad unverändert.

MS Graph 5 (15.12.2026): Die CD hat keine GRAPH5.REG; SETUP trägt den
Server über `AddRegData`-Zeilen in SETUP.STF ein (Abschnitte
„REGISTER GRAPH 5.0“ und „GraphREGNew“, `%s` = Graph-Verzeichnis). Daraus
eine .REG gebaut und mit `GUI /REG` eingetragen: Einfügen > Objekt >
Microsoft Graph 5.0 läuft in Word In-Place (Diagramm, Datenblatt, Menü
„Daten“, eigene Leisten), Klick daneben beendet es, das Bild im Dokument
ist grau schraffiert – in der WfW-VM mit Microsofts OLE-DLLs genauso.
Standard-Handler dabei angeglichen: IOleObject::EnumVerbs und
GetUserType lesen wie Windows (Wine `DefaultHandler_*`) zuerst die
Registrierung, den laufenden Server nur ohne Eintrag. Vorher reichte
er das OLE_S_USEREG von Excel/Graph an Word durch, Word bekam keine
Verben und schrieb „Zum Bearbeiten müssen Sie doppelklicken“ statt wie
in WfW „Doppelklicken zum Edit:“. Rest: Word nennt den Typ „Microsoft
Graph 5.0 Diagramm“, WfW „Microsoft Graph 5.0“; die Achse geht bei uns
bis 90, in WfW bis 100 – behoben 24.12.2026 (Schrifthöhen aus `VDMX`,
`docs/WIN16-TEST.md` „Maße der Schriften“).

**Graph 5: Typname und Tabellenfenster (24.12.2026)**, neben Windows 3.11
gemessen:
- Typname: Graph fragt beim Start `[extensions] gra=` aus der WIN.INI ab.
  Fehlt die Zeile, trägt es seine Klassen mit eigenen Namen neu ein
  („Microsoft Graph 5.0 Diagramm“, „Diagramm“). Das Office-Setup schreibt
  die Zeile (`gra=…\GRAPH5.EXE ^.gra`); im Testabbild mit der von Hand
  gebauten .REG fehlte sie. Mit ihr zeigt Word „Chart-Objekt“ wie unter
  Windows. Ohne sie ergänzt Graph auch in Windows die WIN.INI, die
  Klassennamen blieben dort aber stehen – Grund nicht gemessen, betrifft
  nur Einrichtungen ohne Setup.
- Tabellenfenster: die Titelleiste war inaktiv. Graph färbt sie mit
  WM_NCACTIVATE über `DefWindowProc`; das kannte die GUI nicht. Jetzt wie
  Windows (Rückgabe 1, Titel nach wParam, `NCA_*` in `wnd.sized`; das
  Aktivieren setzt es zurück), R_USER `KindTitel.NCAct*`, `HauptTitel.*`.
  Rest: das Fenster steht bei uns 58 Punkte tiefer.
- Klick auf das ausgewählte Objekt: Word wartet nach dem Drücken in einer
  Schleife aus GetAsyncKeyState/GetCursorPos (~250 ms) auf das Loslassen.
  Die GUI kannte nur den Stand der letzten geholten Nachricht, Word begann
  ein Ziehen, der Klick hob die Auswahl auf. Beide Aufrufe sehen jetzt das
  neueste Ereignis der Schlange (`mou_now`, `MOU_PEEK`), wie Windows.
- Registrierung (SHELL.DLL), R_IPC `SHELL.Reg.*`: leere Pfadteile
  (`\a`, `a\`, `a\\b`) lehnt Windows 3.1 überall mit Fehler 2 ab, der
  Ergebniszeiger bzw. Puffer bleibt bei Fehlern unberührt, und
  `RegDeleteKey` ohne Unterschlüssel löscht nichts – bei uns löschte es
  den ganzen Schlüssel.

Schutzverletzung nach Esc (behoben 15.12.2026): Nach Eingabe in die
Excel-Tabelle und Esc endete Word oft mit einer Schutzverletzung in
`fmemmove` (aus `hmemcpy`, Lesen eines Stroms in Words Verbunddatei aus
einem schon freigegebenen Block). Ursache war ein doppelt freigegebenes
Bild: Excels Data-Advise-Holder holt ein METAFILEPICT und reicht es mit
IAdviseSink::OnDataChange an Word; Word gibt die Metadatei darin selbst
frei, danach gab Excels ReleaseStgMedium sie noch einmal frei – und traf
den Selektor, den inzwischen eine Bitmap und danach ein Strom von Word
belegten. Unter Windows kopiert LRPC das Medium in den anderen Prozess;
der Querruf macht das jetzt für OnDataChange auch (`med_loan` in
`gui/olerpc.c`, Art `A_MLOAN`): Word bekommt eine eigene Kopie von
HGLOBAL bzw. METAFILEPICT samt Metadatei, die der Querruf nach dem
Aufruf freigibt; was der Empfänger selbst freigibt, tilgt `GlobalFree`
aus der Liste (`ole_unloan`). Gefunden mit einer Spur der Vergabe und
Freigabe des Selektors samt Stapel (nur lokal). QEMU: 5 von 5 Läufen
ohne Schutzverletzung (vorher 7 von 7 mit), Objektbild zeigt die
Eingabe.

## OLE-Automatisierung: OLE2DISP und OLE2NLS eingebaut (15.12.2026, 6.6)

Der letzte fehlende Teil von OLE 2 (Fahrplan Schritt 1): `gui/odisp.c`
ist OLE2DISP.DLL, `gui/onls.c` OLE2NLS.DLL. Beide sind eingebaut, solange
keine OLE2DISP.DLL im Suchweg liegt (eigene Prüfung in `exports.c`
`disp_native`, wie bei COMPOBJ: Microsofts DLLs gehen vor, dann beide).
Vorlage ist das gemessene Verhalten von Microsofts DLLs aus Office 4.3c
in WfW 3.11 (Vergleichstest R_DISP, `docs/WIN16-TEST.md`), Wine
(oleaut32/ole2disp/ole2nls) nur als Landkarte der Schnittstellen.

- **BSTR**: 4 Byte Länge vor den Zeichen, ANSI, mit 0 abgeschlossen.
  Kleine Blöcke kommen aus eigenen 32-KB-Segmenten (ein Wort Kopf je
  Block, frei gewordene Nachbarn werden beim Suchen zusammengelegt),
  größere je aus GlobalAlloc – ein Selektor je Zeichenkette wäre bei VBA
  zu teuer. SysReAllocStringLen ohne Quelle behält den alten Inhalt.
- **VARIANT** (16 Byte): VariantInit setzt nur `vt`, VariantClear lässt
  die Daten stehen, ungültige Typen 80020008h; VariantCopy kopiert
  Zeichenketten und Felder tief, VariantCopyInd löst VT_BYREF auf (auch
  BSTR und VARIANT).
- **VariantChangeType(Ex)** und die 64 Var*From*: Das Ziel bekommt zuerst
  die Bits der Quelle, dann das Ergebnis in seiner Größe (Rest bleibt
  stehen, wie Microsoft). Zeichenketten nach dem Gebietsschema: „1.5“ ist
  mit deutschem Tausenderpunkt 15, „1,5“ als Datum der 1. Mai des
  laufenden Jahres, „&H1F“ 31, „1e3“ geht als Zahl, nicht als Währung,
  „“ nur als Währung (0). Ganzzahlen und Währung runden zur geraden
  Zahl. Texte aus Zahlen mit 15 (R8) bzw. 7 (R4) Stellen, „1E+20“ ab
  10^Stellen, „0,0000001“ solange die Nachkommastellen reichen; Datum
  „28.10.1995 12:00:00“ nach `sShortDate`, Tag 0 nur mit Zeit. Eigenheiten
  übernommen: R8 → Währung mit |x| < 1 meldet bei VariantChangeType
  Überlauf (VarCyFromR8 nicht), ein zu großer Wert schreibt
  8000000000000000h und meldet Überlauf. Datum ↔ Text: Tag/Monat/Jahr
  nach `iDate`, Monatsnamen deutsch und englisch, zweistellige Jahre
  unter 30 → 20xx. VT_DISPATCH als Quelle holt die Standardeigenschaft
  über Invoke(DISPID_VALUE).
- **Gleitkomma** rechnet der Koprozessor über `#pragma aux` (keine
  C-Gleitkommazahlen, keine Laufzeitbibliothek): Werte bleiben auf dem
  FPU-Stapel in 64 Bit Genauigkeit, Steuerwort für die Dauer eines
  Aufrufs auf „nächste gerade, alles maskiert“, danach zurück; Zahlen in
  Text über FBSTP, Text in Zahlen über FBLD und exakte Zehnerpotenzen.
  `DosGetDateTime` braucht einen Puffer in DGROUP – Code im Modell large
  holt Datum/Zeit über `gui_now` (exports.c; CoFileTimeNow las vorher
  aus dem falschen Segment).
- **SafeArray**: Kopf 16 Byte, `rgsabound` ab +16 in umgekehrter
  Reihenfolge (`rgsabound[0]` = letzte Dimension, Index 1 bei
  Get*Bound die erste), Elementgrößen je Typ wie Microsoft (VT_EMPTY/NULL
  gehen nicht), Daten über 64 KB in Kacheln (`__AHINCR` 8), negative
  Indizes sind wie bei Microsoft ungültig, Destroy bei Sperre 8002000Dh,
  Unlock bei 0 8000FFFFh, Redim ändert die letzte Dimension.
- **Aktive Objekte**: RegisterActiveObject/GetActiveObject/
  RevokeActiveObject über die Tabelle laufender Objekte (`olemon.c`) mit
  Elementmoniker „!“ + Klassenkennung; R_OLE Teil 8 läuft damit auch
  ohne Microsofts DLL.
- **DispGetParam**, **CreateDispTypeInfo**, **CreateStdDispatch**,
  **DispGetIDsOfNames**, **DispInvoke** eingebaut (Word 6 meldet so beim
  Start sein Automatisierungsobjekt an). Das Typobjekt behält wie bei
  Microsoft nur den Zeiger auf INTERFACEDATA (METHODDATA 22 Byte,
  PARAMDATA 6 Byte), GetNames liefert wie dort 0 Namen. Invoke sucht die
  Methode nach Kennung und Schalter, wandelt die Argumente mit
  VariantChangeType (VT_BYREF nur bei genau passendem Typ, sonst
  80020005h ohne Argumentnummer), legt sie wie Microsoft C auf den
  Stapel (double/Währung/Datum 8 Byte, VARIANT 16 Byte als Wert) und ruft
  `vtbl[iMeth]` FAR CDECL mit dem Objekt vorn; der Wert einer
  Eigenschaft zum Setzen kommt nur benannt (DISPID_PROPERTYPUT, sonst
  8002000Fh). Ins Ergebnis schreibt Invoke nur vt und den Wert in seiner
  Größe. Gleitkomma-Rückgaben als Zeiger in DX:AX (Microsoft C);
  CC_PASCAL meldet „Aufrufart nicht eingebaut“. Der Standard-IDispatch
  ist aggregierbar (inneres IUnknown + IDispatch). TYPELIB.DLL ist seit
  dem Abend desselben Tages ebenfalls eingebaut (nächster Abschnitt).
- **OLE2NLS**: GetUserDefaultLCID aus WIN.INI [intl] sLanguage,
  GetLocaleInfoA mit den Tabellen für 0407 und 0409 (gemessen),
  CompareStringA in Stufen (Buchstaben, Akzente, Groß/Klein, zuletzt
  Bindestrich/Apostroph; „ß“ = „ss“ auf allen Stufen), LCMapStringA
  (Groß/Klein, Sortierschlüssel in denselben Stufen, Länge wie
  Microsoft, Gewichte eigen), GetStringTypeA.

Gegenprobe mit Office 4.3c ohne Microsofts OLE2DISP/OLE2NLS (TYPELIB von
Microsoft): Word 6 fügt eine Excel-5-Tabelle ein und aktiviert sie
In-Place wie mit Microsofts DLLs. Diskette 3 war damit voll: WINFILE.EXE
liegt jetzt auf Diskette 5. Prüfstufe QEMU.

## Typbibliotheken: TYPELIB eingebaut (15.12.2026, 6.6)

`gui/otlb.c` ist TYPELIB.DLL: LoadTypeLib, LoadRegTypeLib,
RegisterTypeLib, QueryPathOfRegTypeLib, LHashValOfNameSys sowie
ITypeLib, ITypeInfo und ITypeComp. Eingebaut, solange keine TYPELIB.DLL
im Suchweg liegt (`exports.c` `tlb_native`, wie bei OLE2DISP).
CreateTypeLib meldet „nicht eingebaut“ – kein Programm von Office 4.3c
schreibt Typbibliotheken (Excel und Graph importieren 3/10/11/14, VBA
3–11).

- **Format**: Die 16-Bit-Bibliotheken sind SLTG (das schreibt MKTYPLIB 16
  Bit); die .OLB von Office sind NE-DLLs mit der Bibliothek als
  Ressource „TYPELIB“, die TYPELIB selbst aus der Ressourcentabelle
  sucht. Jeder Block (einer je Typ, der letzte für die Bibliothek mit
  OTI-Liste, Hilfetexten und Namenstabelle) kommt in ein eigenes
  Segment; alle liegen unter 64 KB (die Excel-Bibliothek hat 131 Typen,
  der größte Block 62,5 KB). Den Aufbau zeigen die Wine-Quellen
  (`dlls/oleaut32/typelib.c`, nur gelesen), dazu eigene Messungen:
  Hilfetexte sind Huffman-kodiert (Baum im Block der Bibliothek,
  Wörter mit Leerzeichen); der Hilfekontext eines Mitglieds ist ein Wort
  – ungerade: Basis des Typs (Doppelwort hinter den Zählern) ± Wert/4,
  gerade: Versatz eines Doppelworts im Block, FFFEh: keiner.
- **Strukturen wie Microsoft 16 Bit** (gemessen mit R_TLB): TYPEATTR 70
  Byte, FUNCDESC 40, VARDESC 28, ELEMDESC 12 (TYPEDESC 6 + IDLDESC 6);
  TLIBATTR meldet die Sprache nur, wenn sie neutral ist, TYPEATTR die
  rohe; Typflags meldet Microsoft nur bei Coclasses; optionale Parameter
  nur über cParamsOpt (3Fh = Vararg = −1), kein PARAMFLAG_FOPT;
  hreftype 0 für den ersten Verweis, sonst 10000h + 4 × Nummer; Verweise
  auf andere Bibliotheken („*\G{…}#1.0#0#Pfad#Name“, Excel → STDOLE)
  lädt TYPELIB über die Registrierung, sonst über den Dateinamen.
- **ITypeComp**: Bind der Bibliothek findet Mitglieder von Modulen und
  Aufzählungen (VBA „MsgBox“, Excel „xlAll“), Mitglieder des
  Anwendungsobjekts (Coclass mit FAPPOBJECT, Excel „Range“ →
  DESCKIND_IMPLICITAPPOBJ mit `_ExcelApplication`) und Modulnamen
  (DESCKIND_TYPECOMP); passt die Aufrufart nicht, 80028CA0h ohne
  Ausgaben. Beim Anwendungsobjekt liefert Microsoft nicht die
  Beschreibung des Mitglieds, sondern eine statische Variable (VARDESC,
  Kennung −2) vom Typ Zeiger auf die Coclass selbst (hreftype 30004h,
  GetRefTypeInfo liefert die Coclass); AddressOfMember(−2) der Coclass
  gibt einen festen Platz je Bibliothek, über den Excel das
  Anwendungsobjekt an VBA reicht. Ohne das meldete VBA bei
  `Bereich("A1")` „Bezeichner ungültig“ bzw. lief in eine
  Schutzverletzung. Bind eines Typs sucht auch in den geerbten Schnittstellen.
  GetIDsOfNames meldet Unbekanntes mit 8002802Bh, Invoke ruft
  Schnittstellenmethoden (cdecl) über denselben Weg wie DispInvoke
  (`od_call` in odisp.c).
- **Module mit DLL-Einträgen** (VBA-Funktionen wie `MeldungsDlg`):
  hinter dem Tail eines Modul-Typs (36h Byte) steht ein Kopf „ME“
  (15h Byte), danach je Funktion 16 Byte an der Stelle ihres vtblpos:
  Wort 1 (nach Nummer), DLL-Name in der Namenstabelle, Nummer.
  GetDllEntry liefert DLL und Nummer (Name leer), AddressOfMember die
  Adresse aus der geladenen DLL (in WfW gemessen: Exporteintrag von
  VBA.DLL). Einträge nach Namen kommen in Office nicht vor.
- **Gemeinsame Bibliothek**: Ein zweites LoadTypeLib derselben Datei
  liefert wie bei Microsoft dasselbe Objekt (Liste offener Bibliotheken
  nach vollem Pfad).
- **LHashValOfNameSys**: Zeichentabelle aus Wine (wine-20020228,
  `hash.c`, Lookup409, LGPL, Herkunft in der Datei); Microsoft 16 Bit
  nimmt sie für alle Sprachen, Hochwort 10h (Mac 11h).

Prüfstufe QEMU: R_TLB mit STDOLE.TLB, VBAEN/VBADE.OLB und
XLEN50/XLDE50.OLB aus Office 4.3c gegen WfW 3.11 (`docs/WIN16-TEST.md`),
gleich bis auf die Umgebung; Excel 5 mit eingebautem TYPELIB (ohne
TYPELIB.DLL im Suchweg) führt ein deutsches VBA-Makro aus
(`Bereich("A1").Wert = 1 + 2`, `MeldungsDlg`). Unter `GUITRACE=1`
schreibt TYPELIB jede Namenssuche (IsName, FindName, Bind,
GetIDsOfNames, Invoke) ins GUI.LOG.

## Access 2.0: Aufklapplisten im Formular (17.12.2026, 6.6)

Vom Nutzer gemeldet: im Nordwind-Formular „Artikel“ öffneten weder der
Pfeil noch F4 die Listen (Lieferant, Kategorie), Klicks in andere Felder
wirkten nicht. Gemessen mit SPY in WfW 3.11, vier Abweichungen
(Messfall R_MSG „USER.Durch.*“, `docs/WIN16-TEST.md`):
- **WM_NCHITTEST**: Das Bereichsfenster (OFormSub) antwortet mit
  HTTRANSPARENT (-1), der Klick gehört dem Formular (OForm). Die
  Hauptschleife bestimmt das Ziel weiter selbst; `q_route` in
  `gui/user.c` fragt beim Abholen (im Task) Fenster von Win16-Programmen
  mit WM_NCHITTEST und nimmt bei -1 das Geschwister darunter bzw. den
  Elternteil (`ht_route`, bis 8 Stufen). WM_SETCURSOR geht ebenso an das
  gefundene Fenster. DefWindowProc beantwortet WM_NCHITTEST jetzt.
- **Fang beim Abholen**: Hält ein Fenster des Tasks die Maus, gehen auch
  schon wartende Mausnachrichten an dieses Fenster (lParam neu,
  Doppelklick ohne CS_DBLCLKS als WM_LBUTTONDOWN) – Access setzt
  SetCapture erst in WM_LBUTTONDOWN, das WM_LBUTTONUP lag schon da.
- **GetKeyState** der Maustasten folgt den abgeholten Nachrichten
  (`mkey`), solange noch Mausnachrichten in der Schlange des Tasks
  liegen; GetAsyncKeyState bleibt beim Ist-Zustand.
- **SetWindowPos mit SWP_SHOWWINDOW** zeigt über ShowWindow(SW_SHOWNA),
  wenn SWP_NOACTIVATE gesetzt ist, sonst SW_SHOW. Vorher wurde die Liste
  (ODCombo) aktiv, und Access schloss sie über seinen CBT-Haken.
- Klick in das schon aktive MDI-Kind, in dem der Fokus liegt, ändert
  den Fokus nicht mehr (`mdi_click_act` in `gui/mdi.c`).
Unter `GUITRACE=1` mit F11 (Vollspur) schreibt GUI.LOG jetzt auch
SetWindowPos („SWP“, Fenster, Flags) und ShowWindow („SW“).
Geprüft in QEMU (Liste öffnet, Auswahl wird übernommen, F4, Klick in
andere Felder; RUNALL ohne neue Abweichung); reine Programmlogik, daher
ohne 86Box-Lauf.

Nachtrag 18.12.2026 (vom Nutzer gemeldet, Video): nach der Auswahl aus
der Liste blieb das Feld leer. Access hat ein einziges Eingabefenster
(OKttbx), das es über das gerade bearbeitete Feld legt. Nach der Auswahl
zeichnet es darin den neuen Wert und versteckt es mit `SetWindowPos`
(SWP_HIDEWINDOW | SWP_NOREDRAW): das Bild soll als Feldinhalt stehen
bleiben, das Formular (OFormSub) zeichnet diese Stelle selbst nicht.
Wir machten die Stelle trotzdem ungültig, das Formular löschte sie.
Jetzt macht ShowWindow aus SetWindowPos mit SWP_NOREDRAW nichts
ungültig, weder beim Verstecken (Elternfenster bzw. Fenster darunter)
noch beim Zeigen (das Fenster selbst und sein Elternfenster) – wie
Windows 3.1 (R_MSG „USER.Expose.nr.*“, `sw_nored` in `gui/user.c`).
Geprüft in QEMU: Kategorie und Lieferant zeigen nach der Auswahl den
neuen Wert.

Nachtrag 23.12.2026: Beim Laden einer Datenbank versteckt Access sein
Hauptfenster mit `SetWindowPos` (SWP_HIDEWINDOW) und zeigt es über
WM_SETREDRAW wieder. Unter Windows 3.1 bleibt es dabei aktiv und behält
den Fokus, auch WM_SHOWWINDOW kommt nur von ShowWindow; bei uns war danach
kein Fenster aktiv (Titelleiste grau, Tasten gingen ins Leere). Jetzt
wie Windows (`sw_nored` Bit 1, R_MSG „USER.Expose.SwpHide.*“, Soll aus
Windows 3.11). Geprüft in QEMU (RUNALL, NWIND.MDB) und 86Box P3B-F.

Word 6 nahm nach „Tips und Tricks“ keine Taste mehr an (23.12.2026): Es
ruft SetFocus auf den noch unsichtbaren Dialog und zeigt ihn erst danach
mit SWP_NOACTIVATE. SetFocus auf ein unsichtbares Hauptfenster selbst
macht es jetzt aktiv (auf seine Kinder weiter nicht, R_DLG); schließt der
Dialog, bekommt Word dadurch WM_ACTIVATE und setzt den Fokus zurück.
Geprüft in QEMU mit Word 6 und RUNALL, nicht gegen Windows gemessen.

Zweiter Nachtrag 18.12.2026 (Video des Nutzers, 86Box, Build 2005,
Formular „Artikel und Lieferanten“): das Feld blieb trotzdem leer, kurz
fehlten auch alle Texte. Ursache: der Klick in die offene Liste machte
sie aktiv – die Hauptschleife aktivierte jedes angeklickte Fenster
sofort. Access antwortet auf WM_MOUSEACTIVATE aber MA_NOACTIVATE. So
bekam das Hauptfenster WM_NCACTIVATE(0), Access schloss die Liste schon
dort, und Aktivieren zeichnete das ganze Fenster neu – in 86Box nach dem
Feld, das dann leer war; in QEMU zufällig vorher. Jetzt aktiviert die
Hauptschleife bei Klicks in den Arbeitsbereich von Win16-Fenstern (ohne
Mausfang) nicht mehr selbst; `click_notify` aktiviert beim Abholen nach
WM_MOUSEACTIVATE, außer bei MA_NOACTIVATE(ANDEAT) (`mc_act`, wie
Windows 3.1: R_MSG „USER.Durch.Auswahl.*“). Geprüft in QEMU (Kategorie,
Lieferant mit Nachschlagefeldern, RUNALL ohne neue Abweichung).

Dritter Nachtrag 21.12.2026 (Videos des Nutzers, Build 2015):

- **Rest der Liste „Gesuchter Artikel“** nach der Auswahl. Access meldet
  seine Liste `ODCombo` mit `CS_SAVEBITS` (0800h) an und löscht den
  Formulargrund darunter nicht selbst: Windows stellt beim Verstecken
  das gesicherte Bild zurück. Jetzt ebenso – die Sicherung des
  Aufklappmenüs (`sb_*` in user.c) gilt auch für oberste Fenster einer
  Klasse mit CS_SAVEBITS (`sb_cls`), gesichert beim Zeigen (vor dem
  ersten Zeichnen, auch der Kinder), zurückgestellt beim Verstecken.
  Verworfen wird sie wie in Windows 3.1, wenn darunter etwas ungültig
  wird oder ein Fenster darunter in den Bereich zeichnet: gdi.c sammelt
  dazu je DC die Ausgabe auf den Bildschirm als Rechteck (`gdi_sbon`,
  `sb_chk` beim Freigeben des DC; entspricht den Grenzen von Windows,
  vor dem Ausschneiden). Ohne CS_SAVEBITS löscht das Verstecken den
  Grund darunter jetzt sofort (`erase_now`, wie Windows), und
  `expose`/`paint_win` übergehen Fenster mit unsichtbarem Vorfahren.
  R_MSG „USER.Expose.popup.*“ und „USER.Expose.sb.*“.
- **Menü flackert:** beim Wechsel der Auswahl zeichnete das Menü sich
  ganz neu; jetzt nur die alte und die neue Zeile (`inv_item` in
  menu.c).
- **Schutzverletzung beim Beenden** (Ausnahme 13 bei …:1069), sobald die
  Liste einmal offen war: Access meldet beim Beenden seinen DDEML-Dienst
  ab, die Mitteilung XTYP_UNREGISTER liegt als Nachricht für das
  Horchfenster in der Schlange; nach DdeUninitialize holte Access sie
  noch ab und stürzte ab. Windows nimmt Nachrichten an zerstörte Fenster
  aus der Schlange (R_MSG „USER.Post.tot.*“) – `user_get_msg` überspringt
  sie jetzt.

Geprüft in QEMU (Formular „Artikel und Lieferanten“: Auswahl ohne Rest,
Menü, Beenden ohne Fehler), RUNALL ohne neue Abweichung.

Vierter Nachtrag 21.12.2026: **schwarze Symbolleiste** (auch zwei Reihen
übereinander) nach dem Wechsel der Leiste, z. B. Datenbank schließen
oder Formular öffnen. Access zeichnet die Leiste in eine neue
kompatible Bitmap und füllt den Grund nur, wenn `fErase` gesetzt ist;
danach macht es die Leiste selbst ohne Löschen ungültig und kopiert die
ganze neue Bitmap – unter Windows 3.1 enthält eine neue Bitmap gleicher
Größe den Speicher der eben gelöschten samt Bild (R_MSG
„GDI.NeuBitmap.*“, WfW und W3.11). Jetzt ebenso: gdi.c hält den Speicher
der zuletzt gelöschten Bitmap (ein Segment) zurück und gibt ihn
`CreateCompatibleBitmap` gleicher Größe ungelöscht (`bm_keep`,
`bm_reuse`). Geprüft in QEMU.

Fünfter Nachtrag 21.12.2026 (Build 2101, 86Box, Video des Nutzers):
nach einer Weile Arbeit ließ sich in „Gesuchter Artikel“ nichts mehr
auswählen, und die Symbolleiste war wieder schwarz.

- **Liste**: der Klick ging in die Bildlaufleiste der offenen Liste. Die
  Hauptschleife aktivierte bei Klicks außerhalb des Arbeitsbereichs
  sofort – die Liste wurde aktiv, Access schloss sie (wie beim Auswahl-
  Fehler vom 18.12.), das Feld blieb leer und grau. Windows 3.1 schickt
  auch hier erst WM_MOUSEACTIVATE (Trefferzone HTVSCROLL, Nachricht
  WM_LBUTTONDOWN) und aktiviert bei MA_NOACTIVATE nicht; WM_VSCROLL kommt
  trotzdem an (R_MSG „USER.Durch.Bild.*“). Jetzt ebenso: Klick in die
  Bildlaufleiste eines nicht aktiven Win16-Fensters wird beim Abholen
  der ersten WM_VSCROLL/WM_HSCROLL über `click_notify` entschieden
  (`mc_ht`). UnionRect ist dafür nach user2.c gewandert (user_TEXT voll).
- **Symbolleiste**: zwischen zwei Leistenbildern legt Access kleine
  Bitmaps an und löscht sie wieder (Symbole 16×16, ein Stück der Leiste);
  mit nur einem gemerkten Speicher verdrängten sie das Leistenbild. gdi.c
  merkt jetzt die vier zuletzt gelöschten (`NKEEP`), nimmt die jüngste
  passender Größe und gibt sie frei, wenn Speicher fehlt.

Geprüft in QEMU (Liste rollen und auswählen, Kategorie-Liste, Leiste
bleibt grau), R_MSG 0 ungeklärt.

Sechster Nachtrag 22.12.2026 (Build 2118, 86Box P3B-F, 1024×768 True
Color, Bilder des Nutzers): Leiste weiter schwarz, und unter dem Symbol
des verkleinerten Access stand die alte Statuszeile.

- **Symbolleiste in True Color**: das Leistenbild ist bei 1024×768×32
  rund 112 KB groß und liegt deshalb in Streifen (`BM_BAND`); gemerkt
  wurden bisher nur Bitmaps in einem Segment. gdi.c merkt jetzt auch die
  zwei zuletzt gelöschten Streifen-Bitmaps (`bk_band`, Schlüssel Zeilen,
  Zeilenlänge, Streifenhöhe) und gibt sie frei, wenn Speicher fehlt.
  CreateFont ist dafür nach GDI2_TEXT gewandert (gdi_TEXT voll). Bei 16
  und 256 Farben passte die Leiste in ein Segment – darum zeigte QEMU
  mit Standardeinstellung den Fehler nicht.
- **Symbolbeschriftung**: Access hat WS_CLIPCHILDREN; seine Kinder
  rücken beim Verkleinern mit dem Symbol mit, der Leistenhalter lag
  dabei unter der Beschriftung und schnitt sie aus dem Fenster-DC weg –
  dort blieb das alte Bild (Statuszeile) stehen. `clip_window` schneidet
  bei Symbolen keine Kinder mehr aus und gibt Kindern eines Symbols
  einen leeren Bereich (wie Windows: unsichtbar).

Geprüft in QEMU mit 1024×768×32 (Leiste grau, Symbol sauber,
Wiederherstellen), RUNALL unverändert (R_GDI 20, sonst 0).

Siebter Nachtrag 22.12.2026 (86Box, Bilder des Nutzers): nach
Vergrößern und Verkleinern fehlten rechter und unterer Rahmen
(Programm-Manager, Access, Word), unter der Menüzeile von Access fehlte
die Trennlinie, unter seiner Symbolleiste stand ein Streifen alter
Bildreste, und nach „Wiederherstellen“ aus dem Systemmenü des Symbols
blieb ein Stück des Menüs stehen. Eine Ursache: `clip_window` schnitt
bei WS_CLIPCHILDREN das ganze Rechteck jedes Kindes aus dem
Elternfenster – auch den Teil außerhalb des Arbeitsbereichs. Ein Kind
mit altem, größerem Rechteck (Arbeitsbereich vor WM_SIZE) nahm so den
Rahmen weg; Access legt Leistenhalter und Leiste eine Zeile über und
links neben den Arbeitsbereich, das schnitt Menülinie und Halterrand
weg. Jetzt zählt nur der Teil im Arbeitsbereich (wie Windows: Kinder
sind darauf beschnitten). Geprüft in QEMU 1024×768×32
(Programm-Manager verkleinern/vergrößern vorher und nachher, Access
Formular und Wiederherstellen aus dem Symbol), RUNALL unverändert.

Achter Nachtrag 23.12.2026 (Video des Nutzers, Build 2215): ab der
zweiten Auswahl in „Gesuchter Artikel“ blieben Teile der Liste über dem
Formular stehen. Access ändert, zeigt und versteckt das Kindfenster der
Liste, während `ODCombo` noch versteckt ist; `expose_kid` machte dabei
alle Fenster darunter ungültig, obwohl nichts zu sehen war. Beim ersten
Aufklappen lag die Liste noch in der Ecke oben links, ab dem zweiten an
ihrem Platz: `sb_take` fand dort Ausstehendes und sicherte den Grund
nicht, und Access löscht ihn nicht selbst. Kinder versteckter Eltern
geben jetzt nichts mehr frei (R_MSG „USER.Expose.sb.kind.*“). Geprüft in
QEMU 1024×768×32 (Liste rollen und wählen, dreimal, vorher und nachher),
RUNALL unverändert.

## Doppelklick nach dem Zeitpunkt des Klicks (18.12.2026, 6.6)

Vom Nutzer gemeldet (Video, Build 2005, 86Box): beim Verschieben sprang
das Fenster von Access bzw. Word auf Vollbild, „als ob ein unsichtbarer
Doppelklick durchkommt“; einmal ging danach auch das Menü unter dem
Zeiger auf. Ursache: die GUI maß den Abstand zweier Klicks beim
Abholen (`ticks()` in `mouse_event`), nicht beim Eintreffen. War sie
gerade beschäftigt (Win16-Programm zeichnet nach dem Aktivieren, auf
dem 386 schnell eine Sekunde), holte sie Loslassen und erneutes Drücken
auf der Titelleiste im selben Durchgang ab – das galt als Doppelklick
(SC_MAXIMIZE). Ebenso beim Systemfeld (Schließen) und bei WM_LBUTTONDBLCLK.

- Der Kernel merkt sich zu jedem Mausereignis den Takt beim Eintreffen
  (`struct mouev` in `kernel/vio.c`); MouReadEvent liefert ihn mit
  `MOU_TIME` (4) als zehn Byte (`struct fapi_mouevtime`,
  `include/fapi_abi.h`; ohne den Schalter wie bisher 4 bzw. 8 Byte).
- GUI.EXE liest mit `MOU_XY | MOU_TIME` und rechnet den Takt in ihre
  Zeit um (`ev_ticks`, `mev_t`). Doppelklick auf Titelleiste, im
  Arbeitsbereich (CS_DBLCLKS) und aufs Systemfeld zählt danach; dazu wie
  Windows 3.1 nur im Rechteck 4 × 4 um den ersten Klick (`dbl_near`).
  Mausnachrichten tragen diese Zeit auch in `MSG.time` (GetMessageTime).
- Nebenbei: Ein mit der Maus verschobenes Win16-Fenster sprang erst bei
  der nächsten Mausbewegung an die neue Stelle – `user_get_msg` erledigte
  das Vorgemerkte (`mv_req`) nur zusammen mit WM_SETCURSOR. Jetzt gleich.

Geprüft in QEMU mit einem Prüfprogramm, das nach einem Klick 2,5 s
rechnet (nur im Scratchpad): Klick auf die Titelleiste, 0,9 s später
Drücken und Ziehen – vorher maximiert, jetzt verschoben; echter
Doppelklick auf Titel (maximiert) und Systemfeld (schließt) wie zuvor;
RUNALL mit gleichen Protokollen wie vorher. Kein 86Box-Lauf im
Container; die Ursache ist Zeitverhalten der GUI, der Kernel stempelt
nur.

## Zubehör aus osFree: Kartei, Reversi, Minesweeper, Paintbrush (21.12.2026, 6.6)

Entscheidung des Nutzers (21.12.2026, Empfehlung 1 aus
`berichte/osfree-abgleich.md`): die Win16-Zubehörprogramme des
osFree-Projekts mitliefern. Quellen, Herkunft, Lizenzen (BSD-3-Clause,
LGPL-2.1-or-later) und die kleinen Änderungen stehen in
`osfree/README.md`. Es sind echte Win16-Programme (NE), sie laufen über
denselben Weg wie Programme von Windows 3.1 – ein Prüfstein für die
Win16-Schicht, der Quelltext ist da. Reversi und Minesweeper sind seit
der 6.9 FAPI-Programme (30.12.2026, `docs/GUI-NATIV.md`), hier gilt der
Abschnitt für sie nur noch bis zur 6.8.

- Bau ohne Watcom-Bibliotheken wie die Testprogramme (`-zl`,
  `gui/demo/w16crt.asm`, Importe über `tools/w16imp.py`), kleines
  Modell; was sie aus der C-Bibliothek brauchen, liefern
  `osfree/w16libc.c` und `osfree/w16math.asm` (eigener Code). Die
  Rückrufe stehen als `export` in der Linkdatei (wie die makefiles von
  osFree), Ressourcen mit `wrc`. build.sh-Funktion `osf_app`.
- Falle im kleinen Modell: `(LPARAM)zeiger` und `%s` in `wsprintf`
  brauchen einen fernen Zeiger (`(LPSTR)`) – sonst kommt bei der GUI
  `0000:offset` an. Kartei verlor so alle Listeneinträge (mit `-ml`
  gebaut fiel es nicht auf).
- Kartei: Dateidialog in osFree lud in allen drei Fällen (Öffnen,
  Speichern unter, Zusammenführen) und warf die Karten weg – für AT-DOS
  unterschieden (`dlg_mode`).
- Auf der Platte in `\DOS`, Setup-Diskette 5 (`HDDOS5`); der
  Programm-Manager legt bei einer neuen ATPROG.INI Kartei und
  Paintbrush in „Zubehör“, Reversi und Minesweeper in eine Gruppe
  „Spiele“ (als Symbol, wie Windows 3.1).
- Symbole von Reversi, Minesweeper und Kartei seit 25.12.2026 (6.7) aus
  `tools/mkicons.py` (vom Nutzer gemeldet: Reversi ohne Symbol),
  `osfree/README.md`.
- Nicht übernommen: Charmap (Win32/Unicode aus ReactOS) und Solitaire
  (C++ mit CardLib) – bräuchten eine Portierung.

Geprüft in QEMU (Oberfläche, 16 MB): Kartei (Karten anlegen, sortiert,
speichern als `C:\TEST.CRD`), Reversi (Zug und Gegenzug), Minesweeper
(Aufdecken, Zeitanzeige), Paintbrush (Stift, Ellipse). Reine
Programmlogik, kein 86Box-Lauf.

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **GUI und Win16** (abgestimmt 15.11.2026): `docs/GUI-WIN16.md` –
  Win16 nativ auch unter 5.x, GUI als eigener Prozess, CUA-Look (eigene
  Symbole; Stil als austauschbares Modul CUA/MINI (nach fvwm2)/95 und Shell
  austauschbar, Wunsch des Nutzers 25.11.2026), Desktop/Eigene Dateien, Treiber VGA/ET4000-W32/GD5434/Trio3D,
  frühes Wine als Vorlage (Lizenzstände!), Win32 später. **System und
  Daten trennen**: `docs/SYSTEM-DATEN.md` (Variablen, MOUNT wie /home,
  Netzlaufwerk). Verzeichnis `gui/` (kernel, user, gdi,
  style, shell, drv, res, include), NE-Lader nach `kernel/`.
  NE-Lader Stufe 1 erledigt (25.11.2026, Variante A des Nutzers: DLL-
  Selektoren wie OS/2 1.x von oben in der LDT, in allen Tasks gleich;
  gemeinsame Win16-LDT später): `kernel/neload.c` (KTEXT4), `ne_sh`/
  `ldt_free` (DosAllocSeg überspringt DLL-Plätze), `task.nemods`,
  `EXEC_ERR_DLL` (5); `dos_kind` nimmt NE nicht mehr als DOS-Programm.
  Geprüft QEMU (Watcom `format os2`, DLL mit `__loadds`; Test
  /tmp/claude-0/ne/q/go.sh): Importe Ordinal/Name, DLL-Daten, zwei Tasks
  teilen eine DLL, Freigabe ohne Leck. Stand und Offenes in
  `docs/GUI-WIN16.md` „Stand: NE-Lader Stufe 1“.
  Stufe 2 erledigt (25.11.2026): DLL-Start über einen Ring-3-Stummel
  (`ne_stub`, Liste auf dem Stapel der EXE), MULTIPLEDATA-Kopien je Task,
  FAPI 64h DosGetResource / 65h DosGetModHandle (Zahlen als Kennung).
  In QEMU geprüft, Stand in `docs/GUI-WIN16.md` „Stufe 2“.
  GUI-Prozess erledigt (25.11.2026, „mach mit dem kompletten Plan
  weiter“): Entscheidung zu Frage 1 – wie Windows 3.x ein Task `GUI.EXE`
  mit einer LDT, alle Win16-Programme kooperativ darin (NTASK ist 8).
  `gui/` (NE, medium, `-zu`; build.sh „GUI (Win16)“): Lader im Ring 3,
  KERNEL/USER/GDI als eigener Code mit Exporttabellen aus `gui/ordinals.txt`
  (`tools/mkexp.py`), VGA 640×480×16 über ein Schattenbild, eigener
  Mauszeiger, INT 21h der Programme über FAPI 66h `FAPI_SEGCTL`
  (SEG_INTHND -> `ne_r3int`, auch SEG_TOCODE/TODATA/REALLOC). Beispiel
  `\DEMO\HELLOW.EXE` ohne Watcom-Bibliothek. Stand, Lehren und Offenes
  in `docs/GUI-WIN16.md` „Stand: GUI-Prozess“.
  Notepad 3.1 läuft (25.11.2026, „Stand: Notepad“): Menüs, Bildlauf-
  leisten, EDIT, Dialoge, LISTBOX, COMMDLG; verschiebbare Griffe der
  lokalen Halde (LMEM_MOVEABLE), Umgebung je Task (PSP:2Ch – Selektor 0
  fiel nur in 86Box auf), Tasten bleiben im Kernelpuffer bei voller
  Schlange; Kernel SEG_REALLOC kopiert Bytes. Geprüft QEMU + 86Box
  386DX/40. Lehre: `get_bp2()` nur als `WORD ds = get_bp2();` vorn in
  einer Exportfunktion, die vor BP nichts sichert. Write und
  PROGMAN (Wunsch des Nutzers) laufen seit 26.11.2026.
  osFree-Programme als Prüfstand (25.11.2026, docs/GUI-WIN16.md „Stand:
  osFree-Programme“): Stufe 1 (Kleinkram) und 2 (Bitmaps, Zielfläche,
  BitBlt mit allen ROPs, Abbildungsmodi) gebaut; Minesweeper, Clock,
  Reversi, Taskman, Winver, osFree-Notepad laufen in QEMU. Stufe 3 (MDI
  `gui/mdi.c`, Symbole `gui/icon.c`, INI `gui/ini.c`): osFree-PROGMAN
  (mit -ml) legt Gruppen/Einträge an und startet Minesweeper. Lehre:
  `task_run` nur aus der Hauptschleife – aus einer Task (WinExec) per tsw
  direkt in die neue springen, sonst ist mainsave überschrieben. `GUI`
  ohne Programm: Shell aus SYSTEM.INI `[boot] shell=` (Wunsch des Nutzers).
  Danach (Test des Nutzers in 86Box): Minimieren/Maximieren, Systemmenü,
  TrackPopupMenu; Programme bekommen 8 KB Stapel zusätzlich (w16ldr.c
  `STK_EXTRA` – PROGMAN lief beim Durchsuchen-Dialog über); Shell auch im
  Windows-Verzeichnis/PATH. Lehre: Rahmen mit negativen Bildschirm-
  koordinaten zeichnet GDI nicht – oberste Fenster maximiert ohne Versatz.
  Standarddialoge (25.11.2026, Frage des Nutzers nach ReactOS): Vorlagen
  aus Wine comdlg32.rc deutsch in `gui/res/commdlg.rc` (LGPL-2.1+),
  `tools/rc2dlg.py` -> `build/cdlgtpl.h`; COMBOBOX `gui/combo.c`;
  Öffnen/Speichern/Suchen/Ersetzen, Farbe, Schriftart darauf (Drucken:
  „kein Drucker“), Hooks/eigene Vorlagen. Stand
  in `docs/GUI-WIN16.md` „Standarddialoge“.
  PROGMAN aus Windows 3.1 läuft (26.11.2026, „Stand: PROGMAN“; in QEMU:
  Gruppe + Programm anlegen, Notepad starten, Windows beenden, Gruppe
  aus der .GRP wieder geladen): `gui/user2.c` (GetWindow, WindowPlacement,
  Caret, Hooks, ExitWindows, KEYBOARD/SHELL-Reste), Symbole = Selektor
  eines CURSORICONINFO-Segments (DumpIcon/LockResource), Regionen als
  Rechteck, verworfene Blöcke (GlobalAlloc 0 + MOVEABLE -> GlobalLock
  NULL), veraltete gepostete WM_ACTIVATE/WM_SETFOCUS fallen weg, WM_PAINT
  ohne BeginPaint wird nach DispatchMessage gültig, WinExec sucht wie
  Windows (Windows-Verz., Aufrufer, PATH), Exporttabellen in fernem
  Segment (DGROUP), Schattenstapel der Spur je Task. Lehre: GUI.LOG und
  Modulpfade voll angeben – Programme wechseln das Verzeichnis.
  Offene Punkte danach erledigt (26.11.2026, docs/GUI-WIN16.md): Leisten
  nur bei Bedarf (SetScrollRange lo == hi, SWP_FRAMECHANGED, WM_NCCALCSIZE,
  CalcChildScroll in mdi.c), UnionRect übergeht leere Rechtecke,
  proportionale Dialogschrift (`pwt`, `dc_ptext`), Zuordnungen (WIN.INI
  [Extensions] + Vorgaben, `path_find`), DragObject, Pfeiltasten in
  Dialoggruppen. Testfalle: Pfeil im Dialog wandert jetzt wie Windows auch
  zwischen Knöpfen – Testskripte nicht mehr darauf verlassen.
  MMSYSTEM Stufe 1 (26.11.2026, Wunsch des Nutzers: Ton vor Systemsteuerung
  und TrueType; „Stand: MMSYSTEM“): `gui/mmsystem.c`, ein Strom über
  FAPI_AUDIO für die ganze GUI, Vorrat selbst gezählt (AUD_WRITE wartet,
  AUD_NOWAIT verwirft), waveOut mit Rückrufen, sndPlaySound, MessageBeep
  aus WIN.INI [sounds]; in QEMU mit SB16-Mitschnitt geprüft. Testfalle:
  run2.sh nimmt die gui.exe aus /tmp/claude-0/gt – vorher aus build/
  kopieren (sonst fehlen neue Exporte).
  Menü-Durchgang danach (26.11.2026): Enter auf gesperrtem Standard-
  knopf ohne Wirkung, Satzzeichen als VK_OEM_* statt ASCII („.“ war
  VK_DELETE), TranslateAccelerator prüft den Menüpunkt (WM_INITMENU-
  POPUP), DefWindowProc WM_QUERYENDSESSION = 1 („Windows beenden“).
  MMSYSTEM Stufe 2 (26.11.2026, „Stand: MMSYSTEM Stufe 2“): midiOut
  (MPU/FM, `gui/mmmidi.c` mit Sequenzer), `gui/mmio.c`, `gui/mci.c`
  (waveaudio/sequencer, mciSendString), Vorgaben für [mci]/[intl] in
  ini.c; MPLAYER und SOUNDREC spielen in QEMU. `SET GUITRACE=2` schreibt
  jeden Import sofort ins GUI.LOG. Testfalle: Maus in der GUI über
  /tmp/claude-0/gt/goto.py (absolut), msmouse-Bewegung ist unzuverlässig;
  QEMU beendet sich mit `-device adlib` ohne audiodev.
  Systemsteuerung (26.11.2026, „Stand: Systemsteuerung“): CONTROL.EXE mit
  MAIN/SND/DRIVERS.CPL – DLLs zur Laufzeit (LoadLibrary + LibEntry,
  `mod_of_inst`, GetProcAddress mit Namen), `gui/cpl.c` (LZEXPAND, VER,
  Stummel), LocalInit(DS, 0, n) wie Windows ans Segmentende. Lehre:
  get_bp2 nur in Exporten ohne gesicherte Register vor BP – build.sh prüft
  mit tools/bp2check.py. Test /tmp/claude-0/gt/ctl.sh, ctl1.sh N (Applet N,
  S=/W= Wartezeiten, PRE2= ohne Spur). Lehre: Python-Skripte, die Dateien
  mit Latin-1 schreiben, erst kodieren (`.encode`), dann öffnen.
  Danach (vom Nutzer in 86Box gemeldet, #GP bei „Schriftarten“): OpenFile
  ohne Pfad sucht wie Windows (`path_find`, jetzt mit WINDIR\SYSTEM),
  CreateFontIndirect(NULL) gibt 0. Lehre: Absturz nur in 86Box -> in QEMU
  eine Grenzprüfung (LSL) in fmemcpy einbauen, sie zeigt die Stelle.
  Test mit voller Windows-Installation: run2.sh mit PROG=CONTROL.EXE
  CDIR='\WINDOWS' und POST, das wtree/WINDOWS kopiert.
  Fenstergröße am Rahmen ziehen (WS_THICKFRAME, `HTSIZE`, `dg_edge`;
  vom Nutzer vermisst, 26.11.2026; in QEMU geprüft).
  Datei-Manager (26.11.2026, „Stand: Datei-Manager“; Vorschlag Punkt 1,
  vom Nutzer gewünscht): WINFILE.EXE aus Windows 3.1 läuft in QEMU –
  LISTBOX mit Owner-Draw/Mehrfachauswahl/Spalten, LBN_SETFOCUS, Kürzel
  ohne Alt im Dialog, INT 21h 11h/36h/39h/3Ah/56h/57h/6Ch, Suchzustand im
  DTA, INT 25h/26h mit Flags auf dem Stapel, MSCDEX 1500h/150Bh, FileCDR
  (Rückruf mit DOS-AX, 3900h usw. – durch Probieren). Test /tmp/claude-
  0/gt/ttt.sh WINFILE.EXE (XF="winfile.exe test.dat", QX="-cdrom t.iso";
  laufende EXE und GUI.LOG nicht kopieren – sie sind offen). Der MIT-
  Quelltext liegt nur als Nachschlagewerk im Scratchpad.
  Danach (26.11.2026): leeres Laufwerk „kein Datenträger“ (INT 21h 47h
  prüft das Medium, 59h, Systemfenster Wiederholen/Abbrechen ohne
  SetErrorMode(1)), DosQFSInfo meldet bei CDs die Größe aus dem PVD,
  LISTBOX LB_SETHORIZONTALEXTENT. Ziehen, Formatieren, Programme starten
  prüft der Nutzer. Absturz in 86Box (fstrlen auf den Datenwert von
  LB_SELECTSTRING bei Owner-Draw-Listen) behoben, geprüft 86Box P3B-F.
  TrueType (26.11.2026, „Stand: TrueType“): `gui/ttf.c` eigener Rasterer
  (glyf/cmap, 26.6, Nicht-Null, Ausfallschutz Zeilen + Spalten, 4 Schriften
  mit je 48-KB-Glyphensegment), Suche WINDIR\SYSTEM, WINDIR, \DOS\FONTS;
  GDI/EnumFonts/ChooseFont kennen die Familien. Test /tmp/claude-0/gt/ttt.sh
  PROG [s] [png] (XF= Programmdateien, TTFs von der Win-3.1-CD nur dort).
  Write läuft (26.11.2026, „Stand: Write“; in QEMU: Menüs, Tippen):
  INT 21h 47h liefert AX = 0100h wie MS-DOS (Write prüft es – daher
  „Nicht genügend Arbeitsspeicher“), Steuerelement SCROLLBAR, WM_SIZE für
  Hauptfenster erst bei ShowWindow, gehaltene DCs rechnen Ursprung/Clip
  nach `win_gen` neu, INT 21h 43h; Spur jetzt mit Rückgaben (DX:AX) und
  F12. Davor (25.11.2026): lädt (84
  Segmente – Segmenttabelle je Modul jetzt eigenes Segment), OLECLI
  (`gui/ole.c`), Atome, LocalHandleDelta, Halde auf 4 Byte, TEXTMETRIC
  korrigiert (lag ab Byte 19 verschoben), Schriftliste wie Windows 3.1;
  Werkzeug:
  `SET GUITRACE=1` schreibt vor jeder MessageBox die letzten 128 Importe
  (Modul<<12|Nummer, INT 21h als F000h|AH) ins GUI.LOG. Lehre: WRITE.EXE
  nicht zerlegen – Ursachen nur über Spur und eigene Rückgabewerte.
  Freie Schriften (Wunsch des Nutzers, 05.12.2026: „ganz ohne geht es
  nicht“): `fonts/` AT Sans/Serif/Mono = Teilmenge von Liberation 2.1.5
  (SIL OFL 1.1, reservierter Name -> umbenannt; `tools/mkfonts.py` mit
  fontTools aus fonts-liberation), Setup-Diskette 4 (`atdos-fd4.img`,
  SETUP.ID mit vier Größen) und Platte `\DOS\FONTS`; gui/ttf.c `tt_find`
  ersetzt fehlende Familien (WIN.INI [FontSubstitutes], dann feste Liste;
  nicht die Rasternamen Helv/Tms Rmn/MS Sans Serif/Courier). Dabei
  behoben: CONTROL „Schriftarten“ fragte DosFindEntry mit `*.TTF` ab – es
  nimmt nur ein Verzeichnis, die Liste blieb immer leer (vom Nutzer
  gemeldet). In QEMU geprüft (GTEST zeigt Arial/Times/Courier New).
  Gerasterte Pinsel (vom Nutzer gemeldet, 05.12.2026: Farbverlauf im
  Office-Setup „gruselig“, nur breite Streifen): gui/gdi.c `bfill` für
  Pinselfüllungen (FillRect, PatBlt/BitBlt PATCOPY – so malt das Office-Setup, Rectangle) – im 16-Farben-
  Betrieb `dpick` (Paar Grundfarben, Anteil k/16 aus der Projektion auf die
  Verbindungslinie, Cache 16 Plätze FAR) und `rfill_d` (4x4-Bayer;
  Direktzeichnen: Ebenen mit gleichem Bit über Set/Reset, sonst höchstens
  zwei Durchgänge mit Raster bzw. Gegenraster). Stifte und Text bleiben
  nächste Grundfarbe. In QEMU geprüft (GTEST-Verlauf).
  Schriften (Wunsch des Nutzers: „einen Installer wie Debian“): `COREFONT.EXE`
  (`apps/task_corefont.c`, Diskette 3) lädt die elf Pakete der Core Fonts
  per WGET von SourceForge, prüft SHA-256 (Liste aus Debians
  msttcorefonts 3.8.1), entpackt mit `apps/lzx.c` (LZX, eigene Umsetzung,
  auf dem Rechner byte-gleich mit cabextract) nach `\DOS\FONTS`. Die
  Schriften nie ins Repository/auf Disketten. Dabei behoben: WGET hielt
  Weiterleitungsziele in 128 Byte – SourceForge leitet auf ~170 Zeichen
  um, gekürzt kam eine neue Weiterleitung („Zu viele Weiterleitungen“);
  jetzt 512 (`URLLEN`). Testfalle: der TLS-Proxy dieser Umgebung stellt
  eigene Zertifikate aus – für QEMU-Tests dessen CA
  (/root/.ccr/ca-bundle.crt) an die CACERT.PEM des Testabbilds hängen.
  Vom Nutzer in 86Box (echtes Netz) gemeldet: SourceForge (Cloudflare)
  lehnt den TLS-Handshake von WGET ab, und die Spiegelnamen aus Debians
  Liste (jaist/netcologne/… .dl.sourceforge.net) gibt es nicht mehr.
  COREFONT lädt jetzt über HTTP (SHA-256 prüft), HTTPS nur als Rückfall;
  offen: warum Cloudflare unseren TLS-1.2-Handshake ablehnt – am
  11.12.2026 nicht nachzustellen, WGET kommt über HTTPS an SourceForge
  und weitere Cloudflare-Rechner heran (`docs/NETZWERK.md` „TLS mit
  Cloudflare“).

- **Excel 5 / Word 6 im Win16-Teilsystem** (Wunsch des Nutzers, 03.12.2026,
  Disketten von ihm, nur im Scratchpad `/tmp/claude-0/xl5`, `wd6`; danach
  laut Nutzer zurück zu TrueType, Systemsteuerung, Rest von Win16): Stand
  in `docs/GUI-WIN16.md` „Stand: Excel 5 / Word 6“. Lader lädt DLLs selbst
  nach, Importe über Namen, DLL-Prologe wie Windows, LDT wächst je Prozess
  bis 2048 (05.12.2026, Wunsch des Nutzers: „4 MB waren damals Standard“;
  seit 14.12.2026 bis 7.600 für CorelDRAW 5;
  vorher 2048 für alle erst ab 15 MB; `kf_ldt_grow` in shrseg.c, `LDTN(t)`
  im Taskbereich; nächste Grenze bei 8 MB: Speicher, s. GUI-WIN16.md).
  Registrierungsdatenbank (Wunsch des Nutzers, 03.12.2026: „um eine
  Registry kommen wir nicht herum“): `gui/reg.c`, SHELL Reg* 1–7 auf einem
  Baum, Ablage `%WINDIR%\ATREG.REG` als Text im REGEDIT-Format, liest eine
  REG.DAT von Windows 3.1 (Format nach Wine misc/registry.c), `GUI /REG
  Datei.REG`. Innen seit 03.12.2026 (Wunsch des Nutzers) wie Win95/NT:
  unsichtbare Wurzel, Hauptschlüssel, je Schlüssel benannte typisierte
  Werte (`struct rv`), ATREG.REG als REGEDIT4 (liest auch 3.1); nach außen
  nur Windows 3.1. Volle Win32-Registrierung (HKLM/HKCU, Ex-Aufrufe,
  eigener Dienst) erst mit 7.0, Plan in `docs/GUI-WIN16.md`. Seit
  04.12.2026 (Entscheidung des Nutzers: „macht es später einfacher“)
  legen GUI.EXE und eigene Programme ihre Einstellungen schon unter
  HKEY_LOCAL_MACHINE ab (RegGetDword/RegSetDword, voller Pfad), z. B. die
  Anzeige wie NT unter `...\Services\VESA\Device0` `DefaultSettings.*`. Dazu AccessResource und Ressourcen über 64 KB (TYPELIB liest
  die 190-KB-Typbibliothek der .OLB so). Excel registriert seine
  Typbibliothek, VBA startet (MMSYSTEM timeSetEvent, gefunden mit
  `GUITRACEDLL=VBA`), Menütabelle 128 statt 32, Klasse COMBOLBOX – Excel zeigt
  sein Hauptfenster mit Menüs und Symbolleisten. Word 6: Lader trägt Importe einer DLL aus dem
  Programm nach (`pend_add`/`pend_apply`), 21 Funktionen, TOOLHELP,
  INT 21h 45h/46h/5Ch, Systembitmaps, GetSystemMenu, Klassennamen bis 47 –
  danach Systemmenü mit „Wechseln zu…“ für Nicht-MDI-Kinder, 0-Byte-
  Schreiben, Bitmaps über 64 KB – Word läuft bis zum leeren Dokument,
  Excel bis zum leeren Arbeitsblatt
  (Stand „Word 6“ in `docs/GUI-WIN16.md`;
  Testabbild `/tmp/claude-0/wd6`, xrun.sh wie xl5). Testlauf: `xrun.sh 'GUI /REG
  C:\\WINDOWS\\SYSTEM\\OLE2.REG\nGUI /REG C:\\EXCEL\\EXCEL5.REG\nGUI
  C:\\EXCEL\\EXCEL.EXE' 60 w:30 s w:30 s`, Spur entschlüsseln mit
  `/tmp/claude-0/xl5/tools/dec.py GUI.LOG`. Danach (03.12.2026, „weiter
  mit TrueType und co.“): .FOT/AddFontResource/CreateScalableFontResource,
  VER GetFileResource/VerQueryValue, COMMDLG-Hook wie Windows, Fenstertexte
  bis 255 – Stand „Schriftressourcen und Schriftarten-Bereich“ in
  `docs/GUI-WIN16.md`; Liste in „Schriftarten hinzufügen“ geht (WM_ENTERIDLE im Dialog, GDI.467 UnicodeToAnsi). Testumgebung
  `/tmp/claude-0/ct` (xrun.sh mit `m:x,y` Maus, `c`/`cc` Klick/Doppelklick;
  F11 = Vollspur an/aus). Wine-20020228 (X11-Lizenz) liegt als Vorlage unter
  /tmp/claude-0/wine02/src; Herkunft je Übernahme im Code vermerkt.

## Multimedia Viewer: Treppe im Startbild (24.12.2026, 6.7)

Vom Nutzer gemeldet (Online-Dokumentation von Office 4.3c, `MVIEWER2.EXE`):
Oben rechts blieb ein treppenförmiges Stück des Hintergrunds stehen, unter
Windows 3.11 ist das Fenster ganz gefüllt. Der Viewer malt den Verlauf mit
64 von oben links wachsenden Rechtecken und nimmt jedes danach mit
ExcludeClipRect heraus. Übrig bleibt immer nur ein Winkel, `clip_sub`
zerlegte ihn aber bei jedem Aufruf in ein Rechteck mehr; ab `NCLIP` (48)
fielen Stücke weg. ExcludeClipRect fasst die Reste jetzt mit `rnorm`
zusammen wie CombineRgn. Messfall `GDI.Rgn.Winkel.*` in R_GDI (Soll aus
Windows 3.11: 0 weiße Punkte, vorher 1.161), geprüft in QEMU mit 640×480
und 1024×768. Die Meldung „Konnte die Viewer-Datei nicht finden“ kommt auch
unter Windows, wenn die Office-CD fehlt; mit CD öffnet sich die
Dokumentation.

## Excel-Tabelle in Word mit Microsofts OLE-DLLs (24.12.2026, 6.7)

Fund im Gesamttest der 6.7: Nach dem echten Office-Setup liegen
COMPOBJ, OLE2 und STORAGE von Microsoft im Systemverzeichnis und gehen vor
den eingebauten. „Einfügen, Objekt, Excel-Tabelle“ meldete dann
„Server-Anwendungsprogramm nicht gefunden“. Vier Ursachen, der Reihe nach:

1. **Freigabe:** Excel öffnet Words Hilfsdatei (`~WRFxxxx.TMP`) mit
   `OpenFile` 42h ein zweites Mal, während Word sie mit 42h offen hat. Wie
   SHARE geht das jetzt (`sh_both` in `gui/krnl.c`; R_SHR 42h neben 42h);
   `OF_CREATE` merkt sich die Freigabebits.
2. **Bereichssperren:** INT 21h 5Ch meldet Konflikte (Fehler 21h) zwischen
   zwei Handles derselben Datei (`lk_set`/`lk_del`). Damit handeln die
   DLLs die Freigabe ihrer Verbunddateien aus.
3. **Datenverlust beim Speichern (Kernel):** `DosDup` legt einen eigenen
   Eintrag mit eigener Dateigröße an. Schrieb eine Kopie weiter, kannte die
   andere die neue Größe nicht; `DosNewSize` füllte vorhandene Daten mit
   Nullen, die Tabelle war nach dem Speichern leer. `of_sync`
   (`kernel/shrseg.c`) gleicht Größe und Belegung nach jedem Schreiben ab.
   In der GUI teilen sich Kopien per 45h/46h die Stelle wie unter DOS
   (`fh_dup`), ein Zweitöffnen hat eine eigene.
4. **Verschachteltes SendMessage:** Je Task gab es einen Platz für eine
   gesendete Nachricht, bis zur Antwort belegt. Beim erneuten Bearbeiten
   senden Word und Excel hin, zurück und wieder hin, beide warteten ewig.
   Der Platz ist jetzt mit dem Abholen frei, Antworten liegen je Absender
   auf einem Stapel (`s_ans` in `gui/user.c`).

Geprüft in QEMU: einfügen, tippen, daneben klicken, speichern, per
Doppelklick weiter bearbeiten, Word beenden, Datei wieder öffnen; Win16-Testreihe 0 ungeklärt.
In 86Box (P3B-F, 16 MB): einfügen, tippen, zurück ins Dokument, speichern, Ströme vollständig.
Hinweis: `GUITRACE=1` belegt je nachgeladenem Segment 64 KB Adressraum; mit
16 MB reicht die Speicherzusage dann nicht für Word und Excel zusammen
(„Laden abgebrochen“) – für solche Spuren mindestens 48 MB geben.

## Lange Dateinamen in den Dateidialogen (25.12.2026, 6.8 und 5.8)

„Öffnen“ und „Speichern unter“ aus der eingebauten COMMDLG zeigen lange
Namen, das Win16-Programm bekommt weiter den 8.3-Namen. Vorbild der
Bedienung sind Zusatzprogramme der Zeit wie Name-It und Widen; Code ist
davon nichts. Bei Bedarf haben Datei- und Verzeichnisliste eine
waagerechte Rolleiste, die Dialoge sind 30 Einheiten breiter.

| Fall | Anzeige | Das Programm bekommt |
|---|---|---|
| Vorgabe | lang | 8.3 |
| `OFN_LONGNAMES` (0x200000, wie Windows 95) | lang | lang, sonst 8.3, wenn der Puffer nicht reicht |
| `OFN_NOLONGNAMES` (0x40000) oder eigener Hook ohne `OFN_LONGNAMES` | 8.3 | 8.3 |

- Ein Hook liest die Listen selbst aus, oft in 13 Byte große Puffer.
  Deshalb bleibt dort alles bei 8.3.
- **Neue Datei mit langem Namen**: Der Dialog legt sie kurz an, liest den
  8.3-Namen, löscht sie wieder und merkt sich das Paar (`f_lnote` in
  `gui/krnl.c`, die letzten vier). Legt das Programm die Datei unter dem
  8.3-Namen an (INT 21h 3Ch/5Bh/6Ch, `_lcreat`, `OpenFile`) oder benennt
  es eine Zwischendatei so um (56h), entsteht sie mit dem langen Namen.
  Das gilt auf jedem Dateisystem mit langen Namen.
- **Zeichensatz**: Der Dialog liefert ANSI. `_lopen`, `_lcreat` und
  `OpenFile` setzen nach OEM um wie Windows; gibt es die Datei so nicht,
  gilt der Name unverändert.
- **Kernel**: `FIND_LNAME` (DosFindEntry) und `CURDIR_LNAME` (DosQCurDir)
  liefern lange Namen auch ohne `FX_FLAG_LONGNAMES`. GUI.EXE ist ein
  Prozess für alle Win16-Programme und kann den Merker nicht tragen.
- Eigene Programme: `GuiFileDialog` liefert lange Namen; mit
  `GFD_SHORTNAME` den 8.3-Namen, etwa für Befehlszeilen (PROGMAN).
- **Grenzen** (Entscheidung des Nutzers, 24.12.2026: kein Sonderweg):
  Programme mit eigenen Dialogen (Word, Kartei) zeigen weiter 8.3, ebenso
  Titelleiste und Liste der letzten Dateien in Win16-Programmen.

Geprüft in QEMU: Öffnen, Speichern, Speichern über eine Zwischendatei,
`OFN_LONGNAMES` auf FAT und HPFS, mit Hook auf FAT, dazu Notizen;
Win16-Testreihe 0 ungeklärt. In 86Box auf dem 386DX/40 mit 4 MB (6.8) und
auf dem 286/25 mit 16 MB (5.8): dieselben Schritte auf FAT ohne Hook,
Speichern in Notizen.

### Mehrere Dateien wählen (26.12.2026, 6.8)

`OFN_ALLOWMULTISELECT` fehlte ganz, auch für Win16-Programme: Der Dialog ließ
nur eine Datei zu. Jetzt gehen mehrere, das Programm bekommt wie unter
Windows 3.1 „Verzeichnis Name Name …“ mit 8.3-Namen. Mit `OFN_EXPLORER`
(32-Bit-Programme) trennt eine Null statt des Leerzeichens, die Namen sind
lang. Übergibt ein Programm `nFilterIndex` 0, steht nach „OK“ 1 darin, wenn es
kein eigenes Filter hat. INT 21h 56h (Umbenennen) nimmt außerdem Zielpfade über 127 Zeichen.
Geprüft mit 32-Bit-Programmen (WinZip 6.3, HTML Notepad) in QEMU, mit einem
Win16-Programm die Mehrfachauswahl noch nicht.

## Kleine Lücken in USER, gefunden mit Win32s (25.12.2026, 6.8)

Der Vergleich der Win32-Schicht mit Wine (`docs/WIN32S.md` „Stand W2“) zeigte
Fehler, die ebenso für Win16-Programme gelten:

- `WM_DELETEITEM` fehlte ganz: selbst gezeichnete Listen (auch die in
  Kombinationsfeldern) melden jetzt jeden Eintrag, der gelöscht wird, der
  mit LB_RESETCONTENT oder mit dem Fenster verschwindet (letzter zuerst).
  Programme gaben sonst den Speicher hinter dem Datenwert nicht frei.
- `WM_WINDOWPOSCHANGING` aus SetWindowPos/MoveWindow nannte die alte Lage;
  jetzt die neue, und was das Programm an Lage und Größe ändert, gilt.
- `InsertMenu` mit MF_BYCOMMAND fügt auch in Untermenüs ein.
- Statische Texte setzen Tabulatoren um (alle 8 mittleren Zeichenbreiten),
  außer SS_SIMPLE.
- `GetWindowPlacement` nennt bei versteckten Fenstern SW_SHOWNORMAL statt 0.

Win16-Testreihe (`RUNALL /X`) danach Zeichen für Zeichen wie vorher (QEMU).

## Borland Pascal 7 und Borland C++ 3.1 für Windows (6.8, 25.12.2026)

BPW.EXE und BCW.EXE bearbeiten, übersetzen und starten Programme unter der
Win16-Schicht. Vergleich mit Windows 3.11 in QEMU, zwei Funde:

- **`_lread`/`_lwrite` geben in DX den Offset des Puffers zurück.** Unter
  Windows bleibt er vom INT 21h stehen. Der Linker in BCW.EXE rechnet
  damit (DX + AX) sein Pufferende aus und meldete sonst „Bad object file
  record“, sobald eine Bibliothek größer als 4 KB war. Gefunden mit
  Datenhaltepunkten auf dem Lesepuffer.
- **`CS_CLASSDC` ist wirklich ein DC je Klasse** (`dc_own` in gdi.c, vorher
  einer je Fenster). Das Statusfenster von BCW wählt Schrift und
  Hintergrundfarbe nur einmal über das erste Textfeld; die übrigen Felder
  standen vorher weiß und in der Systemschrift da. Der DC bleibt, bis die
  Klasse weg ist.

- **Modul-Handles beginnen bei 33** (`HM1`, `IS_HMOD` in gui.h, vorher bei
  1). Unter Windows sind es Selektoren; der Resource Workshop hält Werte bis
  32 aus `GetModuleHandle` für Fehler („WORKLIB2.DLL nicht gefunden“). Im
  Code immer `m + HM1` bzw. `h - HM1` schreiben, nie `+ 1`.
- **Fensterprozeduren eigener Programme sind nach außen echte Adressen**
  (`proc_out`/`proc_in` in k16x.c, `px_pout`/`px_pin` in gsrv.c).
  `GetWindowLong`/`SetWindowLong(GWL_WNDPROC)` und `GCL_WNDPROC` gaben die
  interne Nummer mit Selektor 0002h heraus. WinSight ruft die alte Prozedur
  direkt statt über `CallWindowProc`, neben dem Programm-Manager stürzte
  das ab. Eigene Programme bekommen weiter ihre Nummer.
- **`LocalCompact` zieht die nächste Grifftabelle ab**, wenn kein Griff
  frei ist: `LocalAlloc` mit genau diesem Wert muss gelingen
  (Turbo Debugger für Windows, „Out of memory in _setargv0“).
- GUI.LOG nennt bei einer Schutzverletzung jetzt auch AX bis BP.

**Grenze:** Der Turbo Debugger für Windows (TDW.EXE aus BC++ 3.1) läuft
nicht. Er schaltet die VGA selbst über Ports in den Textmodus (erster
Zugriff 3D4h) und wird mit einer Schutzverletzung beendet. In der DOS-Box
läuft der Turbo Debugger (TD.EXE).

Geprüft in QEMU: Übersetzen, Linken und Starten aus beiden Oberflächen,
Resource Workshop (Dialog öffnen und bearbeiten), WinSight (Fensterbaum,
Nachrichten aufzeichnen, beenden), Testreihe `RUNALL` (alle Protokolle
gleich wie davor), W32KTEST und W32UTEST ohne Abweichung.

## StarOffice 4.0 und WordPerfect 6.0 (25.12.2026, 6.8)

StarOffice 4.0 (OEM, deutsch) installiert und läuft: Desktop, Text,
Tabelle, Präsentation, HTML-Dokument, Speichern, Laden, Drucken.
WordPerfect 6.0 druckt jetzt und zeigt seine Leisten wie Windows. Geprüft
in QEMU (16 MB, 640×480×16) neben Windows 3.11. Ursachen:

- Freigabe eines ungültigen Griffs (`GlobalFree`, `FreeResource`,
  `FreeSelector`) nahm der GUI ihr eigenes Datensegment weg: `own_sel()`
  lehnt Griffe eigener Segmente ab und gibt sie zurück.
- `/` in INT 21h 4Eh (Dateisuche) gilt wie `\`.
- `WNetGetUser` hat zwei Argumente; der falsche Stapel stürzte beim Laden
  eines Dokuments ab.
- Beschnittrechtecke mit 32765 liefen beim Umrechnen über 16 Bit und
  wurden leer (fehlende Knopftexte): `ladd()`/`dev_rect()` sättigen.
- `ANSI_VAR_FONT` ist „Helv“ 8 Punkt statt der Systemschrift.
- MDI: Wechsel zwischen maximierten Kindern, neues Kind bei maximiertem
  altem, neue Clientgröße (`mdi_fit`, vorher doppelter Titel),
  `MDIS_ALLCHILDSTYLES`; `ShowWindow(SW_SHOWNOACTIVATE)` stellt wieder her.
- `GWW_HINSTANCE`, `WM_INITDIALOG` der Druck- und Dateidialoge mit der
  Struktur in lParam, Kombinationsfeld bei `WM_SIZE`.
- Code des Programms läuft nur in seiner Task, auch hinter eingebauten
  Fenstern: Nachrichten an Dialoge (#32770) und an die Horchfenster der
  DDEML gehen aus einer anderen Task über den Taskwechsel (`own_only()` in
  user.c). Sonst nimmt die Prozedur DS = SS vom fremden Stapel –
  StarOffice stürzte bei Strg+Alt+Entf mit offenem Dialog ab, und das
  Druckprogramm von WordPerfect lehnte die DDE-Verbindung ab.
- `ExitWindows` fragt von vorn nach hinten und nicht mehr die Fenster
  schon beendeter Programme; `EnumWindows` und `EnumChildWindows` zählen
  in derselben Reihenfolge auf, `EnumChildWindows` samt Enkeln.
- `WM_NCACTIVATE` nennt in lParam das andere Fenster.
- Spooler-Aufträge `OpenJob` … `CloseJob`, `DeleteJob` und `SpoolFile`
  (print.c) statt fester Fehler; noch von keinem Programm gerufen, also
  ungeprüft.

Bleibt: maximierte Hauptfenster zeigen ihren Rahmen (Entwurf); Alt allein
öffnete in StarOffice das Menü nicht (Ursache behoben, „Delphi 1.0“, dort
nicht nachgeprüft); in WordPerfect kleine
Unterschiede in Dialogen (Text im Setup rechts abgeschnitten, Einzug des
Eingabefelds in Kombinationsfeldern, Schriftname in der Statuszeile).

## Zeitgeber, Malbereich und lange Klänge, gefunden mit Win32s W3 (25.12.2026, 6.8)

SPlot und WinImage (`docs/WIN32S.md` „Stand W3“) zeigten drei Fehler der
Win16-Schicht, die ebenso für Win16-Programme gelten:

- **Zeitgeber gingen verloren**: `PeekMessage` mit `PM_NOREMOVE` stellte den
  fälligen Zeitgeber schon zurück, `GetMessage` danach fand ihn nicht mehr.
  In SPlot erschien deshalb kein Kurzhinweis. Jetzt bleibt er fällig, bis ihn
  jemand abholt (`timer_due` in user.c). Und `WM_TIMER` kommt auch bei
  `GetMessage`/`PeekMessage` mit Fensterfilter.
- **`BeginPaint` bei `CS_OWNDC`/`CS_CLASSDC`**: `rcPaint` steht jetzt in
  logischen Koordinaten des DC wie bei `GetClipBox`. SPlot verschiebt den
  Ursprung mit `SetWindowOrgEx` und malte am Blattrand daneben.
- **`waveOutWrite` über 64 KB**: Der Zeiger blieb im ersten Segment stehen,
  jetzt läuft er über die Kacheln weiter (`wo_pump` in mmsystem.c).

Geprüft: `RUNALL /X` in QEMU, 13 Protokolle wie vorher, SPlot in QEMU und in
86Box (386DX/40 mit 4 MB, P3B-F mit 8 MB).

## Borland C++ 4.52 für Windows (6.8, 25.12.2026)

Das Setup installiert vollständig, die Oberfläche BCW.EXE startet und
übersetzt, linkt und startet ein C-Programm. Dafür behoben:

- **Namenstabelle der Ressourcen (Typ 15)** löst auch Typnamen auf; das
  Setup sucht Ressourcen der Art „SCR“ so (`res_nametab` in w16ldr.c).
- **Ein Programm schließt nur eigene Handles** (`h_mine` in krnl.c). Setup
  und BCW schließen blind eine Reihe von Handles und trafen damit die
  Ressourcendatei eines anderen Programms und die Schriftdatei der GUI: der
  Schrift fehlten danach Zeichen, Dialoge wurden halb so breit. In der GUI
  selbst immer `f_shut` statt `_lclose` rufen; was sie länger offen hält,
  mit `f_own` kennzeichnen.
- **Leere Segmente mit Dateistelle:** Länge 0 heißt nur dann 64 KB, wenn
  auch die Mindestgröße 0 ist. Borlands Linker schreibt sonst leere
  Segmente so; der Lader las über das Dateiende hinaus (w16ldr.c und
  kernel/neload.c).
- **Modul-Handle als hInstance eines Fensters**, dessen Prozedur in einem
  Thunk außerhalb der Module liegt: DS ist dann das der Task (`ds_fb`).
- **`TranslateMessage` zweimal für dieselbe Taste** gibt wie unter Windows
  zweimal ein Zeichen; vorher öffnete Alt+Buchstabe kein Menü.
- **MDICLIENT füllt seinen Grund bei `WM_ERASEBKGND`**, nicht erst in
  `WM_PAINT`: OWL behandelt `WM_PAINT` selbst, Dialoge blieben sonst stehen.
- INT 21h 33h (Break, Startlaufwerk, Version) beantwortet die GUI selbst.
- Mit GUITRACE nennt GUI.LOG nicht gefundene Ressourcen, die Befehlszeile
  gestarteter Programme und das Segment, an dem ein Laden scheitert.

**Hinweis zum Setup:** Am Ende startet es das Win32s-Setup von Microsoft,
das KRNL386.EXE sucht und mit einer Meldung endet. „OK“ genügt, AT-DOS
bringt sein eigenes Win32s mit.

**Eingebauter Debugger** (Einzelschritt mit F8, Haltepunkte, Programmende):

- **`InterruptRegister`** ruft bei INT 3 und Einzelschritt den Rückruf auf
  dem Stapel des Programms, Rahmen wie TOOLHELP (`_int_entry` `.dbg` in
  gcrt.asm). Der Kernel reicht Ausnahme 1 aus Ring 3 dafür wie einen
  Software-Interrupt weiter (`ne_r3int1`); ein Einzelschritt, der in den
  Kernel hineinläuft, löscht dort nur TF.
- **`TaskGetCSIP`, `TaskSetCSIP`, `TaskSwitch`** (thelp.c): Der Debugger
  schaltet aus dem angehaltenen Programm zu sich um. Die Zieltask bekommt
  einen zweiten Rahmen von `tsw`; wer umschaltet, läuft weiter, sobald
  sie abgibt (bis zum 28.12.2026 stand er bis zum Zurückschalten, siehe
  „Delphi 1.0“).
- **Meldungen `NFY_LOADSEG` und `NFY_FREESEG`**, Segmentnummer ab 1, auch
  beim Nachladen bei Bedarf. Erst danach setzt der Debugger seine
  Haltepunkte, das Laden überschriebe sie sonst. Die Sperre gegen Meldungen
  in der Meldung gilt je Task.
- **`MemoryRead` mit einem Modul-Handle** liest die Moduldatenbank.
  **`MemoryWrite` in ein Codesegment** macht es für die Dauer des Schreibens
  zum Datensegment; QEMU ließ das direkte Schreiben durch, 86Box nicht.
- **`DirectedYield`** lässt die genannte Task wirklich als nächste laufen
  (`dy_next`). Vorher kam die im nächsten Platz dran, das Programm lief
  weiter, bevor die Oberfläche einen Haltepunkt gesetzt hatte.

**`PALETTEINDEX` ohne eigene Palette** meint `DEFAULT_PALETTE` (20
Einträge); vorher war alles schwarz, der Editor zeigte weder Syntaxfarben
noch die Schrift der markierten Zeile. Außerdem galt vor dem Setzen des
Ziels noch die Palette des zuletzt bezeichneten DC (`rpd` in gdi.c).

Vergleichsfälle dazu: `TOOLHELP.*` in R_KRNL und `PAL.Standard.*` in R_PAL,
gemessen in Windows 3.11, 0 Abweichungen.

Geprüft in QEMU (Setup, Oberfläche, Übersetzen und Starten, Einzelschritt;
`RUNALL`: alle Protokolle gleich wie davor) und in 86Box (386DX/40, 8 MB:
Einzelschritt und Programmende).

## Speicher nach dem Ende eines Programms (25.12.2026, 6.8, 6.7, 5.8 und 5.7)

Vom Nutzer gemeldet: Word 6 beendet, `GUI.EXE` hielt weiter 6 MB. Gemessen
wuchs sie dazu mit jedem weiteren Start um rund 140 KB. Drei Ursachen:

- **Module im Kreis**: `WINWORD.EXE` und `WWINTL.DLL` importieren einander,
  ihre Verweiszähler erreichten nie 0, beide blieben samt `SDM.DLL` geladen.
  `dep[]` hält jetzt auch Verweise im Kreis fest (während des Ladens als
  `DEP_LD`, `cyc_set` trägt sie nach), und `w16_gc` (w16ldr.c) entlädt nach
  dem Ende eines Programms Gruppen, die sich nur noch gegenseitig halten;
  erst laufen ihre `WEP`. GUI.LOG: „Modulkreis freigegeben“.
- **Speicherblöcke ohne Besitzer**: Windows gibt die Blöcke eines Programms
  mit ihm frei, hier blieben sie liegen. `own_set`/`own_get` (main.c) merken
  je Selektor ein Byte: privater Block -> Task, `GMEM_SHARE` und Ressourcen
  -> Modul. `own_free` räumt beim Ende des Tasks bzw. Moduls auf. Keinen
  Besitzer haben Blöcke der Zwischenablage (`SetClipboardData`),
  `FarSetOwner` und Aufrufe aus der GUI selbst.
- **Aufgehobene Bitmaps**: `bm_keepfree` läuft jetzt auch beim Programmende,
  Zeichenbänder über 256 KB werden nicht mehr aufgehoben.

`tools/bp2check.py` prüft auch `get_cs2` (Aufrufer von `GlobalAlloc`).

| `GUI.EXE` (QEMU, 16 MB, 256 Farben) | vorher | jetzt |
|---|---|---|
| Word dreimal gestartet und beendet, 6.8 | 5.605 KB | 2.017 KB |
| Segmente nach jedem weiteren Word, 5.7 | +142 KB | +0 KB |
| nach dreimal Excel, 5.7 | 2.313 KB | 1.932 KB |
| nach dreimal PowerPoint, 5.7 | 2.418 KB | 1.807 KB |

Der Rest gegenüber dem Start (1,5 MB) sind vor allem Schriften. Auf dem 286
(86Box, 16 MB) sind nach drei Word-Läufen 19 statt 61 % Speicher belegt,
Word startet gleich schnell (14,9 s, danach 9,7 s).

Offen: Bei PowerPoint bleiben je Lauf rund 13 KB liegen. Nach
`TerminateApp` bleiben GDI-Objekte des Programms stehen.

Geprüft in QEMU: `RUNALL /X` (16 Farben) wie vorher, zwei Word zugleich,
Zwischenablage nach Programmende.

## Einbetten und überdeckte Kinder, gefunden mit Win32s W4 (25.12.2026, 6.8)

TechGraf (`docs/WIN32S.md` „Stand W4“) in Word 6 zeigte Fehler, die auch
Win16-Programme treffen:

- **Word 6 konnte ein Dokument mit eingebettetem Objekt nicht speichern**
  („Berechtigungsfehler“), auch in 6.7 nachgestellt. Die Verbunddatei
  blieb offen, solange noch jemand ein Unterverzeichnis davon hielt, und
  Word konnte sie nicht umbenennen. Jetzt schließt sie wie unter OLE mit der
  letzten Freigabe des Stamms, die Kinder melden danach
  `STG_E_REVERTED` (`df_shut` in `gui/stg.c`).
- **Allgemeine Schutzverletzung bei Querrufen**: Ein Stellvertreter konnte
  freigegeben werden, während sein Aufruf noch lief (`px_do` in
  `gui/olerpc.c`).
- **`OleCreateFromFile` fehlte**: „Einfügen, Objekt, Aus Datei erstellen“
  meldete in Word „Server nicht gefunden“. Der Server lädt die Datei und
  speichert in das Dokument (`Ole2CreateFromFile` in `gui/oledh.c`).
- **Verbunddateien zählen ihre Einträge** wie OLE auf: kurze Namen zuerst,
  dann nach dem Alphabet. Die Vorgabe eines `IBindCtx` ist `STGM_READWRITE`.
- **`WS_CLIPSIBLINGS`** (`sib_over` in `gui/user.c`): Sonst liegt das später
  angelegte Geschwister oben. Mit diesem Stil gilt wie unter Windows die
  Reihenfolge der Liste, beim Zeichnen wie bei der Maus. Der Rahmen mit
  den Anfassern (MFC 4) verdeckte vorher das aktive Objekt.
- **`WM_MDIGETACTIVE` nannte ein Fenster, das es nicht mehr gab**, wenn beim
  Zerstören noch `WM_CHILDACTIVATE` kam (`mdi_dead` in `gui/mdi.c`); MFC 4
  stürzte beim Schließen des letzten Fensters ab.
- **`ExtTextOut` mit verkehrtem Rechteck** füllt jetzt wie unter Windows. MFC
  zeichnet so rechte und untere Kanten (`Draw3dRect`).
- **`WM_INITDIALOG` geht über die Fensterprozedur**: Wer den Dialog schon
  beim Anlegen unterklassiert, sieht die Nachricht (MFC zentriert danach).
- **`WM_SETTEXT` am MDI-Rahmen** hängt den Namen des maximierten Kinds
  wieder an.
- **`WM_ERASEBKGND`** füllt das Schnittrechteck des DC, nicht nur den
  Arbeitsbereich: MFC füllt so den Rand seiner Leisten.

Geprüft in QEMU: `RUNALL` ohne ungeklärte Abweichung, Word 6 mit
TechGraf-Objekt anlegen, speichern, laden und bearbeiten.

## WINSOCK, gefunden mit WSOCK32 (26.12.2026, 6.8)

Der Vergleich mit Wine (`W32NTEST`, `docs/WIN32S.md`) zeigte in
`gui/wsock.c`:

- **`WSAAsyncGetHostByName`, `…ServByName` und `…ProtoByName`** kopierten nach
  Erfolg noch einmal von einem Nullzeiger (`async_put`). In 86Box (P3B-F)
  endete ein Win16-Programm so mit einer Schutzverletzung, mit der Korrektur
  läuft es. QEMU zeigt den Fehler nicht, es prüft das nicht.
- **Der eigene Rechnername** löst jetzt auf die Adressen der Netzkarten auf.
  Programme fragen so nach der eigenen Adresse.
- `listen` ohne `bind` meldet `WSAEINVAL`, `recv` und `send` ohne Verbindung
  `WSAENOTCONN`. `getsockname` nennt nach `bind` an `INADDR_ANY` die 0.0.0.0.

## Fenster, Menüs und Listen, gefunden mit Windows-95-Programmen (26.12.2026, 6.8)

Der Nachtest fremder Programme (`docs/WIN32S.md` „Nachtest in 86Box“) zeigte
Fehler, die auch Win16-Programme treffen:

- **Nachrichten an ein zerstörtes Fenster** blieben in der Warteschlange. Weil
  Fensternummern sofort wieder vergeben werden, bekam sie das nächste Fenster
  (`q_purge` in `gui/user2.c`). Ein `WM_QUIT` darin beendet das Programm trotzdem.
- **`CreateDIBitmap`** las aus dem ersten Bitmap-Kopf mehr als die Maße. Ohne
  Farbtabelle dahinter gab das eine Schutzverletzung, nur auf echter Hardware
  bzw. in 86Box.
- **`WM_MDIDESTROY`** macht erst das nächste Kind aktiv und zerstört dann. Vorher
  bekam das zerstörte Fenster noch `WM_SETFOCUS`.
- **`SetKeyboardState`** wirkt auf `GetKeyState` und `GetKeyboardState`, bis die
  nächste Taste oder Maustaste abgeholt wird.
- **`SetProp`** hat 1278 statt 256 Plätze für alle Fenster zusammen, verkettet je
  Fenster. Programme mit vielen Steuerelementen (Delphi) verloren sonst
  Eigenschaften; Anzeichen war eine Maus, die an einem Steuerelement hängen
  blieb.
- **Klick auf ein gesperrtes Fenster** aktiviert es nie mehr, auch wenn es keinen
  eigenen Dialog hat (`mouse_event` in `gui/user.c`). In Delphi gehören Dialoge dem
  Programmfenster, nicht dem Formular darunter.
- **`LB_DIR`, `LB_ADDFILE`** in Listenfeldern.
- **Menüs** schicken `WM_MENUSELECT` und `WM_ENTERIDLE`; Eingabe auf einem grauen
  Eintrag schließt das Menü.
- **Waagerechte Leiste in Listen** erscheint nur, wenn der Text breiter ist
  als die Liste.
- **`DWL_MSGRESULT`** ist vor jedem Aufruf der Dialogprozedur 0.

Geprüft in QEMU: `RUNALL` ohne ungeklärte Abweichung; die Programme in 86Box.

## Ordnerbaum und Symbole in den Dateidialogen (27.12.2026, 6.8 und 5.8)

Anlass: „Verzeichnis suchen“ im Access-2.0-Setup zeigte `[access]` statt
eines Ordnersymbols. An Windows für Workgroups 3.11 gemessen (Prüfprogramm
mit Hook, Listeninhalt, Auswahl, Elementdaten) und so nachgebaut:

- Die Verzeichnisliste (`lst2`) beginnt mit dem Weg vom Stamm bis zum
  aktuellen Verzeichnis, je Stufe 4 Punkte eingerückt, dahinter sortiert die
  Unterverzeichnisse. Keine Klammern, kein `..`; das aktuelle Verzeichnis ist
  gewählt, hervorgehoben nur mit Fokus in der Liste.
- Laufwerke (`cmb2`) tragen als Elementdaten 3 (Diskette, Wechselplatte) und
  4 (Festplatte) wie Windows, dazu 5 (CD) und 6 (Netz) ohne Messung.
- Doppelklick oder Eingabetaste in der Liste öffnet das Verzeichnis, auch
  ein höheres (`fd_godir`).
- Die Symbole sind eigene Zeichnungen (`sy_*` in `gui/commdlg.c`), gewählte
  Einträge haben die Farben der Systemsteuerung.
- Gewollt anders: Windows führt die Namen groß und zeichnet sie klein, hier
  stehen sie schon klein in der Liste; der Datenträgername fehlt.

## Lotus 1-2-3, StarOffice und PageMaker beim Betatest (27.12.2026, 6.8)

Beim Betatest der 6.8 liefen drei Prüfsteine nicht mehr oder nicht
richtig, die früher gegangen waren. Alle Funde in `gui/`:

- **ES nach `_lwrite` & Co.** (`gui/krnl.c` `es_get`/`es_set`): Unter
  Windows liegt unter `_lopen`, `_lcreat`, `_lclose`, `_lread`, `_lwrite`
  und `_llseek` nur ein INT 21h, ES bleibt stehen. Der Entpacker im Setup
  von Lotus 1-2-3 5.0 füllt danach sein Fenster über ES weiter. Seit die
  Handletabelle fern liegt (9e33b74d, 15.12.2026, also auch in 6.6 und
  6.7), waren die ausgepackten Dateien ab 26.624 Byte beschädigt, das
  Setup endete mit einer Schutzverletzung.
- **Ungültiges Elternfenster** (`cw_body`): `CreateWindow` legt dann wie
  Windows kein Fenster an. Vorher konnte das neue Fenster den Platz des
  zerstörten bekommen und war sein eigenes Elternfenster, `children_move`
  lief endlos.
- **Schrift eines Dialogs** (`gfx_fbase`): „nicht verwirklicht“ wurde am
  Maß 8×16 erkannt. Das hat auch MS Sans Serif 10 Punkt fett. Der Dialog
  verlor sie, `WM_GETFONT` lieferte 0, und das Lotus-Setup zerstörte
  darauf sein eigenes Hauptfenster.
- **Fehler im `WEP` einer DLL** (`lib_wep`, `gui_xcpt`): Die DLLs eines
  beendeten Programms entlädt die Hauptschleife. LCOMSTF.DLL (Lotus)
  liest im `WEP` einen Block, den das Programm schon freigegeben hat; das
  beendete die ganze Oberfläche. Jetzt kehrt die Ausnahme über
  `Catch`/`Throw` nach `lib_call` zurück, die DLL wird entladen, der
  Fehler steht im GUI.LOG.
  Dasselbe gilt für `LibEntry` beim Laden (`lib_call`): DLLs einer
  unvollständigen StarOffice-Installation rufen dort eine Funktion, die
  es nicht gibt; vorher blieb die Oberfläche stehen, jetzt meldet sie die
  DLL als fehlend.
- **Aktuelles Verzeichnis je Programm** (`cd_sync`, `cd_note`, `cd_new`):
  Windows führt es in der Taskdatenbank. Bei uns galt ein Wechsel für alle
  Win16-Programme. Das Setup von StarOffice 4.0 löschte beim Aufräumen
  deshalb sechs Dateien im Programmverzeichnis statt in `\TEMP`; das
  Programm startete danach nicht. Umgestellt wird erst, wenn ein Programm
  einen Pfad braucht. Win32-Programme rufen den Kernel selbst auf, dort
  stellt `task_run` um. Regel: Wer in `gui/` für ein Programm Laufwerk
  oder Verzeichnis liest, ruft vorher `cd_sync()`, wer es wechselt,
  danach `cd_note()`.
- **`AddFontResource` mit bloßem Namen** (`gui/ttf.c` `tt_wo`): PM5.EXE lädt
  die Symbolschriften von PageMaker 5 als Module vor, PM5APP nennt nur
  noch `ALDFONTE.FON`. Wie Windows zählt jetzt zuerst ein geladenes Modul
  dieses Dateinamens, dann das SYSTEM-Verzeichnis, dann der Suchweg für
  Module. Vorher: „Unable to load icon DLL for this screen“.
- **Zeichen 0 bis 31 in Rasterschriften** (`RS_HEAD`): Sie teilten sich
  einen Platz, der Werkzeugkasten von PageMaker zeigte achtmal den Pfeil.

Geprüft in QEMU: Lotus-Setup von CD bis „Install Complete“ samt Gruppen,
StarOffice-Setup und Start des Programms, PageMaker mit leerer Seite,
Win16-Testreihe 0 ungeklärt. Das Lotus-Setup fragt am Ende nach
`C:\AUTOEXEC.BAT`; fehlt die Datei, „No“ wählen.

## Word speicherte nicht auf leere Datenträger (6.8, 28.12.2026)

„Speichern unter“ nach `A:\NEU.DOC` auf eine frisch formatierte Diskette tat
nichts, ohne Meldung; nach C: ging es. Word fragt mit INT 21h 4300h, ob es
die Datei gibt, und erwartet Fehler 2. `f_ent` (krnl.c) schloss aber aus
„kein erster Eintrag“ auf ein fehlendes Verzeichnis und meldete 3 – jedes
Unterverzeichnis hat „.“, nur der Stamm darf leer sein. Dasselbe in 4Eh
(3 statt 18). Beide fragen jetzt `no_dir`; ist das Laufwerk nicht lesbar,
bleibt es bei 3. DOS-Box, OS/2 und Win32s waren nicht betroffen. QEMU: Word
speichert auf leere Diskette und Platte, RUNALL 0 ungeklärt.

## Feste LocalAlloc-Blöcke wie Windows 3.1 (6.8, 27.12.2026)

Windows 3.1 rundet die Länge eines festen Blocks (`LMEM_FIXED`) auf 4 auf,
`LocalSize` nennt den gerundeten Wert. Bei uns lag der nächste Kopf bis zu
zwei Byte früher. Das Setup von Microsoft C/C++ 7.0 schreibt über seine 5
angeforderten Byte hinaus bis 8, zerstörte so den nächsten Kopf und blieb
beim Bauen der Bibliotheken stehen. Jetzt `lh_fixed` in `gui/krnl.c`;
`LocalSize(100)` ist wie unter Windows 100. Geprüft mit dem Setup und der
Win16-Testreihe (0 ungeklärt, QEMU). Steckt auch in 6.7.1.

## Win16-Programme in eigenem Prozess (6.9, 29.12.2026)

Je Programm per Haken in den Programmeigenschaften oder für alle mit
`SET WIN16PROC=1`, Vorgabe aus: `docs/ZWEI-PROZESSE.md`. Für neuen Code im
Lader: Selektoren für Programmcode immer mit `xw_dx()` als DX an
`SEG_ALIAS`/`SEG_TOCODE` geben, sonst läuft das Segment im falschen Prozess.

## Visual C++ 1.5 (6.8, 27.12.2026)

Prüfstein aus dem Paket des Nutzers (Professional, CD): Setup „Typical“,
Visual Workbench, App Studio, AppWizard und ClassWizard; Übersetzen mit CL
und NMAKE in der DOS-Box (`docs/DOSBOX.md` „DOSXNT“). Ein mit AppWizard
erzeugtes MFC-Programm wird gebaut und läuft samt Seitenansicht. Behoben:

- **Strukturen der Nachrichten liegen auf dem Stapel** des Aufrufers, wie
  in Windows: CREATESTRUCT, das Rechteck von WM_NCCALCSIZE, MINMAXINFO,
  WINDOWPOS, MEASUREITEM, DRAWITEM, DELETEITEM. Die Visual Workbench nimmt
  aus `lParam` nur den Offset und liest über DS (= SS); mit unseren festen
  Puffern gab es #GP beim ersten Editorfenster. **Regel**: Was ein Programm
  über `lParam` bekommt, ist eine lokale Variable (Zugriff wegen `-zu`
  immer `FAR`), nie `static`. Damit entfallen auch die Puffer je
  Verschachtelungstiefe (`csv[]`).
- **Menüname einer Klasse** (`cls_menu`, `gui/user2.c`): `RegisterClass`
  kopiert ihn. Die Workbench baut ihn auf dem Stapel, bis `CreateWindow`
  stand dort etwas anderes und das Fenster hatte kein Menü.
- **Atome** (`gui/krnl.c`): 128 Plätze für alle waren zu wenig, ein Projekt
  legt einige hundert an, und bei `AddAtom` = 0 stürzte die Workbench ab.
  Jetzt 2048, das Namenssegment wächst; lokale Atome gehören der DGROUP
  des Rufers und verschwinden mit dem Modul (`atom_mod_free`).
- **`wsprintf`**: Genauigkeit bei Zahlen (`%.4d`, `%.8lX`) heißt
  Mindestzahl der Ziffern.
- **MDI-Kinder**: Breite und Höhe je für sich Vorgabe, auch bei 0.
- **Listen** ohne `LBS_NOINTEGRALHEIGHT` schrumpfen auf ganze Zeilen
  (WM_SIZE); im ClassWizard lief sonst Text in die Listen.
- **Kind-Dialoge** behalten die unteren 16 Stilbits (MFC merkt dort
  `CBRS_TOP`); die Knopfleiste der Seitenansicht fehlte.
- **Fenster mit eigenem Rahmen** (WM_NCCALCSIZE, `nc_own`): unser Rahmen
  zeichnet nicht mehr in den Arbeitsbereich (Werkzeugleiste von App
  Studio).

**Build in der Oberfläche** (28.12.2026): „Build“, „Rebuild All“, „Stop
Build“ und der Sprung zur Fehlerstelle mit F4 gehen, das Übersetzen läuft
in der DOS-Box und meldet seine Ausgabe ins Fenster „Output“. Einzelheiten
`docs/WIN32S.md` „Pipes und Textprogramme“. Dazu: Ein Programmpfad mit
Schrägstrichen (`GUI C:/MSVC/BIN/MSVC.EXE`, WinExec) wird auf `\` umgesetzt.
`GetModuleFileName` meldete ihn sonst mit `/`, und die Workbench fand ihr
eigenes Verzeichnis nicht (Include-Dateien fehlten beim Übersetzen).

**Debugger** (28.12.2026): Haltepunkte, Einzelschritt, Aufrufliste, lokale
Variablen, Register und „Stop Debugging“ gehen. Behoben: Endete ein Programm
hart (Stop Debugging, Task-Manager, Absturz), blieben die Plätze seiner
MDI-Clients, Dialoge, Listen, Kombinations- und Textfelder belegt; weil
Fenstergriffe wieder vergeben werden, meldete WM_MDIGETACTIVE dem nächsten
Programm ein fremdes Kind (Assertion der MFC). `user_task_end` ruft jetzt
`mdi_gone`, `dlg_gone`, `cb_gone` und `ed_gone`; neue eingebaute
Fensterarten mit eigener Tabelle dort ergänzen. CodeView für DOS (CV.EXE)
läuft in der Box (`docs/DOSBOX.md` „DOSXNT“). **CodeView für Windows
(CVW.EXE) geht nicht**: Es verlangt den VxD CVW1.386, fremde VxDs lädt
AT-DOS nicht.

Beispiele (28.12.2026, QEMU): Alle 47 fertigen Programme der CD aus den
Ordnern der MFC und von OLE 2 starten ohne Absturz. Bedient: OCLIENT mit
HIERSVR (Objekt einfügen, im Dokument bearbeiten), DISPDEMO mit SPOLY und
CALCDRIV mit DSPCALC2 (Automatisierung), CATALOG, ENROLL und DYNABIND
(ODBC, Datensätze blättern), Steuerelemente im VBX-Format. MS Query öffnet
die Datenquelle, zeigt Tabellen und Datensätze. Setup „Typical“ auf einem
frischen Abbild: durch, die Programmgruppen stehen im Programm-Manager.
Keine Fehler von AT-DOS: Die `.REG` der Beispiele nennt die Server ohne
Pfad (Ordner in den `PATH`), MSQUERY sucht seine Hilfekarten im aktuellen
Verzeichnis, SPEAKN verlangt Windows für Stifte. Offen, nicht mit Windows
verglichen: Die Hilfekarte von MS Query ragt bei 640×480 rechts über den
Rand; einzelne Texte im Setup sind am Ende abgeschnitten (Ersatzschrift
für MS Sans Serif ist breiter).

Geprüft in QEMU, Win16-Testreihe 0 ungeklärt (16 Farben). Mit 256 Farben
weichen nur `R_GDI` und ein Bild in `R_MF` ab (Sollwerte für 16 Farben)
und `R_MSG` um WM_QUERYNEWPALETTE; `R_PAL8` 0 ungeklärt. Kein Fehler von
AT-DOS: AppWizard zeigt im Projektnamen anfangs `*.*`; `CL /AL` braucht
`LLIBC7.LIB`, die „Typical“ nicht einrichtet.

## WordStar für Windows 2.0 (6.8, 27.12.2026)

Prüfstein aus den Disketten des Nutzers: Setup, Schreiben mit Umlauten,
fett und kursiv, Schrift und Größe, Grafikrahmen mit BMP, Speichern,
Öffnen, Drucken (PCL), Hilfe, Beenden mit Rückfrage. Verglichen mit
Windows 3.11. Behoben:

- **Rückgabe von Haken** (`gui/u16x.c`): Bei WH_KEYBOARD und WH_CBT zählt
  nur AX. Der Tastaturhaken von WordStar liefert BOOL und lässt in DX
  Reste stehen; wir prüften DX:AX, damit galt jede Taste als verworfen und
  man konnte nichts tippen.
- **INT 21h 5Ah und 5Bh** (`dos_int1`, `gui/krnl.c`): 5Ah (Datei mit
  eigenem Namen) fehlte. Der Setup-Baukasten von Microsoft sperrt in so
  einer Datei einen Bereich und meldete deshalb, SHARE fehle. 5Bh legt nur
  noch neu an (Fehler 80, wenn es die Datei gibt), vorher überschrieb es.
- **Dateidialog mit Platzhalter** (`fd_ok`, `gui/commdlg.c`): Nach OK auf
  `*.wsd` bleibt das Muster stehen und ist markiert. WordStar schickt das
  beim Öffnen selbst, der getippte Name landete sonst davor.
  Zeigt das Muster auf ein leeres Laufwerk (`a:\*.txt`), kommt seit
  28.12.2026 „Laufwerk nicht bereit.“ und der Dialog bleibt, wo er war;
  vorher geschah nichts (QEMU, Notizen).
- **WM_NCPAINT ohne Rand** (`nc_paint`, `gui/user.c`): Auch ein Fenster
  ohne Rand, aber mit Titel bekommt die Nachricht. Die Grafikleiste
  zeichnet darin Rahmen und Titel selbst.
- Atome: siehe „Visual C++ 1.5“ (WordStar: „Can't create directory for
  temporary files“).

Kein Fehler von AT-DOS: Ein eingefügtes Bild erscheint erst, wenn man den
Rahmen verlässt, unter Windows 3.11 ebenso. Nur Optik: Die Statuszeile
schneidet „Page 1 of 1“ ab, unsere Systemschrift ist etwas breiter.

Geprüft in QEMU (alles oben; das Setup nach der letzten Änderung bis
Diskette 2, Win16-Testreihe mit 16 Farben 0 ungeklärt) und in 86Box
(386DX/40, 4 MB: Start, Schreiben, Speichern).

## Visual Basic 4.0 (6.8, 27.12.2026)

Prüfstein aus dem Paket des Nutzers (Professional, CD), 16-Bit-Fassung
`SETUP\SETUP16.EXE`: Setup „Complete“, Entwicklungsumgebung, Formular mit
Code, Start in der Umgebung, übersetzte EXE, alle 36 Beispiele, eigene
Steuerelemente (VBX und 16-Bit-OCX), OLE-Automatisierung zwischen zwei
VB-Programmen, Jet/DAO (VISDATA mit SQL auf BIBLIO.MDB). Behoben:

- **Task-Handles sind Selektoren** (`th_out` in `gui/thelp.c`, `th_in` in
  `gui/user2.c`): Unter Windows ist ein HTASK der Selektor der Task-Tabelle
  (TDB). Microsofts COMPOBJ liest darin, bei uns war er eine kleine Zahl
  und das gab #GP. Jetzt liegt je Task ein Abbild der TDB bereit, mit den
  Feldern, die Windows 3.11 zeigt (Kennung „TD“ bei FAh, Name bei F2h,
  Module 1Ch/1Eh, PSP 60h). **Regel**: innen Task + 1, nach außen `th_out`,
  von außen `th_in` (nimmt beides; `task_nr`: nur laufende). `mmio.c` und
  `mci.c` liegen in GUI.EXE und nehmen `th_sel`. `GetCurrentTask` liefert nie 0, auch nicht
  in LibEntry einer importierten DLL (OC25.DLL stürzte daran ab).
- **OLE erst geladen, wenn es jemand benutzt** (`ole_loaded`,
  `gui/krnl.c`): `GetModuleHandle("OLE2")` ist 0, solange kein laufendes
  Modul es importiert oder geladen hat. Das Setup verweigerte sonst die
  Arbeit („OLE 2.0 DLL's running“).
- **WinExec mit Teilpfad** (`we_rel`): „SETUP\SETUP16.EXE“ wird auch neben
  dem Aufrufer gesucht. Programm-Manager und Datei-Manager starten ein
  Programm ohne eigenes Arbeitsverzeichnis in seinem Verzeichnis.
- **Kombinationsfeld** (`gui/combo.c`): Es meldet sich eine neue Auswahl
  selbst als WM_COMMAND mit LBN_SELCHANGE, wie Windows; die Umgebung
  wartete beim Start endlos darauf. Links, Rechts, Pos1 und Ende gehören
  dem Eingabefeld.
- **Stapelzugabe** (`gui/w16ldr.c`) nur für Programme mit kleinem Stapel.
  Übersetzte VB-Programme bringen 40.000 Byte mit, kamen mit der Zugabe
  über 64 KB und stürzten ab.
- **WM_SYSCHAR** geht immer als SC_KEYMENU weiter, auch ohne eigenes Menü:
  Alt+F aus einem Formular öffnet das Menü des Hauptfensters.
- **SetMenu** schickt die Lagemeldungen wie Windows, und die Kinder rücken
  mit der Arbeitsfläche (`win_move`). Formulare mit Menü standen eine
  Menüzeile zu hoch.
- **Lesen über 64 KB** (`f_rwx`): `_lread`, `_lwrite` und INT 21h 3Fh/40h
  laufen über die Grenze eines Selektors, wenn der Block weitergeht. ATM
  meldete sonst „Too many files“.
- **CreateBitmap mit 4 Ebenen** liest die Bits ebenenweise wie
  `GetBitmapBits`; die Flaggen in ATM hatten falsche Farben.

Kein Fehler von AT-DOS, unter Windows 3.11 ebenso: schwarzes Codefenster,
„Can't find project or library“ (THINGTST, DLGTEST) und Fehler 429
(GRAVTEST ohne laufendes GRAVITY). BIBLIO erwartet `C:\VB` als
aktuelles Verzeichnis. Offen, nur Optik: In WINSEEK bricht „Search
Criteria:“ um, unsere Systemschrift ist etwas breiter.

Die 32-Bit-Fassung läuft in der 6.8 nicht: `docs/WIN32S.md` „Visual Basic
4.0 (32 Bit)“.

Geprüft in QEMU; Win16-Testreihe (16 Farben) 0 ungeklärt, auch in Bochs,
das anders als QEMU Nullselektoren und Zugriffsrechte streng prüft;
Win32-Reihe wie zuvor. Kein Lauf in 86Box, reine Programmlogik.

## Delphi 1.0 (6.8, 27.12.2026)

Prüfstein aus dem Paket des Nutzers (deutsch, 16 Disketten). Setup,
Umgebung, Übersetzen, Start mit F9, Debugger (Haltepunkt, Einzelschritt,
Auswerten, Aufruf-Stack, Zurücksetzen) laufen, dazu Beispiele samt Paradox-
Tabelle über die BDE (FISHFACT). Das übersetzte Programm ist Byte für Byte
dasselbe wie unter Windows 3.11. Ursachen, jeweils neben Windows gemessen:

- **LibEntry in der neuen Task** (`task_libs` in `gui/krnl.c`, gerufen aus
  `tstart`): Der Startcode fest eingebundener DLLs läuft unter Windows auf
  dem Stapel des neuen Programms, bei uns lief er beim Laden auf dem des
  Aufrufers. Die Skriptmaschine des Setups merkt sich dort SS und übersprang
  danach alle Auswahldialoge. Scheitert LibEntry, endet das Programm wie
  unter Windows ohne Meldung; `LoadLibrary` liefert dann 0. Eine DLL, deren
  LibEntry nie lief, bekommt kein WEP (`nolib`). Reihe `R_LIB`.
- **Moduldatenbank über TOOLHELP** (`gui/thelp.c`): `GlobalHandleToSel(
  hModule)` gab einen toten Selektor, der Debugger las 0 Segmente und lief
  65.535-mal. `GLOBALENTRY.wData` nennt jetzt die Segmentnummer, sonst
  erkannte Delphi seinen eigenen Haltepunkt nicht.
- **Stapelablauf** (`StackTraceCSIPFirst`, `StackTraceNext`) nachgebildet.
  `StackTraceFirst` für eine wartende Task liefert weiter nichts: ihr Stapel
  endet bei uns im Code der Oberfläche.
- **PM_NOYIELD** (`PeekMessage`): Der Debugger fragt so nach seiner
  Nachricht, während das Programm im Haltepunkt steht. Wir gaben trotzdem
  ab, das Programm lief weiter, und Delphi meldete „Division durch Null“.
  Jetzt kommt nur die Hauptschleife dran (Eingabe) und danach gleich wieder
  dieselbe Task (`dy_next`), höchstens achtmal hintereinander.
- **SP beim Start gerade** (`gui/w16ldr.c`): Bei ungerader Datengröße war
  auch der Stapelzeiger ungerade. Bit 0 im gesicherten BP heißt aber
  „ferner Aufruf“; „Auswerten“ (Strg+F7) stürzte damit ab.
- **Menü per Tastatur** (`def_key` in `gui/user2.c`): `DefWindowProc` macht
  aus Alt+Zeichen, F10 und Alt allein WM_SYSCOMMAND/SC_KEYMENU, auch ohne
  eigenes Menü und erst beim Loslassen (F10, Alt). Alt allein erreichte
  die Programme vorher nicht (auch StarOffice). R_MSG `USER.Taste.*`.
- Das Segment mit dem Einsprung liegt beim Start im Speicher, auch bei
  LOADONCALL (`seg_here`): Delphi setzt dort seinen ersten Haltepunkt.

Bekannt: `ModuleFirst`/`ModuleNext` nennen die eingebauten Module (KERNEL,
USER, GDI …) nicht. Mit eingeschalteter Spur (`GUITRACE`) schreibt F10 die
Fensterliste, statt das Menü zu öffnen.

Zweiter Durchgang (28.12.2026):

- **Listenfelder** (`gui/dlg.c`): Windows vergrößert sie beim Anlegen ringsum
  um einen Punkt, zwingt ihnen keinen Rand auf und gibt ihnen mit WS_HSCROLL
  auch die senkrechte Leiste. Bei uns blieb die mit 0 x 0 angelegte Liste des
  Objektinspektors leer, danach war die Namensspalte nur 33 Punkte breit. Gilt
  für Win16-Programme; FX-Programme behalten den Rand. R_CTL
  `USER.Ctl.ListRand.*`.
- **Fenster kleiner als ihr Rahmen** (`nc_calc`): Breite wird wie unter
  Windows negativ. R_MSG `USER.Klein.*`.
- **Mehr Listen und Kombinationsfelder**: 64 und 48 statt 16 und 12 für alle
  Programme zusammen, Tabellen fern. „Optionen, Umgebung“ meldete sonst
  „Fehler beim Erzeugen eines Fensters“.
- Das Beispiel MASTAPP hält mit „Ungültiger Wert der Eigenschaft“ an. Windows
  3.11 meldet an derselben Stelle dasselbe, der Fehler steckt im Beispiel.

Dritter Durchgang, die mitgelieferten Werkzeuge (28.12.2026):

- **Dialoge mit CTL3D blieben weiß** (`dlg_from` in `gui/dlg.c`): CTL3D
  erkennt einen Dialog im CBT-Haken an der Klasse als Atom 8002h, wir
  nannten dort eine interne Nummer. Trifft jedes Programm mit CTL3D, auch
  das Setup. R_DLG `USER.Dlg.Haken.*`. Die Elemente des Dialogs meldet
  Windows ebenfalls mit Atomen, wir mit Namen.
- **Lücken in der Eintragstabelle** (`ent_lookup` in `gui/w16ldr.c`):
  `GetProcAddress` und Importe bekamen für eine unbelegte Nummer in einer
  Lücke eine zufällige Adresse statt 0. ODBC fragt den dBASE-Treiber nach
  Nummer 44, die es nicht gibt, und rief sie auf: ReportSmith stürzte beim
  Öffnen jedes Berichts ab. R_LIB `KERNEL.GetProcAddress.*`.
- **Griff aus FindResource** (`rs_tab` in `gui/krnl.c`): 64 statt 8 Plätze,
  dieselbe Ressource behält ihren Griff. Die Datenbankoberfläche lud sonst
  statt der Dialogvorlage einen Sprachtreiber. R_LIB `KERNEL.Resource.*`.
- **EnumChildWindows für den Desktop** zählt alle Fenster auf (WinSight
  zeigte keines). R_USER `USER.Enum.Desktop`.
- **INT 21h mit `/` im Pfad** (`f_ent`): 43h, 5Bh und 6Ch fanden solche
  Dateien nicht, InterBase-SQL (WISQL) startete nicht. R_KRNL
  `File.Attr.A.Schraeg`.

Vierter Durchgang, DDE-Beispiel, OLE und Debugger mit Formular
(28.12.2026):

- **Haltepunkt im laufenden Fensterprogramm** (`TaskSwitch` in
  `gui/thelp.c`): Wer umschaltet, läuft unter Windows weiter, sobald die
  andere Task abgibt, wie bei `DirectedYield`. Bei uns stand er, bis jemand
  zurückschaltete. Der Rückruf des Debuggers meldet den Halt aber erst
  danach: Das Programm stand, und die Oberfläche zeigte weiter „Läuft“.
  Derselbe Fehler steckte im Debugger von Borland C++ 4.52 (Haltepunkt
  hinter einem Knopf). Neue Reihe `R_WAIT`.
- **Formulare mit TMemo** (`find_class`, `own_mod`, `GetExePtr`): Als
  hInstance steht dort ein Speicherblock, Windows sucht die Klasse beim
  Besitzer des Blocks. Bei uns: „Fehler beim Erzeugen eines Fensters“.
  `FarSetOwner` setzt den Besitzer jetzt wirklich. R_LIB
  `USER.Klasse.Speicherblock`. Nur ohne Spur prüfbar: Mit `GUITRACE` kommt
  der Aufruf aus unserem Zwischenstück, der Block hat dann keinen Besitzer.
- **DDEML** (`gui/ddeml.c`): CONVINFO wie Windows, Verbindungen auch beim
  Kunden geführt (64 Plätze), Reihenfolge und Zähler bei `DdePostAdvise`,
  warme Verbindungen ohne XTYP_ADVREQ, Fehler bei Format 0. Wer selbst
  auflegt, bekommt kein XTYP_DISCONNECT; der Server aus dem Beispiel stürzte
  sonst beim Schließen ab. Nach XTYP_DISCONNECT ist der Griff des Kunden
  ungültig. R_IPC `IPC.DDEML.Info.*`.
- **Menü per Tastatur** (`gui/menu.c`): Anfangsbuchstabe auch ohne `&`,
  WM_MENUCHAR aus Klappmenüs, links/rechts ohne offenes Klappmenü markiert
  nur, Esc kehrt zur Leiste zurück. `keybd_event` erreicht offene Menüs.
  R_MSG `USER.MenuBuchstabe.*`, `USER.MenuLeiste.Tasten`.
- **DrawText** zählt `&` beim Umbruch nicht mit. R_TXT `TXT.Ausmass.calc.*`.
- **Dialogvorlagen**: Text als Nummer (FFh), Zusatzdaten als
  `lpCreateParams`, SS_ICON mit Nummer (Bild im Setup). R_DLG
  `USER.Dlg.Nummer`, `USER.Dlg.Daten`.

Bekannte Unterschiede:

- Hält das Programm in einer Menüfunktion an, bleibt das Bild des
  Klappmenüs stehen, bis es weiterläuft. Unter Windows verschwindet es.
- Ein leeres mehrzeiliges Eingabefeld mit WS_VSCROLL zeigt unter Windows den
  Schieber, bei uns nicht. `DrawText` mit DT_CALCRECT nennt für ein
  Rechteck, das schmaler ist als ein Wort, eine andere Breite.

Geprüft in QEMU (Win16-Testreihe; Win32-Reihe A, G, K, L, O, R, T, U), reine
Programmlogik. Der Debugger von Borland C++ 4.52 wurde mit dem Beispiel
SOUNDER gegengeprüft, auch unter Windows 3.11.

## Westwood Monopoly: Funde in der gemeinsamen Schicht (6.8, 27.12.2026)

Das Spiel ist ein Win32s-Programm mit WinG (`docs/WIN32S.md` „Westwood
Monopoly“). Diese Fehler treffen auch Win16-Programme:

- **Zeitgeber über 65.526 ms feuerten ununterbrochen** (`TM_STEP` in
  `gui/gui.h`): `(ms + 9) / 10` lief über das 16-Bit-Wort und ergab 0. Das
  Spiel verlangt 65.535 ms. Im Netzspiel öffnete jede dieser Nachrichten
  eine weitere Nachrichtenschleife, nach rund 150 Stufen war der Stapel
  voll (#GP mitten in USER). Ebenso `timeSetEvent` und
  `SetDoubleClickTime`.
- **Reihenfolge der Zeitgeber** (`timer_due`): geliefert wird der, der am
  längsten fällig ist. Vorher gewann immer der niedrigste Platz, ein
  schneller Zeitgeber ließ die anderen nie zum Zug kommen.
- **FD_READ sofort** (`ws_one` in `gui/wsock.c`): Bleiben nach `recv` Daten
  übrig, folgt die nächste Nachricht gleich, nicht erst aus der
  Hauptschleife. Wer je Nachricht einen Satz liest, kommt sonst nicht nach.
- **Kurze Sätze ganz oder gar nicht** (`tcp_send` in `net/tcp.h`): Ein
  nicht blockierender Socket nimmt Stücke bis 1.024 Byte nur vollständig,
  sonst WSAEWOULDBLOCK. Passend dazu meldet SEL_WRITE erst ab 1.024 Byte
  Platz (`TX_LOW`). Vorher ging die halbe Nachricht hinaus und die
  Gegenseite verlor den Takt.
- **GetDriveType kennt CDs**: 4 (wie MSCDEX unter Windows 3.1), Win32 5.
- **Port 3DAh/3BAh** (`gp_priv`): Das Statusbit wechselt, sonst wartet ein
  Programm ewig auf den Bildrücklauf.
- **DIB-Abschnitte zeilenweise** (`ds_inr`, `ds_outr`, `ds_sync` in
  `gui/gdi.c`): Der Abgleich zwischen den Bits des Programms und unserer
  Bitmap umfasst nur noch die Zeilen, die ein Aufruf berührt. Vorher lief
  er je TextOut über das ganze Bild (640 × 432), auf dem 486 mit 33 MHz
  rund 20 s Stillstand vor jedem Film, jetzt 2 bis 4 s. Was das Programm
  seit dem letzten GDI-Aufruf selbst geschrieben hat, gilt und wird nicht
  mehr überschrieben (verschwundene Spielernamen).
- **Farbe mit oberstem Byte FFh** (`rp`): Nummer der Systempalette, so
  malen WinG-Programme mit festen Plätzen.

Geprüft in QEMU (Win16-Testreihe 0 ungeklärt, R_PAL8 0 ungeklärt) und in
86Box (486DX 33 MHz, 32 MB, Millennium II).

## Dateien, Sperren und Programmende (29.12.2026)

Fünf Fehler in `gui/krnl.c`, gemessen gegen Windows 3.11 mit SHARE
(`gui/demo/r_fil.c`, `docs/WIN16-TEST.md`):

- **Sperrtabelle voll**: INT 21h/5Ch meldete Erfolg, ohne zu sperren. Jetzt
  Fehler 36 wie SHARE, `lk_set` liefert 33 (Konflikt) oder 36.
  Damit reichten die 32 Plätze nicht mehr: Access 2.0 meldete beim Laden
  der Add-Ins „Anzahl der MS-DOS-Dateisperrungen überschritten“ und danach
  „Einige Bibliotheksmodule konnten nicht geladen werden“ (vom Nutzer
  gemeldet, 30.12.2026). Die Tabelle wächst jetzt in Stücken von 64 bis
  2.048 Sperren in einem eigenen Segment (Office trägt für MS-DOS
  `SHARE /L:500` ein); 640 Byte ab der ersten Sperre.
- **Datei über ein zweites Handle gekürzt**: das erste schrieb danach an
  der falschen Stelle, weil es mit der alten Größe rechnete (`f_rw`).
- **Programmende**: offen gelassene Dateien blieben offen und gesperrt,
  bis die Oberfläche endete. `h_task_end` schließt sie wie DOS.
- **„Laufwerk nicht bereit“**: rief ein Zeitgeber währenddessen INT 21h,
  überschrieb er die gesicherten Register; „Wiederholen“ endete mit einer
  Schutzverletzung. Die Sicherung liegt jetzt auf dem Stapel.
- **WinExec** eines Programms, dessen DLL wieder eine DLL einbindet,
  lieferte die falsche Instanz bzw. den falschen Namen (`we_keep`).

## Aufklappliste „Laufwerke“ in Word 6 (30.12.2026)

Vom Nutzer gemeldet (Bild und Video, 86Box P3B-F): In Datei > Öffnen klappte
ein Klick auf den Rollpfeil der Laufwerksliste sie zu, der Dialog wurde
inaktiv; weiter unten stehende Laufwerke waren mit der Maus nicht zu
erreichen. Danach lag die Liste auch einmal hinter dem Dialog. Kein
Rückschritt der 6.9, der Code war älter. Word zeichnet diese Listen selbst:
ein Fenster ohne Besitzer mit einem Steuerelement SCROLLBAR darin. Drei
Abweichungen, gemessen gegen Windows 3.11 (R_MSG `USER.Durch.Leiste*`,
`USER.Seq.Oben.Klick.gesperrt*`):

- **SCROLLBAR holt sich den Fokus nur mit WS_TABSTOP** (`sbctl_proc`), bei
  uns immer; damit wurde die Liste aktiv, und Word klappte sie zu.
- **Gesperrte Kinder** übergeht die Suche nach dem Fenster unter der Maus
  (`child_at`, auch WindowFromPoint): den Klick samt WM_MOUSEACTIVATE
  bekommt, was darunter liegt. Bisher aktivierte er das Fenster ohne
  Rückfrage; Word sperrt die Leiste, wenn nichts zu rollen ist.
- **Klick ins gesperrte Hauptfenster** neben dem Dialog tut nichts weiter,
  wenn schon ein Fenster desselben Programms aktiv ist (`pop_click`,
  `gui/user2.c`). Bisher kam der Dialog nach vorn und verdeckte die offene
  Liste. Ist ein anderes Programm aktiv, kommt der Dialog wie bisher.

Geprüft in QEMU: Word 6 mit fünf Laufwerken (rollen, letztes wählen,
mehrmals auf- und zuklappen, Klick daneben), R_MSG, R_CTL, R_DLG und R_USER
0 ungeklärt.

## Systemfeld und Knöpfe des Dokumentfensters (31.12.2026)

Gemeldet mit Bild (Word 6 in 86Box): Das Feld mit dem Strich links in der
Menüzeile sah anders aus als unter Windows. An Windows 3.11 Punkt für Punkt
abgenommen (eigenes Testprogramm mit MDI-Fenstern und den OBM-Bitmaps):

- **Der Strich ist im Kindfenster kurz** (7 Punkte), im Hauptfenster und in
  Dialogen lang (13). Das gilt für jedes Fenster mit `WS_CHILD`, maximiert
  oder nicht, also auch für die Gruppen im Programm-Manager. Gezeichnet in
  `ui_sysbar` (`gui/menu.c`) für Titel, Menüzeile und Bitmap.
- **`OBM_CLOSE`** sind zwei flache Felder, links lang, rechts kurz; bisher
  zwei erhabene mit langem Strich. Word zeichnet sein Feld daraus.
- **Bitmaps in der Menüzeile** stehen ganz links ohne Einzug und sind einen
  Punkt breiter als das Bild; eine rechtsbündige schließt mit dem Rand ab.
  Bisher galten je Seite 7 Punkte Abstand und rechts weitere 4. Passt der
  Knopf nur knapp nicht mehr, rückt er über den Abstand des letzten Eintrags.
- **Knopf Wiederherstellen**: Pfeile enger zusammen (`ui_updown`);
  `OBM_REDUCE`, `OBM_ZOOM`, `OBM_RESTORE` samt gedrückten mit schwarzem Strich
  links.

Unverändert bleiben die Maße unserer Oberfläche (Feld 19 Punkte und Strich,
Windows 18 und Strich) und die Schrift.

Geprüft in QEMU: Word 6 mit 16, 256 und 65.536 Farben bei 640×480, 1024×768
und 800×600, Klick auf den Knopf, Programm-Manager; R_MSG, R_CTL, R_DLG,
R_USER, R_US2 und R_GAP 0 ungeklärt.

## Absturz der Kurzübersicht von PowerPoint 4 (31.12.2026)

Gemeldet: PROJECTR (PREVIEW.EXE), Ausnahme 13. Die Kurzübersicht von PowerPoint 4
legt bei WM_ACTIVATEAPP(0) ein eigenes Fenster an, zeigt es und nimmt es bei
WM_ACTIVATEAPP(1) wieder weg. AT-DOS verschickte daraufhin jedes Mal neue
Meldungen, die beiden Programme aktivierten sich im Kreis, bis der Stapel voll
war. Windows 3.11 (mit einem Haken mitgelesen) meldet nur, wenn das zuletzt
gemeldete Programm wechselt, also nie aus der Behandlung heraus, und aktiviert
danach trotzdem das neue Fenster. Ebenso jetzt `activate` (`app_act`, `app_in`),
`app_call` und `act_apps` in `gui/user.c` und `gui/user2.c`; ein noch wartendes
Abmelden wird vor dem nächsten Aktivieren zugestellt. Dazu behalten in
`gui/pal.c` reservierte Paletteneinträge (PC_RESERVED) ihre Plätze je Palette,
auch im Hintergrund; vorher blieb das Bild bei 256 Farben schwarz.

Geprüft in QEMU mit der 6.9: Kurzübersicht aus PowerPoint mit 256 Farben,
Strg+Alt+Entf und zurück; R_MSG, R_USER, R_DLG, R_CTL, R_IPC, R_PAL und R_PAL8
0 ungeklärt. 5.8 und 6.8 haben den Fehler noch.

## Gelbgrüner Desktop bei PowerPoint 4 (31.12.2026)

Beim Öffnen von PowerPoint wurde der Hintergrund gelbgrün (gemeldet am 31.12.2026, bei
256 Farben): Die Vorgabefarbe des Desktops liegt im Farbwürfel auf den freien
Plätzen der Systempalette. PowerPoint belegt sie mit eigenen Farben, sobald es
seine Palette realisiert; der Desktop behielt aber die alte Farbnummer, bis ihn
etwas neu zeichnete (z. B. ein Fenster auf Vollbild und zurück). `user_palchg`
in `gui/user.c` merkt ihn jetzt zum Neuzeichnen vor, wenn die gezeichnete Farbe
nicht mehr stimmt (`desk_chg` in `gui/user2.c`); er nimmt dann den nächsten
passenden Platz. Ein Hintergrundbild behält seine Farbnummern.

Geprüft in QEMU mit der 6.9: PowerPoint mit 256 Farben als Fenster über dem
Desktop, vorher (auch Build 3480) gelbgrün, jetzt blau; R_MSG, R_USER, R_PAL und
R_PAL8 0 ungeklärt, `tests/durchsicht/gui/farbe.sh` ohne Abweichung. 5.8 und 6.8
haben den Fehler noch.

## Falsche Meldung nach der Kurzübersicht von PowerPoint 4 (31.12.2026)

Nach der Kurzübersicht meldete PowerPoint 4, es habe sie „nicht finden oder
starten“ können. Es prüft gleich nach `LoadModule`, ob es selbst noch aktiv ist.
Zeigt das gestartete Programm ein Fenster, meldet Windows 3.11 den Aufrufer noch
in `WinExec` ab (WM_NCACTIVATE, WM_ACTIVATE, WM_ACTIVATEAPP, WM_KILLFOCUS, mit
`tests/durchsicht/gui/winexec.c` gemessen); hier lagen die Meldungen bis zum
nächsten GetMessage in der Schlange. `WinExec` stellt sie jetzt vor der Rückkehr
zu (`act_flush`, `user_active_task` in `gui/user2.c`).

Geprüft in QEMU: PowerPoint mit 256 Farben samt „Beenden“ in der Kurzübersicht,
danach öffnet sich die Präsentation wie unter Windows; `winexec.c` wie das Soll;
R_MSG, R_USER, R_KRNL, R_DLG und R_IPC 0 ungeklärt. 5.8, 6.8 und 6.9 (Stand
3a2bf8f4) haben den Fehler noch.

### Kein Aufblitzen mehr (6.10, 31.12.2026)

Seit der Korrektur oben blitzte der Desktop beim Öffnen von PowerPoint noch kurz
gelbgrün auf, bis er neu gezeichnet war, und wechselte den Blauton. Windows 3.11
rastert ihn bei 256 Farben aus den festen Farben, dort ändert er sich nie
(gemessen mit `tests/durchsicht/gui/paldesk.c`). `pal_realize` lässt den Desktop
jetzt umziehen, bevor es den DAC lädt: seine Farbe kommt auf den letzten freien
Platz, der Desktop wird mit dieser Nummer gezeichnet und sofort gezeigt
(`desk_slot`, `desk_to` in `gui/user2.c`, `desk_move` in `gui/user.c`,
`flush_now` in `gui/gdi.c`). Belegt eine Palette alle Plätze, nimmt er die
nächste Farbe (ein Wechsel, kein Aufblitzen). Mit Desktopmuster oder
Hintergrundbild bleibt es beim Neuzeichnen danach.

Geprüft in QEMU mit 256 Farben: PowerPoint 4 beim Öffnen rund achtmal je Sekunde
abgelichtet, `paldesk.c` mit 100 und 256 Farben, `farbe.sh`; R_MSG, R_USER, R_PAL
und R_PAL8 0 ungeklärt. Auch in 5.x und 5.9; 5.8, 6.8 und 6.9 blitzen noch kurz auf.

Nachtrag am selben Tag: Nach dem Beenden von Excel 5 blieb der Desktop türkis,
nur das Feld um ein Symbol war blau. Excel belegt alle Plätze, der Desktop wich
auf das feste Türkis aus und behielt es, weil sich diese Farbe nie ändert.
`desk_chg(0)` meldet jetzt auch, wenn `rgb2c` inzwischen eine nähere Farbe hat,
und der Desktop wählt dann neu; `user_palchg` fragt auch nach dem Programmende.
Der Ausweichplatz ist gleich der, den `rgb2c` nach dem Laden wählt, so bleibt es
bei einem Wechsel. QEMU: Excel aus dem Programm-Manager gestartet und beendet.
