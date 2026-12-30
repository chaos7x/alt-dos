# DOS-Box der 7.x

Stand 30.12.2026: **Stufe 1 fertig** – Textprogramme. Auftrag des Nutzers vom selben Tag; der
Schnitt in zwei Teile steht in `docs/KERNEL-7X.md` „Win16 und DOS-Box“. Code: `kernel7/box/`,
`kernel7/x86/v86.c`, `atdoscm/`.

## Was sie kann

- `COMMAND` öffnet die Eingabeaufforderung von DOS, `COMMAND /C befehl` führt einen Befehl aus.
  `.COM`, `.BAT` und `.EXE` für DOS startet CMD wie jedes andere Programm, auch aus Stapeldateien, mit
  Umleitung (`<`, `>`, `|`) und Rückgabewert.
- Umgekehrt startet COMMAND.COM auch Programme für AT-DOS (`EDIT`, `ATTRIB`, `CMD` …), ebenso mit Umleitung.
- Darin läuft dasselbe DOS wie in der 6.x: `ATDOSCM.SYS` (meldet 6.22), BOXSHELL, FreeCOM,
  `COMMAND4`, MEM, dieselbe `\DOS\MDOS\CONFIG.SYS`. 640 KB, davon 561 KB für ein Programm.
- Alle Laufwerke der 7.x, auch HPFS, NTFS, ext und Netzlaufwerke. Lange Namen sehen DOS-Programme als
  kurze: bei FAT und NTFS den echten, sonst einen aus einer Prüfsumme (`ME1F3C~1.BAT`).
- Mehrere Boxen zugleich, jede in ihrer Sitzung und mit eigenem Speicher.
- **Strg+Alt+Ende** bricht eine hängende Box ab. Sie nimmt nichts mit: der Rest läuft weiter.

**Fehlt noch:**

- Stufe 2: XMS, EMS, obere Speicherblöcke, `DOSBOX.INI`, PIF-Dateien, Drucker (INT 17h, LPT), COM-Anschlüsse,
  Datenträger direkt (INT 13h), Maus (INT 33h), `NET USE` aus der Box.
- Stufe 3: Grafik, Sound Blaster und AdLib, DPMI. Ein Programm, das in den Grafikmodus schaltet, zeigt bis dahin nichts.
- MSCDEX meldet nur, welche Laufwerke CDs sind. Alt+Ziffernblock geht nicht.

## Aufbau

`DOSBOX.EXE` ist ein gewöhnliches Programm der FAPI32 in Ring 3, je DOS-Programm eines (wie NTVDM). Der
Kernel kennt weder DOS noch BIOS noch Geräte.

| Teil | Wo | Aufgabe |
|---|---|---|
| Ausführer | `NK_VCPU` (`include/nkapi.h`), `kernel7/x86/v86.c` | führt Real-Mode-Code aus. `INT`, `IRET`, `CLI`, `STI`, `PUSHF`, `POPF` erledigt der Kernel, alles andere kommt als `NKVX_*` heraus |
| Rechner | `box/main.c`, `bios.c`, `dev.c` | BIOS, Zeitgeber, Interruptcontroller, Tastatur, Uhr, Textbild |
| Dateien | `box/files.c`, `box/dem.c` | `kernel/dem.c` der 6.x unverändert, darunter die FAPI32 statt des 16-Bit-Kernels |
| DOS | `atdoscm/` | dieselbe Datei wie in der 6.x |

Für die 8.x wird nur der Ausführer getauscht. Darum gilt:

- Speicher der Box nur über `mp()`, `M8`, `M16`, `M32` (Basis `box_mem`), Register nur über `cpu->`.
- Die Eingänge des BIOS sind `ARPL n` bei F000:4n und dahinter `IRET`. Den Befehl kennt kein Real-Mode-Programm,
  und jeder Ausführer kann ihn abfangen. Nur bei CS = F000h gilt er als Dienst.

**Zwei Threads:** Einer führt den Prozessor und bildet alles nach. Der andere schläft bis zur nächsten Taste oder
zum nächsten Takt und holt den ersten mit `cpu->kick` heraus. Gerechnet wird nur im ersten, deshalb gibt es keine
Sperren. Wartet das Programm in INT 16h auf eine Taste und hat keiner den Takt umgebogen, schläft auch der Wecker.

**Tastatur:** `NKC_RAW` liefert je Taste das Zeichen und den Tastencode samt Loslassen. Daraus entstehen INT 9
mit Port 60h und der Puffer des BIOS.

**Bild:** Das Programm schreibt nach B8000h, die Box vergleicht mit dem zuletzt Gezeigten und gibt geänderte
Zeilen an die Konsole. Am Ende steht die Ausgabe wie bei anderen Programmen über der Eingabezeile von CMD.

**Programme für AT-DOS aus der Box** (INT E0h, AH = 35h): `ATDOSCM` erkennt beim Laden ein 32-Bit-Programm (ELF)
und gibt Pfad, Befehlszeile, Verzeichnis und die drei Standardhandles weiter. Die Box gibt den Bildschirm frei,
startet es, wartet und übernimmt danach das Bild der Sitzung (`NK_CON_READ`). In der 6.x antwortet niemand
auf den Aufruf, dort bleibt es beim Fehler 0Bh.

## Kosten

- **Speicher:** eine offene Box mit `COMMAND` belegt 228 KB (in der 6.x rund 660 KB): die 640 KB bekommt sie erst,
  wenn ein Programm sie anfasst. `DOSBOX.EXE` hat 49 KB, der Kernel 2 KB mehr in `ATDOS.SYS`. Ohne Box kostet sie nichts.
- **Leerlauf:** am Prompt von COMMAND 0,5 % des Wirts in QEMU, an CMD 0,4 %.
- **Dateien** (`tools/dosbench.asm`, 86Box 486DX/33, 8 MB, IDE), Zeiten in s:

| | 7.x | 6.9 |
|---|---|---|
| 4 MB schreiben / lesen in 32-KB-Blöcken | 2,4 / 0,1 | 5,0 / 4,6 |
| 1 MB lesen in 512-Byte-Blöcken | 0,7 | 3,2 |
| 2000-mal Stelle setzen und 64 Byte lesen | 1,3 | 23,2 |
| 200 Dateien anlegen (4 KB) | 15,2 | 13,0 |
| 200 Dateien öffnen und lesen | 7,5 | 6,4 |
| 1000-mal Attribut abfragen | 0,5 | 1,8 |
| 200 Dateien löschen | 1,0 | 0,9 |

## Prüfung

`kernel7/boxtest.py` (in `test.sh`) startet `COMMAND`, MEM, Stapeldateien, GW-BASIC, `COMMAND4` und die
Prüfprogramme der 6.x (`tests/durchsicht/box/dostest.asm`, `apps/boxtest.asm`), leitet Ein- und Ausgabe um, ruft
Programme für AT-DOS aus der Box, benutzt lange Namen, bricht ein hängendes Programm ab und lässt zwei Boxen
nebeneinander laufen. `-mess` misst dazu Speicher, Leerlauf und Dateizugriffe.

- QEMU: 486 mit 4 MB, 486 mit 8 MB, UEFI mit 128 MB – ohne Fehler.
- 86Box: 486SP3C (486DX/33, 8 MB) und P3B-F (Pentium II, 8 MB): DOSTEST, DOSBENCH, MEM, BOXTEST.
- Fallen: `X:\CONFIG.SYS` des Startlaufwerks gibt es in der Box absichtlich nicht (`cfg_redirect` in
  `atdoscm/file.c`). `COMMAND < datei` braucht CR LF am Zeilenende, `ECHO … > datei` schreibt nur LF.
