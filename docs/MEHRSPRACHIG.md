<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Mehrsprachige Programme (ab 6.7)

Ursprünglich für 7.0 gedacht, vom Nutzer am 23.12.2026 in die 6.7
geholt. Deutsch bleibt die Sprache des Projekts und die Vorgabe;
Englisch ist die erste weitere Sprache.

## Für den Benutzer

SETUP fragt am Anfang nach der Sprache (D oder E) und trägt sie ein.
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
  (INI-Schlüssel, Registrierung), nicht übersetzen. Ebenso Fensterklassen,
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
| 4 | GUI.EXE (NE-Format: Dialoge, MessageBox-Knöpfe, Systemmenü) | offen |
| 5 | Kernel (Startmeldungen, Statuszeile, Panik), Treiber, CONFIG.SYS-Texte | offen |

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
und englisch neu, deutsch über eine englische Installation.

SETUP startet sich nach der Wahl von Englisch selbst neu
(`EXEC_REPLACE`), weil der Kernel die Texte nur beim Laden einsetzt.
Knöpfe von Meldungsfenstern (Ja/Nein), Datei-Dialoge und das Systemmenü
kommen aus GUI.EXE und bleiben bis Stufe 4 deutsch. Die Gruppen des
Programm-Managers bekommen ihren Namen beim ersten Start und behalten ihn
danach (sie stehen in der INI-Datei); die Autostart-Gruppe findet er unter
beiden Namen.

## Setup-Disketten

Die Sprachteile machten die Disketten 2 bis 5 zu groß; seit 23.12.2026
gibt es Diskette 6 (`HDDOS6`: PROGMAN, GPUPDATE, BACKUP, RESTORE, DIG,
LOGON, KINIT, CURL, DOMJOIN, COREFONT, WHOIS und die Systemklänge).

## 7.0

Die .po-Dateien sind gettext-Format und lassen sich mit den üblichen
Werkzeugen bearbeiten; 7.x kann sie für seine 32-Bit-Programme
weiterverwenden, auch wenn es die Texte dort anders einsetzt.
