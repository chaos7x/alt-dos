# DOS-Box der 7.x

Stand 30.12.2026: **Stufe 1 und 2 fertig** – Textprogramme mit Speicher über 640 KB, Maus und Anschlüssen. Auftrag des Nutzers vom selben Tag; der
Schnitt in zwei Teile steht in `docs/KERNEL-7X.md` „Win16 und DOS-Box“. Code: `kernel7/box/`,
`kernel7/x86/v86.c`, `atdoscm/`.

## Was sie kann

- `COMMAND` öffnet die Eingabeaufforderung von DOS, `COMMAND /C befehl` führt einen Befehl aus.
  `.COM`, `.BAT` und `.EXE` für DOS startet CMD wie jedes andere Programm, auch aus Stapeldateien, mit
  Umleitung (`<`, `>`, `|`) und Rückgabewert.
- Umgekehrt startet COMMAND.COM auch Programme für AT-DOS (`EDIT`, `ATTRIB`, `CMD` …), ebenso mit Umleitung.
- Darin läuft dasselbe DOS wie in der 6.x: `ATDOSCM.SYS` (meldet 6.22), BOXSHELL, FreeCOM,
  `COMMAND4`, MEM, dieselbe `\DOS\MDOS\CONFIG.SYS`. 640 KB, davon 615 KB für ein Programm.
- XMS 3.0 mit HMA (DOS liegt dort) und oberen Speicherblöcken, EMS 4.0 mit Rahmen bei E000h, je 2 MB; mehr oder weniger
  über `DOSBOX.INI`, `SET BOXINI=…` oder eine PIF-Datei. CMD startet PIF-Dateien, der PIF-Editor (`PIFEDIT`) legt sie an.
- Maus über INT 33h samt Rückruf und Rad, auch der Weg über das BIOS (INT 15h C2h).
- Drucken und Senden: `LPT1`–`LPT3` und `COM1`–`COM4`, über DOS, INT 17h und 14h und über die Ports.
- Im Fenster der Oberfläche: Programm-Manager und Datei-Manager starten DOS-Programme wie andere Textprogramme; in der
  Hauptgruppe liegt „DOS-Eingabe“.
- Alle Laufwerke der 7.x, auch HPFS, NTFS, ext und Netzlaufwerke. Lange Namen sehen DOS-Programme als
  kurze: bei FAT und NTFS den echten, sonst einen aus einer Prüfsumme (`ME1F3C~1.BAT`).
- Mehrere Boxen zugleich, jede in ihrer Sitzung und mit eigenem Speicher.
- **Strg+Alt+Ende** bricht eine hängende Box ab. Sie nimmt nichts mit: der Rest läuft weiter.

**Fehlt noch:**

- Stufe 3: Grafik, Sound Blaster und AdLib, DPMI. Ein Programm, das in den Grafikmodus schaltet, zeigt bis dahin nichts.
- Aus der `DOSBOX.INI`: `DOS_KERNEL=`/`DOS_IMAGE=` (andere DOS-Abbilder), `HW_TIMER=`, DPMI. Aus PIF-Dateien: Fenster oder
  Vollbild, Titel, Fragezeichen als Parameter.
- Die Maus im Fenster gehört dem Fenster (Markieren), das Programm sieht sie nur in der Sitzung im ganzen Bild.
- Serielle Anschlüsse nur in Senderichtung, wie in der 6.x. Datenträger direkt (INT 13h) meldet nur, welche
  Diskettenlaufwerke es gibt.
- MSCDEX meldet nur, welche Laufwerke CDs sind. Alt+Ziffernblock geht nicht.

## Aufbau

`DOSBOX.EXE` ist ein gewöhnliches Programm der FAPI32 in Ring 3, je DOS-Programm eines (wie NTVDM). Der
Kernel kennt weder DOS noch BIOS noch Geräte.

| Teil | Wo | Aufgabe |
|---|---|---|
| Ausführer | `NK_VCPU` (`include/nkapi.h`), `kernel7/x86/v86.c` | führt Real-Mode-Code aus. `INT`, `IRET`, `CLI`, `STI`, `PUSHF`, `POPF` erledigt der Kernel, alles andere kommt als `NKVX_*` heraus |
| Rechner | `box/main.c`, `bios.c`, `dev.c` | BIOS, Zeitgeber, Interruptcontroller, Tastatur, Uhr, Textbild |
| Dateien | `box/files.c`, `box/dem.c` | `kernel/dem.c` der 6.x unverändert, darunter die FAPI32 statt des 16-Bit-Kernels |
| Speicher | `box/mem.c` | XMS, HMA, A20, obere Blöcke; dazu, woraus das EMS-Modul schöpft |
| Module | `box/vdd.c`, `module.h`, `vems.c`, `vmouse.c`, `vcom.c` | die Box-Module der 6.x (`drivers/vems.c`, `vmouse.c`, `vcom.c`), mitübersetzt statt nachgeladen |
| Einstellungen | `box/ini.c` | was vor dem Start des DOS feststeht: `RMSIZE=`, EMS ohne Rahmen. Den Rest liest BOXSHELL |
| DOS | `atdoscm/` | dieselbe Datei wie in der 6.x |

Für die 8.x wird nur der Ausführer getauscht. Darum gilt:

- Speicher der Box nur über `mp()`, `M8`, `M16`, `M32` (Basis `box_mem`), Register nur über `cpu->`.
- Die Eingänge des BIOS sind `ARPL n` bei F000:4n und dahinter `IRET`. Den Befehl kennt kein Real-Mode-Programm,
  und jeder Ausführer kann ihn abfangen. Nur bei CS = F000h gilt er als Dienst.

**Speicher über 640 KB:** Der Bereich A0000h–10FFFFh besteht aus Fenstern (`NKVC_MAP`). Die Box holt gewöhnlichen Speicher und
blendet Seiten davon an einer Adresse des Real Mode ein: EMS-Seiten in den Rahmen, die HMA bei offener A20, bei geschlossener
den Anfang des Speichers. Umblenden kopiert nichts, Seiten entstehen beim ersten Zugriff. XMS-Blöcke liegen im Adressraum von
`DOSBOX.EXE`, sichtbar sind sie nur durch Kopieren (INT 15h/XMS 0Bh).

**Module der 6.x:** `include/vdd.h` kennt mit `VDD_FLAT` den flachen Speicher, sonst ist nichts geändert. Eine Korrektur dort
gilt für beide Linien. `drivers/vmouse.c` hat dafür an sieben Stellen `short` statt `int`; der 16-Bit-Bau ist bytegleich.

**Drucker:** Das Modul schreibt Byte für Byte, die Box sammelt bis zum nächsten Takt.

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

- **Speicher:** eine offene Box mit `COMMAND` belegt 352 KB (in der 6.x rund 660 KB; Stufe 1: 228 KB). Dazugekommen sind
  die HMA mit dem DOS darin, die oberen Blöcke und die Module. Alles andere bekommt sie erst, wenn ein Programm es
  anfasst: 2 MB XMS kosten nichts, solange keiner sie füllt. Mit 4 MB RAM bleiben neben einer Box 1.240 KB frei.
  `DOSBOX.EXE` hat 68 KB, der Kernel 1 KB mehr in `ATDOS.SYS`. Ohne Box kostet sie nichts.
- **Leerlauf:** am Prompt von COMMAND 0,3 % des Wirts in QEMU, an CMD ebenso.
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
nebeneinander laufen. Für Stufe 2 dazu `tests/box/`: `memtest.asm` (XMS, HMA, A20, UMB, EMS bis 57h), `moutest.asm` (Lage, Tasten,
Rückruf), `ports.asm` (LPT, COM) und `boxini.asm` mit `BOXINI=` und `boxini.pif`. `-mess` misst dazu Speicher, Leerlauf und Dateizugriffe.

- QEMU: 486 mit 4 MB, 486 mit 8 MB, UEFI mit 128 MB – ohne Fehler.
- 86Box: 486SP3C (486DX/33, 8 MB) und P3B-F (Pentium II, 8 MB): DOSTEST, DOSBENCH, MEM, BOXTEST,
  für Stufe 2 MEMTEST, PORTS mit Textdrucker, BOXINI.PIF und MOUTEST mit PS/2-Maus.
- Fallen: `X:\CONFIG.SYS` des Startlaufwerks gibt es in der Box absichtlich nicht (`cfg_redirect` in
  `atdoscm/file.c`). `COMMAND < datei` braucht CR LF am Zeilenende, `ECHO … > datei` schreibt nur LF.
