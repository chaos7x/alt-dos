<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Kernel (5.x)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

- TEMP/TMP (Wunsch des Nutzers): Kernel setzt sie neben COMSPEC/PATH in
  der Systemumgebung auf X:\TEMP (Startlaufwerk; Start von Diskette und
  C: eingehängt -> C:), nur wenn CONFIG.SYS sie nicht per SET setzt;
  CMD /P macht DosMkDir(%TEMP%). Bisher nutzt kein AT-DOS-Werkzeug
  temporäre Dateien (Pipes laufen im Kernel) – gedacht für DOS-Box/
  Compiler.

- Strg+Alt+Entf ist zweistufig: Die Taste setzt `reboot_count`, der
  Scheduler schließt beim nächsten Durchlauf alle Dateien, ruft `blk_flush()`
  und startet neu; IRQ 0 startet nach 5 s trotzdem neu. Läuft GUI.EXE im
  Vordergrund, geht die Taste seit 5.7 zuerst an sie (`vio_gui_key` in
  vio.c, `KEY_CTRLALTDEL`, ebenso Strg+Umschalt+Esc als `KEY_TASKMGR`);
  der Tastenring `kbd_buf` ist dafür global. Zweiter Druck binnen 3 s
  oder bei noch ungelesener Taste: sofort wie bisher. Ungelesen nach 10 s
  schaltet `vio_flush` um (Task-Manager nach 3 s auf TASKMAN); läuft der
  Scheduler nicht mehr, zählt IRQ 0 `gk_cad` 11 s herunter und setzt
  `reboot_count` – `kbd_get` löscht `gk_cad`, sobald die GUI liest.

- 287 je Task (in QEMU geprüft): Der 286 setzt bei jedem Hardware-
  Taskwechsel MSW.TS – vorher führte daher jeder 287-Befehl eines
  Programms zu #NM und Abbruch. Jetzt `exc7` (start.asm): CLTS,
  `fpu_nm()` (kernel.c) speichert den Zustand des bisherigen Besitzers
  (`fpu_owner`, FNSAVE 94 Byte im Segment `subst_sel`, `TX_FPU`) und lädt den eigenen
  bzw. FNINIT beim ersten Mal (`fpu_used`); ohne 287 Abbruch wie bisher.
  `fpu_pm_init` beim Start: MSW.MP (auch WAIT prüft TS), FSETPM (der 287
  muss den Protected Mode kennen), IRQ 13 frei. `irq13`: Port F0h
  beschreiben (sonst hält das AT-Latch BUSY und der nächste 287-Befehl
  wartet ewig), aus Ring 3 wie Ausnahme 16 „#MF Koprozessorfehler“ –
  Programm wird beendet. `task_end` -> `fpu_task_end` (Besitz weg,
  `fpu_reset` = CLTS, FNINIT, TS wieder setzen). Demo `\DEMO\FPUTEST
  Start Schritte [/W] [/E]`: zählt im 287 abwechselnd +1/-1 mit DosYield
  dazwischen; zwei gleichzeitig (Stapeldatei mit `start fputest 100
  300000 /w` + `fputest 7 300000`) – Gegenprobe ohne Tausch meldet FEHLER
  bei Schritt 1. `/E`: 1/0 mit unmaskierter Ausnahme -> Abbruch, 287 geht
  danach weiter. Vom Nutzer auf dem SCAT (287XL) bestätigt: 300.000
  Schritte OK, `/e` dreimal hintereinander jeweils #MF. QEMU löst IRQ 13
  nur beim ersten Mal aus (IGNNE nach dem Schreiben auf F0h) – Eigenheit
  von QEMU, nicht des Kernels. Auf dem 286 dauern 300.000 Schritte
  einige Minuten.

## Schreibfehler bis zum Programm (5.8, 28.12.2026, aus 6.8)

Festplatten schreibt der Kernel verzögert, `DosWrite` meldet Erfolg, sobald
die Daten im Cache liegen. Scheiterte das Schreiben danach, verwarf `bc_wb`
den Block, das Programm erfuhr nichts: COPY meldete „1 Datei(en) kopiert“,
MOVE löschte die Quelle, und das Laufwerk bekam beim Herunterfahren sein
Sauber-Bit. Jetzt führt `kernel/werr.c` (KTEXT3) Buch:

- `vol[].werr` zählt je Laufwerk, was verloren ging, `files[].werr` ist der
  Stand, den das Programm kennt. Weichen sie ab, meldet das nächste
  `DosWrite`, `DosClose` oder `DosBufReset` einmal `FAPI_ERR_WRITE` (FFF0h,
  OS/2 und DOS: 29) – jeder zum Schreiben offenen Datei des Laufwerks.
- `DosBufReset` (77h) schreibt alles und leert den Schreib-Cache der
  Platten; `BUFR_COUNT` für Programme, die schon geschlossen haben (XCOPY,
  COPY mit Platzhaltern, FM, WINFILE), `BUFR_LAST` für die Meldung der
  Oberfläche. MOVE, FM und WINFILE löschen die Quelle erst, wenn die Kopie
  auf der Platte ist (`copy_sync` in util.c).
- `vol[].wbad`: kein Sauber-Bit mehr, bis CHKDSK /F oder FORMAT das Laufwerk
  mit Sperre beschrieben hat und alles ankam. CHKDSK (`UFAT`, `UHPFS`) trägt
  „sauber“ erst nach `all_written` ein, sonst ERRORLEVEL 3.
- `DRV_FLUSH` liefert ein echtes Ergebnis (`lba` = Einheiten), SCSI über
  `drivers/scsisync.h`. „Befehl unbekannt“ ist kein Fehler.

Anders als auf `main`: kein `DH_BLKSYNC` (5.x hat kein ext), alles läuft
unter `klock`. Disketten schreibt der Kernel nach jedem Aufruf, der Fehler
kommt direkt aus `DosWrite`.
