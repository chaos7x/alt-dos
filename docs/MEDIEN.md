# Medien-Bibliothek, Video und Player (6.10)

Begonnen am 31.12.2026. Vorgaben und Reihenfolge stehen in `docs/FAHRPLAN.md`
„6.10: Video“, der Ton-Unterbau in `docs/CODEC.md`. Dieses Dokument beschreibt,
wie die Teile zusammenhängen, was fertig ist und wie geprüft wird.

## Stand

| Teil | Dateien | Stand |
|---|---|---|
| Schnittstelle für Bild, Spuren, Zeiten | `codec/codec.h` 1.3, `codec/reader.h` 1.1 | fertig |
| Dateileser MPEG-1 | `codec/rd/mpeg.c` → `MPEG.RDR` | fertig, QEMU |
| Bilddekoder MPEG-1 | `codec/mpeg1/` → `MPEG1.COD` | fertig, QEMU |
| Bibliothek für Programme | `apps/medlib.c` | fertig, QEMU; PLAY und Medienwiedergabe nutzen sie für den Ton |
| Bildausgabe in der Oberfläche | `gui/gvideo.c`, `apps/guivid.c` (`GuiVideo…`) | fertig, QEMU (16, 256, High und True Color) |
| Filmplayer | `apps/task_player.c` → `PLAYER.EXE` | fertig, QEMU |
| DivX 3, AC-3 | `codec/av/` | offen |
| Vorschaubilder im Datei-Manager | | offen |

`MPEG.RDR` und `MPEG1.COD` sind angemeldet und liegen auf Diskette 8. Zu sehen
ist ein Film im Filmplayer; PLAY und die Medienwiedergabe spielen von einer
`.MPG` nur den Ton.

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

`MPEG1.COD` nimmt Bilder bis 720×576 und belegt dafür höchstens 2,4 MB, bei
352×288 etwa 1 MB. Der Bildkern ist pl_mpeg (Dominic Szablewski, MIT) in der
Festkomma-Fassung aus `rmagic/pl_mpeg.h`; beide Programme nutzen dieselbe Datei.
Ohne B-Bilder zeigt er jedes Bild sofort, sonst mit dem Verzug, den das Format
verlangt.

### Bibliothek (`apps/medlib.h`)

Je Film eine `struct md`, die das Programm anlegt; mehrere zugleich gehen. Die
Bibliothek kennt keine Oberfläche: Sie meldet fertige Bilder über `show`. Ein
Bild liegt im Format des Bildschirms in gemeinsamen Segmenten, damit es ein
anderer Prozess ohne Kopie zeichnen kann.

    md_open  md_play  md_pause  md_seek (ms)  md_goto (Bild)  md_step (+-n)
    md_poll  md_ms    md_format (Bildschirm umgestellt)  md_tctext  md_tcframe

Vier Threads, solange der Film läuft:

| Thread | Arbeit |
|---|---|
| Leser | liest voraus und verteilt die Stücke auf die Spuren (Bild 128 KB, Ton 48 KB) |
| Bild | dekodiert, rechnet um, zeigt zur rechten Zeit; zwei Bilder voraus |
| Ton | dekodiert in einen Ring von 64 KB |
| Karte | schreibt den Ring in die Soundkarte (zeitkritisch) |

- **Uhr**: was die Soundkarte gespielt hat; ohne Ton oder nach dessen Ende die
  Uhr des Rechners. Ein Programm kann eine eigene einsetzen (`clock`), damit ein
  Takt von außen später dazukommen kann; gebaut ist keiner.
- **Zu langsam**: ab 60 ms Rückstand fallen B-Bilder weg, ab 1,5 s alles bis zum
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

### Filmplayer (`PLAYER.EXE`)

Menüleiste, Bild, unten eine schmale Leiste: Spielen/Pause, Stopp, ein Bild
zurück und vor, Schieber, Zeit oder Timecode (Klick auf die Zeit schaltet um),
Lautstärke. Im Vollbild ist nur der Film da; die Leiste kommt mit der Maus und
geht nach zwei Sekunden wieder. Tasten: Leertaste, Pfeile (5 Sekunden,
Lautstärke), Komma und Punkt (Einzelbild), Pos1, F11, F, Alt+Eingabe und Esc
(Vollbild), T (Timecode), W (Wiederholen), 1 bis 3 (Größe), Strg+O, Strg+G
(Gehe zu: Zeit oder Timecode). Musikdateien spielt er ebenso. Solange ein Film
läuft, startet kein Bildschirmschoner. Der Datei-Manager öffnet `.MPG`,
`.MPEG`, `.MPE` und `.M1V` damit.

Falle: Ein Mausklick auf ein Kindfenster gibt ihm den Fokus (gui/user.c), die
Tasten kommen dann nicht mehr im Hauptfenster an. Der Player gibt den Fokus
bei `WM_SETFOCUS` zurück.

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

`tests/codec/medtest.c` (bauen mit `medtest.sh`) prüft die Bibliothek in AT-DOS:
spielen, anhalten, fünf Bilder einzeln vor und zurück, springen, Ende; dasselbe
Bild muss auf jedem Weg gleich aussehen, Zeit und Timecode müssen hin und
zurück stimmen. QEMU, 16 MB, 31.12.2026: vier Filme (25 und 29,97 Bilder,
Drop-Frame ohne Ton, Video-CD) ohne Fehler und ohne ausgelassene Bilder; auf
einem künstlich langsamen Rechner fallen Bilder weg, der Ton bleibt ohne Pause.
Ton aus Film und MP3 in der Aufnahme höchstens 3 Stufen neben ffmpeg
(`aufn.py`). ACMTEST und WAVETEST wie vorher.

Filmplayer in QEMU (31.12.2026): 16, 256, High und True Color, Fenster und
Vollbild, Einzelbild, Timecode, Gehe zu, Schieber mit der Maus, MP3, zwei
Player zugleich, teilweise verdecktes Fenster, Player im Task-Manager mitten im
Film beendet (Speicher kommt zurück, der nächste spielt), Texte mit `LANG=EN`.

Noch nicht geprüft: Filme von anderen Verdichtern als ffmpeg, 86Box, Wechsel
des Bildschirmmodus bei laufendem Film.
