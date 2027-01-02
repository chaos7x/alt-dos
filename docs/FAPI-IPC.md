# FAPI-IPC: Module, Semaphoren, gemeinsame Segmente, Named Pipes, Threads

Entwurf vom 27.11.2026, **umgesetzt** und mit AT-DOS 6.5 freigegeben.
Anlass: Vergleich mit OS/2 1.x (Hinweis über den
Nutzer) – AT-DOS fehlten Threads, Semaphoren, gemeinsamer Speicher, Named
Pipes, DosLoadModule; die Task-Grenze lag bei 8. Entscheidung des
Nutzers: Umsetzung auf `main`, erscheint mit **AT-DOS 6.5**; 6.4 bekommt
bis zur Freigabe nur Fehlerbehebungen.

Vorbild ist die Schnittstelle von OS/2 1.x (Dos*-Aufrufe), damit
Programme sich ähnlich anfühlen. Nachgebaut wird das Verhalten, nicht der
Code (OS/2-Quellen sind nicht frei). Programme bleiben 286-Code (FAPI wie
bisher), der Kernel 16 Bit.

## Bestand

- Tasks: `NTASK` 96 (seit 6.5 Stufe 5b, vorher 8; `kernel/kern.h`),
  benutzbar nach `TASKS=`; zählt FAPI-Programme und DOS-Boxen (höchstens
  `NBOX` 8), Sitzungen eigene Grenze `NSES` 32. Je Task ein Kernelstapel
  von 2048 Worten in einer eigenen Seite (Fenster hinter DGROUP) und ein
  Taskbereich (TSS, LDT …, zwei Seiten), beides beim ersten Gebrauch.
- Warten/Wecken: `DH_PROCBLOCK`/`DH_PROCRUN` (Ereignis = 32 Bit), Frist,
  Signale (`sig_deliver`, Rückkehr wartender Aufrufe bei SIG_BREAK).
- Pipes: nur anonym (`FAPI_PIPE` 28h), Handles `OF_PRD`/`OF_PWR`.
- Segmente: `DosAllocSeg` je Task in der eigenen LDT; gemeinsame
  Segmente nur im NE-Lader (DLL-Code, gemeinsame DLL-Daten, Plätze von
  oben in der LDT, in allen Tasks gleich, `ne_sh`).
- Module: NE-Lader (`kernel/neload.c`) lädt DLLs nur beim Programmstart;
  `FAPI_GETMOD` (65h), `FAPI_GETRES` (64h).

## Funktionsnummern

5.x belegt bis 5Eh, `main` bis 66h. Neu (Unterfunktion in BX wie bei
`FAPI_LOOP`/`FAPI_NET`, Nummern bleiben über beide Linien eindeutig):

| Nr. | Name | Unterfunktionen |
|-----|------|-----------------|
| 67h | `FAPI_MODULE` | LOAD, FREE, PROCADDR, NAME |
| 68h | `FAPI_SEM` | CREATE, OPEN, CLOSE, SET, CLEAR, WAIT, SETWAIT, REQUEST, MUXWAIT |
| 69h | `FAPI_SHRSEG` | ALLOC, GET, GIVE, GETGIVEN |
| 6Ah | `FAPI_NPIPE` | MAKE, CONNECT, DISCONNECT, PEEK, QSTATE, WAIT, CALL, TRANSACT |
| 6Bh | `FAPI_THREAD` | CREATE, EXIT, GETINFO, SUSPEND, RESUME |
| 6Ch | `FAPI_QUEUE` | CREATE, OPEN, WRITE, READ, PEEK, PURGE, CLOSE |
| 6Dh | `FAPI_PRTY` | SET, GET (Klasse + Stufe) |
| 6Eh | `FAPI_TIMER` | ASYNC, START, STOP (Semaphore wird gesetzt) |

Namen wie OS/2: `\SEM\…`, `\SHAREMEM\…`, `\PIPE\…`, `\QUEUES\…` – bis
260 Zeichen wie alle FAPI-Pfade, im Kernel ohne Groß/klein verglichen.
Neue Nummern in `include/fapi_abi.h` und in `docs/FUNKTIONEN.md` eintragen, Stub
(stub/fapidos.c) liefert unter MS-DOS „nicht unterstützt“, außer wo es
sinnvoll nachzubilden ist (DosLoadModule nein, RAM-Semaphoren ja).

## Stufe 1: DosLoadModule (risikoarm)

- `MODULE_LOAD` (BX), CX:DX = Name (`FOO` sucht `FOO.DLL` wie beim
  Programmstart: Programmverzeichnis, `LIBPATH=` aus der CONFIG.SYS,
  sonst `\DOS\SYSTEM`, PATH) -> AX = Modulkennung wie `FAPI_GETMOD`.
  Der NE-Lader legt die DLL wie beim Start an (Plätze von oben in der
  LDT, MULTIPLEDATA-Kopie, Zähler je Task in `task.nemods`), ruft den
  DLL-Start über `ne_stub` auf.
- `MODULE_FREE`: Zähler herunter; beim letzten Benutzer DLL-Ende (WEP-
  Gegenstück, falls vorhanden) und Segmente frei.
- `MODULE_PROCADDR`: Kennung + Ordinal oder Name -> CS:IP (Export-
  tabelle; Name über die Resident-/Non-Resident-Namen).
- `MODULE_NAME`: Kennung -> voller Pfad.
- Fehlercodes: nicht gefunden, kein NE, Importe fehlen (`EXEC_ERR_DLL`).
- Test: Watcom `format os2` DLL wie in `docs/GUI-WIN16.md` (NE-Lader
  Stufe 1), zur Laufzeit laden, Funktion per Name und Ordinal rufen,
  freigeben, erneut laden, MEM gleich (kein Leck).

### Stand Stufe 1 (27.11.2026, in QEMU geprüft)

`kernel/neload.c` `ne_modload`/`ne_modfree`/`ne_procaddr`/`ne_modname`,
Verteiler in kernel.c (`FAPI_MODULE`), Wrapper in apps/fapi.h
(`DosLoadModule`, `DosFreeModule`, `DosGetProcAddr`, `DosGetModName`).

- Geht auch für FX-Programme: deren LDT-Einträge 0/1 und DosAllocSeg
  kommen den gemeinsamen DLL-Plätzen von oben nicht in die Quere.
- Suchweg ohne Pfad: aktuelles Verzeichnis (wie `LIBPATH=.`), Verzeichnis
  des NE-Programms, `\DOS\SYSTEM`, `\DOS`; mit `:` oder `\` nur der Pfad.
  danach `LIBPATH=` aus der CONFIG.SYS (seit 27.12.2026) und `PATH`.
- Zähler je Task und DLL (`NEX(t)->dl`), Importe der EXE (`NEX(t)->stat`)
  bleiben immer; `ne_detach` hängt ab, was keiner mehr braucht (Abhängig-
  keiten mitgerechnet), Instanzkopien frei, letzter Benutzer gibt die DLL
  frei.
- Start-Routinen im Ring 3 vor der Rückkehr: der Kernel legt die Liste
  wie beim Programmstart auf den Stapel des Aufrufers, dahinter BP, SI,
  DI, BX, CX, DX, ES, DS, IP, CS aus dem FAPI-Rahmen, und biegt den
  Rücksprung auf den zweiten Teil des Stummels (`NE_RSTUB`). Meldet eine
  Start-Routine 0, gibt der Stummel die DLL per MODULE_FREE wieder frei
  und liefert FAPI_ERR_DENIED; die Register des Aufrufers bleiben.
- Nebenbei: die Suche nach nicht residenten Namen (`ord_byname`) schließt
  die DLL-Datei jetzt (vorher blieb sie offen – auf Netzlaufwerken ein
  Leck).
- Noch nicht: Ende-Routine der DLL beim Freigeben (WEP),
  Fehlername wie OS/2 (pszFailName).

Geprüft mit Testprogrammen im Scratchpad (NETDLL mit Start-Routine und
nicht residenten Namen, NETBAD mit scheiternder Start-Routine): Laden aus
dem aktuellen Verzeichnis und über Pfad, Aufruf über Ordinalzahl und
Namen, doppeltes Laden zählt, Freigeben, Fehlerfälle, Programmende ohne
Freigeben, drei Runden ohne Speicherverlust; NE-Programm mit Importen
unverändert.

## Stufe 2: Semaphoren

- RAM-Semaphoren: ein Doppelwort im Speicher des Programms (wie OS/2:
  0 = frei); Kennung = Selektor:Offset. Warten über ProcBlock mit
  Ereignis aus dem linearen Ort; SET/CLEAR prüfen und wecken. Nur
  innerhalb eines Tasks bzw. in gemeinsamen Segmenten zwischen Tasks.
- Systemsemaphoren `\SEM\name`: Tabelle im Kernelsegment (z. B. 64
  Einträge: Name-Hash + Name in eigenem Segment, Zustand, Besitzer,
  Zähler der Öffnungen, Exklusiv-Merker). REQUEST = besitzen mit
  Rekursionszähler; Ende des Besitzers gibt frei und meldet „Besitzer
  beendet“ (ERROR_SEM_OWNER_DIED) wie OS/2.
- MUXWAIT: bis 16 Semaphoren, Rückgabe des Index.
- Frist in ms wie OS/2 (-1 ewig, 0 nur prüfen).
- Signale: wartende Aufrufe kehren bei Strg+C zurück (wie KbdCharIn).
- Test: zwei Tasks, Erzeuger/Verbraucher; Besitzer per TASKMAN /K
  beenden -> anderer bekommt „Besitzer beendet“; MUXWAIT.

### Stand Stufe 2 (27.11.2026, in QEMU geprüft)

`kernel/sem.c` (KTEXT4, 2,6 KB), Verteiler `FAPI_SEM` in kernel.c, Wrapper
in apps/fapi.h (`DosCreateSem`, `DosOpenSem`, `DosCloseSem`, `DosSemSet`,
`DosSemClear`, `DosSemWait`, `DosSemSetWait`, `DosSemRequest`,
`DosMuxSemWait` – je mit Zeiger auf `struct fapi_sem` bzw.
`struct fapi_muxsem`).

- Läuft **ohne Kernelsperre** (`fapi_nolock`, wie Netz und UFS): der
  Kernel wird nie unterbrochen, zwischen zwei Schlafpunkten ändert sich
  nichts; nach jedem Aufwachen wird die Kennung neu geprüft.
- Kennung 32 Bit: RAM-Semaphore = Fernzeiger auf das Doppelwort (Wort 0:
  0 frei, sonst gesetzt; kein Besitzer, kein Anlegen), Systemsemaphore =
  0000h:(Generation << 8 | Platz + 1) – eine alte Kennung trifft nach dem
  Löschen keinen neuen Eintrag.
- Tabelle: 32 Systemsemaphoren (`NSEM`) in einem Kernelsegment (9 KB),
  erst beim ersten Anlegen geholt; Name bis 260 Zeichen, groß
  gespeichert, muss mit `\SEM\` beginnen. Zähler der Öffnungen je Task,
  der letzte Verweis löscht.
- REQUEST merkt Besitzer und Zähler; CLEAR des Besitzers gibt erst beim
  letzten frei. Endet der Besitzer (`sem_task_end` aus task_end), wird
  sie frei, der nächste REQUEST bekommt sie und das Ergebnis 1 statt 0
  („Vorbesitzer beendet“ – kein Fehlercode, der Aufrufer besitzt sie).
  `SEM_EXCL`: solange sie jemandem gehört, setzt/löscht nur er (FFFBh).
  CLOSE mit eigener Belegung -> FFFAh.
- Warten in Stücken von 200 ms (`SLICE`): danach Signal prüfen
  (`FAPI_ERR_INTR` FFF1h, neu) und bei RAM-Semaphoren die lineare Adresse
  neu bilden (sie ist das Ereignis; ein verschobenes Segment bliebe
  sonst hängen). Geweckt wird sofort (`proc_run`), die Stücke sind nur
  der Rückfall. MUXWAIT wartet auf ein gemeinsames Ereignis, das jedes
  Freigeben auslöst.
- Stub (MS-DOS): RAM-Semaphoren gehen (ein Task – Warten auf eine
  gesetzte meldet sofort „Frist abgelaufen“), Systemsemaphoren nicht.
- Noch nicht: Zeitgeber, die eine Semaphore setzen (Stufe 7);
  Semaphoren aus Interruptroutinen von Treibern (DevHlp SemClear).

Geprüft mit `\DEMO\SEMTEST.EXE` (nur Platte): Selbsttest (26 Fälle, RAM
und System, Fristen, Zähler, Mux, Kennung nach dem Löschen), Diener und
Kunde in zwei Tasks über 500 Runden, Besitzer endet ohne Freigabe ->
wartender REQUEST bekommt 1, Mux mit Freigabe aus einem anderen Task,
Strg+C beendet einen Wartenden (Semaphoren danach wieder anlegbar),
gebunden in der DOS-Box (RAM-Teil). Nicht geprüft: Rückkehr mit
`FAPI_ERR_INTR` bei eigenem Signalhandler.

## Stufe 3: gemeinsame Segmente

- `SHRSEG_ALLOC(Name, Größe)`: Speicher wie DosAllocSeg, dazu ein Platz
  in einer Kernel-Tabelle (Name, Seiten, Zähler). Jeder Task bekommt
  beim GET einen eigenen LDT-Eintrag auf denselben Speicher (Alias wie
  `D_ALIAS`, aber mit Zähler statt „nur Eintrag frei“).
- `GIVE`/`GETGIVEN` (OS/2 DosGiveSeg) ohne Namen: Selektor im Ziel-Task.
- Freigabe: DosFreeSeg/Task-Ende zählen herunter, beim letzten frei.
- Auslagern: Segmente mit mehreren Besitzern nicht verschieben/auslagern
  (`seg_compact`/`seg_out` überspringen sie) – sonst stimmen die anderen
  Deskriptoren nicht mehr.
- Test: zwei Tasks schreiben/lesen, zusammen mit Semaphore aus Stufe 2.

### Stand Stufe 3 (27.11.2026, in QEMU geprüft)

`kernel/shrseg.c` (KTEXT4, 1 KB), Verteiler `FAPI_SHRSEG`, Wrapper
`DosAllocShrSeg(Größe, Name)`, `DosGetShrSeg(Name)`, `DosGiveSeg(Selektor,
Task)` – alle liefern einen Selektor.

- Speicher über `seg_alloc` (mit Nullen), danach trägt der LDT-Eintrag
  `D_ALIAS`; Tabelle (32 Segmente, `NSHR`) im Kernelsegment, erst beim
  ersten Anlegen geholt: erste Seite, Seitenzahl, Grenze, Verweise, Name.
- Jeder Task hat seinen eigenen Selektor (LDT je Task). GIVE legt den
  Eintrag im Ziel-Task an und liefert dessen Selektor – der Geber teilt
  ihn dem anderen mit (z. B. über ein benanntes Segment). Ein eigenes
  GETGIVEN braucht es deshalb nicht. Ohne Namen (`DX` = 0) ist ein Segment
  nur weiterzugeben.
- Freigeben: `seg_free` meldet jeden freigegebenen Alias-Eintrag mit
  seiner Seite an `shr_unref`; der letzte Verweis gibt den Speicher
  zurück (auch beim Programmende, task_end läuft über seg_free).
- Verschieben/Auslagern: `seg_compact`/`seg_out` und SEG_REALLOC
  übergehen Alias-Einträge schon.
- RAM-Semaphoren in gemeinsamen Segmenten gehen zwischen Tasks (Ereignis
  = lineare Adresse, in allen Tasks gleich).
- Läuft **mit** Kernelsperre wie DosAllocSeg – die Speicherverwaltung
  steht noch darunter (Abbau s. u.).
- Nicht: Stub (MS-DOS), DOS-Boxen als Ziel von GIVE, Schutz „nur lesen“.

Geprüft mit `\DEMO\SHRTEST.EXE` (nur Platte): Fehlerfälle in einem Task
(doppelter/falscher Name, zwei Selektoren auf denselben Speicher,
Freigabe in beiden Reihenfolgen, 64 KB ohne Namen), Diener und Kunde in
zwei Tasks (Muster hin und zurück, RAM-Semaphoren im Segment, zweites
Segment per GIVE, Geber gibt zuerst frei), MEM davor/danach gleich.

## Stufe 4: Named Pipes

- `\PIPE\name` als Handle-Art `OF_NPIPE` (wie `OF_SOCK`): Server legt
  mit MAKE bis zu N Instanzen an (Puffer je Richtung, z. B. 4 KB im
  Kernelsegment), CONNECT wartet auf einen Client; Client öffnet über
  normales DosOpen auf `\PIPE\name` (FAPI_OPEN erkennt den Pfad).
- Byte- und Nachrichtenbetrieb, blockierend/nicht blockierend, PEEK,
  QSTATE, TRANSACT/CALL wie OS/2.
- Lesen/Schreiben über die vorhandenen Wege von DosRead/DosWrite (ohne
  Kernelsperre wie bei Pipes), Ende des Gegenübers -> 0 Byte / Fehler.
- Später über das Netz (SMB-Named-Pipes) – nicht in 6.5.
- DOS-Boxen: INT 21h 3Dh auf `\PIPE\…` über den DEM (wie MS-DOS mit LAN
  Manager) – erst nach Bedarf.

### Stand Stufe 4 (27.11.2026, in QEMU geprüft)

`kernel/npipe.c` (KTEXT4, 3 KB), Verteiler `FAPI_NPIPE`, Handle-Art
`OF_NPIPE` (task.h), Wrapper `DosMakeNmPipe`, `DosConnectNmPipe`,
`DosDisConnectNmPipe`, `DosPeekNmPipe`, `DosWaitNmPipe`,
`DosTransactNmPipe`, `DosCallNmPipe`.

- 8 Instanzen im System (`NNP`), je zwei Ringe zu 2 KB (`NPBUF`), alles in
  einem Kernelsegment (35 KB), erst beim ersten MAKE geholt. Mehr erst
  mit Stufe 5 (dann auch Puffergröße je Pipe).
- Kunde: `DosOpen("\\PIPE\\name")` – FAPI_OPEN fragt bei Pfaden, die mit
  `\` beginnen, zuerst `np_open` (unter der Sperre von FAPI_OPEN, schläft
  nicht). Ein echtes Verzeichnis `\PIPE` im Stamm ist damit nur noch mit
  Laufwerksbuchstaben erreichbar (wie bei OS/2). Keine Instanz lauscht ->
  FFFAh (dann DosWaitNmPipe), Name unbekannt -> FFFFh.
- Lesen/Schreiben/Schließen über DosRead/DosWrite/DosClose, **ohne
  Kernelsperre** (`fapi_nolock` wie Pipes und Sockets), Warten in Stücken
  wie bei den Semaphoren (Signal -> FFF1h). DosQHandType meldet HT_PIPE.
- Zustände DISC/LISTEN/CONN; schließt eine Seite, liest die andere den
  Rest und dann 0 Byte, Schreiben scheitert (PEEK meldet NPS_CLOSING).
  DISCONNECT des Dieners hängt den Kunden ab und leert die Puffer; das
  Handle des alten Kunden ist dann tot (Generation im Handle), die
  Instanz gleich wieder verwendbar.
- Nachrichtenbetrieb (`NP_MSG`): Längenwort im Ring, Nachricht bis 2046
  Byte, ein Lesen liefert höchstens eine; kleinerer Puffer -> Rest beim
  nächsten Lesen. TRANSACT/CALL nur dort. CALL hängt den Kunden ohne
  Handle an (`cltask`, `np_task_end` räumt auf, wenn er dabei endet).
- Seit 6.8 (27.12.2026, für `NAMPIPES.DLL`, `docs/OS2-1X.md`):
  `NPIPE_STATE`/`DosQNmPipeState` (`struct fapi_npstate`) mit je Seite
  nicht wartendem Betrieb (`NPM_NOWAIT`) und Bytelesen auf einer
  Nachrichten-Pipe (`NPM_BYTES`), Vorgabefrist, Richtung (`NP_INBOUND`,
  `NP_OUTBOUND`) und Höchstzahl der Instanzen. `data` nennt die
  Nutzbyte ohne die Längenwörter, die `avail` von PEEK mitzählt.
- Nicht: Stub (MS-DOS), DOS-Boxen (INT 21h 3Dh auf `\PIPE\`), Netz.

Geprüft mit `\DEMO\NPTEST.EXE` (nur Platte), Diener und Kunde in zwei
Tasks: Bytebetrieb 20 × 1000 Byte hin und zurück, besetzte Instanz,
unbekannter Name, Nachrichten mit 1/100/2046 Byte über TRANSACT, zu große
Nachricht, PEEK, Teil-Lesen einer Nachricht, zweimal CALL, Diener
schließt zuerst (Rest lesen, Dateiende, Schreiben scheitert); anonyme
Pipes (`|`) unverändert.

Platz: KTEXT4 danach 63.058 Byte (2,4 KB frei) – vor dem nächsten Modul
dort ein fünftes Codesegment anlegen oder IPC-Module verschieben.

## Dazwischen: Rest der Kernelsperre (vor Stufe 5/6)

Entscheidung des Nutzers (27.11.2026): der Abbau von `klock`, in
`docs/BIGLOCK.md` für 6.3 vorgesehen und liegen geblieben, kommt in 6.5 –
nach den Stufen 2–4 (die gleich ohne `klock` gebaut werden) und vor den
Threads. Grund: Threads teilen Handles, LDT und Speicher eines Prozesses,
genau die Tabellen, die noch unter `klock` stehen (Dateitabelle/Handles,
Pipes, Taskverwaltung, Speicher; Diskette mit eigener Sperre).

## Stufe 5: mehr Tasks (nach der Freigabe von 6.4)

- Kernelstapel und TSS aus DGROUP in Kernelsegmente (je Task eine Seite
  oder ein gemeinsames Segment); SS = DS-Annahme im Kernel-C prüfen
  (heute „Kernel-C setzt SS = DS voraus“) – deshalb wohl Stapel weiter
  in einem Segment, das als DS taugt, oder ein Umbau der Annahme.
- `NTASK` 8 -> 32 (Tabellen in Kernelsegmente: `task[]`, LDT-Block,
  `fpu_area`, Box-Tabellen je Task).
- Prüfen in 86Box (Scheduler, Boxen): Pflicht.

### Stand Stufe 5 (01.12.2026, Schritte A–C)

Gemessen (NTASK 8 -> 9): jeder Taskplatz kostete 3.410 Byte DGROUP, davon
1.536 Byte Kernelstapel; die VDD-Module VEMS 836 und VSB 616 Byte.

- A: GDT umgeordnet – feste Einträge (Treiber, Kernelsegmente, KCODE2/3/4,
  KCODEI, KIDATA, Fenster) vorn, dahinter `TASKG_IDX` mit TSS, LDT, SCR je
  NTASK und RWIN je NBOX. Feste Selektoren hängen nicht mehr an NTASK
  (MEMMAP 148h, KCODE2 228h, VWIN 230h, KCODE3 238h, KCODE4 260h, KCODEI
  268h, KIDATA 270h, KSTKPT 278h).
- B: Box-Tabellen (v86.c, redir.c, swap.c, vdd.c, dem.c, `park_owner`,
  `box_img`, `box_iname`) nur noch für `NBOX` = 8 Plätze; Boxen laufen nur
  in den Plätzen 0–7 (`ISBOX(t)`). `task_create` vergibt erst Plätze ab
  NBOX, ein DOS-Programm (`prog_kind`, 6.8) bekommt einen Boxplatz.
  VDD-Module: `VDD_NTASK` = NBOX.
- C: Kernelstapel über Paging (Entscheidung des Nutzers): die erste ganze
  Seite hinter DGROUP (`kstk_lin`/`kstk_off`) ist ein Fenster, jeder Platz
  hat eine eigene Stapelseite (`kstk_pg[t]`, mem_get beim ersten Start,
  bleibt). `task_jump` legt den Seitentabelleneintrag über den Selektor
  `KSTKPT` (Alias der Seitentabelle) um und lädt CR3 neu – mit gesperrten
  Interrupts, zwischen dem Umlegen und dem Sprung kein Stapelzugriff. Die
  Seitentabellen des Kernel-Alias sind dieselben wie die 1:1-Tabelle, ein
  Eintrag gilt also in allen Adressräumen (auch den Boxen). SS = DS
  bleibt; KSTACK jetzt 2048 Worte (4 KB). mem_init beginnt eine Seite
  später. `FRAME(t)` gilt nur noch für `current`. procfs zählt den freien
  Stapel über `kstk_unused(t)`.
- DGROUP 61.316 -> 49.120 Byte. Geprüft: QEMU 16 MB (zwei Boxen mit XCOPY,
  zwei GUIs) und 86Box 386DX/40 4 MB mit AHA-154x (zwei Boxen mit XCOPY,
  GUI, XCOPY vorn, MEM, VESA, TASKMAN, fünf Starts, fsck sauber).
- D: Befehlszeile und aktuelles Verzeichnis je Task (`task[].args/cwd`,
  389 Byte) in ein Kernelsegment (`tstr_sel`, Zugriff `TARGS(t)`/`TCWD(t)`
  als Fernzeiger), 287-Zustand (`fpu_sel`, nur mit Koprozessor) ebenso,
  `fpu_used` als Feld statt Bitmaske; LDT-Block über zwei Datenfenster
  (`LDTD` Tasks 0–15, `LDTD2` 16–31), je Task 512 Einträge erst ab 16 MB
  RAM, darunter 256 (16 MB je Programm), unter 3,5 MB 64; Hälften des
  Namensgedächtnisses (fat.c) 12 statt 16 KB (Segment < 64 KB). Danach
  `NTASK` 32: DGROUP 58.162 Byte. Gefunden: `(NTASK + 1) * FAPI_ENVSIZE`
  lief als `int` über (33.792) – kseg_alloc bekam einen Riesenwert, Panik
  „Kein Speicher für die Umgebung“. Zweiter Fund, nur in 86Box (386):
  `pvi_sw` (start.asm) liest beim Taskwechsel `pvi_t[t]` für jeden Platz,
  das Feld war mit Schritt B auf NBOX gekürzt – ab Platz 8 kam Müll, das
  `mov ecx, cr4` gab auf dem 386 #UD (Kernel-Panik bei 0008:0807; QEMU hat
  CR4). `pvi_t` hat wieder NTASK Einträge. Lehre: Felder, die Assembler
  mit beliebigem Task liest, nicht auf NBOX kürzen. Titelzeile zweistellig („Sitzung 12“),
  PS/KILL/PSTREE/TOP/TASKMAN/UPTIME bis 32 Plätze (zweistellige PIDs,
  TASKMAN rollt; mit einem älteren Kernel melden Plätze ab 8 einen Fehler).
  Geprüft QEMU: alle 32 Plätze belegt (12 losgelöste, 11 Sitzungen, zwei
  Boxen in den Boxplätzen, KILL 20, XCOPY 197/197, fsck sauber), 4 MB mit
  zwei Boxen (COMP gleich), 16 MB mit zwei GUIs; 86Box 386DX/40 4 MB mit
  AHA-154x: derselbe Test mit allen 32 Plätzen (XCOPY aus Box und vorn
  197/197, fsck sauber). DPMI (DOOM) nicht neu
  geprüft – die Box-Tabellen sind unverändert, nur auf NBOX begrenzt.

### Stand Stufe 5b (01.12.2026): Taskbereich, bis 96 Tasks, `TASKS=`

Anlass (Frage des Nutzers): OS/2 1.x hat `THREADS=` (Vorgabe 64, bis
einige hundert) – mit 32 lagen wir darunter. Entscheidung: umsetzen, weil
ein Platz erst Speicher kostet, wenn er benutzt wird.

- **Taskbereich** je Platz (kern.h `TD_*`, Selektor `TD_SEL(t)`, GDT-Eintrag
  `TD_IDX`): angelegt mit dem Kernelstapel in `slot_mem` beim ersten
  Gebrauch des Platzes, bleibt danach. Darin TSS (`TSS(t)`), Befehlszeile
  und Verzeichnis (`TARGS`/`TCWD`), 287-Zustand, Umgebung (`ENVP(t)`; nur
  die Systemumgebung bleibt in `env_sel`), Mitschrift/W-Puffer des
  Namensgedächtnisses (fat.c `UNI_SEL`), Pfad zum Nachladen (codeswap.c),
  `struct neexe` (neload.c), `sig_save`/`code_key`/`code_fsize`/`born`
  (`TSIGSAVE`/`TCKEY`/`TCFSIZE`/`TBORN`), Verzeichnisse auf anderen
  Laufwerken (`TD_DCWD`), zuletzt die LDT (`LDT(t, i)`; der 64-KB-Block mit
  LDTD/LDTD2 entfällt, die GDT-Plätze bleiben ungenutzt). Zwei Seiten je
  Platz. Freie Plätze zeigen auf eine gemeinsame leere Seite (`td_zero`):
  Lesen liefert leere Werte, Schreiben dorthin wäre ein Fehler.
- **NTASK 96** (Obergrenze), benutzbar `ntask` aus `TASKS=` (16–96, ohne
  Angabe 32 unter 8 MB, 64 unter 32 MB, sonst 96). Mehr passt nicht: DGROUP
  (56.588 Byte) und das Stapelfenster müssen zusammen in 64 KB – build.sh
  prüft das jetzt. Über 127 ginge es ohnehin nur mit breiteren Typen
  (`signed char` für Tasks in Dateitabelle und Pipes).
- **Sitzungen** eigene Grenze `NSES` 32 (`ses[]`, Maus-Warteschlangen,
  SCR-Einträge), vorher = NTASK.
- Gefunden: `KLOG_OFF` (DMESG-Ring im Segment von SUBST/JOIN) lag hinter
  NTASK × 4 dcwd-Einträgen – mit 96 Plätzen jenseits von 64 KB, die
  Ringschreiber trafen fremde Seiten (in QEMU: TSS eines Tasks genullt, #TS
  beim Wechsel; gefunden mit gdb-Überwachungspunkt auf das TSS). dcwd liegt
  jetzt im Taskbereich. Lehre: alles, was in einem Segment mit NTASK
  wächst, ab 32 Plätzen nachrechnen.
- Werkzeuge: PS/KILL/PSTREE/TOP/TASKMAN/UPTIME lesen 96 Plätze.
- Geprüft: QEMU 64 MB mit 80 losgelösten Programmen + Box + XCOPY (alle
  Plätze bis 90 belegt, KILL 85, XCOPY 197/197, fsck sauber), `TASKS=20`
  („Zu viele Programme gleichzeitig.“), 4 MB mit zwei Boxen, 16 MB mit zwei
  GUIs, 2 MB Start; 86Box 386DX/40 mit AHA-154x: 4 MB (Vorgabe 32 Plätze,
  alle belegt, Box, XCOPY aus Box und vorn 197/197, fsck sauber) und 16 MB
  (Vorgabe 64, 80 Programme gestartet: 64 Plätze belegt, danach „Zu viele
  Programme“, System bleibt bedienbar bis SHUTDOWN, fsck sauber).
- Testfalle: das Testskript run86.sh beendete alte 86Box-Instanzen nie (Muster
  `86Box -P` passt nicht auf `86Box -N -P`) – bei den Läufen zu Schritt C/D
  liefen ältere, nach SHUTDOWN stehende Instanzen auf demselben Abbild mit.
  Die Läufe zu 5b sind mit genau einer Instanz wiederholt.

## Stufe 6: Threads (nach Stufe 5)

- Thread = Task-Eintrag mit eigener TSS und eigenem Kernelstapel, aber
  gemeinsamer LDT und gemeinsamen Handles/Umgebung/Verzeichnis mit dem
  Prozess (`task.proc` zeigt auf den ersten Eintrag).
- `THREAD_CREATE(CS:IP, SS:SP)` wie DosCreateThread (Stapel stellt das
  Programm), `THREAD_EXIT`, Prozessende beendet alle Threads.
- Was heute je Task gilt, muss je Prozess gelten: Handles, LDT-Freigabe
  (`seg_free` erst, wenn kein Thread den Selektor mehr hält – über die
  Prozessgrenze sauber), Signale an Thread 1, `task_end`.
- Kernelsperre/Kontext je Thread (wie je Task), ein Thread im Kernel
  blockiert die anderen nicht.
- Test: Programm mit zwei Threads + Semaphore, Prozessende mitten im
  Warten, Strg+C, TASKMAN zeigt Threads.

### Stand Stufe 6 (01.12.2026, in QEMU und 86Box geprüft)

Auftrag des Nutzers: „Ja, mach Stufe 6 und danach den Tonthread“.

- Ein Thread ist ein Taskplatz wie ein Programm (eigenes TSS, Kernel-
  stapel, 287, DMABUF/Kontext, Sperren, Zustand). `task.proc` zeigt auf
  den ersten Thread (`PR(t)`, `ISTHR(t)` in task.h); freie Plätze und
  Prozesse haben `proc` = eigener Platz. Was dem Prozess gehört, geht
  über `PR`: LDT (`LDT()`), Befehlszeile, Verzeichnisse, Umgebung
  (`TARGS`/`TCWD`/`ENVP`/`dcwd`), Laufwerk (`task[PR].drive`, auch in
  `resolve_v` und den Belegt-Prüfungen), Standard-Handles, Besitzer in
  der Dateitabelle, Signale (DosSetSigHandler setzt beim ersten Thread),
  Rückgabewert, NE-Daten (`NEX`, `ne_ihnd`), Code zum Nachladen (`CSE`),
  Ton-Clients (aud_fapi), Kennungen der Systemsemaphoren (`opens`).
  Je Thread bleiben Besitzer einer Semaphore, Kindprozesse (EXEC aus
  einem Thread wartet dieser Thread), Named-Pipe-Aufrufe, UFS-Dienst.
- FAPI 6Bh `FAPI_THREAD`: CREATE (`struct fapi_thread`: IP, CS, SP, SS,
  DS; 0 = des Aufrufers; geprüft: Code-/Datensegment der eigenen LDT,
  keine DOS-Box), EXIT, SELF, STATE, SUSPEND (nur ein bereiter Thread
  außerhalb des Kernels, sonst FAPI_ERR_INUSE; neuer Zustand `T_SUSP`),
  RESUME. Neue Threads nur in den Plätzen hinter den Boxen.
- Ende: `thread_end` gibt nur den Platz frei. `task_end` eines Prozesses
  beendet erst alle Threads. `proc_quit` (DosExit, Ausnahme in einem
  Thread, Code nicht nachladbar) wartet, bis kein anderer Thread mitten
  in einer Operation steht (`pin_op`), und schläft dabei je einen Takt
  (`nap`, 01.01.2027; vorher drehte es ohne Interrupts und hielt die ganze
  Maschine an, wenn der andere auf die Platte wartete; Prüfung
  `tests/durchsicht/kern/absturz.sh`). Strg+C, TASKMAN und PROC_KILL
  treffen immer den Prozess. Wird ein anderer Prozess beendet, hält
  `task_end` ihn samt Threads zuerst an (`kf_dying`, `kill_req` Bit 1,
  02.01.2027): Seine Segmente gehen vor den Dateien, und deren Schließen
  wartet auf Diskette, Platte oder Netz. Vorher lief er in dieser Zeit noch
  einmal und kehrte in ein freies Codesegment zurück, der Kernel hielt mit
  #GP an (THUMB.EXE, vom Datei-Manager beendet; Prüfung
  `tests/durchsicht/kern/abbau.sh`).
- Auslagern (codeswap.c): Threads sind keine eigenen Kandidaten
  (`task_ok`), „laufender Task“ heißt laufender Prozess (`CURP`),
  `kf_in_op` prüft alle Threads ausser dem laufenden.
- Scheduler: der zuletzt von einem Treiber geweckte Task kommt beim
  nächsten Wechsel zuerst dran (`run_pref`). Gefunden mit zwei
  rechnenden Threads neben XCOPY: jeder Sektor wartete, bis alle Rechner
  ihre ganze Scheibe hatten (8 Dateien in 2 Minuten; mit zwei BUSY fiel
  es weniger auf).
- PROC_INFO: Art 3 = Thread, `rsv` = Prozess. TASKMAN „Thread von nn“,
  PS/PSTREE/TOP „[Thread]“, Zustand 4 „steht“/`T`; TASKMAN und KILL
  beenden über den Prozess.
- Kosten: ein Thread belegt einen Taskplatz (Kernelstapel 4 KB,
  Taskbereich 8 KB, DMABUF/Kontext). Erstes Codesegment 64.408 Byte
  (gut 1 KB frei).
- Test `\DEMO\THRTEST`: zwei Zähler unter einer RAM-Semaphore, Handles/
  Verzeichnis/Segmente gemeinsam, Anhalten/Fortsetzen, 287 je Thread;
  `W` (Prozessende mit wartendem und rechnendem Thread), `X` (DosExit
  aus einem Thread, ERRORLEVEL 7), `E` (#GP im Thread beendet den
  Prozess), `K` (Strg+C/TASKMAN). Geprüft: QEMU 16 und 4 MB (dazu XCOPY,
  COMP, CHKDSK, DOS-Box neben zwei rechnenden Threads; MEM nach mehreren
  Läufen gleich) und 86Box 386DX/40 mit 4 MB (dasselbe, fsck sauber).

## Stufe 7: Warteschlangen, Prioritäten, Zeitgeber

- Warteschlangen (`\QUEUES\…`): Einträge mit Zeiger in gemeinsames
  Segment wie OS/2 (FIFO/LIFO/Priorität), READ blockiert.
- Prioritäten: Klassen idle/normal/zeitkritisch wie OS/2, der Scheduler
  bevorzugt höhere Klassen; DOS-Boxen bleiben „normal“.
- Zeitgeber: DosTimerAsync/Start setzen eine Systemsemaphore.

### Stand Stufe 7 (01.12.2026, in QEMU und 86Box geprüft)

Auftrag des Nutzers: „dann los.“ (nach der Frage, welche Stufen noch
fehlen).

- `kernel/ipc7.c` (KTEXT2, seit 01.12.2026 KTEXT5), ohne Kernelsperre wie die Semaphoren
  (`fapi_nolock`): Tabellen ändern sich nur zwischen Schlafpunkten und
  bei gesperrten Interrupts.
- FAPI 6Eh `FAPI_TIMER` (`struct fapi_timer`): ASYNC einmal, START
  regelmäßig, STOP. Bei Ablauf wird eine Systemsemaphore freigegeben
  (`sem_sysref`/`sem_tclear` in sem.c) – wie bei OS/2 1.x nur System-
  semaphoren, so schreibt der Kernel nie in Speicher eines Programms, das
  gerade nicht läuft. 16 Zeitgeber, geprüft in `tmr_poll` (preempt und
  Scheduler); wer lange nicht drankam, wird nicht nachgeholt. Enden mit
  dem Prozess (`ipc7_end` in task_end).
- FAPI 6Ch `FAPI_QUEUE` (`struct fapi_queue`): CREATE/OPEN `\QUEUES\…`
  (24 Schlangen, bis 6.6 16, zu 64 Einträgen in einem Kernelsegment, beim ersten
  Anlegen), WRITE (Kennwort, Länge, Fernzeiger auf die Daten – wie OS/2
  nur weitergereicht, die Daten liegen z. B. in einem gemeinsamen Segment
  aus Stufe 3 –, Priorität 0–15), READ/PEEK (Einträge stehen in Lese-
  reihenfolge; `elem` 0 = erster, sonst der von PEEK gezeigte; `ms`
  0 = nicht warten -> FAPI_ERR_AGAIN, sonst FAPI_ERR_TIMEOUT), PURGE,
  QUERY, CLOSE (der Besitzer löscht sie). Lesen nur der Besitzer, `pid`
  meldet den Schreiber.
- FAPI 6Dh `FAPI_PRTY` (`struct fapi_prty`): `task.prty` = Klasse << 5 |
  Stufe (Leerlauf 1, normal 2, zeitkritisch 3; Stufe 0–31), für einen
  Thread, den Prozess oder den Prozessbaum; neue Tasks normal/0, Threads
  erben. DOS-Boxen bleiben normal. Scheduler (`sched_in`): unter den
  bereiten der mit dem höchsten Wert, bei gleichem der eben Geweckte
  (`run_pref`), sonst wer am längsten wartet (seit 27.12.2026; vorher
  reihum ab dem zuletzt Gelaufenen, dabei verschob jeder kurz geweckte
  Thread den Anfang, und eine rechnende DOS-Box kam immer wieder vor ihrem
  Nachbarn dran); wer 3 s bereit war, ohne dranzukommen
  (`task.seen`), geht einmal vor allen anderen (wie MAXWAIT bei OS/2).
- Test `\DEMO\IPCTEST`: Zeitgeber einmal/regelmäßig/anhalten, Schlangen
  FIFO/LIFO/PRIORITY mit PEEK und gezieltem READ, Warten mit Frist, ein
  Thread und ein zweites Programm (`IPCTEST W`) schreiben, Leerlauf-
  Thread neben normalem, höhere Stufe verdrängt die niedrigere. Geprüft:
  QEMU 16 und 4 MB (dazu THRTEST, XCOPY, COMP, CHKDSK, DOS-Box; fsck
  sauber) und 86Box 386DX/40 mit 4 MB (dasselbe).
- Dabei gefunden (älter, nur in QEMU): ein Fehler von QEMU 8.2 (TCG).
  Watcom springt in großen Objekten (v86.o, 63 KB) in den gemeinsamen
  Schluss einer weit entfernten Funktion; der 16-Bit-Sprung läuft über
  Offset 0/10000h um. QEMU kürzt den IP dabei nicht, wenn das ungekürzte
  Ziel auf derselben 4-KB-Seite liegt wie der Sprung (`gen_jmp_rel`), und
  landete hier mitten in `v86_destroy` – Kernel-Panik beim Ende einer
  DOS-Box, sobald KTEXT2 um gut 2 KB wuchs (die Lage von KTEXT3 rückte
  passend). Echte CPUs, 86Box und KVM kürzen richtig. `tools/wrapcheck.py`
  (in build.sh) sucht solche Sprünge in KTEXT2–4 und füllt die Gruppe
  davor auf (`KPAD2`/`KPAD3` in start.asm), bis keiner mehr gefährlich
  liegt – am 01.12.2026 480 Byte in KTEXT2. Gefunden mit gdb an QEMU (`-s -S`,
  Haltepunkte auf linear 80000000h + Gruppe + Offset) und `-d exec,in_asm
  -dfilter`: der Übersetzungsblock vor dem falschen Ziel endete mit
  `E9 37 0E`.

## Offene Fragen (vor Stufe 5/6 klären)

- Kernelstapel außerhalb von DGROUP vs. „SS = DS“ im Kernel-C.
- Wie viele Tasks auf dem 386 mit 4 MB sinnvoll sind (Speicher je Task:
  LDT 4 KB, DMABUF/Kontext-Seite 4 KB, Kernelstapel).
- Gerätemonitore (DosMon*) für Tastatur/Maus – erst mit Bedarf.

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **AT-DOS 6.5: IPC wie OS/2 1.x** (Entscheidung des Nutzers, 27.11.2026:
  auf `main`, erscheint mit 6.5; 6.4 nur Fehlerbehebungen): Entwurf in
  `docs/FAPI-IPC.md` – Reihenfolge DosLoadModule (FAPI 67h), Semaphoren
  (68h, RAM und `\SEM\`), gemeinsame Segmente (69h), Named Pipes (6Ah,
  `\PIPE\`), dann nach der Freigabe von 6.4 mehr Tasks (NTASK 8 ->
  32 erledigt 01.12.2026, Stand in `docs/FAPI-IPC.md` „Stand Stufe 5“:
  Kernelstapel je Task über Paging, Boxen nur in Plätzen 0–7, Befehlszeile/
  Verzeichnis/287-Zustand in Kernelsegmenten `TARGS(t)`/`TCWD(t)`/`fpu_sel`;
  Lehre: `(NTASK + 1) * FAPI_ENVSIZE` lief als int über – Größen mit
  NTASK immer `unsigned long`; danach Stufe 5b auf Frage des Nutzers nach
  `THREADS=` von OS/2: Taskbereich je Platz (kern.h `TD_*`, TSS/LDT/
  Umgebung/dcwd … in zwei Seiten, erst beim Gebrauch), NTASK 96, `TASKS=`
  16–96 in CONFIG.SYS, Sitzungen `NSES` 32; build.sh prüft, dass DGROUP +
  Stapelfenster in 64 KB passen) und Threads (6Bh; erledigt 01.12.2026,
  „Stand Stufe 6“ in `docs/FAPI-IPC.md`: Thread = Taskplatz mit
  `task.proc`, Prozessdaten über `PR(t)` – neue Kernelteile, die Daten
  je Programm anfassen, immer über PR; Scheduler nimmt den zuletzt
  geweckten Task zuerst (`run_pref`); erstes Codesegment 64.408 Byte –
  vor mehr Code im ersten Segment Seltenes auslagern; Test
  `\DEMO\THRTEST`, geprüft QEMU + 86Box 386DX/40; danach Tonthread
  der GUI, `docs/GUI-WIN16.md` „Stand: Tonthread“), zuletzt
  Warteschlangen, Prioritäten, Zeitgeber (6Ch–6Eh; erledigt 01.12.2026,
  „Stand Stufe 7“ in `docs/FAPI-IPC.md`: `kernel/ipc7.c` (heute KTEXT5),
  Scheduler nach `task.prty`, MAXWAIT 3 s, Test `\DEMO\IPCTEST`, geprüft
  QEMU + 86Box 386DX/40; dabei gefunden: QEMU 8.2 führt 16-Bit-Sprünge
  über die 64-KB-Grenze falsch aus, wenn das ungekürzte Ziel auf derselben
  Seite liegt – build.sh prüft mit `tools/wrapcheck.py` und füllt KTEXT2/
  KTEXT3 auf; für KTEXT2 selbst gibt es kein Auffüllen – meldet build.sh
  dort „Sprünge über 64 KB“, das erste Codesegment um 16 Byte ändern). 67h–6Eh sind auf
  beiden Linien frei (5.x bis 5Eh, main bis 66h). Stufe 1 DosLoadModule
  erledigt (27.11.2026, auch für FX-Programme, Start-Routinen über
  `NE_RSTUB`; in QEMU geprüft, Stand in `docs/FAPI-IPC.md`). Stufe 2
  Semaphoren erledigt (27.11.2026, `kernel/sem.c` in KTEXT4, FAPI 68h ohne
  Kernelsperre, `FAPI_ERR_INTR` FFF1h, Test `\DEMO\SEMTEST`, in QEMU
  geprüft – Test /tmp/claude-0/sem/go.sh). Stufe 3 gemeinsame Segmente
  erledigt (27.11.2026, `kernel/shrseg.c`, FAPI 69h mit Kernelsperre,
  Einträge mit `D_ALIAS`, seg_free -> `shr_unref`; Test `\DEMO\SHRTEST`,
  in QEMU geprüft). Stufe 4 Named Pipes erledigt (27.11.2026,
  `kernel/npipe.c`, FAPI 6Ah und `OF_NPIPE` ohne Kernelsperre, Kunde über
  DosOpen `\PIPE\name` -> `np_open`; Test `\DEMO\NPTEST`, in QEMU
  geprüft). KTEXT4 danach 63.058 Byte – voll; seit 01.12.2026 fünftes
  Codesegment KTEXT5 (KCODE5 288h = KCODE3_IDX + 10, Taskeinträge
  rücken eins nach; build.sh `K5MODS`, Gruppe CGROUP5 zwischen CGROUP4
  und CGROUPI, `KPAD4` für wrapcheck) mit sem, shrseg, npipe, ipc7 und
  neload (21,8 KB) – KTEXT4 danach 44,6 KB. Rückport nach 5.x
  (Durchsicht 27.11.2026): Semaphoren, gemeinsame Segmente und Named Pipes
  gingen mit kleinem Aufwand (67h–6Eh dort frei), DosLoadModule nicht
  (kein NE-Lader). Entscheidung des Nutzers, 27.11.2026: NE-Lader und
  GUI auf 5.x vorerst nicht geplant; über den IPC-Rückport ist noch nicht
  entschieden. Idee des Nutzers dazu (27.11.2026, kein Plan): die eigene GUI
  könnte nach 5.x, Windows-3.1-Programme auf dem 286 eher noch nicht –
  technisch dieselben Voraussetzungen (GUI.EXE ist NE: NE-Lader, FAPI 66h,
  größere LDT als 16 Einträge; sparen ließe sich nur das Lauffähigmachen
  der großen Windows-Programme). Tempo des Schattenbilds auf dem 286
  ungemessen. Reihenfolge (Entscheidung des
  Nutzers, 27.11.2026): Stufen 3–4 ebenfalls ohne `klock`, dann der Rest
  des Lock-Abbaus aus `docs/BIGLOCK.md` (Dateitabelle/Handles, Pipes,
  Taskverwaltung, Speicher, Diskette), erst danach mehr Tasks und Threads.
  Lock-Abbau Schritt 1 (28.11.2026, `docs/BIGLOCK.md` „Stand 6.5“):
  Bestandsaufnahme – `klock` ist seit Phase 6 vor allem die Marke für den
  Kontexttausch (`ctx_take`); über ein Warten gehalten wurde sie nur noch
  von der Diskette, der Auslagerungsdatei (`kf_swap_rw`, gemeinsamer
  `sw_buf`), `bc_wb` ohne eigene Ablage und `bkl_hold`. Diskette erledigt:
  eigene Sperre `kf_fd_lock` (dl_owner[NDRV]), Einsprünge von floppy.c mit
  Sperre, innen `*_i`; Besitzer des geänderten Spurpuffers `tb_own`,
  `fd_sync_own` am Ende eines Aufrufs (fat_flush, fapi_dispatch, box_fapi,
  dasd), `fd_sync` nur noch für blk_flush. Geprüft QEMU und 86Box
  386DX/40 (Test /tmp/claude-0/fdl/go.sh; 86Box-VM `nfd` mit
  fdd_01_turbo = 0 und Ketten-Startsektor auf der Testdiskette, damit das
  BIOS von der Platte startet). Schritt 2 (28.11.2026): Auslagerungsdatei
  bleibt unter `klock` (Befund in BIGLOCK.md: Seitentabellen aller Boxen,
  halb aufgebaute Boxen, codeswap.c – eine Sperre nur für `sw_buf` reicht
  nicht; zurückgestellt). Durchsicht der Aufrufe: QHANDTYPE, SEEK, DUP,
  CACHEINFO jetzt in `fapi_nolock` (Regel: schläft nie und fasst keinen
  Kontextpuffer wie fi_buf/fi_u an); `box_fapi` nimmt den Weg ohne Sperre
  nur für SEEK/QHANDTYPE/DUP (dem.c hält Zustand über mehrere Aufrufe im
  Kontext – ein schlafender Aufruf ohne Sperre tauschte ihn nicht);
  `fapi_kcall` gilt nur noch für den einen Aufruf. Geprüft QEMU 16 und
  4 MB (Test /tmp/claude-0/lk2/go.sh). Damit ist der Lock-Abbau für 6.5
  abgeschlossen: `klock` ist Kontextmarke; ganz ohne erst mit 7.0. Als
  Nächstes Stufe 5 (mehr Tasks) – erst nach der Freigabe von 6.4.
  Lock-Abbau Teil 1 (Auftrag des Nutzers nach 6.4, 30.11./01.12.2026,
  `docs/BIGLOCK.md` „Lock-Abbau Teil 1“): Kontextablage über `mem_get_low`
  (7ab4fe7), NE-Lader mit eigener Sperre `kf_ne_lock` (`NE_DL` in
  dl_owner, vorher Laufwerkssperre abgeben; `mod_drop`/`ne_ulk` geben
  DLLs ohne Benutzer erst nach dem Laden frei). Verworfen: Laufwerks-
  sperre sofort weiterreichen (47 statt 43 s). Bleibt: DEVLOAD,
  Taskende, Auslagerung. Gefunden (älter, offen): Cache fällt bei 3 MB
  mit vier Boxen auf 0 und wächst nie wieder (Untergrenze versucht und
  verworfen: FreeCOM in der Box scheiterte, schneller wurde es nicht –
  unter der Untergrenze 4 MB/zwei Boxen zu wenig Speicher, BIGLOCK.md).
  Behoben (01.12.2026): GUI.EXE-#GP bei 4 MB neben Boxen – VioSetGfx holt
  den Grafikpuffer jetzt mit Kernelsperre über mem_get (Auslagern), GUI.EXE
  prüft VioSetGfx/VioGetPhysBuf; geprüft QEMU. Testfalle: vor jedem
  QEMU-Lauf alte Instanzen beenden (`pkill -9 -f qemu-system`) – eine
  hängengebliebene hielt die Platte gesperrt und schrieb ins selbe
  Port-E9h-Protokoll (Messungen verfälscht).
