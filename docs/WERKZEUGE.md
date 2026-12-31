<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Werkzeuge und Befehlsinterpreter (5.x)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

- Dateimanager `FM.EXE` (`apps/task_fm.c`, Wunsch des Nutzers „so etwas wie
  der Norton Commander“ – eigener Entwurf, kein Nachbau; in QEMU geprüft):
  Ansicht (Wunsch des Nutzers „so wie beim echten NC“): Fenster ab Zeile 0,
  Pfad mittig im oberen Rahmen (aktiv: cyan hinterlegt), Spalten Name
  (8.3 als „NAME     EXT“, lange Namen gekürzt mit »), Größe (ohne
  Punkte, Verzeichnisse ►VERZ◄/►HOCH◄), Datum, Zeit mit gelben Köpfen und
  ╤/│/┴-Strichen, Kurzanzeige unter ╟──╢, Befehlszeile R-2, Tastenleiste
  (Ziffer weiß auf schwarz, Text schwarz auf cyan, 6 Zeichen).
  Vollbild über VioGetBuf/VioShowBuf wie EDIT, zwei Fenster (`struct
  panel`, je 350 Einträge + 8-KB-Namenspool, Shellsort, Verzeichnisse
  zuerst, versteckte/System seit 5.7 gezeigt, Alt+. blendet sie aus wie
  mc), Knöpfe in Dialogen mit Tab/Pfeilen und Enter (5.7), Befehlszeile und Programme
  über `COMSPEC /C` im Verzeichnis des aktiven Fensters (VioSetMode(0)
  davor, danach VioSetMode(1), MouOpen neu, alles neu einlesen), CD in der
  Befehlszeile wechselt das Fenster. Kopieren/Löschen von Bäumen über
  `walk_tree` (`copy_visit`/`del_visit`), Verschieben auf demselben
  Laufwerk per DosMove, sonst kopieren + löschen. Alt+F1/F2: der
  Tastaturtreiber liefert Alt+F-Taste als normalen Scancode (nicht 68h/
  69h wie das BIOS) -> `KbdShift()` prüfen. Zahlen ohne 32-Bit-Division
  (`fmt_num` über Zehnerpotenzen).
  Betrachter F3 (Wunsch des Nutzers: wie mcview, nur Verhalten nach-
  gebaut): 32-KB-Fenster in einem DosAllocSeg-Segment, `vb(off)` lädt
  nach. Lehre: DosRead liest nur ins eigene DS (der Puffer ist nur ein
  Offset) – in fremde Segmente über einen DS-Puffer kopieren, sonst
  überschreibt der Kernel Programmdaten. Text mit Umbruch (`vnext`/`vprev`,
  CR LF nach genau 80 Zeichen ist kein Umbruch) oder waagerecht blättern,
  Hex (16 Byte je Zeile), Suchen (Text ohne Groß/klein, Hex-Bytes) mit
  Hervorhebung, Gehe zu Zeile/0x-Offset, Prozent ohne 32-Bit-Division.
  Dialoge mit Mausknöpfen (`buttons`/`button_hit`); `box()` hat einen
  eigenen Puffer, weil der Text des Dialogs oft in `line` steht (Fehler
  vom Nutzer gemeldet). Vom Nutzer in 86Box bestätigt: Kopieren und
  Verschieben, CHKDSK danach ohne Fehler.
  Abbrechen (Wunsch des Nutzers): `abort_check` (Esc oder Klick auf den
  Knopf im Fortschrittsfenster, Rückfrage) zwischen Dateien und über den
  neuen util-Rückruf `copy_abort` auch zwischen den 4-KB-Blöcken von
  copy_file (gibt -8, das Ziel wird gelöscht); `op_abort` statt op_err,
  Verschieben löscht die Quelle nur, wenn alles ankam. Vom Nutzer in 86Box
  bestätigt: Abbruch mitten in NWIND.MDB (Access) – die halbe Datei ist
  weg, vorher Kopiertes bleibt.

- DISKCOMP, COMP, REPLACE, EXPAND (in QEMU geprüft): DISKCOMP wie
  DISKCOPY (Quelle in 64-KB-Segmente, mehrere Durchgänge, ein Laufwerk
  mit Wechsel; Seriennummer 27h–2Ah im Bootsektor wird übergangen), COMP
  (Muster auf Datei 2 übertragen, `apply_pat`), REPLACE (/S über
  walk_tree im Ziel), EXPAND (SZDD: Kopf `SZDD 88 F0 27 33`, 'A', letztes
  Zeichen, Größe; LZSS 4 KB, Fenster mit Leerzeichen, Start 4096-16;
  getestet mit einer in Python gepackten Datei mit Rückverweisen; bei
  mehreren Quellen erst zählen, dann prüfen, ob das Ziel ein Verzeichnis
  ist). COMPRESS (Wunsch des Nutzers): eigener LZSS-Packer, Hash der
  3-Byte-Anfänge mit Ketten (48 Schritte), Treffer höchstens so lang wie
  der Abstand (sonst läse der Entpacker gerade Geschriebenes); /R ->
  letztes Zeichen '_'; Größe wird am Ende per DosSeek in den Kopf
  geschrieben. Geprüft: Hin und zurück mit EXPAND + COMP, und ein
  unabhängiger Python-Entpacker liefert das Original.

- CUT (Wunsch des Nutzers, „wie unter Linux“; in QEMU gegen GNU cut auf
  dem Host verglichen): -c/-b/-f, -d, -s, --complement,
  --output-delimiter=, Listen N/N-M/N-/-M; Zeilen bis 4 KB (länger wird
  gekürzt), CR LF bleibt erhalten, ^Z beendet. Testfalle q.py: `|` ist
  auf der deutschen Tastatur AltGr+< (`alt_r-less`).

- HEAD, TAIL, WC, UNIQ, TR (Wunsch des Nutzers, GNU-Vorbild; in QEMU mit
  den GNU-Werkzeugen auf dem Host verglichen – gleich bis auf CR LF und
  die Spaltenbreite von WC): gemeinsamer gepufferter Ein-/Ausgabeteil
  `apps/textin.h` (per `#include`, je 2 KB; `ti_num`/`ti_file` nur mit
  `TI_NUM`/`TI_FILE`, sonst W202). TAIL liest durch einen 64-KB-Ring
  (DosAllocSeg). Lehre bei `tail -f`: die Dateigröße steht je offenem
  Handle (`struct ifs_file`), Angehängtes eines anderen Tasks sieht ein
  offenes Handle nicht – TAIL öffnet daher alle 500 ms neu und springt
  per DosSeek an die alte Stelle (wie `tail -F`).

- Stapelsprache (Wunsch des Nutzers: komplett, MS-DOS 6.22 + OS/2 CMD;
  in QEMU geprüft): `cmd_for` (FOR %v/%%v IN (...) DO, Platzhalter über
  DosFindEntry, nur sichtbare Dateien, nicht schachtelbar), `run_chain`
  (& && || ^, statt execute_line in Hauptschleife, Stapel und /C;
  && prüft ERRORLEVEL 0, nicht gefundener Befehl setzt ERRORLEVEL 1),
  `setlocal`/`endlocal` (Umgebung + aktuelles Verzeichnis in DosAllocSeg,
  bis 4 tief, Ende der Stapeldatei räumt auf), EXTPROC (erste Zeile),
  GOTO :EOF, Strg+C: SIG_BREAK-Handler während Stapeldateien bzw. Kind
  mit Rückgabewert 255 -> „Stapelverarbeitung abbrechen (J/N)?“ (vor der
  nächsten Zeile; `ran_prog` wird am Anfang und Ende jeder Stapeldatei
  gelöscht – sonst fragte der nächste Aufruf, Fehler vom Nutzer gemeldet)
  (`batch_abort` über alle Ebenen), TRUENAME (Pfad normalisieren, SUBST
  und JOIN auflösen), BREAK/VERIFY (nur Merker), CHCP (437), CTTY
  (Handles 0–2 auf das Gerät, `read_line_tty`), KEYS ON/OFF/LIST, LH,
  DETACH (EXEC_BG). Argumente in "..." bleiben ein Wort. COMMAND ist bei
  ~62 KB (cbuf auf 4 KB verkleinert) – auf „mehr als 64 KB“ achten.

- ANSI wie OS/2 fest in der Bildschirmausgabe statt ANSI.SYS (Wunsch des
  Nutzers, in QEMU geprüft): `tty_char` -> `ansi_char` (vio.c) wertet in
  jeder TTY-Ausgabe (DosWrite auf die Konsole, VioWrtTTY) ESC[ Zeile;Spalte
  H/f, n A/B/C/D, s/u, J (ganz löschen), K und m (0/1/22/5/25/7/8/30–37/39/
  40–47/49) aus; Tastenbelegung (`p`, auch mit "..."), Modi (h/l, `=`/`?`)
  und anderes ESC x werden geschluckt. Je Sitzung `attr` (Textfarbe, auch
  für Löschen und Rollen), `ansi`, Zustand/Parameter. Vorgabe ANSI ON,
  `ANSI [ON|OFF]` (ANSI.EXE, FAPI 4Eh VioSetAnsi, 2 = abfragen), OFF setzt
  die Farbe zurück. COMMAND: `PROMPT $E` = ESC (`$e[1;33m$p$e[0m$g`).
  Vom Nutzer in 86Box bestätigt: farbiger Prompt geht.

- XCOPY setzt wie NT das Attribut Schreibgeschützt am Ziel zurück, `/K`
  behält die Attribute (vom Nutzer gemeldet: Kopien von CD waren alle
  schreibgeschützt – ISO9660.IFS meldet jede Datei mit R). COPY, MOVE und
  FM übernehmen ohnehin keine Attribute.
  Ziel mit Platzhaltern (vom Nutzer gemeldet: `XCOPY … C:\X\*.*` legte
  ein Verzeichnis `*.*` an, MD ebenso): XCOPY nimmt das Verzeichnis davor,
  `*.BAK` u. Ä. gilt als Muster für die Namen (`apply_pat`, namepat.h);
  fat.c `name_for` lehnt `"*?/:<>|\` und Steuerzeichen in langen Namen ab
  (8.3 prüfte to83 schon). MD meldet wie MS-DOS „Verzeichnis kann nicht
  erstellt werden“. In QEMU geprüft.
  Gerätenamen (Liste vom Nutzer, wie MS-DOS/Windows): CON, PRN, AUX, NUL,
  COM1–9, LPT1–9, auch mit Endung, sind als Datei- und Verzeichnisname
  verboten – kernel.c `res_name` in CREATE (nach `dev_name`: echte
  Geräte öffnen weiter), MKDIR und MOVE-Ziel -> FAPI_ERR_DENIED.

- EDIT ist da (`apps/task_edit.c`): Lückenpuffer über bis zu 8
  DosAllocSeg-Segmente (512 KB, Wunsch des Nutzers: über 64 KB), erst bei
  Bedarf: Positionen 32 Bit (`tpos`, Segment = obere 16 Bit), `TBP(p)`,
  `move_to` kopiert in Läufen innerhalb der Segmente, `grow()` hängt ein
  Segment an und rückt alles hinter der Lücke um 64 KB (gleicher Offset,
  nächstes Segment). Zwischenablage bleibt bis 64 KB, Zeilennummern 16
  Bit. In QEMU geprüft (352 KB, 8.000 Zeilen: ans Ende/an den Anfang,
  tippen, Suchen bis Zeile 7.777, Strg+Y + Einfügen oben, Speichern –
  Inhalt genau wie erwartet, fsck sauber). Offen: horizontale
  Bildlaufleiste. Erledigt: Öffnen-Dialog mit Dateiliste
  (`open_dialog`, Verzeichnisse zuerst, `..`, Muster, Laufwerk `D:`),
  Nachfrage bei SIG_SHUTDOWN: Signal setzt nur `shut_req`, `getkey()`
  (statt KbdCharIn überall in EDIT) ruft `shutdown_now()` beim nächsten
  Warten; bei Änderungen `DosShutdownHold` (FAPI 37h: Sitzung nach vorn,
  `end_programs` wartet ohne Frist, solange ein Task `hold` hat; zweites
  Strg+Alt+Entf während `going_down` startet sofort neu). Danach nächster
  Schritt mit dem Nutzer absprechen. FORMAT, SYS, FDISK, DISKCOPY, SUBST, UNDELETE und SCANDISK sind da. Später (vom
  Nutzer nach hinten gestellt): DEFRAG mit Clusterkarte und Verzeichnissen.
  MODE COM/LPT (in QEMU mit `-serial file:`/`-parallel file:` geprüft):
  FAPI 4Ah DosComCtl stellt den UART ein (Teiler aus Tabelle, LCR) bzw.
  liest ihn zurück, LPT nur Wiederholen + Status. COM1-4/AUX als Geräte
  (`OF_COM`, Abfragebetrieb mit yield, Senden 30 s Frist, mit RETRY=P
  endlos; Lesen wartet bis 5 s aufs erste Zeichen). Belegt ein Treiber den
  IRQ des Ports (COM1/3: 4, COM2/4: 3 – z. B. serielle Maus), lehnt der
  Kernel ab. MODE LPT schickt SI/DC2 und ESC 0/ESC 2 an den Drucker.
  In 86Box vom Nutzer geprüft: `ver > com2` geht, COM1 mit serieller Maus
  gesperrt, `MODE LPT1:132,8,P` meldet „Drucker: bereit“.
  DEFRAG (in QEMU an einer absichtlich fragmentierten Diskette geprüft,
  danach fsck sauber, Inhalte gleich; vom Nutzer in 86Box an einer
  Diskette bestätigt, 4 Dateien verschoben, CHKDSK danach ohne Fehler): `apps/ufat_defrag.c`, Belegung als
  Bitmap in `used`, Dateien (Eintragssektor, Startcluster, Länge) in einem
  DosAllocSeg-Segment; Reihenfolge kopieren -> FAT -> Eintrag -> alte
  Kette frei. UFAT ist knapp an 64 KB (VCHUNK auf 16 gesenkt) – beim
  Bauen auf „mehr als 64 KB“ achten, build.sh bricht dann still ab.
  Drucker (Nutzer hat keinen, gehört aber rein; in QEMU mit `-parallel
  file:` geprüft): `dev_name()` in OPEN/CREATE erkennt PRN/LPT1-3/NUL
  (Basisname, Endung egal), `OF_LPT`/`OF_NUL`, Ports aus dem BIOS-
  Datenbereich (`bios_ports`, start.asm). `lpt_write` wartet auf BUSY mit
  `yield()`, Status Bit 5/3 -> FAPI_ERR_NOTREADY (0xFFF9), HT_DEVICE.
  PRINT: Schlange `\DOS\SYSTEM\PRINT.QUE` („Gerät Pfad“ je Zeile),
  Hintergrund-Task `PRINT /WORK` über EXEC_BG, läuft-Merker PRINT.LCK
  (offen gehalten -> DosCreate meldet INUSE); prüft vor jedem 2-KB-Stück,
  ob seine Zeile noch vorne steht (/T, /C). util `same()` vergleicht nur
  das erste Wort – für ganze Zeilen eigener Vergleich.
  Mehrere Programme zugleich (28.12.2026, main 648239d1): Wer die Schlange
  ändert, öffnet sie allein (`pq_open` in `apps/printq.h`) und liest und
  schreibt mit demselben Handle; die anderen warten, statt sie bei
  `FAPI_ERR_INUSE` für leer zu halten (vorher brach ein laufender Druck
  ab, Aufträge gingen verloren). In QEMU geprüft.
  Drucker nicht bereit (aus, Papierende): bis 14.12.2026 begann der
  Hintergrund-Task nach 5 s den ganzen Auftrag von vorn – schon
  Gedrucktes kam doppelt. Jetzt schickt er nach 5 s nur den Rest des
  Stücks (kurze Schreibvorgänge zählen mit). Startet der Hintergrund-
  Task nicht (wenig Speicher), druckt der Aufruf selbst („drucke im
  Vordergrund“). Rückport main 0493834/9f04c0f; in QEMU geprüft
  (`-parallel file:`, zwei Dateien, Ausgabe byte-gleich).
  MSD (in QEMU geprüft): FAPI 49h DosSysInfo – start.asm fragt im Real
  Mode 286/386 (FLAGS Bit 12–15), Koprozessor (FNINIT/FNSTSW; 287 oder
  387-Kern wie 287XL über +inf = -inf nach FNINIT, nur beim 287 gleich), INT 11h,
  BIOS-Datenbereich (COM/LPT), BIOS-Datum/Modellbyte ab; der Kernel sucht
  in F000 und C000:0000–07FF den Namen (`rom_str`: „(C)“/„Copyright“ vor
  „BIOS“ vor dem längsten Text, mit Leerzeichen, ohne '%'). 386 und 486
  unterscheiden ginge nur mit 32-Bit-Befehlen – Anzeige „80386 oder neuer“
  (MSD, SYSINFO, UNAME teilen die Quelle mit main, wo der Kernel einen 486
  als `cpu` = 4 meldet; Text für `cpu` = 3 über `T386` je nach `CPU386`).
  `MSD /S` Bericht, sonst Vollbild mit Knöpfen.
  UNDELETE (in QEMU geprüft): Verteiler `task_undel.c` -> `UFAT X:
  /UNDELETE \Pfad\Muster [/LIST] [/ALL]` (`apps/ufat_undel.c`), ohne
  Löschschutz wie MS-DOS 5: Startcluster frei -> Startcluster + nächste
  freie Cluster nach Größe. SCANDISK (Entscheidung des Nutzers: gehört in
  CHKDSK, wie NT): `CHKDSK /R` = /F + Oberflächentest (`apps/ufat_scan.c`):
  freie defekte Cluster FFF7h, belegte verlegt (Vorgänger in der FAT
  suchen, neuer Cluster, Unlesbares als Nullen), erster Cluster einer
  Datei nur gemeldet. `SCANDISK.EXE` ruft `CHKDSK X: /F /R`. In QEMU mit
  `blkdebug` (Lesefehler auf festen Sektoren einer IDE-Testplatte)
  geprüft, danach fsck sauber.
  SUBST (in QEMU geprüft): `subst_drv[]`/`subst_sel` in kernel.c,
  `resolve()` = `resolve_v()` (Sicht des Programms) + `subst_map()`;
  CHDIR speichert die X:-Sicht, prüft am Ziel. FREESPACE und LABEL-Lesen
  nehmen das Ziel (`subst_real`), DosOpenDrive/QFSInfo lehnen SUBST-
  Laufwerke ab (CHKDSK/FORMAT also auch). Initialisierung ganz am Anfang
  von kmain – sonst zeigt jedes Laufwerk auf A: (statische Null).
  Disketten (Wunsch des Nutzers: „old-school“, alle Formate bis 2,88 MB),
  in QEMU geprüft: `floppy.c` neu – A:/B: aus CMOS 10h (B: ist Geräte-
  nummer 1, `IS_FLOPPY(dev)` = `blk[].drv < 0`, `floppy_lazy` Bit 0/1),
  Formattabelle `fmts` (Rate, GAP3, Format-GAP, Doppelschritt, ED mit
  PERPENDICULAR MODE 12h), Erkennung: READ ID je möglicher Rate + letzter
  Sektor der Spur 0 lesbar (QEMU prüft die Rate bei READ ID nicht), ohne
  Diskette Controller-Reset (`ctl_reset`). Wechselleitung DIR Bit 7 (Typ 1
  = 360-KB-Laufwerk hat keine: jedes Mal neu erkennen). Spurpuffer 18 KB
  über `kseg_dma` (doppelt belegen, Stück ohne 64-KB-Grenze), Spur einer
  Seite mit einem Befehl lesen, Schreiben verzögert bis `fd_sync` – das
  läuft in `fat_flush`, nach DASD-Schreiben, in `blk_flush` und nach jedem
  FAPI-Aufruf mit Sperre (`fapi_dispatch`); vor dem Lesen einer Spur wird
  Geändertes zuerst geschrieben. Motoren 3 s nach dem letzten Zugriff aus
  (`fd_tick` im Scheduler). FAPI 46h DosFmtTrack (FORMAT ohne /Q, DISKCOPY
  formatiert beim Kopieren). In QEMU geprüft: Lesen/Schreiben aller fünf
  Formate (auch 360 KB im 1,2-MB-Laufwerk), FORMAT 1,44/2,88, DISKCOPY
  A: A: mit 2 MB RAM (mehrere Durchgänge) und A: -> B: 2,88 MB mit /V.
  QEMU kennt keine unformatierten Disketten und keinen Doppelschritt
  wirklich – beides nur in 86Box prüfbar.
  Vom Nutzer in 86Box bestätigt (SCAT, zwei 1,44-MB-Laufwerke): B: wird
  erkannt, `DISKCOPY A: B: /V` kopiert.
  FDISK (apps/task_fdisk.c), in QEMU geprüft: Menü wie MS-DOS 5/6
  (anlegen primär/erweitert/logisch, aktiv, löschen, anzeigen, nächste
  Platte), `/STATUS`, `/MBR` (Startcode aus build/mbrcode.h = mbr.asm).
  Start von logischen Laufwerken und LBA (Rückport main 6838a30/b27f2df,
  14.12.2026; Startsektoren gleich wie main bis auf Kopf/OEM):
  `boot/mbr.asm` folgt bei aktiver erweiterter Partition der EBR-Kette
  (höchstens 32 Glieder, erstes mit 80h), liest hinter Zylinder 1023 per
  INT 13h/42h (DAP auf dem Stapel), sonst CHS; `hdboot.asm` ebenso.
  Kernel `rm_read` (start.asm, Vorladen im Real Mode) bekam denselben
  LBA-Weg (`geo_lba` aus INT 13h/41h, `geo_dap`) – vorher fand preload
  hinter Zylinder 1023 keine CONFIG.SYS. FDISK: aktive Partition per
  Nummer (primär) oder Buchstabe (logisch), Status „A“ bei logischen
  Laufwerken, primär aktiv löscht EBR-Kennungen, ersetzt auf Wunsch
  fremden MBR-Startcode. SYS setzt Byte 28 (Partitionsanfang) absolut
  („Partitionsanfang im Bootsektor berichtigt“). Geprüft in QEMU: Start
  vom logischen Laufwerk (die leere primäre Partition wird D:), Wert 63
  in Byte 28 -> „ATDOS.SYS fehlt“, nach SYS startet es, FDISK hin und
  zurück mit Neustart, logisches Laufwerk bei Sektor 17.000.000 (LBA,
  CHKDSK und fsck sauber); 86Box asus386 386DX/40 mit AHA-154xC
  (CHS-Weg): normales Abbild und Start vom logischen Laufwerk. Auf dem
  286: 86Box `mr286` (MR BIOS V1.65, 286/25, IDE 180/16/63 als Typ 46,
  `86box/mr286.cfg`) startet beide Abbilder (normale Partition und
  logisches Laufwerk), VER/DIR/CHKDSK sauber, je ~30 s. Der SCAT der
  Testumgebung hat keine Platte im CMOS (startet nur von Diskette).
  Kernel: FAPI 43h/44h DosDiskInfo/DosOpenDisk (OF_DASD mit f.attr =
  DASD_DISK, ganze Platte ab Sektor 0; Sperre nur ohne offene Dateien auf
  ihren Laufwerken, sperrt alle bis zum Schließen, dann vol_reset).
  Logische Laufwerke in erweiterten Partitionen (05h/0Fh, EBR-Kette)
  hängt mount_disk nach den primären ein („logisch n“). Ausrichtung wie
  MS-DOS (erste Partition Spur 1, sonst Zylindergrenze, EBR eine Spur vor
  dem logischen Laufwerk), Typ nach Größe (01h < 16 MB, 04h < 32 MB, 06h,
  höchstens 2 GB); 32-Bit über mul/div-Inline. Geschrieben wird sofort,
  Laufwerksbuchstaben erst nach Neustart (FDISK bietet ihn an).
  Geometrie: Erster Test in 86Box am Adaptec – MS-DOS-FDISK sah das
  logische Laufwerk nicht, weil FDISK auf der leeren Platte 16/63 annahm,
  der Adaptec aber 64/32 übersetzt (logisches Laufwerk nicht auf einer
  Spurgrenze, CHS in der EBR-Kette falsch). Jetzt wie MS-DOS/FreeDOS:
  start.asm fragt im Real Mode INT 13h/08h für 80h–83h (`bios_geo_*`),
  `disk_geo()` ordnet die BIOS-Platten über die Größe zu (Zyl×Köpfe×Sekt.
  höchstens 4 Zylinder unter der echten Größe, bei 1024 Zylindern gekappt),
  DosDiskInfo liefert heads/spt; FDISK nimmt BIOS-Geometrie, sonst die aus
  vorhandenen Einträgen, sonst 16/63 bzw. 255/63. In QEMU mit 8/32 geprüft
  (CHS = LBA in MBR und EBR). FreeDOS-FDISK (GPL) nur gelesen. Vom
  Nutzer in 86Box bestätigt: MS-DOS erkennt das mit AT-DOS-FDISK angelegte
  logische Laufwerk (D: und E: unter MS-DOS).
  Oberfläche (Wunsch des Nutzers) wie das deutsche MS-DOS-6-FDISK:
  Vollbild, zentrierte Titel, Felder in [ ] (nach „…ein:“ direkt
  dahinter, sonst Punkte bis Spalte 66), Fehler Zeile 22, „ESC drücken,
  um zu den FDISK-Optionen zurückzukehren“, Tabellen mit Laufwerks-
  buchstabe (über DosQFSInfo Start/Größe), Bezeichnung und System aus dem
  Bootsektor, eigene Bildschirme für logische Laufwerke und Plattenwechsel,
  „maximal und aktiv (J/N)“, Größe in MByte oder %, Löschen mit
  Datenträgerbezeichnung, nach Änderungen Neustart-Bildschirm. Bedienung
  nachgebildet, kein fremder Code; Copyright-Zeile weggelassen.
  Schon da: CHKDSK, XCOPY, ATTRIB, LABEL, MORE, FIND, SORT, FC, TREE,
  MOVE, DELTREE, CHOICE; VOL/DATE/TIME in COMMAND.
  Grundsatz: alles, was zur Kompatibilität gehört, wie bei MS-DOS (Namen,
  Schalter mit `/`, Meldungen, Verhalten). GNU-Vorbild nur für Werkzeuge, die
  MS-DOS nicht hatte. Wichtigste Werkzeuge für den Nutzer: `LESS` und `GREP`. `MORE` bleibt aus
  Kompatibilität (einfach, nur vorwärts, wie MS-DOS); `FIND` ebenso neben `GREP`.
  Vorbild für das Verhalten sind die GNU-Werkzeuge, besonders `less`:
  vor- und zurückblättern, Suche mit `/` und `n`, Sprung an Anfang/Ende,
  Zeilennummern – statt des einfachen MORE von MS-DOS. Nur Verhalten und
  Bedienung übernehmen, keinen GNU-Code (Lizenz offen, siehe oben).
  `DIR /P` blättert seitenweise.

- `EDIT` gehört zu den wichtigsten Werkzeugen (neben `LESS`, `GREP`).

- `COPY` mit Verketten (`A+B [Ziel]`, ohne Ziel an A anhängen) und Datum/
  Uhrzeit der Quelle (wie MS-DOS) – erledigt, in QEMU geprüft. Verketten
  binär (kein ^Z-Textmodus). `HELP Befehl` = `Befehl /?`, `HELP` zeigt
  interne Befehle und die Programme in `\DOS\COMMAND`.

- `ATSYS`: CHS-Anfang der Partition im MBR gegen die BIOS-Geometrie prüfen
  und warnen (siehe Falle oben). Erledigt: `mbr.asm` (nur `atdos-hd.img`)
  rechnet den Startsektor aus LBA und INT-13h/08h-Geometrie um, CHS aus der
  Tabelle nur als Rückfall – in QEMU mit 16/32 statt 16/63 geprüft (alter
  MBR hängt, neuer startet). Auf dem SCAT bestätigt: `atdos-hd.img` startet
  direkt am Adaptec (64/32). Ein eigener FDISK sollte denselben MBR schreiben.

- FAPI unter MS-DOS (Wunsch des Nutzers, „EXE darf größer werden“), wie
  die Family API von OS/2 mit BIND, erledigt: Programme rufen die FAPI
  über `call far [2]` (apps/fapi.h, 4 Byte); crt0 beginnt mit `jmp short`
  über den Gate-Zeiger bei Offset 2 (`dw 0, 0023h`) – crt0.o muss zuerst
  gelinkt werden. `mkfx.py --bind=dstub.bin,dstub.map`: statt tools/
  stub.asm kommt `stub/` davor (scrt.asm + fapidos.c, Real Mode, `-0`),
  aufgefüllt um BSS und 1,5 KB Stack (MZ-SS:SP zeigt ans Stubende),
  Stub-Offset 2 = Abstand zum FX-Kopf, FX-Flag `FX_FLAG_DOS`, MZ-minalloc
  bis zum Ende des 64-KB-Programmsegments. DOS lädt den ganzen Rumpf;
  der Stub nimmt das Abbild an Ort und Stelle (image_off - 64 ab CS),
  verkleinert seinen Block (4Ah), nullt BSS, trägt `gate_entry` in den
  Gate-Zeiger ein, setzt INT 23h (Strg+C nur merken) und INT 24h (ohne
  Rückfrage „Fehler“, Code merken -> NOTREADY/WP) und springt hinein.
  `gate_entry` wechselt auf den Stub-Stack und ruft `fapi_dos()`;
  Signale wie im Kernel (Rahmen merken, in sig_tramp springen,
  DosSigReturn stellt zurück). Übersetzt: Dateien (Konsole: LF -> CR LF),
  FindEntry (fortlaufend 4Fh), QCurDir, Umgebung aus dem PSP, ExecPgm
  (4Bh, .EXE anhängen, BG geht nicht), Kbd über INT 16h (Strg+C/Untbr ->
  SIG_BREAK oder Ende 255), Vio direkt in B800/B000, VioSetMode(1)
  sichert den Bildschirm, VioGetBuf als DOS-Block, Grafik über INT 10h +
  Register (Mode X wie im Kernel), Maus INT 33h, QFSInfo (MSCDEX für CD),
  SysInfo aus BIOS. Nicht: Sitzungen, Pipes, DASD, SUBST/JOIN, SetEnv,
  Tastaturbelegung, Zwischenablage (liefert 0). `BINDAPPS` in build.sh.
  Geprüft in DOSBox (Textwerkzeuge mit Umleitung; DOSBox-Shell kann keine
  `|`, ATTRIB ist dort ein interner Befehl) und DOSBox-X mit `autotype`
  und `tools/snap.asm` (TSR: F12 schreibt B800 nach SNAPn.BIN, Anzeige
  `tools/snapshow.py`): EDIT, FM (Betrachter, Befehlszeile über COMSPEC),
  LESS, GRAFIK in allen drei Modi. Unter AT-DOS unverändert.
  Strg+C und Maus unter DOS noch nicht geprüft.

## CFDISK (5.7, 23.12.2026)

Wunsch des Nutzers: ein Partitionsprogramm nach Art von cfdisk, alles auf
einer Seite. Nur die Bedienung ist nachgebildet, der Code ist eigen
(`apps/task_cfdisk.c`, `CFDISK.EXE` in `\DOS\COMMAND`). FDISK bleibt, weil es
sich wie bei MS-DOS bedient und SETUP seinen Neustart erwartet.

- **Gemeinsame Logik** `apps/partlib.c`/`partlib.h`: MBR und EBR-Kette
  lesen und schreiben, freie Lücken, Typen, Startcode, Buchstaben. FDISK
  und CFDISK linken sie; neue Regeln für Partitionen nur dort. Einträge,
  die sich nicht ändern, behalten ihre CHS-Werte und ihren EBR (vorher
  schrieb FDISK die ganze Kette neu) – wichtig für Platten von Linux mit
  1-MB-Ausrichtung. Ist die Kette länger als `MAXLOG` (24), wird die
  Platte nie geschrieben.
- **Ablauf:** Änderungen stehen nur im Speicher. „Schreiben“ sperrt die
  Platte (`DosOpenDisk`), vergleicht eine Prüfsumme der Tabelle (hat ein
  anderes Programm sie geändert, bricht es ab), schreibt erst die EBRs,
  dann den MBR, leert die Signaturen neuer ext-Partitionen und ruft
  `DosRescanDisk`.
- **Neu einlesen im Kernel** (`part_rescan`, `kernel/blkmnt.c`): erst nur
  vergleichen, welche Laufwerke es noch gibt (Startsektor, Größe, Typ);
  wird ein wegfallendes benutzt (offene Datei, aktuelles Laufwerk, SUBST,
  JOIN), ändert sich nichts und es kommt `FAPI_ERR_INUSE`. Sonst fallen
  die alten weg und neue füllen die Lücken ab C:. Beim nächsten Start
  werden die Buchstaben wie immer in Plattenreihenfolge vergeben, sie
  können dann also anders lauten. `DosOpenDisk` mit Sperre meldet die
  Laufwerke jetzt vorher sauber ab (Sauber-Kennung), damit nach dem
  Ändern niemand mehr in eine alte Partition schreibt.
- **Datenträger ohne Partitionstabelle** (27.12.2026, von `main`): Viele
  USB-Sticks und Kartenabbilder tragen das Dateisystem gleich ab Sektor 0.
  `no_table` erkennt das am BPB, `nopart` zeigt sie als „ohne Partitionen“;
  FDISK und CFDISK deuten den Startcode nicht mehr als Tabelle.
- **Auf `5.x`** ohne FAT32 und ext2 (`#ifdef CPU386`), Quellen sonst wie
  auf `main`; `CFDISK.EXE` liegt auf Diskette 2, FDISK auf Diskette 1.
- **Prüfung:** QEMU (FAT16 und HPFS anlegen, sofort formatieren und
  beschreiben, JOIN, benutztes Laufwerk löschen -> Neustart, Linux-
  Aufteilung mit `sfdisk -d` verglichen; FDISK alt gegen neu mit gleichen
  Tasten: Bilder gleich, Abbilder bis auf erhaltene EBRs gleich) und
  86Box SCAT-286 mit 4 MB (Start von Diskette, zweite IDE-Platte: anlegen,
  FORMAT, COPY, löschen ohne Neustart, `fsck.fat` sauber).

## Textprogramme in `\DOS\COMMAND` (5.10, 31.12.2026, aus 6.10)

Wie bei Windows 9x: in `\DOS` bleiben die Programme der Oberfläche, was für
die Befehlszeile da ist, liegt in `\DOS\COMMAND`.

- **Zuordnung** beim Bauen: `tools/comdir.py` sieht am fertigen Programm nach
  (FX ohne `FX_FLAG_GUI`, dazu `.CMD`). Die Listen in build.sh nennen weiter
  nur `\DOS`, ein neues Programm sortiert sich selbst ein. Eigene Aufrufe mit
  festem Pfad nennen `X:\DOS\COMMAND\NAME.EXE`.
- **Suchpfad** `X:\DOS\COMMAND;X:\DOS;X:\`; `RUN=` sucht im Stamm, in
  `\DOS\COMMAND`, `\DOS` und `\DOS\SYSTEM`. Kompatibilitätsbox:
  `X:\DOS\MDOS;X:\DOS\COMMAND`. `RBOX.EXE` liegt ebenfalls dort (Symbol
  „DOS-Box“, `PROTECTONLY=NO`, `ExitWindowsExec`).
- **Aktualisieren:** SETUP und `SYS /A` löschen die alte Fassung in `\DOS`,
  aber nur FX-Programme und inhaltsgleiche `.CMD` (`apps/cmddir.h`); Fremdes
  bleibt. SETUP stellt danach eine eigene PATH-Zeile und feste Pfade in
  `CONFIG.SYS`, `AUTOEXEC.CMD` (Sicherung `AUTOEXEC.BAK`) und `ATPROG.INI`
  um (`fix_paths`). Andere Stapeldateien mit `C:\DOS\NAME.EXE` muss man
  selbst anpassen, ein Nachsehen am alten Ort gibt es nicht.
- **Disketten:** `EXPAND.EXE` von Diskette 1 auf 6, SETUP wuchs um 1,8 KB.
- **Prüfung** (QEMU, reine Programmlogik): Einrichten von CD und allen sechs
  Disketten, Aktualisieren einer 5.10 mit altem Aufbau (eigener PATH, feste
  Pfade, fremde `FC.EXE`), dasselbe mit Umwandlung in HPFS, `SYS /A`,
  `FORMAT /S`, Box über `RBOX /C`, Symbol und `PROTECTONLY=NO`,
  Strg+Umschalt+Esc, Formatieren im Datei-Manager, Drucken aus Notizen;
  `fsck.fat` und `hpfsck` ohne Fehler.

## CMD wie NT und 4DOS (5.9, 31.12.2026, aus 6.9)

Anregung des Nutzers: 4DOS. Gelesen wurde nur dessen Handbuch, kein
Quelltext; die Stapelsprache folgt NT, damit vorhandene Dateien laufen.
Alles in `apps/task_cmd.c`, geprüft in QEMU (`tests/durchsicht/cmd/stapel.sh` von `main`,
reine Programmlogik).

**Platz.** DGROUP von CMD war voll. Verlauf (8 KB) und Tab-Liste liegen in
einem Segment (`x_sel`), das erst die erste Eingabezeile holt, `CMD /C` also
nicht; der Text von HELP ist ein eigenes Programm (`\DOS\COMMAND\CMDHELP.EXE`,
`apps/task_cmdhelp.c`). Der Stapel von CMD hat 4 KB, weil Blöcke rekursiv
laufen.

**Eingabezeile.** `hprev`/`hnext`/`hfind` gehen durch den Verlauf
(`"BEFEHL\0"…`, die ältesten fallen heraus, zweimal dieselbe Zeile
hintereinander zählt einmal). Pfeil auf merkt sich das Getippte (`hpre`) und
hält nur bei Befehlen, die so anfangen; Pfeil ab hinter dem neuesten holt es
zurück. Bild auf/ab: `hist_pick`, Liste über den ganzen Schirm
(`VioSetMode(1)`), Enter übernimmt in die Zeile, führt aber nicht aus.
`CD -` tauscht mit dem vorigen Verzeichnis (samt Laufwerk, auch nach POPD und
`X:`), `TEXTE\` als einziges Wort an der Eingabe wechselt hinein.

**Ausführen.** `chain()` arbeitet eine Zeile an Ort und Stelle ab: `&`,
`&&`, `||`, Gruppen in Klammern, IF und FOR. Der Rumpf von IF und FOR reicht
wie bei NT bis zum Zeilenende, `IF x A & B` führt B also nur aus, wenn x gilt
(bis 5.8 lief B immer); `ELSE` steht hinter einer Klammer. Fehlt die
schließende Klammer, läuft der Block Zeile für Zeile aus der Stapeldatei
(`blk_exec`, `blk_end`, `b->pos`), ohne Grenze für seine Länge; FOR setzt die
Stelle je Durchlauf zurück. Maskierte Zeichen (`^|`) reisen als 1–6
(`enc_c`) bis `execute()`.

**Stapeldateien.** `CALL :Marke` ist eine neue Ebene (höchstens 8) auf
demselben Text, `GOTO :EOF`, `EXIT /B [n]` oder das Dateiende führen zurück.
`jump` beendet nach GOTO und `EXIT /B` den Rest der Zeile, Schleifen und
Blöcke. `%*` und der volle Pfad für `%~dp0` liegen hinter dem Text im
Segment der Datei. `%ERRORLEVEL%` und `%CD%` gelten, wenn es keine Variablen
dieses Namens gibt.

**Fehlerkanal.** `2>`, `2>>`, `2>&1`, `1>&2`, `>&2`; die Meldungen von CMD
gehen über `eputs` auf STDERR, `DEL X >NUL` zeigt den Fehler also weiter.
Die meisten Programme schreiben Fehler noch auf STDOUT, dort wirkt nur `>`.
`DosDup` gibt der Kopie eine eigene Stelle in der Datei; teilen sich beide
Kanäle eine Datei, ziehen sie deshalb gemeinsam um (`joined`, `join_test`).

Anders als bei NT: `%NAME%` wird auch in einem Block erst ersetzt, wenn die
Zeile dran ist (NT: beim Lesen des ganzen Blocks); hinter einem Block über
mehrere Zeilen geht keine Pipe; `%~s1` liefert den langen Namen.
