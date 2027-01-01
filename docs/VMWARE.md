# AT-DOS in VMware Fusion (Intel-Mac), Workstation und ESXi

Stand 01.01.2027, AT-DOS 6.9 und 6.10. In VMware Fusion auf einem Intel-Mac
bestätigt (31.12.2026): Installation und Start, Oberfläche, PVSCSI, LSI Logic,
AHCI und NVMe (auch als Startlaufwerk), Netz mit IPv4 und IPv6, Ton über ES1371,
freie Maus, dazu die Werkzeuge (`VMTOOLS`) bis auf die Uhr. **In VMware selbst
ungeprüft** sind die Uhr, USB 3 und HD Audio; sie liefen nur in QEMU. Auf Macs mit Apple-Prozessor geht es
nicht, dort startet VMware keine Intel-VMs.

## Einstellungen

| Was | Wert | Warum |
|---|---|---|
| Betriebssystem | „Andere“, „MS-DOS“ | dann kommen passende Vorgaben |
| Firmware | BIOS („Legacy BIOS“), **nicht UEFI** | die 6.x startet nur über das BIOS |
| Arbeitsspeicher | 64 MB | ab 4 MB läuft alles, mehr schadet nicht |
| Prozessor | 1 Kern | die 6.x benutzt nur einen |
| Festplatte | 2 GB, Bus **IDE** oder **SATA** | SCSI ab 6.10 mit jedem Controller („BusLogic“, „LSI Logic“, „LSI Logic SAS“, „Paravirtual“), die 6.9 kennt „BusLogic“ und beide LSI Logic; NVMe ab 6.10 |
| CD/DVD | IDE oder SATA (ab 6.9 auch SCSI), `atdos-cd.iso`, beim Start verbunden | SETUP startet von der CD |
| Netz | NAT | Karte `e1000`, `e1000e` oder `vlance`, ab 6.10 auch `vmxnet3` (`VMXNET3.SYS`) |
| Bild | Vorgabe | „3D“ braucht es nicht |
| Ton | `es1371` oder HD Audio (Vorgabe), beide ab 6.9 | die 6.8 kennt nur `sb16` |
| USB | Vorgabe | USB 3 (xHCI) ab 6.10 mit `XHCI.SYS`, bis 6.9 USB 2 wählen |

Was die Oberfläche von Fusion nicht anbietet, steht in der `.vmx`-Datei (VM
ausgeschaltet, Fusion beendet):

    firmware = "bios"
    ethernet0.virtualDev = "e1000"
    sound.virtualDev = "es1371"
    bios.bootOrder = "cdrom,hdd"

Für die Netzkarte `vmxnet3` (6.10) dort `ethernet0.virtualDev = "vmxnet3"` eintragen und
in AT-DOS einmal `SETUP /HW` laufen lassen, oder in der CONFIG.SYS `DEVICE=E1000.SYS`
durch `DEVICE=VMXNET3.SYS` ersetzen. Die MAC-Adresse der VM bleibt dabei gleich.

## Einrichten

1. Von der CD starten, Sprache wählen, zweimal EINGABE. Auf einer leeren Platte
   ruft SETUP zuerst FDISK auf; die Vorschläge überall mit EINGABE annehmen, am
   Ende startet die VM neu.
2. Kommt danach „Kein Betriebssystem“, startet die VM von der leeren Platte:
   in Fusion unter „Startvolume“ die CD wählen oder `bios.bootOrder` wie oben.
3. SETUP noch einmal durchgehen, FAT32 lassen, FORMAT mit J bestätigen. Die Liste
   der erkannten Treiber sollte `VMSVGA.SYS`, `MOUSE.SYS`, die Netzkarte und
   `AHCI.SYS` oder `IDE.SYS` nennen, bei SCSI `PVSCSI.SYS`, `MPTSCSI.SYS` oder
   `BUSLOGIC.SYS`, bei NVMe `NVME.SYS`, ab 6.10 außerdem `VMTOOLS.SYS`.
4. Nach dem Neustart keine Taste drücken, dann startet die Platte.
5. `GUI` eingeben. Die Oberfläche beginnt mit 640×480 und 16 Farben. In der
   Systemsteuerung unter „Anzeige“ True Color und die Auflösung wählen, erst dann
   arbeitet der Treiber der Karte. Mit den Werkzeugen (6.10) geschieht das von
   selbst, sobald VMware die Größe des Fensters meldet.

Eine ältere Installation bekommt die Werkzeuge, wenn man die Setup-CD darüber
laufen lässt (Aktualisieren): SETUP trägt dann beide Zeilen ein.

## Was VMSVGA.SYS bringt

Mauszeiger des Gastgebers, Rollen und Verschieben durch die Karte, Auflösungen bis
1920×1080, auch wenn das BIOS der VM sie nicht kennt. Ohne ihn läuft die
Oberfläche über VESA. Einzelheiten in `docs/TREIBER.md`.

## EMS in der DOS-Box

Neuere Hardwareversionen von VMware belegen den oberen Speicher so, dass keine
64 KB am Stück für den EMS-Seitenrahmen frei sind (beobachtet am 01.01.2027: ROMs
bis CCFF und ab DC00, frei 48 KB; die Speicheranzeige in MSD meldete „EMS nicht
vorhanden“). Seit dem 01.01.2027 legt die 6.10 den Rahmen dann über die ROMs der
Steckkarten, die in der Box niemand braucht. Einzustellen ist nichts; `DMESG`
zeigt die Lage, sobald eine DOS-Box gelaufen ist. In VMware selbst noch
ungeprüft, nachgestellt in QEMU.

- Von Hand: `EMS_FRAME_LOCATION=D000` in der `CONFIG.SYS` (C800 bis E000), ohne
  EMS `NONE`.
- Für die 6.9 und älter: Mit Hardwareversion 7 (`virtualHW.version = "7"`) reicht
  der Platz (bestätigt am 01.01.2027). NVMe gibt es dort nicht, das braucht
  Version 13. Das Boot-ROM der Netzkarte abzuschalten (`ethernet0.opromsize`),
  half nicht.

## Maus

Ab 6.10 wandert der Zeiger frei zwischen Mac und AT-DOS, `MOUSE.SYS` erkennt
VMware selbst; beim Start steht dann „Zeiger wandert frei zwischen Wirt und
AT-DOS“ (nachzulesen mit `DMESG`). Nur ein DOS-Programm in Grafik im Vollbild
(Spiele, Windows 3.1) fängt ihn, sobald man hineinklickt, Strg+Befehl gibt ihn
frei. In Fusion bestätigt (31.12.2026). Macht die Maus Ärger, in der
`CONFIG.SYS` `DEVICE=MOUSE.SYS /NOVM` schreiben, dann ist alles wie bis 6.9:
Die Maus wird in der VM gefangen.

Fusion speist die PS/2- und die USB-Maus der VM zugleich, und jede meldet nur
ihre eigenen Tasten. Bis zur ersten Fassung der 6.10 ließ sich dadurch nichts
ziehen und kein Text markieren, sobald `USBHID.SYS` geladen war; seitdem zählt
eine Taste als gedrückt, solange eine der Mäuse sie hält. Verschieben von
Fenstern in Fusion bestätigt (31.12.2026).

## Werkzeuge (6.10): Uhr, Ausschalten, Zwischenablage, Auflösung, IP-Adresse

Die VMware Tools von VMware gibt es für AT-DOS nicht, das Wichtigste daraus hat
AT-DOS selbst. „VMware Tools installieren“ im Menü von Fusion also nicht
benutzen. Nötig sind zwei Zeilen in der `CONFIG.SYS`, SETUP trägt sie ein, wenn
es VMware erkennt:

    DEVICE=VMTOOLS.SYS
    RUN=VMTOOLS.EXE

| Was | Wie | Abschalten |
|---|---|---|
| Uhr | beim Start, nach dem Aufwachen der VM und einmal in der Minute; gestellt wird ab 3 s Abweichung. Zeitzone aus `TZ`, sonst die der VM beim Start | `/NOTIME` |
| Ausschalten, Neustart | „Herunterfahren“ und „Neu starten“ in VMware beenden erst alle Programme (wie `SHUTDOWN`), dann geht die VM aus | `/NOPOWER` |
| Zwischenablage | Text in beide Richtungen, Oberfläche und Textsitzungen, bis 16 KB (längerer Text wird abgeschnitten). VMware holt und bringt ihn, wenn man zwischen Mac und VM wechselt | `/NOCLIP` |
| Auflösung | folgt dem Fenster, sobald man seine Größe ändert, von 640×480 bis 1920×1200; braucht `VMSVGA.SYS` und schaltet auf True Color. Die Breite wird auf 8 Punkte abgerundet | `/NORES` |
| IP-Adresse, Name | VMware erfährt alle IPv4- und IPv6-Adressen, den Rechnernamen und „AT-DOS 6.10“, nach einer Änderung binnen fünf Sekunden (`TCPIP.SYS` muss geladen sein) | `/NOINFO` |

- Die Zwischenablage kennt nur Text im Zeichensatz des Systems. Gedankenstriche,
  runde Anführungszeichen, „…“ und „€“ werden ersetzt (`-`, `"`, `...`, `EUR`),
  was sonst fehlt, wird `?`. Bilder und Dateien gehen nicht.
- Eine Textsitzung ändert ihre Größe nicht. Steht die Oberfläche hinten, stellt
  sie sich um, sobald sie wieder vorn ist.
- Die Adresse auf dem Mac abfragen, im Terminal (Pfad der VM anpassen):
  `"/Applications/VMware Fusion.app/Contents/Library/vmrun" getGuestIPAddress "/Pfad/zur/VM.vmwarevm/Name.vmx"`.
  Fusion zeigt sie auch selbst: im Fenster der VM-Bibliothek unter dem
  Vorschaubild, mit „AT-DOS 6.10“ als System und der MAC-Adresse. ESXi zeigt sie
  in der Übersicht der VM.
- `VMTOOLS /S` zeigt den Stand der Zwischenablage auf einer Bildschirmseite: was
  VMware zu den Fassungen gesagt hat, wie viele Pakete kamen und die letzten
  Ereignisse mit Uhrzeit. Der Dienst schreibt das laufend nach
  `\DOS\SYSTEM\VMTOOLS.LOG`, der kopierte Text selbst steht nie darin.
- `VMTOOLS /V` in einer Sitzung zeigt jede Nachricht, wenn der Dienst nicht schon
  läuft (vorher im Task-Manager beenden). Ob er läuft, zeigt die Systemsteuerung
  unter „Dienste“. Ohne VMware beendet er sich mit einer Meldung.
- **Prüfstufe**: QEMU mit einer nachgebauten Gegenstelle (`tests/vmware/`), denn
  QEMU selbst kennt diesen Weg nicht. In VMware Fusion bestätigt sind
  Ausschalten, Auflösung und IP-Adresse (31.12.2026) sowie die Zwischenablage in
  beide Richtungen (01.01.2027, seit Build 3527). Die Uhr ist dort noch
  ungeprüft.
- Gemeinsame Ordner gibt es nicht; Dateien gehen über das Netz (SMB, FTP).

Aufbau in `docs/TREIBER.md` „VMware-Werkzeuge“.

## Wenn etwas nicht geht

- Bild bleibt nach `GUI` schwarz oder verzerrt: VM neu starten, in der
  `CONFIG.SYS` die Zeile `DEVICE=VMSVGA.SYS` mit `REM` versehen.
- Uhr falsch, Zwischenablage oder Auflösung machen Ärger: den Teil mit seinem
  Schalter ausnehmen, zum Beispiel `RUN=VMTOOLS.EXE /NORES`.
- Für die Fehlersuche helfen die Zeilen mit „VMSVGA“ und „VMware“ aus `DMESG`
  und die Datei `GUI.LOG`.

## 7.x

Der Zweig der 7.x benutzt denselben Kartenkern (nur beim Start über das BIOS) und
kennt zusätzlich NVMe, USB 3 und den Ton der VM; über UEFI nimmt er das Bild der
Firmware.

## Geräte-Manager

Eine VM vom Typ Windows 10 hat oft einen LSI-SAS- und einen NVMe-Controller
ohne Platte. Ihre Treiber bleiben dann nicht geladen, das ist normal; bis
31.12.2026 zeigte der Geräte-Manager sie als „ohne Treiber“. `USB 0E0F:000B`
ist die Kamera des Wirts, die Fusion weiterreicht. AT-DOS hat dafür keinen
Treiber; wer sie nicht sehen will, nimmt sie in den Einstellungen der VM weg.

## Was fehlt

Für die 6.10 keine Karte mehr (bis 6.8 HD Audio, ES1371 und LSI Logic, bis 6.9 PVSCSI, NVMe,
xHCI und `vmxnet3`). Für die 7.x: LSI Logic, PVSCSI, `vmxnet3`; die Kerne in
`drivers/chip/` sind da, es fehlen die Hüllen.
