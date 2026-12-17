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
| 2 | Aufnahme: SB16 per DMA, Audio-FAPI, `waveIn*`, MCI `waveaudio` record/save, eigener Klangrecorder | offen |
| 3 | CD-Audio: Audiobefehle ATAPI/SCSI über DRV_IOCTL, MCI `cdaudio`, MSCDEX-Audio in der DOS-Box, CD-Spieler | offen |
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
