<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# ReelMagic (MPEG-Karte) in der DOS-Box (6.8, 27.12.2026)

Wunsch des Nutzers: „Return to Zork“ in der Fassung für die MPEG-Karte
ReelMagic von Sigma Designs („rmdev.sys not installed“), „evtl. als
Zusatz-Paket“; auf 386 und 486 muss es nicht flüssig laufen. Die normale
CD-Fassung läuft ohne das Paket.

Auf der Setup-CD bietet SETUP das Paket unter den Zusatz-Programmen an
(`docs/FUNKTIONEN.md` „Zusatz-Programme auf der Setup-CD“).

**Stand:** umgesetzt als Zusatzpaket `rmagic/`, geprüft mit selbst erzeugten
Filmen und seit dem 27.12.2026 mit der ReelMagic-CD von „Return to Zork“
(Abschnitt „Return to Zork“).

## Aufbau

Ein Stub allein genügt nicht: Die Spiele legen ihr VGA-Bild als Schicht über
den Film, auch Standbilder sind MPEG. Nötig sind Dekoder, Mischbild und Ton.

| Teil | Wo | Aufgabe |
|---|---|---|
| `FMPDRV.EXE` | DOS-Box (TSR) | ersetzt `RMDEV.SYS` (INT 2Fh, AX = 98xxh) und den `FMPDRV.EXE` von Sigma (Vektor ab 80h, Kennung „FMPDriver“); reicht jeden Aufruf als Block über Port 9800h weiter, ruft das Spiel zurück |
| `VRMAGIC.SYS` | Box-Modul (`DH_VDDREG`) | führt die Tabelle der Filme, beantwortet alle Fragen sofort, startet beim ersten Öffnen den Spieler. Eine Box zur Zeit |
| `RMAGIC.EXE` | FX-Programm, drei Threads | Haupt (Steuern, Dekodieren, Zeichnen), Leser, Ton; liegt neben `FMPDRV.EXE` |
| `RMAGIC.BIN` | flacher 32-Bit-Code im Win32s-Fenster (`SEG_W32WIN`) | MPEG-1-Dekoder (Bild, Ton MP2) und Mischer |
| `RMTEST.COM` | DOS-Box | Prüfprogramm: Film mit VGA-Rahmen darüber |

Schnittstellen zwischen den Teilen: `rmagic/rmagic.h`, `rmagic/rmdec.h`.

**Kernel** (zwei neue `FAPI_VIOWIN`-Aufträge, neutral, `include/fapi_abi.h`):

- `VW_OVER` stellt die Sitzung des Rufers als *Mischbild* vor eine DOS-Box.
  Die Box rechnet hinten auf ihrem Schatten weiter und behält Tasten, Maus
  und Ton; der Ton des Mischbilds geht vor (`aud_pick`). Alt+Esc behandelt
  beide als eine Sitzung. Wechselt die Box den Modus oder endet der Spieler,
  steht sie wieder allein vorn.
- `VW_GFX` liest den Schatten der Box (Ebenen, Register, Palette bzw. die
  Sicht der CPU).

Der Kernel wuchs damit über 7C000h; der Vorladebereich beginnt jetzt bei
79000h (`PRE_HI`).

**Dekoder:** auf Grundlage von PL_MPEG (Dominic Szablewski, MIT), gekürzt und
rund doppelt so schnell gemacht. Bild Bit für Bit wie das Original, Ton in
Festkomma höchstens zwei von 32.768 Stufen daneben. Es gibt **keinen
Gleitkommabefehl**, ein 387 ist also nicht nötig. Die Spielfilme haben einen
verschleierten `f_code`; der Schlüssel (Vorgabe 40044041h, Aufruf setzt ihn)
wird beim Öffnen probiert.

Kommt der Rechner nicht nach, bleibt der Ton im Takt und Bilder fallen aus
(erst B-, dann P-Bilder bis zum nächsten I-Bild).

## Last

Gemessen vor dem Bau mit einem Messprogramm in der DOS-Box, 86Box P3B-F,
MPEG-1 352×240, 29,97 Bilder/s, Ton 224 kbit/s, Dekodieren samt Farbe in
Software auf 320×200:

| Bitrate | Pentium II/233 | Pentium II/400 |
|---|---|---|
| 1.150 kbit/s | 86 % | 52 % |
| 2.500 kbit/s | 115 % | 69 % |

Der fertige Spieler zeigte auf dem P2/233 beide Testfilme mit rund 30
Bildern/s. Die Farbumrechnung der Matrox (`ILOAD_SCALE` + `BUYUV`) könnte
gut 20 Prozentpunkte sparen; nicht umgesetzt.

## Bauen und Einrichten

    ./build.sh && rmagic/build.sh      # RMFILM=film.mpg legt TEST.MPG dazu

ergibt `build/atdos-rmagic-X.Y.img` (Diskette) und `.zip`; die CI legt beide
ins Release `latest-6.x`. In AT-DOS `INSTALL` aufrufen: kopiert nach `\RMAGIC`
und `\DOS\SYSTEM`, trägt `DEVICE=VRMAGIC.SYS` ein (einmal, Sicherung
`CONFIG.RM`). Nach dem Neustart in der Box vor dem Spiel `\RMAGIC\FMPDRV`
aufrufen. Das Paket ist nicht auf den Setup-Disketten und steht deshalb auch
nicht in `tools/treiber.def`; einen Rückport nach 5.x gibt es nicht (386,
V86-Box, Win32s-Fenster).

## Return to Zork

Geprüft mit der CD des Nutzers (nur zum Testen, nichts davon im Repository)
in 86Box P3B-F (Pentium II/233, Trio3D/2X, AWE32) und QEMU: Installation von
der CD, Vorspann (104 s) in Echtzeit mit 25–30 Bildern/s, Namen und Menüs als
VGA über dem Film, Maus, Filme mit Zwischenspielen, Beenden, zweiter Start.
Der mitgeschnittene Ton deckt sich mit dem dekodierten Original (gleicher
Versatz über die ganze Länge, keine Lücken, Pegel wie bei `PLAY`). Durchgespielt
ist das Spiel nicht, nur der Anfang bis hinter den Leuchtturm.

- Einrichten: Paket installieren, neu starten, in der Box `\RMAGIC\FMPDRV`
  aufrufen, **dann erst** das `INSTALL` der CD (es sucht die Karte und
  bietet sonst seinen eigenen Treiber 1.11 an – mit N ablehnen). Zum Spielen
  eine Stapeldatei mit `FMPDRV` und dem Programm. F1 öffnet im Spiel das
  Menü, darin „C:>“ zum Beenden.
- Auch die Standbilder des Spiels sind kurze MPEG-Filme, der kürzeste mit
  zwei Bildern.

Mit der CD gefunden und behoben:

- **Filme standen oder ruckelten:** Das Spiel fragt die Karte ohne Pause ab.
  Der Scheduler ging bei gleicher Priorität reihum ab dem zuletzt
  Gelaufenen, jeder kurz geweckte Thread verschob den Anfang, und die Box kam
  immer wieder vor dem Spieler dran. Jetzt gewinnt, wer am längsten wartet;
  dazu gibt eine Box, die fast nur im Monitor steckt, ihre Scheibe pünktlich
  ab (`box_due`, `docs/FAPI-IPC.md`). Im Paket: der Spieler läuft eine Stufe
  über normal, wird während eines Films alle 10 ms über einen Zeitgeber
  geweckt und hält höchstens 80 ms am Stück durch (`breathe`); die vierte
  Zustandsfrage in einem Takt lässt die Box 10 ms schlafen (`idle`).
- **Schwarzer Hintergrund am Leuchtturm:** Nach `plm_buffer_signal_end`
  passte die gemerkte Gesamtlänge nicht mehr, sobald gelesene Bytes
  verworfen waren. Der Strom galt nie als zu Ende: Reine Videoströme
  verloren ihr letztes Bild, solche mit zwei Bildern zeigten gar nichts
  (Fehler auch im Original von PL_MPEG).

## Prüfung

- QEMU: Film mit Pause, Schleife und Ende; VGA-Rahmen in Modus 13h, Mode X
  und 640×480; verschleierte Filme; reiner Videostrom; Standbild; Alt+Esc;
  langsamer Rechner (`-icount`); INSTALL zweimal hintereinander und mit
  falschem Laufwerk; danach die Zork-Demo.
- 86Box P3B-F (Pentium II/233, Trio3D/2X, AWE32 und ohne Soundkarte): dieselben Filme mit
  1.150 und 2.500 kbit/s in Echtzeit, Ton durchgehend, danach die Zork-Demo
  von CD.
- 386 und 486 sind nicht geprüft (dort nur zum Ausprobieren).
- **86Box vor dem 27.12.2026** hatte im dynamischen Übersetzer einen Fehler:
  x87-Befehle mit Speicheroperand am Blockanfang nahmen eine veraltete
  Adresse (behoben in 5c7404ce). Eine frühere Gleitkomma-Fassung des
  Dekoders fiel dort mit #PF aus, die jetzige läuft auch auf dem alten Stand.

## Herkunft

- `rmagic/pl_mpeg.h`: PL_MPEG, Dominic Szablewski, MIT, stark geändert.
- Schnittstelle der Karte nachgelesen in `RMDOS_API.md`, `NOTES_MPEG.md` und
  der Quelle von dosboxrm (Jon Dennis, github.com/jrdennisoss/dosboxrm,
  GPL-2.0-or-later); Code neu geschrieben.
