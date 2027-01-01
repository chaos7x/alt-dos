<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# DOS-Boxen (V86, DPMI, virtuelle Geräte)

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- Sam & Max CD (DOS/4GW 1.95) stürzte beim Start ab (vom Nutzer
  gemeldet, 23.11.2026; mit der CD-Demo von archive.org nachgestellt –
  nur zum Testen, nicht im Repository; in QEMU nur ohne VME-Unterschied
  unsichtbar, in 86Box P3B-F sichtbar). Zwei Ursachen: (1) der
  iMUSE-Soundtreiber holt per DPMI 000Ah einen Alias seines Codes, setzt
  mit 0009h CL=93h (DPL 0) und speichert darüber DS; unsere 0009h lehnte
  DPL ≠ 3 ab (8021h), der Interrupt-Handler lief dann mit DS=0 – jetzt
  setzen 0009h/000Ch DPL wie andere Hosts selbst auf 3. (2) DOS/4GW lädt
  in seinem 16-Bit-Teil Selektor 40h (BIOS-Daten, wie unter Windows/
  DOSEMU); GDT 40h ist bei uns ein Kernelfenster -> #GP mit Fehlercode
  40h. `sel40` (v86.c) ersetzt POP ES/DS/FS/GS und MOV Sreg,r16 mit 40h
  durch einen LDT-Eintrag Basis 400h/Grenze FFFFh (`s40[t]`, neu je
  DPMI-Start). Gefunden mit QEMU-Monitor (`x/…xb` im Speicher der Box,
  ndisasm) und Spur über Port E9h. Testfalle: die Demo sucht
  `\SAMDEMO.CD\SETMUSE.INI` (Verzeichnis der CD). Geprüft: 86Box P3B-F
  (Vorspann mit Ton), QEMU (Demo, DOOM 1.9 Timedemo). Diskette 1 war
  danach voll – NSLOOKUP auf Diskette 3.

- Joystick (Wunsch des Nutzers, 23.11.2026): v86.c `joy_ports` gibt 201h
  in der I/O-Bitmap frei, sobald die Box vorn darauf zugreift (wie
  spk_ports; spk_ports(t, 0) schließt ihn mit), hinten liest die Box FFh
  („kein Joystick“). `joy_read`: anstoßen, 201h lesen, Zeit über PIT
  Kanal 0 (Latch, Teiler kpit_div), bis alle Achsenbits fallen, höchstens
  3580 Schritte (3 ms) mit CLI; µs = Schritte · 0,838 ohne Division.
  INT 15h AH=84h (DX 0 Tasten, 1 Achsen in µs), FAPI 5Fh `FAPI_JOYSTICK`
  (`struct fapi_joy`, 5Fh in beiden Linien frei) -> `joy_fapi` (v86.c,
  KTEXT3), `\DEMO\JOYTEST [/1]`. Geprüft in 86Box 386DX/40 (AWE32 mit
  Gameport): JOYTEST und INT 15h zeigen Taste 1 und X/Y 314/854 µs, die
  direkte Schleife in der Box endet nach 174 Durchläufen. 86Box bildet
  den Joystick nur mit einem Joystick am Rechner nach – die lokale Kopie
  hat dafür `JOYFAKE="x y Tasten"` (qt/sdl_joystick.c, nicht im
  Repository) und `joystick_type`/`joystick_0_nr = 1` in [Input devices].
  Offen (Nutzer, 23.11.2026: hat keinen Joystick): ein Test mit echtem
  Joystick und einem Spiel in der Box fehlt – geprüft sind nur die
  festen JOYFAKE-Werte (Kalibrierung, Bewegung, mehrere Tasten nicht).
  Dabei gefunden (älter): mit Joystick meldet 86Box zusätzlich einen
  PnP-Gameport (BOX0002), dessen Ressourcendaten als FFh kamen – pnp.c
  `card()` las daraus endlos „lange Einträge 7Fh“ der Länge FFFFh, der
  Start hing nach „F8“. Jetzt Ende bei Tag FFh, Länge über 1 KB oder
  4 KB Ressourcendaten. Testfalle: in 86Box liefen alte Instanzen nach
  `pkill` weiter (mehrere auf demselben Abbild!) – run86.sh nimmt -9, und
  das Muster muss passen (`build/src/86Box`, nicht `86Box -P` – der Aufruf
  lautet `86Box -N -P`; vor jedem Lauf `pgrep -af 86Box` prüfen).

- Verzeichnis der DOS-Boxen heißt `\DOS\MDOS` (vorher `\DOS\BOX`;
  Wunsch des Nutzers, wie OS/2 `\OS2\MDOS`, auch auf 5.x): FREEDOS.IMG,
  COMMAND.COM, MEM.EXE + MEM.DE (FreeDOS-MEM, BOXSHELL setzt
  NLSPATH/LANG=DE), DOSBOX.INI, SETVER.LST; `%MDOS%` (bis 6.7 `%DOSBOX%`) zeigt dorthin, BOXSHELL
  `drvpos` (zweiter Buchstabe im PATH jetzt bei t_path+17). Alte Platten:
  Inhalt von `\DOS\BOX` nach `\DOS\MDOS` verschieben.
  `CON` als Gerät beim Öffnen (vom Nutzer beim Sperrtest gemeldet,
  21.11.2026: `COPY CON Datei` -> „Datei oder Pfad nicht gefunden“ –
  dev_name kannte CON nicht): eigener Eintrag mit OF_CON (con_read,
  Strg+Z = Ende). In QEMU geprüft: COPY CON, COPY x CON, TYPE CON.
  Gerätenamen (Liste vom Nutzer, wie MS-DOS/Windows): CON, PRN, AUX, NUL,
  COM1–9, LPT1–9, auch mit Endung, sind als Datei- und Verzeichnisname
  verboten – kernel.c `res_name` in CREATE (nach `dev_name`: echte
  Geräte öffnen weiter), MKDIR und MOVE-Ziel -> FAPI_ERR_DENIED.

- DOS-Box (6.0) und Kompatibilitätsbox (5.1): Umgebung mit
  `DIRCMD=/OGN` (Wunsch des Nutzers: DIR zeigt Verzeichnisse zuerst wie
  `DIR /O`; ein eigenes DIRCMD aus der Umgebung geht vor). BOXSHELL hat
  den Lesepuffer aus RBSHELL (`rd_cache`, READ bis 1 KB aus einem
  1-KB-Puffer, jeder andere Redirector-Aufruf verwirft ihn) – das MEM von
  FreeDOS liest MEM.DE byteweise, sonst je Byte ein Weg durch den Kernel.
  In QEMU geprüft: DIR, MEM deutsch, COPY von MEM.DE/COMMAND.COM gleich.
  Mehr konventioneller Speicher in der Box (Anlass: Elvira 1990 meldet
  „Not enough memory“ – unter MS-DOS 6.22 läuft es mit 635 KB frei, mit
  560 KB nicht; die Box hatte 618 KB): Box-CONFIG.SYS `FILESHIGH=20`,
  `LASTDRIVEHIGH=Z` (+3 KB), BOXSHELL verlegt sich beim Start selbst in
  eine UMB (`go_high`: Block nur oben per 5801h 41h, alles ab PSP
  kopieren, PSP-Elternverweis/JFT-Zeiger/INT 22h–24h und MCB-Besitzer +
  Name umtragen, SS/CS umsetzen, 50h, alten Block frei; kein Platz oben
  -> bleibt unten) und gibt seine Umgebung frei (Kinder bekommen envbuf,
  PSP:2Ch zeigt dorthin). In QEMU: 627 KB frei, größtes Programm 626 KB
  (mit FreeCOM resident; direkt aus CMD 2,5 KB mehr), mit EMS-Rahmen und
  nur 4 KB UMB wie vorher 620 KB; SET, DIR, EXIT, HALLO aus CMD gehen.
  EMS-Rahmen je Box (vom Nutzer gemeldet: mit EMS_MEMORY_LIMIT=0 blieb
  der Seitenrahmen da): der Rahmen steht fest, bevor FreeDOS die UMBs
  verteilt – die INI-Werte je Programm kommen zu spät. Jetzt liest
  kernel.c `ini_noframe` beim Anlegen der Box (load_img) DOSBOX.INI
  ([*], dann [NAME.EXT] des Programms aus load_dos, `box_prog`):
  EMS_MEMORY_LIMIT=0 oder neu EMS_FRAME_LOCATION=NONE -> `ems_nf[t]`,
  v86.c nimmt `EFR(t)` statt ems_frame (kein Rahmen, INT 67h 80h, 64 KB
  UMB). Eine geparkte Box behält ihren Stand. In QEMU geprüft: [*]
  EMS_MEMORY_LIMIT=0 -> MEM in der Box ohne EMS, oberer Speicher 68 statt
  4 KB, größtes Programm 627 KB.
  EMS bis 32 MB je Box (vom Nutzer gemeldet: mit -1 nur 4 MB): v86.c
  `EMS_MAXP` 2048 Seiten wie EMS 4.0/OS/2, Verwaltung `ems_tab` jetzt 4
  Seiten am Stück (mem_alloc, erst beim ersten Handle): ET_BASE
  Erstseiten, ET_OWN Besitzer, ET_IDX Seitennummer im Handle (ems_slot
  prüft zuerst `ems_fs` + k, sonst Suche), ET_NAME, ET_SAVE (47h/48h);
  `ems_np`/`ems_ml` 16 Bit, 4Eh-Zuordnung 12 Byte (Handle, Seite als
  Wort). In QEMU mit ET.COM geprüft (-1: 0800h Seiten, 16 MB anlegen,
  Seite 1000/5 mit Mustern, 4E00/4E01, freigeben; Speicher danach gleich).
  Vom Nutzer in 86Box bestätigt: 32 MB EMS mit -1.
  Elvira selbst stürzt auch unter MS-DOS mit QEMM ab (#6 bei 0000:0073,
  INT 8/9 auf 0:0 – wie in der Box). Auflösung (Nutzer): Elvira wird
  über ELVIRA.BAT gestartet (`runvga gamepc /s >tmp.txt`, vorher
  SETUP.EXE); RUNVGA ohne Argumente meldet irreführend „Not enough
  memory“ und lässt INT 8/9 auf 0:0. So aufgerufen läuft es in der Box.

- **MSCDEX in der DOS-Box** erledigt (17.11.2026, für 6.1 abgestimmt;
  in QEMU mit einer genisoimage-CD und einem Testprogramm geprüft – nur
  im Scratchpad): BOXSHELL leitet INT 2Fh AH = 15h über INT E0h 20h (AL
  = Unterfunktion) an `mscdex` (redir.c, KTEXT3); ändert der Kernel AX
  nicht, stellt BOXSHELL AH = 15h wieder her (CF dabei über PUSHF
  sichern – CMP zerstörte es). CD-Laufwerke = AT-DOS-Laufwerke mit
  2048-Byte-Blöcken (`kf_cd_blocks`, kernel.c; ISO-Loop zählt mit),
  Blöcke lesen über `kf_cd_read` (blk_read, sel 0 = im DMABUF lassen).
  Unterfunktionen 00 (Zahl/erstes), 01 (Liste ohne Treiberkopf), 02–04
  (Dateinamen aus dem PVD), 05 (VTOC), 08 (absolut lesen), 09 (schreib-
  geschützt), 0B (AX 5AD8h, BX ADADh), 0C (2.21), 0D (Buchstaben), 0E/0F
  nicht unterstützt, 10 Geräteauftrag: IOCTL-Eingabe 0/1/4/6/7/8/9/10/
  11/12/15 (Größe aus dem PVD – Treiber melden oft FFFFFFFFh), READ LONG
  (gekocht, HSG oder Red Book), Öffnen/Schließen/Abspielen/Halt als
  „erledigt“, sonst 8103h. CD-Audio seit 17.12.2026 (6.6,
  `docs/MULTIMEDIA.md` Stufe 3): IOCTL 10/11 aus der TOC, 12 Q-Kanal,
  15 Audiostatus, PLAY AUDIO (132), STOP AUDIO (133, erst Pause, dann
  Stopp), RESUME (136), Belegt-Bit 0200h solange die CD spielt; ohne
  Audio im Treiber (ISO-Loop) wie vorher eine Datenspur. MSF ohne 32-Bit-
  Mul/Div. Ergebnis: 1500h BX=1 CX=4 (E:), 1505h CD001, 1508h Block 16,
  1510h Größe 175 = ISO, 1502h Copyright-Datei. Offen: echte Spiele mit
  MSCDEX-Prüfung (beim Nutzer).
  Diskette dafür: CUT, HEAD, TAIL, WC, UNIQ, TR, COMPRESS nur noch auf
  der Platte (`HDDOS`), danach 105 KB frei. Die Auslagerungsdatei wächst nicht.

- Konventioneller Speicher erst bei Benutzung (6.9, 30.12.2026, Wunsch des
  Nutzers, wie in der 7.x): `v86_create` trägt die 640 KB ab 64 KB nur als
  Zusage ein (`PTE_LAZY`, dieselbe Technik wie bei XMS, EMS und DPMI), die
  Seite holt `lazy_in` (swap.c) genullt beim ersten Zugriff, auch wenn der
  Kernel für die Box zugreift. Die ersten 64 KB sind gleich da: auf dieselben
  Seiten zeigt der Umlauf der HMA. Ohne Auslagerungsdatei (Vorgabe über
  16 MB RAM, `SWAPPATH=OFF`) wird weiter alles sofort belegt, eine Zusage
  wäre dort nicht einzulösen. Reicht `vm_room` nicht für die ganze Box,
  startet sie nicht; geparkte Boxen gibt `load_img`/`load_cm` vorher auf.
  Gemessen (MEM, „DOS-Boxen“): eine Box mit COMMAND.COM 252 statt 756 KB,
  zwei 504 statt 1.512 KB; mit 4 MB und zwei Boxen verfügbar 1.820 statt
  816 KB. Mit 2 MB gingen beim Start einer Box 212 KB in die
  Auslagerungsdatei, jetzt nichts. Wer die 640 KB füllt, spart nichts:
  Windows 3.11 fasst beim Start alles an. Geprüft in QEMU mit 2, 4, 16 und
  32 MB und ohne Datei (bis sieben Boxen gleichzeitig, je ganzer Speicher
  mit Mustern, Dateien hinein und heraus), `tests/durchsicht/box/dos.sh`,
  Windows 3.11, DOOM; in 86Box 386DX/40 mit 4 MB (vier volle Boxen
  gleichzeitig, Windows 3.11 bis zum Programm-Manager, DOOM demo3 9.108
  statt 9.125 Takte) und 386SX/40 mit 2 MB (vier volle Boxen, `CHKDSK`
  sauber). Prüfung: `tests/durchsicht/box/voll.sh`.
- XMS und EMS mit Auslagerung (22.12.2026, `kernel/vmem.c`): eine Box
  sieht jetzt freien RAM **und** freien Platz der Auslagerungsdatei als
  XMS/EMS (`vm_room`: RAM + freie Plätze − schon zugesagte Seiten − 64 KB
  Reserve; darüber gelten weiter `XMS_MEMORY_LIMIT`/`EMS_MEMORY_LIMIT`).
  Mit Datei wird Speicher nur zugesagt (`PTE_LAZY` wie bei DPMI 0501h),
  die Seite kommt beim ersten Zugriff; ohne Datei (`SWAPPATH=OFF`) wird
  sofort belegt, eine Zusage wäre dort nicht einzulösen. EMS-Seiten waren
  bis dahin nie auslagerbar: sie liegen jetzt im Modulbereich der Box
  (32 MB ab linear 3E000000h, ohne `PTE_U`), der Rahmen ist ein zweiter
  Eintrag auf dieselbe Seite und hält sie fest, solange sie dort steht.
  4 MB RAM, leere Box mit Grenze −1: XMS 1.792 -> 8.832 KB, EMS 2.544 ->
  9.008 KB; 6.000 KB EMS gingen vorher gar nicht. Passt eine Anforderung
  nicht mehr in RAM und Datei, meldet die Box „kein Speicher“ wie bisher.
  Geprüft in 86Box (386DX/40, 4 MB, AHA-154xC): 6.000 KB XMS und EMS
  hintereinander je mehrfach mit Mustern gelesen (je rund 11 s, vorher
  „nicht belegt“ bei EMS), danach 4 × drei Boxen gleichzeitig mit
  1–1,5 MB, alle 18 Läufe richtig, Platte sauber; DOOM 1.9 Shareware
  `-timedemo demo3` (ohne Ton) läuft mit 4 MB durch: 9.054 Takte = 8,2
  Bilder/s, alter Stand 9.038. QEMU mit 2, 4 und 16 MB und mit
  `SWAPPATH=OFF`. Behobene Fehler dabei: `docs/SPEICHER.md` „Fehler unter
  Speichermangel mit mehreren Boxen“.
- DOS-Boxen, Phase 3 Stufe 1 erledigt (in QEMU geprüft): Grundlage V86.
  Umbau des Kerns dafür: (1) **Kernel-Alias**: paging.c trägt jede
  Seitentabelle zusätzlich bei Verzeichniseintrag 512+i ein (physisch
  ab linear 80000000h = `KALIAS`), `alias_on()` rechnet danach alle
  Speicherdeskriptoren der GDT um (Gates nicht) und lädt GDTR/IDTR neu,
  `put_desc` addiert KALIAS selbst, sobald `k_alias` gesetzt ist,
  `desc_base` zieht ihn ab. Physische Adressen (`buf_phys`, DMA) bleiben
  physisch. Linear 0–4 MB gehört damit frei der laufenden Box.
  Lehre: LGDT/LIDT im 16-Bit-Code laden nur 24 Bit Basis – Präfix 66h
  nötig (`k2_lgdt`), sonst bleibt die GDT bei 0002xxxxh. (2) **Alle TSS
  386** (`struct tss386` in kern.h, 104 Byte, `tss_init`, `ACC_TSS`
  89h): CR3 je Task (die CPU lädt es beim Wechsel, schreibt es aber nie
  zurück – deshalb auch `tss_k.cr3` nach paging_init setzen), iomap
  hinter der Grenze (jeder Port aus Ring 3/V86 = #GP). (3) **Alle Gates
  386-Interrupt-Gates** (8Eh): nur sie führen aus V86 in den Kernel.
  Rahmen 32 Bit (EIP, CS, EFLAGS je 4 Byte, aus V86 dazu ESP, SS, ES,
  DS, FS, GS), alle Handler enden mit IRETD, sichern mit PUSHAD (Programme
  in Boxen nutzen 32-Bit-Register). irq0/irq13 prüfen „aus Ring 3“ jetzt
  als EFLAGS.VM oder CS-RPL 3. EXC legt einen 4-Byte-Fehlercode ab.
  Watcom benutzt im Kernel FS/GS (sieht man im Registerabzug) – die
  386-TSS sichern sie jetzt mit.
  Box (`kernel/v86.c`, KTEXT2): .COM -> `load_com` (kernel.c; COMMAND
  lehnt .COM nicht mehr ab), `v86_create`: Seitenverzeichnis (0 = eigene
  Tabelle, ab 512 wie der Kernel), Seitentabelle mit 640 KB eigenen
  Seiten (einzeln, nicht zusammenhängend), ROM C0000–FFFFF 1:1 nur
  lesen, A0000–BFFFF fehlt (Stufe 2), eigene Seite F0000 mit Stummeln
  „ARPL n; IRET“ je Vektor (ARPL ist in V86 #UD -> Dienst n, wie die
  BIOS-Haken von Windows 386), HMA = Umlauf auf 0–64 KB. PSP bei
  1000:0000 (Befehlszeile mit Leerzeichen vorn wie DOS), TSS mit VM|IF,
  IOPL 0. Monitor `v86_exc` aus exc_common (EFLAGS.VM): #GP -> CLI/STI/
  PUSHF(D)/POPF(D)/INT n/INT3/INTO/IRET(D)/HLT/IN/OUT/INS/OUTS mit
  Präfixen, virtuelles IF/IOPL/NT in `vfl[t]`; INT n über die IVT der
  Box, zeigt der Vektor noch auf den Stummel, gleich den Dienst (ein
  Trap statt drei); #DE/#DB/INT3/INTO/BOUND in die IVT der Box; sonst
  (#PF, unbekannter Befehl) beendet `fault()` die Box (`fault_vm`).
  Dienste über die Sitzung des Tasks (`box_ctl` in kernel.c für Task,
  Sitzung, Schlafen, Ende). Box-Speicher über das rohe Fenster `VWIN`
  (Basis ohne Alias, nur im Kontext der Box gültig). `v86_destroy`
  schaltet auf das CR3 des Kernels um, wenn die Box sich selbst beendet,
  bevor ihr Seitenverzeichnis frei wird.
  Lehren: in exc_common erst PUSHAD, dann BP setzen (sonst verliert die
  Box BP); nach `pop ds` ist DS = 0 (aus V86 genullt) – QEMU liest dann
  ohne #GP aus linear 0 der Box, echte CPUs lösen #GP aus: danach nur
  über SS zugreifen. Geprüft: HALLO (Ausgabe, IF, eigener INT 60h,
  32-Bit-Register über Taktinterrupts, Befehlszeile, ERRORLEVEL 5), zwei
  Boxen mit Rechenschleife gleichzeitig in eigenen Sitzungen (COMMAND
  bleibt bedienbar, Strg+C beendet je eine, Speicher kommt ganz zurück),
  #PF auf B800 und `mov eax,cr0` beenden nur die Box; Regression XCOPY
  IDE <-> NCR8XX, CHKDSK, GRAFIK 12, SHUTDOWN, fsck sauber; isapc 2 MB,
  512 MB, alle Vergaben über 256 MB. Erstes Codesegment jetzt 63,3 KB –
  vor weiterem Code Seltenes nach KTEXT2 verschieben. Offen: MEM zählt
  Box-Speicher unter „BIOS, Boot, Puffer“. Vom Nutzer in 86Box
  bestätigt: drei HALLO-Boxen gleichzeitig, dabei Dateien über NCR8XX
  kopiert, CHKDSK ohne Fehler; auf dem 386SX mit 2 MB zwei HALLO-Boxen
  gleichzeitig, dabei kopiert.
  Lehre (Kernel-Panik auf der 486 in 86Box: #GP bei `task_jump`, Fehler-
  code 00E0h = Puffer von Sitzung 3): das 386-TSS sichert ES/FS/GS und
  lädt sie beim Zurückwechseln; Watcom hält Fernzeiger in FS/GS (z. B.
  Sitzungspuffer), `vio_close` löscht den Deskriptor -> beim Wechsel
  zurück in einen Task mit altem FS ein leerer Deskriptor. `task_jump`
  legt jetzt ES = KDATA, FS = GS = 0 ins TSS und holt FS/GS danach vom
  Stack zurück, nur wenn noch gültig (`sanitize_sel`). QEMU traf die Lage
  im Nachstellversuch nicht. Danach vom Nutzer auf der 486 bestätigt:
  drei Box-Sitzungen beendet, dabei kopiert, CHKDSK ohne Fehler, keine
  Panik mehr.
  Stufe 2 erledigt (in QEMU geprüft): Bildschirm – `v86_start` (aus
  task_create, sobald die Sitzung feststeht) schaltet die Sitzung ins
  Vollbild (`vio_setmode(s, 1, t)`, wie EDIT) und trägt die zwei Seiten
  des Sitzungspuffers (`vio_buf_lin`) bei B8000/B9000 in die Seiten-
  tabelle der Box ein; A0000–BFFFF sonst eine Ersatzseite. Änderungen
  erkennt `v86_poll` (im Scheduler vor vio_flush) am Dirty-Bit der beiden
  PTE: löschen, `vio_dirty(s)`; läuft gerade die Box selbst, CR3 neu
  laden (sonst hält der TLB D=1 und die CPU setzt es nie wieder). Ohne
  Kernelsperre, SCRATCH mit win_save/restore. `v86_destroy` gibt B8/B9
  nicht frei, merkt sich den Text bis zur Cursorzeile (`capture`), nach
  `vio_task_end` gibt `v86_replay` ihn in der Sitzung des Aufrufers aus
  (wie die NT-Konsole; sonst verschwände die Ausgabe eines DOS-Programms
  mit dem Vollbild). INT 10h/21h-Ausgabe schreibt selbst in B800 (`vtty`,
  Cursor im BIOS-Datenbereich 450h, `cur_put` -> vio_setcur), kein
  vio_tty/ANSI mehr. BDA beim Anlegen aus dem echten (physisch 400h)
  kopiert, Bildschirmfelder 80x25, Takt 46Ch aus der Echtzeituhr
  (`rtc_ticks`, ohne 32-Bit-Division). Takt: `account` rechnet 100 Hz in
  18,2 Hz um (vt_acc in Tausendsteln); solange INT 8 und 1Ch auf den
  Stummeln stehen, zählt nur 46Ch weiter, sonst virtueller INT 8 (eigener
  Stummel F000:0400 „ARPL 8; INT 1Ch; IRET“). Tastatur: kbd_irq ruft
  `v86_key` (außer Alt+Esc – sonst beendete Esc die Box beim Wegschalten,
  im Test passiert) -> Scancode-Ring je Box im Vordergrund; INT 9 nur
  zugestellt, wenn umgebogen, sonst holt Port 60h aus dem Ring; INT 16h
  weiter über kbd_get (deutsche Belegung). Zustellung `inject` beim
  Rücksprung (Ende von v86_exc und aus irq0 nach preempt: `v86_tick`,
  Zeiger auf EIP im Rahmen), nur bei virtuellem IF, `vimr`/`visr`
  (EOI an Port 20h löscht das niedrigste Bit, die Standard-Stummel für 8/9
  auch). Ports: 20h/21h, 60h/64h, 61h (Refresh-Bit kippt), 40h–43h
  (Zähler läuft), 3DAh/3BAh (Rücklauf kippt), 3D4h/3D5h Cursor 0Ah, 0Eh/0Fh (`crt_pos`, getrennt
  von 450h, hinter dem Bild = versteckt);
  Rest FFh/verpufft. BIOS: INT 10h 00/01/02/03/05/06/07/08/09/0A/0E/0F/
  11/12/13/1A, 11h, 12h, 13h (CF), 15h (86h warten, 88h = 0), 16h (00h
  liefert graue Tasten mit AL 0 wie das AT-BIOS), 1Ah 00–04, 33h AX=0;
  INT 21h dazu 2Ah/2Ch. Test `\DEMO\BOXTEST.COM` (apps/boxtest.asm):
  B800 mit Farben, INT 1Ch zählt (131 Takte in ~7 s), INT 9 mit Port 60h
  und EOI, Rücklauf-Schleife, Rollen per INT 10h; im Hintergrund per
  START läuft der Takt weiter, Alt+Esc hin und zurück, Strg+C, Speicher
  danach wie vorher; XCOPY über NCR8XX neben BOXTEST, fsck sauber; isapc
  2 MB. Beobachtung: eine Box, die an 3DAh wartet, trappt pausenlos und
  nimmt anderen ihre Zeitscheibe (erledigt: `idle_poll`, siehe
  „IDLE_SENSITIVITY“ unten).
  Vom Nutzer in 86Box (386SX, 4 MB) bestätigt: zwei BOXTEST gleichzeitig, dabei Dateien
  auf D: kopiert, CHKDSK ohne Fehler.
  Stufe 3, erster Schritt erledigt (in QEMU geprüft): FreeDOS in der
  Box. FreeDOS-Kern (d6791ad, 386, FAT32, ohne UPX) und FreeCOM deutsch
  (d52ba90) vom Nutzer erlaubt aus dem Quelltext gebaut (GitHub-Releases
  und ibiblio sperrt das Netz der Umgebung, git geht), als Binärdateien in
  `freedos/` (README.txt mit Herkunft, COPYING, `tools/freedos.sh` baut
  neu). build.sh legt `build/freedos.img` an (360 KB, `mformat -B
  fat12com.bin`, KERNEL.SYS zuerst, COMMAND.COM, BOXSHELL.COM, CONFIG.SYS
  mit `SWITCHES=/F /N` und `SHELL=A:\BOXSHELL.COM`, AUTOEXEC.BAT) ->
  `\DOS\MDOS\FREEDOS.IMG`; `DOSBOX.CMD` = `START %MDOS%\FREEDOS.IMG`, die
  Variable (seit 6.8 nur der Ordner `X:\DOS\MDOS`; bis 6.7 `DOSBOX=` mit dem
  Abbild, 27.12.2026, Wunsch des Nutzers: der Name klang nach dem Emulator,
  und den DOS-Kern bestimmt `DOS_KERNEL=` in der DOSBOX.INI – der Kernel
  startet auch auf diesen Pfad hin den eingestellten) setzt der Kernel wie
  COMSPEC. Kernel: Endung `.IMG` -> `load_img`
  (Bootsektor nach 0:7C00, DL = 0, Abbild bleibt offen in `box_img[t]`),
  `box_ctl(BOX_READ)` liest einen Sektor nach `box_sec` (mit Kernel-
  sperre; erst danach legt v86.c VWIN um – ifs_read kann schlafen, eine
  andere Box verbiegt sonst das Fenster). v86.c: INT 13h nur Laufwerk 0
  (00/02/04/08/15/16/17/18, 03 = schreibgeschützt), CHS mit der Geometrie
  aus dem BPB (`v86_disk`), Diskettenparameter bei F000:0800; BDA: ein
  Diskettenlaufwerk, keine Platten (FreeDOS meldet „no hard disks“).
  INT E0h = Box-Schnittstelle (00h Befehlszeile der Box nach ES:DI, 01h
  Box beenden; 33h, 6.9: USB-Gerät BX als `struct usb_item` nach ES:DI,
  AX = 0, sonst `FAPI_ERR_*` – fest an `USBD.SYS`, damit eine Box so
  keinen anderen Treiber erreicht; 34h, 6.9: Kernelmeldungen, AL = 0 wie
  `FAPI_KLOG` (ES:DI Puffer, CX Länge, DX Stelle -> AX), AL = 1 Zeit seit
  dem Start in 10 ms -> DX:AX; beide `redir_diag` in redir.c, KTEXT3 war
  voll). `apps/boxshell.asm` ist SHELL=: holt die Befehlszeile,
  startet `A:\COMMAND.COM A:\ /E:1024 /K A:\AUTOEXEC.BAT` bzw. `/C
  Befehl`, beendet die Box mit dessen Rückgabewert -> EXIT schließt die
  Box (FreeDOS selbst meldete sonst „Bad or missing Command Interpreter“).
  Strg+C: `v86_fgbox()` – in einer Box mit DOS gehört es dem DOS (kbd.c
  setzt kbd_break_req nicht). Leerlauf: 16 leere INT-16h-Abfragen
  hintereinander, INT 28h und INT 2Fh 1680h schlafen einen Takt; XCOPY
  neben einer wartenden FreeDOS-Box ist nicht langsamer. Geprüft: Start
  bis zur Eingabe, VER, DIR, TIME, deutsche Tasten, Strg+C bricht nur
  die Zeile ab, EXIT. Eine hängende Box beenden Strg+Alt+Ende und der
  Taskmanager (Strg+Umschalt+Esc), siehe unten. Offen: Schreiben aufs Abbild; MEM zählt Box-Speicher unter „BIOS“.
  Vom Nutzer in 86Box (386, AT-DOS386) bestätigt: DOSBOX startet, VER,
  DIR, TIME gehen; COPY auf A: meldet wie vorgesehen „Laufwerk ist
  schreibgeschützt“ (A: ist das gemeinsame Startabbild aller Boxen –
  Schreiben dorthin würde sich zwischen gleichzeitigen Boxen in die
  Quere kommen; beschreibbar werden die AT-DOS-Laufwerke über den
  Redirector).
  Redirector erledigt (in QEMU geprüft: MD/CD/RD, COPY in beide
  Richtungen mit 25/27 KB – Inhalte gleich, REN, DEL *.*, TYPE, Umleitung
  `>`, Programm von C:, VOL; fsck sauber): BOXSHELL trägt die AT-DOS-
  Laufwerke (INT E0h 12h) als Netzlaufwerke in die CDS ein (Flags C000h,
  Backslash-Offset 2), meldet die SDA (5D06h -> INT E0h 11h) und biegt
  INT 2Fh 11xxh auf INT E0h 10h um (`retf 2` mit `inc sp` – ADD zerstört
  CF). `kernel/redir.c` (KTEXT2) erledigt die Unterfunktionen mit den
  FAPI-Funktionen über `box_fapi` (Kernelpuffer: `fapi_kcall`, sonst
  setzt fapi_inner RPL 3 auf den Selektor), Box-Speicher über das
  Fenster `RWIN_SEL(t)` je Task. FreeDOS-Eigenheiten: Argument auf dem
  Stack (beim TSR [SP+8]), Datenpuffer bei READ/WRITE ist die DTA der SDA
  (FreeDOS setzt sie auf den Puffer), CLOSE zählt die SFT selbst herunter,
  DOS prüft vor jedem Schreiben den Modus im SFT (bei CREATE ist das
  Argument das Attribut -> Modus 2 eintragen). Lehren: FreeCOM-COPY setzt
  erst die Größe (Schreiben mit 0 Byte -> FAPI 52h DosNewSize); DEL *.* löscht zwischen
  FINDFIRST/NEXT – Suche zählt Einträge, daher letzten Namen je Suche
  merken (`slast`) und zurückgehen, wenn er fehlt. Bezeichnung (Attribut
  08h) über FAPI_LABEL. Lesen+Schreiben (in QEMU geprüft, auch Kürzen
  über mehrere Cluster, fsck sauber): `DosOpen` CX = `OPEN_RW` (2, Datei
  muss da sein, allein offen wie CREATE – `in_use`; Schreibschutz/
  Verzeichnis -> DENIED), Handle bekommt IFS_F_WRITE, gelesen wird über
  dasselbe Handle. FAPI 52h `DosNewSize` (wie OS/2) -> `ifs_setsize`
  (fat.c): kürzen über den neuen Treiberaufruf `truncate` (letzter Eintrag
  in `struct ifs_driver`, `fat_truncate` gibt die Kette hinter dem
  Cluster mit Byte size-1 frei), verlängern für jedes IFS mit Nullen über
  `write`. Stub: OPEN_RW = 3D02h, NewSize = Seek + Schreiben mit 0 Byte.
  Weiter offen: dieselbe Datei in mehreren Handles gleichzeitig (Leser und
  Schreiber schließen sich aus, Größe je Handle).
  SETVER (Wunsch des Nutzers): `SETVER.EXE` (FAPI, gebunden – läuft auch
  in der Box), Tabelle als Text in `X:\DOS\MDOS\SETVER.LST`
  (Startlaufwerk aus %MDOS%, sonst %COMSPEC%), höchstens 48 Einträge
  (BOXSHELL liest 1023 Byte). BOXSHELL holt das Startlaufwerk (INT E0h
  13h), liest die Liste und legt die Tabelle im MS-DOS-Format (Länge,
  Name, Haupt-, Nebenversion, 0 = Ende) resident ab, Zeiger in LoL+37h –
  FreeDOS wertet sie beim EXEC aus (task.c `SetverGetVersion`). BOXSHELL
  gibt FreeCOM eine Umgebung mit `MDOS=X:\DOS\MDOS` mit.
  Start aus CMD.EXE erledigt (in QEMU geprüft: HALLO, eine DOS-.EXE
  (MZ ohne FX), .BAT, ERRORLEVEL 5/7 kommt an, `COMMAND` interaktiv im
  aktuellen Verzeichnis, DOSSTART=SESSION; FX-Programme, gebundene und
  .CMD weiter nativ): kernel.c `dos_kind()`, seit 6.8 `prog_kind` in progkind.c (.COM, .BAT, .EXE ohne
  FX-Signatur „CH“ bei e_lfanew) -> `load_dos()`: Befehlszeile der Box =
  8.3-Pfad (`ifs_namepath(..., 1)`) + Argumente, `load_img` von
  `X:\DOS\MDOS\FREEDOS.IMG` des Startlaufwerks (fehlt es, ein .COM wie
  früher in der nackten Box über `load_com`). Gilt für jedes ExecPgm,
  also auch START/FM. `DOSSTART=SESSION` (`dos_session`): EXEC_SYNC wird
  für DOS-Programme (`dos_cmd`) zu EXEC_ASYNC. BOXSHELL: bei /C erst
  INT 10h 0003h (sonst gäbe `v86_replay` die FreeDOS-Startmeldungen an
  CMD zurück), dann INT E0h 14h (QCURDIR des Box-Tasks, der Laufwerk und
  Verzeichnis vom Aufrufer erbt; 8.3, weil die Box kein LFN-Merker hat)
  -> 0Eh + 3Bh, A:/B: nicht (gibt es in der Box nicht). CMD: `.BAT` ist
  Typ 4 (geht an ExecPgm, nicht mehr an run_batch), `COMMAND[.COM]
  [/C x]` -> `%MDOS%\FREEDOS.IMG` mit den Argumenten. Erstes Codesegment danach
  62,7 KB. Tempo (vom Nutzer gemeldet: auf dem 386SX dauert es, bis die
  Ausgabe kommt, auf der 486 deutlich kürzer): gezählt je HALLO-Aufruf
  ≈ 8.400 Monitor-Traps (CLI/STI je ~1.600, INT n 3.300, IRET 1.600)
  und 348 Sektoren vom Abbild – fast alles Start von FreeDOS/FreeCOM.
  BOXSHELL startet `.COM`/`.EXE` jetzt direkt (4B00h, Rest der Zeile als
  Befehlszeile, `direct`), FreeCOM nur für `.BAT`/interaktiv: 167
  Sektoren, ≈ 6.000–6.700 Traps. Der Rest ist der FreeDOS-Start (u. a.
  Startmeldungen über INT 10h je Zeichen). Tasten, die während des Starts
  getippt werden, gehen an die Box und verfallen.
  Box offen halten erledigt (wie NTVDM, in QEMU geprüft: mehrere DOS-
  Programme hintereinander mit Verzeichniswechsel, ERRORLEVEL, .BAT,
  COMMAND nimmt dieselbe Box, nach EXIT des Besitzers ist der Speicher
  wieder frei): BOXSHELL meldet nach jedem Programm INT E0h 15h (AL =
  Rückgabewert) und springt danach an den Anfang (`next`, Stack neu).
  Kernel `BOX_PARK`: hat die Box einen Aufrufer in derselben Sitzung,
  `v86_park` (Text sichern, Vollbild weg, Text ausgeben, `box_ses = -1`
  -> keine Tasten/Strg+C/Bildschirmabfrage mehr), child_rc und Aufrufer
  wecken, `park_owner[t] = Aufrufer + 1`, T_WAIT; sonst wie BOX_EXIT.
  `box_reuse` in EXECPGM (nur EXEC_SYNC): geparkte Box des Aufrufers
  bekommt Befehlszeile (`dos_line`), Name, Laufwerk/Verzeichnis/dcwd,
  `v86_start`, T_READY; `FREEDOS.IMG` = interaktiv (COMMAND).
  `task_end` des Besitzers beendet seine geparkte Box. Erstes Code-
  segment jetzt 63,2 KB.
  Kleinere Punkte erledigt (in QEMU geprüft): COMMAND.COM auch in
  `X:\DOS\MDOS` (BOXFILES), BOXSHELL nimmt es von dort (COMSPEC) und
  wechselt beim Start aufs Startlaufwerk – danach braucht die Box das
  Abbild nicht mehr, und `BOX_DRIVES` meldet A:/B: mit (nur „Laufwerk da“
  über vol[].used/present/floppy_lazy, kein Medienzugriff): die Disketten
  von AT-DOS sind in der Box A:/B: (`a:prog` aus CMD geht). PATH der Box
  `X:\DOS\MDOS;X:\DOS\COMMAND` (bis 6.9 `X:\DOS`; build_env ersetzt PATH=, Laufwerksbuchstaben über
  die Tabelle `drvpos`), interaktiv `/K X:\AUTOEXEC.BAT` nur, wenn es sie
  gibt (4300h), Meldung von BOXSHELL; freedos/AUTOEXEC.BAT entfällt. MEM:
  `v86_pg[]` je Box, seit 6.9 (vp_alloc/vp_free in v86.c), `fapi_meminfo.box_kb` ab CX ≥
  22 (`MEMINFO_V60` = 18 für total/free_kb32), Zeile „DOS-Boxen“.
  Strg+Alt+Ende (auch grau, E0-Zweig in kbd.c) bei einer Box im Vorder-
  grund -> kbd_break_req -> do_break beendet sie (in QEMU mit `jmp $`
  geprüft; 22.12.2026 mit neun Hängern: CLI + `jmp $`, CLI + HLT, Mode 13h,
  eigener INT 8/9 mit schnellem Zeitgeber, zerstörte Vektoren, Stapel-
  überlauf, DPMI, Endlosausgabe, Öffnen/Schließen in Schleife – im
  Vollbild, dazu Stichproben mit START und im GUI-Fenster; Speicher danach
  zurück; 86Box 386DX/40: Mode 13h, INT 8/9, DPMI). BOXSHELL nennt die
  Taste in der Begrüßung. Erstes Codesegment 63,3 KB.
  Phase 4, erster Schritt erledigt: XMS/HMA/UMB (in QEMU mit einem
  Testprogramm geprüft: Erkennung, Version 3.00, Anlegen/Kopieren hin und
  zurück/Sperren -> 110000h/Freigeben, DOS in der HMA (3306h DH Bit 4),
  48 KB mehr konventionell, UMB-Block bei CF01h, Speicher kommt beim Ende
  der Box ganz zurück). v86.c: INT 2Fh 4300h/4310h fängt `do_int` ab
  (FreeDOS reicht 43h nicht an den alten Vektor weiter!), Einsprung
  F000:0500 „ARPL E1h; RETF“ -> `xms()` ohne FLAGS-Schreiben (Fernaufruf,
  kein INT-Rahmen). A20 je Box = PTE 100h–10Fh: eigene Seiten (`hma_pg`,
  bei Bedarf) oder Spiegel von 0–FFFF, danach `tlb()` (CR3 neu). EMBs im
  Adressraum der Box ab Seite 110h (eine Seitentabelle, `XMS_KB` 2048 je
  Box, Lücken über `emb_gap`, 16 Handles), Seiten mit `PTE_OWN` (Bit 9)
  -> v86_destroy gibt sie frei; Move über VWIN + RWIN(t) mit linearer
  Basis (`lwin`). UMB: `umb_scan` einmal (55AA-ROMs ab C0000 in 2-KB-
  Schritten, sonst Seite einheitlich 00/FF), 10h vergibt eigene Seiten,
  11h stellt den ROM-Eintrag 1:1 wieder her. CONFIG.SYS: `DOS=` setzt
  `dos_high`/`dos_umb` (ohne = LOW,NOUMB wie MS-DOS; ausgeliefert mit
  HIGH,UMB), `RMSIZE=` -> `box_kb`. Box-CONFIG.SYS hat fest
  `DOS=HIGH,UMB` und `DEVICE=A:\ATBOX.SYS` (apps/atbox.asm, tut nichts –
  FreeDOS ruft umb_init nur nach einer DEVICE=-Zeile!). Offen: XMS-Grenze
  einstellbar erledigt: `\DOS\MDOS\DOSBOX.INI` (Entscheidung des
  Nutzers: keine Oberfläche -> Datei; beides: CONFIG.SYS für den Start
  der Box, INI je Programm). BOXSHELL liest sie vor jedem Programm
  (`get_pname` = Name aus der Befehlszeile, `ini_apply`/`ini_pass`: erst
  `[*]`, dann `[NAME.EXT]`, Schlüssel ohne Groß/klein, 4 KB per 48h),
  `XMS_MEMORY_LIMIT` -> INT E0h 16h (`xms_lim[t]` = Seiten + 1, 0 =
  Vorgabe 2048, bis 63.424 – seit Phase 4 Rest), `DOS_VERSION` -> INT 2Fh 122Fh (FreeDOS gibt
  os_setver jedem neuen PSP mit, SETVER-Tabelle geht vor), nach dem
  Programm zurück (DX = 0). In QEMU geprüft ([*] 1024, [XT.COM] 512,
  [DOSVER.COM] 6.22, anderes Programm wieder 7.10). Pro Programm nicht
  möglich, weil die Box offen bleibt: DOS=, RMSIZE (beim Start der Box).
  EMS 4.0 erledigt (in QEMU geprüft: Erkennung am Vektor F060:000A und
  über das Gerät EMMXXXX0 = ATBOX.SYS, Rahmen D000h, 128 Seiten, Version
  4.0, zwei logische Seiten im Wechsel behalten ihren Inhalt, Freigabe;
  Speicher nach dem Ende der Box zurück): INT 67h -> F060:0020 „ARPL 67h;
  IRET“, `vec_def(67h)` kennt das, also ein Trap je Aufruf. Rahmen:
  nach umb_scan (bis 6.9 `ems_pick_frame`, erste 16 freie Seiten ab C8, auf 4
  Seiten ausgerichtet), `umb_run` lässt ihn aus. Logische Seite = 4
  zusammenhängende Seiten (`mem_alloc(4)`, in `v86_pg[]` gezählt),
  Einblenden über die PTEs (`ems_show`, leer = Ersatzseite A0), Verwaltung
  je Box in einer Seite (`ems_tab`: Erstseiten, Besitzer, Namen,
  gesicherte Zuordnung), Handles/Zählung/Zuordnung in DGROUP. Funktionen
  40–51h, 53h, 54h (nur 02), 58h, 59h (01), 5Ah. INI `EMS_MEMORY_LIMIT`
  -> INT E0h 17h (`ems_lim`). 57h (kopieren/tauschen, AL 0/1) über
  `x57_win`: konventionell -> VWIN/RWIN mit linearer Basis, EMS -> SCRATCH/
  SCRATCH2 auf die physischen Seiten (Ziel zuerst holen – die Tabellen-
  suche benutzt SCRATCH), Stücke bis zur 16-KB-Grenze, Tauschen über
  512 Byte in KDATA; geprüft mit 20.000 Byte über die Seitengrenze, EMS
  -> EMS und zurück. 55h/56h (Phase 4, Rest; in QEMU mit E56.COM
  geprüft, direkt und über einen eigenen INT-67h-Haken): `ems_maplist`
  (aus 50h herausgelöst), `ems_jmpcall` – INT 67h kommt auf zwei Wegen:
  aus do_int (Vektor unverändert: kein Rahmen, CS:IP = Rücksprung) oder
  über den Stummel F060:0020 (IRET-Rahmen bei SP, FLAGS schreibt der
  Aufrufer danach bei SP+4 – deshalb für 56h den Rahmen nach unten
  umbauen: Ziel, FLAGS, EMS_RET, Aufrufer). 56h merkt die alte Liste
  (`ems_cs`, 3 tief), das RETF des Ziels landet bei F000:0560 „ARPL
  E6h; RETF“ -> `ems_ret` blendet sie ein. 5602h: BX = 8.
  EMS-Rahmen ohne freie Lücke (6.10, 01.01.2027, gemeldet aus VMware Fusion:
  ROMs bis CCFF und ab DC00, frei nur 48 KB, „EMS nicht vorhanden“):
  `umb_scan` und die Wahl des Rahmens stehen jetzt in `kernel/boxumb.c`
  (KTEXT6; KTEXT3 war voll). Was die Box ab C8000 sieht, bestimmt allein
  ihre Seitentabelle, Karten-ROMs (Startcode für SCSI oder Netzstart) ruft
  dort niemand, die Treiber des Kernels sehen sie weiter. Jede Seite bekommt
  eine Art: frei, Karten-ROM (55AA) samt leerer Seite dahinter, unbekannt
  (unter E0000, nicht leer), nur von Hand (BIOS ab E0000), nie (Video-BIOS:
  ROM unter C8000, PCI-Klasse 03 oder Ziel von INT 10h/1Fh/42h/43h/6Dh;
  E-Segment des SeaBIOS). Eine freie Lücke geht vor wie bisher, sonst gewinnt
  die Lage mit den wenigsten unbekannten Seiten und darunter die, die am
  meisten Karten-ROM überdeckt (so bleibt am meisten UMB). Von Hand:
  `EMS_FRAME_LOCATION=C800` bis `E000` in 400h-Schritten, auch über dem
  BIOS ab E0000; geht das nicht, Meldung in DMESG und Suche wie ohne
  Angabe. Die Lage gilt für alle Boxen, in der DOSBOX.INI weiter nur NONE.
  Geprüft mit `tests/durchsicht/box/emsrom.sh` (QEMU, VMware-Aufteilung
  nachgebaut: vorher kein Rahmen, jetzt CC00h) und in 86Box
  (386DX/40 mit 4 MB und P3B-F, Rahmen von Hand über dem BIOS des AHA-154xC,
  von dessen Platte das System läuft); in VMware selbst noch nicht.
  `EMS_FRAME_LOCATION=NONE` (CONFIG.SYS, `ems_none` in kernel.c):
  der Kernel wählt keinen Rahmen, INT 67h meldet 80h, die 64 KB
  bleiben UMB (in QEMU: größter freier UMB 68 statt 4 KB). Behoben
  (vom Nutzer gemeldet, 22.11.2026: nach DOOM fehlte in MSD/MEM der
  Seitenrahmen, erst ein Neustart half): die DPMI-Ausnahme-Stummel
  (`DP_EXC`) lagen bei F000:0600–067F und überschrieben beim ersten
  DPMI-Programm „EMMXXXX0“ bei F060:000A und den INT-67h-Stummel
  F060:0020 – INT 67h ging weiter (Abkürzung im Monitor), die Kennung
  nicht. Jetzt DP_EXC 0580h (frei bis 05FFh). Dazu: eine geparkte Box
  wird nur wiederverwendet, wenn der Rahmenwunsch (ini_noframe) gleich
  ist (`box_same`), ems_nf vor v86_create; DMESG „EMS-Rahmen D000h“
  bzw. die freien Bereiche. DPMI 0600h–
  0603h/0702h/0703h (Sperren, Auslagern) gab es schon ohne Wirkung.
  DPMI Stufe 1 erledigt (in QEMU mit eigenem Testprogramm DP/DP32
  geprüft: Moduswechsel 16/32 Bit, INT 10h an den Real Mode, 0300h mit
  INT 21h, 0400h, 0501h + Deskriptor schreiben/lesen, 0205h + INT 60h im
  PM nachgebildet, Ende mit 4Ch aus dem PM, ERRORLEVEL; Speicher nach drei
  Läufen gleich). Aufbau (v86.c, Abschnitt DPMI): 1687h in `do_int`,
  Einsprung F000:0510 „ARPL E2h; RETF“ -> `dp_switch` (LDT-Seite, GDT-
  Eintrag LDT_IDX(t) umgebogen – Basis KALIAS + physisch – und `lldt`,
  Selektoren CS/DS/SS/PSP/Umgebung/Stummel, Standard-PM-Vektoren =
  Stummel „HLT; n; IRET(D)“ bei F000:0C00+4n). start.asm: V86-Weg Rück-
  gabe 2 = Segmente aus den V86-Feldern laden, IRETD mit 5 Doppelworten;
  `.pm` mit CS-RPL 3 -> `dpmi_trap` (FS/GS gesichert, unter dem Rahmen),
  Rückgabe 2 = nach V86 (die vier Segmentfelder liegen über SS – dafür
  `esp0` der Boxen 16 Byte tiefer, load_img). INT n aus Ring 3 = #GP mit
  Fehlercode n*8+2 (IDT-Tore DPL 0, über 48 jenseits der Grenze). Real
  Mode: `ctx_push` (Zustandsseite, bis 6 Ebenen) + `rm_go` (Stapel im
  Host-Bereich des Programms, 1 KB, Rücksprung F000:0520 „ARPL E3h“) ->
  `dp_back`. Speicher 0501h ab Seite 400h (4 MB) bis 1 GB, eigene
  Seitentabellen mit PTE_OWN im Seitenverzeichnis, v86_destroy gibt sie
  frei. Stufe 2 teilweise (Test mit DOOM 1.2 Shareware, DOS/4G
  eingebunden, aus archive.org „Doom_Knee_Deep_in_the_Dead_Shareware“ –
  nur zum Testen, nicht im Repository; DOOM läuft bis „ST_Init“, also
  durch die ganze Initialisierung mit 8 MB DPMI-Speicher): 0306h Raw
  Switch (PM -> RM: HLT bei Stummel:0530, RM -> PM: F000:0534 „ARPL
  E4h“, Register wie in der Spezifikation), 0202h/0203h Ausnahmen
  (Tabelle in der Zustandsseite bei 1536, Standard = HLT bei Stummel:
  0600+4n -> Box beenden, `dp_exc` legt den DPMI-0.9-Rahmen auf den
  Host-Stapel – eine Seite DPMI-Speicher, `dp_exstack` –, Rücksprung per
  RETF nach Stummel:0540 -> `dp_exret`), 0303h/0304h Callbacks (16, bei
  1728, Einsprung F000:0700+4k „ARPL E5h“ -> `dp_cbcall`: Register in die
  Struktur, DS:(E)SI = RM-Stapel über `dp_cbss`, IRET-Rahmen nach
  Stummel:0548 -> `dp_cbret` lädt den Real Mode aus ES:(E)DI; verschachtelt
  unter dem Stapel des wartenden), 0300h–0302h mit CX Worten vom PM-Stapel, 0702h/
  0703h ohne Wirkung, Präfixe (66h …) vor IN/OUT/CLI/STI im PM.
  Sicherheit: das Seitenverzeichnis der Box bekommt die Einträge ab 512
  (Kernel-Alias) ohne U-Bit – DOS/4G legt flache 4-GB-Selektoren an,
  Ring 3 käme sonst an den Kernel. Lehre: DOS/4G ruft 0202h in einer
  Schleife über alle 32 Ausnahmen und lädt AX nicht neu – ein fehlender
  Dienst (AX = 8001h) brachte die ganze Kette durcheinander. Fehlersuche:
  Meldungen in einem Puffer sammeln und in `v86_replay` ausgeben (im
  Vollbild geht vio_kputs verloren). Nächste Schritte: virtuelle VGA
  (Vordergrund direkt auf der Hardware: Ports 3C0h–3DFh über die
  I/O-Bitmap, A0000–BFFFF physisch, Moduswechsel über das echte
  Video-BIOS, Hintergrund einfrieren + sichern), virtueller PIT (DOOM
  stellt 140 Hz ein), IRQ 0/1 an PM-Handler (auch während Real Mode),
  Takt im PM weiterzählen (46Ch steht im PM),
  mehr als 2,9 MB XMS (erledigt, s. u.),
  Lock für DPMI, EMS, DPMI. Weitere Hebel: Kosten je
  Trap senken (`kf_box_ctl(BOX_TASK)` je Trap, `vwin` vor jedem Byte,
  Präfix-Schleife). QEMU mit `-icount` bildet die teuren 386-Ausnahmen
  nicht nach – Zählen ist der bessere Maßstab. Offen: Programme auf A:/B:.
  Virtuelle VGA, Stufe 1 erledigt (in QEMU geprüft: Modus 13h mit Bild,
  CGA-Modus 4, `start g` in eigener Sitzung, Alt+Esc hin und zurück –
  Bild, Palette und Tasten kommen wieder, Textsitzung mit Zeichensatz
  heil): v86.c `vga_want` vor dem Dienst INT 10h (auch über einen
  umgebogenen Vektor, ARPL-Weg): Grafikmodus (00h nicht 0–3/7, 4F02h) ->
  `vga_enter`: `vio_setgfx(s, t, RAWGFX)` (vgagfx.c, 0x80; Puffer 4×64 KB
  + Register), PTE A0–BF physisch (Ersatzseite in `vga_spare`), IVT 1Fh/
  43h/6Dh aus der echten IVT, Ports 3B0h–3DFh frei (`tss[t].iob`, jedes
  TSS hat jetzt eine I/O-Bitmap für 0–3DFh, Vorgabe alles gesperrt; `tss`
  nicht mehr static), dann ins echte INT 10h (Vektor aus physisch 40h).
  Solange roh, geht jedes INT 10h ans BIOS, ein Textmodus -> `vga_leave`
  und Nachbildung. Rohmodus in vgagfx.c: `raw_out` (Register wie die
  61-Byte-Tabellen, DAC, Ebenen über `raw_flat`), `raw_in`, gfx_plane = 1
  heißt frisch (nichts zurückladen). `vga_freeze` in inject, v86_tick
  (irq0 ruft es jetzt auch für DPMI-Ring-3) und dpmi_trap: im Hintergrund
  schlafen, bis die Sitzung vorn ist und hw_gfx == RAWGFX. v86_poll
  übergeht rohe Boxen, park/destroy rufen vga_leave (vor dem Freigeben –
  A0 würde sonst als Box-Seite freigegeben). Lehre: das SeaVGABIOS von
  QEMU schreibt nach E856Ch (SeaBIOS-Daten im Schattenbereich) -> #PF;
  `rom_cow` gibt jeder Box beim Schreiben auf eine ROM-Seite (C0–FF außer
  F0) eine eigene Kopie (PTE_OWN). Erstes Codesegment 65.202 Byte – voll!
  Virtueller PIT erledigt (Anlass: Digger lief „suboptimal“; in QEMU
  geprüft: 1000 Hz eingestellt, 3000 eigene INT 8 in ~3 s; Lautsprecher
  440 Hz im WAV-Mitschnitt mit `-machine pcspk-audiodev=`): v86.c
  `pit_elapsed` misst echte Zeit (Kerneltakt + gelatchter echter Zähler
  von Kanal 0, Teiler 11932), `pit_run` zählt `pit_acc` gegen den Teiler
  des Programms (`pit_rl`, 0 = 65536) -> `vt_pend` (bis 32) und setzt den
  Zähler `pit_cnt`; Lesen 40h mit Latch und lo/hi-Folge, Schreiben 43h/
  40h stellt den Teiler. `account`: mit eigenem INT 8 oder Teiler die
  Rate des Programms, sonst wie bisher 18,2 Hz für 46Ch. Kanal 2 (43h mit
  Kanal 2, 42h) und 61h Bits 0–1 (`spk`) nur im Vordergrund an die
  Hardware (`box_fg`), hinten/eingefroren/Ende/Parken stumm. Park setzt
  den Teiler zurück.
  IRQ 0/1 an PM-Handler erledigt – DOOM 1.2 (DOS/4GW) läuft in QEMU
  (Demo, Menü, Spiel; hing vorher in DMX_Init): `dp_hwint` aus v86_tick
  (irq0, Ring-3-PM-Rahmen) und nach jedem PM-Trap, `pm_hooked(t, n)`
  (0205h-Vektor nicht der Stummel) -> `dp_push` legt den IRET-Rahmen auf
  den Stapel des Programms. Lehren: (1) nachgeholte Takte direkt
  hintereinander -> DOS/4GW „transfer stack overflow on interrupt 08h“
  -> Takt höchstens einmal je irq0 (`from_tick`), vt_pend bis 2 (über
  100 Hz also gedeckelt – DOOM will 140); (2) das IRET des Handlers
  trappt im PM nicht – ein beim Zustellen gelöschtes virtuelles IF blieb
  bis zum nächsten STI aus (Tasten kamen Sekunden zu spät); jetzt bleibt
  IF an, Schachteln verhindert visr bis zum EOI; (3) Port 60h liefert bei
  PM-Handler für 9 nur vcur (nicht aus dem Ring nehmen). „Y“ in der Beenden-Abfrage wirkte doch (danach
  der Neustart, s. u.); echter Takt über 100 Hz (PIT des Kernels hochstellen).
  Schneller echter Takt (Anlass: Digger fror beim Highscore ein, wartet
  dort auf viele schnelle Takte; DOOM will 140 Hz): `kpit_set` stellt
  den echten PIT-Kanal 0 auf den Teiler der Box im Vordergrund (höchstens
  1 kHz, `KPIT_MIN`), irq0 (start.asm) zählt den Kerneltakt dann nur je
  11932 Schritte (`kpit_div`/`kpit_acc`), preempt/v86_tick laufen bei
  jedem Interrupt; `pit_elapsed` rechnet mit Takt + kpit_acc + (Teiler -
  Zähler). Zurück auf 100 Hz: Box hinten (inject, v86_poll prüft je
  Durchlauf), eingefroren, Ende, Parken. In QEMU geprüft: 1000 Hz -> 3000
  Takte in ~3 s (vorher gedeckelt 30 s), Uhr läuft richtig, DOOM läuft.
  Tasten in Spielen (vom Nutzer: Leertaste/Strg in DOOM wirkungslos):
  Protokoll zeigte Drücken und Loslassen innerhalb eines Spieltakts ->
  DOOM sieht die Taste nie. `key_ready`: Loslassen-Code frühestens 3
  Takte nach dem vorigen Code, IRQ 1 nicht, solange IRQ 0 bedient wird
  (wie der PIC; sonst löschte das EOI des Tastatur-Handlers das Takt-Bit).
  DOOM startete nach dem Beenden endlos neu (vom Nutzer gemeldet; Beenden
  auf deutscher Tastatur mit Z, DOOM liest die Tastenposition): die im
  Spiel gedrückten Tasten landen auch im Tastaturpuffer des Kernels, CMD
  las danach Pfeil hoch (letzter Befehl) + Enter. `v86_park`/`v86_destroy`
  leeren den Puffer (`kf_kbd_flush`), wenn die Box vorn war.
  Dasselbe in einer Box mit FreeCOM (vom Nutzer gemeldet: `COMMAND`,
  dann DOOM -> nach dem Beenden endlos neu; nach START COMMAND + DOOM
  stand ein `z` vor dem nächsten Befehl): die Box parkt dort nicht.
  inject merkt in `k9_def` Bit 1, dass ein Programm INT 9 hatte (Real
  Mode oder DPMI); gibt es ihn zurück, leert es im Vordergrund den
  Puffer. In QEMU geprüft (START COMMAND, DOOM 1.9 mit Pfeil hoch/Enter
  im Spiel, Beenden, `ver` kommt sauber an).
  Gebundenes EDIT in derselben Box zeigte danach nur `_` (vom Nutzer
  gemeldet, nachgestellt): DOOM schaltet über das echte Video-BIOS auf
  13h, das 44Ah = 40 Spalten schreibt; die Nachbildung von INT 10h 00h
  (Textmodus) setzte nur 449h – der Stub (VioShowBuf nur bei 80 Spalten)
  zeigte nichts. Jetzt setzt sie auch 44Ah/44Ch/484h.
  Textmodi mit 40 Spalten (00h/01h, 15.12.2026): die Nachbildung kennt
  nur 80×25 (Sitzungspuffer); DISPTEST aus dem DDK zeigte die Modi mit
  80 Spalten Zeilenlänge, zwei Zeilen in einer. Jetzt gehen 00h/01h wie
  Grafik roh an die Karte (`vga_want`), hinten läuft die Box auf dem
  Schatten wie CGA 4–6 (`RAW_ALLOW` 3, B8000 32 KB, Zeichensatz in Ebene
  2 kommt mit den Ebenen zurück); 02h/03h/07h bleiben nachgebildet.
  Geprüft in QEMU (DISPTEST Modus 0/1 bildgleich mit MS-DOS bis auf den
  Cursor, Prüfprogramm mit 40 Spalten zählt hinten weiter, Alt+Esc hin
  und zurück, danach wieder 80 Spalten) und 86Box `asus386` (386DX/40,
  4 MB, GD5434: dasselbe; das Cirrus-BIOS stellt 40 Spalten mit 200
  Zeilen ein, QEMU mit 400).
  Digger (Remastered, DOS, von digger.org – in QEMU nachgestellt) fror am
  Highscore ein: es wartet in einer Schleife, die den PIT latcht/liest und
  INT 16h 11h/INT 21h 0Bh ruft; dabei trappt die Box so oft, dass irq0
  fast immer im Kernel landet – und der Takt kam nur aus irq0 heraus.
  Jetzt `t8_ok`: aus irq0 immer, sonst höchstens ein INT 8 je Kerneltakt
  (`t8_last`). HLT (`hlt_wait`): schläft nur, wenn kein Interrupt ansteht,
  und erlaubt danach den Takt. Spezifisches EOI (60h+n) am virtuellen PIC.
  Danach läuft Digger bis ins Spiel, DOOM weiter. Offen: PC-Lautsprecher
  bei Digger im QEMU-Mitschnitt stumm (Nutzer hört Knacksen).
  Verwaiste Haken (Nutzer: Digger endet unter MS-DOS mit Strg+C unsauber,
  Ton läuft weiter): die Box bleibt offen, ein abgebrochenes Spiel ließe
  INT 8/9 in freigegebenen Speicher zeigen. INT E0h 00h (Programmstart)
  merkt die Vektoren 08/09/0B–0F/1C/70–77 (`hwvec`, `ivt_save`), INT E0h
  15h stellt sie vor dem Parken zurück und setzt den virtuellen PIC/Takt/
  Tastenring zurück. In QEMU geprüft: Digger mit F10 (Titel, dann Ende)
  beendet, danach PT (eigener INT 8, 1000 Hz) in derselben Box richtig.
  Digger lief auf dem P3B-F zu langsam (Nutzer): die Leerlauf-Erkennung
  (16 leere INT-16h-Abfragen -> 1 Takt schlafen) traf Diggers Warte-
  schleife; sie gilt nicht mehr, sobald das Programm den PIT selbst
  umstellt (`pit_rl`), wie IDLE_SENSITIVITY 100 bei OS/2.
  Digger-Ton/-Spiel etwas zu schnell gegenüber MS-DOS (Nutzer, P3B-F):
  der Kernel-PIT lief in Modus 3 (36h, Rechteck – der Zähler läuft je
  halber Periode durch, in Zweierschritten), `pit_elapsed` nimmt einen
  linearen Zähler an -> Zeit innerhalb eines Takts doppelt geschätzt.
  Jetzt Modus 2 (34h) in pic_pit_init und kpit_set. Geprüft: PT 1000 Hz
  ~3 s, Digger und DOOM laufen.
  Digger bei viel Action langsamer (Nutzer, P3B-F): jeder Ton-Befehl an
  42h/61h war ein Trap. `spk_ports`: nach dem ersten Zugriff im Vorder-
  grund gibt die I/O-Bitmap 42h und 61h direkt frei (43h bleibt gefangen,
  Kanal 0 gehört dem Kernel); hinten (inject, v86_poll, vga_freeze),
  Parken, Ende: wieder gesperrt und Lautsprecher aus.
  Digger-Knacksen untersucht (Phase 4, Rest; QEMUs PC-Lautsprecher gibt
  Diggers Technik nicht wieder – stumm, nur in 86Box hörbar): Digger
  stellt Kanal 2 per B6h auf Modus 3 und schreibt ständig Teiler 0028h
  (29,8 kHz Träger) nach 42h, misst Zeit über Latch (43h = 04h) + zwei
  Lesezugriffe auf 40h und stellt den Teiler von Kanal 0 laufend um –
  direkt über 40h, ohne Befehl an 43h. Versuch „40h/43h frei“ wie OS/2
  HW_TIMER: Uhr des Kernels lief 40 % vor (Hardware schneller, der Kernel
  sah die Teiler nicht) -> verworfen. Jetzt DOSBOX.INI `HW_TIMER=ON`
  (BOXSHELL hk Bit 5, `HK_HWT`, Vorgabe aus): Ports bleiben gefangen,
  aber `kpit_check` setzt `kpit_slow` – der echte Kanal 0 läuft vorn mit
  dem Teiler der Box auch unter 100 Hz, jeder INT 8 kommt von einem
  echten irq0 statt aus dem 100-Hz-Raster. start.asm irq0 zählt dafür je
  Interrupt so viele Kerneltakte, wie 11932er-Schritte voll sind
  (`kpend`, Überlauf über 65536 = 5 × 11932 + 5876). In QEMU geprüft:
  Uhr richtig mit Digger (50 s Uptime in 50 s), SLOW.COM (4000h), DOOM
  (140 Hz) läuft mit Ton. Ob es das Knacksen behebt, nur in 86Box
  prüfbar. Vermutung zum Haken am Anfang bei DOOM + PLAY: DOOM lädt beim
  Start die WAD über den Redirector mit Kernelsperre – PLAY wartet dann
  bei FAPI-Aufrufen mit Sperre (Phase 6: Sperren je Gerät).
  Absturz einer Box sichtbar machen (Anlass: Digger stürzt beim Nutzer
  in 86Box ohne Meldung ab, in QEMU und Bochs nicht nachstellbar): die
  Meldung von `fault()` ging mit dem Vollbild der Box verloren. Jetzt
  merkt fault() sie in `box_fmsg` (kernel.c, `scat`), `v86_replay` gibt
  sie nach dem Text der Box in der Sitzung des Aufrufers aus („DOS-Box
  abgebrochen: #GP … bei CS:IP (Fehlercode …)“). Nur beim Start aus CMD
  (mit START hat die Box keinen Aufrufer in derselben Sitzung).
  Dazu eine Spur (v86.c `trace`/`trace_out`): die letzten 8 Fallen der
  Box (Ausnahme bzw. 80h + zugestellter Interrupt, CS:IP/AX) und die
  Vektoren 08h/09h/1Ch im Moment des Abbruchs, unter der Meldung.
  Anlass: COMMAND und DIGGER brechen beim Nutzer auf dem P2 mit #UD bei
  0000:000B bzw. 0000:0024 ab (HALLO und DOOM laufen) – in QEMU (bis
  1 GB, Pentium II, D: mit 1,8 GB FAT16) und Bochs nicht nachstellbar.
  Ursache (mit der Spur gefunden, danach in QEMU mit `sendkey ret 100`
  nachgestellt): Digger biegt INT 9 um und speichert den alten Vektor
  erst nach `STI; POP DS`. Der Monitor stellte beim emulierten STI eine
  wartende Taste (Loslassen von Enter, `key_ready` verzögert es 3 Takte)
  sofort zu -> Diggers Handler sprang über den leeren Zeiger nach
  0000:0000. Jetzt STI-Schatten wie die CPU (`sti_sh`): schaltet STI IF
  ein und wartet ein Interrupt, läuft der nächste Befehl im Einzelschritt
  (TF, `sti_step`), dessen #DB stellt ihn zu (jede andere Falle löscht TF
  vorher, damit PUSHF es nicht sieht). Erster Versuch „bis zur nächsten
  Falle“ verzerrte Diggers Ton: in seiner Schleife „CLI; Zähler lesen;
  STI“ ist die nächste Falle wieder ein CLI. Das allein reicht für Digger
  nicht (die Taste käme nach `POP DS`, wie auf echter Hardware zu früh):
  der eigentliche Fehler war, dass Tastencodes im Ring liegen blieben,
  solange INT 9 auf dem Stummel stand (dort hätte sie das BIOS längst
  verarbeitet; INT 16h holt seine Tasten aus dem Kernel). Jetzt verwirft
  inject den Ring, sobald INT 9 umgebogen wird (`k9_def`, nicht bei
  PM-Handler). Geprüft: Digger mit gehaltenem Enter (100/300/600 ms),
  BOXTEST (INT 9 + Port 60h), DOOM 1.2 Timedemo, COMMAND /C VER.
  Digger-Ton „unter DOS klarer“ (Nutzer, P2; mit und ohne HW_TIMER
  gleich): Digger schaltet den Lautsprecher in seinem INT 8 um (61h Bit 1,
  Ton = halbe Taktrate; Musik mit Teilern 0D59h–1FBFh = 150–350 Hz). Die
  Takte kamen aus der gemessenen Zeit (`pit_elapsed`) – ein gerade
  fälliger Takt oft erst mit der nächsten Falle, also mit Zittern. Jetzt
  `pit_run`: läuft der echte Kanal 0 mit dem Teiler der Box (kpit_div ==
  Teiler, Box vorn), ist jeder echte irq0 genau ein INT 8 (`pit_n0`
  gegen `irq0_n`), und 40h liefert den echten Zähler (`pit_lastc`). Test
  JT.COM (Zähler im eigenen INT 8 bei 349 Hz): vorher über alle Phasen
  verteilt, jetzt fast immer kurz nach dem Nachladen. Digger, Uhr (Uptime
  gleich), DOOM 1.2 Timedemo geprüft; hörbar nur in 86Box.
  Danach (Build 355) „immer noch leicht verzerrt“: Digger misst die Zeit
  in einer Schleife „CLI; Latch; IN 40h; IN 40h; STI“ – vier Fallen mit
  virtuellem IF aus, ein Takt in diesem Fenster kam erst nach dem STI.
  Jetzt VME (CR4 Bit 0, Pentium+, CPUID 1 EDX Bit 1 wie PVI) für Boxen
  ohne DPMI: CLI/STI/PUSHF/POPF/IRET (16 Bit) laufen ohne Falle auf
  EFLAGS.VIF, INT n fängt weiter der Monitor (Umleitungs-Bitmap `irb[32]`
  im TSS vor der I/O-Bitmap, ganz 1). `vme_in` (Eintritt v86_exc/
  v86_tick, nur wenn `vme_on[t]`) holt VIF nach vfl, `vme_out` (Ausgang
  rc 0 und v86_tick) legt vfl nach VIF, VIP bei wartendem Interrupt
  (dann trappt das STI/POPF/IRET, das IF einschaltet). Andere Ausgänge
  (PM, DPMI) lassen VME aus (vme_in löscht das Bit in `pvi_t`, der
  nächste pvi_cr4 stellt CR4). `pvi_t`/`pvi_cur` sind jetzt Bitmasken
  (1 VME, 2 PVI), pvi_sw `and cl,0FCh`. Mit TF (STI-Einzelschritt) kein
  VME. INI `PVI=OFF` schaltet beides ab. QEMU-TCG kennt VME nicht (dort
  unverändert, Digger/BOXTEST/COMMAND geprüft); in Bochs (p2_klamath)
  geprüft: VME aktiv (Zähler über Port E9h), Digger-Titel läuft, DOOM 1.9
  Timedemo durch.
  Phase 5, Schritt 1 erledigt – Speicher bis knapp 4 GB über Fenster
  (in QEMU geprüft: 3 GB erkannt, DOOM 1.2 Timedemo mit Box-/DPMI-
  Speicher über 2 GB, XCOPY über den Cache über 2 GB + CHKDSK +
  SHUTDOWN, fsck sauber, Inhalte gleich; isapc 4 MB, 512 MB; -m 3584
  liefert unter i440fx 3 GB, der Rest liegt über 4 GB = ohne PAE nicht
  erreichbar): mem.h `MEM_MAX_PG` 0xFFFFF, `MEM_LOW_PG` 0x7FC00 (2 GB -
  4 MB). Der Alias spiegelt nur noch darunter (paging.c: höchstens 511
  Seitentabellen); PDE 1023 (linear FFC00000h, kopieren die Boxen mit)
  zeigt auf `win_pt` mit vier Plätzen zu 32 Seiten: SCRATCH, SCRATCH2,
  Cache-Fenster (`win_csel` = bc_wsel), Rest. `pg_win(sel, base,
  limit)` legt den Platz auf die 64-KB-Gegend um (nur wenn sie sich
  ändert, dann CR3 neu laden – kein INVLPG, 386) und liefert die Basis
  für set_desc; kernel.c `swin` nimmt es für scratch_map/scratch2_map/
  bc_win, sobald base + limit über MEM_LOW_PG liegt. mem.c: `mem_alloc`
  nur unter MEM_LOW_PG (Segmente/Deskriptoren über den Alias),
  `mem_alloc_hi` zuerst darüber (`hint_hi`, erst nach paging_init:
  `mem_hi_ok`) – nur für Speicher, den der Kernel ausschließlich über
  diese Fenster oder Seitentabellen einer Box anfasst: Box-Seiten
  (`vp_alloc_hi`/`own_page_hi`: konventionell, HMA, UMB, EMB, DPMI,
  ROM-Kopien), EMS-Seiten, Platten-Cache. Seitentabellen, Verzeichnisse,
  DPMI-LDT/Zustandsseiten, OPL-Kopie bleiben unten. Bitmap bis 128 KB
  über zwei Selektoren (KSEG_IDX(0)/(1), kseg_alloc überspringt belegte).
  Regel: was ohne Kernelsperre über SCRATCH geht (vio, v86_poll), bildet
  nur Speicher unter MEM_LOW_PG ab – win_restore stellt nur Deskriptoren
  zurück, nicht die Seiten eines Platzes. Dabei gefunden: DPMI 0500h
  meldete 3 GB frei, in Byte über 2^31 – DOS/4GW las das als negativ
  („DOS/16M error [6] not enough memory“); jetzt gekappt auf den DPMI-
  Bereich der Box (64 MB–1 GB). Erstes Codesegment 65.421 Byte.
  Phase 5, Schritt 2 begonnen – VESA mit linearem Bildspeicher, zuerst
  in den Boxen (in QEMU geprüft: `\DEMO\VBETEST.COM` (apps/vbetest.asm), DPMI-Programm, 4F02h 4101h
  im Real Mode, 0800h auf PhysBasePtr FD000000h, Deskriptor 0000h/0007h/
  0008h, 640×480×256 Streifen, zurück auf 03h; dazu START VBETEST, Alt+
  Esc zu CMD + VER, zurück -> Bild wieder da): v86.c DPMI 0800h/0801h,
  `dp_phys[NTASK][NDPP=4]` (lpg/npg/ppg), Lücke über `dmem_gap` (beachtet
  jetzt auch dp_phys), PTEs ohne PTE_OWN (v86_destroy gibt nichts frei),
  gleiche Anfrage -> gleiche Adresse; nur Seiten ab `mem_top_pg()` (nie
  RAM), `dphys_unmap` in 0801h und dpmi_end. `vga_ports` gibt im
  Rohbetrieb zusätzlich 1CEh/1CFh frei (VBE-Register der Bochs-/QEMU-/
  Proxmox-Standard-VGA). Offen: SVGA-Zustand beim Sitzungswechsel auf
  echten Karten (raw_out sichert nur die Standardregister; S3 hat eigene
  CRTC-Register) – nur in 86Box prüfbar; VESA für FAPI-Programme (Moduswechsel
  braucht das Video-BIOS, also einen V86-Aufruf aus dem Kernel). DGROUP
  jetzt 65.002 Byte – fast voll.
  VESA für FAPI-Programme erledigt (Wunsch des Nutzers, auch als Grund-
  lage für eine spätere GUI; in QEMU geprüft: VESA listet die Modi bis
  3840×2160, VDEMO 640×400×8 mit Regenbogenpalette, START VDEMO + Alt+Esc
  weg/zurück -> Bild wieder da, Esc -> Text; danach GRAFIK 13h und
  VBETEST in der Box unverändert). Vom Nutzer in Proxmox (4-GB-VM)
  bestätigt: MEM 3.145.204 KB. Aufbau: start.asm `rm_int10` (KTEXT2,
  fern): Video-BIOS wie OS/2 1.x per Real Mode – PIC ganz maskiert, CR3
  des Kernels (`rm_kcr3`, 1:1 im ersten MB), VWIN und KCODE2 kurz mit
  roher Basis (ohne KALIAS), Paging+PE aus, Real Mode bei `rm_cs16`
  (= KCODE2_LIN >> 4), IVT-IDTR, Register aus physisch 6F00h, Stapel
  darunter, Puffer ab 7000h (VbeInfoBlock, ModeInfo bei 7200h), INT 10h;
  zurück über rohe GDTR (bei 6FD0h abgelegt), PE, Paging, Alias-GDTR,
  Deskriptoren zurück, IDTR, CR3, PIC. `kernel/vesa.c` (KTEXT2):
  `rm_call`, `vbe_info` („VBE2“), `vbe_mode` (Attribute 99h: da, Farbe,
  Grafik, LFB; Modell 4/6; 8/15/16/24/32 Bit; Pitch aus LinBytesPerScan-
  Line), `vesa_bios(mode)` (3 = Text), FAPI 53h `vesa_fapi` (VESA_MODE,
  VESA_SET, Bild höchstens 880 Seiten = 3,4 MB; seit AHCI 16 Seiten weniger; seit 11.12.2026 bis 16 MB, `docs/TREIBER.md` „Großes Bild“). paging.c `pg_lfb`:
  Bildspeicher in die Fenster-Seitentabelle ab Platz 128 (PTE mit U, PDE
  1023 jetzt mit U – die Fensterplätze haben kein U, die Boxen kopieren
  die PDE ohne U). vgagfx.c: Sitzungsart `VESAGFX` (0x81), `ses[].vmode/
  vpg`, Puffer vpg Seiten + Palette (`GFX_UNITS_S`), `vesa_copy` Bank
  für Bank über SCRATCH/SCRATCH2 (Bildspeicher über vesa_lin), gfx_in
  stellt per BIOS ein, `vesa_hw`: vor jedem anderen Modus erst BIOS 03h
  (SVGA-Register kennt der Kernel nicht), `vio_setvesa`, VioSetPlane =
  Bank (`vesa_limit` für den letzten Abschnitt). Grund für das Bank-Fenster: die LDT hat nur 16 Einträge je Task,
  eine Selektorkette über 1–3 MB passte nicht. Vom Nutzer in 86Box
  bestätigt: S3 (P3B-F) – VESA listet viele Modi, VDEMO zeigt den
  Farbverlauf sauber; ET4000 (486) meldet wie erwartet „keine VESA-Karte
  mit linearem Bildspeicher“ (VBE ohne LFB). Sitzungswechsel auf der
  S3 ebenfalls bestätigt (START VDEMO, Wechsel zu DOOM in einer Box und
  zurück). ET4000 und Cirrus CL-GD5434 (Nutzer) haben im BIOS nur VBE
  1.2 ohne linearen Bildspeicher (TLVBE/UniVBE/Treiber-TSRs hat der
  Kernel nicht, zählt nur das BIOS) -> Fenster-Karten erledigt (in QEMU
  geprüft, indem vesa.c testweise LFB übergeht: VDEMO 8 und 32 Bit, Maus,
  Malen über Abschnittsgrenzen, Alt+Esc, Neuzeichnen; LFB danach
  unverändert): vbe_mode nimmt ohne LFB (oder VBE < 2.0) Modi mit
  Fenster A lesbar+beschreibbar, 64 KB, A000h, Granularität teilt 64,
  nicht Attribut Bit 6, ohne 24 Bit (Punkte über der Fenstergrenze);
  `vb_gmul` = 64/Granularität, `model | VESA_BANKED`. Pitch aus +50 nur
  bei VBE 3.0 mit LFB, PhysBasePtr nur ab 2.0. vio_setvesa bekommt
  `gmul` (VP_INFO + 8), gfx_in stellt ohne 4000h ein, `vesa_lin` =
  A0000h. vgagfx.c `vesa_at(b)`: linear Basis + b·64 KB, sonst
  `hwbank(b)` (4F05h über `vesa_bank` in vesa.c, Real Mode, mit
  win_save – rm_call benutzt SCRATCH; `vesa_cb` merkt die Stellung,
  BIOS-Moduswechsel = 0) und A0000h. Benutzt von vesa_copy, gfx_alias,
  vio_gfx_base, VioSetPlane vorn; gcomb_vesa wählt je Punkt den
  Abschnitt und stellt danach das Fenster des Programms zurück. Jede
  Umschaltung ist ein Ausflug in den Real Mode – auf dem 386 spürbar,
  aber nur bei VioSetPlane und Zeigerbewegung über Abschnittsgrenzen.
  VESA.EXE zeigt „linear“/„Fenster“ und die VBE-Version richtig (1.2).
  Vom Nutzer in 86Box bestätigt: Cirrus CL-GD5434 (386), `VDEMO 640 16`
  über das Fenster mit Mauszeiger, ebenso `VDEMO 640 8` (Regenbogen,
  Zeiger, gemalter Punkt); Mauszeiger fühlt sich auf dem 386 flüssig
  an (trotz Fensterumschaltung über das BIOS). Der senkrechte Strich in der Bild-
  mitte ist VDEMO selbst (zeichnet Byte für Byte, Rand bei Byte 639 =
  Punkt 319 in 16 Bit), auch in QEMU zu sehen.
  Fensterwechsel direkt in der Karte (Wunsch des Nutzers, seine Karten:
  ET4000/W32, Cirrus GD5434, S3 Trio3D/2X mit LFB): vgagfx.c `hwbank`
  fragt beim ersten Wechsel `chip_probe` (erst „Tseng“/„Cirrus“ im
  Video-BIOS C000:0000–7FFF, dann Schlüssel und ein Register, das einen
  geschriebenen Wert behalten muss, alter Wert zurück): ET4000 3CDh
  (Bits 0–3 Schreiben, 4–7 Lesen, 64 KB, nur Granularität 64 KB), W32
  („W32“ im BIOS, 3CBh behält 11h) dazu 3CBh Bit 0/4 = Bankbit 4 bis
  2 MB (so in 86Box vid_et4000w32.c, nur gelesen; der X11-Tseng-Treiber
  nutzt den linearen Speicher und sagt dazu nichts); Cirrus GR9 = Stelle
  in Granularitätsschritten wie 4F05h (Index von 3CEh/3C4h bleibt). Alles
  andere weiter über das BIOS. In QEMU mit `-vga cirrus` geprüft (Test-
  weise LFB übergangen und „cirrus“ klein gesucht – SeaVGABIOS nennt
  sich so nur in Debug-Texten): VDEMO 640×480×8, jeder Wechsel direkt,
  Bild richtig; QEMU-Standard-VGA bleibt beim BIOS. ET4000 nur in 86Box
  prüfbar.
  ET4000/W32 meldete beim Nutzer „keine VESA-Karte“: alle Tseng-BIOS
  aus 86Box (roms/video/et4000w32, VBE 1.2, nur gelesen) beschreiben
  ihre Modi mit Fenster A nur schreibbar (Attribut 05h) und Fenster B
  nur lesbar (03h), beide A000h, 64 KB – vbe_mode verlangte A lesbar
  und beschreibbar. Jetzt nimmt es auch diese Teilung (`VB_SPLIT` =
  100h in gmul, vgagfx `vp_split`): BIOS-Weg stellt mit 4F05h beide
  Fenster gleich, der ET4000-Weg setzt ohnehin beide Hälften von 3CDh,
  Cirrus-Direktweg nur ohne Teilung. In QEMU geprüft, indem vesa.c
  testweise LFB übergeht und Fenster A als geteilt behandelt: VESA
  listet die Modi, VDEMO 640 8 über vier Fenster richtig.
  Vom Nutzer in 86Box bestätigt: VESA läuft auf der ET4000/W32.
  Mauszeiger in VESA (in QEMU mit `-serial msmouse` geprüft – die PS/2-
  Maus bekommt mit `-display none` keine Bewegungen –, 8/16/24/32 Bit,
  Rand unten rechts, Alt+Esc hin und zurück, Neuzeichnen unter dem
  Zeiger): `gcomb_vesa` (vgagfx.c) wie gcomb_px, je Zeile ein
  SCRATCH2-Fenster in den Bildspeicher (vesa_lin + y·pitch über mul16),
  Hintergrund nicht in DGROUP (voll), sondern im Palettenblatt des
  Puffers (`VP_SAVE` 784, 2 × 16 × 10 Langworte über SCRATCH); dort bei
  `VP_INFO` 768 auch Breite/Höhe/Pitch/Bit, die gfx_in nach `vp_*`
  holt. Weiß/schwarz: 8 Bit Farben 15/0, sonst direkte Farbe.
  vio.c begrenzt die Maus mit `vp_xm`/`vp_ym` (Mickey = Bildpunkt).
  vio_setvesa nimmt jetzt `struct fapi_vesamode`. Erstes Codesegment
  65.477 Byte, DGROUP 65.062.
  Nutzer danach (P2): Verzerrung unverändert – zurückgestellt („löst sich
  evtl. in einem anderen Fall“). VME bleibt (weniger Fallen für alle
  Boxen). Weitere Verdächtige: die Fallen auf 43h/40h im Messfenster und
  86Boxs Nachbildung des PC-Lautsprechers (Vergleich unter MS-DOS auf
  derselben Maschine wäre der nächste Anhaltspunkt).
  Farbiger Text nach dem Ende (Nutzer: DOOMs ENDOOM unter MS-DOS rot
  hinterlegt, bei uns grau): `capture` merkt Zeichen + Attribut (cap[]
  25×80 Worte, Zeilen bis zum letzten Zeichen oder farbigen Hintergrund),
  `v86_replay` gibt sie als ANSI-Farbfolgen (`ansi_seq`, VGA-BGR ->
  ANSI-RGB, 1 = hell, 5 = Blinken) über vio_tty aus, Zeilenende mit
  ESC[0m, volle 80er-Zeilen ohne \n; bei ANSI OFF (kf_vio_ansi) nur Text.
  In QEMU geprüft (ENDOOM rot/gelb/cyan). DGROUP jetzt 61 KB.
  Musik (AdLib/OPL, Wunsch des Nutzers, Schritt 1 zum Ton für DOOM):
  `opl_ports` gibt 388h–38Bh nach dem ersten Zugriff im Vordergrund
  direkt frei (wie spk_ports), hinten/Parken/Ende gesperrt, alle Stimmen
  aus (`opl_wr` B0h–B8h beider Bänke, BDh). In QEMU (`-device adlib,
  iobase=0x380` + DEFAULT.CFG mit snd_musicdevice 2) startet DOOMs Musik
  hörbar, verstummt aber nach ~3 s – vermutlich QEMUs AdLib (meldet OPL3,
  hat 38Ah nicht); in 86Box prüfen. Konflikt mit FAPI-FM-Programmen
  (SB16.SYS/fm_load) noch nicht geregelt: die Box im Vordergrund schreibt
  direkt. Nächster Schritt: virtuelle Sound Blaster (DSP 220h, DMA 1,
  IRQ 5/7) über SB16.SYS.
  Virtuelle Sound Blaster, Stufe 1 (in QEMU mit `-device sb16` für
  SB16.SYS + DOOM-Konfiguration SB 220h/IRQ 5/DMA 1 geprüft: DOOM läuft,
  Effekte im Mitschnitt): v86.c `struct vsb sb[]` – DSP 2.01 an 226h/22Ah/
  22Ch/22Eh (Reset AAh, E1h Version, 40h Zeitkonstante -> Rate über
  `div3216`, 48h Blocklänge, 14h/91h einmal, 1Ch/90h Auto-Init, D0/D4/DA,
  D1/D3/D8 Lautsprecher, E0/E4/E8, F2 IRQ), 8237-Kanal 1 virtuell (02h/
  03h/0Ah/0Bh/0Ch/83h, andere DMA-Ports verpuffen – nie an die Hardware).
  `sb_pump` (aus inject und dp_hwint): fällige Bytes je 10 ms aus dem
  Box-Speicher (VWIN über `lwin`, 512-Byte-Stücke in `sb_buf`) über
  `kf_box_aud` -> `box_aud` (kernel.c, aud_fapi mit KDATA, ohne Sperre)
  an SB16.SYS, nur vorn und mit Lautsprecher an; Blockende -> `irqp`,
  Leitung = zuletzt per DPMI 0205h eingehängter Vektor 0Dh/0Fh (`irql`;
  DOS/4GW hängt alle PM-Vektoren ein, „0Fh eingehängt“ taugt nicht; ohne
  0205h: 7, wenn 0Fh in der IVT umgebogen ist, sonst 5), `irqp` als
  Bitmaske, RM-Handler über die IVT, PM-Handler über dp_push; Standard-
  Stummel 0Dh/0Fh löschen ihr visr-Bit. DOOM fror beim Levelstart ein:
  DMX macht im PM PUSHF/CLI/POPF – POPF trappt bei IOPL 0 nicht, das
  virtuelle IF blieb aus. Wachhund `dp_cli_t` (PM-CLI merkt die Zeit):
  nach 3 Takten mit IF aus setzt dp_hwint es wieder. Lehren: Leitung über
  die Maske an 21h erkennen geht nicht (DOS/4GW setzt sie nicht);
  Zustellung auf beiden Leitungen ließ DOOM im Demo still beenden. In
  QEMU mit IRQ 5 und 7 geprüft (Spiel läuft, Ton im Mitschnitt).
  Waffe ~2 s verzögert (Nutzer, P3B-F; PC-Lautsprecher ohne): SB16.SYS
  spielte erst los, wenn 8 KB im Puffer lagen, und hielt zwei Hälften zu
  8 KB. Neu `AUD_SMALL` (Bit 7 von `fapi_audfmt.bits`): Hälfte etwa
  1/16 s (rate/16 × Kanäle × Bytes, 512–8192, `half` im Treiber, 8237-
  Zähler und DSP-Blocklänge danach); die Box öffnet damit. Geprüft mit
  `LAT.COM` (Piepser, dann 8.000 Byte per DSP 14h, WAV mit pcspk und
  sb16 auf einem audiodev): neu folgt der SB-Ton direkt, alt kam er gar
  nicht (unter 8 KB, nie gestartet).
  Vom Nutzer auf dem ASUS P3B-F in 86Box bestätigt: DOOM funktioniert
  (Spiel, Tasten, Ton der Waffe ohne Verzögerung).
  DOOM-Ton auf dem DX4-100 langsamer als unter MS-DOS (Nutzer; P2 rund):
  in 86Box nachgemessen (PVI-486SP3C, Am486DX4-100, SB16, IDE-Platte
  mit DOOM 1.9, `doom -timedemo demo1`): FreeDOS direkt 4686 Takte,
  AT-DOS-Box 7123, mit `-nosound` 4765. Gefunden mit einem Stichproben-
  Profil (86Box lokal ergänzt: alle 100 µs CS:EIP/VM/CPL in eine Datei,
  Funktionen über `wdis build/v86.o`; die Stichprobe aus irq0 im Gast
  sieht die Fallen nicht – sie laufen mit IF = 0). (1) 15 % Leerlauf:
  SB16.SYS hatte zwei Hälften, die virtuelle SB liefert im Takt der
  Karte genau eine Hälfte voraus – jeder kleine Vorsprung ließ die Box
  in aud_write bis zum Karten-IRQ schlafen. Jetzt vier Abschnitte
  (`NSEG`, IRQ je Abschnitt, Start bei zwei vollen, `play`/`fill`),
  AUD_SMALL = 1/32 s je Abschnitt (gleiche Latenz), neu `AUD_NOWAIT`
  (40h): voll -> Rest verwerfen, kein Echtzeit-Schlaf im Kernel; die
  Box öffnet damit -> 6395. (2) Jedes CLI im PM (ohne PVI eine Falle,
  ~800/s) kopierte für den POPF-Patch 1 KB und suchte – `cli_done` merkt
  die letzten 16 untersuchten Stellen -> 5794. (3) Je Falle billiger:
  PM-Vektoren 0–15 als Bitmaske `pm_hk` (ändern sich nur über 0205h),
  pit_run liest den echten PIT im Gleichlauf nicht mehr (nur pit_now bei
  Lesen/Latch von 40h), Prüfungen billig zuerst, Basis des letzten
  Selektors gemerkt (`sbc_*`, LDT-Änderungen verwerfen), get_ticks/
  vio_fg/box_ctl(BOX_TASK) direkt (`ticks`, `fg`, `current` – `current`
  in kernel.c dafür nicht mehr static) -> 5091. Rest: ~3000 Fallen/s
  (CLI 800, STI 420, Ports 1320 – PIC 700, SB 366, DMA 258 –, gepatchte
  POPF 380), Kernelanteil 10 %. PLAY (SOUND.WAV) und S16.COM in der Box
  in QEMU mitgeschnitten: richtig, ohne Lücken.
  Zweite Runde (Profil im Interpreter-Modus von 86Box – Sampler auch in
  exec386_common, genau je Befehl; Dynarec- und Interpreter-Modus
  rechnen Takte verschieden, nur gleiche Modi vergleichen): FreeDOS
  4182, Box vorher 4504, jetzt 4452 (+6,5 %). Geändert: `dp_more` –
  nach einer Falle im PM die nächsten Befehle ansehen (MOV EDX,imm32,
  XOR/SUB EAX/EDX mit sich selbst ausführen; folgt CLI/STI, HLT oder
  IN/OUT auf einen gefangenen Port – `io_trap` –, gleich mit erledigen;
  nur 32-Bit-Code – D-Bit des Segments, `cs_big`, nicht `dp_32` –, nicht
  über das Seitenende lesen); lrd/lwr ein Zugriff
  passender Breite (vorher je Byte mit 32-Bit-Schiebeschleife und ES
  neu); `sbc_*` vier Einträge (CS und SS verdrängten sich). Der Rest ist
  der Weg der Falle selbst (CPU, exc_common, Fensterumlegen) – weiter
  nur mit weniger Fallen.
  BLASTER und Länderdaten (Wunsch des Nutzers; in QEMU geprüft):
  BOXSHELL hängt `BLASTER=A220 I5 D1 T3` an die Umgebung der Box, wenn
  sie keins hat (IRQ 5 oder 7 geht beides, siehe `irql`). COMMAND.COM
  zeigte Datum/Zeit im US-Format: `freedos/COUNTRY.SYS` (FreeDOS-
  Submodul country 7f83e04, GPL, mit nasm gebaut) im Startabbild, Box-
  CONFIG.SYS `COUNTRY=049,437,A:\COUNTRY.SYS` -> DATE 03.11.2026, TIME
  17:36:39,83. Fest Deutschland – AT-DOS wertet COUNTRY= selbst noch
  nicht aus.
  Virtuelle SB16 (Wunsch des Nutzers; in QEMU geprüft): DSP 4.05 (E1h),
  41h/42h Rate, Bxh/Cxh (Modus: 20h stereo, 10h mit Vorzeichen; Länge
  in Werten, Stereo zählt beide Kanäle, 16 Bit = Worte), D5/D6/D9, F3,
  Quittung 22Eh (8 Bit) / 22Fh (16 Bit), Mixer 224h/225h (80h IRQ – ein
  geschriebenes 2/4 setzt `irql` 5/7 –, 81h = 22h für DMA 1+5, 82h
  anstehende IRQ, 30h–47h gespeichert, Lautstärken ohne Wirkung).
  16 Bit über DMA 5 (C4h/C6h/D8h/8Bh, Adresse/Zähler in Worten, Seite &
  FEh); die übrigen DMA-Ports verpuffen. Format je Block: Box öffnet
  Rate/Kanäle/Bits passend (`orate/och/obits`); kann die Karte es nicht
  (SB 2.0), `conv`: 8 Bit mono aus dem linken Kanal. Vorzeichen in
  `sb_conv` an die Karte angepasst. DSP 4: Lautsprecher-Befehle wirken
  nicht (`dsp4`). BLASTER jetzt `A220 I5 D1 H5 T6`. Geprüft: eigenes
  Testprogramm 44,1 kHz 16 Bit stereo Auto-Init mit IRQ 5 (78 IRQs in 2 s
  bei 25-ms-Blöcken, 1 kHz auf beiden Kanälen im Mitschnitt), DOOM 1.2
  mit Ton. Ein DOOM-Nachbau hängt bei I_Init (siehe ganz am Ende).
  DOTT ohne Sprache (Nutzer; mit der Demo von archive.org in QEMU
  nachgestellt – nur zum Testen, nicht im Repository – mit `-device
  sb16` plus `-device adlib,iobase=0x380`, je ein `-audiodev wav`, Spur
  über Port E9h mit CS:IP je Portzugriff): DOTTs CT-VOICE-Erkennung
  scheiterte an drei Stellen. (1) OPL bei Basis+8 (228h/229h) – v86.c
  `sb_opl` spiegelt 220h–223h und 228h/229h auf 388h–38Bh (dieselbe
  Behandlung, auch die Registerkopie). (2) DSP E2h (DMA-Erkennung: Byte
  aus Argument und Zähler per DMA in den Speicher, `sb_e2`, Tabelle wie
  in DOSBox; Reset setzt Wert AAh/Zähler 0). (3) Entscheidend: nach 14h
  mit 1 Byte wartet DOTT in einer Zählschleife auf den IRQ, die SB
  meldete den Block erst beim nächsten 10-ms-Takt – Schleife abgelaufen,
  Karte verworfen. Jetzt `quick`: Einzelblock unter einem Takt ist beim
  Rücksprung aus der Falle fertig. Geprüft: Demo mit Sprache im SB-
  Mitschnitt, Musik läuft durch (vorher nach 12 s still); DOOM 1.2 mit
  Effekten und Musik.
  Vom Nutzer in 86Box bestätigt: DOTT (CD-Fassung) spricht.
  AWE32/64-Wavetable in der Box, Schritt 1 (abgestimmt: Ports durch-
  reichen -> virtueller MPU-401 -> EMU8000-Synthesizer in SB16.SYS; in
  86Box auf dem PCI/I-486SP3 mit AWE32 PnP geprüft): v86.c `emu_port`
  (620h/640h/660h/680h + 400h/800h, je 4 Ports), Box vorn -> `emu_take`
  und Zugriff direkt durch den Monitor – als Wort (`k3_inw`/`k3_outw`,
  der EMU8000 verträgt keine Bytezerlegung), 32 Bit (PM, 66h) als zwei
  Wortzugriffe; hinten FFFFh/verworfen. Die I/O-Bitmap reicht nur bis
  3DFh, also bleibt jeder Zugriff eine Falle (spürbar erst bei Spielen
  mit viel AWE-Musik). `emu_off` (bei allen Stellen von opl_ports(t, 0):
  hinten, Parken, Ende) setzt DCYSUSV aller 32 Stimmen auf 807Fh
  (Ausklingen). Test EMUT.COM (PTRX schreiben/lesen): 86Box-Protokoll
  (`-DENABLE_EMU8K_LOG=1 -DEMU8K_DEBUG_REGISTERS=1`) zeigt WRITE/READ
  1234/5678 und beim Parken 32 × DCYSUSV. Lehre: beim Test in 86Box
  darauf achten, wovon gestartet wird – eine SCSI-Platte mit altem
  Kernel ging vor der Diskette.
  OPL3-Erkennung (in 86Box AWE32 jetzt „OPL3“, QEMU-AdLib weiter „OPL2“):
  der Spiegeltest über 102h/104h braucht vorher NEW (105h = 1) – ein
  echter OPL3 leitet die zweite Bank sonst ebenfalls auf die erste (ymfm
  in 86Box tut das wie die Hardware), beim OPL2 trifft es Register 05h.
  Schritt 2, virtueller MPU-401 (in 86Box mit AWE32 PnP geprüft, MPU-
  Protokoll von 86Box um die UART-Daten ergänzt): v86.c `mpu_in`/
  `mpu_out` an 330h/331h – Status Bit 7 = 0 nur bei wartender
  Bestätigung, Bit 6 immer 0 (bereit); Befehl FFh Reset (FEh außer im
  UART-Betrieb, schließt einen offenen MIDI-Platz), 3Fh UART + FEh, alles
  andere nur FEh (intelligenter Betrieb nicht nachgebildet). Datenbytes
  gehen einzeln per `kf_box_aud(AUD_MIDIWRITE)` (Byte `mpu_b` in KDATA)
  an die Audio-FAPI – Vorrang Vordergrund, md_track/md_load beim Wechsel
  wie für FAPI-Programme. Erstes Byte öffnet (AUD_MIDIOPEN; ohne MPU-401
  der Karte verpufft es), `mpu_off` beim Parken und Ende (neben
  sb_stop). `mpu_st[t]` (UART/offen/FEh wartet). BLASTER jetzt mit P330.
  Test MPT.COM (Reset, 3Fh, Note 90 3C 7F): Box sieht „AA“, am echten
  MPU kommen Kanal-Reset/Programme, die Note und beim Parken die
  Kanal-Resets an. Hörbar nur mit MIDI-Ausgang in 86Box.
  Schritt 3 (Wunsch des Nutzers: GM-Synthesizer auf dem EMU8000 mit
  SYNTHGM.SBK von den Creative-Disketten; die SBK kommt nicht ins
  Repository – der Nutzer kopiert sie; MIDI geht dann an den AWE, `/MPU`
  für externe Synthesizer – Entscheidung des Nutzers, er hat keinen;
  ohne SBK bleibt es bei FM). Aufbau wie sfxload: `AWELOAD.EXE` rechnet
  die SoundFont-Parameter in EMU8000-Werte um (Tabellen statt Gleit-
  komma), der Treiber spielt. Stufe 3a erledigt (in 86Box mit AWE32 PnP
  geprüft): `drivers/awe.h` (von sb16.c eingebunden; Synthesizer und Bank seit 6.9 in `awesyn.h`, auch für `AWE64D.SYS`) – Erkennung an
  620h/640h/660h/680h nur bei DSP 4.xx (erst lesen: PTR und DATA1 FFFFh
  = nichts; dann HWCF1/2 schreiben und zurücklesen wie Linux), Init wie
  Linux emu8000.c (Tabellen init1–4 aus dem ADIP, Herkunft im Kopf von
  awe.h, GPL-2.0-or-later), Stimmen 30/31 DRAM-Refresh, RAM-Größe in
  512-KB-Schritten über Stimme 0/1 im DMA-Betrieb; `AUDCAP_AWE` (10h),
  `/NOAWE`, Testton `/AWETEST` (Klavier aus der GM-ROM, Wortadresse
  1EEh, Schleife 2B8Ch–4537h, 1 s). Startmeldung „Wavetable EMU8000
  (AWE) an 620h, 512 KB RAM“. Dabei behoben: `arg()` in sb16.c nahm
  `/AWETEST` als `/A` (Port „WETEST“ = 0) – Treffer nur noch mit `:`,
  `=` oder Ziffer dahinter. Lehre: 86Box mischt die AWE über den
  Wavetable-Puffer (44,1 kHz, givealbuffer_wt), nicht über den
  Hauptpuffer – Mitschnitt dort (lokal: WAVF_WT). Testbänke (nur zum
  Testen, nicht im Repository): Dell-Paket „dell-r18514“ auf archive.org,
  SFBANK.LIB (InstallShield 3, PKWARE-DCL) mit SYNTHGS/SYNTHMT/SAMPLE.SBK.
  Stufe 3b–3d erledigt (in 86Box mit AWE32 PnP, 512 KB, SYNTHGS.SBK
  geprüft: `PLAY \DEMO\ODE.MID` – Melodie (Klavier) und Bass im WT-
  Mitschnitt mit richtigen Tönen; aus der Box über den virtuellen MPU-401
  Klavier-C4 262 Hz mit Abklingen): FAPI `AUD_AWE` (13, `struct
  fapi_awecmd`: INFO, RESET, ZONES, PRESETS, SAMPLE, DONE; Zonen als
  `struct fapi_awezone` 58 Byte schon in EMU8000-Werten) -> `AR_AWE` ->
  `awe_cmd` (awe.h): Zonen in einem DH_DMABUF-Segment (61.440 Byte),
  ein zweites erst, wenn die Bank es braucht (SYNTHGS hat 1.238 Zonen),
  Samples per DMA über Stimme 0 ins Karten-RAM. Synth in awe.h: 30
  Stimmen (älteste/leiseste wird abgelöst), Kanal 10 = Bank 128,
  Rückfall auf Bank 0/Programm 0; CC 0/6/7/10/11/64/100/101/120/121/123,
  Pitch Bend (RPN 0), Lautstärke/Pan/Tonhöhe nach den Tabellen von Linux
  emux (voltab1/2, exprtab, pan_volumes). MIDI geht zum AWE, wenn er da
  ist und eine Bank geladen ist, `SB16.SYS /MPU` schickt es an den
  MPU-401 (externer Synthesizer); AR_CAPS meldet dann MPU-401, damit
  PLAY den MIDI-Weg nimmt. `AWELOAD [Datei.SBK] [/U]` (apps/
  task_aweload.c, Vorgabe X:\DOS\SYSTEM\SFBANK\SYNTHGM.SBK – eigenes
  Verzeichnis, Wunsch des Nutzers, build.sh legt es an; Rückfall auf den
  alten Ort \DOS\SYSTEM\SYNTHGM.SBK, ein Name ohne Pfad wird erst im
  aktuellen Verzeichnis, dann in SFBANK gesucht): RIFF lesen,
  pdta in DosAllocSeg-Segmente, je Preset-Zone × Instrument-Zone eine
  EMU-Zone (Preset-Werte gelten nur, wo das Instrument nichts setzt,
  Bereiche werden geschnitten), SBK -> SF2 (`sbk2sf2`, nur gesetzte
  Werte) und SF2 -> EMU8000 nach den Ganzzahl-Formeln aus awesfx
  (parsesf.c/sbkconv.c/awe_parm.c, GPLv2+, nur nachgerechnet), log2 über
  eine Tabelle (`ilg`, 1200·log2); Samples ohne Schleife bekommen eine
  stille Schleife hinter dem Ende. Lehre: Anschlagstärke-Dämpfung in cB
  ist -2000·log10(v/127) – mit -200 (Faktor 10 daneben) war die Melodie
  fast stumm (IFATN-Dämpfung BAh im Register-Protokoll von 86Box).
  Effekte und Vibrato (in 86Box geprüft): `aw_fx` nach dem Einrichten
  wie die Vorgabe von Linux emu8000.c (Equalizer Bass 0/Höhen +8 dB,
  Chorus 3, Hall 2 – 28 Worte an INIT1–4), Hall-/Chorus-Anteil = Zone +
  CC 91/93 · 9/10 (Vorgabe 40/0 wie GS, gilt ab der nächsten Note);
  Modulationsrad (CC 1) + Kanaldruck (Dx) -> Vibrato bis ~50 Cent
  (`v_lfo`, 5 Schritte im Tonhöhen-Byte – Linux emux nimmt 18/1200 je
  Schritt, kaum hörbar), auf LFO2 nur, wenn die Zone dort eine Frequenz
  hat – SBK-Bänke lassen den Vibrato-LFO auf 0 Hz (Vorgabe −15600,
  FM2FRQ2 = 0500h im Protokoll: Tiefe da, LFO stand) –, sonst auf LFO1
  (FMMOD). Messung: A4 mit Rad 28 Cent Spanne im 93-ms-Fenster, ohne 0.
  86Box rechnet Hall/Chorus nur, solange eine Stimme aktiv ist – ein
  Nachklang ist dort nicht messbar, geprüft sind die Register (PTRX
  72h bei CC 91 = 127). SF2 geprüft mit einer erzeugten Bank (Sinus mit
  Schleife, Grundton 69): A4/A5 mit 441/882 Hz. Echte SF2-Bänke (vom
  Nutzer genannt: ftp.lysator.liu.se/pub/awe32/soundfonts, nur zum
  Testen, nicht im Repository) in 86Box geprüft: `512gm-b.sf2` (153
  ROM- + 53 RAM-Samples, 511 KB; 129 Presets, 573 Zonen) und
  `2MBGMGS.SF2` (AWE32 mit 2 MB in 86Box: `[Sound Blaster AWE32 PnP #1]
  onboard_ram = 2048`; 327 Presets, 3.098 Zonen, 1.801 KB) – Klavier,
  Gitarre, Trompete, Flöte, Bass und Schlagzeug mit richtigen Tönen.
  Dafür: AWELOAD lädt Abschnitte mit 4-Byte-Sätzen bis 256 KB in bis zu
  vier Segmente (`cseg`, `CPTR`; igen dort 191 KB), meldet „keine Klänge
  geladen“ (ERRORLEVEL 1), wenn nichts passt (2-MB-Bank auf 512 KB);
  Treiber: bis 512 Presets, Zonen in bis zu vier Segmenten (`awz`, 4.172
  Zonen) über den neuen DevHlp `DH_KSEG` (19, gewöhnliches Kernel-
  segment – DH_DMABUF belegte doppelt unter 16 MB). Die GDT-Plätze für
  Kernelsegmente reichten dafür nicht mehr (Bitmap, EA-Cache, Disketten-
  puffer, Cache-Fenster + -Tabellen, Pfade, Umgebung, Dateien, Pipes,
  SB-DMA, AWE, bei Bedarf FM-Kopien, Zwischenablage): `NKSEG` 12 -> 16,
  KCODE2/VWIN/KCODE3 rücken nach (kern.h, start.asm, build.sh; kernel.c
  prüft beim Übersetzen, dass die festen Werte zur GDT passen). In QEMU
  danach XCOPY, Box (`command /c ver`), CHKDSK, MEM, fsck sauber.
  Auch 16 reichten nicht (vom Nutzer gemeldet: nach AWELOAD spielte
  `PLAY ODE.MID`, `PLAY ODE.IMF` meldete „keine FM-Synthese“): SYNTHGS
  braucht zwei Zonen-Segmente, dazu Tastatur (KEYB) und Codepages –
  danach war kein Platz für das FM-Segment `fm_sel`, das erst beim
  ersten FmOpen angelegt wird. `NKSEG` 20 (seit 6.2: 28, s. NLOOP 8; KCODE2 208h, VWIN 210h,
  KCODE3 258h); FmOpen meldet dann FAPI_ERR_FULL („kein Platz im Kernel
  für die FM-Register“), AWELOAD „zu viele Zonen oder kein Kernel-
  segment frei“. In 86Box (486, AWE32 ohne PnP) geprüft: AWELOAD, dann
  IMF und MID. (Seit 6.8 steht der Kern von AWELOAD in `apps/awebank.c`,
  gemeinsam mit `CTLAWE.EXE`, `docs/MULTIMEDIA.md` „Stufe 8“.)
  Virtuelle SB, Rest (in QEMU mit SBT.COM geprüft: Mixer 22h zurück-
  lesbar, 24h füllt 1.000 Byte mit 80h und meldet IRQ 5, Mixer 0Eh = 2
  + 14h mit IRQ, 38h/35h + Reset liefert wieder AAh): `vsb` hat `rec`
  (Block ist Aufnahme: sb_pump schreibt Stille – 80h bzw. 0 – in den
  Puffer der Box, nichts zur Karte; 24h, 2Ch/98h Auto-Init, 99h, Bx/Cx
  mit Bit 3), `m0e` (SB-Pro-Mixer 0Eh; Bit 1 macht 8-Bit-Ausgabe über
  die alten Befehle stereo, `prate` = Rate je Kanal = halbe Zeitkonstan-
  tenrate, sb_pump/sb_start rechnen mit prate), `muart` (34h–37h: jedes
  Byte an 22Ch ist MIDI bis zum DSP-Reset). MIDI der DSP geht wie der
  MPU-401 über `midi_send` (aus mpu_out herausgelöst). SB-Pro-
  Lautstärken (`sbp_reg`) auf die SB16-Register 30h–39h abgebildet
  (4 Bit oben/unten). Echte Aufnahme über die Karte bräuchte einen
  Eingabeweg in SB16.SYS (FAPI AudRead) – noch nicht. DGROUP 65.360.
  AdLib teilen (Wunsch des Nutzers; in QEMU geprüft): greift eine Box im
  Vordergrund auf 388h–38Bh zu, meldet `opl_ports` das dem Kernel
  (`kf_box_aud(BOX_AUD_FM, 1)` -> `fm_box`): FAPI-FM-Programme werden
  angehalten (AR_FMRESET, `fm_cur = -1`) und schreiben, solange
  `fm_boxed`, nur in ihre Registerkopie; gibt die Box den Chip ab
  (hinten, Parken, Ende), lädt der nächste FMWRITE den Stand neu
  (fm_load) – PLAY spielt an der Stelle weiter. Erst melden, dann den
  ersten Wert der Box schreiben (sonst löscht AR_FMRESET ihn). Grenze:
  die Box schreibt direkt (Fallen auf 388h kosteten zu viel, Musik-
  treiber lesen den Status Dutzende Male je Register) – Registerkopie
  nur bei Bedarf, siehe unten. Dabei gefunden: QEMUs AdLib (OPL2) galt als OPL3 –
  ein OPL2 dekodiert nur A0, 38Ah/38Bh spiegeln 388h/389h, fm_load
  überschrieb mit Bank 1 (Nullen) die Instrumente. `opl_detect` startet
  jetzt bei Status „OPL3“ noch Zeitgeber 1 über die zweite Bank (102h/
  104h): läuft er, ist es ein Spiegel -> OPL2. Vermutlich auch der
  Grund, warum DOOMs Musik in QEMU nach 3 s verstummte. Test: `PLAY
  ODE.IMF` in einer DETACH-Schleife, vorn eine Box mit 440 Hz für 3 s
  -> Mitschnitt: ODE, 440 (PLAY still), ODE ab der laufenden Stelle.
  Registerkopie der Box (Phase 4, Rest; in QEMU geprüft): v86.c
  `opl_pg[t]` (eigene Seite, je Bank 256 Byte), `opl_trk[t]` (Bit 0
  mitschreiben, 1 Kopie gilt, 2 Bank 1 benutzt), `opl_idx`. Mitschreiben
  heißt: Ports 388h–38Bh bleiben gesperrt, port_out merkt Index/Wert und
  reicht durch, port_in liest den Chip – nur wenn beim Nehmen des Chips
  (`opl_ports(t, 1)`) ein FAPI-Programm FM offen hat (`BOX_AUD_FMQ` ->
  `fm_count`), die Kopie schon gilt oder DOSBOX.INI `ADLIB_COPY=ON`
  (BOXSHELL hk Bit 4, Vorgabe aus -> `HK_ADLIB`, als einziges Bit „an“).
  Nimmt die Box den Chip wieder und die Kopie gilt: `opl_restore`
  (08h, WSE kurz an, 20h–F5h nur gültige Register `OPL_REG`, Tasten/
  Rhythmus los, 01h zuletzt; Bank 1 und 104h/105h nur, wenn benutzt –
  sonst überschreibt beim OPL2 der Spiegel Bank 0). Kopie gilt bis zum
  Programmende (xms_reset), Seite frei in v86_destroy. Lehre: D0h–DFh
  gibt es nicht, der OPL-Kern von QEMU (MAME) nimmt D0h–D8h aber als
  C0h–C8h – Nullen dort machten aus additiv FM (Obertöne 1320/2640 Hz);
  fm_load (FAPI) schreibt dort jetzt den Wert von C0h–C8h. Test `\DEMO\OPLTEST.COM`
  (440 Hz 1 s, Taste abwarten, dann nur B0h = Taste an): DETACH PLAY
  ODE.IMF, START OPLR, weg, PLAY spielt, zurück, Taste -> 440 Hz sauber
  (ohne Kopie stumm); `ADLIB_COPY=ON` ohne PLAY ebenso; DOOM unverändert.
  Vom Nutzer in 86Box bestätigt: IMF spielt sauber weiter, der Ton der
  Box kommt nach dem Zurückschalten richtig.
  Kernel-Panik mit `START DOOM` (Nutzer, P3B-F; in QEMU nachgestellt:
  #GP bei 0008:03EF = exc_common `.topm`, Fehlercode 1Ch = LDT-Selektor
  1Fh): das TSS einer Box hat `ldt = 0` (nur FX-Programme bekamen
  LDT_SEL), dp_switch lud die DPMI-LDT nur per LLDT – beim nächsten
  Hardware-Taskwechsel zurück in die Box lud die CPU LDTR aus dem TSS
  = 0. Synchron (CMD schläft) gab es keinen Wechsel, mit START läuft die
  zweite Sitzung. Jetzt `tss[t].ldt = LDT_SEL(t)` in dp_switch, 0 in
  dpmi_end. Gefunden mit Ausgaben auf Port E9h (`-debugcon file:`):
  SLDT zeigte 0000 beim Absturz. Geprüft: START DOOM, Alt+Esc zu CMD
  (VER), zurück, spielt weiter.
  Vom Nutzer auf dem P3B-F bestätigt: START DOOM (Musik auf AdLib) und
  `PLAY /FM` mit MIDI laufen nebeneinander, Sitzungswechsel geht; der
  Ton hakte am Anfang kurz, danach sauber (noch nicht untersucht).
  SB-Effekte nach dem Wegschalten weg (Nutzer): `vga_freeze` rief
  `sb_stop` – die virtuelle DSP stand, DMX wartete danach ewig auf den
  Block-IRQ (AdLib-Musik lief weiter). Jetzt bleibt die SB beim
  Einfrieren an (sb_pump gibt hinten ohnehin nichts aus), nach dem
  Auftauen `sb[t].last` = jetzt (Pause nicht nachholen). In QEMU geprüft:
  START DOOM, 6 s weg, zurück -> Effekte im Mitschnitt weiter.
  DOOM 1.9 (Shareware, archive.org „doom19s_202607“, nur zum Testen) in
  QEMU geprüft: synchron und per START mit Alt+Esc hin und zurück, Demo
  läuft, Ton (SB + AdLib) vor und nach dem Wechsel.
  DOOM 1.9 mit Sound Blaster „nicht rund“ (Nutzer; ohne Effekte rund):
  Zähler über Port E9h zeigten 82 statt 140 Takte je Sekunde – DMX
  macht PUSHFD; POP EAX; CLI … PUSH EAX; POPFD, das POPF trappt im PM
  nicht, das virtuelle IF blieb bis zum Wachhund (3 Takte) aus. Versuche:
  Stapelstelle merken (Flags liegen im Register – nichts), Einzelschritt
  mit TF bis POPF/IRET (zu teuer: ~16.000 Fallen/s, die Mischschleife
  hat mehr als 1000 Befehle mit CLI), Hardware-Haltepunkte (DR0/DR1 auf
  das POPF/IRET – gingen in QEMU, 10.345 Ticks, aber 86Box prüft sie
  und mit dem Dynarec auch TF nur mit der Option „Debug-Register bei
  486-Prozessoren und neueren“, src/cpu/386_common.c/386_dynarec.c;
  beim Nutzer blieb es zäh: Menü spät, Ton abgehackt). Lösung jetzt:
  beim CLI im PM nach `PUSHF; POP reg` das erste `PUSH reg` (dasselbe
  Register); `POPF(D)` der nächsten 1 KB suchen (`dp_patch_popf`, Suche
  in `sb_buf`) und das 9Dh im Speicher der Box durch HLT (F4h) ersetzen
  (höchstens 8 Stellen je Box, `dp_patch`, beim Ende von DPMI vergessen).
  Das HLT trappt (#GP), dp_trap bildet POPF(D) nach (Flags vom Stapel,
  IF wie vor dem CLI: `dp_popf_if`). Das passende Register macht einen
  Treffer in Daten praktisch unmöglich; sonst bleibt der Wachhund. In
  QEMU: `-timedemo demo1` mit Ton 7.241 Ticks (ohne Ton 9.040, mit
  Haltepunkten 10.345, vorher nach 5 min nicht fertig); DOOM 1.2 und
  1.9 (START + Alt+Esc) mit Ton. Lehre: Emulatoren bilden Debug-
  Register oft nicht nach – nicht darauf bauen.
  DOOM 1.9 blieb beim Nutzer trotzdem „unspielbar“ (1.2 rund). Fallen
  je 2 s gezählt (Port E9h): 1.9 ~3.900 statt ~2.500, Ports 1.700 statt
  800, V86 550 statt 100, Umleitungen in den Real Mode 150 statt 14. Der
  Grund: DMX 1.9 hat gar keinen IRQ-Handler (liest die DMA-Stelle), die
  virtuelle SB löste trotzdem 55-mal je Sekunde IRQ 7 aus (`irql` aus
  DOS/4GWs eigenem 0205h für 0Fh); DOS/4GW reichte ihn in den Real Mode
  zum leeren Stummel weiter, mit Fragen an den zweiten PIC (A0h). Jetzt:
  landet IRQ 3–7 am PM-Stummel und steht im Real Mode nur der Standard-
  Stummel (`vec_def`), quittiert dp_trap sofort ohne Moduswechsel; für
  5/7 merkt sich die SB die Leitung als ruhend (`sb[].noirq`), bis ein
  Real-Mode-Handler oder 0205h kommt (`sb_line`). Box-CONFIG.SYS hat
  `STACKS=0,0`, damit FreeDOS sich nicht mit Stapel-Handlern vor die
  Stummel hängt (IVT 0Dh zeigte auf 0070:006B). Ergebnis: Umleitungen
  11/s statt 75/s; in QEMU kaum schneller (Fallen sind dort billig),
  der Gewinn zeigt sich erst in 86Box.
  Nutzer danach: „gravierende Verbesserung“, nur bei Kämpfen (viele
  Geräusche) wird 1.9 langsamer, 1.2 nicht. Gemessen (je s, Demo):
  DOOM bekommt ~80 statt 140 Takte, ~60 gehen verloren (vt_pend voll);
  Grund bei 60 % der Versuche: virtuelles IF aus (DMX mischt mit CLI,
  darin weitere Fallen: DMA-Stelle, PIC). `t8_ok` jetzt wie der PIC:
  jeder echte irq0 (`irq0_n`, start.asm) gibt höchstens einen INT 8 frei,
  auch wenn er den Kernel traf (vorher außerhalb von irq0 nur einer je
  Kerneltakt) – in QEMU ohne Wirkung, in 86Box (teurere Fallen) evtl.
  Versuch verworfen: Rückstand bis 8 und Nachholen außerhalb des laufenden
  Handlers -> DOOM 1.9 hing in I_StartupTimer. Nächster großer Hebel:
  PVI (CR4 Bit 1, ab Pentium, 86Box bildet es für P2/P3 nach,
  src/cpu/x86_ops_flag.h) – CLI/STI ohne Falle (~700/s); braucht dann
  einen anderen Weg zum POPF-Patch (CLI trappt nicht mehr).
  Die drei Hilfen sind je Programm abschaltbar (Wunsch des Nutzers, weil
  sie vom echten Verhalten abweichen): DOSBOX.INI `POPF_PATCH`,
  `SB_IRQ_IDLE`, `IF_WATCHDOG` = ON/OFF (auch 1/0), BOXSHELL schickt die
  Maske per INT E0h 18h (BL Bit 0–2 = an), v86.c `box_hk[t]` (Bit = aus,
  0 = Vorgabe alle an, zurück bei jedem Programmstart und in xms_reset).
  Nutzer danach mit DOOM 1.9: wieder besser, bei Kämpfen (Monster auf dem
  Podium in E1M1, Gegner vor dem Levelende) geht es noch deutlich runter.
  PVI erledigt (CR4 Bit 1, CPUID 1 EDX Bit 1 = VME; nur in Bochs geprüft –
  QEMU-TCG kennt VME nicht, auch nicht mit `+vme`): CLI/STI im PM setzen
  nur EFLAGS.VIF. v86.c `pvi_in` (Eintritt dpmi_trap/v86_tick: VIF ->
  vfl, Übergang 1->0 merkt dp_cli_t), `pvi_out` (Ausgang dpmi_trap,
  v86_tick, v86_exc mit rc 2: vfl -> VIF, VIP nur wenn vt_pend/SB-IRQ/
  Taste wartet – dann trappt das nächste STI). CR4 gilt für alle Tasks:
  `pvi_sw` (start.asm) in switch_to stellt es nach `pvi_t[t]` (FAPI-
  Programme behalten #GP bei CLI), v86.c ändert es selbst über `pvi_cr4`;
  `pvi_cur` = Stand in CR4. POPF ändert VIF nicht – der POPF-Patch bleibt
  nötig, findet seine Stellen aber nur über ein trappendes CLI: die erste
  Sekunde nach dp_switch ohne PVI (`pvi_back`), und feuert der Wachhund,
  wieder 1 s ohne (nur solange die Tabelle nicht voll ist). Beim
  gepatchten POPFD nimmt die Nachbildung IF aus Bit 19 (VIF) des vom
  Programm gesicherten Werts (PUSHFD sichert VIF mit). INI `PVI=OFF`.
  Dabei gefunden (wichtiger als PVI selbst): die Patch-Tabelle (8) war
  sofort voll, DOOM 1.9 braucht 9 Stellen – der Wachhund feuerte deshalb
  auch ohne PVI 1–2-mal je s, jedes Mal 3 Takte ohne Interrupts, DOOMs
  Takt verlor Schritte und das Spiel lief in Echtzeit langsamer (je mehr
  Geräusche, desto mehr Mischpfade). Jetzt `NPATCH` 24; der Wachhund
  feuert im Timedemo nicht mehr. QEMU-Timedemo zeigt deshalb mehr
  „realtics“ (8804 statt 6042 bei gleicher Laufzeit – vorher fehlten
  Takte). Fallen je 2 s in Bochs (virtuelle SB, Timedemo): ~7.400 ohne,
  ~4.250 mit PVI. Testumgebung Bochs (apt `bochs bochs-x bochsbios
  vgabios`, Debugger-Build: `c` über stdin, `display_library: x` unter
  Xvfb, Bilder mit `import`, `BIOS-bochs-legacy` – das latest-BIOS stürzt
  in rombios32 ab, `port_e9_hack`, Bochs-eigene SB16 aus: DOOM hing damit
  auch ohne PVI). Dabei gesehen und behoben: nach `DOOM > T.TXT` meldete
  `TYPE T.TXT` „wird gerade geschrieben“ – die geparkte Box hielt die
  Umleitung offen. Jetzt `std_set(t, from)` (kernel.c): BOX_PARK gibt
  die Handles 0–2 frei (Konsole), box_reuse übernimmt die des Aufrufers;
  task_create/task_end nutzen dieselbe Hilfe. In QEMU geprüft: zweimal
  `HELLO.COM > X.TXT` + `TYPE X.TXT`, danach `DEL X.TXT`.
  Vom Nutzer auf dem P3B-F (Pentium II) in 86Box bestätigt: DOOM 1.9 mit
  Sound Blaster läuft flüssig, auch bei Kämpfen.
  INT n ohne Falle mit VME (Anlass, vom Nutzer: MEM von FreeDOS läuft in
  der Box zäher als MEM von MS-DOS – es schreibt jedes Zeichen einzeln
  per INT 21h 40h (prf.c) und liest MEM.DE byteweise): in Bochs gezählt
  je Lauf ~21.000 Fallen, davon INT 16h ~7.000 (Strg+C-Prüfung von
  FreeDOS je DOS-Aufruf), INT 2Ah ~6.400 (kritische Abschnitte), INT 2Fh
  ~5.100 (jedes gelesene Byte über den Redirector, auch wenn BOXSHELL es
  aus rd_cache liefert), INT 10h ~1.500. Jetzt löscht `vme_out` in der
  Umleitungs-Bitmap des TSS (`irb_set`) die Bits für 21h/29h (wenn nicht
  der Stummel), 2Ah (Stummel ist jetzt ein bloßes IRET – der Monitor tat
  dort nichts) und 2Fh, sobald BOXSHELL sich eingehängt hat (INT E0h 1Ch
  -> `b2f[t]`). Die Abfragen, die do_int abfing (1687h, 4300h, 4309h,
  4310h – `mon2f`), beantwortet BOXSHELL dann über INT E0h 1Bh (AX in DX;
  bei 43xx DX zurück). Ohne VME (386/486) unverändert. Ergebnis in Bochs:
  21.035 -> 9.254 Fallen (−56 %), zweiter Lauf 18.686 -> 7.591; XMS/EMS/
  HMA in FreeDOS-MEM und DPMI für DOOM 1.9 (Timedemo) gehen weiter, in
  QEMU ohne VME ebenso. Übrig: INT 16h – wäre nur ohne Falle zu haben,
  wenn ein Merker „keine Taste“ im Speicher der Box die Abfrage im Real
  Mode beantwortete (Leerlauf-Erkennung müsste dann anders zählen).
  Bemerkt: `C:\DOS\MDOS\MEM.EXE > datei` aus CMD landete ebenfalls auf
  dem Bildschirm – erledigt (ATOUT$, s. Packprogramme/„Bemerkt“).
  XMS über 3 MB (Phase 4, Rest; in QEMU geprüft): EMBs im Adressraum
  der Box von 110000h bis 64 MB (`XMS_TOP` 4000h, `XMS_MAXPG` 63.424 KB,
  INI `XMS_MEMORY_LIMIT` bis 63424, Vorgabe weiter 2048). `emb_map`/
  `emb_unmap` gehen über `lpte_set`/`lpte_get` (Seitentabellen ab 4 MB
  bei Bedarf, PTE_OWN), DPMI-Speicher (`dmem_gap`) deshalb erst ab
  64 MB. Dabei behoben: v86_destroy gab nicht freigegebene EMBs unter
  4 MB nicht zurück (Schleife über pt_box nur bis 100h, jetzt bis 400h
  mit PTE_OWN). Geprüft: X2.COM (16 MB anlegen, Muster bei 15 MB hin
  und zurück, Lock 110000h, Freigabe), Box per START mit belegtem EMB
  beendet -> Speicher ganz zurück, DOOM 1.9 Timedemo (DPMI ab 64 MB).
  IDLE_SENSITIVITY (Phase 4, Rest; in QEMU geprüft): v86.c `idle_poll`
  zählt je Kerneltakt leere INT-16h-01/11-Abfragen, INT 1Ah 00h und
  Lesen von 3DAh/3BAh; ab sens/4 + 1 schläft die Box einen Takt
  (BOX_SLEEP). INI `IDLE_SENSITIVITY=n` -> BOXSHELL INT E0h 19h (BX =
  n + 1, 0 = Vorgabe 75), `idle_sens[t]`. Ohne INI-Wert bleibt die
  Erkennung bei Spielen mit eigenem Takt (`pit_rl`) aus (Digger). Test
  POLL.COM (fragt 3DAh und INT 16h 01 ab) per START im Hintergrund,
  BUSY 60000 vorn: 10 s mit Vorgabe, mit 100 nach über 2 min nicht fertig.
  Rücklauf beim Schreiben (vom Nutzer gemeldet: NC in der Box baut das
  Bild langsam auf): wer vor jedem Zeichen auf 3DAh wartet (gegen CGA-
  Schnee), las je Bild ~4.000-mal 3DAh und schlief ~200 Takte. Jetzt
  `idle_poll(t, vid)`: beim Erreichen der Schwelle über 3DAh/3BAh erst
  `scr_written` – Dirty-Bit der PTE B8/B9 (v86_poll löscht es) gesetzt
  -> kein Schlaf. In QEMU mit SNOW.COM (10 Bilder, je Zeichen auf den
  Rücklauf warten) geprüft: 384 -> 7 BIOS-Takte; POLL.COM (nur 3DAh +
  INT 16h) im Hintergrund nimmt BUSY vorn weiter keine Zeit.
  Nachgemessen (22.12.2026, Rechenzeit laut PS -ef über 10 s, je ein
  kleines .COM): untätig erkannt waren INT 16h 01h, 3DAh, INT 1Ah 00h und
  INT 21h 06h/08h/0Bh/2Ch/4406h; volle Last machten Port 64h ohne Taste,
  INT 1Ah 02h, INT 33h 0003h und alles mit eigenem Zeitgeberteiler. Jetzt
  zählen die ersten drei mit (Maus nur, wenn sich nichts bewegt und
  niemand in den Textbildschirm schreibt), und die Ausnahme für `pit_rl`
  gilt nur noch vorn (Digger). Auf dem 386 griff die Schwelle zu spät: der
  386DX/40 schafft 1.524 INT 21h 0Bh je Sekunde, also 15 je Takt bei
  Schwelle 19 – jedes Programm mit kbhit() lief mit voller Last. Dort
  gilt jetzt sens/12 + 1 (7 statt 19, ab 486 weiter sens/4 + 1). QEMU und
  86Box (386DX/40, 4 MB) geprüft: alle 0:00; GW-BASIC rechnet gleich
  schnell (242 statt 243 BIOS-Takte). Grenze: wer nur den BIOS-Daten-
  bereich liest (40:6Ch, 40:1Ah), löst keine Falle aus und kostet weiter
  Rechenzeit.
  `XMS_MEMORY_LIMIT=-1` bzw. `EMS_MEMORY_LIMIT=-1` (Wunsch des Nutzers)
  = so viel, wie die Box ansprechen kann (63.424 KB XMS, 32.768 KB EMS):
  BOXSHELL `pnum` liefert bei `-` FFFFh, der Kernel kappt.
  Speicher je Box (vom Nutzer auf dem 386 mit 4 MB gemeldet: zwei
  Boxen 2.600 KB, 304 KB frei): in QEMU nachgestellt – eine Box am
  FreeCOM-Prompt kostet ~830 KB, dazu kam eine **geparkte** Box (DOS-
  Programm vorher direkt aus CMD, BOX_PARK hält sie wie NTVDM offen).
  Jetzt gibt `load_img` vor dem Anlegen einer neuen Box die geparkten
  frei, wenn weniger als 4 × RMSIZE (2,5 MB) frei sind. Danach in QEMU
  (4 MB): zwei Boxen 1.656 KB, 1.132 KB frei. Platz dafür: `sys_info`
  (MSD) bis auf die Treiberliste nach k2misc.c (`sys_info2`). Lehre: das
  erste Codesegment darf höchstens 65.520 Byte haben – start.asm rundet
  `code_end` auf 16 auf, darüber läuft die DS-Rechnung über und der
  Kernel hängt beim Start; build.sh bricht jetzt ab. Vom Nutzer auf dem
  386 mit 4 MB bestätigt (Build 336): zwei Boxen per START 1.800 KB,
  1.104 KB frei (vorher 2.600/304). MS-DOS-MEM zeigte in der Box
  „Erweiterung (XMS) 0K“: MEM liest die Handle-Tabelle von HIMEM (INT
  2Fh 4309h, AL = 43h, ES:BX -> Kopf: Kennung, Eintragsgröße 10, Anzahl,
  Fernzeiger; Einträge Art 1 frei/2 belegt/4 leer, Sperren, Adresse und
  Größe in KB). Jetzt `xms_table` (v86.c) bei F000:0900 (`XMS_TAB`), je
  Aufruf neu: belegte Blöcke, dahinter der freie Rest der Box als ein
  Block. Mit HT.COM geprüft (2.048 frei; nach 1 MB anlegen 1.024/1.024);
  MS-DOS-MEM selbst nur beim Nutzer prüfbar.
  AUD_CLOSE nur im
  eigenen Task (`sb_stop`), sonst räumt aud_task_end auf. Offen: BLASTER-
  Variable in der Box, 16-Bit/SB16-DSP, Aufnahme, Mixer-Ports 224h/225h.
  Zweite Grafiksitzung in derselben Box (#UD im SeaVGABIOS bei C000:8008):
  `rom_uncow` verwirft beim Verlassen der Grafik die per rom_cow kopierten
  ROM-Seiten (UMB/EMS-Rahmen bleiben); `umb_scan` lässt bei SeaBIOS
  (Kennung im F-Segment) E0000–EFFFF aus (zonelow des BIOS).
  Nachtrag 25.12.2026 (vom Nutzer gemeldet: 486 mit 4 MB, Windows 3.11
  mehrmals in der Box, EXIT, EDIT -> Panik 0340:141F im RETF von
  `vio_rows`): `rom_uncow` gab auch ausgelagerte ROM-Kopien per
  `vp_free(e >> 12)` frei. Bei `PTE_SWP` steht dort aber der Platz in der
  SWAPPER.DAT, freigegeben wurde also eine fremde Seite, die danach zweimal
  vergeben war; der Platz in der Datei blieb belegt. Jetzt `pte_drop(e)`.
  Regel: eigene Seiten (`PTE_OWN`) immer mit `pte_drop` freigeben. QEMU mit
  Prüfung auf doppelte Freigabe: vorher in jedem Lauf unter Speicherlast,
  jetzt keine (4 MB 8x WIN, 3 MB 6x WIN); 86Box 486SP3C, 4 MB: 8x WIN,
  EXIT, EDIT ohne Fehler (dort lief auch der alte Kernel durch, die Panik
  selbst ist nicht nachgestellt).
  MS-DOS 6.22 MEM/MSD in der Box (vom Nutzer): XMS 0 K bzw. Extended
  65535K -> CMOS 70h/71h nachgebildet (17h/18h, 30h/31h = HMA + XMS der
  Box, sonst echte CMOS lesend); MSD blinkte -> INT 10h 1003h schaltet
  Attribut-Modusregister Bit 3 (`blink_hw`, bei Ende/Parken zurück).
  MEM zeigte danach weiter „Erweiterung (XMS) 0K“ (auch mit der 4309h-
  Tabelle): MEM nimmt die Gesamtgröße aus LoL+45h („erweiterter Speicher
  beim Start“, MS-DOS-4.0-MEM.C `ExtendedMemory`), Frei/Belegt kappt es
  darauf – FreeDOS setzt das Feld nie. BOXSHELL (`set_xmssize`) trägt
  vor jedem Programm CMOS 30h/31h dort ein; die Nachbildung liefert HMA
  + XMS-Grenze, gekappt auf belegte EMBs + freien Systemspeicher (sonst
  bei -1 riesige „belegt“-Werte). In QEMU geprüft: 2.112 KB (Vorgabe),
  mit -1 bei 16 MB 13.660 KB = 64 + 13.596 frei.
  Vom Nutzer in 86Box bestätigt (Build 339): 386/4 MB mit zwei Boxen
  1.204K/92K/1.112K, 16-MB-VM mit einer und zwei Boxen 2.036K/92K/
  1.944K (92K = vermutlich FreeCOM „XMS_Swap“). Danach (Wunsch des
  Nutzers): `xms_table` meldet jede Lücke zwischen EMBs als eigenen
  freien Eintrag (Gang wie emb_gap, gekappt auf den freien System-
  speicher, Adresse/Größe 32 Bit über `xms_ent`), damit frei + belegt
  die Grenze trifft – in QEMU mit HT2.COM geprüft (100/200/100 KB
  anlegen, mittleren frei: 4 Einträge, 1.848 + 200 = 2.048 KB).
  Virtuelle VGA, Stufe 2 – Grafik-Boxen im Hintergrund (in QEMU geprüft:
  `\DEMO\BGTEST.COM` (apps/bgtest.asm, `4` = CGA, `12` = planar) 13h zeichnet je BIOS-Takt eine Zeile und stellt bei Zeile 100
  Farbe 1 per 3C8h/3C9h auf Rot – START, Alt+Esc weg bei Zeile 71, nach
  5 s zurück bei Zeile 169, ganzes Bild rot; BG4.COM dasselbe in CGA-
  Modus 4: 70 -> 195 Zeilen; CMD vorn sauber; DOOM (Mode Y) hält wie
  bisher an und läuft danach weiter): wie VVGA, aber nur für Modi, deren
  Bild für die CPU linearer Speicher ist. v86.c `vga_allow` merkt beim
  Moduswechsel übers BIOS im Puffer (RAW_ALLOW, Byte 62 hinter den 61
  Registern), ob der Modus taugt (13h -> 1, 4–6 -> 3). vgagfx.c
  `raw_out`: `raw_kind` prüft die Register (Chain-4 bzw. B8000, GC1/GC3
  0, Schreib-/Lesemodus 0, Bitmaske FFh, bei CGA Read Map < 2) und
  kopiert vor `raw_flat` die Sicht der CPU (64 KB A0000 bzw. 32 KB
  B8000) nach RAW_LIN (Puffer jetzt 4×64 KB + 4 KB + 64 KB), Art in
  RAW_KIND; `raw_in` schreibt nach den Registern den Schatten zurück
  (Map Mask kurz 0Fh/03h). v86.c `vga_freeze` (vor jedem Rücksprung in
  die Box): vorn Karte (`vga_map(t, 0)`), hinten mit Art -> `vga_map(t,
  k)`: PTE des Fensters auf den Schatten, Rest Ersatzseite, Ports
  gesperrt; sonst `vga_wait` (wie früher). Ports hinten (`vga_pin`/
  `vga_pout`) gehen an die gesicherte Registerkopie im Puffer, Zustand
  (Indizes, Attribut-Flipflop, DAC-Zähler) bei RAW_ST; was die
  Abbildung ändert (SEQ 4 Chain-4/Odd-Even, GC 1/3/5/6/8 nicht einfach)
  -> `vga_wait`, dann an die Karte. Jedes INT 10h ans Video-BIOS wartet
  ebenfalls (vga_want), auch ein Grafikmodus, der hinten verlangt wird.
  Lehre: `for (o = 0; o < 2 * n; ...)` mit n = 8000h – 2 * n ist in
  16 Bit 0, die Schleife lief nie (der Schatten blieb leer, beim
  Zurückholen überschrieb er das Bild).
  Vom Nutzer in 86Box bestätigt: BGTEST wächst hinten weiter und wird
  rot. `BGTEST 4` blieb cyan – Testfehler: in CGA-Modus 4 zeigt Farbe 1
  über Attributregister 1 auf DAC 13h, nicht DAC 1; BGTEST liest jetzt
  das Attributregister (3DAh, 3C0h = 21h, 3C1h) und stellt diesen
  Eintrag um (prüft so auch das Lesen der Attributkopie hinten; in QEMU
  danach rot).
  Planare Modi hinten (Phase 4, Rest; in QEMU mit `BGTEST 12` geprüft:
  54 -> 200 Zeilen, rot): Art 2 in `raw_kind` (BIOS-Modus 0Dh/0Eh/10h/
  12h -> RAW_ALLOW 2, 13h -> 1 erlaubt auch Mode X; Chain-4 aus, SEQ 4
  Bit 2, GC5 ohne Odd/Even, A0000). Kein Schatten nötig – die vier Ebenen
  liegen schon im Puffer (raw_copy holt sie in raw_in zurück, raw_lin nur
  für Art 1/3). v86.c `vga_plmap`: A0–AF zeigen auf die Ebene der Map
  Mask im Puffer, wenn die Register einfach sind und genau eine Ebene
  gewählt ist (Map Mask 0: Read Map nur lesend), sonst nicht eingeblendet;
  neu nach jedem Schreiben auf SEQ 2 und GC 0–8 (außer 6). Seitenfehler
  dort (`vga_pf`, V86 und dp_trap) -> vga_wait, danach läuft der Befehl
  auf der Karte. DOOM 1.9 (Mode Y) wartet damit gleich bei der ersten
  Latch-Kopie (`mov cl,[ebx]` … `mov [edx],cl` in Schreibmodus 1, GC5 =
  41h, Map Mask 0Fh) – nachbilden hieße einen Befehls-Nachbildner je Byte;
  lohnt nicht (DOOM spielt man nicht hinten, Ton ist dort stumm). In QEMU
  geprüft: START DOOM, weg, VER, zurück, läuft weiter.
  INT 10h hinten (`vga_bgint` vor vga_wait in vga_want): 0Fh aus dem BDA,
  1000h/1001h/1002h/1007h/1008h Attribute, 1010h/1012h/1015h/1017h DAC
  in der Registerkopie – in QEMU mit einer Abwandlung von BGTEST geprüft
  (Zeile 100: 0Fh + 1010h grün, 200 Zeilen, grün).
  SVGA hinten (Art 4; in QEMU geprüft: `\DEMO\SVBG.COM` (apps/svbg.asm) – 640×480×256 über das
  Fenster, je Takt eine Zeile über alle Bänke – per START, nach 5 s weg,
  nach 11 s zurück: 84 -> 346 Zeilen, nahtlos über die Bankgrenzen;
  LFBBG.COM dasselbe als DPMI-Programm über DPMI 0800h: 69 -> 290
  Zeilen; BGTEST, VBETEST, `command /c ver`
  unverändert; DOOM 1.9 mit SB + AdLib per START, Alt+Esc weg und
  zurück: Demo läuft weiter, Ton vor und nach dem Wechsel): raw_svout legt hinter RAW_SVOK Bildgröße, LFB-Adresse,
  Granularität, Teilung und die Stellung der Fenster A/B (4F05h BH = 1,
  `vesa_getbank`) ab und setzt RAW_KIND = 4. v86.c `vga_svmap(t, bg)`:
  hinten zeigen A0000–AFFFF auf die Sicherung ab Bank · 64 KB / gmul
  (gmul ist 2^n), bei LFB die PTEs aller dp_phys-Einblendungen auf die
  Sicherung (Seiten hinter dem Bild: nicht vorhanden); vorn wieder die
  Karte (vga_map(t, 0), auch vga_leave – sonst schriebe die Box in
  freigegebene Seiten), 0800h hinten blendet gleich die Sicherung ein.
  `vga_bgint` bildet 4F05h nach (Stellen/Abfragen, Fenster B ohne
  Teilung -> 014Fh wie das BIOS, nicht warten – SVBG stellt beide);
  raw_svin stellt nach 4F04h die hinten gesetzte Stellung ein
  (`vesa_setwin`). Ports hinten: nur 3DAh nachgebildet, alles andere
  wartet (die Registerkopie gilt im VESA-Modus nicht – Palette steckt im
  4F04h-Zustand, dessen Format das BIOS bestimmt). 1CEh/1CFh (Bochs-VBE)
  bei einer Grafikbox: `vbe_io` wartet und greift als Wort zu (vorher
  verpufften sie hinten). Seitenfehler im Fenster oder im LFB -> vga_pf
  -> warten.
  Dabei behoben (alter Fehler, sichtbar erst jetzt): irq0 sicherte vor
  preempt/v86_tick FS/GS nicht – Watcom-Code im Kernel benutzt sie, ein
  DPMI-Programm fand danach in FS einen Kernelselektor (#PF bei Adresse
  8005506Ch = SCRATCH2-Basis). Jetzt push/pop fs/gs im Ring-3-Zweig.
  Latch-Kopien hinten (Schreibmodus 1, DOOM in Mode Y) bewusst nicht
  gebaut (12.11.2026): die CPU liest dabei ein Byte, das die Karte in
  vier Latches über alle Ebenen hält, und schreibt sie per Map Mask auf
  bis zu vier Ebenen zurück – nachbilden hieße jeden Zugriff auf
  A0000–AFFFF per Seitenfehler fangen und den Befehl selbst ausführen
  (Befehlsdecoder für MOV/MOVS/STOS mit allen Präfixen, 32-Bit-
  Adressierung im PM). Das kostet je Byte eine Falle (DOOM kopiert so
  Zehntausende Bytes je Bild) und bringt nichts: Spiele mit Mode Y spielt
  man vorn, Ton ist hinten ohnehin stumm. Die Box wartet dort wie bisher.
  SVGA-Zustand beim Sitzungswechsel (in QEMU geprüft: BANKT.COM –
  640×480×256 über das Fenster, 5 Bänke gefüllt, Box bleibt auf Bank 2 –
  per START, weg, VER, zurück: Bild gleich, die Box zeichnet danach in
  Bank 2 an der richtigen Stelle; VBETEST mit LFB pixelgleich; BGTEST
  unverändert; VDEMO + BANKT + BGTEST + CMD reihum, VDEMO danach
  pixelgleich): v86.c `vga_allow` merkt den VESA-Modus der Box (4F02h-
  BX ab 100h) im Puffer (`RAW_VMODE`, vioint.h). vgagfx.c `raw_out`
  sichert dann statt der Standardregister: Zustand per VBE 4F04h (vesa.c
  `vesa_state`, Hardware/BIOS/DAC/Register, über RM_BUF, höchstens 3 KB
  bei `RAW_STATE`) und das Bild in eigene Seiten (`RAW_SVPG`/`RAW_SVN`,
  mem_alloc_hi, bis 4 MB) – linear über pg_lfb oder Bank für Bank über
  4F05h (`raw_svimg`, Maße/Fenster aus `vesa_boxinfo` = 4F01h). `raw_in`
  stellt den Modus per BIOS ohne Löschen ein (Bit 15), kopiert das Bild
  zurück, dann 4F04h DL=2 (stellt auch die Bank der Box wieder her).
  Danach `vesa_hw` = 1, damit der nächste Textmodus erst BIOS 03h macht;
  ebenso `raw_svfree` beim Verlassen einer VESA-Box (sonst blieb die VBE-
  Erweiterung an, CMD schrieb in ein Grafikbild). Dabei behoben:
  `vga_ports` gibt auch 1D0h frei – SeaVGABIOS liest die Bank per Wort an
  1CFh zurück, das berührt 1D0h; gesperrt kam FFFFh, 4F05h scheiterte.
  Karten ohne 4F04h fallen auf die Standardregister zurück (wie vorher).
  In 86Box geprüft (15.11.2026, P3B-F lokal: S3 Trio64V+, ET4000/W32p,
  Cirrus GD5434 PCI; BANKT per START, weg, VER, zurück – pixelgleich;
  SVBG zeichnet hinten über alle Bänke weiter). Dabei drei Fehler
  behoben: (1) Tseng-BIOS setzt VBE-Modi intern per `INT 10h AH=00h`
  mit dem Chip-Modus (2Eh) – der verschachtelte Aufruf landete in
  vga_allow und löschte RAW_VMODE, der Rückweg in den Text lief dann
  ohne BIOS 03h über die Standardregister (Streifen statt Text, CMD
  schrieb in den Bildspeicher der Box). Jetzt löscht AH=00h mit Modus
  über 13h den Merker nicht, ohne VESA-Merker gilt er selbst als SVGA
  (0x7F00|m: Text per BIOS 03h). raw_svout setzt vesa_hw schon, bevor
  das Sichern scheitern kann; ohne 4F04h (Tseng VBE 1.2) sichert es das
  Bild trotzdem, dazu nur die Palette (`RAW_SVNOST`, DAC bei +64), den
  Modus stellt beim Zurückholen das BIOS; gfx_in stellt vor BIOS 03h
  beide Fenster auf 0 (Segmentregister 3CDh bleibt sonst stehen).
  (2) Cirrus: 4F00h/4F01h scheiterten in der Box (AX unverändert) – das
  BIOS liest dabei seine Erweiterungsregister, die VGA-Ports der Box
  sind außerhalb des Rohbetriebs gesperrt. Jetzt beantwortet der Kernel
  sie über seinen Real-Mode-Weg (`vesa_boxq` in vesa.c, `vbe_box` in
  v86.c, 512/256 Byte in den Puffer der Box, VBE-2.0-Zeiger auf
  0700h:xxxx umgerechnet). (3) Dazu für PCI-Video-BIOSe: INT 1Ah B1xxh
  lesend (`pci_svc`: 01 da, 02 Gerät, 03 Klasse, 08–0A lesen, 0B–0D
  schreiben nur bestätigt) und CF8h/CFCh lesend (`pci_cfg`/`pci_pin`)
  über die Busdienste. Die ISA-GD5434 von 86Box bleibt auf dem P3B-F im
  Video-BIOS hängen (86Box-Kombination, nicht AT-DOS).
  Grafik-Box mit wenig Speicher (vom Nutzer gemeldet: Digger auf dem
  386SX mit 2 MB – Ton ja, Bild nein, „hängt in der Konsole“; mit 4 MB
  läuft es): vio_setgfx(RAWGFX) holte den 324-KB-Puffer gleich beim
  Umschalten, scheiterte das, blieb die Box im Text und der Moduswechsel
  wurde nur nachgebildet. Jetzt geht Rohgrafik auch ohne Puffer (direkt
  auf der Karte); `gfx_out` holt ihn erst beim Wegschalten (`raw_init`),
  fehlt der Platz dann, ist nur das Bild verloren (gfx_plane 2) und
  `gfx_in` stellt beim Zurückkommen den zuletzt gesetzten BIOS-Modus ein
  (`vio_raw_mode` aus vga_allow, ses[].vmode; vesa_bios nimmt unter 100h
  INT 10h 00h). In QEMU isapc 2 MB: BGTEST per START läuft, Alt+Esc zu
  CMD (Text sauber, 196 KB frei), zurück – Modus 13h, Bild leer; mit
  16 MB Bild wie vorher zurück. Dabei behoben: `rm_call` nahm `intno`
  aus dem Aufrufer, die meisten ließen es ungesetzt (Stack) – stand dort
  15h, wäre ein Video-Aufruf an APM gegangen; jetzt Merker `rm_apm`.
  IDE.SYS `/DMA` am PIIX4 in 86Box geprüft (Testbau, der den BIOS-Modus
  übergeht): beide Platten „UDMA 2“, XCOPY C:->D:, COMP gleich, CHKDSK
  nach hartem Abbruch sauber.
  Entscheidung des Nutzers (Start von DOS-Programmen aus CMD.EXE):
  **wie NT in derselben Sitzung** – DOS-`.EXE`/`.COM`/`.BAT` und
  `COMMAND.COM` laufen synchron in einer Box (Vollbild, danach zurück zum
  Prompt, Text bleibt stehen, ERRORLEVEL kommt an; Stapeldateien laufen
  der Reihe nach). Eigene Sitzung mit `START`. Der OS/2-Weg (jedes
  DOS-Programm in neuer Sitzung) soll per CONFIG.SYS zuschaltbar werden,
  z. B. `DOSSTART=SESSION`. Später: Box je Sitzung offen halten und
  wiederverwenden wie NTVDM (spart den FreeDOS-Start).

- Mausrad in der DOS-Box (6.8, 26.12.2026): `VMOUSE.SYS` beantwortet die
  Rad-Erweiterung von CuteMouse (INT 33h 0011h -> AX = 574Dh, CX = 1; das
  Rad steht danach in BH bei 0003h und im Rückruf, dessen Bit 7 es meldet;
  0005h/0006h mit BX = FFFFh fragen es einzeln ab). Programme, die sie nicht kennen, merken nichts davon.
- Maus in der DOS-Box (Wunsch des Nutzers: MSD von MS-DOS fand keine;
  in QEMU mit `-serial msmouse` + `MOUSE.SYS /COM1` und einem eigenen
  .COM geprüft: Reset FFFFh/3 Tasten, 24h 8.05, Position, Klickzähler,
  Rückruf mit Maske 7, Zeiger an der richtigen Zelle; danach gehört die
  Maus wieder der Konsole): v86.c `mou33` (INT 33h über svc), Zustand je
  Box in ihrer Stummelseite F000:0B00 (`MOU_ST`, Arbeitskopie `mo`,
  DGROUP ist voll). Reset -> `vio_mou_open` (die Sitzungsmaus gehört der
  Box). Bewegung: vio.c zählt für eine Sitzung mit Maus-Besitzer die
  ungekürzten Mickeys mit (`mou_adx/ady`, `vio_mou_delta`), die Box
  rechnet Position (Mickeys je 8 Punkte, Vorgabe 8/16), Grenzen und
  Zähler selbst; Tasten aus der Ereignisschlange (`vio_mou_read`). Text:
  Zeiger des Kernels an der Zelle der Box (`vio_mou_pos`), Koordinaten
  wie Microsoft (640 × Zeilen·8, Zelle 8×8). Rückruf 0Ch/14h: nur aus
  `v86_exc` (V86, IF an, inject hat nichts zugestellt) – `mou_cb` legt
  FLAGS/CS/IP + AX..ES auf den Stapel der Box, RETF nach F000:0570
  „ARPL E7h“ -> `mou_ret`. Lehre: FreeDOS legt INT 33h auf ein bloßes
  IRET – `mou_off` (INT E0h 00h, Programmstart) setzt den Vektor dann
  auf den Stummel zurück und gibt die Maus frei; v86_park ebenso.
  Vom Nutzer in 86Box (386) bestätigt: MSD von MS-DOS zeigt Treiber
  Microsoft 8.05, PS/2, IRQ 12, 3 Tasten; „Mouse Hardware: Not
  Detected“ (MSD prüft die Hardware selbst – nur Anzeige).
  Offen: Zeiger in Grafikmodi (RAWGFX), 15h–17h (Zustand sichern) nur
  Größe 0.
  Rückruf für DPMI-Programme im PM erledigt (in QEMU mit MCB.COM geprüft
  – 16-Bit-DPMI, 0303h-Callback, INT 33h 0Ch über 0300h mit Maske 7Fh,
  dann 5 s rein im PM ohne INT, Maus per `-serial msmouse` bewegt und
  geklickt, Anzahl als ERRORLEVEL: neuer Kernel ≥ 3, alter 0; DOOM 1.9
  per START mit Alt+Esc unverändert): Extender melden eine Real-Mode-
  Adresse an (0303h), mou_cb lief aber nur aus V86 – im PM kam nie ein
  Rückruf. Jetzt `mou_pmtick` am Ende von dp_hwint (nach jedem PM-Trap
  und aus v86_tick): steht ein Ereignis an, IRET-Rahmen auf den Stapel
  des Programms und weiter beim Stummel F000:0578 `MOU_PM` „HLT; IRET(D)“
  (in dp_switch geschrieben, mo.incb = 1); dessen Falle `mou_pmcb`
  sichert den PM-Stand (`ctx_push`, neuer Typ `CT_MOU`), setzt AX–DI wie
  mou_cb und ruft den Rückruf per `rm_go` (RETF nach DP_BACK); dp_back
  stellt bei CT_MOU alle Register und Flags des PM her und löscht incb,
  das IRET des Stummels kehrt ins Programm zurück. INT 33h 0Ch/14h, die
  aus dem PM ohne Übersetzung kommen (ES = Host-Bereich nach dp_reflect),
  setzen keinen Rückruf (`mou_pmseg`) – ES:DX wäre keine Real-Mode-
  Adresse. Programme auf A:/B: in der Box gingen schon (BOX_DRIVES, in
  QEMU nachgeprüft: `a:hallo` aus CMD, `command /c dir a:`).
  24h nach der echten Maus (Wunsch des Nutzers; in QEMU geprüft: PS/2
  0400h, `/COM1` mit `-serial msmouse` 0204h): DH_MOUREG BL = Tasten,
  BH = Art wie INT 33h (1 Bus, 2 seriell, 3 InPort, 4 PS/2), CX = IRQ
  -> vio.c `mou_kind`/`mou_irqn`; PS/2 meldet IRQ 0 wie Microsoft.
  MSD von AT-DOS aufgehübscht (Wunsch des Nutzers, in QEMU geprüft):
  OK-Knopf in eigener Zeile statt auf dem Rahmen, Fenster auf die
  Bildschirmhöhe begrenzt, lange Werte (PATH) umbrechen nach `;`/` ` in
  Folgezeilen (`line`, Puffer 264 Byte), Mauszeiger erst nach der
  ersten Bewegung (der vermeintliche „Cursorblock“ war der Zeiger in
  der Bildmitte), Maus-Seite zeigt Anschluss (PS/2, COMn, Busmaus-Port)
  und IRQ aus der Belegungsliste (DosBusInfo).
  Alt in MSD 2.11 (MS-DOS 6.22) wirkungslos (Nutzer): INT 16h 02h gab
  die Bits des Kernels (KBDSHIFT_*: 1 Shift, 2 Strg, 4 Alt) statt des
  BIOS-Formats zurück (2 Shift links, 4 Strg, 8 Alt) – Alt kam als Strg
  an; 0417h/0418h blieben ungepflegt. Jetzt `bios_shift` (v86.c): Bits
  wie das BIOS, Sperrtasten bleiben, schreibt 0417h/0418h, auch bei
  jedem inject im Vordergrund; 12h liefert 0418h-Bits in AH. In QEMU mit
  SH.COM geprüft (Alt 0808, Strg 0404, Shift 0202).
  Mausklicks in MSD 2.11 gingen auf dem P3B-F nicht (MSD.EXE aus
  archive.org „msdos-622“, nur zum Testen): MSD ruft nach dem Start nur
  0/0Ah/0Ch/24h/26h/7/8/1/3 und lebt dann allein vom Rückruf; seine
  Warteschleife enthält kein INT, mit VME fallen CLI/STI nicht mehr –
  die Box kam nur noch über den Takt in den Kernel, und v86_tick stellte
  Interrupts zu (Tasten über INT 9), aber keinen Maus-Rückruf (mou_cb
  braucht den vollen Registerrahmen von v86_exc). Jetzt `mou_tick`: steht
  ein Ereignis für den Rückruf an, lenkt v86_tick die Box wie bei einem
  Interrupt auf den Stummel F000:0574 „ARPL E8h; IRET“ (`MOU_TICK`), dessen
  Falle mou_cb(f, t, 1) ruft. In QEMU geprüft, auch mit testweise
  abgeschaltetem Weg über v86_exc (nur Takt): Klick auf „Windows…“
  öffnet das Fenster; seriell und PS/2.
  Vom Nutzer auf dem P3B-F bestätigt: Klicks und Alt in MSD 2.11 gehen.

- **AUTOEXEC.BAT in der DOS-Box** (Wunsch des Nutzers, 20.11.2026, wie
  auf 5.x für die Kompatibilitätsbox: Word legt seinen PATH in der
  AUTOEXEC.BAT an): BOXSHELL `ab_merge` nach build_env (einmal beim Start
  der Box) liest X:\AUTOEXEC.BAT (bis 4 KB, Arbeitsblock per 48h) und
  übernimmt PATH/SET/PROMPT in eine eigene Umgebung (`abseg`, @ vorn,
  %NAME% und %%, PATH groß und ohne doppelte Teile, SET COMSPEC nicht).
  Die bekommen direkt gestartete Programme und COMMAND.COM ohne /K (DOS 5);
  mit `/K X:\AUTOEXEC.BAT` (FreeDOS interaktiv) wie bisher envbuf, sonst
  stünde alles doppelt. Die Hilfsroutinen liegen hinter stack_top (`menv`,
  go_high kopiert bis `trans_end`), danach steht dort die Umgebung und
  BOXSHELL kürzt sich darauf – Kosten 192 Byte Code + Größe der Umgebung.
  BLASTER bleibt die virtuelle Karte. Lehre (wie RBSHELL): nach Dateizugriff
  über den Redirector gilt ES nicht mehr (rd_cache). In QEMU (FreeDOS
  direkt und interaktiv, IBM DOS 5 per MKDOSIMG) und 86Box 386DX/40
  geprüft.

- **Lotus Works 3.0 in der DOS-Box** (vom Nutzer gemeldet, 18.11.2026:
  INSTALL von Diskette meldete „Error loading LW.LLD file“; Abbild
  von winworldpc, nur zum Testen, nicht im Repository). Fünf Abweichungen
  von MS-DOS/BIOS gefunden, Vergleich mit reinem FreeDOS in QEMU und dem
  FreeDOS-Kern (fatdir.c): (1) INSTALL öffnet `LW .LLD` – DOS denkt in
  8+3-Feldern, Leerzeichen vor Punkt/Trenner/Ende fallen weg (redir.c
  `get_fn`). (2) INT 16h AH=05h (Taste ablegen) fehlte – INSTALL legt FFFFh
  ab und wartet mit AH=11h darauf; jetzt Tastaturpuffer der Box im BIOS-
  Datenbereich (41Ah/41Ch, Grenzen 480h/482h, beim Anlegen leer), `key()`
  nimmt ihn zuerst und liefert `long` (FFFFh ist eine Taste, -1L keine).
  (3) INT 10h AH=1Bh (Zustand, 64 Byte nach ES:DI, Tabelle bei F000:0880)
  fehlte – INSTALL nahm Modus 7 und teilte durch 0. (4) INSTALL liest
  Tasten direkt aus dem BIOS-Puffer und kettet seinen INT 9 an den des
  BIOS: der Stummel-INT-9 und inject (INT 9 nicht umgebogen) legen die
  Tasten des Kernels jetzt dort ab (`kb_pump`). (5) FINDFIRST ohne Treffer
  gab 02h statt 12h (FreeDOS fatdir.c, MS-DOS) – INSTALL hielt das für
  einen Lesefehler. (6) INT 21h 36h über den Redirector meldete die
  Sektor- statt der Clusterzahl; INSTALL wählt die Diskettenaufteilung
  aus INSDSK23.RI nach genau diesem Wert (1,2 MB = 2371 Cluster) und
  verlangte sonst eine Datei der 360-KB-Aufteilung. Jetzt `fat_geom`
  (fat.c) mit echter Clustergröße/-zahl. In QEMU geprüft (alle drei
  Disketten, Geräteeinstellung, Schriften, LW startet; DOOM 1.9 Timedemo
  und Digger mit Tasten danach unverändert, keine verirrten Tasten in
  CMD) und in 86Box (386DX/40, 4 MB, 5,25"-Laufwerk A:): Übertragung aller
  drei Disketten mit Wechsel. Lehre: Programme der Zeit prüfen genaue
  Werte (Clusterzahl, Fehlercode 12h) und lesen BIOS-Daten direkt – die
  FreeDOS-Quellen (/home/user/fdos) und MS-DOS 4.0 als Nachschlagewerk
  zuerst ansehen (Hinweis des Nutzers). 86Box-Monitor liest Befehle nur
  von einem Terminal: `script -qfc` um 86Box (run86t.sh).

- **Prozessor in der Box** (vom Nutzer gemeldet, 20.11.2026: MSD nannte
  auf dem P3B-F „80386“): v86.c POPFD warf das obere Flag-Wort weg – AC/ID
  ließen sich nie umschalten. Jetzt gehen AC (Bit 18) und ID (Bit 21) in
  die echten EFLAGS (der 386 hält AC bei 0, CR0.AM ist aus). Geprüft QEMU
  486/Pentium/Pentium II, 86Box P3B-F und 386DX/40; Einzelheiten in
  `docs/BOX-BIOS.md`. CheckIt bringt 86Box auf dem Mac (ARM64-Dynarec,
  „alloc_reg … version“) zum Absturz – Fehler in 86Box, in Build 11050
  behoben (vom Nutzer bestätigt).

- **MS-DOS in der DOS-Box** (Wunsch des Nutzers, 19.11.2026, wie „OS/2
  für Windows“; Vorschlag des Nutzers: ein Werkzeug, mit dem man sich sein
  Abbild selbst „backt“): `MKDOSIMG Quelle: [Werkzeuge] [/N:NAME.IMG]`
  (apps/task_mkdosimg.c, nur Platte) -> `\DOS\MDOS\NAME.IMG` (seit
  20.11.2026 das kleinste Format 360/720/1.200/1.440 KB, in das die Dateien
  mit 32 KB Rand passen – Idee des Nutzers; auf 5.x hält die Box das Abbild
  im Speicher, hier spart es Platz und beide Linien legen gleiche Abbilder
  an; doscmp MS-DOS 5.0/6.22/PC DOS 2000: nur A: meldet 360 KB) + Werkzeuge
  und COMMAND.COM (COMSPEC – A: ist nach dem Start die AT-DOS-Diskette)
  in `\DOS\MDOS\NAME\`; Quelle Diskette oder Festplatte mit
  installiertem DOS (Wunsch des Nutzers), Werkzeuge ohne Angabe aus
  Quelle:\DOS (nicht auf einem Laufwerk mit ATDOS.SYS); eigener
  Startsektor `boot/mdosboot.asm` (bootcode.h `boot_md` mit BOOTMD,
  Protokoll DOS 4.0–6.22 nach MSBOOT/MSLOAD von MS-DOS 4.0); PC DOS
  gleich behandelt. `tools/doscmp.sh Diskette Name` (BIOSCMP direkt gegen
  Box, je Version) – geprüft MS-DOS 5.0/6.0/6.20/6.22, PC DOS 5.0/6.3/2000 (= 7.00 Rev. 1)
  (Startdisketten des Nutzers, nur zum Testen): DOS-Teil gleich; PC DOS ab
  6.30 4409h mit Bit 14 (BOXSHELL `a4409`); PC DOS 6.3/2000 meldete bei 6Ch „angelegt“
  als 1 – es löscht EXTOPEN_ON (SDA+2D6h) nach 112Eh nicht, der Redirector
  tut es jetzt (`ext_act`, in QEMU geprüft); DOSBOX.INI `DOS_IMAGE=` ([*], [PROG.EXE],
  [COMMAND.COM] für die Befehlszeile) -> kernel.c `load_mdos`, `box_same`
  (geparkte Box nur mit gleichem Abbild). BOXSHELL: DOS über INT 21h 30h
  BH an INT E0h 11h (BL), Umgebung selbst (MS-DOS gibt SHELL= keine),
  INT E0h 22h = Name des Abbilds. COMMAND.COM bekommt kein Verzeichnis als erstes Argument (vom Nutzer gemeldet: PROMPT/PATH fehlten unter MS-DOS 5 – mit Suchpfad erbt COMMAND.COM die Umgebung nicht, MS-DOS 4.0 INIT.ASM `CHKSRCHSPEC`), dazu `PROMPT=$P$G` (MS-DOS 5 nimmt sonst `$N$G`); in QEMU geprüft. COMMAND.COM kennt `/K` erst ab DOS 6.0 – bei DOS 5 startet BOXSHELL interaktiv ohne `/K X:\AUTOEXEC.BAT` (`nok`; sonst ging die Umgebung wieder verloren; in QEMU mit MS-DOS 5 und vorhandener AUTOEXEC.BAT geprüft). redir.c `ms_dos[t]`: `\` am Pfadende,
  REN mit Platzhaltern (`ren_wild`), FCB (sf_mode Bit 15 bleibt, sf_PID
  setzen), 6Ch-Aktion in CX des Aufrufers (SDA+264h/266h). v86.c
  `xms_snap`: CMOS, XMS 08h und 4309h-Tabelle gleich während eines
  Programms. Geprüft: QEMU (MKDOSIMG aus den Disketten und aus der ZIP-
  Platte des Nutzers, XCOPY/REN/FCB/BIOSCMP), 86Box 386DX/40 4 MB ohne
  Diskette (Abbild aus Plattenabbild über LOOP, Start, DIR, MEM); FreeDOS-Box
  per bioscmp.sh unverändert. MEM von MS-DOS zeigte XMS „Verwendet“
  negativ – erledigt (21.11.2026): MEM rechnet XMS gesamt aus der
  4309h-Tabelle minus oberem Speicher (wie bei EMM386), `xms_table` trägt
  die UMBs als belegten Block ein; geprüft QEMU, 86Box DX4-100
  (docs/BOX-BIOS.md). MS-DOS-Dateien des Nutzers nur
  zum Testen, nie ins Repository. Testfalle: NASM nimmt `\` am Ende eines
  Kommentars als Zeilenfortsetzung.

- **Word 5.5 (deutsch) in der DOS-Box** (Hinweis des Nutzers, 18.11.2026;
  Abbild nur zum Testen, nicht im Repository): SETUP meldete auf der
  Thesaurus-Diskette „MACROCNV.TXT nicht richtig einlesen“. SETUP sucht
  `A:\MACROCNV.???` und setzt die Suche nach mehreren eigenen Suchen und
  Kopien (C:\WORD) mit FINDNEXT fort. Der Redirector hielt das
  Verzeichnis einer Suche nur in 4 Plätzen je Box (reihum) – FINDNEXT
  lief danach in C:\WORD weiter und meldete MACROCNV.TXT auf A:. Jetzt
  wie DOS mit dem Zustand im DTA (21 Byte, gehören dem Redirector): eine
  Suche im selben Verzeichnis nimmt denselben Platz, ein neu belegter
  Platz bekommt eine neue Generation (Byte 16), eine alte Suche endet dann
  mit „keine weiteren Dateien“ statt Falsches zu liefern; der zuletzt
  gefundene Name (Erkennung von Löschen zwischen den Schritten) steht als
  Prüfsumme in Byte 17/18 statt in einer gemeinsamen Tabelle (`slast`
  entfällt). SETUP erkennt die Disketten an der Bezeichnung (SETUP_55,
  PRINT2_55 …) – die Box meldet sie richtig. In QEMU geprüft: alle 10
  Disketten mit Wechsel, Word startet; `DEL *.*` über 80 Dateien in der
  Box, DIR. Den Einfrierer unter 5.x (Kompatibilitätsbox, Druckerdiskette
  2) betrifft das nicht – eigene Ursache, siehe 5.x.

- DOOM-Nachbau „v2.02, Built Oct 9 1999“ erledigt (23.11.2026, Nutzer:
  „wenn die Hänger die Box kompatibler machen“): es ist Boom 2.02 (DJGPP,
  go32-Stub, Allegro; aus archive.org „doom-source-ports-dosbox“, nur zum
  Testen, nicht im Repository – Test /tmp/claude-0/boom/q/run.sh). Drei
  Funde: (1) Hänger in I_Init: Allegro setzt die Tastatur-LEDs direkt
  (EDh an 60h) und wartet per 64h Bit 0 auf FAh – v86.c `kb_out`
  bildet den Controller nach (Antworten FAh/EEh/AA/AB 83, 64h-Befehle
  20h/AAh/ABh/C0h/D0h, Datenbyte zu 60h/D1h–D4h; `kbr`/`kbc` je Box,
  64h Bit 0 solange eine Antwort aussteht), an die echte Tastatur geht
  nichts. (2) Danach Kernel-Panik #GP beim Rücksprung aus einer DPMI-
  Falle: Boom gab per 0001h den Selektor in DS frei – dp_int setzt nach
  jedem INT 31h ES/DS/FS/GS mit nicht mehr belegtem LDT-Selektor auf 0
  wie CWSDPMI. (3) Boom endet nach -timedemo mit exit(-1) = 255, CMD
  fragte „Stapelverarbeitung abbrechen“: task.ab/child_ab (Wort mit
  rc/child_rc, `RCAB`/`CRCAB` – erstes Codesegment war 8 Byte zu voll),
  FAPI_QCHILDRC mit BX = 1 liefert Bit 8 = vom System abgebrochen, CMD
  fragt nur dann (Stub: INT 21h 4Dh AH 1/2). Geprüft: QEMU (Boom
  Timedemo und Spiel, Strg+C bei SLEEP fragt weiter, DOOM 1.9 Timedemo,
  Sam & Max mit DOS/4GW 2.01a) und 86Box P3B-F (Boom 192 fps, DOOM 1.9).
  DOS/4GW 2.01a (Upload des Nutzers, nur zum Testen) lädt DOOM nur aus
  der LE-Datei ohne gebundenen 1.95 (Teil ab dem MZ-Stub bei 25214h).

## Netzwerkkarte in der Box (VNE2000.SYS, 6.7 – vorgezogen in 6.6, 18.12.2026)

Wunsch des Nutzers: DOS-Programme mit eigenem Netz sollen in der Box
unverändert laufen – MS Network Client 3.0 mit NE2000.DOS, Packet
Driver, IPX/ODI. Der Nutzer hat die 6.6-Freigabe dafür zurückgehalten.

**Aufbau.** `VNE2000.SYS` (Box-Modul, `drivers/vne2000.c`, Diskette 5,
`tools/treiber.def` Klasse BOX, nach dem Kartentreiber laden) bildet den
DP8390 einer NE2000 nach, so weit ihn NE2000-Treiber benutzen (Seiten
0–2, Remote-DMA über den Datenport auch als REP INSW/OUTSW, Empfangsring,
Adressfilter, Reset, Adress-PROM; Verhalten wie die NE2000 von QEMU, nur
gelesen). Jede Box, die die Ports anspricht (Vorgabe 300h, IRQ 3;
Schalter `/P:` `/I:` `/N:` Karte des Kernels), bekommt eine eigene Karte
mit 16 KB Speicher und eigener MAC; zwei Boxen gleichzeitig. Die Rahmen
gehen über die neue Netz-Schnittstelle `DH_NETTAP` (43, `include/net.h`,
`struct net_tap`) an die echte Karte – welcher Kartentreiber, ist egal.
Ist ein Abnehmer angemeldet, verteilt der Kernel (`kernel/net.c`) nach
der Zieladresse: AT-DOS, die Boxen, Rundruf/Mehrfach an beide; Rahmen
zwischen AT-DOS und den Boxen reicht er direkt weiter, die Karte läuft
dafür mit `NC_PROMISC`. Wortzugriffe und INS/OUTS auf den Datenport
reicht der Monitor gebündelt an das Modul (`VDDF_WORDIO`, `VDD_INSB` ..
`VDD_OUTSW` in `include/vdd.h`). Wartet die Box in INT 16h 00h auf eine
Taste, kehrt der Monitor zurück, wenn das Modul einen IRQ zustellen will
(`svc_redo`) – sonst beantwortete der MS Client während der
Kennworteingabe kein ARP mehr. Box ohne `DEVICE=VNE2000.SYS` bleibt
unverändert.

**MS Network Client 3.0 in der Box** (Einrichtung): `DEVICE=IFSHLP.SYS`
in der CONFIG.SYS der Box (`\DOS\MDOS\CONFIG.SYS`), `EMS_MEMORY_LIMIT=0`
in der DOSBOX.INI (EMM386-Rahmen stört NEMM), NE2000 an 300h IRQ 3 in
PROTOCOL.INI; Start in der Box mit `NET INITIALIZE`, `NETBIND`,
`TCPTSR`, `TINYRFC`, `NMTSR`, `NET START` (ohne NET INITIALIZE scheitert
NDISHLP.SYS beim Laden durch NET START, ohne NETBIND/NMTSR fehlt
NetBIOS, Fehler 7361).

**Was dafür an der Box geändert wurde:**
- Kernel-Redirector (`kernel/redir.c` `fn_drive`): BOXSHELL hängt INT 2Fh
  11xxh ein und rief für jedes Laufwerk den Kernel; Laufwerke eines
  Redirectors in der Box (NET USE X:) bekamen „Datei nicht gefunden“.
  Jetzt nur noch AT-DOS-Laufwerke (Maske `BOX_DRIVES`), sonst weiter in
  der Kette – betraf auch echtes MS-DOS 6.22 in der Box. BOXSHELL hängt
  in `cds_sync` nur noch eigene CDS-Einträge aus (`mine`).
- ATDOSCM: das SDA liegt wie bei MS-DOS 5/6 bei DS:0320h
  (`atdoscm/entry.asm` DOSHDR): IFSHLP.SYS liest WFP_START, THISCDS usw.
  an festen Stellen und reichte sonst keine Dateiaufrufe weiter. Jede CDS
  trägt von Anfang an „X:\\“ wie bei MS-DOS. Pfade auf Laufwerken eines
  Redirectors (`RDR_PATH`) und UNC-Pfade gehen über INT 2Fh 11xxh an den
  Redirector (`atdoscm/rdr.c`, DS = Datensegment mit dem SDA); Öffnen
  ruft gleich 1116h wie MS-DOS `$OPEN`. Seek vom Ende (42h AL=2) fragt den
  Redirector nur bei Freigabe „keine“/„Lesen verweigern“ (MS-DOS 4.0
  HANDLE.ASM), sonst die Größe im SFT. 4A02h vergibt HMA (PROTMAN.DOS),
  11xxh ohne Redirector davor endet mit Fehler 1, Treiber-INIT bekommt
  einen PSP wie bei SYSINIT, `bint` ist wiedereintrittsfest (der
  Redirector ruft zurück).
- SFT-Eintrag 0 gehört AUX (seit 22.12.2026 wie bei MS-DOS 0–2 = AUX, CON, PRN). REDIR.EXE
  fängt Handle-Aufrufe in INT 21h selbst ab und hielt eine lokale Datei
  in SFT 0 für seine – `COPY X:DATEI C:` schrieb dann auf die Netzdatei.
- 5701h löscht wie MS-DOS `$FILE_TIMES` „unverändert“ (40h) und setzt
  „kein Datum beim Schließen“ (4000h).

**Geprüft** (QEMU mit RTL8139 am tap, Samba 4 als Server): Packet
Driver (NE2000.COM, mTCP DHCP/PING); MS-DOS 6.22 in der Box: NET
VIEW/USE, DIR, TYPE, COPY in beide Richtungen, Dateidatum stimmt;
eigener Box-Kern ATDOSCM: NET VIEW/USE/USE /DELETE, DIR, TYPE, COPY
X:→C:, X:→X:, C:→X:, MD/RD/DEL auf X:; Box ohne Modul unverändert.
86Box (Pflichtprüfung): `n386` (asus386, 386DX/40, 4 MB, ISA-NE2000 an
320h/IRQ 10 als echte Karte, IDE): eigener Box-Kern ATDOSCM mit MS
Client: NET USE X:, DIR, COPY X:→C:, TYPE, COPY C:→X: (Datei gleich),
dabei AT-DOS und Box gleichzeitig per Ping erreichbar. Falle: 86Box
filtert mit pcap auf die MAC-Adresse der Karte (`net_pcap.c`), Rahmen
an die Box-MAC kommen trotz Promiscuous-Modus nie an (Fehler 53) – für
den Test lokal den Filter auf `inbound` gestellt; echte Karten im
Promiscuous-Modus betrifft das nicht. Außerdem pcap nicht auf einem
tap ohne Besitzer (kein Träger), sondern auf einem veth-Paar.

**Datum 1982 (geklärt 22.12.2026):** zwei Dinge. (1) Der MS Client
rechnet das Tagesdatum falsch um, sobald seit 1980 mehr als 16.383 Tage
vergangen sind: ab 9.11.2024 schickt er dem Server beim Schließen ein
Datum, das 16.384 Tage zu früh liegt (22.12.2026 -> 12.2.1982; mit
Rechneruhr 7.11.2024 stimmt es). Echtes MS-DOS 6.22 in der Box schreibt
mit FreeCOM dieselben Daten; mit der COMMAND.COM von 6.22 überschreibt Samba
das falsche Datum mit der eigenen Uhr, vermutlich weil diese Shell anders schreibt
(kein Schreiben mit Länge 0). Nicht unser Fehler, keine Umgehung.
(2) COPY nach X: verlor auch das Datum der Quelle, unter MS-DOS nicht:
IFSHLP.SYS merkt sich über SFN in der SDA (28Ah, dazu JFN/PJFN
28Ch/28Eh), welche SFT-Einträge dem Redirector gehören. Dort stand immer
0, also gingen 5701h und andere Handle-Aufrufe am Client vorbei
(`atdoscm/rdr.c` `rdr_open`, behoben; auch die Ursache hinter „Eintrag 0
bleibt frei“ oben). Geprüft in QEMU mit Samba: COPY C:→X: mit
Quelldatum, X:→C:, X:→X:, 76-KB-Datei hin und zurück gleich.

**Offen:** IPX (NWLINK) noch nicht versucht.

## PIF-Dateien und PIFEDIT (6.8, 27.12.2026, Wunsch des Nutzers)

Bis dahin gab es für DOS-Programme nur `DOSBOX.INI`. Seitdem gelten auch
PIF-Dateien (Windows 3.x), je Start statt je Programmname, und der
PIF-Editor `PIFEDIT.EXE` (`apps/task_pifedit.c`, Diskette 7, Gruppe
„Verwaltung“) legt sie an. Eigener Code; Aufbau der Datei aus einer echten
PIF (Lotus 1-2-3 für Windows) und nachgelesen in `winevdm.c` von Wine.

**Datei** (`apps/pif.c`, `pif.h`, gemeinsam für PIFEDIT, CONHOST und CMD):
Kopf 171h Byte mit Prüfsumme (Byte 1 = Summe ab Byte 2), dahinter eine
Kette benannter Abschnitte: `MICROSOFT PIFEX`, `WINDOWS 386 3.0`,
`WINDOWS 286 3.0`. Texte in der OEM-Codepage. PIFEDIT ändert nur, was es
zeigt; Vorrang, Tasten, 286-Teil und fremde Abschnitte bleiben stehen. Was
nur AT-DOS kennt, steht in einem eigenen Abschnitt `AT-DOS BOX` als
Schlüssel der `DOSBOX.INI`, durch Leerzeichen getrennt. Windows
überspringt Abschnitte, die es nicht kennt (nach dem Format, nicht unter
Windows nachgeprüft).

**Weg zur Box**: die Umgebungsvariable `BOXINI=` des Aufrufers trägt
Schlüssel der `DOSBOX.INI`, durch Leerzeichen getrennt, und gilt vor `[*]`
und `[NAME.EXT]`. Der Kernel liest daraus, was beim Anlegen der Box gilt
(`box_envini` in `kernel/boxld.c`: `DOS_KERNEL`, `EMS_…`, `RMSIZE`),
BOXSHELL den Rest über INT E0h AH = 32h. Eine geparkte Box wird nur
weiterbenutzt, wenn Kern und Speicher passen (`box_same`, `box_rm[]`), und
bekommt die Umgebung des Aufrufers. `SET BOXINI=XMS_MEMORY_LIMIT=1024` geht
auch von Hand in CMD. Neu ist dabei `RMSIZE=` je Programm (256 bis zum
Wert der CONFIG.SYS), auch in der `DOSBOX.INI`.

**DOS-Kern** (Wunsch des Nutzers, 27.12.2026: „Unser Kern ist Standard oder
manuell“): Kombinationsfeld mit Eingabe. Vorgewählt ist `ATDOSCM.SYS
(Standard)`; dann steht nichts in der PIF, und die `DOSBOX.INI` gilt. Nennt
die unter `[*]` einen anderen Kern, zeigt das Feld diesen als Standard, und
`ATDOSCM.SYS` steht einzeln in der Liste. Angeboten wird, was in `\DOS\MDOS`
wirklich liegt (`*.IMG` und `ATDOSCM.SYS`). Von Hand geht jeder Name auf
.SYS oder .IMG; fehlt die Datei, fragt PIFEDIT nach (zur Laufzeit nimmt die
Box dann FreeDOS). Alt+Pfeil klappt seitdem auch bei Feldern mit Eingabe die
Liste auf (`gui/edit.c`). QEMU: Auswahl, Eingabe, Speichern und Start mit
beiden Kernen, auch bei anderem Standard in der `DOSBOX.INI`.

**Start**: eine PIF startet wie ein Programm, aus PROGMAN, WINFILE,
„Ausführen“, Win16-Programmen (alle über CONHOST) und in CMD, dort auch
ohne Endung (nach .COM, .EXE, .CMD und .BAT). CONHOST nimmt wie
Windows für `X.EXE` von selbst `X.PIF` daneben oder in `\DOS`, sonst
`\DOS\_DEFAULT.PIF` (daraus ohne Titel und Parameter); CMD tut das
nicht. Parameter „?“ fragt im Fenster nach, CMD startet dann ohne.
Angegebene Parameter gehen vor. „Fenster beim Beenden schließen“ aus:
das Programm läuft unter `CMD /C … & PAUSE`. Ein Programm ohne Pfad, das
neben der PIF liegt, wird dort gefunden (`pif_home`).

**Nicht ausgewertet** (bleibt in der Datei): KB benötigt, Vorrang,
Hintergrund/Exklusiv, reservierte Tasten, Tastenkombination (dafür die in
PROGMAN), Bildschirmports.

**Geprüft** (Programm, das Parameter, Verzeichnis, KB, XMS, EMS und
DOS-Version anzeigt): QEMU mit 4, 8 und 16 MB, 86Box 386DX/40 mit 4 MB am
AHA-154xC (CMD und Fenster). Werte je Start richtig, auch mit
`DOS_KERNEL=FREEDOS.IMG` dazwischen, danach wieder die Vorgaben; die
Lotus-PIF nach dem Speichern bis auf Füllzeichen und Geändertes gleich.
Win16-Reihe RUNALL 0 ungeklärt. Nicht geprüft: eine mit PIFEDIT
gespeicherte Datei unter echtem Windows 3.1.

## INT 21h aus dem Protected Mode: Borland Pascal 7, Borland C++ (6.8, 25.12.2026)

DPMI 0.9 regelt nur INT 31h. DOS/4GW, CWSDPMI und DOS/16M übersetzen
ihre DOS-Aufrufe selbst (0300h) und liefen deshalb immer. Borlands
DPMI-Programme (BP.EXE, BPC.EXE, BC.EXE, BCC.EXE, TLINK, dazu alles, was
BPC mit `/CP` übersetzt) rufen dagegen INT 21h direkt mit Selektoren in
DS:DX und verlassen sich wie unter Windows auf den Wirt. Bis 6.7 kam
beim DOS ein Selektor als Segment an, das Öffnen der ersten Datei schlug
fehl.

- `kernel/dosx.c` (KTEXT6) übersetzt: `dosx_in` vor dem Wechsel in den
  Real Mode (aus `dp_reflect`), `dosx_out` nach der Rückkehr (`dp_back`).
  Daten laufen über 4 KB hinter dem Real-Mode-Stapel im Wirtsspeicher
  (1687h meldet dafür mehr Paragraphen in SI), Lesen und Schreiben
  (3Fh/40h) in Stücken, unter 1 MB ohne Umweg. Umgesetzt sind Namen,
  Suchen (4Eh/4Fh mit eigener DTA je Programm), Vektoren (25h/35h =
  PM-Vektoren), Speicher (48h–4Ah, Selektor statt Segment),
  4Bh mit Umgebung und Befehlszeile, 44h, 50h/51h/62h (PSP-Selektor), 5Ah–60h,
  65h, 6Ch, lange Namen (71h -> 7100h mit CF). Nicht umgesetzt: Suchen
  über FCBs (11h–13h).
- INT 31h läuft über den PM-Vektor: Borlands RTM.EXE hängt sich dort ein
  und reicht über den alten Vektor weiter; `dp_i31` beantwortet beide
  Wege. Ergebnisflags landen dann im IRET-Rahmen (`stub_fl`), aber nie bei
  Hardware-Interrupts (08h–0Fh, 1Ch, 70h–77h): dort stehen die Flags des
  unterbrochenen Programms. Die erste Fassung überschrieb sie, wenn der
  INT-8-Handler von DOS/4GW an den alten Vektor weiterreichte; Schleifen
  brachen vereinzelt zu früh ab (nur in 86Box aufgefallen: 3 MB
  beschreiben und vergleichen, danach neun Durchläufe fehlerfrei).
- 0002h gibt für dasselbe Segment immer denselben Selektor, auch wenn die
  CPU das Benutzt-Bit gesetzt hat (vorher bekam die PSP nach dem ersten
  Zugriff einen neuen, RTM fand seine Programme nicht mehr).
- INT 21h/4Ch beendet den Protected Mode der Box nur für das Programm, das
  ihn betreten hat; Kinder im selben Wirt (RTM -> BPC) enden allein.
- DPMI16-Programme sind NE-Dateien. `ne_dos` (neload.c) erkennt sie am
  Zielsystem 5 (Borland) oder, bei Zielsystem 1, am Import von RTM; siehe
  `docs/KERNEL.md` „Programmarten“.

Geprüft in QEMU (486, 16 MB) und 86Box (386DX/40, 4 MB, AHA-154xC): beide
Oberflächen (Datei öffnen, übersetzen, beenden), TPC, BPC `/CD` `/CP`
`/CW`, BCC `-ms` `-ml` `-W`, die übersetzten Programme rechnen richtig,
das Protected-Mode-Programm sieht 9 MB (4-MB-Rechner mit Auslagerung) bzw.
21 MB. Gegenprobe in QEMU: DOS/4GW 1.97 (Rechenprogramm, WCC386, WMAKE)
und Windows 3.11 im Standard-Modus laufen wie vorher. Aus der Oberfläche
starten diese Programme wie andere Textprogramme über CONHOST im Fenster
(`fx_kind` in gui/gsrv.c: NE mit Zielsystem 1 oder 5), Alt+Eingabe
schaltet auf Vollbild (BP.EXE, QEMU).

**Microsoft C/C++ 7.0 (27.12.2026):** CL, LINK, NMAKE und CodeView 4 sind
DPMI-Programme über DOSX32/DOSX16. Vorlage ist Microsofts „MS-DOS API
Extensions for DPMI Hosts 0.04“ (11.3.1991), sie beschreibt INT 21h aus dem
Protected Mode. Dazu kam:

- **Speicher (48h/49h/4Ah)** kommt wie dort beschrieben aus dem
  DPMI-Speicher oberhalb von 1 MB (`xm_new`, `xm_set`), erst bei Mangel vom
  DOS. 32-Bit-Programme nennen die Absätze in EBX; −1 fragt nach dem größten
  Block. 16-Bit-Programme bekommen über 64 KB einen Selektor je 64 KB und
  können nicht über die vorhandenen hinauswachsen. Vorher endete CVPACK mit
  „out of memory“.
- **Grenzen der Selektoren** für DOS-Blöcke sind genau statt aufgerundet, und
  das Ändern der Grenze behält Zugriffsrechte und Bitbreite.
- **4Bh** nimmt die Formen für 16 und 32 Bit; bei 32 Bit steht die
  Befehlszeile hinter einem Zeiger mit 32-Bit-Offset, der Umgebungszeiger
  zählt nicht.
- **DPMI-Programm startet DPMI-Programm** mit eigenem Wirtsspeicher
  (CL → LINK → CVPACK): Deskriptoren und Stand des Elternprogramms werden
  gesichert und danach zurückgelegt (`nst_push`/`nst_pop` in v86.c).

Geprüft in 86Box (486, 16 MB): Setup, C- und C++-Programme, `/Zi` mit
CodeView (Einzelschritt, durchlaufen, beenden). QEMU und 86Box
386DX/40 mit 4 MB: BPC, BPC `/CP`, BCC und DOS/4GW (beschreiben und
vergleichen, 0 Fehler). Falle: LINK 5.31 bricht unter **QEMU 8.2 ohne KVM**
manchmal ab („L1103“ oder #GP mit EIP FFFFFFF1h). Das ist der Sprungfehler
aus `docs/KERNEL.md` (16-Bit-Sprung über das Segmentende), kein Fehler der
Box; in 86Box nie.

Gut zu wissen:

- Die Box nimmt PATH aus der `AUTOEXEC.BAT`, nicht vom CMD davor. Für
  Borlands Compiler gehört das BIN-Verzeichnis dort hinein, sonst findet
  RTM `DPMIMEM.DLL` nicht.
- „Runtime error 200“ in älteren Pascal-Programmen kommt von der Unit CRT
  auf schnellen Rechnern, unter MS-DOS genauso.
- DOS/32A 9.1.2 brach mit #GP ab (LGDT im V86-Modus): es setzt IOPL auf 0
  und hält sich für Ring 0 ohne DPMI, wenn das haften bleibt. PUSHF meldet
  der Box jetzt immer IOPL 3 (`vflags`), wie EMM386 und wie die CPU mit
  VME. Nachgelesen in `detect.asm` von DOS/32A.
- AC und ID (EFLAGS Bit 18/21) nimmt POPFD der Box nur ab dem 486 an:
  86Box 5.3 merkt sie sich auch auf dem 386, DOS/4GW führte darauf CPUID
  aus (#UD).

### DPMI 1.0: reservierte Adressen (BCC32, TLINK32 von Borland C++ 4.52)

Die 32-Bit-Werkzeuge von Borland (32RTM.EXE, DPMI32VM.OVL) fragten im
Protected Mode CR0 ab (#GP) und verlangten danach „DPMI uncommitted memory
support“, also Adressen reservieren und Seiten einzeln zusagen.

- `priv0f` (dosx.c) beantwortet MOV CRn/DRn, CLTS, INVD und WBINVD in V86
  und PM gleich (feste Werte, Schreiben wirkt nicht).
- 1687h und 0400h melden DPMI 1.0; daran erkennt 32RTM die Aufrufe 0504h–
  0507h. `dpm31` (dosx.c, KTEXT6) hat jetzt alle Speicheraufrufe: 0501h–
  0503h wie bisher, neu 0504h (Block an Wunschadresse, zugesagt oder nur
  reserviert), 0505h (Größe ändern, auf Wunsch Selektoren nachziehen),
  0506h/0507h (Seitenattribute lesen/setzen), 050Ah, 050Bh und 0401h
  (Fähigkeiten). 0508h/0509h und 0210h–0213h kamen mit 6.9 dazu
  (nächster Abschnitt). Nicht umgesetzt aus 1.0: gemeinsamer Speicher
  (0Dxxh) und residente Dienste (0Cxxh) – sie melden 8001h.
- Nicht zugesagt heißt Seiteneintrag 0 (Zugriff gibt dem Programm Ausnahme
  14), zugesagt `PTE_LAZY`: Speicher kostet die Seite erst beim ersten
  Zugriff. Nur reservierte Seiten zählen nicht gegen `DPMI_MEMORY_LIMIT`
  (Zähler `DP_UNC` in der Zustandsseite der Box).

Geprüft in QEMU (486) und 86Box (386DX/40, 8 MB): BCC32 übersetzt, TLINK32
linkt (auf dem 386 rund zwei Minuten, fast alles für WINDOWS.H), das
Fensterprogramm läuft unter Win32s (`docs/WIN32S.md`); BCC
(16 Bit), DOS/4GW und DOS/32A rechnen richtig. Gegenprobe in QEMU: BPC
`/CD` `/CP` `/CW`, Borland C++ 3.1, WCC386 und Windows 3.11 im
Standard-Modus. Konsolenprogramme für DPMI32 (`-WX`) brauchen
`DPMI32.LIB` aus Borlands Power Pack, die 4.52 nicht mitbringt; normale
Win32-Konsolenprogramme laufen in der Box nicht („must be run under
Win32“), wie unter MS-DOS.

### DPMI 1.0: Ausnahmerahmen und Speicher einblenden (6.9, 28.12.2026)

- **Ausnahme-Handler 0210h–0213h** (`dpx_vec` in dosx.c, `dp_exc` in
  v86.c): der Handler bekommt unter dem Rahmen von 0.9 den erweiterten mit
  allen Segmentregistern, CR2 und Seiteneintrag und darf über einen der
  beiden zurückkehren. 0213h fängt auch Ausnahmen im Real Mode (0–6; INT 3
  und INTO kommen in V86 als #GP und werden umgesetzt), 0–5 und 7
  lassen sich an den alten Handler weiterreichen. Wer nur 0202h/0203h
  benutzt, sieht genau den Rahmen von vorher: der erweiterte entsteht erst
  nach dem ersten 0212h/0213h.
- **0509h** blendet DOS-Speicher der eigenen Box (unter A0000h) in einen
  Block von 0504h ein. Diese Seiten werden bis zum Programmende nicht
  ausgelagert.
- **0508h** blendet Gerätespeicher ein, ab dem 486 ohne Cache. Erlaubt sind
  nur Adressen über dem RAM und unter FEC00000h, die nach dem PCI-Bus keinem
  Platten-, Netz-, Brücken-, System- oder USB-Gerät gehören (`dev_ok`), nie
  Speicher des Systems oder anderer Boxen; sonst 8003h. Das VGA-Fenster
  A0000h–BFFFFh lehnen wir ebenfalls ab, obwohl die Spezifikation es
  zulässt: die Box bildet es nach, der direkte Weg dorthin bleibt offen.
  Ist die Box mit SVGA-Grafik hinten, wartet ein Zugriff, bis sie wieder
  vorn ist.
- 0401h meldet die neuen Fähigkeiten, 0506h eingeblendete Seiten als Art 2,
  0507h und 0502h lösen sie, ohne den fremden Speicher freizugeben.

Prüfprogramm `tests/box/dpmi10.asm` (`DPMI10`, `DPMI10 3` für 32 Bit,
`DPMI10 5` vergleicht den Bildspeicher im Grafikmodus und füllt ihn, bis
eine Taste kommt). Geprüft in QEMU (Grafikkarten Standard und Cirrus, dazu DOS/4GW,
DOS/32A, PMODE/W, Watcom, Setup von Windows 3.11, Borland Pascal) und in
86Box: 386DX/40 mit 4 MB (`DPMI10`, DOS/4GW, Borland Pascal) und P3B-F mit
S3 Trio3D/2X (`DPMI10 5` samt Sitzungswechsel). Manche Karten (S3) zeigen
den linearen Bildspeicher nur im Grafikmodus.

### DOSXNT: bestimmte Deskriptoren (CL, NMAKE von Visual C++ 1.5)

CL.EXE, NMAKE.EXE und LINK von Visual C++ 1.5 laufen mit DOSXNT (Phar Lap
TNT) und brachen mit „Phar Lap err 10093“ ab. DOSXNT will feste Selektoren
über 000Dh (bestimmten LDT-Deskriptor anlegen). `dp31` (v86.c) kennt den
Aufruf jetzt; wie DPMI 0.9 verlangt, vergibt `ldt_alloc` die ersten 16
Plätze nie von selbst (`LDT_RES`). Fehler: 8011h belegt, 8022h außerhalb.

Geprüft in QEMU (CL, NMAKE mit MFC-Projekten) und 86Box (386DX/40, 8 MB:
CL samt übersetztem Programm; DOS/4GW beschreibt und vergleicht 4 MB ohne
Fehler). Startet man CL aus dem CMD von AT-DOS, gehört
`CALL C:\MSVC\BIN\MSVCVARS.BAT` in die Stapeldatei. Steckt auch in 6.7.1.

**CodeView 4 (CV.EXE)** brachte den Kernel zu Fall (28.12.2026, `#GP bei
0008:05A4`): INT 21h 2Fh liefert den Selektor der DTA, wie das Programm ihn
gesetzt hat; CodeView hatte ihn inzwischen freigegeben, und das `POP ES` beim
Rücksprung ins Programm lief in die Schutzverletzung. Ein solches #GP
zwischen `.ps0` und `.ps1` (`exc_common`, `kernel/start.asm`) setzt jetzt 0
ins Register und wiederholt den Befehl. Das greift für jeden Weg, auch wenn
ein Programm einen geladenen Selektor unladbar macht. Geprüft in QEMU und in
86Box (386DX/40, 8 MB).

**INT 21h/51h und 62h im Protected Mode** gaben seit dem 27.12.2026 (auch
6.8 und 6.8.1) einen falschen PSP-Selektor: `DP_PSPSEL` stand fest auf
Platz 4, seit die ersten 16 Deskriptoren frei bleiben, liegt die PSP auf
Platz 19. Borlands RTM (BPC, BP, BCC) brach damit ab. `DP_PSPSEL` rechnet
jetzt mit `LDT_RES`; `DPMI10` prüft es mit.

## INS/OUTS im Protected Mode, FreeDOS-Programme (6.8, 27.12.2026)

Beim Durchprobieren der Programme von FreeDOS 1.4 in der Box fielen drei
auf, die dort nicht liefen:

- **Mirror Magic** (Allegro 3): #GP beim Start. Der Protected-Mode-Teil des
  Monitors (`dp_trap`) kannte IN und OUT, aber INS/OUTS (6Ch–6Fh) nicht.
  Allegro schreibt die Palette mit OUTSB nach 3C9h; vorn im Grafikmodus
  sind die VGA-Ports offen, solange sie gesperrt sind, brach das Programm
  ab. `vdd_psio` (vddbox.c, KTEXT6) bildet die Befehle jetzt nach: REP,
  Segmentvorsatz, 16/32-Bit-Daten und -Adressen nach dem Codesegment, DF,
  Grenze des Selektors, ausgelagerte Seiten. REP läuft in Stücken bis 1 KB
  je Falle, danach startet der Befehl neu wie nach einem Interrupt.
- INS/OUTS im V86-Modus (`vdd_sio`) gingen nur an Module; jetzt nehmen sie
  dieselben Wege wie IN/OUT (`v86_pio`: VGA hinten, CMOS-Kopie, PIC, PIT).
- **Links** (DJGPP): „can't create pipe“. DJGPP öffnet `/dev/null` über den
  Aufruf für lange Namen als `nul` klein; `dev_of` (atdoscm/file.c)
  erkannte Geräte dort nur großgeschrieben.
- **Bolitaire** stürzt weiter ab, das liegt am Paket: seine `config.txt`
  nennt `blue_angle_swirl.jpg`, die Datei heißt aber `BLUE_ANG.JPG`. Ohne
  lange Namen kürzt DOS den Namen, mit langen Namen gibt es die Datei nicht
  (so auch unter Windows 95). Abhilfe: `SET LFN=n` in der Box oder den Namen
  in der `config.txt` kürzen.

Prüfprogramm `tests/box/insout.asm` (V86, 16- und 32-Bit-DPMI). Geprüft in
QEMU und 86Box (386DX/40 mit 4 MB, P3B-F), dort auch Mirror Magic bis ins
Menü und Links (386DX/40).

## WordStar 7.0D (27.12.2026)

Läuft ohne Änderung: Einrichten mit WSSETUP, Schreiben mit Umlauten,
Blockbefehle, Speichern, Seitenvorschau in Grafik und Druck (PostScript,
Ausgabe mit Ghostscript geprüft). Die Box bietet 605 KB, WordStar belegt
378 KB und nutzt EMS. QEMU; in 86Box (386DX/40, 4 MB) Start, Schreiben,
Vorschau und Speichern, dazu eine Originaldiskette mit 360 KB im
1,2-MB-Laufwerk fehlerfrei gelesen. QEMU liest solche Abbilder in AT-DOS
nicht (es bildet den Doppelschritt nicht nach), dort Abbilder mit 1,44 MB
nehmen.

## ReelMagic, Mischbild über einer Box (6.8, 27.12.2026)

Spiele für die MPEG-Karte ReelMagic laufen mit dem Zusatzpaket `rmagic/`.
Dafür zeigt eine andere Sitzung das Bild der Box samt Film (`VW_OVER`,
`VW_GFX`): Die Box läuft hinten weiter und behält Tasten, Maus und Ton –
`docs/REELMAGIC.md`.

## Grafik im Fenster (6.10, 01.01.2027)

Entschieden am 31.12.2026: DOS-Programme in Modus 13h (320×200, 256 Farben) und
CGA (Modus 4, 5, 6) laufen im Fenster von CONHOST, alles andere (EGA, VGA mit 16
Farben, Mode X, SVGA, 40-Spalten-Text) schaltet wie bisher ins Vollbild.
Alt+Eingabe wechselt jederzeit hin und zurück.

**Kernel** (`kernel/boxvga.c`, KTEXT6, nur mit der Box geladen). Grundlage ist
die virtuelle VGA, Stufe 2: hinten rechnet die Box auf einem Schatten im Puffer
der Sitzung, ihre Portzugriffe gehen an eine Registerkopie. Neu:

- `vga_int10` stellt die Modi ohne die Karte ein, wenn die Box im Fenster
  läuft: Registersatz, leerer Schatten, BIOS-Datenbereich, Farbtabelle wie das
  BIOS (gerechnet statt als Tabelle; in QEMU Byte für Byte gleich).
- Zeichen, Punkte, Rollen und die CGA-Palette (INT 10h 06h, 07h, 09h–0Eh, 13h)
  macht `gfx_int10` selbst. Das Video-BIOS der Karte taugt dafür nicht:
  SeaVGABIOS merkt sich den Modus in eigenen Variablen und hielt den Schirm
  weiter für Text. 08h (Zeichen lesen) meldet immer 0.
- 3DAh meldet den Strahlrücklauf hinten 70-mal je Sekunde (aus dem 100-Hz-
  Takt). Vorher kippte das Bit bei jeder Abfrage, ein Spiel, das darauf wartet,
  wäre viel zu schnell gelaufen.
- Ton und Takt laufen weiter, solange das Fenster den Fokus hat.
- `VW_GSTAT`: Art des Bildes, Zähler für Register und Farben und die seit dem
  letzten Mal beschriebenen Seiten (4 KB) aus den Dirty-Bits der Seitentabelle.
  Die Box merkt davon nichts, ohne Fenster kostet es gar nichts.
- `VW_GMOUSE`: Maus als Stelle im Bild (640 × 200 wie INT 33h); Spielen, die
  den Bereich auf 320 Punkte setzen, halbiert VMOUSE.SYS die Spalte.

**CONHOST** liest nur die geänderten Seiten (`VW_GFX`), vergleicht zeilenweise
und lässt den Streifen zwischen erster und letzter geänderter Zeile zeichnen,
immer doppelt so groß (640 × 400). Startadresse und Zeilenlänge aus dem CRTC
gelten. Dafür kann die Oberfläche seit 6.10 Bilder mit eigener Farbtabelle
strecken (`GuiVideoOpenPal`, `GuiVideoDraw`, `docs/GUI-REFERENZ.md`); bei 16 und
256 Farben nimmt sie je Farbe die nächste vorhandene. Der Takt richtet sich
nach dem Zeichnen (30 bis 400 ms), damit dem Spiel mindestens die halbe Zeit
bleibt; ein Standbild wird 10- bis 20-mal je Sekunde geprüft. Speicher: 85 KB,
solange Grafik läuft; reicht er nicht, bleibt es beim Vollbild.

**Grenzen**: Spiele, die nur die rohe Mausbewegung auswerten, stoßen am
Fensterrand an (die Maus wird nicht gefangen), dafür Alt+Eingabe. Geteilter
Bildschirm (CRTC 18h) und die Farbmaske 3C6h sind nicht nachgebildet. Port
3D8h/3D9h wirkt wie auf jeder VGA nicht. Manche Spiele fragen erst einen
anderen Modus ab (DIGGER /C stellt zuerst 12h ein): sie landen im Vollbild und
laufen nach Alt+Eingabe im Fenster.

**Geprüft** mit `tests/durchsicht/box/gwin.sh` (Prüfprogramm `gwin.asm`) und Digger:
QEMU mit 16, 256 und 65.536 Farben, zwei Fenster mit Grafik zugleich, Minimieren,
Schließen, Vollbild hin und zurück. 86Box: 386DX/40 mit 4 MB und ET4000AX (16
Farben; laufender Balken 60 Bilder je Sekunde im Programm, jedes Bild ganz neu
39), P3B-F mit Trio3D/2X (65.536 Farben, 70 Bilder je Sekunde = Strahlrücklauf).
Ton dazu (`box/gton.asm`, Testlauf am 01.01.2027, 86Box mit SB16 und AWE32): Auf dem
P3B-F spielt er im Fenster und im Vollbild ohne Lücke, auf dem 386DX/40 (4 MB, 44
Bilder je Sekunde im Fenster) knackt er nur in den ersten Sekunden nach dem Öffnen.
Unter Last (rechnendes Programm und XCOPY daneben) geht kein Interrupt verloren, beim
Kopieren knackt es vereinzelt.
