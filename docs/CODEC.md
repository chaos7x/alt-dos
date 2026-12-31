# Dekoder als flache 32-Bit-Blöcke (6.9)

Auftrag des Nutzers, 30.12.2026: ein MP3-Dekoder als flacher 32-Bit-Block,
den `PLAY` ruft, als Versuch für die 6.99, gemessen auf 486, Pentium und
Pentium II. Nach den Messwerten am selben Tag in die 6.9 übernommen
(Entscheidung des Nutzers). Nur `main`, nicht 6.8 und nicht `5.x`.

## Ergebnis

`PLAY LIED.MP3` spielt MP3 und MP2. Der Dekoder ist eine Datei,
`\DOS\SYSTEM\MP3.COD` (102 KB, Diskette 8), und wird nur zum Abspielen
geladen. Der Kernel ist unverändert.

Rechenzeit in 86Box (10-s-Lied, `PLAY /T`, Anteil an der Spieldauer; unter
100 % heißt: der Rechner kommt mit, 30.12.2026):

| Rechner | 128 kbit/s Stereo | 192 kbit/s | `/H` | `/M` | `/H /M` | 64 kbit/s, 22 kHz | minimp3, 128 |
|---|---|---|---|---|---|---|---|
| 386DX-40, 4 MB | 327 % | – | – | – | 203 % | – | – |
| 486 DX-33 | 285 % | 298 % | 213 % | 197 % | 161 % | 149 % | 387 % |
| 486 DX2-66 | 142 % | 149 % | 106 % | 98 % | 80 % | 75 % | 193 % |
| 486 DX4-100 | 95 % | 99 % | 71 % | 66 % | 53 % | 50 % | 128 % |
| Pentium 75 | 53 % | 57 % | 40 % | 38 % | 31 % | 28 % | 47 % |
| Pentium 133 | 30 % | 32 % | 23 % | 21 % | 18 % | 16 % | 26 % |
| Pentium II 233 | 6 % | 6 % | 5 % | 5 % | 5 % | 3 % | 11 % |

Also: ab Pentium läuft MP3 nebenbei. Der DX4-100 spielt volle Qualität ohne
Aussetzer, hat aber nichts mehr übrig. Der DX2-66 spielt nur mit `/H /M` (halbe
Abtastrate, Mono), DX-33 und 386 kommen nicht nach.

Speicher beim Spielen: rund 275 KB (Block 102 KB, Arbeitsspeicher und Ton je
64 KB, Stapel und Eingabe 44 KB), dazu PLAY selbst.

## Bedienung

| Schalter | Wirkung |
|---|---|
| `/H` | halbe Abtastrate, spart gut ein Viertel der Rechenzeit |
| `/M` | Stereo zu Mono gemischt, spart knapp ein Drittel |
| `/H /M` | beides, braucht etwas mehr als die Hälfte |
| `/T` | nur dekodieren und die Rechenzeit nennen, ohne Ton |
| `/C:Datei` | anderer Dekoderblock (Versuche) |

PLAY erkennt MP3 am Inhalt und überspringt ID3v2 am Anfang. Reicht die
Rechenzeit nicht, nennt PLAY am Ende die Zahl der Aussetzer.

## Aufbau

    PLAY.EXE (16 Bit)                      MP3.COD (32 Bit, flach)
      Haupt-Thread: liest, ruft den Block ──► Kopf "ATCD", Einsprung
      Schreiber (zeitkritisch): Ring ──► AUD_WRITE

- `codec/codec.h` ist die Schnittstelle: Kopf (`struct codec_head`) mit
  Bedarf an Speicher, Stapel und Prozessor, Auftrag (`struct codec_req`)
  mit `CX_OPEN`, `CX_DECODE`, `CX_FLUSH`. Der Block ruft nichts auf, hat
  keine beschreibbaren Variablen (der Bau bricht sonst ab) und bekommt
  allen Speicher vom Rufer.
- `apps/codblk.c` und `apps/codthk.asm` laden den Block in ein Fenster
  `SEG_W32WIN` und wechseln per Fernruf nach 32 Bit. Das Fenster kann
  jedes FAPI-Programm anlegen, ohne Win32s und ohne DOS-Box
  (`RMAGIC.EXE` tut es ebenso, `docs/REELMAGIC.md`).
- `apps/medlib.c` (seit 6.10, vorher `apps/codstr.c`) spielt: Dateileser und Dekoder suchen, Ring, zweiter
  Thread (unten „Codec-Dienst“). `apps/codplay.h` ist nur noch Anzeige und
  Messung von PLAY. Der Dekoder kennt keine Marken und keine Dateinamen.
- Aufteilung des Fensters: Block ab 10000h (bis 1 MB), dahinter je 64 KB für
  Stapel, Eingabe und Ton, dann der Arbeitsspeicher. Belegt wird nur, was
  der Kopf verlangt. AAC, ALAC, FLAC und Vorbis: `docs/CODEC-AV.md`.

Der Kopf nennt die
Formate, `CF_PACKET` ist für Behälter wie M4A und Ogg vorgesehen, `CX_OPEN`
nimmt deren Angaben (AAC, ALAC) entgegen. In der 7.x läuft dieselbe Quelle als
gewöhnlicher 32-Bit-Code: `tests/codec/gcc.sh` übersetzt sie mit GCC für den
486, das Ergebnis weicht höchstens 1 Stufe vom Block ab.

## Codec-Dienst (30.12.2026)

Auftrag des Nutzers: Formate nicht in PLAY fest verdrahten, sondern im
System anmelden, für 6.x und 7.x gleich, Win16 nur als Hülle darüber.

    PLAY.EXE   PLAYER.EXE       (FAPI-Programme)
         └──────┬──────┘
          apps/medlib.c          liest, dekodiert, gibt aus
          apps/codreg.c          Liste der Module (auch MSACM.DLL)
           │         │
    AUDIO.RDR      MP3.COD, AV.COD, WAVE.COD
    Dateileser     Dekoder
    (reader.h)     (codec.h)

- **Dateileser** (`*.RDR`, `codec/reader.h`): NE-DLL ohne Datensegment mit
  einem Einsprung `RDRENTRY` und vier Aufträgen (Auskunft, Öffnen, nächstes
  Stück, Springen). Er kennt Dateien und Marken, aber keine Dekoder; sein
  Zustand liegt beim Rufer. `AUDIO.RDR` (23 KB, `codec/rd/audio.c`) liest
  M4A, Ogg (Vorbis, Opus), FLAC, ADTS, WAV, AIFF, ASF (WMA) und MPEG-Ton (Layer I bis III mit ID3, Xing und
  VBRI), nennt die Länge und springt. Dieselbe Quelle läuft auch unter
  Linux (`tests/codec/avrun.c`), für die 7.x wird sie eine 32-Bit-DLL.
- **Dekoder** (`*.COD`) wie oben. Der Kopf 1.2 kann weitere Kennungen in
  `more` nennen; ältere Köpfe gelten weiter.
- **Anmeldung**: `HKLM\SYSTEM\CurrentControlSet\Control\MediaCodecs`, Wert
  `Modules` (REG_MULTI_SZ), eine Zeile je Modul:

      READER AUDIO.RDR MP3 M4A FLAC OGG      Endungen
      DECODER AV.COD aac alac flac vorb      Kennungen (vier Zeichen)

  REGSRV führt den Wert mit `\DOS\SYSTEM\CODECS.INI` zusammen, deshalb
  braucht PLAY keinen Registry-Dienst. Die mitgelieferten Module gelten
  immer und stehen hinter den eigenen: Eine eigene Zeile für `mp3 ` geht
  also vor. Eine Zeile ohne Endungen schaltet das Modul ab.
- Eigenes Modul aus einem FFmpeg-Dekoder bauen: `docs/CODEC-BAUEN.md`.
- **`CODECS.EXE`** (Diskette 8) zeigt die Liste; `/ADD Datei` meldet an (das
  Modul nennt Endungen oder Kennungen selbst), `/OFF` schaltet ab, `/DEL`
  entfernt den eigenen Eintrag.
- Welcher Leser eine Datei bekommt, entscheidet zuerst die Endung, dann
  der Inhalt. Eine falsche Endung stört also nicht.
- (6.9; seit 6.10 Medienplayer, der alles über die Bibliothek spielt.) Die **Medienwiedergabe** nimmt für alles, was ein Leser nennt, den Dienst,
  für AVI, WAV, MIDI und CD weiter MCI (das PCM jenseits von 16 Bit Stereo
  über `WAVEDEC.DLL` umrechnen lässt). Der Dateidialog fragt die Liste ab;
  ein neues Modul erscheint dort von selbst.

Prüfung: unter Linux 16 Dateien ganz und mit Sprüngen (`tests/codec/seek.py`,
gemeldete Stelle höchstens 70 ms neben der wirklichen, bei MP3 mit 8 kHz
240 ms), 3.200 verfälschte Dateien mit ASAN und UBSAN ohne Fund. QEMU mit
SB16: Aufnahme von PLAY höchstens 2 Stufen neben ffmpeg; Medienwiedergabe
mit der Maus bedient (Pause, Weiter, Springen, Stopp, von vorn, Wiederholen,
Dateidialog, fehlender Dekoder) mit MP3, Vorbis, AAC und FLAC; CODECS und
Registry gleichen sich ab, ein zweiter MP3-Dekoder (minimp3) ging vor.
86Box: Medienwiedergabe auf dem Pentium 75 (MP3, AAC) und dem Pentium II
(Vorbis) ohne Lücke in der Aufnahme.

### ADPCM und verdichtete WAV-Dateien

`WAVE.COD` (4,5 KB, `codec/wave/wave.c`, eigener Code, ab 386) dekodiert
MS-ADPCM (`msad`), IMA-ADPCM (`imaw`), A-law und u-law. `AUDIO.RDR` liest
dafür WAV-Dateien, die nicht PCM enthalten, auch MP3 in WAV. PLAY und die
Medienwiedergabe spielen sie; PCM mit 8 und 16 Bit, Mono und Stereo, bis
48 kHz geht weiter den bisherigen Weg.

Geprüft mit `tests/codec/wave.sh`: MS-ADPCM, A-law und u-law Bit für Bit wie
ffmpeg, dazu 360 verfälschte Dateien. IMA-ADPCM weicht im Mittel 30 bis 110
Stufen ab, weil ffmpeg den Schritt anders rundet; wir rechnen wie in der
IMA-Beschreibung. Rechenzeit auf dem Pentium 75: 6 % (IMA), 12 % (MS).

### PCM, AIFF, Opus und WMA

Entscheidung des Nutzers, 30.12.2026: „PCM, AIFF, Opus und WMA“ kommen noch
in die 6.9, AC-3 mit dem Video in der 6.10 (`docs/CODEC-AV.md`).

| Format | Dateien | Dekoder |
|---|---|---|
| PCM 8 bis 32 Bit, Gleitkomma 32 und 64 Bit, Little und Big Endian | `.WAV` (auch Kopf FFFEh), `.AIF`, `.AIFF`, `.AIFC` | `WAVE.COD`, Kennungen `pcm ` und `pcmb` (Big Endian) |
| Opus | `.OPUS`, `.OPU` (Ogg) | `AV.COD`, `opus` |
| WMA 1 und 2 | `.WMA`, `.ASF`, WMA in WAV | `AV.COD`, `wma1`, `wma2` |

- **Mehrkanal und hohe Abtastraten** (`codec/pcmout.h`, in `WAVE.COD` und
  `AV.COD`, also auch für FLAC, ALAC, AAC und Vorbis): Drei bis acht Kanäle
  werden zu Stereo gemischt (Mitte und hinten mit 0,71, ohne Tiefbass, so
  gedämpft, dass nichts übersteuert). Über 48 kHz wird die Rate halbiert, bis
  384 kHz, mit Tiefpass davor. Ausgegeben werden immer 16 Bit.
- `waveOut`, MCI und `sndPlaySound` nehmen dieselben PCM-Formate. ACM
  (`MSACM.DLL`) bleibt bei 8 und 16 Bit.
- Der Ring in `apps/medlib.c` legt die Stücke seitdem dicht hintereinander
  und lernt die Tiefe der Karte aus den ersten Stücken. Vorher meldete PLAY bei
  Formaten mit kleinen Rahmen Aussetzer, die es nicht gab.
- Nicht dabei: WMA Pro, Lossless und Voice, geschützte Dateien (DRM; PLAY
  und Medienwiedergabe lehnen sie ab), AC-3 (erst 6.10). ALAC mit 5.1 endet zu früh, wenn
  ein Rahmen über 40 KB groß ist.

Rechenzeit in 86Box (20 s Lied, `PLAY /T`, Anteil an der Spieldauer):

| Rechner | Opus 128 | Opus 24, Mono | WMA 1/2, 128 | WAV 24 Bit | AIFF 24 Bit, 96 kHz |
|---|---|---|---|---|---|
| Pentium 75 | 53 % | 23 % | 25 % | 16 % | 81 % |
| Pentium II 233 | 12 % | 5 % | 6 % | 4 % | 18 % |

Geprüft mit `tests/codec/pcm.sh` gegen ffmpeg: alle PCM-Breiten gleich, 5.1
gemischt 62 dB Abstand (Rundung der Gewichte), 96 kHz 66 dB, Opus über 98 dB,
WMA über 105 dB und auf den Abtastwert gleich lang; Springen höchstens 6 ms
daneben (WMA in WAV 27 ms); 780 verfälschte Dateien ohne Absturz. QEMU mit
SB16: PLAY, Medienwiedergabe, `waveOut`, MCI und `sndPlaySound`, Aufnahme
gleich der Quelle. Keine Dateien aus fremden Programmen geprüft, alles mit
ffmpeg erzeugt.

### ACM für Win16-Programme

`MSACM.DLL` (`gui/acm.c`, 14 KB, Diskette 8, `\DOS\SYSTEM`) ist die Hülle
für Programme, die den Audio Compression Manager benutzen. Sie sucht den
Dekoder in derselben Liste (`apps/codreg.c`) und ruft ihn über `codblk.c`,
bis zu acht Ströme zugleich. Geladen wird sie nur von Programmen, die sie
brauchen; eine andere `MSACM.DLL` im aktuellen Verzeichnis
oder in `\DOS` geht vor.

- Dekodiert MS- und IMA-ADPCM, A-law, u-law und MP3 nach PCM (8 oder 16 Bit,
  Rate und Kanäle wie die Quelle), rechnet PCM um (Rate ohne Filter).
- Nennt Treiber, Formatarten und Formate (`acmDriverEnum`, `acmFormatEnum`,
  `acmFormatSuggest` usw.), Ordinalzahlen in `gui/msacm.txt`.
- Verdichtet nicht: `acmStreamOpen` meldet `ACMERR_NOTPOSSIBLE`. Ohne
  Auswahldialog (`acmFormatChoose`: nicht unterstützt), ohne Filter, ohne
  fremde `.ACM`-Treiber.
- `waveOutOpen`, MCI und AVI brauchen es nicht: nächster Abschnitt.

Prüfprogramm `ACMTEST` (`gui/demo/acmtest.c`, nur Platte): neun Fälle in QEMU,
auch in getrenntem Prozess (`SET WIN16PROC=1`), Ergebnis wie ffmpeg; auf
Pentium 75 und Pentium II in 86Box dasselbe Byte für Byte. Mit einem fremden
Programm, das ACM benutzt, noch nicht geprüft.

### Tonausgabe der Oberfläche: AVI, waveOut, MCI, Systemklänge

`waveOutOpen` (auch 32 Bit), MCI `waveaudio`, `sndPlaySound` und die
Tonspur von AVI-Dateien nehmen seit 30.12.2026 außer PCM auch MS- und
IMA-ADPCM, A-law, u-law, MP3 und MP2 (PCM über 16 Bit: Abschnitt „PCM,
AIFF, Opus und WMA“). Der Dekoder sitzt an einer Stelle,
unter dem gemeinsamen Tonstrom in `gui/mmsystem.c`:

    waveOut  sndPlaySound  MCI waveaudio  AVI
        └────────┴──────┬──────┴───────────┘
                  st_open, st_write            mmsystem.c
                   PCM │      │ verdichtet
                       │   gui/mmdec.c -> WAVEDEC.DLL -> *.COD
                       └──────┴── AUD_WRITE

- **`WAVEDEC.DLL`** (`gui/wavedec.c`, 4 KB, Diskette 8) hält einen Strom,
  sucht den Dekoder in der Liste (`apps/codreg.c`, also auch eigene) und
  wird erst mit dem ersten verdichteten Klang geladen. Aufträge in
  `gui/wavedec.h`. GUI.EXE wächst in DGROUP nicht.
- **Zeit**: gerechnet wird mit den gespielten Millisekunden der Karte, nicht
  mit Byte der Datei. `nAvgBytesPerSec` gilt nur bei MP3 und MP2; bei
  ADPCM und G.711 rechnet `dec_avg` es aus Blockgröße und Rate aus (viele
  Dateien tragen dort Falsches ein). Bei MP3 in WAV zählt der Abschnitt
  `fact`, wenn es ihn gibt (VBR-Dateien nennen 0).
- **AVI**: `dwSampleSize` 0 heißt ein MP3-Rahmen je Stück; Länge und
  Springen gehen dann über `dwRate/dwScale`. Bis 131.072 Tonstücke.
- `waveOut` nimmt Puffer beliebiger Länge, auch mitten im Block. Fertig
  gemeldet wird ein Puffer, wenn sein Ton gespielt ist.
- Aufnahme (`waveIn`) bleibt PCM. AAC, FLAC und Vorbis gehen hier nicht,
  dafür sind PLAY und die Medienwiedergabe da.

Prüfprogramm `WAVETEST` (`gui/demo/wavetest.c`, nur Platte): `waveOut` mit
Stelle, Abbruch und Neubeginn, MCI mit Teilstück, Stelle und Pause,
`sndPlaySound`. QEMU: MS-ADPCM gleich bis aufs letzte Bit mit ffmpeg, MP3
höchstens 2 Stufen daneben, auch in getrenntem Prozess. AVI mit MP3, MP2,
MS-, IMA-ADPCM, u-law und PCM: ganz, Pause, Springen, Ton und Bild nach
dem Sprung an derselben Stelle; 14 beschädigte Dateien ohne Absturz.
86Box: Cinepak 320×240 mit 15 Bildern und MP3 (44,1 kHz stereo) auf dem
Pentium 75 und dem Pentium II ohne Lücke im aufgenommenen Ton. Win32-Programme und fremde
Videos mit verdichtetem Ton sind noch nicht geprüft.

### Fenster „Codecs“ in der Systemsteuerung

`CTLCODEC.EXE` (Diskette 8, `apps/task_ctlcodec.c`) zeigt alle Module mit
Art und Stand, darunter Name, Datei, Formate und Anforderungen des
gewählten. Ausschalten und Einschalten, Hinzufügen (prüft das Modul, fragt
vor dem Ersetzen und kopiert es nach `\DOS\SYSTEM`), Entfernen (nur eigene
Einträge, die Datei bleibt). Änderungen gelten ab der nächsten Datei. Die
Liste ändert `apps/codedit.c`, dieselbe Quelle wie für `CODECS.EXE`.
Geprüft in QEMU, deutsch und englisch.

Noch nicht dabei: Video.

## Wahl des Dekoders und Herkunft

**libmad 0.15.1b** (Underbit Technologies, GPL-2.0-or-later) ist der
Dekoder. Gründe: Festkomma, läuft also auch auf Rechnern ohne
Koprozessor; auf dem 486 und dem Pentium II schneller als der Vergleich;
MPEG-1, -2 und -2.5, Layer I bis III; die Lizenz ist dieselbe wie unsere.
Quelle: Debian-Paket 0.15.1b-10.2 samt den Korrekturen `length-check` und
`md_size` (Zugriffe hinter das Pufferende). In `codec/mp3/mad/` liegt nur,
was der Dekoder braucht. Geändert: Zeitrechnung und `malloc` entfernt
(Speicher kommt vom Rufer), eigener Rechenweg `FPM_WATCOM` in `fixed.h`.

**minimp3** (Commit 928adbca, CC0-1.0, `LICENSES/CC0-1.0.txt`) liegt nur
zum Vergleich bei (`codec/mp3/minimp3/`, `MP3F.COD`, nicht auf den
Disketten). Es rechnet mit Gleitkomma und braucht einen Koprozessor; auf
dem Pentium ist es etwas schneller.

Rechenweg: `OPT_SSO` rechnet die Synthese mit 32-Bit-Produkten, 13 %
schneller auf dem 486. Abstand zum Gleitkomma-Dekoder von ffmpeg 78 dB
(ohne `OPT_SSO` 81 dB), Fehler im Mittel 0,4, höchstens 2,4 von 32.768
Stufen. Umschalten beim Bau mit `MADDEF=-dFPM_WATCOM`.

Patente: Das MP3-Lizenzprogramm endete am 23.04.2017 mit dem letzten darin
enthaltenen Patent. Zu AAC: `docs/CODEC-AV.md`.

## Prüfung

- `tests/codec/codrun.c` führt genau die Datei `MP3.COD` unter Linux aus
  (Marken um alle Puffer, gesperrte Seite hinter der Eingabe),
  `alle.sh` vergleicht mit ffmpeg: 128, 192, 320 kbit/s, VBR, Mono, MP2,
  22 und 8 kHz.
- 360 verfälschte Dateien (auch mit `/H` und `/M`): kein Absturz, kein
  Überlauf, kein Hänger. Stapel 7.752 von 16.384 Byte.
- QEMU mit SB16: `aufn.py` findet das Lied vollständig in der Aufnahme,
  größte Abweichung 2 Stufen.
- 86Box: Messwerte oben. Der aufgenommene Ton hat auf Pentium II und DX4-100 keine
  Lücke, die Zählung in PLAY meldet dort nichts. Auf dem DX2-66 fehlt in
  voller Qualität hörbar Ton, mit `/H /M` nicht; PLAY meldet das richtig.

## Grenzen

- Nur 6.x und 7.x, nicht 5.x: Der Block braucht einen 386.
- 86Box rechnet jede Multiplikation auf dem 486 mit gleich vielen Takten;
  ein echter 486 ist bei kleinen Faktoren früher fertig. Die 486-Werte
  sind also eher zu hoch. Auf echter Hardware nicht gemessen.
- Keine Titelanzeige. PLAY springt nicht, die Medienwiedergabe schon.
