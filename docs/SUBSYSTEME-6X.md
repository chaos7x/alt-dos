<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# 6.x im Vergleich mit dem Subsystemmodell von 7.x

Stand 21.12.2026, auf Wunsch des Nutzers („Ja“ zum Vorschlag, festzuhalten,
wie weit 6.x schon dem 7.x-Modell entspricht). Bestandsaufnahme; am
selben Abend sind daraus die gemeinsame Fehlertabelle und die native API
(N0–N5, `docs/NATIVE-API-6X.md`) entstanden, unten jeweils vermerkt. Das Modell selbst steht in `docs/KERNEL-7X.md`
(native API, FAPI32, Handles, Signale, Konsole) und `docs/GRAFIK-7X.md`
(gleichrangige Subsysteme, Anzeigedienst, GUI nicht im Kernel).

## Kurzfassung

6.x hat das Muster im Kleinen schon: ein Kernel, darauf gleichrangig
**FX-Programme über die FAPI**, die **OS/2-1.x-Schicht** (eigene DLLs,
NE, eigene Fehlersprache), **Win16 in GUI.EXE** und die **DOS-Box** mit
DEM. Die Grafik liegt nicht im Kernel. Es fehlen vor allem zwei Dinge:
ein **eigenes Gate für die native API** (die FAPI ist beides,
Hausschnittstelle und Kernelgrenze; die neutrale Teilmenge hat seit
21.12.2026 eigene Namen in `include/natapi.h`) und die **Trennung von
Win16 und GUI** in eigene Prozesse. Beides ist bewusst 7.x vorbehalten
(`docs/LEITLINIEN.md`, Gespräch des Nutzers vom 09.12.2026: Win16 und
GUI bleiben in 6.x ein Prozess wie Windows 3.1).

**Nachtrag 22.12.2026** (Entscheidung des Nutzers): Die Trennung von
Kernel und Subsystemen soll ab 6.7 oder 6.8 so weit wie möglich schon in
die 6.x. Win16 und GUI bleiben die Ausnahme, ihre Trennung ist nur als
abschaltbarer Versuch (Version 6.99) vorgemerkt – `docs/FAHRPLAN.md` Schritt 5. Die
Liste „Bewusst nicht für 6.x“ am Ende ist der Stand vom 21.12.2026 und
wird vor Beginn Punkt für Punkt neu entschieden.

**Nachtrag 29.12.2026:** Der Versuch 6.99 ist gebaut und nach Entscheidung
des Nutzers ausgeschaltet in der 6.9 (`docs/ZWEI-PROZESSE.md`).

**Nachtrag 24.12.2026** (Entscheidung des Nutzers): In 6.8 werden Win16
und Win32s eigene Module, `WIN16.DLL` und `WIN32S.DLL`, die erst bei Bedarf
geladen werden. GUI.EXE behält die eigene Oberfläche. Der Prozess bleibt in
6.8 derselbe; `WIN16.DLL` in einen eigenen Prozess zu legen, ist der
Vorschlag für 6.99. Damit kommt 6.x dem Modell näher, in dem jedes
Subsystem ein Modul bei Bedarf ist – `docs/FAHRPLAN.md` „6.8“.
`WIN16.DLL` ist seit dem 25.12.2026 umgesetzt (`docs/GUI-WIN16.md`).

## Gegenüberstellung

| 7.x-Modell | 6.x heute | Bewertung |
|---|---|---|
| Native API, neutral, nur für Subsysteme | FAPI-Gate `0023:0000` für alle; einige Aufrufe dienen nur Subsystemen (`VW_*` für CONHOST, DEM-Wege der Box); seit 21.12.2026 rufen die Subsysteme neutrale Namen `NK_*`/`NKD_*` (`include/natapi.h`) | teils (Namen ja, eigenes Gate nein) |
| FAPI32 hauseigen, FAPI16 per Thunk darauf | FAPI16 ist die Hausschnittstelle, Werkzeuge sind FX-2-Programme | passt (Vorstufe) |
| Subsysteme übersetzen in Ring 3 | OS/2-Schicht: DLLs in Ring 3 über FAPI (`os2/`, `docs/OS2-1X.md`) | passt |
| Win32 nicht Unterbau der anderen | kein Subsystem steht auf einem anderen; OS/2-DLLs und Win16 rufen direkt die FAPI | passt |
| WOW: Win16 als eigene Prozesse | Win16-Tasks laufen kooperativ in GUI.EXE (`docs/GUI-WIN16.md`) | weicht ab, gewollt |
| GUI nicht im Kernel, USER/GDI in Ring 3 | GUI.EXE ist ein Ring-3-Programm, im Kernel nur `DISPLAY$` (Grafik-DDI 1.0, `docs/DDI.md`) | passt |
| Neutraler Anzeigedienst unter Win32/X11 | USER/GDI-Kern und Win16-API in einem Programm; Bauregel „Kern getrennt von der API-Schicht“ (`docs/GUI-WIN16.md`); FX-GUI-Programme sind schon eigene Prozesse als Kunden mit Vertreter (`include/guiproto.h`, `docs/GUI-NATIV.md`) | teils |
| Konsole `CONHOST` als neutraler Dienst | Sitzungen und Zeichenpuffer im Kernel (`vio.c`), für FX, OS/2 und Box gleich; `CONHOST.EXE` ist nur das Fenster dazu in der GUI (liest den Puffer alle 100 ms, meldet Maus/Fokus über `VW_*`) | teils |
| DOS-Box über DEM | Box-Kern `ATDOSCM.SYS` mit Falle, DEM im Wirt über FAPI-artige Dienste (`docs/DOSKERN.md`, „Regeln für den Schnitt nach 7.0“) | passt |
| Einheitliche Handles, Warten auf mehrere | Dateien, Pipes, Named Pipes, Sockets teilen die Dateitabelle (`OF_*`); Semaphoren, Queues, Prozesse eigene Räume; Warten auf mehrere nur für Semaphoren (MuxSemWait) | teils |
| Signale im Kernel | `sig_deliver`, Maske, unterbrechbare Aufrufe mit `FAPI_ERR_INTR` (`docs/KERNEL.md`) | passt (Vorstufe) |
| Copy-on-Write, `fork()` | keins; in 6.x abgeraten (19.12.2026) | 7.x |
| POSIX-Dateisystem, Baum ab `/` | `EXT.IFS` schreibend, PROCFS, Laufwerke ohne Buchstaben (`MOUNT=`), Namen `\PIPE\`, `\QUEUES\`, `\SEM\` | Vorarbeit |
| Programmformate je Subsystem | Kernel lädt FX, NE (auch gebunden mit Rückfall in die Box) und MZ/COM selbst, seit 6.8 über eine Tabelle (`prog_art`, `docs/KERNEL.md`) | weicht ab, für 7.x offen |
| Werkzeuge über `DosOpen` auf das Laufwerk + IOCTL | `FAPI_OPENDRIVE`, DosDevIOCtl; Prüfkern je Dateisystem in `U*.EXE` | passt |
| `AUTOCHK.EXE` nativ vor den Subsystemen | AUTOCHECK über `AUTOCHK.LST` und `CHKDSK /F /AUTO` aus `CMD /P` | Vorstufe |

## Fehlersprache

In 7.x hat die native API eigene Fehlercodes, jedes Subsystem übersetzt
in seine Sprache. In 6.x spielen die FAPI-Fehler (`FAPI_ERROR`,
`FAPI_ERR_WP` … in `include/fapi_abi.h`) diese Rolle schon. Übersetzt
wurde bis 21.12.2026 an **drei Stellen getrennt**: `os2/os2lib.c` (OS/2-Codes),
`kernel/dem.c` (DOS-Codes der Box) und `gui/krnl.c` (Win16). Die drei
Tabellen konnten auseinanderlaufen.

**Umgesetzt (21.12.2026, Entscheidung des Nutzers: „Nur die
Fehlertabelle jetzt“):** `include/fapi_err.h` mit `FAPI_ERRCODE(r, def,
welt)` (erweiterter Code wie INT 21h 59h bzw. OS/2; „Platte voll“ 39
für DOS, 112 für OS/2; „unterbrochen“ 95 nur für OS/2) und
`FAPI_ERRCODE_ALT` (alte DOS-2.x-Aufrufe melden Teilungs-, Sperr- und
Schreibschutzfehler in AX als 5). Alle drei Stellen nehmen sie;
was ein Subsystem bewusst anders meldet, steht dort vor dem Aufruf
(Box: „voll“ als „Zugriff verweigert“ wie MS-DOS beim Anlegen). Einzige
Änderung im Verhalten: Win16 meldet eine Sperrverletzung jetzt als 5
statt 2 („Datei nicht gefunden“). Geprüft in QEMU: OS2TEST, CLIBTEST,
OS2THR alle Zeilen wie vorher, DOS-Box (FreeCOM: MD doppelt, TYPE auf
fehlende Datei), Win16-Vergleichslauf RUNALL unverändert (nur die 20
bekannten Ellipsenpunkte in R_GDI).

## Kleine Schritte in 6.x, die 7.x erleichtern

Nur, was ohne Umbau geht und auch nach 5.x passt (alles 16-Bit-C ohne
386-Befehle). Schritt 1 bis 3 sind erledigt bzw. gelten als Regel
(21.12.2026), 4 bis 6 sind Vorschläge.

1. **Eine Fehlertabelle** – erledigt (21.12.2026, siehe oben,
   `include/fapi_err.h`). In 7.x wird daraus die Tabelle „native API ->
   Subsystem“; neue FAPI-Fehler dort eintragen, nicht je Subsystem.
2. **Aufrufe für Subsysteme kennzeichnen** – erledigt mit den Klassen
   N/D/H/V in `include/natapi.h` (`docs/NATIVE-API-6X.md`). Vorschlag war: in `include/fapi_abi.h` und
   der FAPI-Tabelle in `docs/FUNKTIONEN.md` markieren, welche Aufrufe
   nur von Subsystemschichten kommen (OS/2-Umgebung, `VW_*`, Box). Das
   ist die Vorliste der nativen API; Programme sollen sie nicht rufen.
3. **Neue Kernel-Lücken neutral schließen** – feste Regel N5 (Entscheidung
   des Nutzers, 21.12.2026): was die OS/2-Schicht noch
   braucht (PID des Kindes für DosCWait, Zeitgeber, Umgebung bei
   DosExecPgm), als allgemeine FAPI-Aufrufe ohne OS/2-Namen anlegen,
   damit Win16 und später FAPI32 sie ebenso nutzen.
4. **Neue Handle-Arten in die Dateitabelle**: neue Objekte (wie zuletzt
   Named Pipes und Sockets) als `OF_*`-Art statt als eigener Raum – der
   Weg zu den einheitlichen Handles.
5. **`VW_*` und das GUI-Protokoll als feste Schnittstellen führen** –
   erledigt 25.12.2026 (`docs/DDI.md` „Konsole und Oberfläche“,
   `tools/abicheck.py`): die Aufrufe zwischen Kernel-Sitzung und CONHOST (`VW_FOCUS`,
   `VW_FULL`, `VW_FONT`, `VW_MOUSE`) und `include/guiproto.h` nur hinten
   erweitern, nie umdeuten (Regel wie `docs/DDI.md`). Sie sind die
   Vorläufer der Protokolle von Konsolendienst und Anzeigedienst.
6. **Bauregel der Win16-Schicht weiter einhalten**: USER/GDI-Kern
   getrennt von der Win16-API-Schicht (`docs/GUI-WIN16.md`). Daraus wird
   in 7.x der Anzeigedienst; FX-GUI-Programme zeigen mit dem
   Vertreter-Modell schon, wie Kunden in eigenen Prozessen angebunden
   werden.

Bewusst **nicht** für 6.x (Stand 21.12.2026, siehe Nachtrag oben): ein eigenes Gate für die native API, Win16 als
eigene Prozesse, `fork()`/Copy-on-Write, Lader aus dem Kernel in die
Subsysteme verlegen, Konsole aus dem Kernel lösen. Das wären Umbauten
gegen die Leitlinie „Kernel bleibt 16 Bit und schlank“
(`docs/LEITLINIEN.md`) und gehört zu 7.x. Die native API gibt es in 6.x
ohne zweites Gate (neutrale Teilmenge der FAPI, Header ohne Kernelcode):
`docs/NATIVE-API-6X.md`.
