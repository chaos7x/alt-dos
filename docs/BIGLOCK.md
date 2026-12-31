<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Plan: Big Lock abbauen – über die Versionen

Stand: 15.11.2026, Wunsch des Nutzers: die eine Kernelsperre `klock` ist
weg, bevor 7.0 auf 32 Bit umstellt. **Nachtrag 21.12.2026**: Kontext je
Task, Laufwerks- und Objektsperren sind umgesetzt (Abschnitte „Stand
6.2“ und „Stand 6.5“); `klock` gibt es noch, vor allem als Marke für den
Kontexttausch, und entfällt erst mit 7.0. Anlass:
Loop-Laufwerke, siehe [LOOP-DBLSPACE.md](LOOP-DBLSPACE.md).

## Warum es geht

- Ein Prozessor: immer nur ein Task im Kernel (anders als Linux, das
  seine große Sperre wegen SMP erst 2011 ganz los wurde).
- Der Kernel wird nie unterbrochen (Präemption nur aus Ring 3). Das
  bleibt so. Zu schützen ist nur, was über einen **Schlafpunkt** lebt:
  ProcBlock im Treiber, `yield`, `sleep_ticks`.

„Big Lock weg“ heißt nicht „Kernel unterbrechbar“, sondern: an jedem
Schlafpunkt gibt der Task die globale Sperre ab, und alles, was er dort
hält, ist seins (Kontext je Task) oder durch eine feine Sperre
geschützt. Phase 6 hat das für Treiberaufrufe schon gemacht (Laufwerks-,
Treiber-, Gerätesperren, Kontext je Task).

Kein Konzeptionsfehler: 5.0 war kooperativ auf dem 286, globaler Zustand
war dort das Einfachste und Sparsamste; zur Last wurde er erst mit
Präemption, Boxen und parallelen Plattenzugriffen. So fingen auch Unix,
OS/2 1.x und Linux 2.0 an.

## Zwischenschritt: Verschachtelungstiefe 2

Ein Task darf genau einen geschachtelten Dateisystemaufruf machen –
Loop-Gerät auf seinen Träger. Kontext von fat.c, DMABUF und FAT-Cache je
Task zweimal (zweite Seite nur, wenn ein Loop eingehängt ist). Auf
Ebene 2 hält der Task zusätzlich die Laufwerkssperre des Trägers;
Reihenfolge immer Loop -> Träger, daher keine Verklemmung. Damit kommt
das Loop-Backend „durchs Dateisystem“.

## Plan je Version (Vorschlag)

| Version | Thema | Big Lock |
| --- | --- | --- |
| 6.1 | Loop, DriveSpace | fat.c: globale Variablen in eine Struktur je Operation; danach Tiefe 2 + Loop-Backend durchs Dateisystem |
| 6.2 | Netzwerk | Sperren für Objekte statt Laufwerke (FAT-, Verzeichnis-, EA-Cache einzeln); ISO9660.IFS und Redirector wie fat.c; Netzstapel von Anfang an ohne `klock` – erledigt, siehe „Stand 6.2“ |
| 6.3 | VirtIO, SMB/Domäne | übriger Kernel: Dateitabelle/Handles, Pipes, Taskverwaltung, Speicher prüfen und markieren; Diskette mit eigener Sperre; `klock` entfällt, alle FAPI-Aufrufe wie heute `fapi_nolock` |
| 6.5 | IPC wie OS/2 1.x (docs/FAPI-IPC.md) | begonnen, siehe „Stand 6.5“ – der Rest aus der Zeile „6.3“ (dort liegen geblieben: 6.3/6.4 wurden Box-Module und eigener DOS-Kern) – Entscheidung des Nutzers, 27.11.2026: nach Semaphoren/gemeinsamen Segmenten/Named Pipes (die ohne `klock` entstehen), vor den Threads |
| 6.x danach | nach Bedarf | mehrere Aufträge je Treiber (AHA154X mehrere CCBs, NCR mit Trennen) |
| 7.0 | 32 Bit | Kernel von der ersten Zeile an wiedereintrittsfest: Zustand je Aufruf, Aufträge durch Schichten (wie NT-IRPs), Arbeitsfäden; Loop durchs Dateisystem, Extents nur für die Auslagerungsdatei |

## Regeln

- Grenzen bei 16 Bit: DGROUP ist voll – neuer Zustand in die Seite des
  Tasks (`dmab_pg`/Kontext) oder in Kernelsegmente; Kernelstapel 768
  Worte, keine großen Puffer auf den Stapel.
- Pflicht nach jedem Schritt: zwei XCOPY auf verschiedenen Laufwerken
  gleichzeitig, DOS-Box daneben, CHKDSK und fsck sauber, Test auf dem
  386 mit 4 MB (Untergrenze) und in 86Box beim Nutzer.
- Schnittstellen nach außen (FAPI, Treiber-DevHlp) ändern sich dadurch
  nicht.

## Stand 6.2 (19.11.2026)

Bestandsaufnahme vor dem Umbau: der grösste Teil der Zeile „6.2“ war mit
Phase 6 schon erledigt – Laufwerkssperre je Laufwerk (auch FAT12/16),
EA-Namenscache mit eigener Sperre (`VK_EA`), FAT-Cache je Task, Kontext je
Task für fat.c, kernel.c und den Redirector (redir.c), Netzstapel ohne
`klock` (FAPI_NET ist `fapi_nolock`, eigene Sperren im Modul).

Übrig war die Brücke zu den IFS-Modulen: ein gemeinsamer Auftrag `ireq`
und eine Sperre `MOD_DL` für alle Module und alle CD-Laufwerke, dazu der
Zustand von ISO9660.IFS in globalen Variablen. Jetzt:

- `ireq` liegt im Kontext je Task (`kern_ctx`), `MOD_DL` entfällt – die
  Laufwerkssperre reicht (Reihenfolge Laufwerk -> Treiber).
- ISO9660.IFS hält alles, was über einen Lesezugriff lebt (Einhängedaten,
  Eintrag, UCS-2-Name, Rock-Ridge-Fortsetzungen, Puffer von fill_alias/
  namepath), in einer Struktur je Gerät; vier Plätze, bei Bedarf einem
  Gerät zugeordnet (frei, sonst der älteste, der gerade nicht arbeitet –
  dessen nächster Auftrag hängt neu ein). Der Zeiger auf den Platz wird
  nach jedem Lesen (Schlafpunkt) neu gesetzt. Modul 16 KB statt 9 KB.

Gemessen (QEMU, zwei gedrosselte CDs an IDE und NCR): jede allein 62 s,
beide gleichzeitig 61 s – mit dem alten wie mit dem neuen Stand. Die alte
Sperre fiel in QEMU nicht auf (die Zeit liegt im Treiber, unter der Sperre
je Gerätegruppe). Der Gewinn ist die fehlende gemeinsame Sperre, nicht
Tempo. Geprüft: beide CDs gleichzeitig nach C: (Inhalte gleich), fünf
Geräte reihum (CD + vier ISO-Loops, verdrängt Plätze) mit langen Namen,
Kopien bytegleich, DOS-Box auf ein Loop-Laufwerk, 16 und 4 MB, fsck sauber.

Für 6.3 bleibt (Tabelle): Dateitabelle/Handles, Pipes, Taskverwaltung,
Speicher, Diskette mit eigener Sperre, dann `klock` weg.

## Stand 6.5 (28.11.2026): Bestandsaufnahme und Diskette

Vor dem Umbau nachgesehen, was `klock` heute noch tut. Seit Phase 6 gibt
ein Task sie an fast jedem Schlafpunkt ab (`proc_block` mit `may_rel`,
Warten auf Laufwerks-/Treibersperren, freiwilliges Warten) und bekommt
danach seinen Kontext zurück (`ctx_take`). Sie ist damit vor allem die
**Marke, wessen Stand gerade in den statischen Puffern steht** (Pfade,
Sammler von fat.c, Redirector, DEM) – und nur dort eine echte Sperre, wo
sie über ein Warten hinweg gehalten wird. Das waren noch vier Stellen:

| Stelle | hielt `klock` über | Stand |
| --- | --- | --- |
| Diskette (floppy.c) | jeden Zugriff: Motoranlauf, Suchen, Spur lesen/schreiben | **erledigt**, eigene Sperre (s. u.) |
| Auslagerungsdatei (`kf_swap_rw`) | Lesen/Schreiben einer Seite; gemeinsamer Puffer `sw_buf` | offen: eigene Sperre für `sw_buf` |
| Platten-Cache ohne eigene Ablage (`bc_wb`, Zweig ohne `ctx_room`) | Schreiben direkt aus dem Cache-Fenster | bleibt (nur bei Speichermangel oder vor dem Start der Tasks) |
| Hausarbeit (`bkl_hold`: Herunterfahren, Treiber laden/entladen, Beenden fremder Tasks) | die ganze Arbeit | bleibt bewusst: „alle anhalten“ |

Diskette: Controller und Spurpuffer gehören jetzt dem Task, der die
Sperre der Diskette hält (`kf_fd_lock`/`kf_fd_unlock` in kernel.c, Platz
`dl_owner[NDRV]`, seit 6.2 frei); alle Einsprünge von floppy.c (`fd_read`,
`fd_write`, `fd_sync`, `fd_check`, `fd_format`) nehmen sie, innen rufen
sie die Fassungen ohne Sperre (`*_i`). Solange ein Task sie hält, gibt
`proc_block` die Kernelsperre ab wie bei einem Treiberauftrag. Neu dabei:
Geändertes im Spurpuffer hat einen Besitzer (`tb_own`). Am Ende eines
FAPI-Aufrufs schreibt nur er es weg (`fd_sync_own`) – sonst schriebe jeder
Task, der gerade irgendeinen Aufruf beendet, fremde Daten und bekäme
deren Fehler (schreibgeschützt). Muss ein anderer den Puffer vorher
räumen (andere Spur, `blk_flush`) und scheitert das, merkt floppy.c den
Fehler (`tb_lost`) und meldet ihn dem Besitzer bei dessen `fd_sync_own`.

Geprüft: QEMU (XCOPY von A: und nach A: losgelöst, daneben XCOPY/COPY auf
C:, CHKDSK A:, Inhalte gleich, fsck beider sauber; mit einem Zähler über
Port E9h: vorher wartete ein Task auf die Kernelsperre, während der andere
in der Diskette schlief, jetzt nie – QEMUs Diskette antwortet aber fast
sofort) und 86Box 386DX/40 mit AHA-154x und Diskettenlaufwerk ohne
„Turbo“ (derselbe Ablauf, Inhalte gleich, fsck sauber).

### Auslagerungsdatei: bleibt vorerst unter `klock` (Befund)

Nachtrag 22.12.2026: Der Riegel `swap_excl` umschließt jetzt das ganze
Aus- und Einlagern der Box-Seiten, `swap_make_run` und `sa_out`, nicht nur
das E/A – beim Warten auf die Laufwerkssperre geht `klock` an andere, sie
allein schützte `sw_buf` und die Einträge nicht (`docs/SPEICHER.md`,
„Fehler unter Speichermangel“).

Nachtrag 30.12.2026 (6.9 und 6.8.2): Mit vier Boxen und 2 MB stand das
System etwa bei jedem dritten bis zweiten Start. War beim Anlegen des Tasks
kein Platz für seinen Kontext (`dmab_new`, 4 Seiten am Stück), lief er ohne
und gab `klock` beim Warten auf `swap_excl` nicht ab (`ctx_room`); der
Inhaber des Riegels wartete seinerseits auf `klock`. Jetzt wird der Kontext
vor dem Laden belegt, und mit Auslagerungsdatei startet ohne ihn nichts
(„kein Speicher“). Prüfung: `HAELT=50 tests/durchsicht/box/voll.sh`.

Nachgesehen, ob eine eigene Sperre für den Puffer `sw_buf` reicht. Sie
reicht nicht – an `klock` hängt dort mehr:

- swap.c schützt damit die Seitentabellen **aller** Boxen, den Kopf der
  Auslagerungsdatei (Uhrzeiger, Bitmap) und den Puffer über das ganze
  Aus-/Einlagern; wer eine Seite braucht, die gerade unterwegs ist, wartet
  auf `klock` und liest danach.
- codeswap.c (Code nachladen, Segmente verschieben und auslagern) braucht
  `klock` ohnehin für den Kontext von fat.c (die EXE wird gelesen) und
  ruft dabei das Seiten-E/A von swap.c.
- Wer eine Box aufbaut (`v86_create`, `load_img`), holt Seiten und füllt
  sie danach über ein Fenster. Gäbe `kf_swap_rw` die Sperre ab, könnte ein
  anderer Task in dieser Zeit genau solche Seiten auslagern.

Ein Umbau hieße: eine Sperre für swap.c **und** codeswap.c, jede Seite,
die ein Erbauer noch in der Hand hat, als „nicht auslagerbar“ markieren,
und alle Aufrufer von `mem_get`/`vp_alloc` darauf prüfen, dass sie einen
neuen Schlafpunkt mit Abgabe vertragen. Der Gewinn: während eine Seite
(4 KB) gelesen oder geschrieben wird, könnten andere in den Kernel –
spürbar nur auf Rechnern unter Speicherdruck. Zurückgestellt, bis es
jemand misst; für Threads und mehr Tasks ist es nicht nötig.

### Durchsicht der Aufrufe mit `klock` (28.11.2026)

Regel für `fapi_nolock`: ein Aufruf darf ohne Sperre laufen, wenn er
**nie schläft** und **keinen Puffer des Kontexts** anfasst (`fi_buf`,
`fi_canon`, `fi_de`, `fi_u`, Zustand von fat.c/Redirector/DEM) – dann ist
er zwischen zwei Schlafpunkten unteilbar und stört keinen Task, der
mitten in einer Operation steht. Oder er schläft nur an Stellen mit
eigenem Schutz und hält nichts im Kontext (Konsole, Pipes, Netz, Ton,
Semaphoren, Named Pipes). Jeder Aufruf mit Sperre kostet sonst, sobald
ein anderer Task mitten in einer Operation steht, zwei Kopien des
Kontexts (einige KB).

| Tabelle | Aufrufe | Befund |
| --- | --- | --- |
| Dateitabelle/Handles | QHANDTYPE, SEEK, DUP | schlafen nie, kein Kontext: **jetzt ohne Sperre** (auch aus der Box über `box_fapi`) |
| | CLOSE, DUP2 | `of_release` -> `ifs_close` schläft und braucht fat.c: mit Marke |
| | OPEN, CREATE, READ/WRITE auf Dateien, NEWSIZE, FINDENTRY, DELETE, MKDIR, RMDIR, MOVE, SETFINFO, LABEL, FREESPACE, QFSINFO, CHDIR, QCURDIR, SELECTDISK | Dateisystem: mit Marke, geschützt durch die Laufwerkssperre |
| Pipes | READ/WRITE auf Pipes | schon ohne Sperre |
| | PIPE | benutzt `fi_u.hh` (zwei Worte) – bleibt, selten |
| Anzeige | CACHEINFO | **jetzt ohne Sperre**; SYSINFO, BUSINFO, QJOIN, QSUBST, SETTITLE, KLOG benutzen `fi_buf` oder Fenster – bleiben, selten |
| Taskverwaltung | EXECPGM, EXIT, PROC (KILL), SHUTDOWN, DRIVER, LOOP, MODULE | laden Dateien bzw. beenden fremde Tasks: mit Marke, EXIT/KILL nur außerhalb einer Operation (`in_op`) |
| Speicher | ALLOCSEG, FREESEG, SHRSEG, SEGCTL | `mem_get` kann auslagern (s. o.); wer ohne Marke im Kernel steht, gilt nicht als „mitten in einer Operation“ und darf verschoben werden (`seg_compact`) – bleibt mit Marke |
| Platten roh | OPENDRIVE, OPENDISK, FMTTRACK, EJECT, DISKINFO | mit Marke, Laufwerks-/Gerätesperre |

Nebenbei: `fapi_kcall` (Aufruf aus dem Kernel für die Box, Puffer mit
RPL 0) blieb gesetzt, während der Aufruf im Treiber schlief – ein
anderer Task bekam dann ebenfalls keinen RPL 3 auf seinen Selektor. Nicht
ausnutzbar (der Selektor ist sein eigenes DS), aber falsch; `fapi_inner`
nimmt den Merker jetzt beim Eintritt zurück.

Damit ist der Abbau so weit, wie er im 16-Bit-Kernel sinnvoll geht:
`klock` ist die Kontextmarke. Auf sie gewartet wird nur noch, während
ein anderer Task ein- oder auslagert, ohne eigene Ablage aus dem Cache
schreibt oder die Hausarbeit (`bkl_hold`) läuft. Ganz ohne sie ginge es
erst, wenn der Zustand je Aufruf nicht mehr in DGROUP steht (eigenes
Segment je Task und ferne Zeiger in fat.c – im 16-Bit-Kernel zu teuer;
so steht es für 7.0 in der Tabelle oben).

Was Stufe 5/6 (mehr Tasks, Threads) daraus braucht:

- Kontextablage und DMABUF je **Thread** (wie heute je Task) – jeder
  Thread kann mitten in einer Operation schlafen.
- Handles je **Prozess**: `task.std[]` und der Besitzer in `files[].owner`
  zeigen auf den Prozess; `of_release` beim Prozessende, nicht beim
  Threadende. Zwei Threads auf einem Handle verhalten sich wie heute zwei
  Tasks mit geerbtem Handle (Stelle erst nach der Laufwerkssperre lesen).
- `in_op` je Thread; `seg_compact`/`seg_out` verschieben Segmente eines
  Prozesses nur, wenn **keiner** seiner Threads im Kernel steht.
- LDT je Prozess: `seg_alloc`/`seg_free` bleiben mit Marke (kein Thread
  sieht eine halb eingetragene Zeile, weil dazwischen niemand schläft –
  außer in `mem_get`; dort Eintrag erst nach dem Holen des Speichers
  schreiben, wie heute).

### Lock-Abbau Teil 1 (30.11.–01.12.2026)

Auftrag des Nutzers (nach der Freigabe von 6.4): die Stellen abbauen, an
denen `klock` noch über ein Warten gehalten wird. Gemessen (Zähler je
Grund über Port E9h, QEMU): bei 4 MB mit zwei Boxen wartet niemand
nennenswert auf `klock`; bei 3 MB mit vier Boxen 379 Mal Auslagerung
(zusammen 7 Takte), dazu Cache-Schreiben ohne Kontextablage.

- **Kontextablage notfalls nach Auslagern** (Commit 7ab4fe7):
  `task_create` holt DMABUF + Ablage über `mem_get_low` (Speicher unter
  16 MB, vorher Boxen parken, auslagern, Segmente verschieben) statt nur
  `mem_alloc_low` – ohne Ablage musste der Task `klock` über jeden
  Treiberauftrag halten.
- **NE-Lader mit eigener Sperre** statt `bkl_hold`: `ne_load`,
  `ne_modload` (DosLoadModule) und `ne_getres` nehmen die Ladersperre
  (kernel.c `kf_ne_lock`, Platz `NE_DL` hinter den Treibersperren in
  `dl_owner`); vorher geben sie die Laufwerkssperre ab (der Lader braucht
  sie zum Lesen – sonst Verklemmung mit einem Task, der lädt). Während
  der Lader auf die Platte wartet, laufen andere Tasks weiter. Fällt die
  Benutzerzahl einer DLL auf 0, während ein anderer Task lädt
  (`mod_drop`, Ende eines Tasks), gibt erst `ne_ulk` sie frei – der Lader
  kann sie schon gefunden, aber noch nicht angehängt haben. `SEG_REALLOC`
  behält `bkl_hold` (nur um `mem_get`, der Eintrag gehört dem Task).
  Geprüft in QEMU: GUI + HELLOW neben zwei Boxen mit XCOPY (4 und 16 MB),
  zwei GUI gleichzeitig (16 MB), COMP gleich.
- **Verworfen:** Laufwerkssperre beim Weiterreichen sofort an den
  Wartenden geben (`resched_req` + Wechsel nach `BOX_LOCK`). Bei 4 MB mit
  zwei Boxen im Mittel 47 statt 43 s – ein erzwungener Wechsel nach jeder
  Box-Operation kostet mehr, als er bringt.
- **Bleibt bei `bkl_hold`:** Treiber laden/entladen (DEVLOAD), Taskende
  durch Strg+C/Taskmanager/`kill_pending`, `end_programs` – selten,
  fassen viele Tabellen an.
- **Auslagerung** bleibt unter `klock` (s. o.): nur bei starkem
  Speicherdruck spürbar.

Gefunden dabei (älter, eigener Punkt): bei 3 MB mit vier Boxen fällt der
Platten-Cache auf 0 KB und wächst nie wieder (`bc_regrow` verlangt unter
der Mindestgröße 256 KB frei) – jeder FAT- und Verzeichniszugriff geht
an die Platte, die Kopien in den Boxen kriechen (nach 15 min ~120 von
197 Dateien). Eine feste Untergrenze im Cache allein half nicht. Unter
der Untergrenze 4 MB/zwei Boxen, nicht dringend. Ebenso älter: GUI.EXE
brach bei 4 MB neben zwei Boxen mit #GP bei 001F:0315 (Fehlercode FFFCh)
ab – behoben (01.12.2026): `VioSetGfx(12h)` holte den Sicherungspuffer
per `mem_alloc` ohne Auslagern und scheiterte, `VioGetPhysBuf` meldete
FFFFh, GUI.EXE nahm das als Selektor (`fmemcpy` in main.c). Jetzt läuft
das Einschalten der Grafik mit Kernelsperre (`fapi_nolock` nur noch bei
Modus 0) und holt den Puffer über `kf_mem_get` (auslagern, Segmente
verschieben …); Box-Rohgrafik bleibt ohne Sperre bei `mem_alloc`. GUI.EXE
prüft beides und endet sonst mit „zu wenig Speicher für die Grafik“.
Geprüft in QEMU: 4 MB, zwei Boxen mit XCOPY + eine GUI läuft, zwei GUIs:
die zweite endet ohne #GP (alter Stand: #GP); 16 MB zwei GUIs.

Cache-Untergrenze (01.12.2026, verworfen): eine Untergrenze von 128 KB in
`bc_reclaim` (nur mit Auslagerungsdatei) ließ die erste Box im Test
3 MB/vier Boxen jedes Mal mit „FreeCOM: XMSSwap-In: Memory allocation
error“ abbrechen (`INT 21h 48h` nach dem EXEC von XCOPY scheiterte) –
auch, wenn die Grenze nur für Anforderungen mit Ausweichweg galt
(`bc_keep`, je Task). Keine Seiten-, XMS- oder Dateianforderung schlug
dabei fehl (Spur über Port E9h). Die scheinbar kürzere Laufzeit (86 s
statt über 10 min) kam nur daher, dass eine Box weniger kopierte. Gilt
die Grenze nur für Programme (`mem_get`) und nicht für Box-Seiten,
laufen alle Boxen wie vorher – aber ebenso langsam. Nur schneller
nachwachsen (ab 80 statt 272 KB frei) brachte nichts: es sind dauerhaft
unter 80 KB frei. Ergebnis: bei 3 MB mit vier Boxen (unter der
Untergrenze 4 MB/zwei Boxen) ist schlicht zu wenig Speicher; keine
Änderung.

### Taskplatz beim Programmstart (22.12.2026)

Fund: Mit `RUN=C:\CMD.EXE /C ...` blieb der Start manchmal vor der ersten
Eingabezeile stehen (386SX 4 MB in 86Box, QEMU 16 MB bei jedem Lauf).
`free_slot()` gab einen Platz heraus, der bis zum Ende des Ladens `T_FREE`
blieb; das Laden schläft aber (Platte, Laufwerkssperre). Zwei gleichzeitige
Starts bekamen denselben Platz, das zweite Programm überschrieb das erste,
und dessen Aufrufer wartete ewig in `T_WAIT`. Möglich war das bei jedem
gleichzeitigen Start zweier Programme, nicht nur beim Hochfahren.

Jetzt vermerkt `free_slot()` den Vergebenden in `task[t].hold`
(`SLOT_MARK`, nur solange `T_FREE`), auch für Threads; `task_create()`
gibt den Platz bei Fehlern zurück, `task_end()`/`thread_end()` räumen auf,
wenn der Aufrufer mitten im EXEC endet. `exec_nocon` liest `task_create()`
aus demselben Grund vor dem Laden. Regel: globale Merker und
„frei“-Prüfungen gelten nie über einen Plattenzugriff hinweg.

## Start des Taskwechsels (vorgemerkt 24.11.2026)

Der Startpfad in `kmain` läuft ohne Tasks (`current = -1`): `klock_enter`
kehrt sofort zurück, `irq0` ruft `preempt` nur aus Ring 3/V86, Treiber,
Tastatur, CONFIG.SYS, Laufwerke, Auslagerungsdatei und Codepage laufen
also allein. Der Taskwechsel beginnt erst mit `load_tr(TSS_K)` und dem
ersten `schedule_next()` am Ende von `kmain`. Diese Zeilen stehen seit
25.11.2026 in der kernelinternen Funktion `sched_start()` (kernel.c,
kein Systemaufruf, Verhalten unverändert; in QEMU geprüft). Sie ist der
eine Punkt, ab dem Sperren gelten; in 7.0 startet sie zusätzlich die
weiteren CPU-Kerne (vorher läuft nur der Startkern).

Für den F5-Notstart (docs/NOTSTART.md) heißt das: die BASEDEV=-Treiber
und der INT-13h-Rückfall laufen vor `sched_start()`, also ohne
Multitasking und ohne Sperren – der Rückfall (Real-Mode-Ausflug) muss
erst danach auf Sperren achten (Kernelsperre + Gerätesperre).

## Offene Punkte (Durchsicht 15.11.2026)

- Tiefe 2 geht nicht mit dem heutigen Kontexttausch (`ctx_take` tauscht
  nur zwischen Tasks – ein verschachtelter Aufruf desselben Tasks
  überschriebe seinen eigenen Stand). Deshalb zuerst „fat.c-Zustand je
  Operation“, dann Tiefe 2 – wie in der Tabelle.
- Die GUI (GUI-WIN16.md) braucht unabhängig davon ihre eigene Sperre für
  die Win16-Programme (Win16Mutex im GUI-Prozess).
- Gemeinsamer Fahrplan der Pläne: CLAUDE.md, „Fahrplan nach 6.0“.

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **`sched_start()`** (vorgemerkt vom Nutzer, 24.11.2026; gebaut
  25.11.2026, in QEMU geprüft – vor ihm laufen BASEDEV=-Treiber und der
  künftige INT-13h-Rückfall des Notstarts ohne Tasks): der Start läuft
  heute schon ohne Tasks (`current = -1`, keine Kernelsperre,
  irq0 wechselt nicht), der Taskwechsel beginnt erst mit den letzten
  Zeilen von `kmain` (kernel.c `load_tr(TSS_K)` + erstes
  `schedule_next()`). Diese kommen in eine kernelinterne Funktion
  `sched_start()` – für 6.x und 7.0 gleich, kein Systemaufruf (anders
  als sysemt bei TRDOS 386), Verhalten unverändert. In 7.0 startet
  sie später die weiteren CPU-Kerne. Siehe `docs/BIGLOCK.md`.

- Phase 6, Sperren je Laufwerk statt der einen Kernelsperre (Entwurf,
  Stufe 1 erledigt). Bestandsaufnahme: der Kernel wird nie unterbrochen,
  geschützt werden muss nur, was über einen Schlafpunkt hinweg lebt
  (ProcBlock im Treiber, yield/sleep_ticks). Das sind DMABUF (Zeiger aus
  dir_entry, Daten des laufenden Treiberauftrags), `req`, SCRATCH/
  SCRATCH2, die statischen Puffer in fapi_inner/task_create (Pfade,
  ifs_dirent), die laufenden Variablen in fat.c (lfn-Sammler, ln_buf,
  ea_rec/ea_tmp, sp_comp, nt_case, ferr, de_lba, lc_*), redir.c und die
  Treiber selbst (nicht wiedereintrittsfest). Gemeinsame Caches (FCACHE
  mit fc_drive, Verzeichnis-/EA-Cache, Sprungindex, Platten-Cache) sind
  nach Laufwerk markiert, dürfen aber nicht mitten in einer Operation
  wechseln. Entwurf: (1) DMABUF je Task (erledigt); (2) die laufenden
  Variablen als Kontext je Task – zusammengefasst und beim Wechsel der
  Sperre nur bei Bedarf getauscht (wie der 287: erst, wenn ein anderer
  die Sperre wirklich nimmt); (3) Sperren: L_vol je Laufwerk über die
  ganze IFS-Operation (auch über Schlaf), L_drv je Treiber/IFS-Modul,
  die globale Sperre wird wie der „Big Kernel Lock“ von Linux 2.0 beim
  Schlafen abgegeben und danach mit Kontext zurückgeholt; Platten-Cache:
  Block „in Arbeit“ nicht verdrängen, erst nach dem Lesen eintragen;
  task_end/Strg+C nur für Tasks außerhalb einer Operation; (4) Test:
  zwei XCOPY auf verschiedenen Laufwerken (IDE + NCR) gleichzeitig.
  Stufe 1 (in QEMU geprüft: XCOPY \DOS, zwei XCOPY gleichzeitig per
  START, CHKDSK, DIR A:, HALLO und COMMAND /C in der Box, SHUTDOWN, fsck
  sauber, Kopien gleich): jeder Task bekommt in task_create eine Seite
  unter 16 MB (`dmab_pg`, mem_alloc_low), `switch_to` -> `dmab_set` legt
  den DMABUF-Deskriptor um und vergisst `lc_dev` (gilt je Task);
  `dmab_phys` statt DMABUF_LIN für Treiber und Disketten-Format; ohne
  Speicher der gemeinsame Puffer bei 8000h. Der FAT-Cache hat einen
  eigenen Selektor `FCACHE_SEL` (letzter GDT-Eintrag, linear 8800h) –
  er bleibt gemeinsam. Kosten: 4 KB je Task. Vom Nutzer auf dem P3B-F
  bestätigt: Kopieren und CHKDSK ohne Probleme.
  Stufe 2 erledigt (in QEMU geprüft, Tausch über Port E9h mitgezählt:
  CMD wird gesichert, sobald sein XCOPY/CHKDSK/die Box die Sperre nimmt,
  und danach zurückgeholt, auch geschachtelt; XCOPY, zwei XCOPY per
  START, CHKDSK, HALLO und COMMAND /C in der Box, SHUTDOWN, fsck sauber,
  Kopien gleich; 2 MB): Kontext je Task = Tabellen `struct ctxblk`
  (Zeiger, Länge) in kernel.c (`kern_ctx`), fat.c (`fat_ctx`) und redir.c
  (`redir_ctx`). Statische Puffer aus Funktionen stehen dafür vor ihrer
  Funktion (Präfix, z. B. `nj_tp`, `tc_path`, `sp_pbuf`, `op_dir`) und
  werden per `#define` innerhalb der Funktion umgelenkt (`#undef`
  danach); die Puffer der einzelnen Fälle von fapi_inner teilen sich die
  Union `fi_u` (DGROUP 1,3 KB kleiner). `swin` merkt sich die Fenster
  SCRATCH/SCRATCH2 (`scr_b`/`scr_l`), beim Zurückholen werden sie neu
  gelegt. Ablage hinter dem DMABUF des Tasks (gleiche Zuteilung,
  `dmab_np` Seiten, `ctx_pages`), Zugriff über den GDT-Eintrag `CTXWIN`;
  fehlt der Speicher dafür, nur DMABUF und kein Tausch (wie bisher).
  `ctx_take(t)` beim Vergeben der Sperre (klock_enter, Scheduler; do_break
  und taskman_key als Kernel = -2): steht der bisherige Besitzer mitten
  in einer Operation (`want_lock`), wird sein Stand gesichert, der eigene
  zurückgeholt – wie beim 287 nur bei Bedarf. Dabei behoben: QCURDIR lief
  ohne Sperre, liest für Programme ohne LFN-Merker aber über namepath_j
  die Platte – jetzt mit Sperre. Neue Variablen, die eine Operation über
  einen Plattenzugriff hinweg hält, gehören in die Tabelle; gemeinsame
  Caches nicht.
  Vom Nutzer in 86Box bestätigt (Stufe 2): Kopieren und CHKDSK ohne
  Fehler, DOS-Box im Hintergrund.
  Stufe 3 erledigt (in QEMU geprüft mit IDE C: FAT16, NCR D: FAT32 – auch
  mit `throttling.bps-total=300000` gedrosselt, damit Tasks wirklich lange
  im Treiber schlafen –, CD am IDE: XCOPY C:->D: neben C:->C:, D:->D:
  neben C:, CD->D: (ISO-Modul) + DOS-Box (COPY über den Redirector) +
  XCOPY vorn gleichzeitig; über Port E9h gezählt: 1.031 Abgaben der
  Sperre im Treiber, 41-mal arbeitete ein anderer derweil; TASKMAN /K und
  Strg+C mitten im Kopieren, SHUTDOWN mitten im Kopieren, CHKDSK /F C:
  und COPY auf A: neben dem Kopieren auf D:; CMD bleibt bedienbar (VER,
  DIR, CHKDSK); fsck sauber, alle Kopien gleich; 2 MB mit Box):
  - `proc_block` gibt die Kernelsperre ab (sched-Modus 2: abgeben, aber
    Laufwerks-/Treibersperren behalten), wenn der Auftrag in eigene Puffer
    des Tasks geht (`may_rel` über `drv_request_rel`: dev_read, blk_write
    ohne Cache, FLUSH, bc_wb) und der Task seine volle Ablage hat
    (`ctx_room`); Diskette (floppy.c) und Hausarbeit (`bkl_hold`) nie.
  - Laufwerkssperre `vol_lock(d)` (Schlüssel `vol_key`: FAT12/16 teilen
    `VK_FAT` – der EA-Namenscache ist gemeinsam –, FAT32/Module je
    Laufwerk): in `resolve()` und an jedem `ifs_*`-Einstieg (fat.c
    `VLOCK`, Thunk kf_vol_lock), nicht in vol_present (der Kernel fragt
    damit reihum alle ab). Höchstens eine je Task (vor einer anderen gibt
    er seine ab – keine Verklemmung), frei am Ende des FAPI-Aufrufs
    (klock_leave Tiefe 0) und bei freiwilligem Schlafen (sched-Modus 0:
    EXEC-Warten). Neu genommen -> `fat_op_begin` verwirft den FAT-Cache.
    DosOpenDrive/DosOpenDisk mit Sperre nehmen sie vorher (nichts mehr
    unterwegs).
  - Treibersperre `drv_lock(n)` je Treiber, `MOD_DL` für alle IFS-Module
    (gemeinsames `ireq`; Wrapper um mod_*); Auftrag je Treiber nur der
    Kopf bis `count` (`drq[NDRV][28]`, `DRQ(d)`), INIT behält `req`.
    Reihenfolge Laufwerk -> Modul -> Treiber, gewartet wird immer ohne
    Kernelsperre (`wait_k`, der Scheduler überspringt Wartende,
    `lock_wait`); freigeben reicht direkt an einen Wartenden weiter
    (`lock_waiter`, reihum) – sonst verhungerte CMD neben XCOPY.
  - Je Task in seiner Seite (`dmab_pg`, `CTX_OFF` 4096): DMABUF 2 KB,
    FAT-Cache 1 KB + Kennung `struct fct` (fc_drive/sec/dirty, `FCACHE_SEL`
    in dmab_set umgelegt; vorher wechselte fat_load den gemeinsamen Cache
    über einen Plattenzugriff hinweg), Schreibpuffer 512 Byte (`WBUF`,
    `WBUF_OFF` 3584) für bc_wb, Kontext. GDT: CTXWIN, WBUF.
  - Platten-Cache: bc_wb markiert den Block belegt (ref Bit 7: kein
    Verdrängen, kein bc_reclaim), löscht das Geändert-Bit vor dem
    Schreiben (wer derweil schreibt, setzt es neu), schreibt über WBUF;
    bc_put prüft nach dem Verdrängen neu (`while`), von der Platte
    Gelesenes (stream Bit 1) überschreibt nie Geändertes. bc_flush geht
    über alle Blöcke und zählt bc_ndirty danach neu. Am Ende jedes
    FAPI-Aufrufs und im Tasten-Leerlauf nur `bc_flush_some(4)` (Leerlauf
    nur, wenn kein anderer mitten in einer Operation steht) – sonst schrieb
    CMD für den Prompt sekundenlang die Daten von XCOPY weg.
  - `in_op(t)`: hält die Kernelsperre oder hat sie mitten im Aufruf
    abgegeben (`lock_depth`) und nicht freiwillig (`lk_quiet` – sonst galt
    CMD beim Warten auf sein Kind als beschäftigt, Strg+C kam nie an).
    Strg+C (do_break), Strg+Umschalt+Esc, Neustart und vertagtes Beenden
    (`kill_req`, `kill_pending`) nur ohne laufende Operation; PROC_KILL
    eines Tasks in einer Operation setzt kill_req. Seit 31.12.2026 geht
    er damit beim Verlassen seines Aufrufs selbst (`cur_kill` in
    fapi_dispatch), auch wenn andere mitten in einer Operation stehen:
    lasen mehrere dauernd, kam der Augenblick ohne jede Operation nie,
    und „beendete“ Programme liefen weiter. end_programs wartet,
    bis die anderen fertig sind, dann `bkl_hold`. `box_sec` im Kontext.
  Fenster beim Schlafen (vom Nutzer gemeldet, 386DX mit 4 MB: XCOPY aus
  zwei Boxen, dann MEM in CMD „Kein FAPI-Programm“, START CMD -> Kernel-
  Panik #GP in far_copy, eine Box abgebrochen; in QEMU mit 4 MB nach-
  gestellt): SCRATCH/SCRATCH2 gehören dem, der gerade läuft – auch den
  Fallen der Boxen, die ohne Sperre laufen. Ein Task, der mitten in
  einer Operation schläft (ProcBlock im Treiber, mit oder ohne Sperre),
  fand beim Aufwachen fremde Fenster vor; der Kontexttausch half nicht,
  weil er erst sichert, wenn ein anderer die Sperre nimmt – dazwischen
  hatte eine Box scr_b schon umgelegt. Und win_save/win_restore stellten
  nur die rohen Deskriptoren zurück, die Merker scr_b/scr_l blieben auf
  dem Wert des Zwischenaufrufs. Jetzt: win_save sichert die Merker,
  win_restore legt per swin neu (auch den pg_win-Platz über 2 GB); sched()
  sichert die Fenster beim Eintritt und stellt sie beim Aufwachen her
  (sched_in = alter Rumpf). In QEMU (4 MB, zwei Boxen mit XCOPY, MEM
  mehrmals, START CMD): MEM läuft, keine Panik, Kopien gleich.
  Vom Nutzer in 86Box bestätigt: DOTT-CD gleichzeitig auf die NCR- und
  die IDE-Platte kopiert (beide liefen gleichzeitig, die Plattensymbole
  blinkten im Wechsel), dabei VER/DIR/TASKMAN bedienbar und DELTREE auf
  der IDE-Platte mitten im Kopieren; CHKDSK auf beiden ohne Fehler.
  IDE je Kanal (Wunsch des Nutzers): Treiber melden je Einheit eine
  Sperrgruppe in `bsize` Bits 12–14 (`DRV_BS_GROUP`, IDE: Kanal), Kernel
  `blk[].grp`, Sperre `DLB(dev)` (Gruppe 1: dl_owner[NDRV+1+d]) und
  Auftrag `DRQB(dev)` (drq[NDRV+d]); FLUSH nimmt beide. IDE.SYS nimmt REQ
  nur beim Eintritt (xfer/dma_xfer bekommen r), PRD-Tabelle, ATAPI-
  Paket/Sense und issue() Sektor/Kopf je Kanal. In QEMU geprüft (zwei
  gedrosselte FAT32-Platten an primär/sekundär, zwei XCOPY gleichzeitig:
  Kopien gleich, fsck sauber) – QEMU zeigt den Gewinn nicht (auch der alte
  Kernel schrieb dort auf beide gleichzeitig: die gedrosselten Aufträge
  kommen ohne langes Warten im Treiber zurück); nur in 86Box messbar.
  Phase 6 Rest, FAT12/16 je Laufwerk (in QEMU geprüft: zwei frische
  FAT16-Laufwerke im EA-Format gleichzeitig per START beschrieben –
  C:\DOS und Unicode-Namen –, Inhalte gleich, je 6 W-Sätze richtig, fsck
  sauber; zwei Sitzungen auf demselben EA-Laufwerk mit MD langer Namen,
  CHKDSK sauber): `vol_key` = Laufwerk für alle Dateisysteme (VK_FAT
  entfällt), der gemeinsame EA-Namenscache hat seine eigene Sperre
  `VK_EA` (`ea_lock`, Thunk kf_ea_lock in ea_load/ea_add/ea_del/
  ea_forget, `task.eakey`), abgegeben mit der Laufwerkssperre – auch beim
  Wechsel auf ein anderes Laufwerk, sonst Verklemmung (A hält EA und
  wartet auf das Laufwerk von B, B wartet auf EA). Nebenbei geschlossen:
  zwei FAT32-Laufwerke mit LONGNAMES=EA teilten den Cache ohne Schutz.
  Laufwerke ohne EA DATA. SF (VFAT, nur 8.3) nehmen die EA-Sperre nie.
  Messbar nur in 86Box (QEMU: Schreiben landet im Cache, gleiche 23 s).
  Vom Nutzer in 86Box bestätigt (14.11.2026): zwei FAT16-Laufwerke
  gleichzeitig mit langen Namen beschrieben (Dateien aus einem lokalen
  Repo), CHKDSK auf beiden ohne Fehler.
  SCSI je Gerät beim NCR: geprüft und bewusst nicht gebaut (12.11.2026; für den
  AIC-7xxx inzwischen gebaut, s. „SCSI je Gerät für den Adaptec“). Gewinn gäbe
  es nur, wenn sich ein Ziel während des Befehls vom Bus trennt; NCR8XX
  schickt IDENTIFY 80h (ohne Trennerlaubnis), echte Platten trennen sich
  dann nie, und 86Box bildet beim 53C8xx gar keine Wiederauswahl nach
  (scsi_ncr53c8xx.c: kein Weg, über den ein Ziel sich wieder meldet) –
  nur QEMU trennt sich trotzdem. Mit C0h müsste der Treiber außerdem ein
  Trennen mitten in den Daten können (Phasenfehler, Restzähler DBC/DNAD,
  SAVE/RESTORE DATA POINTER) und je Ziel ein SCRIPTS-Programm mit
  Wiederauswahl über SSID führen; der Kernel bräuchte mehr als eine
  Zusatzgruppe je Treiber (heute 0/1). Erst sinnvoll mit echter Hardware.
  Grenzen: zwei Laufwerke am selben IDE-Kanal (ATA: ein Befehl je Kanal,
  da gibt es nichts zu holen) oder SCSI-Treiber laufen weiter nacheinander;
  Diskette behält die Sperre; ein Task, der in einer Operation im Treiber
  hängt, ist erst nach deren Ende beendbar. Kanäle/Geräte einzeln sperren
  wäre der nächste Schritt (Treiber müssten wiedereintrittsfest werden).
