<!-- SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 -->
# FAPI-Referenz

Alle öffentlichen Aufrufe des Systems für native Programme: was sie tun,
was sie liefern und welche Fehler wann kommen. Die Werte sind am Kernel
nachgelesen, nicht aus den Kommentaren abgeschrieben. Im SDK liegt diese
Datei als `dok\fapi.txt`.

Die Oberfläche (Fenster, Menüs, Dialoge) hat eigene Aufrufe in `atgui.h`,
Hilfen wie `copy_file` stehen in `util.h`, NetBIOS in `nbapi.h`. Alle
Strukturen stehen mit jedem Feld in `fapi_abi.h`.

## Grundlagen

### Aufrufen

`fapi.h` einbinden und den C-Namen benutzen. Jeder Name ist ein Makro über
`fapi_call`: AX = Funktionsnummer, BX, CX und DX = Argumente, Ergebnis in
AX. Alle anderen Register bleiben erhalten. In Assembler ruft man
`call far [2]`; den Gate-Zeiger bei DS:0002 legt `crt0` an.

Das Ergebnis ist immer ein Wort (`unsigned`). Mehr liefert ein Aufruf über
eine Struktur oder einen Puffer.

### Zeiger

Zeiger sind nah und gelten im Datensegment des Programms. Der Kernel prüft
sie samt Länge: zeigt einer über das Segmentende hinaus, kommt
`FAPI_ERROR`, das Programm stürzt nicht ab. Ein Fernzeiger wird **ohne
Warnung** des Compilers auf seinen Offset gekürzt, der Aufruf trifft dann
das eigene Datensegment. Für Puffer in anderen
Segmenten gibt es `DosReadFar` und `DosWriteFar`; `DosClipPut`,
`DosClipGet` und Semaphoren nehmen den Selektor selbst entgegen.

### Fehler

Werte ab `FAPI_ERR_FIRST` (FFF0h) sind Fehler, `FAPI_FAILED(r)` prüft
darauf. Bei Aufrufen, die nur 0 oder einen Fehler liefern, genügt `if (r)`.

| Fehler | Wert | Bedeutung |
|---|---|---|
| `FAPI_ERROR` | FFFFh | nicht gefunden, unzulässig oder Zeiger ungültig |
| `FAPI_ERR_WP` | FFFEh | Datenträger schreibgeschützt |
| `FAPI_ERR_FULL` | FFFDh | Datenträger, Verzeichnis oder Tabelle voll |
| `FAPI_ERR_EXIST` | FFFCh | gibt es schon |
| `FAPI_ERR_DENIED` | FFFBh | verboten (Attribut, nicht leer, nicht zuständig) |
| `FAPI_ERR_INUSE` | FFFAh | wird gerade benutzt |
| `FAPI_ERR_NOTREADY` | FFF9h | Gerät oder Laufwerk nicht bereit |
| `FAPI_ERR_FRAG` | FFF8h | nur intern (Loop-Laufwerke) |
| `FAPI_ERR_NONET` | FFF7h | kein Netz (`TCPIP.SYS`, Karte oder Weg fehlt) |
| `FAPI_ERR_TIMEOUT` | FFF6h | Frist abgelaufen |
| `FAPI_ERR_AGAIN` | FFF5h | noch nichts da, später wieder fragen |
| `FAPI_ERR_RESET` | FFF4h | Verbindung abgelehnt oder abgebrochen |
| `FAPI_ERR_NOCON` | FFF3h | Programm hat keine Konsole (`DETACH`) |
| `FAPI_ERR_LOCKED` | FFF2h | Bereich der Datei ist gesperrt |
| `FAPI_ERR_INTR` | FFF1h | Warten abgebrochen, ein Signal steht an |
| `FAPI_ERR_WRITE` | FFF0h | Schreibfehler, Daten sind nicht auf dem Datenträger (ab 6.8) |

Drei Regeln gelten überall und stehen nicht bei jedem Aufruf:

- Ein ungültiger Zeiger oder ein unbekanntes Handle ergibt `FAPI_ERROR`.
- Scheitert ein Aufruf, weil im Laufwerk kein Medium liegt, ist das
  Ergebnis `FAPI_ERR_NOTREADY`, egal was sonst dort steht.
- Einen Aufruf, den die laufende Version nicht kennt, beantwortet der
  Kernel mit `FAPI_ERROR`.

### Versionen

Hinter der Nummer steht, ab welcher Version es den Aufruf gibt, getrennt
für die beiden Linien: „ab 5.6 / 6.5“ heißt 5.6 auf dem 286 und 6.5 ab dem
386. `DosGetVersion` fragt die laufende Version ab, `FAPI_VERSION` ist die
des SDK. Zahlen wie „ab 6.7“ an einer einzelnen Angabe gelten nur für diese.

### Handles

0, 1 und 2 sind Standardeingabe, -ausgabe und Fehlerausgabe (`STDIN`,
`STDOUT`, `STDERR`) und zeigen auf die Konsole, solange niemand umleitet.
Eigene Handles beginnen bei 3. Dateien, Geräte, Pipes, Laufwerke und
Sockets benutzen dieselben Handles; der Kernel schließt sie beim
Programmende. Wie viele es im ganzen System gibt, legt `FILES=` in der
`CONFIG.SYS` fest (8 bis 255, Vorgabe 20).

Handles, Verzeichnisse und Umgebung gehören dem Prozess, alle seine
Threads teilen sie.

### Pfade und Namen

Pfade haben höchstens 260 Zeichen, Puffer dafür `FAPI_PATHLEN` (261) Byte.
`\` und `/` trennen beide. Lange Namen sieht nur ein Programm, dessen
FX-Kopf sie erlaubt (`mkfx --lfn`, im SDK immer gesetzt); andere bekommen
die 8.3-Namen. Texte und Namen sind in der Codepage der Sitzung (437, 850
oder was `CODEPAGE=` nennt).

### Datum und Uhrzeit

Überall das Format der FAT, je ein Wort: Datum = (Jahr - 1980) << 9 |
Monat << 5 | Tag, Uhrzeit = Stunde << 11 | Minute << 5 | Sekunde / 2.

### Zeit und Warten

Der Systemtakt hat 100 Hz. Fristen und Pausen werden auf 10 ms
aufgerundet. Ein wartendes Programm braucht keine Rechenzeit.

## Programme und Prozesse

### DosGetVersion

`00h` · ab 5.0 / 6.0

- `v = DosGetVersion()`: Haupt << 8 | Neben * 10, 6.7 ist 0646h.

### DosGetArgs

`0Dh` · ab 5.0 / 6.0

- `r = DosGetArgs(buf)`: Befehlszeile ohne den Programmnamen, höchstens
  127 Zeichen, nach `buf` (`FAPI_ARGLEN` = 128 Byte).

Der Text steht so da, wie ihn der Aufrufer schrieb, auch mit Leerzeichen am
Anfang. `word()` aus `util.h` zerlegt ihn und versteht Anführungszeichen.

### DosExit

`03h` · ab 5.0 / 6.0

- `DosExit(rc)`: Programm mit allen Threads beenden, `rc` 0 bis 255
  (`ERRORLEVEL`). Kehrt nicht zurück.

Endet `main` ohne `DosExit`, ist der Rückgabewert 0. Handles, Segmente und
Fenster räumt der Kernel ab. Einen einzelnen Thread beendet
`DosExitThread`.

### DosExecPgm

`0Ch` · ab 5.0 / 6.0

- `r = DosExecPgm(cmd, m)`: `cmd` ist Programm und Argumente in einer
  Zeile, `m` die Startart.

| Startart | Wirkung |
|---|---|
| `EXEC_SYNC` | in dieser Sitzung, der Aufrufer wartet auf das Ende |
| `EXEC_ASYNC` | eigene Sitzung, kommt nach vorn, läuft nebenher |
| `EXEC_BG` | diese Sitzung, läuft nebenher (für Pipes) |
| `EXEC_DETACH` | losgelöst: keine Konsole, Eingabe ist `NUL` |
| `EXEC_WINDOW` | eigene Sitzung im Fenster der Oberfläche (ab 5.6 / 6.6) |
| `EXEC_WINDOW \| EXEC_REMOTE` | ebenso, der Aufrufer zeigt sie anderswo, wie der SSH-Server (ab 6.9) |
| `EXEC_REPLACE` | ersetzt das laufende Programm wie `execve` (ab 5.6 / 6.6) |

Mit `| EXEC_PID` (ab 5.7 / 6.7) liefern `EXEC_ASYNC`, `EXEC_BG` und
`EXEC_DETACH` die PID des Kindes als `EXEC_PIDRET | PID`; auf `EXEC_BG` und
`EXEC_DETACH` kann man dann mit `DosCWait` warten.

- `r = DosExecPgmEnv(cmd, m, env)` (ab 6.8): dasselbe, aber das Kind bekommt
  die Umgebung `env` statt einer Kopie der eigenen. `env` ist ein Block
  `"NAME=WERT\0NAME2=WERT\0\0"` im eigenen Datensegment, höchstens 1.024 Byte
  (`FAPI_ENVSIZE`). Namen macht der Kernel groß.

Ergebnis: 0 = gestartet, bei `EXEC_WINDOW` 8000h | Sitzung. Fehler sind hier
**kleine Zahlen**, `FAPI_FAILED` erkennt sie nicht:

| Fehler | Wert | Grund |
|---|---|---|
| `EXEC_ERR_NOTFOUND` | 1 | Datei nicht gefunden |
| `EXEC_ERR_NOMEM` | 2 | Speicher oder Sitzung fehlt |
| `EXEC_ERR_FORMAT` | 3 | kein ausführbares Programm |
| `EXEC_ERR_NOSLOT` | 4 | alle Programmplätze belegt (`TASKS=`) |
| `EXEC_ERR_DLL` | 5 | eine Bibliothek fehlt oder passt nicht |
| `EXEC_ERR_ENV` | 6 | `DosExecPgmEnv`: Umgebung zu groß oder ohne Ende (ab 6.8) |
| `EXEC_ERR_BOX` | 7 | DOS-Programm: `BOXCODE.BIN` fehlt oder gehört nicht zur `ATDOS.SYS` (ab 6.8) |

Fehlt die Endung, hängt der Kernel `.EXE` an. Den `PATH` durchsucht er
nicht, das ist Sache des Aufrufers. Interne Befehle und Stapeldateien
startet man über den Befehlsinterpreter: `CMD /C befehl`. DOS-Programme
laufen von selbst in einer DOS-Box. Das Kind erbt Umgebung, Verzeichnisse
und Standard-Handles.

```c
/* Befehl ausfuehren und seinen Rueckgabewert liefern, 256 = kein Start */
unsigned starte(const char *cmd)
{
    if (DosExecPgm(cmd, EXEC_SYNC) != 0)
        return 256;
    return DosQChildRC();
}
```

### DosQChildRC

`2Eh` · ab 5.0 / 6.0

- `rc = DosQChildRC()`: Rückgabewert des Kindes, das zuletzt endete.

Ein Programm, das durch Strg+C oder eine Ausnahme endete, liefert 255. Wer
beides unterscheiden muss, ruft `fapi_call(FAPI_QCHILDRC, 1, 0, 0)`: Bit 8
heißt dann „vom System abgebrochen“.

### DosCWait

`75h` · ab 5.7 / 6.7 · `fapios2.h`

- `r = DosCWait(scope, wait, res, ppid, pid)`: wartet auf ein Kind, `pid` 0
  = irgendeins. `wait` ist `DCWW_WAIT` oder `DCWW_NOWAIT`, `scope` bleibt
  unbeachtet. `res[0]` wird 1, wenn das System das Kind abbrach, `res[1]`
  sein Rückgabewert, `*ppid` seine PID.

Das Ergebnis ist eine OS/2-Fehlernummer: 0, 129 = läuft noch (nur
`DCWW_NOWAIT`), 303 = kein solches Kind, 128 = gar kein Kind. Gezählt werden
nur Kinder, die mit `EXEC_BG` oder `EXEC_DETACH` und `EXEC_PID` starteten.
Der Kernel merkt sich höchstens 32 beendete Kinder.

```c
#include "fapios2.h"

/* zwei Programme nebeneinander laufen lassen und auf beide warten */
void beide(const char *a, const char *b)
{
    unsigned short res[2];
    unsigned pid, n = 0;
    if (DosExecPgm(a, EXEC_BG | EXEC_PID) & EXEC_PIDRET)
        n++;
    if (DosExecPgm(b, EXEC_BG | EXEC_PID) & EXEC_PIDRET)
        n++;
    while (n && DosCWait(0, DCWW_WAIT, res, &pid, 0) == 0)
        n--;
}
```

### DosProc

`54h` · ab 5.1 / 6.0

- `r = DosProc(PROC_INFO, i, p)`: Programmplatz `i` (ab 0) nach
  `struct fapi_proc`: Zustand, Art, Sitzung, Elternteil, Größe, Name.
- `r = DosProc(PROC_INFO2, i, p)`: dazu Rechenzeit und Laufzeit
  (`struct fapi_proc2`, ab 5.6 / 6.3).
- `r = DosProc(PROC_INFO3, i, p)`: dazu der Speicher (`struct fapi_proc3`,
  ab 5.6 / 6.5). Bei einer DOS-Box steht ab 6.9 ihr belegter Speicher in
  `alloc_kb` und `p2.p.kb` (vorher 0).
- `r = DosProc(PROC_KILL, i, 0)`: das Programm sofort beenden.
- `r = DosProc(PROC_FILES, i, p)`: das nächste offene Handle oder aktuelle
  Verzeichnis des Programms `i` nach `struct fapi_ofile` (ab 6.8). `i` =
  `OFL_ALL` zählt alle Programme auf, zuletzt mit `pid` `OFL_KERNEL`, was
  dem System gehört. `p->next` vor dem ersten Aufruf auf 0 setzen, danach
  nicht ändern; hinter dem letzten Eintrag kommt `FAPI_ERROR`. `path` ist bei
  Dateien der Ort hinter SUBST und JOIN.

Beim Aufzählen liefert ein freier Platz `state` 0, erst hinter dem letzten
kommt `FAPI_ERROR`. `PROC_KILL` fragt das Programm nicht. Es meldet
`FAPI_ERR_DENIED` für das eigene Programm, dessen Aufrufer und den
Befehlsinterpreter der ersten Sitzung, `FAPI_ERROR` für einen freien Platz.
Dienste aus `RUN=` lassen sich seit 6.8/5.8 ebenfalls beenden.

### DosSetPrty, DosGetPrty

`6Dh` · ab 5.6 / 6.5

- `r = DosSetPrty(p)`: Priorität nach `struct fapi_prty` setzen: `scope`
  (`PRTYS_PROCESS`, `PRTYS_PROCESSTREE`, `PRTYS_THREAD`), `cls` (0 =
  unverändert, `PRTYC_IDLE`, `PRTYC_REGULAR`, `PRTYC_TIMECRITICAL`),
  `delta` -31 bis 31, `id` = Programm oder Thread, FFFFh = eigenes.
- `v = DosGetPrty(p)`: Klasse << 8 | Stufe für `p->id`.

Die höchste Klasse läuft zuerst, darin die höchste Stufe (0 bis 31). Wer
3 s nicht an die Reihe kam, bekommt einmal Rechenzeit. DOS-Boxen bleiben
immer `PRTYC_REGULAR`. `FAPI_ERROR`: unbekannte Nummer oder ungültige Werte.

```c
/* Rechenarbeit im Hintergrund: nur, wenn sonst niemand etwas tut */
void leise(void)
{
    struct fapi_prty p;
    p.scope = PRTYS_PROCESS;
    p.cls = PRTYC_IDLE;
    p.delta = 0;
    p.id = 0xFFFF;
    DosSetPrty(&p);
}
```

### DosShutdown

`1Fh` · ab 5.0 / 6.0

- `DosShutdown(restart)`: System herunterfahren, 0 = anhalten oder
  ausschalten, 1 = neu starten. Kehrt nicht zurück.

Alle Programme mit Handler bekommen `SIG_SHUTDOWN` und haben 5 s Zeit,
danach beendet der Kernel den Rest und schreibt den Cache auf die Platte.

## Threads

Threads gibt es nur auf 6.x. Auf 5.x hat jedes Programm genau einen:
`DosCreateThread`, `DosSuspendThread` und `DosResumeThread` melden dort
`FAPI_ERROR`, `DosThreadSelf` und `DosExitThread` gelten für diesen einen.
Wer auch auf 5.x laufen will, nimmt ein zweites Programm (`DosExecPgm`) oder
Zeitgeber.

### DosCreateThread

`6Bh` · ab 6.5

- `n = DosCreateThread(p)`: startet einen Thread nach `struct fapi_thread`:
  `ip` Einsprung, `cs` 0 = eigenes Codesegment, `sp` Ende des Stapels, `ss`
  0 = Datensegment, `ds` 0 = eigenes Datensegment. Liefert seine Nummer.

Ein Thread teilt mit seinem Prozess Speicher, Handles, Umgebung und
Verzeichnisse; eigen sind Register, Stapel und Koprozessor. Der Stapel ist
Sache des Programms: 1 KB genügt für einfache Arbeit, statisch angelegt.
Liegt er in einem eigenen Segment, ist SS nicht DS, der Code des Threads
braucht dann den Schalter `-zu`. Die Funktion darf **nicht zurückkehren**,
sondern endet mit `DosExitThread`. Signale bekommt nur der erste Thread.

Fehler: `FAPI_ERR_FULL` (kein Programmplatz oder Speicher), `FAPI_ERROR`
(Selektoren ungültig oder AT-DOS 5.x).

```c
static unsigned stapel[512];

void arbeit(void)
{
    /* ... */
    DosExitThread(0);
}

unsigned los(void)
{
    static struct fapi_thread t;
    t.ip = (unsigned)arbeit;
    t.sp = (unsigned)(stapel + 512);
    return DosCreateThread(&t);
}
```

### DosExitThread, DosThreadSelf, DosThreadState

`6Bh` · ab 6.5

- `DosExitThread(rc)`: diesen Thread beenden. Im ersten Thread endet damit
  das ganze Programm mit `rc`.
- `n = DosThreadSelf()`: eigene Nummer.
- `z = DosThreadState(n)`: 0 = beendet oder nicht aus diesem Programm,
  1 = läuft, 2 = wartet auf ein Kind, 3 = wartet, 4 = angehalten.

Auf das Ende eines Threads wartet man besser mit einer Semaphore als mit
einer Schleife über `DosThreadState`.

### DosSuspendThread, DosSuspendThreadReq, DosResumeThread

`6Bh` · ab 6.5

- `r = DosSuspendThread(n)`: anderen Thread des Programms anhalten.
- `r = DosSuspendThreadReq(n)` (ab 6.8): ebenso, wartet der Thread aber
  gerade im Kernel, hält er an, sobald sein Aufruf fertig ist; liefert 0.
- `r = DosResumeThread(n)`: wieder laufen lassen.

`FAPI_ERR_INUSE` (nur `DosSuspendThread`): der Thread wartet gerade oder
steckt im Kernel, später noch einmal versuchen. `FAPI_ERROR`: keine Nummer aus diesem Programm.

### DosYield

`02h` · ab 5.0 / 6.0

- `DosYield()`: den Rest der Zeitscheibe abgeben.

Auf dem 286 (5.x) wechselt das System nur in Aufrufen. Wer dort lange
rechnet, ruft `DosYield` alle paar Hundertstelsekunden. Zum Warten ist
`DosSleep` richtig, eine Schleife aus `DosYield` verbraucht Rechenzeit.

### DosSleep

`04h` · ab 5.0 / 6.0

- `DosSleep(ms)`: 0 bis 65520 ms schlafen, auf 10 ms aufgerundet.

Ein Signal beendet die Pause vorzeitig. Das Ergebnis ist immer 0.

## Speicher

### DosAllocSeg, DosFreeSeg

`06h` · ab 5.0 / 6.0 (`DosFreeSeg`: `07h`)

- `sel = DosAllocSeg(size)`: Segment mit `size` Byte, 0 = 64 KB. Der Inhalt
  ist 0.
- `r = DosFreeSeg(sel)`: wieder abgeben, auch Selektoren aus
  `DosAllocShrSeg`, `DosGetResource`, `VioGetBuf` und `VioGetPhysBuf`.

`FAPI_ERROR`: kein Speicher oder zu viele Segmente (512 je Programm auf 6.x,
auf Rechnern unter 3,5 MB 64). Der Kernel nimmt ganze 4-KB-Seiten, viele
kleine Segmente sind also teuer. Auf 6.x lagert er bei Speichermangel aus.
Zugriff mit einem Fernzeiger:

```c
#include <i86.h>

/* 64 KB holen und mit v fuellen, 0 = kein Speicher */
unsigned char __far *holen(unsigned char v)
{
    unsigned sel = DosAllocSeg(0), i = 0;
    unsigned char __far *p;
    if (FAPI_FAILED(sel))
        return 0;
    p = MK_FP(sel, 0);
    do
        p[i] = v;
    while (++i);
    return p;
}
```

### DosMemInfo

`05h` · ab 5.0 / 6.0

- `r = DosMemInfo(p)`: Speicher des Rechners in KB nach
  `struct fapi_meminfo`.

`total_kb` und `free_kb` sind bei 65535 gekappt, `total_kb32` und
`free_kb32` nicht. Der Plattencache zählt als belegt, gibt auf 6.x aber bei
Bedarf Speicher zurück. Eine ältere Version füllt nur den Anfang der
Struktur: wer die hinteren Felder braucht, löscht sie vorher.

### DosAllocShrSeg, DosGetShrSeg, DosGiveSeg

`69h` · ab 5.6 / 6.5

- `sel = DosAllocShrSeg(n, nm)`: gemeinsames Segment mit `n` Byte (0 =
  64 KB) unter dem Namen `\SHAREMEM\name`, `nm` 0 = ohne Namen.
- `sel = DosGetShrSeg(nm)`: vorhandenes Segment nach Namen.
- `sel = DosGiveSeg(s, t)`: eigenes gemeinsames Segment `s` dem Programm
  `t` (Nummer wie bei `DosProc`) geben. Das Ergebnis gilt **dort** und muss
  dem anderen mitgeteilt werden.

Jedes Programm hat seinen eigenen Selektor auf denselben Speicher. Wer
fertig ist, ruft `DosFreeSeg`, der letzte gibt den Speicher frei. Fehler:
`FAPI_ERR_EXIST` (Name vergeben), `FAPI_ERR_FULL` (kein Speicher oder
Tabelle voll: im System 32 Segmente mit Namen, 192 ohne), `FAPI_ERROR` (Name, Selektor oder Programm unbekannt).
Den Zugriff regelt man mit einer Systemsemaphore.

## Dateien

### DosOpen, DosOpenRW

`0Eh` · ab 5.0 / 6.0

- `h = DosOpen(name)`: vorhandene Datei zum Lesen öffnen.
- `h = DosOpenRW(name)`: zum Lesen und Schreiben, die Stelle ist 0, nichts
  wird gekürzt.

`name` darf auch ein Gerät sein: `CON`, `NUL`, `PRN`, `LPT1` bis `LPT3`,
`AUX`, `COM1` bis `COM9` (`COM5` bis `COM9` ab 6.7), oder das Ende einer
Named Pipe, `\PIPE\name`.

Eine Datei können viele gleichzeitig lesen. Wer schreibt, hat sie allein:

- `FAPI_ERR_INUSE`: beim Lesen schreibt gerade jemand, bei `DosOpenRW` ist
  die Datei überhaupt offen. Bei einer Named Pipe lauscht gerade niemand.
- `FAPI_ERR_DENIED`: `DosOpenRW` auf eine schreibgeschützte Datei.
- `FAPI_ERR_WP`: Datenträger schreibgeschützt (`DosOpenRW`).
- `FAPI_ERROR`: gibt es nicht, ist ein Verzeichnis, oder die Tabelle offener Dateien (`FILES=`)
  ist voll.

Auf Netzlaufwerken kann man die Freigabe selbst wählen:
`fapi_call(FAPI_OPEN, (unsigned)name, OPEN_RW | OPEN_DENYNONE, 0)`
(ab 5.6 / 6.3). Lokal bleibt es bei der Regel oben.

### DosCreate, DosAppend

`18h` · ab 5.0 / 6.0

- `h = DosCreate(name)`: Datei neu anlegen oder auf 0 kürzen.
- `h = DosAppend(name)`: anlegen oder öffnen, die Stelle ist das Dateiende.

Das Handle liest und schreibt. Fehler: `FAPI_ERR_INUSE` (Datei offen),
`FAPI_ERR_DENIED` (schreibgeschützt, Verzeichnis oder reservierter
Gerätename), `FAPI_ERR_FULL`, `FAPI_ERR_WP`, `FAPI_ERROR` (Verzeichnis
fehlt, Name für das Dateisystem ungültig, `FILES=` erschöpft).

### DosRead

`0Fh` · ab 5.0 / 6.0

- `n = DosRead(h, buf, n)`: bis zu `n` Byte lesen, höchstens 7FFFh je
  Aufruf. Liefert die Zahl der gelesenen Byte.

| Handle | Verhalten |
|---|---|
| Datei | weniger als verlangt nur am Ende, dann 0 |
| Konsole | wartet auf eine ganze Zeile (bis 128 Zeichen, mit CR LF); Strg+Z am Anfang oder ein Signal: 0 |
| Pipe | wartet auf das erste Byte; 0 = niemand schreibt mehr |
| Named Pipe | ebenso; im Nachrichtenbetrieb höchstens eine Nachricht |
| COM | wartet bis zu 5 s auf das erste Byte, dann 0 (siehe `DosComCtl`) |
| Socket | wie `NET_RECV` |
| Laufwerk | nur ganze Sektoren |
| `NUL`, Drucker | immer 0 |

Fehler: `FAPI_ERROR` (Lesefehler oder Handle nicht zum Lesen),
`FAPI_ERR_LOCKED` (Netzlaufwerk, ein anderer sperrt den Bereich).

### DosWrite

`19h` · ab 5.0 / 6.0

- `r = DosWrite(h, buf, n)`: bis zu 7FFFh Byte schreiben. Liefert die Zahl
  der geschriebenen Byte.

Weniger als `n` heißt bei einer Datei: Datenträger voll. Auf eine Pipe
wartet der Aufruf, bis alles Platz fand; liest dort niemand mehr, kommt
`FAPI_ERROR`. Drucker und COM warten bis zu 30 s und melden dann
`FAPI_ERR_NOTREADY`. Weitere Fehler: `FAPI_ERR_FULL`, `FAPI_ERR_WP`,
`FAPI_ERR_LOCKED`, `FAPI_ERROR` (nur zum Lesen offen).

Bildschirmausgaben gehen mit `DosWrite(STDOUT, ...)` oder `puts`, damit die
Umleitung des Benutzers wirkt; Zeilenende ist CR LF. `DosWrite` mit 0 Byte
kürzt nicht, dafür gibt es `DosNewSize`.

Festplatten beschreibt der Kernel verzögert, das Ergebnis heißt also nur
„angenommen“. Scheitert das Schreiben später, meldet ab 6.8 der nächste
`DosWrite`, `DosClose` oder `DosBufReset` auf diese Datei einmal
`FAPI_ERR_WRITE`. Dann ist nicht mehr sicher, welche der bisherigen Daten
angekommen sind: die Datei neu schreiben.

### DosReadFar, DosWriteFar

`0Fh` · ab 5.0 / 6.0 · `fapios2.h` (`DosWriteFar`: `19h`)

- `e = DosReadFar(h, buf, cb, pgot)`: wie `DosRead`, aber `buf` ist ein
  Fernzeiger und `cb` darf bis FFFFh gehen.
- `e = DosWriteFar(h, buf, cb, pput)`: ebenso schreiben.

Die Zahl der Byte steht danach in `*pgot` oder `*pput`. Das Ergebnis ist
eine OS/2-Fehlernummer, 0 = in Ordnung. Kam vor einem Fehler schon etwas an,
ist das Ergebnis 0 und erst der nächste Aufruf meldet ihn.

### DosClose

`10h` · ab 5.0 / 6.0

- `r = DosClose(h)`: Handle schließen.

Beim Schreiben das Ergebnis prüfen: erst jetzt steht der
Verzeichniseintrag, und das Dateisystem kann noch `FAPI_ERR_FULL`,
`FAPI_ERR_WP` oder `FAPI_ERR_WRITE` (siehe `DosWrite`) melden; das Handle ist
auch dann zu. `DosClose` auf 0, 1 oder 2 hebt eine Umleitung auf, das Handle
zeigt wieder auf die Konsole.

### DosBufReset

`77h` · ab 6.8

- `r = DosBufReset(h)`: alles zu `h` Geschriebene samt
  Verzeichniseintrag auf den Datenträger bringen, die Datei bleibt offen.
  `h` = `BUFR_ALL` meint alle Dateien des Programms.
- `n = DosBufReset(BUFR_COUNT)`: alles schreiben und den Zähler aller
  Schreibfehler im System liefern (0 bis 7FFFh, mit Umlauf).

0 heißt, die Platte hat alles, auch aus ihrem eigenen Schreib-Cache.
`FAPI_ERR_WRITE`: seit dem Öffnen oder der letzten Meldung ging etwas
verloren. Der Zähler ist für Programme, die ihre Dateien schon geschlossen
haben. Das kostet Plattenzeit, also am Ende einer Arbeit rufen und nicht
nach jedem Satz:

```c
int kopie_da(void (*kopieren)(void))    /* 1 = alles auf der Platte */
{
    unsigned n = DosBufReset(BUFR_COUNT);
    kopieren();
    return DosBufReset(BUFR_COUNT) == n;
}
```

### DosSeek, DosChgFilePtr

`2Ch` · ab 5.0 / 6.0 (`DosChgFilePtr`: ab 5.7 / 6.7, `fapios2.h`)

- `r = DosSeek(h, posp)`: Stelle setzen, `posp` zeigt auf ein
  `unsigned long` ab Dateianfang.
- `e = DosChgFilePtr(h, dist, type, pnew)`: `dist` mit Vorzeichen ab Anfang
  (`type` 0), ab der jetzigen Stelle (1) oder ab dem Ende (2), die neue
  Stelle kommt nach `*pnew`. Ergebnis ist eine OS/2-Fehlernummer.

Eine Stelle hinter dem Ende wird auf das Ende gesetzt, die tatsächliche
steht danach in `*posp`. Verlängern geht mit `DosNewSize`. Bei einem
Laufwerks-Handle muss die Stelle ein Vielfaches der Sektorgröße sein, mit
`DRV_OPEN_LBA` ist sie eine Sektornummer. `FAPI_ERROR`: keine Datei.

```c
/* Groesse einer offenen Datei; die Stelle bleibt, wo sie war */
unsigned long groesse(unsigned h)
{
    struct fapi_fhinfo fh;          /* ab 5.7 / 6.7 */
    if (fapi_call(FAPI_FHINFO, h, (unsigned)&fh, 0))
        return 0;
    return fh.size;
}
```

### DosSetFilePtrL

`78h` · ab 6.10

- `r = DosSetFilePtrL(h, pos2, how)`: wie `DosSeek`, aber mit 64 Bit: `pos2`
  zeigt auf zwei `unsigned long`, unten und oben. `how` 0 zählt ab dem Anfang,
  1 ab der jetzigen Stelle, 2 ab dem Ende (Abstand mit Vorzeichen).

Die neue Stelle steht danach in `pos2`, hinter dem Ende ist es das Ende; mit
`how` 2 und Abstand 0 bekommt man also die Größe. `DosRead` liest ab dort und
zählt über 4 GB weiter. Unter 4 GB geht der Aufruf auf jedem Laufwerk, darüber
nur auf Netzlaufwerken und nur lesend (`DosWrite` liefert `FAPI_ERR_FULL`).
`FAPI_ERROR`: keine Datei, eine Stelle vor dem Anfang, oder die Datei ist
größer, als ihr Dateisystem nennen kann. `DosSeek` bleibt bei 32 Bit und sieht
von einer größeren Datei die ersten 4 GB.

```c
int groesse(unsigned h, unsigned long *g)       /* g[0] unten, g[1] oben */
{
    g[0] = g[1] = 0;
    return !DosSetFilePtrL(h, g, 2);
}
```

### DosNewSize

`52h` · ab 5.1 / 6.0

- `r = DosNewSize(h, szp)`: Größe einer zum Schreiben offenen Datei setzen,
  `szp` zeigt auf ein `unsigned long`. Neues ist mit Nullen gefüllt.

Lag die Stelle hinter dem neuen Ende, steht sie danach auf dem Ende.
Fehler: `FAPI_ERR_FULL`, `FAPI_ERR_WP`, `FAPI_ERROR` (nicht zum Schreiben
offen).

### DosDelete, DosMove

`1Ah` · ab 5.0 / 6.0 (`DosMove`: `1Dh`)

- `r = DosDelete(name)`: eine Datei löschen, keine Platzhalter.
- `r = DosMove(from, to)`: Datei oder Verzeichnis umbenennen oder in ein
  anderes Verzeichnis desselben Laufwerks verschieben.

Fehler: `FAPI_ERR_INUSE` (offen, oder das Verzeichnis ist das aktuelle eines
Programms), `FAPI_ERR_DENIED` (`DosDelete`: schreibgeschützt, versteckt oder
System, erst `DosSetFInfo` rufen), `FAPI_ERR_EXIST` (Ziel gibt es schon),
`FAPI_ERR_FULL`, `FAPI_ERR_WP`, `FAPI_ERROR` (nicht gefunden, `DosDelete`
auf ein Verzeichnis, anderes Laufwerk, Verzeichnis in sich selbst). Über
Laufwerke hinweg kopiert `copy_file` aus `util.h`.

### DosFindEntry

`11h` · ab 5.0 / 6.0

- `r = DosFindEntry(e, n, dir)`: Eintrag Nummer `n` (ab 0) des
  Verzeichnisses `dir` (0 = aktuelles) nach `struct fapi_dirent`: Name,
  Attribut, Größe, Datum, Uhrzeit.

`FAPI_ERROR` heißt: keine weiteren Einträge, oder das Verzeichnis gibt es
nicht. Platzhalter wertet der Aufruf nicht aus, dafür gibt es `match()` in
`util.h`; ganze Bäume läuft `walk_tree()` ab. Unterverzeichnisse haben im
Attribut 10h, `.` und `..` können vorkommen. Wer beim Aufzählen löscht, darf
die Nummer nicht weiterzählen. Mit `n | FIND_SNAME` (ab 5.6 / 6.4) ist der
Puffer ein `struct fapi_dirent_s` mit dem 8.3-Namen dahinter. Mit
`n | FIND_LNAME` (ab 5.8 / 6.8) kommen lange Namen auch dann, wenn das
Programm den Merker für lange Namen nicht trägt.

Symbolische Links auf ext2/ext3/ext4 (ab 6.8) tragen im Attribut
`DIRA_LINK` (40h). Größe und Zeit sind die der Datei, auf die der Link
zeigt. Ein Link auf ein Verzeichnis hat **nicht** das Bit 10h und die Größe
0: Wer einen Baum abläuft, bleibt so im Baum. Ob er auf ein Verzeichnis
zeigt, sagt `is_dir()` aus `util.h`, wohin, sagt `DosReadLink`.

```c
#include "util.h"

/* Summe der Groessen aller .TXT-Dateien */
unsigned long summe(const char *dir)
{
    static struct fapi_dirent e;
    unsigned long s = 0;
    unsigned n;
    for (n = 0; DosFindEntry(&e, n, dir) == 0; n++)
        if (!(e.attr & 0x10) && match(e.name, "*.TXT"))
            s += e.size;
    return s;
}
```

### DosHardLink, DosSymLink, DosReadLink, DosLinkCaps

`76h` · ab 6.8

- `r = DosHardLink(alt, neu)`: zweiter Name für die vorhandene Datei `alt`
  auf demselben Laufwerk. Beide Namen sind danach gleichwertig.
- `r = DosSymLink(ziel, neu)`: legt den symbolischen Link `neu` an. `ziel`
  ist relativ zum Verzeichnis des Links (`..\DATEN`) oder absolut auf
  demselben Laufwerk und muss nicht vorhanden sein.
- `r = DosReadLink(p, buf)`: Ziel des Links `p` nach `buf` (mindestens
  `FAPI_PATHLEN` Byte), mit `\` statt `/`. `\X` meint den Stamm des
  Datenträgers.
- `k = DosLinkCaps(p)`: was sich im Laufwerk des Pfads `p` anlegen lässt,
  Bits `LNKC_HARD` und `LNKC_SYM`; 0 = keine Links (FAT, HPFS, ext4).

`DosOpen`, `DosChDir`, `DosFindEntry` und `DosSetFInfo` folgen symbolischen
Links, `DosDelete`, `DosRmDir` und `DosMove` meinen den Link selbst. Fehler:
`FAPI_ERR_EXIST` (neuen Namen gibt es schon), `FAPI_ERR_DENIED` (harter Link
auf ein Verzeichnis), `FAPI_ERR_FULL`, `FAPI_ERR_WP`, `FAPI_ERROR` (nicht
gefunden, anderes Laufwerk, Dateisystem ohne Links, kein Link).

```c
/* Link anlegen, wo es geht */
int verweis(const char *ziel, const char *neu)
{
    if (!(DosLinkCaps(neu) & LNKC_SYM))
        return 1;                       /* dann eben kopieren */
    return DosSymLink(ziel, neu) ? 2 : 0;
}
```

### DosSetFInfo

`2Fh` · ab 5.0 / 6.0

- `r = DosSetFInfo(p, fi)`: Attribut und Datum einer Datei nach
  `struct fapi_finfo` setzen, `mask` 1 = Attribut, 2 = Datum und Uhrzeit.

Attribute: 01h schreibgeschützt, 02h versteckt, 04h System, 20h Archiv.
Fehler: `FAPI_ERR_INUSE` (Datei offen, dann `DosSetFileInfo` nehmen),
`FAPI_ERR_WP`, `FAPI_ERROR` (nicht gefunden). Lesen kann man die Angaben mit
`DosFindEntry`.

### DosQFileInfo, DosSetFileInfo

`74h` · ab 5.7 / 6.7 · `fapios2.h`

- `e = DosQFileInfo(h, lvl, fs, cb)`: Datum, Größe und Attribut einer
  offenen Datei nach `struct os2_filestatus`, `lvl` 1.
- `e = DosSetFileInfo(h, lvl, fs, cb)`: Datum und Uhrzeit des letzten
  Schreibens setzen, das Dateisystem trägt sie beim Schließen ein.

Ergebnis ist eine OS/2-Fehlernummer: 6 = kein Datei-Handle, 111 = Struktur
zu klein, 124 = anderer Wert für `lvl`. Die drei Datumsangaben sind gleich.
Ohne `fapios2.h` geht dasselbe mit `FAPI_FHINFO` und `struct fapi_fhinfo`,
dort lässt sich auch das Attribut setzen.

### DosFileLock

`5Eh` · ab 6.3

- `r = DosFileLock(h, lk)`: Bereich der Datei nach `struct fapi_lock`
  (`ofs`, `len`) sperren, mit `LOCK_UNLOCK` in `flags` freigeben.

Die Sperre gilt beim Server eines Netzlaufwerks. Lokal ist das Ergebnis
immer 0, denn dort kann ohnehin nur einer schreiben. `FAPI_ERR_LOCKED`: von
einem anderen gesperrt oder beim Freigeben nicht so gesperrt.

### DosDup, DosDup2, DosDupHandle, DosInheritHandle

`27h` · ab 5.0 / 6.0 (`DosDup2`: `26h`)

- `n = DosDup(h)`: zweites Handle auf dieselbe Datei. Bei Pipes und
  Sockeln gilt das Ende erst als geschlossen, wenn die letzte Kopie zu ist.
- `r = DosDup2(h, std)`: Standard-Handle `std` (0 bis 2) auf `h` umlenken,
  `h` FFFFh = zurück auf die Konsole.
- `e = DosDupHandle(h, pnew)`: wie OS/2 (`fapios2.h`), `*pnew` FFFFh = neues
  Handle, sonst das Ziel. Ergebnis ist eine OS/2-Fehlernummer.
- `r = DosInheritHandle(h, on)` (ab 6.8, `CX` = `DUP_INHERIT` oder
  `DUP_NOINHERIT`): Programme, die dieses Programm danach in derselben
  Sitzung mit `DosExecPgm` startet, erben `h` unter derselben Nummer samt
  gemeinsamer Stelle in der Datei. Vorgabe ist aus; `STDIN`, `STDOUT` und
  `STDERR` erben Kinder immer. Ergebnis 0.

Anders als bei MS-DOS hat das Handle aus `DosDup` eine **eigene Stelle** in
der Datei; Dateigröße und Belegung sehen alle Kopien sofort (seit 6.7).
`FAPI_ERROR`: Handle unbekannt oder `FILES=` erschöpft.

```c
/* Ausgabe eines Programms in eine Datei schreiben */
unsigned umgeleitet(const char *cmd, const char *datei)
{
    unsigned r, h = DosCreate(datei);
    if (FAPI_FAILED(h))
        return h;
    DosDup2(h, STDOUT);
    DosClose(h);
    r = DosExecPgm(cmd, EXEC_SYNC);
    DosDup2(0xFFFF, STDOUT);
    return r;
}
```

### DosPipe, DosMakePipe

`28h` · ab 5.0 / 6.0

- `r = DosPipe(hh)`: Pipe anlegen, `hh[0]` ist das Lese-, `hh[1]` das
  Schreibende (zwei Worte).
- `e = DosMakePipe(phr, phw, cb)`: dasselbe wie OS/2 (`fapios2.h`), `cb`
  bleibt unbeachtet.

Der Puffer hat 2 KB, im System gibt es vier solche Pipes. Beide Seiten
müssen gleichzeitig laufen, sonst wartet der Schreiber bei vollem Puffer
ewig. Das eigene Schreibende muss geschlossen sein, sonst sieht der Leser
kein Ende. `FAPI_ERROR`: alle Pipes belegt oder `FILES=` erschöpft. Für
Programme, die sich nicht kennen, gibt es Named Pipes.

### DosQHandType

`2Ah` · ab 5.0 / 6.0

- `t = DosQHandType(h)`: `HT_FILE`, `HT_PIPE` (auch Named Pipes),
  `HT_CONSOLE`, `HT_DRIVE` oder `HT_DEVICE` (Drucker, COM, `NUL`, Socket).

So merkt ein Programm, ob seine Ausgabe auf dem Bildschirm landet, etwa um
nur dann seitenweise anzuhalten.

## Verzeichnisse und Laufwerke

Laufwerke zählen ab 0 = A:. SUBST- und JOIN-Laufwerke löst der Kernel in
Pfaden auf, ein Programm merkt davon nichts.

### DosMkDir, DosRmDir

`1Bh` · ab 5.0 / 6.0 (`DosRmDir`: `1Ch`)

- `r = DosMkDir(p)`: Verzeichnis anlegen, das übergeordnete muss da sein.
- `r = DosRmDir(p)`: leeres Verzeichnis entfernen. `FAPI_ERR_INUSE`, wenn
  darin eine Datei offen ist, ein Programm darin steht oder darunter ein
  Laufwerk eingehängt ist (ebenso `DosMove`).

Fehler: `FAPI_ERR_EXIST` (gibt es schon), `FAPI_ERR_DENIED` (nicht leer oder
reservierter Gerätename), `FAPI_ERR_INUSE` (aktuelles Verzeichnis eines
Programms oder offene Dateien darin), `FAPI_ERR_FULL`, `FAPI_ERR_WP`,
`FAPI_ERROR`.

### DosChDir, DosQCurDir, DosQCurDirD

`14h` · ab 5.0 / 6.0 (`DosQCurDir`, `DosQCurDirD`: `15h`)

- `r = DosChDir(p)`: aktuelles Verzeichnis wechseln. Mit fremdem Laufwerk
  in `p` gilt der Wechsel dort, das aktuelle Laufwerk bleibt.
- `r = DosQCurDir(buf)`: aktuelles Verzeichnis mit Laufwerk, etwa `C:\DOS`.
- `r = DosQCurDirD(d, buf)`: dasselbe für Laufwerk `d`.

`CURDIR_LNAME` in CX (ab 5.8 / 6.8) liefert den langen Pfad auch ohne den
Merker für lange Namen.

Der Puffer braucht `FAPI_CURDIRLEN` (263) Byte. Jeder Prozess hat eigene
Verzeichnisse, für das aktuelle und bis zu vier weitere Laufwerke. Ein Kind
erbt sie; was es ändert, gilt nicht für den Aufrufer. `FAPI_ERROR`: gibt es
nicht.

### DosSelectDisk, DosQCurDisk

`16h` · ab 5.0 / 6.0 (`DosQCurDisk`: `17h`)

- `r = DosSelectDisk(d)`: aktuelles Laufwerk wechseln.
- `d = DosQCurDisk()`: aktuelles Laufwerk.

`FAPI_ERR_NOTREADY`: Diskette, CD oder Wechselplatte fehlt. `FAPI_ERROR`:
kein solches Laufwerk.

### DosFreeSpace, DosFreeSpaceKB, DosFreeSpaceGeo

`1Eh` · ab 5.0 / 6.0 (`DosFreeSpaceKB`: ab 5.6 / 6.3,
`DosFreeSpaceGeo`: ab 6.8)

- `r = DosFreeSpace(d, p)`: freie Byte nach `p` (`unsigned long`), bei 4 GB
  gekappt.
- `r = DosFreeSpaceKB(d, p)`: `p[0]` Byte wie oben, `p[1]` freie KB.
- `r = DosFreeSpaceGeo(d, p)`: 14 Byte, dazu `p[2]` Cluster insgesamt und
  dahinter als `unsigned` die Sektoren je Cluster; beides 0, wenn das
  Laufwerk kein FAT-Laufwerk ist (HPFS, CD, Netz).

### DosQFSInfo

`2Dh` · ab 5.0 / 6.0

- `r = DosQFSInfo(d, fi)`: Dateisystem und Größe nach `struct fapi_fsinfo`.

`fsname` ist `FAT`, `FAT32`, `HPFS`, `ISO9660` und so weiter, `RAW` heißt
nicht formatiert. `flags` nennt mit `FSI_REMOVABLE` Disketten, `FSI_REMDISK`
Wechselplatten, `FSI_READONLY` CDs, `FSI_REMOTE` Netzlaufwerke,
`FSI_NOMEDIA` ein leeres Laufwerk und `FSI_DIRTY`, dass die Platte nicht
sauber abgemeldet war. Ein leeres Laufwerk ist hier kein Fehler.
`FSI_GPT` (ab 6.7): Die Partition liegt auf einer Platte mit GPT; `ptype`
nennt dann nur die Art, 07h heißt Daten (FAT, FAT32 oder HPFS).
`d | QFS_HIDDEN` (ab 6.7) fragt auch nach Laufwerken, die JOIN oder `MOUNT=`
als Verzeichnis eingehängt hat. Der Aufruf sieht nach, ob eine Diskette
eingelegt ist; bei leerem Laufwerk dauert das rund 0,3 s. Wer nur die Art
des Laufwerks wissen will, nimmt `d | QFS_NOPROBE` (ab 6.7): Dann bleibt das
Diskettenlaufwerk in Ruhe, und `fsname`, `sectors` und `FSI_NOMEDIA` nennen
den letzten bekannten Stand. So zählt man die Laufwerke auf:

```c
/* Bit n = Laufwerk 'A' + n gibt es */
unsigned long laufwerke(void)
{
    static struct fapi_fsinfo fi;
    unsigned long m = 0, bit = 1;
    unsigned d;
    for (d = 0; d < 26; d++, bit <<= 1)
        if (DosQFSInfo(d, &fi) == 0)
            m |= bit;
    return m;
}
```

### DosLabel

`31h` · ab 5.0 / 6.0

- `r = DosLabel(d, out, nl)`: Bezeichnung und Seriennummer nach
  `struct fapi_label`; `nl` ist die neue Bezeichnung (bis 11 Zeichen), `""`
  löscht sie, 0 liest nur.

Fehler beim Setzen: `FAPI_ERR_WP`, `FAPI_ERR_FULL`, `FAPI_ERROR` (auch, wenn
das Dateisystem keine kennt).

### DosOpenDrive

`2Bh` · ab 5.0 / 6.0

- `h = DosOpenDrive(d, mode)`: Laufwerk als Ganzes öffnen, für Programme wie
  `CHKDSK`. `DRV_OPEN_READ` liest nur, `DRV_OPEN_LOCK` sperrt es für alle
  anderen und darf schreiben.

Gelesen und geschrieben wird mit `DosRead`, `DosWrite` und `DosSeek` in
ganzen Sektoren, Sektor 0 ist der Bootsektor. Für Laufwerke über 4 GB kommt
`| DRV_OPEN_LBA` (ab 6.0, 5.6) dazu, `DosSeek` zählt dann Sektoren. Nach
`DosClose` liest der Kernel das Laufwerk neu ein.

Fehler: `FAPI_ERR_INUSE` (Dateien offen oder schon gesperrt), `FAPI_ERR_WP`
(Sperre auf einer CD), `FAPI_ERROR`.

Der Kernel schreibt verzögert und in eigener Reihenfolge. `DosWrite` mit
0 Byte auf ein gesperrtes Laufwerk schreibt alles Ausstehende auf die
Platte (ab 6.7) – nötig, wo eine Reihenfolge zählt.

### DosEject

`57h` · ab 5.2 / 6.0

- `r = DosEject(d)`: Medium auswerfen (CD, ZIP, MO).

`FAPI_ERR_INUSE`: Dateien offen. `FAPI_ERR_DENIED`: kein Wechselmedium, oder
der Treiber kann es nicht.

## Umgebung

### DosGetEnv, DosScanEnv

`22h` · ab 5.0 / 6.0

- `n = DosGetEnv(name, buf, n)`: Wert der Variablen `name` nach `buf`,
  höchstens `n` Byte. Liefert die Länge des Werts.
- `e = DosScanEnv(name, pval)`: wie OS/2 (`fapios2.h`), `*pval` zeigt auf
  einen eigenen Puffer, der bis zum nächsten Aufruf gilt. 0 oder 203.

Ist das Ergebnis `n` oder größer, war der Puffer zu klein und der Text ist
gekürzt. Er endet dann mit einem Nullbyte, in älteren Versionen (vor 5.8.1,
6.8.2 und 6.9) **ohne**. Groß- und Kleinschreibung des Namens ist egal.
`FAPI_ERROR`: gibt es nicht.

```c
/* Verzeichnis fuer Zwischendateien, sonst das aktuelle */
void temp(char *buf, unsigned max)
{
    unsigned n = DosGetEnv("TEMP", buf, max);
    if (FAPI_FAILED(n) || n >= max) {
        buf[0] = '.';
        buf[1] = 0;
    }
}
```

### DosSetEnv, DosSetEnvCaller

`23h` · ab 5.0 / 6.0 (`DosSetEnvCaller`: ab 5.6 / 6.3)

- `r = DosSetEnv(entry)`: `"NAME=WERT"` setzen, `"NAME="` löscht.
- `r = DosSetEnvCaller(entry)`: in der Umgebung des Programms, das dieses
  gestartet hat, meist also in `CMD`.

Die Umgebung hat je Programm 1024 Byte, Namen haben höchstens 63 Zeichen.
Kinder erben eine Kopie. `FAPI_ERR_FULL`: kein Platz. `FAPI_ERROR`: kein
Gleichheitszeichen.

### DosEnvEntry

`24h` · ab 5.0 / 6.0

- `n = DosEnvEntry(i, buf, n)`: Eintrag Nummer `i` als `NAME=WERT`, Länge und
  Puffer wie bei `DosGetEnv`, gekürzt aber ohne
  Nullbyte. `FAPI_ERROR` hinter dem letzten.

## Datum, Zeit und Ton des Lautsprechers

### DosGetDateTime, DosSetDateTime

`25h` · ab 5.0 / 6.0 (`DosSetDateTime`: `30h`)

- `r = DosGetDateTime(p)`: `p[0]` Datum, `p[1]` Uhrzeit (FAT-Format, auf 2 s
  genau).
- `r = DosSetDateTime(p)`: Echtzeituhr des Rechners stellen. `FAPI_ERROR`:
  kein gültiges Datum.

```c
/* heute ist der 1. Januar? */
int neujahr(void)
{
    unsigned short p[2];
    DosGetDateTime(p);
    return (p[0] & 0x1FF) == (1 << 5 | 1);
}
```

### DosQTicks

`50h` · ab 5.0 / 6.0

- `t = DosQTicks()`: Systemtakt, 100 je Sekunde, untere 16 Bit.

Der Wert läuft nach 655 s über. Differenzen als `unsigned` rechnen, dann
stimmen sie auch über den Überlauf hinweg. Jeder Wert ist möglich, also nicht
mit `FAPI_FAILED` prüfen.

### DosTimer, DosTimerAsync, DosTimerStart, DosTimerStop

`6Eh` · ab 5.6 / 6.5

- `r = DosTimer(op, p)`: `op` ist `TIMER_ASYNC`, `TIMER_START` oder
  `TIMER_STOP`, `p` zeigt auf `struct fapi_timer`.
- `r = DosTimerAsync(p)`: einmal nach `p->ms` die Semaphore `p->sem`
  freigeben.
- `r = DosTimerStart(p)`: dasselbe regelmäßig alle `p->ms`.
- `r = DosTimerStop(p)`: Zeitgeber `p->ht` beenden.

`sem` muss eine **System**semaphore aus `DosCreateSem` sein. Man setzt sie,
startet den Zeitgeber und wartet mit `DosSemWait`; beim regelmäßigen
Zeitgeber setzt man sie nach jedem Mal neu. `FAPI_ERR_FULL`: alle 16 im
System belegt.

### DosBeep

`61h` · ab 5.6 / 6.4

- `r = DosBeep(hz, ms)`: Ton am PC-Lautsprecher, 37 bis 32767 Hz. Wartet, bis
  er vorbei ist.

## Signale

### DosSetSigHandler

`20h` · ab 5.0 / 6.0

- `r = DosSetSigHandler(fn, mask)`: `fn` für die Signale in `mask` rufen:
  `SIG_BREAK` (Strg+C) und `SIG_SHUTDOWN` (System fährt herunter).

`fn` ist `void fn(unsigned sig)`. Der Kernel stellt ein Signal beim nächsten
Rücksprung aus einem Aufruf zu; ein Programm, das nur rechnet, bekommt es
erst bei seinem nächsten Aufruf. Wartende Aufrufe brechen dafür ab:
`KbdCharIn` und `DosRead` von der Konsole liefern 0, `DosSleep` endet,
Semaphoren, Warteschlangen und Named Pipes melden `FAPI_ERR_INTR`. Nur die
Netzaufrufe warten weiter bis zu ihrer Frist, dort also eine setzen. Der
Handler darf Aufrufe machen; kehrt er zurück, läuft das Programm weiter.

Ohne Handler beendet Strg+C das Programm. Bei `SIG_SHUTDOWN` räumt man auf
und ruft `DosExit`, nach 5 s beendet der Kernel es sonst. Abmelden:
`fapi_call(FAPI_SETSIGHANDLER, 0, 0, 0)`, nicht mit `fn` = 0: dann riefe die
Weiche Adresse 0. Strg+C ganz abschalten (ab 5.6 /
6.5): `fapi_call(FAPI_SETSIGHANDLER, 0, SIG_IGNORE | SIG_BREAK, 0)`.

```c
static volatile char abbruch;

void signal(unsigned sig)
{
    (void)sig;
    abbruch = 1;
}

void zaehle(void)
{
    DosSetSigHandler(signal, SIG_BREAK | SIG_SHUTDOWN);
    while (!abbruch)
        DosSleep(100);
    puts("Ende\r\n");
}
```

### DosShutdownHold

`37h` · ab 5.0 / 6.0

- `r = DosShutdownHold()`: das Herunterfahren aufhalten, solange das Programm
  den Benutzer fragt („Datei speichern?“).

Nur nach `SIG_SHUTDOWN` und mit Handler dafür, sonst `FAPI_ERROR`. Die Sitzung
kommt nach vorn, der Kernel wartet bis zum Programmende.

## Tastatur

### KbdCharIn, KbdPeek

`08h` · ab 5.0 / 6.0 (`KbdPeek`: `09h`)

- `k = KbdCharIn()`: auf eine Taste warten: Zeichen | Scancode << 8.
- `k = KbdPeek()`: die nächste Taste ansehen, ohne sie zu entnehmen und ohne
  zu warten. 0 = keine.

Sondertasten haben das Zeichen 0 oder E0h, `KEY_EXT(zeichen, scancode)`
erkennt beides (wertet seine Argumente mehrfach aus: nur Variablen
übergeben). `KEY_ALT` (3800h) meldet Alt allein gedrückt und
losgelassen. `KbdCharIn` liefert 0, wenn ein Signal ansteht, und
`FAPI_ERR_NOCON` in einem losgelösten Programm. Eine Sitzung im Hintergrund
wartet, bis sie nach vorn kommt. Wer eine umgeleitete Eingabe lesen will,
nimmt `DosRead(STDIN, ...)`.

```c
/* wartet auf Pfeil hoch (-1), Pfeil runter (1) oder Esc (0) */
int richtung(void)
{
    unsigned k;
    unsigned char c, sc;
    for (;;) {
        k = KbdCharIn();
        c = (unsigned char)k;
        sc = (unsigned char)(k >> 8);
        if (k == FAPI_ERR_NOCON || c == 27)
            return 0;
        if (KEY_EXT(c, sc) && sc == 0x48)
            return -1;
        if (KEY_EXT(c, sc) && sc == 0x50)
            return 1;
    }
}
```

### KbdShift

`34h` · ab 5.0 / 6.0

- `m = KbdShift()`: Umschalttasten jetzt: `KBDSHIFT_SHIFT`, `KBDSHIFT_CTRL`,
  `KBDSHIFT_ALT`, `KBDSHIFT_ALTGR`, `KBDSHIFT_SCROLL`, `KBDSHIFT_NUM`,
  `KBDSHIFT_CAPS`.

`fapi_call(FAPI_KBDSHIFT, 1, 0, 0)` liefert den Stand beim Drücken der
zuletzt geholten Taste (ab 5.6 / 6.3).

### KbdRate

`60h` · ab 5.6 / 6.4

- `v = KbdRate(v)`: Wiederholrate setzen, FFFFh = nur fragen. Liefert den
  bisherigen Wert.

Bit 0 bis 4: 0 = 30 je Sekunde bis 31 = 2 je Sekunde; Bit 5 und 6:
Verzögerung 250, 500, 750 oder 1000 ms. Gilt für den ganzen Rechner.

### KbdSetLayout, KbdGetLayout

`12h` · ab 5.0 / 6.0 (`KbdGetLayout`: `13h`)

- `n = KbdSetLayout(p)`: Belegung aus dem Inhalt einer `.KBL`-Datei laden,
  0 = die eingebaute deutsche. Liefert, wie viele Zeichen die Codepage nicht
  hat.
- `r = KbdGetLayout(p)`: 4 Byte Kennung der Belegung.

Gilt für den ganzen Rechner. `FAPI_ERROR`: keine Belegungsdatei.

## Bildschirm (Text)

Jede Sitzung hat einen eigenen Bildschirm mit 80 Spalten. Zeilen und Spalten
zählen ab 0. Normal gehören die oberste und die unterste Bildschirmzeile dem
System, das Programm hat 23 Zeilen; `VioGetRows` nennt die Zahl, sie nie fest
annehmen. Attribut: Vordergrund | Hintergrund << 4, 07h ist hellgrau auf
schwarz.

### VioWrtTTY

`0Ah` · ab 5.0 / 6.0

- `r = VioWrtTTY(s, n)`: `n` Zeichen an der Schreibstelle ausgeben, mit CR,
  LF, Rückschritt, Tabulator, Klingel und Rollen.

Geht immer auf den Bildschirm. Für normale Ausgaben `puts` oder `DosWrite`
nehmen, sonst wirkt keine Umleitung.

### VioWrtStr, VioWrtStrAtt

`01h` · ab 5.0 / 6.0 (`VioWrtStrAtt`: `29h`)

- `r = VioWrtStr(r, c, s)`: Text bis zum Nullbyte ab Zeile `r`, Spalte `c`,
  Attribut 07h.
- `r = VioWrtStrAtt(r, c, s, a)`: ebenso mit Attribut `a`.

Am Zeilenende wird abgeschnitten, die Schreibstelle ändert sich nicht.
`FAPI_ERROR`: Zeile oder Spalte außerhalb.

### VioCls

`0Bh` · ab 5.0 / 6.0

- `VioCls()`: Bildschirm löschen, Schreibstelle nach links oben.

### VioSetCurPos

`33h` · ab 5.0 / 6.0

- `VioSetCurPos(r, c)`: Schreibstelle und Cursor setzen, Zeile FFh schaltet
  den Cursor aus.

Mit `fapi_call(FAPI_VIOSETCURPOS, 0xFFFE, 0, 0)` fragt man die Stelle ab
(ab 5.7 / 6.7): Zeile << 8 | Spalte, Bit 15 = Cursor aus.

### VioSetMode, VioGetRows

`32h` · ab 5.0 / 6.0 (`VioGetRows`: `36h`)

- `n = VioSetMode(full)`: 1 = Vollbild, das Programm bekommt alle Zeilen
  ohne Titel- und Statusleiste; 0 = normal. Liefert die Zahl der Zeilen.
- `n = VioGetRows()`: Zeilen, die das Programm beschreiben kann.

Das Vollbild beginnt mit leerem Schirm. Den Inhalt davor stellt der Kernel
bei `VioSetMode(0)` oder am Programmende wieder her. Mit `VIOSM_KEEP | 1`
(ab 6.8) bleibt danach der Inhalt des Vollbilds bis zur Cursorzeile stehen.

### VioSetLines

`35h` · ab 5.0 / 6.0

- `n = VioSetLines(n)`: Bildschirm der Sitzung auf 25, 43 oder 50 Zeilen
  stellen, 0 = nur fragen. Liefert die Zeilen des Bildschirms.

Löscht den Schirm. `FAPI_ERROR`: keine VGA, andere Zahl oder Vollbild aktiv.

### VioGetBuf, VioShowBuf

`3Dh` · ab 5.0 / 6.0 (`VioShowBuf`: `3Eh`)

- `sel = VioGetBuf()`: Selektor auf den Bildschirmpuffer der Sitzung.
- `VioShowBuf(a, b)`: Zeilen `a` bis `b` auf den Schirm bringen.

Der schnellste Weg für Vollbildprogramme: ein Wort je Zelle, Zeichen |
Attribut << 8, Zeile `r` beginnt bei Byte `r * 160`. Schreiben zeigt noch
nichts, erst `VioShowBuf`; so sieht niemand ein halbes Bild. Der Selektor
gilt bis zum Programmende. `FAPI_ERROR`: kein Segment mehr frei.

```c
#include <i86.h>

/* ganzen Schirm mit einem Zeichen fuellen */
void fuellen(unsigned zelle)
{
    unsigned rows = VioSetMode(1), sel = VioGetBuf(), i;
    unsigned __far *p;
    if (FAPI_FAILED(sel))
        return;
    p = MK_FP(sel, 0);
    for (i = 0; i < rows * 80; i++)
        p[i] = zelle;
    VioShowBuf(0, rows - 1);
}
```

### VioSetAnsi

`4Eh` · ab 5.0 / 6.0

- `v = VioSetAnsi(on)`: ANSI-Folgen in der Ausgabe der Sitzung auswerten:
  1 = ja, 0 = nein, 2 = nur fragen. Liefert den bisherigen Stand.

### VioSetTitle

`62h` · ab 5.6 / 6.4

- `r = VioSetTitle(t)`: Titel der eigenen Sitzung, höchstens 40 Zeichen. 0
  oder `""` zeigt wieder den Programmnamen. `FAPI_ERROR`: zu lang.

### DosGetCp, DosSetCp, DosCpList

`56h` · ab 5.2 / 6.0

- `cp = DosGetCp()`: Codepage der Sitzung, etwa 850.
- `r = DosSetCp(cp)`: umschalten. Es gehen 437 und die in `CODEPAGE=`
  vorbereiteten, sonst `FAPI_ERROR`.
- `cp = DosCpList(i)`: `i`-te vorbereitete Codepage, 0 = Ende.

## Grafik

Grafik braucht eine VGA. Während ein Programm zeichnet, darf der Benutzer die
Sitzung wechseln: der Kernel sichert Bild und Palette, das Programm zeichnet
im Hintergrund in den Puffer weiter. Am Programmende stellt er den Textmodus
wieder her. Fenster und Menüs bietet die Oberfläche (`atgui.h`), diese
Aufrufe sind für Spiele und Vollbildgrafik.

### VioSetGfx

`3Fh` · ab 5.0 / 6.0

- `r = VioSetGfx(m)`: 13h = 320 x 200 mit 256 Farben, 12h = 640 x 480 mit 16,
  `VIO_MODEX` = 320 x 240 mit 256 Farben und zwei Seiten, 0 = Text.

`FAPI_ERROR`: keine VGA, anderer Modus oder kein Speicher für die Sicherung.
Textausgaben im Grafikmodus erscheinen erst nach der Rückkehr.

### VioGetPhysBuf

`40h` · ab 5.0 / 6.0

- `sel = VioGetPhysBuf()`: Selektor auf das Bild.

| Modus | Aufbau |
|---|---|
| 13h | Punkt (x, y) ist Byte y * 320 + x |
| 12h | vier Ebenen zu 38.400 Byte, Byte y * 80 + x / 8, Bit 7 ist links |
| `VIO_MODEX` | Ebene x & 3, Byte Seite + y * 80 + x / 4, Seite 1 ab 19200 |
| VESA | 64 KB des Bildes, `VioSetPlane` wählt welche |

Den Selektor nur einmal holen, der Kernel biegt ihn beim Sitzungswechsel
selbst um; ein zweiter Aufruf macht den ersten ungültig. `FAPI_ERROR`:
kein Grafikmodus.

```c
#include <i86.h>

/* Punkte in 13h, dann auf eine Taste warten */
void punkte(void)
{
    unsigned char __far *bild;
    unsigned sel, i;
    if (VioSetGfx(0x13))
        return;
    sel = VioGetPhysBuf();
    if (!FAPI_FAILED(sel)) {
        bild = MK_FP(sel, 0);
        for (i = 0; i < 64000U; i++)
            bild[i] = (unsigned char)(i / 320);
        KbdCharIn();
    }
    VioSetGfx(0);
}
```

### VioSetPlane, VioDirect

`42h` · ab 5.0 / 6.0 (`VioDirect`: ab 5.6 / 6.6)

- `r = VioSetPlane(p)`: 12h und Mode X: Ebene 0 bis 3 zum Lesen und
  Schreiben; VESA: Nummer des 64-KB-Abschnitts.
- `r = VioDirect(g)`: nur 12h, Direktzeichnen mit `struct fapi_gdir`: vorn
  gehören dem Programm die Ports 3C4h, 3C5h, 3CEh und 3CFh und der ganze
  Bildspeicher.

`VioSetPlane` liefert 1, wenn das Bild bei einem Sitzungswechsel verloren
ging (nur nach `VESA_SETNS`): alles neu zeichnen. `FAPI_ERROR`: falsche
Nummer, kein passender Modus oder, nach `VESA_SETNS`, die Sitzung ist im
Hintergrund.

Beim Direktzeichnen setzt das Programm `busy` für die Dauer jeder
Zeichenoperation; steht danach `lost` auf 1, zeichnet es das Bild neu. Im
Hintergrund hält der erste Portzugriff das Programm an, bis die Sitzung
wieder vorn ist. Vor `VioDirect` muss `VioGetPhysBuf` gerufen sein.

### VioSetPage

`45h` · ab 5.0 / 6.0

- `r = VioSetPage(p)`: Mode X: Seite 0 oder 1 zeigen. Wartet vorn auf den
  Strahlrücklauf, danach kann man in die andere zeichnen.

### VioSetPal

`41h` · ab 5.0 / 6.0

- `r = VioSetPal(f, n, p)`: `n` (1 bis 256) Farben ab Nummer `f` setzen, je
  drei Byte Rot, Grün, Blau von 0 bis 63.

### VioVesa

`53h` · ab 5.6 / 6.0

- `r = VioVesa(VESA_MODE, n, p)`: `n`-ter brauchbarer Modus nach
  `struct fapi_vesamode`: Nummer, Breite, Höhe, Byte je Zeile, Farbtiefe.
- `r = VioVesa(VESA_SET, n, p)`: Modus mit der Nummer `n` einstellen.
- `r = VioVesa(VESA_SETNS, n, p)`: ebenso, aber ohne Sicherung beim
  Sitzungswechsel (ab 5.6 / 6.6). Spart Speicher, dafür muss das Programm
  neu zeichnen können.

Danach wie 13h: `VioGetPhysBuf` liefert ein Fenster von 64 KB, `VioSetPlane`
wählt den Abschnitt, `VioSetPal` gilt bei 8 Bit, `VioSetGfx(0)` beendet.
`FAPI_ERROR`: keine weiteren Modi, keine VESA-Karte oder kein Speicher.

## Maus

### MouOpen, MouReadEvent

`38h` · ab 5.0 / 6.0 (`MouReadEvent`: `39h`)

- `n = MouOpen()`: Ereignisse für diese Sitzung einschalten. Liefert die Zahl
  der Tasten, 0 = keine Maus.
- `r = MouReadEvent(e, w)`: nächstes Ereignis: 0 = `e` ist gefüllt, 1 =
  keins.

`w` ist `MOU_WAIT` (warten, ein Signal beendet es mit 1), `MOU_XY` (`x`, `y`
in Punkten, 8 Byte) und `MOU_TIME` (ab 5.6 / 6.6, dazu der Takt des
Eintreffens, `struct fapi_mouevtime`), auch zusammen. `MOU_PEEK` (ab 5.6.1 /
6.6.1) liefert das neueste Ereignis und lässt es in der Warteschlange. Ohne `MOU_XY` schreibt
der Aufruf nur 4 Byte. `buttons` nennt die gedrückten Tasten `MOU_LEFT`,
`MOU_RIGHT`, `MOU_MIDDLE`; `row` und `col` sind Zellen, `row` FFh liegt
außerhalb. `wheel` (ab 6.8, nur mit `MOU_XY`) nennt die Rasten des Mausrads
seit dem letzten Ereignis, > 0 abwärts; ältere Versionen liefern 0. `MouOpen` meldet `FAPI_ERR_NOCON` in einem losgelösten Programm.

Wer Maus **und** Tastatur bedient, fragt beide ohne Warten ab und schläft
dazwischen:

```c
/* 1 = Taste (in *k), 2 = Mausereignis (in *e) */
int warte(unsigned *k, struct fapi_mouevent *e)
{
    for (;;) {
        if ((*k = KbdPeek()) != 0) {
            *k = KbdCharIn();
            return 1;
        }
        if (MouReadEvent(e, MOU_XY) == 0)
            return 2;
        DosSleep(10);
    }
}
```

### MouShowPtr

`3Ah` · ab 5.0 / 6.0

- `MouShowPtr(on)`: 1 = Zeiger zeigen, 0 = verbergen. Nach `MouOpen` ist er
  aus.

In 12h, 13h und Mode X zeichnet ihn der Kernel ins Bild: vor dem Zeichnen
verbergen, danach zeigen. Ab 5.7 / 6.7 stellt `fapi_call(FAPI_MOUSHOWPTR,
MOU_ACCEL, wert, 0)` die Beschleunigung ein, `MOU_ISFG` fragt, ob die eigene
Sitzung vorn ist. Ab 6.8 versetzt `fapi_call(FAPI_MOUSHOWPTR, MOU_SETXY, x, y)`
den Zeiger.

## Zwischenablage

### DosClipPut, DosClipGet

`3Bh` · ab 5.0 / 6.0 (`DosClipGet`: `3Ch`)

- `n = DosClipPut(sel, off, n)`: Text ablegen. Liefert die gespeicherte
  Länge, höchstens `CLIP_MAX` (16384).
- `n = DosClipGet(sel, off, n)`: Text holen, höchstens `n` Byte. Liefert die
  Länge des **ganzen** Inhalts, 0 = leer.

`sel` 0 ist das eigene Datensegment. Es ist nur Text ohne Nullbyte am Ende,
Zeilenende CR LF oder LF. Die Ablage gilt für alle Sitzungen; Programme der
Oberfläche haben dafür eigene Aufrufe (`GuiOpenClipboard`).

## Programme verständigen sich

Alle Fristen in diesem Abschnitt sind `unsigned long` in ms: FFFFFFFFh =
ohne Ende, 0 = nur nachsehen. Namen beginnen mit `\SEM\`, `\SHAREMEM\`,
`\PIPE\` oder `\QUEUES\`; Groß- und Kleinschreibung ist egal.

### DosCreateSem, DosOpenSem, DosCloseSem

`68h` · ab 5.6 / 6.5

- `r = DosCreateSem(p, nm)`: Systemsemaphore mit dem Namen `nm` anlegen, ihre
  Kennung kommt nach `p->sem` (`struct fapi_sem`). `p->ms` ist hier 0 oder
  `SEM_EXCL`: solange sie jemandem gehört, setzt und löscht nur er sie.
- `r = DosOpenSem(p, nm)`: vorhandene öffnen.
- `r = DosCloseSem(p)`: abgeben, der letzte löscht sie.

Fehler: `FAPI_ERR_EXIST` (Name vergeben), `FAPI_ERR_FULL` (32 im System),
`FAPI_ERR_INUSE` (`DosCloseSem`: sie gehört dem Aufrufer noch), `FAPI_ERROR`
(kein gültiger Name, gibt es nicht).

Innerhalb eines Programms braucht man das alles nicht: eine **RAM-Semaphore**
ist ein `unsigned long` mit dem Anfangswert 0 (frei), `sem` ist der
Fernzeiger darauf.

### DosSemRequest, DosSemClear, DosSemSet, DosSemWait, DosSemSetWait

`68h` · ab 5.6 / 6.5

- `r = DosSemRequest(p)`: warten, bis sie frei ist, und nehmen.
- `r = DosSemClear(p)`: freigeben, Wartende laufen weiter.
- `r = DosSemSet(p)`: auf belegt setzen, ohne zu warten.
- `r = DosSemWait(p)`: warten, bis sie frei ist, ohne sie zu nehmen.
- `r = DosSemSetWait(p)`: setzen und dann warten.

`Request` und `Clear` schützen gemeinsame Daten, `Set` und `Wait` melden ein
Ereignis. Eine Systemsemaphore zählt mit: wer sie zweimal nimmt, gibt sie
zweimal frei. Liefert `DosSemRequest` bei ihr 1 statt 0, hat man sie, aber
der Vorbesitzer endete mittendrin; die Daten können halb fertig sein.

Fehler: `FAPI_ERR_TIMEOUT` (Frist `p->ms` um), `FAPI_ERR_INTR` (Signal),
`FAPI_ERR_DENIED` (`SEM_EXCL`, gehört einem anderen), `FAPI_ERROR` (Kennung
ungültig). Jeder Thread braucht seine eigene `struct fapi_sem`.

```c
static unsigned long sperre;            /* RAM-Semaphore, 0 = frei */
static unsigned zaehler;

void erhoehen(void)
{
    struct fapi_sem s;
    s.sem = (unsigned long)(void __far *)&sperre;
    s.ms = 0xFFFFFFFFUL;
    while (DosSemRequest(&s) == FAPI_ERR_INTR)
        ;                               /* Signal: erneut anstellen */
    zaehler++;
    DosSemClear(&s);
}
```

### DosMuxSemWait

`68h` · ab 5.6 / 6.5

- `r = DosMuxSemWait(m)`: warten, bis eine von `m->n` (höchstens 16)
  Semaphoren frei ist, `m->index` nennt sie (`struct fapi_muxsem`).

Nimmt sie nicht. Fehler wie bei `DosSemWait`.

### DosQueue und die Namen von OS/2

`6Ch` · ab 5.6 / 6.5

- `r = DosQueue(op, q, nm)`: Warteschlange nach `struct fapi_queue`, `op`
  ist `QUEUE_*`. Dasselbe unter den Namen von OS/2:
- `r = DosCreateQueue(q, nm)`: anlegen, `q->order` ist `QUE_FIFO`, `QUE_LIFO`
  oder `QUE_PRIORITY`. Kennung kommt nach `q->hq`.
- `r = DosOpenQueue(q, nm)`: vorhandene zum Schreiben öffnen, `q->pid` nennt
  den Besitzer.
- `r = DosWriteQueue(q)`: Eintrag aus `request`, `len`, `data`, `prty`
  anhängen.
- `r = DosReadQueue(q)`: Eintrag holen, `elem` 0 = der erste. Frist `ms`.
- `r = DosPeekQueue(q)`: ebenso, aber der Eintrag bleibt; `elem` nennt ihn
  für den nächsten Aufruf. Gibt es ihn dann nicht mehr: `FAPI_ERROR`.
- `r = DosPurgeQueue(q)`: alle Einträge verwerfen.
- `r = DosCloseQueue(q)`: schließen, beim Besitzer verschwindet sie.
- `n = DosQueryQueue(q)`: Zahl der Einträge.

Lesen, ansehen und leeren darf nur das Programm, das sie angelegt hat. Ein
Eintrag trägt einen Fernzeiger, die Daten kopiert der Kernel **nicht**; sie
liegen in einem gemeinsamen Segment. Ist sie leer, kommt mit `ms` 0
`FAPI_ERR_AGAIN`, sonst nach der Frist `FAPI_ERR_TIMEOUT`. Weitere Fehler:
`FAPI_ERR_FULL` (64 Einträge oder 24 Schlangen im System), `FAPI_ERR_EXIST`,
`FAPI_ERR_INTR`, `FAPI_ERROR`.

### DosMakeNmPipe, DosConnectNmPipe, DosDisConnectNmPipe

`6Ah` · ab 5.6 / 6.5

- `h = DosMakeNmPipe(nm, fl)`: Named Pipe `\PIPE\name` anlegen, `fl` 0 =
  Bytestrom, `NP_MSG` = Nachrichten (bis 2046 Byte). Ab 6.8 dazu
  `NP_INBOUND` (nur Kunde -> Diener), `NP_OUTBOUND` (nur Diener -> Kunde) und
  `n << 8` = höchstens `n` Instanzen dieses Namens (`FAPI_ERR_INUSE`).
- `r = DosConnectNmPipe(h)`: warten, bis ein Kunde öffnet.
- `r = DosDisConnectNmPipe(h)`: Kunden abhängen, ungelesene Daten sind weg.

Der Diener legt an, verbindet, liest und schreibt mit `DosRead` und
`DosWrite`, trennt und verbindet wieder. Für mehrere Kunden zugleich legt er
mehrere mit demselben Namen an, am besten mit je einem Thread. Der Kunde
öffnet mit `DosOpen`. Jede Richtung hat 2 KB Puffer.

Fehler: `FAPI_ERR_FULL` (8 im System), `FAPI_ERR_INTR`, `FAPI_ERROR` (falscher
Name, falsche Seite, oder der Kunde war schon wieder weg).

```c
/* Diener: jede Nachricht gross zurueckschicken */
#include "util.h"

void diener(void)
{
    static char b[256];
    unsigned h, n, i;
    h = DosMakeNmPipe("\\PIPE\\GROSS", NP_MSG);
    if (FAPI_FAILED(h))
        return;
    while (DosConnectNmPipe(h) != FAPI_ERR_INTR) {
        while ((n = DosRead(h, b, sizeof(b))) != 0 && !FAPI_FAILED(n)) {
            for (i = 0; i < n; i++)
                b[i] = up(b[i]);
            DosWrite(h, b, n);
        }
        DosDisConnectNmPipe(h);
    }
    DosClose(h);
}
```

### DosQNmPipeState

`6Ah` · ab 6.8

- `r = DosQNmPipeState(h, s)`: Betriebsart dieser Seite setzen und alles über
  die Instanz abfragen, `s` zeigt auf `struct fapi_npstate`.

| Feld | Bedeutung |
|---|---|
| `mask` | was gesetzt wird: `NPX_MODE` (`mode`), `NPX_MS` (`ms`), 0 = nur fragen |
| `mode` | `NPM_NOWAIT` = nie warten, `NPM_BYTES` = Nachrichten als Bytestrom lesen |
| `ms` | Vorgabefrist, gilt für `DosWaitNmPipe` mit `NPW_DEFAULT` |
| `side`, `flags`, `inst` | 0 Diener / 1 Kunde, `NP_*` von `DosMakeNmPipe`, Instanzen des Namens |
| `state`, `rest` | `NPS_*`, Rest der angelesenen Nachricht |
| `bufsize`, `name` | Puffer je Richtung; Puffer für den Namen (`FAPI_PATHLEN` Byte) oder 0 |
| `data` | Nutzbyte zum Lesen, ohne die Längenwörter der Nachrichten |

Mit `NPM_NOWAIT` melden `DosRead` und `DosConnectNmPipe` `FAPI_ERR_AGAIN`,
wenn noch nichts da ist, und `DosWrite` nimmt nur, was in den Puffer passt.
Fehler: `FAPI_ERROR` (keine Named Pipe oder vom Diener getrennt).

```c
/* nachsehen, ob schon jemand verbunden ist, ohne zu warten */
unsigned schon_da(unsigned h)
{
    struct fapi_npstate s;
    s.mask = NPX_MODE;
    s.mode = NPM_NOWAIT;
    s.name = 0;
    if (DosQNmPipeState(h, &s))
        return 0;
    return DosConnectNmPipe(h) == 0;
}
```

### DosWaitNmPipe, DosTransactNmPipe, DosCallNmPipe, DosPeekNmPipe

`6Ah` · ab 5.6 / 6.5

- `r = DosWaitNmPipe(nm, pms)`: warten, bis die Pipe einen Kunden annimmt,
  `pms` zeigt auf die Frist.
- `r = DosTransactNmPipe(h, t)`: Nachricht senden und Antwort lesen nach
  `struct fapi_nptrans`.
- `r = DosCallNmPipe(nm, c)`: dasselbe samt Öffnen und Schließen nach
  `struct fapi_npcall`.
- `r = DosPeekNmPipe(h, p)`: nachsehen, was da ist, ohne es zu entnehmen
  (`struct fapi_nppeek`), dazu der Zustand `NPS_*`.

`DosTransactNmPipe` und `DosCallNmPipe` gehen nur mit `NP_MSG`. Fehler:
`FAPI_ERR_INUSE` (mit Frist 0: gerade besetzt), `FAPI_ERR_TIMEOUT`,
`FAPI_ERR_INTR`, `FAPI_ERROR` (Name unbekannt, Gegenseite weg).

```c
/* Kunde des Dieners oben: Laenge der Antwort oder Fehler */
unsigned frage(const char *was, unsigned n, char *antwort, unsigned max)
{
    struct fapi_npcall c;
    unsigned r;
    c.ms = 2000;
    c.t.wbuf = (unsigned)was;
    c.t.wn = n;
    c.t.rbuf = (unsigned)antwort;
    c.t.rn = max;
    r = DosCallNmPipe("\\PIPE\\GROSS", &c);
    return r ? r : c.t.got;
}
```

## Bibliotheken und Ressourcen

### DosLoadModule, DosFreeModule

`67h` · ab 5.6 / 6.5

- `r = DosLoadModule(nm, ph)`: DLL (NE-Format) laden, ihre Kennung kommt nach
  `*ph`.
- `r = DosFreeModule(h)`: wieder abgeben, der letzte entlädt sie.

Ein Name ohne Pfad (`FOO`) sucht `FOO.DLL` im aktuellen Verzeichnis, beim
Programm, in `\DOS\SYSTEM` und in `\DOS`. Fehler: `FAPI_ERROR` (nicht
gefunden, keine DLL oder eine von ihr gebrauchte fehlt), `FAPI_ERR_FULL`,
`FAPI_ERR_DENIED` (ihre Startroutine meldete einen Fehler).

### DosGetProcAddr

`67h` · ab 5.6 / 6.5

- `r = DosGetProcAddr(q)`: Einsprung nach `struct fapi_procaddr`: `mod` ist
  die Kennung, `ord` die Ordinalzahl oder 0 für den Namen in `name`. Ergebnis
  in `sel` und `off`.

```c
#include <i86.h>
#include "util.h"

typedef void (__far __pascal *fn_t)(void);

/* Funktion "name" aus der DLL dll, 0 = nicht da */
fn_t hole(const char *dll, const char *name)
{
    static struct fapi_procaddr q;
    if (DosLoadModule(dll, &q.mod))
        return 0;
    q.ord = 0;
    scopy(q.name, name, sizeof(q.name));
    if (DosGetProcAddr(&q))
        return 0;
    return (fn_t)MK_FP(q.sel, q.off);
}
```

### DosGetModHandle, DosGetModName

`65h` · ab 5.6 / 6.4 (`DosGetModName`: `67h`, ab 5.6 / 6.5)

- `h = DosGetModHandle(nm)`: Kennung einer schon geladenen DLL, 0 = nicht
  geladen.
- `r = DosGetModName(h, b)`: voller Pfad nach `b` (`FAPI_PATHLEN` Byte).
  Kennung 0 ist das eigene Programm, bei FX-Programmen ab 6.10. So findet ein
  Programm Hilfe-, Symbol- und Einstellungsdateien, die neben ihm liegen.
  `FAPI_ERROR`: ältere Version, oder das Programm läuft unter DOS bzw. in der
  DOS-Box – dann im aktuellen Verzeichnis suchen.

### DosGetResource

`64h` · ab 5.6 / 6.4

- `sel = DosGetResource(h, ty, id)`: Ressource einer DLL (oder, mit 0, des
  eigenen NE-Programms) als neues Segment, Typ und Kennung sind Zahlen.

`DosFreeSeg` gibt sie frei. `FAPI_ERROR`: nicht vorhanden. FX-Programme haben
keine Ressourcen dieser Art.

## Ton

Alle Aufrufe dieses Abschnitts haben die Nummer 4Fh und liefern `FAPI_ERROR`,
wenn kein Tontreiber geladen ist. Zu hören ist das Programm der Sitzung im
Vordergrund, sonst das zuletzt geöffnete; die anderen laufen stumm im selben
Tempo weiter.

### AudOpen, AudWrite, AudDrain, AudClose

`4Fh` · ab 5.0 / 6.0

- `r = AudOpen(f)`: Wiedergabe im Format `struct fapi_audfmt` öffnen: `rate`,
  `channels` 1 oder 2, `bits` 8 (ohne Vorzeichen) oder 16 (mit).
- `n = AudWrite(b, n)`: Daten abspielen. Wartet, bis sie im Puffer der Karte
  sind, nicht, bis sie zu hören waren.
- `r = AudDrain()`: warten, bis alles gespielt ist.
- `r = AudClose()`: schließen, Rest verwerfen.

`bits | AUD_SMALL` nimmt einen kurzen Puffer für Spiele. Ein zweites
`AudOpen` schließt die eigene Wiedergabe zuerst. `FAPI_ERR_INUSE`: alle
Plätze belegt. `FAPI_ERROR`: Format geht nicht.

```c
/* 8 Bit, mono, 11025 Hz abspielen */
void spiele(const unsigned char *b, unsigned n)
{
    struct fapi_audfmt f;
    f.rate = 11025;
    f.channels = 1;
    f.bits = 8;
    if (AudOpen(&f))
        return;
    AudWrite(b, n);
    AudDrain();
    AudClose();
}
```

### AudRecOpen, AudRead, AudRecClose

`4Fh` · ab 5.6 / 6.6

- `r = AudRecOpen(f)`: Aufnahme im Format `f` beginnen.
- `n = AudRead(b, n)`: aufgenommene Daten holen, wartet auf die ersten. 0 =
  die Karte liefert nichts.
- `n = AudRecClose()`: beenden. Liefert die Zahl der verlorenen Abschnitte.

Nur, wenn `AudCaps` das Bit `AUDCAP_REC` nennt. Im ganzen System nimmt einer
auf (`FAPI_ERR_INUSE`), solange ist keine Wiedergabe zu hören. Die Quelle
wählt der Mischer.

### AudMidiInOpen, AudMidiRead, AudMidiInClose

`4Fh` · ab 6.8

- `r = AudMidiInOpen()`: den MIDI-Eingang der Karte öffnen.
- `n = AudMidiRead(b, n)`: empfangene Bytes holen, wartet nie (0 = nichts
  da). Der Treiber puffert 512 Byte, das sind bei vollem Strom 160 ms.
- `n = AudMidiInClose()`: schließen. Liefert die Zahl der Bytes, die verloren
  gingen, weil das Programm zu langsam las.

Nur, wenn `AudCaps` das Bit `AUDCAP_MIDIIN` nennt. Ein Programm zur Zeit
(`FAPI_ERR_INUSE`). Es kommen die rohen MIDI-Bytes, auch mit laufendem
Status und Echtzeitbytes (F8h bis FFh) mitten in einer Nachricht.

### AudCaps, AudInfo, AudMixer

`4Fh` · ab 5.0 / 6.0

- `m = AudCaps()`: was die Karte kann: `AUDCAP_PCM`, `AUDCAP_OPL2`,
  `AUDCAP_OPL3`, `AUDCAP_MPU401`, `AUDCAP_AWE`, `AUDCAP_REC`,
  `AUDCAP_MIDIIN`.
- `r = AudInfo(b)`: Name der Karte (64 Byte).
- `v = AudMixer(c, v)`: Regler `AUDMIX_*` auf 0 bis 100 stellen, FFFFh fragt
  nur. Liefert den Wert, `FAPI_ERROR` ohne diesen Regler.

`AudCaps` liefert ohne Treiber `FAPI_ERROR`, in dem alle Bits gesetzt sind:
erst `FAPI_FAILED` prüfen.

### FmOpen, FmWrite, FmClose

`4Fh` · ab 5.0 / 6.0

- `r = FmOpen()`: FM-Synthese (OPL2, OPL3) öffnen.
- `r = FmWrite(r, n)`: bis zu 512 Register setzen (`struct fapi_fmreg`).
- `r = FmClose()`: schließen.

Der Kernel merkt sich die Register je Programm. `FAPI_ERR_INUSE`: alle Plätze
belegt, `FAPI_ERROR`: kein OPL oder nicht offen.

### MidiOpen, MidiWrite, MidiClose

`4Fh` · ab 5.0 / 6.0

- `r = MidiOpen()`: MIDI-Ausgang (MPU-401 oder AWE32) öffnen.
- `r = MidiWrite(b, n)`: rohe MIDI-Bytes senden, sofort. Für den Takt sorgt
  das Programm.
- `r = MidiClose()`: schließen, alle Noten aus.

Fehler wie bei `FmOpen`.

### AweCmd

`4Fh` · ab 5.0 / 6.0

- `r = AweCmd(b, n)`: Klangbank in eine AWE32 laden: `struct fapi_awecmd`,
  dahinter die Daten.

Reihenfolge: `AWE_INFO`, `AWE_RESET`, `AWE_SAMPLE`, `AWE_ZONES`,
`AWE_PRESETS`, `AWE_DONE`. Danach spielt `MidiWrite` diese Bank.

Ab 6.8: `AWE_NAME` merkt sich den Namen der Bank, `AWE_STATUS` füllt
`struct fapi_awestat` (Speicher der Karte, geladene Bank).

### DosCdAudio

`72h` · ab 5.6 / 6.6

- `r = DosCdAudio(d, fn, p)`: Audio-CD in Laufwerk `d` steuern: `CDA_TOC`,
  `CDA_PLAY`, `CDA_PAUSE`, `CDA_RESUME`, `CDA_STOP`, `CDA_STATUS`,
  `CDA_CLOSE`, mit `struct fapi_cdaudio`.

`CDA_PLAY` spielt ab Block `a` bis vor Block `b`, 75 Blöcke sind eine Sekunde.
`CDA_TOC` und `CDA_STATUS` schreiben die Antwort des Laufwerks nach `buf`,
Aufbau in `fapi_abi.h`. Fehler: `FAPI_ERR_DENIED` (kein CD-Laufwerk oder kann
kein Audio), `FAPI_ERR_NOTREADY` (keine CD).

## Netz

### DosNet

`5Bh` · ab 5.5 / 6.2

- `r = DosNet(fn, p, n)`: Netzaufruf `fn` (`NET_*`) mit dem Parameterblock
  `p`, `n` ist dessen Größe.

Ohne `TCPIP.SYS` kommt immer `FAPI_ERR_NONET`. Adressen sind stets 16 Byte,
IPv4 als `::ffff:a.b.c.d`; in `struct fapi_sockaddr` steht IPv4 dagegen in
`a4`. Der Port dort ist in Netzbytefolge (hohes Byte zuerst), überall sonst
in der des Rechners.

Sockets sind Handles: `DosRead`, `DosWrite` und `DosClose` gehen auch.

| Aufruf | Block | Wirkung |
|---|---|---|
| `NET_SOCKET` | `fapi_socket` | Handle; `SOCK_STREAM` = TCP, `SOCK_DGRAM` = UDP; Mitschnitt siehe unten |
| `NET_BIND` | `fapi_sockio` | eigene Adresse, Port 0 = irgendeiner |
| `NET_CONNECT` | `fapi_sockio` | verbinden, `timeout` 0 = 30 s |
| `NET_LISTEN` | `fapi_sockio` | auf Verbindungen lauschen, `len` = Warteplätze |
| `NET_ACCEPT` | `fapi_sockio` | nächste annehmen: neues Handle |
| `NET_SEND`, `NET_SENDTO` | `fapi_sockio` | senden, liefert die Byte |
| `NET_RECV`, `NET_RECVFROM` | `fapi_sockio` | empfangen; 0 = Gegenseite ist fertig |
| `NET_SHUTDOWN` | `fapi_sockio` | `len` 0 lesen, 1 schreiben, 2 beides beenden |
| `NET_GETNAME`, `NET_GETPEER` | `fapi_sockio` | eigene oder fremde Adresse |
| `NET_SETOPT`, `NET_GETOPT` | `fapi_sockio` | `len` = `SO_*`, `flags` = Wert |
| `NET_SELECT` | `fapi_select` | auf bis zu 8 Sockets warten: Zahl der bereiten |
| `NET_RESOLVE` | `fapi_resolve` | Name nach Adressen (DNS) |
| `NET_PING` | `fapi_ping` | ICMP-Echo, bis 1472 Byte |
| `NET_IFINFO` | `fapi_netif` | Karte `ifc` mit Adressen und Zählern |
| `NET_DHCP` | `fapi_netcmd` | Adresse erneuern (0) oder freigeben (1) |
| `NET_HOSTNAME` | `fapi_hostname` | Rechnername setzen |
| `NET_SOCKLIST` | `fapi_sockinfo` | Socket Nummer `idx` |
| `NET_NEIGH` | `fapi_neigh` | Eintrag `idx` des ARP-Speichers (ab 5.6 / 6.4) |
| `NET_FWCTL` | `fapi_fwctl` | Firewall lesen und einstellen |
| `NET_STATS` | `fapi_netstat` | Zähler des Stapels seit dem Laden; `size` vorgeben, `n` sagt, wie viele da sind, Nummern `NST_*` (ab 6.10) |
| `NET_TCPINFO` | `fapi_tcpinfo` | Inneres der TCP-Verbindung Nummer `idx`: Fenster, Laufzeit in ms, Wiederholungen; `state` 0 = keine (ab 6.10) |

`timeout` 0 beim Empfangen und Annehmen nimmt die Vorgabe des Sockets
(`SO_RCVTIMEO`), ab Werk ohne Ende. Bei `NET_SELECT` heißt 0 nur nachsehen
und FFFFh ohne Ende, das Ergebnis 0 ist eine abgelaufene Frist.

| Fehler | wann |
|---|---|
| `FAPI_ERR_DENIED` | die Firewall sperrt; Rundsendung ohne `SO_BROADCAST`; `NET_DHCP` bei fester Adresse |
| `FAPI_ERR_INUSE` | `NET_BIND`: Port belegt; `NET_CONNECT`: schon verbunden |
| `FAPI_ERR_FULL` | kein Socket, Port oder Handle mehr frei |
| `FAPI_ERR_NONET` | kein Weg zum Ziel |
| `FAPI_ERR_TIMEOUT` | keine Antwort in der Frist; auch Verbindung abgerissen |
| `FAPI_ERR_RESET` | abgelehnt, abgebrochen oder selbst schon beendet |
| `FAPI_ERR_AGAIN` | `SO_NONBLOCK`: noch nichts da, `NET_CONNECT` läuft |
| `FAPI_ERROR` | Block zu klein, falsche Adresse, UDP über 1472 Byte, Name unbekannt |

**Mitschnitt** (ab 6.9): `family` = `AF_PACKET`, `type` = `SOCK_RAW`, einer
zur Zeit (sonst `FAPI_ERR_INUSE`). `NET_RECV` liefert so viele ganze Sätze,
wie in den Puffer passen: `struct fapi_pkt`, dahinter `caplen` Byte ab dem
Ethernet-Kopf, aufgefüllt auf gerade Länge. Passt nicht einmal der erste,
kommt `FAPI_ERROR`. `SO_SNAPLEN` kürzt die Rahmen (14 bis 1514),
`SO_PROMISC` = 1 nimmt auch Rahmen an andere Rechner an, `SO_PKTDROP` (nur
`NET_GETOPT`) zählt die verlorenen. Senden geht darüber nicht.

Senden kann weniger Byte annehmen als verlangt, dann den Rest noch einmal
senden. Ein UDP-Paket, das nicht in den Puffer passt, wird abgeschnitten.

```c
/* TCP-Verbindung zu name:port, Handle oder FAPI_ERR_* */
unsigned verbinde(const char *name, unsigned port)
{
    static struct fapi_resolve d;
    static struct fapi_sockio io;
    struct fapi_socket s;
    unsigned i, r;
    for (i = 0; i < sizeof(d.name) - 1 && name[i]; i++)
        d.name[i] = name[i];
    d.name[i] = 0;
    d.family = AF_INET;
    if ((r = DosNet(NET_RESOLVE, &d, sizeof(d))) != 0)
        return r;
    s.family = AF_INET;
    s.type = SOCK_STREAM;
    s.proto = 0;
    r = DosNet(NET_SOCKET, &s, sizeof(s));
    if (FAPI_FAILED(r))
        return r;
    io.h = r;
    io.timeout = 10000;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = port << 8 | port >> 8;
    for (i = 0; i < 4; i++)
        io.addr.a4[i] = d.addr[0][12 + i];
    if ((r = DosNet(NET_CONNECT, &io, sizeof(io))) != 0) {
        DosClose(io.h);
        return r;
    }
    return io.h;
}
```

## Geräte und System

### DosSysInfo

`49h` · ab 5.0 / 6.0

- `r = DosSysInfo(p)`: Prozessor, Koprozessor, BIOS, Schnittstellen,
  Laufwerke, Treiber und Laufzeit nach `struct fapi_sysinfo`.

Der Aufruf sucht die Namen im BIOS und braucht dafür auf einem 286 über eine
halbe Sekunde. Ohne sie geht es sofort:
`fapi_call(FAPI_SYSINFO, (unsigned)p, 1, 0)`.

### DosComCtl

`4Ah` · ab 5.0 / 6.0

- `r = DosComCtl(n, c, set)`: Schnittstelle abfragen (`set` 0) oder einstellen
  (1), `n` 0 bis 8 = COM1 bis COM9, 10h bis 12h = LPT1 bis LPT3.

In `struct fapi_comcfg` ist `divisor` 115200 / Baud, `lcr` setzt sich aus
`Datenbits - 5 | Stoppbits << 2 | Parität` zusammen. Mit `retry` Bit 0 wartet
das Schreiben endlos statt 30 s, mit Bit 1 wartet `DosRead` nicht auf das
erste Byte, mit Bit 2 läuft die Leitung über RTS/CTS (ab 6.8, COM1 bis COM4).
Empfangenes sammelt der Kernel ab 6.8, solange `COM1` bis `COM4` geöffnet
sind (4 KB je Anschluss). `lsr` und `msr` liefern den Zustand der Leitung, bei Druckern
steht der Status in `lsr`. Zum Übertragen öffnet man `COM1` mit `DosCreate`.

Ab 6.8 stellt `set` 2 (`COM_LINES`) nur die Leitungen, ohne Baudrate und
Format anzufassen: `lcr` ist dann `COM_DTR` | `COM_RTS` | `COM_BREAK`, was
fehlt, geht aus. Danach steht in der Struktur der Stand wie beim Abfragen;
`set` 1 schaltet DTR und RTS wieder ein.

Fehler: `FAPI_ERR_INUSE` (der Anschluss gehört einem Treiber, etwa der Maus),
`FAPI_ERR_DENIED` (die Einstellung kann er nicht), `FAPI_ERR_NOTREADY` (USB:
Adapter antwortet nicht), `FAPI_ERROR` (kein Anschluss). COM5 bis COM9 sind
Anschlüsse von Treibern (ab 6.7).

```c
/* COM-Anschluss (0 = COM1) auf 9600 Baud, 8 Datenbits, keine Paritaet */
unsigned com9600(unsigned n)
{
    struct fapi_comcfg c;
    unsigned r = DosComCtl(n, &c, 0);
    if (r)
        return r;
    c.divisor = (unsigned)(115200UL / 9600);
    c.lcr = 3;
    c.retry = 0;
    return DosComCtl(n, &c, 1);
}
```

### DosJoystick

`5Fh` · ab 6.4

- `r = DosJoystick(j)`: Gameport lesen: `buttons` Bit 0 bis 3, `axis[4]` in
  Mikrosekunden, FFFFh = nicht angeschlossen (`struct fapi_joy`).

Die Werte hängen vom Joystick ab, das Programm muss ihn abgleichen lassen.
`FAPI_ERROR`: kein Gameport.

### DosPower

`70h` · ab 6.6

- `r = DosPower(op, p, n)`: Energieverwaltung über APM. `PWR_QUERY` füllt
  `struct fapi_power` (Netz, Akku, Ladung, Restzeit), `PWR_STANDBY` und
  `PWR_SUSPEND` legen den Rechner schlafen, `PWR_EVENTS` mit `p` 1 oder 0
  befolgt oder ignoriert die Wünsche des BIOS.

`PWR_SUSPEND` kehrt nach dem Aufwachen zurück. Fehler: `FAPI_ERR_DENIED`
(kein APM oder `APM=OFF`), `FAPI_ERR_NOTREADY` (das BIOS lehnt ab),
`FAPI_ERR_INUSE` (läuft schon).

### DosDevIOCtl

`71h` · ab 5.6 / 6.6

- `r = DosDevIOCtl(p)`: Funktion `fn` des Treibers `name` rufen
  (`struct fapi_devioctl`), `len` ist die Größe des Puffers und danach die des
  Ergebnisses.

Was die Funktionen tun, legt der Treiber fest. `DISPLAY$` ist der
Grafiktreiber, gleich wie seine Datei heißt. `FAPI_ERROR`: nicht geladen oder
Funktion unbekannt. `FAPI_ERR_NOTREADY`: gerade nicht bereit.

### DosRandom

`5Ch` · ab 5.6 / 6.3

- `n = DosRandom(buf, n)`: bis zu 34 Byte aus dem Zufallsvorrat des Kernels.

Der Vorrat entsteht aus den Zeitpunkten der Hardware-Interrupts und kommt
**roh**: für Schlüssel erst durch eine Hashfunktion schicken. Für Spiele
genügt er als Startwert.
