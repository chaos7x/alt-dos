<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Win32s für AT-DOS 6.x

Konzept, Ergebnis der Probe W0 (24.12.2026) und Stand von **W1**
bis **W4** (25.12.2026), dazu das Konzept für Windows-95-Programme
(26.12.2026, „Windows-95-Programme (Win32c)“) und dessen Stufen C1 bis C3. Auftrag: Nutzer, 24.12.2026 („Probe bauen, Ziel 6.8“) und
25.12.2026 (mit der 6.8 im Hintergrund anfangen, mit eigenen DLLs für die
Subsysteme; „auf main, dann W2“). Nur 6.8 und nur `main`, weder `6.7` noch `5.x`. Grundlage des
Konzepts: `main` 0d06a6f, die Artikel von Microsoft zu Win32s und die
Importtabellen von fünf echten Win32s-Programmen. Was geschätzt ist, steht
als geschätzt da.

## Ergebnis vorab

- **Es geht, und besser als befürchtet.** Der Kernel führt 32-Bit-Code in
  Ring 3 schon aus: in der DOS-Box (DOS/4G) und seit 6.6 auch in GUI.EXE
  (32-Bit-Segmente von WinG-Beispielen). Es fehlen flache Segmente über
  64 KB, eine seitenweise Speicherverwaltung und eine Ausnahmemeldung mit
  32-Bit-Adressen.
- **Der Kernel ist der kleine Teil.** Die Arbeit steckt in den 32-Bit-DLLs
  und in der Umsetzung zwischen 32 und 16 Bit.
- **Empfehlung: 6.8, nicht 6.7.** Die 6.7 ist inhaltlich voll. Win32s ist
  ein eigenes Teilsystem, das am empfindlichen Ausnahmepfad des Kernels
  ändert.
- **Die Probe (Stufe W0) läuft** (24.12.2026): ein kleines
  Win32-Programm mit Fenster, auch auf dem 386DX/40 mit 4 MB. Zeichnen
  kostet 2 bis 3 % mehr als unter Win16, Rechnen geht im Test sieben- bis
  achtmal so schnell. Zahlen im nächsten Abschnitt.
- **Für 7.0 bleibt ein Teil**, geschätzt ein Drittel des Codes, dazu die
  Testreihe. Als Vorarbeit für 7.0 allein lohnt es sich nicht, als
  Abschluss der 6.x schon.

## Ergebnis der Probe W0

Testprogramm ist `tests/win32/w32test.c`, aus derselben Quelle einmal als
Win32-Programm (`\DEMO\W32TEST.EXE`) und einmal als Win16-Programm
(`W32TST16.EXE`). Tasten: M misst, N greift auf Adresse 0 zu, G auf den
Speicher hinter dem eigenen Fenster, S/T starten ein zweites Programm,
F schickt der 16-Bit-Fassung eine Nachricht. `/M` misst und beendet sich.

**Kosten je Aufruf** in 86Box, Mikrosekunden, ohne GUITRACE:

| Aufruf | 386DX/40, 32 Bit | 16 Bit | P3B-F (PII 233), 32 Bit | 16 Bit |
|---|---|---|---|---|
| IsWindow | 18,7 | 10,2 | 0,77 | 0,43 |
| GetClientRect | 33,0 | 13,1 | 1,43 | 0,52 |
| SendMessage an sich selbst | 87,0 | 42,5 | 3,68 | 1,83 |
| TextOut | 1.058 | 1.036 | 66,1 | 64,9 |
| Rectangle | 613 | 595 | 60,1 | 59,4 |
| Rechenschleife mit 32-Bit-Zahlen | 233 | 1.748 | 8,0 | 64,0 |

Der Übergang kostet also etwa 9 bis 20 µs auf dem 386DX/40, je nach
Strukturen, und unter 1 µs auf dem P3B-F. Kleine Aufrufe dauern dadurch
knapp doppelt bis zweieinhalbmal so lang, beim Zeichnen geht das unter. Die
Rechenschleife ist ein günstiger Fall: Die 16-Bit-Fassung muss jede
32-Bit-Zahl in zwei Hälften bearbeiten (sie ist wie alle Win16-Programme
der Zeit mit 286-Befehlen übersetzt).

**Geprüft**

- 86Box, 386DX/40 mit 4 MB (AHA-154xC, GD5434) und P3B-F mit 8 MB
  (Trio3D/2X): Start, Fenster, Zeichnen, Messung. Zugriff auf Adresse 0
  gibt Ausnahme 14, Zugriff hinter das Fenster Ausnahme 13. Beide Male
  endet nur das Programm, die GUI läuft weiter.
- QEMU mit 4 MB: zwei Win32-Programme und ein Win16-Programm zugleich,
  Alt+Tab, Klick und Taste, MessageBox, Nachricht von Win32 an Win16 mit
  Antwort, Absturz eines Programms neben den anderen.
- QEMU, 4 und 16 MB: nach fünf weiteren Läufen ist nach der 32-Bit-
  Fassung genauso viel Speicher frei wie nach der 16-Bit-Fassung. (Beide
  verlieren 16 KB in fünf Starts der GUI, auf `main` ebenso.)
- QEMU: Win16-Testreihe (`RUNALL /X`, 13 Protokolle) Zeichen für Zeichen
  gleich mit `main` (eba4618). Ein DOS/4GW-Programm in der DOS-Box läuft
  wie dort.

**Größe**: Kernel 1.512 Byte Code (KTEXT5 1.369, erstes Segment 143;
dort bleiben 77 Byte frei), GUI.EXE 10 KB mehr, DGROUP der GUI 16 Byte
mehr. Dadurch war Diskette 3 voll, `COMMAND4` liegt im Zweig auf
Diskette 6. Quelltext: 986 Zeilen in `gui/w32.c` und `gui/w32thk.asm`.

**Bewusst einfach gelassen** (Arbeit für W1/W2): 37 Funktionen, Importe
nur nach Namen, keine Relokationen (nicht nötig, solange nur die EXE im
Fenster liegt), keine Ressourcen, DLLs, Threads oder Ausnahmebehandlung im
Programm (SEH). Umgesetzt sind nur die Nachrichten, die das Testprogramm
braucht. Die Absturzmeldung zeigt nur die unteren 16 Bit der Adresse. Der
Mauszeiger wird bei langen Rechnungen in 32-Bit-Code nicht nachgezogen.
Fremde Win32-Programme laufen damit noch nicht.

**Abweichungen vom Plan unten**: Die Funktionen stehen vorerst als
16-Bit-Code in GUI.EXE statt in eigenen 32-Bit-DLLs. Das spart je Aufruf
eine Schicht. Ob es für W2 so bleibt, hängt am Platz in GUI.EXE. Zwei neue
Kernelaufrufe, `SEG_W32WIN` und `SEG_W32MEM` (`docs/FUNKTIONEN.md`,
DosSegCtl). `ne_cmos` und `ne_sel40` sind geschützt.

## Stand W1: Lader, KERNEL32, Ausnahmen, TLS (25.12.2026)

Win32-Programme laden über einen echten PE-Lader und eine eigene
`KERNEL32.DLL`. Größen und Zahlen in diesem Abschnitt sind der Stand von
W1; USER32, GDI32 und die übrigen DLLs beschreibt der nächste.

### Die Teile

| Datei | Inhalt | Größe |
|---|---|---|
| `\DOS\SYSTEM\WIN32S.DLL` | Brücke in 16 Bit: Fenster des Programms anlegen, Übergänge 32 ↔ 16 Bit, Ausnahmen, Dienste für KERNEL32, USER32/GDI32 | 17 KB |
| `\DOS\SYSTEM\KERNEL32.DLL` | 32-Bit-DLL (PE): Lader, Halde, virtueller Speicher, Dateien, Zeit, Zeichensätze, Sprache, SEH, TLS | 50 KB |

Beide lädt erst das erste Win32-Programm, zusammen mit `WIN16.DLL`. Wer
keins startet, zahlt 0,7 KB in GUI.EXE, 32 Byte in ihrer DGROUP und 2 KB im
Kernel (KTEXT5 2.033 Byte, erstes Segment 51).

- **`WIN32S.DLL`** entsteht wie `WIN16.DLL` (`docs/GUI-WIN16.md`): ein
  Linklauf, `tools/w16split.py` nimmt die Segmente der Klassen `W32CODE` und
  `W32_DATA` heraus, `w32_need` (`gui/w16ldr.c`) füllt sie. Hineinrufen darf
  die GUI nur die Funktionen in `gui/win32s.txt`, sonst bricht der Bau
  ab. GUI.EXE, WIN16.DLL und WIN32S.DLL tragen dieselbe Kennung und gehören
  immer zusammen. Fehlt eine Datei, nennt die GUI sie.
- **`KERNEL32.DLL`** (`win32/`, `wcc386`, ohne Bibliothek) ist eine
  gewöhnliche PE-Datei mit 240 Exporten. `gui/w32.c` legt nur sie ins
  Fenster (fest auf 3F00000h); alles Weitere lädt sie selbst. Dienste, die
  16-Bit-Code brauchen, importiert sie aus der gedachten DLL `W32SYS`
  (`include/w32sys.h`). Die wlink-Zeilen macht `tools/w32exp.py` aus den
  Quellen: `K32 ... WINAPI Name(` genügt für einen neuen Export.
  `tools/petrim.py` nimmt die Nullen der BSS aus der Datei (71 -> 50 KB).
- **USER32 und GDI32** gibt es nicht als Datei. Ihre Funktionen stehen in
  Tabellen (seit W2 `gui/w32sig.h` und `F("Name", Funktion, Argumente)` in
  den `gui/w32*.c`), KERNEL32 baut je benutzter Funktion einen Stummel von
  20 Byte im Fenster.

### Fenster eines Programms (64 MB linear, nur vorgemerkt)

| Adresse | Inhalt |
|---|---|
| 0–FFFFh | leer, jeder Zugriff ist eine Ausnahme |
| ab 10000h | EXE an ihrer Wunschadresse (meist 400000h), DLLs, Halden, VirtualAlloc |
| 3E00000h–3EFFFFFh | Stapel, wächst beim ersten Zugriff, höchstens 1 MB |
| 3F00000h | KERNEL32.DLL |
| 3FE0000h | Stummel ihrer eigenen Importe |
| 3FF0000h | Umschlag: 16-Bit-Stapel, TEB, Übergabe (eigener 16-Bit-Selektor) |

### Was geht

- **PE-Lader**: Abschnitte, Relokationen, Importe nach Name und Nummer,
  weitergeleitete Exporte, DllMain in der richtigen Reihenfolge,
  LoadLibrary/FreeLibrary mit Zähler, GetProcAddress, Ressourcen, TLS-
  Verzeichnis. Fehlt etwas, nennt eine Meldung die erste fehlende Funktion,
  GUI.LOG alle.
- **Ausnahmen**: Kette bei FS:0, RaiseException, RtlUnwind,
  UnhandledExceptionFilter, Weitermachen mit geänderten Registern. Auch
  quer durch eine Fensterprozedur (32 -> 16 -> 32 Bit); der Rest des
  übersprungenen 16-Bit-Stapels fällt beim nächsten Übergang weg
  (`CLEANUP`). Voller Stapel meldet C00000FDh, 16 KB bleiben für den
  Handler. Ohne Handler endet nur das Programm, mit Meldung.
- **Speicher**: VirtualAlloc/Free/Protect/Query mit Schutz je Seite, eigene
  Halden, GlobalAlloc/LocalAlloc.
- **Dateien, Zeit, Sprache**: über INT 21h der Win16-Schicht, Namen 8.3,
  Dateien im Speicher (CreateFileMapping) werden ganz gelesen und beim
  Schließen zurückgeschrieben. Codepages 1252, 437 und 850.
- **Grenzen wie beim Original**: ein Thread (CreateThread meldet einen
  Fehler), `GetVersion` meldet Win32s 1.30 unter Windows 3.10.

### Geprüft

- **`\DEMO\W32KTEST.EXE`** (`tests/win32/w32ktest.c`, C-Laufzeit von Open
  Watcom, dazu `W32KDLL.DLL`): 248 Werte zu Lader, Speicher, Texten,
  Dateien, Synchronisierung und Ausnahmen. Sollwerte aus demselben Programm
  unter Wine 9.0 (`tests/win32/soll.txt`), Vergleich mit
  `tests/win32/vergleich.py W32KTEST.LOG`: **keine Abweichung**. Zwei Zeilen
  sind von Hand gesetzt: Wine gibt nach 28 Ausnahmen quer durch eine
  Fensterprozedur auf, AT-DOS schafft alle 2.000.
- **QEMU**, 16 MB: nach fünf weiteren Läufen ist gleich viel Speicher frei
  (4 KB Unterschied). Win16-Testreihe (`RUNALL /X`, 13 Protokolle) Zeichen
  für Zeichen gleich mit `main` ohne Win32s.
- **Fremde Programme** (Importe, `tools/w32cov.py`): KERNEL32 ist für
  FreeCell (21), MIDI JukeBox 2 (43), TechGraf 2.0 (121), WinImage 2.20
  (66) und die CRTDLL (93) vollständig. Alle bleiben an USER32/GDI32 und
  den fehlenden DLLs stehen und melden das.
- **86Box**, 386DX/40 mit 4 MB (AHA-154xC, GD5434) und P3B-F mit 8 MB
  (Trio3D/2X): W32KTEST auf beiden 248 von 248 Werten gleich. Zugriff auf
  Adresse 0 und hinter das Fenster beendet nur das Programm, mit Meldung.
  Mit 4 MB sind im laufenden Programm noch 1,5 MB frei.

**Kosten je Aufruf** (W32TEST, Taste M, Mikrosekunden) sind durch den neuen
Lader kaum gestiegen; in Klammern die Werte der Probe W0:

| Aufruf | 386DX/40 | P3B-F |
|---|---|---|
| IsWindow | 19,8 (18,7) | 0,82 (0,77) |
| GetClientRect | 33,6 (33,0) | 1,47 (1,43) |
| SendMessage an sich selbst | 89,7 (87,0) | 3,82 (3,68) |
| TextOut | 1.058 (1.058) | 66,1 (66,1) |
| Rectangle | 613 (613) | 60,2 (60,1) |
| Rechenschleife | 233 (233) | 8,0 (8,0) |

Gefunden wurden dabei zwei Fehler, die auch ohne Win32s zählen: FindNext
(INT 21h 4Fh der Win16-Schicht) übersprang nach dem Löschen einer
gefundenen Datei die nächste, `DEL`-Schleifen ließen so jede zweite stehen
(`find` in `gui/krnl.c`, behoben). Und die Adresse eines Seitenfehlers in
`struct fapi_xcpt_info` stimmte nicht, wenn der Stapel des Handlers selbst
erst eingelagert wurde (`ne_r3x`, behoben).

**Fallen**: `wcc386` ruft bei einer Ausnahme im `__except`-Zweig denselben
Handler noch einmal, und ESP bleibt nach dem Zweig bis zum Ende der Funktion
unten (beides ebenso unter Wine). Testcode legt `__try` deshalb in eigene
Funktionen. `wrc` hängt `.rsrc` an, ohne SizeOfHeaders zu erhöhen.

## Stand W2: USER32, GDI32 und die kleinen DLLs (25.12.2026)

**FreeCell von Microsoft ist spielbar**, Spiel 1 lief in QEMU mit der Maus
bis zum Sieg; Spielnummer, Statistik, Info und Hilfe gehen. **MIDI JukeBox 2
startet.** WinImage, SPlot und TechGraf melden, was ihnen fehlt, und brauchen
W3 oder W4.

### Die Teile

| Datei | Inhalt |
|---|---|
| `gui/w32sig.h`, `w32tab.c` | 319 Funktionen, die es in Win16 gleich gibt: je Zeile Name, Win16-Funktion und eine Buchstabenfolge für Ergebnis und Argumente. `w32_sig` setzt sie um |
| `gui/w32msg.c` | Nachrichten: Nummern (`EM_`, `BM_`, `CB_`, `LB_`, `WM_CTLCOLOR…`), Worte, Strukturen und Texte in beide Richtungen; Stummel für Fensterprozeduren, Zeitgeber, Aufzählungen |
| `gui/w32user.c` | USER32 mit Strukturen: Klassen, Fenster, Dialoge, Menüs, Zwischenablage, Bildlauf |
| `gui/w32gdi.c` | GDI32 mit Strukturen, Feldern und Bildbits |
| `gui/w32res.c` | Ressourcen des PE-Programms; Menüs, Dialoge, Texte und Tastentabellen wandelt sie ins Win16-Format, `gui/w16ldr.c` fragt sie |
| `gui/w32dlg.c` | COMDLG32 und der Rest von ADVAPI32 |
| `win32/k32user.c` | Rechtecke, `wsprintf`, `CharNext` in 32 Bit ohne Übergang |

Zusammen 9.800 Zeilen mit W1. Vorhanden sind 272 Funktionen von USER32, 161
von GDI32, 275 von KERNEL32, 16 von ADVAPI32, 8 von SHELL32, 7 von COMDLG32
und 5 von WINMM (`mciSendString`, damit MIDI JukeBox startet). `WIN32S.DLL`
hat 76 KB, `KERNEL32.DLL` 52 KB. Eine eigene CARDS.DLL gibt es nicht,
FreeCell bringt seine mit.

- **Neue Funktion**: gibt es sie in Win16 mit denselben Werten, genügt eine
  Zeile `X("Name", win16name, "…")` in `gui/w32sig.h` (Buchstaben stehen dort
  oben). Sonst eine Funktion mit `F("Name", …)` in der passenden Datei.
  `tools/w32cov.py -v PROGRAMM.EXE` nennt, was einem Programm fehlt.
- **Bildbits** werden kopiert (`w32_far`, `w32_fardone`): Selektoren auf das
  Fenster selbst verweigert der Kernel, weil dort Seiten fehlen können und er
  an einem Zeiger nicht scheitern darf.
- **32 Bit statt 16**: Ergebnis von `EndDialog` und `PostQuitMessage` merkt
  sich der Umschlag, Fenster und Dialoge haben volle 32-Bit-Werte in
  `SetWindowLong`, mit SendMessage gesendete eigene Nachrichten ein volles
  `wParam` (gepostete 16 Bit).
- **Platz**: das Codesegment von `WIN32S.DLL` hat noch 6,7 KB frei. W3
  braucht ein zweites.

**Noch nicht** (Stand W2, das meiste kam mit W3): Haken, DDE, CRTDLL, COMCTL32, der
Rest von WINMM (W3), OLE (W4). Fehlt einem Programm etwas, nennt eine
Meldung die Funktion, die Liste steht in GUI.LOG.

### Geprüft

- **`\DEMO\W32UTEST.EXE`** (`tests/win32/w32utest.c`): 338 Werte zu
  Fenstern, Nachrichten, Steuerelementen, Dialogen, Menüs, Ressourcen,
  Zeichnen, Zwischenablage und Registry. Sollwerte aus Wine 9.0
  (`tests/win32/vergleich.py W32UTEST.LOG soll-u.txt`): **keine Abweichung**
  in QEMU und in 86Box auf 386DX/40 mit 4 MB und P3B-F mit 8 MB. Wo Windows
  3.1 anders ist als Wine (Reihenfolge und Beiwerk ab Windows 95), prüft das
  Programm nur den gemeinsamen Teil.
- **FreeCell** auf denselben beiden Maschinen: Start, Austeilen, Statistik,
  Hilfe, Ende. **W32KTEST** in QEMU unverändert 248 von 248.
- **Win16-Testreihe** (`RUNALL /X`): 13 Protokolle Zeichen für Zeichen wie
  vorher. Drei Läufe von W32UTEST hintereinander: gleich viel Speicher
  verfügbar.
- Die Kosten je Aufruf aus W1 sind nicht neu gemessen.

Gefunden wurden dabei Fehler, die auch für Win16-Programme zählen (behoben):
`WM_DELETEITEM` kam nie, Programme gaben den Speicher ihrer selbst
gezeichneten Listen nicht frei; `WM_WINDOWPOSCHANGING` nannte die alte statt
der neuen Lage, und Änderungen des Programms daran galten nicht;
`InsertMenu` nach Kennung fand Einträge in Untermenüs nicht; Texte in
Dialogen zeigten Tabulatoren als Zeichen; `GetWindowPlacement` nannte bei
versteckten Fenstern 0.

## Stand W3: CRTDLL, COMCTL32, WINMM, Universal Thunk (25.12.2026)

**WinImage 2.20 und SPlot 3.1 laufen.** WinImage liest, schreibt und
formatiert Disketten, das Abbild ist bitgleich. SPlot lässt sich mit seinem
eigenen Setup einrichten, zeichnet, druckt, zeigt Hilfe und Kurzhinweise.
Der Umfang des Originals (Win32s 1.30) ist seit W4, WSOCK32 und RICHED32 (26.12.2026)
abgedeckt.

### Die Teile

| Datei | Inhalt |
|---|---|
| `win32/crt/` -> `CRTDLL.DLL` | C-Laufzeit, eigener Code: Texte, Dateien, `printf`/`scanf`, Zeit, Rechnen (`crtasm.asm`, x87), Ausnahmen |
| `win32/cctl/` -> `COMCTL32.DLL` | Statuszeile, Werkzeugleiste, Kurzhinweise, Auf/Ab-Feld, Fortschritt, Schieberegler, Bildlisten (`ImageList_*`) |
| `win32/k32ut.c`, `gui/w32ut.c` | Universal Thunk (`UTRegister`, `UTUnRegister`, `UTSelectorOffsetToLinear`, `UTLinearToSelectorOffset`) |
| `win32/k32lz.c` | LZ32 (SZDD), `SHGetPathFromIDList` (die Ordnerwahl steht seit C4 in `win32/gdi/gdibrows.c`) |
| `gui/w32mm.c` | WINMM (Klang, MIDI, Zeitgeber, `mmio`), Drucker (WINSPOOL), Netzlaufwerke (MPR) |
| `gui/w32dde.c` | DDEML |
| `gui/w32msg.c`, `w32thk.asm` | dazu Haken (`SetWindowsHookEx`) und Rückrufe der DDEML |

`WIN32S.DLL` hat jetzt zwei Codesegmente (103 KB), `KERNEL32.DLL` 58 KB,
`CRTDLL.DLL` 46 KB, `COMCTL32.DLL` 41 KB. CRTDLL und COMCTL32 lädt der Lader
nur, wenn ein Programm sie braucht; ein Programm darf eine eigene Fassung
mitbringen. Sie liegen in `\DOS\SYSTEM`, auf der Platte sofort, bei den
Setup-Disketten auf Diskette 6 (WSOCK32, VERSION, RICHED32 und COMCTL32 seit
26.12.2026 auf Diskette 3, RICHED32 seit 30.12.2026 auf Diskette 8, die 6 war voll).

- **Universal Thunk arbeitet mit Kopien.** Selektoren auf das Fenster eines
  Win32-Programms verweigert der Kernel. Speicher, den ein Programm mit
  `UTLinearToSelectorOffset` oder der Übersetzungsliste an seine 16-Bit-DLL
  gibt, wird deshalb hin- und zurückkopiert (`gui/w32ut.c`). Beide Seiten
  dürfen ihn nicht gleichzeitig benutzen.
- **INT 13h aus Win16-Code** (`dos_int13` in k16x.c): lesen, schreiben,
  formatieren, Laufwerksart, nur Diskettenlaufwerke, über die FAPI
  (`DosOpenDrive`). WinImage braucht es in seiner 16-Bit-DLL. Die Zahl der
  Sektoren je Spur kommt aus dem erkannten Diskettenformat.
- **Neue Funktion**: CRTDLL und COMCTL32 exportieren, was in ihren Quellen als
  Export steht (`tools/w32exp.py --crt`, `--cc`); nennt `tools/w32cov.py` ein
  Loch in USER32 & Co., gilt die Regel aus W2.

**Noch nicht**: Haken und eigene Vorlagen der
Standarddialoge; Ränder im Dialog „Seite einrichten“; DDE ohne DDEML zwischen
einem Win32- und einem Win16-Programm (`WM_DDE_…` mit gepacktem `lParam`);
`PropertySheet`, WSOCK32 sowie Liste, Baum, Karteireiter und Spaltenkopf
kamen am 26.12.2026 dazu (unten), ebenso `DIALOGEX`/`MENUEX`.

### Geprüft

| Prüfprogramm | Werte | Sollwerte | Ergebnis |
|---|---|---|---|
| `W32KTEST` | 248 | Wine 9.0 (`soll.txt`) | gleich |
| `W32UTEST` | 338 | Wine 9.0 (`soll-u.txt`) | gleich |
| `W32CTEST` (CRTDLL) | 648 | Wine 9.0 (`soll-c.txt`) | gleich bis auf `args*`: hängt von der Befehlszeile ab, CMD.EXE gibt `\"` anders weiter |
| `W32VTEST` (COMCTL32) | 102 | Wine 9.0 (`soll-v.txt`) | gleich |

Alle vier in QEMU und in 86Box auf 386DX/40 und P3B-F mit je 4 MB (P3B-F auch 8 MB).
**86Box braucht für W32CTEST `fpu_softfloat = 1`**: Ohne den Schalter rechnet
es mit 64 statt 80 Bit, 14 Werte weichen dann in den letzten Stellen ab.
Haken, WINMM, MPR und WINSPOOL sind über die Prüfsteine benutzt, haben aber
noch keine eigenen Sollwerte.

- **WinImage** auf beiden Maschinen: Diskette lesen, Abbild speichern, leere
  Diskette formatieren und beschreiben; danach bitgleich. Auf dem 386DX
  steht Laufwerk A im CMOS auf 1,44 MB: Bei falschem Eintrag (1,2 MB) hält
  der Kernel eine 1,44-MB-Diskette für eine mit 15 Sektoren und das Abbild
  wird falsch.
- **SPlot** auf beiden Maschinen: ASCII.PLT, Menüs, Ende (386DX 3,3 s für das
  Zeichnen). Drucken, Hilfe, Setup und Kurzhinweise in QEMU; der Druck wurde
  nur als PCL-Datei erzeugt, nicht als Bild angesehen.
- **Win16-Testreihe** (`RUNALL /X`, QEMU): 13 Protokolle ohne neue
  Abweichung. Verfügbarer Speicher in 86Box nach den
  ersten drei und nach dem vierten Prüfprogramm: gleich bis auf 4 KB.

Dabei gefundene Fehler der Win16-Schicht (Zeitgeber, `BeginPaint`, Klänge
über 64 KB) stehen in `docs/GUI-WIN16.md` „Zeitgeber, Malbereich und lange
Klänge“.

## Stand W4: OLE (25.12.2026)

**TechGraf 2.0 läuft** (MFC 4, Container und Server): Diagramme öffnen,
bearbeiten, speichern. Ein TechGraf-Diagramm lässt sich in Word 6 (16 Bit)
einfügen, neu oder aus einer Datei, an Ort und Stelle bearbeiten, mit dem
Dokument speichern und wieder laden. Umgekehrt geht eine Excel-5-Tabelle in
TechGraf. Ein 32-Bit-Server im 32-Bit-Programm geht ebenso: TechType
beschriftet TechGraf-Diagramme, beide als eigene Programme.

### Die Teile

OLE gibt es nur einmal: das eingebaute OLE 2 der Win16-Schicht. Die
32-Bit-DLLs setzen nur um. Deshalb können 16- und 32-Bit-Programme
ineinander einbetten.

| Datei | Inhalt |
|---|---|
| `win32/ole/olemarsh.c` | Umsetzer: Tabelle aller Schnittstellen und Methoden, je Argument ein Buchstabe |
| `win32/ole/olemain.c` | Exporte von `OLE32.DLL`, Klassen aus 32-Bit-DLLs (`InprocServer32`) |
| `win32/ole/olemem.c` | was ohne die 16-Bit-Seite geht: `IMalloc`, Kennungen, Ströme auf globalem Speicher |
| `win32/ole/oleaut.c` | `OLEAUT32.DLL`: `BSTR` und `VARIANT`, was MFC davon braucht |
| `win32/ole/oledlg.c` | `OLEDLG.DLL`: Objekt einfügen, Inhalte einfügen, Verknüpfungen u. a., deutsch und mit `LANG=EN` englisch |
| `gui/w32ole.c`, `include/w32ole.h` | Gegenseite in `WIN32S.DLL`, Liste der weitergereichten Funktionen |

`OLE32.DLL` 27 KB, `OLEAUT32.DLL` 4 KB, `OLEDLG.DLL` 21 KB, Ablage und
Laden wie bei CRTDLL.

- **Objekte bleiben dieselben**: Geht ein Objekt eines 32-Bit-Programms auf
  die andere Seite und kommt zurück, bekommt das Programm seinen eigenen
  Zeiger wieder.
- **Neue Funktion**: Zeile in `W32OLE_LIST` (`include/w32ole.h`) und
  `P<n>(Name)` in `olemain.c`. **Neue Schnittstelle**: Tabelle in
  `olemarsh.c`. Die Exportliste baut `tools/w32exp.py --ol`.
- **Fehlersuche**: `SET GUITRACE=1` vor dem Start; F11 schaltet die ganze Spur
  um. Sie nennt seit W4 auch die Aufrufe der Win32-Programme mit Adresse
  und Argumenten und die Fehlschläge an der OLE-Grenze.

**Noch nicht**: Objekt als Symbol anzeigen (`OleGetIconOf…`, Symbol ändern),
OLE-1-Objekte umwandeln, Schnittstellen, die das
Programm selbst erfunden hat, Automation (`IDispatch`) über die Grenze.
Zieldrucker und Palette kommen beim Zeichnen als 0 an. Eine Datei ohne
OLE-Server wird seit 26.12.2026 ein Paket des Objekt-Managers
(`docs/GUI-WIN16.md` „Objekt-Manager“); aus einem Win32-Programm heraus
noch nicht geprüft.

**In TechGraf zu sehen**: Die Messpunkte sind Zeichen der Schrift Wingdings.
Ohne sie (sie gehört Microsoft und liegt nicht bei) steht dort ein „l“.
Gedrehter Text wird waagerecht gezeichnet, das fehlt der Oberfläche ganz.

### Geprüft

| Prüfprogramm | Werte | Sollwerte | Ergebnis |
|---|---|---|---|
| `W32OTEST` (OLE32) | 132 | Wine 9.0 (`soll-o.txt`) | gleich |
| `W32UTEST` | 339 | Wine 9.0 (`soll-u.txt`) | gleich |

`W32OTEST` prüft Kennungen, Verbunddateien, Ströme, Moniker, die Tabelle
laufender Objekte, eine eigene Klasse, ein eigenes Datenobjekt und die
Zwischenablage (Text und Metadatei). Beide in QEMU und in 86Box auf 386DX/40
mit 4 MB und P3B-F mit 64 MB. Dort auch TechGraf mit einem TechType-Objekt.
Word 6 und Excel 5 zusammen mit TechGraf nur in QEMU (16 MB). W32KTEST,
W32CTEST und W32VTEST in QEMU gleich, Win16-Testreihe ohne ungeklärte
Abweichung.

Dabei gefundene Fehler der Win16-Schicht stehen in `docs/GUI-WIN16.md`
„Einbetten und überdeckte Kinder“.

## Stand WSOCK32: Netz für 32-Bit-Programme (26.12.2026)

**NCSA Mosaic 2.1 läuft**: Es lädt Seiten mit Bildern über HTTP, folgt Links,
sucht im Text, zeigt die Seitenansicht und seine 13 Einstellungsseiten. Mit
4 MB auf dem 386DX/40 ebenso.

### Die Teile

| Datei | Inhalt |
|---|---|
| `win32/sock/wsock32.c` | `WSOCK32.DLL` (14 KB): Windows Sockets 1.1 mit den festen Ordinalzahlen, `hostent`/`servent`, Bytefolge und `fd_set` in 32 Bit |
| `gui/w32sock.c`, `include/w32sock.h` | Übergang in `WIN32S.DLL`: ein Aufruf `OtSock` mit einem Auftragsblock, dahinter das WINSOCK von Win16 (`gui/wsock.c`) |
| `win32/ver/version.c` | `VERSION.DLL` (5 KB): Versionsdaten aus PE- und NE-Dateien |
| `win32/cctl/ccprop.c`, `cc.rc` | `PropertySheet` in `COMCTL32.DLL`: Dialog mit Registerkarten, modal und nicht modal |

- **Ein Socket für beide Welten**: 32-Bit-Programme benutzen dieselben Sockets,
  dieselben Fehler und dieselben Meldungen (`WSAAsyncSelect`) wie
  Win16-Programme. Fehler stehen wie bei NT in `GetLastError`.
- **MFC und PropertySheet**: MFC liest die Schrift seiner Seiten aus der
  Vorlage 1006 (Assistent 1020) von `COMCTL32.DLL`. Fehlt sie, kommt eine
  zufällige Schrift heraus. Den Rückruf `PSPCB_CREATE` erwartet es direkt vor
  dem Anlegen der Seite.
- **Dazu**: `FindText`/`ReplaceText` in COMDLG32 (ein Fenster zugleich),
  `EnumMetaFile`/`PlayMetaFileRecord`. Die Dateifunktionen mit Unicode-Namen
  (`CreateFileW` …) sind nur zum Binden da und melden
  `ERROR_CALL_NOT_IMPLEMENTED`, wie bei Win32s. MSVCRT20.DLL verlangt sie.

**Grenzen**: höchstens 32 Sockets; ein UDP-Paket bis 4096 Byte;
Adresse zu Namen (`gethostbyaddr`) nur aus HOSTS, nicht über das DNS;
`TransmitFile`, `AcceptEx` und `SO_RCVTIMEO` fehlen.
`VariantChangeType` wandelt nichts um.

### Geprüft

| Prüfprogramm | Werte | Sollwerte | Ergebnis |
|---|---|---|---|
| `W32NTEST` (WSOCK32) | 105 | Wine 9.0 (`soll-n.txt`) | gleich |
| `W32VTEST` (dazu PropertySheet, VERSION) | 150 | Wine 9.0 (`soll-v.txt`) | gleich |
| `W32UTEST` (dazu Metadateien Satz für Satz) | 348 | Wine 9.0 (`soll-u.txt`) | gleich |

`W32NTEST.EXE [Adresse]` braucht eine Gegenstelle: `python3
tests/win32/gegen.py` auf dem Wirtsrechner (Vorgabe 10.0.2.2, das
Benutzernetz von QEMU und 86Box). Es prüft TCP, UDP, `select`, 40 KB senden,
100 KB empfangen, Fehler und asynchrone Meldungen. Annehmen von
Verbindungen (`accept`) kam mit den Lücken unten dazu, die Seitenansicht ist
nur angesehen.

`W32NTEST` und das Laden der Seite mit Mosaic in QEMU (RTL8139, 16 MB) und in
86Box (386DX/40 mit 4 MB und NE2000, P3B-F mit 64 MB und RTL8139). Suchen,
Einstellungen und Seitenansicht nur in QEMU, ebenso W32KTEST, W32UTEST,
W32CTEST, W32VTEST, W32OTEST und die Win16-Testreihe, alle ohne neue
Abweichung.

## Stand RICHED32: formatierter Text (26.12.2026)

`RICHED32.DLL` stellt die Fensterklasse `RICHEDIT` bereit, das Textfeld mit
Schriften, Farben, Absätzen und RTF (Rich Edit 1.0). Eigener Code nach der
veröffentlichten Beschreibung, 37 KB. **Ein fremdes Programm, das es unter
Win32s braucht, war nicht zu finden**; geprüft ist es daher nur mit dem
eigenen Prüfprogramm.

| Datei | Inhalt |
|---|---|
| `win32/rich/richtext.c` | Text am Stück, Formate als Läufe daneben, Rückgängig (ein Schritt, wie 1.0) |
| `win32/rich/richline.c` | Umbruch (nur ab dem geänderten Absatz), Zeichnen, Lage und Zeichen, `EM_FORMATRANGE` |
| `win32/rich/richrtf.c` | RTF und Text lesen und schreiben, Zwischenablage (Text und „Rich Text Format“) |
| `win32/rich/richmain.c` | Nachrichten, Tasten, Maus, Schieber, Meldungen |

- **Kann**: Schrift, Größe, Farbe, fett, kursiv, unterstrichen,
  durchgestrichen, hoch und tief, geschützter Text; Einzüge, Ausrichtung,
  Tabulatoren, Aufzählungspunkte; Suchen, Laden und Speichern über
  `EM_STREAMIN`/`EM_STREAMOUT`, alle Meldungen (`EN_SELCHANGE`,
  `EN_PROTECTED`, `EN_MSGFILTER`, `EN_REQUESTRESIZE` …).
- **Absatzenden** bleiben, wie sie kamen (CR LF, CR, LF, CR CR LF), und
  zählen mit ihrer Länge, wie in 1.0.
- **Grenzen**: keine Objekte und Bilder im Text (`IRichEditOle` meldet immer 0
  Objekte, Bilder im RTF fallen weg); Tabellen werden zu Text mit
  Tabulatoren; ein eigener Umbruch (`EM_SETWORDBREAKPROC`), das Zielgerät von
  `EM_SETTARGETDEVICE` und Ziehen mit der Maus fehlen.

### Geprüft

`\DEMO\W32RTEST.EXE` (`tests/win32/w32rtest.c`): 185 Werte wie Wine 9.0
(`soll-r.txt`), in QEMU und in 86Box (386DX/40 mit 4 MB, P3B-F). Wo Wine von
der Beschreibung abweicht oder nichts tut (geschützter Text, `EN_MAXTEXT`,
Wortgrenzen, Pfeil nach rechts am Zeilenende), steht `#` vor der Zeile, sie
zählt nicht. Mit `/S` bleibt das Fenster stehen: Tippen, Markieren, Kopieren,
Einfügen und Rollen auf allen drei Maschinen angesehen. Seiten umbrechen nur
am Bildschirm geprüft, nicht auf Papier.

Nebenfund: Strg+C kam in der Oberfläche nicht an, solange kein eigenes
Programm (Programm-Manager) lief – `docs/GUI-NATIV.md`.

## Stand COMCTL32: Listen und Bäume (26.12.2026)

`COMCTL32.DLL` hat jetzt auch die vier Steuerelemente, die ein Programm für
Windows 95 fast immer benutzt. Eigener Code nach der veröffentlichten
Beschreibung, die DLL wächst von 41 auf 99 KB. **Liste und Baum
sind noch mit keinem fremden Programm geprüft**, nur mit dem eigenen
Prüfprogramm; die Karten auch mit NCSA Mosaic.

| Datei | Klasse | Inhalt |
|---|---|---|
| `win32/cctl/cclist.c` | `SysListView32` | Tabelle, Symbole, kleine Symbole, Liste; Sortieren, Umbenennen, Rahmen aufziehen, Kästchen, virtuelle Liste (`LVS_OWNERDATA`), eigene Farben (`NM_CUSTOMDRAW`) |
| `win32/cctl/cctree.c` | `SysTreeView32` | Baum mit Linien, Knöpfen, Symbolen, Umbenennen, Sortieren, Ziehbild |
| `win32/cctl/cctab.c` | `SysTabControl32` | Karten in einer oder mehreren Reihen, auch als Knöpfe |
| `win32/cctl/cchead.c` | `SysHeader32` | Spaltenkopf, Breite mit der Maus |
| `win32/cctl/ccview.c` | – | Gemeinsames: Bildlaufleisten, Sortieren, Eingabefeld, Suche nach getippten Buchstaben |

- **Bildlauf**: Die Leisten der Oberfläche rechnen mit 16 Bit. `ccview.c`
  teilt große Bereiche passend, eine Liste mit 100.000 Zeilen rollt damit.
- **`PropertySheet`** benutzt jetzt `SysTabControl32` statt selbst gemalter
  Reiter, `PSM_GETTABCONTROL` liefert das Fenster.
- **`SetWindowLong`** meldet einem Win32-Fenster Änderungen am Stil
  (`WM_STYLECHANGING`, `WM_STYLECHANGED`). Win16 kennt das nicht; ohne die
  Meldung blieb die Liste beim Wechsel der Ansicht stehen.
- **Grenzen**: Karten nur oben (kein `TCS_BOTTOM`, `TCS_VERTICAL`), Spalten
  nicht mit der Maus umsortieren, nur ANSI-Nachrichten, kein Kurzhinweis für
  abgeschnittenen Text.

### Geprüft

`\DEMO\W32LTEST.EXE` (`tests/win32/w32ltest.c`): 208 Werte wie Wine 9.0
(`soll-l.txt`), in QEMU und in 86Box (386DX/40 mit 4 MB, P3B-F). Zeilen mit
`#` hängen von der Schrift ab oder sind Eigenheiten von Wine. W32UTEST hat 352 Werte (vier neue
für die Stil-Meldungen), W32VTEST bleibt bei 150. Mit `/S` stehen alle vier in einem Fenster:
Aufklappen, Sortieren, Spalten ziehen, alle vier Ansichten, Rollen und
Umbenennen in QEMU mit Maus und Tastatur bedient. `/T 1000` füllt eine
Tabelle mit 1000 Zeilen zu drei Spalten: 2,0 s auf dem 386DX/40, 0,1 s auf
dem P3B-F.

NCSA Mosaic zeigt seine 13 Einstellungsseiten über die neuen Karten (QEMU, Blättern mit
der Tastatur). W32KTEST und W32RTEST in 86Box auf beiden Maschinen gleich.

Nur in 86Box fiel auf: Eine virtuelle Liste meldete beim Schließen jede Zeile
als gelöscht. Bei 100.000 Zeilen stand der 386 minutenlang, in QEMU merkte man
nichts. Sie meldet jetzt nichts, wie es sich gehört.

## Stand Lücken: Vorlagen, Assistenten, eigener Rechner (26.12.2026)

Auftrag des Nutzers (26.12.2026): die kleinen Lücken schließen, danach das
Konzept für Windows-95-Programme (unten „Windows-95-Programme (Win32c)“).

- **`DIALOGEX` und `MENUEX`** (`gui/w32res.c`): Die erweiterten Vorlagen von
  Windows 95 werden beim Laden zur einfachen Fassung, aus der Datei und aus
  dem Speicher (`DialogBoxIndirect`, `LoadMenuIndirect`), auch als Seite eines
  `PropertySheet`. Es entfällt, was die Oberfläche nicht kennt: Hilfenummern,
  erweiterte Stile, Fettgrad der Schrift, Kennung eines Untermenüs,
  Vorgabepunkt (`MFS_DEFAULT`), Punkt statt Haken. „MS Shell Dlg“ wird zu
  Helv.
- **Assistenten** (`PSH_WIZARD`, `win32/cctl/ccprop.c`): Zurück, Weiter,
  Fertigstellen, Abbrechen, Hilfe; Seiten dürfen ablehnen, überspringen oder
  zu einer anderen springen. `PSM_SETWIZBUTTONS`, `PSM_SETFINISHTEXT`.
  `PSH_WIZARD97` sieht aus wie ein einfacher Assistent, ohne Kopfzeile und
  Randbild.
- **Eigener Rechner**: 127.0.0.1, die eigene Adresse, `localhost` und die
  Datei HOSTS gehen jetzt, auch für Win16-Programme und die Netzbefehle
  (`docs/NETZWERK.md` „Schleife“).

### Geprüft

| Prüfprogramm | Werte | davon neu |
|---|---|---|
| `W32UTEST` | 391 | 39: `MENUEX` und `DIALOGEX`, aus der Datei und aus dem Speicher |
| `W32VTEST` | 193 | 43: Assistent mit vier Seiten, eine davon `DIALOGEX` |
| `W32NTEST` | 159 | 54: `localhost`, `accept`, TCP und UDP an 127.0.0.1 und die eigene Adresse |

Alle wie Wine 9.0, in QEMU und in 86Box (386DX/40 mit 4 MB und NE2000, P3B-F
mit RTL8139). Den Assistenten zeigt `W32VTEST /S` zum Bedienen von Hand; mit
der Tastatur in QEMU durchgeblättert. Ein fremdes Programm mit Assistent oder
`DIALOGEX` ist noch nicht geprüft.

## Stand C1 und C2: kleine Funktionen, lange Dateinamen (26.12.2026)

Auftrag des Nutzers (26.12.2026): „C1 und C2: Funktionen, lange Namen“, die
ersten beiden Stufen aus „Windows-95-Programme (Win32c)“ unten. Threads (C3)
gehören nicht dazu. WinZip 6.3 packt und entpackt mit langen Namen, HTML
Notepad speichert so. Von den 66 Programmen der Stichprobe finden 46 alle
Funktionen (vorher 19).

### Die Teile

| Teil | Quelle | Inhalt |
|---|---|---|
| Lange Namen | `gui/w32file.c`, `win32/k32file.c` | Suchen, aktuelles Verzeichnis, kurzer und langer Pfad, Laufwerksangaben und Dateizeiten direkt über die FAPI; Öffnen, Löschen und Umbenennen bleiben bei INT 21h, das lange Pfade annimmt |
| Kleine Funktionen | `win32/k32w95.c`, `win32/k32misc.c`, `win32/k32lz.c`, `gui/w32w95.c` | `MoveFileEx`, `FindWindowEx`, `WaitForInputIdle`, Menüs, Regionen, Ordnerwahl, `SHFileOperation` und andere; Konsole und asynchrone Dateien melden einen Fehler |
| `W32GDI.DLL` | `win32/gdi/` | Selten Gebrauchtes, geladen erst beim ersten Aufruf (`win32/k32lazy.c`): Pfade und Umrechnungen von GDI32, EMF in einfacher Form, Bilderliste des Systems und Ordnerbaum der Shell (`gdishell.c`) |
| OLEAUT32 | `win32/ole/oavar.c`, `oaarr.c` | `VARIANT` umwandeln, Datum, Währung, Felder (`SAFEARRAY`) |
| Dateidialog | `gui/commdlg.c`, `gui/w32dlg.c` | Mehrfachauswahl, Haken und eigene Felder wie im Explorer-Dialog (`OFN_EXPLORER`, `CDN_*`, `CDM_*`) |

Nachgeahmt ist das Verhalten, nicht das Aussehen: Der Dateidialog bleibt
unserer, die eigenen Felder eines Programms stehen darunter.

### Gemeldete Windows-Version

Ohne Eintrag meldet `GetVersion` weiter Win32s 1.30. Im Programm-Manager
schaltet „Meldet Windows 95“ (Datei, Eigenschaften) ein Programm auf
Windows 95 (4.0) um. Gespeichert ist das nach Dateinamen in der Registry,
`HKEY_LOCAL_MACHINE\SOFTWARE\AT-DOS\Windows-Version`, etwa `WINZIP32.EXE` =
DWORD 400h. WinZip brauchte den Eintrag damals, sein Setup (`SETUP.EXE`) auch.
Seit C3 gilt ohne Eintrag der Kopf der EXE (unten „Stand C3“).

### Was echte Programme verlangt haben

- **WinZip, Ordnerbaum**: `TVM_GETITEM` liefert `lParam` immer, auch ohne
  `TVIF_PARAM`; `BindToObject` mit leerem Namen muss scheitern, sonst steht
  der Arbeitsplatz doppelt da.
- **WinZip, Hinzufügen**: liest seine Felder erst bei der registrierten
  Nachricht `commdlg_FileNameOK`, die nach `CDN_FILEOK` kommt.
- **HTML Notepad**: hält `nFilterIndex` 0 nach dem Dialog für einen Abbruch.
  Der Dialog setzt jetzt 1, wenn das Programm 0 übergibt.
- **WinZip mit 4 MB**: brach das Entpacken bei der zweiten Datei ab, weil der
  Kernel bei knappem Speicher keine langen Namen mehr fand
  (`docs/DATEISYSTEME.md` „Lange Namen bei knappem Speicher“).
- **Ohne Haken und Vorlage** liefert der Dialog 32-Bit-Programmen immer lange
  Namen, wie der von Windows 95.
- Zur Fehlersuche: `win32/k32ldr.c` mit `-dK32TRACE` übersetzt schreibt die
  Aufrufe von `KERNEL32.DLL` nach GUI.LOG.

Auf FAT-Laufwerken ohne lange Namen legt AT-DOS diese in `EA DATA. SF` ab
(`LONGNAMES=AUTO`), `mdir` zeigt dort nur 8.3.

### Geprüft

| Prüfprogramm | Werte | Inhalt |
|---|---|---|
| `W32KTEST` | 291 | dazu lange Namen, `MoveFile`, Suchen |
| `W32ATEST` (neu) | 388 | OLEAUT32: Umwandlungen, Datum, Währung, Felder |
| `W32GTEST` (neu) | 95 | `W32GDI.DLL`: Pfade, EMF, Regionen |

Sollwerte aus Wine 9.0 (`soll-a.txt`, `soll-g.txt`). Diese drei und U, C, V,
L und O in QEMU und in 86Box (386DX/40 mit 4 MB, P3B-F) ohne Abweichung, R
und N in QEMU; C in 86Box ohne Argumente aufgerufen, daher ohne die Werte
`args`. Win16-Testreihe in QEMU: 0 ungeklärt.

WinZip 6.3 in QEMU: einrichten, Archiv öffnen, Dateien hinzufügen (auch
mehrere, mit den eigenen Feldern des Dialogs), in einen neuen Ordner samt
Unterordner entpacken. Auf dem 386DX/40 mit 4 MB in 86Box Archiv geöffnet und
mit Unterordner entpackt. HTML Notepad 2.95 in QEMU: Seite unter langem
Namen gespeichert, `DIR` zeigt ihn.

Nicht geprüft: `SHFileOperation`, Installationsprogramme außer dem von
WinZip. Für den Ordnerbaum und die Mehrfachauswahl gibt es keine
Prüfreihe, nur WinZip und ein eigenes kleines Programm. Dass 46 Programme
alle Funktionen finden, heißt nicht, dass sie alle laufen.

## Stand C3: Threads (26.12.2026)

Programme für Windows 95 dürfen mehrere Threads haben. Auftrag des Nutzers:
„Ja, Threads (C3) bauen“.

### Was dazugekommen ist

| Teil | Datei | Inhalt |
|---|---|---|
| Takt | `kernel/neload.c`, `kernel/segpg.c`, `kernel/boxcode.c` | `SEG_W32TICK`: Der Takt lenkt rechnenden 32-Bit-Code höchstens 25-mal je Sekunde auf ein Stück in `KERNEL32.DLL` um; `W32M_SEG`: 16-Bit-Selektor auf den Umschlag eines Threads |
| Umschaltung | `gui/w32thr.c`, `gui/main.c` | Ein Thread ist ein weiterer Platz in `wt[]` (32 statt 20, höchstens 16 je Programm) mit eigener Nachrichtenschlange; benannte Objekte über alle Programme |
| Threads und Warten | `win32/k32thr.c` | `CreateThread` bis `TerminateThread`, Vorrang, Anhalten, TLS, Ereignisse, Mutexe mit Besitzer, Semaphoren, kritische Abschnitte, `WaitFor…`, auch mit Nachrichten |
| C-Laufzeit | `win32/crt/` | `_beginthread`, `_beginthreadex`; `errno`, `rand` und `strtok` je Thread |

Jeder Thread hat einen eigenen Umschlag. `KERNEL32.DLL` und die Stummel
finden ihn über FS (`fs:[100h]`), nicht mehr an fester Adresse.

### Wann ein Thread unterbrochen wird

Nur in 32-Bit-Code des Programms, nie in unseren DLLs (`tools/petrim.py`
kennzeichnet sie im Kopf), nie bei offenem Rückruf und nie bei Programmen mit
einem Thread. Ein unterbrochener Thread rechnet erst weiter, wenn sonst
niemand etwas zu tun hat, spätestens nach 100 ms (`wt_bg` in `gui/main.c`).
Darum bleiben auch andere Programme bedienbar.

`SET W32TICK=0` schaltet das Unterbrechen ab, zur Fehlersuche. Threads
wechseln dann nur beim Warten, und ein Thread, der ohne Pause rechnet, hält
alles an.

### Gemeldete Windows-Version nach dem Kopf der EXE

Trägt die EXE „Subsystem 4.0“, meldet `GetVersion` Windows 95, sonst Win32s
1.30. Ein Eintrag in der Registry geht vor: 400h heißt Windows 95, 0 heißt
Win32s. „Meldet Windows 95“ im Programm-Manager zeigt, was gerade gilt.
Seit 30.12.2026 (6.9) ist der Haken grau, wenn das Programm nach seinem
Kopf sicher kein Win32-Programm ist (FAPI, Win16); findet er die Datei
nicht, bleibt er wählbar. QEMU.

### Kosten

| Gemessen in 86Box | 386DX/40, 4 MB | P3B-F |
|---|---|---|
| ein Wechsel mit `Sleep(0)` | 245 µs | 11 µs |
| Ereignis hin und zurück (zwei Wechsel) | 740 µs | 33 µs |
| Thread anlegen und beenden | 10,8 ms | 0,55 ms |

Ein Wechsel ist teurer als im Konzept geschätzt („einige zehn
Mikrosekunden“), weil er durch die Hauptschleife der Oberfläche geht. Bei 25
Unterbrechungen je Sekunde sind das auf dem 386DX/40 rund 0,6 % Rechenzeit.
Ein wartender Thread kostet nichts Messbares. Je Thread sind rund 12 KB belegt
(10 Threads: 124 KB), vorgemerkt sind 256 KB Stapel (bis 1 MB auf Verlangen)
und zweimal 64 KB.

**Tempo der Aufrufe.** Der Vergleich mit W1 zeigte, dass die Stufe W2 einfache
Aufrufe verdoppelt hatte, weil sie seitdem über eine allgemeine Umsetzung
laufen. Aufrufe mit nur einfachen Werten gehen jetzt wieder direkt
(`w32_fast` in `gui/w32tab.c`). `W32TEST /M`, in µs:

| | 386DX/40: W1 | vor C3 | jetzt | P3B-F: W1 | vor C3 | jetzt |
|---|---|---|---|---|---|---|
| `IsWindow` | 19,8 | 40,6 | 19,1 | 0,82 | 1,83 | 0,86 |
| `GetClientRect` | 33,6 | 80,0 | 79,4 | 1,47 | 3,63 | 3,6 |
| `SendMessage` an sich | 89,7 | nicht gemessen | 165 | 3,82 | 7,54 | 7,6 |
| `Rectangle` | 613 | 651 | 649 | 60,2 | 61,7 | 59,6 |
| `TextOut` | 1.058 | 1.111 | 1.111 | 66,1 | 68,1 | 68,1 |
| Rechnen (Schleife) | 233 | 233 | 233 | 8,0 | 8,03 | 8,03 |

Die Threads selbst kosten also je Aufruf nichts. Das Ziel „höchstens 5 %
schlechter als die ersten Zahlen“ ist für `GetClientRect` und `SendMessage`
**nicht** erreicht, das ist die Folge von W2 (seit C4 behoben bzw. verkürzt, siehe
„Stand C4“). `Rectangle` liegt auf dem 386 mit 6 % knapp darüber.

### Was Prüfung und Programme gezeigt haben

- Endete der letzte Thread, während der Hauptthread als „rechnet nur“
  vorgemerkt war, bekam dieser nie wieder Rechenzeit. Das zeigte nur 86Box auf
  dem P3B-F, in QEMU trat es zunächst nicht auf.
- Zwei rechnende Threads ließen die Notizen daneben zuerst verhungern, daher
  der Nachrang.
- Ein Programm, das schnell viele Threads anlegt und beendet, stößt an die 16
  Plätze. `CreateThread` wartet deshalb bis zu 0,4 s auf einen freien.

### Geprüft

`W32TTEST` (neu, 112 Werte, seit 27.12.2026 121, `soll-t.txt` aus Wine 9.0): gleich mit Wine bis
auf einen Wert, der von Hand gesetzt ist (`PostThreadMessage` an einen
beendeten Thread meldet 1444 wie Windows, Wine meldet 87). QEMU und 86Box
(386DX/40 mit 4 MB, P3B-F), dort mehrfach hintereinander. T, K, U, G, A, V, L,
O und C in QEMU und auf beiden Maschinen, R und N in QEMU, alle ohne neue
Abweichung. Win16-Testreihe in QEMU ohne die 256-Farben-Reihe: 0 ungeklärt.

Fremde Programme in QEMU: PolyView startet nach dem Kopf der EXE als Windows
95 und zeigt ein JPEG; CD Player, WinBiff, Icon-Board, KazStamp und TopSide32
starten. FreeCell und WinZip 6.3 starten weiter mit 4 MB. WIN911 bricht
weiter mit einer eigenen Meldung zur Registry ab.

### Grenzen

- Rechnet ein Programm in einer Fensterprozedur, warten seine übrigen Threads.
  Wer dort in einer leeren Schleife auf einen Thread wartet, bleibt hängen.
- Höchstens 16 Threads je Programm, 32 Plätze für alles zusammen.
- `SuspendThread` hält an der nächsten Abgabestelle an, nicht sofort.
- Die fünf fremden Programme außer PolyView sind nur gestartet, nicht bedient.

## Stand C4: Shell, Kurven, Bilder und Tempo (26.12.2026)

Auftrag des Nutzers: „Fremde Programme durchtesten“ und „nimm b und c noch
mitt.“, also dazu die Stufe C4 und das Tempo der einfachen Aufrufe.

### Was dazugekommen ist

| Teil | Datei | Inhalt |
|---|---|---|
| Ordnerwahl | `win32/gdi/gdibrows.c` | `SHBrowseForFolder` als Baum (`SysTreeView32`) mit Arbeitsplatz, Laufwerken und Ordnern; Statuszeile, Eingabefeld, Dateien, Rückruf des Programms (`BFFM_*`) |
| Pfade und Kurven | `win32/gdi/gdipath.c` | `BeginPath` bis `WidenPath`, Bögen als Bézierkurven, Umrisse von TrueType-Schrift, `PathToRegion`, `SelectClipPath`; `CreatePolygonRgn` und `CreatePolyPolygonRgn` richtig statt als umschließendes Rechteck |
| Bilder (EMF) | `win32/gdi/gdiwmf.c`, `win32/gdi/gdiemf.c` | Eigene Aufzeichnungen bestehen jetzt aus echten EMF-Sätzen, auch andere Programme können sie lesen; Pfade, Kurven und Kommentare werden mit aufgezeichnet; der Abspieler kennt Pfade, Regionen, Flutfüllen, Bogen und `SetDIBitsToDevice` |
| Aufzeichner | `gui/g16x.c`, `gui/ttf.c`, `gui/w32w95.c` | schreibt mit, was ins DC gezeichnet würde; `W32GDI.DLL` holt es über den internen Eintrag `W32Path` ab |

`W32GDI.DLL` ist dadurch von 34 auf 59 KB gewachsen. Sie wird erst geladen,
wenn ein Programm eine dieser Funktionen ruft.

**W-Funktionen**: Von 96 PE-Dateien der Stichprobe verlangt keine eine, die
fehlt. Es kam deshalb keine dazu.

### Tempo

`GetClientRect` und `SendMessage` gehen jetzt ebenfalls den kurzen Weg
(`w32_fast`, `gui/w32thk.asm`). `W32TEST /M` in 86Box, in µs:

| | 386DX/40: W1 | vor C4 | jetzt | P3B-F: W1 | vor C4 | jetzt |
|---|---|---|---|---|---|---|
| `IsWindow` | 19,8 | 19,1 | 19,9 | 0,82 | 0,86 | 0,90 |
| `GetClientRect` | 33,6 | 79,4 | 29,3 | 1,47 | 3,6 | 1,25 |
| `SendMessage` an sich | 89,7 | 165 | 101 | 3,82 | 7,6 | 4,44 |
| `Rectangle` | 613 | 649 | 608 | 60,2 | 59,6 | 59,6 |
| `TextOut` | 1.058 | 1.111 | 1.111 | 66,1 | 68,1 | 68,1 |

`GetClientRect` ist jetzt schneller als in W1. `SendMessage` bleibt 13 bis
16 % darüber: Seit W2 wird jede Nachricht an eine 32-Bit-Prozedur vermerkt,
damit Nachrichten mit Zeigern richtig zurückkommen. `TextOut` liegt 3 bis 5 % über
W1.

### Fremde Programme

Einmal bedient (Datei öffnen oder anlegen, ändern, Dialoge, beenden), in QEMU
mit 16 MB: PolyView, UltraEdit, OttoSource, Icon-Board, FontChart, CalcIt,
WinImage 3.0, EcoPad32, TopSide32, KazStamp, Chores & Rewards. Das sind elf,
verlangt waren zehn.

Laufen nicht:

| Programm | Grund |
|---|---|
| GLEANING | `MSVCRT20.DLL` fehlt, die bringt das Archiv nicht mit |
| ADVENT | braucht die Laufzeit von Visual Basic |
| RSU32, EASYICON, NT95 | verhalten sich unter Wine 9.0 genauso |
| ARCHIE | Konsolenprogramm (zurückgestellt) |

### Was dabei gefunden und behoben wurde

- **Icon-Board**: Eine Schrift, die es nicht gibt, wird wie unter Windows 95
  durch Arial, Times New Roman oder Courier New ersetzt, nicht durch die
  feste Schrift „System“ wie unter Windows 3.1.
- **KazStamp**: `CreateDC` mit leerem Treibernamen, der Name des Druckers
  genügt. Querformat aus `DEVMODE` zählt.
- **FontChart** (Delphi): Steuerelemente zeichnen bei `WM_PAINT` in das DC, das
  in `wParam` steht. Vorher blieb das Zahlenfeld leer.
- **Steuerelemente von Windows 95**, nur für 32-Bit-Programme: Knöpfe mit Symbol
  oder Bitmap, mehrzeilig oder als Schalter (`BS_PUSHLIKE`), `BM_CLICK`,
  `BM_SETIMAGE`; Bilder in Textfeldern (`SS_BITMAP`, `STM_SETIMAGE`),
  `SS_NOTIFY`, eingravierte Linien.
- `EM_SETRECT` begrenzt den Text in mehrzeiligen Feldern (vorher ohne Wirkung).
- `CB_SETCURSEL` markiert den Text, wenn das Feld den Fokus hat.
- Textfelder brechen nicht mehr um, nur weil Leerzeichen am Ende überstehen.
- Speicher gehört dem Programm, nicht dem Thread, der ihn anfordert
  (`h_mine`).
- `PolyPolygon` schließt offene Ringe unter Win32 von selbst.

### Geprüft

`W32GTEST` hat jetzt 181 Werte (vorher 95), Sollwerte aus Wine 9.0. Von Hand
gesetzt sind die Bildzeilen, bei denen eine Reihe oder wenige Punkte
abweichen, weil Ellipsen und Füllungen wie unter Windows 3.1 gezeichnet
werden (`tests/win32/vergleich.py`). K, U, G, A, V, L, O, C, T und R in QEMU und in
86Box (386DX/40 mit 4 MB, P3B-F) ohne Abweichung, N in QEMU; C in 86Box ohne
Argumente, daher ohne die Werte `args`. Win16-Testreihe in QEMU: 0 ungeklärt.

### Grenzen

- Eine Region hat höchstens 48 Rechtecke (16-Bit-GDI). Wer auf einen runden
  oder schrägen Pfad beschneidet, sieht Stufen.
- Umrisse gibt es nur von TrueType-Schriften, nicht von Bitmapschriften.
- EMF: `MaskBlt`, `PlgBlt` und Verläufe spielt der Abspieler nicht. Die 16-Bit-GDI
  rechnet mit 16 Bit, größere Koordinaten werden beim Aufzeichnen begrenzt.
- In der Ordnerwahl gibt es kein Netzwerk und keinen Knopf für neue Ordner.
- Die elf Programme sind einmal bedient, nicht im Alltag erprobt. In 86Box
  sind sie nachgetestet, siehe unten.

## Nachtest in 86Box und WING32.DLL (26.12.2026)

Wunsch des Nutzers, 26.12.2026: die elf Programme auch auf der nachgebildeten
Hardware bedienen, etwas mehr Praxis mit weiteren Programmen, dazu eine eigene
`WING32.DLL`. Danach bekommt Win32 in der 6.8 nur noch Fehlerbehebungen.

### WING32.DLL

`win32/wing/wing32.c`, 4 KB, Diskette 3, `\DOS\SYSTEM`. Alle zehn Funktionen von
WinG, umgesetzt auf `CreateDIBSection`, `BitBlt` und `StretchBlt`. Das ist
derselbe Weg wie bei WinG für Windows 95: Das Programm schreibt in einen eigenen
Bildspeicher, WinG bringt ihn auf den Bildschirm.

- `CreateDIBSection` gibt jetzt echten Bildspeicher im Fenster des Programms
  zurück. Die 16-Bit-GDI hält daneben ihre Bitmap und gleicht zeilenweise ab,
  was sich geändert hat: vor dem Lesen, vor dem Zeichnen, bei `GdiFlush` und
  beim Holen einer Nachricht (`ds_in`, `ds_out` in `gui/gdi.c`). Höchstens 16
  solche Bitmaps zugleich.
- Auch die `WING32.DLL` von Microsoft läuft, wenn sie statt der eigenen in
  `\DOS\SYSTEM` liegt. Eine Kopie im Ordner des Programms bleibt ungenutzt, die aus
  `\DOS\SYSTEM` gilt immer. Sie wird nicht mitgeliefert.
- Sprite Animator (SPRANIM) spielt seine Animation, Ladybug spielt MPEG-Filme ab,
  beides auch auf dem 386DX/40 mit 4 MB, dort langsam.

### Bediente Programme

In 86Box auf dem 386DX/40 (4 MB) und dem P3B-F, wenn nichts anderes dasteht:

| Programm | Bedient |
|---|---|
| PolyView, UltraEdit, OttoSource, Icon-Board | wie unter „Stand C4“ |
| CalcIt | Werte öffnen, ändern, übernehmen |
| WinImage 3.0 | Abbild anlegen, Datei hineinlegen; Diskette siehe unten |
| EcoPad32 | schreiben, speichern, suchen (der erste Klick setzt den Fokus, wie unter Wine) |
| TopSide32, KazStamp, Chores & Rewards, FontChart | starten, Dialoge, Menüs, Fenster schließen, speichern |
| SPRANIM, Ladybug | Animation, MPEG-Film |
| News Xpress 2.0 | Beitrag schreiben und in den Postausgang legen |
| Firm Plan 32 | Kalender, Termin anlegen (Termin in QEMU) |
| WIN911 | Start (Hilfe in QEMU) |
| ResSched, RealClocks 95 | einrichten, starten (nur QEMU) |

**WinImage 3.0 und Disketten:** Als Windows-95-Programm liest es Disketten über
Aufrufe an den Windows-95-Kern, die es hier nicht gibt („Floppy can't be
accessed“). Mit abgeschaltetem „Meldet Windows 95“ (Programm-Manager, Datei,
Eigenschaften) nimmt es seinen Weg für Win32s und liest die Diskette (QEMU).

### Was dabei gefunden und behoben wurde

- **CalcIt** stürzte nur auf echter Hardware ab: `CreateDIBitmap` ohne Bilddaten
  las hinter dem Bitmap-Kopf weiter. QEMU prüft die Segmentgrenze nicht.
- **Firm Plan 32**: `SetKeyboardState` wirkt jetzt. Nachrichten an ein zerstörtes
  Fenster verfallen; vorher bekam sie das nächste Fenster mit derselben Nummer.
  Außerdem ging die Tabelle der Fenstereigenschaften (`SetProp`) über: 256 Plätze
  für alle Fenster, Delphi braucht vier je Fenster. Ab etwa 64 Fenstern hielt ein
  Steuerelement die Maus fest und die Knöpfe daneben waren tot. Jetzt sind es
  1278 Plätze, nach Fenstern verkettet und damit auch schneller zu finden.
  Ein Klick auf ein gesperrtes Hauptfenster holte es vor den offenen Dialog, wenn
  der Dialog einem anderen Fenster gehört. Das Programm schien dann zu hängen.
- **News Xpress**: Beim Schließen eines MDI-Fensters wird erst das nächste
  Fenster aktiv, dann das alte zerstört. Ein `WM_QUIT`, das an ein eigenes
  Fenster geschickt wurde, gilt auch, wenn das Fenster schon weg ist.
- **OttoSource**: Dateilisten über `LB_DIR` und `LB_ADDFILE`, Hilfetexte zu
  Menüpunkten (`WM_MENUSELECT`, `WM_ENTERIDLE`).
- **WIN911**: `RegCreateKeyEx` meldet, ob der Schlüssel neu ist.
- **RealClocks 95**: WINMM auch über Ordinalzahl 2.
- Eine Dialogprozedur, die kein Ergebnis setzt, liefert 0 und nicht das Ergebnis
  der vorigen Nachricht.

Was davon auch Win16-Programme betrifft, steht in `docs/GUI-WIN16.md`.

### Geprüft

`W32UTEST` hat jetzt 430 Werte, `W32GTEST` 210; die 53 neuen decken die Funde oben,
`CreateDIBSection` und `WING32.DLL` ab und stimmen mit Wine 9.0 überein. Alle Reihen
in QEMU und in 86Box (386DX/40 mit 4 MB, P3B-F) ohne Abweichung, N nur in QEMU,
C in 86Box ohne Argumente. Win16-Testreihe in QEMU: 0 ungeklärt.

### Grenzen

- Firm Plan 32 braucht auf dem 386DX/40 mit 4 MB rund vier Minuten bis zum
  ersten Fenster nach dem Startbild.
- News Xpress öffnet seine Einstellungen beim ersten Start auf einer anderen
  Seite als unter Wine. Der Grund ist nicht gesucht.
- Die Schrift „Terminal“ erscheint als Systemschrift, Spalten in Firm Plan 32
  stehen deshalb nicht genau untereinander.
- RealClocks 95 richtet sich nach `C:\Program Files` ein. Den Ordner muss man
  vorher anlegen.
- Programme, die `VB40032.DLL` brauchen, liegen ohne diese Datei vor und sind
  nicht geprüft.

## Westwood Monopoly (27.12.2026)

Prüfstein aus dem Paket des Nutzers (CD von 1995, Win32s und WinG, 256
Farben, Videos, Musik, Netzspiel); nur unter /tmp getestet. Es läuft:
Setup, Vorspann, Partie gegen den Computer (Würfeln, Kaufen, Tauschen),
Speichern und Laden, Hilfe, Beenden zur Oberfläche, und eine Partie
zwischen zwei AT-DOS-Rechnern über TCP/IP.

- **Setup** erkennt die CD jetzt (`GetDriveType` = 5) und legt seine Gruppe
  im Programm-Manager an. Es ersetzt unsere `WING32.DLL` durch die von
  Microsoft, wenn man das nicht abwählt; das Spiel läuft mit beiden. An
  Win32s rührt es nicht.
- **Ein-/Ausgabe im Programm** (`priv` in `gui/w32.c`): CLI, STI, IN und
  OUT in 32-Bit-Code gaben Ausnahme C0000096. Unter Win32s sind sie
  erlaubt; das Spiel wartet am VGA-Status auf den Bildrücklauf.
- **Schrift ohne Namen** (`mk_font` in `gui/w32gdi.c`): Steht nur die
  Familie in LOGFONT, kommt Arial, Times New Roman oder Courier New statt
  „System“ (Besitzkarten).
- Zeitgeber, Sockets, DIB-Abschnitte: `docs/GUI-WIN16.md` „Westwood
  Monopoly“, weil sie auch Win16-Programme treffen.
- **Netzspiel**: Der einladende Rechner wartet auf TCP 4850 (Anfrage) und
  4851 (Partie). Die Firewall ist ab Werk zu, dort also die Regel
  `ALLOW GUI.EXE TCP 4850-4859 FROM LOCAL` in
  `\DOS\SYSTEM\FIREWALL.INI` eintragen (der Kernel kennt nur GUI.EXE,
  nicht das einzelne Programm darin). Geprüft mit zwei Rechnern; welche
  Ports weitere Mitspieler belegen, ist nicht gemessen.

Neue Werte: `dib.wechsel` in W32GTEST (GDI und Programm abwechselnd in
einer Zeile), `timer.lang` in W32UTEST (65.535 ms), Sollwerte aus Wine 9.0.

Geprüft in QEMU (16 MB, Cirrus) und in 86Box (486DX 33 MHz, 32 MB,
Millennium II, AHA-2940U, AWE32). Der Klang ist in QEMU als Aufnahme
geprüft, in 86Box nicht abgehört. Im allerersten Lauf stürzte das Setup
einmal ab (IS20INST, #GP bei 027F:0003); fünf weitere Läufe und zehn am
28.12.2026 (QEMU 4 bis 64 MB, 86Box P3B-F) gingen durch, die Ursache ist
offen.

## Pipes und Textprogramme (28.12.2026)

Anlass: „Build“ in der Visual Workbench 1.5 (Entscheidung des Nutzers,
27.12.2026: noch in die 6.8). Die Kette dahinter: MSVC.EXE (Win16) startet
WINTEE32.EXE (Win32 mit Fenster), das startet NTSPAWN.EXE (Win32-
Textprogramm), das wiederum `CMD.EXE /c CL ...`; die Ausgabe kommt über
eine Pipe zurück. Dafür kam dazu:

- **Pipes** (`win32/k32pipe.c`, `gui/w32pipe.c`): `CreatePipe`,
  `PeekNamedPipe`, `ReadFile`/`WriteFile` darauf, `STARTF_USESTDHANDLES`.
  Der 32-Bit-Teil fragt über `SysPipe` (`W32P_*`, `include/w32sys.h`).
- **Textprogramme** aus `CreateProcess`: FX- und DOS-Programme laufen über
  einen Kindprozess der Oberfläche mit umgelenkter Ausgabe (`kid_run`);
  `CMD.EXE /C <DOS-Programm>` startet das Programm unmittelbar, damit es
  die übergebene Umgebung (`INCLUDE`, `LIB`) bekommt. Win32-Textprogramme
  laufen als Task ohne Fenster (`con_run`).
- **Vererbte Handles**: Dateien, Pipes, Ereignisse, Semaphore und Mutexe
  mit `bInheritHandle` behalten im Kind ihre Nummer (NTSPAWN bekommt die
  Nummer eines Ereignisses in der Befehlszeile).
- `GetExitCodeProcess`, `TerminateProcess`, `GenerateConsoleCtrlEvent`
  („Stop Build“ beendet das Kind).
- **Warten hält das Objekt**: Schließt ein anderer Thread das Handle,
  während jemand darauf wartet, gilt das Warten weiter (`wait` in
  `win32/k32thr.c`), wie unter NT.
- **WM_COPYDATA** zwischen Win16 und Win32 übersetzt den Zeiger in beide
  Richtungen (`gui/w32msg.c`). Mehr als 65.504 Byte sieht nur ein Fenster
  desselben Programms.
- `GetWinFlags` meldet `WF_WINNT` (4000h) nur an MSVC.EXE: ohne das Bit
  nimmt die Workbench den Weg über einen virtuellen Gerätetreiber (VxD),
  den AT-DOS nicht hat.

Grenzen: keine Konsolenfunktionen (`ReadConsoleInput` und Verwandte), keine
benannten Pipes, keine Win32-Textprogramme von der Eingabeaufforderung.

Geprüft: `tests/win32/w32ptest.c` (Kind `w32pcon.c`) gegen
`tests/win32/soll-p.txt`; die Sollwerte
stammen aus dem eigenen, von Hand durchgesehenen Lauf, nicht aus Wine. In
QEMU und in 86Box auf dem 386DX/40 mit 8 MB gleich, dort auch „Rebuild All“
eines MFC-Programms in der Workbench. Übrige Win32-Prüfprogramme (ohne
W32NTEST) und Win16-Testreihe (16 Farben) in QEMU 0 ungeklärt.

## Beispiele aus Visual C++ 4.1 (27.12.2026)

Auftrag des Nutzers: die Beispiele, die Visual C++ 4.1 für Win32s
mitbringt, bauen und in der 6.8 laufen lassen, auch die mit MFC. Der
Compiler lief dazu unter Wine auf dem Baurechner; Beispiele, Laufzeit-DLLs
und Programme lagen nur unter /tmp, nichts davon ist im Repository.
Gebaut sind 188 Programme (63 mit MFC, die übrigen aus dem SDK), jedes
einmal gestartet, ein Teil davon bedient (Multipad, WordPad, OClient,
HierSvr, Outline, SIMPDND, SPY, CmnCtrls).

Behoben:

- **Alle MFC-Programme** brachen beim Start ab: eine DLL, die in ihrem
  Startcode selbst eine DLL lädt, bekam die Meldungen in falscher
  Reihenfolge (`win32/k32ldr.c`).
- **`GetVersion` je Modul**: Laufzeit-DLL und Programm können verschieden
  gebunden sein; jedes Modul bekommt die Version, zu der sein Kopf paßt
  (`ver_for`). Die `MSVCRT40.DLL` für Win32s kennt keine Threads:
  Programme mit Threads brauchen die für Windows 95.
- **Funktionen auf W**, die es bei uns nur als ...A gibt, melden 0 und
  `ERROR_CALL_NOT_IMPLEMENTED` wie unter Windows 95, statt das Programm
  am Start zu hindern (`stub`).
- **`GlobalAlloc`**: der Griff eines beweglichen Blocks zeigt auf dessen
  Adresse (SPY liest sie dort).
- Neu: `EnumFontFamiliesEx`, `SendMessageTimeout`,
  `CreateIconFromResource`, `LookupIconIdFromDirectory`, Atome,
  `EnumDateFormats`/`EnumTimeFormats`, `EnumPrinterDrivers`,
  `GetPrinterDriver` und einige, die nur antworten
  (`win32/gdi/gdisdk.c`); `OleUIPromptUser`.
- **`CoLockObjectExternal`** hält das Objekt im Programm fest, nicht nur
  den Stellvertreter (SIMPDND stürzte beim Ziehen ab).
- **RICHEDIT** (`win32/rich/`): `EM_FORMATRANGE` rechnet in den Punkten
  des Zielgeräts und malt umgerechnet (Seitenansicht von WordPad), meldet
  die Höhe des Texts zurück, wenn alles paßt, und schreibt in eine
  Metadatei deren Fläche; Meldungen gehen an das heutige Elternfenster,
  nicht an das vom Anlegen (MFC hängt das Fenster beim Bearbeiten im
  Dokument um). Ein WordPad-Objekt in einem MFC-Dokument läßt sich damit
  bearbeiten und bleibt danach sichtbar.
- Mit Win16 gemeinsam: Listen mit verschieden hohen Zeilen und das Bild
  eingebetteter Objekte (`docs/GUI-WIN16.md` „Funde aus den Beispielen
  von Visual C++“), Texte in der Registrierung (`docs/REGISTRY.md`).

Bricht ein Win32-Programm ab, stehen Modul, Stelle, Register und
Rücksprungadressen jetzt im GUI.LOG (`win32/k32seh.c`).

Gehen weiterhin nicht, mit Absicht (in 6.8 nur Fehlerbehebungen): OCX,
ODBC (Enroll), OpenGL (Cube), AVIFIL32, PENWIN32, IMM32, die
NT-Werkzeuge (PERFMON, PVIEWER, DEB) und Automatisierung zwischen zwei
Programmen (AutoDriv, CalcDriv, IPDrive, DispCalc).

Bekannt und offen: TTFONTS findet `CreateMDIWindowW` nicht, DLGEDIT (für
NT) zeigt ein leeres Meldungsfenster.

Geprüft: Win32- und Win16-Testreihe 0 ungeklärt (QEMU), W32KTEST,
W32UTEST, W32RTEST, W32OTEST und W32TTEST auf 386DX/40 mit 4 MB und P3B-F,
WordPad startet auf beiden (86Box). Die übrigen Beispiele liefen nur in
QEMU. W32KTEST (Griff, Atome, Formate, Registrierung) und W32RTEST (`mfc.*`)
haben neue Zeilen.

## Windows-95-Programme (Win32c)

Konzept vom 26.12.2026, Auftrag des Nutzers („Lücken und Konzept“). Nur
6.8, nur `main`. **C1 bis C3 sind umgesetzt** (oben „Stand C1 und C2“ und
„Stand C3“), **C4 ebenso** („Stand C4“), der Text hier ist der Stand davor. C5 ist offen. Gemessen ist, was als
gemessen dasteht, alles andere ist geschätzt. „Win32c“ nannte Microsoft den
Teil der Win32-Schnittstelle, den Windows 95 kann.

### Ergebnis vorab

- **Der Abstand ist kleiner als gedacht.** Von 66 Programmen „für Windows 95“
  aus den Jahren 1996/97 finden 19 heute schon jede Funktion, elf weiteren
  fehlen höchstens drei. Von acht gestarteten zeigen vier ihr Hauptfenster,
  und das Setup von WinZip 6.3 installiert.
- **Threads brauchen keinen Umbau.** Ein Thread wird ein weiterer Platz der
  Oberfläche mit eigenem Stapel, die Umschaltung gibt es schon. Rechnende
  Threads unterbricht der Zeitgeber, aber nur in ihrem eigenen 32-Bit-Code.
  So muss die 16-Bit-Schicht nicht gegen sich selbst gesperrt werden.
- **Lange Dateinamen** kann der Kernel. Es fehlt nur der Weg dorthin:
  `KERNEL32.DLL` geht heute über die 8.3-Aufrufe der Win16-Schicht.
- **Empfehlung**: C1 (kleine Funktionen, Windows-Version) und C2 (lange
  Namen) zuerst, dann C3 (Threads). Danach mit Word 95 messen, was wirklich
  noch fehlt, statt vorher alles zu bauen.

### Bedarf, gemessen

Stichprobe: 97 zufällig gewählte Archive „für Windows 95“ von einer
Shareware-CD vom Juni 1997 [10] und WinZip 6.3. Darin stecken 66
Win32-Programme und 34 DLLs. Verglichen sind nur die Importtabellen mit den
Exporten unserer DLLs. Eine Funktion, die da ist, kann trotzdem zu wenig
können, und was ein Programm mit `GetProcAddress` holt, sieht man so nicht.

| Fehlende Funktionen | Programme |
|---|---|
| keine, auch keine fremde DLL nötig | 19 |
| 1 bis 3 | 11 |
| 4 bis 10 | 5 |
| mehr als 10, meist mit Delphi übersetzt | 14 |
| fremde DLL nötig (Visual Basic 4, CTL3D32, WinG, Borland, MFC) | 17 |

Fremde Laufzeit-DLLs bringen die Programme oder ihre Installation mit, wir
liefern keine.

**Womit sie arbeiten** (Zahl der Programme von 66):

| Bereich | Funktion | Programme | Stand |
|---|---|---|---|
| Dateien | FindFirstFile | 36 | nur 8.3 |
| Registry | RegOpenKeyEx | 26 | da |
| Threads | CreateThread | 25 | meldet Fehler |
| | WaitForSingleObject | 18 | da, ohne Threads |
| | CreateEvent, SetThreadPriority, CreateMutex | 10, 8, 6 | da, ohne Threads |
| Oberfläche | SystemParametersInfo | 23 | da, neuere Werte offen |
| | SetScrollInfo, ImageList, DrawEdge | 18, 14, 9 | da |
| System | GetVersionEx | 18 | meldet Win32s 1.30 |
| | CreateProcess | 13 | da, ohne Umleitung |
| Shell | SHGetFileInfo, Shell_NotifyIcon | 6, 4 | einfach (ohne Bilderliste des Systems); fehlt |
| OLE | CoCreateInstance | 5 | da |

Bei `CreateThread` ist die Zahl eine Obergrenze: Die Laufzeitbibliotheken
von Delphi und C++ importieren es auch dann, wenn das Programm keinen Thread
startet. Echte Verwendung zeigt erst der Lauf.

**Was fehlt**: Über alle Programme zusammen sind es nur 147 verschiedene
Funktionen, und die meisten hängen in Gruppen:

| Paket | Umfang | betrifft |
|---|---|---|
| OLEAUT32: Zeichenketten und Varianten | 6 | 13 Programme, vor allem Delphi |
| USER32: `InsertMenuItem` und Verwandte, `SetWindowRgn`, `GetIconInfo`, `WaitForInputIdle`, `SetKeyboardState` | rund 10 | 12 |
| GDI32: erweiterte Metadateien (EMF) | rund 10 | 11, fast immer Delphi |
| KERNEL32: `TerminateThread` | 1 | 14, gehört zu den Threads |
| GDI32: `ExtCreatePen`, Pfade, Bézier | rund 10 | 6 |
| Shell: Symbol in der Statusleiste | 1 | 4 |
| Rest (Konsole, Rechte, `MoveFileEx`, Registry-Dateien, `CopyImage` …) | rund 110 | je 1 bis 3 |

**Gestartet** in QEMU (16 MB), nur Start und erster Blick, keine Bedienung:

| Programm | Ergebnis |
|---|---|
| WinCrypt, HTML Notepad, EcoPad32, Chores & Rewards | Hauptfenster mit Werkzeugleiste und Statuszeile |
| RealClock (selbstauspackendes Archiv) | lehnt ab: „requires Windows 95 or NT“ |
| WinZip 6.3, Setup | installiert nach `C:\WinZip` |
| WinZip 6.3, Programm | startet nicht: 5 Funktionen fehlen (`PeekNamedPipe`, `MoveFileEx`, `SetKeyboardState`, `WaitForInputIdle`, `FindWindowEx`) |
| WIN911 | bricht mit eigener Meldung ab (Registry-Angaben ungültig), Ursache offen |

RealClock fragt vermutlich die Version ab und bekommt Win32s genannt.
Geprüft ist nur das äußere Archiv, das Programm darin nicht.

### Threads

Heute laufen alle Win16- und Win32-Programme in einem Prozess, GUI.EXE. Jedes
hat einen Platz (`struct wtask`) mit eigenem Stapel. Umgeschaltet wird nur,
wenn ein Programm von selbst wartet. Zwei Wege standen zur Wahl:

| | A: Platz der Oberfläche (empfohlen) | B: Thread des Kernels |
|---|---|---|
| Umschalten | wie heute zwischen Programmen, dazu der Zeitgeber (unten) | der Kernel, jederzeit |
| Sperre um USER/GDI/Win16 | keine | um jeden Aufruf und jeden Rückruf, so löste es Windows 95 |
| Risiko | begrenzt auf die Win32s-DLLs | die ganze Win16-Schicht, die nie dafür gebaut wurde |
| Speicher je Thread | ~20–28 KB | dasselbe und ~12 KB im Kernel |
| Grenze | Plätze der GUI | `TASKS=` |
| blockierender Plattenzugriff | hält alle an, wie heute | hält nur den einen an |

Mehr Tempo bringt B nicht: Es gibt nur einen Prozessor. Echte Kernel-Threads
gibt es seit 6.5 (`DosCreateThread`), für den Ton nutzt GUI.EXE schon einen.
Für Programme lohnen sie sich erst mit 7.0.

**So sieht ein Thread bei A aus**

- **Eigen**: 32-Bit-Stapel, TEB mit eigenem FS-Selektor (Ausnahmekette, TLS,
  letzter Fehler), Umschlag mit 16-Bit-Stapel, Nachrichtenschlange.
- **Gemeinsam mit dem Programm**: das 64-MB-Fenster, Halden, Handles, DLLs,
  offene Dateien, aktuelles Verzeichnis, Fensterklassen.
- **Der Umschlag ist die eigentliche Arbeit.** Heute gibt es genau einen je
  Programm an fester Adresse (3FF0000h), und `struct w32env`, TEB und
  Übergabepuffer sind dort mit festen Versätzen angesprochen. Je Thread wird
  daraus ein eigener 64-KB-Platz mit eigenem Selektor. `KERNEL32.DLL` und die
  Stummel finden ihn künftig über FS.
- **Handle und Kennung**: `GetCurrentThreadId` liefert dann die Nummer des
  Platzes, `PostThreadMessage` und `GetWindowThreadProcessId` ebenso. Fenster
  gehören dem Thread, der sie angelegt hat. `SendMessage` an ein Fenster
  eines anderen Threads wartet auf dessen Antwort, dafür gibt es zwischen
  Programmen schon den Weg.
- **Was heute auf „ein Programm = ein Platz“ baut**, muss durchgesehen
  werden: Aufräumen am Ende (`own_free`), `task_of_inst`, die Suche über
  `hInstance`. Ein Thread-Ende darf die Fensterklassen und den Speicher des
  Programms nicht mitnehmen.

**Unterbrechen rechnender Threads**

Wechselte ein Thread nur beim Warten, stünde die Oberfläche still, solange
ein Hintergrund-Thread rechnet. Genau dafür legen Programme ihn an. Der
Kernel kennt für den Mauszeiger schon einen Rückruf bei jedem Takt
(`SEG_PTRHND`), der 32-Bit-Code heute auslässt. Daneben kommt einer für
32-Bit-Code: Der Takt lenkt auf ein kurzes Stück in `KERNEL32.DLL` um, das
die Register sichert und einmal abgibt wie `Sleep(0)`.

Drei Bedingungen halten das einfach und sicher:

1. Nur, wenn der Takt **32-Bit-Code des Programms** trifft, nie die
   16-Bit-Schicht und nie eine unserer eigenen DLLs. Damit sind Halde, Lader
   und USER/GDI bei jedem Wechsel in Ruhe.
2. Nur, wenn im Thread **kein Rückruf offen** ist (Fensterprozedur, Haken,
   Aufzählung). Sonst stünde die Win16-Schicht halb fertig da.
3. Nur, wenn das Programm **mehr als einen Thread** hat. Alle anderen
   merken nichts davon und zahlen nichts.

Folge von 2: Rechnet das Programm in einer Fensterprozedur, warten seine
übrigen Threads, wie heute alle anderen Programme auch. Ein Programm, das
dort in einer leeren Schleife auf einen Merker wartet, den ein Thread setzt,
bliebe hängen. Mit `Sleep` oder `WaitFor…` in der Schleife geht es.

Der Zustand der FPU muss bei diesem Wechsel mit (108 Byte, `FNSAVE`/`FRSTOR`),
aber nur, wenn das Programm Gleitkomma benutzt hat.

**Warten und Sperren**: Ereignisse, Mutexe, Semaphoren und kritische
Abschnitte gibt es als Funktionen, sie rechnen aber mit einem einzigen
Thread. `EnterCriticalSection` wartet nie, `PulseEvent` weckt niemanden, ein
Mutex kennt keinen Besitzer. `WaitFor…` fragt heute alle 56 ms nach. Für
Threads trägt sich der Wartende beim Objekt ein und wird beim Setzen
bereit. Das spart zugleich Prozessorlast bei Programmen, die nur warten.
Namen (`CreateMutex` mit Namen, damit ein Programm nur einmal startet) sind
eine Tabelle über alle Programme.

**Wegwerfen**: `TerminateThread` gibt den Platz und die Stapel frei, mehr
nicht. Das ist auch unter Windows 95 gefährlich und wird fast nie gerufen, 14
Programme importieren es nur. `SuspendThread` hält an der nächsten
Abgabestelle an.

### Kosten der Threads

| Je Thread | belegt | nur vorgemerkt |
|---|---|---|
| 32-Bit-Stapel | 8 KB, wächst beim Zugriff (das Hauptprogramm beginnt heute mit 16) | 1 MB (Vorgabe im Kopf der meisten Programme) |
| Umschlag und 16-Bit-Stapel | 8–12 KB | 64 KB |
| TEB, TLS, Nachrichtenschlange | ~4 KB | |

- **Adressraum**: Mehr als 1 MB je Thread ginge bei 64 MB Fenster nicht lange
  gut. Vorschlag: für weitere Threads höchstens 256 KB vormerken, außer das
  Programm verlangt ausdrücklich mehr.
- **Plätze**: Win16-Tasks und eigene Programme teilen sich 20 (`NWT`).
  Vorschlag: 32, höchstens 16 je Programm. Eine Schlange kostet 48
  Einträge, `struct wtask` steht in der vollen DGROUP, neue Felder gehören
  in ein eigenes Segment.
- **Selektoren**: zwei je Thread (Umschlag, FS).
- **Rechenzeit**: Ein Wechsel sollte in der Größe eines Übergangs liegen, auf
  dem 386DX/40 also einige zehn Mikrosekunden. Bei 18 oder mehr Takten je
  Sekunde fällt das nicht auf. In C3 zu messen.
- **Programme mit einem Thread** zahlen einen Zugriff über FS mehr je Aufruf.
  Der Vergleich mit den Zahlen aus W0 ist Teil von C3.

### Lange Dateinamen

- **Heute**: `KERNEL32.DLL` ruft INT 21h der Win16-Schicht. Suchen liefert
  8.3 in Großbuchstaben, `GetShortPathName` gibt den Namen zurück, wie er ist.
- **Weg**: eigene Dienste in `WIN32S.DLL`, die für Pfade direkt die FAPI
  rufen (Öffnen, Suchen, Umbenennen, Löschen, Verzeichnisse, vollständiger
  Pfad). Die FAPI nimmt schon Pfade bis 260 Zeichen. Die Win16-Schicht bleibt
  unberührt, 16-Bit-Programme sehen weiter 8.3.
- **Dazu gehören**: beide Namen in `WIN32_FIND_DATA`, `GetShortPathName` mit
  dem Ersatznamen vom Datenträger, `GetVolumeInformation` mit 255 statt 12
  Zeichen und je Datei drei Zeiten, die Datei-Dialoge von COMDLG32 (die langen
  Dialoge der 6.8 gibt es für eigene Programme schon) und die Befehlszeile mit
  Anführungszeichen.
- **Vorsicht**: Programme fragen `lpMaximumComponentLength`. Wer dort 255
  liest, legt auch auf FAT12-Disketten und fremden Laufwerken lange Namen an.
  Die Angabe muss deshalb je Laufwerk stimmen.
- **Kosten**: geschätzt 600 bis 900 Zeilen und 3 bis 5 KB Code, kein
  Speicher auf Dauer. Je Suchergebnis kommt ein FAPI-Aufruf statt eines
  INT 21h, also kein Unterschied zu erwarten.

### Gemeldete Windows-Version

Programme verhalten sich nach `GetVersion` verschieden. Unter Win32s
verzichten sie von selbst auf Threads und lange Namen, darum darf nicht
jedes auf einmal „Windows 95“ zu sehen bekommen.

- **Vorschlag für die Regel**: Steht im Kopf der EXE „Subsystem 4.0“, melden
  wir Windows 95 (4.0), sonst Win32s 1.30 wie bisher. Gemessen an 60
  Programmdateien der Stichprobe: 47 tragen 4.0, 13 tragen 3.10.
- **Ausnahmen** je Programm in der Registry (nach Dateiname), dazu eine Zeile
  im Eigenschaftsdialog des Programm-Managers. Ohne Eintrag gilt die Regel.
- **Reihenfolge**: Der Schalter kommt mit C1, die Regel gilt aber erst ab C3.
  Vorher bekäme ein Programm Windows 95 gemeldet und fände keine Threads.
- Auch 4.0 im Kopf ändert unter Windows 95 das Aussehen (3D-Dialoge, andere
  Maße der Titelleiste). Das Aussehen der Oberfläche bleibt unseres.

### Übrige Bereiche

| Bereich | Vorschlag |
|---|---|
| **Unicode (W-Funktionen)** | Wie Windows 95: Die meisten melden „nicht vorhanden“, echt sind nur wenige (`lstrlenW`, `MessageBoxW`, `TextOutW`, Ressourcen). Mehr nur, wenn ein Prüfstein es braucht. |
| **Erweiterte Metadateien** | Aufzeichnen und Abspielen in `WIN32S.DLL` über die vorhandenen Metadateien, Umwandeln in beide Richtungen. Delphi-Programme importieren es, rufen es aber oft nie. Erst Funktionen, die sauber fehlschlagen, dann nach Bedarf. |
| **Menüs** | `GetMenuItemInfo` und Verwandte gibt es für Win16 schon, nur weiterreichen. |
| **Fensterregionen** | `SetWindowRgn` greift in den sichtbaren Bereich ein (`clip_win`). Stufe 1 merkt sich die Region, ohne zu beschneiden. |
| **Shell** | Es gibt keine Taskleiste und keinen Desktop. `Shell_NotifyIcon` meldet einen Fehler, dann laufen die meisten ohne Symbol weiter. Später könnte der Programm-Manager solche Symbole als verkleinerte Fenster zeigen. `SHGetFileInfo` gibt es schon, es fehlen die Bilderliste des Systems und Typnamen aus der Registry, `SHBrowseForFolder` als eigener Dialog. Keine Explorer-Erweiterungen, keine Verknüpfungen (`.LNK`) außer zum Lesen des Ziels. |
| **Installationsprogramme** | WinZip geht. InstallShield 3 startet meist einen 16-Bit-Teil und legt Gruppen per DDE an, beides ist vorhanden, aber nicht geprüft. |
| **Konsolenprogramme** | 8 der 60 Dateien. Brauchen ein Textfenster: über CONHOST, aber aus GUI.EXE heraus. Ohne GUI liefen sie nicht. Vorschlag: zurückstellen. |
| **CreateProcess mit Umleitung** | Nur zusammen mit Konsolenprogrammen sinnvoll. `PeekNamedPipe` für WinZip vorerst als Fehler. |
| **Rechte (Token, ACL)** | Wie Windows 95: „nicht vorhanden“. |
| **Drucken** | Wie Win32s, dazu `DEVMODE` in der Form von Windows 95. |
| **OLE** | Threads bleiben je für sich (Apartment). Offene Reste aus W4: Objekt als Symbol, `IDispatch` über die Prozessgrenze. Office 95 wird davon mehr brauchen als die Shareware. |

### Stufen

| Stufe | Inhalt | geschätzt | fertig, wenn |
|---|---|---|---|
| **C1 Kleine Funktionen** (fertig 26.12.2026) | OLEAUT32-Varianten, Menüs, `MoveFileEx`, `FindWindowEx`, `WaitForInputIdle` und die übrigen Einzelstücke, EMF und Regionen in einfacher Form, Schalter für die Windows-Version | 1.500–2.500 Zeilen, 10–15 KB | **WinZip 6.3** packt ein und aus; mindestens 30 der 66 Programme finden alle Funktionen |
| **C2 Lange Namen** (fertig 26.12.2026) | Dateidienste über die FAPI, Dialoge, Laufwerksangaben | 600–900 Zeilen | WinZip packt ein Archiv mit langen Namen richtig aus, HTML Notepad speichert so |
| **C3 Threads** (fertig 26.12.2026) | Umschlag je Thread, Umschaltung, Unterbrechen, Warten und Sperren, Version 4.0 nach dem Kopf der EXE | 1.500–2.500 Zeilen, kleiner Teil im Kernel | eigenes `W32TTEST` gleich Wine; ein rechnender Thread lässt das Fenster bedienbar; Win16-Testreihe und alle bisherigen Prüfprogramme unverändert, Zahlen aus W0 höchstens 5 % schlechter |
| **C4 Shell und Rest** (fertig 26.12.2026) | `SHBrowseForFolder`, Pfade und Bézier, EMF vollständig, W-Funktionen nach Bedarf | 1.500–3.000 Zeilen | 10 fremde Programme der Stichprobe einmal ganz bedient |
| **C5 Word 95**, danach das übrige Office 95 | was die Messung dann zeigt | nicht schätzbar | Word 95 öffnet, speichert und druckt auf dem 386DX/40 mit 16 MB |

Nach jeder Stufe lässt sich aufhören. C1 und C2 sind voneinander unabhängig
und haben wenig Risiko. **Vor C5 steht eine Messung**: Office 95 liegt noch
nicht vor. Es braucht vermutlich mehr OLE (Bindung an Dokumente,
Strukturspeicher mit Transaktionen, `IDispatch`) und
bringt eigene Laufzeit-DLLs mit. Ob es in die 6.8 passt, lässt sich erst danach sagen.

**Speicher**: Wer kein Win32-Programm startet, zahlt weiter nichts. C1 bis C4
machen die DLLs zusammen um geschätzt 40 bis 60 KB größer (heute 430 KB auf
der Platte, davon lädt jedes Programm nur, was es braucht). FreeCell muss
nach jeder Stufe weiter mit 4 MB laufen. Auf den Setup-Disketten ist der
Platz vor C1 zu prüfen.

### Prüfsteine

| Programm | wofür |
|---|---|
| WinZip 6.3 | C1, C2: Setup, Ziehen und Ablegen, Listen, lange Namen |
| HTML Notepad, WinCrypt, EcoPad32, Chores & Rewards | C1: laufen an, müssen sich bedienen lassen |
| WinImage 3.0 oder neuer | C2, C3: dieselbe Quelle wie 2.20, aber für Windows 95 |
| `W32TTEST` (neu, eigenes) | C3: Threads, Warten, Sperren, TLS, Nachrichten zwischen Threads |
| Word 95, dann Excel und PowerPoint 95 | C5, nur mit eigener Lizenz |

Sollwerte liefert weiter Wine 9.0. Wo die Reihenfolge der Threads zählt, darf
das Prüfprogramm keine erwarten. C3 berührt den Zeitgeber und den Rücksprung
aus Interrupts im Kernel, **86Box ist dort Pflicht**.

### Risiken

1. **Unterbrechen (C3)** ist die einzige Stelle mit Folgen über Win32s hinaus.
   Deshalb zuerst die Umschaltung nur beim Warten bauen und prüfen, dann den
   Takt dazunehmen, mit Schalter zum Abstellen.
2. **Programme, die auf echte Gleichzeitigkeit bauen**, etwa auf Plattenzugriff
   im Hintergrund bei laufender Oberfläche. Der Zugriff hält bei Weg A alle an,
   bei kleinen Blöcken merkt man es kaum, von Diskette deutlich.
3. **Version 4.0 weckt neue Wege**: Ein Programm, das heute unter Win32s
   läuft, kann mit gemeldetem Windows 95 mehr verlangen. Darum der Schalter
   je Programm.
4. **Office 95** kann an einer einzigen großen Lücke scheitern, die in der
   Shareware nicht vorkommt.

### Was erst mit 7.0 kommt

Kernel-Threads für Programme, eigener Prozess je Programm, echtes
gemeinsames Speicherabbild von Dateien, vollständiges Unicode, Dienste,
Konsolenprogramme ohne Oberfläche, DirectX, Direct3D und OpenGL. Von der
Arbeit hier nimmt 7.0 die Prüfprogramme, OLEAUT32, die Umwandlung der
Metadateien und die Stichprobe mit. Die Umschaltung in GUI.EXE nicht.

## Was Win32s ist

Eine Erweiterung von Microsoft (1993–1996, zuletzt 1.30c) für
Windows 3.1: Sie lädt 32-Bit-Programme (PE) und reicht deren Aufrufe an
das 16-Bit-USER und -GDI weiter. Grenzen des Originals [1][2][3]:

- keine Threads, kooperativ wie Windows 3.1
- Bézierkurven, Pfade und Transformationen im GDI fehlen
- `wParam` unbekannter Nachrichten wird auf 16 Bit gekürzt
- Text in mehrzeiligen Eingabefeldern unter 64 KB
- alle Programme teilen einen Adressraum
- flache Segmente beginnen nicht bei linear 0, damit Nullzeiger auffallen

Wir müssen also **nicht mehr** können als das. Die meisten Grenzen deckt
unsere Win16-Schicht von selbst ab, sie hat dieselben.

## Zwei Wege

**A. Das Win32s von Microsoft auf AT-DOS installieren – verworfen.** Es
braucht einen eigenen VxD (`W32S.386`), und VxDs laden wir nicht.
IBM hat für WIN-OS/2 einen eigenen virtuellen Treiber gebaut und kam
offiziell nur bis 1.25a [4][5]. Die Schnittstelle zwischen VxD und DLLs ist
nicht dokumentiert, man müsste sie durch Zerlegen ermitteln. Das schließen
unsere Regeln aus. Die DLLs dürften wir auch nicht mitliefern.

**B. Eigenes Win32s – empfohlen.** Eigener PE-Lader, eigene
KERNEL32/USER32/GDI32, darunter unsere Win16-Schicht.

Zwischenweg für einzelne DLLs: COMCTL32, RICHED32, OLEAUT32 und OLEDLG aus
dem Paket 1.30c importieren keine internen Teile von Win32s (Importtabellen
geprüft). Wer sie besitzt, könnte sie selbst dazulegen. COMDLG32, SHELL32,
LZ32, VERSION und OLE32 gehen so nicht, sie hängen an `W32SKRNL`.

## Was da ist, was fehlt

| Bedarf | heute auf `main` | fehlt |
|---|---|---|
| 32-Bit-Code in Ring 3 | Interrupt-Gates 32 Bit, `SEG_SETDESC` schaltet das D-Bit auf eigenem Code, FPU-Emulator kennt 32-Bit-Adressen | – |
| Flache Segmente | Kacheln mit Grenze bis zum Blockende (`SEG_HUGE`), höchstens 4 MB je Block | Code- und Datenselektor über ein größeres Fenster |
| Seitenverwaltung | Programmbereich linear 1–2 GB, Seiten beim ersten Zugriff, seitenweise Auslagerung (`segpg.c`) | reservieren ohne Zusage, je Seite belegen, freigeben, Schreibschutz |
| Ausnahmen (SEH) | `SEG_XCPTHND`, #PF zuerst an die Auslagerung | `fapi_xcpt_info` trägt nur 16-Bit-IP/SP, ohne Register; Rückkehr ins Programm |
| PE-Lader | NE-Lader in GUI.EXE | alles: Abschnitte, Relokationen, Importe, Ressourcen, TLS |
| USER/GDI | Win16-API, gegen Windows 3.1 gemessen | Umsetzung von Zeigern, Strukturen, Nachrichten |
| Übersetzer | `wcc386` und `wlink` (PE) liegen im Open-Watcom-Paket der CI | – |

Zwei Stellen in `kernel/neload.c` müssen vorher geschützt werden:
`ne_cmos` und `ne_sel40` lesen den Befehl an der auf 16 Bit gekürzten
Adresse. In flachem Code über 64 KB läsen sie an der falschen Stelle.
(Seit W0 im Zweig geschützt.) Und `ne_ptr` (Mauszeiger nachziehen) überspringt
32-Bit-Code, der Zeiger bliebe bei langen Rechnungen stehen.

## Aufbau

```
Win32-Programm (PE)                       32 Bit, flach
KERNEL32  USER32  GDI32  ADVAPI32 ...     eigene DLLs, 32 Bit
────────── Übergang: Umschlag, Stapelwechsel ──────────
W32-Brücke in GUI.EXE                     16 Bit
Win16-USER/GDI/KERNEL wie heute
FAPI ── Kernel (16 Bit, wenige neue SEG_*-Aufrufe)
```

### Jedes Programm bekommt sein eigenes Fenster

Je Win32-Programm wird ein Stück des Programmbereichs reserviert
(Vorschlag 64 MB linear, das kostet noch keinen Speicher). Der flache
Code- und der Datenselektor beginnen am Fensteranfang und enden an seinem
Ende.

- **Schutz**: Ein flacher Selektor über den ganzen Programmbereich käme
  an die Segmente **aller** Programme, auch von CMD und Diensten, denn der
  Bereich ist überall gleich eingeblendet. Der Kernel-Alias ab 2 GB ist
  für Ring 3 sogar beschreibbar abgebildet, ihn schützen nur die
  Segmentgrenzen. Die Grenze am Fensterende ist deshalb Pflicht. Der
  Kernel setzt sie, nie das Programm.
- **Nullzeiger**: Die ersten 64 KB bleiben leer und lösen eine Ausnahme aus.
- **Besser als das Original**: Jede EXE kann an ihrer Wunschadresse
  (meist 400000h) liegen, auch mehrere zugleich. Das spart Relokationen,
  und Programme schreiben sich nicht gegenseitig in den Speicher.
- **Unterschied zum Original**: DLL-Daten gelten je Programm wie unter NT.
  Bei Microsoft teilen alle Programme sie [6]. Programme, die sich darauf
  verlassen, müssten wir gesondert behandeln.

### Der Übergang: ein Umschlag statt vieler Selektoren

Ein 64-KB-Platz des Fensters bekommt zusätzlich einen festen
16-Bit-Selektor. Darin liegen der 16-Bit-Stapel und ein Umschlagbereich.
USER32 legt Texte und Strukturen dort umgewandelt ab und ruft die Win16-API
mit normalen Fernzeigern. Kleine Aufrufe brauchen so keinen
Kernelaufruf und keine neuen LDT-Einträge. Nur große Blöcke (Dateien,
Bitmaps) gehen über einen Selektor, der über den Puffer wandert.

Direkte FAPI-Aufrufe aus 32-Bit-Code gibt es nicht: Das Gate ist 16 Bit
und verlöre die obere Hälfte des Stapelzeigers.

### Fensterprozeduren

Eine 32-Bit-Prozedur erscheint nach außen als Fernzeiger auf einen
Stummel in 16 Bit. Die Win16-Schicht ruft ihn wie jede andere Prozedur
(`call_proc` in `gui/user.c`), auch Zeitgeber, Haken, Dialog- und
Aufzählrückrufe brauchen so keine eigene Behandlung. Subclassing über
die Grenze geht damit in beide Richtungen.

Umzusetzen sind Nachrichten mit anderer Nummer (EM_*, LB_*, CB_*) oder
Packung (WM_COMMAND, Bildlauf, WM_CTLCOLOR, DDE) und Strukturen mit
32-Bit-Feldern. **Abweichung von unserer Bauregel**: Intern ist `wParam`
noch 16 Bit (`MSG` in `gui/gui.h`), `docs/GUI-WIN16.md` verlangt 32. Für
Win32s reicht das, weil das Original genauso kürzt. Für 7.0 bleibt es offen.

### Dateien und Platz

Ablage in `\DOS\SYSTEM` (W1: `WIN32S.DLL`, `KERNEL32.DLL`), geladen erst mit dem ersten PE-Programm.
Wer keins startet, zahlt nur die kleine Brücke in GUI.EXE (eigenes
Codesegment, nichts in DGROUP, die ist voll). Zum Vergleich: Das Original
hat 231 KB für die USER/GDI/KERNEL-DLL, 81 KB für den Kern und 200 KB für
CRTDLL. Für die Disketten wäre das ein eigenes Zusatzpaket, wie bei
Microsoft.

## Umfang, gemessen

Importe von FreeCell (aus dem Paket 1.30c), MIDI JukeBox 2, SPlot 3.1,
WinImage 2.20 und TechGraf 2.0, zusammengezählt ohne Doppelte:

| DLL | gebraucht | davon gibt es den Namen schon in unserer Win16-API |
|---|---|---|
| USER32 | 200 | 187 |
| GDI32 | 101 | 99 |
| KERNEL32 | 160 | 70 |
| ADVAPI32 | 17 | 12 |
| COMDLG32, SHELL32 | 15 | 13 |
| **Summe** | **493** | **381 (77 %)** |

Gleicher Name heißt: Die Arbeit ist Umwandeln, nicht Neubauen. Wirklich
neu ist vor allem KERNEL32 (Halde, virtueller Speicher, Dateien über
Handles, Zeit, Zeichensätze, SEH). Dazu kommen CRTDLL, COMCTL32 und für
TechGraf OLE32 mit 67 Funktionen; die sind in der Tabelle nicht enthalten.

**Codemenge, geschätzt**: W0 bis W3 zusammen 10.000 bis 15.000 Zeilen,
W4 noch einmal so viel. Zum Vergleich: Die OS/2-1.x-Schicht hat 2.940.

## Durchsicht (31.12.2026)

Der ganze Win32s-Teil ist einmal auf gewöhnliche Fehler gelesen; die Funde
stehen in `docs/VERSIONEN.md` „Teil 27“. Was dabei für neuen Code zu merken
ist:

- Ein Prozess ist erst beendet, wenn `task_reap` ihn abgeräumt hat
  (`w32_alive`), nicht schon mit `WT_DEAD`: vorher sind seine Dateien offen.
- `ExitProcess` schreibt eingeblendete Dateien nach dem Abmelden der DLLs und
  vor dem Freigeben der Griffe (`map_end`).
- Scheitert das Laden einer DLL, gibt `unimport` auch die schon geladenen
  Abhängigkeiten wieder frei.
- Blöcke über 64 KB zwischen 16 und 32 Bit nur über `w32_big`.

Bewusst offen: `VerFindFile` fehlt, `EM_SETHANDLE` aus 32-Bit-Programmen,
eingebettete EMF in `ReleaseStgMedium`, `PSM_REMOVEPAGE`, höchstens 32
gehaltene Mutexe je Thread, `SetTimer` über 65 Sekunden, Ressourcen-
verzeichnisse über 32 KB. Kein geprüftes Programm braucht etwas davon.

Prüfen: `tests/durchsicht/gui/w32.sh NAME` (eigenes Prüfprogramm, neun
Gruppen) und `w32.sh NAME reihen` (alle Reihen W32?TEST gegen `soll*.txt`;
von W32CTEST bleiben nur die fünf Zeilen `args*`, die von der Befehlszeile
abhängen, in 86Box ohne `fpu_softfloat` dazu letzte Stellen).

## Stufen

| Stufe | Inhalt | fertig, wenn |
|---|---|---|
| **W0 Probe** (erledigt 24.12.2026, eigener Zweig) | Fenster und flache Selektoren im Kernel, Minimal-Lader, Umschlag, rund 20 Funktionen | eigenes Testprogramm zeigt ein Fenster und nimmt Eingaben an; Kosten eines Aufrufs gegen Win16 gemessen, QEMU und 86Box |
| **W1 Kern** (fertig 25.12.2026) | PE-Lader vollständig, KERNEL32, Ausnahmen/SEH, TLS | Testprogramme für Speicher, Dateien, SEH; Absturz beendet nur das Programm |
| **W2 USER/GDI** (fertig 25.12.2026) | Nachrichten, Strukturen, Dialoge, Menüs, Ressourcen, ADVAPI32, SHELL32, COMDLG32 | **FreeCell spielbar**, MIDI JukeBox 2 startet |
| **W3 Breite** (fertig 25.12.2026, WSOCK32 sowie Listen und Bäume 26.12.2026) | CRTDLL, COMCTL32, WINMM, Drucken, Universal Thunk (`UTRegister`), WSOCK32 | **WinImage und SPlot** laufen, dazu NCSA Mosaic |
| **W4 Kür** (OLE fertig 25.12.2026, RICHED32 26.12.2026) | OLE32/OLEAUT32/OLEDLG über unser OLE 2, RICHED32 | **TechGraf** läuft; Photoshop 3.0.4 nicht geprüft |

Nach jeder Stufe lässt sich aufhören, ohne dass etwas Halbes übrig bleibt.
Mit W2 gibt es das erste vorzeigbare Ergebnis, mit W3 ist Win32s
brauchbar. **W4 würde ich erst nach W3 entscheiden**, OLE ist der größte
Einzelposten.

## Visual Basic 4.0 (32 Bit): Prüfstein für 7.x

Angeschaut 27.12.2026, nichts geändert. `SETUP.EXE` lehnt ab („not intended
to be used with your version of Windows“), auch mit der Einstellung
„Windows 95“ je Programm. Von Hand kopiert, fehlen `VB32.EXE` in OLEAUT32
die Ordinalzahlen 160, 165 und 166. Die 16-Bit-Fassung läuft
(`docs/GUI-WIN16.md` „Visual Basic 4.0“).

## Prüfsteine

| Programm | Warum | Quelle |
|---|---|---|
| FreeCell | Microsofts eigener Installationstest, nur 96 Importe | Paket 1.30c [7] |
| MIDI JukeBox 2 | klein, MCI | archive.org, `midij2_zip` |
| SPlot 3.1 | viel GDI; importiert `CreateThread` und muss mit dessen Fehlschlag leben | archive.org, `splot312_zip` |
| WinImage 2.20 | eigene 16-Bit-DLL für Win32s (vermutlich Universal Thunk), CRTDLL | archive.org, `WINIMA22_ZIP` |
| TechGraf 2.0 | verlangt Win32s laut Beschreibung, MFC und OLE 2 | archive.org, `TGRAF20_ZIP` |
| NCSA Mosaic 2.1 | bekanntester Fall, Winsock | archive.org, `NCSA_Mosaic` |
| Photoshop 3.0.4 | großer Brocken, viel Speicher [8] | nur mit eigener Lizenz |

Die ersten fünf sind auf Importe geprüft, FreeCell, MIDI JukeBox 2 (W2),
SPlot und WinImage (W3), TechGraf (W4) und Mosaic (WSOCK32) laufen. Alle haben Relokationen. Fremde Programme bleiben wie immer unter `/tmp`.

**Sollwerte**: Das echte Win32s in unserer WfW-3.11-VM im erweiterten
Modus, dazu eine Testreihe `R_W32` nach dem Muster der Win16-Reihe. Fällt
1.30c in der VM um, was für manche Emulatoren bekannt ist [9], dann 1.25a.

**Maschinen**: 86Box ist Pflicht (Segmentgrenzen, Ausnahmen). Ziel 486 mit
8–16 MB. Mit 4 MB soll FreeCell laufen, auf 2 MB wird nichts versprochen.

## Lizenz

- Eigener Code: GPL-2.0-or-later. Aus dem Paket von Microsoft lesen wir
  nur Export- und Importtabellen; es wird nichts zerlegt und nichts
  mitgeliefert.
- **Wine** passt hier besser als bei Win16, weil es selbst Win32 ist. Das
  heutige KERNEL32/USER32 taugt nicht als Ganzes, es braucht `ntdll` und
  den wineserver. Kandidaten, die nur dokumentierte Funktionen rufen, sind
  COMCTL32, CRTDLL/MSVCRT und LZ32. Bis 28.02.2002 stehen sie unter X11,
  danach unter LGPL. Übernahme wird je DLL vorgelegt, mit Nutzen und
  Herkunft.
- Nichts aus geleakten Microsoft-Quellen.

## Was 7.0 davon hat

| Teil | Nutzen für 7.0 |
|---|---|
| PE-Lader (Abschnitte, Relokationen, Importe, Ressourcen, TLS) | direkt, wenn er als eigenständiges C ohne Kernelbezug entsteht |
| KERNEL32-Teile in Ring 3 (Halde, Zeit, Zeichensätze, SEH-Kette), CRTDLL | weitgehend, sofern dort nicht gleich Wine-DLLs kommen |
| Testreihe `R_W32` und Prüfsteine | direkt |
| Tabellen für Nachrichten und Strukturen 16 ↔ 32 | als Wissen für WOW; dort läuft es andersherum (16 → 32) |
| USER32/GDI32 als Umsetzer, Umschlag, Kernelteile | kein Nutzen, 7.0 hat USER/GDI selbst in 32 Bit |

## Mit Borland C++ 4.52 übersetzt (25.12.2026)

BCC32 und TLINK32 laufen in der DOS-Box (`docs/DOSBOX.md` „DPMI 1.0“). Ein
damit gebautes Fensterprogramm (WndProc, `wsprintf`, `TextOut`; Borlands
Laufzeitbibliothek statisch) startet unter Win32s, meldet `int` mit 4 Byte
und `GetVersion()` 80AC0A03h (QEMU).

## Risiken

1. **Tempo**: Jeder Aufruf wechselt zweimal Stapel und Codebreite und
   kopiert. Gemessen in W0: beim Zeichnen 2 bis 3 %, spürbar nur bei sehr
   vielen kleinen Aufrufen. Rechnen läuft in 32 Bit ohne Umweg.
2. **Kernel-Ausnahmepfad**: Fehler dort treffen alle Programme. Die
   Win16-Testreihe muss nach W0 (erfüllt) und W1 unverändert durchlaufen.
3. **Leitlinie**: Bisher gilt „flache 32-Bit-Programme erst mit 7.0“
   (CLAUDE.md) und „32-Bit-Code nur, wo die CPU ihn erzwingt“. Win32s ist
   eine Ausnahme davon, allerdings nur in Ring 3. Der Kernel bleibt 16 Bit.
4. **Kein Ende nach oben**: Programme für Windows 95 mit Threads oder
   neuerer API gehören nicht zu Win32s, `CreateThread` meldet wie im
   Original einen Fehler. Wie es damit weitergehen könnte, steht oben unter
   „Windows-95-Programme (Win32c)“.

## Quellen

Gelesen: 1 bis 3 und das Paket 7 (Dateiversion 1.30.172). Die übrigen nur
in den Auszügen der Websuche.

1. Microsoft Q131896, General limitations under Win32s:
   https://ftp.zx.net.nz/pub/archive/ftp.microsoft.com/MISC/KB/en-us/131/896.HTM
2. Microsoft Q115080, flache Selektoren nicht ab 0:
   https://ftp.zx.net.nz/pub/archive/ftp.microsoft.com/MISC/KB/en-us/115/080.HTM
3. Microsoft Q124137, Virtual Memory and Win32s:
   https://techshelps.github.io/MSDN/KB/Source/win32sdk/q124137.htm
4. IBM, OS/2 Warp 4 README (Win32s 1.15 bis 1.25a):
   https://service5.boulder.ibm.com/pspsdocs.nsf/c7a34b35e55986f9862563cc00604815/825a745e1ba71362062563a20062ba3f
5. IBM Redbook SG24-4552 (`VW32S.SYS`):
   http://ps-2.kev009.com/basil.holloway/ALL%20PDF/sg244552.pdf
6. Microsoft Q109619, How To Share All Data in a DLL:
   https://techshelps.github.io/MSDN/KB/Source/win32sdk/q109619.htm
7. Win32s 1.30c, `PW1118.EXE`:
   https://ftp.zx.net.nz/pub/archive/ftp.microsoft.com/Softlib/MSLFILES/PW1118.EXE
8. Photoshop 3.x: https://winworldpc.com/product/ad-ps/30
9. Win32s 1.30 auf Emulatoren: https://winworldpc.com/product/win32s
10. Stichprobe Windows-95-Programme, Shareware-CD vom Juni 1997:
    http://cd.textfiles.com/ (Verzeichnis `bhawk9706`)
