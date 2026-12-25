<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Mehrsprachige Programme (ab 6.7)

Ursprünglich für 7.0 gedacht, vom Nutzer am 23.12.2026 in die 6.7
geholt. Deutsch bleibt die Sprache des Projekts und die Vorgabe;
Englisch ist die erste weitere Sprache.

## Für den Benutzer

SETUP fragt am Anfang nach der Sprache (D oder E) und trägt sie ein; bei
Englisch danach nach der Tastatur (Vorgabe US, Entscheidung des Nutzers,
24.12.2026 – auf einer US-Tastatur lieferte die Y-Taste sonst Z und Y/N
wurde nicht angenommen). Die Belegung gilt sofort und steht als `KEYB US`
in der neuen AUTOEXEC.CMD.
Später lässt sie sich in der Systemsteuerung unter „System“ ändern;
beides schreibt `SET LANG=` in die CONFIG.SYS.

`SET LANG=EN` in der CONFIG.SYS schaltet die Programme auf Englisch, ohne
die Zeile (oder mit einer Sprache, die ein Programm nicht hat) sind sie
deutsch. An der Eingabeaufforderung gilt `SET LANG=EN` bzw. `DE` für
alles, was diese Sitzung danach startet. Unabhängig davon sind
`COUNTRY=` (Datum, Zahlen) und `KEYB` (Tastatur). Rückfragen nehmen in
beiden Sprachen `J` und `Y`; XCOPY fragt englisch mit F/D statt D/V.

## Wie es geht

Der Quelltext bleibt deutsch und wird nicht umgebaut – kein `_()`, keine
Textnummern. Die Texte einer weiteren Sprache liegen als Liste {Stelle im
Abbild, Länge, Bytes} hinter dem Programmabbild (Ressource `FXR_LANG`,
`include/fx.h`), und der **Kernel setzt sie beim Laden ein**
(`kernel/nls.c`, KTEXT5, gerufen aus `load_image`): die Datei liegt dort
ohnehin ganz im Zwischenpuffer, bevor Code und Daten ins Programm
wandern.

| Schritt | Wo |
|---|---|
| Texte übersetzen | `nls/en/QUELLE.po` (gettext-Format, UTF-8, je Quelldatei eine) |
| Stellen im Abbild suchen | `tools/nls.py bau` aus Quelltext, Map und `task_X.bin` |
| ans Programm hängen | `mkfx.py`/`mkfx.c` `--lang=EN=DATEI` |
| beim Start einsetzen | `nls_patch()`, Sprache aus `LANG=` des Aufrufers |

Warum nicht Kataloge wie FreeDOS (Kitten, `NLSPATH`), wie der alte
Entwurf es vorsah: jedes Programm müsste den Katalog zur Laufzeit lesen
und die Texte im Datensegment halten – das ist bei CMD, UFAT, SFTP und
anderen voll. So kostet es zur Laufzeit nichts: kein Speicher (auch
nicht mit 2 MB), kein Code im Programm, keine zweite Datei, die fehlen
oder nicht zur Version passen kann.

Kosten: Kernel rund 0,4 KB in KTEXT5, nichts in DGROUP; je Programm der
Sprachteil in der Datei (CMD 7,8 KB, meist unter 1 KB), der beim Laden
mitgelesen wird.

Zwei Sitzungen können dasselbe Programm in verschiedenen Sprachen
haben: der geteilte Code wird nach Sprache unterschieden (`ld_key`), weil
auch im Codesegment Texte stehen dürfen.

## Regeln

- **Eine Übersetzung darf nicht länger sein als der deutsche Text**, in
  CP437-Zeichen (sonst bricht der Bau mit der Stelle ab). Englisch ist
  fast immer kürzer. Wo es nicht reicht, im Quelltext mit `\0` am Ende
  Platz schaffen: `" Byte in \0"` -> `" bytes in "`.
- Neuer oder geänderter deutscher Text ohne Eintrag bleibt einfach
  deutsch; der Bau nennt je Programm die Zahl. Fehlende Texte als fertige
  .po-Vorlage: `python3 tools/nls.py offen build EN cmd edit`.
- `msgstr` gleich `msgid` heißt: geprüft, bleibt so (Schlüssel der
  Registrierung, Dateinamen, Eigennamen).
- Nicht mit der Länge eines Textes rechnen (`DosWrite(h, "...", 14)`,
  `sizeof("...")`), sonst stimmt sie in der anderen Sprache nicht.
- Hängt eine Taste am Text, die Taste auch als Text ablegen:
  `const char *dv = "DV"` (übersetzt `"FD"`) und mit `dv[0]` vergleichen.
  Ja/Nein immer auf `J` **und** `Y` prüfen. Beispiele: `bkey` in MSD, die
  Menüs von EDIT (Alt+Buchstabe aus dem Titel, `alt_menu`).
- Texte, die ein Programm wieder einliest oder in Dateien schreibt
  (INI-Schlüssel, Registrierung), nicht übersetzen; im .po steht dann
  derselbe Text als `msgstr` (24.12.2026: `[Gruppe n]` des Programm-Managers
  war übersetzt, mit `LANG=EN` waren die Gruppen nach dem Neustart leer).
  Ebenso Fensterklassen,
  die ein anderes Programm sucht (`PROGRAMME`, die GUI findet damit die
  Shell): anders schreiben als den gleichlautenden Titel, denn gleiche
  Texte werden überall im Programm ersetzt.
- Texte neben Makros (`"AT-DOS " ATDOS_VER "..."`) gehen: im .po steht
  jedes Stück einzeln.
- Weitere Sprache: Verzeichnis `nls/fr/` anlegen, mehr ist nicht nötig.
  Alle Sprachen zusammen müssen mit dem Programm unter 65.280 Byte bleiben
  (`FX_LOADMAX`); Symbole dürfen seit 23.12.2026 dahinter liegen (mkfx legt
  die Sprachen davor), der Lader liest sie nicht.

## Stufen

| Stufe | Inhalt | Stand |
|---|---|---|
| 1 | Mechanik; CMD, DOS-Befehle, FDISK, FORMAT, CHKDSK für FAT | 23.12.2026, QEMU |
| 2 | übrige Textprogramme: CHKDSK/CONVERT für die anderen Dateisysteme, EDIT, FM, LESS, MSD, Packer, Textwerkzeuge, Netz, SSH, Domäne, SETUP | 23.12.2026, QEMU |
| 3 | Programme der Oberfläche (FX), Sprachwahl in SETUP und Systemsteuerung | 23.12.2026, QEMU |
| 4 | GUI.EXE (NE-Format: Dialoge, MessageBox-Knöpfe, Systemmenü, Klang- und MCI-Meldungen) | 23.12.2026, QEMU |
| 5 | Kernel (Startmeldungen, Titel- und Statuszeile, Absturzmeldungen) | 23.12.2026, QEMU |
| 6 | Treiber und IFS-Module | 23.12.2026, QEMU und 86Box |
| 7 | Erklärungen (REM) in CONFIG.SYS und CONFIG.TXT | 23.12.2026, QEMU |

Die Prüfprogramme in `\DEMO` bleiben deutsch. Gebundene Programme zeigen
unter MS-DOS und in der DOS-Box weiter die deutschen Texte: dort lädt
DOS sie, nicht der Kernel (Stub könnte es später nachholen).

Geprüft in QEMU: Start mit `LANG=EN`, CMD, DIR, DATE, MEM, COPY, XCOPY,
CHOICE, CHKDSK, FDISK /STATUS, KEYB, MODE; Umschalten mit `SET LANG=`
in der laufenden Sitzung; ohne `LANG` alles wie bisher. Stufe 2: EDIT mit
Menüs und Speichern-Frage, FM (Hilfe, Löschen), MSD, LESS, HEXEDIT,
TASKMAN, ZIP/UNZIP/7ZA/TAR/GZIP/LHA, AT, PRINT, NET, REG, CONVERT,
UNDELETE, DEFRAG, PS, FREE, DF; EDIT, MSD, FM und NET auch deutsch. Von
den Netz- und Domänenprogrammen nur die Meldungen ohne Netz. Stufe 3:
alle Programme der Oberfläche englisch angesehen (Menüs, Bereiche der
Systemsteuerung), die wichtigsten auch deutsch; SETUP von der CD deutsch
und englisch neu, deutsch über eine englische Installation. Stufe 4:
Systemmenü, Meldungsfenster, alle Standarddialoge (Öffnen, Speichern
unter, Drucken, Druckereinrichtung, Farbe, Schriftart, Suchen, Ersetzen),
auch mit 2 MB; Öffnen, Speichern und Meldungsfenster auch deutsch.

SETUP startet sich nach der Wahl von Englisch selbst neu
(`EXEC_REPLACE`), weil der Kernel die Texte nur beim Laden einsetzt.
Die Gruppen des
Programm-Managers bekommen ihren Namen beim ersten Start und behalten ihn
danach (sie stehen in der INI-Datei); die Autostart-Gruppe findet er unter
beiden Namen.

## GUI.EXE (Stufe 4)

GUI.EXE ist ein NE-Programm mit 16 Segmenten; `mkfx` und `FXR_LANG`
greifen dort nicht. Stattdessen:

- Übersetzungen in `nls/en/gui_QUELLE.po`, Texte in ANSI (Windows-1252).
  `gui_commdlg.po` gilt auch für die Dialogvorlagen `gui/res/commdlg.rc`:
  sie werden als Ganzes ausgetauscht (ein kürzerer Text verschiebt alles
  dahinter), nur die ganze Vorlage darf nicht länger werden.
- `tools/nls.py ne` hängt nach dem Linken je Sprache eine Liste {Segment,
  Stelle, Länge, Bytes} an die Datei; ihre Position steht im MZ-Kopf bei
  34h (`"NL"`, Anzahl, Position).
- `ne_do` (`kernel/neload.c`) liest die Liste der Sprache aus `LANG=` in
  den Zwischenpuffer der Tabellen und setzt die Texte je Segment ein
  (`nls_ne`), bevor es in den Programmbereich wandert. Nach dem Laden ist
  der Puffer wieder frei; Englisch kostet 7,6 KB in der Datei und keinen
  Speicher im laufenden Programm.
- Steht ein Eintrag der .po nicht (mehr) im Programm, bricht der Bau ab.
  Texte, die nur im Zweig für `5.x` stehen (`#else` von `CPU386`), gehören
  daher in die .po von `5.x`.
- Bleiben deutsch: GUI.LOG, Druckernamen (Schlüssel in WIN.INI),
  Länderangaben in `[intl]` (Land ist nicht Sprache).
- `krnl.c` setzt in „Laufwerk ?: …“ den Buchstaben an Stelle 9 ein; das
  `?` muss in jeder Übersetzung dort stehen.

## Kernel (Stufe 5)

- `nls/en/kernel_QUELLE.po`, CP437. `tools/nls.py kernel` füllt nach dem
  Linken die Tabelle `nls_ktab` (`kernel/cfgboot.c`, Größe `NLS_KTAB`,
  heute 3,2 KB von 3,4 KB); sie liegt in IDATA und wird nach dem Start mit
  dem übrigen Startcode frei.
- `preload()` liest `SET LANG=` schon aus der vorgeladenen CONFIG.SYS
  (`boot_lang`), `kmain` setzt die Texte vor der ersten Zeile ein. Beim
  Start von Diskette geht das erst, wenn die CONFIG.SYS gelesen ist: die
  Zeilen davor bleiben deutsch.
- Eine spätere Änderung von `LANG` (Eingabeaufforderung, Systemsteuerung)
  gilt für den Kernel ab dem nächsten Start.
- Texte, in die der Kernel an fester Stelle Werte einträgt („Sitzung ??“,
  „ bei xxxx:xxxx …“), brauchen in der Übersetzung dieselben Stellen; feste
  Längen (`klog(…, 42)`) ebenso.
- Nicht übersetzt: PROCFS, die Meldungen „NE: …“ des Laders.

## Treiber und IFS-Module (Stufe 6)

- `nls/en/drv_QUELLE.po`, CP437; Texte aus gemeinsamen Headern
  (`drvlib.h`, `virtio.h` …) stehen nur einmal, alle .po gelten für alle
  Treiber. `tools/nls.py drv` hängt nach dem Bauen an jede `.SYS`/`.IFS`
  den Sprachteil an (`FXR_LANG` wie bei Programmen, zusammen 15 KB) und
  bricht ab, wenn ein Text in keinem Treiber vorkommt, zu lang ist oder
  zweimal verschieden übersetzt wurde.
- Der Lader setzt sie ein, bevor der Treiber läuft, auch bei DEVLOAD.
  Beim Start gilt `boot_lang` – `SET LANG=` darf in der CONFIG.SYS also
  hinter den `DEVICE=`-Zeilen stehen.
- Treiber mit dem Bauschalter `EXFAT_RW` und fremde Treiber ohne
  Sprachteil laufen unverändert.
- Geprüft: QEMU, 37 Treiber und Module englisch und deutsch geladen
  (mit Karte RTL8139, UHCI samt Maus, SB16, AHCI, sonst die Meldung
  „nicht gefunden“); 86Box 386DX/40 mit 4 MB englisch gestartet (AHA-154xC),
  dazu CIRRUS.SYS und NE2000.SYS. Meldungen für Fehler im Betrieb und
  die übrigen Karten nicht angesehen.

## CONFIG.SYS und CONFIG.TXT (Stufe 7)

- `nls/en/config.sys` ist die englische Vorlage der CONFIG.SYS,
  `nls/en/treiber.def` enthält nur die Erklärungen zu
  `tools/treiber.def`. `tools/mkhw.py` baut daraus `CONFIGEN.SYS`
  (`\DOS\SYSTEM`) und `CONFIGEN.TXT` (`\DOS`), beide auf Diskette 1
  (zusammen 16 KB). Weichen die wirksamen Zeilen der Vorlagen voneinander
  ab, bricht der Bau ab; eine fehlende Erklärung meldet er nur, sie
  bleibt deutsch.
- Neue Zeile in der CONFIG.SYS oder neuer Treiber: beide Dateien unter
  `nls/en/` mit nachziehen.
- SETUP nimmt auf Englisch `CONFIGEN.SYS` als Vorlage und die
  Treiberteile aus `CONFIGEN.TXT` (auch `SETUP /HW`). Beim Aktualisieren
  einer deutschen Installation auf Englisch werden nur die Treiberteile
  englisch, der Rest der eigenen Datei bleibt; CONFIG.NEW ist ganz
  englisch. Die Festplattenabbilder behalten die deutsche CONFIG.SYS.
- Die Tastatur fragt SETUP ab (oben; geprüft in 86Box, P3B-F: Setup-CD
  englisch mit US-Tastatur auf leere Platte). Seit 25.12.2026 richtet sich
  danach bei einer neuen englischen Installation auch das Land
  (`new_country()` in `apps/task_setup.c`): US-Tastatur `COUNTRY=001`,
  britische 044, französische 033 usw., dazu die Angaben in `[intl]` der
  `\DOS\WIN.INI` (`write_intl()`, Tabelle `apps/country.h`), falls es noch
  keine WIN.INI gibt. Mit deutscher Tastatur bleibt 049. Deutsche
  Installationen und Aktualisierungen ändert SETUP nicht. Geprüft in QEMU
  (Setup-CD, englisch mit US-Tastatur, Start von der Platte).
- Geprüft in QEMU: Installation von den sechs Disketten deutsch und
  englisch samt Start von der Platte, CHKDSK und Vergleich aller Dateien,
  Aktualisieren englisch über englisch und englisch über deutsch,
  `SETUP /HW`, Setup-CD englisch.

## Setup-Disketten

Die Sprachteile machten die Disketten 2 bis 5 zu groß; seit 23.12.2026
gibt es Diskette 6 (`HDDOS6`: PROGMAN, GPUPDATE, BACKUP, RESTORE, DIG,
LOGON, KINIT, CURL, DOMJOIN, COREFONT, WHOIS und die Systemklänge).

## 7.0

Die .po-Dateien sind gettext-Format und lassen sich mit den üblichen
Werkzeugen bearbeiten; 7.x kann sie für seine 32-Bit-Programme
weiterverwenden, auch wenn es die Texte dort anders einsetzt.
