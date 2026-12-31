# GUI und Win16 in zwei Prozessen (6.9)

Als Versuch 6.99 auf eigenem Zweig gebaut und gemessen, seit 29.12.2026 in
der 6.9, **ausgeschaltet** (Entscheidung des Nutzers nach den Messungen:
„Ja, eingebaut, aber ausgeschaltet“). Rahmen des Versuchs:
`docs/FAHRPLAN.md` „Versuchsversion 6.99“.

## Einschalten

**Je Programm** wie bei Windows NT (Wunsch des Nutzers, 29.12.2026): im
Programm-Manager Alt+Eingabe, Haken „In getrenntem Speicherbereich“. Der
Haken steht in der Registry unter
`HKEY_LOCAL_MACHINE\SOFTWARE\AT-DOS\Separate-Process` (Wert `NAME.EXE`,
DWORD 1) und gilt für das Programm dieses Namens, gleich, wie es startet.
Bei Dateien, die sicher kein Win16-Programm sind, ist er grau.
Bei FAPI-Programmen ist er grau und gesetzt (Wunsch des Nutzers,
30.12.2026), weil sie immer im eigenen Speicher laufen; das ist nur
Anzeige und kommt nicht in die Registry. Beim Verlassen der Befehlszeile
stellt der Dialog beide Haken auf das neue Programm um. QEMU.

**Für alle**: `SET WIN16PROC=1` in CONFIG.SYS oder vor `GUI`;
`SET WIN16PROC=0` schaltet auch die Haken ab.

In `GUI.LOG` steht „Win16 in eigenem Prozess“, im Task-Manager und in PS
erscheint `W16PROC.EXE`, sobald das erste getrennte Programm startet.

Getrennte und nicht getrennte Programme laufen nebeneinander, auch mit
Zwischenablage, DDE und OLE untereinander. Unterschied zu NT: dort bekommt
jedes angehakte Programm einen eigenen Prozess, hier teilen sich **alle
angehakten einen** zweiten. Hängt eines davon, warten die anderen
angehakten mit; Oberfläche und Programme ohne Haken laufen weiter. Eine DLL,
die mehrere Programme benutzen, läuft dort, wo das erste sie geladen hat.
Beides kommt davon, dass alle Win16-Programme wie unter Windows 3.1
denselben Speicher sehen (OLE, DDE und die Zwischenablage reichen Zeiger
und Handles weiter).

## Was getrennt ist

Der Schnitt liegt zwischen den **Win16-Programmen** (mit ihren DLLs) und
den **Diensten**, die sie rufen. Das weicht vom ersten Vorschlag ab, die
`WIN16.DLL` selbst in den zweiten Prozess zu legen: KERNEL, USER und GDI
greifen überall auf dieselben Tabellen zu, ein Schnitt dazwischen hieße,
jeden Zeiger in jeder Nachricht umzurechnen.

| Prozess | Inhalt |
|---|---|
| `GUI.EXE` (G) | Fenster, Zeichnen, eigene Programme, `WIN16.DLL` (Lader, KERNEL, USER, GDI, INT 21h) |
| `W16PROC.EXE` (W) | der Code aller Win16-Programme und ihrer DLLs, wie bei NT gemeinsam in einem Prozess |

Beide haben eine eigene LDT mit **denselben Selektornummern**; Zeiger
gelten also auf beiden Seiten, nichts wird kopiert. W bekommt einen
Deskriptor erst, wenn ein Programm ihn benutzt (#GP -> `x_put`).

- In G sind die Codesegmente der Programme nur lesbare Daten. Springt die
  Oberfläche hinein (RETF aus einer Funktion, Aufruf einer Fensterprozedur),
  meldet die CPU #GP, der Kernel liest den Sprung (`x_dec`) und geht nach W.
- In W zeigen die Codesegmente der Oberfläche auf ein 64-KB-Segment voller
  `CDh`: jeder Aufruf wird INT CDh, und die Funktion läuft in G an derselben
  Adresse auf dem Stapel des Programms.
- Daten der Oberfläche (ihr DGROUP) sieht W nur lesbar. Liest ein Programm
  Tabellen in einem Codesegment der Oberfläche (OLE-Objekte, Word 6), zeigt
  der Kernel dort das echte Segment, nur lesbar (`x_view`).
- **Übergang ohne Taskwechsel**: G läuft selbst mit der LDT von W weiter.
  Erst wenn ein Programm länger als zwei Takte rechnet, ohne etwas zu rufen,
  übernimmt der zweite Prozess die Register, und die Oberfläche kehrt in
  ihre Hauptschleife zurück (`x_tick`, `x_main`). Andere Win16-Programme
  warten solange, wie unter Windows 3.1 und im gemeinsamen WOW von NT; die
  Oberfläche und die FX-Programme laufen.
- **Kurzer Weg** `x_fast` (start.asm): Aufruf und Rückkehr ohne C-Code. Er
  hängt nur am Gate von #GP, solange es W16PROC gibt.

Quellen: `kernel/w16proc.c`, `x_fast` in `kernel/start.asm`, `gui/split.c`,
`apps/task_w16proc.c`, Aufruf `SEG_SPLIT` (`include/fapi_abi.h`).

- **Heimat je Modul** (`w->ingui`, `xw_dx`): Codesegmente nicht getrennter
  Programme bleiben in G ausführbar. W sieht sie als Füllung, ein Aufruf
  geht also von selbst zurück nach G; umgekehrt führt der Sprung in ein
  getrenntes Modul nach W.
- **Vorrang**: W läuft in der untersten Klasse, kommt aber spätestens nach
  80 ms dran (`sched_in`). Sonst nähme ein hängendes Programm bei jedem
  Wechsel zwischen GUI und FX-Programm eine ganze Zeitscheibe.

## Was es bringt

| Fall | ein Prozess | zwei Prozesse |
|---|---|---|
| Win16-Programm in Endlosschleife | Oberfläche steht, nur der Text-Taskmanager hilft | Oberfläche läuft, Task-Manager zeigt „Keine Rückmeldung“ und beendet das Programm |
| Haken eines Programms, während ein anderes rechnet | steht mit | läuft |
| Schutzverletzung im Programm | Meldung, Programm endet | ebenso |
| Programm schreibt in die Daten der Oberfläche | möglich | Schutzverletzung, nur das Programm endet |
| `W16PROC.EXE` abgeschossen | – | das laufende Win16-Programm endet, die Oberfläche läuft weiter |

## Messung

86Box, 32 MB, Matrox Millennium II, 640 × 480 mit 256 Farben, Office 4.3c.
Zeit je Vorgang in ms, „ein Prozess“ ist der Stand von `main` (6.9). Die Zeit
kommt aus dem Taktzähler des Emulators, nicht aus AT-DOS.

**Word 6** (ein Prozess / zwei Prozesse)

| Vorgang | 486 DX-33 | DX4-100 | Pentium 133 | Pentium II 233 |
|---|---|---|---|---|
| Erster Start | 8695 / 8748 | 3865 / 3822 | 1955 / 1943 | 1128 / 1118 |
| Zweiter Start | 4825 / 4906 | 1584 / 1629 | 1160 / 1171 | 627 / 646 |
| Start mit Datei | 7061 / 7233 | 2379 / 2406 | 1691 / 1702 | 936 / 953 |
| Bild ab | 549 / 557 | 181 / 204 | 141 / 138 | 78 / 87 |
| Bild auf | 257 / 285 | 92 / 105 | 67 / 71 | 30 / 35 |
| Pfeil ab | 81 / 100 | 28 / 40 | 22 / 25 | 14 / 17 |
| Pfeil rechts | 59 / 78 | 24 / 32 | 15 / 19 | 7,5 / 11 |
| Zeichen tippen | 137 / 160 | 46 / 52 | 34 / 36 | 18 / 21 |
| Fenster neu zeichnen | 277 / 348 | 104 / 122 | 62 / 86 | 36 / 47 |

**Excel 5** (ein Prozess / zwei Prozesse)

| Vorgang | 486 DX-33 | DX4-100 | Pentium 133 | Pentium II 233 |
|---|---|---|---|---|
| Erster Start | 10566 / 10619 | 3576 / 3630 | 2635 / 2606 | 1481 / 1485 |
| Zweiter Start | 3131 / 3436 | 1027 / 1123 | 732 / 798 | 374 / 413 |
| Start mit Datei | 8953 / 9457 | 3048 / 3232 | 2250 / 2347 | 1259 / 1323 |
| Bild ab | 57 / 86 | 21 / 27 | 10 / 18 | 10 / 17 |
| Bild auf | 48 / 73 | 15 / 28 | 10 / 12 | 2,8 / 6,4 |
| Pfeil ab | 32 / 47 | 12 / 15 | 8,0 / 11 | 5,2 / 6,3 |
| Pfeil rechts | 44 / 64 | 16 / 17 | 8,8 / 12 | 4,9 / 6,8 |
| Zeichen tippen | 16 / 29 | 8,6 / 10 | 3,3 / 7,3 | 1,7 / 2,8 |
| Fenster neu zeichnen | 171 / 272 | 63 / 89 | 39 / 59 | 24 / 34 |

Kosten je Aufruf auf dem 486 DX-33 (`XW_TEST T`, µs):

| | ein Prozess | zwei Prozesse |
|---|---|---|
| GetTickCount | 28 | 46 |
| lstrlen | 8 | 28 |
| GetWindowWord | 4 | 24 |
| SendMessage (mit Rückruf) | 24 | 62 |
| PeekMessage | 124 | 146 |
| SetPixel | 82 | 100 |
| TextOut | 476 | 544 |

Ein Übergang hin und zurück kostet also rund 20 µs (660 Takte); der erste
Entwurf mit Taskwechsel lag bei 240 µs, der C-Weg ohne Taskwechsel bei 70.

Speicher (Word 6 geladen, 32 MB, QEMU): mit Trennung 120 KB mehr (64 KB
Füllung, 44 KB LDT und Taskbereich, 10 KB `W16PROC.EXE`), ausgeschaltet
7 KB mehr Kernel.

## Vergleich mit Windows NT 3.51

Wunsch des Nutzers (29.12.2026): dieselben Programme auf denselben
Maschinen unter Windows NT 3.51 Workstation deutsch (Build 1057, Win16 in
der gemeinsamen WOW-VDM, Matrox-Treiber 2.31). 86Box, 32 MB, Millennium II,
640 × 480 mit 256 Farben, Office 4.3c. NT lässt ein Programm, das nur
nachfragt, schlafen; deshalb misst das Messprogramm hier auf beiden
Systemen bis zur letzten Änderung im Bildspeicher statt bis zur Ruhe. Die
Werte für AT-DOS weichen daher etwas von denen oben ab. Je ein Lauf.

ms je Vorgang: ein Prozess / zwei Prozesse / NT 3.51

**Word 6**

| Vorgang | DX4-100 | Pentium 133 | Pentium II 233 |
|---|---|---|---|
| Erster Start | 2662 / 2661 / 904 | 1958 / 1938 / 702 | 1123 / 1127 / 448 |
| Zweiter Start | 1582 / 1627 / 636 | 1149 / 1173 / 487 | 644 / 644 / 269 |
| Start mit Datei | 2371 / 2402 / 942 | 1697 / 1715 / 700 | 963 / 961 / 397 |
| Bild ab | 178 / 187 / 108 | 125 / 132 / 77 | 66 / 71 / 38 |
| Bild auf | 107 / 83 / 56 | 66 / 66 / 39 | 29 / 33 / 21 |
| Pfeil ab | 27 / 33 / 22 | 20 / 24 / 15 | 19 / 20 / 7,9 |
| Pfeil rechts | 20 / 28 / 14 | 16 / 18 / 9,0 | 20 / 19 / 4,9 |
| Zeichen tippen | 44 / 48 / 46 | 31 / 35 / 28 | 19 / 31 / 15 |
| Fenster neu zeichnen | 95 / 119 / 70 | 64 / 84 / 52 | 34 / 44 / – |

**Excel 5**

| Vorgang | DX4-100 | Pentium 133 | Pentium II 233 |
|---|---|---|---|
| Erster Start | 3597 / 3614 / 1774 | 2633 / 2641 / 1379 | 1497 / 1502 / 796 |
| Zweiter Start | 1026 / 1136 / 648 | 749 / 804 / 488 | 418 / 439 / 271 |
| Start mit Datei | 3067 / 3218 / 1401 | 2247 / 2368 / 978 | 1280 / 1345 / 570 |
| Bild ab | 20 / 26 / 16 | 15 / 20 / 11 | 8,3 / 11 / 5,8 |
| Bild auf | 17 / 23 / 14 | 13 / 16 / 9,7 | 6,8 / 9,3 / 5,2 |
| Pfeil ab | 11 / 15 / 9,2 | 8,8 / 11 / 6,6 | 5,5 / 6,7 / 3,4 |
| Pfeil rechts | 14 / 19 / 12 | 10 / 13 / 7,7 | 6,4 / 8,2 / 3,7 |
| Zeichen tippen | 4,4 / 6,0 / 4,2 | 3,1 / 5,2 / 2,9 | 1,7 / 2,6 / 1,6 |
| Fenster neu zeichnen | 62 / – / 50 | 42 / 62 / 36 | 27 / 39 / 19 |

Das Menü fehlt in der Tabelle: es blieb beim zweiten Mal offen, der Wert
sagt nichts.

- NT 3.51 ist bei fast allem schneller, auch als AT-DOS **ohne** Trennung:
  Programmstart rund 1,5- bis 3-mal, Rollen und Neuzeichnen rund 1,2- bis
  2-mal, auf dem Pentium II beim Pfeil in Word bis 4-mal. Tippen liegt
  meist nahe beieinander.
- Der Abstand kommt also nicht von der Trennung, sondern aus Lader und
  Zeichenweg von AT-DOS. Dort ist mehr zu holen als am Übergang.
- **Nicht ganz gleiche Bedingungen beim Start**: auf der AT-DOS-Platte lagen
  die 37 Schriften von Office und die eigenen, auf der NT-Platte nur die
  rund 16 von NT. Ein Teil des Abstands beim Programmstart kann daher vom
  Einlesen der Schriften kommen; getrennt gemessen ist das hier nicht.
- **Vorbehalt**: 86Box rechnet weder Cache- noch TLB-Verluste in die Takte
  ein. NT wechselt für USER und GDI zwischen Prozessen (CSRSS) und hat mehr
  Code; auf echter Hardware dürfte es ungünstiger dastehen als hier.
  Ebenso kostet die Trennung von AT-DOS dort vermutlich etwas mehr.
- Speicher mit 32 MB, Word 6 mit Dokument geladen: NT meldet 14.796 KB
  frei (ohne Word 18.528 KB), AT-DOS mit Trennung 24.272 KB. Beide Systeme
  zählen ihren Dateicache anders, die Zahl ist nur ein Anhalt.

## Grenzen

- Ein zweiter Prozess für alle angehakten Programme, nicht einer je
  Programm (oben „Einschalten“).
- Der Haken wirkt beim Start. Läuft das Programm schon, folgt jede weitere
  Instanz der ersten.
- Win32s-Programme laufen weiter in G.
- Ein Programm kann jede Adresse im Code der Oberfläche anspringen, nicht
  nur die Exporte. Gegen Fehler schützt die Trennung, gegen Absicht nicht.
- Eigene Segmente der Oberfläche außerhalb ihres DGROUP (`seg_new`) sind für
  Programme beschreibbar.
- Ruft ein Programm die FAPI direkt, läuft der Aufruf im Namen von G.
- Beim Herunterfahren gilt ein hängendes Programm nach 5 s als „Nein“.
- Die Füllung ließe sich mit einer einzigen Seite bauen (60 KB weniger).

## Prüfung

- Win16-Testreihe (15 Reihen, QEMU): mit und ohne Trennung zeilengleich mit
  `main`, die Trennung auch unter Stress (Frist beim ersten Takt). Gemischt
  (nur ein Partner getrennt): R_USER mit R_CLS2, OLE-Kunde und -Server.
- 20 weitere Programme in QEMU mit und ohne Trennung punktgleich:
  PowerPoint 4, Query, Formel-Editor, WordArt, ClipArt Gallery,
  Organisationsdiagramm, MSInfo, ODBC, MPlayer, Kartei, Reversi,
  Minesweeper, Paintbrush, Ablage, Objekt-Manager u. a.
- Hängendes getrenntes Programm: Kartei ohne Haken startet und nimmt Text an.
  Ebenso in 86Box auf einem 386DX/40 mit 8 MB ohne 387 (`EMU387.SYS`).
- Zwischenablage zwischen Kartei und Ablage in beiden Richtungen (je nur eine
  getrennt); Setup-CD mit acht Disketten eingerichtet und gestartet (QEMU).
- Word 6 und Excel 5 in 86Box auf 486 DX-33, DX4-100, Pentium 133 und
  Pentium II 233 mit der ganzen Messreihe.
- `gui/demo/xw_test.c` -> `XW_TEST.EXE` auf `build/w16ref.img`: `T` Zeit je
  Aufruf, `L` langes Rechnen, `H` Endlosschleife, `K` Haken und Endlosschleife,
  `S` Senden, `F` Schutzverletzung; Ergebnis in `C:\XW_TEST.LOG`.

## Lehren

- WinExec springt direkt in das neue Programm. Überschreitet dieses die
  Frist, rechnet nicht das Programm, das die Hauptschleife zuletzt
  gestartet hat (`task_run`).
- Rechnet ein Programm in W, darf die Hauptschleife nicht schlafen: mit
  `DosSleep(10)` je Runde brauchte ein Pfeil in Word 0,8 statt 0,1 s.
- Rückrufe auf dem Stapel der Oberfläche brauchen dort solange Schreibrecht,
  sonst scheitert das IRET im Kernel.
