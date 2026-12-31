<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Dateisysteme, Cache, lange Namen (5.x)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

- Platten-Cache wie SMARTDRV, aber im Kernel wie OS/2 `DISKCACHE=`
  (Wunsch des Nutzers; kein Programm, Anzeige über MEM): `CACHE=kb[,s]`
  in CONFIG.SYS (bis 8 MB; ohne Angabe nach Speicher: ab 4 MB erweitert
  1 MB, ab 1,5 MB 256 KB, sonst 128/32 KB; `BUFFERS=` wirkt nur noch als
  Untergrenze). kernel.c `bc_*`: Daten am Stück per `mem_alloc` im
  erweiterten Speicher (`bc_lin`), Blöcke zu 2 KB (4 Sektoren, Anfang
  lba & ~3), Zugriff über ein eigenes GDT-Fenster (`bc_wsel`, vor jedem
  Zugriff mit `bc_win(i)` umgelegt); Verwaltung (10 Byte je Block,
  valid/dirty/ref-Bits, Hash-Kette, 1024 Hash-Köpfe) in einem
  Kernelsegment. Verdrängen nach dem Uhr-Verfahren, Vorausgelesenes
  („Strom“, `blk_read_n` bis 4 Sektoren) ohne ref-Bit -> geht zuerst.
  Verzögertes Schreiben für Festplatten (s Sekunden, Vorgabe 5, 0 =
  sofort): `blk_write` legt nur in den Cache; geschrieben wird beim
  Verdrängen, nach Ablauf der Frist (`bc_due`: am Ende jedes FAPI-Aufrufs
  mit Sperre und in `sleep_ticks`, also auch beim Warten auf Tasten) und
  in `blk_flush` (SHUTDOWN, Strg+Alt+Entf, Entsperren nach CHKDSK/FORMAT/
  FDISK).
  Seit 23.12.2026 schreibt der Leerlauf (`sleep_ticks`) nach der Frist,
  aber nicht neben einem Task, der gerade rechnet (`others_ready`), auch
  wenn die Oberfläche an ihrer leeren Schlange wartet (`idle_write`;
  vorher blieben Daten bei ruhender Oberfläche beliebig lange nur im
  Speicher), und das Ende
  eines FAPI-Aufrufs erst nach der doppelten Frist (`bc_late`): sonst
  zahlte ein Programmstart für die Daten davor. Ungeschrieben bleiben
  Daten auf einem ausgelasteten Rechner damit bis zu 10 statt 5 s
  (Vorgabe `CACHE=n,5`), im Leerlauf wie bisher.
  `bc_wb` schreibt direkt aus dem Cache (buf_phys/buf_sel aufs
  Fenster), DMABUF bleibt unberührt. Vorausgelesenes überschreibt nie
  verzögert Geschriebenes. Disketten sofort (eigener Spurpuffer), ihre
  Einträge fliegen bei Wechsel raus. Sauber-Bit (`mark_in_use`,
  `ifs_shutdown`) mit `bc_sync` sofort; `system_down` leert erst alle
  Daten, setzt dann das Sauber-Bit. FAPI 4Dh DosCacheInfo, MEM zeigt
  Größe, Frist und Trefferquote. In QEMU geprüft: XCOPY + SHUTDOWN (fsck
  sauber, Inhalte gleich), Strom weg nach COPY (Datei fehlt, Dateisystem
  stimmig, Sauber-Bit gelöscht -> AUTOCHECK), CHKDSK /F, zwei XCOPY
  gleichzeitig, Diskette mit 4 MB RAM.
  Vorbereitung dynamischer Cache (Wunsch des Nutzers, für 6.0): Daten in
  Stücken zu 16 KB (`bc_unit[]`, 8 Blöcke je Stück, `BC_LIN(i)`), nicht
  mehr am Stück; fehlende Stücke = Blöcke mit dev -2. mem.c ruft bei
  Platzmangel `mem_reclaim` (= `bc_reclaim`: saubere Stücke von hinten
  freigeben, nur Tabellen, keine Plattenzugriffe – mem_alloc kommt auch
  ohne Kernelsperre), `bc_regrow` holt sie in `sleep_ticks` zurück (alle
  5 s, 256 KB bleiben frei; `bc_growing` verhindert Rückruf in sich
  selbst). MEM zeigt die aktuelle Größe. In QEMU geprüft (3 MB, CACHE=
  1536, TASKB: Cache 1.536 -> 1.472 KB, danach wieder 1.536; XCOPY,
  SHUTDOWN, fsck sauber). In 6.0 dann wie NT: Seiten statt Stücke, Cache
  = freier Speicher.
  Vom Nutzer auf dem SCAT in 86Box
  bestätigt (beschnitten auf 2 MB, 1.664 KB erkannt): Vorgabe 128 KB,
  XCOPY auf die Adaptec-Platte (Busmaster-DMA direkt aus dem Cache
  oberhalb 1 MB) mit 85 % Treffern, IDE ebenso (88 % Treffer).
  DEFRAG auf der 100-MB-IDE-Platte vom Nutzer bestätigt (117 Dateien, 34
  fragmentiert, CHKDSK danach sauber). Strom weg
  nach dem Schreiben: AUTOCHECK lief beim nächsten Start sofort an.

- CHKDSK (`apps/task_chkdsk.c`) ist nur der Verteiler: `DosQFSInfo` liefert
  den Namen des Dateisystems (FAT: `fat_driver.name`, nachgeladene IFS:
  Dateiname des Moduls ohne Endung), gestartet wird `U<Name>.EXE` aus dem
  PATH mit `X: [/F] [/V] [/AUTO]`. `UFAT.EXE` (`apps/task_ufat.c`) liest
  über `DosOpenDrive` (OF_DASD in kernel.c, `dasd_rw`), FAT ganz im
  Speicher, Verzeichnisse mit eigenem Stapel (App-Stack nur 2 KB).
  Sperre: `vol[].locked` – solange gesetzt, lehnt `vol_ok()` alle
  IFS-Zugriffe ab; beim Schließen `vol_reset()` (FAT-/Verzeichnis-Cache
  weg, neu einhängen, freier Platz neu zählen). Gesperrt wird nur, wenn
  keine Datei auf dem Laufwerk offen ist (aktuelle Verzeichnisse zählen
  nicht). `AUTOCHK.LST` im Stamm des Startlaufwerks: Zeilen `X: /F`,
  `CMD /P` löscht die Datei und ruft `CHKDSK X: /F /AUTO`.
  Sauber-Bit: FAT16 (nicht Diskette) FAT[1] Bit 15. `mark_in_use()` (fat.c)
  löscht es vor dem ersten Schreiben (Hook in den `ifs_*`-Schreibfunktionen,
  nicht in `wr()` – DMABUF!), `ifs_shutdown()` setzt es in `system_down()`.
  `fat_mount` merkt den Zustand beim Einhängen in `was_dirty` ->
  `DosQFSInfo` FSI_DIRTY. `UFAT /F` setzt das Bit nach der Prüfung.
  `AUTOCHECK=` (CONFIG.SYS) landet als Variable in der Systemumgebung.

- FORMAT/SYS: `FORMAT.EXE` ruft `U<FS>.EXE X: /FORMAT [/Q] [/V:x]`
  (Code in `apps/ufat_fmt.c`, in task_ufat.c eingebunden), danach ggf.
  `SYS.EXE`. Bootcode für beide kommt aus `build/bootcode.h` (build.sh
  erzeugt es aus boot.bin/hdboot.bin). Unformatierte Laufwerke:
  `vol[].present` (Laufwerk da) neben `used` (Dateisystem eingehängt),
  `psize`/`ptype` aus dem MBR; `vol_present()` = da, `vol_ok()` = da und
  eingehängt. DosQFSInfo meldet dann "RAW". Nach dem Entsperren hängt
  `vol_reset()` neu ein (frisch formatiert sofort benutzbar) und
  `of_release` behält `in_use`, damit SHUTDOWN das Sauber-Bit setzt.
  Diskette: ATDOS.SYS muss bei Cluster 2 zusammenhängend liegen – SYS nur
  auf leere Disketten; der Bootsektor prüft die ersten 16 Stammeinträge.

- CHKDSK: Datei-Fragmentierung anzeigen (`CHKDSK *.*`), Oberflächentest
  gehört zu einem späteren ScanDisk; FORMAT, LABEL, DISKCOPY über
  dieselbe DosOpenDrive-Schnittstelle, FORMAT ebenfalls über
  `U<Dateisystem>.EXE` (wie OS/2: `UFAT`/`UHPFS` machen CHKDSK und FORMAT).

- CD ohne Medium (in QEMU mit `change`/`eject` geprüft): neuer
  Treiberstatus `DRV_ERR_NOTREADY` (drv.h). IDE.SYS: nach einem Lesefehler
  REQUEST SENSE (`atapi_pkt`/`atapi_sense`): 2/3Ah beim zweiten Mal ->
  NOTREADY (QEMU und manche Laufwerke melden 3Ah nach einem Wechsel
  einmal), 2/04h je 0,5 s bis 10 s warten, 6 (Unit Attention) nochmal.
  AHA154X.SYS: Auto-Sense liegt hinter der CDB (`ccb.cdb + cdblen`, nicht
  `ccb.sense`!); NCR5380.SYS schickt REQUEST SENSE selbst – beide nur in
  86Box prüfbar. Kernel: `blk_nm[dev]` aus dem letzten Lesen,
  `blk_nomedia` auch für CDs, `mod_mount` setzt `ifs_notready`;
  SELECTDISK, LABEL und QFSInfo (FSI_NOMEDIA) versuchen bei CDs ein
  Einhängen. COMMAND (`not_ready_d`), CHKDSK, FM: „keine CD eingelegt“
  bei bsize 2048. Offen: ISO9660.IFS liefert keine Datenträgerbezeichnung
  (VOL zeigt „keine Bezeichnung“).

- IFS-Module als FX 2 und schreibfähige Modul-Schnittstelle (Rückport
  von main, 14.12.2026): `dcrt0.asm -DFX2`, gelinkt als DOS-EXE, Code
  und Daten getrennt je bis 64 KB; der Kernel lädt den Code in eigenen
  Speicher (`drv[].cunit/ccnt`, Startcode ITEXT kürzt nur den Code, MEM
  zählt ihn unter „Treiber und Dateisysteme“). `mod_driver` steht in
  `kernel/modfs.c` (KTEXT3) und reicht alle Befehle weiter, auch
  CREATE/WRITE/…; ein nur lesendes Modul wie ISO9660.IFS antwortet
  „schreibgeschützt“. `struct ifs_file` hat wie auf main 32-Bit-Felder
  (`first`, `cache_clus`, `dir_clus`). Grundlage für HPFS.IFS. QEMU: CD
  lesen, COPY/MD auf die CD -> schreibgeschützt, DEVLOAD /U ISO9660 und
  wieder laden.

- HPFS.IFS (Rückport von main 6.6, 14.12.2026, Merkliste 21 Stufe 0–2a):
  `ifs/hpfs.c` unverändert von main (mit `-2` ohne 32-Bit-Hilfsroutinen),
  `DH_BLKWRITE` 34. Kernel: `kernel/blkmnt.c` (KTEXT3, aus kernel.c)
  hängt Partitionen ein; was kein FAT ist, bekommen die Module mit
  `IFS_CLASS_DISK` per `IFSM_PROBE` angeboten (`mod_part`), nach
  CONFIG.SYS und DEVLOAD auch nachträglich (`mount_mods`); leere 07h
  behält ihren Buchstaben für FORMAT (`mod_rawok`). fat.c: Sauber-Bit
  über `mod_state`, `ifs_bmap` über `mod_bmap`, `vol_reset` fragt nach
  FORMAT die Module (`mod_refit`). `tools/mkhpfs.py`/`hpfsck.py` von
  main. HPFS.IFS liegt nicht auf Diskette 1 (`\DOS\SYSTEM` der
  Folgedisketten bzw. der Platte); CONFIG.SYS hat `REM IFS=HPFS.IFS`.
  Geprüft in QEMU (Lesen, lange Namen, MD/COPY/XCOPY/REN/DEL/RD, VOL,
  AUTOCHECK erkennt „nicht sauber“, hpfsck 0 Fehler) und in 86Box
  `mr286` (286/25, zweite IDE-Platte mit HPFS): XCOPY von 185 Dateien,
  COMP gleich, nach SHUTDOWN sauber, hpfsck 0 Fehler. FDISK/SETUP
  siehe unten.
- UHPFS.EXE (14.12.2026, Merkliste 21/27/33): `apps/task_uhpfs.c`,
  `uhpfs_fmt.c`, `uhpfs_conv.c`, `uhpfs_tofat.c` von main, übersetzt mit
  `-DNOFAT32` (HPFS -> FAT32 meldet „gibt es unter diesem AT-DOS
  nicht“; OEM-Kennung aus `ATDOS_OEM`). CHKDSK, `CHKDSK /F`, `FORMAT
  X: /FS:HPFS` (FORMAT ohne /FS auf leerer 07h nimmt HPFS) und `CONVERT
  X: /FS:HPFS` bzw. `/FS:FAT16` zurück; CONVERT trägt `IFS=HPFS.IFS`
  vorn in die CONFIG.SYS ein (wie OS/2) und merkt ein nicht sperrbares
  Laufwerk in `\AUTOCHK.LST` für den nächsten Start vor (CMD
  `autochk` ruft `CONVERT X: ... /AUTO`, dann Neustart). Kernel:
  `DosOpenDrive`/`DosOpenDisk` mit `DRV_OPEN_LBA` (Position in Sektoren,
  `DASD_LBA`), wie main. Geprüft in QEMU (FORMAT /FS:HPFS, XCOPY 132
  Dateien in „Langer Ordner“, CHKDSK und /F, CONVERT nach FAT16 und
  zurück, COMP gleich, hpfsck 0 Fehler) und in 86Box `mr286` (CONVERT
  hin und zurück, CHKDSK /F, COMP gleich).
- Start von HPFS (14.12.2026, Merkliste 21/26, wie main 5cbea5f/
  1dbc905/dca154a): Bootblock `boot/hpfsboot.asm` (286-Code, Micro-FSD
  bei 0000:B000, Tabelle B200h), preload.c liest CONFIG.SYS und die
  DEVICE=/IFS=-Dateien darüber (`boot_hpfs`, HPFS.IFS auch ohne
  IFS=-Zeile, NPRE 32, doppelte Zeilen einmal), config_sys lädt HPFS.IFS
  gleich nach BASEDEV= und holt nicht Vorgeladenes von der
  Startpartition (`cfg_drvpath`, `cfg_hpfs_mod` in blkmnt.c, KTEXT3 -
  _TEXT war voll, ebenso `list_drives`, das HPFS-Partitionen jetzt als
  „Partition n, HPFS“ statt „CD-ROM“ nennt), doppelte IFS=-Zeile
  „schon geladen“, `find_boot_vol` und SWAPPATH auch auf Modul-
  Laufwerken. SYS schreibt auf HPFS den Bootblock aus
  `\DOS\SYSTEM\HPFSBOOT.BIN`; build.sh baut `build/atdos-hpfs.img`.
  Dabei gefunden: DosOpenDrive mit Sperre lief seit 4e94567 im LBA-
  Modus (5adbf2f). Geprüft in QEMU (Start, Schreiben, CHKDSK, hpfsck;
  SYS D: auf HPFS und Start davon) und in 86Box `mr286` (286/25, MR
  BIOS: Start von HPFS, CHKDSK, XCOPY von 132 Dateien in einen Ordner
  mit Leerzeichen, COMP gleich, nach SHUTDOWN hpfsck sauber).
- FDISK und SETUP mit HPFS (14.12.2026, Merkliste 21/30, wie main
  2520125/27323fd, ohne FAT32): FDISK fragt beim Erstellen einer
  primären Partition und jedes logischen Laufwerks „1. FAT / 2. HPFS“,
  zeigt 07h als „PRI HPFS“ mit Bezeichnung und System aus dem Bootblock
  und behandelt sie beim Aktivieren/Löschen wie eine DOS-Partition; HPFS
  darf größer als 2 GB sein. FORMAT ohne /FS nimmt auf einer leeren
  07h-Partition HPFS (Kernelseite `mod_rawok` war schon da). SETUP: Liste
  der Dateisysteme wie 6.x (seit 5.9, 31.12.2026, vorher F4); beim
  Umwandeln in HPFS richtet es auf FAT ein und ruft
  danach vom Ziel aus `CONVERT X: /FS:HPFS /AUTO` (IFS=HPFS.IFS vorn
  in der CONFIG.SYS, die REM-Zeile wird zusätzlich frei – zweite Zeile
  meldet beim Start nichts mehr – das Modul lädt der Kernel beim
  Start von HPFS selbst, seine eigene Zeile übergeht er still, wie
  main a6ac64b; andere doppelte `IFS=`-Zeilen melden „schon geladen“;
  in QEMU geprüft). Geprüft in QEMU:
  FDISK auf leerer 100-MB-Platte, FORMAT D: ohne /FS -> HPFS, FDISK-
  Anzeige „PRI HPFS NEU HPFS“, hpfsck sauber; SETUP über drei Disketten
  mit F4, danach Start von HPFS, hpfsck 8 Verzeichnisse, 213 Dateien,
  sauber. Reine Programmlogik, daher ohne 86Box.
- ext2/3/4 und exFAT gibt es auf 5.x nicht (Entscheidung des Nutzers,
  14.12.2026; auf main `EXT2.IFS`, `EXFAT.IFS`, `UEXT2`, `UEXFAT`): auf
  dem 286 zu schwer für den Nutzen (EXT2.IFS 35 KB plus 64 KB Puffer
  für das Journal, 32-Bit-Blocknummern in 16-Bit-Schritten), Linux und
  USB-Sticks als Partner gibt es dort nicht, und beide liegen zeitlich
  weit hinter der 286-Linie. HPFS bleibt – das Dateisystem der Zeit.

- CHKDSK auf CD-ROM (Entscheidung des Nutzers, festgehalten): heute „CHKDSK
  kann CD-ROM-Laufwerke nicht prüfen“, solange es kein U*.EXE gibt. Später
  denkbar: Lesbarkeitsprüfung (Oberflächentest) für CDs, und ein Dateisystem
  für beschreibbare Medien bringt sein eigenes U*.EXE mit – CHKDSK nimmt
  es dann automatisch (Reihenfolge in task_chkdsk.c: erst U*.EXE suchen,
  Meldung nur, wenn keins da ist).

- Lange Namen auf CD (Wunsch des Nutzers): Joliet erledigt (in QEMU mit
  `genisoimage -J` geprüft, auch Wechsel auf eine CD ohne Joliet, XCOPY
  von der CD auf C: mit EA-Namen, fsck sauber). `ISO9660.IFS`: `mount`
  nimmt den Joliet-Baum (SVD Typ 2, Escape `%/@`, `%/C`, `%/E` bei 88),
  `take` wandelt UCS-2 -> CP437 (`lat2cp`, Unbekanntes `_`). 8.3-
  Ersatznamen wie Windows 95: `basis()` (6 Zeichen + Endung), `~k` = k-ter
  Eintrag mit gleicher Grundform (`fill_alias` zählt mit `scan(SC_COUNT)`,
  nur für READDIR/NAMEPATH); `scan(SC_NAME)` findet lange Namen ohne
  Groß/klein und Ersatznamen (`STAMM~k.EXT`). Neue Modulaufrufe
  `IFSM_LABEL` (Bezeichnung aus dem PVD, VOL) und `IFSM_NAMEPATH` (CD
  zeigt `D:\Neuer Ordner`, alte Programme bekommen 8.3) -> `mod_label`/
  `mod_namepath` im Kernel. Offen: ISO 9660:1999 (Level 4, bis 207
  Zeichen) und Rock Ridge. Kopieren auf FAT braucht dann die
  `.LONGNAME`-EAs (siehe unten), sonst 8.3-Ersatznamen. UDF (DVD, ab 1996)
  als eigenes `UDF.IFS` – zeitlich DOS 6.0/7.0.

- `JOIN` (Wunsch des Nutzers, wie MS-DOS 3.1–5.0), erledigt, in QEMU
  geprüft: `JOIN A: C:\DISK` (Verzeichnis leer, fehlt es, wird es
  angelegt; nicht der Stamm), `JOIN` zeigt, `JOIN A: /D` hebt auf. FAPI
  4Bh/4Ch DosJoin/DosQJoin. kernel.c: `join_drv[]`, Pfade in der hinteren
  Hälfte von `subst_sel` (`JOIN_OFF`), `join_map()` läuft in `resolve()`
  nach `subst_map()` (`C:\DISK\X` -> `A:\X`), `resolve_v` lehnt das
  eingehängte Laufwerk ab, ebenso SELECTDISK/QFSInfo/OpenDrive/
  FreeSpace/Label (`join_hidden`). Nicht einhängbar: Startlaufwerk,
  SUBST-Laufwerke, aktuelle Laufwerke, Laufwerke mit offenen Dateien oder
  mit SUBST/JOIN darauf. Aufheben nur, wenn kein Task darin steht
  (`join_under`) und nichts offen ist. CHDIR/QCURDIR holen die
  Schreibweise über die Grenze (`namepath_j`). DIR/TREE laufen hindurch.
  Vom Nutzer in 86Box bestätigt: JOIN funktioniert.
  DIR zeigt JOIN-Verzeichnisse wie Windows als `<JUNCTION>` mit Ziel
  (`disk [A:\]`), COMMAND fragt dazu DosQJoin ab (`join_mask`, `join_at`).
  CD auf andere Laufwerke wie MS-DOS (in QEMU geprüft): je Task merkt sich
  der Kernel das Verzeichnis von bis zu 4 weiteren Laufwerken (`dcwd()`,
  `NDCWD`, im Pfadsegment `subst_sel` hinter SUBST/JOIN, `DCWD_OFF`);
  CHDIR auf fremdes Laufwerk speichert dort, SELECTDISK tauscht (fehlt das
  Verzeichnis inzwischen: Stamm), `resolve_v` nimmt es für relative Pfade,
  `in_use` schützt es vor RD, Kinder erben die Tabelle. DosQCurDir mit
  CX = Laufwerk + 1 (`DosQCurDirD`), COMMAND `CD A:` zeigt es. TREE zeigt
  wie MS-DOS keine versteckten/System-Dateien.

- Lange Namen auf FAT – Entscheidung des Nutzers: Bonus, erst wenn 5.0 alle
  nötigen Funktionen hat, aber auf jeden Fall vor der DOS-Box von 5.1.
  Reihenfolge also: 5.0 komplett -> lange Namen -> 5.1 (Kompatibilitätsbox).
  IBM/OS/2-Modell, also
  `.LONGNAME` als erweitertes Attribut in `EA DATA. SF`, nicht VFAT. Grund:
  MS-DOS-Werkzeuge (CHKDSK, ScanDisk) sehen nur eine normale Datei, während
  sie VFAT-Einträge als Fehler „reparieren“. Dazu ein Prüfprogramm, das
  verwaiste EAs aufräumt. Zusätzlich (Entscheidung des Nutzers): `fat.c`
  liest VFAT-Namen (Windows 95) mindestens, damit Platten und Disketten von
  dort lange Namen zeigen; geschrieben wird weiter per EA. Merker im
  FX-Kopf „kann lange Namen“ (Entscheidung des Nutzers, wie OS/2 1.2):
  Programme ohne Merker bekommen bei der Dateisuche nur 8.3-Kurznamen
  (`BEWERB~1.TXT`), damit ihre Puffer nicht überlaufen; eigene Werkzeuge
  bekommen den Merker, sobald sie lange Namen sauber verarbeiten.
  Entscheidung des Nutzers (Verfahren): **EA-Datei mit Rückverweis**. Grund:
  OS/2 legt die EA-Nummer im Verzeichniseintrag bei Offset 14h ab – genau
  diese zwei Bytes sind bei FAT32 (Pflicht in 6.0) die oberen 16 Bit des
  Startclusters. Deshalb steht im Verzeichniseintrag nichts; `EA DATA. SF`
  speichert zu jedem Satz, wem er gehört (Startcluster des Verzeichnisses +
  8.3-Kurzname), gleich auf FAT12/16 und FAT32. Folgen für den Bau: Cache
  im Kernel (Verzeichnis -> lange Namen), sonst kostet jede Suche
  Plattenzugriffe; Umbenennen/Verschieben/Löschen über das FAPI pflegt den
  Rückverweis mit; das Prüfprogramm (UFAT) findet verwaiste Sätze, deren
  Kurzname im Verzeichnis fehlt, und Dateien, die alte DOS-Werkzeuge
  umbenannt haben. Nicht OS/2-kompatibel (OS/2 sieht die langen Namen
  nicht), dafür FAT32-fest. Hintergrund, warum
  Microsoft VFAT statt EAs nahm: Suche nach langem Namen ohne zusätzliche
  Plattenzugriffe (Name im selben Verzeichnissektor), keine verwaisten EAs
  durch alte DOS-Werkzeuge, Name gehört ins Verzeichnis (wie HPFS/NTFS),
  dazu der Bruch mit IBM 1990–92.
  Stufe 1 erledigt (in QEMU mit einer per mtools beschriebenen VFAT-
  Diskette geprüft): `fat.c` sammelt VFAT-Einträge (`lfn_feed`/
  `lfn_valid`, UCS-2 -> CP437 über `lat2cp`, Prüfsumme `sum83`),
  `lookup_name` findet Pfadteile über 8.3 oder langen Namen (ASCII ohne
  Groß/klein), `fat_readdir` liefert `name` (lang) und `sname` (8.3, ""
  wenn gleich; NT-Kleinschreibungsbits Byte 12 beachtet), `drop_lfn` in
  remove/rmdir/move, neuer IFS-Aufruf `shortpath`. Kernel: IFS_PATHLEN
  261, `task.lfn` aus `FX_FLAG_LONGNAMES` (0x0002, `mkfx.py --lfn`,
  build.sh `LFNAPPS`), FINDENTRY gibt alten Programmen `sname`, QCURDIR
  ihnen den 8.3-Pfad (höchstens 130 Byte). COMMAND und util.c: `"..."` in
  word/next_word, Endung nach dem letzten Punkt, FAPI_CURDIRLEN 263.
  Vom Nutzer in 86Box bestätigt: auf dem Mac angelegter Ordner mit langem
  Namen erscheint unter AT-DOS.
  Aktuelles Verzeichnis in Originalschreibung (IFS-Aufruf `namepath`,
  shortn=0): CHDIR speichert die Namen vom Datenträger, `resolve_v` macht
  daraus beim Auflösen wieder Großbuchstaben, `path_in` vergleicht ohne
  Groß/klein. `CD Neuer Ordner` ohne Anführungszeichen nimmt wie bei
  Windows den Rest der Zeile (Wunsch des Nutzers nach Test in 86Box).
  In 86Box bestätigt (Ordner vom Mac): `cd Neuer Ordner\`, Aufforderung
  `A:\Neuer Ordner`. macOS legt `.`/`..` versteckt an – DIR zeigt genau
  diese beiden immer, andere versteckte (z. B. `.fseventsd`) nur mit /A.
  Merker `FX_FLAG_LONGNAMES` (build.sh `LFNAPPS`): COMMAND, ATTRIB, TREE,
  DELTREE, GREP, PRINT, XCOPY, MOVE, JOIN, EDIT.
  Musterpuffer auf FAPI_PATHLEN, `.`/`..` nur noch genau erkennen (nicht
  jeder Name mit Punkt vorn), Endung nach dem letzten Punkt auch in GREP.
  ATTRIB mit Verzeichnisnamen zeigt/setzt wie NT das Verzeichnis selbst.
  Kernelgröße: erledigt mit KCODE2 (siehe Konventionen).
  Stufe 2 erledigt (in QEMU geprüft, mtools liest alles, fsck sauber):
  Kernel reicht den letzten Pfadteil in Originalschreibung in `ifs_orig`
  (`set_orig` vor create/mkdir/move), `LONGNAMES=` -> `lfn_cfg`. fat.c:
  `vol[].vfat` beim Einhängen (VFAT oder AUTO + lange Einträge im Stamm);
  `name_for`: 8.3 ganz groß -> nur 8.3, ganz klein je Teil -> NT-Bits
  Byte 12, gemischt oder lang -> VFAT-Einträge (`new_entry_lfn`,
  `dir_slots` n freie Plätze am Stück, Unterverzeichnis wächst) und
  Kurzname `gen_short` (NAME~n.EXT, eindeutig). Move gibt den alten Platz
  vorher frei; nur Schreibung ändern (REN kurz.txt Kurz.TXT) erlaubt.
  Stufe 3 erledigt (in QEMU geprüft: frische Diskette und C:, XCOPY von
  VFAT nach EA, REN/MOVE/DEL, Neustart, CHKDSK und fsck sauber):
  `EA DATA. SF` im Stamm (versteckt+System), Sätze zu 32-Byte-Einheiten:
  'L'/0 frei, Einheiten, Verzeichnis-Startcluster (32 Bit), 8.3-Name
  (Rückverweis), Länge, Name. `ea_open` (legt beim ersten langen Namen
  an), `ea_load` (Namen eines Verzeichnisses in ein 16-KB-Kernelsegment,
  vor jeder Schleife über ein Verzeichnis – nie mitten drin, DMABUF!),
  `ea_find`, `ea_add` (freien Satz wiederverwenden, sonst anhängen),
  `ea_del`; Pflege in create/mkdir (`new_entry_n`), remove/rmdir, move.
  `vol[].vfat = 0` heißt EA-Laufwerk. AUTO beim Einhängen: EA-Datei im
  Stamm -> EA (geht vor), sonst lange VFAT-Einträge -> VFAT, sonst EA.
  `dir_cache_reset` vergisst EA-Datei und Namen (Wechsel, Neueinhängen).
  Gemischte Schreibung bei 8.3-Namen wird ebenfalls als Satz gespeichert.
  Merker jetzt auch XCOPY und MOVE; `abs_path` (util.c) schreibt nicht
  mehr groß (nur den Laufwerksbuchstaben). FAPI_ARGLEN 128 (127 Zeichen
  wie MS-DOS), COMMAND-Eingabe bis 126 Zeichen, `\b` am Zeilenanfang
  springt in vio.c in die vorige Zeile. DIR /B und /W. Stufe 4 erledigt
  (in QEMU geprüft): `apps/ufat_lfn.c` – jedes CHKDSK prüft VFAT-Ketten
  (Ordnung, Prüfsumme, direkt vor dem passenden 8.3-Eintrag) und die Sätze
  in `EA DATA. SF` (Verzeichnis + 8.3-Name vorhanden?); /F gibt Verwaistes
  frei. Tab-Ergänzung in COMMAND quotet wie bash: Namen mit Leerzeichen
  bekommen `"`, Datei mit schließendem `"`, Verzeichnis bleibt offen;
  `type "T`+Tab sucht ohne das Anführungszeichen. EDIT hat den Merker
  (in QEMU geprüft): Dateiliste als Namenspool (12 KB, `ent_off[]`),
  Anzeige 12 Zellen, länger -> 11 Zeichen + `\xAF`; Feld und Speichern
  unter mit FAPI_PATHLEN, Pfade nicht mehr groß geschrieben, Titel nur
  bei 8.3-Namen groß; `EDIT Brief an Hans.txt` nimmt wie CD den Rest der
  Zeile. Vom Nutzer in 86Box bestätigt (Dialog mit langem Namen).
  Schreibformat je Laufwerk (Entscheidung des Nutzers): `LONGNAMES=AUTO|
  VFAT|EA` in CONFIG.SYS, Vorgabe AUTO. FAT32 immer VFAT (MS-DOS 6 liest
  FAT32 ohnehin nicht, Austausch mit Windows 95/98 in beide Richtungen).
  FAT12/16: `EA DATA. SF` vorhanden -> EA; VFAT-Einträge vorhanden (beim
  Einhängen im Stamm geprüft) -> VFAT; sonst EA. Nie beide Formate auf
  einem Laufwerk (sonst wechselt eine verschobene Datei das Format, UFAT
  müsste beides prüfen). VFAT-Schreiben braucht: Kurznamen `~1`,
  Prüfsumme, zusammenhängend freie Verzeichnisplätze, lange Einträge beim
  Löschen/Umbenennen mit entfernen, CP437/850 <-> UCS-2. Die EA-Datei mit
  Rückverweis gilt damit praktisch für FAT12/16 und Disketten.

- Tunneling wie Windows 95/NT (Rückport main c49acd6, 14.12.2026):
  Programme ohne lange Namen (DOS, Win16) speichern über eine
  Zwischendatei – Original löschen oder wegbenennen, Zwischendatei auf
  den Kurznamen –, der lange Name ging dabei verloren. fat.c merkt beim
  Löschen und Wegbenennen den langen Namen (VFAT-Einträge oder EA-Satz)
  in einem gemeinsamen Platz (`tun_note`: Laufwerk, Verzeichnis,
  8.3-Name); bekommt binnen 15 s im selben Verzeichnis ein neuer oder
  umbenannter Eintrag ohne eigenen langen Namen genau diesen Kurznamen,
  erbt er ihn (`tun_take` in `new_entry_n` und `fat_move`). In QEMU
  geprüft: DEL + COPY und REN weg + COPY behalten „Brief.txt“/„Notiz.txt“,
  ein anderer Kurzname erbt nichts, `fsck.fat -n` sauber.

- Datum: 2100 ist kein Schaltjahr (Rückport main b2a5f4e, 14.12.2026) –
  Makro `SCHALT` (gregorianisch) statt `y & 3` in `apps/krb5.c`,
  `apps/tz.c` und `apps/arcutil.c` (Packprogramme); die übrigen Stellen
  von main (HPFS, REGSRV, APM, ext) folgen mit ihren Rückports.

- Dateien gleichzeitig: Leser und Schreiber schließen sich aus (FAPI_OPEN
  prüft `open_for_write`, CREATE/Anhängen `in_use`), daher können die
  Größen in den Handles nie auseinanderlaufen (geprüft: `echo >>` auf eine
  Datei, die TYPE gerade liest -> „wird gerade benutzt“). Für Protokolle
  mit `tail -f` bräuchte es Freigabemodi (wie OS/2 DENYNONE) und eine
  gemeinsame Dateigröße – erst bei Bedarf.
