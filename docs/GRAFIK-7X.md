<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Grafik und Subsysteme in AT-DOS 7.x

Stand 25.12.2026 (ergänzt: Abschnitt 8); Grundlage 19.12.2026,
Entscheidung des Nutzers (Gespräch, „Dann halten wir das ganze mal
fest“). Nur Leitbild für 7.x, noch kein Code; die
16-Bit-Linie (5.x/6.x) bleibt davon unberührt. Format, Werkzeuge und
Versionsschema stehen in `docs/FAHRPLAN.md` („Nach 6.x“), die
Treiberschnittstellen in `docs/DDI.md` – hier nur, was die Grafik und
die Subsysteme darüber betrifft.

## 1. Leitbild: gleichrangige Subsysteme wie NT

Ein neutraler Kernel mit eigener nativer Schnittstelle; darüber
Subsysteme, die einander gleichgestellt sind:

| Subsystem | Format | Bemerkung |
|---|---|---|
| Win32 | PE | Hauptweg für Programme (`docs/FAHRPLAN.md`) |
| WOW | NE | Win16 als eigene Prozesse |
| AT-DOS 16 | FX 2 | FAPI-Programme aus 5.x/6.x |
| DOS-Box | MZ/COM | V86 |
| OS/2 (optional) | LX | |
| Linux/POSIX (Ziel der 7.x, Zeitpunkt offen) | ELF | eigenes Subsystem, siehe Abschnitt 4 |

Natives Format des Systems selbst bleibt ELF mit GCC/binutils/gdb, PE
nur für Win32 und den UEFI-Startlader (`docs/FAHRPLAN.md`).

**Lehre aus NT:** Dort hingen OS/2 und POSIX an CSRSS, also am
Win32-Subsystem. Bei AT-DOS darf **Win32 nicht Pflicht-Unterbau** der
anderen werden – jedes Subsystem setzt nur auf dem Kernel und dem
Anzeigedienst (Abschnitt 3) auf. Was der Kernel dafür können muss:
`docs/KERNEL-7X.md`.

## 2. GUI und Grafik nicht im Kernel

Kein win32k-Weg wie NT 4. Aufbau wie **NT 3.51**: USER und GDI laufen
in Ring 3, im Kernel liegt nur der hardwarenahe Teil der Grafik-DDI
(Miniport, `DISPLAY$`, `docs/DDI.md`).

- Stürzt ein Grafiktreiber-Teil in Ring 3 oder GDI ab, reißt das nur die
  GUI mit; sie lässt sich neu starten. Das passt zum bisherigen
  Grundsatz „GUI als eigener Prozess, bei Bedarf gestartet wie startx“
  (`docs/GUI-WIN16.md`).
- Begründung: NT 4 zog die Grafik wegen der Hardware seiner Zeit in den
  Kernel (Kosten der Prozesswechsel). Auf heutiger Hardware und unter
  QEMU sind diese Kosten gering; Stabilität geht vor. Auf dem P3B-F
  zählen sie weiterhin, deshalb Zeichenaufträge sammeln und im Stapel
  übergeben (`docs/KERNEL-7X.md`, „RAM und Prozessorlast“).

## 3. Schichten

Von unten nach oben:

1. **Kernel**: Grafik-DDI `DISPLAY$` als Miniport (Modus, Bildspeicher,
   2D-Einheit, Zeiger), Eingabe (Tastatur, Maus), Sockets.
2. **Anzeigedienst** (neutral): Fenster als Flächen, Eingabe und Fokus,
   Besitz des Bildschirms (welche Sitzung zeichnen darf). Kein Wissen
   über Win32 oder X11.
3. **Gleichrangig darauf**: Win32 USER/GDI (mit WOW für Win16), ein
   X-Server, ggf. ein POSIX-Toolkit.

Das ist die Bauregel der Win16-Schicht „Kern von USER/GDI getrennt von
der API-Schicht“ (`docs/GUI-WIN16.md`, „Regeln für die Win16-Schicht“)
weitergedacht: dieser Kern wird in 7.x zum neutralen Anzeigedienst.
Ebenso neutral ist die Konsole (`CONHOST`) als eigener Dienst für
Textprogramme aller Subsysteme (`docs/KERNEL-7X.md`, „Konsole und CMD“).

**RAM und Prozessorlast** (Dauervorgabe des Nutzers, 22.12.2026, Regeln
in `docs/KERNEL-7X.md`). Vorschlag dazu: „Fenster als Flächen“ heißt
nicht, dass jedes Fenster ein eigenes Bild im RAM hat. Vorgabe ist das
Zeichnen direkt in den sichtbaren Bereich, wie in 6.x ohne Schattenbild
(`docs/GUI-NATIV.md`); verdeckte Teile zeichnet das Programm beim
Aufdecken neu. Ein eigenes Bild bekommt ein Fenster nur, wenn es eines
braucht, etwa für Durchsichtigkeit in einem späteren Thema oder für
X-Fenster, die es verlangen.

## 4. X11

- Der X-Server ist ein gewöhnlicher Ring-3-Prozess über dem
  Anzeigedienst. **Bevorzugt eingebettet**: jedes X-Fenster ist ein
  Fenster unserer GUI (wie VcXsrv unter Windows); daneben möglich als
  Vollbild-Sitzung.
- X-Programme laufen lokal oder kommen über das Netz von Linux-Rechnern.
- **Kein Wayland**: zu eng an Linux gebunden (Weitergabe von
  Dateideskriptoren über Unix-Sockets, dmabuf/DRM) und nicht netzfähig.
- Mögliche Vorlage: X.Org bzw. der Cygwin-X-Server (MIT). Übernahme
  entscheidet der Nutzer im Einzelfall (Regel in `CLAUDE.md`, Herkunft
  je Übernahme vermerken).
- Linux-Programme direkt auf AT-DOS erst mit einem Linux/POSIX-
  Subsystem. ELF als natives Format allein reicht dafür nicht, hilft
  aber beim Portieren schlanker Toolkits (SDL, FLTK, Nano-X, Qt über
  QPA) auf den Anzeigedienst.

## 5. Win32 nativ, nicht über X11

Win32 USER/GDI zeichnen direkt über den Anzeigedienst, nicht über einen
X-Server (der Wine-Weg mit `winex11.drv` ist nicht der Hauptweg). Werden
in 7.x einzelne Wine-DLLs eingesetzt (`docs/GUI-WIN16.md` „Später:
Win32“), bekommen sie einen eigenen Wine-Treiber für unsere GUI – Vorbild
`winemac.drv` bzw. `wineandroid.drv`.

## 6. Zielplattformen 7.x

- **Proxmox/QEMU**: UEFI, VirtIO-Netz, Grafik über virtio-gpu bzw.
  bochs-display, Bild über SPICE/VNC. Ein X-Server ohne eigenen
  Bildschirm (nur für ferne Anzeige) ist denkbar.
- **„Echte“ Hardware: der P2 (ASUS P3B-F) in 86Box**: BIOS-Start ohne
  UEFI, IDE, Grafik **Matrox Millennium** (bevorzugte Karte des Nutzers,
  erste echte Grafikkarte für 7.x; der 6.x-Treiber `MGA.SYS` steht hinter
  `DISPLAY$` und ist in 86Box auf dem P3B-F mit Millennium II AGP
  geprüft) und S3 Trio3D/2X.
- Folgerung: neben dem UEFI-Startlader bleibt der **klassische
  BIOS-Start** (eigener Bootblock, wie in `docs/FAHRPLAN.md`).
- In welcher Reihenfolge die Treiber dafür kommen:
  `docs/KERNEL-7X.md` „Reihenfolge der Treiber“.

## 7. Anregungen aus Impossible OS und Impossible SDK

Entscheidung des Nutzers (21.12.2026). Impossible OS
(GPL-3.0-only) nur gelesen, kein Code übernommen; Impossible SDK
(github.com/rizonesoft/ImpossibleSDK) ist MIT und wäre übernehmbar,
Übernahme aber wie immer im Einzelfall durch den Nutzer, mit
Herkunftsvermerk. Bericht: Projektdateien
`berichte/impossible-os-vergleich-7x.md`.

- **Späterer moderner Look aus WinUI 3.** Das SDK nimmt Farben,
  Rundungen, Abstände und Kontrastwerte (hell, dunkel, hoher Kontrast)
  aus dem Quelltext von WinUI 3 (MIT) an festem Stand. Dieselbe Quelle
  können wir direkt nutzen: die Werte als Themendatei des
  Anzeigedienstes, nicht fest im Code; der Look „zwischen OS/2 PM und
  Windows 3.1“ bleibt Vorgabe, Win-11-Art nur als weiteres Thema.
- **Liste erlaubter Aufrufe mit Importprüfung.** Jede Funktion, die
  ein eigenes Programm rufen darf, steht in einer Liste; der Bau liest
  die Importe des fertigen Programms und bricht bei allem anderen ab.
  Für die eigenen Win32-Programme von 7.x (Zubehör, Systemsteuerung)
  übernehmen wir das Verfahren; Gegenstück in 6.x ist `gui/native.txt`.
- **Lehre Compositor.** Das README dort nennt einen
  Dirty-Rect-Compositor, die eigene Doku zeigt: ein einziges
  „neu zeichnen“-Merkmal, jedes Bild der ganze Bildschirm, der
  vorhandene Rechteck-Verfolger bleibt ungenutzt, kein VSync. Der
  Anzeigedienst führt deshalb von Anfang an **geänderte Bereiche je
  Fenster** und kopiert nur diese (wie die 6.x-Zeichenschicht mit
  `dlo..dhi` und `VioDirect`, `docs/GUI-NATIV.md`). Übernehmenswert
  ist nur die Messung: Bildzeit gegen das Bildintervall, Zähler für
  verspätete und verworfene Bilder.
- **Gegenmodell bestätigt.** Dort laufen Fenstermanager, Desktop und
  Compositor im Kernel (erste Task); die geplante win32k-Tabelle soll
  diese Aufrufe später umziehen. Das bestärkt Abschnitt 2.

## 8. Grafiktreiber: zwei Teile, der Treiber entscheidet

**Der Grafiktreiber legt fest, wie gezeichnet wird** (Entscheidung des
Nutzers, 25.12.2026): direkt auf die Karte oder über ein Bild im RAM. Er
meldet das dem Anzeigedienst wie seine übrigen Fähigkeiten
(`docs/DDI.md`, „Fähigkeiten statt Kartennamen“), Programme merken
nichts davon.

| Treiber | Weg | Grund |
|---|---|---|
| Matrox und andere 2D-Karten | direkt | die Karte füllt und verschiebt selbst; ein Bild im RAM müsste jedes Mal über den Bus |
| virtio-gpu | Bild im RAM | das Gerät arbeitet ohnehin mit einem Bild im RAM, das an den Host geht |

Ein Bild des ganzen Schirms kostet bei 1024×768 mit 32 Bit 3 MB, bei
1920×1080 rund 8 MB; es hat die Farbtiefe des Bildschirms (640×480 mit
256 Farben: 300 KB). Einzelne Fenster können daneben weiter ein eigenes
Bild anfordern (Abschnitt 3).

**Vorschläge aus Haiku** (25.12.2026; MIT, nur gelesen, kein Code
übernommen; Bericht: Projektdateien `berichte/haiku-ideen-7x.md`):

- Der Treiber besteht aus zwei Teilen: im Kernel nur PCI, Speicher und
  Interrupts, in Ring 3 Modus, Zeiger und 2D-Einheit als Bibliothek, die
  der Anzeigedienst lädt (dort „Accelerant“). Das bestätigt Abschnitt 2.
- Neu: **Der Kernelteil nennt seinen Ring-3-Teil selbst.** Der
  Anzeigedienst braucht so keine Liste von Karten.
- Nicht übernehmen: ein ständiges Bild des ganzen Schirms mit 32 Bit für
  jede Karte und zwei Threads je Fenster.
