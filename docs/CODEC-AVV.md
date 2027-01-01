# Bild- und Tondekoder aus libavcodec (6.10)

Gewünscht am 31.12.2026: der Medienplayer soll abspielen, was libavcodec
hergibt, auch H.264 und HEVC. Dazu gehören die Dateileser für MP4/MOV und
MKV/WebM, FLV, TS, WMV, Ogg, RealMedia, MXF, APE und Musepack. Nur abspielen, nur 6.x ab 486 mit Koprozessor, nicht `5.x`. Maßstab
für das Tempo sind VMs; auf Pentium und Pentium II laufen die neuen Formate
nur klein, die alten behalten dort ihre eigenen, schnelleren Dekoder
(`MPEG1.COD`, `MSMPEG4.COD`, `OLDVID.COD`).

## Module

Jedes Modul ist ein flacher 32-Bit-Block nach `codec/codec.h` 1.6 mit mehreren
Dekodern; der Player lädt nur das eine, das der Film braucht. Welche Dekoder
unter welcher Kennung darin stecken, steht allein in `codec/avv/module.txt`.

| Modul | Formate | Art |
|---|---|---|
| `AVMPEG.COD` | MPEG-4 (DivX 4–6, Xvid), MPEG-2, H.263, H.261, Flash-Video, WMV 1/2, RealVideo 1/2, Sorenson 1 | frei |
| `AVVPX.COD` | VP9, VP8, Theora, VP3 bis VP7 | frei |
| `AVPRO.COD` | ProRes, DNxHD, DV, MJPEG, JPEG 2000, v210, unkomprimiert, HAP | frei |
| `AVLOSS.COD` | FFV1, HuffYUV, Ut Video, Lagarith, PNG | frei |
| `AVSCRN.COD` | Bildschirmaufnahmen: QuickTime RLE, ZMBV (DOSBox), CamStudio, TechSmith, Flash Screen, VMware | frei |
| `AVOLD.COD` | Indeo 2 bis 5, Apple Video/Graphics, QPEG, TrueMotion, ASUS | frei |
| `AVRAR1.COD` bis `AVRAR5.COD` | rund 60 seltene Formate | frei |
| `AVSND.COD` | Ton: AAC aus dem Digital-TV (ADTS, LATM; nur der Kern AAC-LC), DTS, TrueHD/MLP, Speex, AMR, TTA, WavPack, WMA Voice, Nellymoser, Flash-ADPCM | frei |
| `AVSNDO.COD` | Ton: RealAudio (14.4, 28.8, Cook, Sipro), ATRAC3, QDesign, MACE, GSM (QuickTime) | frei |
| `AVSNDW.COD` | Ton: Indeo Audio, Voxware, TrueSpeech, GSM und G.723.1 in AVI, IMA (QuickTime), Yamaha-ADPCM | frei |
| `AVSNDL.COD` | Ton: Monkey's Audio (APE ab 3.20), Musepack (SV7, SV8), RealAudio Lossless (01.01.2027) | frei |
| `AVH264.COD` | H.264, Sorenson 3 | Patente |
| `AVHEVC.COD` | HEVC | Patente |
| `AVVC1.COD` | VC-1, WMV 3, RealVideo 3 bis 6 | Patente |
| `AVVVC.COD` | VVC | Patente |
| `AVAAC.COD` | Ton: AAC vollständig, auch HE-AAC (SBR, PS) und USAC, aus MP4, MKV, ADTS und LATM (01.01.2027) | Patente |
| `AVSNDX.COD` | Ton: E-AC-3 (Dolby Digital Plus), WMA Pro, WMA Lossless | ungeklärt |
| `AVEXTRA.COD` | CineForm, Fraps, MagicYUV, SheerVideo, Canopus, DXV, NotchLC, Pixlet, AVS u. a. | ungeklärt |

**Patente**: Auf H.264 (USA bis mindestens 2031), HEVC, VC-1 und VVC laufen noch
Patente. Diese Module (Art P) kommen deshalb nicht mit AT-DOS, liegen nicht
fertig im Repository und kommen in kein Release. `build-avv.sh` baut sie nach
`codec/avv/pat/` (von Git übergangen), `AVPAT=1 ./build.sh` legt sie auf die
Setup-CD und das Plattenabbild – wie `EXFAT_RW` bei exFAT nur für den eigenen
Gebrauch. Wer die Dateien hat, kopiert sie nach `\DOS\SYSTEM`; angemeldet sind
sie schon (`apps/codreg.c`), was fehlt, meldet der Player. Maßstab, was frei ist,
war vorsichtig die Liste der Dekoder, die Fedora ausliefert; `AVEXTRA.COD` und
`AVSNDX.COD` enthalten, was dort nicht steht. Von DTS-HD Master Audio spielt der
Player nur den DTS-Kern, das letzte Patent darauf läuft bis 2027. MPEG-2, MPEG-4 und AC-3 sind abgelaufen.
Für SBR und PS (HE-AAC) gibt es keine sichere Quelle, dass sie frei sind
(`docs/CODEC-AV.md`); Fedora liefert nur AAC-LC aus. Deshalb baut `build-avv.sh`
seit dem 01.01.2027 auch `AVSND.COD` ohne sie (`codec/av/aaclc.h`, wie `AV.COD`),
und `AVAAC.COD` enthält alles. Die Bibliothek nimmt es für HE-AAC, wenn es da ist
(`he_aac` in `apps/medlib.c`), sonst spielt der Kern mit halber Bandbreite.

**Lizenz**: FFmpeg 8.0 ohne GPL- und Nonfree-Teile, LGPL-2.1-or-later; dazu der
Auspacker aus zlib 1.3.1. Vermerke und Prüfsummen in `codec/avv/README.txt`, auf
der CD `AVVIDEO.TXT`.

## Aufbau

- `codec/avv/vidblk.c`: Hülle um `CX_VOPEN` … `CX_VDRAW`. Pakete hinein, Bilder
  in Zeigefolge heraus; Farbumrechnung aus allem, was libavcodec liefert (4:2:0
  bis 4:4:4, 8 bis 16 Bit, RGB, Farbtabelle, Alpha), nach 15, 16, 24, 32 Bit oder
  Farbwürfel, mit MMX für den üblichen Fall. BT.601/709 und Wertebereich nach
  den Angaben des Films.
- `codec/avv/sndblk.c`: dasselbe für Ton (`CX_OPEN`, `CX_DECODE`, WPIX 0 in
  `module.txt`). Mehrkanalton mischt es auf Stereo, mit den Pegeln aus dem Strom,
  wo der Dekoder das kann. Pakete, die größer sind als der Eingabepuffer (TTA,
  WavPack), kommen in Stücken mit `CD_PART`. Ein Modul belegt 0,5 bis 1,3 MB, dazu
  1 bis 2 MB Arbeitsspeicher.
- `avvstart.asm` Kopf und Einsprung, `avvstub.c` ersetzt, was libavcodec nur für
  Meldungen und Threads mitzieht, `codec/av/avlibc.c` die gemeinsame kleine
  C-Bibliothek.
- **Arbeitsspeicher**: Der Kopf nennt einen festen Teil und `wpix`, Byte je
  Bildpunkt (`module.txt`, Spalten WORK und WPIX). Die Bibliothek gibt
  entsprechend viel und versucht es bei Speichermangel mit weniger. Gemessen:
  13 MB (640×360) bis 31 MB (1920×1080). Seit 01.01.2027 reicht das Fenster bis
  512 MB (`SEG_W32WIN` nimmt 8192 statt 1024 Plätze), die Bibliothek belegt höchstens
  383 MB und über 60 MB nur drei Viertel des freien Speichers: HEVC in 3840×2160
  mit 10 Bit bekommt rund 300 MB (WPIX 36; mit 250 MB ging er nach Sprüngen aus).
  Mit 64 MB RAM bleibt es schwarz.
- **Kein Speicher mehr**: `vidblk.c` opfert zuerst vorausgerechnete Bilder (`low`
  über `heap_low` in `avlibc.c`), danach fällt das Bild aus. Die Bildpuffer für
  HEVC, H.264 und VVC belegt `getbuf` selbst, je Bild ein Stück; kleine Stücke
  liegen oben im Arbeitsspeicher, damit unten große Lücken bleiben (`heap_top`).
  Vorher meldete ein zweiter Versuch Erfolg ohne Speicher, und der Dekoder
  schrieb an Adresse 0.
- **MMX/SSE**: Die Assembler-Teile von libavcodec für SSE bis SSE4 sind dabei und
  werden zur Laufzeit gewählt, SSE nur, wenn der Kernel die Register sichert
  (`CV_SSE`, `docs/KERNEL.md` „SSE“). Kein AVX.
- **HEVC**: libavcodec hat Filter und Vorhersage für 32 Bit nur in C.
  `hevcsse.c` rechnet sie mit SSE4.1 (Interpolation, Entblocken, SAO, Vorhersage,
  Restbilder), `ssemem.c` kopiert mit SSE. Ergebnis Bit für Bit gleich. Auf einem
  Xeon mit 2,1 GHz je UHD-Bild 43 statt 77 ms, bei 88 Mbit/s 166 statt 366 ms.
- **Voraus** (`CF_AHEAD`, `CV_AHEAD`): `vidblk.c` nimmt Pakete in einen Ring und hält
  bis zu sechs fertige Bilder vor. Ein schweres Bild fällt dann nicht mehr aus,
  solange der Rechner im Mittel nachkommt.
- **Zu langsam**: `CV_SKIPB` lässt Bilder aus, auf die sich keines bezieht,
  `CV_SKIPREF` alles bis zum nächsten I-Bild; beide sparen auch das Entblocken.
  `CV_SKIPBI` wirkt in diesen Modulen wie `CV_SKIPB`: B-Bilder, auf die sich andere
  beziehen, dürfen nicht fehlen, sonst bleiben graue Blöcke. Der Ton geht vor.
- **Nach Sprung und `CV_SKIPREF`**: Am I-Bild leert `vidblk.c` den Dekoder und fängt
  neu an; Bilder, denen der Bezug fehlt (offene GOP), gibt es nicht aus.

Neu bauen: `codec/avv/build-avv.sh` (GCC mit `-m32`, NASM, make, Python) nimmt
`ffmpeg-8.0-bild.tar.xz`, das nur die nötigen Dateien enthält. Nötig nach
Änderungen in `codec/avv/`, an `avlibc.c`, `vidmmx.asm` oder `codec.h`. Einen weiteren
Dekoder als eigenes Modul bauen, Schritt für Schritt: `docs/CODEC-BAUEN.md`.

## Dateileser

- `MP4.RDR` (`codec/rd/mp4.c`): MP4, M4V, MOV, 3GP; auch in Stücken (`moof`, wie
  aus Streaming-Diensten). Schnittliste mit Pause und Anfangsstelle, wechselnde
  Bilddauer, Dateien über 4 GB (in Stücken nur bis dorthin). Fehlt die Liste der I-Bilder,
  sieht der Leser im Strom selbst nach. Drehung (Hochkant vom Telefon) nennt er in
  `rot`, der Dekoder dreht das Bild (`CV_ROT`). Auch der alte Ton von QuickTime
  (MACE, QDesign, IMA, GSM).
- `MKV.RDR` (`codec/rd/mkv.c`): MKV, WebM, MKA; EBML-Lacing, weggelassene Köpfe
  (Header Stripping), springt über beschädigte Stellen, sucht ohne Index.
- `FLV.RDR` (`flv.c`): Flash-Video, auch mit H.264, HEVC, VP9 im erweiterten Kopf.
- `TS.RDR` (`ts.c`): Digital-TV, Camcorder (M2TS, MTS), Blu-ray. Die Kennung
  „verschlüsselt“ gilt nur, wenn der Anfang des PES-Pakets sie bestätigt: In
  Aufnahmen von Bezahlsendern steht sie oft noch in längst entschlüsselten Paketen.
- `ASF.RDR` (`asf.c`): WMV und WMA; ohne DRM.
- `OGV.RDR` (`ogv.c`): Ogg mit Theora, OGM, Speex.
- `RM.RDR` (`rm.c`): RealMedia und RealAudio (RM, RMVB, RA); bei mehreren Güten in
  einer Datei nur die erste. Auch RealAudio Lossless ohne Bild (Kopf `LSD:`).
- `APEMPC.RDR` (`apempc.c`): Monkey's Audio (APE, MAC, APL) und Musepack (MPC,
  MPP, MP+), nur Ton. Springt über die Liste in der Datei (APE, SV8) oder
  zählt die Rahmen ab (SV7) und liefert etwas Vorlauf, damit der Ton ab der
  gewünschten Stelle genau stimmt.
- `MXF.RDR` (`mxf.c`): Aufnahmen aus Kameras und Schnittplätzen (XDCAM, IMX, P2,
  Avid DNxHD, ProRes, DV, JPEG 2000). Bild und Ton je Bild abwechselnd (OP1a) oder
  am Stück (OP-Atom); Ton als PCM (auch AES3 aus IMX), A-law, MPEG, AC-3. Springt
  bildgenau über die Indextabellen, die in der Datei bleiben (im Speicher nur ihre
  Stellen und 128 Bilder), ohne Index oder in einer abgeschnittenen Datei läuft er
  sie ab. Timecode aus dem Material-Paket, sonst vom Band, auch Drop-Frame; ein
  Vorlauf (Origin) wird mitgezeigt und vom Timecode abgezogen. AVC-Intra von
  P2-Karten hat keine Köpfe im Strom, sie stehen in `avcihdr.h` (aus FFmpeg,
  LGPL-2.1+). OP-Atom besteht aus einer Datei je Spur: Zu sehen oder zu hören ist
  dann nur diese. Kameras schreiben oft jeden Kanal als eigene Tonspur, der Player
  spielt eine davon.
- `MPEG.RDR` liest jetzt auch MPEG-2 (VOB, M2V); verschlüsselte DVD nicht.
- `AVI.RDR` nennt jetzt alle Bildformate, die ein Modul kennt; Kennungen gemeinsam
  in `codec/rd/tags.h`.

Der Leser bleibt 16-Bit-Code ohne Datensegment (Zustand höchstens 64 KB).

**Über 4 GB** (01.01.2027) lesen `MP4.RDR`, `MKV.RDR` und `TS.RDR`, am
Netzlaufwerk über `DosSetFilePtrL`. `rdfile.h` hat dafür mit `RD_BIG` eine
verschiebbare Grundstelle; die Leser rechnen weiter mit 32 Bit. Die übrigen Leser
enden bei 4 GB.

## Verteilung

Die Module passen auf keine Diskette. Sie liegen auf der Setup-CD in `\DISK9`;
SETUP kopiert sie mit, wenn ein 486 mit Koprozessor da ist und das Ziel
genug Platz hat, sonst lässt es sie ohne Frage weg. Von Disketten installiert
fehlen sie (Nachholen: `COPY D:\DISK9\DOS\SYSTEM\*.* C:\DOS\SYSTEM`). Auf dem
Plattenabbild `atdos-hd.img` sind sie dabei.

## Prüfung (31.12.2026)

- Linux, die fertigen Blöcke mit den Dateilesern (`tests/codec/vrun.c`): rund 175
  Filme aus der Prüfsammlung von FFmpeg gegen ffmpeg selbst; fast alle gleich
  lang und bis auf Rundung gleich (Farbumrechnung höchstens wenige Stufen), je 12
  Sprünge liefern dasselbe Bild wie der Durchlauf.
- Dateileser mit je 40.000 (MP4, MKV) bzw. 9.000 (AVI) verfälschten Dateien unter
  ASAN/UBSAN (`tests/codec/leserfuzz.py`): zwei Endlosschleifen in MP4 gefunden
  und behoben.
- Durchsicht der 6.10 (01.01.2027): die fertigen 16-Bit-Leser aus `build/` im
  Emulator mit genau bemessenem Zustand, Puffer und Stapel
  (`tests/codec/rdr16.py`, 12 Leser mit je 5.000 verfälschten Dateien): kein
  Fehler. Die fertigen Dekoderblöcke (`tests/codec/codfuzz.c`, 168 Paare aus
  Modul und Film, rund 150.000 Läufe): ein Fund, `MSMPEG4.COD` teilte nach
  einem beschädigten Schlüsselbild durch Null und riss den Player mit,
  behoben. Nicht so geprüft: die Module mit Patenten (`AVPAT=1`), dazu
  Fraps, TrueSpeech, TrueHD und Dirac mangels Probe.
- QEMU: Player in der Oberfläche mit H.264, VP8 und VP9, Prüfprogramm
  `medtest.c`; Einrichten von der CD mit genug und mit zu wenig Platz.
- 86Box, P3B-F mit Pentium II/233: H.264 640×360 läuft ohne Fehler durch, lässt
  aber Bilder aus.
- Rechenzeit auf einem Xeon mit 2,1 GHz, ein Kern, Bilder je Sekunde ohne
  Ausgabe: H.264 720p 138 mit SSE und 75 nur mit MMX, 1080p 89 und 58; HEVC
  1080p rund 27. HEVC in 1080p reicht dort also gerade für 25 Bilder.
- VMware ist noch ungeprüft.

- Weitere Leser und Ton: rund 60 Filme in FLV, TS, MPEG-2, WMV, Ogg und RealMedia
  und 41 Tonspuren (`tests/codec/sndrun.c`) gegen ffmpeg; Ton weicht höchstens um
  Rundung ab. Je Leser 4.000 bis 8.000 verfälschte Dateien und verfälschte
  Tonpakete ohne Absturz. In QEMU mit `medtest.c` je Format ein Film.

- MXF: 8 Dateien aus der Prüfsammlung (Avid, Sony, Omneon, XDCAM-Vorschau,
  OP-Atom) und 13 mit ffmpeg erzeugte gegen ffmpeg: Bilder bis auf Rundung gleich, je
  12 Sprünge gut, alle Tonspuren Byte für Byte gleich, Timecode wie ffmpeg (bei
  Omneon um den Vorlauf von 4 Bildern früher, weil der mitgezeigt wird). 700
  verfälschte Dateien ohne Befund, eine Endlosschleife vorher gefunden und behoben.
  QEMU: 11 Dateien mit `medtest.c`, der Player mit einer DV-Datei. Unkomprimiertes
  Bild in MXF ist mangels Probe ungeprüft.

- Springen (01.01.2027): `vrun DATEI hetz n` springt zufällig und lässt dabei
  wechselnd Bilder aus, wie der Player auf einem zu langsamen Rechner; `WLEN` setzt
  den Arbeitsspeicher. HEVC (640×360 und UHD, 10 Bit, offene GOP) und H.264: kein
  falsches Bild, solange der Speicher reicht, sonst fehlende Bilder, nie ein Absturz.
  Alle 305 Proben gegen die Module davor: gleiches Bild, bis auf eine beschädigte
  HEVC-Datei ab der schadhaften Stelle. QEMU, 1 GB: UHD-Film mit Sprüngen im Player.

- APE, Musepack, RealAudio Lossless, HE-AAC (01.01.2027, `sndrun.c` gegen
  ffmpeg): APE, beide Musepack und RealAudio Lossless Bit für Bit gleich, Springen
  auf den Wert genau (RealAudio auf die Millisekunde der Datei); HE-AAC in MP4
  (Stereo, 5.1, PS) höchstens Rundung. 3.000 verfälschte Dateien für `APEMPC.RDR`,
  1.500 für `RM.RDR`, dabei eine Endlosschleife behoben.
  QEMU: `PLAY` mit allen fünf, mit und ohne `AVAAC.COD`, Aufnahme so lang wie das Lied.
- Film hört von selbst auf (01.01.2027, `docs/MEDIEN.md` „Ende oder nur leer?“): in QEMU mit
  einem dunklen UHD-Film und 5.1-PCM nachgestellt (vorher Abbruch nach 3 s, jetzt bis
  zum Ende), Player; in VMware noch nicht nachgeprüft.

- Fernsehaufnahmen in 1080i (01.01.2027, Klötzchen und stehendes Bild beim
  Aufholen): H.264 in Halbbildern, MBAFF, ohne IDR und „recovery point“, Schnitt
  mitten im Strom, Überlauf der Zeitstempel, zwei AC-3-Spuren, stehen gebliebene
  Verschlüsselungs-Kennung. `vrun DATEI hetz n` meldet jetzt auch Bilder, die beim
  Auslassen zerfallen (vorher bis 25 von 119, jetzt keins). QEMU: Player mit einem
  Film in Halbbildern auf zu langsamem Rechner, vorher blieb das Bild nach 2 s stehen.
- Offene Gruppen und ausgelassene Daten (01.01.2027, abends): Nach einem Sprung ließ
  die Bibliothek bei voller Warteschlange Daten aus (`keyskip`), der H.264-Dekoder
  setzte das angefangene Bild mit dem nächsten zusammen und dekodierte die B-Bilder vor
  dem I-Bild auf grauem oder altem Speicher (FFmpeg meldet sie als heil). Jetzt meldet
  `CP_GAP` die Lücke, und Bilder vor dem ersten I-Bild fallen aus. `hetz` ahmt beides
  nach: 1080i-Testfilm 2378 falsche von 10266 Bildern, danach 0; in QEMU 0 von 48
  Bildern nach Sprüngen zerfallen, vorher 1 bis 4. „verzählt“ = heil, aber um ein bis drei Bilder
  falsch nummeriert (nur unmittelbar vor einer Lücke).
  Die Aufnahme, an der es auffiel, lag nicht vor.

## UHD: Erfahrungen für die 7.x

UHD war auf der 16-Bit-Linie nie ein Ziel; was dabei herauskam, ist für die 7.x
festgehalten (01.01.2027). Messwerte aus VMware Fusion, ein Kern, 1 GB, Film vom
Netzlaufwerk, HEVC 3840×2160 mit 10 Bit:

- **Rechenzeit** ist die Grenze: rund 92 % Last, 77 % der Bilder ausgelassen, aber
  keine Tonlücke. H.264 in 1080p braucht 27 %, ohne ausgelassenes Bild. SSE4.1 in
  HEVC brachte den Faktor 2; die 7.x braucht mehrere Kerne (je Zeile oder je Bild)
  und das Umrechnen und Skalieren auf der Grafikkarte.
- **Speicher**: ein Bild mit 10 Bit belegt 25 MB. Vergleichsbilder, Vorrat und
  Ausgabe ergeben schnell 250 MB; der Speicher für Bilder muss vom Rest getrennt
  sein, sonst fehlt er den Tabellen. Jede Anforderung kann scheitern: dann Vorrat
  opfern und weiter, nie mit halb angelegtem Bild.
- **Lesen**: 16 KB am Stück, ausgerichtet und lückenlos, sonst greift das
  Vorauslesen des Netzlaufwerks nicht. Gelesen wurden dann 4,5 MB/s.
- **Warteschlangen** nach Zeit bemessen, nicht nur nach Bytes: Ein I-Bild hat
  mehrere MB, in einer dunklen Szene passen Sekunden in wenige KB. „Die eine Spur
  ist leer, die andere voll“ heißt nicht, dass der Film zu Ende ist.
- **Auslassen** nur, worauf kein Bild verweist, sonst bis zum nächsten I-Bild;
  danach den Dekoder leeren. Fehlen Bilder aus einem anderen Grund, gilt dasselbe.
  Zwei Halbbilder eines Bildes fallen nur gemeinsam aus, und nicht jeder Sender
  kennzeichnet Einstiegspunkte: Ein I-Bild mit SPS davor zählt auch als einer.

## Grenzen

- Zeilensprung: Der Player zeigt beide Halbbilder zugleich (kein Deinterlacing), bei
  schneller Bewegung sind Kammstreifen zu sehen, und statt 50 Halbbildern laufen 25
  ganze Bilder je Sekunde.
- HE-AAC spielt ohne `AVAAC.COD` nur bis zur halben Bandbreite.
- APE vor 3.20 und ClearVideo fehlen.
- Schnittlisten mit mehreren Abschnitten zählen nur bis zum ersten; ein
  zusammengepackter MOV-Kopf (`cmov`, QuickTime 3) wird nicht gelesen.
- UHD mit hoher Datenrate (Blu-ray, 70 Mbit/s) rechnet ein Kern ohne Grafikkarte
  nicht in voller Bildrate: Der Ton läuft, Bilder fallen aus.
- Ausgabe höchstens 2048 Punkte breit.
- Untertitel und Kapitel werden übergangen, verschlüsselte Filme nicht gespielt.

Messung 31.12.2026, 86Box P3B-F mit Pentium II 233 und Millennium II,
1152×864×32: MPEG-1 (352×288, halb verdeckt) 34 % Prozessorlast, vor den neuen
Lesern 36–37 %; MPEG-4 320×240 mit DTS-Ton läuft ohne Tonlücke, 3 von 150
Bildern ausgelassen. In QEMU ohne KVM kostet x87-Ton (DTS) ein Vielfaches und
lässt Bilder aus; mit `-icount shift=2` verschwindet das. Die Tonmodule sammeln
kurze Rahmen (TrueHD 40, DTS 512 Werte) bis 4.608 Byte.
