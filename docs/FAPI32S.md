<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# FAPI32s: Programme der 7.x auf der 6.x

Entschieden am 31.12.2026 für die **6.10**: Was Win32s für Windows 3.1 war,
gibt es auch für die eigene API. FAPI32-Programme der 7.x (ELF, 32 Bit) starten
unverändert auf der 6.10. Nur 6.x (386), nicht `5.x`.

Stand 31.12.2026: **Textprogramme laufen** (Stufe F1). Fensterprogramme sind
als Stufe F2 der nächste Schritt, bis dahin lehnt der Wirt sie mit einer
Meldung ab.

## Worauf die Schicht sitzt

Ein FAPI32-Programm bringt seine Bibliothek mit (`libfapi32.a`, fest gelinkt).
`DosOpen` & Co. sind also schon im Programm, nach außen ruft es nur die
**native API** der 7.x: `INT C0h`, Nummer in EAX, Argumente in EBX, ECX, EDX,
ESI, EDI, Ergebnis in EAX, negativ = `NK_E_*`. „Unverändert“ heißt deshalb:
diese Aufrufe nachbilden und auf die FAPI der 6.x umsetzen. Eine Schicht auf
Höhe der `Dos*`-Namen genügt nicht.

## Ablauf

1. `kernel/progkind.c` erkennt ELF (32 Bit, i386, feste Adresse) als `PK_ELF`.
   `start_elf` (kernel.c) startet dafür `\DOS\SYSTEM\FAPI32S.EXE`, ein
   gewöhnliches FX-Programm, und hinterlegt den Pfad des ELF (`fx_setpath`).
   Name und Argumente bleiben die des Programms: PS zeigt `SORT.EXE`.
2. Der Wirt (`apps/task_fapi32s.c`) holt den Pfad mit `DosGetModName(0)`, legt mit
   `SEG_W32WIN` ein flaches Fenster von 32 MB an und lädt die Teile an ihre
   Adressen (ab 400000h). Belegt wird nur, was gebraucht wird.
3. `INT C0h` gibt es in der 6.x nicht, die CPU meldet #GP. Der Kernel übergibt
   ihn wie bei Win32s dem Handler aus `SEG_XCPTHND`; `apps/f32thk.asm` wechselt
   auf den Stapel des Wirts, `nk()` antwortet, `IRETD` macht hinter dem Befehl
   weiter.

Im Kernel kostet das rund 100 Byte. Ohne solches Programm ist nichts geladen.

## Speicher des Programms

| Bereich | Inhalt |
|---|---|
| 0–64 KB | frei, fängt Nullzeiger |
| ab 400000h | Programm; Code schreibgeschützt |
| dahinter | `NK_MEM_ALLOC`, bis 40 Stücke |
| oberstes 1 MB | Stapel, wächst bei Bedarf |

## Was geht

| Bereich | Aufrufe |
|---|---|
| Dateien | OPEN, READ, WRITE, CLOSE, READDIR, FILEINFO, SETINFO, REMOVE, RENAME, SYNC, VOLINFO, VOLSET, DISKINFO, PIPE, DUP |
| Konsole | READ, WRITE, CON_INFO, CON_SET, CON_DRAW, CON_READ, KEYRATE, Strg+C (`NKO_BREAK`) |
| Programme | PROC_START, PROC_KILL, PROC_INFO, PROC_NEXT, PROC_OPEN, FILTER, EXIT |
| Speicher | MEM_ALLOC, MEM_FREE, MEM_PROTECT |
| Warten, Zeit | WAIT, CREATE, SIGNAL, RESET, YIELD, CLOCK, SETTIME, SYSINFO, SHUTDOWN |

- Namen sind in der 7.x UTF-8, der Wirt setzt nach CP437 um.
- Befehlszeilen für gestartete Programme: 127 Zeichen, Umgebung 1 KB (Grenzen
  der 6.x).
- Mehrere Programme teilen sich den Code des Wirts, nicht den eigenen.

## Was abgelehnt wird

| Was | Antwort |
|---|---|
| Linux-ELF, dynamisch gelinkt, 64 Bit | „Kein FAPI32-Programm.“ bzw. „Kein FAPI-Programm.“ |
| Fensterprogramme (Abschnitt `.atdos`) | „Dieses Programm braucht die Oberfläche von AT-DOS 7.“, Ende 255 |
| Laufwerke und Platten roh (`NKF_VOLUME`) | `NK_E_DENIED`: FORMAT, CHKDSK, FDISK nimmt man von der 6.x |
| Ton, Netz, Dienste, Threads, DOS-Box, Zufallszahlen des Kernels | `NK_E_NOTFOUND` oder `NK_E_NOCALL` |

Zeiger des Programms prüft jede Kopie (`f_in`, `f_out`): ein falscher ergibt
`NK_E_PTR` wie in der 7.x. Stürzt das Programm ab, nennt der Wirt Ausnahme und
Adresse und endet mit 255.

## 386 genügt

Die Programme der 7.x sind für den 486 übersetzt. Der einzige Befehl, den der
386 nicht kennt, ist `BSWAP`; der Wirt rechnet ihn bei #UD nach. Gleitkomma
braucht einen Koprozessor, mit `EMU387.SYS` ungeprüft.

## Kosten

`FAPI32S.EXE` ist 18 KB groß (Diskette 8). Im Speicher: 18 KB Code, einmal für
alle, dazu je Programm bis 31 KB Daten und das Programm selbst. SLEEP der 7.x
belegt so 57 KB, SLEEP der 6.x 11 KB.

86Box, Datei mit 3000 Zeilen (66 KB), in Sekunden:

| | 386DX/40, 4 MB: 6.x | 7.x | Pentium II/233: 6.x | 7.x |
|---|---|---|---|---|
| `SORT` | 5,4 | 6,7 | 0,25 | 0,33 |
| `FIND /C` | 0,64 | 0,76 | 0,04 | 0,08 |
| `TYPE` in `FIND` | 0,76 | 0,99 | 0,05 | 0,08 |
| leerer Aufruf | | 0,19 ms | | 0,01 ms |

## Geprüft

- QEMU, 386DX/40 mit 4 MB und Pentium II (P3B-F) in 86Box, mit den fertigen
  Programmen aus dem Abbild der 7.x (Stand a71e9c00). SORT, FIND und CMD mit
  einer Stapeldatei geben auf allen dreien dasselbe aus wie die der 6.x.
- Nur in QEMU: FC, TREE, ATTRIB, XCOPY, MOVE, DELTREE, LABEL, CHOICE und PS mit
  gleicher Ausgabe; MORE, LESS, EDIT, CMD, TASKMAN und TOP mit Tasten.
- Grenzfälle: `tests/fapi32s/f32test.c` (falsche Zeiger, Speicher, Stapel,
  BSWAP, x87, Warten, Abstürze), 20 von 20 auf allen drei Maschinen.
- Nicht dabei: 386SX mit 2 MB, echte Hardware, Netzlaufwerke.

## Folge für die 7.x

Nummern, Argumente, Strukturen und Fehlerwerte der Aufrufe oben gelten ab der
6.10 als festgeschrieben, dazu der Einsprung (`args`, `env`, `env_len` auf dem
Stapel), die Ladeadresse ab 400000h und die Kennung `.atdos`. Der Wirt schreibt
sie in `apps/f32.h` ab. Neues in der 7.x bekommt neue Nummern oder hängt hinten
an. Programme, die Neues brauchen, müssen mit `NK_E_NOCALL` rechnen.

## Stufe F2: Fenster

In der 7.x steckt die Oberfläche (Menüs, Knöpfe, Dialoge) ebenfalls im Programm.
Nach außen spricht es nur mit dem Anzeigedienst `DISPLAY`: Sätze wie „fülle“,
„schreibe Text“, „zeige Bild“ und zurück Maus, Tasten, „zeichne neu“
(`kernel7/include/display.h`). Der Wirt spielt diesen Dienst: Je Fenster des
Programms ein Fenster der 6.x, die Sätze werden zu Zeichenaufrufen der GUI. Die
Programme müssen dafür nicht geändert werden, `display.h` würde ebenso
festgeschrieben wie die Aufrufe oben.
