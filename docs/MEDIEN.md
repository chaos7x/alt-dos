# Medien-Bibliothek, Video und Player (6.10)

Begonnen am 31.12.2026. Vorgaben und Reihenfolge stehen in `docs/FAHRPLAN.md`
„6.10: Video“, der Ton-Unterbau in `docs/CODEC.md`. Dieses Dokument beschreibt,
wie die Teile zusammenhängen, was fertig ist und wie geprüft wird.

## Stand

| Teil | Dateien | Stand |
|---|---|---|
| Schnittstelle für Bild, Spuren, Zeiten | `codec/codec.h` 1.3, `codec/reader.h` 1.1 | fertig |
| Dateileser MPEG-1 | `codec/rd/mpeg.c` → `MPEG.RDR` | fertig, unter Linux geprüft |
| Bilddekoder MPEG-1 | `codec/mpeg1/` → `MPEG1.COD` | fertig, unter Linux geprüft |
| Bibliothek für Programme | `apps/medlib.c` | offen |
| Bildausgabe in der Oberfläche, Player | | offen |
| DivX 3, AC-3 | `codec/av/` | offen |
| Vorschaubilder im Datei-Manager | | offen |

Solange die Bibliothek fehlt, sind `MPEG.RDR` und `MPEG1.COD` weder angemeldet
noch auf den Disketten.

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

Noch nicht geprüft: Filme von anderen Verdichtern als ffmpeg, AT-DOS selbst.
