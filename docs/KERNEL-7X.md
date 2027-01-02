<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Anforderungen an den Kernel von AT-DOS 7.x

Stand 25.12.2026 (ergänzt: „Ideen aus Haiku“);
Grundlage 19.12.2026, Entscheidung des Nutzers („32 Bit braucht ja eh einen
neuen Kernel“, Vorschlag angenommen). Nur Anforderungen, kein Entwurf;
der erste Startversuch steht in `docs/KERNEL7-START.md`. Ziel: alle Subsysteme setzen **gleichrangig** auf dem
Kernel auf – Win32 (PE), WOW (NE), AT-DOS 16 (FX 2, FAPI), DOS-Box
(MZ/COM), ggf. OS/2 (LX) und POSIX/Linux (ELF). POSIX ist seit dem
23.12.2026 ein echtes Ziel (Abschnitt „POSIX und MultiUser“). Leitbild und
Schichten der Grafik: `docs/GRAFIK-7X.md`.

**Lehre aus NT:** Das POSIX-Subsystem von NT blieb schwach, bis WSL kam,
weil der Kernel Dinge wie `fork()` und einheitliche Deskriptoren nicht
von Anfang an vorsah; Cygwin muss `fork()` bis heute mühsam nachbauen.
Was der Kernel nicht von Beginn an kann, ist später teuer. Daher gehört
das Folgende in den 7.x-Kernel von der ersten Fassung an.

## Anforderungen

1. **Neutrale native Schnittstelle.** Der Kernel hat eine eigene API
   (Aufrufe, Objekte, Fehlercodes), die keinem Subsystem gehört. Win32,
   FAPI, POSIX usw. sind Übersetzungen darauf; keines ist Unterbau eines
   anderen.
2. **Prozesse mit Copy-on-Write-Seiten.** Ein Prozess lässt sich mit
   seinem Adressraum verdoppeln, Seiten werden erst beim Schreiben
   kopiert. Damit ist `fork()` billig und ohne Umweg; Win32
   `CreateProcess` und FAPI `DosExecPgm` brauchen es nicht, stören es
   aber auch nicht. Threads als eigene Kernelobjekte im Prozess.
3. **Einheitliche Handles.** Dateien, Pipes, Sockets, Geräte, Ereignisse
   und Prozesse sind Kernelobjekte hinter **einem** Handle-Raum je
   Prozess. Das Subsystem bildet darauf seine Sicht ab (Win32-HANDLE,
   FAPI-Handle, POSIX-Dateideskriptor mit kleinen Zahlen, Vererbung bei
   `fork`/`exec`, close-on-exec). Warten auf mehrere Handles zugleich
   (wie `select`/`poll` bzw. `WaitForMultipleObjects`) ist ein
   Kernelaufruf, nicht Sache jedes Subsystems.
4. **Signale als Kernelobjekte.** Zustellung, Maske und Warten auf
   Signale im Kernel, unterbrechbare Aufrufe kehren definiert zurück.
   Die heutigen FAPI-Signale (`sig_deliver`, `docs/KERNEL.md`) und
   Win32-Ereignisse/APCs setzen darauf auf.
5. **Dateisystem-Semantik für POSIX.** Das IFS reicht durch, was das
   Dateisystem kann: Groß-/Kleinschreibung (wahrend oder unterscheidend
   je Datenträger), Besitzer, Gruppe und Rechte, symbolische und harte
   Verknüpfungen, Löschen offener Dateien. Neben den Laufwerksbuchstaben
   gibt es **einen Baum ab `/`**, in den Laufwerke eingehängt werden.
   Vorarbeit vorhanden: `EXT.IFS` (ext2/ext3 schreibend,
   `docs/EXT-SCHREIBEN.md`), PROCFS (`docs/KERNEL.md`), Laufwerke ohne
   Buchstaben (`MOUNT=`).

## Mindestrechner

**AT-DOS 7.x braucht mindestens einen 486** (Entscheidung des Nutzers,
24.12.2026). Das gilt für den Kernel, den eigenen Win32-Kern (unten
„Schichten“) und den Compiler (`docs/BUILD-32.md` „Zielprozessor“). Der
386 bleibt bei der 6.x; Win32-Programme bekommt er dort mit der 6.8
(`docs/FAHRPLAN.md`).

**Mindest-RAM** (Entscheidung des Nutzers, 24.12.2026, gilt auch für die
Versuchsversion 6.99):

- Unter dem Mindestwert **sperrt das Setup** die Installation.
- Ein schon installiertes System **startet trotzdem**, mit einer Warnung.
- Der **Wert steht noch nicht fest**. Er wird erst festgelegt, wenn der
  Bedarf gemessen ist: für 7.x am 7.x-Kernel, für 6.99 an den getrennten
  Prozessen. Die übrige 6.x bleibt, wie sie ist (ab 2 MB).
- 2 MB sind für die 7.x zu knapp (Nutzer, 30.12.2026). Geprüft wird ab 4 MB,
  mit 2 MB nur, ob sie startet und einfache Programme laufen.

Was der 486 dem Kernel gibt und was ihm fehlt (Vorschlag, beim Entwurf zu
prüfen):

| Punkt | Lage | Vorschlag |
|---|---|---|
| `BSWAP`, `XADD`, `CMPXCHG`, `INVLPG`; Schreibschutz auch für den Kernel (CR0.WP) | ab dem 486 vorhanden | ohne 386-Weg benutzen; WP vereinfacht Copy-on-Write |
| `CMPXCHG8B` | erst ab dem Pentium; manche Win32-Programme setzen es voraus | im Kernel nachbilden (Ausnahme 6, ungültiger Befehl) |
| Koprozessor | fehlt dem 486SX | FPU-Emulator wie in 6.x (`EMU387.SYS`, `docs/OPTIMIERUNG.md` D3), nur geladen, wenn nötig |
| 4-MB-Seiten, globale Seiten, `SYSENTER`, `CMOV`, `RDTSC` | erst ab Pentium bzw. Pentium Pro/II | beim Start prüfen, sonst der einfache Weg |

## Was Wine vom Kernel braucht

Nachgelesen am 24.12.2026 auf Wunsch des Nutzers in der Portierung von
Wine 11.20 auf Haiku (github.com/ablyssx74/wine, Stand e5e4b45, LGPL
2.1+) – **nur gelesen, kein Code übernommen**. Haiku ist wie 7.x ein
eigener Kernel ohne Linux; die Portierung zeigt, was dort fehlte und was
das Nachrüsten kostet. Bericht: Projektdateien
`berichte/dos95-vergleich-7x.md`.

Die Punkte sind neutral: sie gehören in die native API und nützen Win32,
WOW, POSIX und FAPI32, gleich ob einzelne Wine-DLLs oder ein ganzes Wine
eingesetzt werden. Vorschlag, beim Entwurf zu prüfen:

| Der Kernel kann | Wozu | Lehre aus der Haiku-Portierung | Kosten bei uns |
|---|---|---|---|
| **FS-Basis je Thread**, beim Threadwechsel und bei Signalen erhalten; DS/ES/SS ebenso | TEB von Win32 | fehlte: eigene Kernel-Erweiterung, die einen Befehl im laufenden Kernel umschreibt und je Kernelstand brechen kann | beim Wechsel ein GDT-Eintrag und die Segmentregister |
| **LDT je Prozess** | WOW | fehlte ebenso, eine Haiku-Ableitung hat sie im Kernel nachgerüstet | Speicher erst, wenn ein Prozess sie benutzt |
| **Fehlersignal mit vollem Registersatz** samt FPU/SSE, Trapnummer, Fehlercode und Adresse; der Handler darf die Register ändern | SEH, Kopieren beim Schreiben | der Fehlercode fehlte: Lesen und Schreiben sind nicht zu unterscheiden, Wine muss raten | nur im Fehlerfall |
| **`INT3` und Einzelschritt als Signal** an den Prozess selbst | `DebugBreak`, Sandbox der Browser | fehlte: zweite Kernel-Erweiterung | nur im Fehlerfall |
| **Adressbereich reservieren** ohne Speicher zuzusagen, an fester Adresse, ohne Vorhandenes zu überschreiben; Rechte je Seite | `VirtualAlloc`, PE an der Vorgabeadresse | jede Zusage zählte sofort voll: „kein Speicher“ trotz viel freiem RAM | gezählt werden nur berührte Seiten |
| **Gemeinsamer Speicher bleibt gemeinsam**, auch wenn seine Rechte geändert werden | Sections, Nur-Lese-Seite mit Uhrzeit | wurde nach Rechteänderung still zur privaten Kopie | keine |
| **Speicher eines anderen Prozesses lesen und schreiben**, ohne dessen Seitenrechte zu ändern | `WriteProcessMemory`, Debugger, Installer | nur über den Debugger-Weg, 1 KB je Nachricht; Seitenrechte gingen verloren | nur bei Gebrauch |
| **Thread eines anderen Prozesses anhalten**, Registersatz lesen und setzen, gezielt einen Thread ansprechen | `SuspendThread`, `SetThreadContext` | Signal an einen bestimmten Thread nötig, nicht nur an den Prozess | nur bei Gebrauch |
| **Offene Handles an einen anderen Prozess übergeben** (kopieren) | Wine-Server, `DuplicateHandle` | vorhanden, Wine setzt es voraus | ein Verweis mehr je Kopie |
| **Warten auf bis zu 64 Objekte**, „eines“ oder „alle zugleich“, mit Unterbrechung; Mutex mit Besitzer, der als verwaist gemeldet wird | `WaitForMultipleObjects` | siehe unten | Warteliste je Objekt, Einträge beim wartenden Thread |
| **Prozess starten ohne `fork()`** | `CreateProcess` | `fork()` kostete nach Angabe der Portierung rund 5 s und 400 MB je TB reserviertem Adressraum | – |
| **Verzeichnis beobachten** | `FindFirstChangeNotification`, Explorer | fehlte: alle 250 ms neu eingelesen, stört den Leerlauf | nur bei Gebrauch |

**Warten und Wecken gehören in den Kernel.** Das ist der teuerste Punkt.
Ohne passenden Kernelaufruf läuft jedes `SetEvent` und jedes Warten über
den Wine-Server: gemessen wurden dort in einem Spiel 40.000–48.000
Aufträge je Sekunde, rund 90 % davon nur Ereignisse und Warten, der
Server fast voll ausgelastet. Linux hat dafür seit 6.14 den Treiber
`ntsync`; die Haiku-Portierung baut ihn mit einer gemeinsamen Sperre im
Programm nach und nennt selbst die Gefahr, dass ein Absturz den Zustand
beschädigt. In 7.x bekommen die Kernelobjekte aus Anforderung 3 diese
Bedeutung gleich mit.

**Häufige Aufrufe ohne systemweite Sperre.** Eine Haiku-Ableitung setzte
die FS-Basis über einen Aufruf mit einer einzigen Sperre für das ganze
System: 0,5 µs mit einem Thread, 26 µs bei zweien zugleich, ein
32-Bit-Spiel lief mit 1–5 statt über 110 Bildern je Sekunde. Das
bestätigt die Regel „wiedereintrittsfest von der ersten Zeile an“.

**32-Bit-Kernel: auch Wine 12 geht noch.** Am 24.12.2026 in Wine
12.0-rc3 (Vorabstand vom 18.12.2026) geprüft: Der reine 32-Bit-Weg ist
im Quelltext und wird gepflegt (in 11.22 bekamen 32-Bit-Bauten eigene
Änderungen); entfallen ist nur 32 Bit unter macOS. Ein Teilbau (Kern und
rund 100 Module, ohne 64-Bit-Teile) läuft unter Linux: eine
`win32`-Umgebung entsteht, ein Win32-Testprogramm (Thread, Ereignisse,
Warten auf alle) arbeitet, `IsWow64Process` meldet nein. Die
Ersteinrichtung blieb im Teilbau hängen, weil Module fehlten; ein
vollständiger Bau ist nicht versucht. Der Verzicht auf `WINEARCH=win32`
seit Wine 11 betrifft nur 64-Bit-Bauten.

**Wine 12 gegen 11.20:** Die Anforderungen der Tabelle bleiben gleich
(der Teil für Warten und Ereignisse im Server ist unverändert). Dazu
kommt:

- **SSE2 im Bau.** Wine übersetzt seine 32-Bit-DLLs mit `-msse2`, schon
  in 11.20. Pentium II und III auf dem P3B-F haben kein SSE2; dort muss
  man eigens ohne bauen. `kernelbase.dll` ließ sich so ganz ohne
  SSE-Befehle bauen, in `ntdll.dll` blieben noch welche – vor dem
  Einsatz zu klären. Vorschlag: ein eigener Bau der Wine-DLLs für den
  Pentium II ohne SSE2 (`docs/BUILD-32.md` „Zielprozessor“).
- **Zufällige Ladeadressen** (seit 11.22). Der Wine-Server vergibt die
  Adresse je Datei, für alle Prozesse gleich, Code bleibt also teilbar.
  Der Kernel braucht dafür eine Zufallsquelle.
- **`INT 2Eh` freihalten.** Wine behandelt den alten NT-Aufrufweg jetzt
  als Fehler, den es selbst auswertet. Die native API nimmt daher einen
  anderen Vektor.

## RAM und Prozessorlast

Dauervorgabe des Nutzers (22.12.2026): „optimiere die 7.x auch immer auf
ram und Prozessorlast.“ Sie gilt für jedes Konzept und jeden Code der
7.x, auch für Grafik und Subsysteme. Maßstab sind beide Zielplattformen
(`docs/GRAFIK-7X.md`, Abschnitt 6): Auf dem P3B-F zählt jeder Durchlauf,
unter Proxmox/QEMU vor allem der Leerlauf und der Speicher je VM.

Regeln:

- **Messen und dazuschreiben.** Ein Konzept nennt, was es an RAM (fest
  und je Prozess, Thread, Fenster) und an Rechenzeit in häufigen Wegen
  kostet. Neuer Code wird vorher und nachher gemessen, wie in
  `docs/OPTIMIERUNG.md`.
- **Stabilität geht vor.** Keine riskanten Schalter oder Kniffe für ein
  paar Prozent.
- **Nur zahlen, was läuft.** Subsysteme, Dienste und Treiber kommen erst
  in den Speicher, wenn ein Programm sie braucht. Puffer entstehen beim
  ersten Gebrauch.
- **Beim Start erkennen, was der Rechner kann** (vom Nutzer angenommen,
  26.12.2026): Der Kernel wählt bei jedem Start das Beste, was Prozessor und
  Rechner bieten, etwa SYSENTER statt INT, sparsamere Prozesswechsel oder
  VirtIO statt IDE. Nicht im Setup, denn die Platte kann später in einem
  anderen Rechner stecken. Zwei Wege nur, wo es sich messbar lohnt; die
  Konsole behält einen einzigen.

Teure Stellen der bisherigen Konzepte und der Weg, sie billig zu halten
(Vorschlag, beim Entwurf zu prüfen; Größen gerechnet, nicht gemessen):

| Stelle | Kosten | Vorschlag |
|---|---|---|
| Ein eigenes Bild im RAM je Fenster (Anzeigedienst) | 1024×768 mit 32 Bit 3 MB, 1920×1080 rund 8 MB, je Fenster in voller Größe | Fenster zeichnen direkt in ihren sichtbaren Bereich, wie 6.x; eigenes Bild nur auf Anforderung (`docs/GRAFIK-7X.md`, Abschnitt 3) |
| GUI, Konsole und Subsysteme als eigene Prozesse | Prozesswechsel je Aufruf, dazu TLB-Verluste | Zeichenaufträge sammeln und im Stapel übergeben, große Daten über gemeinsamen Speicher, Abfragen möglichst ohne Prozesswechsel |
| Copy-on-Write (Anforderung 2) | Verwaltung je Seite: 1 GB sind 262.144 Seiten, bei 16 Byte je Seite 4 MB | Eintrag je Seite klein halten; Verweise nur für wirklich geteilte Seiten zählen |
| Kernelabbildung in 4-KB-Seiten | 1 GB abgebildet braucht 1 MB Seitentabellen und viele TLB-Einträge | 4-MB-Seiten und globale Seiten, wo die CPU sie kann (P3B-F ja) |
| Win16-Programme als eigene Prozesse (WOW) | ohne Teilen die ganze Win16-Schicht je Programm | Code und feste Daten nur einmal im Speicher, je Prozess nur die eigenen Daten |
| Win32-DLLs, auch einzelne aus Wine | groß; an verschobener Adresse geladen nicht mehr teilbar | feste, überschneidungsfreie Vorgabeadressen; Seiten erst beim Zugriff laden |
| Kernelaufrufe über INT | mehr Takte als SYSENTER, bei jedem Aufruf | SYSENTER, wenn die CPU es kann, sonst INT |
| HAL (indirekte Aufrufe) | klein, aber in jedem Interrupt | HAL nur an der Hardwaregrenze, nicht in innersten Schleifen |
| Fester Zeittakt und Abfrageschleifen | halten jede VM auch im Leerlauf wach | im Leerlauf HLT, Zeitgeber nur auf den nächsten Termin; Dienste und Treiber warten auf Ereignisse |

Lehre aus 6.x: Tabellen, die nach dem größten möglichen Wert bemessen
sind, kosten unbemerkt viel. Bei 256 MB belegten allein die
Cache-Einträge 228 KB, bis sie dem Bedarf folgten
(`docs/OPTIMIERUNG.md`, A6). In 7.x beginnen Tabellen klein und wachsen,
auch Handle-Tabellen und Aufrufwarteschlangen.

### Vorbilder: Linux und NT

Vorgabe des Nutzers (22.12.2026): sich an Linux und NT orientieren, die
dafür ausgereifte Methoden haben. Übernommen werden **Verfahren, kein
Code**: Linux ist GPLv2-only (`CLAUDE.md`, Lizenz), zu NT dienen nur
veröffentlichte Beschreibungen, nie geleakte Quellen. Die Auswahl ist ein
Vorschlag, beim Entwurf zu prüfen; Angaben aus allgemeinem Fachwissen,
vor dem Bauen je Punkt nachlesen.

| Thema | Linux | NT | Für 7.x |
|---|---|---|---|
| Verwaltung je Seite | `struct page`, 32 Byte und mehr | PFN-Datenbank, 24–28 Byte auf x86 | 16 Byte sind ehrgeizig; an NT messen |
| Geteilte Seiten | Zähler je Seite | Prototyp-PTEs nur für geteilte Bereiche | wie NT: private Seiten ohne Zusatzaufwand |
| Dateien, Cache, Programmcode | ein Seiten-Cache für `read`, `mmap` und Programme | Section-Objekte, der Cache setzt darauf auf | ein gemeinsamer Cache; nichts liegt doppelt, Code teilt sich von selbst |
| Speicher knapp | aktive und inaktive Seitenliste | Working Set je Prozess, Standby-Liste | freier Speicher dient als Cache; verdrängte Seiten bleiben zurückholbar |
| Kleine Kernelobjekte | Slab-Verwaltung | Lookaside-Listen | Vorrat je Objektart statt ganzer Seiten |
| Scheduler | O(1)-Scheduler (frühe 2.6) | Warteschlange je Priorität mit Bitmaske | Bitmaske: gleiche Kosten bei jeder Zahl von Threads |
| Sperren in Programmen | Futex | Critical Section | Kernelaufruf nur, wenn wirklich jemand wartet |
| Uhrzeit und ähnliche Abfragen | vDSO | gemeinsame Nur-Lese-Seite | Nur-Lese-Seite in jedem Prozess, ohne Kernelaufruf |
| Kernelaufruf | Weiche in der vDSO: SYSENTER oder INT | ebenso seit XP | eine Weiche, beim Start gewählt |
| Leerlauf | `NO_HZ`, Takt nur bei Bedarf | seit Windows 8 ebenso, Termine bündeln seit 7 | von Anfang an ohne festen Takt im Leerlauf, Termine bündeln |
| Zeichenaufträge | X11: Puffer in Xlib, Bilder über MIT-SHM | GDI-Stapel je Thread | Stapel je Thread, Bilder über gemeinsamen Speicher |
| Verdeckte Fenster | X11: Expose, Zwischenbild nur wahlweise | bis XP `WM_PAINT` mit Ausschnitt | wie oben: kein eigenes Bild als Vorgabe |
| Subsysteme bei Bedarf | Dienststart beim ersten Zugriff (inetd) | OS/2 und POSIX erst beim ersten Programm | wie NT |
| CPU-Varianten | Befehle beim Start einsetzen (`alternatives`) | eigene HAL und Kernel je Rechnerart | wenige Stellen beim Start festlegen, keine Abfrage im laufenden Weg |

**WOW, ein Prozess oder mehrere** (offen; der Weg selbst steht fest, siehe
„Win16 und DOS-Box“): NT startet Win16-Programme in der
Vorgabe **gemeinsam** in einem Prozess und nur auf Wunsch getrennt
(`START /SEPARATE`). Das spart RAM, dafür reißt ein Absturz die anderen
Win16-Programme mit. Der Fahrplan sieht bisher eigene Prozesse vor; mit
geteiltem Code könnte das bezahlbar sein. Erst messen, dann die Vorgabe
wählen.

## Schichten der Programmierschnittstellen

Entscheidung des Nutzers (19.12.2026, „So machen wir es“):

```
Kernel: native API (neutral, nur für Subsysteme, wie ntdll bei NT)
 ├─ FAPI32   hauseigene AT-DOS-API  ── darauf FAPI16 für FX-2-Programme
 ├─ Win32                           ── darauf WOW für Win16
 ├─ POSIX/libc (Ziel der 7.x, Zeitpunkt offen)
 └─ DOS-Box über DEM
```

- **Native API**: schlicht und neutral; Programme rufen sie nicht
  direkt, nur die Subsysteme.
- **FAPI32**: die hauseigene API von AT-DOS für eigene native
  ELF-Programme und Werkzeuge – dieselben `Dos*`-Namen und Bedeutungen
  wie FAPI16, aber 32 Bit mit flachen Zeigern. Vorbild OS/2 2.0
  (`Dos32*`-Aufrufe, alte 16-Bit-Programme über Thunks). Gewinn: die
  Werkzeuge aus 6.x müssen großteils nur neu übersetzt werden.
- **Eigene FAPI32-Fassung vor Win32** (Leitlinie des Nutzers, 30.12.2026):
  Win32 ist eher für die großen Programme da; wo wir ein Programm selbst
  als FAPI32-Fassung machen können, tun wir das.
- **FAPI16** bleibt für FX-2-Programme und wird per Thunk auf FAPI32
  umgesetzt.
- **FAPI32 nimmt Namen und Fehlernummern der `Dos*`-Aufrufe von OS/2
  2.x, liefert Ergebnisse aber über Rückgabewerte** (Entscheidungen des
  Nutzers, 21.12.2026, nach dem Abgleich FAPI ↔ Family API): Namen,
  Bedeutung und Parameter wie OS/2 2.x, Fehler mit den OS/2-Nummern,
  Ergebnisse (Handle, Länge, Lage …) aber im Rückgabewert wie heute in
  FAPI16 – kein Zeigerstil, FAPI32 bleibt schlank. Das OS/2-Subsystem
  bekommt eine dünne Umsetzschicht für Zeiger und `APIRET`, wie die
  OS/2-1.x-Schicht in 6.x (`docs/OS2-1X.md`); der FAPI16-Thunk bleibt
  eine reine Umsetzung 16 → 32 Bit. Win32, POSIX und die native API
  behalten ihre eigenen Konventionen. Vorarbeit in 6.x: neue
  FAPI-Aufrufe tragen schon die OS/2-Namen, Fehler laufen über
  `FAPI_OS2ERR`, OS/2-Signaturen in `apps/fapios2.h` (`docs/FUNKTIONEN.md`
  „OS/2-Namen“). Am Grundsatz darüber ändert das nichts: FAPI32 bleibt
  gleichrangig, nicht Unterbau. Das alles ist reine Subsystem-Ebene
  (Ring 3): Kernel und native API sind davon nicht berührt – sie
  bleiben neutral, die Namen, Fehlernummern und Aufrufkonventionen von
  FAPI32 und OS/2 entstehen erst in den Bibliotheken der Subsysteme.
- **FAPI32 ist ausdrücklich nicht der Unterbau** von Win32, POSIX oder
  der Box – sonst wäre es derselbe Fehler wie bei NT, nur mit FAPI statt
  Win32. Alle Subsysteme stehen gleichrangig auf der nativen API.

**Win32: eigener Kern, Wine obendrauf** (Entscheidung des Nutzers,
24.12.2026):

- `KERNEL32`, `USER32` und `GDI32` sind **von uns** und laufen ab dem 486.
  Den Anfang macht das Win32s der 6.8 (`docs/FAHRPLAN.md` Schritt 5).
- **Große DLLs kommen aus Wine 12**, für stärkere Rechner.
- Jedes Subsystem ist ein Modul, das erst geladen wird, wenn ein Programm
  es braucht (Regel „Nur zahlen, was läuft“).

Offen ist, wo genau die Grenze liegt: Viele Wine-DLLs setzen auf
`ntdll`-Funktionen und auf Interna von Wines eigenem USER32/GDI32. Welche
DLLs sich ohne diese einsetzen lassen, ist je DLL zu prüfen.

## Win16 und DOS-Box: vorbereitet für 64 Bit

Entscheidung des Nutzers (30.12.2026). Ein 64-Bit-Kernel (8.x) kann 16-Bit-Code
im Protected Mode weiter direkt ausführen, den V86-Modus gibt es dort nicht mehr.
Win16 kommt also ohne Umbau mit, die DOS-Box nur, wenn sie richtig geschnitten
ist. Die Box für Textprogramme ist gebaut (30.12.2026, `docs/BOX-7X.md`), Win16 noch nicht.

**Win16 (WOW)** ist ein gewöhnlicher 32-Bit-Prozess über Win32. In der 8.x läuft
er wie jedes 32-Bit-Programm über WOW64.

Der Weg ist entschieden (ebenfalls 30.12.2026): **erst Win32, darauf Win16.** USER und
GDI gibt es nur einmal, als Win32; die 16-Bit-Fassungen sind dünne Hüllen, die
durchreichen. Lader, OLE 2, DDE, Dialoge und Multimedia der 6.x kommen mit, soweit sie
passen, ebenso die Eigenheiten, auf die Word, Excel und Corel angewiesen sind. Das
USER/GDI der 6.x ist Vorlage für die Win32-Fassung, und die Testreihe gegen Windows
3.1 (`docs/WIN16-TEST.md`) prüft, was beim Umsetzen abweicht. In der 6.x ändert sich
nichts.

Vier Regeln:

1. Fenster- und GDI-Handles bleiben so klein, dass sie in 16 Bit passen, sonst
   führt WOW eine Umsetzungstabelle.
2. WOW setzt weder den V86-Modus noch die DOS-Box voraus. DOS-Aufrufe der
   Win16-Programme beantwortet es selbst.
3. Der Kernel hat eine LDT je Prozess, auch später mit 64 Bit.
4. WOW ruft nur Win32 auf, nie den Kernel.

**Die DOS-Box** hat zwei Teile mit einer festen Schnittstelle dazwischen:

| Teil | Inhalt | 7.x | 8.x |
|---|---|---|---|
| Ausführer (austauschbar) | führt den Real-Mode-Code aus und meldet Fallen, Ports und Interrupts nach oben | V86-Modus | VT-x/AMD-V, ohne das ein Emulator |
| Umgebung (bleibt) | Falle zum System (DEM), nachgebildete Geräte, `ATDOSCM.SYS` | dieselbe | dieselbe |

Die Umgebung darf deshalb nie selbst in den V86-Rahmen oder die Seitentabellen
greifen: Register, Speicher der Box und Interrupts gibt es nur über den Ausführer.

## Laufwerksbuchstaben

Entscheidung des Nutzers (22.12.2026): Laufwerksbuchstaben stehen als
**feste Tabelle im System**, statt Laufwerke wie bei WSL unter `/mnt/c`
zu zeigen. Der Kernel kennt nur den Baum ab `/` (Anforderung 5); die
Buchstaben sind Verknüpfungen im Objekt-Namensraum (Abschnitt
„Anregungen aus Impossible OS“, Punkt 2), wie `\DosDevices\C:` bei NT.

- **Neutral, nicht in der Win32-Schicht**: Win16, Win32, FAPI, OS/2 und
  die DOS-Box lesen dieselbe Tabelle und sehen `C:\`, `D:\` usw. Kein
  Subsystem vergibt eigene Buchstaben.
- **POSIX** braucht keine Buchstaben: das Systemlaufwerk ist dort `/`,
  weitere Laufwerke hängen, wo man sie einhängt (etwa `/daten`). Ein
  Laufwerk kann Buchstabe und Ordner zugleich haben, oder nur eines.

Einzelheiten (Vorschlag, beim Entwurf zu prüfen):

- **Zuordnung an der Partition, nicht an der Reihenfolge**: GPT-Kennung
  der Partition (GPT liest 6.7 schon: `include/gpt.h`, `kernel/gpt.c`,
  `apps/gptlib.c`, auch für den UEFI-Start brauchbar; dort fehlen nur
  64-Bit-Sektornummern), bei MBR Plattensignatur und Startsektor; Seriennummer
  des Dateisystems nur ersatzweise, weil FORMAT sie ändert. Der
  Buchstabe bleibt so gleich, wenn eine Platte dazukommt oder umgesteckt
  wird. In 6.x richtet er sich dagegen nach der Plattenreihenfolge
  (`docs/HPFS-NTFS.md`); nur `MOUNT=` geht dort schon nach Bezeichnung
  oder Seriennummer.
- **`C:` ist immer das laufende System** (wie `vol_move()` in 6.x), kein
  Eintrag mit fester Kennung – sonst zeigte `C:` nach dem Wechsel der
  Seite beim A/B-Start auf die falsche Partition.
- **Neue Laufwerke** bekommen den nächsten freien Buchstaben und
  behalten ihn. Der Buchstabe eines fehlenden Laufwerks bleibt
  reserviert. Taucht eine Kennung doppelt auf (geklonte Platte), behält
  das erste Laufwerk den Buchstaben, das zweite bekommt einen neuen.
- **Netzlaufwerke und `SUBST`** gelten je Anmeldung und liegen über der
  Systemtabelle, ohne sie zu ändern.
- **Offen**: wo die Tabelle liegt. Sie muss vor Registry und
  Subsystemen lesbar sein (`AUTOCHK.EXE`) und für beide Seiten des
  A/B-Starts gelten.

## Einhängen im Baum und Netzfreigaben

Der Nutzer (23.12.2026):

- **Laufwerke wie unter Windows 10**: Die Buchstaben bleiben. Jede
  Platte lässt sich zusätzlich oder nur als Ordner einhängen.
- **NFS** würde er „mitunter sogar im Baum einhängen“.
- **Offen**: von Haus aus nur `C:` vergeben und alles andere als Ordner
  zeigen. Der Nutzer hat das erwogen, aber nicht entschieden („Man
  braucht diese noch etwas“).

Vorschlag, beim Entwurf zu prüfen:

- Der Buchstabe ist nur ein Verweis auf das Volume. Ein Ordner im Baum
  ist ein zweiter Verweis auf dasselbe Volume, beide sind gleichwertig.
- NFS- und SMB-Freigaben hängen auf demselben Weg im Baum wie Platten.
  Für Win32-, FAPI- und DOS-Programme bleibt der Netzbuchstabe möglich.
- **Der Start wartet nie auf einen Server.** Der Einhängepunkt entsteht
  sofort, verbunden wird beim ersten Zugriff. Fehlt der Server, endet
  der Zugriff nach einer Frist mit einem Fehler. Das kostet im Leerlauf
  nichts, weil niemand den Server abfragt.
- **SMB meldet sich je Benutzer an**: Zwei Benutzer greifen über
  denselben Einhängepunkt mit ihrem eigenen Konto zu.

## POSIX und MultiUser

Der Nutzer (23.12.2026):

- **POSIX** findet er „mittlerweile auch wichtig“. Es ist damit ein Ziel
  der 7.x, nicht mehr nur eine Möglichkeit für später. Offen sind
  Zeitpunkt und Umfang.
- **MultiUser** ist vorgemerkt, auch wenn es anfangs niemand nutzt:
  je Benutzer eine eigene GUI-Sitzung, Anmeldung und Einstellungen,
  Rechte je Prozess und Datei. Der Kernel sieht es von Anfang an vor.

Vorschlag für die erste Kernelfassung:

- Jeder Prozess verweist auf eine Kennung (Benutzer, Gruppen,
  Vorrechte). Kindprozesse erben den Verweis, die Kennung selbst liegt
  nur einmal im Speicher.
- Geprüft wird beim Öffnen, nicht bei jedem Lesen oder Schreiben. Das
  Handle trägt danach die erlaubten Zugriffe.
- Solange es nur einen Benutzer gibt, läuft alles unter einer festen
  Kennung, aber schon über denselben Weg.
- Jede Sitzung hat eigene Fenster, Zwischenablage und Netzbuchstaben.
  Eine Sitzung kostet Speicher erst, wenn sich jemand anmeldet.

## Rechte im Dateisystem

Der Nutzer (23.12.2026):

- Er nutzt „immer die rechte im filesystem“, nicht die der Freigabe.
- Kein eigenes Rechteformat: „Ich würde die posix oder ntfs rechte
  nehmen.“

Vorschlag, beim Entwurf zu prüfen:

- **Im Kernel ein Modell nach Art der NTFS-Rechte** (Besitzer, Gruppe,
  Liste mit Erlauben und Verbieten). Es passt zu Domäne und Samba;
  POSIX-Rechte lassen sich darauf abbilden, umgekehrt geht dabei etwas
  verloren.
- **Jedes Dateisystem speichert seine eigene Form**: NTFS die Listen,
  ext2/3/4 Besitzer, Gruppe und Modus.
- **FAT und HPFS** bekommen feste Rechte beim Einhängen, für das ganze
  Volume.
- **Im Netz prüft der Server.** AT-DOS zeigt und übersetzt nur.
- **exFAT**: NTFS-Rechte über einen Herstellereintrag,
  `docs/EXFAT-BOOT.md` „Rechte auf exFAT“.

Offen ist, wie Benutzernummern (POSIX) und SIDs (NTFS, Domäne)
einander zugeordnet werden.

## Werkzeuge und Startprüfung

Entscheidung des Nutzers (19.12.2026):

- **Werkzeuge wie CHKDSK, FORMAT, XCOPY, MEM sind FAPI32-Programme.**
  Plattenzugriff wie bei OS/2: `DosOpen` auf das ganze Laufwerk und
  `DosDevIOCtl`; die Werkzeuge brauchen keinen Sonderweg in den Kernel.
- **Startprüfung als natives Programm `AUTOCHK.EXE`** (Name vom
  Nutzer, wie `autochk.exe` von NT; passt in 8.3 und zu `AUTOCHK.LST`
  aus 6.x). Es läuft vor allen Subsystemen, etwa bei gesetztem
  Dirty-Bit vor dem Anlegen der Auslagerungsdatei, und benutzt nur die
  native API. In 6.x heißt der Mechanismus schon AUTOCHECK
  (`AUTOCHK.LST`, `CMD /P` ruft `CHKDSK X: /F /AUTO`,
  `docs/DATEISYSTEME.md`); in 7.x wird daraus ein eigenes Programm.
- **Ein Prüfkern, zwei Hüllen**: die Prüflogik (`U*`-Module je
  Dateisystem) liegt in einer gemeinsamen Bibliothek und wird einmal als
  CHKDSK (FAPI32) und einmal als `AUTOCHK.EXE` (nativ) gebaut.

Für FAT umgesetzt am 26.12.2026 (`docs/KERNEL7-START.md` „CHKDSK und
AUTOCHK“): Der Kernel startet `AUTOCHK.EXE` nur, wenn etwas zu prüfen ist,
und aus dem Speicher, damit auch `C:` gesperrt werden kann.

## Konsole und CMD

Entscheidung des Nutzers (19.12.2026, „Hört sich gut an“):

- **CMD ist in 7.x ein FAPI32-Programm**, wie die übrigen Werkzeuge.
- **Die Konsole (`CONHOST`) ist ein eigener, neutraler Dienst** – wie
  der Anzeigedienst für die Grafik (`docs/GRAFIK-7X.md`, Abschnitt 3):
  Zeichenpuffer, Eingabe, Fenster bzw. Vollbild, Sitzungen. Sie kennt
  kein Subsystem; Konsolenprogramme von Win32, FAPI32/FAPI16 und
  später POSIX benutzen sie gleichrangig, jedes über eine dünne
  Anpassung in seinem Subsystem (Win32 `Console*`, FAPI `Vio*`/`Kbd*`,
  POSIX als Terminal mit `termios`).
- **Lehre aus NT**: die Konsole gehörte zu CSRSS, also zum
  Win32-Subsystem (erst spät als `conhost.exe` herausgelöst). OS/2- und
  POSIX-Programme brauchten deshalb Win32 für jede Textausgabe – genau
  die Abhängigkeit, die 7.x vermeiden will.
- In 6.x gibt es `CONHOST` schon als Fenster für Textprogramme und
  DOS-Boxen in der GUI; in 7.x wird daraus der Dienst, der auch ohne
  GUI (Textmodus, serielle Konsole) die Sitzungen trägt.
- **Geändert** (Nutzer, 26.12.2026, „Dann so“): Textbild und Tasten je
  Sitzung liegen im Kernel, Leisten und Sitzungsliste im Dienst. Grund ist
  der Prozesswechsel je Ausgabe (i486DX/33 139 µs, Kernelaufruf 9,4 µs);
  Einzelheiten in `docs/KERNEL7-START.md` „Sitzungen und Konsolendienst“.

## Anregungen aus Impossible OS

Entscheidung des Nutzers (21.12.2026, „Den Rest von der Liste auch“).
Nachgelesen in Impossible OS (github.com/rizonesoft/impossible-os,
Stand 21.12.2026) – **GPL-3.0-only, nur gelesen, kein Code
übernommen**; übernommen werden nur Verfahren, die dort selbst auf
ältere Vorbilder zurückgehen (NT, Android/ChromeOS). Bericht:
Projektdateien `berichte/impossible-os-vergleich-7x.md`.

1. **Aufrufnummern mit Tabellenwahl.** Die Nummer eines Kernelaufrufs
   trägt in den oberen Bits die Tabelle, unten den Index (dort Bits
   13:12 bzw. 11:0, wie NT mit der Shadow-SSDT). Bei uns: eine Tabelle
   für die native API, weitere nur für Dienste, die der Kernel selbst
   anbietet – keine Tabelle je Subsystem (die Subsysteme übersetzen in
   Ring 3, Abschnitt „Schichten“). Unbelegte Plätze liefern einen
   festen Fehlercode. Dazu von Anfang an ein **Aufruffilter je
   Prozess** (Bitmaske erlaubter Aufrufe, vererbt), damit z. B.
   `AUTOCHK.EXE` oder Netzdienste nur ihren Teil der API sehen.
2. **Objekt-Namensraum.** Alle benannten Kernelobjekte (Geräte,
   Dateisysteme, Ereignisse, Pipes, Sitzungen) hängen in **einem**
   Baum. Laufwerksbuchstaben sind darin nur Verknüpfungen auf ein
   eingehängtes Dateisystem (wie `\DosDevices\C:` bei NT). Das ist der
   Unterbau für den „Baum ab `/`“ aus Anforderung 5: `/` und `C:`
   zeigen auf dieselben Objekte, nur die Schreibweise gehört dem
   Subsystem. Vergabe der Buchstaben: Abschnitt „Laufwerksbuchstaben“.
3. **Versionierter Übergabeblock.** UEFI-Lader und BIOS-Bootblock
   übergeben dem Kernel denselben Block (Kennung, Version, Größe,
   Prüfsumme, danach Speicherkarte, Bildspeicher, Startlaufwerk,
   Befehlszeile). Der Kernel prüft Version und Größe vor jedem Zugriff
   und hält bei Abweichung mit Meldung an; neue Felder nur hinten
   (Regel wie `docs/DDI.md`).
4. **A/B-Start mit Rückfall.** Zwei Systempartitionen (A und B) und
   ein kleiner Metadatenbereich in **zwei Kopien** mit Prüfsumme und
   Generationszähler; geschrieben wird immer die ältere Kopie, so
   bleibt bei Stromausfall eine gültige stehen. Der Lader erhöht den
   Versuchszähler der gewählten Seite **vor** dem Sprung in den Kernel;
   nach drei Fehlversuchen nimmt er die andere Seite. Als „gut“ markiert
   erst das System selbst, spät im Start (nach `AUTOCHK.EXE` und dem
   ersten Anmeldebild). Lehre von dort: auch der Kernel gehört je Seite
   in die Partition, nicht gemeinsam auf die ESP – sonst schützt A/B
   nicht vor einem kaputten Kernel. Ein Update schreibt immer die
   gerade nicht laufende Seite.
5. **HAL von der ersten Zeile an.** Impossible OS will die HAL
   nachträglich aus einem flachen x86-64-Kernel herauslösen (rund
   15 Dateien, eigener Arbeitsplan). Bei uns stehen CPU-, Interrupt-,
   Zeitgeber- und Startteile von Anfang an hinter der HAL, auch wenn es
   zunächst nur x86 gibt.
6. **Abdeckungslisten für Win32.** Exporttabellen je DLL (user32,
   comctl32, shell32 …) als Liste mit Stand je Funktion, wie für Win16
   mit `tools/w16cov.py` und `tools/w16exports.txt` – die Liste wird aus
   Wine-Specs erzeugt, nicht aus Impossible OS.

**Nicht übernehmen** (Gegenmodell zu diesem Dokument und
`docs/GRAFIK-7X.md`): Win32/NT-Namen als Kernel-API, Bindung der
Win32-Importe direkt an Kernelaufrufe ohne ntdll-artige Schicht, eine
Linux-Aufruftabelle im Kernel, Desktop und Compositor im Kernel.

## Ideen aus Haiku

Entscheidung des Nutzers (25.12.2026, „Ja, als Vorschläge aufnehmen“).
Nachgelesen in Haiku (github.com/haiku/haiku, Stand b6f452f vom
24.12.2026) – **nur gelesen, kein Code übernommen**. Haiku ist keine
Richtschnur (es braucht mindestens einen Pentium), nur einzelne Ideen
passen. Alles hier ist **Vorschlag**, beim Entwurf zu prüfen; Größen
gerechnet, nicht gemessen. Bericht: Projektdateien
`berichte/haiku-ideen-7x.md`.

1. **Vorrang für den Ton.** Wiedergabe soll auch unter Last nicht
   aussetzen (Wunsch des Nutzers, 25.12.2026).
   - Eine Echtzeitklasse über allen normalen Prioritäten, deren Rang der
     Scheduler nicht absenkt; sie belegt die obersten Plätze der
     Bitmaske aus „Vorbilder: Linux und NT“. Hinein darf der Tondienst
     und wer sich dafür anmeldet; Video liegt knapp über „normal“.
   - **Mit Bremse**: Ein Thread, der seinen Anteil überschreitet (etwa
     80 % je 100 ms), zählt bis zum nächsten Abschnitt als normal. In
     Haikus Scheduler war keine solche Grenze zu finden; ein hängender
     Echtzeit-Thread hielte dort auf einer CPU alles darunter an.
   - **Auch der Kernel ist verdrängbar**, außer in kurzen gesperrten
     Abschnitten. In 6.x läuft jeder Kernelaufruf zu Ende; nachrüsten
     wäre teuer, daher von der ersten Fassung an.
   - Tonpuffer und Code des Tondienstes werden nie ausgelagert. Der
     Puffer ist auf dem 486 lang (rund 90 ms, 16 KB bei 44,1 kHz, 16 Bit,
     Stereo) und nur auf Wunsch kurz (wie `AUD_SMALL` in 6.x). Bei nur
     einer Quelle im richtigen Format wird nicht gemischt.
   - Kosten: ein Zähler je Thread, dazu der fest belegte Speicher. Nicht
     übernehmen: das „Media Kit“ mit einem Thread je Filter.
2. **Speicher knapp in drei Stufen** (Hinweis, Warnung, kritisch). Caches
   melden sich beim Kernel an und geben je nach Stufe etwas ab.
   Ausgelöst wird beim Unterschreiten der Grenze, nicht durch
   regelmäßiges Nachsehen (Haiku prüft auch im Leerlauf alle 3 s).
3. **Suchdienst neben dem Dateisystem** (Idee des Nutzers, kein Auftrag).
   Haiku führt den Index im Dateisystem BFS; ein eigener Dienst geht
   dagegen auch mit HPFS, NTFS und ext. Für Pentium und P2 gedacht, auf
   dem 486 aus, überall abschaltbar.
   - Dafür muss der Kernel **einen ganzen Datenträger beobachten**
     können, nicht nur ein Verzeichnis („Was Wine vom Kernel braucht“),
     und melden, wenn die Warteschlange übergelaufen ist.
   - Der Dienst läuft mit niedrigem Vorrang, merkt sich, bis wann er
     alles gesehen hat, und holt nach dem Start den Rest nach. NTFS hat
     dafür ein Änderungsjournal; HPFS, ext und FAT müssen einmal
     durchgesehen werden.
   - Anfang mit Name, Größe und Zeit; Auswerter je Dateiart als
     einzelne Module. Grob 64 Byte je Datei, also 3 MB auf der Platte
     bei 50.000 Dateien.
4. **Treiber als Vorlage** für Lücken in „Reihenfolge der Treiber“: HD
   Audio, xHCI und virtio-gpu stehen dort unter MIT. Die Lizenz ist je
   Datei zu prüfen, denn nicht alles in Haiku ist MIT: NTFS und Teile des
   SB16-Treibers sind GPL, dem Matrox-Treiber fehlt teils die
   Lizenzzeile. Übernahme entscheidet der Nutzer im Einzelfall.

Den Schnitt der Grafiktreiber beschreibt `docs/GRAFIK-7X.md`, Abschnitt 8.

## Reihenfolge der Treiber

Entscheidung des Nutzers (24.12.2026). Zuerst kommen die genormten
Schnittstellen: ein Treiber bedient dort fast alle Geräte seiner Art,
gleich von welchem Hersteller. Treiber für einzelne Chips folgen nur,
wo eine Zielmaschine (`docs/GRAFIK-7X.md` „Zielplattformen“) sie braucht.

| Schritt | Treiber | Wofür | Stand in 6.x |
|---|---|---|---|
| 1 | VirtIO: Platte (blk, scsi), Netz, Bild (gpu, einfache Ausgabe; Beschleunigung erst Etappe 2) | QEMU/Proxmox, Hauptziel von 7.x | Platte und Netz vorhanden (`VIOBLK`, `VIOSCSI`, `VIONET`), Bild neu |
| 1 | AHCI | SATA in PCs und VMs (q35) | `AHCI.SYS` |
| 1 | NVMe | SSDs neuerer Rechner | fertig (28.12.2026), Kern `chip/nvme.h` gemeinsam mit `NVME.SYS` der 6.10 |
| 1 | xHCI | USB samt Tastatur und Maus; UEFI-Rechner haben oft kein PS/2 | neu; USBD und Klassentreiber vorhanden (`docs/USB.md`) |
| 2 | Intel PRO/1000 | Netz in VMs ohne VirtIO und in echten Rechnern | `E1000.SYS` (8254x, 82574L) |
| 2 | HD Audio | Ton in PCs und VMs | neu |

Stand 26.12.2026: VirtIO-Platte (blk, scsi) und AHCI laufen im Versuch
der 7.x (`docs/KERNEL7-START.md` „Platten am PCI-Bus“).

Neben dieser Reihe, für den P3B-F mit BIOS-Start:

- **IDE** bleibt dabei; ohne IDE startet diese Maschine nicht.
- **Matrox Millennium** bleibt die erste echte Grafikkarte. virtio-gpu
  widerspricht dem nicht, es ist das Bild der VM.

Bis ein Grafiktreiber da ist, reicht der Bildspeicher, den UEFI (GOP)
bzw. VESA einrichtet.

Verhältnis zu `docs/DDI.md`: die Treiber schreiben gegen die dort
festgeschriebenen Schnittstellen, die Reihenfolge ändert daran nichts.
Beim Entwurf zu beachten:

- **NVMe und große Platten**: `drv_req` rechnet mit 32-Bit-Sektornummern,
  das reicht bei 512-Byte-Sektoren bis 2 TB. Der dort für 7.0 vorgesehene
  eigene Befehl für 48-Bit-LBA wird hier gebraucht und sollte gleich
  64 Bit fassen, denn NVMe zählt Blöcke mit 64 Bit. So umgesetzt im
  7.x-Zweig: `struct blkdev` rechnet mit 64 Bit (28.12.2026).
- **xHCI** wird ein weiterer Host-Treiber unter der USB-DDI. Anders als
  bei UHCI/OHCI/EHCI, wo `USBD.SYS` die Adressen vergibt, macht das hier
  der Controller selbst und führt Ringe je Endpunkt; ob die USB-DDI 1.0
  dafür reicht, ist vor dem ersten Code zu prüfen.
  Zum Nachschauen neben Haiku: `drivers/usb/usbxhci` in ReactOS (MIT,
  C++, Stand 857bafb2 vom 26.12.2026); woher dort die Tabelle der
  Chipfehler (`xhcierrata.h`) stammt, ist nicht angegeben.
- **HD Audio** schreibt gegen die Ton-DDI 1.0, wie dort schon vorgesehen.
- **PRO/1000** ist eine Familie: `E1000.SYS` kennt die 8254x und seit
  6.7 (24.12.2026) den 82574L (`e1000e` in Proxmox und VMware) – gleiche
  Ringe, eigener Reset (`docs/NETZWERK.md` „Intel 82574L“). Die
  Netzteile der Chipsätze (I217, I219 …) brauchen weitere Wege (PHY).

### Weitere Karten in Proxmox und VMware Fusion

Ergänzung des Nutzers (24.12.2026): für die VMs zählen neben VirtIO auch
die übrigen Karten, die Proxmox und VMware Fusion (Intel-Mac) anbieten.
Nach AHCI ist das nur ein Nebenprodukt, also **nach Schritt 2**.

Mit den Treibern der Schritte 1 und 2 plus IDE läuft in beiden jede
Geräteart, wenn man in der VM die passende Karte wählt. Die Spalte
„6.x“ nennt den Treiber von heute; er ist Vorlage für 7.x.

| Art | Proxmox | Fusion | 6.x | Für 7.x |
|---|---|---|---|---|
| Platte | IDE | IDE | `IDE.SYS` | IDE |
| Platte | SATA (AHCI) | SATA | `AHCI.SYS` | Schritt 1 |
| Platte | VirtIO Block, VirtIO SCSI | – | `VIOBLK`, `VIOSCSI` | Schritt 1 |
| Platte | – (1) | NVMe | fertig, geprüft in QEMU; `NVME.SYS` (6.10) auch in VMware Fusion | Schritt 1, Kern `chip/nvme.h` |
| Platte | LSI 53C895A (Vorgabe von `scsihw`), 53C810 | – | `NCR8XX.SYS` | Nebenprodukt |
| Platte | – | LSI 53C10xx, SAS1068 | `MPTSCSI.SYS` (6.10) (2) | Kern `chip/mpt.h` |
| Platte | – | BusLogic BT-958 | `BUSLOGIC.SYS` (6.8) (3) | Nebenprodukt |
| Platte | PVSCSI | PVSCSI (4) | `PVSCSI.SYS` (6.10) | Kern `chip/pvscsi.h` |
| Platte | MegaRAID SAS | – | `MEGASAS.SYS` (6.10) | Kern `chip/megasas.h` |
| Netz | VirtIO | – | `VIONET.SYS` | Schritt 1 |
| Netz | e1000 (82540EM, 82544GC, 82545EM) | e1000 (82545EM) | `E1000.SYS` | Schritt 2 |
| Netz | e1000e | e1000e (82574L) | `E1000.SYS` (6.7) | mit Schritt 2 |
| Netz | RTL8139, PCnet, PRO/100, NE2000 | PCnet („vlance“) | vorhanden (5) | Nebenprodukt |
| Netz | vmxnet3 | vmxnet3 | `VMXNET3.SYS` (6.10) | Etappe 1, erledigt 02.01.2027, Kern `chip/vmxnet3.h` |
| Bild | std (Bochs VBE) | – | VESA | UEFI (GOP)/VESA |
| Bild | VirtIO-GPU | – | fehlt | einfache Ausgabe über den VGA-Teil vorhanden, Beschleunigung in Etappe 2 |
| Bild | VMware SVGA II | SVGA II | `VMSVGA.SYS` (6.9) | Kern `chip/vmsvga.h` |
| Bild | Cirrus | – | `CIRRUS.SYS` | Nebenprodukt |
| Bild | QXL | – | nur VESA | niedrig |
| USB | xHCI | USB 3 | fehlt | Schritt 1 |
| USB | UHCI, EHCI | USB 2 | `UHCI`, `EHCI` | Nebenprodukt |
| Ton | HD Audio (ICH6, ICH9) | HD Audio | fehlt | Schritt 2 |
| Ton | AC'97 | ES1371 | fehlt | niedrig |

1. Proxmox bietet NVMe nicht als Plattenbus an, QEMU selbst kann es
   (`-device nvme`) – dort wird der Treiber geprüft.
2. Der 53C10xx ist trotz des Namens kein 53C8xx: er spricht Fusion-MPT
   und braucht einen eigenen Treiber.
3. Seit 26.12.2026 eigener Treiber für die PCI-Karten im 32-Bit-Betrieb
   (geprüft in 86Box mit BT-958D); mit VMware nicht geprüft.
4. Fehlt in der Geräteliste von Fusion 13. Nach Berichten aus Foren geht
   es über die `.vmx`-Datei, nicht geprüft.
5. `RTL8139`, `PCNET`, `E100`, `NE2000`.

Reihenfolge, falls es sich ergibt (Vorschlag): **e1000e** gleich mit dem
PRO/1000-Treiber (in 6.x erledigt), danach **SVGA II**, weil es beide Umgebungen bieten und
Fusion kein VirtIO-Bild hat (in 6.9 erledigt, 29.12.2026). **vmxnet3** bringt nur Tempo,
keine neue Geräteart, gehört aber seit 01.01.2027 zur Etappe 1 (`docs/FAHRPLAN.md` „Etappen“). PVSCSI, LSI 53C10xx und MegaRAID sind in 6.10 erledigt
(31.12.2026, gewünscht auch für die 7.x): dort fehlt nur die Hülle um die
gemeinsamen Kerne. QXL, AC'97 und ES1371 nur auf Anlass, dafür gibt es jeweils eine Karte, die wir schon
können oder ohnehin planen.

Fusion startet Intel-VMs per BIOS oder UEFI, sein BIOS-Rechner ist ein
440BX wie der P3B-F. Auf Apple-Silicon-Macs laufen keine Intel-VMs.

Quellen (gelesen 24.12.2026): Proxmox VE 9.3 `qm`-Handbuch und
qemu-server (`QemuServer.pm`, `Network.pm`, `USB.pm`); VMware Fusion 13
„Virtual Hardware Specifications“; Broadcom KB 321259 (Netzkarten).
Fusion 13 nennt die Netzkarten nicht einzeln, die Zuordnung stammt aus
dem KB-Artikel für VMware allgemein. In Fusion selbst ist nichts geprüft.

## Schon festgelegt (nur Verweise)

- Wiedereintrittsfest von der ersten Zeile an, kein `klock`:
  `docs/BIGLOCK.md` (Zeile 7.0).
- Kleine HAL, UEFI- und BIOS-Start: `docs/FAHRPLAN.md`,
  `docs/LEITLINIEN.md`, `docs/GRAFIK-7X.md` (Zielplattformen).
- ELF nativ, GCC/binutils/gdb, Subsystem-Formate: `docs/FAHRPLAN.md`
  („Nach 6.x“), Werkzeuge `docs/BUILD-32.md`.
- Treiberschnittstellen 1:1 nach 32 Bit: `docs/DDI.md`.
- GUI und Grafik nicht im Kernel, Anzeigedienst: `docs/GRAFIK-7X.md`.
