# Programme der 5.x und 6.x in der 7.x (FAPI16)

Stand 31.12.2026: **fertig für Text und Fenster.** 16-Bit-Programme für AT-DOS (FX-Format, `docs/KERNEL.md`)
starten in der 7.x unverändert: aufrufen wie jedes andere Programm, aus CMD, dem Programm-Manager
oder einem anderen Programm heraus. Einzustellen ist nichts. Code: `kernel7/fapi16/`.

Win16- und OS/2-Programme gehören nicht dazu.

## Was läuft

Geprüft mit den fertigen Programmen der 6.9 (Bau vom 30.12.2026):

- **Text:** 134 Aufrufe der Werkzeuge, verglichen mit der Ausgabe unter der 6.9: 103 Zeile für Zeile gleich, der Rest
  weicht ab, weil das System ein anderes ist (Laufwerke, Treiber, Versionen) oder aus den Gründen unten. Dazu FM, MSD,
  HEXEDIT, EDIT, LESS, TASKMAN, WGET und CURL von Hand; Pipes, Umleitung, Strg+C, Semaphoren, Threads, gemeinsamer Speicher.
- **Fenster:** alle Programme der Oberfläche bis auf die unten genannten, auch Programm-Manager und Systemsteuerung der 6.9.
- `PLAY` und Medienwiedergabe mit MP3 und AAC. Die Dekoder (`*.COD`, `*.RDR`) gehören nach `C:\DOS\SYSTEM`.

Werkzeuge, die der 7.x noch fehlen, kann man also von einer 6.9 kopieren. Gibt es ein Programm auch
für die 7.x, ist das vorzuziehen: Es braucht weniger Speicher und kennt lange Namen und große Dateien.

## Was nicht geht

| Was | Warum |
|---|---|
| Registrierungs-Editor (REGEDIT) | bleibt leer, die 7.x hat noch keine Registry |
| CONHOST, GUI.EXE, REGSRV, NETBIOS und andere Dienste der 6.x | dafür hat die 7.x eigene |
| Ablage (CLIPBRD) | bis zum 30.12.2026 ein Win16-Programm; die neue Fassung ruft Funktionen, die FAPI16 noch nicht kennt |
| POPUP der 6.x | findet den Dienst NETBIOS nicht; POPUP der 7.x nehmen |
| VESA-Grafik, ReelMagic (`VW_OVER`), ANSI, DMESG, POWER, DEVLOAD, LSOF | greifen auf den Kernel oder die Treiber der 6.x zu |
| DLLs mit Daten oder Importen (`DosLoadModule`) | geladen werden nur Module aus einem Codesegment wie `*.RDR` |

Kleinere Unterschiede:

- IPC mit Namen (Schlangen, Semaphoren, gemeinsamer Speicher) reicht nur innerhalb eines Programms, nicht zu einem zweiten.
  Named Pipes gehen auch dazwischen, aber nur als Bytestrom.
- Prioritäten merkt sich FAPI16 nur. `DosSuspendThread` wirkt erst beim nächsten Aufruf des angehaltenen Threads.
- In PS und im Task-Manager heißen die Programme `FAPI16.EXE` bzw. `FAPI16W.EXE`.
- Zwischenablage: Text und Bilder, keine eigenen Formate. Kein Ziehen von Dateien, keine eigenen Mauszeiger.
- WINFILE der 6.9: Die Spalten stehen etwas schief, weil es mit der Systemschrift fester Breite rechnet.

## Aufbau

- **Kein Sonderweg im Kernel.** Der Wirt ist ein gewöhnliches Programm der 7.x in Ring 3. Es legt Code, Daten und
  weitere Segmente in seine eigene LDT (`NKVC_LDT`) und springt hinein. `fapi/exec.c` erkennt FX-Dateien am
  Kopf und startet stattdessen `FAPI16.EXE`, bei Programmen mit Fenster `FAPI16W.EXE`.
- **LDT:** Eintrag 0 Code, 1 Daten und Stapel, ab 2 `DosAllocSeg`, 511 das Gate. Ein Programm der 6.x ruft
  den Zeiger bei DS:2; der Lader trägt dort das Gate ein. `low.c` wechselt auf den 32-Bit-Stapel, `calls.c`
  setzt den Aufruf auf FAPI32 um. Zeiger werden gegen die Segmentgrenze geprüft.
- **Signale und Threads** laufen als Ausflug in das Programm (`f16_run`, `f16_back`). Sobald ein Programm mehrere Threads hat,
  ist immer nur einer im Wirt.
- **Fenster** (`gui.c`): In der 6.x spricht ein Programm über die Schlange `\QUEUES\ATGUI` mit GUI.EXE. Hier
  sitzt die Gegenseite im selben Prozess, auf eigenem Stapel, und ruft `libgui32`. Die Tabelle der Aufrufe
  entsteht aus `gui/native.txt`; eine neue Funktion dort braucht hier eine Zeile. Fensterprozeduren
  des Programms bekommen 32-Bit-Stummel, Nachrichten mit Zeigern werden in beide Richtungen umgesetzt.
- **INI-Dateien** liest und schreibt ein Programm der 6.x, wie sie sind; nur eigene Programme der 7.x setzen die Codepage um
  (`gui_ini_raw`).
- **Module** (`mod.c`): Sie rufen das Gate fest mit `CALL 0023:0000`. Der Lader trägt an diesen Stellen das eigene ein.
- **Beenden:** Verlangt ein Programm das Ende der Oberfläche (Programm-Manager der 6.9), bittet der Dienst den
  Programm-Manager der 7.x darum (`DM_END` mit 5).

## Kosten

| | |
|---|---|
| Dateien | FAPI16.EXE 45 KB, FAPI16W.EXE 240 KB, nur auf der Platte |
| Speicher je Textprogramm | rund 60 KB samt Programm |
| Speicher je Programm mit Fenster | Kalender 296 KB, dasselbe Programm für die 7.x 172 KB |
| Kernel | nichts |

Zeiten in ms, das Programm der 7.x gegen das der 6.9 (86Box):

| | 486DX/33, 8 MB | Pentium II 233 |
|---|---|---|
| zehnmal ein kleines Programm starten | 119 / 339 | 11 / 29 |
| 60 KB sortieren (SORT) | 351 / 478 | 56 / 49 |
| 60 KB durchsuchen (FIND) | 135 / 172 | 21 / 25 |
| 60 KB suchen und anzeigen | 1397 / 1463 | 331 / 303 |

Ein Start kostet auf dem 486 also rund 22 ms mehr, sonst fällt der Übergang kaum auf. Mit 4 MB laufen Textprogramme
und die Programme mit Fenster (QEMU).

## Prüfung

- `kernel7/fapi16test.py BAU ALT text|fenster` in QEMU; `ALT` ist ein Verzeichnis mit den Programmen der 6.x (`\DOS` und
  `\DEMO` von `atdos-hd.img`). `test.sh` nimmt es aus `ALT6=`. 31.12.2026: beide Teile 0 Fehler, Fenster auch auf dem 486 mit 4 MB.
- Von Hand: 27 der 29 Programme mit Fenster gestartet und angesehen; MP3 und AAC am aufgezeichneten Ton gemessen.
  Prüfprogramme der 6.x: SEMTEST, SHRTEST, NPTEST in Ordnung; IPCTEST und THRTEST bis auf die Unterschiede oben.
- 86Box (486SP3C mit 8 MB, P3B-F mit 16 MB): Textprogramme mit den Zeiten oben, Rechner, Kalender und Notizen.
- Nicht geprüft: SSH, SFTP und FTP der 6.x, Programme der 5.x, echte Hardware.
