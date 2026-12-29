<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Grafik und Subsysteme in AT-DOS 7.x

Stand 26.12.2026 (ergänzt: Abschnitt 9); Grundlage 19.12.2026,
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
  Ausnahme als Vorschlag: Abschnitt 9.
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
- Vorschlag dazu (27.12.2026): **ein gemeinsamer Kernelteil für alle
  PCI-/AGP-Karten** statt eines je Karte: Karte finden, Speicher und
  Register einblenden, Interrupts weiterreichen. Eigenes in Ring 0 nur,
  wo es sein muss: den Interrupt bestätigen (je Karte anders, wenige
  Zeilen), Adressen prüfen bei Karten, die selbst in den Hauptspeicher
  schreiben (virtio-gpu), Ports freigeben bei alten Karten.
- Erprobt ist die Teilung in der 6.9 mit den Matrox-Karten (Entscheidung
  des Nutzers, 28.12.2026, vorher für 6.99 vorgesehen; Aufbau und
  Messwerte `docs/DDI.md` „Zweiteilige Grafiktreiber“). Beide Linien
  benutzen dafür denselben Kartenkern `drivers/chip/mga.h`. Seit 29.12.2026
  ebenso S3 (`s3v.h`) und Cirrus (`cl.h`), in der 6.9 auch ATI Mach64
  (`m64.h`) und Tseng W32 (`w32.h`).
- **Stand 7.x (27.12.2026):** Der gemeinsame Kernelteil und der Anzeigedienst
  laufen (`docs/KERNEL7-START.md` „Grafik, Fenster und Maus“). Der Kernel hat
  keine Zeile, die nur für eine Karte da ist; der Teil je Karte ist fest im
  Dienst (`kernel7/display/cards.c`), nicht als Bibliothek nachgeladen.
- Nicht übernehmen: ein ständiges Bild des ganzen Schirms mit 32 Bit für
  jede Karte und zwei Threads je Fenster.

## 9. Oberfläche nach Art der Workplace Shell

Entscheidung des Nutzers (26.12.2026, „Ja, als Idee ins Konzept“): Die
7.x kann eine Oberfläche bekommen, die sich bedient wie die Workplace
Shell aus OS/2 2.0 und Warp. Seine Bedingungen: „Win32 Programme müssten
die auch nutzen können“ und zum Aussehen „Nur nicht so altbacken.“
Alles Weitere hier ist **Vorschlag**, noch kein Auftrag und kein Code;
Größen gerechnet, nicht gemessen.

Nachgelesen, nichts davon übernommen: IBM-Redbook GG24-3732
„Presentation Manager and Workplace Shell“ (1992, vor allem Kapitel 8),
IBM SC34-4399 „Object-Oriented Interface Design“ (Bedienregeln), der
„Workplace Shell Guide“ aus dem OS/2-Toolkit 4.5 in Auszügen und die
Projektseite von XWorkplace (GPL; nicht der Quelltext).

### Was wir von der Bedienung übernehmen

- **Alles ist ein Objekt**: Datei, Ordner, Programm, Drucker, Laufwerk.
  Jedes lässt sich öffnen, ziehen und hat ein Kontextmenü.
- **Eigenschaften statt Dialogen**: jedes Objekt hat dieselbe Art
  Eigenschaftsfenster mit Registerkarten. Änderungen gelten sofort und
  lassen sich zurücknehmen.
- **Ziehen führt aus, was man erwartet**: Dokument auf Drucker druckt,
  auf Programm öffnet, auf Ordner verschiebt. Auf Diskette, Drucker oder
  ein anderes Gerät bleibt das Original stehen. Strg kopiert, Umschalt
  verschiebt, Esc bricht ab. Ein Ziel, das nicht passt, zeigt das vor dem
  Loslassen. Alles geht auch ohne Maus über Menü und Zwischenablage.
- **Vorlagen**: ein Objekt, von dem man wie von einem Block ein neues
  abzieht. Jede Datei lässt sich zur Vorlage machen.
- **Verweise** (dort „Shadow“): dasselbe Objekt an mehreren Orten.
  Löschen entfernt nur den Verweis. Sie bekommen ein deutliches
  Zeichen am Symbol; die graue Schrift von OS/2 übersahen laut Redbook
  manche Benutzer.
- **Arbeitsbereiche**: ein Ordner, der beim Schließen seine Programme
  mitschließt und sie beim nächsten Öffnen wieder startet.
- **Leiste mit Schubladen** (seit Warp) für Häufiges.
- **Papierkorb statt Reißwolf**: OS/2 löschte sofort, erst XWorkplace
  rüstete einen Papierkorb nach.

Es gelten die Regeln aus `docs/GUI-WIN16.md`: Namen, Symbole und Bilder
sind eigene.

### Schwerpunkt: die Objekte

Gefragt, was heutigen Oberflächen fehlt, nannte der Nutzer (26.12.2026)
„Das mit den Objekten.“ Gemeint ist: Auf dem Schreibtisch liegen heute
meist nur Dateien und Verknüpfungen, und die zeigen nach dem Verschieben
des Ziels leicht ins Leere. Vorschlag, was ein Objekt deshalb können muss:

- **Auch Dinge, die keine Datei sind**: Drucker, Laufwerk, Netzfreigabe,
  laufender Druckauftrag, Suche, Gerät. Alle liegen neben Dateien,
  lassen sich ebenso ziehen und haben Menü und Eigenschaften.
- **Es zeigt seinen Zustand**: Der Drucker zeigt wartende Aufträge, das
  Programm, dass es läuft, die Freigabe, dass sie nicht erreichbar ist.
- **Es kennt seine Verweise.** Wird das Ziel über die Oberfläche oder
  den Objektdienst (auch `SHFileOperation`) verschoben oder umbenannt,
  zieht der Dienst die Verweise in seinem Index sofort nach.
  Verschiebt ein Programm die Datei daran vorbei, hilft auf demselben
  Datenträger die Dateinummer, wo es sie gibt. Sonst zeigt der Verweis
  sichtbar an, dass sein Ziel fehlt, und bietet die Suche an, statt still
  etwas Falsches zu öffnen. Vor dem Löschen eines Ziels nennt die
  Oberfläche die Verweise darauf.
- **Mehrere Ansichten**: Ein Ordner öffnet als Symbole, Liste oder Baum,
  ein Dokument mit jedem passenden Programm. Das Objekt merkt sich seine
  Vorgabe.
- **Für alle Programme gleich**: Win32-, Win16- und FAPI32-Programme
  ziehen dieselben Objekte und bekommen dieselben Antworten.

### Aussehen: modern

„Nicht altbacken“ lesen wir so: Bedienung wie oben, Aussehen von heute.
Klare Flächen, gut lesbare Schrift, große Symbole, viel Abstand, hell und
dunkel. Das Aussehen steckt im Thema (Abschnitt 7, Werte aus WinUI 3),
nicht in der Oberfläche. Für diese Oberfläche wäre das moderne Thema die
Vorgabe und CUA die Alternative – anders als in Abschnitt 7, daher
**vor dem Bau vom Nutzer zu bestätigen**.

Modern heißt nicht teuer: runde Ecken als kleine fertige Masken, keine
Durchsichtigkeit und keine weichen Schatten im direkten Zeichenweg.
Beides nur, wo der Treiber ohnehin mit einem Bild im RAM arbeitet
(Abschnitt 8).

### Aufbau

Die Oberfläche ist ein gewöhnliches Programm über dem Anzeigedienst und
**austauschbar** wie `PROTSHELL=` bei OS/2. Auf kleinen Rechnern bleibt
der Programm-Manager.

| Teil | Aufgabe |
|---|---|
| **Objektdienst** (neutral) | kennt Objekte, Arten, Verweise und Dateizuordnung; meldet Änderungen. Kein Wissen über Win32, OS/2 oder Fenster |
| **Oberfläche** | zeigt Schreibtisch, Ordner, Leiste und Eigenschaften |
| **SHELL32, FAPI32, WOW** | übersetzen ihre Aufrufe auf den Objektdienst |

Drei Schwächen des Vorbilds, die wir nicht nachbauen:

1. **Alle Objekte liefen in einem Prozess.** Laut Redbook riss ein
   abgestürztes Objekt die ganze Shell mit, und ein langsames hielt die
   ganze Oberfläche an. Bei uns läuft fremder Code nie in der Oberfläche
   oder im Objektdienst, sondern im eigenen Prozess mit Zeitgrenze. Neue
   Objektarten sind eine Beschreibung (Symbol, Menü, Eigenschaften) plus
   ein Programm, das sie bei Bedarf startet. Gut war die Überwachung: ein
   zweiter Prozess startete die Shell nach einem Absturz neu, die übrigen
   Programme liefen weiter. Das übernehmen wir.
2. **Alles hing an einer Datei.** Programme und Verweise standen nur in
   `OS2.INI`; war sie beschädigt, war der Schreibtisch weg. Bei uns ist
   **das Dateisystem die Wahrheit**: Der Schreibtisch ist ein Ordner
   (`DESKTOP=`, `docs/SYSTEM-DATEN.md`), Programmobjekte und Verweise sind
   kleine Dateien darin. Ein Index beim Objektdienst beschleunigt nur und
   lässt sich jederzeit neu aufbauen. In der Registry stehen
   Dateizuordnung und Objektarten.
3. **Einstellungen steckten in erweiterten Attributen**, die DOS-Programme,
   manche Netzlaufwerke und andere Systeme verlieren. Symbolpositionen und
   eigene Symbole kommen bei uns in eine versteckte Datei je Ordner, die
   auf jedem Dateisystem geht. Fehlt sie oder ist sie nicht schreibbar
   (CD), gilt die Vorgabe. Geschrieben wird sie beim Schließen des
   Ordners und beim Abmelden, nicht bei jedem Ziehen.

Ein Verweis merkt sich den Pfad und, wo das Dateisystem eine hat, die
Dateinummer (NTFS, ext). So findet er sein Ziel nach dem Umbenennen
wieder; auf FAT und HPFS hilft nur der Pfad.

### Win32-Programme

Sie laufen ohne Anpassung, mit demselben Rahmen und Thema. Unsere
`SHELL32` setzt um:

| Das Programm ruft | Daraus wird |
|---|---|
| `IShellLink` (Verknüpfung) | Programmobjekt oder Verweis. Auf der Platte liegt eine echte `.LNK`-Datei, damit Programme sie wieder lesen können; die Oberfläche versteht beide Formen |
| `SHGetFolderPath`, `SHGetSpecialFolderLocation` | Ordner aus `DESKTOP=`, `DOCS=` usw. |
| `SHFileOperation` | Kopieren, Verschieben, Papierkorb des Objektdienstes, mit Zurücknehmen |
| `ShellExecute`, Dateizuordnung in der Registry | Öffnen des Objekts; Zuordnungen, die ein Setup einträgt, gelten für alle Subsysteme |
| `WM_DROPFILES`, OLE-Ziehen (`IDropTarget`, `CF_HDROP`) | das neutrale Ziehen des Anzeigedienstes, in beide Richtungen, auch zwischen Win32-, Win16- und FAPI32-Programmen |
| `Shell_NotifyIcon` | Symbol im Statusbereich der Leiste |
| `IShellFolder`, Ordner- und Dateidialoge | Sicht auf die Objekte, auch Drucker und Laufwerke |
| Programmgruppen über DDE (`PROGMAN`) | Ordner mit Programmobjekten, für alte Setups |

- **Was Win32 nicht kennt** (Vorlagen, Arbeitsbereiche, eigene
  Objektarten) erreicht ein Win32-Programm über eine kleine DLL mit
  denselben Aufrufen wie FAPI32. Es ist damit nicht schlechter gestellt.
- **Erweiterungen für den Explorer** (eigene Einträge im Kontextmenü,
  eigene Ordner) kommen spät und vielleicht nur teilweise: es sind
  COM-DLLs, die der Explorer in seinen eigenen Prozess lädt. Bei uns
  bekämen sie einen Hilfsprozess, der nach einem Hänger beendet wird.
- **Programme, die den Explorer selbst suchen** (Fenster `Progman`,
  `Shell_TrayWnd`), bekommen diese Fenster nur, soweit ein Prüfstein sie
  braucht.

### RAM und Prozessorlast

| Stelle | Kosten | Weg |
|---|---|---|
| Symbole | 48×48 mit 32 Bit 9 KB, 100 verschiedene 0,9 MB | ein Bild je Art, nicht je Datei; in der Farbtiefe des Bildschirms (256 Farben: 0,2 MB); Grenze, älteste fallen heraus |
| Objekte im Speicher | geschätzt 200 Byte, 1.000 Stück 200 KB | nur geöffnete Ordner; geschlossene kosten nichts |
| Hintergrundbild | 1024×768 mit 16 Bit 1,5 MB | Vorgabe ist eine Farbe |
| Ordner öffnen | ein Zugriff je Datei für Art und Symbol | Namen sofort zeigen, Symbole nachladen, Sichtbares zuerst |
| Änderungen auf der Platte | Nachsehen hält den Rechner wach | der Kernel meldet sie (`docs/KERNEL-7X.md`, „Verzeichnis beobachten“); das Vorbild zeigte Änderungen fremder Programme laut Redbook oft erst nach dem Neustart |
| Hilfsprozess, fremde Objektarten | je ein Prozess | starten bei Gebrauch, enden nach kurzer Ruhe |

### Reihenfolge und offene Fragen

**Die erste Oberfläche der 7.x ist der Programm-Manager** (Nutzer,
26.12.2026: „Das geht schnell.“). Die Oberfläche dieses Abschnitts kommt
danach; der Programm-Manager wartet nicht auf den Objektdienst. Er läuft seit
27.12.2026 (`docs/KERNEL7-START.md` „Programm-Manager“), dazu Editor
und der Datei-Manager von Microsoft (MIT) auf der Fensterschnittstelle der 6.x
(`kernel7/gui/`). Das Aussehen ist wählbar (Nutzer, 27.12.2026): Vorgabe wie
NT 3.51, daneben die erste eigene Fassung „AT-DOS“; weitere sind Zeilen in
`kernel7/include/look.h`.
Vorschlag für die Schritte danach:

1. Objektdienst mit Ordnern, Programmobjekten, Verweisen (samt
   Nachziehen) und Papierkorb, ein Drucker als erstes Objekt ohne Datei;
   dazu das neutrale Ziehen im Anzeigedienst.
2. Oberfläche mit Eigenschaften, Vorlagen und Leiste.
3. `SHELL32` nach der Tabelle oben. Der Objektdienst wird schon in
   Schritt 1 gegen sie geprüft, damit nichts Unpassendes entsteht.
4. Arbeitsbereiche, Netz und Geräte als Objekte, eigene Objektarten.
5. Explorer-Erweiterungen, soweit Programme sie brauchen.

Offen: das Aussehen im Einzelnen (Entwurfsbilder zuerst), ob diese
Oberfläche den Programm-Manager später als Vorgabe ablöst oder Wahl
daneben bleibt, und ab welcher Unterversion von 7.x sie kommt.
