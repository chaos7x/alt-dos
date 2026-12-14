---
name: "atdos-qemu-testaufbau"
description: "Use when testing AT-DOS file systems or Win16 behavior in QEMU: building test disk images (ext, HPFS, exFAT) and the WfW 3.11 reference VM."
---

# QEMU-Testaufbau für AT-DOS

QEMU dient für Programmlogik (Win16-Tests, Dateisysteme). Zeitkritisches und Hardwarenahes zusätzlich in 86Box prüfen (Skill atdos-86box-pruefung).

## Win16-Referenz-VM (Sollwerte)
- Quelle: eigene Kopie des Nutzers von WfW 3.11 deutsch (CD-ISO) und MS-DOS 6.22 (Disketten 1–4, Dateien KWAJ-gepackt, mit libmspack entpacken); nur unter /tmp/claude-0 verwenden.
- Abbild 127 MB, Geometrie 260/16/63, FAT16 ab Sektor 63.
- DOS-6.22-Disk 1 booten, `fdisk /mbr`, `sys c:`, DOS- und WfW-Dateien per mtools kopieren (KEYB GR, COUNTRY=049,850), WfW-Setup Express.
- Für R_PRN danach den Drucker „HP LaserJet Series II“ einrichten (auch in der Windows-3.11-VM der Gegenprobe): HPPCL.DRV und UNIDRV.DLL (von der CD, KWAJ-gepackt) nach `WINDOWS\SYSTEM`, in der WIN.INI `spooler=no`, `device=HP LaserJet Series II,HPPCL,LPT1:` und Abschnitte `[devices]`/`[PrinterPorts]` mit demselben Eintrag (`...,LPT1:,15,45`).
- Für R_PAL8 (256 Farben) eine Kopie der WfW-VM: SVGA256.DRV, VDDSVGA.386 und VGADIB.3GR von der CD (KWAJ) nach `WINDOWS\SYSTEM`, in der SYSTEM.INI `display.drv=svga256.drv`, `386grabber=vgadib.3gr`, `display=vddsvga.386`, `SysVMIn2ndBank=FALSE` und `[svga256.drv]` `resolution=1`. Startet nur mit QEMU `-vga cirrus` (Standard-VGA: Fehler „Videoadapter“); das Bild ist verzerrt, die Werte stimmen. AT-DOS in 256 Farben: `C:\DOS\GUI\SYSTEM.INI` mit `[display]` `BitsPerPixel=8` in einer Kopie des Plattenabbilds, QEMU `-m 16`.
- Testlauf: `WIN A:\RUNALL.EXE /X`, QEMU mit `-m 16`.
- Gegenprobe mit Windows 3.11 im erweiterten Modus und mit `WIN /S`.
- R_KRNL setzt SEM_NOOPENFILEERRORBOX, sonst hängt Windows am Dateifehler-Dialog.
- Sollwerte nach tests/win16/soll/, Gegenproben nach tests/win16/gegenprobe/. Microsoft-Abbilder nie ins Repo.

## Dateisystem-Abbilder
- ext: MBR mit Partition Typ 83 ab Sektor 2048, mke2fs/debugfs; htree mit `e2fsck -fyD`. Nach jedem Lauf `e2fsck -fn` auf der herausgelösten Partition.
- HPFS: mit tools/hpfsck.py prüfen. Platten mit FDISK anlegen oder `-device ide-hd,cyls=,heads=,secs=` angeben, sonst rät QEMU eine falsche Geometrie und der Bootblock meldet „HPFS beschädigt“.
- exFAT: Schreiben nur mit `EXFAT_RW=1 ./build.sh`, prüfen mit fsck.exfat.
- Tabellen für große Platten mit 255/63 anlegen.

## Bedienung
- Befehle als .CMD-Datei mit Ausgabe nach C:\T.LOG, danach `MTOOLS_SKIP_CHECK=1 mtype` zum Auslesen.
- QEMU-sendkey mit deutscher Tastatur: `/` = shift-7, `-` = slash, `\` = ralt-minus.
- Rückfragen vermeiden: `DEL /Q`, `SHUTDOWN /NOW`, `FORMAT /BACKUP`.
- Testabbilder liegen in /tmp und gehen verloren; Aufbau bei Bedarf neu.
