<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Plan: System und Daten trennen

Stand: Plan vom 15.11.2026, abgestimmt mit dem Nutzer. Umgesetzt sind
`MOUNT=` (12.12.2026) und die Systemverzeichnisse (14.12.2026, Abschnitt
unten); die Datenordner mit `DOCS=`/`DESKTOP=` sind noch Plan.

Heute: Stamm nur `ATDOS.SYS`, `CMD.EXE`, `CONFIG.SYS`, `AUTOEXEC.CMD`;
System in `\DOS`, `\DOS\SYSTEM`, `\DOS\MDOS`; dazu `\TEMP`.

## Bausteine

1. **Feste Ordner und Variablen** (Grundlage, zuerst): `\DOS` System,
   `\Programme` Installiertes, Daten in `C:\Eigene Dateien` und
   `C:\Desktop` (lange Namen). Orte in Variablen, z. B. `DOCS=`,
   `DESKTOP=` – GUI, Datei-Dialoge und Werkzeuge nehmen nur die
   Variablen, nie feste Pfade.
2. **Einhängen wie /home** (Wunsch des Nutzers): eine Datenpartition
   erscheint als Ordner, unabhängig vom Laufwerksbuchstaben. CONFIG.SYS-
   Zeile z. B. `MOUNT=DATEN,C:\Eigene Dateien` hängt beim Start nach
   Bezeichnung oder Seriennummer ein (Grundlage JOIN). Grenzen wie bei
   JOIN; ein direkt gestartetes MS-DOS sieht weiter D:. **Umgesetzt
   12.12.2026** (6.6, `docs/KERNEL.md` „Laufwerke ohne Buchstaben“): bis
   zu drei `MOUNT=`-Zeilen, die Partition liegt danach auf einem
   verdeckten Platz und ihr Buchstabe ist frei. Seit 6.7 auch mit festem
   Buchstaben (`MOUNT=DATEN,E:`) oder ohne (`MOUNT=DATEN,-`), einzustellen
   im Festplatten-Manager (`docs/WERKZEUGE.md` „DISKMAN“).
3. **Netzlaufwerke** (mit dem geplanten SMB-IFS): Benutzerordner dürfen
   auf einem Netzlaufwerk liegen, z. B. `DOCS=N:\Eigene Dateien`. Mit dem
   Domänenbeitritt aus dem AD-Konto (homeDrive/homeDirectory): bei der
   Anmeldung N: verbinden und DOCS setzen. Ohne Netz Rückfall auf die
   lokalen Ordner mit Meldung, kein Hängen. MOUNT soll auch Netzziele
   kennen (Zusammenspiel JOIN/SMB-Modul dann prüfen). Desktop bleibt
   vorzugsweise lokal.
4. **System schreibgeschützt** (später): nur `\DOS` und Stamm, nie
   Programmordner (alte Programme schreiben Spielstände/INI dorthin);
   Schalter für Updates.
5. **Benutzerverzeichnisse je Person**: erst mit Anmeldung.

Siehe auch [GUI-WIN16.md](GUI-WIN16.md).

## Offene Punkte (Durchsicht 15.11.2026)

- Die Variablen `DOCS=`/`DESKTOP=` lassen sich sofort einführen (wie
  TEMP im Kernel bzw. `SET` in CONFIG.SYS) und helfen schon CMD, FM und
  EDIT – guter erster Schritt vor jeder GUI.
- MOUNT auf JOIN aufgebaut übernimmt dessen Grenzen (Ziel leer, Laufwerk
  unbenutzt, nicht das Startlaufwerk) – beim Start unkritisch, zur
  Laufzeit prüfen. DOS-Boxen sehen den Ordner über den Redirector mit,
  als 8.3-Name (`EIGENE~1`).
- Datei als Quelle für MOUNT: siehe Loop-Laufwerke in
  [LOOP-DBLSPACE.md](LOOP-DBLSPACE.md).

## Systemverzeichnisse (6.6, Ausblick 7.0)

Zielbild vom Nutzer gutgeheißen und für 6.6 freigegeben (14.12.2026).

| Verzeichnis | Inhalt | Für Programme |
|---|---|---|
| `\DOS` | grafische Programme (bis 6.9 auch alle Befehle), dazu WIN.INI, SYSTEM.INI, ATPROG.INI und die Symbole der Oberfläche | `GetWindowsDirectory` = `X:\DOS` |
| `\DOS\COMMAND` (6.10) | Befehle und Werkzeuge für die Befehlszeile | – |
| `\DOS\SYSTEM` | was das System nachlädt (Treiber, IFS, U*.EXE, .KBL, Registry `CONFIG\`) **und** Win16-DLLs, die Programme mitbringen | `GetSystemDirectory` = `X:\DOS\SYSTEM` |
| `\DOS\MDOS` | DOS-Box (ATDOSCM.SYS, FreeDOS-Abbild) | – |
| `\DOS\FONTS` | mitgelieferte Schriften und COREFONT; Schriften von Programmen landen wie bei Windows 3.1 in `\DOS\SYSTEM` (beide werden durchsucht, `gui/ttf.c`; das Ergebnis merkt `\DOS\SYSTEM\FONTS.LST`, darf gelöscht werden) | – |
| `\DOS\SYSTEM32` (7.0) | 32-Bit-DLLs | `GetSystemDirectory` eines Win32-Programms |

Befehle liegen in `\DOS\COMMAND`, nicht wie bei NT in `SYSTEM32`. Treiber und
Win16-DLLs teilen sich `\DOS\SYSTEM` – so hält es auch Windows 3.1
(`.DRV`, `.386` neben den DLLs) und NT (`SYSTEM32\CONFIG` für die
Registry wie unser `\DOS\SYSTEM\CONFIG`).

### Umsetzung in 6.6 (14.12.2026)

- `gui/ini.c` `windir()`: `%WINDIR%`, sonst `X:\DOS` (Laufwerk der
  Oberfläche). Alles andere folgt `GetWindowsDirectory`/
  `GetSystemDirectory`: INI-Dateien, DLL-Suche (`gui/main.c`
  `path_find`), eingebaute Module, VerFindFile, AddFontResource,
  Druck in Datei, Registry-Datei, PROGMAN, CONTROL, WINHELP. Der
  Kernel-NE-Lader (`kernel/neload.c`) sucht schon immer `\DOS\SYSTEM`,
  `\DOS`.
- **Alte Installationen** (bis 14.12.2026 `X:\DOS\GUI`): liegt dort
  `WIN.INI` und in `X:\DOS` keine, bleibt das Windows-Verzeichnis
  `X:\DOS\GUI` – installierte Programme haben den Pfad in ihre
  INI-Dateien und die Registry geschrieben, deshalb wird nichts
  verschoben. REGSRV übernimmt `ATREG.REG` ebenso aus `X:\DOS` oder
  `X:\DOS\GUI`. Wer umziehen will, verschiebt den Inhalt von `\DOS\GUI`
  selbst; `SET WINDIR=` in der CONFIG.SYS legt das Verzeichnis fest.
- Bau: die Symbole (`tools/mkicons.py`) liegen in `\DOS`
  (Diskette 3 und Platte).
- **SYS** lässt in `\DOS` und `\DOS\SYSTEM` liegen, was Win16-Programme
  dort ablegen (Endungen DLL, DRV, TTF, FOT, FON, TTC, OTF, 386, VBX,
  OCX, CPL, HLP, OLB, TLB, CNT, GRP sowie `.EXE` mit NE-/PE-Kopf –
  unsere Programme und Treiber sind FX). Mit Office wären es Megabytes,
  SYS auf eine Diskette liefe voll. `SYS /A` nimmt jetzt auch
  `\DOS\FONTS` und eine alte `\DOS\GUI` mit (vorher fehlten Schriften
  und Symbole), ATSYS `\DOS\FONTS`.
- **VerInstallFile** (`gui/cpl.c`): PROGMAN, WINFILE, NOTEPAD, CLOCK,
  CALC, CONTROL, WINHELP, TASKMAN heißen wie die von Windows und liegen
  jetzt im Windows-Verzeichnis. Ist die Zieldatei ein FX-Programm, bleibt
  sie: Rückgabe `VIF_SRCOLD` wie bei einer neueren Zieldatei, mit
  `VIFF_FORCEINSTALL` still 0. Restrisiko: Setups, die direkt mit
  `_lcreat`/LZCopy kopieren. Dabei berichtigt: `VIF_CANNOTREADSRC`
  (10000h statt 10h) und `VIF_OUTOFSPACE` (100h statt 200h).
- Geprüft in QEMU (reine Programmlogik): Win16-Prüfprogramm meldet
  `C:\DOS` / `C:\DOS\SYSTEM`, mit `\DOS\GUI\WIN.INI` `C:\DOS\GUI` /
  `C:\DOS\GUI\SYSTEM`; VerInstallFile auf `C:\DOS\NOTEPAD.EXE` 4 bzw.
  0 (Datei unverändert), neue DLL 0, fehlende Quelle 10000h; `SYS D: /A`
  ohne die untergeschobenen DLL/TTF/NE-Programme, mit Schriften und
  Symbolen; PROGMAN zeigt die Symbole aus `\DOS`.
- Offen, später: der Plan „System schreibgeschützt“ (Baustein 4) gilt
  mit WINDIR = `\DOS` nur noch für unsere Dateien, nicht fürs ganze
  Verzeichnis – Win16-Programme schreiben ihre INI-Dateien dorthin
  (oder je Benutzer ein eigenes Windows-Verzeichnis, wie es
  NT-Terminalserver taten).

### Textprogramme in `\DOS\COMMAND` (6.10, 31.12.2026)

- **Regel** (`tools/comdir.py`, beim Bauen am fertigen Programm entschieden):
  ein FX-Programm ohne `FX_FLAG_GUI` und eine `.CMD` gehören nach
  `\DOS\COMMAND`. Alles andere bleibt in `\DOS`: Programme der Oberfläche
  (auch POPUP und REGEDIT, die beides können), NE-Programme, Klänge, Hilfe,
  `CONFIG.TXT`, `LINUX.MAC`. In den Listen von build.sh (`DOSFILES`,
  `HDDOS…`) steht ein neues Programm wie bisher, das Ziel ergibt sich.
- **Suchpfad**: Vorgabe `X:\DOS\COMMAND;X:\DOS;X:\` (Kernel). `RUN=` ohne
  Pfad sucht im Stamm, in `\DOS\COMMAND`, `\DOS`, `\DOS\SYSTEM`. DOS-Box:
  `X:\DOS\MDOS;X:\DOS\COMMAND`; `\DOS\MDOS` steht vorn, weil das MEM von
  AT-DOS dort nicht läuft. Fehlt nach dem PATH der `AUTOEXEC.BAT` eines der
  beiden, stellt BOXSHELL beide voran (`ab_mdos`, `BOXAUTO.BAT`).
- **Aktualisieren** (SETUP und SYS, `apps/cmddir.h`): Nach jedem kopierten
  Textprogramm verschwindet die alte Fassung in `\DOS`, aber nur, wenn sie
  ein FX-Programm bzw. eine inhaltsgleiche `.CMD` ist. Ein MS-DOS in
  `C:\DOS` und eigene Dateien bleiben. SETUP stellt außerdem feste Pfade auf
  umgezogene Programme in `CONFIG.SYS`, `AUTOEXEC.CMD` (Sicherung
  `AUTOEXEC.BAK`) und `ATPROG.INI` um und setzt `\DOS\COMMAND` in eigene
  PATH-Zeilen vor `\DOS`.
- **Nicht umgestellt**: eigene Stapeldateien, die `AUTOEXEC.BAT` der Box und
  PIF-Dateien mit festem `C:\DOS\NAME`; dafür gibt es keinen Ersatzweg.
  `ATSYS` (unter MS-DOS) kopiert nur und räumt nicht auf; weil
  `\DOS\COMMAND` vorn im Pfad steht, laufen trotzdem die neuen Programme.
- Eigene Programme, die ein Textprogramm starten, nennen
  `X:\DOS\COMMAND\NAME.EXE`.
- Geprüft in QEMU (reine Programmlogik): Start von Platte, Neueinrichtung von
  der Setup-CD und von allen acht Disketten, Aktualisierung einer
  Installation mit altem Aufbau samt eigenem PATH, festen Pfaden und fremden
  Dateien gleichen Namens (`fsck.fat` sauber), `SYS /A`, `FORMAT /S`,
  DOS-Box mit `PATH C:\DOS` in der `AUTOEXEC.BAT`, beide Task-Manager,
  Formatieren, Drucken und SSH aus der Oberfläche, OS2NEU, W32PTEST,
  `tests/durchsicht/cmd/stapel.sh`.

### Ausblick 7.0 (nicht vorziehen)

- `\DOS\SYSTEM32` für 32-Bit-DLLs. USER/GDI/KERNEL in `\DOS\SYSTEM`
  werden dünne 16-Bit-Hüllen, die zur 32-Bit-Schicht weiterreichen (WOW).
- `GetSystemDirectory`: Win16-Programme bekommen weiter `\DOS\SYSTEM`,
  Win32-Programme `\DOS\SYSTEM32` – 16- und 32-Bit-DLLs gleichen Namens
  mischen sich nie. Vor 7.0 nachprüfen, was Win16-Setups unter NT
  erwarteten.
- 32-Bit-Treiber in `\DOS\SYSTEM32\DRIVERS` (Vorschlag); die
  16-Bit-Treiber in `\DOS\SYSTEM` bleiben für die DOS-/6.x-Seite.
  Registry bleibt in `\DOS\SYSTEM\CONFIG`.

## Eigene Einstellungen beim Aktualisieren (6.10, 01.01.2027)

Bis dahin überschrieben SETUP (beim Aktualisieren) und `SYS /A` mitgelieferte
Dateien, die zum Ändern gedacht sind: eigene Firewall-Regeln, Rechnernamen,
Einstellungen der DOS-Box und Makros waren danach weg (`FIREWALL.INI` und
`HOSTS` schon bei `SYS` ohne `/A`, das `\DOS\SYSTEM` kopiert). Jetzt gilt für

| Datei | neue Fassung |
|---|---|
| `\DOS\SYSTEM\FIREWALL.INI`, `\DOS\SYSTEM\HOSTS` | – |
| `\DOS\MDOS\CONFIG.SYS`, `\DOS\MDOS\CONFIG.WIN` | – |
| `\DOS\MDOS\DOSBOX.INI` | `DOSBOX.NEW` |
| `\DOS\LINUX.MAC` | `LINUX.NEW` |

- Geändert: sie bleibt, wie sie ist. Die neue Fassung liegt nur daneben, wo
  sie mehr als Kommentare enthält.
- Unverändert (CRC-32 einer je ausgelieferten Fassung) oder nicht da: die neue
  kommt an ihre Stelle.

`apps/keepcfg.h` (SETUP und SYS). Wer eine dieser Dateien ändert, trägt ihre
neue CRC dort **dazu**; `tools/keepcheck.py` bricht den Bau sonst ab und nennt
den Wert. Neue Dateien, die der Nutzer ändern soll, gehören ebenfalls dorthin.

Nicht dabei: `CACERT.PEM` wird immer ersetzt (die Liste muss aktuell bleiben).
Selbst angehängte Zertifikate gehören in eine eigene Datei (WGET
`--ca-certificate=`). Was das System selbst anlegt (`WIN.INI`, `ATPROG.INI`,
`NETUSE.LST`, `SSHD.*`, `CODECS.INI` …), liegt auf keiner Diskette und wird
nicht überschrieben.

Geprüft in QEMU (`tests/durchsicht/werkzeug/behalten.py`): Setup-CD über
geänderte und über alte unveränderte Dateien, `SYS C: D: /A`.
