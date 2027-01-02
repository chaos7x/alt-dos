# alt-dos

Hobby-Betriebssystem aus einer alternativen Zeitlinie: Microsoft führt das
Multitasking-DOS 4.0 (1986) als offizielle DOS-Linie fort, statt auf OS/2 zu
setzen. Spezifikation der ganzen Zeitlinie (DOS 5.0–9.0, FAPI, NT-Linie):
https://claude.ai/code/artifact/43b28dce-1011-46c8-ad1a-e3a2255adff8

Sprache im Projekt: Deutsch (Kommentare, Commits, Doku).

Keinen Klarnamen des Nutzers in Doku, Code oder Commits (Wunsch des
Nutzers, 19.11.2026) – „der Nutzer“ bzw. GitHub-Name `chaos7x`.
Seit 30.12.2026 strenger (gewünscht): in Doku, Quelltext-Kommentaren,
Release-Texten und Commit-Beschreibungen keine Namen von Personen und keine
wörtlichen Zitate mit Namen, sondern neutral („gewünscht“, „entschieden am …“).
Ausnahme: Urheber- und Lizenzvermerke fremden Codes bleiben vollständig.

Lizenz (Entscheidung des Nutzers): **GPL-2.0-or-later** für das ganze
Projekt, wie der FreeDOS-Kernel (`LICENSE`, SPDX-Zeile in jeder Quelldatei
– neue Dateien bekommen sie auch). Grund: Ableger sollen offen bleiben,
die Arbeit geht nicht verloren, wenn jemand anderes fortsetzt. Fremder
Code darf übernommen werden – Herkunft je Übernahme vermerken (Datei,
Projekt, Lizenz): FreeDOS (meist GPLv2+), 86Box (Lizenz je Datei prüfen), bzip2 (BSD-artig, `LICENSES/bzip2-1.0.6.txt`, `apps/bz2*.c`), osFree (BSD-3, `apps/othello.c`), libmad (GPLv2+) und minimp3 (CC0), beide `codec/mp3/`, FFmpeg (LGPL-2.1+, nur ohne GPL-Teile, `codec/av/`, Tabellen in `codec/msmpeg4/`), WINFILE von Microsoft (MIT, `LICENSES/winfile-MIT.txt`, `kernel7/winfile/`),
Linux (GPLv2-only: nicht zusammen mit GPLv3-Code), GRUB (GPLv3+: macht das
Ganze zu v3 – vorher fragen). Wine (LGPL) als abgegrenztes Teilsystem
neben dem Kernel. Grundsatz bleibt: fremder Code passt selten zum
16-Bit-System – meist selbst schreiben, fremden Code als Nachschlagewerk.
SDK (Entscheidung des Nutzers, 22./23.12.2026): SDK-Dateien (Programm-
Header, crt0, Stub, util, atgui, `sdk/`) tragen die SPDX-Zeile
`GPL-2.0-or-later WITH eCos-exception-2.0` (`LICENSES/`), damit Programme
ihre Lizenz frei wählen; DDK, Treiber und Werkzeuge bleiben reine GPL
(`docs/SDK-DDK.md` „Lizenz“).

Produktname in der Zeitlinie: **AT-DOS** (AT = Rechnerklasse und Alternative).

Dateinamen von Programmen, Klängen und Demos sind englisch (Wunsch des
Nutzers, 24.12.2026: DRUCKMAN -> PRINTMAN usw., `docs/FUNKTIONEN.md`);
die Texte darin bleiben deutsch mit `LANG=EN`-Übersetzung.

Systemtasten für die Oberfläche (`KEY_TASKMGR`, `KEY_CTRLALTDEL`, `KEY_BREAK`,
`KEY_PRTSC`, `KEY_ALTPRTSC`, `include/fapi_abi.h`) verteilt `sys_key` in
`gui/clipbd.c`; Mausrad und Kontextmenüs: `gui/wheel.c`, `docs/GUI-NATIV.md`
„Mausrad und rechte Maustaste“ (6.8); Druck-Taste: `docs/GUI-NATIV.md` „Druck-Taste“ (26.12.2026).

Fremde Programme, Abbilder und Daten (MS-DOS, Windows, Office, Spiele,
Schriften, Uploads des Nutzers) nur zum Testen unter /tmp/claude-0, nie
ins Repository oder auf die Disketten. Doku (README, CLAUDE.md, `docs/`)
im selben Commit wie der Code nachziehen; gepusht wird direkt auf den Zweig der
Linie (gleich unten).

**Dieser Zweig ist `main`, die 32-Bit-Linie 7.x** (entschieden am 01.01.2027):
Kernel und Programme in `kernel7/`, Stand und offene Punkte in
`docs/KERNEL7-START.md`, Nummer in `kernel7/VERSION`. Linien und laufende Bauten:

| Zweig | Linie | Release des laufenden Baus |
|---|---|---|
| `main` | 7.x, 32 Bit ab dem 486 | `latest` (`atdos7-*`) |
| `6.x` | 6.10 ff., 16 Bit ab dem 386 | `latest-6.x` |
| `5.x` | 5.10 ff., 16 Bit für den 286 | `v5.x` |

- Die GitHub-Markierung „neueste“ bleibt bei der freigegebenen 6.x, bis die 7.x
  reif ist.
- Bis 01.01.2027 war `main` die 6.x. **Fast alles weiter unten (Aktueller Stand,
  Regeln, Aufbau, Konventionen, Disketten) und die meisten Texte in `docs/`
  beschreiben die 6.x: wo dort „`main`“ steht, ist heute `6.x` gemeint.**
  Maßgeblich für die 6.x ist die CLAUDE.md auf `6.x`. Der alte Zweig `7.x` wird
  nicht mehr benutzt.
- Fehlerbehebungen und Arbeit an der 6.10 nur auf `6.x`, nie zuerst hier; danach
  `6.x` in `main` übernehmen (`git merge`). Neues entsteht in der 7.x und kommt,
  wo es passt, als 6.11, 6.12 … zurück.
- `apps/`, `drivers/chip/`, `atdoscm/`, `kernel/dem.c`, `gui/ttint.c` u. a. baut
  auch die 7.x. Die 16-Bit-Linie muss hier weiter bauen: die CI prüft neben
  `kernel7/build.sh` auch `./build.sh`, ohne deren Abbilder zu veröffentlichen.
  Eigenes der 7.x in gemeinsamen Quellen hinter `#ifdef FAPI32`.
- Nach jeder Übernahme beide Linien bauen und `kernel7/test.sh` laufen lassen.
**Vor jedem Commit erst `git pull --rebase`** (Wunsch des Nutzers,
09.12.2026 – andere Sitzungen arbeiten parallel, z. B. an Netztreibern),
vor dem Push noch einmal; gilt ebenso für `5.x`.

## Aktueller Stand der 6.x: AT-DOS 6.9.1 fertig (Zweig `6.9`, Release `v6.9.1`), Weiterarbeit auf `6.x` (6.10, Titel/VER seit 31.12.2026 „6.10“, `FAPI_VERSION` 0664h)

**6.8 ist fertig** (Entscheidung des Nutzers, 28.12.2026: „Ja, jetzt
freigeben“): Zweig `6.8` = Stand der Freigabe, **eingefroren**.
**6.8.1 ist freigegeben** (Entscheidung des Nutzers, 28.12.2026): `v6.8`
bleibt daneben stehen.
**6.8.2 ist freigegeben** (entschieden am 31.12.2026, Härtung der Netzprogramme
und Fehlerbehebungen), `v6.8` und `v6.8.1` bleiben stehen.
**6.8.3 ist freigegeben** (entschieden am 31.12.2026, zusammen mit 5.8.2, nur
Fehlerbehebungen): ein Push auf `6.8` baut das Release `v6.8.3` neu, `v6.8.2`,
`v6.8.1` und `v6.8` bleiben stehen. Weitere Korrekturen auf `main` sammeln und
erst auf Wort des Nutzers als 6.8.4 bzw. 5.8.3 mit Testfassung per
`cherry-pick -x` übernehmen. Geprüft nur in 86Box und QEMU, das steht so im
Release-Text (`docs/releases/6.8.md`, `6.8.1.md`, `6.8.2.md`, `6.8.3.md`).

**6.9.1 ist freigegeben** (entschieden am 01.01.2027, nur Fehlerbehebungen,
Netzwerkteil und PowerPoint 4): ein Push auf `6.9` baut `v6.9.1` neu (neueste),
`v6.9` bleibt stehen; Weiteres erst auf Wort des Nutzers mit Testfassung als
6.9.2 (`docs/releases/6.9.1.md`).
**6.9 ist freigegeben** (entschieden am 31.12.2026): Zweig `6.9` = Stand der
Freigabe, **eingefroren**. Fehlerbehebungen auf
`main` sammeln, erst auf Wort des Nutzers mit Testfassung als 6.9.2 (ebenso 6.8.4
und 5.8.3). `v6.8.3` ist nicht mehr die neueste: vor dem nächsten Push auf `6.8`
dort in build.yml `--latest=false` eintragen.
**6.10 auf `6.x`** (seit 31.12.2026, bis 01.01.2027 auf `main`): Neues kommt nur dorthin, nie auf `6.9`;
`FAPI_VERSION` zählt Neben * 10, Vergleiche also mit 0664h, OEM „ATDOS610“
(`docs/VERSIONEN.md`).

AT-DOS 6.6 ist fertig (Entscheidung des Nutzers, 23.12.2026: „Beide
freigeben“): Zweig `6.6` = Stand der Freigabe, ein Push dorthin baut per
CI das Release `v6.6` (neueste, löscht `test-6.6`); `v6.5.1` seitdem mit
`--latest=false`, Release 6.5 als „ersetzt durch 6.6“ gekennzeichnet.
Release-Text (Änderungen gegenüber der Vorversion) in `docs/releases/`.
**6.6.1 und 6.6.2 sind fertig** (Entscheidungen des Nutzers, 24.12.2026):
ein Push auf `6.6` baut das Release `v6.6.2` neu, `v6.6` und
`v6.6.1` bleiben stehen; weitere Korrekturen daher erst sammeln, dann als
6.6.3 mit Testfassung (`docs/VERSIONEN.md`).
**`6.6` bleibt eingefroren** (Entscheidung des Nutzers, 22.12.2026):
dorthin nur Fehlerbehebungen (per `cherry-pick -x` von `main`, bei Bedarf
6.6.3); alles Neue nur auf `main` für 6.8. Rückport nach 5.x weiter wie
bisher; 5.6 ist mit freigegeben (`v5.6`, Zweig `5.6`), seit
24.12.2026 auch 5.6.1 und 5.6.2 (`v5.6.1`, `v5.6.2`, derselbe Zweig),
seit 26.12.2026 die 5.7 (`v5.7`, Zweig `5.7`, `--latest=false`), seit
28.12.2026 die 5.8 (`v5.8`, Zweig `5.8`, ebenso, eingefroren), seit 31.12.2026
die 5.8.1 und 5.8.2 (`v5.8.1`, `v5.8.2`, derselbe Zweig) und die 5.9
(`v5.9`, Zweig `5.9`, ebenso, eingefroren).

**6.7 ist fertig** (Entscheidung des Nutzers, 26.12.2026: „Beide
freigeben“): Zweig `6.7` = Stand der Freigabe, **eingefroren**.
**6.7.1 ist freigegeben** (Entscheidung des Nutzers, 27.12.2026): ein Push
auf `6.7` baut das Release `v6.7.1` neu, `v6.7` bleibt stehen; vorher dort
in build.yml `--latest=false` eintragen, neueste ist `v6.9.1`.
Weitere Korrekturen daher auf `main` sammeln und erst auf Wort des Nutzers
als 6.7.2 mit Testfassung per `cherry-pick -x` auf `6.7`; Neues kommt nur auf `main`. `v6.6.2` ist
nicht mehr die neueste: vor dem nächsten Push auf `6.6` dort in build.yml
`--latest=false` eintragen (`docs/VERSIONEN.md`).

AT-DOS 6.5 ist fertig (Entscheidung des Nutzers, 03.12.2026: „Mach die
temp Verbesserung noch rein und gib dann die 6.5 frei“): Zweig `6.5` =
Stand der Freigabe mit der Oberfläche, ein Push dorthin baut per CI das
Release `v6.5` (als neuestes markiert, löscht `test-6.5`); `v6.4` baut
seitdem mit `--latest=false`. Fehlerbehebungen für 6.5 auf `6.5` und
`main` (bei Bedarf 6.5.1). **6.5.1** (09.12.2026, Zweig `6.5.1`, Release
`v6.5.1`; `v6.5` mit `--latest=false`) = 6.5 mit der
ISA-PnP-Korrektur, `docs/VERSIONEN.md`. Auf `main` der Umbau der Zeichenschicht für
6.6: Stufe 1 erledigt (03.12.2026, `docs/GUI-NATIV.md` „Direkt in den
Bildspeicher“: `VioDirect`, Ports vorn, Warten hinten, GUI ohne
Schattenbild, schnelle Wege für Rechtecke/Zeichen; QEMU pixelgleich,
86Box asus386 gemessen).

Freigaben (Muster seit 6.0, Verlauf in `docs/VERSIONEN.md`): Zweig `X.Y`
= Stand der Freigabe, ein Push dorthin baut per CI das Release `vX.Y`
(neueste wird als „latest“ markiert, ältere bauen mit `--latest=false`).
Vor der Freigabe Zweig `X.Y` als Testfassung `test-X.Y` (Vorabversion,
Tag ohne `v` wegen des Rulesets); Fehlerbehebungen dann auf `X.Y` und
`main`, bei Bedarf als X.Y.1. Versionsnummer seit 10.12.2026 nur in der
Datei `VERSION` (eine Zeile, z. B. `6.6` oder `6.5.1`; Wunsch des
Nutzers): build.sh erzeugt `build/atver.h` (`ATDOS_VER`, `ATDOS_OEM`,
`ATDOS_FAPI` – `FAPI_VERSION` = Haupt << 8 | Neben * 10) und
`build/atver.inc` für NASM (`%include "atver.inc"`, `NASMENV=-Ibuild/`);
Titel/VER/MSD, Bootsektoren, ATSYS, FDISK, Box-Begrüßung, HPFS-OEM
nehmen sie daher, die CONFIG.SYS über die Marke `@VERSION@` (mkhw.py). Neue Versionstexte nie fest schreiben. Die 5.x-Linie (286) liegt auf `5.x` mit eigener CLAUDE.md.

Prüfstufen (Entscheidung des Nutzers, 17./18.11.2026): QEMU (schnell,
nachsichtig) zum Ausprobieren, **86Box (Referenz) ist Pflicht vor dem
Commit**, sobald Hardware im Spiel ist (Treiber, Ports, IRQ/DMA,
Zeitverhalten, BIOS-Aufrufe, Boxen); reine Programmlogik braucht es
nicht; Proxmox/KVM für VMs. Commit und Doku nennen die Stufe – nicht
„ungeprüft auf echter Hardware“ schreiben. 86Box-VMs unter
/tmp/claude-0/86b (`n386` 386DX/40 4 MB AHA-154xC NE2000; `p3n` P3B-F
RTL8139), `run86.sh`, `typ.py`; Einzelheiten `docs/TESTMASCHINEN.md`.
Der SCAT (286) läuft nicht mit `main` – nur mit `5.x`.

README aktuell halten (Wunsch des Nutzers): jede Neuerung gleich in
`docs/FUNKTIONEN.md` („Was läuft“, FAPI-Tabelle) nachtragen, im selben
Commit. Das README selbst ist seit 12.12.2026 für Laien geschrieben
(Wunsch des Nutzers: Idee, was es kann, Ausprobieren in QEMU/86Box,
Stand, 5.x für den 286 und warum) – dort nur Größeres in einfachen
Worten nachziehen (Abschnitt „Was AT-DOS kann“, Tabelle „Wo das
Projekt steht“, aktuelle Version oben), keine Fachliste.

Testmaschinen 6.0 (Entscheidung des Nutzers, ab Phase 3 – „Hauptsache
stabil und ressourcenschonend“): **Hauptmaschine die 486 in 86Box mit
8–16 MB**; **Untergrenze 386 (SX oder DX) mit 4 MB** – dort muss alles
laufen, auch zwei DOS-Boxen; **386SX mit 2 MB nur noch Rauchtest**
(starten, FAPI-Programme, Kopieren, CHKDSK, eine Box), Platz und Tempo
werden nicht mehr darauf zugeschnitten; Obergrenze der P3B-F. Grund:
eine Box kostet ~660 KB (mit FreeDOS mehr; seit 6.9 nur, was sie benutzt, `docs/DOSBOX.md`), jeder Trap und jeder TLB-
Verlust beim Taskwechsel (CR3 je Task) kostet auf dem SX spürbar;
Vorbilder der Zeit (Windows 3.1 erweitert, OS/2 2.0) brauchten real
4–8 MB. Der Kernel bleibt trotzdem schlank (Leitlinie 6.0).

Regeln auf `6.x` (6.0); für `5.x` gelten weiter die 5.0-Regeln (nur
286-Befehle, kooperativ):
- **Kernel, Treiber, IFS: 386-Befehle** (`cpu 386`, Watcom `-3`,
  build.sh `KCFLAGS`, seit 12.12.2026 auch mit `-DCPU386` – vorher griff
  ein `#ifdef CPU386` dort nie); 486-Befehle (BSWAP, XADD, CMPXCHG, INVD, WBINVD,
  INVLPG) nur hinter der Prüfung beim Start (`cpu_486`, AC-Flag) und
  immer mit 386-Weg daneben (Entscheidung des Nutzers, 09.12.2026: eine
  6.x-Linie ab 386, 486 zur Laufzeit, letzte 6.x = finale 16-Bit-Version,
  `docs/LEITLINIEN.md`). Code bleibt 16 Bit und segmentiert; 32-Bit-Register
  und -Portzugriffe (PCI CF8h/CFCh) sind erlaubt, 32-Bit-Code nur wo die
  CPU ihn erzwingt (V86-Eintritt/-Austritt), als kleine Stücke.
- **Programme sind 386-Code** (seit 08.12.2026, Entscheidung des Nutzers
  vom 01.12.2026): `CFLAGS` `-3 -DCPU386`, crt0 und Stub mit `-DCPU386`
  (`cpu 386`); `5.x` übersetzt dieselbe Quelle mit `-2` (ohne CPU386).
  Code bleibt 16 Bit und segmentiert, FAPI wie in 5.0. `fapi_entry_`
  legt unter den 14-Wort-Rahmen PUSHAD/FS/GS und stellt sie beim
  Rücksprung her (FS/GS über `sanitize_sel`); Signale sichern beides
  (`sig_frame` in k2misc.c, Ablage `TSIGSAVEX` bei TD_CS); der gebundene
  Stub erhält sie ebenso und verlangt einen 386. GUI.EXE (`GCFLAGS`/
  `GXFLAGS`) bleibt vorerst `-2`: sie ruft Win16-Code, der die oberen
  Hälften nicht erhalten muss; `GCFLAGS` und gcrt.asm bekommen seit
  12.12.2026 `-DCPU386` nur für Rechenweichen (`__U4M`/`__U4D`,
  `umd386` für ttint.c `muldiv`), die obere Hälften außer EAX/EDX
  erhalten – `5.x` baut ohne. 32-Bit-Code in den Rechenkernen unter
  `#ifdef CPU386` (C-Fassung im `#else` für `5.x`): `apps/crypt386.asm`
  (SHA-256, fe_mul, Montgomery, AES, GHASH), `apps/sha5386.asm`
  (SHA-512, eigenes BSS), `apps/arc386.asm` (CRC-32, LZMA-Bit), `apps/sha1386.asm` (SHA-1, 27.12.), 09./
  10.12.2026, `docs/KERNEL.md`. DGROUP von SFTP (65.207 Byte) und
  Diskette 1 sind knapp – Kerne klein halten, keine großen Tabellen.
- `start.asm` prüft ganz am Anfang mit 8086-Befehlen auf einen 386
  (Flags-Bits 12–15) und hält sonst mit Meldung an.
- Version: nur aus der Datei `VERSION` (siehe oben), nie fest schreiben.
- Diskettenbootsektor liest so viele Sektoren, wie `ATDOS.SYS` groß ist
  (Dateigröße aus dem Verzeichniseintrag; vorher fest 160 = 80 KB) –
  `ATDOS.SYS` wird nicht mehr aufgefüllt, Grenze in build.sh 416 KB
  (Laden ab 10000h, darüber Real-Mode-Reste/EBDA).
- **Präemptiv seit Phase 2 Schritt 1** (nur aus Ring 3, siehe unten), **FAPI einziger Weg zur
  Hardware**, **IFS** wie bisher.

Setup-Disketten (Verlauf in `docs/VERSIONEN.md`): `copy_files` = Diskette 1,
`copy_extra` = Diskette 2, Disketten 3/4 über `HDDOS3`/`HDDOS4`/`HDMDOS`, Diskette 5
(seit 12.12.2026) Dateisystem-Module über `HDSYS5`, seit 14.12.2026
auch `\DOS` über `HDDOS5` (PS/PSTREE/SYSINFO (TOP seit 01.01.2027 auf 4), CONHOST/NET, CALC, CLOCK, CONTROL, Diskette 3 war voll; seit 15.12.2026 abends auch NET1/REGSRV in `\DOS\SYSTEM`, Platz für TYPELIB im GUI.EXE; seit 16.12.2026 der x87-Emulator `EMU387.SYS`, `docs/OPTIMIERUNG.md` D3; seit 17.12.2026 `PRINTMAN.EXE`, Diskette 4 war voll; seit 22.12.2026 `NOTEPAD.EXE`, Diskette 3 war voll; seit 17.12.2026 abends `FC.EXE`, dafür `EXT.IFS` auf Diskette 1 – SETUP bietet ext ohne Diskettenwechsel an –, und `UEXTCV.EXE` für CONVERT FAT <-> ext2/ext3; seit 17.12.2026 spät die Netzprogramme samt `TCPIP.SYS`, FM, LESS, MSD, PLAY, MIXER – Diskette 1 hatte 1 KB frei, Kern-OS bleibt dort, Entscheidung des Nutzers, `docs/FUNKTIONEN.md`; seit 24.12.2026 `COMMAND4.COM` (`HDMDOS5`), Diskette 3 war voll; seit 23.12.2026 Diskette 6 über `HDDOS6`: PROGMAN, ATSAVER.SCR, CTLSYS, CTLDESK, UGROW, CPLRUN, Klänge u. a., `docs/MEHRSPRACHIG.md`; seit 26.12.2026 Diskette 7 über `HDDOS7`: neues Zubehör der Oberfläche, EXPAND, BZIP2, XZ, kleine Linux-Werkzeuge (`apps/targ.h`), DISKMAN, DEVMGR, CTLMIDI, CTLAWE, MSD, seit 27.12.2026 über `HDSYS7` die Meldungsdateien der OS/2-Schicht und `BOXCODE.BIN`, seit 28.12.2026 randvoll (VMTOOLS, dafür WHOIS auf 5, 31.12.2026): Neues auf Diskette 6 oder 1, `CMP.EXE` ist deshalb auf 6);
29.12.2026 für POPUP umverteilt: POPUP und MIXER auf 4 (MIXER seit 01.01.2027 auf 3, PCL.PDR auf 8, SSHSRV.EXE wuchs), SNTP und UPTIME auf 6, ARP und ROUTE auf 7 (seit 01.01.2027 auf 3, PROCFS.BIN wuchs), WHOIS und NC auf 1, PSTREE auf 2, ANSI auf 3 (seit 31.12.2026 auf 5); DISKCOMP, EJECT und VESA seit 31.12.2026 auf 6, ebenso WSOCK32.DLL, VERSION.DLL und WING32.DLL (Diskette 3 war randvoll), WATCH auf 5 (seit 01.01.2027 auf 3, TCPIP.SYS wuchs); TREE.EXE auf 2 (ebenso seit 01.01.2027 SUBST, ARP, ANSI und LSOF, dafür SEMTEST nur noch auf der Platte), WHOIS auf 7, AVI.RDR auf 4; **seit 29.12.2026 Diskette 8** über `HDDOS8`/`HDSYS8` (S3.SYS, S3.GDR, TDFX.SYS, TDFX.GDR; am selben Tag Ton/Medien, SSH-Server, CURL, TCPDUMP, WHOIS, NC (seit 01.01.2027 wieder auf 1, 8 war voll), WATCH, POPUP, DOMJOIN, GPUPDATE und die osFree-Spiele von 1 und 3 bis 7 hierher, dort ist wieder Platz; DEFRAG und ZOO seit 31.12.2026 auf 6, `AV.COD` wuchs um AC-3): Neues dorthin, SETUP kann höchstens acht (`NDISK`); seit 31.12.2026 ESS.SYS, GUS.SYS und CHOICE.EXE von 1 auf 5, dafür die VM-SCSI-Treiber und NVME.SYS auf 1 (dort 4,5 KB frei); ECC.SYS seit 02.01.2027 auf 7, Diskette 5 war randvoll;
neue Werkzeuge nur auf späteren Disketten bzw. der Platte eintragen
(`HDDOS`, `HDDEMO`) – Diskette 1 hat noch 3,5 KB (01.01.2027, DMESG ist jetzt gebunden, neu `CMDHELP.EXE` =
Text von HELP; CL.GDR, M64.GDR, S3V.GDR und W32.GDR seitdem auf 8; Diskette 5 nur 1,5 KB, `WD33C93.SYS` seitdem auf 4), sparsam bleiben. Neue Netzkartentreiber in
`HDSYS4` (Diskette 4, `\DOS\SYSTEM`); SETUP erkennt sie über
`HW.LST` (PCI-Kennungen bzw. ISA probeweise, Dateien späterer Disketten
nach dem Kopieren vom Ziel aus) – keine Listen mehr im Code.
**Jeder neue Treiber/IFS gehört außerdem in `tools/treiber.def`**
(seit 14.12.2026: Erklärung, Zeile, Klasse, Erkennung, PCI-Kennungen;
`tools/mkhw.py` erzeugt daraus beim Bauen die volle CONFIG.SYS,
`\DOS\CONFIG.TXT` und `\DOS\SYSTEM\HW.LST`) – nie direkt in die
CONFIG.SYS des Repositorys, die nur noch Marken `REM @TREIBER x@` hat
(mkhw.py bricht bei Treiberzeilen dort ab).
Treiberschnittstellen sind stabil und versioniert (`docs/DDI.md`, Wunsch
des Nutzers, 17.12.2026): nichts ändert seine Bedeutung, Neues nur
hinten, Fähigkeiten statt Kartennamen. Neue 2D-Grafiktreiber melden
sich mit `DH_GFXREG` und beantworten die `DDI_*`-Aufträge
(`drivers/gfxddi.h`) – die GUI spricht nur `DISPLAY$` an, nie einen
Treibernamen. Neue Treiber beantworten außerdem `DRV_INFO` (13,
`drivers/drvinfo.h`; Kernel fragt einmal nach `DRV_INIT`, DEVLOAD /L
zeigt es; seit 17.12.2026 alle Treiber).
Drucker sind Druckmodule (`*.PDR`, NE-DLL ohne Datensegment,
`include/pdi.h`, `pdr/`, seit 17.12.2026): neue Druckersprachen dort,
nie in `gui/print.c`. Nadeldrucker: `DOTMATRX.PDR` (Druck-DDI 1.1,
26.12.2026), Druckdateien ansehen mit `tools/nadelbild.py`. Schnittstellen werden in 6.x festgezurrt und nach
5.x zurückportiert; 7.x übernimmt sie nur noch (Entscheidung des
Nutzers, 17.12.2026, `docs/DDI.md`).
Treiber mit eigener Hardware beantworten `DRV_SUSPEND`/`DRV_RESUME`
(8/9, APM-Schlaf, 6.6): Zustand sichern bzw. Chip neu aufsetzen; wer es
nicht kennt, steht nach dem Aufwachen in POWER unter „Ohne
Wiederaufnahme“ (`docs/TREIBER.md` „APM-Schlaf“).

## Aufbau

- `boot/` – `boot.asm`: Diskette, Standard-FAT12-BPB, lädt `ATDOS.SYS` (erste
  Datei, zusammenhängend ab Cluster 2, auf 64 KB aufgefüllt) nach 1000:0000;
  `hdboot.asm`: FAT16-Partition, sucht `ATDOS.SYS` und folgt der FAT-Kette
  (CHS per INT 13h/08h-Geometrie); `mbr.asm`: MBR nur für `atdos-hd.img`;
  `gptmbr.asm` (24.12.2026): Startcode für GPT-Platten, genau 440 Byte
  (`docs/WERKZEUGE.md` „GPT“);
  `cdboot.asm` (21.12.2026): Setup-CD wie NT/2000, El Torito ohne
  Emulation, Micro-FSD für ISO 9660 (B200h wie HPFS), Ersatz-BPB „CD“ bei
  Byte 54 -> `boot_mufs` 4, Start-CD hinter den Platten (kein `vol_move`),
  „Taste drücken“ bei startfähiger Platte (vorher `kbc_ff`, sonst schweigt
  die USB-Tastatur des BIOS, 27.12.2026, `docs/USB.md`); ISO aus `tools/mkiso.py`
  (Stamm = Diskette 1, `\DISK2`–`\DISK8`), `docs/FUNKTIONEN.md` „Setup-CD“;
  seit 27.12.2026 auch `\ZUSATZ`: FreeDOS-Programme (nur beim Bau geladen, nie
  im Repository) und ReelMagic, Auswahlmenü `ADDONS.EXE`
  (`apps/task_addons.c`, `tools/mkzusatz.py --setup`, Bauschalter `ZUSATZ=1|0`),
  ebenda „Zusatz-Programme auf der Setup-CD“
- `kernel/preload.c` – Start von Platte: liest im **Real Mode** per BIOS
  `CONFIG.SYS` und die `DEVICE=`-Dateien nach 0600h–7BFFh; das
  Pseudo-Dateisystem `BOOT` stellt sie während `CONFIG.SYS` als `Z:` bereit.
  Danach findet `find_boot_vol()` die Startpartition (Startsektor +
  Seriennummer aus dem BPB bei 0000:7C00) und setzt `sys_drive`; `vol_move()` schiebt sie danach auf C: (übrige rücken nach, nur beim Start, keine offenen Dateien).
  Code in `preload()` darf keine Selektoren und kein `vio` benutzen.
  `preload()` sucht im Stamm, in `\DOS\SYSTEM`, dann in `\DOS`.
- Ablage (Entscheidung des Nutzers, wie OS/2): Stamm nur `ATDOS.SYS`,
  `CMD.EXE`, `CONFIG.SYS`, `AUTOEXEC.CMD` (+ `ATSYS.COM` auf der
  Diskette); `\DOS\COMMAND` Textprogramme (seit 31.12.2026, 6.10; build.sh
  ordnet sie über `tools/comdir.py` am fertigen Programm zu,
  `docs/SYSTEM-DATEN.md` „Textprogramme“ – eigene Aufrufe nennen
  `X:\DOS\COMMAND\NAME.EXE`); `\DOS` Programme der Oberfläche und seit 14.12.2026
  Windows-Verzeichnis der GUI (`GetWindowsDirectory`, vorher `\DOS\GUI`);
  `\DOS\SYSTEM` was das System
  nachlädt (Treiber, IFS, `U*.EXE` für CHKDSK, `.KBL`) und Win16-DLLs
  (`GetSystemDirectory`; SYS lässt Fremdes dort liegen, `docs/SYSTEM-DATEN.md`
  „Systemverzeichnisse“, 7.0 `\DOS\SYSTEM32`); `\DEMO` TASKA–C.
  `build.sh`: `FILES`, `DOSFILES`, `SYSFILES`, `DEMOFILES`. `load_driver()`
  und `KEYB` fallen bei reinem Dateinamen auf `\DOS\SYSTEM`, dann `\DOS`
  zurück; CHKDSK sucht `U*.EXE` fest in `\DOS\SYSTEM` des Startlaufwerks,
  erst danach im PATH. Standard-PATH `X:\DOS\COMMAND;X:\DOS;X:\`, Box `X:\DOS\MDOS;X:\DOS\COMMAND`. `ATSYS` kopiert die
  Unterverzeichnisse aus der Tabelle `subdirs` (Eltern zuerst; seit 6.1
  auch `DOS\SYSTEM\SFBANK` und `DOS\MDOS`, Namenspuffer 36 Byte);
  `SYS /A` ebenso, dazu `\DEMO` wie ATSYS; Verzeichnisse, die es auf
  der Quelle nicht gibt, legt SYS nicht mehr leer an (vom Nutzer
  gemeldet: MDOS fehlte, auf 5.x noch bis 17.11.2026; in QEMU geprüft).
- `tools/atsys.asm` – `ATSYS.COM` für MS-DOS (wie SYS); `tools/sysboot.py`
  macht dasselbe für Abbilder beim Bauen
- `kernel/` – `start.asm` (Einstieg, Gate, ISRs, CPU-Hilfsroutinen), `kernel.c`,
  `mem.c` (physische Speicherverwaltung, Bitmap in 4-KB-Seiten),
  `floppy.c` (Diskettentreiber), `fat.c` (FAT12/16 und IFS-Verteiler),
  `vio.c` (Sitzungen, Konsole), `kbd.c` (Tastatur), `ifs.h`, `kern.h`
  (gemeinsame Definitionen). Blockgeräte, Treiberlader, DevHlp, CONFIG.SYS
  und Partitionen stehen in `kernel.c`.
- `drivers/` – Gerätetreiber (Ring 0): `dcrt0.asm` (Kopf, Einsprung,
  DevHlp-Aufruf), `drvlib.h`, `aha154x.c`, `ide.c`; gebaut mit `-zu`, weil
  SS (Kernelstack) ungleich DS ist – keine Adressen lokaler Variablen
  weitergeben, Puffer `static` anlegen
- `include/drv.h` – Schnittstelle Kernel ↔ Treiber (Anforderung, DevHlp)
- `ifs/` – nachladbare Dateisysteme (Ring 0, `-zu` wie Treiber, aber FX 2),
  `iso9660.c` -> `ISO9660.IFS`; Schnittstelle `include/ifsmod.h`
  (`struct ifs_file`, `ifs_dirent`, `ifs_req`). Im Kernel überbrückt
  `mod_driver` (`kernel/modfs.c`, KTEXT5; kernel.c nur `kt_modreq`) die
  `struct ifs_driver`-Aufrufe zum Modul, alle Befehle auch schreibend;
  `cd_drives()` gibt CD-Einheiten (bsize 2048) nach `CONFIG.SYS` Buchstaben.
  Module mit `IFS_CLASS_DISK` (seit 6.6, `hpfs.c` -> `HPFS.IFS`) bekommen
  Partitionen, die kein FAT sind, per `IFSM_PROBE` angeboten (`mod_part`
  in blkmnt.c, `mount_mods()` nach CONFIG.SYS und DEVLOAD); Blöcke
  schreiben per `DH_BLKWRITE`. HPFS-Abbilder legt `tools/mkhpfs.py` an,
  `tools/hpfsck.py` prüft sie (nach jedem Schreibtest laufen lassen,
  dazu Linux `check=strict`; `HPFS.IFS`, `UHPFS.EXE` und
  `HPFSBOOT.BIN` (Bootblock für SYS) seit 15.12.2026 auf Diskette 1
  (`SYSFILES`, mit `UEXT.EXE`; SETUP lädt HPFS.IFS und richtet auf
  HPFS-Partitionen aus FDISK direkt ein; seit 17.12.2026 hat Diskette 1 `IFS=HPFS.IFS` aktiv, und der Kernel lädt eine aktive HPFS.IFS-Zeile vor den Plattentreibern – Buchstaben in Plattenreihenfolge, `docs/HPFS-NTFS.md`), `CACERT.PEM` dafür in `HDSYS5`). `ext.c` ->
  `EXT.IFS` (ext2/3/4 lesend, ext2 und ext3 (Journal, eine Transaktion
  je Auftrag) seit 12.12.2026 auch schreibend – nach jedem Schreibtest
  `e2fsck -fn`; CHKDSK über `UEXT.EXE`, auch AUTOCHECK; FORMAT
  /FS:EXT2|EXT3 ebenso (`apps/uext_fmt.c`, wie mke2fs, 12.12.2026); CONVERT /FS:EXT2|EXT3 von FAT an Ort und Stelle über `UEXTCV.EXE` (`apps/uext_conv.c`, zurück mit /FS:FAT16|FAT32 `apps/uext_tofat.c`, 17.12.2026; UEXTCV ohne die Prüfung, `UEXT_CV`); Modul füllt es den DMA-Puffer selbst, `DH_BLKSYNC` BX = 1; Zeitzone über
  `DH_TZ`, Stand `docs/EXT-SCHREIBEN.md`; Puffer `db`/`xb` fern in
  einem `DH_KSEG`-Segment, `le16`/`le32` dort fern über `MU_FARONLY`); lesend und schreibend (seit
  11.12.2026, nach jedem Schreibtest `fsck.exfat -n`): `exfat.c` ->
  `EXFAT.IFS` (Belegung über die Bitmap, NoFatChain solange
  zusammenhängend, NameHash über `xup`; CHKDSK über `UEXFAT.EXE`) –
  **Schreiben und `UEXFAT /F` nur mit `EXFAT_RW=1 ./build.sh`**
  (Entscheidung des Nutzers, 11.12.2026: Microsoft-Patente bis 2028,
  Abbilder/Releases nur lesend; Start von exFAT als Konzept,
  `docs/EXFAT-BOOT.md`),
  gemeinsame
  Namens-/Codepage-Hilfen in `ifs/modutil.h` (Codepage per `DH_CPTAB` bei
  jeder Anforderung, `DH_UNINOTE` für verlustbehaftete Namen), beide in
  `HDSYS5`. Start von HPFS:
  Bootblock `boot/hpfsboot.asm` mit Micro-FSD bei 0000:B000, preload
  ruft ihn über die Tabelle bei B200h (`boot_mufs`, bis 17.12.2026
  `boot_hpfs`). Stand und Stufen `docs/HPFS-NTFS.md`. Ebenso seit
  17.12.2026 Start von ext2/ext3 (`boot/extboot.asm`, Micro-FSD im
  Inode 5, SYS über `UEXT /BOOT`, `docs/EXT-SCHREIBEN.md`; das Modul
  heißt seitdem `EXT.IFS`, Prüfprogramm `UEXT.EXE`, `IFS=EXT2.IFS` gilt
  weiter) und von exFAT (`boot/exfatboot.asm` in den Sektoren 0–8, in
  zwei NASM-Schritten gebaut; SYS über `UEXFAT /BOOT` und
  `EXFATBOO.BIN` nur mit `EXFAT_RW`, `docs/EXFAT-BOOT.md`).
- `CONFIG.SYS` – `DEVICE=` lädt Treiber, `IFS=` Dateisystem-Module (beides
  wird beim Plattenstart vorgeladen)
- `apps/task_cmd.c` – `CMD.EXE`, der Befehlsinterpreter (bis 6.0 hieß er
  `COMMAND.EXE`; umbenannt wie bei OS/2 und NT – Wunsch des Nutzers –, damit
  er nicht mit `COMMAND.COM` der DOS-Box verwechselt wird; auch auf `5.x`;
  steht in einer alten CONFIG.SYS noch `PROTSHELL=COMMAND.EXE`, nimmt der
  Kernel `CMD.EXE /P`), mit
  Programmsuche über `PATH`, Stapelverarbeitung (Datei je Stufe in einem
  `DosAllocSeg`-Segment, bis 4 Stufen) und `AUTOEXEC.BAT`. Umgebung je Task
  im Kernel (`env_*` in kernel.c, ein Kernelsegment für alle Tasks plus
  Systemumgebung)
- `AUTOEXEC.CMD` – Startdatei des nativen Befehlsinterpreters (`PROTSHELL=`
  in CONFIG.SYS, Vorgabe `CMD.EXE /P`). Trennung wie OS/2: `.CMD` und
  `PROTSHELL=` nativ; `AUTOEXEC.BAT`, `.BAT` und `SHELL=` gehören ab 6.0 der
  DOS-Box (V86) – AT-DOS 5.0 rührt `AUTOEXEC.BAT` nicht an.
- `apps/` – Ring-3-Anwendungen, `crt0.asm`, `fapi.h`; `util.c`/`util.h`
  gemeinsame Hilfen der neueren Werkzeuge (wer Bäume löscht oder verschiebt,
  fragt `mounted()` aus `apps/mnt.c`, sonst trifft es eingehängte Laufwerke;
  Zeichenketten, Zahlen,
  Platzhalter, `abs_path`, `copy_file`, `walk_tree` – Baum ohne Rekursion
  im 2-KB-Stack, Rückruf mit WT_DESCEND/WT_REMOVED). In `build.sh` in
  `UTILAPPS` eintragen; util.c setzt `FAPI_NO_IMPL` (fapi.h definiert
  sonst `puts` doppelt). Ältere Programme haben eigene Kopien.
  Partitionstabellen nur über `partlib.c` (FDISK und CFDISK, 23.12.2026,
  `docs/WERKZEUGE.md` „CFDISK“); Aufteilung im Speicher über
  `partplan.c` (CFDISK und der Festplatten-Manager DISKMAN, 24.12.2026,
  ebenda „DISKMAN“). GPT nur über `gptlib.c` bzw. `kernel/gpt.c`, Format
  in `include/gpt.h`; bei `FSI_GPT` nennt `ptype` nur die Art.
- `tools/` – `stub.asm` (DOS-Stub; `nestub.asm` derselbe für NE/PE-Dateien
  des Systems, neue DLLs mit `option stub=$B/nestub.exe` linken), `mkfx.py` (Abbild + Map -> FX-`.EXE`),
  `mkfx.c` (dasselbe in C fürs SDK, build.sh vergleicht beide – Änderungen
  am Format in beiden),
  `mkkbl.py` (alle Tastaturbelegungen: `.KBL`-Dateien und `kbd_gr.h` für den
  Kernel – Belegungen nur dort ändern)
- `osfree/` – Win16-Zubehör aus osFree (Kartei, Paintbrush; Reversi und
  Minesweeper seit 6.9 in `apps/`; BSD-3/LGPL-2.1+, Herkunft und Änderungen in
  `osfree/README.md`), gebaut ohne Watcom-Bibliotheken (`osf_app` in
  build.sh, `osfree/w16libc.c`), Diskette 5. Im kleinen Modell Zeiger
  an `LPARAM`/`wsprintf` immer `(LPSTR)` (21.12.2026)
- `gwbasic/` – GW-BASIC (MIT) für die DOS-Box als fertige `GWBASIC.EXE`
  wie `msdos4/`, neu bauen mit `tools/gwbasic.sh` (JWasm + wlink),
  Diskette 5 `\DOS\MDOS` (21.12.2026)
- `os2/` – OS/2-1.x-Schicht (`docs/OS2-1X.md`): DOSCALLS/VIOCALLS/
  KBDCALLS/MOUCALLS/NLS/MSG/QUECALLS/SESMGR/NAMPIPES als NE-DLLs über die FAPI (`format os2 dll`,
  `manyautodata`, `-zu`: Puffer statisch, nie Adressen lokaler
  Variablen an `fx()`); Ordinalzahlen in `os2/ordinals.txt`, Stummel und
  Exportliste aus `tools/os2stubs.py`; neue Funktion = `USHORT API NAME(`
  in der Quelle (DOSCALLS: `doscalls.c` + `dosproc.c` + `dosmisc.c`), der Stummel
  fällt dann von selbst weg. Prüfprogramm
  `tests/os2/os2test.c`, `clibtest.c`, `os2thr.c`, `os2neu.c` (Watcom `-bt=os2 -l=os2`,
  nur Platte), DLLs Diskette 5. Exporte ändern nur AX (`#pragma aux
  __pascal` in `os2dll.h`, Freigeber mit `API_ES`; was Register des
  Rufers braucht, steht in `os2/dosinit.asm`); Tastaturmonitor `ATMON*` in
  `kbdcalls.c` (MONCALLS ruft nur weiter); Systemmeldungen in
  `os2/msg/*.txt` (`tools/mkmsg.py`), Konstanten `=n` in
  `ordinals.txt` (`tools/neconst.py`). Gebundene Programme (NEBOUND) laufen
  nativ, bei fehlender DLL/Funktion als DOS-Programm in der Box
  (`PK_BOUND`, `BOUND=BOX`). Programmarten erkennt nur
  `kernel/progkind.c`, geladen wird über `prog_art` (kernel.c,
  `docs/KERNEL.md` „Programmarten“)
- `sdk/` – Quellen von `FAPI.LIB` (`#define FAPI_LIB`, nur 286-Befehle,
  `docs/SDK-DDK.md`), Prüfprogramm `tests/sdk/libtest.c`; `sdk/paket/` =
  Beispiele und Treibervorlagen des Archivs `atdos-sdk-X.Y.zip`
  (`tools/mksdk.py`), `tests/sdk/paket.sh` baut sie nur aus dem Archiv
- `include/fx.h` – Programmformat: MZ-Stub, `e_lfanew` -> FX-Kopf
- `include/fapi_abi.h` – FAPI-Funktionsnummern, gemeinsam für Kernel und Apps

## Konventionen
- Programme (FX-Version 2): Code (CGROUP) und Daten (DGROUP) getrennt, je
  bis 64 KB, beide ab Offset 0 – gelinkt als DOS-EXE (`ALINK` in build.sh,
  `format dos` wie der Kernel), `mkfx.py` nimmt den Kopf ab (bricht bei
  Segment-Relokationen ab), liest Code-/Datengröße aus der Map und füllt
  den FX-Kopf (18 Byte, `code_size`) bis zur Paragraphengrenze auf (der
  DOS-Stub nimmt das Abbild an Ort und Stelle!). Kernel `load_image`: Code
  einmal laden und teilen, wenn ein laufender Task dasselbe Programm hat
  (`path_key` aus Laufwerk + kanonischem Pfad, dazu Dateigröße), jede
  Instanz eigenes Datensegment (Daten, BSS, Stack); `task_end` gibt den
  Code erst mit dem letzten Benutzer frei. In QEMU geprüft: jede weitere
  COMMAND-Sitzung kostet 42 statt 62 KB. Symbole der eigenen
  GUI-Programme stecken seit 17.12.2026 im Programm (Ressourcenteil
  hinter dem Abbild, `FX_FLAG_RES`, `mkfx.py --res`, build.sh
  `icons_of`, ExtractIcon in gui/icon.c; Programm samt Sprachteilen höchstens 65.280 Byte, Symbole dürfen seit 6.7 dahinter liegen) –
  keine .ICO-Dateien mehr auf den Disketten. Treiber bleiben Version 1
  (ein Segment, `format raw`); IFS-Module seit 12.12.2026 Version 2
  (`dcrt0.asm -DFX2`, `format dos`, Code in eigenen Seiten, Lader
  `drv_cload`/`drv_desc`/`drv_trim`/`drv_free` in modfs.c,
  `docs/HPFS-NTFS.md` „FX 2 für Module“; CS ≠ DS-Basis, nichts über CS
  lesen). crt0: BEGDATA zuerst in DGROUP (Gate-Zeiger
  bei DS:2), _TEXT zuerst im Code (Einsprung 0).
- Der Kernel hat getrennte Code- und Datensegmente wie ein Small-Modell-
  Programm: CGROUP (`_TEXT`) ab linear 10000h, DGROUP (CONST.._BSS) ab dem
  nächsten Paragraphen dahinter (`_DSTART` align 16), je bis 64 KB.
  `start.asm` setzt DS = CS + Codegröße, merkt sie in `kdata_seg`;
  `KDATA_LIN`/`LIN()` in `kern.h` rechnen damit, KCODE/KDATA zeigen dorthin.
  Gelinkt als **DOS-EXE** (`format dos`), weil `format raw` Offsets linear
  statt gruppenrelativ vergibt; `build.sh` schneidet den Kopf ab und bricht
  ab, wenn Segment-Relokationen auftauchen (kein `seg`-Bezug im Kernel!)
  oder DGROUP nicht direkt hinter dem Code liegt. Kein Code darf Daten
  über CS lesen oder Codeadressen als Datenoffsets benutzen.
  Die Speicherverwaltung beginnt direkt hinter den Kerneldaten
  (`mem_init(low, ...)`), MEM zeigt die echte Kernelgröße.
- Jeder Task hat eine eigene LDT: Eintrag 0 Code, 1 Daten/Stack, ab 2 per
  `DosAllocSeg`. Seit 15.11.2026 512 Einträge je Task (vorher 16 in
  DGROUP – Programme kamen nur an ~900 KB): alle LDTs am Stück in einem
  Block; seit 6.5 Stufe 5b liegt jede LDT im Taskbereich ihres Platzes
  (`TD_LDT`, `LDT(t, i)` als Fernzeiger über `TD_SEL(t)`), 512 Einträge,
  unter 3,5 MB 64; Alias-Einträge (VioGetBuf/GetPhysBuf)
  tragen das AVL-Bit (`D_ALIAS`, Byte 6 Bit 4) statt `ldt_alias[]`.
  DGROUP danach 64.296 Byte. In QEMU geprüft: Start, 7ZDEC mit 3,6-MB-
  Ring, DOS-Box, DOOM 1.9 Timedemo (DPMI). Alte Grenzen in Programmen
  (UFAT32 „14 freie LDT-Plätze“, 7ZDEC LM_NSEG 12) lassen sich anheben. Anwendungen sehen keine GDT-Segmente außer dem FAPI-Gate.
  Der Kernel greift über das GDT-Fenster `SCRATCH` (30h) auf beliebigen
  Speicher zu (zweites Fenster `SCRATCH2`, 40h), Laufwerke lesen per DMA in
  `DMABUF` (38h, linear 8000h, 2 KB für CD-Blöcke; Platten nutzen 512).
- Blockgeräte haben eine Blockgröße (`blk[].bsize`, Treiber melden sie in
  `drv_req.bsize`): 512 für Platten/Diskette, 2048 für CD-ROMs. FAT und
  Partitionen nur auf 512er-Geräten, CDs nur lesend.
- Kernelstack je Task (seit 6.5 Stufe 5) 2048 Worte in einer eigenen Seite
  (`kstk_pg[t]`), eingeblendet über ein Fenster in der ersten ganzen Seite
  hinter DGROUP (`kstk_off`) – also im Segment von DS (Kernel-C setzt
  SS = DS voraus); `task_jump` legt den Eintrag über `KSTKPT` um. Kein
  Stapelzugriff zwischen Umlegen und Sprung; `FRAME(t)` nur für `current`.
  Boxen nur in den Plätzen 0..NBOX-1 (`ISBOX`).
- Was mit der Konfiguration wächst, gehört nicht nach DGROUP, sondern in
  eigene Kernelsegmente: `kseg_alloc(bytes)` -> Selektor (GDT-Plätze
  `KSEG_IDX`, `NKSEG`), Zugriff über `__far`-Zeiger. Beispiel: Dateitabelle
  `files` (Größe `FILES=`). `KSEG_IDX(0)` ist fest die Belegungs-Bitmap der
  Speicherverwaltung bei linear 9000h–AFFFh (`MEMMAP_SEL`).
  `struct ifs_file` wird überall als `__far`-Zeiger übergeben.
- Kernel ab 10000h (Code, dann Daten); `ATDOS.SYS` (Code + initialisierte Daten) darf
  höchstens 80 KB groß sein (Diskettenbootsektor lädt 160 Sektoren nach
  1000:0000–23FFF; vorher 128 bzw. 96 – Disketten mit altem Bootsektor
  vor dem Überschreiten von 64 KB mit SYS erneuern), BSS dahinter
  nullt `start.asm` selbst.
- Codesegmente des Kernels (Verlauf in `docs/KERNEL.md`): erstes Segment
  `_TEXT` höchstens 65.520 Byte (start.asm rundet auf 16, darüber hängt
  der Start; build.sh bricht ab) – voll (6.6: 22 Byte frei, 12.12.2026; seit 15.12.2026 2.597 frei, Ton nach KTEXT5 `kernel/audio.c`; seit 16.12.2026 4.734 frei, Box-Start nach KTEXT4 `kernel/boxld.c`, `docs/OPTIMIERUNG.md` C) – Neues weiter in die anderen. KTEXT2
  (`K2MODS`), KTEXT3 (`v86`; seit 27.12.2026 nicht mehr in
  `ATDOS.SYS`, sondern in `BOXCODE.BIN` (Diskette 7, Kennung `k3_id`: nur
  zusammen mit der `ATDOS.SYS` aus demselben Bau), geladen mit der ersten
  Box, Aufrufe von außen nur über die Weichen in `kernel/boxcode.c`,
  build.sh prüft mit `tools/k3check.py`, `docs/BOXCODE-BEDARF.md`; seit 6.8 ebenso KTEXT6 (`K6MODS`: DEM, Redirector, Box-Start, UMB und EMS-Rahmen `boxumb.c`, `vddbox.c`, VGA-Register und Grafik im Fenster `boxvga.c` (6.10, 13h und CGA, `docs/DOSBOX.md`))), KTEXT4 (`K4MODS`), KTEXT5 (`K5MODS`),
  Startcode ITEXT/IDATA (wird nach dem Start freigegeben, `kinit_done`),
  PTEXT (PROCFS, `P`-Module procfs/procsys; seit 27.12.2026 wie der Box-Code nicht im Abbild, sondern `PROCFS.BIN` auf Diskette 7, Selektor `KPROCFS`; Meldungen nur fürs Protokoll mit `KL`/`KI`, Stufen `KL_*` in `kernel/klog.h`, `docs/KERNEL.md`). Je Modul `-nt=KTEXTn`, Gruppen CGROUPn hintereinander,
  DS = CS + Summe der Codegrößen. Selektoren in `kern.h` (build.sh setzt
  die Segmentwerte der Fernaufrufe fest ein, kernel.c prüft beim
  Übersetzen). Einsprünge über Segmentgrenzen sind `__far`; Module in
  KTEXT2/KTEXT4 erreichen Kernelhilfen des ersten Segments nur über
  Thunks (`kernel/k2thunk.c`, `#define` in `kernel/k2.h` – k2.h als
  letztes Include), Ports und CLI/STI inline. Vor dem Verschieben prüfen
  (dmpobj), dass das Modul nah nur eigene Funktionen ruft. Startfunktionen
  gehören in ITEXT (`#pragma code_seg("ITEXT", …)`), `tools/initcheck.py`
  prüft in build.sh die Aufrufe; `tools/wrapcheck.py` prüft Sprünge über
  64 KB (KPAD-Auffüllung). DGROUP des Kernels ist knapp: wachsende
  Tabellen per `kseg_alloc`, große Puffer in eigene Seiten.
- Präemptiv nur aus Ring 3 (irq0 prüft den unterbrochenen Code): der
  Kernel wird nie unterbrochen, Tasks in Ring 3 halten nie die Sperre.
  `klock` ist seit Phase 6 vor allem die Marke für den Kontexttausch;
  Laufwerks-/Treibersperren, Kontext je Task und Reihenfolge der Sperren
  in `docs/BIGLOCK.md`. Neue Variablen, die eine Operation über einen
  Plattenzugriff hinweg hält, gehören in die Kontexttabellen (`kern_ctx`,
  `fat_ctx`, `redir_ctx`, `dem_ctx`); gemeinsame Caches nicht. Im Zweifel
  neue FAPI-Aufrufe nicht in `fapi_nolock` aufnehmen. Daten je Programm
  immer über `PR(t)` (Threads).
- GUI.EXE (`gui/`): DGROUP knapp (`grep "^DGROUP" build/gui.map`,
  heute B190h (12.12.2026, `rf_gid` fern); `ww[]` und `dcv[]` fern seit 08.12.2026, Zeiger
  `struct wnd FAR *`/`struct dcs FAR *`, keine Casts auf nahe Zeiger) –
  vor und nach jeder Änderung vergleichen. Neue Texte in
  gdi.c/user.c/krnl.c fern (`static const char __far`) und über `glogfn`
  ausgeben; neue Puffer per seg_new; neuer Win16-Code mit `GXFLAGS` in
  `gui/k16x.c`/`u16x.c`/`g16x.c`, Bitmap-/DIB-Funktionen in GDI2_TEXT.
  `get_bp2()` nur vorn in Exporten ohne gesicherte Register vor BP
  (build.sh prüft mit `tools/bp2check.py`). Exporte/Ordinalzahlen in
  `gui/ordinals.txt`, eigene Programme `gui/native.txt` (nur hinten
  anhängen); `VW_*`, `guiproto.h` und `native.txt` sind festgeschrieben
  (`docs/DDI.md` „Konsole und Oberfläche“, Neues mit
  `tools/abicheck.py --neu` eintragen, sonst bricht der Bau ab).
  Stand in `docs/GUI-WIN16.md`, `docs/GUI-NATIV.md`.
  Auf einen FX-Kunden wartet die GUI nie ewig: hängt er (5 s still,
  in keinem Aufruf), gibt `px_proc` 0 zurück (Task-Manager, 09.12.2026).
  Strg+Umschalt+Esc/Strg+Alt+Entf in der GUI: Kernel reicht
  `KEY_TASKMGR`/`KEY_CTRLALTDEL` weiter (`vio_gui_key`), TASKMGR.EXE
  bzw. `TASKMGR /C` (Dialog); ungelesen nach 3 s -> TASKMAN bzw.
  Neustart. GUI.EXE hat einen SIG_SHUTDOWN-Handler (Kernel merkt CS/DS
  der Weiche) -> `TASKMGR /Q` fragt alle Programme.
  Win16-Schicht seit 6.8 in `WIN16.DLL` (`docs/GUI-WIN16.md` „WIN16.DLL“):
  ein Linklauf, `tools/w16split.py` teilt danach. Neue Win16-Quellen in
  `W16FILES` (build.sh); in krnl.c/w16ldr.c auf `#pragma code_seg` achten;
  ruft die Oberfläche Win16-Code, bricht der Bau ab, wenn der Aufruf nicht
  in `gui/win16.txt` steht (nur, was ohne Win16-Programm nie läuft).
  Was Windows 3.x einem Win16-Programm erlaubt und hier #GP gibt
  (Selektor 0040h, CMOS, CLI/STI), bildet `gui/w16gp.c` nach, nicht der
  Kernel (`SEG_GPHND`, `docs/KERNEL.md`).
  Win32s ebenso in `WIN32S.DLL` (`gui/w32*.c`, erlaubte Aufrufe
  `gui/win32s.txt`), 32-Bit-Teil `KERNEL32.DLL` in `win32/` (nur Ring 3,
  nur 6.8, `docs/WIN32S.md`); neue Exporte als `K32 ... WINAPI Name(`,
  neue USER32-/GDI32-Funktionen als Zeile in `gui/w32sig.h` oder `F("Name", …)`
  in `gui/w32*.c`; CRTDLL in `win32/crt/`, COMCTL32 in `win32/cctl/`,
  WING32 in `win32/wing/`, OLE32 & Co. in `win32/ole/` (setzt nur um, Tabellen in `olemarsh.c` und
  `include/w32ole.h`), WSOCK32 in `win32/sock/` (über `gui/wsock.c`), VERSION
  in `win32/ver/`, RICHED32 in `win32/rich/`, selten Gebrauchtes in `win32/gdi/` (`W32GDI.DLL`,
  Eingänge in `win32/k32lazy.c`); danach W32KTEST, W32ATEST, W32GTEST, W32TTEST (Threads, auch in 86Box), W32UTEST, W32CTEST, W32VTEST, W32LTEST, W32OTEST, W32RTEST, W32PTEST (Pipes, Textprogramme, `gui/w32pipe.c`, `win32/k32pipe.c`; `soll-p.txt`) und
  W32NTEST (Gegenstelle `tests/win32/gegen.py`) gegen `tests/win32/soll*.txt`
  (W32CTEST in 86Box nur mit `fpu_softfloat = 1`).
  Wer Stil, Lage oder Ende eines Fensters ändert, erhöht `win_gen` bzw.
  `cw_gen`, sonst zeichnet `clip_win` mit altem sichtbaren Bereich
  (24.12.2026, `docs/OPTIMIERUNG.md` B25).
- Bildschirm nur über Sitzungen (`vio.c`): Zeile 0 Titel, 1–23 Sitzung,
  24 Status (bei 43/50 Zeilen entsprechend tiefer). Programme schreiben in
  den Puffer ihrer Sitzung (Puffer immer 50 Zeilen groß). `VioSetMode(1)`
  (Entscheidung des Nutzers, wie MS-DOS EDIT/OS/2-Vollbild): Sitzung hat
  alle Bildschirmzeilen, Titel- und Statusleiste
  fehlen, solange sie im Vordergrund ist; der normale Inhalt wird in eigenem
  Speicher gesichert und bei `VioSetMode(0)` oder Programmende
  (`vio_task_end` in `task_end`) wiederhergestellt. `ses[].top` (1/0) und
  `rows` statt fester Konstanten benutzen.
- Logischer Bildschirmpuffer wie OS/2 1.x (FAPI 3Dh/3Eh VioGetBuf/
  VioShowBuf): LDT-Alias auf den Sitzungspuffer (`ses[].unit`), in
  `ldt_alias[t]` vermerkt – `seg_free` gibt dann nur den Eintrag frei,
  nicht den Speicher (die reservierten Deskriptorbytes sind beim 386 Basis/
  Grenze, daher eigene Bitmaske). Schreiben in den Puffer markiert nichts;
  VioShowBuf(von, bis) markiert fertige Zeilen (nur im Vordergrund, sonst
  zeichnet redraw beim Wechsel alles). EDIT leitet VioWrtStrAtt auf
  `lvb_str` um und zeigt in `getkey_m` vor dem Warten – ein FAPI-Aufruf je
  Bild, nie halbfertige Bilder (Anlass: Flackern auf dem SCAT; vom Nutzer
  auf dem SCAT bestätigt: Öffnen-Dialog mit Maus läuft ruhig). Grundsatz
  (Wunsch des Nutzers): wo man sparen kann, nutzen; hat OS/2 für ein
  Problem eine bewährte Lösung, das gleich sagen.
- Zeilenzahl je Sitzung (`MODE CON LINES=25|43|50`, FAPI VioSetLines/
  VioGetRows): `ses[].lines`, Puffer immer für 50 Zeilen (`SLINES_MAX`,
  `SBYTES` 8000), normal `lines - 2` Zeilen, Vollbild alle, Statuszeile
  `hw_lines - 1`. `redraw()` stellt die Karte bei Bedarf um
  (`set_hw_lines`: 400 Rasterzeilen + 8x16 für 25, + 8x8 für 50; 350 +
  8x8 für 43; Sync-Polarität im Misc-Register, CRTC 06h–16h, Zeichenhöhe
  09h, Cursor 0Ah/0Bh) und lädt den Zeichensatz in Ebene 2 (`load_font`).
  Nur VGA: `start.asm` fragt im Real Mode INT 10h 1A00h (VGA?) und 1130h
  (ROM-Zeichensätze 8x8 in zwei Hälften, 8x16) ab -> `vga_ok`,
  `vga_font*`. Geänderte Zeilen als Bereich `dlo..dhi` statt 32-Bit-Maske.
  `VIDEO`-Deskriptor reicht für 50 Zeilen. Programme fragen die Zeilen mit
  `VioGetRows()` bzw. dem Ergebnis von `VioSetMode(1)` ab, nie fest 23/25.
  Neue Sitzungen (START) erben die Zeilenzahl der startenden Sitzung
  (Wunsch des Nutzers).
  In QEMU geprüft (50, 43, EDIT mit 43, Sitzungswechsel 50 <-> 25),
  vom Nutzer auf dem SCAT mit ET4000 bestätigt. EGA (43 Zeilen, andere Register) nicht
  unterstützt.
- Mitgelieferte CONFIG.SYS (Wunsch des Nutzers): alle Schlüsselwörter
  und Treiberschalter mit REM-Erklärung (Treiber aus `tools/treiber.def`,
  siehe Setup-Disketten oben), Ungenutztes als REM-Beispiel
  (next_line überspringt REM-Zeilen, preload nur Zeilen, die mit DEVICE/
  IFS beginnen); AHA154X mit DEVICE (DEVICEHIGH nur als Beispiel, es
  wirkt wie DEVICE). Grenze: der Kernel liest höchstens 16 KB (`CFG_MAX`, seit 14.12.2026, vorher 8 KB; darüber Meldung und ohne Treiber; Datei 7,7 KB – Abhilfe unter „Setup mit Hardware-Erkennung“). Neue
  Schlüsselwörter oder Schalter dort mit eintragen, Schlüsselwörter auch in
  `is_rem()` von `apps/task_cfgedit.c`.
- Pfade: der Kernel löst sie je Task auf (aktuelles Laufwerk und Verzeichnis)
  und reicht den IFS-Treibern kanonische Pfade `\DIR\DATEI` weiter.
- Sektornummern sind 32 Bit (`unsigned long`); Multiplikation mit der
  Clustergröße per Schieben, keine Watcom-Hilfsroutinen.
- Dateisysteme nur über die IFS-Schnittstelle (`struct ifs_driver`); außer
  `fat.c` kennt kein Kernelteil FAT-Interna. Blockgeräte nie per BIOS ansprechen.
- Schreiben (`fat.c`): Daten und Verzeichniseinträge sofort (`blk_write`),
  FAT nur im 2-Sektor-Cache bis `fat_flush()` am Ende jeder Operation – nach
  jedem FAPI-Aufruf ist das Dateisystem stimmig. Zeiger aus `dir_entry()`
  zeigen in `DMABUF` und gelten nur bis zum nächsten Plattenzugriff.
  Disketten: `revalidate` fragt vor jeder Operation `blk_media` (Wechsel-
  leitung im Treiber), eingehängt wird nur nach einem Wechsel neu.
- Rückgabewerte: `DosExit(rc)` setzt `task.rc`, `task_end` legt ihn beim
  Elternteil in `child_rc` ab (`DosQChildRC`); Ausnahme und Strg+C ergeben
  255. `crt0` beendet nach `main` mit 0 (`main` ist `void`) – wer einen Wert
  liefern will, ruft `DosExit(n)`. COMMAND merkt ihn in `errorlevel`.
- Treiber mit Interrupt (DevHlp in `include/drv.h`, Hilfen in drvlib.h):
  `DH_SETIRQ` (IRQ 3–15 außer 6; `| IRQ_SHARE` teilt mit bis zu zwei
  weiteren Treibern, seit 6.6, Plätze Index Platz * 16 + IRQ, Logik in
  apm.c `irq_set`; PCI-Treiber immer mit `IRQ_SHARE`, 25.12.2026) trägt die Routine in `irq_hoff/hcs/hds`
  ein (start.asm `irq_common`: Aufruf fern mit DS = Treiberdaten, AX = IRQ,
  IF aus, danach EOI; Geister-IRQ 7/15 über das ISR-Register erkannt).
  `DH_PROCBLOCK` mit CLI rufen, nachdem die Bedingung geprüft ist (kein
  verlorenes Wecken), Zustand `T_BLOCK`, Frist `block_until`, kehrt mit STI
  zurück; vor dem Start der Tasks (`current < 0`) HLT-Schleife.
  `DH_PROCRUN` setzt nur Zustände (auch aus dem Interrupt) und `run_flag`/
  `resched_req` – der Scheduler prüft `run_flag` vor HLT bei CLI.
  Ereignis = Treibernummer << 16 | BX. `devhlp_entry_` sichert
  `devhlp_dx` auf dem Stack (Aufrufe aus Interruptroutinen).
  Kernelsperre `klock` (kernel.c): jeder FAPI-Aufruf außer `fapi_nolock()`
  (VIO, KBD, Umgebung, Zeit, Konsole/Pipe-READ/WRITE ...) nimmt sie;
  `schedule_next()` gibt sie ab und der Scheduler gibt sie dem Task zurück
  (`want_lock`), nur ProcBlock (`sched(1)`) behält sie. Strg+C, Neustart
  und `task_end` anderer Tasks warten, solange jemand sie hält. Kernelteile
  ohne Sperre (vio) sichern SCRATCH/SCRATCH2 mit `win_save/win_restore`.
  Im Zweifel neue FAPI-Aufrufe nicht in `fapi_nolock` aufnehmen.
  Lehre (Schreibfehler beim Doppel-XCOPY in 86Box, mit /NOIRQ nie): Alles,
  was vor dem Warten auf die Sperre in globalen Variablen liegt, muss vorher
  gesichert sein – `fapi_dx` (DX, z. B. Länge bei DosWrite) wurde erst in
  `fapi_inner` gelesen und war dann von einem anderen Task überschrieben.
  Jetzt liest `fapi_dispatch` es als Erstes. QEMU zeigte den Fehler nie.
  In 86Box bestätigt (Board-IDE, Master 63 MB CHS + Slave 504 MB, IRQ 14):
  3× zwei XCOPY gleichzeitig ohne Fehler, CHKDSK C:/D: sauber.
  IDE: `wait_irq()` schläft je 2 Takte, prüft danach immer den Status
  (Interrupt beschleunigt nur), `chan[].done` vor Befehl und vor jedem
  Datentransfer löschen; 3 Fehltreffer -> Abfragebetrieb. In QEMU geprüft:
  zwei Sitzungen kopieren und greppen gleichzeitig auf einer Platte,
  `fsck.fat` sauber, 18/18 Kopien gleich; CD über IRQ 15; Rückfall mit nIEN.
- Signale (`sig_deliver` in kernel.c): Rahmen des FAPI-Aufrufs liegt fest
  oben auf dem Kernelstack (`FRAME(t)`, 14 Worte, Aufbau in start.asm
  `fapi_entry_`). Zustellung beim Rücksprung aus der FAPI: Rahmen und
  Ergebnis in `sig_save`, IP auf die Weiche `sig_tramp` (apps/fapi.h),
  AX = Signal; `DosSigReturn` legt alles zurück. Wartende FAPI-Aufrufe müssen
  bei `sig_pending & sig_mask` zurückkehren (KbdCharIn tut es).
  `end_programs()` (SHUTDOWN, Strg+Alt+Entf): SIG_SHUTDOWN, bis 5 s warten,
  Rest mit `task_end` beenden.
- Handles (kernel.c): Einträge der Dateitabelle zählen Verweise (`refs`),
  Eintrag 0 (`CONS`) ist die Konsole, `OF_FILE/OF_PRD/OF_PWR/OF_CON`.
  Programm-Handles 0–2 zeigen über `task.std[]` auf Einträge, eigene ab 3
  (`HBASE`). Freigabe nur über `of_release`. Programme schreiben über
  `puts`/`DosWrite(STDOUT)`, nicht über VioWrtTTY – sonst wirkt keine
  Umleitung (VioWrtTTY nur für Bildschirm-Dialoge wie „-- Mehr --“).
- Schreibfehler (6.8, 28.12.2026, `kernel/werr.c`, `docs/KERNEL.md`
  „Schreibfehler“): was verzögert Geschriebenes verliert, meldet es über
  `werr_lost`; Programme, die Dateien ersetzen oder nach dem Kopieren die
  Quelle löschen, prüfen `DosClose`/`DosBufReset` (`copy_sync` in util.c).
  Neue Plattentreiber liefern bei `DRV_FLUSH` ein echtes Ergebnis (SCSI
  über `drivers/scsisync.h`).
- IDE: Vor einem neuen Befehl nur auf BSY warten (`wait_idle`), nicht auf
  ERR – ein abgebrochener Befehl (FLUSH CACHE kennen die Platten in 86Box
  nicht) lässt ERR stehen bis zum nächsten Befehl. Sonst ist das Laufwerk
  nach dem ersten `blk_flush()` tot (auf dem SCAT nach `CHKDSK /F`). QEMU
  kennt FLUSH CACHE; nachstellen, indem man testweise 00h (NOP) schickt.
- Schreibtests in QEMU mit beschreibbaren Kopien der Abbilder, danach
  `fsck.fat -n` (Partition vorher mit `dd skip=63` herauslösen) und Inhalte
  mit `cmp` vergleichen.
- Watcom-Registerkonvention: Argumente in AX, DX, BX, CX; Assembler-Routinen
  erhalten alle Register außer dem Rückgabewert (AX bzw. DX:AX).
- Kein C-Laufzeitsystem (`-zl`): keine Bibliotheksaufrufe, keine
  32-Bit-Division/-Multiplikation (würde `__U4D` etc. ziehen), keine
  Struct-Zuweisungen.
- FAPI-Aufruf: `call far 0023:0000`, AX = Funktion, BX/CX = Argumente.
  Neue FAPI-Funktionen immer in `include/fapi_abi.h` und in `docs/FUNKTIONEN.md` eintragen.
  Sie bekommen den OS/2-1.x-Namen und, wo es geht, dessen Bedeutung und
  Parameterreihenfolge (sanfte Angleichung an die Family API,
  Entscheidung des Nutzers 21.12.2026); Fehler auf OS/2 über
  `FAPI_OS2ERR`, eine Tabelle für OS/2, Box und Win16 in
  `include/fapi_err.h` (neue `FAPI_ERR_*` dort eintragen,
  `docs/SUBSYSTEME-6X.md`), OS/2-Signaturen für FAPI-Programme in `apps/fapios2.h`
  (`docs/FUNKTIONEN.md` „OS/2-Namen“). Jeder neue Aufruf bekommt in
  `include/natapi.h` eine Klasse (N/D/H/V, sonst bricht
  `tools/nkcheck.py` den Bau ab), dazu einen C-Namen in `apps/fapi.h`
  oder `@INTERN` in `fapi_abi.h` (`tools/sdkcheck.py`; öffentliche
  Aufrufe außerdem in `docs/FAPI-REFERENZ.md`, `tools/refcheck.py`, auch für neue
  `DH_*`/`DRV_*`: `docs/TREIBER-HANDBUCH.md`, `DRV_VERSION` erhöhen); neue gemeinsame
  Strukturen in `tests/sdk/groessen.c`, neue Header für Programme oder
  Treiber in `tests/sdk/header.sh` und `tools/mksdk.py` (Archiv) eintragen; die Subsysteme (`os2/`, `kernel/dem.c`,
  `redir.c`, `gui/`) schreiben N- und D-Aufrufe und Fehler nur als
  `NK_*`/`NKD_*`/`NK_E_*` (native API 6.x, Stufen N0–N4 seit 21.12.2026,
  `docs/NATIVE-API-6X.md`). Regel N5 (Entscheidung des Nutzers,
  21.12.2026): neue Kernelaufrufe zuerst neutral als Klasse N entwerfen
  (kein Subsystem-Wissen im Kernel, OS/2-Name erst in Schicht/FAPI),
  Lücken der Schichten neutral schließen; N6 (`NkWaitMulti`) nur
  vorgemerkt, erst wenn ein Programm oder Rückport es braucht.
- FAPI-Schnittstellen für Dateien müssen lange Namen und Pfade annehmen
  können (bis 260 Zeichen, wie bei OS/2), auch wenn FAT nur 8.3 kennt – der
  IFS-Treiber lehnt ab, was er nicht kann. So laufen Programme später unter
  DOS 6.0 mit langen Namen ohne Neuübersetzung.
- PROCFS wächst mit (gewünscht am 01.01.2027): Kommt am Kernel, an einem
  Treiber oder am Netz etwas hinzu, das einen Zustand oder Zähler hat, zeigt
  PROCFS ihn im selben Zug, mit Namen und Format von Linux, wo es die Datei dort
  gibt (`ents[]` in `kernel/procfs.c`, Funktion in `kernel/procsys.c`,
  `docs/KERNEL.md`, Liste in `docs/FUNKTIONEN.md`).
- Hardware-Erkennung liest immer erst, bevor sie schreibt: Eine Adresse gilt
  nur als Treffer, wenn die gelesenen Werte zur gesuchten Karte passen. Nie
  blind auf einen Port schreiben – dort kann ein anderes Gerät sitzen.
- Mitgelieferte Dateien, die der Nutzer ändert (FIREWALL.INI, HOSTS,
  DOSBOX.INI, LINUX.MAC …): SETUP und SYS behalten geänderte (6.10,
  `apps/keepcfg.h`, CRC jeder ausgelieferten Fassung; nach einer Änderung
  dort ergänzen, `tools/keepcheck.py`, `docs/SYSTEM-DATEN.md`).
- Bildschirmtexte in CP437: Umlaute als Escape (`\x84` ä, `\x94` ö, `\x81` ü,
  `\xE1` ß), auf folgende Hex-Ziffern achten.

## Bauen und testen

    ./build.sh          # NASM + Open Watcom -> build/atdos-fd.img

Werkzeuge in einer neuen Umgebung einrichten (wie `.github/workflows/build.yml`):

    sudo apt-get install -y nasm mtools qemu-system-x86 dosfstools
    curl -sSL -o ow.tar.xz https://github.com/open-watcom/open-watcom-v2/releases/download/Current-build/ow-snapshot.tar.xz
    mkdir -p ~/watcom && tar -xJf ow.tar.xz -C ~/watcom
    export WATCOM=~/watcom INCLUDE=~/watcom/h PATH=~/watcom/binl64:$PATH

Für AT-DOS 7.0 (32 Bit) richtet `tools/setup-32.sh` die Werkzeuge ein
(Open Watcom 32, GCC für den 486 als `i486-elf`/`i486-w64-mingw32`, MinGW,
Bochs, 86Box; `tools/cpucheck.py` meldet zu neue Befehle), getrennt vom
16-Bit-Bau – siehe `docs/BUILD-32.md`.

Speicherkarte (physisch, linear mit Kernel-Alias, je DOS-Box, 5.x, Plan
7.0): `docs/SPEICHERKARTE.md`.

Startcode nach dem Booten freigeben (Init-Segment für Kernel und
Treiber, gemessen ~20 KB Kernel + 27–59 % jedes Treibers; Vorschlag,
noch kein Code): `docs/INIT-SEGMENT.md`.

CI: `tools/ci-tools.sh` installiert NASM und mtools per apt (drei
Versuche), sonst aus dem Quelltext (nasm.us, ftp.gnu.org) nach
`$HOME/citools` – im November 2026 löste der GitHub-Rechner die Ubuntu-
Paketquellen nicht auf. `CI_FORCE_SRC=1` erzwingt den Quelltext-Weg.

Aus der Cloud-Umgebung lassen sich Commits pushen. Zweige anlegen geht
seit dem 13.11.2026 (Test `zweigtest` per `git push origin
HEAD:refs/heads/zweigtest` angelegt) und Löschen auch: `git push
--delete` meldet zwar „unexpected disconnect“, der Zweig war danach aber
weg (ls-remote direkt danach zeigte ihn noch – kurz warten, erneut prüfen). Tags: weiter HTTP 403 am Git-Proxy der Umgebung (17.11.2026 geprüft, auch für Namen außerhalb des Rulesets `v*`). Umweg (vom Nutzer ausdrücklich freigegeben): Workflow `.github/workflows/tag.yml` (Tag, Ref, anlegen/loeschen), gestartet über die Actions-Schnittstelle; `v*`-Tags lassen sich dort nur anlegen (Ruleset „Version“: Löschen/Überschreiben nur Admins), löschen in GitHub. Force-Push auf Tags hat der Nutzer in GitHub gesperrt (17.11.2026, Ausnahme Repository-Admin); der Workflow pusht ohne --force und prüft die Namen (kein `-` vorn). Keine
Arbeitszweige ohne Absprache anlegen.
CI-Läufe blieben im November 2026 mehrfach in der Warteschlange hängen
(„not queued yet“, weder abbrechen noch löschen ging); ein von Hand
gestarteter Lauf (workflow_dispatch) lief durch, `concurrency` bricht
dann den älteren ab.

Regel für `main` auf GitHub (Ruleset; `6.x` hat keine eigene, auch dort nie Force-Push): kein Löschen, kein Force-Push,
lineare Historie, Pull Request – mit Ausnahme „Repository admin“
(Always allow), damit die Claude-Sitzung direkt pushen kann (sie pusht
im Namen des Nutzers, eine Ausnahme nur für die App greift nicht).
Der direkte Push ist eine Übergangslösung, solange der Nutzer allein
arbeitet. Geplant (Entscheidung des Nutzers), sobald mehrere Personen
mitarbeiten: (1) Regel für `main` verschärfen – Pull Request für alle,
„Require status checks to pass“ mit dem CI-Build als Pflichtprüfung,
evtl. Freigabe durch eine zweite Person; (2) die Admin-Ausnahme fällt
weg, auch Claude-Sitzungen arbeiten über Arbeitszweige + PR (dafür muss
die Umgebung Zweige anlegen dürfen – heute HTTP 403 über den Proxy);
(3) Auto-merge und „Automatically delete head branches“ einschalten
(PR öffnen, Auto-merge an, GitHub mergt nach grünem Build und löscht
den Zweig); (4) hängen die Actions wieder in der Warteschlange wie im
November 2026, hängen auch die Merges – Ausweg: eigener Runner.

Skills für Claude-Sitzungen (allgemeine Projektregeln, vom Nutzer
freigegeben 12.12.2026) unter `.claude/skills/`: `atdos-qemu-testaufbau`
(Testabbilder ext/HPFS/exFAT, WfW-3.11-Referenz-VM),
`atdos-86box-pruefung` (Maschinen, Fallen, Ablauf),
`atdos-aenderung-abschliessen` (Bauen, Testen, Commit auf `main`, Doku,
Rückport-Merkliste), `atdos-386-rueckport-pruefen` (386-Code ohne
`#ifdef CPU386` aufspüren, der den Rückport nach `5.x` bremst; wann und
wie eine Weiche). Bei Regeländerungen hier und dort nachziehen.

Prüfskripte der Fehlerdurchsicht (30.12.2026): `tests/durchsicht/`, Anleitung
samt nötigen Paketen und Herkunft der 86Box-ROMs in der README.md dort; neue
Skripte dort ablegen, ohne feste Pfade, ohne fremde Dateien.

QEMU-Tests ohne Bildschirm: `-display none -monitor unix:...`, Tasten per
`sendkey`, Bild per `screendump` (PPM -> PNG mit Pillow) ansehen.

86Box (Referenzmaschinen SCAT-286, 386DX/386SX als Untergrenze, P3B-F
als Obergrenze; Bau ohne Qt aus /tmp/claude-0/ref/86Box, ROMs als sparse
checkout, Lauf unter Xvfb, Monitor über stdin, `run86t.sh` für fddload):
`docs/TESTMASCHINEN.md`. Konfigurationen in `86box/*.cfg`.

Start von Platte in QEMU: `qemu-system-i386 -hda build/atdos-hd.img -boot c`.
Der Nutzer will AT-DOS auch in Proxmox (KVM) laufen lassen: SeaBIOS,
i440fx, Platte an IDE oder am „LSI 53C895A“ (NCR8XX.SYS), nicht VirtIO.
`ATSYS.COM` lässt sich in DOSBox-X testen (`imgmount d ziel.img -t hdd -size
512,63,16,130`, Diskette als A:), danach das Ziel in QEMU starten.

Falle beim Umstecken von Platten zwischen Adaptec und IDE: FDISK schreibt
den Partitionsanfang auch als CHS mit der Geometrie des Controllers
(Adaptec 64/32, IDE z. B. 16/63). Der MS-DOS-MBR lädt per CHS und meldet am
anderen Controller „Betriebssystem fehlt“, obwohl MS-DOS, AT-DOS und
`hdboot.asm` (alle über die Sektornummer) die Partition lesen. Abhilfe:
am Zielcontroller neu partitionieren. Auf dem SCAT bestätigt.

Für Plattentests in QEMU dient `IDE.SYS` mit einer FAT16-Testplatte
(`-drive file=hdd.img,if=ide,snapshot=on`, angelegt mit `mpartition`/`mformat`).
QEMU emuliert keinen Adaptec – `AHA154X.SYS` lässt sich nur in 86Box testen.

Eingaben im QEMU-Test per Monitor `sendkey`; QEMU benennt Tasten nach
US-Belegung, der Kernel wertet deutsch aus (`y`/`z` vertauscht).

Schnelltest headless in QEMU (`qemu-system-i386 -fda build/atdos-fd.img`), der
echte Test ist eine 286-Maschine in 86Box. QEMU emuliert keinen echten 286
und prüft Segmentgrenzen nicht – ein Zugriff über die Grenze läuft in QEMU
durch und endet auf dem SCAT mit #GP. Deshalb bei jedem Zugriff über ein
Fenster (`SCRATCH`, `SCRATCH2`, Anwendungssegmente) die Grenze selbst prüfen.

CI der 7.x: `.github/workflows/build.yml`, Aufgabe `k7`; GCC für den 486 kommt aus dem
Zwischenspeicher von GitHub, nach einer Änderung an `tools/setup-32.sh` baut sie ihn neu
(rund eine Viertelstunde). Das Folgende gilt für die 6.x:
CI baut bei jedem Push auf `6.x` und veröffentlicht Disketten, Platte und Setup-CD als
Release `latest-6.x` (bis 01.01.2027 `latest`).
Build-Nummer (Wunsch des Nutzers, damit klar ist, welches Abbild getestet
wurde): build.sh schreibt `build/version.h` (ATDOS_BUILD = in der CI
`GITHUB_RUN_NUMBER` wie auf der Actions-Seite, lokal Anzahl der Commits
+ „lokal“, ATDOS_REV = Kurz-Hash, `+` bei ungesicherten Änderungen,
ATDOS_DATE), VER in CMD zeigt „Build n (hash, Datum)“; die CI checkt mit
`fetch-depth: 0` aus (sonst zählte sie 1).
Auf `5.x` (Wunsch des Nutzers, wie Windows 10 19045.n): fest 240 (CI-Lauf
von 5.0, 8d7f54f), hinter dem Punkt die Commits seither, z. B. 240.5.

Nachschlagewerke (Lizenz beachten): Microsoft hat 2024 MS-DOS 1.25/2.0/
4.0 unter MIT veröffentlicht (github.com/microsoft/MS-DOS, Klon unter
/home/user/microsoft/ms-dos falls vorhanden): `v4.0/src` vollständig,
darin `MEMM` (EMS-Manager im V86-Modus für den 386, Vorläufer von
EMM386; ELIM.INC nennt vdmad.inc aus Win386 2.03) und SMARTDRV;
INT 2Fh-Kennungen in INC/MULT.INC (16h WIN386, 17h Zwischenablage).
`v4.0-ozzie`: Multitasking-DOS-4-Beta (Grundlage dieser Zeitlinie, auf
MS-DOS-2-Quellen) als Disketten + 11 Handbücher als gescannte PDFs (ohne
Textebene). Für virtuelle Geräte außerdem DOSEMU2 (GPL, V86 wie wir),
DOSBox (GPL, SB/OPL), ReactOS NTVDM (GPL). DR-DOS/OpenDOS 7.01 (Klon von github.com/roytam1/edrdos unter /tmp/claude-0/edr/edrdos, falls vorhanden; Entscheidung des Nutzers, 27.11.2026: „wenn man lesen darf, sollte man es tun“): Caldera-Lizenz LICENSE.TXT, Teil IV – Quelltext frei für persönliche, nicht-kommerzielle Nutzung, abgeleitete Werke bleiben Eigentum von Caldera (TITLE) und gehen an Caldera zurück; nicht GPL-verträglich. Also nur lesen (Verhalten, Strukturen, wie DR-DOS Windows 3.x bedient), nichts abschreiben oder übersetzen, eigenen Code schreiben; Herkunft als „nachgelesen in OpenDOS 7.01“ vermerken. OS/2-Quellen sind nicht
freigegeben (Lecks nicht verwenden).

Zweite Meinung: Der Nutzer hat einen Gemini-MCP-Server verbunden
(`gemini_chat_completion`). Funktioniert mit `model: gemini-3.5-flash`;
3.1 Pro ist im kostenlosen Kontingent gesperrt (Limit 0), die 2.x-Modelle
gibt Google nicht mehr heraus. Projektbeschreibung als `systemInstruction`
mitgeben – Gemini kennt AT-DOS nicht. Antworten gegen den Code prüfen:
beim CHKDSK-Review waren 2 von 8 Punkten echte Fehler (Verzeichnisschleifen,
unlesbare FAT 1), der Rest war schon gelöst oder passte nicht.

## Offene Pläne

Was erledigt ist, steht mit Prüfung in den Dokumenten unter `docs/`
(Übersicht unten). Reihenfolge bis 7.0 (vom Nutzer freigegeben,
15.12.2026): `docs/FAHRPLAN.md` – 1. Programmfehler/Office-In-Place/
SDK-DDK, OLE2DISP; 2. Tempo und Speicher; 3. 6.6 frei, 6.5 überholt,
Rückport 5.x (Multimedia vorab); 4. PCMCIA, USB (vor 7.0); 5. 6.7/5.7
als Abschluss der 16-Bit-Linie (Win16 komplett, Pixelreste, Trennung von
Kernel und Subsystemen nur 6.x (22.12.2026), zuletzt
Win32s nur 6.x), danach nur Pflege; 6. 7.0. Versionsschema 7.x–9.x,
ELF und Subsystem-Formate seit 17.12.2026 ebenda. Offen bzw. vorgemerkt:

- **6.6 auf `main`**: Zeichenschicht Stufe 2 erledigt (Menüs,
  Verschieben, ScrollWindow/ScrollDC/BitBlt vom Bildschirm über die
  Latches, 09.12.2026, `docs/GUI-NATIV.md`); Win16 als eigener Prozess
  zurückgestellt (Nutzer, 09.12.2026; seit 29.12.2026 in 6.9,
  ausgeschaltet, `docs/ZWEI-PROZESSE.md`; der geteilte Grafiktreiber Ring 0/Ring 3 ist
  seit 28.12.2026 in 6.9: `MGA.SYS` + `MGA.GDR`, seit 29.12. auch S3, Cirrus,
  Mach64, W32 (gemeinsam `drivers/gfx2d.h`, `gdr/gdrmain.h`), `gdr/`, `gui/gdr.c`,
  Vorgabe seit 29.12.2026, aus mit `SET GUIRING3=0`, `docs/DDI.md` „Zweiteilige Grafiktreiber“, vorläufig), stattdessen Absturzschutz wie
  Windows 3.1 (`SEG_XCPTHND`, `docs/GUI-WIN16.md`);
  Rechenkerne mit 32-Bit-Code erledigt (Kryptographie, SHA-512, AES-GCM,
  CRC-32, LZMA, 09./10.12.2026, Regel oben).
  486 zur Laufzeit: `cpu_486`, INVLPG in `pg_win`/segpg.c (09.12.2026,
  `docs/KERNEL.md`, ohne messbaren Gewinn – weitere 486-Wege nur gemessen).
- **GUI/Win16 offen**: WINHELP.EXE (Hilfedateien von Windows 3.1,
  `WinHelp()` aus Win16-Programmen) Stufe 1/2 und Bilder erledigt
  (12.12.2026), Office-4.3c-Hilfen, Kopieren, klickbare Bilder (SHG)
  und Drucken erledigt (14.12.2026), Hilfedateien von Windows 3.0
  erledigt (15.12.2026); bewusst offen gelassen
  (Entscheidung des Nutzers, 15.12.2026: Thema abgeschlossen):
  Metadateien, Fenster aus `|SYSTEM`, Themen über
  32.000 Bildpunkte – `docs/WINHELP.md`. PowerPoint „Unzureichende Systemressourcen“ erledigt
  (10.12.2026: WM_GETFONT an Dialoge, `docs/GUI-WIN16.md`); Drucken Stufe 2
  erledigt (Graustufen, Farbdrucker, Druckerwahl, 09.12.2026), Stufe 3
  erledigt (PostScript-Drucker, Spooler über PRINT, Druck-Manager
  PRINTMAN.EXE, 09.12.2026) – `docs/GUI-WIN16.md`.
  Testreihe für die Win16-API (Abdeckung gegen Wine-Specs, eigene
  Vergleichstests gegen Windows 3.1 in 86Box): Konzept freigegeben
  11.12.2026, Stufe 1 erledigt (`tools/w16cov.py` mit
  `tools/w16exports.txt`: Abdeckung, `--ne` für Importe echter
  Programme), Stufe 2 erledigt (`gui/demo/r_krnl.c`, `r_user.c`,
  `runall.c` auf `build/w16ref.img`, Sollwerte aus WfW 3.11 in
  `tests/win16/soll/`, Vergleich `tools/w16cmp.py`; die 42
  Abweichungen sind behoben, 12.12.2026, 0 ungeklärt), Stufe 3
  begonnen (`gui/demo/r_msg.c`: Nachrichtenfolgen um Fokus, Capture,
  Kombinationsfeld, Aktivieren; Kombinationsfeld wie Windows 3.1,
  12.12.2026; `gui/demo/r_ctl.c`: Standardsteuerelemente, 0
  ungeklärt; `gui/demo/r_dlg.c`: Dialog-Manager, 0 ungeklärt, 12.12.2026; Fensterlage (WM_WINDOWPOS*, auch SetWindowPos/MoveWindow, Minimieren/Maximieren, Verschieben/Größe mit Tastatur und Maus) in R_MSG 0 ungeklärt), Stufe 4 begonnen (`gui/demo/r_gdi.c`: GDI
  pixelgenau über CRC + BMP, `tools/w16gdi.py`; Pinselraster, nächste
  Farbe und Schwarzweiß wie Windows 3.1, 12.12.2026; `gui/demo/r_txt.c`:
  Text und Schriften mit eigener Testschrift `R_TEST.FON` aus
  `tools/mkfon.py`, 0 ungeklärt, 14.12.2026; `gui/demo/r_mf.c`:
  Metadateien (Sätze Wort für Wort, Metadatei-DC zeichnet nicht), 4
  Bildpunkt-Reste, 14.12.2026; `gui/demo/r_prn.c`: Drucker-DCs
  (WfW-VM mit HP LaserJet Series II, Treiberwerte nur als Umgebung),
  14.12.2026; `gui/demo/r_pal.c`: Paletten, `R_PAL.LOG` (16 Farben, 1
  Bildpunkt-Rest) bzw. `R_PAL8.LOG` (256 Farben, Soll aus WfW mit
  SVGA256.DRV unter QEMU `-vga cirrus`; Systempalette nach außen mit den
  Plätzen von Windows, `gui/pal.c` `pal_w2h`/`pal_h2w`, 5 gewollt),
  14.12.2026; `gui/demo/r_ipc.c`: Zwischenablage (`gui/clipbd.c`),
  Haken, DDE und DDEML, 1 gewollt, 14.12.2026; Funde mit den
  SDK-Werkzeugen (WM_CTLCOLOR der Steuerelemente, CW_USEDEFAULT,
  Importe nach Modulname) und SDK-Beispielen (Dialoglage, PC_EXPLICIT,
  Menü rechtsbündig, Listenleiste, Maus unter neuem Fenster; zweiter
  Durchgang: Titel überlappter Fenster, Kind-Titelleisten, MDI-Kind
  maximiert samt Menüleiste des Rahmens, SetWindowsHook; dritter
  Durchgang mit den DDK-Prüfprogrammen: ROP3 mit 16 Farben,
  GetBitmapBits, EnumObjects, Alt in Kind-Dialogen, OLE-1-Server),
  15.12.2026; OLE 2 macht die
  Archivprogramm-Sitzung; R_GDI samt Ringen, runden Ecken und
  Bögen mit breitem Stift 0 ungeklärt, 24.12.2026) –
  `docs/WIN16-TEST.md`.
- **GUI mit 2 MB** erledigt (11.12.2026, vom Nutzer vorgezogen: der
  NE-Lader lädt Segment für Segment in den Programmbereich,
  `docs/SPEICHER.md` „Segmente je einzeln“; braucht die Auslagerungsdatei;
  2 MB bleibt Rauchtest, jetzt mit GUI).
- **Registry**: weitere Einzeldateien umstellen – `docs/REGISTRY.md`.
- **Box**: KRNL386 in 86Box erledigt (11.12.2026, 0002h-Selektoren beim
  PM-Eintritt, `docs/DOSKERN.md` „KRNL386“), Absturz von WIN bei 2 MB
  erledigt (11.12.2026, WINLDR prüft 256 KB DPMI-Speicher wie DOSX),
  Windows 3.1 läuft mit 2 MB (DPMI-Zusage zählt die Auslagerungsdatei,
  `ldt_grow` räumt 16 Seiten mit `swap_make_run` frei, „Speichergrenze“), Leerlauf 1689h erledigt (10.12.2026, mit
  echtem Windows 3.1 noch nachzumessen), DEFRAG/FASTOPEN
  (zurückgestellt) – `docs/DOSKERN.md`; Grafik für Windows 3.1 über
  VBESVGA.DRV abgedeckt (bis 1024×768×32, 11.12.2026), Treiber je Chip
  zurückgestellt – `docs/WIN31-GRAFIK.md`; Latch-Kopien hinten bewusst
  nicht (`docs/DOSBOX.md`).
- **Speicher**: nichts offen – Cache bei 3 MB mit vier Boxen ist
  entschieden (unter der Untergrenze, keine Änderung, `docs/BIGLOCK.md`),
  5.x Segment-Auslagerung ist auf `5.x` gebaut (`docs/SWAP-5X.md`).
- **Treiber**: VIOSCSI.SYS, VIOSER.SYS mit Gastagent QEMUGA.EXE,
  VIORNG.SYS und VIOBAL.SYS erledigt (11.12.2026, `docs/TREIBER.md`;
  Programme erreichen Treiber über DosDevIOCtl 71h / `DRV_IOCTL`,
  Zufall in den Pool über `DH_ENTROPY` 35, Seiten über `DH_PAGES` 36;
  QEMUGA fragt VIOBAL jede Sekunde; 6.10: Uhr, Laufwerke, SETUP trägt ihn ein,
  Dienste zu VM-Treibern in `vm_sys`/`vm_exe` von task_setup.c, Prüfung
  `tests/gastagent/`); VirtIO 1.0 ohne Legacy erledigt
  (11.12.2026, dazu geteilte IRQs `IRQ_SHARE`, NKSEG 40, WIN_MMIO 32,
  `docs/TREIBER.md`).
  Für 6.7 (Entscheidung des Nutzers, 24.12.2026): `AIC6360.SYS`
  (AHA-1520A/AVA-1505), `AM53C974.SYS` (DC-390), AIC-789x in
  `AIC7XXX.SYS` (2940U2W, 3950U2; je Kanal/Karte eine Zeile), `IDE.SYS`
  mit drittem/viertem Kanal und PCI-Karten (CMD 640/646/648/649, Promise)
  – 86Box, `docs/TREIBER.md` „Weitere SCSI- und IDE-Controller“. Neue
  SCSI-Treiber auf `drivers/scsilib.h` aufsetzen (nur `run()` schreiben).
  Kartenkerne in `drivers/chip/` sind auf `main`, `5.x` und dem 7.x-Zweig
  **dieselbe Datei** (Entscheidung des Nutzers, 27.12.2026): Regeln in
  `hw.h` und `docs/TREIBERKERN.md`, build.sh prüft mit `-2` und GCC;
  Korrekturen dort auf alle drei Zweige übernehmen.
  Umgebaut: RTL8139, NE2000, E100, BUSLOGIC, AHA154X, NCR8XX, AIC7XXX –
  neue PCI-/ISA-Karten gleich als Kern und Hülle anlegen.
  VMware-Netzkarte `VMXNET3.SYS` (`chip/vmxnet3.h`, 6.10, 01.01.2027, Diskette 8, dafür WAVE.COD auf 4, VIORNG.SYS auf 3).
  Die CONFIG.SYS darf auch mit CR LF die 16 KB nicht überschreiten (mkhw.py prüft).
  Seit 28.12.2026 auch USB (`chip/uhci.h`, `ohci.h`, `ehci.h`, `hid.h`, `bot.h`,
  gemeinsame Hülle `drivers/usbhost.h`, seit 31.12.2026 `xhci.h` = `XHCI.SYS`, 6.10, nur QEMU, Diskette 8); seit 29.12.2026 Ton (`chip/sb.h`, `ess.h`, `wss.h`, `pas16.h`, `gus.h`, gemeinsam `isasnd.h`, `isadma.h`, `opl.h`) und alle Netzkarten (neue auf `drivers/nethull.h` bzw. ohne Busmaster `nethullp.h` aufsetzen), dazu IDE mit ATAPI
  (`chip/ata.h`, nur 6.9 und 7.x).
  Der Vorladebereich beginnt bei 79000h (`PRE_HI`), `ATDOS.SYS`
  höchstens 416 KB. Für 6.8 (Wunsch des Nutzers, 26.12.2026):
  `BUSLOGIC.SYS` (BT-958 & Co., vor AHA154X.SYS) und `QLOGIC.SYS`
  (Firmware nur vom Karten-BIOS, nie eine mitliefern), dazu AHA-274x in
  `AIC7XXX.SYS`, `AHA1740.SYS` (EISA über `drivers/eisa.h`), `WD33C93.SYS`,
  HighPoint und `/CMD640` in `IDE.SYS` (erledigt 26.12.2026). Tontreiber
  seit 6.8 auf `drivers/audlib.h` aufsetzen (nur `hw_*` schreiben, die Karte selbst seit 6.9 als Kern in `drivers/chip/`,
  `docs/TREIBER.md` „Ältere Soundkarten“), in treiber.def vor SB16.SYS; PCI-Karten mit `AUD_PCI` (6.9, `ES137X`, `AC97`, `HDA`, `CMI8X38`, `SOLO1`, `AWE64D`, `AU8830`, `YMF7XX` – Yamaha nur in 86Box, Mikrocode –, Prüfung `tests/durchsicht/ton/start.sh`). `ECC.SYS` zählt
  Speicherfehler (440BX/GX, 26.12.2026, `docs/TREIBER.md` „ECC-Speicher“). Plattentreiber für
  Busmaster melden `DRV_BIGCNT` in `lba` (32 KB je Auftrag, 6.10, `docs/OPTIMIERUNG.md`
  „Plattenaufträge über 8 KB“). Neue
  Plattentreiber belegen ihre Ports bzw. `RES_MEM`/`RES_PCI` per `claim()`,
  bevor sie die Karte anfassen (doppelte Zeile = Datenverlust).
  Warten auf Hardware/86Box (am 11.12.2026 gegen master fc65dec
  geprüft: AHA-154x weiter ohne Trennen, kein e1000): NCR synchron/
  Wide, AHA154X mit mehreren CCBs, E1000 außerhalb von QEMU.
  Matrox `MGA.SYS` Stufe 1 (2D-Einheit für die GUI: Füllen, Kopieren;
  `DH_GFXFG` 37) erledigt (11.12.2026, `docs/TREIBER.md`, GUI-Seite
  `docs/GUI-NATIV.md` „2D-Einheit“); Mauszeiger in Hardware mit Haken
  beim Sitzungswechsel (`DH_GFXREG` 38 -> `DRV_GFX` 11) erledigt
  (11.12.2026); Bild bis 16 MB (PDE 1019–1022, `MEM_LOW_PG` 2 GB − 20 MB)
  erledigt (11.12.2026), Bildwiederholrate `MGA.SYS /R:nn` über die
  PLLs erledigt (11.12.2026); eigener Modus 1152×864 (`DH_GFXMODE`,
  Zusatzmodi 3E00h + i, vesa.c dafür in KTEXT4) erledigt (12.12.2026,
  86Box, `docs/TREIBER.md`).
  Tseng `W32.SYS` (ET4000/W32, W32i, W32p: Beschleuniger über die MMU
  bei B8000h, Sprite als Mauszeiger in 256 Farben, dieselben `MGA_*`-
  Aufträge; GUI fragt erst MGA.SYS, dann W32.SYS) erledigt (15.12.2026,
  86Box asus386 W32i, `docs/TREIBER.md` „Tseng“; Diskette 5, Diskette 1
  war knapp, siehe unten).
  Cirrus `CIRRUS.SYS` (GD5426–GD5480: BitBLT über GR20h–33h, Zeiger
  32×32 über SR10h–13h, nur Ports und Fenster A0000h, 286-tauglich;
  dritter Name in `acc_setup`) erledigt (15.12.2026, 86Box asus386
  GD5434, `docs/TREIBER.md` „Cirrus“; Diskette 5; CONFIG.SYS-Texte zu
  MGA/W32 gekürzt, Diskette 1 hat 162 Byte bis zum nächsten Cluster).
  ET4000AX braucht keinen (kein Beschleuniger).
  S3 `S3VIRGE.SYS` (Trio3D/2X, ViRGE, DX, VX, GX2; nur 6.7, Entscheidung
  des Nutzers) erledigt (23.12.2026, 86Box P3B-F, `docs/TREIBER.md`
  „S3“; Diskette 5), dazu Grafik-DDI 1.2 `DDI_SYNC`: die Karte arbeitet
  neben der CPU, `b8_bank` in gdi.c wartet vor jedem Zugriff auf den
  Bildspeicher (`docs/DDI.md`); MGA.SYS ebenso (23.12.2026);
  ATI `MACH64.SYS` (Mach64 GX bis Rage XL, PCI/AGP; nur 6.7) erledigt
  (24.12.2026, 86Box P3B-F, `docs/TREIBER.md` „ATI“; kein True Color,
  die BIOS melden nur 24 Bit je Punkt; Diskette 5);
  SCSI der VMs (6.10, 31.12.2026): `PVSCSI.SYS`, `MPTSCSI.SYS`, `MEGASAS.SYS`
  auf der gemeinsamen Hülle `drivers/scsihull.h` (neue Controller, die Befehle
  selbst zu Ende führen, dort aufsetzen), nur QEMU; Setup-CD lädt PCI-Platten-
  treiber bedingt über `BASEDEV=/PCI:` (`docs/NOTSTART.md`).
  NVMe (6.10, 31.12.2026): `NVME.SYS`, Kern `chip/nvme.h` (auch in der 7.x), QEMU und VMware Fusion.
  VMware `VMSVGA.SYS` (SVGA II, 6.9, 29.12.2026, nur Ring 0, QEMU `-vga vmware`;
  VMware selbst ungeprüft, `docs/TREIBER.md` „VMware“; Diskette 8);
  seit 29.12.2026 verknüpft die Karte auch (`DDIC_ROP`, `DDIL_COPY`, Wunsch des Nutzers: wo die Hardware es hergibt, wird es genutzt; vorläufig bis 6.10, `docs/DDI.md`);
  Ältere S3 `S3.SYS` (801 bis Trio64V2, ISA/VLB/PCI; 6.9, 29.12.2026,
  `chip/s3t.h`, `docs/TREIBER.md`): meldet dem Kernel den linearen
  Bildspeicher über `DH_GFXLIN` (56);
  3dfx `TDFX.SYS` (Banshee, Voodoo3, Velocity, PCI/AGP; 6.9, 29.12.2026,
  `chip/tdfx.h`, `docs/TREIBER.md`), kein 3D;
  mit `DDI_LIST` (1.3, 24.12.2026, alle Grafiktreiber) ist die Karte maßgeblich statt des Schattenbilds, wer in den
  Schatten zeichnet, ruft `cpu_on`/`cpu_off` (`docs/GUI-NATIV.md` „Die
  Karte zeichnet selbst“);
  W32/CIRRUS warten weiter je Auftrag (in 86Box nichts zu gewinnen).
  **Kür** (Entscheidung des Nutzers, 13.12.2026: erst, wenn alles
  andere abgeschlossen ist): Treiber für alles, was 86Box enthält und
  wofür es freie Vorlagen gibt – Grafik Stufe 1 Bankwechsel je Chip in
  `hwbank()` (Trident 8900, OAK, Paradise, Video7, ET3000, ältere
  S3/ATI; auf 5.x dann VESA nur zur Moduswahl), Stufe 2 eigene Treiber
  mit 2D-Einheit/Zeiger (S3 801–Trio64 seit 6.9 `S3.SYS`; offen ATI Mach32, Trident
  TGUI9440); ebenso die relevanten Plattencontroller, die noch fehlen.
  Vorlagen: X.Org (MIT, übernehmbar mit Vermerk), Linux (GPLv2-only),
  VGADOC/Datenblätter; 86Box nur lesen. Ohne echte Karte nur „geprüft
  in 86Box“.
- **Domäne**: Laufwerke und (seit 11.12.2026) Drucker (`Printers.xml`)
  aus Gruppenrichtlinien erledigt (GPUPDATE,
  09.12.2026, `docs/NETZWERK.md` „Gruppenrichtlinien“);
  Registrierungsrichtlinien (Registry.pol beider Seiten ->
  `Software\Policies`, FIREWALL als erster Abnehmer) erledigt
  (10.12.2026, „Registrierungsrichtlinien“); weitere Abnehmer CMD,
  REG, TASKMGR/TASKMAN, SNTP erledigt (10.12.2026, `apps/polcli.c`
  liest ohne REGSRV-Start, „Weitere Abnehmer“); Anmeldeskripte (NETLOGON)
  gestrichen (Entscheidung des Nutzers, 10.12.2026, „Kein NETLOGON“);
  Rechnerseite mit eigenem Rechnerticket erledigt (11.12.2026, `NAME$`
  aus DOMAIN.KEY, auch ohne Anmeldung, `docs/NETZWERK.md`).
  KINIT liegt seit 10.12.2026 auf Diskette 2 (Platz für FIREWALL).
- **Netz**: DHCPv6 (zustandslos), MLD, Fragmente, Pfad-MTU erledigt
  (11.12.2026, `docs/NETZWERK.md` „Pfad-MTU, Fragmente, MLD, DHCPv6“);
  Cloudflare/TLS nicht nachzustellen (WGET kommt heute durch, „TLS mit
  Cloudflare“ – bei erneutem Fehler Meldung vom Nutzer) – Firewall
  ausgehend, DENY und SAVE erledigt, 10.12.2026. Weitere Netzkarten
  (Wunsch des Nutzers, 09.12.2026, statt PPP/Modem): WD8003/WD8013,
  3C503, 3C509B, PCnet-ISA (PCNETISA.SYS), Intel PRO/100 (E100.SYS) und
  DEC Tulip (TULIP.SYS), VIA Rhine (RHINE.SYS), SMC EPIC/100 (EPIC.SYS)
  und DP83815 (DP83815.SYS) erledigt – Liste damit abgearbeitet (`docs/NETZWERK.md` „Weitere Netzkarten“).
- **Setup mit Hardware-Erkennung** (Wunsch des Nutzers, 13.12.2026,
  vor dem 5.x-Rückport; betrifft weder Win16 noch GUI): CONFIG.SYS ist
  mit 7.762 Byte fast an `CFG_MAX` (8.192). Reihenfolge (nach
  kritischer Prüfung, vom Nutzer so gewünscht):
  (1) erledigt (14.12.2026): `CFG_MAX` 16 KB (Meldung beim
  Überschreiten gab es schon), CONTROL (COUNTRY=) schnitt eine Datei
  über 8 KB beim Zurückschreiben ab – jetzt bis 60 KB, sonst unberührt;
  CONVERT und SETUP mit 16-KB-Puffer und Abbruch statt Abschneiden;
  QEMU (12,6 KB: alle Treiber, letzte Zeile gelesen; 22 KB: Meldung).
  (2) erledigt (14.12.2026, ohne `probe_*` – die fallen mit (3)):
  Eine Quelldatei für alle Treiber im Repository, daraus erzeugt
  build.sh `\DOS\CONFIG.TXT` (Treiberblöcke mit Schaltern als
  Nachschlagewerk) und `\DOS\SYSTEM\HW.LST` (Treiber, Klasse,
  Reihenfolge, Diskette, PCI-Kennungen, Vorgabeschalter) – wie
  `mkkbl.py`, damit nichts auseinanderläuft; `probe_*` fallen aus dem
  Code. (3) SETUP: Erklärungen der übrigen Schlüsselwörter (SESSION,
  FILES, SET, RUN= …) bleiben in der CONFIG.SYS (Wunsch des Nutzers),
  dazu nur die gefundenen Treiber samt Erklärung und Verweis auf
  CONFIG.TXT; erst PCI-Kennungen lesen (lädt nichts), dann ISA
  probeweise; ISA-Suche überspringbar (Taste), Protokoll des gerade
  probierten Treibers, nach Hänger diesen beim nächsten Lauf auslassen;
  `SETUP /HW` nach Kartentausch gleich mit – erledigt (14.12.2026,
  `docs/FUNKTIONEN.md` „Setup-Disketten“: Marken `REM @TREIBER x@` …
  `REM @ENDE@` in der CONFIG.SYS, Blöcke aus CONFIG.TXT, Protokoll
  `\DOS\SYSTEM\SETUPHW.LOG`; QEMU RTL8139/NE2000 ISA/Hänger-Protokoll,
  86Box n386). (4) erledigt (14.12.2026): Aktualisieren schreibt die
  vorhandene CONFIG.SYS um (eigene Zeilen und Schalter bleiben, alte
  Dateien ohne Marken werden umgestellt, CONFIG.BAK, CONFIG.NEW nur zum
  Vergleich), SYS nimmt CONFIG.TXT mit, Abbilder bleiben voll mit Marken;
  QEMU. Danach auf 5.x übernehmen (Merkliste dort).
- **PCMCIA** (Fahrplan Schritt 4, Freigabe des Nutzers 17.12.2026):
  `PCMCIA.SYS` (`drivers/pcmcia.c`, Diskette 5) für 82365SL/ExCA richtet
  ATA-, NE2000-, 3C589- (`3C509.SYS`) und APA-1460-Karten (`AIC6360.SYS`)
  als ISA-Geräte ein; seit 29.12.2026 trägt SETUP ihn selbst ein
  (`BASEDEV=` vor IDE.SYS). Seit 29.12.2026 in 86Box geprüft (PD6722, VG-469,
  PD6729 am PCI; `docs/TREIBER.md` „PCMCIA“, Aufbau `docs/TESTMASCHINEN.md`),
  CardBus (`/CB`) weiter ungeprüft.
- **USB** (vorgezogen aus 7.0, Wunsch des Nutzers, 11.12.2026):
  `UHCI.SYS` mit USB-Sticks als Wechselplatte (FAT oder exFAT) und
  exFAT schreibend erledigt (11.12.2026, QEMU + 86Box P3B-F,
  `docs/TREIBER.md`, `docs/DATEISYSTEME.md`); Hubs, Tastatur/Maus
  (HID), OHCI/EHCI erledigt für 6.7 (21.12.2026, USB-DDI 1.0: `USBD.SYS`
  + Host-Treiber + Klassentreiber `USBSTOR.SYS`/`USBHID.SYS`, IDC
  `DH_IDCREG`/`DH_ATTACHDD`, Nachlauf `DH_POLL`, `DH_KBDEVENT`; neue
  USB-Treiber nur über `include/usbddi.h`, `docs/USB.md`), USB-seriell
  `USBSER.SYS` (FTDI) als COM5–9 über die Seriell-DDI 1.0 (`DH_COMREG`,
  `include/comddi.h`, `kernel/comreg.c`, 23.12.2026), Drucker `USBPRINT.SYS`
  als LPT1–3 über die Drucker-DDI 1.0 (`DH_LPTREG`, `include/lptddi.h`,
  `kernel/lptreg.c`, 6.9, 28.12.2026; Netzwerkdrucker `LPR.EXE`,
  `docs/NETZWERK.md`); Split hinter
  USB-2.0-Hubs seit 6.9 (ungeprüft, kein Emulator hat einen); offen exFAT-Bezeichnung setzen und BMAP.
- **Dateisysteme**: Codepage je Sitzung erledigt (11.12.2026,
  `docs/DATEISYSTEME.md`), ext2/3/4 nur lesend und exFAT lesend als
  `EXT.IFS`/`EXFAT.IFS` erledigt (11.12.2026), ext2 schreibend
  (Stufe 0/1, 12.12.2026), Journal nachspielen (Stufe 2) und ext3
  schreibend (Stufe 3) und `UEXT.EXE` (CHKDSK, Stufe 1b) erledigt, FORMAT /FS:EXT2|EXT3
  erledigt (12.12.2026, leere 83h bekommt einen Buchstaben, FDISK
  „4. ext2“), offen ext4
  (`docs/EXT-SCHREIBEN.md`), NTFS als `.IFS`
  – `docs/DATEISYSTEME.md`; HPFS als Startlaufwerk für 6.6 (IFS-Module
  schreibbar und FX 2 – beides erledigt –, Bootblock als Micro-FSD, Rückport 5.x), NTFS als
  Startlaufwerk mit 7.0 – `docs/HPFS-NTFS.md` (Stufe 0–3 erledigt:
  Modul-Schnittstelle, `HPFS.IFS` liest und schreibt, `UHPFS.EXE`
  CHKDSK/FORMAT, Start von HPFS über `boot/hpfsboot.asm` + `boot_hpfs`
  in preload.c, SYS/FORMAT /S, `build/atdos-hpfs.img`; CONVERT FAT
  ↔ HPFS (`uhpfs_conv.c`, `uhpfs_tofat.c`) und SETUP mit Dateisystem-Liste wie NT (FAT/FAT32/HPFS/ext2/ext3, 17.12.2026);
  CONVERT FAT -> HPFS liest lange Namen aus `EA DATA. SF` direkt
  (10.12.2026); LBA in MBR, `hdboot` und HPFS-Bootblock hinter
  Zylinder 1023 erledigt (11.12.2026); Start von logischen Laufwerken
  (MBR folgt der EBR-Kette, FDISK aktiv per Buchstabe, SYS berichtigt
  Byte 28) erledigt (12.12.2026); offen Stufe 4; Idee 7.0: FAT als Modul aus dem
  Kernel, Abschnitt in `docs/HPFS-NTFS.md`);
  mehrsprachige Programme (`SET LANG=EN`, ab 6.7, `docs/MEHRSPRACHIG.md`:
  Stufe 1–7 erledigt 23.12.2026, GUI.EXE über `gui_*.po`, Kernel über `kernel_*.po`, Treiber/IFS über `drv_*.po`, CONFIG.SYS-Erklärungen in `nls/en/config.sys` und `nls/en/treiber.def`; neue deutsche Texte in `nls/en/*.po`
  nachtragen, Übersetzung nie länger als das Original),
  Leitlinien und Ideen in `docs/LEITLINIEN.md`.
- **6.8** (Entscheidungen des Nutzers, 24./25.12.2026): `WIN16.DLL` (erledigt
  25.12.2026) und `WIN32S.DLL` als Module bei Bedarf,
  Win32s und so viel wie möglich von Windows 95, Prüfstein Office 95 –
  `docs/FAHRPLAN.md` „6.8“.
- **7.x** (vier interne Etappen, veröffentlicht wird erst die fertige 7.0: `docs/FAHRPLAN.md` Schritt 6; mindestens ein 486, auch für den Compiler; KERNEL32/USER32/GDI32
  von uns, große DLLs aus Wine 12; Mindest-RAM nach Messung; Nutzer,
  24.12.2026): 32-Bit-Kernel, UEFI, Win32, `klock` ganz weg
  (`docs/BUILD-32.md`, `docs/LEITLINIEN.md`); Grafik und Subsysteme
  (USER/GDI in Ring 3 wie NT 3.51, neutraler Anzeigedienst, X11 statt
  Wayland, Win32 nicht Unterbau der anderen Subsysteme, Ziele QEMU/
  Proxmox und P3B-F mit Matrox Millennium; Nutzer, 19.12.2026):
  `docs/GRAFIK-7X.md`; Kernel-Anforderungen für gleichrangige
  Subsysteme (neutrale API, Copy-on-Write/fork, einheitliche Handles,
  Signale, POSIX-Dateisystem-Semantik; FAPI32 als hauseigene API
  gleichrangig neben Win32/POSIX, FAPI16 darauf; Werkzeuge als
  FAPI32-Programme, Startprüfung als natives `AUTOCHK.EXE`, CMD als
  FAPI32-Programm, Konsole `CONHOST` als neutraler Dienst):
  `docs/KERNEL-7X.md`.
  Dauervorgabe des Nutzers (22.12.2026): 7.x immer auch auf RAM und
  Prozessorlast optimieren – jedes Konzept nennt seine Kosten, Code wird
  gemessen (dort „RAM und Prozessorlast“).
- **5.x nicht vergessen** (Wunsch des Nutzers, 08.12.2026): 5.6 hat GUI,
  IPC und NE-Lader schon (Rückport aus 6.5). Sobald die GUI auf `main`
  fertig ist, folgt der nächste Rückport nach `5.x`: Zeichenschicht 6.6
  (auf dem 286 ohne I/O-Bitmap: IOPL 3 vorn im TSS der GUI), die
  Win16-API seit fa0d81a, die Office-Lücken, soweit sie ohne große LDT
  gehen, dazu EXEC_REPLACE. Merkliste in der CLAUDE.md von `5.x`
  („Beim nächsten Rückport mitnehmen“) – dort nachtragen, was auf `main`
  dazukommt (seit 21.12.2026 die Setup-CD: cdboot.asm ist 286-Code, boot_mufs 4 in preload.c/kernel.c, SETUP on_cd, mkiso.py; seit 09.12.2026 auch HPFS.IFS mit modfs.c/IFS_CLASS_DISK/DH_BLKWRITE, seit 12.12.2026 WINHELP.EXE (apps/hlpfile.c, apps/task_winhelp.c, WinHelp() in gui/misc.c, GnHelpReq/GetCharWidth/SetDIBitsToDevice, seit 14.12.2026 auch CreateDC/StartDoc/StartPage/EndPage/EndDoc/StretchDIBits in native.txt), seit 12.12.2026 IFS-Module als FX 2 (Lader drv_cload/drv_desc/drv_trim/drv_free, dcrt0 -DFX2), UHPFS.EXE (auch CONVERT FAT <-> HPFS) und mod_reprobe, Start von HPFS (hpfsboot.asm ist 286-Code, boot_hpfs in preload.c, SYS) und WD8003.SYS/3C503.SYS: 286-Code, auf
  `5.x` fehlt dafür `DH_PHYSMAP`; 3C509.SYS braucht nichts Neues, PCNETISA.SYS braucht `-2`-tauglichen Code wie die anderen). Code in `gui/` bleibt deshalb 286-Code (`-2`, auch
  `GXFLAGS`); Commits für GUI und Kernel getrennt halten, damit sie sich
  einzeln übernehmen lassen.

Was zu einer späteren Version gehört, nicht vorziehen, sondern nachfragen.

## Leitlinien

- Leitlinie DOS 6.0 (Entscheidung des Nutzers): ein **stabiles 16-Bit-OS**,
  das aus dem 386 herausholt, was geht – Paging (Schutz, virtueller Speicher),
  V86-Boxen für echte DOS-Programme, präemptives Multitasking. Stabilität vor
  Tempo der Entwicklung, daher OS/2-2.0-Art statt WfW-Art: kein 16-Bit-Kern
  als gemeinsame „System-VM“ über einem 32-Bit-VMM, sondern ein Kernel, in
  dem FAPI-Programme und DOS-Boxen gleichberechtigt, voneinander geschützt
  und präemptiv laufen. Für Programme bleibt alles 16 Bit (FAPI wie 5.0).
  **Kein 32-Bit-Umbau wie OS/2 2.0** (der hat die Rechner seiner Zeit
  überfordert): Kernel bleibt 16 Bit und schlank; 386-Strukturen
  (Seitentabellen, 32-Bit-TSS/Gates) sind nur Daten, 32-Bit-Code nur dort,
  wo die CPU ihn erzwingt (Eintritt/Austritt V86, Interrupts aus V86 über
  32-Bit-Gates) – als kleine, abgegrenzte Stücke. Zielhardware: läuft gut
  auf einem 386SX mit 2 MB. Flache 32-Bit-Programme erst mit 7.0
  (Ausnahme seit 24.12.2026: Win32s/Win32c in 6.8, nur Ring 3).
  Vorarbeit in 5.0 erledigt: Kernel-Code und -Daten in getrennten Segmenten
  (wie der 16-Bit-Kernel von OS/2 1.x); weitere Tabellen, Stacks und Puffer
  können später in eigene Segmente (`kseg_alloc`).
- Hardware-Referenz 86Box (Quellcode, GPL v2): lesen, um Register und
  Verhalten zu verstehen, nie Code übernehmen (Lizenz offen). Datenblätter
  bleiben erste Quelle; der Emulator ist nachsichtiger als echte Hardware.
  Interessant für 5.0: NCR 5380/53C400 (Trantor T130B,
  Rancho RT1000B, Longshine LCS-6821N), AHA-1520A/AIC-6360 (PIO).
  Adaptec 154x und BusLogic laufen in 86Box über denselben Code (`scsi_x54x.c`).


## Lehren (Kurzfassung, Einzelheiten in den Dokumenten)

- QEMU prüft Segmentgrenzen nicht, lässt auch Zugriffe über den Selektor 0
  (NULL-Zeiger) durch und ist bei Hardware nachsichtig –
  Abstürze oft nur in 86Box; in QEMU eine Grenzprüfung (LSL) einbauen,
  sie zeigt die Stelle. QEMU 8.2 springt in 16 Bit über 64 KB falsch
  (wrapcheck). SeaVGABIOS ist kein Maßstab. Emulatoren bilden
  Debug-Register oft nicht nach. „Hänger“ in 86Box erst mit Zeitstempeln
  messen – oft nur langsam.
- Fremde Binärdateien (MS-Programme) nie zerlegen: Ursachen über Spur
  (GUITRACE, Port E9h, F11), eigene Rückgabewerte, gdb-Datenhaltepunkt
  (`watch *(unsigned short*)linear`). FreeDOS- und MS-DOS-4.0-Quellen
  zuerst nachsehen; Programme der Zeit prüfen genaue Werte.
- NASM: in Makros ist `%4` ein Parameter, kein Modulo (`& 3`);
  32-Bit-Adressen mit Fixup (`[ebx*4+tab]`) setzt wlink falsch –
  Tabellenadresse 16 Bit in ein Register (`docs/KERNEL.md`).
- Watcom: `p.x >>= 1` auf einem 32-Bit-Feld einer `static __far`-Struktur
  verliert beim zweiten Befehl das ES-Präfix und verändert DS (gui/mmsystem.c,
  30.12.2026) – über eine lokale Variable schieben;
- Watcom: `switch` im Startcode (ITEXT) wird eine Sprungtabelle relativ
  zu ITEXT statt CGROUPI (PTEXT davor) – if-Kette, build.sh prüft
  (pnp.c, `docs/INIT-SEGMENT.md`); `"\x94\xE1e"` – Escape vor Hex-Buchstaben mit `" "` trennen;
  `f() | (f() << 8)` hat keine feste Reihenfolge; unsigned long ->
  unsigned kürzt ohne Warnung; Konstanten über 32.767 mit `U`, Größen mit
  NTASK als `unsigned long`; `2 * n` mit n = 8000h ist 0;
  `(unsigned)(0x10000UL - 0)` ist 0; `__far` gilt je Zeiger einzeln;
  lokaler `__far`-Zeiger = `MK_FP(Konstante, 0)` in einer großen Funktion kann ohne
  Segment bleiben (swap.c `next_p`: `*(… __far *)MK_FP(…)` direkt);
  `c ? ks_1 : ks_2` mit `__based` liest aus DS (auf `__far` casten);
  Eingänge aus LTEXT als `extern char x[]`.
- Treiber: SS ≠ DS – keine Adressen lokaler Variablen weitergeben, W112
  „Pointer truncated“ ernst nehmen. Wer aus einer Interruptroutine
  Kernel-C ruft, sichert FS/GS. Alles, was vor dem Warten auf eine Sperre
  in globalen Variablen liegt, vorher sichern (`fapi_dx`). Im Startpfad
  (kmain) keine großen Puffer auf den Stapel. LGDT/LIDT im 16-Bit-Code
  brauchen 66h.
- Programme: DosRead liest nur ins eigene DS; DosWrite höchstens 7FFFh
  Byte. Win16-CB_*/LB_* sind WM_USER + n. `task_run` nur aus der
  Hauptschleife der GUI. Jede Prüfausgabe in GUI.EXE kann DGROUP wachsen
  lassen – Abstürze sehen dann aus wie Folgen der Änderung.
- Testen: vor jedem QEMU-/86Box-Lauf alte Instanzen beenden
  (`pkill -9 -f qemu-system`, `pgrep -af 86Box`); QEMU vor dem Lesen von
  GUI.LOG mit Strg+Alt+Entf beenden; nach hartem Ende fragt das Abbild
  erst CHKDSK (J/N); QEMU-sendkey nutzt US-Namen (`y`/`z`); in
  Stapeldateien `%%20`; in CMD ist `<` Umleitung; Python-Dateien mit
  Latin-1 erst kodieren, dann öffnen; NASM nimmt `\` am Kommentarende
  als Fortsetzung.

## Wo steht was

| Dokument | Inhalt |
|---|---|
| `docs/FUNKTIONEN.md` | Technische Gesamtliste (früher im README): Was läuft, Programmformat, FAPI-Tabelle, Treiber, Bauen, Start von Platte |
| `docs/VERSIONEN.md` | Freigaben 5.x–6.6, Meilensteine, Plan 6.0, Setup-Disketten |
| `docs/KERNEL.md` | Codesegmente, Zeitscheibe/präemptiv, Panik/PROCFS, RUN=, F8, 287, Programme als 386-Code |
| `docs/SPEICHER.md` | Paging, Speicher bis 4 GB, Auslagerung, Programmbereich, 2-MB-Sparen, `SWAPPINESS=` (6.9) |
| `docs/SPEICHERKARTE.md` | Speicherkarte physisch/linear |
| `docs/BIGLOCK.md` | Sperren, Kontext je Task, Phase 6, Lock-Abbau |
| `docs/FAPI-IPC.md` | IPC wie OS/2, Threads, mehr Tasks |
| `docs/INIT-SEGMENT.md` | Startcode freigeben |
| `docs/NOTSTART.md` | F5, BASEDEV=, INT-13h-Rückfall |
| `docs/DATEISYSTEME.md` | FAT32, CONVERT, Cache, CHKDSK/FORMAT, lange Namen, Joliet, Unicode, Codepages |
| `docs/HPFS-NTFS.md` | HPFS/JFS/NTFS als Startlaufwerk: Bootblock, Module, Lizenzen, Stufen |
| `docs/EXFAT-BOOT.md` | exFAT als Startlaufwerk (Konzept), Bauschalter `EXFAT_RW`, Patentlaufzeiten, Rechte auf exFAT (Idee 7.x) |
| `docs/EXT-SCHREIBEN.md` | ext2/3/4 schreibend in `EXT.IFS`: Stufe 0–3 und `UEXT.EXE` (CHKDSK) umgesetzt, Journal, Zeitzone, Links (6.8, 27.12.2026: folgen, anlegen, `FAPI_LINK`; ein Link auf ein Verzeichnis meldet nie 10h), Stufen |
| `docs/LOOP-DBLSPACE.md` | Loop-Laufwerke, DoubleSpace/DriveSpace, PACKDISK |
| `docs/DDI.md` | Treiberschnittstellen je Klasse (Grafik-DDI `DISPLAY$`, Platte, Netz, Druck-DDI `*.PDR`, IFS-DDI 1.0): Regeln, Grundsatz „in 6.x festzurren“, Stand, Reihenfolge |
| `docs/TREIBERKERN.md` | Kartenkerne für 5.x, 6.x und 7.x gemeinsam (Umbau freigegeben 27.12.2026): Kern `drivers/chip/`, Hülle je Linie, `hw.h`, Schnitt für Netz und SCSI, Stufen und Stand |
| `docs/TREIBER.md` | VGA/VESA, Maus, IDE, SCSI, AHCI, VirtIO, Ton, Busdienste, APM/ACPI, DEVLOAD |
| `docs/VMWARE.md` | AT-DOS in VMware Fusion: Einstellungen der VM, Einrichten, freie Maus (6.10, `chip/vmmouse.h`), Werkzeuge (6.10, `VMTOOLS.SYS`/`VMTOOLS.EXE`, `chip/vmrpc.h`: Uhr, Ausschalten, Zwischenablage, Auflösung, IP-Adresse und Name beim Wirt; Prüfung mit nachgebauter Gegenstelle `tests/vmware/`), was fehlt |
| `docs/USB.md` | USB 6.7: USB-DDI 1.1 (USBD, UHCI/OHCI/EHCI, XHCI seit 6.10, USBSTOR, USBHID, USBSER, USBPRINT), IDC zwischen Treibern, Grenzen, Prüfung |
| `docs/WERKZEUGE.md` | CMD („CMD wie NT und 4DOS“, 6.9: Blöcke, `CALL :Marke`, `2>`, Verlauf; Prüfung `tests/durchsicht/cmd/stapel.sh`), EDIT, FM, DISKMAN, DEVMGR (Geräte-Manager), CFGEDIT (CONFIG.SYS im Fenster), Packprogramme, Textwerkzeuge, BACKUP, AT, MEM, Stub |
| `docs/CMD-FREECOM.md` | Befehle aus FreeCOM |
| `docs/NETZWERK.md` | TCP/IP, IPv6, Firewall, WGET/FTP, TLS, SSH, SMB, Domäne |
| `docs/DOSBOX.md` | V86, DPMI, XMS/EMS, virtuelle VGA/SB/MPU/AWE, Maus, Spiele, MS-DOS-Abbilder, PIF-Dateien/PIFEDIT und `BOXINI=` (Schlüssel der DOSBOX.INI je Start, 6.8) |
| `docs/DOSKERN.md` | eigener Box-Kern ATDOSCM.SYS, Windows 3.1 Weg B |
| `docs/SSH-SERVER.md` | SSH-Server `SSHD` (6.9, nur 6.x): SFTP, Kommandozeile, Anmeldung über eigene Liste, Schlüsseldatei oder Domäne, Bremse, Aufbau, Prüfung |
| `docs/NETBIOS-BOX.md` | Mailslots, `NET SEND`, `POPUP.EXE` (6.9, 29.12.2026: Abschnitt 14, NCB-Befehl 5Ah in `include/nbmail.h`, Dienstteil `apps/nbmsg.h`, Gegenstelle `tests/netbios/nachr.py`); NetBIOS (INT 5Ch) in der DOS-Box über NBT: Wege, Dienst + Box-Modul, Stufen N2a–N2e (Weg A freigegeben 21.12.2026, N2a `VNETBIOS.SYS` und N2b Kernelbrücke `FAPI_NBQ` + Dienst `NETBIOS.EXE` (Namensdienst) N2c Datagramme und N2d Sitzungen + POST umgesetzt, N2e Win16 `NetBIOSCall` über `gui/netbios.c` und das gemeinsame Segment `include/nbw.h`; `NetBios*` für FAPI/OS/2 über den Kern `include/nbwcli.h`/`nbapi.h`, `apps/nbapi.c`, NETAPI.DLL) |
| `docs/BOX-BIOS.md` | BIOSCMP, CheckIt, BIOS-Liste |
| `docs/VDD.md` | Box-Module |
| `docs/REELMAGIC.md` | ReelMagic (MPEG-Karte) in der DOS-Box, Zusatzpaket `rmagic/` (6.8, 27.12.2026): FMPDRV, `VRMAGIC.SYS`, RMAGIC.EXE, 32-Bit-Dekoder ohne Gleitkomma, Mischbild `VW_OVER`/`VW_GFX`, Prüfung |
| `docs/WIN31-GRAFIK.md` | Grafiktreiber für Windows 3.1 |
| `docs/GUI-WIN16.md` | NE-Lader, GUI.EXE, Win16, Office, Drucken, WinG |
| `docs/GUI-NATIV.md` | eigene GUI-Programme, Zeichenschicht, Tempo |
| `docs/WIN16-TEST.md` | Testreihe Win16-API: Abdeckung, Vergleich mit Windows 3.1, Prüfsteine, Lücken bis zur 6.8 (R_GAP, 27.12.2026: Schriftdaten in `gui/g16y.c`, sonst `gui/u16y.c`) |
| `docs/MULTIMEDIA.md` | Multimedia 6.6/5.6: Klang der Systemsteuerung, Systemklänge, Aufnahme, CD-Audio, AVI; 6.8: MIDI-Eingang, MIDI-Mapper (`CTLMIDI`, `MIDIMAP.INI`), Klangbank der AWE (`CTLAWE`, `apps/awebank.c`), Dekoder `gui/vdec.c` (auch über IC*), MCIWnd; 6.9: Lautstärken in `MIXER.INI` (`include/mixini.h`) – Stufen und Stand |
| `docs/CODEC.md` | 6.9 (30.12.2026): MP3-Dekoder als flacher 32-Bit-Block `MP3.COD` für `PLAY`; Schnittstelle `codec/codec.h` (6.x und 7.x), Lader `apps/codblk.c`, Bau `codec/build.sh`, Wahl des Dekoders, Messwerte, Prüfung `tests/codec/`; Codec-Dienst: Dateileser `*.RDR` (`codec/reader.h`, `codec/rd/`), Programmseite `apps/medlib.c` (seit 6.10, `docs/MEDIEN.md`), Anmeldung `CODECS.INI` = Registry `Control\MediaCodecs`, `CODECS.EXE`; PCM (8–32 Bit, Gleitkomma, beide Bytefolgen) und ADPCM `codec/wave/` (`WAVE.COD`), AIFF/ASF im Dateileser, Mischen auf Stereo und Halbieren der Rate `codec/pcmout.h`, ACM für Win16 `MSACM.DLL` (`gui/acm.c`, Exporte `gui/msacm.txt`, Prüfprogramm ACMTEST); verdichteter Ton unter waveOut, MCI, sndPlaySound und AVI `gui/mmdec.c` + `WAVEDEC.DLL` (Prüfprogramm WAVETEST), Fenster `CTLCODEC.EXE`, Liste ändern `apps/codedit.c` |
| `docs/CODEC-AV.md` | 6.9 (30.12.2026): libavcodec (FFmpeg 8.0, LGPL-2.1+) als fertiger Block `codec/av/AV.COD` (AAC-LC, ALAC, FLAC, Vorbis, Opus, WMA 1/2, seit 6.10 AC-3) auf Diskette 8, neu bauen mit `codec/av/build-av.sh` (nach jeder Änderung in `codec/av/` oder an `codec.h`), Größe, Speicher, Rechenzeit, Lizenz, AAC-Patente |
| `docs/MEDIEN.md` | 6.10 (31.12.2026): Video und Medien-Bibliothek: Bilddekoder (`CX_V*` in `codec/codec.h`), Spuren und Zeiten (`codec/reader.h` 1.1), `MPEG.RDR`, `MPEG1.COD`, `AVI.RDR`, `MSMPEG4.COD` (DivX 3), `OLDVID.COD` (Cinepak, Video 1, RLE), MIDI und Audio-CD über `struct md_ext`, Timecode, bildgenaues Springen, Bibliothek `apps/medlib.h` (Threads, Uhr, mehrere Filme), Bild in der Oberfläche `gui/gvideo.c`/`apps/guivid.c` (`GuiVideo…`), Medienplayer `apps/task_player.c` (ersetzt `MEDIA.EXE`), Vorschaubilder im Datei-Manager (`THUMB.EXE`, `include/thumb.h`), Stand, Prüfung `tests/codec/video.sh`, `medtest.c` |
| `docs/CODEC-AVV.md` | 6.10 (31.12.2026): Bild- und Tondekoder (`vidblk.c`, `sndblk.c`) aus libavcodec als Module `codec/avv/AV*.COD` (nur Setup-CD, `\DISK9`), Liste `codec/avv/module.txt`, neu bauen mit `codec/avv/build-avv.sh` (nach jeder Änderung in `codec/avv/`, `avlibc.c`, `vidmmx.asm`, `codec.h`), Dateileser `MP4.RDR`/`MKV.RDR`/`FLV`/`TS`/`ASF`/`OGV`/`RM`/`MXF`/`APEMPC`, Patente: H.264/HEVC/VC-1/VVC/HE-AAC nur mit `AVPAT=1 ./build.sh`, nie ins Repository oder Release; Prüfung, Grenzen |
| `docs/CODEC-BAUEN.md` | 6.10 (31.12.2026): Anleitung, aus einem FFmpeg-Dekoder ein eigenes Codec-Modul zu bauen (Liste über `LISTE=`, `build-avv.sh`), unter Linux zu prüfen und mit `CODECS /ADD` anzumelden; Beispiel Snow, Lizenz, Patente |
| `docs/WINHELP.md` | Hilfe WINHELP.EXE: HLP-Format, Anbindung über WinHelp()/GnHelpReq, Stufen, Stand; eigene Hilfe (6.8, 26.12.2026): Texte `hlp/de`, `hlp/en` (Thema je Programm der Oberfläche in beiden, bei neuen Tasten/Menüs nachziehen), `tools/mkhlp.py`, `include/athelp.h` |
| `docs/REGISTRY.md` | Registry-Dienst |
| `docs/REGEDIT.md` | REGEDIT.EXE: Kommandozeile, Textmodus, Fenster (6.x und 5.x umgesetzt 15.12.2026) |
| `docs/SYSTEM-DATEN.md` | System und Daten trennen, Systemverzeichnisse (`\DOS` = WINDIR, `\DOS\COMMAND` Textprogramme, `\DOS\SYSTEM`, 7.0 `SYSTEM32`) |
| `docs/FAHRPLAN.md` | Reihenfolge der Arbeiten bis 7.0, Abschluss 6.7/5.7, Trennung von Kernel und Subsystemen 6.7/6.8, Versuch 6.99 (GUI/Win16 getrennt, in 6.9 aufgegangen), Versionsschema 7.x–9.x (15./17./22.12.2026) |
| `docs/OPTIMIERUNG.md` | Optimierungsliste Schritt 2: Auslagerung, Rechenzeit Win16, Kernel-Segment 1, Gleitkomma |
| `docs/BOXCODE-BEDARF.md` | DOS-Box-Code (KTEXT3) nur bei Bedarf im Speicher, seit 27.12.2026 als eigene Datei `BOXCODE.BIN` (Abschnitt 11): `kernel/boxcode.c`, Weichen, `tools/k3check.py`, `BOXCODE=RESIDENT` (umgesetzt 21.12.2026; Abschnitt 10: große Felder der Box in eigener Seite `BOXDAT` statt DGROUP, 25.12.2026) |
| `docs/LEITLINIEN.md` | Leitlinien, Ideen, alter Fahrplan nach 6.0, Zeitlinie |
| `docs/TESTMASCHINEN.md` | 86Box-Maschinen und -Bau, Testplan |
| `docs/SWAP-5X.md` | Auslagerung auf dem 286 |
| `docs/BUILD-32.md` | Werkzeuge für 7.0 |
| `docs/OS2-1X.md` | OS/2-1.x-Schicht (Stufe 1–4 umgesetzt 21.12.2026, nur `main`): DOSCALLS/VIOCALLS/KBDCALLS/MOUCALLS über FAPI für OS/2-1.x- und Family-API-Programme, FamilyAPI von osFree als Vorlage, Stufen |
| `docs/GRAFIK-7X.md` | 7.x: Subsysteme wie NT, Grafik ohne Kernel-GUI, Anzeigedienst, X11, Zielplattformen, Anregungen aus Impossible OS/SDK (Look aus WinUI 3, Compositor), Grafiktreiber entscheidet über direktes Zeichnen oder Bild im RAM (25.12.2026), Vorschlag Oberfläche nach Art der Workplace Shell mit modernem Aussehen, auch für Win32-Programme (Abschnitt 9, 26.12.2026) |
| `docs/KERNEL-7X.md` | 7.x: Anforderungen an den Kernel (neutrale API, fork/Copy-on-Write, Handles, Signale, POSIX-Dateisystem), was Wine vom Kernel braucht (Haiku-Portierung und Wine 12.0-rc3 geprüft, 24.12.2026), Dauervorgabe RAM und Prozessorlast mit teuren Stellen und Vorbildern aus Linux und NT, API-Schichten (FAPI32/FAPI16, Win32/WOW, POSIX, Box), Laufwerksbuchstaben als feste Systemtabelle, Einhängen im Baum (auch NFS/SMB), POSIX und MultiUser, Rechte im Dateisystem (23.12.2026), Reihenfolge der Treiber (24.12.2026), Anregungen aus Impossible OS (Aufrufnummern, Objekt-Namensraum, Übergabeblock, A/B-Start, HAL), Ideen aus Haiku (Vorrang für Ton, Speicherstufen, Suchdienst; 25.12.2026) |
| `docs/KERNEL7-START.md` | 7.x: erster Startversuch (`kernel7/`, seit 01.01.2027 auf `main`, begonnen 26.12.2026): BIOS-Lader, UEFI-Lader (`kernel7/efi/`), Übergabeblock, HAL-Schnitt, Threads und Scheduler, Prozesse in Ring 3, Seiten-Cache, IDE, VirtIO und AHCI (`kernel7/drivers/`, PCI-Suche, Treiber ohne Gerät werden frei), FAT lesend und schreibend (sichere Reihenfolge, verzögertes Sichern), Tastatur, FAPI32 (`kernel7/fapi/`) mit CMD, EDIT, LESS, MEM und Werkzeugen aus den Quellen in `apps/`, CONFIG.SYS und AUTOEXEC.CMD beim Start (F5/F8), CHKDSK und AUTOCHK (`kernel7/chk/`, ein Prüfkern, ganze Laufwerke über `NKF_VOLUME`), Sitzungen mit Konsolendienst `CONHOST` (START, Alt+Esc), TASKMAN/KILL/PS/TOP (Strg+Umschalt+Esc, `NK_PROC_OPEN`), FORMAT (`kernel7/fmt/`), LABEL und SYS (startet danach allein von der neuen Platte), Disketten (`kernel7/drivers/floppy.c`), CDs an IDE/SATA/VirtIO mit ISO 9660 und Setup-CD für BIOS und UEFI (`atdos7-cd.iso`), FDISK und SETUP (`kernel7/setup/`, richtet eine leere Platte ein; Partitionen ohne Neustart neu einlesen), Netz (`kernel7/net/`, IPv4 mit TCP, `DHCP.EXE`, VirtIO, RTL8139, PRO/100; Kartenkerne für alle Linien in `drivers/chip/`), Netzlaufwerke (`kernel7/ufs.c`: Laufwerk, das ein Programm in Ring 3 bedient; `NET USE` mit SMBCLI/NET aus `apps/`, Prüfung `kernel7/smbtest.py`), SCSI-Controller (`kernel7/drivers/scsihost.c`: BusLogic, AHA-154x, NCR 53C8xx, AIC-7xxx), USB (`kernel7/drivers/usb.c`, UHCI/OHCI/EHCI/xHCI, Tastatur, Sticks auch als Startplatte, Prüfung `kernel7/usbtest.py`; Kartenkerne und Mausbeschreibungen in `drivers/chip/`, gemeinsam mit 6.9), NVMe (`kernel7/drivers/nvme.c`), IDE mit DMA (`drivers/idepci.c`) und über 128 GB, GPT lesen (Prüfung `kernel7/bigtest.py`), Grafik mit Anzeigedienst in Ring 3 (`kernel7/display/`, Matrox, S3 Trio32 bis Trio3D/2X, Cirrus GD5430 bis GD5480, Standard-VGA und VirtIO, `GUI`, Fenster-Protokoll `kernel7/include/display.h`, Prüfung `kernel7/guitest.py`), Aussehen NT 3.51 oder AT-DOS (`kernel7/include/look.h`), Datei-Manager von Microsoft (MIT, `kernel7/winfile/`, Herkunft dort in `README.md`) und Editor (`kernel7/prog/notepad.c`, Zwischenablage im Dienst, Prüfung `kernel7/filetest.py`), Fenster für Programme der FAPI32 mit den Aufrufen der 6.x (`kernel7/gui/`, `apps/atgui.h`, Texte und Dialoge über `kernel7/mkres.py`), Programm-Manager (`kernel7/prog/progman.c`, Menüs und Dialoge für Programme mit Fenster in `kernel7/prog/ui.c`, Tastenkombinationen, Gruppen aus Windows 3.x `kernel7/prog/grpfile.c`, Prüfungen `kernel7/pmtest.py`, `grptest.py`), Rechner, Solitär, Zeichentabelle, Kalender und Task-Manager aus `apps/` (`WINAPPS` in `kernel7/build.sh`, `-DGUI_ANSI`; in Dateiaufbauten `unsigned short` statt `WORD`, Prüfung `kernel7/apptest.py`), Write und Terminal mit Schriften in jeder Größe (`kernel7/gui/font.c`), seriellen Anschlüssen (`kernel7/drivers/serial.c`), Named Pipes, SSH und Telnet (Prüfung `kernel7/termtest.py`), Systemsteuerung und Bildschirmschoner (Einstellungen für alle über `DM_SET`, `kernel7/display/setup.c`, Prüfung `kernel7/ctltest.py`), Drucken (Seitendatei `kernel7/include/page.h`, gerastert wird erst in PRINT, `kernel7/print/`, Anschlüsse sind Namen, Prüfung `kernel7/printtest.py`), Hilfe mit den Texten der 6.x (`@nur 7` in `hlp/`, `kernel7/gui/help*.c`, Prüfung `kernel7/helptest.py`), Klang (Mischer `kernel7/sound.c`, Kerne `sb.h`, `ac97.h`, `es137x.h`, `hda.h`, Prüfungen `kernel7/soundtest.py`, `soundui.py`), Aufnahme und MIDI-Eingang (`SOUNDREC`, `kernel7/prog/rec.c`, Prüfungen `kernel7/rectest.py`, `recui.py` mit PulseAudio), Medien-Bibliothek und Medienplayer der 6.10 mit denselben Dekodern (`kernel7/fapi/media.c`, Filme im Fenster über geteilten Speicher `NKP_SHARE` und `DM_VIDEO`, `kernel7/gui/video.c`, Prüfung `kernel7/playertest.py`; Änderungen an `apps/medlib.c` und `codec/rd/` gelten für beide, Prüfung `kernel7/medlibtest.py`; verdichteter Ton in MCI, Systemklängen und AVI über `SNDDEC.EXE`, `kernel7/gui/snddec.c`, Prüfung `deksnd.py`; Vorschaubilder im Datei-Manager `kernel7/winfile/wfprev.c`, Prüfung `thumbtest.py`), Audio-CDs und Medienwiedergabe (`kernel7/cdaudio.c`, MCI in `kernel7/gui/mci.c`, Prüfung `kernel7/mediatest.py`), HPFS, ext2/3/4, exFAT und NTFS (exFAT nur lesend, ext4 schreibend `kernel7/ext4.h`, Prüfkern `kernel7/chk/ext4.h`, Prüfung `ext4test.py`; `kernel7/hpfs.c`, `ext.c`, `exfat.c`, `ntfs.c` mit `ntfsw.h` zum Schreiben und `tools/ntfsck.py` als Prüfer, Erkennung und Freigabe `fs.c`, CHKDSK/AUTOCHK/FORMAT aus `apps/task_uhpfs.c` und `task_uext.c` über `kernel7/chk/`, CONVERT zwischen allen `kernel7/conv/` (dieselben Dateisysteme mit `-DCONVERT`, Marke im Bootsektor `conv/marke.h`, `boot/convboot.asm`, Prüfungen `convtest.py`, `convboot.py`), NTFS mit eigenem Prüfkern `kernel7/chk/ntfs.c` und `kernel7/fmt/mkntfs.c`, Start auch von HPFS, NTFS (`boot/ntfsboot.asm`), ext2 und ext3, unter UEFI mit EFI-Partition, Prüfungen `kernel7/fstest.py`, `fsread.py`, `ntfstest.py`, `chkfstest.py`, `chkntfs.py`, `fmtntfs.py`, `fsboot.py`), Diagnose mit Geräten und Treibern (Verzeichnis `kernel7/dev.c`, neue Treiber melden sich mit `dev_use`, Prüfung `kernel7/devtest.py`), Festplatten-Manager, CONFIG.SYS-Editor, Paintbrush, Kartei, Minesweeper und Reversi (die vier letzten aus `osfree/` über `kernel7/osfree/`, Prüfungen `kernel7/diskmantest.py`, `osftest.py`) (in `apps/` Fehler mit `FAPI_FAILED` prüfen, in Segmenten `unsigned short` statt `unsigned`; native API `kernel7/include/nkapi.h`, noch nicht festgeschrieben), Bauen und Prüfen, Kosten, nächste Schritte |
| `docs/FAPI16-7X.md` | 7.x: 16-Bit-Programme der 5.x und 6.x unverändert starten (`kernel7/fapi16/`, 31.12.2026): Wirt `FAPI16.EXE` bzw. `FAPI16W.EXE` in Ring 3, Grenzen, Kosten, Prüfung `kernel7/fapi16test.py`; neue Funktion in `gui/native.txt` braucht eine Zeile in `kernel7/fapi16/gui.c`. Was der 7.x gegenüber der 6.9 fehlt, steht gesammelt in `docs/KERNEL7-START.md` |
| `docs/BOX-7X.md` | 7.x: DOS-Box (`kernel7/box/`, `NK_VCPU`, 30.12.2026): `DOSBOX.EXE` in Ring 3 mit `ATDOSCM.SYS` und `kernel/dem.c` der 6.x (Änderungen dort gelten für beide, ebenso `drivers/vems.c`, `vmouse.c`, `vcom.c`, `vsb.c` und `include/vdd.h` mit `VDD_FLAT`), Stufe 1 Textprogramme, Stufe 2 XMS, EMS, Maus, Anschlüsse, PIF, Stufe 3 VGA-Grafik, Ton und DPMI (`box/dpmi.c`, `dosx.c`; DOOM läuft); Lücken, Kosten, Prüfung `kernel7/boxtest.py` |
| `docs/ZWEI-PROZESSE.md` | Win16-Programme in eigenem Prozess `W16PROC.EXE` (6.9, 29.12.2026, Vorgabe aus): Haken je Programm (`Separate-Process` in der Registry) oder `SET WIN16PROC=1`, `gui/split.c`, Übergang in `kernel/w16proc.c`, Messwerte, Grenzen |
| `docs/SUBSYSTEME-6X.md` | 6.x im Vergleich mit dem 7.x-Subsystemmodell: was schon passt (FAPI, OS/2-1.x-Schicht, Box/DEM, GUI nicht im Kernel), wo es abweicht (native API nur als Namen ohne eigenes Gate, Win16+GUI ein Prozess), kleine Schritte für 6.x (21.12.2026) |
| `docs/FAPI32S.md` | FAPI32-Programme der 7.x (ELF) auf der 6.10: Wirte `FAPI32S.EXE` (Text) und `FAPI32W.EXE` (Fenster; Anzeigedienst `apps/f32dsp.c`, `f32disp.h`), beide aus `apps/task_fapi32s.c` mit `f32thk.asm`, `f32.h`; nachgebildete Kernelaufrufe der 7.x, was abgelehnt wird, Messwerte, was in der 7.x dafür festgeschrieben ist; Prüfprogramm `tests/fapi32s/f32test.c` |
| `docs/WIN32S.md` | Win32s für 6.8: Konzept, Stufen W0–W4, Prüfsteine; W1 (PE-Lader, KERNEL32, SEH, TLS) fertig 25.12.2026: `WIN32S.DLL` (`gui/w32*.c`), `KERNEL32.DLL` (`win32/`), Prüfprogramm `tests/win32/w32ktest.c` mit Sollwerten aus Wine; W2 (USER32, GDI32, ADVAPI32, SHELL32, COMDLG32) fertig 25.12.2026, FreeCell spielbar, `tests/win32/w32utest.c`; W3 (CRTDLL, COMCTL32, WINMM, DDEML, Universal Thunk) fertig 25.12.2026, WinImage und SPlot laufen; W4 (OLE32, OLEAUT32, OLEDLG über das eingebaute OLE 2) fertig 25.12.2026, TechGraf läuft, `tests/win32/w32otest.c`; WSOCK32, VERSION und PropertySheet 26.12.2026, NCSA Mosaic lädt Webseiten, `tests/win32/w32ntest.c`; RICHED32 (RTF-Textfeld) 26.12.2026, `tests/win32/w32rtest.c`; Listen, Bäume, Karteireiter, Spaltenkopf in COMCTL32 26.12.2026, `tests/win32/w32ltest.c`; DIALOGEX/MENUEX, Assistenten, HOSTS und 127.0.0.1 26.12.2026; Konzept für Windows-95-Programme (Threads, lange Namen, Windows-Version, gemessen an 66 Programmen, Stufen C1–C5) 26.12.2026, davon C1 und C2 fertig 26.12.2026: `W32GDI.DLL` (`win32/gdi/`), lange Namen, Windows-Version je Programm, WinZip 6.3 läuft, `tests/win32/w32atest.c`, `w32gtest.c`; C3 (Threads, `gui/w32thr.c`, `win32/k32thr.c`, Kernel `SEG_W32TICK`, `SET W32TICK=0`; Version nach dem Kopf der EXE) fertig 26.12.2026, `tests/win32/w32ttest.c`; C4 (Ordnerwahl als Baum `win32/gdi/gdibrows.c`, Pfade und Kurven `gdipath.c`, EMF mit echten Sätzen `gdiwmf.c`, Aufzeichner `gx_path` in `gui/g16x.c`, elf fremde Programme bedient, `GetClientRect`/`SendMessage` wieder schnell) fertig 26.12.2026; Nachtest in 86Box und eigene `WING32.DLL` (`win32/wing/`) 26.12.2026, danach in 6.8 nur noch Fehlerbehebungen, C5 nicht in 6.8 |
| `docs/NATIVE-API-6X.md` | Native API für 6.x: neutrale Teilmenge der FAPI (Klassen N/D/H/V), Header `include/natapi.h` ohne Kernelcode, Prüfung `tools/nkcheck.py`; N0–N4 umgesetzt 21.12.2026 (OS/2-Schicht, DEM, Win16 bytegleich umgestellt), N5 Regel, N6 offen; Kosten, Nutzen für 7.x |
| `docs/MEHRSPRACHIG.md` | Mehrsprachige Programme (6.7): `LANG=`, Texte in `nls/en/*.po`, `tools/nls.py`, Einsetzen beim Laden (`kernel/nls.c`), Regeln, Stufen |
| `docs/FAPI-REFERENZ.md` | Referenz aller öffentlichen FAPI-Aufrufe für Programmierer: C-Aufruf, Ergebnis, Fehler, Beispiele (im SDK `dok\fapi.txt`, geprüft von `tools/refcheck.py`, `tests/sdk/reftest.c`) |
| `docs/GUI-REFERENZ.md` | Referenz aller Funktionen für Programme der Oberfläche (`apps/atgui.h`, im SDK `dok\gui.txt`, geprüft von `tools/refcheck.py`, `tests/sdk/guitest.c`) – neue `Gui...`-Funktion dort eintragen oder in `atgui.h` mit `@INTERN` kennzeichnen |
| `docs/TREIBER-HANDBUCH.md` | Handbuch für Treiber und Module (DDK, im Archiv `ddk\treiber.txt`): Regeln, Zusammenhänge, alle `DRV_*`, `DH_*` und Aufträge je Klasse; geprüft von `tools/refcheck.py`, `tests/sdk/drvtest.c` – neue Nummer dort eintragen, sonst bricht der Bau ab |
| `docs/SDK-DDK.md` | SDK, DDK und Programmierdoku für 6.7 (Konzept 22.12.2026; Aufräumliste und Paket umgesetzt 23.12.2026, Referenzen und Treiberhandbuch ebenso; in 86Box auf 386 und 286 und unter Wine geprüft 24.12.2026, offen S5 Auslieferung): Bestand, Probe außerhalb des Quellbaums, Aufräumliste der Schnittstellen, Paket, Referenz, Lizenz (Ausnahme nur für Programme), Stufen S0–S5 |
