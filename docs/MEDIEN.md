# Medien-Bibliothek, Video und Player (6.10)

Begonnen am 31.12.2026. Vorgaben und Reihenfolge stehen in `docs/FAHRPLAN.md`
„6.10: Video“, der Ton-Unterbau in `docs/CODEC.md`. Dieses Dokument beschreibt,
wie die Teile zusammenhängen, was fertig ist und wie geprüft wird.

## Stand

| Teil | Dateien | Stand |
|---|---|---|
| Schnittstelle für Bild, Spuren, Zeiten | `codec/codec.h` 1.5, `codec/reader.h` 1.2 | fertig |
| Dateileser MPEG-1 | `codec/rd/mpeg.c` → `MPEG.RDR` | fertig, QEMU |
| Bilddekoder MPEG-1 | `codec/mpeg1/` → `MPEG1.COD` | fertig, QEMU |
| Bibliothek für Programme | `apps/medlib.c` | fertig, QEMU; Player, PLAY und THUMB nutzen sie |
| Bildausgabe in der Oberfläche | `gui/gvideo.c`, `apps/guivid.c` (`GuiVideo…`) | fertig, QEMU (16, 256, High und True Color) |
| Medienplayer | `apps/task_player.c` → `PLAYER.EXE` | fertig, QEMU und 86Box; ersetzt `MEDIA.EXE` |
| Alte AVI-Formate | `codec/oldvid/` → `OLDVID.COD` | fertig, QEMU |
| MIDI und Audio-CD | `apps/medmidi.c`, `apps/medcd.c` | fertig, QEMU (MIDI) und 86Box |
| DivX 3, MS-MPEG4 v2 | `codec/msmpeg4/` → `MSMPEG4.COD` | fertig, QEMU |
| Dateileser AVI | `codec/rd/avi.c` → `AVI.RDR` | fertig, QEMU |
| AC-3 | `codec/av/` → `AV.COD` | fertig, QEMU und 86Box (`docs/CODEC-AV.md`) |
| Bilddekoder aus libavcodec (H.264, HEVC, VP9, MPEG-2/4 …) | `codec/avv/` → `AV….COD`, nur Setup-CD | fertig, QEMU und 86Box (`docs/CODEC-AVV.md`) |
| Dateileser FLV, TS/M2TS, WMV/ASF, Ogg/OGM, RealMedia, MXF, APE/Musepack; MPEG-2 in `mpeg.c` | `codec/rd/flv.c`, `ts.c`, `asf.c`, `ogv.c`, `rm.c`, `mxf.c`, `apempc.c`, nur Setup-CD | fertig, QEMU |
| Tondekoder aus libavcodec (DTS, TrueHD, WavPack, RealAudio …) | `codec/avv/sndblk.c` → `AVSND*.COD`, nur Setup-CD | fertig, QEMU |
| Dateileser MP4/MOV und MKV/WebM | `codec/rd/mp4.c`, `mkv.c` → `MP4.RDR`, `MKV.RDR` | fertig, QEMU |
| Vorschaubilder im Datei-Manager | `apps/task_thumb.c` → `THUMB.EXE`, `apps/task_winfile.c` | fertig, QEMU und 86Box |

Leser und Dekoder sind angemeldet; `MPEG.RDR` und `MPEG1.COD` liegen auf
Diskette 8, `AVI.RDR` auf Diskette 4, `MSMPEG4.COD` und `OLDVID.COD` auf Diskette 5. Zu sehen
ist ein Film im Medienplayer; PLAY spielt von einer `.MPG` nur den Ton.

## Aufbau

    Datei -> Dateileser (*.RDR) -> Pakete je Spur, mit Zeit
          -> Dekoder Ton (*.COD)   -> Soundkarte (gibt den Takt)
          -> Dekoder Bild (*.COD)  -> Umrechnen auf das Bildschirmformat -> Fenster

Leser und Dekoder kennen kein Betriebssystem und behalten nichts in Variablen:
Den Speicher gibt der Rufer. So laufen mehrere Filme nebeneinander, und die 7.x
nimmt dieselben Quellen als 32-Bit-DLL. Die 6.x spielt nur ab; Schreiber und
Verdichter kommen als weitere Modularten in der 7.x dazu.

**Auf Erweiterung angelegt** (gewünscht): Jede Struktur nennt ihre Größe und
hat genullte Reserven, Neues kommt nur hinten dazu. Zeiten haben 64 Bit
(`struct cod_t64`), Raten sind Brüche, die Zahl der Spuren ist offen, Bilder
dürfen 4:2:0, 4:2:2, 4:4:4 oder RGB mit mehr als 8 Bit sein. Großzügig ist
damit die Schnittstelle, nicht der Speicher: Was die 6.x nicht kann, lehnt sie
sauber ab.

### Zeiten

Jede Spur nennt ihre Zeitbasis `tnum/tden` in Sekunden. Beim Bild ist das die
Dauer eines Bildes, die Zeit also die **Bildnummer** ab 0; beim Ton zählt sie
die Werte. Damit ist jede Stelle bildgenau benennbar, auch bei 29,97 Bildern je
Sekunde. Dateileser und Dekoder zählen mit demselben Code (`codec/mpvtime.h`).

**Timecode** (`codec/timecode.h`): Der Dekoder nennt ihn je Bild, sofern der
Film einen hat (MPEG-1: im Kopf jeder Bildgruppe), samt Drop-Frame. Der
Dateileser nennt den des ersten Bildes, damit ein Programm auch ohne Dekoder
zwischen Timecode und Bildnummer umrechnen kann (`tc_count`, `tc_make`).

### Springen

`RD_SEEKT` stellt den Leser auf das letzte vollständige Bild (I-Bild) vor der
gewünschten Stelle und sagt, welches es ist. Danach `CX_VFLUSH` und
`CX_VDECODE` mit `CV_CATCH` und der gewünschten Nummer: Der Dekoder rechnet
still bis dorthin und liefert genau dieses Bild. MPEG-1 hat keinen Index; der
Leser grenzt die Stelle über die Zeitstempel ein und liest dort die Bildköpfe.

### Bilddekoder

Eigene Aufträge `CX_VOPEN` bis `CX_VDRAW` mit `struct codec_vreq`, weil
Eingabe und Bild nicht im Gleichschritt laufen: `CX_VFEED` gibt Daten in
beliebigen Stücken, `CX_VDECODE` holt Bilder in Zeigefolge. Kommt der Rechner
nicht nach, lässt `CV_SKIPB` die Bilder aus, auf die sich keines bezieht,
`CV_SKIPREF` alles bis zum nächsten I-Bild. `CX_VDRAW` rechnet das letzte Bild
in Streifen um (`codec/vidout.h`): Farbwürfel 6×6×6 gerastert für 256 und 16
Farben, 15, 16, 24 und 32 Bit, auf jede Größe.

Hat der Prozessor MMX (`vo_cpu` in `codec/vidmmx.asm` fragt CPUID und CR0.EM),
rechnen `MPEG1.COD` und `MSMPEG4.COD` damit: Farben nach 15, 16 und 32 Bit acht
Punkte auf einmal (`vidmmx.asm`), Verschieben, Aufaddieren und Spalten der IDCT
(`codec/bldmmx.asm`, gemeinsame IDCT `codec/sidct.h`). Daneben steht immer der
Weg in C für 386 bis Pentium; `OLDVID.COD` hat nur ihn. DivX 3 ist mit und ohne
MMX Bit für Bit gleich. MPEG-1 nimmt mit MMX die IDCT aus FFmpeg statt der von
pl_mpeg und liegt damit näher an ffmpeg (um 60 statt 56 dB), die Farben weichen
höchstens 2 Stufen ab. Der Bildkern liest die Koeffizienten außerdem über eine
Tabelle und rechnet nur belegte Spalten; das hilft auch ohne MMX (Befehle je
Film: MPEG-1 1080 → 831 Millionen in C, 589 mit MMX; DivX 3 3412 → 1920).

`MPEG1.COD` nimmt Bilder bis 720×576 und belegt dafür höchstens 2,4 MB, bei
352×288 etwa 1 MB. Der Bildkern ist pl_mpeg (Dominic Szablewski, MIT) in der
Festkomma-Fassung aus `rmagic/pl_mpeg.h`; beide Programme nutzen dieselbe Datei.
Ohne B-Bilder zeigt er jedes Bild sofort, sonst mit dem Verzug, den das Format
verlangt.

### DivX 3 (`MSMPEG4.COD`)

MS-MPEG4 v3 (DivX 3, `DIV3`, `DIV4`, `MP43`) und v2 (`MP42`), eigener Dekoder
von 35 KB statt libavcodec (dort 100 KB und mehr, nur ein Strom je Block). Ablauf
und Tabellen nach FFmpeg 8.0 (`codec/msmpeg4/tables.h`, LGPL-2.1+). Braucht
einen 486 und 1,9 MB, Bilder bis 720×576. Kein B-Bild: Kommt der Rechner nicht
nach, geht es erst am nächsten I-Bild weiter.

**DivX 3 in einer `.MPG`:** Manche Dateien tragen den Bilderstrom in einer
MPEG-1-Hülle. Er hat keine Startcodes, und die Pakete schneiden mitten durch die
Bilder; wo eins endet, weiß nur, wer es dekodiert. Der Leser erkennt den Fall am
ersten Paket, nennt die Bildrate nach den Zeitstempeln und gibt den Strom ohne
Grenzen weiter. Die Bildgröße steht nirgends: Der Dekoder probiert die üblichen
durch, `md_open` fragt sie ihm ab. Beim Springen beginnt der Leser 252 Bilder
früher (I-Bilder kommen höchstens alle 250), und der Dekoder sucht sich das
späteste I-Bild davor. Fast jede Folge von Byte lässt sich als ganzes Bild lesen,
Probieren allein genügt also nicht. Sicher ist der Zusatzkopf hinter jedem I-Bild
(Bildrate, Bitrate, in einem Film immer dieselben 17 Bit): den suchen, dann davor
den Anfang, von dem aus das Lesen genau dort endet. Die Bildnummer ergibt der
nächste Zeitstempel, er gilt dem ersten Bild, das in seinem Paket beginnt.

### AVI (`AVI.RDR`)

Eine Bildspur, bis fünf Tonspuren (die erste spielbare zählt), Dateien über 1 GB
(OpenDML, weitere `RIFF AVIX`). Gesprungen wird über `idx1`; wo der fehlt oder
endet, läuft der Leser die Stücke selbst ab und erkennt I-Bilder am ersten Byte.
Stand aller Spuren alle paar hundert Einträge gemerkt, damit nicht jeder Sprung
von vorn zählt. Ton, der zum gesuchten Bild gehört, aber davor liegt, wird
mitgelesen. Ein leeres Stück zählt als Bild, das vorige bleibt stehen.

Manche alten Dateien nennen im Index jedes Bild ein Schlüsselbild. Sind bei
Cinepak, Video 1 oder RLE die ersten 256 Einträge alle so gekennzeichnet, glaubt
der Leser dem Index nicht und springt vom Anfang aus.

### Alte AVI-Formate (`OLDVID.COD`)

Cinepak (`cvid`), Microsoft Video 1 (`CRAM`, `MSVC`, 8 und 16 Bit), RLE8 und
unkomprimierte Bilder (`codec/oldvid/`), auch mit Farbtafel, die sich im Film
ändert. Läuft ab dem 386, ohne Koprozessor. Indeo fehlt; das konnte auch die
frühere Medienwiedergabe nicht. MCI für Win16-Programme behält seinen eigenen
Dekoder (`gui/vdec.c`), damit Windows-Programme ohne 32-Bit-Block auskommen.

### MIDI und Audio-CD

Beides läuft nicht durch Dateileser und Dekoder, hängt aber an derselben
Schnittstelle: `struct md_ext` (`apps/medlib.h`) nennt Öffnen, Schließen, Laufen,
Anhalten, Springen und Abfragen. Ein Programm trägt nur die Arten ein, die es
will (`exts`), sonst wird der Code nicht mitgebunden. Für das Programm bleibt es
eine `struct md`: `md_open`, `md_play`, `md_seek`, `md_ms` gelten unverändert. Die
7.x ersetzt nur diese beiden Dateien, falls sie andere Geräte hat.

- **MIDI** (`medmidi.c`): `.MID` Format 0 und 1, `.RMI`, Zeiten nach Takt oder
  SMPTE, bis 1 MB und 64 Spuren. Ausgabe über den MIDI-Mapper (`MIDIMAP.INI`, jetzt
  gemeinsam in `include/midimap.h`), sonst MPU-401, sonst die FM-Klänge aus PLAY
  (`apps/fmsynth.h`). Beim Springen werden Instrumente, Regler und Tonhöhe bis zur
  Stelle nachgeholt, ohne Töne zu spielen.
- **Audio-CD** (`medcd.c`): Pfad `cdda:` oder `cdda:D`. Jede Spur ist ein Eintrag
  (`items`, `item`, `md_item()`), Datenspuren werden übersprungen, am Ende folgt
  die nächste Spur. Der Ton geht vom Laufwerk direkt in die Soundkarte; hat der
  Rechner dieses Kabel nicht, bleiben die Spuren als `Spur01.WAV` im CD-Laufwerk.
- **Lautstärke** stellt der Player je Quelle (Wellen, FM, CD). Die Sound Blaster 16
  beginnt mit stummem CD-Eingang: Steht der Regler auf 0 und nennt `MIXER.INI` ihn
  nicht, stellt der Player ihn auf 75. Eine selbst eingestellte 0 bleibt.

### Bibliothek (`apps/medlib.h`)

Je Film eine `struct md`, die das Programm anlegt; mehrere zugleich gehen. Die
Bibliothek kennt keine Oberfläche: Sie meldet fertige Bilder über `show`. Ein
Bild liegt im Format des Bildschirms in gemeinsamen Segmenten, damit es ein
anderer Prozess ohne Kopie zeichnen kann.

    md_open  md_play  md_pause  md_seek (ms)  md_goto (Bild)  md_step (+-n)
    md_poll  md_ms    md_format (Bildschirm umgestellt)  md_tctext  md_tcframe

Fünf Threads, solange der Film läuft:

| Thread | Arbeit |
|---|---|
| Leser | liest voraus und verteilt die Stücke auf die Spuren (siehe „Der Ton geht vor“) |
| Dekoder | dekodiert und rechnet um, zwei Bilder umgerechnet, mit `CF_AHEAD` bis zu sechs fertige im Dekoder |
| Bild | zeigt zur rechten Zeit, mit Vorrang |
| Ton | dekodiert in einen Ring von 64 KB |
| Karte | schreibt den Ring in die Soundkarte (zeitkritisch) |

- **Uhr**: was die Soundkarte gespielt hat; ohne Ton oder nach dessen Ende die
  Uhr des Rechners. Ein Programm kann eine eigene einsetzen (`clock`), damit ein
  Takt von außen später dazukommen kann; gebaut ist keiner.
- **Zu langsam**: ab 60 ms Rückstand fallen B-Bilder weg, auf die sich keines
  bezieht, ab 0,5 s alle B-Bilder, ab 3 s (ohne `CF_AHEAD` 1,5 s) alles bis zum
  nächsten I-Bild. Viermal je Sekunde kommt trotzdem ein Bild, der Ton läuft durch.
- **Pause** beendet nur den Ton. Leser und Bild bleiben stehen, deshalb kommen
  Einzelbilder vorwärts sofort; rückwärts ist es ein Sprung.
- Fehlt der Dekoder nur für eine Spur, spielt die andere (`verr`, `aerr`).

Mehrere Dekoder zugleich: `apps/codblk.h` hält jeden Block in einer `struct
cb_ctx`, `codthk.asm` ist wiedereintrittsfest. Der Kernel führt dafür 192
gemeinsame Segmente ohne Namen neben den 32 mit Namen (`kernel/ipctab.h`).

### Bild in der Oberfläche (`GuiVideo…`)

Der Player läuft als eigener Prozess, gezeichnet wird in GUI.EXE. Das Bild
wandert dabei nicht durch Nachrichten: Der Bildthread schreibt es im
Format des Bildschirms (`GuiVideoFormat`) in gemeinsame Segmente, `GuiVideoShow`
nennt nur die Nummer (`GN_VIDEO`, `struct gnvideo` in `include/guiproto.h`), und
die Hauptschleife der GUI (`gv_pump`) zeichnet beim nächsten Durchlauf. Der
Aufruf wartet auf nichts, ein verdecktes oder träges Fenster bremst den Film
nicht. Je Film ein Platz, höchstens acht; endet ein Programm mitten im Film,
räumt `gv_reap` auf. Bei 16 und 256 Farben gerastert auf den Farbwürfel der
Palette, sonst direkt. Beschreibung der Aufrufe: `docs/GUI-REFERENZ.md` „Filme“.

### Medienplayer (`PLAYER.EXE`)

Seit 31.12.2026 der einzige Player der Oberfläche; er ersetzt die
Medienwiedergabe `MEDIA.EXE` (entschieden am 31.12.2026, auch mit Blick auf die
7.x: Der Player setzt auf die Medien-Bibliothek, MEDIA auf MCI). Der kleine
CD-Spieler bleibt. Vorhandene Symbole und Zuordnungen auf `MEDIA.EXE` stellen der
Programm-Manager und der Datei-Manager selbst um, SETUP entfernt beim
Aktualisieren die alte Datei.

Menüleiste, Bild, unten eine schmale Leiste: Spielen/Pause, Stopp, ein Bild
zurück und vor, Schieber, Zeit oder Timecode (Klick auf die Zeit schaltet um),
Lautstärke. Im Vollbild ist nur der Film da; die Leiste kommt mit der Maus und
geht nach zwei Sekunden wieder. Tasten: Leertaste, Pfeile (links und
rechts 5 Sekunden, bei Pause ein Bild, mit Strg immer 5 Sekunden; auf und ab
Lautstärke), Komma und Punkt (Einzelbild), Pos1 und Ende, F11, F, Alt+Eingabe und Esc
(Vollbild), T (Timecode), W (Wiederholen), 1 bis 3 (Größe), Strg+O, Strg+G
(Gehe zu: Zeit oder Timecode), dazu wie bei QuickTime J, K, L (zurück, Pause, spielen
oder vor; mit gehaltenem K bildweise) und Alt mit den Pfeilen (Anfang, Ende, volle
Lautstärke, stumm), Bild auf und Bild ab (vorige und nächste Spur der
CD). Musikdateien, MIDI und Audio-CDs („Datei/Audio-CD“) spielt er ebenso. Solange ein Film
läuft, startet kein Bildschirmschoner. Der Datei-Manager öffnet `.MPG`,
`.MPEG`, `.MPE`, `.M1V` und `.AVI` damit.

„Ansicht/Codec-Informationen“ (Taste I) öffnet ein Fenster daneben: Datei und
Dateileser, je Bild und Ton Codec mit Kennung, Dekoder mit Datei, Auflösung,
Bildrate, Rate, Kanäle, Bitrate und Sprache, dazu laufend Bildnummer,
ausgelassene Bilder und Tonlücken. Die Angaben stehen in `struct md` (`vt`, `at`,
`rname`, `rmod`, `vmod`, `amod`, `fsize`), ein anderes Programm kann sie ebenso
zeigen. Neu gezeichnet wird zweimal je Sekunde, und nur, was sich änderte.

Falle: Ein Mausklick auf ein Kindfenster gibt ihm den Fokus (gui/user.c), die
Tasten kommen dann nicht mehr im Hauptfenster an. Der Player gibt den Fokus
bei `WM_SETFOCUS` zurück.

### Vorschaubilder

Liegt im Ordner ein Film, zeigt der Datei-Manager (Ansicht „Baum und
Verzeichnis“) unter dem Baum ein Feld für die Vorschau: ein Bild von höchstens
144×108 Punkten, darunter Größe und Laufzeit. Es erscheint, wenn die Auswahl
0,4 s auf einem Film steht; „Optionen/Filmvorschau“ schaltet es ab
(`ATFILE.INI`, `Filmvorschau=0`).

Das Bild holt ein eigenes kleines Programm im Hintergrund, `THUMB.EXE`
(`\DOS\SYSTEM`, Diskette 6), mit Klasse „nur im Leerlauf“ (`PRTYC_IDLE`). Der
Datei-Manager lädt so weder Leser noch Dekoder, ein kaputter Film oder ein
langsames Netzlaufwerk hält ihn nicht auf, und geht der Benutzer weiter, beendet
er es einfach. Übergeben wird in einem gemeinsamen Segment, das dem
Datei-Manager gehört (`include/thumb.h`). In der 7.x geht es durch eine Leitung
(`docs/KERNEL7-START.md` „Vorschaubilder im Datei-Manager“).

THUMB springt auf ein Achtel des Films und nimmt das vollständige Bild davor
(`nearkey` in `medlib.h`, sonst wären bis zu einigen hundert Bildern zu
dekodieren); ist es einfarbig (Schwarzbild), folgen ein Drittel und die Hälfte.
Den Ton öffnet es nicht (`mute`). Die letzten acht Bilder bleiben im Speicher (in
High Color je 31 KB), solange Datei, Größe, Datum und Bildschirmmodus gleich
sind; auf die Platte kommt nichts. Geht es nicht, steht dort „Keine Vorschau (n)“
mit dem Fehler `MDE_*` aus `medlib.h` (etwa ohne Dekoder bei Indeo); beim
nächsten Auswählen wird es neu versucht.

Läuft nebenher ein Film mit Ton, nimmt sich THUMB vom Laufwerk nur ein Viertel
der Zeit, sonst reicht ein Netzlaufwerk nicht für beide: Der Spieler hält das
gemeinsame Segment `\SHAREMEM\MEDLIB.RUN`, die Bibliothek setzt dann `pace` in
`struct rdr_req`, und `MPEG.RDR` und `AVI.RDR` warten nach jedem Zugriff dreimal
so lange, wie er gedauert hat. Die Vorschau kommt dann erst nach rund 40 s.
Beim Öffnen von DivX 3 in einer MPEG-Hülle liest `MPEG.RDR` nur noch rund 140 KB
statt 1 MB.

Es läuft nie mehr als ein THUMB: Der Datei-Manager wartet, bis das beendete
wirklich weg ist, und hält die Vorschau an, wenn er selbst etwas öffnet (sie
beginnt 3 s später neu). Vorher lebten abgebrochene weiter (`docs/BIGLOCK.md`,
`kill_req`) und teilten sich mit dem Medienplayer jeden Auftrag ans
Netzlaufwerk; der Film kam nicht in Gang, und das System sah hängend aus.

### Lesen am Stück

`MPEG.RDR` und `AVI.RDR` lesen über `codec/rd/rdfile.h`. Geht es der Reihe nach
weiter, holt es bis zur nächsten 16-KB-Grenze voraus; nach einem Sprung nur, was
verlangt ist. Vorher waren es zwei bis drei kleine Zugriffe je Paket, und am
Netzlaufwerk kostet jeder einen ganzen Hin- und Rückweg: bei etwa 6 ms fehlten
von 42 s Ton 19 s, jetzt nichts mehr (86Box, Pentium II 233, Video-CD-Film,
signiertes SMB).

`MP4.RDR`, `MKV.RDR` und `TS.RDR` (`RD_BIG`) gehen seit 01.01.2027 weiter: Sie lesen
nur glatte Stücke von 16 KB. SMBCLI hat erst dann die nächsten bis zu zwölf schon
unterwegs (`docs/NETZWERK.md` „Netzlaufwerke an schnellen Leitungen“), wenn
lückenlos in genau dieser Größe gelesen wird; vorher wartete jeder Zugriff eine
volle Laufzeit, und der Film blieb auch bei schneller Leitung hängen.

- `MP4.RDR` hält drei Stücke zugleich (`RDSLOTS`: Bild, Ton, Tabellen) und liest in
  der Reihenfolge der Datei, solange der Ton Vorrat hat (`inorder`). Erst wenn die
  Bibliothek `now` nennt, geht der Ton voraus.
- Ein Film von zwei Minuten in MP4: 2.431 statt 12.966 Zugriffe, davon 687 statt
  12.438 mit Sprung. Eine MKV von 145 MB: 2 Sprünge statt 7.106.

QEMU, SMB mit 8 bis 20 ms Laufzeit, MP4 mit 1,7 Mbit/s: vorher 360 Tonlücken und
Bild 575, wo jetzt Bild 1036 steht, mit einer kurzen Lücke am Anfang; auch Pausen
von 0,8 s überbrückt der Vorrat. MKV mit 48 Mbit/s und sieben Spuren, 4 bis 10 ms:
624 statt 55 Bilder in derselben Zeit.

### Der Ton geht vor

MP4-Dateien legen Bild und Ton oft sekundenweise hintereinander ab. Bei HD ist
ein solches Stück Bild über 1 MB groß; bis es in der Warteschlange ist, kam der
Ton dahinter zu spät oder galt sogar als zu Ende. Seit 01.01.2027:

- Der Vorrat für Bilder fasst 4 MB (bis 01.01.2027 1, dann 2 MB), ab 640×480 werden 1,5 MB
  vorausgelesen.
- `MP4.RDR` merkt, wenn mehr als 128 KB Bild am Stück kommen, und liest den Ton
  dann zwei Sekunden voraus (`order`).
- Die Bibliothek nennt dem Leser die Stelle der Wiedergabe (`now` in `struct
  rdr_req`). Liefert das Laufwerk weniger, als der Film braucht, lässt `MP4.RDR`
  Bilder bis zu einem I-Bild aus, das noch rechtzeitig kommt (`late`). Der Film
  steht dann kurz, der Ton läuft durch.
- Kommt der Dekoder nicht nach, der Vorrat ist voll und der Ton geht aus,
  lässt die Bibliothek bis zum nächsten I-Bild weg (`keyskip`).
- Bildweise zurück (`md_step` mit n < 0, 01.01.2027): Das heißt vom I-Bild davor neu
  dekodieren. Ein laufender Schritt wird nicht abgebrochen, höchstens zwei weitere
  warten (`back`, `md_poll` holt sie nach); `cur` ist ab dem Sprung das Ziel.
  `TS.RDR` merkt sich das zuletzt gefundene I-Bild und sucht nicht jedes Mal neu,
  angehalten dekodiert niemand voraus. Nachgestellt in QEMU mit einem 1080i-Film von
  einem gebremsten SMB-Laufwerk (40 MB/s): 20-mal Pfeil links ließ das Bild vorher
  über 9 s stehen, jetzt geht es sofort zurück. Ein Bildvorrat für schnelleres
  Zurück ist nur vorgemerkt (7.x).

QEMU, MPEG-4 mit AAC, Ton in der Aufnahme gemessen: 9 und 14 Mbit/s von der
Platte hörten vorher nach 1,4 s auf, jetzt läuft der Ton bis zum Ende. 3 Mbit/s
in Stücken von einer Sekunde von einem gebremsten Netzlaufwerk (SMB, rund 250
KB/s): vorher 29 Tonlücken von rund 0,8 s, eine je Sekunde, jetzt keine.
Grenze: Liegen Bild und Ton fein verschachtelt, hilft das Auslassen nicht, weil
der Ton nur mit dem Bild zusammen vom Laufwerk kommt; ist es zu langsam, setzt
der Ton weiter aus. Die anderen Dateileser kennen `now` noch nicht. `now` nennt die Bibliothek nur,
wenn vom Ton weniger als 12 KB da sind. Geht ihm trotz Platz der Vorrat aus,
wartet der Dekoder bis 50 ms je Bild, damit Leser und Netz zum Zug kommen.

**Ende oder nur leer?** (01.01.2027) Läuft die Schlange der einen Spur über,
während die andere leer ist, ist eine Datei mit weit auseinander liegenden Spuren so
nicht zu spielen; die leere Spur gilt dann als zu Ende. Bis Build 3550 geschah das
sofort. In einer dunklen Szene nimmt der Dekoder aber Sekunden winziger Bilder auf
einmal ab, und der Ton füllt seine Schlange: Ein UHD-Film hörte so nach 37 s auf.
Ebenso endete der Ton, wenn ein Bild von mehreren MB die Schlange füllte und der
Dekoder noch rechnete. Jetzt muss die volle Schlange zwei Sekunden lang
stillstehen, und ein Dekoder mitten in einem Bild zählt nicht.

Ist der Vorrat für Bilder voll und fehlt Ton, liest die Bibliothek nur die
Tonspur weiter. `MKV.RDR` und `ASF.RDR` übergehen die Bilder dazwischen und machen
danach erst beim nächsten I-Bild weiter, sonst wären die folgenden grau.

### Vollbild

Ausgelassene Bilder beim Wechsel zwischen Fenster und Vollbild kommen fast alle
aus dem Vollbild selbst, das Umschalten kostet ein bis drei (86Box, Pentium
II/233, Millennium II, 1152×864 in True Color, Video-CD-Film): ein Bild zu
zeichnen dauerte 65 ms. Seit 01.01.2027 gehen die gestreckten Zeilen gleich auf
die Karte statt erst alle in den Schatten (`vid_out` in `gui/gdi.c`, nur wenn
die Karte maßgeblich ist und `DDI_ROWS` kann); in gut 4 s Vollbild fehlen 50
statt 71 Bilder.

## Prüfung

`tests/codec/video.sh` (Linux, `gcc -m32`, ffmpeg) erzeugt Filme und prüft den
fertigen Block `MPEG1.COD` zusammen mit dem Dateileser (`vrun.c`): 25 und 29,97
Bilder je Sekunde mit B-Bildern und Ton, 720×576 ohne B-Bilder, Drop-Frame,
reiner Videostrom und Video-CD-Hülle.

- Zahl der Bilder wie ffmpeg, Abstand über 55 dB (Rundung der IDCT).
- je Film 60 zufällige Sprünge: das gelieferte Bild ist Punkt für Punkt
  dasselbe wie beim Durchlauf.
- Verfälschte und abgeschnittene Dateien unter ASAN/UBSAN, 200 je Film, ohne
  Zugriff außerhalb. Dabei gefunden und auch für die ReelMagic behoben: der
  Bildkern las bei kaputten Filmen hinter seiner Begrenzungstabelle und behielt
  Reste eines abgebrochenen Blocks.

`tests/codec/msmpeg4.sh` prüft `MSMPEG4.COD` und `AVI.RDR` ebenso: v3 und v2 mit
MP3, PCM und ADPCM, zwei Tonspuren, ohne Index, abgeschnitten; jedes Bild
Bit für Bit wie ffmpeg (`-idct simple`), je 60 Sprünge samt den 40 Bildern
danach, Zeiten des Tons nach dem Springen (`avicheck.c`), verfälschte Dateien
unter ASAN. Eine 1,17 GB große AVI-Datei nur im Leser. Eine echte `.MPG` mit
DivX 3 (10.211 Bilder, I-Bilder bis 250 auseinander): alle Bilder ohne Fehler,
150 von 150 Sprüngen genau. In QEMU spielt der Player sie und eine `.AVI`
(31.12.2026).

`tests/codec/medtest.c` (bauen mit `medtest.sh`) prüft die Bibliothek in AT-DOS:
spielen, anhalten, fünf Bilder einzeln vor und zurück, springen, Ende; dasselbe
Bild muss auf jedem Weg gleich aussehen, Zeit und Timecode müssen hin und
zurück stimmen. QEMU, 16 MB, 31.12.2026: vier Filme (25 und 29,97 Bilder,
Drop-Frame ohne Ton, Video-CD) ohne Fehler und ohne ausgelassene Bilder; auf
einem künstlich langsamen Rechner fallen Bilder weg, der Ton bleibt ohne Pause.
Ton aus Film und MP3 in der Aufnahme höchstens 3 Stufen neben ffmpeg
(`aufn.py`). ACMTEST und WAVETEST wie vorher.

Medienplayer in QEMU (31.12.2026): 16, 256, High und True Color, Fenster und
Vollbild, Einzelbild, Timecode, Gehe zu, Schieber mit der Maus, MP3, zwei
Player zugleich, teilweise verdecktes Fenster, Player im Task-Manager mitten im
Film beendet (Speicher kommt zurück, der nächste spielt), Texte mit `LANG=EN`.

86Box, P3B-F mit Pentium II/233, 32 MB, S3 Trio3D/2X, SB16 (31.12.2026):
MPEG-1 352×288 mit 25 Bildern je Sekunde und MP2 in High Color 800×600 läuft
flüssig, Last laut Task-Manager 61 % im Fenster und 95 % im Vollbild. DivX 3
352×288 mit 25 Bildern: 53 % und 96 % mit MP3 mono, 53 % und 93 % mit AC-3 5.1
(Testbild). Pentium 75 mit 16 MB und derselben Karte: DivX 3 mit MP3 läuft,
der Rechner ist aber voll ausgelastet (ausgelassene Bilder nicht gezählt).

Dieselbe Maschine mit 256 MB, Millennium II, 1152×864 in True Color, Film einer
Video-CD (352×240, 29,97 Bilder, 1,4 Mbit/s), Datei- und Task-Manager offen
(31.12.2026): vor MMX 95 % und nur 23 Bilder je Sekunde, jetzt 38 % und alle 30,
von einem Netzlaufwerk (SMB, RTL8139) 51 bis 55 %. Am Mitschnitt keine Aussetzer,
auch nicht, während die Vorschau eines zweiten Films vom selben Netzlaufwerk
lädt (vorher 204 Lücken, zusammen 17 s). Pentium 75 ohne MMX: derselbe Film läuft
nach einer Lücke beim Anlaufen (0,5 s) ohne Aussetzer.
Die 38 % gelten mit halb verdecktem Film (der Task-Manager lag darüber);
unverdeckt sind es 57 %, denn dann kostet jeder Bildpunkt den Weg zur Karte. Ob
die Platte am IDE- oder am SCSI-Anschluss hängt, macht nichts aus.

Vorschaubilder (31.12.2026): QEMU mit DivX 3, AC-3-Ton, MPEG-1, Cinepak und einer
kaputten Datei; schnelles Blättern durch die Liste bricht laufende Aufträge ab,
nach neun Durchgängen ist nach dem Ende der Oberfläche genauso viel Speicher
belegt wie nach zweien. 86Box: auf dem Pentium II/233 und dem Pentium 75 (High
Color) steht das Bild spätestens fünf Sekunden nach der Auswahl.

Alte AVI-Formate (31.12.2026): `tests/codec/oldvid.sh` vergleicht jedes Bild
mit ffmpeg und springt je Film an zufällige Stellen, dazu fremde Filme der Zeit;
der Player zeigt Cinepak, Video 1 und RLE8 in QEMU. MIDI: Töne, Tempowechsel,
Pause, Springen und Mapper am Mitschnitt aus QEMU nachgemessen, Abspielen über FM auch in
86Box. Audio-CD in 86Box (P3B-F, Pentium II/233, SB16, SCSI-CD mit einer Daten-
und drei Tonspuren): Spurwechsel, Ende, Pause, vorige und nächste Spur, Tonhöhe
am Mitschnitt richtig. Umstellen alter Gruppen und Zuordnungen in QEMU.

Noch nicht geprüft: MIDI über einen echten MPU-401 im Player, MPEG-1 von anderen Verdichtern als ffmpeg,
Wechsel des Bildschirmmodus bei laufendem Film.
