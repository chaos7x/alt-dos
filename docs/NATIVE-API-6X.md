<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Eine native API für 6.x

Stand 21.12.2026, Auftrag des Nutzers („Erst Konzept für 6.x“; „alles,
was die 7 erleichtert, sollte man sich anschauen“; „Das muss noch nicht
mal in die 6.6“). Ziel 6.7, auf
`5.x` ebenso übernehmbar. Vorbild ist das 7.x-Modell in
`docs/KERNEL-7X.md` (native API nur für Subsysteme, wie `ntdll` bei NT);
Ausgangslage `docs/SUBSYSTEME-6X.md` und `include/fapi_err.h`.

**Stand: N0–N4 umgesetzt** (21.12.2026 abends, Nutzer per Karte „Ja,
jetzt anfangen“, auf `main`, nicht im Zweig `6.6`) – Abschnitt
„Umsetzung“ unten. N5 gilt seitdem als feste Regel (neue Kernelaufrufe
neutral als Klasse N), N6 (`NkWaitMulti`) ist nur vorgemerkt. Die Abschnitte davor sind das Konzept, wie es
freigegeben wurde.

## Kurzfassung

6.x hat **keine eigene native API**, aber schon **eine gemeinsame
Kernelgrenze**: alle vier Subsysteme landen in derselben Funktion
`fapi_inner` (kernel.c). FX-Programme, die OS/2-1.x-Schicht (`os2/`,
`fx()`) und Win16 (`gui/krnl.c`, `fapi_call`) kommen über das Gate
`0023:0000`, der DOS-Kern der Box über `box_fapi` bzw. `kf_box_fapi`
(`kernel/dem.c`, `redir.c`) im Kernel. Was fehlt, ist nur die
**Trennung der Begriffe**: die FAPI ist zugleich Hausschnittstelle für
Programme und Kernelgrenze für Subsysteme.

Empfehlung: **keine zweite Kernelschnittstelle bauen**, sondern die
native API in 6.x als **Teilmenge der FAPI mit eigenem Namen** festlegen
und die Subsysteme über einen **Header ohne Code** (`include/natapi.h`)
daran binden. Das kostet im Kernel 0 Byte Code und 0 Byte DGROUP, passt
unverändert nach 5.x und macht den Subsystem-Code von 6.x in 7.x
weiterverwendbar: dort wird nur der Header gegen die echte native API
getauscht.

## Was „native API“ in 6.x heißen kann – drei Wege

| | Weg | Kernel | Speicher | 5.x | Nutzen für 7.x |
|---|---|---|---|---|---|
| A | **Nur kennzeichnen**: Liste, welche FAPI-Aufrufe neutral sind (Schritt 2 aus `docs/SUBSYSTEME-6X.md`) | 0 | 0 | ja | Vorliste der nativen API, sonst nichts |
| B | **A + Header `natapi.h`**: neutrale Namen (`Nt…`-artig, aber eigene: `Nk…`), Fehler `NK_E_*`, Makros auf die FAPI-Nummern; Subsysteme rufen nur noch diese | 0 | 0 (Makros, inline) | ja | Subsysteme werden in 7.x neu gebunden statt neu geschrieben |
| C | **Eigenes Gate / eigene Tabelle** mit eigenen Objekten und Handles, FAPI darauf | ~3–6 KB Verteiler + Handle-Schicht, Doppelwege | eigene Handle-Tabelle (`kseg_alloc`), je Task Platz | schwer (286, `_TEXT` voll) | wie B, aber teuer und doppelt |

Weg C widerspricht der Leitlinie 6.0 („Kernel bleibt 16 Bit und
schlank“, `docs/LEITLINIEN.md`): das erste Codesegment `_TEXT` hat seit
16.12.2026 nur rund 4,7 KB frei (`docs/OPTIMIERUNG.md` C), und bei
2–4 MB zählt jede Tabelle. Er brächte für Programme nichts, was B nicht
auch bringt – der Kernel bliebe derselbe. **Empfohlen: B.**

## Aufbau (Weg B)

### 1. Neutrale Teilmenge festlegen

Jeder FAPI-Aufruf bekommt in `include/fapi_abi.h` und in der
FAPI-Tabelle von `docs/FUNKTIONEN.md` eine Klasse:

| Klasse | Bedeutung | Beispiele (heutige Nummern) |
|---|---|---|
| **N** nativ | neutral, gehört keinem Subsystem; Subsysteme bauen darauf | `OPEN` 0Eh, `READ` 0Fh, `WRITE` 19h, `CLOSE` 10h, `SEEK` 2Ch, `DUP`/`DUP2`, `PIPE`, `NPIPE`, `FINDENTRY`, `CREATE`, `DELETE`, `MOVE`, `MKDIR`/`RMDIR`, `SETFINFO`, `FILELOCK`, `QFSINFO`, `FREESPACE`, `OPENDRIVE`, `DEVIOCTL` 71h, `ALLOCSEG`/`FREESEG`/`SEGCTL`/`SHRSEG`, `EXECPGM`, `EXIT`, `CWAIT` 75h, `THREAD`, `PRTY`, `SEM`, `QUEUE`, `TIMER`, `SLEEP`, `YIELD`, `SETSIGHANDLER`/`SIGRETURN`, `QTICKS`, `GETDATETIME`/`SETDATETIME`, `RANDOM`, `MODULE`/`GETMOD`/`GETRES`, `QHANDTYPE`, `FHINFO`, `NEWSIZE`, `LABEL`, `GETVERSION` |
| **H** Haus | Bequemlichkeit der FAPI für FX-Programme; wird in 7.x Teil von FAPI32, nicht der nativen API | `GETARGS`, `GETENV`/`SETENV`/`ENVENTRY`, `CHDIR`/`QCURDIR`, `SELECTDISK`/`QCURDISK` (Laufwerk/Verzeichnis je Task), `SETTITLE`, `SHUTDOWNHOLD` |
| **D** Dienst | gehört einem Kerneldienst, den 7.x als eigenen Dienst führt (Konsole, Anzeige, Netz, Ton) | Konsole `VIO*` (Text), `KBD*`, `MOU*`, `CLIPPUT`/`CLIPGET`, `VIOWIN` 6Fh (`VW_*`, CONHOST); Grafik `VIOSETGFX`/`VIOGETPHYSBUF`/`VIOSETPAL`/`VIOSETPLANE`/`VIOSETPAGE`, `VESA`; `AUDIO`, `CDAUDIO`, `BEEP`, `NET`, `NBQ`, `JOYSTICK`, `COMCTL` |
| **S** Subsystem | nur für eine Subsystemschicht da; Programme rufen sie nicht | bis 6.7 `SEG_OS2ENV` (Unterfunktion von `SEGCTL`: OS/2-Umgebung), die Box-Wege über `box_ctl`/`kf_box_fapi` |
| **V** Verwaltung | Systemwerkzeuge, in 7.x eigene Verwaltungsschnittstelle | `MEMINFO`, `DRIVER`, `LOOP`, `UFS`, `JOIN`/`SUBST`, `EJECT`, `FMTTRACK`, `OPENDISK`, `DISKINFO`, `POWER`, `SHUTDOWN`, `KLOG`, `PROC`, `SYSINFO`, `BUSINFO`, `CACHEINFO`, `CODEPAGE`, `UNINAME` |

Die Zuordnung oben ist ein Vorschlag; die endgültige Liste entsteht
beim Durchgehen von `fapi_abi.h` (rund 120 Aufrufe). Für jeden Aufruf
der Klasse N wird festgehalten, welche **Objektart** er bedient
(Datei, Pipe, Socket, Gerät, Segment, Prozess, Thread, Semaphore,
Queue, Zeitgeber) – das ist die Vorlage für die Objektliste von 7.x.

### 2. Header `include/natapi.h`

- **Namen**: eigene, neutrale Vorsilbe `Nk` (für „Native Kernel“,
  bewusst weder `Dos` noch `Nt`), z. B. `NkOpen`, `NkRead`, `NkWait`,
  `NkSegAlloc`, `NkProcCreate`. Parameter in der Reihenfolge der FAPI,
  Ergebnis im Rückgabewert (wie FAPI16 und später FAPI32).
- **Umsetzung in 6.x**: Makros auf die FAPI-Nummer und den Aufrufweg
  des jeweiligen Subsystems. Jede Schicht hat heute ihren eigenen Weg
  (`fx()` in `os2/os2dll.h`, `fapi_call` in GUI.EXE, `FAPI()` =
  `kf_box_fapi` in dem.c). `natapi.h` erwartet ihn als `NK_CALL(fn,
  sel, a1, a2, a3)`, den das Subsystem vor dem Einbinden setzt. Kein
  Byte neuer Code, keine neuen Exporte.
- **Fehler**: `NK_E_*` als neutrale Namen für die heutigen
  `FAPI_ERR_*` (gleiche Werte FFFxh). `include/fapi_err.h` wird damit,
  was der Kommentar dort schon sagt: die Tabelle „native API ->
  Subsystem“ (`FAPI_ERRCODE(r, def, welt)`). Neue Fehler nur dort.
- **Handles**: `NK_HANDLE` = heutiges FAPI-Handle (Index über
  `task.std[]` bzw. ab `HBASE`). Neue Objektarten weiter als `OF_*` in
  der Dateitabelle (Schritt 4 aus `docs/SUBSYSTEME-6X.md`), damit die
  Zahl der Handle-Räume nicht wächst.

### 3. Was der Header bewusst nicht tut

- keine Laufwerks-/Verzeichnisführung je Task (Klasse H gehört der
  FAPI bzw. später FAPI32; die native API von 7.x nimmt volle Pfade
  bzw. Objekte im Namensraum),
- keine OS/2- oder DOS-Fehlercodes (die erzeugt nur `fapi_err.h` in
  der Schicht),
- kein Zeigerstil und kein `APIRET` (bleibt Sache der OS/2-Schicht).

## Umstellung in Schritten

Jeder Schritt für sich nutzbar, keiner ändert das Verhalten. Prüfung
wie beim Fehlertabellen-Schritt: OS2TEST/OS2NTEST/CLIBTEST/OS2THR, Box
(FreeCOM, MS-DOS-Abbild), Win16-Vergleichslauf RUNALL – Ausgaben gleich.

| Stufe | Inhalt | Kernel | Aufwand |
|---|---|---|---|
| N0 | Klassen N/H/D/S/V in `fapi_abi.h` (Kommentar je Aufruf) und Spalte in `docs/FUNKTIONEN.md`; Objektarten je N-Aufruf | 0 | klein |
| N1 | `include/natapi.h` mit Namen, `NK_E_*`, `NK_CALL`; `fapi_err.h` nimmt `NK_E_*` | 0 | klein |
| N2 | **OS/2-1.x-Schicht** (`os2/`) ruft nur noch `Nk*` (außer Klasse S für sich selbst); kleinste Schicht, gut zum Erproben | 0 | mittel |
| N3 | **DEM** (`kernel/dem.c`, `redir.c`) ruft nur noch `Nk*` über `kf_box_fapi`; Box-eigene Wege bleiben Klasse S | 0 | mittel |
| N4 | **Win16** (`gui/krnl.c`, `k16x.c`, Datei-/Speicherteil) ruft nur noch `Nk*`; Klasse D (Anzeige, Ton) bleibt, wie sie ist | 0 (GUI.EXE: 0, Makros) | mittel–groß |
| N5 | **Regel ab dann**: neue Kernelaufrufe zuerst als Klasse N neutral entwerfen (ohne Subsystem-Namen im Kernel; der OS/2-Name kommt in der Schicht bzw. in FAPI dazu), Lücken der Schichten neutral schließen (Schritt 3 aus `docs/SUBSYSTEME-6X.md`) | je Aufruf wie bisher | laufend |
| N6 (später, offen) | ein neutrales **Warten auf mehrere** Objekte (`NkWaitMulti`: Semaphoren, Pipes, Sockets, Prozessende) als einziger neuer Kernelaufruf; heute nur MuxSemWait | ~0,5–1 KB in KTEXT4/5, nicht `_TEXT` | erst auf Wunsch |

FX-Programme und die Werkzeuge bleiben bei der FAPI (sie *sind* die
Hauskunden); sie umzustellen brächte nichts – in 7.x werden sie für
FAPI32 neu übersetzt (`docs/KERNEL-7X.md`).

## Kosten

- **Kernelcode**: Stufen N0–N5 null Byte. `_TEXT` bleibt unberührt,
  KTEXT2–5 auch. Nur N6 kostet Code, und der gehört in ein hinteres
  Segment.
- **Speicher**: null Byte DGROUP, keine neue Tabelle, nichts je Task;
  2–4 MB unverändert. GUI.EXE-DGROUP (knapp) und SFTP/Diskette 1 sind
  nicht betroffen.
- **Pflege**: eine Spalte mehr in der FAPI-Tabelle; neue Aufrufe
  bekommen eine Klasse. Gefahr: Makros in drei Bauarten (Kernel fern,
  DLLs `-zu`, GUI `-2`) – deshalb nur Makros, keine Funktionen, wie
  schon `fapi_err.h`.
- **5.x**: alles reines C ohne 386-Befehle; derselbe Header passt dort
  (Rückport-Merkliste).

## Nutzen für 7.x und die Rückportierung

- **Subsysteme umziehen statt neu schreiben**: OS/2-Schicht, DEM und
  die Win16-Datei-/Speicherteile rufen nur noch `Nk*`. In 7.x zeigt
  `natapi.h` auf die echte native API (32 Bit, eigene Nummern mit
  Tabellenwahl, `docs/KERNEL-7X.md` „Anregungen“ 1); der Code der
  Schicht bleibt, nur Breiten und Zeiger ändern sich.
- **Rückportierung aus 7.x wird leichter**: was in 7.x für die native
  API entsteht (z. B. ein neuer Objekttyp, Warten auf mehrere), hat in
  6.x einen festen Platz – Klasse N, Name `Nk…`, Fehler `NK_E_*` – und
  lässt sich als FAPI-Aufruf mit derselben Bedeutung nachbauen.
- **Die Vorliste der 7.x-API entsteht nebenbei**: Klasse N mit
  Objektarten ist der erste Entwurf der Aufruftabelle, Klasse D die
  Liste der Kerneldienste (Konsole, Anzeige, Netz), Klasse V die der
  Verwaltungsschnittstelle, Klasse S zeigt, wo Subsysteme heute noch
  Sonderwege brauchen.
- **Fehlersprache steht schon**: `fapi_err.h` ist bereits die
  Umsetzung „neutral -> Subsystem“; N1 gibt ihr nur die neutralen
  Namen.

## Was sonst 7.x erleichtert (Querverweis)

Auf den Wunsch „alles, was die 7 erleichtert, anschauen“: die übrigen
kleinen Schritte aus `docs/SUBSYSTEME-6X.md` (2 Kennzeichnen = N0 hier,
3 Lücken neutral schließen = N5, 4 neue Objekte als `OF_*`, 5 `VW_*`
und `guiproto.h` als feste Schnittstellen, 6 Bauregel der Win16-
Schicht) gehören zum selben Paket. Zusammen mit N1–N4 ergeben sie
einen 6.x-Stand, in dem jede Schicht nur noch über benannte, feste
Schnittstellen mit dem Kernel spricht – das ist der Zuschnitt, den
7.x in groß braucht.

Bewusst **nicht** für 6.x (wie in `docs/SUBSYSTEME-6X.md`, seit
22.12.2026 für 6.7/6.8 wieder offen, siehe Nachtrag dort): zweites
Gate oder zweite Nummerntabelle, eigene Handle-Schicht neben der
Dateitabelle, Win16 als eigene Prozesse, `fork()`, Lader aus dem
Kernel, Konsole aus dem Kernel.

## Empfehlung

Weg B in den Stufen N0–N5, frühestens für 6.7 (nicht 6.6) und per
Rückport in 5.7. Reihenfolge N0 -> N1 -> N2 (OS/2, klein) -> N3 (DEM)
-> N4 (Win16). N6 erst, wenn ein Programm oder ein Rückport aus 7.x es
braucht.

**Entscheidung des Nutzers (21.12.2026, Karte „N0–N4 für 6.7
vormerken“):** Stufen N0–N4 für 6.7, mit Testlauf je Stufe; N5 gilt als
Regel ab dann. N6 nur auf eigenen Wunsch. Am selben Abend per Karte
„Ja, jetzt anfangen“: N0–N4 auf `main` umgesetzt (nicht im Zweig `6.6`).

## Umsetzung (N0–N4, 21.12.2026)

- **N0/N1 – `include/natapi.h`**: alle 117 FAPI-Aufrufe eingeteilt,
  50 in Klasse N (`NK_*`), 36 in D (`NKD_*`), 10 in H und 21 in V
  (bleiben `FAPI_*`, als Liste `@H`/`@V` im Kopf). Fehler `NK_E_*`,
  `NK_ERROR`, `NK_FAILED(r)`; `include/fapi_err.h` rechnet jetzt mit
  `NK_E_*` und bindet `natapi.h` ein.
- **Abweichung vom Konzept**: die Namen sind **Nummern** (`NK_OPEN`,
  `NKD_VIOWRTSTR`), keine Funktionen `NkOpen(…)` mit `NK_CALL`. Jede
  Schicht ruft weiter über ihren Weg (`fx()`/`F()` in `os2/os2dll.h`,
  `fapi_call` und die Makros aus `apps/fapi.h` in GUI.EXE,
  `kf_box_fapi` in dem.c); Argumente bleiben die FAPI-Register. Grund:
  so bleibt jede Schicht bytegleich, und Funktionsnamen mit festen
  Parametern lohnen erst mit der echten nativen API in 7.x.
- Ebenso geändert: Konsole, Tastatur, Maus und Zwischenablage gehören
  zur Klasse D (Konsolendienst `CONHOST` in 7.x), nicht zu H; `LABEL`
  und `GETVERSION` zu N, `MEMINFO` und `EJECT` zu V. Eine eigene
  Klasse S gibt es unter den Aufrufnummern nicht (`SEG_OS2ENV` war eine
  Unterfunktion von `SEGCTL` und ist seit 6.8 weg); Unterfunktionen behalten ihre Namen.
- **N2** OS/2-1.x-Schicht (`os2/*.c`, `os2dll.h`), **N3** DEM und
  Redirector (`kernel/dem.c`, `redir.c`), **N4** Win16/GUI (`gui/*.c`,
  `gui.h`): zusammen 644 Namen umgestellt. Die Makros aus `apps/fapi.h`
  (DosOpen, VioSetGfx …), über die GUI.EXE die meisten Aufrufe macht,
  bleiben – sie sind schon eine Umleitung, die in 7.x ersetzt wird.
- **N5 als Prüfung**: `tools/nkcheck.py` läuft in build.sh und bricht
  ab, wenn ein FAPI-Aufruf keine Klasse hat oder ein Subsystem einen
  N-/D-Aufruf oder Fehler als `FAPI_*` schreibt. `-v` zeigt, was jedes
  Subsystem aus H und V noch braucht: OS/2 `CHDIR`, `QCURDIR`,
  `SELECTDISK`, `QCURDISK`, `GETENV`, `CODEPAGE`, `MEMINFO`, `PROC`;
  Box nur `GETENV`; Win16 dazu `GETARGS`, `ENVENTRY`, `SHUTDOWN`,
  `SHUTDOWNHOLD`, `SYSINFO`, `EJECT`.
- **N5/N6 entschieden** (Entscheidung des Nutzers per Karte,
  21.12.2026: „N5 als Regel, N6 vormerken“): N5 gilt ab jetzt als feste
  Regel (auch in `CLAUDE.md` „Konventionen“). N6 bleibt vorgemerkt und
  wird erst gebaut, wenn ein Programm oder ein Rückport aus 7.x das
  Warten auf mehrere Objekte braucht.
- **Prüfung**: Bau vorher (43c246de) und nachher verglichen – alle
  292 gebauten Dateien (Kernel, Programme, DLLs, Treiber, Module) bytegleich,
  bis auf Build-Nummer und Kurz-Hash im Versionstext (Kernel, CMD,
  SYSINFO, UNAME, QEMUGA). Damit ändert sich am Verhalten nichts; ein
  QEMU- oder 86Box-Lauf prüft nichts, was der Vergleich nicht schon
  zeigt (keine Hardware berührt).
- **5.x**: reiner Header und Umbenennung, 286-tauglich; auf die
  Merkliste des Zweigs `5.x`.
