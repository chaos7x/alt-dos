# exFAT als Startlaufwerk (Konzept, 11.12.2026)

Frage des Nutzers (11.12.2026): „Kann man von exFAT auch booten?
Grundsätzlich?“ – Antwort: ja. exFAT hat wie FAT einen Startbereich mit
Ladecode, nur benutzt ihn kaum jemand (Windows startet nicht von exFAT,
UEFI verlangt nur FAT). Für AT-DOS ist der Weg fast vollständig
vorhanden, weil der Start von HPFS (`docs/HPFS-NTFS.md`, Stufe 3) die
Bausteine schon gelegt hat: Micro-FSD im Bootblock, Weiche in
`preload.c`, Plattenmodule (`IFS_CLASS_DISK`), `find_boot_vol` für
Modul-Laufwerke. Ein Startlaufwerk muss beschreibbar sein
(Auslagerungsdatei, Registry, GUI.LOG, CHKDSK beim Start) – das
Schreiben in `EXFAT.IFS` gibt es seit 11.12.2026 (mit `UHCI.SYS` für
USB-Sticks, `docs/DATEISYSTEME.md`), wegen der Patente aber nur hinter
einem Bauschalter (unten).

Der Start selbst ist seit 17.12.2026 umgesetzt (Wunsch des Nutzers:
„bau auch den bootcode für exFat mit ein, den lokalen Treiber (rw) hab
ich ja noch“) – Abschnitt „Umgesetzt (E3)“ unten. Wie vorgesehen
schreibt ihn nur der Bau mit `EXFAT_RW`.

## Umgesetzt (E3, 17.12.2026)

- **`boot/exfatboot.asm`** (286-Code): Sektor 0 (Code ab Byte 120,
  Sprung `EB 76 90`) verlegt sich nach 0000:B000, lädt die Sektoren 1–8
  nach D000h und schiebt sie **ohne** die Kennungen `00 00 55 AA` nach
  B200h zusammen – der Code muss nirgends über sie springen. Gebaut in
  zwei Schritten aus einer Datei: `exfatflat.bin` (Sektor 0 + Micro-FSD
  am Stück, so wie im Speicher), `-DPACK` macht daraus `exfatboot.bin`
  (= `EXFATBOO.BIN`, 4.608 Byte, je 508 Byte + Kennung). Micro-FSD gut
  1,2 KB von 4.064: Eintragsgruppen 85h/C0h/C1h, Namen UTF-16 ohne
  Groß/Klein für a–z, FAT-Kette oder NoFatChain, ein FAT-Sektor
  Zwischenspeicher, Stamm, `\DOS\SYSTEM`, `\DOS`; `mu_open`/`mu_read`
  bei B200h wie HPFS. Gelesen wird bis DataLength (nicht nur bis zur
  gültigen Länge). Nur 512-Byte-Sektoren, eine FAT, Cluster bis 32 MB.
  Steht im Startsektor kein PartitionOffset (mkfs.exfat lässt 0 bei
  Abbildern), nimmt der Startcode den MBR-Eintrag aus DS:SI und trägt
  ihn in die Kopie bei 7C00h ein.
- **Weiche**: `boot_mufs` = 3 (preload.c erkennt `"EXFAT"` bei Byte 3
  und die `MUFS`-Tabelle), Startsektor aus Byte 64, Seriennummer aus
  Byte 100; `EXFAT.IFS` wird vor allen Treibern geladen
  (`cfg_hpfs_mod`), `find_boot_vol` vergleicht Byte 100. Die Felder
  bleiben im Startsektor statt in der MUFS-Tabelle (anders als oben
  vorgeschlagen) – HPFS und ext behalten ihren Schein-BPB.
- **`IFSM_BMAP`** in `EXFAT.IFS` (auch ohne `EXFAT_RW`, es liest nur
  die Kette): Auslagerungsdatei, Loop, Panik-Abzug. Bis zur Größe, auch
  hinter der gültigen Länge (roh geschrieben, roh gelesen).
- **SYS** auf exFAT ruft `UEXFAT X: /BOOT:\DOS\SYSTEM\EXFATBOO.BIN`:
  Sektor 0 nur Byte 0–2 und 120–509 (Felder des Datenträgers bleiben),
  Sektoren 1–8, Prüfsumme in Sektor 11 neu, Kopie ab Sektor 12.
  `/BOOT` und `EXFATBOO.BIN` (Diskette 5) gibt es nur mit `EXFAT_RW`;
  ohne meldet UEXFAT „abgeschaltet“, SYS dann „exFAT-Start nur in der
  Fassung mit Schreiben“. FORMAT /FS:EXFAT /S fehlt weiter
  (kein FORMAT für exFAT). SETUP bietet exFAT bewusst nicht an
  (Entscheidung des Nutzers, 17.12.2026: wegen der Patente kein
  Setup-Ziel).

Geprüft in QEMU (Bau mit `EXFAT_RW=1`): mkfs.exfat-Partition (Typ 07h,
PartitionOffset 0), von FAT aus `SYS D: /A`, danach Start nur von der
exFAT-Platte: C: = „Partition 1, EXFAT“, 8-MB-Auslagerungsdatei über
BMAP, DIR, COPY/COMP, MD, langer Name, MEM, CHKDSK C:; `fsck.exfat -n`
danach sauber (Prüfsumme und Kopie des Startbereichs stimmen). 86Box:
386DX/40 4 MB (asus386) am AHA-154xC (CHS-Weg, PartitionOffset 0 ->
Eintrag aus dem MBR) und P3B-F am Board-IDE mit der Partition bei
Sektor 17.000.000 (INT 13h/42h): Start, COPY/COMP, CHKDSK C:,
Auslagerungsdatei (asus386), Herunterfahren; `fsck.exfat -n` sauber.
Die Dateien des RW-Baus legt die Sitzung für den Nutzer in den
Projektdateien ab (`exfat-rw`), nicht ins Repository.


## Bauschalter `EXFAT_RW` (Entscheidung des Nutzers, 11.12.2026)

„Wir können es ja bauen, aber noch nicht ausliefern?“ – „Dann der
Schalter.“ Der Schreibteil bleibt im Quelltext auf `main`, wird aber
nur mit `EXFAT_RW=1 ./build.sh` übersetzt (`-DEXFAT_RW`):

- `ifs/exfat.c`: Belegung, Bitmap, FAT-Ketten, NoFatChain-Umwandlung,
  Eintragssätze schreiben, NameHash, VolumeDirty (`IFSM_STATE`) nur mit
  `EXFAT_RW`; ohne ist `wok` immer 0 – Schreibaufträge enden mit
  „Datenträger ist schreibgeschützt“, beim Laden steht „(nur lesend)“.
  `EXFAT.IFS` 8,9 statt 16,9 KB.
- `apps/task_uexfat.c`: `/F` nur mit `EXFAT_RW` (`fix` ist sonst die
  Konstante 0, die Reparaturzweige fallen beim Übersetzen weg); ohne
  meldet UEXFAT „/F ist in dieser Fassung abgeschaltet“ und prüft nur.
- Abbilder, Disketten und CI-Releases werden ohne Schalter gebaut, sind
  also nur lesend. Vor der Umstellung (Commits 036497a bis zum
  Schalter) bauten die Releases schreibend; der Nutzer hat sich dieses
  Release gesichert. Fertige RW-Dateien liegen nur privat bei ihm.
- Wenn die US-Patente abgelaufen sind (letztes 14.04.2028, Tabelle
  unten), wird `EXFAT_RW` Standard bzw. der Schalter entfällt.

Geprüft in QEMU (reine Programmlogik): RW-Bau schreibt wie vorher (MD,
COPY in Stamm und Unterverzeichnis, CHKDSK /F, `fsck.exfat -n`
sauber); Bau ohne Schalter mit derselben Platte: DIR/TYPE gehen,
COPY/DEL melden „schreibgeschützt“, MD „kann nicht erstellt werden“,
CHKDSK /F prüft nur – Abbild danach Byte für Byte unverändert (md5).

## Was heute da ist (Ist-Stand `main`)

| Baustein | Stand | Für den Start nötig |
|---|---|---|
| `EXFAT.IFS` (`ifs/exfat.c`) | liest: FAT 32 Bit, Eintragsgruppen 85h/C0h/C1h, NoFatChain, gültige Länge, Bezeichnung, Bitmap für freien Platz; 8.3-Ersatznamen über `modutil.h`; Seriennummer (Byte 100) über `IFSM_LABEL`; schreibt mit `EXFAT_RW` (Bitmap, NoFatChain/FAT, SetChecksum, NameHash, VolumeDirty über `IFSM_STATE`) | `IFSM_BMAP` (Auslagerungsdatei) |
| `UEXFAT.EXE` | CHKDSK (Bootbereich mit Prüfsumme, Sätze, Ketten, Bitmap), `/F` nur mit `EXFAT_RW` | FORMAT |
| Micro-FSD-Schnittstelle | `"MUFS"` bei 0000:B200, `mu_open`/`mu_read` (`boot/hpfsboot.asm`) | dieselbe Schnittstelle, eigener Leser für exFAT |
| `preload.c` | Weiche nur für HPFS (`"HP"` bei Byte 54, `boot_hpfs`, Startsektor/Seriennummer aus dem FAT-artigen BPB) | allgemeine Weiche, exFAT hat keinen BPB |
| `config_sys` | lädt `HPFS.IFS` vor den DEVICE=-Zeilen (`cfg_hpfs_mod`) | Name des Moduls aus dem Bootblock statt fest |
| `find_boot_vol` | Startsektor + Seriennummer, auch Modul-Laufwerke | unverändert |
| Partitionstyp | 07h geht an die Module (`IFSM_PROBE`); exFAT erkennt sich an `"EXFAT   "` bei Byte 3 | unverändert |
| SYS, FORMAT, SETUP | HPFS über `HPFSBOOT.BIN`, `UHPFS.EXE`, Dateisystem-Liste in SETUP | dasselbe Muster für exFAT |

## Der Startbereich von exFAT (Spezifikation, Microsoft 2019)

Die ersten 12 Sektoren sind der Hauptstartbereich, die nächsten 12 eine
Kopie:

| Sektor | Inhalt | Ladecode |
|---|---|---|
| 0 | Startsektor: Sprung, `"EXFAT   "`, Bytes 11–63 null (kein BPB!), ab 64 PartitionOffset (64 Bit), VolumeLength, FatOffset, ClusterHeapOffset, ClusterCount, FirstClusterOfRootDirectory, VolumeSerialNumber (100), VolumeFlags (106), BytesPerSectorShift (108), SectorsPerClusterShift (109), NumberOfFats (110) | 390 Byte (Offset 120–509), 55AAh am Ende |
| 1–8 | erweiterte Startsektoren | je 508 Byte, die letzten 4 Byte fest `00 00 55 AA` |
| 9 | OEM-Parameter | – |
| 10 | reserviert | – |
| 11 | Prüfsumme: 32-Bit-Summe über Sektor 0–10 (ohne VolumeFlags und PercentInUse), den ganzen Sektor wiederholt | – |

Platz für Ladecode also 390 + 8 × 508 = **4.454 Byte** – halb so viel
wie der HPFS-Bootblock (8 KB), aber der exFAT-Leser ist einfacher: kein
B-Baum, nur lineare Verzeichnisse und eine FAT-Kette.

Zwei Fallen:

- **Prüfsumme**: Linux (seit 5.8, „Invalid boot checksum“) und Windows
  hängen ein Volume mit falscher Prüfsumme nicht ein. Wer den Ladecode
  schreibt (SYS, `tools/sysboot.py`), muss Sektor 11 neu berechnen – in
  beiden Startbereichen.
- **Signaturen mitten im Code**: jeder erweiterte Startsektor endet auf
  `00 00 55 AA`. Der Assembler-Code wird je Sektor angeordnet
  (`times 508-…`, `dd 0xAA550000`) und springt über die 4 Byte; Linux
  warnt bei falscher Signatur.

## Vorschlag Startweg

**1. Bootblock `boot/exfatboot.asm`** (286-Befehle wie `hpfsboot.asm`,
Rückport 5.x). Sektor 0 verlegt sich nach 0000:B000 und lädt die
Sektoren 1–8 dahinter (B200h–C1FFh) – derselbe Bereich wie bei HPFS,
der bis zum Ende von CONFIG.SYS frei ist. Lesen wie `hpfsboot`: CHS
über INT 13h/08h, hinter Zylinder 1023 INT 13h/42h. Startsektor der
Partition aus PartitionOffset (Byte 64); steht dort 0 (manche
Formatierer), aus DS:SI des MBR, sonst Fehlermeldung. Der Micro-FSD:

- prüft BytesPerSectorShift = 9 (nur 512-Byte-Sektoren, wie überall im
  Kernel) und NumberOfFats = 1 (TexFAT mit zwei FATs: ablehnen),
- liest den Stamm ab FirstClusterOfRootDirectory sektorweise entlang
  der FAT-Kette (Cluster bis 32 MB groß – nie ganze Cluster puffern),
- sucht in Stamm, `\DOS\SYSTEM`, `\DOS` wie `hpfsboot`: Eintragsgruppe
  85h, Stream C0h (Startcluster, Länge, NoFatChain), Namen C1h in
  UTF-16; Vergleich ohne Groß/Klein nur für a–z (die Systemdateien
  heißen ASCII), also keine Großbuchstaben-Tabelle im Bootblock,
- liest Dateien zusammenhängend (NoFatChain) oder entlang der FAT,
  nie über die gültige Länge hinaus, und lädt `ATDOS.SYS` nach 1000:0000.

Schätzung 2,5–3,5 KB Code – passt in 4,4 KB, aber knapper als bei HPFS.
Reicht es nicht, lädt der Startcode eine zweite Stufe aus einer Datei
(wie NTLDR); das wäre Plan B.

**2. Allgemeine Weiche statt `boot_hpfs`.** Die `"MUFS"`-Tabelle bei
B200h bekommt Startsektor, Seriennummer und den Modulnamen in
Verzeichnisform (`"EXFAT   IFS"`, `"HPFS    IFS"`) dazu; `preload` und
`cfg_hpfs_mod` lesen sie dort, statt BPB-Offsets zu kennen. HPFS zieht
mit um (alte HPFS-Bootblöcke ohne die Felder: Weg wie heute). Das hilft
später auch NTFS (7.0). Der Kernel bleibt ohne exFAT-Code im Real Mode.

**3. Einhängen.** Wie HPFS: `IFS=EXFAT.IFS` wird vorgeladen (auch ohne
Zeile), `IFSM_PROBE` nimmt die 07h-Partition, `find_boot_vol` findet
sie über Startsektor + Seriennummer, `vol_move` legt sie auf C:.

**4. Werkzeuge.** SYS schreibt den Ladecode aus `\DOS\SYSTEM\
EXFATBOO.BIN` (wie `HPFSBOOT.BIN`, Diskette 4) in beide Startbereiche
und rechnet die Prüfsummen neu; `FORMAT /FS:EXFAT /S`; SETUP mit exFAT
als dritter Wahl; `build.sh` baut `build/atdos-exfat.img`. Zum Prüfen der
Abbilder unter Linux: `mkfs.exfat`/`fsck.exfat` (exfatprogs) und der
Linux-Treiber – nur als Werkzeug, kein Code.

## Schreiben in `EXFAT.IFS` (seit 11.12.2026 umgesetzt, hinter `EXFAT_RW`)

Ursprünglicher Plan, inzwischen weitgehend so gebaut (Einzelheiten und
Abweichungen in `docs/DATEISYSTEME.md` „exFAT schreibend“; die
Großbuchstaben werden über `xup` statt aus der Tabelle des Datenträgers
gerechnet, andere Tabellen bleiben nur lesbar). Offen ist `IFSM_BMAP`.
exFAT-Eigenheiten:

- **Belegungs-Bitmap** (Eintrag 81h) ist maßgeblich, die FAT nur für
  Ketten. Belegen: Bitmap-Sektor im Modul puffern, sofort schreiben wie
  `fat.c`.
- **NoFatChain**: eine zusammenhängende Datei hat keine FAT-Einträge.
  Wächst sie und der nächste Cluster ist belegt, muss das Modul die
  ganze Kette nachträglich in die FAT schreiben (bei großen Dateien
  viele FAT-Sektoren) und das Bit löschen.
- **Prüfsumme der Eintragsgruppe** (SetChecksum, 16 Bit, im 85h-
  Eintrag): bei jeder Änderung an Länge, Zeit, Attribut oder Name neu
  rechnen; Gruppen können über eine Sektorgrenze gehen.
- **NameHash** (C0h): über den Namen in Großbuchstaben nach der
  **Großbuchstaben-Tabelle des Volumes** (Eintrag 82h, gepackt etwa
  5,8 KB). Ohne richtigen Hash findet Windows die Datei beim Suchen
  nicht. Die Tabelle bleibt gepackt im Modul und wird bei Bedarf
  durchsucht; damit stimmt auch der Vergleich ohne Groß/Klein (heute
  eigene Faltung in `modutil.h`).
- **VolumeDirty** (VolumeFlags Bit 1, außerhalb der Prüfsumme):
  beim Einhängen setzen, bei `ifs_shutdown` löschen – das ist der
  Anschluss an den Start-CHKDSK (`IFSM_CLEAN`). PercentInUse auf FFh
  (unbekannt) stellen, wie es die Spezifikation erlaubt.
- **Zeit**: 10-ms-Anteil und UTC-Versatz (Byte 22–24 der Gruppe) –
  der Versatz aus der Zeitzone (`TZ`), sonst „ungültig“.
- `IFSM_BMAP` (Auslagerungsdatei, Panik-Abzug, Loop): bei NoFatChain
  trivial, sonst entlang der Kette.
- Grenzen: Dateien bis 4 GB (FAPI), Volumes bis 2 TB (Sektornummern
  32 Bit), Cluster bis 32 MB ja, Sektoren nur 512 Byte.

Größe geschätzt (nicht gemessen): `EXFAT.IFS` von 7,2 auf 18–25 KB,
ein Segment reicht (FX 2 ist möglich, falls nicht). Daten: Verzeichnis-,
FAT-, Bitmap-Sektor (je 512 Byte) und die gepackte Großbuchstaben-
Tabelle – zusammen unter 8 KB, auf dem 386SX mit 2 MB unkritisch.

Prüfprogramm `UEXFAT.EXE`: CHKDSK gibt es (11.12.2026), FORMAT fehlt.
FORMAT muss eine Großbuchstaben-Tabelle schreiben – erzeugt aus den
Unicode-Daten (UnicodeData.txt, frei nutzbar), nicht abgeschrieben.
`tools/exfatck.py` wie `hpfsck.py` für die Abbilder beim Bauen.

## DOS-Box und lange Namen

Nichts Neues: die Box (ATDOSCM.SYS über den DEM, FreeDOS- und
MS-DOS-Abbilder über den Redirector) sieht exFAT wie HPFS über den
Kernel. Die 8.3-Ersatznamen (`LANGER~1.TXT`) liefert `modutil.h`
schon heute; mit Schreiben muss nur ein neu angelegter Name in der Box
sofort seinen Ersatznamen haben (Rückgabe wie bei HPFS). Ein Abbild,
das direkt per INT 13h auf die Partition geht, kann exFAT nicht lesen
– das gilt heute schon für HPFS.

## Lizenz und Patente

- **Spezifikation**: Microsoft hat sie im August 2019 veröffentlicht,
  „um konforme, verträgliche Umsetzungen zu ermöglichen“. Eigener Code
  nach der Spezifikation ist urheberrechtlich unbedenklich (so ist
  `exfat.c` heute schon entstanden).
- **Patente**: Microsoft hat die exFAT-Patente in das Open Invention
  Network (OIN) eingebracht; geschützt sind OIN-Mitglieder für die
  Pakete der „Linux System Definition“ (seit 2020 mit exFAT). Eine
  eigene Umsetzung in AT-DOS fällt **nicht** ausdrücklich darunter –
  für Geräte und Firmen verlangt Microsoft weiter Lizenzgebühren. Für
  ein nicht-kommerzielles GPL-Hobbyprojekt ist das Risiko gering, aber
  nicht null. Laufzeiten (US, laut Google Patents, dort als Annahme
  gekennzeichnet, Stand 11.12.2026; alle Priorität 2004/2006):

  | Patent | Inhalt | läuft ab | trifft |
  |---|---|---|---|
  | US 8,583,708 | Extensible file system | abgelaufen (31.01.2026) | – |
  | US 9,575,972 | zusammenhängende Belegung | abgelaufen (17.11.2025) | – |
  | US 8,321,439 | Namenssuche über NameHash | 09.03.2027 | Schreiben (Hash anlegen) |
  | US 9,122,695 | Kette verlängern: NoFatChain -> FAT-Einträge + Bit löschen | 23.05.2027 | Schreiben (E1) |
  | US 10,614,032 | Namenssuche über NameHash | 27.01.2028 | Schreiben |
  | US 9,639,554 | kritische/harmlose Einträge, Einhängen ablehnen | 14.04.2028 | auch Lesen (EXFAT.IFS heute) |

  Ab Mitte April 2028 sind die bekannten US-Familien frei. Europäische
  Gegenstücke (für Deutschland maßgeblich) nicht geprüft; ein deutsches
  Gericht hat 2013 ein Microsoft-FAT-Patent für nichtig erklärt.
  Folge: Bauschalter `EXFAT_RW` (oben). Das Lesen (US 9,639,554 berührt
  laut Anspruch 1 auch das Einhängen) bleibt in den Abbildern; der
  Nutzer hat das so hingenommen. `docs/FUNKTIONEN.md` vermerkt, dass die
  exFAT-Unterstützung nach der offenen Spezifikation entstand.
- **Vorlagen**: Linux `fs/exfat` (Samsung/Namjae Jeon, GPL-2.0-or-later
  laut SPDX – vor einer Übernahme prüfen) und exfatprogs (GPL-2.0) nur
  als Nachschlagewerk, eigener 16-Bit-Code. `fuse-exfat`
  (relan, GPL, Version vor Gebrauch prüfen) ebenso.

## Rechte auf exFAT (Idee für 7.x, 23.12.2026)

Der Nutzer möchte Rechte auch auf exFAT, ohne eigenes Rechteformat
(NTFS oder POSIX). Den folgenden Vorschlag hält er für „ein gutes
Konzept“. Beauftragt ist nichts, der genaue Aufbau ist offen.

**Was es gibt** (Spezifikation von Microsoft): TexFAT aus Windows CE
kennt „security descriptors“, der Aufbau ist aber nicht veröffentlicht.
Dass er NTFS ähnelt, ist nur eine Vermutung. Dokumentiert ist dagegen
der Herstellereintrag (Vendor Extension, Abschnitt 7.8, Typ E0h) im
Eintragssatz einer Datei: eigene GUID (16 Byte) und **14 Byte frei**.
Wer die GUID nicht kennt, darf den Eintrag nicht ändern und soll ihn
übergehen (Abschnitt 8.2).

**Vorschlag, nach dem Prinzip von `$Secure` bei NTFS:**

- Im Herstellereintrag steht nur eine Nummer (4 Byte).
- Die NTFS-Rechtelisten selbst liegen in einer gemeinsamen Datei auf dem
  Volume, jede Liste nur einmal. Viele Dateien teilen sich eine Nummer.
- Das kostet 32 Byte je Datei auf der Platte und im Speicher nur die
  Listen, die gerade gebraucht werden.
- Der Stamm hat keinen Eintragssatz. Seine Rechte müssen deshalb in der
  gemeinsamen Datei stehen.

**Grenzen:**

- Andere Systeme beachten die Rechte nicht. Sie schützen nur unter
  AT-DOS, nicht gegen jemanden, der den Datenträger mitnimmt.
- Kopiert ein anderes System eine Datei, fehlt der Kopie der Eintrag.
  Dateien ohne Eintrag brauchen daher Vorgaberechte.
- CHKDSK muss die gemeinsame Datei prüfen und verwaiste Nummern auf die
  Vorgabe setzen.
- Rechte schreiben heißt auf exFAT schreiben: Das bleibt wegen der
  Patente hinter `EXFAT_RW`.

## Einordnung 5.x / 6.x / 7.0

- **Zeitlinie**: exFAT stammt von 2006, passt also nicht in die Zeit
  von 6.x – wie ext4 und die lesenden Module ein Zugeständnis an heutige
  Datenträger (SD-Karten ab 64 GB kommen ab Werk als exFAT, CF-/SD-
  Adapter in alten PCs).
- **Nutzen**: Schreiben in `EXFAT.IFS` ist der eigentliche Gewinn
  (Datenaustausch mit heutigen Rechnern). Der Start von exFAT bringt
  gegenüber FAT32 wenig – FAT32 startet schon heute von großen
  Medien, Dateien über 4 GB kann die FAPI ohnehin nicht. Er ist aber
  günstig, weil der HPFS-Weg steht.
- **6.6**: Schreiben und Start passen technisch in 6.6 (gleiche
  Bauweise wie HPFS, kein neuer Kernelteil außer der allgemeinen
  Weiche) – ausgeliefert aber erst ohne Patente (`EXFAT_RW`).
- **5.x**: Bootblock und Modul als 286-Code; kommt mit dem HPFS-Rückport
  (modfs.c, `IFS_CLASS_DISK`, `DH_BLKWRITE` fehlen dort noch) – auf die
  Merkliste in der CLAUDE.md von `5.x`.
- **7.0**: dort ohnehin nötig (USB-Sticks, UEFI-Datenträger lesen); der
  32-Bit-Kernel kann denselben Aufbau übernehmen.

## Stufen (Vorschlag)

| Stufe | Inhalt | Prüfung |
|---|---|---|
| E1 | `EXFAT.IFS` schreibt – erledigt 11.12.2026 hinter `EXFAT_RW`; BMAP erledigt 17.12.2026 | QEMU, `fsck.exfat -n`, 86Box P3B-F mit USB-Stick |
| E2 | `UEXFAT.EXE`: CHKDSK erledigt (`/F` hinter `EXFAT_RW`), FORMAT offen | `fsck.exfat` prüft frisch formatierte Volumes |
| E3 | Start: `boot/exfatboot.asm`, Weiche `boot_mufs`, SYS mit Prüfsumme – erledigt 17.12.2026 (hinter `EXFAT_RW`); offen `atdos-exfat.img`; SETUP bewusst nicht (Patente, Nutzer 17.12.2026) | **86Box Pflicht** (BIOS-Aufrufe): 386DX 4 MB am AHA-154xC (CHS) und P3B-F (LBA), 386SX 2 MB Rauchtest; HPFS-Start als Gegenprobe |
| 5.x | Rückport mit HPFS | SCAT |

Übrig für den Start ist vor allem E3 (Assembler auf engem Raum), dazu
FORMAT und BMAP. Ein Startlaufwerk braucht Schreiben – der Start von
exFAT gehört also mit hinter `EXFAT_RW` (auch `EXFATBOO.BIN` nicht in die
Abbilder) oder kommt nach 2028.
