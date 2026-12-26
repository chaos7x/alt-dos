Win16-Zubehör aus osFree
========================

Zwei Windows-3.1-Zubehörprogramme aus dem osFree-Projekt
(https://github.com/osfree-project), als echte Win16-Programme (NE) für
die Oberfläche von AT-DOS gebaut. Entscheidung des Nutzers vom
21.12.2026 (Empfehlung 1 aus dem osFree-Abgleich). build.sh übersetzt
sie mit Open Watcom ohne dessen Bibliotheken und legt sie auf
Diskette 4 bzw. die Platte nach `\DOS`; der Programm-Manager trägt
Kartei in „Zubehör“ und Reversi in „Spiele“ ein. Minesweeper und
Paintbrush gibt es nur auf `main` (Auswahl des Nutzers für 5.7,
22.12.2026).

| Verzeichnis | Programm | Herkunft | Lizenz |
|---|---|---|---|
| `cardfile/` | `CARDFILE.EXE` Kartei („Wincards“) | osFree WIN16, `applications/cardfile`, Stand ef81d0d (18.12.2026) | BSD-3-Clause |
| `reversi/` | `REVERSI.EXE` Reversi | osFree WIN16, `applications/reversi`, Stand ef81d0d | BSD-3-Clause, Bilder CC0-1.0 (`REUSE.toml`) |

Die Lizenzen vertragen sich mit GPL-2.0-or-later. Die Quellen
sind unverändert übernommen bis auf die Stellen, die im Dateikopf als
„Geändert für AT-DOS“ vermerkt sind:

- `cardfile/main.c`: Zeiger in `LPARAM` und `wsprintf` fern gemacht
  (im kleinen Modell gingen sonst Listeneinträge und der Titel
  verloren), Dateidialog unterscheidet Öffnen, Speichern unter und
  Zusammenführen (vorher lud er in allen drei Fällen und verwarf die
  Karten).
- `cardfile/cardfile.rc`, `reversi/reversi.rc`: eigenes Symbol aus
  `tools/mkicons.py` (25.12.2026, wie `main`).
- `reversi/reversi.c`: Höhe `DIVISIONS + 2` statt `+ 3`, die Textzeile war
  oben abgeschnitten (25.12.2026).
- `cardfile/*` (26.12.2026, Betatest der 5.7): deutsche Texte, Dialoge der
  COMMDLG, Fenster passend für 640x480; Klick in die Liste zeigt die
  richtige Karte, Sortierung ohne Groß-/Kleinschreibung, getippter Text
  geht beim Schließen nicht mehr verloren, Zusammenführen ohne
  Endlosschleife, Löschen fragt nach, Strg+N/O/S/F; Dateien im Format von
  Windows 3.1 (schreibt MGC, liest MGC und RRG; Karten mit Bildern oder
  Objekten lehnt sie ab), Datei als Argument; nach „Karte hinzufügen“ und
  den Pfeilen landet getippter Text auf der Karte (`WM_SETFOCUS`).

Eigener Code (GPL-2.0-or-later): `w16libc.c` (die paar C-Funktionen,
die die Programme brauchen: `malloc` über `LocalAlloc`, `sprintf` über
`wvsprintf`, Zeichenketten, `rand`, `sscanf` für `%lx`) und
`w16math.asm` (`__I4M`/`__U4M`).

Bekannt: Reversi ist englisch.

Geprüft auf 5.x in 86Box (mr286, 16 MB): Kartei (anlegen, sortieren,
suchen, ändern, speichern, RRG und MGC öffnen, auch per Doppelklick),
Reversi (Zug).
