<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Speicher, Paging und Auslagerung

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **CHKDSK vor der Auslagerungsdatei** – erledigt (25.11.2026, Auftrag
  des Nutzers): kmain merkt `boot_late`, wenn Auslagerungsdatei und LOOP=
  wegen einer Prüfung ausgelassen wurden (nicht bei einer Umwandlung –
  dort folgt ohnehin der Neustart); CMD /P ruft nach `autochk` FAPI_LOOP
  `LOOP_BOOTLATE` (3) -> `swap_loop` (swap_boot + loop_boot, aus kmain
  herausgelöst) im selben Start. Geprüft: QEMU 4 MB (Sauber-Bit gelöscht:
  CHKDSK, dann SWAPPER.DAT 7 MB und LOOP -> E:, MEM zeigt die Datei;
  danach normaler Start unverändert, fsck sauber) und 86Box 386DX/40
  4 MB mit AHA-154x (Datei zur Laufzeit über den Treiber angelegt, fsck
  sauber). Ursprünglicher Plan: ist das Sauber-Bit des Startlaufwerks
  gelöscht (`vol[].was_dirty`) oder nennt AUTOCHK.LST eine Prüfung, soll
  CHKDSK laufen, bevor SWAPPER.DAT angelegt/geöffnet und LOOP= eingehängt
  wird – und beides danach im selben Start doch noch geschehen. Heute
  (kernel.c kmain nach pn_boot, `conv_pending`) bleiben Auslagerungsdatei
  und LOOP= in diesem Start ganz zu („Prüfung beim Start – diesmal ohne
  Auslagerungsdatei und LOOP=“), CMD /P prüft erst danach (`autochk`).
  Weg zu klären: CMD /P ruft nach AUTOCHECK einen neuen Kernelaufruf
  (swap_boot + loop_boot nachholen), oder der Kernel startet die Prüfung
  selbst vor PROTSHELL wie autochk.exe bei NT.

- **Auslagerungsdatei Teil 1 erledigt** (Entscheidung des Nutzers,
  15.11.2026: gehört in 6.1, vor DoubleSpace – „fällt auf bei den kleinen
  Rechnern mit 2 bis 4 MB“; in QEMU geprüft: 4 MB – sechs FreeDOS-Boxen
  gleichzeitig (2,1 MB ausgelagert), jede danach benutzt (DIR, FreeDOS-
  MEM), alle beendet -> Datei wieder 0 KB belegt, Speicher genau wie
  vorher; XT.COM (1 MB XMS mit Mustern, dann 4 weitere Boxen, dann
  prüfen) „XMS OK“ – die XMS-Kopie über VWIN/RWIN holt ausgelagerte
  Seiten per Ring-0-Seitenfehler; XCOPY \DOS nebenbei, alle Kopien
  gleich; SHUTDOWN mit ausgelagerten Boxen, fsck sauber; zweiter Start
  nimmt die vorhandene Datei; isapc 2 MB drei Boxen (1,5 MB
  ausgelagert); 32 MB ohne Datei unverändert): `kernel/swap.c`
  (KTEXT2). Datei `SWAPPER.DAT` (versteckt+System), `SWAPPATH=[X:]\Verz
  [KB]` in CONFIG.SYS (landet in der Systemumgebung), ohne Angabe bei
  RAM <= 16 MB und Start von Platte X:\SWAP (Entscheidung des Nutzers:
  eigenes Verzeichnis – nicht im Stamm, nicht in \DOS\SYSTEM, das SYS/
  ATSYS ganz kopieren und das später schreibgeschützt werden soll;
  angelegt, wenn es fehlt, dann seit 6.9 versteckt+System; ein
  vorhandenes bleibt, wie es ist), 2×RAM, 2–8 MB, `OFF`; passt sie nicht
  auf die Platte, seit 30.12.2026 ohne Angabe 4 oder 2 MB (512 KB bleiben
  frei), sonst die Größe vom letzten Mal, zuletzt keine; SYS und ATSYS lassen
  Systemdateien aus den Unterverzeichnissen weg (falls jemand SWAPPATH
  doch dorthin legt). Nach dem Anlegen schließt swap_boot die Datei
  einmal und öffnet sie neu – sonst stand bis zum Herunterfahren 0 Byte
  mit belegten Clustern im Verzeichnis (DIR, CHKDSK). `SWAPPATH=C:\`
  (Stamm) geprüft;
  höchstens 65.532 KB. Beim Start (`swap_boot` nach der Dateitabelle):
  öffnen/anlegen über `kf_kopen` (Eintrag des Kernels, IFS_F_WRITE –
  niemand sonst kann sie öffnen, löschen, kopieren), `ifs_setsize` auf
  die Größe (Nullen, einmalig), `blk_flush`, dann `ifs_bmap` -> Bereiche
  in einem Kernelsegment (Kopf `struct swhdr`, Bereiche, Bitmap der
  4-KB-Plätze), Puffer 4 KB unter 16 MB (`kseg_dma`, ISA-Busmaster).
  E/A `kf_swap_rw` (kernel.c): direkt über den Treiber in den Puffer,
  ohne Cache, unter Treibersperre; abgelehnt, wenn der Task mitten im
  eigenen Auftrag für dieses Gerät steht. Ausgelagerter Eintrag: P = 0,
  `PTE_SWP` (400h), Platz in Bit 12–31, W/U/OWN bleiben. Auslagern
  (`swap_out(n)`, Uhr-Verfahren über das Zugriffsbit, Hand je Task/Seite
  im Kopf): erst Eintrag umsetzen (CR3 neu, wenn die laufende Box), dann
  Seite in den Puffer, schreiben, Seite frei – alles unter der Kernel-
  sperre (klock_enter zählt): wer die Seite in dem Moment braucht, wartet
  und liest danach. Nie: Seiten 0–Fh (IVT/BDA, HMA-Umlauf auf 0–64 KB),
  A0–C7, F0–10F, oberhalb 640 KB ohne PTE_OWN (EMS-Rahmen, ROM, Bild,
  dp_phys), EMS-Seiten im Rahmen (seit 22.12.2026; vorher alle EMS-
  Seiten), Seitentabellen. Auslöser: `vp_alloc`/
  `vp_alloc_hi` (Box-Speicher, 16 Seiten) und `mem_get` (Programme, n +
  16, bis 16 Runden – Segmente brauchen Seiten am Stück) nach dem Cache
  (mem_reclaim) und den geparkten Boxen. Einlagern: `swap_pf` aus
  v86_exc (#PF, vor vga_pf/rom_cow), dp_trap (DPMI) und neu aus Ring 0
  (start.asm `.k0`: Vektor 14 im Kernel -> swap_pf, eingelagert ->
  IRETD, sonst fault wie bisher); `swap_pf` sichert dabei den Deskriptor
  VWIN (alle Boxen teilen ihn, lwin legt ihn um, während man schläft).
  v86_copy (fremder Zusammenhang) holt Seiten über `swap_need`. Frei-
  geben über `pte_drop` (vp_free oder Platz frei) in v86_destroy,
  emb_unmap, dmem_unmap, UMB 11h. FAPI_MEMINFO ab CX >= 30
  (`MEMINFO_V61`) swap_kb/swapped_kb, MEM zeigt „Auslagerungsdatei n K,
  davon belegt m K“. Platz dafür: mount_disk/mount_one/nd_free nach
  `kernel/blkmnt.c` (KTEXT2; next_drive, subst_drv nicht mehr static);
  erstes Codesegment 64.872 Byte, DGROUP 65.386, KTEXT2 ~55,8 KB.
  Grenzen: Programme (Segmente) werden nicht ausgelagert (Teil 2, wie
  OS/2 1.x je Segment: Deskriptor „nicht vorhanden“, #NP beim Laden des
  Selektors; Entscheidung des Nutzers, 15.11.2026: erst auf `main`, dann
  nach `5.x` zurück für 5.4 – dort ohne Paging, der 286 kann Segmente
  auslagern; damit wird `PROTECTONLY=NO` (Kompatibilitätsbox fest im
  Speicher) auch auf 2-MB-Rechnern brauchbar). Reihenfolge nach dem
  Vorbild OS/2 1.x (`MEMMAN=SWAP,MOVE`, abgestimmt 15.11.2026): (1) Code-
  segmente verwerfen statt auslagern – neu aus der EXE laden (keine
  Schreibzugriffe; Prüfsumme beim Laden gemerkt, beim Nachladen
  verglichen – passt sie nicht, wurde die EXE überschrieben: Programm
  mit Meldung beenden); #NP fällt meist im Ring 0 beim IRET/RETF zurück
  ins Programm (irq0, FAPI-Rücksprung) oder beim Taskwechsel; (2)
  Segmente verschieben (MOVE: Lücken schließen, nur die Basis im
  Deskriptor ändern – auf 5.x das eigentliche Problem, 64-KB-Segmente
  brauchen Seiten am Stück); (3) Datensegmente in SWAPPER.DAT. Die
  Kompatibilitätsbox bleibt wie bei OS/2 1.x fest im Speicher (ihre
  640 KB im Hintergrund wegschreiben wäre Kür, später entscheiden),
  Schritt 1 und der Box-Teil von Schritt 2 erledigt (in QEMU geprüft, 4 MB:
  EDIT, FM, drei Boxen, dann 7ZA -mx=9 – über Port E9h mitgezählt:
  Code mehrfach verworfen und nachgeladen, nie gescheitert; EDIT und FM
  arbeiten danach normal; 16 MB XCOPY/Box/CHKDSK/SHUTDOWN, fsck sauber):
  `kernel/codeswap.c` (KTEXT2), `kernel/task.h` (struct task, T_*, LDT()
  aus kernel.c; task[], nldt, image_units nicht mehr static). code_note
  beim Laden (Laufwerk, Pfad, Wortsumme des Codes in einem Kernel-
  segment `cs_sel`, NTASK × 264 Byte); code_drop: Uhr-Verfahren über das
  Accessed-Bit von LDT-Eintrag 0 aller Teilhaber (nicht current, keine
  Box, nicht von Wechselmedien – Diskette/CD/ZIP/Loop, das Medium kann
  gewechselt sein), Pages frei, Eintrag P = 0, `task.code_gone`; code_np (Vektor 11,
  Fehlercode 0004h = LDT-Index 0): unter klock neu laden (oder einem
  anderen Task mit demselben Code mitgeben), Summe vergleichen, alle
  Teilhaber umsetzen. start.asm: `.k0` nimmt Vektor 11 und 14 (kx_call),
  der Ring-3-Weg prüft Vektor 11 vor dpmi_trap (Taskwechsel in einen
  Task, dessen Code weg ist – neue Tasks starten mit UCODE im TSS).
  Schritt 2 für Box-Seiten: `swap_make_run(n)` (swap.c) – Umzugs-Bitmap
  der Box-Seiten unter 16 MB (512 Byte im Segment sw_sel), ersten Lauf
  aus freien und umziehbaren Seiten suchen, Box-Seiten in Seiten
  außerhalb kopieren (`mem_alloc_out`, mem.c; `mem_used`), sonst aus-
  lagern. mem_get: unpark, swap_make_run, code_drop, swap_out. Anlass:
  ohne das scheiterte 7ZA („zu viele Dateien“ – DosAllocSeg(0) fand
  keine 16 Seiten am Stück, Auslagern gibt Seiten verstreut frei).
  Schritt 2 Rest und Schritt 3 erledigt (17.11.2026, Wunsch des
  Nutzers; codeswap.c): `seg_compact(n, cur)` – Bitmap „Seite gehört
  einem verschiebbaren Datensegment“ in einer geliehenen Seite (über
  SCRATCH2, erste 128 MB), erstes Fenster aus n Seiten, in dem alles frei
  oder verschiebbar ist; nur Segmente kleiner als n (sonst gewinnt der
  Umzug nichts – vorher blieb es bei einem 64-KB-Segment); freie Seiten
  des Fensters per `mem_take` (mem.c) festhalten, Segmente in neue Seiten
  kopieren, nur die Basis im Deskriptor ändern (img_unit bei Eintrag 1),
  Erfolg nur, wenn das Fenster danach ganz frei ist (sonst schöbe mem_get
  endlos). Verschiebbar: Eintrag 1 und DosAllocSeg-Segmente von FX-
  Programmen, keine Aliase, keine Boxen, keine Tasks mitten in einer
  Operation (`kf_in_op` – sie könnten eine lineare Adresse halten), den
  laufenden Task nur aus seg_alloc (`seg_cur`). Grundlage: der Kernel
  fasst Programmsegmente nur über Selektoren an (far_copy lädt den
  Selektor neu, Taskwechsel laden die Register aus dem TSS).
  `seg_out` (Uhr über alle Tasks/LDT-Einträge, Accessed-Bit als zweite
  Chance): Segment in k Plätze am Stück (`swap_run_alloc`, swap.c,
  `swap_page_io`), Deskriptor P = 0, base_lo = erster Platz, base_hi =
  `SW_MARK` (A5h), Seiten frei, Zähler über `kf_seg_acct`. Zurück:
  `code_np` nimmt jetzt jeden LDT-Selektor – `seg_np` lädt unter klock
  (Speicher über seg_compact/code_drop/seg_out/swap_out), Plätze frei;
  start.asm leitet auch Vektor 12 (#SS, Stapel = Eintrag 1) aus Ring 3
  und Ring 0 dorthin. Scheitert das Zurückholen (oder das Nachladen von
  Code), endet nur das Programm (`kf_abort_current`) statt Kernel-Panik
  (vorher gesehen: CMD-Code bei zerstückeltem Speicher nicht nachladbar
  -> Panik; code_load nimmt jetzt auch seg_compact/seg_out). DosFreeSeg/
  task_end geben ausgelagerte Segmente über `seg_drop_sw` frei. mem_get:
  unpark, swap_make_run, seg_compact, code_drop, seg_out, swap_out.
  Test `\DEMO\FRAGTEST [/S:kb] [/W] [/B]` (nur Platte): kleine Segmente
  mit Muster bis der Speicher voll ist, jedes zweite frei, dann 64-KB-
  Segmente, am Ende alle Muster prüfen. In QEMU (6 MB, Datei 8 MB):
  allein 16-KB-Löcher -> vorher 1, jetzt 15 große Segmente; zweite
  Sitzung hält 153 × 16 KB (/W), erste bekommt alle 64 × 64 KB, dabei
  2.108 KB ausgelagert, danach prüft die zweite fehlerfrei (zurückgeholt),
  Datei wieder 0 KB, freier Speicher wie vorher. Gegenprobe 4 MB: XCOPY
  (gleich, fsck sauber), Box, CHKDSK, EDIT. Unter 3,5 MB hat jeder Task
  nur 64 LDT-Einträge – dort wird die LDT eher voll als der Speicher.
  Nicht geprüft: 286/5.x (Rückport für 5.4), DPMI-Boxen daneben,
  verworfener Code bei geänderter EXE.
  Auslagerung unter Last (05.12.2026, Anlass: Office-4.2c-Setup auf dem
  386 mit 4 MB, in QEMU mit 4 MB nachgestellt): (1) alter Fehler, jede
  Auslagerung auf IDE – `kf_swap_rw` schickte 8 Sektoren je Auftrag,
  IDE.SYS schreibt aber nur einen; von jeder ausgelagerten Seite kam nur der
  erste Sektor an (Prüfsummen über Port E9h: Zurücklesen direkt nach dem
  Schreiben lieferte die alten Daten). Schreiben jetzt je Sektor wie
  blk_write – seit 12.12.2026 (6.6) nur noch bei Treibern ohne
  `DRV_CNT_WMULTI`: IDE.SYS (PIO je Sektor auf DRQ, DMA ohnehin am
  Stück) und AHA154X.SYS (WRITE(10) mit Blockzahl) schreiben eine
  ausgelagerte Seite in einem Auftrag. Anlass PowerPoint 4 auf dem
  386DX/40 mit 4 MB: die neue Folie lagert aus, 2648 Schreibaufträge zu
  512 Byte, auf der 5400er-Platte in 86Box je eine Umdrehung Wartezeit;
  jetzt 427 Aufträge zu ~4 KB (QEMU, `info blockstats`).
  Geprüft: QEMU (IDE PIO, fsck sauber, Folie pixelgleich), 86Box
  `n386q` (AHA-154xC, 4 MB) und `n386i` (dieselbe Maschine, SWAPPER.DAT
  auf einer zweiten Platte am ISA-IDE, PIO): PowerPoint-Folie und Tippen
  wie vorher, fsck beider Platten sauber. (2) seg_out setzt den Eintrag vor dem Schreiben auf „nicht
  da“ (während des Plattenwartens laufen andere Tasks; ein Zugriff gibt #NP
  und wartet in seg_np – vorher ging dabei Geschriebenes verloren). (3)
  Riegel `swap_excl` (swap.c) über sw_buf und das Zurückholen eines
  Segments: drv_lock gibt beim Warten die Kernelsperre ab, sonst füllte ein
  anderer derweil sw_buf oder holte dasselbe Segment doppelt; gewartet
  wird je Takt über kf_ufs_block; wer die Laufwerkssperre des Geräts
  selbst hält, bekommt sofort einen Fehler. (4) SEG_REALLOC (ne_segctl)
  holt den Speicher vor `bkl_hold` – vorher Verklemmung (Kernelsperre
  festgehalten, Auslagern wartet auf die Laufwerkssperre, deren Inhaber
  auf die Kernelsperre), und holt ein ausgelagertes Segment vor SEG_TOCODE/
  REALLOC zurück (`seg_in`; vorher „gescheitert“). Versucht und verworfen:
  auch Segmente des gerade anfordernden Programms auslagern (GUI.EXE ist
  mit 4 MB fast allein) – FRAGTEST füllte damit RAM und Datei und konnte
  danach nichts mehr zurückholen; Segmente brauchen Seiten bzw. Plätze am
  Stück, das lässt sich so nicht sicher machen.
  Geprüft: QEMU 4 MB IDE (FRAGTEST allein; zwei Sitzungen – die zweite
  hält 69 × 16 KB, die erste holt 36 × 64 KB, 1,4 MB ausgelagert, beide
  prüfen fehlerfrei), 86Box 386DX/40 4 MB AHA-154x (FRAGTEST fehlerfrei,
  280 KB ausgelagert).
  Win16-Code und Zurückholen (06.12.2026, Auftrag des Nutzers nach dem
  Office-4.2c-Setup von CD auf dem 386 mit 4 MB: Kernel brach die GUI mit
  „Ausgelagertes Datensegment nicht zurückzuholen (kein Speicher)“ ab):
  (1) Codesegmente (Win16, per SEG_TOCODE) werden ausgelagert und
  verschoben wie Daten – der Kernel hält nie Zeiger in Programmcode, auch
  der laufende Prozess darf ihn abgeben (wie Windows seinen DISCARDABLE-
  Code); ein Sprung hinein gibt #NP, seg_np holt ihn. Nie: Einträge, die in
  allen LDTs gleich sind (`NE_SH`, DLLs des Kernel-Laders – fehlte auch für
  Daten), Eintrag 0 (code_drop). (2) Zurückholen aus Ring 3: start.asm
  kx_call legt den Rahmen in `np_frm` ab (gs fs es ds PUSHAD Vektor
  Fehler(4) EIP CS(50) EFLAGS ESP SS(62)); seg_np darf dann eigene
  Segmente verschieben (seg_compact cur = 1) und – außer dem geholten und
  denen in CS/SS/DS/ES/FS/GS (`so_keep`) – auslagern (`so_self`); die Uhr
  sieht Code und Daten zusammen, kalte Daten gehen vor heißem Code. Neue
  Anforderungen (mem_get) lagern Daten des eigenen Prozesses weiter nicht
  aus (s. oben). Gemessen über Port E9h (QEMU 4 MB): vorher pendelten zwei
  64-KB-Codesegmente (je 16 Seiten am Stück, nur das andere Segment gab so
  eine Lücke frei), danach 2,2 MB GUI-Daten fest und 1,7 MB Code im Kreis;
  jetzt kaum noch Pendeln. Geprüft: QEMU 4 MB (Office-Setup bis zum
  Kopieren, FRAGTEST zwei Sitzungen fehlerfrei), QEMU 16 MB (Office Minimal
  bis zum Neustart, Shell zeigt die Gruppe), 86Box 386DX/40 4 MB AHA-154x
  (FRAGTEST fehlerfrei; Office-Setup s. docs/GUI-WIN16.md).
  Office 4.2c mit 4 MB bis zum Ende (06.12.2026, Auftrag des Nutzers
  „Probier es aus“): (1) das Setup las ganze Verzeichnisse immer wieder neu
  – der Platten-Cache schrumpfte unter Druck auf 0 (`bc_reclaim` jetzt mit
  Untergrenze `BC_FLOOR` 16 Seiten), und die GUI bestimmte die Dateigröße
  beim Öffnen über eine Suche im ganzen Verzeichnis (gui/krnl.c `f_open`
  jetzt über FAPI_SEEK ans Ende). (2) „Problem bei der Registrierung des
  OLE-Servers“: der Kernel hatte REGSRV abgebrochen („Programmcode nicht
  nachladbar“ bzw. „Ausgelagertes Datensegment nicht zurückzuholen“) – sein
  Speicher-Thread wachte auf, während die GUI eine Datei schrieb; die GUI
  hielt fast den ganzen Speicher und durfte mitten in der Operation nichts
  abgeben (gemessen über Port E9h: 16 KB frei, Datei zu einem Drittel
  belegt, alle Kandidaten `kf_in_op`). Jetzt warten seg_np und code_np ohne
  Sperren je einen Takt und versuchen es erneut (`np_nap`, höchstens 30 s),
  und seg_out_i übergeht ein Segment, für das kein Lauf in der Datei frei
  ist, statt aufzugeben. regcli.c wartet bis 30 s auf den Dienst (vorher
  3 s, danach galt er als tot); mit GUITRACE=2 schreibt die GUI jeden
  Auftrag an REGSRV ins GUI.LOG (`rc_trace`). Geprüft: QEMU 4 MB (Office
  Minimal bis zum Neustart, Gruppe mit Word/Excel/PowerPoint), 86Box
  386DX/40 4 MB AHA-154x (ebenso, ~40 min ab Start, Kopieren ~7 min).
  Office-Programme mit 4 MB (06.12.2026, „Kannst du es testen“; Stand
  in `docs/GUI-WIN16.md` vor „LDT wächst nach Bedarf“): codeswap.c – beim
  Zurückholen aus Ring 0 darf der Prozess wie aus Ring 3 eigene Segmente
  abgeben (außer dem geholten und denen in DS/ES/FS/GS des Kernelcodes),
  `seg_out` (mem_get) nimmt eigene Segmente, solange ein Viertel der
  Auslagerungsdatei frei bleibt; `seg_pin` hält das Segment von
  SEG_REALLOC fest. GUI: IsBadCodePtr ohne P-Bit (Excel hielt ausgelagerte
  Codesegmente für Segmentnummern -> kaputte Fensterprozeduren), GetFree-
  Space mit Auslagerungsdatei, call16 bricht bei Zeigern ohne LDT/RPL 3 ab
  statt #GP, Suche mit Attribut 08h = Bezeichnung, PowerPoint-Funktionen.
  Geprüft QEMU 4 MB (Word: Tippen, Speichern, Beenden; Excel bis zur Mappe
  mit SWAPPATH 16 MB) und 86Box 386DX/40 4 MB (Word). Offen: Laden bei
  Bedarf (LOADONCALL – der Lader liest heute alle Segmente, Word 3,2 MB,
  Excel 3,5 MB), Zellinhalte in Excel (erledigt 07.12.2026, s. unten),
  PowerPoint ab „Tips und Tricks“.
  Testumgebung /tmp/claude-0/o43 (`qp.sh "GUI-Befehl"`, IMG=, M=; inst.img
  = installierte Platte aus 86Box).
  Seitenweise Auslagerung für Programme (07.12.2026, Frage des Nutzers
  „man kann linear auslagern, wenn man es auf den 386er optimiert?“ und
  Entscheidung: „der 286er ist ja hier obsolet“ – **Segment-Auslagerung
  (codeswap.c: Code verwerfen, Segmente verschieben, `seg_out`/`seg_np`)
  gibt es nur noch auf `5.x`, für den Rückport; `main` lagert Seiten aus**):
  `kernel/segpg.c` (KTEXT5). Programmbereich linear 1–2 GB (PDE 256–511,
  die 1:1-Einträge dort löscht `sa_init`; Boxen bekommen die Einträge ohne
  U-Bit, `sa_box_pd`), je Segment ein Platz zu 64 KB (16 Seiten, 16.384
  Plätze, Bitmap + Seitentabellen in einem Kernelsegment), Deskriptorbasis
  roh ohne KALIAS (`sa_is`: Basis 40000000h–7FFFFFFFh, `sa_lp`, `sa_desc`).
  Seiten: vorhanden, `PTE_LAZY` (genullte Seite beim ersten Zugriff),
  `PTE_SWP` (Platz der Auslagerungsdatei in Bit 12–31). DosAllocSeg und
  SEG_REALLOC (`sa_resize`, an Ort und Stelle) geben nur Zusagen
  (`sa_room`: Zugesagtes + neu <= verfügbarer Speicher + freie Plätze der
  Datei, sonst Fehler beim Anlegen statt beim Zugriff); Programmcode und
  -daten lädt `load_image` Seite für Seite (`sa_fill` über SCRATCH2),
  EXE-Segmente des NE-Laders zieht `exe_move` in den Bereich, Treiber und
  DLL-Segmente des Kernels bleiben physisch am Stück. Seitenfehler aus
  Ring 3 und Ring 0 -> swap_pf -> `sa_pf`/`sa_in` (Riegel `swap_excl` wie
  die Boxen); ein Zugriff auf eine nie belegte Seite (alter Deskriptor im
  Segmentregister nach Freigabe/Verkleinern) bekommt eine genullte Seite.
  Auslagern `sa_out(n)`: Uhr über die Plätze und das Zugriffsbit, Platz in
  der Datei je Seite (`swap_run_alloc(1)`). mem_get: unpark,
  swap_make_run, dann bis 16 Runden sa_out/swap_out. Damit braucht kein
  Segment mehr Seiten am Stück, nichts wird verschoben, und das Programm,
  das Speicher anfordert, gibt einfach seine kalten Seiten ab. MEMINFO
  zieht zugesagte und ausgelagerte Seiten von Programmen/AllocSeg ab.
  Geprüft QEMU 4 MB: FRAGTEST (500 kleine + 64 × 64 KB, fehlerfrei), Word
  6 mit 7-MB-Datei (Laden ~2 min, Tippen, Speichern, Beenden), Excel 5 mit
  16-MB-Datei bis zur leeren Mappe. Danach (07.12.2026, Auftrag des
  Nutzers „Ok. Los.“): Excel meldete in einem Teil der Läufe beim Start
  „Nicht genügend Arbeitsspeicher“ – die Spur zeigte LoadMenu = 0 davor,
  dessen DosAllocSeg scheiterte (über Port E9h nach Grund unterschieden)
  in `sa_ptab`: die Seite für eine neue Seitentabelle des Programmbereichs
  (je 4 MB linear) kam aus `mem_alloc` ohne Auslagern. Jetzt über
  `kf_mem_get` (lagert aus, kann schlafen – der Platz ist vorher belegt,
  eine derweil angelegte Tabelle wird genommen). Geprüft QEMU 4 MB:
  6 von 6 Läufen bis zur leeren Mappe (vorher 1 von 4 bzw. 2 von 6
  gescheitert), 86Box 386DX/40 4 MB AHA-154x: Excel bis zur leeren Mappe
  in unter 5 min. Seit 24.12.2026 nimmt `sa_new` zuerst Plätze in den
  4-MB-Strecken, die schon eine Seitentabelle haben: Vorher wanderte die
  Vergabe immer weiter nach oben, und jeder Start der GUI ließ rund 3 KB
  zurück (Seitentabellen werden nie frei, höchstens 1 MB). QEMU mit 4 MB,
  40 Starte: vorher 140 KB weniger frei, jetzt keins; 86Box 386DX/40 mit
  4 MB und P3B-F ebenso. Dort zeigte sich vorher ein zweiter, älterer Fehler
  (QEMU prüft Segmentgrenzen nicht): GUI.EXE #GP in gdi_dib – Excel hat
  RLE-gepackte Bitmaps (BI_RLE4), gdi_dib las sie als ungepackt über das
  Segmentende. Jetzt entpackt `dib_unrle` (gui/gdi.c) RLE4/RLE8 in ein
  eigenes Segment (gdi_dibhdr merkt die Art in `dib_rle`); StretchDIBits/
  SetDIBits kennen RLE noch nicht.
  Laden bei Bedarf (07.12.2026, „Ok. Weiter.“): Codesegmente ohne PRELOAD
  (NE-Flag 40h) legt gui/w16ldr.c nur an (Seiten erst beim Zugriff), macht
  sie zu Code und dann „nicht vorhanden“ (FAPI_SEGCTL `SEG_ABSENT` – Code
  zuerst, die CPU prüft den Typ vor P: als Daten gab es #GP statt #NP).
  Kernel neload.c `ne_r3np` (aus dpmi_trap über ne_r3int): #NP aus Ring 3
  auf ein eigenes Segment mit P = 0 -> Handler des Prozesses (`SEG_NPHND`,
  `ne_nphnd[]`), Stapel Selektor/IP/CS/FLAGS, IP auf dem Befehl. GUI
  `np_entry` (gcrt.asm) -> `np_load`: Datei neu öffnen (`hdr_read`),
  Inhalt + Relokationen (`seg_read`), Prologe nur dieses Segments
  (`fix_prologs(w, s)`), SEG_TOCODE. Kommt der Zugriff mitten aus dem
  Lader (LibEntry), sichert np_load nh/tsel/lh/Stelle/Spur-Stummel und
  stellt sie her; `np_busy` lässt den Tonthread warten. Lehren: DosOpen
  nimmt einen Pfad im DS (fernen Modulpfad erst nach `lpath` kopieren);
  Spur-Stummel (GUITRACE) aus dem Nachladen brauchen ebenfalls TOCODE.
  `SET GUILAZY=0` lädt alles beim Start. own_seg (neload.c) nimmt jetzt
  auch Einträge mit P = 0 (belegt = access ≠ 0). Ein #NP im Ring 0 (Kernel
  liest über einen Zeiger in ein nie benutztes Codesegment) bliebe ein
  Abbruch – Programme laden einen Selektor vorher immer selbst. GUI-DGROUP:
  ein gemeinsamer MZ-Puffer für dep_scan/hdr_read/ord_byname (sonst 48 Byte
  zu viel). Geprüft QEMU 4 MB: Excel bis zur Mappe in 12 statt 18 s, Word
  bis „Tips und Tricks“ und Menü Extras; 86Box 386DX/40 4 MB AHA-154x: Excel
  bis zur leeren Mappe.
  Danach (07.12.2026, „Ok. Mach beides“): (1) Code verwerfen wie Windows
  DISCARDABLE – die GUI meldet fertig geladene Codesegmente mit NE-Flag
  1000h aus der Datei per `SEG_DISCARD` (6); segpg.c merkt den Platz
  (`SA_DB`, 2 KB hinter den Seitentabellen in `sa_sel`). Findet `sa_out`
  eine kalte Seite in so einem Platz, gibt `sa_disc` das ganze Segment
  frei (P = 0, Seiten wieder „beim ersten Zugriff“, nichts in die Datei),
  das #NP-Nachladen holt es neu (`np_load` erkennt Codesegmente an `fpos`,
  nicht mehr nur `lazy`). Nur Prozesse mit SEG_NPHND, nur Code mit P = 1,
  nicht wenn der Selektor in den obersten 512 Byte eines Kernelstapels
  eines Threads des Prozesses steht (Rücksprung nach Ring 3, gesicherte
  DS/ES: dort gäbe es #NP im Ring 0, das niemand nachlädt). pend_apply
  übergeht verworfene Segmente (beim Neuladen löst der Lader direkt auf).
  (2) DLL-Segmente des Kernel-NE-Laders ziehen nach dem Laden in den
  Programmbereich (neload.c `dll_move`, `neseg.sa`: `pg` ist dann die
  lineare Seite; attach legt den Alias per `sa_desc` mit D_ALIAS an,
  mod_free gibt per `sa_free` frei, ne_pages zählt sie nicht mehr – sie
  stehen bei den Programmen). Vorlagen der Instanzdaten (MULTIPLEDATA)
  bleiben am Stück (inst_copy liest physisch). Geprüft QEMU 4 MB: Excel bis
  zur Mappe (14 Segmente verworfen, 12 s), Word mit Tipps-Dialog und den
  Menüs Extras/Datei/Ansicht (52 verworfen); QEMU 16 MB: Test-DLL (Code +
  gemeinsame Daten, zwei Aufrufe, zweimal geladen) liegt im Programmbereich
  und rechnet richtig; 86Box 386DX/40 4 MB AHA-154x: Word bis zum Dokument
  und durch die Menüs. Mit GUITRACE legt jedes
  Neuladen ein neues Stummel-Segment an (LDT-Einträge).
  (3) Segmente je einzeln (11.12.2026, GUI mit 2 MB vorgezogen, Wunsch
  des Nutzers): Der Lader las bisher alle Segmente am Stück in den RAM,
  relozierte danach alle und zog sie erst dann um – GUI.EXE (675 KB)
  musste ganz in den RAM passen, bei 2 MB „Nicht genügend
  Arbeitsspeicher“. Jetzt: Segment lesen, gleich seine Relokationen
  anwenden (sie brauchen von den anderen Segmenten nur die Selektoren),
  sofort `exe_move`/`dll_move`; im RAM liegt beim Laden nur noch das
  laufende Segment, die fertigen kann `sa_out` auslagern. Dafür vergibt
  der Lader die Selektoren aller DLL-Segmente vorab (`sh_alloc` vor
  der Schleife, Relokationen zeigen auch nach vorn – ohne das #GP mit
  Fehlercode 0004h), EXE-Selektoren sind fest Segment + 1 (`seg_sel`).
  `exe_move` setzt jetzt `sa`/`pg` wie `dll_move`; das Stapelsegment der
  EXE zieht erst am Ende um (der DLL-Start schreibt hinein). Geprüft:
  QEMU 2 und 4 MB GUI bis „Programme“, Write (Win16) mit 2 und 4 MB,
  NE-Test (statischer Import + DosLoadModule) mit 2 MB gleiche Ausgabe
  wie vorher; 86Box 386DX/40 2 MB (GD5434) GUI und Uhr.
  Zusage und verwerfbarer Code (10.12.2026, vom Nutzer gemeldet: PRINT
  startete in 86Box 386DX/40 4 MB neben Excel nicht, EXEC_ERR_NOMEM):
  Gemessen über Port E9h scheiterte `sa_room` für das Datensegment von
  PRINT – zugesagt waren 1675 Seiten (6,7 MB), bei 7 MB Auslagerungsdatei
  und 52 KB freiem RAM. Die Zusagen kamen von den LOADONCALL-Codesegmenten
  von EXCEL.EXE und den DLLs, die der Lader beim Start nur anlegt; ihre
  Seiten liegen in der Datei und brauchen keinen Platz in RAM oder
  Auslagerungsdatei. Jetzt meldet die GUI solche Segmente mit NE-Flag
  1000h schon beim Anlegen per `SEG_DISCARD`, und segpg.c zählt Seiten
  „beim ersten Zugriff“ in verwerfbaren Plätzen getrennt (`sa_dlz`, über
  `sa_lz`/`sa_isdb` an allen Stellen, die `sa_lazy` ändern; `sa_discard`
  nimmt schon zugesagte Seiten mit); `sa_room` rechnet mit `sa_lazy -
  sa_dlz`. MEM zählt weiter alle. Geprüft QEMU 4 MB (Abbild der
  86Box-Maschine, Excel 5 + `PRINT C:\CONFIG.SYS` daneben): vorher
  „Hintergrunddruck kann nicht gestartet werden“, jetzt druckt der
  Hintergrund-Task („wird gerade gedruckt“, 342 Byte an LPT1), keine
  abgelehnte Zusage mehr.
  Platz in der Auslagerungsdatei behalten (15.12.2026, Optimierungsliste
  A1, `docs/OPTIMIERUNG.md`): bis dahin gab `sa_in` den Platz einer
  zurückgeholten Seite sofort frei, und `sa_out` schrieb dieselbe Seite
  beim nächsten Auslagern neu – auch Code, Schriften und Tabellen, die
  nur gelesen wurden. Jetzt merkt `sa_in` den Platz je physischer Seite
  (`ps_sel`, 2 Byte je Seite in einem Kernelsegment, bis 32.000 Seiten),
  und `sa_out` schreibt nicht, wenn das Dirty-Bit der PTE (Bit 6) aus ist:
  die Seite wird nur verworfen, die PTE zeigt wieder auf den alten Platz
  (`sa_clean` zählt das). Beschriebene Seiten nehmen beim Schreiben
  denselben Platz. Frei wird er beim Freigeben der Seite (`sa_drop`), beim
  Neuladen über `sa_fill` und, wenn die Datei voll ist, für alle auf einmal
  (`sa_unkeep` aus `slot_alloc`/`swap_run_alloc`); MEM zählt behaltene
  Plätze nicht als belegt. Test `\DEMO\SWPTEST [n] [runden]` (n × 64 KB,
  prüft jede Seite, beschreibt jede zweite neu). Geprüft QEMU 4 MB IDE:
  SWPTEST 80 4 fehlerfrei, Schreibaufträge 5.756 -> 3.538 (-38 %); zwei
  Sitzungen gleichzeitig (2 × 60 und 2 × 80 Segmente, Datei voll)
  fehlerfrei; PowerPoint 4 „neue Folie“ ~1 MB weniger geschrieben.
  86Box 386DX/40 4 MB AHA-154x: SWPTEST 80 4 und zwei Sitzungen
  gleichzeitig (2 × 60, 6 Runden) fehlerfrei. 5.x lagert Segmente aus –
  kein Rückport.
  Läufe statt Einzelseiten (16.12.2026, `docs/OPTIMIERUNG.md` A2): bis
  6.6 schrieb und las die Auslagerung jede Seite mit einem eigenen
  Plattenauftrag. Jetzt nimmt `sa_out` zur kalten Seite die folgenden
  Seiten desselben Platzes mit, die die Uhr gleich danach auch nähme (da,
  Zugriffsbit aus, ohne behaltenen Platz), bis 4 Seiten (`SW_RUN`), in
  aufeinanderfolgende Plätze der Datei (`swap_run_alloc`, sonst 2 bzw. 1)
  und schreibt sie mit einem Auftrag (`swap_run_io`, Puffer `sw_buf` 16
  statt 4 KB). `sa_in` liest beim Seitenfehler die folgenden Seiten mit,
  die in den folgenden Plätzen stehen – nur in freie Seiten
  (`mem_alloc_hi`, ohne dafür auszulagern), ohne Zugriffsbit und mit
  behaltenem Platz (A1): braucht sie keiner, gibt die Uhr sie zuerst und
  ohne Schreiben wieder ab. Nach dem Auftrag prüft `sa_in` jede PTE neu
  (der Auftrag kann schlafen). Zähler in `P:\MEMINFO`. Geprüft QEMU 4 MB:
  SWPTEST 50 4 und 40 4 gleichzeitig fehlerfrei, 3.420 Seiten in 1.027
  Leseaufträgen, 2.312 geschriebene Seiten in 1.578 Aufträgen; PowerPoint
  startet (392 Seiten in 189 Schreibaufträgen). 86Box 386DX/40 4 MB:
  PowerPoint 47 Folien ohne Fehler, Folie 3,7 -> 3,5 s; SWPTEST 50 4 und
  40 4 gleichzeitig am AHA-154x fehlerfrei, 5.804 Seiten in 1.699
  Leseaufträgen (-71 %), 3.857 geschriebene in 2.764 (-28 %).
  Vorauslesen erst ab 3 MB RAM (`SA_RA_MIN`, 16.12.2026, Fund beim
  Freigabetest 6.6): mit 2 MB startete die GUI nicht mehr („GN:
  Warteschlange \QUEUES\ATGUI nicht angelegt“). Die vorausgelesenen
  Seiten nahmen die letzten freien, und Kernelspeicher (`kseg_alloc`,
  hier 16,5 KB für die Warteschlangen) holt sich der Kernel nur aus
  freien Seiten und dem Cache, er lagert dafür nicht aus. Eine Reserve
  an freien Seiten half nicht, ohne das Vorauslesen auch mit 4 MB
  abzuwürgen (unter Last bleiben nur wenige Seiten frei). Geprüft: QEMU
  2 MB und 86Box 386SX/40 2 MB GUI startet; QEMU 4 MB SWPTEST 50 4 + 40
  4 fehlerfrei, 2.261 Seiten vorausgelesen (wie vorher). Offen für
  später: Kernelspeicher bei Mangel saubere Benutzerseiten abgeben
  lassen (wie den Cache), dann kann die Grenze fallen.
  Auslagern auf Vorrat (23.12.2026, nur 6.7, Entscheidung des Nutzers
  „Bauen und messen“; Vorbild: Modified Page Writer von NT,
  `docs/OPTIMIERUNG.md` A10): bis 6.6 schrieb erst `sa_out`, wenn keine
  Seite mehr frei war, und wer Speicher brauchte, wartete darauf. Jetzt
  schreibt `sa_idle` (aufgerufen aus `idle_write`) im Leerlauf kalte,
  geänderte Seiten vorab in ihren Platz der Datei und löscht das
  Dirty-Bit. Die Seite selbst bleibt da; der behaltene Platz (A1) ersetzt
  die Standby-Liste von NT, `sa_out` gibt sie später ohne Schreiben ab.
  Regeln: nur wenn weniger als 1/8 des RAMs verfügbar ist (512 KB bis
  4 MB, `sa_want`), höchstens 64 Seiten Vorrat, je Aufruf ein Auftrag bis
  4 Seiten, frühestens alle 4 Takte, ein Achtel der Datei bleibt frei. Der
  Zeiger läuft dem von `sa_out` voraus. Reihenfolge: Dirty-Bit weg (auch
  im TLB), dann kopieren und schreiben – wer die Seite derweil ändert,
  macht sie wieder „geändert“. Der Zustand (26 Byte) liegt im
  Kernelsegment `sa_sel`, kein weiterer Speicher. Zähler: „Auf Vorrat“ in
  `P:\MEMINFO`, `pswpout_ahead`/`swap_writes_ahead` in `P:\VMSTAT`.
  Grenzen: ohne Leerlauf bringt es nichts; ein Teil der vorab
  geschriebenen Seiten wird umsonst geschrieben. Kein Kontingent je
  Prozess (GUI und alle Win16-Programme sind ein Prozess) – das volle
  Verfahren ist ein Thema für 7.x. Kein Rückport (5.x lagert Segmente aus).
  SWAPPINESS (28.12.2026, nur 6.9, Wunsch des Nutzers; Vorbild
  `vm.swappiness` von Linux): Regler 0–100 zwischen Platten-Cache und
  Programmen, `SWAPPINESS=n` in der CONFIG.SYS (auch ohne PROCFS) und im
  Betrieb `P:\SYS\VM\SWAPPINESS`. 0 (Vorgabe) ist das bisherige
  Verhalten: `bc_reclaim` nimmt den Cache bis auf 64 KB, erst dann lagert
  `mem_get` aus. Mit n > 0 stehen dem Cache n Prozent seiner Höchstgröße
  zu (`sa_share`; bei 4 MB und 30 rund 550 KB): (1) `sa_soft` vor jeder
  Anforderung, die schlafen darf (`mem_get`, `sa_page`, `box_page`), lagert
  dann zuerst kalte Seiten aus; (2) `sa_grow` holt dem Cache im Leerlauf
  seinen Anteil zurück, höchstens 256 KB je Sekunde und nur, wenn er
  seitdem Fehlgriffe hatte; (3) das Vorauslesen nimmt ihm nichts weg. Kalt
  heißt: seit der letzten Runde der Uhr nicht angefasst (`sa_outr`/
  `swap_outr` mit einer Runde). Findet sich nichts Kaltes, gibt der Cache
  ab wie bisher – keine Anforderung scheitert am Regler. Anders als bei
  Linux geht die Skala bis 100 und beginnt ab Werk bei 0.
  Gemessen in 86Box (386DX/40, 4 MB, AHA-154xC; im Hintergrund ruht ein
  Programm mit 2,5 MB): 486 KB Dateien wiederholt lesen, dazwischen je
  2,5 s Pause, 2,0 s mit 0, 1,1 s mit 30 und mit 60. Dagegen braucht ein
  Programm, das selbst mehr Speicher anfasst, als da ist (SWPTEST 44 2),
  6,8 s mit 0, 9,6 s mit 30 und 10,9 s mit 60. Es hilft also neben
  ruhenden Programmen und kostet, wenn eines allein den Speicher füllt –
  deshalb bleibt die Vorgabe 0. Geprüft: Daten des ruhenden Programms und
  SWPTEST fehlerfrei, DOS-Box (COPY, FC gleich) und Oberfläche mit 60 in
  QEMU und 86Box, mit 100 in QEMU. Kein Rückport (5.x lagert Segmente aus).
  Boxen bei vollem Speicher (23.12.2026, Funde beim Prüfen; alle Fehler
  schon in 6.6): (1) Scheiterte `v86_create` mittendrin an Speicher, gab
  `v86_destroy` den Eintrag F0h frei, der da noch auf das BIOS-ROM zeigte –
  die ROM-Seite galt danach als freier Speicher, und was ein Programm
  dorthin schrieb, war weg (stille Datenfehler). F0h bleibt jetzt leer,
  bis die eigene Seite da ist. (2) Boxen bekamen Speicher nur aus anderen
  Boxen (`swap_out`): hatten Programme alles belegt, hieß es „Nicht genügend
  Arbeitsspeicher“, und eine laufende Box bekam ihre ausgelagerte Seite
  nicht zurück (Abbruch mit #PF, im Kernel eine Panik). `box_page` (swap.c)
  lagert jetzt zuerst kalte Seiten der Programme aus. (3) Das
  Kernelsegment des DEM (`rb_sel`) entstand erst in der Box und nur aus
  freien Seiten; ohne es lehnte das DEM alles ab, und die Box endete ohne
  Meldung. `dem_box_mem` räumt vor dem Anlegen der Box Platz frei. (4) Die
  Seite für den letzten Text einer Box wird mit der Box angelegt, vorher
  ging er bei vollem Speicher verloren. (5) Halb gelungene UMB-Anforderung:
  ausgelagerte Seiten gab der Rückweg falsch frei. Geprüft: QEMU 4 MB und
  86Box 386DX/40 4 MB: 4 MB Prüfdaten in Bewegung (jedes Wort verglichen)
  und daneben DOS-Programme nacheinander, vorher 15 falsche Seiten bzw.
  Panik, jetzt fehlerfrei; 386SX/40 2 MB ebenso mit einer Box und SWPTEST.
  Programme bei vollem Speicher (23.12.2026, alte Fehler, auch in 6.6):
  NOTEPAD oder CALC startete, zeigte aber kein Fenster, und mit 2 MB
  endete mitunter die ganze Oberfläche. (1) `kseg_alloc` lagert nicht aus.
  Das erste Programm, das ein gemeinsames Segment anlegt, bekam bei vollem
  Speicher die Tabelle dafür nicht und endete still. Tabellen, die ein
  FAPI-Aufruf erst bei Bedarf anlegt (gemeinsame Segmente, Semaphoren,
  Warteschlangen, Pipes, NE-Module, DEM), kommen jetzt über `kseg_tab`
  (segpg.c): reicht es nicht, erst auslagern. `kseg_tab` kann schlafen –
  Namen und freie Plätze erst danach suchen (`DosAllocShrSeg` suchte den
  Platz vorher, zwei Programme hätten denselben bekommen können). (2) Die
  Oberfläche lädt verworfene eigene Codesegmente nach und forderte dafür
  Puffer an. War die Zusage (RAM und Auslagerungsdatei) gerade
  ausgeschöpft, beendete sie sich („Segment nicht nachgeladen“). Kopf und
  Puffer bleiben jetzt da (`gx_ts`, `gx_buf`), für Win16-Segmente hält sie
  16 KB Zusage vor (`np_res`, kostet keine Seite). (3) Lehnte die
  Oberfläche ein FX-Programm ab, bekam es keine Antwort und wartete
  unsichtbar für immer; jetzt endet es, und es erscheint „Nicht genügend
  Arbeitsspeicher, um das Programm zu starten“ (`GQ_NOMEM`, `nm_note`).
  Geprüft: QEMU 2 und 4 MB mit 0 bis 24 belegten Blöcken, SEMTEST,
  SHRTEST, NPTEST, IPCTEST; 86Box 386DX/40 4 MB und 386SX/40 2 MB, je
  sieben Programme gleichzeitig.
  Nachladen eigener Codesegmente bei zwei Threads (23.12.2026): die
  Oberfläche hat neben der Hauptschleife einen Thread für den Ton. Beim
  Nachladen war das Segment kurz ein Datensegment, und wer auf `np_busy`
  gewartet hatte, lud es gleich noch einmal; rief der andere Thread
  hinein, gab das Ausnahme 13 (Fehlercode 004C) statt #NP, und die
  Oberfläche endete. Jetzt bleibt das Segment P = 0, bis es fertig ist,
  geladen wird über einen Alias (`gx_al`), `np_load` prüft nach dem
  Warten, ob es schon da ist, und `gx_reload` fasst die Dateivariablen
  des Win16-Laders nicht mehr an. Geprüft: 86Box 386SX/40 2 MB, vorher
  Ende beim ersten oder zweiten Programm, danach zwölf Starts ohne
  Fehler. 5.x hat keine Threads und verwirft keinen GUI-Code.
  Fenstertabelle wächst (23.12.2026): bis 6.6 gab es fest 96 Fenster für
  alle Programme zusammen, darüber fehlten einem Programm Knöpfe. `ww`,
  Texte (`ltx_sel`) und Fensterbytes (`wx_sel`) stehen jetzt in drei
  Segmenten, beginnen mit 64 Plätzen und wachsen in Schritten von 32 bis
  `NWMAX` 256 (`w_grow` in user2.c, `SEG_REALLOC` – der Selektor bleibt,
  Zeiger auf Fenster gelten weiter). Kostet am Anfang 13 KB weniger als
  vorher, je Schritt 13 KB. Schleifen laufen nur bis `ww_top` (höchster
  je belegter Platz). Mehr als 256 geht so nicht (Texte: 256 × 256 Byte
  = ein Segment). `EnumWindows` usw. liegen dafür in user2.c, user_TEXT
  ist voll. Geprüft: QEMU 2/4/16 MB und 86Box 386SX/40 2 MB,
  386DX/40 4 MB mit 255 Fenstern (vorher 95), Win16-Vergleich unverändert.
  Ebenso die Fensterklassen (23.12.2026, vom Nutzer gemeldet: Word, Excel
  und PowerPoint zusammen, PowerPoint zeigte nur ein leeres Meldungsfenster,
  Access „nicht genügend Speicher“): fest 96 Klassen für alle Programme,
  „Klassentabelle voll“ im GUI.LOG. `cls` beginnt mit `NCLS` 96 und wächst
  um 32 bis 512 (`cl_grow` in user2.c). Dazu `NMOD` 64 statt 32 (29 belegt)
  und `MSEGS` 8 statt 4 (256 Menüs, 128 belegt). Bedarf mit Word 6, Excel 5,
  PowerPoint 4, Access 2 und Office-Manager: 157 Fenster, 128 Menüs, 29
  Module. Kosten: rund 5 KB (Module), der Rest erst bei Bedarf. Geprüft in
  QEMU (reine Programmlogik): alle fünf zusammen mit Eingabe in Word, Excel
  und PowerPoint, Win16-Vergleich bytegleich.
  Win16 nach Wine (07.12.2026, Auftrag des Nutzers: „Das was wine
  unterstützt.“; Stand in `docs/GUI-WIN16.md` „Win16 nach Wine“):
  Ordinalzahlen aus den 16-Bit-Specs von Wine 2002 (`ordinals.txt` mit
  vierter Spalte = C-Funktion, mehrere Module je Funktion), neuer Code in
  `gui/k16x.c`/`u16x.c`/`g16x.c` mit `GXFLAGS` (large, `-zc -zt0 -zdp` –
  DGROUP von GUI.EXE ist voll; ohne `-zdp` überschrieb der Code DS),
  Kernel FAPI_SEGCTL 7–11 (Alias, Deskriptor lesen/setzen nur auf Alias
  in eigenen Segmenten, Selektoren ohne Speicher, große Blöcke über
  `sa_new_run`), COM lesen ohne Warten (retry Bit 1). Metadateien, Pfade,
  Bögen, SaveDC, Selektoren, große Blöcke, Systemzeitgeber, Zeichenhilfen
  aus Windows 95. Test `\DEMO\W16TEST.EXE`, geprüft QEMU 4 MB und 86Box
  386DX/40 4 MB (26 OK). Zweiter Teil (07.12.2026, 86Box 386DX/40 4 MB: 64 OK ohne Netz): WINSOCK
  (`gui/wsock.c`, Kernel-Sockets nicht blockierend, Warten mit Yield),
  DDEML (`gui/ddeml.c` auf echten DDE-Nachrichten, Klasse `#DDEML`,
  Broadcast-Haken `ddeml_initiate`), TOOLHELP (`gui/thelp.c`), SOUND/
  KEYBOARD/DISPLAY/MOUSE (`gui/s16x.c`), MMSYSTEM-Rest (`gui/mm16x.c`),
  Reg*Ex in reg.c, MapSL/MapLS, __0040H. Diskette 3 war voll: COREFONT,
  DIFF, PATCH, SED, HEXEDIT auf Diskette 4 (`HDDOS4`). W16TEST in QEMU
  4 MB 71 OK (mit RTL8139 und Echo-Dienst auf dem Rechner), Excel 5 bis
  zur Mappe. Nicht gebaut: was Wine nur als „stub“ führt, dazu
  GetDCState, CreateDIBSection. Registeraufrufe danach (07.12.2026,
  Wunsch des Nutzers): keybd_event, mouse_event, SwitchStackTo/Back, K327,
  NetBIOSCall, DebugBreak in `gui/gcrt.asm` (Makro `REGCALL`, Rahmen bei
  `rg_ss:rg_sp`, C-Teil `rg_*` in user.c), Exporte fest in mkexp.py. Dabei
  FloodFill behoben (füllte Zeilen bis zur Notbremse neu – auf dem 386 2
  min). W16TEST 77 OK in QEMU und 86Box 386DX/40. Lehre: in 86Box
  „hängende“ Tests erst mit Zeitstempeln messen – oft nur langsam.
  Danach (07.12.2026, Wunsch des Nutzers): GetDCState/SetDCState,
  GetDIBits und CreateDIBSection in gdi.c – DIB-Abschnitt = eigenes
  Segment im DIB-Format neben einer Bitmap, Abgleich Bits -> Bitmap vor
  dem Zeichnen/BitBlt (`tgt`, `blt`-Hülle mit `blt_src`), zurück bei
  GetMessage/PeekMessage/Yield/GetDIBits (`gdi_dsflush`), nur geänderte
  Punkte. W16TEST 89 OK in QEMU und 86Box 386DX/40. Lehre: drei
  Meldungstexte in gdi.c (Texte in DGROUP) ließen Excel 5 mit #GP an
  wechselnden Stellen enden – DGROUP von GUI.EXE hat keinen Spielraum;
  neue Texte in gdi.c/user.c/krnl.c fern (`__far`, `glogfn`), DGROUP in
  der Map (FDC0h) vor und nach jeder Änderung vergleichen.
  Excel-Zellinhalte (07.12.2026, Auftrag des Nutzers; `docs/GUI-WIN16.md`
  „Excel: Zellinhalte“): fünf Lücken in USER/GDI – WM_ACTIVATEAPP und
  WM_NCACTIVATE fehlten (Excel hielt sich für inaktiv, verwarf jede
  Eingabe, Zeichen kamen doppelt), ScrollDC füllte die Region nicht,
  SelectClipRgn mit Region wirkte nicht, CS_OWNDC fehlte (`dc_own`,
  Merker Bit 1 in `dcs.client`), SetWindowPos ignorierte den Rang (jetzt
  für Kindfenster); Regionen sind Rechtecklisten (`struct clip`, fern).
  Geprüft QEMU 8/4 MB (Text, Zahl, Formel, Blättern, Zellrahmen), Word,
  NOTEPAD, W16TEST 89 OK; 86Box 386DX/40 4 MB (Excel, W16TEST). Lehren:
  vorübergehende Ausgaben ins GUI.LOG als eine Zeile über einen fernen
  Puffer und `glogfn` (Hexziffern ohne Textkonstante – auch ein
  "0123456789ABCDEF" landet in DGROUP und ließ GUI.EXE mit #GP enden);
  QEMU vor dem Lesen des GUI.LOG mit Strg+Alt+Entf beenden (sonst fehlt
  der Rest im Plattencache); das Testabbild fragt nach einem harten Ende
  erst nach CHKDSK (J/N) – die erste Taste geht dorthin.
  PowerPoint 4 (07.12.2026, „Ok“ des Nutzers zum Vorschlag): SetParent
  macht ein Fenster mit Elternfenster zum Kind (PowerPoint hängt seine
  Symbolleisten-Dialoge so ein, sie lagen bei (0,0) über der Titelleiste).
  Danach (07.12.2026, „Ok. Mach“): call16 setzt DS nach dem Codesegment
  der Prozedur (`ds_of_code`, krnl.c – DLL: Autodata, Programm: Instanz
  der laufenden Task; Zwischenspeicher 8 Einträge, verworfen bei
  w16_load/w16_free/task_reap) statt nach der Instanz des Fensters, und
  DWL_DLGPROC (Versatz 4) liefert/setzt die Dialogprozedur (`dlg_dwlproc`).
  PowerPoint zeichnet damit die Knöpfe als 3D-Flächen, Excel zeigt Schrift
  und Größe in der Symbolleiste. Geprüft QEMU (PowerPoint, Excel, Word,
  W16TEST 89 OK) und 86Box 386DX/40 (W16TEST). Offen: Beschriftungen,
  grauer Grund, Schaltflächen der Symbolleisten – Stand in
  `docs/GUI-WIN16.md` „PowerPoint 4: Symbolleisten“. Lehre (wieder):
  jede Prüfausgabe mit einem Text oder einer Variable in user.c/gdi.c
  kann DGROUP wachsen lassen – PowerPoint stürzte dann mit #GP ab, und
  der Fehler sah aus wie eine Folge der eigentlichen Änderung. Vor jeder
  Bewertung eines Laufs DGROUP in der Map prüfen (FDA0h).
  Danach (07.12.2026, „Machen wir erst Office fertig … Danach das
  Drucken“): Kind-Dialoge (dlg.c `dlg_from`) behalten Stil/Lage/Rahmen der
  Vorlage statt Popup mit Dialograhmen – PowerPoints Leiste und Halter
  schrumpften sonst gegenseitig in WM_SIZE, bis der Stapel des Programms in
  seine Daten lief (das waren die „ungültigen Farben“ und CallWindowProc
  mit 0); „#32770“ mit 30 Zusatzbytes, Fensterbytes bis 64 (`wxt` fern),
  win_move ohne Änderung ohne Meldungen und WM_MOVE der Kinder relativ zum
  Elternfenster, WM_NCCALCSIZE an Programmfenster, GWL_STYLE-Hälften,
  EnumFonts mit Arial/Times New Roman/Courier New über den Ersatz
  (`tt_alias`). PowerPoint bis zur leeren Präsentation. Geprüft QEMU
  (PowerPoint, Excel, Word, Shell, W16TEST 89 OK), 86Box 386DX/40
  (W16TEST). Offen: „Unzureichende Systemressourcen“ nach der leeren
  Präsentation – `docs/GUI-WIN16.md`. Danach laut Nutzer: Drucken.
  AutoLayout-Auswahl danach erledigt: Rahmen-Statics (SS_*FRAME) schneiden
  Geschwister nicht mehr aus (`clip_window`; unsere Geschwister schneiden
  sich sonst immer, Windows nur mit WS_CLIPSIBLINGS), ein DC behält die mit
  SelectClipRgn gewählte Region über die Neuberechnung (`dcrg`, gdi.c).
  Schriften im Abbildungsmodus: LOGFONT-Höhe logisch -> Gerät beim
  Verwirklichen, Textmaße logisch (`font_tt_`, `LSX`/`DSX`). PowerPoint
  zeigt die leere Präsentation mit Platzhaltertexten; die Meldung
  „Unzureichende Systemressourcen“ davor ist seit 10.12.2026 behoben
  (WM_GETFONT an Dialoge, `docs/GUI-WIN16.md`).
  Danach (08.12.2026): GetProcAddress/FreeLibrary für alle eingebauten
  Module (`IS_BMOD`, vorher nur 100h–10Fh – ATPCL ist 113h), OpenFile mit
  OF_EXIST findet eingebaute Module im Systemverzeichnis (PowerPoint nahm
  ohne ATPCL.DRV den Bildschirm als Drucker), Systemsymbole IDI_HAND..
  ASTERISK, SS_ICON, MessageBox mit Symbol. Dazu GDI: RectVisible über
  die Abbildung, Rectangle ohne Stift wie Windows, Musterpinsel als
  Mischfarbe (`PB_MONO` für einfarbige) – Folienhintergründe mit Verlauf
  vollständig. Meldung weiter offen (nur bei leerer neuer Präsentation).
  Fenstertabelle `NWND` 64 -> 96 (Zoom-Dialog ohne Eingabefeld: alle 64
  Plätze belegt, CreateWindowEx gab still 0); Fenstertexte nur noch im
  fernen Segment (`w_text`), DGROUP danach FA00h.
  Access 2.0 (08.12.2026, Wunsch des Nutzers; `docs/GUI-WIN16.md`
  „Access 2.0“): Systembitmaps OBM_BTNCORNERS/BTSIZE/SIZE, Bitmap-
  Ressourcen über 64 KB (`big_bitmap`), INT 21h 1Fh/32h/5E00h/68h,
  GetProcAddress mit Namenstabellen über 16 KB, GetTempFileName zählt
  bei offener Datei weiter. WHOIS auf Diskette 4 (Diskette 3 voll).
  Danach: TOOLHELP NotifyRegister meldet NFY_STARTTASK/EXITTASK/
  DELMODULE (`th_notify`, thelp.c), TASKENTRY.hTaskParent stimmt
  (`th_set_parent`) – das Setup wartete darauf und läuft jetzt ganz
  durch; CATCHBUF wie Windows. Danach Access selbst: GlobalAlloc rundet
  auf 32 Byte, Haken WH_CBT/WH_CALLWNDPROC werden gerufen (MFC 2.x),
  GetModuleFileName für eingebaute Module = Systemverzeichnis, WS_VISIBLE
  und WM_SETREDRAW wie Windows – Access öffnet NWIND.MDB und zeigt
  Tabellen (QEMU 8 MB). Danach Titel (GetPrivateProfileString mit
  Vorgabe = Ziel), WS_MAXIMIZE beim Anlegen, Laufwerksliste (COMMDLG
  schickte Win32-CB_GETLBTEXT 148h statt 408h), Strg+F4 im MDI –
  Formulare laufen; Berichte brauchen einen Drucker (als Nächstes laut
  Nutzer: Drucken). Lehre: Win16-CB_*/LB_* sind WM_USER + n, nie die
  Win32-Nummern 14xh/18xh. Lehre: Daten-Haltepunkt über `-s` + gdb (`watch
  *(unsigned short*)linear`) findet, wer einen Stapelwert schreibt, ohne
  fremden Code zu zerlegen.
  Drucken Stufe 1 (08.12.2026, nach Office laut Plan des Nutzers;
  `docs/GUI-WIN16.md` „Drucken“): `gui/print.c` – eingebauter „AT-DOS
  Laserdrucker“ (ATPCL), Druckerkontext = Speicher-DC mit einfarbiger
  Seitenbitmap in Streifen (gdi.c `TBR`), PCL-Raster an LPTn/Datei,
  Escape/StartDoc/…/PrintDlg/ExtDeviceMode. Test /tmp/claude-0/prn/pt.sh +
  pcl2png.py (W16TEST druckt nach W16TEST.PRN). DGROUP von GUI.EXE jetzt
  FD10 (die Stummel mit Texten sind raus). Access-Berichte drucken (Vorschau
  und LPT1); dafür MM_TWIPS-Tabelle, META_ESCAPE (MFCOMMENT) und
  PeekMessage mit altem WM_QUIT behoben. Lehre: hängt ein Programm nur
  ohne Spur, F11 im Hänger zeigt die Schleife.
  WinG 1.0 (08.12.2026, Upload des Nutzers, SDK nur in /tmp/claude-0/wing;
  `docs/GUI-WIN16.md` „WinG 1.0“): eingebautes Modul WING (`gui/wing.c`) auf
  DIB-Abschnitten (jetzt auch über 64 KB, Abgleich mit Abzug der Bits),
  INT 31h für Win16 (`dpmi31`), Kernel SEG_SETDESC schaltet das D-Bit eigener
  Codesegmente. CUBE, DOGGIE, HALFTONE, TIMEWING laufen in QEMU. Test
  /tmp/claude-0/wing/run.sh PROG (K= Tasten, W2= Wartezeit), run8.sh mit
  256 Farben, 86Box /tmp/claude-0/86b/wing.sh PROG. Danach (08.12.2026):
  Kacheln großer Blöcke mit Grenze bis zum Blockende wie Windows 3.1
  (DOGGIE #GP nur in 86Box), `sel_limit` 32 Bit; REGSRV startet bei Bedarf
  über regcli (Wunsch des Nutzers, nicht mehr RUN= in der CONFIG.SYS,
  `docs/REGISTRY.md`); Palettenverwaltung für 256 Farben in `gui/pal.c`
  (Wunsch des Nutzers, `docs/GUI-WIN16.md` „Palettenverwaltung“; PALANIM
  läuft, NUMCOLORS jetzt 20 wie Windows). True Color (32 Bit, `PIX` 32 Bit,
  `TC` = bpx 4, `docs/GUI-NATIV.md` „True Color“); gdi.c hat dafür ein
  zweites Codesegment GDI2_TEXT (`#pragma code_seg`) – neue Bitmap-/DIB-
  Funktionen dorthin, gdi_TEXT ist knapp.

- Speicher in DOS 6.0, Phase 1a erledigt (Entscheidung des Nutzers:
  durchgehend 32 Bit bis 1 GB, alles in 4-KB-Seiten – wegen DOS-Boxen mit
  DPMI/XMS und dem Weg zu 7.0; der SX ist dafür nicht mehr Maßstab).
  start.asm fragt im Real Mode E820h ab (`e820_map`, bis 32 Einträge zu
  20 Byte, `e820_n`), sonst E801h (`e801_lo` KB 1–16 MB, `e801_hi`
  64-KB-Blöcke darüber), zuletzt 88h. mem.c: `pg_t` = unsigned long
  (Seitennummer), `mem_alloc(n)` -> erste Seite (0 = keiner),
  `mem_alloc_low` unter 16 MB (kseg_dma, ISA-DMA), `mem_free(p, n)`,
  `PAGES(bytes)`, `PG_LIN(p)`, Suche ab Merker `hint`. Bitmap bis 256 MB
  (8 KB) fest bei 9000h, darüber im ersten passenden RAM ab 1 MB
  (Seiten reserviert); `MEM_MAX_PG` = 1 GB. Unter 640 KB frei ab
  Kernelende (auf Seiten gerundet). `put_desc` setzt Basis 24–31 (Byte
  7), `desc_base()` liest sie (seg_free). Alle Felder mit Seitennummern
  sind `pg_t` (task img/code_unit, ses unit/save/gfx_save, bc_unit,
  ld_cu); Zähler bleiben `unsigned` (Segmente <= 16 Seiten, nur
  GFX-Puffer mehr). Lehre: Watcom kürzt unsigned long -> unsigned ohne
  Warnung, `(unsigned long)u << 8` in vio.c (Sitzungspuffer) übersehen
  -> #GP erst, als der Speicher über 16 MB lag. Test: `hint` testweise
  auf 256 MB setzen (alles wird oben vergeben). FAPI_MEMINFO: CX =
  Größe, ab 18 Byte `total_kb32`/`free_kb32` (alte Programme 10 Byte,
  gekappt; fapi.h übergibt sizeof). In QEMU geprüft: 2 MB bis 1 GB, 2 GB
  -> 1 GB, isapc; mit allem oberhalb 256 MB: XCOPY über NCR, PLAY (DMA
  unter 16 MB), GRAFIK 12 mit Sitzungswechsel, fsck sauber. Rundung auf
  4 KB kostet bei 2 MB rund 45 KB (frei 976 statt 1.026 KB).
  Erstes Kernel-Codesegment danach bei 63,8 KB -> mem.c nach KTEXT2
  (Einsprünge `__far` in mem.h, `set_desc` und der Cache-Rückruf
  `mem_reclaim` über Thunks `kf_set_desc`/`kf_reclaim`), jetzt 60,6 KB.
  `-os` statt `-ox` brachte nur 0,7 KB – nicht genommen. Geprüft: 3 MB,
  CACHE=1536, TASKB bekommt 640 KB, Cache 1.536 -> 1.408 KB.
  Phase 1b erledigt (in QEMU geprüft): `kernel/paging.c` in KTEXT2,
  `paging_init()` direkt nach mem_init: Seitenverzeichnis + je 4 MB eine
  Seitentabelle (einzeln per mem_alloc, beschrieben über SCRATCH/
  SCRATCH2), 1:1 von 0 bis `mem_top_pg()` (mindestens das erste MB),
  alle Seiten P|W|U (Schutz vorerst weiter über Segmente), dann CR3 und
  CR0.PG (pragma aux `pg_enable`). Die 286-TSS haben kein CR3: ein
  Seitenverzeichnis für alle Tasks. Kosten: 8 KB bei 2 MB, 1 MB bei
  1 GB. start.asm: Vektor 14 jetzt EXC_ERR (386 legt einen Fehlercode
  ab), `fault()` meldet „#PF Seitenfehler bei CS:IP, Adresse“ aus CR2
  (eigener Text, die statische Meldung bleibt unverändert). Startzeile
  zeigt „Paging an (n Seitentabellen)“, freier Speicher ab 64 MB in MB.
  Geprüft: CR0 = 8000001Bh, Zugriff auf 256 MB bei 4 MB RAM ->
  #PF mit Adresse 10000004h; mit allen Vergaben oberhalb 256 MB XCOPY
  über NCR, PLAY, GRAFIK 12 + Sitzungswechsel, SHUTDOWN, fsck sauber;
  isapc mit 2 MB. Vom Nutzer in 86Box bestätigt: 486 mit 64 MB („Paging
  an (16 Seitentabellen)“) und ASUS P3B-F mit 256 MB (255 MB frei, 64
  Seitentabellen; mit FM Dateien über NCR8XX aufs ZIP kopiert, CHKDSK
  ohne Fehler); auf dem P3B-F MEM 261.676 KB erkannt, 259.944 KB frei,
  MSD listet alle PCI-Geräte inkl. S3 auf Bus 1 hinter der AGP-Brücke und
  NCR 53C875 (IRQ 10). BIOS-Name zeigte dort „. Awar,Copyright (C)
  1984-98, Award Softwa“ – `rom_str` beginnt jetzt bei „(C)“/„Copyright“,
  wenn die Folge eines davon enthält (davor steht oft Müll); Cache
  bleibt ohne CACHE= bei 1 MB (dynamischer Cache = freier Speicher kommt
  später). Damit ist Phase 1 fertig; nächste Phase 2
  (präemptiv, Sperren je Gerät, asynchrone Plattenzugriffe).

- Speicher sparen für den 386SX mit 2 MB (Wunsch des Nutzers, 15.11.2026;
  „mach, du bist der Experte“). Vorgehen: jede Vergabe (mem_alloc*,
  kseg_alloc) vorübergehend auf Port E9h ausgegeben, in QEMU (isapc,
  2 MB) mitgeschnitten und ausgewertet. Gefunden und geändert:
  (1) Fehler im Treiberlader: `load_driver` benutzte `n` (Seitenzahl)
  für die Namenslänge, bevor im Fehlerfall `mem_free(u, n)` lief – jeder
  Treiber ohne Gerät (AHA154X, NCR5380, NCR8XX … in der mitgelieferten
  CONFIG.SYS) behielt seinen Speicher, zusammen 52 KB; (2) LDTs: unter
  3,5 MB RAM 64 statt 512 Einträge je Task (`nldt`, 4 statt 32 KB);
  (3) Namensgedächtnis (Unicode): Hälften 4 statt 16 KB unter 3,5 MB
  (`uni_half`, 20 statt 44 KB); (4) Spurpuffer der Diskette 36 Sektoren
  nur mit 2,88-MB-Laufwerk, sonst 18; (5) unterhalb des Kernels werden
  nach dem Start 1000h–5FFFh und B000h–FFFFh frei (40 KB; Seite 0,
  6000h–7FFFh für Real-Mode-Aufrufe/Bootsektor, 8000h DMABUF, 9000h–
  AFFFh Bitmap bleiben); (6) geparkte DOS-Boxen (~740 KB, BOX_PARK hält
  sie wie NTVDM offen) gibt `mem_get` (Programme laden, DosAllocSeg)
  auf, wenn sonst kein Speicher da ist – vorher meldeten auf 2 MB nach
  einem DOS-Programm aus CMD 7ZDEC und CHKDSK „zu wenig Speicher“.
  Gemessen mit 2 MB direkt nach dem Start: „BIOS, Boot, Puffer“ 373 ->
  229 KB, verfügbar 836 -> 980 KB. Geprüft in QEMU: 2 MB – DOS-Programm,
  dann 7ZDEC t, CHKDSK, DIR A:, XCOPY \DOS, wieder ein DOS-Programm,
  fsck sauber; 16 MB – 7ZDEC mit 4-MB-Wörterbuch ohne Zwischendatei, Box.
  Weitere Kandidaten (klein): SUBST/JOIN-Pfade 24 KB fest, Seite nur
  für den Deskriptor des Cache-Fensters (kseg_alloc(16)), KCODE3 (60 KB
  Box-Code) auch ohne Box.

- Fehler unter Speichermangel mit mehreren Boxen (22.12.2026; gefunden
  beim Umbau von XMS/EMS, `docs/DOSBOX.md`, alle schon vorher da):
  (1) `v86_create` trug das Seitenverzeichnis der neuen Box ein, bevor es
  genullt war – holte es die nächste Seite durch Auslagern, ging der
  Durchgang über alle Boxen durch den Inhalt der vorigen Benutzung.
  (2) Der Riegel `swap_excl` deckte nur das E/A, nicht Auslagern, Umzug
  (`swap_make_run`) und Einlagern der Box-Seiten – beim Warten auf die
  Platte füllte ein anderer `sw_buf`. (3) `sa_out` setzte Einträge auf
  „ausgelagert“, bevor es den Riegel hatte: wer die Seite brauchte, las
  den Platz, ehe er geschrieben war. (4) Nach `v86_destroy` stand im TSS
  noch das freigegebene Seitenverzeichnis; wartete `task_end` danach auf
  die Platte (Dateien schließen), lud der Taskwechsel zurück CR3 von dort
  – Dreifachfehler. (5) `unpark` (geparkte Box für ein neues Programm
  aufgeben) legte SCRATCH um, während `load_image` daraus kopierte: das
  Programm bekam einen leeren Datenteil und endete mit #GP. Dabei lädt
  `load_image` jetzt erst die Daten, dann den geteilten Code, und setzt
  `ld_*` erst nach dem letzten Schlafpunkt. Belastung (4 MB, je Lauf vier
  Runden mit zwei Boxen per START und einer im Vordergrund, 1–1,5 MB
  EMS/XMS mit Mustern): vorher 1 von 8 Läufen ohne Fehler, danach alle
  (24 von 24, mit dem letzten Stand noch einmal 8 von 8, QEMU).
  (6) `swap_out` sah in zwei Runden über die Boxen nach; stand der Zeiger
  mitten in einer Box, reichte das nicht (Runde eins löscht nur die
  Zugriffsbits) und es hieß „nichts frei“ – jetzt drei. (7) Nur in 86Box:
  RETF in V86 lädt dort CS = FFFFh, bevor es den Seitenfehler der
  ausgelagerten Stapelseite meldet; die Box lief bei FFFF:IP weiter (#UD).
  `stk_in` in `v86.c` holt die Stapelseite deshalb vor jedem Rücksprung in
  die Box (Falle und Takt). Watcom wirft Lesezugriffe ohne Ziel trotz
  `volatile` weg, daher `#pragma aux touch2`.
  30.12.2026: (8) Stillstand mit vier Boxen und 2 MB,
  weil ein Task ohne Kontext `klock` nicht abgab (`docs/BIGLOCK.md`,
  „Auslagerungsdatei“, auch in 6.8.2). (9) Nur 6.9: `swap_outr` prüfte jeden Eintrag einzeln über
  `pte_at`; fand es nicht gleich acht Seiten, suchte der Prozessor fast nur
  noch. `next_p` springt jetzt in der eingeblendeten Tabelle zur nächsten
  Seite im RAM: vier Boxen, die mit 2 MB ihren ganzen Speicher benutzen,
  brauchen in QEMU meist rund 15 statt 25 bis über 75 Sekunden, auf dem
  386SX/40 in 86Box der ganze Prüflauf 141 statt 273 Sekunden.

## Arbeitspuffer zurückgeben (`SEG_FRESH`, 6.7, 24.12.2026)

`DosSegCtl` 15 (`sa_fresh` in `kernel/segpg.c`): Ein Programm verwirft den
Inhalt eines eigenen Datensegments im Programmbereich, ohne das Segment
freizugeben. Seiten im Speicher und Plätze in der Auslagerungsdatei werden
frei, die Einträge stehen wieder auf `PTE_LAZY` (beim nächsten Zugriff
genullt). Größe, Selektor und Zusage bleiben, darum muss `sa_room` nicht
gefragt werden, und der spätere Zugriff kann nicht scheitern. Abnehmer:
das Schattenbild der GUI, wenn die Karte selbst zeichnet
(`docs/GUI-NATIV.md` „Die Karte zeichnet selbst“). Auf `5.x` gibt es den
Aufruf nicht (keine Seiten).

## Neue Sitzung bei vollem Speicher (6.8, 27.12.2026)

`vio_open` holt den Bildschirmpuffer mit `mem_alloc` (läuft auch ohne
Kernelsperre) und scheitert, wenn nichts frei ist. `FAPI_EXECPGM` räumt
dann mit `mem_get` auf (umziehen, auslagern) und öffnet die Sitzung noch
einmal. Vorher ging bei 4 MB neben einer DOS-Box kein zweites Textfenster
auf, obwohl die Auslagerungsdatei fast leer war. Regel: Speicher beim
Programmstart immer über `mem_get`/`kf_mem_get` holen, nicht `mem_alloc`.
