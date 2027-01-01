# AT-DOS

**AT-DOS ist ein Hobby-Betriebssystem für alte PCs (und ihre Nachbildungen im
Emulator). Es sieht aus und fühlt sich an wie MS-DOS, kann aber mehrere
Programme gleichzeitig laufen lassen, hat eine eigene grafische Oberfläche und
startet sogar Programme für Windows 3.1.**

Aktuelle Version: **6.9.1** (fertig, zum Herunterladen,
[was in der 6.9 neu ist](docs/releases/6.9.md),
[Korrekturen in 6.9.1](docs/releases/6.9.1.md)), für den 286 **5.9.1**
([was in der 5.9 neu ist](https://github.com/chaos7x/alt-dos/releases/tag/v5.9),
[Korrekturen in 5.9.1](https://github.com/chaos7x/alt-dos/releases/tag/v5.9.1)).
Geprüft ist AT-DOS in den Emulatoren 86Box und QEMU. Auf echten Rechnern
bitte nur mit einer Datensicherung.

## Die Idee dahinter

1986 hatte Microsoft ein „Multitasking-DOS 4.0“ in der Schublade: ein DOS,
das mehrere Programme zugleich ausführen konnte. Es kam kaum auf den Markt;
Microsoft setzte stattdessen zusammen mit IBM auf OS/2, später auf Windows.

AT-DOS spielt durch, **was gewesen wäre, wenn Microsoft diesen Weg
weitergegangen wäre**: ein DOS, das Version für Version wächst und die
Fähigkeiten der damals neuen Prozessoren (286, 386) wirklich ausnutzt – statt
dass Windows als eigene Schicht darübergelegt wird.

Der Name: „AT“ steht für die Rechnerklasse IBM PC/AT, die AT-DOS voraussetzt,
und für „Alternative“ – so wie DR-DOS und PC-DOS Varianten von DOS waren.

AT-DOS ist ein Freizeitprojekt und **kein** Produkt von Microsoft. Es enthält
keinen Code von Microsoft.

## Was AT-DOS kann

Für jemanden, der MS-DOS kennt, ist das meiste sofort vertraut: Eingabe­
aufforderung, `DIR`, `COPY`, `EDIT`, `FORMAT`, `CHKDSK`, `CONFIG.SYS`.
Darüber hinaus:

- **Mehrere Programme gleichzeitig.** Jedes Programm läuft in seiner eigenen
  Sitzung; mit einer Taste wechselt man zwischen ihnen. Stürzt ein Programm
  ab, reißt es den Rest nicht mit.
- **Alte DOS-Programme und Spiele** laufen in „DOS-Boxen“, abgeschottet vom
  übrigen System – mit Ton (Sound Blaster), Grafik und erweitertem Speicher.
  Selbst anspruchsvolle Spiele wie DOOM laufen darin, auch mehrere Boxen
  nebeneinander. Was ein einzelnes Programm braucht, stellt ab 6.8 der
  PIF-Editor ein, wie bei Windows 3.1.
- **Grafische Oberfläche** (Befehl `GUI`) im Stil zwischen Windows 3.1 und
  OS/2, mit eigenen Programmen: Programmstarter, Dateiverwaltung, Editor,
  Uhr, Rechner, Systemsteuerung (auch für Netzwerk und Speicher), Task-Manager. Dazu Multimedia wie bei
  Windows 3.1: Klänge zu Ereignissen, Klangrecorder, CD-Spieler und eine
  Medienwiedergabe für Videos (AVI), Musik und Audio-CDs. Ab 6.7 zeigt eine
  Musik-CD ihre Titel als WAV-Dateien, die man einfach kopieren kann. Ab 6.9
  spielen `PLAY` und die Medienwiedergabe auch MP3, AAC (M4A), FLAC, ALAC, Ogg Vorbis, Opus, WMA und AIFF, flüssig ab
  einem Pentium. Auch Videos mit MP3-Ton haben damit Klang. Ab 6.10 zeigt
  ein neuer Medienplayer MPEG-Filme, Video-CDs und DivX-3-Videos, auch als Vollbild und Bild für Bild;
  von der Setup-CD installiert auch viele neuere Formate wie MP4, MKV, WebM, WMV, MXF und RealMedia
  (dafür sollte es ein schneller Rechner oder eine VM sein);
  er spielt auch alles andere und löst die Medienwiedergabe ab,
  und der Datei-Manager zeigt zu Filmen ein Vorschaubild.
- **Programme für Windows 3.1** laufen direkt in dieser Oberfläche, ohne dass
  Windows installiert sein muss. AT-DOS bringt dafür seine eigene, nachgebaute
  Windows-Schnittstelle mit. Kleine Programme wie Notepad oder Write laufen
  schon gut; an großen wie Microsoft Office wird gearbeitet. (Die
  Windows-Programme selbst sind nicht dabei – man braucht eigene Kopien.)
- **Textprogramme für OS/2 1.x** (ab 6.7) laufen ebenfalls direkt, ohne
  OS/2. Dazu kommen in 6.7 GW-BASIC für die DOS-Box, Zubehör wie Kartei,
  Malprogramm, Reversi und Minesweeper und ein Programm-Manager, der
  Gruppendateien von Windows 3.1 übernimmt.
- **Netzwerk und Internet**: Dateien aus dem Internet laden, sichere
  Verbindungen (TLS, SSH, ab 6.8 auch als Terminal im Fenster), Zugriff auf Windows- und Samba-Freigaben, sogar
  Anmeldung an einer Windows-Domäne. Ab 6.9 lässt sich der DOS-Rechner auch
  selbst über SSH erreichen: Dateien holen und bringen mit `scp` und `sftp`
  von Mac oder Linux, dazu eine Eingabeaufforderung aus der Ferne.
- **Viel Hardware**: Disketten, IDE-, SATA- und SCSI-Platten, CD-ROM,
  USB-Sticks, USB-Tastaturen und -Mäuse (USB 1.1 und 2.0 ab 6.7, USB 3 ab 6.10), zahlreiche Netzwerkkarten,
  Soundkarten (Sound Blaster, ab 6.8 auch Gravis Ultrasound, Pro Audio
  Spectrum, Windows Sound System und ESS, ab 6.9 auch Karten am PCI-Bus und
  der Ton auf der Hauptplatine), Grafikkarten bis
  1024×768 in Echtfarben (Karten von Matrox, Tseng, Cirrus, S3, ATI und
  3dfx helfen beim Zeichnen mit). Auch in modernen virtuellen Maschinen (QEMU,
  Proxmox, VirtualBox) läuft es, ab 6.10 mit jedem SCSI-Controller, den QEMU,
  Proxmox und VMware anbieten, und mit NVMe-Platten; der Mauszeiger wandert
  dort dann frei zwischen AT-DOS und dem übrigen Bildschirm. In VMware
  kommen ab 6.10 die richtige Uhrzeit, sauberes Ausschalten, eine gemeinsame
  Zwischenablage und ein Bild dazu, das sich der Fenstergröße anpasst.
- **Viele Dateisysteme**: neben FAT (wie MS-DOS und Windows 95) auch FAT32,
  HPFS (OS/2), Linux-Partitionen (ext2 und ext3 lesen und schreiben, ext4
  nur lesen), exFAT (nur lesen), CDs; lange Dateinamen.
- **Deutsch oder Englisch** (ab 6.7): Das Setup fragt nach der Sprache;
  Programme, Oberfläche, Meldungen beim Start und die Erklärungen in der
  CONFIG.SYS erscheinen dann in ihr.
- **Werkzeuge**: über hundert Befehle – von den bekannten DOS-Befehlen über
  Packprogramme (ZIP, 7z, ARJ, LHA …) bis zu Linux-artigen Helfern
  (`GREP`, `LESS`, `TOP` …). Ab 6.7 teilt `CFDISK` Festplatten übersichtlich
  auf einer Seite auf, meist ohne Neustart. Mit der neueren
  Partitionstabelle GPT gehen mehr als vier gleichrangige Partitionen,
  AT-DOS startet auch davon.
- **Festplatten-Manager** (ab 6.7): Partitionen anlegen, formatieren und
  einhängen, alles im Fenster. Jede Festplatte ist ein Balken, und was man
  ändert, wird erst nach „Anwenden“ geschrieben. Ein Laufwerk kann einen
  festen Buchstaben bekommen oder als Ordner erscheinen.
  Ist hinter einer Partition Platz frei, lässt sie sich verlängern, ohne
  dass Daten verloren gehen.
- **Geräte-Manager** (ab 6.7): zeigt als Baum, was im Rechner steckt,
  welcher Treiber es bedient und wo noch einer fehlt. Er steht in der
  Systemsteuerung unter „System“.

Die vollständige, technische Liste steht in
[docs/FUNKTIONEN.md](docs/FUNKTIONEN.md).

## Was man braucht

AT-DOS ist für Rechner der späten 1980er und der 1990er gedacht:

| | Mindestens | Empfohlen |
|---|---|---|
| Prozessor | 386 (SX oder DX) | 486 oder schneller |
| Arbeitsspeicher | 4 MB (2 MB reichen zum Reinschnuppern) | 8–16 MB |
| Grafik | VGA | VGA mit VESA |

Einen echten alten PC braucht man nicht – ein Emulator auf dem heutigen
Rechner genügt (siehe unten).

### Und der 286? AT-DOS 5.x

Für Rechner mit **286-Prozessor** gibt es eine eigene Linie, **AT-DOS 5.x**
(Zweig `5.x`, Releases ab `v5.0`). Sie ist der erste Schritt der Geschichte:
1986/87 war der 286 der typische „AT“-Rechner, und ein weitergeführtes
Multitasking-DOS hätte zuerst ihn ausgenutzt.

Warum eine eigene Linie? Der 286 kann zwar schon mehrere geschützte Programme
nebeneinander verwalten, ihm fehlt aber, was erst der 386 mitbrachte: Er
kann alte DOS-Programme nicht in abgeschotteten „Boxen“ neben anderen
laufen lassen, kennt keinen virtuellen Speicher in Seiten und kommt nur an
16 MB Arbeitsspeicher. AT-DOS 5.x geht deshalb so vor wie damals OS/2 1.x:
mehrere eigene Programme gleichzeitig, aber nur **eine** DOS-Box.
Die Programme sind dieselben wie bei 6.x – sie werden
nur für den 286 übersetzt. Die 386-Linie 6.x baut darauf auf und holt
heraus, was der 386 kann.

## Ausprobieren

Fertige Abbilder (Disketten und Festplatte) liegen unter
[Releases](https://github.com/chaos7x/alt-dos/releases): **v6.9.1** ist die
fertige Version, **v5.9.1** die für den 286 und **latest-6.x** der neueste
Zwischenstand der nächsten Version (kann Fehler enthalten). **latest** ist
der laufende Stand der 32-Bit-Fassung 7.x: zum Hineinschauen, noch ohne
Windows-Programme.

Was im Release liegt:

- `atdos-hd.zip` – eine fertig eingerichtete Festplatte. **Am einfachsten.**
- `atdos-vhd.zip` (ab 6.6) – dieselbe Platte als VHD mit 600 MB,
  für VirtualBox, Hyper-V, 86Box und QEMU.
- `atdos-fd.img`, `atdos-fd2.img`, … – die Setup-Disketten, wie früher bei
  MS-DOS. Diskette 1 startet und richtet AT-DOS auf einer Festplatte ein.
- `atdos-cd.iso` (ab 6.6) – die Setup-CD wie bei Windows NT/2000:
  alle Disketten auf einer CD, man startet direkt von ihr. Ist AT-DOS schon
  eingerichtet, fragt die CD kurz nach einer Taste und startet sonst von
  der Festplatte. Kann der Rechner nicht von CD starten (viele alte PCs,
  Adaptec AHA-154x), ab 6.7 Diskette 1 starten und dort die CD wählen.
  Ab 6.8 bietet das Setup von der CD auch freie Zusatz-Programme zum
  Ankreuzen an: Spiele wie NetHack, Webbrowser, Assembler, die Nachbildung
  der MPEG-Karte ReelMagic und mehr. Ab 6.9 liegt die Liste hinter dem
  Punkt „Zusatz-Tools installieren“.

### Mit QEMU (am schnellsten)

[QEMU](https://www.qemu.org/) installieren, `atdos-hd.zip` entpacken und
starten:

    qemu-system-i386 -m 16 -hda atdos-hd.img

Nach dem Start steht die Eingabeaufforderung bereit. Ein paar Dinge zum
Ausprobieren:

- `GUI` – startet die grafische Oberfläche
- `DOSBOX` – öffnet eine DOS-Box (FreeDOS) für alte DOS-Programme
- `START EDIT` – startet den Editor in einer zweiten Sitzung;
  mit **Alt+Esc** wechselt man zwischen den Sitzungen
- `HELP` oder `/?` hinter einem Befehl – Hilfe
- `SHUTDOWN` – sauber herunterfahren

Nur von Diskette, ohne Festplatte:
`qemu-system-i386 -m 16 -fda atdos-fd.img`

Selbst einrichten von der Setup-CD auf eine leere Platte:

    qemu-img create -f raw platte.img 200M
    qemu-system-i386 -m 16 -hda platte.img -cdrom atdos-cd.iso -boot d

### Mit 86Box (wie ein echter alter PC)

[86Box](https://86box.net/) bildet alte PCs bis ins Detail nach und ist die
Referenz, mit der AT-DOS geprüft wird. Eine 486-Maschine mit 8–16 MB
anlegen, die Platte aus `atdos-vhd.zip` als IDE-Festplatte einhängen (oder
`atdos-hd.img` mit der Geometrie 130 Zylinder / 16 Köpfe / 63 Sektoren,
im BIOS als Typ „User“) und starten. Wer lieber selbst installiert, legt
`atdos-fd.img` als Diskette A: ein und folgt dem Setup.

Welche nachgebildeten Maschinen genau getestet werden, steht in
[docs/TESTMASCHINEN.md](docs/TESTMASCHINEN.md).

## Wo das Projekt steht

| Version | Für | Stand |
|---|---|---|
| 5.x | 286 | eigene Linie für den 286, aktuell **5.9.1**: Befehlszeile und Stapeldateien wie unter NT, Netzwerkdrucker, Treiber für virtuelle Maschinen, das Zubehör der 6.8 (Schreibprogramm, Paintbrush, Terminal …), Mausrad, Hilfe mit F1, Dateien über SSH kopieren, Windows-Programme starten mit wenig Speicher schneller |
| 6.0 – 6.4 | 386 | fertig: Multitasking, DOS-Boxen, Netzwerk |
| 6.5 / 6.5.1 | 386 | fertig: grafische Oberfläche, Windows-3.1-Programme |
| 6.6 / 6.6.1 / 6.6.2 | 386 | fertig: schnellere Oberfläche, HPFS, USB, mehr Windows-Programme |
| 6.7 / 6.7.1 | 386 | fertig: Deutsch und Englisch, Festplatten- und Geräte-Manager, USB-Tastatur, -Maus und serielle USB-Adapter, Textprogramme für OS/2 1.x, mehr Zubehör |
| 6.8 / 6.8.1 / 6.8.2 / 6.8.3 | 386 | fertig: erste 32-Bit-Windows-Programme wie FreeCell, WinImage und WinZip; neues Zubehör (Schreibprogramm, Terminal, Kalender …); eine Hilfe zu jedem Programm der Oberfläche (F1); Mausrad und rechte Maustaste |
| **6.9** | 386 | **fertig, aktuelle Version (6.9.1)**: Musik in vielen Formaten (MP3, AAC, FLAC …); Treiber für PCI-Soundkarten und mehr Grafikkarten; Treiber, die mit Fehlern echter Platten, Kabel und Karten besser umgehen; SSH-Server; Anmeldung per SSH mit Schlüsseldatei; Disketten und Platten blockweise kopieren (DD), Netzverkehr ansehen (TCPDUMP); kurze Nachrichten an andere Rechner im Netz, auch an WinPopup von Windows für Workgroups; neu eingebaute PCI-Karten beim Start erkennen und den Treiber anbieten; Befehlszeile mit langem, durchsuchbarem Verlauf und Stapeldateien wie unter Windows NT |
| 6.10 | 386 | begonnen: Videos in den Formaten der Zeit mit eigenem Player, einfache DOS-Spiele auch im Fenster |
| 7.0 | 486 und neuer | in Arbeit: 32 Bit, startet auch auf neuen Rechnern und VMs mit UEFI; Befehlszeile, Oberfläche, Netzwerk und DOS-Box laufen schon, Windows-Programme noch nicht |

Was in welcher Version dazukam, steht in
[docs/VERSIONEN.md](docs/VERSIONEN.md), was als Nächstes
kommt in [docs/FAHRPLAN.md](docs/FAHRPLAN.md), Ideen in
[docs/LEITLINIEN.md](docs/LEITLINIEN.md).

## Für Entwickler

Geschrieben in C (Open Watcom) und Assembler (NASM). Bauen unter Linux:

    ./build.sh      # -> build/atdos-fd.img, build/atdos-hd.img, …

Welche Werkzeuge man braucht und wie das Abbild aufgebaut ist, steht in
[docs/FUNKTIONEN.md](docs/FUNKTIONEN.md) („Bauen“); Kernel, Treiber,
Programmschnittstelle (FAPI) und alles Weitere in den Dokumenten unter
[`docs/`](docs/).

## Lizenz

GPL-2.0-or-later (GNU General Public License, Version 2 oder neuer), wie
der FreeDOS-Kernel – siehe [LICENSE](LICENSE). Jede Quelldatei trägt eine
`SPDX-License-Identifier`-Zeile.

Wer Programme für AT-DOS schreibt, darf deren Lizenz frei wählen: Header,
Startcode und Bibliotheken für Programme tragen die Ausnahme
[eCos-exception-2.0](LICENSES/eCos-exception-2.0.txt). Für Treiber gilt
sie nicht, die bleiben GPL.
