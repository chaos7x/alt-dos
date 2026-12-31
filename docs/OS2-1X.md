# OS/2-1.x-Schicht: DOSCALLS, VIOCALLS, KBDCALLS, MOUCALLS

Konzept (21.12.2026), Empfehlung 2 aus dem osFree-Abgleich
(`berichte/osfree-abgleich.md`, vom Nutzer am 21.12.2026 freigegeben:
„Die Empfehlung 1 bis 6 aus dem Dokument passt ganz gut“). Umsetzung
freigegeben am 21.12.2026 („Rein mit der os/2 1.x Schicht“); **Stufe 1–4
sind umgesetzt** (21.12.2026, auf `main`, nicht im Zweig `6.6`; Abschnitt
„Stand“), Zielversion siehe unten.

## Ziel

Textprogramme für OS/2 1.x (16 Bit, NE, „VIO-Programme“) und
**Family-API-Programme** (gebundene Dual-Mode-EXE: NE-Teil für OS/2,
Real-Mode-Teil über BIND für DOS) laufen **nativ** als AT-DOS-Programme
– nicht in der DOS-Box. Beispiele der Zeit: Microsoft C 5.1/6.0 und
MASM 5.1 (gebunden), Werkzeuge aus den OS/2-SDKs, Editoren wie
M/MEP, viele Shareware-Werkzeuge. Vorher liefen gebundene Programme nur
über ihren Real-Mode-Teil in der Box (`docs/KERNEL.md` „gebunden“).

Kein Presentation Manager – PMWIN/PMGPI bleiben das Gedankenspiel in
`docs/LEITLINIEN.md`.

## Was schon da ist

- **NE-Lader im Kernel** (`kernel/neload.c`, 6.5): EXE und DLL im Format
  von OS/2 1.x, DLL-Selektoren von oben in der LDT wie OS/2 1.x,
  Importe über Ordinalzahl und Name aus Dateien `NAME.DLL`
  (`mod_get`), Register beim Start wie OS/2 1.x (AX Umgebung, BX
  Befehlszeile, CX Datengröße). Open Watcom linkt `format os2`.
- **FAPI ist OS/2-1.x-nah**: Dos*-Aufrufe für Dateien, Speicher
  (DosAllocSeg/Huge/Shr), Prozesse, Threads, Semaphoren, Pipes, Queues
  (`docs/FAPI-IPC.md`), Vio*/Kbd*/Mou* mit logischem Bildschirmpuffer
  (VioGetBuf/VioShowBuf), Signale, DosDevIOCtl.
- Watcom bringt die OS/2-1.x-Kopfdateien (`h/os21x`) und die
  Importbibliothek `lib286/os2/os2.lib` mit – Testprogramme lassen sich
  ohne fremde Werkzeuge bauen.

Damit ist die Schicht im Kern ein Satz **Übersetzungs-DLLs**: dieselben
Namen und Ordinalzahlen wie OS/2 1.x, innen Aufrufe der FAPI.

## Aufbau

    OS/2-1.x-Programm (NE)
       |  call far DOSCALLS.nn  (Pascal, Argumente auf dem Stapel)
    DOSCALLS.DLL / VIOCALLS.DLL / KBDCALLS.DLL / MOUCALLS.DLL /
    NLS.DLL / MSG.DLL / SESMGR.DLL / QUECALLS.DLL /
    NETAPI.DLL   (\DOS\SYSTEM)
       |  call far 0023:0000  (FAPI, Register)
    Kernel

- Eigene DLLs in C (Watcom `format os2 dll`, `-zu`, kein
  Laufzeitsystem), eine Quelle je Gruppe unter `os2/`. Jede Funktion
  holt die Pascal-Argumente, ruft die FAPI und gibt den OS/2-Fehlercode
  zurück (FAPI-Fehlercodes sind schon die von OS/2/DOS; wo nicht,
  Tabelle).
- **Ordinalzahlen** wie OS/2 1.x (aus der Watcom-Importbibliothek bzw.
  FamilyAPI ablesen, als Liste `os2/ordinals.txt` wie
  `gui/ordinals.txt`); fehlende Funktionen als Stub mit
  ERROR_INVALID_FUNCTION und Eintrag im Protokoll – so lädt jedes
  Programm, und das Protokoll zeigt, was fehlt.
- **Infosegmente**: DosGetInfoSeg braucht ein globales (Zeit, Datum,
  Version, aktuelle Sitzung) und ein lokales (PID, Thread, Sitzung) –
  im Kernel als nur lesbare Segmente, die die Uhr fortschreibt (die
  Zeit liegt dort ohnehin; FamilyAPI `kal/GInfoSeg.asm`,
  `LInfoSeg.asm` zeigen den Aufbau).
- **DosExecPgm** startet über FAPI (FX, NE, DOS über die Box);
  **DosGetVersion** meldet 10.30 (OS/2 1.3) bzw. per Schalter
  20.00 für Programme, die das verlangen.
- **Fehlercodes/Meldungen**: DosGetMessage/MSG.DLL mit eigener
  OSO001.MSG-Entsprechung (deutsche Texte), ohne IBM-Dateien.
- **Bildschirm**: VIOCALLS über die Sitzungen (`vio.c`), VioGetPhysBuf
  nur im Vollbild wie bei OS/2; VioRegister/KbdRegister/MouRegister wie
  bei FamilyAPI nicht (selten benutzt).

## Stand

Kurz: Stufe 1–5 sind umgesetzt, Stufe 5 seit 6.8 (unten).

**Stufe 1 umgesetzt (21.12.2026, QEMU):** `os2/` mit DOSCALLS.DLL,
VIOCALLS.DLL, KBDCALLS.DLL, MOUCALLS.DLL, NLS.DLL und MSG.DLL in
`\DOS\SYSTEM` (Diskette 5, zusammen 21 KB). Je DLL eine C-Quelle
(`os2/doscalls.c` …, gemeinsam `os2/os2dll.h`, `os2/os2lib.c`),
übersetzt mit `-bt=os2 -ms -zu -zl`, gelinkt als `format os2 dll` mit
`manyautodata` (eigenes Datensegment je Prozess wie MULTIPLEDATA). Die
Ordinalzahlen und Argumentgrößen stehen in `os2/ordinals.txt` (Fakten
aus der Importbibliothek und den Kopfdateien von Open Watcom);
`tools/os2stubs.py` macht daraus beim Bauen die Exportliste und für
jede nicht umgesetzte Funktion einen Stummel, der
„OS/2-Schicht: DOSCALLS.nn fehlt“ auf die Fehlerausgabe schreibt und
ERROR_INVALID_FUNCTION liefert. Funktionen ohne bekannte
Argumentgröße (interne wie DosSMxxx) bekommen keinen Stummel.

Kernel (dafür, im selben Zug):

- **Umgebungssegment wie OS/2**: Ein Programm bekommt beim Start ein
  eigenes Segment `Umgebung\0\0 D:\PFAD\PROG.EXE\0 argv[0]\0
  Argumente\0\0`, AX = Selektor, BX = Offset von argv[0]. Die Startcodes
  von Watcom und Microsoft C lesen das so; vorher fanden OS/2-Programme
  weder Umgebung noch Argumente. Seit 6.8 (25.12.2026) legt es
  `DOSCALLS.DLL` an (`os2_mkenv`, Start-Routine `os2/dosinit.asm`, je
  Prozess vor dem Programm); bis 6.7 tat es der Kernel (`ne_env`) für
  jedes NE-Programm, auch für GUI.EXE (4 KB). Der Kernel nennt den
  Start-Routinen der DLLs dafür nur neutral die Stelle, an der AX und BX
  des Programms liegen (SS:SI, `ne_stubc` in neload.c).
- **DosSeek** (FAPI 2Ch) nimmt in DX die Bezugsstelle 0/1/2 wie
  DosChgFilePtr (Abstand mit Vorzeichen); alle bisherigen Aufrufer
  übergeben 0.
- **VioSetCurPos** (FAPI 33h) mit BX = FFFEh fragt die Cursorstelle ab
  (VioGetCurPos).

Umgesetzt mit Stufe 1 (Lücken wie DosExecPgm ohne PID, QFileInfo „Datum =
jetzt“, DosSetSigHandler/DosExitList ohne Wirkung und „keine Maus“ sind
seitdem geschlossen, siehe die folgenden Stufen): DOSCALLS – DosExit, DosGetVersion (10.30), DosGetMachineMode,
DosGetEnv, DosScanEnv, DosGetPID/PPID, DosExecPgm (synchron mit
Rückgabewert, sonst nebenher ohne PID), DosGetDateTime/SetDateTime,
DosSleep, DosBeep, DosGetInfoSeg (globales und lokales Infosegment je
Prozess, bei jedem Aufruf neu gefüllt – die Uhr läuft dort nicht von
selbst mit), DosAllocSeg/ReallocSeg/FreeSeg/AllocHuge/GetHugeShift (3)/
CreateCSAlias/SizeSeg/MemAvail, DosOpen (alle Aktionen, Freigabe wie
OPEN_DENY*, ohne DASD), DosClose/Read/Write (in Stücken bis 7FFFh)/
ChgFilePtr/NewSize/DupHandle (neu oder 0–2)/QHandType (Konsole
8083h)/Delete/MkDir/RmDir/ChDir/Move/SelectDisk/QCurDisk/QCurDir,
DosFindFirst/Next/Close (vier Suchen je Prozess, 8.3-Namen),
DosQFileMode/SetFileMode/QPathInfo/QFileInfo (über das Handle nur
Größe, Datum = jetzt)/QFSInfo (Stufe 1 und 2), DosGetCP,
DosGetResource, DosGetModHandle; DosError, DosHoldSignal,
DosSetSigHandler, DosExitList, DosSetPrty usw. nehmen an und tun
nichts. VIOCALLS – WrtTTY, WrtCharStr/CellStr/CharStrAtt/NChar/NAttr/
NCell, ReadCellStr/CharStr, ScrollUp/Dn/Lf/Rt, Get/SetCurPos,
Get/SetCurType (nur sichtbar/unsichtbar), GetMode, SetMode (nur der
laufende Textmodus), GetBuf/ShowBuf, GetConfig, Get/SetAnsi, Get/SetCP,
ScrLock/ScrUnLock, Get/SetState. KBDCALLS – CharIn (warten/nicht
warten), Peek, FlushBuffer, StringIn (Zeile mit Echo und Rücktaste bzw.
binär), Get/SetStatus (Echo, binär), GetCP, Open/Close/Focus/Synch.
NLS – DosGetCtryInfo (aus `COUNTRY=`, Tabelle `apps/country.h`),
DosCaseMap, DosGetCollate, DosGetDBCSEv (leer). MSG – DosPutMessage,
DosInsMessage. MOUCALLS – MouOpen meldet „keine Maus“.

Prüfung: `tests/os2/os2test.c` (Watcom `-bt=os2 -l=os2`, beim Bauen
als `\DEMO\OS2TEST.EXE` auf der Platte) ruft die Funktionen der Reihe
nach auf; in QEMU stimmen alle Zeilen (Datei anlegen/lesen/suchen/
löschen, Verzeichnisse, DosExecPgm mit Rückgabewert 7, Infosegmente,
Vio-Ausgabe und -Lesen, KbdCharIn). Ein Watcom-C-Programm für OS/2 mit
printf, fopen, malloc, getenv, time/ctime und argv läuft unverändert.

**Stufe 2 umgesetzt (21.12.2026, QEMU): Laufzeit von Watcom C.**
`tests/os2/clibtest.c` (beim Bauen `\DEMO\CLIBTEST.EXE`) prüft die
Bibliothek von Open Watcom für OS/2 1.x: getcwd, mkdir/chdir/rmdir,
fopen/fseek/ftell, opendir/readdir mit qsort, stat/fstat, rename,
access, remove, isatty, system(), spawnlp(P_WAIT) mit Rückgabewert,
localtime/strftime, clock, kbhit – alle Zeilen stimmen. Dazu neu:

- **DosQAppType** (DOSCALLS): NE-Programme nach den Kopfbits
  (Fenstertyp, gebunden, DLL), FX-Programme als WINDOWCOMPAT (2),
  reine DOS-Programme als DOS (20h). Watcom startet bei
  NOTWINDOWCOMPAT über DosStartSession und wartet an einer Queue;
  FX-Programme laufen deshalb über DosExecPgm.
- **QUECALLS.DLL**: DosCreateQueue/OpenQueue/WriteQueue/ReadQueue/
  PeekQueue/PurgeQueue/CloseQueue/QueryQueue über FAPI_QUEUE.
- **SESMGR.DLL**: DosStartSession – verwandte Sitzungen (Related = 1)
  laufen synchron in der Sitzung des Aufrufers, danach legt die
  Schicht das Endeelement (Rückgabewert) in die TermQ, wie es der
  Aufrufer erwartet; unverwandte laufen nebenher.
  DosSelectSession/SetSession/StopSession nehmen an.

**Stufe 3 umgesetzt (21.12.2026, QEMU): gebundene Programme.**
Programme mit Family-API (NE-Kopf mit NEBOUND, 0800h, und DOS-Teil
im Stub) laufen jetzt nativ als OS/2-Programm. Fehlt eine DLL, eine
Funktion (Ordinalzahl) oder scheitert eine Relokation, startet der
Kernel dieselbe Datei als DOS-Programm in der Box (`EXEC_ERR_DLL` aus
neload.c, Wiederholung in `task_create` mit Boxplatz). `BOUND=BOX` in
CONFIG.SYS schickt gebundene Programme immer in die Box (wie früher).
Geprüft mit eigenen gebundenen Testprogrammen: nativ, fehlende DLL,
fehlende Ordinalzahl, BOUND=BOX, mehrfach hintereinander.

**Stufe 4 umgesetzt (21.12.2026, QEMU):** `os2/dosproc.c` (in
DOSCALLS.DLL gelinkt; `tools/os2stubs.py` nimmt dafür mehrere Quellen,
durch Komma getrennt) und eine echte MOUCALLS.DLL:

- **Threads**: DosCreateThread über FAPI_THREAD (Stapel des Programms,
  DS = SS des Aufrufers; ein Rücksprung aus der Thread-Funktion beendet
  den Thread), DosExit(EXIT_THREAD), DosSuspendThread/ResumeThread,
  DosEnterCritSec/ExitCritSec (hält die anderen Threads an). TIDs
  zählen ab 1 wie bei OS/2, DosGetPID und das lokale Infosegment
  melden den echten TID.
- **Signale**: DosSetSigHandler für SIG_CTRLC/SIG_CTRLBREAK (Strg+C,
  FAPI SIG_BREAK) und SIG_KILLPROCESS (SIG_SHUTDOWN), Aktionen
  Annehmen/Ignorieren/Standard; der Handler läuft `far pascal (arg,
  signum)` mit DS = SS des Programms über eine Weiche der DLL, danach
  FAPI_SIGRETURN. DosKillProcess über PROC_KILL.
- **Abmeldeliste**: DosExitList ADD/REMOVE/EXIT; DosExit(EXIT_PROCESS)
  ruft die Routinen (neueste zuerst) mit TC_EXIT, ein Strg+C ohne
  eigenen Handler mit TC_KILLPROCESS.
- **Semaphoren**: DosCreateSem/OpenSem/CloseSem/SemSet/SemClear/
  SemWait/SemSetWait/SemRequest/MuxSemWait (RAM- und
  Systemsemaphoren, FAPI_SEM), DosFSRamSemRequest/Clear (mit Zähler
  je Thread).
- **Module**: DosLoadModule (Name des fehlenden Moduls im Puffer),
  DosGetProcAddr (Name, „#n“ oder Ordinalzahl), DosFreeModule,
  DosGetModName.
- **Gemeinsame Segmente und Pipes**: DosAllocShrSeg/GetShrSeg/GiveSeg/
  GetSeg (FAPI_SHRSEG), DosMakePipe.
- **Maus**: MouOpen/Close, MouReadEventQue (Ereignisbits von OS/2 aus
  Tastenzustand und Stelle, Zeit in ms, Ereignismaske), MouGetNumQueEl,
  MouFlushQue, MouDrawPtr/RemovePtr, MouGetNumButtons/NumMickeys/
  PtrPos/DevStatus/ScaleFact u. a.

Prüfung: `tests/os2/os2thr.c` (`\DEMO\OS2THR.EXE`, nur Platte): zwei
Threads zählen unter einer FSRAM-Semaphore auf 200 (einer endet mit
DosExit, einer mit Rücksprung), SemWait/MuxSemWait, Frist (121),
Systemsemaphore, VIOCALLS über DosLoadModule/DosGetProcAddr nach Name
und Ordinalzahl, fehlendes Modul (2), gemeinsames Segment, Pipe,
Strg+C an den Handler (Signal 1), Maus mit 3 Tasten, Abmeldeliste beim
Ende – in QEMU alle Zeilen richtig; OS2TEST und CLIBTEST unverändert.

**Fremdprogramm Info-ZIP UnZip 5.52** (21.12.2026, aus den Quellen mit
Watcom für OS/2 1.x gebaut, nur unter /tmp; die fertige 16-Bit-Fassung
ist nicht mehr erreichbar): Testen, Auflisten und Entpacken in QEMU
richtig (Inhalte gleich). Fund: DosSetFileInfo fehlte – erst über eine
Pfadtabelle in DOSCALLS gelöst, seit der sanften Angleichung der FAPI
(21.12.2026, `docs/FUNKTIONEN.md` „OS/2-Namen“) direkt über das Handle:
`FAPI_FHINFO` (74h) liefert Datum, Attribut und Größe und merkt ein
neues Datum vor, das das Dateisystem beim Schließen einträgt;
DosSetPathInfo (Stufe 1, Stufe 2 = EAs nimmt an und tut nichts).

DosCWait und PID bei DosExecPgm nebenher (EXEC_ASYNC, EXEC_ASYNCRESULT,
EXEC_BACKGROUND): seit 21.12.2026 über `EXEC_PID` und `FAPI_CWAIT`
(75h); `RESULTCODES.codeTerminate` ist dabei die PID des Kindes. Nur
direkte Kinder (DCWA_PROCESSTREE wirkt wie DCWA_PROCESS). Fehler aller
Funktionen über die gemeinsame Tabelle `FAPI_OS2ERR`.

**NETAPI.DLL** (21.12.2026, QEMU + 86Box): NetBiosOpen/Close/Submit/
Enum/GetInfo des LAN Manager über den Dienst NETBIOS.EXE, gemeinsamer
Kern mit den FAPI-Programmen (`include/nbapi.h`); Ordinalzahlen des
Originals unbekannt, Export per Name (eigene Zahlen 901–905).
Prüfprogramm `tests/os2/nbos2.c`, `docs/NETBIOS-BOX.md` Abschnitt 13.

**Stufe 5 umgesetzt (6.8, 27.12.2026, Entscheidung des Nutzers: „Ja,
Textprogramme fertig machen“):** die Reste der Stufen 1–4 und was echte
Programme darüber hinaus verlangen.

- **Named Pipes**: `NAMPIPES.DLL` (`os2/nampipes.c`) – DosMakeNmPipe,
  ConnectNmPipe, DisConnectNmPipe, PeekNmPipe, QNmPHandState,
  SetNmPHandState, QNmPipeInfo, WaitNmPipe, TransactNmPipe, CallNmPipe;
  der Kunde öffnet mit DosOpen. Fehlernummern wie OS/2 (230–234).
  Dafür kann der Kernel seit 6.8 nicht wartenden Betrieb, Richtung und
  Höchstzahl der Instanzen (`docs/FAPI-IPC.md`).
- **Zeitgeber**: DosTimerAsync/Start/Stop über FAPI_TIMER.
- **Meldungsdateien**: DosGetMessage/DosPutMessage/DosInsMessage lesen
  `.MSG`-Dateien im Format von MKMSGF (`os2/msg.c`; angegebener Pfad,
  Verzeichnis der MSG.DLL, `DPATH`). Eigene Systemmeldungen
  `OSO001.MSG` (deutsch) und `OSO001EN.MSG` (bei `LANG=EN`) entstehen aus
  `os2/msg/*.txt` mit `tools/mkmsg.py` und liegen auf Diskette 7.
- **DosExecPgm** mit eigener Umgebung (`EXEC_ENV`, `DosExecPgmEnv`),
  Suche im PATH bei bloßem Namen (EXEC sucht wie OS/2 erst im aktuellen
  Verzeichnis), Name des fehlenden Moduls im Puffer.
- **Signale**: DosHoldSignal hält zurück, SIGA_ACKNOWLEDGE gibt das
  nächste frei; ein Handler darf per `longjmp` weggehen.
- **DosSetVec** (Division durch 0, INTO, BOUND, ungültiger Befehl,
  fehlende FPU): der Kernel meldet die Ausnahme an `xv_entry`
  (`os2/dosinit.asm`), die DLL springt in den Handler wie nach einem INT.
  Jedes Programm von Microsoft C meldet beim Start so etwas an.
- **Konstanten** DOSHUGESHIFT und DOSHUGEINCR: OS/2 exportiert sie als
  Eintrag vom Typ FEh. wlink kann das nicht, `tools/neconst.py` trägt sie
  nach dem Linken ein, der NE-Lader setzt den Wert ein (`ENT_CONST`).
- Dazu DosSubSet/SubAlloc/SubFree, ReallocHuge, EditName, Copy, MkDir2,
  Open2, FindFirst2 (Stufe 2 auch bei FindNext), EnumAttribute, FileLocks,
  ReadAsync/WriteAsync, SearchPath, QFHandState/SetFHandState, SetFSInfo,
  QFSAttach, DevConfig, QSysInfo, ErrClass, SetCp/SetProcCp,
  GetResource2/FreeResource; VioPopUp/EndPopUp, VioSavRedrawWait,
  VioModeWait; KbdSetCp, KbdSetCustXt, KbdGetHWID; MouSetPtrShape.

**Funde mit echter Software** (nur unter /tmp, nichts im Repository; Liste
unten), alle behoben:

- Die Aufrufe veränderten BX, CX, DX und ES. OS/2 ändert nur AX, und der
  Startcode von Microsoft C zählt in BX über DosQHandType: ARJ lief in
  einer Endlosschleife. Jetzt `modify exact [ax]` für alle Exporte
  (`os2/os2dll.h`); nur wer ein Segment freigibt, legt ES nicht zurück.
- CX beim Programmstart war zufällig, OS/2 nennt dort die Größe des
  Datensegments (0 = 64 KB). Microsoft C richtet danach den Heap ein und
  schrieb hinter das Segmentende (`ne_stubc` in neload.c; QEMU prüft
  Segmentgrenzen nicht, dort fehlten nur Ausgaben).
- Gepackte Segmente (LINK /EXEPACK, Bit 3 der Segmenttabelle) entpackt
  der Lader jetzt (`nread_iter`); LH16 stürzte sonst beim Start ab.
- DosChgFilePtr hinter das Dateiende hielt am Ende an. OS/2 erlaubt es
  und verlängert erst beim Schreiben; LH16 überschrieb so den Kopf seines
  Archivs.
- DosQFileMode und DosQPathInfo nahmen Platzhalter an (`DAT\*.*` galt als
  Verzeichnis). Stufe 2 und 3 (erweiterte Attribute) melden eine leere
  Liste statt eines Fehlers.
- Die grauen Cursortasten kamen mit Zeichen E0h, Blackbeard/2 schrieb es
  in den Text; jetzt 0 mit gesetztem fbStatus-Bit 1.

| Programm | Ergebnis |
|---|---|
| ARJ/2 2.78, REARJ, REGISTER | packt, prüft und entpackt, Inhalt gleich |
| LH16 2.22, ZOO 2.0, FIZ, ARC 5.21, MARC, ARC 4.5, XARC 7.12 | packen, auflisten, entpacken |
| Microsoft LIB 3.10 (aus dem MIT-Quellpaket von MS-DOS 4.0) | legt eine Bibliothek an und listet sie |
| T2 2.20, TKEY, AEDIT 1.0, WE 1.2, TED, Blackbeard/2 1.20, SG2MAN | starten, zeigen und bearbeiten Text; AEDIT speichert |
| Extract2 1.8 (OS/2 und gebunden), UNSHAR, PAR, DETAB, ANA, ACVT | laufen |
| E2 (Rand) | startet, seine Tastaturdatei wurde nicht eingerichtet |

**Mit den Entwicklerpaketen von Microsoft** (27.12.2026, Disketten des
Nutzers, nur unter /tmp):

| Paket | Ergebnis |
|---|---|
| Microsoft C 6.00ax | CL (auch `/qc`, `/Ox`, `/MT`, `/Fb`), LINK, LIB, NMAKE, EXEHDR, RC, BIND; die übersetzten Programme rechnen richtig, mit Threads, gebunden auch in der Box |
| Programmer's WorkBench, QuickHelp | Menüs, Bearbeiten, Übersetzen mit Fehlerliste, Maus; QuickHelp blättert |
| Fortran 5.1 | Setup, Übersetzen, Programm läuft |
| BASIC PDS 7.1 | Setup, BC und LINK, Programm läuft. QBX in der DOS-Box meldet beim Start, es sei nur für MS-DOS zugelassen, und läuft |
| OS/2 Programmer's Toolkit 1.0 | die Textbeispiele laufen; Presentation Manager bleibt außen vor |

Dabei gefunden und behoben:

- **Threads** beginnen bei OS/2 mit den Registern dessen, der sie anlegt
  (`DOSCREATETHREAD` in `os2/dosinit.asm`); `_beginthread` von C 6.0
  verlässt sich darauf. DosSuspendThread hält auch einen Thread an, der im
  Kernel wartet, sobald sein Aufruf fertig ist (`THREAD_SUSPREQ`).
  DosExit(0) des ersten Threads lässt die übrigen weiterlaufen.
- **DosFreeSeg** auf das Segment in DS oder ES des Rufers gibt das Register
  mit 0 zurück (Laufzeit von BASIC PDS 7.1).
- **Tastaturmonitor** (`MONCALLS.DLL`, Kern in `os2/kbdcalls.c`): DosMonOpen,
  Reg, Read, Write, Close für `KBD$`, nur für den eigenen Prozess. WorkBench
  und QuickHelp lesen so alle Tasten samt Alt allein. Nach DosMonClose
  endet ein wartendes DosMonRead mit 381 (ERROR_MON_INVALID_HANDLE);
  ohne Daten meldet IO_NOWAIT 383 (ERROR_MON_BUFFER_EMPTY).
- **Scancodes** wie das BIOS: Umschalt/Strg/Alt mit Funktionstasten, Alt mit
  Ziffern, Tabulator.
- **Bildschirm**: VioSetMode mit 25, 43 oder 50 Zeilen schaltet auf
  Vollbild um; am Programmende bleibt der letzte Inhalt stehen
  (`VIOSM_KEEP`).
- **Handles erben** Kinder, wenn OPEN_FLAGS_NOINHERIT fehlt
  (`DosInheritHandle`, `kernel/shrseg.c`), samt gemeinsamer Stelle.
- **DLL-Suche** auch über `LIBPATH=` (CONFIG.SYS) und PATH.
- **Laufwerke**: DosQFSInfo nennt bei FAT die echten Cluster (die Setups
  erkennen daran die Diskette), DosOpen mit OPEN_FLAGS_DASD und DosDevIOCtl
  Gruppe 8 (20h, 21h).
- **Serielle Anschlüsse**: DosDevIOCtl Gruppe 1 und 11 auf COM1–COM9 (Baud,
  Format, Geräteblock mit Wartezeiten, Zustand, Puffer leeren).
- `MOUSE$`, `POINTER$`, `KBD$` und `SCREEN$` lassen sich öffnen; DosRead
  meldet bei Strg+C ERROR_INTERRUPT (95) statt Dateiende.

Prüfung: `tests/os2/os2neu.c` (`\DEMO\OS2NEU.EXE`, nur Platte), 115
Prüfungen, `OS2NEU S` für Strg+C von Hand; OS2TEST, CLIBTEST und OS2THR
unverändert, NPTEST und REFTEST ohne Fehler (QEMU). 86Box
386DX/40 mit 4 MB und 486DX/33 mit 16 MB: OS2NEU, OS2TEST, CLIBTEST, die Packer und LIB von
oben mit gleichem Ergebnis, Blackbeard/2 von Hand. Nach den Funden mit
den Microsoft-Paketen alles noch einmal, dazu C 6.0, Threads und THRTEST:
QEMU mit 4 und 16 MB, 86Box 386DX/40 mit 4 MB, gleiche Ausgaben.

Grenzen: Semaphoren an Named Pipes (DosSetNmPipeSem, QNmPipeSemState) und
DosRawReadNmPipe/RawWriteNmPipe fehlen; Befehlszeile höchstens 127
Zeichen; DosReallocHuge wächst nicht über das erste Segment hinaus;
Gerätemonitore nur für die Tastatur und den eigenen Prozess; DosDevIOCtl
nur, was oben steht (kein Break, DTR/RTS einzeln, Ereignisse). Es fehlen
DosPTrace (CodeView für OS/2 läuft daher nicht, der in der DOS-Box schon),
DosFlagProcess, DosPortAccess samt Segmenten mit Portzugriff, VioRegister,
VioGetFont/SetFont, Grafikmodi und DosSMSetTitle. Kein Presentation
Manager.

## FamilyAPI als Vorlage

github.com/osfree-project/FamilyAPI (BSD-3-Clause, Teile des Laders
LGPL): VIO/KBD/MOU/BVS/BMS/BKS auf Stand OS/2 1.0 fertig, DOSCALLS teils
Stub; 16-Bit-Assembler (.8086) für DOS und OS/2. Für uns **Landkarte**,
nicht Unterbau: welche Funktion welche Ordinalzahl hat, welche
Parameter, welche Randfälle (z. B. VioScrollUp mit 0FFFFh Zeilen,
KbdCharIn mit IO_NOWAIT). Unser Code ist C über FAPI; wo eine Routine
1:1 passt, mit Herkunftsvermerk übernehmen (BSD-3 verträgt sich mit
GPL-2.0-or-later).

### Mehrere Threads zugleich in der Schicht (29.12.2026)

Die DLLs haben ein Datensegment je Prozess; statische Puffer teilen sich
also alle Threads eines Programms. Zwei davon ergaben falsche Werte, wenn
zwei Threads mit **verschiedenen** Dateien oder Pipes arbeiteten: der
Zustand einer Pipe (früher `os2_nps`) und der Dateizeiger von
DosChgFilePtr (`fpos`). Beide liegen jetzt wie die übrigen Werte rund um
Dateizeiger, Dateigröße und Pipes auf dem Stapel des Rufers (`FS`/`LOC`);
das gemeinsame Segment von DosPeekNmPipe nimmt sich ein Thread mit XCHG
heraus (`pktake`).

Prüfung: `tests/os2/os2race.c` (`\DEMO\OS2RACE.EXE`), zwei Threads, 10 s, je
eigene Datei und eigene Pipe. Alte Fassung in QEMU: Zeiger 48-mal falsch,
Pipe-Zustand 119-mal; neue Fassung nach rund 690.000 Durchläufen 0 und 0, ebenso in 86Box
(386DX/40, 4 MB, 41.000 Durchläufe); NPTEST, OS2THR, OS2TEST unverändert.

Bekannte Grenze: Pfadpuffer (`path1`, `path2`), Suchergebnis und
Dateiangaben (DosOpen, DosMove, DosFindFirst, DosQPathInfo ...) sind
weiter gemeinsam. Der Stapel eines OS/2-Programms ist oft nur 2 bis 4 KB
groß, zwei Pfade zu 260 Byte passen dort nicht sicher hinein.

### Durchsicht (31.12.2026)

Funde in `docs/VERSIONEN.md` „Teil 28“. Regeln daraus:

- Strukturen für Aufrufe, die warten, liegen auf dem Stapel des Rufers
  (`DosReadQueue`, `DosCWait`, Zeitgeber, `DosFileLocks`), nie in den
  gemeinsamen Daten.
- Threads anlegen und anhalten nur mit `tid_lock` (`dosproc.c`). Ein Thread
  ohne Eintrag in `tid_tab` wartet in `os2_tid`, solange die Sperre
  gehalten wird, statt sich für den ersten zu halten. PID ist der Platz
  des ersten Threads (`os2_pid`).
- `DosDup` der FAPI gibt der Kopie eine eigene Stelle, OS/2 nicht:
  `share` in `doscalls.c` gleicht sie vor jedem Zugriff an.
- Suchmuster stehen ungekürzt hinter dem Verzeichnis (`find_split`).

Weiter offen: die Semaphore von `DosReadQueue`/`DosPeekQueue` ohne Warten
wird nicht freigegeben, wenn später ein Eintrag kommt; `DosSetPrty` wird
angenommen und ändert nichts; `DosGetDateTime` zählt in 2 Sekunden
(Hundertstel 0), die Millisekunden des Infosegments stimmen beim Aufruf
von `DosGetInfoSeg` und laufen nicht von selbst weiter.

Prüfen: `tests/os2/os2dur.c` (`\DEMO\OS2DUR.EXE`), mit voller Diskette, CD und
Maus `tests/durchsicht/kern/os2.sh` (auf `main`).

## Stufen (Vorschlag)

1. **Grundgerüst**: `os2/` mit DOSCALLS (Datei, Speicher, Prozess,
   Zeit, Umgebung, DosExit, DosGetInfoSeg, DosGetVersion), VIOCALLS
   (WrtTTY, WrtCharStrAtt, Scroll*, SetCurPos/GetCurPos, GetMode,
   GetBuf/ShowBuf), KBDCALLS (CharIn, Peek, StringIn), Stubs für den
   Rest, Protokoll. Prüfprogramme aus Watcom (`system os2`) in
   `tests/os2/`. Diskette 5.
2. **Eigene Werkzeuge als OS/2-Programme** gegenprüfen: dieselbe Quelle
   einmal FX, einmal NE (`format os2`), Ausgaben vergleichen.
3. **Gebundene Programme nativ**: Lader nimmt bei MZ mit `e_lfanew` auf
   NE den NE-Teil (statt der Box); Schalter `BOUND=BOX|NATIV` in
   CONFIG.SYS, Vorgabe nativ, Rückfall Box, falls ein Import fehlt.
4. **Rest von DOSCALLS** (Semaphoren, Queues, Monitore nur als Stub,
   DosDevIOCtl-Kategorien), MOUCALLS, NLS, Meldungsdateien.
5. Prüfsteine mit echter Software (Microsoft C 6.0, MASM 5.1, M-Editor,
   Info-ZIP für OS/2 1.x) – nur unter /tmp, nichts ins Repository.

Rückport nach 5.x: die DLLs sind 16-Bit-C ohne 386-Befehle und laufen
unverändert auf dem 286 (NE-Lader ist auf 5.x vorhanden); nur
386-Weichen in der FAPI selbst betreffen sie nicht.

## Zielversion

Im osFree-Abgleich als „6.7/5.7 denkbar, sonst 7.x“ eingeordnet.
Vorschlag: Stufe 1–3 in 6.7/5.7 (Abschluss der 16-Bit-Linie,
`docs/FAHRPLAN.md`), weil es fast nur DLLs über die vorhandene FAPI
sind und die 16-Bit-Linie damit OS/2-1.x-Textprogramme abdeckt; in 7.x
übernimmt FAPI16 (Thunk auf FAPI32, `docs/KERNEL-7X.md`) dieselben DLLs.
Stand 21.12.2026: Stufe 1–4 liegen auf `main` (also 6.7), nicht in 6.6.
