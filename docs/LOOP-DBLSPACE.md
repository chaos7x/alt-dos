<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Plan: Loop-Laufwerke und Plattenkomprimierung (6.1)

Stand: 16.11.2026, Konzept mit dem Nutzer besprochen. Stufen 1, 2 und 4
(Loop lesend/schreibend, DoubleSpace lesend) gebaut, siehe CLAUDE.md; der
Rest ist Plan. Siehe auch [BIGLOCK.md](BIGLOCK.md).

## Kurzfassung

Zuerst ein **Loop-Laufwerk im Kernel**: eine Datei wird Blockgerät. Erste
Umsetzung über eine beim Einhängen ermittelte Liste ihrer Plattenbereiche
(Extents), die direkt auf Sektoren des Trägerlaufwerks abbildet – ohne
verschachtelte Dateisystemaufrufe. Damit gehen ISO-Dateien (über
ISO9660.IFS, unter AT-DOS selbst ohne MSCDEX), Disketten- und
Plattenabbilder, feste VHDs aus 86Box. Darauf setzt die Komprimierung als
Loop-Art im DriveSpace-6.x-Format auf (Werkzeug **PACKDISK**); das
innere FAT bedient weiter `fat.c`.

## Loop-Laufwerk

Warum nicht einfach per `ifs_read` aus der Datei lesen: ein Loop-Auftrag
käme mitten aus einer IFS-Operation. Dann kollidieren die globalen
Variablen in fat.c (dir_entry-Zeiger in DMABUF, VFAT-Sammler, `ferr`,
`de_lba`, EA-Puffer), DMABUF und FAT-Cache je Task (ein Platz) und die
Regel „höchstens eine Laufwerkssperre je Task“ (abgeben = anderer Task
kommt ins halb geänderte Laufwerk, behalten = Verklemmung). Lösbar nur
mit Wiedereintrittsfestigkeit bzw. Verschachtelungstiefe 2 – siehe
BIGLOCK.md.

So machen es andere (aus dem Gedächtnis): DoubleSpace/DriveSpace liest
den Container über die Sektoren der Trägerplatte (Container zusammen-
hängend); Linux-Swapdateien über `bmap`; Linux-Loop und NT-VHD gehen
durchs Dateisystem (wiedereintrittsfester Kernel + eigener Faden je
Gerät).

**Schnittstelle mit austauschbarem Backend** (Funktionszeiger lesen/
schreiben). LOOP-Befehl, FAPI, `LOOP=` und PACKDISK kennen nur
„Blockgerät aus Datei“, nie das Verfahren:

- Backend 1 (6.1): Extents.
- Backend 2 (6.1, nach Verschachtelungstiefe 2): durchs Dateisystem –
  zerstückelte Dateien ohne Grenze, später Netzlaufwerke.
- 7.0: durchs Dateisystem als Regel, Extents nur für die Auslagerungsdatei.

**Extent-Weg:**

1. Einhängen: Datei offen halten (lesend: Schreiber gesperrt; schreibend
   `OPEN_RW` = `in_use`). Löschen, DEFRAG, CONVERT, CHKDSK /F können die
   Kette dann nicht verschieben (sperren nur ohne offene Dateien).
2. Neuer IFS-Aufruf `bmap` (letzter Eintrag in `struct ifs_driver`/
   `ifsmod.h`): Folge (Startsektor, Anzahl). fat.c läuft die Kette einmal
   ab, ISO9660.IFS hat genau einen Bereich.
3. Tabelle im Kernelsegment, 8 Byte je Extent, 64 KB = 8.192 Extents;
   mehr -> „Datei zu stark zerstückelt – DEFRAG oder kopieren“.
4. Suche binär über die aufsummierten Startblöcke, letzter Treffer gemerkt.

**Einbau:**

- `blk[].drv = DRV_LOOP` (-2, wie -1 Diskette), Verzweigung in
  `dev_read`/`blk_write`. Code in KTEXT2 (erstes Segment hat ~1 KB frei).
- Blockgröße: ISO 2048 (dann hängt `cd_drives()` ISO9660.IFS an), sonst
  512; ein 2048er-Block = 4 Trägersektoren, auch über Extent-Grenzen.
- Nur der Träger wird gecacht, das Loop-Gerät nicht.
- Sperren: Loop nimmt nur die Treibersperre des Trägers (`DLB`), nie
  dessen Laufwerkssperre; Reihenfolge Laufwerk(Loop) -> Treiber(Träger).
- Neue Hilfe `blk_read_to/blk_write_from(dev, lba, n, phys, sel, off)`
  mit eigenem Zielpuffer statt DMABUF (wie `bc_wb`), auch als DevHlp
  (heute nur `DH_BLKREAD` nach DMABUF).
- Aushängen/SHUTDOWN: Loop vor dem Träger leeren; Träger mit Loop ist
  nicht entlad-/auswerfbar (offene Datei).
- Platz: `NBLK` 8, `blk[]` in DGROUP (voll). Vorschlag NBLK 16, `blk[]`
  mit `blk_nm/blk_chg/blk_dirty` und Loop-Zustand in ein Kernelsegment;
  höchstens 4 Loops.

## Abbilder und Bedienung

| Art | Erkennung | Blockgröße | Schreiben |
| --- | --- | --- | --- |
| `.ISO` | Endung, „CD001“ bei 8000h | 2048 | nein |
| Diskette `.IMG`/`.IMA` | BPB in Sektor 0 | 512 | Stufe 2 |
| Platte `.IMG` | MBR 55AAh ohne BPB (mount_disk je Partition) | 512 | Stufe 2 |
| feste VHD | „conectix“ in den letzten 512 Byte | 512 | Stufe 2 |
| dynamische VHD | „conectix“ am Anfang | – | später (Übersetzer wie DBLSPACE) |

- `LOOP E: C:\ISO\SPIEL.ISO [/RO]`, `LOOP` listet, `LOOP E: /D` hängt
  aus (abgelehnt bei offenen Dateien/aktuellem Verzeichnis).
- FAPI 59h `DosLoop` (ATTACH/DETACH/INFO), mit Kernelsperre;
  LINUX.MAC: `mount`/`umount`.
- CONFIG.SYS `LOOP=E:,C:\ISO\SPIEL.ISO`. `MOUNT=` aus SYSTEM-DATEN.md
  hängt in Ordner und darf später eine Datei als Quelle nehmen.
- Kein Start von einem Loop-Laufwerk.
- Grenzen: Datei bis 4 GB, Träger FAT12/16/32 oder CD; Loop auf Loop ja,
  auf Netzlaufwerk erst mit Backend 2.

**MSCDEX in der DOS-Box** (eigene Stufe, für ISOs unter AT-DOS nicht
nötig): Die Box sieht CDs nur als Redirector-Laufwerke, INT 2Fh 15xxh
beantwortet niemand. DOTT stört das nicht; Spiele mit CD-Prüfung oder
CD-Audio brauchen 1500h, 150Bh, 150Ch, 150Dh, 1508h (Rohlesen über den
Kernel), später 1510h. Gilt für echte und Loop-CDs. CD-Audio bräuchte
BIN/CUE, ISO hat keine Audiospuren.

## Komprimiertes Laufwerk

Format von **DoubleSpace 6.0/6.2 und DriveSpace 6.22** lesen und
schreiben, aufgebaut wie DBLSPACE.BIN: Blockgerät, das unkomprimierte
Sektoren eines inneren FAT-Laufwerks vortäuscht. Eigenes Containerformat
lohnt nicht; eigene Komprimierung gehört ins Dateisystem (je Datei, 7.0).

| | DoubleSpace/DriveSpace 6.x | DriveSpace 3 | eigenes Format |
| --- | --- | --- | --- |
| Austausch | MS-DOS 6.0–6.22, Win 95 | Win 95/98 | keiner |
| Container | bis 512 MB | bis 2 GB | frei |
| Cluster innen | 8 KB | bis 32 KB | frei |
| Verfahren | „DS“/„JM“ (laut dmsdos) | dazu „SQ“ | flate.c/lzh.c |

Lizenz: Format nachbauen = Interoperabilität. Kein Microsoft-Code (MIT-
Freigabe nur 1.25/2.0/4.0; 6.x-Lecks nicht verwenden). dmsdos (Linux,
GPL – Fassung je Datei prüfen) nur als Nachschlagewerk, Herkunft
vermerken. Stac-/Microsoft-Patente von ca. 1990–95 sind abgelaufen.

```
fat.c (inneres FAT12/16)
  |  Blockgerät X:, 512, virtuelle Sektoren
Loop-Art LOOPK_DBL – MDFAT, BitFAT, Kompression, Cluster-Cache
  |  blk_read_to/blk_write_from
Loop-Gerät über C:\DBLSPACE.000
  |
Träger C: – IDE/NCR/AIC
```

- Gewöhnlicher Treiber (DEVICE= oder DEVLOAD). Sektor -> Cluster über
  den inneren BPB, MDFAT-Eintrag (Lage, Längen, Merker), entpacken in
  einen Cluster-Puffer.
- Schreiben: Cluster lesen, ändern, packen, Platz in der BitFAT, MDFAT
  umhängen, alten Platz frei – in dieser Reihenfolge. Unpackbares roh.
- Cluster-Cache 4–8 Cluster im eigenen Kernelsegment (DH_KSEG),
  verzögert; DRV_FLUSH/SHUTDOWN leeren.
- Freier Platz: geschätzt wie MS-DOS; `LOOP /INFO X:` zeigt Packrate, belegten und geschätzten freien Platz.
- Werkzeug `PACKDISK` (Name: Entscheidung des Nutzers, 16.11.2026 – keine
  Microsoft-Produktnamen für eigene Programme; die Formate DoubleSpace/
  DriveSpace werden nur beschreibend genannt, Dateinamen `DBLSPACE.nnn`/
  `DRVSPACE.nnn` und Kennungen bleiben, weil sie zum Format gehören):
  Aufteilung (16.11.2026, Nutzer: „das Tool zum Packen“): Einhängen,
  Aushängen und Anzeige über `LOOP` wie bei allen Abbildern (`LOOP X:
  Datei`, `LOOP X: /D`, `LOOP=`, neu `LOOP /INFO X:`); `PACKDISK` nur
  für das, was Container anlegt oder verändert: `/CREATE` (leerer
  Container), `/COMPRESS` (vorhandenes Laufwerk umwandeln, das eigent-
  liche Packwerkzeug), `/CHECK` (MDFAT gegen BitFAT/FAT), später Größe
  ändern und Defragmentieren im Container; inneres FAT
  über UFAT.
- Buchstabe: neues Laufwerk; Tausch C:/H: erst, wenn Start davon geklärt.
- DOS-Box sieht es über den Redirector.

Formatdetails aus dem Gedächtnis – vor dem Bau an der dmsdos-Doku und an
einem echten MS-DOS-6.22-Container in 86Box prüfen.

## Stufen

1. Loop lesend – **erledigt** (15.11.2026): `bmap` als `ifs_bmap` in fat.c
   (ISO braucht keinen Aufruf), DRV_LOOP, LOOP.EXE, FAPI 59h; `blk[]`
   blieb in DGROUP (NBLK 12), Platz kam aus `list_drives` -> KTEXT2.
   Offene Punkte 1, 3 und 4 unten sind damit erledigt, 2 nur teilweise
   (Medienwechsel am Träger nicht erkannt).
2. Loop schreibend + Platten/VHD, `LOOP=` – erledigt (16.11.2026):
   `loop_write` schreibt den Sektor aus DMABUF per `blk_write` auf den
   Träger (also über dessen Cache, verzögert wie jede Plattenschrift);
   `blk_read_to/blk_write_from` waren dafür nicht nötig (Loop-Blöcke
   sind 512 Byte, ein Block = ein Trägersektor). Nur lesend: `/RO`
   (`LOOP_RO`), Datei mit Attribut R, ISO, Träger CD. `LOOP=` legt
   LOOP1..LOOP4 in die Systemumgebung, `loop_boot` hängt nach der
   Auslagerungsdatei ein. Aushängen setzt das Sauber-Bit (ifs_clean).
3. MSCDEX in der DOS-Box – erledigt (17.11.2026, siehe CLAUDE.md).
4. DoubleSpace/DriveSpace 6.x lesend – erledigt (16.11.2026), anders als
   geplant nicht als DBLSPACE.SYS, sondern als Loop-Art `LOOPK_DBL` in
   loop.c (`LOOP E: C:\DBLSPACE.000`): Kennung im Superblock, MDFAT,
   Entpacker DS/JM, ein Cluster-Puffer. Formatdetails nach der dmsdos-
   Doku geprüft, ein echter 6.22-Container steht noch aus.
5. Schreibend – erledigt (16.11.2026, siehe CLAUDE.md): ein Cluster
   gepuffert, gepackt beim Wechsel und am Ende jeder Operation, BitFAT/
   MDFAT gepflegt, frei gewordene Cluster aus FAT-Änderungen erkannt.
   Offen: `PACKDISK /CHECK`, `LOOP /INFO` (Packrate, freier Platz).
6. `PACKDISK /CREATE` und `/CHECK [/F]` – erledigt (16.11.2026, siehe
   CLAUDE.md). Offen: `/COMPRESS` (vorhandenes Laufwerk umwandeln),
   Größe ändern, Defragmentieren im Container, Start von C:.
7. DriveSpace 3 lesen und schreiben – erledigt (16.11.2026, siehe
   CLAUDE.md): 5-Byte-MDFAT, zerstückelte Cluster lesen und freigeben,
   SQ = rohes Deflate entpacken, geschrieben wird JM (laut dmsdos nimmt
   DriveSpace 3 JM-0-0/JM-0-1 an), nie zerstückelt; Puffer im zweiten
   Segment. Offen: `PACKDISK /COMPRESS`, ein echter Container aus
   Windows 95/98. Ursprünglicher Plan: Ziel sind
   große FAT16-Laufwerke bis 2 GB (32-KB-Cluster, Container bis 2 GB),
   Zielrechner P3B-F und schneller – nicht der 386. Kein eigenes Format
   mit FAT32 im Container (liest sonst niemand; eigene Komprimierung
   gehört ins Dateisystem). Lesen: MDFAT mit 5 Byte je Eintrag,
   zerstückelte Cluster, Verfahren SQ entpacken (dmsdos als Nach-
   schlagewerk). Schreiben: prüfen, ob DriveSpace 3 JM-Cluster annimmt
   (dann reicht der vorhandene Packer), sonst SQ packen. Puffer für
   32-KB-Cluster passen nicht mehr in ein Segment (zwei je Container).
   Vorher Platz im Kernel schaffen (erstes Segment und KTEXT2 voll).
   `PACKDISK /COMPRESS` für ein 2-GB-Laufwerk an Ort und Stelle.

Parallel (BIGLOCK.md, 6.1): fat.c-Zustand je Operation, dann Tiefe 2 und
Backend 2.

Offen: Name `LOOP` oder `MOUNT`; 6.22-Container zum Testen beim Nutzer?

## Offene Punkte (Durchsicht 15.11.2026)

1. **Gleicher Stand wie der Platten-Cache**: das Loop-Gerät liest und
   schreibt über den Cache des Trägers (`blk_read`/`blk_write` bzw. die
   neuen `_to/_from`-Hilfen mit Cache-Abfrage), nie direkt am Treiber –
   eine eben kopierte Datei liegt wegen des verzögerten Schreibens oft
   noch nicht auf der Platte.
2. **Wechselplatte/Diskette als Träger**: bei Medienwechsel meldet das
   Loop-Gerät „nicht bereit“ und verwirft die Extent-Liste. Disketten
   gehen über den Spurpuffer und geben die Kernelsperre nie ab – ein
   Loop auf A: geht, hält aber das System auf, solange es arbeitet.
3. **`blk[]` ins Kernelsegment**: 63 Zugriffe in kernel.c, ferne
   Zugriffe kosten zusammen grob 200–300 Byte im ersten Codesegment
   (~1 KB frei). Vorher den seltenen Teil der Blockgeräte-Schicht
   (mount_disk, cd_drives, Partitionen, Laden/Entladen) nach KTEXT2.
4. **Letzter Extent** endet an der Dateigröße, nicht am Clusterende;
   Zugriffe dahinter lehnt das Loop-Gerät ab (sonst Fremddaten).
5. **DoubleSpace-Format** vor Stufe 4 an einem echten 6.22-Container in
   86Box prüfen; danach Container und Inhalt mit ScanDisk von MS-DOS
   6.22 gegenprüfen, nicht nur mit `PACKDISK /CHECK`.
6. Container liegt versteckt/System/schreibgeschützt im Stamm –
   `OPEN_RW` darf dafür nicht am Attribut scheitern (eigener Merker
   beim Einhängen).

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **Loop-Laufwerke Stufe 1 erledigt** (6.1, nur lesend; in QEMU geprüft:
  ISO in 1-KB-Lücken auf FAT16 zerstückelt (6 Stücke, 2048er-Blöcke über
  Stückgrenzen), Diskettenabbild in 3 Stücken, feste VHD mit Partitions-
  tabelle, IMG und ISO auf einer CD (ISO im ISO); DIR/TYPE/COPY, Inhalte
  gleich (md5), Schreiben -> „schreibgeschützt“, DEL/REN der Datei ->
  „wird benutzt“, Aushängen mit aktuellem Laufwerk abgelehnt, DOS-Box
  (`command /c dir e:\sub`), CHKDSK des Abbilds, MEM nach Ein-/Aushängen
  gleich, SHUTDOWN mit eingehängten Abbildern, fsck sauber; isapc 4 MB):
  `kernel/loop.c` (KTEXT2) – je Loop ein Kernelsegment mit Kopf (`struct
  lhdr`) und Stücken zu 8 Byte (Stelle in der Datei, Sektor des Trägers,
  in 512er-Einheiten; binäre Suche, letzter Treffer gemerkt). `loop_read`
  liest über `blk_read`/`blk_read_n` des Trägers (also über seinen Cache,
  vorausgelesen bis Stückende), 2048er-Blöcke von hinten Sektor für Sektor
  nach DMABUF (über Stückgrenzen), Träger-CD: Block holen und Teil nach
  vorn. blk[].drv = `DRV_LOOP` (-2, `IS_FLOPPY` ist jetzt `== -1`),
  unit = Platz; blk_read_n verzweigt vor dem Cache (das Loop-Gerät wird
  nicht gecacht), blk_write -> schreibgeschützt, disk_blk zählt Loops
  nicht (FDISK). fat.c `ifs_bmap` (fern, statt eines Eintrags in `struct
  ifs_driver` – spart DGROUP): Kette einmal ablaufen, benachbarte Cluster
  zusammen; ISO9660.IFS braucht keinen Aufruf (eine Datei = ein Stück ab
  `fsdata`). Erkennung in loop_attach: „CD001“ bei 8000h -> ISO (2048),
  „conectix“ in den letzten 512 Byte -> feste VHD (Typ 2, Fußteil weg),
  am Anfang -> dynamisch (abgelehnt), sonst BPB in Sektor 0 -> ganzes
  Gerät (`mount_one`), Partitionstabelle -> `mount_disk`. Nutzbar sind
  nur ganze Blöcke (Größe abgerundet – kein Lesen hinter dem Dateiende).
  Bindeglied kernel.c `loop_glue` (FAPI 59h `FAPI_LOOP`, LOOP_ATTACH/
  DETACH/INFO, mit Kernelsperre): Datei über einen Eintrag der Datei-
  tabelle offen (owner -1, gehört dem Kernel; damit greift `in_use` für
  DEL/REN/OPEN_RW), Buchstabe über next_drive/nd_free, Aushängen prüft
  `drives_busy` (aus drv_unload herausgelöst) und ruft vol_drop.
  `FAPI_ERR_FRAG` (FFF8h) für über 8.188 Stücke. `NBLK` 8 -> 12, `NLOOP`
  4, `loop_sel[]` in DGROUP. `LOOP.EXE` (nur auf der Platte, `mount`/
  `umount` in LINUX.MAC). Platz: `list_drives` nach k2misc.c (erstes
  Codesegment 64.897 Byte, DGROUP 65.264). Die Diskette war danach voll
  (ATSYS.COM fehlte!) – AWELOAD nur noch auf der Platte (`HDDOS`), 6,6 KB
  frei. Grenzen: Medienwechsel am Träger (Abbild auf CD/ZIP) erkennt das
  Loop-Gerät nicht (liest dann Falsches/Fehler) – aushängen vor dem
  Wechsel.
  Stufe 2 erledigt (16.11.2026; in QEMU geprüft: Disketten-Abbild per
  `LOOP=E:,C:\FL.IMG` beim Start, Plattenabbild mit Partitionstabelle
  per LOOP, je COPY/MD/XCOPY von 70 Dateien, `command /c copy` aus der
  Box, CHKDSK der Loop-Laufwerke, `/RO`-Abbild bleibt bytegleich,
  Aushängen, SHUTDOWN; danach fsck auf Platte und Abbildern sauber,
  Dateien gleich): kernel.c blk_write -> `loop_write` (loop.c: lmap,
  dann blk_write des Trägers mit DMABUF – über dessen Cache, verzögert;
  bc_sync gilt dabei mit, das Sauber-Bit geht sofort durch). Nur lesend
  (`lhdr.ro`): `LOOP_RO` (DX Bit 8 von LOOP_ATTACH, LOOP.EXE `/RO`),
  Attribut R der Datei (nicht bei DoubleSpace/DriveSpace-Containern –
  MS-DOS/Windows legen DRVSPACE.nnn mit R an; Wunsch des Nutzers,
  17.11.2026, in QEMU geprüft: Container mit SHR, LOOP beschreibbar,
  COPY/MD, CHKDSK, cvfchk 0 Fehler, fsck sauber, Inhalt gleich), ISO,
  Träger CD; LOOP_INFO meldet es als
  `LOOPK_RO` in kind. loop_undo ruft ifs_clean vor vol_drop. SHUTDOWN:
  ifs_shutdown in Laufwerksreihenfolge, Daten des Loop-Laufwerks landen
  nach dem Sauber-Bit des Trägers noch in dessen Datenbereich (nur
  Inhalt, keine FAT – unschädlich), danach blk_flush. CONFIG.SYS
  `LOOP=[X:,]Datei[,/RO]` -> LOOP1..LOOP4 in der Systemumgebung (sichtbar
  in SET), `loop_boot` nach swap_boot (Meldung „LOOP Datei -> X:“);
  ATTACH-Kern als `loop_att(a3)` aus loop_glue herausgelöst. Erstes
  Codesegment danach 65.450 Byte (70 frei!), DGROUP 65.492 – vor
  weiterem Kernelcode Seltenes nach KTEXT2. CONFIG.SYS-Kopfzeilen
  gekürzt (3.796 Byte). Grenzen: Datum der Abbilddatei bleibt beim
  Schreiben stehen; Medienwechsel am Träger weiter nicht erkannt.
  DoubleSpace/DriveSpace 6.x lesend erledigt (16.11.2026; in QEMU
  geprüft mit zwei in Python gebauten Containern – `MSDSP6.0`/JM und
  `MSDBL6.0`/DS, 3 MB innen, spc 16, dcluster -2, Leersektoren zwischen
  Bootblock/FAT/Stamm, gepackte, rohe, verkürzte (Rest Nullen) und
  unbelegte Cluster; Packer und Prüf-Entpacker im Scratchpad: LOOP E:/F:,
  COMP aller Dateien gleich, Schreiben/MD -> schreibgeschützt, CHKDSK,
  `command /c copy` aus der Box, Aushängen, SHUTDOWN, fsck sauber):
  loop.c erkennt beim Einhängen die Kennung bei 3 im ersten Sektor der
  Datei (vor dem Anlegen des Segments: `ifs_bmap` nur des ersten
  Stücks), Art `LOOPK_DBL` (5), immer nur lesend. Hinter den Stücken
  `struct dblh` (bei `lhdr.dbo`, höchstens DB_OUT = 48 Byte, beim
  Übersetzen geprüft) und zwei 8-KB-Puffer (entpackter Cluster, gepackte
  Daten) – höchstens 8.188 - 2.062 Stücke. Lage wie dmsdos
  `doc/cvfinfo.doc` (GPL, nur gelesen): Superblock 36 MDFAT - 1, 39
  Bootblock, 14 FAT, 41 Stamm (beide relativ zum Bootblock), 45
  dcluster (mit Vorzeichen); innere Sektoren < res -> Bootblock + lba,
  < Stamm -> FAT, < Daten -> Stamm, sonst Cluster ((lba - din) >> sh) +
  2: MDFAT-Eintrag (Cluster + dcluster) `u c hhhh llll ? s21`, l + 1
  Sektoren ab s + 1, roh kopieren oder entpacken, fehlender Rest Nullen,
  zuletzt entpackter Cluster gemerkt (`dblh.cl`). Entpacker DS/JM eigene
  Umsetzung nach dmsdos `dblspace_dec.c` (Bits ab dem niedrigsten in
  16-Bit-Worten, Bitleser `struct dz` auf dem Stapel – DGROUP ist voll;
  Gleichlauf 113Fh). Lehre: `f() | (f() << 8)` – die Reihenfolge der
  Aufrufe legt C nicht fest, Watcom rief die rechte zuerst (gepackte
  Cluster scheiterten). Spc nur Zweierpotenz bis 16 (DriveSpace 3 hat
  64 – abgelehnt). Nicht geprüft: ein echter Container von MS-DOS 6.22
  (beim Nutzer in 86Box). KTEXT2 danach 60.948 Byte.
  DriveSpace schreibend erledigt (16.11.2026; in QEMU geprüft mit den
  beiden Python-Containern, Generator jetzt mit richtiger BitFAT und 2 MB
  frei, Prüfer `cvfchk.py` im Scratchpad: packt mit der nachgebauten
  dmsdos-Routine aus, gleicht BitFAT gegen MDFAT und FAT gegen MDFAT ab,
  schreibt das innere Abbild für fsck/mtools): MD + XCOPY /S, DEL,
  Ersetzen einer großen durch eine kleine Datei, COPY aus der Box, DEL
  auf DS, CHKDSK, Aushängen, SHUTDOWN – danach je 0 Fehler, fsck
  sauber, Inhalte gleich, 66 von 81 bzw. 93 von 117 Clustern gepackt;
  XCOPY \DOS bis das innere Laufwerk voll ist (381/381 Cluster, 327
  gepackt, alles gleich); 2,6 MB Zufall in einen Container mit 2 MB
  Platz -> „Datenträger oder Verzeichnis voll“, danach BitFAT genau wie
  vorher. loop.c: `struct dblh` (64 Byte) mit dst/dend (Datensektoren
  der BitFAT: Bootblock + Superblock 43 + 2 bis vor „MDR“ im letzten
  bzw. vorletzten Sektor; ohne MDR nur lesend), spf, mdn (MDFAT-
  Sektoren), f16 (innere Cluster >= 4085), jm (MSDSP), ver (Version im
  Packkopf, aus dem ersten gepackten Cluster, sonst JM 0 / DS 2 wie
  dmsdos), dirty, busy. Segment jetzt Kopf + Stücke + 42 KB: Cluster,
  gepackt, zwei FAT-Sektoren, Packer 4.096 Köpfe + 8.192 Ketten (Lehre:
  `DB_SIZE` > 32.767 als `int` wurde negativ – kseg_alloc bekam einen
  Riesenwert, „kein Platz mehr frei“; Konstanten mit U). `dbl_io`:
  Bootblock/reserviert, FAT (Kopie 2 der inneren BPB liest Kopie 1,
  Schreiben dorthin verworfen – der CVF hat nur eine), Stamm direkt;
  Datensektor in den Cluster-Puffer, `dirty`. `dbl_sync`: Nullsektoren
  am Ende weglassen (h), `dz_pack` (eigener Packer, Gegenstück zum
  Entpacker: Hash über 3 Byte, Ketten bis 16 tief, Abstand bis 4.414,
  nie über eine 512-Byte-Grenze, Gleichlauf 113Fh an jeder Grenze und
  am Ende) – nur wenn mindestens ein Sektor gespart wird, sonst roh;
  `bf_alloc` sucht l freie Sektoren am Stück ab `hint` (Wort FFFFh
  überspringen), schreibt Daten, setzt BitFAT, hängt MDFAT um, gibt die
  alten frei; kein Platz -> an Ort und Stelle, wenn der neue nicht
  größer ist, sonst -3 (fat.c reicht -2/-3 jetzt als IFS_WP/IFS_FULL
  durch). `dbl_fatw`: neuer FAT-Sektor gegen den alten – Einträge
  ungleich 0 -> 0 geben MDFAT-Eintrag und Sektoren frei (`dbl_free`);
  FAT12 über die Sektorgrenze mit je einem Byte der Nachbarsektoren.
  Sync-Punkte: Clusterwechsel, kernel.c `klock_leave` am Ende jeder
  Operation (`loop_vsync(vkey - 1)` unter der Laufwerkssperre), vor dem
  Wechsel der Laufwerkssperre in vol_lock, `blk_flush` (`loop_sync_all`:
  nur Loops, deren Laufwerk niemand hält und die nicht `busy` sind;
  `vk_owner` dafür nicht mehr static), loop_drop. Grenzen: scheitert das
  Schreiben erst am Ende einer Operation (voll), bleibt der Cluster
  gepuffert und wird beim nächsten Mal versucht – die Operation selbst
  meldet dann keinen Fehler; freier Platz = der des inneren FAT (keine
  Schätzung wie MS-DOS); DoubleSpace-Version bei leeren DS-Containern
  geraten (2). Erstes Codesegment 65.502 Byte (18 frei!), KTEXT2 65.323
  (213 frei!) – vor weiterem Kernelcode Platz schaffen (Seltenes nach
  KTEXT3 oder ein viertes Segment).
  DriveSpace 3 lesend und schreibend erledigt (16.11.2026; Stufe 7,
  Zielrechner P3B-F und schneller, kein eigenes FAT32-im-Container-
  Format): loop.c erkennt es wie dmsdos an mehr als 16 Sektoren je
  Cluster oder Versionsbyte 51 = 3 (`dblh.d3`). MDFAT 5 Byte je Eintrag,
  102 je Sektor (2 Byte Rest; Index durch 102 nur 16 Bit – Cluster bis
  65.535): s24, Byte 3 Bit 1 = zerstückelt, l6 << 2, Byte 4 h6 | 40h
  ungepackt | 80h belegt; `struct mde` + `md_get`/`md_put` für beide
  Formate. Zerstückelte Cluster (Windows legt sie an, wenn der Platz
  nicht am Stück reicht): erster Sektor = Liste (Anzahl, je Stück 3 Byte
  Sektor - 1 und Länge - 1 << 2), gepackte Daten ab (Anzahl + 1) · 4 im
  ersten Sektor, ungepackte ab dem nächsten Sektor; gelesen über
  `fr_list` (Liste nach DB_HEAD), freigegeben über `md_rel` (alle
  Stücke) in dbl_free und dbl_sync; an Ort und Stelle wird ein
  zerstückelter Cluster nie überschrieben (voll -> -3). Verfahren SQ ist
  rohes Deflate (RFC 1951) hinter „SQ“ + Version – eigener Entpacker
  `sq_unpack` (Bit für Bit über kanonische Codes wie puff, Tabellen in
  DB_HEAD; gespeicherte, feste und eigene Blöcke). Geschrieben wird JM
  (dmsdos: DriveSpace 3 nimmt JM-0-0/JM-0-1), Packer wie bisher, Kette
  jetzt als Ring über 8.192 Stellen (gelesen wird nur bis 4.414 zurück).
  Die 32-KB-Puffer (entpackt 0, gepackt 8000h) liegen in einem zweiten
  Segment (`loop_sel2`, 64 KB, `dblh.ds/oo/io`; bei 6.x zeigen sie wie
  bisher ins erste); `loop_fr[2]` gibt beide frei. Segment 1 neu
  geordnet: dblh, T1, T2, HEAD, PREV, dann (nur 6.x) OUT/IN. In QEMU
  geprüft mit einem in Python gebauten Container (`mkcvf3.py`, innen
  FAT16 140 MB mit 64 Sektoren je Cluster; SQ über zlib roh: dynamisch,
  fest, mit leerem gespeicherten Block; JM, roh, kurz; jeder 4. Cluster
  zerstückelt, Stück 2 hinten) und Prüfer `cvfchk3.py` (beide im
  Scratchpad): LOOP, COMP aller 15 Dateien gleich, XCOPY /S hinein,
  DEL der Dateien mit zerstückelten Clustern, Ersetzen, COPY aus der Box,
  CHKDSK, Aushängen, SHUTDOWN – danach 0 Fehler (BITFAT/MDFAT/FAT),
  fsck des inneren und des Trägerlaufwerks sauber, 17 Dateien gleich.
  Erstes Codesegment 58.454, KTEXT4 18.881, DGROUP 61.682 Byte. Nicht
  geprüft: ein echter Container aus Windows 95 Plus!/98 (beim Nutzer).
  PACKDISK Stufe 1 erledigt (16.11.2026, `apps/task_packdisk.c`, nur auf
  der Platte – HDDOS): `/CREATE Datei MB [/DS3] [/RATIO:n] [/V:Name]`
  legt einen leeren Container an – Superblock (Kopie des Bootblocks +
  MSDSP6.0, 36/39/41/43/45, Version 2 bzw. 3, 57 „16  “/„12  “, 62
  Größe in MB), BITFAT ab Sektor 1, MDFAT (dcluster -2), Bootblock
  (innen: 1 reservierter Sektor = Bootblock, eine FAT, 512 Stamm-
  einträge, F8h), FAT direkt dahinter, Stamm (mit Bezeichnung), Daten,
  „MDR“ im letzten Sektor; Aufteilung in 6 Runden angenähert (innen =
  Datensektoren × Packrate, höchstens 65.518 Cluster, FAT12 unter 4.085),
  Datenbereich per DosNewSize (Nullen). DS6 bis 512 MB, DS3 bis 2047 MB.
  `/CHECK Datei [/F]`: Größe über DosFindEntry im Verzeichnis (DosSeek
  meldet die Stelle nicht zurück), Belegung der Datensektoren als Bitmap
  in bis zu 8 DosAllocSeg-Segmenten (4 Mi Sektoren = 2 GB); Durchgang 1
  MDFAT gegen FAT (verloren = belegt im MDFAT, frei im FAT; /F nullt den
  Eintrag), Längen, Bereiche, Stücklisten, Überschneidungen; Durchgang 2
  BITFAT gegen die Bitmap (/F schreibt sie neu). Packrate in Zehnteln und
  geschätzter freier Platz (ohne 32-Bit-Mul/Div: `mulu`, `udiv`). Ein
  eingehängter Container ist in Benutzung (Meldung „erst LOOP X: /D“).
  ERRORLEVEL 0/1/2 (behoben)/3/4. In QEMU geprüft: 20-MB-DS6 (innen
  FAT16 40 MB) und 10-MB-DS3 (innen FAT12 20 MB) angelegt, eingehängt,
  XCOPY /S, CHKDSK, ausgehängt, /CHECK „Keine Fehler“; der DS3-Test-
  container mit SQ und Stücken ebenso; eine Kopie mit drei eingebauten
  Fehlern (BITFAT-Bit gelöscht, freies Bit gesetzt, verlorener Cluster)
  – alle drei gemeldet, /F behoben, danach fehlerfrei, Inhalte gleich;
  außerhalb cvfchk.py/cvfchk3.py 0 Fehler, fsck der inneren Abbilder und
  des Trägers sauber, 30 Dateien gleich. Unbekannt bleibt, ob MS-DOS
  6.22/Windows einen von PACKDISK angelegten Container annimmt (beim
  Nutzer in 86Box). Offen: `/COMPRESS`.
  Test mit Spielen (16.11.2026, in QEMU): DOOM 1.9 Shareware und Digger
  per XCOPY in je einen 20-MB-Container (DS6 und DS3), COMP gleich,
  `doom -timedemo demo1` und Digger vom Container in der Box, CHKDSK,
  PACKDISK /CHECK, cvfchk/fsck danach sauber. Dabei behoben: (1) eine
  geparkte Box kannte Laufwerke nicht, die nach ihrem Start eingehängt
  wurden (LOOP, DEVLOAD) – „Ungültiges Laufwerk“; BOXSHELL gleicht die
  CDS jetzt vor jedem Programm ab (`cds_sync`: neue eintragen, aus-
  gehängte mit Flags C000h löschen, vorhandene behalten ihr
  Verzeichnis). (2) Ein beschreibbar eingehängtes Abbild ließ sich von
  anderen öffnen (PACKDISK /CHECK lief auf den eingehängten Container) –
  loop_attach setzt IFS_F_WRITE auf dem Eintrag des Kernels, damit
  greift open_for_write. Vom Nutzer in 86Box: echter MS-DOS-6.22-
  Container (DriveSpace Version 2, innen 453 MB FAT16, 8-KB-Cluster,
  65.509 Cluster) angelegt – vom Nutzer in 86Box: NC und Spiele laufen
  vom eingehängten Laufwerk; PACKDISK /CHECK meldet aber 1.492 Sektoren
  „belegt, als frei markiert“ und 1 umgekehrt – vermutlich liest PACKDISK
  (und damit auch der Schreibweg in loop.c, gleiche Deutung) etwas am
  echten Format falsch. Dafür `/CHECK … /V` (erste Abweichungen mit
  Sektor, Cluster, rohem MDFAT-Eintrag, FAT-Wert und Aufbau). Danach lief
  beim Nutzer ScanDisk unter MS-DOS (keine Meldung) – seitdem stimmen
  alle 32.559 Cluster mit der BITFAT überein (die Deutung des Formats
  gilt; die 1.492 lagen vermutlich an einer veralteten BITFAT – DRVSPACE
  schreibt sie verzögert –, die ScanDisk still neu schrieb). Übrig: 17
  Sektoren „frei, als belegt markiert“ am Stück direkt am Datenanfang
  (ab 1.123, Daten ab 1.107; Aufbau: Bootblock 801, MDFAT ab 258,
  dcluster 0011h) – unschädlich, Herkunft offen (evtl. von MS-DOS
  reserviert); dort kein /F, unser Schreibweg nimmt nur freie Bits.
  Danach schrieb der Nutzer unter AT-DOS in den Container (257 Cluster
  mehr, /CHECK und CHKDSK sauber, die 17 unverändert); ScanDisk von
  MS-DOS 6.22 meldet seitdem in E:\NC „Daten, die mit DoubleSpace
  komprimiert wurden“ (braucht DRVSPACE.MR1 + DBLSPACE.BIN) – MS-DOS
  hält unsere gepackten Cluster für DoubleSpace-Daten. Unser Packer
  schreibt „JM“ 00 ver (ver aus dem ersten gelesenen gepackten Cluster,
  sonst 0) und Bit 21 des MDFAT-Eintrags immer 0. Zur Klärung zählt
  `/CHECK … /V` jetzt Kopf (4 Byte) und Bit 21 aller gepackten Cluster
  (`survey`). Ergebnis beim Nutzer: MS-DOS-Cluster „JM 00 00“ (23.229),
  unsere „DS 00 02“ (224), Bit 21 überall 0. Ursache: der Container
  trägt die Kennung „MSDBL6.0“ (MS-DOS 6.22 legt ihn so an), loop.c nahm
  daraus DoubleSpace. Jetzt liest `dbl_probe` beim Einhängen den Kopf
  des ersten gepackten Clusters (erste 32 MDFAT-Sektoren) und nimmt
  dessen Art und Version; beim Lesen gilt: einmal JM gesehen -> JM.
  Ohne gepackten Cluster bleibt es bei der Kennung. In QEMU geprüft
  (Testcontainer auf „MSDBL6.0“ umgestellt, COPY hinein: neue Cluster
  „JM 00 00“, cvfchk 0 Fehler, fsck sauber, Inhalte gleich).
  Vom Nutzer in 86Box bestätigt (16.11.2026): gesicherte VHD zurück,
  unter AT-DOS `XCOPY C:\DOS` in den echten MS-DOS-6.22-Container,
  /CHECK /V: alle 23.457 gepackten Cluster „JM 00 00“; ScanDisk von
  MS-DOS 6.22: „DriveSpace-Datenträger E enthielt keine Fehler“. Damit
  ist Schreiben in echte DriveSpace-6-Container bestätigt.
  DriveSpace 3 (Windows 98, vom Nutzer in 86Box, 16.11.2026): Laufwerk
  unter Windows 98 auf DriveSpace 3 umgestellt (479-MB-Container, innen
  2 GB FAT16 mit 32-KB-Clustern, 65.509 Cluster – knapp unter der
  Grenze 65.535 von loop.c): PACKDISK /CHECK /V „Keine Fehler“, 8.319
  Cluster „JM 00 00“, 115 „JM 00 01“, kein SQ, nichts zerstückelt
  (Compression Agent nicht gelaufen); eingehängt CHKDSK sauber, mc
  läuft vom Laufwerk. Danach Komprimierungs-Agent (UltraPack für alte
  Dateien, sonst HiPack): /CHECK /V „Keine Fehler“, 809 Cluster „SQ 00
  00“, 7.639 „JM 00 01“, 4 „JM 00 01“ mit Bit 0; Bit 0 von Byte 3 des
  MDFAT-Eintrags (DS3) steht bei allen SQ-Clustern – vermutlich Merker
  des Agenten, loop.c liest darüber hinweg und schreibt 0. Eingehängt
  (/RO): mc, Textdateien und Stunts laufen – SQ-Entpacker an echten
  Daten bestätigt. PACKDISK /COMPRESS X: (Wunsch des Nutzers, 16.11.
  2026; in QEMU geprüft: 40-MB-FAT16 mit 146 Dateien und 13 MB frei –
  DS6 in einem Lauf, Container 11 -> 23 MB; DS3 mit Strg+C nach ~70
  Dateien abgebrochen, derselbe Aufruf setzt fort, wächst 11 -> 38 MB;
  je cvfchk 0 Fehler, fsck innen/außen sauber, alle 146 Inhalte gleich,
  X: danach nur noch DRVSPACE.000): mkcvf(mb, tnow, …) aus /CREATE
  herausgelöst – BITFAT/MDFAT/inneres FAT für die Höchstgröße (Feld 62),
  Datei nur tnow Sektoren (freier Platz minus /RESERVE, Vorgabe 1 MB);
  loop.c nimmt dend ohnehin aus der Dateigröße. Schleife: cvf_geom +
  Wachsen um den freien Platz (`cvf_grow`: DosNewSize, altes MDR nullen,
  MDR ans neue Ende, höchstens bis BITFAT/Feld 62), cvf_free (Nullbits
  der BITFAT) minus Rand 2·spc+16, LOOP_ATTACH, walk_tree `c_visit`:
  Verzeichnisse anlegen, je Datei passt ceil(size/512) + Rand nicht in
  den geschätzten Platz -> merken (c_want) und weiter, sonst copy_file,
  Datum/Attribute, R am Original weg, Original löschen (geht das nicht:
  Kopie wieder weg), leere Verzeichnisse beim Verlassen per RmDir;
  übersprungen: Container, EA DATA. SF, Bezeichnung, Offenes/Unlesbares.
  Die Schätzung ist eine obere Grenze (gepackt nie größer, Nullsektoren
  am Ende fallen weg) – so läuft der Container nie voll (dort meldete
  loop.c einen Fehler erst beim Sync). Danach LOOP_DETACH, nächste
  Runde, Ende wenn nichts mehr gemerkt ist oder weder gewachsen noch
  verschoben wurde. Fortsetzen: vorhandenes X:\DRVSPACE.000 wird
  genommen, ein vom Abbruch noch eingehängtes vorher ausgehängt (LOOP_INFO
  cdrive/path). Startlaufwerk (ATDOS.SYS im Stamm) abgelehnt, Container
  versteckt+System; PACKDISK hat jetzt den LFN-Merker (lange Namen
  bleiben – innen im EA-Format bei LONGNAMES=AUTO). Grenzen: Buchstaben
  werden nicht getauscht (Hinweis auf LOOP=), Zerstückelung der
  Containerdatei durch die Lücken (> ~6.000 Stücke -> DEFRAG, dann
  fortsetzen). Vom Nutzer in 86Box bestätigt (16.11.2026): ZIP 250
  (126 Dateien) komprimiert – 237-MB-Container DS6, CHKDSK innen und
  /CHECK /V sauber, 273 von 314 Clustern gepackt (die versteckte Datei
  innen war ATDOS.SYS – der Nutzer hatte danach SYS I: auf das Loop-
  Laufwerk gemacht). Vorsorglich bleiben Dateien mit Attribut System im
  Stamm (Startdateien anderer DOS) wie bei DRVSPACE auf dem Träger. PACKDISK nimmt Schalter und Namen in jeder Reihen-
  folge (`opt` nur am Wortanfang, ohne ':' mit Wortende; `posw` = n-tes
  Wort ohne '/'; in QEMU geprüft). Danach unter AT-DOS beschrieben (XCOPY C:\DOS, 105
  Dateien, Löschen): CHKDSK und /CHECK /V sauber, 333 neue Cluster „JM
  00 00“, „JM 00 01“ von 7.639 auf 7.520 (frei gewordener Platz);
  ScanDisk von Windows 98: „DriveSpace-Laufwerk E: enthielt keine
  Fehler“ – Schreiben in echte DriveSpace-3-Container bestätigt. Offen:
  zerstückelte Cluster (keine entstanden).
  Superblock wie das Original (16.11.2026; Anlass: Windows 98 lehnte
  einen PACKDISK-Container ab – „DRVSPACE474, mit dieser Version nicht
  kompatibel“): PACKDISK kopierte den inneren Bootblock in den
  Superblock, dadurch standen bei 26h 29h (Signatur des erweiterten BPB)
  und ab 27h Seriennummer/Bezeichnung/„FAT16“ an Stellen, die DriveSpace
  selbst belegt. Verglichen mit `/CHECK /V` (zeigt jetzt die ersten 96
  Byte) an einem leeren Container von MS-DOS 6.22 und dem Windows-98-
  Container: Kennung „MSDBL6.0“ (beide), Sprung EB 58/EB 6E, 0Eh = FAT
  ab Bootblock (16 bei DS6, 32 bei DS3, innerer Bootblock ebenso
  reserviert), 13h = 0 und 20h–23h immer die vorgetäuschte Gesamtzahl,
  18h/1Ah = 17/6, 24h MDFAT − 1, 26h = 9 (log2 Bytes je Sektor), 27h
  Bootblock, 29h Stamm, 2Bh Daten − 2 als Vielfaches von spc (MS-DOS:
  304 = 19·16, Windows: 320 = 5·64), 2Dh dcluster = 2Bh / spc − 2
  (17 bzw. 3 – kein freier Wert), 32h log2 spc, 33h Version (2 bei 6.22,
  0 bei Windows 98 DS3), 39h „16  “/„12  “ nur DS6, 3Eh Größe in MB.
  Unbekannt und 0 gelassen: 30h/34h (Windows 98: 1), 36h (6.22: 091Ah,
  Windows 98: 10C8h), 40h/44h (Windows 98: 14h/0Ah, vermutlich vom
  Komprimierungs-Agenten). loop.c nimmt bei Version 2 JM (6.22 schreibt
  „MSDBL6.0“). In QEMU geprüft: DS6 und DS3 mit 12 MB angelegt, XCOPY
  \DOS, CHKDSK, /CHECK, cvfchk/cvfchk3 0 Fehler, fsck innen und außen
  sauber, 105 Dateien gleich. Beim Nutzer danach: MS-DOS-ScanDisk
  „FAT-Datenträgerbyte fehlt“, Windows 98 DS6 „beschädigt, Ladefehler
  13“ (DRVSPACE045, also als Format erkannt), DS3 weiter DRVSPACE474.
  Zweiter Schritt: beide echten Container haben die FAT immer mit 256
  Sektoren (für 65.536 Einträge) und den Datenbeginn direkt hinter dem
  Stamm (2Bh = res + 256 + 32, schon Vielfaches von spc) – PACKDISK nahm
  eine knappe FAT und eine Lücke vor den Daten; jetzt `spf = 256` fest.
  `/CHECK /V` zeigt zusätzlich die ersten 64 Byte des Bootblocks und 8
  Byte der FAT. In QEMU geprüft (12 MB DS6 mit FAT12, 12 MB DS3, 20 MB
  DS6 mit FAT16: Superblock 29h/2Bh/2Dh = 0110h/0130h/0011h wie MS-DOS;
  XCOPY \DOS, CHKDSK, /CHECK, cvfchk 0 Fehler, fsck innen/außen
  sauber, 105 Dateien gleich). Offen: Annahme durch Windows 98/MS-DOS;
  für DS3 fehlt eine Vorlage, die Windows 98 selbst neu angelegt hat
  (der verglichene Container war umgewandelt, Version 0).
  Dritter Schritt (Build 714 beim Nutzer weiter „FAT-Datenträgerbyte
  fehlt“; Vergleich mit einem frisch von MS-DOS 6.22 angelegten 38-MB-
  Container per `/CHECK /V`): der innere Bootblock von MS-DOS meldet
  **zwei FATs** (10h = 2, im Container gibt es nur eine – die zweite
  spiegelt die erste; der Stamm liegt für das innere Laufwerk hinter
  beiden), Gesamtzahl 20h = Superblock + 256, Geometrie 32/64, Laufwerk
  24h = 0, Bezeichnung „COMPRESSED“; der Superblock dagegen 1 FAT und
  17/6. PACKDISK schreibt das jetzt genauso (loop.c und /CHECK rechneten
  ohnehin mit der Zahl der FATs aus dem Bootblock). Der MS-DOS-Container
  hatte Sprung EB 3C (der 236-MB-Container EB 58) und BITFAT/MDFAT für
  512 MB auch bei 38 MB – PACKDISK legt sie weiter nach /CREATE-Größe an.
  In QEMU geprüft (12 MB DS6, 12 MB DS3, 20 MB DS6: XCOPY \DOS, CHKDSK,
  cvfchk 0 Fehler, fsck innen/außen sauber, 105 Dateien gleich).
  Beim Nutzer danach: Datenträgerbyte in Ordnung, ScanDisk meldet „Die
  Sicherungskopie der FAT ist falsch“. Vierter Schritt: Feld 3Eh =
  Höchstgröße wie MS-DOS (bei FAT16 immer 512 MB, DS3 2048 MB; FAT12 nur
  bis 32 MB, dann die echte Größe – dmsdos leitet die FAT-Art aus 3Eh ab,
  > 32 = FAT16), BITFAT und MDFAT dafür (`mx`, `TX`, `mcl` in mkcvf).
  Vermutung: DRVSPACE bestimmt aus 3Eh, wo es die gespiegelte zweite FAT
  liest. /COMPRESS wächst weiter nur bis zum freien Platz.
  Beim Nutzer (Build 716) weiter „MS-DOS-Datenträgerbyte fehlte“.
  Fünfter Schritt: die Lage folgt in beiden Vorlagen fest aus der
  Höchstgröße – BITFAT = MB/2 + 1 Sektoren, MDFAT = Einträge für 65.536
  Cluster + 31 (DS6 512 + 31 = 543, DS3 643 + 31 = 674), Bootblock also
  801 bzw. 1.700 wie bei MS-DOS 6.22/Windows 98 (PACKDISK lag 1 bzw. 30
  Sektoren daneben); dazu Sprung EB 3C (DS6), innere OEM-Kennung
  „MSDBL6.0“, unbekannte Felder wie die Vorlagen (DS6 2Fh = 40h, 36h =
  091Ah; DS3 30h = 34h = 1, 36h = 10C8h). In QEMU geprüft (20/12 MB DS6,
  12 MB DS3: XCOPY \DOS, CHKDSK, cvfchk 0 Fehler, fsck innen/außen
  sauber, 105 Dateien gleich; 20-MB-Superblock 24h = 0101h, 27h = 0321h
  wie MS-DOS). Reihenfolge der Prüfung beim Nutzer: erst DRVSPACE
  (MS-DOS 6.22), dann /DS3 (Windows 98), dann DoubleSpace.
  Beim Nutzer weiter „Datenträgerbyte fehlte“. Statt weiter zu raten:
  `PACKDISK /CMP Vorlage Datei` vergleicht die Verwaltungssektoren
  zweier Container jeweils an der gleichen Stelle ihres Aufbaus
  (Superblock, 1. BITFAT-/MDFAT-Sektor, Bootblock, reservierte Sektoren
  dahinter – nur Abweichungen –, 1./2./letzter FAT-Sektor, 1. Stamm-
  sektor, die letzten beiden Sektoren); je Sektor höchstens 30
  Abweichungen als Stelle:Vorlage/Datei, passt auf einen Bildschirm.
  In QEMU geprüft (20 MB gegen 16 MB: nur Gesamtzahl, FAT-Art,
  Bezeichnung, Seriennummer).
  Sechster Schritt (17.11.2026): der Nutzer hat je einen leeren
  Container von MS-DOS 6.22 (38 MB, DS6) und von Windows 98 (DS3, vom
  Komprimierungs-Agenten behandelt) als Datei geschickt (nur zum Testen,
  nicht im Repository). Byte für Byte verglichen: Superblock und FAT bis
  auf Größe gleich. Gefehlt hat das Datenträgerbyte an zwei Stellen –
  Sektor hinter dem Bootblock (DS6 `F8 'D' 'R' 00 F8`, DS3 nur `F8`) und
  im MDR-Sektor Byte 4 = F8h (nur DS6; DS3 hat dort 0); der Rest des
  MDR-Sektors ist alter Platteninhalt. DS3 wie Windows 98: innen immer
  2 GB (65.509 Cluster zu 32 KB, Gesamtzahl 3FFA80h, unabhängig von der
  Containergröße), innerer Bootblock Geometrie 17/6 und Sprung EB 6E
  (DS6: 32/64, EB 3C). Offen: Superblock 40h/44h (Windows 98: 14h/0Ah,
  vermutlich Agent). In QEMU geprüft (30 MB DS6, 12 MB DS6/DS3: XCOPY
  \DOS, CHKDSK, cvfchk/cvfchk3 0 Fehler, fsck innen/außen sauber, je 105
  Dateien gleich; Vergleich mit den Vorlagen nur noch Größe, Bezeichnung,
  Seriennummer, Startcode).
  Beim Nutzer (86Box, MS-DOS 6.22, 17.11.2026): ein mit Build 719 frisch
  angelegter 30-MB-Container wird von DRVSPACE beim Start eingebunden
  (MSD: E: DriveSpace 58 MB, CVF L:\DRVSPACE.000; DriveSpace schreibt
  beim Einbinden Bytes 6–8 im Sektor hinter dem Bootblock). Die Meldung
  „MS-DOS-Datenträgerbyte fehlte“ betraf das Trägerlaufwerk, ein ZIP 250
  (Iomega-Aufteilung, Partition 4), das unser FORMAT mit F8h angelegt
  hatte: ScanDisk ersetzte FAT[0] durch F0h (BPB blieb F8h) – MS-DOS
  sieht das ZIP über das Adaptec-BIOS als Wechsellaufwerk und erwartet
  F0h. Jetzt meldet DosQFSInfo Wechselplatten mit `FSI_REMDISK` (10h),
  FORMAT (ufat_fmt.c) nimmt dort F0h in BPB und FAT (in QEMU mit
  `scsi-hd,removable=on` am lsi53c895a geprüft, fsck sauber).
  Zweiter Fund dabei (50-MB-IDE-Platte in 86Box, mit AT-DOS-FDISK
  angelegt): ScanDisk von MS-DOS konnte die letzten Cluster (27.652 bis
  27.706, ein Zylinder) nicht lesen – FDISK legte die Partition bis zum
  echten Plattenende an, das BIOS meldet per INT 13h/08h aber einen oder
  mehrere Zylinder weniger, MS-DOS liest dahinter nichts. Jetzt meldet
  DosDiskInfo in `rsv` die ganzen Zylinder, die das BIOS nicht sieht
  (disk_geo, nur bei BIOS-Zylindern unter 1024), FDISK rechnet die
  Platte darauf herunter wie das FDISK von MS-DOS. In QEMU geprüft
  (Platte 102 Zylinder, BIOS-Geometrie 100: FDISK zeigt 48 statt 50 MB).
  Dazu immer auf ganze BIOS-Zylinder abgerundet: die 50-MB-Platte des
  Nutzers hatte 111.150 Sektoren bei 64 × 32 (54,27 Zylinder), FDISK legte
  die Partition bis Sektor 111.149 an, ScanDisk markierte Cluster 27.652–
  27.717 als defekt (Abbilder vorher/nachher verglichen: sonst nichts
  geändert). FORMAT schreibt seit 25.11.2026 die BIOS-Geometrie in den BPB
  (DosQFSInfo meldet in `fapi_fsinfo.disk` die Platte, FORMAT holt Köpfe/
  Sektoren per DosDiskInfo; vorher fest 16/63 bzw. bei FAT32 255/63 –
  MS-DOS-Bootsektoren lesen per CHS damit). Geprüft QEMU (8/32) und 86Box
  386DX/40 am AHA-154x (64/32), fsck sauber.
  Vorhandene Partitionen bleiben, wie sie sind (neu anlegen).
  Alle drei Änderungen (F0h, rsv, ganze Zylinder) auf `5.x` zurückportiert
  (Wunsch des Nutzers; in QEMU fdisk /status geprüft).
  Vom Nutzer in 86Box bestätigt (17.11.2026, Build 724): ZIP neu
  formatiert, Container mit PACKDISK /CREATE angelegt, unter MS-DOS 6.22
  von DRVSPACE eingebunden; ScanDisk: „DriveSpace-Datenträger F enthielt
  keine Fehler“, Trägerlaufwerk M ebenso – PACKDISK-Container (DS6) von
  MS-DOS angenommen. Lehre: das ZIP vorher mit EJECT/SHUTDOWN abmelden –
  sonst steht im FAT-Eintrag 1 der Merker „nicht sauber“ (7FFFh), den
  ScanDisk von MS-DOS 6.22 als „Datenträgerbyte fehlte“ meldet (auch
  mtools liest die FAT dann nicht). Entscheidung des Nutzers: auf
  Wechselplatten den Merker nicht benutzen (EJECT bringt 86Box auf dem
  Mac zum Absturz) – fat.c `mark_in_use` lässt ihn bei IS_REM stehen,
  setzt einen alten 7FFFh beim ersten Schreiben zurück, macht FSInfo
  (FAT32) trotzdem ungültig; fat_mount wertet ihn dort nicht aus (kein
  AUTOCHECK, wie Disketten). In QEMU geprüft (scsi-hd removable, 7FFFh
  vorbelegt, MD ohne SHUTDOWN, QEMU hart beendet: FFFFh, fsck sauber).
  Auch auf 5.x. Nächster Schritt: /DS3 unter Windows 98, dann DoubleSpace.
  /DS3 unter Windows 98 (Build 724): „Ladefehler Nr. 13, DRVSPACE045“
  (Format erkannt, beim Laden abgelehnt). Gegen die Windows-98-Vorlage
  fehlten nur Superblock 40h/44h = 14h/0Ah und `08 22` hinter F8h im
  Sektor nach dem Bootblock – jetzt wie die Vorlage (Bedeutung offen; die
  Vorlage war umgewandelt und vom Agenten behandelt). Erbeten: ein von
  Windows 98 frisch angelegter leerer DS3-Container als Vorlage.
  Beim Nutzer weiter DRVSPACE045. Vorlage geschickt (ZIP 250, Windows 98
  „Leeres Laufwerk erstellen“ über das ganze ZIP, 237 MB): im ganzen
  Verwaltungsbereich Byte für Byte gleich wie PACKDISK, nur Bezeichnung,
  Seriennummer, Startcode (Windows: Nullen) und Eintrag „ZIP“ im inneren
  Stamm anders. `PACKDISK /CREATE … 200 /DS3` lädt Windows 98 (vom
  Nutzer bestätigt, 17.11.2026), 30 MB nicht. Vermutung „innen 2 GB zu
  viel“ widerlegt: ein von Windows 98 per „Leeres Laufwerk erstellen“
  auf der Festplatte angelegter 30-MB-Container hat innen ebenfalls 2 GB
  und denselben Aufbau. Einziger Unterschied: Windows setzt in der
  BITFAT die Bits hinter dem letzten Datensektor bis zum Ende ihres
  16-Bit-Worts (MDR-Sektor und was hinter dem Dateiende läge) auf
  „belegt“ – beim 237-MB-Container endete der Datenbereich auf einer
  Wortgrenze, bei 200 MB nicht (lud trotzdem). MS-DOS 6.22 (DS6) setzt
  sie nicht. PACKDISK jetzt bei /DS3 ebenso (`bf_pad`: beim Anlegen,
  beim Wachsen in /COMPRESS alte löschen und neue setzen; /CHECK
  vergleicht nur Bits im Datenbereich und lässt die anderen stehen).
  In QEMU geprüft: 30 MB DS3 gleich der Windows-Vorlage bis auf
  Bezeichnung/Seriennummer/Startcode, XCOPY \DOS, /CHECK „Keine
  Fehler“, /COMPRESS lässt ihn auf 97 MB wachsen (Füllwort danach
  7FFFh), cvfchk3 0 Fehler, fsck innen/außen sauber. Vom Nutzer in
  86Box bestätigt (17.11.2026): ein so angelegter 30-MB-DS3-Container
  wird von Windows 98 direkt eingebunden – die Füllbits waren die
  Ursache für DRVSPACE045. Danach unter Windows 98 Dateien hinein-
  kopiert, ScanDisk von Windows 98 ohne Fehler (vom Nutzer bestätigt,
  17.11.2026) – PACKDISK /DS3 damit unter Windows 98 lesend und
  schreibend angenommen; danach unter AT-DOS `PACKDISK /CHECK
  /V` „Keine Fehler“. Nächster Schritt: DoubleSpace.
  DoubleSpace (MS-DOS 6.20, 17.11.2026): Abbild eines ZIP 250 vom
  Nutzer (nur zum Testen, nicht im Repository), leerer Container
  DBLSPACE.000 (45 MB, SHR) – Aufbau Byte für Byte wie DriveSpace 6.22
  (MDFAT 258, Bootblock 801, FAT 256 Sektoren, dcluster 17, 3Eh = 512,
  2Fh = 40h, 36h = 091Ah, „F8 44 52 00 F8“ hinter dem Bootblock, MDR mit
  F8h), nur Kennung „MSDSP6.0“ (6.22: „MSDBL6.0“ – die Kennung taugt
  also nicht zur Unterscheidung) und Version 33h = 0 (6.22: 2).
  Unterschied liegt im Packverfahren (DS statt JM – Folge des Stac-
  Prozesses 1994). loop.c nahm wegen „MSDSP“ JM; jetzt zählt nur die
  Version: 2 -> JM, 0 -> DS (DS3 weiter JM). In QEMU geprüft: der echte
  Container (SHR) eingehängt, XCOPY \DOS, CHKDSK, SHUTDOWN, cvfchk 0
  Fehler (227 Cluster „DS 00 02“), fsck des Inneren sauber, Inhalte
  gleich. Zweites Abbild (Stunts unter MS-DOS 6.20 hineinkopiert): 147
  gepackte Cluster, alle „DS 00 02“ wie unser Packer, Bit 21 überall 0;
  cvfchk 0 Fehler. In QEMU: Container eingehängt, XCOPY F:\STUNTS nach
  C:, alle 220 Dateien gleich mit den nachgebaut entpackten – Entpacker
  DS an echten Daten bestätigt. Das ZIP
  hatte von MS-DOS-FORMAT selbst BPB F0h, FAT F8h – daher meldete
  ScanDisk 6.20 „FAT-Datenträgerbyte fehlt“ (nicht AT-DOS).
  Vom Nutzer in 86Box bestätigt (17.11.2026): unter AT-DOS weitere
  Spiele in den echten DoubleSpace-6.20-Container kopiert, danach
  ScanDisk von MS-DOS 6.20: „DoubleSpace-Datenträger F enthielt keine
  Fehler“, Trägerlaufwerk M ebenso – Schreiben in DoubleSpace bestätigt.
  PACKDISK /DBL (Wunsch des Nutzers, 17.11.2026): `/CREATE … /DBL` und
  `/COMPRESS X: /DBL` (Container X:\DBLSPACE.000; vorhandenes
  DBLSPACE.000 wird beim Fortsetzen ohne Schalter erkannt) – Aufbau wie
  DS6, nur Kennung „MSDSP6.0“ in Superblock und innerem Bootblock und
  Version 0 (`dbl`, `CVF_ID`, `CVF_NAME`); loop.c packt danach DS.
  /CHECK nennt Version 0 „DoubleSpace-Format“. In QEMU geprüft: 20 MB
  angelegt, XCOPY \DOS, CHKDSK, /CHECK, SHUTDOWN; 227 Cluster „DS 00
  02“, cvfchk 0 Fehler, fsck innen sauber, Dateien gleich; gegen die
  leere 6.20-Vorlage weicht der Superblock nur in der Gesamtzahl ab.
  Vom Nutzer in 86Box bestätigt (17.11.2026): mit PACKDISK /DBL unter
  AT-DOS angelegter Container – ScanDisk von MS-DOS 6.20 ohne Fehler.

- **Loop-Laufwerke und DriveSpace** (Konzept 15.11.2026, Version 6.1):
  `docs/LOOP-DBLSPACE.md` – Datei als Blockgerät (ISO, IMG, VHD), zuerst
  über eine Extent-Liste, darauf die Loop-Art im DriveSpace-6.x-Format (Werkzeug PACKDISK).
  **Big Lock abbauen über die Versionen** (Wunsch des Nutzers: `klock`
  ist vor 7.0 weg): `docs/BIGLOCK.md`. Noch kein Code.

- Komprimierung: Ein DoubleSpace-Container hat Schwächen (feste Größe,
  geschätzter freier Platz, ein Fehler trifft das ganze Laufwerk); besser
  ist sie im Dateisystem eingebaut wie bei NTFS (ab NT 3.51, Attribut pro
  Datei, Blöcke von 16 Clustern) bzw. ZFS/btrfs (pro Block, Unkomprimierbares
  bleibt roh) – braucht Extents statt FAT-Kette, schnelles LZ-Verfahren
  für den 386. FAT32 bleibt davon unberührt. Eigenes Dateisystem mit
  Komprimierung: Option für 6.x/7.0, noch nicht entschieden.
  DoubleSpace bleibt im Plan (Entscheidung des Nutzers), vor allem wegen
  der Grundlage: **Laufwerk aus einer Datei** (Loop-Device) im Kernel –
  eine Datei auf einem eingehängten Laufwerk wird als Blockgerät
  eingehängt (auch für Disketten- und Plattenabbilder nützlich). Darauf
  die Loop-Art LOOPK_DBL (Containerdatei `DBLSPACE.nnn`, Format von MS-DOS 6
  zum Austausch), Einhängen über `LOOP`, Werkzeug `PACKDISK` zum Anlegen,
  Umwandeln und Prüfen (/CREATE, /COMPRESS, /CHECK). Name
  (Entscheidung des Nutzers, 16.11.2026): eigene Programme tragen keine
  Microsoft-Produktnamen; DoubleSpace/DriveSpace nur beschreibend für das
  Format, `DBLSPACE.nnn`/`DRVSPACE.nnn` und `MSDBL6.0`/`MSDSP6.0` bleiben
  (gehören zum Format). Zurückgestellt auf 6.1 (Entscheidung des
  Nutzers, 12.11.2026) – gehört nicht mehr zum Release von 6.0.
