<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Kernel: Aufbau und Verlauf

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- Zweites Kernel-Codesegment KCODE2 (Selektor 208h, vorher 1E8h bzw. 1C8h, `KCODE2_IDX` am Ende
  der GDT): selten gebrauchte, abgeschlossene Teile werden mit
  `wcc -nt=KTEXT2` übersetzt (build.sh `K2MODS`, heute `floppy`, `vgagfx`, `bus`, `pnp`, `mem`, `paging`, `fat`,
  `k2misc` – Echtzeituhr `rtc_stamp`/`rtc_set` und `rom_str` für MSD; erstes
  Segment damit 62,0 KB).
  Ihre Einsprünge sind `__far`; sie selbst erreichen Kernelhilfen des
  ersten Segments nur über Fern-Thunks (`kernel/k2thunk.c`, umgelenkt per
  `#define` in `kernel/k2.h` – k2.h als letztes Include!), Ports und
  CLI/STI inline. Gleiche Daten (DS). start.asm: Segmente KTEXT2/KTEXT2END
  in Gruppe CGROUP2 hinter CGROUP, DS = CS + beide Größen. build.sh setzt
  die Segmentwerte der Fernaufrufe fest auf KCODE (08h) bzw. KCODE2 ein
  (Kernel liegt immer bei 10000h) und bricht bei anderen Relokationen ab.
  Nahe Aufrufe aus KTEXT2 ins erste Segment fängt der Linker nicht immer
  ab – neue Hilfen immer über k2.h. Grafik aus vio.c steht in
  `kernel/vgagfx.c`, gemeinsame Sitzungsdaten in `kernel/vioint.h`.
  Drittes Codesegment KCODE3 (Selektor 258h, vorher 238h/218h, `KCODE3_IDX` = letzter
  GDT-Eintrag): `v86.c` (`redir.c` seit 18.11.2026 in KTEXT4; build.sh `K3MODS`, `-nt=KTEXT3`,
  Gruppe CGROUP3 hinter CGROUP2, DS = CS + alle drei Größen; start.asm
  ruft v86_exc/dpmi_trap/v86_tick über KCODE3). Vorher prüfen, dass ein
  verschobenes Modul nah nur eigene Funktionen ruft (dmpobj: „Self“-
  Fixups auf globale EXTDEFs). Stand danach: Code 65.463 + 13.823 +
  44.510 Byte – das erste Segment bleibt voll, KTEXT2 hat wieder ~50 KB
  frei (Ziel für Seltenes aus kernel.c), KTEXT3 ~20 KB für die Boxen.
  Stand vorher: Code 48 + 8 KB (vorher 56 KB in einem Segment).
  Seit 27.12.2026 liegen KTEXT3 und KTEXT6 (der Code der DOS-Box) nicht
  mehr in `ATDOS.SYS`, sondern in `\DOS\SYSTEM\BOXCODE.BIN`, geladen mit
  der ersten Box (`docs/BOXCODE-BEDARF.md` Abschnitt 11). Vorher:
  Seit 21.12.2026 lag KTEXT3 nur bei Bedarf im Speicher
  (`kernel/boxcode.c`, `docs/BOXCODE-BEDARF.md`): unter 16 MB mit
  Auslagerungsdatei nach dem Start in der Datei, geholt mit der ersten
  Box, 30 s nach der letzten wieder abgegeben. start.asm ruft seitdem
  nur noch `v86_exc` direkt über KCODE3, `dpmi_trap`/`v86_tick` über die
  Weichen `k3_trap`/`k3_tick` im ersten Segment; `tools/k3check.py`
  prüft beim Bauen alle Fernaufrufe nach KTEXT3. Der Gameport
  (`joy_fapi`, `joy_read`) steht dafür in `kernel/joy.c` (KTEXT5).
  Sechstes Codesegment KCODE6 (6.8, 25.12.2026, Selektor 370h,
  `KCODE6_IDX` = KCODE3_IDX + 11; build.sh `K6MODS`, `-nt=KTEXT6`,
  Gruppe CGROUP6 zwischen CGROUP3 und CGROUP4): `dem.c`, `redir.c`,
  `boxld.c`, `vddbox.c` – der übrige Box-Code, wird mit KTEXT3 zusammen
  abgegeben und geholt (`docs/BOXCODE-BEDARF.md` „Der übrige Box-Code“).
  Stand 6.8: 65.265 + 63.276 + 63.618 + 22.222 + 40.953 + 55.683 Byte
  (KTEXT, 2, 3, 6, 4, 5); KTEXT4 hat damit wieder 24 KB frei.
  Stand 27.12.2026: `rom_skip` und `sel40` liegen in `dosx.c` (KTEXT6),
  KTEXT3 ist dadurch 63.405 Byte groß und KTEXT2 braucht keine
  Auffüllung mehr. Das Kernelende (DGROUP samt 8 KB Reserve) darf die Marke
  79000h (`PRE_HI`) nicht überschreiten; seit der Box-Code eine eigene
  Datei ist, liegt es bei rund 400 statt 498 KB. Darüber bricht
  build.sh ab („Kernel endet bei …“). Neue Tabellen also per `kseg_alloc`
  oder in eine eigene Seite.
  Seit 27.12.2026 abends lässt build.sh das Auffüllen der Starttexte
  bis zur Seitengrenze weg, wenn es allein die Marke reißen würde (bis
  2 KB weniger werden nach dem Start frei).
  Viertes Codesegment KCODE4 (16.11.2026, Selektor 280h, `KCODE4_IDX` =
  KCODE3_IDX + 5 hinter LDTD, NGDT + 1; build.sh `K4MODS`, `-nt=KTEXT4`,
  Gruppe CGROUP4 hinter CGROUP3, DS = CS + alle vier Größen; Anlass:
  erstes Segment 65.502, KTEXT2 65.323 Byte nach DriveSpace schreibend).
  Darin `loop.c` und `vio.c` – vio.c bindet k2.h ein (Kernelhilfen über
  die Thunks, Ports/CLI inline; neu `kbd_flush` -> kf_kbd_flush), alle
  exportierten vio-Funktionen und `redraw` sind `__far` (kern.h,
  vioint.h); kernel.c/kbd.c rufen sie fern, vgagfx.c ruft redraw/
  vio_flush direkt statt über kf_redraw/kf_vio_flush. Geprüft mit
  dmpobj (globale EXTDEFs von loop.o/vio.o nur ferne Funktionen). Stand
  danach: Code 58.425 + 56.628 + 60.526 + 16.070 Byte, DGROUP 65.502
  (GDT-Eintrag + kcode4_size: 34 Byte frei!) – danach Platz in DGROUP
  (16.11.2026): der gemerkte Bildschirmtext einer beendeten Box (v86.c
  `cap`, 25 × 80 Worte für v86_replay) liegt in einer eigenen Seite
  (`cap_pg`, mem_alloc beim capture, frei nach dem Ausgeben; kein
  Speicher -> Text geht verloren), DGROUP 61.506 Byte (4 KB frei). In
  QEMU geprüft: HALLO und `command /c dir` aus CMD – Text steht danach
  da; nach fünf Läufen MEM gleich (kein Leck). Wer DGROUP misst: wdis
  zeigt je Objekt die BSS-Symbole mit Offsets (`wdis build/x.o`), die
  Map nur öffentliche. Weitere Kandidaten: v86.c `dp_mem` (1,5 KB),
  `sb_buf` (1 KB), `xh`/`dp_patch` (je 768 Byte). In QEMU geprüft: Start
  von Platte und Diskette, MODE CON LINES=50, START GRAFIK 12 mit Maus
  + Alt+Esc zurück, Box, EDIT, MEM, LOOP/DriveSpace schreibend (COMP
  gleich), SHUTDOWN, fsck sauber.
  Dabei gefunden (alter Fehler, seit der Auslagerungsdatei): beim Start
  von Platte meldete `MODE CON LINES=50` „kann die Grafikkarte nicht“.
  Der Startstapel (start.asm `kstack`, 1 KB, liegt im BSS direkt hinter
  `vga_ok` und den ROM-Zeichensatz-Zeigern) lief in `swap_boot` über
  (Pfad mit 261 Byte auf dem Stapel, darunter Anlegen der Datei über
  FAT und IDE.SYS) und löschte vga_ok. Gemessen über Port E9h (unbe-
  rührte Bytes am Stapelende): vorher 366 frei vor swap_boot, danach 0;
  jetzt bekommt swap_boot den Puffer `fi_canon` von kmain, Rest 218–
  284 Byte. Lehre: im Startpfad (kmain) keine großen Puffer auf den
  Stapel – der Startstapel bleibt der Stapel des Leerlaufs.
  Seit 21.12.2026 läuft kmain nicht mehr auf `kstack`, sondern auf der
  Seite des Stapelfensters (erste ganze Seite hinter DGROUP, 4 KB,
  start.asm `pm_entry`): bis zum ersten `task_jump` ist sie frei und 1:1
  abgebildet, `mem_init` fängt dahinter an; `kstack` bleibt nur für den
  Real-Mode-Teil von start.asm. Anlass: beim Start von der Setup-CD
  (ISO9660.IFS -> IDE.SYS -> ProcBlock -> IRQ) brauchte der Start
  ~1.050 Byte und überschrieb `boot_f5` & Co. – die Statuszeile zeigte
  „Notstart“, obwohl die CONFIG.SYS normal lief (sichtbar erst, als der
  USB-Commit die Lage im BSS verschob; `bios_pic` und die
  Zeichensatz-Zeiger traf es schon vorher). Gemessen in QEMU: 1.048 Byte
  benutzt, 3 KB frei.
  6.0, vor FAT32 (in QEMU geprüft: Start von C:, XCOPY \DOS, CHKDSK /F,
  SHUTDOWN, fsck sauber, Kopien gleich): `fat.c` (14 KB) nach KTEXT2 –
  `struct ifs_driver` hat `__far`-Funktionszeiger, fat_*/mod_*/pre_*
  und die IFS-Einsprünge (ifs_*, vol_move/present/reset) sind `__far`,
  blk_read/blk_read_n/blk_write/blk_media/blk_nomedia/blk_invalidate/
  kseg_alloc über Thunks (k2.h). Danach Code 51.258 + 34.408 + 51.526,
  DGROUP 65.176 (die Fernzeiger der drei Treibertabellen kosten 102 Byte).

- Absturzprotokoll (Wunsch des Nutzers, 23.11.2026): `panic()` legt
  Meldung, Version, Task und das Ende des DMESG-Rings bei physisch
  `PN_LIN` 120000h ab („ATPN“, Länge, Summe; hinter der Bitmap, die bei
  über 256 MB ab 1 MB liegt), schreibt es mit `pn_disk` (kernel/panic.c,
  KTEXT4) direkt über den Treiber nach `\DOS\SYSTEM\PANIC.DAT` und
  wartet auf eine Taste -> Warmstart. `PANIC.DAT` (4 KB, SH) legt
  `pd_prepare` bei jedem Start an: Kennung „ATPNDAT1“ + Zeit in Sektor 0,
  Sektoren über ifs_bmap (bis 4 Bereiche), Datei bleibt zu (CHKDSK/DEFRAG
  frei); in der Panik nur, wenn die Kennung noch dort steht und niemand
  im Treiber steckt (`kf_pn_io`, current = -1, EOI, Interrupts an – der
  Treiber wartet in der HLT-Schleife). Beim Start: `pn_check` gleich nach
  mem_init (Seite per mem_take bis pn_boot), sonst PANIC.DAT; `pn_boot`
  hängt an `PANIC.LOG` an (ab 32 KB neu), erste Zeile unter den
  Startmeldungen. Gemessen: SeaBIOS löscht 7000h–FFFFh, lässt den
  erweiterten Speicher stehen; das AMI-BIOS des 386 in 86Box löscht beim
  Warmstart (trotz 1234h) allen Speicher – daher der Plattenweg. Geprüft:
  QEMU (RAM und Platte allein), 86Box 386DX/40 mit AHA-154x (Platte),
  fsck sauber. Dabei behoben (älter): nach einem unsauberen Ende konnte
  AUTOCHECK C: nicht sperren (Auslagerungsdatei offen), merkte die
  Prüfung für den nächsten Start vor – und dort war die Datei wieder
  offen. Jetzt bleiben Auslagerungsdatei und LOOP= zu, wenn das Start-
  laufwerk nicht sauber war oder AUTOCHK.LST eine Prüfung nennt
  (`conv_pending` 2). Auch auf `6.3` und `5.x` (dort `chk_pending`,
  23.11.2026, in QEMU geprüft).
  Seit 02.01.2027 läuft `pn_boot` gleich nach der Suche des Startlaufwerks
  und damit vor den USB-Sticks. Vorher gab es für eine Panik beim Einhängen
  eines Sticks noch kein `PANIC.DAT`, es blieb nur der Speicher, und in
  VMware Fusion kam danach kein `PANIC.LOG`. QEMU, erzwungene Panik an
  dieser Stelle: mit gelöschtem Speicher alt kein Protokoll, neu ja; nach
  einem Warmstart beide. Eine Panik noch in der CONFIG.SYS (Treiber) hat
  weiter nur den Weg über den Speicher.

- PROCFS (Vorschlag von mir als Hilfe bei der Fehlersuche, vom Nutzer
  gewünscht, 23.11.2026): `kernel/procfs.c` (seit 25.11.2026 Segment
  PTEXT vorn im Start-Segment – ohne `SET PROCFS=` gibt kinit_done es mit
  frei, sonst bleibt KCODEI dafür; Texte `MK_FP(KCODEI, …)`) – `struct
  ifs_driver pfs_driver`, Laufwerk nach Wahl (Blockgerät DRV_UFS ohne Blöcke,
  wie NET USE), `procfs_boot` nach pn_boot in kmain (5 Byte im ersten
  Segment), ab Werk aus (Wunsch des Nutzers), nur mit `SET PROCFS=X:` in der
  CONFIG.SYS (Systemumgebung). Jede
  Datei entsteht beim Öffnen in einem 24-KB-Kernelsegment (erst beim
  ersten Öffnen), Lesen eines anderen Handles erzeugt sie neu. Mini-
  printf `pf` (Teilen über DIV 32/16, kein __U4D). Texte im Codesegment
  über `__based(__segname("_CODE"))` (CS-relativ, KCODE4 lesbar) – mit
  `__segname("KTEXT4")` legte Watcom ein FAR_DATA-Segment hinter DGROUP
  an (build.sh brach ab); Fernzeiger auf solche Texte: `MK_FP(KCODE4,
  (unsigned)p)`. Tabellen direkt (kernel.c: static weg bei klock,
  dl_owner, xg_*, kseg_own, env_sel, kstack, bc_*, files; struct ofile
  und struct drvslot jetzt in task.h, NXG/KSTACK in kern.h), Box-Werte
  über `v86_pfs` (v86.c, Zahlen). Lehre: ein IFS-Treiber setzt
  `f->drive` in open selbst (sonst liest ifs_read ein anderes
  Laufwerk). Erstes Codesegment 65.452, DGROUP 63.152. Geprüft QEMU
  (alle Dateien, DIR/TYPE/COPY/FIND, aus der Box, Schreiben abgewiesen)
  und 86Box 386DX/40.
  Ausbau nach Linux (Wunsch des Nutzers, 23.12.2026, 6.7; Dateien in
  `docs/FUNKTIONEN.md`): kein 24-KB-Puffer mehr. Die Funktionen `g_*`
  schreiben den ganzen Text, `ch()` behält davon nur das Fenster von
  3,5 KB ab der Leseposition (`K->win`), `full()` bricht lange Listen
  dahinter ab; DMESG kommt direkt aus dem Ring. Puffer und Zähler liegen
  zusammen in einer Seite (`struct kst` in kern.h, Selektor `kst_sel`,
  angelegt von `procfs_boot`). Gezählt wird nur bei `kst_sel` != 0:
  IRQs in start.asm (`ICNT`), Takte in `stat_tick` (KTEXT5, Ring 3,
  Kernel, Leerlauf über `idle_ip`, Box), Taskwechsel in `sched_in`,
  Plattenaufträge in `drv_request` (`pf_disk`), alle 500 Takte
  `pf_load_` (Last wie Linux, Festkomma mit 11 Bit, ohne
  32-Bit-Multiplikation). Ohne PROCFS bleibt davon je ein Vergleich, PTEXT
  wird wie bisher frei. RAM mit PROCFS: ~18 KB Code + 4 KB statt vorher
  7 + 24 KB. Verzeichnisse als Knoten (`find`: `N_ROOT`, `N_PID`,
  `N_NET`), Größe 0 wie Linux. Lehren: `static const char KS a[], b[]` –
  `__based` gilt nur für den ersten Namen; `__based`-Zeiger als Parameter
  oder in `?:` lesen aus DS, daher `CSP(x)`; neue Texte über `W(i)`, weil
  DGROUP 61.440 Byte nicht überschreiten darf. Geprüft QEMU (2–16 MB, IDE,
  RTL8139 mit WGET, DOS-Box, GUI mit Auslagerung, Last mit BUSY, EDIT,
  LESS, `C:\PROC`, ohne PROCFS) und 86Box (386DX/40 4 MB mit AHA-154xC,
  P3B-F).
  Fund über INTERRUPTS: `bc_wb` (Cache-Rückschreiben) schickte beim Start
  jeden Sektor einzeln, die 8-MB-Auslagerungsdatei entstand so in 16.384
  Aufträgen. Kann der Treiber mehrere Sektoren (`DRV_CNT_WMULTI`), gehen
  benachbarte eines 2-KB-Blocks jetzt zusammen (4.126 Aufträge; 386DX/40
  mit AHA-154xC in 86Box: 15.436 -> 4.254 Interrupts, Start etwa 2,5 s
  kürzer); nach einem Fehler wieder einzeln. Mit eigener Ablage des Tasks (`WBUF`, 512
  Byte) blieb es beim einzelnen Sektor; seit 24.12.2026 sammelt `bc_gather`
  (cdra.c) auch dort bis zu 16 Sektoren (`docs/OPTIMIERUNG.md` „Kopieren
  von CD“).
  DGROUP war bis auf 4 Byte voll (61.436 von 61.440, lokale Bauten
  brachen ab): PROCFS-Texte liegen jetzt im Code, und die CMOS-Kopie der
  Boxen (`cmos_sel` in v86.c, 1.152 Byte) ist ein eigenes Segment, das
  erst entsteht, wenn eine Box Port 71h beschreibt. Danach 60.144 Byte,
  1.296 frei. Geprüft QEMU und 86Box 386DX/40 (Schreiben und Rücklesen
  aus der Box, CHKDSK).
  Dritter Ausbau (Wunsch des Nutzers, 27.12.2026, 6.8: so viel wie möglich
  aus Linux): Der Code steht nicht mehr in `ATDOS.SYS`. build.sh schneidet
  CGROUPP (PTEXT: `procfs.c` Verteiler, Speicher, Prozesse; `procsys.c`
  Hardware, System, Netz; gemeinsam `procfs.h`) aus dem Abbild und schreibt
  `PROCFS.BIN` (Kopf `ATPF`, Kennung `k3_id` wie BOXCODE.BIN, Größe).
  `pfs_load` in cfgboot.c lädt sie nur mit `SET PROCFS=` unter dem Selektor
  `KPROCFS` (440h); fehlt sie oder passt die Kennung nicht, sagt der Start
  das, und es geht ohne PROCFS weiter. KCODEI wird damit immer ganz frei.
  Die Dateien stehen in einer Tabelle (`ents[]`: Name, Verzeichnis,
  Unterverzeichnis, Funktion) – Neues ist eine Zeile und eine Funktion.
  Texte im Code mit `KS`, Ausgabe `PF`/`P0`. Die Zähler (`struct kst`) sind
  zwei Seiten groß. Die Tabellen von Semaphoren, gemeinsamen Segmenten,
  Queues und Pipes beschreibt `kernel/ipctab.h`. Die Größe der PCI-Bereiche
  misst `bar_size` (bus.c) einmal beim Start, bei abgeschalteter
  Dekodierung, Host-Brücken ausgenommen. Netz-Bytes zählt net.c.
  Netz seit 6.10 (01.01.2027): TCPIP.SYS zählt mit `CNT(NST_*)` in `nst[]`
  (`NET_STATS`), das Innere einer Verbindung liefert `NET_TCPINFO`. Die
  Aufträge der Netzlaufwerke zählt `ufs_stat` in `struct kufs` (kern.h, nur mit
  PROCFS); Dialekt, Signatur und neu aufgebaute Verbindungen meldet der Dienst
  in `shortn` seiner Antwort (`UFSI_*`). Geprüft in QEMU (1 % Verlust,
  Verschlüsselung, Abbruch, ohne Netz) und 86Box (P3B-F, RTL8139).
  Abgleich mit Linux (6.10, 01.01.2027): Zähler je Task in `kst.io[]` (`struct
  kpio`, 32 Byte je Platz): `pf_io` nach DosRead/DosWrite in `fapi_dispatch`,
  `pf_ctxt` beim Taskwechsel (freiwillig = er wartet, sonst verdrängt),
  `pf_disk` für die Sektoren, `pf_born` setzt sie zurück. Alle vier liegen in
  PROCFS.BIN und werden nur mit `kst_sel` gerufen. `struct kst` ist damit drei
  Seiten groß. Geprüft in QEMU (4, 16, 64 MB, ohne Netz, Oberfläche) und 86Box
  (386DX/40 4 MB NE2000, P3B-F RTL8139).
  Lehre: Strukturen auf dem Kernelstapel dürfen als KDATA:Offset an
  `net_fapi`, `dev_ioctl` und `of_list` gehen (SS = DS).
  Geprüft QEMU (2, 4, 8, 16, 32 MB, IDE, RTL8139, USB, DOS-Box, GUI,
  `C:\PROC`, PROCFS.BIN fehlt oder ist falsch, Start von Diskette) und
  86Box (386DX/40 4 MB mit AHA-154xC, P3B-F mit Mystique und RTL8139).
- Protokoll (DMESG) seit 27.12.2026 in `kernel/klog.c` (KTEXT4), vorher
  kernel.c: Ring in einem eigenen Segment (`subst_sel`), Größe nach RAM
  (`klog_sz`: 8 KB, ab 8 MB 16, ab 32 MB 32). Zeit in Sekunden mit zwei
  Stellen (Takt 10 ms). Stufe je Zeile wie printk: vor der Ausgabe
  `klog_lvl = KL_WARN;` oder `<n>` am Zeilenanfang (auch bei `DH_KLOG`);
  im Ring kostet sie nichts, weil statt `[` das Byte 10h + Stufe steht –
  wer den Ring liest, setzt es zurück (DMESG.EXE, procfs.c, panic.c).
  `KL(stufe, text, …)` schreibt nur ins Protokoll (Text im Code), im
  Startcode `KI` (Text in IDATA, wird frei). Gemeldet werden BIOS-Karte,
  CPU, Speicher, PCI (die Bereiche nur ab 8 MB, sonst füllten sie den
  Ring), Platten und Laufwerke, was `DRV_INFO` je Treiber sagt, Lese- und
  Schreibfehler zentral aus `drv_request` (höchstens 10 in 5 s, danach
  nur ihre Zahl) und APM-Schlaf. Diese Zeilen sind englisch wie bei Linux
  und werden nicht übersetzt.
- PROCFS beschreibbar (28.12.2026, 6.9): Stellwerte unter `\SYS` haben in
  `ents[]` eine zweite Funktion `w` (eine Zahl, 0 oder `IFS_DENIED`).
  `p_create`/`p_write` nehmen nur solche Dateien an, alles andere bleibt
  schreibgeschützt; neuer Stellwert = Zeile in `ents[]` + `g_`/`w_` in
  procsys.c. Erster: `SYS\VM\SWAPPINESS` (`docs/SPEICHER.md`). `ECHO` meldet
  einen abgelehnten Wert nicht, der alte bleibt dann stehen.
- PROCFS ohne Buchstaben (Frage des Nutzers, 12.12.2026: Buchstaben sind
  knapp): `SET PROCFS=C:\PROC` legt PROCFS auf den verdeckten Platz
  `VOL_HID` hinter Z: (ifs.h: `NVOL` = `NDRIVE` + 1; `vol[]`,
  `join_drv[]`, `vk_owner` und `vol_present` kennen NVOL, alle
  Prüfungen von Programmeingaben bleiben bei NDRIVE, also erreicht kein
  Buchstabe den Platz). kmain hängt ihn nach `procfs_boot` per JOIN ein
  (Verzeichnis leer anlegen, nicht auf unsauberem Laufwerk, Attribut
  System – Entscheidung des Nutzers: DIR zeigt es erst mit `/A`, `DIR /S`
  läuft nicht hinein, FM zeigt es; ein schon vorhandenes Verzeichnis
  behält seine Attribute; ist es nicht leer, bleibt es aus), JOIN-Pfad hinter denen von A:–Z: (`KLOG_OFF`
  dahinter). DosQJoin nimmt Plätze bis NVOL – JOIN und DIR fragen 32 ab.
  Kosten: 66 Byte DGROUP (IDATA wird bis zur Seitengrenze aufgefüllt),
  8 Byte im ersten Codesegment. Geprüft in QEMU (DIR/TYPE/CD/COPY, DIR /S,
  Schreiben abgewiesen, CHKDSK sauber, aus der DOS-Box, `SET PROCFS=P:`
  weiter wie bisher); reine Kernellogik, kein 86Box nötig.
  **Laufwerke ohne Buchstaben, MOUNT=** (12.12.2026, Wunsch des Nutzers,
  `docs/SYSTEM-DATEN.md`): `NHID` 4 verdeckte Plätze (`VOL_HID` PROCFS,
  `VOL_MNT`.. drei für MOUNT). **Seit 6.7** (24.12.2026) bis zu neun Zeilen (`NMOUNT`)
  mit drei Zielen (Pfad, `X:`, `-`) und Buchstabentausch im Betrieb:
  `vol_assign` in `blkmnt.c` (`DRVL_ASSIGN`) prüft `drives_busy` und
  tauscht zwei Plätze mit `vol_swap` (fat.c). config_sys legt jede `MOUNT=`-Zeile als
  `MOUNTn=` in die Systemumgebung, kmain ruft nach `procfs_boot`
  `mount_cfg` (ITEXT): Bezeichnung über `ifs_label` suchen (nicht das
  Startlaufwerk, nicht das Gastlaufwerk), `hid_join` (Verzeichnis leer
  anlegen/prüfen, JOIN eintragen), dann `vol_move(d, s)` – mit `to` ≥
  NDRIVE tauscht es nur, die übrigen Buchstaben bleiben. Unsaubere
  Laufwerke (`was_dirty`) bleiben stehen, weil AUTOCHECK den Buchstaben
  braucht. Was alle Laufwerke pflegt, läuft bis NVOL: `ifs_shutdown`
  (Sauber-Bit), Sperren/Freigabe ganzer Platten (DosOpenDrive, EJECT),
  `drv_mask`/Entladen, `drives_busy` (dort SUBST nur bis NDRIVE),
  `dir_cache_reset`, `mod_reprobe`-Prüfungen. Kosten zusammen mit PROCFS:
  DGROUP +258 Byte, erstes Codesegment +33 Byte (34 frei). Geprüft in
  QEMU mit zweiter IDE-Platte (Bezeichnung DATEN): DIR/TYPE/COPY/MD/CD,
  D: danach ungültig, CHKDSK C: sauber, `SHUTDOWN` setzt das Sauber-Bit
  auch auf der verdeckten Partition (`fsck.fat -n` sauber), unsaubere
  Partition bleibt D:, fehlende Bezeichnung wird gemeldet.

- Ton nach KTEXT5 (15.12.2026, Optimierungsliste C1, `docs/OPTIMIERUNG.md`):
  FAPI_AUDIO mit FM/MIDI-Vorrang und `box_aud` stehen in `kernel/audio.c`
  (K5MODS). Fern sind `aud_fapi` (aus fapi_inner), `aud_task_end` (aus
  task_end), `kf_box_aud` (vdd.c, ersetzt den Thunk in k2thunk.c) und
  `aud_inuse`/`aud_reset` (drv_unload); `aud_drv` ist global (DH_AUDREG).
  Den Treiber ruft `kt_drvreq` (kernel.c, wie `kt_modreq`), dazu der
  Thunk `kf_sleep_ticks`. Erstes Codesegment danach 62.923 Byte (2.597
  frei), KTEXT5 38.491. Geprüft wie in OPTIMIERUNG.md C1.

- Box-Start nach KTEXT4 (16.12.2026, Optimierungsliste C4): `load_com`,
  `load_img`, `load_cm`, `ini_noframe` und `box_cp` in `kernel/boxld.c`
  (K4MODS, fern), Daten weiter in kernel.c, `BOX_KB` in kern.h, Thunks
  `kf_tss_init`/`kf_task_end`. Erstes Codesegment danach 60.786 Byte
  (4.734 frei). Geprüft wie in OPTIMIERUNG.md C4.

- Stichproben (`SET PROFILE=ON`, 12.12.2026, Anlass: PowerPoint 4 auf
  dem 386DX/40 brauchte für eine neue Folie ~23 s statt ~3,5 s unter
  Windows 3.1 – die Schätzung über QEMU `-icount` lag weit daneben):
  `irq0` in start.asm ruft vor der Prüfung auf Ring 3/V86 fern
  `prof_tick` (start.asm, Segment KTEXT5 – das erste ist voll), das CS
  und IP aus dem Interruptrahmen (`[bp+10]`, `[bp+6]`, BP bleibt) in ein
  Kernelsegment schreibt (`prof_sel`, `prof_i`, procfs.c), 16.380
  Einträge im Ring; ohne Profil nur `cmp word [_prof_sel], 0` (erstes
  Codesegment +12 Byte, jetzt 65.498, 22 Byte frei). `procfs_boot` (ITEXT) legt den Ring mit
  `kseg_alloc` an und nullt ihn; `P:PROFILE` liest ihn ab `prof_i`
  (älteste zuerst) und setzt beim Öffnen `prof_sel = 0` (eingefroren,
  bis zum Neustart). Auswertung `tools/profsym.py`: bei GUI.EXE ist der
  LDT-Index (Selektor >> 3) die Map-Segmentnummer + 1 – mit dem Index
  selbst landete die Zuordnung ein Segment daneben (die vermeintliche
  Farbsuche in GDI war `__U4M`). Statische Funktionen stehen nicht in
  der Map: mit `wcc ... -d1` übersetzen und `wdis -s` (gleicher Code).
  Erster Fund im Kernel: `lock_waiter` rechnete bei jeder Freigabe
  `(current + n) % NTASK` für alle 96 Plätze (IDIV) – 8 % der
  Folienzeit; jetzt Umlauf bis `task_top` ohne Division.
  Geprüft: 86Box 386DX/40 4 MB (n386q, Zeitgeber-Änderung; mehrere
  Läufe mit `COPY P:\PROFILE C:\PROF.BIN` aus AUTOEXEC.CMD) und QEMU
  (PowerPoint-Folie pixelgleich).

- `EXEC_REPLACE` (DosExecPgm 5, Wunsch des Nutzers, 04.12.2026: „etwas
  moderner als OS/2“, wie `execve`): kernel.c FAPI_EXECPGM legt das neue
  Programm mit dem Elternteil des Aufrufers an (task_create erbt
  Sitzung, Handles, Umgebung, Verzeichnis), setzt beim Aufrufer `bg` (er
  weckt niemanden) und parent -2, dann `proc_quit`. Stub: warten, mit dem
  Rückgabewert enden. Nutzer: GUI ExitWindowsExec (neue GUI.EXE ersetzt
  die alte), CMD `EXEC Programm`, dazu `EXIT n` wie NT. In QEMU geprüft
  (Rückgabewert kommt beim Wartenden an, PS ohne den ersetzten CMD,
  Fehler kehrt zurück, MEM ohne Leck). Auf `5.x` noch nicht.

- `RUN=` in der CONFIG.SYS (Wunsch des Nutzers, 23.11.2026, wie OS/2):
  `cfg_nth` legt die Zeilen als RUN1..RUN8 in die Systemumgebung (auch
  LOOP= nimmt jetzt cfg_nth), `run_boot` startet sie nach PROTSHELL in
  Sitzung 1: `exec_nocon` (keine Tastatur, Eingabe NUL), Ausgabe und
  Fehler nach NUL, bg, kein Elternteil; ohne Pfad Stamm, \DOS,
  \DOS\SYSTEM. Meldung „■ RUN=…“ bzw. „- nicht gefunden“. In QEMU
  geprüft (CMD /C DIR > Datei, MEM, fehlendes Programm, TAIL -f läuft
  weiter und steht in TASKMAN /L, CMD bleibt bedienbar). Platz: pn_save
  nach panic.c (klog_head/len/mid, subst_sel, KLOG_OFF jetzt in kern.h);
  erstes Codesegment danach 65.129 Byte.
  Steht beim Start eine Plattenprüfung oder Umwandlung an (`boot_late`),
  startet der Kernel die Dienste nicht: ihre offenen Dateien (Sperrdatei
  von `AT /SERVICE`) verhinderten das Sperren, CHKDSK fragte „beim
  nächsten Neustart (J/N)?“ und der Start blieb stehen. CMD /P holt sie
  mit der Auslagerungsdatei danach nach (`run_late`); CHKDSK /AUTO fragt
  nie (24.12.2026, QEMU: Zeitplanauftrag, mit und ohne Netz, hart
  ausgeschaltet; 86Box P3B-F mit RTL8139).

- F8 beim Start (Wunsch des Nutzers, 20.11.2026, „überall“, auch für
  AUTOEXEC.CMD; Anlass: eine in EDIT gespeicherte CONFIG.SYS von 6.2 –
  ausgeliefert mit LF, EDIT schreibt CR LF – wurde über 4 KB und still
  übergangen, Start ohne Treiber): start.asm sammelt im Real Mode die
  BIOS-Tasten ab (F8 = Scancode 42h -> `boot_f8`), kernel.c `f8_wait`
  gibt vor config_sys eine Sekunde (Zeile „F8: Startdateien
  schrittweise“), `cfg_ask` fragt jede Zeile (J/Eingabe, N, Esc =
  Rest ohne Fragen -> boot_f8 2), `step_arg` hängt an eine PROTSHELL
  mit CMD `/STEP` an; CMD fragt „AUTOEXEC.CMD ausführen“ und jede Zeile
  (F8 gilt nur für die AUTOEXEC.CMD beim Start – CMD setzt `step` danach
  zurück; vom Nutzer gemeldet: ein späterer Aufruf fragte weiter.)
  außer REM (`step`, nur oberste Stapelebene). read_cfg meldet eine zu
  große Datei. Geprüft: QEMU, 86Box P3B-F (F8 ab dem Einschalten
  gedrückt, NVRAM ohne CMOS-Halt – der Start ist nach ~30 s durch).
  Auf `6.2` dazu CONFIG.SYS bis 8 KB (wie main seit 6d6a088).

- CONFIG.SYS bis 4 KB (Fehler, beim 5.1-Test gefunden: `startup[512]` in
  DGROUP – eine längere Datei wurde ganz übergangen, Start dann ohne
  Treiber: „Startpartition nicht gefunden“): `read_cfg` liest in ein
  vorübergehendes Kernelsegment (`cfg_sel`, kseg_alloc 4 KB), next_line
  gibt es nach der letzten Zeile zurück (`cfg_release`: Seiten frei,
  GDT-Platz leer). In QEMU mit 1.283 Byte geprüft.

- TEMP/TMP (Wunsch des Nutzers): Kernel setzt sie neben COMSPEC/PATH in
  der Systemumgebung auf X:\TEMP (Startlaufwerk; Start von Diskette und
  C: eingehängt -> C:), nur wenn CONFIG.SYS sie nicht per SET setzt;
  CMD /P macht DosMkDir(%TEMP%). Bisher nutzt kein AT-DOS-Werkzeug
  temporäre Dateien (Pipes laufen im Kernel) – gedacht für DOS-Box/
  Compiler.

- `kernel/oflist.c` (KTEXT4, 27.12.2026): `of_list`, offene Dateien und
  aktuelle Verzeichnisse je Prozess für LSOF (`docs/WERKZEUGE.md`).
- `kernel/env.c` (KTEXT4, 27.12.2026): Umgebungsvariablen (`env_find`,
  `env_set`, `ENVP` in kern.h) aus dem vollen ersten Segment herausgelöst,
  danach dort 600 Byte frei.
- Zeitscheibe: `fapi_dispatch` ruft nach jedem FAPI-Aufruf
  `schedule_next()`, wenn die Scheibe (`SLICE`, 50 ms seit `slice_start`)
  um ist oder Strg+C/Alt+Esc/Neustart anstehen. So bleiben Strg+C und der
  Sitzungswechsel auch bei `grep -r` über große Platten bedienbar. Rechnen
  ohne FAPI-Aufrufe hält das System weiter an (präemptiv erst 6.0).
  6.0, Phase 2 Schritt 1 (in QEMU geprüft): präemptiv. start.asm `irq0`
  prüft nach dem EOI, ob der unterbrochene Code in Ring 3 lief (CS-Bits
  0–1 im Rahmen); nur dann pusha/es, CLD, `preempt()` (kernel.c): bei
  abgelaufener Scheibe oder Strg+C/Alt+Esc/Neustart/resched_req
  `schedule_next()` – wie beim FAPI-Rücksprung. DOS-Boxen, die fast nur im
  Monitor stecken (enge Schleife über einen Port), trifft der Takt kaum in
  Ring 3: `box_due` (v86.c, 27.12.2026) prüft dasselbe bei jedem #GP,
  höchstens einmal je Takt (`BOX_DUE`).
  Seit 6.10 (31.12.2026) wartet ein Task mit höherer Priorität, dessen Schlaf
  oder Frist um ist, nicht mehr das Ende der Scheibe ab: `prio_due` (ipc7.c)
  prüft es beim Takt, in `BOX_DUE` und einmal je Takt beim Rücksprung aus der
  FAPI. Vorher kam ein zeitkritischer Thread mit `DosSleep(10)` nur alle 50 ms
  dran, solange ein anderer rechnete, und der Ton setzte aus. Wer nach 3 s ohne
  Rechenzeit drankam, darf seine Scheibe zu Ende bringen (`prio_skip`), und wer
  eine Laufwerkssperre hält (`vkey`), läuft mindestens mit der höchsten
  gewöhnlichen Priorität, sonst hält ein Hintergrundprogramm bei voller Last alle
  anderen auf. Erstes Codesegment danach: 15 Byte frei. Begründung: ein Task in
  Ring 3 hält nie die Kernelsperre, alle anderen stehen an normalen
  Wartepunkten, also braucht der 16-Bit-Kernel keine Wiedereintritts-
  festigkeit (Kernel wird nie unterbrochen, wie OS/2 1.x). Der
  unterbrochene Task wird im ISR-Zustand (IF=0, EOI schon geschickt) im
  TSS gesichert und läuft später dort weiter bis zum IRET. Programme
  sind 286-Code: keine 32-Bit-Register, FS/GS – das 286-TSS reicht (für
  V86 später 386-TSS). Demo `\DEMO\BUSY [Runden] [/W]` (65536 Schritte
  je Runde, ohne FAPI). Geprüft: BUSY in Sitzung 2, Alt+Esc und VER in
  Sitzung 1 sofort; Strg+C bricht BUSY ab; zwei BUSY gleichzeitig kommen
  beide voran (Vordergrund 12 statt 8 s, nicht genau halbe-halbe –
  QEMU-Messung grob); zwei BUSY per DETACH + XCOPY über NCR8XX in 22 s,
  SHUTDOWN beendet sie, fsck sauber. Vom Nutzer auf dem 486 in 86Box
  bestätigt: mit zwei BUSY lässt sich weiter gut tippen und EDIT starten
  (eine Bevorzugung interaktiver Tasks war daher nicht nötig).
  Auf dem 386SX/2 MB in 86Box bestätigt: `grep -r` über die 2-GB-Platte im
  Hintergrund, Vordergrund bleibt bedienbar, Alt+Esc schnell, Strg+C bricht ab.
  `MEM` dort: 1.664 KB erkannt, 231 KB belegt, 1.433 KB frei.

- Statuszeile rechts: Laufzeit wie `uptime -p` (Wunsch des Nutzers):
  „seit 2 Tagen, 3 Std., 5 Min.“, Teile mit 0 fallen weg, neu je Minute
  (vio.c `vio_status`). Zähler `uptime_m` (Minuten, 45 Tage) + `up60` im
  Takt-Interrupt (start.asm), weil `uptime_s` 16 Bit ist und nach gut
  18 h überlief (bleibt für DosSysInfo/MSD). Auf 5.x zählt rbox.c die
  Zeit in der Box auch in Minuten nach.

- Strg+Alt+Entf ist zweistufig: Die Taste setzt `reboot_count`, der
  Scheduler schließt beim nächsten Durchlauf alle Dateien, ruft `blk_flush()`
  und startet neu; IRQ 0 startet nach 5 s trotzdem neu. Seit 6.6 geht die
  Taste zuerst an GUI.EXE, wenn sie im Vordergrund läuft (`vio_gui_key`
  in vio.c, `KEY_CTRLALTDEL` 02FFh, wie `KEY_TASKMGR` für Strg+Umschalt+
  Esc); liest die GUI sie 3 s nicht oder kommt sie binnen 3 s zweimal
  (wie systemd unter Linux), setzt der Kernel `reboot_count` wie bisher.
  Erstes Codesegment danach 65.513 Byte (7 frei).
- Signale an NE-Programme (6.6): `sig_deliver` setzt CS und DS auf die
  Werte beim Aufruf von DosSetSigHandler (`TSIGCS`/`TSIGDS` im
  Taskbereich bei `TD_CS` + 36), nicht mehr auf `USEL(0)`/`USEL(1)` – so
  bekommt GUI.EXE (mehrere Codesegmente, DGROUP nicht in LDT 1)
  SIG_SHUTDOWN. Die Grenze der Weiche prüft SETSIGHANDLER am CS des
  Aufrufers.

- 287 je Task (in QEMU geprüft): Der 286 setzt bei jedem Hardware-
  Taskwechsel MSW.TS – vorher führte daher jeder 287-Befehl eines
  Programms zu #NM und Abbruch. Jetzt `exc7` (start.asm): CLTS,
  `fpu_nm()` (kernel.c) speichert den Zustand des bisherigen Besitzers
  (`fpu_owner`, FNSAVE 94 Byte in `fpu_area[NTASK]`) und lädt den eigenen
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
- Ohne Koprozessor (6.6): kmain setzt MSW.EM, jeder ESC-Befehl kommt als
  #NM. Ist `EMU387.SYS` angemeldet (`DH_FPUEMU`), liefert `fpu_nm` 2 und
  `exc7` ruft `fpu_emu` mit dem Registerrahmen (IF = 1, der Treiber darf
  über Seitenfehler schlafen); Zustand je Task in `TD_FPU`, `fpu_used`
  wie beim 387. Sonst überspringen Boxen ESC (`esc_len`), Programme
  brechen ab. Einzelheiten `docs/OPTIMIERUNG.md` D3.

## Programme als 386-Code (6.6, 08.12.2026)

Entscheidung des Nutzers (01.12.2026), umgesetzt nach der Freigabe von 6.5.
Programme werden auf `main` mit `-3 -DCPU386` übersetzt, crt0 und der
DOS-Stub mit `-DCPU386` (`cpu 386`); `5.x` übersetzt dieselbe Quelle mit
`-2`. Kernel, Treiber und IFS-Module (`KCFLAGS`, ebenfalls `-3`) bekamen
`-DCPU386` erst am 12.12.2026 – bis dahin hätte eine Weiche dort immer den
`#else`-Zweig gebaut. Es gab dort noch keine; ATDOS.SYS, alle `.SYS`,
`.IFS` und `.EXE` blieben nach der Änderung bytegleich.
Danach (Abgleich nach Skill `atdos-386-rueckport-pruefen`, vom Nutzer
freigegeben) drei Weichen, ebenfalls bytegleich auf `main` und mit `-2`
übersetzbar: `drivers/dcrt0.asm` (`%ifdef CPU386` → `cpu 386`, sonst
`cpu 286`; build.sh übergibt `-DCPU386`), `drivers/ide.c` (`outl` jetzt
über `CPU386` statt `_M_IX86 >= 300`), `kernel/neload.c` (`xc_cr2` liest
CR2 nur mit CPU386, sonst 0 – der 286 hat kein Paging).

- `fapi_entry_` (start.asm): unter dem bisherigen Rahmen (14 Worte, FRAME)
  liegen PUSHAD, FS, GS (18 Worte). Rücksprung: GS, FS, POPAD (obere
  Hälften und alles andere wie beim Aufruf), dann POPA (untere Hälften aus
  dem Rahmen – AX = Ergebnis, Signalweiche). FS/GS gehen wie ES/DS durch
  `sanitize_sel`. Vorher gab der Kernel (selbst `-3`) die oberen Hälften
  verändert zurück.
- Signale: `sig_frame(t, save)` (k2misc.c – das erste Codesegment war
  44 Byte zu voll) kopiert Rahmen und PUSHAD/FS/GS nach TSIGSAVE bzw.
  `TSIGSAVEX` (Taskbereich TD_CS, 36 Byte) und zurück.
- Stub (stub/scrt.asm `gate_entry_`): mit CPU386 PUSHAD/FS/GS am Anfang,
  am Ende EAX im PUSHAD mit dem Ergebnis überschrieben, POPAD; ein Signal
  lässt den Block unter seinem Rahmen stehen. fapidos.c verlangt einen
  80386 („Dieses Programm braucht einen 80386 oder neuer.“).
- GUI.EXE bleibt vorerst `-2` (ruft Win16-Code, der obere Hälften nicht
  erhalten muss); ihre eigenen FX-Programme (PROGMAN usw.) sind 386-Code.

Größen: die Programme werden etwas kleiner (CMD 46.698 -> 46.394 Byte,
SMBCLI 54.674 -> 54.402), DGROUP von GUI.EXE unverändert FA00h.

Geprüft mit einem Prüfprogramm (nur im Scratchpad: setzt die oberen
Hälften von EAX–EBP und FS/GS, ruft 60–300-mal DosSleep, der Signal-
Handler zerstört alle Register): alter Kernel meldet Fehler (EAX-Hochwort,
nach jedem Signal alle Register), neuer keine, auch über vier Strg+C und
gebunden in der DOS-Box. QEMU: 7ZA/7ZDEC, GZIP/GUNZIP + COMP, SHA256SUM,
SORT/FIND-Pipe, gebundenes FIND in der Box, MEM /C in der Box, THRTEST,
IPCTEST, CHKDSK, W16TEST 96 OK / 0 FEHLER, Strg+C an der Eingabezeile.
86Box 386DX/40 4 MB (AHA-154x): Prüfprogramm direkt und gebunden in der
Box, 7ZA/7ZDEC, GZIP + COMP, SHA256SUM, FIND in der Box, THRTEST, IPCTEST,
MEM, CHKDSK. Bemerkt (alt wie neu): IPCTEST aus einem anderen Verzeichnis
als `\DEMO` meldet „zweites Programm schreibt: FEHLER“ – der Test startet
sich selbst ohne Pfad.

## Rechenkerne mit 32-Bit-Registern (6.6, 09.12.2026)

Nächster Schritt nach „Programme als 386-Code“: die heißen Schleifen der
Kryptographie in Assembler mit 32-Bit-Registern (`apps/crypt386.asm`,
NASM `cpu 386`, Watcom-Registerkonvention, alle Register außer AX
erhalten). Watcom `-3` erzeugt selbst keinen 32-Bit-Code, daher von Hand.
Die C-Fassung bleibt unter `#else` für `5.x` (286).

- `sha256_blk32` (crypto.c `sha256_blk`): ein 64-Byte-Block, W[64] und
  A..H im Stapelrahmen, 8 Runden je Schleifendurchlauf.
- `fe_mul32` (crypto.c `fe_mul`, X25519 und Ed25519): 8×8 Worte zu
  32 Bit, Rest mod 2^255−19 über `fe_fold` in C.
- `mont32` (pki.c `mont`, RSA und ECDSA P-256/P-384): Montgomery-
  Multiplikation mit 32-Bit-Gliedern (CIOS); nur bei gerader Wortzahl
  (R bleibt dasselbe), sonst die C-Fassung. mi32 aus dem 16-Bit-mi mit
  einem Newton-Schritt.

Gelinkt überall, wo crypto.o steht (WGET, CURL, SSH, SFTP, SMBCLI,
Kerberos-Werkzeuge, SHA256SUM, COREFONT). Geprüft mit einem Prüfprogramm
(nur im Scratchpad, Vektoren aus Python `cryptography`): SHA-256 für
11 Längen (0–1000 Byte, Blockgrenzen), X25519, RSA 1024/2048/4096
PKCS#1 und PSS, ECDSA P-256/P-384, je gültig und verfälscht – 0
Abweichungen in QEMU und 86Box 386DX/40 (`n386`). Zeiten in 86Box
386DX/40, C-Fassung (`-3` ohne CPU386) gegen Assembler:

| Messung | C | 386-Kern |
|---|---|---|
| SHA-256 über 256 KB | 22,3 s | 2,3 s |
| X25519, 2× | 4,4 s | 1,1 s |
| RSA-2048 prüfen, 10× | 37,2 s | 19,1 s |
| ECDSA P-256 prüfen, 2× | 16,4 s | 4,4 s |

### Zweiter Schritt (10.12.2026): SHA-512, AES-GCM, CRC-32, LZMA

- `sha512_blk32` (`apps/sha5386.asm`, sha512.c `sha512_blk`: Ed25519,
  TLS mit SHA-384, SMB 3.1.1): 64-Bit-Worte als Doppelwortpaare,
  Rotation per SHRD. W[80] und A..H im BSS wie die static-Felder der
  C-Fassung (706 Byte; Programmstapel 2 KB). Eigene Datei, damit nur
  Programme mit sha512.o das BSS bekommen (KINIT nicht). Eine Runde je
  Durchlauf, die Variablen werden geschoben – ausgerollt waren WGET und
  SMBCLI ~2 KB größer und Diskette 1 lief über (CACERT.PEM passte nicht).
- `aes_enc32` und `gmul32` (crypt386.asm, crypto.c `aes_enc`/`gmul`,
  TLS/SSH AES-GCM, Kerberos): AES ohne T-Tabelle – 1 KB mehr DGROUP
  brachte SFTP über 64 KB. SubBytes per XLAT, MixColumns je Spalte als
  Doppelwort (`xt(a ^ ror8 a) ^ ror8 a ^ ror16 a ^ ror24 a`, xt
  bytweise mit Masken). GHASH bitweise mit V in vier Registern
  (SHR/RCR-Kette). `aes_dec` (nur Kerberos AES-CTS) bleibt C.
  Seit 6.10 (01.01.2027) daneben `aesni_cbc` (AES-NI, ganze Ketten für CMAC und
  CBC-MAC über `aes_cbc`) und `gmulni` (PCLMULQDQ); SMBCLI bekommt
  statt dessen `ghashni` und `aesni_ctr` für ganze Puffer (`GCM_BULK`). crypto.c fragt einmal
  (`hw_ask`): nur wenn der Kernel XMM je Task sichert (`fapi_sysinfo.fpu` > 2) und
  CPUID beides nennt (`aes_cpu`), sonst bleibt es beim 386-Weg. `-DNO_PK` lässt
  X25519 und RSA weg (`cryptos.o`, `crypt38s.o`: SMBCLI, SHA256SUM, ATSAVER,
  CTLDESK), SMBCLI passte sonst nicht mehr unter die Ladegrenze.
- `apps/arc386.asm`: `crc32_32` (innere Schleife der vier CRC-32-Kopien
  in flate.c, lzh.c, lzma.c, task_7za.c), `rc_bit32` (LZMA-Entpacker,
  lzma.c `bit`) und `re_bit32` (LZMA-Packer, lzmaenc.c `ebit`): die
  32×32-Multiplikation `(range >> 11) * p` in einem MUL statt zwei
  16×16; Nachladen bzw. Normieren bleibt in C (selten). Gelinkt zu den
  Packprogrammen (ARCAPPS, LZHAPPS, 7ZDEC, 7ZA). Deflate selbst rechnet
  16 Bit – dort bringt nur CRC-32 etwas.

Geprüft: Prüfprogramm (Scratchpad) mit SHA-384/512 für 17 Längen (0–1000
Byte, Blockgrenzen, in zwei Stücken) und AES-GCM 128/256 (9 Fälle mit
AAD, verfälschtes Tag), Vektoren aus Python `hashlib`/`cryptography`,
FIPS-197-Block – 0 Abweichungen in QEMU und 86Box `n386`. Packprogramme
in QEMU: UNZIP, 7ZDEC (LZMA und LZMA2 von 7-Zip), GUNZIP gegen
Host-Archive, COMP gleich; ZIP, 7ZA (-mx=1/5/9), GZIP, LHA, ARJ in
AT-DOS gepackt und auf dem Host mit 7z/gzip geprüft – alles fehlerfrei;
der LZMA-Strom von 7ZA ist byte-gleich mit der C-Fassung. 86Box
386DX/40 (`n386`), C-Fassung (`-3` ohne CPU386) gegen Assembler:

| Messung | C | 386-Kern |
|---|---|---|
| SHA-512 über 256 KB | 452 s | 24,2 s (ausgerollt 17,6 s) |
| AES-GCM über 64 KB | 68,1 s | 11,0 s |
| 7ZDEC t (LZMA2, 579 KB) | 68,8 s | 38,2 s |
| GUNZIP -t (479 KB) | 27,7 s | 13,0 s |
| GZIP (479 KB) | 96,4 s | 81,3 s |

Stolpersteine: In NASM-Makros ist `%4` ein Parameter, kein Modulo
(`(%1+1)%4` ergab falsche Spalten – `& 3` nehmen). 32-Bit-Adressen mit
Fixup (`[ebx*4+tabelle]`) setzte wlink 4Eh daneben, 16-Bit-Verweise
stimmten – Tabellenadresse 16 Bit in ein Register laden.

## 486 zur Laufzeit: INVLPG (6.6, 09.12.2026)

Entscheidung des Nutzers (09.12.2026, `docs/LEITLINIEN.md` „Prozessoren
der 6.x-Linie“): eine 6.x-Linie ab 386, der Kernel nutzt den 486, wenn er
da ist. `paging_init` (ITEXT) prüft das AC-Flag (EFLAGS Bit 18 lässt sich
nur ab 486 umschalten) -> `cpu_486` (Byte in start.asm; die Prüfung steht
in paging.c, weil `_TEXT` keinen Platz hat). `DosSysInfo` meldet dann
`cpu` = 4, MSD/SYSINFO/UNAME zeigen 80486 bzw. i486.

`INVLPG(lin)` (kern.h): Befehl über DS mit 32-Bit-Adresse lin − Basis von
DS (KALIAS + KDATA_LIN); INVLPG prüft keine Segmentgrenze, ein flacher
Selektor ist nicht nötig. Als Bytes 67 0F 01 3A im `#pragma aux` (Watcom
`-3` kennt den Befehl nicht).

- `pg_win` (Seitenfenster über `MEM_LOW_PG`, seit 11.12.2026 2 GB − 20 MB, PDE 1023): merkt je Platz,
  wie viele Seiten das alte Fenster über seine Grenze erreichen konnte
  (`win_np`), und entwertet beim Umlegen nur diese (meist 1–2) statt den
  ganzen TLB zu leeren. Nach `pg_lfb`/`pg_mmio` (win_first = 0) weiter CR3.
- Auslagerung (segpg.c `sa_inv`): Seite auslagern, Platz kürzen, Code
  verwerfen je Seite mit INVLPG, auf dem 386 weiter CR3.
- Für alle CPUs: Eine Seite, die nicht da war (P = 0 -> 1, Einlagern,
  Zurücklegen nach Schreibfehler), braucht keinen Eintrag zu entwerten –
  solche Übersetzungen hält keine x86-CPU im TLB. Spart je Seitenfehler
  ein CR3-Laden, auch auf dem 386.
- Bleibt CR3: Taskwechsel (der TSS-Sprung lädt CR3 ohnehin), Seiten-
  tabellen anlegen, Boxen (swap.c), Kernelstapel-Fenster in `task_jump`.

Geprüft (Prüfprogramm nur im Scratchpad: 120 × 64 KB belegen, dreimal
Muster schreiben und prüfen – mit 4–8 MB lagert es aus; dazu XCOPY von
`\DOS` und COMP): QEMU `-cpu 486 -m 4` mit SWAPPATH und QEMU 3 GB (Fenster
über 2 GB), 86Box 386DX/40 4 MB (`n386`, 386-Weg) und P3B-F 8 MB (`p3n`,
INVLPG-Weg): je 0 Fehler, 141 von 141 Dateien gleich, UNAME i486 bzw.
i386. Zeit des Prüfprogramms alt/neu: 386DX 41,83/41,85 s, P3B-F
10,29/10,16 s – kein messbarer Gewinn, die Auslagerung hängt an der
Platte; die Fenster über 2 GB gibt es in 86Box nicht. Die Weiche bleibt
(klein, richtig, erster Schritt nach der Leitlinie); weitere 486-Wege nur
mit messbarem Gewinn.

## Ausnahme-Handler für Programme (6.6, 09.12.2026)

FAPI_SEGCTL `SEG_XCPTHND` (12): ein Prozess meldet einen Handler mit
eigenem Stapel an (`struct fapi_xcpt_reg`, Ablage `TXCPT` im Taskbereich
bei TD_CS+40). Eine Ausnahme aus Ring 3, die sonst den Prozess beendet,
geht über `dpmi_trap` -> `ne_r3int` -> `ne_r3x` (neload.c, KTEXT5):
#PF zuerst an `swap_pf` (ausgelagerte Seite einlagern, wie `kx_call`),
sonst `struct fapi_xcpt_info` auf den Stapel des Handlers, IRETD
dorthin, Handler aus (einmalig, er setzt sich neu). Zurückgesetzt in
`task_end` über `ne_hreset` (Fernaufruf statt zweier Zuweisungen – `_TEXT`
hat danach 21 Byte frei). Nutzer: GUI.EXE (Schutzverletzung beendet nur
das Win16-Programm, `docs/GUI-WIN16.md`). Geprüft in QEMU und 86Box
asus386 mit W16TEST `/F`.

### Mauszeiger der Oberfläche (24.12.2026)

FAPI_SEGCTL `SEG_PTRHND` (16): CX:DX = Handler, CX = 0 aus; nur ein Prozess
(die Oberfläche), `ne_hreset` räumt auf. Reiht `vio_mou_event` ein Ereignis für
ihn ein (`mou_new`) und unterbricht der Takt ihn im Ring 3 (16-Bit-Code und
-Stapel, IF an), legt `ne_ptr` 0, IP, CS, FLAGS auf seinen Stapel und springt
dorthin; IRET setzt das Programm fort. `mou_new` fällt mit MouReadEvent, auch
mit `MOU_PEEK` (8: neuestes Ereignis, bleibt in der Schlange).

### Takt für rechnenden 32-Bit-Code (6.8, 26.12.2026)

FAPI_SEGCTL `SEG_W32TICK` (20): CX:DX = 32-Bit-Adresse in einem Fenster aus
`SEG_W32WIN`, 0 aus. Unterbricht der Takt 32-Bit-Code dieses Fensters, legt
der Kernel höchstens 25-mal je Sekunde EIP, CS, EFLAGS auf den Stapel des
Programms und macht an der Adresse weiter; IRETD setzt fort. Fehlt die
Stapelseite, versucht er es beim nächsten Takt wieder. Der Kernel weiß nichts
von Threads, die Entscheidung trifft `KERNEL32.DLL` (`docs/WIN32S.md` „Stand
C3“). `W32M_SEG` in `SEG_W32MEM` legt einen 16-Bit-Selektor auf einen Teil des
Fensters; erst den Selektor freigeben, dann die Seiten. Geprüft in QEMU und
86Box (386DX/40, P3B-F) mit W32TTEST.

### Programmarten: eine Tabelle für den Start (6.8, 25.12.2026)

Bis 6.7 war die Frage „was ist das für ein Programm?“ über drei Stellen
verteilt: `dos_kind` (lief je `.EXE` zweimal), die `.IMG`-Prüfung doppelt
und NE erst, nachdem der FX-Lader die ganze Datei gelesen und abgelehnt
hatte. Jetzt fragt `task_create` einmal `prog_kind` (`kernel/progkind.c`,
KTEXT4) und lädt über die Tabelle `prog_art` (kernel.c):

| Art | Erkennung | Lader | Box-Platz |
|---|---|---|---|
| `PK_FX` 0 | FX-Kopf; auch alles Unbekannte (der Lader lehnt ab) | `start_fx` | nein |
| `PK_NE` 1 | NE-Kopf, jede Endung | `start_ne` (neload.c) | nein |
| `PK_DOS` 2 | `.COM`, `.BAT`, sonst `.EXE` ohne FX/NE (auch PE) | `start_dos` (boxld.c) | ja |
| `PK_IMG` 3 | `.IMG` | `start_img` (boxld.c) | ja |
| `PK_ELF` 4 (6.10) | ELF, 32 Bit, i386, feste Adresse | `start_elf`: `FAPI32S.EXE` lädt es (`docs/FAPI32S.md`) | nein |
| `PK_ELFW` 5 (6.10) | ebenso, mit Abschnitt `.atdos` (Fensterprogramm der 7.x) | `start_elfw`: `FAPI32W.EXE` | nein |

`PK_BOUND` (80h) an `PK_NE` heißt: gebundenes OS/2-Programm. Fehlt ihm
eine DLL (`EXEC_ERR_DLL`), startet `task_create` es noch einmal als
`PK_DOS`; mit `BOUND=BOX` ist es gleich `PK_DOS`. Eine neue Programmart
ist eine Nummer in `kern.h`, ihre Erkennung in progkind.c und eine Zeile in
`prog_art`; Kernelteile sonst fragen nie nach der Endung. Für den Benutzer
ändert sich nichts, NE-Programme starten ohne das doppelte Lesen.

Geprüft im Vergleich mit dem Kernel davor (QEMU, gleiche Ausgaben): FX und
NE auch unter fremder Endung, gebunden mit und ohne fehlende DLL und mit
`BOUND=BOX`, .COM, .BAT, PE, FREEDOS.IMG, Treiberdatei, fehlende Datei;
in 86Box auf 386SX/2 MB und 386DX/4 MB.

**NE-Dateien für DOS (25.12.2026):** Borlands DPMI16-Programme tragen
ebenfalls einen NE-Kopf. `ne_dos` (neload.c) sieht hinein: Zielsystem 5
(DOS mit Extender), oder Zielsystem 1 mit Import von RTM bzw. ganz ohne
Importe und ohne Fenstertyp, heißt `PK_DOS`; DLLs nie. Sonst gilt die
Tabelle oben. Die OS/2-Prüfprogramme (`OS2TEST`, `CLIBTEST`) laufen
unverändert nativ (QEMU).

### #GP aus 16-Bit-Code an den Prozess: `SEG_GPHND` (6.8, 25.12.2026)

Windows 3.x erlaubt Win16-Programmen Befehle, die hier #GP ergeben: der
Selektor 40h auf den BIOS-Datenbereich (bei AT-DOS ist 40h `SCRATCH2`),
die CMOS-Ports 70h/71h, CLI/STI. Bis 6.7 bildete der Kernel sie selbst nach
(`ne_sel40`, `ne_cmos` in neload.c, 1,1 KB Win16-Wissen). Seit 6.8 kennt er
nur noch einen neutralen Weg: FAPI_SEGCTL `SEG_GPHND` (19), CX:DX = Handler
im Ring 3, Ablage `TGPH` bei TD_CS+48, zurückgesetzt in `ne_hreset`.
`ne_r3gp` legt Fehlercode, IP des Befehls, CS und FLAGS auf den Stapel des
Programms (mindestens 248 Byte Platz) und springt zum Handler. Der bildet
den Befehl nach, setzt IP dahinter und endet mit IRET, oder er meldet
CX = 1 („nicht meiner“) und wiederholt den Befehl; der zweite #GP geht dann
an `SEG_XCPTHND` mit unveränderten Registern (Marke: Bit 1 von CS in
`TGPH`). Fehler im Handler selbst und aus 32-Bit-Code gehen nie an ihn,
INT n weiter an `SEG_INTHND`. Die Nummern 13 (`SEG_SEL40`) und 14
(`SEG_OS2ENV`) bleiben frei. Nutzer: `WIN16.DLL` (`gui/w16gp.c`,
`docs/GUI-WIN16.md`).


## Schreibfehler bis zum Programm (6.8, 28.12.2026)

Fund aus dem Abgleich mit Linux: Festplatten schreibt der Kernel
verzögert, `DosWrite` meldet Erfolg, sobald die Daten im Cache liegen.
Scheiterte das Schreiben danach, verwarf `bc_wb` den Block und schrieb eine
Zeile auf den Startbildschirm. Das Programm erfuhr nichts: COPY und XCOPY
meldeten „1 Datei(en) kopiert“, die Datei war beschädigt (in QEMU mit
künstlichen Schreibfehlern nachgestellt), und beim Herunterfahren bekam das
Laufwerk trotzdem sein Sauber-Bit. Das Ergebnis von `DRV_FLUSH` wertete
niemand aus. Linux löst das mit `errseq_t` (nur das Verfahren gelesen); hier
macht es `kernel/werr.c` (KTEXT4):

- `vol[].werr` zählt je Laufwerk, was verloren ging. `files[].werr` ist der
  Stand, den das Programm mit dieser offenen Datei kennt. Weichen sie ab,
  meldet das nächste `DosWrite`, `DosClose` oder `DosBufReset` einmal
  `FAPI_ERR_WRITE` (FFF0h, OS/2 und DOS: 29). Der Kernel weiß nicht, zu
  welcher Datei ein Sektor gehört, also erfährt es jede zum Schreiben
  offene Datei des Laufwerks. Der Zähler hat 7 Bit und läuft nur weiter,
  wenn seit dem letzten Fehler jemand den Stand gelesen hat (Bit 7, wie
  `ERRSEQ_SEEN`): sonst hob er sich bei genau 256 verlorenen Sektoren
  auf, und das Programm erfuhr nichts.
- `DosBufReset` (77h) schreibt alles und lässt die Platten ihren
  Schreib-Cache leeren. `BUFR_COUNT` liefert einen Zähler für Programme, die
  ihre Dateien schon geschlossen haben: XCOPY, FM, WINFILE und COPY mit
  Platzhaltern fragen vorher und nachher. COPY einer einzelnen Datei prüft
  das eigene Handle und löscht bei einem Fehler nur die eigene halbe Kopie. MOVE, FM und WINFILE löschen beim Verschieben auf ein
  anderes Laufwerk die Quelle erst, wenn die Kopie auf der Platte ist.
- `vol[].wbad`: Das Laufwerk bekommt beim Herunterfahren kein Sauber-Bit
  mehr, der nächste Start prüft es (AUTOCHECK). Ein Werkzeug, das mit
  Laufwerkssperre geschrieben hat (CHKDSK /F, FORMAT), löscht den Merker,
  wenn dabei alles ankam (Wert 2 = Verlust während der Sperre, bleibt); ein
  Diskettenwechsel löscht ihn auch. CHKDSK trägt „sauber“ erst ein, wenn
  `DosBufReset` alles Übrige als geschrieben meldet, sonst steht
  „Schreibfehler, nicht alles wurde korrigiert.“ und ERRORLEVEL 3
  (`all_written` in den `U*.EXE`).
- `DRV_FLUSH` mit `DRV_ERR_IO` zählt für alle Laufwerke der Einheiten in
  `lba` (0 = alle beschriebenen). Alle Plattentreiber werten den Befehl aus,
  SCSI über `drivers/scsisync.h` (Sense; „Befehl unbekannt“ und „kein
  Medium“ sind keine Fehler).
- `vol[].wsync` für `DH_BLKSYNC` mit BX = 2: `EXT.IFS` fragt nach jeder
  Schranke und schreibt bei einem Fehler keinen Commit
  (`docs/EXT-SCHREIBEN.md`).
- Ein Loop-Laufwerk gilt als mitbetroffen, wenn sein Träger etwas verliert.
- Netzlaufwerke (6.10) schreiben auch verzögert: `DosBufReset` schickt
  `UFSOP_SYNC` (`ufs_sync`), verlorene Daten meldet `werr_net`
  (`docs/NETZWERK.md` „Schreiben auf Netzlaufwerke“).
- Die Oberfläche fragt jede Sekunde mit `BUFR_LAST` und zeigt eine Meldung
  (danach höchstens eine je Minute). Die Kernelzeile nennt das Laufwerk und
  kommt höchstens einmal je Sekunde.
- DOS-Box: INT 21h 3Eh, 68h und 6Ah melden Fehler 1Dh, 0Dh und 5D01h
  schreiben alles und melden nichts. OS/2: `DosBufReset` ist echt. Win16: 3Eh und `_lclose` melden ihn;
  68h bleibt dort ohne Schreiben (Access ruft es nach jedem Satz).

Grenzen: Bei Wechselplatten schreibt der Kernel sofort, der Fehler kommt
direkt aus `DosWrite`, als zu kurze Länge – COPY nennt das weiter
„Datenträger voll“. Lässt sich der Sektor mit dem Sauber-Bit selbst nicht
schreiben, startet beim nächsten Mal kein AUTOCHECK. Wiederholt wird ein
gescheiterter Schreibvorgang nicht (Paket B/D, nach der 6.8).

Geprüft: QEMU mit `blkdebug` (Fehler auf allen Sektoren, auf Daten, FAT,
Inodes, Journal, beim Leeren des Schreib-Cache dauernd und einmalig) auf
FAT12/16/32, ext2, ext3, HPFS und exFAT (`EXFAT_RW`), jeweils danach
Neustart ohne Fehler und fsck/e2fsck/hpfsck; an FAT16 mit IDE, AHCI,
NCR8XX, AM53C974, VIOBLK, VIOSCSI und USBSTOR; Loop-Laufwerk, DOS-Box-
und OS/2-Prüfprogramm, REFTEST, RUNALL ohne neue Abweichung. 86Box ohne
Fehler, damit nichts fälschlich gemeldet wird: P3B-F mit IDE und
AHA-2944UW, NCR 53C875, BT-958D, AM53C974; 386DX/40 4 MB mit AHA-154xC (192
Programme auf zwei Platten kopiert, alle gleich, fsck sauber). 86Box kann
keine Schreibfehler erzeugen, die Fehlerwege der dort geprüften Karten ohne
Gegenstück in QEMU sind nur gelesen.

Unabhängig nachgeprüft (28.12.2026, Betatest): Dabei kamen der Zähler,
COPY, CHKDSK und die Frist von `VIOBLK.SYS` beim Leeren des Schreib-Cache
(10 s, jetzt 30 s wie die anderen) dazu. QEMU: zwei Kopien und eine DOS-Box
gleichzeitig (alles gleich), Platte mit 15 s langem Leeren an IDE und VirtIO
ohne Fehlmeldung, CHKDSK /F mit Schreibfehler auf FAT16, FAT32 und ext2
(nicht sauber) und ohne (sauber), HPFS
nur ohne, exFAT (`EXFAT_RW`) mit und ohne, Word und Excel auf eine defekte
Platte (Meldung der Oberfläche). 86Box: Einrichten von sieben Disketten (386DX/40, AHA-154xC) und
von der CD (P3B-F, AHA-2944UW), schreibgeschützte und beim Schreiben
entnommene Diskette. 386SX mit 2 MB: gleich viel Speicher frei; 20 einzelne
COPY 0,9 statt 0,6 s, XCOPY von `\DOS\SYSTEM` 11,2 statt 10,8 s.
Dazu in 86Box QLogic ISP1040, T130B (NCR 53C400), AHA-1520A und WD33C93
(P3B-F) und AHA-1740 (EISA-Board 54TDP): zwei Kopien von `\DOS` gleichzeitig
auf eine zweite Platte, keine Fehlmeldung, Inhalt gleich, fsck sauber.

## SSE (6.10, 31.12.2026)

Kann die CPU SSE und FXSAVE (CPUID), setzt `sse_init` (`kernel/w16proc.c`) beim
Start CR4.OSFXSR und sichert XMM0–7 und MXCSR zusammen mit dem x87-Zustand, also
wie bisher erst, wenn ein anderer Task den Koprozessor anfasst (`fpu_take`, aus
`fpu_nm`). `DosQSysInfo` meldet dann `fpu` = 3. Anlass sind die Bilddekoder aus
libavcodec: H.264 läuft mit SSE fast doppelt so schnell.

- Der Zustand (132 Byte) liegt im Rest von `TD_CS` im Taskbereich, kein eigener
  Speicher. Daher MOVUPS statt FXSAVE: das verlangt 512 Byte auf 16 ausgerichtet.
- Ohne SSE (bis Pentium II) bleibt der Weg wie vorher, ein Vergleich mehr.
- Nur XMM-Register, kein AVX (CR4.OSXSAVE bleibt aus). Ausnahme 19 (#XM) ist nicht
  eingeschaltet (OSXMMEXCPT); eine unmaskierte SSE-Ausnahme endet als ungültiger
  Befehl.
- Prüfprogramm `tests/durchsicht/kern/ssetest.c`: mehrere Instanzen rechnen
  gleichzeitig mit eigenen Werten in XMM, x87 und MXCSR. QEMU (Core 2, Pentium
  III, Pentium II) 0 Fehler; 86Box P3B-F mit Pentium II/233 (ohne SSE) ebenso.
  86Box hat keinen Prozessor mit SSE.
