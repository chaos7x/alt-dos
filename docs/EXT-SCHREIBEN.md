# ext2, ext3 und ext4 schreibend (Konzept, 11.12.2026)

Stand: **Stufe 0, 1, 1b, 2 und 3 umgesetzt (12.12.2026)**, Start von
ext2/ext3 und Umbenennung in `EXT.IFS`/`UEXT.EXE` (17.12.2026), Abschnitte
„Stand Stufe 0 und 1“, „Stand Stufe 1b“, „Stand Stufe 2“ und „Stand
Stufe 3“ unten; Stufe 4 offen (Stufe 3 auf Wunsch des Nutzers: „an ext3 kann
man sich noch heranwagen“). Konzept auf `main` seit
11.12.2026, Umsetzung auf Wunsch des Nutzers („Merkliste und Stufe 0
und 1?“, 12.12.2026).
Fragen zu Schalter, Startprüfung, CHKDSK und Zeitzone am 11.12.2026
vom Nutzer beantwortet (Ende des Dokuments).
Anlass: Frage des Nutzers „Kann es sein, dass kein modernes FS in AT-DOS
unterstützt wird?“ und „Welches lässt sich gut für 16 Bit umsetzen?“ –
Antwort war die Rangfolge unten, vom Nutzer bestätigt („Ok. Passt“).

Ergebnis vorweg:

- **ext2 schreibend** passt gut zu 16 Bit: Blöcke 1–4 KB, 32-Bit-
  Blocknummern, Bitmaps je Gruppe, keine Bäume außer dem (optionalen)
  htree der Verzeichnisse. Aufwand etwa wie `HPFS.IFS` Stufe 2a.
- **ext3** ist ext2 plus Journal (JBD2, physisch: ganze Blöcke werden
  vorab ins Journal geschrieben). Zuerst das **Nachspielen** beim
  Einhängen (hilft schon dem Lesen nach einem Linux-Absturz), danach
  **eigene Transaktionen** – ein FAPI-Auftrag = eine Transaktion, sofort
  zurückgeschrieben, das Journal ist nach jedem Auftrag wieder leer.
- **ext4 schreibend nur für verstandene Merkmale**: Extents, 64 Bit
  (Gruppendeskriptoren 64 Byte, Blöcke weiter unter 2^32), flex_bg,
  uninit_bg/gdt_csum, metadata_csum mit CRC32C, extra_isize, huge_file,
  dir_nlink. Alles andere hängt das Modul wie heute nur lesend ein.
- Nicht in 6.x: NTFS schreibend (nur lesend, `docs/HPFS-NTFS.md`), JFS,
  XFS, Btrfs (7.0). Start von ext2/ext3 kam später doch (17.12.2026,
  Abschnitt „Start von ext2/ext3“).
- Alles bleibt in **`EXT.IFS`** (`ifs/ext.c`), eigener Code nach den
  offenen Beschreibungen, Muster `HPFS.IFS`. Prüfung mit `e2fsck -fn`
  nach jedem Schreibtest.

## Ist-Stand (`main`, 11.12.2026)

`EXT.IFS` (8,4 KB, `docs/DATEISYSTEME.md` „ext2/3/4 und exFAT als
Module“) hängt ext2/3/4 lesend ein: Superblock, Gruppendeskriptoren 32/64
Byte, Inodes beliebiger Größe, Extent-Baum beliebiger Tiefe und
indirekte Blöcke, Verzeichnisse linear (auch htree), Inline-Daten,
UTF-8-Namen in die Codepage der Sitzung, 8.3-Ersatznamen. Schreiben
lehnt es ab („schreibgeschützt“); ein Journal mit `needs_recovery` wird
nicht nachgespielt (man sieht den Stand vor dem Absturz). Zwei Plätze
(`NSLOT` 2) mit je etwa 10 KB Puffern (`db`, `xb` je 4 KB).

Die Modul-Schnittstelle zum Schreiben gibt es seit HPFS (6.6):
`IFSM_CREATE/WRITE/CLOSE/REMOVE/MKDIR/RMDIR/MOVE/SPACE/SETINFO/
TRUNCATE/BMAP/STATE`, `DH_BLKWRITE` über den DMA-Puffer.

## Stand Stufe 0 und 1 (12.12.2026)

Umgesetzt, abweichend vom Entwurf in drei Punkten:

- **Zeitzone über `DH_TZ` (39) statt `DH_UTCOFS`**: der Kernel liefert
  nur den Wert von `TZ` aus der Umgebung des aufrufenden Tasks (BX =
  Puffer im Modul, CX = Größe -> AX = Länge, 0 = nicht gesetzt); die
  Suche steht in `kernel/modfs.c` (`mod_tz`, KTEXT5), weil im ersten
  Codesegment nur noch gut 100 Byte frei waren. Das Modul zerlegt die
  POSIX-Regel selbst (`tz_fetch`, nur bei Änderung, wie `apps/tz.c`),
  ohne `TZ` gilt `CET-1CEST,M3.5.0,M10.5.0/3`. Lesen rechnet damit
  jetzt auch um (ext speichert UTC).
- **`DH_BLKSYNC` (40)** ist da (heute `blk_flush`, schreibt den ganzen
  Blockcache), wird erst mit dem Journal (Stufe 3) gebraucht.
- **htree ohne Teilen**: Einfügen sucht das Blatt über den Index (Hashes
  `half_md4`, `tea`, `legacy`, mit und ohne Vorzeichen, gegen
  `debugfs dx_hash` geprüft); ist es voll, nimmt das Modul `INDEX_FL`
  weg und fügt linear ein (Rückfall aus dem Entwurf, Linux liest das
  Verzeichnis dann linear, `e2fsck -fD` baut den Index neu). Teilen
  von Blättern kommt, wenn es gebraucht wird.

Sonst wie unten beschrieben: Bitmaps und Gruppendeskriptoren je ein
Sektor im Puffer, am Ende jedes Auftrags geschrieben; Dateien mit
direkten und ein-/zwei-/dreifach indirekten Blöcken (Löcher bleiben),
`large_file`; Inodes 0644/0755 mit `/UID:n /GID:n`, ATTRIB +R/−R über
die Schreibbits; harte Verweise; Umbenennen mit `..` und
`links_count`; BMAP; Sauber-Bit (`IFSM_STATE`) beim ersten Schreiben
bzw. beim Herunterfahren. Schreibbar ist nur ext2 ohne Journal mit den
Merkmalen `filetype`, `sparse_super`, `large_file` (und `dir_index`),
Revision 0/1, sauber abgemeldet – alles andere (ext3, ext4, nicht
sauber) hängt das Modul wie bisher nur lesend ein; ein nicht sauberes
ext2 prüft erst AUTOCHECK mit `UEXT.EXE` (Stufe 1b). Schalter
`IFS=EXT.IFS /RO /UID:n /GID:n`, Meldung beim Laden „(ext2
schreibend)“ bzw. „nur lesend (/RO)“.

Fehler beim Test: `walk` benutzt `S->comp` als Arbeitspuffer – nach dem
Durchlaufen des Elternpfads stand dort nicht mehr der letzte Teil, CREATE
fand die vorhandene Datei nicht und legte einen zweiten Eintrag an
(e2fsck: „Duplicate entry“). `split_path` stellt ihn jetzt wieder her.

Größe: `EXT.IFS` 28.142 Byte (vorher 8.617), geladen 55.461 Byte
(Code + Daten 27.982, BSS 27.479) – nahe an der 64-KB-Grenze eines
Moduls. Für Stufe 2/3 müssen die Puffer daher in ein Segment per
`DH_KSEG` oder das Modul wird FX 2 (Stufe 0 unten). Erledigt am selben
Tag: die Verzeichnis- und Extent-Puffer `db`/`xb` (je 4 KB je Platz)
liegen in einem Segment per `DH_KSEG` (16 KB für beide Plätze, beim
Laden geholt), alle Lesehilfen nehmen ferne Zeiger (`modutil.h`
`MU_FARONLY`: `le16`/`le32` sind dort `le16f`/`le32f`). Geladen jetzt
39.809 Byte (Code + Daten 28.698, BSS 11.111); die ext2-Tests liefen
danach unverändert sauber. Diskette 4 war damit voll;
die Dateisystem-Module liegen seit 12.12.2026 auf Diskette 5
(`HDSYS5`, Entscheidung des Nutzers).

Geprüft in QEMU (reine Programmlogik, keine Hardware), nach jedem Lauf
`e2fsck -fn` sauber und Inhalte per MD5 gleich:

- ext2 mit 1-KB-Blöcken und htree-Verzeichnis (300 Dateien): COPY
  hinein (28 KB, 20 KB, 300 KB mit zweifach indirekten Blöcken), MD/RD,
  RD eines nicht leeren Verzeichnisses (abgelehnt), DEL, REN (auch nur
  Groß/Klein, Ziel vorhanden: abgelehnt), MOVE eines Verzeichnisses,
  ATTRIB +R (Modus 0444), Überschreiben einer Datei (kürzen),
  `ECHO >>`, 80 lange Namen ins htree-Verzeichnis, `DEL namen_1*.txt`
  (111 Dateien); MD auf ein vorhandenes Verzeichnis abgelehnt;
- ext2 mit 4-KB-Blöcken: 30 Kopien, DEL mit Platzhalter, MD in zwei
  Ebenen, Kopie innerhalb des Laufwerks;
- ext4 bleibt nur lesend (Abbild danach Byte für Byte gleich),
  `/RO` lehnt MD ab, nach SHUTDOWN `Filesystem state: clean`.

Offen aus dem Prüfplan: Linux-VM (`mount` ohne Warnung), htree mit
3.000 Einträgen, Rauchtest auf dem 386SX mit 2 MB.

## Stand Stufe 2 (12.12.2026)

`mount()` spielt das Journal nach, wenn `needs_recovery` und
`has_journal` gesetzt sind (`j_replay`, einmal je Einhängen,
`S->jtried`): Journal-Inode aus `s_journal_inum` (externes Journal:
nicht), Journal-Superblock v1/v2, dann drei Läufe ab `s_start` mit
`s_sequence` wie beschrieben (Ende, Widerrufe in einer Tabelle von
4.096 Einträgen per `DH_KSEG`, beim ersten Nachspielen geholt,
Nachspielen sektorweise über den DMA-Puffer, `ESCAPE` setzt die
Kennung zurück). Tags in allen Größen (8/12 Byte, mit `csum_v2` +2,
`csum_v3` 16), UUID hinter Tags ohne `SAME_UUID`. Danach Schranke
(`DH_BLKSYNC`), Journal-Superblock `s_start` = 0 und `s_sequence` =
Ende + 1 (wie e2fsck; bei `csum_v2/v3` Prüfsumme neu), Schranke,
`needs_recovery` aus dem Superblock (bei `metadata_csum` dessen CRC32C
neu, `crc32c` bitweise), Schranke, Superblock neu lesen. Prüfsummen
im Journal werden nicht geprüft; `async_commit` und `fast_commit`
spielt das Modul nicht nach – dann bleibt es beim Lesen des alten
Stands, im DMESG steht „Journal nicht nachgespielt (mit Linux e2fsck
prüfen)“, sonst „Journal nachgespielt“. Auch mit `/RO` wird
nachgespielt.

Geprüft in QEMU (reine Programmlogik): Journal mit `debugfs -w`
(`jo`/`jw`/`jc`, für ext4 `jo -c`) – vier Transaktionen: T1 ändert
den Datenblock einer Datei, T2 drei Blöcke (einer beginnt mit der
Journal-Kennung, also `ESCAPE`), T3 widerruft einen Block aus T2, T4
ohne Commit. ext3 (1-KB-Blöcke, `journal_incompat_revoke`) und ext4
(4-KB-Blöcke, `metadata_csum`, Journal `64bit` + `csum_v3`): nach dem
Start von AT-DOS ist das Abbild bis auf Zeitstempel im Superblock
(`s_wtime`, `s_lastcheck`, `s_kbytes_written` und dessen Prüfsumme)
gleich der Kopie, die `e2fsck -fy` nachgespielt hat; `e2fsck -fn`
sauber, Journal-Prüfsumme gleich. Das Modul geladen: 42.586 Byte.

## Stand Stufe 1b (12.12.2026)

Auf Wunsch des Nutzers („Dann baue erst einmal chkdsk“) umgesetzt:
`apps/task_uext.c` -> `UEXT.EXE` (Diskette 5, `\DOS\SYSTEM`,
`HDSYS5`; 20,4 KB Code, 2,6 KB Daten, BSS 52 KB). `CHKDSK X: [/F] [/V]`
und AUTOCHECK (`/AUTO`) starten es über den Namen des Moduls.

- Nimmt ext2 und ext3 (`FILETYPE`, `RECOVER`, `SPARSE_SUPER`,
  `LARGE_FILE`, `resize_inode`); ext4-Merkmale (Extents, 64 Bit,
  Prüfsummen …) lehnt es ab: „nur mit Linux e2fsck prüfbar“ (Stufe 4).
- Durchgang 1 liest die Inode-Tabellen blockweise: reservierte Inodes,
  Modus, Blockliste mit indirekten Blöcken (unzulässige Zeiger, doppelt
  belegte Blöcke), `i_blocks`, Größe gegen Blöcke, gelöscht ohne
  Löschzeit. Belegte Blöcke als Bitkarte in eigenen Segmenten (1 Bit je
  Block), Inodes je 1 Bit benutzt/Verzeichnis, 16-Bit-Namenszähler und
  4-Bit-Typ je Inode, Verzeichnistabelle sortiert.
- Durchgang 2 prüft jedes Verzeichnis (`rec_len`/`name_len`, `.`/`..`,
  Ziele gültig und benutzt, `file_type`, zweiter Name eines
  Verzeichnisses) und den htree (Stufen, Grenzen, sortierte Hashes,
  Hashbereich der Blätter; bei Fehler `INDEX_FL` aus).
- Durchgang 3: Erreichbarkeit vom Stamm, Unerreichbares nach
  `lost+found` (Name `#Inode`), `..` berichtigt; Durchgang 4:
  Verweiszähler, namenlose Inodes (leer: freigeben, sonst nach
  `lost+found`); Durchgang 5: Bitmaps und Zähler je Gruppe, Superblock.
- `/F` kopiert doppelt belegte Blöcke (wie e2fsck), spielt ein offenes
  Journal vorher nach (eigene Kopie des Nachspielcodes aus Stufe 2),
  leert die Orphan-Liste und setzt am Ende `VALID_FS`, `s_lastcheck` und
  den Einhängezähler 0. Ohne `/F` auf einem ext3 in Benutzung prüft es
  den Stand an Ort und Stelle (Hinweis „Journal nicht leer“).
- `EXT.IFS` setzt `needs_recovery` jetzt bei jeder Transaktion wieder,
  falls es fehlt: `CHKDSK /F` löscht es beim Nachspielen, das Laufwerk
  bleibt danach eingehängt und beschreibbar.

Geprüft in QEMU (reine Programmlogik): sauberes ext2 (1 KB) ohne und
mit `/F` – keine Fehler. Gezielt mit `debugfs -w` beschädigtes ext2
(falsche Zähler in Gruppe und Superblock, `links_count`, `i_blocks`,
Größe, doppelt belegter Block, gelöschter Name, unerreichbares
Verzeichnis, Name auf freien Inode, kaputter htree-Hash): UEXT meldet
dieselben Funde wie `e2fsck -fn`, nach `UEXT /F` ist `e2fsck -fn`
sauber und ein dritter Lauf meldet nichts. ext3 4 KB nach dem großen
Schreiblauf: ohne `/F` sauber, `/F` spielt nach, danach COPY auf das
Laufwerk und `e2fsck -fn` sauber. AUTOCHECK: ext2 mitten im Schreiben
hart beendet („not clean“), beim nächsten Start prüft AUTOCHECK, danach
`clean`, Schreiben geht.

### Nachtrag 29.12.2026 (6.9): UEXT findet und behebt mehr

Übernommen aus der 7.x, die `apps/task_uext.c` als gemeinsame Quelle für
CHKDSK und AUTOCHK benutzt (daher die Stellen mit `#ifndef FAPI32`). Neu
geprüft und mit `/F` behoben:

- Inodes: Löschzeit bei benutzten Inodes, `i_flags`, die nur ext4 kennt
  oder die nur bei Verzeichnissen gelten, falsches `i_extra_isize`, Werte in
  unbenutzten Feldern, Größen über der Grenze der Blockzeiger, Gerätedateien
  mit Inhalt;
- fehlende Blöcke in Verzeichnissen (bis zum Ende des einfach indirekten
  Bereichs, wie `e2fsck` durch einen leeren Block ersetzt; was darin stand,
  kommt nach `lost+found`, leere Dateien ausgenommen);
- die Bits hinter dem Ende der Bitmaps;
- ein kaputtes Journal: `/F` entfernt es, das Laufwerk ist danach ext2 und
  wieder beschreibbar;
- Verzeichnisse, deren erster Block leer ist (alles Null oder ein leerer
  Eintrag über den ganzen Block; so sieht ein neues Verzeichnis auf ext2
  aus, wenn der Strom ausfällt, bevor der Block geschrieben ist): `/F`
  legt „.“ und „..“ neu an, was darin stand, kommt nach `lost+found`.
  Vorher gab UEXT mit „Schwere Fehler“ auf, so auch noch in 6.8.1.

Grenze: Ist das Journal kaputt **und** zugleich als „nicht leer“ markiert,
gibt UEXT auf (ERRORLEVEL 3, „mit Linux e2fsck prüfen“), das Laufwerk bleibt
nur lesend. Ebenso ERRORLEVEL 3 bei Verzeichnissen ganz ohne ersten Block,
mit „.“, aber ohne „..“, und bei leerem Stammverzeichnis (ohne `lost+found`
kein Platz für den Rest; `e2fsck -fy` holt dort danach alles zurück).

Geprüft in QEMU (IDE) und 86Box (386DX/40 `asus386`, 4 MB, AHA-154xC) mit
22 Laufwerken an einer Platte: 17 gezielte Fälle und 5 zufällige Schäden, je
CHKDSK, `/F`, noch einmal CHKDSK, eine Datei schreiben, danach
`e2fsck -fn`; auf beiden dasselbe Ergebnis, alles sauber bis auf den Fall
unter „Grenze“. In QEMU dazu 66 weitere zufällige Schäden (63 heil oder
behoben und für `e2fsck` sauber, 3 mit ERRORLEVEL 3 aufgegeben) und
AUTOCHECK beim Start. Leere Verzeichnisse in beiden mit 16 weiteren Fällen:
12 behoben und sauber, die 4 unter „Grenze“ genannten ERRORLEVEL 3.

### Nachtrag 29.12.2026 (6.9): Schreiben in Lücken

Linux legt Dateien mit Lücken an (nie beschriebene Blöcke, gelesen als
Nullen). Schrieb `EXT.IFS` in so eine Lücke, belegte es einen neuen Block,
nullte ihn aber nicht: Neben den geschriebenen Bytes stand danach in der
Datei, was vorher an dieser Stelle der Platte lag (bis 6.8.1 so). Jetzt nullt
`do_write` einen neuen Block, der unterhalb der alten Dateigröße beginnt,
bevor die Daten hineinkommen (`zero_blk` mit `jdata`, also am Journal vorbei
wie die Daten selbst). Dateien, die AT-DOS selbst schreibt, haben keine
Lücken und waren nie betroffen. `CHKDSK` und `e2fsck` können den Schaden
nicht erkennen.

Geprüft in QEMU und 86Box (386DX/40, 4 MB, AHA-154xC): ext2 und ext3 mit
1 und 4 KB je Block auf einer Platte voller alter Reste, je Lauf 16 Dateien
mit direkten bis doppelt indirekten Lücken und 144 Schreibvorgänge mit `DD`
(1 bis 5000 Byte), Byte für Byte gegen ein Modell verglichen. Vorher alle
16 Dateien falsch, danach in vier QEMU-Läufen und einem in 86Box keine;
`e2fsck -fn` sauber.

### Nachtrag 30.12.2026 (6.9): voll, mehrere Partitionen, LABEL

- Das Modul hat zwei Plätze (`NSLOT`). Bei einer dritten Partition wird einer
  neu vergeben und die frühere später frisch eingehängt. Bei ext2 fehlt dann das
  VALID-Bit, das wir selbst gelöscht haben: `own[]` merkt sich diese Partitionen,
  sonst wären sie nur noch lesbar. ext3 spielt sein Journal nach wie bisher.
- Datenträger voll: ein neuer Inode, dessen Name nicht mehr ins Verzeichnis passt,
  wird ganz zurückgenommen (`unlink_ino`), und der Inode einer Datei geht auch
  dann auf die Platte, wenn nur noch der Block für Zeiger belegt werden konnte.
- LABEL auf ext3 schließt seine Transaktion selbst ab (`w_end`).
- `fsdata` gehört mit `IFS_F_TIME` dem Kernel (Datum/Uhrzeit), der Lese-Merker
  pausiert dann.

## Stand Stufe 3 (12.12.2026)

ext3 (Journal ohne Prüfsummen, ohne `64bit`; Journal-Superblock v1
oder v2 mit höchstens `revoke`) ist schreibbar, wenn das Journal beim
Einhängen leer ist (`s_start` = 0, sonst erst Stufe 2) und keine
Waisen (`s_last_orphan`) offen sind; ext4 und Journale mit
Prüfsummen bleiben lesend bis Stufe 4. Umsetzung (`j_mount`,
`js_put`, `j_commit` in `ifs/ext.c`) etwas einfacher als oben
geplant:

- Datenmodus `ordered`: Dateidaten gehen direkt an ihre Stelle
  (`S->jdata`), alle anderen Schreibzugriffe sammelt `wr()` sektorweise
  in einem Puffer von 64 KB per `DH_KSEG` (Tabelle + 110 Sektoren,
  beim Einhängen geholt); `rd()` liest gesammelte Sektoren von dort.
- Am Ende jedes Auftrags (`w_end`) eine Transaktion: Deskriptor (Tags
  zu 8 Byte, UUID hinter dem ersten), die betroffenen Blöcke ganz
  (aus Puffer und Platte zusammengesetzt, `ESCAPE` bei der Kennung),
  Schranke, Commit-Block, Schranke, dann an Ort und Stelle (über den
  Blockcache). Das Journal läuft dadurch vorwärts; erst beim Umlauf
  (Platz zu Ende) Schranke und Journal-Superblock mit neuem `s_start`/
  `s_sequence` – so viel Schreiben wie nötig, nicht drei Schranken
  plus Superblock je Auftrag. Weil `s_start` erst beim Umlauf
  weiterrückt, spielt ein Nachspielen nach einem Absturz alle
  Transaktionen seitdem nach. Wird ein Metadatenblock (Zeigerblock,
  EA-Block, jeder Block eines Verzeichnisses oder Verweises) frei und
  später als Dateiblock (am Journal vorbei) wieder benutzt, darf die
  alte Kopie nicht zurückgeschrieben werden: `blk_free` legt dafür
  einen Widerruf in die Transaktion (bis 128 je Transaktion, sonst
  Zwischen-Commit), `j_commit` schreibt ihn als Widerrufsblock vor dem
  Commit, der Journal-Superblock bekommt `incompat_revoke` (nur
  Journale v2). Nachgereicht 12.12.2026; geprüft: Verzeichnis mit 40
  Dateien angelegt, geleert, entfernt, danach 3 × COPY 300 KB, QEMU
  hart beendet – `logdump` zeigt den Widerrufsblock, Linux spielt nach,
  Inhalte gleich (der Fehlerfall selbst ließ sich nicht erzwingen, die
  freien Blöcke wurden dort nicht wiederverwendet).
- Läuft der Puffer mitten im Auftrag über (sehr große Kürzungen),
  committet das Modul dort zwischendurch – der Auftrag ist dann nicht
  mehr am Stück atomar, aber jeder Teil ist stimmig nachspielbar.
- `IFSM_PROBE` meldet ein nicht sauber abgemeldetes ext2 (`s_state`
  ohne `VALID_FS` oder mit `ERROR_FS`) mit Bit 0 – AUTOCHECK startet
  dann `CHKDSK /F /AUTO` (Stufe 1b).
- `IFSM_STATE` 1 setzt `needs_recovery` (+ Einhängezähler, Zeit),
  `IFSM_STATE` 0 (Herunterfahren) Schranke, `s_start` = 0, Schranke,
  `needs_recovery` aus.
- Schreibfehler (6.8, 28.12.2026): `DH_BLKSYNC` meldete früher immer
  Erfolg. Jetzt fragt `j_sync` mit BX = 2, ob seit der letzten Schranke
  etwas verloren ging. Dann gibt es keinen Commit-Block, das Laufwerk ist
  bis zum nächsten Start nur noch lesbar (wie `errors=remount-ro`), und das
  Journal bleibt gültig. In QEMU mit Fehlern auf Journal, Daten, Inodes und
  Bitmap geprüft, nach dem Neustart jedes Mal sauber.
- Gefundene Falle: Der Kernel merkt sich, welcher Sektor im DMA-Puffer
  steht (`lc_dev`/`lc_lba`), und liest ihn dann nicht neu. Füllt das
  Modul den Puffer selbst (gesammelter Sektor), stimmt das nicht mehr –
  ab dem doppelt indirekten Block einer 300-KB-Datei las das Modul den
  Zeigerblock als Daten. `DH_BLKSYNC` mit BX = 1 vergisst den Merker
  (`dma_mine()`), ohne zu schreiben.

Geprüft in QEMU (reine Programmlogik): ext3 mit 1-KB- und 4-KB-Blöcken
(32 MB, htree-Verzeichnis mit 300 Dateien), großer Lauf (MD, COPY bis
300 KB mit zweifach indirekten Blöcken, DEL, REN, MOVE eines
Verzeichnisses, RD, ATTRIB, ECHO >>, 40 neue lange Namen, DEL mit
Platzhalter): `e2fsck -fn` sauber, Inhalte gleich, Journal einmal
umgelaufen. Abbruchtest: 20 × COPY 300 KB, QEMU nach 3 s hart beendet
(B7 halb): Linux `e2fsck -fy` spielt nach und findet nichts weiter;
dasselbe Abbild in AT-DOS gestartet – „Journal nachgespielt“, gleiche
Dateiliste wie nach Linux, danach Schreiben, `e2fsck -fn` sauber.
ext2 und ext4 (lesend) unverändert. Das Modul geladen: 45.732 Byte.


Nachtrag 12.12.2026: Das Nachspielen lehnte bei 2-/4-KB-Blöcken
Journal-Einträge für Block 0 ab (dort liegt dann der Superblock, den
Stufe 3 mitjournalisiert) – ein offenes Journal auf solchen Volumes
ließ das Laufwerk verschwinden. Behoben (`j_walk`); UEXT war nicht
betroffen. Außerdem meldet `DEVLOAD /U` Laufwerke eines Moduls jetzt
sauber ab (`IFSM_STATE` 0, Journal leer). Geprüft in QEMU und 86Box
386DX/AHA-154xC (`docs/HPFS-NTFS.md` „FX 2 für Module“).
## FORMAT /FS:EXT2 und /FS:EXT3 (12.12.2026)

Wunsch des Nutzers (Frage „ist FORMAT an ext2/3 angepasst?“, danach
„ja, besser so“). `FORMAT X: /FS:EXT2|EXT3 [/Q] [/V:Name]` startet wie
bei HPFS das Hilfsprogramm, hier `UEXT.EXE X: /FORMAT [/FS:EXT3]`
(Code in `apps/uext_fmt.c`, eingebunden in `task_uext.c`, +3,6 KB).
Aufbau wie mke2fs 1.47, eigener Code:

- Blöcke 1 KB unter 512 MB, sonst 4 KB; Inodes 256 Byte
  (`i_extra_isize` 32, `s_min/want_extra_isize` 32), ein Inode je 4 KB
  (unter 3 MB je 8 KB, ab 512 MB je 16 KB); 5 % reserviert. Merkmale
  `filetype dir_index sparse_super large_file`, ext3 dazu `has_journal`.
  Kein `resize_inode`, kein `ext_attr`, keine Prüfsummen.
- Journal (ext3) als Inode 8, Größe wie `ext2fs_default_journal_size`
  (1.024 Blöcke unter 32.768, 4.096 unter 256 K ... 16.384 = 64 MB bei
  4 KB), direkt, einfach und zweifach indirekt, JBD2-Superblock v2, Rest
  genullt; Kopie der Zeiger in `s_jnl_blocks`.
- Jede Gruppe: Superblock + Deskriptoren (sparse_super: 0, 1, Potenzen
  von 3, 5, 7), Block-Bitmap, Inode-Bitmap, Inode-Tabelle (genullt).
  Belegt wird der Reihe nach, jede Bitmap ist ein belegter Anfang; die
  letzte Gruppe fällt weg, wenn sie keine 50 Datenblöcke hätte.
- Stamm und lost+found (16 KB bzw. 12 Blöcke wie mke2fs), UUID und
  Hash-Saat aus `FAPI_RANDOM`, `half_md4`, signed hash.
- Ohne /Q liest es erst jeden Sektor; eine Schadliste (Inode 1) legt
  nur Linux an (`mke2fs -c`), bei Lesefehlern bricht FORMAT ab.
- Danach Partitionstyp 83h (MBR bzw. EBR, Eintrag mit unserer UUID).
  Grenze 1.024 Gruppen = 128 GB (so weit reichen die Bitmaps von CHKDSK).
  Nicht auf Disketten; `/S` überträgt seit 17.12.2026 das System (SYS,
  Abschnitt „Start von ext2/ext3“); EXT4 verweist auf Linux.

Drumherum: FORMAT ohne /FS nimmt auf einer 83h-Partition EXT2; FDISK
bietet „4. ext2“ an (Typ 83h, leert Anfang, Superblock und 64 KB der
neuen Partition); der Kernel gibt einer **leeren** 83h-Partition einen
Buchstaben „nicht formatiert“ (`mod_rawok` in modfs.c: Sektor 0, 2 und
128 nur Nullen, sonst gehört sie btrfs/XFS & Co. und bekommt keinen).
Nach FORMAT hängt `vol_reset` jetzt auch von einem Modul auf ein anderes
um (HPFS -> ext2: `mod_refit` fragt die Module, wenn weder das alte
Modul noch FAT passt).

In QEMU geprüft (Platte mit leerer 83h, FAT16, HPFS; zweite mit FAT32
5 GB): ext2 1 KB (100 MB), ext3 4 KB (600 MB), HPFS -> ext2, ext3 1 KB
mit Oberflächenprüfung (Journal zweifach indirekt), ext2 4 KB, FAT32 ->
ext3 5 GB (40 Gruppen, Journal 64 MB), FORMAT ohne /FS auf 83h, ext2 ->
FAT. Nach jedem Lauf `e2fsck -fn` sauber, Typ 83h gesetzt; Linux hängt
die Abbilder ein (`mount -o loop`), legt 3.000 Dateien an (htree),
`e2fsck` sauber; danach liest AT-DOS sie, kopiert und löscht, CHKDSK und
`e2fsck -fn` ohne Befund; kopierte Programme mit `cmp` gleich.

## Start von ext2/ext3 (17.12.2026)

Wunsch des Nutzers („von ext2/3 kann ich auch booten?“, „ok. dann
los.“). Dabei umbenannt (Vorschlag angenommen, „linux hat ja nur noch
ext2 und ext4“): das Modul heißt jetzt **`EXT.IFS`** (`ifs/ext.c`), das
Prüfprogramm **`UEXT.EXE`** (`apps/task_uext.c`, `uext_fmt.c`,
`uext_boot.c`). Eine alte Zeile `IFS=EXT2.IFS` gilt weiter: der Kernel
liest sie als `EXT.IFS` (`cfg_ifsalias` in cfgboot.c, preload.c beim
Vorladen ebenso).

Aufbau wie beim Start von HPFS (`docs/HPFS-NTFS.md` Stufe 3), nur ist
vor dem Superblock bloß 1 KB frei:

- **Bootbereich** (Sektor 0 und 1 der Partition, `boot/extboot.asm`):
  Sektor 0 trägt einen Schein-BPB wie der HPFS-Bootblock
  (Partitionsanfang Byte 28, Seriennummer Byte 39 = UUID-Byte 104–107
  wie `EXT.IFS` sie meldet, Bezeichnung Byte 43, `"EXT2    "` Byte 54;
  ext2 liest dort nichts), verlegt sich nach 0000:B000 und lädt Sektor 1.
  Der liest den Superblock, lehnt ext4-Merkmale ab (incompat außer
  filetype/recover/flex_bg, kein Extent-Flag an der Datei) und lädt
  **Inode 5** (`EXT2_BOOT_LOADER_INO`, für Startlader reserviert; e2fsck
  prüft seine Blöcke, resize2fs verschiebt sie) nach B400h.
- **Micro-FSD in Inode 5** (höchstens 7 KB, nur direkte Blöcke): sucht
  im Stamm, in `\DOS\SYSTEM` und `\DOS`, folgt direkten, einfach und
  zweifach indirekten Blöcken, füllt Löcher mit Nullen (`mke2fs -d`
  legt Nullblöcke als Löcher an), lädt `ATDOS.SYS` nach 1000:0000 und
  bietet `mu_open`/`mu_read` bei 0000:B200 an wie `hpfsboot.asm`. Das
  Journal spielt er nicht nach (wie GRUB) – das macht `EXT.IFS` beim
  Einhängen. 286-Code (Rückport 5.x).
- **Weiche** `boot_mufs` in preload.c (vorher `boot_hpfs`): 1 HPFS,
  2 ext, 3 exFAT; `EXT.IFS` wird vor allen Treibern geladen
  (`cfg_hpfs_mod`), `find_boot_vol` findet die Partition über Startsektor
  und Seriennummer.
- **SYS** auf ein ext-Laufwerk kopiert wie gewohnt und ruft dann
  `UEXT X: /BOOT:\DOS\SYSTEM\EXTBOOT.BIN` (Quelle): Sektor 0/1 schreiben,
  Inode 5 anlegen bzw. seine direkten Blöcke weiterverwenden (Bitmap,
  Zähler in Gruppe und Superblock), BPB-Felder setzen. Vorher spielt UEXT
  ein offenes Journal nach. `EXT.IFS` muss in `\DOS\SYSTEM` des Ziels
  liegen (auf der Platte ja, Setup-Diskette 1). `FORMAT X: /FS:EXT3 /S`
  geht damit auch. `UEXT.EXE`, `EXTBOOT.BIN` und (seit 17.12.2026 abends)
  `EXT.IFS` liegen auf Diskette 1. CHKDSK (UEXT) prüft die Blöcke von Inode 5
  mit.

Geprüft in QEMU: Start von ext2 und ext3 (1-KB-Blöcke, 62 MB) und ext3
mit 4-KB-Blöcken (200 MB), Abbilder mit `mke2fs -d` + debugfs; C: =
„Partition 1, EXT“, 8-MB-Auslagerungsdatei auf ext, DIR/COPY/COMP/MEM,
`FORMAT D: /FS:EXT3 /Q /S` auf eine leere 83h-Partition, danach Start
nur von dieser Platte; FAT-Start mit `IFS=ext2.ifs` (alter Name, klein
geschrieben) hängt das ext-Laufwerk ein. Nach jedem Lauf `e2fsck -fn`
sauber. 86Box: 386DX/40 4 MB (asus386) mit der Platte am AHA-154xC
(CHS-Weg): Start von ext3, COPY/COMP/MEM/CHKDSK, Auslagerungsdatei;
P3B-F am Board-IDE mit der Partition bei Sektor 17.000.000 (hinter
Zylinder 1023, INT 13h/42h): Start und Test ebenso – danach jeweils
`e2fsck -fn` sauber. Der HPFS-Start (Gegenprobe) läuft weiter.

Testfalle: debugfs `freei` berichtigt die Zähler nicht – Testabbilder
danach mit `e2fsck -fy` glätten, sonst sieht es nach einem Fehler von
`EXT.IFS` aus. Und INT 13h/08h setzt bei SeaBIOS ES (F000h): Startcode
muss ES danach selbst wieder auf 0 stellen (bei extboot vorsorglich,
bei exfatboot war es ein echter Fehler).

## SETUP: Dateisystem wählen wie bei Windows NT (17.12.2026)

Wunsch des Nutzers („Ext kann man hinzufügen zum setup. Eher aber so
wie NT damals … nicht konvertieren, sondern die Auswahl. Das dann für
alle unterstützen Fs.“, mit Bild des Setups von NT 3.51). Nach der Wahl
des Ziellaufwerks zeigt SETUP Laufwerk, Dateisystem, Größe und freien
Platz und eine Liste (Pfeiltasten, EINGABE; ESC = anderes Laufwerk,
wenn es mehrere gibt): bestehendes Dateisystem beibehalten (fehlt bei
unformatierten), mit FAT (bis 2 GB), FAT32 (ab etwa 33 MB), HPFS, ext2
oder ext3 formatieren, FAT/FAT32 in HPFS umwandeln (das bisherige F4,
CONVERT nach dem Einrichten). Unter der Liste eine Zeile zum markierten
Eintrag. Vorgabe: beibehalten, bei leeren Partitionen nach dem Typ aus
FDISK (07h HPFS, 83h ext2, 0Bh/0Ch FAT32). Formatiert wird mit `FORMAT
X: /Q /V:AT-DOS /FS:…`, das wie bisher mit J bestätigt wird. exFAT ist
kein Ziel (Patente, Entscheidung des Nutzers, 17.12.2026).

`EXT.IFS` liegt seit 17.12.2026 abends auf Diskette 1 (Entscheidung des
Nutzers; dafür ging `FC.EXE` auf Diskette 5, Diskette 1 hat danach
9 KB frei). Gibt es auf einer Platte eine Partition 83h, lädt SETUP das
Modul vor der Wahl des Ziels, damit ein vorhandenes ext-Laufwerk als
Ziel erscheint – ohne Diskettenwechsel. Formatieren mit ext geht mit
`UEXT.EXE`; danach lädt SETUP `EXT.IFS`, liest das Laufwerk neu ein
(Sperren und Freigeben) und legt das Modul gleich nach `\DOS\SYSTEM`
des Ziels, weil SYS es dort verlangt. (Erster Stand am selben Tag:
Modul auf Diskette 5, SETUP fragte danach.) In der CONFIG.SYS steht
`IFS=EXT.IFS` danach aktiv (geladen = aktiv).

Fund dabei: Nach `SYS` (UEXT /BOOT sperrt das Laufwerk) hängte
`EXT.IFS` ein ext2 nur noch lesend ein – das VALID-Bit in `s_state`
war gelöscht, weil das Laufwerk beim Sperren als „in Benutzung“
stehen blieb (ext3 merkt es über das Journal und war nicht betroffen).
Jetzt meldet der Kernel ein beschriebenes Modul-Laufwerk vor dem
Sperren (`DosOpenDrive`/`DosOpenDisk` mit `DRV_OPEN_LOCK`) sauber ab
(`mod_unbusy` in modfs.c, `IFSM_STATE` 0); das Werkzeug sieht ein
sauberes Dateisystem, beim nächsten Schreiben wird es wieder „in
Benutzung“ gesetzt.

Geprüft in QEMU (200-MB-Platte, alle fünf Disketten): neu auf FAT,
FAT32, HPFS, ext2, ext3; vorhandene Linux-Partition (mke2fs, mit einer
Datei) beibehalten; FAT-Installation aktualisieren und in HPFS
umwandeln. Jede Platte startet danach, DIR/CHKDSK/MEM; `e2fsck -fn`
bzw. `hpfsck.py` sauber, die Linux-Datei ist noch da. 86Box nicht
nötig (reine Programmlogik, die Diskettenwechsel laufen über den
bekannten Weg).

## CONVERT FAT ↔ ext2/ext3 (17.12.2026)

Wunsch des Nutzers („Ja“ zu CONVERT zwischen FAT und ext2/ext3, wie
bei HPFS hin und zurück). `CONVERT X: /FS:EXT2|EXT3` prüft wie bisher
erst mit CHKDSK, schaltet `IFS=EXT.IFS` in der CONFIG.SYS ein (vorher,
weil ein Startlaufwerk danach bis zum Neustart nicht lesbar ist) und
ruft `UEXTCV X: /CONVERT /FS:…`. `UEXTCV.EXE` ist `UEXT.EXE` mit
`apps/uext_conv.c` (`task_uextcv.c` bindet `task_uext.c` mit
`UEXT_CV` ein) – ein eigenes Programm, weil `UEXT.EXE` auf Diskette 1
liegt und dort kein Platz ist; es liegt auf Diskette 5. Ohne `util.o`
(DGROUP 65.362 Byte), Zeitzone über `tz.o`.

Ablauf (an Ort und Stelle, die FAT bleibt bis kurz vor Schluss heil):

- Blockgröße = Clustergröße, höchstens 4 KB (Cluster zu 512 Byte
  lehnt es ab). Damit die Cluster auf Blockgrenzen liegen, wandert der
  Partitionsanfang um `Datenbeginn mod Sektoren je Block` (0–7
  Sektoren) nach hinten, die Länge schrumpft entsprechend; danach ist
  ein Neustart nötig (Meldung). Partitionstyp 83h, CHS neu aus der
  Geometrie der Tabelle.
- Je Gruppe ein Fenster aus Block-Bitmap, Inode-Bitmap und
  Inode-Tabelle an der freiesten Stelle außerhalb des FAT-Bereichs;
  Cluster auf festen Plätzen (Superblock-/GDT-Kopien) und in den
  Fenstern ziehen in freie Cluster um (Tabelle bis 8.192 Einträge, fern,
  sortiert). Ein Zähldurchgang bestimmt die Inode-Zahl.
- Dateien behalten ihre Cluster (direkte bis dreifach indirekte
  Blöcke), Verzeichnisse und `lost+found` werden neu geschrieben. Namen
  aus VFAT oder `EA DATA. SF` (die Datei selbst fällt weg) als UTF-8,
  sonst der 8.3-Name über CP437; Zeiten von Ortszeit nach UTC;
  Bezeichnung -> `s_volume_name`. ext3 bekommt das Journal wie bei
  FORMAT (`f_hook` in `uext_fmt.c`).
- Erst zum Schluss: Bitmaps, Zähler, Superblock-/GDT-Kopien, dann
  Sektoren 0.. des alten Bootbereichs, Superblock und GDT von Gruppe 0,
  ggf. Startcode (`bt_inst` aus `uext_boot.c`, wenn `ATDOS.SYS` darauf
  liegt) und zuletzt die Partitionstabelle. Reicht der Platz nicht,
  bricht es vorher ab: „Das Laufwerk ist unverändert FAT.“
- Startlaufwerk: lässt es sich nicht sperren, merkt CONVERT es wie bei
  HPFS in `AUTOCHK.LST` vor; CMD.EXE /P wandelt beim nächsten Start um
  und startet neu, danach startet AT-DOS von ext.

Geprüft in QEMU (reine Programmlogik, der Startcode ist derselbe wie
bei `SYS`): FAT16 mit 2-KB-Clustern -> ext3 (305 Dateien, 482 Cluster
umgezogen), FAT16 mit 4-KB-Clustern und verschobenem Anfang -> ext2
(Neustart, DIR/CHKDSK/TYPE), FAT32 mit 1-KB-Clustern -> ext3 (1.048
Cluster umgezogen, ohne Neustart gleich als ext da), lange Namen aus
`EA DATA. SF` -> ext3 (Bezeichnung bleibt), Startlaufwerk C: (FAT16,
1-KB-Blöcke) beim Start -> ext3 und davon gestartet, fast volle
33-MB-Platte -> Abbruch, FAT-Bereich und Dateien unverändert. Jeweils
`e2fsck -fn` sauber und Inhalte mit `debugfs rdump` gleich.

### HPFS ↔ ext2/ext3 über FAT (6.9, 29.12.2026)

Einen direkten Weg gibt es nicht. CONVERT nennt statt der früheren
Meldung „Nur FAT- und FAT32-Laufwerke …“ die beiden Befehle: über FAT32,
bis 532.480 Sektoren (260 MB) über FAT16, denn dort nimmt FAT32 Cluster
zu 512 Byte, und die lehnt UEXTCV ab. Als Startlaufwerk in QEMU geprüft:
1 GB HPFS -> FAT32 -> ext3 -> FAT32 -> HPFS und 63 MB HPFS -> FAT16 ->
ext3 -> FAT16 -> HPFS, jeweils danach davon gestartet, Inhalte nach ext3 gleich,
`e2fsck -fn` bzw. `hpfsck.py` sauber.

### Rückweg ext2/ext3 → FAT (17.12.2026)

`CONVERT X: /FS:FAT16` bzw. `/FS:FAT32 [/NOEA]` auf einem ext-Laufwerk
prüft mit CHKDSK und ruft `UEXTCV X: /TO16|/TO32` (`apps/uext_tofat.c`,
nach dem Muster von `uhpfs_tofat.c`). `UEXTCV.EXE` enthält dafür die
Prüfung von `UEXT.EXE` nicht mehr (`#ifndef UEXT_CV`, die macht CHKDSK
vorher), sonst passte die FAT-Seite nicht in 64 KB.

- Belegt ist, was die Block-Bitmaps sagen. Cluster höchstens so groß
  wie ein Block (FAT16: so klein wie möglich; FAT32: gleich groß, nur
  bei zu wenigen Clustern kleiner, bei FAT über 4 MB größer), der
  Datenbereich beginnt auf Block- und Clustergrenze (reservierte
  Sektoren werden aufgefüllt) – dann bleiben die Blöcke einer Datei
  liegen. Kopiert wird, was im künftigen FAT-Bereich liegt, nicht am
  Stück oder nicht auf Clustergrenze ist, Löcher (als Nullen) und
  weitere harte Links; Ziel sind nur Cluster, die ext2 nicht belegt.
  Reicht der Platz nicht, bleibt das Laufwerk unverändert ext.
- Namen UTF-8 -> VFAT (UCS-2) und 8.3 (CP437, Kleinschreibung als
  NT-Kennung), auf FAT verbotene Zeichen werden `_`; Namen, die sich
  nur in Groß-/Kleinschreibung unterscheiden, brechen ab. Zeiten UTC ->
  Ortszeit, ohne Schreibrecht -> schreibgeschützt, Bezeichnung und
  Seriennummer aus dem Superblock, ein leeres `lost+found` entfällt.
  Verweise, Gerätedateien, FIFOs und Sockets brechen ab, mit `/NOEA`
  entfallen sie. Dateien über 4 GB brechen ab, ext4 ebenso, ein offenes
  Journal auch (vorher sperrt UEXTCV das Laufwerk, dabei meldet das
  Modul es sauber ab).
- Zum Schluss FAT, Stamm, FSInfo, AT-DOS-Bootsektor (startfähig wie
  nach SYS) und Partitionstyp 06h/04h/0Eh bzw. 0Bh/0Ch; der Eintrag
  wurde vorher über die UUID des Superblocks gefunden. Ein Datenlaufwerk
  ist danach gleich FAT, das Startlaufwerk wird über `AUTOCHK.LST` beim
  Neustart umgewandelt.

Geprüft in QEMU: ext3 mit 4-KB-Blöcken (mke2fs, harter Link, Loch,
Verweis, Umlaute) -> FAT16 (ohne `/NOEA` Abbruch wegen des Verweises,
mit: 149 Cluster kopiert), ext2 mit 1-KB-Blöcken -> FAT32 (480
kopiert), fast volle Platte, zu volle Platte (Abbruch, Abbild
bitgleich), Startlaufwerk FAT16 -> ext3 -> FAT16 und davon gestartet;
jeweils `fsck.fat -n` sauber und Inhalte mit mtools gleich.

## Links (6.8, 27.12.2026)

Entscheidung des Nutzers: harte und symbolische Links anlegen, und das
Modul folgt Links auf Dateien und Verzeichnisse. FAPI `FAPI_LINK` 76h
(`DosHardLink`, `DosSymLink`, `DosReadLink`, `DosLinkCaps`,
`docs/FAPI-REFERENZ.md`), Kernelseite `lnk_fapi` in `kernel/modfs.c`,
Auftrag `IFSM_LINK` ans Modul. Bedient wird es aus dem Dateimanager FM.

- **Folgen** (`walk_at`): in der Mitte eines Pfads immer, am Ende bei
  Öffnen, Anlegen über einen vorhandenen Link, Verzeichnis lesen und
  wechseln. Löschen, RD, Umbenennen und Lesen des Links meinen ihn selbst.
  Relative Ziele gelten ab dem Verzeichnis des Links, `/` ist die Wurzel
  des Datenträgers, höchstens 16 Links hintereinander (Schleifen enden
  mit Fehler). Auch ext4 folgt, legt aber keine an.
- **Aufzählen**: `DosFindEntry` meldet Attribut 40h, Größe und Zeit vom
  Ziel. Ein Link auf ein Verzeichnis hat absichtlich **kein** 10h und
  Größe 0: alle Programme, die Bäume ablaufen (DELTREE, XCOPY, DU,
  WINFILE …), bleiben draußen und löschen nur den Link. DOS-Box und
  Win16-Programme sehen das Bit 40h nicht, dort steht ein solcher Link als
  leere Datei; `CD` hinein geht trotzdem.
- **Anlegen**: Text als UTF-8 mit `/`, unter 60 Byte im Inode, sonst in
  einem Block. Absolute Ziele speichert der Kernel ab der Wurzel in der
  Schreibung des Datenträgers (Linux trennt groß und klein). Harte Links nur
  auf Dateien desselben Laufwerks.
- **Offene Dateien**: Der Kernel vergleicht sonst nur Pfade. `mod_same`
  fragt das Modul nach dem Inode, damit niemand eine offene Datei über
  einen anderen Namen kürzt, beschreibt oder löscht (COPY einer Datei auf
  ihren eigenen Link leerte sie sonst).
- **Attribute** an einem Link übergeht das Modul, damit Löschprogramme,
  die Schreibschutz abnehmen, nicht das Ziel ändern.

Geprüft in QEMU mit `tests/sdk/linktest.c` (41 Prüfungen: kurz, lang,
absolut, über die Wurzel hinaus, hängend, Schleife, Umlaut, offen) auf ext2
mit 1-KB- und ext3 mit 4-KB-Blöcken, danach `e2fsck -fn` und CHKDSK ohne
Befund; Links von `debugfs` gelesen und umgekehrt. Reine Dateisystemlogik,
kein 86Box.

## Was der Kernel dazu braucht (Stufe 0)

- **Zeitzone `DH_UTCOFS`** (Stufe 1, siehe dort; umgesetzt als `DH_TZ`).
- **Schranke `DH_BLKSYNC`** (neue DevHlp, BX = Gerät): alles verzögert
  Geschriebene dieses Geräts aus dem Blockcache auf die Platte bringen
  (`bc_sync`), danach FLUSH CACHE wie `blk_flush`. Grund: der Cache
  (`docs/DATEISYSTEME.md` „Verzögertes Schreiben“) schreibt in beliebiger
  Reihenfolge zurück; ein Journal verlangt „erst Journal, dann Commit,
  dann an Ort und Stelle“. Für ext2 ohne Journal nicht nötig.
- **Puffer außerhalb des Moduls**: Lesen + Schreiben + Journal passen
  nicht mehr in ein 64-KB-Modul mit zwei Plätzen zu je 10 KB (Schätzung
  unten). Vorschlag: große Puffer (Bitmap 4 KB, Journal-Deskriptor 4 KB,
  Revoke-Tabelle beim Nachspielen) in **ein Segment per `DH_KSEG`**
  (gibt es schon, `__far`-Zugriff). FX 2 für Module (Code und Daten
  getrennt, vom Nutzer am 09.12.2026 schon bejaht) erst, wenn das nicht
  reicht. Nachtrag 12.12.2026: alle IFS-Module sind jetzt FX 2
  (`docs/HPFS-NTFS.md` „FX 2 für Module“) – `EXT.IFS` hat Code 34.192
  und Daten + BSS 12.126 Byte in getrennten 64-KB-Segmenten.
- Schreiben ist an wie bei FAT und HPFS (Entscheidung des Nutzers,
  11.12.2026); Schalter in CONFIG.SYS: `IFS=EXT.IFS /RO` hängt alle
  ext-Laufwerke nur lesend ein, `/UID:n /GID:n` für neue Dateien (Vorgabe 0), REM-Beispiele in der
  mitgelieferten CONFIG.SYS.

## Stufe 1 – ext2 schreibend

Gilt für Dateisysteme ohne `has_journal` und ohne die ext4-Merkmale (die
kommen in Stufe 4). Alle Befehle wie bei HPFS:

- **Belegung**: Block- und Inode-Bitmap je Gruppe; Zähler im
  Gruppendeskriptor (freie Blöcke/Inodes, Verzeichnisse) und im
  Superblock. Bitmap-Block im Puffer, geschrieben am Ende jedes Auftrags
  – nach jedem Auftrag ist das Dateisystem stimmig (wie FAT/HPFS).
  Suche: Blöcke hinter dem letzten Block der Datei, sonst in der Gruppe
  des Inodes, dann folgende Gruppen. Inodes: Dateien in der Gruppe des
  Verzeichnisses, neue Verzeichnisse in eine Gruppe mit überdurch-
  schnittlich vielen freien Inodes und Blöcken (vereinfachtes Orlov wie
  Linux). Reservierte Blöcke (`s_r_blocks_count`, meist 5 %) bleiben
  frei – AT-DOS schreibt nicht als root.
- **Dateien**: 12 direkte, einfach/zweifach/dreifach indirekte Blöcke;
  indirekte Blöcke werden beim Wachsen angelegt, Löcher bleiben Löcher
  (Schreiben hinter das Ende füllt nicht mit Nullblöcken).
  `i_blocks` in 512-Byte-Einheiten, `i_size_high` ab 2 GB
  (`large_file`), FAPI-Grenze 4 GB.
- **Inodes**: neue Dateien Modus 0644, Verzeichnisse 0755, UID/GID aus
  den Schaltern, `i_generation` fortlaufend; ATTRIB +R nimmt die
  Schreibbits weg (0444), −R gibt dem Besitzer das Schreibbit zurück,
  sonstige Rechte bleiben. „Versteckt“ heißt weiter: Name mit `.` vorn
  (SETINFO kann es nicht setzen, wird still übergangen). Zeiten: mtime
  und ctime beim Schreiben, atime nie (wie `noatime`). Löschen setzt
  `i_dtime` und `i_links_count` 0, harte Verweise (`links_count` > 1)
  verlieren nur den Namen. Symbolische Verweise legt AT-DOS seit 6.8 an
  (unten „Links“).
- **Verzeichnisse**: Einfügen in den ersten Block mit Platz (Einträge auf
  4 Byte gerundet, `rec_len` des Vorgängers kürzen), sonst neuer Block
  hinten. Löschen hängt den Eintrag an den Vorgänger an (am Blockanfang:
  Inode 0). `file_type` im Eintrag (Merkmal `filetype`). Neue
  Verzeichnisse sind linear (ein Block mit `.` und `..`), Linux
  wandelt sie selbst in htree, wenn sie wachsen.
- **htree** (`dir_index`, bei mkfs.ext2 Vorgabe): ein Verzeichnis mit
  `EXT2_INDEX_FL` muss beim Einfügen den Index pflegen – sonst findet
  Linux die neue Datei nicht. Dazu die Hashes `half_md4` (Vorgabe),
  `tea` und `legacy`, je mit und ohne Vorzeichen (`s_flags`), Saat aus
  `s_hash_seed`. Einfügen: Blatt über den Index suchen; ist es voll,
  Einträge nach Hash sortieren, obere Hälfte in einen neuen Block,
  Indexeintrag dazu; ist der Index der Wurzel voll, eine Ebene tiefer
  (0 -> 1). Noch tiefer (Ebene 2, `large_dir` 3) meldet „voll“.
  Löschen ändert nur das Blatt (wie Linux, kein Zusammenlegen).
  Rückfall, falls das zu groß wird: `INDEX_FL` löschen und die
  Indexblöcke zu leeren Einträgen machen – Linux kommt damit zurecht,
  `e2fsck -fD` baut den Index neu.
- **Umbenennen/Verschieben**: neuer Eintrag zuerst, dann alter weg; bei
  Verzeichnissen `..` umsetzen und `links_count` beider Eltern.
  Groß/Klein: kanonische Pfade sind groß, der Originalname kommt wie bei
  HPFS in `de.name` und wird in UTF-8 gewandelt (`DH_CPTAB`). Gibt es
  einen Namen, der sich nur in der Schreibung unterscheidet, trifft
  AT-DOS ihn (DOS-Regel) – das steht in der Doku.
- **Zustand**: `IFSM_STATE` 1 nimmt `EXT2_VALID_FS` aus `s_state`,
  erhöht `s_mnt_count`, setzt `s_mtime/s_wtime`; 0 (SHUTDOWN) setzt
  `VALID_FS` wieder. Ein nicht sauber abgemeldetes ext2 (`s_state` ohne
  VALID oder mit ERROR) meldet `IFSM_PROBE` mit Bit 0 – dann prüft
  AUTOCHECK es beim Start wie ein FAT- oder HPFS-Laufwerk mit Dirty-Bit
  (`UEXT.EXE /F`, Stufe 1b; Entscheidung des Nutzers, 11.12.2026). Bis
  dahin hängt das Modul es nur lesend ein. ext3/ext4 mit Journal brauchen
  das nach einem Absturz nicht: dort genügt das Nachspielen (Stufe 2),
  wie unter Linux; nur `ERROR_FS` oder ein Fehler beim Nachspielen
  führt auch dort zur Prüfung.
- **Zeiten mit Zeitzone** (Entscheidung des Nutzers, 11.12.2026): ext
  speichert UTC, AT-DOS Ortszeit. Nach 2038 schreibt das Modul die
  Epoche-Bits in `i_*time_extra` (nur Inodes ab 256 Byte; bei 128 Byte
  bleibt es wie Linux bei 19.01.2038), gelesen werden sie seit
  12.12.2026. Das Modul rechnet beim Lesen und
  Schreiben über eine neue DevHlp `DH_UTCOFS` (BX = 0: UTC -> Ortszeit,
  1: Ortszeit -> UTC, CX/DX = Sekunden seit 1970). Der Kernel nimmt die
  Regeln aus `TZ` der Systemumgebung nach POSIX, wie `apps/tz.c` (SNTP,
  NET TIME), ohne `TZ` Mitteleuropa. Die Umrechnung gilt dann auch für
  das Lesen, das heute ohne Zeitzone rechnet; exFAT (eigener Versatz je
  Zeitstempel) und HPFS (Ortszeit wie OS/2) bleiben, wie sie sind.
- **BMAP** für Loop-Dateien und Auslagerung auf ext.

## Stufe 1b – `UEXT.EXE`: CHKDSK (Wunsch des Nutzers, 11.12.2026)

`CHKDSK X: [/F] [/V]` startet `\DOS\SYSTEM\UEXT.EXE` (Name aus dem
Modul wie `UHPFS`), ebenso AUTOCHECK beim Start. FAPI-Programm über
DosOpenDrive mit Sperre wie `UHPFS.EXE`, ERRORLEVEL 0/1/3. Prüfung in
den Durchgängen, die auch e2fsck kennt (eigener Code, nur das Verhalten
nachgelesen):

1. Superblock und Gruppendeskriptoren (Lage, Zähler, Flags), danach jeder
   benutzte Inode: Modus, Größe gegen Blöcke, Blockliste (indirekt oder
   Extent-Baum, Grenzen, doppelt belegte Blöcke), `i_blocks`.
2. Verzeichnisse: `rec_len`/`name_len`, `.` und `..`, Inodes der
   Einträge gültig und benutzt, `file_type` passend; htree nur auf
   Stimmigkeit (Hashes sortiert), bei Fehler `INDEX_FL` löschen.
3. Erreichbarkeit vom Stamm aus; Verwaistes nach `lost+found`.
4. Verweiszähler (`links_count`) gegen die gezählten Namen.
5. Block- und Inode-Bitmaps und alle Zähler gegen das tatsächlich
   Benutzte (1 Bit je Block in 64-KB-Segmenten wie UHPFS: 512 K Blöcke
   je Segment, 2 GB bei 4 KB je Segment), Orphan-Liste abarbeiten.

`/F` behebt Zähler, Bitmaps, `links_count`, Größen, kaputte Einträge
(gelöscht), Verwaistes (nach `lost+found`), doppelt belegte Blöcke
(Kopie wie e2fsck) und setzt danach `VALID_FS` und `s_lastcheck`. Mit
Journal spielt es vorher nach (gleicher Code wie Stufe 2, als C-Datei
geteilt). Ab Stufe 4 prüft es auch die Prüfsummen und ext4-Felder;
vorher meldet es ext4-Volumes als „nur prüfbar mit Linux e2fsck“.
Abgleich: dieselben kaputten Abbilder (mit `debugfs -w` gezielt
beschädigt) durch `e2fsck -fn` und `UEXT`, nach `UEXT /F` muss
`e2fsck -fn` sauber sein. Größe geschätzt 12–15 KB Code.

## Stufe 2 – Journal nachspielen (ext3 und ext4)

Steht `needs_recovery` (`INCOMPAT_RECOVER`) im Superblock, spielt das
Modul beim Einhängen das Journal nach (Inode 8, `s_journal_inum`; ein
externes Journal `journal_dev` bleibt lesend). Ablauf nach der JBD2-
Beschreibung (Linux `Documentation/filesystems/ext4/journal.rst`):

1. **Durchsuchen** ab `s_start` mit `s_sequence`: Deskriptorblöcke
   (Typ 1), Commit (2), Revoke (5); Ende beim ersten Block mit falscher
   Kennung (`C03B3998h`) oder Folgenummer. Eine Transaktion ohne Commit
   zählt nicht. Prüfsummen (`csum_v2/v3`) werden geprüft, wenn das
   Merkmal gesetzt ist – Fehler beendet das Nachspielen dort.
2. **Revoke sammeln**: Block + Folgenummer in eine Tabelle im
   `DH_KSEG`-Segment (8 Byte je Eintrag, 4.000 Einträge in 32 KB).
3. **Nachspielen**: jeden Block aus dem Journal an seine Stelle
   schreiben, außer er ist für diese oder eine spätere Transaktion
   widerrufen; `ESCAPE` setzt die Kennung im ersten Wort zurück. Tags 8,
   12 oder 16 Byte (`64bit`, `csum_v3`), UUID hinter dem ersten Tag ohne
   `SAME_UUID`.
4. Schranke, dann Journal-Superblock `s_start` = 0 und `s_sequence` neu,
   `needs_recovery` aus dem Superblock.

Kopiert wird blockweise über einen 4-KB-Puffer und den DMA-Puffer.
`fast_commit`-Blöcke (Journal-Merkmal) kann das Modul nicht nachspielen:
dann nur lesend mit Hinweis im Startprotokoll („mit Linux e2fsck
prüfen“). Auch mit `/RO` wird nachgespielt – sonst sieht man
veraltete Daten; das ist dann der einzige Schreibzugriff.

## Stufe 3 – ext3 schreibend mit Journal

Datenmodus `ordered` (Vorgabe von Linux): Dateidaten direkt an ihre
Stelle, nur Metadaten durchs Journal. Vereinfachung gegenüber Linux:
**eine Transaktion je FAPI-Auftrag, sofort zurückgeschrieben**, danach
ist das Journal leer. Dadurch braucht das Modul kein Revoke beim
Schreiben (nichts Altes liegt mehr im Journal) und keinen Speicher für
offene Transaktionen.

- Jeder geänderte Metadatenblock (Bitmap, Gruppendeskriptor, Inode-
  Tabellenblock, Verzeichnis-, indirekter Block, Superblock) geht beim
  ersten Ändern **nicht an seine Stelle**, sondern in den nächsten
  freien Journalblock; die Zuordnung (Heimatblock -> Journalblock) steht
  im Deskriptor (4 KB im KSEG). Wird derselbe Block im Auftrag noch
  einmal geändert, überschreibt das Modul seine Journalkopie; Lesen
  sieht erst in der Zuordnung nach. Der Deskriptor-Platz wird vorne
  freigehalten und am Ende geschrieben.
- Ende des Auftrags: **Schranke** (Dateidaten + Journalblöcke sind
  draußen), Commit-Block (Folgenummer, ggf. Prüfsumme), **Schranke**,
  dann jeden Block vom Journal an seine Stelle kopieren, **Schranke**,
  Journal-Superblock `s_start` = 0. Fällt der Strom vor dem Commit, gilt
  der alte Stand; danach spielt Linux oder Stufe 2 nach – beides
  wiederholbar.
- Ist ein Auftrag größer als der freie Journalplatz (Kürzen einer großen
  Datei mit indirekten Blöcken über viele Gruppen), wird er in mehrere
  Transaktionen geteilt; der Inode steht solange in der Orphan-Liste
  (`s_last_orphan`), damit ein Absturz dazwischen aufgeräumt wird.
- `needs_recovery` wird beim ersten Schreiben gesetzt und mit
  `IFSM_STATE` 0 gelöscht, wie Linux es beim Einhängen/Aushängen tut.
- Tempo: drei Schranken je Auftrag statt verzögertem Schreiben. Später
  möglich (eigene Stufe 3b, nur gemessen): mehrere Aufträge zu einer
  Transaktion bündeln, bis `bc_due` fällig ist.

## Stufe 4 – ext4 schreibend (verstandene Merkmale)

**In der 7.x erledigt (29.12.2026)**, samt CHKDSK, FORMAT und Start: `docs/KERNEL7-START.md` „ext4
schreiben“. In der 6.x bleibt ext4 nur lesend; `apps/task_uext.c`, `uext_fmt.c`, `uext_boot.c` und
`boot/extboot.asm` sind gemeinsame Quellen, ext4 steckt dort unter `#ifdef FAPI32`. Die Tabelle ist das
Konzept für die 6.x.

| Merkmal | Was das Modul tun muss |
|---|---|
| `extents` | Anhängen verlängert den letzten Extent, sonst neuer Extent im Inode (4 Plätze), dann Tiefe 0 -> 1 (Blatt mit 340 Extents bei 4 KB). Volle Blätter teilen, solange der Index im Inode Platz hat (4 × 340); tiefere Bäume lesen, kürzen und löschen, Anhängen dort „voll“. Neue Dateien bekommen Extents. |
| `64bit` | Gruppendeskriptoren 64 Byte (obere Hälften der Zähler pflegen); Volumes über 2^32 Blöcke bleiben unbekannt wie heute. |
| `flex_bg` | Bitmaps und Inode-Tabellen liegen woanders – nur die Zeiger aus dem Deskriptor nehmen. |
| `uninit_bg` / `gdt_csum` | Flags `BLOCK_UNINIT`/`INODE_UNINIT` beim ersten Belegen in einer Gruppe auflösen (Bitmap anlegen), `bg_itable_unused` pflegen, CRC16 je Deskriptor. |
| `metadata_csum` (+ `csum_seed`) | CRC32C (Castagnoli) über Superblock, Deskriptoren (untere 16 Bit), Bitmaps, Inodes, Extent-Blöcke, Verzeichnisblätter (12-Byte-Ende), htree-Knoten, EA-Blöcke; Journal `csum_v3`. Saat aus UUID bzw. `s_checksum_seed`. Tabelle 1 KB (oder 64 Byte, halbbyteweise), auf dem 386SX/20 grob 3 ms je 4-KB-Block. |
| `extra_isize` | neue Inodes mit `s_want_extra_isize`, Zeiten mit Nanosekunden 0, `i_crtime` beim Anlegen. |
| `huge_file` | Dateien mit `HUGE_FILE_FL` (`i_blocks` in Blöcken) nur lesen; sonst 48-Bit-`i_blocks` pflegen. |
| `dir_nlink` | ab 65.000 Unterverzeichnissen `links_count` = 1 lassen. |
| `ext_attr` | EAs nie anlegen; beim Löschen den EA-Block freigeben (Referenzzähler im Block, Prüfsumme). |
| `sparse_super`, `sparse_super2`, `resize_inode`, `orphan_file`, `stable_inodes` | nichts anfassen (Reserve-GDT, Inode 7 und die Orphan-Datei bleiben unberührt). |

**Nur lesend** bleiben Dateisysteme mit: `inline_data`, `casefold`,
`encrypt`, `ea_inode`, `mmp`, `bigalloc`, `quota`, `project`, `verity`
(einzelne Dateien), `orphan_present` (erst Linux aufräumen lassen),
`journal_dev`, Journal mit `fast_commit` – und jedes Merkmal, das das
Modul nicht kennt. Regel wie Linux: unbekanntes `RO_COMPAT` = nur
lesend, unbekanntes `INCOMPAT` = gar nicht (heute schon so). Die
Standard-ext4 von mkfs.ext4 1.47 (`has_journal ext_attr resize_inode
dir_index filetype extent 64bit flex_bg sparse_super large_file
huge_file dir_nlink extra_isize metadata_csum`, im Container geprüft)
ist damit schreibbar.

## Speicher und Größe (Schätzung, nicht gemessen)

| | heute | nach Stufe 4 |
|---|---|---|
| Code | ~7 KB | 30–36 KB (Stufe 1 +11, 2 +3, 3 +5, 4 +6, CRC32C) |
| UEXT.EXE | – | 12–15 KB Code, Bitmaps in eigenen Segmenten (nur während CHKDSK) |
| Daten im Modul | ~20 KB (2 Plätze) | ~22 KB |
| KSEG | – | 16–32 KB (Bitmap, Deskriptor, Kopierpuffer; Revoke-Tabelle nur beim Nachspielen) |

Zusammen um 70–90 KB, nur wenn `IFS=EXT.IFS` geladen ist – auf 2 MB
vertretbar wie ein Netzkartentreiber, auf 4 MB unkritisch. Wird das
Modul enger als ~56 KB, kommt FX 2 für Module (Stufe 0) – erledigt
12.12.2026, Code und Daten haben je ein eigenes 64-KB-Segment.

## Prüfung

Reine Programmlogik über `DH_BLKREAD/WRITE` – QEMU genügt nach den
Prüfstufen; die neue Schranke `DH_BLKSYNC` benutzt den vorhandenen Weg
von `blk_flush` (in 86Box schon geprüft). Abbilder legt e2fsprogs 1.47
an (`mkfs.ext2/3/4`, Inhalt über `debugfs -w`), danach:

- nach **jedem** Schreibtest `e2fsck -fn` (Partition mit `dd skip=`
  herauslösen) und Inhalte unter Linux per MD5 vergleichen (Test-VM wie
  bei HPFS, `mount -o ro`), Linux-Kernel muss das Volume ohne Warnung
  einhängen;
- htree: Verzeichnis mit 3.000 Einträgen unter Linux anlegen, in AT-DOS
  1.000 dazu und 500 löschen, `e2fsck -fn` (prüft den Index) und
  `ls` unter Linux;
- **Nachspielen**: Journal mit `debugfs -w` (`jo`, `jw`, `jc`, auch
  `jo -c` für Prüfsummen) füllen – das lässt `needs_recovery` stehen,
  ohne Linux-Absturz. Eine Kopie spielt `e2fsck -fy` nach, die andere
  `EXT.IFS`; die Abbilder müssen bis auf Zeiten im Superblock gleich
  sein (`cmp`). Dazu Revoke-Fälle und eine Transaktion ohne Commit;
- **eigenes Journal**: `debugfs logdump` zeigt die Transaktionen; QEMU
  mitten im XCOPY hart beenden (Monitor `quit`), danach Linux bzw. das
  Modul nachspielen lassen, `e2fsck -fn` sauber;
- Rauchtest auf dem 386SX mit 2 MB (Modul laden, COPY, DIR).

## Lizenzen

Eigener Code nach den offenen Beschreibungen (`Documentation/
filesystems/ext4/` im Linux-Kernel, die JBD2-Beschreibung dort, ext2-
Beschreibung von Poirier). Linux `fs/ext2`, `fs/ext4`, `fs/jbd2` sind
GPL-2.0-only: nur lesen, wie bei HPFS. e2fsprogs: `lib/ext2fs` (darin
`dirhash.c`, `crc32c.c`) steht unter der LGPL 2 und wäre mit GPL-2.0-
or-later verträglich – übernehmen nur mit Herkunftsvermerk und erst
nach Rückfrage; `e2fsck` (GPL-2.0) nur lesen. MD4 (für `half_md4`) nach
RFC 1320, TEA ist gemeinfrei. Keine Patente bekannt (anders als exFAT).

## Stufen (Vorschlag)

| Stufe | Inhalt | Prüfung |
|---|---|---|
| 0 | `DH_BLKSYNC`, `DH_UTCOFS` (umgesetzt als `DH_TZ`), KSEG-Puffer, Schalter `/RO /UID /GID` – erledigt bis auf KSEG (12.12.2026) | FAT/HPFS-Regression, QEMU |
| 1 | ext2 schreibend inkl. htree, BMAP, Zustand, Zeitzone – erledigt (12.12.2026, htree ohne Teilen) | e2fsck, Linux-VM |
| 1b | `UEXT.EXE` (CHKDSK, /F, AUTOCHECK) – erledigt (12.12.2026) | beschädigte Abbilder gegen e2fsck |
| 2 | Journal nachspielen (ext3/ext4) – erledigt (12.12.2026) | Vergleich mit `e2fsck -fy` |
| 3 | ext3 schreibend mit eigenen Transaktionen – erledigt (12.12.2026) | logdump, Abbruchtests |
| 4 | ext4-Merkmale aus der Tabelle, CRC32C | e2fsck, Linux-VM |
| – | FORMAT /FS:EXT2 und /FS:EXT3 – erledigt (12.12.2026) | e2fsck, Linux-Mount |
| später | Bündeln von Transaktionen, Rückport 5.x | – |

**Dateien vergrößern** (31.12.2026, 6.9): Jeder Auftrag an das Modul endet
mit einer Transaktion samt Schranken. `ifs_setsize` (`kernel/fat.c`) füllte
eine wachsende Datei in 512-Byte-Stücken, die 8 MB große Auslagerungsdatei
brauchte beim ersten Start auf ext3 deshalb rund 40 s (43.000 Schranken) und
der Bildschirm stand ohne Meldung. Auf Modul-Laufwerken füllt jetzt
`mod_prealloc` (`kernel/modfs.c`) eine leere Datei mit 16 KB je Auftrag
(Puffer nur für diese Zeit, sonst wie bisher): unter 3 s.
QEMU: Setup-CD auf ext3 und HPFS, danach `e2fsck -fn` und `hpfsck.py` ohne
Fehler.

Der Code bleibt wie `hpfs.c` 286-tauglich (kein `#ifdef CPU386`
nötig, CRC32C in C), damit ein Rückport nach `5.x` möglich bleibt; ob
er kommt, entscheidet der Nutzer.

## Offene Fragen an den Nutzer

1. ~~Schreiben nur mit `/RW`?~~ Entschieden (11.12.2026): nein, wie bei
   FAT und HPFS gleich schreibend, `/RO` nur zum Abschalten.
2. ~~Nicht sauberes ext2?~~ Entschieden (11.12.2026): wird beim Start
   geprüft (AUTOCHECK mit `UEXT.EXE`, Stufe 1/1b).
3. ~~CHKDSK für ext?~~ Entschieden (11.12.2026): ja, `UEXT.EXE` mit /F.
4. ~~Zeitzone?~~ Entschieden (11.12.2026): ja, über `TZ` (`DH_UTCOFS`).
