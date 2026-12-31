<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Werkzeuge und Befehlsinterpreter

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- Dateimanager `FM.EXE` (`apps/task_fm.c`, Wunsch des Nutzers „so etwas wie
  der Norton Commander“ – eigener Entwurf, kein Nachbau; in QEMU geprüft):
  Ansicht (Wunsch des Nutzers „so wie beim echten NC“): Fenster ab Zeile 1
  (Zeile 0: Menüleiste seit 6.8),
  Pfad mittig im oberen Rahmen (aktiv: cyan hinterlegt), Spalten Name
  (8.3 als „NAME     EXT“, lange Namen gekürzt mit »), Größe (ohne
  Punkte, Verzeichnisse ►VERZ◄/►HOCH◄), Datum, Zeit mit gelben Köpfen und
  ╤/│/┴-Strichen, Kurzanzeige unter ╟──╢, Befehlszeile R-2, Tastenleiste
  (Ziffer weiß auf schwarz, Text schwarz auf cyan, 6 Zeichen).
  Vollbild über VioGetBuf/VioShowBuf wie EDIT, zwei Fenster (`struct
  panel`, je 350 Einträge + 8-KB-Namenspool, Shellsort, Verzeichnisse
  zuerst), Befehlszeile und Programme
  über `COMSPEC /C` im Verzeichnis des aktiven Fensters (VioSetMode(0)
  davor, danach VioSetMode(1), MouOpen neu, alles neu einlesen), CD in der
  Befehlszeile wechselt das Fenster. Kopieren/Löschen von Bäumen über
  `walk_tree` (`copy_visit`/`del_visit`), Verschieben auf demselben
  Laufwerk per DosMove, sonst kopieren + löschen. Alt+F1/F2: der
  Tastaturtreiber liefert Alt+F-Taste als normalen Scancode (nicht 68h/
  69h wie das BIOS) -> `KbdShift()` prüfen. Versteckte und System-
  Einträge zeigt FM wie mc ab Werk (Wunsch des Nutzers, 12.12.2026),
  Alt+. (`show_hid`) schaltet um; nur die Bezeichnung (08h) bleibt weg. Zahlen ohne 32-Bit-Division
  (`fmt_num` über Zehnerpotenzen).
  Betrachter F3 (Wunsch des Nutzers: wie mcview, nur Verhalten nach-
  gebaut): 32-KB-Fenster in einem DosAllocSeg-Segment, `vb(off)` lädt
  nach. Die Größe kommt von der offenen Datei (`DosSeek` hinter das Ende),
  nicht aus dem Verzeichnis: PROCFS nennt dort 0, die Ansicht blieb leer
  (vom Nutzer gemeldet, 24.12.2026). Lehre: DosRead liest nur ins eigene DS (der Puffer ist nur ein
  Offset) – in fremde Segmente über einen DS-Puffer kopieren, sonst
  überschreibt der Kernel Programmdaten. Text mit Umbruch (`vnext`/`vprev`,
  CR LF nach genau 80 Zeichen ist kein Umbruch) oder waagerecht blättern,
  Hex (16 Byte je Zeile), Suchen (Text ohne Groß/klein, Hex-Bytes) mit
  Hervorhebung, Gehe zu Zeile/0x-Offset, Prozent ohne 32-Bit-Division.
  Dialoge mit Mausknöpfen (`buttons`/`button_hit`; aktiver Knopf hervor-
  gehoben, Tab/Pfeile wechseln, Enter drückt – `btn_key`, vom Nutzer
  vermisst, 23.11.2026); `box()` hat einen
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
  Menüleiste (Wunsch des Nutzers, 27.12.2026, Vorbild mc und Norton
  Commander, bedient wie in EDIT): Links, Dateien, Befehle, Optionen,
  Rechts. F9 klappt das Menü des aktiven Fensters auf, Alt allein
  aktiviert die Leiste, Alt+Buchstabe öffnet ein Menü, dazu Maus. Die
  Tabellen `m_side`/`m_file`/`m_cmd`/`m_opt` nennen nur, was FM kann;
  `menu_items` lässt die Link-Zeilen weg, wo `DosLinkCaps` 0 meldet.
  Alle Befehle laufen über `do_cmd`. Neu dabei: Sortierung je Fenster
  (Strg+F3–F7: Name, Erweiterung, Zeit, Größe, unsortiert; Pfeil im
  Spaltenkopf, `sort_panel` behält die Markierungen) und Fenster tauschen
  (Strg+U).
  Versteckte und System-Dateien tragen wie im Norton Commander ein
  Raster ░ zwischen Name und Endung, lange Namen am Ende der Spalte.
  Eingehängte Laufwerke (MOUNT=, JOIN) heißen ►LAUFW◄ (`mark_mounts`
  über DosQJoin). Löschen und Verschieben lassen Einträge stehen, an oder
  unter denen eines hängt (`mnt_keep`; vorher löschte FM den Inhalt des
  eingehängten Laufwerks mit), Kopieren fragt. `mounted()` ist die eine
  Stelle dafür, auch für 7.x.
  Links auf ext2/ext3 (`docs/EXT-SCHREIBEN.md` „Links“) heißen ►LINK◄,
  die Kurzanzeige nennt das Ziel, Eingabe geht in ein verlinktes
  Verzeichnis. Kopieren legt den Link mit demselben Text neu an
  (`copy_link`), auf einem Laufwerk ohne Links kopiert es die Datei;
  Löschen und Verschieben treffen nur den Link. In QEMU geprüft (25 und 50
  Zeilen, deutsch und englisch, Maus).

- FM „Dateien / Attribute…“ (Wunsch des Nutzers, 27.12.2026):
  Schreibgeschützt, Archiv, Versteckt, System für den Eintrag unter dem
  Balken oder alle markierten; `[?]` = verschieden, bleibt je Datei, wie
  es ist. Auf ext2/ext3 nur Schreibschutz (`DosLinkCaps` > 0), Links
  bleiben außen vor.
- Eingehängte Laufwerke (MOUNT=, JOIN) beim Löschen und Verschieben
  (27.12.2026): `mounted()` in `apps/mnt.c` (1 = hier, 2 = tiefer; kennt
  SUBST, `..`, relative Pfade). DELTREE, `DEL /S`, der Datei-Manager
  (WINFILE), PACKDISK und FM lassen sie samt Inhalt stehen und sagen es;
  vorher löschten sie das andere Laufwerk mit. Der Kernel lehnt RD und
  Umbenennen eines Verzeichnisses ab, unter dem ein Laufwerk hängt
  (`in_use`, „wird gerade benutzt“), sonst hinge es an einem Pfad, den
  es nicht mehr gibt. **Neue Programme, die Bäume löschen oder
  verschieben, fragen `mounted()`.** Der Datei-Manager löscht von einem
  Link auf ein Verzeichnis nur den Link, `DEL LINK` ebenso.
- DELTREE nennt jeden Eintrag, der stehen bleibt, mit dem Grund (vom
  Nutzer gemeldet: Dateien weg, Verzeichnisse noch da – eine andere
  Sitzung stand noch darin; vorher ohne Meldung). `is_dir` (util.c)
  ließ das aktuelle Verzeichnis eines anderen Laufwerks verstellt
  zurück, das hielt es belegt. Geprüft in QEMU: FAT16, HPFS (auch als
  Startlaufwerk, bis 3.000 Einträge je Verzeichnis, lange Namen,
  umgewandelt, neu formatiert), ext2, DOS-Box; MOUNT=, JOIN, SUBST;
  PACKDISK nur gelesen.
- DISKCOMP, COMP, REPLACE, EXPAND (in QEMU geprüft): DISKCOMP wie
  DISKCOPY (Quelle in 64-KB-Segmente, mehrere Durchgänge, ein Laufwerk
  mit Wechsel; Seriennummer 27h–2Ah im Bootsektor wird übergangen), COMP
  (Muster auf Datei 2 übertragen, `apply_pat` in `apps/namepat.h`, auch
  FC – Platzhalter vom Nutzer beim DMA-Test vermisst; in QEMU geprüft:
  Verzeichnis gegen Verzeichnis, `*.txt` -> `*.bak`, fehlende Datei
  wird genannt), REPLACE (/S über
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
  CAT (Wunsch des Nutzers, 15.11.2026: `cat` eigenständig, weil es mehr
  kann als TYPE; `apps/task_cat.c`, nur auf der Platte): -A -b -e -E -n -s
  -t -T -u -v wie GNU, Dateien hintereinander, `-` = Standardeingabe,
  Platzhalter selbst aufgelöst (DosFindEntry), ohne Schalter direkt
  durchgereicht; CR LF ist Zeilenende (-E schreibt `$` vor das CR, -v
  zeigt es nicht als ^M), Zeilennummern 6 Stellen + Tab ohne 32-Bit-
  Division. In QEMU geprüft (-n, -A, -sb über zwei Dateien, `\t*.txt`,
  Pipe, fehlende Datei).
  STRINGS (Wunsch des Nutzers, 17.11.2026, „das Hacker-Tool“;
  `apps/task_strings.c`, nur auf der Platte, gebunden + LFN): wie GNU
  strings ohne Objektformat (immer ganze Datei, -a/-d ohne Wirkung), -n N
  / -N / --bytes= (bis 1024), -t d|o|x / --radix= / -o (Stelle `%7`
  + Leerzeichen, ohne 32-Bit-Division), -f, -w, -e s|S|l|b; Platzhalter,
  `-` und Pipe. Wie GNU rückt ein ungültiges 16-Bit-Zeichen nur um ein
  Byte weiter (zweites Byte zurückgelegt). In QEMU gegen GNU strings auf
  dem Rechner verglichen (CMD.EXE, UTF-16 LE/BE, Zufallsdaten mit
  ungerade versetzten UTF-16-Ketten, -w, -f mit Platzhalter, Pipe):
  gleich bis auf CR LF.
  MD5SUM/SHA1SUM, HEXDUMP/XXD (Vorschlag von mir als Hilfe beim Testen
  in 86Box, vom Nutzer gewünscht, 17.11.2026; nur auf der Platte,
  gebunden + LFN): `task_md5sum.c` (eigenes MD5 nach RFC 1321 und SHA-1
  nach FIPS 180-1, 32-Bit-Addition/Rotation ohne Mul/Div; task_sha1sum.c
  = mit SHA1), Ausgabe `Summe  Name` / `-b` ` *` / `--tag`, `-c` liest
  alle drei Formen, GNU-Escape `\` vorn und `/` als Trenner (Listen von
  Linux), --quiet/--status/-w/--ignore-missing, ERRORLEVEL 1.
  `task_hexdump.c` (task_xxd.c = mit XXD): hexdump wie util-linux
  (Vorgabe 16-Bit-Worte, -C/-b/-c/-d/-o/-x, -n/-s, '*' für gleiche
  Zeilen außer -v, Schlussstelle; mehrere Dateien je für sich, nicht als
  ein Strom wie util-linux), xxd wie vim (-a mit den Regeln von xxd: erste
  Nullzeile, ab der dritten '*', die letzte bei genau zwei bzw. am
  Dateiende; -b -c -e -g -i -l -o -p -s -u, Ausgabedatei; -r und -r -p:
  vorhandene Ausgabedatei wird an den Stellen überschrieben, hinter dem
  Ende mit Nullen aufgefüllt). textin.h: Ausgabe über `to_h` (Vorgabe
  STDOUT). Zahlen 0x/0-oktal/k/m. Werte als eigenes Wort (`-s 5`) werden
  im zweiten Durchgang übersprungen (`VALOPT`). In QEMU gegen md5sum/
  sha1sum/hexdump/xxd des Rechners verglichen (42 Fälle: leere Datei,
  300 KB Zufall, alle Formate, -s/-n/-l/-o, Pipe, -c mit OK/FEHLER/
  fehlender Datei/kaputter Zeile, xxd -p | xxd -r -p und xxd -r über die
  Hexansicht bytegleich, Patch gleich wie xxd -r): gleich bis auf CR LF.
  Bemerkt: TYPE hängt ein Zeilenende an, wenn die Datei keins hat.
  DMESG (Vorschlag von mir, damit Meldungen aus 86Box nicht verloren
  gehen – Port E9h gibt es dort nicht; 17.11.2026; auch auf Diskette 1):
  kernel.c `klog(sel, off, n)` schreibt in einen Ring von 8 KB
  (`KLOG_SIZE`) hinter den SUBST/JOIN/dcwd-Pfaden im Segment `subst_sel`
  (`KLOG_OFF`, kein eigener GDT-Platz; Prüfung per #error, dass er zu
  NDCWD/DCWD_SZ passt), jede Zeile mit `[h:mm:ss] ` aus uptime_m/up60
  (Leerzeilen ohne), LF -> CR LF. Gefüttert von vio_kputs (vio.c, über
  Thunk kf_klog) – also allen Kernelmeldungen inkl. tmsg/Abbrüchen –,
  DH_PUTS der Treiber und fault() für DOS-Boxen („DOS-Box abgebrochen:
  …“, sonst nur im Vollbild). FAPI 5Ah `FAPI_KLOG` (mit Sperre). In QEMU
  geprüft: Startzeilen ab der Titelzeile, Box mit `mov eax,cr0`,
  `DMESG > D:\DM.TXT`, `-n 4`, Pipe. Kosten: 8 KB im Kernelsegment, 514
  Byte Code im ersten Segment, 26 Byte DGROUP. Seit 27.12.2026 nach Linux
  ausgebaut (Stufen, größerer Ring, mehr Startmeldungen, `-T -t -d -r -x
  -w -W -l`): Kernelseite in `docs/KERNEL.md` „Protokoll“, das Programm
  liest den Ring stückweise und folgt ihm mit `-w` über `KLOG_SEQ` (alle
  250 ms ein Aufruf). In QEMU geprüft (alle Schalter, `-W` in zweiter
  Sitzung mit DEVLOAD, Lesefehler über blkdebug), 86Box 386DX/40 und P3B-F.
  `\DOS\LINUX.MAC` (Wunsch des Nutzers, Linux-Admin): DOSKEY-Makros ll,
  la, ls, l, .., pwd, cp, mv, rm, clear, diff, man, free, ps, kill, uname,
  history, nano, vi, mc – nicht aktiv, AUTOEXEC.CMD nennt den Aufruf. In
  QEMU geprüft (ll, ps, .., pwd, uname).

- Packprogramme (Wunsch des Nutzers, 15.11.2026; abgestimmt: TAR,
  gzip/Deflate, ZIP zuerst, danach nur Entpacken von 7z/LZMA, ZOO, ARJ;
  bzip2 zurückgestellt, seit 27.12.2026 da, siehe „bzip2“ unten; packende ARJ/7z-Fassungen laufen in der Box):
  `apps/flate.c` – eigener Deflate-Kern nach RFC 1951 (kein zlib-/gzip-
  Code; gzip ist GPLv3): inflate mit 9-Bit-Schnelltabelle + Bit-für-Bit-
  Rückfall, 16-Bit-Bitpuffer, Fenster 32 KB in DGROUP (zugleich Ausgabe-
  puffer); nach dem Strom werden ganze Bytes im Bitpuffer zurückgegeben
  (`pb`, für gzip-Schluss/nächstes Glied). deflate: Hash-Ketten (15 Bit),
  verzögerte Suche, Stufen 1–9 wie die bekannten Tabellen, dynamische/
  feste/gespeicherte Blöcke nach Kosten, Huffman mit Längengrenze durch
  Halbieren der Häufigkeiten; vier DosAllocSeg-Segmente (Fenster 64 KB,
  Kopf, Kette, Symbole), Puffer des Packers im Fenster des Entpackers
  (nie gleichzeitig) – sonst war DGROUP von GZIP bei 63 KB. Ziehen
  (`deflate`, fl_read) oder Schieben (`deflate_begin/feed/end`, für TAR
  -z). CRC-32 über Tabelle; Multiplikationen über `fl_mul` (sonst __U4M).
  Auf dem Entwicklungsrechner gegen zlib geprüft (Text 119.448 Byte bei
  Stufe 6, zlib 9: 118.983; Zufall, Nullen, leer, 1 Byte; zlib-Daten
  entpackt; Schieben in Zufallsstücken bitgleich). `apps/arcutil.c`:
  FAT <-> Unix-Zeit (Ortszeit, `au_mul16`/`au_div`), Prozent, Oktal.
  Programme (build.sh `ARCAPPS`, gebunden + LFN, nur auf der Platte –
  `HDDOS`): `GZIP`/`GUNZIP` (task_gunzip.c = task_gzip.c mit -DGUNZIP)
  wie GNU gzip, `.gz`-Name lang, sonst 8.3-Rückfall wie gzip für DOS
  (MIX.BIN -> MIX.BIZ); Quelle gelöscht außer -k/-c, Ziel bekommt ihr
  Datum. `TAR` (ustar, Namen über 100: Vorsilbe oder GNU 'L', liest auch
  pax 'x' path=; Lesen als Datenstrom `feed`, damit inflate direkt
  hineinschreiben kann; gzip am Kopf erkannt, beim Anlegen an .tgz/.gz;
  ".." in Namen übergangen; Links übergangen). `ZIP` (lokaler Kopf mit
  Nullen, Daten, Kopf per DosSeek nachgetragen; Zentralverzeichnis in bis
  zu 8 Segmenten; vorhandenes Archiv: Verzeichnis einlesen, ab seiner
  Stelle weiterschreiben, gleicher Name ersetzt den Satz – alte Daten
  bleiben als Lücke; DosNewSize schneidet ab). `UNZIP` (Ende des
  Verzeichnisses rückwärts suchen, Methode 0/8, CRC, -d/-j/-o/-n,
  Rückfrage J/N/A/K, UTF-8-Namen -> `_`). In QEMU geprüft: gzip -k/-9/
  -l/-t/-c/Filter/mehrteilig (GNU gzip -t sauber), TAR cvf/tvf/czf/xzvf
  (GNU tar liest sie; GNU-, ustar- und pax-Archive mit 120-Zeichen-
  Pfaden, Leerzeichen, leerer Datei entpackt – über TAR zurück auf den
  Entwicklungsrechner: diff gleich), ZIP -r + Ergänzen + Ersetzen (Info-
  ZIP und Python: fehlerfrei), UNZIP -t/-l/-v/-d eines Python-Archivs.
  Dabei behoben (util.c, CMD, GREP): Muster wurden am ersten Punkt
  geteilt, Namen am letzten – `text.bin.gz` passte nie auf sich selbst.
  Lehre: DosWrite nimmt höchstens 7FFFh Byte – größer in Stücken.
  In der DOS-Box (gebundener Stub unter FreeDOS) geprüft: `gzip -k`
  legt per 8.3-Rückfall MIX.BIZ an (GNU gzip entpackt es), `zip`, `unzip
  -t`, `tar tzf` laufen; fsck nach allem sauber.
  bzip2 (6.8, Wunsch des Nutzers, 27.12.2026): `BZIP2`, `BUNZIP2`, `BZCAT`
  (`task_bzip2.c`, die beiden anderen ohne Packer), `TAR -j`. Kern
  `apps/bz2.c` (entpacken) und `apps/bz2enc.c` (packen) = **geänderte
  Fassung von libbzip2 1.0.8** (Julian Seward, BSD-artig,
  `LICENSES/bzip2-1.0.6.txt`, SPDX `GPL-2.0-or-later AND bzip2-1.0.6`; der
  Vermerk „geändert“ in den Dateiköpfen ist Pflicht). Verfahren und Ausgabe
  wie das Original, neu ist der Aufbau: Felder als Tabellen von Selektoren
  (`bz_p8/p16/p32`), Ein-/Ausgabe über `bz_read`/`bz_write`, Arbeitsbereich
  `bz_work` (32 KB) legt das Programm an; TAR nimmt das Fenster von flate.c
  (`-dbz_work=fl_win`), DGROUP von TAR ist damit voll.
  Rechenkerne mit 32-Bit-Registern in `bz386.asm`/`bzenc386.asm` unter
  `#ifdef CPU386`, daneben die C-Fassung für `5.x`.
  Packen: 8 Byte je Zeichen + 256 KB; ohne Stufe die größte, die frei (samt
  dem, was der Cache abgibt) hineinpasst, mit `-9` ausdrücklich auch mit
  Auslagern. Passen nicht einmal 100 KB (DOS), kleinere Blöcke in Schritten
  von 4 KB nur mit dem sparsamen Sortierer – jeder Entpacker liest sie.
  Entpacken wächst mit dem Block, nicht mit der Angabe im Kopf: 4 Byte je
  Zeichen, bei Mangel mitten im Block 2,5 (wie `-s`), unter DOS danach 5
  Byte im XMS (ein Transport je Zeichen, langsam). Ohne XMS geht unter DOS
  nur, was in ~450 KB passt; bei 2 MB RAM lagert ein 900-KB-Block unter
  AT-DOS so viel aus, dass es nicht zu gebrauchen ist.
  Muster (`BZIP2 *.*`): erst alle Namen sammeln, dann packen, weil
  DosFindEntry neue und gelöschte Dateien mitzählt.
  Geprüft: auf dem Entwicklungsrechner (gcc, Segmente nachgebildet, ASAN)
  gegen bzip2 1.0.8 bitgleich (11 Dateien, Stufen 1/5/9), alle drei
  Speicherstufen, mehrteilige, abgeschnittene und 700 beschädigte Dateien,
  Blöcke mit Zufallsbit; QEMU: AT-DOS mit 16, 4 und 2 MB, DOS-Box, FreeDOS
  pur mit und ohne HIMEMX, TAR in beide Richtungen mit GNU tar. Reine
  Programmlogik, daher ohne 86Box. Tempo (QEMU `-icount`, 8 Mio. Befehle/s,
  Text 345 KB): packen 44 s (GZIP 10 s), entpacken 8 s (GUNZIP 4 s), `-s`
  24 s.
  Dabei behoben (`stub/fapidos.c`): der eigene Box-Kern öffnet zu
  `BRIEF.TXT.gz` die Datei `BRIEF.TXT` – GZIP meldete in der Box deshalb
  „existiert bereits“. Der Stub lehnt Namen mit zwei Punkten beim Öffnen und
  Anlegen jetzt selbst ab (`two_dots`), dann greift der 8.3-Name.
  xz (6.8, Auswahl des Nutzers, 27.12.2026): `XZ`, `UNXZ`, `XZCAT`
  (`task_xz.c`, die beiden anderen ohne Packer), `TAR -J`. Eigener Code nach
  der Formatbeschreibung (xz-file-format 1.2.1); liblzma wäre 0BSD, passt
  aber nicht zu 64-KB-Segmenten. LZMA2 und die Pufferverwaltung stecken in
  `lzma.c` (`lm_start`/`lm_getc`) und `lzmaenc.c` (`lme_lzma2`); 7ZDEC und
  7ZA nehmen denselben Kern. XZ packt und entpackt nie zugleich, deshalb
  liegen die Tabellen des Packers in denen des Entpackers (`-DLME_SHARE`,
  `lzmaencx.o`) – sonst wäre DGROUP 10 KB zu groß. Reicht der Speicher nicht
  fürs Wörterbuch, entpackt es wie 7ZDEC über eine Zwischendatei.
  TAR hatte dafür keinen Platz mehr und startet `XZ.EXE` als Kind an einer
  Pipe; unter reinem DOS geht `-J` daher nicht (Meldung).
  Geprüft in QEMU gegen xz unter Linux, in beide Richtungen bytegleich:
  Text, Programme, Zufall, leer, ein Byte, 5 MB Nullen, Pipes, alle
  Prüfsummen, x86/Delta, mehrere Blöcke und Ströme, beschädigte Dateien,
  4 MB RAM; TAR mit GNU tar; Entpacken in der DOS-Box. Text 2,9 MB wird
  1.098 KB groß (Linux `-6` 921 KB).
  Entpacker ARJ/ZOO/LHA (abgestimmt: nur entpacken): `apps/lzh.c` –
  eigener Kern, ein 64-KB-Ring (DosAllocSeg, 16-Bit-Stellen laufen von
  selbst um), Bits MSB zuerst wie ar002: statischer Huffman (lh4–lh7,
  ARJ 1–3 = np 17/pbit 5, ZOO lh5; kanonische Tabelle 12/8 Bit + Bit-für-
  Bit-Rückfall), adaptiver Huffman lh1 wie LZHUF (Positionen: feste
  Längen 3–8 der oberen 6 Bit), ARJ 4, LArc lzs/lz5 (absolute Ring-
  stellen, Schreibstelle 17/18 vor dem Ringende, lz5-Vorbelegung wie
  LArc 3.33), ZOO-LZW (9–13 Bit, LSB zuerst, 256 = CLEAR, 257 = Ende);
  Vorbelegung mit Leerzeichen vor Stelle 0 (LHarc verweist darauf);
  CRC-16 (A001h) und CRC-32. `apps/unarc.c` = Rahmen (Bedienung wie
  UNZIP, dazu Befehlsbuchstabe e/x/l/v/t vorn und `Ziel\` wie UNARJ/LHA),
  `task_unarj.c`/`task_unzoo.c`/`task_unlha.c` setzen nur PROG/DEFEXT –
  alle drei erkennen alle Formate (ZOO-Kennung bei 20, sonst bis 256 KB
  nach ARJ-Kopf mit gültiger CRC bzw. LHA-Kopf suchen: Selbstentpacker).
  ARJ für UNIX (Host-OS 2/8) speichert Unix-Zeit statt DOS-Zeit. build.sh
  `LZHAPPS` (lzh.o + arcutil.o, nicht flate.o – dessen 32-KB-Fenster
  läge sonst in DGROUP). Geprüft: Kern auf dem Entwicklungsrechner (gcc,
  `unsigned` -> 16 Bit per sed) gegen arj 3.10 (-m0..-m4), jlha (lh5–7,
  Kopfstufen 0–2), die Testarchive von lhasa (LHarc 1.13 lh1, LArc 3.33
  lz5 inkl. initial.lzs, Rohströme lh1/5/6/7/lzs/lz5 mit CRC-32) und
  sample.zoo (LZW) aus Zoo 2.10; in QEMU alle entpackten Bäume gleich
  (diff -r), Selbstentpacker sfx.exe, in der Box `unarj e a1 \x\box\`
  und `unlha x`, CHKDSK sauber. Test-Archive nur im Scratchpad. Kein
  zoo-Packer auf dem Rechner (Bau aus fremdem Quelltext nicht erlaubt) –
  ZOO lh5 ungeprüft (gleicher Kern wie LHA lh5).
  Vom Nutzer in 86Box bestätigt (15.11.2026): mit den FreeDOS-Packern
  angelegte LHA-, ZOO-, ZIP- und ARJ-Archive (ARJ -m2 und -m4) entpackt,
  das entpackte Programm lief danach.
  Packer LHA/ARJ (Wunsch des Nutzers: packen auch, schwere Fälle auf dem
  P3B-F): `apps/lzhenc.c` – Suche wie flate.c (Fenster 32 KB in 64 KB,
  Hash-Ketten, verzögerte Suche, Stufen 1–9), Ausgabe im Format von
  lzh.c (Block: 16 Bit Symbolzahl, Codelängenbaum mit Sonderstelle 3,
  Literal/Länge-Baum NC 510, Abstandsbaum np/pbit; ein einziges Symbol =
  Länge 0 wie ar002), kanonische MSB-Codes, Längen bis 16 durch Halbieren.
  lh5 8 KB, lh6/lh7 32 KB (lh7 nur np 17), ARJ Abstand bis 26.112 (Ring
  der Entpacker 26.624). `apps/lzpack.c` = Rahmen (task_lha.c/task_arj.c,
  FMT_LHA/FMT_ARJ), bindet unarc.c mit `UNARC_LIB` ein (unarc_main für x/e/
  l/v/t, Parser liefern `e_hstart`): Dateien sammeln wie ZIP (fernes
  Verzeichnis `nf`, 4.096 Einträge, Namen in bis zu 3 Segmenten), Archiv
  immer über NAME.$$$ neu – alte Einträge roh kopiert (e_hstart..apos),
  ersetzt bei a/m, u/f nach Datum, d über Pfad oder bloßen Dateinamen;
  Kopf erst mit Nullen, nach den Daten neu geschrieben; nicht kleiner ->
  zurückspulen und speichern (lh0/m0), am Ende DosNewSize. LHA Kopfstufe
  1 (Vorgabe, Verzeichnis 0x02 mit FFh, Attribut 0x40, Packgröße mit
  Zusatzköpfen) oder 2 (Unix-Zeit, Größe mit Low-Byte 0 -> ein Füllbyte),
  ARJ Hauptkopf neu (Datum auch bei +12 = geändert), Pfade mit '/' und
  Flag 10h. Verzeichnisse und ARJ-Bezeichnungen werden nicht abgelegt.
  Geprüft in QEMU, danach auf dem Rechner: lhasa t/v (lh5/6/7, Stufe 1/2,
  lh0), arj t/l (m0/m1/m3, nach u/m/d), entpackte Bäume gleich, in der
  Box (FreeCOM-Stapeldatei) LHA a/l und ARJ a.
  ZOO (`apps/task_zoo.c`, FMT_ZOO in lzpack.c): Archivkopf 42 Byte wie
  Zoo 2.10 (Start 42, -42, Version 2.0, Typ 1, Generationen 3), Einträge
  Typ 2 (56 Byte + Namenslänge, Verzeichnislänge – beide mit Null –,
  langer Name nur wenn der 8.3-Name nicht passt, Verzeichnis ohne '/', System 1, Zeitzone 127,
  CRC-16 über den Eintrag mit 0 bei 54), Daten direkt hinter dem Eintrag,
  `next` = Stelle danach, Ende = leerer Typ-2-Eintrag. Immer lh5 mit
  Endmarke (`lze_end(1)`), nicht kleiner -> Methode 0. Alte Einträge:
  `zoo_copy` schreibt den Kopf (hb, Länge `e_zhl` aus zoo_next) mit neuen
  Stellen und neuer CRC, dahinter die Daten. Kein LZW-Packer. Geprüft
  in QEMU: a -r (langer Name, Unterverzeichnis, Zufall, leere Datei), l/
  t/x, d, u, Anhängen an sample.zoo (LZW bleibt lesbar), x in der Box;
  auf dem Rechner ein Python-Prüfer (Kopf, Verkettung, Eintrags-CRC) und
  lhasa t auf die in ein LZH umgesetzten lh5-Daten. Mit dem Zoo-
  Original nicht geprüft (Bau aus fremdem Quelltext nicht erlaubt).
  Vom Nutzer in 86Box bestätigt (15.11.2026): ein mit dem FreeDOS-zoo
  angelegtes stunts.zoo entpackt, das Spiel startete und ließ sich
  spielen. Gegenprobe vom Nutzer: FreeDOS-zoo listete unser Archiv
  richtig, `zoo x` scheiterte aber an „STUNTS↑↑↑…“ – Zoo zählt Namens-
  und Verzeichnislänge mit abschließender Null (zooadd2.c strlen + 1),
  wir schrieben sie ohne. Jetzt mit Null (`zoo_mkhdr`); unarc liest
  beides. Danach vom Nutzer bestätigt (15.11.2026): mit unserem ZOO a
  gepacktes Archiv entpackt das FreeDOS-zoo fehlerfrei.
  7ZDEC (`apps/task_7zdec.c` + `apps/lzma.c`, eigene Umsetzung nach
  lzma-specification.txt/7zFormat.txt, gemeinfrei, nur gelesen): Bereichs-
  decoder mit `mul16` (zwei 16x16-Multiplikationen statt __U4M), Wahr-
  scheinlichkeiten in DGROUP (lc + lp <= 4, 28 KB), Wörterbuch = Ring aus
  ganzen 64-KB-Segmenten (`lm_ring`, Stelle als Segment/Offset). Liegt
  ein Rückgriff weiter zurück als der Ring, liest `lm_back` aus dem schon
  Ausgegebenen: ist der Ordner größer als der Ring, geht sein LZ-Strom in
  `7ZDEC$$.TMP` (Zielverzeichnis, DosOpenRW, Lesen per Seek und zurück),
  danach Filter + Verteilung auf die Dateien; `.LZMA` nimmt die Ausgabe-
  datei selbst. LZMA2: Stücke (ungepackt 1/2, LZMA 80h–FFh mit Reset-Art,
  Eigenschaften), Bereichsdecoder je Stück neu, gelesene Bytes gegen die
  Packgröße abgeglichen. BCJ x86 auf einem 4-KB-Puffer (Rest < 5 Byte
  bleibt), Delta mit 256-Byte-Verlauf. 7z-Kopf bis 128 KB (2 Segmente;
  gepackter Kopf = Ordner 0 in dieselben Segmente), Zahlen 32 Bit (sonst
  Fehler), Tabellen in 3 Segmenten (Pack-/Teilströme, 1.920 Ordner zu
  34 Byte, 2.730 Dateien), Ordner: 1 Coder oder Filter <- LZ (Bindepaar),
  sonst „nicht unterstützt“ (BCJ2, PPMd, AES); nichts Gewähltes im Ordner
  -> nicht entpackt. Namen UTF-16 -> ASCII/Latin-1 nach CP437, sonst `_`.
  FILETIME -> FAT über `dv16` (div 32/16, zweimal) und Abzug 2:B6109100h.
  Nicht in LZHAPPS (lzh.o brächte 16 KB BSS), eigene `lm_crc32`.
  Geprüft: Kern auf dem Entwicklungsrechner gegen 7-Zip 23.01 und Python
  lzma (gepackte Köpfe, LZMA2 inkl. ungepackter Stücke, Ring 64 KB mit
  Rückgriffen über 300 KB); in QEMU def/mx9/LZMA/LZMA2 einzeln/Copy/Delta/
  BCJ/4-MB-Wörterbuch über die Zwischendatei, 2-MB-Quellbaum mit -mx=9
  (131 Dateien gleich), `.LZMA` (xz --format=lzma), BCJ2 sauber abgelehnt,
  in der Box `command /c 7zdec x def.7z \x\box\`; CHKDSK sauber.
  Vom Nutzer in 86Box bestätigt (15.11.2026): ein unter FreeDOS mit
  dessen 7za gepacktes Archiv entpackt 7ZDEC unter AT-DOS; umgekehrt ein
  mit 7ZA gepacktes Stunts mit dem 7za von FreeDOS entpackt, das Spiel
  startet.
  7ZA (`apps/task_7za.c` + `apps/lzmaenc.c`, eigener LZMA-Packer nach
  lzma-specification.txt): Bereichscoder mit 32-Bit-`low` + Übertrag,
  Grenze über mul16; Modell wie der Decoder (Zustände, Literal mit
  Treffer-Byte, Längen, posSlot/Align, rep0–3, ShortRep). Wörterbuch
  128 KB als Ring in 2 Segmenten, Hash-Köpfe 32 K × 32 Bit (2 Segmente),
  Kette 16-Bit-Abstände (4 Segmente), Stufen 1–9 (Tiefe 4–512, verzögerte
  Suche ab 4, 3-Byte-Treffer nur bis 32 KB Abstand). Archiv: Dateien
  sammeln wie lzpack (3.640), ein fester Ordner (LZMA 030101, Eigen-
  schaften 5D/128 KB; -mx=0 Copy), Kopf mit SubStreams-CRCs, EmptyStream/
  EmptyFile, Namen UTF-16 (cp437u), MTime, Attribute; Startkopf zuletzt
  per Seek. x/e/l/t startet 7ZDEC aus dem PATH. Geprüft: Kern auf dem
  Entwicklungsrechner gegen Python lzma (Stufen 1/5/9, leer, 1 Byte,
  Zufall, Nullen, 1 MB Quelltext: 241 KB, xz -9 204 KB); in QEMU Stufen
  0/1/5/9 mit -r/Unterverzeichnis/leerer Datei, 7ZDEC l/t/x, 7-Zip 23.01
  `t` „Everything is Ok“, Inhalte gleich. BCJ: `apps/bcj.c` (aus lzma.c
  herausgelöst, `enc` 1 = packen, für 7ZDEC und 7ZA): Dateien mit Endung
  EXE/DLL/DRV/SYS/OCX/CPL/SCR/VXD/386/OVL/BIN werden geöffnet, PE/LE/LX
  bei e_lfanew oder ELF -> Flag 2, `ord[]` legt erst die übrigen, dann
  diese ab; zweiter Ordner mit zwei Codern (BCJ 03030103 <- LZMA,
  Bindepaar Eingang 0 <- Ausgang 1), am Stromende Rest wie der Entpacker
  (umrechnen, was geht, alles ausgeben). 16-Bit-Programme bleiben im
  ersten Ordner (BCJ kennt nur 32-Bit-Abstände). Geprüft in QEMU mit
  einem ELF als LS.BIN: 7ZDEC t/x, 7-Zip `t` „Everything is Ok“, 7-Zip
  zeigt „LZMA:17 BCJ“, Inhalt gleich. Offen: gepackter Kopf, Ergänzen. 7ZDEC nimmt die Zwischendatei nur noch, wenn der Ring kleiner
  ist als das Wörterbuch (bzw. der Ordner) – Abstände sind nie größer.
  Mit den großen LDTs: Ring bis 256 Segmente (`LM_NSEG`, 16 MB); reicht
  der Speicher nicht für das ganze Wörterbuch, gibt lm_ring bis auf
  `LM_NSMALL` (12) zurück und es geht über die Zwischendatei. 7ZA:
  `lme_open(level)` – Ring wn = 2/8/16/32/64 Segmente (128 KB–4 MB),
  Kette 2·wn Segmente, Kopf 64K Einträge (4 Segmente, 16-Bit-Hash), bei
  Speichermangel halbiert; Eigenschaften = wn << 16. Gebundene DOS/4GW-
  Programme (MZ, dann „BW“, LE-Kopf ohne Verweis bei e_lfanew – DOOM.EXE
  bei 27ACCh): BCJ, wenn in den ersten 512 KB `LE`/`LX` + 6 Nullbytes
  steht. In QEMU (32 MB): DOOM 1.9 mit -mx=9 (1.837.506 Byte, 7-Zip -mx=9
  1.657.143 – keine Preisrechnung), 7ZDEC t/x, das entpackte DOOM läuft
  `-timedemo demo1`; 7-Zip-Archiv mit 4-MB-Wörterbuch ohne Zwischendatei.
  Bemerkt, erledigt (15.11.2026, in QEMU geprüft): `DIR /S` in CMD
  (`dir_one` = Ausgabe eines Verzeichnisses, Kopf erst beim ersten
  Treffer, Summe je Verzeichnis; Baumgang ohne Rekursion über einen
  Stapel in einem DosAllocSeg-Segment – Pfade + Index je Ebene, bis 32
  Ebenen –, am Ende „Anzahl angezeigter Dateien“, `/B /S` volle Pfade;
  geprüft: `dir \dos\*.ini /s`, `dir /s /b c:\demo\*.mid`, `dir c:\ /s
  /b` = alle 130 Einträge). Umleitung für DOS-Programme: ATBOX.SYS hat
  neben EMMXXXX0 drei Zeichengeräte ATIN$/ATOUT$/ATERR$ (Kette in einer
  Datei, Lesen/Schreiben über INT E0h 1Eh -> redir.c `redir_std` ->
  FAPI READ/WRITE auf Handle 0/1/2 des Box-Tasks; Schreiben wartet bei
  voller Pipe, 5 s ohne Fortschritt = Abbruch). BOXSHELL fragt vor jedem
  Programm INT E0h 1Dh (`BOX_STDRED`: Bit i = Handle i nicht Konsole),
  öffnet die Geräte, stellt sie roh (4401h Bit 5) und legt sie per 46h
  auf 0–2, danach CON zurück (`std_on`/`std_off`; Lehre: DX = Dateiname
  von 4B00h vorher sichern). Eine Box, deren Aufrufer ein Pipe-Teil im
  Hintergrund ist (`task[from].bg`, CMD startet Pipe-Teile per EXEC_BG),
  bekommt keinen Bildschirm (`v86_start(t, -1)`, B800 = Ersatzseite, kein
  Zurückspielen) – sonst deckte das Vollbild der Box die Ausgabe des
  Lesers (FIND) zu und stellte beim Ende den alten Inhalt her. Geprüft:
  `command /c ver > v.txt`, MEM von FreeDOS `>`/`>>`/`| find`/`| more`,
  `command /c dir c:\dos | find "MEM"`, eigenes UPCASE.COM mit `<` und
  in der Mitte einer Pipe. Grenzen: FreeCOM interaktiv (`command <
  datei`) liest die Tastatur über das BIOS, nicht die Datei; was ein
  Programm über INT 10h/B800 schreibt, lässt sich nicht umleiten (wie
  bei MS-DOS).

- BACKUP/RESTORE (beauftragt vom Nutzer, 23.11.2026, Punkt 8;
  `apps/task_backup.c`, `apps/task_restore.c`, Format `apps/bkfmt.h`,
  Diskette 2/Platte): Format von MS-DOS 3.3–5.0, nachgelesen in MS-DOS 4.0
  CMD/BACKUP/BACKUP.H (MIT, Code eigen) – je Datenträger `BACKUP.nnn`
  (Daten hintereinander) und `CONTROL.nnn` (Kopf 139 Byte, je Verzeichnis
  ein Block 70 Byte, je Dateiteil ein Kopf 34 Byte; Dateien über Disketten
  geteilt, Teil 1/2/…, Bit 0 = letzter Teil); Disketten/Wechselplatten im
  Stamm (Bezeichnung „BACKUP  nnn“, Dateien danach R), Festplatten in
  `\BACKUP`. BACKUP: /S /M /A /F /D /T /L wie MS-DOS 5, Systemdateien im
  Stamm und `EA DATA. SF` übergangen, Archivbit gelöscht, Rückfragen auf
  Standardfehler (Umleitung `> DATEI` fängt sie nicht). Lange Namen:
  `NAMES.nnn` je Datenträger („8.3-Pfad<Tab>langer Pfad“, Kopf
  `ATDOS-NAMES 1 CP=nnn`), RESTORE von MS-DOS übergeht die Datei und
  stellt 8.3 her. Den 8.3-Namen zu einem langen liefert FAPI FINDENTRY mit
  `FIND_SNAME` (Bit 15 in CX, Puffer `struct fapi_dirent_s`; CD-Module
  kennen ihn nicht – BACKUP bildet dann NAME~k). RESTORE: /S /P /B /A /E
  /L /M /N /D, Pfad ist Filter wie bei MS-DOS (ohne Platzhalter gilt er
  auch als Verzeichnis: `RESTORE A: C:\SPIELE` nach dem Löschen). Dabei
  gefunden (Box): bei voller Platte schrieb der DEM den Teil, der noch
  passte – MS-DOS legt erst alle Cluster an und schreibt sonst nichts
  (DISK3.ASM ALLOCATE/WRTERR, CX = 0), BACKUP von MS-DOS zählt einen
  Teil-Schreibvorgang nicht mit (CONTROL.nnn um den Rest zu kurz). Jetzt
  setzt `d_rw` (dem.c) die Datei bei kurzem Schreiben auf die alte Größe
  zurück und meldet 0. Geprüft: QEMU (Platte ↔ Platte mit langen Namen,
  VFAT und EA als Ziel; zwei Disketten mit geteilter Datei; unser BACKUP
  -> RESTORE von MS-DOS 5/6 in der Box und BACKUP von MS-DOS 5.00 in der
  Box -> unser RESTORE, je Platte und zwei Disketten; /M /A /D /N, zwei
  Fassungen: die spätere gewinnt; fsck sauber, alle Inhalte gleich),
  86Box 386DX/40 mit AHA-154x (zwei Disketten mit geteilter Datei hin und
  zurück, langer Name, fsck sauber). Testfalle: der 86Box-Monitor nimmt
  `fddload` nur mit `run86t.sh` (Terminal) an – sonst schreibt man
  Diskette 2 auf Diskette 1. QEMU-Tests mit Diskettenwechsel: QMP statt
  Text-Monitor (dessen Echo hakt), Bildschirm per `pmemsave 0xb8000`
  (/tmp/claude-0/bk/drv.py).

- AT-Zeitplaner (beauftragt vom Nutzer, 23.11.2026, Punkt 6;
  `apps/task_at.c`, Diskette 1): Bedienung wie AT von NT (`AT`, `AT n`,
  `AT n /DELETE`, `AT /DELETE [/YES]`, `AT Zeit [/INTERACTIVE]
  [/EVERY:Tage | /NEXT:Tage] "Befehl"`; Wochentage deutsch und englisch,
  Monatstage 1–31, Zeit auch mit AM/PM, Ausgabe im Format von COUNTRY=).
  Liste `\DOS\SYSTEM\AT.LST` (Textzeilen: Kennung, Art, Merker, Masken,
  Minute, nächster Tag als Tage seit 1.1.1980, Befehl), Dienst `AT
  /SERVICE` ohne Konsole (`RUN=AT.EXE /SERVICE` in der mitgelieferten
  CONFIG.SYS, endet ohne Aufträge sofort; AT startet ihn beim Anlegen per
  EXEC_DETACH, läuft-Merker AT.LCK wie PRINT), schläft bis zur nächsten
  Minute, startet `COMSPEC /C Befehl` losgelöst bzw. /INTERACTIVE per
  EXEC_ASYNC in eigener Sitzung, im Stamm des Startlaufwerks; verpasste
  Zeiten bis 60 min nachgeholt; /NEXT streicht den getroffenen Tag;
  Protokoll AT.LOG (ab 16 KB neu). Lehre: der per EXEC_DETACH gestartete
  Dienst erbt die Standard-Handles – `AT … > DATEI` hielt die Datei offen,
  das nächste `AT … >> DATEI` scheiterte (Umleitung „wird benutzt“), daher
  legt AT vor dem Start seine Handles auf NUL. Dabei gefunden (alter
  Kernelfehler): starteten drei Aufträge in derselben Minute, verlor der
  erste seinen ersten Schreibvorgang (Datei mit Größe 0). `of_release`
  setzte `refs` auf 0, bevor `ifs_close` fertig war – das wartet auf die
  Laufwerkssperre, in der Zeit vergab `of_alloc` denselben Eintrag an den
  nächsten Task, und das Schließen traf dessen Datei. Jetzt bleibt refs 1
  bis zum Ende des Schließens. Gefunden mit einer Spur über Port E9h
  (Handle -> Eintrag je DosWrite/DosDup2). In QEMU geprüft (Uhr per
  `-rtc base`, Test /tmp/claude-0/at/run.sh; Gegenprobe Pipe, XCOPY +
  COMP, Box, fsck sauber).

- PS/KILL/PSTREE/TOP (Wunsch des Nutzers, 23.11.2026; gemeinsamer Teil
  `apps/proc.h`, Teile per PR_*-Makros wegen W202): Kernel zählt in
  `sched_in` die Scheibe des abgebenden Tasks (`task.cpu`, ab dem ersten
  gesetzten `slice_start`), `task.born` in task_create; FAPI_PROC
  `PROC_INFO2` (struct fapi_proc2: cpu, age, now) füllt `proc_fill`
  (k2misc.c – das erste Codesegment war 155 Byte zu voll, danach 65.447).
  LINUX.MAC ohne ps/kill-Makros (sie verdeckten die Programme). Setup-
  Diskette 3 (HDDOS3). Geprüft in QEMU.

- Große Werkzeuge nach Linux (6.9, 28.12.2026): DD (`apps/task_dd.c`),
  TCPDUMP (`docs/NETZWERK.md` „Mitschnitt“) und SSHKEY (ebenda „Anmeldung mit
  Schlüsseldatei“), alles eigener Code.
  - DD rechnet Stellen in 64 Bit und spricht Laufwerke über
    `DosOpenDrive`/`DosOpenDisk` mit `DRV_OPEN_LBA` an, geht also auch über
    4 GB; eine Datei endet bei 4 GB. Blöcke werden immer ganz gefüllt (wie
    `iflag=fullblock`), gelesen wird in Stücken zu 16 KB, egal wie groß `bs`
    ist. `skip` und `seek` müssen auf Laufwerken einen Sektoranfang treffen,
    ein angebrochener letzter Sektor wird vorher gelesen und behält seinen
    Rest. `conv=noerror` ersetzt nur die Sektoren durch Nullen, die sich
    nicht lesen lassen. Zum Schreiben sperrt es Laufwerk oder Platte (offene
    Dateien darauf: Abbruch) und liest danach die Partitionen neu ein.
  - Geprüft in QEMU gegen das dd von Linux: Diskette lesen und schreiben,
    zweite Platte, `skip`, `seek`, `count`, `notrunc`, `sync`, Pipe, volles
    Ziel, Startlaufwerk und Startplatte abgelehnt. Nicht geprüft: echte
    Lesefehler (`noerror`) und Platten über 4 GB.
- Kleine Werkzeuge nach Linux (6.8, Auswahl des Nutzers, 27.12.2026: „Kleine
  jetzt, große danach“): SPLIT, CMP, PASTE, COMM, NL, FOLD, TAC, COLUMN,
  STAT, WATCH, FILE, ICONV, LSPCI (`apps/task_*.c`, `TXTAPPS` in build.sh).
  Bedienung wie dort, Code ganz eigen (coreutils und diffutils sind GPL-3+).
  Schalter und Namen liest `apps/targ.h` (getopt-Art, Platzhalter,
  `-` = Standardeingabe) – neue Werkzeuge darauf aufsetzen.
  - `apps/txtkind.h` erkennt die Textart (ASCII, UTF-8, UTF-16, ANSI, OEM)
    für FILE und ICONV. ANSI und OEM lassen sich nur schätzen; im Zweifel
    `-f` angeben. ICONV holt Codepages außer 437/850 aus den
    `CPnnn.FNT`; fehlende Zeichen bekommen einen ähnlichen Ersatz (`€` ->
    `EUR`), mit `-c` fallen sie weg.
  - FILE hat eine eigene kleine Tabelle, neue Kennungen in `sigs[]`.
  - `apps/pcinames.h`: PCI-Namen für LSPCI und DEVMGR (Karten, die AT-DOS
    bedient, 86Box, QEMU, verbreitete Chipsätze). `cls` = 1: der Name nennt
    nur den Baustein, die Art hängt das Programm an (ANSI bzw. CP437).
    LSPCI liest über `DosBusInfo`, fasst also keine Ports an.
  - WATCH fängt die Ausgabe über eine Pipe auf; Programme, die direkt in den
    Bildschirm schreiben, zeigt es nicht.
  - Geprüft in QEMU gegen GNU (Unterschiede gewollt: deutsche Meldungen,
    COLUMN füllt mit Leerzeichen, neue Zeilenenden CR LF), ICONV gegen
    Python-Umsetzungen, FILE mit 45 Dateien, die gebundenen dazu in der
    DOS-Box. Dabei behoben (`stub/fapidos.c`): DosSeek kannte im gebundenen
    Stub nur „ab Anfang“, nicht „ab hier“/„ab Ende“, und gab die Stelle
    nicht zurück. Reine Programmlogik, daher ohne 86Box.
  - Für nach der 6.8 vorgemerkt: SSH mit Schlüssel, SSH-KEYGEN, SCP, DD,
    TCPDUMP; später AWK, ZSTD.

- LSOF (Wunsch des Nutzers, 27.12.2026; Anlass: DELTREE ließ Ordner
  stehen, weil eine andere Sitzung darin stand): `apps/task_lsof.c`,
  Abfrage im Kernel `of_list` (`kernel/oflist.c`, KTEXT4), nach außen
  `DosProc(PROC_FILES)` mit `struct fapi_ofile`. Ein Aufruf liefert einen
  Eintrag; `next` merkt die Stelle (Prozess × 256 + Platz). Gelesen werden
  nur vorhandene Tabellen (`files[]`, `task.std`, geerbte Handles, `TCWD`,
  `TD_DCWD`), es wird nichts mitgezählt. PROCFS (`FD`, `CWD`) nimmt
  dieselbe Funktion – keine zweite bauen.
  - Verglichen wird der echte Ort hinter SUBST, JOIN und `MOUNT=`; 8.3-Namen
    schlägt LSOF mit `FIND_SNAME` nach. `dir` in der Spalte FD ist das
    gemerkte Verzeichnis auf einem anderen Laufwerk – auch das hält einen
    Ordner fest (`in_use` in kernel.c).
  - LSOF zeigt sich selbst nur mit `-p`. Mehrere Angaben schränken gemeinsam
    ein (Unix: `-a`).
  - Grenzen: Wohin ein DOS-Programm in der Box mit CHDIR gewechselt ist, weiß
    der Kernel nicht (es hält auch nichts fest); gezeigt wird der Ordner,
    aus dem die Box gestartet wurde. Win16-Programme laufen in GUI.EXE, ihre
    Dateien stehen dort. Bei Loop-Abbildern und der Auslagerungsdatei steht
    „Kernel“ statt eines Programms.
  - Geprüft in QEMU: umgeleitete Ausgabe, Ordner, lange und kurze Namen,
    SUBST, `MOUNT=` als Ordner und als Buchstabe, DOS-Box, Win16-Programm,
    Sockets, Pipes, Englisch. Reine Programmlogik, daher ohne 86Box.

- DIFF/PATCH (Wunsch des Nutzers, 23.11.2026): `apps/lines.h` (Datei in
  bis zu 4 DosAllocSeg-Segmenten, Zeilenanfänge u32 in einem Segment,
  16.000 Zeilen), DIFF mit Zeilenklassen (Hash + Vergleich) und Myers mit
  mittlerer Schlange (`diag`/`compareseq` wie GNU diff, eigene Umsetzung,
  auf dem Rechner gegen eine C-Kopie geprüft), Änderungsmerker je Zeile,
  daraus normale und vereinheitlichte Ausgabe. PATCH Abschnitt für
  Abschnitt in eine Zwischendatei (PATCH$$$.TMP), Versatzsuche ohne
  Unschärfe. Lehren: `(unsigned)(0x10000UL - 0)` ist 0 (Endlosschleife
  beim Laden); die zurückgelegte Patchzeile darf nicht im selben Puffer
  wie die Dateizeilen stehen. Geprüft in QEMU gegen GNU diff/patch.

- Kleinwerkzeuge (Wunsch des Nutzers, 23.11.2026; Setup-Diskette 3):
  WHERE, DU, DF, TOUCH, TEE, XARGS (über COMSPEC /C), SEQ, SLEEP, TIMEOUT,
  UPTIME (Last über PROC_INFO2), FREE, UNAME (build/version.h), BASE64,
  SHA256SUM (task_md5sum.c mit `SHA256`, sha256 aus crypto.o), SED (Regex
  als Backtracking über eigenen Code: R_CHAR/ANY/CLASS/SPLIT/SAVE/BREF,
  `insert` verschiebt Sprungziele; BTMAX 2200), HEXEDIT. LINUX.MAC ohne
  free/uname-Makros, neu `which=WHERE $*`. Nicht gebaut: LOGGER (kein
  FAPI zum Schreiben ins DMESG – erstes Codesegment hat 77 Byte frei),
  LOCATE (WHERE /R deckt es ab). Geprüft in QEMU (Test /tmp/claude-0/kw).

- Durchsicht 29.12.2026 (gewöhnliche Fehler, QEMU gegen die GNU-Werkzeuge):
  MOVE benennt ein vorhandenes Ziel erst in `MOVE$$$n.TMP` um und löscht es
  nach dem Erfolg; scheitert etwas (auch ein schreibgeschütztes Ziel), liegt
  alles wie vorher. Gleicher Pfad = nur umbenennen (Groß/klein). CMD:
  `if_exist` (Platzhalter, `X\NUL`, `X\`, fehlendes Laufwerk), `COPY A+B A`
  hängt an, `COPY A+B B` wird abgelehnt, `for_redir` setzt die Umleitung je
  Durchlauf ein, `execute_line` wartet auf eine freie Pipe (vier im ganzen
  System; vordere Teile laufen im Hintergrund aus); Zwischenspeicher dafür ist `cbuf`, denn DGROUP von CMD ist
  voll. SED und GREP: Zeilen bis 8.191 Zeichen, `[[:digit:]]` usw.
  (`apps/cclass.h`); SED kann `s///2g` und `0,/re/`, behält die Zeilenenden
  und bricht ab, statt zu kürzen (mit `-i` bleibt die Datei, wie sie war).
  DIFF vergleicht Zeilen ab 4.096 Zeichen hinten Byte für Byte (`same_tail`,
  dort ohne `-i`/`-b`/`-w`). PATCH kopiert Unverändertes direkt aus der
  Datei; ein kaputter Abschnitt, einer über 65.000 Byte oder mit Zeilen über
  4.095 Zeichen lässt die Datei unverändert. Bewusst nicht dabei:
  `{}` in SED, `-e` in GREP (`2>`, `CALL :Marke` usw. seit 6.9, siehe „CMD
  wie NT und 4DOS“).

- Strg+C an der Eingabezeile (Wunsch des Nutzers, 21.11.2026, wie
  COMMAND.COM): `read_line` setzt außerhalb von Stapeldateien den
  SIG_BREAK-Handler (`on_break`), KbdCharIn kehrt beim Signal mit 0 zurück,
  die Zeile wird mit `^C` verworfen; beim Verlassen Handler wieder weg (ein
  laufendes Kind bekommt Strg+C weiter vom Kernel). Vorher war CMD in
  Sitzung 1 taub (do_break übergeht die erste Shell), in START-Sitzungen
  hätte der Kernel CMD beendet. In QEMU geprüft (Zeile, danach VER; BUSY
  per Strg+C beendet). CHKDSK auf NET-USE-Laufwerken: „kann Netzlaufwerke
  nicht prüfen“ über `FSI_REMOTE` (20h) aus DosQFSInfo (blk drv DRV_UFS).
  Freier Platz über 4 GB (vom Nutzer bemerkt: 1 TB frei auf dem Netz-
  laufwerk, DIR zeigte 2 GB; 21.11.2026): `struct ifs_driver.space` füllt
  r[0] Bytes (gekappt) und r[1] KB; fat_space lief bei FAT32 über 4 GB
  vorher über (shl). FAPI 1Eh mit BX | `FREESPACE_KB` (8000h) liefert
  8 Byte (alter Kernel: Fehler -> Rückfall auf Bytes), UFSOP_SPACE `size`
  = KB (SMBCLI aus 64-Bit-Einheiten × Sektoren × Bytes), Stub rechnet KB
  aus den DOS-Bytes. DIR ab 2 GB in MB (SMBCLI kappt die Bytes für alte
  Programme bei 2 GB). DOS-Box bleibt bei 36h (2 GB). In QEMU geprüft:
  6-GB-FAT32 „6.131 MB frei“, Samba-Freigabe 3.814 MB (Server 3.815).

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
  `/I` (Wunsch des Nutzers, 19.11.2026, für Stapeldateien aus NT/Windows):
  angenommen ohne eigene Wirkung – fehlt das Ziel, ist es bei /S oder
  Platzhaltern hier ohnehin ein Verzeichnis; dazu wie NT: Ziel mit `\` am
  Ende ist ein Verzeichnis (keine D/V-Frage). In QEMU geprüft.

- MEM (Wunsch des Nutzers, Stil wie MEM von FreeDOS): Tabelle Speicher /
  Größe / Anteil (Kernel, Programme, AllocSeg, Platten-Cache, DOS-Boxen
  nur wenn belegt, BIOS/Boot/Puffer, Belegt, Frei, Gesamt, Verfügbar),
  darunter der Cache. Prozent über `udiv` (Bit-Schleife)
  und Multiplikation per Schieben (sonst __U4M). Auch auf 5.x.
  Überarbeitet (Wunsch des Nutzers, 02.12.2026: „/C /P wie unter DOS und
  eine bessere Übersicht“): `MEMINFO_V65` (CX ≥ 62) liefert Gruppen, die
  k2misc.c `mem_detail` beim Aufruf aus den Tabellen zählt – Treiber
  (Datendeskriptor DRVC_IDX + 1, nach dem Start gekürzt, dazu ihre
  Kernelsegmente über `kseg_own`), Kernel-Tabellen (alle übrigen KSEG-
  Plätze außer der Bitmap; nicht „unter 1 MB = festes Fenster“ – die
  normale Vergabe legt Kernelsegmente auch unter 640 KB an, damit fehlten
  zuerst 150 KB), Taskverwaltung (kstk_pg, td_pg × td_np, dmab_pg ×
  dmab_np), Sitzungen (vio.c `vio_mem_pg`), Seitentabellen (paging.c
  `pg_tables`, Bitmap über 256 MB `mem_bm_pg/np`), DLLs (neload.c
  `ne_pages`, in apps_kb enthalten), gemeinsame Segmente (shrseg.c
  `shr_pages`), freie Seiten unter 640 KB. Der Rest (QEMU 16 MB: 51 KB) ist
  der feste untere Bereich. `PROC_INFO3` (`struct fapi_proc3`, k2misc.c
  `proc_mem`): Code/Daten/AllocSeg aus der LDT, `shared` = Teilhaber am
  Code. DOS-Boxen (6.9, 29.12.2026, vom Nutzer gemeldet: Task-Manager
  zeigte 0 KB): der Kernel zählt die Seiten je Box (`v86_pg[]`, v86.c,
  swap.c, vmem.c; `box_pages()` = Summe für die Zeile „DOS-Boxen“) mit
  Tabellen, XMS, EMS und DPMI, ohne Ausgelagertes; `alloc_kb` und `kb`
  (PS, TOP, TASKMAN, MSD) nennen sie, `MEM /C` zählt sie in der Summe mit.
  Eine geparkte Box heißt nach ihrem letzten Programm: das Startabbild
  FREEDOS.IMG, das für COMMAND steht, erscheint als COMMAND.COM (vorher
  FREEDOS.IMG, auch mit ATDOSCM.SYS). Geprüft in QEMU und 86Box (386DX/40,
  4 MB: DPMI mit Auslagerung, drei Boxen gleichzeitig, danach wieder 0). MEM ohne Schalter: kurze Übersicht (Gruppen zusammengefasst, eine
  Zeile Konventionell/Auslagerung – vom Nutzer gemeldet: die volle Tabelle
  lief über den Bildschirm), `/F` alles einzeln. MEM: `/C` Programme wie MS-DOS (geteilter Code `*`, in der Summe
  anteilig = einmal), `/P` hält nach Seiten an (nur auf der Konsole,
  `VioGetRows`); das alte `/C` („ohne Cache“) entfällt. Gleiche Quelle auf
  5.x. Gefunden mit einer Probe, die belegte Seitenläufe und die Lage jedes
  gezählten Postens ins DMESG schrieb. Platz: SETVER von Diskette 1 auf
  Diskette 2 (Diskette 1 war mit dem größeren Kernel voll).
  Konventionell zuletzt (Wunsch des Nutzers, 03.12.2026, nach `MEM /F` auf
  dem P3B-F mit 256 MB: „Konventionell frei 16K“): mem.c `alloc_in` sucht
  erst ab 1 MB (`CONV_TOP`), Seiten unter 640 KB nur, wenn darüber nichts
  mehr passt – physisch braucht sie nach dem Start niemand (Boxen haben
  eigene Seiten, ISA-DMA nur unter 16 MB). Geprüft QEMU 16 MB und isapc
  4 MB, 86Box 386DX/40 mit AHA-154x (XCOPY, COMP, Box): konventionell
  300K frei (= alles außer dem Kernel).

- DIR in CMD (vom Nutzer beim DOSKEY-Test bemerkt: `dir /w /o` -> „Datei
  nicht gefunden“, /O galt als Dateimuster): `/O[[:]Folge]` wie MS-DOS
  (N, E, S, D, G, `-` davor kehrt um, `/O` allein = GN, `/-O` hebt auf),
  Sätze zu 64 Byte in einem DosAllocSeg-Segment (`ds_*`, bis 980 Einträge,
  darüber unsortiert; Namen über 51 Zeichen beim Ausgeben neu geholt),
  Shellsort; DIRCMD wird vor der Befehlszeile gelesen; unbekannter Schalter
  -> „Ungültiger Schalter - /X“, `DIR /?` zeigt die Schalter (vom Nutzer
  gemeldet: /? galt als Dateimuster); Muster ohne Endung bekommt `.*` (DIR C* =
  C*.*). In QEMU geprüft. Diskette war dafür voll: die Testprogramme
  MOUSETST, FPUTEST, BUSY, BGTEST, BANKT, SVBG, OPLTEST, VBETEST, VDEMO
  liegen nur noch auf atdos-hd.img (`HDDEMO` in build.sh), Diskette danach
  15 KB frei.

- DOSKEY-Makros (Wunsch des Nutzers, auch 5.2; in QEMU geprüft): in
  CMD (apps/task_cmd.c, `mac_*`) – `DOSKEY name=text`, `name=`,
  `/MACROS`, `/MACROFILE=` (Zeilen name=text, `;` Kommentar), im Text
  `$1`–`$9`, `$*`, `$T` (-> `&`), `$G`, `$G$G`, `$L`, `$B`, `$$`.
  Speicher 4 KB per DosAllocSeg erst beim ersten Makro. Ersetzt wird nur
  die getippte Zeile in der Hauptschleife (nicht in Stapeldateien, nicht
  bei CMD /C), führendes Leerzeichen umgeht es. Je Sitzung (wie NT);
  run_program gibt sie an eine gestartete CMD-Sitzung (nicht /C) weiter:
  `%TEMP%\DKxxxx.MAC` + Variable DOSKEYF, die neue Sitzung lädt und
  löscht die Datei (`mac_pass`/`mac_inherit`). Geprüft: anlegen, $1/$2/$*,
  $T, $G, Liste, Löschen, Leerzeichen, Stapeldatei, MACROFILE, START CMD
  erbt, Datei danach weg.

- SHUTDOWN/POWEROFF/REBOOT (Wunsch des Nutzers): ohne Schalter Rückfrage
  J/N, `/NOW` sofort, `/T:n` Countdown (Esc bricht ab), `/R` Neustart
  (`cmd_shutdown` in task_cmd.c, in QEMU geprüft).

- POWER (6.6, `apps/task_power.c`, Diskette 4): ohne Argument APM-
  Zustand (FAPI 70h `PWR_QUERY`), `POWER STANDBY`/`SUSPEND` schlafen,
  `POWER EVENTS ON|OFF` Anforderungen des BIOS befolgen/abweisen, `/?`
  Hilfe. Weil Diskette 1 voll war, liegen NC.EXE und TELNET.EXE seitdem
  mit POWER.EXE auf Diskette 4 (`HDDOS4`). Einzelheiten
  `docs/TREIBER.md` „APM-Schlaf“.

- **BACKUP/RESTORE**: erledigt (s. Konventionen), die Reste am 25.11.2026
  (Auftrag des Nutzers): (1) Namen außerhalb der Codepage – FAPI 63h
  `FAPI_UNINAME` (fat.c `uni_fapi`, auf das Namensgedächtnis von Unicode
  Stufe 1): BACKUP holt zu einem Pfadteil mit `_` das UTF-16-Original und
  schreibt es als dritte Spalte (UTF-8, nur letzter Pfadteil, jede Stufe
  hat ihre Zeile) in NAMES.nnn; RESTORE meldet es vor dem Anlegen an
  (BX = 1), FAT schreibt dann VFAT bzw. Satz `W`. (2) Bezeichnung aus der
  Box: MS-DOS-BACKUP setzt sie wie DosSetFsInfo (FCB 13h mit erweitertem
  FCB Attribut 08h löschen, dann 3Ch mit CX = 08h „A:BACKUP.001“) – neu
  `DEM_LABEL` (26), Box-Kern fcb.c/file.c (3Ch mit 08h gibt ein NUL-Handle
  zurück). (3) `/F:Größe` formatiert auch eine anders formatierte Diskette
  (`wrong_size`: Sektoren aus DosQFSInfo gegen die Größe), FORMAT neu mit
  `/BACKUP` (wie MS-DOS 5: keine Rückfrage). Geprüft: QEMU (Griechisch/
  Kyrillisch auf VFAT- und EA-Ziel zurück; BACKUP ruft FORMAT – das
  Umformatieren selbst geht in QEMU nicht, die Abbildgröße bestimmt das
  Format) und 86Box 386DX/40 (MS-DOS-5-BACKUP in der Box -> Bezeichnung
  „BACKUP  001“). Die beauftragten Punkte 5, 7, 6, 8 (MODE CON
  RATE/DELAY, Netzdrucker, AT, BACKUP/RESTORE) sind damit alle erledigt.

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
  gesperrt, `MODE LPT1:132,8,P` meldet „Drucker: bereit“. COM5–9 kommen
  von Treibern (23.12.2026, `kernel/comreg.c`, `docs/DDI.md` „Seriell“).
  Bekannte Grenze: COM1–4 empfangen ohne Interrupt, beim Speichern auf
  Platte gehen einzelne Zeichen verloren (86Box P3B-F, 19200 Baud: 1–2
  von 6.000, vor dem 23.12.2026 ebenso; Senden ohne Verlust).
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
  Seit 6.6 (Drucken Stufe 3b, `docs/GUI-WIN16.md`): Schlange und Hilfen in
  `apps/printq.h` (gemeinsam mit PRINTMAN.EXE); Zeile „Gerät Pfad|Titel“
  (`/N:"Titel"`), angehaltene Geräte in `PRINT.HLD` (`/H:`, `/R:`; der
  Hintergrund-Task nimmt dann die erste Zeile eines freien Geräts, ein
  laufender Druck wartet), Fortschritt in `PRINT.STA`; statt „steht noch
  vorne“ prüft er „steht noch in der Schlange“. Dateien in
  `\DOS\SYSTEM\SPOOL\` löscht er nach dem Druck bzw. beim Entfernen.
  Drucker nicht bereit (aus, Papierende): bis 10.12.2026 begann der
  Hintergrund-Task nach 5 s den ganzen Auftrag von vorn – schon
  Gedrucktes kam doppelt. Jetzt schickt er nach 5 s nur den Rest des
  Stücks weiter (kurze Schreibvorgänge zählen mit). In QEMU geprüft
  (`-parallel file:`, zwei Dateien hintereinander, Ausgabe gleich).
  Startet der Hintergrund-Task nicht (`DosExecPgm` scheitert, z. B. Word
  auf 4 MB – die Oberfläche startet PRINT für jeden Spool-Auftrag
  losgelöst, für den zweiten Prozess reichte der Speicher nicht; in
  86Box 386DX/40 blieb der Auftrag in PRINT.QUE liegen), druckt der
  Aufruf selbst („drucke im Vordergrund“). In QEMU geprüft: PRINT.EXE
  außerhalb von `\DOS\COMMAND` (Start von `\DOS\COMMAND\PRINT.EXE /WORK` scheitert),
  Ausgabe gleich, Schlange danach leer.
  Mehrere Programme zugleich (28.12.2026): Wer die Schlange ändert, öffnet
  sie allein (`pq_open` mit `wr`) und liest und schreibt mit demselben
  Handle; alle anderen warten bis zu 5 s, statt sie bei
  `FAPI_ERR_INUSE` für leer zu halten. Eine leere Schlange bleibt als
  Datei mit 0 Byte stehen (Löschen nach dem Schließen träfe einen gerade
  eingereihten Auftrag). Dasselbe gilt für `PRINT.HLD`.
  MSD (in QEMU geprüft): FAPI 49h DosSysInfo – start.asm fragt im Real
  Mode 286/386 (FLAGS Bit 12–15), Koprozessor (FNINIT/FNSTSW; 287 oder
  387-Kern wie 287XL über +inf = -inf nach FNINIT, nur beim 287 gleich), INT 11h,
  BIOS-Datenbereich (COM/LPT), BIOS-Datum/Modellbyte ab; der Kernel sucht
  in F000 und C000:0000–07FF den Namen (`rom_str`: „(C)“/„Copyright“ vor
  „BIOS“ vor dem längsten Text, mit Leerzeichen, ohne '%'). 386 und 486
  unterscheiden ginge nur mit 32-Bit-Befehlen – Anzeige „80386 oder neuer“.
  `MSD /S` Bericht, sonst Vollbild mit Knöpfen. Seit 27.12.2026 (6.8,
  Wunsch des Nutzers: „etwas aufhübschen“) aufgebaut wie das Vorbild,
  eigener Code: Knöpfe aus halben Blöcken (DCh/DFh) mit Schatten, Bild im
  logischen Puffer (`VioGetBuf`), Menüleiste wie in FM. Namen der
  PCI-Geräte aus `apps/pcinames.h` (vorher „VGA, Copyright (C)“ aus dem
  BIOS-Text). Hat MOUSE.SYS keine Belegung, aber USBHID.SYS eine Maus,
  steht dort „USB“ statt „Anschluss unbekannt“. Auf Diskette 7 (vorher 5).
  Geprüft in QEMU: deutsch, englisch, 25 und 50 Zeilen, PS/2- und
  USB-Maus/-Tastatur, RTL8139 mit TCPIP, Bericht, DOS-Box.
  Seit 28.12.2026 (6.8, Wunsch des Nutzers) zeigt „Speicher“ in der
  DOS-Box und unter MS-DOS die Speicherkarte A000–FFFF (je Zeichen 1 KB:
  RAM, ROM, EMS-Rahmen, UMB belegt/frei, unbelegt) und daneben
  konventionell, XMS/HMA, UMB und EMS (`dos_mem` in task_msd.c, nur im
  gebundenen Programm). Gefragt wird DOS selbst: Kette der Speicherblöcke
  (INT 21h 52h, UMBs kurz über 5803h eingebunden), INT 2Fh 43xxh, INT 67h;
  ROMs an 55AAh, lauter FFh gilt als unbelegt, geschrieben wird nichts.
  Der Platz von MSD selbst zählt als frei. Geprüft in QEMU mit ATDOSCM:
  „Frei“ auf das Byte wie MEM, dazu XMS, UMB und EMS wie dort, Bericht.
  Ebenso ohne EMS-Rahmen, mit DOS=LOW ohne UMB und EMS, mit FreeDOS-Kern.
  ROM nie weiß (vom Nutzer auf dem P3B-F gemeldet: zu grell), erst blau,
  seit 6.9 auf seinen Wunsch ein helleres Grau (Raster `C_ROM`, heller
  als das Fenster);
  darunter XMS-Treiber, größter XMS-Block, A20 und DPMI. Werte dort wie
  MSD von Microsoft; dieses zeigt Shadow-RAM hinter Karten-BIOS als RAM –
  wir nennen ROM, was die ROM-Kennung trägt, und schreiben zum
  Unterscheiden nicht in das BIOS einer Karte.
  Grafikkarte und PCI-Geräte in der Box (28.12.2026, vom Nutzer gemeldet:
  dort stand nur „VGA“): der DOS-Stub kennt `DosBusInfo` nicht, MSD fragt
  daher das PCI-BIOS der Box selbst (INT 1Ah B1xxh, `pci_scan`; Busse
  hinter Brücken aus Register 19h, weil B101h nur Bus 0 nennt – dort sitzt
  AGP), dazu BIOS-Texte aus dem ROM und VESA (4F00h) statt „Modi (FAPI)“.
  Nur MSD, an der Box nichts geändert. QEMU: Cirrus auf Bus 0 und 1.
  USB-Geräte in der Box (28.12.2026, 6.9, vom Nutzer gemeldet): MSD fragt
  den Monitor über INT E0h 33h (`docs/DOSBOX.md`), Maus und Tastatur
  erscheinen dort ebenso als USB. QEMU: Hub, Tastatur, Maus, Stick; ohne
  USB-Treiber unverändert. 86Box P3B-F: USB-Maus, Stick und die Matrox
  Millennium II AGP (Bus 1).
  Kernelmeldungen in der Box (30.12.2026, 6.9, vom Nutzer gemeldet: der
  Menüpunkt zeigte nur „Diese FAPI-Anwendung kann nicht im Real Mode
  ausgeführt werden“): `DMESG.EXE` ist jetzt gebunden und holt das
  Protokoll über INT E0h 34h (Stub `klog_box`), alle Schalter gehen, auch
  von Hand in der Box; unter MS-DOS sagt es, dass es keine gibt. Dabei
  behoben: Strg+C brach `DosSleep` gebundener Programme nicht ab
  (`DMESG -w`). QEMU mit 4 und 32 MB: Ausgabe gleich der nativen, `-T`,
  `-x`, `-l`, `-n`, `-c`, `-w`; 86Box P3B-F und 386DX/40 mit 4 MB: MSD-Menü, `-w`.
  Laufwerke auf der Übersicht (28.12.2026, 6.9, Wunsch des Nutzers) mit
  Doppelpunkt wie im Vorbild, aber alle, auch SUBST: bis 8 mit Lücke, bis
  18 ohne (6 je Zeile, ab 13 dritte Zeile), darüber nur die Buchstaben.
  CPU und PCI in der Box auf dem 486 (28.12.2026, 6.9, vom Nutzer gemeldet:
  „80386“ und keine Karte): `is486` fragt das AC-Bit selbst, weil der Stub
  nur bis zum 386 unterscheidet; das PCI-BIOS der Box (`pci_svc`) meldete
  „kein PCI“, wenn auf Platz 0 nichts steckt – beim SiS 85C496 sitzt die
  Host-Brücke auf Platz 5. 86Box: `486sp3c` mit Matrox Millennium II,
  `asus386` (bleibt 80386, kein PCI); QEMU: Pentium III. Den Koprozessor
  sucht MSD dort mit FNINIT/FNSTSW, wenn INT 11h keinen nennt (AMI-BIOS
  des `asus386`; geprüft dort mit und ohne 387).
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
  Alt allein (EDIT-Menü) unter MS-DOS (vom Nutzer gemeldet: ging nicht –
  das BIOS meldet bloßes Alt nicht): Stub `alt_poll`/`kbd_peek_a` liest
  die linke Alt-Taste aus 0418h Bit 1 (ohne erweiterte Tastatur 0417h
  Bit 3), Alt allein unten und wieder los ohne Taste dazwischen ->
  KEY_ALT, erst zwei BIOS-Takte nach dem Loslassen (kommt bis dahin
  eine Taste, verfällt es); eine gelesene Taste bei gedrücktem Alt
  macht das Loslassen wirkungslos (sonst schloss es das eben mit
  Alt+B geöffnete Menü wieder). In QEMU in der Box (FreeCOM, gebundenes
  EDIT) geprüft: Alt, Alt+B/D/S, Esc, Tippen, je zweimal.
  Nachgezogen (vom Nutzer vermisst: XCOPY ging in der Box nicht):
  XCOPY, MOVE, DELTREE, CHOICE, REPLACE, LABEL, MSD gebunden (beide
  Zweige). Auf main dafür MOUSETST/FPUTEST nicht mehr gebunden und
  SOUND.WAV nur auf der Platte – sonst war die Diskette voll (danach
  11,5 KB frei). Stub `disk_free`: Phantomlaufwerk B: (440Eh meldet einen
  anderen Buchstaben) nicht anfassen – MSD fragte sonst in der Box
  „Insert diskette in drive B:“. In QEMU in der Box (6.0) und in RBOX
  (5.2) geprüft: XCOPY /S, MOVE, DELTREE, REPLACE /A, CHOICE, LABEL,
  MSD /S.

- Taskmanager (Wunsch des Nutzers: hängende DOS-Box beenden; in QEMU
  geprüft: START DOSBOX, TASKMAN /L zeigt sie, im Vollbild Entf + J ->
  beendet): FAPI 54h DosProc (kernel.c, mit Kernelsperre) PROC_INFO
  liefert `struct fapi_proc` je Platz, PROC_KILL = `task_end` wie
  end_programs (rc 255); `proc_prot`: eigener Task, seine Aufrufer und
  die Shell der ersten Sitzung nicht. `TASKMAN.EXE` (apps/task_taskman.c):
  Vollbild mit Liste (jede Sekunde neu), Entf mit Rückfrage, `/L`, `/K n|
  Name` (auch ohne Endung); beendet Kinder zuerst (`kill_tree`).
  Vom Nutzer auf dem P3B-F bestätigt. Taste (Wunsch des Nutzers):
  Strg+Umschalt+Esc wie Windows NT (Strg+Esc wäre OS/2/Win 3.1, der
  Nutzer verwechselt es mit Alt+Esc) – kbd.c setzt `kbd_tm_req` (geht wie
  Alt+Esc nie an die Box), sched ruft `taskman_key` wie do_break, wenn
  die Kernelsperre frei ist: läuft TASKMAN, dessen Sitzung nach vorn,
  sonst X:\DOS\COMMAND\TASKMAN.EXE vom Startlaufwerk in neuer Sitzung. In QEMU
  mit HANG.COM (`CLI; JMP $` in der Box vorn) geprüft: Taste, Box
  beendet, CMD macht weiter. Vom Nutzer auf dem P3B-F bestätigt.

## CMD wie NT und 4DOS (6.9, 30.12.2026)

Anregung des Nutzers: 4DOS. Gelesen wurde nur dessen Handbuch, kein
Quelltext; die Stapelsprache folgt NT, damit vorhandene Dateien laufen.
Alles in `apps/task_cmd.c`, geprüft in QEMU (`tests/durchsicht/cmd/stapel.sh`,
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
(bis 6.8 lief B immer); `ELSE` steht hinter einer Klammer. Fehlt die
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

## CFDISK (6.7, 23.12.2026)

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
- **Prüfung** (QEMU, nur Plattenabbilder; reine Logik): leere Platte mit
  FAT32, HPFS und ext2, sofort formatiert und beschrieben (`fsck.fat`,
  `hpfsck`, `e2fsck` sauber); Linux-Aufteilung ergänzt und gelöscht
  (`sfdisk -d`); 28 logische Laufwerke nur ansehen; benutztes
  Laufwerk gelöscht -> Neustart; JOIN; Start von Diskette, logisches
  Laufwerk aktiv, `FORMAT /S`, Start davon; 50 Zeilen, Maus, `LANG=EN`.
  FDISK alt gegen neu mit gleichen Tasten: Bilder und Abbilder gleich,
  beim Löschen auf der Linux-Platte unterscheiden sich nur die jetzt
  erhaltenen EBRs.

## GPT (6.7, 24.12.2026)

Wunsch des Nutzers: mehr als vier gleichrangige Partitionen, auch als
Startplatte („In 6.7 mit Start von GPT“). Nur auf `main`.

- **Format** in `include/gpt.h` (Feldlagen, Kennungen, Kurzarten `GT_*`),
  gemeinsam für Kernel, Programme und Startcode (`build/gptoff.inc`
  entsteht daraus). Die Kurzarten sind Bytes wie Typen im MBR, damit
  `ptype` und die Tabellen der Werkzeuge gleich bleiben: 07h = Daten,
  83h = Linux, 82h = Swap, EFh = EFI-System.
- **Kernel** `kernel/gpt.c` (KTEXT5): steht im MBR ein Eintrag EEh, liest
  `mount_disk` die GPT; Prüfsummen von Kopf und Einträgen müssen stimmen,
  sonst gilt die Kopie am Plattenende. Bis 128 Partitionen je Platte,
  Buchstaben für Daten und Linux (EFI-System, Swap, Wiederherstellung und
  MS reserviert nicht). `vol[].part` ab 128 = GPT (`IS_GPTPART`).
  Wechselplatten nehmen wie beim MBR die erste passende Partition.
- **Programme** `apps/gptlib.c`: lesen, schreiben, anlegen, auflösen,
  `gpt_settype` für FORMAT und CONVERT. Geschrieben wird erst die Kopie,
  von der nicht gelesen wurde – fällt dabei der Strom aus, bleibt immer
  eine gültige. Fremde Kennungen, Namen und Attribute bleiben erhalten.
- **`DosQFSInfo` setzt `FSI_GPT`**: `ptype` 07h heißt dann nur „Daten“, das
  Dateisystem steht in `fsname`. FORMAT ohne `/FS:` nimmt auf solchen
  Partitionen FAT, ab 512 MB FAT32.
- **CFDISK** und **DISKMAN**: auf einer Platte ohne Partitionen wählt
  „Typ“ bzw. „MBR/GPT wechseln“ die Tabelle. Alle Partitionen sind
  gleichrangig (in `lg[]`), höchstens 24 je Platte (`MAXLOG`), Anfang auf
  1 MB ausgerichtet; Platten mit mehr oder über 2 TB nur zum Ansehen.
  FDISK zeigt bei GPT nur den Hinweis auf CFDISK, `FDISK /MBR` schreibt
  den passenden Startcode.
- **Vergrößerte Platte** (etwa in einer VM): die Kopie der Tabelle liegt
  dann mitten auf der Platte. Der neue Platz erscheint gleich als frei,
  beim nächsten Schreiben zieht die Kopie ans neue Ende. Eine Partition
  davor verlängert DISKMAN („Verlängern“).
- **Start auf BIOS-PCs** `boot/gptmbr.asm` (440 Byte, 286-Code): liest den
  vorderen Kopf und startet die Partition mit dem Merkmal „Legacy BIOS
  Bootable“ („Aktiv“ in den Werkzeugen), per INT 13h/42h auch jenseits
  von Zylinder 1023, sonst per CHS. Die Bootsektoren der Dateisysteme sind
  dieselben wie beim MBR. Die Kopie am Ende nutzt der Startcode nicht:
  ist der vordere Kopf kaputt, meldet er „GPT defekt“. SETUP setzt das
  Merkmal und den Startcode, wenn sie fehlen, und ruft für GPT-Platten
  CFDISK statt FDISK. UEFI-Start gehört zu 7.0.
- **Grenze 2 TB** je Platte: Sektornummern haben in 6.x 32 Bit.
- **Prüfung** (QEMU): Platte von `sgdisk` mit acht Partitionen (FAT16,
  FAT32, HPFS, ext2, EFI, Swap); FORMAT mit allen Dateisystemen, CONVERT
  FAT -> ext2 und HPFS; CFDISK und DISKMAN anlegen, löschen, aktiv, MBR ->
  GPT, danach je `sgdisk -v`, `hpfsck`, `e2fsck` ohne Fehler; vorderer Kopf
  gelöscht, beide gelöscht, Platte von 2 auf 3 GB vergrößert, 2000 GB,
  3 TB (nur ansehen), USB-Stick; Start von FAT16, FAT32, HPFS und ext2;
  SETUP von CD auf GPT; MBR-Platte wie bisher. 86Box: 386DX/40 mit 4 MB
  und AHA-154xC (Start von FAT32, HPFS, ext2; CFDISK, FORMAT, DISKMAN),
  P3B-F (Start von einer Partition hinter 8,4 GB; das Award-BIOS startet
  mit Schutz-MBR ohne aktiven Eintrag).

### Datenträger ohne Partitionstabelle (27.12.2026)

Viele USB-Sticks beginnen gleich mit einem Dateisystem; wo sonst die
Partitionstabelle steht, liegt dann Startcode oder Text. `no_table()` in
`apps/partlib.c` erkennt das (Sprung am Anfang, dazu die Kennung von NTFS
oder exFAT oder ein FAT-BPB und keine gültigen Einträge) und setzt
`nopart`: Die Tabelle gilt als leer, `write_mbr` und `put_code` schreiben
nichts. FDISK zeigt solche Datenträger nur an. CFDISK („Typ“) und der
Festplatten-Manager („MBR/GPT wechseln“) legen auf Wunsch eine neue
Tabelle an (Zustand `DS_FS` in `apps/partplan.h`); alle Dateien darauf
gehen dabei verloren.

## DISKMAN (6.7, 24.12.2026)

Wunsch des Nutzers: ein Festplatten-Manager in der Oberfläche. Bedienung
nach GParted (Balken je Platte, Änderungen sammeln, dann anwenden), das
Einhängen nach der Datenträgerverwaltung von Windows. Eigener Code:
`apps/task_diskman.c`, `DISKMAN.EXE` in `\DOS`, Diskette 7.

- **Gemeinsames Modell** `apps/partplan.c`/`partplan.h`: aus CFDISK
  herausgelöst – alle Platten einlesen, Zeilen bilden, anlegen, löschen,
  aktiv, Typ (`plan_*`, nur im Speicher), `plan_write`. CFDISK und
  DISKMAN haben nur noch Oberfläche und Meldungen; die Tabellen selbst
  bleiben in `partlib.c`.
- **Startplatte:** `plan_write` sperrt die ganze Platte; sind dort Dateien
  offen (Auslagerungsdatei, laufende Programme), öffnet es sie mit
  `DRV_OPEN_TABLE` und sperrt nur die Laufwerke, die wegfallen oder sich
  ändern. Der Kernel (`dasd_rw`, `vol_covers`) weist dann jeden
  Schreibzugriff in ein eingehängtes Laufwerk ab. So lässt sich freier
  Platz hinter C: ohne Neustart nutzen. Das Startlaufwerk selbst lässt
  sich nicht löschen, formatieren oder umhängen.
- **Teiler** (Wunsch des Nutzers, 6.9, 29.12.2026): die Fuge zwischen
  Balken und Liste lässt sich mit der Maus ziehen, von einer Platte bis
  auf eine Zeile Liste. Passen nicht alle Platten hinein, rastet sie auf
  ganze Platten ein; ist mehr Platz, werden die Balken höher (52 bis 120
  Bildpunkte je Platte). Die Höhe steht als `[Diskman] Bars=` in der
  WIN.INI, ohne den Eintrag wie bisher ein bis vier Platten, je nach
  Platz. Dabei behoben: der Bereich war um den Rahmen zu niedrig, die
  letzte Platte galt als verdeckt (Bildlaufleiste schon bei zwei Platten).
  Geprüft in QEMU mit zwei und vier Platten, auch als Vollbild.
- **Schritte:** vor jeder Änderung wird die Platte im Speicher kopiert
  (`struct step`, eigenes Segment, bis 40); Rückgängig legt sie zurück.
- **Anwenden** (`apply_tick`, ein Schritt je Takt, das Fenster bleibt
  bedienbar): Tabellen schreiben, `FORMAT.EXE` je Partition im
  Hintergrund (Ausgabe über eine Pipe, die ein Thread liest), Bezeichnung
  setzen, einhängen (`DosAssignDrive`, `DosJoin`), `MOUNT=`-Zeilen der
  CONFIG.SYS nachziehen (alte Fassung CONFIG.BAK). Kennung ist die
  Bezeichnung, wenn sie eindeutig ist, sonst die Seriennummer; Zeilen
  gelöschter Partitionen verschwinden.
- **Verlängern** (Auftrag des Nutzers, 24.12.2026): geht, wenn direkt
  hinter der Partition Platz frei ist; der Anfang bleibt, Daten werden
  nicht verschoben. `plan_grow_room`/`plan_grow` in `partplan.c` ändern
  die Größe in der Tabelle (MBR, GPT, logische Laufwerke); liegt der
  Platz hinter der erweiterten Partition, wächst sie mit. Beim Anwenden
  folgt auf die Tabelle `CONVERT X: /GROW /AUTO` (prüft mit CHKDSK, dann
  UGROW). Benutzte Laufwerke, also auch C:, kommen in `\AUTOCHK.LST` und
  wachsen beim Neustart. Reicht FAT16 nicht (65.524 Cluster), fragt
  DISKMAN nach FAT32; FAT12 und FAT16 mit 512-Byte-Clustern enden bei 8
  bis 32 MB, weil sie sich nicht umwandeln lassen. Ist die Partition schon
  größer als ihr Dateisystem, wächst nur dieses. „unfertig“ heißt: ein
  Vergrößern wurde unterbrochen, „Verlängern“ führt es zu Ende.
  Der Kernel behält beim Neueinlesen (`part_rescan`) ein Laufwerk mit
  gleichem Anfang und mehr Platz samt Buchstabe, auch wenn es benutzt
  wird; das Dateisystem kennt seine Größe selbst.
- **Grenzen:** Ordner ohne Leerzeichen und Kommas; nach dem Neustart
  höchstens drei Partitionen als Ordner oder ohne Laufwerk; HPFS und ext
  brauchen ihre `IFS=`-Zeile; Verschieben und Verkleinern gibt es nicht;
  Disketten und USB-Sticks bleiben unberührt. GPT-Platten: siehe unten.
- **Prüfung** (QEMU): FAT, FAT32, HPFS und ext3 in einem Zug angelegt,
  formatiert und als Buchstabe, Ordner und ohne Laufwerk eingehängt, auch
  nach dem Neustart; zwei Buchstaben getauscht; vorhandene Partition von
  FAT auf FAT32 umgestellt; eingehängte Partitionen samt erweiterter
  gelöscht; neue Partition auf der Startplatte im laufenden System;
  `fsck.fat`, `hpfsck`, `e2fsck` ohne Fehler; `LANG=EN`. 86Box
  (386DX/40, 4 MB, AHA-154xC): FAT, HPFS und ext3 auf einer zweiten Platte
  angelegt, formatiert und eingehängt, „Aktiv“ gesetzt, nach dem Neustart
  alles wieder an seinem Ort, Prüfprogramme ohne Fehler.

Verlängern, geprüft in QEMU: sechs Partitionen in einem Zug (FAT16, FAT32,
HPFS, ext2, ext3 auf MBR und GPT, erweiterte Partition wächst mit),
C: mit HPFS und von FAT16 nach FAT32 auf vergrößerter Platte, vergrößerte
GPT-Platte, benutztes und als Ordner eingehängtes Laufwerk, FAT12 und
FAT16 an ihrer Grenze, nach einem Abbruch zu Ende geführt. Inhalte gleich,
`fsck.fat`, `hpfsck`, `e2fsck` ohne Fehler. 86Box (386DX/40, 4 MB,
AHA-154xC): logische Laufwerke mit FAT32 und ext2 samt erweiterter
Partition, ebenso ohne Fehler.

## UGROW und CONVERT /GROW (6.7, 24.12.2026)

Auftrag des Nutzers: Partitionen verlängern, wenn dahinter freier Platz
liegt (etwa nach dem Vergrößern der Platte einer VM), statt sie zu
löschen und neu anzulegen. Der Anfang bleibt, wo er ist. `UGROW.EXE`
(`\DOS\COMMAND`, Diskette 6) lässt das Dateisystem auf die Größe seiner Partition
wachsen; `CONVERT X: /GROW` prüft vorher mit CHKDSK und merkt ein belegtes
Laufwerk (C:) für den nächsten Start vor. Die Partition selbst muss schon
größer sein; beides in einem Schritt macht DISKMAN („Verlängern“).
Laufwerke unter 34 MB lässt `/FS:FAT32 /GROW` erst als FAT16 wachsen,
weil UFAT32 sie sonst als zu klein ablehnt. `UGROW X: /TEST` zeigt nur, was ginge. ERRORLEVEL: 0
gewachsen, 1 schon so groß wie möglich, 2 Unterbrochenes offen (`/TEST`),
3 Fehler, 4 Aufruf.

- **Ablauf** (`apps/task_ugrow.c`): Zuerst entsteht alles Neue im neuen
  Platz, das alte Dateisystem bleibt unberührt. Geänderte Verwaltungs-
  sektoren stehen dort als Protokoll. Ein einziger Schreibzugriff ersetzt
  dann den Bootsektor durch den Kopf „ATGROW1“; von da an gilt das Neue,
  und das Protokoll wird übertragen, der echte Bootsektor zuletzt.
- **Stromausfall:** vor dem Kopf ist nichts passiert, danach setzt ein
  zweiter Aufruf fort (`CONVERT X: /GROW` oder `UGROW X:`). So lange nimmt
  der Kernel die Partition als nicht formatiert (`grow_open` in
  `kernel/modfs.c`), auch wenn ein ext-Superblock schon passt. War es C:,
  von Diskette starten. Die Reihenfolge sichert `DosWrite` mit 0 Byte auf
  das gesperrte Laufwerk: es schreibt den Platten-Cache weg.
- **FAT** (`ugrow_fat.c`): Die FAT wird länger, der Datenbereich beginnt
  einige Cluster später. Die Daten bleiben liegen, nur die ersten Cluster
  ziehen ans Ende; alle Clusternummern (FAT, Verzeichnisse, `EA DATA. SF`)
  werden umgerechnet. FAT12/FAT16 enden bei 4.084 bzw. 65.524 Clustern;
  mehr geht mit `CONVERT X: /FS:FAT32 /GROW`. MS-DOS auf der Partition
  braucht danach einmal sein `SYS`.
- **HPFS** (`ugrow_hpfs.c`): neue Bänder wie bei FORMAT, die Bitmap des
  angebrochenen Bandes und das Verzeichnis der Bitmaps neu; der Superblock
  schaltet mit einem Sektor um, daher ohne Protokoll. Bis 64 GB. Den
  letzten Sektor, den FORMAT belegt hält, gibt vorher `UHPFS X: /F /LAST`
  frei. Fällt der Strom direkt nach dem Umschalten aus, meldet CHKDSK
  einige verlorene Sektoren.
- **ext2/ext3** (`ugrow_ext.c`): neue Gruppen; braucht die Gruppentabelle
  mehr Blöcke, nimmt UGROW den Vorrat von mke2fs (`resize_inode`, danach
  aufgelöst) oder eine Lücke, sonst rücken Bitmaps und Inode-Tabelle
  weiter und die Datenblöcke dahinter ziehen um. Nicht: ext4-Merkmale,
  offenes Journal (erst `CHKDSK /F`), mehr als 512 umziehende Blöcke.
- **Prüfung** (QEMU): 17 Testlaufwerke von 3 bis 300 MB auf bis zu 1,1 GB,
  meist fast voll, mit langen Namen, auch `EA DATA. SF`, einige zweimal
  hintereinander; danach Inhalte gleich, `fsck.fat`, `hpfsck` und
  `e2fsck -fn` ohne Fehler. Stromausfall an neun Stellen über ein
  Schreibprotokoll der Platte nachgestellt und fortgesetzt. Startlaufwerk
  C: mit HPFS und mit FAT16 -> FAT32, danach gestartet. 86Box (386DX/40,
  4 MB, AHA-154xC): FAT16, FAT32, HPFS und ext2, ohne Fehler.

## DEVMGR (6.7, 24.12.2026)

Wunsch des Nutzers: ein Geräte-Manager in der Oberfläche, im Aussehen wie
bei Windows 2000. Erste Stufe, nur Anzeige (Entscheidung des Nutzers):
Treiber laden, entfernen oder eintragen kann er nicht, dafür nennt er
`SETUP /HW`. Eigener Code: `apps/task_devmgr.c`, `DEVMGR.EXE` in `\DOS`,
Diskette 6; Aufruf über die Gruppe „Verwaltung“ des Programm-Managers
oder Systemsteuerung, „System“, „Geräte-Manager...“.

- **Ansichten**: Geräte nach Typ, nach Verbindung (Computer, PCI-Bus,
  Brücken, ISA) und Ressourcen nach Typ (DMA, E/A, IRQ). „Ausgeblendete
  Geräte anzeigen“ nimmt Treiber ohne eigene Hardware dazu (Box-Module,
  Dateisysteme). Geräte ohne Treiber stehen offen unter „Andere Geräte“.
  IDE- und SATA-Controller ohne Laufwerk zeigt er nicht (Wunsch des
  Nutzers, P3B-F mit reinem SCSI, 25.12.2026), nur bei „Ausgeblendete
  Geräte anzeigen“, dort ohne Warnzeichen: `IDE.SYS` und `AHCI.SYS`
  bleiben ohne Laufwerk nicht geladen, es fehlt also nichts.
  Seit 6.10 (31.12.2026) gilt das auch für SCSI-, SAS-, RAID- und
  NVMe-Controller, aber nur, wenn ihr Treiber in der `CONFIG.SYS` aktiv
  ist, es also versucht hat (`read_cfg`); fehlt die Zeile, bleibt das
  Warnzeichen. Anlass: VMware Fusion legt einer VM vom Typ Windows 10
  einen leeren LSI-SAS- und einen leeren NVMe-Controller bei, beide
  standen trotz `SETUP /HW` als „ohne Treiber“ da. Dieselbe VM meldet die
  Kamera des Wirts als USB `0E0F:000B`, Steuerung und Datenstrom einzeln:
  heißt jetzt einmal „USB-Kamera“ (Klasse 0Eh; Ton ebenso
  „USB-Audiogerät“), einen Treiber dafür gibt es nicht. Geprüft in QEMU
  (q35, AHCI, `mptsas1068` und `nvme` leer und mit Platte, `usb-audio`);
  eine USB-Kamera kennt QEMU nicht.
  Ebenso der IDE-Anschluss einer PnP-Soundkarte (AWE32, SB16:
  `CTL2011`), bis 30.12.2026 als „Creative IDE-Controller“ ohne
  Treiber gemeldet. Einen eigenen Treiber braucht er nicht: Hängt ein
  CD-Laufwerk daran, findet `IDE.SYS` es als dritten oder vierten Kanal
  (1E8h/IRQ 11, 168h/IRQ 10). In 86Box geprüft (P3B-F, AWE32 PnP, mit
  und ohne CD-Laufwerk, 900-KB-Datei gelesen und verglichen).
  USB-Geräte (Hub, Tastatur, Maus, Massenspeicher, seriell) stehen nur
  da, wenn sie stecken (`UQ_LIST`, `docs/USB.md`), Maus und Tastatur
  wie bei NT unter „Eingabegeräte (HID)“ und als HID-Maus bzw.
  -Tastatur unter „Mäuse“ und „Tastaturen“; vorher zeigte er statt
  der Geräte die geladenen Klassentreiber `USBHID.SYS` usw.
- **Eigenschaften**: Allgemein (Typ, Hersteller, Ort, PCI- oder
  PnP-Kennung, Zustand), Treiber (Datei, Datum, Größe, Betriebsart,
  Fähigkeiten aus `DRV_INFO`), Ressourcen samt „Gemeinsam genutzt mit“.
- **Woher**: PCI, ISA-PnP und angemeldete Ports/IRQ/DMA über `DosBusInfo`,
  Treiber über `DosDrvInfo`/`DosDrvDdi`, Laufwerke über `DosDiskInfo`; die
  Bausteine jedes AT (Zeitgeber, Interrupt- und DMA-Controller, Uhr) sind
  fest eingetragen. Welcher Treiber zu einer Karte ohne Treiber passt,
  steht in `\DOS\SYSTEM\HW.LST` (aus `tools/treiber.def`). Gelesen werden
  nur Kernelauskünfte, der Geräte-Manager fasst keinen Port an.
- **Symbole**: 24 eigene Bilder 16×16 als Textraster in `tools/mkicons.py`
  (`DEVICONS`), beim Bauen `devicons.h`.
- **Grenzen**: Speicherbereiche von PCI-Karten und Modellnamen der Platten
  zeigt er nicht, dafür fehlt ein Kernelaufruf. ISA-
  Karten ohne Plug and Play sieht er nur, wenn ein Treiber sie bedient.
  Der Name ist der, den der Treiber meldet.

Geprüft: QEMU (PCI mit RTL8139, SB16, UHCI, dazu AHCI, HD-Audio, e1000 und
VirtIO ohne Treiber; ISA-Rechner mit 4 MB; 16 und 256 Farben; Maus und
Tastatur; Englisch) und 86Box (386DX/40, 4 MB, AHA-154xC, NE2000, SB AWE32,
GD5434, serielle Maus; P3B-F mit Trio3D, AIC-7xxx, RTL8139, UHCI).

## CFGEDIT (6.8, 26.12.2026)

Die CONFIG.SYS im eigenen Fenster bearbeiten (Entscheidung des Nutzers:
ein Fenster in der Art von MSCONFIG statt eines Zweigs in REGEDIT).
`apps/task_cfgedit.c`, `CFGEDIT.EXE` in `\DOS`, Diskette 6; Aufruf über
„CONFIG.SYS“ in der Gruppe „Verwaltung“ des Programm-Managers (neue
Installationen) oder Systemsteuerung, „System“, „CONFIG.SYS...“.

- **Liste**: ein Eintrag je Zeile mit Kästchen. Abschalten setzt `REM `
  davor, Einschalten nimmt es weg. Darunter steht die Erklärung, die in
  der Datei über dem Eintrag steht. Ändern, Neu, Löschen, nach oben und
  nach unten; abgeschaltete Einträge lassen sich ausblenden.
- **Tasten**: Leertaste schaltet, Eingabe ändert, Einfg/Entf, Strg+Pfeil
  verschiebt, F1 zeigt sie.
- **Die Datei bleibt das Original**: gearbeitet wird im Text
  (`ctl_cfg.c`), Kommentare, Leerzeilen und Unbekanntes bleiben Byte für
  Byte. Beim Verschieben wandert die Erklärung mit.
- **REM-Zeilen**: Als abgeschalteter Eintrag gilt `REM SCHLÜSSELWORT=Wert`
  mit bekanntem Schlüsselwort, wenn kein erklärender Satz folgt (zwei
  Leerzeichen, `: `). Wäre eine Zeile so nicht wiederzuerkennen, schreibt
  CFGEDIT `REM @AUS@ ` davor; für den Kernel ist beides ein Kommentar.
  Neue Schlüsselwörter in `is_rem()` nachtragen.
- **Treiberteile** (`REM @TREIBER x@` bis `REM @ENDE@`) schreibt
  `SETUP /HW` neu. Darum verschiebt CFGEDIT nichts über die Marken und
  legt neue Zeilen dahinter an.
- **Speichern**: erst Kopie nach `CONFIG.BAK`, dann die Datei, danach das
  Angebot zum Neustart. Scheitert das Schreiben, kommt die Kopie zurück.
  Über 16 KB (Grenze des Kernels) speichert es nicht. Hat ein anderes
  Programm die Datei inzwischen geändert, fragt es.

Geprüft in QEMU (4 und 8 MB, deutsch und englisch, Tastatur und Maus):
Dateien vorher und nachher verglichen, Neustart mit geänderter Datei,
auch mit abgeschaltetem `IDE.SYS`. Reine Programmlogik, daher ohne 86Box.
Nicht nachgestellt: volle Platte beim Speichern.
