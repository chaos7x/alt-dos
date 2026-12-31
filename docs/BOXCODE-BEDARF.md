<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# DOS-Box-Code erst mit der ersten Box

Seit 27.12.2026 liegt der Box-Code in einer eigenen Datei `BOXCODE.BIN`
und nicht mehr in `ATDOS.SYS` und der Auslagerungsdatei: **es gilt
Abschnitt 11**, die Abschnitte 1 bis 10 beschreiben den Weg dorthin.

Stand: 21.12.2026, **umgesetzt** (Konzept vom selben Tag, Freigabe des
Nutzers: „Freigeben macht bei knappem RAM Sinn“, „Den Eintrag in der
config sys auch“; Abschnitt 8 „Umsetzung“). Anlass: Nach den Einsparungen A6/A7
(`docs/OPTIMIERUNG.md`) ist auf 2–4 MB der Kernelcode selbst der größte
Posten (MEM bei 2 MB: Kernel 348 KB). Davon ist das dritte Codesegment
`KTEXT3` (nur `kernel/v86.c`, 64.233 Byte) der DOS-Box vorbehalten. Wer
keine Box startet – FAPI-Programme, die GUI mit Win16 –, braucht es fast
nie.

## 1. Ausgangslage (gemessen am Bau vom 21.12.2026)

| Segment | Größe | Inhalt |
|---|---|---|
| `_TEXT` | 61.527 | Kern, FAPI, Dateien (4,7 KB frei) |
| `KTEXT2` | 61.205 | K2MODS |
| **`KTEXT3`** | **64.233** | **`v86.c`: V86-Monitor, DPMI, virtuelle Geräte** |
| `KTEXT4` | 58.766 | K4MODS (u. a. Box-Start `boxld.c`) |
| `KTEXT5` | 40.379 | IPC, NE-Lader, Ton |
| `DGROUP` | 61.276 | Daten (bleiben ganz) |

`KTEXT3` liegt im Abbild ab linear 2DF70h bis 3DA59h. Ganz darin liegen
15 Seiten (2E000h–3CFFFh, 60 KB); mit Auffüllen auf Seitengrenzen beim
Bauen wären es 16 Seiten (64 KB, ATDOS.SYS wächst dafür um bis zu 8 KB
Füllbytes).

Die Daten von `v86.c` stehen in DGROUP und bleiben, wo sie sind. Nur der
Code wandert.

## 2. Wer ruft heute in KTEXT3

Gefunden über die `__far`-Einsprünge von `v86.c` und die drei Aufrufe in
`start.asm`:

| Einsprung | Aufrufer | Ohne Box? |
|---|---|---|
| `v86_exc` | start.asm, Fehler aus V86 | nein (nur aus einer Box) |
| `dpmi_trap` | start.asm, **jeder Ring-3-Fehler** außer #NP/#SS | **ja**: für FAPI-Programme und die GUI geht es nur an `vio_gdir_bg`/`ne_r3int` weiter |
| `v86_tick` | start.asm, irq0 bei Ring-3-Code | **ja**: kehrt ohne Box sofort zurück |
| `v86_poll` | Scheduler (kernel.c), paging.c | **ja**: läuft nur über die Boxen |
| `v86_key` | Tastatur-Interrupt (kbd.c) | **ja**: „keine Box: schnell zurück“ |
| `v86_fgbox` | kbd.c (Strg+C, Strg+Alt+Ende) | **ja**: 0 ohne Box |
| `joy_fapi` | FAPI-Aufruf Joystick | **ja**: gehört gar nicht zur Box |
| `v86_pfs` | PROCFS | nur für Box-Tasks |
| `v86_create`, `v86_disk`, `v86_copy`, `v86_destroy` | boxld.c, swap.c | Box |
| `v86_start`, `v86_park`, `v86_replay` | kernel.c | Box |
| `v86_xfer`, `v86_vsvc` | vdd.c | Box |
| `v86_noshare` | dem.c | Box |

Ohne Box laufen also nur Prüfungen, die gleich zurückkehren, dazu der
Weg der Ring-3-Fehler für FAPI-Programme und der Joystick.

## 3. Vorschlag

### Stufe 1: Weichen vorn, ohne Verhaltensänderung

- Ein Merker `k3_on` (DGROUP) sagt, ob KTEXT3 im Speicher ist.
- Kleine Weichen im ersten Segment (`_TEXT`, ~300 Byte von 4,7 KB frei)
  für alle Einsprünge, die ohne Box vorkommen: `k3_tick`, `k3_poll`,
  `k3_key`, `k3_fgbox` kehren bei `!k3_on` sofort zurück; `k3_trap`
  erledigt den Fall „kein Box-Task“ selbst (die vier Zeilen mit
  `vio_gdir_bg`/`ne_r3int` aus `dpmi_trap`) und ruft KTEXT3 nur für
  Box-Tasks. start.asm ruft die Weichen statt `KCODE3:…`.
- `joy_fapi` und `joy_read` ziehen nach KTEXT5 (Joystick der
  FAPI-Programme hat mit der Box nichts zu tun; die Box ruft `joy_read`
  dann fern).
- Prüfung beim Bauen (wie `initcheck.py`): `tools/k3check.py` liest die
  Fernaufrufe aus der Map/den Objekten und bricht ab, wenn außer den
  Weichen und den reinen Box-Wegen (Tabelle oben, „Box“) jemand
  `CGROUP3` ruft. So kann später niemand versehentlich einen Weg ohne
  Box nach KTEXT3 legen.

Stufe 1 lässt KTEXT3 noch im Speicher und ändert nichts am Verhalten –
sie ist einzeln prüfbar.

### Stufe 2: nach dem Start abgeben, mit der ersten Box holen

- **Woher der Code wiederkommt:** aus der **Auslagerungsdatei**, nicht
  aus `ATDOS.SYS`. Grund: Wer mit `SYS` eine neue `ATDOS.SYS`
  aufspielt, hätte sonst bis zum Neustart einen Kernel, der fremden
  Box-Code nachlädt. Beim Start (nach `swap_boot`, vor `kinit_done`)
  schreibt der Kernel die Seiten von KTEXT3 in einen eigenen Lauf der
  Auslagerungsdatei (`swap_run_alloc`, 16 Plätze), gibt die Seiten in
  der Speicherverwaltung frei und setzt den Deskriptor `KCODE3` auf
  „nicht vorhanden“ (P = 0).
- **Ohne Auslagerungsdatei** (`SWAPPATH=OFF`, ab 16 MB legt AT-DOS
  keine an) bleibt KTEXT3 einfach im Speicher wie heute. Genau dort, wo
  es zählt (2–4 MB), gibt es die Datei immer.
- **Holen:** `boxld.c` (Box-Start, Taskkontext, Sperre gehalten) ruft
  vor `v86_create` ein `k3_load()`: 16 Seiten am Stück
  (`mem_alloc`, bei Zerstückelung erst `swap_make_run` wie bei
  `ldt_grow`), Lauf aus der Auslagerungsdatei lesen, Deskriptor `KCODE3`
  auf die neue Basis setzen (`set_desc`, wie `kseg_alloc`), `k3_on = 1`.
  Der Code ist segmentrelativ gelinkt (`CGROUP3` ab Offset 0) – er läuft
  an jeder Basis, nichts muss verschoben werden.
- Klappt das Holen nicht (kein Speicher), schlägt der Box-Start mit der
  üblichen Meldung „Zu wenig Speicher für die DOS-Box“ fehl; eine Box
  braucht ohnehin ~660 KB (seit 6.9 ab ~250 KB).
- **Fehlerbild bei vergessenem Weg:** Ruft doch jemand nach KTEXT3,
  solange es fehlt, gibt es wegen P = 0 ein #NP mit sauberer Panik
  („Box-Code nicht geladen“, Aufrufer aus dem Rahmen) statt eines
  Sprungs ins Leere.
- MEM: „Kernel (Code und Daten)“ zieht die abgegebenen Seiten ab
  (`kernel_kb` in kernel.c/k2misc.c, wie schon `kinit_pg`), PROCFS
  `KSEG`/`MEMINFO` zeigen „Box-Code: geladen/abgegeben“.

### Stufe 3: nach der letzten Box wieder abgeben

- Endet die letzte Box, gibt der Scheduler den Code nach 30 s ohne Box
  wieder ab (im ersten Segment, nie aus KTEXT3 selbst heraus – `v86_destroy`
  läuft ja dort). Die Kopie in der Auslagerungsdatei bleibt liegen, es
  wird nichts neu geschrieben.
- Wer oft Boxen startet, zahlt jedes Mal das Nachladen (64 KB von der
  Platte, auf dem 386SX/40 mit AHA geschätzt unter 0,5 s). Falls das
  stört: Schalter `BOXCODE=RESIDENT` in der CONFIG.SYS, der Stufe 2/3
  abschaltet.

## 4. Was es bringt, was es kostet

| | 2 MB | 4 MB | ab 16 MB |
|---|---|---|---|
| Frei ohne Box | +60–64 KB (≈ 4 % des RAM) | +60–64 KB | unverändert (keine Auslagerungsdatei) |
| Mit Box | unverändert | unverändert | unverändert |
| Kosten | ~300 Byte in `_TEXT`, 64 KB in der Auslagerungsdatei, Nachladen beim ersten Box-Start | ebenso | – |

## 5. Risiken und wie sie abgefangen werden

- **Vergessener Aufrufweg** -> Prüfung beim Bauen (`k3check.py`) und
  P = 0 im Deskriptor (saubere Panik statt Absturz).
- **Interrupts während des Holens** -> irq0/Tastatur gehen über die
  Weichen; `k3_on` wird erst gesetzt, wenn der Deskriptor stimmt.
- **Zerstückelter Speicher** -> `swap_make_run` wie bei `ldt_grow`,
  sonst Box-Start mit Meldung.
- **Sprünge über 64 KB in QEMU 8.2** (`wrapcheck.py`) -> unverändert,
  die Lage im Segment bleibt gleich; nur die Basis wandert.
- **5.x** -> betrifft nur `main`/6.x (5.x hat keine V86-Boxen).

## 6. Prüfplan

QEMU und 86Box (386DX/40 4 MB, 386SX/40 2 MB, AHA-154xC), je Stufe:

1. Start ohne Box: MEM vorher/nachher, FAPI-Programme, GUI mit
   Win16-Programmen (Ring-3-Fehler über `k3_trap`, direktes Zeichnen im
   Hintergrund), Joystick-Test (`JOYTEST`), Tasten Strg+C/Strg+Alt+Ende.
2. Erste Box (COMMAND.COM 4.0, FreeDOS-Abbild), Programme darin, DOSBENCH,
   DPMI (DOOM-Timedemo in QEMU), zwei Boxen gleichzeitig (4 MB).
3. Alle Boxen beenden, 30 s warten (MEM zeigt den Code wieder frei),
   neue Box.
4. Windows 3.1 in der Box (4 MB), Box im Fenster der GUI.
5. Schreibtests danach mit `fsck.fat -n`.

## 7. Punkte für die Freigabe (entschieden)

Gebaut sind alle drei Stufen und der Schalter `BOXCODE=RESIDENT`
(21.12.2026). Die Fragen damals:

- Stufe 3 (wieder abgeben nach der letzten Box) mitbauen oder erst
  Stufe 1+2? Vorschlag: alle drei, Stufe 3 ist klein.
- Schalter `BOXCODE=RESIDENT` gleich mit oder erst bei Bedarf?
  Vorschlag: gleich mit, kostet ein paar Zeilen in `config_sys`.

## 8. Umsetzung (21.12.2026)

- `kernel/boxcode.c` (erstes Segment): `k3_on`, Weichen `k3_tick`,
  `k3_trap`, `k3_key`, `k3_fgbox`, `k3_poll` (ersetzt `v86_poll` im
  Scheduler), `k3_release` (in `swap_loop` nach `swap_boot`),
  `k3_load` (vor jedem `v86_create`, seit 6.8 in `start_dos`/`start_img`). Abgegeben wird nur unter
  16 MB RAM, mit Auslagerungsdatei und ohne `BOXCODE=RESIDENT`.
- Ausgelagert werden 16 Seiten ab `KCODE3_LIN` (`swap_lin_io` in
  swap.c, 4 Seiten je Auftrag); beim ersten Abgeben gehen die 15 ganzen
  Seiten des Abbilds an die Speicherverwaltung, danach die 16 Seiten der
  geholten Kopie. Die Kopie liegt seitenausgerichtet, der Deskriptor
  bekommt die neue Basis.
- Abgegeben wird im Scheduler, wenn keine Box mehr da ist, keine im
  Aufbau (seit 6.8 `task[t].hold`, vorher `k3_hold`), nichts mehr zurückzusetzen ist (`v86_idle`:
  schneller Takt, Lautsprecher, Gameport, DPMI), niemand die
  Kernelsperre hält und 30 s vergangen sind. Eine geparkte Box (CMD
  hält die Box nach einem DOS-Programm offen) zählt als Box – der Code
  bleibt, bis sie endet oder der Speicher sie verdrängt.
- Box-Module (vdd.c): Dienste, die eine Box brauchen, antworten ohne
  Box-Code mit FFFFh (wie ohne Box).
- Gameport in `kernel/joy.c` (KTEXT5).
- `tools/k3check.py` (build.sh): Fernaufrufe nach KTEXT3 nur aus den
  Weichen bzw. von Box-Wegen; ein neuer Einsprung bricht den Bau ab,
  bis er dort eingeordnet ist. start.asm darf KCODE3 nur noch für
  `v86_exc` direkt rufen.
- MEM: `k3_kb` verschiebt „Kernel“ um die abgegebenen bzw. geholten KB;
  die Auslagerungsdatei zeigt 64 KB belegt.

Gemessen (MEM „Kernel und Kernel-Tabellen“): QEMU 4 MB 476 KB mit
`BOXCODE=RESIDENT`, 420 KB abgegeben, 492 KB mit Box, nach dem Ende der
Box und 30 s 428 KB; konventionell frei 260 -> 316 KB. 86Box 386SX/40
2 MB: 404 KB ohne Box, 476 KB mit Box, 412 KB nach dem Abgeben.

## 9. Der übrige Box-Code (6.8, 25.12.2026)

Anlass: Trennung von Kernel und Subsystemen in 6.8 (Entscheidung des
Nutzers, 25.12.2026, `docs/FAHRPLAN.md`). Außer `v86.c` gehörten noch vier
Teile nur der Box, lagen aber in KTEXT4 immer im Speicher: `dem.c`
(Dateidienst), `redir.c` (Redirector), `boxld.c` (Box-Start) und die
Vermittlung der Box-Module aus `vdd.c`.

- Sie bilden das neue Codesegment **KTEXT6** (`K6MODS` in build.sh,
  Selektor 370h, `KCODE6_IDX`). Es liegt im Abbild direkt hinter KTEXT3;
  `boxcode.c` gibt beide zusammen ab und holt sie zusammen, jedes in
  einen eigenen Block – am Stück müssen also weiter nur 16 Seiten frei
  sein.
- `vdd.c` ist geteilt: Anmelden, Abmelden, Ereignisse und Dienste eines
  Moduls laufen auch ohne Box und bleiben in KTEXT4; Ports,
  Blockbefehle, Interrupts, Rückrufe und Takt stehen in
  `kernel/vddbox.c` (KTEXT6), gemeinsame Tabelle in `kernel/vddint.h`.
- `cd_size` (Größe einer CD, bis dahin `dem_cd_size`) braucht auch der
  Datei-Manager und steht jetzt in `cdra.c`.
- `load_dos`, `load_mdos`, `dos_line` und `box_same` sind aus dem ersten
  Segment nach `boxld.c` gezogen. Weil der Lader damit selbst im
  Box-Code liegt, holen `start_dos`/`start_img` ihn vorher (`k3_load`), und
  `box_any` zählt auch einen Box-Platz, in den gerade geladen wird
  (`task[t].hold`) – vorher galt der Aufbau schon nach dem nächsten
  Scheduler-Durchlauf als beendet, was nur wegen der 30 s Frist nie
  auffiel.
- `tools/k3check.py` prüft beide Segmente.

Gemessen (MEM „Kernel und Kernel-Tabellen“, ohne Box): QEMU 4 MB
440 -> 416 KB, 2 MB 432 -> 408 KB, mit Box unverändert 512 bzw. 504 KB,
30 s nach der Box 448 -> 424 KB. Die Auslagerungsdatei zeigt 88 statt
64 KB belegt. Ab 16 MB RAM bleibt der Code wie bisher fest im Speicher.

Geprüft in QEMU (2, 4, 32 MB: Box, Abgeben und erneutes Holen, zwei
Boxen in zwei Sitzungen, GW-BASIC, FreeCOM, GUI, `fsck.fat` sauber) und
in 86Box (386SX/40 2 MB: 400 KB, 386DX/40 4 MB: 432 KB ohne Box, je AWE32
und AHA-154xC; Box, GW-BASIC, CHKDSK sauber), Windows 3.11 in der Box mit
4 MB in QEMU und 86Box. Dabei gesehen, mit dem Kernel davor genauso:
`WIN` kehrt in QEMU gelegentlich ohne Meldung zur Eingabe zurück (1 von 6
Starts), mit 2 MB startete das nachgestellte Windows gar nicht.

Nachtrag (25.12.2026): Die Rückkehr zur Eingabe ist behoben. Die Tabelle
der DPMI-Speicherblöcke (16 KB, `dp_switch`) braucht vier Seiten am Stück;
mit 4 MB waren sie oft nur verstreut frei, der Wechsel in den Protected
Mode meldete CF und `WIN` endete ohne Meldung. Der Box-Code bei Bedarf
machte es häufiger (6 statt 1 von 12 Starts). Jetzt räumt
`swap_make_run` sie frei wie bei der großen LDT: 12 von 12 Starts in
QEMU, 8 davon mit Freiräumen; jetzt auch mit 2 MB (3 von 3), dazu 86Box
386DX/40 mit 4 MB.

## 10. Die Daten der DOS-Box (Analyse und kleine Fassung, 25.12.2026)

Frage: Lassen sich auch die Daten der Box (~9,8 KB) aus DGROUP nehmen und
nur mit der Box laden? DGROUP hat noch 546 Byte frei (60.894 von 61.440).

| Gruppe | Größe | Befund |
|---|---|---|
| sechs große Felder in `v86.c` | 3.840 | leicht herauszulösen |
| Rest von `v86.c` (149 Namen) | 3.613 | viele kleine Merker, sehr oft gebraucht |
| `dem.c`, `redir.c`, `box_sec` | ~2.600 | großteils in den Kontexttabellen |

Die sechs Felder sind `pf_buf`, `dp_patch`, `vbe_buf`, `ivt_save`,
`hma_pg` und `dp_lmap`. Alle sind `static` in `v86.c`, werden also nur
aus KTEXT3 angefasst, und der ist ohne Box ohnehin nicht im Speicher.
Probeübersetzung mit Fernzugriff: DGROUP 3.840 Byte weniger, KTEXT3 nur
90 Byte mehr (63.618 -> 63.708, Grenze 65.520), keine Warnung. Sie passen
zusammen in eine Seite, die `k3_load` holen und nullen und `k3_drop`
wieder abgeben kann.

- **Kleine Fassung** (die sechs Felder): DGROUP danach rund 4,3 KB frei
  statt 0,5 KB. Ohne Box höchstens 4 KB RAM weniger, mit Box gleich.
  Risiko gering; zu prüfen sind DPMI-Programme und Windows 3.1 in der
  Box, weil drei der Felder zu DPMI gehören.
- **Ganze Fassung**: lohnt nicht. Geschätzt (3 Byte je Zugriff wie bei
  `hma_pg` gemessen, rund 1.450 Zugriffe) wüchse KTEXT3 um etwa 4 KB, frei
  sind 1,9 KB. Die Puffer von DEM und Redirector sichert der
  Kontexttausch über nahe Zeiger (`ctx_tab`); der müsste mit umgebaut
  werden. `xh` (768 Byte) wird als naher Zeiger weitergereicht und bleibt
  ebenfalls.

Empfehlung: nur die kleine Fassung, und vor allem wegen des Platzes in
DGROUP, nicht wegen des Arbeitsspeichers.

**Kleine Fassung umgesetzt** (Entscheidung des Nutzers, 25.12.2026):

- `struct boxdat` (`v86.c`) in einer eigenen Seite, fester Selektor
  `BOXDAT` (`kern.h`). `k3_load` legt sie mit der ersten Box genullt an,
  auch wenn der Box-Code fest im Speicher bleibt (ab 16 MB,
  `BOXCODE=RESIDENT`); `k3_drop` gibt sie mit dem Code ab und nimmt P aus
  dem Deskriptor. MEM zählt sie über `k3_kb`.
- Zugriff über die Zeigervariable `bd_p`. Hinter einem konstanten
  Fernzeiger faltet Watcom die Adresse eines Feldes zu einer nahen Zahl,
  und eine ausdrückliche Umwandlung in einen nahen Zeiger meldet es nicht.
- DGROUP 60.894 -> 57.070 Byte (4.370 frei), KTEXT3 +256 (64.354),
  `_TEXT` +159 (64.910).

Geprüft in QEMU: Windows 3.11 (2 MB 2, 4 MB 3, 32 MB 2 Starts), zwei
Boxen, HMA, `VBETEST`, Abgeben nach 30 s und erneutes Holen; in 86Box:
386DX/40 4 MB Windows 3.11, 386SX/40 2 MB FreeCOM und GW-BASIC; mit
`BOXCODE=RESIDENT` Windows 3.11 (QEMU 4 MB). Nicht gelaufen: ein
32-Bit-DOS-Extender, der `dp_patch` (POPF) braucht.

## 11. Der Box-Code als eigene Datei (6.8, 27.12.2026)

Anlass: `ATDOS.SYS` war 376 KB groß, davon 98 KB Code, den nur DOS-Boxen
brauchen (KTEXT3 und KTEXT6). Entscheidung des Nutzers (27.12.2026): „Ja,
noch in der 6.8“, ohne dass eine Funktion wegfällt.

- build.sh (`klink`) linkt den Kernel wie bisher am Stück und nimmt
  danach CGROUP3 und CGROUP6 aus dem Abbild. Sie bilden
  `BOXCODE.BIN`: Kopf (`struct k3_head` in `kernel/boxcode.c`: „ATBX“,
  Kennung, zwei Größen), ab Byte 512 KTEXT3, dahinter KTEXT6, je auf
  Sektoren aufgefüllt. Alles hinter der Lücke rückt nach; `kern.h`,
  `start.asm`, `tools/wrapcheck.py` und `tools/nls.py` rechnen damit.
- **Kernel und Datei gehören zusammen**: Fernaufrufe gehen in beide
  Richtungen auf feste Offsets. Die Kennung (CRC-32 über beide Teile)
  steht im Kernel (`k3_id`) und im Kopf; passt sie nicht, wird nichts
  geladen. Eine neue `ATDOS.SYS` braucht also die `BOXCODE.BIN` aus
  demselben Bau.
- `k3_load` liest `X:\DOS\SYSTEM\BOXCODE.BIN` vom Startlaufwerk (jedes
  Dateisystem, auch HPFS und ext) vor jeder ersten Box in zwei eigene
  Blöcke. Fehlt sie oder passt sie nicht, meldet der Programmstart
  `EXEC_ERR_BOX` (7) mit Klartext; alles andere läuft weiter. Zum Starten,
  für den Notstart (F5) und für FAPI-, Win16- und OS/2-Programme wird die
  Datei nicht gebraucht.
- Das gilt jetzt **bei jeder RAM-Größe und ohne Auslagerungsdatei**. 30 s
  nach der letzten Box gibt `k3_poll` den Code ab; ab 16 MB RAM bleibt er,
  wenn er einmal geladen ist. `BOXCODE=RESIDENT` lädt ihn gleich nach dem
  Start und behält ihn. Der Platz in der Auslagerungsdatei und
  `swap_lin_io` sind entfallen.
- `BOXCODE.BIN` liegt auf Setup-Diskette 7 (`HDSYS7`); SETUP kopiert sie
  mit. Wer nur mit `SYS` von Diskette 1 aktualisiert, bekommt von SYS den
  Hinweis, die Datei von Diskette 7 zu kopieren (nicht aus SETUP heraus:
  das ruft `SYS` mit `/SETUP`, weil es Diskette 7 erst danach kopiert,
  30.12.2026). Von Diskette 1 allein
  gestartet, gibt es keine DOS-Boxen (dort lag auch bisher kein DOS für
  sie).
- `tools/k3check.py` prüft beim Bauen weiter alle Fernaufrufe in den Box-Code.

| | vorher | jetzt |
|---|---|---|
| `ATDOS.SYS` | 384.925 Byte | 284.598 Byte |
| `BOXCODE.BIN` | – | 100.864 Byte |
| Diskette 1 frei | 8 KB | rund 104 KB |
| Kernelende beim Start mit 8 KB Reserve (Grenze 500 KB) | 498 KB | 400 KB |
| MEM „Kernel“ ohne Box, 2 / 4 / 32 MB | 419 / 427 / 651 KB | 409 / 417 / 549 KB |
| MEM „Kernel“ mit Box, 2 / 4 / 32 MB | 531 / 539 / 663 KB | 521 / 529 / 661 KB |
| Auslagerungsdatei belegt ohne Box | 100 KB | 0 KB |

Geprüft in QEMU (2, 4, 8, 32 MB): Box, Abgeben und erneutes Laden,
mehrere Boxen nacheinander und zwei gleichzeitig, Box im Fenster der
Oberfläche, DOS/4GW (32-Bit-Compiler und Disassembler von Open Watcom),
Start von HPFS und von Diskette 1, Aktualisieren einer älteren 6.8 mit
der Setup-CD, `SYS`, fehlende und fremde `BOXCODE.BIN`,
`BOXCODE=RESIDENT`, `SWAPPATH=OFF`, `LANG=EN`, `fsck.fat` sauber. In 86Box
(AHA-154xC): 386DX/40 4 MB (433 KB ohne, 545 KB mit Box) und 386SX/40 2 MB
(401 KB ohne, 513 KB mit Box, 409 KB nach dem Abgeben, danach neue Box),
`fsck.fat` sauber. Windows 3.1 in der Box ist mit diesem Stand nicht
gelaufen; das gehört in den letzten Testlauf der 6.8.
