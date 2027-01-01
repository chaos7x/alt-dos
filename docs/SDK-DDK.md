<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# SDK, DDK und Programmierdoku

Stand 22.12.2026, Auftrag des Nutzers („Jetzt Konzept, Paket zur 6.7“):
Bestandsaufnahme und Aufbau. Gebaut wird zur 6.7. Seit 23.12.2026
(Freigabe von 6.6 erfolgt) sind S1 und S2 erledigt: die ganze
Aufräumliste ist auf `main` umgesetzt. Ebenfalls seit 23.12.2026 baut
`build.sh` das Paket (S3), und Referenzen und Treiberhandbuch sind fertig (S4);
die Prüfung in 86Box (386 und 286) und unter Windows (Wine) ist seit
24.12.2026 erledigt, offen ist nur noch die Auslieferung mit 6.7 (S5).
Bestand und Probe unten beschreiben den Stand
vom 22.12.2026.

## Kurzfassung

- Die Teile sind fast alle da: Header, Startcode, Stub, Hilfsbibliothek,
  Beispiele und Treibervorlagen. Das **Paket** `atdos-sdk-6.7.zip` macht
  daraus etwas, womit man ohne den Quellbaum baut (seit 23.12.2026).
- Die Probe außerhalb des Quellbaums ist gelungen: ein kleines
  FX-Programm und ein kleiner Treiber ließen sich mit kopierten Dateien
  bauen und liefen in AT-DOS 6.6 (QEMU). Beim Programm war dafür Handarbeit nötig.
- Die größte Lücke war die **Doku**: alle 117 FAPI-Aufrufe standen nur in
  einer Tabelle, ohne Fehlerwerte und Beispiele. Seit 23.12.2026 gibt es
  `docs/FAPI-REFERENZ.md` und für die Oberfläche `docs/GUI-REFERENZ.md`.
  Das Treiberhandbuch ist `docs/TREIBER-HANDBUCH.md`.
- Vor der 6.7 waren neun Stellen aufzuräumen, alle sind erledigt (Abschnitt „Aufräumen vor
  der 6.7“), damit wir nichts veröffentlichen, was wir später brechen
  müssen.
- Ein eigenes SDK für Win16, OS/2 1.x oder DOS braucht es nicht.

## Welche Programme das SDK abdeckt

| Art | Werkzeuge | im SDK |
|---|---|---|
| FX-Textprogramm (FAPI) | `fapi.h`, `crt0.asm`, `mkfx.py`, Stub | ja |
| FX-Programm der Oberfläche | dazu `atgui.h`/`atgui.c` | ja |
| Win16 | Windows-3.1-SDK oder Open Watcom (`h/win`) | nur Verweis |
| OS/2 1.x, Family API | Open Watcom (`-bt=os2 -l=os2`), volle C-Bibliothek | nur Verweis, `docs/OS2-1X.md` |
| DOS-Box | beliebiger DOS-Compiler | nur Verweis |

Der Unterschied gehört gleich nach vorn in die Anleitung: ein
FX-Programm hat **höchstens 64 KB Code und 64 KB Daten** und keine
C-Bibliothek. Wer `printf` oder mehr als 64 KB Code braucht, nimmt heute
besser OS/2 1.x (Textprogramme) oder Win16.

Die native API (`include/natapi.h`, `NK_*`) bleibt draußen. Sie ist nur
für die Subsysteme im eigenen Quellbaum da (`docs/NATIVE-API-6X.md`) und
darf sich ändern.

## Bestand

### SDK

| Teil | Datei | Stand |
|---|---|---|
| Nummern, Strukturen, Fehler | `include/fapi_abi.h` | 117 Aufrufe, 72 Strukturen, vollständig |
| Aufrufe für C | `apps/fapi.h` | vorhanden, 10 Aufrufe ohne Makro |
| OS/2-Signaturen | `apps/fapios2.h` | vorhanden |
| Startcode | `apps/crt0.asm` | vorhanden |
| Hilfsfunktionen | `apps/util.c`, `util.h` | vorhanden, Namen ohne Präfix |
| Oberfläche | `apps/atgui.h`, `atgui.c`, `gui/native.txt` | 172 Funktionen, Zwischenablage fehlt (seit 23.12.2026 189, mit `guiclip.c`; 6.9: sechs weitere zum Zeigen und Sichern der Zwischenablage) |
| Dateiformat | `include/fx.h`, `tools/mkfx.py`, `tools/stub.asm` | vorhanden, braucht Python |
| Beispiele | `apps/task_a.c`, `task_gtest.c` u. a. | vorhanden, nur über `build.sh` zu bauen |

### DDK

| Klasse | Schnittstelle | Vorlage | Stand |
|---|---|---|---|
| Rahmen, Platte | `include/drv.h`, `drivers/drvlib.h`, `dcrt0.asm` | `viorng.c` (Rahmen, 129 Zeilen) | stabil |
| Netz | `include/net.h`, `netlib.h` | `ne2000.c` | stabil |
| Grafik | `DDI_*`, `drivers/gfxddi.h` | `cirrus.c` | 1.0 |
| Drucker | `include/pdi.h`, `pdr/pdrlib.h` | `pcl.c` (142 Zeilen) | 1.0 |
| Dateisystem | `include/ifsmod.h`, `ifs/modutil.h` | `iso9660.c` | 1.0 |
| USB | `include/usbddi.h`, `usblib.h` | `usbhid.c` | 1.0 |
| Ton, Maus, Tastatur | `docs/DDI.md` | vorhandene Treiber | 1.0 |
| Box-Module | `include/vdd.h` | `docs/VDD.md` | 1 |
| Seriell | `include/comddi.h` (`DH_COMREG`) | `usbser.c` | 1.0 |

Die Header sind also da, sie sind nur nicht einzeln weiterzugeben.

### Doku

- Regeln und Stand der Treiberschnittstellen: `docs/DDI.md`, gut.
- FAPI: Tabelle in `docs/FUNKTIONEN.md`, eine Zeile je Aufruf. Nummern
  stehen dort dezimal, in den Headern hexadezimal.
- Einige Namen der Tabelle gibt es in `fapi.h` nicht, etwa
  `DosCreateQueue` (dort `DosQueue(op, …)`), `DosTimerStart`
  (`DosTimer(op, …)`) und `DosKlog`. Umgekehrt fehlen in der Tabelle
  `DosAppend`, `DosDrvDdi`, `DosFreeSpaceKB` und einige andere.
- `DH_NETCTL` und `DH_NETINFO` stehen in keinem Dokument.
- Fehlersuche in eigenen Programmen ist nirgends beschrieben.

## Probe außerhalb des Quellbaums

Open Watcom (Stand Dezember 2026), Dateien in ein leeres Verzeichnis
kopiert, Schalter wie `build.sh`:

| Versuch | Ergebnis |
|---|---|
| Programm nur mit `fapi_abi.h` und `fapi.h` | **scheitert**: `atver.h` (erzeugt `build.sh`) und `fapi_err.h` fehlen, letzterer zieht `natapi.h` nach |
| Programm mit allen Headern und `atver.h` von Hand | baut (301 Byte), läuft in QEMU |
| Treiber mit `drv.h`, `drvlib.h`, `dcrt0.asm` | baut (780 Byte), `DEVLOAD` lädt ihn in QEMU |
| Zwei C-Dateien, beide mit `fapi.h` | Warnung W1027: `puts` und die Signalweiche doppelt |
| Multiplikation oder Division mit `long` | `__U4D` fehlt, solange keine Watcom-Bibliothek dazugelinkt wird |
| C++ | `fapi.h` lässt sich übersetzen, `main` ohne Rückgabewert stört |
| OS/2-1.x-Programm mit `printf` | baut ohne Zutun |

Geprüft in QEMU mit dem CI-Abbild von `main` vom 22.12.2026. 86Box war nicht nötig,
weil beide Proben keine Hardware ansprechen.

## Aufräumen vor der 6.7

Nach Wichtigkeit. 1 bis 4 waren Pflicht, weil sie sich nach der
Veröffentlichung nur noch mit einem Bruch ändern lassen.

1. **Packung der Strukturen festschreiben – erledigt (23.12.2026).**
   Vorher verließen sich `fapi_abi.h`, `drv.h` und `ifsmod.h` auf den
   Schalter `-zp1`; mit der Vorgabe von Watcom waren neun Strukturen
   anders groß (z. B. `fapi_dirent_s` 280 statt 278 Byte, `drv_req` 156
   statt 155), und das Programm übergab still falsche Daten. Jetzt setzen
   alle gemeinsamen Header `#pragma pack(push, 1)` und stellen den alten
   Wert wieder her. `tests/sdk/groessen.c` prüft 117 Strukturen bei jedem
   Bau mit `-zp1`, `-zp2`, `-zp4` und `-zp8`.
2. **Öffentlich und intern trennen – erledigt (23.12.2026).** 99 der 117
   Aufrufe sind öffentlich. Intern (`@INTERN` in `fapi_abi.h`, „(intern)“
   in der Tabelle) sind 18: `SIGRETURN`, `DISKINFO`, `OPENDISK`,
   `FMTTRACK`, `SUBST`, `QSUBST`, `JOIN`, `QJOIN`, `CACHEINFO`, `BUSINFO`,
   `DRIVER`, `LOOP`, `KLOG`, `UFS`, `UNINAME`, `SEGCTL`, `VIOWIN`, `NBQ`.
   Die Wahl ist vorsichtig: ein interner Aufruf lässt sich später
   öffentlich machen, umgekehrt wäre es ein Bruch. Auch intern bleibt die
   Nummer belegt.
3. **Namen festlegen – erledigt (23.12.2026).** Jeder öffentliche Aufruf
   hat einen C-Namen, nach Möglichkeit den von OS/2 1.x. Neu in `fapi.h`:
   `DosNet`, `DosRandom`, `DosCdAudio`, die Warteschlangen
   (`DosCreateQueue` bis `DosQueryQueue`) und Zeitgeber (`DosTimerAsync`,
   `Start`, `Stop`); `DosCWait`, `DosQFileInfo` und `DosSetFileInfo`
   stehen in `fapios2.h`. `tools/sdkcheck.py` hält Header und Tabelle
   zusammen und bricht sonst den Bau ab, seit 29.12.2026 auch, wenn ein
   Makro der Programm-Header etwas ruft, das es nicht gibt (`AudMidiRead`
   rief `F3` und ließ sich nie linken; niemand hatte es benutzt).
4. **Treiber fragen den Kernel – erledigt (23.12.2026).** `DH_VERSION`
   (48) liefert Kernel- und DDI-Version, ältere Kernel antworten FFFFh
   (`docs/DDI.md` „Der gemeinsame Rahmen“).
5. **Header einzeln nutzbar machen – erledigt (23.12.2026).** Die
   Version steht in `include/fapiver.h`: im Quellbaum aus `VERSION`, im
   Paket legt S3 dort eine Fassung mit fester Nummer ab; wer für eine
   ältere Version übersetzt, gibt `-dFAPI_VERSION=0x063C` vor.
   `fapi_err.h` braucht `natapi.h` nicht mehr, ein Programm kommt mit
   `fapi.h`, `fapi_abi.h`, `fapi_err.h` und `fapiver.h` aus. `usbddi.h`,
   `usblib.h`, `drvinfo.h`, `gfxddi.h`, `cdaudio.h`, `modutil.h`,
   `nbapi.h` und `nbwcli.h` binden selbst ein, was sie brauchen;
   `nbapi.h` verlangt vorher nur `NBA_F`. `tests/sdk/header.sh`
   übersetzt bei jedem Bau jeden der 25 Header allein. `usblib.h` braucht
   `-3` (32-Bit-Zugriffe auf den DMA-Speicher).
6. **Code aus den Headern nehmen – erledigt (23.12.2026).** Mit
   `#define FAPI_LIB` deklarieren `fapi.h` und `fapios2.h` nur noch,
   der Code kommt aus `FAPI.LIB` (`sdk/`: `puts`, Signalweiche,
   OS/2-Signaturen, Malnehmen und Teilen mit `long`). Die Bibliothek ist
   286-Code und gilt für 5.x und 6.x. Im Quellbaum bleibt es ohne den
   Schalter beim Code im Header, die Programme sind dadurch bytegleich;
   das Paket setzt ihn von selbst (S3). Prüfprogramm aus zwei C-Dateien:
   `tests/sdk/libtest.c`, wird bei jedem Bau übersetzt; in QEMU gelaufen
   (über 5.000 zufällige Rechnungen und alle Grenzwerte, OS/2-Aufrufe,
   Strg+C): 0 Fehler.
7. **Oberfläche ergänzen – erledigt (23.12.2026).** Zwischenablage
   (16 Aufrufe `Gui…Clipboard…`, eigener Teil `apps/guiclip.c`, damit
   ihn nur Programme tragen, die ihn brauchen) und
   `GuiUnregisterClass`. Daten werden kopiert statt als Griff übergeben,
   auch über 64 KB; Text gibt es immer als ANSI und OEM. Beschreibung in
   `docs/GUI-NATIV.md` „Zwischenablage“, Beispiel und Prüfprogramm
   `apps/task_cliptest.c`.
8. **Lücken im DDK – erledigt (23.12.2026).** `DH_COMREG` (seriell) ist
   mit einem ersten Abnehmer umgesetzt (Entscheidung des Nutzers:
   USB-seriell, `USBSER.SYS`), `DRV_VERSION` dafür 0101h; Box-Module
   stehen in der Klassentabelle von `docs/DDI.md`, `DH_NETCTL` und
   `DH_NETINFO` sind beschrieben.
9. **`mkfx` ohne Python – erledigt (23.12.2026).** `tools/mkfx.c`,
   reines ANSI C, dieselben Argumente wie `mkfx.py`. `build.sh` baut
   jede FX-Datei mit beiden Fassungen und bricht bei einem Unterschied
   ab. Als DOS-Programm (`wcl -mh -bt=dos`) in der DOS-Box von AT-DOS
   geprüft: Programm mit Symbol, gebundenes Programm und Treiber sind
   bytegleich (QEMU). Unter Windows geprüft am 24.12.2026 (Abschnitt
   „Prüfung in 86Box und unter Windows“).

## Aufbau des Pakets

Ein Archiv `atdos-sdk-6.7.zip` am Release, SDK und DDK zusammen (die
Header überschneiden sich, das Ganze ist klein). Auf die
Setup-Disketten kommt es nicht, dort ist kein Platz.

```
ATSDK\
  LIESMICH.TXT     Einstieg: erstes Programm, Grenzen, Lizenz
  SDK.MIF          gemeinsame Regeln für wmake
  BIN\             MKFX für DOS, Windows und Linux
  H\               fapi_abi.h, fapi.h, fapios2.h, atgui.h, fx.h, fapiver.h …
  LIB\             CRT0.OBJ, STUB.BIN, FAPI.LIB, UTIL.LIB, ATGUI.LIB, NETBIOS.LIB
  SRC\             Quellen der Bibliotheken mit MAKEFILE
  BEISPIEL\        je ein Ordner mit MAKEFILE (wmake)
  DDK\DDK.MIF      gemeinsame Regeln für Treiber
  DDK\H\           drv.h, drvlib.h, net.h, pdi.h, ifsmod.h, usbddi.h, vdd.h …
  DDK\LIB\         DCRT0.OBJ, DCRT0FX2.OBJ
  DDK\VORLAGE\     je Klasse ein Gerüst mit MAKEFILE
  DOK\             fapi.txt, gui.txt (Referenzen); DDK\treiber.txt Handbuch
```

Bibliotheken als 286-Code, damit ein Programm auf 5.x und 6.x läuft.
**Beispiele**: Hallo, Datei kopieren, Vollbild mit Maus, Threads und
Semaphore, Fenster mit Menü und Dialog, Drucken. **Vorlagen im DDK**:
leerer Treiber, Platte (Speicher als Laufwerk), Netzkarte, Druckmodul, nur lesendes Dateisystem,
Grafikbeschleuniger, Box-Modul.

### Umsetzung (23.12.2026)

- **Quellen**: `sdk/paket/` (Regeln, Beispiele, Vorlagen, LIESMICH);
  `tools/mksdk.py` stellt sie mit Headern und Bibliotheken zusammen.
  Alle Namen sind 8.3, Texte in CP437 mit CR/LF. Das Werkzeug bricht ab,
  wenn ein Header etwas einbindet, das im Archiv fehlt. **Ein neuer
  Header für Programme oder Treiber gehört in die Liste dort.**
- **Prüfung bei jedem Bau**: `tests/sdk/paket.sh` entpackt das Archiv in
  ein leeres Verzeichnis (`build/sdktest`) und baut Beispiele, Vorlagen
  und Bibliotheken nur daraus; jede Warnung ist ein Fehler. Programme mit
  selbst gebauten Bibliotheken sind bytegleich mit denen aus `LIB\`.
- **Die CI** legt das Archiv zum Stand von `6.x` (Release `latest-6.x`).
- **Bauen in AT-DOS**: alle sechs Beispiele und sechs Vorlagen ließen
  sich mit der DOS-Fassung von Open Watcom in der DOS-Box übersetzen
  (`wmaker` statt `wmake`: der andere belegt selbst den geschützten
  Modus, der Compiler meldet dann „DPMI host error“). 11 der 13 Dateien
  sind bytegleich mit denen vom Linux-Rechner, bei KOPIE und THREAD
  tauschen nur zwei nicht vorbelegte Felder den Platz. Die Regeln
  übergeben die Schalter über eine Datei, weil DOS Befehlszeilen bei
  126 Zeichen abschneidet.

Gelaufen in QEMU:

| Teil | Geprüft |
|---|---|
| Hallo, Kopieren, Threads | Ausgabe, Rückgabewert, Kopie inhaltsgleich, 200 Zahlen durch den Ring |
| Vollbild, Fenster | Tastatur und Maus; Menü, Dialog, Farbe |
| Drucken + `PBM.PDR` | Seite in eine Datei gedruckt, Bild angesehen |
| `LEER.SYS` | laden, Gerät ansprechen, `DEVLOAD /L`, entladen |
| `RAMPLATT.SYS` (Platte) | `COPY`, `MD`, `CHKDSK` sauber, `FC` gleich, entladen |
| `SPIEGEL.SYS` (Netz) | `PING` auf den gespielten Nachbarn 4/4 |
| `TARFS.IFS` | Verzeichnisse, lange Namen, 100.000-Byte-Datei gleich |
| `ZAEHLER.SYS` (Box-Modul) | Port in der Box, danach entladen |
| `GRAFIK.SYS` | lädt und meldet „keine passende Karte“ – ein Gerüst, der Teil für die Karte steht als Lücke im Quelltext |

Keine der Vorlagen spricht echte Hardware an.

### Prüfung in 86Box und unter Windows (24.12.2026)

Dieselben Dateien aus dem Archiv, einmal gebaut, auf beiden Linien:

| Teil | 6.7: 386DX/40 (`asus386`), 4 MB, AHA-154xC | 5.7: 286/25 (`mr286`), 4 MB, IDE |
|---|---|---|
| Hallo, Kopieren, Vollbild, Fenster | gut | gut |
| Threads | 200 Zahlen, Summe stimmt | Meldung: gibt es dort nicht |
| Drucken | Seite über `PBM.PDR` in eine Datei, Bild angesehen | Auftrag im Spooler (`PDR` gibt es dort nicht) |
| `LEER`, `RAMPLATT`, `SPIEGEL`, `TARFS`, `GRAFIK` | gut (`CHKDSK` sauber, `FC` gleich, `PING` 4/4) | gut, ebenso |
| `ZAEHLER.SYS` | Port in der Box: 41h, 42h | entfällt (keine Box-Module) |
| `LIBTEST` | 0 Fehler | 0 Fehler |
| `REFTEST` | 178 Prüfungen, 0 Fehler | 170 Prüfungen, 0 Fehler (ohne Threads) |
| `GUITEST` | 172 Prüfungen, 0 Fehler | nur Zwischenablage und `GuiUnregisterClass` fehlen (Merkliste 153) |
| `DRVTEST` | 35 Prüfungen, 0 Fehler, `/F` 20 | entfällt (386-Code) |

Gefunden und behoben:

- **5.x: `DosProc(PROC_KILL)` beendete nichts.** Der Kernel hielt den
  Auftrag für eine Abfrage und füllte die Struktur. `KILL`, TASKMAN und der
  Task-Manager meldeten Erfolg, das Programm lief weiter; mit Zeiger 0
  überschrieb der Kernel den Anfang der Daten des Aufrufers. Betrifft 5.6
  und 5.6.1, behoben auf `5.x`.
- Die FAPI-Referenz versprach Threads „ab 5.6“; 5.x hat keine. Jetzt „ab
  6.5“ mit Hinweis, was die Aufrufe auf 5.x melden.
- Der GUI-Referenz fehlte, ab wann es welchen Aufruf gibt (neuer Abschnitt
  „Versionen“).

**Windows**: mit den Windows-Fassungen von Open Watcom und `MKFXNT.EXE`
unter Wine 9 bauen alle Beispiele und Vorlagen mit `wmake` aus dem Archiv
ohne Warnung. 12 der 14 Dateien sind bytegleich mit denen vom Linux-Rechner,
KOPIE und THREAD weichen ab wie beim Bau unter DOS. Ein echtes Windows stand
nicht zur Verfügung.

## Doku

Drei Texte, als Markdown im Repository und im Paket:

- **Einstieg**: Werkzeuge einrichten, erstes Programm, welche
  Programmart wofür, Grenzen, Fehlersuche (Spur in `DMESG`,
  Panikbild, Map-Datei lesen).
- **FAPI-Referenz** (`docs/FAPI-REFERENZ.md`, erledigt 23.12.2026) und
  **GUI-Referenz** (`docs/GUI-REFERENZ.md`, erledigt 23.12.2026): je Aufruf
  ein Eintrag.
- **Treiberhandbuch** (`docs/TREIBER-HANDBUCH.md`, erledigt 23.12.2026,
  im Archiv `DDK\TREIBER.TXT`): Lebenslauf eines Treibers, DevHlp-Referenz,
  Regeln für Interrupts und Sperren (heute verstreut in `CLAUDE.md`),
  je Klasse ein Kapitel aus `docs/DDI.md`, Prüfen in 86Box.

Muster eines Eintrags:

```
DosOpen                                   FAPI nnh, ab 5.0
  Zweck, C-Aufruf, Parameter, Ergebnis
  Fehler: FAPI_ERR_… und wann
  Hinweise: blockiert, Unterschied zu OS/2 1.x
  Beispiel
```

Kopf, Nummer, Klasse und „ab Version“ kommen aus den Headern, der Text
von Hand. Ein Prüfwerkzeug wie `tools/nkcheck.py` bricht den Bau ab,
wenn ein öffentlicher Aufruf keinen Eintrag hat. So veraltet die
Referenz nicht.

Stand der FAPI-Referenz: alle 99 öffentlichen Aufrufe unter 166 C-Namen,
nach Themen geordnet, Fehlerwerte am Kernel nachgelesen. Von Hand
geschrieben; `tools/refcheck.py` (in `build.sh`) bricht den Bau ab, wenn ein
Name der Header fehlt, Nummer oder Parameterzahl nicht stimmen, eine
genannte Konstante oder Struktur nicht existiert oder eines der 23
Beispiele sich nicht übersetzen lässt. `tests/sdk/reftest.c`
(`build/reftest.exe`) prüft 178 Aussagen am laufenden System (QEMU, 0
Fehler). `tools/mksdk.py` macht daraus `dok\fapi.txt`.
**Ein neuer öffentlicher Aufruf braucht einen Eintrag dort.**

Stand der GUI-Referenz: alle 194 Funktionen aus `apps/atgui.h` mit 12
Beispielen, im Archiv `dok\gui.txt`. Beschrieben ist vor allem, was anders
ist als unter Windows 3.1 (gesammelte Aufrufe, Rückruf mitten im Aufruf,
Kopien statt Zeiger, gemeinsame Grenzen). `tools/refcheck.py` prüft sie
ebenso; Internes ist in `atgui.h` mit `@INTERN` gekennzeichnet.
`tests/sdk/guitest.c` (`build/guitest.exe`, Start `GUI GUITEST.EXE /X`)
prüft 172 Aussagen (QEMU, 0 Fehler). Dabei gefunden und behoben: ein
gesammelter Aufruf mit einem Text über rund 3.800 Zeichen (etwa
`GuiSetWindowText`) ging verloren, und mit ihm alle, die davor gesammelt
waren. Neu in `atgui.h`: `GWL_*`, `GWW_*`, `PM_*`, Rasteroperationen,
Nummern für `GuiGetDeviceCaps`, weitere `SWP_*`.

Stand des Treiberhandbuchs: alle `DRV_*` und `DH_*` mit Nummer, Kontext
(darf es schlafen, geht es im Interrupt) und Aufruf, dazu die Aufträge
aller Klassen und fünf Beispiele. Es steht im Archiv unter `ddk`, weil es
wie das übrige DDK reine GPL ist. `tools/refcheck.py` bricht den Bau ab,
wenn eine Nummer fehlt oder nicht stimmt oder ein Beispiel sich mit den
Schaltern des DDK nicht übersetzen lässt. `tests/sdk/drvtest.c`
(`build/drvtest.sys`) prüft 35 Aussagen am laufenden Kernel (QEMU und
86Box P3B-F, 0 Fehler), mit `/F` das Aufräumen nach gescheitertem INIT.
Dabei gefunden und behoben: `docs/DDI.md` „Aufräumen“.
**Eine neue `DRV_*`-, `DH_*`- oder Klassennummer braucht einen Eintrag dort.**

## Zusagen

- SDK und DDK folgen den Regeln aus `docs/DDI.md`: nichts ändert seine
  Bedeutung, Neues kommt hinten dazu, ein Bruch braucht eine neue
  Hauptversion.
- Ein mit SDK 6.7 gebautes Programm läuft auf jeder späteren 6.x. Auf
  5.x läuft es, wenn es nur 286-Code und Aufrufe enthält, die es dort
  gibt; die Referenz nennt je Aufruf die erste Version beider Linien.
- 7.x führt FX-Programme weiter aus (`docs/KERNEL-7X.md`, FAPI16).
  Treiber nicht: 7.x hat ein eigenes 32-Bit-Format, nur die Aufträge
  bleiben gleich.

## Lizenz

Entscheidung des Nutzers (22.12.2026): **Ausnahme für Programme, nicht
für Treiber.** Umgesetzt am 23.12.2026 (Wortlaut unten).

- **SDK-Teile** (Header der FAPI, Startcode, Stub, Hilfs- und
  GUI-Bibliothek, Beispiele) bekommen einen Lizenzzusatz wie die
  Runtime-Ausnahme von GCC: Wer sie in sein Programm einbindet, wählt
  dessen Lizenz frei. Die Teile selbst bleiben GPL.
- **DDK-Teile** (`drv.h`, `drvlib.h`, `dcrt0.asm`, Klassen-Header und
  Vorlagen) bekommen keinen Zusatz: Wer damit Treiber, Dateisysteme,
  Druck- oder Box-Module baut, stellt sie unter die GPL.
- Kernel, Treiber und Werkzeuge bleiben reine GPL.

**Wortlaut** (Entscheidung des Nutzers, 23.12.2026): kein eigener
Text, sondern die bekannte Ausnahme `eCos-exception-2.0` aus der
SPDX-Liste. Sie passt genau auf unseren Fall, weil sie außer dem
Einbinden auch Makros und Inline-Funktionen aus Headern nennt, und
Lizenzprüfer erkennen sie. SPDX-Zeile der SDK-Dateien:
`GPL-2.0-or-later WITH eCos-exception-2.0`.

> As a special exception, if other files instantiate templates or use
> macros or inline functions from this file, or you compile this file and
> link it with other works to produce a work based on this file, this file
> does not by itself cause the resulting work to be covered by the GNU
> General Public License. However the source code for this file must still
> be made available in accordance with section (3) of the GNU General
> Public License.
>
> This exception does not invalidate any other reasons why a work based on
> this file might be covered by the GNU General Public License.

Sinngemäß: Wer die SDK-Dateien einbindet, wählt die Lizenz seines
Programms frei; nur der Quelltext der SDK-Datei selbst muss verfügbar
bleiben (für unveränderte Dateien soll im Paket stehen, wo er liegt),
auch wenn jemand sie verändert.

Geprüft (23.12.2026): In den SDK-Dateien (`apps/fapi.h`, `fapios2.h`,
`crt0.asm`, `util.*`, `atgui*`, `guiclip.c`, `sdk/`, `tools/stub.asm`,
Programm-Header unter `include/`) ist keine fremde Herkunft vermerkt.
Sie tragen seitdem die SPDX-Zeile mit der Ausnahme, der Text liegt in
`LICENSES/eCos-exception-2.0.txt`. Neue Dateien, die in fremde Programme
gelangen, bekommen dieselbe Zeile; alles andere bleibt bei
`GPL-2.0-or-later`.

## Stufen

| Stufe | Inhalt | Prüfung |
|---|---|---|
| S0 | dieses Konzept | erledigt 22.12.2026 |
| S1 | Aufräumen 1–5: Packung, öffentlich/intern, Namen, Versionsabfrage, Header (erledigt 23.12.2026) | Bau vorher/nachher bytegleich, wo nur Header betroffen sind |
| S2 | Bibliotheken und `mkfx` in C (6, 7 und 9 erledigt 23.12.2026) | beide `mkfx` liefern dasselbe Abbild |
| S3 | Paket, Beispiele, Vorlagen (8) (erledigt 23.12.2026) | CI entpackt das Archiv in ein leeres Verzeichnis und baut alles nur daraus |
| S4 | Referenzen und Handbücher (erledigt 23.12.2026) | Prüfwerkzeug: kein Aufruf ohne Eintrag |
| S5 | Auslieferung mit `v6.7`, Header und Zusagen nach 5.7 | Beispiele laufen in QEMU und auf 86Box (386, 286) – erledigt 24.12.2026 |

S4 ist der größte Brocken und kann neben S2 und S3 wachsen.
Der Zeitpunkt passt: 6.7 ist der Abschluss der 16-Bit-Linie, danach
ändern sich die Schnittstellen nicht mehr (`docs/FAHRPLAN.md`,
Schritt 5).

Auf `5.x` fehlen heute unter anderem `fapi_err.h`, `pdi.h`, `usbddi.h`
und `vdd.h`. Was davon mit 5.7 kommt, entscheidet der Rückport.
