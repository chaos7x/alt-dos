<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Optimierungsliste (Schritt 2 des Fahrplans)

Stand 16.12.2026 (A1, A5, B1, B7, B8, C1 erledigt, D2 für DOS-Boxen). Auftrag des Nutzers (13.12.2026, freigegeben mit dem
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
| A2 | `sa_out`/`swap_run_alloc(1)` | Jede Seite bekommt einen einzelnen Platz irgendwo in der Datei; Zurückholen liest Seite für Seite (`swap_page_io(…, 1)`), je eine Umdrehung Wartezeit auf der 5400er-Platte. | Nachbarseiten desselben 64-KB-Platzes zusammen auslagern (Lauf in der Datei), beim Fehler den Lauf auf einmal lesen (Vorauslesen bis 4 Seiten, nur wenn sie im selben Lauf liegen). | mittel | nein |
| A3 | GUI.EXE selbst | GUI.EXE (924 KB, davon ~800 KB Code in 12 Segmenten) lädt der Kernel-NE-Lader; ihr Code geht wie Daten in die Auslagerungsdatei. Office-Code wird dagegen verworfen (`SEG_DISCARD`). | GUI.EXE-Codesegmente ebenfalls verwerfbar melden (Nachladen aus GUI.EXE über den Kernel-Lader, ohne `np_load` der GUI). Mit A1 kleinerer Gewinn; zuerst messen, wie viel GUI-Code ausgelagert wird. | mittel–hoch | ja (5.x verwirft Code schon) |
| A4 | Speicherbedarf GUI/Win16 | Noch nicht gegen Windows 3.1 gemessen. | Messen: freier Speicher und Arbeitsmenge (`MEM`, PROCFS `sa_res`/`sa_swp`/`sa_outs`/`sa_ins`) nach Start, nach PowerPoint, nach neuer Folie; gleiche Schritte in Windows 3.1 (HEAPWALK/`GetFreeSpace`). Daraus die großen Posten (Tabellen der GUI, Schriften, Caches) ableiten. | keins | – |
| A5 | `gui/gdi.c` Symbol-Cache `icc_get` | 46 KB fest, auch auf 2–4 MB. | **Erledigt** (16.12.2026): beim ersten Symbol nach `GetFreeMemInfo` – unter 6 MB 8 statt 24 Einträge (15 statt 46 KB). QEMU 4 MB: Programm-Manager mit 9 Symbolen, Fensterwechsel zeichnet alle richtig (Ring läuft über). | niedrig | ja |

## B. Rechenzeit der Win16-Schicht (PowerPoint: ~10 s)

| # | Stelle | Befund | Vorschlag | Risiko | 5.x |
|---|---|---|---|---|---|
| B1 | Profil | **Erledigt** (16.12.2026): `SET PROFILE=ON` + `SET PROCFS=P:` (Ring `P:\PROFILE`, 100 Hz, 163 s), Auswertung `tools/profsym.py`; statische Funktionen über `wcc -d1` + `wdis -s`. 86Box 386DX/40 4 MB, PowerPoint 4.0 legt in Schleife neue Folien an: von 6.825 belegten Stichproben 2.980 im Bitblt-Kern (`blt_i` 988, `fast_row` 935, `rowput` 609, Stauchen 256, `ropb` 113), dann `gfx_fill` 693, `gdi_patbits` 308, `gdi_save` 255, `clip_window` 221, `sys_bitmap` 185, `__U4M` 144. Der allgemeine Weg von `blt_i` lief für SRCPAINT (EEh) mit 16 Farben je Bildpunkt (`rowget`/`ropb`/`rowput`). | – | – |
| B7 | `gui/gdi.c` `blt_i`: BitBlt mit zwei Operanden in 16 Farben | Siehe B1: Rasteroperationen mit Quelle und Ziel (SRCPAINT, SRCAND, SRCINVERT, MERGEPAINT …) gingen Bildpunkt für Bildpunkt, nur reines Kopieren hatte den Ebenenweg `fast_row`. | **Erledigt** (16.12.2026): `fast_row78` – Ebene für Ebene byteweise (8 Bildpunkte), Quelle/Ziel/Muster vorher und Ergebnis nachher über die 7/8-Vertauschung (`m78`, wie `w78` je Bildpunkt), Rasteroperation je Byte (`rop8`, häufige direkt, sonst `ropb`). Nur ungestreckt, 4 Ebenen (Quelle 4 oder 1 Ebene), Zeilen bis 84 Byte, sonst der alte Weg. R_GDI in QEMU gleich wie vorher (37 ungeklärt wie zuvor, meist Ellipsen und Nullstift). 86Box 386DX/40 4 MB PowerPoint, gleiche Folienzahl je Fenster: Bitblt-Kern 2.980 -> 1.255 Stichproben (`blt_i`+`rowput`+`rowget` 1.662 -> `fast_row78`+`m78`+`rop8`+`blt_i` 302). | niedrig | ja |
| B8 | `gui/gdi.c` `fast_row`/`fast_row78`: Quellzeile ausrichten | Nach B7 größter Posten: die Schleife, die die Quellzeile auf das Bytegitter des Ziels schiebt – mit Bereichsprüfung je Byte; Symbole liegen ab ihrem Ursprung an beliebiger Stelle (Anfang links außerhalb der Zeile), so lief fast alles über den geprüften Weg. | **Erledigt** (16.12.2026): `src_align` – nur die Randbytes mit Prüfung, die Mitte ohne, ausgerichtet am Stück (`fmemcpy`), verschoben über ein 16-Bit-Wort (16 statt ~28 Befehle je Byte). 2 Mio. Zufallsfälle gegen die alte Schleife gleich (gcc), R_GDI 16 und 256 Farben gleich. 86Box 386DX/40 4 MB PowerPoint: Ausrichten 492 -> 272 Stichproben, Bitblt-Kern 1.670 -> 1.227. | niedrig | ja |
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
| C2 | `gdt_build` | 855 B | Läuft nur beim Start (Real Mode, vor dem Umschalten) – nach ITEXT. Fernaufruf aus start.asm im Real Mode prüfen. | mittel |
| C3 | `load_driver`, `drv_unload`, `drv_fapi` | 2,5 KB | DEVLOAD/Entladen selten – nach KTEXT5 | niedrig–mittel |
| C4 | `box_ctl`, `box_reuse`, `box_cp`, `load_com`, `load_cm`, `load_img` | 2,8 KB | Box-Start nach KTEXT3/4 (v86) | niedrig–mittel |
| C5 | `fapi_inner` | 13,4 KB | seltene Fälle (Laufwerksverwaltung, Loop, Druckerports) in Fernfunktionen auslagern | mittel |

Ziel: 4–6 KB Luft im ersten Segment. Jede Verschiebung mit dmpobj-Prüfung
(nur eigene nahe Aufrufe), `initcheck.py`/`wrapcheck.py`, QEMU und
86Box-Start.

## D. Gleitkomma

| # | Befund | Vorschlag |
|---|---|---|
| D1 | Kein AT-DOS-Programm rechnet mit `float`/`double` (nur `gui/odisp.c` über `#pragma aux` mit x87 für VARIANT). Watcom `-fpi` würde die Emulator-Bibliothek ziehen, die es ohne C-Laufzeit (`-zl`) nicht gibt. | Für eigene Programme nichts zu tun; Regel in CLAUDE.md: Gleitkomma nur über den Kernel-Emulator (D3). |
| D2 | **Teil erledigt** (15.12.2026, 86Box 386DX/40 ohne 387): eine DOS-Box brach schon bei der üblichen FPU-Probe (FNINIT/FNSTSW) mit #NM ab. Jetzt setzt kmain ohne 387 MSW.EM, `v86.c` `esc_len` überspringt ESC-Befehle in V86 und DPMI wie echte Hardware ohne 387 (Probe meldet „keine FPU“, Test `\DEMO\FPUPROB.COM`). Offen für FAPI/Win16: Ohne Koprozessor bricht der Kernel jedes Programm ab, das einen x87-Befehl ausführt (`fpu_nm` -> 1, MSW.EM bleibt 0). WIN87EM in GUI.EXE nimmt immer einen Koprozessor an (`__Win87EmInfo`, `fp_int` schreibt INT 34h–3Dh in echte Befehle um). Alle 86Box-Testmaschinen haben einen 387 – ein 386SX ohne 387 (Untergrenze!) ist ungeprüft. Excel, Graph, PowerPoint rechnen mit Gleitkomma. | Erst prüfen: 386DX in 86Box ohne 387, Excel und PowerPoint starten. |
| D3 | Windows 3.1 emuliert über WIN87EM (nur INT-34h-Form). | **Emulator als nachladbares Modul** (z. B. `EMU387.SYS`, nur geladen ohne FPU): Kernel setzt MSW.EM, `exc7` gibt den Befehl an das Modul. Hilft FAPI-Programmen, Win16 (auch direktes x87) und DOS-Boxen. In C, eigene Arbeit (Linux math-emu ist 32-Bit-Assembler und GPLv2-only). Größerer Brocken – Konzept zur Freigabe. |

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

## Reihenfolge (Vorschlag)

1. Messplatz: PowerPoint „neue Folie“ in QEMU 4 MB mit Zählern
   (`sa_outs`/`sa_ins`, Schreib-/Leseaufträge), Stichproben (B1).
2. A1 (Platz behalten) – größter erwarteter Gewinn bei der Auslagerung,
   rein im Kernel, gut messbar (Schreibaufträge).
3. C1 (Luft im ersten Codesegment, kleine sichere Änderung).
4. Nach Profil B2/B6, dann A2, A3.
5. D2 messen, D3 als Konzept vorlegen.
