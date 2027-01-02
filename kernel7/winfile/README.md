# WINFILE, der Datei-Manager von Microsoft

Herkunft: <https://github.com/microsoft/winfile>, Fassung `original_plus`
(Datei-Manager aus Windows NT 4.0 mit den ersten Zusätzen), Copyright (c) Microsoft
Corporation, **MIT-Lizenz**, Text in `LICENSES/winfile-MIT.txt`. Übernommen und
geändert für AT-DOS 7.x (Auftrag des Nutzers, 27.12.2026).

Er läuft als Programm der **FAPI32**, ohne Win32-Schicht. Fenster, Menüs, Dialoge und
Listen kommen aus `kernel7/gui/` (Schnittstelle `apps/atgui.h`, dieselbe wie in
der 6.x), Dateien aus `kernel7/fapi/`.

| Datei | |
|---|---|
| `wf*.c`, `winfile.c`, `treectl.c`, `lfn*.c`, `suggest.*`, `tbar.c`, `numfmt.*`, `*.ico`, `*.bmp` | von Microsoft, geändert |
| `wf32.h` | von uns: die Namen, die der Quelltext benutzt, auf `Gui...` und FAPI32 |
| `wfos.c` | von uns: was Windows bei Dateien, Threads und Ziehen anders macht |
| `wfbar.c`, `wfbar.h` | von uns: Werkzeugleiste und Statuszeile (statt COMCTL32) |
| `wfprev.c`, `wfprev.h` | von uns: Vorschaubilder von Filmen |
| `wfres.rc` | Menüs, Dialoge und Texte, deutsch; `mkres.py` macht daraus C |

Geändert: Texte in CP437 statt UTF-16, Zeichnen ohne Umkehren (der Anzeigedienst
kann es nicht), der Teiler zieht mit statt eines Rahmens, Eingaben als Zahlen mit
32 Bit.

Dazugekommen: Datenträger auswerfen (`EjectDrive` in `wfcomman.c`) und Vorschaubilder von Filmen
(`wfprev.c`, von uns), beides 02.01.2027.

Weggelassen, weil es dazu in der 7.x noch nichts gibt: Zuordnen von Endungen,
Erweiterungen (DLLs), Netzlaufwerke verbinden und freigeben, Komprimieren, Rechte,
Diskette kopieren, Drucken, Versionsangaben. Änderungen anderer Programme
zeigt er erst nach `F5`.
