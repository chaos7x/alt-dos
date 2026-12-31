<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Multimedia in 6.6 (und 5.6)

Entscheidung des Nutzers (17.12.2026): Multimedia kommt noch in 6.6 und
per Rückport in 5.6, vor deren Freigabe (vorher Schritt 4 in
`docs/FAHRPLAN.md`). Gewünscht dazu die Auswahl der Klänge wie in der
Systemsteuerung von Windows 3.1.

Bestand vorher (`docs/GUI-WIN16.md` „Stand: MMSYSTEM“): sndPlaySound,
waveOut, midiOut (MPU-401/FM), mmio, MCI `waveaudio` und `sequencer`
(nur Wiedergabe), MessageBeep aus WIN.INI `[sounds]`; Ton im Kernel
`kernel/audio.c`, Treiber `SB16.SYS`. Es fehlten Aufnahme, CD-Audio,
Video (AVI) und eine Klangauswahl in der eigenen Systemsteuerung.

## Stufen

| Stufe | Inhalt | Stand |
|---|---|---|
| 1 | Klang der Systemsteuerung wie Windows 3.1, eigene Systemklänge, Klänge zu Start/Ende der Oberfläche und zu MessageBox | erledigt (17.12.2026) |
| 2 | Aufnahme: SB16 per DMA, Audio-FAPI, `waveIn*`, MCI `waveaudio` record/save, eigener Klangrecorder | erledigt (17.12.2026) |
| 3 | CD-Audio: Audiobefehle ATAPI/SCSI (`DRV_CDAUDIO`), FAPI `DosCdAudio`, MCI `cdaudio`, `CDPLAY.EXE`, MSCDEX-Audio in der DOS-Box, CD-Spieler `CDPLAYER.EXE`; seit 6.7 Audio-CD als WAV-Dateien | erledigt (17.12.2026, WAV 24.12.2026) |
| 4 | Video für Windows: AVI mit RLE8 und MS Video 1 samt Ton, MCI `avivideo`, eigene Medienwiedergabe `MEDIA.EXE` (Schritt 1); Cinepak und MSVIDEO (DrawDib, IC*) als Schritt 2 | Schritt 1 und 2 erledigt (18.12.2026; Dekompressoren seit Stufe 7) |
| 5 | MIDI-Eingang `midiIn*` (nur 6.8) | erledigt (26.12.2026); **mit einem echten MIDI-Gerät nicht getestet** |
| 6 | Einstellbarer MIDI-Mapper `CTLMIDI.EXE` (nur 6.8) | erledigt (26.12.2026) |
| 7 | Dekompressoren für fremde Programme (IC*), DrawDib mit verdichteten Bildern, installierbare Treiber, MCIWnd (nur 6.8) | erledigt (26.12.2026) |
| 8 | Klangbank der AWE32/AWE64 im Fenster laden: `CTLAWE.EXE` (nur 6.8) | erledigt (26.12.2026) |
| 9 | Codec-Dienst: MP3, AAC, ALAC, FLAC, Ogg Vorbis, Opus, WMA, AIFF und PCM bis 32 Bit in PLAY und Medienwiedergabe, anmeldbare Dateileser und Dekoder (6.9) | erledigt (30.12.2026), `docs/CODEC.md`; verdichtete WAV-Dateien (ADPCM) und ACM für Win16 (`MSACM.DLL`) ebenso; Ton von AVI-Dateien, `waveOut`, MCI und Systemklänge auch verdichtet (`WAVEDEC.DLL`), Fenster „Codecs“ in der Systemsteuerung (`CTLCODEC.EXE`) |

Lizenz: alles eigener Code (GPL-2.0-or-later). Wine bis 20020228 darf
übernommen werden, Neueres nur nach Einzelfallentscheid des Nutzers.

## Stufe 1: Klang (17.12.2026)

**Systemsteuerung, Bereich Klang** (`apps/task_control.c`, `a_klang`):
Aufbau wie MAIN.CPL von Windows 3.1 – links „Ereignisse“ aus WIN.INI
`[sounds]` (Schlüssel = `Datei,Beschreibung`, gezeigt wird die
Beschreibung), rechts „Dateien“: die `.WAV` eines Verzeichnisses
(Vorgabe das Windows-Verzeichnis `\DOS`), `<keine>`, `[..]`,
Unterverzeichnisse und Laufwerke ab C: (Doppelklick wechselt). Ein
markiertes Ereignis zeigt seine Datei, die Wahl einer Datei ordnet sie
zu (`<keine>` schreibt `none`). „Test“ bzw. Doppelklick spielt die Datei
über MMSYSTEM in GUI.EXE (neuer Kernaufruf `sndPlaySound` für
FX-Programme, `GuiPlaySound`, native.txt hinten). „Systemklänge
aktivieren“ = `[windows] Beep=`. Darunter wie bisher Gesamt-, Digital-
und FM-Lautstärke. Liegt die Datei im Windows-Verzeichnis, steht in
der WIN.INI nur ihr Name (wie Windows), sonst der Pfad. Abbrechen
lässt WIN.INI unberührt und stellt den Mischer zurück.

**Eigene Systemklänge** (`tools/mkaudio.py`, berechnet, 22050 Hz, 8 Bit
mono, zusammen 133 KB, Diskette 5 bzw. Platte nach `\DOS`):

| Ereignis | Schlüssel | Datei |
|---|---|---|
| Standard | SystemDefault | BELL.WAV |
| Hinweis | SystemExclamation | NOTICE.WAV |
| Kritischer Abbruch | SystemHand | STOP.WAV |
| Frage | SystemQuestion | QUESTION.WAV |
| Sternchen | SystemAsterisk | STAR.WAV |
| Oberfläche starten | SystemStart | ATSTART.WAV |
| Oberfläche beenden | SystemExit | ATEND.WAV |

Fehlt `[sounds]` in der WIN.INI, liefert GUI.EXE diese Vorgaben
(`v_snd` in `gui/ini.c`, vorher die Namen von Windows – ding.wav &
Co., die AT-DOS nicht mitliefert). Eine Windows-Installation bringt ihre
eigene WIN.INI mit; deren Klänge bleiben, wenn die Dateien da sind.

**Wann es klingt** (wie Windows 3.1):
- MessageBox spielt den Klang zu ihrem Symbol (MB_ICONHAND →
  SystemHand, MB_ICONQUESTION → SystemQuestion, MB_ICONEXCLAMATION →
  SystemExclamation, MB_ICONASTERISK → SystemAsterisk, ohne Symbol
  SystemDefault) – `mm_beep` in `gui/user.c`.
- MessageBeep: `Beep=no` macht sie ganz still (auch kein Piepser), ohne
  Karte oder Datei bleibt der Piepser des Lautsprechers.
- Start der Oberfläche spielt SystemStart nebenher, sobald die Shell
  geladen ist; das Ende spielt SystemExit ganz, bevor die Grafik
  schließt (`mm_sysnd` in `gui/mmsystem.c`, Aufruf in `gui/main.c`).
  Beide auch bei `Beep=no` (Windows 3.1 ebenso). Der Startklang wartet,
  bis die Shell in einem Durchlauf der Hauptschleife nichts zu tun hat
  (höchstens 200 Durchläufe) – während sie lädt, stockte er.

**Ton auf dem 386:** der Tonthread von MMSYSTEM läuft zeitkritisch
(`PRTYC_TIMECRITICAL`, wie die Audio-Threads von OS/2), sndPlaySound
öffnet den Strom ohne `AUD_SMALL` (Abschnitte 4 KB statt rate/32, bei
22 kHz 186 ms statt 31 ms) – Systemklänge brauchen keine kurze
Verzögerung. waveOut und MCI bleiben bei `AUD_SMALL`.

Geprüft in QEMU (`-device sb16`, Mitschnitt als WAV): Start- und
Endeklang im Mitschnitt (1,4 s bzw. 1,2 s), Dialog mit sieben
Ereignissen, Test spielt QUESTION.WAV, Zuordnung BELL.WAV → Frage
steht danach in der WIN.INI, `Beep=yes` bleibt; Win16-Testreihe
(RUNALL) unverändert (nur die bekannten 42 Bildpunkt-Reste). DGROUP von
GUI.EXE A310h → A320h (Prioritätssatz des Tonthreads).

Geprüft in 86Box (`n386`: asus386, 386DX/40, 4 MB, GD5434, AHA-154xC,
SB16; Mitschnitt über OpenAL `wave`): Dialog und Test wie in QEMU, Test
und Endeklang lückenlos. Der Startklang zeigt im Mitschnitt Lücken von
50 ms, aber vollständigen Inhalt – 86Box fiel beim Laden von PROGMAN
auf 54–80 % Tempo (Fenstertitel), der Mitschnitt läuft in Echtzeit des
Wirts; bei 100 % lückenlos.

## Stufe 2: Aufnahme (17.12.2026)

**Treiber** (`drivers/sb16.c`): derselbe Puffer wie die Wiedergabe
(16 KB, vier Abschnitte), Auto-Init-DMA in die Gegenrichtung (Modus 54h
statt 58h). SB16 (DSP 4): Eingangsrate 42h, dann BEh (16 Bit) bzw. CEh
(8 Bit) mit Eingabe/Auto-Init/FIFO; DSP 2.01–3.xx: Zeitkonstante 40h,
Blockgröße 48h, 2Ch (8 Bit mono). Der Interrupt zählt volle Abschnitte;
`AR_READ` wartet auf den ersten und holt dann, was da ist. Liest
niemand rechtzeitig, wird der älteste Abschnitt überschrieben und
gezählt (`AR_RECSTOP` meldet die Zahl). `AUDCAP_REC` ab DSP 2.01.
Wiedergabe und Aufnahme schließen sich aus (die Karte kann nur eins).

**Audio-FAPI** (`kernel/audio.c`, `include/fapi_abi.h`): `AUD_RECOPEN`
(14, Format wie `AUD_OPEN`, `| AUD_SMALL` für Abschnitte von rate/32),
`AUD_READ` (15, Puffer, Länge → Bytes, wartet), `AUD_RECCLOSE` (16 →
verlorene Abschnitte). Einer nimmt zur Zeit auf (Prozess, nicht
Thread); solange er aufnimmt, spielen Schreiber stumm im Echtzeittempo
weiter (wie Programme im Hintergrund). Endet der Prozess, schließt
`aud_task_end` die Aufnahme.

**MMSYSTEM** (`gui/mmsystem.c`): `waveIn*` mit einem Gerät (`HWI`
0B02h). AUD_READ wartet, deshalb liest ein eigener, zeitkritischer
Aufnahmethread (nur mit Tonthread, wegen der gemeinsamen Sperre) in
einen Zwischenpuffer und verteilt auf die Puffer des Programms; volle
Puffer gehen über `MM_WIM_DATA` aus der Hauptschleife zurück (Rückrufe
Fenster, Task, Funktion wie bei waveOut). `waveInStop` gibt den
angefangenen Puffer zurück, `waveInReset`/`waveInClose` alle.
`waveInGetPosition` zählt die aufgenommenen Bytes.

**MCI waveaudio** (`gui/mci.c`, `mr_*` in mmsystem.c): `open new type
waveaudio`, `set … bitspersample/samplespersec/channels` (auch
`MCI_WAVE_SET_*`), `record` (`from`/`to`, `insert`/`overwrite` werden
angenommen), `stop`, `save Datei`, `status … mode` = `recording`,
`capability … can record`/`can save`. Aufgenommen wird über waveIn in
eine Zwischendatei `~WR….TMP` im TEMP-Verzeichnis, die gleich eine
WAV-Datei ist (Kopf beim Stoppen nachgetragen); danach spielt waveaudio
sie wie jede andere. Ein weiteres `record` hängt an, auf eine geladene
Datei folgt eine neue Aufnahme (Vereinfachung: kein Einfügen mitten
hinein). `save` kopiert, `close` löscht die Zwischendatei. Vorgabe
11025 Hz, 8 Bit, mono.

**Klangrecorder** `SOUNDREC.EXE` (`apps/task_soundrec.c`, FX-Programm
der Oberfläche, Gruppe Zubehör, Symbol aus `tools/mkicons.py`): eigener
Entwurf nach dem Vorbild von Windows 3.1 – Stelle und Länge, der ganze
Klang als Hüllkurve mit der Stelle als Strich, Regler, Knöpfe Anfang/
Ende/Wiedergabe/Stopp/Aufnahme; Menüs Datei (Neu, Öffnen, Speichern,
Speichern unter), Bearbeiten (vor/nach der Stelle löschen), Effekte
(lauter, leiser, umkehren). Nimmt direkt über die Audio-FAPI auf und
spielt ab (eigener zeitkritischer Thread, die Fensterseite sieht alle
100 ms nach), Klang in Segmenten zu 32 KB bis 512 KB (47 s bei 11025 Hz,
8 Bit, mono), WAV mit 8/16 Bit mono/stereo. Eine Aufnahme beginnt an
der Stelle und ersetzt den Rest dahinter. Tasten: Leertaste
Wiedergabe/Stopp, A Aufnahme, W, S, Pos1, Ende, Pfeile ±0,5 s.

**Prüfprogramm** `MMTEST.EXE` (`gui/demo/mmtest.c`, Win16, Platte
`\DEMO`): waveIn mit zwei Puffern und Fensterrückruf, danach MCI als
Text (open new, set, record, stop, status, record dazu, save, play
wait, close, Datei wieder öffnen); schreibt `MMTEST.TXT`.

Geprüft in 86Box (`n386`, SB16 DSP 4.05): MMTEST 0 Fehler (2 s
Aufnahme = 5 volle Puffer à 4 KB, 22.520 Byte; MCI 16.544 Byte nach
1,5 s, angehängt 21.824, `MMREC.WAV` mit 11025 Hz). SOUNDREC: Aufnahme,
Wiedergabe direkt danach, Speichern (`AUFN.WAV` 48.576 Byte, gültiger
Kopf), Öffnen von `QUESTION.WAV` mit Hüllkurve. Der Eingang von 86Box
liefert Stille (alle Werte 80h) – geprüft sind also DMA, Interrupt,
Takt und Weg der Daten, nicht der Klang. Die Länge folgt der Zeit des
Gasts: 86Box lief während der Aufnahme mit 40–58 % (Fenstertitel),
8,3 s Wirtszeit ergaben 4,4 s Aufnahme. QEMU kennt keine
SB16-Aufnahme (ADC fehlt), dort meldet AUD_READ nach 1 s 0 Byte.

## Stufe 3: CD-Audio (17.12.2026)

**Treiber**: neuer Befehl `DRV_CDAUDIO` (12) in allen Treibern mit
CD-Laufwerken (IDE/ATAPI, AHCI, AHA154X, NCR8XX, AIC7XXX, NCR5380,
VIOSCSI). Die SCSI-2/MMC-Befehle baut `drivers/cdaudio.h` (READ TOC
Format 0 in LBA, PLAY AUDIO MSF, PAUSE/RESUME, STOP PLAY, READ
SUB-CHANNEL Q, START STOP UNIT zum Einziehen der Lade); der Treiber
schickt sie wie READ, Antwort in DMABUF.

**FAPI 72h `DosCdAudio`** (`kernel/audio.c` `cd_fapi`, KTEXT5; Prüfung
des Laufwerks gemeinsam mit DosEject in kernel.c, `blk_cmd`): TOC liest
erst den Kopf und dann so viel, wie erste bis letzte Spur plus Auslauf
brauchen – 86Box meldet im Kopf einer kurzen Abfrage nur 2 Byte Länge.
STOP fällt auf PAUSE zurück (ältere SCSI-Laufwerke kennen 4Eh nicht).

**MCI `cdaudio`** (`gui/mci.c`, wie MCICDA von Windows 3.1): open (ohne
Element das erste CD-Laufwerk, mit Element `X:` dieses), play from/to
(auch notify/wait), stop, pause, resume, seek, status (length, position,
number of tracks, current track, mode, media present, ready, start
position, time format, `type track n` = audio/other, auch mit `track
n`), set time format milliseconds/msf/tmsf, set door open/closed,
capability, info product/identity (aus der TOC), break. Zeitformate wie
Windows: MSF `m | s<<8 | f<<16`, TMSF `t | m<<8 | s<<16 | f<<24`,
Längen in TMSF kommen als MSF; Text `mm:ss:ff` bzw. `tt:mm:ss:ff`.
`close` hält die CD nicht an (wie Windows; Programme spielen nebenher
weiter). Das Ende eines Abspielens erkennt `mci_poll` (Audiostatus 13h/
14h oder nicht mehr spielend) und schickt MM_MCINOTIFY. GUI.EXE trägt
`CDAudio=mcicda.drv` in eine vorhandene SYSTEM.INI `[mci]` nach.

**CDPLAY.EXE** (`apps/task_cdplay.c`, Diskette 5 bzw. `\DOS\COMMAND`):
`CDPLAY [X:] [n [m]] | STOP | PAUSE | WEITER | ZU`. Ohne Laufwerk das
erste, das STATUS beantwortet (oder ohne Unterkanal wenigstens die TOC,
QEMU).

**Prüfung**: `MMTEST CD` (`gui/demo/mmtest.c`, Test-CD mit drei
Audiospuren à 8 s) – Öffnen, TOC, Längen und Stellen in allen
Zeitformaten, Spurtyp, Abspielen, Pause, Weiter, Stopp, `play … wait`
(3 s), notify.
- 86Box `n386` (AHA-154xC, SCSI-CD an ID 3, Abbild als CUE/BIN, SB16):
  MMTEST CD 0 Fehler; `CDPLAY 2` hörbar im Mitschnitt (660 Hz, dann
  880 Hz von Spur 3, Ende nach 16 s); die Lesefehler beim Einhängen der
  reinen Audio-CD (Sektor 10h, Sense 5) sind still.
- QEMU (IDE/ATAPI, Daten-CD): TOC über IDE.SYS (eine Datenspur); QEMU
  kann keine Audiobefehle.
- Win16-Testreihe (RUNALL): unverändert, nur die bekannten
  Bildpunkt-Reste (R_GDI 37, R_MF 4).

**MSCDEX-Audio in der DOS-Box** (`kernel/redir.c` `cd_req`, über
`kf_cdaud` in audio.c): IOCTL 10 (Spuren, Auslauf) und 11 (Anfang und
Art einer Spur) aus der TOC, 12 Q-Kanal (Spur/Index in BCD, Zeit in der
Spur und auf der CD), 15 Audiostatus (angehalten, Anfang/Ende des
letzten PLAY), Gerätestatus mit Bit 4 (Audio); PLAY AUDIO (HSG oder Red
Book), STOP AUDIO (spielt → Pause, sonst Stopp), RESUME; Belegt-Bit
0200h im Auftragskopf, solange die CD spielt. Geprüft in 86Box `n386`
mit einem eigenen Prüfprogramm (nur /tmp): Spuren 1–3, Auslauf
00:26:00, Spur 2 bei 00:10:00, PLAY 4 s → 0300h, Q-Kanal nach 1 s Spur
02 bei 0:00:67, Pause → 0100h und Status angehalten, RESUME, Ende →
0100h.

**CD-Spieler** `CDPLAYER.EXE` (`apps/task_cdplayer.c`, FX-Programm der
Oberfläche, Gruppe Zubehör, Symbol aus `tools/mkicons.py`; eigener
Entwurf): Anzeige mit Spur und Zeit in der Spur (bzw. Spuren und
Gesamtlänge, „Pause“, ohne CD „Keine Audio-CD eingelegt“), Knöpfe
Zurück (in der Spur an den Anfang, sonst vorige Spur), Spielen, Pause
(auch Weiter), Stopp, Vor, Auswurf; Liste der Spuren (Doppelklick
spielt, Auswahl folgt der laufenden Spur), Menü CD mit denselben
Befehlen. Fragt zweimal je Sekunde den Zustand ab, ohne CD alle 2 s die
TOC; Datenspuren überspringt es. Die CD spielt nach dem Beenden weiter.
Geprüft in 86Box `n386`: Spur 2 spielen, Wechsel auf Spur 3 in der
Liste, Pause/Weiter, Ende der CD zurück auf die Übersicht.

Fund des Nutzers (18.12.2026, P3B-F mit AIC7XXX, leeres ZIP-Laufwerk
vor dem CD-ROM): CD-Spieler und CDPLAY nahmen das ZIP-Laufwerk, weil
DosCdAudio auf einer leeren Wechselplatte erst `vol_present` prüfte und
„nicht bereit“ meldete (für die Programme „CD-Laufwerk ohne CD“). Jetzt
prüft der Kernel zuerst die Geräteart (FAPI_ERR_DENIED, wenn nicht
2048er-Blöcke). Dazu zeigte der Datei-Manager bei einer reinen Audio-CD
„0 KB von 4.294.967.294 KB frei“ (`dem_cd_size` gab die unbekannte
Größe FFFFFFFFh des Treibers weiter) – jetzt 0, und der Datei-Manager
verweist auf CD-Spieler/Medienwiedergabe (seit 6.10 Medienplayer). Nachgestellt und geprüft in
86Box `n386` mit ZIP 250 an SCSI-ID 2 und der Test-CD an ID 3.

ATAPI-CD in 86Box (18.12.2026): `IDE.SYS` fand das CD-ROM am `ide_isa`
nicht, weil Paketgeräte nach dem Reset Status 00h melden (DRDY aus,
ATA-4); jetzt zählt die Signatur 14h/EBh (`docs/TREIBER.md`). Geprüft in
86Box `n386` mit `ide_isa` und der Test-CD als primärer Master: CDPLAY
listet und spielt (Ton im Mitschnitt), MMTEST CD 0 Fehler.

### Audio-CD als WAV-Dateien (6.7, 24.12.2026)

Wunsch des Nutzers: eine Musik-CD zeigt ihre Titel als `Spur01.WAV`,
`Spur02.WAV` … im Stamm des CD-Laufwerks (wie cdfs unter Linux), und
sie lassen sich wie jede Datei kopieren, abspielen und öffnen.

- **Wann**: die CD beginnt mit einer Audiospur und hat kein ISO 9660.
  Die Nummer ist die der Spur; Datenspuren (CD-Extra) fehlen in der
  Liste, die Lücke zur Datensitzung (11.400 Rahmen) ist abgezogen. CDs,
  die mit einer Datenspur beginnen (Spiele mit Musik), zeigen weiter nur
  ihre Dateien – sonst kopierte `XCOPY D:\` die Musik mit.
- **Inhalt**: 44 Byte WAV-Kopf (PCM, 44,1 kHz, 16 Bit, stereo), dahinter
  der Ton, wie ihn das Laufwerk liefert. Bezeichnung `AUDIO-CD`, Datum
  01.01.1980 (die CD nennt keins), 10 MB je Minute.
- **Weg**: `ISO9660.IFS` (`cdda_*`) macht aus Spurverzeichnis und
  Dateistelle die Rahmennummer und ruft `DH_CDDA`. Der Kernel
  (`cd_dda` in `kernel/cdra.c`) liest 8 Rahmen je
  Befehl in den Puffer, den Daten-CDs auch benutzen (unter 4 MB RAM
  dafür 20 statt 16 KB). Der Treiber bekommt `DRV_CDAUDIO` mit `CDA_READ` und schickt
  READ CD (BEh); alle CD-Treiber können es (`drivers/cdaudio.h`,
  `drivers/scsilib.h`).
- **Größe des Datenträgers**: `DosQFSInfo` und MSCDEX melden bei einer
  Audio-CD jetzt den Auslauf aus der TOC (`dem_cd_size`) statt 0; der
  Datei-Manager öffnet das Laufwerk damit wie jedes andere.
- **Grenzen**: Laufwerke aus der Zeit vor MMC (alte SCSI-Laufwerke mit
  herstellereigenen Befehlen) kennen READ CD nicht: die Titel stehen im
  Verzeichnis, das Lesen meldet einen Fehler. Versatz zwischen zwei
  Befehlen (Jitter alter Laufwerke) wird nicht ausgeglichen. Liest ein
  Programm Titel, während der CD-Spieler spielt, hält die Wiedergabe an.

- **Zwei Kopien gleichzeitig**: wer auf den Puffer wartet, schläft über
  `kf_ufs_block` und gibt dabei die Kernelsperre ab (mit `proc_block`
  standen beide Kopien für immer). Von zwei Laufwerken holt jede Kopie
  erst ihre 8 Rahmen ab, bevor die andere liest. Zwei Titel derselben CD
  zugleich gehen auch, sind aber langsamer als nacheinander.
- **Trantor T130B** (`NCR5380.SYS`): 8 Rahmen gehen im Blockbetrieb, nur
  der Rest am Spurende (unter 128 Byte) byteweise. 86Box braucht
  byteweise je Byte so lange wie sonst für den ganzen Befehl; schafft
  das Laufwerk READ CD in 5 s nicht, meldet der Treiber es und lehnt den
  Befehl bis zum Neustart ab, statt minutenlang zu hängen.

Geprüft (24.12.2026) mit einer Test-CD aus drei Audiospuren, jede Kopie
Byte für Byte gegen das CD-Abbild verglichen: 86Box 386DX/40 mit 4 MB an
AHA-154xC, Trantor T130B, AHA-1520A und IDE (ATAPI), auch mit krummen
Spurlängen (4,2 MB in rund 10 s, CD 8x); P3B-F mit CD am AHA-2944UW und
gleichzeitig einer zweiten am NCR 53C810 bzw. AM53C974. Am 386DX/40
außerdem: zwei Titel derselben CD gleichzeitig, CD-Wechsel im laufenden
System (Audio, Daten, Audio), CD mit Datenspur am Ende bzw. am Anfang,
Kopieren aus der DOS-Box, CDPLAY danach, Datei-Manager, PLAY. Daten-CDs
unverändert (QEMU, 86Box). `AHCI.SYS` und `VIOSCSI.SYS` benutzen
denselben Befehl, sind damit aber nicht geprüft: sie laufen nur in QEMU,
und QEMU kennt keine Audio-CDs.

## Stufe 4: Video (AVI), Schritt 1 (18.12.2026)

Entscheidung des Nutzers (18.12.2026): zwei Schritte – 1. Wiedergabe
mit RLE8 und MS Video 1 samt Ton, MCI und Medienwiedergabe (für 6.6);
2. Cinepak danach (6.6 oder 6.7). MSVIDEO-Exporte (DrawDib, IC*) gehören
zu Schritt 2.

**AVI-Leser und Decoder** (`gui/avi.c`, GX-Code, eigener Code):
RIFF `AVI ` mit `hdrl` (avih, strl/strh/strf), `movi` und `idx1`
(Versatz relativ zu `movi` oder zum Dateianfang, Schlüsselbilder 10h);
ohne Index liest es `movi` der Reihe nach. Tabellen der Bild- und
Tonstücke in eigenen Segmenten (4.096 Einträge je Segment). Bildpuffer
in Bändern ganzer Zeilen (je unter 64 KB), Zeile 0 unten wie im DIB.
Decoder: unverdichtet 8/24 Bit, RLE8 (BI_RLE8, `mrle`), MS Video 1
(`cram`/`msvc`/`wham`) mit 8 Bit (Farbtabelle) und 16 Bit (RGB555,
ausgegeben als 24 Bit). Ein Bild dekodiert ab dem letzten
Schlüsselbild bzw. ab dem aktuellen. Andere Formate: Fehler „Für dieses
Videoformat gibt es keinen Dekompressor.“ (`MCIERR_AVI_NOCODEC`).

**Ton**: PCM-Spur (seit 6.9 auch MP3, MP2, ADPCM, A-law, u-law,
`docs/CODEC.md` „Tonausgabe der Oberfläche“) als vierter Besitzer des Tonstroms in
`gui/mmsystem.c` (1 waveOut, 2 sndPlaySound, 3 MCI waveaudio, 4 AVI); der
Tonthread holt die Stücke mit `av_feed()` aus der Datei (eigener
Dateizeiger). Die Uhr der Wiedergabe ist der gespielte Ton (geschrieben
minus Vorrat), ohne Ton oder danach die Systemuhr; Bilder, die zu spät
kommen, werden übersprungen (nur dekodiert, nicht gezeigt). Spielt schon
ein anderer Besitzer, läuft das Video stumm.

**Ausgabe**: eigenes Fenster (Klasse `AVIWnd`, Titel = Dateiname,
erscheint mit PLAY) oder ein Fenster des Programms (`window handle`).
StretchDIBits Band für Band; ist das Ziel anders groß als das Bild,
streckt `paint_sc` selbst (nächster Punkt) und gibt 1:1 aus – über
StretchBlt brauchte 320×240 in QEMU 300 ms je Bild, auf dem 386/40
über 10 s. In 256 Farben wählt und realisiert es eine Palette aus der
Farbtabelle des Films (wie MCIAVI) und gibt das Bild sofort aus
(`gdi_flush`, auch während MCI_WAIT).

**MCI `avivideo`** (`gui/mci.c`, Befehle wie MCIAVI von Windows 3.1):
open (auch `style`/`parent`), close, play (from/to, repeat, window,
fullscreen wie window; reverse → nicht unterstützt), pause, resume,
stop, seek, step (by, reverse), cue/realize (ohne Wirkung), status
(length, position, mode, window handle, speed 1000, frame rate,
palette handle, time format, ready, media present), set time format
frames/milliseconds, set audio all on/off, setaudio on/off, window
(handle default|n, state hide/show/minimize/…, text), put/where
(source, destination, window; `at x y w h`), update (hdc), capability
(has video, device type 515). Vorgabe-Zeitformat Bilder. Gerät
`AVIVideo` (`[mci]` `AVIVideo=mciavi.drv`, `[mci extensions]`
`avi=AVIVideo` – GUI.EXE trägt beides in vorhandene SYSTEM.INI/WIN.INI
nach). `MCI_WAIT` gibt seit 18.12.2026 während des Wartens die Sperre
des Tonzustands ab (`mm_lkfree`/`mm_lkback`): vorher fütterte nur die
Warteschleife nach, und mit AVI stockte der Ton auf dem 386.

Seit 6.10 (31.12.2026) gibt es `MEDIA.EXE` nicht mehr, der Medienplayer
`PLAYER.EXE` ersetzt es (`docs/MEDIEN.md`); MCI für Win16 bleibt. Der folgende
Absatz beschreibt die 6.6 bis 6.9.

**Medienwiedergabe** `MEDIA.EXE` (`apps/task_media.c`, FX-Programm der
Oberfläche, Gruppe Zubehör, Diskette 8; eigener Entwurf): Datei öffnen
(Video, Klang, MIDI) oder Audio-CD, Anzeige Stelle/Länge/Zustand und
Gerät, Leiste zum Springen, Knöpfe Spielen, Pause, Stopp, Auswurf (CD),
Menü mit Wiederholen. Steuert nur über MCI-Befehle als Text
(`GuiMciSend`/`GuiMciError`, neue Einträge `mciSendString`/
`mciGetErrorString` in `gui/native.txt`), nie mit `wait`; Videos laufen
im Fenster des Geräts. `MEDIA Datei` spielt gleich.

**Testvideo**: `tools/mkavi.py` erzeugt beim Bauen `AVITEST.AVI`
(nur auf der Platte, `\DEMO`): 160×120, 8 Bit, 15 Bilder/s, 6 s,
springendes Quadrat über einem Verlauf und ein Sekundenbalken, MS Video
1 mit allen Blockarten (oder `--rle` RLE8), Ton 11.025 Hz 8 Bit mit 440/
660/880 Hz je 2 s. Mit ffmpeg dekodiert punktgleich (Bilder 0, 40, 89,
beide Formate).

**Prüfung**: `MMTEST AVI` (30 Fälle: Öffnen, Fähigkeiten, Länge in
Bildern und ms, `play … wait`, Fenster, seek/step, put/where, notify,
pause/resume/stop, setaudio, close) und `MMTEST P Datei` (nur abspielen).
- QEMU (SB16, Mitschnitt): 0 Fehler; Ton 440/660 Hz passend zu den
  Bildern; 16 Farben (Farben auf die 16 gerundet) und 256 Farben (mit
  Palette des Films); fremde Dateien aus ffmpeg (MS Video 1 320×240
  16 Bit mit 22 kHz/16 Bit, RLE8 160×120) spielen richtig.
- 86Box `n386` (386DX/40, 4 MB, SB16, 16 Farben): 0 Fehler. Gemessen:
  `play … wait` über 2 s dauert 3,0 s (Anlaufen), 3 s Film auf 320×240
  vergrößert bis zur Benachrichtigung 6,3 s; unvergrößert schafft der
  386/40 in 16 Farben etwa 4 Bilder/s (der Rest wird übersprungen, der
  Ton läuft durch).
- Medienwiedergabe in QEMU: AVITEST.AVI und SOUND.WAV von der
  Befehlszeile, Öffnen-Dialog mit Dateitypen, ODE.MID meldet ohne
  MIDI-Ausgang den Fehler im Fenster.
- Win16-Testreihe (RUNALL, QEMU): unverändert, R_GDI 20 (Ringe), sonst
  0 ungeklärt.

## Stufe 4, Schritt 2: Cinepak (18.12.2026)

Dekoder `d_cvid` in `gui/avi.c` (eigener Code nach der Formatbeschreibung
in der Wiki von multimedia.cx): Bildkopf und Streifen (auch mit y1 = 0,
also relativ zum vorigen), Codebücher v4/v1 voll und teilweise (20h–27h,
auch nur Y = 8 Bit bzw. grau), Blöcke 30h/31h/32h (gemischt, mit
Überspringen, nur v1). Codebücher bleiben je Streifen über die Bilder
erhalten (8 Streifen mit eigenen Büchern, `CV_NS`; Flags Bit 0 = 0:
Streifen übernimmt die Bücher des vorigen). Ausgabe 24 Bit (Farbe
r = y + 2v, g = y − u/2 − v, b = y + 2u, schon beim Laden des Buchs
umgerechnet), 8-Bit-Filme mit Palette bzw. ohne Farbtabelle grau.

**Geprüft**: ein Python-Nachbau mit genau dem Ablauf von `d_cvid` liefert
für Filme aus ffmpeg (320×240 mit 1 und 3 Streifen, 160×120 grau) und
für `CVTEST.AVI` alle Bilder gleich wie ffmpeg (±1). `tools/mkavi.py
--cvid` erzeugt `CVTEST.AVI` (nur Platte, `\DEMO`, 191 KB): 160×120,
24 Bit, zwei Streifen (der zweite relativ), Schlüsselbilder mit vollen
Büchern und Blöcken 30h/32h, dazwischen Teilbücher 21h/23h und Blöcke
31h. `MMTEST AVI` prüft es mit (Länge, Quelle, `play … wait`, Stelle,
seek, close).
- QEMU: 0 Fehler; ffmpeg-Filme in High Color und 16 Farben sehen aus wie
  in ffmpeg.
- 86Box `n386` (386DX/40, 16 Farben): 0 Fehler; 2 s Cinepak 160×120
  brauchen 5,6 s. Cinepak lässt keine Bilder aus (jedes Bild baut auf
  dem vorigen auf), die Zeit geht fast ganz in die Ausgabe:
  `MMTEST T` misst StretchDIBits 160×120 1:1 – 187 ms mit 8 Bit, 664 ms
  mit 24 Bit (lauter verschiedene Farben). Dafür jetzt ein schneller Weg
  für 24-Bit-DIBs in 16/256 Farben (`dib_rowfast`, acht Punkte je Byte
  wie bei 8 Bit; Farbspeicher von `rgb2c` 256 -> 1024 Plätze, Ergebnis
  unverändert): vorher 9,1 s für dieselben 2 s. RUNALL unverändert (R_GDI
  20 Ringe, sonst 0 ungeklärt).

**MSVIDEO** (Video für Windows 1.1) als eingebautes Modul
`gui/msvideo.c` (Ordinalzahlen aus der Exportliste von Wine
`dlls/msvideo.dll16`, nur nachgelesen; Verhalten nach der Doku des
VfW-SDK): `VideoForWindowsVersion` (1.10), DrawDib
(`Open/Close/Begin/End/Draw/Start/Stop`, `GetPalette/SetPalette/
Realize`, `ProfileDisplay`) zeichnet unverdichtete und RLE8-DIBs über
StretchDIBits, Palette je Griff aus der Farbtabelle. Die
Dekompressoren (IC*) und MCIWnd fehlten bis 6.7 und kamen mit Stufe 7
dazu (unten). AVI läuft
über MCI avivideo mit den eigenen Dekodern. Liegt eine MSVIDEO.DLL im
Suchweg (Video für Windows installiert), geht sie vor (`gui/exports.c`
wie bei OLE 2). Prüfung `MMTEST V` (DrawDib gestreckt, Farben per
GetPixel): QEMU 0 Fehler; RUNALL unverändert.

Offen: schnellere Ausgabe (unten, für 6.7); Prüfung mit Programmen aus Windows 3.1, die
MCIAVI benutzen.

### Alias je Programm (22.12.2026)

Fund des Nutzers mit der Video-Test-CD (86Box, test-6.6): Nach einem
Video meldete die Medienwiedergabe „Der Alias wird schon benutzt.“ Die
MCI-Aliase galten bei uns für alle Programme gemeinsam; eine zweite
Medienwiedergabe (beide öffnen mit dem Alias `medienw`) bekam deshalb
MCIERR_DUPLICATE_ALIAS. Unter Windows gelten Alias und Gerätename je
Programm („in dieser Anwendung“). Jetzt ebenso: `m_open` prüft doppelte
Aliase nur im eigenen Programm, `mciGetDeviceID` (und damit
mciSendString) findet nur eigene Geräte (`gui/mci.c`). Weil `avi.c`
damals nur ein Video zur Zeit kannte (seit 26.12.2026 acht, siehe „Fremde
Videoprogramme“), bekam die zweite Medienwiedergabe bei
einem zweiten Video MCIERR_DEVICE_OPEN; MEDIA.EXE sagt dann, dass ein
anderes Programm schon eine Datei dieser Art geöffnet hat. Prüfung in
QEMU mit einem Prüflauf aus zwei Programmen (erstes öffnet `vid`, das
zweite sieht ihn nicht und bekommt beim zweiten Video DEVICE_OPEN, 0
Fehler; nicht in MMTEST übernommen, Diskette 2 ist voll); Medienwiedergabe
mit mehreren Videos nacheinander unverändert.

### Mehrere Klangdateien zugleich (31.12.2026)

WAV- und MIDI-Dateien sind seitdem je Gerät geführt (`struct mwst`, `struct
sqst` in `gui/mm.h`): mehrere dürfen offen sein, auch in verschiedenen
Programmen; es spielt eine zur Zeit. Verhalten, Meldungen und Fehlernummern
sind mit der Messreihe R_MM (`gui/demo/r_mm.c`) an Windows 3.11 mit Sound
Blaster 16 gemessen. Gewollt anders: der Sequencer rechnet nur in
Millisekunden (kein Songzeiger, kein SMPTE, kein Tempo zum Einstellen),
und waveOut nimmt auch Formate, die AT-DOS selbst umrechnet.

### Oberfläche neben einem Video (22.12.2026)

Fund des Nutzers (86Box, P3B-F mit Millennium, 1024×768 True Color):
Neben einem Video war die Oberfläche zäh, das Videofenster ließ sich
kaum schließen. Ursache: `av_tick` dekodierte beim Aufholen bis zum
fälligen Bild alles am Stück (bis zu einer Sekunde bis zum nächsten
Schlüsselbild) und zeichnete jedes Mal; die Hauptschleife bediente
dazwischen kaum Eingaben und FX-Programme. Die Medienwiedergabe stand
in 86Box nach 5,4 s Film noch auf 0:00. Jetzt dekodiert `av_tick` je
Durchlauf nur ein Bild (oder springt zum näheren Schlüsselbild) und
zeichnet, sobald das Ziel erreicht ist, sonst alle 250 ms; laufen im
selben Durchlauf Programme, kommt das Video höchstens alle 50 ms dran
(`mm_pump_b` in gui/mmsystem.c, gemessen ab dem Ende des letzten
Bildes). Prüfung: 86Box P3B-F/Millennium (`MGA.SYS` greift: 2D-Einheit
Bit 0Fh, Zeiger in Hardware), CV_TEST2 320×240: Medienwiedergabe läuft
gleichauf mit dem Film, Videofenster schließt während der Wiedergabe;
86Box n386 `MMTEST A` 0 Fehler (Cinepak 2 s in 5.380 ms, vorher 5.570);
QEMU `MMTEST A`/`V` 0 Fehler.

### Schnellere Ausgabe (6.7/5.7)

Umgesetzt 22.12.2026 auf `main` und `5.x` (Auftrag des Nutzers; 6.6 und
5.6 bleiben unberührt). Zeit je Bild für Vergrößern, Farbumrechnung und
Ausgabe, ohne Entpacken (386: 35 ms, 286: 176 ms, P3B-F: 3 ms):

| Rechner (86Box) | Film | Größe | vorher | jetzt |
|---|---|---|---|---|
| P3B-F, PII/233, Millennium, 1024×768 True Color | MS Video 1, 16 Bit | 320×240 | 154 ms | 4 ms |
| | | 640×480 | 625 ms | 17 ms |
| 386DX/40, ET4000/W32i, 640×480×256 | MS Video 1, 8 Bit | 160×120 | 504 ms | 11 ms |
| | | 320×240 | 2229 ms | 40 ms |
| | | 640×400 | 7399 ms | 86 ms |
| 386DX/40, Cirrus GD5434, 640×480×256 | derselbe | 160×120 / 320×240 / 640×400 | – | 10 / 41 / 88 ms |
| 286/25 (SCAT), 640×480×16, Zweig `5.x` | derselbe | 160×120 | 2300 ms | 109 ms |
| | | 320×240 | 10,4 s | 275 ms |
| | | 640×400 | 34,6 s | 609 ms |

Vorher ging jedes Bild über StretchDIBits: Bitmap anlegen, füllen,
Punkt für Punkt strecken, kopieren.

1. **Ohne Umweg in den Grafikspeicher** (`gui/gdi.c` `gdi_video`,
   `vid_out`): Zeile für Zeile umrechnen, strecken (nächster Punkt, wie
   bisher) und schreiben, in 16 Farben gleich in die vier Ebenen. Die
   Zeilenroutinen stehen in `gui/gcrt.asm` (`vr_map`, `vr_24`, `vr_sc`,
   `vr_pl`, 286-Code; `vr_pl` setzt zwei Punkte je Schritt über Tabellen
   um). Ab 256 Farben wird das Schattenbild weiter mitgeführt.
   Filme ohne Palette entpackt `gui/avi.c` gleich in Punktwerte des
   Bildschirms (Cinepak-Bücher und MS-Video-1-Farben je einmal
   umgerechnet statt je Punkt). Andere Ziele (Drucker, Speicher-DCs mit
   einer Ebene) nehmen den alten Weg. StretchDIBits 1:1 mit SRCCOPY und
   ungepackten Bits geht denselben Weg (`vid_dib`), davon haben auch
   DrawDib (MSVIDEO) und andere Programme etwas.
2. **Die Karte arbeiten lassen**: Beim Vergrößern sind viele Zeilen
   gleich. Die GUI schreibt nur die verschiedenen, die Karte verdoppelt
   den Rest (`DDI_ROWS`, `docs/DDI.md`, Grafik-DDI 1.1): `MGA.SYS`,
   `W32.SYS`, `CIRRUS.SYS`. Auf dem 386DX/40 spart das bei 640×400 noch
   einmal 40 % (145 -> 86 ms).
   Mehr geben die Karten nach heutigem Stand nicht her: Für ET4000/W32
   und GD5434 ist kein nutzbarer Skalierer mit Farbumrechnung belegt. Die
   Millennium hat einen: Laut Datenblatt (MGA-2064W, 5.5.8) rechnet sie
   YUV in RGB um und vergrößert waagrecht (ILOAD_SCALE, ILOAD_FILTER),
   die 2164W glättet dabei zusätzlich. Auf einer echten Karte ist das
   nicht geprüft, und 86Box lässt die Glättung auch bei der 2064W zu,
   wo sie reserviert ist. Bei 17 ms je Vollbild brächte er kaum noch etwas. S3 Trio3D/2X
   und ViRGE: `DDI_ROWS` über `S3VIRGE.SYS` (23.12.2026).

Auf dem 286 bremst jetzt das Rechnen, nicht mehr die Karte: 160×120
schafft rund 3–4 Bilder/s (vorher 0,4), davon ist Entpacken der größere Teil.

Lehren: `pal_realize` lief bei jedem Bild durch, auch ohne Wirkung –
`gui/pal.c` merkt sich das jetzt (`pal_touch` macht es ungültig). Die
Millennium darf beim Verdoppeln nicht je Zeile warten (20 -> 85 ms),
nur auf Platz in der Warteschlange. Zeilen im Bildspeicher über die
VGA-Latches zu verdoppeln brachte in 16 Farben nichts.

**Prüfung**: Bilder alt/neu in QEMU punktgleich (16, 256 Farben, High
und True Color; Standbilder in drei Größen), RUNALL mit 16 und 256 Farben
(13 Protokolle) unverändert, `MMTEST AVI`, `V` und `T` 0 Fehler; 86Box:
P3B-F mit Millennium, 386DX/40 mit ET4000/W32i und Cirrus GD5434 (beide
Bilder gleich), 286/25 mit VGA.

## Stufe 5: MIDI-Eingang (6.8, 26.12.2026)

Entscheidung des Nutzers (26.12.2026): in die 6.8.

> **Mit echtem MIDI nicht getestet.** Kein Keyboard und kein anderes
> MIDI-Gerät hing je an diesem Eingang. Geprüft ist er nur in 86Box, dort
> mit MIDI-Daten, die eine Testfassung des Emulators aus einer Datei in
> den MIDI-Eingang der Karte gibt.

- **Treiber** (Ton-DDI 1.1, `AR_MIDIIN`/`AR_MIDIREAD`): Ring von 512
  Bytes, gefüllt aus dem Interrupt der Karte. Sound Blaster 16 meldet die
  MPU-401 über Mixer 82h Bit 2, ESS1688 legt sie auf den Ton-IRQ (Register
  40h), die GUS meldet ihre 6850 im IRQ-Status. Karten ohne gemeinsamen
  Interrupt nehmen `/P:n` (eigener IRQ der MPU-401). Ohne beides liest der
  Treiber nur, wenn die Oberfläche fragt (alle 10 ms) – bei dichtem
  Datenstrom gehen dann Bytes verloren, denn die MPU-401 puffert kaum.
- **Kernel**: `AUD_MIDIINOPEN`, `AUD_MIDIREAD`, `AUD_MIDIINCLOSE`, ein
  Programm zur Zeit; `AUDCAP_MIDIIN` nennt Karten mit Eingang.
- **MMSYSTEM** (`gui/midiin.c`): alle `midiIn*` mit Fenster-, Task- und
  Funktionsrückruf, Zeit in ms seit `midiInStart`, laufender Status (wird
  ausgeschrieben), Echtzeitbytes auch mitten in einer Nachricht,
  System-Exklusiv über die Puffer von `midiInAddBuffer`, `MIM_ERROR` und
  `MIM_LONGERROR` bei Bruchstücken. Hat ein Programm keinen Puffer frei,
  fällt System-Exklusiv weg wie unter Windows.
- Win32-Programme haben keinen MIDI-Eingang (Win32 ist in der 6.8
  abgeschlossen).

Prüfprogramm `MMTEST I` (schreibt jede Nachricht in `MMTEST.TXT`).
86Box 386DX/40 mit 4 MB: Sound Blaster 16, ESS1688, Gravis Ultrasound und
Windows Sound System mit eigener MPU-401 (`/P:5`, `/P:9` und ganz ohne
Interrupt) liefern die Daten aus `tests/midi/midiin.txt` Byte für Byte
richtig, auch neben einem laufenden Klang. PAS16 nicht geprüft. QEMU kennt
keine MPU-401.

Nebenbei gefunden: `timeGetTime` lief nach rund 11 Minuten über
(16-Bit-Zähler mal 10), ein laufendes MIDI-Stück brach dann ab. Jetzt
zählt eine 32-Bit-Uhr, die auch der Tonthread gefahrlos lesen darf.

## Stufe 6: MIDI-Mapper (6.8, 26.12.2026)

Wunsch des Nutzers (26.12.2026). Bisher nahm der Mapper (Gerät −1, auch
der MCI-Sequenzer) einfach das erste vorhandene Gerät; so bleibt es,
solange nichts eingestellt ist („(automatisch)“).

- **Bedienung**: `CTLMIDI.EXE` (Systemsteuerung, „MIDI-Mapper“, Diskette
  7), Aufteilung wie Windows 3.1: *Einstellungen* (je Quellkanal Gerät,
  Zielkanal, Klangtabelle), *Klangtabellen* (Klang 0–127 → Klang,
  Lautstärke in %, Tastentabelle), *Tastentabellen* (Note → Note). Die
  gewählte Einstellung gilt ab dem nächsten Öffnen eines MIDI-Geräts.
- **Mitgeliefert** (legt CTLMIDI beim ersten Aufruf an): Nur Anschluß, Nur
  FM-Synthese, Erweitert (Kanal 1–10 an den Anschluß), Basis (13–16 an FM,
  Schlagzeug von 16 auf 10), Beide, MT-32 (General MIDI auf die Klänge des
  Roland MT-32, eigene Zuordnung; Kanal 1 geht an 9, weil der MT-32 erst
  ab Kanal 2 hört).
- **Datei**: `MIDIMAP.INI` im Windows-Verzeichnis, Text, Aufbau im Kopf von
  `gui/midimap.c`. Die `MIDIMAP.CFG` von Windows wird nicht gelesen (nicht
  dokumentiertes Format).
- **Umsetzung**: `gui/midimap.c` liest die Datei beim Öffnen in fertige
  Tabellen (rund 5 KB, nur solange der Mapper offen ist), `map_msg` in
  `gui/mmmidi.c` setzt um und bedient Anschluß und FM gleichzeitig. Je
  Einstellung höchstens 8 Klang- und 8 Tastentabellen, Datei bis 24 KB. Fehlt
  das eingestellte Gerät, gilt „(automatisch)“.

Prüfprogramm `MMTEST M`. In 86Box (SB16) die Bytes am MIDI-Ausgang
mitgeschrieben: Kanal, Klang, Lautstärke und Taste stimmen, stumme Kanäle
bleiben stumm; die FM-Kanäle im Mitschnitt von QEMU (`-device adlib`).
Mit einem echten MIDI-Gerät oder MT-32 nicht getestet.

## Stufe 7: Dekompressoren und MCIWnd (6.8, 26.12.2026)

Wunsch des Nutzers (26.12.2026). Fremde Programme bekommen über MSVIDEO
jetzt dieselben Dekoder wie unsere Medienwiedergabe.

- **Dekoder**: aus `gui/avi.c` nach `gui/vdec.c` herausgezogen (RLE8, MS
  Video 1 mit 8 und 16 Bit, Cinepak), ein Satz für MCI avivideo und IC*.
- **IC***: `ICLocate`, `ICOpen`, `ICOpenFunction`, `ICInfo`, `ICInstall`,
  `ICSendMessage`, `ICDecompress`, `ICDraw…`; Ausgabe als DIB mit 8, 16, 24
  oder 32 Bit. Eigene Kennungen `mrle`, `msvc`, `cvid`. Danach fremde
  Treiber: `VIDC.xxxx=` aus `[drivers]` der SYSTEM.INI. **Verdichten** geht
  nur mit einem fremden Treiber, eigene Kompressoren gibt es nicht.
- **DrawDib** zeichnet verdichtete Bilder (sucht sich den Dekoder selbst).
- **Installierbare Treiber** (`gui/idrv.c`, USER/WINMM): `OpenDriver`,
  `SendDriverMessage`, `CloseDriver`, `GetDriverModuleHandle`,
  `GetNextDriver`, `GetDriverInfo` waren vorher Stummel; DRV_LOAD bis
  DRV_FREE in der Reihenfolge von Windows, die DLL geht mit dem letzten
  Griff wieder.
- **MCIWnd** (`gui/mciwnd.c`): Fenster mit Bild, Wiedergabe/Pause,
  Aufnahme, Menü und Schieber, `MCIWndCreate` und alle
  `MCIWNDM_*`-Nachrichten samt Benachrichtigungen an das Elternfenster.
  Aussehen eigen. Dazu `GetOpenFileNamePreview`/`GetSaveFileNamePreview`
  (ohne Vorschaubild, wie der normale Dialog).

Alles in `WIN16.DLL` außer `vdec.c`, das die GUI selbst braucht.

Prüfprogramm `VFWTEST` (`gui/demo/vfwtest.c`, `\DEMO`): ohne Parameter die
Aufrufe, `D DATEI BIT` schreibt jedes zehnte Bild heraus,
`tests/video/vergleich.py` vergleicht mit ffmpeg: RLE8, Video 1 (8 und 16
Bit) und Cinepak ohne einen abweichenden Bildpunkt, bei 16, 24 und 32 Bit
Ausgabe. MCIWnd in QEMU mit der Maus bedient (4 Bit), DrawDib in 8 und 16 Bit
angesehen, RUNALL ohne neue Abweichung. In 86Box (386DX/40, 4 MB) läuft die
Prüfung ohne Fehler. Fremde Programme: nächster Abschnitt.

### Fremde Videoprogramme (26.12.2026, nur 6.8)

Rund 20 freie Win16-Programme aus den Shareware-Archiven (CICA und Simtel
bei FUNET und SUNET, dazu Microsofts frei verteilte Laufzeit von Video für
Windows 1.1) in QEMU bedient (640×480, 256 Farben), nur zum Testen und
nicht im Repository.

| Programm | Ergebnis |
|---|---|
| Setup von Video für Windows 1.1 | läuft durch |
| QuickTime 2.1.2 | Setup läuft durch, der Movie Player spielt den Beispielfilm |
| TZ-Video Master (VIDCOMP) | öffnet und spielt mehrere Filme; sein INSTALL.EXE stürzt ab (offen) |
| AVI Constructor 1.7 | holt Bilder aus einem Film und schreibt einen neuen |
| Video Launch Pad 3.0 | Setup und Wiedergabe im Fenster |
| VidLoop Lite 1.3 | Setup und Wiedergabe |
| MooseCap, JVidCapt | starten, ohne Aufnahmekarte ohne Bild |
| ScrAVI 5, Animate 1.10, VuePrint 5.1, CU-SeeMe, MCIShow 3.0 | starten, Oberfläche richtig; keinen Film damit abgespielt |
| Microsoft Media Player 3.15 | startet, öffnet aber keine Datei (offen) |
| Movie Credits 1.2 | Schutzverletzung in der Laufzeit von Visual Basic 3 (offen) |
| FreeVue | „Invalid module specified for window“ aus ObjectWindows (offen) |
| VMPEG 1.7 | Grenze: 32-Bit-Erweiterung Win386 von Watcom braucht DPMI für 32-Bit-Code in Win16-Programmen |

Behoben:

- `WinExec` und Verwandte melden ein gestartetes Programm ohne eigenes
  Modul als `HI_NONE` (7FF1h) statt 33: das Setup von Video für Windows
  wartete sonst ewig mit `GetModuleUsage(33)`.
- Fenstertexte ab 255 Zeichen liegen in einem eigenen Segment
  (`w_settext` in `gui/user2.c`), vorher abgeschnitten (Lizenztexte).
- Mehrere Filme zugleich, je Gerät ein Eintrag (`NAV` 8 in `gui/avi.c`,
  `NMCI` 8 in `gui/mci.c`). Wave und MIDI bleiben je einmal offen.
- SYSTEM.INI `[mci]` nennt auch WaveAudio und Sequencer, WIN.INI
  `[mci extensions]` wav, mid, rmi; Nachrichten unter 0800h
  (`DRV_QUERYCONFIGURE`) an ein offenes Gerät geben 0.
- Fehlt einem Programm beim Laden eine DLL oder ruft es eine Funktion, die
  es nicht gibt, sagt das jetzt ein Fenster mit dem Namen der Datei.
- `FreeResource` gibt kleine Ressourcen erst nach den nächsten vier frei:
  QuickTime benutzt eine Dialogvorlage danach noch.
- `IN`/`OUT` auf beliebige Ports in Win16-Programmen: FFh bzw. ohne
  Wirkung statt Absturz (`gui/w16gp.c`). QuickTime sucht so nach
  Grafikchips.
- `GetModuleHandle("TIMER")` liefert MMSYSTEM (Windows lädt TIMER.DRV
  immer mit). QuickTime schaltet ohne ihn seinen Zeitgeber ab und zeigt
  kein Bild.
- Die Aufnahmefunktionen von MSVIDEO (`video*`) melden „kein Gerät“;
  vorher endete das Programm beim Aufruf.
- Kombinationsfeld: nach der mit der Maus geöffneten Klappliste kommt
  `WM_LBUTTONUP`, sonst hielten Delphi-Programme die Maus fest.

Danach RUNALL (16 Farben) ohne ungeklärte Abweichung, VFWTEST und MMTEST
(`AVI`, `V`) 0 Fehler, zwei Filme mit eigener Medienwiedergabe
nebeneinander. Nicht in 86Box wiederholt (kein Hardwarezugriff geändert).

## Stufe 8: Klangbank (6.8, 26.12.2026)

Wunsch des Nutzers (26.12.2026): die SoundFont-Bank einer AWE32/AWE64 in
der Oberfläche laden statt nur mit `AWELOAD`.

- **Bedienung**: Systemsteuerung, „Klang“, Knopf „Klangbank…“ (nur mit
  AWE anwählbar) startet `CTLAWE.EXE` (Diskette 7). Das Fenster zeigt
  Speicher der Karte und geladene Bank, listet `\DOS\SYSTEM\SFBANK`
  (`.SBK`, `.SF2`), nennt Name, Format und Speicherbedarf der gewählten
  Datei; Laden mit Fortschritt (Esc oder Leertaste bricht ab), Durchsuchen,
  Entfernen. Bänke liegen AT-DOS nicht bei (z. B. von den Creative-Disketten).
- **Dauer**: Die Bank bleibt bis zum Neustart. Für jeden Start gehört
  `AWELOAD` in die `AUTOEXEC.CMD` (steht auch in der Hilfe).
- **Umsetzung**: Lesen, Umrechnen und Laden stehen in `apps/awebank.c`,
  gemeinsam mit `AWELOAD`. Eine unbrauchbare oder zu große Bank wird vor dem
  ersten Schreibzugriff abgelehnt, die alte bleibt geladen. Bricht das Laden
  später ab, ist danach keine Bank geladen.
- **Treiber**: zwei neue Aufträge in `drivers/awe.h` (seit 6.9 `awesyn.h`), `AWE_STATUS` (Speicher,
  Zahl der Klänge und Zonen, Name) und `AWE_NAME`; ältere Aufträge unverändert.
- **Grenze**: Karten ohne RAM spielen nur die Klänge aus dem ROM der Karte; das Fenster
  sagt es beim Laden.

Geprüft in 86Box (386DX/40 mit 4 und 8 MB, AWE32 mit 0, 512 und 2.048 KB)
mit freien Bänken (SoundFont 1 und 2, nicht im Repository): Laden, Abbrechen,
Durchsuchen, Entfernen, zu große und beschädigte Dateien; `ODE.MID` klingt nach
dem Laden im Fenster wie nach `AWELOAD`. In QEMU ohne AWE: Knopf grau, das
Fenster meldet die fehlende Karte.

## Lautstärke merken (6.9, 30.12.2026)

Wunsch des Nutzers. Bis dahin standen die Regler nur in der Karte, nach dem
Neustart galt wieder die Vorgabe des Treibers.

- Ablage: `X:\DOS\SYSTEM\MIXER.INI` (X = Startlaufwerk), eine Zeile je
  Regler (`MASTER=80`), nur für Regler, die schon einmal gestellt wurden.
  Die Datei darf fehlen oder gelöscht werden, dann gilt die Vorgabe.
- Es schreiben `MIXER Regler Wert` und die Systemsteuerung („Klang“, mit OK,
  nur bewegte Regler) über `apps/mixini.c`. Wer die Lautstärke nur für sich
  ändert (Win16-Programme über `waveOutSetVolume`), schreibt nichts.
- Es stellt der Kernel (`kernel/audio.c`): `aud_mixboot` liest die Datei beim
  Start, wenn die Laufwerke da sind, `aud_mixset` stellt die Regler. Letzteres
  auch, wenn ein Tontreiber erst im Betrieb geladen wird (DEVLOAD, NEWHW,
  SETUP /HW), und nach dem Schlaf (APM). Dann gilt der zuletzt gestellte Wert.
  Kein Programm muss dafür laufen, auch nicht die Oberfläche.
- Format und Leseroutine gemeinsam in `include/mixini.h`. Die Werte gehören
  zum Rechner, nicht zur Karte; Regler, die eine Karte nicht hat, bleiben
  wirkungslos. Der Wert steht so in der Datei, wie er eingestellt wurde, auch
  wenn die Karte gröber rastet (40 -> 39 %).

Geprüft: 86Box P3B-F mit AWE32 (`SB16.SYS`) und AWE64D: gestellt, neu
gestartet, ohne Oberfläche gleiche Werte; Treiber entladen und wieder geladen;
Schlaf und Aufwachen. QEMU (SB16): Start ohne Tontreiber, danach DEVLOAD;
Systemsteuerung OK und Abbrechen, Regler anderer Zeilen bleiben.
