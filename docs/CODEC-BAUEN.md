# Eigenes Codec-Modul aus FFmpeg bauen (6.10)

Schritt für Schritt: aus einem Dekoder von libavcodec (FFmpeg) ein Modul
`*.COD` für den Medienplayer machen, anmelden und prüfen. Beispiel ist der
Bilddekoder „Snow“, den kein mitgeliefertes Modul enthält; alle Befehle hier
sind so am 31.12.2026 durchgelaufen. Aufbau und Hintergrund: `docs/CODEC-AVV.md`,
Codec-Dienst: `docs/CODEC.md`.

Programmieren muss man nichts. Die Hülle (`codec/avv/vidblk.c` für Bild,
`sndblk.c` für Ton) ist für alle Dekoder dieselbe; man nennt nur den Dekoder und
seine Kennung in einer Liste.

## 1. Voraussetzungen

Ein Linux-Rechner (oder WSL) mit GCC samt 32-Bit-Teil, NASM, make und Python;
FFmpeg selbst nur für Testdateien und zum Vergleich:

    sudo apt-get install -y gcc-multilib nasm make python3 ffmpeg

Das Archiv `codec/avv/ffmpeg-8.0-bild.tar.xz` enthält nur die Dateien der
mitgelieferten Dekoder. Für einen neuen braucht es die ganze Quelle, daneben zlib
(immer, auch wenn der Dekoder sie nicht benutzt):

    mkdir ~/codec && cd ~/codec
    curl -LO https://ffmpeg.org/releases/ffmpeg-8.0.tar.xz
    curl -LO https://zlib.net/fossils/zlib-1.3.1.tar.gz
    sha256sum *.tar.*          # mit codec/avv/README.txt vergleichen
    tar xf ffmpeg-8.0.tar.xz && tar xf zlib-1.3.1.tar.gz

Bei FFmpeg 8.0 bleiben: Die Hülle benutzt innere Teile von libavcodec, die sich
mit jeder Fassung ändern.

## 2. Dekoder und Kennung finden

    ~/codec/ffmpeg-8.0/configure --list-decoders | tr -s ' \t' '\n' | grep snow

Dieser Name (`snow`) kommt in die Liste. Dazu gehört die **Kennung**, höchstens vier Zeichen, klein
geschrieben: Unter ihr sucht der Player den Dekoder, und der Dateileser muss
genau sie nennen.

- **AVI, Bild**: der FourCC der Datei in Kleinbuchstaben. Einen unbekannten reicht
  der Leser unverändert durch (`SNOW` wird `snow`), am Leser ist dann nichts
  zu ändern. Mehrere FourCC für dasselbe Format fasst `VGRP` in
  `codec/rd/tags.h` zusammen; dort gilt der erste der Gruppe.
- **AVI, Ton**: die Zuordnung von `wFormatTag` steht in `wtag()` ebendort. Eine
  unbekannte Nummer wird nicht durchgereicht, sondern braucht dort eine Zeile.
- **Andere Behälter** (MP4, MKV, Ogg, MXF …) haben eigene Tabellen in
  `codec/rd/*.c`. WAV-Dateien liest `audio.c` mit seiner eigenen Liste.

Was der Leser nennt, zeigt unter Linux das Prüfprogramm aus Schritt 5
(`info`), auch ohne passenden Dekoder. In `module.txt` steht, welche Dekoder und Kennungen schon
vergeben sind.

## 3. Liste schreiben

Eine eigene Datei, eine Zeile je Modul, zum Beispiel `~/codec/meine.txt`:

    # NAME  Art WORK     WPIX Dekoder:Kennung ...
    MYSNOW  F   0x300000 16   snow:snow
    MYSOUND F   0x100000 0    adpcm_g726:g726

| Spalte | Bedeutung |
|---|---|
| NAME | Dateiname ohne `.COD`, höchstens 8 Zeichen, groß. Nicht `AV…`, damit er keinem mitgelieferten in die Quere kommt |
| Art | `F` frei, `P` wenn noch Patente gelten (zählt nur beim Einbau, Schritt 7) |
| WORK | fester Arbeitsspeicher in Byte. Bild `0x200000` bis `0x400000`, Ton `0x100000` |
| WPIX | Bild: dazu Byte je Bildpunkt. **0 heißt Ton** |
| Dekoder:Kennung | ein oder mehrere Paare, zusammen höchstens etwa 60 Zeichen Kennungen |

WPIX richtet sich danach, wie viele Bilder der Dekoder zugleich hält: 10 bis 12
für alte Formate, 14 bis 16 für reine Einzelbilder mit viel Farbe, 20 bis 30 für
Formate mit vielen Bezugsbildern (VP9, H.264). Ein Bild in 4:2:0 kostet 1,5 Byte
je Punkt, in 4:4:4 mit 16 Bit 6. Zu wenig zeigt Schritt 5 als fehlende Bilder.

Bild- und Tondekoder gehören in getrennte Module. Mehrere Dekoder in einem Modul
sparen Platz auf der Platte, aber der Player lädt immer das ganze Modul.

## 4. Bauen

    cd ~/codec
    LISTE=~/codec/meine.txt ~/alt-dos/codec/avv/build-avv.sh ffmpeg-8.0 bau

Das Ergebnis liegt in `bau/`:

    MYSNOW     391 KB, im Speicher   420 KB
    MYSOUND    128 KB, im Speicher   134 KB

Ein drittes Argument baut nur dieses Modul (`… ffmpeg-8.0 bau MYSNOW`). Bei jeder
anderen Dekoderliste übersetzt das Skript libavcodec neu. Das Bauverzeichnis
immer angeben: Ohne es landet das Modul im Repository neben den mitgelieferten.

**Parser.** Manche Formate kommen aus dem Behälter nicht Bild für Bild, sondern als
Strom (TS, MPEG, rohe Dateien). Dafür braucht es den Parser von libavcodec, und
den nennt man an zwei Stellen in `build-avv.sh`: in der Zeile `P=…` (was gebaut
wird) und in der Tabelle `P = dict(…)` (welcher Dekoder welchen Parser nimmt).
Aus AVI, MP4 und MKV geht es in der Regel ohne.

## 5. Unter Linux prüfen

Dieselben Quellen wie in AT-DOS, also vor dem ersten Start dort. Eine Testdatei,
wenn FFmpeg das Format schreiben kann, sonst aus dessen Prüfsammlung
(<https://fate-suite.ffmpeg.org/>):

    ffmpeg -f lavfi -i testsrc2=size=320x240:rate=25 -f lavfi -i sine=440 \
           -t 6 -c:v snow -strict -2 -pix_fmt yuv420p -c:a pcm_s16le snow.avi

Bild, mit dem Dateileser, der zur Datei passt (`avi.c`, `mkv.c`, `mp4.c` …):

    R=~/alt-dos
    gcc -m32 -no-pie -w -O2 -DCODFILE='"x"' -DWORK=0x4000000 -o vrun \
        $R/tests/codec/vrun.c $R/codec/rd/avi.c
    export COD=bau/MYSNOW.COD
    ./vrun snow.avi info                       # Kennung, Größe, Bilder
    ./vrun snow.avi yuv > wir.yuv              # alle Bilder
    ffmpeg -i snow.avi -map 0:v -pix_fmt yuv420p -f rawvideo soll.yuv
    python3 $R/tests/codec/psnr.py wir.yuv soll.yuv
    ./vrun snow.avi seek 12                    # Sprünge: gleiches Bild?
    ./vrun snow.avi fuzz 40                    # verfälschte Dateien
    ./vrun snow.avi speed                      # Speicher

Erwartet: gleiche Länge, größte Abweichung 0 (bei Formaten außerhalb von 8-Bit-4:2:0
wenige Stufen durch die Umrechnung), „12 Spruenge gut“.

Ton (`tests/codec/sndrun.c`), Ausgabe 16 Bit:

    ffmpeg -f lavfi -i testsrc2=size=160x120 -f lavfi -i sine=440:sample_rate=8000 \
           -t 5 -c:v mjpeg -c:a adpcm_g726 -b:a 32k ton.avi
    gcc -m32 -no-pie -w -O1 -o sndrun $R/tests/codec/sndrun.c $R/codec/rd/avi.c
    ./sndrun bau/MYSOUND.COD ton.avi wir.raw
    ffmpeg -i ton.avi -vn -f s16le soll.raw && cmp wir.raw soll.raw

## 6. In AT-DOS anmelden

Modul nach `\DOS\SYSTEM` kopieren (Netzlaufwerk, Stick oder eine CD), dann:

    COPY MYSNOW.COD C:\DOS\SYSTEM
    CODECS /ADD C:\DOS\SYSTEM\MYSNOW.COD

Die Kennungen stehen im Modul, `CODECS` liest sie selbst und antwortet mit
`MYSNOW.COD: snow`. Ab dann spielt der Medienplayer die Datei, Taste `I` zeigt
Format und Modul.

- `CODECS` ohne Angabe zeigt die Liste, `/OFF` schaltet ab, `/DEL` meldet ab. In der
  Oberfläche: Systemsteuerung, „Codecs“.
- Eigene Module gehen den mitgelieferten vor. Eines mit der Kennung `mpg2`
  ersetzt also den eingebauten MPEG-2-Dekoder, bis man es wieder abmeldet.
- Eine Meldung statt des Bildes: Der Player findet keinen Dekoder (Kennung anders
  als vom Leser genannt), oder der Speicher reicht nicht (WORK, WPIX).

Prüfen ohne Zuschauen: `sh tests/codec/medtest.sh MEDTEST.EXE` nach `./build.sh`
baut ein Programm, das eine Datei spielt, anhält und springt:
`MEDTEST C:\SNOW.AVI 1` muss mit „Fehler: 0“ enden.

## 7. Fest in AT-DOS einbauen

Nur, wenn das Modul mitkommen soll:

1. Zeile nach `codec/avv/module.txt`, Name dann `AV…`; damit ist es auf der
   Setup-CD und im Plattenabbild.
2. Zeile `DECODER AVNEU.COD …` in `stock[]` (`apps/codreg.c`); reicht der Platz
   nicht, `CS_NMOD` in `apps/codstr.h` erhöhen.
3. Die fehlenden Quelldateien ins Archiv `ffmpeg-8.0-bild.tar.xz` aufnehmen und
   prüfen, dass `build-avv.sh` ohne Argumente daraus baut. Das verlangt auch die
   LGPL: Zum Modul gehört seine Quelle.
4. `codec/avv/README.txt`, `docs/CODEC-AVV.md` und `docs/FUNKTIONEN.md` nachziehen.

## Was zu beachten ist

- **Lizenz**: FFmpeg wird ohne GPL- und Nonfree-Teile gebaut (LGPL-2.1-or-later).
  `--enable-gpl` und `--enable-nonfree` nicht einschalten. Wer ein Modul
  weitergibt, legt Lizenztext und Quelle bei; die Hülle ist GPL-2.0-or-later.
- **Patente**: Die Lizenz sagt nichts über Patente. Im Zweifel `P`: Dann
  liegt das Modul nur in `codec/avv/pat/` (von Git übergangen) und kommt nur mit
  `AVPAT=1 ./build.sh` auf die CD, nie ins Repository oder in ein Release.
- **Rechner**: mindestens ein i686 (Pentium Pro, wegen CMOV) mit Koprozessor, auch
  wenn AT-DOS selbst ab dem 386 läuft. MMX und SSE nimmt libavcodec zur
  Laufzeit, SSE nur bei Bild. Kein AVX, keine Threads: Es rechnet ein Kern.
- **Grenzen**: Dekoder, die eine fremde Bibliothek brauchen (`lib…`, z. B.
  `libdav1d`) oder die Grafikkarte (`…_cuvid`, `…_v4l2m2m`), gehen nicht; auch der
  eingebaute `av1` nicht, er rechnet nur auf der Karte. Untertitel kennt der
  Player nicht. Ausgabe höchstens 2048 Punkte breit.
- **Fehlt beim Linken etwas** (`undefined reference`), braucht der Dekoder eine
  Funktion, die in der kleinen C-Bibliothek nicht steht: in
  `codec/av/avlibc.c` ergänzen. Zieht er nur Meldungen oder Threads mit, genügt ein
  Stummel in `codec/avv/avvstub.c`.
- **Ganz ohne FFmpeg**: Ein eigener Dekoder braucht nur Kopf und Einsprung nach
  `codec/codec.h`; kurze Vorbilder sind `codec/wave/` (Ton) und `codec/mpeg1/`
  (Bild).
