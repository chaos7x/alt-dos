# DOS-Box der 7.x

Stand 30.12.2026: **Stufe 1 bis 3 fertig** – Programme mit Text und VGA-Grafik, Sound Blaster und AdLib, Speicher über 640 KB, Maus und Anschlüssen, dazu Programme für den Protected Mode (DPMI), etwa DOOM. Auftrag des Nutzers vom selben Tag; der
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
- Grafik wie auf einer VGA mit 256 KB: CGA 4 und 6, EGA 0Dh, 0Eh und 10h, VGA 11h, 12h und 13h samt Mode X, Bildseiten und
  weichem Rollen, Schrift und Punkte über INT 10h, Mauszeiger von INT 33h. Aus einem Fenster heraus nimmt ein solches Programm
  den ganzen Schirm; Alt+Esc wechselt, am Ende ist es wieder im Fenster.
- Ton über das Modul der 6.x (`drivers/vsb.c`): Sound Blaster 16 bei 220h (IRQ 5 oder 7, DMA 1 und 5, auch SB 2.0 und Pro), MPU-401
  bei 330h, AdLib/OPL3 bei 388h, dazu der Lautsprecher. `BLASTER=` ist gesetzt. Digitaler Ton geht mit jeder Karte, die die
  7.x kennt, AdLib und MIDI nur, wenn die Karte einen OPL bzw. MPU-401 hat. Die Box spielt im Hintergrund weiter.
- DPMI 0.9 für 16- und 32-Bit-Programme: DOS/4GW, DJGPP (CWSDPMI wird nicht gebraucht), Borland. INT 21h geht aus dem Protected
  Mode mit Zeigern in den eigenen Speicher, auch über 64 KB. Den Speicher begrenzt `DPMI_MEMORY_LIMIT=` (0 = kein DPMI).
- Drucken und Senden: `LPT1`–`LPT3` und `COM1`–`COM4`, über DOS, INT 17h und 14h und über die Ports.
- Im Fenster der Oberfläche: Programm-Manager und Datei-Manager starten DOS-Programme wie andere Textprogramme; in der
  Hauptgruppe liegt „DOS-Eingabe“.
- Alle Laufwerke der 7.x, auch HPFS, NTFS, ext und Netzlaufwerke. Lange Namen sehen DOS-Programme als
  kurze: bei FAT und NTFS den echten, sonst einen aus einer Prüfsumme (`ME1F3C~1.BAT`).
- Mehrere Boxen zugleich, jede in ihrer Sitzung und mit eigenem Speicher.
- **Strg+Alt+Ende** bricht eine hängende Box ab. Sie nimmt nichts mit: der Rest läuft weiter.

**Fehlt noch:**

- Aus DPMI 1.0: erweiterte Ausnahmerahmen (0210h–0213h), 0508h, 0509h; außerdem VCPI.
  Auslagern kann die 7.x nicht: was ein Programm zusagt, muss als RAM da sein (DOOM läuft mit 16 MB, Liquid War braucht 32).
- Ton: der EMU8000 der AWE, Aufnahme (liefert Stille), AdLib ohne OPL auf der Karte.
- SVGA (VESA), geteilter Schirm (Line Compare) unter UEFI und neben der Oberfläche, eigene Zeichensätze, 43/50 Zeilen und
  weitere Bildseiten im Textmodus.
- Aus der `DOSBOX.INI`: `DOS_KERNEL=`/`DOS_IMAGE=` (andere DOS-Abbilder), `HW_TIMER=`. Aus PIF-Dateien: Fenster oder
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
| Grafik | `box/vga.c`, `insn.c`, `bios10.c` | VGA mit vier Ebenen, Befehle an A0000h nachbilden, INT 10h in Grafik |
| Ton | `box/vsb.c`, `snd.c` | Modul der 6.x, darunter `NK_SOUND` statt der Karte |
| Speicher | `box/mem.c` | XMS, HMA, A20, obere Blöcke; dazu, woraus das EMS-Modul schöpft |
| Module | `box/vdd.c`, `module.h`, `vems.c`, `vmouse.c`, `vcom.c` | die Box-Module der 6.x (`drivers/vems.c`, `vmouse.c`, `vcom.c`), mitübersetzt statt nachgeladen |
| Einstellungen | `box/ini.c` | was vor dem Start des DOS feststeht: `RMSIZE=`, EMS ohne Rahmen. Den Rest liest BOXSHELL |
| DPMI | `box/dpmi.c`, `dosx.c` | der Wirt: Selektoren, Speicher, Wechsel, Ausnahmen, Rückrufe; `dosx.c` übersetzt INT 21h |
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

**Grafik:** Die VGA steckt ganz in `box/vga.c`, der Kernel kennt nur fertige Bilder.

- Trifft jeder Zugriff genau ein Byte einer Ebene (13h, Mode X mit einer Ebene in der Maske), zeigt A0000h direkt auf den
  Speicher dahinter: volles Tempo, nichts hält an. Rechnet die VGA dabei etwas um (Bitmaske, mehrere Ebenen, Schreibarten),
  ist der Bereich ein Fenster der Quelle 2 von `NKVC_MAP`: der Zugriff kommt als `NKVX_PAGE` heraus, und `insn.c` bildet den Befehl nach,
  Wiederholungen (`REP STOS`, `REP MOVS`) in einem Zug. Dateien, die DOS direkt nach A0000h liest, gehen denselben Weg.
- Gezeigt wird mit `NK_CON_IMAGE`. Steht die Karte im Textmodus, bekommt sie die Register des Programms und die geänderten
  Stücke der Ebenen; so stimmen auch verbogene Modi. Sonst (UEFI, Oberfläche im Grafikmodus) gibt die Box 8-Bit-Punkte
  mit Palette, der Kernel vergrößert sie auf 4:3.
- Speicher für Ebenen und Vergleich entsteht mit dem Grafikmodus und verschwindet mit dem Textmodus.

**Ton:** Das Modul bildet DSP, Mischer und DMA nach und holt alle 10 ms die fälligen Werte aus dem Speicher der Box; solange es
spielt, wacht die Box so oft auf. Am Ende eines Blocks meldet es den IRQ nach der Uhr. Die Werte gehen in einen
kurzen Strom des Mischers im Kernel (gut 65 ms Verzögerung). Den OPL beschreibt `NKSO_FM`; lesen kann man ihn nicht, darum rechnet
`snd.c` Status und Zeitgeber selbst, daran erkennen ihn die Spiele. Für den Lautsprecher gibt es `NKSO_SPEAKER`:
einen Dauerton, der mit dem Handle endet, also auch, wenn die Box abbricht.

**DPMI:** Der Wirt läuft wie bei NTVDM in Ring 3, das Programm auch, beide im selben Adressraum. Der Kernel kennt nur `pm` in
`struct nk_vcpu` und Deskriptoren (`NKVC_LDT`, nur Code und Daten für Ring 3); jede Ausnahme kommt zur Box.

- Ein Wechsel ist immer derselbe: der ganze Stand der einen Seite kommt nach `host.c[]`, die andere läuft bis zu einem Stummel in
  F000h (ARPL im Real Mode, HLT im Protected Mode), dann geht es zurück. Bis acht Ebenen.
- **CLI und POPF:** In Ring 3 lassen POPF und IRET das Interruptflag still stehen. Nach CLI läuft das Programm deshalb im
  Einzelschritt, bis die Sperre endet. Endet sie mit STI oder mit dem Interrupt selbst (fast immer), merkt sich der Kernel die Stelle
  und lässt sie danach frei laufen; ohne das kam DOOM auf dem 486 vor lauter Einzelschritten nicht vom Fleck. Bleibt ein Programm trotzdem gesperrt, hebt die Box das nach 20 ms auf.
- **Zeitgeber:** Verpasste Takte werden nachgeholt, aber erst, wenn der Handler ganz zurück ist (Stummel `DP_TRET`). Handler
  erlauben Interrupts gleich nach dem EOI; ohne das stapelten sich die Takte ineinander und DOOM blieb beim Start stehen.
  Dauert ein Handler länger als 1 ms, bekommt das Programm vor dem nächsten nachgeholten Takt ebenso viel Zeit.
- **Interrupts im Protected Mode:** Jeder Handler beginnt gesperrt wie bei einem Interrupt-Gate und kehrt über `DP_TRET` zurück; dort
  gehen Interrupts wieder an. Auch INT n an einen Handler des Programms sperrt (wie in der 6.x): DOS/4GW verträgt mitten im
  Eintritt keinen Interrupt. Die 20 ms zählen für jede Sperre neu, in einem laufenden Handler sind es 200 ms.
  Beginnt ein Handler auf dem Stapel des Wirts, bleiben dort 896 Byte frei (`HSLVL`), auch wenn er längst auf einem
  eigenen läuft. Diese Fehler zeigten sich nur auf langsamen Rechnern und mit Ton; in QEMU stellt man sie mit
  `-cpu 486 -icount shift=6` oder `7` und einer SB16 nach.
- **ESP und 16-Bit-Stapel:** IRET stellt auf einen 16-Bit-Stapel nur SP wieder her, die obere Hälfte bliebe die des Kernels.
  DJGPP-Programme rechnen damit. Der Kernel geht dann über das Segment `SEL_FIX` zurück (`esp_fix`).
- INT 31h 0800h (Karte einblenden) gibt es nicht, darum auch kein linearer Bildspeicher.

**Tempo der Ebenen:** Mode-X-Spiele wählen je Bildspalte eine andere Ebene. Damit nicht jedes OUT zur Box geht, trägt sie in
`nk_vcpu.bank` ein, welcher Wert an welchem Port welchen Speicher zeigt; der Kernel schaltet dann selbst um. Er
weiß dabei nichts von einer VGA. Hält ein Zugriff doch an, bildet `insn.c` gleich die folgenden Befehle der Schleife mit nach
(`insn_ahead`).

**Programme für AT-DOS aus der Box** (INT E0h, AH = 35h): `ATDOSCM` erkennt beim Laden ein 32-Bit-Programm (ELF)
und gibt Pfad, Befehlszeile, Verzeichnis und die drei Standardhandles weiter. Die Box gibt den Bildschirm frei,
startet es, wartet und übernimmt danach das Bild der Sitzung (`NK_CON_READ`). In der 6.x antwortet niemand
auf den Aufruf, dort bleibt es beim Fehler 0Bh.

## Kosten

- **Speicher:** eine offene Box mit `COMMAND` belegt 352 KB (in der 6.x rund 660 KB; Stufe 1: 228 KB). Dazugekommen sind
  die HMA mit dem DOS darin, die oberen Blöcke und die Module. Alles andere bekommt sie erst, wenn ein Programm es
  anfasst: 2 MB XMS kosten nichts, solange keiner sie füllt. Mit 4 MB RAM bleiben neben einer Box 1.240 KB frei.
  Im Modus 13h kommen 64 KB dazu, im Modus 12h 256 KB, die Größe des Bildspeichers.
  Ein DPMI-Programm kostet zusätzlich 28 KB für den Wirt, dazu das, was es selbst anfordert.
  `DOSBOX.EXE` hat 68 KB, der Kernel 1 KB mehr in `ATDOS.SYS`. Ohne Box kostet sie nichts.
- **DOOM** (`-timedemo demo1`, P3B-F mit Pentium II, 16 MB): 24 Bilder je Sekunde (7242 realtics für 5026 Bilder), vor
  dem Umschalten der Ebenen im Kernel 15.
- **Leerlauf:** am Prompt von COMMAND 0,3 % des Wirts in QEMU, an CMD ebenso.
- **Grafik** (`tests/box/gfxmess.asm`, 86Box mit Matrox Millennium II), Bilder je Sekunde:

| | 486DX/33 | Pentium II |
|---|---|---|
| 13h, ganze Bilder füllen | 470 | 3.570 |
| 12h, ganze Bilder in alle Ebenen füllen | 43 | 355 |
| 12h, einzelne Zugriffe mit Bitmaske (jeder hält an) | 11.400 | 122.000 |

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
Rückruf), `ports.asm` (LPT, COM) und `boxini.asm` mit `BOXINI=` und `boxini.pif`. Für die Grafik `boxgfx.asm` (fünf Modi,
geprüft an der Zahl der Farben im Bild) und `gfxmess.asm` (Tempo). `kernel7/soundtest.py` nimmt
dazu auf, was `sndtest.asm` spielt, und prüft Tonhöhe, Länge und Lücken. Für DPMI läuft `tests/durchsicht/box/dpmitest.asm` mit 16 und 32 Bit. `-mess` misst dazu Speicher, Leerlauf und Dateizugriffe.

- QEMU: 486 mit 4 MB, 486 mit 8 MB, UEFI mit 128 MB – ohne Fehler.
- 86Box: 486SP3C (486DX/33, 8 MB) und P3B-F (Pentium II, 8 MB): DOSTEST, DOSBENCH, MEM, BOXTEST,
  BOXGFX mit Matrox Millennium II im Textmodus (486, 4 MB) und aus dem Programm-Manager (P3B-F), zwei freie Spiele (486, 4 MB),
  SNDTEST mit Sound Blaster 16 (486) und ES1371 (P3B-F),
  für Stufe 2 MEMTEST, PORTS mit Textdrucker, BOXINI.PIF und MOUTEST mit PS/2-Maus.
- DPMI (30.12.2026): DPMITEST; DOOM 1.9 Shareware mit und ohne Ton in QEMU (486, auch gebremst) und in 86Box (486SP3C mit
  Sound Blaster 16, P3B-F, je 16 MB); dazu in QEMU Liquid War, Dungeons of Noudar, QTetris und Vertigo (DJGPP).
  MirMagic, Wing und Bolitare brauchen eine VESA-Auflösung und laufen noch nicht.
- Fallen: `X:\CONFIG.SYS` des Startlaufwerks gibt es in der Box absichtlich nicht (`cfg_redirect` in
  `atdoscm/file.c`). `COMMAND < datei` braucht CR LF am Zeilenende, `ECHO … > datei` schreibt nur LF.
