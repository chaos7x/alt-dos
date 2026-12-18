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
| 3 | CD-Audio: Audiobefehle ATAPI/SCSI (`DRV_CDAUDIO`), FAPI `DosCdAudio`, MCI `cdaudio`, `CDPLAY.EXE`, MSCDEX-Audio in der DOS-Box, CD-Spieler `CDSPIEL.EXE` | erledigt (17.12.2026) |
| 4 | Video für Windows: MSVIDEO (DrawDib, IC* mit eigenen Decodern), MCI `avivideo`, eigene Medienwiedergabe | offen |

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
| Standard | SystemDefault | GLOCKE.WAV |
| Hinweis | SystemExclamation | HINWEIS.WAV |
| Kritischer Abbruch | SystemHand | STOPP.WAV |
| Frage | SystemQuestion | FRAGE.WAV |
| Sternchen | SystemAsterisk | STERN.WAV |
| Oberfläche starten | SystemStart | ATSTART.WAV |
| Oberfläche beenden | SystemExit | ATENDE.WAV |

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
Ereignissen, Test spielt FRAGE.WAV, Zuordnung GLOCKE.WAV → Frage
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

**Klangrecorder** `KLANGREC.EXE` (`apps/task_klangrec.c`, FX-Programm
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
1,5 s, angehängt 21.824, `MMREC.WAV` mit 11025 Hz). KLANGREC: Aufnahme,
Wiedergabe direkt danach, Speichern (`AUFN.WAV` 48.576 Byte, gültiger
Kopf), Öffnen von `FRAGE.WAV` mit Hüllkurve. Der Eingang von 86Box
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

**CDPLAY.EXE** (`apps/task_cdplay.c`, Diskette 5 bzw. `\DOS`):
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

**CD-Spieler** `CDSPIEL.EXE` (`apps/task_cdspiel.c`, FX-Programm der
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
verweist auf CD-Spieler/Medienwiedergabe. Nachgestellt und geprüft in
86Box `n386` mit ZIP 250 an SCSI-ID 2 und der Test-CD an ID 3.

Offen: Prüfung am ATAPI-CD in 86Box (dort fand IDE.SYS am `ide_isa`
das Laufwerk nicht – noch nicht untersucht).
