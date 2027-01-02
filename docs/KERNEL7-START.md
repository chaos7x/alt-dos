<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Erster Startversuch des 7.x-Kernels

**Seit 01.01.2027 ist die 7.x der Zweig `main`**, die 16-Bit-Linie liegt auf `6.x`.
GitHub baut bei jedem Push `atdos7-cd.iso`, `atdos7-hd.zip` und `atdos7-fd.img` als
Release `latest`. Übernommen ist die 6.10 bis e97ce4e7. Davon in der 7.x noch nicht
wirksam: Größen über 4 GB in `DIR`, DOS-Spiele im Fenster. Seit dem 02.01.2027 sind
VMXNET3, Vorauslesen und Schreiben voraus auf Netzlaufwerken und AES-NI dabei, und der
eigene TCP/IP-Stapel (`kernel7/net/`) ist durchgesehen („Netz“, „Durchsicht des Stapels“).

Stand 27.12.2026, Aufträge des Nutzers („Erster Startversuch der 7.x“,
danach „Threads und Scheduler“, „Erstes Programm in Ring 3“,
„Tastatur und Festplatte“, „Schreiben auf FAT“, „FAPI32 und CMD“ und
„CONFIG.SYS, AUTOEXEC, EDIT und MEM“). Der erste 7.0-Code: ein kleiner
32-Bit-Kernel, der startet, Schutz und Speicher einrichtet, Text ausgibt,
Threads nach Vorrang laufen lässt und Programme in Ring 3 von der
Festplatte startet, jedes in seinem eigenen Speicher. Bedient wird er mit
`CMD.EXE`, derselben Quelle wie in der 6.x, neu übersetzt für 32 Bit. Er
liegt auf
`main` unter `kernel7/` (seit 01.01.2027, vorher Zweig `7.x`); `build.sh` und der
16-Bit-Kernel sind unberührt; in `apps/` änderten sich nur wenige Zeilen,
die im 16-Bit-Bau dasselbe bedeuten („FAPI32 und CMD“).

**Es ist ein Versuch, keine Zusage für den endgültigen Aufbau.** Eine kleine Befehlszeile kommt mit dem Kernel
(`progs.asm`), damit auch eine Diskette ohne Platte bedienbar ist; startet
`C:\CMD.EXE`, wird ihr Speicher frei.

## Bauen und prüfen

    tools/setup-32.sh --cross && . ~/.atdos32-env
    kernel7/build.sh          # build/k7/atdos7-hd.img, atdos7-cd.iso, atdos7-fd.img
    kernel7/test.sh           # Prüfreihe in QEMU
    qemu-system-i386 -cpu 486 -m 32 -hda build/k7/atdos7-hd.img
    qemu-system-i386 -m 32 -hda leer.img -cdrom build/k7/atdos7-cd.iso   # SETUP

`build.sh` nimmt eine Befehlszeile für den Kernel entgegen, z. B.
`kernel7/build.sh TEST=MEM` (Prüfungen in `selftest.c`). Jeder Bau läuft
durch `tools/cpucheck.py`: kein Befehl, den der 486 nicht kennt.
Die Prüfungen der Aufnahme brauchen `pulseaudio` und `pulseaudio-utils`, sonst lässt
`test.sh` sie aus.

## Entscheidungen dieses Versuchs

Alles Vorschläge, die der Versuch benutzt; festgelegt hat der Nutzer
bisher nur den 486 als Mindestrechner und die Regeln zu RAM und
Prozessorlast.

| Punkt | Gewählt | Grund |
|---|---|---|
| Compiler | GCC (`i486-elf`, ELF), Assembler NASM | für 7.x ist ELF mit GNU-Kette vorgesehen (`docs/FAHRPLAN.md`); Watcom bleibt bei der 6.x |
| Start | BIOS zuerst, danach UEFI | 486 und P3B-F starten nur über das BIOS; UEFI hat einen eigenen Lader mit demselben Übergabeblock und demselben `ATDOS.SYS` |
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
   6.x), öffnet A20 und misst nach, geht in den Protected Mode, packt
   den ELF-Kernel ab 1 MB aus und füllt den Übergabeblock.
3. `x86/entry.asm`: Paging an, Sprung nach oben.
   Mit UEFI ersetzt `BOOTX64.EFI` die Schritte 1 und 2 (Abschnitt
   „Start mit UEFI“).
4. `main.c`: Block prüfen, Bild, Prozessor, Speicher, Seitentabellen,
   Uhr; danach geht der Startcode an die Speicherverwaltung, der Thread
   „Kernel“ beginnt, und der Startweg selbst wird zum Leerlauf.

**Gepackter Kernel** (29.12.2026): Die Bootsektoren laden `ATDOS.SYS` unter 640 KB, die
Grenze sind 432 KB, und mit allen Treibern waren 410 erreicht. `mkpack.c` packt die Teile des
Kernels deshalb beim Bauen (Blockformat von LZ4, eigener Code), beide Lader packen sie aus:
jetzt 230 KB. Im Speicher ändert sich nichts, eine Startdiskette liest 180 KB weniger.
Stimmt eine Länge nicht, meldet der Lader einen beschädigten Kernel und hält an.

Der **Übergabeblock** (`include/bootinfo.h`) ist der aus
`docs/KERNEL-7X.md` („Anregungen aus Impossible OS“, Punkt 3): Kennung,
Version, Größe, Prüfsumme, dann Speicherkarte, Bild, Startlaufwerk und
Befehlszeile. Neues nur hinten.

## Aufteilung

| Datei | Inhalt |
|---|---|
| `loader.asm` | BIOS-Startlader |
| `efi/` | UEFI-Startlader `BOOTX64.EFI` mit dem Zeichensatz 8×16 |
| `mkpack.c` | packt den Kernel für `ATDOS.SYS` (läuft auf dem Baurechner) |
| `fb.c` | Textbild auf linearem Bildspeicher |
| `include/hal.h` | Grenze der HAL: alles, was Prozessor und Rechner kennt |
| `x86/` | HAL für x86: Einsprung, Ausnahmen, Seitentabellen, 8259A, 8254, Ausschalten über ACPI |
| `main.c`, `cons.c`, `print.c`, `pmem.c` | Startweg, Sitzungen mit Textbild und Tasten, Ausgabe, Seitenverwaltung; kein Portzugriff |
| `kmem.c` | kleine Kernelobjekte: ein Vorrat je Größe |
| `sched.c`, `timer.c`, `wait.c` | Threads, Zeitgeber, Warten (`include/sched.h`) |
| `kobj.c` | Verweise auf Kernelobjekte, Handles |
| `vm.c`, `proc.c` | Adressraum, Prozesse, ELF-Lader (`include/proc.h`) |
| `syscall.c`, `include/nkapi.h` | Kernelaufrufe der nativen API |
| `cache.c`, `include/fs.h` | gemeinsamer Seiten-Cache |
| `file.c` | Pfade, Dateien ändern, verzögertes Sichern |
| `blk.c`, `fat.c`, `utf.c` | Partitionen (MBR, GPT) und Buchstaben, FAT, Zeichen (UTF-8, CP437) |
| `drivers/ide.c`, `idepci.c`, `drivers/kbd.c` | IDE-Platten, ihre DMA am PCI (nur beim Start), Tastatur; Ports nur über `x86/hal_io.h` |
| `drivers/floppy.c` | Diskettenlaufwerke A: und B: |
| `iso9660.c` | Dateisystem der CDs mit langen Namen (Joliet, Rock Ridge) |
| `drivers/pci.c` | PCI absuchen und dem passenden Treiber geben |
| `dev.c`, `include/dev.h` | Verzeichnis der Geräte und ihrer Treiber (`NK_DEV_NEXT`) |
| `drivers/dma.c` | gemeinsamer Teil der Platten mit DMA: Aufträge zerlegen, wiederholen, auf den Interrupt warten; dazu der gemeinsame Teil aller CD-Laufwerke |
| `drivers/virtio.c`, `vblk.c`, `vscsi.c`, `ahci.c`, `nvme.c` | VirtIO über PCI, Platten an virtio-blk, virtio-scsi, AHCI und NVMe |
| `drivers/scsihost.c` | gemeinsamer Teil aller SCSI-Controller: Geräte suchen, Platten und CDs anmelden, Befehle, Sense |
| `drivers/x54x.c`, `ncr8xx.c`, `aic7xxx.c` | Hüllen um die Kartenkerne für BusLogic und AHA-154x, NCR 53C8xx, AIC-7xxx |
| `drivers/usb.c`, `usb.h` | USB-Kern: Aufträge, Geräte anmelden, Hubs, Ein- und Abstecken |
| `drivers/uhci.c`, `ohci.c`, `ehci.c`, `xhci.c` | USB-Controller, je einer frei, wenn es ihn nicht gibt; die ersten drei sind Hüllen um die Kartenkerne (gemeinsam mit der 6.9), ihr gemeinsamer Teil `usbhost.h` |
| `drivers/usbkbd.c`, `usbstor.c` | USB-Tastaturen; Sticks, Platten, CD-Laufwerke und Kartenleser |
| `drivers/usbmouse.c` | USB-Mäuse und Zeigegeräte (Berichte: `../drivers/chip/hid.h`, `../tests/chip/hidtest.c` prüft es auf dem Baurechner) |
| `display.c`, `port.c`, `display/` | Grafikkarte, Dienste, Anzeigedienst (siehe „Grafik, Fenster und Maus“) |
| `pipe.c` | Pipes |
| `net/` | Netz: Karten, ARP, IPv4, ICMP (`net.c`), Sockets und UDP (`sock.c`), TCP (`tcp.c`), Schnittstellen in `net.h` |
| `random.c` | Zufall für Sequenznummern, Ports und TLS |
| `drivers/vnet.c`, `rtl8139.c`, `e100.c` | Netzkarten: VirtIO, Realtek RTL8139, Intel PRO/100 |
| `drivers/netcard.h`, dazu `tulip.c`, `pcnet.c`, `rhine.c`, `epic.c`, `dp83815.c`, `e1000.c`, `ne2000.c`, `el3.c`, `wd8003.c`, `el2.c` | weitere Netzkarten: gemeinsame Hülle und je Karte Suche und Start (siehe „Netz“) |
| `../drivers/chip/` | Kartenkerne, gemeinsam mit 5.x und 6.x |
| `fapi/` | FAPI32: `fapi32.h` und die Bibliothek `libfapi32.a` |
| `print/`, `drivers/parport.c`, `drivers/usbprn.c`, `include/lpt.h`, `include/page.h` | Drucken: Einstellungen, Seitendatei, Bild daraus; LPT1 bis LPT3 (siehe „Drucken“) |
| `sound.c`, `drivers/sb.c`, `isasnd.c`, `ac97.c`, `es137x.c`, `hda.c`, `snd.h` | Mischer und Hüllen der Soundkarten (siehe „Klang“) |
| `gui/`, `mkres.py` | Fenster für Programme der FAPI32 (`Gui...` wie in der 6.x), Bibliothek `libgui32.a` |
| `winfile/` | Datei-Manager von Microsoft (MIT) |
| `fmt/` | `FORMAT.EXE` mit dem Formatierkern für FAT (`mkfat.c`); `host.c` macht daraus ein Programm für den Baurechner |
| `chk/` | Prüfkern für FAT mit `CHKDSK.EXE` und `AUTOCHK.EXE`; `host.c` macht daraus ein Programm für den Baurechner |
| `config.c`, `CONFIG.SYS`, `AUTOEXEC.CMD` | CONFIG.SYS lesen, AUTOCHK starten (danach freigegeben); Startdateien des Plattenabbilds |
| `prog/`, `progs.asm` | Programme in Ring 3: Befehlszeile `SHELL` (im Kernel), Konsolendienst `CONHOST`, `HALLO`, `PTEST` (auf der Platte), `DTEST` (nur auf den Testplatten) |
| `selftest.c`, `testsched.c`, `prog/ptest.c`, `prog/dtest.c`, `prog/wtest.c`, `mkdisk.py`, `qemutty.py`, `shelltest.py`, `cmdtest.py`, `stapeltest.py`, `sesstest.py`, `tasktest.py`, `starttest.py`, `writetest.py`, `chktest.py`, `chkboot.py`, `fmttest.py`, `fmtboot.py`, `guitty.py`, `guitest.py`, `pmtest.py`, `filetest.py`, `apptest.py`, `osftest.py`, `macrotest.py`, `cfdisktest.py`, `diskmantest.py`, `termtest.py`, `ctltest.py`, `printtest.py`, `lpttest.py`, `helptest.py`, `soundtest.py`, `soundui.py`, `pulse.py`, `rectest.py`, `recui.py`, `prog/mcitest.c`, `test.sh` | Prüfungen |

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

## Start mit UEFI

Für Rechner und VMs ohne BIOS, ab x64. Dieselbe Platte startet auf beiden
Wegen: Der BIOS-Weg nimmt den Bootsektor, UEFI die Datei
`\EFI\BOOT\BOOTX64.EFI` (11 KB). Beide laden dasselbe `ATDOS.SYS`; ein
Kopf ab Byte 4 der Datei (`struct sys_head`) sagt dem UEFI-Lader, wo darin
Kernel und Befehlszeile liegen.

- **Wo `ATDOS.SYS` liegt:** zuerst auf der Partition des Laders, sonst auf
  der ersten mit einer solchen Datei. Der Lader kann also auf einer eigenen
  EFI-Partition liegen, der Kernel auf C:.
- **C: mit HPFS oder ext:** Die Firmware liest nur FAT. Dann liegen Lader und Kernel zusammen auf
  einer kleinen EFI-Partition (33 MB, legt SETUP an) und alles andere auf C:. Findet der Kernel auf
  der EFI-Partition kein `CMD.EXE`, nimmt er das Laufwerk derselben Platte, das eines hat, als C:
  und blendet die EFI-Partition aus (`boot_first` in `blk.c`).
- **Vor dem Kernel** holt der Lader Speicherkarte, Bildspeicher (GOP) und die
  Adresse der ACPI-Tabellen in den Übergabeblock (damals 1.2; ein älterer
  Lader mit neuem Kernel geht weiter). Danach beendet er die Dienste der
  Firmware, verlässt den Long Mode und kopiert den Kernel erst dann an seine
  Adressen, weil dort bis dahin Tabellen der Firmware liegen können. Den
  lokalen APIC schaltet er ab: Der 8259A arbeitet wie nach einem BIOS-Start.
- **Bild:** Es gibt keinen Textmodus. `fb.c` zeichnet die 80 × 25 Zeichen
  auf den Bildspeicher, ganzzahlig vergrößert und in der Mitte (1280 × 800:
  doppelt, bildfüllend). Die Auflösung der Firmware bleibt. Gezeichnet
  werden nur geänderte Zeichen, gelesen wird der Bildspeicher nie; „Write
  Combining“ (PAT) fasst die Punkte zusammen. Der Cursor blinkt nicht.
  Der Zeichensatz ist gemeinfrei (aus SeaBIOS, Herkunft in `efi/font.c`).
- **Meldungen des Laders** stehen acht Sekunden auf dem Bild, dann macht die
  Firmware mit dem nächsten Eintrag weiter.

**In Proxmox** (Einstellungen aus QEMU abgeleitet, dort selbst noch nicht
geprüft): Maschine i440fx oder q35, BIOS „SeaBIOS“ oder „OVMF (UEFI)“, Platte
an SCSI (Controller „VirtIO SCSI single“, die Vorgabe), VirtIO Block, SATA
oder IDE, Anzeige „Standard-VGA“. Mit OVMF bei der EFI-Disk den Haken
„Pre-Enroll keys“ weglassen, sonst ist Secure Boot an und lehnt den
unsignierten Lader ab.

**Grenzen:** Nur 64-Bit-UEFI. Der Bildspeicher muss unter 4 GB liegen und
32 Bit je Punkt haben (virtio-gpu ohne VGA: Meldung). Der Kernel braucht
weiter 8259A, 8254, CMOS-Uhr und eine Tastatur am 8042; in QEMU gibt es sie,
auf neuen echten Rechnern oft nicht mehr alle (USB-Tastaturen gehen, siehe
„USB“).

**Ausschalten:** `SHUTDOWN` schaltet den Rechner jetzt aus, auf beiden
Startwegen (`x86/acpi.c`, Verfahren wie in der 6.x). Ohne ACPI bleibt es bei
„Der Rechner kann jetzt ausgeschaltet werden“. Das gilt auch für den P3B-F
in 86Box: Seine Tabelle nennt für „aus“ den Wert 7, den 86Box bei diesem
Chipsatz nicht kennt; ob das echte Board vorher die ACPI-Methode `_PTS`
braucht, ist offen.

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
Rechenzeit je Thread wird nur für Echtzeit gezählt; alles läuft auf einem
Prozessor.

## Prozesse und Ring 3

Umgesetzt nach `docs/KERNEL-7X.md` (neutrale API, einheitliche Handles,
Speicher erst beim Zugriff). Der Kernel kennt weder Win32 noch POSIX noch
FAPI.

- **Adressraum:** je Prozess 64 KB bis 2 GB, darüber überall derselbe
  Kernel, von Ring 3 aus weder lesbar noch beschreibbar. Eine Liste von
  Bereichen sagt, was erlaubt ist; eine Seite RAM gibt es erst beim ersten
  Zugriff. 512 MB zu reservieren kostet daher nichts. Der Stapel hat 1 MB
  reserviert und beginnt mit einer Seite.
- **Code wird geteilt:** Unveränderte Seiten des Programmabbilds sehen
  alle Prozesse direkt, beim ersten Schreiben in eine Datenseite bekommt
  der Prozess eine eigene Kopie.
- **Kernelaufruf:** `INT C0h`, Nummer in EAX, Argumente in EBX, ECX, EDX,
  ESI, EDI, Ergebnis in EAX (negativ = `NK_E_*`). 48 Aufrufe: Prozesse,
  Threads, Warten, Ereignis/Zähler/Mutex, Speicher, Uhr, Bildschirm,
  Tastatur, Dateien, Laufwerke, Pipes, Netz, Zufall. Die
  Nummern sind **noch nicht festgeschrieben**. Die Reihenfolge in der GDT
  passt schon für SYSENTER (ab Pentium II), benutzt wird es noch nicht.
- **Handles** je Prozess, Tabelle ab 8 bis 504 Plätze. Wer eins benutzt,
  hält für die Dauer des Aufrufs einen eigenen Verweis; ein anderer Thread
  darf es inzwischen schließen. Handle 0–2 gibt der Startende mit.
- **Alles vom Programm ist ungeprüft:** Zeiger nur über
  `copy_in`/`copy_out`. Ein falscher Zeiger ergibt `NK_E_PTR`, auch wenn
  ein anderer Thread den Speicher mitten im Aufruf freigibt.
- **Absturz:** Jede Ausnahme in Ring 3 beendet nur dieses Programm, mit
  Meldung und Angaben für den Startenden (`NK_PROC_INFO`). Dasselbe gilt,
  wenn der Speicher ausgeht. Beenden setzt nur eine Marke: Die Threads
  verlassen den Kernel geordnet und enden vor der Rückkehr nach Ring 3,
  Wartende werden dafür geweckt.
- **Aufruffilter:** eine Maske erlaubter Aufrufe je Prozess, vererbt und
  nur enger zu stellen.
- **FPU:** Register werden erst getauscht, wenn ein anderer Thread
  wirklich rechnet (Ausnahme 7). MMX geht mit, seit 02.01.2027 auch SSE: Meldet die
  CPU FXSAVE und SSE, sichert der Kernel die XMM-Register mit (rund 1 KB statt 128 Byte
  je Thread, der rechnet) und nennt es im Geräteverzeichnis (Prozessor, `type[0]` = 2).

Bewusst noch offen: `fork` mit gemeinsamen Seiten (braucht Verweiszähler
je Seite), FS-Basis je Thread (TEB für Win32), Signale bzw. Ausnahmen an
das Programm selbst, Handles an laufende Prozesse übergeben, Obergrenzen
für Speicher und Threads je Prozess. **Ohne Obergrenze kann ein Programm den
ganzen Speicher belegen**; dann endet, wer als Nächster eine Seite braucht,
und das muss nicht der Verursacher sein.

## Platte, Dateien und Tastatur

- **Ein Cache für alles** (`docs/KERNEL-7X.md`): Dateiinhalte,
  Programmcode und die Verwaltungsdaten des Dateisystems liegen in
  denselben Seiten, jede genau einmal im RAM. Seiten ohne Benutzer zählen
  als frei; braucht jemand Speicher, geht die älteste sofort zurück. Eine
  feste Größe gibt es nicht.
- **Programme laden sich selbst:** Beim Start wird nur die erste Seite der
  Datei gelesen, alles andere beim ersten Zugriff. Code zeigt direkt auf die
  Seiten des Caches, Daten werden beim Schreiben kopiert. Lässt sich eine
  Seite nicht lesen, endet nur dieses Programm (`NK_FAULT_IO`).
- **IDE:** beide üblichen Kanäle, je zwei Platten, am PCI mit DMA
  (nächster Punkt), sonst PIO mit mehreren
  Sektoren je Interrupt, LBA oder CHS. Hinter 128 GB nimmt der Treiber die
  Befehle mit 48-Bit-Nummern, davor die kürzeren. Während die Platte arbeitet, laufen
  andere Threads. Bleibt der Interrupt aus, wird nur noch abgefragt
  (Register, Befehle, IDENTIFY und Busmaster seit 29.12.2026 im gemeinsamen Kern
  `drivers/chip/ata.h`, mit `IDE.SYS` der 6.9 geteilt). Bei Fehlern Reset und
  bis zu vier Versuche. Platten mit Sektoren über 512 Byte lässt er
  aus. Der Reihe nach gelesene Dateien holt der Cache acht
  Seiten voraus.
- **DMA für IDE** (28.12.2026): Der Controller holt und bringt die Daten selbst
  (SFF-8038i, wie PIIX3/4), der Prozessor richtet nur den Auftrag ein, bis zu
  128 KB. Benutzt wird DMA nur, wenn das BIOS sie für dieses Laufwerk
  eingestellt hat; das steht im Status des Busmasters. Selbst stellt der
  Kernel keinen Takt ein. Bei Platten von QEMU, VirtualBox und VMware genügt,
  was die Platte meldet, denn dort gibt es keinen Takt und SeaBIOS setzt den
  Merker nicht. Scheitert ein Auftrag, läuft er mit PIO noch einmal. Geht es
  dann, zählt das gegen die DMA, und ab dem dritten Mal kurz hintereinander
  bleibt das Laufwerk bei PIO (Meldung im Protokoll). Ausgeschlossen sind CMD
  640 bis 646 (eigene Zeitregister) und Kanäle an anderen Ports. CDs an IDE
  bleiben bei PIO.
- **VirtIO und AHCI:** eigener Abschnitt „Platten am PCI-Bus“.
- **FAT12/16/32** mit langen Namen, lesend und schreibend (nächster
  Abschnitt). Beschädigte Strukturen ergeben `NK_E_IO`.
- **GPT:** Steht im ersten Sektor der Hinweis auf eine GUID-Tabelle, gelten
  deren Partitionen. Kopf und Einträge müssen zu ihren Prüfsummen passen, sonst
  zählt die Kopie am Plattenende (Regeln wie in der 6.x, `kernel/gpt.c`). Die
  EFI-Systempartition bekommt keinen Buchstaben, außer AT-DOS startet von ihr
  oder sie liegt auf einem Stick. Eine Datenpartition ohne Dateisystem bekommt
  auch keinen: ob sie leer ist oder etwas Fremdes enthält, sagt GPT nicht.
- **Buchstaben** vorerst wie bei DOS: erst die primären Partitionen aller
  Platten, dann die logischen, ab C:. Das Laufwerk, von dem gestartet wurde,
  ist immer C:, gleich an welchem Controller es hängt; der Lader nennt dafür
  seine Seriennummer (Übergabeblock 1.2). Trägt eine Kopie der Platte dieselbe
  Nummer, gewinnt die zuerst gefundene. Die feste Tabelle im System
  (`docs/KERNEL-7X.md`) kommt später.
- **Pfade** an der nativen API: `X:\DIR\DATEI`, auch mit `/`, in **UTF-8**
  (Vorschlag, vom Nutzer nicht entschieden), immer ab dem Laufwerk. Das
  aktuelle Verzeichnis und `..` sind Sache des Programms bzw. später der
  Bibliothek.
- **Tastatur:** 8042 mit der deutschen Belegung aus `tools/mkkbl.py`,
  Leuchten, AltGr, Ziffernblock. Programme lesen Tasten über Handle 0 und
  können darauf warten wie auf jedes andere Objekt; Strg+C ist ein eigenes
  Ereignis (`NKO_BREAK`), Strg+Alt+Entf startet neu. Tote Tasten und Maus
  fehlen.
- **Befehlszeile** (`prog/shell.c`): DIR, CD, TYPE, COPY, DEL, REN (auch
  zum Verschieben), MD, RD, VOL, MEM, CLS, HELP, Umleitung mit `>` und
  `>>`, Laufwerkswechsel, Programme (`.ELF`) mit Argumenten, Verlauf; Strg+C
  beendet das laufende Programm. Sie ist zum Ausprobieren da und kein CMD:
  Das wird ein FAPI32-Programm. Namen mit Zeichen außerhalb der CP437
  zeigt sie mit `?` und kann sie nicht öffnen.

Bewusst noch offen: Während ein Laufwerk liest, warten andere Leser desselben Laufwerks, wenn
ihre Seite nicht im Cache liegt.
Wem Tasten und Strg+C gehören, steht unter „Sitzungen und Konsolendienst“.

## Platten am PCI-Bus

Beim Start sucht der Kernel einmal alle PCI-Busse ab und gibt jedes bekannte
Gerät seinem Treiber; einzustellen ist nichts. Gefunden werden Platten an
**virtio-blk**, an **virtio-scsi**, an **AHCI** (SATA), an **NVMe** und an den
SCSI-Controllern der Zeit („SCSI-Controller“). IDE bleibt daneben, für den
486 und den P3B-F.

- **DMA in den Cache:** Die Geräte lesen und schreiben die Seiten des Caches
  selbst, die CPU kopiert nichts. Je Auftrag bis zu 64 KB in bis zu 20
  Stücken, je Gerät ein Auftrag zur Zeit (kein NCQ). Drei Versuche, danach
  gilt der Sektor als defekt.
- **Warten:** Interrupt über den 8259A, Leitungen dürfen geteilt sein. Bleibt
  er dreimal aus, obwohl das Gerät fertig ist, fragt der Treiber nur noch ab.
  Damit laufen auch Rechner, deren Firmware die Leitung nicht zum 8259A
  führt. MSI verlangt den APIC und fehlt.
- **VirtIO 1.0 bevorzugt**, die alte Fassung mit Ports als zweiter Weg. In
  1.0 passt die Warteschlange samt Köpfen in eine Seite, in der alten sind es
  zwei oder drei. Antwortet ein Gerät zwei Minuten nicht, wird es
  zurückgesetzt und abgemeldet.
- **virtio-scsi** findet Platten als LUNs an einem Ziel (so Proxmox) und als
  Ziele. Bei „single“ hat jede Platte ihren Controller und arbeitet
  unabhängig von den anderen.
- **AHCI:** eine Seite je Port mit Platte, LBA48. Die Übergabe vom BIOS
  (BOHC) ist nach der Spezifikation geschrieben, QEMU hat sie nicht: ungeprüft.
- **NVMe** (28.12.2026, Auftrag des Nutzers): nach der Spezifikation 1.4, neu
  geschrieben. Seit 31.12.2026 ist die Karte selbst der gemeinsame Kern
  `drivers/chip/nvme.h` (auch `NVME.SYS` der 6.10), `drivers/nvme.c` nur noch die Hülle. Ein Schlangenpaar für die Verwaltung, eins für Daten, zusammen
  vier Seiten je Karte; bis zu acht Namensräume, jeder ist eine Platte „NVMe n“.
  Den Schreibpuffer leert der Kernel, wenn die Karte einen hat, und vor dem
  Ausschalten meldet er sie ab (`blk_bye`), sonst zählt sie einen Stromausfall.
  Antwortet sie 30 s nicht, setzt der Treiber sie zurück und wiederholt den
  Auftrag; hilft das nicht, meldet er sie ab.
- **Register über 4 GB:** OVMF legt die von VirtIO gern dorthin. Der Kernel
  erreicht sie mit 4-MB-Seiten und PSE-36 bis 1 TB (40 Adressbits). Liegen sie
  noch höher (`-cpu host` mit 46 Bit), hilft bei VirtIO die alte Fassung; fehlt
  sie, etwa hinter einem PCIe-Port, steht „Register nicht erreichbar“ da.
- **Kein Ballast:** Die Treiber liegen in eigenen Seiten. Findet die Suche
  nichts, sind sie gleich wieder frei; die Suche selbst wird mit dem
  Startcode frei.

**Große Platten:** Sektornummern haben im ganzen Kernel 64 Bit (`struct blkdev`,
`struct volume`), nur innerhalb eines Laufwerks bleiben es 32, mehr kann FAT
nicht. AHCI, VirtIO und NVMe rechnen selbst so, SCSI-Platten ab 2 TB bekommen
an virtio-scsi und USB die Befehle mit 16 Byte. Die alten SCSI-Karten enden bei
2 TB, ihre Kerne kennen nur kurze Befehle.

Grenzen: kein Umstecken der Platten im Betrieb. Eine nur lesbare Platte lehnt Schreiben ab.

### Platten mit Sektoren zu 4 KB

Seit 30.12.2026 gehen auch Platten, die nach außen Sektoren zu 1, 2 oder 4 KB haben
(„4Kn“, bei NVMe oft nur umgestellt), an VirtIO, SCSI, USB, NVMe und AHCI (dort ungeprüft, QEMU hat
keine solche Platte):

- **Eine Stelle rechnet um.** Im ganzen System zählen Sektornummern weiter zu 512 Byte;
  `blkdev.ss` nennt den Faktor (512 << ss). `drivers/dma.c` teilt ihn vor dem Treiber
  heraus. Da der Cache in Seiten zu 4 KB arbeitet, passen fast alle Aufträge von selbst.
  Was nur ein Stück eines großen Sektors trifft, wird über eine eigene Seite gelesen,
  geändert und zurückgeschrieben (`edge`).
- **Zahlen auf der Platte** in MBR, EBR, GUID-Tabelle und Bootsektor stehen in Sektoren
  der Platte. Umgerechnet wird beim Lesen und Schreiben der Tabellen (`blk.c`,
  `apps/partlib.c`, `apps/gptlib.c`, nur unter `FAPI32`), im Bootsektor in `fat.c`,
  `exfat.c`, `chk/` und `fmt/`. Programme sehen die Größe in `DosDiskInfo` (`bsize`).
- **FORMAT** legt FAT, NTFS und ext darauf an, Cluster und MFT-Sätze sind dann mindestens
  einen Sektor groß; FAT32 braucht damit etwa 260 MB. HPFS kennt nur 512 Byte und wird
  abgelehnt, ebenso CONVERT.
- **Start** nur mit UEFI, das BIOS kann solche Platten nicht. SETUP sagt das, bevor es
  etwas ändert, SYS lässt den Startcode weg.

Kosten: rund 1 KB Code im Kernel, eine Seite je solcher Platte, sonst nichts; der Weg für
512 Byte rechnet nur einen Schiebebefehl mehr. Geprüft in QEMU mit `kernel7/sectest.py`
(MBR und GUID-Tabelle mit beschädigter vorderer Kopie; FAT32, NTFS, ext4 und FAT16 mit
`fsck.fat`, `ntfsck.py`, `e2fsck` und Lesen der Dateien unter Linux; VirtIO, SCSI, NVMe, USB; Start
von FAT32 und NTFS). In 86Box und auf echter Hardware ungeprüft, 86Box hat keine solchen Platten.

Dabei gefunden: Laufwerke in einer GUID-Tabelle waren für Programme nicht als solche zu
erkennen (`FSI_GPT` fehlte), FORMAT ließ deshalb bei ext die alte Art stehen.

Regression mit Sektoren zu 512 Byte: FORMAT, SYS, SETUP, FDISK, CFDISK, Festplatten-Manager,
große Platten, USB und Start von NTFS in QEMU, dazu Kopieren und CHKDSK in 86Box (486 mit AHA-1542, P3B-F
mit IDE).

## SCSI-Controller

Auftrag des Nutzers, 27.12.2026: „SCSI-Controller der 6.x“. Platten und
CD-Laufwerke daran gehen wie an IDE, auch als Startplatte. Einzustellen ist
nichts, die Karten findet der Kernel selbst.

| Controller | Bus |
|---|---|
| BusLogic MultiMaster (BT-948, BT-958 ...) | PCI |
| Adaptec AHA-1540/1542, BusLogic BT-54x | ISA |
| NCR/Symbios/LSI 53C810 bis 53C896 | PCI |
| Adaptec AIC-78xx und AIC-789x (AHA-2940, 2944, 3940, 2940U2W ...) | PCI |
| Adaptec AIC-7770 (AHA-2740, 2742) | EISA |

- **Kartenkerne:** Was die Karte kennt, steht in `drivers/chip/` und ist
  dieselbe Datei wie in der 6.x (`docs/TREIBERKERN.md`). Neu sind nur die
  Hüllen und eine Schicht darüber, `drivers/scsihost.c`. Die benutzt jetzt
  auch virtio-scsi.
- **DMA in den Cache** wie bei VirtIO, bis 64 KB je Auftrag. Der AHA-154x
  erreicht nur 16 MB. Hat der Rechner mehr, geht nur das, was darüber liegt,
  über einen Zwischenpuffer von 32 KB; sonst gibt es den Puffer nicht.
- **Gleichzeitig:** Am AIC-7xxx darf jedes Gerät einen Befehl haben, während
  ein anderes noch sucht. Die übrigen führen je Karte einen Befehl aus.
- **Suche am ISA-Bus:** an den sechs üblichen Ports, nach den PCI-Karten und
  zuerst nur lesend. Der Kernel schreibt erst, wenn die Antwort zu einer
  solchen Karte passt.
- **Kein Ballast:** Schicht und Karten liegen je in eigenen Seiten (4 KB, beim
  AIC 8). Beim Start bleibt nur, was gebraucht wird.

Grenzen: keine Wechselplatten (ZIP, MO; mit Meldung), nur LUN 0, vom zweiten
Kanal der AHA-2742T weiß der Kernel nichts, BusLogic an VL-Bus und EISA läuft
im 154x-Modus. Übertragen wird mit 8 oder 16 Bit so, wie es der Kern kann:
der NCR asynchron. Noch ohne Treiber sind die SCSI-Karten der 6.x, die keinen
gemeinsamen Kern haben: AIC-6360, AM53C974, NCR 5380, QLogic, AHA-1740 und
WD33C93.

**Fehler im NCR-Kern:** QEMU stellt SYNCHRONIZE CACHE in die Datenphase, obwohl
keine Daten kommen, und der Kern brach ab. Damit galt jedes Sichern als
gescheitert. Ebenso brach er ab, wenn ein Laufwerk weniger schickte als
angefordert. Beides ist behoben. Die 6.x hat denselben Kern, dort fiel es
nicht auf, weil sie das Ergebnis des Befehls nicht ansieht.

**Geteilte Interruptleitung (29.12.2026):** Mit BusLogic BT-958 und USB auf derselben
Leitung blieb der Start hängen. USB hatte die Leitung schon freigegeben, und die Karte
meldete während der Erkennung Befehle, denen noch keiner zuhörte. Die Leitung ist jetzt
gesperrt, bis der Treiber eingehängt ist (`hal_irq_mask`).

## Wenn Hardware nicht antwortet

Abgleich mit der Fehlerbehandlung von Linux 6.12 (Auftrag des Nutzers, 28.12.2026;
nur gelesen, eigener Code). Ziel: Ein hängendes Gerät kostet Zeit, keine Daten.

- **Fristen:** Platten haben 30 s je Befehl, denn so lange kann ein Laufwerk an
  einem schwachen Sektor lesen. USB-Sticks 15 s, damit Abziehen schnell auffällt.
- **IDE:** Nach Ablauf der Frist setzt der Treiber den Kanal zurück, stellt CHS-
  Geometrie und Übertragungsart neu ein und wiederholt den Befehl. Hängen zwei
  Laufwerke am Kanal, gilt das für beide. DMA zählt nur als gelungen, wenn die
  Karte alles übertragen hat.
- **AHCI** setzt den Port per COMRESET zurück, der **NCR** den Bus, danach eine
  Sekunde Ruhe für die Laufwerke. BUSY und Unit Attention werden wiederholt,
  Sense Key 1 (selbst berichtigt) gilt als gelungen.
- **Schreibpuffer leeren:** Ein FLUSH, das nicht zurückkommt, wird bis zu dreimal
  versucht. Vorher legte ein einziges das Laufwerk für Änderungen still. Meldet
  die Platte dabei einen Schreibfehler, wird nicht wiederholt, das gilt als Verlust.
- **NVMe:** Sechs Karten, die nach dem Abschalten eine Pause brauchen, bekommen
  2,3 s.
- **Netz:** Nimmt eine Karte bei gestecktem Kabel 3 s lang nichts mehr zum Senden
  an, startet der Kernel sie neu, mit Meldung. TCP schickt das Verlorene nach.
- **Bekannte Fehler von IDE-Chips** (`ide_quirks` in `idepci.c`): Beim RZ1000 wird
  das Vorauslesen abgeschaltet, beim CMD 640 ebenso, und seine Kanäle arbeiten
  nacheinander. Mit VIA 686 und 8231 bekommt die Nordbrücke die Einstellung gegen Datenfehler bei viel
  PCI-Verkehr. Die Boards mit RZ1000 sprechen PCI oft nur nach dem alten
  Verfahren (Mechanismus 2), das kennt `pci.c` jetzt auch.
- **Speicherfehler:** Ist beim Intel 440BX/GX ECC eingeschaltet, meldet der
  Chipsatz nicht berichtigbare Fehler sofort als NMI, und der Kernel hält mit
  Adresse an, ohne den Cache zu schreiben. SERR# und IOCHK# (Port 61h) halten
  ebenso an. Ein NMI ohne erkennbare Ursache (Taster, VM) stört nicht mehr.
  Berichtigte Fehler zählt die 7.x noch nicht, das kann `ECC.SYS` der 6.x.

**Grenzen:** Ein USB-Stick wird nicht über den Port zurückgesetzt. Die Pause für NVMe
und die Einstellung für VIA sind mangels Emulation ungeprüft. Prüfung am Ende
dieses Dokuments.

## Schreiben

- **Zuerst in den Cache:** Was ein Programm schreibt, sehen alle sofort,
  denn es sind dieselben Seiten. Nach 1,5 s bringt ein eigener Thread das
  Geänderte auf die Platte, zusammenhängende Stücke mit einem Auftrag. Mehr
  als ein Achtel des Speichers (höchstens 2 MB) wartet nie: Dann schreibt
  der Rufer selbst, bevor er weitermacht. `NK_SYNC` sichert sofort.
- **Reihenfolge für den Stromausfall:** erst die Daten, dann die belegten
  Cluster in beiden FATs, dann die Verzeichnisse, zuletzt freigegebene
  Cluster; dazwischen leert der Treiber den Schreibpuffer der Platte (FLUSH
  CACHE, falls sie ihn kennt). Gelöschtes wird erst wieder belegt, wenn das
  Löschen auf der Platte steht. Bricht es mittendrin ab, bleiben Cluster
  übrig, die zu keiner Datei gehören; Gesichertes ist vollständig da, und
  keine Datei zeigt auf fremden Inhalt.
- **Umbenennen und Ersetzen** (`NKR_REPLACE`): Eine Datei lässt sich in
  einem Schritt gegen eine neue Fassung tauschen, nach einem Ausfall ist die
  alte oder die neue da. Ausnahme bei FAT: Liegen alter und neuer Name in
  verschiedenen Sektoren, kann die Datei unter beiden Namen stehen; `fsck`
  meldet dann doppelt belegte Cluster, AUTOCHK entfernt den zweiten
  Eintrag. COPY über eine vorhandene Datei
  arbeitet so.
- **„Sauber abgemeldet“:** Vor der ersten Änderung löscht der Kernel das
  Kennzeichen in der FAT (FAT16/32), nach 3 s Ruhe setzt er es wieder und
  trägt bei FAT32 die freien Cluster nach. Wer dann ausschaltet, braucht
  keine Prüfung. War das Laufwerk schon beim Start nicht sauber, prüft es
  AUTOCHK (nächster Abschnitt); bis dahin bleibt es dabei.
- **Strg+Alt+Entf** sichert erst und startet dann neu; beim zweiten Mal
  sofort.
- **Schreibfehler** (28.12.2026): Lässt sich ein Stück trotz aller Versuche
  nicht schreiben, versucht es der Kernel Seite für Seite. Verloren geht nur
  die Seite (4 KB) mit dem kaputten Sektor, das Laufwerk bleibt benutzbar. Der
  Verlust wird gemeldet: auf der Konsole, im Programm-Manager als Fenster
  („Schreibfehler“, höchstens einmal je Minute), beim nächsten Sichern
  (`NK_SYNC`, `DosBufReset`) als Fehler, in `NK_VOLINFO` (`NKV_LOST`) und
  `NK_SYSINFO` (`lost`). Das Laufwerk gilt danach nicht als sauber, bis CHKDSK
  /F es geprüft hat. Scheitern drei Seiten nacheinander, die FAT oder ein
  Verzeichnis, oder ist der Stick abgezogen, nimmt das Laufwerk wie bisher bis
  zum Neustart nichts mehr an. Lesen geht weiter, die anderen Laufwerke auch.
- **Lesefehler** (30.12.2026): Der Cache liest Seiten zu 4 KB. Ist darin nur ein Sektor defekt, gelten
  bei FAT und beim rohen Laufwerk die übrigen sieben weiter (`cache_sector`, ein Bit je Sektor); vorher
  konnte ein defekter Datensektor das Stammverzeichnis daneben unlesbar machen. Solange CHKDSK ein
  Laufwerk für sich hat, meldet der Treiber Lesefehler nicht selbst.
- **Schutz:** Offene Dateien lassen sich nicht löschen, laufende Programme
  nicht ändern (`NK_E_BUSY`), Dateien mit Schreibschutz weder noch
  (`NK_E_DENIED`). Namen mit Punkt oder Leerzeichen am Ende lehnt der
  Kernel ab, weil DOS sie nicht öffnen könnte.
- **Aufrufe:** neue Flags für `NK_OPEN` (`NKF_*`), `NK_WRITE` auch auf
  Dateien, dazu `NK_REMOVE`, `NK_RENAME`, `NK_SETINFO` (Größe, Attribute,
  Zeit) und `NK_SYNC`.

Noch offen: Beim Sichern wartet, wer auf demselben Laufwerk etwas liest, das
nicht im Cache liegt. Eine offene Datei zu löschen und weiter zu benutzen
(POSIX) geht noch nicht.

## CHKDSK und AUTOCHK

Ein Prüfkern (`chk/fat.c`, FAT12, FAT16 und FAT32; HPFS und ext unter „HPFS, ext, exFAT und NTFS“),
zwei Hüllen, wie in `docs/KERNEL-7X.md` beschlossen: `CHKDSK.EXE` ist ein FAPI32-Programm,
`AUTOCHK.EXE` benutzt nur die native API und läuft beim Start vor allem
anderen.

- **`CHKDSK [LW:] [/F] [/V] [/R]`** wie in der 6.x, mit denselben Texten und
  denselben Rückgabewerten (0 keine Fehler, 1 behoben, 3 nicht behoben oder
  nicht prüfbar). Ohne `/F` ändert es nichts und läuft neben allem anderen.
  `/F` braucht das Laufwerk für sich. Auf `C:` läuft immer etwas; dann
  bietet CHKDSK an, beim nächsten Start zu prüfen, und trägt das Laufwerk in
  `C:\AUTOCHK.LST` ein.
- **`/R`** (30.12.2026, `chk/scan.c`, nur FAT12/16/32, schließt `/F` ein): liest nach der Prüfung
  den ganzen Datenbereich in Stücken zu 64 KB. Freie Cluster mit einem defekten Sektor werden
  gesperrt. Belegte bekommen einen neuen Platz mit allem, was sich noch lesen lässt; der Rest wird
  mit Nullen gefüllt, und CHKDSK nennt die Datei und wie viele Byte fehlen. Anders als in der 6.x
  geht das auch mit dem Anfang einer Datei und mit Verzeichnissen samt Stamm von FAT32. War der
  Anfang eines Verzeichnisses verloren, beginnt die Prüfung von vorn: Seine Dateien und
  Unterverzeichnisse kommen als `FILEnnnn.CHK` und `DIRnnnn.CHK` in den Stamm. `C:` prüft AUTOCHK beim
  nächsten Start ebenso (`C: /F /R` in der Liste). Ist kein Platz frei, bleibt der Cluster, wo er
  ist, und das Ergebnis ist 3.
- **Beim Start:** Der Kernel sieht nach der CONFIG.SYS nach, ob ein Laufwerk
  nicht sauber abgemeldet wurde oder `C:\AUTOCHK.LST` da ist. Nur dann lädt
  er `C:\DOS\SYSTEM\AUTOCHK.EXE`, und zwar ganz in den Speicher, damit auch
  `C:` frei ist. AUTOCHK fragt nie, repariert, und der Start geht ohne
  Neustart weiter. `AUTOCHECK=CD` in der CONFIG.SYS beschränkt die Prüfung
  auf diese Laufwerke, `AUTOCHECK=` schaltet sie ab (Vorgemerktes läuft
  trotzdem). Mit F5 gibt es nur einen Hinweis.
- **Was repariert wird:** verlorene Ketten (ganze Verzeichnisbäume als
  `DIRnnnn.CHK`, sonst `FILEnnnn.CHK`), Querverbindungen, Schleifen, falsche
  Größen, falsche `.` und `..`, verschiedene FAT-Kopien (die erste gilt, es
  sei denn, nur die zweite sieht nach einer FAT aus), unlesbare und doppelte
  Einträge, Reste langer Namen, die Angaben zum freien Platz. Verzeichnisse
  belegen ihre Cluster zuerst: Zeigt eine Datei in ein Verzeichnis, verliert
  die Datei, nicht der Baum.
- **Vorsicht:** Ist ein Verzeichnis nicht lesbar, bleiben verlorene Ketten
  liegen, denn sie könnten dorthin gehören. Das Laufwerk gilt vom ersten
  Schreiben an als nicht sauber und erst ganz am Ende wieder als sauber.
  Fällt dabei der Strom aus, prüft der nächste Start noch einmal.
- **Rohes Laufwerk:** `NK_OPEN` mit `NKF_VOLUME` öffnet `"D:"` als Ganzes.
  Nur lesend zeigt es, was gerade gilt, auch wenn es noch nicht auf der
  Platte steht. Mit `NKF_WRITE` ist es gesperrt: Es geht nur, wenn niemand
  etwas offen hat, andere bekommen `NK_E_BUSY`, und nach dem Schließen hängt
  der Kernel das Laufwerk neu ein. In FAPI32 ist das `DosOpenDrive` mit
  derselben Bedeutung wie in der 6.x. FORMAT und SYS schreiben darüber.

## FAPI32 und CMD

FAPI32 ist die hauseigene Schnittstelle der 7.x (`docs/KERNEL-7X.md`):
dieselben `Dos*`-, `Vio*`- und `Kbd*`-Namen und dieselbe Bedeutung wie in der
6.x, aber 32 Bit und flach. Die Bibliothek `libfapi32.a` wird fest
eingebunden und setzt jeden Aufruf auf die native API um; der Kernel kennt
FAPI32 nicht.

- **Gleiche Quelle:** `apps/task_cmd.c` und 21 Werkzeuge (ATTRIB, CHOICE,
  DELTREE, EDIT, FC, FIND, KILL, LABEL, LESS, MEM, MORE, MOVE, PS, PSTREE,
  SLEEP, SORT, SYS, TASKMAN,
  TOP, TREE, XCOPY, in `\DOS`) sind die
  Dateien der 6.x. `build.sh` gibt ihnen `fapi/fapi32.h` statt
  `apps/fapi.h`; Strukturen kommen weiter aus `include/fapi_abi.h`. Statt
  eines Selektors liefert `DosAllocSeg` eine Adresse, `MK_FP` addiert.
- **Geändert für beide Fassungen:** Fehler prüft `FAPI_FAILED(x)` statt eines
  Vergleichs mit `FAPI_ERROR` (bei FAPI32 trägt jeder Fehler seine
  OS/2-Nummer), Tabellen in Segmenten haben `unsigned short` statt
  `unsigned`. Die 16-Bit-Übersetzung mit Watcom wurde gegengeprüft: gleich
  groß, höchstens zwei Byte Unterschied je Objektdatei. Im Betrieb der 6.x
  ist das noch nicht geprüft.
- **Fehler:** `(unsigned)-n` mit der OS/2-Nummer n; alles ab -4095 ist einer.
- **Umgebung:** Der Kernel reicht sie beim Start nur durch. Auch das
  aktuelle Verzeichnis je Laufwerk steht darin (`=C:=C:\DOS`), wie bei
  Win32; der Kernel führt keins.
- **Pipes:** `a | b` startet beide Programme gleichzeitig, eine Pipe fasst
  4 KB. Endet der Leser, bekommt der Schreiber `NK_E_PIPE`.
- **Strg+C** erreicht das zuletzt angelegte `NKO_BREAK`-Ereignis der
  Sitzung vorn. Wer
  auf ein Kind wartet, hält eins und beendet es dann; CMD hält eins,
  solange es eine Zeile liest. Fängt ein Programm Strg+C selbst ab, wirkt
  es bei ihm, wie in der 6.x.
- **Gebundene Kinder** (`NKB_TIED`) enden spätestens mit dem, der sie
  gestartet hat; so bleibt nach Strg+C kein Teil einer Pipe übrig.
- **Neue Aufrufe:** `NK_PIPE`, `NK_DUP`, `NK_SETTIME` (stellt auch die
  CMOS-Uhr), `NK_SHUTDOWN`. Der Aufruffilter fasst seit CONFIG.SYS/EDIT
  64 Nummern (vorher 32), 37 sind belegt.

- **DIR in Farbe** (Wunsch des Nutzers, 30.12.2026, nur 7.x): Ordner hell
  cyan, Programme hellgrün, Archive hellrot, Links hell magenta, Verstecktes
  dunkelgrau. `COLORDIR` ersetzt die Vorgabe, Farbe wie bei `COLOR` von NT
  (Hintergrund und Schrift als Hexziffer): `SET COLORDIR=DIRS:0B;LINKS:0D;
  HIDDEN:08;EXE COM CMD BAT:0A`, `OFF` schaltet ab; die erste passende Gruppe
  gilt. In eine Datei oder Pipe schreibt DIR nie Farben. Der Kernel merkt sich
  keine Farbe je Konsole: sie steht in jedem Aufruf (`NK_WRITE` an der Stelle
  Farbe, `NK_COLOR`; `VioWrtTTYAtt`), nach Strg+C bleibt also nichts bunt.
- **Stapelsprache und Verlauf** sind die der 6.9 (`docs/WERKZEUGE.md` „CMD wie
  NT und 4DOS“). `stapeltest.py` vergleicht mit den Sollwerten der 6.9 aus
  `tests/durchsicht/cmd`. `DosDup` teilt hier die Stelle in der Datei, der
  Umweg der 6.x für `2>&1` (`join_test`) entfällt.

**Grenzen:** Texte nur in CP437; ein Zeichen, das dort fehlt, wird in
Dateinamen `_`, und die Datei lässt sich so nicht öffnen (die 6.x hilft mit
dem kurzen Namen). Ohne Wirkung sind SUBST und JOIN; LABEL
kann nichts schreiben und liegt nicht bei. Richtlinien gelten
ohne Registry-Dienst immer mit der Vorgabe.

## CONFIG.SYS und AUTOEXEC.CMD

Der Start läuft wie in der 6.x: Der Kernel liest `CONFIG.SYS` auf dem
Startlaufwerk, startet die `RUN=`-Programme und dann `PROTSHELL=`; `CMD.EXE
/P` führt `AUTOEXEC.CMD` aus. Eine Registry braucht er dafür nicht.

| Schlüsselwort | Stand |
|---|---|
| `SET` | wie 6.x; leerer Wert löscht. Vorbelegt sind COMSPEC, PATH, TEMP, TMP |
| `PROTSHELL` | gesucht in `C:\`, `\DOS`, `\DOS\SYSTEM`; startet sie nicht, kommt CMD.EXE, sonst die eingebaute Befehlszeile |
| `RUN` | bis zu neun, ohne Bildschirm und Tastatur; ein Fehlschlag wird gemeldet und hält nicht auf |
| `COUNTRY` | als Umgebungsvariable, wertet CMD aus |
| `AUTOCHECK` | Laufwerke für die Startprüfung, wie 6.x; leer = keine |
| `DEVICE`, `IFS`, `BASEDEV`, `SWAPPATH`, `CODEPAGE` … | „noch ohne Wirkung“, eine Zeile Meldung für alle |
| übrige der 6.x | übergangen; Unbekanntes wird mit Zeilennummer gemeldet |

- **F5** startet ohne beide Dateien, **F8** fragt jede Zeile. Der Kernel
  wartet dafür wie die 6.x eine Sekunde.
- Eine CONFIG.SYS der 6.x lässt sich unverändert verwenden.
- Der Lesecode (3 KB) liegt in einem eigenen Abschnitt und wird frei,
  sobald der Befehlsinterpreter läuft.

## Bildschirm, EDIT, LESS und MEM

- **Vollbild:** Ein Programm kann alle 25 Zeilen übernehmen
  (`VioSetMode(1)`). Der Kernel hebt das normale Bild auf und stellt es
  wieder her, auch wenn das Programm abstürzt. Nimmt es schon ein anderes,
  gibt es `NK_E_BUSY`. Meldungen des Kernels gehen so lange ins normale
  Bild. Die Seite dafür gibt es nur, solange jemand sie braucht.
- **Neue Aufrufe:** `NK_CON_INFO`, `NK_CON_SET`, `NK_CON_DRAW` (Zellen aus
  einem Feld ins Bild; EDIT zeichnet ein ganzes Bild mit einem Aufruf) und
  `NK_PROC_NEXT` (Prozesse aufzählen, für MEM /C).
- **Tastatur:** Umschalt mit Pfeilen, Alt allein und Alt mit Buchstaben
  kommen jetzt bei Programmen an, dazu der Stand der Umschalttasten.
- **MEM** zeigt dieselbe Aufteilung wie die 6.x. „System“ enthält auch das
  erste MB (639 KB): Dort liegt der Lader, der Kernel vergibt es noch nicht.
- **Geändert für beide Fassungen:** in `task_edit.c`, `task_less.c` und
  `task_mem.c` nur Fehlerprüfung und Zahlentypen; die 16-Bit-Objekte sind
  gleich groß (LESS 1 Byte mehr), im Betrieb der 6.x nicht geprüft.

**Grenzen:** Keine Maus. Die Zwischenablage gilt nur innerhalb von EDIT.
Strg+Alt+Entf fragt EDIT nicht nach ungesichertem Text. Nur 80 × 25.

## Sitzungen und Konsolendienst

`START` öffnet wie in der 6.x eine Sitzung mit eigenem Bildschirm, eigener
Tastatur, eigenem Strg+C, Titel und Vollbild. Sie besteht, solange ein
Prozess zu ihr gehört; Kinder erben sie.

| Taste | Wirkung |
|---|---|
| Alt+Esc | nächste Sitzung, mit Umschalt die vorige |
| Strg+Esc | Liste: Pfeile, Eingabe holt nach vorn, Entf beendet die Sitzung mit allen Programmen, Esc zurück |
| Strg+C | an die Sitzung vorn. Fängt es dort niemand ab, endet die Sitzung; die erste nie |

- **`EXEC_ASYNC`** (START) startet in einer neuen Sitzung und holt sie nach
  vorn, sofern die eigene vorn ist. Umgeleitete Handles bleiben umgeleitet.
- **`EXEC_DETACH`** läuft ohne Sitzung: Tastaturaufrufe geben
  `FAPI_ERR_NOCON`, Ausgaben landen weiter im Bild des Starters.
- **Endet eine Sitzung**, kommt die zuletzt gezeigte nach vorn. Stürzt ihr
  letztes Programm ab, steht die Meldung auch in der ersten Sitzung.

**Aufteilung.** Beschlossen ist `CONHOST` als eigener, neutraler Dienst mit
Zeichenpuffer, Eingabe und Sitzungen (`docs/KERNEL-7X.md`, „Konsole und
CMD“). Davon weicht die Umsetzung ab, nach den Messwerten unten vom Nutzer
so angenommen (26.12.2026, „Dann so“):

| Im Kernel (`cons.c`) | Im Dienst (`prog/conhost.c`, Ring 3) |
|---|---|
| Textbild, Cursor, Tasten und Strg+C je Sitzung; Kopieren auf die Karte; Alt+Esc | Titelzeile, Statuszeile, Liste der Sitzungen |

Grund ist die Vorgabe zu RAM und Rechenzeit: Läge das Textbild im Dienst,
kostete jede einzelne Ausgabe und jede Taste einen Wechsel dorthin und
zurück, auf dem i486DX/33 139 µs statt eines Kernelaufrufs von 9,4 µs plus
Zeichnen. Außerdem schalten die Sitzungen auch dann noch um, wenn der Dienst
fehlt oder abstürzt; der Kernel startet ihn höchstens dreimal neu. Neutral
bleiben beide: Sie kennen weder FAPI noch Win32 noch POSIX, die Anpassung
steckt in den Bibliotheken (`fapi/con.c`). Kommen Fenster oder eine serielle
Konsole dazu, gehört deren Ausgabe in den Dienst. Dafür müsste er die Bilder
der Sitzungen lesen können, etwa als gemeinsamen Speicher.

- **Native API:** `NK_CREATE(NKO_CONSOLE, NKC_NEW)` legt eine Konsole an,
  `NK_PROC_START` mit `NKB_CONSOLE` macht sie zur Sitzung,
  `NKB_NOCONSOLE` startet ohne. `NK_CON_SET` setzt auch den Titel. Neu ist
  `NK_SCREEN` (Sitzungen aufzählen, zeigen, beenden, Leisten zeichnen); das
  Handle dafür bekommt nur der Dienst.
- **Geändert für beide Fassungen:** PS und MEM zeigen „?“ bzw. „-“ für ein
  Programm ohne Sitzung. Den Fall gibt es in der 6.x nicht.

**Grenzen:** Alle Sitzungen haben 80 × 25. `EXEC_WINDOW` öffnet eine Sitzung im Hintergrund,
Fenster gibt es noch nicht.

## Task-Manager und KILL

`TASKMAN`, `KILL`, `PS`, `PSTREE` und `TOP` sind die Programme der 6.x aus
derselben Quelle. Strg+Umschalt+Esc holt den Task-Manager in eine eigene
Sitzung nach vorn, ein zweiter Druck den schon laufenden.

- **Native API:** `NK_PROC_OPEN` macht aus der Nummer eines Prozesses
  (`NK_PROC_NEXT`) ein Handle, ganz wie das eines eigenen Kindes: warten,
  abfragen, mit `NK_PROC_KILL` beenden. Wer angebunden gestartet ist
  (`NKB_TIED`), endet mit. CONHOST und den ersten Befehlsinterpreter kann
  niemand beenden (`NKQ_FIXED`, `NK_E_DENIED`), Programme aus `RUN=` schon.
  Benutzer und Rechte gibt es noch nicht: Jedes Programm darf jedes andere
  beenden, außer sein Aufruffilter verbietet `NK_PROC_OPEN`.
- **Nummern sind eindeutig** und werden nicht wieder vergeben. In der 6.x ist
  die Nummer der Platz (0 bis 95), den nach dem Ende ein anderes Programm
  bekommt; KILL könnte so das falsche treffen. FAPI32 behält die Plätze für
  `DosProc`, führt sie aber je Programm selbst und merkt sich dazu die
  Nummer (`DosProcId`), die der Benutzer sieht. Mehr als 96 Programme zeigen
  die Werkzeuge nicht.
- **Vorrang:** Ein Programm darf Threads bis Priorität 15 haben. Rechnet einer
  davon ohne Ende, kommt CMD (8) nicht mehr dran, also auch kein KILL.
  Deshalb läuft CONHOST jetzt mit 15 und startet den Task-Manager ebenso
  (`nk_start.prio`): Beide teilen sich die Zeit mit dem Rechnenden. Reicht der
  Speicher für TASKMAN nicht, erscheint die Liste der Sitzungen, in der Entf
  eine ganze Sitzung beendet.
- **Rechenzeit:** Der Kernel schreibt sie an, wenn der Prozess wechselt, nicht
  bei jedem Threadwechsel. Dafür liest er ab dem Pentium den Taktzähler
  (RDTSC) und nur ohne ihn den 8254. Wie schnell der Taktzähler läuft, ergibt
  der Vergleich beider Uhren seit dem Start; eine Messschleife beim Start
  entfällt.
- **Zustand:** „läuft“ heißt, ein Thread rechnet oder will rechnen, sonst
  „wartet“. Ein hängendes Programm erkennt man also an „läuft“ und in TOP an
  der Rechenzeit.
- **Geändert für beide Fassungen:** Die Werkzeuge nennen Programme über
  `PR_ID`; `PS -p` nimmt bis zu 16 Nummern. In der 6.x ist die Nummer weiter
  der Platz (in QEMU nachgesehen: PS, KILL, PSTREE, TOP, TASKMAN).

## FORMAT, LABEL und SYS

Die 7.x richtet eine zweite Platte selbst ein, bis sie allein davon startet:
`FORMAT D: /S`. Partitionen legt FDISK an, alles zusammen macht SETUP (nächster
Abschnitt).

- **Nicht formatiert:** Eine Partition mit FAT-Kennung (01, 04, 06, 0B, 0C,
  0E), in der kein FAT liegt, bekommt trotzdem einen Buchstaben. DIR, VOL und
  andere melden „Der Datenträger ist nicht formatiert (FORMAT).“
  (`NK_E_FORMAT`, in FAPI32 Fehler 26). Ebenso eine mit FDISK angelegte, noch leere für HPFS (07)
  oder ext (83). Partitionen mit unbekanntem Inhalt bekommen keinen; FORMAT kann
  sie also nicht treffen.
- **`FORMAT LW: [/V[:Name]] [/Q] [/S] [/FS:FAT|FAT12|FAT16|FAT32|HPFS|EXT2|EXT3]`** mit den
  Texten der 6.x, für FAT aber ein eigenes Programm: ein Formatierkern
  (`fmt/mkfat.c`) statt einzelner Module. Ohne `/FS` entscheiden die Kennung
  der Partition und die Größe. Ohne `/Q` liest es die ganze Oberfläche und
  kennzeichnet, was sich nicht lesen lässt. Das Startlaufwerk und Laufwerke
  mit offenen Dateien lehnt es ab.
- **Abbruch:** Der alte Bootsektor wird zuerst gelöscht, der neue zuletzt
  geschrieben. Fällt der Strom aus, ist das Laufwerk „nicht formatiert“, nie
  ein halbes. Bei FAT32 beginnen die Cluster an einer 4-KB-Grenze der Platte.
- **LABEL** ist die Quelle der 6.x. Der Kernel (`NK_VOLSET`) schreibt die
  Bezeichnung in den Bootsektor (bei FAT32 samt Kopie) und ins
  Stammverzeichnis, auch auf `C:` im
  laufenden Betrieb.
- **SYS** ist ebenfalls die Quelle der 6.x: `ATDOS.SYS` zuerst, dann die
  übrigen Dateien und `\EFI\BOOT`, am Ende der Bootsektor. Dieselbe Platte
  startet danach über BIOS und UEFI. Die Bootsektoren (FAT12/16, FAT32)
  stecken im Programm.
- **Grenzen:** `SYS` und `/S` gehen nicht auf Disketten („Disketten und CDs“), auch
  nicht auf exFAT, keine GPT. Den Startcode im ersten Sektor der Platte
  (MBR) und die aktive Partition schreiben FDISK und SETUP.

## FDISK und SETUP

`SETUP` richtet eine leere Platte ohne weitere Hilfe ein: Danach startet der
Rechner allein von ihr. Es kopiert vom laufenden Startlaufwerk: von der
Setup-CD, dann darf es die einzige Platte sein, oder von einer 7.x-Platte auf
eine zweite.

- **`SETUP`** zeigt die Platten und was darauf ist (leer, belegt mit welchen
  Laufwerken, GPT). Die Startplatte bietet es nicht an, bei einer belegten warnt
  es, und auf einem Laufwerk mit offenen Dateien ändert es nichts. Das Dateisystem wählt man wie bei
  Windows NT aus einer Liste: FAT, FAT32, HPFS, ext2, ext3, nur was zur Größe passt; Vorgabe FAT32
  ab 512 MB, sonst FAT. Läuft der Rechner gerade mit UEFI, kommt bei HPFS und ext ohne Nachfrage die
  EFI-Partition dazu. Nach „J“:
  eine aktive Partition über die ganze Platte, Startcode von AT-DOS im MBR, `FORMAT /Q`, `SYS /A`. Lässt sich die neue
  Aufteilung nicht einhängen, schreibt es den alten MBR zurück. Die Oberfläche
  prüft es nicht; wer das will oder anders aufteilt, nimmt FDISK und
  `FORMAT D: /S`.
- **`FDISK`** ist die Quelle der 6.x samt `partlib.c` und `gptlib.c`. In der
  7.x bietet es dieselben Dateisysteme an wie dort. Es bearbeitet auch die Platte, von der
  das System läuft; nur das Startlaufwerk selbst lässt es nicht löschen. GPT
  zeigt es an und verweist zum Bearbeiten auf CFDISK.
- **Ohne Neustart:** Nach jeder Änderung liest der Kernel die Partitionen neu
  ein. Unveränderte und verlängerte behalten Buchstaben und offene Dateien,
  neue bekommen den nächsten freien. Nur wer ein Laufwerk mit offenen Dateien
  löscht, muss neu starten.
- **Ganze Platten:** `NK_OPEN` mit `NKF_VOLUME` und `"#0"`, `"#1"` … Zum
  Schreiben darf sie nur einer offen haben. In den Bereich eines eingehängten
  Laufwerks schreibt auch der nicht (`NK_E_BUSY`), der Kernel prüft das je
  Block. `NK_DISKINFO` nennt Größe und Anschluss, `NK_DISKSCAN` liest neu
  ein: erst prüfen, dann ändern, bei einem Fehler bleibt alles wie vorher. In
  FAPI32 heißen sie wie in der 6.x `DosOpenDisk`, `DosDiskInfo` und
  `DosRescanDisk`.
- **Geometrie:** Der Lader fragt INT 13h/08h für die Platten 80h–83h und legt
  sie in den Übergabeblock (jetzt 1.3). Welche BIOS-Nummer zu welcher Platte
  gehört, ergibt die Größe, wie in der 6.x. FDISK rechnet damit in ganzen
  Zylindern des BIOS, damit auch MS-DOS die Partitionen versteht. Über UEFI
  und bei weiteren Platten rät FDISK wie bisher.
- **Aus der 6.x übernommen:** Beim Vergleich mit den Fehlerlisten der 6.x fiel
  auf, dass die 7.x NumLock beim Start immer einschaltete. Jetzt gilt der
  Zustand des BIOS (0040:0017); über UEFI bleibt NumLock an.
- **`CFDISK`** (30.12.2026) ist ebenfalls die Quelle der 6.x samt `partplan.c`: alle
  Platten im Vollbild, MBR und GPT, geschrieben wird erst nach „Schreiben“ und „JA“.
  Neue Laufwerke lassen sich ohne Neustart formatieren. 62 KB im Speicher. Prüfung
  `kernel7/cfdisktest.py` (Partitionen anlegen, verwerfen, formatieren, löschen, GPT; die
  Tabellen liest der Baurechner), QEMU, 486 mit 4 MB, 128 MB und UEFI, 0 Fehler.
- **Grenzen:** Platten mit GPT ändern nur CFDISK und der Festplatten-Manager. Mit einem
  MBR sind nur die ersten 2 TB erreichbar. Wechselplatten am SCSI (ZIP) kennt FDISK noch
  nicht.

**Kosten:** `ATDOS.SYS` wächst um 4,1 KB auf 124,3 KB. Eine geöffnete ganze
Platte braucht einmalig unter 1 KB, sonst kommt im Speicher nichts dazu.
`FDISK.EXE` hat 24,3 KB, `SETUP.EXE` 16,3 KB.

## Disketten und CDs

Auftrag des Nutzers, 27.12.2026. `A:` und `B:` sind die Diskettenlaufwerke, die
CD-Laufwerke bekommen die Buchstaben nach den Platten. Alle Programme benutzen
sie wie eine Platte. `SETUP` richtet von der CD aus auch die einzige, leere
Platte ein.

- **Wechsel:** Der Kernel fragt das Laufwerk, bevor er es benutzt, frühestens
  1 bis 1,5 s nach der letzten Benutzung wieder. Ein neues Medium hängt er
  dann erst ein; ein leeres Laufwerk kostet beim Start nichts. Ist auf dem
  alten noch eine Datei offen, meldet das neue „belegt“, bis das alte wieder
  steckt oder die Datei zu ist. Erkannt wird das alte an Größe und
  Seriennummer.
- **Schreiben auf Disketten:** Auf Platten wartet der Kernel bis zu 1,5 s, um
  Schreiben zusammenzufassen. Auf einer Diskette schreibt er beim Schließen,
  Löschen und Umbenennen sofort: Wenn das Programm fertig ist, darf sie
  heraus. Der Motor läuft 3 s nach.
- **`drivers/floppy.c`:** 360 KB, 720 KB, 1,2, 1,44 und 2,88 MB. Es liest ganze
  Spuren in einen Puffer unter 1 MB (`pmem_dma`, 32 KB, der Lader hält ihn
  frei). Welche Laufwerke da sind, sagt das CMOS; den Controller fasst es erst
  an, wenn jemand eine Diskette benutzt. Verfahren wie in der 6.x.
- **CD-Laufwerke:** an IDE (per PIO), AHCI und virtio-scsi. Jeder Anschluss
  liefert nur eine Funktion „Paket schicken“, alles andere steht einmal in
  `drivers/dma.c`. QEMU meldet nach einem Wechsel einmal „leer“, deshalb fragt
  es zweimal.
- **`iso9660.c`:** nimmt Joliet, sonst die Namen von Rock Ridge, sonst die
  kurzen des Standards. Gelesen wird über denselben Seiten-Cache wie bei FAT.
- **Start von CD:** Die CD enthält dieselben Dateien wie die Platte. Über das
  BIOS startet sie mit `boot/cdboot.asm` der 6.x, über UEFI mit einem kleinen
  FAT-Abbild (720 KB), in dem Lader und `ATDOS.SYS` noch einmal liegen;
  `tools/mkiso.py --efi` trägt es ein. Die Start-CD ist `C:`, Platten folgen ab
  `D:`. Erkannt wird sie an Uhrzeit und Größe im Datenträgerkopf. In der
  Umgebung steht `CDSTART=1`, daran startet `AUTOEXEC.CMD` das `SETUP`. TEMP
  fehlt, und die Startprüfung lässt die Platten in Ruhe.
- **`FORMAT A:`** legt den Aufbau von MS-DOS an. Die Spuren selbst schreibt es
  nicht neu, ganz unformatierte Disketten gehen also nicht.
- **Grenzen:** keine Startdisketten (`SYS A:`, `FORMAT A: /S`),
  von CDs mit mehreren Sitzungen nur die erste, keine Dateien aus mehreren
  Stücken (über 4 GB), kein DMA für CDs an IDE.

**Kosten:** `ATDOS.SYS` wächst um 8 KB auf 132,3 KB. Der Diskettentreiber hat
3,3 KB, ISO 9660 2,8 KB. Der Puffer liegt unter 1 MB und fehlt damit niemandem. Eine
Seite je CD-Laufwerk, sonst wächst der Speicher nur, solange ein Medium
eingehängt ist. Auf dem 486 in 86Box: 3 MB von CD auf Platte 2 s, 500 KB von
Diskette 20 s, `CMD.EXE` (65 KB) auf Diskette 4 s.

## HPFS, ext, exFAT und NTFS

29.12.2026, Auftrag des Nutzers. Neben FAT kennt die 7.x jetzt die Dateisysteme von OS/2 und
Linux, das größerer USB-Sticks und das von Windows:

| | lesen | schreiben |
|---|---|---|
| HPFS (OS/2, AT-DOS 5.x/6.x) | ja | ja |
| ext2, ext3, ext4 (Linux) | ja | ja |
| exFAT | ja | nein (Patente bis 2028, `docs/EXFAT-BOOT.md`) |
| NTFS (Windows NT 3.1 bis 11) | ja | ja |

Erkannt wird am Inhalt, nicht am Typ der Partition. Alle liegen hinter derselben Schnittstelle
(`struct fs_ops`, `include/fs.h`) und benutzen denselben Cache wie FAT. `SETUP` nennt hinter
jeder Platte Laufwerke und Dateisystem.

- **Speicher nur bei Bedarf:** Jedes Dateisystem ist eine eigene Gruppe im Kernel (`kernel.ld`).
  Findet sich beim Start kein solches Laufwerk, gibt `fs_tidy()` in `fs.c` den Code frei. Mit USB
  bleibt er, es könnte noch ein Stick kommen; HPFS, ext und NTFS bleiben auch, wenn es neben C: noch ein
  Laufwerk oder eine Platte gibt, die `FORMAT` damit anlegen könnte. Unter 4 MB nicht: Dort sind
  die 80 KB wertvoller (mit 2 MB gingen sonst drei gleichzeitigen Schreibern die Seiten aus, die
  Schreibprüfung hat es gezeigt). Fehlt der Code doch einmal, sagt `FORMAT`,
  dass das neue Laufwerk nach dem nächsten Start benutzbar ist; `SETUP` bietet HPFS, NTFS und ext unter 4 MB
  nur beim Start von der CD an.
- **Sichern:** wie bei FAT gesammelt und verzögert, spätestens nach einigen Sekunden. Die
  Reihenfolge ist so gewählt, dass nach einem Stromausfall höchstens Platz verloren ist, nie
  eine gesicherte Datei. ext3 und ext4 schreiben dazu ins Journal, ext2 erst Inodes, dann Verzeichnisse,
  dann Gelöschtes. HPFS schreibt Verzeichnisblöcke neu, bevor es auf sie zeigt.
- **ext, Gelöschtes:** Platz gelöschter Dateien wird erst frei, wenn das Löschen auf der Platte
  steht; bis dahin hängt der Inode in der Waisenliste, wie bei Linux. Statt Blöcke im Journal zu
  widerrufen, wird es nach dem Freigeben von Verzeichnis- und Zeigerblöcken einmal geleert.
- **Journal nachspielen:** beim Einhängen, auch bei ext4. Gelingt es nicht, bleibt das Laufwerk
  nur lesbar.
- **Links (ext):** folgt AT-DOS; Links ins Leere und Gerätedateien stehen im Verzeichnis,
  lassen sich aber nicht öffnen. Löschen entfernt den Link, nicht sein Ziel.
- **Namen:** Groß- und Kleinschreibung ist egal, bleibt aber erhalten. Gibt es bei ext beide
  Schreibweisen, gewinnt die genaue. HPFS speichert Namen in der Codepage des Laufwerks (437
  oder 850); was sie nicht enthält, wird abgelehnt.
- **Zeit:** ext führt Weltzeit; umgerechnet wird nach mitteleuropäischer Zeit mit Sommerzeit wie
  in der 6.x ohne `SET TZ`.
- **Nicht sauber abgemeldet:** Beim Start prüft und repariert AUTOCHK HPFS und ext2 wie FAT; ext3 und ext4
  spielen nur ihr Journal nach. Wo das nicht geht (Sticks, `AUTOCHECK=`), werden sie nur gelesen, bis
  `CHKDSK /F` gelaufen ist.
- **CHKDSK, AUTOCHK, FORMAT:** Prüf- und Formatierkern sind die Quellen der 6.x (`UHPFS.EXE`,
  `UEXT.EXE`), mit GCC neu übersetzt. CHKDSK und FORMAT rufen sie über FAPI32 auf; für AUTOCHK und
  den Baurechner liefert `chk/mini.c` die paar Aufrufe, die sie brauchen. Grenzen: HPFS bis 32 GB,
  ext bis 2 TB, exFAT prüft nur das Herkunftssystem (CHKDSK sagt es). NTFS hat einen eigenen
  Prüfkern, siehe unten.
- **ext gründlicher geprüft:** Der Vergleich mit `e2fsck` fand Schäden, die auch die 6.x übersah:
  Löschzeit bei benutzten Dateien, unzulässige Kennzeichen, unbenutzte Felder, Löcher in
  Verzeichnissen, unmögliche Größen, das Ende der Bitmaps, ein kaputtes Journal (danach ist das
  Laufwerk ext2). Die Quelle ist gemeinsam, `main` bekommt es mit der nächsten Übernahme.
- **Start:** `SYS`, `FORMAT /S` und `SETUP` machen auch HPFS, NTFS und ext2 bis ext4 startfähig. Die
  Startblöcke der 6.x (`boot/hpfsboot.asm`, `boot/extboot.asm`) laden `ATDOS.SYS` unverändert, für NTFS
  gibt es `boot/ntfsboot.asm`; SYS liest sie aus `HPFSBOOT.BIN`, `EXTBOOT.BIN` und `NTFSBOOT.BIN` in
  `\DOS\SYSTEM`. Der Lader (`loader.asm`) nimmt die Seriennummer von der Stelle, an der das
  Dateisystem sie hat, daran erkennt der Kernel C:.
- **SYS und UEFI:** SYS legt keine EFI-Partition an und erneuert den Kernel darauf nicht. Unter UEFI
  startet von HPFS, NTFS und ext deshalb nur, was SETUP eingerichtet hat.
- **ext4 schreiben** (`ext4.h`, seit 29.12.2026, eigener Code nach der Beschreibung in der
  Linux-Dokumentation): Dateien und Verzeichnisse mit Extents (Bäume beliebiger Tiefe, auch
  vorbelegte Stücke), Prüfsummen (`metadata_csum`, `uninit_bg`), 64-Byte-Deskriptoren, `flex_bg`,
  Journal mit Prüfsummen. Das ist alles, was `mke2fs` und die heutigen Linux-Installationen einschalten.
  - *Prüfsummen* kosten beim Ändern nichts: Geänderte Blöcke werden vorgemerkt, gerechnet wird einmal,
    kurz bevor sie auf die Platte gehen.
  - *Nur gelesen* wird ext4 mit `inline_data`, `casefold`, `bigalloc`, `ea_inode` oder Kontingenten
    (`quota`, `project`); verschlüsselte Laufwerke (`encrypt`) öffnet AT-DOS nicht.
  - *CHKDSK* prüft und repariert auch Extents, alle Prüfsummen und die Waisenliste (`chk/ext4.h`). Falsche
    Prüfsummen allein ändert es nicht am Inhalt, es rechnet sie am Ende neu. Es braucht ein Bit je Block:
    50 MB für 1,5 TB. Fehlt der Speicher, sagt es das vorher.
  - *FORMAT* legt an, was Linux ohne Rückfrage nimmt: Extents, Journal (höchstens 256 MB), Prüfsummen.
    Die Inode-Tabellen gelten als unbenutzt und werden nicht geleert, deshalb dauern auch 1,5 TB nur
    rund 15 s (QEMU).
  - *Start:* `boot/extboot.asm` liest Extents und große Deskriptoren.
  - *Ohne Journal* (`^has_journal`) kann ein Stromausfall mehr als nur Platz kosten, wie unter Linux;
    danach ist CHKDSK dran.
- **Lücken in Dateien:** Wer in eine Lücke schrieb, die Linux oder ein Programm gelassen hatte,
  bekam im Rest des Blocks, was vorher auf der Platte stand. Jetzt sind es Nullen (`file.c`, galt für alle
  Dateisysteme mit Lücken; die 6.9 hat dieselbe Korrektur).
- **NTFS** (`ntfs.c`, eigener Code; der Aufbau ist in ntfs-3g und Microsofts Doku nachgelesen):
  Namen werden über die Bäume der Verzeichnisse gesucht, sortiert nach der Großbuchstabentabelle
  des Laufwerks, auch 8.3-Namen. Es liest Dateien in vielen Stücken, mit Lücken und von NTFS
  gepackte (`COMPACT`), Cluster bis 2 MB und Sektoren bis 4 KB.
  - *Verknüpfungen* und Junctions werden verfolgt. Einen Laufwerksbuchstaben darin nimmt AT-DOS als
    „dieses Laufwerk“, denn welcher Buchstabe es unter Windows war, steht nirgends. Zeigt eine auf
    ein Verzeichnis, in dem sie selbst liegt (in Windows-Profilen üblich), geht sie nicht auf:
    `XCOPY /S` käme sonst nie zum Ende.
  - *Nicht zu öffnen*, aber im Verzeichnis zu sehen: Dateien ab 4 GB, verschlüsselte, solche, die nur
    bei OneDrive liegen, und von Windows 10/11 mit `COMPACT /EXE` gepackte Programme. Letztere
    wären sonst nur Nullen.
  - *Nicht sauber abgemeldet* (Absturz, Ruhezustand, „Schnellstart“): AT-DOS liest den Stand, der
    auf der Platte steht; was nur im Journal steht, fehlt. Geschrieben wird darauf nicht.
- **NTFS schreiben** (`ntfsw.h`, seit 29.12.2026): anlegen, ändern, verlängern, kürzen, umbenennen,
  verschieben und löschen, auch der Bezeichnung.
  - *Stromausfall:* Alle Änderungen an der Verwaltung kommen erst gesammelt in den Platz von
    `$LogFile`, dann ein Kopf mit Prüfsumme, dann an ihre Stelle. Beim nächsten Einhängen holt
    AT-DOS sie nach oder lässt sie ganz weg; einen halben Stand gibt es nicht. Beim Sichern im Leerlauf
    und beim Beenden wird der Platz geleert, Windows legt sein Protokoll dann neu an.
  - *Nach einem Stromausfall mitten im Schreiben zuerst AT-DOS starten:* Bis dahin öffnet NT 3.51
    das Laufwerk nicht („beschädigt und nicht lesbar“, auch nach `CHKDSK /F`). Es geht nichts verloren.
  - *Rechte:* Neues erbt sie vom Verzeichnis wie unter Windows.
  - *Gepackte Dateien* werden beim Schreiben ab der geänderten Stelle ungepackt und brauchen dann mehr
    Platz. Neues packt AT-DOS nicht, auch nicht in gepackten Verzeichnissen.
  - *Kurze Namen (8.3)* legt AT-DOS für lange Namen nicht an. Alte 16-Bit-Programme unter Windows
    sehen solche Dateien nicht, alles andere schon.
  - *Nicht geschrieben* werden verschlüsselte Dateien und die eigenen Dateien von NTFS. 24 Cluster
    bleiben für die Verwaltung frei.
- **NTFS formatieren** (`fmt/mkntfs.c`, seit 29.12.2026): `FORMAT x: /FS:NTFS`, Aufbau wie NT 3.51
  (Version 1.2), damit jede Windows-Fassung es lesen kann. Cluster 512 Byte bis 512 MB, 1 KB bis 2 GB,
  darüber 4 KB; kleinstes Laufwerk 3 MB. Ab 2 GB sind auch die Sätze
  der `$MFT` 4 KB groß statt 1 KB: NT 3.51 kennt nur Sätze, in die ein Cluster passt, und zeigt das
  Laufwerk sonst als „RAW“ (29.12.2026 an einem Laufwerk nachgemessen, das NT selbst angelegt hat; seitdem
  liest und beschreibt es unsere mit 2600 MB). Dafür passen Dateien bis gut 3 KB ganz in ihren Satz.
  `$AttrDef` ist kurz wie ab Windows 2000 (2560 Byte): die 36000 Byte von NT 3.51 lehnt der Treiber
  `ntfs3` von Linux ab. `CHKDSK /F` unter NT 3.51 legt sie einmal wieder lang an, danach öffnet `ntfs3`
  das Laufwerk nicht mehr (`ntfs-3g` schon). Die Kopie des Bootsektors liegt zweimal da: im letzten
  Sektor, wo neuere Windows sie suchen, und in der Mitte, wo NT 3.51 es tut.
  - *Mit ntfs3 geprüft* (Linux 6.8, 60 MB bis 2600 MB): liest alles bytegleich, was es schreibt, liest AT-DOS
    ebenso, danach findet CHKDSK keine Fehler. Bei Clustern unter 4 KB verliert `ntfs3` selbst, was an eine
    kurz zuvor gelesene Datei angehängt wird – auch auf Laufwerken aus `mkntfs`, die AT-DOS nie gesehen hat.
    Laufwerke, die NT 3.51 angelegt hat, nimmt `ntfs3` gar nicht an; AT-DOS liest sie ganz, `ntfs-3g` bis auf gepackte Dateien.
- **NTFS prüfen** (`chk/ntfs.c`, CHKDSK und AUTOCHK): Der Prüfkern bindet den Treiber des Kernels ein und
  liest über einen eigenen Cache von höchstens 1 MB, mit wenig Speicher ein Viertel des freien. Er geht Sätze, Attributlisten, Belegung, Verzeichnisbäume und
  Namen durch, so oft, bis eine Runde nichts mehr findet.
  - *Jede Reparatur* läuft über dasselbe Protokoll wie das Schreiben: Fällt dabei der Strom aus, ist sie
    ganz da oder gar nicht, und das nächste `CHKDSK /F` macht weiter.
  - *Verzeichnisse* baut er aus den Namen neu auf, die jede Datei selbst trägt. Was sein Verzeichnis
    verloren hat, kommt nach `\FOUND.000`. Gehören Cluster zu zwei Dateien, bekommt die eine eine Kopie.
  - *Bootsektor und Anfang der `$MFT`* holt er aus ihren Kopien.
  - *Aufgeben* muss er, wenn eine Verwaltungsdatei selbst zerstört ist, etwa der Satz des
    Stammverzeichnisses. Dann ändert er daran nichts und sagt es.
  - *Nicht geprüft* werden Sicherheitsbeschreibungen (`$Secure`, `$Quota`, `$ObjId`). Laufwerke im
    Ruhezustand von Windows repariert er nicht.
  - *Beim Start* prüft AUTOCHK NTFS nur auf Wunsch (`CHKDSK /F` auf ein benutztes Laufwerk): Nach einem
    Stromausfall holt der Kernel das Protokoll nach, das genügt.
- **Start von NTFS** (`boot/ntfsboot.asm`, 8 KB in `$Boot`): sucht `ATDOS.SYS` im Baum des
  Stammverzeichnisses, auch wenn Datei oder `$MFT` zerstückelt sind. Gepackt oder verschlüsselt darf
  sie nicht sein. SYS schreibt nur den Code neu und zieht beide Kopien des Bootsektors nach; Windows auf
  demselben Laufwerk startet danach nicht mehr.

**Kosten:** HPFS 16 KB, ext 28 KB (davon 8 KB für ext4), exFAT 4 KB, NTFS 45 KB Code (davon 33 KB zum Schreiben), jeweils nur mit so einem Laufwerk; dauerhaft
0,7 KB für die Erkennung und 4 Byte je offene Datei. Beim Schreiben eine Seite je Laufwerk für
den Puffer (HPFS) bzw. das Journal (ext3). Der gepackte
Kernel wächst um 0,3 KB. `CHKDSK.EXE` hat 123 KB, `AUTOCHK.EXE` 119 KB (davon je gut 60 KB für
NTFS), `FORMAT.EXE` 45 KB und `SYS.EXE` 29 KB, geladen wird davon nur, was läuft. Prüfen braucht je
Sektor bzw. Block ein Bit, bei ext dazu gut 2 Byte je Inode: 128 KB für 500 MB HPFS, 250 KB für
300 MB ext3. In 86Box (486DX/33, AHA-1542) dauern beide Formatierungen, SYS /A auf beide und CHKDSK
für beide zusammen unter einer Minute.

NTFS braucht je Laufwerk 11 KB für den gerade gelesenen Satz, den Verzeichnisblock und die Lage der
`$MFT`; Gepacktes entpackt es ohne weiteren Speicher direkt in die Seiten des Caches. Der gepackte
Kernel wächst um 7 KB. 86Box, 486DX/33: 3 MB lesen oder 1 MB Gepacktes entpacken je höchstens 2 s,
550 Dateien mit 26 MB auf FAT kopieren 40 s; P3B-F 6 s.
Schreiben kostet dazu zwei Seiten (8 KB) je Laufwerk, nur solange geschrieben wird, und den gepackten
Kernel weitere 20 KB. Auf dem 486DX/33 in 86Box dauert `\DOS` (96 Dateien) von FAT auf NTFS und eine
Datei mit 3 MB je rund 2 s, auf dem P3B-F unter 1 s bzw. 2 s. In QEMU kostet eine kleine Datei 0,45 ms
(ext3 0,09 ms), weil Verzeichnis, Satz und Belegung einzeln geprüft und eingetragen werden.
Prüfen braucht 11 Byte je Satz der `$MFT`, ein Bit je Cluster und den Cache; mit 2 MB RAM laufen CHKDSK
und AUTOCHK noch. 86Box: Ein Laufwerk mit 98 MB ganz formatieren dauert auf dem 486DX/33 (AHA-1542) 18 s und auf dem
P3B-F (BT-958) 6 s, mit `/Q /S` unter 1 s; SYS /A 4 s bzw. 2 s.

**Grenzen:** Dateien ab 4 GB stehen im Verzeichnis, lassen sich aber
nicht öffnen. Erweiterte Attribute (EA) und Zugriffsrechte bleiben erhalten, sind aber nicht
sichtbar. Kleine Verzeichnisse und Dateien über 60 Byte, die ext4 mit `inline_data` im Inode
ablegt, liest es nicht (mke2fs schaltet das nicht ein). exFAT nur mit Sektoren zu 512 Byte.

## Nachrichten im Netz (NET SEND, POPUP)

30.12.2026: `NET SEND`, `NET NAME`, der Dienst `NETBIOS.EXE` und das Fenster „Nachrichten“ (`POPUP.EXE`) kommen aus
denselben Quellen wie in der 6.9 (`docs/NETBIOS-BOX.md`, Abschnitt 14) und reden mit ihr, mit WinPopup und mit Windows NT.

- **Weg zum Dienst:** Statt der Kernelbrücke und des gemeinsamen Segments der 6.x meldet der Dienst den Port `NETBIOS` an.
  Über die zwei Pipes laufen NCBs mit ihren Daten (`fapi/nbport.h`, Dienst `fapi/nbsrv.h`, Programme `fapi/nbapi.c`).
  Der Kernel kennt kein NetBIOS. Die DOS-Box der 7.x kann später denselben Weg nehmen.
- **Der Dienst schläft**, bis ein Paket oder ein Programm kommt (die 6.x sieht alle 20 ms nach).
- **Start:** `RUN=NETBIOS.EXE` steht in der CONFIG.SYS, ohne Netzkarte endet er gleich. Der Name des Rechners steht in `HOSTNAME`,
  die Arbeitsgruppe in `WORKGROUP`.
- **Anzeige:** In der Oberfläche kommt das Fenster, sonst eine eigene Textsitzung nach vorn. Dafür darf jetzt auch ein Programm
  ohne Konsole eine Sitzung nach vorn holen, solange dort keine Grafik steht (`NKC_NEWFRONT`).
- **Einstellungen** stehen in `WIN.INI`, Abschnitt `[Popup]` (die 7.x hat noch keine Registry).

**Kosten:** `NETBIOS.EXE` 72 KB im Speicher, `POPUP.EXE` 52 KB, solange es eine Nachricht zeigt. Geht auch mit 2 MB.

**Prüfung:** `msgtest.py` (QEMU, zwei Maschinen und `tests/netbios/nachr.py` an einer Brücke): einzeln, an die Arbeitsgruppe, an
sich selbst, zweiter Name, 340 Zeichen mit Umlauten, Antwort aus dem Fenster. `nettest.py` ruft dazu `NC -l` an: 1 MB und
sechs Verbindungen zugleich, auch mit Paketverlust. Mit Windows selbst nur in der 6.9 geprüft.

## DOS-Box

30.12.2026: `COMMAND` und DOS-Programme mit Text und VGA-Grafik laufen, auch mit XMS, EMS, Maus, Drucker, Sound Blaster und PIF-Dateien, mit `ATDOSCM.SYS` und COMMAND.COM der 6.x. `DOSBOX.EXE` ist
ein Programm in Ring 3 (`kernel7/box/`), der Kernel führt nur den Real-Mode-Code aus (`NK_VCPU`). Aufbau, Kosten,
Lücken und Prüfung: `docs/BOX-7X.md`. Zum Bauen von `ATDOSCM.SYS` braucht `kernel7/build.sh` Open Watcom
(`WATCOM=`); ohne fehlt es im Abbild.

Nebenbei: Umbenennen von einem 8.3-Namen auf einen anderen im selben Verzeichnis behält auf FAT den Platz
(vorher fand eine laufende Suche die Datei noch einmal).

## Laufwerke umwandeln (CONVERT)

30.12.2026, Auftrag des Nutzers: `CONVERT D: /FS:NTFS` macht aus einem Laufwerk eins mit einem anderen
Dateisystem, die Dateien bleiben. Es geht von jedem in jedes andere: FAT12/16/32, HPFS, NTFS, ext2, ext3 und ext4
(nicht exFAT, siehe oben; ext2, ext3 und ext4 nicht untereinander). In der 6.x gibt es je Richtung ein eigenes
Programm, hier einen einzigen Umwandler (`conv/`):

- **Ein Weg für alles:** Er benutzt die Dateisysteme des Kernels noch einmal in Ring 3 (`fat.c`, `hpfs.c`, `ext.c`,
  `ntfs.c`, mit `-DCONVERT` übersetzt), dazu die Formatier- und Prüfkerne. Aus dem alten Laufwerk wird nur gelesen,
  das neue entsteht auf demselben Platz hinter einer Zwischenschicht: Wo noch etwas vom alten steht, landet
  das Neue vorerst in einer freien Seite („Schattenseite“).
- **Dateien bleiben liegen:** Beim Anlegen bietet der Umwandler dem neuen Dateisystem genau die Cluster an, in
  denen der Inhalt schon steht. Geschrieben werden deshalb fast nur Verzeichnisse und Tabellen. Kopiert wird, was nicht
  passt (gepackte und sehr kleine Dateien bei NTFS, andere Grenzen). Die Clustergröße des neuen richtet sich danach.
- **Krummer Anfang:** ext braucht Blöcke auf geraden Grenzen. Liegen die Cluster von FAT anders und ist das Laufwerk
  zu voll zum Kopieren, beginnt die Partition danach 1 bis 7 Sektoren später (MBR, logische Laufwerke und GPT).
- **Abbrechen kostet nichts:** Bis das neue fertig und geprüft ist, gilt das alte. Zu wenig Platz oder ein Fehler
  heißt: „Das Laufwerk wurde nicht verändert.“
- **Umschalten und Stromausfall:** Eine Liste „Seite, Schattenseite“ kommt in freie Seiten, dann eine Marke in den
  Bootsektor (`conv/marke.h`). Ab da gilt das neue. Geht der Strom aus, bevor alle Schattenseiten an ihrem Platz sind,
  macht der Kernel beim Einhängen weiter (`fs.c`), oder, wenn der Rechner davon startet, der Startcode in der Marke
  (`boot/convboot.asm`, ein Sektor). Das geht beliebig oft von vorn.
- **C: und benutzte Laufwerke:** CONVERT bietet den nächsten Start an und trägt sie in `C:\AUTOCONV.LST` ein. Der Kernel
  startet dann vor allem anderen `AUTOCONV.EXE`, wie AUTOCHK ganz aus dem Speicher; danach startet der Rechner neu.
  Startfähig ist das neue Laufwerk auch (BIOS). Unter UEFI muss das Laufwerk mit `\EFI\BOOT` FAT bleiben, CONVERT sagt es.
- **Was verloren geht:** symbolische Links, Gerätedateien und erweiterte Attribute. Dann wandelt CONVERT nur mit `/NOEA`
  um. Mehrere Namen einer Datei werden Kopien. Namen, die das neue Dateisystem nicht kennt, ändert es und zeigt sie.
  Rechte (NTFS, ext) entfallen ohne Meldung. Dateien, die AT-DOS nicht lesen kann (ab 4 GB, verschlüsselt, nur bei
  OneDrive), verhindern das Umwandeln.
- **Platz:** NTFS braucht rund 1 KB je Datei, ext die Inode-Tabellen und das Journal; FAT und HPFS fast nichts.

**Berichtigt am 30.12.2026:** War das Laufwerk für HPFS zu voll, suchte CONVERT ohne Ende nach Platz; bei ext3 stand dann
„Schreibfehler“ statt „Zu wenig freier Platz“. Das Laufwerk blieb in beiden Fällen, wie es war.

**Kosten:** `AUTOCONV.EXE` 275 KB, `CONVERT.EXE` 13 KB, im Kernel 0,9 KB (gepackt) für die Marke. Nichts davon bleibt im Speicher, beim
Umwandeln reichen 4 MB RAM für die geprüften 63 MB. QEMU: 540 MB FAT32, zu 60 % voll, nach NTFS 2 s, nach ext4 3,5 s.
86Box: 98 MB FAT32 mit 252 Einträgen und 90 MB FAT16 auf dem 486DX/33 (AHA-1542) nach NTFS 10 s, nach HPFS 4 s; auf dem
P3B-F (BT-958) nach ext4 4 s, nach FAT32 2 s. C: samt Neustart gut eine Minute, das meiste davon das BIOS.

**Geprüft:** `kernel7/convtest.py` auf dem Baurechner: alle Paare, zerstückelt, halbvoll und knapp, eine Kette durch alle
Dateisysteme und zurück, Links, Attribute und Lücken, bis 3 GB; über 430 Stromausfälle an zufälliger Stelle, danach gilt
immer ganz das alte oder ganz das neue. Name, Zeit und Prüfsumme jeder Datei werden verglichen, dazu `fsck.fat`, `e2fsck`,
`tools/ntfsck.py` und `tools/hpfsck.py`. `kernel7/convboot.py` in QEMU: Datenlaufwerke im Betrieb (auch logische und GPT), C: beim
Start und zurück nach FAT, Strom weg beim Umschalten auf C: und D:, 486 mit 4 MB, UEFI. 86Box: 486DX/33
mit AHA-1542 und P3B-F mit BT-958, je C: und zwei Datenlaufwerke, danach davon gestartet. Dabei gefunden: Die
`$MFT` konnte nicht wachsen, wenn gleich dahinter genau ein 512-Byte-Cluster frei war (`ntfsw.h`, traf auch gewöhnliches
Schreiben). Nicht geprüft: echte Hardware, Windows ab 2000.

**Gegenprobe mit NT 3.51** (86Box): NT liest, kopiert und beschreibt die umgewandelten Laufwerke. Sein CHKDSK findet bei NTFS
nur die kurze `$AttrDef` (siehe oben), bei HPFS nichts, seit der Tabelle für Groß- und Kleinschreibung die Prüfsumme nicht mehr
fehlt (`docs/HPFS-NTFS.md` „Prüfsumme der Codepage-Tabelle“; betraf auch FORMAT).

## Netz

TCP/IP nach IPv4 mit Treibern für VirtIO, RTL8139 und Intel PRO/100 (Auftrag
des Nutzers, 27.12.2026: „Netzwerk mit TCP/IP“, „Und die e100. Ich mag
Intel“). Der Kernel findet die Karten am PCI-Bus selbst, `DHCP.EXE` holt die
Adresse, danach gehen `PING`, `IPCONFIG`, `TRACERT`, `NSLOOKUP` und `WGET`,
auch mit https. Die Programme sind die Quellen der 6.x.

- **Aufteilung:** Im Kernel stehen Karten, ARP, IPv4, ICMP, UDP und TCP, weil
  jedes Paket dort sonst zweimal den Ring wechseln müsste. DHCP ist ein
  natives Programm in Ring 3 (`prog/dhcp.c`), Namen löst die FAPI32-Bibliothek
  auf (`fapi/net.c`, dieselbe Schnittstelle `DosNet` wie in der 6.x).
- **CONFIG.SYS:** `RUN=DHCP.EXE` steht darin. Ohne Netzkarte endet es gleich.
  Feste Adresse: `RUN=DHCP.EXE /IP:192.168.1.7/24 /GW:… /DNS:…`, bei
  mehreren Karten mit `/IF:n`.
- **Ein Thread macht alles.** Der Interrupt der Karte hält sie nur an und weckt
  ihn. Er holt die Pakete direkt aus dem DMA-Speicher, gesendet wird direkt in
  den Puffer der Karte. Kommt trotz Paketen kein Interrupt, fragt er alle 10 ms
  nach.
- **TCP:** Neuversand nach gemessener Laufzeit, schneller Neuversand
  (NewReno), Lücken im Empfang werden aufgehoben, verzögerte Bestätigung,
  Nagle in der Fassung von Minshall (ein kurzes Paket wartet nur auf ein früheres
  kurzes; ein ACK, das Linux 40 ms zurückhält, bremst so das Schreiben auf Netzlaufwerke
  nicht mehr), zufällige Sequenznummern und Ports, Schutz gegen untergeschobene
  Pakete nach RFC 5961. Der Empfangspuffer fasst 60 KB, unter 8 MB RAM 16 KB;
  Seiten bekommt er erst, wenn Daten da sind.
- **Native API:** `NK_SOCKET`, `NK_SOCKCTL`, `NK_SENDTO`, `NK_RECVFROM`,
  `NK_NETINFO`, `NK_NETSET`, `NK_RANDOM`; ein Socket ist ein Handle, auf das
  `NK_READ`, `NK_WRITE`, `NK_WAIT` und `NK_CLOSE` gehen. Adressen haben immer
  16 Byte (IPv4 als `::ffff:a.b.c.d`), IPv6 passt später ohne neue Aufrufe.
- **Ohne Karte kostet das Netz fast nichts:** Der Kernel ist in Gruppen gebunden
  (Platten, VirtIO, Netz), eine unbenutzte wird nach dem Start frei.
- **Kartenkerne für 5.x bis 7.x** (`docs/TREIBERKERN.md`): Was nur den Chip
  betrifft, steht in `drivers/chip/*.h`, kommt von `main` und übersetzt mit
  Watcom und GCC. Der Kern wartet nicht, gibt nichts aus und belegt keinen
  Speicher; das macht die Hülle.
- **Weitere Karten seit 29.12.2026** (Auftrag des Nutzers: Treiber der 6.9 und
  der 7.x so weit wie möglich vereinheitlichen): AMD PCnet-PCI, DEC Tulip 21040
  bis 21143, VIA Rhine, SMC EPIC/100, NatSemi DP83815, Intel PRO/1000 (8254x,
  82574L), NE2000 und Nachbauten (PCI und ISA), dazu am ISA-Bus 3Com 3C509B und
  3C503, WD8003 und WD8013. Die Hülle ist für alle dieselbe
  (`drivers/netcard.h`), je Karte bleiben 45 bis 90 Zeilen. Jede Karte ist eine
  eigene Gruppe im Kernel und wird frei, wenn sie nicht steckt.
  Am ISA-Bus sucht der Kernel nur, wenn am PCI-Bus keine Netzkarte steckt, zuerst
  nach Karten, die sich durch Lesen allein erkennen lassen; die Leitung findet er,
  indem die Karte sie einmal zieht. Nicht dabei: PCnet für ISA (Busmaster, braucht
  Speicher unter 16 MB) und VL-Bus.
- **Verschlüsselung in 32 Bit** (`fapi/crypt32.c`): AES mit vier Tabellen zu
  1 KB, GHASH mit acht Bit auf einmal, Multiplikation in 32 Bit für X25519 und RSA. Die
  C-Fassung der 6.x war dafür zu langsam (Tempo unten). Hat die CPU AES-NI und PCLMULQDQ,
  nehmen WGET, SSH und SMBCLI diese (02.01.2027): AES-128-GCM 2,0 statt 25 Takte je Byte.

- **Angerufen werden** (30.12.2026): `NKN_LISTEN` und `NKN_ACCEPT`, in der FAPI32 `NET_LISTEN`
  und `NET_ACCEPT` wie in der 6.x. Bis zu acht Anrufe warten je Port, wer anklopft und nicht
  antwortet, ist nach 15 s vergessen. Ein Dienst kann nach dem Ende gleich wieder auf
  denselben Port. Dazu kam `NC.EXE` aus der 6.x.

**Grenzen:** noch keine Firewall (offen ist nur, worauf ein Programm wartet), kein IPv6, keine zerlegten IP-Pakete,
kein SACK, kein `NETSTAT`, keine Prüfung auf doppelte Adressen nach DHCP.
Von ISA-Netzkarten gilt nur die erste.

**Durchsicht des Stapels** (02.01.2027, `net/` und die Hüllen der Karten). Behoben:

- Ein UDP- oder PING-Socket wurde nach rund 700 bis 800 Paketen taub, weil die Menge der
  wartenden Daten falsch zurückgerechnet wurde.
- Kam das Ende der Gegenstelle genau am vollen Fenster an, waren im nächsten Paket alle
  TCP-Schalter gesetzt.
- Brach die Gegenstelle nach ihrem Ende ab, meldete das Lesen einen Fehler, obwohl alles da war.
- Der Neuversand konnte über das schon Gesendete hinausgehen.
- Die Fristen der DHCP-Adresse liefen nach 49 Tagen über.
- Eine Flut von Paketen konnte die Programme anhalten: Der Netz-Thread gibt jetzt nach 50 ms
  ohne Pause eine Millisekunde ab, eine Karte liefert höchstens 256 Pakete am Stück.
- PRO/1000 bot nur 11 KB Fenster an.
- Die Namensauflösung fragte einen einzelnen Server nur zweimal; gingen beide Pakete verloren,
  hieß es „Rechner nicht gefunden“. Jetzt sind es vier Versuche.

Neu sind die Fensterskalierung (RFC 7323) und Puffer nach Speicher: Empfang 64 KB, ab 60 MB RAM
256 KB, ab etwa 117 MB 1 MB je Verbindung, belegt erst bei Bedarf; Senden 64 bzw. 256 KB.
`kernel7/nethost.c` prüft den Stapel unter Linux mit ASan und UBSan: beide Enden über ein Kabel,
das verliert, vertauscht, verdoppelt und verfälscht, dazu Zufallsrahmen (in `test.sh`).

**VMXNET3** (02.01.2027, `drivers/vmxnet3.c` um den Kern `chip/vmxnet3.h` der 6.10): eigene Gruppe
im Kernel, Empfangspuffer nach Speicher. Geprüft in QEMU mit 16, 64 und 128 MB, auch mit
Paketverlust; VMware selbst noch nicht.

Geprüft (02.01.2027): `nettest.py` mit VirtIO, VMXNET3, PRO/1000, PRO/100 und RTL8139, auch mit 2 MB, UEFI
und Paketverlust; 86Box 486DX/33 mit RTL8139 und Pentium II mit PRO/100: WGET und Netzlaufwerk in beide
Richtungen mit 4 MB, Inhalt gleich.
Die Gesamtprüfung `test.sh` lief am selben Tag ohne Fehler durch.

**Kosten:** `ATDOS.SYS` wächst um 28 KB auf 161 KB. Ohne Netzkarte
bleiben davon 8 KB belegt (Aufrufe, Zufall). Mit 4 MB RAM kostet das Netz mit
RTL8139 80 KB, mit PRO/100 92 KB und mit VirtIO 120 KB, jeweils samt
`DHCP.EXE`, das im Speicher bleibt und die
Adresse erneuert. Tempo in 86Box:

| | i486DX/33 | Pentium II/233 |
|---|---|---|
| WGET 6 MB nach NUL, RTL8139 | 5,1 MB/s | 9,2 MB/s |
| dasselbe, PRO/100 | 4,3 MB/s | 11,5 MB/s |
| WGET 6 MB auf die Platte | 1,4 MB/s | 5,2 MB/s |
| WGET 1 MB mit https nach NUL (mit der C-Fassung der 6.x) | 116 KB/s (9) | 1,9 MB/s (0,15) |

**Prüfung der weiteren Karten** (29.12.2026): `nettest.py` in QEMU mit PCnet, Tulip,
PRO/1000 und NE2000 (PCI und ISA), auch mit Paketverlust. In 86Box auf dem P3B-F
DHCP, PING und drei Dateien mit 5,2 MB über WGET, zwei davon neben PING mit großen
Paketen, alle gleich: VT86C100A, VT6102, VT6105, EPIC/100, DP83815, 21040, 21143, PCnet-FAST+, 3C509B,
3C503, WD8013EBT. Den EPIC meldet 86Box jeden gesendeten Rahmen als Fehler, die
Pakete gehen trotzdem hinaus. Die 3C503 braucht einen freien Speicherbereich: liegt
dort schon das BIOS eines SCSI-Controllers, meldet der Kernel das und nimmt sie
nicht. Ungeprüft: 21140, WD8003E, 82574L und Netzkarten auf einem 486 in 86Box.

## Netzlaufwerke

`NET USE` verbindet Freigaben im Netz als Laufwerk, `NET VIEW` zeigt sie, `NET
TIME` holt die Uhrzeit (Auftrag des Nutzers, 27.12.2026: „Netzlaufwerke
(SMB)“). Das Protokoll (SMB 2.0 bis 3.1.1, NTLMv2, Signatur, Verschlüsselung)
ist die Quelle der 6.x, `apps/task_smbcli.c` und `apps/task_net.c`; sie baut
auf beiden Linien.

- **Der Dienst läuft in Ring 3**, wie in der 6.x: `NET USE` startet `SMBCLI`,
  der die Verbindung hält und die Aufträge des Laufwerks ausführt. Stürzt er ab
  oder wird er beendet, verschwindet das Laufwerk, mehr nicht.
- **Laufwerk eines Programms** (`ufs.c`): `NK_FS_ATTACH` meldet eines an,
  `NK_FS_GET` holt einen Auftrag, `NK_FS_PUT` beantwortet ihn, `NK_FS_CTL` fragt
  ab oder trennt. Der Kernel weiß dabei nichts von SMB; ebenso lassen sich später
  andere Dateisysteme in Ring 3 schreiben. `fapi/ufs.c` setzt `FAPI_UFS` der 6.x
  darauf um.
- **Seiten-Cache:** Netzdateien gehen durch denselben Cache wie lokale, daher
  laufen auch Programme direkt vom Netz. Er gilt von Öffnen bis Schließen (wie
  bei NFS): Beim Öffnen fragt der Kernel nach Größe und Zeit, hat sich etwas
  geändert, liest er neu. Beim Schließen schreibt er alles zum Server; gelingt
  das nicht, meldet es `CLOSE`. Angaben zu Namen gelten 2 s.
- **Server weg:** Der Dienst verbindet sich neu und öffnet die Dateien wieder.
  Geht das nicht, kommt ein Fehler, und er versucht es erst nach 5 s erneut.
  Antwortet der Dienst selbst nicht, gibt der Kernel nach 30 s auf.
- **Kennwort:** `NET USE` reicht es über eine Datei weiter, die der Dienst gleich
  löscht, damit der Task-Manager es nicht in der Befehlszeile zeigt. Gemerkte
  Verbindungen stellt `NET USE /RESTORE` her und fragt dabei nach dem Kennwort.
- **`DIR` meldet jetzt „Lesefehler“**, wenn ein Verzeichnis nicht lesbar ist,
  statt es leer zu zeigen, und `COPY x NUL` fragt nicht mehr nach dem
  Überschreiben.

**Grenzen:** kein Kerberos (also Anmeldung mit Kennwort, nicht über
`LOGON`), keine Sperren über das Netz hinweg, keine Dateien
über 4 GB. Namen, die es in Codepage 437 nicht gibt, sind nicht erreichbar.

**Kosten:** `ATDOS.SYS` hat 185,2 KB (vorher 177,2), SMBCLI 52, NET 36 KB
auf der Platte. Ein verbundenes Laufwerk belegt je nach Nutzung 145
bis 215 KB; nach dem Trennen bleibt rund 1 KB liegen, das nächste
Laufwerk verwendet es nach einer Minute wieder. 2 MB RAM genügen. Tempo in 86Box, 12 MB:

| | i486DX/33, 8 MB, RTL8139 | Pentium II/233, PRO/100 |
|---|---|---|
| lesen nach NUL, SMB 3.1.1 (signiert) | 440 KB/s | 3,8 MB/s |
| auf das Netz schreiben, ebenso | 400 KB/s | 3,3 MB/s |
| lesen mit `/NOSIGN` (SMB 2.1) | 2,7 MB/s | |
| `XCOPY` mit 100 kleinen Dateien auf der Freigabe | 21 s | 4,7 s |

SMB 3 signiert jede Nachricht; auf dem 486 kostet das fast die ganze Zeit. Mit
der ersten Fassung des AES-Kerns waren es 280 KB/s, die Runden stehen seitdem in
Assembler (`fapi/crypt32.c`). Wo es auf Tempo ankommt und das Netz
vertrauenswürdig ist, hilft `NET USE … /NOSIGN`, sofern der Server keine
Signatur verlangt.

Schreiben auf einen echten Linux-Rechner (nicht das Netz von QEMU, `smbtest.py -tap`), 3 MB
in QEMU: 1,4 s, vor dem 30.12.2026 5,4 s. Den Fehler hatte die 6.x auch
(`docs/NETZWERK.md`).

**Voraus lesen und schreiben** (02.01.2027, derselbe Code wie in der 6.10): Liest ein Programm
fortlaufend, schickt `SMBCLI` die nächsten Anfragen schon vorher los, höchstens so viel, wie der
Empfangspuffer der Verbindung fasst (64 KB bis 1 MB). Beim Schreiben nimmt er bis zu 512 KB an, ohne
auf den Server zu warten. Der Kernel erfährt das (`NKFO_LAZY`) und lässt beim Sichern alles wirklich
schreiben (`NKFS_SYNC`); nach dem Schließen ist es also wie bisher beim Server, ein Fehler
trifft die Datei. Nach einer Weile ohne Auftrag gibt der Dienst den Speicher zurück. Gemessen in QEMU mit
VMXNET3 und 3 ms Laufzeit zum Server: 24 MB lesen 2,5 statt 6,6 s, 6 MB schreiben 1,7 statt
2,6 s; ohne diese Laufzeit 2,1 statt 2,4 s und beim Schreiben gleich.

## USB

Auftrag des Nutzers (27.12.2026): Tastatur und Sticks. Die 7.x bedient alle vier
Arten von Controllern: UHCI und OHCI (USB 1.1), EHCI (2.0) und xHCI (3.x). In
CONFIG.SYS ist nichts einzutragen, der Kernel findet sie bei jedem Start.

- **Tastatur:** jede, die das Boot-Protokoll kann, auch hinter Hubs und mehrere
  zugleich, neben oder statt der am 8042. Die Berichte werden zu denselben
  Tastencodes, wie sie der 8042 liefert (`kbd_event` in `kbd.c`), damit gelten
  Belegung, Strg+Alt+Entf und die Systemtasten unverändert. Wiederholung (nach
  500 ms, 30 je Sekunde) macht der Kernel, die Leuchten stellt der USB-Thread.
  Der Start wartet höchstens 2 s auf USB, damit F5 und F8 schon gehen.
- **Mäuse** (28.12.2026, Auftrag des Nutzers): Der Treiber liest die
  Beschreibung, die jede Maus mitbringt, statt sich auf das Boot-Protokoll zu
  verlassen. Damit gehen das Rad, Wege über 8 Bit, Mäuse ohne Boot-Protokoll,
  Funkempfänger (mehrere Berichte in einem Gerät) und Zeiger, die Stellen
  melden (`usb-tablet`, das Proxmox einbaut). Ist die Beschreibung unbrauchbar,
  bleibt das Boot-Protokoll. Joysticks und Zusatztasten lässt er liegen; Tasten
  über drei und das waagerechte Rad auch.
- **PS/2-Tastatur neben einer USB-Maus:** Solange das BIOS seine Nachbildung für
  USB-Geräte am 8042 betreibt, fing sie am P3B-F die Antwort der Tastatur auf
  den ersten Befehl für die Leuchten ab, und die Tastatur blieb stumm. Der
  Kernel wiederholt ihn jetzt, bis er beantwortet wird (`kbd.c`).
- **Sticks** bekommen beim Stecken den ersten freien Buchstaben ab C:, beim
  Abziehen wird er frei (wie in der 6.x gewünscht). Mit und ohne
  Partitionstabelle, FAT12/16/32. Der Rest ist das SCSI der anderen
  Controller (`scsihost.c`), deshalb gehen USB-CD-Laufwerke und Kartenleser mit
  mehreren Fächern mit. FORMAT, SYS, CHKDSK und SETUP arbeiten auf
  Sticks wie auf Platten; SETUP nennt sie „USB n“. FDISK und SETUP lasen auf
  Sticks ohne Partitionstabelle den Startcode als Tabelle; jetzt erkennen sie
  solche Sticks (`no_table` in `apps/partlib.c`), SETUP warnt vor dem Löschen, und
  FDISK schreibt dort nichts. Die Änderung ist auch für die 6.x brauchbar.
- **Start vom Stick:** Liegt das Startlaufwerk an keinem anderen Controller,
  wartet der Kernel bis 15 s auf USB und macht den Stick zu C:. Das Abbild
  `atdos7-hd.img` roh auf einen Stick geschrieben startet über BIOS und
  UEFI, die Setup-CD ebenso von einem USB-CD-Laufwerk.
- **Abziehen:** Geschrieben wird sofort nach dem Schließen einer Datei, wie bei
  Disketten. Etwa 5 s später ist der Stick auch als sauber gekennzeichnet. Wer
  früher abzieht, verliert keine geschlossene Datei, aber der nächste Rechner
  bietet eine Prüfung an. Mitten im Schreiben: „E: Abgezogen, die letzten
  Änderungen sind verloren.“ Programme mit offenen Dateien bekommen Fehler,
  der Buchstabe ist sofort wieder zu haben. AUTOCHK prüft Sticks nur, wenn
  von ihnen gestartet wurde.

- **Auswerfen** (gewünscht am 02.01.2027): `EJECT E:` und im Datei-Manager
  Datenträger/Datenträger auswerfen, für USB-Sticks und CDs. Der Kernel (`blk_eject`) sieht erst auf
  allen Partitionen des Sticks nach, ob etwas offen ist (dann „noch Dateien geöffnet“, nichts
  passiert), schreibt alles, kennzeichnet die Dateisysteme als sauber und gibt alle Buchstaben frei;
  danach bekommt der Stick `START STOP UNIT`. Scheitert das Schreiben, bleibt er angemeldet. Der
  Stick kommt erst wieder, wenn er neu gesteckt wird, eine Karte im Leser, wenn sie neu liegt.
  Native API: `NK_CD` mit `NKCD_EJECT`, `NKV_EJECT` in `NK_VOLINFO` sagt, ob es geht. Ein Stick,
  von dem AT-DOS läuft, meldet immer „geöffnet“. Disketten wirft kein PC-Laufwerk per Software aus.

**Aufbau:** Eigene Treiber statt der Kerne aus der 6.x: dort dürfen die Treiber
nicht warten und bauen alles auf Rückrufe und feste Tabellen im 64-KB-Segment.
Hier wartet ein Auftrag im Thread (`xfer` in `struct hc_ops`), das macht jeden
Controller auf 330 bis 580 Zeilen kurz. Nur Daueraufträge (Tastatur, Hubs)
laufen im Interrupt. Ein Thread „USB“ meldet an und ab; je Stick gibt es einen
eigenen, damit eine anlaufende Platte nicht die Tastatur aufhält. Den xHCI
unterscheidet, dass er Adressen und Endpunkte selbst verwaltet (`open`, `setup`,
`close`, `fresh`).

`blk.c` kann jetzt Platten im Betrieb aufnehmen und wieder loslassen
(`blk_plug`, `blk_unplug`). Ein verschwundenes Laufwerk bleibt als
`struct volume` stehen, bis die letzte Datei zu ist, und danach noch 60 s, weil
ein anderer Thread es gerade in der Hand haben kann. Davon hat auch FDISK
etwas: gelöschte Partitionen geben ihren Speicher jetzt zurück.

**Kosten:** `ATDOS.SYS` wächst um 28,5 KB auf 213,7 KB. Ohne USB-Controller bleibt
davon nichts im Speicher (gemessen: ebenso viel frei wie vorher). Mit UHCI und
Tastatur sind es 36 KB, mit EHCI oder xHCI 44 KB: Code, die Listen für den
Controller (UHCI 8 KB, OHCI 4, EHCI 12, xHCI 4 und 4 je Gerät) und der Stapel
des Threads. Ein Stick braucht einen Thread mehr. Im Leerlauf sieht der Thread
zweimal in der Sekunde nach den Anschlüssen; Tastaturen, an denen niemand
tippt, machen keine Interrupts, und EHCI hält seine Liste an, wenn eine halbe
Sekunde nichts war. Tempo in 86Box, 12 MB vom Stick auf die Platte und
zurück: P3B-F an der PIIX4-UHCI je 14 s (860 KB/s), 486DX/33 an einer OPTi-Karte
(OHCI) 20 und 14 s (600 und 860 KB/s). Mehr als etwa 1 MB/s gibt USB 1.1 nicht
her.

**Grenzen:** Keine USB-Diskettenlaufwerke,
kein UAS (solche Platten können fast alle auch das alte Protokoll), nur 512 Byte
je Sektor, Sticks mit exFAT nur lesend. Low- und Full-Speed-Geräte
hinter einem USB-2.0-Hub am EHCI und SuperSpeed-Hubs sind nach Spezifikation
gebaut, aber ungeprüft: weder QEMU noch 86Box hat solche Hubs. Ebenso
ungeprüft ist echte Hardware.

## Grafik, Fenster und Maus

`GUI` startet die Oberfläche mit dem Programm-Manager (nächster Abschnitt). Sie
läuft in der Sitzung, in der man sie aufruft, und endet mit dem letzten Fenster;
danach steht dort wieder Text. `Alt+Esc` wechselt wie sonst zu den anderen
Sitzungen. Dieser Abschnitt beschreibt den Unterbau (`docs/GRAFIK-7X.md`).

| Bedienung | |
|---|---|
| Titel ziehen, Rand ziehen | verschieben, Größe ändern (nur, wo das Programm es kann) |
| Doppelklick auf den Titel oder Pfeil nach oben | ganzer Bildschirm und zurück |
| Pfeil nach unten | als Symbol unten auf den Grund, Doppelklick holt es zurück |
| Kästchen links oben, `Alt+Leertaste`, Klick auf ein Symbol | Systemmenü; ein Doppelklick auf das Kästchen schließt |
| Verschieben und Größe im Systemmenü | mit den Pfeiltasten, mit `Strg` punktweise, Eingabe oder `Esc` |
| `Alt+Tab`, `Alt+F4` | nächstes Fenster, Fenster schließen |
| `DISPLAY [1280x1024[x32]] [PROGRAMM ...]` | andere Auflösung, andere Programme; mit Parametern in Anführungszeichen: `DISPLAY "TERM EDIT A.TXT" CLOCK` |

**Aufteilung.** Der Kernel kennt keine Fenster und keine Karte. Er gibt einem
Programm die Grafikkarte (`NK_CREATE(NKO_DISPLAY)`), blendet ihm Register und
Bildspeicher ein und liefert Tasten und Maus seiner Sitzung. Alles andere macht
der Anzeigedienst `DISPLAY.EXE` in Ring 3:

| Teil | Datei |
|---|---|
| Karte vergeben, Eingaben, Wechsel zwischen Text und Grafik | `display.c`, `cons.c` |
| Textmodus der VGA sichern und wiederherstellen | `x86/vga.c` |
| Maus am PS/2-Anschluss und am USB, auch Tabletts | `drivers/mouse.c`, `drivers/usbmouse.c` |
| Dienste unter einem Namen (`NK_PORT`, `NK_CONNECT`, `NK_ACCEPT`) | `port.c` |
| Fenster, Rahmen, Zeiger | `display/server.c` |
| Karten: Matrox, S3, Cirrus Logic, VMware SVGA II, Standard-VGA und VirtIO von QEMU, Bild der UEFI-Firmware | `display/cards.c` |
| Kerne der Matrox, S3, Cirrus und VMware, auch für die 6.x übersetzbar | `drivers/chip/mga.h`, `s3v.h`, `s3t.h`, `cl.h`, `vmsvga.h` |
| Aufträge und Ereignisse zwischen Programm und Dienst | `include/display.h` |
| Bibliothek und Programme: Textfenster, Uhr, Prüfbild | `prog/dsp.c`, `term.c`, `clock.c`, `wintest.c` |
| Menüs, Dialoge, Knöpfe, Listen, Felder | `prog/ui.c`, Dateiauswahl `prog/uifile.c` |
| Aussehen: Farben, Rahmen, Bilder in den Titeln | `include/look.h` |
| Schrift der Oberfläche (AT Sans, normal und fett) | `display/uifont.c` aus `tools/mkuifont.py` |

- **Kein Bild im RAM.** Der Dienst schneidet jeden Auftrag an dem ab, was
  darüber liegt, und zeichnet sofort. Wird etwas frei, füllt er es mit der
  Grundfarbe des Fensters und bittet das Programm, es neu zu zeichnen.
- **Verschieben macht die Karte**, neu gezeichnet wird nur, was vorher
  verdeckt war.
- **Niemand hält den Dienst auf.** Liest ein Programm seine Ereignisse nicht,
  bekommt es sie später; schickt es Unsinn, wird nur seine Verbindung beendet.
- **Aussehen** (Wunsch des Nutzers, 27.12.2026): Vorgabe ist NT 3.51 – Titel in der
  Mitte, Systemmenü links, Pfeile, fette Menüs, weißer Arbeitsbereich, grauer
  Grund. Das zweite, „AT-DOS“, ist die erste Fassung dieser Oberfläche.
  Umgeschaltet wird im laufenden Betrieb für alle Fenster, im Programm-Manager
  unter „Optionen“; gemerkt als `Look=` in `ATPROG.INI`. Ein weiteres Aussehen
  ist eine Zeile in `LOOK_TABLE`.
- **Zwischenablage:** Sie liegt im Dienst, Text in CP437 bis 1 MB (`DM_PUT`,
  `DM_GET`; `dsp_put_text`, `dsp_get_text`), und überlebt das Programm, aus dem der
  Text kommt. Sie belegt nur so viel, wie darin steht.
- **Textprogramme im Fenster** (`TERM`): Der Kernel führt ihren Bildschirm wie bei
  jeder Sitzung, `TERM` malt nur, was sich geändert hat. CMD, EDIT und alle
  anderen laufen darin unverändert. Mit der Maus markiert man ein Rechteck, ein
  Doppelklick nimmt ein Wort; Eingabe oder `Strg+C` kopiert, `Strg+Umschalt+V` fügt ein,
  die rechte Taste zeigt beides als Menü. Eingefügt wird, so schnell das Programm liest
  (die Konsole nimmt 63 Tasten im Voraus), was man dabei tippt, kommt dahinter.
- **Fensterliste** (`DM_TASKS`, `DM_TASK`): alle Hauptfenster mit Titel, Zustand und
  Nummer des Programms, für jeden Task-Manager. Die Nummer nennt `NK_ACCEPT`.
- **Absturz:** Endet der Dienst unerwartet oder hält der Kernel mit einer
  Meldung an, erscheint der Text im stehenden Grafikbild. Ein neuer Start von
  `GUI` und dessen Ende stellen auch den Textmodus wieder her. Der Zeiger der
  Karte bleibt bis dahin stehen, der Kernel kennt die Karte nicht.
- **Wechsel:** Der Dienst hat eine Sekunde, um die Karte fertig werden zu
  lassen, dann geht es ohne ihn weiter.

**Karten.** Matrox Millennium, Millennium II und Mystique mit 16 Bit je Punkt
(Vorgabe) oder 32: 640×480, 800×600, 1024×768 (Vorgabe) und 1280×1024. Wieviel Speicher
die Karte hat, misst der Dienst. Die Standard-VGA von QEMU und Proxmox kann jede
Größe, ebenso deren VirtIO-Karte („VirtIO-GPU“), die der Dienst wie die
Standard-VGA bedient. Bei UEFI gilt auf jeder Karte die Auflösung der Firmware. Auf anderen
Karten sagt `GUI`, dass es noch keinen Treiber gibt.

Die Register der Matrox sind in den Datenblättern und im X.Org-Treiber
`xf86-video-mga` (MIT) nachgelesen, kein Code übernommen.

**S3** (Auftrag des Nutzers, 28.12.2026): ViRGE, ViRGE/DX und /GX, ViRGE/VX,
ViRGE/GX2 und Trio3D/2X, alle mit 2D-Einheit und Mauszeiger der Karte.

| Karte | 16 Bit je Punkt | 32 Bit je Punkt |
|---|---|---|
| ViRGE | bis 1024×768 | bis 800×600 |
| ViRGE/DX, /GX, /VX | bis 1280×1024 | bis 800×600 |
| ViRGE/GX2, Trio3D/2X | bis 1280×1024 | bis 1024×768 |

- 1280×1024 und 1024×768 mit 32 Bit brauchen 4 MB auf der Karte. Was nicht geht,
  lehnt der Dienst ab, der Textmodus bleibt.
- Die 2D-Einheit kennt höchstens 16 brauchbare Bit je Punkt. Mit 32 Bit füllt und
  verschiebt sie doppelt so viele Punkte, Text und Bilder schreibt dann der
  Prozessor in den Bildspeicher.
- Nach dem Start ist das Registerfenster der Karte meist aus. Eingeschaltet wird
  es über die VGA-Ports (`NKDI_PORTS`, siehe unten), nur für diesen Augenblick.
- Nachgelesen im X.Org-Treiber `xf86-video-s3virge` (MIT) und in `S3VIRGE.SYS`
  der 6.x, kein Code aus X.Org übernommen.
- Geprüft in 86Box: auf dem P3B-F alle fünf Karten, jede in mehreren Auflösungen mit
  16 und 32 Bit (Prüfbild Punkt für Punkt, Verschieben, Sitzungswechsel, zurück in
  den Text), ViRGE und DX auch mit 2 MB, auf dem 486DX/33 die ViRGE. Nicht dabei: die ViRGE/GX (gilt als DX), echte Karten, die
  Trio3D ohne 2X (füllt laut X.Org fehlerhaft, wird abgelehnt).

**Ältere S3 und Cirrus Logic** (Auftrag des Nutzers, 28.12.2026): typische Karten
eines 486 mit PCI, alle mit 2D-Einheit und Mauszeiger der Karte, 16 Bit je Punkt.

| Karte | mit 1 MB | ab 2 MB |
|---|---|---|
| S3 Trio64, Trio64V+, Trio64V2 | 800×600 | 1024×768 |
| S3 Trio32 | 800×600 | 800×600 |
| Cirrus GD5434, GD5436, GD5446, GD5480 | 800×600 | 1024×768 |
| Cirrus GD5430, GD5440, GD5434-4 | 800×600 | 800×600 |

- Ohne Angabe nimmt `DISPLAY` 1024×768, und wenn die Karte das nicht kann, 800×600
  oder 640×480. Eine ausdrücklich verlangte Auflösung lehnt es ab, wenn sie nicht geht.
- **Ports in Ring 3.** Diese Karten zeigen ihre Register nicht oder nur zum Teil im
  Speicher. `NKDI_PORTS` erlaubt dem, dem die Anzeige gehört, `IN` und `OUT` auf
  3C0h–3DFh und xxE8h–xxEBh ab 42E8h (und die eigenen Ports der Karte, siehe VMware), sonst nichts und niemandem: Die Bitmap steht hinter dem
  TSS und gilt nur, solange der Anzeigedienst rechnet. Sie kostet 8 KB, nur
  mit diesen Karten; ein Aufruf des Kernels je Register wäre auf dem 486 vielfach teurer.
  Endet oder stürzt der Dienst ab, ist es wieder verboten.
- Kerne: `s3t.h` für die Trio-Karten; Bildtakt, Sichern des Textmodus und Zeiger teilt er mit
  der ViRGE (`s3v.h`). `cl.h` für Cirrus. Nachgelesen in den X.Org-Treibern `s3` und
  `cirrus` (MIT) und in `CIRRUS.SYS` der 6.x, kein Code aus X.Org übernommen.
- Der Trio32 meldet sich am PCI-Bus auch als Trio64, unterschieden wird er an CR2Eh.
- Die Einheit der Cirrus beschneidet nicht und kennt keinen Zeiger halb über dem linken
  oder oberen Rand: Beides rechnet der Dienst. Was sie von den Bits eines Textes nicht
  mehr braucht, landet im Bildspeicher; deshalb gehen sie an eine freie Stelle.
- Geprüft in 86Box: Trio32, Trio64 (1, 2 und 4 MB), Trio64V+, Trio64V2, GD5430,
  GD5434, GD5436, GD5446, GD5480 auf dem P3B-F, Trio64, GD5434 und GD5440 auf dem 486DX/33 – Prüfbild
  Punkt für Punkt, Verschieben, Sitzungswechsel, zurück in den Text. In QEMU die
  Cirrus (`-vga cirrus`) mit der ganzen Fensterprüfung.
- Nicht dabei: Karten am VL-Bus und ISA (der Kernel sucht nur am PCI-Bus), die S3
  Vision und 801 bis 928 (anderer DAC je Hersteller), GD5426 bis GD5429, echte Karten.

**VMware SVGA II** (Auftrag des Nutzers, 29.12.2026: AT-DOS in VMware Fusion):
derselbe Kern wie in der 6.9 (`chip/vmsvga.h`, dort `VMSVGA.SYS`).

- Nur beim Start über das BIOS. Über UEFI zeigt der Dienst wie bei jeder Karte
  das Bild der Firmware (Auflösung von dort, Zeiger malt der Dienst).
- True Color in jeder Auflösung, die die Karte nimmt (Vorgabe 1024×768). Der
  Prozessor zeichnet, die Karte verschiebt Bereiche und zeigt den Mauszeiger des
  Gastgebers. Kann sie keinen Zeiger (QEMU ohne passende Anzeige), malt ihn der
  Dienst (`card_vmw0`).
- Die Register liegen hinter zwei Ports, deren Lage in der BAR steht:
  `NKDI_PORTS` gibt deshalb auch die 16 Ports ab der ersten Port-BAR der Karte
  frei (`bar[n].base`, `size` 0).
- Neue Funktion `flush` je Karte, vor jedem Warten des Dienstes: Karten, die den
  Bildspeicher nicht laufend anzeigen (QEMU), erfahren so, was sich geändert
  hat; VMware meldet `VMS_CAP_TRACES` und braucht das nicht. Steht eine andere
  Sitzung vorn, meldet der Dienst alle 100 ms das ganze Bild, denn der Kernel
  schreibt den Text selbst hinein.
- Endet der Dienst unerwartet, steht der Text danach im Bildspeicher, die Karte
  von QEMU zeigt ihn über VNC aber erst nach der nächsten Meldung (`traces`
  fehlt dort); `screendump` sieht ihn immer.
- Geprüft in QEMU (`-vga vmware`) mit der Fensterprüfung (`guitest.py`, 16 von 17
  Läufen ohne Fehler; im einen, neben einem laufenden Bau, fehlte der Text nach
  `KILL DISPLAY`, die Ursache ist nicht gefunden), Programm-Manager, WINFILE, Einrichten von
  der CD an AHCI und Netz mit E1000. In VMware selbst nicht.

**Kosten.** Ohne Grafikkarte am PCI-Bus wird der Teil im Kernel (8 KB) nach dem
Start wieder frei. Der Dienst braucht 80 KB (die Kerne der S3 und
Cirrus machen das Programm 15 KB größer), ein Textfenster 28 KB (dazu das
Programm darin), die Uhr 32. Im Leerlauf schläft alles; die Uhr sieht viermal in
der Sekunde nach der Zeit. Rechenzeit der CPU für Programm, Dienst und Karte
zusammen, 86Box, 1024×768 mit 16 Bit (S3 ViRGE auf dem 486 und Trio3D/2X auf dem
Pentium II ebenso schnell, nur Verschieben kostet 0,25 und 0,04 ms, weil es in
Streifen läuft):

| | 486DX/33, Millennium | Pentium II/233, Mystique |
|---|---|---|
| Fläche 480×360 füllen | 26 µs | etwa 1 µs |
| 480×344 verschieben | 45 µs | etwa 3 µs |
| Zeile mit 60 Zeichen | 1,0 ms | 0,05 ms |
| Bild 128×64 | 19 ms | 1,6 ms |

Trio64 und GD5434 auf dem 486DX/33: Zeile mit 60 Zeichen 0,85 und 1,3 ms, Bild 5,6
und 15 ms, Verschieben unter 0,1 ms. Eine Fläche kostet auf der Trio64 1 ms, denn
dort wartet der Dienst mit, bis die Schlange der Karte wieder Platz hat.

Gemessen ist, bis alles bei der Karte ist, nicht, bis sie fertig gezeichnet hat.

**Grenzen:** Der Dienst selbst hat zwei Schriften in je einer Größe, die Zwischenablage kennt nur
Text; `include/display.h` ist seit dem 31.12.2026 festgeschrieben.
Der Bildspeicher wird gepuffert beschrieben, wo die CPU das über PAT kann
(ab Pentium III), auf älteren ungepuffert; die MTRR nutzt der Kernel nicht. Der
Matrox macht das nichts aus, sie zeichnet selbst.

## Programm-Manager

Auftrag des Nutzers, 27.12.2026. `PROGMAN.EXE` ist die erste Oberfläche der 7.x:
Gruppen mit Symbolen, Aussehen wie NT 3.51 oder wählbar, Bedienung wie der
Programm-Manager der 6.x.

| Bedienung | |
|---|---|
| Doppelklick oder Eingabe | starten |
| Symbol ziehen (mit `Strg`: kopieren), `F7`, `F8` | in eine andere Gruppe |
| Symbol innerhalb der Gruppe oder das Symbol einer Gruppe ziehen | an diese Stelle; mit „Automatisch anordnen“ rücken sie in Reihen |
| Optionen, „Automatisch anordnen“ (Vorgabe an); Fenster, „Symbole anordnen“ | wie Windows 3.1 |
| Datei | Neu, Öffnen, Löschen, Eigenschaften (`Alt+Eingabe`), Ausführen, Standardgruppen, Beenden |
| Fenster, `Umschalt+F5`, `Umschalt+F4` | Gruppen überlappend oder nebeneinander |
| Beenden, `Alt+F4` | zurück zum Text, ausschalten oder neu starten |

- **Gemerkt** wird alles in `C:\DOS\ATPROG.INI`, im Format der 6.x: Eine Datei
  von dort gilt weiter, fremde Abschnitte bleiben stehen. Geschrieben wird erst
  neu, dann umbenannt; ein Stromausfall kostet höchstens die letzte Änderung.
- **Autostart:** Was in der Gruppe „Autostart“ liegt, startet mit der Oberfläche.
- **Was für ein Programm es ist, erkennt er selbst.** Programme mit Fenster haben
  einen Abschnitt `.atdos` (`struct dsp_about`: Symbol und Kennzeichen, erzeugt von
  `mksym.py`). Alle anderen startet er in einem Textfenster, das nach dem Ende
  stehen bleibt, bis man die Ausgabe gelesen hat.
- **Tastenkombinationen** (28.12.2026) wirken in allen Fenstern: Das Programm startet
  oder kommt nach vorn. Eingestellt werden sie unter „Eigenschaften“ durch Drücken;
  doppelte meldet der Dialog. Ein Programm hinterlegt seine Tasten einmal beim Dienst
  (`DM_KEYS`) und schläft, bis eine davon kommt (`DE_HOT`). AltGr gilt nicht als
  Strg+Alt, `AltGr+Q` bleibt also ein @. Format wie in der 6.x und in `.GRP`.
- **Gruppen aus Windows 3.x** (28.12.2026): aus einer `PROGMAN.INI` oder einzelnen
  `.GRP`-Dateien (`prog/grpfile.c`), mit Verzeichnis, Tasten und „Als Symbol“. Liegt
  beim ersten Start eine `C:\DOS\PROGMAN.INI` da, geht das von selbst. Was schon da ist,
  kommt nicht doppelt; beschädigte Dateien liefern, was lesbar ist.
- **DOS- und Windows-Programme** erkennt er am Kopf der Datei und sagt, dass sie in der
  7.x noch nicht laufen (`prog/run.c`, auch im Datei-Manager).
- **Einschränkungen** wie in Windows 3.1: `[Restrictions]` in `ATPROG.INI` oder
  `PROGMAN.INI` mit `NoRun`, `NoClose`, `NoSaveSettings`, `NoFileMenu`, `EditLevel`.
- **Nichts geht still verloren:** Ein Textfenster, in dem unter CMD noch ein Programm
  läuft, fragt vor dem Schließen. Vor dem Beenden bittet der Dienst alle Programme,
  sich zu schließen, und jedes darf widersprechen.
- **Ausschalten ohne ACPI:** Der Kernel nimmt dem Dienst die Karte ab, damit
  „Der Rechner kann jetzt ausgeschaltet werden“ zu sehen ist (in 86Box gefunden).

**Aufteilung.** Der Dienst bleibt neutral: Er kennt nur Fenster ohne Rahmen
(`DW_POPUP`), sperrende Fenster (`DW_MODAL`), Symbole und die zweite Schrift.
Menüs und Dialoge zeichnet das Programm mit `prog/ui.c`, die Gruppen der
Programm-Manager selbst. `ui.c` ist die Grundlage für weitere Programme mit
Fenster und noch nicht festgeschrieben.

**Kosten** (486, 32 MB, `MEM /C`): Dienst 68 KB, Programm-Manager 88, ein
Textfenster 40 (dazu CMD und das Programm darin). Mit Kernel, CMD und Cache sind
1,8 MB belegt; in QEMU startet die Oberfläche auch mit 2 MB, dann bleibt aber nur noch
Platz für kleine Programme. Vom Tastendruck bis zum fertigen Bild, 86Box,
1024×768 mit 16 Bit:

| | 486DX/33, Millennium | Pentium II/233, Millennium II |
|---|---|---|
| Menü auf | 0,07 s | 0,07 s |
| Dialog „Eigenschaften“ | 0,09 s | 0,08 s |
| Gruppen neu anordnen | 0,08 s | 0,08 s |

Der größte Teil davon ist die Übertragung der Taste in den Emulator.

Stand 28.12.2026 (`MEM /C` auf beiden Maschinen gleich): Dienst 100 KB, Programm-Manager
144, Textfenster 52. Tastenkombinationen, Windows-Gruppen und Einschränkungen kosten
davon rund 9 KB im Programm-Manager und unter 1 KB im Dienst, Kopieren und Einfügen
5 KB je Textfenster. Eingelesene Dateien werden sofort wieder frei. Wartende
Tastenkombinationen kosten keine Rechenzeit.

**Grenzen:** Die Symbolbilder in `.GRP`-Dateien werden nicht übernommen, das Symbol
kommt aus dem Programm. Befehle, die CMD selbst ausführt, brauchen `CMD /C` davor.

## Datei-Manager und Editor

Auftrag des Nutzers, 27.12.2026. Beide liegen in der Hauptgruppe und laufen auch
allein (`WINFILE [VERZEICHNIS]`, `NOTEPAD [DATEI]`).

**`WINFILE.EXE`** ist der Datei-Manager von Microsoft (Auftrag des Nutzers,
27.12.2026: „den winfile von ms auf fapi bauen“), aus dem MIT-Quelltext von Windows
NT 4.0, deutsch und als Programm der FAPI32, ohne Win32. Herkunft, Änderungen und was
fehlt: `kernel7/winfile/README.md`. Er ersetzt die eigene Fassung vom selben Tag.

| Bedienung | |
|---|---|
| Doppelklick auf ein Laufwerk, Fenster/Neues Fenster | mehrere Verzeichnisse in einem Programm, nebeneinander, überlappend oder als Symbol |
| Doppelklick, Eingabe | Verzeichnis öffnen, Programm starten, alles andere im Editor |
| Ziehen auf Verzeichnis, Laufwerk oder ein anderes Fenster | verschieben auf demselben Laufwerk, sonst kopieren; `Strg` kopiert, `Umschalt` verschiebt immer |
| `F7`, `F8`, `Entf`, `Alt+Eingabe` | verschieben, kopieren, löschen, Eigenschaften; umbenennen im Menü Datei |
| `F9` | Datei in die Zwischenablage |
| `Strg`- und `Umschalt`-Klick, Datei/Dateien auswählen | mehrere auswählen |
| `+`, `-`, `*`, `Strg+*` im Baum | Zweige ein- und ausblenden |
| `Tab`, `F5` | andere Seite, neu lesen |
| Datei/Suchen | findet Dateien in allen Verzeichnissen darunter, das Ergebnis ist ein Fenster wie die anderen |
| Datenträger | bezeichnen, formatieren (`FORMAT` in einem Textfenster), auswerfen (USB-Stick, CD; die Fenster des Laufwerks gehen zu) |

- Gelesen, gesucht und kopiert wird in eigenen Threads: Das Programm bleibt
  bedienbar, während eine Diskette anläuft. „Abbrechen“ wirkt nach der laufenden Datei.
- **Ersetzt wird erst, wenn die Kopie fertig ist:** Sie entsteht unter anderem Namen
  und tritt dann an die Stelle der alten Datei.
- Fenster, Ansicht, Schrift und Leisten stehen in `C:\DOS\WINFILE.INI`.

**`NOTEPAD.EXE`**: Texte bis 1 MB. Den Zeichensatz (DOS, Windows, UTF-8) und die
Zeilenenden erkennt er beim Öffnen und behält sie beim Speichern bei. Steht etwas
darin, das CP437 nicht kennt, lässt sich die Datei nur ansehen, damit nichts
verlorengeht. `Strg+Z/X/C/V`, Suchen mit `Strg+F` und `F3`, Uhrzeit mit `F5`,
rechte Maustaste. Gespeichert wird erst neu, dann getauscht.

Programme finden und starten beide Manager mit derselben Datei (`prog/run.c`);
`NOTEPAD` ist ein Programm der FAPI32 mit Fenstern aus `prog/ui.c`.

**Kosten:** Der Editor braucht 80 KB, eine große Datei kommt dazu. Der Datei-Manager
braucht 368 KB (196 KB Code, 68 KB Daten, 104 KB für Fenster, Texte und Threads),
die eigene Fassung kam mit 80 KB aus; das ist der Preis des Originals. Er läuft mit
4 MB. 44 Dateien mit zusammen 1 MB kopiert er in 86Box auf dem 486DX/33 in weniger
als drei Sekunden. Vom Tastendruck bis zum fertigen Bild, 86Box, 1024×768 mit 16 Bit:

| | 486DX/33, Millennium | Pentium II/233, Millennium II |
|---|---|---|
| Editor: Buchstabe | 0,04 s | 0,02 s |
| Editor: einfügen | 0,08 s | 0,06 s |

**Grenzen:** Zuordnungen von Endungen stehen fest in `prog/run.c` (`.HLP`, `.WAV`, `.MID`,
`.RMI`, `.AVI`), kein Umbruch im Editor.

## Rechner, Solitär, Zeichentabelle, Kalender, Task-Manager

28.12.2026: die ersten Programme der Oberfläche der 6.x unter der 7.x, übersetzt aus
denselben Quellen (`apps/task_calc.c`, `task_sol.c`, `task_charmap.c`,
`task_calendar.c`, `task_taskmgr.c`; Abweichungen unter `#ifdef FAPI32`). Der
Programm-Manager führt sie in „Zubehör“, „Spiele“ und „Hauptgruppe“; eine vorhandene
`ATPROG.INI` bekommt sie über Datei/Standardgruppen. Bedienung wie in der 6.x
(`docs/GUI-NATIV.md`).

- **Kalender** haben das Format der 6.x (und von Windows 3.1), Texte darin sind ANSI.
- **`TASKMGR`** zeigt die Fenster aller Programme, die Prozesse und die Leistung. Ein
  Programm, das seit 5 s nicht antwortet, steht dort mit „Keine Rückmeldung“ und lässt
  sich sofort beenden. Dafür fragt der Anzeigedienst nach, aber nur, solange der
  Task-Manager die Liste holt; im Leerlauf kostet es nichts. `Strg+Umschalt+Esc` öffnet
  weiter `TASKMAN` in einer eigenen Sitzung: Der kommt auch dran, wenn die Oberfläche
  selbst steht. Prioritäten lassen sich in der 7.x noch nicht ändern.

| Speicher (KB), Code und Daten | |
|---|---|
| Rechner | 164 |
| Solitär (mit den Bildern der Karten) | 292 |
| Zeichentabelle | 128 |
| Kalender | 160 |
| Task-Manager | 156 |

Davon ist die Fensterbibliothek in jedem Programm einzeln enthalten; gemeinsam benutzen
können sie sie erst mit ladbaren Bibliotheken. Auf dem 486DX/33 (86Box) braucht der
Task-Manager 5 % der Rechenzeit, wenn er jede Sekunde neu liest.

**Grenzen:** Die Uhr und der Editor bleiben die eigenen der 7.x, sie
brauchen weniger Speicher.

## Festplatten-Manager, CONFIG.SYS, Paintbrush, Kartei, Spiele

30.12.2026 (Wunsch des Nutzers „Weitere Programme der Oberfläche“): sechs weitere
Programme der 6.x aus denselben Quellen. Der Programm-Manager führt sie in „Verwaltung“,
„Zubehör“ und „Spiele“; eine vorhandene `ATPROG.INI` bekommt sie über
Datei/Standardgruppen.

- **Festplatten-Manager** `DISKMAN.EXE` (`apps/task_diskman.c`): Partitionen anlegen,
  löschen und formatieren, MBR und GPT, dazu ext4 und NTFS. Geschrieben wird erst mit
  „Anwenden“. „Verlängern“ und „Einhängen“ fehlen: Kein Dateisystem der 7.x kann schon
  wachsen, und die Buchstaben vergibt der Kernel. War das Dateisystem beim Start auf
  keiner Platte, hat der Kernel es weggelassen; dann ist die neue Partition erst nach
  einem Neustart benutzbar, und das Programm sagt es.
- **CONFIG.SYS bearbeiten** `CFGEDIT.EXE` (`apps/task_cfgedit.c`), mit Neustart auf Wunsch.
- **Minesweeper, Reversi** (`apps/task_winmine.c`, `apps/task_reversi.c`, Herkunft dort): seit
  31.12.2026 dieselben Programme wie in der 6.9.
- **Paintbrush, Kartei** (`osfree/`, Herkunft und Lizenzen in
  `osfree/README.md`) sind Win16-Programme. `kernel7/osfree/` macht daraus Programme der
  FAPI32: `windows.h` bildet die paar Aufrufe von Windows auf `Gui...` ab, `gdi.c` und
  `commdlg.c` ergänzen, was die Bibliothek nicht hat (Regionen, Füllen, Strecken, DIBs,
  Farbdialog), `rc.py` übersetzt die Ressourcen. Das ist kein Win32 und kein Weg für
  fremde Programme. Beide sind hier deutsch, `.BMP` und `.CRD` öffnen im passenden.
- **Bilder in der Zwischenablage:** Der Dienst hält jetzt Text oder ein Bild (`DK_DIB`),
  höchstens 1 MB. Paintbrush legt sie ab, das Schreibprogramm fügt sie ein.
- **Mehrzeiliges Eingabefeld** `gui/edit.c`: nur in Programmen, die es brauchen
  (`-Wl,-u,med_proc`).
- **Tasten gehören zur Nachricht:** Umschalt, Strg und Alt gelten jetzt so, wie sie beim
  Drücken standen. Vorher zählte der letzte Zustand; war ein Programm beschäftigt, ging
  `Strg+A` verloren, wenn die Taste schon wieder los war. Aufgefallen in 86Box auf dem 486,
  betraf alle Programme mit `libgui32.a`.

| Speicher (KB), Code, Daten und Bilder | |
|---|---|
| Festplatten-Manager | 208 |
| CONFIG.SYS bearbeiten | 164 |
| Paintbrush (Bild 400 x 300, wächst mit dem Bild) | 380 |
| Kartei | 160 |

**Grenzen:** Paintbrush malt mit höchstens 256 Farben; ein Foto wird beim Öffnen auf 216
Farben gerastert und auch so gespeichert. Der Zeiger ist immer der Pfeil. Gedruckt wird
ohne Rückfrage auf dem Standarddrucker. Nicht dabei: Registrierungs-Editor (die 7.x hat
keine Registrierung). Der PIF-Editor kam mit Stufe 2 der DOS-Box dazu (`docs/BOX-7X.md`).

### Makrorecorder

30.12.2026: `RECORDER.EXE` der 6.x aus derselben Quelle (`apps/task_recorder.c`). Seine
`.REC`-Dateien sind in beiden Linien gleich und laufen hier wie dort.

- **Aufzeichnen und Abspielen macht der Anzeigedienst** (`display/server.c`, Aufträge
  `DM_JOURNAL`, `DM_PLAY`, Meldungen `DE_JTOP`, `DE_JMOUSE`, `DE_JKEY`, `DE_JEND`), an der
  Stelle, an der die Eingaben des Kernels ankommen. So gilt es für jedes Fenster, auch für
  Textfenster (`TERM`); in der 6.x geht das dort nicht. Die `GuiJournal*`-Aufrufe setzt
  `gui/journal.c` darauf um, samt den Tastennummern der 6.x.
- **Kein Überholen:** Nach jeder Eingabe fragt der Dienst das Programm im Vordergrund
  (`DE_SYNC`), und es antwortet (`DM_SYNC`), sobald es nichts mehr zu tun hat. Erst dann
  kommt die nächste, höchstens 3 s später. Ein Makro im Tempo „schnell“ läuft so auf einem
  486 ohne feste Wartezeiten und ohne verlorene Tasten.
- **Abbruch:** Strg+Untbr nimmt der Dienst selbst an, auch wenn das Programm hängt. Endet
  der Recorder oder stürzt er ab, hören Aufnahme und Wiedergabe auf, gedrückte Maustasten
  werden losgelassen. Während der Wiedergabe gelten Maus und Tastatur nicht.
- **Fenster wiederfinden:** über Programm und Titel. Stimmt der Titel nicht genau, nimmt
  er das vorderste Fenster des Programms (die Klasse aus der 6.x zählt nicht).
- **Kosten:** im Dienst 2 KB Code und 1,2 KB Daten, ohne laufende Aufnahme je Eingabe ein
  Vergleich; der Recorder selbst belegt 212 KB, solange er läuft.
- **Grenzen:** Sitzungen im ganzen Bild (Alt+Esc) werden nicht aufgezeichnet. Es kann nur
  ein Recorder zugleich aufnehmen oder abspielen. Kennwörter gehören nicht in Makros: Sie
  stehen lesbar in der Datei.

Prüfung `kernel7/macrotest.py`: aufnehmen mit Tasten und Maus, Fenster verschieben,
abspielen, sichern, eine Datei nach Art der 6.x laden, Endlosschleife abbrechen, Aufnahme
verwerfen, Text und `.REC` auf der Platte ansehen. QEMU, 486 mit 4 MB und UEFI, 0 Fehler;
reine Programmlogik, daher ohne 86Box.

## Schreibprogramm, Terminal, Schriften

28.12.2026: `WRITE.EXE` und `TERMINAL.EXE` der 6.x aus denselben Quellen
(`apps/task_write.c`, `task_terminal.c`), dazu alles, was sie vom System brauchen.
Der Programm-Manager führt beide in „Zubehör“; Datei/Ausführen und der Datei-Manager
öffnen `.WRI`, `.TRM` und `.CAL` mit ihrem Programm, andere Texte mit dem Editor.

- **Schriften in jeder Größe:** Ein Programm, das `GuiFontList` oder `GuiChooseFont`
  ruft, bekommt `gui/font.c` dazu. Es liest `C:\DOS\FONTS\*.TTF` selbst und schickt dem
  Dienst fertige Punkte; der kennt weiter keine Dateiformate. Mitgeliefert sind AT Sans,
  AT Serif und AT Mono in vier Schnitten (`fonts/`, OFL), eigene TrueType-Schriften
  einfach dazulegen. Das Hinten rechnet dieselbe Datei wie in der 6.x (`gui/ttint.c`).
  Wer nichts davon ruft, behält die zwei Schriften des Dienstes und zahlt nichts.
- **Schriftdialog** `GuiChooseFont` (`gui/fontdlg.c`), Aufteilung wie Windows 3.1.
- **Lizenz:** `gui/font.c` und `gui/ttint.c` sind reine GPL ohne die Ausnahme des SDK.
  Vor einem SDK der 7.x muss der Nutzer entscheiden, ob sie die Ausnahme bekommen oder
  in eine eigene Bibliothek kommen.
- **Serielle Anschlüsse** (`drivers/serial.c`): COM1 bis COM4 an den üblichen Adressen,
  8250 bis 16550A, bis 115200 Baud. Gesucht wird erst beim Öffnen, zuerst nur lesend.
  Beides läuft über Interrupts: Empfang 4 KB (nur solange offen), Senden 1 KB. RTS/CTS
  und XON/XOFF hält der Kernel beim Senden ein.
  Native API: `NK_CREATE` mit `NKO_SERIAL` und dem Anschluss 0 bis 3, dann `NK_READ`,
  `NK_WRITE`, `NK_WAIT` und `NK_SERIAL` für Teiler, Format und Leitungen
  (`struct nk_serial`). Unter der FAPI32 `DosOpen("COM1")` und `DosComCtl` wie in der 6.x.
- **Named Pipes der FAPI32** (`fapi/npipe.c`): `DosMakeNmPipe`, `DosConnectNmPipe`,
  `DosDisConnectNmPipe`, `DosQNmPipeState`, Kunden über `DosOpen("\\PIPE\\...")`. Sie
  sitzen auf den Anschlüssen der nativen API (`NK_PORT`). Nur Byte-Pipes: Nachrichten,
  `DosPeekNmPipe`, `DosWaitNmPipe` und `DosTransactNmPipe` fehlen.
- **SSH und Telnet:** `SSH.EXE` und `TELNET.EXE` aus `apps/` laufen in der Konsole und
  als unsichtbarer Helfer des Terminals über eine Pipe, wie in der 6.x.

| Speicher (KB), Code und Daten | |
|---|---|
| Schreibprogramm | 228 |
| Terminal (über COM) | 184 |

`ATDOS.SYS` wächst um 4 KB auf 242 KB. In 86Box läuft XMODEM bei 115200 Baud auf dem
486DX/33 und dem Pentium II mit 10 KB/s in beide Richtungen, das ist die Grenze der
Leitung. Dabei fiel ein Hänger auf, den QEMU nicht zeigt: Wer nachlegte, während der
Baustein noch sendete, wartete auf einen Interrupt, der nicht eingeschaltet war.

**Grenzen:** Ein Dokument kann höchstens 240 Zeichen-
und 100 Absatzformate haben (wie in der 6.x). Keine USB-Adapter für COM5 aufwärts und
keine PCI-Karten mit seriellen Anschlüssen. Ob ein Anschluss mit einem Modem an echter
Hardware geht, ist nicht geprüft.

## Systemsteuerung und Bildschirmschoner

28.12.2026: `CONTROL.EXE`, `CTLDESK.EXE` (Desktop und Schriftarten) und `ATSAVER.SCR` der
6.x aus denselben Quellen (`apps/task_control.c`, `task_ctldesk.c`, `ctl_*.c`,
`task_atsaver.c`). Aufruf über „Systemsteuerung“ in der Hauptgruppe.

| Seite | |
|---|---|
| Farben | Schemata und eigene Farben, gelten sofort in allen offenen Programmen |
| Maus | Doppelklick, Geschwindigkeit, Tasten tauschen |
| Tastatur | Verzögerung und Wiederholrate, an PS/2 und USB |
| Datum/Uhrzeit, Ländereinstellungen | Uhr des Rechners, `COUNTRY=` in der CONFIG.SYS |
| Schriftarten | TrueType-Dateien ansehen, dazulegen, entfernen |
| Desktop | Muster, Hintergrundbild, Bildschirmschoner mit Kennwort |
| Anschlüsse | COM1 bis COM4 |
| Netzwerk (30.12.2026) | Karte, Verbindung und Adresse; DHCP oder feste Adresse, DNS-Server, Rechnername |
| Dienste (30.12.2026) | Programme mit `RUN=` starten, beenden, beim Start weglassen |
| Konsole (30.12.2026) | Farben und Cursor der Befehlszeile im Fenster, Rückfrage beim Schließen |
| Geräte | öffnet den Geräte-Manager |
| MIDI-Mapper (30.12.2026) | `CTLMIDI.EXE`: Kanäle, Klänge, Lautstärke und Tasten umsetzen |

- **Gemerkt** wird alles in `C:\DOS\WIN.INI` und `SYSTEM.INI` mit den Schlüsseln der 6.x
  (`[colors]`, `[windows]`, `[desktop]`, `[boot] SCRNSAVE.EXE`). Der Dienst liest sie beim
  Start (`display/setup.c`).
- **Der Dienst bleibt neutral:** Er hat einen Satz Einstellungen (`struct dm_set`), den
  jedes Programm fragen und setzen kann (`DM_ASK`, `DM_SET`). Geänderte Farben und die
  Doppelklickzeit gehen an alle Programme (`DE_COLOR`, `DE_CLICKS`). Ein Fenster, dessen
  Grund eine Farbe des Aussehens ist, nennt nur ihre Nummer (`DC_ROLE`).
- **Bildschirmschoner** ist ein gewöhnliches Programm, das der Dienst nach der eingestellten
  Zeit ohne Eingabe startet. Sein Fenster (`DW_SCREEN`) liegt vor allen anderen. Endung
  `.SCR`, eigene lassen sich dazulegen.
- **Hintergrundbild** (`display/wall.c`): Die Datei wird beim Zeichnen Zeile für Zeile
  gelesen und steht nie als Ganzes im Speicher.
- **Tastenwiederholung** stellt der Kernel ein (`NK_KEYRATE`, Zählung wie Tastaturbefehl
  F3h). Eine USB-Tastatur wiederholt nicht selbst, das macht dort der Treiber.
- **Netzwerk** schreibt die Zeile `RUN=DHCP.EXE …` und `SET HOSTNAME=` in die CONFIG.SYS und
  ruft danach selbst `DHCP.EXE`, die Adresse gilt also sofort. Der Rechnername gilt nach
  einem Neustart, weil ihn laufende Programme schon gelesen haben. Die Quelle ist die der
  6.x (`apps/task_ctlsys.c`), dort steht dieselbe Seite in der `TCPIP.SYS`-Zeile.
- **Konsole** steht wie in der 6.x in `WIN.INI` `[Conhost]`; `TERM.EXE` liest sie beim Öffnen.
  Den Leser für solche Dateien teilen sich Dienst und `TERM` (`include/ini.h`).
- **MIDI-Mapper** steht in `MIDIMAP.INI`, Aufbau wie in der 6.x. Umgesetzt wird beim Spielen
  (`gui/midimap.h`), die Tabellen (6 KB) liegen nur so lange im Speicher. Die 7.x kennt
  bisher nur FM. Nennt die Einstellung gar kein vorhandenes Gerät, geht alles unverändert
  an die Karte. `PLAY` spielt wie in der 6.x ohne Mapper.
- **Zeitgeber:** `GuiGetMessage` sieht vor jedem fälligen Zeitgeber nach Eingaben. Vorher
  bekam ein Programm, das länger zeichnet als sein Takt, keine Taste mehr; in 86Box ließ
  sich der Schoner auf dem 486 so nicht beenden. QEMU zeigt das nicht.

| Speicher (KB), Code und Daten | |
|---|---|
| Systemsteuerung | 156 |
| Desktop, Schriftarten | 164 bis 176 |
| Dienst (vorher 68 bis 72) | 80 bis 84 |

**Grenzen:** Die Seiten Anzeige (noch keine wählbaren Modi), Cursor (der Zeiger ist immer der
Pfeil) und System der 6.x fehlen, ebenso die Klangbank der AWE und Module (`.CPL`). „Netzwerk“
kennt weder IPv6 noch Firewall und Domäne, weil es sie in der 7.x noch nicht gibt. Im
Desktop fehlen der Abstand der Symbole und das Raster. Hintergrundbilder nur als ungepacktes BMP mit 1, 4, 8 oder 24 Bit. Das Kennwort
des Schoners schützt nur die Oberfläche: Mit `Alt+Esc` kommt man in die Textsitzungen.

## Drucken

28.12.2026: Schreibprogramm, Editor, Terminal und Kalender drucken. Druckmodule (`pdr/`),
Warteschlange (`PRINT.EXE`), Druck-Manager und die Seite „Drucker“ der Systemsteuerung
kommen aus denselben Quellen wie in der 6.x; sieben Drucker sind dabei (Laser, Farbe,
PostScript, Epson und IBM mit 24 und 9 Nadeln).

Der Weg einer Seite:

1. **Das Programm rastert nicht.** Es schreibt in eine *Seitendatei* (`include/page.h`), was
   wo auf dem Blatt steht: Text mit Schrift, Flächen, Linien, Bilder. Das tut die
   Bibliothek: `GuiCreateDC`, `GuiStartDoc` und so weiter wie in der 6.x, für reinen Text
   `prn_text` (`print/page.c`). Die Datei liegt in `\DOS\SYSTEM\SPOOL`.
2. **`PRINT.EXE` druckt im Hintergrund.** Es macht aus der Seitendatei Streifen von 128 Zeilen
   (`print/render.c`), gibt sie dem Druckmodul und schickt dessen Ausgabe an den
   Anschluss. Farben werden gerastert, Querseiten gedreht, wo der Drucker es nicht kann.
3. **Der Anschluss ist nur ein Name.** `LPT1` bis `LPT3` öffnet `DosCreate` als `NKO_PARALLEL`
   (`drivers/parport.c`), `FILE:` schreibt nach `\DOS\DRUCK.PRN`.

**Drucker an USB und im Netz** (30.12.2026, Auftrag des Nutzers) sind weitere Namen
LPT1 bis LPT3; Programme, Seitendatei und Druckmodule merken davon nichts.

- **Ein Name, zwei Belegungen** (`include/lpt.h`, Tabelle in `drivers/parport.c`): unten die
  Hardware, darüber ein Programm, das den Namen umlenkt. Parallelanschlüsse kommen zuerst,
  ein USB-Drucker bekommt beim Stecken den ersten freien Namen und gibt ihn beim Abziehen
  zurück. Einzutragen ist nichts.
- **USB** (`drivers/usbprn.c`, an UHCI, OHCI, EHCI und xHCI): Drucker, die PCL, PostScript,
  ESC/P oder Text verstehen. Reine Windows-Drucker („GDI“) meldet der Treiber mit einer Warnung.
  Nimmt der Drucker nichts an, bleibt der Bus frei, und kein Byte geht verloren oder doppelt
  hinaus. Wird er mitten im Auftrag abgezogen, wartet PRINT und druckt nach dem
  Wiederanstecken weiter; PRINT sendet dabei nur den Rest, ein Drucker, der ausgeschaltet
  war, hat den Anfang der Seite also nicht mehr.
- **Netz:** `NET USE LPT2: tcp://…`, `lpr://…` oder `ipp://…` (und Netzdrucker auf einem
  Server mit SMB, `NET USE LPT2: \\server\drucker`) startet wie in der 6.9 einen Dienst in
  Ring 3 (`LPR`, `SMBCLI`), der den Namen bedient. Der Kernel weiß vom Protokoll nichts: es ist
  derselbe Weg wie bei den Netzlaufwerken, nur mit `NKFS_LPT` statt eines Buchstabens.
  Jede Verbindung ist ein eigener Dienst mit rund 160 KB. Netzlaufwerke werden ab 4 MB RAM geprüft;
  mit 2 MB geht dabei der Speicher aus.
  Jedes Öffnen bis Schließen ist ein Auftrag. `LPR Ziel Datei` druckt ohne Namen.
- **Anzeige:** Die Systemsteuerung sagt unter „Drucker“ neben dem Anschluss, was daran hängt,
  die Diagnose nennt den Namen beim USB-Gerät.
- `ECHO` schreibt wie in der 6.x nur einen Zeilenvorschub; Drucker im Textbetrieb machen
  daraus Treppen. `PRINT` und die Oberfläche sind nicht betroffen.

- **Einstellungen** stehen wie in der 6.x in der WIN.INI (Drucker, Anschluss, Papier, Lage,
  Auflösung, Farbe). Die Liste der Drucker entsteht beim Bauen aus den Modulen
  (`print/mkprn.c`).
- **Fehlt der Anschluss,** sagt es das Programm gleich beim Drucken. Nimmt der Drucker
  nichts an (aus, kein Papier), wartet PRINT, und der Druck-Manager zeigt
  „[Drucker antwortet nicht]“.
- **Dateien gehören dem, der schreibt:** Zwei Programme konnten dieselbe Datei zugleich zum
  Schreiben öffnen; dadurch druckten zwei PRINT gleichzeitig. `NKF_ALONE` bei `NK_OPEN`
  weist das jetzt ab, FAPI32 setzt es immer (Regel der 6.x). Dazu wartet `apps/printq.h`
  kurz, wenn ein anderer gerade an der Warteschlange schreibt, statt sie für leer zu
  halten; das gilt auch für die 16-Bit-Fassung.
- **Kosten:** nichts, solange nicht gedruckt wird. PRINT belegt rund 70 KB, wenn der Drucker
  angehalten ist, und rund 270 KB, während es eine Seite berechnet, dann wieder nichts
  (gemessen mit 4 MB). Seitendatei: wenige KB, Bilder in ihrer eigenen Größe.

**Grenzen:** kein Drucken aus der Textoberfläche außer mit `PRINT` und `COPY … LPT1`; kein
Auswahldialog je Auftrag, es gilt der Standarddrucker. Ohne Interrupt: PRINT fragt den Drucker
ab und schläft dazwischen. Keine EPP-/ECP-Betriebsarten, keine Rückmeldung vom Drucker
(Papier, Tinte), auch nicht an USB. Kein Drucker, der nur IPP über USB oder TLS kann.

## Hilfe

28.12.2026: `F1` und das Menü „Hilfe“ zeigen in den Programmen der Oberfläche die Seite zum
Programm. Das Anzeigeprogramm `WINHELP.EXE` und die Texte (`hlp/de`, `hlp/en`) sind die der
6.x (`docs/WINHELP.md`); es liest damit auch Hilfedateien von Windows 3.0 und 3.1.

- **Ein Text für beide Linien:** Was nur in einer gilt, steht zwischen `@nur 6` oder `@nur 7`
  und `@alle`. `tools/mkhlp.py --linie 7` lässt weg, was es hier noch nicht gibt (Paintbrush,
  Kartei, DOS-Programme und so weiter), und bricht ab, wenn ein Verweis dorthin
  übrig bleibt. Kommt ein Programm dazu, fällt nur die Klammer weg.
- **Der Weg zur Hilfe** (`gui/helpreq.c`): Läuft WINHELP schon, bekommt es den Auftrag über
  die Named Pipe `\PIPE\ATHELP`, sonst startet es damit. Es gibt also immer nur ein Fenster.
  Das braucht keine Fenster der Bibliothek, darum benutzen es auch Editor und
  Programm-Manager (`help_topic(HLP_...)`, `gui/help.h`).
- **Programme aus der 6.x** bekommen es ohne Änderung: `GuiHelpMenu` und `GuiHelpKey` hängen
  sich in die Nachrichten ein (`gui/help.c`).
- **Sprache:** `LANG=EN` nimmt `ATDOSEN.HLP`, sonst `ATDOSDE.HLP`. Die Menüs der 7.x sind
  bisher nur deutsch.
- **Für beide Linien geändert:** Nach „Themen anz.“ im Suchen steht der Fokus auf den
  Themen, die Eingabetaste öffnet das gewählte (wie Windows 3.1). Vorher musste man mit
  `Tab` weiter.
- **Große Bilder:** Die 16-Bit-Fassung zeigt Bilder über 64 KB nur als „[Bild]“, hier
  erscheinen sie (bis 8 MB, `BIGFILE`/`PICMAX`).

**Kosten:** nichts, solange keine Hilfe offen ist. Offen sind es 380 KB (156 KB Code, 88 KB
Daten, 136 KB für die Seite), sie läuft mit 4 MB. Die Dateien haben zusammen 60 KB auf der
Platte. Von `F1` bis zum fertigen Bild in 86Box 0,8 s auf dem 486DX/33 und 0,45 s auf dem
Pentium II/233, WINHELP eingeschlossen.

**Grenzen:** Uhr und Textfenster haben kein Menü und kein `F1` (im Textfenster gehört es dem
Programm darin, im Terminal der Gegenstelle); ihre Seiten stehen im Inhalt. Dialoge haben
keine eigenen Seiten.

## Klang

28.12.2026: Die 7.x spielt Klänge und Musik. Die Soundkarte findet der Kernel beim Start
selbst, einzutragen ist nichts. `PLAY`, `MIXER` und die Seite „Klang“ der Systemsteuerung
sind die der 6.x; Meldungen, Start und Ende der Oberfläche klingen wie dort.

| Karte | Kern (`drivers/chip/`) | kann |
|---|---|---|
| Sound Blaster 1.0 bis 16 | `sb.h` | Klang; Musik über OPL2/OPL3 und MPU-401 (330h) |
| AdLib | `sb.h` | nur Musik (FM) |
| ESS ES688, ES1688 (29.12.2026) | `ess.h` | Klang; Musik über OPL |
| Windows Sound System, AD1848 (29.12.2026) | `wss.h` | Klang; Musik über OPL |
| Pro Audio Spectrum 16, 16D, Plus (29.12.2026) | `pas16.h` | Klang; Musik über OPL |
| Gravis Ultrasound, 3.7, MAX (29.12.2026) | `gus.h` | Klang; Musik nur über eine OPL-Karte daneben |
| Intel AC'97 (ICH) | `ac97.h` | Klang |
| Ensoniq AudioPCI ES1370, ES1371, ES1373, CT5880 | `es137x.h` | Klang |
| HD Audio | `hda.h` | Klang |

- **Mischer im Kernel** (`kernel7/sound.c`): Beliebig viele Programme spielen zugleich, jedes
  mit seiner Rate und Breite. Die Karte läuft mit der höchsten Rate, die gerade gebraucht
  wird; spielt nur einer und passt sein Format, wird nur kopiert. Ohne Ton steht die Karte.
  Ein eigener Thread rechnet 20 bis 40 ms große Stücke voraus, er entsteht erst mit dem
  ersten Klang. Der Ring liegt fest bei 88000h im Speicher unter 1 MB, den die 7.x sonst nicht
  benutzt (ISA-DMA kommt nur dort und bis 16 MB hin).
- **Native API:** `NK_SOUND` und das Objekt `NKO_SOUND` (Klang, FM, MIDI), neutral und wie die
  anderen Nummern noch nicht festgeschrieben. FAPI32: dieselben Aufrufe `Aud...`, `Fm...`,
  `Midi...` wie in der 6.x, dazu `DosBeep` über den Lautsprecher.
- **Suche:** erst PCI, dann ESS, Pro Audio, Sound System und Gravis (`isasnd.c`), zuletzt
  Sound Blaster bei 220h bis 280h. Karten vor dem SB16 haben den
  Interrupt gesteckt: Der DSP löst ihn einmal aus, der Kernel sieht nach, welche Leitung
  kommt. Beim SB16 steht er im Mischer; sitzt dort schon eine PCI-Karte, weicht er aus.
  330h wird nicht probiert, wenn ein SCSI-Controller der Art AHA-154x da ist.
- **Lautstärke:** Jede Karte beginnt mit 100 % für Gesamt, Digital und FM. Der SB16 steht
  sonst nach dem Einschalten auf −28 dB. Was eine Karte nicht regeln kann, rechnet der Mischer.
  Was `MIXER` oder die Systemsteuerung stellt, bleibt wie in der 6.9 über den Neustart
  (`C:\DOS\SYSTEM\MIXER.INI`, der Kernel liest sie nach der CONFIG.SYS; nicht mit F5).
- **Klänge der Oberfläche** (`gui/sound.c`): `GuiPlaySound` und `GuiMessageBeep` mit den
  Regeln der 6.x (`WIN.INI`, `[sounds]` und `[windows] Beep=`). Steht dort nichts, gelten die
  Vorgaben aus `include/sounds.h`. Den Klang spielt ein Thread des Programms: Endet es, ist
  auch der Klang zu Ende.

**Kosten:** Ohne Soundkarte nichts, der Code wird nach dem Start frei. Mit Karte 9 bis 12 KB
im Kernel, ab dem ersten Klang 12 KB für den Thread und je Strom ein Puffer für eine halbe
Sekunde (4 bis 64 KB). Rechenzeit auf dem 486DX/33 in 86Box, samt Lesen von der Platte:

| | vorher | jetzt |
|---|---|---|
| SB16: ein Strom, 44100 Hz, 16 Bit, stereo | 4 bis 6 % | ebenso (nur kopiert) |
| SB16: dazu ein zweiter mit 22050 Hz | 37 % | 6 % |
| SB 2.0: ein Strom mit 22050 Hz, 16 Bit | 21 % | 8 % |

„Vorher“ ist die erste Fassung: Sie fragte je Wert nach Format und Adresse, jetzt hat jedes
Format seine eigene Schleife.

**Aufnahme** (28.12.2026, Auftrag des Nutzers): `SOUNDREC`, der Klangrecorder der 6.x, steht im
Programm-Manager unter „Zubehör“. Klänge gehen hier bis 32 MB (6.x: 512 KB), das Menü
„Aufnahme“ wählt Güte und Eingang. In der Befehlszeile nimmt `REC` auf:

- `REC datei.WAV [/T:Sekunden] [/R:Hz] [/S] [/8] [/LINE | /MIC]`, ohne `/T` bis zu einer Taste.
- `REC datei.MID` schneidet mit, was am MIDI-Eingang ankommt, etwa von einem Keyboard: eine
  Datei der Art 0, ein Schritt ist eine Millisekunde, die Zeit läuft ab dem ersten Ton.
- `MIXER REC MIC|LINE` wählt den Eingang für alle Programme, `MIXER MIC 60` die Lautstärke. Hat
  die Karte dafür keinen Regler, rechnet der Kernel.

Aufnehmen können alle Karten der Tabelle außer AdLib. Eine Sound Blaster kann entweder
aufnehmen oder spielen; solange aufgenommen wird, laufen die anderen Klänge stumm nach der Uhr
weiter. Der ES1370 hat für beides einen Takt, deshalb setzt die Wiedergabe beim Umstellen
einmal kurz aus. Das Mikrofon ist bei Sound Blaster und ES137x mono. MIDI-Eingang gibt es nur
an der MPU-401 (Sound Blaster 16), über ihren Interrupt.

- **Im Kernel** ist die Aufnahme ein weiterer Ring bei 78000h, auch unter 1 MB. Derselbe Thread
  wie bei der Wiedergabe rechnet ins Format des Programms um; passt es schon, wird kopiert.
  Beim Verringern der Rate ist jeder neue Wert der Durchschnitt über seine Zeit.
- **Native API:** `NKO_SOUND` mit `NKSO_REC` und `NKSO_MIDIIN`, je nur für ein Programm zugleich.
  `NK_READ` wartet auf die ersten Bytes, `NKS_LOST` zählt, was verloren ging. Liefert die Karte
  3 s lang nichts, kommt ein Fehler statt endlosem Warten. FAPI32: `AudRecOpen`, `AudRead`,
  `AudMidiInOpen` und so weiter wie in der 6.x, dazu `AUDMIX_SOURCE`.
- **Kosten:** `ATDOS.SYS` wächst um 8 KB; ohne Soundkarte wird der Code nach dem Start frei.
  Der Puffer für eine halbe Sekunde ist nur während der Aufnahme belegt.
  Rechenzeit auf dem 486DX/33 in 86Box, samt Schreiben auf die Platte:

| | erste Fassung | jetzt |
|---|---|---|
| SB16, 22050 Hz, 16 Bit, mono | 7 bis 10 % | 4 % |
| SB16, 44100 Hz, 16 Bit, stereo | 8 bis 17 % | 2 bis 9 % |
| SB 2.0, 22050 Hz, 16 Bit (umgerechnet) | 16 bis 18 % | ebenso |

**Grenzen:** keine Wellentabelle der AWE. Musik (`.MID`, `.IMF`) braucht FM oder MPU-401, die PCI-Karten haben hier
beides nicht. Es fehlen VIA AC'97 und
virtio-sound. Nach Esc spielt die Karte bis zu 160 ms weiter.

## Medien-Bibliothek

Seit 02.01.2027 läuft die Medien-Bibliothek der 6.10 auch hier, aus denselben Quellen
(`apps/medlib.c`, `codreg.c`, `medmidi.c`, `medcd.c`, `codec/rd/`), als `libmed32.a` zum Linken
(`docs/MEDIEN.md`). Der Unterschied steckt in `kernel7/fapi/media.c` und `med32.h`:

- **Dekoder** sind unverändert die Dateien `*.COD` der 6.x aus `\DOS\SYSTEM`. Sie sind auf eine feste
  Adresse gelinkt; damit mehrere zugleich gehen, bekommt jeder zwei Deskriptoren der LDT, deren
  Basis vor ihm liegt. Diese reichen über 4 GB, der Dekoder zeichnet deshalb gleich in das Bild des
  Programms. In der 6.x liegt dazwischen eine Kopie.
- **Dateileser** sind eingebunden statt nachgeladen, übersetzt mit GCC. Die Namen in `CODECS.INI` (`MP4.RDR` …)
  bleiben; ein fremder Leser geht so nicht. Dateien über 4 GB liest `NK_READ` mit 64-Bit-Stelle.
- **Uhr**: Der Kernel nennt auf den Wert genau, was noch nicht zu hören war (`AudLeft`), die 6.x muss schätzen.
- **Threads** haben feste Vorränge: Karte vor Bild, Leser und Ton, der vorausarbeitende Dekoder dahinter.
- **Speicher**: höchstens drei Viertel des freien für einen Dekoder; belegt wird erst beim Zugriff.

Geprüft in QEMU mit `kernel7/medlibtest.py` (braucht `ffmpeg` und die Blöcke aus `codec/build.sh`): MPEG-1, DivX 3,
Cinepak, MPEG-4, VP8, VP9, MPEG-2 mit 1280 × 720, FLAC und MP3; jedes Bild gleich auf jedem Weg, Sprünge,
Ende, Ton in der Aufnahme, auch mit `-cpu 486` und 16 MB. `PLAY` und `CODECS` benutzen sie ebenso; `CODECS` ändert
hier nur die `CODECS.INI`, eine Registry gibt es noch nicht. Dasselbe im Fenster macht `CTLCODEC` der 6.x
(Systemsteuerung, „Codecs“, seit 02.01.2027); eigene Dekoder (`.COD`) lassen sich dort hinzufügen, eigene Dateileser nicht.
Prüfung in `kernel7/pagetest.py`: MP3 aus- und wieder einschalten, auch `-cpu 486` mit 4 MB.

**Dekoder auf Platte und Setup-CD** (`kernel7/build.sh`): die eigenen (`codec/build.sh`, Open Watcom) und die freien aus
libavcodec (`codec/av/`, `codec/avv/`, Art `F` in `module.txt`), zusammen rund 9 MB. Was noch Patente hat, kommt auch
hier nie ins Repository oder Release. `SYS /A` und damit SETUP kopieren die `AV*.COD` zuletzt und lassen weg, was nicht
mehr passt; eine Platte mit 8 MB reicht deshalb weiter.

## Medienplayer und Filme im Fenster

Seit 02.01.2027: `PLAYER.EXE` der 6.10 aus derselben Quelle (`apps/task_player.c`). Er steht im
Programm-Manager unter „Zubehör“, und ein Doppelklick auf Filme, Musik und MIDI öffnet ihn. `MEDIA` ist damit
ersetzt und nur noch auf der Testplatte, für die Prüfung der MCI. Die `GuiVideo…`-Aufrufe (`docs/GUI-REFERENZ.md`
„Filme“) macht `kernel7/gui/video.c`:

- **Gemeinsamer Speicher**: Die Bilder liegen in Speicher, den Programm und Anzeigedienst teilen (`NK_MEM_ALLOC` mit
  `NKP_SHARE`, `kernel7/vm.c`). Durch die Leitung zum Dienst geht je Bild nur ein Satz `DM_VIDEO`
  (`kernel7/include/display.h`). Das Bild wird einmal in den Bildspeicher des Dienstes kopiert und dabei
  gestreckt, danach wie alles andere auf die Karte. Das Programm legt immer 32 Bit je Punkt an, umgerechnet wird erst für
  die Karte; `GuiVideoOpenPal` und `GuiVideoDraw` (Palette) gibt es hier nicht.
- **Eigene Leitung** für den Thread der Bibliothek: Er zeigt Bilder, auch wenn das Programm gerade beschäftigt ist.
  Was vom Fenster zu sehen ist, rechnet der Hauptthread vor jedem Warten neu aus.
- **Vollbild**: Verliert ein Fenster mit `GuiSetWindowLong` Titel und Rahmen, erfährt das der Dienst (`DM_BARE`) und
  zeichnet es ohne; Dialoge und Mauszeiger gehen weiter.
- **Kommt der Dienst nicht mit**, fällt das nächste Bild aus (`skipped`), es staut sich nichts.
- **Endet das Programm**, gibt der Dienst den Speicher her; die Seiten bleiben, bis der letzte sie freigibt. Mehr als
  das eigene Bild kann ein Programm dem Dienst nicht unterschieben: Er blendet nur Bereiche ein, die als geteilt angelegt
  sind, und nur lesend bis auf die Quittung.

**Grenzen:** Die Dekoder aus libavcodec (`codec/avv/`: VP8, MPEG-4 und andere) brauchen einen Pentium Pro;
auf dem 486 und dem Pentium meldet der Player das. HD braucht außerdem Speicher. Auf der 6.10 laufen Programme der 7.x mit `GuiVideoOpen` nicht weiter als bis zu
dessen Fehler (`docs/FAPI32S.md`). Kein Zeilensprung-Filter, Dekodieren nur mit einem Kern (`docs/FAHRPLAN.md`, Etappe 2).

Geprüft in QEMU mit `kernel7/playertest.py`: Filme, die ihre Bildnummer zeigen, als MPEG-1 und VP8 mit 1280 × 720. Tempo,
Pause, Einzelbild vor und zurück, Anfang und Ende, Menü über dem Film, Verschieben im Lauf, Vollbild, MIDI über FM
(mit Mapper in `pagetest.py`); mit VGA,
Cirrus (16 Bit) und VirtIO, 486 mit 16 MB und UEFI. 
Gemessen in 86Box (Sound Blaster 16, Millennium II), jeweils ohne Fehler und ohne Pausen im Ton:

| | Pentium II/233 | 486 DX4/100 |
|---|---|---|
| MPEG-1, 320 × 240, 25 Bilder je Sekunde | alle Bilder | rund 2 Bilder je Sekunde, Ton läuft durch |
| VP8, 1280 × 720 | rund 3 Bilder je Sekunde | geht nicht (braucht einen Pentium Pro) |
| MP3, 128 kbit/s, volle Qualität, Rechenzeit | 6 % | 99 % (wie die 6.x, `docs/CODEC.md`) |
| Sprung im MPEG-1-Film | 0,1 s | 1,3 s |

## Vorschaubilder im Datei-Manager

Seit 02.01.2027, wie in der 6.10 (`docs/MEDIEN.md` „Vorschaubilder“): Liegt ein Film im Verzeichnis, steht unter dem Baum
ein Bild mit Größe und Laufzeit, abzuschalten mit „Optionen/Filmvorschau“. `kernel7/winfile/wfprev.c` ist von uns.

- **THUMB.EXE** (`apps/task_thumb.c`, `\DOS\SYSTEM`) holt das Bild und schickt es durch eine Leitung statt durch ein
  gemeinsames Segment. Alle seine Threads stehen hinter jedem anderen Programm.
- **Kosten**: Der Zeitgeber läuft nur, solange THUMB arbeitet; gemerkt werden acht Bilder zu höchstens 47 KB.
- **Weiterblättern** beendet THUMB. Ein neues startet erst, wenn das alte wirklich weg ist.
- Die 6.x geriet dabei bis 02.01.2027 in eine Panik: Ein beendetes Programm lief weiter, während das Schließen seiner
  Dateien auf das Laufwerk wartete. Die 7.x kennt den Fehler nicht: `proc_end` (`kernel7/proc.c`) setzt nur eine Marke, jeder
  Thread verlässt den Kernel selbst, und der letzte schließt die Dateien, bevor der Speicher frei wird.
- **Fensterbibliothek**: Ein Kindfenster gehört jetzt dem Thread seines Elternfensters, auch wenn ein anderer es anlegt.
  Vorher kamen seine Zeitgeber nie an, wenn es beim Lesen eines Verzeichnisses entstand.

Geprüft in QEMU mit `kernel7/thumbtest.py`: MPEG-1, Cinepak, VP8, eine kaputte Datei, schnelles Blättern, Abschalten,
dazu `XCOPY` auf Diskette, mehrmals mittendrin beendet, danach `fsck.fat` ohne Befund; auch `-cpu 486` mit 16 MB (dort ohne VP8).

## Audio-CDs und Medienwiedergabe

Auftrag des Nutzers, 28.12.2026. `CDPLAYER`, `MEDIA`, `CDPLAY` und `EJECT` sind die Programme
der 6.x (`docs/MULTIMEDIA.md`). `MEDIA` ist seit 02.01.2027 durch den Medienplayer ersetzt (oben) und dient
nur noch der Prüfung.

**Audio-CDs** (`kernel7/cdaudio.c`):

- Der Kernel liest die Musik von der CD (`READ CD`) und gibt sie in den Mischer. Ein Kabel vom
  Laufwerk zur Soundkarte braucht es nicht, und Klänge anderer Programme laufen daneben. Kann
  das Laufwerk das nicht oder fehlt die Soundkarte, spielt es selbst (`PLAY AUDIO MSF`).
- Die CD spielt weiter, wenn das Programm endet, wie in der 6.x.
- Die CD ist auch ein Laufwerk: Jede Spur steht dort als `SpurNN.WAV` und lässt sich kopieren
  oder abspielen.
- Native API: `NK_CD` (Inhalt, Zustand, Spielen, Pause, Auswurf), neutral und noch nicht
  festgeschrieben. FAPI32: `DosCdAudio` wie in der 6.x.

**MCI** (`kernel7/gui/mci.c`): `GuiMciSend` versteht die Textbefehle für `waveaudio`,
`sequencer`, `cdaudio` und `avivideo`. Alles läuft im Programm selbst, je Art ein Gerät.

- **Klänge und MIDI** spielt ein Thread. Die Datei wird stückweise gelesen, ihre Länge kostet
  also keinen Speicher. MIDI geht an MPU-401, sonst an FM mit den Instrumenten von `PLAY`
  (`apps/fmsynth.h`, aus `apps/midiplay.h` herausgelöst; beide Linien benutzen es).
- **Videos** (`gui/avi.c`): die Dekoder der 6.x (`gui/vdec.c`: RLE, Video 1, Cinepak) und
  unverdichtete Bilder mit 8 und 24 Bit. Der gespielte Ton ist die Uhr; ist der Rechner zu
  langsam, fallen Bilder aus. Gezeichnet werden nur geänderte Zeilen. Gemerkt wird das Bild in
  der Größe des Videos, gestreckt erst beim Zeichnen: Vollbild geht so auch mit 4 MB.

**Kosten:** Speicher von `MEDIA` 116 KB für Daten, mit einem Video von 160×120 264 KB, dazu
der Code. Rechenzeit auf dem 486DX/33 in 86Box (SB16, Millennium):

| | Rechenzeit |
|---|---|
| Audio-CD, digital | 10 % |
| Video 160×120, 15 Bilder je Sekunde, Cinepak mit Ton | 48 % (erste Fassung: 98 %) |

Die erste Fassung verglich das Bild bei jedem Takt des Zeitgebers, auch wenn kein neues da war,
und Byte für Byte; außerdem kam der Zeitgeber des Bedienfensters nicht mehr dran. Jetzt nimmt
die Bibliothek immer den Zeitgeber, der am längsten wartet.

**Aufnahme über MCI:** `open new type waveaudio`, `set` (Rate, Bits, Kanäle), `record [to n] [wait]`,
`save`. Aufgenommen wird in eine Zwischendatei unter `TEMP`, ein weiteres `record` hängt an;
beim Schließen verschwindet sie. In eine vorhandene Datei hinein nimmt es nicht auf.

**Grenzen:** kein `notify`, keine Fensterbefehle (`window`, `put`) in MCI, eine
Video-Datei höchstens 2 GB. MIDI braucht eine Sound Blaster, AdLib oder MPU-401.

Verdichtete Musik (MP3, AAC, FLAC, Ogg) spielt die 6.9 über ihren Codec-Dienst (`docs/CODEC.md`). In der 7.x
kennen ihn `PLAY` und der Medienplayer (oben „Medien-Bibliothek“), seit 02.01.2027 auch Systemklänge, `GuiPlaySound`, MCI
`waveaudio` und der Ton in AVI-Videos:

- **Eigenes Programm als Dekoder**: `\DOS\SYSTEM\SNDDEC.EXE` (`kernel7/prog/snddec.c`) ist die unveränderte
  Medien-Bibliothek, deren Tonausgabe der Linker in eine Pipe lenkt (erst `struct snd_head`, dann Werte mit 16 Bit).
  `kernel7/gui/snddec.c` startet es, sobald eine Datei kein einfaches WAV ist, und liest daraus statt aus der Datei.
- **Kosten**: Programme ohne verdichteten Ton merken nichts davon; Speicher und Rechenzeit fallen nur an, solange ein
  Dekoder läuft. Die volle Pipe bremst ihn, vorausgerechnet wird nicht. Eine kaputte Datei beendet
  höchstens den Dekoder, nicht das Programm.
- **Springen** (`play from`, Video) startet den Dekoder an der neuen Stelle neu. In einer Schleife gibt es deshalb
  am Übergang eine kurze Pause.

Geprüft in QEMU mit `kernel7/deksnd.py`: ADPCM (IMA, Microsoft), MP3 in WAV, MP3, AVI mit verdichtetem Ton, kaputte
Datei, Tonfolge und Dauer in der Aufnahme, auch `-cpu 486` mit 16 MB.

## Diagnose: Geräte und Treiber

28.12.2026, Auftrag des Nutzers. `SYSINFO` („Diagnose“ in der Hauptgruppe) ist das Programm
der 6.x, übersetzt aus `apps/task_sysinfo.c`. Neu ist die Seite **Geräte**: ein Baum aus
Prozessor, BIOS, PCI-Karten, USB-Geräten, Laufwerken und dem, was fest auf der Platine sitzt,
jeweils mit Treiber, IRQ und Anschluss (`kernel7/prog/sysdev.c`). Ein USB-Stick erscheint beim
Einstecken von selbst. Steht als Treiber „keiner“, bedient AT-DOS das Gerät nicht. „Bericht“
schreibt alle elf Seiten in eine Textdatei. In der Befehlszeile zeigt `LSPCI`, mit `-k` samt
Treibern, die Karten am PCI-Bus.

- **Verzeichnis im Kernel** (`dev.c`): Die PCI-Suche, die ISA-Suche und der USB-Kern tragen jedes
  Gerät ein, auch solche ohne Treiber. Der Treiber meldet sich mit `dev_use("NAME")`, sobald er
  das Gerät wirklich bedient, nicht schon, wenn die Kennung passt. Platten und CDs hängen sich
  beim Anmelden selbst an den Controller, dessen Treiber gerade anläuft. Neue Treiber brauchen
  dafür genau eine Zeile. Die Namen sind die Dateinamen der 6.x ohne `.SYS`.
- **Native API:** `NK_DEV_NEXT` liefert das Gerät nach der angegebenen Nummer
  (`struct nk_devinfo`), neutral und ohne Texte für Menschen. Daraus macht die FAPI32
  `DosDevInfo` und die Aufrufe der 6.x (`DosSysInfo`, `DosBusInfo`, `DosDrvInfo`,
  `DosDrvDdi`), so dass `SYSINFO` und `LSPCI` fast unverändert laufen.
- **BIOS-Name:** Das ROM durchsucht der Kernel erst, wenn jemand fragt; `SYSINFO` tut es einmal.
- **Kosten:** 96 bis 128 Byte je Gerät, zusammen meist unter 3 KB. `SYSINFO` belegt
  252 KB (Code und Daten). Offen auf der Seite „Geräte“ liest es alle 2 s neu und braucht
  dafür auf dem 486DX/33 (86Box) 1,4 % der Rechenzeit, als Symbol nichts.

**Geräte-Manager** (`DEVMGR`, 29.12.2026, Auftrag des Nutzers): ebenfalls das Programm der 6.x
(`apps/task_devmgr.c`), mit denselben drei Ansichten (nach Typ, nach Verbindung, Ressourcen) und
den Eigenschaften „Allgemein“, „Treiber“ und „Ressourcen“. Gesammelt wird anders als dort
(`kernel7/prog/devlist.c`): Der Kernel nennt Geräte und Treiber selbst, geraten wird nichts.
Steckt ein USB-Gerät neu oder fehlt eines, liest das Fenster nach höchstens 2 s neu ein und
behält die aufgeklappten Zweige. Ein gelbes Zeichen heißt wie in der 6.x: kein Treiber. Geprüft in
QEMU mit `devmgrtest.py` (alte und neue Controller).

**Grenzen:** Ändern lässt sich nichts, Treiber lassen sich nicht im Betrieb laden oder
entfernen. Aus der seriellen Leitung und dem
Druckeranschluss werden nur die Anschlüsse gezeigt, nicht, was daran hängt.

## Fenster für Programme der FAPI32

`kernel7/gui/` (27.12.2026) gibt Programmen der 7.x dieselben Aufrufe `Gui...` wie die
Oberfläche der 6.x (`apps/atgui.h`, `docs/GUI-REFERENZ.md`): Fenster, Menüs, Dialoge,
Schaltflächen, Textfelder, Listen, Auswahlfelder, Bildlaufleisten und Fenster im
Fenster. So können die Programme der Oberfläche der 6.x folgen, ohne neu geschrieben
zu werden. Benutzt wird es über `gui/atgui.h` und `libgui32.a`.

- **Alles liegt im Programm selbst.** Der Anzeigedienst kennt nur das Hauptfenster
  und die Dialoge; was darin liegt, verwaltet die Bibliothek. Für kein Fenster gibt es
  ein Bild im Speicher, neu gezeichnet wird nur, was sich geändert hat.
- **Threads:** Von den Threads eines Programms arbeitet immer nur einer an den
  Fenstern. Wer länger rechnet oder auf eine Platte wartet, gibt mit `GuiLeave` und
  `GuiEnter` ab. Wer nach `GuiLeave` fragt, wer er ist (`GuiSelf`), bekommt die
  Kennung eines anderen; vorher merken.
- **Texte, Menüs, Dialoge und Symbole** macht `mkres.py` aus einer Textdatei
  (Beispiel `winfile/wfres.rc`).
- **Quellen der 6.x** werden mit `-DGUI_ANSI` übersetzt: Ihre Texte sind ANSI, die
  Bibliothek setzt an den Rändern um (Zeichnen, Titel, Tasten, Zwischenablage,
  INI-Dateien). `short` und `WORD` in den Aufrufen haben 32 Bit; in Dateiaufbauten
  deshalb `unsigned short` schreiben.
- **Bilder** (`gui/bitmap.c`) belegen ein Byte je Punkt mit höchstens 256 Farben. Zum
  Dienst gehen sie gepackt (`DM_RUNS`), Text und Formen lassen sich hineinzeichnen.
- **Öffnen und Speichern:** `GuiFileDialog` (`gui/filedlg.c`), Aufteilung wie Windows 3.1.
- **Umkehren** (`GuiInvertRect`, `DM_INVERT`) wirkt nur in dem, was gerade ganz neu
  gezeichnet wurde: Der Dienst hat kein Bild, das er zurückholen könnte.
- **Schriften:** ohne weiteres Zutun die des Dienstes; TrueType in jeder Größe über
  `GuiFontList` und `GuiChooseFont` (oben, „Schreibprogramm, Terminal, Schriften“).
- **Nicht dabei:** Rahmen mit XOR, andere Mauszeiger als der Pfeil.
- `CTLTEST` zeigt alle Bedienelemente und dient der Prüfung.

## Kosten

Gemessen am 26.12.2026, Angaben des Kernels selbst. Die Tabelle zeigt den
Stand „Ring 3“ mit `HALLO`, die Zahlen für Platte und Tastatur stehen
darunter:

| | 486, 32 MB | Pentium II, 256 MB |
|---|---|---|
| `ATDOS.SYS` auf der Diskette | 47,4 KB | ebenso |
| Code und Konstanten (davon 6 KB Prüfungen, 4 KB Programm `HALLO`) | 32 KB | 32 KB |
| Daten samt den beiden ersten Seitentabellen (davon 4 KB Prüfungen) | 24 KB | 24 KB |
| Startstapel (Leerlauf) und Schutzseite | 8 KB | 8 KB |
| weitere Seitentabellen | 28 KB | 4 KB |
| Belegungsliste der Seiten (1 Bit je Seite) | 4 KB | 8 KB |
| ein Thread (Stapel, Stapeltabelle, Verwaltung) | 12 KB | 12 KB |
| Vorräte für Prozesse, Handles und Bereiche nach dem ersten Programm | 12 KB | 12 KB |
| **zusammen belegt** | **120 KB** | **100 KB** |

- **NVMe, GPT, große Platten, USB-Mäuse** (28.12.2026): `ATDOS.SYS` wächst um
  12,2 KB auf 238 KB. Im Speicher kosten GPT und die 64-Bit-Nummern überall
  8 KB. Mit einer NVMe-Karte sind es 24 KB mehr (ein AHCI-Controller 8), ohne
  bleibt vom Treiber nichts. Die Beschreibung der Mäuse zu lesen braucht 4 KB,
  nur mit USB-Controller (gemessen in QEMU mit `MEM`).
- **DMA für IDE** (28.12.2026): 1 KB Code mehr im Kernel und 512 Byte
  Tabellen, wenn es sie gibt. Rechenzeit am P3B-F in 86Box (Pentium II 233,
  Platte von 1998), je sieben Dateien zu 12 MB: schreiben 1 statt 5 s, lesen
  1 statt 4 s (`PS -ef`, volle Sekunden). Die Dauer sinkt nur von 27 auf 25 s,
  da bremst die Platte.
- **SCSI-Controller:** `ATDOS.SYS` hat 177,2 KB (vorher 160,9), weil jede Karte
  in eigenen Seiten liegt. Ohne SCSI-Karte bleibt davon nichts im Speicher.
  Mit Karte sind es 8 KB Code (AIC 12) und bis 8 KB für ihre Befehlsblöcke, am
  AHA-154x mit mehr als 16 MB dazu der Zwischenpuffer. In 86Box (Platten mit
  voller Busgeschwindigkeit) liest `TEST=DISK` auf dem 486 am 53C810 und am
  AHA-154xCF 6,7 MB/s, auf dem P3B-F am BT-958D 17,3 und an der AHA-2944UW
  26,8 MB/s. Neu schreiben auf dem 486 3,9 bis 5,1 MB/s, überschreiben 6,0 bis
  6,8 MB/s.
- **FORMAT, LABEL und SYS:** `ATDOS.SYS` bleibt bei 120,3 KB, der Kernel hat
  1,2 KB Code mehr. `FORMAT.EXE` hat 16,3 KB, `SYS.EXE` 20,3 KB, `LABEL.EXE`
  8,3 KB. In 86Box dauert `FORMAT D: /S` (FAT16, 29 MB, ganze
  Oberfläche gelesen, System kopiert) auf dem 486 14 s, auf dem P3B-F 6 s;
  FAT32 mit 38 MB 18 bzw. 4 s, mit `/Q` höchstens 2 s.
- **Task-Manager und KILL:** `ATDOS.SYS` hatte 120,3 KB (vorher 116,3, die
  Abschnitte wachsen in Schritten von 4 KB), der Kernel 1,1 KB Code mehr. Je
  Prozess kommen 24 Byte dazu und bis zu 64 für den Anfang der Argumente.
  Gemessen je schlafendem Prozess 24.576 statt 24.064 Byte. Die Rechenzeit wird
  nur beim Prozesswechsel gemessen. In 86Box vorher -> nachher, 486 (mit dem
  8254) / Pentium II (mit RDTSC): hin und zurück zwischen zwei Prozessen
  143,1 -> 156,9 µs / 17,1 -> 17,5 µs, Prozess starten und beenden 1,66 ->
  1,70 ms / 193 -> 197 µs, leerer Kernelaufruf unverändert (9,8 / 1,4 µs).
- **CHKDSK und AUTOCHK:** `ATDOS.SYS` hatte 116,3 KB (vorher 112,3), der Kernel
  3,3 KB Code mehr. `AUTOCHK.EXE` (16 KB) wird nur geladen, wenn es etwas zu
  prüfen gibt, und ist danach wieder frei; sonst kostet der Start nur die
  Suche nach `C:\AUTOCHK.LST`. `CHKDSK.EXE` hat 24 KB. Der Prüfkern braucht
  rund 40 KB feste Puffer, 2 Bit je Cluster und 24 Byte je Verzeichnis. In
  86Box dauert `CHKDSK E: /F` (FAT32, 40 MB, 80.628 Cluster, 3,2 MB in 30
  Dateien) samt Sperren und neuem Einhängen auf dem 486 1,4 s, auf dem
  P3B-F 0,2 s; `CHKDSK C:` (64 MB) auf beiden unter 1 s.
- **VirtIO und AHCI:** `ATDOS.SYS` hatte 112,3 KB (vorher 104,1). Die Treiber
  belegen 8 KB und werden frei, wenn die PCI-Suche nichts findet: 486 und
  P3B-F behalten genauso viel Speicher wie vorher (486 mit 32 MB: 31.232 KB
  verfügbar). Mit VirtIO sind 28 KB mehr belegt, mit AHCI 20 KB, Warteschlangen
  und Seitentabellen eingerechnet. Daten gehen per DMA direkt in den
  Seiten-Cache. In QEMU ohne KVM schreibt `WTEST` über IDE 9 bis 19 MB/s, über
  VirtIO und AHCI 50 bis 157 MB/s; das zeigt nur die Größenordnung.
- **UEFI-Start und Ausschalten:** `ATDOS.SYS` hatte 104,1 KB (vorher 96,1;
  die Abschnitte wachsen in Schritten von 4 KB). Dauerhaft im RAM sind 4 KB
  Code mehr, der Startcode dazu wird frei. Ohne BIOS kommen 4 KB Kopie der
  gezeigten Zeichen hinzu; der Zeichensatz liegt im ersten MB, der
  Bildspeicher braucht keine Seitentabellen. Auf BIOS-Rechnern ist nichts
  langsamer (486: Prozess starten und beenden 1,66 ms wie vorher).
- **Sitzungen und Konsolendienst:** `ATDOS.SYS` wächst um 288 Byte auf
  96,1 KB. Der Dienst belegt 24 KB (Prozess samt Stapel und Seitentabellen).
  Er wacht nur auf, wenn sich eine Sitzung ändert, und einmal je Minute.
  Eine weitere Sitzung kostet ein Bild (4 KB) und 256 Byte, dazu das
  Programm darin; mit einem zweiten CMD sind es 52 KB. Nach dem Ende kommt
  alles zurück. Ausgabe und Programmstart kosten nicht mehr als mit einer
  einzigen Konsole (Prozess starten und beenden auf dem 486 1,66 ms, vorher
  1,64 ms).
- **CONFIG.SYS, Vollbild, EDIT, LESS, MEM:** 6 KB Code im Kernel, davon 3 KB
  nach dem Start wieder frei. `ATDOS.SYS` hat damit 95,8 KB, der Kernel
  80 KB Code und 28 KB Daten. EDIT hat 25 KB, LESS 12 KB, MEM 8 KB; das
  Vollbild kostet 4 KB, solange es offen ist. Belegt sind auf dem 486 mit
  32 MB 344 KB, wenn CMD wartet (vorher 312 KB).
- **FAPI32 und CMD:** Kernel 72 KB Code und 28 KB Daten (Pipes, Umgebung,
  Strg+C: 4 KB mehr), `ATDOS.SYS` 87,7 KB. `CMD.EXE` hat 60 KB und wird
  seitenweise geladen, die Werkzeuge 4 bis 12 KB samt Bibliothek. Belegt
  sind auf dem 486 mit 32 MB 312 KB, wenn CMD wartet (mit der kleinen
  Befehlszeile 236 KB). CMD samt Pipes und verschachteltem CMD läuft mit
  2 MB.
- **Schreiben:** 13 KB Code (davon 6,5 KB im FAT-Teil), dazu 4 KB in der
  Befehlszeile. `ATDOS.SYS` hat damit 83,6 KB, der Kernel im RAM 68 KB Code
  und 28 KB Daten. Eine geänderte Seite kostet keinen Speicher zusätzlich,
  der Schreib-Thread 4 KB Stapel. Belegt sind auf dem 486 mit 32 MB, wenn
  die Befehlszeile wartet, 236 KB.
- **Platte, FAT, Cache, Tastatur** (Stand nur lesend): 9 KB Code (`cache`, `blk`, `fat`,
  `utf`, `ide`, `kbd`), 3 KB für die neuen Aufrufe und Bereiche, dazu
  12 KB im Abbild für die Befehlszeile. `ATDOS.SYS` hatte 67,6 KB,
  der Kernel im RAM 52 KB Code und 28 KB Daten.
- **Belegt, wenn die Befehlszeile wartet** (Stand nur lesend): 220 KB auf dem 486 mit 32 MB;
  100 KB davon kommen nach dem Start dazu (Befehlszeile, Threads, 32 KB
  Vorräte, die gehaltene FAT-Seite).
- **Cache:** 32 Byte Verwaltung je Seite (0,8 %), nur für belegte Seiten.
- **Scheduler, Zeitgeber, Warten und kleine Objekte** zusammen: 4,3 KB
  Code.
- **Jeder weitere Thread:** 4.266 Byte. Der Stapel war im Dauerlauf bis
  604 Byte gefüllt.
- **Jeder Prozess:** 19.968 Byte, solange er nur wartet: Seitenverzeichnis,
  zwei Seitentabellen, eine Seite Stapel, Kernelstapel, kleine Objekte.
  Dazu eigene Daten, Code nur einmal. Nach dem Ende kommt alles zurück
  (16 Durchläufe der Prüfungen ohne Zufallsaufrufe: auf die Seite genau
  gleich viel frei).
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
| leerer Kernelaufruf aus Ring 3 | 9,4 µs | 1,3 µs |
| Prozess starten und beenden | 1,6 ms | 0,18 ms |
| neue Seite beim ersten Zugriff (4 KB nullen) | 161 µs | 22 µs |
| zu einem anderen Prozess und zurück (Ereignisse) | 139 µs | 16 µs |
| Datei mit 5 MB lesen, von der Platte | 2,2 MB/s | 6,5 MB/s |
| dieselbe, soweit sie im Cache liegt | 36 MB/s | 265 MB/s |
| Datei mit 4 MB neu schreiben und sichern | 1,6 MB/s | 5,8 MB/s |
| dieselbe überschreiben und sichern | 1,9 MB/s | 6,6 MB/s |
| kleine Datei anlegen, schreiben, schließen | 4,6 ms | 0,5 ms |
| Schlafender läuft wieder, während ein anderer im Kernel rechnet | 86 µs, längstens 88 | 38 µs, längstens 43 |

Der kurze Weg für freie Mutexe und die eingebetteten Interruptsperren
haben die Mutexzeit auf dem 486 halbiert (vorher 11,5 µs). Der
Prozessstart brauchte zuerst 3,8 ms: Beim Beenden wurden alle 2 GB nach
belegten Seiten durchsucht, jetzt nur die Bereiche des Prozesses. Das
Nullen neuer Seiten ließe sich später in den Leerlauf verlegen.

## Prüfung

**Netzlaufwerke:** `smbtest.py` startet ein eigenes Samba und arbeitet auf der
Freigabe: falsches Kennwort, `COPY` mit 3 MB hin und zurück, lange Namen,
Umleitung, `REN`, `MOVE`, `ATTRIB`, `DEL`, 300 kleine Dateien, Änderungen
durch andere, Programm vom Netz, zwei Programme zugleich, Neustart und Ausfall
des Servers, schreibgeschützte Freigabe. In QEMU ohne Fehler mit SMB 2.0, 2.1,
3.0 und 3.1.1, auch verschlüsselt, mit allen drei Netzkarten, UEFI, 486 mit
2 MB. In 86Box 12 MB hin und zurück, danach bytegleich: 486SP3C mit 8 MB und
RTL8139, P3B-F mit PRO/100. SMBCLI und NET der 6.8 aus derselben Quelle
kopieren in QEMU ebenso. Nicht geprüft: Windows als Server, echte Karten.

**SCSI-Controller:** In QEMU (53C895A) Lesen, Schreiben, defekte Sektoren, CD
und Wechsel, FORMAT und SYS mit Start von der neuen Platte. In 86Box Start von
der SCSI-Platte, 12 MB von Platte zu Platte und von CD kopieren, FC und CHKDSK;
danach auf dem Baurechner alles bytegleich und `fsck.fat` ohne Befund:

| Maschine | Karten |
|---|---|
| P3B-F, 256 MB | BT-958D, AHA-2944UW, AHA-2940U2W, NCR 53C875 |
| 486SP3C, 32 MB | NCR 53C810, AHA-154xCF, BT-542B |
| AIR 54TDP (EISA, i430HX), 64 MB, Start von Diskette | AHA-274x |

`TEST=DISK` und `TEST=WRITE` ohne Fehler an BT-958D, AHA-2944UW, 53C810 und
AHA-154xCF. Die 6.8 startet mit dem berichtigten NCR-Kern von der Platte und
kopiert richtig (QEMU). Nicht geprüft: echte Karten, abgelaufene Fristen,
defekte Sektoren an anderen Karten als dem NCR, zwei Controller zugleich.

**Netz:** `nettest.py` bedient das System über die Tastatur gegen einen
Webserver und einen Namensdienst auf dem Baurechner: DHCP, erneuern und
freigeben, feste Adresse, PING (auch auf sich selbst, ins Leere und mit
Strg+C), Namen, WGET mit 6 MB, Weiterleitung, Stückelung, https mit geprüftem
Zeugnis; danach Vergleich aller Dateien und `fsck.fat`. Läuft mit RTL8139 (486
mit 2 MB), PRO/100 (UEFI) und VirtIO, dazu VirtIO 0.9 mit 2 % verlorenen und
ebenso vielen überholten Paketen. In 86Box RTL8139 und PRO/100 (82557, 82558) je
auf dem 486SP3C und dem P3B-F, zuletzt beide zugleich an einem Interrupt; die 6 MB je Karte
waren gleich. Die Rechenkerne
liefern in 480 Fällen dasselbe wie die Fassung der 6.x, `tools/pkitest.py` (RSA,
ECDSA, Zeugnisse) ist ohne Fehler. Drei verschiedene Karten
zugleich einmal von Hand in QEMU. Nicht geprüft: ein echtes Netz, echte Karten,
Server im Internet.

**Disketten und CDs:** `cdtest.py` (486 mit IDE, virtio-scsi, AHCI) liest, schreibt
und wechselt im laufenden System zwei Disketten und drei CDs (Joliet, Rock
Ridge, nur kurze Namen), nimmt sie heraus, prüft Schreibschutz und volle
Diskette, formatiert eine und prüft danach alle mit `fsck.fat`. Es fand einen
Datenverlust: Eine Datei, die gerade erst geschrieben war, fehlte nach dem
Wechsel, seitdem schreibt der Kernel beim Schließen. `cdboot.py` (486 mit
4 MB, UEFI mit AHCI, virtio-scsi mit FAT32) startet von der CD, bricht SETUP
einmal ab, richtet die einzige, leere Platte ein, startet allein von ihr und
vergleicht jede Datei. `fmttest.py` legt auch die fünf Diskettenformate an. In
86Box: P3B-F (ATAPI-CD am zweiten Kanal) von CD gestartet, SETUP auf die leere
Platte, Start von ihr mit der CD im Laufwerk, `CHKDSK A:`; 486SP3C (ATAPI-CD
als Slave neben der Platte) mit beiden Medien lesen, wechseln, herausnehmen,
formatieren, dazu einmal mit echter Diskettengeschwindigkeit. `fsck.fat` ohne
Befund. Nicht geprüft: 360 KB, 1,2 und 2,88 MB, Laufwerk B:, echte Laufwerke.

**FDISK und SETUP:** `setuptest.py` bedient sie über die Tastatur (486 mit
4 MB, UEFI, AHCI) mit einer leeren und einer belegten Platte: Abbrechen, die
Sperre bei offenen Dateien, SETUP auf die leere (FAT32 und FAT16), dann FDISK
auf der belegten mit fremdem Startcode, während ihre Laufwerke eingehängt
sind: ein logisches Laufwerk löschen, ein kleineres anlegen, eine Partition
aktivieren. Danach sind Startcode, übrige Partitionen und Dateien
unverändert, `fsck.fat` findet auf allen drei Platten nichts, und der Rechner
startet allein von der neuen. In 86Box auf 486SP3C und P3B-F: SETUP auf eine
leere Platte, `fsck.fat` ohne Befund, Start allein von ihr. NumLock in QEMU
mit beiden Zuständen des BIOS. FDISK ist auch als 16-Bit-Fassung
gebaut und legt dort eine Partition an (QEMU).

**FORMAT, LABEL und SYS:** `fmttest.py` formatiert auf dem Baurechner 117
Laufwerke (FAT12, FAT16, FAT32, die Grenzen dazwischen, defekte Stellen) mit
den Prüfungen von GCC auf falsche Zugriffe; `fsck.fat` und der eigene
Prüfkern finden nichts. `fmtboot.py` richtet im laufenden System (486 mit
2 MB, UEFI, AHCI) eine leere zweite Platte mit FAT16, FAT32, FAT12 und einer
fremden Partition ein: Fehlermeldungen, FORMAT mit und ohne `/Q`, `/S`,
`/V`, LABEL auch auf `C:`, die Sperre bei offenen Dateien. Danach startet der
Rechner allein von der neuen Platte, über das BIOS von FAT16 und FAT32, über
UEFI von FAT16. In 86Box auf 486SP3C
und P3B-F über IDE: FORMAT mit und ohne `/Q`, `/S`, LABEL (auch auf `C:`),
CHKDSK, SHUTDOWN, danach `fsck.fat` ohne Befund und Start allein von der
neuen Platte.
Die geänderten Quellen von CMD und SYS sind auch als 16-Bit-Fassung gebaut;
SYS macht dort eine leere Diskette startfähig (QEMU).

**Task-Manager und KILL:** `tasktest.py` bedient sie über die Tastatur (486
mit 2 MB, Pentium II, UEFI): rechnende Programme, auch mit höchstem Vorrang,
wartende im Vollbild, KILL mit Nummer und Name, ein CMD samt dem Programm
darunter, was nicht zu beenden ist, danach der Speicher. `PTEST` prüft die
Aufrufe selbst. In 86Box (486SP3C und P3B-F) `PTEST` ohne Fehler; ein Programm,
das mit höchstem Vorrang rechnet, mit Strg+Umschalt+Esc beendet, CMD lässt sich
nicht beenden, nach SHUTDOWN `fsck.fat` sauber.

**CHKDSK und AUTOCHK:** `chktest.py` lässt den Prüfkern auf dem Baurechner
laufen, mit den Prüfungen von GCC auf falsche Zugriffe: 66 gezielte Schäden
auf FAT12, FAT16 und FAT32 und 1.900 zufällige, ein Teil davon mit einer
Reparatur, die mittendrin abbricht. Danach findet `fsck.fat` nichts mehr
(bei den zufälligen Schäden Schreibweisen ausgenommen, die DOS nicht stören),
ein zweiter Lauf auch nicht, und Dateien, die der Schaden nicht traf, sind
Byte für Byte gleich. Ohne `/F` ändert sich kein Byte. Dazu die Abstürze
mitten im Schreiben (`writetest.py absturz`): nach der Reparatur ist jede
gesicherte Datei da. `chkboot.py` prüft im laufenden System (486 mit 2 MB,
AHCI): Reparatur von `C:` beim Start, Vormerken, `D:` mit FAT12, FAT16 und
FAT32 im Betrieb, die Sperre aus einer zweiten Sitzung, `AUTOCHECK=`, F5,
fehlendes `AUTOCHK.EXE`, defekte Sektoren (die Prüfung meldet sie und kommt
zu Ende). In 86Box auf 486SP3C und P3B-F über IDE: beschädigtes `C:` (nicht
abgemeldet, verlorene Kette) beim Start repariert, Vormerken mit `CHKDSK C:
/F` und Prüfung beim nächsten Start, `CHKDSK E: /F` im Betrieb, SHUTDOWN;
danach `fsck.fat` ohne Befund.
`/R` (30.12.2026): `chktest.py … defekt` macht auf dem Baurechner Sektoren an jeder Stelle unlesbar (frei,
Anfang, Mitte und Ende von Dateien, Verzeichnisse, Stamm, volles Laufwerk) und vergleicht danach jede Datei;
`chkboot.py` wiederholt es in QEMU mit echten Lesefehlern des Laufwerks, auch für `C:` beim Start. Nicht
geprüft: eine wirklich defekte Platte (86Box kann keine Lesefehler).

**VirtIO und AHCI** (nur QEMU): Start bis zum CMD von virtio-blk (Fassung 1.0
und alte Fassung), virtio-scsi und AHCI, mit BIOS und mit UEFI (i440fx, q35,
hinter einem PCIe-Port, Register über 4 GB, 5 GB RAM); zweite Platte,
nur lesbare Platte, 4096-Byte-Sektoren (Meldung). `writetest.py -bus=...`:
Schreiben je Anschluss ohne Fehler, defekte Sektoren, zwölfmal mitten im
Schreiben abgeschaltet; dazu mit absichtlich fehlendem Interrupt. Nicht
geprüft: Proxmox/KVM und echte Rechner. 86Box hat weder VirtIO noch AHCI; dort
lief die Gegenprobe über IDE auf 486SP3C und P3B-F: Start, `PTEST` 0 Fehler,
Prozess starten 1.661 und 193 µs wie vorher, COPY, SHUTDOWN, `fsck.fat` ohne
Befund.

Dabei fiel ein älterer Fehler auf: Nach COPY startete das nächste Programm
erst beim zweiten Versuch. Die Dateisuche von COPY hatte den leeren Platz 2
(Fehlerausgabe) belegt und wurde als Fehlerausgabe weitergegeben. Seitdem hat
das erste Programm alle drei Ausgaben, und neue Handles beginnen bei 3.

**UEFI** (QEMU mit OVMF, x64): die ganze Bedienprüfung von CMD und den
Sitzungen wie mit BIOS, das Bild aus den Punkten zurückgelesen
(`qemutty.py`, Schalter `-uefi`), Ausschalten und Neustart, Prüfung der
Programme, Speicherprüfung mit 3 GB, q35 mit 5 GB und 1920 × 1080. Von Hand:
800 × 600, virtio-vga, Lader auf einem USB-Stick mit GPT und Kernel auf der
IDE-Platte, dazu die Meldungen bei fehlendem oder beschädigtem `ATDOS.SYS`
und bei virtio-gpu ohne linearen Bildspeicher. Nicht geprüft: Proxmox/KVM und
echte UEFI-Rechner. 86Box hat kein UEFI; dort liefen mit diesem Stand der
BIOS-Start, `PTEST` (0 Fehler), SHUTDOWN und `fsck.fat` ohne Befund, auf
486SP3C und P3B-F.

**Sitzungen** (`sesstest.py`, QEMU 486 mit 8 MB): Bild, Tasten, Titel und
Vollbild je Sitzung, Alt+Esc in beide Richtungen, Liste mit Auswahl und
Beenden, Strg+C nur vorn, EXIT, DETACH, Speicher danach zurück; dasselbe
ohne `CONHOST.EXE`. `PTEST` legt dazu 20-mal zwei Sitzungen an und prüft die
Fehlerfälle. In 86Box (486SP3C und P3B-F) von Hand: START mit CMD und EDIT,
Umschalten, Liste, Entf, EXIT, SHUTDOWN, `fsck.fat` ohne Befund, `PTEST`
0 Fehler. Threads, Platten und Schreiben liefen in 86Box mit diesem Stand
nicht noch einmal. Dort fiel auf, dass jedes Programmende zuerst das ganze
Bild neu zeichnete (1,1 ms auf dem 486); behoben.

**QEMU** (`kernel7/test.sh`, 68 Prüfungen, 0 Fehler): 486 mit 2 und 32 MB,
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

`TEST=PROC` (486 mit 2 und 32 MB, Pentium II mit 256 MB; dazu 86Box) läuft
selbst in Ring 3 (`prog/ptest.c`): 20 Arten abzustürzen, vom Nullzeiger
über `CLI` und Portzugriff bis zum Schreiben in den Kernel, jede mit der
erwarteten Ausnahme und ohne Folgen für die anderen; getrennter Speicher;
falsche Zeiger, Handles und Nummern; gemeinsame Objekte zweier Prozesse
samt verwaistem Mutex; Threads; Beenden von außen; Reservieren, Rechte,
Rückgabe; Speicher bis zum Letzten belegen; FPU in zwei Prozessen; Filter;
40 Programme mit je bis zu 3.000 beliebigen Aufrufen; am Ende kein Speicher
verloren.

`TEST=DISK` (486 mit 2, 8 und 16 MB, Pentium II mit 256 MB; dazu 86Box)
läuft in Ring 3 (`prog/dtest.c`) auf zwei Platten, die `mkdisk.py` mit
mtools und mkfs.fat füllt: FAT12, FAT16 und FAT32, primär und logisch,
zerstückelte Dateien, Verzeichnis mit 303 Einträgen, lange Namen mit
Umlauten. 41 Dateien gegen ihre CRC-32, in großen und krummen Stücken,
von drei Threads zugleich, 500-mal an beliebiger Stelle; Programm von der
Platte; der Cache macht einem Programm Platz, das fast allen Speicher
belegt, und Lesen geht dann weiter.

`TEST=WRITE` (486 mit 2, 3, 4 und 16 MB, Pentium II mit 256 MB; dazu
86Box) läuft in Ring 3 (`prog/wtest.c`) auf allen vier Laufwerken: 15 Arten
von Namen, verbotene Namen, Anhängen, Lücken, Kürzen, falsche Zeiger,
Attribute, Umbenennen und Verschieben, 300 Dateien in einem Verzeichnis,
1.500 zufällige Schritte gegen eine Kopie im Speicher, drei Threads
zugleich, Laufwerk und Stammverzeichnis voll. `writetest.py` prüft danach
mit fremden Werkzeugen: `fsck.fat` ohne Befund, beide FATs gleich,
Kennzeichen „sauber“, 116 neue Dateien gegen ihre CRC-32, die alten
unverändert. Dazu:

- **Ausschalten mittendrin** (`TEST=CRASH`, zwölf Läufe je Durchgang, 486
  mit 2 und 8 MB): Ein Programm legt an, ersetzt und löscht ohne Pause, QEMU
  wird zu einem zufälligen Zeitpunkt beendet. Alles als gesichert Gemeldete
  war vollständig da; `fsck.fat` fand höchstens übrige Cluster, eine
  ältere zweite FAT oder den doppelten Namen von oben.
- **Sektor nicht beschreibbar:** D: meldet sich ab, die anderen drei
  Laufwerke bestehen die ganze Prüfung.

Mit 2 MB fand die Prüfung einen echten Fehler: Beim Löschen einer Datei mit
36 MB auf FAT32 ging der Speicher für die geänderte FAT aus, und Cluster
blieben belegt. Seitdem wird die FAT dabei zwischendurch geschrieben. In
86Box fiel auf dem 486 eine Bremse auf: Beim Anhängen an große Dateien lief
der Kernel deren Clusterkette immer wieder von vorn ab; das Ende merkt er
sich jetzt eigens.

`shelltest.py` bedient die Befehlszeile über die Tastatur: alle Befehle,
Verlauf, Strg+C, zwei defekte Sektoren (in einer Datei und mitten in einem
Programm), Strg+Alt+Entf (danach `fsck.fat` ohne Befund), am Ende fehlt
kein Speicher. Dafür fehlt auf der Platte `CMD.EXE`.

`cmdtest.py` (486 mit 2 MB, Pentium II mit 256 MB; dazu 86Box) bedient CMD
ebenso: Umlenkung, Pipes mit bis zu drei Programmen, `&`, `&&`, `||`,
Verzeichnisse und Namen mit Umlauten, die Werkzeuge, EDIT (Schreiben,
Markieren, Kopieren, Suchen, Menü, Speichern), LESS auch hinter einer Pipe, Ergänzen mit Tab,
Umgebung und verschachteltes CMD, Stapeldateien mit FOR, IF, GOTO, SHIFT und
CALL, Strg+C in der Zeile, im Programm, in der Pipe und im inneren CMD, Datum
stellen, SHUTDOWN. Danach `fsck.fat` ohne Befund und genau die erwarteten
Dateien; Pipes und verschachteltes CMD in Folge lassen keinen Speicher
liegen.
`prog/ptest.c` prüft Pipes, zweite Handles, Umgebung und gebundene Kinder,
dazu Vollbild (zweiter Bewerber, Absturz im Vollbild, falsche Zeiger und
Längen) und das Aufzählen der Prozesse.

`starttest.py` startet mit vier CONFIG.SYS: F5, F8, der Datei der 6.x und
einer mit Fehlern (falsche Schlüsselwörter, überlange Zeile, fehlende
Programme, PROTSHELL, die es nicht gibt); jedes Mal steht am Ende CMD mit der
richtigen Umgebung da.

Einmalig dazu 32
Läufe von `TEST=DISK` mit zufällig beschädigten FATs, Verzeichnissen und
Bootsektoren auf der zweiten Platte: kein Absturz, kein Hänger; ebenso 15
Läufe von `TEST=WRITE`.

**86Box:**

| Maschine | Ergebnis |
|---|---|
| 486SP3C, i486DX/33, 32 MB, Millennium II, Diskette (Maschine des Nutzers, ohne seine SCSI-Platten), dazu zwei IDE-Platten (CHS, 5.400 U/min) | startet; Prüfung der Programme, Threads, Platten und des Schreibens ohne Fehler, Uhr höchstens 2,7 ms in 5 s; CMD mit Kopieren und Vergleichen von 5 MB, Pipes, Strg+C, Uhr stellen und Neustart; CONFIG.SYS und AUTOEXEC.CMD, F8, EDIT (ändern, speichern), LESS, MEM und die Prüfung der Programme samt Vollbild ohne Fehler, danach `fsck.fat` ohne Befund; Stapelüberlauf im Thread wird gemeldet. Speicherprüfung und Schreibschutz mit dem ersten Stand (c403d65) |
| P3B-F, Pentium II/233, 256 MB, S3 Trio3D/2X, IDE-Platten an beiden Kanälen (5.400 U/min) | startet von C:; Prüfung der Programme, Threads, Platten und des Schreibens ohne Fehler (alle Laufwerke danach mit `fsck.fat` ohne Befund); mittendrin ausgeschaltet, 41 gesicherte Dateien vollständig; CMD, Startdateien, EDIT, LESS und MEM wie auf dem 486; Uhr +0,4 und +3,4 ms in 5 s |
| dieselbe Maschine mit i486SX/33 ohne FPU | Prüfung der Programme ohne Fehler (Stand 82795af9); wer rechnet, endet mit Ausnahme 7 (ein FPU-Emulator fehlt noch) |
| ASUS 386, 386DX/40, 4 MB | hält wie gewollt mit der Meldung, dass ein 486 nötig ist (c403d65) |

Die Prüfungen von Threads, Platten und Schreiben liefen in 86Box mit dem Stand
vor CONFIG.SYS und EDIT, in QEMU mit dem neuen.

USB (27.12.2026): `kernel7/usbtest.py` steckt in QEMU Tastatur und Stick an UHCI,
OHCI, EHCI mit Begleitern und xHCI (QEMU und NEC), auch hinter einem Hub, tippt
auf der USB-Tastatur, kopiert hin und zurück, zieht den Stick im Leerlauf und
mitten im Kopieren ab, steckt einen anderen, wechselt die Tastatur und
vergleicht danach mit `fsck.fat` und `mtools`; dazu Start vom Stick über BIOS und
UEFI, 486 mit 2 MB. Einzeln geprüft: SETUP auf einen leeren Stick und Start
davon, FORMAT und CHKDSK. In 86Box: P3B-F (PIIX4-UHCI) mit Tastatur und Stick, mit dem Stick an
einer OPTi 82C861 (OHCI), 486DX/33 mit Stick und Tastatur an der OPTi-Karte;
je 12 MB hin und zurück gleich, `CHKDSK` und `fsck.fat` ohne Befund. EHCI und
xHCI gibt es in 86Box nicht.

Auswerfen (02.01.2027): `kernel7/ejecttest.py` wirft in QEMU einen Stick mit zwei Partitionen und eine
CD aus, in der Befehlszeile und im Datei-Manager, auch während eine Datei offen ist, und prüft danach
Inhalt und `fsck.fat`. In 86Box am P3B-F (UHCI) `EJECT` nach dem Kopieren auf den Stick.

Grafik (27.12.2026): `kernel7/guitest.py` bedient die Oberfläche in QEMU mit
Tasten und Maus: Prüfbild mit allen Aufträgen Punkt für Punkt, verschieben (auch
über den Rand), Größe ändern, Vollbild, CMD im Fenster, zufällige Bytes von
200 Verbindungen, KILL des Dienstes und neuer Start; nach jedem Durcheinander
muss ein völlig neu gezeichnetes Bild gleich aussehen. Ohne Fehler auf der
Standard-VGA mit PS/2-Maus, auf dem 486 mit USB-Maus und unter UEFI mit
USB-Tablett. In 86Box Millennium, Millennium II und Mystique auf dem P3B-F,
Millennium auf dem 486SP3C: Das Prüfbild ist mit 16 und (Millennium) 32 Bit
dasselbe wie in QEMU, dazu Maus, Verschieben, Wechsel zu Text, Ende, KILL und neuer
Start, 1280×1024 mit 32 Bit, Mystique mit 2 MB. Nicht geprüft: echte Karten.

Programm-Manager (27.12.2026): `kernel7/pmtest.py` bedient ihn in QEMU mit Maus und
Tasten und liest das Bild: Menüs, Programme mit und ohne Fenster starten, anlegen und
löschen, Gruppen anlegen und verschieben, Symbole ziehen, Symbol und Vollbild, Frage
vor dem Schließen, Beenden, erneuter Start mit gemerkten Gruppen, Ausschalten; danach
ist die Platte ohne Befund. Ohne Fehler mit PS/2-Maus, auf dem 486 mit 4 MB und
USB-Maus und unter UEFI mit USB-Tablett. Dazu viermal 45 Sekunden zufällige Klicks und
Tasten ohne Absturz. In 86Box auf dem 486SP3C (Millennium) und dem P3B-F
(Millennium II, Mystique): starten, Menüs, Dialoge, Gruppe ziehen, Uhr, MEM, Beenden,
Ausschalten.

Nur in 86Box aufgefallen: Legt die CPU `CS` auf den Stapel, steht in der
oberen Hälfte Zufall (QEMU legt 0 ab). Segmentwerte aus dem Rahmen immer
auf 16 Bit kürzen.

Beim Bau der Threads gefunden: Die 486-Prüfung im Lader lässt das
NT-Flag gesetzt. Mit Threadwechseln im Interrupt führte das zu
Ausnahme 10 beim `IRET`; `x86/entry.asm` setzt die Flags jetzt zurück.

Nicht geprüft: Proxmox/KVM, ein BIOS ohne E820h.

Datei-Manager, Editor, Zwischenablage und Aussehen (27.12.2026): `kernel7/filetest.py`
kopiert, ersetzt, zieht, verschiebt, benennt um und löscht mit Maus und Tasten,
ändert einen UTF-8-Text und trägt ihn über die Zwischenablage in einen zweiten Editor;
danach vergleicht es die Platte Byte für Byte (mtools, `fsck.fat`). Auf dem 486 mit
4 MB und USB-Maus und unter UEFI mit Tablett. `pmtest.py` schaltet dazu das Aussehen
um und zurück. Vier Läufe mit zusammen 520 zufälligen Klicks und Tasten auf beide
Programme und den Programm-Manager: neu gezeichnet immer dasselbe Bild. 86Box: 486 mit
Millennium und Pentium II mit Millennium II, beide Programme, Aussehen, Ausschalten. Dabei
gefunden: Feste Fenster ließen sich im neuen Aussehen nicht am Titel ziehen
(gelesen wurde hinter einer Tabelle). Nicht geprüft: echte Hardware.

Datei-Manager von Microsoft und Fensterschnittstelle (28.12.2026): `filetest.py`
bedient jetzt das Original und vergleicht danach die Platte wie zuvor, `guitest.py`
prüft dazu `CTLTEST`. QEMU mit 4, 8 und 32 MB, 486 und UEFI, beide Aussehen, dazu
Formatieren einer Diskette, Lesen einer CD, 75 MB kopieren und abbrechen, sechs Läufe
mit zusammen über 700 zufälligen Klicks und Tasten. 86Box: 486 mit Millennium und
Pentium II mit Millennium II, 44 Dateien kopiert und verglichen. Dabei gefunden: Ein
Dialog, den ein anderer Thread schloss, wartete auf die nächste Mausbewegung, und das
Kopieren hielt die Fenster fest, sobald ein zweiter Thread lief. Nicht geprüft: echte
Hardware.

Programme der 6.x (28.12.2026): `kernel7/apptest.py` rechnet, deckt Karten auf und nimmt
zurück, kopiert Zeichen, sichert und öffnet einen Kalender mit Umlauten und beendet im
Task-Manager ein Programm, das hängt; auf dem 486 mit 4 MB und USB-Maus und unter UEFI.
Vier Läufe mit zusammen über 400 zufälligen Klicks und Tasten auf alle fünf: neu gezeichnet
dasselbe Bild, bis auf Uhr, Spielzeit und CPU-Anzeige.
86Box: 486 mit Millennium und Pentium II mit Millennium II, das Prüfbild samt Umkehren und
gepackten Bildern gleich wie in QEMU bis auf die Rundung auf 16 Bit. Dabei gefunden: Ein
Fenster, das vor dem Öffnen seine Größe änderte, wurde um den Rahmen zu groß, und der
Programm-Manager zeichnete den Rollbalken einer Gruppe manchmal quer. Die Schreibprüfung
der NVMe-Platten startete von der falschen Platte (`writetest.py`). Nicht geprüft: echte
Hardware.

Treiber für USB-Mäuse, NVMe und große Platten (28.12.2026): `kernel7/bigtest.py` legt ein
Laufwerk quer über die Grenze von 128 GB (IDE, 300 GB) bzw. hinter 2 TB (GPT,
3 TB, an NVMe, AHCI, virtio-blk und virtio-scsi), kopiert 30 MB, vergleicht und lässt
`fsck.fat` nachsehen; bei GPT mit beschädigter vorderer Tabelle. NVMe dazu mit den
Prüfungen der anderen Platten: Schreiben, defekte Sektoren, FORMAT und SYS mit Start
von der neuen Platte, CMD unter UEFI. Mit einem Kernel, der jeden sechzigsten Auftrag
nicht abschickt, kam die Karte jedes Mal wieder, und alle Dateien stimmten.
`tests/chip/hidtest.c` prüft das Lesen der Mausbeschreibungen mit fünf Bauarten und 400.000
verfälschten; `filetest.py` rollt mit dem Rad. In 86Box: P3B-F mit 128-GB-Platte, 12 MB
hin und zurück, mit den kurzen Befehlen und (Kernel mit herabgesetzter Grenze) mit denen
für 48 Bit; 486SP3C dasselbe mit den kurzen; USB-Maus am P3B-F: Zeigen, Klicken,
Doppelklick. Größer als 128 GB kann 86Box keine Platte, NVMe hat es nicht, das Rad
kam unter Xvfb nicht an. Nicht geprüft: echte Hardware.

IDE auf dem gemeinsamen Kern (29.12.2026): alle Platten-, Schreib- und CD-Prüfungen aus
`test.sh` in QEMU, dazu in 86Box auf P3B-F (UDMA 2) und 486SP3C zwei Sitzungen, die
zugleich zwischen zwei Platten kopieren und von der CD lesen: Dateien gleich,
`fsck.fat` ohne Befund.

DMA für IDE (28.12.2026): `test.sh` prüft die IDE-Platten in QEMU jetzt mit DMA und
zweimal ohne (`-M isapc`), auch mit defekten Sektoren. Mit einem Kernel, der jeden
vierzigsten Auftrag nicht startet, und einem, der keinen startet, stimmten in
`bigtest.py` alle Dateien; der zweite wechselte nach drei Ausfällen auf PIO. In 86Box:
P3B-F mit UDMA 2 (vom BIOS eingestellt), 96 MB geschrieben, gelesen, verglichen,
CHKDSK und `fsck.fat` ohne Fehler; 486SP3C ohne DMA dasselbe kleiner. Nicht geprüft:
echte Hardware, Multiword-DMA, ein Controller, dessen BIOS keine DMA einstellt.

**Schreibprogramm und Terminal** (28.12.2026): `apptest.py` tippt in Write mit Formaten
und Schriftdialog, sichert, vergleicht die `.WRI` und das Bild nach dem Öffnen.
`termtest.py` spielt die Gegenstelle an COM1 (Text, Farben, 60 Zeilen am Stück, XMODEM
mit gestörten Blöcken in beide Richtungen, XOFF) und einen Telnet-Server;
`-ssh=PORT -kennwort=DATEI` prüft dazu SSH gegen einen echten `sshd`. QEMU: 486 mit
4 MB, 32 MB, UEFI. 86Box: 486SP3C mit 4 MB und P3B-F, Tippen, Schriften, Text und
XMODEM über COM1. Ein Zufallslauf je Programm blieb ohne Absturz.

**Systemsteuerung** (28.12.2026): `ctltest.py` startet mit einer fertigen WIN.INI (Farben,
Muster, Bild, Schoner mit Kennwort) und sieht nach, ob alles gilt, öffnet dann alle acht
Seiten, ändert Farben, Muster, Bild, Schriften, Maus, Tastatur, Uhr und Land und vergleicht
Bildschirm und Dateien. QEMU: 486 mit 4 MB, 32 MB, UEFI, mit PS/2-,
USB-Maus und Tablett. 86Box: 486SP3C mit Millennium und P3B-F mit Millennium II:
Wiederholrate, Zeigergeschwindigkeit, Muster, Schoner. Nicht geprüft: echte Hardware.
`pagetest.py` (30.12.2026) prüft Netzwerk, Dienste, Konsole und MIDI-Mapper: feste Adresse
sofort und nach dem Neustart, Rechnername, NetBIOS beenden, starten und weglassen, Weiß auf
Blau im Fenster der Befehlszeile und ein Lied, das der Mapper eine Oktave höher spielt.
QEMU: 486 mit 4 MB, 32 MB, UEFI. Reine Programmlogik, daher ohne 86Box.
Dabei gefunden: Der Prüfkern ohne Plattentreiber (`TEST=PROC`) stürzte etwa einmal in
40 Läufen ab, weil ein Zufallsaufruf eine nie angelegte Sperre traf (`MUTEX_INIT`); der
ausgelieferte Kernel legt sie beim Start an. Danach 100 Läufe ohne Fehler.

**Drucken** (28.12.2026): `printtest.py` druckt eine Prüfseite auf allen sieben Druckern,
hoch und quer, liest PCL, PostScript (Ghostscript) und die Nadeldaten zurück und vergleicht
Lage und Farben; dann zwei Aufträge aus dem Editor, einen davon im Druck-Manager gelöscht,
beim anderen jede Zeile gezählt. QEMU: 486 mit 4 MB, 32 MB, UEFI. Von Hand dazu
Schreibprogramm (vier Seiten mit Bildern), Terminal, Kalender, `FILE:` und ein Rechner ohne
Druckeranschluss. `lpttest.py` (30.12.2026) druckt über USB auf einen nachgebildeten
Drucker (`tools/usbprn.py`), der stockt, wird abgezogen und wieder gesteckt, an allen vier
Arten von Controllern, dazu über Port 9100, LPR und IPP; jedes Byte muss genau einmal
ankommen. Einen USB-Drucker hat 86Box nicht; dort liefen
nach dem Umbau USB-Tastatur, Stick (12 MB hin und zurück, gleich) und LPT1 am 486SP3C
(OPTi, OHCI) und am P3B-F (UHCI). 86Box: 486SP3C mit Epson-Nadeldrucker und P3B-F mit PostScript-Drucker,
beide Seiten wie in QEMU. Nicht geprüft: echte Hardware und echte Drucker.

**Hilfe** (28.12.2026): `helptest.py` drückt `F1` in zehn Programmen und im
Programm-Manager und sieht nach, ob die richtige Seite kommt; dann Verweis, kurze
Erklärung, Inhalt, Blättern, Zurück, Suchen, Kopieren in den Editor, Drucken, ein zweiter
Auftrag an die laufende Hilfe und `LANG=EN`. Ohne Fehler auf einem 486 mit 4 MB und mit
UEFI. 86Box (486DX/33 mit Millennium, Pentium II mit Millennium II): `F1` und Suchen wie in
QEMU. Die 16-Bit-Fassung von WINHELP aus denselben Quellen läuft in QEMU unverändert, ihre
Hilfedateien sind Byte für Byte die alten.
Fremde Hilfedateien (die von Open Watcom, nur zum Prüfen, in QEMU): `ide`, `resdlg` und
`clib` (2,7 MB) bis zum letzten Thema durchgeblättert, Bilder richtig. Dabei gefunden:
`GuiSetDIBitsToDevice` zeichnete bei Bildern in Streifen immer das ganze und las über das
Ende hinaus.
Ganze Reihe `test.sh`: 124 Prüfungen, davon fünf erst nach zwei Korrekturen gut:
`DosAppend` schrieb nach `DosSeek` weiter am Ende (die Druckwarteschlange der 6.x liest und
schreibt mit demselben Handle), und `SYS /A` ließ die eigenen Hilfedateien als fremd liegen.
`tools/syscheck.py` prüft das seitdem auch hier beim Bauen.

**Kontextmenü unten am Bildschirm** (28.12.2026, Fund der 6.8): Das Menü rückt dort nach oben
unter den Zeiger. Im Task-Manager, der es schon beim Drücken öffnet, wählte das Loslassen
gleich „Prozess beenden“. Das erste Loslassen am Aufrufpunkt wählt jetzt nichts
(`gui/menu.c`); `apptest.py` prüft es und schlägt mit dem alten Stand an.

Klang (28.12.2026): `kernel7/soundtest.py` spielt in QEMU bekannte Töne mit `PLAY`, nimmt auf,
was die Karte ausgibt, und rechnet nach: richtige Tonhöhe auf jeder Seite, nichts anderes
dabei, keine Lücke, zwei Programme zugleich, Abbruch mit Esc. SB16, AC'97, ES1370, HD Audio
(auch mit UEFI), AdLib und ganz ohne Karte. `kernel7/soundui.py` erkennt in der Aufnahme die
Klänge der Oberfläche und bedient die Seite „Klang“, auf einem 486 mit 4 MB und mit UEFI.
86Box, Aufnahme ebenso ausgewertet: Sound Blaster 1.0, 1.5, 2.0, Pro, Pro 2 und 16 (486DX/33),
ES1371 und CT5880 (P3B-F), Musik über OPL2 und OPL3. Dabei gefunden: Der SB16 war kaum zu
hören, obwohl `MIXER` 100 % zeigte, und Karten vor dem SB16 spielten bis zu 1,4 % falsch, weil
sie nur ganze Mikrosekunden zählen; der Mischer rechnet jetzt mit ihrer wirklichen Rate.
29.12.2026, 86Box P3B-F, ebenso ausgewertet samt drei Sekunden Aufnahme: ES688, ES1688, Sound
System, Pro Audio Spectrum 16 und Plus, Gravis Ultrasound und MAX, dazu Sound Blaster Pro 2.
HD Audio las QEMU bytweise falsch. Nur in QEMU geprüft: AC'97, ES1370, HD Audio (86Box hat
keine HD Audio). Nicht geprüft: echte Hardware, MPU-401 mit angeschlossenem Klangerzeuger.
Ganze Reihe `test.sh`: 132 Prüfungen, 131 gut. Die eine (Programme, 486 mit 2 MB) zeigte
eine Kernel-Panik: Beliebige Aufrufe weckten den Sicherungs-Thread, bevor `file_init` sein
Ereignis eingerichtet hatte. Es ist jetzt von Anfang an gültig; danach vier Läufe gut (486
mit 2 und 32 MB), Datei-Manager, Klänge der Oberfläche und CMD auf dem 486 wiederholt. Die
übrigen Prüfungen der Reihe liefen mit dem Stand davor.

**Schreibfehler** (28.12.2026, Neuerung der 6.8): `DosWrite`, `DosClose` und `DosBufReset`
melden `FAPI_ERR_WRITE`, `COPY` und `XCOPY` fragen am Ende nach; `COPY` löscht die Kopie, die
nicht ankam. Geprüft mit einem defekten Sektor in QEMU. Dabei gefunden: Der Datei-Manager
konnte Dateien nicht auf ein anderes Laufwerk verschieben. Jetzt kopiert er, wartet, bis die
Kopie auf der Platte ist, und löscht dann die Quelle (`filetest.py` prüft es).

Tastenkombinationen, Windows-Gruppen, Textfenster (28.12.2026): `kernel7/grptest.py`
übernimmt eine `PROGMAN.INI` mit Gruppen (auch einer beschädigten), drückt Tastenkombinationen,
stellt eine im Dialog ein, kopiert und fügt mit Maus, Tasten und Menü ein, trägt 18 Zeilen auf
einmal in eine Datei und vergleicht sie, prüft Einschränkungen und nach dem Ausschalten
`ATPROG.INI`. Auf dem 486 mit 4 MB und USB-Maus und unter UEFI; `test.sh` 134 von 134.
86Box: 486 mit Millennium und Pentium II mit Millennium II, Übernahme beim ersten Start,
Tastenkombination aus einem Textfenster heraus, Markieren mit der Maus, Einfügen. Dabei
gefunden: Eine Taste, die man während des Einfügens drückte, geriet mitten in den Text
oder ging verloren. Nicht geprüft: Gruppendateien aus einem echten Windows 3.x (die
Prüfung erzeugt ihre eigenen), echte Hardware.

Audio-CDs und Medienwiedergabe (28.12.2026): `kernel7/mediatest.py` spielt in QEMU einen Klang,
drei verdichtete Videos und ein unverdichtetes, dazu MIDI über FM. Geprüft werden Tonhöhe und
Dauer in der Aufnahme, das Bild im Fenster gegen das, was `tools/mkavi.py` hineingetan hat,
Pause, Stopp, Vollbild und Fehlermeldungen; auf einem 486 mit 4 MB und unter UEFI. Dabei
gefunden: Mit 4 MB endete `MEDIA` beim Vollbild, weil es drei MB für das gestreckte Bild
wollte. QEMU kennt keine Audio-CDs, deshalb 86Box: 486DX/33 mit SB16 und Pentium II mit ES1371,
CD mit drei Spuren ohne Lücke und mit richtigen Tönen auf beiden Seiten, `CDPLAYER`, `CDPLAY`,
`SPUR03.WAV` Byte für Byte gleich. Nicht geprüft: CD-Laufwerke an SCSI mit Audio-CD, MPU-401
mit Klangerzeuger, echte Hardware. Ganze Reihe `test.sh`: 134 von 136 gut; in den beiden
anderen war im Programm-Manager der Titel „Zubehör“ verdeckt, danach beide wiederholt und gut.
Die 6.x aus denselben Quellen: `PLAY` spielt in QEMU dieselben Töne wie vorher.

Aufnahme (28.12.2026): `kernel7/rectest.py` gibt der Soundkarte über ein eigenes PulseAudio
(`pulse.py`) links 440 und rechts 1000 Hz auf den Eingang, nimmt mit `REC` in fünf Formaten auf
und rechnet nach: Dauer, Tonhöhe, keine Lücke, auch während `PLAY` spielt. AC'97, ES1370 und HD
Audio in QEMU. `kernel7/recui.py` bedient den Klangrecorder (aufnehmen, abhören, CD-Güte,
speichern) und schickt die MCI-Befehle. 86Box mit demselben Ton: Sound Blaster 1.0, 2.0, Pro 2
und 16 (486DX/33), ES1371 (P3B-F); 20 s in CD-Güte auf dem 486 ohne Fehler. Laufen mehrere
Maschinen zugleich, reißt dort der Ton des Emulators selbst ab und zu ab. Der Sound Blaster 1.0
brauchte eine geänderte 86Box: Sie löscht sonst bei jedem Block, was schon aufgenommen ist.
MIDI-Eingang: eine 86Box, die `tests/midi/midiin.txt` an die SB16 schickt; alle Bytes
stimmen, die Zeiten auf wenige Millisekunden. Dabei gefunden: AC'97 in QEMU nahm nur Stille auf,
dort heißt der Wert für „unverstärkt“ stumm. Nicht geprüft: echte Hardware, echtes
Mikrofon und Keyboard, AC'97 und HD Audio außerhalb von QEMU.
Die ganze Reihe (`test.sh`, jetzt 145 Prüfungen): 142 gut im ersten Lauf.
Task-Manager mit UEFI und Systemsteuerung auf dem 486 liefen bei Wiederholungen
durch (die Systemsteuerung scheiterte zweimal unter Last, Grund nicht geklärt).
Die Sitzungen mit UEFI hatten einen echten Grund, der nicht am Ton lag: Gab der
Kernel Startcode und Treiber frei, blieb deren Code in den Seiten stehen. QEMU
hält so eine Seite weiter für Code, und lag ein Kernelstapel darin, dauerte jedes
Schreiben ein Vielfaches (Sitzungsliste 1,7 statt 0,7 s). Die Seiten werden jetzt
beim Freigeben genullt, damit ist die Prüfung gut; danach nur die betroffenen
Prüfungen und die Aufnahme wiederholt. Echte Hardware betraf das nicht.
Offen: HD Audio in QEMU lässt beim gleichzeitigen Aufnehmen und Abspielen in
manchen Läufen einmal rund 42 ms der Wiedergabe aus (`rectest.py -karte=hda`
meldet das). Vermutlich der kleine Puffer von QEMU (46 ms), nicht bewiesen.

Fehlerbehandlung der Hardware (28.12.2026): Ein Testbau schickte jeden 97. Befehl nicht ab und
ließ die Frist ablaufen, bei IDE dazu jedes 9. FLUSH, beim NCR auch BUSY und Unit Attention.
`writetest.py` mit NCR, AHCI, IDE am PCI-Bus und am ISA-Bus: je 160 bis 212 Hänger, alle
Dateien stimmen. 86Box mit CMD 640 (p54sp4) und RZ1000 (plato), mit und ohne diese Hänger:
0 Fehler, `fsck.fat` aller Laufwerke sauber. Netzkarten, deren Sender nach je 400
(RTL8139) bzw. 150 Paketen (PRO/100) stehen bleibt: Neustart nach 3 s, 6 MB über WGET gleich.
Dabei gefunden: Das hängende FLUSH (oben) und Boards mit PCI nur nach Mechanismus 2. Defekter Sektor in QEMU: Meldung auf
der Konsole und als Fenster im Programm-Manager. Speicherfehler: 86Box (P3B-F, dafür geändert,
damit es Mehrbitfehler meldet) hält beim Kopieren mit Adresse an; NMI ohne Ursache in
QEMU läuft weiter. Nicht geprüft: echte Hardware.
Ganze Reihe `test.sh`: 133 von 133; die Auswertung des NMI kam danach, dafür Ausnahmen
und CMD auf dem 486 wiederholt.

Diagnose (28.12.2026): `kernel7/devtest.py` schlägt die Seiten auf, vergleicht Geräte und
Treiber, steckt viermal einen USB-Stick ein und ab, speichert den Bericht und liest ihn von der
Platte; einmal auf einem 486 mit 4 MB (NCR 53C895A, RTL8139, UHCI, SB16, CD), einmal unter UEFI
(AHCI, NVMe, xHCI, VirtIO-Netz, AC'97). 86Box: 486DX/33 mit Millennium und SB16, Pentium II
(P3B-F) mit Millennium II und ES1371. Dabei gefunden: `GuiDrawText` ließ Text über den Rand
des Rechtecks laufen; jetzt schneidet es ab wie die 6.x. Nicht geprüft: echte Hardware.

HPFS, ext und exFAT (29.12.2026): `kernel7/fstest.py` lässt das Schreibprogramm der FAT-Prüfung
auf HPFS, ext2 und ext3 laufen (Blöcke zu 1, 2 und 4 KB) und schaltet mitten im Schreiben aus;
danach prüfen `tools/hpfsck.py` und `e2fsck` die Platte. `kernel7/fsread.py` vergleicht
Verzeichnisbäume, die Linux angelegt hat (ext4, auch mit 64 Bit, ein offenes Journal, exFAT).
86Box: 486DX/33 mit AHA-1542 und P3B-F mit BusLogic BT-958, je eine Platte mit 1 GB und drei
Laufwerken; `\DOS` von FAT nach HPFS, weiter nach ext3 und zurück nach HPFS kopiert, alles
zusammen unter einer Minute, Dateien bytegleich, alle drei Dateisysteme laut Prüfprogramm
sauber. Dabei gefunden: die geteilte Interruptleitung (oben, „SCSI“). Nicht geprüft: echte
Hardware, Platten von OS/2 selbst.
CHKDSK, FORMAT und Start (29.12.2026): `kernel7/chkfstest.py` legt auf dem Baurechner Laufwerke von
2 MB bis 31 GB an und beschädigt andere zufällig; meldet CHKDSK Erfolg, müssen `hpfsck.py` und
`e2fsck` zustimmen, und ohne `/F` darf sich kein Byte ändern (über 4000 Schäden, ohne Fehler).
`chkboot.py` meldet vier Laufwerke mit vier Dateisystemen zugleich nicht sauber ab und lässt AUTOCHK
arbeiten. `fsboot.py` richtet mit SETUP und mit `FORMAT /S` HPFS, ext2 und ext3 ein, startet allein
davon (BIOS und UEFI), schaltet mitten im Kopieren aus und startet wieder. 86Box: 486DX/33 mit
AHA-1542 und P3B-F mit BusLogic BT-958, je ein HPFS- (500 MB) und ein ext3-Laufwerk (300 MB)
formatiert, mit SYS versehen und von jedem allein gestartet. Dabei gefunden: Unter UEFI galt eine
Setup-CD, deren Startabbild die Firmware mit 512 Byte je Block zeigt, nicht als Startlaufwerk; der
Lader fragt jetzt den Gerätepfad.
Ganze Reihe `test.sh`: 174 von 178 gut. Zwei zeigten Fehler, beide behoben und nachgeprüft: das
Schreiben mit 2 MB (dem Kernel fehlten Seiten, siehe „Speicher nur bei Bedarf“) und ein Suchmuster in
`chkboot.py`. Fenster unter UEFI und die Aufnahme mit HD Audio schlugen nur in der Reihe fehl, einzeln
wiederholt nicht.
Ganze Reihe `test.sh`, jetzt 161 Prüfungen: 149 gut im ersten Lauf, die übrigen 12 bei der
Wiederholung. Neun davon erwarteten alte Texte (`MEM /C`, `SETUP` nennt jetzt das Dateisystem,
Länge von `DIR`), drei liefen allein durch, unter Last nicht (CHKDSK, Task-Manager, HD Audio
wie oben).
Danach die gemeinsamen Kartenkerne für Netz, Klang und IDE übernommen: 166 von 166 gut, 86Box
wie zuvor. Der gepackte Kernel kam zuletzt: Start von Platte und CD über BIOS und UEFI, SETUP,
FORMAT mit SYS, CONFIG.SYS und CMD in QEMU, dazu ein beschädigtes `ATDOS.SYS`; 86Box 486DX/33.
Ganze Reihe `test.sh`: 138 von 138 gut.

NTFS (29.12.2026): `kernel7/ntfstest.py` legt mit ntfs-3g sechs Laufwerke an (Cluster zu 512 Byte bis
64 KB, Sektoren zu 4 KB, eine `$MFT` in 535 Stücken, gepackte und zerstückelte Dateien, Lücken,
Verknüpfungen, bis 11.000 Dateien) und vergleicht jede Datei, gelesen mit dem Code des Kernels auf
dem Baurechner; danach über 300 zufällig beschädigte ohne Zugriff daneben. `fsread.py ntfs` und
`ntfs512` machen dasselbe mit XCOPY im laufenden System. 86Box: 486DX/33 mit AHA-1542 und P3B-F mit
BT-958, alle Kopien bytegleich.
Ganze `test.sh` am Stand mit main bis dc277446: 181 von 181 (QEMU).
NTFS schreiben (29.12.2026): `kernel7/ntfsw.py` ändert Laufwerke zufällig und vergleicht danach jede
Datei; `tools/ntfsck.py` prüft den ganzen Aufbau, ntfs-3g liest gegen. Mit `-k` fällt mitten darin
der Strom aus, auch beim Nachholen. Rund 700 Läufe und 1300 Ausfälle über alle Clustergrößen, volle
und zerstückelte Laufwerke, dazu 500 beschädigte: alle gut. `fstest.py` macht dasselbe im laufenden
System (QEMU: 486 mit 4 MB, AHCI, VirtIO). Gegenprobe mit **Windows NT 3.51** in 86Box: Laufwerke, die
NT angelegt hat (Cluster zu 512 Byte, 2 und 4 KB, teils gepackt), liest AT-DOS bytegleich; von
4300 Dateien, die AT-DOS darauf geschrieben hat, las NT jede bytegleich, schrieb selbst weiter, und
`CHKDSK` war zufrieden. Dabei gefunden: Ein langer Name ohne 8.3-Namen muss als POSIX-Name
gekennzeichnet sein, sonst hält NT die Datei für beschädigt; Verzeichnisblöcke unter 4 KB; Schreiben
in gepackte Dateien. 86Box mit AT-DOS: 486DX/33 mit AHA-1542 und P3B-F mit BT-958, kopieren, umbenennen,
löschen, mittendrin ausschalten; danach alles gleich und fehlerfrei. Nicht geprüft: Windows ab 2000,
echte Hardware.
Ganze `test.sh` nach dem Übernehmen von main (d9020e54) und VMware SVGA II: 184 von 186; der Task-Manager
auf dem 486 lief allein durch, unter Last nicht, die andere Abweichung lag an `chktest.py`.
NTFS formatieren, prüfen, starten (29.12.2026): `kernel7/chkntfs.py` beschädigt auf dem Baurechner
Laufwerke zufällig, auch mit richtigen Prüfnummern, und lässt mit `-strom` während der Reparatur dreimal den Strom ausfallen.
Rund 6.000 Fälle; danach finden CHKDSK und `ntfsck.py` nichts mehr, oder CHKDSK gibt auf und sagt es.
`kernel7/fmtntfs.py` prüft FORMAT: Größen, Cluster, defekte Sektoren, Abbruch. `fsboot.py ntfs`
richtet mit SETUP, FORMAT /S und SYS ein und startet allein davon, mit Stromausfall und AUTOCHK (QEMU:
BIOS, UEFI, 486 mit 4 MB, AHCI; Start, CHKDSK und AUTOCHK auch mit 2 MB). 86Box: 486DX/33 mit AHA-1542 und P3B-F mit
BT-958, danach ntfs-3g. **Windows NT 3.51** nimmt Laufwerke von unserem FORMAT ohne Beanstandung,
schreibt darauf, und sein CHKDSK findet auf fünf Laufwerken, die unser CHKDSK repariert hat, keinen Fehler.
Nicht geprüft: Windows ab 2000, echte Hardware.
Ganze `test.sh` nach dem Übernehmen von main (bis b46870fd): 185 von 191. Fünfmal erwartete `fmtboot.py` noch,
dass FORMAT NTFS ablehnt; einmal blieb auf ext2 nach dem Stromausfall ein neues Verzeichnis mit leerem erstem Block übrig, das
CHKDSK jetzt repariert (`apps/task_uext.c`). Alle sechs laufen danach einzeln durch.
ext4 schreiben, prüfen, formatieren, starten (29.12.2026): `kernel7/ext4test.py` ändert auf dem
Baurechner Laufwerke, die `mke2fs` in vier Spielarten und unser FORMAT angelegt haben, zufällig,
zerstückelt Dateien, bis der Baum der Extents mehrere Stufen hat, und schaltet mitten im Schreiben und
in der Reparatur aus; das letzte Wort hat `e2fsck`. Über 300 Stromausfälle und 1.700 zufällige Schäden, zuletzt
ohne Fehler. Linux 6.8 hängt die Laufwerke ein, liest und schreibt weiter, `e2fsck` ist danach zufrieden. QEMU:
Schreiben und Ausschalten im laufenden System (486 mit 4 MB, AHCI, VirtIO), SETUP und Start (BIOS, UEFI, 1,5 TB).
86Box: 486DX/33 mit AHA-1542 und P3B-F mit BT-958, FORMAT /S und ohne `/Q`, SYS, `\DOS` kopieren (bytegleich),
CHKDSK, danach allein davon gestartet; ganz formatieren dauert für 98 MB 18 s bzw. 8 s. Nicht geprüft: echte Hardware.
Dabei gefunden: alte Daten in Lücken (oben) und, beim Übernehmen von main, verschlüsselte Netzlaufwerke, die
nicht mehr verbanden (in der 6.9 ebenso, dort behoben).
Ganze `test.sh` nach dem Übernehmen von main (bis c455bab8): 198 von 199. Beim Netztest mit absichtlich verlorenen
Paketen blieb einmal die Namensauflösung ohne Antwort; dreimal wiederholt, dreimal gut.

**Programme der Oberfläche (30.12.2026):** `diskmantest.py` legt je Dateisystem eine
Partition an und lässt sie vom Baurechner prüfen (MBR auf dem 486 mit 4 MB, GPT mit
UEFI). `osftest.py` spielt, malt, speichert, lädt, fügt ein und sieht die Dateien danach
an. Beide 0 Fehler, ebenso die übrigen Prüfungen der Oberfläche. 86Box (486DX/33 mit
4 MB, P3B-F): Paintbrush, Einfügen ins Schreibprogramm, Reversi, Festplatten-Manager.
Der 16-Bit-Bau läuft weiter durch.

**Abgleich mit der Durchsicht der 6.x** (30.12.2026, `main` bis `fd2c105c`): Die
gemeinsamen Quellen sind übernommen. Eigene Stellen der 7.x, die dort Fehler hatten, sind
gegengelesen (FAT, CHKDSK, ISO 9660, Audio-CD, MIDI). Gefunden und behoben: Auf einer
ganz vollen HPFS-Platte konnten beim Löschen und Umbenennen andere Namen desselben Verzeichnisses verloren
gehen, weil zum Teilen eines Knotens kein Platz mehr da war. Jetzt belegt der Kernel ihn vorher
(`hold` in `hpfs.c`) und meldet sonst „voll“, ohne etwas zu ändern. `kernel7/hpfsvoll.py`
füllt dazu Platten bis zum letzten Sektor, löscht und benennt um: 600 Läufe ohne Fehler, die
alte Fassung verlor in 2 von 12 Läufen Namen. Reine Programmlogik, geprüft auf dem
Baurechner und in QEMU.

**Programme der 6.x, Programm-Manager, Tab in CMD** (31.12.2026): `docs/FAPI16-7X.md`. Danach alle Prüfungen der
Oberfläche auf dem 486 mit 4 MB in QEMU: 0 Fehler.

**Zweiter Abgleich mit der Durchsicht der 6.x** (31.12.2026, `main` bis `05c98fd2`, Teile 13 bis 31 in
`docs/VERSIONEN.md`): Die gemeinsamen Quellen sind übernommen, die eigenen Fassungen der 7.x gegengelesen. Behoben:

- **Netz:** Eine Verbindung, die nur noch in einer Richtung offen war und schwieg, brach nach drei bis vier Minuten ab.
  Öffnet die Gegenstelle ihr Fenster wieder, geht es sofort weiter statt erst nach dem Zeitgeber.
- **Editor, Eingabefelder:** „Ausschneiden“ löscht nur, wenn der Text in der Zwischenablage angekommen ist. Ein volles
  Feld löscht beim Tippen die Auswahl nicht mehr. Scheitert beim Sichern das Umbenennen, bleibt die Zwischendatei
  stehen, und der Editor nennt sie.
- **Programm-Manager:** `|` in Befehlen, Leerzeichen in Pfaden von Programmen und Symbolen, neue Symbole außerhalb des
  Bildes, Absturz genau beim Tauschen der `ATPROG.INI`.
- **Datei-Manager:** Strg+/ und Strg+\ auf der deutschen Tastatur. Die Satzzeichen haben in allen Programmen jetzt
  dieselben Tastennummern wie in der 6.x. Die Rückfragen, „in sich selbst“ und lange Auswahlen waren richtig.
- **Dialoge:** Esc bei einer Frage nur mit „Ja“ und „Nein“ galt als Vorgabeknopf, also meist als „Ja“. Jetzt gilt es als
  keine Antwort.
- **Drucken, Schriften:** Eine volle Platte melden jetzt auch `GuiEndPage` und das Schließen. Zusammengesetzte
  TrueType-Zeichen beachten Maßstab und Drehung ihrer Teile.
- **Klang, Video:** MIDI-Dateien mit SMPTE-Zeit wurden bei einer Tempoangabe falsch schnell. AVI mit Füllstück vor dem
  ersten Bild fand den Index nicht.
- **DOS-Box:** Programme, die den Cursor über die Register der Karte abschalten.
- **Netzlaufwerke:** Über eine verschlüsselte Verbindung blieben Dateien beim Löschen fast immer stehen („nicht
  gefunden“). Der Fehler steckte in `apps/task_smbcli.c` und ist auf `main` (59bc9e5d) und `6.9` (b84add1a) ebenso behoben.
- **Maus:** Ohne PS/2-Maus nahm die Oberfläche auf dem P3B-F in 86Box keine Tasten mehr an, weil der leere Mausanschluss offen
  blieb. Jetzt wird er wieder gesperrt, wie in der 6.x (`kernel7/drivers/mouse.c`).

Geprüft: `kernel7/test.sh` in QEMU, 234 von 236 Prüfungen gut. Die beiden anderen (dieser Netzfehler und ein Zugriff neben
die Datei im Prüfskript `chkntfs.py`) nach der Korrektur wiederholt: gut. 86Box auf 486 und P3B-F: Start, DOS-Box samt
Cursor, Minesweeper, Reversi, Datei-Manager.

Seit dem 31.12.2026 laufen Text- und Fensterprogramme der 7.x unverändert auf der 6.10 (dort `docs/FAPI32S.md`). Was sie
von der nativen API und vom Anzeigedienst benutzen, ändert sich deshalb nicht mehr; die Regeln stehen oben in
`kernel7/include/nkapi.h` und `kernel7/include/display.h`.

**Dritter Abgleich** (31.12.2026, `main` bis `cd3b8e8c`, Stand der 6.10): Die gemeinsamen Quellen sind übernommen, der
Treiber für NVMe benutzt jetzt den gemeinsamen Kern. In der 7.x bleibt:

- Alle Programme liegen weiter in `\DOS`, `\DOS\COMMAND` gibt es nur in der 6.10. Gemeinsame Quellen nehmen `CMD_SUB` und
  `DOS_CMD` aus `include/fapi_abi.h`, nie den festen Pfad.
- Die Medienwiedergabe `MEDIA` (`apps/task_media.c`, in der 6.x gelöscht), seit 02.01.2027 nur noch als Prüfprogramm.
- Der eigene Treiber für xHCI; der Kern `drivers/chip/xhci.h` liegt bereit, umgestellt ist er nicht. Ebenso ohne Hülle:
  PVSCSI, Fusion-MPT, MegaRAID und die VMware-Werkzeuge (`vmmouse.h`, `vmrpc.h`).

Behoben dabei: `MEM /C` konnte mit „Division durch 0“ enden, wenn eine VM kurz stillstand und die Uhr deshalb bis 55 ms
nachging (`kernel7/proc.c`).

Geprüft: 6.x- und 7.x-Bau, `kernel7/test.sh` in QEMU einmal ganz (240 Prüfungen). Fünf fielen auf: Stapelsprache (Pfad im
Prüfskript), `MEM /C` (oben), Fensterprogramme aus CMD (ein Zweig für die 6.10 in `apps/task_cmd.c`, gilt jetzt nur dort);
nach der Korrektur gut. USB-Drucker (beim Anhalten ein Paket doppelt, rund einer von 20 Läufen) und HD Audio
(kurze Lücke) scheitern selten, mit dem Kernel davor ebenso; die Ursache ist offen. 86Box lief nicht: NVMe gibt es dort nicht, und am übrigen Kernel änderte sich nur die Zeile in `proc.c`.

Bewusst anders: Über MCI hält ein Programm je Art (WAV, MIDI) weiter nur eine Datei offen; verschiedene Programme
stören sich nicht. Der eigene Kernel-Code wird erst durchgesehen, wenn es mit der 7.x weitergeht (Entscheidung des Nutzers).

## Was gegenüber der 6.9 fehlt

Die 7.x ruht seit dem 31.12.2026, bis die 6.10 fertig ist (Entscheidung des Nutzers). Davor kommen nur noch die Korrekturen der
Fehlerdurchsicht von `main` herein. Hier steht gesammelt, was offen ist; ergänzt wird nur an dieser Stelle.

**Danach fest vorgesehen** (vom Nutzer entschieden oder gemeldet):

- **Programm-Manager aus dem C-Code der 6.9** (`apps/task_progman.c`), damit beide gleich viel können. Das wählbare Aussehen
  (NT 3.51 oder AT-DOS) bleibt. Bis dahin läuft der der 6.9 auch als fertiges Programm über FAPI16.
- **Kontextmenüs** auf der rechten Maustaste. Programme bekommen sie schon, es fehlen die Menüs in
  Programm-Manager und Eingabefeldern (Entwurf für die Eingabefelder liegt vor).
- **Core Fonts** (`COREFONT`): Die Quelle der 6.9 lässt sich für die 7.x übersetzen, eingebaut ist sie noch nicht.
- **CONVERT /LFN:VFAT und /LFN:EA.** Lange Namen in `EA DATA. SF` (`LONGNAMES=EA` der 6.x) liest die 7.x gar nicht.
  Die Datei bleibt beim Umwandeln stehen, verloren geht nichts.
- **APM:** Ausschalten, Schlaf, Akkustand (`POWER.EXE`).

**Fehlt außerdem:**

- **System:** Registry-Dienst mit REG und REGEDIT, Auslagern auf Platte, `SUBST`, `JOIN`, `SHARE`, AT, BACKUP und RESTORE, UNDELETE,
  LOOP und PACKDISK. exFAT ist nur lesbar.
- **Netz:** IPv6, zerlegte Pakete (Fragmente) und Firewall, SSH-Server, Domäne (KINIT, DOMJOIN, GPUPDATE), Netzlaufwerke
  freigeben, TCPDUMP, SNTP.
- **Klang:** AWE mit Klangbänken; CMI8738, ESS Solo-1, Aureal und Yamaha DS-1 (die Kartenkerne liegen in `drivers/chip/`, es fehlt
  die Hülle in `kernel7/drivers/`); MP3 und AAC in den eigenen Programmen (mit denen der 6.9 geht es).
- **Geräte:** PCMCIA, USB-Seriell-Wandler, die Karten ATI Mach64, Tseng W32 und 3dfx mit eigenem Treiber (neue Grafikkarten nur nach
  Rücksprache), Gastdienste für QEMU.
- **Werkzeuge:** Viele kleine Programme der 6.9 gibt es nicht für die 7.x (Packprogramme, GREP, SED, DIFF, MD5SUM, FM, MSD,
  HEXEDIT, FTP, SFTP …). Wer sie braucht, kopiert sie von einer 6.9.
- **DOS-Box:** `docs/BOX-7X.md` „Fehlt noch“. **Win16, Win32, OS/2 und POSIX** sind eigene Vorhaben (`docs/KERNEL-7X.md`).

## Nächste Schritte (Vorschlag)

1. Die Liste oben, zuerst der Programm-Manager.
2. Benutzer und Rechte.
3. Weitere Grafikkarten (erst nach Rücksprache).
