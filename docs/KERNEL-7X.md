<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Anforderungen an den Kernel von AT-DOS 7.x

Stand 19.12.2026, Entscheidung des Nutzers („32 Bit braucht ja eh einen
neuen Kernel“, Vorschlag angenommen). Nur Anforderungen, noch kein Code
und kein Entwurf. Ziel: alle Subsysteme setzen **gleichrangig** auf dem
Kernel auf – Win32 (PE), WOW (NE), AT-DOS 16 (FX 2, FAPI), DOS-Box
(MZ/COM), ggf. OS/2 (LX) und später POSIX/Linux (ELF). Leitbild und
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

## Schichten der Programmierschnittstellen

Entscheidung des Nutzers (19.12.2026, „So machen wir es“):

```
Kernel: native API (neutral, nur für Subsysteme, wie ntdll bei NT)
 ├─ FAPI32   hauseigene AT-DOS-API  ── darauf FAPI16 für FX-2-Programme
 ├─ Win32                           ── darauf WOW für Win16
 ├─ POSIX/libc (später)
 └─ DOS-Box über DEM
```

- **Native API**: schlicht und neutral; Programme rufen sie nicht
  direkt, nur die Subsysteme.
- **FAPI32**: die hauseigene API von AT-DOS für eigene native
  ELF-Programme und Werkzeuge – dieselben `Dos*`-Namen und Bedeutungen
  wie FAPI16, aber 32 Bit mit flachen Zeigern. Vorbild OS/2 2.0
  (`Dos32*`-Aufrufe, alte 16-Bit-Programme über Thunks). Gewinn: die
  Werkzeuge aus 6.x müssen großteils nur neu übersetzt werden.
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
   Subsystem.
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

## Schon festgelegt (nur Verweise)

- Wiedereintrittsfest von der ersten Zeile an, kein `klock`:
  `docs/BIGLOCK.md` (Zeile 7.0).
- Kleine HAL, UEFI- und BIOS-Start: `docs/FAHRPLAN.md`,
  `docs/LEITLINIEN.md`, `docs/GRAFIK-7X.md` (Zielplattformen).
- ELF nativ, GCC/binutils/gdb, Subsystem-Formate: `docs/FAHRPLAN.md`
  („Nach 6.x“), Werkzeuge `docs/BUILD-32.md`.
- Treiberschnittstellen 1:1 nach 32 Bit: `docs/DDI.md`.
- GUI und Grafik nicht im Kernel, Anzeigedienst: `docs/GRAFIK-7X.md`.
