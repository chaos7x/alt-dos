# Entwicklungsumgebung für AT-DOS 7.0 (32 Bit)

Stand 26.12.2026. Werkzeuge; der erste 7.0-Code (`kernel7/`) steht in
`docs/KERNEL7-START.md`. Der 16-Bit-Bau
(`./build.sh`, Abschnitt „Bauen und testen“ in CLAUDE.md) bleibt davon
unberührt: das Skript legt nur neue Dateien außerhalb des Repositorys an
(`~/at32`, `~/.atdos32-env`) und nutzt dasselbe `~/watcom`.

Jede Cloud-Sitzung startet frisch, deshalb ein Skript statt einer Liste:

    tools/setup-32.sh            # Grundausstattung, ~3 min
    tools/setup-32.sh --all      # dazu GCC für den 486 und 86Box, ~35 min
    tools/setup-32.sh --cross    # dazu nur GCC für den 486, ~22 min (4 Kerne)
    tools/setup-32.sh --cross-elf # nur GCC für den Kernel, ohne apt (so baut die CI), ~12 min
    tools/setup-32.sh --check    # nur Rauchtests
    . ~/.atdos32-env             # WATCOM, INCLUDE, PATH

Am Ende laufen Rauchtests in einem Wegwerfverzeichnis: je Compiler ein
Objekt, ein Win32-PE, ein Multiboot-Kern aus GCC, den QEMU startet und
der „AT32“ auf Port E9h schreibt.

## Was und warum

| Werkzeug | Herkunft | Wofür |
|---|---|---|
| Open Watcom 2.0 (`wcc386`, `wlink`) | Snapshot wie CI | 32-Bit-Kernel mit derselben Aufrufkonvention und denselben Headern wie 16 Bit; wlink schreibt PE, LE, raw |
| GCC 14.2 + binutils 2.44, Ziel `i486-elf` | Quelltext (ftp.gnu.org), `--cross` | freistehender 32-Bit-Kernel, Treiber, native Programme (ELF) |
| dieselben, Ziel `i486-w64-mingw32` (nur C) | Quelltext, `--cross`; Kopfdateien aus apt (mingw-w64) | eigene Win32-DLLs (PE) für den 486 |
| `tools/cpucheck.py` | Repository | meldet Befehle, die die Ziel-CPU nicht kennt |
| MinGW-w64 (`i686-w64-mingw32-gcc`) | apt | Win32-PE-Testprogramme für den PE-Lader und Win32s/Win32 (GUI-WIN16.md), Wine-DLLs |
| `gcc -m32` | apt (gcc-multilib) | Hilfswerkzeuge und Tests auf dem Entwicklungsrechner |
| NASM, mtools, dosfstools | apt | wie 16 Bit |
| QEMU + OVMF | apt | Schnelltest; OVMF für den späteren UEFI-Start (7.0) |
| Bochs mit Debugger | apt | Einzelschritt, VME/PVI, `port_e9_hack` (siehe CLAUDE.md: `BIOS-bochs-legacy`) |
| gdb-multiarch | apt | an QEMU (`-s -S`) bzw. Bochs-gdbstub |
| grub-mkrescue, xorriso | apt | nur als Werkzeug für Multiboot-Testabbilder; GRUB-Code kommt nicht ins Projekt (GPLv3) |
| 86Box | Quelltext, `--86box` | echte Testmaschinen (86box/*.cfg); ROMs nur für P3B-F, 486SP3, 486SP3C, asus386, arb1374 |
| pefile, Pillow | apt | PE-Dateien prüfen, Bildschirmabzüge |

Compiler für den 7.0-Kernel: der erste Startversuch (26.12.2026,
`docs/KERNEL7-START.md`) nimmt GCC (`i486-elf`), vom Nutzer noch nicht
bestätigt (15.11.2026: beides einrichten, Wahl beim ersten Kernel-Code). Für
Watcom spricht die gemeinsame Konvention mit dem 16-Bit-Code, für GCC
das Wine-Erbe und der Crosscompiler-Weg ohne Linux-Annahmen.

## Zielprozessor

Entscheidung des Nutzers (24.12.2026): AT-DOS 7.x braucht mindestens einen
486, und das gilt auch für den Compiler. Kein Befehl, den der 486 nicht
kennt, darf ungeprüft in Kernel, Treiber oder den eigenen Win32-Kern
geraten.

**Umsetzung:**

| Teil | Übersetzt für |
|---|---|
| Kernel, Treiber, Subsysteme, KERNEL32/USER32/GDI32 | `-march=i486` |
| große DLLs aus Wine | getrennt, `-march=pentium2` (kein SSE, damit auch kein SSE2) |
| 6.x | unverändert Open Watcom `-3` |

### Die Kette (gebaut und geprüft 24.12.2026)

`tools/setup-32.sh --cross` baut zwei Compiler aus denselben Quellen, beide
mit `--with-arch=i486`. Die Vorgabe gilt damit auch für die mitgebaute
`libgcc`, aus der GCC zum Beispiel jede 64-Bit-Division holt.

| Compiler | Für | `libgcc` |
|---|---|---|
| `i486-elf-gcc` | Kernel, Treiber, Subsysteme, native Programme | 40.623 Befehle, nichts Neueres als 486 |
| `i486-w64-mingw32-gcc` | KERNEL32/USER32/GDI32 und andere eigene DLLs | 247.331 Befehle, ebenso |

Zum Vergleich die fertigen Compiler aus apt: MinGW (`i686-w64-mingw32`) und
`gcc -m32` sind für den Pentium Pro vorbelegt, ihre `libgcc` enthält über
1.000 `CMOV`. Sie taugen nur für Testprogramme und Werkzeuge.

- **Ausnahme CPU-Erkennung:** `cpuinfo.o` enthält `CPUID` und `XGETBV`,
  prüft aber vorher das ID-Bit in EFLAGS bzw. OSXSAVE
  (`tests/cpu486/libgcc.erlaubt`).
- **Ohne `_Float16`/`__bf16`:** GCC übersetzt diese Teile der `libgcc`
  immer mit SSE2. Das Skript nimmt sie heraus; ohne SSE2 lassen sich die
  Typen ohnehin nicht benutzen.
- **PE ohne CRT:** Von mingw-w64 kommen nur die Kopfdateien. Dessen
  `libmingwex` ist für den Pentium Pro übersetzt; eigene DLLs also mit
  `-nostdlib` und `-lgcc` linken.
- **Wine-DLLs:** derselbe Compiler mit `-march=pentium2`, geprüft mit
  `cpucheck.py --cpu pentium2`. Die `libgcc` bleibt dabei die für den 486.
  Teile, die C++ oder die CRT brauchen, sind damit noch nicht abgedeckt.
- **64-Bit-Tausch:** `CMPXCHG8B` erzeugt GCC für den 486 nicht selbst,
  sondern ruft `__sync_val_compare_and_swap_8`. Das müssen wir später
  bereitstellen, sonst meldet es der Linker.

### Prüfung auf zu neue Befehle

    tools/cpucheck.py kernel.elf treiber.o libgcc.a     # Vorgabe: i486
    tools/cpucheck.py --cpu pentium2 wine.dll
    tools/cpucheck.py --allow ausnahmen.txt kernel.elf

Das Werkzeug liest ELF, PE und Archive über `objdump` und vergleicht mit
einer Liste der **erlaubten** Befehle. Unbekanntes wird also gemeldet,
auch wenn niemand daran gedacht hat. Ergebnis 1 bei einem Fund, 2, wenn
sich eine Datei nicht prüfen ließ; so bricht ein Bau mit `set -e` ab.
Ausnahmen brauchen je Zeile Funktion, Befehle und einen Grund.
16-Bit-Code und Daten in Codeabschnitten liest `objdump` falsch, solche
Stücke gehören in einen eigenen Abschnitt (`--skip-section`). `kernel7/build.sh`
ruft das Werkzeug bei jedem Bau auf; `build.sh` (16 Bit) ist unverändert.

### Test auf dem 486

`tests/cpu486/run.sh` (läuft auch bei `setup-32.sh --check` mit) prüft
beide `libgcc`, baut eine Startdiskette, die im Protected Mode 21 Werte
aus `libgcc` und eigenem Code nachrechnet, und startet sie in QEMU mit
`-cpu 486`. Gegenprobe: dieselbe Quelle mit `-march=i686` muss
`cpucheck.py` auffallen und auf dem 486 abbrechen.

| | QEMU `-cpu 486` | 86Box 486SP3C, i486DX/33 |
|---|---|---|
| Bau für den 486 | 21 Prüfungen, 0 Fehler | 21 Prüfungen, 0 Fehler |
| Bau für den i686 | Abbruch am ersten `CMOV` | Abbruch am ersten `CMOV` |
| abgelehnt | `CMPXCHG8B`, `CMOV`, `FCOMI` | dazu `CPUID`, `RDTSC`, lange `NOP`, `ENDBR32`, MMX |

QEMU lässt auf dem 486 also `RDTSC`, lange `NOP`, `ENDBR32` und MMX durch.
Maßgeblich sind deshalb `cpucheck.py` und 86Box, nicht QEMU. Für 86Box
das Abbild `/tmp/cpu486/i486.img` als Diskette A: einlegen (Board
`486sp3c`, CPU `i486dx`, 33 MHz, 32 MB, `millennium_ii`).

## Hinweise

- `--cross` baut je Ziel nur `all-gcc` und `libgcc` (kein libc). Version im Kopf
  des Skripts (`BINUTILS_V`, `GCC_V`).
- 86Box: Aufruf wie in CLAUDE.md („86Box in der Umgebung“), ROM-Pfad
  `$AT32/roms`. Weitere Boards per `git sparse-checkout add`.
- Ablage ändern: `AT32=/pfad tools/setup-32.sh`.

## Prüfstufen für Win32-Programme (04.12.2026)

Aktuelle Win32-Programme wie Firefox verlangen SSE2 (Pentium 4/Athlon 64
und neuer), mehrere hundert MB Speicher, viele Threads und mehrere
Prozesse. Die 86Box-Maschinen reichen dafür nicht – die Obergrenze P3B-F
(Pentium II/III) hat kein SSE2. Entscheidung des Nutzers: für solche
Programme sind **QEMU und Proxmox/KVM** die Prüfstufe (`-cpu` mit SSE2,
z. B. `pentium4` oder `host`, 1–4 GB). 86Box bleibt Pflicht für alles,
was Hardware anfasst (Treiber, Ports, Zeitverhalten). Reihenfolge der
Prüfsteine: Win32-Programme der Zeit von Windows 95/NT 4, dann ein
älteres Firefox (ESR), dann ein aktuelles. Voraussetzung ist die
Registry nach `Nt*Key` (`docs/REGISTRY.md`) und der wineserver-Teil
(Objekte, Warten, Sections, asynchrone E/A, SEH).
