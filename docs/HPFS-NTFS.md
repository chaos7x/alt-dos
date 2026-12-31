# HPFS, JFS oder NTFS als Startlaufwerk (Konzept, 09.12.2026)

Stand: Konzept vom Nutzer freigegeben (09.12.2026). **Stufe 0–3
umgesetzt** (09.12.2026, Abschnitt „Umsetzung“ unten): Modul-
Schnittstelle für Plattendateisysteme, `HPFS.IFS` liest und schreibt,
`UHPFS.EXE` prüft (CHKDSK) und legt an (FORMAT), AT-DOS startet von
HPFS (Bootblock mit Micro-FSD, SYS, FORMAT /FS:HPFS /S,
`build/atdos-hpfs.img`). Dazu CONVERT FAT ↔ HPFS in beide Richtungen
und SETUP mit Wahl des Dateisystems (09.12.2026, seit 17.12.2026 als
Liste FAT/FAT32/HPFS/ext2/ext3; Abschnitt „Umwandeln“). Der Rückport
nach `5.x` ist dort ebenfalls angekommen (`HPFS.IFS`, `UHPFS.EXE`,
`HPFSBOOT.BIN`). Offen: Stufe 4 (JFS/NTFS lesend).
Die 7.x liest und schreibt NTFS seit 29.12.2026, formatiert, prüft und startet davon (`kernel7/ntfs.c`, `ntfsw.h`, `docs/KERNEL7-START.md`
„HPFS, ext, exFAT und NTFS“).

Gefragt vom Nutzer: „wie man HPFS oder JFS implementieren könnte als
Boot-Laufwerk“. Ergebnis vorweg:

- **HPFS für 6.x** (als `HPFS.IFS`, mit Start davon; Ziel 6.6):
  passt in die Zeitlinie (OS/2 1.2, 1989), arbeitet mit 512-Byte-Sektoren
  und 32-Bit-Sektornummern wie AT-DOS, kein Journal, Bootblock mit 8 KB
  Platz für einen eigenen Lader. Lesend und schreibend in einem 64-KB-
  Modul machbar, aber eng (siehe „Aufwand“).
- **JFS erst mit 7.0**: Journal, 4-KB-Blöcke, 64-Bit-Blocknummern,
  UCS-2-Namen und rund 31.000 Zeilen Vorlage (Linux) passen nicht in ein
  16-Bit-Modul mit 64 KB und nicht zu 2 MB RAM. Für 6.x höchstens ein
  **lesendes** `JFS.IFS` zum Datenaustausch (Linux, eCS/ArcaOS), kein Start.
- **NTFS (Wunsch des Nutzers, nachgetragen) ebenfalls erst mit 7.0 als
  Startlaufwerk**: passt zur NT-Richtung von 7.0, braucht aber UTF-16-
  Namen mit der 128-KB-Tabelle `$UpCase`, 1-KB-MFT-Sätze mit Fixups,
  Run-Listen mit 64-Bit-Clustern und `$LogFile`. In 6.x als `NTFS.IFS`
  **lesend** (wie in `docs/DATEISYSTEME.md` schon geplant), Schreiben nur
  auf sauber abgemeldete Volumes; Start von NTFS nicht vor 7.0.

## Was heute an FAT hängt (Ist-Stand `main`)

| Stelle | Heute | Für HPFS/JFS nötig |
|---|---|---|
| Bootsektor | `hdboot.asm`/`fat32boot.asm`: 1 Sektor, sucht `ATDOS.SYS` im FAT-Stamm, folgt der FAT-Kette | eigener Bootblock je Dateisystem |
| Vorlader | `kernel/preload.c` (Real Mode, INT 13h): liest CONFIG.SYS und DEVICE=/IFS=-Dateien, kann FAT16/FAT32 | Lesen über das Dateisystem des Bootblocks |
| Partitionen | `blkmnt.c` `IS_FATPART`: nur Typen 01/04/06/0B/0C/0E bekommen Buchstaben | 07h (HPFS/NTFS), JFS-Typen an IFS-Module geben |
| Startlaufwerk | `find_boot_vol()` (kernel.c): `drv == &fat_driver`, Seriennummer aus dem FAT-BPB | über `label()`-Seriennummer des Moduls |
| IFS-Module | `include/ifsmod.h`: nur MOUNT/OPEN/READ/READDIR/ISDIR/LABEL/NAMEPATH, **nur lesend**, ein Segment (FX 1) | schreibende Aufrufe, BMAP, Sauber-Bit, mehr Platz |
| Sauber-Bit/CHKDSK beim Start | `was_dirty`/`in_use` in `struct volume`, FAT-spezifisch | Aufruf ans Modul (HPFS: Dirty-Flag im Spareblock) |
| Auslagerung, Panik-Abzug, Loop | `ifs_bmap` nur in fat.c (swap.c, panic.c, loop.c) | `IFSM_BMAP` im Modul (HPFS: Extents aus Fnode/Alloc-Baum) |
| SYS/ATSYS, Abbilder | `tools/sysboot.py`, `ATSYS.COM` (unter MS-DOS) | SYS unter AT-DOS; ATSYS kann HPFS unter MS-DOS nicht sehen |

Vergleich Loop/DriveSpace (`docs/LOOP-DBLSPACE.md`): dort blieb das
innere Dateisystem FAT und lief über `fat.c`; nur das Blockgerät war neu.
Hier ist es umgekehrt – das Blockgerät bleibt, das Dateisystem ist neu.
Gemeinsam ist die Lehre aus Loop: keine verschachtelten IFS-Aufrufe,
Plattenbereiche einer Datei über eine Extent-Liste (`bmap`).

## Wie OS/2 von HPFS/JFS startet (Vorbild, nur dokumentiertes Verhalten)

OS/2 2.0 „Bootable IFS“ (EDM2, IBM-Doku) kennt drei Stufen:

1. **Micro-FSD** im Bootblock (Real Mode): `mu_Open/mu_Read/mu_Close/
   mu_Terminate`, damit OS2LDR den Kernel `OS2KRNL` lesen kann.
2. **Mini-FSD** (`HPFS.IFS`-Kleinform, Protected Mode, höchstens 62 KB
   Datei/64 KB Speicher, nur Lesen, `MFS_*` + `MFSH_DOVOLIO`): liest
   CONFIG.SYS und die Basistreiber, bevor es Plattentreiber gibt.
3. **Volles FSD** aus dem ersten `IFS=` übernimmt Laufwerke und offene
   Dateien vom Mini-FSD.

AT-DOS braucht Stufe 2 nicht: `preload()` liest schon heute im Real Mode
per BIOS alle DEVICE=/IFS=-Dateien vor, das Pseudo-Laufwerk `Z:` reicht
sie während CONFIG.SYS heraus. Es fehlt nur ein Micro-FSD für den
Vorlader – und dass Stufe 3 (das Modul) das Startlaufwerk einhängt.

## Vorschlag Startweg HPFS

**1. Bootblock `boot/hpfsboot.asm`.** HPFS reserviert die Sektoren 0–15
(8 KB) für Bootcode, Superblock bei 16 (Magie F995E849h), Spareblock
bei 17 (Dirty-Flag, Codepage-Tabelle). Sektor 0 trägt einen FAT-artigen
BPB mit Seriennummer (Offset 27h) und `"HPFS    "`. Der Bootcode:

- lädt Sektoren 1–15 nach, verlegt sich aus 7C00h weg (Vorschlag
  2000h–3FFFh: unter dem Kernel, nach dem Start mit `mem_free(0x1, 5)`
  ohnehin frei; prüfen, dass `preload` dort nichts ablegt – bei
  `pre_seg` 0060h auf Rechnern unter 600 KB kollidiert das, dort Ausweg
  nötig),
- liest Superblock → Fnode des Stamms → Dnode-B-Baum (2-KB-Dnodes,
  Namen nach Codepage-Tabelle sortiert, ohne Groß/Klein) → Fnode von
  `ATDOS.SYS` → Extents (bis 8 direkt im Fnode, sonst Alloc-Sektoren-
  B+-Baum) und lädt nach 1000:0000,
- INT 13h mit LBA-Erweiterung, Rückfall CHS (SCAT-Lehre aus `hdboot.asm`),
- übergibt dem Kernel eine kleine Sprungtabelle (Micro-FSD wie OS/2):
  `open(name) -> Größe`, `read(pos, seg:off, len)`, `close`. Grob 2–3 KB
  Assembler, die 8 KB reichen.

**2. Vorlader.** `preload.c` bekommt vorn eine Weiche: FAT wie heute,
sonst Aufrufe über die Sprungtabelle des Bootblocks. Der Kernel braucht
dann keinen HPFS-Code im Real Mode, ITEXT wächst nur um die Weiche.

**3. Einhängen.** CONFIG.SYS: `IFS=HPFS.IFS` (vorgeladen wie heute).
`blkmnt.c` gibt Partitionen vom Typ 07h (und solche ohne FAT-BPB) nach
dem Laden der Module an `IFSM_PROBE`: HPFS erkennt sich an der
Superblock-Magie, NTFS (auch 07h) später an `"NTFS    "`. `find_boot_vol`
vergleicht Startsektor und Seriennummer über den `label()`-Aufruf statt
über FAT-Offsets. Danach wie heute `vol_move` auf C:.

**4. Werkzeuge.** `UHPFS.EXE` (CHKDSK/FORMAT, OS/2-Muster wie `UFAT`),
`SYS` schreibt den HPFS-Bootblock, `tools/mkhpfs.py` für Abbilder beim
Bauen (Linux hat kein `mkfs.hpfs`; Linux kann HPFS aber einhängen und
beschreiben – gut zum Gegenprüfen der Abbilder). Setup: `FORMAT /FS:HPFS`.

## Kernel-Schnittstelle für schreibbare Module (Voraussetzung für beide)

- `ifsmod.h`: `IFSM_CREATE/WRITE/CLOSE/REMOVE/MKDIR/RMDIR/MOVE/SPACE/
  SETINFO/TRUNCATE` entsprechend `struct ifs_driver`, dazu `IFSM_PROBE`,
  `IFSM_BMAP` (Swap, Panik-Abzug, Loop), `IFSM_FLUSH`, `IFSM_CLEAN`
  (Sauber-Bit setzen/abfragen für den Start-CHKDSK und `ifs_shutdown`).
  `mod_driver` (kernel.c) bekommt die passenden Brücken – liegt nicht im
  vollen `_TEXT`, sondern in KTEXT2/4/5 wie blkmnt.c.
- DevHlp zum Schreiben von Blöcken (heute nur `DH_BLKREAD`).
- Kontext je Task (`docs/BIGLOCK.md`): was ein Modul über einen
  Plattenzugriff hinweg hält, gehört in einen Kontext je Task wie
  `fat_ctx` – sonst dieselbe Falle wie bei `fapi_dx`.
- **Modulgröße**: IFS-Module waren FX 1 (ein Segment, 64 KB für Code und
  Daten). Für HPFS mit Schreiben wird das eng. Vorschlag: IFS/Treiber
  auch als FX 2 laden (Code und Daten getrennt, je 64 KB, wie Programme)
  – nützt später auch NTFS/ext4. **Erledigt 12.12.2026** für alle
  IFS-Module, Abschnitt „FX 2 für Module“ unten.

## NTFS – was es für einen Start bräuchte

- Bootbereich: `$Boot` belegt die ersten 16 Sektoren (8 KB), Sektor 0
  mit BPB und `"NTFS    "`, Seriennummer 64 Bit bei 48h – Platz für einen
  Micro-FSD wie bei HPFS ist da.
- Lesen bis `ATDOS.SYS`: BPB → `$MFT` (Satz 0, eigene Run-Liste) →
  Satz 5 (Stamm) → `$INDEX_ROOT`/`$INDEX_ALLOCATION` (B+-Baum, Namen
  UTF-16, sortiert nach `$UpCase`) → Satz der Datei → `$DATA`-Run-Liste.
  Jeder MFT-Satz und jeder Indexblock braucht die Update-Sequence-Fixups.
  Im Bootcode machbar (NTLDR tat es in 16-Bit-Code), grob 3–4 KB.
- Vergleich der Namen: korrekt nur mit `$UpCase` (64 K Einträge à 2 Byte
  = 128 KB). Im Bootcode und in 6.x reicht ein eingebauter Ausschnitt
  plus Nachlesen einzelner 512-Byte-Stücke von `$UpCase` bei Bedarf.
- Schreiben: `$LogFile` nachspielen oder nur saubere Volumes beschreiben
  (wie ntfs-3g: bei „dirty“ oder Ruhezustand von Windows nur lesend),
  dazu `$Bitmap`, `$MFT`-Bitmap, Attributlisten, Index teilen, Kurznamen
  (DOS-Namensraum) mitpflegen, `$LogFile` danach zurücksetzen. Das ist
  ein Vielfaches von HPFS und auf 16 Bit/64 KB nicht sinnvoll.
- Speicher lesend in 6.x (Schätzung): Code 20–30 KB, Puffer ~10 KB (ein
  MFT-Satz 1 KB, ein Indexblock 4 KB, Run-Liste, `$UpCase`-Stücke).
- Zeitlinie: NTFS kommt mit NT 3.1 (1993); laut Spezifikation führt die
  NT-Linie dorthin – NTFS als Startlaufwerk ist damit ein natürliches
  7.0-Merkmal, HPFS das der 6.x.

## Prüfsumme der Codepage-Tabelle

Gefunden 30.12.2026 bei der Gegenprobe der 7.x mit NT 3.51 in 86Box: Unser FORMAT, CONVERT und `mkhpfs.py` ließen die Prüfsumme
der Codepage-Tabelle auf 0. Linux und AT-DOS stört das nicht (OS/2 ungeprüft), NT liest und schreibt auch. Aber **CHKDSK von NT 3.51 hält dann
jede Datei für beschädigt und legt mit `/F` alles ohne Namen in `FOUND.000` ab.** Jetzt steht sie drin:

- Verfahren je Byte: `s = rol32(s + b, 7)`, Anfang 0, über die 136 Byte des Eintrags (Land, Codepage, 0, 128 Byte Tabelle, 0).
- Abgelegt im Codepage-Verzeichnis bei +20 (je Eintrag) und im Datensektor bei +8. Dasselbe Verfahren gilt für die Prüfsummen von
  Super- und Spareblock (Spareblock +28h/+2Ch), die NT schreibt, aber nicht verlangt. Ermittelt aus den Werten, die NT schreibt.
- Ältere Laufwerke: CHKDSK meldet „Prüfsumme der Codepage-Tabelle fehlt“ (kein Fehler), `CHKDSK /F` trägt sie nach.
- Geprüft in QEMU (6.9): FAT16 -> HPFS -> FAT16 mit langen Namen (Inhalte gleich), FORMAT, Nachtragen bei auf 0 gesetzter Summe;
  `tools/hpfsck.py` rechnet sie nach.

## Lange Namen, Codepages, EAs, DOS-Box

- HPFS-Namen bis 254 Zeichen in der Codepage des Erzeugers, Vergleich
  ohne Groß/Klein über die Tabelle im Spareblock. AT-DOS-Pfade (260
  Zeichen, CP437) passen; Codepage 850 von OS/2-Datenträgern abbilden.
- `ifs_dirent.sname`: HPFS kennt keine Kurznamen. OS/2 blendete lange
  Namen in DOS-Sitzungen einfach aus. Vorschlag: Modul erzeugt stabile
  Kurznamen (Prüfsumme des langen Namens, `~` wie VFAT), damit die
  Box und alte Programme alles sehen.
- EAs: HPFS hat sie nativ (im Fnode oder ausgelagert). Die EA-Sätze, die
  `fat.c` heute in eigener Ablage schreibt, gehen direkt als HPFS-EA.

## Speicher (386SX mit 2 MB) – Schätzung, nicht gemessen

| | HPFS.IFS | JFS lesend | NTFS lesend | JFS/NTFS schreibend |
|---|---|---|---|---|
| Code | 30–45 KB | 15–25 KB | 20–30 KB | > 64 KB, 16 Bit unrealistisch |
| feste Puffer | ~10 KB (Dnode 2 KB, Bitmap eines 8-MB-Bandes 2 KB, Alloc-Sektor, Codepage) | ~20 KB (4-KB-Seiten) | ~10 KB (MFT-Satz, Indexblock, `$UpCase`-Stücke) | Journal, Bitmaps, Sperren: grob 150–250 KB |
| Blockcache | gemeinsamer Cache (`CACHE=`) | ebenso | ebenso | eigener Metadaten-Cache |

HPFS kostet auf 2 MB damit etwa so viel wie ein Netzkartentreiber und
passt; der FAT-Code bleibt im Kernel (Disketten, Box), HPFS kommt dazu.
OS/2 1.2 lief mit HPFS auf 286ern mit 2–4 MB – auch historisch stimmig.

## Lizenzlage der Vorlagen

| Vorlage | Lizenz | Nutzung |
|---|---|---|
| Linux `fs/hpfs` (Patocka, ~6.600 Zeilen) | **GPL-2.0-only** (SPDX geprüft) | Übernehmen würde das Gesamtwerk auf v2 festlegen (CLAUDE.md: nicht mit GPLv3/GRUB 2 mischen). Vorschlag: nur Nachschlagewerk, eigener 16-Bit-Code. |
| Linux `fs/jfs` (IBM, ~31.000 Zeilen) | **GPL-2.0-or-later** | verträglich; für 7.0 als Grundlage denkbar (32 Bit), mit Herkunftsvermerk |
| OpenJFS (Netlabs, OS/2-JFS-IFS) | GPLv2 | nur lesen; baut mit IBM-Werkzeugen, 32-Bit-OS/2-Code |
| jfsutils (mkfs/fsck.jfs) | GPL | zum Testen (Abbilder unter Linux anlegen und prüfen) |
| GRUB Legacy 0.97 `fsys_jfs.c`, `jfs.h` | GPLv2+ | kleiner Leser – gute Vorlage für einen JFS-Bootblock |
| iHPFS (DOS, nur lesend) | GPL | Nachschlagewerk |
| FreeBSD `hpfs` (bis FreeBSD 9) | BSD | Nachschlagewerk, übernehmbar mit Vermerk |
| „Inside the HPFS“ (MSJ 9/1989), HPFS-Patent US 5371885 (abgelaufen) | Dokumentation | erste Quelle neben dem Linux-Header `hpfs.h` |
| Linux `fs/ntfs3` (Paragon, ~33.000 Zeilen, mit `$LogFile`-Wiedereinspielen) | **GPL-2.0-only** (SPDX geprüft) | wie Linux-HPFS: Übernahme legt auf v2 fest; Nachschlagewerk, für 7.0 neu klären |
| ntfs-3g / libntfs-3g (Tuxera) | **GPLv2+** (Kopf in `libntfs-3g/mft.c` geprüft; Paket hat zusätzlich LGPL-Teile) | verträglich; für 7.0 übernehmbar mit Vermerk, ntfsprogs (`mkntfs`, `ntfsfix`) zum Testen |
| LiberNT `sdk/lib/fslib/ntfslib_new` (Abspaltung von ReactOS, Kern ~51.000 Zeilen C++; liest, schreibt, formatiert, prüft) | überwiegend **MIT**, einzelne Dateien GPLv2+/GPLv3+ oder ohne Angabe (Stand 89de7fdd, 26.12.2026) | **nur zum Nachschauen** (Nutzer, 26.12.2026): spielt `$LogFile` ab, protokolliert eigene Änderungen aber nicht; in den Tests Vergleiche mit ntfs-3g. Bericht: Projektdateien `berichte/libernt-vergleich-7x.md` |
| Microsoft-Doku zu NTFS | nur Teile öffentlich | Strukturen nachlesen, kein Code |
| geleakte OS/2-/NT-Quellen (auch ntvdmx64), HPFS386 | – | **nicht verwenden** |

## JFS – warum erst 7.0

- Superblock bei Byte 32768, Aggregat → Fileset-Inode-Tabelle → IAG →
  Inode-Ausdehnungen → dtree (B+-Baum, UCS-2-Namen) → xtree (Extents mit
  40-Bit-Adressen). Linux kennt nur 4-KB-Blöcke; OS/2-JFS auch kleinere.
- Schreiben heißt Journal (Redo-Log, Wiedereinspielen beim Einhängen),
  Transaktionssperren, dmap-Buddy-Bäume – das ist ein eigener Kernel-
  Baustein, kein 64-KB-Modul, und widerspricht „schlank auf 2 MB“.
- 7.0 (32 Bit, `klock` weg) passt: dort ist Linux-JFS (v2+) übernehmbar,
  der Startweg wäre derselbe Micro-FSD-Gedanke (Bootcode in den reservierten
  32 KB vor dem Superblock, GRUB-Legacy-Leser als Vorbild).
- Partitionstyp: Linux 83h, OS/2/eCS über LVM (35h) – beim Einhängen auf
  die Superblock-Magie `"JFS1"` prüfen, nicht auf den Typ.

## Stufen (Vorschlag)

| Stufe | Inhalt | Prüfung |
|---|---|---|
| 0 | Modul-Schnittstelle schreibend, PROBE/BMAP/CLEAN, DevHlp Block schreiben, FX 2 für Module | FAT-Regression, QEMU |
| 1 | `HPFS.IFS` lesend, Partitionstyp 07h, `tools/mkhpfs.py` | Abbilder aus Linux und (nur /tmp) OS/2 in 86Box |
| 2 | Schreiben (Bitmaps, Dnode-Teilen/Zusammenlegen, Alloc-Baum, EAs), `UHPFS.EXE` CHKDSK/FORMAT | Linux-HPFS liest zurück, CHKDSK unter OS/2 (nur /tmp) |
| 3 | Start: `hpfsboot.asm`, Weiche in `preload`, `find_boot_vol`, SYS/Setup – erledigt 09.12.2026 | 86Box 386SX 2 MB und 486 (Hardware: BIOS-Aufrufe) |
| 4 | optional: `JFS.IFS` und `NTFS.IFS` lesend für 6.x (nutzen Stufe 0 mit) | jfsutils-/mkntfs-Abbilder, Windows-Platten nur unter /tmp |
| 7.0 | NTFS (und/oder JFS) schreibend und als Startlaufwerk | – |

## Umsetzung

### Stufe 0 – Plattendateisysteme als Modul (09.12.2026)

- `include/ifsmod.h`: Klasse `IFS_CLASS_DISK` (02h, meldet das Modul bei
  INIT), neue Befehle `IFSM_PROBE` (17h, Partition prüfen, Ergebnis
  Bit 0 = nicht sauber abgemeldet), `CREATE/WRITE/CLOSE/REMOVE/MKDIR/
  RMDIR/MOVE/SPACE/SETINFO/TRUNCATE` (18h–21h, wie `struct ifs_driver`),
  `IFSM_BMAP` (22h, Extents für Swap/Loop, 8 Byte je Eintrag),
  `IFSM_STATE` (23h, 1 = in Benutzung, 0 = sauber; ersetzt das geplante
  FLUSH/CLEAN). `struct ifs_req` hinten um `start`, `psize`, `path2`
  erweitert (Partition und Zielpfad für MOVE). Fehler: `status` ≠ 0,
  `result` = `IFS_*`; der Kernel belegt `result` vor, damit ein Modul,
  das einen Befehl nicht kennt, sauber ablehnt (z. B. Schreibschutz).
- DevHlp `DH_BLKWRITE` (34; 23 ist schon `DH_NETREG`).
- Brücke `mod_driver` aus kernel.c (volles `_TEXT`) nach
  `kernel/modfs.c` (KTEXT5) verlegt und um alle Befehle erweitert;
  kernel.c behält nur `kt_modreq` (Fernaufruf des Moduls). Lehre: modfs.c
  rief `vol_lock` nah über die Segmentgrenze – Absturz (#GP) beim
  ersten Zugriff; jetzt über den Thunk `kf_vol_lock`, mit `wdis`
  geprüft, dass kein naher Aufruf nach außen bleibt.
- `blkmnt.c`: Partitionen, die kein FAT sind (außer erweiterten),
  bietet `mount_ent` über `mod_part` allen Modulen mit `IFS_CLASS_DISK`
  an (`IFSM_PROBE`); `mount_mods()` läuft am Ende von CONFIG.SYS und
  nach dem Nachladen eines IFS (DEVLOAD) über alle Festplatten.
  `fat.c`: in-use/sauber (`mod_state`) und `ifs_bmap` gehen an das Modul.
- Größe: `_TEXT` 64.838 Byte (kleiner als vorher), DGROUP 58.764.
- FX 2 für Module: damals noch nicht nötig – `HPFS.IFS` war lesend
  6,8 KB. Nachgeholt am 12.12.2026, siehe „FX 2 für Module“.

### Stufe 1 – `HPFS.IFS` lesend (09.12.2026)

- `ifs/hpfs.c` (eigener Code, Linux `fs/hpfs` nur gelesen – Entscheidung
  des Nutzers): Superblock/Spareblock (Sauber-Bit), Codepage-Tabelle
  für Groß/Klein, Bezeichnung und Seriennummer aus dem Bootblock,
  Dnode-B-Baum (Suche, Durchlauf in Reihenfolge mit Stapel), Fnode-/
  Anode-Bäume für zerstückelte Dateien (Extent-Zwischenspeicher je
  Datei), freier Platz aus den Band-Bitmaps. Bis 3 HPFS-Laufwerke
  (Zustand je (Gerät, Startsektor)).
- 8.3-Ersatznamen (Entscheidung 4): passt ein Name in 8.3, bleibt er
  (groß geschrieben), sonst bis 3 Zeichen + `~` + 4 Hexziffern einer
  Prüfsumme über den ganzen Namen + Endung (`EIN~1A39.DAT`) – stabil,
  ohne Zähler, damit Pfade mit Kurznamen auch nach Änderungen im
  Verzeichnis treffen. Beide Namen gehen in Pfaden.
- `tools/mkhpfs.py`: legt HPFS-Datenträger an (Bootblock mit BPB,
  Super/Spare, Bitmaps, Hotfix, Codepage 437, Dir-Band, Wurzel,
  `--add DIR` mit B-Baum von unten, Dateien mit bis 8 Extents,
  `--boot` für den späteren Lader).
- Geprüft in QEMU (reine Programmlogik, keine Hardware): Abbilder aus
  mkhpfs.py und von Linux 6.8 (`hpfs`, `check=strict`) geschriebene
  Volumes – DIR, lange Namen, 1.500 Einträge in einem Verzeichnis
  (mehrstufiger B-Baum), 4 Ebenen tief, zerstückelte Dateien mit
  Anode-Baum (MD5 gleich mit Linux), Kurznamen, VOL, freier Platz;
  Linux mountet die mkhpfs-Abbilder mit `check=strict` ohne Meldung.
  ISO9660.IFS (Joliet-CD) danach unverändert.

### Stufe 2a – `HPFS.IFS` schreibt (09.12.2026)

- Alle Befehle: Anlegen/Überschreiben, Schreiben (auch mitten in die
  Datei), Schließen (Größe, Zeit, Archiv-Bit im Eintrag), Kürzen,
  Löschen, MD/RD, Umbenennen/Verschieben (auch Verzeichnisse, nicht in
  sich selbst), Attribute/Zeit (SETINFO), Bezeichnung, BMAP (Loop,
  Auslagerung), Sauber-Bit im Spareblock (STATE: gesetzt beim ersten
  Schreiben, gelöscht beim Herunterfahren).
  Fehler behoben (31.12.2026, 6.9 und 6.10, alle Module): Die Marke lag wie
  die Daten im Platten-Cache. Ging der Rechner in den ersten Sekunden nach
  dem Schreiben aus, war das Laufwerk beschädigt und galt trotzdem als
  sauber, die Prüfung beim Start blieb aus. `mod_state` (`kernel/modfs.c`)
  schreibt sie jetzt sofort: „in Benutzung“ vor den Daten, „sauber“ nach
  ihnen. SETUP schreibt außerdem alles auf die Platte, bevor es „AT-DOS ist
  eingerichtet“ meldet. Geprüft in QEMU: Aktualisieren von 5.9 auf HPFS,
  mitten im Kopieren und bei der Fertigmeldung hart beendet (`hpfsck.py`
  0 Fehler, vorher 4647; CHKDSK läuft beim nächsten Start), ebenso ext3
  (`e2fsck -fn`). 6.8.3 und 5.8.2 haben den Fehler noch (behoben auch in 5.9 und 5.x).
- Belegung über die Band-Bitmaps (Suche ab einem Hinweis: Daten hinter
  dem letzten Bereich der Datei, Fnodes beim Verzeichnis), Dnodes zuerst
  aus dem Verzeichnisband. Geschrieben wird sofort, Bitmaps am Ende jedes
  Auftrags – nach jedem Auftrag ist das Dateisystem stimmig.
- Dnode-Baum: Einfügen mit Teilen (der mittlere Eintrag wandert mit
  Zeiger auf die neue linke Hälfte nach oben, neue Wurzel bei Bedarf),
  Löschen im inneren Knoten über den Vorgänger (bzw. Nachfolger, wenn
  links nur „^A^A“ steht) aus dem Blatt; ein leeres Blatt wird
  aufgelöst und der Trenner darüber neu eingefügt, ein Knoten ohne
  Einträge rückt aus dem Baum (der Baum darf danach ungleich tief
  sein, wie bei Linux).
- Bereiche: bis 8 im Fnode, danach eine Ebene Anodes (bis 12 × 40 =
  480 Bereiche je Datei; zusammenhängende Anhänge verlängern den letzten
  Bereich). Tiefere Bäume (von OS/2 oder Linux) werden gelesen und
  gekürzt/gelöscht, Anhängen meldet dort „voll“. EAs werden beim Löschen
  freigegeben, aber nicht geschrieben.
- Groß/Klein: kanonische Pfade sind groß; der Kernel reicht den letzten
  Teil in Originalschreibung (`ifs_orig`) bei CREATE/MKDIR/MOVE in
  `de.name` mit. Unterverzeichnisse liefern „.“ und „..“ wie FAT
  (sonst meldet DIR eines leeren Verzeichnisses „nicht gefunden“).
- `IFSM_MOUNT` mit n = 1 (`mod_remount` aus `vol_reset`, nach
  DosOpenDrive mit Sperre): Modul liest alles neu.
- `HPFS.IFS` belegt 47 KB (Code 20 KB, 3 × 9 KB Puffer je Laufwerk).
- `tools/hpfsck.py` prüft Abbilder (Dnode-Bäume mit Sortierung und
  up-Zeigern, Fnodes/Anodes, Bereiche, Größen, Bitmaps gegen die
  tatsächliche Belegung). mkhpfs.py: Bezeichnung und Benutzertabelle
  im Superblock an die richtigen Stellen (64/96).
- Geprüft in QEMU (Programmlogik, keine Hardware), danach jeweils
  hpfsck.py und Linux 6.8 `check=strict`: 143 Programme kopiert und
  per MD5 unter Linux gleich, zwei Dateien abwechselnd 60-mal
  verlängert (Anode-Bäume), Umbenennen in lange Namen, MOVE, ATTRIB +R
  schützt vor DEL, LABEL; 700 lange Namen in einem Verzeichnis angelegt,
  467 davon gelöscht (Teilen, Auflösen, Wurzelwechsel), DEL /Q *.* und
  RD; Anhängen an eine von Linux zerstückelte Datei (MD5 gleich).
  Nach SHUTDOWN meldet Linux das Volume als sauber.
- Startprüfung eines nicht sauber abgemeldeten HPFS-Laufwerks: seit
  Stufe 2b mit `UHPFS.EXE`.

### Nachtrag 30.12.2026 (6.9): voller Datenträger

Ein Eintrag, der in seinen Dnode nicht passt, teilt ihn; der Trenner kann die
Teilung bis zur Wurzel weiterreichen. `ins_at` belegte die neuen Dnodes erst
unterwegs. Ging der Platz auf halbem Weg aus, zeigte nichts mehr auf die linke
Hälfte, ihre Dateien waren weg. Jetzt zählt `reserve` vorher, wie viele Dnodes
nötig sind, und belegt sie alle; was übrig bleibt, gibt `rsv_free` am Ende des
Auftrags zurück. `del_at` macht es ebenso, wenn der Ersatzeintrag eines inneren
Knotens länger ist als der gelöschte. `do_move` trägt die Datei wieder an der
alten Stelle ein, wenn das Ziel keinen Platz hat. `do_rmdir` gibt auch EAs
außerhalb des Fnodes frei (`free_ea`).

Bekannt: Namen mit Punkt am Ende (`FOO.`) sind auf HPFS und ext eigene Namen,
auf FAT und unter OS/2 dieselben wie ohne Punkt.

### Nachtrag 30.12.2026 (6.9): Schadliste und zu viel Platz

Die Schadliste ist eine Kette aus Blöcken zu vier Sektoren (vorn der nächste
Block, dann bis zu 511 Sektornummern), ihre Zahl steht im Superblock bei 20.
`UHPFS` hält die genannten Sektoren belegt (`bad_each`), CONVERT übernimmt
fehlerhafte Cluster der FAT dorthin und zurück. Platz hinter dem Dateiende gibt
`/F` frei: `bt_trim` kürzt den Baum von hinten, Anodes ohne Inhalt fallen weg.
Beim Umwandeln werden erst alle festen Stellen vergeben und dann Cluster
verlegt, sonst konnte ein verlegter Cluster auf einer späteren Bitmap landen.

### Stufe 2b – `UHPFS.EXE`: CHKDSK und FORMAT (09.12.2026)

- `CHKDSK X: [/F] [/V]` startet `\DOS\SYSTEM\UHPFS.EXE` (Name aus dem
  Modul, wie `UFAT`), `FORMAT X: /FS:HPFS [/Q] [/V:Name]` dasselbe mit
  `/FORMAT`. Quelle `apps/task_uhpfs.c` + `apps/uhpfs_fmt.c`, 13 KB
  Code; ERRORLEVEL wie CHKDSK (0/1/3).
- Prüfen: Super-/Spareblock, feste Strukturen (Bitmaps, Hotfix,
  Schadliste, Reserve-Dnodes, Codepage, Benutzertabelle, Verzeichnis-
  band), jeder Dnode-Baum in Reihenfolge (eigener Stapel, Sortierung
  über die Codepage-Tabelle, up/self/Wurzel-Kennung, Längen, Schluss-
  eintrag, gemischte Zeiger, leere Knoten), jeder Fnode (Name, up,
  Verzeichnis-Kennung, EAs/ACLs direkt oder über Anode), Bereichsbäume
  beliebiger Tiefe, Größe gegen Belegung, dann alle Bitmaps gegen das
  tatsächlich Benutzte (1 Bit je Sektor in 64-KB-Segmenten, bis 64 GB,
  Abschnitt „Platten bis 64 GB“).
  Verzeichnisse warten auf einem Stapel in einem eigenen Segment (8.192).
- `/F` behebt: Größe im Eintrag (nach dem Fnode), Name/up im Fnode,
  Dnode-up/Wurzel-Kennung, zu große Dateigröße (gekürzt), Bitmaps
  (verlorene Sektoren frei, benutzte belegt, auch das Verzeichnisband);
  danach Sauber-Kennung und Prüfdatum im Superblock (Byte 40). Ist ein
  Baum zerstört (Magie, Zeiger außerhalb, doppelt benutzte Sektoren,
  falsche Reihenfolge), schreibt `/F` keine Bitmaps – was darunter hängt,
  sähe sonst frei aus – und meldet „Schwere Fehler“ (ERRORLEVEL 3).
  Verlorene Fnodes werden nicht als Dateien gerettet (wie FILEnnnn.CHK),
  sondern freigegeben.
- FORMAT: Aufbau wie `tools/mkhpfs.py`, ohne `/Q` vorher jeden Sektor
  lesen (Unlesbares in die Schadliste, höchstens 511), Startcode nur
  eine Meldung (Start kommt mit Stufe 3), danach Partitionstyp 07h
  (MBR oder EBR-Kette, über `DosOpenDisk`). Verzeichnisband höchstens
  4.096 Dnodes (16.384 Sektoren) – Linux lehnt mehr ab (mkhpfs.py hatte
  16.384 Dnodes, nachgezogen). Der letzte Sektor bleibt belegt: Linux
  (`hpfs_alloc_if_possible`) liest sonst hinter einer Datei, die bis ans
  Ende reicht, die Bitmap eines Bands, das es nicht gibt, und schaltet
  auf nur lesen; CHKDSK und hpfsck.py nehmen den belegten letzten Sektor
  hin, mkhpfs.py belegt ihn auch.
- Kernel: nach dem Schließen des gesperrten Laufwerks (`vol_reset`)
  wechselt der Buchstabe zwischen FAT und Modul – HPFS, das kein Modul
  mehr erkennt, versucht FAT (FORMAT /FS:FAT), FAT, das nicht mehr
  einhängt, fragt die Module (`mod_reprobe`, FORMAT /FS:HPFS). Beim
  Start bekommt eine Partition vom Typ 07h, die kein Modul nimmt, FAT,
  wenn FAT sie annimmt (sonst keinen Buchstaben – etwa NTFS).
- Geprüft in QEMU (Programmlogik), danach hpfsck.py und Linux 6.8
  `check=strict`: CHKDSK nach dem Schreibtest der Stufe 2a sauber und
  mit derselben freien Zahl wie hpfsck.py; ein Abbild mit falscher
  Größe im Eintrag, einem frei markierten Datensektor, 10 verlorenen
  Sektoren und Dirty-Bit – CHKDSK meldet alles, `/F` behebt es, danach
  sauber; zerstörter Dnode eines Unterverzeichnisses – „Schwere
  Fehler“, Bitmaps unverändert; Startprüfung (`/F /AUTO`) eines nicht
  sauberen HPFS-Laufwerks läuft durch. FORMAT /FS:HPFS (mit
  Oberflächentest) auf einer FAT16-Partition, Kopieren, CHKDSK; Linux
  mountet das Ergebnis mit `check=strict`, schreibt hinein, CHKDSK
  danach sauber; FORMAT /FS:FAT zurück, nach Neustart wieder FAT (Typ
  07h). 600-MB-Partition (unformatiert, zwei Bitmap-Segmente,
  75 Bänder): FORMAT /Q, 142 Programme, Linux schreibt eine 300-MB-
  Datei (Anode-Baum) bis ans Ende, CHKDSK sauber, Datei lesbar.

### Stufe 3 – Start von HPFS (09.12.2026)

- **Bootblock** `boot/hpfsboot.asm` (Sektoren 0–15, 8 KB, nur
  286-Befehle für den Rückport): Sektor 0 verlegt sich nach 0000:B000
  und lädt die Sektoren 1–15 dahinter. Abweichung vom Vorschlag oben:
  nicht 2000h–3FFFh (dort liegt bei 2-MB-Rechnern der Vorladebereich
  nicht, aber `_TEXT` des Kernels ist voll, und B000h–FFFFh ist bis
  zum Ende von CONFIG.SYS ohnehin unbenutzt; danach gibt der Kernel es
  frei). Lesen per CHS (INT 13h/02h, Geometrie aus INT 13h/08h, vier
  Versuche) wie `hdboot.asm`; Sektoren hinter Zylinder 1023 (bei 255/63
  ab knapp 8 GB) seit 11.12.2026 per INT 13h/42h (Abschnitt „LBA in
  den Startsektoren“). Der Micro-FSD sucht
  im Stamm, in `\DOS\SYSTEM` und in `\DOS` (Dnode-B-Baum, Namen ohne
  Groß/Klein nur für a–z), folgt dem Bereichsbaum (8 Bereiche im
  Fnode, sonst Anodes bis Tiefe 3) und liest nie über das Dateiende
  hinaus (letzter Sektor über einen Zwischenpuffer). Damit lädt er
  `ATDOS.SYS` nach 1000:0000.
- **Schnittstelle** bei 0000:B200: `"MUFS"`, `mu_open` (DX:AX ->
  Name in Verzeichnisform -> Größe oder FFFFFFFFh), `mu_read` (AX =
  Zielsegment -> 0 ok); eigener Stapel bei 0000:F000, Watcom-Register.
- **Vorlader** (`preload.c`): steht `"HP"` bei Byte 54 des BPB und
  `"MUFS"` bei B200h, liest er CONFIG.SYS und die DEVICE=-/IFS=-Dateien
  über den Micro-FSD statt über FAT (`boot_hpfs`, seit 17.12.2026
  `boot_mufs` = 1; 2 = ext2/ext3 mit `"EX"` bei Byte 54,
  `docs/EXT-SCHREIBEN.md`; 3 = exFAT mit `"EXFAT"` bei Byte 3,
  `docs/EXFAT-BOOT.md`) und lädt `HPFS.IFS`
  auch ohne `IFS=`-Zeile vor (seit 10.12.2026 gleich nach den
  BASEDEV-Dateien, vorher als letztes – bei vollem Vorladebereich fehlte
  es, `docs/TREIBER.md`); `config_sys` lädt es zu Beginn des zweiten
  Durchgangs, gleich nach den BASEDEV-Zeilen (`cfg_hpfs_mod`), und
  `cfg_drvpath` kann C: einhängen, damit nicht mehr vorgeladene DEVICE=-/IFS=-Dateien
  davor von C: kommen. `find_boot_vol` nimmt auch
  Modul-Laufwerke (Startsektor + Seriennummer), die Auslagerungsdatei
  darf auf HPFS liegen.
- **Werkzeuge**: SYS schreibt auf HPFS den ganzen Bootblock (BPB
  bleibt) aus `\DOS\SYSTEM\HPFSBOOT.BIN` der Quelle – eingebaut wäre
  SYS.EXE 8 KB größer, Diskette 1 ist voll; `HPFSBOOT.BIN` liegt mit
  `HPFS.IFS` und `UHPFS.EXE` auf Diskette 4. `FORMAT D: /FS:HPFS /S`
  ruft wie bei FAT danach SYS. `build.sh` baut `build/atdos-hpfs.img`
  (63 MB, derselbe Inhalt wie `atdos-hd.img`, Typ 07h) mit `mkhpfs.py
  --boot` und prüft es mit `hpfsck.py`.
- Nebenbei behoben: `mod_mount_` setzte `ireq.n` vor `IFSM_MOUNT` auf
  0 und löschte damit die Maske eines folgenden SETINFO – Attribute
  auf Modul-Laufwerken (ATTRIB, SWAPPER.DAT versteckt/System) gingen
  verloren.
- Geprüft in QEMU: Start von `atdos-hpfs.img` (HPFS.IFS automatisch,
  „Partition 1, HPFS“ als C:, Auslagerungsdatei 8 MB, Startprüfung);
  Kopieren, CHKDSK, MEM; DOS-Box (FreeCOM) liest und schreibt auf dem
  HPFS-Startlaufwerk und sieht lange Namen als Kurznamen; FORMAT D:
  /FS:HPFS /S auf einer zweiten Platte, danach Start nur von ihr;
  nach jedem Lauf `hpfsck.py` sauber, Linux 6.8 `check=strict` hängt
  ein und schreibt, AT-DOS startet danach wieder. 86Box (Pflicht, BIOS-Aufrufe): `asus386`
  386DX/40 4 MB und `arb1374` 386SX/40 2 MB, Platte am AHA-154xC
  (BIOS-Geometrie 64/32 statt 16/63): Start von `atdos-hpfs.img`,
  CHKDSK, DOS-Box (`COMMAND /C DIR`), SHUTDOWN; hpfsck.py danach
  sauber. LBA im Bootblock erledigt (11.12.2026, unten), Start von
  einem logischen Laufwerk erledigt (12.12.2026, unten). SETUP auf
  HPFS: siehe „Umwandeln“.

### LBA in den Startsektoren (11.12.2026)

MBR (`boot/mbr.asm`, auch FDISK `/MBR`), FAT16-Bootsektor
(`boot/hdboot.asm`) und HPFS-Bootblock (`boot/hpfsboot.asm`) lesen
weiter per CHS mit der Geometrie aus INT 13h/08h. Nur wenn der Zylinder
über 1023 liegt (oder die Spurnummer durch die Köpfe nicht mehr in 16
Bit passt), nehmen sie INT 13h/42h; das Disk Address Packet (16 Byte)
liegt auf dem Stapel (SS = DS = 0). Ohne Abfrage 41h: kennt das BIOS 42h
nicht, scheitert der Lesebefehl wie vorher der CHS-Versuch („Lesefehler“
bzw. „Kein Betriebssystem“). So bleibt der Weg auf alten BIOS (SCAT,
AHA-154xC) genau der erprobte; dasselbe Muster wie `rm_read` im Kernel,
das CONFIG.SYS und Treiber vorlädt. Der MBR merkt sich den Fall in einem
Byte (`uselba`) und liest dann die Sektornummer aus der Tabelle.
`hdboot` war danach 23 Byte zu groß: `read` zählt DX:AX jetzt selbst
weiter, `root_lba` liegt nur noch auf dem Stapel. Alles bleibt
286-Code (Rückport 5.x).

Geprüft: QEMU – `atdos-hd.img` und `atdos-hpfs.img` wie gebaut (CHS),
dazu je ein 10-GB-Abbild mit der Partition bei Sektor 17.000.000
(Zylinder 1058 bei 255/63): FAT16 und HPFS starten bis zur Eingabe;
Gegenprobe mit dem alten MBR: „Kein Betriebssystem“. 86Box: P3B-F
(Award-BIOS, IDE-Platte 10 GB) mit beiden 10-GB-Abbildern bis zur
Eingabe, alter MBR dort ebenfalls „Kein Betriebssystem“; `asus386`
386DX/40 mit AHA-154xC (CHS-Weg) mit `atdos-hd.img` und
`atdos-hpfs.img` bis zur Eingabe.

### Start von einem logischen Laufwerk (12.12.2026)

Wunsch des Nutzers: kein eigener Bootmanager („Der kleine Weg klingt
doch gut? Da kann man jeden anderen Boot-Manager nutzen?“). Gilt für
FAT16, FAT32 und HPFS gleich.

- **Startfähig ist jedes logische Laufwerk** schon über den Bootsektor:
  `hdboot`, der FAT32-Bootsektor und der HPFS-Bootblock lesen ab dem
  Partitionsanfang im BPB (Byte 28), nicht aus der Tabelle. Dort muss
  der absolute Anfang stehen (ab Plattenbeginn). FORMAT, UHPFS und
  CONVERT schreiben ihn so (`DosQFSInfo().hidden` = `vol[].start`);
  `preload`/`find_boot_vol` finden das Laufwerk über Anfang +
  Seriennummer und machen es zu C:. Fremde Bootmanager (GRUB, OS/2-
  Bootmanager, XOSL …) laden den ersten Sektor des Laufwerks und
  springen hinein – mehr braucht es nicht.
- **SYS** setzt Byte 28 auf den Wert des Kernels, wenn er abweicht
  („Partitionsanfang im Bootsektor berichtigt.“): alte FORMAT-Programme
  schrieben bei logischen Laufwerken den Abstand zur EBR (meist 63).
- **AT-DOS-MBR** (`boot/mbr.asm`, Kennzeichnung wie DR-DOS 7 und
  PTS-DOS): ist der aktive Eintrag die erweiterte Partition (05h/0Fh),
  folgt er der EBR-Kette (höchstens 32 Glieder, je Glied ein Sektor
  nach 7E00h, CHS mit BIOS-Geometrie, LBA hinter Zylinder 1023 bzw.
  ohne BIOS-Geometrie) und startet das erste logische Laufwerk, dessen
  EBR-Eintrag 80h trägt. DS:SI zeigt auf diesen Eintrag (im EBR bei
  7E00h) mit absolutem Anfang. Kein Glied aktiv: „Keine aktive
  Partition“. Platz: der MBR war mit 307 Byte belegt, jetzt 445 von
  446 – Variablen liegen deshalb hinter dem verschobenen MBR ab 0800h,
  Lesen ist ein Unterprogramm, die Geometrie wird einmal gefragt. Nach
  INT 13h/42h nimmt der MBR den Puffer aus dem Paket statt aus BX.
  286-Code wie bisher (5.x übernimmt ihn unverändert).
- **FDISK** „Festlegen der aktiven Partition“: Nummer 1–4 für primäre
  Partitionen, Laufwerksbuchstabe für logische (Spalte „Status“ in der
  Liste der logischen Laufwerke). Logisch: 80h in dessen EBR und auf dem
  Eintrag der erweiterten Partition, alle anderen Kennungen weg; steht
  im MBR fremder oder alter Startcode, fragt FDISK, ob es ihn durch den
  von AT-DOS ersetzen soll (nur Platte 1). Primär: Kennungen in allen
  EBRs werden gelöscht. Die Warnung „Keine Partition ist aktiv“ gilt
  auch für eine aktive erweiterte Partition ohne aktives Laufwerk.
- Verträglichkeit: MS-DOS, Windows 9x und Linux übergehen 80h in EBRs.
  Der MS-DOS-MBR (und der AT-DOS-MBR vor 12.12.2026) kann eine aktive
  erweiterte Partition nicht starten (er springt in die EBR und
  hängt) – zurück zu ihm nur mit einer aktiven primären Partition.

Geprüft: QEMU – Platte mit primärer FAT16, erweiterter Partition mit
zwei logischen Laufwerken, das zweite aktiv: FAT16 und HPFS starten,
„Startlaufwerk C: = logisch 2“; dasselbe mit dem Laufwerk hinter
Zylinder 1023 (LBA); ohne aktives Glied „Keine aktive Partition“;
`atdos-hd.img`/`atdos-hpfs.img` unverändert. FDISK: logisches Laufwerk
aktivieren (alter MBR-Startcode, Frage mit J), Neustart startet von
ihm, wieder Partition 1 aktivieren, EBR-Kennungen weg, Neustart von
Partition 1. SYS auf ein logisches Laufwerk mit Byte 28 = 63 berichtigt
den Wert. 86Box (Pflicht, BIOS-Aufrufe): `asus386` 386DX/40 mit
AHA-154xC (BIOS-Geometrie 64/32, CHS-Weg) – logisch FAT16 und HPFS
starten, primär unverändert; P3B-F (Award-BIOS, IDE-Platte 8,7 GB)
– logisches Laufwerk bei Sektor 16.884.063 startet (LBA-Weg). FAT32
auf einem logischen Laufwerk nicht eigens gestartet (gleicher Weg über
Byte 28 wie FAT16).

Testfalle (P3B-F): Ein Testabbild mit CHS-Feldern für 16 Köpfe in MBR
und EBR lässt das Award-BIOS eine andere Übersetzung wählen; danach
liefert INT 13h/42h für Sektoren der EBR-Kette Nullen (Erfolg gemeldet).
Mit CHS-Feldern für 255 Köpfe – wie FDISK sie mit der BIOS-Geometrie
schreibt – geht alles. Testabbilder für große Platten also mit 255/63
in den Tabellen anlegen.

### Umwandeln FAT ↔ HPFS, SETUP mit HPFS (09.12.2026)

Wunsch des Nutzers: „Das setup ist angepasst, das ich fat oder Hpfs
auswählen kann? – Das und convert noch erweitern. Vor und zurück (von
fat/32 hin zu Hpfs und zurück).“ Eigener Code wie das Übrige.

- **FAT12/16/32 -> HPFS**: `CONVERT X: /FS:HPFS` (CHKDSK, dann `UHPFS
  X: /CONVERT`, `apps/uhpfs_conv.c`). Lange Namen aus `EA DATA. SF`
  liest die Umwandlung seit 10.12.2026 direkt (`ea_load`: Datei bis
  256 KB in Segmenten nur so groß wie nötig, je Verzeichnis eine Liste
  der Sätze, `ea_name` füllt den Namen wie eine VFAT-Kette; VFAT hat
  Vorrang). Die EA-Datei wird nicht übernommen, ihre Cluster sind im
  HPFS frei. Vorher lief erst `/LFN:VFAT` – der feste Stamm von FAT12/16
  fasst aber nur 512 Einträge, und ein Abbruch danach ließ VFAT zurück.
  In QEMU geprüft: FAT16 mit `EA DATA. SF` (Ordner und Dateien mit
  langen Namen, Umlaute, Unterverzeichnis) -> DIR zeigt alle Namen
  gleich, Inhalte lesbar, `hpfsck.py` sauber. Die Dateien bleiben liegen: jede Clusterkette
  wird zu HPFS-Bereichen (8 im Fnode, sonst Anodes, bis 480). Nur
  Cluster auf festen Stellen des HPFS (Bitmap jedes Bands, letzter
  Sektor) werden vorher in freie Cluster kopiert. Fnodes, Dnodes,
  Verzeichnisband und übrige Verwaltungsdaten entstehen in Clustern,
  die in der FAT frei sind – die FAT bleibt bis zum Schluss unberührt;
  ein Abbruch vorher lässt das Laufwerk unverändert FAT. Am Ende:
  Bitmaps, Spare-/Superblock, Bootblock aus `HPFSBOOT.BIN` (Ziel,
  sonst Startlaufwerk), Partitionstyp 07h; CONVERT lädt `HPFS.IFS`,
  falls nötig, und trägt `IFS=HPFS.IFS` in der CONFIG.SYS des
  Startlaufwerks ein – seit 10.12.2026 wie bei OS/2 vorn (Wunsch des
  Nutzers): eigene Überschrift vor dem ersten Abschnitt, eine schon
  eingeschaltete Zeile wandert mit ihren Schaltern dorthin, weitere
  fallen weg, die REM-Beispielzeile bleibt (`cfg_hpfs` in
  task_convert.c). Der Kernel bräuchte es nicht mehr (er lädt das Modul
  beim Start von HPFS gleich nach BASEDEV=), es zeigt nur, wovon das
  System startet. In QEMU geprüft (zwei Zeilen hinten, eine mit
  Schalter; Umwandlung beim Neustart). Namen: lange VFAT-Namen über Codepage 437, sonst
  der 8.3-Name (Kleinschreibung nach der NT-Kennung). Verzeichnisse als
  Dnode-B-Baum von unten nach oben (wie `mkhpfs.py`).
- **HPFS -> FAT16/FAT32**: `CONVERT X: /FS:FAT16` bzw. `/FS:FAT32`
  auf einem HPFS-Laufwerk (CHKDSK, dann `UHPFS X: /TO16|/TO32`,
  `apps/uhpfs_tofat.c`). Erst wird geprüft wie CHKDSK – danach kennt
  die Bitmap „benutzt“ jeden Sektor, den das HPFS braucht. FAT-Aufbau
  mit möglichst kleinen Clustern (FAT16 ab 1 Sektor, bis 2 GB; FAT32
  nach der Tabelle von FORMAT, FAT im Speicher bis 4 MB): jeder Cluster
  einer Datei, dessen Sektoren am Stück auf einer Clustergrenze liegen,
  bleibt liegen, der Rest und alle Verzeichnisse kommen in Cluster, in
  denen das HPFS nichts belegt – das HPFS bleibt dabei heil, ein
  Abbruch (Platz, Lesefehler) ändert nichts. FAT, festes
  Stammverzeichnis (FAT16) und FSInfo entstehen im Speicher und werden
  erst am Ende geschrieben, dann der Bootsektor mit AT-DOS-Startcode
  (`hdboot`/`fat32boot`, Seriennummer und Bezeichnung bleiben) und der
  Partitionstyp (04h/06h, 0Bh, hinter 8 GB 0Eh/0Ch). Namen: 8.3 bleibt
  (Kleinschreibung als NT-Kennung), sonst `NAME~n.EXT` und lange
  VFAT-Einträge. Erweiterte Attribute kennt FAT nicht: Dateien mit EAs
  brechen ab, außer mit `/NOEA` (dann gehen sie verloren).
- **Startlaufwerk**: lässt es sich nicht sperren, merkt CONVERT die
  Umwandlung wie bisher in `AUTOCHK.LST` vor; beim Neustart wandelt
  CMD /P um und startet noch einmal neu – danach startet AT-DOS vom
  neuen Dateisystem (Bootblock bzw. Bootsektor schreibt die Umwandlung).
  Speicher (vom Nutzer gemeldet, 10.12.2026: `CONVERT C: /FS:HPFS` auf
  dem 386SX mit 2 MB „Zu wenig Arbeitsspeicher“): beim Neustart läuft
  die Umwandlung ohne Auslagerungsdatei (sie läge auf C:), frei waren
  mit 2 MB nur 385 KB. UHPFS holte für die beiden Bitmaps „benutzt“
  immer ganze 64-KB-Segmente, dazu 4 × 64 KB Puffer – zusammen 384 KB.
  Seitdem richten sich die Bitmap-Segmente nach den Bändern des
  Laufwerks (`bm_seg` in task_uhpfs.c, 2 KB je 8 MB, auch für CHKDSK
  und FORMAT): bei 63 MB 2 × 16 statt 2 × 64 KB. Mit 2 MB reicht der
  Speicher damit für Laufwerke bis etwa 250 MB. Die Meldung war beim
  Nachstellen kaum zu sehen, weil CMD danach sofort neu startet. In QEMU
  geprüft: 2 MB, C: 63 MB beim Neustart umgewandelt (`hpfsck.py` 0
  Fehler), 16 MB mit 300 MB (zweites Bitmap-Segment nur teilweise):
  CONVERT, CHKDSK und FORMAT /FS:HPFS, `hpfsck.py` 0 Fehler.
- **SETUP**: auf dem Bildschirm „Setup ist bereit“ wechselte F4 das
  Dateisystem (FAT bleibt / HPFS); seit 17.12.2026 ist es der Eintrag
  „in HPFS umwandeln“ der Dateisystem-Liste wie bei Windows NT
  (`docs/EXT-SCHREIBEN.md` „SETUP: Dateisystem wählen“). Mit HPFS richtet SETUP wie bisher
  auf FAT ein (SYS, alle Disketten) und ruft danach `CONVERT X:
  /FS:HPFS /AUTO` vom Ziel aus auf (COMSPEC zeigt dafür aufs Ziel, dort
  liegen nach Diskette 4 `UHPFS.EXE`, `HPFS.IFS`, `HPFSBOOT.BIN`);
  `IFS=HPFS.IFS` steht danach aktiv in der CONFIG.SYS. Schlägt die
  Umwandlung fehl, bleibt AT-DOS auf FAT eingerichtet.
- **SETUP auf eine HPFS-Partition aus FDISK** (15.12.2026, vom Nutzer
  in 86Box gemeldet: „UHPFS.EXE fehlt“, SETUP fragte immer wieder):
  `HPFS.IFS`, `UHPFS.EXE`, `HPFSBOOT.BIN` (und `UEXT.EXE` für FORMAT
  /FS:EXT2 von der Notfalldiskette) liegen jetzt auf Diskette 1, dafür
  `CACERT.PEM` auf Diskette 5. SETUP lädt `HPFS.IFS` beim Start
  (`DosLoadDriver` mit `DRVL_IFS`), formatiert die leere 07h-Partition
  mit `FORMAT /Q` (-> UHPFS), das Laufwerk geht danach an das Modul
  (`mod_refit`), und SETUP richtet direkt auf HPFS ein (SYS mit
  HPFSBOOT.BIN; `IFS=HPFS.IFS` aktiv, sonst nur als REM). Ein schon
  auf HPFS eingerichtetes AT-DOS lässt sich so auch aktualisieren.
  Geprüft in QEMU (Programmlogik): 1 GB, Typ 07h, alle fünf Disketten,
  Start von HPFS, CHKDSK und `hpfsck.py` sauber; Gegenprobe leere
  FAT16-Partition: `IFS=HPFS.IFS` nur als REM, `fsck.fat` sauber.
- **Buchstaben in Plattenreihenfolge** (17.12.2026, vom Nutzer in 86Box
  gemeldet: Setup-Diskette von `test-6.6`, AIC7XXX, HPFS auf Einheit 0,
  FAT16 auf Einheit 1 – C: fehlte, mit `IFS=HPFS.IFS` kam HPFS als E:
  hinter FAT und Wechselplatte). Ursache: die IFS=-Zeile kommt nach den
  Plattentreibern (BASEDEV=), `mount_mods` hängt HPFS danach hinten an.
  Jetzt sucht `cfg_hpfs_line` (cfgboot.c) vorab eine aktive Zeile
  `IFS=...HPFS.IFS`; `cfg_hpfs_mod` lädt das Modul dann vor allen
  Treibern (wie beim Start von HPFS, dort bisher nach BASEDEV=), und
  jeder Plattentreiber hängt FAT- und HPFS-Partitionen seiner Einheiten
  der Reihe nach ein. Nicht im Notstart (F5) und mit F8, `[MENU]`-
  Abschnitte beachtet die Suche nicht. Diskette 1 hat die Zeile aktiv
  (build.sh `config.fd`), die Festplattenabbilder als REM; SETUP
  schreibt sie aktiv, wenn es ein HPFS-Laufwerk gibt (Ziel oder Daten,
  `hpfs_vol`), sonst als REM. Startet man von FAT mit aktiver Zeile und
  HPFS auf einer anderen Platte, ändern sich dadurch die Buchstaben
  (Reihenfolge der Platten statt FAT zuerst). Geprüft: QEMU (Diskette 1
  mit HPFS an IDE 0 und FAT an IDE 1: C: HPFS; Start von HPFS und von
  FAT; Setup von fünf Disketten auf HPFS und auf FAT, Neustart),
  86Box 386DX/40 4 MB AHA-154xC (Diskette 1: C: HPFS Einheit 0, D:
  FAT16 Einheit 1, CHKDSK C:; Start von HPFS über das SCSI-BIOS).
- **Buchstaben auch für ext und exFAT in Plattenreihenfolge** (6.9,
  29.12.2026, vom Nutzer in 86Box gemeldet, P3B-F mit AIC7XXX: D: auf
  Einheit 1 wurde nach dem Wechsel zu ext E:, hinter der leeren
  Wechselplatte). Ursache wie bei HPFS am 17.12.: `EXT.IFS` und
  `EXFAT.IFS` laden nach den Plattentreibern, `mount_mods` hängt ihre
  Partitionen hinten an. Statt weitere Module vorzuziehen (der
  Vorladebereich ist knapp), ordnet jetzt `vol_order` (k2misc.c, ITEXT)
  sie am Ende der CONFIG.SYS an ihren Platz: nach Platte, dann
  Partition; Wechselplatten stehen an der Stelle ihrer Einheit, CDs
  dahinter. Der Buchstabe hängt damit nicht mehr am Dateisystem. Wer ext,
  exFAT oder HPFS (Zeile als `REM` oder später) vor weiteren FAT-Platten
  oder Wechselplatten hat, bekommt einmal andere Buchstaben
  (Entscheidung des Nutzers, 29.12.2026: „Ja, Plattenreihenfolge“); fest
  vergibt sie `MOUNT=Bezeichnung,X:`. `DEVLOAD` im Betrieb verschiebt
  nichts. Geprüft in QEMU (Programmlogik; IDE + LSI 53C895A mit Platte,
  Wechselplatte, CD): Start von HPFS und FAT16, zweite Platte FAT16,
  FAT32, HPFS, ext2, ext3, exFAT jeweils D:, dazu ext2/FAT16/HPFS auf
  einer Platte; Schreiben auf das verschobene ext2-Laufwerk, CHKDSK und
  `e2fsck -fn` sauber.
- **Buchstaben beim Start der Setup-CD, zweiter Fund** (23.12.2026, vom
  Nutzer gemeldet: Build 2312, P3B-F mit AIC7XXX – HPFS wieder nicht
  C:). `HPFS.IFS` stand beim Vorladen an letzter Stelle; mit den
  gewachsenen Treibern (englische Meldungen) und der größeren CONFIG.SYS
  war der Vorladebereich auf dem P3B-F vorher voll: „HPFS.IFS: nicht
  gefunden“, FAT16 von Einheit 1 wurde C:. In QEMU (639 KB
  konventionell) passte es gerade noch. Jetzt lädt `preload.c` eine
  aktive Zeile `IFS=HPFS.IFS` gleich nach BASEDEV= (und `ISO9660.IFS`)
  vor. Was nicht mehr passt, holt `cfg_drvpath` nun auch beim CD-Start
  nach: es hängt die CD dafür früher ein (vorher „nicht gefunden“).
  `tools/precheck.py` bricht den Bau ab, wenn CONFIG.SYS, BASEDEV=-
  Treiber, `ISO9660.IFS` und `HPFS.IFS` der Setup-CD nicht mehr in die
  88 KB passen, die auch bei 600 KB konventionell da sind (Stand 83.584
  Byte). Zweig 6.6 (6.6.1) ist nicht betroffen, dort passt alles.
  Geprüft: 86Box P3B-F 256 MB, AHA-2944UW, HPFS Einheit 0, FAT16
  Einheit 1, ZIP, SCSI-CD (Fehler mit Build 2312 nachgestellt, jetzt C:
  HPFS, D: FAT16, VMOUSE.SYS von der CD nachgeladen); QEMU CD-Start mit
  IDE, Start von FAT16 und von HPFS.
- **Neunter Bereich einer Datei** (18.12.2026, vom Nutzer in 86Box
  gemeldet: P3B-F, AHA-2940U mit Karten-BIOS, `test-6.6` Build 1961,
  HPFS 1 GB auf Einheit 0 – nach „AT-DOS 6.6 wird geladen (HPFS)“ stand
  alles, auch Strg+Alt+Entf; CHKDSK von Diskette: `C:\ATDOS.SYS`
  „Bereiche nicht lückenlos“). Ursache in `HPFS.IFS` `do_write`: Braucht
  eine Datei ihren neunten Bereich, legt `add_ext` einen Anode an – dessen
  `alloc_run` überschreibt `S->got`, und `do_write` zählte danach 1 statt
  der Länge des neuen Bereichs weiter (ebenso beim nächsten Anode). Die
  folgenden Bereiche standen an falschen Dateisektoren; der Bootblock
  liest die Bereiche nur nacheinander und lud den Kernel verschoben.
  Behoben: `do_write` merkt sich die Länge vor `add_ext`. Der Bootblock
  prüft außerdem, dass die Bereiche lückenlos sind, und meldet sonst
  „HPFS beschädigt“ statt in einen kaputten Kernel zu springen. Eine so
  beschädigte Datei behebt `CHKDSK /F` nicht: löschen und neu schreiben
  (beim Kernel `DEL C:\ATDOS.SYS`, dann `SYS C:` von Diskette).
  Geprüft: QEMU (120 Dateien à 2 KB anlegen, jede zweite löschen,
  ATDOS.SYS kopieren: alter Stand `hpfsck.py` „Bereich bei 194 statt
  198“, neuer Stand 63 Bereiche mit Anodes sauber; ATDOS.SYS so
  zerstückelt startet), 86Box P3B-F 256 MB mit AHA-2940U und Karten-BIOS
  (Start von zerstückelter ATDOS.SYS; mit der alten, lückenhaften
  Fassung „HPFS beschädigt“).
  Dazu (Wunsch des Nutzers, 18.12.2026, wie OS/2 OS2KRNL): SYS schreibt
  `ATDOS.SYS` auf Platten am Stück – alte Datei löschen, neue mit
  DosNewSize auf volle Größe (`IFSM_PREALLOC` 24h, HPFS.IFS belegt einen
  freien Lauf, FAT/exFAT stellen den Belegungszeiger darauf), dann die
  Daten. Geprüft in QEMU: HPFS-Platte mit ATDOS.SYS in 63 Bereichen,
  `SYS A: C:` von Diskette 1 -> ein Bereich, `hpfsck.py` sauber, Start
  davon; FAT16-Platte, Anfang mit 47-Cluster-Lücken durchlöchert ->
  ATDOS.SYS in einem Lauf (mshowfat), `fsck.fat` sauber, Start davon.
  exFAT nur übersetzt (`EXFAT_RW`), ext unverändert.
- Geprüft in QEMU (Programmlogik): FAT12 (7 MB), FAT16 und FAT32
  (40 MB, 620 Dateien, 600 lange Namen in einem Verzeichnis, tiefe
  Ordner, Umlaute, eine zerstückelte Datei) -> HPFS: `hpfsck.py`
  sauber, Linux 6.8 `check=strict` hängt ein, md5 aller Dateien gleich,
  Typ 07h. HPFS -> FAT16 und FAT32 (aus umgewandelten Laufwerken und
  aus `atdos-hpfs.img` mit 292 Dateien): `fsck.fat` sauber, md5 aller
  Dateien gleich, AT-DOS startet vom umgewandelten FAT16. Startlaufwerk
  über AUTOCHK.LST hin und zurück (FAT16 -> HPFS -> FAT16, nach jedem
  Schritt davon gestartet). SETUP mit F4 = HPFS über alle vier
  Disketten auf eine leere FAT16-Partition, danach Start von HPFS.
  86Box (Start über BIOS): `asus386` 386DX/40 4 MB, Platte am
  AHA-154xC – Startlaufwerk FAT16 -> HPFS -> FAT16 über AUTOCHK.LST,
  jeweils davon gestartet, `fsck.fat` danach sauber.
  Testfalle: QEMU rät die Plattengeometrie aus der Partitionstabelle –
  endet die Partition nicht auf einer Zylindergrenze (mtools), rät es
  falsch und der Bootblock liest daneben („HPFS beschädigt“); mit
  FDISK angelegte Platten oder fester Geometrie (`-device
  ide-hd,cyls=,heads=,secs=`) starten.

## Idee 7.0: FAT als Modul aus dem Kernel (09.12.2026)

Wunsch des Nutzers (09.12.2026, nur als Idee festhalten, kein Code):
Wenn HPFS über den Micro-FSD startet, könnte auch FAT aus dem Kernel
heraus und ein ladbares Modul werden – wie `FASTFAT.SYS` bei NT oder
die IFS bei OS/2 2.x (dort ist auch FAT nur noch ein Dateisystem neben
HPFS). **6.6 bleibt, wie es ist:** `fat.c` (rund 3.000 Zeilen) gehört
weiter zum Kernel; das Herauslösen ist ein Kandidat für 7.0, das
Dateisysteme ohnehin neu als 32-Bit-Module bekommt.

Vorteile: der Kernel kennt kein Dateisystem mehr (heute ist `fat.c` die
Ausnahme von der Regel „nur über `struct ifs_driver`“); FAT, FAT32,
HPFS und später NTFS hängen an derselben Schnittstelle; wer von HPFS
oder NTFS startet, lädt FAT nur bei Bedarf (Disketten, USB-Sticks).

Was heute fest an `fat.c` hängt und die Modulschnittstelle dafür
mitbringen müsste (`include/ifsmod.h` würde deutlich breiter):

- **Start**: `hdboot.asm`/`fat32boot.asm` und der FAT-Leser in
  `preload.c` (Real Mode) bleiben – sie sind der „Micro-FSD“ für FAT.
  Das Modul muss wie `HPFS.IFS` vorgeladen und vor dem Einhängen der
  Partitionen da sein; Disketten, `blkmnt.c` (heute `fat_driver` als
  Vorgabe für alles, auch Unformatiertes) und `find_boot_vol` dürfen
  FAT nicht mehr voraussetzen.
- **Loop/DriveSpace** (`loop.c`): `ifs_bmap` für die Extent-Liste und
  das Erkennen von CVF-Dateien fragen heute `vol[].drv == &fat_driver`;
  das innere FAT der DoubleSpace-/DriveSpace-Laufwerke läuft über
  `fat.c`. Braucht BMAP als Modulbefehl (für HPFS ohnehin sinnvoll) und
  ein FAT-Modul, das auch das innere Laufwerk bedient.
- **Auslagerungsdatei** (`swap.c`): heute FAT oder Modul mit
  Startsektor; braucht ebenfalls BMAP (feste Sektoren, kein
  Dateisystemaufruf beim Auslagern).
- **DOS-Box** (`dem.c`): INT 25h/26h über `fat_abssec`, `fat_geom` für
  die Laufwerksangaben (DPB, 7302h/7303h) – das DEM fragt dann das
  Modul nach Geometrie und absoluten Sektoren.
- **Werkzeuge**: CHKDSK/FORMAT/CONVERT laufen schon heute über
  `UFAT*.EXE` und `DosOpenDrive` – unberührt.
- **Kernelsperren** (`fat_ctx`, `docs/BIGLOCK.md`): der Kontext je Task
  wandert ins Modul; 7.0 ist ohnehin wiedereintrittsfest geplant.

Vorbild aus der Zeitlinie: OS/2 2.0 hat FAT im Kernel behalten und nur
HPFS als IFS geladen; NT 3.1 hatte FAT von Anfang an als eigenen
Treiber. AT-DOS 7.0 ginge den NT-Weg.

**Rückport nach 6.x vorgesehen** (Nutzer, 09.12.2026: „Ich könnte mir
ein Backport von 7 auf 6 das noch vorstellen“): erst in 7.0 bauen, die
Modulschnittstelle (BMAP, Geometrie/absolute Sektoren für das DEM,
Vorgabe-Dateisystem für Disketten) aber so schneiden, dass sich ein
`FAT.IFS` auf 16 Bit/Watcom zurückführen lässt – wie die übrigen
7.0-Teile. In 6.x gewinnt das Herauslösen zugleich Platz in `_TEXT`
(voll) und in DGROUP des Kernels.

### FX 2 für Module (12.12.2026)

Auftrag des Nutzers (12.12.2026: „zuerst aufräumen und auf fx2
umstellen. Keine halben Sachen“), Entscheidung 3 unten. Alle vier
IFS-Module (`ISO9660.IFS`, `HPFS.IFS`, `EXT.IFS`, `EXFAT.IFS`) sind
jetzt FX 2: Code und Daten in getrennten Segmenten, je bis 64 KB.
Gerätetreiber (`.SYS`) bleiben FX 1 – der Lader kann beides, sie lassen
sich einzeln umstellen, wenn einer eng wird (Vorsicht bei ISA-Busmastern:
was sie per DMA lesen, liegt in DS, nicht im Code – unverändert).

- **Bau** (`build.sh`): `dcrt0.asm` mit `-DFX2` als `dcrt0x.o`:
  `CGROUP` = `_TEXT` (Kopf „DRV1“ + Einsprung bei 0) und `ITEXT` (Klasse
  `ICODE` hinter dem Code), `DGROUP` = `BEGDATA` (align 16, 4 Byte, damit
  kein Objekt der Daten den Offset 0 = NULL bekommt), CONST, CONST2,
  _DATA, _BSS. Gelinkt wie Programme als DOS-EXE (`format dos`,
  gruppenrelative Offsets, `DLINK`), `mkfx.py --driver` erkennt den
  MZ-Kopf und schreibt FX 2 (bricht bei Segment-Relokationen ab, prüft,
  dass DGROUP auf dem Paragraphen hinter dem Code liegt).
- **Kernel** (`load_image`, `load_driver`, `drv_unload`): FX 2 mit
  `FX_FLAG_DRIVER` lädt die Daten wie bisher in Seiten unter 16 MB
  (`mem_alloc_low`, BSS genullt) und den Code mit `drv_cload` in eigene
  Seiten; SCRATCH2 zeigt danach auf den Code, dort prüft `load_driver`
  den Kopf. Programme teilen ihren Code weiter über den Programmbereich,
  Treiber nie. Deskriptoren, Kürzen nach INIT und Freigeben in
  `kernel/modfs.c` (KTEXT5): `drv_desc`, `drv_trim` (FX 1: beide
  Deskriptoren, FX 2: nur Code), `drv_free` (FX 2: Code- und
  Datenseiten). Größen kommen aus den Grenzen der GDT-Einträge, nichts
  wird zusätzlich gemerkt; FX 2 erkennt man daran, dass Code- und
  Datenbasis verschieden sind. `mem_detail` (MEM) zählt die Codeseiten
  mit. Das volle `_TEXT` wurde dabei 96 Byte kleiner (65.364 Byte).
- **Regel für Module**: CS und DS haben verschiedene Basen – kein Code
  darf Daten über CS lesen oder Codeadressen als Datenoffsets nehmen
  (Watcom ohne `-zc` tut das nicht; Sprungtabellen liegen im Code und
  werden über CS gelesen, das passt). Startcode in `ITEXT` steht hinter
  `_TEXT` in CGROUP; Watcom setzt Sprungtabellen eines `switch` dort
  relativ zu ITEXT statt zur Gruppe (Lehre in CLAUDE.md) – in ITEXT
  `switch` meiden. Heute hat kein IFS-Modul Startcode in ITEXT.
- **Größen** (Code / Daten + BSS): ISO9660 6.864 / 9.129, HPFS 20.448 /
  27.257, EXT2 34.192 / 12.126, EXFAT 8.432 / 9.500 (mit `EXFAT_RW`
  16.384 / 9.508). EXT2 hat damit wieder 31 KB Luft im Code.
- **Prüfung** (QEMU, 16 MB): Start von HPFS (`atdos-hpfs.img`), XCOPY
  von 142 Programmen auf C:, lange Namen, Löschen, Umbenennen, `FC /B`,
  CHKDSK (UHPFS) „Keine Fehler“, `hpfsck.py` sauber; ext2 und ext3 je
  XCOPY 142 Dateien, MD/RD, REN, DEL, Kopie von der CD, danach `e2fsck
  -fn` sauber und alle 141 Dateien mit `cmp` gleich; exFAT mit
  `EXFAT_RW=1` dasselbe, CHKDSK (UEXFAT) „Keine Fehler“, `fsck.exfat -n`
  sauber; CD über ISO9660 (DIR, COPY); `DEVLOAD /U` aller drei IFS, MEM
  zeigt den Speicher zurück, `DEVLOAD EXT.IFS`/`ISO9660.IFS` hängt die
  Laufwerke wieder ein. 86Box (386DX/40, 4 MB, AHA-154xC): Start von
  HPFS mit demselben Test, CHKDSK und `hpfsck.py` sauber; ext3 als D:
  (XCOPY, REN, DEL, RD, Kopie von der CD, `FC /B`) mit `e2fsck -fn`
  sauber. Dabei gesehen, mit dem alten FX-1-Kernel genauso (nicht Folge
  der Umstellung): nach `DEVLOAD /U EXT.IFS` stand im ext3-Journal noch
  eine Transaktion – behoben (12.12.2026: `drv_unload` rief `ifs_clean`
  nur für FAT-Laufwerke, Module bekamen kein `IFSM_STATE` 0; jetzt für
  alle, QEMU und 86Box 386DX/AHA-154xC: `needs_recovery` danach weg).
  `DEVLOAD EXT.IFS` hängte die Partition am AHA-154xC nicht wieder ein;
  Ursache (12.12.2026, nachgestellt in 86Box 386DX/40, 4 MB, AHA-154xC
  mit 64-MB-ext3 an ID 1): das stehengebliebene Journal ließ sich nicht
  nachspielen – bei 4-KB-Blöcken (`s_first_data_block` 0) liegt der
  Superblock in Block 0, und das Nachspielen hielt Block 0 für ungültig;
  die Prüfung des Moduls schlug fehl, das Laufwerk blieb weg (auch beim
  Start nach einem Absturz). Behoben in `j_walk`; mit 1-KB-Blöcken trat
  es nie auf (daher in QEMU nicht gesehen). Geprüft in QEMU und 86Box:
  dasselbe Abbild meldet „Journal nachgespielt“, `FC /B` gleich,
  `e2fsck -fn` sauber.

## Entscheidungen des Nutzers (09.12.2026)

1. **HPFS kommt mit 6.6**, wenn möglich (Stufen 0–3).
2. **Linux-HPFS nur als Nachschlagewerk**, eigener 16-Bit-Code; AT-DOS bleibt GPL-2.0-or-later.
3. **IFS-Module als FX 2** (Code und Daten getrennt): ja – umgesetzt
   am 12.12.2026 („FX 2 für Module“ oben).
4. **Kurznamen für die DOS-Box erzeugen**: ja.
5. **7.0: NTFS** als Haupt-Dateisystem und Startlaufwerk, JFS nur lesend.
6. **Rückport nach `5.x`**: ja, nach 6.6 wie die übrigen Rückporte –
   OS/2 1.2 hatte HPFS auf dem 286. Dieselbe Quelle mit `-2`
   (HPFS.IFS, UHPFS.EXE), Bootblock nur mit 286-Befehlen (wie
   `hdboot.asm`), Merkliste „Beim nächsten Rückport mitnehmen“ in der
   CLAUDE.md von `5.x`. Code daher 286-tauglich halten (kein `cpu 386`
   ohne `#ifdef CPU386`). Zu prüfen auf `5.x`: FX 2 für Module, DevHlp
   Block schreiben und `bmap` gibt es dort ggf. noch nicht; Speicher
   auf dem SCAT knapper.

Quellen: EDM2 „IFS – Remote IPL / Bootable IFS“, Linux `fs/hpfs/hpfs.h`
und `fs/jfs/jfs_filsys.h` (Stand master, SPDX-Zeilen geprüft),
Netlabs OpenJFS-Wiki, Linux `fs/ntfs3`, ntfs-3g (SPDX/Köpfe geprüft), Wikipedia „JFS (file system)“, Linux
Documentation/filesystems/hpfs.rst.

## Platten bis 64 GB (31.12.2026)

Gemeldet aus einer VM mit 60-GB-Platte: SETUP und FORMAT lehnten HPFS über
32 GB ab. Die Grenze saß nur in `UHPFS.EXE` (Tabelle der Segmente, in denen
je Sektor ein Bit „benutzt“ steht); `HPFS.IFS`, Bootblock und Dateiformat
rechnen mit 32-Bit-Sektornummern und brauchten dafür keine Änderung.

- FORMAT, CHKDSK und UGROW gehen jetzt bis 64 GB (weniger ein Sektor), so
  weit wie OS/2. CONVERT FAT -> HPFS bis 62 GB: es braucht zwei solche
  Tabellen, und ein Task hat 512 LDT-Plätze. SETUP bietet HPFS darüber nicht
  mehr an und zeigt den freien Platz auch über 4 GB richtig.
- Arbeitsspeicher: 1 MB je 4 GB Plattengröße, bei 64 GB also 16 MB (Speicher
  und Auslagerungsdatei zusammen). Mit 16 MB RAM geht es, mit 4 und 8 MB meldet
  FORMAT „Zu wenig Arbeitsspeicher“, ohne etwas zu schreiben.
- Freien Platz zählen (`count_free` in `ifs/hpfs.c`, einmal je Einhängen, beim
  ersten `DIR`) liest die zwei benachbarten Bitmaps zweier Bänder auf einmal:
  60 GB an AHCI in QEMU rund 3 statt 21 s.
- Bitmaps anlegen und vergleichen sowie das Merken langer Bereiche gehen
  byteweise statt Bit für Bit.

Geprüft in QEMU (Programmlogik) mit `tests/durchsicht/ifs/gross.sh`: 60 GB an
IDE und AHCI, 64 GB weniger ein Sektor (Verzeichnisband und Dateien hinter
32 GB, zurückgelesen und verglichen) und ein Sektor zu viel (abgelehnt), dazu
`tools/hpfsck.py`; SETUP von der CD auf 60 GB an AHCI samt Start davon; mit
`gross2.sh` Start mit `ATDOS.SYS` hinter 32 GB, CONVERT von FAT32 und UGROW
von 20 auf 60 GB.
