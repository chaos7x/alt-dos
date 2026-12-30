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
- `apps/codplay.h` ist der Teil von PLAY: Dateileser, Ring, Messung.
  Dateileser und Dekoder sind getrennt; der Dekoder kennt keine Marken und
  keine Dateinamen.
- Aufteilung des Fensters: Block ab 10000h (bis 1 MB), dahinter je 64 KB für
  Stapel, Eingabe und Ton, dann der Arbeitsspeicher. Belegt wird nur, was
  der Kopf verlangt. AAC, ALAC, FLAC und Vorbis: `docs/CODEC-AV.md`.

Passend zum vorgemerkten Codec-Dienst für 6.x und 7.x: Der Kopf nennt die
Formate, `CF_PACKET` ist für Behälter wie M4A und Ogg vorgesehen, `CX_OPEN`
nimmt deren Angaben (AAC, ALAC) entgegen. In der 7.x läuft dieselbe Quelle als
gewöhnlicher 32-Bit-Code: `tests/codec/gcc.sh` übersetzt sie mit GCC für den
486, das Ergebnis weicht höchstens 1 Stufe vom Block ab. Der Dienst selbst (Registry,
Dateileser als Module, Hüllen für ACM und Video für Windows) ist noch
nicht gebaut.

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
- Kein Springen, keine Titelanzeige. Eine ID3v1-Marke am Dateiende zählt
  bei `/T` als 1 Fehler, ein Xing-Kopf ergibt einen stillen Rahmen (26 ms).
- Nur `PLAY` spielt MP3, noch nicht die Medienwiedergabe.
