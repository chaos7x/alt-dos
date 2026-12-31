Win16-Zubehör aus osFree
========================

Windows-3.1-Zubehörprogramme aus dem osFree-Projekt
(https://github.com/osfree-project), als echte Win16-Programme (NE) für
die Oberfläche von AT-DOS gebaut. Entscheidung des Nutzers vom
21.12.2026 (Empfehlung 1 aus dem osFree-Abgleich). build.sh übersetzt
sie mit Open Watcom ohne dessen Bibliotheken und legt sie auf
Diskette 5 bzw. die Platte nach `\DOS`; der Programm-Manager trägt
Kartei und Paintbrush in „Zubehör“ ein.

**Reversi und Minesweeper sind seit der 5.9 (31.12.2026, wie 6.9) eigene Programme
der Oberfläche** (Entscheidung des Nutzers; auf `main` `docs/GUI-NATIV.md` „Reversi und
Minesweeper als FAPI-Programme“). Von osFree bzw. Wine stammen weiter der
Rechner von Reversi (`apps/othello.c`, BSD-3-Clause), Minesweeper
(`apps/task_winmine.c`, LGPL-2.1-or-later) und dessen Bilder hier in
`winmine/rc/`. Die Win16-Fassungen stehen in der Versionsgeschichte
(5.8).

| Verzeichnis | Programm | Herkunft | Lizenz |
|---|---|---|---|
| `cardfile/` | `CARDFILE.EXE` Kartei („Wincards“) | osFree WIN16, `applications/cardfile`, Stand ef81d0d (18.12.2026) | BSD-3-Clause |
| – (`apps/othello.c`) | `REVERSI.EXE` Reversi | osFree WIN16, `applications/reversi`, Stand ef81d0d | BSD-3-Clause (`LICENSES/`) |
| `winmine/rc/`, `apps/task_winmine.c` | `WINMINE.EXE` Minesweeper (WineMine, J. Thielen) | osFree `minesweeper`, Stand 0c569e5 (24.08.2026), aus Wine | LGPL-2.1-or-later (`COPYING.LIB`) |
| `pbrush/` | `PBRUSH.EXE` Paintbrush („Paint 3.0“) | osFree WIN16, `applications/pbrush`, Stand ef81d0d, aus ReactOS Paint | LGPL-2.1-or-later (`LICENSE`) |

Alle vier Lizenzen vertragen sich mit GPL-2.0-or-later. Die Quellen
sind unverändert übernommen bis auf die Stellen, die im Dateikopf als
„Geändert für AT-DOS“ vermerkt sind:

- `cardfile/main.c`: Zeiger in `LPARAM` und `wsprintf` fern gemacht
  (im kleinen Modell gingen sonst Listeneinträge und der Titel
  verloren), Dateidialog unterscheidet Öffnen, Speichern unter und
  Zusammenführen (vorher lud er in allen drei Fällen und verwarf die
  Karten).
- `pbrush/*` (26.12.2026): `paint.c`, `canvas.c`, `tools.c`, `textedit.c`,
  `file.c`, `clipboard.c`, `pbrush.rc` neu geschrieben – im Original taten
  die Menüs Werkzeuge, Bild, Ansicht und Farbe nichts, Text, Kurve,
  Vieleck und freie Auswahl waren Platzhalter, eingefügte Bilder blieben
  unsichtbar. Menüs deutsch und englisch (`LANG=EN`), Dialoge der COMMDLG,
  Dateien in Streifen (Bilder über 64 KB), Drucken, Rückgängig;
  `palette.c` gibt Pinsel frei. Werkzeugkasten, Farbleiste, Symbole und
  Zeiger sind die von osFree.
- `cardfile/*` (26.12.2026, Betatest der 5.7): deutsche Texte, Dialoge der
  COMMDLG, Fenster passend für 640x480; Klick in die Liste zeigt die
  richtige Karte, Sortierung ohne Groß-/Kleinschreibung, getippter Text
  geht beim Schließen nicht mehr verloren, Zusammenführen ohne
  Endlosschleife, Löschen fragt nach, Strg+N/O/S/F; Dateien im Format von
  Windows 3.1 (schreibt MGC, liest MGC und RRG; Karten mit Bildern oder
  Objekten lehnt sie ab), Datei als Argument.
- Symbole (25.12.2026): Reversi und Kartei hatten keins (die Zeile in
  `reversi.rc` war auskommentiert, `othello.ico` fehlte bei osFree),
  Minesweeper zeigte das Wine-Zahnrad. Alle drei nehmen jetzt eigene
  Zeichnungen aus `tools/mkicons.py` (`REVERSI`, `WINMINE`, `CARDFILE`);
  `rc/winemine.ico` ist entfallen (WINMINE.EXE 84 -> 17 KB).

- 31.12.2026 (Durchsicht): Kartei fragt beim Herunterfahren nach dem
  Speichern, verliert bei Speichermangel keinen Text, sucht auch in
  gerade Getipptem; Paintbrush löscht beim Ausschneiden nur nach
  gelungenem Kopieren und nimmt schnelle Rechtsklicks; beide öffnen
  Dateien mit Leerzeichen im Namen (Befehlszeile in Anführungszeichen)
  und merken sich den ganzen Pfad.

- 31.12.2026 (Durchsicht): Kartei fragt beim Herunterfahren nach dem
  Speichern, verliert bei Speichermangel keinen Text, sucht auch in
  gerade Getipptem; Paintbrush löscht beim Ausschneiden nur nach
  gelungenem Kopieren und nimmt schnelle Rechtsklicks; beide öffnen
  Dateien mit Leerzeichen im Namen (Befehlszeile in Anführungszeichen)
  und merken sich den ganzen Pfad.

Eigener Code (GPL-2.0-or-later): `w16libc.c` (die paar C-Funktionen,
die die Programme brauchen: `malloc` über `LocalAlloc`, `sprintf` über
`wvsprintf`, Zeichenketten, `rand`, `sscanf` für `%lx`) und
`w16math.asm` (`__I4M`/`__U4M`, `__I4D`/`__U4D`).

Nicht übernommen: Charmap (aus ReactOS, Win32/Unicode, bräuchte eine
Portierung), Solitaire (C++ mit der CardLib aus ReactOS). Bekannt: die
Spiele sind englisch; der Mauszeiger von Paintbrush ist laut
Cursor-Datei ein weißes Quadrat mit Stift (so auch unter Windows).

Geprüft in QEMU (Oberfläche, 16 MB): Kartei (Karten anlegen,
sortieren, speichern), Reversi (Züge, Gegenzug), Minesweeper
(Aufdecken, Zeit), Paintbrush (alle Werkzeuge, Drehen, Speichern und
wieder Öffnen in 16 und 256 Farben, Drucken als PostScript; Einfügen auch
in 86Box).
