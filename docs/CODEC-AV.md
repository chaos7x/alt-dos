# libavcodec als 32-Bit-Block (6.9)

Auftrag des Nutzers, 30.12.2026: libavcodec (FFmpeg) als flachen
32-Bit-Block für `PLAY` ausprobieren, mit AAC, ALAC, FLAC und Vorbis, und
Größe, Speicher und Rechenzeit messen. MP3 bleibt bei libmad
(`docs/CODEC.md`). Zielrechner für Multimedia sind Pentium, Pentium II und
VMs (Hinweis des Nutzers, 30.12.2026). Nach den Messwerten am selben Tag in
die 6.9 übernommen, alle vier Formate zusammen in einem Block (Entscheidung
des Nutzers). Nur `main`, nicht 6.8 und nicht `5.x`.

## Ergebnis

Es geht. `PLAY` spielt M4A (AAC, ALAC), FLAC, Ogg Vorbis und AAC als
ADTS-Strom, seit dem Abend des 30.12.2026 auch Opus und WMA 1/2, in der 6.10
(31.12.2026) AC-3 als Ton von Filmen, über
`\DOS\SYSTEM\AV.COD` (Diskette 8, Fassung „AAC nur LC“). Der Kernel ist unverändert.

Rechenzeit in 86Box (10-s-Lied, 44,1 kHz Stereo, `PLAY /T`, Anteil an der
Spieldauer; unter 100 % heißt: der Rechner kommt mit):

| Rechner | AAC 128 | AAC Festkomma | Vorbis 128 | FLAC | ALAC | MP3 128 (libmad) |
|---|---|---|---|---|---|---|
| 486 DX2-66 | 109 % | 97 % | 124 % | 58 % | 179 % | 142 % |
| 486 DX4-100 | 73 % | 65 % | 82 % | 38 % | 119 % | 95 % |
| Pentium 75 | 21 % | 36 % | 26 % | 24 % | 77 % | 54 % |
| Pentium 133 | 11 % | 21 % | 15 % | 13 % | 43 % | 30 % |
| Pentium II 233 | 4 % | 6 % | 6 % | 4 % | 10 % | 6 % |

Ab dem Pentium 75 läuft also alles, AAC braucht dort weniger als halb so
viel wie MP3 mit libmad. Der Koprozessor lohnt sich ab dem Pentium.

Größe (GCC, `-O2`; „im Speicher“ mit genullten Variablen):

| Fassung | Datei | im Speicher |
|---|---|---|
| alle vier, AAC vollständig (HE-AAC, USAC) | 518 KB | 629 KB |
| **alle vier, AAC nur LC (`LC=1`)** | 401 KB | 489 KB |
| dieselbe mit `-Os` | 341 KB | 430 KB |
| ALAC, FLAC, Vorbis ohne AAC | 284 KB | 300 KB |
| nur AAC-LC | 304 KB | 392 KB |
| nur Vorbis / FLAC / ALAC | 251 / 149 / 131 KB | 268 / 149 / 131 KB |

Mit Opus und WMA ist `AV.COD` 376 KB groß, im Speicher 546 KB, also
kleiner als vorher: `avtab.c` rechnet die großen Tabellen (Sinus, Kubikwurzel,
Vorbis-Fenster) beim Öffnen aus, statt sie mitzuliefern. Für Opus braucht
libavcodec sonst libswresample; `avstub.c` enthält die kleine Umrechnung
dafür. Arbeitsspeicher je Lied: Opus 131 KB, WMA 266 KB, mit 5.1-Opus
501 KB. Mit AC-3 (6.10) sind es 418 KB, im Speicher 593 KB. Rechenzeit: `docs/CODEC.md` „PCM, AIFF, Opus und WMA“.

`-Os` kostet je nach Format und Rechner 4 bis 50 % mehr Zeit und ist es nicht wert.

Dazu je Lied Arbeitsspeicher: AAC-LC 280 KB (vollständiges AAC 667 KB),
Vorbis 616 bis 651 KB, ALAC 115 KB, FLAC 59 bis 77 KB, und rund 130 KB für
Stapel, Eingabe und Ton. Beim Spielen belegt `PLAY` mit der LC-Fassung also
rund 0,7 MB (FLAC) bis 1,3 MB (Vorbis). Geprüft auf dem Pentium 75 mit 8 MB.

## Aufbau

- `codec/av/AV.COD` liegt fertig im Repository, wie `gwbasic/`: Der Bau
  braucht GCC mit `-m32`, Watcom übersetzt FFmpeg nicht. `build.sh` kopiert
  ihn nur. `codec/av/build-av.sh` ohne Angaben baut ihn aus
  `ffmpeg-8.0-teil.tar.xz` neu (486, ohne MMX/SSE, ohne Threads, mit demselben
  GCC Byte für Byte gleich); nach Änderungen an `codec/av/` oder `codec.h`
  aufrufen. Schalter `FMT`, `LC`, `FIX` (AAC mit Festkomma), `OPT`, `WORK`
  für Versuche mit der ganzen FFmpeg-Quelle.
- `avblk.c` ist die Hülle um `codec.h`, `avlibc.c` eine kleine
  C-Bibliothek (Speicher aus dem Arbeitsspeicher des Rufers, Mathematik mit
  dem x87), `avstub.c` ersetzt, was libavcodec nur für Optionen und
  Meldungen mitzieht. `abort()` gibt den Strom auf, nicht das Programm.
- Der Block hat beschreibbare Variablen, also ein Strom je geladenem Block
  (`CF_ONE`). Der Kopf nennt dafür den Platz mit Variablen (`image`,
  Schnittstelle 1.1), `CX_OPEN` bekommt das Format und die Angaben des
  Behälters. Blöcke mit dem Kopf 1.0 lädt `codblk.c` weiter.
- Die Dateien liest unser eigener Dateileser `AUDIO.RDR`
  (`codec/rd/audio.c`), nicht libavformat (`docs/CODEC.md` „Codec-Dienst“).
- `apps/codblk.c` teilt das Fenster jetzt nach dem Bedarf des Blocks auf
  und lehnt auf einem 386 Blöcke ab, die einen 486 brauchen.

**AC-3** (6.10, 31.12.2026, Kennung `ac3 `): als Ton in AVI (`AVI.RDR`, Kennzahl
2000h), nicht als einzelne `.AC3`-Datei und nicht aus DVD-Dateien; E-AC-3 lehnt
der Block ab. Der Dekoder mischt mehr als zwei Kanäle selbst mit den Pegeln
aus dem Strom auf Stereo (`downmix`), so sind nur zwei Kanäle zu rechnen. Die
Stücke dürfen an beliebiger Stelle geschnitten sein.

## Herkunft und Lizenz

FFmpeg 8.0 von ffmpeg.org (`ffmpeg-8.0.tar.xz`, SHA-256
`b2751fcc…d27b8e`), gebaut ohne GPL- und Version-3-Teile, also
LGPL-2.1-or-later (`LICENSES/LGPL-2.1.txt`); das passt zu unserer
GPL-2.0-or-later. `codec/av/ffmpeg-8.0-teil.tar.xz` enthält unverändert die
649 Dateien, die der Block braucht; unsere Änderungen macht `build-av.sh`
beim Bau. Auf der Diskette liegen Herkunft und Lizenz als `AVCODEC.TXT` und
`AVCODEC.LIC` neben dem Block. Wer AV.COD weitergibt, gibt diese mit.

## Patente

Keine Rechtsberatung, Stand der Suche 30.12.2026:

- FLAC, ALAC, Vorbis und Opus gelten als frei; WMA 1/2 stammt von 1999/2000
  (nicht geprüft, welche Patente noch laufen); ALAC ist von Apple offengelegt
  (Apache-2.0, hier nicht verwendet).
- AC-3: Die letzten Patente sind nach übereinstimmenden Berichten im März 2017
  abgelaufen (nur Presse und Foren, keine Aussage von Dolby gefunden).
- AAC lizenziert Via LA weiterhin. Die Grundpatente von AAC-LC stammen aus den
  1990ern und dürften abgelaufen sein; was in den USA noch läuft
  (genannt wird bis 2028), betrifft nach einer Auswertung SBR, PS und
  Mehrkanal. Eine sichere Quelle, dass LC frei ist, gibt es nicht. Fedora
  liefert einen Dekoder aus, der nur LC kann.
- `LC=1` lässt deshalb SBR, PS und USAC ganz weg. HE-AAC spielt damit in
  halber Bandbreite (nur der Kern); vollständig kann es `AVAAC.COD` aus dem
  getrennten Paket (`docs/CODEC-AVV.md`, 01.01.2027).

## Prüfung

- `tests/codec/av.sh AV.COD LIED.wav 25` führt den Block mit dem Dateileser
  unter Linux aus und vergleicht mit ffmpeg: FLAC (16 und 24 Bit) und ALAC
  Bit für Bit gleich, AAC und Vorbis höchstens eine halbe Stufe daneben
  (nur Rundung), AAC im Main-Profil 6,5.
- `tests/codec/ac3.sh AV.COD 40` (6.10): 5.1, Stereo und Mono mit 32, 44,1 und
  48 kHz in willkürlichen Stücken, höchstens eine Stufe Abstand zu ffmpeg; 160
  verfälschte Ströme ohne Absturz. In QEMU ist die Aufnahme von `PLAY` mit einer AVI
  (DivX 3, AC-3 mono, 40 s) auf eine Stufe gleich und ohne Aussetzer.
- Verfälschte Dateien: vollständige Fassung 300 Läufe ohne Absturz. Die
  LC-Fassung stürzte einmal ab (unser Ersatz legte den Zustand der
  Vorhersage nicht an), behoben; danach rund 450 Läufe ohne Absturz.
- QEMU mit SB16: vier Lieder nacheinander, die Aufnahme weicht höchstens
  1 Stufe ab, danach MP3.
- 86Box, Pentium 75 mit 8 MB und AWE32: alle vier ohne Lücke in der
  Aufnahme. DX4-100: nur ALAC setzt aus, PLAY meldet es. 386: Meldung
  „Dekoder braucht einen 486“.

## Grenzen

- LTP nicht geprüft (kein Testmaterial). Mehrkanal wird auf Stereo
  gemischt (`docs/CODEC.md`).
- Beschädigte Vorbis-Köpfe lehnt der Dekoder ab, dann bleibt das Lied stumm.
- `/H` und `/M` kann der Block nicht. Keine Titel.
- `BSWAP` im Code: mindestens ein 486, dazu ein Koprozessor.
- Nur in Emulatoren geprüft.
