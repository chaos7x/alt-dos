<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Erster Startversuch des 7.x-Kernels

Stand 26.12.2026, Auftrag des Nutzers („Erster Startversuch der 7.x“).
Der erste 7.0-Code: ein kleiner 32-Bit-Kernel, der startet, Schutz und
Speicher einrichtet, Text ausgibt und im Leerlauf wartet. Er liegt auf
einem eigenen Zweig unter `kernel7/`; `main`, `build.sh` und der
16-Bit-Kernel sind unberührt.

**Es ist ein Versuch, keine Zusage für den endgültigen Aufbau.** Noch
nicht vorhanden: Tasks, Prozesse, Kernelaufrufe, Treiber, Dateisysteme,
Tastatur, UEFI-Start.

## Bauen und prüfen

    tools/setup-32.sh --cross && . ~/.atdos32-env
    kernel7/build.sh          # build/k7/atdos7-fd.img und atdos7-hd.img
    kernel7/test.sh           # Prüfreihe in QEMU
    qemu-system-i386 -cpu 486 -m 32 -fda build/k7/atdos7-fd.img

`build.sh` nimmt eine Befehlszeile für den Kernel entgegen, z. B.
`kernel7/build.sh TEST=MEM` (Prüfungen in `selftest.c`). Jeder Bau läuft
durch `tools/cpucheck.py`: kein Befehl, den der 486 nicht kennt.

## Entscheidungen dieses Versuchs

Alles Vorschläge, die der Versuch benutzt; festgelegt hat der Nutzer
bisher nur den 486 als Mindestrechner und die Regeln zu RAM und
Prozessorlast.

| Punkt | Gewählt | Grund |
|---|---|---|
| Compiler | GCC (`i486-elf`, ELF), Assembler NASM | für 7.x ist ELF mit GNU-Kette vorgesehen (`docs/FAHRPLAN.md`); Watcom bleibt bei der 6.x |
| Start | BIOS zuerst | 486 und P3B-F starten nur so; UEFI bekommt einen eigenen Lader mit demselben Übergabeblock |
| Bootsektoren | unverändert die der 6.x | `ATDOS.SYS` liegt weiter als Datei auf FAT, SYS und SETUP könnten sie so lassen |
| Kernel linear | ab 2 GB (80000000h) | wie der Alias der 6.x und wie NT; unten 2 GB für Prozesse und Boxen |
| RAM | bis 1.792 MB direkt abgebildet, mehr bleibt ungenutzt | kein Umweg über Fenster; darüber ist Platz für Geräte |
| Interrupts | IRQ 0–15 auf 30h–3Fh | 20h–2Fh bleiben frei, auch `INT 2Eh` (`docs/KERNEL-7X.md`) |

Die Lage 2 oder 3 GB war in `docs/SPEICHERKARTE.md` offen. Sie steht an
drei Stellen (`KBASE` in `kernel.ld`, `x86/hal_x86.h`, `x86/entry.asm`) und
lässt sich ändern, solange es keine Programme gibt.

## Ablauf

1. `boot/boot.asm` bzw. `hdboot.asm` laden `ATDOS.SYS` nach 1000:0000.
2. `loader.asm` (16 Bit) am Anfang der Datei: prüft auf einen 486 (sonst
   Meldung und Halt), stellt 80×25 ein, holt die Speicherkarte (E820h,
   ersatzweise E801h/88h, mit der Korrektur für alte Award-BIOS aus der
   6.x), öffnet A20 und misst nach, geht in den Protected Mode, kopiert
   den ELF-Kernel ab 1 MB und füllt den Übergabeblock.
3. `x86/entry.asm`: Paging an, Sprung nach oben.
4. `main.c`: Block prüfen, Bild, Prozessor, Speicher, Seitentabellen,
   Uhr; danach geht der Startcode an die Speicherverwaltung.

Der **Übergabeblock** (`include/bootinfo.h`) ist der aus
`docs/KERNEL-7X.md` („Anregungen aus Impossible OS“, Punkt 3): Kennung,
Version, Größe, Prüfsumme, dann Speicherkarte, Bild, Startlaufwerk und
Befehlszeile. Neues nur hinten.

## Aufteilung

| Datei | Inhalt |
|---|---|
| `loader.asm` | BIOS-Startlader |
| `include/hal.h` | Grenze der HAL: alles, was Prozessor und Rechner kennt |
| `x86/` | HAL für x86: Einsprung, Ausnahmen, Seitentabellen, 8259A, 8254 |
| `main.c`, `cons.c`, `print.c`, `pmem.c` | Startweg, Textbild, Ausgabe, Seitenverwaltung; kein Portzugriff |
| `selftest.c`, `test.sh` | Prüfungen |

Ausnahme von der Grenze: `memcpy`/`memset` in `print.c` enthalten
x86-Befehle.

**Schutz von Anfang an:** Kernelcode und Konstanten sind auch für den
Kernel nur lesbar (CR0.WP, ab dem 486), Adresse 0 ist nicht abgebildet,
unter dem Stapel liegt eine Schutzseite. Läuft der Stapel über, meldet das
ein eigener Task mit eigenem Stapel, statt dass der Rechner neu startet.

**Für die 6.x verwertbar:** Ausgabe über ein Schattenbild, das nur
geänderte Zeilen schreibt und nie aus dem Bildspeicher liest, A20 über vier
Wege mit Nachmessen und Frist, Prüfung von Port E9h vor dem ersten
Schreiben. Übernommen ist davon noch nichts.

## Kosten

Gemessen am 26.12.2026, Angaben des Kernels selbst:

| | 486, 32 MB | Pentium II, 256 MB |
|---|---|---|
| `ATDOS.SYS` auf der Diskette | 23,0 KB | ebenso |
| Code und Konstanten | 8 KB | 8 KB |
| Daten samt den beiden ersten Seitentabellen | 20 KB | 20 KB |
| Stapel und Schutzseite | 8 KB | 8 KB |
| weitere Seitentabellen | 28 KB | 4 KB |
| Belegungsliste der Seiten (1 Bit je Seite) | 4 KB | 8 KB |
| **zusammen belegt** | **68 KB** | **48 KB** |

- **Seitentabellen:** ab dem Pentium mit 4-MB-Seiten, auf dem 486 kostet
  jedes MB RAM 1 KB.
- **Startcode** (4 KB) wird nach dem Start freigegeben.
- **Leerlauf:** `HLT`; QEMU (486, 32 MB) brauchte dabei rund 0,2 % einer
  CPU des Wirts (0,04 s in 20 s).

Der Zeitgeber läuft mit 18,2 Interrupts je Sekunde, langsamer kann der
8254 nicht. „Nur auf den nächsten Termin“ kommt mit dem Scheduler; ganz
ohne regelmäßigen Takt geht es nur mit einem anderen Zeitgeber (APIC, ab
Pentium).

## Prüfung

**QEMU** (`kernel7/test.sh`, 13 Prüfungen, 0 Fehler): 486 mit 2 und 32 MB,
Pentium 64 MB, Pentium II mit 256 MB und 3 GB, q35, Diskette und Platte;
jede freie Seite beschrieben und nachgeprüft; Nullzeiger, Schreiben in den
Kernelcode, ungültiger Befehl, Stapelüberlauf und INT3 enden wie
vorgesehen.

**86Box:**

| Maschine | Ergebnis |
|---|---|
| 486SP3C, i486DX/33, 32 MB, Millennium II, Diskette (Maschine des Nutzers, ohne seine SCSI-Platten) | startet; Speicherprüfung ohne Fehler, Schreibschutz und Stapelüberlauf werden gemeldet |
| P3B-F, Pentium II/233, 256 MB, S3 Trio3D/2X, IDE-Platte | startet |
| ASUS 386, 386DX/40, 4 MB | hält wie gewollt mit der Meldung, dass ein 486 nötig ist |

Nur in 86Box aufgefallen: Legt die CPU `CS` auf den Stapel, steht in der
oberen Hälfte Zufall (QEMU legt 0 ab). Segmentwerte aus dem Rahmen immer
auf 16 Bit kürzen.

Nicht geprüft: Proxmox/KVM, AHA-/NCR-SCSI als Startplatte, ein 486 ohne
FPU, ein BIOS ohne E820h.

## Nächste Schritte (Vorschlag)

1. Kernel-Speicher für kleine Objekte, dann **Threads und Scheduler**
   (Bitmaske je Priorität, im Kernel verdrängbar) – darauf baut alles auf.
2. Erster Prozess in Ring 3 mit eigenem Adressraum und einem Kernelaufruf.
3. UEFI-Lader mit demselben Übergabeblock (OVMF, Proxmox).
