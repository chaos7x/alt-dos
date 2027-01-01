<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Optimierungsliste (Schritt 2 des Fahrplans)

Stand 22.12.2026 (erledigt: A1–A8, B1, B7–B15, C1, C4, D2, D3;
zurückgestellt: C2, C3, C5). Auftrag des Nutzers (13.12.2026, freigegeben mit dem
Fahrplan am 15.12.2026): erst eine Liste konkreter Stellen im C-Code,
dann abarbeiten. **Stabilität geht vor Tempo** – keine riskanten
Schalter oder Kniffe, C vor Assembler, jede Optimierung mit Testreihe
(`docs/WIN16-TEST.md`) und, wo Hardware oder Zeitverhalten mitspielt,
in 86Box geprüft. Messgrößen: 386SX/386DX mit 2–4 MB (Alltag), P3B-F
mit 256 MB; Vergleiche gegen Windows 3.1 mit gleichem RAM und gleichem
Platten-Cache.

Was schon erledigt ist, steht in den Fachdokumenten (`docs/GUI-NATIV.md`
„Tempo gegen Windows 3.1“, „Direkt in den Bildspeicher“; `docs/SPEICHER.md`
seitenweise Auslagerung, Laden bei Bedarf, Code verwerfen). Diese Liste
nennt nur, was offen ist. Spalte **5.x**: lohnt den Rückport.

## A. Speicher und Auslagerung (PowerPoint: ~7 s von 17,7 s)

| # | Stelle | Befund | Vorschlag | Risiko | 5.x |
|---|---|---|---|---|---|
| A1 | `kernel/segpg.c` `sa_in`/`sa_out` | Nach dem Zurückholen gibt `sa_in` den Platz in der Auslagerungsdatei sofort frei (`swap_run_free`); wird dieselbe Seite wieder kalt, schreibt `sa_out` sie neu – auch wenn sie seither nur gelesen wurde (Code von GUI.EXE, Tabellen, Schriften). | **Platz behalten** (wie Windows/OS/2): Tabelle Rahmen -> Platz (2 Byte je physischer Seite, `kseg_alloc`, 4 MB = 2 KB). `sa_out` schreibt nicht, wenn das Dirty-Bit der PTE (Bit 6) aus ist und der Platz noch gilt. Plätze werden frei, wenn die Seite beschrieben/freigegeben wird oder die Datei voll ist. | **Erledigt** (15.12.2026, `docs/SPEICHER.md`): SWPTEST 38 % weniger Schreibaufträge, PowerPoint ~1 MB weniger geschrieben; QEMU und 86Box 386DX/40 4 MB fehlerfrei. | nein (5.x lagert Segmente aus) |
| A2 | `sa_out`/`swap_run_alloc(1)` | Jede Seite bekommt einen einzelnen Platz irgendwo in der Datei; Zurückholen liest Seite für Seite (`swap_page_io(…, 1)`), je eine Umdrehung Wartezeit auf der 5400er-Platte. | Nachbarseiten desselben 64-KB-Platzes zusammen auslagern (Lauf in der Datei), beim Fehler den Lauf auf einmal lesen (Vorauslesen bis 4 Seiten, nur wenn sie im selben Lauf liegen). **Erledigt (16.12.2026, `docs/SPEICHER.md` „Läufe statt Einzelseiten“):** `sa_out` nimmt bis 4 Folgeseiten desselben Platzes mit, die die Uhr gleich auch nähme, in aufeinanderfolgende Plätze, ein Auftrag (`swap_run_io`, `sw_buf` 16 KB); `sa_in` liest Folgeseiten aus Folgeplätzen mit, nur in freie Seiten, ohne Zugriffsbit und mit behaltenem Platz (A1). Zähler in `P:\MEMINFO`. QEMU 4 MB: SWPTEST zweimal gleichzeitig fehlerfrei, 3.420 Seiten in 1.027 Leseaufträgen; PowerPoint 392 Seiten in 189 Schreibaufträgen. 86Box 386DX/40 4 MB AHA-154x: SWPTEST zweimal fehlerfrei, Leseaufträge -71 %, Schreibaufträge -28 %; PowerPoint 47 Folien ohne Fehler, Folie 3,7 -> 3,5 s. Nachtrag (Freigabetest 6.6): Vorauslesen erst ab 3 MB RAM, mit 2 MB fehlte der GUI sonst Kernelspeicher (`docs/SPEICHER.md`). | mittel | nein |
| A3 | GUI.EXE selbst | GUI.EXE (924 KB, davon ~800 KB Code in 12 Segmenten) lädt der Kernel-NE-Lader; ihr Code ging wie Daten in die Auslagerungsdatei. Office-Code wird dagegen verworfen (`SEG_DISCARD`). | **Erledigt (16.12.2026):** `gx_discard` in `gui/w16ldr.c` meldet nach dem Start die Codesegmente 3–8 der GUI.EXE (gdi, GDI2, user, Menü/Edit/Dialoge, OLE/Registrierung/INI/MDI/MCI, Systemsteuerung/TrueType, zusammen ~340 KB) mit `SEG_DISCARD` als verwerfbar. Fehlt eines, kommt das #NP wie bei Office-Segmenten über `np_entry` zu `np_load`, das für diese Selektoren `gx_reload` ruft: Pfad über `DosGetModName` mit Kennung 0 (neu, Kernel), Segment aus der Datei lesen, interne Relokationen wie der Kernel-Lader anwenden, wieder Code und wieder verwerfbar. Nicht verworfen: Segment 2 (Start, `np_load` selbst und alles auf dem Weg dorthin) und die `GXFLAGS`-Segmente 9–13 (mit `-zc` liegen Zeichenketten im Code, die der Kernel bei FAPI-Aufrufen direkt liest). Der Kernel prüft Zeiger aus Ring 3 (`user_ok`) jetzt auch auf P=1 – ein nicht geladenes Segment ergibt einen Fehler statt #NP im Kernel. Gemessen: QEMU, 4 MB, PowerPoint gestartet – Auslagerungsschreibaufträge 409 -> 303 (-26 %), Zurücklesen 149 -> 126, verworfene Seiten 7 -> 55; Prüfbau verglich jedes der 6 Segmente nach `gx_reload` mit dem geladenen (gleich). Testreihe RUNALL unverändert. 86Box 386DX/40 4 MB: 47 Folien ohne Fehler, Folie 3,7 s wie vorher (Dialog 1,4 -> 0,9 s) – auf 4 MB bremst jetzt der Rest. | mittel–hoch | ja (5.x verwirft Code schon; `gx_*` + Kennung 0 mitnehmen) |
| A4 | Speicherbedarf GUI/Win16 | Messung 16.12.2026, 4 MB, PowerPoint 4.0 nach dem Start. **Windows 3.11** (Standard-Modus, ohne SMARTDRV, gleiche MS-OLE-DLLs): frei 2.838 KB nach dem Programm-Manager, 2.334 KB mit PowerPoint – PowerPoint kostet dort ~500 KB, weil Windows verwerfbare Segmente als frei zählt. **AT-DOS** (QEMU, `MEM /C`): GUI.EXE 2.677 KB (Code 1.452 KB samt Win16-Modulen, Daten 1.225 KB), Auslagerungsdatei ~800 KB belegt. Aufschlüsselung der GUI-Daten nach Aufrufstelle (Messbau, nicht auf main): 2.251 KB in 213 Segmenten sind Win16-Module (Office-Code verwerfbar); die großen eigenen Puffer (TrueType 5×64 KB, Listenfelder 3×0xFF00, INI 63 KB) belegen nur berührte Seiten (`DosAllocSeg` lädt Seiten erst beim Zugriff) – dort ist nichts zu holen. Der eigentliche Unterschied zu Windows ist der GUI-Code (~800 KB), der ausgelagert statt verworfen wird -> **A3**. Erledigt: (1) REGSRV.EXE hielt 128 KB Zeilen-/Datenpuffer, die nur beim Laden und Importieren gebraucht werden – `bufs_get`/`bufs_put` in `apps/task_regsrv.c`, REGSRV 343 -> 216 KB (QEMU: REGEDIT /S zweimal, REG QUERY zeigt alle Werte). (2) Kernel-Tabellen erst bei Bedarf: die Modultabelle des NE-Laders (60 KB, `ne_tab` in `kernel/neload.c`) entsteht erst mit der ersten DLL – GUI.EXE braucht keine –, die Puffer der Named Pipes (4 KB je Instanz, `np_bs` in `kernel/npipe.c`) erst mit der Instanz statt alle 8 beim ersten `DosMakeNmPipe` (Tabelle 2,3 KB statt 35 KB); Kernel-Tabellen mit laufender GUI und PowerPoint 664 -> 576 KB (QEMU; DLL laden/rufen/freigeben zweimal, NPTEST 31× OK, REG QUERY, PowerPoint startet; 86Box 386DX/40 4 MB dieselben Schritte). `far_copy` beim Nachladen (vor B9 1.159 Stichproben) nutzt schon `REP MOVSD`; nach B9 283 – der Rest hängt an der Häufigkeit des Nachladens, also an A3/A4, nicht am Kopieren. | Weiter: A3 (GUI-Code verwerfen statt auslagern). | keins | ja |
| A5 | `gui/gdi.c` Symbol-Cache `icc_get` | 46 KB fest, auch auf 2–4 MB. | **Erledigt** (16.12.2026): beim ersten Symbol nach `GetFreeMemInfo` – unter 6 MB 8 statt 24 Einträge (15 statt 46 KB). QEMU 4 MB: Programm-Manager mit 9 Symbolen, Fensterwechsel zeichnet alle richtig (Ring läuft über). | niedrig | ja |
| A6 | Kernel-Tabellen (MEM) | Aufschlüsselung 18.12.2026 (P:\KSEG, QEMU, Diskettenstart ohne PROCFS-Puffer): 256 MB 424 KB, 4 MB ~165 KB, 2 MB ~150 KB. Mit dem RAM wächst nur die Verwaltung des Platten-Cache (14 Byte je 2-KB-Block für die Höchstgröße RAM/2, bis 32 MB: bei 256 MB 228 KB, auch wenn der Cache erst 1 MB groß war). Fest: CD-Vorauslesepuffer 32 KB (schon bei der Laufwerkssuche ohne Medium angelegt), Zwischenablage 16 KB (mit der ersten Sitzung), Pfade/Kernelprotokoll 24 KB, Dateitabelle und Namensgedächtnis je 12–36 KB, Disketten-Spurpuffer 12 KB. | **Erledigt** (18.12.2026, Freigabe des Nutzers): (1) Cache-Einträge segmentweise (je 4096 = 8 MB Cache) erst, wenn der Cache wächst (`bc_seg_add`, `bc_nmax` in `kernel/kernel.c`; Start nur für die Mindestgröße, `bc_regrow` legt das nächste an, solange die Reserve frei bleibt). (2) CD-Puffer erst nach dem ersten gelesenen Block, unter 4 MB 16 KB (`kernel/cdra.c`). (3) Zwischenablage beim ersten Kopieren (Markierung oder ClipPut, `kernel/vio.c`). Kernel und Tabellen nach dem Start: 256 MB 792 -> 576 KB, 4 MB 528 -> 480 KB, 2 MB 520 -> 472 KB (QEMU, mit PROCFS). Geprüft in QEMU (256 MB von Platte: CD kopieren und vergleichen, Cache wächst über 8 MB ins zweite Segment, `fsck.fat` sauber) und 86Box (386DX/40 4 MB und 386SX/40 2 MB mit AHA-154xC: Kopieren CD -> Platte -> Platte; das CD am Adaptec liest ohne Vorauslesen, den 16-KB-Puffer unter 4 MB zeigt QEMU mit IDE-CD, FC gleich, CHKDSK, `fsck.fat` sauber). | keins | ja |
| A7 | Kernel-Tabellen, zweite Runde | Nach A6 bei 2 MB (von Platte, QEMU): Kernel 348 KB, Kernel-Tabellen ~120 KB ohne PROCFS-Puffer. Davon fest beim Start: SUBST/JOIN-Pfade 14,6 KB (56 × 261 Byte) mit dem Kernelprotokoll in einem Segment (22,8 KB, 6 Seiten), Puffer der anonymen Pipes 8 KB – beides brauchen viele Rechner nie. | **Erledigt** (21.12.2026, Nutzer: „Sparen beim Kernel für 6.x noch entscheidend“): Pfade in eigenem Segment `pt_sel`, erst beim ersten SUBST/JOIN bzw. verdeckten Platz (`pt_get`; `SET PROCFS=C:\PROC` und `MOUNT=` legen es beim Start an), Protokoll allein in `subst_sel` (`KLOG_OFF` 0); Pipe-Puffer mit der ersten Pipe (`FAPI_PIPE`). Nach dem Start 24 KB weniger (2 und 4 MB). Geprüft in QEMU (2/4 MB: Pipe, SUBST, JOIN mit CD, PROCFS als Ordner, DMESG) und 86Box (386DX/40 4 MB, 386SX/40 2 MB, AHA-154xC: dieselben Schritte, FC gleich, `fsck.fat` sauber). | keins | ja |
| A8 | DOS-Box-Code erst mit der ersten Box | KTEXT3 (`v86.c`, 64 KB) lag fest im Speicher, auch wenn nie eine Box läuft – bei 2–4 MB ein großer Posten. | **Erledigt** (21.12.2026, Konzept `docs/BOXCODE-BEDARF.md`, Nutzer: „Freigeben macht bei knappem RAM Sinn“, Schalter in der CONFIG.SYS gewünscht): `kernel/boxcode.c`, unter 16 MB mit Auslagerungsdatei. MEM „Kernel und Kernel-Tabellen“ ohne Box 56 KB weniger (4 MB QEMU 476 -> 420 KB, 86Box 2 MB 404 KB), ebenso viel mehr konventioneller Speicher frei (KTEXT3 liegt unter 640 KB). Geprüft in QEMU (2/4 MB: Box, Abgeben nach 30 s, Box neu, `BOXCODE=RESIDENT`; Win16-Testreihe mit 8 MB wie bisher) und 86Box (386DX/40 4 MB, 386SX/40 2 MB, AHA-154xC: COMMAND.COM-Box, Abgeben, zwei Boxen, FC gleich, `fsck.fat` sauber). Seit 27.12.2026 (6.8) eigene Datei `BOXCODE.BIN`: `ATDOS.SYS` 376 -> 278 KB, gilt auch ab 16 MB (32 MB: 102 KB weniger ohne Box), kein Platz mehr in der Auslagerungsdatei. | keins | nein (5.x hat keine Boxen) |
| A9 | Schattenbild der GUI ab 256 Farben (`gui/gdi.c` `s8_alloc`) | Messung 22.12.2026 (QEMU 32 MB, nur Programm-Manager): GUI.EXE 640×480×16 Farben 1,4 MB (direkt auf die Karte, kein Schattenbild), 800×600 High Color 2,3 MB, 1024×768 True Color 4,48 MB – davon 3 MB Schattenbild (Breite × Höhe × Byte je Punkt), 0,67 MB Code, ~0,8 MB Daten (davon ~220 KB nur reserviert). Der Nutzer sah 4,5 MB im Task-Manager (486 DX4/100, 32 MB); der zählt wie MEM /C die Segmentgrößen. | **Vorgemerkt für 6.7** (Karte 22.12.2026, „Vormerken und erst messen“, `docs/FAHRPLAN.md`): ab 256 Farben ohne Schattenbild direkt auf die Karte zeichnen wie bei 16 Farben, zuerst nur mit Beschleuniger (MGA, W32, Cirrus); vorher Tempo messen (Lesen aus dem Bildspeicher), gebaut wird nur, wenn es stimmt. Hängt mit der schnelleren Videoausgabe 6.7/5.7 zusammen (`docs/MULTIMEDIA.md`). Kleiner Nebenvorschlag: Systemsteuerung „Anzeige“ bietet bei wenig RAM keine großen Modi mit vielen Farben an. | mittel–hoch | **entschieden 22.12.2026: Schattenbild bleibt**, Nebenvorschlag umgesetzt (6.7 und 5.7, Abschnitt „A9: Messung“) |
| A10 | `kernel/segpg.c` `sa_idle` | Ausgelagert wurde erst, wenn keine Seite mehr frei war; der Anforderer wartete auf das Schreiben. | Im Leerlauf auf Vorrat schreiben (Vorbild NT). **Erledigt** (23.12.2026, nur 6.7, `docs/SPEICHER.md` „Auslagern auf Vorrat“), Messung unten. | mittel | nein (5.x lagert Segmente aus) |

### A9: Messung (22.12.2026)

86Box, 6.7 mit der schnelleren Videoausgabe. 386DX/40, 640×480 mit
256 Farben, ET4000/W32i und Cirrus GD5434; P3B-F (PII/233) mit
Millennium, 1024×768 True Color. Je 320 KB, Verhältnis zum Hauptspeicher:

| Zugriff | W32i | GD5434 | Millennium |
|---|---|---|---|
| Block schreiben | 4,4× (95 statt 21 ms) | 3,5× | 1,4× |
| Block lesen | 10,6× (226 ms) | 8,4× | 11× |
| Byte einzeln schreiben | 2,1× | 1,8× | 4,2× |
| lesen, verknüpfen (XOR), schreiben | 4,0× | 3,4× | 42× |

Was das Schattenbild an Zeit kostet, zeigt ein Lauf ohne die Ausgabe auf
die Karte (18 Messungen mit `TEMPO`: Fenster, Dialoge, Text, Rollen,
Linien, BitBlt, Listen, Tippen): 12,3 statt 10,9 s (W32i), 12,1 statt
10,9 s (GD5434), 2,31 statt 2,09 s (Millennium) – die Kopie auf die Karte
macht nur **rund 10 %** aus.

Ohne Schattenbild fiele diese Kopie weg, dafür ginge jedes Zeichnen
selbst auf die Karte (2- bis 4-mal so teuer je Zugriff, Überzeichnetes
mehrfach), und alles, was liest – XOR, Rasteroperationen, Bildschirm in
eine Bitmap, transparente Teile –, würde 4- bis 42-mal so teuer.
Ein Tempogewinn ist also nicht zu erwarten, bestenfalls Gleichstand.
Gewonnen wäre nur Speicher: 300 KB bei 640×480 mit 256 Farben, 3 MB bei
1024×768 True Color. Dagegen steht ein Umbau aller Zeichenroutinen (Bänke
von 64 KB auf W32/Cirrus, Sitzungswechsel ohne gesichertes Bild).
**Empfehlung: nicht bauen**; bei knappem RAM lieber keine großen Modi mit
vielen Farben anbieten (Nebenvorschlag in A9). Die Zahlen sind
Emulatorwerte, die Wartezeiten der echten Karten können abweichen.

**Entscheidung des Nutzers (22.12.2026): „Behalten, große Modi
begrenzen“.** Das Schattenbild bleibt; die Systemsteuerung bietet nur
noch Modi an, deren Schattenbild höchstens ein Achtel des
Arbeitsspeichers belegt (6.7 und 5.7, `docs/GUI-NATIV.md` „Anzeige“).

### A10: Messung (23.12.2026)

86Box, AHA-154x, gleicher Stand mit und ohne `sa_idle`:

| Test | ohne | mit | |
|---|---|---|---|
| Speichertest 386DX/40, 4 MB (6 Gruppen zu 512 KB reihum beschreiben, 4 s Pause) | 5,76 s, höchstens 0,59 s | 4,56 s, höchstens 0,50 s | -21 % |
| Speichertest 386SX/40, 2 MB (5 Gruppen zu 384 KB, 3 s Pause) | 4,82 s, höchstens 0,64 s | 3,24 s, höchstens 0,44 s | -33 % |
| Oberfläche 386SX/40, 2 MB: zwischen 6 Programmen wechseln (vier Laufpaare, Summe) | 52,4 s | 46,4 s | -11 % (je Paar -3 bis -21 %) |
| Oberfläche 386SX/40, 2 MB: 6 Programme starten (vier Laufpaare, Summe) | 57,3 s | 57,7 s | kein Unterschied |
| Oberfläche 386DX/40, 4 MB: Programmwechsel | – | – | keine klare Aussage |

Der Gewinn kommt also beim Umschalten mit Pausen, nicht beim Starten von
Programmen (dort wird vor allem gelesen). Bei 4 MB blieb in zwei von vier
Läufen der Taschenrechner aus, bei 2 MB der Editor, mit und ohne
`sa_idle` – Ursache gefunden und behoben (23.12.2026,
`docs/SPEICHER.md` „Programme bei vollem Speicher“).

## B. Rechenzeit der Win16-Schicht (PowerPoint: ~10 s)

| # | Stelle | Befund | Vorschlag | Risiko | 5.x |
|---|---|---|---|---|---|
| B1 | Profil | **Erledigt** (16.12.2026): `SET PROFILE=ON` + `SET PROCFS=P:` (Ring `P:\PROFILE`, 100 Hz, 163 s), Auswertung `tools/profsym.py`; statische Funktionen über `wcc -d1` + `wdis -s`. 86Box 386DX/40 4 MB, PowerPoint 4.0 legt in Schleife neue Folien an: von 6.825 belegten Stichproben 2.980 im Bitblt-Kern (`blt_i` 988, `fast_row` 935, `rowput` 609, Stauchen 256, `ropb` 113), dann `gfx_fill` 693, `gdi_patbits` 308, `gdi_save` 255, `clip_window` 221, `sys_bitmap` 185, `__U4M` 144. Berichtigt (16.12.2026): diese zweite Reihe war nach der Map ausgewertet, statische Funktionen fielen der davorliegenden öffentlichen zu (`gfx_fill` = Zeichenausgabe `glyph`/`dglyph`/`bits_draw`, selbst ~0). Seither werten wir mit allen Quellen über `wcc -d1` + `wdis` aus (je Map-Segment k Selektor (k+1)·8+7); danach lag das Auflösen der Importe vorn, siehe B9. Der allgemeine Weg von `blt_i` lief für SRCPAINT (EEh) mit 16 Farben je Bildpunkt (`rowget`/`ropb`/`rowput`). | – | – |
| B7 | `gui/gdi.c` `blt_i`: BitBlt mit zwei Operanden in 16 Farben | Siehe B1: Rasteroperationen mit Quelle und Ziel (SRCPAINT, SRCAND, SRCINVERT, MERGEPAINT …) gingen Bildpunkt für Bildpunkt, nur reines Kopieren hatte den Ebenenweg `fast_row`. | **Erledigt** (16.12.2026): `fast_row78` – Ebene für Ebene byteweise (8 Bildpunkte), Quelle/Ziel/Muster vorher und Ergebnis nachher über die 7/8-Vertauschung (`m78`, wie `w78` je Bildpunkt), Rasteroperation je Byte (`rop8`, häufige direkt, sonst `ropb`). Nur ungestreckt, 4 Ebenen (Quelle 4 oder 1 Ebene), Zeilen bis 84 Byte, sonst der alte Weg. R_GDI in QEMU gleich wie vorher (37 ungeklärt wie zuvor, meist Ellipsen und Nullstift). 86Box 386DX/40 4 MB PowerPoint, gleiche Folienzahl je Fenster: Bitblt-Kern 2.980 -> 1.255 Stichproben (`blt_i`+`rowput`+`rowget` 1.662 -> `fast_row78`+`m78`+`rop8`+`blt_i` 302). | niedrig | ja |
| B8 | `gui/gdi.c` `fast_row`/`fast_row78`: Quellzeile ausrichten | Nach B7 größter Posten: die Schleife, die die Quellzeile auf das Bytegitter des Ziels schiebt – mit Bereichsprüfung je Byte; Symbole liegen ab ihrem Ursprung an beliebiger Stelle (Anfang links außerhalb der Zeile), so lief fast alles über den geprüften Weg. | **Erledigt** (16.12.2026): `src_align` – nur die Randbytes mit Prüfung, die Mitte ohne, ausgerichtet am Stück (`fmemcpy`), verschoben über ein 16-Bit-Wort (16 statt ~28 Befehle je Byte). 2 Mio. Zufallsfälle gegen die alte Schleife gleich (gcc), R_GDI 16 und 256 Farben gleich. 86Box 386DX/40 4 MB PowerPoint: Ausrichten 492 -> 272 Stichproben, Bitblt-Kern 1.670 -> 1.227. | niedrig | ja |
| B9 | `gui/exports.c` `exp_find`/`exp_builtin`, `gui/main.c` `fstricmp`: Importe beim Laden eines Segments | Nach B7/B8 mit vollständigen Symbolen: PowerPoint lädt verworfene Codesegmente immer wieder nach; jeder Verweis darin suchte den Modulnamen über alle 27 eingebauten Module (`fstricmp` mit Aufruf von `up` je Zeichen) und die Ordinalzahl linear in der Exporttabelle, die `tools/mkexp.py` dazu noch mehrfach enthielt (Prototyp und Definition gezählt, 2.305 statt 1.638 Einträge). Zusammen 1.036 von 16.380 Stichproben (6,3 %), dreimal so viel wie das eigentliche Eintragen (`patch_chain`). | **Erledigt** (16.12.2026): `exp_builtin` merkt sich das letzte Modul (bis `exp_rescan`), `exp_find` sucht binär (Tabellen sortiert, Länge in `modtab`), OLE-Daten nur für die vier OLE-Module, `fstricmp` vergleicht gleiche Zeichen ohne Umwandlung, `mkexp.py` trägt jede Funktion einmal ein. Testreihe Win16 in QEMU unverändert (nur die bekannten Pixelreste R_GDI 37, R_MF 4). 86Box 386DX/40 4 MB PowerPoint: Lader 1.036 -> 26 Stichproben; im ruhigen Abschnitt (Folie 15–24) je Folie ~6,4 -> ~5,4 s (je ein Lauf, Streuung ~0,5 s), die Phasen mit ~10 s je Folie traten nicht mehr auf. | niedrig | ja |
| B10 | `gui/user.c` `clip_window`/`inval_kids`: Clipping und Ungültigmachen | Nach B9 nächster Posten (440 von 16.380 Stichproben): beide laufen je Aufruf über alle 96 Plätze von `ww[]` und lasen Eltern, Rang und Rechteck des Bezugsfensters bei jedem Platz neu über den fernen Zeiger; `inval_kids` rechnete den eigenen Griff `HW(w - ww)` je Kind neu (Division durch die Strukturgröße). | **Erledigt** (16.12.2026): Griff, Eltern, Rang und Rechteck einmal je Ebene in lokale Werte, billige Prüfungen (belegt, Eltern, Rang) zuerst, die Schleifen nur bis `ww_top` (höchster je belegter Platz + 1, wächst nur; CreateWindow vergibt den ersten freien). Testreihe Win16 in QEMU unverändert (Pixelreste R_GDI 37, R_MF 4). 86Box 386DX/40 4 MB PowerPoint: 440 -> 277 Stichproben (`clip_window` 252 -> 170, `inval_kids` 187 -> 107); Folienzeiten liegen an der Messgrenze des Skripts. | niedrig | ja |
| B11 | `gui/gdi.c` `pat_core`: Musterfüllung mit 16 Farben | Nach B10 (310 Stichproben mit `ropb`): je Byte und Ebene ein Fernaufruf `ropb` (Minterm-Schleife), auch volle Bytes wurden gelesen – im Bildspeicher teuer. | **Erledigt** (16.12.2026): Rasteroperation ohne Quelle je Zeile auf zwei Bytes vorgerechnet (Ergebnis für Ziel-Bit 0 und 1, S = 0, wie `ropb`; für alle 256 ROPs und alle Muster-/Zielwerte gegen `ropb` geprüft), volle Bytes ohne Lesen, wenn das Ergebnis nicht vom Ziel abhängt (PATCOPY …). R_GDI, R_MF, R_PAL, R_TXT in QEMU byte-gleich. 86Box 386DX/40 4 MB PowerPoint: `pat_core`+`ropb` 310 -> 233 Stichproben; der Rest sind Lese-/Schreibzugriffe auf den Bildspeicher. | niedrig | ja |
| B12 | `gui/gdi.c` StretchDIBits/SetDIBitsToDevice 1:1 in 16 Farben (Filme) | 86Box 386DX/40 (`MMTEST T`, 18.12.2026): 160×120 1:1 mit 8 Bit 187 ms, mit 24 Bit 664 ms (vor dem 24-Bit-Weg in `dib_rowfast` mehr). Jeder Aufruf legt eine Bitmap an, füllt sie und kopiert sie per StretchBlt; AVI (Cinepak, MS Video 1 16 Bit) schafft so ~5 Bilder/s. | **Erledigt 22.12.2026** (6.7 und 5.7), auch für 256 Farben, High und True Color und mit Vergrößern: `gdi_video`/`vid_dib` schreiben ohne Bitmap, die Karte verdoppelt gleiche Zeilen. 386DX/40 160×120 504 -> 11 ms, 286/25 2300 -> 109 ms je Bild; `docs/MULTIMEDIA.md` „Schnellere Ausgabe“. | mittel | erledigt |
| B13 | Zeichnen und Hauptschleife der GUI (`gui/gdi.c`, `ttf.c`, `gsrv.c`), Rückweg von 5.x | Der Nutzer fand 5.6 auf dem 286 zäher als Windows 3.1; dieselben Schleifen stehen in 6.x. Text und Bitmaps mit 256 Farben gingen Punkt für Punkt, Text mit 16 Farben Zeichen für Zeichen auf die Karte, `srv_idle` wartete auch neben einem laufenden Programm bis 10 ms. | **Erledigt** (22.12.2026, 6.7): `text_run`/`tx_*` (16 Farben: Zeile erst im Speicher), `g8_tab` (256 Farben: vier Punkte je Tabellenzugriff), `fast_row` am Stück, Bildschirm nach Bildschirm immer über `gdi_move` (`shlrow` für den verschobenen Weg), `fline` für dünne Linien, `bits_draw`, Kanten in `fill`, `srv_idle(ran)`. Behoben: BitBlt auf dem Bildschirm nach rechts in sich selbst verschmierte ab 256 Farben die Zeile. 86Box 386DX/40 4 MB, ET4000/W32i, 256 Farben: Fenster neu zeichnen 212 -> 91 ms, Textzeile 22 -> 7,6 ms, Bitmap 300×200 510 -> 9 ms, Fenster öffnen 361 -> 239 ms, PeekMessage 10,6 -> 0,8 ms. RUNALL 16/256 Farben unverändert, Bildvergleich punktgleich bis auf den behobenen Fehler. Kernel unverändert (`far_copy` ist dort schon `REP MOVSD`). | niedrig | **auf 5.x** (d189aaa4) |
| B14 | Zeichnen, zweite Runde (`gui/edit.c`, `gdi.c`, `gcrt.asm`, `ttf.c`), Rückweg von 5.x | Textfelder zeichneten Zeichen für Zeichen und beim Tippen das ganze Feld; TrueType suchte je Zeile alle Kanten ab; Bitmaps mit 16 Farben gingen über einen Zwischenspeicher; `GetWinFlags` ließ das BIOS-ROM nach Texten absuchen. | **Erledigt** (22.12.2026, 6.7): `ed_run`, nur die Zeile der Schreibmarke neu, `g8_rows`, `bd_col`, `shlrow` wortweise, `blt_card`, Kantenlisten `cross`/`hits`, DosSysInfo CX = 1 ohne BIOS-Texte. Behoben: Textfelder zeigten rechts der 96. Spalte nichts. 86Box 386DX/40 4 MB, 256 Farben: Zeichen im Textfeld 37 -> 9,4 ms, NOTEPAD starten 1.001 -> 702 ms, TrueType neue Größe 407 -> 355 ms, Textzeile 7,6 -> 6,5 ms; 16 Farben: Bitmap 300×200 80 -> 35 ms, TrueType-Zeile 10 -> 6,9 ms, Zeichen im Textfeld 18 -> 5,7 ms. RUNALL 16/256 Farben unverändert, Bildvergleich punktgleich. Clusterkette und Speichersuche von 5.x nicht übernommen (dort anderer Code, nicht untersucht). | niedrig | **auf 5.x** (564b440e) |
| B15 | Programmstart und TrueType, dritte Runde (`gui/user2.c`, `ttf.c`, `ttint.c`, `main.c`), Rückweg von 5.x | `LoadString` öffnete je Text die Programmdatei neu (NOTEPAD über 40-mal beim Start), Schriftdateien wurden in 2- und 12-Byte-Stücken gelesen, GUI.LOG je Zeilenstück geöffnet, der Hinting-Interpreter las seinen Zustand fern. | **Erledigt** (22.12.2026, 6.7): letzter Textblock bleibt (`ls_drop` beim Entladen des Moduls), 512-Byte-Abschnitt in `f_rd`, `lput` zeilenweise, `struct tih` nah, `quad` mit 16-Bit-Gewichten. 86Box 386DX/40 4 MB: 256 Farben NOTEPAD starten 702 -> 565 ms, WRITE 1.611 -> 1.421 ms, CALC 961 -> 631 ms, TrueType neue Größe 355 -> 273 ms; 16 Farben NOTEPAD 555 -> 414 ms, CALC 827 -> 497 ms, TrueType 342 -> 258 ms. RUNALL 16/256 Farben unverändert, Bildvergleich TrueType punktgleich. Belegungs- und Verzeichnissuche von 5.x nicht übernommen (dort anderer Code). | niedrig | **auf 5.x** (bb0886d4) |
| B16 | Programmstart, runde Flächen und TrueType, vierte Runde (`gui/w16ldr.c`, `user2.c`, `reg.c`, `edit.c`, `gdi.c`, `ttf.c`, `ttint.c`), Rückweg von 5.x | Jede Ressource öffnete die Programmdatei neu (NOTEPAD 16-mal), jedes `GetProfile*` lief zur Registry, Textfelder füllten ihren Grund doppelt, `RoundRect` füllte zeilenweise, `gdi_dirty` rechnete für jede Zeile die Liste durch, 32-Bit-Schieben im Hinting. | **Erledigt** (22.12.2026, 6.7): Ressourcendatei bleibt offen (`rh_drop`), vier Textblöcke, letzter Registry-Schlüssel gemerkt (`reg_drop`), Grund nur einmal, `shp_draw` füllt den geraden Teil am Stück, `gdi_dirty` mit Vorprüfung, 1-/4-Bit-Bilder byteweise, `mulfix`/`dot14`. 86Box 386DX/40 4 MB: 256 Farben NOTEPAD starten 565 -> 461 ms, WRITE 1.421 -> 1.328 ms, CALC 631 -> 461 ms, TrueType neue Größe 273 -> 237 ms; 16 Farben NOTEPAD 414 -> 302 ms, WRITE 1.274 -> 1.175 ms, CALC 497 -> 407 ms, TrueType 258 -> 222 ms. RUNALL 16/256 Farben unverändert, Bildvergleiche punktgleich. Der Umbau von `try_range`/`ldt_free` bleibt auf 5.x (dort anderer Code). | niedrig | **auf 5.x** (c86c4f81) |
| B17 | Programmstart mit 256 Farben und High Color, zweiter Start (`gui/gdi.c`, `edit.c`, `main.c`, Kernel `bc_late`/`others_ready`) | Flächen ab 8 Bit je Punkt liefen Zeile für Zeile über `span`, `blit8` rechnete je Zeile Adresse und Bank neu, ein Textfeld zeichnete sich beim Fokuswechsel ganz neu, `rgb2c` schob 32 Bit (auf dem 286 eine Schleife je Bit). Der zweite Start fiel auf die Schreibfrist des Plattencache und schrieb die Daten davor mit. | **Erledigt** (23.12.2026, 6.7): `fillpx`/`rect_pat` füllen je Segment am Stück (386 mit `REP STOSD`), 2D-Einheit zuerst, `focus_draw` nur die Zeile mit der Schreibmarke, Schreiben siehe `docs/DATEISYSTEME.md`. 86Box P3B-F (Pentium II/233, S3 Trio3D/2X ohne S3VIRGE.SYS, 640×480, 256 Farben): Füllen 1,43 -> 0,67 ms, NOTEPAD erster Start 30,7 -> 24,9 ms, zweiter 39,7 -> 32,3 ms, WRITE 112 -> 105 ms, CALC 40 -> 36 ms. RUNALL 16/256 Farben unverändert, Bildvergleiche (8 und 16 Bit) punktgleich, Kopiertest mit `fsck.fat` und hartem Abschalten sauber. | niedrig | **auf 5.x** |
| B18 | Breiten der TrueType-Zeichen (`gui/ttf.c` `tt_widths`/`tt_adv`, `tools/mkfonts.py`, `fonts/`) | Fragt ein Programm alle Breiten ab (`GetCharWidth`), musste die Oberfläche jedes der 224 Zeichen hinten und rastern, denn den eigenen Schriften fehlte eine `hdmx`-Tabelle: WRITE stand beim ersten Tastendruck auf dem 286 rund 10 s (Schirm und Drucker mit 300 dpi, 42 Punkte je em). | **Erledigt** (23.12.2026, 6.7): eigene Tabelle `ATwd` in AT Sans/Serif/Mono, nur die Abweichungen vom linearen Wert für 22 Größen (zusammen rund 15 KB, `hdmx` wäre rund 100 KB). 86Box SCAT 286/25: erster Tastendruck in WRITE 10,2 -> 0,5 s. Alle Breiten der 12 Schriften in 8–40 Punkten je em (88.704 Werte) gleich wie vorher, RUNALL 16/256 Farben unverändert. Setup-Diskette 4 hat danach noch 3,5 KB frei. | niedrig | **auf 5.x** |
| B19 | Schriftsuche beim ersten TrueType-Text (`gui/ttf.c` `tt_scan`, `lst_load`, `tt_idle`) | Das erste Programm mit TrueType-Text wartete auf die Suche: `\DOS\SYSTEM` und `\DOS` Eintrag für Eintrag (ohne Treffer), dann die 12 Dateien in `\DOS\FONTS` öffnen – auf dem 286/25 735 ms von 2.371 ms des ersten WRITE-Starts (Windows 1.386 ms). | **Erledigt** (23.12.2026, 6.7): Ergebnis in `X:\DOS\SYSTEM\FONTS.LST` (Gesichter, Größe und Datum der Dateien, Prüfsumme). Sie gilt, wenn `[fonts]` in WIN.INI und `\DOS\FONTS` unverändert sind; die übrigen Verzeichnisse vergleicht `tt_idle` danach im Leerlauf (neue Schriften gelten sofort, bei Abweichung wird die Liste ungültig). Von Diskette ohne Liste. 86Box, erster WRITE-Start, 256 Farben: SCAT 286/25 2.371 -> 1.730 ms, 386DX/40 4 MB 2.125 -> 1.450 ms. QEMU: Schrift neu/gelöscht in `\DOS\FONTS`, `\DOS\SYSTEM` und WIN.INI, Liste beschädigt – richtig erkannt; RUNALL unverändert. | niedrig | **auf 5.x** |
| B20 | Zweite Durchsicht von `gui/` nach Profil je Vorgang (`gui/main.c`, `gdi.c`, `gcrt.asm`, `krnl.c`, `ttf.c`, `user.c`, `mmsystem.c`) | Auf dem 286/25 noch langsamer als Windows 3.1: Nachrichtenabfrage, schräge Linien, Neuzeichnen, Rollen, Text, `GlobalAlloc`. | **Erledigt** (23.12.2026, 6.7 und 5.7): kurze Runde der Hauptschleife (im selben 1/100 s nach einer ganzen Runde laufen nur die Programme; Dienst und Kernel erst, wenn ein FX-Kunde gerufen hat); `fline` rechnet Ein- und Austritt am Clipping aus, statt jeden Punkt zu prüfen, und zeichnet mit 16 Farben im Schreibmodus 3; Ränder und Füllungen mit weniger Portzugriffen; runde Formen ohne Clipping am Stück; Textzeilen mit 256 Farben je Lauf; Breiten der TrueType-Zeichen aus einer Tabelle je Schrift; Verschieben gleicher Bitlage in Blöcken zu 32 Zeilen; Zähler für verschiebbare und verwerfbare Blöcke statt Suchlauf in `GlobalAlloc`. 86Box SCAT 286/25, 16 Farben: PeekMessage 1,71 -> 0,39 ms, Linien 10,9 -> 1,5 ms, Ellipse 43 -> 17,5 ms, TrueType-Text 14,1 -> 10,3 ms, Rollen 65 -> 55 ms, CALC 803 -> 557 ms; 256 Farben (W32i): Neuzeichnen 161 -> 100 ms, Rollen 83 -> 35 ms, CALC 1.009 -> 814 ms. 386DX/40, 256 Farben: Neuzeichnen 76 -> 50 ms, TrueType-Text 11,2 -> 5,2 ms, CALC 423 -> 284 ms; P3B-F mit Millennium: CALC 34 -> 25 ms, NOTEPAD 22 -> 20 ms, WRITE 2. Start 66 -> 71 ms (nicht geklärt). Geprüft: Zufallsbilder (Linien, Formen, Text, Rollen, Fenster, Bitmaps) alt gegen neu punktgleich, QEMU mit 4, 8 und 16 Bit je Punkt und 86Box-286 mit 16 und 256 Farben; RUNALL unverändert. Rest: neue TrueType-Größe (Hinting, 1,8x Windows) und WRITE-Start verteilen sich auf viele kleine Stellen. | niedrig–mittel | **auf 5.x** |
| B21 | Excel 5 auf dem P3B-F gegen Windows 3.11 (`gui/krnl.c`, `user.c`, `gdi.c`) | Excel fragt beim Start 72-mal nach CD-Laufwerken (INT 2Fh 1500h/150Bh), jede Runde sah auch bei A: und B: nach dem Medium; mehrere versteckte ungültige Fenster hielten `pend_any` dauernd gesetzt, damit suchte jede Runde der Hauptschleife alle Fensterplätze ab; beim Rollen zeichnet Excel jede Gitterlinie einzeln, die Liste mit 8 Rechtecken lief voll und wuchs zur halben Tabelle zusammen. | **Erledigt** (23.12.2026, 6.7 und 5.7): Suche nach CDs ab C:, `pend_gen` (versteckte Fenster zählen erst, wenn `win_gen` sich ändert), Liste mit 24 Rechtecken. Werte unter „Messung Excel“. Geprüft: RUNALL unverändert, Zufallsbilder und Excel nach dem Rollen punktgleich (QEMU 8/16 Bit, 86Box P3B-F mit MGA.SYS, 386DX/40 4 MB). | niedrig | **auf 5.x** |
| B22 | Laden großer Win16-Programme im Kernel (`fat.c` `chain_run`, `kernel.c` `ldt_free`, `mem.c` `try_alloc`, `segpg.c` `sa_trim`) | Rund ein Viertel der Ladezeit von Excel ging in Suchläufe: Clusterkette je Cluster über `fat_raw`, freier LDT-Platz und freie Seite jedes Mal von vorn, TLB-Leeren je Seite ohne Seite. | **Erledigt** (23.12.2026, 6.7): Kette direkt im geladenen FAT-Sektor (FAT16/32), Merker `TLDTLO` im Taskbereich, `try_alloc` rückt den Merker nach, `sa_trim` setzt das Fenster einmal. Geprüft: je 4.000 Lesungen kreuz und quer auf zerstückelten Dateien (FAT12/16/32) mit Inhaltsvergleich, Excel mit 4, 5 und 8 MB (QEMU), 86Box P3B-F und 386DX/40 4 MB. | niedrig | sinngemäß schon da (`fat_walk`, `ldt_lo`, `full_lo`) |
| B23 | Word 6, PowerPoint 4 und Access 2.0 auf dem P3B-F gegen Windows 3.11 (`gui/ttf.c`, `gdi.c`, `pal.c`, `gsrv.c`, `user.c`, `user2.c`, `kernel/k2misc.c`) | Word las je Taste die CMOS-Uhr, rechnete Zeichenbreiten neu und baute Schriftgrößen neu auf (8 Plätze); PowerPoint suchte je Bild tausende nächste Palettenfarben; ScrollDC ab 256 Farben und ScrollWindow mit Ausschnitt verschoben nie, das Fenster wurde ganz neu gezeichnet (Access: 35 statt 5 ms je Zeile); die Hauptschleife suchte wartende Fenster jede Runde neu und legte alle 180 ms eine Pause von 10 ms ein. | **Erledigt** (23.12.2026, 6.7): `rtc_user` merkt Datum und Zeit je Task 50 ms; `tt_adv` merkt Breiten, 32 statt 8 Schriftplätze (nur bei freiem Speicher); `GetNearestPaletteIndex` mit 16-Bit-Quadraten und Merker; `gdi_dcscroll` und `win_scroll` verschieben auch in 256 Farben und mehr bzw. mit Ausschnitt samt Kindfenstern; `pend_any` 2 = nichts Neues; Pause nur noch je Sekunde. Werte unter „Messung Office“. | niedrig | ja, Merkliste |
| B24 | Word-Start auf dem P3B-F (`gui/gdi.c` `mono_row`, `gui/user2.c`, `kernel/kernel.c`) | Word rechnet aus seinem Startbild (320×225) per BitBlt eine Schwarzweiß-Maske; Farbe -> Schwarzweiß lief ab 256 Farben Punkt für Punkt (~280 ms). Danach fragt es `GetDriveType` für A:, und `DosQFSInfo` sah nach der Diskette (leeres Laufwerk: 300 ms Warten). | **Erledigt** (23.12.2026, 6.7): `mono_row` je Zeile (8/16/32 Bit), DSna in 256 Farben am Stück; `QFS_NOPROBE` für `GetDriveType` und INT 21h 4408h – wie Windows ohne Zugriff auf das Laufwerk. 1. Start 1.084 -> 515 ms, 2. Start 848 -> 276 ms. | niedrig | ja, Merkliste |
| B25 | Office auf dem 286, Übernahme aus 5.7 (`gui/gdi.c`, `gcrt.asm`, `ttf.c`, `ttint.c`, `ini.c`, `user.c`, `ifs/hpfs.c`) | Jeder Programmstart rechnete die TrueType-Zeichen neu; INI-Abfragen lasen byteweise; Symbole, Masken und angeschnittene Buchstaben liefen zeilen- oder punktweise; der sichtbare Bereich eines Fensters entstand je Zeichenaufruf neu; HPFS suchte jeden Namen von vorn. | **Erledigt** (24.12.2026, 6.7; Messung unten „Office auf dem 386“). Word 1. Start 35,5 -> 27,1 s, 2. Start 30,3 -> 21,3 s auf dem 386DX/40. | mittel | kommt von dort |
| B26 | Office auf dem 486 mit Matrox Millennium II (`gui/gdi.c`, `ttf.c`, `acq.c`) | Word misst jedes Textstück am Drucker und zeichnet in Speicher-DCs; dort griff die Merkliste der Schriften (`tt_memo`) nicht: rund 100 Suchen je Taste, 10 ms auf dem DX-33. In High und True Color liefen Symbole und Masken Punkt für Punkt über `ropb` (200 Takte je Punkt), Flächen in Streifen-Bitmaps als Schleife je Doppelwort. | **Erledigt** (25.12.2026, 6.8; Messung unten „Office auf dem 486“): `tt_memo` auch für Speicher-DCs, Maßstab und Drucker, `hi_row` je Zeile, `dset` mit `REP STOSD`, `rect_and` in Assembler, Griff im DC statt Division. Word in True Color rund 30 %, in 256 Farben 10–20 % schneller. | niedrig | ja, Merkliste (Schriftsuche, `rect_and`, `dptr`; High Color über `hi_row`) |
| B27 | Word-Start mit vielen Schriften (`gui/ttf.c`, `gui/misc.c`) | `EnumFonts` verwirklichte jede Familie ganz (Datei öffnen, Zeichentabelle, eigener Platz). Word fragt beim Start zweimal alle ab; mit Office- und Core-Schriften (66 Dateien) dauerte das auf dem 486 DX-33 über 4 s und verdrängte die benutzten Schriften samt ihren Zeichen. | **Erledigt** (25.12.2026, 6.8; Messung unten „Word-Start mit vielen Schriften“): rohe Maße stehen in `FONTS.LST`, `EnumFonts` rechnet daraus; Breiten der Druckerschrift ohne Bild; vier Dateipuffer; `GLYPHS.DAT` überlebt einen neuen Bau. | niedrig | ja, Merkliste |
| B28 | Gemusterte Flächen in Excel und PowerPoint (`gui/gdi.c` `pat_core`, `pat_card`) | Deckende 8×8-Muster (PATCOPY) rechnete die CPU Punkt für Punkt (rund 76 Takte je Punkt), auch wenn sonst alles die Karte zeichnet: eine Tabelle mit Mustern brauchte 80 statt 22 ms. | **Erledigt** (27.12.2026, 6.8; Messung unten „Gemusterte Flächen“): eine Kachel geht an die Karte, die sie mit `DDI_COPY` verdoppelt; kein Treiber geändert. | niedrig | ja, Merkliste |
| B29 | Verknüpfungen, Strecken und gesicherte Hintergründe (`gui/gdi.c` `blt_rop`, `pat_rop`, `blt_str`, `sv_card`) | Alles außer Kopieren und XOR-Flächen las die CPU von der Karte, rechnete und schrieb zurück (Bild 200×150 mit UND 10–16 ms, Bildschirm auf Bildschirm mit XOR 100×60 10–20 ms); `StretchBlt` rechnete jeden Punkt mit zwei langen Divisionen (200×150: 103 ms). | **Erledigt** (29.12.2026, 6.9): die Karte verknüpft selbst (`DDIC_ROP`), Strecken zeilenweise mit einmal gerechneter Zuordnung (3–4 ms), Hintergrund unter Menüs im Speicher der Karte. Messwerte aller Karten in `docs/DDI.md` „Verknüpfungen auf der Karte“. | mittel | Strecken und die beiden Korrekturen ja, Merkliste; `DDIC_ROP` mit der zweiteiligen Schnittstelle |
| B30 | Lesen vom Bildschirm (`gui/gdi.c` `blt_read`, `blit8r`, `gcrt.asm` `rd_rows`) | `BitBlt` vom Bildschirm in eine Bitmap ging zeilenweise Karte -> Schatten -> Bitmap und war in 6.9 bis 19 % langsamer als in 6.8 (vom Nutzer angestoßen). | **Erledigt** (29.12.2026, 6.9): gleich von der Karte in die Bitmap, viele Zeilen am Stück, Zugriffe auf die Karte ausgerichtet. 100×100: ISA am 386DX/40 21–25 %, P3B-F 5–10 % schneller als 6.8 (dort bremst der Bus). `docs/DDI.md`. | niedrig | ja, soweit der Schatten-Umbau dort ist |
| B31 | Start von Word und Excel, Datei öffnen (`kernel/dncache.c`, `cdra.c` `bc_copy`, `fat.c`, `segpg.c`, `gui/w16ldr.c`, `gdi.c`, `otlb.c`, `print.c`, `ttf.c`) | Auf dem 486 zwei- bis dreimal so lange wie Windows NT 3.51 auf derselben Maschine (vom Nutzer angestoßen). | **Erledigt** (29.12.2026, 6.9), Abschnitt „Office-Start gegen NT 3.51“. | mittel | ja, mit eigenem 286-Weg für den Kernel |
| B32 | Neuzeichnen von Word und Excel (`gui/gdi.c`, `acq.c`, `ttf.c`, `user.c`, `user2.c`) | Ein ganzes Fenster neu zu zeichnen dauerte auf dem 486 DX4-100 in Word 100 ms und in Excel 56 ms, unter Windows 3.11 auf derselben Maschine 61 und 29 (vom Nutzer angestoßen). | **Erledigt** (29.12.2026, 6.9), Abschnitt „Neuzeichnen gegen Windows 3.11“. | niedrig | ja, Merkliste |
| B33 | Setup von CD (`kernel/cdra.c`, `modfs.c`, `mem.h`, `fat.c`) | Je Datei ein überflüssiger 32-KB-Zugriff auf die CD und ein Suchlauf durch den ganzen Platten-Cache; Adressrechnung als Schleife. Nach dem Kopieren je INI-Schreiben ein langer Suchlauf nach freiem Platz (`fat.c`). | **Erledigt** (31.12.2026, „Access-Setup auf dem 386“). | klein | ja |
| B2 | Textausgabe (`glyph`, `dglyph`, `bits_draw`, TrueType `ttint.c`) | Vorschlag nach Profil: PowerPoint zeichnet viel TrueType-Text (Platzhalter „Klicken Sie …“). Gerasterte Zeichen je Schrift/Größe zwischenspeichern, falls nicht schon vollständig. | erst B1 | niedrig–mittel | ja |
| B3 | `gui/main.c` `fmemcpy`/`fmemset`/`fmemmove` | `fmemcpy`/`fmemset` schon `REP MOVSW`; `fmemmove` rückwärts (Überlappung, z. B. Einfügen in Listen/EDIT) ist eine Bytschleife in C. | Rückwärts mit `STD`/`REP MOVSB` (`#pragma aux`); unter `CPU386` vorwärts `REP MOVSD`, 286-Weg daneben. | niedrig | ja (rückwärts) |
| B4 | Watcom-Schalter GUI | `GCFLAGS`/`GXFLAGS` `-2 -ox -s`; `-ox` = `-obmiler -s`. Nicht drin: `-oh` (Optimierung wiederholen), `-on` (ungenauere Gleitkomma – irrelevant), `-ot` ist Teil von `-ox`. | `-oh` probeweise für gdi.c/ttint.c, Code-Größe und Testreihe vergleichen. Kein `-oa`/`-oc` (Aliasing/Aufrufsprünge: riskant). | niedrig | ja |
| B5 | GUI.EXE als 386-Code (`-3`) | Zurückgestellt (CLAUDE.md). 32-Bit-Rechnungen laufen über `__U4M`/`__U4D` (gcrt.asm hat schon 386-Wege). | Nur wenn B1 zeigt, dass `long`-Rechnung (`mdr`, `cdist`, `scl`, TrueType) zählt; dann einzelne Module `-3`, nicht die ganze GUI (Win16-Code erhält obere Hälften nicht). | mittel | nein |
| B6 | `gui/user.c`/`gdi.c` DC-Zugriff | `dptr`/`optr`/`bptr` prüfen bei jedem Aufruf Griffe über ferne Tabellen. | Nach Profil: Zeiger einmal je API-Aufruf holen statt je Hilfsfunktion. | niedrig | ja |

## C. Kernel-Codesegment 1 (`_TEXT`: 65.498 von 65.520 Byte, 22 frei)

`_TEXT` = kernel.c (56,6 KB) + start.asm + kbd/k2thunk. KTEXT5 hat noch
~30 KB frei, KTEXT4 ~14 KB.

| # | Stelle | Größe | Vorschlag | Risiko |
|---|---|---|---|---|
| C1 | `aud_fapi` + `aud_*` (kernel.c 6740 ff.) | 1,3 KB + Hilfen | **Erledigt** (15.12.2026): `kernel/audio.c` in KTEXT5, Einsprünge `aud_fapi`/`aud_task_end`/`kf_box_aud` fern, Treiberaufruf über `kt_drvreq`. `_TEXT` FFDAh -> F5CBh (2.597 statt 22 Byte frei). Geprüft QEMU (SB16 + AdLib, Mitschnitt: WAV, IMF, MIDI über FM, MIXER, OPLTEST in der Box mit PLAY im Hintergrund) und 86Box 386DX/40 AWE32 (WAV, MIDI über MPU-401, IMF, MIXER, OPLTEST). | – |
| C2 | `gdt_build` | 855 B | Läuft nur beim Start (Real Mode, vor dem Umschalten) – nach ITEXT. Fernaufruf aus start.asm im Real Mode prüfen. **Zurückgestellt** (16.12.2026): `gdt_build` ruft im Real Mode `set_desc` nah; in ITEXT bräuchte es einen Fernaufruf mit zur Laufzeit errechnetem Segment (keine Segment-Relokationen im Kernel) und eine Kopie von `put_desc` – mittleres Risiko am Start für 855 Byte, nach C4 nicht nötig. | mittel |
| C3 | `load_driver`, `drv_unload`, `drv_fapi` | 2,5 KB | DEVLOAD/Entladen selten – nach KTEXT5 **Zurückgestellt** (16.12.2026): `load_driver`/`drv_unload`/`drv_fapi` rufen zusammen ~20 Hilfen des ersten Segments nah (drv_call, load_image, resolve, drv_lock, blk_flush, Fenster …) – jede bräuchte einen Thunk, der Gewinn schrumpft, das Risiko beim Treiberladen steigt. Erst angehen, wenn das Segment wieder knapp wird. | niedrig–mittel |
| C4 | `box_ctl`, `box_reuse`, `box_cp`, `load_com`, `load_cm`, `load_img` | 2,8 KB | **Erledigt** (16.12.2026) für den Box-Start: `load_com`, `load_img`, `load_cm`, `ini_noframe` (DOSBOX.INI) und `box_cp` stehen in `kernel/boxld.c` (KTEXT4, alle fern), die Daten (`box_img`, `box_sec`, `box_prog`, `ini_img`, `lcm_psp`, `park_owner`) bleiben in kernel.c, `BOX_KB` in kern.h; Thunks `kf_tss_init`, `kf_task_end`, DOSBOX.INI-Puffer über `kf_kseg_free`. `_TEXT` F726h -> ED72h (4.734 statt 2.250 Byte frei; seit C1 war es durch andere Änderungen wieder gewachsen). `box_ctl`/`box_reuse` bleiben: sie rufen 8–9 Hilfen des ersten Segments (Sperre, Scheduler, Standardkanäle). Geprüft QEMU, alter gegen neuen Stand ausgabegleich: eigener Kern (VER/MEM/SET aus einer .BAT), FreeDOS-Abbild über `[T.BAT] DOS_IMAGE=` mit `EMS_FRAME_LOCATION=NONE` und `COUNTRY=033` (Codepage der Box), .COM ohne Abbild (`load_com`, DOSBENCH); 86Box 386DX/40 4 MB DOSSTRUC und MEM in der Box. | – |
| C5 | `fapi_inner` | 13,4 KB | seltene Fälle (Laufwerksverwaltung, Loop, Druckerports) in Fernfunktionen auslagern **Zurückgestellt** (16.12.2026): mit 4,7 KB frei nach C4 kein Bedarf; seltene Fälle einzeln herauslösen, wenn neuer Code ins erste Segment muss. | mittel |

Ziel: 4–6 KB Luft im ersten Segment. Jede Verschiebung mit dmpobj-Prüfung
(nur eigene nahe Aufrufe), `initcheck.py`/`wrapcheck.py`, QEMU und
86Box-Start.

## D. Gleitkomma

| # | Befund | Vorschlag |
|---|---|---|
| D1 | Kein AT-DOS-Programm rechnet mit `float`/`double` (nur `gui/odisp.c` über `#pragma aux` mit x87 für VARIANT). Watcom `-fpi` würde die Emulator-Bibliothek ziehen, die es ohne C-Laufzeit (`-zl`) nicht gibt. | Für eigene Programme nichts zu tun; Regel in CLAUDE.md: Gleitkomma nur über den Kernel-Emulator (D3). |
| D2 | **Erledigt** (15./16.12.2026, 86Box 386DX/40 ohne 387): eine DOS-Box brach schon bei der üblichen FPU-Probe (FNINIT/FNSTSW) mit #NM ab. Jetzt setzt kmain ohne 387 MSW.EM, `v86.c` `esc_len` überspringt ESC-Befehle in V86 und DPMI wie echte Hardware ohne 387 (Probe meldet „keine FPU“, Test `\DEMO\FPUPROB.COM`). FAPI-Programme und Win16 brachen ohne 387 beim ersten x87-Befehl ab – Excel 5 schon beim Start (29 ESC-Befehle bis zum leeren Blatt). Das löst D3. | – |
| D3 | **Erledigt** (16.12.2026): x87-Emulator `EMU387.SYS`, siehe unten. Windows 3.1 emuliert nur über WIN87EM (INT-34h-Form); AT-DOS jetzt jeden ESC-Befehl. | 5.x: ja (286 ohne 287), Merkliste |

### D3: x87-Emulator `EMU387.SYS`

Freigabe des Nutzers 16.12.2026 („Ja, nach dem Rechenzeit-Profil“).
`DEVICE=EMU387.SYS [/NB] [/F]` (Diskette 5, `\DOS\SYSTEM`; in der
mitgelieferten CONFIG.SYS als REM, SETUP schaltet die Zeile ohne 387
ein – Erkennung `NOFPU` in `tools/treiber.def`, Klasse `CPU`). Mit 387
lehnt der Treiber ab und wird wieder entladen; `/F` lädt ihn trotzdem
und schaltet den 387 ab (zum Prüfen), `/NB` lässt DOS-Boxen beim
Überspringen (für Programme, deren eigene Emulation schneller ist als
der Weg über die Ausnahme).

- **Kernel** (`kernel.c` `emu_reg`/`fpu_emu`, `start.asm` `exc7`):
  DevHlp `DH_FPUEMU` (42) meldet den Einsprung an. Ohne 387 steht
  MSW.EM, jeder ESC-Befehl kommt als #NM; `fpu_nm` liefert 2, `exc7`
  legt FS/GS auf den Rahmen (`struct emu_regs`, `include/drv.h`) und
  ruft `fpu_emu` mit IF = 1 (der Treiber kann über einen Seitenfehler
  schlafen). Der Zustand je Task liegt wie beim 387 in `TD_FPU`
  (96 Byte), `fpu_used` merkt den ersten Befehl (FNINIT). Aus einer Box
  bekommt der Treiber `RWIN_SEL(t)` mit Basis 0 und Grenze 10FFEFh.
  Kernel-`_TEXT` danach 2.250 Byte frei.
- **Treiber** (`drivers/emu387.c`): liest den Befehl (Präfixe 26/2E/
  36/3E/64/65/66/67, WAIT, ModRM mit 16- und 32-Bit-Adressen samt SIB,
  SS bei BP/EBP/ESP), prüft Selektoren mit LAR/LSL/VERR/VERW (auch nach
  unten wachsende Segmente, 32-Bit-Code von DPMI-Programmen über das
  D-Bit), liest den Operanden auf den Kernelstapel, rechnet ohne
  Unterbrechung (Ring 0 wird nicht verdrängt) im Arbeitszustand des
  Treibers (wird nur bei Taskwechsel aus `TD_FPU` geholt), schreibt
  Zustand und Ergebnis zurück, setzt EIP weiter. Unmaskierte Ausnahmen
  setzen ES und B wie der 387; einen Fehler-Interrupt (#MF/IRQ 13)
  gibt es noch nicht (Stufe 2, falls Programme ihn brauchen).
- **Rechenkern** (`drivers/fpcore.c`, `fptrans.c`, eigener C-Code ohne
  Vorlage, 18,5 KB): 80-Bit-Register, RC/PC, alle sechs Ausnahmen mit
  Masken, Stapelfehler, Umgebung/Zustand in allen vier Formen; FPREM/
  FPREM1, FXTRACT, FSCALE, FBLD/FBSTP; FSIN/FCOS/FSINCOS/FPTAN/FPATAN/
  F2XM1/FYL2X/FYL2XP1 über Reihen mit 96 Bit und Reduktion mit 66-Bit-π.
  Keine Watcom-Hilfsroutinen, keine Zeiger auf lokale Variablen (-zu).
- **Prüfung**: `tools/fptest.c` (gcc auf dem Wirt) rechnet Zufallsbefehle
  mit dem Kern und mit dem echten x87 und vergleicht Ergebnis, Statuswort
  und C1 Bit für Bit: über 1,3 Mio. Befehle ohne Transzendente 0
  Abweichungen; Transzendente 4 × 60.000 Fälle mit Flags gleich, Ergebnis
  in 2,2 % um genau eine Einheit der letzten Stelle daneben, nie mehr.
  `\DEMO\FPT.EXE` (FAPI) und `\DEMO\FPTV86.COM` (DOS-Box) rechnen
  dieselbe Folge (`apps/fpt.asm`: alle Operandenformen, Adressierung mit
  16/32 Bit und Präfixen, Rundungsarten, maskierte Ausnahmen,
  Stapelüberlauf, FSTENV/FSAVE/FRSTOR) und geben sie hex aus. QEMU mit
  `/F` und 86Box 386DX/40 4 MB ohne 387: FAPI und Box gleich, beide
  Maschinen gleich, `FPUPROB.COM` meldet „FPU vorhanden“. Gegen die
  FPU von QEMU bzw. 86Box (mit 387) weicht nur ab, wo die Emulatoren
  selbst ungenau sind (Transzendente mit 53 Bit, kein Stapelfehler bzw.
  kein PE/OE, C1). Excel 5 (Office 4.3c) startet in QEMU mit `/F` und
  rechnet richtig (WURZEL, SIN, EXP, LN, ARCTAN); GetWinFlags meldet
  wie unter Windows 3.1 ohne 387 keinen Koprozessor, Excel nimmt dann
  seine eigene Rechenbibliothek.

## Messung PowerPoint in 86Box (16.12.2026)

386DX/40, 4 MB, AHA-154xC, PowerPoint 4.0 aus Office 4.3c: Skript legt
im Kreis neue Folien an (Strg+M, Enter, je Schritt warten, bis das Bild
3 bzw. 2 s ruhig ist), `SET PROFILE=ON`, Fenster 163 s vor dem Kopieren
von `P:\PROFILE`. Folien je Fenster: vorher 13, nach B7/B8 15 (drei
Läufe); ohne die festen Wartezeiten (~5 s je Folie) etwa 7,5 -> 5,9 s
Rechenzeit je Folie. Ein Lauf kam nur auf 13: dort war der Kernel
dauernd mit Nachladen beschäftigt (`far_copy` 1.366, Cache 537
Stichproben – verworfener Code von PowerPoint aus dem Platten-Cache).
Die Streuung kommt also aus dem Speicher (A3/A4), die Rechenzeit der
GUI verteilt sich danach flach (Muster `pat_core`, Füllen `dfill`/
`rfill`, `clip_window`+`inval_kids` je 1–3 %).

## Messung Excel in 86Box (23.12.2026)

P3B-F (Pentium II/233, Millennium II), Excel 5 aus Office 4.3c mit
`PRODUKTE.XLS`, je Lauf eine VM allein, Zeit über RDTSC, Median bzw.
Einzelwert in ms. „vorher“ = main 0cfc1517, „jetzt“ = mit B21 und B22.
Windows for Workgroups 3.11 mit dem Matrox-Treiber und SMARTDRV.

| Vorgang | 640×480×8 Windows | vorher | jetzt | 1024×768×16 Windows | vorher | jetzt |
|---|---:|---:|---:|---:|---:|---:|
| 1. Start | 613 | 1.233 | 473 | 608 | 1.341 | 527 |
| 2. Start | 428 | 1.129 | 289 | 422 | 1.228 | 353 |
| Mappe öffnen | 887 | 1.105 | 544 | 899 | 1.238 | 613 |
| Bild ab | 1,3 | 8,9 | 6,8 | 1,8 | 13,6 | 12,8 |
| Bild auf | 1,5 | 9,5 | 7,3 | 2,1 | 19,8 | 15,8 |
| Zahl eingeben | 1,4 | 11,6 | 10,2 | 1,5 | 4,3 | 4,3 |
| Neu zeichnen | 6,9 | 27,7 | 26,7 | 7,8 | 64,6 | 42,0 |

Starten und Öffnen sind schneller als unter Windows, Zeichnen bleibt
langsamer (Schattenbild im RAM, bleibt nach Entscheidung des Nutzers).
Der allererste Excel-Start eines Systems dauert länger (rund 1,2 statt
0,5 s): Excel trägt sich dabei einmal in die Registry ein (~1.100
Aufrufe).

Nebenfund bei 4 MB: `np_load` konnte auf sich selbst warten, wenn der
Kernel das Segment mit `exp_find` verworfen hatte (A3) – die GUI stand
dann beim Nachladen eines Win16-Segments für immer. `exports` liegt
seitdem im selben Segment wie der Lader und wird nie verworfen;
build.sh prüft das. QEMU 4 MB, Excel mit Mappe: vorher 2 von 2 Starts
hängen, danach 0 von 9; 86Box 386DX/40 4 MB läuft durch.

## Messung Office in 86Box (23.12.2026)

Aufbau wie bei Excel, 640×480×8: Word 6 (`BEISPIE6.DOC`), PowerPoint 4,
Access 2.0 (`NWIND.MDB`, Tabelle Artikel). Mittel in ms je Vorgang,
Starts Einzelwert. „vorher“ = main d619a872 (mit B21/B22), „jetzt“ = mit B23.

| Vorgang | Windows | vorher | jetzt |
|---|---:|---:|---:|
| Word: 1. Start / 2. Start | 778 / 618 | 1.109 / 865 | 1.084 / 848 |
| Word: Dokument öffnen | 1.399 | 1.029 | 973 |
| Word: Bild ab (Median) | 9,5 | 26,5 | 20,8 |
| Word: Bild auf (Median) | 5,4 | 22,6 | 17,5 |
| Word: Pfeil nach unten (Median) | 2,2 | 16,6 | 6,4 |
| Word: Tippen | 2,7 | 11,9 | 7,3 |
| PowerPoint: 1. Start / 2. Start | 848 / 667 | 742 / 569 | 636 / 446 |
| PowerPoint: Datei öffnen | 914 | 814 | 718 |
| PowerPoint: Folie vor | 27,5 | 137,0 | 58,2 |
| PowerPoint: Folie zurück | 18,0 | 149,9 | 41,4 |
| Access: 1. Start / 2. Start | 1.627 / 1.589 | 889 / 671 | 869 / 668 |
| Access: Datenbank öffnen | 1.773 | 871 | 856 |
| Access: Bild ab | 9,1 | 13,8 | 15,6 |
| Access: Bild auf | 5,3 | 35,5 | 22,4 |
| Access: Pfeil nach unten | 4,5 | 23,3 | 11,6 |
| Access: Pfeil nach rechts | 3,4 | 23,4 | 9,8 |

1024×768×16 (Windows / vorher / jetzt): Word Bild ab 20,4 / 75,6 / 61,8,
Tippen 2,0 / 21,6 / 14,1; PowerPoint Folie vor 25,0 / 133,0 / 58,1; Access
Pfeil nach rechts 2,1 / 28,8 / 16,5.

Mit B24 (Windows / B23 / B24): Word 1. Start 778 / 1.084 / 515, 2. Start
618 / 848 / 276, Dokument öffnen 1.399 / 973 / 399; bei 1024×768×16
1. Start 789 / 1.319 / 690, 2. Start 625 / 1.089 / 455.
Geprüft: RUNALL mit 16 und 256 Farben unverändert, je 600 zufällige
Masken (Lage, Ausschnitt, Hintergrundfarbe) mit 4, 8, 16 und 32 Bit
bitgleich zum alten Weg (QEMU), Messung in 86Box (P3B-F).

Starten und Öffnen ist damit überall schneller als unter Windows. Der Rest beim Zeichnen hat keinen einzelnen Grund mehr:

- **Grundsätzlich bedingt** (bleibt): die GUI zeichnet per CPU in ein
  Schattenbild und kopiert es über den Bus auf die Karte (rund 36 Takte je
  Doppelwort, ein ganzer Schirm 640×480×8 rund 11 ms). Windows zeichnet
  über den Matrox-Treiber direkt auf der Karte.
- **Breit verteilt**: Zeichenausgabe per CPU, Ausschneiden, Suche und
  Nachrichten der Hauptschleife, je 1–5 %.

## Office auf dem 386 (24.12.2026)

Entscheidung des Nutzers (24.12.2026): Office auf dem 286 beschleunigen,
in 5.7 und, wo es passt, in 6.7. Hierher kamen Oberfläche und `HPFS.IFS`;
die Kernelteile von 5.x (Namenscache in fat.c, `SEG_TICKS`, Speichersuche,
`kf_blk_copy`) nicht: 6.x hat Paging, andere Sperren und eigene Lösungen.

- **Schriften**: `X:\DOS\SYSTEM\GLYPHS.DAT` hält gerechnete Zeichen und
  Vorschübe über den Neustart (höchstens 516 KB, darf gelöscht werden, gilt
  nur für diese Schriftliste und seit 6.8 diesen Rasterer, vorher diesen Bau; geschrieben im Leerlauf, beim
  Verdrängen und am Ende der GUI). Hinten wird erst beim ersten Zeichen
  eingerichtet. Schrift je Font-Griff gemerkt (`tt_memo`, `tm_gen`).
  Die Höhentabelle (`ATht`, `hoehen` in ttf.c) wird seit 25.12.2026 am
  Stück gelesen, `ras_row` merkt seine Antworten: vorher holte jede Größe
  zweimal den Dateipuffer neu. Gemessen auf dem 286 mit 5.7 (86Box, 25 MHz):
  0,2 s je Schrift, erster Word-Start 19,2 statt 15,1 s; auf dem 386 nicht
  gemessen.
- **INI**: Zeilensuche mit `REPNE SCASB`, letzter Abschnitt gemerkt.
- **Zeichnen mit 256 Farben**: Kerne in Assembler (`mono8`, `nib8`, `map8`,
  `rop_*`), Symbole als ganzes Rechteck (`fast8`), angeschnittene
  Buchstaben byteweise, Schattenbild zur Karte über `blk_rows`.
- **Fenster**: sichtbarer Bereich je Fenster gemerkt (`clip_win`; gilt, bis
  sich `win_gen` oder `cw_gen` ändert – wer Stil oder Ende eines Fensters
  ändert, erhöht `cw_gen`), Fenstersuche in Assembler (`wkid`, `wscan_up`).
- **HPFS**: 64 Namen gemerkt (`find_nc`, bis zum nächsten Schreiben).

86Box 386DX/40, 8 MB, ET4000/W32i mit `W32.SYS`, AHA-154xC, FAT,
640×480×256, frische Platte; Mittel in ms bis zur letzten Bildausgabe:

| | Word vorher | Word jetzt | Excel vorher | Excel jetzt |
|---|---|---|---|---|
| 1. Start | 35.461 | 27.113 | 44.446 | 40.724 |
| 2. Start | 30.286 | 21.266 | 13.662 | 10.231 |
| Datei öffnen (mit Start) | 32.028 | 30.788 | 19.645 | 17.313 |
| Bild ab | 777 | 738 | 160 | 139 |
| Bild auf | 509 | 430 | 134 | 109 |
| Pfeil ab | 254 | 162 | 109 | 91 |
| Pfeil rechts | 150 | 137 | 117 | 101 |
| Zeichen tippen | 266 | 259 | 36 | 25 |
| Neuzeichnen | 717 | 608 | 569 | 507 |

Geprüft: RUNALL mit 4, 8 und 16 Bit je Punkt bitgleich zum Stand davor
(je 13 Protokolle), Dateioperationen auf HPFS wie vorher und `hpfsck.py`
sauber, FAT mit `fsck.fat` (QEMU); Word und Excel in 86Box (386DX/40).

GUI.EXE wuchs dadurch über den Rest von Setup-Diskette 3; COMMAND.COM 4.0
liegt seitdem auf Diskette 5.

## Office auf dem 486 (25.12.2026)

Entscheidung des Nutzers (25.12.2026): Office fühlt sich auf dem 486 DX-33
zäher an als auf dem DX2-66, vor allem beim Rechnen des Bilds – messen und
beschleunigen, nur auf `main` (6.8). Kein eigener 486-Weg: die Gewinne
kommen aus weggefallener Arbeit und gelten auch für den 386.

86Box, ASUS PVI-486SP3C, 32 MB, Millennium II mit `MGA.SYS`, AHA-2940U;
„vorher“ = main 783d394. Mittel in ms bis zur Ruhe (ohne Leerlauf):

| Word 6 | DX-33, 256 Farben | DX-33, True Color | DX2-66, 256 Farben | DX2-66, True Color |
|---|---:|---:|---:|---:|
| 2. Start | 4.296 -> 4.105 | 7.095 -> 5.112 | 2.192 -> 2.113 | 3.558 -> 2.605 |
| Datei öffnen | 5.710 -> 5.477 | 9.312 -> 7.275 | 2.869 -> 2.749 | 4.691 -> 3.672 |
| Bild ab | 287 -> 263 | 324 -> 277 | 149 -> 137 | 176 -> 156 |
| Bild auf | 144 -> 136 | 234 -> 196 | 77 -> 75 | 135 -> 113 |
| Pfeil ab | 70 -> 60 | 123 -> 84 | 46 -> 37 | 71 -> 48 |
| Pfeil rechts | 57 -> 45 | 116 -> 74 | 31 -> 23 | 59 -> 42 |
| Zeichen tippen | 48 -> 48 | 75 -> 60 | 26 -> 26 | 42 -> 36 |
| Neuzeichnen | 238 -> 217 | 541 -> 359 | 134 -> 120 | 279 -> 207 |

256 Farben = 640×480, True Color = 1024×768. Excel 5 und PowerPoint 4
gewinnen in 256 Farben nur 2–4 % (Excel Neuzeichnen 195 -> 190, Start und
Öffnen 2–4 %; einzelne Tasten in der Streuung): dort fällt kein einzelner
Posten auf.

- Vom Rest einer Taste in Word (60 ms) sind 24 ms Word selbst, 5 ms der
  Kartentreiber; darunter liegt keine Funktion über 4 ms.
- Der DX2-66 braucht recht genau die halbe Zeit: Office hängt hier am
  Prozessor, nicht am Bus zur Karte.
- 86Box rechnet Befehlszeiten, bildet den Cache des 486 aber wohl nicht
  genau nach (Annahme, nicht nachgesehen) – auf echter Hardware weichen die
  Werte ab.

Geprüft: RUNALL mit 4, 8, 16 und 32 Bit je Punkt bitgleich zum Stand davor
(je 13 Protokolle), Bildschirm nach dem Messlauf in Word (True Color, bis
auf Schreibmarke und Uhr) und Excel (High Color) gleich (QEMU); Word, Excel
und PowerPoint in 86Box auf dem 486, Word auch auf dem 386DX/40 mit 8 MB und
ET4000/W32i: Neuzeichnen 439 -> 406 ms, 2. Start 11,1 -> 10,8 s; Blättern
und Tasten streuen dort um mehr als den Unterschied (Auslagerung und
Hintergrundarbeit von Word), langsamer wurde keine Zeichenroutine.

## Kopieren von CD und auf HPFS (24.12.2026)

Vom Nutzer angeregt (Office von CD auf HPFS), Umbau per Entscheidung des
Nutzers in 6.7 und 5.7; nur die Platzsuche auch in 6.6.1 und 5.6.1.

- **Platzsuche HPFS** (`alloc_run`, ifs/hpfs.c): suchte für jede neue
  Datei Byte für Byte über `bit_at`; jetzt überspringt sie belegte Bytes
  am Stück im geladenen Bitmap-Sektor.
- **Zerstückelung auf HPFS** (`alloc_more`, hpfs.c; auch 5.6.1/6.6.1):
  schrieben mehrere Programme zugleich, wurde jedes Anhängen ein eigener
  Bereich, und nach 480 kam „Datenträger voll“ (COPY 8 MB neben drei
  XCOPY: schon vorher 395 Bereiche, mit dem schnelleren Kopieren voll).
  Hat eine Datei mehr als acht Bereiche und ist der Platz dahinter
  belegt, geht es 512 KB weiter in einem Lauf von mindestens 128 KB:
  jetzt 13 Bereiche.
- **HPFS liest voraus**: `do_read` meldet die folgenden Sektoren des
  Bereichs in `DH_BLKREAD` (BX Bits 8–15), vorher ein Auftrag je Sektor.
- **CD** (`cd_ra`, kernel/cdra.c): Dateidaten 32 KB je Befehl, einzelne
  Blöcke (Verzeichnisse, Deskriptoren) in 8 gemerkte Blöcke, sonst warf
  jedes Öffnen den Datenpuffer weg. Beides gilt höchstens 2 s und nicht
  über einen Lesefehler hinweg. `AHA154X.SYS` meldet jetzt
  `DRV_CNT_CDRUN`.
- **Zurückschreiben** (`bc_gather`, cdra.c): bis zu 16 auf der Platte
  benachbarte Sektoren über einen eigenen 8-KB-Puffer (unter 4 MB RAM
  4 KB) in einem Auftrag. Alle Blöcke sind dabei belegt (ref Bit 7), das
  Geändert-Bit fällt vorher; nach einem Fehler schreibt `bc_wb` einzeln.
  Gemeinsame Teile des Caches in `kernel/bcache.h`.
- `far_cpy` in hpfs.c und iso9660.c wortweise.

86Box 386DX/40, 4 MB, AHA-154xC, CD 8x (Sekunden bis Programmende):

| | vorher | jetzt |
|---|---|---|
| CD lesen, 8 MB | 9,3 | 7,9 |
| FAT schreiben, 8 MB | 29,5 | 15,5 |
| HPFS schreiben, 8 MB | 25,3 | 11,0 |
| HPFS lesen, 8 MB | 10,7 | 5,4 |
| CD -> HPFS, 8 MB | 20,4 | 14,0 |
| CD -> HPFS, 100 Dateien zu 12 KB | 25,1 | 5,7 |
| CD -> FAT, 100 Dateien zu 12 KB | 7,3 | 4,8 |

Geprüft: QEMU (IDE) und 86Box 386DX/40 mit vier gleichzeitigen XCOPY
(CD -> FAT und HPFS, FAT -> HPFS), Inhalte gleich, `hpfsck.py` und
`fsck.fat` ohne Fund.

## Gemusterte Flächen (27.12.2026, B28)

Anlass: Vergleich von `MGA.SYS` mit dem X11-Treiber der Matrox. Gezählt
wurde zuerst, was die CPU noch zeichnet, obwohl die Karte maßgeblich ist
(`docs/GUI-NATIV.md` „Die Karte zeichnet selbst“): in Word 6 je Bild 0–7 %
der Zeit, in gewöhnlichen Excel-Tabellen 0–1 %. Nur deckende 8×8-Muster
fielen auf. Blockmodus, weitere Rasteroperationen und Linien auf der Karte
lohnen nach diesen Zahlen nicht. (Schräge Linien zeichnet die Karte seit 6.9
trotzdem, Wunsch des Nutzers: `docs/DDI.md` „Schräge Linien“.)

`pat_card` schickt eine Kachel (bis 32×8 Punkte) wie ein Bitmap und lässt
die Karte sie verdoppeln, erst nach rechts, dann nach unten. Das geht mit
jedem Treiber, der `DDIC_COPY` meldet. Unter 1.024 Punkten, ohne
`DDIC_COPY` und bei Mustern mit Rasteroperation bleibt es bei der CPU.

86Box P3B-F, Millennium II, 1024×768 High Color, Millisekunden (Median,
wo nicht anders genannt):

| | vorher | jetzt |
|---|---|---|
| Excel 5, Tabelle mit Mustern, neu zeichnen | 80 | 21 |
| dieselbe Tabelle, Pfeiltaste (Mittel) | 75 | 9 |
| PowerPoint 4, Vorlage KAROB (Farbverlauf), neu zeichnen | 87 | 53 |
| PowerPoint 4, KACHELNB | 105 | 72 |
| PowerPoint 4, FACKELB (fast einfarbig) | 86 | 78 |

PowerPoint setzt Farbverläufe aus gemusterten Streifen zusammen. Folien
ohne Verlauf und die Gliederung ändern sich nicht.

Geprüft: Musterbilder (Farbe, Schwarzweiß, Schraffur, Ursprung, Clipping,
Rollen, verschobene Fenster) auf der Karte und mit `GUIKARTE=0` punktgleich
in 86Box auf Millennium II (8/16/32 Bit), S3 Trio3D/2X (8/16), Cirrus
GD5446 (16), Mach64 GX (16) und ET4000/W32p (8); RUNALL in QEMU mit 16
Farben 0 ungeklärt, in 86Box mit 256 Farben gleich wie vorher.

## Word-Start mit vielen Schriften (25.12.2026, B27)

Anlass: Videos des Nutzers vom 486 (PVI-486SP3C, DX-33, 128 MB, HPFS).
Word stand nach dem Öffnen des Fensters 3 bis 5 s mit leeren Leisten und
halbem Menü da. Unsere Messungen davor hatten nur die mitgelieferten
Schriften; mit den Schriften von Office und den Core Fonts (66 Dateien)
zeigte sich dasselbe. Speicher, Platte und Dateisystem spielten beim
zweiten Start keine Rolle.

- `struct face` hält die rohen Maße aus `head`, `hhea`, `OS/2` und bei
  fester Breite den Vorschub der `0` (`face_mass`, gelesen beim Suchen der
  Schriften, gespeichert in `FONTS.LST`, Kennung `ATFL2`). `rf_load` ohne
  Zeichentabelle braucht die Datei damit nicht mehr.
- `tt_nurmass`: für `EnumFonts` richtet `tt_realize` nur die Maße im
  Platz `NRF` ein und verdrängt keine benutzte Schrift. Diese Schrift darf
  nicht in die Merkliste `tt_memo`.
- `tt_adv` ab 32 Punkten je em: hinten, aber kein Bild. Die Druckerschrift
  von Word (10 Punkt bei 300 dpi) passte mit ihren Bildern nicht in ihr
  Fach in `GLYPHS.DAT` und wurde nach jedem Start neu gerechnet.
- `f_rd`: vier Puffer zu 1 KB statt einem zu 512 Byte (halb so viele
  Leseaufrufe beim Rastern).
- `GLYPHS.DAT` gilt, solange die Quellen des Rasterers gleich bleiben
  (`ATDOS_TTSUM` aus build.sh), nicht mehr nur für einen Bau.

86Box 486 DX-33, 128 MB, HPFS, Millennium II, True Color 1024×768, 66
Schriftdateien, Sekunden:

| | 6.7 (Build 2555) | jetzt |
|---|---|---|
| Word, erster Start nach dem Einschalten | 10,5 | 6,5 |
| Word, zweiter Start | 9,2 | 4,7 |
| davon Fenster halb gezeichnet | 2,7 | 0,5 |
| Dokument öffnen (Word neu gestartet) | 12,0 | 5,2 |

Geprüft: RUNALL in 4, 8, 16 und 32 Bit wie vorher; `EnumFontFamilies` und
`GetCharWidth` aller Schriften für Schirm und Drucker samt einem Bild
danach Byte für Byte gleich.

## Office-Start gegen NT 3.51 (29.12.2026, B31)

Anlass: Beim Vergleich mit Windows NT 3.51 auf derselben Maschine (86Box,
486 DX4-100, 32 MB, Millennium II, 640×480 in 256 Farben) brauchte AT-DOS
für Start und Öffnen zwei- bis dreimal so lange. Was die Zeit kostete:

- **Druckerbild**: `CreateDC` für den Drucker löschte jedes Mal die ganze
  Seite. Das macht jetzt erst `StartDoc`. Neue Bitmaps wurden zweimal
  gelöscht (Kernel und `CreateBitmap`).
- **Dateisuche**: Word fragt beim Start einige Hundert Mal nach denselben
  Namen, viele gibt es nicht. Der Kernel merkt sich 128 Suchen
  (`docs/DATEISYSTEME.md` „Gemerkte Suchen“).
- **Lesen**: Dateidaten gingen Cache -> DMABUF -> Programm in Stücken zu
  512 Byte, jetzt direkt aus dem Cacheblock (`bc_copy`). Die Zielseiten
  werden vorher angefasst: ein Seitenfehler mitten im Kopieren könnte das
  Cachefenster umlegen. Sprungindex für vier Dateien statt einer.
- **Segmente nachladen**: `sa_mk`/`sa_discard` legen das Fenster einmal um
  statt je Seite, INVLPG nur für vorhandene Seiten. `np_read` liest den
  Kopf eines Moduls nicht mehr je Segment und die Relokationen in Stücken
  zu 4 KB.
- **Symbolleisten von Excel** (RLE-Bitmaps): Läufe am Stück statt Punkt für
  Punkt. **Typbibliothek**: `fn_at`/`var_at` gingen die Kette je Eintrag
  von vorn durch.
- **Schriftbreiten**: `GetCharWidth` hintete bei Schriften ohne `ATwd` (alle
  von Microsoft) jedes Zeichen der Druckerschrift. Die Breite steht in
  `hdmx` und gilt ab der Größe in `LTSH` linear gerundet (`lt_adv`).
  Zusammengesetzte Zeichen nehmen Breite und Schwelle vom Teil mit
  `USE_MY_METRICS`. Gegen `hdmx` nachgerechnet: neun Schriften, sechs
  Abweichungen bei rund 40.000 Werten. Nebenbei stimmt damit die Breite
  der Umlaute und Akzentbuchstaben (é war in Arial 40 einen Punkt
  schmaler als e).

Millisekunden bis zur letzten Bildänderung, auf beiden Systemen dieselben
53 Schriftdateien (16 von NT, 37 von Office; Wunsch des Nutzers):

| | vorher | jetzt | NT 3.51 |
|---|---|---|---|
| Word, erster Start nach dem Einschalten | 3933 | 1571 | 957 |
| Word, zweiter Start | 1618 | 1038 | 654 |
| Word, Dokument öffnen | 6442 | 2077 | 943 |
| Word, Bild ab | 765 | 261 | 95 |
| Word, Eingabe | 59 | 45 | 41 |
| Excel, erster Start nach dem Einschalten | 1368 | 992 | 1759 |
| Excel, zweiter Start | 1027 | 664 | 671 |
| Excel, Mappe öffnen | 3359 | 2148 | 1335 |

Mit nur 16 Schriften kommen auf beiden Systemen fast dieselben Zahlen
heraus: die Zahl der Schriften spielt für den Vergleich keine Rolle.

Auf dem P3B-F (233 MHz, dieselbe Karte, 37 Office-Schriften) startet Word
in 732 statt 1.131 ms, beim zweiten Mal in 382 statt 618 ms. Die 515 und
276 ms aus B24 waren anders gemessen, kein Rückschritt: die 6.7 kommt in
diesem Aufbau (ohne Office-Schriften) auf 892 ms, der jetzige Stand auf 628.
Auf dem 386DX/40 mit 4 MB: erster Start 25,0 -> 17,4 s, zweiter
20,6 -> 12,5 s.

Der erste Word-Start nach dem Einschalten hängt daran, ob die gerechneten
Zeichen schon in `GLYPHS.DAT` stehen (geschrieben nach 5 s Ruhe oder beim
Beenden). 86Box rechnet Cache- und TLB-Verluste nicht mit, das begünstigt
NT eher.

Geprüft: RUNALL in 8 und 32 Bit samt Bildern Zeile für Zeile gleich;
QEMU FAT16 und FAT32 mit zwei gleichzeitigen `XCOPY`, Umbenennen, Löschen,
langen Namen, `SUBST` und `DELTREE` mit denselben Ausgaben wie vorher,
Inhalte verglichen, `CHKDSK /F` und `fsck.fat -n` sauber; 86Box: 486,
386DX/40 mit 4 MB (Word ganz durch), 386SX mit 2 MB (Kopieren, CHKDSK,
DOS-Box), P3B-F; Word und Excel auch mit `SET WIN16PROC=1`.
Offen: Dokument öffnen und Blättern in Word (Zeichen neuer Größen werden
noch gerechnet), Mappe öffnen in Excel.

## Neuzeichnen gegen Windows 3.11 (29.12.2026, B32)

486 DX4-100 (86Box, Millennium II, 640×480, 256 Farben), dieselben
Schriften, Word 6 und Excel 5. Die Zeit verteilte sich auf viele kleine
Stellen, keine davon über ein Zehntel. Geändert, der Größe nach:

- **Schriftsuche** (`tt_find1`, `tt_realize`): Word fragt je Leiste
  dutzendfach nach einer fetten Schrift, jedes Mal wurden alle Schriften
  mit `fstricmp` verglichen. Jetzt zuerst das erste Zeichen, und die
  normale Schrift zu einer fetten ist gemerkt (bis sich `tm_gen` ändert).
- **Text auf der Karte** (`acq_str`): fertig gerasterte Zeichen einer Zeile
  gehen am Stück in die Bitmap, ein und zwei Byte breite Zeichen über
  `orb1`/`orb2`, statt je Zeichen durch `bits_draw`.
- **Verknüpfungen** (`rop_and` usw.): ab dem 386 je zwei Worte auf einmal.
  Masken mit ganzen Bytes (Symbole) rechnet `fast8` gleich ins Ziel.
- **Handles** (`dptr`, `onew`): Lage des DC aus einer Tabelle statt mit
  Multiplikation, freie Plätze ab dem niedrigsten möglichen (`ob_lo`).
- **Fensterliste** (`sib`, `wscan_kid`), **Regionen** (`rn_scan`),
  einfarbige Flächen, `rp`, `ladd` und Maßstab 1:1 ohne Umrechnung.
- `GetKeyState` fragt die Umschalttasten nur noch für die Feststelltaste ab.

Millisekunden je Vorgang, Zeichen schon in `GLYPHS.DAT`:

| | vorher | jetzt | Windows 3.11 |
|---|---|---|---|
| Word, Fenster neu zeichnen | 100 | 84 | 61 |
| Word, Bild auf | 93 | 62 | 62 |
| Word, Bild ab | 106 | 97 | 134 |
| Word, Pfeiltaste | 25,5 | 24,6 | 17,9 |
| Excel, Fenster neu zeichnen | 56 | 47 | 29 |
| Excel, Bild ab | 17,8 | 15,7 | 12,7 |
| Excel, Bild auf | 15,7 | 13,6 | 8,3 |
| Excel, Pfeiltaste | 9,9 | 8,7 | 4,8 |

Datei öffnen und Pfeil rechts in Word bleiben im Rahmen der Schwankung
gleich. Vom Neuzeichnen verbraucht das Programm selbst rund 27 ms (Word) und
11 ms (Excel). Der Rest verteilt sich weiter auf viele Funktionen; offen ist
noch die Uhr (`GetTickCount` geht über das Kernel-Gate, rund 7 % einer
Pfeiltaste in Excel), weil Ring 3 in 6.x keine Kernelseite lesen darf.

Geprüft: Win16-Testreihe in QEMU mit 16 und 256 Farben, alle Protokolle und
Bilder gleich; 86Box P3B-F mit zufälligen Zeichenaufträgen Punkt für Punkt
gleich (Millennium II in 8, 16 und 32 Bit, S3 Trio64 in 8 und 16 Bit, Cirrus
GD5434), ebenso 386DX/40 mit GD5434 am ISA; Word und Excel auf dem 486.

## Access-Setup auf dem 386 (31.12.2026, B33)

Anlass: Das Setup von Access 2.0 sei auf dem 386DX/40 mit 8 MB träge,
vor allem das Kopieren. Gemessen in 86Box (386DX/40, 8 MB, AHA-154xC,
ET4000/W32i, CD 8x), Zeiten am emulierten Taktzähler.

**Gegen Windows 3.11 auf derselben Maschine** (Dateien des Setups auf
der Platte, `SETUP /A`, vom Start des Kopierens bis zur letzten Meldung):
Windows 473 s, AT-DOS 6.10 vor den Änderungen 462 s. Die Vorbereitung bis
zum ersten Dialog von CD: Windows 14,3 s, AT-DOS 16,2 s.

**Wohin die Zeit geht** (Vollinstallation von CD, Profil über das ganze
Kopieren): 84 % rechnet das Setup selbst, es entpackt seine Dateien.
5 % wartet auf CD und Platte, 7 % braucht der Kernel, der Rest ist die
Oberfläche. Mehr als ein Zehntel ist hier also nicht zu holen.

Drei Bremsen waren unnötig:

- **CD-Größe** (`kf_cd_read`, kernel/cdra.c): Das Setup fragt je Datei
  nach CD-Laufwerken (INT 2Fh/1500h). Die Antwort las den Deskriptor mit
  32 KB am Stück und warf damit die vorausgelesenen Daten der gerade
  gelesenen Datei weg, 75-mal. Jetzt liest sie nur den einen Block.
- **Suchlauf im Platten-Cache** (`mod_mount_`, kernel/modfs.c): Jedes
  Öffnen auf einer CD suchte den ganzen Cache nach Sektoren einer
  Diskette ab, bei 8 MB über 3 s in Summe. CDs stehen nicht im
  Platten-Cache; der Lauf bleibt den Disketten mit Dateisystem-Modul.
- **Seite -> Adresse** (`PG_LIN`, kernel/mem.h): `<< 12` auf 32 Bit
  übersetzt Watcom in eine Schleife mit zwölf Durchläufen, bei jedem
  Zugriff auf den Cache. Jetzt `SHLD`/`SHL`, das ist auch kürzer (KTEXT2
  197 Byte, KTEXT5 175 Byte weniger).

Ergebnis (dieselbe Installation, gemessen an gleichen Lesestellen auf der
CD): Kopieren 359 -> 353 s, 507 statt 620 CD-Befehle; Vorbereitung bis zum
ersten Dialog 16,7 -> 16,4 s. 6.8.3 und 6.9 liegen gleichauf mit dem Stand
davor.

Geprüft: 86Box wie oben (Setup bis „Windows neu starten“); QEMU:
`kern/kopie.sh` (3, 4, 16 MB), `scsi/vm.sh` mit AM53C974 und CD,
CD-Wechsel zwischen zwei `DIR` und `COPY` (Inhalt gleich), DOS-Box
(`box/dos.sh`), Oberfläche.

**Pause nach dem Kopieren**: Danach schreibt das Setup hundertmal in
INI-Dateien, und jedes Mal wird die Datei neu angelegt. Die Suche nach
freiem Platz begann an der eben freigegebenen Stelle und lief dann Cluster
für Cluster über `fat_raw` durch die 80 MB davor kopierter Dateien. Jetzt
überspringt `fat_belegt` (kernel/fat.c, FAT16 und FAT32) alles Belegte in
den zwei geladenen FAT-Sektoren in einer Schleife; dieselbe Stelle wird
gefunden wie vorher. Vom letzten Lesen auf der CD bis zur Prüfung der
Programmgruppe: 25,6 -> 16,3 s. Davon hat jedes Programm etwas, das auf
einer vollen Platte kleine Dateien schreibt.

Geprüft: 86Box wie oben; QEMU: `fat/alle.sh` (`fsck.fat` sauber), dazu
zwei lückenhafte Platten (FAT16 12 MB bis zum letzten Cluster voll, FAT32
40 MB), alle Dateien danach gleich.

Nicht umgesetzt: im Hintergrund von der CD vorauslesen, während das
Programm rechnet (höchstens 4 %, braucht einen eigenen Kernel-Task), und
größere Schreibaufträge (rund 1 %).

## Plattenaufträge über 8 KB (01.01.2027, 6.10)

Bis dahin las und schrieb der Platten-Cache höchstens 16 Sektoren je Auftrag.
In einer VM kostet jeder Auftrag einen Übergang zum Wirt und einen Interrupt.

- **Schnittstelle:** In `count` ist über 63 kein Platz. Ein Treiber meldet die
  größere Zahl bei `DRV_INIT` zusätzlich in `lba` (`DRV_BIGCNT` = 64 Sektoren,
  32 KB); in `count` bleibt der Wert für ältere Kernel. Treiber ohne diese
  Angabe laufen wie bisher.
- **Treiber:** MPTSCSI, PVSCSI, MEGASAS (über `scsihull.h`), NVME (bei kleinerer
  Grenze der Karte, MDTS, 16), VIOSCSI, VIOBLK, AHCI. Die letzten drei
  schrieben bisher jeden Sektor einzeln, sie melden jetzt auch
  `DRV_CNT_WMULTI`. Seit demselben Tag auch IDE und die SCSI-Karten AHA154X,
  AIC7XXX, BUSLOGIC und NCR8XX sowie USB-Sticks (unten). AHA1740, AM53C974,
  QLOGIC und die Karten ohne Busmaster bleiben bei 8 KB.
- **Kernel** (`kernel/cdra.c`): `hd_ra` und `bc_gather` tauschen ihren 8-KB-Puffer
  beim ersten großen Auftrag gegen einen mit 32 KB (`big_buf`), nur ab 16 MB
  RAM. Sonst ändert sich am Speicher nichts. Mehr als 32 KB brächte wenig und
  kostete zusammenhängenden Speicher unter 16 MB.
- **Vorauslesen:** `fat_read` liest bei fortlaufendem Lesen (ab 4 KB je Aufruf)
  auch über das Ende der Anforderung hinaus, solange die Cluster aufeinander
  folgen (`ra_max`). `HPFS.IFS` fragt bis 64 Sektoren an, und nach einem
  kürzeren Auftrag nach 4 statt erst nach 16 Sektoren wieder. Für die Module
  erkennt der Kernel fortlaufendes Lesen (`seq_ra`, `kernel/modfs.c`) und nennt
  in `IFSM_READ` mit `n`, wie viel sie voraus holen dürfen; bisher nutzt das nur
  `HPFS.IFS`.
- **Fehler:** Scheitert ein großer Auftrag, liest und schreibt der Kernel wie
  bisher einzeln weiter.

Gemessen in QEMU ohne KVM, 32 MB RAM, MPTSCSI, 42 MB gleichzeitig in beide
Richtungen zwischen FAT16 und HPFS (`tests/durchsicht/scsi/gross.sh`), Zahl der
Aufträge:

| | vorher | jetzt |
|---|---|---|
| FAT16 lesen | 5.610 | 1.604 |
| FAT16 schreiben | 4.324 | 1.234 |
| HPFS lesen | 10.973 | 1.797 |
| HPFS schreiben | 6.829 | 1.891 |

VIOBLK, 3,6 und 4,5 MB schreiben (`vm.sh`): 7.101 und 8.863 Aufträge vorher, 154 und
183 jetzt. Geprüft nur in QEMU: alle sieben Treiber (Inhalte gleich, `fsck.fat`,
`hpfsck.py`), 15 Lese- und 15 Schreibfehler mitten in großen Aufträgen ohne
Datenverlust, IDE mit 4 MB und MPTSCSI mit 8 MB mit so vielen Aufträgen wie
vorher. 86Box hat keinen dieser Controller.

Gemessen in VMware Fusion (Build 3558, MPTSCSI, 193 MB, in Klammern vorher):
vom Netz nach C: 8,0–8,1 s (9,0–9,2), C: nach NUL 2,0–2,2 s (2,4), C: nach C:
4,5 s (5,0), zum Netz 6,7–7,1 s (7,4–7,5); Interrupts der Platte beim Schreiben
6.450 statt 24.100. Beim Lesen waren es noch 16 KB je Auftrag: HPFS las nur, was
COPY verlangt (16 KB), FC in 4-KB-Stücken. Seit dem Nachtrag mit `seq_ra` (HPFS,
QEMU, Zahl der Aufträge):

| | vor 6.10-Umbau | Build 3558 | jetzt |
|---|---|---|---|
| `COPY` 24 MB nach NUL | 2.944 | 1.473 | 741 |
| `FC /B` zweimal 24 MB | 11.659 | 11.653 | 1.502 |

`FC /B` brauchte in Fusion mit Build 3558 8,8–9,5 s statt 7,5–7,8 s. In QEMU war
Build 3558 dabei nicht langsamer als der Stand davor, und auf HPFS schickt FC in
beiden gleich viele, gleich große Aufträge.

Nachgemessen in Fusion mit Build 3562 (HPFS, 193 MB, MPTSCSI, in Klammern Build
3558): C: nach NUL 1,7–2,1 s (2,0–2,2) mit 6.080 Interrupts (11.950), C: nach C:
4,1–5,0 s (4,5–4,7) mit 12.300–12.500 (18.900), `FC /B` 3,8–4,0 s (8,9–9,0) mit
12.000 (94.000). `AHCI.SYS` (AHCI 1.3): C: nach SATA 4,2–5,1 s, zurück
4,8–5,4 s, SATA nach NUL 2,4–2,8 s, rund 6.000 Interrupts, also 32 KB je
Auftrag. Sieben Kopien gleich, auch nach einem Kaltstart, CHKDSK ohne Fehler.
`FORMAT` ohne `/Q` prüfte da noch in 4-KB-Stücken (unten).

**USB-Sticks** (`USBSTOR.SYS`, 01.01.2027) und andere Wechselplatten mit FAT.
Auf ihnen verzögert der Kernel nichts, damit nach jedem Aufruf alles auf dem
Stick steht, auch wenn ihn jemand ohne Abmelden zieht. Deshalb ging bisher jeder
Sektor einzeln hinaus. Jetzt schreibt `fat_write` ganze Sektoren desselben Aufrufs
am Stück (`rem_write` in `kernel/cdra.c`, auch über aufeinander folgende
Cluster), weiter sofort und vor FAT und Verzeichnis. Scheitert das, kommt der
alte Weg Sektor für Sektor; meldet der Treiber „gewechselt“ oder „abgezogen“,
bricht das Schreiben gleich ab, damit nichts auf dem nächsten Medium landet.
32 KB liegen nicht über den Grenzen, die Linux für heikle Geräte führt (meist genau
64 Sektoren, nachgelesen in `unusual_devs.h`), nur IBM RSA2 bekommt 8 Sektoren. Lehnt
ein Gerät große Aufträge ab oder bricht zweimal hintereinander dabei ab, bekommt
es bis zum nächsten Einstecken nur noch 16 Sektoren.

| FAT32, 4-KB-Cluster, in Sekunden | lesen | auf den Stick |
|---|---|---|
| QEMU EHCI, 6 MB, vorher | 0,82 | 13,7 |
| jetzt (19.023 -> 2.834 Schreibaufträge samt 2,5 MB in 6 Dateien) | 0,28 | 2,1 |
| QEMU OHCI, vorher / jetzt | 2,3 / 0,7 | 40,1 / 6,0 |
| QEMU UHCI, vorher / jetzt | 6,9 / 5,7 | 42,4 / 11,2 |
| QEMU xHCI, vorher / jetzt | 0,56 / 0,22 | 8,8 / 1,5 |
| 86Box P3B-F, PIIX4-UHCI, 4 MB, vorher / jetzt | 6,5 / 4,8 | 54,1 / 12,6 |
| ... 168 Programme mit XCOPY auf den Stick, vorher / jetzt | | 52,7 / 20,5 |

Geprüft: QEMU (`usb/stick.sh`) an allen vier Controllern, mit 8 MB RAM und `/NOIRQ`,
16 Lese- und 20 Schreibfehler, Abziehen beim Schreiben und Wiederstecken, dazu
Treiber, die große Aufträge ablehnen bzw. halb fertig abbrechen; 86Box P3B-F
(`box/stick.sh`) an der PIIX4-UHCI und der OPTi-OHCI. Alle Dateien gleich,
`fsck.fat` sauber. In QEMU am EHCI bemerkt das System das Abziehen mitten in einem
Auftrag erst nach der Frist von 30 s, wie vorher.

**FORMAT ohne /Q und CHKDSK /R** (01.01.2027). Beide lesen das ganze Laufwerk
mit `DosRead` in Stücken von 4 bis 9 KB. Liest ein Programm so der Reihe nach,
holt jetzt der Kernel bis 32 KB voraus (`dasd_read` in `kernel/cdra.c`, ab 16 MB
RAM) und reicht ganze 2-KB-Blöcke ohne Umweg aus dem Cache weiter. Die
Programme blieben, wie sie sind; es gilt für FAT16, FAT32, HPFS, ext2/ext3 und
alle, die ein Laufwerk roh lesen. Scheitert ein großer Auftrag, liest der Kernel
das Stück in Aufträgen von höchstens 2 KB, um den schlechten Sektor herum
einzeln: gesperrt wird weiter genau der defekte Cluster (HPFS: Sektor). In dem Stück versucht er es dann nicht noch
einmal groß, sonst liefe jeder Auftrag davor wieder durch alle Versuche des
Treibers.

| in Sekunden | vorher | jetzt |
|---|---|---|
| QEMU AHCI: FORMAT FAT16 200 MB | 8,1 | 3,9 |
| FAT32 300 MB | 18,5 | 6,5 |
| HPFS 100 MB | 7,4 | 2,2 |
| `CHKDSK /R` auf den ersten beiden | 17,7 | 9,1 |
| Leseaufträge zusammen | 174.480 | 37.522 |
| 86Box P3B-F, IDE-DMA, FORMAT FAT16 128 MB, ohne Suchzeiten | 8,4 | 7,3 |
| ... Platte „1997_5400rpm“ | 19,1 | 21,5 |
| 86Box 386DX/40, 4 MB, PIO, FAT16 29 MB, 5400rpm | 35,3 | 33,7 |

Mit der langsamen Platte bremst die Scheibe; 86Box zählt dort Lesen und
Übertragen nacheinander (wie oben beim Lesen nach NUL), eine echte Platte liest
währenddessen weiter. An echter Hardware nicht gemessen. Geprüft:
`platte/format.sh` in QEMU an AHCI und IDE mit je sieben unlesbaren Sektoren auf
FAT16, FAT32 und HPFS, auch zwei im selben Cluster und mehrere im selben
32-KB-Stück: gesperrt ist genau dasselbe wie vorher; ext2 ohne Fehler.

**IDE.SYS** (01.01.2027), DMA und PIO. Gemessen in 86Box mit
`tests/durchsicht/box/platte.sh`, FAT16, Platte „1997_5400rpm“ (mit
Suchzeiten) bzw. „ramdisk“ (nur CPU und Befehle), Sekunden und CPU-Last:

| | lesen nach NUL | auf derselben Platte kopieren, CHKDSK | `FC /B` |
|---|---|---|---|
| P3B-F, PII/233, 32 MB, DMA, 24 MB, vorher | 3,87 (16 %) | 34,06 (3 %) | 171,7 (1 %) |
| jetzt | 3,84 (8 %) | 16,15 (5 %) | 29,1 (6 %) |
| dasselbe ohne Suchzeiten, vorher | 1,30 (39 %) | 2,78 (46 %) | 3,72 (58 %) |
| jetzt | 1,19 (36 %) | 2,53 (41 %) | 3,24 (54 %) |
| 386DX/40, 16 MB, PIO, 4 MB, vorher | 4,43 (73 %) | 13,88 (52 %) | 14,59 (75 %) |
| jetzt | 4,37 (77 %) | 11,34 (64 %) | 15,27 (69 %) |
| dasselbe ohne Suchzeiten, vorher | 4,41 (76 %) | 9,65 (75 %) | 13,12 (83 %) |
| jetzt | 4,35 (74 %) | 9,53 (75 %) | 12,69 (80 %) |
| 386DX/40, 4 MB, ohne Suchzeiten, vorher | 4,32 (73 %) | 9,62 (77 %) | 13,03 (84 %) |
| jetzt | 4,32 (71 %) | 9,63 (76 %) | 13,03 (82 %) |

Der Gewinn kommt vom Kopf der Platte: Wer zwei Dateien abwechselnd liest oder
auf derselben Platte kopiert, springt nur noch ein Viertel bis ein Achtel so oft. Bei PIO
bleibt ein Interrupt je Sektor, dort wird nur der Befehl gespart. Unter 16 MB
ändert sich weder Tempo noch Speicher, ab 16 MB kosten die beiden größeren
Puffer bis zu 48 KB. Geprüft in QEMU (DMA und `/NODMA`, je 15 Lese- und
Schreibfehler, zwei Kopien zugleich, CD) und 86Box (Inhalte gleich). Nicht
geprüft: IDE-Steckkarten (CMD, Promise, HighPoint) und MFM/ESDI.

**SCSI-Karten** (01.01.2027): `AHA154X.SYS`, `AIC7XXX.SYS`, `BUSLOGIC.SYS`,
`NCR8XX.SYS`. NCR und AIC7XXX schrieben bis dahin jeden Sektor in einem eigenen
Auftrag, sie melden jetzt auch `DRV_CNT_WMULTI`. Gemessen wie oben, P3B-F mit
32 MB und 24-MB-Dateien, 386DX/40 mit 4-MB-Dateien, Sekunden (CPU-Last):

| ohne Suchzeiten | lesen nach NUL | kopieren, CHKDSK | `FC /B` |
|---|---|---|---|
| BT-958D, vorher | 1,37 (37 %) | 2,94 (41 %) | 4,32 (53 %) |
| jetzt | 1,13 (45 %) | 2,44 (52 %) | 3,13 (58 %) |
| NCR 53C875, vorher | 1,49 (38 %) | 10,72 (24 %) | 4,77 (40 %) |
| jetzt | 1,16 (39 %) | 2,51 (40 %) | 3,18 (55 %) |
| AHA-2940U, vorher | 2,37 (34 %) | 15,26 (89 %) | 7,02 (57 %) |
| jetzt | 1,84 (32 %) | 3,87 (44 %) | 4,53 (44 %) |
| AHA-154xC, 386DX/40, 16 MB, vorher | 2,24 (60 %) | 5,26 (63 %) | 8,98 (79 %) |
| jetzt | 2,07 (59 %) | 4,91 (65 %) | 8,05 (79 %) |
| dasselbe mit 4 MB, vorher | 2,15 (59 %) | 5,37 (64 %) | 8,91 (79 %) |
| jetzt | 2,15 (60 %) | 5,37 (66 %) | 8,92 (79 %) |

| Platte „1997_5400rpm“ | lesen nach NUL | kopieren, CHKDSK | `FC /B` |
|---|---|---|---|
| BT-958D, vorher | 3,03 (20 %) | 35,37 (2 %) | 171,6 (1 %) |
| jetzt | 4,02 (13 %) | 18,11 (5 %) | 30,4 (5 %) |
| NCR 53C875, vorher | 3,32 (10 %) | 61,41 (4 %) | 171,1 (1 %) |
| jetzt | 4,33 (11 %) | 18,26 (5 %) | 30,2 (5 %) |
| AHA-2940U, vorher | 3,26 (26 %) | 64,85 (20 %) | 64,7 (5 %) |
| jetzt | 4,89 (10 %) | 19,53 (9 %) | 31,5 (7 %) |
| AHA-154xC, 386DX/40, 16 MB, vorher | 2,23 (57 %) | 8,74 (40 %) | 10,4 (69 %) |
| jetzt | 2,56 (46 %) | 6,21 (51 %) | 11,6 (55 %) |

Eine einzelne Datei am Stück zu lesen dauert mit Suchzeiten länger (5–6 statt
7–8 MB/s am P3B-F), ohne nicht. Vermutlich liegt es an der Nachbildung: 86Box
rechnet die Zeit der Platte und die Übertragung eines SCSI-Auftrags
nacheinander, eine echte Platte liest währenddessen schon weiter. Auf echter
Hardware nicht gemessen. Geprüft: 86Box (alle Kopien gleich, CHKDSK ohne
Fehler), NCR auch in QEMU mit je 15 Lese- und Schreibfehlern und zwei Kopien
zugleich. Für die anderen drei Karten gibt es keine Fehlereinstreuung.

## DIR von CD in der DOS-Box (25.12.2026)

Vom Nutzer angeregt. `FINDENTRY` fragt nach Eintrag 0, 1, 2 …, und
`ISO9660.IFS` fing jede Frage vorn im Verzeichnis an, zählte für den
8.3-Ersatznamen noch einmal von vorn und lief den Pfad neu ab. Das DEM
fragte bei `DIR` (lange Namen, 714Eh) fünfmal je Datei. Ab neun Blöcken
Verzeichnis passte es außerdem nicht mehr in die acht gemerkten Blöcke von
`cd_ra`, dann las jede Datei das Verzeichnis neu von der CD.

- **Lesemarken** (`struct cur`, `ifs/iso9660.c`): Block, Stelle und Nummer
  des letzten Eintrags, zwei Stück (zwei Boxen gleichzeitig). Die
  Ersatznamen zählen die letzten acht Grundformen mit; ein Bloom-Filter
  (1 KB) sagt, ob eine Grundform sicher neu ist, sonst wird wie früher von
  vorn gezählt. Das letzte Verzeichnis bleibt samt Pfad gemerkt (`wp`), das
  hilft auch beim Öffnen. Gültig, solange die Prüfsumme des Primary Volume
  Descriptor (mit Erstellungsdatum) und der Stamm gleich bleiben.
- **DEM**: `both` holt langen und kurzen Namen in einem Aufruf
  (`FIND_SNAME`), `d_lfind` fragt je Datei zweimal statt fünfmal.
- **Rollen** (`vscroll`, `kernel/v86.c`): zeilenweise `rep movsd` statt je
  Zelle zwei Zugriffe mit neuem Deskriptor. Gilt für jede Ausgabe in der
  Box über das BIOS.
- **Fehler dabei gefunden**: `DIR /S` in der Box brach nach zwei
  Unterverzeichnissen mit je einem weiteren ohne Meldung ab. Das DEM hatte
  vier Plätze für Suchverzeichnisse und vergab sie reihum, der des Stamms
  ging verloren. Jetzt acht (`NSD`), fertige Suchen zuerst, dann die
  älteste. Tiefer als acht Ebenen gilt die alte Grenze.

86Box 386DX/40, 4 MB, AHA-154xC, CD 8x (Joliet), FreeCOM, Sekunden:

| | vorher | jetzt |
|---|---|---|
| `DIR`, 100 Dateien 8.3 | 5,5 | 2,1 |
| `DIR`, 100 Dateien mit langen Namen | 13,7 | 2,3 |
| `DIR`, 600 Dateien 8.3 | 107,6 | 11,7 |
| dasselbe `> NUL` | 84,8 | 5,2 |
| nur 4Eh/4Fh, 600 Dateien | 54,1 | 1,6 |

Geprüft: Listen alter und neuer Stand gleich (QEMU; Joliet, nur ISO,
Rock Ridge, ISO 9660:1999; 700 Zufallsnamen mit vielen gleichen
Grundformen; Box und CMD, zwei Sitzungen zugleich), CD-Wechsel zwischen
zwei `DIR`, `DIR /S` über 57 Verzeichnisse vollständig, Rollen
in Teilfenstern hoch und runter Byte für Byte gleich.
Offen: `COPY` mit langen Namen sucht je Datei weiter von vorn
(`d_lpath`, `stat_path`).

## Reihenfolge (Vorschlag)

1. Messplatz: PowerPoint „neue Folie“ in QEMU 4 MB mit Zählern
   (`sa_outs`/`sa_ins`, Schreib-/Leseaufträge), Stichproben (B1).
2. A1 (Platz behalten) – größter erwarteter Gewinn bei der Auslagerung,
   rein im Kernel, gut messbar (Schreibaufträge).
3. C1 (Luft im ersten Codesegment, kleine sichere Änderung).
4. Nach Profil B2/B6, dann A2, A3.
5. D2 messen, D3 – erledigt (16.12.2026).
