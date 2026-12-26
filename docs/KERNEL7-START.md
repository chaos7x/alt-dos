<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Erster Startversuch des 7.x-Kernels

Stand 26.12.2026, Aufträge des Nutzers („Erster Startversuch der 7.x“,
danach „Threads und Scheduler“). Der erste 7.0-Code: ein kleiner
32-Bit-Kernel, der startet, Schutz und Speicher einrichtet, Text ausgibt
und Threads nach Vorrang laufen lässt. Er liegt auf
einem eigenen Zweig unter `kernel7/`; `main`, `build.sh` und der
16-Bit-Kernel sind unberührt.

**Es ist ein Versuch, keine Zusage für den endgültigen Aufbau.** Noch
nicht vorhanden: Prozesse, Programme, Kernelaufrufe, Treiber, Dateisysteme,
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
   Uhr; danach geht der Startcode an die Speicherverwaltung, der Thread
   „Kernel“ beginnt, und der Startweg selbst wird zum Leerlauf.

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
| `kmem.c` | kleine Kernelobjekte: ein Vorrat je Größe |
| `sched.c`, `timer.c`, `wait.c` | Threads, Zeitgeber, Warten (`include/sched.h`) |
| `selftest.c`, `testsched.c`, `test.sh` | Prüfungen |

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

## Threads und Scheduler

Umgesetzt nach `docs/KERNEL-7X.md` („RAM und Prozessorlast“, „Vorrang für
den Ton“, „Was Wine vom Kernel braucht“). Verfahren nach allgemein
bekannten Vorbildern, eigener Code.

- **Auswahl:** 32 Prioritäten, je eine Warteschlange, dazu eine Bitmaske.
  Es läuft immer der höchste bereite Thread; Auswählen kostet bei jeder
  Zahl von Threads gleich viel. 0 ist der Leerlauf, 1–15 normal, 16–31
  Echtzeit.
- **Verdrängung auch im Kernel**, am Ende jedes Interrupts. Ausgenommen
  sind nur Abschnitte mit gesperrten Interrupts und zwischen
  `preempt_disable`/`preempt_enable`.
- **Zeitscheibe 20 ms**, nur solange gleich hohe Threads zugleich rechnen
  wollen. Sonst gibt es keinen Takt.
- **Echtzeit mit Bremse:** höchstens 80 ms Rechenzeit je 100 ms, danach
  zählt der Thread bis zum Ende des Abschnitts als normal.
- **Warten auf 1 bis 64 Objekte**, „eines“ oder „alle zugleich“, mit
  Frist: Ereignis (bleibend oder für einen), Zähler, Mutex, Ende eines
  Threads. Geweckt wird nur, wer auch bekommt, worauf er wartete, der
  höchste zuerst. Mutexe sind schachtelbar, melden einen verwaisten
  Besitzer, und wer einen hält, erbt den Rang des höchsten Wartenden.
- **Uhr:** Der 8254 steht nur auf dem nächsten Termin. Er zählt nach dem
  Interrupt weiter, daher bleibt die Zeit auch dann genau, wenn der
  Interrupt warten musste. Sein Zähler reicht 54,9 ms weit: Im Leerlauf
  kommen deshalb 20 Interrupts je Sekunde. Weniger geht erst mit einem
  anderen Zeitgeber (APIC, ab Pentium).
- **Stapel** je Thread 4 KB in einem eigenen Fenster ab F0000000h, unter
  jedem eine nicht abgebildete Seite. Ein Überlauf meldet Thread und
  Stelle. Höchstens 4.096 Threads, Tabellen entstehen bei Bedarf.
- **Textausgabe wartet nie:** Interrupts sind nur für das Schattenbild
  gesperrt; das langsame Kopieren auf die Karte ist unterbrechbar.

Bewusst noch offen: niedrige Threads bekommen nichts, solange ein höherer
normaler dauernd rechnet (NT hebt sie von Zeit zu Zeit an); der Zeitgeber
führt eine geordnete Liste, die bei Tausenden Terminen zu langsam würde;
Rechenzeit je Thread wird nur für Echtzeit gezählt; FPU-Register,
Adressraum und FS-Basis kommen mit dem ersten Prozess; alles läuft auf
einem Prozessor.

## Kosten

Gemessen am 26.12.2026, Angaben des Kernels selbst:

| | 486, 32 MB | Pentium II, 256 MB |
|---|---|---|
| `ATDOS.SYS` auf der Diskette | 35,3 KB | ebenso |
| Code und Konstanten (davon 6 KB Prüfungen) | 20 KB | 20 KB |
| Daten samt den beiden ersten Seitentabellen (davon 4 KB Prüfungen) | 24 KB | 24 KB |
| Startstapel (Leerlauf) und Schutzseite | 8 KB | 8 KB |
| weitere Seitentabellen | 28 KB | 4 KB |
| Belegungsliste der Seiten (1 Bit je Seite) | 4 KB | 8 KB |
| ein Thread (Stapel, Stapeltabelle, Verwaltung) | 12 KB | 12 KB |
| **zusammen belegt** | **96 KB** | **76 KB** |

- **Scheduler, Zeitgeber, Warten und kleine Objekte** zusammen: 4,3 KB
  Code.
- **Jeder weitere Thread:** 4.232 Byte. Der Stapel war im Dauerlauf bis
  564 Byte gefüllt.
- **Seitentabellen:** ab dem Pentium mit 4-MB-Seiten, auf dem 486 kostet
  jedes MB RAM 1 KB.
- **Startcode** (4 KB) wird nach dem Start freigegeben.
- **Leerlauf:** `HLT`; QEMU (486, 32 MB) brauchte dabei rund 0,4 % einer
  CPU des Wirts (0,08 s in 20 s, mit Statuszeile je Sekunde).

Tempo, gemessen in 86Box:

| | i486DX/33 | Pentium II/233 |
|---|---|---|
| Wechsel zwischen zwei Threads (`thread_yield`) | 10,6 µs | 0,8 µs |
| Wecken und selbst warten | 26 µs | 2,3 µs |
| Mutex ohne Streit, nehmen und geben | 5,6 µs | 0,55 µs |
| Thread anlegen | 41 µs | 3 µs |
| Schlafender läuft wieder, während ein anderer im Kernel rechnet | 86 µs, längstens 88 | 38 µs, längstens 43 |

Der kurze Weg für freie Mutexe und die eingebetteten Interruptsperren
haben die Mutexzeit auf dem 486 halbiert (vorher 11,5 µs).

## Prüfung

**QEMU** (`kernel7/test.sh`, 16 Prüfungen, 0 Fehler): 486 mit 2 und 32 MB,
Pentium 64 MB, Pentium II mit 256 MB und 3 GB, q35, Diskette und Platte;
jede freie Seite beschrieben und nachgeprüft; Nullzeiger, Schreiben in den
Kernelcode, ungültiger Befehl, Stapelüberlauf und INT3 enden wie
vorgesehen.

`TEST=SCHED` (486 mit 2 und 32 MB, Pentium II mit 256 MB; dazu 86Box)
prüft in elf Schritten: kleine Objekte, Vorrang, Zeitscheiben (90 %
gleich verteilt), Schlafen, Uhr gegen die CMOS-Uhr, Verdrängung im Kernel,
Prioritätsvererbung, Warten auf eines oder alle, Bremse (19 % bleiben den
anderen), 600 Threads samt Rückgabe des Speichers und 3 s Dauerlauf mit
zwölf Threads.

**86Box:**

| Maschine | Ergebnis |
|---|---|
| 486SP3C, i486DX/33, 32 MB, Millennium II, Diskette (Maschine des Nutzers, ohne seine SCSI-Platten) | startet; Thread-Prüfung ohne Fehler, Uhr −0,4 ms in 5 s; Stapelüberlauf im Thread wird gemeldet. Speicherprüfung und Schreibschutz mit dem ersten Stand (c403d65) |
| P3B-F, Pentium II/233, 256 MB, S3 Trio3D/2X, IDE-Platte | startet; Thread-Prüfung ohne Fehler, Uhr +0,4 und +3,4 ms in 5 s |
| ASUS 386, 386DX/40, 4 MB | hält wie gewollt mit der Meldung, dass ein 486 nötig ist (c403d65) |

Nur in 86Box aufgefallen: Legt die CPU `CS` auf den Stapel, steht in der
oberen Hälfte Zufall (QEMU legt 0 ab). Segmentwerte aus dem Rahmen immer
auf 16 Bit kürzen.

Beim Bau der Threads gefunden: Die 486-Prüfung im Lader lässt das
NT-Flag gesetzt. Mit Threadwechseln im Interrupt führte das zu
Ausnahme 10 beim `IRET`; `x86/entry.asm` setzt die Flags jetzt zurück.

Nicht geprüft: Proxmox/KVM, AHA-/NCR-SCSI als Startplatte, ein 486 ohne
FPU, ein BIOS ohne E820h.

## Nächste Schritte (Vorschlag)

1. Erster **Prozess in Ring 3** mit eigenem Adressraum und einem
   Kernelaufruf; Handles auf die Objekte aus `wait.c`.
2. UEFI-Lader mit demselben Übergabeblock (OVMF, Proxmox).
3. Tastatur und ein Plattentreiber, dann das erste Programm von Platte.
