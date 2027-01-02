# Prüfskripte der Fehlerdurchsicht

Seit dem 29.12.2026 wird der Quelltext Teil für Teil auf gewöhnliche Fehler
durchgesehen (Funde: `docs/VERSIONEN.md`, „Teil 1“ und folgende). Hier liegen
die Skripte, mit denen die Funde nachgestellt und die Korrekturen geprüft
wurden: Sie bauen sich ihre Testplatten selbst, starten das Abbild aus
`build/` in QEMU oder 86Box, spielen Befehle ab und zeigen das Ergebnis,
wo es geht zusammen mit dem Urteil eines fremden Prüfprogramms (`fsck.fat`,
`e2fsck`, `fsck.exfat`, `tools/hpfsck.py`).

Es sind Werkzeuge für Entwickler, keine Prüfung mit „bestanden“: Man liest
die Ausgabe oder vergleicht sie mit der eines älteren Baus.

## Aufruf

    ./build.sh
    bash tests/durchsicht/fat/alle.sh neu
    BAUM=/pfad/zu/altem/stand bash tests/durchsicht/fat/alle.sh alt

Der Name (`neu`, `alt`) trennt die Läufe. Einstellbar über die Umgebung:

| Variable | Bedeutung | Vorgabe |
|---|---|---|
| `BAUM` | Quellbaum, dessen `build/` geprüft wird | dieser |
| `DURCHSICHT` | Arbeitsverzeichnis, je nach Läufen 2 bis 7 GB; leeren darf man es jederzeit | `/tmp/durchsicht` |
| `BOX86` | das Programm 86Box | `/tmp/claude-0/ref/86Box/build/src/86Box` |
| `ROMS` | das ROM-Verzeichnis dazu | `/tmp/claude-0/ref/roms` |

Jeder Lauf bekommt ein eigenes Verzeichnis `r_NAME.xxxx`, `r_NAME` zeigt auf
den letzten. Darin: `o/` (was AT-DOS nach `C:\O` bzw. `C:\OUT` geschrieben
hat, Zeichensatz CP437), `s.png` oder `bild.png` (letztes Bild). Verschiedene
Gruppen dürfen gleichzeitig laufen, Skripte aus `chk/` nur nacheinander (sie
teilen sich Zwischendateien).

## Was es gibt

| Skript | prüft | womit |
|---|---|---|
| `fat/alle.sh` | Schreibfehler auf Diskette, lange Namen, volle und beschädigte FAT, 4-GB-Grenze (`F32=0` für 5.x) | QEMU |
| `ifs/el.sh` | ext2/ext3 schreibend, Bezeichnung, CD | QEMU |
| `ifs/hl.sh` | HPFS: volle Platte, volle Verzeichnisse | QEMU |
| `ifs/gross.sh NAME`, `ifs/gross2.sh NAME` | HPFS bis 64 GB: FORMAT, Baum hin und zurück, CHKDSK (`TREIBER=ahci`, `MB=`); Start hinter 32 GB, CONVERT, UGROW; die Platten belegen nur wenig | QEMU |
| `ifs/hpfs.sh` | CONVERT FAT16 -> HPFS -> FAT16, FORMAT, CHKDSK /F | QEMU |
| `ifs/xl.sh` | exFAT mit 5-GB-Datei, Bau mit `EXFAT_RW=1` | QEMU |
| `chk/fl.sh`, `el.sh`, `hl.sh`, `gl.sh`, `rl.sh`, `wl.sh`, `fr.sh` | CHKDSK, CONVERT, DEFRAG, FORMAT, UNDELETE auf beschädigten Platten und bei Lesefehlern | QEMU |
| `kern/alle.sh` | Strg+C, Sitzungen, SUBST, ersetzte Programme, DOS-Box, Pipes, Oberfläche (`FAELLE="c1 c3"` für einzelne) | QEMU, Bilder ansehen |
| `kern/frist.py NAME ABBILD "CACHE=1024,5"` | wann verzögerte Daten auf die Platte gehen, Ort der Auslagerungsdatei | QEMU, eine Zeile je Lauf |
| `kern/kopie.sh` | zwei `XCOPY` nebeneinander mit 3, 4 und 16 MB (`SPEICHER="4"`), danach Strom weg | QEMU, Vergleich und `fsck.fat` |
| `kern/speicher.sh` | voller Speicher und Verkleinern, Größe und Platz der Auslagerungsdatei, EMS mit überlappten Bereichen (4 MB) | QEMU |
| `kern/absturz.sh` | Ausnahme, während ein zweiter Thread auf die Platte schreibt, und ein flaches Fenster mit 300 MB (1 GB) | QEMU, `absturz.c` auch in 86Box |
| `kern/abbau.sh` | Programme beenden, während das Schließen ihrer Dateien auf die Diskette wartet | QEMU, `abbau.c` auch in 86Box (Diskette als `fdd_01_fn`) |
| `kern/zahlen.sh` | `DIR /O:D` nach 16 Uhr, lange MIDI-Spur, Warteschlange, unmögliches Datum | QEMU |
| `kern/os2.sh NAME [dur wett maus alt]` | OS/2-1.x-Schicht: `OS2DUR` mit fast voller Diskette, CD und Maus, 3000 Threads nacheinander, die übrigen OS/2-Prüfprogramme | QEMU |
| `kern/lader.sh` | DLL mit zehn Importen, Tabulatoren in der CONFIG.SYS, `TITLE` im Vollbild, Markieren mit der Maus | QEMU, Bilder ansehen |
| `kern/vmmaus.sh NAME` | freie Maus der VM in Textsitzung, DOS-Box und Oberfläche; `OHNE=1` PC ohne die Schnittstelle | QEMU, `mice.txt` und Bilder ansehen |
| `kern/netz.sh` | 40 Programmstarts vom Netzlaufwerk, offene Dateien am Server (braucht root und `samba`) | QEMU |
| `gui/w16.sh NAME R_KRNL …` | einzelne Reihen der Win16-Testreihe nebeneinander (`MB=4`, `BPP=8`, `WININI=` eigene WIN.INI), Vergleich mit Windows 3.11 | QEMU |
| `gui/w311ein.sh WINDOWS-ORDNER DOS1.img ZIEL` | richtet das eigene Windows 3.11 ohne Eingabe in QEMU ein (rund eine Minute): `win.img`, `boot.img` | QEMU |
| `W311=win.img DOS=boot.img gui/w311.sh NAME R_GD2 …` | dieselben Reihen unter echtem Windows 3.11, liefert neue Sollwerte | QEMU |
| `gui/prog.sh NAME druck.c` (oder `zweidlg.c`) | Druckausgaben aller sieben Drucker samt zwei Aufträgen zugleich; zwei Programme mit offenen Standarddialogen | QEMU |
| `NETZ=1 gui/prog.sh NAME wsock.c` | Windows Sockets: Verbinden, Annehmen, Warten mit Fenster, UDP; hinter jedem Wert steht der erwartete | QEMU |
| `gui/datei.sh NAME` | Datei-Manager mit Tasten: Verschieben mit „Nein“, Verzeichnis in sich selbst, 300 Dateien auf einmal | QEMU |
| `gui/hilfe.sh NAME` | Hilfe (eigene Hilfedatei mit mehreren Makros, Drucken, Suchen), Programm-Manager, Schreibprogramm, Task-Manager; Bilder ansehen | QEMU |
| `gui/zubehoer.sh NAME` | Rechner, Solitär, Notizen, Kartei, Paintbrush, Klangrecorder, Textfenster mit PIF-Datei, Ländereinstellungen; `NUR=ad` nur diese Läufe; Bilder ansehen | QEMU |
| `gui/farbe.sh NAME` | zwölf Wechsel der Farbtiefe zur Laufzeit: 16-Farben-DIBs und Vollpinsel behalten ihre Farben (`KARTE="-vga vmware"` mit VMSVGA.SYS) | QEMU |
| `gui/w32.sh NAME [GRUPPE …]` | Win32s: `w32dur.c` in neun Gruppen (Dateien, DLLs, Sprache, Laufzeit, Steuerelemente, Anzeige, Ströme, Textfeld, Umbruch); hinter jedem Wert steht der erwartete | QEMU |
| `gui/w32.sh NAME reihen [K U …]` | die Win32-Reihen `W32?TEST.EXE` aus `\DEMO` gegen `tests/win32/soll*.txt` | QEMU |
| `cmd/stapel.sh NAME` | Stapelsprache der CMD (Blöcke, `CALL :Marke`, `%~`, `2>`) gegen `cmd/soll/`, Eingabezeile und Verlauf als Bilder; `SOLL=neu` schreibt die Sollwerte neu | QEMU |
| `cmd/grafik.sh` | grafische Programme aus CMD ohne und mit laufender Oberfläche und über SSH: Bilder ansehen | QEMU |
| `cmd/voll.sh NAME` | FM (Verschieben mit „Nein“, Ordner in sich selbst, leere Diskette), EDIT, LESS, MSD per Tasten, Dateibefehle der CMD mit `bat/DT.CMD` (Soll steht in den Zeilen `==`) | QEMU, Bilder ansehen |
| `platte/fdisk.sh NAME [GB]` | FDISK, FORMAT, SYS, CFDISK auf einer leeren zweiten Platte (100 GB, belegt nur wenig); `DREH=…/gross.txt` für 2 TB | QEMU, Bilder ansehen |
| `platte/backup.sh`, `platte/hpfs.sh` | BACKUP: Schalter, Kurznamen, CD, Lesefehler (blkdebug), HPFS samt RESTORE, leeres Diskettenlaufwerk; vom Netzlaufwerk `EIGEN=…/platte/netz.cmd SERVER=ORDNER kern/netz.sh` | QEMU |
| `packen/packen.sh NAME`, `packen/packdisk.sh NAME` | Packprogramme: Lesefehler (blkdebug), volle Platte, fremde xz-/7z-/tar-Dateien (braucht `7z`, `xz`, `zip`); PACKDISK /CHECK /F mit unlesbarer FAT | QEMU |
| `packen/unterdos.sh NAME` | dieselben Programme und MOVE unter reinem DOS (FreeDOS aus `build/freedos.img`) | QEMU |
| `netz/kabel.sh NAME`, `netz/tcp.sh NAME` | TCPIP.SYS an eigener Gegenstelle: zwei Präfixe, schweigendes DNS, umgezogene Adresse; geschlossenes Fenster (STILL= Sekunden), halb geschlossene Verbindung. `KARTE=ne2000` für 5.x | QEMU |
| `netz/web.sh NAME` | WGET, CURL, FTP, NC gegen `dienste.py`: Weiterleitungen, 103, Abbruch, fehlende Datei, lange Liste | QEMU |
| `werkzeug/behalten.py cd\|sys` | bleiben eigene FIREWALL.INI, HOSTS, DOSBOX.INI u. a. beim Aktualisieren von der Setup-CD bzw. bei `SYS /A`? | QEMU |
| `werkzeug/klein.sh NAME` | kleine Werkzeuge: UNDELETE, AT, XARGS, ICONV, MOVE, REPLACE u. a. mit Leerzeichen im Namen; mit Tasten CHOICE, TIMEOUT, HEXEDIT (Bilder ansehen); `NUR=a` oder `b` | QEMU |
| `netz/sftp.sh NAME` | SFTP gegen einen eigenen OpenSSH-Server (root, `openssh-server`): 300 Dateien, tiefe Pfade | QEMU |
| `netz/feuer.sh NAME` | FIREWALL SAVE mit einer Regeldatei über 4 KB | QEMU |
| `reg/reg.sh NAME` | REG und REGSRV: alle Wertarten, lange Werte, falsche Eingaben, Export nach drei Neuladen gleich | QEMU |
| `smb/smb.sh NAME NR` | Netzlaufwerk an Samba: 3000 Dateien, Kurznamen, Zeiten, volle Platte; `SCHNITT=BYTES` trennt einmal mitten im Schreiben, `ENC=1` verschlüsselt (`CIPHER=`), `SPEICHER=2` mit Auslagern, `NR` 1 bis 9 für Läufe nebeneinander, `KARTE=ne2000` für 5.x (root, `samba`) | QEMU |
| `smb/ad.sh NAME` | eigene Samba-Domäne: DOMJOIN, LOGON, NET USER, GPUPDATE mit Umlauten, Wiederverbinden mit Kerberos; nicht neben `smb.sh` (root, `samba`, `winbind`; belegt die Ports 53, 88, 389, 445) | QEMU |
| `scsi/vio.sh` | VirtIO-Platten und die SCSI- und NVMe-Controller der VMs, während der Wirt stillsteht | QEMU |
| `scsi/vm.sh NAME TREIBER "GERÄTE" [SCHALTER]` | zwei Platten und CD an einem Controller der VM (PVSCSI, MPTSCSI, MEGASAS, AM53C974, NVME): lesen, schreiben, CHKDSK, Vergleich (`genisoimage`) | QEMU |
| `scsi/gross.sh NAME TREIBER [MB]` | große Aufträge (32 KB, auch `IDE`, `AHCI`, `NCR8XX`, `SYS=` anderer Treiber, mit `OPT=/NODMA` PIO): zwei Kopien gleichzeitig zwischen FAT16 und HPFS, dazu Lese- und Schreibfehler der Platte; zählt die Aufträge (`bc`) | QEMU |
| `box/lauf.sh` | beliebige Befehle auf `p3.cfg` (P3B-F) oder `n386.cfg` (386DX/40, 4 MB) | 86Box |
| `box/platte.sh NAME ANZEIGE p3` (oder `n4`, `n16`) `[1997_5400rpm]` | Plattentempo an IDE, mit `KARTE=` an einem SCSI-Adapter (`ON=`, `PUT=`): lesen, auf derselben Platte kopieren, `FC /B`; Zeit, CPU, Interrupts | 86Box |
| `usb/stick.sh NAME UHCI` (oder `OHCI`, `EHCI`, `XHCI`) `[MB]` | USB-Stick: lesen, schreiben, Zeiten, Zahl der Aufträge, Vergleich; `FEHLER=4` mit Lese- und Schreibfehlern, `WEG=2` Abziehen beim Schreiben | QEMU |
| `usb/stumm.sh MACKE XHCI` (oder `EHCI`, `UHCI`) | nachgebildete USB-SSD mit Macken (`fakestick.py`: `gut`, `stumm`, `taub`, `ms192`, `ms`, `msstall`, `s4k`, `uas`, `uas2`, `weg=N`): Zeit bis AUTOEXEC.CMD, Befehle am Gerät, Startmeldungen; `SYS=` andere USBSTOR.SYS | QEMU |
| `box/stick.sh NAME ANZEIGE [ohci]` | USB-Stick am P3B-F: lesen, schreiben, CHKDSK, Zeiten, Vergleich | 86Box |
| `platte/format.sh NAME AHCI` (oder `IDE`, `MPTSCSI`) `[MB]` | `FORMAT` ohne `/Q` auf FAT16, FAT32, HPFS und `CHKDSK /R` mit unlesbaren Sektoren: genau deren Cluster gesperrt? Zeiten, Zahl der Aufträge; `GUT=1` ohne Fehler, dazu ext2 | QEMU |
| `box/scsi.sh` | AHA-2940U und T130B gleichzeitig, Audio-CDs | 86Box |
| `box/audiocd.sh` | Audio-CD von 12 Minuten: Verzeichnis, `DF`, Inhalt der hinteren Spuren | 86Box |
| `box/emsrom.sh NAME` | EMS der DOS-Box, wenn keine 64 KB am Stück frei sind: Karten-ROMs wie in VMware, `EMS_FRAME_LOCATION=`; mit `BAUM=` eines Standes vor dem 01.01.2027 „kein EMS“ | QEMU |
| `box/gwin.sh NAME` | Grafik der DOS-Box im Fenster (13h, CGA) bei 16, 256 und 65.536 Farben, Vollbild hin und zurück, Maus, EGA; Farbtabellen gegen das Video-BIOS | QEMU, Bilder ansehen |
| `box/boxbios.sh` | BIOS-Dienste der DOS-Box (Cursor, INT 10h/13h/16h) | 86Box |
| `box/dos.sh` | DOS-Aufrufe, DPMI und VGA-Register nach einem Sitzungswechsel in der DOS-Box | QEMU, mit Anzeige und Maschine 86Box |
| `box/gton.asm`, `ton/luecke.py` | Ton neben laufender Grafik: Balken in 13h und ein Sinus über die Sound Blaster, 10 s, im Vollbild oder mit `GUI C:\DOS\CONHOST.EXE C:\GTON.COM` im Fenster; Bilder und Interrupts in `C:\GTON.TXT`, `luecke.py` nennt Sprünge in der Aufnahme (braucht `pulseaudio` wie `ton/start.sh`) | 86Box |
| `ton/mksf2.py`, `ton/mpu.asm` | Klangbank `BANK.SF2` und `BANK.MID` erzeugen, MIDI aus der DOS-Box; mit `MEHR=` und `ZEILE=` an `ton/start.sh` | 86Box |
| `box/voll.sh NAME` | mehrere DOS-Boxen füllen gleichzeitig ihren ganzen Speicher, 2 und 4 MB, mit und ohne Auslagerungsdatei; `HAELT=50`: vier Boxen mit 2 MB dürfen langsam sein, aber nie stehen (gegenseitiges Warten beim Auslagern, 6.9) | QEMU |
| `box/es08.sh` | Start von FAT16, FAT32 und HPFS mit einem BIOS, das bei INT 13h/08h ES:DI verändert | QEMU, Bilder ansehen |
| `box/lauf.sh` mit `CFG2=pnp2.cfg` | zwei ISA-PnP-Soundkarten auf `n386.cfg`: DMA und IRQ in den Startmeldungen (ROMs `sound/creative`) | 86Box |
| `ton/start.sh` | Soundkarten: fünf Formate spielen und aufnehmen, Töne ausgewertet (braucht `pulseaudio`, numpy) | QEMU, 86Box |
| `box/gfx.sh` | Grafiktreiber über R_CTL, R_GDI, R_USER | 86Box |

Bausteine: `ft.sh` (ein Lauf in QEMU mit einer Befehlsdatei), `k.py` (Tasten
nach Drehbuch), `part.py` (Partition herauslösen), `schalter.py` (Treiber in
der CONFIG.SYS ein- und ausschalten), `sdkprog.sh` (Prüfprogramm mit dem SDK
übersetzen).

Beispiele für 86Box:

    bash tests/durchsicht/box/lauf.sh p3 71 p3.cfg tests/durchsicht/box/start.txt
    bash tests/durchsicht/box/gfx.sh mga 72 millennium MGA.SYS 8 800 600
    bash tests/durchsicht/box/scsi.sh s 73

Die Zahl ist die Nummer der unsichtbaren Anzeige (Xvfb), je Lauf eine eigene.

## Was gebraucht wird

Alles läuft unter Linux (geprüft mit Ubuntu 24.04).

    sudo apt-get install -y qemu-system-x86 qemu-utils mtools dosfstools \
        e2fsprogs exfatprogs genisoimage socat python3 python3-pil

Dazu ein fertiger Bau (`docs/FUNKTIONEN.md` „Bauen“); `ifs/el.sh` und
`ifs/hl.sh` übersetzen ein kleines Programm und brauchen Open Watcom im
`PATH`.

Für `box/` zusätzlich `xvfb xdotool imagemagick` und **86Box**, ohne Qt aus
dem Quelltext gebaut (Pakete und Schalter: `docs/TESTMASCHINEN.md` „86Box in
der Umgebung“):

    git clone https://github.com/86Box/86Box

### Woher die ROMs kommen

86Box startet nur mit den BIOS-Abbildern der nachgebildeten Karten. Das
Projekt 86Box sammelt sie in einem eigenen Paket, **https://github.com/86Box/roms**.
Sie gehören ihren Herstellern und kommen **nie in dieses Repository**. Statt
alles zu laden, reicht ein Teil:

    git clone --filter=blob:none --sparse https://github.com/86Box/roms
    cd roms
    git sparse-checkout set machines/p3bf machines/asus386 scsi floppy \
        hdd video/s3 video/s3virge video/cirruslogic video/matrox

| Verzeichnis | wofür |
|---|---|
| `machines/p3bf` | ASUS P3B-F: `p3.cfg`, `p3ide.cfg` |
| `machines/asus386` | ASUS ISA-386C: `n386.cfg` |
| `scsi` | AHA-154xC (Startplatte), AHA-2940U, T130B |
| `video/s3`, `video/s3virge` | Trio3D/2X des P3B-F, ViRGE |
| `video/cirruslogic` | GD5434 des 386 |
| `video/matrox`, `video/mach64`, `video/et4000w32` | die anderen Karten für `gfx.sh` |
| `machines/54tdp` | EISA-Rechner (AHA-1740) |

Fehlt ein ROM, meldet 86Box es in einem Fenster und bleibt stehen; das sieht
aus wie ein Hänger, `bild.png` zeigt es. Beim ersten Start ist das CMOS leer:
`lauf.sh` drückt beim P3B-F F1 und speichert beim 386 das Setup. Wer das
Verzeichnis `nvr` eines Laufs aufhebt und mit `NVR=` angibt, spart das.

## Segmentgrenzen: Nephrite statt QEMU

QEMU prüft keine Segmentgrenzen, der QEMU-Ableger Nephrite
(github.com/Nephrite-Project/nephrite, GPL) schon. Bauen: `configure
--target-list=i386-softmmu --disable-docs --enable-slirp`, dann `ninja
nephrite-system-i386` (rund zwei Minuten). Die Skripte nehmen ihn, wenn vorn im
`PATH` ein ausführbares `qemu-system-i386` liegt mit

    #!/bin/bash
    exec /pfad/nephrite-system-i386 -global VGA.dispi-io=off -vga std "$@"

Ohne `dispi-io=off` liest sein Video-BIOS Ports der Karte oberhalb von C000h, die
eine DOS-Box nicht bekommt: CGA-Grafik im Vollbild bricht dann mit #GP ab. Das
ist eine Eigenheit von Nephrite, QEMU nimmt 1CEh/1CFh.

## Die Win16-Schicht gegen echtes Windows 3.1

Was richtig ist, sagt hier nicht AT-DOS, sondern Windows. Die Testreihe
(`gui/demo/r_*.c`, `docs/WIN16-TEST.md`) läuft unverändert auf beiden, die
Werte von Windows liegen in `tests/win16/soll/`.

    qemu-system-i386 -m 16 -hda atdos-hd.img -fda build/w16ref.img -boot c
    C:\> GUI A:\RUNALL.EXE /X
    python3 tools/w16cmp.py tests/win16/soll VERZEICHNIS-MIT-LOGS

Für neue Sollwerte braucht es ein Windows 3.1. Es ist weiterhin geschützt,
liegt nicht bei und kommt nie ins Repository, jeder nimmt sein eigenes:

- MS-DOS 6.22 (Disketten) und Windows 3.1 oder Windows für Workgroups 3.11,
  deutsch; die vorhandenen Werte stammen aus WfW 3.11.
- OLE-Reihen (R_OL2, R_STG) brauchen Windows 3.11 mit OLE 2: aus einem eigenen
  Office 4.x die DLLs `OLE2 COMPOBJ OLE2CONV OLE2DISP OLE2NLS OLE2PROX STORAGE
  TYPELIB` und `STDOLE.TLB` nach `WINDOWS\SYSTEM` kopieren, einmal
  `REGEDIT /S OLE2.REG` aufrufen und `SHARE.EXE` (mit EXPAND aus `SHARE.EX_` von
  den DOS-Disketten) nach `C:\` legen; `w311.sh` startet SHARE dann selbst.
  `ARG=" /3"` lässt von R_OL2 nur einen Teil laufen.
- Die Reihe R_MM braucht Klang: eine Kopie der Platte mit den Treibern aus Windows
  3.11 in `WINDOWS\SYSTEM` (`SNDBLST2.DRV SNDBLST.DRV MSADLIB.DRV VSBD.386
  VADLIBD.386`) und in der `SYSTEM.INI` `[drivers]` `wave=sndblst2.drv`,
  `midi=msadlib.drv`, `[386Enh]` `device=vsbd.386` und `device=vadlibd.386`,
  `[sndblst.drv]` und `[sndblst2.drv]` je `port=220`, `int=7`, dazu
  `[mciseq.drv]` `disablewarning=true` in `SYSTEM.INI` und `WIN.INI`; QEMU mit
  `QX="-audiodev none,id=a -device sb16,audiodev=a,irq=7 -device adlib,audiodev=a"`.
  Unter AT-DOS schaltet `w16.sh` den Klang selbst ein. Aufnehmen kann nur 86Box
  (`[Sound]` `sndcard = sb16`, `sound_input_enabled = 1` als `CFG2=`).
- Am einfachsten mit `gui/w311ein.sh` und `gui/w311.sh` (Tabelle oben): nur der
  Ordner mit den Windows-Dateien und das Abbild von DOS-Diskette 1 sind nötig.
- Von Hand: Platte 127 MB (260/16/63), FAT16; von Diskette 1 starten, `FDISK /MBR`,
  `SYS C:`, Dateien kopieren, Setup „Express“. Einzelheiten samt Drucker
  für R_PRN und 256 Farben für R_PAL8:
  `.claude/skills/atdos-qemu-testaufbau/SKILL.md`, `docs/WIN16-TEST.md`.
- Lauf: `WIN A:\RUNALL.EXE /X`, in QEMU mit `-m 16`; die LOG-Dateien nach
  `tests/win16/soll/`.
- Für Zeiten und Grafikkarten gehört Windows auf dieselbe Maschine in 86Box
  wie AT-DOS (`p3ide.cfg`, `n386.cfg`, ROMs wie oben); den Grafiktreiber der
  Karte für Windows 3.1 bringt wieder jeder selbst mit.
