# Entwicklungsumgebung für AT-DOS 7.0 (32 Bit)

Stand 15.11.2026. Nur Werkzeuge, noch kein 7.0-Code. Der 16-Bit-Bau
(`./build.sh`, Abschnitt „Bauen und testen“ in CLAUDE.md) bleibt davon
unberührt: das Skript legt nur neue Dateien außerhalb des Repositorys an
(`~/at32`, `~/.atdos32-env`) und nutzt dasselbe `~/watcom`.

Jede Cloud-Sitzung startet frisch, deshalb ein Skript statt einer Liste:

    tools/setup-32.sh            # Grundausstattung, ~3 min
    tools/setup-32.sh --all      # dazu GCC i686-elf und 86Box, ~30 min
    tools/setup-32.sh --check    # nur Rauchtests
    . ~/.atdos32-env             # WATCOM, INCLUDE, PATH

Am Ende laufen Rauchtests in einem Wegwerfverzeichnis: je Compiler ein
Objekt, ein Win32-PE, ein Multiboot-Kern aus GCC, den QEMU startet und
der „AT32“ auf Port E9h schreibt.

## Was und warum

| Werkzeug | Herkunft | Wofür |
|---|---|---|
| Open Watcom 2.0 (`wcc386`, `wlink`) | Snapshot wie CI | 32-Bit-Kernel mit derselben Aufrufkonvention und denselben Headern wie 16 Bit; wlink schreibt PE, LE, raw |
| GCC 14.2 + binutils 2.44, Ziel `i686-elf` | Quelltext (ftp.gnu.org), `--cross` | freistehender 32-Bit-Kernel (OSDev-Standard), Wine-Teile in GCC-C |
| MinGW-w64 (`i686-w64-mingw32-gcc`) | apt | Win32-PE-Testprogramme für den PE-Lader und Win32s/Win32 (GUI-WIN16.md), Wine-DLLs |
| `gcc -m32` | apt (gcc-multilib) | Hilfswerkzeuge und Tests auf dem Entwicklungsrechner |
| NASM, mtools, dosfstools | apt | wie 16 Bit |
| QEMU + OVMF | apt | Schnelltest; OVMF für den späteren UEFI-Start (7.0) |
| Bochs mit Debugger | apt | Einzelschritt, VME/PVI, `port_e9_hack` (siehe CLAUDE.md: `BIOS-bochs-legacy`) |
| gdb-multiarch | apt | an QEMU (`-s -S`) bzw. Bochs-gdbstub |
| grub-mkrescue, xorriso | apt | nur als Werkzeug für Multiboot-Testabbilder; GRUB-Code kommt nicht ins Projekt (GPLv3) |
| 86Box | Quelltext, `--86box` | echte Testmaschinen (86box/*.cfg); ROMs nur für P3B-F, 486SP3, asus386, arb1374 |
| pefile, Pillow | apt | PE-Dateien prüfen, Bildschirmabzüge |

Compiler für den 7.0-Kernel: noch offen (Entscheidung des Nutzers,
15.11.2026: beides einrichten, Wahl beim ersten Kernel-Code). Für
Watcom spricht die gemeinsame Konvention mit dem 16-Bit-Code, für GCC
das Wine-Erbe und der Crosscompiler-Weg ohne Linux-Annahmen.

## Zielprozessor

Entscheidung des Nutzers (24.12.2026): AT-DOS 7.x braucht mindestens einen
486, und das gilt auch für den Compiler. Kein Befehl, den der 486 nicht
kennt, darf ungeprüft in Kernel, Treiber oder den eigenen Win32-Kern
geraten.

**Umsetzung (Vorschlag):**

| Teil | Übersetzt für |
|---|---|
| Kernel, Treiber, Subsysteme, KERNEL32/USER32/GDI32 | `-march=i486` |
| große DLLs aus Wine | getrennt, `-march=pentium2` (kein SSE, damit auch kein SSE2) |
| 6.x | unverändert Open Watcom `-3` |

**Was `tools/setup-32.sh` heute einrichtet, reicht dafür nicht** (gelesen
und mit GCC 13.3 unter Ubuntu 24.04 nachgemessen, 24.12.2026):

| Werkzeug | Vorgabe | Eigene `libgcc` |
|---|---|---|
| `i686-elf-gcc` 14.2 (`--cross`) | `pentiumpro` (aus `gcc/config.gcc`; hier nicht gebaut) | mit derselben Vorgabe gebaut, also ebenfalls ab Pentium Pro |
| MinGW `i686-w64-mingw32-gcc` (apt) | `pentiumpro` | enthält `CMOV` und SSE-Befehle |
| `gcc -m32` (apt) | `i686` | enthält `CMOV`, SSE und `ENDBR32` |

- `-march=i486` wirkt nur auf den eigenen Code. Die `libgcc` bleibt, wie
  sie gebaut wurde: Schon eine 64-Bit-Division ruft `__udivdi3` daraus,
  und die ist nicht für den 486 übersetzt.
- `CMPXCHG8B` erzeugt GCC für den 486 nicht selbst. Ein 64-Bit-Vergleich
  mit Tausch wird zum Aufruf `__sync_val_compare_and_swap_8`, den wir
  bereitstellen müssen.

**Daraus folgt für die Kette (Vorschlag, Skript noch unverändert):**

1. Eigene GCC-Kette für den 486: `TARGET=i486-elf`, bei Bedarf dazu
   `--with-arch=i486`. Damit entsteht auch die `libgcc` für den 486.
2. Für den eigenen Win32-Kern ebenso ein MinGW für den 486, oder Bau ohne
   die mitgelieferten Bibliotheken.
3. Prüfung im Bau: fertige Dateien mit `objdump -d` nach Befehlen
   durchsuchen, die der 486 nicht kennt (`CMOV`, `CMPXCHG8B`, `SYSENTER`,
   `RDTSC`, MMX, SSE, `ENDBR32`, lange `NOP`), und sonst abbrechen. Stellen
   hinter einer CPU-Prüfung kommen auf eine Ausnahmeliste.
4. Zur Laufzeit zählt 86Box mit einer 486-Maschine. Ob QEMU mit
   `-cpu 486` jeden neueren Befehl ablehnt, ist nicht geprüft.

## Hinweise

- `--cross` baut nur `all-gcc` und `libgcc` (kein libc). Version im Kopf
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
