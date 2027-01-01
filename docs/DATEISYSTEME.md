<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Dateisysteme, Cache, lange Namen, Unicode

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- FAT32 im Kernel, Stufe 1 (Phase 5; in QEMU mit einer per mkfs.fat -F 32
  angelegten 600-MB-Platte, Typ 0Ch, geprüft: DIR/VOL/lange Namen von
  mtools, XCOPY \DOS hin, COPY/MD/REN mit langen Namen, SHUTDOWN, fsck
  sauber, Kopien gleich): fat.c `clus_t` (32 Bit) überall, `vol[].fat16`
  0/1/2 (2 = FAT32, `IS32`), `EOC(v)`, FAT-Eintrag 28 Bit (obere 4 Bit
  bleiben beim Schreiben), Cluster-Hochwort in Byte 20/21 (`ent_clus`/
  `put_clus`; bei FAT12/16 dort 0), Verzeichnis-Cluster 0 = Stamm, bei
  FAT32 über `dirc()` auf den Stammcluster (`ROOTC` = root_lba). Ohne
  neue Felder in DGROUP: FAT32 nimmt root_lba für den Stammcluster und
  rootents für den FSInfo-Sektor; clusters/spf/hint/nfree sind 32 Bit;
  ifs_file first/cache_clus/dir_clus 32 Bit (ifsmod.h, Dateitabelle im
  Kernelsegment). Einhängen wie Linux am BPB (spf16 = 0), Spiegeln aus
  (ext. Flags Bit 7) -> nur die aktive FAT. Sauber-Bit FAT[1] Bit 27,
  FSInfo (`fsinfo`): beim ersten Schreiben frei/nächster = FFFFFFFFh,
  beim Herunterfahren gezählter Stand, wenn er gilt. Erweiterter BPB
  +28 (Bezeichnung/Seriennummer). FAT32 schreibt immer VFAT.
  IS_FATPART kennt 0Bh/0Ch, QFSInfo meldet „FAT32“ -> CHKDSK sucht
  UFAT32.EXE (gibt es noch nicht) und nennt jetzt immer das Dateisystem.
  DGROUP-Platz: der 1-KB-FAT-Cache liegt nicht mehr in DGROUP, sondern
  hinter dem DMA-Puffer (DMABUF:FCACHE_OFF = linear 8800h, Fenster 3 KB).
  Danach Code 51.330 + 37.095 + 51.526, DGROUP 64.452.
  Stufe 2 (in QEMU geprüft: CHKDSK gleich fsck, eingebaute Fehler –
  verlorene Kette, zu große Dateigröße – gemeldet und mit /F repariert,
  fsck danach sauber; FORMAT /FS:FAT32 /Q /V, XCOPY, CHKDSK, fsck und
  minfo sauber): `UFAT32.EXE` (apps/task_ufat32.c + ufat32_fmt.c) –
  eigenes Programm statt UFAT (das hält die FAT ganz im Speicher): FAT
  über 8 Sektoren Cache (`fc_get`, schreibt in alle aktiven Kopien),
  Bitmaps used/aux in DosAllocSeg-Segmenten (je 64 KB = 524.288 Cluster,
  höchstens 7 je Bitmap wegen 14 freien LDT-Plätzen -> 3,6 Mio. Cluster),
  Querverbindung: Kette davor beenden (keine Kopie wie UFAT), /F setzt
  Sauber-Bit + FSInfo. Bei über 4 GB Bytewerte in KB (`cline`). Keine
  LFN-Prüfung für FAT32. /R (`ufat32_scan.c`, wie ufat_scan.c): 32
  Sektoren am Stück über `vbuf`, bei Fehlern clusterweise; frei ->
  0FFFFFF7h, belegt -> Inhalt in freien lesbaren Cluster (`alloc_free`
  ab `fhint`, Unlesbares als Nullen), Vorgänger umhängen (`pred` über die
  ganze FAT – teuer, aber selten), erster Cluster nur Meldung; läuft vor
  count_free. In QEMU mit blkdebug geprüft (200-MB-FAT32, drei defekte
  Sektoren: in BIG.BIN verlegt – nur der Sektor genullt –, freier
  gesperrt, Dateianfang gemeldet; fsck sauber).
  UNDELETE (`ufat32_undel.c`) und DEFRAG (`ufat32_defrag.c`) wie bei
  UFAT, eingebunden in task_ufat32.c: Verzeichnisse über `u_open`/
  `u_next` als Kette (0 = Stamm = rootc), Cluster 32 Bit (`ent_first`/
  `set_first`; fat.c lässt beim Löschen das Hochwort stehen), FAT über
  fc_get/fat_flush, Belegung in `useds`, Dateisätze in bis zu 4
  DosAllocSeg-Segmenten (16.384 Dateien), Kopieren in 8-Sektor-Stücken
  über `zb`. In QEMU geprüft (200-MB-Platte, Dateien über Cluster
  65.536): /LIST, /ALL, Unterverzeichnis mit Rückfrage, drei per Skript
  zerstückelte Dateien zusammengelegt, Inhalte gleich, CHKDSK und fsck
  sauber. Dabei behoben (auch UFAT): „Dateiangaben“ zeigte immer *.*.
  FORMAT: 32 reservierte Sektoren, FSInfo 1/7, Bootsektor-Kopie 6,
  Clustergröße nach Microsoft-Tabelle, kleiner bis 65.525 Cluster
  erreicht sind, Sektoren je FAT nach der Formel der Spezifikation
  (`udiv`), Startcode nur Meldung „Kein Systemdatenträger“. Ohne /V
  fragt UFAT32 wie UFAT nach der Bezeichnung (fehlte, vom Nutzer
  gemeldet; in QEMU geprüft, mlabel/fsck sauber). Kernel:
  DosOpenDrive/DosOpenDisk mit `DRV_OPEN_LBA` (2, kombinierbar) – DosSeek-
  Stelle in Sektoren (`DASD_LBA` in f.flags), nötig über 4 GB.
  Stufe 3 (in QEMU geprüft: leere 3-GB-Platte -> FDISK „große Platten“
  J -> 3071 MB Typ 0Bh, Neustart, FORMAT D: /Q nimmt FAT32, XCOPY,
  CHKDSK, fsck sauber; SYS D:, Start nur von dieser Platte: CONFIG.SYS
  und Treiber vorgeladen, „Laufwerk C: FAT32 3071 MB“, Kopieren +
  CHKDSK + fsck sauber; Start von FAT16 unverändert): FDISK fragt bei
  Platten über 512 MB „Unterstützung für große Festplatten aktivieren
  (J/N)“ (`big`; seit 10.12.2026 ersetzt, siehe unten), dann FAT32 ab
  512 MB (`fat_type(size, end)`: 0Bh,
  hinter 1024 Zylindern 0Ch; erweiterte dann 0Fh), ohne 2-GB-Grenze
  (`fmax`), DosOpenDisk mit DRV_OPEN_LBA. FORMAT: ohne /FS bei Typ 0B/0C
  FAT32. Start: `boot/fat32boot.asm` (386-Code, 1024 Byte: Sektor 0 =
  Bootsektor ab 5Ah, lädt Sektor 2 der Partition nach 7E00 – passte
  nicht in einen Sektor; Puffer 8000h; INT 13h/42h wenn 41h es meldet,
  sonst CHS über 08h-Geometrie; aktive FAT bei Spiegeln aus). bootcode.h
  `boot_32`/`boot_32b` nur mit `#define BOOT32` (sonst W202 in UFAT);
  SYS erkennt „FAT32“ (QFSInfo), schreibt Code ab 5Ah, Sektor 2 und die
  Bootsektor-Kopie (BPB +50). preload.c: FAT32 am BPB (spf16 = 0, Sig.
  29h bei 66), Stamm als Kette, `next_clus` 28 Bit, Seriennummer bei 67
  (auch find_boot_vol); start.asm `rm_read` mit LBA-Erweiterungen
  (`geo_lba`, `geo_dap`) – damit auch FAT16-Start über 8 GB.
  rm_read nimmt CHS, solange der Sektor in 1024 Zylinder passt, 42h nur
  dahinter (vom Nutzer auf dem P3B-F gemeldet, in 86Box nachgestellt:
  Platte mit BIOS-Autoerkennung -> „0 Datei(en) vorgeladen“, „Start-
  partition nicht gefunden“ – das Award-BIOS meldete bei 42h Erfolg und
  lieferte Nullen; hdboot liest per CHS und kam durch). In QEMU mit
  Geometrie 1/2 (CHS-Grenze 1 MB) geprüft: Treiber kommen über 42h. CHS-Weg des
  FAT32-Bootsektors in QEMU geprüft, indem `mov byte [uselba], 1` im
  geschriebenen Bootsektor auf 0 gepatcht wurde (Muster C6 06 08 7B 01):
  Start mit ATDOS.SYS hinter Cluster 65.536 klappt. Testfalle:
  `mkfs.fat --offset 63` trägt 0 versteckte Sektoren ein – der Boot-
  sektor liest dann Sektor 2 der Platte und hängt (FORMAT von AT-DOS
  setzt den Wert richtig); eine von Hand angelegte MBR-Tabelle braucht
  noch Startcode (aus atdos-hd.img).
  Vom Nutzer in 86Box bestätigt: 486 mit Award-BIOS PVI-4SP3, Platte
  3072/16/63 (1585 MB) im Modus LARGE (Übersetzung ohne INT-13h-
  Erweiterungen; NORMAL sähe nur 504 MB) – FDISK, FORMAT, SYS, Start
  von der FAT32-Partition klappt. fsck merkt
  nach SHUTDOWN „Free cluster summary uninitialized“ an – FSInfo bleibt
  FFFFFFFFh, wenn der Kernel nicht gezählt hat (erlaubt).
  Sprungindex (Anlass: DOTT-CD-Fassung ohne Sprache – die 200-MB-Datei
  MONSTER.SOU wird kreuz und quer gelesen, jeder Sprung lief die FAT-
  Kette von vorn bzw. von der letzten Stelle aus durch; in QEMU auf
  FAT32 mit 512-Byte-Clustern 12 Sprünge 26 Takte, in 86Box ein
  Vielfaches): fat.c `fat_read` nimmt den nächstliegenden Startpunkt aus
  letzter Stelle (cache_clus) oder dem Index – seit 6.9 für die vier
  zuletzt so gelesenen Dateien (vorher eine) je bis zu 256 Merkpunkte
  (Cluster Nr. i << shift), beim Vorlaufen gesammelt (`skx_seek`,
  `skx_step`, `skx_note` in `kernel/dncache.c`, KTEXT4). Jede FAT-
  Änderung (fat_set) und dir_cache_reset verwirft alle. Tabelle vorn vor
  dem Namenspuffer im Segment `fat_ksel()` (EA_CSIZE + 1 KB) – die 12
  GDT-Plätze für Kernelsegmente waren voll, ein eigenes kseg_alloc
  scheiterte still. Geprüft mit SK.COM (12 Stellen einer 190-MB-Datei
  mit bekanntem Inhalt, Box über den Redirector): richtig, 1. Lauf 14
  Takte (Index aufbauen), danach 0; XCOPY + CHKDSK + fsck sauber. Der
  Index war nicht der Grund (DOTT sprach weiter nicht), siehe virtuelle
  SB: „DOTT ohne Sprache“.
  Gemerkte Suchen (6.9, `kernel/dncache.c`, 29.12.2026): 128 zuletzt
  gesuchte Namen, auch die vergeblichen, je Laufwerk und Verzeichnis. Sie
  gelten nur, solange `dn_gen` gleich bleibt. **Regel für fat.c:** wer
  einen Verzeichnissektor schreibt, nimmt `wr` (zählt `dn_gen` hoch);
  `wr0` nur für Dateidaten und für Größe/Zeit eines Eintrags. Wer am
  Dateisystem vorbei schreibt oder Laufwerke tauscht, ruft
  `dir_cache_reset` bzw. `werr_rel`. Nicht gemerkt werden Namen mit
  Zeichen ab 80h (Codepage), mit Punkt am Ende und verkürzte lange Namen.
  CONVERT (Wunsch des Nutzers, abgestimmt: zuerst FAT16 -> FAT32;
  FAT32 -> FAT16 und EA -> VFAT später): `CONVERT.EXE` (Verteiler wie
  FORMAT: CHKDSK X:, bei Fehlern Abbruch, dann `UFAT32 X: /CONVERT [/V]`,
  `apps/ufat32_conv.c`). Ablauf: alte FAT ganz in den Speicher (2
  Segmente), neue Aufteilung wie FORMAT (Clustergröße höchstens die alte,
  kleiner bis 65.525 Cluster), reservierte Sektoren ab 32 so aufgefüllt,
  dass alter und neuer Datenbeginn um ein Vielfaches der neuen
  Clustergröße auseinanderliegen -> alter Cluster p = neue Cluster
  `nmap(p)` .. +k-1 an derselben Stelle. Alte Cluster < `kclus` (künftiger
  FAT-Bereich) und der feste Stamm werden in freie Cluster von hinten
  kopiert (`rl`, `rootd`), dann prüft `cv_walk(0)` den Baum – bis zur
  Rückfrage ist nur freier Platz beschrieben. Danach: Bereich 1..
  Datenbeginn nullen, `cv_walk(1)` schreibt jeden Eintrag (auch ., ..,
  gelöschte) mit neuer Nummer und jede Kette k-fach in die FAT32 (Dateien
  auf die Größe gekürzt), `cv_ea` rechnet die Verzeichnis-Cluster der
  Sätze in `EA DATA. SF` um (Kurzname dort `EA DATA SF `!), FSInfo,
  Bootsektor (+ Kopie 6; war es der Startcode von AT-DOS: FAT32-Start-
  code, Sektor 2/8), zuletzt Partitionstyp in MBR/EBR – Partition über
  Start + Typ + Vergleich des eben geschriebenen Bootsektors finden
  (sonst traf es im Test die gleich gelegene C:-Partition). Das Sauber-
  Bit prüft UFAT32 nicht (im Betrieb immer gelöscht, CHKDSK läuft
  vorher). In QEMU geprüft (fsck sauber, Inhalte gleich): 700 MB mit
  32 reservierten Sektoren (16 -> 4 KB), 2 GB Typ 0Eh mit 1 reserviertem
  (32 -> 4 KB, -> 0Ch) und ein logisches Laufwerk 150 MB (4 KB -> 512 Byte,
  EBR 06h -> 0Bh) mit fragmentierten und gelöschten Dateien, das
  Startlaufwerk C: im Betrieb mit EA-Namen (Verweise richtig umgerechnet),
  danach Start von FAT32, XCOPY, CHKDSK; Abbruch mit N lässt FAT16 gleich.
  Vom Nutzer in 86Box bestätigt: seine Spiele-Platte (FAT16) mit CONVERT
  nach FAT32 umgewandelt. Danach zeigte FDISK (Anzeigen der Partitio-
  nierungsdaten) als System weiter „FAT“ (vom Nutzer gemeldet): `vol_info`
  las Bezeichnung und Dateisystem nur am erweiterten BPB von FAT12/16
  (26h/2Bh/36h); bei FAT32 (Sektoren je FAT bei 16h = 0) liegen sie 1Ch
  weiter (42h/47h/52h). CONVERT schrieb sie richtig – nur die Anzeige.
  In QEMU mit einer 700-MB-FAT32-Platte (Bezeichnung SPIELE) geprüft.
  EA -> VFAT beim Umwandeln (Wunsch des Nutzers: „außer in der CONFIG.SYS
  steht was anderes“; in QEMU geprüft): `apps/ufat_e2v.c` (früher ufat32_e2v.c) nach Teil B
  (neues FAT32 steht, fc_get/fat_put/clus_lba gelten): EA-Datei (bis
  64 KB) in ein Segment, je Verzeichnis mit Sätzen (`e2v_pass`, erst
  prüfen, dann schreiben) die Kette (bis 64 KB, `e2v_cl`) lesen, vor jeden
  8.3-Eintrag mit Satz die VFAT-Einträge (Prüfsumme, UCS-2 aus CP437 über
  `cp437u`), Verzeichnis wächst bei Bedarf (freie Cluster ab 2, used32),
  zurückschreiben; danach EA DATA. SF löschen (Eintrag E5h, Kette frei).
  Passt etwas nicht (Größe, Platz), bleibt alles im EA-Format. `/EA`
  (CONVERT setzt es bei `LONGNAMES=EA`; der Kernel legt LONGNAMES= aus
  der CONFIG.SYS in die Systemumgebung) lässt die Sätze stehen. fat.c:
  FAT32 nimmt EA bei LONGNAMES=EA oder bei AUTO, wenn `EA DATA. SF` im
  Stamm liegt (`lookup` beim Einhängen), sonst VFAT. Geprüft: FAT16 mit
  6 langen Namen (Ordner, Unterordner, Umlaut, gemischte Schreibung) ->
  CONVERT -> DIR zeigt sie, mtools liest die VFAT-Namen, fsck sauber,
  Inhalte gleich; mit LONGNAMES=EA bleiben sie in der EA-Datei, neue
  lange Namen landen dort, nach Neustart mit AUTO weiter sichtbar.
  Nachträglich (Wunsch des Nutzers, abgestimmt: FAT32 zuerst, Aufruf
  über CONVERT): `CONVERT X: /LFN:VFAT|EA` -> CHKDSK, dann `UFAT32 X:
  /LFN:VFAT|EA` (ufat_e2v.c, ohne Bitmaps): VFAT = `e2v_locate` +
  e2v_run wie beim Umwandeln; EA = `lfn_toea`: alle Verzeichnisse (Stamm
  + Warteschlange bis 16.383, je bis 64 KB) ablaufen, VFAT-Ketten mit
  passender Prüfsumme als Sätze (UCS-2 -> CP437 über cp437u, sonst `_`,
  gezählt) sammeln (bis 64 KB), EA DATA. SF anlegen (Kette, Stammeintrag
  06h, Datum jetzt), dann die VFAT-Einträge auf E5h; FSInfo frei =
  unbekannt. Geprüft: VFAT -> EA -> VFAT ergibt dieselben Namen (mdir
  vorher/nachher gleich), fsck sauber. Dabei behoben: kernel `ea_add`
  schrieb den Verzeichnis-Cluster nur mit 16 Bit (Bytes 4/5 blieben 0) –
  auf FAT32 hinter Cluster 65.535 hätten Sätze nicht mehr gepasst.
  Reihenfolge danach (Entscheidung des Nutzers): SVGA-Zustand der DOS-
  Boxen (erledigt, s. virtuelle VGA), ISA-PnP (erledigt, s. Busdienste),
  dann /LFN auch für FAT12/16 – erledigt (in QEMU geprüft: FAT16 mit
  6 EA-Namen in Stamm, Unter-/Unterunterordner und gemischter
  Schreibung -> VFAT (mtools zeigt alle, fsck sauber) -> EA -> VFAT,
  mdir vorher/nachher gleich; FAT12-Diskette mit langem Namen nur im
  Unterordner): `ufat_e2v.c` gilt für UFAT und UFAT32, der Gastgeber
  setzt `E2V_FIXROOT` (fester Stamm root_lba/rootents: `e2v_dread`
  liest ihn, `e2v_slba` rechnet Sektoren, er wächst nicht – passt die
  VFAT-Kette nicht, bleibt alles EA), `E2V_USED(d)`, `ENT_CLUS(e)`
  (FAT12/16 nur Byte 26/27 – OS/2 legt bei 14h den EA-Verweis ab). UFAT
  hatte Platz genug (Code 15 KB, Daten 43 KB; „knapp an 64 KB“ galt
  vor der Trennung von Code und Daten). CONVERT nimmt UFAT.EXE für
  „FAT“. Steht danach kein langer Name im Stamm, erkennt AUTO das
  Laufwerk beim Einhängen als EA (Kernel prüft nur den Stamm) – UFAT
  rät dann zu `LONGNAMES=VFAT`.
  Große Ordner (vom Nutzer in 86Box gemeldet: `CONVERT F: /LFN:EA` auf
  einer 2-GB-FAT16 mit 32-KB-Clustern, 5.268 Dateien -> „Verzeichnis
  über 64 KB oder Lesefehler“): ufat_e2v.c hielt jedes Verzeichnis und
  EA DATA. SF in je einem Segment – bei 32-KB-Clustern scheiterte schon
  ein Verzeichnis mit zwei Clustern. Jetzt Puffer über bis zu acht
  Segmente, geholt bei Bedarf (`hpn`/`hp`/`ep`, `E2V_NS`/`E2V_NE`):
  Verzeichnisse und EA-Datei bis 512 KB, Sätze über `eget`/`eput` (ein
  Satz darf eine Segmentgrenze kreuzen, ein Kopf nicht). Je Verzeichnis
  erst die Liste seiner Sätze (`e2v_dlist`, Segment `e2v_dl`) – vorher
  lief jede Suche über die ganze EA-Datei (bei 5.000 Namen ~25 Mio.
  Vergleiche); e2v_pass markiert behandelte Verzeichnisse mit Bit 7 des
  Satztyps (danach gelöscht). Gelöschte Einträge (E5h) fallen beim
  Neuaufbau eines Verzeichnisses weg (nach /LFN:EA stehen dort die alten
  VFAT-Einträge). In QEMU geprüft: FAT16 mit 32-KB-Clustern, Ordner mit
  1.500 langen Namen (~140 KB) + japanischer Name -> EA -> VFAT, mdir
  gleich, fsck sauber.
  Kernel dabei (zweiter Fehler, gleiche Ursache): der EA-Namenscache je
  Verzeichnis war 16 KB im Segment von fat_ksel – in diesem Ordner
  zeigte DIR nur 362 Namen lang, der Rest als `LAN~1495.TXT`. Jetzt
  eigene Stücke zu 64 KB (bis 8 = 512 KB, `eac_pg`/`eac_used`), alle über
  einen Selektor `eac_sel` (set_desc legt ihn um, `eac_map`), geholt bei
  Bedarf, Stücke über dem ersten beim nächsten ea_load wieder frei; das
  Segment von fat_ksel schrumpft um 16 KB (SKX_OFF 0). Geprüft: DIR
  zeigt alle 1.500 lang, CHKDSK/fsck sauber. DGROUP 65.412.
  Dabei behoben: CMD-Umleitung `>
  "Name mit Leerzeichen"` (take_name kannte keine Anführungszeichen).
  FAT32 -> FAT16 (Wunsch des Nutzers, 16.11.2026; in QEMU geprüft mit
  einer 300-MB-FAT32-Partition von mkfs.fat, 4-KB-Cluster -> 8 KB, 139
  Dateien in 6 Verzeichnissen, VFAT-Namen und – nach `CONVERT /LFN:EA` –
  EA-Namen in Unterordnern: 133 Einträge verlegt, CHKDSK sauber, DIR zeigt
  die langen Namen, fsck sauber, alle Inhalte gleich, Typ 0Ch -> 0Eh):
  `CONVERT X: /FS:FAT16 [/V]` -> CHKDSK, dann `UFAT32 X: /TO16`
  (`apps/ufat32_to16.c`). Je k = 2^kj alte Cluster werden ein neuer an
  derselben Stelle (Gruppe ab Cluster 2), der Datenbeginn rückt m
  Gruppen in den alten FAT-Bereich, alter Cluster p = 2 + m + (p-2)/k.
  Teil A (FAT32 bleibt gültig, unterbrechbar): Sätze aller Einträge
  (`struct trec`, 6 Segmente, 21.840), Besitzer je Gruppe (`osegs`);
  was nicht in ganzen eigenen Gruppen liegt, wird wie DEFRAG in freie
  Gruppen kopiert (`t_move`: Daten, Kette, Eintrag, `.`/`..` und Lage
  der Kindereinträge, `ea_fix` für die Verzeichnis-Cluster in EA DATA.
  SF, alte Kette frei; Verzeichnisse bis 256 Gruppen). Teil B: FAT16 im
  Speicher (dieselben Segmente), alle Einträge und EA-Sätze umgerechnet
  (Hochwort 0), Rest der letzten Gruppe eines Verzeichnisses genullt,
  FATs, Stamm (512 Einträge, eigenes Segment – DGROUP war voll),
  Bootsektor (war es der Startcode von AT-DOS: FAT16-Startcode, sonst
  „Kein Systemdatenträger“), Partitionstyp. Mehr als 512 Stammeinträge
  oder über ~2 GB -> Abbruch ohne Änderung. Dabei behoben (eigener
  Fehler, vor dem Commit): Kurzname `EA DATA SF ` falsch geschrieben ->
  EA-Sätze der Unterordner nicht umgerechnet (CHKDSK: 49 verwaiste).
  Nicht geprüft: Startlaufwerk im Betrieb, Start danach von FAT16.
  Danach (Wünsche/Meldungen des Nutzers, in QEMU geprüft): `/FS:` und
  `/LFN:` zusammen – nach /TO16 ruft CONVERT `UFAT X: /LFN:x`, nach
  /CONVERT mit /LFN:EA `UFAT32 X: /LFN:EA` (VFAT-Namen der Quelle nach
  EA); „schon EA“ ist kein Fehler mehr (rc 0). Rückwandlung direkt nach
  CONVERT ohne Neustart scheiterte („nur Typ 0Bh/0Ch“): der Kernel liest
  den Partitionstyp nur beim Start, DosQFSInfo meldete noch 0Eh. Jetzt
  zählt das Dateisystem, `pt_patch` sucht jeden FAT-Typ (04/06/0B/0C/0E)
  mit passendem Start + Bootsektor und nimmt den neuen Typ aus dem
  gefundenen (0C/0E -> 0C bzw. 0E). `/LFN:EA` ohne VFAT-Namen legt eine
  leere `EA DATA. SF` an (Cluster 0, Größe 0 – ea_add hängt an) als
  Merker für AUTO (vom Nutzer gemeldet: auf FAT32 nahm AUTO sonst VFAT).
  Kernel liest den Partitionstyp jetzt selbst neu (Anregung des Nutzers:
  „wie Linux“): fat.c `pt_reread` in `vol_reset` (nach jedem Entsperren
  von DosOpenDrive – CHKDSK, CONVERT, FORMAT) sucht in MBR und EBR-Kette
  den Eintrag mit dem Startsektor des Laufwerks und übernimmt den Typ
  (nur Partitionen fester Platten, keine Disketten/Loops/Wechselplatten).
  In QEMU geprüft: FAT32 -> FAT16 -> FAT32 ohne Neustart (der zweite
  Schritt scheiterte vorher an „Unbekannter Partitionstyp“), Typ 0Ch,
  fsck sauber, Inhalte gleich.
  Umwandeln beim Neustart wie NT (Wunsch des Nutzers; bei ihm ging C:
  schon direkt, weil nichts offen war – nötig, wenn SWAPPER.DAT oder
  LOOP= auf dem Laufwerk liegen; in QEMU mit 16 MB und Auslagerungsdatei
  auf C: geprüft: FAT16 -> FAT32 -> FAT16, je Start danach von C:, fsck
  sauber): CONVERT `need_lock` prüft vor CHKDSK die Sperre, scheitert
  sie, „beim nächsten Neustart umwandeln (J/N)“ -> Zeile `X: /CONVERT
  [/FS:..] [/LFN:..]` in X:\AUTOCHK.LST des Startlaufwerks. Kernel
  `conv_pending` (kmain, vor swap_boot) liest die Liste: steht /CONVERT
  darin, bleiben Auslagerungsdatei und LOOP= zu. CMD /P `autochk` macht
  daraus `CONVERT X: ... /AUTO` (CONVERT reicht /AUTO an UFAT/UFAT32
  weiter: alle Fragen Ja), danach DosShutdown(1).
  ATSYS entfällt für FAT32 (MS-DOS kennt kein FAT32). REN: konnte gar
  keine Platzhalter (auch nicht auf FAT16) – jetzt wie MS-DOS
  (`cmd_ren`: Treffer erst sammeln, 4 KB, dann `ren_pat` – ? nimmt das
  Zeichen an der Stelle, * den Rest des Teils; in QEMU geprüft: `ren
  c*.exe *.bak`, `ren co*.bak xy*.old`). Muster wie MS-DOS: `langer*`
  trifft nur Namen ohne Endung (Name und Endung getrennt). `hdboot.asm` folgt der FAT-Kette, ATSYS/SYS
  kopieren in Stücken – beide ohne feste Grenze.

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
  Seit 6.10 mit den Treibern der VMs bis 64 (`docs/OPTIMIERUNG.md`
  „Plattenaufträge über 8 KB“).
  Seit 12.12.2026 (6.6) bis 16 Sektoren: mehr als 4 (DMABUF) liest
  `hd_ra` (cdra.c, KTEXT4) in einen eigenen 8-KB-Puffer unter 16 MB und
  legt alle in den Cache (`kf_bc_fill`); `fat_read` liest dafür über
  folgende Cluster hinweg voraus, solange sie in der FAT aufeinander
  folgen und die Anforderung sie braucht. Anlass: PowerPoint 4 lädt mit
  4 MB verworfene Codesegmente aus POWERPNT.DLL nach, bei 1-KB-Clustern
  bisher ein Befehl je Cluster (QEMU, neue Folie: 2986 Plattenbefehle
  mit Schreiben, jetzt 1447; MD5 von POWERPNT.DLL/EXE und ATSERIF.TTF gleich, fsck sauber).
  Verzögertes Schreiben für Festplatten (s Sekunden, Vorgabe 5, 0 =
  sofort): `blk_write` legt nur in den Cache; geschrieben wird beim
  Verdrängen, nach Ablauf der Frist (`bc_due`: am Ende jedes FAPI-Aufrufs
  mit Sperre und in `sleep_ticks`, also auch beim Warten auf Tasten) und
  in `blk_flush` (SHUTDOWN, Strg+Alt+Entf, Entsperren nach CHKDSK/FORMAT/
  FDISK).
  Seit 23.12.2026 schreibt der Leerlauf (`sleep_ticks`) nach der Frist,
  aber nicht neben einem Task, der gerade rechnet (`others_ready`), auch
  wenn die Oberfläche an ihrer leeren Schlange wartet (`idle_write`;
  auf 5.x blieben Daten dort beliebig lange nur im Speicher), und das Ende
  eines FAPI-Aufrufs erst nach der doppelten Frist (`bc_late`): sonst
  zahlte ein Programmstart für die Daten davor. Ungeschrieben bleiben
  Daten auf einem ausgelasteten Rechner damit bis zu 10 statt 5 s
  (Vorgabe `CACHE=n,5`), im Leerlauf wie bisher; ohne Frist, sobald
  mehr als die Hälfte des Caches wartet (`bc_full`, 30.12.2026). `bc_since` rückt mit jeder
  Runde von `bc_flush_some` nach.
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
  Fehler behoben (16.12.2026, Fund beim PowerPoint-Profil in 86Box):
  `bc_flush_some` zählt Fehlgriffe über Aufrufe hinweg und setzt nach
  einer ganzen Runde ohne Fund `bc_ndirty` auf 0. Wurde ein Block erst
  geändert, nachdem die Runde an ihm vorbei war, galt er als gesehen und
  blieb bis zum nächsten Schreiben nur im Speicher – nach dem Abschalten
  fehlten Teile einer Minuten vorher kopierten Datei (Cluster voller
  Nullen, Verzeichnis und FAT stimmten). Jetzt beginnt jedes verzögerte
  Schreiben die Runde neu, ein Block mitten im Schreiben zählt nicht als
  Fehlgriff. Geprüft: QEMU (Kopien, dann hart beendet: alle gleich, fsck
  sauber), 86Box 386DX/40 4 MB (Kopie unter PowerPoint, 30 s später
  abgeschaltet: vollständig).
  Vorbereitung dynamischer Cache (Wunsch des Nutzers, für 6.0): Daten in
  Stücken zu 16 KB (`bc_unit[]`, 8 Blöcke je Stück, `BC_LIN(i)`), nicht
  mehr am Stück; fehlende Stücke = Blöcke mit dev -2. mem.c ruft bei
  Platzmangel `mem_reclaim` (= `bc_reclaim`: saubere Stücke von hinten
  freigeben, nur Tabellen, keine Plattenzugriffe – mem_alloc kommt auch
  ohne Kernelsperre), `bc_regrow` holt sie in `sleep_ticks` zurück (seit 28.12.2026 auch
  aus der ruhenden Oberfläche ohne verzögerte Daten, `bc_short`) (etwa
  jede Sekunde, 256 KB bleiben frei; `bc_growing` verhindert Rückruf in sich
  selbst). MEM zeigt die aktuelle Größe. In QEMU geprüft (3 MB, CACHE=
  1536, TASKB: Cache 1.536 -> 1.472 KB, danach wieder 1.536; XCOPY,
  SHUTDOWN, fsck sauber).
  Dynamischer Cache (6.0, Wunsch des Nutzers; in QEMU geprüft): `CACHE=
  kb,s,max` – kb Mindestgröße (`bc_minch`), Tabellen für max (ohne
  Angabe RAM/2, höchstens 8 MB = BC_MAXCH), `bc_regrow` (alle 5 s, bis
  1 MB je Durchgang) wächst über die Mindestgröße nur, solange `bc_rsv`
  (RAM/8, 512 KB–4 MB) frei bleibt; bc_reclaim gibt wie bisher saubere
  Stücke ab. `mem_avail_kb()` = frei + Cache über der Mindestgröße –
  v86.c nimmt es (Thunk `kf_mem_avail_kb`) für DPMI 0500h, XMS-Tabelle,
  CMOS, EMS-Grenzen; load_img (geparkte Boxen) ebenso. DosCacheInfo mit
  CX = Größe liefert min_kb/max_kb (`CACHEINFO_V50` = 14 für CX = 0),
  MEM zeigt „verfügbar“ und die Spanne. Geprüft: 16 MB -> Cache wächst
  auf 7.920 KB; 4 MB -> 1.776 KB, zwei Boxen per START (1.656 KB) ->
  Cache 1.344 KB, frei 8 KB, verfügbar 1.096 KB, XCOPY \DOS dabei,
  SHUTDOWN, fsck sauber, Inhalte gleich. Vom Nutzer in 86Box (386,
  4 MB) bestätigt: Cache wächst auf 1.856 KB, mit zwei Boxen (1.800 KB)
  schrumpft er auf 1.312 KB, frei 12 KB, verfügbar 1.068 KB.
  Suche nach verzögert Geschriebenem (03.12.2026): `bc_flush_some` sieht
  je Aufruf höchstens 256 Einträge an (`BC_FSCAN`, Zähler `bc_fmiss` über
  Aufrufe) – vorher lief sie bei wenigen geänderten Blöcken in einem
  FAPI-Aufruf über den ganzen Cache (8 MB: ~40 ms auf dem 386, bezahlt
  vom zufälligen Aufrufer, z. B. der GUI). Geprüft QEMU + 86Box 386DX/40.
  Seiten statt 16-KB-Stücke und bis 32 MB (25.11.2026, Auftrag des
  Nutzers): Einheit ist eine Seite (2 Blöcke), ihre Nummer steht im
  geraden Eintrag (`struct bce.pg`, 14 Byte; `bc_unit[]` in DGROUP
  entfällt, DGROUP 2 KB kleiner), Einträge in bis zu 4 Kernelsegmenten zu
  je 4.096 (`bc_esel[]`, `bc_e(i)`), Hash-Köpfe im ersten dahinter
  (`bc_hoff`); `BC_MAXKB` 32768, ohne CACHE= höchstens RAM/2. Seiten holt
  `mem_alloc_top` (mem.c, von oben abwärts, `hint_top`) – so liegt der
  Cache oben und was er abgibt, grenzt an die Programmsegmente. Dabei
  gefunden (älter): wartete `mem_alloc_low` (ISA-DMA, unter 16 MB), gab
  der Cache Stück um Stück auch Speicher über 16 MB ab und lief leer
  (mit CACHE=24576 bei 128 MB blieben 15 MB) – jetzt `mem_low_req`:
  dann nur Seiten unter 16 MB. Geprüft: QEMU 128 MB mit CACHE=24576
  (24 MB beim Start, alle 4 Segmente benutzt, 20 MB COPY/FC, XCOPY,
  CHKDSK, fsck sauber), 16 MB, isapc 4 MB mit zwei Boxen (Cache 824 ->
  696 KB, Kopien gleich), 86Box 386DX/40 mit 20 MB und AHA-154x (Cache-
  Seiten über 16 MB, COPY/FC, XCOPY, fsck sauber).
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
  `mod_namepath` im Kernel. UDF (DVD, ab 1996) als eigenes `UDF.IFS` –
  zeitlich DOS 6.0/7.0.
  ISO 9660:1999 und Rock Ridge erledigt (in QEMU geprüft mit genisoimage:
  `-R`, `-iso-level 4 -D`, `-J -joliet-long -R` und ohne alles; Baum mit
  206-Zeichen-Namen, UTF-8-Namen (Größe, Griechisch), `Neuer Ordner`,
  10 Ebenen tief: DIR /B, DIR "d:\neuer ordner", TYPE der tiefen Datei,
  XCOPY D:\ C:\CDT\ /S /E – der griechische Name steht auf dem EA-
  Laufwerk als W-Satz im Original): `mount` wählt Joliet vor dem EVD
  (Deskriptor Typ 2, Version 2 = ISO 9660:1999, Namen bis 207 Byte ohne
  `;1`) vor Rock Ridge (SP BE EF am Anfang des System Use im "." des
  Stamms, `sp_skip`) vor reinem ISO. `lng` = lange Namen (8.3-Ersatz-
  namen, uni_tell), `bytes` = Namen als Bytes -> `name_bytes`: gültiges
  UTF-8 (2/3 Byte, 4 Byte -> `_`) sonst Latin-1, dann uni2cp wie Joliet.
  Rock Ridge (`su_parse` hinter Name + Füllbyte + sp_skip): NM-Teile
  sammeln (ohne CURRENT/PARENT), CE-Fortsetzungen (bis 4) und CL
  (verlegtes tiefes Verzeichnis: Größe aus dessen "."-Eintrag) liest
  `getent` nach und lädt danach den Verzeichnisblock wieder in den
  DMA-Puffer; Einträge mit RE fallen weg, `rr_moved` im Stamm ist
  versteckt. Rechte (PX), Zeiten (TF) und Links (SL) bleiben unbenutzt.
  Joliet geht vor Rock Ridge (Entscheidung beim Bau, wie Windows): auf
  CDs mit beidem kürzt Joliet lange Namen auf seine Grenze (64 bzw. 103
  Zeichen mit -joliet-long). Modul danach 6,1 KB.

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

- Tunneling wie Windows 95/NT (10.12.2026, 6.6): Programme ohne lange
  Namen (Win16-Office, DOS) speichern über eine Zwischendatei – Original
  löschen oder wegbenennen, Zwischendatei auf den Kurznamen umbenennen –,
  der lange Name ging dabei verloren. fat.c merkt beim Löschen und
  Wegbenennen den langen Namen (VFAT-Einträge oder EA-Satz) in einem
  gemeinsamen Platz (`tun_note`: Laufwerk, Verzeichnis, 8.3-Name);
  bekommt binnen 15 s im selben Verzeichnis ein neuer oder umbenannter
  Eintrag ohne eigenen langen Namen genau diesen Kurznamen, erbt er ihn
  (`tun_take` in `new_entry_n` und `fat_move`), der Platz wird dabei
  verbraucht. In QEMU geprüft (EA und VFAT): REN weg + neue Datei auf den
  Kurznamen, DEL + COPY auf den Kurznamen behalten den langen Namen, ein
  anderer Kurzname erbt nichts; fsck.fat sauber.
- Dateien gleichzeitig: Leser und Schreiber schließen sich aus (FAPI_OPEN
  prüft `open_for_write`, CREATE/Anhängen `in_use`), daher können die
  Größen in den Handles nie auseinanderlaufen (geprüft: `echo >>` auf eine
  Datei, die TYPE gerade liest -> „wird gerade benutzt“). Für Protokolle
  mit `tail -f` bräuchte es Freigabemodi (wie OS/2 DENYNONE) und eine
  gemeinsame Dateigröße – erst bei Bedarf.

- `COUNTRY=` richtig auswerten (Wunsch des Nutzers, ohne Vorrang – es
  gibt auch andere Länder): heute nimmt der Kernel die Zeile nur an, AT-DOS
  ist fest deutsch, die Box fest `COUNTRY=049,437` (freedos/CONFIG.SYS).
  Ziel: Land aus der CONFIG.SYS für Datum/Zeit/Zahlen/Währung in CMD und
  den Werkzeugen (FAPI-Abfrage wie OS/2 DosGetCtryInfo) und an die Box
  weiterreichen.
  Stufe 1 (Land) erledigt (in QEMU geprüft: `COUNTRY=001,437` -> DIR
  `11/12/2026  06:54p  2,315`, DATE fragt „(MM/TT/JJ)“, TIME 12 h,
  `command /c date` in der Box „mm-dd-[cc]yy“; `SET COUNTRY=046` -> DIR
  `2026-11-12  18.54  2 315`, DATE „(JJ-MM-TT)“): statt eines FAPI-
  Aufrufs (DGROUP des Kernels hat noch ~70 Byte) legt der Kernel
  `COUNTRY=nnn` wie LONGNAMES= in die Systemumgebung – jede Sitzung erbt
  es und kann es mit SET ändern. `apps/country.h` (per #include) hat die
  Tabelle wie MS-DOS 5/6 (27 Länder: Datumsfolge/-trenner, Zeittrenner,
  12/24 h, Tausender/Dezimal, Währung, übliche Codepage), `ctry_init`
  (Vorgabe 049), `ctry_date` (4-stelliges Jahr), `ctry_time`, `ctry_dpat`;
  `CTRY_MIN` nur Tabelle/Trenner. Benutzt von CMD (DIR, DATE mit Umordnen
  der Eingabe, TIME, PROMPT $D/$T, Tausendertrenner in put_numx) und FM
  (Datumsspalte, Größen). Box: `BOX_READ` ersetzt im gelesenen Sektor des
  Startabbilds `COUNTRY=049,437,` durch das Land (`box_ctry`, Datei
  bleibt unverändert) – FreeDOS lädt es aus seiner COUNTRY.SYS.
  Stufe 2 (Codepages, Unicode Stufe 2) erledigt (in QEMU geprüft mit
  `CODEPAGE=850,437`: CHCP zeigt „850“ und „850 437“, TYPE einer Datei mit
  9Dh/D5h zeigt unter 850 Ø/ı, unter 437 ¥/╒; der VFAT-Name „Øre
  Test.txt“ einer Diskette erscheint unter 850 richtig, unter 437 als
  `_re Test.txt`; `CHCP 852` ohne Vorbereitung abgelehnt; XCOPY auf das
  EA-Laufwerk C: legt für ihn einen W-Satz an, fsck sauber; die Box
  startet mit `COUNTRY=049,850`): wie OS/2 `CODEPAGE=850,437` (bis
  `NCP` 4, erste gilt beim Start), systemweit (der Zeichensatz der Karte
  gilt für alle Sitzungen). Zeichensätze `freedos/cp/CPnnn.FNT` (6.400
  Byte: 8x16, 8x8, Unicode 80h–FFh; tools/mkcp.py aus den UPX-gepackten
  CPI-Dateien von FreeDOS cpidos 3.0a, GPL v2 – mit upx -d entpacken,
  Herkunft in freedos/README.txt; nur auf atdos-hd.img, auf der Diskette
  fehlt der Platz) -> `\DOS\SYSTEM`. kernel.c `cp_load` (vor der Shell,
  Startlaufwerk eingehängt) liest sie in ein Kernelsegment `cp_sel`,
  `cp_set` setzt `cp_utab` (aktive Tabelle, fat.c) und `cp_fontlin`
  (vio.c `load_font` nimmt dann die Datei statt des ROM) und ruft
  `vio_refont` (hw_lines = 0, redraw). FAPI 56h `FAPI_CODEPAGE`
  (DosGetCp/DosSetCp/DosCpList), CMD `CHCP` (ohne Zahl: aktiv +
  vorbereitet). fat.c: cp2uni/uni2cp über die aktive Tabelle; Sätze `L` in
  EA DATA. SF sind fest CP437 – ea_load rechnet sie über Unicode in die
  aktive Codepage um (Unpassendes `_` mit UTF-16 wie ein W-Satz), ea_add
  schreibt `L` in CP437 oder, wenn ein Zeichen dort fehlt, `W` aus der
  Codepage (`uni437`, `w437`). 8.3-Kurznamen bleiben wie bei MS-DOS
  Bytes der OEM-Codepage. ISO9660.IFS holt die Tabelle bei jedem
  Einhängen über den neuen DevHlp `DH_CPTAB` (21: BX 0 Selektor, 1
  Offset, Selektor 0 = 437). Box: BOX_READ setzt auch die Codepage in
  `COUNTRY=049,437,` ein. DGROUP danach 65.528 Byte (8 frei!) – vor
  weiteren Daten im Kernel erst Platz schaffen. Codepage je Sitzung
  erledigt (11.12.2026, unten).
  CHCP wirkt sofort auf alle Namen (vom Nutzer gemeldet: griechische
  Namen nach Neustart + CHCP 737 weiter `____`; in QEMU mit Joliet-CD
  `genisoimage -input-charset utf-8 -J` und CODEPAGE=850,737 geprüft):
  ea_load merkt die Tabelle (`ea_ctab`) und rechnet bei anderer
  Codepage neu um; ISO9660.IFS holt die Tabelle bei jedem Aufruf statt
  nur beim Einhängen. name_for: Bytes über 7Fh, die in CP437 nicht
  dasselbe Zeichen oder ein Kleinbuchstabe sind (`oem83`), bekommen
  einen langen Eintrag/EA-Satz – vorher landete „Ελλάδα“ unter 737 als
  8.3-Name mit rohen 737-Bytes (unter 850 dann `äóóßøÿ`).
  FM-Rahmen unter 850 (vom Nutzer gemeldet: Ð, Ã, Â statt ╤ ╟ ╢):
  gemischte Rahmenzeichen nur unter 437, 737, 860–863, 865, 866
  (`cp437()` in task_fm.c), sonst ╦ ╠ ╣. Die anderen Programme benutzen
  solche Zeichen nicht (grep nach B5–B8, BD, BE, C6, C7, CF–D8).
  Verzeichnisse lesen (vom Nutzer gemeldet: DIR eines alten Windows-
  Verzeichnisses in der Box auf dem 386DX/40 sehr langsam): fat_readdir
  lief für jede Nummer ab Eintrag 0 – DIR über n Dateien kostete n²/2
  Einträge, in der Box doppelt (der Redirector fragt want - 1 nach). Jetzt
  Lesemerker `rd_drive/rd_dir/rd_want/rd_i0/rd_i1`: dieselbe oder die
  nächste Nummer geht an der gemerkten Stelle weiter; MARK (jede Änderung)
  und dir_cache_reset vergessen ihn. In QEMU: DIR über 800 lange Namen in
  CMD vollständig.
  Vom Nutzer in 86Box bestätigt (14.11.2026, Build nach 8e56ded): DIR im
  alten Windows-Verzeichnis (386DX/40) in CMD und Box deutlich schneller;
  griechische Namen nach Neustart + CHCP 737 (Joliet-CD, groß und klein);
  FM-Rahmen unter 850; ebenso die übrigen Fehlerbehebungen dieses Tages:
  P3B-F startet mit automatisch erkannter Platte (rm_read CHS zuerst),
  DOOM 1.9 in einer Box mit COMMAND startet nach dem Beenden nicht mehr
  neu, gebundenes EDIT danach normal, SB 1.0 spielt durch (find_irq),
  DOSKEY /MACROFILE mit `doskey name=text`-Zeilen, MSD in der Box zeigt
  XMS/EMS. Unter CHCP 737 erscheinen die festen deutschen Umlaute der
  Meldungen griechisch („DatentrEger“ – 84h ist dort Ε): erwartet, die
  Texte sind CP437 (mehrsprachige Programme, s. unten).
  Tastaturbelegungen je Codepage erledigt (Wunsch des Nutzers; in QEMU
  geprüft mit `CODEPAGE=850,865,852`: DK unter 850 æ ø å Æ Ø Å ½ @ [ |,
  Feststelltaste macht Æ/Ø, unter 437 meldet KEYB 5 fehlende Zeichen;
  `KEYB SV,865`; PL unter 852 ą ł ż Ą Ł Ż ó Ó ś Ś mit AltGr, Umschalt+
  AltGr und Feststelltaste; Ó in CMD, EDIT und in der Box): `.KBL`
  Version 2 = "KBL" 02h, Kennung, 4 × 90 Worte Unicode (normal, Umschalt,
  AltGr, Umschalt+AltGr), 728 Byte (`KBL2_SIZE_BYTES`); Version 1 (CP437,
  3 Ebenen) bleibt gültig, die eingebaute GR (kbd_gr.h) ist Version 1.
  kbd.c: Belegung nicht mehr in DGROUP (276 Byte frei, DGROUP 65.252),
  sondern im Kernelsegment `kbd_sel` (Kopf, 4 × 90 abgeleitete Bytes, 4 ×
  90 Worte Vorlage); `kbd_derive` setzt die Bytes über `cp_from_uni`
  (fat.c, aktive Tabelle; § und ¶ fallen auf 15h/14h zurück) und zählt,
  was fehlt – cp_set ruft es bei CHCP. `up_uni` (Feststelltaste: Latin-1,
  Latin Extended-A, griechisch, kyrillisch); AltGr + Umschalt nimmt die
  vierte Ebene, sonst die dritte. FAPI KbdSetLayout -> Zahl der
  fehlenden Zeichen. mkkbl.py: US, GB (aus den CP437-Tabellen), FR, SP,
  IT, DK, NO, SV, PL ohne Tottasten (Akzente sind Zeichen), kein € (keine
  Codepage hier hat es). KEYB: `KEYB xx,nnn` stellt vorher die Codepage
  um. Lehre: E0h ist in 852 (Ó) und 737 (ω) ein Buchstabe, aber auch die
  Kennung grauer Tasten – graue Tasten haben immer Scancode 47h–53h:
  `KEY_EXT(c, sc)` in fapi.h statt `c == 0 || c == 0xE0` (CMD, EDIT, FM,
  LESS, MSD, TASKMAN, Stub); die Box gibt ein getipptes E0h wie Alt+224
  mit AH = 0 (FreeCOM hielt es sonst für eine graue Taste). Dabei
  behoben: die Box-CONFIG.SYS bekam `COUNTRY=049,852` – das Paar kennt
  die COUNTRY.SYS von FreeDOS nicht („could not find country info“);
  `box_cp` gibt der Box nur Paare, die es dort gibt, sonst 850.
  Codepage je Sitzung wie OS/2 erledigt (11.12.2026): `cp_ses[NSES]`
  (kernel.c, Index in `cp_list` + 1, 0 = 437) statt einer Codepage für
  alle. CHCP (FAPI 56h) liest und setzt die Codepage der Sitzung des
  Aufrufers; neue Sitzungen bekommen in `vio_open` die Vorgabe
  (`cp_defi`, erste aus `CODEPAGE=`), DosExecPgm mit eigener Sitzung
  (START) erbt sie wie die Zeilenzahl. Was die Karte gerade hat, merkt
  `cp_hwi`: `vio_focus` ruft beim Wechsel `cp_hw` (Zeichensatz
  `cp_fontlin`, Tastentabelle `cp_ktab` + `kbd_derive`) und setzt
  `hw_lines = 0`, redraw lädt den Zeichensatz; CHCP in der Sitzung vorn
  stellt sofort um, im Hintergrund erst beim Wechsel. Dateinamen: fat.c
  `cp_tab()` liefert die Tabelle der Sitzung des laufenden Tasks (auch
  für ISO9660.IFS über `DH_CPTAB`, die Box über ihre Sitzung) – sicher,
  weil Dateioperationen die Kernelsperre halten; `ea_ctab` rechnet den
  EA-Cache bei anderer Tabelle neu um. Tasten (`cp_from_uni`) folgen
  der Sitzung vorn, KEYB bleibt systemweit. Box: `BOX_READ` trägt die
  Codepage der Box-Sitzung ein. Textsitzungen im Fenster der GUI zeigen
  weiter den Zeichensatz der GUI-Sitzung (VW_FONT). DGROUP +36 Byte.
  Geprüft in QEMU (`CODEPAGE=850,437,737`): Sitzung 1 850 (TYPE zeigt
  ØıÓ, DIR „Øre.txt“, griechischer Name `______`), START CMD erbt 850,
  dort CHCP 737 (DIR „Ελλάδα.txt“, TYPE ζ╒ω), START aus ihr erbt 737,
  Alt+Esc zurück: Sitzung 1 wieder 850 im Bild und bei CHCP; ä/ü/Ü
  unter 850 auf der Tastatur, unter 737 nichts (fehlen dort); `COMMAND
  /C VER` in der Box. 86Box `asus386` 386DX/40 4 MB, Cirrus GD5434:
  Sitzung 2 mit 737 (griechische Namen), Alt+Esc zu Sitzung 1 mit 850
  und zurück, Zeichensatz jeweils richtig.

- Unicode (Wunsch des Nutzers, abgestimmt in drei Stufen): (1) Datei-
  namen verlustfrei, bald: heute wird jedes Zeichen außerhalb CP437 beim
  Lesen eines VFAT-Namens zu `_` (`lat2cp`) und so auch ins Ziel kopiert;
  der Kernel soll die UCS-2-Namen beim Kopieren/Umbenennen/Verschieben
  unverändert weiterreichen, Programme bekommen weiter die CP437-Fassung.
  EA-Format: Sätze in `EA DATA. SF` speichern den Namen heute als CP437 –
  neues Satzformat mit Kennbyte und UTF-16/UTF-8, bevor viele Platten mit
  EA-Namen unterwegs sind (alte Sätze weiter lesbar). (2) Codepages in
  6.x wie MS-DOS 5/6 und OS/2, zusammen mit `COUNTRY=`: `CHCP` 437/850/
  852 … wirklich umschalten, Zeichensatz laden (`load_font`),
  Umwandlungstabelle UCS-2 <-> Codepage im Kernel. (3) Unicode-
  Schnittstellen für Programme (W-Aufrufe wie Win32) erst mit 7.0 und
  der Grafikoberfläche – der VGA-Textmodus hat nur 256/512 Zeichen.
  Zeitlinie: NT 3.1 (1993) Unicode, OS/2 blieb bei Codepages.
  Stufe 1 erledigt (in QEMU geprüft: FAT16 mit per mtools angelegten
  Namen – 日本語.txt, Ελλάδα 2026.txt, α░β Test.txt, Кириллица\Привет
  мир.txt – per XCOPY auf FAT32 (VFAT) und FAT16 (EA), MOVE in einen
  Unterordner, COPY *.txt, Joliet-CD (genisoimage -J) -> FAT32: mtools
  zeigt überall die Originale; CHKDSK sauber, CONVERT F: /LFN:VFAT ->
  /LFN:EA -> /LFN:VFAT mit gleichem mdir, fsck sauber). Aufbau (fat.c):
  Tabelle `cp_uni` (ganze CP437, ersetzt lat2cp – vorher wurden auch
  CP437-Zeichen außerhalb Latin-1 beim Schreiben zu `_`), `uni2cp`.
  Namensgedächtnis im Kernelsegment von fat.c (`UNI_KSIZE`, hinter EA-
  Namenspuffer und Sprungindex): je Task (+1 für current < 0) Mitschrift
  `UNI_CAP` (lfn_feed schreibt die UCS-2-Einheiten mit, `lfn_lossy` im
  Kontext) und W-Puffer `UNI_WB`, dazu zwei Hälften zu 16 KB mit
  [Task+1][Länge][CP437][UCS-2] (`uni_note`/`uni_find`, volle Hälfte ->
  die andere wird geleert). Gemerkt wird nur, wo ein Name ans Programm
  geht oder ein Pfadteil passt (`uni_take_lfn`/`uni_take_ea` in readdir,
  lookup_name bei Treffer, namepath) – nicht bei jedem gelesenen Eintrag.
  Anlegen: new_entry_lfn nimmt die UCS-2 aus dem Gedächtnis, name_for
  erzwingt dann einen langen Eintrag (`___.txt` aus Japanisch wäre sonst
  ein gültiger 8.3-Name mit NT-Bits), ea_add schreibt Satz `W` (Länge in
  Zeichen, UTF-16LE). Nur derselbe Task: COPY/XCOPY/MOVE/FM lesen und
  schreiben selbst; ein anderer Task, der zufällig `___.txt` anlegt,
  bekommt nichts. DOS-Boxen sehen nur 8.3 (Kurznamen) – dort gibt es
  keinen langen Namen zum Mitnehmen. ISO9660.IFS: eigene cp_uni,
  schreibt in take() `uname` mit und meldet Treffer über den neuen DevHlp
  `DH_UNINOTE` (20) -> `uni_note_ext`. UFAT (ufat_lfn.c), ufat32_conv.c
  (Verzeichnis-Cluster umrechnen) und ufat_e2v.c kennen `W` (E2V_REC,
  e2v_lfn nimmt UTF-16 unverändert, v2e schreibt `W` statt `_`). DGROUP
  danach 65.312 Byte.

- Weitere Dateisysteme als `.IFS` (Ideen, Gespräch mit dem Nutzer
  12.11.2026, noch ohne Reihenfolge): je Modul ein Segment (64 KB), dazu
  `U<Name>.EXE` für CHKDSK/FORMAT. Grenzen: FAPI-Dateigröße/-Position 32
  Bit (über 4 GB bräuchte es 64-Bit-Aufrufe wie OS/2 DosOpenL),
  Sektornummern 32 Bit (2 TB), Namen nur so weit CP437 reicht (Unicode-
  Plan). **HPFS** (OS/2 1.2, 1989) passt in die Zeitlinie: lange Namen,
  EAs, B-Baum-Verzeichnisse; lesen + schreiben, UHPFS.EXE; Nachschlage-
  werke „Inside the HPFS“, Linux `fs/hpfs` (GPLv2). Als Startlaufwerk
  (6.6) und NTFS/JFS: `docs/HPFS-NTFS.md` – `HPFS.IFS` liest und schreibt seit 09.12.2026 (Stufe 1/2a), `UHPFS.EXE` für CHKDSK/FORMAT (Stufe 2b), Start von HPFS (Stufe 3), `CONVERT /FS:HPFS` und zurück mit `/FS:FAT16|FAT32`, SETUP mit Wahl FAT/HPFS (Abschnitt „Umwandeln“ dort). **NTFS** (NT 3.1,
  1993): Stufe 1 nur lesend (MFT, Run-Listen, residente Attribute,
  Index), Stufe 2 Schreiben nur auf sauber heruntergefahrene Volumes
  (sonst nur lesend einhängen), später UNTFS.EXE. Nachschlagewerke:
  Linux **ntfs3** (Paragon, seit 5.15, GPLv2-only – mit GPLv2+ verträglich,
  legt aber das Gesamtwerk auf v2 fest, nicht mit GRUB-Code mischen;
  ~25.000 Zeilen 32/64-Bit-C am Linux-Unterbau, also nicht übernehmbar,
  nur als Vorlage – besonders fürs Schreiben: Run-Listen, Bitmap,
  Attributliste, Indexknoten teilen, Fixups/USA, $LogFile nachspielen)
  und ntfs-3g (GPLv2+). **exFAT** (2006, Spezifikation seit 2019 offen)
  liest und schreibt seit 11.12.2026 `EXFAT.IFS` (Abschnitte unten;
  Schreiben nur mit `EXFAT_RW=1`, Patente, `docs/EXFAT-BOOT.md`),
  vorgezogen mit `UHCI.SYS` für USB-Sticks. Kleinere: UDF, Rock Ridge,
  Minix.

## ext2/3/4 und exFAT als Module, lesend (11.12.2026)

Vorschlag nach „Codepage je Sitzung“, vom Nutzer bestätigt („Ok. Mach es
so.“). Zwei Plattenmodule (`IFS_CLASS_DISK`) wie `HPFS.IFS`, eigener
Code nach den offenen Beschreibungen (ext4-Doku im Linux-Kernel,
Microsofts exFAT-Spezifikation von 2019), kein fremder Code:

- `IFS=EXT.IFS` (`ifs/ext.c`) hängt ext2, ext3 und ext4 ein (Linux,
  Typ 83h): Superblock bei Byte 1024, Gruppendeskriptoren 32 oder 64
  Byte, Blöcke 1–4 KB, Inodes beliebiger Größe (Zweierpotenz). Dateien
  über den Extent-Baum (beliebige Tiefe) oder 12 direkte + einfach/
  zweifach/dreifach indirekte Blöcke; Löcher lesen sich als Nullen,
  Inline-Daten und kurze Verweise (Ziel im Inode) gehen. Verzeichnisse
  werden linear gelesen – das deckt auch htree-Verzeichnisse ab.
  Eingehängt wird nur, was das Modul versteht (`INCOMPAT`-Maske:
  Dateityp, Extents, 64 Bit, MMP, flex_bg, EA-Inodes, Prüfsummen-Saat,
  große Verzeichnisse, Inline-Daten, Casefold); sonst bleibt die
  Partition wie bisher unbekannt. Ein noch nachzuspielendes Journal
  (nach Absturz unter Linux) spielte es anfangs nicht nach – man sah den
  Stand davor; seit 12.12.2026 spielt es nach (`docs/EXT-SCHREIBEN.md`
  Stufe 2). Nur der Besitzer zählt für „schreibgeschützt“
  (Schreibbit fehlt), Namen mit `.` vorn sind versteckt, ein
  symbolischer Verweis erschien bis 6.7 als kleine Datei mit dem Ziel,
  seit 6.8 folgt das Modul ihm (`docs/EXT-SCHREIBEN.md` „Links“).
  Zeiten über 2038 (12.12.2026): ext speichert Sekunden seit 1970 als
  vorzeichenbehaftete 32 Bit; Inodes ab 256 Byte tragen in
  `i_mtime_extra` zwei Bits Epoche (bis 2446). Das Modul wertet sie aus
  (`mtime_fat`): 2038–2106 richtig, vor 1980 als 1.1.1980, nach 2106
  als 31.12.2107 (Grenze des FAT-Formats). Dabei fiel auf, dass
  `to_fat` (`ifs/modutil.h`) 2100 als Schaltjahr zählte (`MU_LEAP`).
  Dieselbe Rechnung (`y & 3`) ist danach überall berichtigt (Makro
  `SCHALT`): HPFS.IFS, UHPFS (CHKDSK, CONVERT), REGSRV, KRB5, TZ,
  Packprogramme (`arcutil.c`), APM-Weckzeit (`kernel/apm.c`) und
  FILETIME in der GUI (`gui/k16x.c`); Formeln gegen Python `datetime`
  für 1980–2107 geprüft.
  Geprüft in QEMU mit Dateien von 1965, 2025, 2040, 2100 und 2200
  (`debugfs sif … mtime`).
- `IFS=EXFAT.IFS` (`ifs/exfat.c`) hängt exFAT ein (Typ 07h, Kennung
  `EXFAT   ` im Bootsektor – NTFS und HPFS lehnt es ab): FAT mit 32-Bit-
  Einträgen, Eintragsgruppen 85h/C0h/C1h, zusammenhängende Dateien ohne
  FAT-Kette (NoFatChain), gültige Länge (dahinter Nullen), Bezeichnung
  (83h), freier Platz aus der Belegungs-Bitmap (81h). Die Zeitstempel
  sind schon im FAT-Format. In Unterverzeichnissen ergänzt das Modul `.`
  und `..`, die exFAT nicht speichert.
- Gemeinsam (`ifs/modutil.h`): Namen kommen als Unicode (UTF-8 bzw.
  UTF-16) und werden in die Codepage der aufrufenden Sitzung gewandelt
  (`DH_CPTAB` bei jeder Anforderung, also auch nach CHCP); was dort
  fehlt, wird `_` und per `DH_UNINOTE` gemeldet (Kopien auf FAT/HPFS
  behalten den Originalnamen). 8.3-Ersatznamen wie bei HPFS
  (`LANGER~1.TXT` bzw. `XXX~HHHH`), beide Namen gehen in Pfaden;
  verglichen wird in Unicode ohne Groß-/Kleinschreibung, bei Namen mit
  `_` zusätzlich in der Codepage.
- Schreiben lehnten beide ab („Datenträger ist schreibgeschützt“);
  exFAT schreibt seit demselben Tag (nächster Abschnitt), ext2 ohne
  Journal seit 12.12.2026 (Stufe 0 und 1 aus `docs/EXT-SCHREIBEN.md`,
  dort Stand und Prüfung; ein offenes Journal (nach Absturz unter
  Linux) spielt das Modul seit 12.12.2026 beim Einhängen nach, Stufe 2;
  ext3 schreibt seit 12.12.2026 mit eigenen Transaktionen im Journal,
  Stufe 3; ext4 bleibt nur lesend, ein
  nicht sauber abgemeldetes ext2 prüft AUTOCHECK mit `UEXT.EXE`
  (CHKDSK für ext2/ext3 mit `/F`, Stufe 1b, 12.12.2026); Zeiten jetzt mit Zeitzone aus `TZ`,
  Schalter `/RO /UID:n /GID:n`). Für
  zu große Dateien gilt die FAPI-Grenze 4 GB. Größe: `EXT.IFS` 8,4 KB
  (schreibend mit Journal 33,4 KB),
  `EXFAT.IFS` 7,2 KB, beide auf Diskette 4 und in `\DOS\SYSTEM` der
  Platte (`HDSYS4`; seit 12.12.2026 Diskette 5, `HDSYS5`), in CONFIG.SYS
  als REM-Beispiel.

Geprüft in QEMU (reine Programmlogik über `DH_BLKREAD`, keine eigene
Hardware): Testplatte mit ext2 (1-KB-Blöcke), ext4 (mkfs.ext4 1.47) und
exFAT (mkfs.exfat, gefüllt über exfat-fuse), je mit langen Namen,
Leerzeichen, griechischen und dänischen Namen, 3,3-MB-Datei, 300 Dateien
in einem Verzeichnis, drei Ebenen tief, Loch von 2 MB, Verweis. DIR,
VOL, freier Platz richtig; `XCOPY x:\ C:\T\ /S /E` von allen drei
kopierte 308 bzw. 307 Dateien, Inhalte mit `cmp` gleich. Zersplittert:
ext4-Datei mit 181 Extents (Baum Tiefe 1) und exFAT-Datei mit FAT-Kette
(Platte vorher gefüllt, jede zweite Datei gelöscht) gleich; Verzeichnisse
mit 2.085 (ext4) und 3.500 (exFAT) Einträgen vollständig. `CHCP 737`
zeigt `Ελλάδα.txt` griechisch; `COMMAND /C TYPE E:\HALLO.TXT` in der
DOS-Box; COPY/MD/DEL auf die Laufwerke melden „schreibgeschützt“.

## exFAT schreibend (11.12.2026)

**Seit 11.12.2026 abends nur mit `EXFAT_RW=1 ./build.sh`** (Entscheidung
des Nutzers wegen der Microsoft-Patente, letztes US-Patent bis 14.04.2028):
ohne Schalter ist `EXFAT.IFS` nur lesend und `UEXFAT /F` abgeschaltet;
Abbilder und Releases werden so gebaut. Einzelheiten und Patentliste in
`docs/EXFAT-BOOT.md`.

Vorgezogen auf Wunsch des Nutzers zusammen mit USB-Sticks (`UHCI.SYS`,
`docs/TREIBER.md`); vorher „eher 7.0“. `EXFAT.IFS` kann jetzt CREATE,
WRITE, CLOSE, TRUNCATE, REMOVE, MKDIR, RMDIR, MOVE, SETINFO und STATE:

- Belegung über die Bitmap (81h), freie Cluster ab einem Merker
  (`hint`). Eine Datei bleibt ohne FAT-Kette (NoFatChain), solange der
  Cluster hinter ihrem Ende frei ist; sonst schreibt das Modul ihre
  Kette einmal in die FAT und hängt danach normal an. Verzeichnisse
  wachsen um je einen genullten Cluster, ihr Eintrag im Elternteil
  (Länge, Kette) wird nachgeführt; der Stamm hat immer eine Kette.
- Eintragssätze (85h/C0h/C1h) mit SetChecksum; NameHash über die
  Großbuchstaben der Standard-Tabelle (`xup`: `uniup` plus die
  Abweichungen bei ı, ŉ, ƒ, ς und den griechischen Vokalen mit Tonos –
  alle anderen Zeichen der DOS-Codepages stimmen mit der Tabelle
  überein, mit Python gegen die Tabelle von mkfs.exfat verglichen). Hat
  ein Datenträger eine andere Tabelle (Prüfsumme nicht E619D30Dh), zwei
  FATs oder Cluster über 32 MB, bleibt er nur lesbar.
- Je ein Sektor Cache für Verzeichnis, FAT und Bitmap, am Ende jedes
  Auftrags zurückgeschrieben – nach jedem FAPI-Aufruf ist der
  Datenträger stimmig, Größe/erster Cluster/Zeit einer offenen Datei
  kommen wie bei FAT beim Schließen in den Eintrag.
- Gültige Länge (ValidDataLength) kleiner als die Größe (von Windows
  vorbelegt): beim ersten Schreiben füllt das Modul bis zur Größe mit
  Nullen, danach gilt gültige Länge = Größe. Ort des Satzes in
  `dir_clus`/`dir_idx` (Verzeichnis und Nummer des 85h-Eintrags),
  Merker in den oberen Bits von `cache_pos`, `fsdata` = gültige Länge
  (gehört mit IFS_F_TIME dem Kernel – dann liest das Modul sie aus dem
  Eintrag).
- VolumeFlags Bit 1 („unsauber“) über IFSM_STATE auf festen Platten,
  PROBE meldet es dem Kernel; auf Wechselplatten bleibt der Datenträger
  „sauber“ wie bei FAT. Bezeichnung setzen und BMAP (Auslagerung, Loop)
  fehlen noch. `EXFAT.IFS` jetzt 25,9 KB (zwei Plätze mit je einem
  Satz- und Bitmap-Puffer).

Geprüft in QEMU (USB-Stick 64 MB, 4-KB-Cluster, und IDE-Platte 128 MB,
32-KB-Cluster): MD, COPY, XCOPY \DOS (259 Dateien) auf beide zugleich
(START + vorn), lange Namen mit Leerzeichen, REN, MOVE in ein anderes
Verzeichnis, DEL mit Platzhalter, RD (nicht leer -> abgewiesen),
schreibgeschützte Datei nicht löschbar, 1,5-MB-Datei in die Lücken
gelöschter Dateien (FAT-Kette) – `FC /B` gleich; danach `fsck.exfat -n`
sauber und über exfat-fuse `diff -r`/`cmp` gleich. Gültige Länge 5 von
16 Byte (von außen gesetzt) + `ECHO abc >>`: Nullen ab Byte 5, Anhang
bei 16. In 86Box (P3B-F, exFAT-Stick an UHCI.SYS): XCOPY der Schriften,
MD, 1,5 MB hin und zurück gleich, fsck sauber.

Beim Test gefunden (CMD, nicht exFAT): `is_dir` sicherte für den
Probe-CD das Verzeichnis des aktuellen Laufwerks und stellte nach
`DIR D:\ORDNER` (Verzeichnis ohne `.`-Eintrag) das falsche zurück – D:
blieb auf `\ORDNER`. Jetzt sichert es das Verzeichnis des Laufwerks aus
dem Pfad (`DosQCurDirD`).

## CHKDSK für exFAT: UEXFAT.EXE (11.12.2026)

(`/F` nur mit `EXFAT_RW`, siehe oben.) Wunsch des Nutzers („das fließt mit in CHKDSK ein“): CHKDSK fragt das
Dateisystem ab und startet für exFAT `UEXFAT.EXE` aus `\DOS\SYSTEM`
(Diskette 4, `HDSYS4`), wie UFAT/UHPFS (`apps/task_uexfat.c`,
eigener Code nach der exFAT-Spezifikation). Es liest über
`DosOpenDrive` (Sektoren), mit `/F` gesperrt, und prüft:

- Bootbereich: Kennung, Prüfsumme der Sektoren 0–10 gegen Sektor 11,
  Sicherung ab Sektor 12 (`/F`: kaputte Hauptkopie aus der Sicherung,
  abweichende Sicherung neu), Kennung „unsauber“ und MediaFailure.
- Bitmap (81h) und Großbuchstaben-Tabelle (82h, ausgepackt in zwei
  64-KB-Segmenten, Prüfsumme) – mit der Tabelle des Datenträgers
  rechnet es den NameHash nach.
- Jeden Eintragssatz im Baum (ohne Rekursion, Stapel von 48
  Verzeichnissen): SetChecksum, Strom- und Namenseinträge (dahinter
  Herstellereinträge E0h+ erlaubt), NameHash, gültige Länge > Größe,
  Datei ohne Cluster mit Länge, Verzeichnislänge; verwaiste
  Folgeeinträge (C0h/C1h ohne 85h) löscht `/F`.
- Jede Kette: im Bereich, nicht doppelt belegt (1 Bit je Cluster in
  64-KB-Segmenten), fehlerhafte Cluster; zu kurz (`/F` kürzt die Länge
  auf das Vorhandene), zu lang oder ohne Ende (`/F` setzt das Ende).
- Zum Schluss die Bitmap gegen das wirklich Benutzte: verlorene Cluster
  gibt `/F` frei, benutzte, aber freie belegt es. Bei doppelt belegten
  Clustern oder Ketten außerhalb schreibt `/F` keine Bitmap (sonst sähe
  Benutztes frei aus) und endet mit ERRORLEVEL 3.
- Danach löscht `/F` die Kennung „unsauber“; `/V` zeigt jeden Pfad
  (Unicode über CP437). ERRORLEVEL 0/1/3 wie die anderen.

Zwei FATs (TexFAT) und Sektoren ungleich 512 Byte prüft es nicht.

Geprüft in QEMU (pure Programmlogik über die Laufwerksschnittstelle):
sauberer Stick (64 MB, 4-KB-Cluster) und IDE-Platte (128 MB, 32 KB,
259 Dateien) ohne Fehler, gleiche Zählung wie `fsck.exfat`. Von außen
beschädigte Kopien (Python): falsche SetChecksum, falscher NameHash,
gültige Länge > Größe, verlorener und fehlender Bitmap-Eintrag,
verwaiste Folgeeinträge (deren 9 Cluster danach verloren), unsauber,
Bootprüfsumme falsch; zweites Abbild mit FAT-Kette zu kurz, ohne Ende
und falschem NameHash – ohne `/F` dieselben Befunde wie `fsck.exfat -n`,
mit `/F` (beim Start über die Kennung „unsauber“ automatisch) behoben,
der nächste Lauf ohne Fehler und `fsck.exfat -n` sauber.

## FDISK mit Wahl des Dateisystems (10.12.2026)

Wunsch des Nutzers („vorne am Anfang von FDISK macht es, seitdem es HPFS
gibt, keinen Sinn mehr“; HPFS-Partition erschien als „Nicht-DOS“):

- Die Frage nach großen Festplatten beim Start ist weg. Beim Erstellen
  einer primären Partition und jedes logischen Laufwerks fragt FDISK
  auf eigener Seite (`ask_fs`) nach dem Dateisystem: 1 FAT (bis 2 GB),
  2 FAT32, 3 HPFS; Vorgabe wie Windows 98 FAT32 ab 512 MB freiem Platz,
  sonst FAT. Typ: FAT nach Größe (01h/04h/06h), FAT32 0Bh bzw. 0Ch hinter
  1024 Zylindern, HPFS 07h; erweiterte Partition 0Fh hinter 1024
  Zylindern, sonst 05h.
- 07h gilt in FDISK als eigene Partition (`is_fat`): Anzeige „PRI HPFS“,
  Bezeichnung und System aus dem Bootsektor (Kennung 28h wie OS/2),
  Laufwerksbuchstabe, aktivieren und löschen wie FAT.
- Kernel (`mount_ent`, blkmnt.c): eine 07h-Partition, die weder ein
  Modul noch FAT annimmt, behält ihren Buchstaben „nicht formatiert“,
  wenn ihr erster Sektor keine Kennung 55AAh trägt (frisch angelegt) –
  sonst ließe sich `FORMAT x: /FS:HPFS` nicht aufrufen. Fremde
  07h-Partitionen (NTFS, OS/2) bekommen wie bisher keinen.
- FORMAT ohne /FS nimmt auf einer leeren 07h-Partition HPFS (wie FAT32
  auf 0Bh/0Ch); SETUP formatiert damit ebenso.
- Seit 12.12.2026 auch „4. ext2“ (83h): FDISK leert Sektor 0, 2 und 128
  der neuen Partition, der Kernel gibt einer leeren 83h einen Buchstaben
  (`mod_rawok`), FORMAT nimmt dort ohne /FS EXT2
  (`docs/EXT-SCHREIBEN.md` „FORMAT /FS:EXT2 und /FS:EXT3“).

In QEMU geprüft (zweite 600-MB-Platte): primär 300 MB HPFS + erweitert
mit logischem HPFS-Laufwerk -> MBR 07h/05h, EBR 07h; nach dem Neustart
D:/E: „nicht formatiert“, `FORMAT D: /FS:HPFS /Q` und `FORMAT D: /Q`
legen HPFS an, `hpfsck` sauber; FDISK zeigt „PRI HPFS … HPFS“ und das
logische Laufwerk E: mit System HPFS.

## Lange Namen bei knappem Speicher (26.12.2026)

Die Namen eines Verzeichnisses aus `EA DATA. SF` hält der Kernel im Speicher
(`ea_load` in `kernel/fat.c`), in Stücken zu 64 KB. Mit 4 MB und einem großen
Programm gab es kein freies Stück dieser Größe. Der Kernel merkte sich dann
„keine Namen“, und Dateien waren unter ihrem langen Namen nicht zu finden,
auch eben angelegte. Gefunden mit WinZip 6.3.

Jetzt nimmt `eac_get` das größte Stück, das es gibt, von 64 KB bis hinab zu
4 KB (rund 100 Namen), und höchstens acht davon. Gibt es gar nichts, versucht
es der nächste Zugriff wieder. Nebenbei behoben: Die Prüfung, ob ein Name noch
in das Stück passt, konnte bei fast vollen 64 KB überlaufen (am Quelltext
gesehen, nicht nachgestellt).

Geprüft in QEMU mit 4 und 16 MB: 900 Dateien mit langen Namen in einem Ordner
(95 KB Namen), alle angezeigt und die letzte unter ihrem Namen gelesen.
WinZip 6.3 mit 4 MB entpackt in QEMU (vorher zweimal abgebrochen, danach
zweimal vollständig) und in 86Box auf dem 386DX/40.

## Durchsicht von `fat.c` (30.12.2026)

Funde und Prüfung in `docs/VERSIONEN.md` „Teil 6“. Was daraus für neuen Code
folgt:

- `dir_entry` liefert 0 am Ende **und** bei einem Lesefehler. Wer daraus „gibt
  es nicht“ oder „leer“ schließt und dann schreibt, fragt vorher `de_err`.
- Ob eine Datei offen ist, sagt der Pfad allein nicht: `in_use` vergleicht Namen,
  `mod_same`/`fat_same` den Verzeichnisplatz. Neue Aufrufe brauchen beides.
- `ea_del`/`ea_add` laufen mitten in einer anderen Operation; `fat_write` und
  `fat_close` löschen dabei `ferr`, deshalb sichern beide ihn.
- `LONGNAMES=`: `lfn_mode` entscheidet je Laufwerk, beim Einhängen und noch
  einmal nach der CONFIG.SYS. `EA DATA. SF` im Stamm geht immer vor.
- Bekannt, nicht geändert: Kleine Umlaute stehen im Kurznamen klein (`üBUNG.TXT`).
  AT-DOS findet solche Dateien, MS-DOS 6 macht den Buchstaben groß und findet
  sie nicht.
