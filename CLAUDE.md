# alt-dos

Hobby-Betriebssystem aus einer alternativen Zeitlinie: Microsoft führt das
Multitasking-DOS 4.0 (1986) als offizielle DOS-Linie fort, statt auf OS/2 zu
setzen. Spezifikation der ganzen Zeitlinie (DOS 5.0–9.0, FAPI, NT-Linie):
https://claude.ai/code/artifact/43b28dce-1011-46c8-ad1a-e3a2255adff8

Sprache im Projekt: Deutsch (Kommentare, Commits, Doku).

Keinen Klarnamen des Nutzers in Doku, Code oder Commits (Wunsch des
Nutzers, 19.11.2026) – „der Nutzer“ bzw. GitHub-Name `chaos7x`.

Lizenz (Entscheidung des Nutzers): **GPL-2.0-or-later** für das ganze
Projekt, wie der FreeDOS-Kernel (`LICENSE`, SPDX-Zeile in jeder Quelldatei
– neue Dateien bekommen sie auch). Grund: Ableger sollen offen bleiben,
die Arbeit geht nicht verloren, wenn jemand anderes fortsetzt. Fremder
Code darf übernommen werden – Herkunft je Übernahme vermerken (Datei,
Projekt, Lizenz): FreeDOS (meist GPLv2+), 86Box (Lizenz je Datei prüfen),
Linux (GPLv2-only: nicht zusammen mit GPLv3-Code), GRUB (GPLv3+: macht das
Ganze zu v3 – vorher fragen). Wine (LGPL) als abgegrenztes Teilsystem
neben dem Kernel. Grundsatz bleibt: fremder Code passt selten zum
16-Bit-System – meist selbst schreiben, fremden Code als Nachschlagewerk.

Produktname in der Zeitlinie: **AT-DOS** (AT = Rechnerklasse und Alternative).

## Aktueller Stand: AT-DOS 6.5 fertig (Zweig `6.5`, Release `v6.5`), Weiterarbeit auf `main` (6.6)

AT-DOS 6.5 ist fertig (Entscheidung des Nutzers, 03.12.2026: „Mach die
temp Verbesserung noch rein und gib dann die 6.5 frei“): Zweig `6.5` =
Stand der Freigabe mit der Oberfläche, ein Push dorthin baut per CI das
Release `v6.5` (als neuestes markiert, löscht `test-6.5`); `v6.4` baut
seitdem mit `--latest=false`. Fehlerbehebungen für 6.5 auf `6.5` und
`main` (bei Bedarf 6.5.1). Auf `main` der Umbau der Zeichenschicht für
6.6: Stufe 1 erledigt (03.12.2026, `docs/GUI-NATIV.md` „Direkt in den
Bildspeicher“: `VioDirect`, Ports vorn, Warten hinten, GUI ohne
Schattenbild, schnelle Wege für Rechtecke/Zeichen; QEMU pixelgleich,
86Box asus386 gemessen).

AT-DOS 6.5 zur Prüfung (Entscheidung des Nutzers, 01.12.2026: „Mach erst
einmal die 6.5 zum Test fertig“): Titel/VER „AT-DOS 6.5“, `FAPI_VERSION`
0632h (VER zeigt „6.50“), Bootsektoren „6.5“. Ein Push auf `6.5` baut per
CI die Testfassung `test-6.5` (Vorabversion, nicht neueste) **mit** der
Oberfläche (WITH_GUI=1: GUI.EXE, eigene FX-Programme PROGRAMM/DATEIEN/
NOTIZEN/UHR/RECHNER/SYSINFO – auf `main` seit 03.12.2026 PROGMAN/WINFILE/
NOTEPAD/CLOCK/CALC, HALLOW, COREFONT). Erst nach der Freigabe
kommt der Schritt für `v6.5` dazu. Fehlerbehebungen dann auf `6.5` und
`main`.
Aufteilung danach (Entscheidung des Nutzers, 02.12.2026): kleine Tempo-
Verbesserungen der GUI (Laden beim Programmstart, Neuzeichnen beim
Schließen) und Fehlerbehebungen auf `6.5` und `main` -> bei Bedarf
**6.5.1** (wie 5.3.1/5.3.2); der große Umbau der Zeichenschicht (direkt
in den Bildspeicher mit den VGA-Latches statt Schattenbild, Abstand zu
Windows 3.1, `docs/GUI-NATIV.md` „Tempo gegen Windows 3.1“) nur auf
`main` für **6.6**.

AT-DOS 6.4 ist fertig (Entscheidung des Nutzers, 30.11.2026: „Ok.
Veröffentliche es.“): Zweig `6.4` = Stand der Freigabe (ohne GUI), ein
Push dorthin baut per CI das Release `v6.4` (als neuestes markiert,
löscht `test-6.4`); `v6.3` baut seitdem mit `--latest=false`.
Fehlerbehebungen für 6.4 auf `6.4` und `main`. Auf `main` ist der
IPC-Plan von 6.5 fertig (Stufen 1–7, docs/FAPI-IPC.md).

AT-DOS 6.4 zur Prüfung (Entscheidung des Nutzers, 26.11.2026: „der Stand
ohne GUI ist gut für 6.4“): Titel/VER „AT-DOS 6.4“, `FAPI_VERSION`
0628h (VER zeigt „6.40“), Bootsektoren „6.4“. Ein Push auf `6.4` baut per
CI die Testfassung `test-6.4` (Vorabversion, nicht neueste) mit
`WITH_GUI=0` (build.sh: GUI.EXE, HALLOW.EXE, COREFONT.EXE nicht auf Platte
und Disketten; gebaut werden sie trotzdem, der NE-Lader im Kernel bleibt).
Erst nach der Freigabe kommt der Schritt für `v6.4` dazu. Fehlerbehebungen
dann auf `6.4` und `main`. In QEMU geprüft: Start von Platte, VER.

AT-DOS 6.3 ist fertig (Entscheidung des Nutzers, 21.11.2026: keine
Fehler gefunden, Anmeldung am Samba-AD geht – „so wie immer“): Zweig
`6.3` = Stand der Freigabe (mit FreeDOS in der Box; der eigene Box-Kern
ATDOSCM.SYS, COMMAND.COM 4.0 und Diskette 3 kommen erst mit der nächsten
Version), ein Push dorthin baut per CI das Release `v6.3` (als neuestes
markiert, löscht `test-6.3`); `v6.2` baut seitdem mit `--latest=false`.
Fehlerbehebungen für 6.3 auf `6.3` und `main`.

AT-DOS 6.3 zur Prüfung (Wunsch des Nutzers, 21.11.2026: „Mach eine
Version noch zum testen fertig“, vor dem eigenen Box-Kern): Titel/VER
„AT-DOS 6.3“, `FAPI_VERSION` 061Eh (VER zeigt „6.30“), Bootsektoren
„6.3“. Ein Push auf `6.3` baut per CI die Testfassung `test-6.3`
(Vorabversion, nicht neueste); erst nach der Freigabe kommt der Schritt
für `v6.3` dazu. Fehlerbehebungen dann auf `6.3` und `main`. In QEMU
geprüft: Start von Platte, VER.

AT-DOS 6.2 ist fertig (Entscheidung des Nutzers, 20.11.2026: „kannst die
6.2 freigeben“): Zweig `6.2` = Stand der Freigabe, ein Push dorthin baut
per CI das Release `v6.2` (als neuestes markiert, löscht `test-6.2`);
`v6.1` baut seitdem mit `--latest=false`. Fehlerbehebungen für 6.2 auf
`6.2` und `main`.

AT-DOS 6.2 zur Prüfung (Wunsch des Nutzers, 19.11.2026: „Setz schon mal
die Version hoch und mach einen branch dazu“ – er testet, findet er
Fehler, werden sie auf `6.2` behoben und danach freigegeben): Titel/VER
„AT-DOS 6.2“, `FAPI_VERSION` 0614h (VER zeigt „6.20“), Bootsektoren
„6.2“. Ein Push auf `6.2` baut per CI die Testfassung `test-6.2`
(Vorabversion, nicht neueste, Tag ohne `v` wegen des Rulesets); erst
nach der Freigabe kommt ein Schritt für das Release `v6.2` dazu (wie
bei 6.1, als neuestes). Fehlerbehebungen dann auf `6.2` und `main`.

Rückport 6.3/6.4 -> `5.x` (Auftrag des Nutzers, 27.11.2026: „nimm das,
was aus 6.x wichtig für 5.x ist, rüber“; erledigt 28.11.2026, Einzelheiten
in der CLAUDE.md von `5.x`, Teile 1–7): Fehlerbehebungen, Kleinwerkzeuge,
DIFF/PATCH/SED, PS/KILL/TOP, CMD-Befehle aus FreeCOM, ARP/TRACERT/ROUTE/
CURL (ohne TLS), LEDs, RUN=, MODE CON RATE, BACKUP/RESTORE, Netzdrucker,
NDRV 10 + DEINIT, Treiber-Startcode freigeben, PANIC.LOG (dort nur über
die Platte). Nicht übernommen: CD-Vorauslesen, NE-Lader/GUI, IPC (nicht
entschieden).

AT-DOS 5.5 ist fertig (Entscheidung des Nutzers, 20.11.2026): Zweig
`5.5` mit dem Netz aus 6.2 für den 286, ein Push dorthin baut per CI das
Release `v5.5` (`--latest=false`). Einzelheiten in der CLAUDE.md von
`5.x`.

6.3 begonnen (Auftrag des Nutzers, 19.11.2026: „Dann kannst du mit dem
großen Umbau in 6.3 beginnen“; zu PIC/Zeitgeber/CMOS: „schauen, was an
Vorteilen überwiegt“ – Abwägung in `docs/VDD.md`: bleiben als Basis im
Kernel, Gewinn < 3 KB, heißer Pfad). Stufe 1 (Modulrahmen + VCOM.SYS)
erledigt, Stand und Prüfung in `docs/VDD.md` „Stand: Stufe 1“. Neue
Module: Treiber mit `DH_VDDREG`, Kernelseite `kernel/vdd.c` (KTEXT4),
Box-Speicher lesen über `v86_xfer(..., 1)` (`v86_copy` SCHREIBT in die
Box – beim ersten Versuch überschrieb VS_RD so den BDA der Box). Stufe 2
(Ton als `VSB.SYS`: SB16/OPL/MPU/AWE, Dienste VS_IRQ/VS_TICK/VS_IOPERM/
VS_FGRES/VS_AUD, KTEXT3 56.350 Byte) erledigt, geprüft QEMU + 86Box DX4
(DOOM-Timedemo mit Mitschnitt). Stufe 3a EMS als `VEMS.SYS` erledigt
(VS_PGALLOC/PGFREE/MAP/COPY/INFO, vdd_call mit CS:IP/SS:SP, KTEXT3
52.382 Byte, DGROUP 59.274). XMS bleibt Basis im Kernel (Abwägung in
`docs/VDD.md`: HMA/A20/UMB braucht der Start des DOS, EMBs hängen an
CMOS/4309h/DPMI-Aufteilung, Gewinn ~4–5 KB). Nächste Stufe: 4 (VGA-
Hintergrund, Maus). Module heißen
`.SYS` wie bei OS/2 und liegen in `\DOS\SYSTEM`. Stufe 4 (Grafikmodule
`VEGA.SYS`/`VCGA.SYS` für EGA/CGA, Abwägung und Stand in `docs/VDD.md`)
erledigt, geprüft 86Box 386 mit IBM-EGA und CGA (VMs `e386`/`c386`,
CMOS-Anzeige dort einstellen) und VGA-Gegenprobe (Cirrus `v386`, IBM-VGA
`i386` – Grundlage ohne VBE; Skripte `ega_bg.sh`/`ibm_bg.sh`). Dabei: `NDRV` 6 -> 12
(mit den Box-Modulen fiel ISO9660.IFS heraus!), am 25.11.2026 12 -> 16 und
NIFSMOD 2 -> 4 (mit Netz, Box-Modulen und SCSI waren 11 von 12 belegt);
Selektoren seit 6.5 Stufe 5 (feste Einträge vorn, Taskeinträge TSS/
LDT/SCR je NTASK und RWIN je NBOX am Ende – hängen nicht mehr an NTASK)
MEMMAP 148h, KCODE2 228h, VWIN 230h, KCODE3 238h, KCODE4 260h, KCODEI
268h, KIDATA 270h, KSTKPT 278h, KCODE5 288h (kern.h, mem.h, start.asm, build.sh;
kernel.c prüft beim Übersetzen);
CONFIG.SYS bis 8 KB (CFG_MAX, SETUP-Puffer). KTEXT2 63.649 Byte – voll.
Stufe 4b Maus als `VMOUSE.SYS` erledigt (INT 33h im Modul, Kernel nur
Rückruf-Zustellung `VS_CBARM`/`VDD_CBQ` wie VDHPushFarCall, `VS_MOUSE`,
`VDD_EV_PROG`, NVDD 8; geprüft QEMU + 86Box `v386` mit serieller Maus,
Bewegung/Klick per xdotool mousedown/mouseup, Testprogramme MT/MCB im
Scratch). Stufe 5 DPMI: bleibt im Kernel (Abwägung in `docs/VDD.md`, ~15 KB, hängt an jeder PM-Falle) – Modulplan damit abgeschlossen. Vorgemerkt (Nutzer, 20.11.2026): DOS-Kern wie `DOSKRNL` von OS/2 (INT 21h großteils im Kernel statt FreeDOS in der Box) – Idee, kein Plan, Abwägung in `docs/VDD.md`. Konzept (vom Nutzer freigegeben, 21.11.2026; noch kein Code): `docs/DOSKERN.md` – eigener Kern in der Box als Kompatibilitätsmodus wie NTVDM (`ATDOSCM.SYS` in `\DOS\MDOS`, direkt geladen ohne Abbild; Dateiarbeit per Falle an ein DEM aus redir.c), FreeDOS als Vorlage, MS-DOS 4.0 für Strukturen, meldet 6.22, Shells FreeCOM + COMMAND.COM 4.0 (ohne Versionsprüfung); Abbilder bleiben gleichwertig. Stufe 0 gemessen (21.11.2026, `docs/DOSKERN.md` „Stufe 0: Messung“, Werkzeuge `tools/dosbench.{asm,sh}`, `tools/dosstruc.asm`, Bezug `docs/dosstruc/`; 86Box DX4-100 und P3B-F, QEMU): Speicher und DOOM kein Grund, kleine Dateiaufrufe 10–40× teurer als direkt (~17 Fallen je Aufruf ohne VME), große Übertragungen ~7× langsamer – Ursache im Kernel, eigener Punkt. Entschieden außerdem: INT 25h/26h wie MS-DOS 7, INI-Schlüssel `DOS_KERNEL=Datei`. Testfalle: von
Diskette 1 gestartet fehlt `\DOS\MDOS` (seit 6.1 auf Diskette 2) –
DOS-Programme melden dann „Befehl oder Dateiname nicht gefunden“.

AT-DOS 6.1 ist fertig (Entscheidung des Nutzers, 17.11.2026: „dann
spricht eigentlich nichts gegen die 6.1“): Zweig `6.1` = Stand der
Freigabe, ein Push dorthin baut per CI das Release `v6.1` (als neuestes
markiert; `v6.0` baut seitdem mit `--latest=false`). Titel/VER „AT-DOS
6.1“, `FAPI_VERSION` 060Ah (VER zeigt „6.10“), Bootsektoren „6.1“.
Inhalt gegenüber 6.0: Setup-Disketten, Code verwerfen/Segmente
verschieben/auslagern, Loop, DoubleSpace/DriveSpace/PACKDISK, CONVERT
FAT32 -> FAT16 und beim Neustart, MSCDEX, AHCI, ACPI-Ausschalten, DMESG,
STRINGS/MD5SUM/SHA1SUM/HEXDUMP/XXD.

Prüfstufen (Entscheidung des Nutzers, 17.11.2026: „86Box ist das
beste, was wir haben“ – echte Hardware hat praktisch niemand mehr):
QEMU (schnell, nachsichtig), **86Box (Referenz)**, Proxmox/KVM (VMs).
In der Doku nicht „ungeprüft auf echter Hardware“ schreiben, sondern
nennen, auf welcher dieser Stufen geprüft ist.
Regel (Entscheidung des Nutzers, 18.11.2026): QEMU zum schnellen
Ausprobieren während der Arbeit; **86Box ist Pflicht vor dem Commit**,
sobald Hardware im Spiel ist (Treiber, Ports, IRQ/DMA, Zeitverhalten,
BIOS-Aufrufe, Boxen) – reine Programmlogik braucht es nicht. Commit und
Doku nennen die Stufe. Werkzeug: 86Box hier gebaut (siehe „Bauen und
testen“), VMs unter /tmp/claude-0/86b (`n386` = 386DX/40, 4 MB,
AHA-154xC, NE2000 an 300h/IRQ 10, SLiRP mit Weiterleitung 5556;
`p3n` = P3B-F mit RTL8139), `run86.sh`, `typ.py` (tippt mit deutscher
Zuordnung). Der Start dauert in 86Box ~2 min (Auslagerungsdatei).
Der SCAT (286) läuft nicht mit `main` (386-Kernel) – für ihn erst der
Rückport nach 5.x.
Umfang 6.2 (Entscheidung des Nutzers, 19.11.2026): Netz fertig machen –
WGET, FTP, TELNET, Karten PCnet und e1000, SNTP – und der 6.2-Teil von
docs/BIGLOCK.md (Sperren je Objekt, ISO9660.IFS/Redirector je
Operation). In 6.3: Module für die DOS-Box nach dem Vorbild der VDDs
von OS/2 (v86.c in KTEXT3 mit 61.980 Byte fast voll; Bestand und Vorlage in
`docs/VDD.md`), TLS, VirtIO,
SMB/Domäne.


AT-DOS 6.0 ist fertig (Entscheidung des Nutzers, 15.11.2026: „da wir
nichts mehr auf der Liste haben“): Zweig `6.0` = Stand der Freigabe, ein
Push dorthin baut per CI das Release `v6.0` (als neuestes markiert).
`main` geht weiter (Weiterarbeit nach 6.0; „latest“ ist dort die
Vorabversion). Vor der Freigabe in 86Box-master (3446231b4) nachgesehen:
die AHA-154x-Nachbildung (scsi_x54x.c) trennt weiter nicht – AHA154X.SYS
bleibt bei einem Auftrag zur Zeit. Als Nächstes im Plan (6.x): Netzwerk,
DoubleSpace (6.1), VirtIO; danach evtl. 5.4 mit DEVLOAD.

README aktuell halten (Wunsch des Nutzers): jede Neuerung gleich im
README („Was läuft“, FAPI-Tabelle, Meilenstein in der Überschrift)
nachtragen, im selben Commit.

Meilensteine (Zählung des Nutzers): 7 = Werkzeuge wie MS-DOS 5/6 und
Treiber; 8 = lange Namen komplett (Stufen 1–4, EDIT), Platten-Cache im
Kernel, ANSI, JOIN, CD auf andere Laufwerke, Stapelsprache komplett
(MS-DOS 6.22 + OS/2 CMD), Dateimanager FM, DISKCOMP/COMP/REPLACE/EXPAND;
9 = 5.0 fertig: Textwerkzeuge nach GNU (CUT, HEAD, TAIL, WC, UNIQ, TR),
287 je Task, CD ohne Medium „nicht bereit“, FAPI-Programme unter MS-DOS
(gebundener Stub), gemeinsame Codesegmente (FX-Version 2), Joliet, Ton
(SB16.SYS: digital SB 1.0–SB16/AWE, FM OPL2/OPL3, MPU-401, Mixer; PLAY,
MIXER), Lizenz GPL-2.0-or-later. Zweig `5.x` = Stand 5.0 für
Fehlerbehebungen (Tag `v5.0` konnte aus der Umgebung nicht gepusht
werden – HTTP 403 –, der Nutzer legt ihn in GitHub an).

**Plan 6.0** (vom Nutzer abgestimmt): Phase 0 Umstellung (erledigt, s. u.)
-> **NCR8XX.SYS** (PCI-SCSI 53C8xx, vom Nutzer vorgezogen: sein Standard
auf PCI-Maschinen, steckt in seiner 486) -> Phase 1 Speicher (E820h,
4-KB-Seiten, Paging 1:1; erledigt) -> Phase 2 präemptiv (erledigt) +
NCR8XX mit IRQ (erledigt)
-> Phase 3 DOS-Boxen (Stufe 1 V86-Grundlage erledigt; DOS darin: **FreeDOS-Kernel** mit INT-2Fh-
Redirector auf die AT-DOS-Laufwerke, vom Nutzer gewählt; später echtes
MS-DOS aus Abbildern) -> Phase 4 EMS/XMS/DPMI, virtuelle VGA und SB,
mehrere Boxen (Rest, abgestimmt: Platz im ersten Codesegment, XMS über
3 MB je Box, IDLE_SENSITIVITY, Grafik-Boxen im Hintergrund mit Schatten,
AdLib-Registerkopie der Box, Kleinkram nach Bedarf) -> Phase 5 zuerst
Fenster statt voller Spiegelung (Kernel-Alias reicht nur für 2 GB) mit
Speicher bis ~3,5 GB (Wunsch des Nutzers: AT-DOS auf einer 4-GB-VM; heute
startet es dort schon und nutzt 1 GB), gleich danach VESA mit linearem
Bildspeicher (braucht denselben Umbau), dann FAT32 + VFAT-Schreiben,
IDE-Busmaster, APM -> Phase 6 (Entscheidung des Nutzers: Rest von Phase 2 ans Ende)
Sperren je Gerät statt der einen Kernelsperre (DMABUF, `req`,
SCRATCH-Fenster und statische FAPI-Puffer je Task/Gerät), echt parallele
Plattenzugriffe auf verschiedenen Laufwerken; danach nach `5.x` zurück.

Testmaschinen 6.0 (Entscheidung des Nutzers, ab Phase 3 – „Hauptsache
stabil und ressourcenschonend“): **Hauptmaschine die 486 in 86Box mit
8–16 MB**; **Untergrenze 386 (SX oder DX) mit 4 MB** – dort muss alles
laufen, auch zwei DOS-Boxen; **386SX mit 2 MB nur noch Rauchtest**
(starten, FAPI-Programme, Kopieren, CHKDSK, eine Box), Platz und Tempo
werden nicht mehr darauf zugeschnitten; Obergrenze der P3B-F. Grund:
eine Box kostet ~660 KB (mit FreeDOS mehr), jeder Trap und jeder TLB-
Verlust beim Taskwechsel (CR3 je Task) kostet auf dem SX spürbar;
Vorbilder der Zeit (Windows 3.1 erweitert, OS/2 2.0) brauchten real
4–8 MB. Der Kernel bleibt trotzdem schlank (Leitlinie 6.0).

Diskettenabbild heißt seit 6.0 `build/atdos-fd.img` (vorher `dos5.img`,
Wunsch des Nutzers), OEM-Kennung `ALTDOS60`.

Zwei Setup-Disketten + SETUP (6.1, Wunsch des Nutzers „wie MS-DOS oder
FreeDOS, das schafft Luft“; in QEMU geprüft: leere 100-MB-Platte ->
SETUP -> FDISK -> Neustart -> FORMAT -> Kopieren beider Disketten ->
Start von C: (nur gefundene Treiber vorgeladen), Inhalt gleich
atdos-hd.img, fsck sauber; zweiter Lauf mit 4 MB aktualisiert, legt
CONFIG.NEW/AUTOEXEC.NEW an): build.sh `copy_files` (Diskette 1 =
Stamm, `DOSFILES`, `SYSFILES`) und `copy_extra` (Diskette 2 = BOXFILES
-> \DOS\MDOS, CPFILES, HDDOS, DEMOFILES, KLANG.WAV, HDDEMO); die Platte
bekommt beides. Diskette 1 hat statt AUTOEXEC.CMD `build/autoexec.fd`
(+ `SETUP /START`), Bezeichnungen „AT-DOS 1“/„AT-DOS 2“, `SETUP.ID` im
Stamm „ATDOS n kb1 kb2“ (mdu, belegte KB). `apps/task_setup.c`: Quelle
= COMSPEC-Laufwerk, Ziel = erste feste Platte mit 512er-Sektoren (mehrere:
wählen), keine -> FDISK, RAW -> `FORMAT X: /Q /V:AT-DOS` (fragt J/N im
Textbetrieb), CONFIG.SYS gefiltert (DEVICE=/IFS= nicht geladener Treiber
-> `REM `, DosDrvInfo), AUTOEXEC.CMD ohne `SETUP /START`; Hardware-Erkennung (Wunsch des Nutzers, 22.11.2026): `detect` vor find_target lädt VIOBLK und die erste gefundene Netzkarte (RTL8139, PCNET, E1000, VIONET, NE2000) per DosLoadDriver von \DOS\SYSTEM der Diskette, write_cfg schaltet `REM DEVICE=x` frei (TCPIP bei Karte; nur Namen aus den Listen), in QEMU mit rtl8139 geprüft; dann `SYS A:
X:` (kopiert ATDOS.SYS, CMD, \DOS\SYSTEM), danach walk_tree über beide
Disketten (Stamm und \DOS\SYSTEM von Disk 1 übersprungen, Attribute und
Datum übernommen). Code von Wechselmedien (Diskette, CD, ZIP, Loop)
verwirft der Kernel nie (codeswap.c `removable`, Wunsch des Nutzers) –
SETUP fragt am Ende nicht mehr nach Diskette 1. Diskette 1 danach ~615 KB frei, Diskette 2 ~300 KB.
Neues Werkzeug nur auf Diskette 2: in `HDDOS`/`HDDEMO` eintragen.
Diskette 3 (21.11.2026, Erlaubnis des Nutzers: „wenn 2 Disketten nicht
reichen, mach mehr“): `atdos-fd3.img` mit `HDMDOS` (COMMAND4) in
\DOS\MDOS; SETUP.ID trägt so viele KB-Zahlen wie Disketten, SETUP
(`ndisk`, bis 8) fragt alle der Reihe nach ab.
CI veröffentlicht `atdos-fd2.img` und `atdos-fd3.img` mit im Release `latest`. Ungeprüft:
86Box, echte Disketten.

Regeln auf `main` (6.0); für `5.x` gelten weiter die 5.0-Regeln (nur
286-Befehle, kooperativ):

- **Kernel, Treiber, IFS: 386-Befehle** (`cpu 386`, Watcom `-3`,
  build.sh `KCFLAGS`), keine 486-Befehle (BSWAP, XADD, CMPXCHG, INVD,
  WBINVD, INVLPG). Code bleibt 16 Bit und segmentiert; 32-Bit-Register
  und -Portzugriffe (PCI CF8h/CFCh) sind erlaubt, 32-Bit-Code nur wo die
  CPU ihn erzwingt (V86-Eintritt/-Austritt), als kleine Stücke.
- **Programme bleiben 286** (`-2`, `CFLAGS`, crt0 `cpu 286`): FAPI wie in
  5.0, sie laufen unverändert auch unter 5.x.
  **Ab 6.6 Programme 386** (Entscheidung des Nutzers, 01.12.2026: jeder
  Zweig wird ohnehin für sich übersetzt; „ein ifdef ist ja nicht das
  Schlimmste“; noch nicht umgesetzt, erst nach dem Test von 6.5): auf `main`
  `CFLAGS` `-3` und crt0 `cpu 386`; `5.x` übersetzt dieselbe Quelle weiter
  mit `-2`. Vorher: FAPI-Einsprung (`fapi_entry_`), Signalweg (sig_save/
  DosSigReturn) und Stub erhalten die oberen Registerhälften und FS/GS des
  Programms. Stub (stub/fapidos.c, heute `cpu_type() < 2` -> „braucht einen
  80286“) prüft dann auf `< 3` („braucht einen 80386“). Danach gezielt
  32-Bit-Code in den Rechenkernen (crypto.c, pki.c, ed25519.c, lzma*.c,
  flate.c, sha512.c) unter `#ifdef` (Watcom setzt bei `-3` `__386__` nicht
  – eigenes Makro aus build.sh, z. B. `-DCPU386`), 286-Fassung bleibt für
  den Rückport. Bis dahin gilt die Regel oben.
- `start.asm` prüft ganz am Anfang mit 8086-Befehlen auf einen 386
  (Flags-Bits 12–15) und hält sonst mit Meldung an.
- Version: Titel/VER/MSD „AT-DOS 6.0“, `FAPI_VERSION` 0600h.
- Diskettenbootsektor liest so viele Sektoren, wie `ATDOS.SYS` groß ist
  (Dateigröße aus dem Verzeichniseintrag; vorher fest 160 = 80 KB) –
  `ATDOS.SYS` wird nicht mehr aufgefüllt, Grenze in build.sh 448 KB
  (Laden ab 10000h, darüber Real-Mode-Reste/EBDA).
- **Präemptiv seit Phase 2 Schritt 1** (nur aus Ring 3, siehe unten), **FAPI einziger Weg zur
  Hardware**, **IFS** wie bisher.

AT-DOS 5.1 ist fertig (Release `v5.1`). Zweige (Entscheidung des
Nutzers, 13.11.2026, wie bei 5.0): `5.0` und `5.1` halten den
freigegebenen Stand fest (`5.1` = Tag `v5.1`, b7a9c89), weitergearbeitet
wird in `5.x` – die Commits nach v5.1 (RBOX-XMS, DIRCMD, Laufzeit wie
uptime) gehören damit zu 5.2. AT-DOS 5.2 ist fertig (Entscheidung des Nutzers,
14.11.2026): Zweig `5.2` (b273531) – ein Push dorthin erzeugt per CI das
Release `v5.2`; `5.x` geht weiter, Fehlerbehebungen werden 5.2.1, die CI
veröffentlicht dort die Vorabversion `v5.x`. AT-DOS 5.3 ist fertig
(Entscheidung des Nutzers, 15.11.2026, „Tools sind ja hinzugekommen“):
Zweig `5.3` (a9da8ea, Release `v5.3`) = 5.2 plus Packprogramme (GZIP,
TAR, ZIP, LHA/ARJ/ZOO, 7ZDEC/7ZA), CAT, LINUX.MAC, Lesemerker in
fat_readdir; 7z dort mit 16 LDT-Einträgen (7ZA 128 KB Wörterbuch, 7ZDEC
über die Zwischendatei). AT-DOS 5.3.1 (Entscheidung des Nutzers,
15.11.2026): Zweig `5.3.1` (7acd6ae, Release `v5.3.1`) = 5.3 plus
Fehlerbehebungen aus 6.0 (Speicherleck im Treiberlader, EJECT mit
Sauber-Bit, „Wechselplatte, kein Medium“); nachgezogen (vom Nutzer
gemeldet: `dir /?` -> „Datei nicht gefunden“, auf 5.x fehlte die ganze
DIR-Überarbeitung aus 6.0) DIR /O, DIRCMD, /?, „Ungültiger Schalter“,
C* = C*.* (9537827, Zweig 5.3.1 neu gesetzt, CI baut v5.3.1 neu).
Dabei gefunden (auch 6.0): `"\x94\xE1e"` und `"\x81ber"` – Watcom
liest e/b als weitere Hex-Ziffer; Escape vor Hex-Buchstaben immer mit
`" "` trennen (Suche: `grep -rnE '\\x[0-9A-Fa-f]{3}'`). AT-DOS 5.3.2
(Entscheidung des Nutzers, 15.11.2026): Zweig `5.3.2` (aa5442f, Release
`v5.3.2`) = 5.3.1 plus DIR /S aus 6.0; die 5.x-Releases setzen seitdem
`--latest=false` („neueste“ ist `v6.0`). AT-DOS 5.4 (Entscheidung des
Nutzers, 17.11.2026): Zweig `5.4` (091c738, Release `v5.4`; nachgezogen mit den Korrekturen unten, SYS /A, LTEMM in der Kompatibilitätsbox, STACKS=9,256, Kopfzeilen 5.4) = 5.3.2 plus
Rückportierungen aus 6.1 – Code verwerfen, Segmente verschieben,
SWAPPATH= (dort nur mit Angabe), LOOP/DoubleSpace/DriveSpace/PACKDISK,
DEVLOAD, DMESG, STRINGS, MD5SUM/SHA1SUM, HEXDUMP/XXD, Maussuche, Mode-X-
Zeiger. Behoben nach dem Release (auf 5.x und main, 17.11.2026): lief
ein DriveSpace-Container beim Kopieren voll, blieben innen verlorene
Ketten (41 bzw. 50). Ursache in loop.c: scheiterte das Packen eines
gepufferten Clusters (voll), blieb er gepuffert, und jeder Zugriff auf
einen anderen Cluster (auch Verzeichnisse, Löschen der halben Kopie)
scheiterte – die FAT (direkt geschrieben) bekam die Ketten, die
Einträge nicht. Jetzt fragt fat.c `alloc_cluster` vorher `loop_room`
(Platz für den gepufferten und einen neuen Cluster, je ungepackt am
Stück – `bf_room` wie bf_alloc ohne zu belegen; sonst „voll“, nichts
belegt), und dbl_load verwirft einen Cluster, der nicht mehr passt
(nur noch beim Überschreiben mit schlechter Packbarem möglich), statt
das Laufwerk zu blockieren; alloc_cluster belegt nichts mehr, wenn
ferr schon steht. In QEMU geprüft (main 16 MB, 5.x isapc 4 MB):
2-MB-Container, XCOPY \DOS bis voll („unzureichender Speicherplatz“),
CHKDSK innen sauber, PACKDISK /CHECK, danach DEL + COPY geht, cvfchk 0
Fehler, fsck innen/außen sauber, alle Dateien gleich. `5.x` geht weiter. Tags legt die CI an (aus der
Umgebung weiter nicht geprüft). Entscheidung des Nutzers (11.11.2026): Die 5.x-Linie ist mit 5.1 vorerst
abgeschlossen. Was später aus 6.0 zurückportiert wird, wird AT-DOS 5.2
(Zweig `5.x`, dann Titel/VER „5.2“ und Release `v5.2`).
Entscheidung des Nutzers (12.11.2026): Zurückportiert wird erst, wenn
Phase 6 ganz fertig ist. Vorher alles Offene von 6.0 abarbeiten, außer
DoubleSpace (6.1): Unicode Stufe 1, Phase 6 Rest (Sperren je IDE-Kanal/
SCSI-Gerät), Ton (Aufnahme, SB-Pro-Stereo, DSP-MIDI), Platten (NCR
synchron/Wide, IDE LBA48/UDMA, EJECT), APM-Leerlauf, Grafik-Boxen hinten
(Latch-Kopien, SVGA), CD (ISO 9660:1999, Rock Ridge), Box (A:/B:, Maus-
Rückruf im DPMI), COUNTRY=/Codepages. Der DOOM-Nachbau ist ebenfalls
zurückgestellt (Entscheidung des Nutzers, 12.11.2026).
Neu im Plan für 6.0 (Wunsch des Nutzers, 14.11.2026): `AIC7XXX.SYS`
für die Adaptec-PCI-Controller AHA-2940 (AIC-7870), AHA-2940 Ultra
(AIC-7880) und AHA-2944UW, die 86Box jetzt nachbildet – siehe „Weitere
SCSI-Treiber“. Nur 6.0 (PCI, 386), nicht 5.x.

Was zu einer späteren Version gehört (präemptiv, Paging/Swap, V86, Journaling-FS,
Win32s), nicht vorziehen, sondern nachfragen.

## Aufbau

- `boot/` – `boot.asm`: Diskette, Standard-FAT12-BPB, lädt `ATDOS.SYS` (erste
  Datei, zusammenhängend ab Cluster 2, auf 64 KB aufgefüllt) nach 1000:0000;
  `hdboot.asm`: FAT16-Partition, sucht `ATDOS.SYS` und folgt der FAT-Kette
  (CHS per INT 13h/08h-Geometrie); `mbr.asm`: MBR nur für `atdos-hd.img`
- `kernel/preload.c` – Start von Platte: liest im **Real Mode** per BIOS
  `CONFIG.SYS` und die `DEVICE=`-Dateien nach 0600h–7BFFh; das
  Pseudo-Dateisystem `BOOT` stellt sie während `CONFIG.SYS` als `Z:` bereit.
  Danach findet `find_boot_vol()` die Startpartition (Startsektor +
  Seriennummer aus dem BPB bei 0000:7C00) und setzt `sys_drive`; `vol_move()` schiebt sie danach auf C: (übrige rücken nach, nur beim Start, keine offenen Dateien).
  Code in `preload()` darf keine Selektoren und kein `vio` benutzen.
  `preload()` sucht im Stamm, in `\DOS\SYSTEM`, dann in `\DOS`.
- Ablage (Entscheidung des Nutzers, wie OS/2): Stamm nur `ATDOS.SYS`,
  `CMD.EXE`, `CONFIG.SYS`, `AUTOEXEC.CMD` (+ `ATSYS.COM` auf der
  Diskette); `\DOS` Werkzeuge, die man aufruft; `\DOS\SYSTEM` was das System
  nachlädt (Treiber, IFS, `U*.EXE` für CHKDSK, `.KBL`); `\DEMO` TASKA–C.
  `build.sh`: `FILES`, `DOSFILES`, `SYSFILES`, `DEMOFILES`. `load_driver()`
  und `KEYB` fallen bei reinem Dateinamen auf `\DOS\SYSTEM`, dann `\DOS`
  zurück; CHKDSK sucht `U*.EXE` fest in `\DOS\SYSTEM` des Startlaufwerks,
  erst danach im PATH. Standard-PATH `X:\DOS;X:\`. `ATSYS` kopiert die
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
- `ifs/` – nachladbare Dateisysteme (Ring 0, gebaut wie Treiber mit `-zu`),
  `iso9660.c` -> `ISO9660.IFS`; Schnittstelle `include/ifsmod.h`
  (`struct ifs_file`, `ifs_dirent`, `ifs_req`). Im Kernel überbrückt
  `mod_driver` (kernel.c) die `struct ifs_driver`-Aufrufe zum Modul;
  `cd_drives()` gibt CD-Einheiten (bsize 2048) nach `CONFIG.SYS` Buchstaben.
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
  gemeinsame Hilfen der neueren Werkzeuge (Zeichenketten, Zahlen,
  Platzhalter, `abs_path`, `copy_file`, `walk_tree` – Baum ohne Rekursion
  im 2-KB-Stack, Rückruf mit WT_DESCEND/WT_REMOVED). In `build.sh` in
  `UTILAPPS` eintragen; util.c setzt `FAPI_NO_IMPL` (fapi.h definiert
  sonst `puts` doppelt). Ältere Programme haben eigene Kopien.
- `tools/` – `stub.asm` (DOS-Stub), `mkfx.py` (Abbild + Map -> FX-`.EXE`),
  `mkkbl.py` (alle Tastaturbelegungen: `.KBL`-Dateien und `kbd_gr.h` für den
  Kernel – Belegungen nur dort ändern)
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
  COMMAND-Sitzung kostet 42 statt 62 KB. Treiber/IFS bleiben Version 1
  (ein Segment, `format raw`). crt0: BEGDATA zuerst in DGROUP (Gate-Zeiger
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
- Zweites Kernel-Codesegment KCODE2 (Selektor 208h, vorher 1E8h bzw. 1C8h, `KCODE2_IDX` am Ende
  der GDT): selten gebrauchte, abgeschlossene Teile werden mit
  `wcc -nt=KTEXT2` übersetzt (build.sh `K2MODS`, heute `floppy`, `vgagfx`, `bus`, `pnp`, `mem`, `paging`, `vesa`, `fat`,
  `k2misc` – Echtzeituhr `rtc_stamp`/`rtc_set` und `rom_str` für MSD; erstes
  Segment damit 62,0 KB).
  Ihre Einsprünge sind `__far`; sie selbst erreichen Kernelhilfen des
  ersten Segments nur über Fern-Thunks (`kernel/k2thunk.c`, umgelenkt per
  `#define` in `kernel/k2.h` – k2.h als letztes Include!), Ports und
  CLI/STI inline. Gleiche Daten (DS). start.asm: Segmente KTEXT2/KTEXT2END
  in Gruppe CGROUP2 hinter CGROUP, DS = CS + beide Größen. build.sh setzt
  die Segmentwerte der Fernaufrufe fest auf KCODE (08h) bzw. KCODE2 ein
  (Kernel liegt immer bei 10000h) und bricht bei anderen Relokationen ab.
  Nahe Aufrufe aus KTEXT2 ins erste Segment fängt der Linker nicht immer
  ab – neue Hilfen immer über k2.h. Grafik aus vio.c steht in
  `kernel/vgagfx.c`, gemeinsame Sitzungsdaten in `kernel/vioint.h`.
  Drittes Codesegment KCODE3 (Selektor 258h, vorher 238h/218h, `KCODE3_IDX` = letzter
  GDT-Eintrag): `v86.c` (`redir.c` seit 18.11.2026 in KTEXT4; build.sh `K3MODS`, `-nt=KTEXT3`,
  Gruppe CGROUP3 hinter CGROUP2, DS = CS + alle drei Größen; start.asm
  ruft v86_exc/dpmi_trap/v86_tick über KCODE3). Vorher prüfen, dass ein
  verschobenes Modul nah nur eigene Funktionen ruft (dmpobj: „Self“-
  Fixups auf globale EXTDEFs). Stand danach: Code 65.463 + 13.823 +
  44.510 Byte – das erste Segment bleibt voll, KTEXT2 hat wieder ~50 KB
  frei (Ziel für Seltenes aus kernel.c), KTEXT3 ~20 KB für die Boxen.
  Stand vorher: Code 48 + 8 KB (vorher 56 KB in einem Segment).
  Viertes Codesegment KCODE4 (16.11.2026, Selektor 280h, `KCODE4_IDX` =
  KCODE3_IDX + 5 hinter LDTD, NGDT + 1; build.sh `K4MODS`, `-nt=KTEXT4`,
  Gruppe CGROUP4 hinter CGROUP3, DS = CS + alle vier Größen; Anlass:
  erstes Segment 65.502, KTEXT2 65.323 Byte nach DriveSpace schreibend).
  Darin `loop.c` und `vio.c` – vio.c bindet k2.h ein (Kernelhilfen über
  die Thunks, Ports/CLI inline; neu `kbd_flush` -> kf_kbd_flush), alle
  exportierten vio-Funktionen und `redraw` sind `__far` (kern.h,
  vioint.h); kernel.c/kbd.c rufen sie fern, vgagfx.c ruft redraw/
  vio_flush direkt statt über kf_redraw/kf_vio_flush. Geprüft mit
  dmpobj (globale EXTDEFs von loop.o/vio.o nur ferne Funktionen). Stand
  danach: Code 58.425 + 56.628 + 60.526 + 16.070 Byte, DGROUP 65.502
  (GDT-Eintrag + kcode4_size: 34 Byte frei!) – danach Platz in DGROUP
  (16.11.2026): der gemerkte Bildschirmtext einer beendeten Box (v86.c
  `cap`, 25 × 80 Worte für v86_replay) liegt in einer eigenen Seite
  (`cap_pg`, mem_alloc beim capture, frei nach dem Ausgeben; kein
  Speicher -> Text geht verloren), DGROUP 61.506 Byte (4 KB frei). In
  QEMU geprüft: HALLO und `command /c dir` aus CMD – Text steht danach
  da; nach fünf Läufen MEM gleich (kein Leck). Wer DGROUP misst: wdis
  zeigt je Objekt die BSS-Symbole mit Offsets (`wdis build/x.o`), die
  Map nur öffentliche. Weitere Kandidaten: v86.c `dp_mem` (1,5 KB),
  `sb_buf` (1 KB), `xh`/`dp_patch` (je 768 Byte). In QEMU geprüft: Start
  von Platte und Diskette, MODE CON LINES=50, START GRAFIK 12 mit Maus
  + Alt+Esc zurück, Box, EDIT, MEM, LOOP/DriveSpace schreibend (COMP
  gleich), SHUTDOWN, fsck sauber.
  Dabei gefunden (alter Fehler, seit der Auslagerungsdatei): beim Start
  von Platte meldete `MODE CON LINES=50` „kann die Grafikkarte nicht“.
  Der Startstapel (start.asm `kstack`, 1 KB, liegt im BSS direkt hinter
  `vga_ok` und den ROM-Zeichensatz-Zeigern) lief in `swap_boot` über
  (Pfad mit 261 Byte auf dem Stapel, darunter Anlegen der Datei über
  FAT und IDE.SYS) und löschte vga_ok. Gemessen über Port E9h (unbe-
  rührte Bytes am Stapelende): vorher 366 frei vor swap_boot, danach 0;
  jetzt bekommt swap_boot den Puffer `fi_canon` von kmain, Rest 218–
  284 Byte. Lehre: im Startpfad (kmain) keine großen Puffer auf den
  Stapel – der Startstapel bleibt der Stapel des Leerlaufs.
  6.0, vor FAT32 (in QEMU geprüft: Start von C:, XCOPY \DOS, CHKDSK /F,
  SHUTDOWN, fsck sauber, Kopien gleich): `fat.c` (14 KB) nach KTEXT2 –
  `struct ifs_driver` hat `__far`-Funktionszeiger, fat_*/mod_*/pre_*
  und die IFS-Einsprünge (ifs_*, vol_move/present/reset) sind `__far`,
  blk_read/blk_read_n/blk_write/blk_media/blk_nomedia/blk_invalidate/
  kseg_alloc über Thunks (k2.h). Danach Code 51.258 + 34.408 + 51.526,
  DGROUP 65.176 (die Fernzeiger der drei Treibertabellen kosten 102 Byte).
- FAT32 im Kernel, Stufe 1 (Phase 5; in QEMU mit einer per mkfs.fat -F 32
  angelegten 600-MB-Platte, Typ 0Ch, geprüft: DIR/VOL/lange Namen von
  mtools, XCOPY \DOS hin, COPY/MD/REN mit langen Namen, SHUTDOWN, fsck
  sauber, Kopien gleich): fat.c `clus_t` (32 Bit) überall, `vol[].fat16`
  0/1/2 (2 = FAT32, `IS32`), `EOC(v)`, FAT-Eintrag 28 Bit (obere 4 Bit
  bleiben beim Schreiben), Cluster-Hochwort in Byte 20/21 (`ent_clus`/
  `put_clus`; bei FAT12/16 dort 0), Verzeichnis-Cluster 0 = Stamm, bei
  FAT32 über `dirc()` auf den Stammcluster (`ROOTC` = root_lba). Ohne
  neue Felder in DGROUP: FAT32 nimmt root_lba für den Stammcluster und
  rootents für den FSInfo-Sektor; clusters/spf/hint/nfree sind 32 Bit;
  ifs_file first/cache_clus/dir_clus 32 Bit (ifsmod.h, Dateitabelle im
  Kernelsegment). Einhängen wie Linux am BPB (spf16 = 0), Spiegeln aus
  (ext. Flags Bit 7) -> nur die aktive FAT. Sauber-Bit FAT[1] Bit 27,
  FSInfo (`fsinfo`): beim ersten Schreiben frei/nächster = FFFFFFFFh,
  beim Herunterfahren gezählter Stand, wenn er gilt. Erweiterter BPB
  +28 (Bezeichnung/Seriennummer). FAT32 schreibt immer VFAT.
  IS_FATPART kennt 0Bh/0Ch, QFSInfo meldet „FAT32“ -> CHKDSK sucht
  UFAT32.EXE (gibt es noch nicht) und nennt jetzt immer das Dateisystem.
  DGROUP-Platz: der 1-KB-FAT-Cache liegt nicht mehr in DGROUP, sondern
  hinter dem DMA-Puffer (DMABUF:FCACHE_OFF = linear 8800h, Fenster 3 KB).
  Danach Code 51.330 + 37.095 + 51.526, DGROUP 64.452.
  Stufe 2 (in QEMU geprüft: CHKDSK gleich fsck, eingebaute Fehler –
  verlorene Kette, zu große Dateigröße – gemeldet und mit /F repariert,
  fsck danach sauber; FORMAT /FS:FAT32 /Q /V, XCOPY, CHKDSK, fsck und
  minfo sauber): `UFAT32.EXE` (apps/task_ufat32.c + ufat32_fmt.c) –
  eigenes Programm statt UFAT (das hält die FAT ganz im Speicher): FAT
  über 8 Sektoren Cache (`fc_get`, schreibt in alle aktiven Kopien),
  Bitmaps used/aux in DosAllocSeg-Segmenten (je 64 KB = 524.288 Cluster,
  höchstens 7 je Bitmap wegen 14 freien LDT-Plätzen -> 3,6 Mio. Cluster),
  Querverbindung: Kette davor beenden (keine Kopie wie UFAT), /F setzt
  Sauber-Bit + FSInfo. Bei über 4 GB Bytewerte in KB (`cline`). Keine
  LFN-Prüfung für FAT32. /R (`ufat32_scan.c`, wie ufat_scan.c): 32
  Sektoren am Stück über `vbuf`, bei Fehlern clusterweise; frei ->
  0FFFFFF7h, belegt -> Inhalt in freien lesbaren Cluster (`alloc_free`
  ab `fhint`, Unlesbares als Nullen), Vorgänger umhängen (`pred` über die
  ganze FAT – teuer, aber selten), erster Cluster nur Meldung; läuft vor
  count_free. In QEMU mit blkdebug geprüft (200-MB-FAT32, drei defekte
  Sektoren: in BIG.BIN verlegt – nur der Sektor genullt –, freier
  gesperrt, Dateianfang gemeldet; fsck sauber).
  UNDELETE (`ufat32_undel.c`) und DEFRAG (`ufat32_defrag.c`) wie bei
  UFAT, eingebunden in task_ufat32.c: Verzeichnisse über `u_open`/
  `u_next` als Kette (0 = Stamm = rootc), Cluster 32 Bit (`ent_first`/
  `set_first`; fat.c lässt beim Löschen das Hochwort stehen), FAT über
  fc_get/fat_flush, Belegung in `useds`, Dateisätze in bis zu 4
  DosAllocSeg-Segmenten (16.384 Dateien), Kopieren in 8-Sektor-Stücken
  über `zb`. In QEMU geprüft (200-MB-Platte, Dateien über Cluster
  65.536): /LIST, /ALL, Unterverzeichnis mit Rückfrage, drei per Skript
  zerstückelte Dateien zusammengelegt, Inhalte gleich, CHKDSK und fsck
  sauber. Dabei behoben (auch UFAT): „Dateiangaben“ zeigte immer *.*.
  FORMAT: 32 reservierte Sektoren, FSInfo 1/7, Bootsektor-Kopie 6,
  Clustergröße nach Microsoft-Tabelle, kleiner bis 65.525 Cluster
  erreicht sind, Sektoren je FAT nach der Formel der Spezifikation
  (`udiv`), Startcode nur Meldung „Kein Systemdatenträger“. Ohne /V
  fragt UFAT32 wie UFAT nach der Bezeichnung (fehlte, vom Nutzer
  gemeldet; in QEMU geprüft, mlabel/fsck sauber). Kernel:
  DosOpenDrive/DosOpenDisk mit `DRV_OPEN_LBA` (2, kombinierbar) – DosSeek-
  Stelle in Sektoren (`DASD_LBA` in f.flags), nötig über 4 GB.
  Stufe 3 (in QEMU geprüft: leere 3-GB-Platte -> FDISK „große Platten“
  J -> 3071 MB Typ 0Bh, Neustart, FORMAT D: /Q nimmt FAT32, XCOPY,
  CHKDSK, fsck sauber; SYS D:, Start nur von dieser Platte: CONFIG.SYS
  und Treiber vorgeladen, „Laufwerk C: FAT32 3071 MB“, Kopieren +
  CHKDSK + fsck sauber; Start von FAT16 unverändert): FDISK fragt bei
  Platten über 512 MB „Unterstützung für große Festplatten aktivieren
  (J/N)“ (`big`), dann FAT32 ab 512 MB (`fat_type(size, end)`: 0Bh,
  hinter 1024 Zylindern 0Ch; erweiterte dann 0Fh), ohne 2-GB-Grenze
  (`fmax`), DosOpenDisk mit DRV_OPEN_LBA. FORMAT: ohne /FS bei Typ 0B/0C
  FAT32. Start: `boot/fat32boot.asm` (386-Code, 1024 Byte: Sektor 0 =
  Bootsektor ab 5Ah, lädt Sektor 2 der Partition nach 7E00 – passte
  nicht in einen Sektor; Puffer 8000h; INT 13h/42h wenn 41h es meldet,
  sonst CHS über 08h-Geometrie; aktive FAT bei Spiegeln aus). bootcode.h
  `boot_32`/`boot_32b` nur mit `#define BOOT32` (sonst W202 in UFAT);
  SYS erkennt „FAT32“ (QFSInfo), schreibt Code ab 5Ah, Sektor 2 und die
  Bootsektor-Kopie (BPB +50). preload.c: FAT32 am BPB (spf16 = 0, Sig.
  29h bei 66), Stamm als Kette, `next_clus` 28 Bit, Seriennummer bei 67
  (auch find_boot_vol); start.asm `rm_read` mit LBA-Erweiterungen
  (`geo_lba`, `geo_dap`) – damit auch FAT16-Start über 8 GB.
  rm_read nimmt CHS, solange der Sektor in 1024 Zylinder passt, 42h nur
  dahinter (vom Nutzer auf dem P3B-F gemeldet, in 86Box nachgestellt:
  Platte mit BIOS-Autoerkennung -> „0 Datei(en) vorgeladen“, „Start-
  partition nicht gefunden“ – das Award-BIOS meldete bei 42h Erfolg und
  lieferte Nullen; hdboot liest per CHS und kam durch). In QEMU mit
  Geometrie 1/2 (CHS-Grenze 1 MB) geprüft: Treiber kommen über 42h. CHS-Weg des
  FAT32-Bootsektors in QEMU geprüft, indem `mov byte [uselba], 1` im
  geschriebenen Bootsektor auf 0 gepatcht wurde (Muster C6 06 08 7B 01):
  Start mit ATDOS.SYS hinter Cluster 65.536 klappt. Testfalle:
  `mkfs.fat --offset 63` trägt 0 versteckte Sektoren ein – der Boot-
  sektor liest dann Sektor 2 der Platte und hängt (FORMAT von AT-DOS
  setzt den Wert richtig); eine von Hand angelegte MBR-Tabelle braucht
  noch Startcode (aus atdos-hd.img).
  Vom Nutzer in 86Box bestätigt: 486 mit Award-BIOS PVI-4SP3, Platte
  3072/16/63 (1585 MB) im Modus LARGE (Übersetzung ohne INT-13h-
  Erweiterungen; NORMAL sähe nur 504 MB) – FDISK, FORMAT, SYS, Start
  von der FAT32-Partition klappt. fsck merkt
  nach SHUTDOWN „Free cluster summary uninitialized“ an – FSInfo bleibt
  FFFFFFFFh, wenn der Kernel nicht gezählt hat (erlaubt).
  Sprungindex (Anlass: DOTT-CD-Fassung ohne Sprache – die 200-MB-Datei
  MONSTER.SOU wird kreuz und quer gelesen, jeder Sprung lief die FAT-
  Kette von vorn bzw. von der letzten Stelle aus durch; in QEMU auf
  FAT32 mit 512-Byte-Clustern 12 Sprünge 26 Takte, in 86Box ein
  Vielfaches): fat.c `fat_read` nimmt den nächstliegenden Startpunkt aus
  letzter Stelle (cache_clus) oder `SKX` – für die zuletzt so gelesene
  Datei (`skx_drive`/`skx_first`) bis zu 256 Merkpunkte (Cluster Nr.
  i << skx_shift), beim Vorlaufen gesammelt (`skx_note`). Jede FAT-
  Änderung (fat_set) und dir_cache_reset verwirft ihn. Tabelle hinter
  dem Namenspuffer im Segment `fat_ksel()` (EA_CSIZE + 1 KB) – die 12
  GDT-Plätze für Kernelsegmente waren voll, ein eigenes kseg_alloc
  scheiterte still. Geprüft mit SK.COM (12 Stellen einer 190-MB-Datei
  mit bekanntem Inhalt, Box über den Redirector): richtig, 1. Lauf 14
  Takte (Index aufbauen), danach 0; XCOPY + CHKDSK + fsck sauber. Der
  Index war nicht der Grund (DOTT sprach weiter nicht), siehe virtuelle
  SB: „DOTT ohne Sprache“.
  CONVERT (Wunsch des Nutzers, abgestimmt: zuerst FAT16 -> FAT32;
  FAT32 -> FAT16 und EA -> VFAT später): `CONVERT.EXE` (Verteiler wie
  FORMAT: CHKDSK X:, bei Fehlern Abbruch, dann `UFAT32 X: /CONVERT [/V]`,
  `apps/ufat32_conv.c`). Ablauf: alte FAT ganz in den Speicher (2
  Segmente), neue Aufteilung wie FORMAT (Clustergröße höchstens die alte,
  kleiner bis 65.525 Cluster), reservierte Sektoren ab 32 so aufgefüllt,
  dass alter und neuer Datenbeginn um ein Vielfaches der neuen
  Clustergröße auseinanderliegen -> alter Cluster p = neue Cluster
  `nmap(p)` .. +k-1 an derselben Stelle. Alte Cluster < `kclus` (künftiger
  FAT-Bereich) und der feste Stamm werden in freie Cluster von hinten
  kopiert (`rl`, `rootd`), dann prüft `cv_walk(0)` den Baum – bis zur
  Rückfrage ist nur freier Platz beschrieben. Danach: Bereich 1..
  Datenbeginn nullen, `cv_walk(1)` schreibt jeden Eintrag (auch ., ..,
  gelöschte) mit neuer Nummer und jede Kette k-fach in die FAT32 (Dateien
  auf die Größe gekürzt), `cv_ea` rechnet die Verzeichnis-Cluster der
  Sätze in `EA DATA. SF` um (Kurzname dort `EA DATA SF `!), FSInfo,
  Bootsektor (+ Kopie 6; war es der Startcode von AT-DOS: FAT32-Start-
  code, Sektor 2/8), zuletzt Partitionstyp in MBR/EBR – Partition über
  Start + Typ + Vergleich des eben geschriebenen Bootsektors finden
  (sonst traf es im Test die gleich gelegene C:-Partition). Das Sauber-
  Bit prüft UFAT32 nicht (im Betrieb immer gelöscht, CHKDSK läuft
  vorher). In QEMU geprüft (fsck sauber, Inhalte gleich): 700 MB mit
  32 reservierten Sektoren (16 -> 4 KB), 2 GB Typ 0Eh mit 1 reserviertem
  (32 -> 4 KB, -> 0Ch) und ein logisches Laufwerk 150 MB (4 KB -> 512 Byte,
  EBR 06h -> 0Bh) mit fragmentierten und gelöschten Dateien, das
  Startlaufwerk C: im Betrieb mit EA-Namen (Verweise richtig umgerechnet),
  danach Start von FAT32, XCOPY, CHKDSK; Abbruch mit N lässt FAT16 gleich.
  Vom Nutzer in 86Box bestätigt: seine Spiele-Platte (FAT16) mit CONVERT
  nach FAT32 umgewandelt. Danach zeigte FDISK (Anzeigen der Partitio-
  nierungsdaten) als System weiter „FAT“ (vom Nutzer gemeldet): `vol_info`
  las Bezeichnung und Dateisystem nur am erweiterten BPB von FAT12/16
  (26h/2Bh/36h); bei FAT32 (Sektoren je FAT bei 16h = 0) liegen sie 1Ch
  weiter (42h/47h/52h). CONVERT schrieb sie richtig – nur die Anzeige.
  In QEMU mit einer 700-MB-FAT32-Platte (Bezeichnung SPIELE) geprüft.
  EA -> VFAT beim Umwandeln (Wunsch des Nutzers: „außer in der CONFIG.SYS
  steht was anderes“; in QEMU geprüft): `apps/ufat_e2v.c` (früher ufat32_e2v.c) nach Teil B
  (neues FAT32 steht, fc_get/fat_put/clus_lba gelten): EA-Datei (bis
  64 KB) in ein Segment, je Verzeichnis mit Sätzen (`e2v_pass`, erst
  prüfen, dann schreiben) die Kette (bis 64 KB, `e2v_cl`) lesen, vor jeden
  8.3-Eintrag mit Satz die VFAT-Einträge (Prüfsumme, UCS-2 aus CP437 über
  `cp437u`), Verzeichnis wächst bei Bedarf (freie Cluster ab 2, used32),
  zurückschreiben; danach EA DATA. SF löschen (Eintrag E5h, Kette frei).
  Passt etwas nicht (Größe, Platz), bleibt alles im EA-Format. `/EA`
  (CONVERT setzt es bei `LONGNAMES=EA`; der Kernel legt LONGNAMES= aus
  der CONFIG.SYS in die Systemumgebung) lässt die Sätze stehen. fat.c:
  FAT32 nimmt EA bei LONGNAMES=EA oder bei AUTO, wenn `EA DATA. SF` im
  Stamm liegt (`lookup` beim Einhängen), sonst VFAT. Geprüft: FAT16 mit
  6 langen Namen (Ordner, Unterordner, Umlaut, gemischte Schreibung) ->
  CONVERT -> DIR zeigt sie, mtools liest die VFAT-Namen, fsck sauber,
  Inhalte gleich; mit LONGNAMES=EA bleiben sie in der EA-Datei, neue
  lange Namen landen dort, nach Neustart mit AUTO weiter sichtbar.
  Nachträglich (Wunsch des Nutzers, abgestimmt: FAT32 zuerst, Aufruf
  über CONVERT): `CONVERT X: /LFN:VFAT|EA` -> CHKDSK, dann `UFAT32 X:
  /LFN:VFAT|EA` (ufat_e2v.c, ohne Bitmaps): VFAT = `e2v_locate` +
  e2v_run wie beim Umwandeln; EA = `lfn_toea`: alle Verzeichnisse (Stamm
  + Warteschlange bis 16.383, je bis 64 KB) ablaufen, VFAT-Ketten mit
  passender Prüfsumme als Sätze (UCS-2 -> CP437 über cp437u, sonst `_`,
  gezählt) sammeln (bis 64 KB), EA DATA. SF anlegen (Kette, Stammeintrag
  06h, Datum jetzt), dann die VFAT-Einträge auf E5h; FSInfo frei =
  unbekannt. Geprüft: VFAT -> EA -> VFAT ergibt dieselben Namen (mdir
  vorher/nachher gleich), fsck sauber. Dabei behoben: kernel `ea_add`
  schrieb den Verzeichnis-Cluster nur mit 16 Bit (Bytes 4/5 blieben 0) –
  auf FAT32 hinter Cluster 65.535 hätten Sätze nicht mehr gepasst.
  Reihenfolge danach (Entscheidung des Nutzers): SVGA-Zustand der DOS-
  Boxen (erledigt, s. virtuelle VGA), ISA-PnP (erledigt, s. Busdienste),
  dann /LFN auch für FAT12/16 – erledigt (in QEMU geprüft: FAT16 mit
  6 EA-Namen in Stamm, Unter-/Unterunterordner und gemischter
  Schreibung -> VFAT (mtools zeigt alle, fsck sauber) -> EA -> VFAT,
  mdir vorher/nachher gleich; FAT12-Diskette mit langem Namen nur im
  Unterordner): `ufat_e2v.c` gilt für UFAT und UFAT32, der Gastgeber
  setzt `E2V_FIXROOT` (fester Stamm root_lba/rootents: `e2v_dread`
  liest ihn, `e2v_slba` rechnet Sektoren, er wächst nicht – passt die
  VFAT-Kette nicht, bleibt alles EA), `E2V_USED(d)`, `ENT_CLUS(e)`
  (FAT12/16 nur Byte 26/27 – OS/2 legt bei 14h den EA-Verweis ab). UFAT
  hatte Platz genug (Code 15 KB, Daten 43 KB; „knapp an 64 KB“ galt
  vor der Trennung von Code und Daten). CONVERT nimmt UFAT.EXE für
  „FAT“. Steht danach kein langer Name im Stamm, erkennt AUTO das
  Laufwerk beim Einhängen als EA (Kernel prüft nur den Stamm) – UFAT
  rät dann zu `LONGNAMES=VFAT`.
  Große Ordner (vom Nutzer in 86Box gemeldet: `CONVERT F: /LFN:EA` auf
  einer 2-GB-FAT16 mit 32-KB-Clustern, 5.268 Dateien -> „Verzeichnis
  über 64 KB oder Lesefehler“): ufat_e2v.c hielt jedes Verzeichnis und
  EA DATA. SF in je einem Segment – bei 32-KB-Clustern scheiterte schon
  ein Verzeichnis mit zwei Clustern. Jetzt Puffer über bis zu acht
  Segmente, geholt bei Bedarf (`hpn`/`hp`/`ep`, `E2V_NS`/`E2V_NE`):
  Verzeichnisse und EA-Datei bis 512 KB, Sätze über `eget`/`eput` (ein
  Satz darf eine Segmentgrenze kreuzen, ein Kopf nicht). Je Verzeichnis
  erst die Liste seiner Sätze (`e2v_dlist`, Segment `e2v_dl`) – vorher
  lief jede Suche über die ganze EA-Datei (bei 5.000 Namen ~25 Mio.
  Vergleiche); e2v_pass markiert behandelte Verzeichnisse mit Bit 7 des
  Satztyps (danach gelöscht). Gelöschte Einträge (E5h) fallen beim
  Neuaufbau eines Verzeichnisses weg (nach /LFN:EA stehen dort die alten
  VFAT-Einträge). In QEMU geprüft: FAT16 mit 32-KB-Clustern, Ordner mit
  1.500 langen Namen (~140 KB) + japanischer Name -> EA -> VFAT, mdir
  gleich, fsck sauber.
  Kernel dabei (zweiter Fehler, gleiche Ursache): der EA-Namenscache je
  Verzeichnis war 16 KB im Segment von fat_ksel – in diesem Ordner
  zeigte DIR nur 362 Namen lang, der Rest als `LAN~1495.TXT`. Jetzt
  eigene Stücke zu 64 KB (bis 8 = 512 KB, `eac_pg`/`eac_used`), alle über
  einen Selektor `eac_sel` (set_desc legt ihn um, `eac_map`), geholt bei
  Bedarf, Stücke über dem ersten beim nächsten ea_load wieder frei; das
  Segment von fat_ksel schrumpft um 16 KB (SKX_OFF 0). Geprüft: DIR
  zeigt alle 1.500 lang, CHKDSK/fsck sauber. DGROUP 65.412.
  Dabei behoben: CMD-Umleitung `>
  "Name mit Leerzeichen"` (take_name kannte keine Anführungszeichen).
  FAT32 -> FAT16 (Wunsch des Nutzers, 16.11.2026; in QEMU geprüft mit
  einer 300-MB-FAT32-Partition von mkfs.fat, 4-KB-Cluster -> 8 KB, 139
  Dateien in 6 Verzeichnissen, VFAT-Namen und – nach `CONVERT /LFN:EA` –
  EA-Namen in Unterordnern: 133 Einträge verlegt, CHKDSK sauber, DIR zeigt
  die langen Namen, fsck sauber, alle Inhalte gleich, Typ 0Ch -> 0Eh):
  `CONVERT X: /FS:FAT16 [/V]` -> CHKDSK, dann `UFAT32 X: /TO16`
  (`apps/ufat32_to16.c`). Je k = 2^kj alte Cluster werden ein neuer an
  derselben Stelle (Gruppe ab Cluster 2), der Datenbeginn rückt m
  Gruppen in den alten FAT-Bereich, alter Cluster p = 2 + m + (p-2)/k.
  Teil A (FAT32 bleibt gültig, unterbrechbar): Sätze aller Einträge
  (`struct trec`, 6 Segmente, 21.840), Besitzer je Gruppe (`osegs`);
  was nicht in ganzen eigenen Gruppen liegt, wird wie DEFRAG in freie
  Gruppen kopiert (`t_move`: Daten, Kette, Eintrag, `.`/`..` und Lage
  der Kindereinträge, `ea_fix` für die Verzeichnis-Cluster in EA DATA.
  SF, alte Kette frei; Verzeichnisse bis 256 Gruppen). Teil B: FAT16 im
  Speicher (dieselben Segmente), alle Einträge und EA-Sätze umgerechnet
  (Hochwort 0), Rest der letzten Gruppe eines Verzeichnisses genullt,
  FATs, Stamm (512 Einträge, eigenes Segment – DGROUP war voll),
  Bootsektor (war es der Startcode von AT-DOS: FAT16-Startcode, sonst
  „Kein Systemdatenträger“), Partitionstyp. Mehr als 512 Stammeinträge
  oder über ~2 GB -> Abbruch ohne Änderung. Dabei behoben (eigener
  Fehler, vor dem Commit): Kurzname `EA DATA SF ` falsch geschrieben ->
  EA-Sätze der Unterordner nicht umgerechnet (CHKDSK: 49 verwaiste).
  Nicht geprüft: Startlaufwerk im Betrieb, Start danach von FAT16.
  Danach (Wünsche/Meldungen des Nutzers, in QEMU geprüft): `/FS:` und
  `/LFN:` zusammen – nach /TO16 ruft CONVERT `UFAT X: /LFN:x`, nach
  /CONVERT mit /LFN:EA `UFAT32 X: /LFN:EA` (VFAT-Namen der Quelle nach
  EA); „schon EA“ ist kein Fehler mehr (rc 0). Rückwandlung direkt nach
  CONVERT ohne Neustart scheiterte („nur Typ 0Bh/0Ch“): der Kernel liest
  den Partitionstyp nur beim Start, DosQFSInfo meldete noch 0Eh. Jetzt
  zählt das Dateisystem, `pt_patch` sucht jeden FAT-Typ (04/06/0B/0C/0E)
  mit passendem Start + Bootsektor und nimmt den neuen Typ aus dem
  gefundenen (0C/0E -> 0C bzw. 0E). `/LFN:EA` ohne VFAT-Namen legt eine
  leere `EA DATA. SF` an (Cluster 0, Größe 0 – ea_add hängt an) als
  Merker für AUTO (vom Nutzer gemeldet: auf FAT32 nahm AUTO sonst VFAT).
  Kernel liest den Partitionstyp jetzt selbst neu (Anregung des Nutzers:
  „wie Linux“): fat.c `pt_reread` in `vol_reset` (nach jedem Entsperren
  von DosOpenDrive – CHKDSK, CONVERT, FORMAT) sucht in MBR und EBR-Kette
  den Eintrag mit dem Startsektor des Laufwerks und übernimmt den Typ
  (nur Partitionen fester Platten, keine Disketten/Loops/Wechselplatten).
  In QEMU geprüft: FAT32 -> FAT16 -> FAT32 ohne Neustart (der zweite
  Schritt scheiterte vorher an „Unbekannter Partitionstyp“), Typ 0Ch,
  fsck sauber, Inhalte gleich.
  Umwandeln beim Neustart wie NT (Wunsch des Nutzers; bei ihm ging C:
  schon direkt, weil nichts offen war – nötig, wenn SWAPPER.DAT oder
  LOOP= auf dem Laufwerk liegen; in QEMU mit 16 MB und Auslagerungsdatei
  auf C: geprüft: FAT16 -> FAT32 -> FAT16, je Start danach von C:, fsck
  sauber): CONVERT `need_lock` prüft vor CHKDSK die Sperre, scheitert
  sie, „beim nächsten Neustart umwandeln (J/N)“ -> Zeile `X: /CONVERT
  [/FS:..] [/LFN:..]` in X:\AUTOCHK.LST des Startlaufwerks. Kernel
  `conv_pending` (kmain, vor swap_boot) liest die Liste: steht /CONVERT
  darin, bleiben Auslagerungsdatei und LOOP= zu. CMD /P `autochk` macht
  daraus `CONVERT X: ... /AUTO` (CONVERT reicht /AUTO an UFAT/UFAT32
  weiter: alle Fragen Ja), danach DosShutdown(1).
  ATSYS entfällt für FAT32 (MS-DOS kennt kein FAT32). REN: konnte gar
  keine Platzhalter (auch nicht auf FAT16) – jetzt wie MS-DOS
  (`cmd_ren`: Treffer erst sammeln, 4 KB, dann `ren_pat` – ? nimmt das
  Zeichen an der Stelle, * den Rest des Teils; in QEMU geprüft: `ren
  c*.exe *.bak`, `ren co*.bak xy*.old`). Muster wie MS-DOS: `langer*`
  trifft nur Namen ohne Endung (Name und Endung getrennt). `hdboot.asm` folgt der FAT-Kette, ATSYS/SYS
  kopieren in Stücken – beide ohne feste Grenze.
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
- VGA-Grafik, Stufe 1 (Modus 13h), in QEMU geprüft: FAPI 3Fh–41h
  VioSetGfx/VioGetPhysBuf/VioSetPal. Register aus den IBM-Standardtabellen
  (`vga_mode13`, `vga_mode03`, `vga_regs`), kein BIOS. Anders als OS/2 1.x
  (VioSavRedrawWait: Programm muss selbst sichern/neu zeichnen) sichert der
  Kernel beim Wechsel (`gfx_out` in vio_focus vor dem fg-Wechsel) 64 KB
  Bild + 768 Byte Palette in `gfx_save` und biegt den LDT-Alias aus
  VioGetPhysBuf mit `ldt_set` in den Puffer um; `gfx_in` (in redraw)
  stellt Karte, Bild, Palette und Selektor wieder her. Zurück auf Text:
  `hw_text` (Register 03h, Text-DAC 0–63 von der ersten Umschaltung,
  `hw_lines = 0` -> set_hw_lines lädt den Zeichensatz neu, 13h überschreibt
  Ebene 2). Textausgaben einer Grafiksitzung landen im Textpuffer.
  Programmende/VioSetGfx(0): `ldt_drop`. Demo `\DEMO\GRAFIK.EXE` (zeichnet
  im Hintergrund weiter). In 86Box vom Nutzer bestätigt (Grafik und
  Sitzungswechsel; ET4000 und Diamond SpeedStar 24X).
  Stufe 2, Modus 12h (640×480×16), in QEMU geprüft: vier Ebenen zu 38400
  Byte, FAPI 42h VioSetPlane(p) = Map Mask (SEQ 2) und Read Map (GC 4) im
  Vordergrund, im Hintergrund biegt `gfx_alias` den Selektor auf die Ebene
  im Puffer (`save_part`, ohne 32-Bit-Multiplikation). Attributregister
  0–15 direkt durchgeschaltet (Farbe n = DAC n), daher VioSetPal in beiden
  Modi gleich. Sichern/Zurückladen Ebene für Ebene (`gfx_copy`). Demo
  `GRAFIK 12` (16 Balken, wachsender Balken wechselt je Runde die Farbe –
  im Hintergrund weitergezeichnet geprüft). In 86Box vom Nutzer bestätigt
  (Farbbalken und Sitzungswechsel).
  Maus in Grafik, in QEMU geprüft: `MouReadEvent(&ev, MOU_XY)` liefert
  zusätzlich x/y in Bildpunkten (Mickeys 1:1 bei 12h, halbiert bei 13h).
  Zeiger (Pfeil 10×16, weiß/schwarz) zeichnet der Kernel in vio_flush
  (`gptr_update`) direkt in den Bildspeicher; 12h über Bitmaske GC 8 und
  Latches, danach Map Mask/Read Map auf die Ebene des Programms zurück.
  Beim Entfernen kommt je Punkt nur zurück, was noch genau wie der Zeiger
  aussieht (Programm darf jederzeit selbst malen). `gfx_out` entfernt ihn
  vor dem Sichern. Gegen Flackern (vom Nutzer auf dem SCAT gemeldet):
  Entfernen und neu Zeichnen in einem Durchgang über beide Flächen
  (`gcomb`, zwei Zustände `gst[2]` im Wechsel, jeder Punkt höchstens
  einmal geschrieben; ohne Überlappung erst neu, dann alt). Mode X: beim
  Seitenwechsel erst auf die neue Seite malen, umschalten, dann die alte
  aufräumen. Alle 50 ms ohne Bewegung derselbe Durchgang an derselben
  Stelle: übermalte Zeigerpunkte werden neuer Hintergrund, der Zeiger
  kommt zurück. Danach flackerte es auf dem SCAT weiter unten im Bild
  (Strahl kreuzt den halb gezeichneten Zeiger): gezeichnet wird jetzt im
  Strahlrücklauf (3DAh Bit 3) – im Leerlauf des Schedulers (`vio_idle`
  vor HLT) wartet der Kernel auf dessen Beginn (höchstens 2 Takte), aus
  vio_flush nur, wenn gerade Rücklauf ist oder die Änderung 30 ms wartet. Demo: GRAFIK malt mit links, rechts wechselt die Farbe.
  Stufe 3, Mode X (`VIO_MODEX` = 58h, 320×240×256), in QEMU geprüft:
  Register aus 13h ohne Chain-4, CRTC im Bytebetrieb, 480 Rasterzeilen
  (`vga_modex`); Speicher wie 12h (vier Ebenen zu 38400 = zwei Seiten zu
  19200, `PLANAR()`), daher gleiche Sicherung und VioSetPlane. FAPI 45h
  VioSetPage(0/1): CRTC 0Ch/0Dh, wartet vorn auf den Strahlrücklauf
  (Frist 2 Takte über get_ticks), Zeiger zieht mit (`gp_page`). Demo
  `GRAFIK X` (Farbverlauf + Quadrat, je Bild verdeckt gezeichnet, Klick
  setzt das Quadrat). In 86Box vom Nutzer bestätigt (Bild und
  Sitzungswechsel). Mauszeiger nimmt in 256-Farben-Modi die Farben 15
  und 0 der Palette (wie der Microsoft-Treiber) – liegen die zu dicht
  beieinander (GRAFIK X: beide Cyan im Regenbogen, der Zeiger „ver-
  schwand“ im Farbband; vom Nutzer gemeldet, 17.11.2026), die hellste
  und die dunkelste Farbe der Palette (vgagfx.c `gp_colors`, je Sitzung
  gemerkt, VioSetPal verwirft es; Farben stehen in `struct gpst`, damit
  das Entfernen dieselben vergleicht). Gilt für 13h, Mode X, VESA 8 Bit.
  In QEMU geprüft (GRAFIK X weiß mit dunklem Rand, 13h/12h unverändert).
  Danach (Build 755, vom Nutzer: „nach dem oberen Drittel verschwindet
  der Mauszeiger“; in 86Box P3B-F mit Trio3D/2X nachgestellt): VioSetPage
  nahm den Zeiger über gptr_to sofort auch von der alten, noch sichtbaren
  Seite – bis zum Umschalten zeigte die Karte sie ohne Zeiger, unterhalb
  der Strahlstelle fehlte er. Jetzt `gptr_to_k(..., keep = 1)`: erst neu
  malen, umschalten, dann alt entfernen. Dazu die Fristen beim Warten auf
  den Rücklauf je 4 statt zusammen 2 Takte (2 Takte konnten gut 10 ms
  sein – Bild zerriss unten). In 86Box und QEMU geprüft.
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
- Dateimanager `FM.EXE` (`apps/task_fm.c`, Wunsch des Nutzers „so etwas wie
  der Norton Commander“ – eigener Entwurf, kein Nachbau; in QEMU geprüft):
  Ansicht (Wunsch des Nutzers „so wie beim echten NC“): Fenster ab Zeile 0,
  Pfad mittig im oberen Rahmen (aktiv: cyan hinterlegt), Spalten Name
  (8.3 als „NAME     EXT“, lange Namen gekürzt mit »), Größe (ohne
  Punkte, Verzeichnisse ►VERZ◄/►HOCH◄), Datum, Zeit mit gelben Köpfen und
  ╤/│/┴-Strichen, Kurzanzeige unter ╟──╢, Befehlszeile R-2, Tastenleiste
  (Ziffer weiß auf schwarz, Text schwarz auf cyan, 6 Zeichen).
  Vollbild über VioGetBuf/VioShowBuf wie EDIT, zwei Fenster (`struct
  panel`, je 350 Einträge + 8-KB-Namenspool, Shellsort, Verzeichnisse
  zuerst, versteckte/System nicht gezeigt), Befehlszeile und Programme
  über `COMSPEC /C` im Verzeichnis des aktiven Fensters (VioSetMode(0)
  davor, danach VioSetMode(1), MouOpen neu, alles neu einlesen), CD in der
  Befehlszeile wechselt das Fenster. Kopieren/Löschen von Bäumen über
  `walk_tree` (`copy_visit`/`del_visit`), Verschieben auf demselben
  Laufwerk per DosMove, sonst kopieren + löschen. Alt+F1/F2: der
  Tastaturtreiber liefert Alt+F-Taste als normalen Scancode (nicht 68h/
  69h wie das BIOS) -> `KbdShift()` prüfen. Zahlen ohne 32-Bit-Division
  (`fmt_num` über Zehnerpotenzen).
  Betrachter F3 (Wunsch des Nutzers: wie mcview, nur Verhalten nach-
  gebaut): 32-KB-Fenster in einem DosAllocSeg-Segment, `vb(off)` lädt
  nach. Lehre: DosRead liest nur ins eigene DS (der Puffer ist nur ein
  Offset) – in fremde Segmente über einen DS-Puffer kopieren, sonst
  überschreibt der Kernel Programmdaten. Text mit Umbruch (`vnext`/`vprev`,
  CR LF nach genau 80 Zeichen ist kein Umbruch) oder waagerecht blättern,
  Hex (16 Byte je Zeile), Suchen (Text ohne Groß/klein, Hex-Bytes) mit
  Hervorhebung, Gehe zu Zeile/0x-Offset, Prozent ohne 32-Bit-Division.
  Dialoge mit Mausknöpfen (`buttons`/`button_hit`; aktiver Knopf hervor-
  gehoben, Tab/Pfeile wechseln, Enter drückt – `btn_key`, vom Nutzer
  vermisst, 23.11.2026); `box()` hat einen
  eigenen Puffer, weil der Text des Dialogs oft in `line` steht (Fehler
  vom Nutzer gemeldet). Vom Nutzer in 86Box bestätigt: Kopieren und
  Verschieben, CHKDSK danach ohne Fehler.
  Abbrechen (Wunsch des Nutzers): `abort_check` (Esc oder Klick auf den
  Knopf im Fortschrittsfenster, Rückfrage) zwischen Dateien und über den
  neuen util-Rückruf `copy_abort` auch zwischen den 4-KB-Blöcken von
  copy_file (gibt -8, das Ziel wird gelöscht); `op_abort` statt op_err,
  Verschieben löscht die Quelle nur, wenn alles ankam. Vom Nutzer in 86Box
  bestätigt: Abbruch mitten in NWIND.MDB (Access) – die halbe Datei ist
  weg, vorher Kopiertes bleibt.
- DISKCOMP, COMP, REPLACE, EXPAND (in QEMU geprüft): DISKCOMP wie
  DISKCOPY (Quelle in 64-KB-Segmente, mehrere Durchgänge, ein Laufwerk
  mit Wechsel; Seriennummer 27h–2Ah im Bootsektor wird übergangen), COMP
  (Muster auf Datei 2 übertragen, `apply_pat` in `apps/namepat.h`, auch
  FC – Platzhalter vom Nutzer beim DMA-Test vermisst; in QEMU geprüft:
  Verzeichnis gegen Verzeichnis, `*.txt` -> `*.bak`, fehlende Datei
  wird genannt), REPLACE (/S über
  walk_tree im Ziel), EXPAND (SZDD: Kopf `SZDD 88 F0 27 33`, 'A', letztes
  Zeichen, Größe; LZSS 4 KB, Fenster mit Leerzeichen, Start 4096-16;
  getestet mit einer in Python gepackten Datei mit Rückverweisen; bei
  mehreren Quellen erst zählen, dann prüfen, ob das Ziel ein Verzeichnis
  ist). COMPRESS (Wunsch des Nutzers): eigener LZSS-Packer, Hash der
  3-Byte-Anfänge mit Ketten (48 Schritte), Treffer höchstens so lang wie
  der Abstand (sonst läse der Entpacker gerade Geschriebenes); /R ->
  letztes Zeichen '_'; Größe wird am Ende per DosSeek in den Kopf
  geschrieben. Geprüft: Hin und zurück mit EXPAND + COMP, und ein
  unabhängiger Python-Entpacker liefert das Original.
- CUT (Wunsch des Nutzers, „wie unter Linux“; in QEMU gegen GNU cut auf
  dem Host verglichen): -c/-b/-f, -d, -s, --complement,
  --output-delimiter=, Listen N/N-M/N-/-M; Zeilen bis 4 KB (länger wird
  gekürzt), CR LF bleibt erhalten, ^Z beendet. Testfalle q.py: `|` ist
  auf der deutschen Tastatur AltGr+< (`alt_r-less`).
- HEAD, TAIL, WC, UNIQ, TR (Wunsch des Nutzers, GNU-Vorbild; in QEMU mit
  den GNU-Werkzeugen auf dem Host verglichen – gleich bis auf CR LF und
  die Spaltenbreite von WC): gemeinsamer gepufferter Ein-/Ausgabeteil
  `apps/textin.h` (per `#include`, je 2 KB; `ti_num`/`ti_file` nur mit
  `TI_NUM`/`TI_FILE`, sonst W202). TAIL liest durch einen 64-KB-Ring
  (DosAllocSeg). Lehre bei `tail -f`: die Dateigröße steht je offenem
  Handle (`struct ifs_file`), Angehängtes eines anderen Tasks sieht ein
  offenes Handle nicht – TAIL öffnet daher alle 500 ms neu und springt
  per DosSeek an die alte Stelle (wie `tail -F`).
  CAT (Wunsch des Nutzers, 15.11.2026: `cat` eigenständig, weil es mehr
  kann als TYPE; `apps/task_cat.c`, nur auf der Platte): -A -b -e -E -n -s
  -t -T -u -v wie GNU, Dateien hintereinander, `-` = Standardeingabe,
  Platzhalter selbst aufgelöst (DosFindEntry), ohne Schalter direkt
  durchgereicht; CR LF ist Zeilenende (-E schreibt `$` vor das CR, -v
  zeigt es nicht als ^M), Zeilennummern 6 Stellen + Tab ohne 32-Bit-
  Division. In QEMU geprüft (-n, -A, -sb über zwei Dateien, `\t*.txt`,
  Pipe, fehlende Datei).
  STRINGS (Wunsch des Nutzers, 17.11.2026, „das Hacker-Tool“;
  `apps/task_strings.c`, nur auf der Platte, gebunden + LFN): wie GNU
  strings ohne Objektformat (immer ganze Datei, -a/-d ohne Wirkung), -n N
  / -N / --bytes= (bis 1024), -t d|o|x / --radix= / -o (Stelle `%7`
  + Leerzeichen, ohne 32-Bit-Division), -f, -w, -e s|S|l|b; Platzhalter,
  `-` und Pipe. Wie GNU rückt ein ungültiges 16-Bit-Zeichen nur um ein
  Byte weiter (zweites Byte zurückgelegt). In QEMU gegen GNU strings auf
  dem Rechner verglichen (CMD.EXE, UTF-16 LE/BE, Zufallsdaten mit
  ungerade versetzten UTF-16-Ketten, -w, -f mit Platzhalter, Pipe):
  gleich bis auf CR LF.
  MD5SUM/SHA1SUM, HEXDUMP/XXD (Vorschlag von mir als Hilfe beim Testen
  in 86Box, vom Nutzer gewünscht, 17.11.2026; nur auf der Platte,
  gebunden + LFN): `task_md5sum.c` (eigenes MD5 nach RFC 1321 und SHA-1
  nach FIPS 180-1, 32-Bit-Addition/Rotation ohne Mul/Div; task_sha1sum.c
  = mit SHA1), Ausgabe `Summe  Name` / `-b` ` *` / `--tag`, `-c` liest
  alle drei Formen, GNU-Escape `\` vorn und `/` als Trenner (Listen von
  Linux), --quiet/--status/-w/--ignore-missing, ERRORLEVEL 1.
  `task_hexdump.c` (task_xxd.c = mit XXD): hexdump wie util-linux
  (Vorgabe 16-Bit-Worte, -C/-b/-c/-d/-o/-x, -n/-s, '*' für gleiche
  Zeilen außer -v, Schlussstelle; mehrere Dateien je für sich, nicht als
  ein Strom wie util-linux), xxd wie vim (-a mit den Regeln von xxd: erste
  Nullzeile, ab der dritten '*', die letzte bei genau zwei bzw. am
  Dateiende; -b -c -e -g -i -l -o -p -s -u, Ausgabedatei; -r und -r -p:
  vorhandene Ausgabedatei wird an den Stellen überschrieben, hinter dem
  Ende mit Nullen aufgefüllt). textin.h: Ausgabe über `to_h` (Vorgabe
  STDOUT). Zahlen 0x/0-oktal/k/m. Werte als eigenes Wort (`-s 5`) werden
  im zweiten Durchgang übersprungen (`VALOPT`). In QEMU gegen md5sum/
  sha1sum/hexdump/xxd des Rechners verglichen (42 Fälle: leere Datei,
  300 KB Zufall, alle Formate, -s/-n/-l/-o, Pipe, -c mit OK/FEHLER/
  fehlender Datei/kaputter Zeile, xxd -p | xxd -r -p und xxd -r über die
  Hexansicht bytegleich, Patch gleich wie xxd -r): gleich bis auf CR LF.
  Bemerkt: TYPE hängt ein Zeilenende an, wenn die Datei keins hat.
  DMESG (Vorschlag von mir, damit Meldungen aus 86Box nicht verloren
  gehen – Port E9h gibt es dort nicht; 17.11.2026; auch auf Diskette 1):
  kernel.c `klog(sel, off, n)` schreibt in einen Ring von 8 KB
  (`KLOG_SIZE`) hinter den SUBST/JOIN/dcwd-Pfaden im Segment `subst_sel`
  (`KLOG_OFF`, kein eigener GDT-Platz; Prüfung per #error, dass er zu
  NDCWD/DCWD_SZ passt), jede Zeile mit `[h:mm:ss] ` aus uptime_m/up60
  (Leerzeilen ohne), LF -> CR LF. Gefüttert von vio_kputs (vio.c, über
  Thunk kf_klog) – also allen Kernelmeldungen inkl. tmsg/Abbrüchen –,
  DH_PUTS der Treiber und fault() für DOS-Boxen („DOS-Box abgebrochen:
  …“, sonst nur im Vollbild). FAPI 5Ah `FAPI_KLOG` (mit Sperre). In QEMU
  geprüft: Startzeilen ab der Titelzeile, Box mit `mov eax,cr0`,
  `DMESG > D:\DM.TXT`, `-n 4`, Pipe. Kosten: 8 KB im Kernelsegment, 514
  Byte Code im ersten Segment, 26 Byte DGROUP.
  `\DOS\LINUX.MAC` (Wunsch des Nutzers, Linux-Admin): DOSKEY-Makros ll,
  la, ls, l, .., pwd, cp, mv, rm, clear, diff, man, free, ps, kill, uname,
  history, nano, vi, mc – nicht aktiv, AUTOEXEC.CMD nennt den Aufruf. In
  QEMU geprüft (ll, ps, .., pwd, uname).
- Packprogramme (Wunsch des Nutzers, 15.11.2026; abgestimmt: TAR,
  gzip/Deflate, ZIP zuerst, danach nur Entpacken von 7z/LZMA, ZOO, ARJ;
  bzip2 zurückgestellt; packende ARJ/7z-Fassungen laufen in der Box):
  `apps/flate.c` – eigener Deflate-Kern nach RFC 1951 (kein zlib-/gzip-
  Code; gzip ist GPLv3): inflate mit 9-Bit-Schnelltabelle + Bit-für-Bit-
  Rückfall, 16-Bit-Bitpuffer, Fenster 32 KB in DGROUP (zugleich Ausgabe-
  puffer); nach dem Strom werden ganze Bytes im Bitpuffer zurückgegeben
  (`pb`, für gzip-Schluss/nächstes Glied). deflate: Hash-Ketten (15 Bit),
  verzögerte Suche, Stufen 1–9 wie die bekannten Tabellen, dynamische/
  feste/gespeicherte Blöcke nach Kosten, Huffman mit Längengrenze durch
  Halbieren der Häufigkeiten; vier DosAllocSeg-Segmente (Fenster 64 KB,
  Kopf, Kette, Symbole), Puffer des Packers im Fenster des Entpackers
  (nie gleichzeitig) – sonst war DGROUP von GZIP bei 63 KB. Ziehen
  (`deflate`, fl_read) oder Schieben (`deflate_begin/feed/end`, für TAR
  -z). CRC-32 über Tabelle; Multiplikationen über `fl_mul` (sonst __U4M).
  Auf dem Entwicklungsrechner gegen zlib geprüft (Text 119.448 Byte bei
  Stufe 6, zlib 9: 118.983; Zufall, Nullen, leer, 1 Byte; zlib-Daten
  entpackt; Schieben in Zufallsstücken bitgleich). `apps/arcutil.c`:
  FAT <-> Unix-Zeit (Ortszeit, `au_mul16`/`au_div`), Prozent, Oktal.
  Programme (build.sh `ARCAPPS`, gebunden + LFN, nur auf der Platte –
  `HDDOS`): `GZIP`/`GUNZIP` (task_gunzip.c = task_gzip.c mit -DGUNZIP)
  wie GNU gzip, `.gz`-Name lang, sonst 8.3-Rückfall wie gzip für DOS
  (MIX.BIN -> MIX.BIZ); Quelle gelöscht außer -k/-c, Ziel bekommt ihr
  Datum. `TAR` (ustar, Namen über 100: Vorsilbe oder GNU 'L', liest auch
  pax 'x' path=; Lesen als Datenstrom `feed`, damit inflate direkt
  hineinschreiben kann; gzip am Kopf erkannt, beim Anlegen an .tgz/.gz;
  ".." in Namen übergangen; Links übergangen). `ZIP` (lokaler Kopf mit
  Nullen, Daten, Kopf per DosSeek nachgetragen; Zentralverzeichnis in bis
  zu 8 Segmenten; vorhandenes Archiv: Verzeichnis einlesen, ab seiner
  Stelle weiterschreiben, gleicher Name ersetzt den Satz – alte Daten
  bleiben als Lücke; DosNewSize schneidet ab). `UNZIP` (Ende des
  Verzeichnisses rückwärts suchen, Methode 0/8, CRC, -d/-j/-o/-n,
  Rückfrage J/N/A/K, UTF-8-Namen -> `_`). In QEMU geprüft: gzip -k/-9/
  -l/-t/-c/Filter/mehrteilig (GNU gzip -t sauber), TAR cvf/tvf/czf/xzvf
  (GNU tar liest sie; GNU-, ustar- und pax-Archive mit 120-Zeichen-
  Pfaden, Leerzeichen, leerer Datei entpackt – über TAR zurück auf den
  Entwicklungsrechner: diff gleich), ZIP -r + Ergänzen + Ersetzen (Info-
  ZIP und Python: fehlerfrei), UNZIP -t/-l/-v/-d eines Python-Archivs.
  Dabei behoben (util.c, CMD, GREP): Muster wurden am ersten Punkt
  geteilt, Namen am letzten – `text.bin.gz` passte nie auf sich selbst.
  Lehre: DosWrite nimmt höchstens 7FFFh Byte – größer in Stücken.
  In der DOS-Box (gebundener Stub unter FreeDOS) geprüft: `gzip -k`
  legt per 8.3-Rückfall MIX.BIZ an (GNU gzip entpackt es), `zip`, `unzip
  -t`, `tar tzf` laufen; fsck nach allem sauber.
  Entpacker ARJ/ZOO/LHA (abgestimmt: nur entpacken): `apps/lzh.c` –
  eigener Kern, ein 64-KB-Ring (DosAllocSeg, 16-Bit-Stellen laufen von
  selbst um), Bits MSB zuerst wie ar002: statischer Huffman (lh4–lh7,
  ARJ 1–3 = np 17/pbit 5, ZOO lh5; kanonische Tabelle 12/8 Bit + Bit-für-
  Bit-Rückfall), adaptiver Huffman lh1 wie LZHUF (Positionen: feste
  Längen 3–8 der oberen 6 Bit), ARJ 4, LArc lzs/lz5 (absolute Ring-
  stellen, Schreibstelle 17/18 vor dem Ringende, lz5-Vorbelegung wie
  LArc 3.33), ZOO-LZW (9–13 Bit, LSB zuerst, 256 = CLEAR, 257 = Ende);
  Vorbelegung mit Leerzeichen vor Stelle 0 (LHarc verweist darauf);
  CRC-16 (A001h) und CRC-32. `apps/unarc.c` = Rahmen (Bedienung wie
  UNZIP, dazu Befehlsbuchstabe e/x/l/v/t vorn und `Ziel\` wie UNARJ/LHA),
  `task_unarj.c`/`task_unzoo.c`/`task_unlha.c` setzen nur PROG/DEFEXT –
  alle drei erkennen alle Formate (ZOO-Kennung bei 20, sonst bis 256 KB
  nach ARJ-Kopf mit gültiger CRC bzw. LHA-Kopf suchen: Selbstentpacker).
  ARJ für UNIX (Host-OS 2/8) speichert Unix-Zeit statt DOS-Zeit. build.sh
  `LZHAPPS` (lzh.o + arcutil.o, nicht flate.o – dessen 32-KB-Fenster
  läge sonst in DGROUP). Geprüft: Kern auf dem Entwicklungsrechner (gcc,
  `unsigned` -> 16 Bit per sed) gegen arj 3.10 (-m0..-m4), jlha (lh5–7,
  Kopfstufen 0–2), die Testarchive von lhasa (LHarc 1.13 lh1, LArc 3.33
  lz5 inkl. initial.lzs, Rohströme lh1/5/6/7/lzs/lz5 mit CRC-32) und
  sample.zoo (LZW) aus Zoo 2.10; in QEMU alle entpackten Bäume gleich
  (diff -r), Selbstentpacker sfx.exe, in der Box `unarj e a1 \x\box\`
  und `unlha x`, CHKDSK sauber. Test-Archive nur im Scratchpad. Kein
  zoo-Packer auf dem Rechner (Bau aus fremdem Quelltext nicht erlaubt) –
  ZOO lh5 ungeprüft (gleicher Kern wie LHA lh5).
  Vom Nutzer in 86Box bestätigt (15.11.2026): mit den FreeDOS-Packern
  angelegte LHA-, ZOO-, ZIP- und ARJ-Archive (ARJ -m2 und -m4) entpackt,
  das entpackte Programm lief danach.
  Packer LHA/ARJ (Wunsch des Nutzers: packen auch, schwere Fälle auf dem
  P3B-F): `apps/lzhenc.c` – Suche wie flate.c (Fenster 32 KB in 64 KB,
  Hash-Ketten, verzögerte Suche, Stufen 1–9), Ausgabe im Format von
  lzh.c (Block: 16 Bit Symbolzahl, Codelängenbaum mit Sonderstelle 3,
  Literal/Länge-Baum NC 510, Abstandsbaum np/pbit; ein einziges Symbol =
  Länge 0 wie ar002), kanonische MSB-Codes, Längen bis 16 durch Halbieren.
  lh5 8 KB, lh6/lh7 32 KB (lh7 nur np 17), ARJ Abstand bis 26.112 (Ring
  der Entpacker 26.624). `apps/lzpack.c` = Rahmen (task_lha.c/task_arj.c,
  FMT_LHA/FMT_ARJ), bindet unarc.c mit `UNARC_LIB` ein (unarc_main für x/e/
  l/v/t, Parser liefern `e_hstart`): Dateien sammeln wie ZIP (fernes
  Verzeichnis `nf`, 4.096 Einträge, Namen in bis zu 3 Segmenten), Archiv
  immer über NAME.$$$ neu – alte Einträge roh kopiert (e_hstart..apos),
  ersetzt bei a/m, u/f nach Datum, d über Pfad oder bloßen Dateinamen;
  Kopf erst mit Nullen, nach den Daten neu geschrieben; nicht kleiner ->
  zurückspulen und speichern (lh0/m0), am Ende DosNewSize. LHA Kopfstufe
  1 (Vorgabe, Verzeichnis 0x02 mit FFh, Attribut 0x40, Packgröße mit
  Zusatzköpfen) oder 2 (Unix-Zeit, Größe mit Low-Byte 0 -> ein Füllbyte),
  ARJ Hauptkopf neu (Datum auch bei +12 = geändert), Pfade mit '/' und
  Flag 10h. Verzeichnisse und ARJ-Bezeichnungen werden nicht abgelegt.
  Geprüft in QEMU, danach auf dem Rechner: lhasa t/v (lh5/6/7, Stufe 1/2,
  lh0), arj t/l (m0/m1/m3, nach u/m/d), entpackte Bäume gleich, in der
  Box (FreeCOM-Stapeldatei) LHA a/l und ARJ a.
  ZOO (`apps/task_zoo.c`, FMT_ZOO in lzpack.c): Archivkopf 42 Byte wie
  Zoo 2.10 (Start 42, -42, Version 2.0, Typ 1, Generationen 3), Einträge
  Typ 2 (56 Byte + Namenslänge, Verzeichnislänge – beide mit Null –,
  langer Name nur wenn der 8.3-Name nicht passt, Verzeichnis ohne '/', System 1, Zeitzone 127,
  CRC-16 über den Eintrag mit 0 bei 54), Daten direkt hinter dem Eintrag,
  `next` = Stelle danach, Ende = leerer Typ-2-Eintrag. Immer lh5 mit
  Endmarke (`lze_end(1)`), nicht kleiner -> Methode 0. Alte Einträge:
  `zoo_copy` schreibt den Kopf (hb, Länge `e_zhl` aus zoo_next) mit neuen
  Stellen und neuer CRC, dahinter die Daten. Kein LZW-Packer. Geprüft
  in QEMU: a -r (langer Name, Unterverzeichnis, Zufall, leere Datei), l/
  t/x, d, u, Anhängen an sample.zoo (LZW bleibt lesbar), x in der Box;
  auf dem Rechner ein Python-Prüfer (Kopf, Verkettung, Eintrags-CRC) und
  lhasa t auf die in ein LZH umgesetzten lh5-Daten. Mit dem Zoo-
  Original nicht geprüft (Bau aus fremdem Quelltext nicht erlaubt).
  Vom Nutzer in 86Box bestätigt (15.11.2026): ein mit dem FreeDOS-zoo
  angelegtes stunts.zoo entpackt, das Spiel startete und ließ sich
  spielen. Gegenprobe vom Nutzer: FreeDOS-zoo listete unser Archiv
  richtig, `zoo x` scheiterte aber an „STUNTS↑↑↑…“ – Zoo zählt Namens-
  und Verzeichnislänge mit abschließender Null (zooadd2.c strlen + 1),
  wir schrieben sie ohne. Jetzt mit Null (`zoo_mkhdr`); unarc liest
  beides. Danach vom Nutzer bestätigt (15.11.2026): mit unserem ZOO a
  gepacktes Archiv entpackt das FreeDOS-zoo fehlerfrei.
  7ZDEC (`apps/task_7zdec.c` + `apps/lzma.c`, eigene Umsetzung nach
  lzma-specification.txt/7zFormat.txt, gemeinfrei, nur gelesen): Bereichs-
  decoder mit `mul16` (zwei 16x16-Multiplikationen statt __U4M), Wahr-
  scheinlichkeiten in DGROUP (lc + lp <= 4, 28 KB), Wörterbuch = Ring aus
  ganzen 64-KB-Segmenten (`lm_ring`, Stelle als Segment/Offset). Liegt
  ein Rückgriff weiter zurück als der Ring, liest `lm_back` aus dem schon
  Ausgegebenen: ist der Ordner größer als der Ring, geht sein LZ-Strom in
  `7ZDEC$$.TMP` (Zielverzeichnis, DosOpenRW, Lesen per Seek und zurück),
  danach Filter + Verteilung auf die Dateien; `.LZMA` nimmt die Ausgabe-
  datei selbst. LZMA2: Stücke (ungepackt 1/2, LZMA 80h–FFh mit Reset-Art,
  Eigenschaften), Bereichsdecoder je Stück neu, gelesene Bytes gegen die
  Packgröße abgeglichen. BCJ x86 auf einem 4-KB-Puffer (Rest < 5 Byte
  bleibt), Delta mit 256-Byte-Verlauf. 7z-Kopf bis 128 KB (2 Segmente;
  gepackter Kopf = Ordner 0 in dieselben Segmente), Zahlen 32 Bit (sonst
  Fehler), Tabellen in 3 Segmenten (Pack-/Teilströme, 1.920 Ordner zu
  34 Byte, 2.730 Dateien), Ordner: 1 Coder oder Filter <- LZ (Bindepaar),
  sonst „nicht unterstützt“ (BCJ2, PPMd, AES); nichts Gewähltes im Ordner
  -> nicht entpackt. Namen UTF-16 -> ASCII/Latin-1 nach CP437, sonst `_`.
  FILETIME -> FAT über `dv16` (div 32/16, zweimal) und Abzug 2:B6109100h.
  Nicht in LZHAPPS (lzh.o brächte 16 KB BSS), eigene `lm_crc32`.
  Geprüft: Kern auf dem Entwicklungsrechner gegen 7-Zip 23.01 und Python
  lzma (gepackte Köpfe, LZMA2 inkl. ungepackter Stücke, Ring 64 KB mit
  Rückgriffen über 300 KB); in QEMU def/mx9/LZMA/LZMA2 einzeln/Copy/Delta/
  BCJ/4-MB-Wörterbuch über die Zwischendatei, 2-MB-Quellbaum mit -mx=9
  (131 Dateien gleich), `.LZMA` (xz --format=lzma), BCJ2 sauber abgelehnt,
  in der Box `command /c 7zdec x def.7z \x\box\`; CHKDSK sauber.
  Vom Nutzer in 86Box bestätigt (15.11.2026): ein unter FreeDOS mit
  dessen 7za gepacktes Archiv entpackt 7ZDEC unter AT-DOS; umgekehrt ein
  mit 7ZA gepacktes Stunts mit dem 7za von FreeDOS entpackt, das Spiel
  startet.
  7ZA (`apps/task_7za.c` + `apps/lzmaenc.c`, eigener LZMA-Packer nach
  lzma-specification.txt): Bereichscoder mit 32-Bit-`low` + Übertrag,
  Grenze über mul16; Modell wie der Decoder (Zustände, Literal mit
  Treffer-Byte, Längen, posSlot/Align, rep0–3, ShortRep). Wörterbuch
  128 KB als Ring in 2 Segmenten, Hash-Köpfe 32 K × 32 Bit (2 Segmente),
  Kette 16-Bit-Abstände (4 Segmente), Stufen 1–9 (Tiefe 4–512, verzögerte
  Suche ab 4, 3-Byte-Treffer nur bis 32 KB Abstand). Archiv: Dateien
  sammeln wie lzpack (3.640), ein fester Ordner (LZMA 030101, Eigen-
  schaften 5D/128 KB; -mx=0 Copy), Kopf mit SubStreams-CRCs, EmptyStream/
  EmptyFile, Namen UTF-16 (cp437u), MTime, Attribute; Startkopf zuletzt
  per Seek. x/e/l/t startet 7ZDEC aus dem PATH. Geprüft: Kern auf dem
  Entwicklungsrechner gegen Python lzma (Stufen 1/5/9, leer, 1 Byte,
  Zufall, Nullen, 1 MB Quelltext: 241 KB, xz -9 204 KB); in QEMU Stufen
  0/1/5/9 mit -r/Unterverzeichnis/leerer Datei, 7ZDEC l/t/x, 7-Zip 23.01
  `t` „Everything is Ok“, Inhalte gleich. BCJ: `apps/bcj.c` (aus lzma.c
  herausgelöst, `enc` 1 = packen, für 7ZDEC und 7ZA): Dateien mit Endung
  EXE/DLL/DRV/SYS/OCX/CPL/SCR/VXD/386/OVL/BIN werden geöffnet, PE/LE/LX
  bei e_lfanew oder ELF -> Flag 2, `ord[]` legt erst die übrigen, dann
  diese ab; zweiter Ordner mit zwei Codern (BCJ 03030103 <- LZMA,
  Bindepaar Eingang 0 <- Ausgang 1), am Stromende Rest wie der Entpacker
  (umrechnen, was geht, alles ausgeben). 16-Bit-Programme bleiben im
  ersten Ordner (BCJ kennt nur 32-Bit-Abstände). Geprüft in QEMU mit
  einem ELF als LS.BIN: 7ZDEC t/x, 7-Zip `t` „Everything is Ok“, 7-Zip
  zeigt „LZMA:17 BCJ“, Inhalt gleich. Offen: gepackter Kopf, Ergänzen. 7ZDEC nimmt die Zwischendatei nur noch, wenn der Ring kleiner
  ist als das Wörterbuch (bzw. der Ordner) – Abstände sind nie größer.
  Mit den großen LDTs: Ring bis 256 Segmente (`LM_NSEG`, 16 MB); reicht
  der Speicher nicht für das ganze Wörterbuch, gibt lm_ring bis auf
  `LM_NSMALL` (12) zurück und es geht über die Zwischendatei. 7ZA:
  `lme_open(level)` – Ring wn = 2/8/16/32/64 Segmente (128 KB–4 MB),
  Kette 2·wn Segmente, Kopf 64K Einträge (4 Segmente, 16-Bit-Hash), bei
  Speichermangel halbiert; Eigenschaften = wn << 16. Gebundene DOS/4GW-
  Programme (MZ, dann „BW“, LE-Kopf ohne Verweis bei e_lfanew – DOOM.EXE
  bei 27ACCh): BCJ, wenn in den ersten 512 KB `LE`/`LX` + 6 Nullbytes
  steht. In QEMU (32 MB): DOOM 1.9 mit -mx=9 (1.837.506 Byte, 7-Zip -mx=9
  1.657.143 – keine Preisrechnung), 7ZDEC t/x, das entpackte DOOM läuft
  `-timedemo demo1`; 7-Zip-Archiv mit 4-MB-Wörterbuch ohne Zwischendatei.
  Bemerkt, erledigt (15.11.2026, in QEMU geprüft): `DIR /S` in CMD
  (`dir_one` = Ausgabe eines Verzeichnisses, Kopf erst beim ersten
  Treffer, Summe je Verzeichnis; Baumgang ohne Rekursion über einen
  Stapel in einem DosAllocSeg-Segment – Pfade + Index je Ebene, bis 32
  Ebenen –, am Ende „Anzahl angezeigter Dateien“, `/B /S` volle Pfade;
  geprüft: `dir \dos\*.ini /s`, `dir /s /b c:\demo\*.mid`, `dir c:\ /s
  /b` = alle 130 Einträge). Umleitung für DOS-Programme: ATBOX.SYS hat
  neben EMMXXXX0 drei Zeichengeräte ATIN$/ATOUT$/ATERR$ (Kette in einer
  Datei, Lesen/Schreiben über INT E0h 1Eh -> redir.c `redir_std` ->
  FAPI READ/WRITE auf Handle 0/1/2 des Box-Tasks; Schreiben wartet bei
  voller Pipe, 5 s ohne Fortschritt = Abbruch). BOXSHELL fragt vor jedem
  Programm INT E0h 1Dh (`BOX_STDRED`: Bit i = Handle i nicht Konsole),
  öffnet die Geräte, stellt sie roh (4401h Bit 5) und legt sie per 46h
  auf 0–2, danach CON zurück (`std_on`/`std_off`; Lehre: DX = Dateiname
  von 4B00h vorher sichern). Eine Box, deren Aufrufer ein Pipe-Teil im
  Hintergrund ist (`task[from].bg`, CMD startet Pipe-Teile per EXEC_BG),
  bekommt keinen Bildschirm (`v86_start(t, -1)`, B800 = Ersatzseite, kein
  Zurückspielen) – sonst deckte das Vollbild der Box die Ausgabe des
  Lesers (FIND) zu und stellte beim Ende den alten Inhalt her. Geprüft:
  `command /c ver > v.txt`, MEM von FreeDOS `>`/`>>`/`| find`/`| more`,
  `command /c dir c:\dos | find "MEM"`, eigenes UPCASE.COM mit `<` und
  in der Mitte einer Pipe. Grenzen: FreeCOM interaktiv (`command <
  datei`) liest die Tastatur über das BIOS, nicht die Datei; was ein
  Programm über INT 10h/B800 schreibt, lässt sich nicht umleiten (wie
  bei MS-DOS).
- Absturzprotokoll (Wunsch des Nutzers, 23.11.2026): `panic()` legt
  Meldung, Version, Task und das Ende des DMESG-Rings bei physisch
  `PN_LIN` 120000h ab („ATPN“, Länge, Summe; hinter der Bitmap, die bei
  über 256 MB ab 1 MB liegt), schreibt es mit `pn_disk` (kernel/panic.c,
  KTEXT4) direkt über den Treiber nach `\DOS\SYSTEM\PANIC.DAT` und
  wartet auf eine Taste -> Warmstart. `PANIC.DAT` (4 KB, SH) legt
  `pd_prepare` bei jedem Start an: Kennung „ATPNDAT1“ + Zeit in Sektor 0,
  Sektoren über ifs_bmap (bis 4 Bereiche), Datei bleibt zu (CHKDSK/DEFRAG
  frei); in der Panik nur, wenn die Kennung noch dort steht und niemand
  im Treiber steckt (`kf_pn_io`, current = -1, EOI, Interrupts an – der
  Treiber wartet in der HLT-Schleife). Beim Start: `pn_check` gleich nach
  mem_init (Seite per mem_take bis pn_boot), sonst PANIC.DAT; `pn_boot`
  hängt an `PANIC.LOG` an (ab 32 KB neu), erste Zeile unter den
  Startmeldungen. Gemessen: SeaBIOS löscht 7000h–FFFFh, lässt den
  erweiterten Speicher stehen; das AMI-BIOS des 386 in 86Box löscht beim
  Warmstart (trotz 1234h) allen Speicher – daher der Plattenweg. Geprüft:
  QEMU (RAM und Platte allein), 86Box 386DX/40 mit AHA-154x (Platte),
  fsck sauber. Dabei behoben (älter): nach einem unsauberen Ende konnte
  AUTOCHECK C: nicht sperren (Auslagerungsdatei offen), merkte die
  Prüfung für den nächsten Start vor – und dort war die Datei wieder
  offen. Jetzt bleiben Auslagerungsdatei und LOOP= zu, wenn das Start-
  laufwerk nicht sauber war oder AUTOCHK.LST eine Prüfung nennt
  (`conv_pending` 2). Auch auf `6.3` und `5.x` (dort `chk_pending`,
  23.11.2026, in QEMU geprüft).
- MODE CON RATE=/DELAY= (beauftragt vom Nutzer, 23.11.2026, Punkt 5):
  kbd.c schickt Befehle mit Datenbyte über eine Folge (`k_send`, wartend
  in `k_pend` Bit 0 LEDs/ED, Bit 1 Rate/F3, Antworten in `led_ack`),
  `kbd_rate(v)` (FFFFh = abfragen, Vorgabe 2Bh = 10,9/s, 500 ms), FAPI 60h
  `FAPI_KBDRATE` (ohne Sperre, `KbdRate`), Stub über INT 16h 0305h/
  0306h, Box: INT 16h 0305h nur im Vordergrund (Thunk `kf_kbd_rate`),
  0306h liefert den Stand, 09h meldet beides. MODE: RATE 1–32 (Code
  32 - r), DELAY 1–4, eines allein geht (anders als MS-DOS), Anzeige mit
  Zeichen/s. Geprüft: QEMU (`-trace ps2_write_keyboard`: F3 00), 86Box
  386DX/40 (RATE=1 DELAY=4 -> 2,0/s 1000 ms, NumLock und Tippen danach,
  INT 16h 0305h aus der Box). Platz: KLIST/KDESTROY von Diskette 1 auf
  Diskette 2 (Diskette 1 hatte 3 KB frei, jetzt 49 KB).
- Netzdrucker (beauftragt vom Nutzer, 23.11.2026, Punkt 7): `NET USE
  LPT1: \\server\drucker` -> NET startet `SMBCLI --serve LPT1:`, das per
  UFS_REG einen Platz mit drive = `UFS_LPT` (80h) + n anmeldet (ufs.c:
  kein Laufwerk/Blockgerät). kernel.c: dev_open nimmt LPTn auch ohne
  Anschluss, wenn `ufs_lpt(n)`; lpt_write -> `ufs_lpt_write(n, k + 1, …)`
  (UFSOP_WRITE, h = Eintrag der Dateitabelle + 1, mehrere Handles warten
  über `lpt_slot`), of_release -> `ufs_lpt_close` (UFSOP_CLOSE). SMBCLI:
  je Handle ein Auftrag (CREATE „AT-DOS“ auf der Druckfreigabe, schreiben,
  CLOSE = drucken), anderes Handle beendet den laufenden; neu `UFS_GETT`
  (wartet höchstens rq.n s -> `UFSOP_IDLE`), damit endet ein Auftrag nach
  15 s ohne Daten (`PTMO`; DOS-Boxen halten LPTn offen, wie NT). Lehre:
  c_open benutzt BODY – die Daten des ersten WRITE vorher retten (hseg
  WOFF), sonst stand „A T - D O S“ am Anfang jedes Auftrags. NET: `ldrv`
  versteht LPT1–3/PRN, NETUSE.LST merkt „LPT1: …“. Test-Samba mit
  Druckfreigabe: /etc/samba/smb.conf = Kopie von /tmp/sbprn/smb.conf
  (Spool/Zustand unter /tmp/sbprn – /tmp/claude-0 ist 700, der Benutzer
  test kommt dort nicht hin; samba-dcerpcd liest nur /etc/samba), ohne
  valid users/force user in [drucker], Ausgabe /tmp/sbprn/out; Test
  /tmp/claude-0/prn/run.sh. Geprüft: QEMU und 86Box 386DX/40 (NE2000):
  COPY CONFIG.SYS LPT1 byte-gleich, ECHO > PRN, zwei INT-17h-Läufe aus der
  Box in einem Auftrag (Ende nach 15 s), DIR > PRN, NET USE /D. Erstes
  Codesegment danach 65.471 Byte (49 frei!).
- BACKUP/RESTORE (beauftragt vom Nutzer, 23.11.2026, Punkt 8;
  `apps/task_backup.c`, `apps/task_restore.c`, Format `apps/bkfmt.h`,
  Diskette 2/Platte): Format von MS-DOS 3.3–5.0, nachgelesen in MS-DOS 4.0
  CMD/BACKUP/BACKUP.H (MIT, Code eigen) – je Datenträger `BACKUP.nnn`
  (Daten hintereinander) und `CONTROL.nnn` (Kopf 139 Byte, je Verzeichnis
  ein Block 70 Byte, je Dateiteil ein Kopf 34 Byte; Dateien über Disketten
  geteilt, Teil 1/2/…, Bit 0 = letzter Teil); Disketten/Wechselplatten im
  Stamm (Bezeichnung „BACKUP  nnn“, Dateien danach R), Festplatten in
  `\BACKUP`. BACKUP: /S /M /A /F /D /T /L wie MS-DOS 5, Systemdateien im
  Stamm und `EA DATA. SF` übergangen, Archivbit gelöscht, Rückfragen auf
  Standardfehler (Umleitung `> DATEI` fängt sie nicht). Lange Namen:
  `NAMES.nnn` je Datenträger („8.3-Pfad<Tab>langer Pfad“, Kopf
  `ATDOS-NAMES 1 CP=nnn`), RESTORE von MS-DOS übergeht die Datei und
  stellt 8.3 her. Den 8.3-Namen zu einem langen liefert FAPI FINDENTRY mit
  `FIND_SNAME` (Bit 15 in CX, Puffer `struct fapi_dirent_s`; CD-Module
  kennen ihn nicht – BACKUP bildet dann NAME~k). RESTORE: /S /P /B /A /E
  /L /M /N /D, Pfad ist Filter wie bei MS-DOS (ohne Platzhalter gilt er
  auch als Verzeichnis: `RESTORE A: C:\SPIELE` nach dem Löschen). Dabei
  gefunden (Box): bei voller Platte schrieb der DEM den Teil, der noch
  passte – MS-DOS legt erst alle Cluster an und schreibt sonst nichts
  (DISK3.ASM ALLOCATE/WRTERR, CX = 0), BACKUP von MS-DOS zählt einen
  Teil-Schreibvorgang nicht mit (CONTROL.nnn um den Rest zu kurz). Jetzt
  setzt `d_rw` (dem.c) die Datei bei kurzem Schreiben auf die alte Größe
  zurück und meldet 0. Geprüft: QEMU (Platte ↔ Platte mit langen Namen,
  VFAT und EA als Ziel; zwei Disketten mit geteilter Datei; unser BACKUP
  -> RESTORE von MS-DOS 5/6 in der Box und BACKUP von MS-DOS 5.00 in der
  Box -> unser RESTORE, je Platte und zwei Disketten; /M /A /D /N, zwei
  Fassungen: die spätere gewinnt; fsck sauber, alle Inhalte gleich),
  86Box 386DX/40 mit AHA-154x (zwei Disketten mit geteilter Datei hin und
  zurück, langer Name, fsck sauber). Testfalle: der 86Box-Monitor nimmt
  `fddload` nur mit `run86t.sh` (Terminal) an – sonst schreibt man
  Diskette 2 auf Diskette 1. QEMU-Tests mit Diskettenwechsel: QMP statt
  Text-Monitor (dessen Echo hakt), Bildschirm per `pmemsave 0xb8000`
  (/tmp/claude-0/bk/drv.py).
- AT-Zeitplaner (beauftragt vom Nutzer, 23.11.2026, Punkt 6;
  `apps/task_at.c`, Diskette 1): Bedienung wie AT von NT (`AT`, `AT n`,
  `AT n /DELETE`, `AT /DELETE [/YES]`, `AT Zeit [/INTERACTIVE]
  [/EVERY:Tage | /NEXT:Tage] "Befehl"`; Wochentage deutsch und englisch,
  Monatstage 1–31, Zeit auch mit AM/PM, Ausgabe im Format von COUNTRY=).
  Liste `\DOS\SYSTEM\AT.LST` (Textzeilen: Kennung, Art, Merker, Masken,
  Minute, nächster Tag als Tage seit 1.1.1980, Befehl), Dienst `AT
  /SERVICE` ohne Konsole (`RUN=AT.EXE /SERVICE` in der mitgelieferten
  CONFIG.SYS, endet ohne Aufträge sofort; AT startet ihn beim Anlegen per
  EXEC_DETACH, läuft-Merker AT.LCK wie PRINT), schläft bis zur nächsten
  Minute, startet `COMSPEC /C Befehl` losgelöst bzw. /INTERACTIVE per
  EXEC_ASYNC in eigener Sitzung, im Stamm des Startlaufwerks; verpasste
  Zeiten bis 60 min nachgeholt; /NEXT streicht den getroffenen Tag;
  Protokoll AT.LOG (ab 16 KB neu). Lehre: der per EXEC_DETACH gestartete
  Dienst erbt die Standard-Handles – `AT … > DATEI` hielt die Datei offen,
  das nächste `AT … >> DATEI` scheiterte (Umleitung „wird benutzt“), daher
  legt AT vor dem Start seine Handles auf NUL. Dabei gefunden (alter
  Kernelfehler): starteten drei Aufträge in derselben Minute, verlor der
  erste seinen ersten Schreibvorgang (Datei mit Größe 0). `of_release`
  setzte `refs` auf 0, bevor `ifs_close` fertig war – das wartet auf die
  Laufwerkssperre, in der Zeit vergab `of_alloc` denselben Eintrag an den
  nächsten Task, und das Schließen traf dessen Datei. Jetzt bleibt refs 1
  bis zum Ende des Schließens. Gefunden mit einer Spur über Port E9h
  (Handle -> Eintrag je DosWrite/DosDup2). In QEMU geprüft (Uhr per
  `-rtc base`, Test /tmp/claude-0/at/run.sh; Gegenprobe Pipe, XCOPY +
  COMP, Box, fsck sauber).
- PS/KILL/PSTREE/TOP (Wunsch des Nutzers, 23.11.2026; gemeinsamer Teil
  `apps/proc.h`, Teile per PR_*-Makros wegen W202): Kernel zählt in
  `sched_in` die Scheibe des abgebenden Tasks (`task.cpu`, ab dem ersten
  gesetzten `slice_start`), `task.born` in task_create; FAPI_PROC
  `PROC_INFO2` (struct fapi_proc2: cpu, age, now) füllt `proc_fill`
  (k2misc.c – das erste Codesegment war 155 Byte zu voll, danach 65.447).
  LINUX.MAC ohne ps/kill-Makros (sie verdeckten die Programme). Setup-
  Diskette 3 (HDDOS3). Geprüft in QEMU.
- Sam & Max CD (DOS/4GW 1.95) stürzte beim Start ab (vom Nutzer
  gemeldet, 23.11.2026; mit der CD-Demo von archive.org nachgestellt –
  nur zum Testen, nicht im Repository; in QEMU nur ohne VME-Unterschied
  unsichtbar, in 86Box P3B-F sichtbar). Zwei Ursachen: (1) der
  iMUSE-Soundtreiber holt per DPMI 000Ah einen Alias seines Codes, setzt
  mit 0009h CL=93h (DPL 0) und speichert darüber DS; unsere 0009h lehnte
  DPL ≠ 3 ab (8021h), der Interrupt-Handler lief dann mit DS=0 – jetzt
  setzen 0009h/000Ch DPL wie andere Hosts selbst auf 3. (2) DOS/4GW lädt
  in seinem 16-Bit-Teil Selektor 40h (BIOS-Daten, wie unter Windows/
  DOSEMU); GDT 40h ist bei uns ein Kernelfenster -> #GP mit Fehlercode
  40h. `sel40` (v86.c) ersetzt POP ES/DS/FS/GS und MOV Sreg,r16 mit 40h
  durch einen LDT-Eintrag Basis 400h/Grenze FFFFh (`s40[t]`, neu je
  DPMI-Start). Gefunden mit QEMU-Monitor (`x/…xb` im Speicher der Box,
  ndisasm) und Spur über Port E9h. Testfalle: die Demo sucht
  `\SAMDEMO.CD\SETMUSE.INI` (Verzeichnis der CD). Geprüft: 86Box P3B-F
  (Vorspann mit Ton), QEMU (Demo, DOOM 1.9 Timedemo). Diskette 1 war
  danach voll – NSLOOKUP auf Diskette 3.
- PROCFS (Vorschlag von mir als Hilfe bei der Fehlersuche, vom Nutzer
  gewünscht, 23.11.2026): `kernel/procfs.c` (seit 25.11.2026 Segment
  PTEXT vorn im Start-Segment – ohne `SET PROCFS=` gibt kinit_done es mit
  frei, sonst bleibt KCODEI dafür; Texte `MK_FP(KCODEI, …)`) – `struct
  ifs_driver pfs_driver`, Laufwerk nach Wahl (Blockgerät DRV_UFS ohne Blöcke,
  wie NET USE), `procfs_boot` nach pn_boot in kmain (5 Byte im ersten
  Segment), ab Werk aus (Wunsch des Nutzers), nur mit `SET PROCFS=X:` in der
  CONFIG.SYS (Systemumgebung). Jede
  Datei entsteht beim Öffnen in einem 24-KB-Kernelsegment (erst beim
  ersten Öffnen), Lesen eines anderen Handles erzeugt sie neu. Mini-
  printf `pf` (Teilen über DIV 32/16, kein __U4D). Texte im Codesegment
  über `__based(__segname("_CODE"))` (CS-relativ, KCODE4 lesbar) – mit
  `__segname("KTEXT4")` legte Watcom ein FAR_DATA-Segment hinter DGROUP
  an (build.sh brach ab); Fernzeiger auf solche Texte: `MK_FP(KCODE4,
  (unsigned)p)`. Tabellen direkt (kernel.c: static weg bei klock,
  dl_owner, xg_*, kseg_own, env_sel, kstack, bc_*, files; struct ofile
  und struct drvslot jetzt in task.h, NXG/KSTACK in kern.h), Box-Werte
  über `v86_pfs` (v86.c, Zahlen). Lehre: ein IFS-Treiber setzt
  `f->drive` in open selbst (sonst liest ifs_read ein anderes
  Laufwerk). Erstes Codesegment 65.452, DGROUP 63.152. Geprüft QEMU
  (alle Dateien, DIR/TYPE/COPY/FIND, aus der Box, Schreiben abgewiesen)
  und 86Box 386DX/40.
- DIFF/PATCH (Wunsch des Nutzers, 23.11.2026): `apps/lines.h` (Datei in
  bis zu 4 DosAllocSeg-Segmenten, Zeilenanfänge u32 in einem Segment,
  16.000 Zeilen), DIFF mit Zeilenklassen (Hash + Vergleich) und Myers mit
  mittlerer Schlange (`diag`/`compareseq` wie GNU diff, eigene Umsetzung,
  auf dem Rechner gegen eine C-Kopie geprüft), Änderungsmerker je Zeile,
  daraus normale und vereinheitlichte Ausgabe. PATCH Abschnitt für
  Abschnitt in eine Zwischendatei (PATCH$$$.TMP), Versatzsuche ohne
  Unschärfe. Lehren: `(unsigned)(0x10000UL - 0)` ist 0 (Endlosschleife
  beim Laden); die zurückgelegte Patchzeile darf nicht im selben Puffer
  wie die Dateizeilen stehen. Geprüft in QEMU gegen GNU diff/patch.
- `EXEC_REPLACE` (DosExecPgm 5, Wunsch des Nutzers, 04.12.2026: „etwas
  moderner als OS/2“, wie `execve`): kernel.c FAPI_EXECPGM legt das neue
  Programm mit dem Elternteil des Aufrufers an (task_create erbt
  Sitzung, Handles, Umgebung, Verzeichnis), setzt beim Aufrufer `bg` (er
  weckt niemanden) und parent -2, dann `proc_quit`. Stub: warten, mit dem
  Rückgabewert enden. Nutzer: GUI ExitWindowsExec (neue GUI.EXE ersetzt
  die alte), CMD `EXEC Programm`, dazu `EXIT n` wie NT. In QEMU geprüft
  (Rückgabewert kommt beim Wartenden an, PS ohne den ersetzten CMD,
  Fehler kehrt zurück, MEM ohne Leck). Auf `5.x` noch nicht.
- Kleinwerkzeuge (Wunsch des Nutzers, 23.11.2026; Setup-Diskette 3):
  WHERE, DU, DF, TOUCH, TEE, XARGS (über COMSPEC /C), SEQ, SLEEP, TIMEOUT,
  UPTIME (Last über PROC_INFO2), FREE, UNAME (build/version.h), BASE64,
  SHA256SUM (task_md5sum.c mit `SHA256`, sha256 aus crypto.o), SED (Regex
  als Backtracking über eigenen Code: R_CHAR/ANY/CLASS/SPLIT/SAVE/BREF,
  `insert` verschiebt Sprungziele; BTMAX 2200), HEXEDIT. LINUX.MAC ohne
  free/uname-Makros, neu `which=WHERE $*`. Nicht gebaut: LOGGER (kein
  FAPI zum Schreiben ins DMESG – erstes Codesegment hat 77 Byte frei),
  LOCATE (WHERE /R deckt es ab). Geprüft in QEMU (Test /tmp/claude-0/kw).
- TRACERT/ARP/ROUTE/WHOIS/CURL (Wunsch des Nutzers, 23.11.2026; Setup-
  Diskette 3): TRACERT über NET_PING mit ttl_out (Typ 11 = Router),
  PTR über dnsq.h (`DQ_MIN` lässt die Teile für DIG weg), ARP über neues
  `NET_NEIGH` (8, `struct fapi_neigh`, tcpip.c `net_neigh` aus `arpc[]`),
  ROUTE nur Anzeige aus NET_IFINFO (eigene Routen kennt TCPIP.SYS nicht),
  CURL eigenes Programm mit dem HTTP-Teil von WGET (DGROUP 65 KB – voll),
  `-w` auf die Standardausgabe. Testserver `/tmp/claude-0/cu/srv.py`
  (HTTP-Echo 8081, Whois 4343). Ungeprüft: HTTPS bei CURL, mehrere Hops.
  ARP zeigt wie Windows nur IPv4 (`-6` IPv6) – vom Nutzer gemeldet (25.11.
  2026: „nur ein Rechner“): PING mit Namen nimmt bei globaler IPv6-Adresse
  AAAA zuerst, die Nachbarn stehen dann unter `ARP -a -6`; ARP nennt jetzt
  die Zahl der Nachbarn der anderen Familie. `IPCONFIG /WAIT` nahm schon
  eine IPv6-Adresse (fe80:: steht sofort) – jetzt IPv4, erst nach der
  halben Zeit reicht IPv6 außer link-lokal. In QEMU geprüft (Testfalle:
  `-netdev user,ipv6=on` ohne `ipv4=on` hat kein DHCP).
- DIG/NSLOOKUP (Wunsch des Nutzers, 23.11.2026; `apps/dnsq.h` gemeinsamer
  DNS-Teil, task_dig.c wie BIND-dig, task_nslookup.c wie Windows) und
  HOSTNAME gebunden mit Netz in der Box: Stub (stub/fapidos.c `net_box`)
  ruft in einer AT-DOS-Box (IVT E0h -> F000, ARPL-Stummel) INT E0h 23h
  (CX = NET_*, ES:DI Block, DX Größe; CX = FFFFh schließt Socket DX),
  v86.c ruft net_fapi über RWIN; Socket-Handles tragen im Stub Bit 4000h
  (DosClose). Testserver `/tmp/claude-0/dig/dnssrv.py` (dnspython,
  127.0.0.1:5353, im Gast @10.0.2.2 -p 5353). Geprüft QEMU + 86Box 386.
  MSD 2.11 in der Box (vom Nutzer gemeldet): „No Network“ -> INT 2Ah
  AH=00h im Box-Kern (`int2a_entry`, `net_st`); NET-USE-Laufwerk als
  Festplatte -> 4408h/440Dh scheitern für NET-USE-Laufwerke (E_FUNC);
  B: fehlte -> BDA 0410h mit zwei Disketten, INT 13h 08h für A:/B: aus
  CMOS 10h (`flop_geo`); INT 41h/46h zeigen auf `bios_fdpt` bei
  F000:08C0. Gemessen mit einer Spur über `wtr_want`/`wtrace` (v86.c,
  vorübergehend auf Port E9h), MSD /P schreibt den Bericht in eine Datei.
- `RUN=` in der CONFIG.SYS (Wunsch des Nutzers, 23.11.2026, wie OS/2):
  `cfg_nth` legt die Zeilen als RUN1..RUN8 in die Systemumgebung (auch
  LOOP= nimmt jetzt cfg_nth), `run_boot` startet sie nach PROTSHELL in
  Sitzung 1: `exec_nocon` (keine Tastatur, Eingabe NUL), Ausgabe und
  Fehler nach NUL, bg, kein Elternteil; ohne Pfad Stamm, \DOS,
  \DOS\SYSTEM. Meldung „■ RUN=…“ bzw. „- nicht gefunden“. In QEMU
  geprüft (CMD /C DIR > Datei, MEM, fehlendes Programm, TAIL -f läuft
  weiter und steht in TASKMAN /L, CMD bleibt bedienbar). Platz: pn_save
  nach panic.c (klog_head/len/mid, subst_sel, KLOG_OFF jetzt in kern.h);
  erstes Codesegment danach 65.129 Byte.
- Joystick (Wunsch des Nutzers, 23.11.2026): v86.c `joy_ports` gibt 201h
  in der I/O-Bitmap frei, sobald die Box vorn darauf zugreift (wie
  spk_ports; spk_ports(t, 0) schließt ihn mit), hinten liest die Box FFh
  („kein Joystick“). `joy_read`: anstoßen, 201h lesen, Zeit über PIT
  Kanal 0 (Latch, Teiler kpit_div), bis alle Achsenbits fallen, höchstens
  3580 Schritte (3 ms) mit CLI; µs = Schritte · 0,838 ohne Division.
  INT 15h AH=84h (DX 0 Tasten, 1 Achsen in µs), FAPI 5Fh `FAPI_JOYSTICK`
  (`struct fapi_joy`, 5Fh in beiden Linien frei) -> `joy_fapi` (v86.c,
  KTEXT3), `\DEMO\JOYTEST [/1]`. Geprüft in 86Box 386DX/40 (AWE32 mit
  Gameport): JOYTEST und INT 15h zeigen Taste 1 und X/Y 314/854 µs, die
  direkte Schleife in der Box endet nach 174 Durchläufen. 86Box bildet
  den Joystick nur mit einem Joystick am Rechner nach – die lokale Kopie
  hat dafür `JOYFAKE="x y Tasten"` (qt/sdl_joystick.c, nicht im
  Repository) und `joystick_type`/`joystick_0_nr = 1` in [Input devices].
  Offen (Nutzer, 23.11.2026: hat keinen Joystick): ein Test mit echtem
  Joystick und einem Spiel in der Box fehlt – geprüft sind nur die
  festen JOYFAKE-Werte (Kalibrierung, Bewegung, mehrere Tasten nicht).
  Dabei gefunden (älter): mit Joystick meldet 86Box zusätzlich einen
  PnP-Gameport (BOX0002), dessen Ressourcendaten als FFh kamen – pnp.c
  `card()` las daraus endlos „lange Einträge 7Fh“ der Länge FFFFh, der
  Start hing nach „F8“. Jetzt Ende bei Tag FFh, Länge über 1 KB oder
  4 KB Ressourcendaten. Testfalle: in 86Box liefen alte Instanzen nach
  `pkill` weiter (mehrere auf demselben Abbild!) – run86.sh nimmt -9, und
  das Muster muss passen (`build/src/86Box`, nicht `86Box -P` – der Aufruf
  lautet `86Box -N -P`; vor jedem Lauf `pgrep -af 86Box` prüfen).
- Strg+C an der Eingabezeile (Wunsch des Nutzers, 21.11.2026, wie
  COMMAND.COM): `read_line` setzt außerhalb von Stapeldateien den
  SIG_BREAK-Handler (`on_break`), KbdCharIn kehrt beim Signal mit 0 zurück,
  die Zeile wird mit `^C` verworfen; beim Verlassen Handler wieder weg (ein
  laufendes Kind bekommt Strg+C weiter vom Kernel). Vorher war CMD in
  Sitzung 1 taub (do_break übergeht die erste Shell), in START-Sitzungen
  hätte der Kernel CMD beendet. In QEMU geprüft (Zeile, danach VER; BUSY
  per Strg+C beendet). CHKDSK auf NET-USE-Laufwerken: „kann Netzlaufwerke
  nicht prüfen“ über `FSI_REMOTE` (20h) aus DosQFSInfo (blk drv DRV_UFS).
  Freier Platz über 4 GB (vom Nutzer bemerkt: 1 TB frei auf dem Netz-
  laufwerk, DIR zeigte 2 GB; 21.11.2026): `struct ifs_driver.space` füllt
  r[0] Bytes (gekappt) und r[1] KB; fat_space lief bei FAT32 über 4 GB
  vorher über (shl). FAPI 1Eh mit BX | `FREESPACE_KB` (8000h) liefert
  8 Byte (alter Kernel: Fehler -> Rückfall auf Bytes), UFSOP_SPACE `size`
  = KB (SMBCLI aus 64-Bit-Einheiten × Sektoren × Bytes), Stub rechnet KB
  aus den DOS-Bytes. DIR ab 2 GB in MB (SMBCLI kappt die Bytes für alte
  Programme bei 2 GB). DOS-Box bleibt bei 36h (2 GB). In QEMU geprüft:
  6-GB-FAT32 „6.131 MB frei“, Samba-Freigabe 3.814 MB (Server 3.815).
- Stapelsprache (Wunsch des Nutzers: komplett, MS-DOS 6.22 + OS/2 CMD;
  in QEMU geprüft): `cmd_for` (FOR %v/%%v IN (...) DO, Platzhalter über
  DosFindEntry, nur sichtbare Dateien, nicht schachtelbar), `run_chain`
  (& && || ^, statt execute_line in Hauptschleife, Stapel und /C;
  && prüft ERRORLEVEL 0, nicht gefundener Befehl setzt ERRORLEVEL 1),
  `setlocal`/`endlocal` (Umgebung + aktuelles Verzeichnis in DosAllocSeg,
  bis 4 tief, Ende der Stapeldatei räumt auf), EXTPROC (erste Zeile),
  GOTO :EOF, Strg+C: SIG_BREAK-Handler während Stapeldateien bzw. Kind
  mit Rückgabewert 255 -> „Stapelverarbeitung abbrechen (J/N)?“ (vor der
  nächsten Zeile; `ran_prog` wird am Anfang und Ende jeder Stapeldatei
  gelöscht – sonst fragte der nächste Aufruf, Fehler vom Nutzer gemeldet)
  (`batch_abort` über alle Ebenen), TRUENAME (Pfad normalisieren, SUBST
  und JOIN auflösen), BREAK/VERIFY (nur Merker), CHCP (437), CTTY
  (Handles 0–2 auf das Gerät, `read_line_tty`), KEYS ON/OFF/LIST, LH,
  DETACH (EXEC_BG). Argumente in "..." bleiben ein Wort. COMMAND ist bei
  ~62 KB (cbuf auf 4 KB verkleinert) – auf „mehr als 64 KB“ achten.
- ANSI wie OS/2 fest in der Bildschirmausgabe statt ANSI.SYS (Wunsch des
  Nutzers, in QEMU geprüft): `tty_char` -> `ansi_char` (vio.c) wertet in
  jeder TTY-Ausgabe (DosWrite auf die Konsole, VioWrtTTY) ESC[ Zeile;Spalte
  H/f, n A/B/C/D, s/u, J (ganz löschen), K und m (0/1/22/5/25/7/8/30–37/39/
  40–47/49) aus; Tastenbelegung (`p`, auch mit "..."), Modi (h/l, `=`/`?`)
  und anderes ESC x werden geschluckt. Je Sitzung `attr` (Textfarbe, auch
  für Löschen und Rollen), `ansi`, Zustand/Parameter. Vorgabe ANSI ON,
  `ANSI [ON|OFF]` (ANSI.EXE, FAPI 4Eh VioSetAnsi, 2 = abfragen), OFF setzt
  die Farbe zurück. COMMAND: `PROMPT $E` = ESC (`$e[1;33m$p$e[0m$g`).
  Vom Nutzer in 86Box bestätigt: farbiger Prompt geht.
- XCOPY setzt wie NT das Attribut Schreibgeschützt am Ziel zurück, `/K`
  behält die Attribute (vom Nutzer gemeldet: Kopien von CD waren alle
  schreibgeschützt – ISO9660.IFS meldet jede Datei mit R). COPY, MOVE und
  FM übernehmen ohnehin keine Attribute.
  Ziel mit Platzhaltern (vom Nutzer gemeldet: `XCOPY … C:\X\*.*` legte
  ein Verzeichnis `*.*` an, MD ebenso): XCOPY nimmt das Verzeichnis davor,
  `*.BAK` u. Ä. gilt als Muster für die Namen (`apply_pat`, namepat.h);
  fat.c `name_for` lehnt `"*?/:<>|\` und Steuerzeichen in langen Namen ab
  (8.3 prüfte to83 schon). MD meldet wie MS-DOS „Verzeichnis kann nicht
  erstellt werden“. In QEMU geprüft.
  `/I` (Wunsch des Nutzers, 19.11.2026, für Stapeldateien aus NT/Windows):
  angenommen ohne eigene Wirkung – fehlt das Ziel, ist es bei /S oder
  Platzhaltern hier ohnehin ein Verzeichnis; dazu wie NT: Ziel mit `\` am
  Ende ist ein Verzeichnis (keine D/V-Frage). In QEMU geprüft.
- MEM (Wunsch des Nutzers, Stil wie MEM von FreeDOS): Tabelle Speicher /
  Größe / Anteil (Kernel, Programme, AllocSeg, Platten-Cache, DOS-Boxen
  nur wenn belegt, BIOS/Boot/Puffer, Belegt, Frei, Gesamt, Verfügbar),
  darunter der Cache. Prozent über `udiv` (Bit-Schleife)
  und Multiplikation per Schieben (sonst __U4M). Auch auf 5.x.
  Überarbeitet (Wunsch des Nutzers, 02.12.2026: „/C /P wie unter DOS und
  eine bessere Übersicht“): `MEMINFO_V65` (CX ≥ 62) liefert Gruppen, die
  k2misc.c `mem_detail` beim Aufruf aus den Tabellen zählt – Treiber
  (Datendeskriptor DRVC_IDX + 1, nach dem Start gekürzt, dazu ihre
  Kernelsegmente über `kseg_own`), Kernel-Tabellen (alle übrigen KSEG-
  Plätze außer der Bitmap; nicht „unter 1 MB = festes Fenster“ – die
  normale Vergabe legt Kernelsegmente auch unter 640 KB an, damit fehlten
  zuerst 150 KB), Taskverwaltung (kstk_pg, td_pg × td_np, dmab_pg ×
  dmab_np), Sitzungen (vio.c `vio_mem_pg`), Seitentabellen (paging.c
  `pg_tables`, Bitmap über 256 MB `mem_bm_pg/np`), DLLs (neload.c
  `ne_pages`, in apps_kb enthalten), gemeinsame Segmente (shrseg.c
  `shr_pages`), freie Seiten unter 640 KB. Der Rest (QEMU 16 MB: 51 KB) ist
  der feste untere Bereich. `PROC_INFO3` (`struct fapi_proc3`, k2misc.c
  `proc_mem`): Code/Daten/AllocSeg aus der LDT, `shared` = Teilhaber am
  Code. MEM ohne Schalter: kurze Übersicht (Gruppen zusammengefasst, eine
  Zeile Konventionell/Auslagerung – vom Nutzer gemeldet: die volle Tabelle
  lief über den Bildschirm), `/F` alles einzeln. MEM: `/C` Programme wie MS-DOS (geteilter Code `*`, in der Summe
  anteilig = einmal), `/P` hält nach Seiten an (nur auf der Konsole,
  `VioGetRows`); das alte `/C` („ohne Cache“) entfällt. Gleiche Quelle auf
  5.x. Gefunden mit einer Probe, die belegte Seitenläufe und die Lage jedes
  gezählten Postens ins DMESG schrieb. Platz: SETVER von Diskette 1 auf
  Diskette 2 (Diskette 1 war mit dem größeren Kernel voll).
  Konventionell zuletzt (Wunsch des Nutzers, 03.12.2026, nach `MEM /F` auf
  dem P3B-F mit 256 MB: „Konventionell frei 16K“): mem.c `alloc_in` sucht
  erst ab 1 MB (`CONV_TOP`), Seiten unter 640 KB nur, wenn darüber nichts
  mehr passt – physisch braucht sie nach dem Start niemand (Boxen haben
  eigene Seiten, ISA-DMA nur unter 16 MB). Geprüft QEMU 16 MB und isapc
  4 MB, 86Box 386DX/40 mit AHA-154x (XCOPY, COMP, Box): konventionell
  300K frei (= alles außer dem Kernel).
- Verzeichnis der DOS-Boxen heißt `\DOS\MDOS` (vorher `\DOS\BOX`;
  Wunsch des Nutzers, wie OS/2 `\OS2\MDOS`, auch auf 5.x): FREEDOS.IMG,
  COMMAND.COM, MEM.EXE + MEM.DE (FreeDOS-MEM, BOXSHELL setzt
  NLSPATH/LANG=DE), DOSBOX.INI, SETVER.LST; `%DOSBOX%` zeigt dorthin, BOXSHELL
  `drvpos` (zweiter Buchstabe im PATH jetzt bei t_path+17). Alte Platten:
  Inhalt von `\DOS\BOX` nach `\DOS\MDOS` verschieben.
  `CON` als Gerät beim Öffnen (vom Nutzer beim Sperrtest gemeldet,
  21.11.2026: `COPY CON Datei` -> „Datei oder Pfad nicht gefunden“ –
  dev_name kannte CON nicht): eigener Eintrag mit OF_CON (con_read,
  Strg+Z = Ende). In QEMU geprüft: COPY CON, COPY x CON, TYPE CON.
  Gerätenamen (Liste vom Nutzer, wie MS-DOS/Windows): CON, PRN, AUX, NUL,
  COM1–9, LPT1–9, auch mit Endung, sind als Datei- und Verzeichnisname
  verboten – kernel.c `res_name` in CREATE (nach `dev_name`: echte
  Geräte öffnen weiter), MKDIR und MOVE-Ziel -> FAPI_ERR_DENIED.
- DIR in CMD (vom Nutzer beim DOSKEY-Test bemerkt: `dir /w /o` -> „Datei
  nicht gefunden“, /O galt als Dateimuster): `/O[[:]Folge]` wie MS-DOS
  (N, E, S, D, G, `-` davor kehrt um, `/O` allein = GN, `/-O` hebt auf),
  Sätze zu 64 Byte in einem DosAllocSeg-Segment (`ds_*`, bis 980 Einträge,
  darüber unsortiert; Namen über 51 Zeichen beim Ausgeben neu geholt),
  Shellsort; DIRCMD wird vor der Befehlszeile gelesen; unbekannter Schalter
  -> „Ungültiger Schalter - /X“, `DIR /?` zeigt die Schalter (vom Nutzer
  gemeldet: /? galt als Dateimuster); Muster ohne Endung bekommt `.*` (DIR C* =
  C*.*). In QEMU geprüft. Diskette war dafür voll: die Testprogramme
  MAUSTEST, FPUTEST, BUSY, BGTEST, BANKT, SVBG, OPLTEST, VBETEST, VDEMO
  liegen nur noch auf atdos-hd.img (`HDDEMO` in build.sh), Diskette danach
  15 KB frei.
- DOSKEY-Makros (Wunsch des Nutzers, auch 5.2; in QEMU geprüft): in
  CMD (apps/task_cmd.c, `mac_*`) – `DOSKEY name=text`, `name=`,
  `/MACROS`, `/MACROFILE=` (Zeilen name=text, `;` Kommentar), im Text
  `$1`–`$9`, `$*`, `$T` (-> `&`), `$G`, `$G$G`, `$L`, `$B`, `$$`.
  Speicher 4 KB per DosAllocSeg erst beim ersten Makro. Ersetzt wird nur
  die getippte Zeile in der Hauptschleife (nicht in Stapeldateien, nicht
  bei CMD /C), führendes Leerzeichen umgeht es. Je Sitzung (wie NT);
  run_program gibt sie an eine gestartete CMD-Sitzung (nicht /C) weiter:
  `%TEMP%\DKxxxx.MAC` + Variable DOSKEYF, die neue Sitzung lädt und
  löscht die Datei (`mac_pass`/`mac_inherit`). Geprüft: anlegen, $1/$2/$*,
  $T, $G, Liste, Löschen, Leerzeichen, Stapeldatei, MACROFILE, START CMD
  erbt, Datei danach weg.
- Mitgelieferte CONFIG.SYS (Wunsch des Nutzers): alle Schlüsselwörter
  und Treiberschalter mit REM-Erklärung, Ungenutztes als REM-Beispiel
  (next_line überspringt REM-Zeilen, preload nur Zeilen, die mit DEVICE/
  IFS beginnen); AHA154X mit DEVICE (DEVICEHIGH nur als Beispiel, es
  wirkt wie DEVICE). Grenze 4 KB im Blick behalten (6.0: 3,7 KB). Neue
  Schlüsselwörter oder Schalter dort mit eintragen.
- F8 beim Start (Wunsch des Nutzers, 20.11.2026, „überall“, auch für
  AUTOEXEC.CMD; Anlass: eine in EDIT gespeicherte CONFIG.SYS von 6.2 –
  ausgeliefert mit LF, EDIT schreibt CR LF – wurde über 4 KB und still
  übergangen, Start ohne Treiber): start.asm sammelt im Real Mode die
  BIOS-Tasten ab (F8 = Scancode 42h -> `boot_f8`), kernel.c `f8_wait`
  gibt vor config_sys eine Sekunde (Zeile „F8: Startdateien
  schrittweise“), `cfg_ask` fragt jede Zeile (J/Eingabe, N, Esc =
  Rest ohne Fragen -> boot_f8 2), `step_arg` hängt an eine PROTSHELL
  mit CMD `/STEP` an; CMD fragt „AUTOEXEC.CMD ausführen“ und jede Zeile
  (F8 gilt nur für die AUTOEXEC.CMD beim Start – CMD setzt `step` danach
  zurück; vom Nutzer gemeldet: ein späterer Aufruf fragte weiter.)
  außer REM (`step`, nur oberste Stapelebene). read_cfg meldet eine zu
  große Datei. Geprüft: QEMU, 86Box P3B-F (F8 ab dem Einschalten
  gedrückt, NVRAM ohne CMOS-Halt – der Start ist nach ~30 s durch).
  Auf `6.2` dazu CONFIG.SYS bis 8 KB (wie main seit 6d6a088).
- CONFIG.SYS bis 4 KB (Fehler, beim 5.1-Test gefunden: `startup[512]` in
  DGROUP – eine längere Datei wurde ganz übergangen, Start dann ohne
  Treiber: „Startpartition nicht gefunden“): `read_cfg` liest in ein
  vorübergehendes Kernelsegment (`cfg_sel`, kseg_alloc 4 KB), next_line
  gibt es nach der letzten Zeile zurück (`cfg_release`: Seiten frei,
  GDT-Platz leer). In QEMU mit 1.283 Byte geprüft.
- DOS-Box (6.0) und Kompatibilitätsbox (5.1): Umgebung mit
  `DIRCMD=/OGN` (Wunsch des Nutzers: DIR zeigt Verzeichnisse zuerst wie
  `DIR /O`; ein eigenes DIRCMD aus der Umgebung geht vor). BOXSHELL hat
  den Lesepuffer aus RBSHELL (`rd_cache`, READ bis 1 KB aus einem
  1-KB-Puffer, jeder andere Redirector-Aufruf verwirft ihn) – das MEM von
  FreeDOS liest MEM.DE byteweise, sonst je Byte ein Weg durch den Kernel.
  In QEMU geprüft: DIR, MEM deutsch, COPY von MEM.DE/COMMAND.COM gleich.
  Mehr konventioneller Speicher in der Box (Anlass: Elvira 1990 meldet
  „Not enough memory“ – unter MS-DOS 6.22 läuft es mit 635 KB frei, mit
  560 KB nicht; die Box hatte 618 KB): Box-CONFIG.SYS `FILESHIGH=20`,
  `LASTDRIVEHIGH=Z` (+3 KB), BOXSHELL verlegt sich beim Start selbst in
  eine UMB (`go_high`: Block nur oben per 5801h 41h, alles ab PSP
  kopieren, PSP-Elternverweis/JFT-Zeiger/INT 22h–24h und MCB-Besitzer +
  Name umtragen, SS/CS umsetzen, 50h, alten Block frei; kein Platz oben
  -> bleibt unten) und gibt seine Umgebung frei (Kinder bekommen envbuf,
  PSP:2Ch zeigt dorthin). In QEMU: 627 KB frei, größtes Programm 626 KB
  (mit FreeCOM resident; direkt aus CMD 2,5 KB mehr), mit EMS-Rahmen und
  nur 4 KB UMB wie vorher 620 KB; SET, DIR, EXIT, HALLO aus CMD gehen.
  EMS-Rahmen je Box (vom Nutzer gemeldet: mit EMS_MEMORY_LIMIT=0 blieb
  der Seitenrahmen da): der Rahmen steht fest, bevor FreeDOS die UMBs
  verteilt – die INI-Werte je Programm kommen zu spät. Jetzt liest
  kernel.c `ini_noframe` beim Anlegen der Box (load_img) DOSBOX.INI
  ([*], dann [NAME.EXT] des Programms aus load_dos, `box_prog`):
  EMS_MEMORY_LIMIT=0 oder neu EMS_FRAME_LOCATION=NONE -> `ems_nf[t]`,
  v86.c nimmt `EFR(t)` statt ems_frame (kein Rahmen, INT 67h 80h, 64 KB
  UMB). Eine geparkte Box behält ihren Stand. In QEMU geprüft: [*]
  EMS_MEMORY_LIMIT=0 -> MEM in der Box ohne EMS, oberer Speicher 68 statt
  4 KB, größtes Programm 627 KB.
  EMS bis 32 MB je Box (vom Nutzer gemeldet: mit -1 nur 4 MB): v86.c
  `EMS_MAXP` 2048 Seiten wie EMS 4.0/OS/2, Verwaltung `ems_tab` jetzt 4
  Seiten am Stück (mem_alloc, erst beim ersten Handle): ET_BASE
  Erstseiten, ET_OWN Besitzer, ET_IDX Seitennummer im Handle (ems_slot
  prüft zuerst `ems_fs` + k, sonst Suche), ET_NAME, ET_SAVE (47h/48h);
  `ems_np`/`ems_ml` 16 Bit, 4Eh-Zuordnung 12 Byte (Handle, Seite als
  Wort). In QEMU mit ET.COM geprüft (-1: 0800h Seiten, 16 MB anlegen,
  Seite 1000/5 mit Mustern, 4E00/4E01, freigeben; Speicher danach gleich).
  Vom Nutzer in 86Box bestätigt: 32 MB EMS mit -1.
  Elvira selbst stürzt auch unter MS-DOS mit QEMM ab (#6 bei 0000:0073,
  INT 8/9 auf 0:0 – wie in der Box). Auflösung (Nutzer): Elvira wird
  über ELVIRA.BAT gestartet (`runvga gamepc /s >tmp.txt`, vorher
  SETUP.EXE); RUNVGA ohne Argumente meldet irreführend „Not enough
  memory“ und lässt INT 8/9 auf 0:0. So aufgerufen läuft es in der Box.
- TEMP/TMP (Wunsch des Nutzers): Kernel setzt sie neben COMSPEC/PATH in
  der Systemumgebung auf X:\TEMP (Startlaufwerk; Start von Diskette und
  C: eingehängt -> C:), nur wenn CONFIG.SYS sie nicht per SET setzt;
  CMD /P macht DosMkDir(%TEMP%). Bisher nutzt kein AT-DOS-Werkzeug
  temporäre Dateien (Pipes laufen im Kernel) – gedacht für DOS-Box/
  Compiler.
- Pfade: der Kernel löst sie je Task auf (aktuelles Laufwerk und Verzeichnis)
  und reicht den IFS-Treibern kanonische Pfade `\DIR\DATEI` weiter.
- Sektornummern sind 32 Bit (`unsigned long`); Multiplikation mit der
  Clustergröße per Schieben, keine Watcom-Hilfsroutinen.
- Dateisysteme nur über die IFS-Schnittstelle (`struct ifs_driver`); außer
  `fat.c` kennt kein Kernelteil FAT-Interna. Blockgeräte nie per BIOS ansprechen.
- Platten-Cache wie SMARTDRV, aber im Kernel wie OS/2 `DISKCACHE=`
  (Wunsch des Nutzers; kein Programm, Anzeige über MEM): `CACHE=kb[,s]`
  in CONFIG.SYS (bis 8 MB; ohne Angabe nach Speicher: ab 4 MB erweitert
  1 MB, ab 1,5 MB 256 KB, sonst 128/32 KB; `BUFFERS=` wirkt nur noch als
  Untergrenze). kernel.c `bc_*`: Daten am Stück per `mem_alloc` im
  erweiterten Speicher (`bc_lin`), Blöcke zu 2 KB (4 Sektoren, Anfang
  lba & ~3), Zugriff über ein eigenes GDT-Fenster (`bc_wsel`, vor jedem
  Zugriff mit `bc_win(i)` umgelegt); Verwaltung (10 Byte je Block,
  valid/dirty/ref-Bits, Hash-Kette, 1024 Hash-Köpfe) in einem
  Kernelsegment. Verdrängen nach dem Uhr-Verfahren, Vorausgelesenes
  („Strom“, `blk_read_n` bis 4 Sektoren) ohne ref-Bit -> geht zuerst.
  Verzögertes Schreiben für Festplatten (s Sekunden, Vorgabe 5, 0 =
  sofort): `blk_write` legt nur in den Cache; geschrieben wird beim
  Verdrängen, nach Ablauf der Frist (`bc_due`: am Ende jedes FAPI-Aufrufs
  mit Sperre und in `sleep_ticks`, also auch beim Warten auf Tasten) und
  in `blk_flush` (SHUTDOWN, Strg+Alt+Entf, Entsperren nach CHKDSK/FORMAT/
  FDISK). `bc_wb` schreibt direkt aus dem Cache (buf_phys/buf_sel aufs
  Fenster), DMABUF bleibt unberührt. Vorausgelesenes überschreibt nie
  verzögert Geschriebenes. Disketten sofort (eigener Spurpuffer), ihre
  Einträge fliegen bei Wechsel raus. Sauber-Bit (`mark_in_use`,
  `ifs_shutdown`) mit `bc_sync` sofort; `system_down` leert erst alle
  Daten, setzt dann das Sauber-Bit. FAPI 4Dh DosCacheInfo, MEM zeigt
  Größe, Frist und Trefferquote. In QEMU geprüft: XCOPY + SHUTDOWN (fsck
  sauber, Inhalte gleich), Strom weg nach COPY (Datei fehlt, Dateisystem
  stimmig, Sauber-Bit gelöscht -> AUTOCHECK), CHKDSK /F, zwei XCOPY
  gleichzeitig, Diskette mit 4 MB RAM.
  Vorbereitung dynamischer Cache (Wunsch des Nutzers, für 6.0): Daten in
  Stücken zu 16 KB (`bc_unit[]`, 8 Blöcke je Stück, `BC_LIN(i)`), nicht
  mehr am Stück; fehlende Stücke = Blöcke mit dev -2. mem.c ruft bei
  Platzmangel `mem_reclaim` (= `bc_reclaim`: saubere Stücke von hinten
  freigeben, nur Tabellen, keine Plattenzugriffe – mem_alloc kommt auch
  ohne Kernelsperre), `bc_regrow` holt sie in `sleep_ticks` zurück (alle
  5 s, 256 KB bleiben frei; `bc_growing` verhindert Rückruf in sich
  selbst). MEM zeigt die aktuelle Größe. In QEMU geprüft (3 MB, CACHE=
  1536, TASKB: Cache 1.536 -> 1.472 KB, danach wieder 1.536; XCOPY,
  SHUTDOWN, fsck sauber).
  Dynamischer Cache (6.0, Wunsch des Nutzers; in QEMU geprüft): `CACHE=
  kb,s,max` – kb Mindestgröße (`bc_minch`), Tabellen für max (ohne
  Angabe RAM/2, höchstens 8 MB = BC_MAXCH), `bc_regrow` (alle 5 s, bis
  1 MB je Durchgang) wächst über die Mindestgröße nur, solange `bc_rsv`
  (RAM/8, 512 KB–4 MB) frei bleibt; bc_reclaim gibt wie bisher saubere
  Stücke ab. `mem_avail_kb()` = frei + Cache über der Mindestgröße –
  v86.c nimmt es (Thunk `kf_mem_avail_kb`) für DPMI 0500h, XMS-Tabelle,
  CMOS, EMS-Grenzen; load_img (geparkte Boxen) ebenso. DosCacheInfo mit
  CX = Größe liefert min_kb/max_kb (`CACHEINFO_V50` = 14 für CX = 0),
  MEM zeigt „verfügbar“ und die Spanne. Geprüft: 16 MB -> Cache wächst
  auf 7.920 KB; 4 MB -> 1.776 KB, zwei Boxen per START (1.656 KB) ->
  Cache 1.344 KB, frei 8 KB, verfügbar 1.096 KB, XCOPY \DOS dabei,
  SHUTDOWN, fsck sauber, Inhalte gleich. Vom Nutzer in 86Box (386,
  4 MB) bestätigt: Cache wächst auf 1.856 KB, mit zwei Boxen (1.800 KB)
  schrumpft er auf 1.312 KB, frei 12 KB, verfügbar 1.068 KB.
  Suche nach verzögert Geschriebenem (03.12.2026): `bc_flush_some` sieht
  je Aufruf höchstens 256 Einträge an (`BC_FSCAN`, Zähler `bc_fmiss` über
  Aufrufe) – vorher lief sie bei wenigen geänderten Blöcken in einem
  FAPI-Aufruf über den ganzen Cache (8 MB: ~40 ms auf dem 386, bezahlt
  vom zufälligen Aufrufer, z. B. der GUI). Geprüft QEMU + 86Box 386DX/40.
  Seiten statt 16-KB-Stücke und bis 32 MB (25.11.2026, Auftrag des
  Nutzers): Einheit ist eine Seite (2 Blöcke), ihre Nummer steht im
  geraden Eintrag (`struct bce.pg`, 14 Byte; `bc_unit[]` in DGROUP
  entfällt, DGROUP 2 KB kleiner), Einträge in bis zu 4 Kernelsegmenten zu
  je 4.096 (`bc_esel[]`, `bc_e(i)`), Hash-Köpfe im ersten dahinter
  (`bc_hoff`); `BC_MAXKB` 32768, ohne CACHE= höchstens RAM/2. Seiten holt
  `mem_alloc_top` (mem.c, von oben abwärts, `hint_top`) – so liegt der
  Cache oben und was er abgibt, grenzt an die Programmsegmente. Dabei
  gefunden (älter): wartete `mem_alloc_low` (ISA-DMA, unter 16 MB), gab
  der Cache Stück um Stück auch Speicher über 16 MB ab und lief leer
  (mit CACHE=24576 bei 128 MB blieben 15 MB) – jetzt `mem_low_req`:
  dann nur Seiten unter 16 MB. Geprüft: QEMU 128 MB mit CACHE=24576
  (24 MB beim Start, alle 4 Segmente benutzt, 20 MB COPY/FC, XCOPY,
  CHKDSK, fsck sauber), 16 MB, isapc 4 MB mit zwei Boxen (Cache 824 ->
  696 KB, Kopien gleich), 86Box 386DX/40 mit 20 MB und AHA-154x (Cache-
  Seiten über 16 MB, COPY/FC, XCOPY, fsck sauber).
  Vom Nutzer auf dem SCAT in 86Box
  bestätigt (beschnitten auf 2 MB, 1.664 KB erkannt): Vorgabe 128 KB,
  XCOPY auf die Adaptec-Platte (Busmaster-DMA direkt aus dem Cache
  oberhalb 1 MB) mit 85 % Treffern, IDE ebenso (88 % Treffer).
  DEFRAG auf der 100-MB-IDE-Platte vom Nutzer bestätigt (117 Dateien, 34
  fragmentiert, CHKDSK danach sauber). Strom weg
  nach dem Schreiben: AUTOCHECK lief beim nächsten Start sofort an.
- CHKDSK (`apps/task_chkdsk.c`) ist nur der Verteiler: `DosQFSInfo` liefert
  den Namen des Dateisystems (FAT: `fat_driver.name`, nachgeladene IFS:
  Dateiname des Moduls ohne Endung), gestartet wird `U<Name>.EXE` aus dem
  PATH mit `X: [/F] [/V] [/AUTO]`. `UFAT.EXE` (`apps/task_ufat.c`) liest
  über `DosOpenDrive` (OF_DASD in kernel.c, `dasd_rw`), FAT ganz im
  Speicher, Verzeichnisse mit eigenem Stapel (App-Stack nur 2 KB).
  Sperre: `vol[].locked` – solange gesetzt, lehnt `vol_ok()` alle
  IFS-Zugriffe ab; beim Schließen `vol_reset()` (FAT-/Verzeichnis-Cache
  weg, neu einhängen, freier Platz neu zählen). Gesperrt wird nur, wenn
  keine Datei auf dem Laufwerk offen ist (aktuelle Verzeichnisse zählen
  nicht). `AUTOCHK.LST` im Stamm des Startlaufwerks: Zeilen `X: /F`,
  `CMD /P` löscht die Datei und ruft `CHKDSK X: /F /AUTO`.
  Sauber-Bit: FAT16 (nicht Diskette) FAT[1] Bit 15. `mark_in_use()` (fat.c)
  löscht es vor dem ersten Schreiben (Hook in den `ifs_*`-Schreibfunktionen,
  nicht in `wr()` – DMABUF!), `ifs_shutdown()` setzt es in `system_down()`.
  `fat_mount` merkt den Zustand beim Einhängen in `was_dirty` ->
  `DosQFSInfo` FSI_DIRTY. `UFAT /F` setzt das Bit nach der Prüfung.
  `AUTOCHECK=` (CONFIG.SYS) landet als Variable in der Systemumgebung.
- Schreiben (`fat.c`): Daten und Verzeichniseinträge sofort (`blk_write`),
  FAT nur im 2-Sektor-Cache bis `fat_flush()` am Ende jeder Operation – nach
  jedem FAPI-Aufruf ist das Dateisystem stimmig. Zeiger aus `dir_entry()`
  zeigen in `DMABUF` und gelten nur bis zum nächsten Plattenzugriff.
  Disketten: `revalidate` fragt vor jeder Operation `blk_media` (Wechsel-
  leitung im Treiber), eingehängt wird nur nach einem Wechsel neu.
- FORMAT/SYS: `FORMAT.EXE` ruft `U<FS>.EXE X: /FORMAT [/Q] [/V:x]`
  (Code in `apps/ufat_fmt.c`, in task_ufat.c eingebunden), danach ggf.
  `SYS.EXE`. Bootcode für beide kommt aus `build/bootcode.h` (build.sh
  erzeugt es aus boot.bin/hdboot.bin). Unformatierte Laufwerke:
  `vol[].present` (Laufwerk da) neben `used` (Dateisystem eingehängt),
  `psize`/`ptype` aus dem MBR; `vol_present()` = da, `vol_ok()` = da und
  eingehängt. DosQFSInfo meldet dann "RAW". Nach dem Entsperren hängt
  `vol_reset()` neu ein (frisch formatiert sofort benutzbar) und
  `of_release` behält `in_use`, damit SHUTDOWN das Sauber-Bit setzt.
  Diskette: ATDOS.SYS muss bei Cluster 2 zusammenhängend liegen – SYS nur
  auf leere Disketten; der Bootsektor prüft die ersten 16 Stammeinträge.
- Rückgabewerte: `DosExit(rc)` setzt `task.rc`, `task_end` legt ihn beim
  Elternteil in `child_rc` ab (`DosQChildRC`); Ausnahme und Strg+C ergeben
  255. `crt0` beendet nach `main` mit 0 (`main` ist `void`) – wer einen Wert
  liefern will, ruft `DosExit(n)`. COMMAND merkt ihn in `errorlevel`.
- Zeitscheibe: `fapi_dispatch` ruft nach jedem FAPI-Aufruf
  `schedule_next()`, wenn die Scheibe (`SLICE`, 50 ms seit `slice_start`)
  um ist oder Strg+C/Alt+Esc/Neustart anstehen. So bleiben Strg+C und der
  Sitzungswechsel auch bei `grep -r` über große Platten bedienbar. Rechnen
  ohne FAPI-Aufrufe hält das System weiter an (präemptiv erst 6.0).
  6.0, Phase 2 Schritt 1 (in QEMU geprüft): präemptiv. start.asm `irq0`
  prüft nach dem EOI, ob der unterbrochene Code in Ring 3 lief (CS-Bits
  0–1 im Rahmen); nur dann pusha/es, CLD, `preempt()` (kernel.c): bei
  abgelaufener Scheibe oder Strg+C/Alt+Esc/Neustart/resched_req
  `schedule_next()` – wie beim FAPI-Rücksprung. Begründung: ein Task in
  Ring 3 hält nie die Kernelsperre, alle anderen stehen an normalen
  Wartepunkten, also braucht der 16-Bit-Kernel keine Wiedereintritts-
  festigkeit (Kernel wird nie unterbrochen, wie OS/2 1.x). Der
  unterbrochene Task wird im ISR-Zustand (IF=0, EOI schon geschickt) im
  TSS gesichert und läuft später dort weiter bis zum IRET. Programme
  sind 286-Code: keine 32-Bit-Register, FS/GS – das 286-TSS reicht (für
  V86 später 386-TSS). Demo `\DEMO\BUSY [Runden] [/W]` (65536 Schritte
  je Runde, ohne FAPI). Geprüft: BUSY in Sitzung 2, Alt+Esc und VER in
  Sitzung 1 sofort; Strg+C bricht BUSY ab; zwei BUSY gleichzeitig kommen
  beide voran (Vordergrund 12 statt 8 s, nicht genau halbe-halbe –
  QEMU-Messung grob); zwei BUSY per DETACH + XCOPY über NCR8XX in 22 s,
  SHUTDOWN beendet sie, fsck sauber. Vom Nutzer auf dem 486 in 86Box
  bestätigt: mit zwei BUSY lässt sich weiter gut tippen und EDIT starten
  (eine Bevorzugung interaktiver Tasks war daher nicht nötig).
  Auf dem 386SX/2 MB in 86Box bestätigt: `grep -r` über die 2-GB-Platte im
  Hintergrund, Vordergrund bleibt bedienbar, Alt+Esc schnell, Strg+C bricht ab.
  `MEM` dort: 1.664 KB erkannt, 231 KB belegt, 1.433 KB frei.
- Treiber mit Interrupt (DevHlp in `include/drv.h`, Hilfen in drvlib.h):
  `DH_SETIRQ` (IRQ 3–15 außer 6) trägt die Routine in `irq_hoff/hcs/hds`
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
- Statuszeile rechts: Laufzeit wie `uptime -p` (Wunsch des Nutzers):
  „seit 2 Tagen, 3 Std., 5 Min.“, Teile mit 0 fallen weg, neu je Minute
  (vio.c `vio_status`). Zähler `uptime_m` (Minuten, 45 Tage) + `up60` im
  Takt-Interrupt (start.asm), weil `uptime_s` 16 Bit ist und nach gut
  18 h überlief (bleibt für DosSysInfo/MSD). Auf 5.x zählt rbox.c die
  Zeit in der Box auch in Minuten nach.
- SHUTDOWN/POWEROFF/REBOOT (Wunsch des Nutzers): ohne Schalter Rückfrage
  J/N, `/NOW` sofort, `/T:n` Countdown (Esc bricht ab), `/R` Neustart
  (`cmd_shutdown` in task_cmd.c, in QEMU geprüft).
- Strg+Alt+Entf ist zweistufig: Die Taste setzt `reboot_count`, der
  Scheduler schließt beim nächsten Durchlauf alle Dateien, ruft `blk_flush()`
  und startet neu; IRQ 0 startet nach 5 s trotzdem neu.
- Schreiben auf dem SCAT bestätigt: IDE-Master, IDE-Slave und Adaptec,
  danach ScanDisk unter MS-DOS ohne Fehler. Alle Platten der Testmaschine
  sind Kopien, Schreiben ist überall erlaubt. Den Adaptec emuliert QEMU
  nicht – Änderungen an `AHA154X.SYS` nur in 86Box prüfbar.
- IDE: Vor einem neuen Befehl nur auf BSY warten (`wait_idle`), nicht auf
  ERR – ein abgebrochener Befehl (FLUSH CACHE kennen die Platten in 86Box
  nicht) lässt ERR stehen bis zum nächsten Befehl. Sonst ist das Laufwerk
  nach dem ersten `blk_flush()` tot (auf dem SCAT nach `CHKDSK /F`). QEMU
  kennt FLUSH CACHE; nachstellen, indem man testweise 00h (NOP) schickt.
- MFM/RLL (WD1003) und ESDI (WD1007) in `IDE.SYS`: IDENTIFY abgebrochen
  (ERR + ABRT, keine ATAPI-Signatur) -> `old_disk()`: Geometrie aus der
  BIOS-Tabelle (`DH_BIOSDISK`; `start.asm` kopiert INT 41h/46h und
  0040:0075 im Real Mode nach `bios_fdpt`/`bios_hdcount`, weil die Tabelle
  im vergebenen RAM liegen kann), 91h einstellen, Sektor 0 und letzten
  Sektor der ersten Spur lesen. Kein FLUSH an diese Platten (`unit.old`).
  CHS ohne Wort 53: BIOS-Geometrie, wenn sie in die Platte passt (ESDI),
  sonst Grundgeometrie, beides per 91h eingestellt. In QEMU nachgestellt,
  indem `IDE.SYS` testweise 00h statt ECh schickt (QEMU bricht ab wie der
  WD1003): Start, CHKDSK, Kopieren über CHS mit SeaBIOS-Geometrie 130/16/63
  geprüft. ESDI in 86Box bestätigt (WD1007V, Master 504 MB + Slave
  63 MB, beide „(CHS, BIOS)“, also INT 41h und 46h gültig): FORMAT der
  500-MB-Platte unter AT-DOS ohne Fehler (jeder Sektor gelesen), Start von
  der ESDI-Platte (Bootsektor per BIOS, danach IDE.SYS). WD1003 ebenfalls
  bestätigt (Weg ohne IDENTIFY): Master 130/16/63 und Slave 1024/16/63 aus
  INT 41h/46h, Start von C:. Anzeige MFM (≤17 Sektoren/Spur), RLL (≤26),
  sonst „MFM/RLL-Platte“ – im BIOS (Typ 47) und in 86Box geht auch 63.
  Lehre: `line[]` im Treiber war 80 Byte, eine lange Meldung überschrieb
  die Einheitentabelle (jetzt 128).
- BusLogic ISA (laut Nutzer alle ISA-Modelle, die das aktuelle 86Box-
  master zeigt) wird von `AHA154X.SYS` erkannt. Die Startmeldung nennt die
  Karte (Wunsch des Nutzers): Befehl 8Bh (Modellnummer) kennt nur BusLogic
  -> „BusLogic BT-545C“; ein Adaptec lehnt ihn sofort ab (HACC + ungültig,
  dann kein Längenbyte nachschicken – es gälte als Befehl 04h), dann
  Board-ID aus 04h: A = 1540/1542A/B, D = 1542C, E = 1542CF, F = 1542CP.
  Die Board-ID allein unterscheidet nicht (BusLogic meldet auch „A…“).
  In 86Box bestätigt: Adaptec-Modell wird richtig erkannt; BusLogic wird
  als BusLogic erkannt, die Modellnummer kam aber leer – 86Box nimmt sie
  aus dem NVRAM der Karte (alte NVR-Datei). Rückfall: „BusLogic BT-54x“ und
  Firmware aus 04h (Haupt-, erste Nebenziffer), 84h (zweite), 85h
  (Buchstabe), z. B. „3.35“ (2.xx = BT-542B). Nach dem Löschen der NVR-
  Datei in 86Box wird auch das BusLogic-Modell erkannt (vom Nutzer
  bestätigt).
- BusLogic BT-545C (86Box) läuft mit `AHA154X.SYS` im Adaptec-Kompatibilitätsmodus:
  Platte (2 GB, D:) und CD erkannt und eingehängt; Schreiben bestätigt
  (COPY nach D:, Datei von dort ausgeführt). Meldung
  lautet noch „Adaptec 154x“ – BusLogic-Erkennung (Board-ID aus INQUIRY)
  wäre nur Kosmetik; der native BusLogic-Modus lohnt erst ab 6.0.
- CD über den Adaptec (SCSI-ID 6) auf dem SCAT bestätigt: ISO9660.IFS
  liest eine echte CD von 1994/95 mit korrekten Datumsangaben.
- Schreibtests in QEMU mit beschreibbaren Kopien der Abbilder, danach
  `fsck.fat -n` (Partition vorher mit `dd skip=63` herauslösen) und Inhalte
  mit `cmp` vergleichen.
- Watcom-Registerkonvention: Argumente in AX, DX, BX, CX; Assembler-Routinen
  erhalten alle Register außer dem Rückgabewert (AX bzw. DX:AX).
- Kein C-Laufzeitsystem (`-zl`): keine Bibliotheksaufrufe, keine
  32-Bit-Division/-Multiplikation (würde `__U4D` etc. ziehen), keine
  Struct-Zuweisungen.
- FAPI-Aufruf: `call far 0023:0000`, AX = Funktion, BX/CX = Argumente.
  Neue FAPI-Funktionen immer in `include/fapi_abi.h` und im README eintragen.
- FAPI-Schnittstellen für Dateien müssen lange Namen und Pfade annehmen
  können (bis 260 Zeichen, wie bei OS/2), auch wenn FAT nur 8.3 kennt – der
  IFS-Treiber lehnt ab, was er nicht kann. So laufen Programme später unter
  DOS 6.0 mit langen Namen ohne Neuübersetzung.
- Hardware-Erkennung liest immer erst, bevor sie schreibt: Eine Adresse gilt
  nur als Treffer, wenn die gelesenen Werte zur gesuchten Karte passen. Nie
  blind auf einen Port schreiben – dort kann ein anderes Gerät sitzen.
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
(Open Watcom 32, GCC i686-elf, MinGW, Bochs, 86Box), getrennt vom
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

Regel für `main` auf GitHub (Ruleset): kein Löschen, kein Force-Push,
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

QEMU-Tests ohne Bildschirm: `-display none -monitor unix:...`, Tasten per
`sendkey`, Bild per `screendump` (PPM -> PNG mit Pillow) ansehen.

Referenzmaschine in 86Box (Konfiguration: `86box/scat-286.cfg`): GW-286CT
GEAR, SCAT-Chipsatz (C&T 82C235), SCAT-BIOS 1.5.0, 286 mit 25 MHz (genauer
Interpreter, kein Dynarec; laut cfg des Nutzers, zeitweise auch 12 MHz
probiert), 287XL, 2 MB RAM (vom Nutzer von 16 MB auf zeitgemäße Werte für
1988/89 verkleinert; MEM: 1.664 KB), vier Everex EV-159 als EMS
(zusammen 11 MB, Ports 208h/218h, 258h/268h, 2A8h/2B8h, 2E8h; von DOS 5.0
nicht genutzt, erst für V86-Sitzungen in DOS 6.0 interessant), NE2000,
Tseng ET4000/W32i, Diskette A: 3,5" 1,44 MB, SCSI Adaptec AHA-154xC
(Port 334h, IRQ 11, DMA 6, BIOS C800h), Sound Blaster 16 (220h, MPU-401 330h,
IRQ 5, DMA 1/5, DSP 4.05), ROM-Karte mit IBM BASIC für Nachbauten bei
CC000h, Diskette B: 5,25" 1,2 MB. Mit 16 MB meldete das SCAT-BIOS
640 KB + 15232 KB erweitert (384 KB Shadow-RAM für System- und Video-BIOS).
Platten (Stand der cfg): IDE am Board, Master `atdos-hd.img` (130/16/63),
Slave 100 MB (776/8/33); am Adaptec SCSI-ID 6 CD-ROM (für Adaptec-Tests
hängt der Nutzer zeitweise eine SCSI-Platte an ID 0).

86Box in der Umgebung (Erlaubnis des Nutzers, 12.11.2026): Quelltext
nach /tmp/claude-0/ref/86Box (git clone), gebaut ohne Qt: apt
libsdl2-dev libfreetype-dev libpng-dev libopenal-dev libslirp-dev
libsndfile1-dev libevdev-dev libxkbcommon-dev libzstd-dev, dann `cmake
-G Ninja -DQT=OFF -DSDL2=ON -DRTMIDI=OFF -DFLUIDSYNTH=OFF`, ninja (~10
min). ROMs aus github.com/86Box/roms als sparse checkout (nur
machines/<Board>, sound/creative, video/…, floppy, hdd, scsi; 13 MB).
Testfalle (vom Nutzer, 21.11.2026): eine im 86Box-Manager geklonte VM
behält die MAC der RTL8139 – sie steht im EEPROM `nvr/nmc93cxx_eeprom_
rtl8139c_plus_1.nvr`, nicht in der cfg; der Klon bekam per DHCP dieselbe
IP. Nach dem Klonen (86Box zu) diese Datei löschen, 86Box legt sie mit
der MAC aus der cfg neu an.
Lauf unter `Xvfb :99` mit `86Box -P <vm-Ordner> -R <roms>`, 86box.cfg
im vm-Ordner (`vid_renderer = sdl_software`), Monitor-Befehle über
stdin (fifo: fddload, screenshot, hardreset, exit), Tasten mit
`xdotool key/type --window`, Bild mit `import -window root`. Nach dem
Start meldet das BIOS einen CMOS-Fehler -> F1. Nicht ins Repository.
Erster Test: 486 PVI-4SP3 (`486sp3`, Award 07/22/94, kein PnP-BIOS),
16 MB, ET4000/W32p PCI, AWE32 PnP – ISA-PnP schaltet CTL0031 (220h/
330h/388h, IRQ 5, DMA 1/5), CTL2011 (IDE 168h/36Eh, IRQ 10), CTL7001
(200h) und CTL0021 (620h) ein, SB16.SYS findet „DSP 4.13 an 220h“.
Dabei gesehen: dieses Board (Intel 420TX) nutzt PCI-Mechanismus 2
(auch PCI/I-486SP3G, 420ZX; der Nutzer nimmt meist ASUS-Boards) –
inzwischen unterstützt, s. Busdienste; FM-Erkennung meldet auf der
AWE32 „OPL2“ (behoben, s. AWE). Tippen (Vorschlag des Nutzers): zuerst
`keyb us` (über typ.py mit deutscher Zuordnung: y/z vertauscht), danach
`xdotool type` direkt – alle Zeichen inkl. \ | * " kommen richtig an.

Untergrenze in 86Box (vom Nutzer, 15.11.2026): `86box/386dx.cfg` (ASUS
ISA-386C `asus386`, 386DX/40, 4 MB, 387, Cirrus GD5434 ISA, AHA-154xC
mit atdos-hd.img an ID 0, AWE32) und `86box/386sx.cfg` (`arb1374`,
386SX/40, 2 MB – für Digger braucht es dort 4 MB –, ET4000/W32i,
AHA-154xC). ROMs dafür lokal per sparse checkout (machines/asus386,
machines/arb1374). Beobachtungen des Nutzers auf dem 386: FAT32 mit
4 MB ist zäh (CHKDSK lange), XCOPY aus der Box auf die Platte langsam,
zwei Plattenaufträge gleichzeitig bringen ohne DMA nichts (PIO
lastet die CPU aus).
Obergrenze in 86Box (Konfiguration: `86box/p3bf.cfg`, vom Nutzer,
15.11.2026): ASUS P3B-F (`p3bf`),
Pentium II Deschutes 233 MHz, Dynarec, 256 MB, PS/2-Tastatur und -Maus,
S3 Trio3D/2X AGP (8 MB), Sound Blaster AWE32 (28 MB Karten-RAM),
Adaptec AHA-2944UW: ID 0 `atdos-hd.img` (130/16/63), ID 1 Spiele.vhd
(4158/16/63, ~2 GB), ID 2 OS.vhd (1219/16/63, ~600 MB), ID 5 ZIP 250,
ID 6 DVD/CD; zwei 2,88-MB-Diskettenlaufwerke; Netzwerk RTL8139C+ über
pcap am echten LAN des Nutzers (dort läuft sein Samba-AD) – damit
lassen sich DHCP, TCP/IP und später die Domäne direkt testen. Der C+
kennt neben dem Deskriptorbetrieb den klassischen 8139-Betrieb
(10ECh:8139h) – der Treiber nimmt den klassischen.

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

CI baut bei jedem Push und veröffentlicht `atdos-fd.img` als Release `latest`.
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

## Geplant (noch nicht umgesetzt)

- **Registry als Systemdienst** (Frage des Nutzers, 04.12.2026; Stufe 1
  erledigt 05.12.2026 – REGSRV, regcli, REG.EXE, GUI als Kunde, Stand in
  `docs/REGISTRY.md` „Stand Stufe 1“; Test /tmp/claude-0/o43/xrun.sh; dabei
  Kernel: Strg+Alt+Entf hing, wenn der laufende Task wartete – system_down
  setzt ihn bereit + STI; Stufe 2 erledigt 05.12.2026 – WIN.INI-Zuordnung wie NT IniFileMapping, `gui/ini.c` `ini_map`, Registry gilt, WIN.INI mitgeführt, „Stand Stufe 2“; als Nächstes True Color):
  `docs/REGISTRY.md` – Dienst `REGSRV.EXE` im Ring 3 über
  `\PIPE\REGISTRY` wie wineserver, Protokoll nach den `Nt*Key`-Aufrufen
  (damit ntdll von Wine/ReactOS in 7.0 direkt dranhängt; Unicode-Namen,
  Zeit/Klasse/Verweise je Schlüssel, ohne feste Größe; Entscheidung des
  Nutzers: nah an NT – UTF-16, FILETIME, Hives und Baum wie NT,
  Sicherheitsbeschreibungen gespeichert, geprüft ab 7.0), Ablage je Hive
  als Text im Format von Wine (sicher geschrieben; regf offen für 7.0), Kundenbibliothek mit
  Win32-Namen, `REG.EXE`; CONFIG.SYS
  bleibt fürs Starten; Einzeldateien (Netz, Firewall, Systemsteuerung)
  Schritt für Schritt umstellen.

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

- **Befehle aus FreeCOM für CMD** – erledigt (25.11.2026, Auftrag „1, 9
  und 7 machen“): PUSHD/POPD/DIRS, HISTORY, ALIAS, WHICH, CDD/`CD /D`,
  BEEP (FAPI 61h `FAPI_BEEP`), TITLE (FAPI 62h `FAPI_SETTITLE`), COPY
  /Y /-Y /V /A /B + COPYCMD, DEL /P /Q /S, SET /P /E /A, IF /I/DEFINED/
  EQU…, FOR /D /R /L /F geschachtelt, CALL /Y, DATE/TIME /T, DIR /L; eigener
  Code. Stand und Grenzen in `docs/CMD-FREECOM.md` „Stand“. Lehre: ein
  Python-Skript, das beim Schreiben an einem Zeichen außerhalb Latin-1
  scheitert, hinterlässt die Datei leer – erst kodieren, dann schreiben.
  Diskette 1 war danach voll: DOMJOIN.EXE auf Diskette 3 (seit 08.12.2026
  auf Diskette 4, Diskette 3 war voll).

- **Grafiktreiber der Karte für Windows 3.1 in der Box** (vorgemerkt vom
  Nutzer, 24.11.2026: „VGA 17 Farben sind langweilig“; noch kein Code):
  I/O-Bitmap der Box auf alle 64K Ports verlängern (heute 0–3DFh – die
  Port-Einheit älterer S3 bei x2E8h liest FFh; die Trio3D/2X ist ViRGE
  und hat ihre 2D-Einheit nur als MMIO bei A0000h bzw. LFB + 16 MB,
  dazu Ports 3A0h–3AFh und E8h), freigegeben nach einer Tabelle je
  Chip (Ports, zusätzlich zu sichernde Register, Leerlauf der 2D-
  Einheit), zuerst S3 Trio3D/2X, später Cirrus, Tseng, ATI, Matrox;
  Karten nur mit VBE/LFB brauchen nichts davon. Vorlage und Testweg je
  Chip: 86Box (`src/video/vid_*.c`, GPL-2.0-or-later laut README).
  VBESVGA.DRV nur als Rückfall, den der Nutzer selbst installiert (ohne
  Lizenz, nicht mitgeliefert). Entwurf in `docs/WIN31-GRAFIK.md`.
  Erster Test (25.11.2026, 86Box P3B-F mit Trio3D/2X, S3T3D2X.DRV 2.00.02
  nur im Scratchpad): der Treiber läuft nur im erweiterten Modus – unter
  echtem MS-DOS 6.22 mit `WIN /S` meldet er das selbst; mit vorgetäuschtem
  erweitertem Modus verlangt er die private Schnittstelle seines VxD
  (1684h BX=000Ah), nachbaubar nur durch Zerlegen (ausgeschlossen). Für
  die Trio3D/2X also kein Weg im Standardmodus; jede weitere Karte zuerst
  unter MS-DOS mit `WIN /S` prüfen, bevor Code entsteht („Befund“ im
  Dokument). Die Spur (Ports, DPMI, INT 10h/2Fh ins DMESG) war nur
  vorübergehend. VBESVGA.DRV (vom Nutzer als Abbild, nicht im Repository)
  läuft dagegen in der Box ohne Kernel-Änderung: 800×600×8 und
  1024×768×16, Alt+Esc hin und zurück, Beenden – geprüft 86Box P3B-F
  mit Trio3D/2X (KRNL386 allein hilft dem S3-Treiber nicht: er will
  WIN386 + seinen VxD).

- **F5-Notstart und `BASEDEV=`** (vorgemerkt vom Nutzer, 24.11.2026;
  Stufe 1 gebaut 25.11.2026 – F5, BASEDEV=, Notstart in Kernel/CMD/Box,
  `kernel/cfgboot.c`; Stufe 2 INT-13h-Rückfall gebaut 25.11.2026 –
  `kernel/biosdisk.c` (DRV_BIOS, bios_rw sichert SCRATCH/SCRATCH2),
  rm_int10 mit BIOS-PIC/PIT; geprüft QEMU + 86Box 386DX/40 (AHA-BIOS)): F5 beim Start lässt DEVICE=/IFS=/LOOP=/RUN=, die
  Auslagerungsdatei und AUTOEXEC.CMD weg, startet CMD statt PROTSHELL und
  Boxen mit den Vorgaben (ATDOSCM.SYS, ohne DOSBOX.INI). Treiber des
  Startlaufwerks stehen in neuen `BASEDEV=`-Zeilen (wie OS/2), die auch
  F5 lädt; fehlt das Startlaufwerk danach, Rückfall auf INT 13h über
  einen Real-Mode-Ausflug (`DRV_BIOS`). Heute gibt es weder F5 noch einen
  INT-13h-Rückfall zur Laufzeit. Auf 5.x nur F5 und BASEDEV=, ohne
  INT-13h-Rückfall (Entscheidung des Nutzers, 24.11.2026: Rückweg nur
  über CPU-Reset). Entwurf in `docs/NOTSTART.md`.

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

- **Windows 3.1 in der Box, Weg B** (vorgemerkt vom Nutzer, 23.11.2026;
  „mach einfach weiter“): Lader `WINLDR.COM` (apps/winldr.asm,
  \DOS\MDOS) statt DOSX.EXE, KRNL286 auf unserem DPMI (Erweiterung
  „MS-DOS“ mit LDT-Alias, LDT bis 8192), DOS-/BIOS-Übersetzung im Lader.
  Stand: Windows 3.11 deutsch startet bis zum ersten SETUP-Fenster,
  geprüft QEMU und 86Box P3B-F; seit 24.11.2026 ersetzt der Box-Kern
  DOSX.EXE selbst durch WINLDR, das SETUP von CD läuft durch Kopieren
  und REGEDIT (Fehler dabei: Bit 7 „nicht vererben“ im SFT, INT 25h/26h
  und XMS aus dem PM, 56h/60h in WINLDR, PSP vor 4Ch); Windows endete
  nach jedem Programm (auch REGEDIT im SETUP): KRNL beendet den DOS-Teil
  einer Task mit INT 21h 00h, WINLDR machte daraus das Ende von Windows –
  00h beantwortet WINLDR jetzt wie MS-DOS unter DOSX (CS ≠ aktueller PSP:
  Rücksprung alter Art, nichts freigegeben – MS-DOS 4.0 CTRLC.ASM); der
  Box-Kern legt wie DISP.ASM bei jedem INT 21h den Rahmen in PSP:2Eh ab;
  verschachtelte DPMI-Ausnahmen auf dem Ausnahme-Stapel unter die
  laufende Stelle. SETUP kommt damit nach REGEDIT weiter; `sel_ok` nimmt jede RPL
  (PROGMAN übergibt Puffer mit RPL 2) – SETUP läuft ganz durch, WIN.COM
  und die Gruppen entstehen. WINLDR meldet 2Fh 1605h/1606h. `WIN` über
  WIN.COM startet normal (zweimal sporadisch in einer DOS-Eingabe-
  aufforderung von WSWAP gelandet, nicht nachstellbar).
  KRNL386 (nur von Hand, Standard-Modus nimmt immer KRNL286): Ausnahme-
  Stapel jetzt gleich in dp_switch (KRNL386 übernimmt nach 168Ah alle
  freien LDT-Einträge selbst), al_write kann BTS/BTR/BTC; in QEMU bis zum
  Programm-Manager, in 86Box Kollision beim 0002h-Selektor – zurückgestellt
  (docs/DOSKERN.md „KRNL386“). Vom Nutzer gemeldet (24.11.2026, offen):
  WIN langsamer als unter DOS (24.11.2026 verbessert: DPMI 0501h holt
  Seiten erst beim ersten Zugriff – `PTE_LAZY`, swap.c `lazy_in` –,
  `al_more` erledigt Folge-MOVs auf den LDT-Alias mit, PM-1680h schläft;
  86Box P3B-F 4,5 -> 1,9–2,0 s (MS-DOS 6.22: 1,9–2,6 s): `ldt_alloc` mit Merker `lm_hint`, far_copy mit rep movsd, MSCDEX-Abfrage ohne Diskettenzugriff (`kf_cd_blocks`, auch Laufwerkswechsel im Datei-Manager); CD-Laufwerke lesen 32 KB je Befehl (`kernel/cdra.c` `cd_ra`, Treiber melden Bit 80h in count: IDE.SYS, AIC7XXX.SYS) – Windows-SETUP von CD ~5× schneller (vom Nutzer in 86Box bestätigt); Leerlauf 1689h offen, docs/DOSKERN.md
  „Startzeit von Windows“), nach WIN öffnen sich Programme von selbst
  (in QEMU mit getipptem WIN nicht nachgestellt; Verdacht Maus/Tasten),
  „Windows kann nicht eingelagert werden“ (WSWAP; behoben 27.11.2026:
  WinOldAp schreibt die Auslagerungsdatei ab Stelle 4 einer leeren Datei,
  FAPI_SEEK setzte die Stelle aufs Ende – jetzt gibt FAPI_SEEK die echte
  Stelle zurück und der DEM verlängert vor dem Schreiben, wie DOS; in QEMU
  geprüft, docs/DOSKERN.md). Behoben: Bezeichnung
  im Datei-Manager „[????1“ (WINLDR übersetzt FCB 11h/12h/13h), leeres
  Laufwerk im Datei-Manager ohne Meldung (25.11.2026: 47h prüft im
  Box-Kern das Medium über `DEM_MEDIA` wie MS-DOS, WINLDR übersetzt
  5D0Ah – KRNL stellt damit den Fehler 15h für WINFILE wieder her) und
  „Fehler beim Lesen von Laufwerk D:“ als Textabfrage mit stehendem
  Windows (WINLDR antwortet im Real Mode auf INT 24h mit „Fehler“).
  Lücken gegenüber MS-DOS 4.0 geschlossen (27.11.2026, docs/DOSKERN.md):
  INT 21h 26h, 53h, 64h, 6Bh, CP/M-Platzhalter, 4B05h, alle Vorlagentasten
  der Zeileneingabe 0Ah; in QEMU geprüft.
  DOSBOX.INI `SHARE=OFF` (Vorschlag des Nutzers): Box wie MS-DOS ohne
  SHARE, ab Werk für `[SETUP.EXE]` – Windows-SETUP überschreibt geladene
  Schriften (SCRIPT.FON) ohne Rückfrage.
  Ton unter Windows (25.11.2026): SNDBLST2.DRV auf der virtuellen SB –
  Test-IRQ (DSP F2h) kam beim zweiten Mal nicht an: `vidle` nur ohne
  PM-Handler, Modul-IRQs in `dp_hwint` vor dem Takt; geprüft 86Box P3B-F
  (Startklang), DOOM-Gegenprobe DX4-100 (docs/DOSKERN.md).
  Maus unter Windows: MOUSE.DRV über das PS/2-BIOS (INT 15h C2xxh in
  VMOUSE.SYS, Rückruf `VS_CBARM` a3 = 1, WINLDR meldet auf 24h PS/2,
  übersetzt C207h per DPMI 0303h und löst danach INT 74h aus);
  `X:\CONFIG.SYS` des Startlaufwerks lenkt der Box-Kern auf
  `\DOS\MDOS\CONFIG.WIN` um (Entscheidung des Nutzers, 24.11.2026, wie
  CONFIG.NT; SETUP trug dort HIMEM/SMARTDRV ein). CONFIG.WIN liegt seit 25.11.2026 bei
  (BOXFILES) – vorher fand EDIT in der Box `C:\CONFIG.SYS` nicht.
  Mauszeiger ruckelte mit VBESVGA (vom Nutzer gemeldet, behoben
  26.11.2026): nicht die Rückrufe, sondern der Takt – fiel er in einen
  DOS-Aufruf, schluckte ihn der Real-Mode-Stummel, Windows bekam im PM ~5
  statt 18,2 Takte/s (VBESVGA zeichnet den Zeiger im Takt). Jetzt wartet
  er auf den PM, `v86_exc` stellt beim Rücksprung RM -> PM zu (`dp_hwint`);
  geprüft QEMU, 86Box P3B-F (TK.COM 91/91 statt 0/91, DOOM unverändert). Danach (27.11.2026) ohne 100-Hz-Raster: hat die Box INT 8 selbst und keinen eigenen Teiler, läuft der echte Kanal 0 vorn mit 8192 (ein Achtel, `k8`), jeder achte irq0 ist ein Takt – Abstände vorher 89–111 %, jetzt 100 % (86Box P3B-F); VBESVGA ruckelt unter MS-DOS genauso (Nutzer). ZIP im Datei-Manager als Wechselplatte: DEM-Laufwerksinfo Art 3, 4408h 0, auch ohne Medium (86Box-ZIP läuft beim Start erst an; docs/DOSKERN.md). „Zu viele Dateien“ mit vielen Programmen: Dateitabelle des Kernels gilt für alle zusammen, FILES= jetzt mindestens 64 (ab 4 MB) bzw. 120 (ab 8 MB); eigentliche Ursache war ein Leck: KRNL beendet eine Task mit INT 21h 00h, DOSX macht daraus 4Ch (Handles der Task zu, PSP zurück auf den Kern) – WINLDR `pmterm` bildet das jetzt nach, sonst blieben je Programmstart Moduldatei-Handles offen (Spur, Vergleich mit MS-DOS per TSR, docs/DOSKERN.md). MSNET.DRV („Microsoft Network oder 100% kompatibel“): WINLDR übersetzt 5Eh/5Fh wie DOSX (`f_net`), sonst hing der Datei-Manager in einer 5F02h-Schleife; Verbinden/Trennen aus Windows (5F03h/04h) offen. Graue Tasten bei NumLock (Cursor links tippte „4“): der Stummel-INT-9 pflegt jetzt 0040:0096 Bit 1/4 wie das BIOS (86Box P3B-F, docs/DOSKERN.md). Datei-Dialoge (COMMDLG „Öffnen“/„Speichern unter“, „Durchsuchen“ der Systemsteuerung) ließen das Programm verschwinden: WINLDR reichte INT 21h 1Bh/1Ch/1Fh/32h (DS:BX zurück) unübersetzt durch – jetzt DS -> Selektor wie DOSX (`f_dsbx`; 86Box P3B-F). Windows nach mehreren DOS-Eingabeaufforderungen langsamer: unter MS-DOS + QEMM mit `WIN /S` genauso (Nutzer) – Verhalten des Standardmodus; WINLDR begrenzt Windows deshalb auf 64 MB DPMI (`DPMI_MEMORY_LIMIT=` in DOSBOX.INI, wie OS/2), docs/DOSKERN.md. KRNL286 holt bei uns 100 × 1 MB (102 MB frei bei 256 MB) – mehr als MS-DOS mit HIMEM (60 MB), die 256 MB unter MS-DOS kommen von QEMM (Nutzer). Seitenfehler beim Blättern in Listen (Windows-Setup, Datei-Manager): ein Treiber blendet mit DPMI 0800h nur das sichtbare Bild ein (1,5 MB) und greift ~7 MB dahinter zu – 0800h blendet jetzt mindestens 16 MB ein, ab 768 MB linear (`DPHYS_LP`); ohne Grenze traf der Zugriff vorher still KRNL-Blöcke (86Box P3B-F, docs/DOSKERN.md).
  Einzelheiten in
  `docs/DOSKERN.md` „Stand Weg B“. Testumgebung /tmp/claude-0/w31 (ISO
  des Nutzers, nur zum Testen). Lehre: QEMU prüft Segmentgrenzen nicht –
  zwei Fehler (3Fh über die Grenze, INT 15h C0h) zeigte nur 86Box.

- **CHKDSK vor der Auslagerungsdatei** – erledigt (25.11.2026, Auftrag
  des Nutzers): kmain merkt `boot_late`, wenn Auslagerungsdatei und LOOP=
  wegen einer Prüfung ausgelassen wurden (nicht bei einer Umwandlung –
  dort folgt ohnehin der Neustart); CMD /P ruft nach `autochk` FAPI_LOOP
  `LOOP_BOOTLATE` (3) -> `swap_loop` (swap_boot + loop_boot, aus kmain
  herausgelöst) im selben Start. Geprüft: QEMU 4 MB (Sauber-Bit gelöscht:
  CHKDSK, dann SWAPPER.DAT 7 MB und LOOP -> E:, MEM zeigt die Datei;
  danach normaler Start unverändert, fsck sauber) und 86Box 386DX/40
  4 MB mit AHA-154x (Datei zur Laufzeit über den Treiber angelegt, fsck
  sauber). Ursprünglicher Plan: ist das Sauber-Bit des Startlaufwerks
  gelöscht (`vol[].was_dirty`) oder nennt AUTOCHK.LST eine Prüfung, soll
  CHKDSK laufen, bevor SWAPPER.DAT angelegt/geöffnet und LOOP= eingehängt
  wird – und beides danach im selben Start doch noch geschehen. Heute
  (kernel.c kmain nach pn_boot, `conv_pending`) bleiben Auslagerungsdatei
  und LOOP= in diesem Start ganz zu („Prüfung beim Start – diesmal ohne
  Auslagerungsdatei und LOOP=“), CMD /P prüft erst danach (`autochk`).
  Weg zu klären: CMD /P ruft nach AUTOCHECK einen neuen Kernelaufruf
  (swap_boot + loop_boot nachholen), oder der Kernel startet die Prüfung
  selbst vor PROTSHELL wie autochk.exe bei NT.

- **BACKUP/RESTORE**: erledigt (s. Konventionen), die Reste am 25.11.2026
  (Auftrag des Nutzers): (1) Namen außerhalb der Codepage – FAPI 63h
  `FAPI_UNINAME` (fat.c `uni_fapi`, auf das Namensgedächtnis von Unicode
  Stufe 1): BACKUP holt zu einem Pfadteil mit `_` das UTF-16-Original und
  schreibt es als dritte Spalte (UTF-8, nur letzter Pfadteil, jede Stufe
  hat ihre Zeile) in NAMES.nnn; RESTORE meldet es vor dem Anlegen an
  (BX = 1), FAT schreibt dann VFAT bzw. Satz `W`. (2) Bezeichnung aus der
  Box: MS-DOS-BACKUP setzt sie wie DosSetFsInfo (FCB 13h mit erweitertem
  FCB Attribut 08h löschen, dann 3Ch mit CX = 08h „A:BACKUP.001“) – neu
  `DEM_LABEL` (26), Box-Kern fcb.c/file.c (3Ch mit 08h gibt ein NUL-Handle
  zurück). (3) `/F:Größe` formatiert auch eine anders formatierte Diskette
  (`wrong_size`: Sektoren aus DosQFSInfo gegen die Größe), FORMAT neu mit
  `/BACKUP` (wie MS-DOS 5: keine Rückfrage). Geprüft: QEMU (Griechisch/
  Kyrillisch auf VFAT- und EA-Ziel zurück; BACKUP ruft FORMAT – das
  Umformatieren selbst geht in QEMU nicht, die Abbildgröße bestimmt das
  Format) und 86Box 386DX/40 (MS-DOS-5-BACKUP in der Box -> Bezeichnung
  „BACKUP  001“). Die beauftragten Punkte 5, 7, 6, 8 (MODE CON
  RATE/DELAY, Netzdrucker, AT, BACKUP/RESTORE) sind damit alle erledigt.

- **Startcode nach dem Booten freigeben** (Wunsch des Nutzers,
  17.11.2026, für eine der nächsten Versionen; noch kein Code): Init-Code
  und Tabellen, die nur beim Start gebraucht werden, in einen eigenen
  Abschnitt (wie `__init` bei Linux, INIT-Segmente bei OS/2-Treibern),
  den der Kernel nach dem Start wieder abgibt. Kandidaten: preload.c
  (Real Mode, CONFIG.SYS vorladen), Auswertung der CONFIG.SYS, pnp.c,
  Teile von kmain, Startmeldungen. Vorsicht: was DEVLOAD zur Laufzeit
  braucht (load_driver, mount_disk, cd_drives, Busdienste), bleibt.
  Gewinn erst messen (wdis/Map je Funktion), dann entscheiden: eigenes
  Codesegment KTEXTI hinter den anderen, Daten in einem Kernelsegment,
  beides nach dem Start mem_free; Thunks wie bei KTEXT2.
  Gemessen und ausgearbeitet in `docs/INIT-SEGMENT.md` (~18 KB Code +
  ~2 KB Texte im Kernel, 27–59 % je Treiber; Vorschlag dort: Segment vorn
  bei 10000h statt hinter DGROUP, Treiber-INIT mit Antwort `keep`).
  Treiber erledigt (25.11.2026, Auftrag des Nutzers; „Stand Treiber“ in
  `docs/INIT-SEGMENT.md`): Startfunktionen zwischen `#pragma code_seg(
  "ITEXT", "ICODE")` und `#pragma code_seg("_TEXT", "CODE")`, ITEXT
  hinter dem BSS, dcrt0 meldet `_init_start` nach INIT in `buf_off`,
  load_driver kürzt beide Deskriptoren und gibt die Seiten dahinter frei;
  mkfx `FX_FLAG_GAP` (8) lässt die BSS-Nullen aus der Datei (sonst liefen
  die Disketten voll), load_image setzt sie ein. `tools/initcheck.py`
  (Aufrufgraph aus wdis) prüft in build.sh je Treiber, dass Laufzeitcode
  nichts in ITEXT ruft. Neue Startfunktionen in Treibern gehören in
  ITEXT – initcheck ohne `--seg` zeigt Kandidaten. Geprüft: QEMU (IDE,
  NCR8XX, AHCI, SB16 mit Mitschnitt, MOUSE, RTL8139+TCPIP, Box, DEVLOAD
  /U und neu laden ohne Leck) und 86Box 386DX/40 (AHA-154x mit ZIP/CD,
  NE2000, AWE32, XCOPY, fsck sauber).
  Kernel Stufe 1 erledigt (25.11.2026; „Stand Kernel“ im Dokument):
  fünfte Codegruppe CGROUPI (ITEXT) zwischen KTEXT4 und DGROUP, Selektor
  KCODEI 328h (KCODE3_IDX + 6, NGDT + 1), `kinit_done` (k2misc.c) gibt
  am Ende von kmain die ganzen Seiten frei und macht den Deskriptor
  ungültig. Startfunktionen aus KTEXT2/KTEXT4 per `#pragma code_seg(
  "ITEXT", "CODE")` (pnp.c, cfgboot.c, PANIC-Startprüfung, procfs_boot)
  – 6,5 KB. build.sh prüft mit initcheck, dass Aufrufe über die Grenze
  von ITEXT fern sind und nur Startcode ITEXT ruft. Neue Startfunktionen
  dort hinein; was nah Laufzeit-Hilfen ruft, bleibt draußen.
  Stufe 2 erledigt (25.11.2026): kmain, config_sys & Co. stehen am Ende
  von kernel.c im ITEXT-Block (davor Thunks `kt_*` + `#define`), kernel.c
  mit `-oe=0` (sonst setzt -ox die Thunks ein), start.asm `call
  KCODEI:kmain_`, Ende über `kt_boot_end` (kinit_done, sched_start).
  Erstes Codesegment 59.164 Byte (6,2 KB frei). Neue Startfunktionen in
  kernel.c in diesen Block; ruft er eine neue Laufzeitfunktion des ersten
  Segments, braucht sie einen Thunk (initcheck meldet es).
  Stufe 3 erledigt (25.11.2026): Startfunktionen aus KTEXT2 (mem_init,
  paging_init, fd_init, pci_init, list_drives, bios_attach) am Ende ihrer
  Dateien in ITEXT (Thunks + `-oe=0` je Datei in build.sh; fat.c bleibt
  draußen); MEM/MSD zählen das freigegebene Start-Segment nicht mehr zum
  Kernel (`kinit_pg`); Texte der `vio_kputs`-Aufrufe im Startcode in
  IDATA (Gruppe CGROUPD hinter CGROUPI, Selektor KIDATA 330h, NGDT + 1),
  danach auch der Rest der Starttexte (scopy -> fscopy, panic -> pn_i,
  kw fern, stille Wörter als `ks_quiet`, k2misc/cfgboot/biosdisk/panic),
  DGROUP zusammen 62.118 -> 59.926 Byte. Falle: `c ? ks_1 : ks_2` mit `__based`-Feldern liest
  aus DS – beide Zweige auf `const char __far *` casten.
  Danach (25.11.2026): build.sh füllt das Ende von IDATA bis zur Seiten-
  grenze auf, wenn das mehr frei macht als es kostet (`IDATA_PAD`, zweites
  Binden); KTEXTP mit Nachladen bewertet und verworfen, nur PROCFS (PTEXT)
  wird ohne PROCFS= mit freigegeben – MEM „Kernel“ 290K -> 279K.

- **Fahrplan nach 6.0** (Vorschlag, Durchsicht der Pläne 15.11.2026; die
  Stelle der GUI und von 5.4 entscheidet der Nutzer): 6.1 Loop-
  Laufwerke + Auslagerungsdatei (Entscheidung des Nutzers: vor
  DoubleSpace) + DriveSpace, fat.c-Zustand je Operation (LOOP-DBLSPACE.md,
  BIGLOCK.md); 6.2 Netzwerk, Sperren je Objekt; 6.3 VirtIO (AHCI vorher erledigt), SMB/Domäne,
  `klock` entfällt; 5.4 = 5.x mit DEVLOAD; GUI/Win16 (GUI-WIN16.md)
  Stufe 0 erst nach Klärung der offenen Entwurfsfragen dort (gemeinsame
  LDT, große LDT auf 5.x, Ring 2); `DOCS=`/`DESKTOP=` (SYSTEM-DATEN.md)
  jederzeit als kleiner Schritt. Offene Punkte stehen je Dokument unter
  „Offene Punkte“/„Offene Entwurfsfragen“.

- **GUI und Win16** (abgestimmt 15.11.2026): `docs/GUI-WIN16.md` –
  Win16 nativ auch unter 5.x, GUI als eigener Prozess, CUA-Look (eigene
  Symbole; Stil als austauschbares Modul CUA/MINI (nach fvwm2)/95 und Shell
  austauschbar, Wunsch des Nutzers 25.11.2026), Desktop/Eigene Dateien, Treiber VGA/ET4000-W32/GD5434/Trio3D,
  frühes Wine als Vorlage (Lizenzstände!), Win32 später. **System und
  Daten trennen**: `docs/SYSTEM-DATEN.md` (Variablen, MOUNT wie /home,
  Netzlaufwerk). Verzeichnis `gui/` (kernel, user, gdi,
  style, shell, drv, res, include), NE-Lader nach `kernel/`.
  NE-Lader Stufe 1 erledigt (25.11.2026, Variante A des Nutzers: DLL-
  Selektoren wie OS/2 1.x von oben in der LDT, in allen Tasks gleich;
  gemeinsame Win16-LDT später): `kernel/neload.c` (KTEXT4), `ne_sh`/
  `ldt_free` (DosAllocSeg überspringt DLL-Plätze), `task.nemods`,
  `EXEC_ERR_DLL` (5); `dos_kind` nimmt NE nicht mehr als DOS-Programm.
  Geprüft QEMU (Watcom `format os2`, DLL mit `__loadds`; Test
  /tmp/claude-0/ne/q/go.sh): Importe Ordinal/Name, DLL-Daten, zwei Tasks
  teilen eine DLL, Freigabe ohne Leck. Stand und Offenes in
  `docs/GUI-WIN16.md` „Stand: NE-Lader Stufe 1“.
  Stufe 2 erledigt (25.11.2026): DLL-Start über einen Ring-3-Stummel
  (`ne_stub`, Liste auf dem Stapel der EXE), MULTIPLEDATA-Kopien je Task,
  FAPI 64h DosGetResource / 65h DosGetModHandle (Zahlen als Kennung).
  In QEMU geprüft, Stand in `docs/GUI-WIN16.md` „Stufe 2“.
  GUI-Prozess erledigt (25.11.2026, „mach mit dem kompletten Plan
  weiter“): Entscheidung zu Frage 1 – wie Windows 3.x ein Task `GUI.EXE`
  mit einer LDT, alle Win16-Programme kooperativ darin (NTASK ist 8).
  `gui/` (NE, medium, `-zu`; build.sh „GUI (Win16)“): Lader im Ring 3,
  KERNEL/USER/GDI als eigener Code mit Exporttabellen aus `gui/ordinals.txt`
  (`tools/mkexp.py`), VGA 640×480×16 über ein Schattenbild, eigener
  Mauszeiger, INT 21h der Programme über FAPI 66h `FAPI_SEGCTL`
  (SEG_INTHND -> `ne_r3int`, auch SEG_TOCODE/TODATA/REALLOC). Beispiel
  `\DEMO\HALLOW.EXE` ohne Watcom-Bibliothek. Stand, Lehren und Offenes
  in `docs/GUI-WIN16.md` „Stand: GUI-Prozess“.
  Notepad 3.1 läuft (25.11.2026, „Stand: Notepad“): Menüs, Bildlauf-
  leisten, EDIT, Dialoge, LISTBOX, COMMDLG; verschiebbare Griffe der
  lokalen Halde (LMEM_MOVEABLE), Umgebung je Task (PSP:2Ch – Selektor 0
  fiel nur in 86Box auf), Tasten bleiben im Kernelpuffer bei voller
  Schlange; Kernel SEG_REALLOC kopiert Bytes. Geprüft QEMU + 86Box
  386DX/40. Lehre: `get_bp2()` nur als `WORD ds = get_bp2();` vorn in
  einer Exportfunktion, die vor BP nichts sichert. Write und
  PROGMAN (Wunsch des Nutzers) laufen seit 26.11.2026.
  osFree-Programme als Prüfstand (25.11.2026, docs/GUI-WIN16.md „Stand:
  osFree-Programme“): Stufe 1 (Kleinkram) und 2 (Bitmaps, Zielfläche,
  BitBlt mit allen ROPs, Abbildungsmodi) gebaut; Minesweeper, Clock,
  Reversi, Taskman, Winver, osFree-Notepad laufen in QEMU. Stufe 3 (MDI
  `gui/mdi.c`, Symbole `gui/icon.c`, INI `gui/ini.c`): osFree-PROGMAN
  (mit -ml) legt Gruppen/Einträge an und startet Minesweeper. Lehre:
  `task_run` nur aus der Hauptschleife – aus einer Task (WinExec) per tsw
  direkt in die neue springen, sonst ist mainsave überschrieben. `GUI`
  ohne Programm: Shell aus SYSTEM.INI `[boot] shell=` (Wunsch des Nutzers).
  Danach (Test des Nutzers in 86Box): Minimieren/Maximieren, Systemmenü,
  TrackPopupMenu; Programme bekommen 8 KB Stapel zusätzlich (w16ldr.c
  `STK_EXTRA` – PROGMAN lief beim Durchsuchen-Dialog über); Shell auch im
  Windows-Verzeichnis/PATH. Lehre: Rahmen mit negativen Bildschirm-
  koordinaten zeichnet GDI nicht – oberste Fenster maximiert ohne Versatz.
  Standarddialoge (25.11.2026, Frage des Nutzers nach ReactOS): Vorlagen
  aus Wine comdlg32.rc deutsch in `gui/res/commdlg.rc` (LGPL-2.1+),
  `tools/rc2dlg.py` -> `build/cdlgtpl.h`; COMBOBOX `gui/combo.c`;
  Öffnen/Speichern/Suchen/Ersetzen, Farbe, Schriftart darauf (Drucken:
  „kein Drucker“), Hooks/eigene Vorlagen. Stand
  in `docs/GUI-WIN16.md` „Standarddialoge“.
  PROGMAN aus Windows 3.1 läuft (26.11.2026, „Stand: PROGMAN“; in QEMU:
  Gruppe + Programm anlegen, Notepad starten, Windows beenden, Gruppe
  aus der .GRP wieder geladen): `gui/user2.c` (GetWindow, WindowPlacement,
  Caret, Hooks, ExitWindows, KEYBOARD/SHELL-Reste), Symbole = Selektor
  eines CURSORICONINFO-Segments (DumpIcon/LockResource), Regionen als
  Rechteck, verworfene Blöcke (GlobalAlloc 0 + MOVEABLE -> GlobalLock
  NULL), veraltete gepostete WM_ACTIVATE/WM_SETFOCUS fallen weg, WM_PAINT
  ohne BeginPaint wird nach DispatchMessage gültig, WinExec sucht wie
  Windows (Windows-Verz., Aufrufer, PATH), Exporttabellen in fernem
  Segment (DGROUP), Schattenstapel der Spur je Task. Lehre: GUI.LOG und
  Modulpfade voll angeben – Programme wechseln das Verzeichnis.
  Offene Punkte danach erledigt (26.11.2026, docs/GUI-WIN16.md): Leisten
  nur bei Bedarf (SetScrollRange lo == hi, SWP_FRAMECHANGED, WM_NCCALCSIZE,
  CalcChildScroll in mdi.c), UnionRect übergeht leere Rechtecke,
  proportionale Dialogschrift (`pwt`, `dc_ptext`), Zuordnungen (WIN.INI
  [Extensions] + Vorgaben, `path_find`), DragObject, Pfeiltasten in
  Dialoggruppen. Testfalle: Pfeil im Dialog wandert jetzt wie Windows auch
  zwischen Knöpfen – Testskripte nicht mehr darauf verlassen.
  MMSYSTEM Stufe 1 (26.11.2026, Wunsch des Nutzers: Ton vor Systemsteuerung
  und TrueType; „Stand: MMSYSTEM“): `gui/mmsystem.c`, ein Strom über
  FAPI_AUDIO für die ganze GUI, Vorrat selbst gezählt (AUD_WRITE wartet,
  AUD_NOWAIT verwirft), waveOut mit Rückrufen, sndPlaySound, MessageBeep
  aus WIN.INI [sounds]; in QEMU mit SB16-Mitschnitt geprüft. Testfalle:
  run2.sh nimmt die gui.exe aus /tmp/claude-0/gt – vorher aus build/
  kopieren (sonst fehlen neue Exporte).
  Menü-Durchgang danach (26.11.2026): Enter auf gesperrtem Standard-
  knopf ohne Wirkung, Satzzeichen als VK_OEM_* statt ASCII („.“ war
  VK_DELETE), TranslateAccelerator prüft den Menüpunkt (WM_INITMENU-
  POPUP), DefWindowProc WM_QUERYENDSESSION = 1 („Windows beenden“).
  MMSYSTEM Stufe 2 (26.11.2026, „Stand: MMSYSTEM Stufe 2“): midiOut
  (MPU/FM, `gui/mmmidi.c` mit Sequenzer), `gui/mmio.c`, `gui/mci.c`
  (waveaudio/sequencer, mciSendString), Vorgaben für [mci]/[intl] in
  ini.c; MPLAYER und SOUNDREC spielen in QEMU. `SET GUITRACE=2` schreibt
  jeden Import sofort ins GUI.LOG. Testfalle: Maus in der GUI über
  /tmp/claude-0/gt/goto.py (absolut), msmouse-Bewegung ist unzuverlässig;
  QEMU beendet sich mit `-device adlib` ohne audiodev.
  Systemsteuerung (26.11.2026, „Stand: Systemsteuerung“): CONTROL.EXE mit
  MAIN/SND/DRIVERS.CPL – DLLs zur Laufzeit (LoadLibrary + LibEntry,
  `mod_of_inst`, GetProcAddress mit Namen), `gui/cpl.c` (LZEXPAND, VER,
  Stummel), LocalInit(DS, 0, n) wie Windows ans Segmentende. Lehre:
  get_bp2 nur in Exporten ohne gesicherte Register vor BP – build.sh prüft
  mit tools/bp2check.py. Test /tmp/claude-0/gt/ctl.sh, ctl1.sh N (Applet N,
  S=/W= Wartezeiten, PRE2= ohne Spur). Lehre: Python-Skripte, die Dateien
  mit Latin-1 schreiben, erst kodieren (`.encode`), dann öffnen.
  Danach (vom Nutzer in 86Box gemeldet, #GP bei „Schriftarten“): OpenFile
  ohne Pfad sucht wie Windows (`path_find`, jetzt mit WINDIR\SYSTEM),
  CreateFontIndirect(NULL) gibt 0. Lehre: Absturz nur in 86Box -> in QEMU
  eine Grenzprüfung (LSL) in fmemcpy einbauen, sie zeigt die Stelle.
  Test mit voller Windows-Installation: run2.sh mit PROG=CONTROL.EXE
  CDIR='\WINDOWS' und POST, das wtree/WINDOWS kopiert.
  Fenstergröße am Rahmen ziehen (WS_THICKFRAME, `HTSIZE`, `dg_edge`;
  vom Nutzer vermisst, 26.11.2026; in QEMU geprüft).
  Datei-Manager (26.11.2026, „Stand: Datei-Manager“; Vorschlag Punkt 1,
  vom Nutzer gewünscht): WINFILE.EXE aus Windows 3.1 läuft in QEMU –
  LISTBOX mit Owner-Draw/Mehrfachauswahl/Spalten, LBN_SETFOCUS, Kürzel
  ohne Alt im Dialog, INT 21h 11h/36h/39h/3Ah/56h/57h/6Ch, Suchzustand im
  DTA, INT 25h/26h mit Flags auf dem Stapel, MSCDEX 1500h/150Bh, FileCDR
  (Rückruf mit DOS-AX, 3900h usw. – durch Probieren). Test /tmp/claude-
  0/gt/ttt.sh WINFILE.EXE (XF="winfile.exe test.dat", QX="-cdrom t.iso";
  laufende EXE und GUI.LOG nicht kopieren – sie sind offen). Der MIT-
  Quelltext liegt nur als Nachschlagewerk im Scratchpad.
  Danach (26.11.2026): leeres Laufwerk „kein Datenträger“ (INT 21h 47h
  prüft das Medium, 59h, Systemfenster Wiederholen/Abbrechen ohne
  SetErrorMode(1)), DosQFSInfo meldet bei CDs die Größe aus dem PVD,
  LISTBOX LB_SETHORIZONTALEXTENT. Ziehen, Formatieren, Programme starten
  prüft der Nutzer. Absturz in 86Box (fstrlen auf den Datenwert von
  LB_SELECTSTRING bei Owner-Draw-Listen) behoben, geprüft 86Box P3B-F.
  TrueType (26.11.2026, „Stand: TrueType“): `gui/ttf.c` eigener Rasterer
  (glyf/cmap, 26.6, Nicht-Null, Ausfallschutz Zeilen + Spalten, 4 Schriften
  mit je 48-KB-Glyphensegment), Suche WINDIR\SYSTEM, WINDIR, \DOS\FONTS;
  GDI/EnumFonts/ChooseFont kennen die Familien. Test /tmp/claude-0/gt/ttt.sh
  PROG [s] [png] (XF= Programmdateien, TTFs von der Win-3.1-CD nur dort).
  Write läuft (26.11.2026, „Stand: Write“; in QEMU: Menüs, Tippen):
  INT 21h 47h liefert AX = 0100h wie MS-DOS (Write prüft es – daher
  „Nicht genügend Arbeitsspeicher“), Steuerelement SCROLLBAR, WM_SIZE für
  Hauptfenster erst bei ShowWindow, gehaltene DCs rechnen Ursprung/Clip
  nach `win_gen` neu, INT 21h 43h; Spur jetzt mit Rückgaben (DX:AX) und
  F12. Davor (25.11.2026): lädt (84
  Segmente – Segmenttabelle je Modul jetzt eigenes Segment), OLECLI
  (`gui/ole.c`), Atome, LocalHandleDelta, Halde auf 4 Byte, TEXTMETRIC
  korrigiert (lag ab Byte 19 verschoben), Schriftliste wie Windows 3.1;
  Werkzeug:
  `SET GUITRACE=1` schreibt vor jeder MessageBox die letzten 128 Importe
  (Modul<<12|Nummer, INT 21h als F000h|AH) ins GUI.LOG. Lehre: WRITE.EXE
  nicht zerlegen – Ursachen nur über Spur und eigene Rückgabewerte.
  Freie Schriften (Wunsch des Nutzers, 05.12.2026: „ganz ohne geht es
  nicht“): `fonts/` AT Sans/Serif/Mono = Teilmenge von Liberation 2.1.5
  (SIL OFL 1.1, reservierter Name -> umbenannt; `tools/mkfonts.py` mit
  fontTools aus fonts-liberation), Setup-Diskette 4 (`atdos-fd4.img`,
  SETUP.ID mit vier Größen) und Platte `\DOS\FONTS`; gui/ttf.c `tt_find`
  ersetzt fehlende Familien (WIN.INI [FontSubstitutes], dann feste Liste;
  nicht die Rasternamen Helv/Tms Rmn/MS Sans Serif/Courier). Dabei
  behoben: CONTROL „Schriftarten“ fragte DosFindEntry mit `*.TTF` ab – es
  nimmt nur ein Verzeichnis, die Liste blieb immer leer (vom Nutzer
  gemeldet). In QEMU geprüft (GTEST zeigt Arial/Times/Courier New).
  Gerasterte Pinsel (vom Nutzer gemeldet, 05.12.2026: Farbverlauf im
  Office-Setup „gruselig“, nur breite Streifen): gui/gdi.c `bfill` für
  Pinselfüllungen (FillRect, PatBlt/BitBlt PATCOPY – so malt das Office-Setup, Rectangle) – im 16-Farben-
  Betrieb `dpick` (Paar Grundfarben, Anteil k/16 aus der Projektion auf die
  Verbindungslinie, Cache 16 Plätze FAR) und `rfill_d` (4x4-Bayer;
  Direktzeichnen: Ebenen mit gleichem Bit über Set/Reset, sonst höchstens
  zwei Durchgänge mit Raster bzw. Gegenraster). Stifte und Text bleiben
  nächste Grundfarbe. In QEMU geprüft (GTEST-Verlauf).
  Schriften (Wunsch des Nutzers: „einen Installer wie Debian“): `COREFONT.EXE`
  (`apps/task_corefont.c`, Diskette 3) lädt die elf Pakete der Core Fonts
  per WGET von SourceForge, prüft SHA-256 (Liste aus Debians
  msttcorefonts 3.8.1), entpackt mit `apps/lzx.c` (LZX, eigene Umsetzung,
  auf dem Rechner byte-gleich mit cabextract) nach `\DOS\FONTS`. Die
  Schriften nie ins Repository/auf Disketten. Dabei behoben: WGET hielt
  Weiterleitungsziele in 128 Byte – SourceForge leitet auf ~170 Zeichen
  um, gekürzt kam eine neue Weiterleitung („Zu viele Weiterleitungen“);
  jetzt 512 (`URLLEN`). Testfalle: der TLS-Proxy dieser Umgebung stellt
  eigene Zertifikate aus – für QEMU-Tests dessen CA
  (/root/.ccr/ca-bundle.crt) an die CACERT.PEM des Testabbilds hängen.
  Vom Nutzer in 86Box (echtes Netz) gemeldet: SourceForge (Cloudflare)
  lehnt den TLS-Handshake von WGET ab, und die Spiegelnamen aus Debians
  Liste (jaist/netcologne/… .dl.sourceforge.net) gibt es nicht mehr.
  COREFONT lädt jetzt über HTTP (SHA-256 prüft), HTTPS nur als Rückfall;
  offen: warum Cloudflare unseren TLS-1.2-Handshake ablehnt.

- **Excel 5 / Word 6 im Win16-Teilsystem** (Wunsch des Nutzers, 03.12.2026,
  Disketten von ihm, nur im Scratchpad `/tmp/claude-0/xl5`, `wd6`; danach
  laut Nutzer zurück zu TrueType, Systemsteuerung, Rest von Win16): Stand
  in `docs/GUI-WIN16.md` „Stand: Excel 5 / Word 6“. Lader lädt DLLs selbst
  nach, Importe über Namen, DLL-Prologe wie Windows, LDT wächst je Prozess
  bis 2048 (05.12.2026, Wunsch des Nutzers: „4 MB waren damals Standard“;
  vorher 2048 für alle erst ab 15 MB; `kf_ldt_grow` in shrseg.c, `LDTN(t)`
  im Taskbereich; nächste Grenze bei 8 MB: Speicher, s. GUI-WIN16.md).
  Registrierungsdatenbank (Wunsch des Nutzers, 03.12.2026: „um eine
  Registry kommen wir nicht herum“): `gui/reg.c`, SHELL Reg* 1–7 auf einem
  Baum, Ablage `%WINDIR%\ATREG.REG` als Text im REGEDIT-Format, liest eine
  REG.DAT von Windows 3.1 (Format nach Wine misc/registry.c), `GUI /REG
  Datei.REG`. Innen seit 03.12.2026 (Wunsch des Nutzers) wie Win95/NT:
  unsichtbare Wurzel, Hauptschlüssel, je Schlüssel benannte typisierte
  Werte (`struct rv`), ATREG.REG als REGEDIT4 (liest auch 3.1); nach außen
  nur Windows 3.1. Volle Win32-Registrierung (HKLM/HKCU, Ex-Aufrufe,
  eigener Dienst) erst mit 7.0, Plan in `docs/GUI-WIN16.md`. Seit
  04.12.2026 (Entscheidung des Nutzers: „macht es später einfacher“)
  legen GUI.EXE und eigene Programme ihre Einstellungen schon unter
  HKEY_LOCAL_MACHINE ab (RegGetDword/RegSetDword, voller Pfad), z. B. die
  Anzeige wie NT unter `...\Services\VESA\Device0` `DefaultSettings.*`. Dazu AccessResource und Ressourcen über 64 KB (TYPELIB liest
  die 190-KB-Typbibliothek der .OLB so). Excel registriert seine
  Typbibliothek, VBA startet (MMSYSTEM timeSetEvent, gefunden mit
  `GUITRACEDLL=VBA`), Menütabelle 128 statt 32, Klasse COMBOLBOX – Excel zeigt
  sein Hauptfenster mit Menüs und Symbolleisten. Word 6: Lader trägt Importe einer DLL aus dem
  Programm nach (`pend_add`/`pend_apply`), 21 Funktionen, TOOLHELP,
  INT 21h 45h/46h/5Ch, Systembitmaps, GetSystemMenu, Klassennamen bis 47 –
  danach Systemmenü mit „Wechseln zu…“ für Nicht-MDI-Kinder, 0-Byte-
  Schreiben, Bitmaps über 64 KB – Word läuft bis zum leeren Dokument,
  Excel bis zum leeren Arbeitsblatt
  (Stand „Word 6“ in `docs/GUI-WIN16.md`;
  Testabbild `/tmp/claude-0/wd6`, xrun.sh wie xl5). Testlauf: `xrun.sh 'GUI /REG
  C:\\WINDOWS\\SYSTEM\\OLE2.REG\nGUI /REG C:\\EXCEL\\EXCEL5.REG\nGUI
  C:\\EXCEL\\EXCEL.EXE' 60 w:30 s w:30 s`, Spur entschlüsseln mit
  `/tmp/claude-0/xl5/tools/dec.py GUI.LOG`. Danach (03.12.2026, „weiter
  mit TrueType und co.“): .FOT/AddFontResource/CreateScalableFontResource,
  VER GetFileResource/VerQueryValue, COMMDLG-Hook wie Windows, Fenstertexte
  bis 255 – Stand „Schriftressourcen und Schriftarten-Bereich“ in
  `docs/GUI-WIN16.md`; Liste in „Schriftarten hinzufügen“ geht (WM_ENTERIDLE im Dialog, GDI.467 UnicodeToAnsi). Testumgebung
  `/tmp/claude-0/ct` (xrun.sh mit `m:x,y` Maus, `c`/`cc` Klick/Doppelklick;
  F11 = Vollspur an/aus). Wine-20020228 (X11-Lizenz) liegt als Vorlage unter
  /tmp/claude-0/wine02/src; Herkunft je Übernahme im Code vermerkt.

- **Eigene GUI-Programme als FX-Prozesse** (6.5; Wunsch des Nutzers,
  01.12.2026: „ich möchte, wenn es zur 6.5 geht, noch Teile der GUI drin
  haben, unsere eigenen Programme“ – Shell „Programme“, „Dateien“, Editor,
  Uhr/Rechner/Systeminfo, auf Platte und Setup-Diskette 3; dann „Win16 und
  auch Win32 später sind ja nur ein Subsystem“ -> gleich eigene FX-
  Prozesse wie am PM von OS/2, nicht in GUI.EXE eingebaut): Entwurf und
  Stand `docs/GUI-NATIV.md`. GUI.EXE ist Server (`gui/gsrv.c`, Schlange
  `\QUEUES\ATGUI`, je Kunde ein Vertreter in `wt[]`, `call16` erkennt
  Fernprozeduren am Selektor 0002h), Liste `gui/native.txt` (nur hinten
  anhängen; `tools/mknative.py` liest die Wortzahlen aus den Prototypen),
  Bibliothek `apps/atgui.c`/`atgui.h` (`Gui…`, Texte ANSI), Programme in
  build.sh `GUIAPPS` (mkfx `--gui --stack=8192`, `FX_FLAG_GUI`), WinExec
  und `GUI Programm` starten sie losgelöst. Shell ohne SYSTEM.INI:
  `X:\DOS\PROGMAN.EXE`. Dateinamen wie Windows 3.1 (Entscheidung des
  Nutzers, 03.12.2026, für die eigene Systemsteuerung CONTROL.EXE): PROGMAN,
  WINFILE, NOTEPAD, CLOCK, CALC (vorher PROGRAMM, DATEIEN, NOTIZEN, UHR,
  RECHNER), Quellen `apps/task_progman.c` usw.; INI-Namen bleiben, alte
  Einträge setzt PROGMAN um; Titel deutsch, kein Microsoft-Produktname
  (`docs/GUI-NATIV.md` „Programme starten“). Rückport nach 5.x offen. Textsitzungen im Fenster (Wunsch des Nutzers, 03.12.2026: „Dos-Box und
  die Eingabeaufforderung gibt es nur im Vollbild“): `CONHOST.EXE`
  (`apps/task_conhost.c`), Kernel `kfg` (Sitzung mit den Tasten, `vio_fg()`
  liefert sie; `fg` nur noch Bildschirm), `EXEC_WINDOW`, FAPI 6Fh
  `FAPI_VIOWIN`, Alt+Eingabe, Grafik -> Vollbild, GDI OEM_FIXED_FONT; GUI
  startet Text-/DOS-Programme über CONHOST. Stand und Grenzen in
  `docs/GUI-NATIV.md` „Textsitzungen im Fenster“; geprüft QEMU + 86Box
  386DX/40 16 MB (Test /tmp/claude-0/86b/conw.sh VM). Lehre: eine neue
  Sitzung erbte die NUL-Handles eines losgelösten Aufrufers – task_create
  gibt ihr jetzt die Konsole. 5.x: offen (dort kein `kfg`). Systemsteuerung `CONTROL.EXE` (`apps/task_control.c`, Wunsch des
  Nutzers, 03.12.2026; Symbole CP*.ICO): Farben, Maus, Tastatur, Datum/
  Uhrzeit, Land (COUNTRY= in der CONFIG.SYS), Klang, Schriftarten; WIN.INI
  mit den Schlüsseln von Windows 3.1, GUI.EXE liest sie beim Start
  (`win_ini`); neue Kernaufrufe SetSysColors/Set-/GetDoubleClickTime/
  SwapMouseButton. Stand in `docs/GUI-NATIV.md` „Systemsteuerung“. Geprüft in QEMU mit `\DEMO\GTEST.EXE` (Testskript
  /tmp/claude-0/gn/run.sh "Befehl" Wartezeit [k:taste w:s s]).
  Shell „Programme“ erledigt (`apps/task_progman.c`, Abschnitt in
  `docs/GUI-NATIV.md`); Symbole `tools/mkicons.py` -> \DOS\GUI (build.sh
  `HDGUI3`). Testfalle: QEMU hart beenden verliert GUI.LOG und INI
  (Plattencache) – zum Prüfen die Oberfläche über das Menü beenden.
  „Dateien“, „Notizen“, Uhr, Rechner, Systeminfo erledigt
  (`apps/task_winfile.c`, `task_notepad.c`, `task_clock.c`, `task_calc.c`,
  `task_sysinfo.c`). Testfalle: QEMU-sendkey mit
  deutscher Belegung – `:` = shift-dot, `\` = alt_r-minus.
  Tempo gegen Windows 3.1 (02.12.2026, Bezug: 386-Abbild des Nutzers mit
  MS-DOS 6.22/QEMM/Windows 3.1, in 86Box mit seiner Konfiguration – nur zum
  Testen, nicht im Repository; Messung und Tabelle in `docs/GUI-NATIV.md`
  „Tempo gegen Windows 3.1“): Suche in `user_paint_pending` (wuchs mit
  `zmax`), Scheduler-Schleifen bis `task_top` statt NTASK, Kinder/Rahmen
  nur im aufgedeckten Bereich ungültig (`inval_kids`, `nc_part`),
  `EnableWindow`/Aktivieren zeichnen nicht mehr alles darunter neu,
  Hintergrund unter Menüs gesichert (`gdi_save`), schnellere Zeichen-
  routinen. Lehre: DGROUP von GUI.EXE ist voll (192 Byte frei) – neue
  Puffer per seg_new. Messplatz /tmp/claude-0/86b/sp (cmp.sh, lat.py,
  Stichproben mit LDT/CR3 in der lokalen 86Box-Kopie).
  Vorgemerkt für 6.6 (Nutzer, 01.12.2026, „theoretisch“; kein Plan): Kern
  und Win16-Teilsystem trennen – GUI.EXE nur Server, Win16 eigener Prozess
  wie die FX-Programme (`docs/GUI-NATIV.md` „Vorgemerkt für 6.6“).
- **Auslagerungsdatei Teil 1 erledigt** (Entscheidung des Nutzers,
  15.11.2026: gehört in 6.1, vor DoubleSpace – „fällt auf bei den kleinen
  Rechnern mit 2 bis 4 MB“; in QEMU geprüft: 4 MB – sechs FreeDOS-Boxen
  gleichzeitig (2,1 MB ausgelagert), jede danach benutzt (DIR, FreeDOS-
  MEM), alle beendet -> Datei wieder 0 KB belegt, Speicher genau wie
  vorher; XT.COM (1 MB XMS mit Mustern, dann 4 weitere Boxen, dann
  prüfen) „XMS OK“ – die XMS-Kopie über VWIN/RWIN holt ausgelagerte
  Seiten per Ring-0-Seitenfehler; XCOPY \DOS nebenbei, alle Kopien
  gleich; SHUTDOWN mit ausgelagerten Boxen, fsck sauber; zweiter Start
  nimmt die vorhandene Datei; isapc 2 MB drei Boxen (1,5 MB
  ausgelagert); 32 MB ohne Datei unverändert): `kernel/swap.c`
  (KTEXT2). Datei `SWAPPER.DAT` (versteckt+System), `SWAPPATH=[X:]\Verz
  [KB]` in CONFIG.SYS (landet in der Systemumgebung), ohne Angabe bei
  RAM <= 16 MB und Start von Platte X:\SWAP (Entscheidung des Nutzers:
  eigenes Verzeichnis – nicht im Stamm, nicht in \DOS\SYSTEM, das SYS/
  ATSYS ganz kopieren und das später schreibgeschützt werden soll;
  angelegt, wenn es fehlt), 2×RAM, 2–8 MB, `OFF`; SYS und ATSYS lassen
  Systemdateien aus den Unterverzeichnissen weg (falls jemand SWAPPATH
  doch dorthin legt). Nach dem Anlegen schließt swap_boot die Datei
  einmal und öffnet sie neu – sonst stand bis zum Herunterfahren 0 Byte
  mit belegten Clustern im Verzeichnis (DIR, CHKDSK). `SWAPPATH=C:\`
  (Stamm) geprüft;
  höchstens 65.532 KB. Beim Start (`swap_boot` nach der Dateitabelle):
  öffnen/anlegen über `kf_kopen` (Eintrag des Kernels, IFS_F_WRITE –
  niemand sonst kann sie öffnen, löschen, kopieren), `ifs_setsize` auf
  die Größe (Nullen, einmalig), `blk_flush`, dann `ifs_bmap` -> Bereiche
  in einem Kernelsegment (Kopf `struct swhdr`, Bereiche, Bitmap der
  4-KB-Plätze), Puffer 4 KB unter 16 MB (`kseg_dma`, ISA-Busmaster).
  E/A `kf_swap_rw` (kernel.c): direkt über den Treiber in den Puffer,
  ohne Cache, unter Treibersperre; abgelehnt, wenn der Task mitten im
  eigenen Auftrag für dieses Gerät steht. Ausgelagerter Eintrag: P = 0,
  `PTE_SWP` (400h), Platz in Bit 12–31, W/U/OWN bleiben. Auslagern
  (`swap_out(n)`, Uhr-Verfahren über das Zugriffsbit, Hand je Task/Seite
  im Kopf): erst Eintrag umsetzen (CR3 neu, wenn die laufende Box), dann
  Seite in den Puffer, schreiben, Seite frei – alles unter der Kernel-
  sperre (klock_enter zählt): wer die Seite in dem Moment braucht, wartet
  und liest danach. Nie: Seiten 0–Fh (IVT/BDA, HMA-Umlauf auf 0–64 KB),
  A0–C7, F0–10F, oberhalb 640 KB ohne PTE_OWN (EMS-Rahmen, ROM, Bild,
  dp_phys), EMS-Seiten, Seitentabellen. Auslöser: `vp_alloc`/
  `vp_alloc_hi` (Box-Speicher, 16 Seiten) und `mem_get` (Programme, n +
  16, bis 16 Runden – Segmente brauchen Seiten am Stück) nach dem Cache
  (mem_reclaim) und den geparkten Boxen. Einlagern: `swap_pf` aus
  v86_exc (#PF, vor vga_pf/rom_cow), dp_trap (DPMI) und neu aus Ring 0
  (start.asm `.k0`: Vektor 14 im Kernel -> swap_pf, eingelagert ->
  IRETD, sonst fault wie bisher); `swap_pf` sichert dabei den Deskriptor
  VWIN (alle Boxen teilen ihn, lwin legt ihn um, während man schläft).
  v86_copy (fremder Zusammenhang) holt Seiten über `swap_need`. Frei-
  geben über `pte_drop` (vp_free oder Platz frei) in v86_destroy,
  emb_unmap, dmem_unmap, UMB 11h. FAPI_MEMINFO ab CX >= 30
  (`MEMINFO_V61`) swap_kb/swapped_kb, MEM zeigt „Auslagerungsdatei n K,
  davon belegt m K“. Platz dafür: mount_disk/mount_one/nd_free nach
  `kernel/blkmnt.c` (KTEXT2; next_drive, subst_drv nicht mehr static);
  erstes Codesegment 64.872 Byte, DGROUP 65.386, KTEXT2 ~55,8 KB.
  Grenzen: Programme (Segmente) werden nicht ausgelagert (Teil 2, wie
  OS/2 1.x je Segment: Deskriptor „nicht vorhanden“, #NP beim Laden des
  Selektors; Entscheidung des Nutzers, 15.11.2026: erst auf `main`, dann
  nach `5.x` zurück für 5.4 – dort ohne Paging, der 286 kann Segmente
  auslagern; damit wird `PROTECTONLY=NO` (Kompatibilitätsbox fest im
  Speicher) auch auf 2-MB-Rechnern brauchbar). Reihenfolge nach dem
  Vorbild OS/2 1.x (`MEMMAN=SWAP,MOVE`, abgestimmt 15.11.2026): (1) Code-
  segmente verwerfen statt auslagern – neu aus der EXE laden (keine
  Schreibzugriffe; Prüfsumme beim Laden gemerkt, beim Nachladen
  verglichen – passt sie nicht, wurde die EXE überschrieben: Programm
  mit Meldung beenden); #NP fällt meist im Ring 0 beim IRET/RETF zurück
  ins Programm (irq0, FAPI-Rücksprung) oder beim Taskwechsel; (2)
  Segmente verschieben (MOVE: Lücken schließen, nur die Basis im
  Deskriptor ändern – auf 5.x das eigentliche Problem, 64-KB-Segmente
  brauchen Seiten am Stück); (3) Datensegmente in SWAPPER.DAT. Die
  Kompatibilitätsbox bleibt wie bei OS/2 1.x fest im Speicher (ihre
  640 KB im Hintergrund wegschreiben wäre Kür, später entscheiden),
  Schritt 1 und der Box-Teil von Schritt 2 erledigt (in QEMU geprüft, 4 MB:
  EDIT, FM, drei Boxen, dann 7ZA -mx=9 – über Port E9h mitgezählt:
  Code mehrfach verworfen und nachgeladen, nie gescheitert; EDIT und FM
  arbeiten danach normal; 16 MB XCOPY/Box/CHKDSK/SHUTDOWN, fsck sauber):
  `kernel/codeswap.c` (KTEXT2), `kernel/task.h` (struct task, T_*, LDT()
  aus kernel.c; task[], nldt, image_units nicht mehr static). code_note
  beim Laden (Laufwerk, Pfad, Wortsumme des Codes in einem Kernel-
  segment `cs_sel`, NTASK × 264 Byte); code_drop: Uhr-Verfahren über das
  Accessed-Bit von LDT-Eintrag 0 aller Teilhaber (nicht current, keine
  Box, nicht von Wechselmedien – Diskette/CD/ZIP/Loop, das Medium kann
  gewechselt sein), Pages frei, Eintrag P = 0, `task.code_gone`; code_np (Vektor 11,
  Fehlercode 0004h = LDT-Index 0): unter klock neu laden (oder einem
  anderen Task mit demselben Code mitgeben), Summe vergleichen, alle
  Teilhaber umsetzen. start.asm: `.k0` nimmt Vektor 11 und 14 (kx_call),
  der Ring-3-Weg prüft Vektor 11 vor dpmi_trap (Taskwechsel in einen
  Task, dessen Code weg ist – neue Tasks starten mit UCODE im TSS).
  Schritt 2 für Box-Seiten: `swap_make_run(n)` (swap.c) – Umzugs-Bitmap
  der Box-Seiten unter 16 MB (512 Byte im Segment sw_sel), ersten Lauf
  aus freien und umziehbaren Seiten suchen, Box-Seiten in Seiten
  außerhalb kopieren (`mem_alloc_out`, mem.c; `mem_used`), sonst aus-
  lagern. mem_get: unpark, swap_make_run, code_drop, swap_out. Anlass:
  ohne das scheiterte 7ZA („zu viele Dateien“ – DosAllocSeg(0) fand
  keine 16 Seiten am Stück, Auslagern gibt Seiten verstreut frei).
  Schritt 2 Rest und Schritt 3 erledigt (17.11.2026, Wunsch des
  Nutzers; codeswap.c): `seg_compact(n, cur)` – Bitmap „Seite gehört
  einem verschiebbaren Datensegment“ in einer geliehenen Seite (über
  SCRATCH2, erste 128 MB), erstes Fenster aus n Seiten, in dem alles frei
  oder verschiebbar ist; nur Segmente kleiner als n (sonst gewinnt der
  Umzug nichts – vorher blieb es bei einem 64-KB-Segment); freie Seiten
  des Fensters per `mem_take` (mem.c) festhalten, Segmente in neue Seiten
  kopieren, nur die Basis im Deskriptor ändern (img_unit bei Eintrag 1),
  Erfolg nur, wenn das Fenster danach ganz frei ist (sonst schöbe mem_get
  endlos). Verschiebbar: Eintrag 1 und DosAllocSeg-Segmente von FX-
  Programmen, keine Aliase, keine Boxen, keine Tasks mitten in einer
  Operation (`kf_in_op` – sie könnten eine lineare Adresse halten), den
  laufenden Task nur aus seg_alloc (`seg_cur`). Grundlage: der Kernel
  fasst Programmsegmente nur über Selektoren an (far_copy lädt den
  Selektor neu, Taskwechsel laden die Register aus dem TSS).
  `seg_out` (Uhr über alle Tasks/LDT-Einträge, Accessed-Bit als zweite
  Chance): Segment in k Plätze am Stück (`swap_run_alloc`, swap.c,
  `swap_page_io`), Deskriptor P = 0, base_lo = erster Platz, base_hi =
  `SW_MARK` (A5h), Seiten frei, Zähler über `kf_seg_acct`. Zurück:
  `code_np` nimmt jetzt jeden LDT-Selektor – `seg_np` lädt unter klock
  (Speicher über seg_compact/code_drop/seg_out/swap_out), Plätze frei;
  start.asm leitet auch Vektor 12 (#SS, Stapel = Eintrag 1) aus Ring 3
  und Ring 0 dorthin. Scheitert das Zurückholen (oder das Nachladen von
  Code), endet nur das Programm (`kf_abort_current`) statt Kernel-Panik
  (vorher gesehen: CMD-Code bei zerstückeltem Speicher nicht nachladbar
  -> Panik; code_load nimmt jetzt auch seg_compact/seg_out). DosFreeSeg/
  task_end geben ausgelagerte Segmente über `seg_drop_sw` frei. mem_get:
  unpark, swap_make_run, seg_compact, code_drop, seg_out, swap_out.
  Test `\DEMO\FRAGTEST [/S:kb] [/W] [/B]` (nur Platte): kleine Segmente
  mit Muster bis der Speicher voll ist, jedes zweite frei, dann 64-KB-
  Segmente, am Ende alle Muster prüfen. In QEMU (6 MB, Datei 8 MB):
  allein 16-KB-Löcher -> vorher 1, jetzt 15 große Segmente; zweite
  Sitzung hält 153 × 16 KB (/W), erste bekommt alle 64 × 64 KB, dabei
  2.108 KB ausgelagert, danach prüft die zweite fehlerfrei (zurückgeholt),
  Datei wieder 0 KB, freier Speicher wie vorher. Gegenprobe 4 MB: XCOPY
  (gleich, fsck sauber), Box, CHKDSK, EDIT. Unter 3,5 MB hat jeder Task
  nur 64 LDT-Einträge – dort wird die LDT eher voll als der Speicher.
  Nicht geprüft: 286/5.x (Rückport für 5.4), DPMI-Boxen daneben,
  verworfener Code bei geänderter EXE.
  Auslagerung unter Last (05.12.2026, Anlass: Office-4.2c-Setup auf dem
  386 mit 4 MB, in QEMU mit 4 MB nachgestellt): (1) alter Fehler, jede
  Auslagerung auf IDE – `kf_swap_rw` schickte 8 Sektoren je Auftrag,
  IDE.SYS schreibt aber nur einen; von jeder ausgelagerten Seite kam nur der
  erste Sektor an (Prüfsummen über Port E9h: Zurücklesen direkt nach dem
  Schreiben lieferte die alten Daten). Schreiben jetzt je Sektor wie
  blk_write. (2) seg_out setzt den Eintrag vor dem Schreiben auf „nicht
  da“ (während des Plattenwartens laufen andere Tasks; ein Zugriff gibt #NP
  und wartet in seg_np – vorher ging dabei Geschriebenes verloren). (3)
  Riegel `swap_excl` (swap.c) über sw_buf und das Zurückholen eines
  Segments: drv_lock gibt beim Warten die Kernelsperre ab, sonst füllte ein
  anderer derweil sw_buf oder holte dasselbe Segment doppelt; gewartet
  wird je Takt über kf_ufs_block; wer die Laufwerkssperre des Geräts
  selbst hält, bekommt sofort einen Fehler. (4) SEG_REALLOC (ne_segctl)
  holt den Speicher vor `bkl_hold` – vorher Verklemmung (Kernelsperre
  festgehalten, Auslagern wartet auf die Laufwerkssperre, deren Inhaber
  auf die Kernelsperre), und holt ein ausgelagertes Segment vor SEG_TOCODE/
  REALLOC zurück (`seg_in`; vorher „gescheitert“). Versucht und verworfen:
  auch Segmente des gerade anfordernden Programms auslagern (GUI.EXE ist
  mit 4 MB fast allein) – FRAGTEST füllte damit RAM und Datei und konnte
  danach nichts mehr zurückholen; Segmente brauchen Seiten bzw. Plätze am
  Stück, das lässt sich so nicht sicher machen.
  Geprüft: QEMU 4 MB IDE (FRAGTEST allein; zwei Sitzungen – die zweite
  hält 69 × 16 KB, die erste holt 36 × 64 KB, 1,4 MB ausgelagert, beide
  prüfen fehlerfrei), 86Box 386DX/40 4 MB AHA-154x (FRAGTEST fehlerfrei,
  280 KB ausgelagert).
  Win16-Code und Zurückholen (06.12.2026, Auftrag des Nutzers nach dem
  Office-4.2c-Setup von CD auf dem 386 mit 4 MB: Kernel brach die GUI mit
  „Ausgelagertes Datensegment nicht zurückzuholen (kein Speicher)“ ab):
  (1) Codesegmente (Win16, per SEG_TOCODE) werden ausgelagert und
  verschoben wie Daten – der Kernel hält nie Zeiger in Programmcode, auch
  der laufende Prozess darf ihn abgeben (wie Windows seinen DISCARDABLE-
  Code); ein Sprung hinein gibt #NP, seg_np holt ihn. Nie: Einträge, die in
  allen LDTs gleich sind (`NE_SH`, DLLs des Kernel-Laders – fehlte auch für
  Daten), Eintrag 0 (code_drop). (2) Zurückholen aus Ring 3: start.asm
  kx_call legt den Rahmen in `np_frm` ab (gs fs es ds PUSHAD Vektor
  Fehler(4) EIP CS(50) EFLAGS ESP SS(62)); seg_np darf dann eigene
  Segmente verschieben (seg_compact cur = 1) und – außer dem geholten und
  denen in CS/SS/DS/ES/FS/GS (`so_keep`) – auslagern (`so_self`); die Uhr
  sieht Code und Daten zusammen, kalte Daten gehen vor heißem Code. Neue
  Anforderungen (mem_get) lagern Daten des eigenen Prozesses weiter nicht
  aus (s. oben). Gemessen über Port E9h (QEMU 4 MB): vorher pendelten zwei
  64-KB-Codesegmente (je 16 Seiten am Stück, nur das andere Segment gab so
  eine Lücke frei), danach 2,2 MB GUI-Daten fest und 1,7 MB Code im Kreis;
  jetzt kaum noch Pendeln. Geprüft: QEMU 4 MB (Office-Setup bis zum
  Kopieren, FRAGTEST zwei Sitzungen fehlerfrei), QEMU 16 MB (Office Minimal
  bis zum Neustart, Shell zeigt die Gruppe), 86Box 386DX/40 4 MB AHA-154x
  (FRAGTEST fehlerfrei; Office-Setup s. docs/GUI-WIN16.md).
  Office 4.2c mit 4 MB bis zum Ende (06.12.2026, Auftrag des Nutzers
  „Probier es aus“): (1) das Setup las ganze Verzeichnisse immer wieder neu
  – der Platten-Cache schrumpfte unter Druck auf 0 (`bc_reclaim` jetzt mit
  Untergrenze `BC_FLOOR` 16 Seiten), und die GUI bestimmte die Dateigröße
  beim Öffnen über eine Suche im ganzen Verzeichnis (gui/krnl.c `f_open`
  jetzt über FAPI_SEEK ans Ende). (2) „Problem bei der Registrierung des
  OLE-Servers“: der Kernel hatte REGSRV abgebrochen („Programmcode nicht
  nachladbar“ bzw. „Ausgelagertes Datensegment nicht zurückzuholen“) – sein
  Speicher-Thread wachte auf, während die GUI eine Datei schrieb; die GUI
  hielt fast den ganzen Speicher und durfte mitten in der Operation nichts
  abgeben (gemessen über Port E9h: 16 KB frei, Datei zu einem Drittel
  belegt, alle Kandidaten `kf_in_op`). Jetzt warten seg_np und code_np ohne
  Sperren je einen Takt und versuchen es erneut (`np_nap`, höchstens 30 s),
  und seg_out_i übergeht ein Segment, für das kein Lauf in der Datei frei
  ist, statt aufzugeben. regcli.c wartet bis 30 s auf den Dienst (vorher
  3 s, danach galt er als tot); mit GUITRACE=2 schreibt die GUI jeden
  Auftrag an REGSRV ins GUI.LOG (`rc_trace`). Geprüft: QEMU 4 MB (Office
  Minimal bis zum Neustart, Gruppe mit Word/Excel/PowerPoint), 86Box
  386DX/40 4 MB AHA-154x (ebenso, ~40 min ab Start, Kopieren ~7 min).
  Office-Programme mit 4 MB (06.12.2026, „Kannst du es testen“; Stand
  in `docs/GUI-WIN16.md` vor „LDT wächst nach Bedarf“): codeswap.c – beim
  Zurückholen aus Ring 0 darf der Prozess wie aus Ring 3 eigene Segmente
  abgeben (außer dem geholten und denen in DS/ES/FS/GS des Kernelcodes),
  `seg_out` (mem_get) nimmt eigene Segmente, solange ein Viertel der
  Auslagerungsdatei frei bleibt; `seg_pin` hält das Segment von
  SEG_REALLOC fest. GUI: IsBadCodePtr ohne P-Bit (Excel hielt ausgelagerte
  Codesegmente für Segmentnummern -> kaputte Fensterprozeduren), GetFree-
  Space mit Auslagerungsdatei, call16 bricht bei Zeigern ohne LDT/RPL 3 ab
  statt #GP, Suche mit Attribut 08h = Bezeichnung, PowerPoint-Funktionen.
  Geprüft QEMU 4 MB (Word: Tippen, Speichern, Beenden; Excel bis zur Mappe
  mit SWAPPATH 16 MB) und 86Box 386DX/40 4 MB (Word). Offen: Laden bei
  Bedarf (LOADONCALL – der Lader liest heute alle Segmente, Word 3,2 MB,
  Excel 3,5 MB), Zellinhalte in Excel (erledigt 07.12.2026, s. unten),
  PowerPoint ab „Tips und Tricks“.
  Testumgebung /tmp/claude-0/o43 (`qp.sh "GUI-Befehl"`, IMG=, M=; inst.img
  = installierte Platte aus 86Box).
  Seitenweise Auslagerung für Programme (07.12.2026, Frage des Nutzers
  „man kann linear auslagern, wenn man es auf den 386er optimiert?“ und
  Entscheidung: „der 286er ist ja hier obsolet“ – **Segment-Auslagerung
  (codeswap.c: Code verwerfen, Segmente verschieben, `seg_out`/`seg_np`)
  gibt es nur noch auf `5.x`, für den Rückport; `main` lagert Seiten aus**):
  `kernel/segpg.c` (KTEXT5). Programmbereich linear 1–2 GB (PDE 256–511,
  die 1:1-Einträge dort löscht `sa_init`; Boxen bekommen die Einträge ohne
  U-Bit, `sa_box_pd`), je Segment ein Platz zu 64 KB (16 Seiten, 16.384
  Plätze, Bitmap + Seitentabellen in einem Kernelsegment), Deskriptorbasis
  roh ohne KALIAS (`sa_is`: Basis 40000000h–7FFFFFFFh, `sa_lp`, `sa_desc`).
  Seiten: vorhanden, `PTE_LAZY` (genullte Seite beim ersten Zugriff),
  `PTE_SWP` (Platz der Auslagerungsdatei in Bit 12–31). DosAllocSeg und
  SEG_REALLOC (`sa_resize`, an Ort und Stelle) geben nur Zusagen
  (`sa_room`: Zugesagtes + neu <= verfügbarer Speicher + freie Plätze der
  Datei, sonst Fehler beim Anlegen statt beim Zugriff); Programmcode und
  -daten lädt `load_image` Seite für Seite (`sa_fill` über SCRATCH2),
  EXE-Segmente des NE-Laders zieht `exe_move` in den Bereich, Treiber und
  DLL-Segmente des Kernels bleiben physisch am Stück. Seitenfehler aus
  Ring 3 und Ring 0 -> swap_pf -> `sa_pf`/`sa_in` (Riegel `swap_excl` wie
  die Boxen); ein Zugriff auf eine nie belegte Seite (alter Deskriptor im
  Segmentregister nach Freigabe/Verkleinern) bekommt eine genullte Seite.
  Auslagern `sa_out(n)`: Uhr über die Plätze und das Zugriffsbit, Platz in
  der Datei je Seite (`swap_run_alloc(1)`). mem_get: unpark,
  swap_make_run, dann bis 16 Runden sa_out/swap_out. Damit braucht kein
  Segment mehr Seiten am Stück, nichts wird verschoben, und das Programm,
  das Speicher anfordert, gibt einfach seine kalten Seiten ab. MEMINFO
  zieht zugesagte und ausgelagerte Seiten von Programmen/AllocSeg ab.
  Geprüft QEMU 4 MB: FRAGTEST (500 kleine + 64 × 64 KB, fehlerfrei), Word
  6 mit 7-MB-Datei (Laden ~2 min, Tippen, Speichern, Beenden), Excel 5 mit
  16-MB-Datei bis zur leeren Mappe. Danach (07.12.2026, Auftrag des
  Nutzers „Ok. Los.“): Excel meldete in einem Teil der Läufe beim Start
  „Nicht genügend Arbeitsspeicher“ – die Spur zeigte LoadMenu = 0 davor,
  dessen DosAllocSeg scheiterte (über Port E9h nach Grund unterschieden)
  in `sa_ptab`: die Seite für eine neue Seitentabelle des Programmbereichs
  (je 4 MB linear) kam aus `mem_alloc` ohne Auslagern. Jetzt über
  `kf_mem_get` (lagert aus, kann schlafen – der Platz ist vorher belegt,
  eine derweil angelegte Tabelle wird genommen). Geprüft QEMU 4 MB:
  6 von 6 Läufen bis zur leeren Mappe (vorher 1 von 4 bzw. 2 von 6
  gescheitert), 86Box 386DX/40 4 MB AHA-154x: Excel bis zur leeren Mappe
  in unter 5 min. Dort zeigte sich vorher ein zweiter, älterer Fehler
  (QEMU prüft Segmentgrenzen nicht): GUI.EXE #GP in gdi_dib – Excel hat
  RLE-gepackte Bitmaps (BI_RLE4), gdi_dib las sie als ungepackt über das
  Segmentende. Jetzt entpackt `dib_unrle` (gui/gdi.c) RLE4/RLE8 in ein
  eigenes Segment (gdi_dibhdr merkt die Art in `dib_rle`); StretchDIBits/
  SetDIBits kennen RLE noch nicht.
  Laden bei Bedarf (07.12.2026, „Ok. Weiter.“): Codesegmente ohne PRELOAD
  (NE-Flag 40h) legt gui/w16ldr.c nur an (Seiten erst beim Zugriff), macht
  sie zu Code und dann „nicht vorhanden“ (FAPI_SEGCTL `SEG_ABSENT` – Code
  zuerst, die CPU prüft den Typ vor P: als Daten gab es #GP statt #NP).
  Kernel neload.c `ne_r3np` (aus dpmi_trap über ne_r3int): #NP aus Ring 3
  auf ein eigenes Segment mit P = 0 -> Handler des Prozesses (`SEG_NPHND`,
  `ne_nphnd[]`), Stapel Selektor/IP/CS/FLAGS, IP auf dem Befehl. GUI
  `np_entry` (gcrt.asm) -> `np_load`: Datei neu öffnen (`hdr_read`),
  Inhalt + Relokationen (`seg_read`), Prologe nur dieses Segments
  (`fix_prologs(w, s)`), SEG_TOCODE. Kommt der Zugriff mitten aus dem
  Lader (LibEntry), sichert np_load nh/tsel/lh/Stelle/Spur-Stummel und
  stellt sie her; `np_busy` lässt den Tonthread warten. Lehren: DosOpen
  nimmt einen Pfad im DS (fernen Modulpfad erst nach `lpath` kopieren);
  Spur-Stummel (GUITRACE) aus dem Nachladen brauchen ebenfalls TOCODE.
  `SET GUILAZY=0` lädt alles beim Start. own_seg (neload.c) nimmt jetzt
  auch Einträge mit P = 0 (belegt = access ≠ 0). Ein #NP im Ring 0 (Kernel
  liest über einen Zeiger in ein nie benutztes Codesegment) bliebe ein
  Abbruch – Programme laden einen Selektor vorher immer selbst. GUI-DGROUP:
  ein gemeinsamer MZ-Puffer für dep_scan/hdr_read/ord_byname (sonst 48 Byte
  zu viel). Geprüft QEMU 4 MB: Excel bis zur Mappe in 12 statt 18 s, Word
  bis „Tips und Tricks“ und Menü Extras; 86Box 386DX/40 4 MB AHA-154x: Excel
  bis zur leeren Mappe.
  Danach (07.12.2026, „Ok. Mach beides“): (1) Code verwerfen wie Windows
  DISCARDABLE – die GUI meldet fertig geladene Codesegmente mit NE-Flag
  1000h aus der Datei per `SEG_DISCARD` (6); segpg.c merkt den Platz
  (`SA_DB`, 2 KB hinter den Seitentabellen in `sa_sel`). Findet `sa_out`
  eine kalte Seite in so einem Platz, gibt `sa_disc` das ganze Segment
  frei (P = 0, Seiten wieder „beim ersten Zugriff“, nichts in die Datei),
  das #NP-Nachladen holt es neu (`np_load` erkennt Codesegmente an `fpos`,
  nicht mehr nur `lazy`). Nur Prozesse mit SEG_NPHND, nur Code mit P = 1,
  nicht wenn der Selektor in den obersten 512 Byte eines Kernelstapels
  eines Threads des Prozesses steht (Rücksprung nach Ring 3, gesicherte
  DS/ES: dort gäbe es #NP im Ring 0, das niemand nachlädt). pend_apply
  übergeht verworfene Segmente (beim Neuladen löst der Lader direkt auf).
  (2) DLL-Segmente des Kernel-NE-Laders ziehen nach dem Laden in den
  Programmbereich (neload.c `dll_move`, `neseg.sa`: `pg` ist dann die
  lineare Seite; attach legt den Alias per `sa_desc` mit D_ALIAS an,
  mod_free gibt per `sa_free` frei, ne_pages zählt sie nicht mehr – sie
  stehen bei den Programmen). Vorlagen der Instanzdaten (MULTIPLEDATA)
  bleiben am Stück (inst_copy liest physisch). Geprüft QEMU 4 MB: Excel bis
  zur Mappe (14 Segmente verworfen, 12 s), Word mit Tipps-Dialog und den
  Menüs Extras/Datei/Ansicht (52 verworfen); QEMU 16 MB: Test-DLL (Code +
  gemeinsame Daten, zwei Aufrufe, zweimal geladen) liegt im Programmbereich
  und rechnet richtig; 86Box 386DX/40 4 MB AHA-154x: Word bis zum Dokument
  und durch die Menüs. Mit GUITRACE legt jedes
  Neuladen ein neues Stummel-Segment an (LDT-Einträge).
  Win16 nach Wine (07.12.2026, Auftrag des Nutzers: „Das was wine
  unterstützt.“; Stand in `docs/GUI-WIN16.md` „Win16 nach Wine“):
  Ordinalzahlen aus den 16-Bit-Specs von Wine 2002 (`ordinals.txt` mit
  vierter Spalte = C-Funktion, mehrere Module je Funktion), neuer Code in
  `gui/k16x.c`/`u16x.c`/`g16x.c` mit `GXFLAGS` (large, `-zc -zt0 -zdp` –
  DGROUP von GUI.EXE ist voll; ohne `-zdp` überschrieb der Code DS),
  Kernel FAPI_SEGCTL 7–11 (Alias, Deskriptor lesen/setzen nur auf Alias
  in eigenen Segmenten, Selektoren ohne Speicher, große Blöcke über
  `sa_new_run`), COM lesen ohne Warten (retry Bit 1). Metadateien, Pfade,
  Bögen, SaveDC, Selektoren, große Blöcke, Systemzeitgeber, Zeichenhilfen
  aus Windows 95. Test `\DEMO\W16TEST.EXE`, geprüft QEMU 4 MB und 86Box
  386DX/40 4 MB (26 OK). Zweiter Teil (07.12.2026, 86Box 386DX/40 4 MB: 64 OK ohne Netz): WINSOCK
  (`gui/wsock.c`, Kernel-Sockets nicht blockierend, Warten mit Yield),
  DDEML (`gui/ddeml.c` auf echten DDE-Nachrichten, Klasse `#DDEML`,
  Broadcast-Haken `ddeml_initiate`), TOOLHELP (`gui/thelp.c`), SOUND/
  KEYBOARD/DISPLAY/MOUSE (`gui/s16x.c`), MMSYSTEM-Rest (`gui/mm16x.c`),
  Reg*Ex in reg.c, MapSL/MapLS, __0040H. Diskette 3 war voll: COREFONT,
  DIFF, PATCH, SED, HEXEDIT auf Diskette 4 (`HDDOS4`). W16TEST in QEMU
  4 MB 71 OK (mit RTL8139 und Echo-Dienst auf dem Rechner), Excel 5 bis
  zur Mappe. Nicht gebaut: was Wine nur als „stub“ führt, dazu
  GetDCState, CreateDIBSection. Registeraufrufe danach (07.12.2026,
  Wunsch des Nutzers): keybd_event, mouse_event, SwitchStackTo/Back, K327,
  NetBIOSCall, DebugBreak in `gui/gcrt.asm` (Makro `REGCALL`, Rahmen bei
  `rg_ss:rg_sp`, C-Teil `rg_*` in user.c), Exporte fest in mkexp.py. Dabei
  FloodFill behoben (füllte Zeilen bis zur Notbremse neu – auf dem 386 2
  min). W16TEST 77 OK in QEMU und 86Box 386DX/40. Lehre: in 86Box
  „hängende“ Tests erst mit Zeitstempeln messen – oft nur langsam.
  Danach (07.12.2026, Wunsch des Nutzers): GetDCState/SetDCState,
  GetDIBits und CreateDIBSection in gdi.c – DIB-Abschnitt = eigenes
  Segment im DIB-Format neben einer Bitmap, Abgleich Bits -> Bitmap vor
  dem Zeichnen/BitBlt (`tgt`, `blt`-Hülle mit `blt_src`), zurück bei
  GetMessage/PeekMessage/Yield/GetDIBits (`gdi_dsflush`), nur geänderte
  Punkte. W16TEST 89 OK in QEMU und 86Box 386DX/40. Lehre: drei
  Meldungstexte in gdi.c (Texte in DGROUP) ließen Excel 5 mit #GP an
  wechselnden Stellen enden – DGROUP von GUI.EXE hat keinen Spielraum;
  neue Texte in gdi.c/user.c/krnl.c fern (`__far`, `glogfn`), DGROUP in
  der Map (FDC0h) vor und nach jeder Änderung vergleichen.
  Excel-Zellinhalte (07.12.2026, Auftrag des Nutzers; `docs/GUI-WIN16.md`
  „Excel: Zellinhalte“): fünf Lücken in USER/GDI – WM_ACTIVATEAPP und
  WM_NCACTIVATE fehlten (Excel hielt sich für inaktiv, verwarf jede
  Eingabe, Zeichen kamen doppelt), ScrollDC füllte die Region nicht,
  SelectClipRgn mit Region wirkte nicht, CS_OWNDC fehlte (`dc_own`,
  Merker Bit 1 in `dcs.client`), SetWindowPos ignorierte den Rang (jetzt
  für Kindfenster); Regionen sind Rechtecklisten (`struct clip`, fern).
  Geprüft QEMU 8/4 MB (Text, Zahl, Formel, Blättern, Zellrahmen), Word,
  NOTEPAD, W16TEST 89 OK; 86Box 386DX/40 4 MB (Excel, W16TEST). Lehren:
  vorübergehende Ausgaben ins GUI.LOG als eine Zeile über einen fernen
  Puffer und `glogfn` (Hexziffern ohne Textkonstante – auch ein
  "0123456789ABCDEF" landet in DGROUP und ließ GUI.EXE mit #GP enden);
  QEMU vor dem Lesen des GUI.LOG mit Strg+Alt+Entf beenden (sonst fehlt
  der Rest im Plattencache); das Testabbild fragt nach einem harten Ende
  erst nach CHKDSK (J/N) – die erste Taste geht dorthin.
  PowerPoint 4 (07.12.2026, „Ok“ des Nutzers zum Vorschlag): SetParent
  macht ein Fenster mit Elternfenster zum Kind (PowerPoint hängt seine
  Symbolleisten-Dialoge so ein, sie lagen bei (0,0) über der Titelleiste).
  Danach (07.12.2026, „Ok. Mach“): call16 setzt DS nach dem Codesegment
  der Prozedur (`ds_of_code`, krnl.c – DLL: Autodata, Programm: Instanz
  der laufenden Task; Zwischenspeicher 8 Einträge, verworfen bei
  w16_load/w16_free/task_reap) statt nach der Instanz des Fensters, und
  DWL_DLGPROC (Versatz 4) liefert/setzt die Dialogprozedur (`dlg_dwlproc`).
  PowerPoint zeichnet damit die Knöpfe als 3D-Flächen, Excel zeigt Schrift
  und Größe in der Symbolleiste. Geprüft QEMU (PowerPoint, Excel, Word,
  W16TEST 89 OK) und 86Box 386DX/40 (W16TEST). Offen: Beschriftungen,
  grauer Grund, Schaltflächen der Symbolleisten – Stand in
  `docs/GUI-WIN16.md` „PowerPoint 4: Symbolleisten“. Lehre (wieder):
  jede Prüfausgabe mit einem Text oder einer Variable in user.c/gdi.c
  kann DGROUP wachsen lassen – PowerPoint stürzte dann mit #GP ab, und
  der Fehler sah aus wie eine Folge der eigentlichen Änderung. Vor jeder
  Bewertung eines Laufs DGROUP in der Map prüfen (FDA0h).
  Danach (07.12.2026, „Machen wir erst Office fertig … Danach das
  Drucken“): Kind-Dialoge (dlg.c `dlg_from`) behalten Stil/Lage/Rahmen der
  Vorlage statt Popup mit Dialograhmen – PowerPoints Leiste und Halter
  schrumpften sonst gegenseitig in WM_SIZE, bis der Stapel des Programms in
  seine Daten lief (das waren die „ungültigen Farben“ und CallWindowProc
  mit 0); „#32770“ mit 30 Zusatzbytes, Fensterbytes bis 64 (`wxt` fern),
  win_move ohne Änderung ohne Meldungen und WM_MOVE der Kinder relativ zum
  Elternfenster, WM_NCCALCSIZE an Programmfenster, GWL_STYLE-Hälften,
  EnumFonts mit Arial/Times New Roman/Courier New über den Ersatz
  (`tt_alias`). PowerPoint bis zur leeren Präsentation. Geprüft QEMU
  (PowerPoint, Excel, Word, Shell, W16TEST 89 OK), 86Box 386DX/40
  (W16TEST). Offen: „Unzureichende Systemressourcen“ nach der leeren
  Präsentation – `docs/GUI-WIN16.md`. Danach laut Nutzer: Drucken.
  AutoLayout-Auswahl danach erledigt: Rahmen-Statics (SS_*FRAME) schneiden
  Geschwister nicht mehr aus (`clip_window`; unsere Geschwister schneiden
  sich sonst immer, Windows nur mit WS_CLIPSIBLINGS), ein DC behält die mit
  SelectClipRgn gewählte Region über die Neuberechnung (`dcrg`, gdi.c).
  Schriften im Abbildungsmodus: LOGFONT-Höhe logisch -> Gerät beim
  Verwirklichen, Textmaße logisch (`font_tt_`, `LSX`/`DSX`). PowerPoint
  zeigt die leere Präsentation mit Platzhaltertexten; die Meldung
  „Unzureichende Systemressourcen“ davor bleibt offen.
  Danach (08.12.2026): GetProcAddress/FreeLibrary für alle eingebauten
  Module (`IS_BMOD`, vorher nur 100h–10Fh – ATPCL ist 113h), OpenFile mit
  OF_EXIST findet eingebaute Module im Systemverzeichnis (PowerPoint nahm
  ohne ATPCL.DRV den Bildschirm als Drucker), Systemsymbole IDI_HAND..
  ASTERISK, SS_ICON, MessageBox mit Symbol. Dazu GDI: RectVisible über
  die Abbildung, Rectangle ohne Stift wie Windows, Musterpinsel als
  Mischfarbe (`PB_MONO` für einfarbige) – Folienhintergründe mit Verlauf
  vollständig. Meldung weiter offen (nur bei leerer neuer Präsentation).
  Fenstertabelle `NWND` 64 -> 96 (Zoom-Dialog ohne Eingabefeld: alle 64
  Plätze belegt, CreateWindowEx gab still 0); Fenstertexte nur noch im
  fernen Segment (`w_text`), DGROUP danach FA00h.
  Access 2.0 (08.12.2026, Wunsch des Nutzers; `docs/GUI-WIN16.md`
  „Access 2.0“): Systembitmaps OBM_BTNCORNERS/BTSIZE/SIZE, Bitmap-
  Ressourcen über 64 KB (`big_bitmap`), INT 21h 1Fh/32h/5E00h/68h,
  GetProcAddress mit Namenstabellen über 16 KB, GetTempFileName zählt
  bei offener Datei weiter. WHOIS auf Diskette 4 (Diskette 3 voll).
  Danach: TOOLHELP NotifyRegister meldet NFY_STARTTASK/EXITTASK/
  DELMODULE (`th_notify`, thelp.c), TASKENTRY.hTaskParent stimmt
  (`th_set_parent`) – das Setup wartete darauf und läuft jetzt ganz
  durch; CATCHBUF wie Windows. Danach Access selbst: GlobalAlloc rundet
  auf 32 Byte, Haken WH_CBT/WH_CALLWNDPROC werden gerufen (MFC 2.x),
  GetModuleFileName für eingebaute Module = Systemverzeichnis, WS_VISIBLE
  und WM_SETREDRAW wie Windows – Access öffnet NWIND.MDB und zeigt
  Tabellen (QEMU 8 MB). Danach Titel (GetPrivateProfileString mit
  Vorgabe = Ziel), WS_MAXIMIZE beim Anlegen, Laufwerksliste (COMMDLG
  schickte Win32-CB_GETLBTEXT 148h statt 408h), Strg+F4 im MDI –
  Formulare laufen; Berichte brauchen einen Drucker (als Nächstes laut
  Nutzer: Drucken). Lehre: Win16-CB_*/LB_* sind WM_USER + n, nie die
  Win32-Nummern 14xh/18xh. Lehre: Daten-Haltepunkt über `-s` + gdb (`watch
  *(unsigned short*)linear`) findet, wer einen Stapelwert schreibt, ohne
  fremden Code zu zerlegen.
  Drucken Stufe 1 (08.12.2026, nach Office laut Plan des Nutzers;
  `docs/GUI-WIN16.md` „Drucken“): `gui/print.c` – eingebauter „AT-DOS
  Laserdrucker“ (ATPCL), Druckerkontext = Speicher-DC mit einfarbiger
  Seitenbitmap in Streifen (gdi.c `TBR`), PCL-Raster an LPTn/Datei,
  Escape/StartDoc/…/PrintDlg/ExtDeviceMode. Test /tmp/claude-0/prn/pt.sh +
  pcl2png.py (W16TEST druckt nach W16TEST.PRN). DGROUP von GUI.EXE jetzt
  FD10 (die Stummel mit Texten sind raus). Access-Berichte drucken (Vorschau
  und LPT1); dafür MM_TWIPS-Tabelle, META_ESCAPE (MFCOMMENT) und
  PeekMessage mit altem WM_QUIT behoben. Lehre: hängt ein Programm nur
  ohne Spur, F11 im Hänger zeigt die Schleife.
  WinG 1.0 (08.12.2026, Upload des Nutzers, SDK nur in /tmp/claude-0/wing;
  `docs/GUI-WIN16.md` „WinG 1.0“): eingebautes Modul WING (`gui/wing.c`) auf
  DIB-Abschnitten (jetzt auch über 64 KB, Abgleich mit Abzug der Bits),
  INT 31h für Win16 (`dpmi31`), Kernel SEG_SETDESC schaltet das D-Bit eigener
  Codesegmente. CUBE, DOGGIE, HALFTONE, TIMEWING laufen in QEMU. Test
  /tmp/claude-0/wing/run.sh PROG (K= Tasten, W2= Wartezeit), run8.sh mit
  256 Farben, 86Box /tmp/claude-0/86b/wing.sh PROG. Danach (08.12.2026):
  Kacheln großer Blöcke mit Grenze bis zum Blockende wie Windows 3.1
  (DOGGIE #GP nur in 86Box), `sel_limit` 32 Bit; REGSRV startet bei Bedarf
  über regcli (Wunsch des Nutzers, nicht mehr RUN= in der CONFIG.SYS,
  `docs/REGISTRY.md`); Palettenverwaltung für 256 Farben in `gui/pal.c`
  (Wunsch des Nutzers, `docs/GUI-WIN16.md` „Palettenverwaltung“; PALANIM
  läuft, NUMCOLORS jetzt 20 wie Windows). True Color (32 Bit, `PIX` 32 Bit,
  `TC` = bpx 4, `docs/GUI-NATIV.md` „True Color“); gdi.c hat dafür ein
  zweites Codesegment GDI2_TEXT (`#pragma code_seg`) – neue Bitmap-/DIB-
  Funktionen dorthin, gdi_TEXT ist knapp.

- **MSCDEX in der DOS-Box** erledigt (17.11.2026, für 6.1 abgestimmt;
  in QEMU mit einer genisoimage-CD und einem Testprogramm geprüft – nur
  im Scratchpad): BOXSHELL leitet INT 2Fh AH = 15h über INT E0h 20h (AL
  = Unterfunktion) an `mscdex` (redir.c, KTEXT3); ändert der Kernel AX
  nicht, stellt BOXSHELL AH = 15h wieder her (CF dabei über PUSHF
  sichern – CMP zerstörte es). CD-Laufwerke = AT-DOS-Laufwerke mit
  2048-Byte-Blöcken (`kf_cd_blocks`, kernel.c; ISO-Loop zählt mit),
  Blöcke lesen über `kf_cd_read` (blk_read, sel 0 = im DMABUF lassen).
  Unterfunktionen 00 (Zahl/erstes), 01 (Liste ohne Treiberkopf), 02–04
  (Dateinamen aus dem PVD), 05 (VTOC), 08 (absolut lesen), 09 (schreib-
  geschützt), 0B (AX 5AD8h, BX ADADh), 0C (2.21), 0D (Buchstaben), 0E/0F
  nicht unterstützt, 10 Geräteauftrag: IOCTL-Eingabe 0/1/4/6/7/8/9/10/
  11/12/15 (Größe aus dem PVD – Treiber melden oft FFFFFFFFh), READ LONG
  (gekocht, HSG oder Red Book), Öffnen/Schließen/Abspielen/Halt als
  „erledigt“, sonst 8103h. Keine CD-Audio-Wiedergabe. MSF ohne 32-Bit-
  Mul/Div. Ergebnis: 1500h BX=1 CX=4 (E:), 1505h CD001, 1508h Block 16,
  1510h Größe 175 = ISO, 1502h Copyright-Datei. Offen: echte Spiele mit
  MSCDEX-Prüfung (beim Nutzer), CD-Audio.
  Diskette dafür: CUT, HEAD, TAIL, WC, UNIQ, TR, COMPRESS nur noch auf
  der Platte (`HDDOS`), danach 105 KB frei. EMS-Seiten nicht; die Datei wächst nicht; XMS-/
  EMS-Grenzen der Boxen rechnen den freien Platz der Datei noch nicht
  mit (eine Box sieht nur den freien RAM als XMS). DPMI-Programme unter
  Auslagerung (DOOM) noch nicht geprüft – in 86Box auf dem 386 mit 4 MB.

- **Loop-Laufwerke Stufe 1 erledigt** (6.1, nur lesend; in QEMU geprüft:
  ISO in 1-KB-Lücken auf FAT16 zerstückelt (6 Stücke, 2048er-Blöcke über
  Stückgrenzen), Diskettenabbild in 3 Stücken, feste VHD mit Partitions-
  tabelle, IMG und ISO auf einer CD (ISO im ISO); DIR/TYPE/COPY, Inhalte
  gleich (md5), Schreiben -> „schreibgeschützt“, DEL/REN der Datei ->
  „wird benutzt“, Aushängen mit aktuellem Laufwerk abgelehnt, DOS-Box
  (`command /c dir e:\sub`), CHKDSK des Abbilds, MEM nach Ein-/Aushängen
  gleich, SHUTDOWN mit eingehängten Abbildern, fsck sauber; isapc 4 MB):
  `kernel/loop.c` (KTEXT2) – je Loop ein Kernelsegment mit Kopf (`struct
  lhdr`) und Stücken zu 8 Byte (Stelle in der Datei, Sektor des Trägers,
  in 512er-Einheiten; binäre Suche, letzter Treffer gemerkt). `loop_read`
  liest über `blk_read`/`blk_read_n` des Trägers (also über seinen Cache,
  vorausgelesen bis Stückende), 2048er-Blöcke von hinten Sektor für Sektor
  nach DMABUF (über Stückgrenzen), Träger-CD: Block holen und Teil nach
  vorn. blk[].drv = `DRV_LOOP` (-2, `IS_FLOPPY` ist jetzt `== -1`),
  unit = Platz; blk_read_n verzweigt vor dem Cache (das Loop-Gerät wird
  nicht gecacht), blk_write -> schreibgeschützt, disk_blk zählt Loops
  nicht (FDISK). fat.c `ifs_bmap` (fern, statt eines Eintrags in `struct
  ifs_driver` – spart DGROUP): Kette einmal ablaufen, benachbarte Cluster
  zusammen; ISO9660.IFS braucht keinen Aufruf (eine Datei = ein Stück ab
  `fsdata`). Erkennung in loop_attach: „CD001“ bei 8000h -> ISO (2048),
  „conectix“ in den letzten 512 Byte -> feste VHD (Typ 2, Fußteil weg),
  am Anfang -> dynamisch (abgelehnt), sonst BPB in Sektor 0 -> ganzes
  Gerät (`mount_one`), Partitionstabelle -> `mount_disk`. Nutzbar sind
  nur ganze Blöcke (Größe abgerundet – kein Lesen hinter dem Dateiende).
  Bindeglied kernel.c `loop_glue` (FAPI 59h `FAPI_LOOP`, LOOP_ATTACH/
  DETACH/INFO, mit Kernelsperre): Datei über einen Eintrag der Datei-
  tabelle offen (owner -1, gehört dem Kernel; damit greift `in_use` für
  DEL/REN/OPEN_RW), Buchstabe über next_drive/nd_free, Aushängen prüft
  `drives_busy` (aus drv_unload herausgelöst) und ruft vol_drop.
  `FAPI_ERR_FRAG` (FFF8h) für über 8.188 Stücke. `NBLK` 8 -> 12, `NLOOP`
  4, `loop_sel[]` in DGROUP. `LOOP.EXE` (nur auf der Platte, `mount`/
  `umount` in LINUX.MAC). Platz: `list_drives` nach k2misc.c (erstes
  Codesegment 64.897 Byte, DGROUP 65.264). Die Diskette war danach voll
  (ATSYS.COM fehlte!) – AWELOAD nur noch auf der Platte (`HDDOS`), 6,6 KB
  frei. Grenzen: Medienwechsel am Träger (Abbild auf CD/ZIP) erkennt das
  Loop-Gerät nicht (liest dann Falsches/Fehler) – aushängen vor dem
  Wechsel.
  Stufe 2 erledigt (16.11.2026; in QEMU geprüft: Disketten-Abbild per
  `LOOP=E:,C:\FL.IMG` beim Start, Plattenabbild mit Partitionstabelle
  per LOOP, je COPY/MD/XCOPY von 70 Dateien, `command /c copy` aus der
  Box, CHKDSK der Loop-Laufwerke, `/RO`-Abbild bleibt bytegleich,
  Aushängen, SHUTDOWN; danach fsck auf Platte und Abbildern sauber,
  Dateien gleich): kernel.c blk_write -> `loop_write` (loop.c: lmap,
  dann blk_write des Trägers mit DMABUF – über dessen Cache, verzögert;
  bc_sync gilt dabei mit, das Sauber-Bit geht sofort durch). Nur lesend
  (`lhdr.ro`): `LOOP_RO` (DX Bit 8 von LOOP_ATTACH, LOOP.EXE `/RO`),
  Attribut R der Datei (nicht bei DoubleSpace/DriveSpace-Containern –
  MS-DOS/Windows legen DRVSPACE.nnn mit R an; Wunsch des Nutzers,
  17.11.2026, in QEMU geprüft: Container mit SHR, LOOP beschreibbar,
  COPY/MD, CHKDSK, cvfchk 0 Fehler, fsck sauber, Inhalt gleich), ISO,
  Träger CD; LOOP_INFO meldet es als
  `LOOPK_RO` in kind. loop_undo ruft ifs_clean vor vol_drop. SHUTDOWN:
  ifs_shutdown in Laufwerksreihenfolge, Daten des Loop-Laufwerks landen
  nach dem Sauber-Bit des Trägers noch in dessen Datenbereich (nur
  Inhalt, keine FAT – unschädlich), danach blk_flush. CONFIG.SYS
  `LOOP=[X:,]Datei[,/RO]` -> LOOP1..LOOP4 in der Systemumgebung (sichtbar
  in SET), `loop_boot` nach swap_boot (Meldung „LOOP Datei -> X:“);
  ATTACH-Kern als `loop_att(a3)` aus loop_glue herausgelöst. Erstes
  Codesegment danach 65.450 Byte (70 frei!), DGROUP 65.492 – vor
  weiterem Kernelcode Seltenes nach KTEXT2. CONFIG.SYS-Kopfzeilen
  gekürzt (3.796 Byte). Grenzen: Datum der Abbilddatei bleibt beim
  Schreiben stehen; Medienwechsel am Träger weiter nicht erkannt.
  DoubleSpace/DriveSpace 6.x lesend erledigt (16.11.2026; in QEMU
  geprüft mit zwei in Python gebauten Containern – `MSDSP6.0`/JM und
  `MSDBL6.0`/DS, 3 MB innen, spc 16, dcluster -2, Leersektoren zwischen
  Bootblock/FAT/Stamm, gepackte, rohe, verkürzte (Rest Nullen) und
  unbelegte Cluster; Packer und Prüf-Entpacker im Scratchpad: LOOP E:/F:,
  COMP aller Dateien gleich, Schreiben/MD -> schreibgeschützt, CHKDSK,
  `command /c copy` aus der Box, Aushängen, SHUTDOWN, fsck sauber):
  loop.c erkennt beim Einhängen die Kennung bei 3 im ersten Sektor der
  Datei (vor dem Anlegen des Segments: `ifs_bmap` nur des ersten
  Stücks), Art `LOOPK_DBL` (5), immer nur lesend. Hinter den Stücken
  `struct dblh` (bei `lhdr.dbo`, höchstens DB_OUT = 48 Byte, beim
  Übersetzen geprüft) und zwei 8-KB-Puffer (entpackter Cluster, gepackte
  Daten) – höchstens 8.188 - 2.062 Stücke. Lage wie dmsdos
  `doc/cvfinfo.doc` (GPL, nur gelesen): Superblock 36 MDFAT - 1, 39
  Bootblock, 14 FAT, 41 Stamm (beide relativ zum Bootblock), 45
  dcluster (mit Vorzeichen); innere Sektoren < res -> Bootblock + lba,
  < Stamm -> FAT, < Daten -> Stamm, sonst Cluster ((lba - din) >> sh) +
  2: MDFAT-Eintrag (Cluster + dcluster) `u c hhhh llll ? s21`, l + 1
  Sektoren ab s + 1, roh kopieren oder entpacken, fehlender Rest Nullen,
  zuletzt entpackter Cluster gemerkt (`dblh.cl`). Entpacker DS/JM eigene
  Umsetzung nach dmsdos `dblspace_dec.c` (Bits ab dem niedrigsten in
  16-Bit-Worten, Bitleser `struct dz` auf dem Stapel – DGROUP ist voll;
  Gleichlauf 113Fh). Lehre: `f() | (f() << 8)` – die Reihenfolge der
  Aufrufe legt C nicht fest, Watcom rief die rechte zuerst (gepackte
  Cluster scheiterten). Spc nur Zweierpotenz bis 16 (DriveSpace 3 hat
  64 – abgelehnt). Nicht geprüft: ein echter Container von MS-DOS 6.22
  (beim Nutzer in 86Box). KTEXT2 danach 60.948 Byte.
  DriveSpace schreibend erledigt (16.11.2026; in QEMU geprüft mit den
  beiden Python-Containern, Generator jetzt mit richtiger BitFAT und 2 MB
  frei, Prüfer `cvfchk.py` im Scratchpad: packt mit der nachgebauten
  dmsdos-Routine aus, gleicht BitFAT gegen MDFAT und FAT gegen MDFAT ab,
  schreibt das innere Abbild für fsck/mtools): MD + XCOPY /S, DEL,
  Ersetzen einer großen durch eine kleine Datei, COPY aus der Box, DEL
  auf DS, CHKDSK, Aushängen, SHUTDOWN – danach je 0 Fehler, fsck
  sauber, Inhalte gleich, 66 von 81 bzw. 93 von 117 Clustern gepackt;
  XCOPY \DOS bis das innere Laufwerk voll ist (381/381 Cluster, 327
  gepackt, alles gleich); 2,6 MB Zufall in einen Container mit 2 MB
  Platz -> „Datenträger oder Verzeichnis voll“, danach BitFAT genau wie
  vorher. loop.c: `struct dblh` (64 Byte) mit dst/dend (Datensektoren
  der BitFAT: Bootblock + Superblock 43 + 2 bis vor „MDR“ im letzten
  bzw. vorletzten Sektor; ohne MDR nur lesend), spf, mdn (MDFAT-
  Sektoren), f16 (innere Cluster >= 4085), jm (MSDSP), ver (Version im
  Packkopf, aus dem ersten gepackten Cluster, sonst JM 0 / DS 2 wie
  dmsdos), dirty, busy. Segment jetzt Kopf + Stücke + 42 KB: Cluster,
  gepackt, zwei FAT-Sektoren, Packer 4.096 Köpfe + 8.192 Ketten (Lehre:
  `DB_SIZE` > 32.767 als `int` wurde negativ – kseg_alloc bekam einen
  Riesenwert, „kein Platz mehr frei“; Konstanten mit U). `dbl_io`:
  Bootblock/reserviert, FAT (Kopie 2 der inneren BPB liest Kopie 1,
  Schreiben dorthin verworfen – der CVF hat nur eine), Stamm direkt;
  Datensektor in den Cluster-Puffer, `dirty`. `dbl_sync`: Nullsektoren
  am Ende weglassen (h), `dz_pack` (eigener Packer, Gegenstück zum
  Entpacker: Hash über 3 Byte, Ketten bis 16 tief, Abstand bis 4.414,
  nie über eine 512-Byte-Grenze, Gleichlauf 113Fh an jeder Grenze und
  am Ende) – nur wenn mindestens ein Sektor gespart wird, sonst roh;
  `bf_alloc` sucht l freie Sektoren am Stück ab `hint` (Wort FFFFh
  überspringen), schreibt Daten, setzt BitFAT, hängt MDFAT um, gibt die
  alten frei; kein Platz -> an Ort und Stelle, wenn der neue nicht
  größer ist, sonst -3 (fat.c reicht -2/-3 jetzt als IFS_WP/IFS_FULL
  durch). `dbl_fatw`: neuer FAT-Sektor gegen den alten – Einträge
  ungleich 0 -> 0 geben MDFAT-Eintrag und Sektoren frei (`dbl_free`);
  FAT12 über die Sektorgrenze mit je einem Byte der Nachbarsektoren.
  Sync-Punkte: Clusterwechsel, kernel.c `klock_leave` am Ende jeder
  Operation (`loop_vsync(vkey - 1)` unter der Laufwerkssperre), vor dem
  Wechsel der Laufwerkssperre in vol_lock, `blk_flush` (`loop_sync_all`:
  nur Loops, deren Laufwerk niemand hält und die nicht `busy` sind;
  `vk_owner` dafür nicht mehr static), loop_drop. Grenzen: scheitert das
  Schreiben erst am Ende einer Operation (voll), bleibt der Cluster
  gepuffert und wird beim nächsten Mal versucht – die Operation selbst
  meldet dann keinen Fehler; freier Platz = der des inneren FAT (keine
  Schätzung wie MS-DOS); DoubleSpace-Version bei leeren DS-Containern
  geraten (2). Erstes Codesegment 65.502 Byte (18 frei!), KTEXT2 65.323
  (213 frei!) – vor weiterem Kernelcode Platz schaffen (Seltenes nach
  KTEXT3 oder ein viertes Segment).
  DriveSpace 3 lesend und schreibend erledigt (16.11.2026; Stufe 7,
  Zielrechner P3B-F und schneller, kein eigenes FAT32-im-Container-
  Format): loop.c erkennt es wie dmsdos an mehr als 16 Sektoren je
  Cluster oder Versionsbyte 51 = 3 (`dblh.d3`). MDFAT 5 Byte je Eintrag,
  102 je Sektor (2 Byte Rest; Index durch 102 nur 16 Bit – Cluster bis
  65.535): s24, Byte 3 Bit 1 = zerstückelt, l6 << 2, Byte 4 h6 | 40h
  ungepackt | 80h belegt; `struct mde` + `md_get`/`md_put` für beide
  Formate. Zerstückelte Cluster (Windows legt sie an, wenn der Platz
  nicht am Stück reicht): erster Sektor = Liste (Anzahl, je Stück 3 Byte
  Sektor - 1 und Länge - 1 << 2), gepackte Daten ab (Anzahl + 1) · 4 im
  ersten Sektor, ungepackte ab dem nächsten Sektor; gelesen über
  `fr_list` (Liste nach DB_HEAD), freigegeben über `md_rel` (alle
  Stücke) in dbl_free und dbl_sync; an Ort und Stelle wird ein
  zerstückelter Cluster nie überschrieben (voll -> -3). Verfahren SQ ist
  rohes Deflate (RFC 1951) hinter „SQ“ + Version – eigener Entpacker
  `sq_unpack` (Bit für Bit über kanonische Codes wie puff, Tabellen in
  DB_HEAD; gespeicherte, feste und eigene Blöcke). Geschrieben wird JM
  (dmsdos: DriveSpace 3 nimmt JM-0-0/JM-0-1), Packer wie bisher, Kette
  jetzt als Ring über 8.192 Stellen (gelesen wird nur bis 4.414 zurück).
  Die 32-KB-Puffer (entpackt 0, gepackt 8000h) liegen in einem zweiten
  Segment (`loop_sel2`, 64 KB, `dblh.ds/oo/io`; bei 6.x zeigen sie wie
  bisher ins erste); `loop_fr[2]` gibt beide frei. Segment 1 neu
  geordnet: dblh, T1, T2, HEAD, PREV, dann (nur 6.x) OUT/IN. In QEMU
  geprüft mit einem in Python gebauten Container (`mkcvf3.py`, innen
  FAT16 140 MB mit 64 Sektoren je Cluster; SQ über zlib roh: dynamisch,
  fest, mit leerem gespeicherten Block; JM, roh, kurz; jeder 4. Cluster
  zerstückelt, Stück 2 hinten) und Prüfer `cvfchk3.py` (beide im
  Scratchpad): LOOP, COMP aller 15 Dateien gleich, XCOPY /S hinein,
  DEL der Dateien mit zerstückelten Clustern, Ersetzen, COPY aus der Box,
  CHKDSK, Aushängen, SHUTDOWN – danach 0 Fehler (BITFAT/MDFAT/FAT),
  fsck des inneren und des Trägerlaufwerks sauber, 17 Dateien gleich.
  Erstes Codesegment 58.454, KTEXT4 18.881, DGROUP 61.682 Byte. Nicht
  geprüft: ein echter Container aus Windows 95 Plus!/98 (beim Nutzer).
  PACKDISK Stufe 1 erledigt (16.11.2026, `apps/task_packdisk.c`, nur auf
  der Platte – HDDOS): `/CREATE Datei MB [/DS3] [/RATIO:n] [/V:Name]`
  legt einen leeren Container an – Superblock (Kopie des Bootblocks +
  MSDSP6.0, 36/39/41/43/45, Version 2 bzw. 3, 57 „16  “/„12  “, 62
  Größe in MB), BITFAT ab Sektor 1, MDFAT (dcluster -2), Bootblock
  (innen: 1 reservierter Sektor = Bootblock, eine FAT, 512 Stamm-
  einträge, F8h), FAT direkt dahinter, Stamm (mit Bezeichnung), Daten,
  „MDR“ im letzten Sektor; Aufteilung in 6 Runden angenähert (innen =
  Datensektoren × Packrate, höchstens 65.518 Cluster, FAT12 unter 4.085),
  Datenbereich per DosNewSize (Nullen). DS6 bis 512 MB, DS3 bis 2047 MB.
  `/CHECK Datei [/F]`: Größe über DosFindEntry im Verzeichnis (DosSeek
  meldet die Stelle nicht zurück), Belegung der Datensektoren als Bitmap
  in bis zu 8 DosAllocSeg-Segmenten (4 Mi Sektoren = 2 GB); Durchgang 1
  MDFAT gegen FAT (verloren = belegt im MDFAT, frei im FAT; /F nullt den
  Eintrag), Längen, Bereiche, Stücklisten, Überschneidungen; Durchgang 2
  BITFAT gegen die Bitmap (/F schreibt sie neu). Packrate in Zehnteln und
  geschätzter freier Platz (ohne 32-Bit-Mul/Div: `mulu`, `udiv`). Ein
  eingehängter Container ist in Benutzung (Meldung „erst LOOP X: /D“).
  ERRORLEVEL 0/1/2 (behoben)/3/4. In QEMU geprüft: 20-MB-DS6 (innen
  FAT16 40 MB) und 10-MB-DS3 (innen FAT12 20 MB) angelegt, eingehängt,
  XCOPY /S, CHKDSK, ausgehängt, /CHECK „Keine Fehler“; der DS3-Test-
  container mit SQ und Stücken ebenso; eine Kopie mit drei eingebauten
  Fehlern (BITFAT-Bit gelöscht, freies Bit gesetzt, verlorener Cluster)
  – alle drei gemeldet, /F behoben, danach fehlerfrei, Inhalte gleich;
  außerhalb cvfchk.py/cvfchk3.py 0 Fehler, fsck der inneren Abbilder und
  des Trägers sauber, 30 Dateien gleich. Unbekannt bleibt, ob MS-DOS
  6.22/Windows einen von PACKDISK angelegten Container annimmt (beim
  Nutzer in 86Box). Offen: `/COMPRESS`.
  Test mit Spielen (16.11.2026, in QEMU): DOOM 1.9 Shareware und Digger
  per XCOPY in je einen 20-MB-Container (DS6 und DS3), COMP gleich,
  `doom -timedemo demo1` und Digger vom Container in der Box, CHKDSK,
  PACKDISK /CHECK, cvfchk/fsck danach sauber. Dabei behoben: (1) eine
  geparkte Box kannte Laufwerke nicht, die nach ihrem Start eingehängt
  wurden (LOOP, DEVLOAD) – „Ungültiges Laufwerk“; BOXSHELL gleicht die
  CDS jetzt vor jedem Programm ab (`cds_sync`: neue eintragen, aus-
  gehängte mit Flags C000h löschen, vorhandene behalten ihr
  Verzeichnis). (2) Ein beschreibbar eingehängtes Abbild ließ sich von
  anderen öffnen (PACKDISK /CHECK lief auf den eingehängten Container) –
  loop_attach setzt IFS_F_WRITE auf dem Eintrag des Kernels, damit
  greift open_for_write. Vom Nutzer in 86Box: echter MS-DOS-6.22-
  Container (DriveSpace Version 2, innen 453 MB FAT16, 8-KB-Cluster,
  65.509 Cluster) angelegt – vom Nutzer in 86Box: NC und Spiele laufen
  vom eingehängten Laufwerk; PACKDISK /CHECK meldet aber 1.492 Sektoren
  „belegt, als frei markiert“ und 1 umgekehrt – vermutlich liest PACKDISK
  (und damit auch der Schreibweg in loop.c, gleiche Deutung) etwas am
  echten Format falsch. Dafür `/CHECK … /V` (erste Abweichungen mit
  Sektor, Cluster, rohem MDFAT-Eintrag, FAT-Wert und Aufbau). Danach lief
  beim Nutzer ScanDisk unter MS-DOS (keine Meldung) – seitdem stimmen
  alle 32.559 Cluster mit der BITFAT überein (die Deutung des Formats
  gilt; die 1.492 lagen vermutlich an einer veralteten BITFAT – DRVSPACE
  schreibt sie verzögert –, die ScanDisk still neu schrieb). Übrig: 17
  Sektoren „frei, als belegt markiert“ am Stück direkt am Datenanfang
  (ab 1.123, Daten ab 1.107; Aufbau: Bootblock 801, MDFAT ab 258,
  dcluster 0011h) – unschädlich, Herkunft offen (evtl. von MS-DOS
  reserviert); dort kein /F, unser Schreibweg nimmt nur freie Bits.
  Danach schrieb der Nutzer unter AT-DOS in den Container (257 Cluster
  mehr, /CHECK und CHKDSK sauber, die 17 unverändert); ScanDisk von
  MS-DOS 6.22 meldet seitdem in E:\NC „Daten, die mit DoubleSpace
  komprimiert wurden“ (braucht DRVSPACE.MR1 + DBLSPACE.BIN) – MS-DOS
  hält unsere gepackten Cluster für DoubleSpace-Daten. Unser Packer
  schreibt „JM“ 00 ver (ver aus dem ersten gelesenen gepackten Cluster,
  sonst 0) und Bit 21 des MDFAT-Eintrags immer 0. Zur Klärung zählt
  `/CHECK … /V` jetzt Kopf (4 Byte) und Bit 21 aller gepackten Cluster
  (`survey`). Ergebnis beim Nutzer: MS-DOS-Cluster „JM 00 00“ (23.229),
  unsere „DS 00 02“ (224), Bit 21 überall 0. Ursache: der Container
  trägt die Kennung „MSDBL6.0“ (MS-DOS 6.22 legt ihn so an), loop.c nahm
  daraus DoubleSpace. Jetzt liest `dbl_probe` beim Einhängen den Kopf
  des ersten gepackten Clusters (erste 32 MDFAT-Sektoren) und nimmt
  dessen Art und Version; beim Lesen gilt: einmal JM gesehen -> JM.
  Ohne gepackten Cluster bleibt es bei der Kennung. In QEMU geprüft
  (Testcontainer auf „MSDBL6.0“ umgestellt, COPY hinein: neue Cluster
  „JM 00 00“, cvfchk 0 Fehler, fsck sauber, Inhalte gleich).
  Vom Nutzer in 86Box bestätigt (16.11.2026): gesicherte VHD zurück,
  unter AT-DOS `XCOPY C:\DOS` in den echten MS-DOS-6.22-Container,
  /CHECK /V: alle 23.457 gepackten Cluster „JM 00 00“; ScanDisk von
  MS-DOS 6.22: „DriveSpace-Datenträger E enthielt keine Fehler“. Damit
  ist Schreiben in echte DriveSpace-6-Container bestätigt.
  DriveSpace 3 (Windows 98, vom Nutzer in 86Box, 16.11.2026): Laufwerk
  unter Windows 98 auf DriveSpace 3 umgestellt (479-MB-Container, innen
  2 GB FAT16 mit 32-KB-Clustern, 65.509 Cluster – knapp unter der
  Grenze 65.535 von loop.c): PACKDISK /CHECK /V „Keine Fehler“, 8.319
  Cluster „JM 00 00“, 115 „JM 00 01“, kein SQ, nichts zerstückelt
  (Compression Agent nicht gelaufen); eingehängt CHKDSK sauber, mc
  läuft vom Laufwerk. Danach Komprimierungs-Agent (UltraPack für alte
  Dateien, sonst HiPack): /CHECK /V „Keine Fehler“, 809 Cluster „SQ 00
  00“, 7.639 „JM 00 01“, 4 „JM 00 01“ mit Bit 0; Bit 0 von Byte 3 des
  MDFAT-Eintrags (DS3) steht bei allen SQ-Clustern – vermutlich Merker
  des Agenten, loop.c liest darüber hinweg und schreibt 0. Eingehängt
  (/RO): mc, Textdateien und Stunts laufen – SQ-Entpacker an echten
  Daten bestätigt. PACKDISK /COMPRESS X: (Wunsch des Nutzers, 16.11.
  2026; in QEMU geprüft: 40-MB-FAT16 mit 146 Dateien und 13 MB frei –
  DS6 in einem Lauf, Container 11 -> 23 MB; DS3 mit Strg+C nach ~70
  Dateien abgebrochen, derselbe Aufruf setzt fort, wächst 11 -> 38 MB;
  je cvfchk 0 Fehler, fsck innen/außen sauber, alle 146 Inhalte gleich,
  X: danach nur noch DRVSPACE.000): mkcvf(mb, tnow, …) aus /CREATE
  herausgelöst – BITFAT/MDFAT/inneres FAT für die Höchstgröße (Feld 62),
  Datei nur tnow Sektoren (freier Platz minus /RESERVE, Vorgabe 1 MB);
  loop.c nimmt dend ohnehin aus der Dateigröße. Schleife: cvf_geom +
  Wachsen um den freien Platz (`cvf_grow`: DosNewSize, altes MDR nullen,
  MDR ans neue Ende, höchstens bis BITFAT/Feld 62), cvf_free (Nullbits
  der BITFAT) minus Rand 2·spc+16, LOOP_ATTACH, walk_tree `c_visit`:
  Verzeichnisse anlegen, je Datei passt ceil(size/512) + Rand nicht in
  den geschätzten Platz -> merken (c_want) und weiter, sonst copy_file,
  Datum/Attribute, R am Original weg, Original löschen (geht das nicht:
  Kopie wieder weg), leere Verzeichnisse beim Verlassen per RmDir;
  übersprungen: Container, EA DATA. SF, Bezeichnung, Offenes/Unlesbares.
  Die Schätzung ist eine obere Grenze (gepackt nie größer, Nullsektoren
  am Ende fallen weg) – so läuft der Container nie voll (dort meldete
  loop.c einen Fehler erst beim Sync). Danach LOOP_DETACH, nächste
  Runde, Ende wenn nichts mehr gemerkt ist oder weder gewachsen noch
  verschoben wurde. Fortsetzen: vorhandenes X:\DRVSPACE.000 wird
  genommen, ein vom Abbruch noch eingehängtes vorher ausgehängt (LOOP_INFO
  cdrive/path). Startlaufwerk (ATDOS.SYS im Stamm) abgelehnt, Container
  versteckt+System; PACKDISK hat jetzt den LFN-Merker (lange Namen
  bleiben – innen im EA-Format bei LONGNAMES=AUTO). Grenzen: Buchstaben
  werden nicht getauscht (Hinweis auf LOOP=), Zerstückelung der
  Containerdatei durch die Lücken (> ~6.000 Stücke -> DEFRAG, dann
  fortsetzen). Vom Nutzer in 86Box bestätigt (16.11.2026): ZIP 250
  (126 Dateien) komprimiert – 237-MB-Container DS6, CHKDSK innen und
  /CHECK /V sauber, 273 von 314 Clustern gepackt (die versteckte Datei
  innen war ATDOS.SYS – der Nutzer hatte danach SYS I: auf das Loop-
  Laufwerk gemacht). Vorsorglich bleiben Dateien mit Attribut System im
  Stamm (Startdateien anderer DOS) wie bei DRVSPACE auf dem Träger. PACKDISK nimmt Schalter und Namen in jeder Reihen-
  folge (`opt` nur am Wortanfang, ohne ':' mit Wortende; `posw` = n-tes
  Wort ohne '/'; in QEMU geprüft). Danach unter AT-DOS beschrieben (XCOPY C:\DOS, 105
  Dateien, Löschen): CHKDSK und /CHECK /V sauber, 333 neue Cluster „JM
  00 00“, „JM 00 01“ von 7.639 auf 7.520 (frei gewordener Platz);
  ScanDisk von Windows 98: „DriveSpace-Laufwerk E: enthielt keine
  Fehler“ – Schreiben in echte DriveSpace-3-Container bestätigt. Offen:
  zerstückelte Cluster (keine entstanden).
  Superblock wie das Original (16.11.2026; Anlass: Windows 98 lehnte
  einen PACKDISK-Container ab – „DRVSPACE474, mit dieser Version nicht
  kompatibel“): PACKDISK kopierte den inneren Bootblock in den
  Superblock, dadurch standen bei 26h 29h (Signatur des erweiterten BPB)
  und ab 27h Seriennummer/Bezeichnung/„FAT16“ an Stellen, die DriveSpace
  selbst belegt. Verglichen mit `/CHECK /V` (zeigt jetzt die ersten 96
  Byte) an einem leeren Container von MS-DOS 6.22 und dem Windows-98-
  Container: Kennung „MSDBL6.0“ (beide), Sprung EB 58/EB 6E, 0Eh = FAT
  ab Bootblock (16 bei DS6, 32 bei DS3, innerer Bootblock ebenso
  reserviert), 13h = 0 und 20h–23h immer die vorgetäuschte Gesamtzahl,
  18h/1Ah = 17/6, 24h MDFAT − 1, 26h = 9 (log2 Bytes je Sektor), 27h
  Bootblock, 29h Stamm, 2Bh Daten − 2 als Vielfaches von spc (MS-DOS:
  304 = 19·16, Windows: 320 = 5·64), 2Dh dcluster = 2Bh / spc − 2
  (17 bzw. 3 – kein freier Wert), 32h log2 spc, 33h Version (2 bei 6.22,
  0 bei Windows 98 DS3), 39h „16  “/„12  “ nur DS6, 3Eh Größe in MB.
  Unbekannt und 0 gelassen: 30h/34h (Windows 98: 1), 36h (6.22: 091Ah,
  Windows 98: 10C8h), 40h/44h (Windows 98: 14h/0Ah, vermutlich vom
  Komprimierungs-Agenten). loop.c nimmt bei Version 2 JM (6.22 schreibt
  „MSDBL6.0“). In QEMU geprüft: DS6 und DS3 mit 12 MB angelegt, XCOPY
  \DOS, CHKDSK, /CHECK, cvfchk/cvfchk3 0 Fehler, fsck innen und außen
  sauber, 105 Dateien gleich. Beim Nutzer danach: MS-DOS-ScanDisk
  „FAT-Datenträgerbyte fehlt“, Windows 98 DS6 „beschädigt, Ladefehler
  13“ (DRVSPACE045, also als Format erkannt), DS3 weiter DRVSPACE474.
  Zweiter Schritt: beide echten Container haben die FAT immer mit 256
  Sektoren (für 65.536 Einträge) und den Datenbeginn direkt hinter dem
  Stamm (2Bh = res + 256 + 32, schon Vielfaches von spc) – PACKDISK nahm
  eine knappe FAT und eine Lücke vor den Daten; jetzt `spf = 256` fest.
  `/CHECK /V` zeigt zusätzlich die ersten 64 Byte des Bootblocks und 8
  Byte der FAT. In QEMU geprüft (12 MB DS6 mit FAT12, 12 MB DS3, 20 MB
  DS6 mit FAT16: Superblock 29h/2Bh/2Dh = 0110h/0130h/0011h wie MS-DOS;
  XCOPY \DOS, CHKDSK, /CHECK, cvfchk 0 Fehler, fsck innen/außen
  sauber, 105 Dateien gleich). Offen: Annahme durch Windows 98/MS-DOS;
  für DS3 fehlt eine Vorlage, die Windows 98 selbst neu angelegt hat
  (der verglichene Container war umgewandelt, Version 0).
  Dritter Schritt (Build 714 beim Nutzer weiter „FAT-Datenträgerbyte
  fehlt“; Vergleich mit einem frisch von MS-DOS 6.22 angelegten 38-MB-
  Container per `/CHECK /V`): der innere Bootblock von MS-DOS meldet
  **zwei FATs** (10h = 2, im Container gibt es nur eine – die zweite
  spiegelt die erste; der Stamm liegt für das innere Laufwerk hinter
  beiden), Gesamtzahl 20h = Superblock + 256, Geometrie 32/64, Laufwerk
  24h = 0, Bezeichnung „COMPRESSED“; der Superblock dagegen 1 FAT und
  17/6. PACKDISK schreibt das jetzt genauso (loop.c und /CHECK rechneten
  ohnehin mit der Zahl der FATs aus dem Bootblock). Der MS-DOS-Container
  hatte Sprung EB 3C (der 236-MB-Container EB 58) und BITFAT/MDFAT für
  512 MB auch bei 38 MB – PACKDISK legt sie weiter nach /CREATE-Größe an.
  In QEMU geprüft (12 MB DS6, 12 MB DS3, 20 MB DS6: XCOPY \DOS, CHKDSK,
  cvfchk 0 Fehler, fsck innen/außen sauber, 105 Dateien gleich).
  Beim Nutzer danach: Datenträgerbyte in Ordnung, ScanDisk meldet „Die
  Sicherungskopie der FAT ist falsch“. Vierter Schritt: Feld 3Eh =
  Höchstgröße wie MS-DOS (bei FAT16 immer 512 MB, DS3 2048 MB; FAT12 nur
  bis 32 MB, dann die echte Größe – dmsdos leitet die FAT-Art aus 3Eh ab,
  > 32 = FAT16), BITFAT und MDFAT dafür (`mx`, `TX`, `mcl` in mkcvf).
  Vermutung: DRVSPACE bestimmt aus 3Eh, wo es die gespiegelte zweite FAT
  liest. /COMPRESS wächst weiter nur bis zum freien Platz.
  Beim Nutzer (Build 716) weiter „MS-DOS-Datenträgerbyte fehlte“.
  Fünfter Schritt: die Lage folgt in beiden Vorlagen fest aus der
  Höchstgröße – BITFAT = MB/2 + 1 Sektoren, MDFAT = Einträge für 65.536
  Cluster + 31 (DS6 512 + 31 = 543, DS3 643 + 31 = 674), Bootblock also
  801 bzw. 1.700 wie bei MS-DOS 6.22/Windows 98 (PACKDISK lag 1 bzw. 30
  Sektoren daneben); dazu Sprung EB 3C (DS6), innere OEM-Kennung
  „MSDBL6.0“, unbekannte Felder wie die Vorlagen (DS6 2Fh = 40h, 36h =
  091Ah; DS3 30h = 34h = 1, 36h = 10C8h). In QEMU geprüft (20/12 MB DS6,
  12 MB DS3: XCOPY \DOS, CHKDSK, cvfchk 0 Fehler, fsck innen/außen
  sauber, 105 Dateien gleich; 20-MB-Superblock 24h = 0101h, 27h = 0321h
  wie MS-DOS). Reihenfolge der Prüfung beim Nutzer: erst DRVSPACE
  (MS-DOS 6.22), dann /DS3 (Windows 98), dann DoubleSpace.
  Beim Nutzer weiter „Datenträgerbyte fehlte“. Statt weiter zu raten:
  `PACKDISK /CMP Vorlage Datei` vergleicht die Verwaltungssektoren
  zweier Container jeweils an der gleichen Stelle ihres Aufbaus
  (Superblock, 1. BITFAT-/MDFAT-Sektor, Bootblock, reservierte Sektoren
  dahinter – nur Abweichungen –, 1./2./letzter FAT-Sektor, 1. Stamm-
  sektor, die letzten beiden Sektoren); je Sektor höchstens 30
  Abweichungen als Stelle:Vorlage/Datei, passt auf einen Bildschirm.
  In QEMU geprüft (20 MB gegen 16 MB: nur Gesamtzahl, FAT-Art,
  Bezeichnung, Seriennummer).
  Sechster Schritt (17.11.2026): der Nutzer hat je einen leeren
  Container von MS-DOS 6.22 (38 MB, DS6) und von Windows 98 (DS3, vom
  Komprimierungs-Agenten behandelt) als Datei geschickt (nur zum Testen,
  nicht im Repository). Byte für Byte verglichen: Superblock und FAT bis
  auf Größe gleich. Gefehlt hat das Datenträgerbyte an zwei Stellen –
  Sektor hinter dem Bootblock (DS6 `F8 'D' 'R' 00 F8`, DS3 nur `F8`) und
  im MDR-Sektor Byte 4 = F8h (nur DS6; DS3 hat dort 0); der Rest des
  MDR-Sektors ist alter Platteninhalt. DS3 wie Windows 98: innen immer
  2 GB (65.509 Cluster zu 32 KB, Gesamtzahl 3FFA80h, unabhängig von der
  Containergröße), innerer Bootblock Geometrie 17/6 und Sprung EB 6E
  (DS6: 32/64, EB 3C). Offen: Superblock 40h/44h (Windows 98: 14h/0Ah,
  vermutlich Agent). In QEMU geprüft (30 MB DS6, 12 MB DS6/DS3: XCOPY
  \DOS, CHKDSK, cvfchk/cvfchk3 0 Fehler, fsck innen/außen sauber, je 105
  Dateien gleich; Vergleich mit den Vorlagen nur noch Größe, Bezeichnung,
  Seriennummer, Startcode).
  Beim Nutzer (86Box, MS-DOS 6.22, 17.11.2026): ein mit Build 719 frisch
  angelegter 30-MB-Container wird von DRVSPACE beim Start eingebunden
  (MSD: E: DriveSpace 58 MB, CVF L:\DRVSPACE.000; DriveSpace schreibt
  beim Einbinden Bytes 6–8 im Sektor hinter dem Bootblock). Die Meldung
  „MS-DOS-Datenträgerbyte fehlte“ betraf das Trägerlaufwerk, ein ZIP 250
  (Iomega-Aufteilung, Partition 4), das unser FORMAT mit F8h angelegt
  hatte: ScanDisk ersetzte FAT[0] durch F0h (BPB blieb F8h) – MS-DOS
  sieht das ZIP über das Adaptec-BIOS als Wechsellaufwerk und erwartet
  F0h. Jetzt meldet DosQFSInfo Wechselplatten mit `FSI_REMDISK` (10h),
  FORMAT (ufat_fmt.c) nimmt dort F0h in BPB und FAT (in QEMU mit
  `scsi-hd,removable=on` am lsi53c895a geprüft, fsck sauber).
  Zweiter Fund dabei (50-MB-IDE-Platte in 86Box, mit AT-DOS-FDISK
  angelegt): ScanDisk von MS-DOS konnte die letzten Cluster (27.652 bis
  27.706, ein Zylinder) nicht lesen – FDISK legte die Partition bis zum
  echten Plattenende an, das BIOS meldet per INT 13h/08h aber einen oder
  mehrere Zylinder weniger, MS-DOS liest dahinter nichts. Jetzt meldet
  DosDiskInfo in `rsv` die ganzen Zylinder, die das BIOS nicht sieht
  (disk_geo, nur bei BIOS-Zylindern unter 1024), FDISK rechnet die
  Platte darauf herunter wie das FDISK von MS-DOS. In QEMU geprüft
  (Platte 102 Zylinder, BIOS-Geometrie 100: FDISK zeigt 48 statt 50 MB).
  Dazu immer auf ganze BIOS-Zylinder abgerundet: die 50-MB-Platte des
  Nutzers hatte 111.150 Sektoren bei 64 × 32 (54,27 Zylinder), FDISK legte
  die Partition bis Sektor 111.149 an, ScanDisk markierte Cluster 27.652–
  27.717 als defekt (Abbilder vorher/nachher verglichen: sonst nichts
  geändert). FORMAT schreibt seit 25.11.2026 die BIOS-Geometrie in den BPB
  (DosQFSInfo meldet in `fapi_fsinfo.disk` die Platte, FORMAT holt Köpfe/
  Sektoren per DosDiskInfo; vorher fest 16/63 bzw. bei FAT32 255/63 –
  MS-DOS-Bootsektoren lesen per CHS damit). Geprüft QEMU (8/32) und 86Box
  386DX/40 am AHA-154x (64/32), fsck sauber.
  Vorhandene Partitionen bleiben, wie sie sind (neu anlegen).
  Alle drei Änderungen (F0h, rsv, ganze Zylinder) auf `5.x` zurückportiert
  (Wunsch des Nutzers; in QEMU fdisk /status geprüft).
  Vom Nutzer in 86Box bestätigt (17.11.2026, Build 724): ZIP neu
  formatiert, Container mit PACKDISK /CREATE angelegt, unter MS-DOS 6.22
  von DRVSPACE eingebunden; ScanDisk: „DriveSpace-Datenträger F enthielt
  keine Fehler“, Trägerlaufwerk M ebenso – PACKDISK-Container (DS6) von
  MS-DOS angenommen. Lehre: das ZIP vorher mit EJECT/SHUTDOWN abmelden –
  sonst steht im FAT-Eintrag 1 der Merker „nicht sauber“ (7FFFh), den
  ScanDisk von MS-DOS 6.22 als „Datenträgerbyte fehlte“ meldet (auch
  mtools liest die FAT dann nicht). Entscheidung des Nutzers: auf
  Wechselplatten den Merker nicht benutzen (EJECT bringt 86Box auf dem
  Mac zum Absturz) – fat.c `mark_in_use` lässt ihn bei IS_REM stehen,
  setzt einen alten 7FFFh beim ersten Schreiben zurück, macht FSInfo
  (FAT32) trotzdem ungültig; fat_mount wertet ihn dort nicht aus (kein
  AUTOCHECK, wie Disketten). In QEMU geprüft (scsi-hd removable, 7FFFh
  vorbelegt, MD ohne SHUTDOWN, QEMU hart beendet: FFFFh, fsck sauber).
  Auch auf 5.x. Nächster Schritt: /DS3 unter Windows 98, dann DoubleSpace.
  /DS3 unter Windows 98 (Build 724): „Ladefehler Nr. 13, DRVSPACE045“
  (Format erkannt, beim Laden abgelehnt). Gegen die Windows-98-Vorlage
  fehlten nur Superblock 40h/44h = 14h/0Ah und `08 22` hinter F8h im
  Sektor nach dem Bootblock – jetzt wie die Vorlage (Bedeutung offen; die
  Vorlage war umgewandelt und vom Agenten behandelt). Erbeten: ein von
  Windows 98 frisch angelegter leerer DS3-Container als Vorlage.
  Beim Nutzer weiter DRVSPACE045. Vorlage geschickt (ZIP 250, Windows 98
  „Leeres Laufwerk erstellen“ über das ganze ZIP, 237 MB): im ganzen
  Verwaltungsbereich Byte für Byte gleich wie PACKDISK, nur Bezeichnung,
  Seriennummer, Startcode (Windows: Nullen) und Eintrag „ZIP“ im inneren
  Stamm anders. `PACKDISK /CREATE … 200 /DS3` lädt Windows 98 (vom
  Nutzer bestätigt, 17.11.2026), 30 MB nicht. Vermutung „innen 2 GB zu
  viel“ widerlegt: ein von Windows 98 per „Leeres Laufwerk erstellen“
  auf der Festplatte angelegter 30-MB-Container hat innen ebenfalls 2 GB
  und denselben Aufbau. Einziger Unterschied: Windows setzt in der
  BITFAT die Bits hinter dem letzten Datensektor bis zum Ende ihres
  16-Bit-Worts (MDR-Sektor und was hinter dem Dateiende läge) auf
  „belegt“ – beim 237-MB-Container endete der Datenbereich auf einer
  Wortgrenze, bei 200 MB nicht (lud trotzdem). MS-DOS 6.22 (DS6) setzt
  sie nicht. PACKDISK jetzt bei /DS3 ebenso (`bf_pad`: beim Anlegen,
  beim Wachsen in /COMPRESS alte löschen und neue setzen; /CHECK
  vergleicht nur Bits im Datenbereich und lässt die anderen stehen).
  In QEMU geprüft: 30 MB DS3 gleich der Windows-Vorlage bis auf
  Bezeichnung/Seriennummer/Startcode, XCOPY \DOS, /CHECK „Keine
  Fehler“, /COMPRESS lässt ihn auf 97 MB wachsen (Füllwort danach
  7FFFh), cvfchk3 0 Fehler, fsck innen/außen sauber. Vom Nutzer in
  86Box bestätigt (17.11.2026): ein so angelegter 30-MB-DS3-Container
  wird von Windows 98 direkt eingebunden – die Füllbits waren die
  Ursache für DRVSPACE045. Danach unter Windows 98 Dateien hinein-
  kopiert, ScanDisk von Windows 98 ohne Fehler (vom Nutzer bestätigt,
  17.11.2026) – PACKDISK /DS3 damit unter Windows 98 lesend und
  schreibend angenommen; danach unter AT-DOS `PACKDISK /CHECK
  /V` „Keine Fehler“. Nächster Schritt: DoubleSpace.
  DoubleSpace (MS-DOS 6.20, 17.11.2026): Abbild eines ZIP 250 vom
  Nutzer (nur zum Testen, nicht im Repository), leerer Container
  DBLSPACE.000 (45 MB, SHR) – Aufbau Byte für Byte wie DriveSpace 6.22
  (MDFAT 258, Bootblock 801, FAT 256 Sektoren, dcluster 17, 3Eh = 512,
  2Fh = 40h, 36h = 091Ah, „F8 44 52 00 F8“ hinter dem Bootblock, MDR mit
  F8h), nur Kennung „MSDSP6.0“ (6.22: „MSDBL6.0“ – die Kennung taugt
  also nicht zur Unterscheidung) und Version 33h = 0 (6.22: 2).
  Unterschied liegt im Packverfahren (DS statt JM – Folge des Stac-
  Prozesses 1994). loop.c nahm wegen „MSDSP“ JM; jetzt zählt nur die
  Version: 2 -> JM, 0 -> DS (DS3 weiter JM). In QEMU geprüft: der echte
  Container (SHR) eingehängt, XCOPY \DOS, CHKDSK, SHUTDOWN, cvfchk 0
  Fehler (227 Cluster „DS 00 02“), fsck des Inneren sauber, Inhalte
  gleich. Zweites Abbild (Stunts unter MS-DOS 6.20 hineinkopiert): 147
  gepackte Cluster, alle „DS 00 02“ wie unser Packer, Bit 21 überall 0;
  cvfchk 0 Fehler. In QEMU: Container eingehängt, XCOPY F:\STUNTS nach
  C:, alle 220 Dateien gleich mit den nachgebaut entpackten – Entpacker
  DS an echten Daten bestätigt. Das ZIP
  hatte von MS-DOS-FORMAT selbst BPB F0h, FAT F8h – daher meldete
  ScanDisk 6.20 „FAT-Datenträgerbyte fehlt“ (nicht AT-DOS).
  Vom Nutzer in 86Box bestätigt (17.11.2026): unter AT-DOS weitere
  Spiele in den echten DoubleSpace-6.20-Container kopiert, danach
  ScanDisk von MS-DOS 6.20: „DoubleSpace-Datenträger F enthielt keine
  Fehler“, Trägerlaufwerk M ebenso – Schreiben in DoubleSpace bestätigt.
  PACKDISK /DBL (Wunsch des Nutzers, 17.11.2026): `/CREATE … /DBL` und
  `/COMPRESS X: /DBL` (Container X:\DBLSPACE.000; vorhandenes
  DBLSPACE.000 wird beim Fortsetzen ohne Schalter erkannt) – Aufbau wie
  DS6, nur Kennung „MSDSP6.0“ in Superblock und innerem Bootblock und
  Version 0 (`dbl`, `CVF_ID`, `CVF_NAME`); loop.c packt danach DS.
  /CHECK nennt Version 0 „DoubleSpace-Format“. In QEMU geprüft: 20 MB
  angelegt, XCOPY \DOS, CHKDSK, /CHECK, SHUTDOWN; 227 Cluster „DS 00
  02“, cvfchk 0 Fehler, fsck innen sauber, Dateien gleich; gegen die
  leere 6.20-Vorlage weicht der Superblock nur in der Gesamtzahl ab.
  Vom Nutzer in 86Box bestätigt (17.11.2026): mit PACKDISK /DBL unter
  AT-DOS angelegter Container – ScanDisk von MS-DOS 6.20 ohne Fehler.

- **Segmente auslagern auf dem 286** (Baustein für 5.4 neben DEVLOAD,
  vom Nutzer freigegeben 15.11.2026): `docs/SWAP-5X.md` – #NP/#SS-
  Handler, zuerst verwerfbare Code-Segmente (neu aus der EXE), dann
  Auslagerungsdatei über den Extent-Weg (`ifs_bmap`), Auswahl über das
  Zugriffsbit; Vorbilder OS/2 1.x SWAPPATH, Windows 3.x Standardmodus.
  Noch kein Code.

- **Loop-Laufwerke und DriveSpace** (Konzept 15.11.2026, Version 6.1):
  `docs/LOOP-DBLSPACE.md` – Datei als Blockgerät (ISO, IMG, VHD), zuerst
  über eine Extent-Liste, darauf die Loop-Art im DriveSpace-6.x-Format (Werkzeug PACKDISK).
  **Big Lock abbauen über die Versionen** (Wunsch des Nutzers: `klock`
  ist vor 7.0 weg): `docs/BIGLOCK.md`. Noch kein Code.

- EDIT ist da (`apps/task_edit.c`): Lückenpuffer über bis zu 8
  DosAllocSeg-Segmente (512 KB, Wunsch des Nutzers: über 64 KB), erst bei
  Bedarf: Positionen 32 Bit (`tpos`, Segment = obere 16 Bit), `TBP(p)`,
  `move_to` kopiert in Läufen innerhalb der Segmente, `grow()` hängt ein
  Segment an und rückt alles hinter der Lücke um 64 KB (gleicher Offset,
  nächstes Segment). Zwischenablage bleibt bis 64 KB, Zeilennummern 16
  Bit. In QEMU geprüft (352 KB, 8.000 Zeilen: ans Ende/an den Anfang,
  tippen, Suchen bis Zeile 7.777, Strg+Y + Einfügen oben, Speichern –
  Inhalt genau wie erwartet, fsck sauber). Offen: horizontale
  Bildlaufleiste. Erledigt: Öffnen-Dialog mit Dateiliste
  (`open_dialog`, Verzeichnisse zuerst, `..`, Muster, Laufwerk `D:`),
  Nachfrage bei SIG_SHUTDOWN: Signal setzt nur `shut_req`, `getkey()`
  (statt KbdCharIn überall in EDIT) ruft `shutdown_now()` beim nächsten
  Warten; bei Änderungen `DosShutdownHold` (FAPI 37h: Sitzung nach vorn,
  `end_programs` wartet ohne Frist, solange ein Task `hold` hat; zweites
  Strg+Alt+Entf während `going_down` startet sofort neu). Danach nächster
  Schritt mit dem Nutzer absprechen. FORMAT, SYS, FDISK, DISKCOPY, SUBST, UNDELETE und SCANDISK sind da. Später (vom
  Nutzer nach hinten gestellt): DEFRAG mit Clusterkarte und Verzeichnissen.
  MODE COM/LPT (in QEMU mit `-serial file:`/`-parallel file:` geprüft):
  FAPI 4Ah DosComCtl stellt den UART ein (Teiler aus Tabelle, LCR) bzw.
  liest ihn zurück, LPT nur Wiederholen + Status. COM1-4/AUX als Geräte
  (`OF_COM`, Abfragebetrieb mit yield, Senden 30 s Frist, mit RETRY=P
  endlos; Lesen wartet bis 5 s aufs erste Zeichen). Belegt ein Treiber den
  IRQ des Ports (COM1/3: 4, COM2/4: 3 – z. B. serielle Maus), lehnt der
  Kernel ab. MODE LPT schickt SI/DC2 und ESC 0/ESC 2 an den Drucker.
  In 86Box vom Nutzer geprüft: `ver > com2` geht, COM1 mit serieller Maus
  gesperrt, `MODE LPT1:132,8,P` meldet „Drucker: bereit“.
  DEFRAG (in QEMU an einer absichtlich fragmentierten Diskette geprüft,
  danach fsck sauber, Inhalte gleich; vom Nutzer in 86Box an einer
  Diskette bestätigt, 4 Dateien verschoben, CHKDSK danach ohne Fehler): `apps/ufat_defrag.c`, Belegung als
  Bitmap in `used`, Dateien (Eintragssektor, Startcluster, Länge) in einem
  DosAllocSeg-Segment; Reihenfolge kopieren -> FAT -> Eintrag -> alte
  Kette frei. UFAT ist knapp an 64 KB (VCHUNK auf 16 gesenkt) – beim
  Bauen auf „mehr als 64 KB“ achten, build.sh bricht dann still ab.
  Drucker (Nutzer hat keinen, gehört aber rein; in QEMU mit `-parallel
  file:` geprüft): `dev_name()` in OPEN/CREATE erkennt PRN/LPT1-3/NUL
  (Basisname, Endung egal), `OF_LPT`/`OF_NUL`, Ports aus dem BIOS-
  Datenbereich (`bios_ports`, start.asm). `lpt_write` wartet auf BUSY mit
  `yield()`, Status Bit 5/3 -> FAPI_ERR_NOTREADY (0xFFF9), HT_DEVICE.
  PRINT: Schlange `\DOS\SYSTEM\PRINT.QUE` („Gerät Pfad“ je Zeile),
  Hintergrund-Task `PRINT /WORK` über EXEC_BG, läuft-Merker PRINT.LCK
  (offen gehalten -> DosCreate meldet INUSE); prüft vor jedem 2-KB-Stück,
  ob seine Zeile noch vorne steht (/T, /C). util `same()` vergleicht nur
  das erste Wort – für ganze Zeilen eigener Vergleich.
  MSD (in QEMU geprüft): FAPI 49h DosSysInfo – start.asm fragt im Real
  Mode 286/386 (FLAGS Bit 12–15), Koprozessor (FNINIT/FNSTSW; 287 oder
  387-Kern wie 287XL über +inf = -inf nach FNINIT, nur beim 287 gleich), INT 11h,
  BIOS-Datenbereich (COM/LPT), BIOS-Datum/Modellbyte ab; der Kernel sucht
  in F000 und C000:0000–07FF den Namen (`rom_str`: „(C)“/„Copyright“ vor
  „BIOS“ vor dem längsten Text, mit Leerzeichen, ohne '%'). 386 und 486
  unterscheiden ginge nur mit 32-Bit-Befehlen – Anzeige „80386 oder neuer“.
  `MSD /S` Bericht, sonst Vollbild mit Knöpfen.
  UNDELETE (in QEMU geprüft): Verteiler `task_undel.c` -> `UFAT X:
  /UNDELETE \Pfad\Muster [/LIST] [/ALL]` (`apps/ufat_undel.c`), ohne
  Löschschutz wie MS-DOS 5: Startcluster frei -> Startcluster + nächste
  freie Cluster nach Größe. SCANDISK (Entscheidung des Nutzers: gehört in
  CHKDSK, wie NT): `CHKDSK /R` = /F + Oberflächentest (`apps/ufat_scan.c`):
  freie defekte Cluster FFF7h, belegte verlegt (Vorgänger in der FAT
  suchen, neuer Cluster, Unlesbares als Nullen), erster Cluster einer
  Datei nur gemeldet. `SCANDISK.EXE` ruft `CHKDSK X: /F /R`. In QEMU mit
  `blkdebug` (Lesefehler auf festen Sektoren einer IDE-Testplatte)
  geprüft, danach fsck sauber.
  SUBST (in QEMU geprüft): `subst_drv[]`/`subst_sel` in kernel.c,
  `resolve()` = `resolve_v()` (Sicht des Programms) + `subst_map()`;
  CHDIR speichert die X:-Sicht, prüft am Ziel. FREESPACE und LABEL-Lesen
  nehmen das Ziel (`subst_real`), DosOpenDrive/QFSInfo lehnen SUBST-
  Laufwerke ab (CHKDSK/FORMAT also auch). Initialisierung ganz am Anfang
  von kmain – sonst zeigt jedes Laufwerk auf A: (statische Null).
  Disketten (Wunsch des Nutzers: „old-school“, alle Formate bis 2,88 MB),
  in QEMU geprüft: `floppy.c` neu – A:/B: aus CMOS 10h (B: ist Geräte-
  nummer 1, `IS_FLOPPY(dev)` = `blk[].drv < 0`, `floppy_lazy` Bit 0/1),
  Formattabelle `fmts` (Rate, GAP3, Format-GAP, Doppelschritt, ED mit
  PERPENDICULAR MODE 12h), Erkennung: READ ID je möglicher Rate + letzter
  Sektor der Spur 0 lesbar (QEMU prüft die Rate bei READ ID nicht), ohne
  Diskette Controller-Reset (`ctl_reset`). Wechselleitung DIR Bit 7 (Typ 1
  = 360-KB-Laufwerk hat keine: jedes Mal neu erkennen). Spurpuffer 18 KB
  über `kseg_dma` (doppelt belegen, Stück ohne 64-KB-Grenze), Spur einer
  Seite mit einem Befehl lesen, Schreiben verzögert bis `fd_sync` – das
  läuft in `fat_flush`, nach DASD-Schreiben, in `blk_flush` und nach jedem
  FAPI-Aufruf mit Sperre (`fapi_dispatch`); vor dem Lesen einer Spur wird
  Geändertes zuerst geschrieben. Motoren 3 s nach dem letzten Zugriff aus
  (`fd_tick` im Scheduler). FAPI 46h DosFmtTrack (FORMAT ohne /Q, DISKCOPY
  formatiert beim Kopieren). In QEMU geprüft: Lesen/Schreiben aller fünf
  Formate (auch 360 KB im 1,2-MB-Laufwerk), FORMAT 1,44/2,88, DISKCOPY
  A: A: mit 2 MB RAM (mehrere Durchgänge) und A: -> B: 2,88 MB mit /V.
  QEMU kennt keine unformatierten Disketten und keinen Doppelschritt
  wirklich – beides nur in 86Box prüfbar.
  Vom Nutzer in 86Box bestätigt (SCAT, zwei 1,44-MB-Laufwerke): B: wird
  erkannt, `DISKCOPY A: B: /V` kopiert.
  FDISK (apps/task_fdisk.c), in QEMU geprüft: Menü wie MS-DOS 5/6
  (anlegen primär/erweitert/logisch, aktiv, löschen, anzeigen, nächste
  Platte), `/STATUS`, `/MBR` (Startcode aus build/mbrcode.h = mbr.asm).
  Kernel: FAPI 43h/44h DosDiskInfo/DosOpenDisk (OF_DASD mit f.attr =
  DASD_DISK, ganze Platte ab Sektor 0; Sperre nur ohne offene Dateien auf
  ihren Laufwerken, sperrt alle bis zum Schließen, dann vol_reset).
  Logische Laufwerke in erweiterten Partitionen (05h/0Fh, EBR-Kette)
  hängt mount_disk nach den primären ein („logisch n“). Ausrichtung wie
  MS-DOS (erste Partition Spur 1, sonst Zylindergrenze, EBR eine Spur vor
  dem logischen Laufwerk), Typ nach Größe (01h < 16 MB, 04h < 32 MB, 06h,
  höchstens 2 GB); 32-Bit über mul/div-Inline. Geschrieben wird sofort,
  Laufwerksbuchstaben erst nach Neustart (FDISK bietet ihn an).
  Geometrie: Erster Test in 86Box am Adaptec – MS-DOS-FDISK sah das
  logische Laufwerk nicht, weil FDISK auf der leeren Platte 16/63 annahm,
  der Adaptec aber 64/32 übersetzt (logisches Laufwerk nicht auf einer
  Spurgrenze, CHS in der EBR-Kette falsch). Jetzt wie MS-DOS/FreeDOS:
  start.asm fragt im Real Mode INT 13h/08h für 80h–83h (`bios_geo_*`),
  `disk_geo()` ordnet die BIOS-Platten über die Größe zu (Zyl×Köpfe×Sekt.
  höchstens 4 Zylinder unter der echten Größe, bei 1024 Zylindern gekappt),
  DosDiskInfo liefert heads/spt; FDISK nimmt BIOS-Geometrie, sonst die aus
  vorhandenen Einträgen, sonst 16/63 bzw. 255/63. In QEMU mit 8/32 geprüft
  (CHS = LBA in MBR und EBR). FreeDOS-FDISK (GPL) nur gelesen. Vom
  Nutzer in 86Box bestätigt: MS-DOS erkennt das mit AT-DOS-FDISK angelegte
  logische Laufwerk (D: und E: unter MS-DOS).
  Oberfläche (Wunsch des Nutzers) wie das deutsche MS-DOS-6-FDISK:
  Vollbild, zentrierte Titel, Felder in [ ] (nach „…ein:“ direkt
  dahinter, sonst Punkte bis Spalte 66), Fehler Zeile 22, „ESC drücken,
  um zu den FDISK-Optionen zurückzukehren“, Tabellen mit Laufwerks-
  buchstabe (über DosQFSInfo Start/Größe), Bezeichnung und System aus dem
  Bootsektor, eigene Bildschirme für logische Laufwerke und Plattenwechsel,
  „maximal und aktiv (J/N)“, Größe in MByte oder %, Löschen mit
  Datenträgerbezeichnung, nach Änderungen Neustart-Bildschirm. Bedienung
  nachgebildet, kein fremder Code; Copyright-Zeile weggelassen.
  Schon da: CHKDSK, XCOPY, ATTRIB, LABEL, MORE, FIND, SORT, FC, TREE,
  MOVE, DELTREE, CHOICE; VOL/DATE/TIME in COMMAND.
  Grundsatz: alles, was zur Kompatibilität gehört, wie bei MS-DOS (Namen,
  Schalter mit `/`, Meldungen, Verhalten). GNU-Vorbild nur für Werkzeuge, die
  MS-DOS nicht hatte. Wichtigste Werkzeuge für den Nutzer: `LESS` und `GREP`. `MORE` bleibt aus
  Kompatibilität (einfach, nur vorwärts, wie MS-DOS); `FIND` ebenso neben `GREP`.
  Vorbild für das Verhalten sind die GNU-Werkzeuge, besonders `less`:
  vor- und zurückblättern, Suche mit `/` und `n`, Sprung an Anfang/Ende,
  Zeilennummern – statt des einfachen MORE von MS-DOS. Nur Verhalten und
  Bedienung übernehmen, keinen GNU-Code (Lizenz offen, siehe oben).
  `DIR /P` blättert seitenweise.
- `EDIT` gehört zu den wichtigsten Werkzeugen (neben `LESS`, `GREP`).
- Maus, Stand: `MOUSE.SYS` (drivers/mouse.c) sucht zuerst PS/2 (Wunsch des
  Nutzers: die verbreitetste Maus), dann seriell (Microsoft 2 Tasten,
  Logitech `M3` mit 3. Taste im 4. Byte) an COM1/COM2; `/PS2`, `/COM1`,
  `/COM2`. PS/2: DevHlp `DH_KBDLOCK` maskiert IRQ 1 während der Erkennung
  (Takt läuft weiter, Fristen über DH_TICKS); A9h vor A8h (AT-Controller
  ohne Hilfsport kennen A8h nicht), bei Fehlschlag A7h; Bit 1 von
  DH_KBDLOCK sagt dem Kernel, dass der AUX-Kanal an ist – erst dann lässt
  `irq1` Bytes mit Statusbit 5 liegen (beim AT-Controller heißt Bit 5
  Sende-Zeitüberschreitung!). In QEMU geprüft (PS/2 und seriell). SCAT
  (GW-286CT) hat vermutlich keinen PS/2-Hilfsport – Test auf 386SX/P3B-F. Treiber ohne Blockgeräte melden beim INIT `DRV_OK` mit
  0 Einheiten (load_driver behält sie). DevHlp `DH_MOUREG`/`DH_MOUEVENT`
  -> vio.c: Position in Mickeys (8 je Spalte, 16 je Zeile wie Microsoft),
  Warteschlange je Sitzung (8, nur Vordergrund mit MouOpen), Zeiger als
  Zelle mit Attribut XOR 77h nur im Bildspeicher (`ptr_remove`/`ptr_draw`
  in vio_flush und redraw). FAPI 38h–3Ah MouOpen/MouReadEvent/MouShowPtr
  (ohne Kernelsperre), `vio_task_end` gibt die Maus frei. Test:
  `\DEMO\MAUSTEST.EXE`; in QEMU mit `-serial msmouse` und Monitor
  `mouse_move`/`mouse_button` geprüft. Serielle Microsoft-Maus an COM1
  in 86Box erkannt (IRQ 4). Vom Nutzer auf dem ASUS P3B-F in
  86Box bestätigt: Maus wird erkannt. EDIT nutzt sie: Klick setzt den
  Cursor, Ziehen markiert (über den Rand: rollen), Menüleiste per Klick,
  Loslassen über einem Eintrag führt ihn aus, Klick daneben schließt,
  Bildlaufleiste (Pfeile zeilenweise, Fläche seitenweise). `getkey_m(1)`
  liefert `K_MOUSE` (Hauptfenster, Menüs, Öffnen-Dialog: Klick wählt,
  zweiter Klick öffnet; msgbox-Knöpfe per `button_hit`); `input()`
  (Suchen/Ändern/Speichern unter): Klick ins Feld setzt den Cursor,
  Klick auf OK/Abbrechen drückt (in QEMU geprüft).
  Seriell schneller (17.11.2026; Anlass: Messung in 86Box, MOUSE.SYS
  kostete beim Start 0,9 s – je Port 150 ms stromlos + 300 ms Warten):
  `probe_all` prüft COM1 und COM2 zugleich (eine gemeinsame Pause, dann
  bis 250 ms auf 'M', nach dem ersten 'M' nur noch 50 ms für die '3'),
  Ports ohne Maus bekommen DTR/RTS wieder weg; ohne UART gar kein
  Warten. Höchstens 0,4 s statt 0,9 s, mit Maus ~0,2 s. In QEMU geprüft
  (/COM1 und /COM2 mit `-serial msmouse` „Logitech, 3 Tasten“, /COM1
  ohne Maus „keine Maus gefunden“, Bewegung). Auch auf 5.x.
  Busmaus (nach seriell, `/BUS`), in 86Box vom Nutzer bestätigt (wird
  erkannt; QEMU hat keine): InPort an 23Ch/238h über
  die Kennung (Basis+2 abwechselnd DEh/Version, nur lesen), Modus 11h
  (30 Hz, Interrupt), beim Lesen 31h (halten); Logitech (8255) an 23Ch
  erst lesen (alles FFh = nichts), dann A5h/5Ah ins Kennungsregister.
  Werte wie im Linux-Treiber (nur gelesen). IRQ: IRR beider PICs ohne
  und mit Interrupt der Karte vergleichen (2, 3, 4, 5, 7; 2 = 9), genau
  ein neuer -> der; sonst `/IRQ:n`, Rückfall 5.
  Lehre (Flackern des Öffnen-Dialogs auf dem SCAT): `getkey_m` meldet
  bloßes Bewegen ohne Taste nicht (den Zeiger zeichnet der Kernel), und
  Dialoge, in denen nur Drücken zählt, überspringen Loslassen/Ziehen ohne
  Neuzeichnen – sonst baut sich der Dialog bei jeder Bewegung neu auf, und
  vio_flush zeigt auf dem 286 halbfertige Zustände.
- Konsolenmaus wie gpm (Wunsch des Nutzers), erledigt: Hat in der
  Vordergrund-Sitzung niemand MouOpen gerufen, gehört die Maus dem Kernel
  (vio.c): Zeiger nach der ersten Bewegung, linke Taste ziehen markiert
  (Zellen XOR 77h, `sel_paint` nur auf frisch kopierten Zeilen, Änderungen
  über `mark()`), Loslassen -> `sel_finish` in vio_flush: Text aus dem
  Sitzungspuffer in die Zwischenablage (Kernelsegment 16 KB, CR LF,
  Leerzeichen am Zeilenende weg; bloßer Klick kopiert nichts). Rechte oder
  mittlere Taste: `vio_paste` liefert die Zeichen über kbd_get/kbd_peek,
  solange die Sitzung im Vordergrund ist (kein Überlauf des 32er-Tasten-
  puffers); CR/LF/CR LF -> Enter. FAPI 3Bh/3Ch DosClipPut/DosClipGet
  (Selektor 0 = eigenes DS); EDIT kopiert dorthin und fügt von dort ein
  (über 16 KB nur intern, Kernel-Ablage dann leer). In QEMU geprüft:
  Markieren in COMMAND, Einfügen in COMMAND und in EDIT. Vom Nutzer auf
  dem ASUS P3B-F (PS/2-Maus) bestätigt: Kopieren aus der Konsole geht.
  Testfalle: `ver` gibt vor dem Text eine Leerzeile aus – Bildschirm-
  ausgaben beim Testen nicht mit `grep -v "^$"` filtern.
- Maus: ein Treiber `MOUSE.SYS`, der wie MOUSE.COM von Microsoft/Logitech
  selbst sucht und nimmt, was da ist: PS/2 (Hilfsport des Tastatur-
  controllers, IRQ 12), Busmaus (InPort/Logitech, 23Ch, ID-Register lesen),
  seriell (COM1/COM2: UART erst lesend prüfen, dann DTR/RTS umschalten, die
  Maus antwortet mit 'M'). Optional per Argument festlegen
  (`DEVICE=MOUSE.SYS /COM2`). Braucht Treiber mit Interrupt (DevHlp SetIRQ).
  FAPI wie das Mou-API von OS/2: Ereignisse je Sitzung (nur Vordergrund),
  Zeiger als invertierte Textzelle. Erster Nutzer: EDIT. Test zuerst mit
  serieller Microsoft-Maus in 86Box.
- CHKDSK: Datei-Fragmentierung anzeigen (`CHKDSK *.*`), Oberflächentest
  gehört zu einem späteren ScanDisk; FORMAT, LABEL, DISKCOPY über
  dieselbe DosOpenDrive-Schnittstelle, FORMAT ebenfalls über
  `U<Dateisystem>.EXE` (wie OS/2: `UFAT`/`UHPFS` machen CHKDSK und FORMAT).
- CD ohne Medium (in QEMU mit `change`/`eject` geprüft): neuer
  Treiberstatus `DRV_ERR_NOTREADY` (drv.h). IDE.SYS: nach einem Lesefehler
  REQUEST SENSE (`atapi_pkt`/`atapi_sense`): 2/3Ah beim zweiten Mal ->
  NOTREADY (QEMU und manche Laufwerke melden 3Ah nach einem Wechsel
  einmal), 2/04h je 0,5 s bis 10 s warten, 6 (Unit Attention) nochmal.
  AHA154X.SYS: Auto-Sense liegt hinter der CDB (`ccb.cdb + cdblen`, nicht
  `ccb.sense`!); NCR5380.SYS schickt REQUEST SENSE selbst – beide nur in
  86Box prüfbar. Kernel: `blk_nm[dev]` aus dem letzten Lesen,
  `blk_nomedia` auch für CDs, `mod_mount` setzt `ifs_notready`;
  SELECTDISK, LABEL und QFSInfo (FSI_NOMEDIA) versuchen bei CDs ein
  Einhängen. COMMAND (`not_ready_d`), CHKDSK, FM: „keine CD eingelegt“
  bei bsize 2048. Offen: ISO9660.IFS liefert keine Datenträgerbezeichnung
  (VOL zeigt „keine Bezeichnung“).
- CHKDSK auf CD-ROM (Entscheidung des Nutzers, festgehalten): heute „CHKDSK
  kann CD-ROM-Laufwerke nicht prüfen“, solange es kein U*.EXE gibt. Später
  denkbar: Lesbarkeitsprüfung (Oberflächentest) für CDs, und ein Dateisystem
  für beschreibbare Medien bringt sein eigenes U*.EXE mit – CHKDSK nimmt
  es dann automatisch (Reihenfolge in task_chkdsk.c: erst U*.EXE suchen,
  Meldung nur, wenn keins da ist).
- Lange Namen auf CD (Wunsch des Nutzers): Joliet erledigt (in QEMU mit
  `genisoimage -J` geprüft, auch Wechsel auf eine CD ohne Joliet, XCOPY
  von der CD auf C: mit EA-Namen, fsck sauber). `ISO9660.IFS`: `mount`
  nimmt den Joliet-Baum (SVD Typ 2, Escape `%/@`, `%/C`, `%/E` bei 88),
  `take` wandelt UCS-2 -> CP437 (`lat2cp`, Unbekanntes `_`). 8.3-
  Ersatznamen wie Windows 95: `basis()` (6 Zeichen + Endung), `~k` = k-ter
  Eintrag mit gleicher Grundform (`fill_alias` zählt mit `scan(SC_COUNT)`,
  nur für READDIR/NAMEPATH); `scan(SC_NAME)` findet lange Namen ohne
  Groß/klein und Ersatznamen (`STAMM~k.EXT`). Neue Modulaufrufe
  `IFSM_LABEL` (Bezeichnung aus dem PVD, VOL) und `IFSM_NAMEPATH` (CD
  zeigt `D:\Neuer Ordner`, alte Programme bekommen 8.3) -> `mod_label`/
  `mod_namepath` im Kernel. UDF (DVD, ab 1996) als eigenes `UDF.IFS` –
  zeitlich DOS 6.0/7.0.
  ISO 9660:1999 und Rock Ridge erledigt (in QEMU geprüft mit genisoimage:
  `-R`, `-iso-level 4 -D`, `-J -joliet-long -R` und ohne alles; Baum mit
  206-Zeichen-Namen, UTF-8-Namen (Größe, Griechisch), `Neuer Ordner`,
  10 Ebenen tief: DIR /B, DIR "d:\neuer ordner", TYPE der tiefen Datei,
  XCOPY D:\ C:\CDT\ /S /E – der griechische Name steht auf dem EA-
  Laufwerk als W-Satz im Original): `mount` wählt Joliet vor dem EVD
  (Deskriptor Typ 2, Version 2 = ISO 9660:1999, Namen bis 207 Byte ohne
  `;1`) vor Rock Ridge (SP BE EF am Anfang des System Use im "." des
  Stamms, `sp_skip`) vor reinem ISO. `lng` = lange Namen (8.3-Ersatz-
  namen, uni_tell), `bytes` = Namen als Bytes -> `name_bytes`: gültiges
  UTF-8 (2/3 Byte, 4 Byte -> `_`) sonst Latin-1, dann uni2cp wie Joliet.
  Rock Ridge (`su_parse` hinter Name + Füllbyte + sp_skip): NM-Teile
  sammeln (ohne CURRENT/PARENT), CE-Fortsetzungen (bis 4) und CL
  (verlegtes tiefes Verzeichnis: Größe aus dessen "."-Eintrag) liest
  `getent` nach und lädt danach den Verzeichnisblock wieder in den
  DMA-Puffer; Einträge mit RE fallen weg, `rr_moved` im Stamm ist
  versteckt. Rechte (PX), Zeiten (TF) und Links (SL) bleiben unbenutzt.
  Joliet geht vor Rock Ridge (Entscheidung beim Bau, wie Windows): auf
  CDs mit beidem kürzt Joliet lange Namen auf seine Grenze (64 bzw. 103
  Zeichen mit -joliet-long). Modul danach 6,1 KB.
- `COPY` mit Verketten (`A+B [Ziel]`, ohne Ziel an A anhängen) und Datum/
  Uhrzeit der Quelle (wie MS-DOS) – erledigt, in QEMU geprüft. Verketten
  binär (kein ^Z-Textmodus). `HELP Befehl` = `Befehl /?`, `HELP` zeigt
  interne Befehle und die Programme in `\DOS`.
- `ATSYS`: CHS-Anfang der Partition im MBR gegen die BIOS-Geometrie prüfen
  und warnen (siehe Falle oben). Erledigt: `mbr.asm` (nur `atdos-hd.img`)
  rechnet den Startsektor aus LBA und INT-13h/08h-Geometrie um, CHS aus der
  Tabelle nur als Rückfall – in QEMU mit 16/32 statt 16/63 geprüft (alter
  MBR hängt, neuer startet). Auf dem SCAT bestätigt: `atdos-hd.img` startet
  direkt am Adaptec (64/32). Ein eigener FDISK sollte denselben MBR schreiben.
- `JOIN` (Wunsch des Nutzers, wie MS-DOS 3.1–5.0), erledigt, in QEMU
  geprüft: `JOIN A: C:\DISK` (Verzeichnis leer, fehlt es, wird es
  angelegt; nicht der Stamm), `JOIN` zeigt, `JOIN A: /D` hebt auf. FAPI
  4Bh/4Ch DosJoin/DosQJoin. kernel.c: `join_drv[]`, Pfade in der hinteren
  Hälfte von `subst_sel` (`JOIN_OFF`), `join_map()` läuft in `resolve()`
  nach `subst_map()` (`C:\DISK\X` -> `A:\X`), `resolve_v` lehnt das
  eingehängte Laufwerk ab, ebenso SELECTDISK/QFSInfo/OpenDrive/
  FreeSpace/Label (`join_hidden`). Nicht einhängbar: Startlaufwerk,
  SUBST-Laufwerke, aktuelle Laufwerke, Laufwerke mit offenen Dateien oder
  mit SUBST/JOIN darauf. Aufheben nur, wenn kein Task darin steht
  (`join_under`) und nichts offen ist. CHDIR/QCURDIR holen die
  Schreibweise über die Grenze (`namepath_j`). DIR/TREE laufen hindurch.
  Vom Nutzer in 86Box bestätigt: JOIN funktioniert.
  DIR zeigt JOIN-Verzeichnisse wie Windows als `<JUNCTION>` mit Ziel
  (`disk [A:\]`), COMMAND fragt dazu DosQJoin ab (`join_mask`, `join_at`).
  CD auf andere Laufwerke wie MS-DOS (in QEMU geprüft): je Task merkt sich
  der Kernel das Verzeichnis von bis zu 4 weiteren Laufwerken (`dcwd()`,
  `NDCWD`, im Pfadsegment `subst_sel` hinter SUBST/JOIN, `DCWD_OFF`);
  CHDIR auf fremdes Laufwerk speichert dort, SELECTDISK tauscht (fehlt das
  Verzeichnis inzwischen: Stamm), `resolve_v` nimmt es für relative Pfade,
  `in_use` schützt es vor RD, Kinder erben die Tabelle. DosQCurDir mit
  CX = Laufwerk + 1 (`DosQCurDirD`), COMMAND `CD A:` zeigt es. TREE zeigt
  wie MS-DOS keine versteckten/System-Dateien.
- Leeres Diskettenlaufwerk (vom Nutzer in 86Box gemeldet: A:/B: ohne
  Diskette „zugreifbar“): `floppy.c` merkt `nomedia` (Wechselleitung
  bleibt nach dem Schritt gesetzt, oder READ ID ohne Index), `fd_read`/
  `fd_write` scheitern dann. `revalidate` und `vol_present` setzen
  `ifs_notready`, `fapi_dispatch` macht aus jedem Fehler dann
  FAPI_ERR_NOTREADY; QFSInfo meldet FSI_NOMEDIA, SELECTDISK lehnt ab.
  COMMAND/CHKDSK/MSD: „Laufwerk nicht bereit - keine Diskette
  eingelegt.“ In QEMU mit `eject`/`change` geprüft. Dabei behoben:
  `disk_blk` zählte B: (Gerät 1) als „Platte 1“ (MSD, FDISK!).
- Treiber mit Interrupt: Grundlage und IDE erledigt (siehe Konventionen).
  `AHA154X.SYS` mit IRQ auf dem SCAT bestätigt (Anzeige „IRQ 11, DMA 6“,
  Start von der Adaptec-Platte über den Interrupt, 3× zwei XCOPY
  gleichzeitig über IDE/Adaptec/CD ohne Fehler). IRQ aus Befehl 0Bh
  (Byte 2: Bit 0–3 IRQ 9–12, Bit 5/6 IRQ 14/15), Routine quittiert bei
  INTV mit IRST (sonst bleibt die ISA-Leitung oben) und weckt; fertig ist,
  wenn `mb[1].status` gesetzt ist (`wait_mbox`). In 86Box (`scsi_x54x.c`)
  löst START kein HACC aus, MBIF kommt nach HACC erst nach IRST.
  Diskette schläft ebenfalls (proc_block), `MOUSE.SYS` erledigt. `has_opt()` und `hex()` in drvlib.h.
- `NCR5380.SYS` (drivers/ncr5380.c), erste Stufe, in 86Box vom Nutzer
  bestätigt (auf Anhieb): T130B an 350h, zwei IBM-Platten (63/504 MB) und
  CD erkannt, Start von der Trantor-Platte (C:). Das Trantor-BIOS hängt
  bei einer 2-GB-Platte (BIOS-Übersetzung 64/32, 1 GB) – AT-DOS braucht
  das Karten-BIOS nicht (in 86Box „Disabled“). Trantor T130B (53C400,
  Ports 350h/340h/250h/240h, 5380-Register ab Basis+8), PIO mit REQ/ACK je
  Byte, Arbitrierung + Auswahl ohne ATN, Phasen nach CSBS, langes Warten
  mit ProcBlock-Schlaf (1 Takt). Erkennung lesend (MR Bit 6 und TCR Bit
  4–6 = 0), dann TCR als Probe (wirkt nur im Zielmodus). `/P:340` usw.
  86Box-Karten (scsi_ncr53c400.c, scsi_t128.c, scsi_aic6360.c): T130B per
  I/O; LCS-6821N, RT1000B, LS2000, T128 mit Registern im 16-KB-Fenster
  des Karten-BIOS (C800h–DC00h) -> braucht DevHlp für physischen Speicher
  (OS/2: PhysToVirt/PhysToGDTSelector); AHA-1520A und SB16-SCSI: AIC-6360.
  Zweite Stufe (Nutzer: PIO zu langsam). Erster Test in 86Box: Busfehler
  auf D: (Lesen 40h, Schreiben 4F8h) – Reihenfolge war falsch: 86Box (und
  das Datenblatt) beginnen beim Laden des Blockzählers nur, wenn der 5380
  schon im DMA-Betrieb ist. Jetzt wie Linux: MR=DMA|Busüberwachung, DMA-
  Start, dann Richtung, dann Blockzähler. Nach einem gescheiterten Block-
  versuch bleibt der 53C400 in 86Box auf „Zähler geladen“, dann scheitert
  auch PIO (tx_mode bleibt DMA). Nach der Korrektur vom Nutzer in 86Box
  bestätigt: XCOPY von 28 Dateien auf die Trantor-Platte fehlerfrei, in
  annehmbarer Geschwindigkeit.
  Datenphasen in Vielfachen von 128 Byte im 53C400-Blockbetrieb – Richtung
  in Basis+0 (Bit 6 lesen), Blockzahl in Basis+1, 5380 MR=DMA und Start
  über Register 7 (empfangen) bzw. 5 (senden, ICR mit DBUS), je Block
  warten bis Status Bit 2 = 0, dann `rep insb/outsb` über Basis+4; am Ende
  auf Bit 7 (5380 erreichbar) warten, MR=0. Scheitert es: Bus-Reset,
  `blockmode = 0`, Meldung, Wiederholung per PIO; `/PIO` erzwingt PIO.
  Ohne IRQ (Pufferwechsel je 128 Byte sind kurz). Nächste Stufen:
  Speicherfenster-Karten, AIC6360.SYS. NDRV auf 6 erhöht (MEMMAP_SEL 168h).
- `NCR8XX.SYS` (drivers/ncr8xx.c, 6.0, in QEMU mit `-device lsi53c810`
  und `lsi53c895a` geprüft: Platte + CD, XCOPY auf die SCSI-Platte,
  CHKDSK, SHUTDOWN, fsck sauber, Inhalte gleich). PCI Mechanismus 1 mit
  Suche über den PCI-Dienst des Kernels (bus.c), Chiptabelle Hersteller
  1000h, BAR 0 = I/O, Befehlsregister I/O + Busmaster. SCRIPTS in `scr[]`
  (je Befehl neu gebaut, `build()`): SELECT ATN -> Phasenschleife (JUMP
  WHEN) -> MSG OUT IDENTIFY 80h, Befehl, Daten (Busmaster direkt nach
  `buf_phys`), Status, MSG IN: 00h fertig (INT 1), 04h DISCONNECT ->
  WAIT DISCONNECT, WAIT RESELECT, IDENTIFY lesen, weiter; anderes
  quittieren. Lehren aus QEMU: der LSI geht nach der Auswahl immer nach
  MSG OUT (ohne IDENTIFY INT 2) und trennt vor den Daten trotz 80h
  (ohne Wiederauswahl Zeitüberschreitung). Abfragebetrieb über ISTAT,
  Frist über DH_TICKS; STO (SIST1 Bit 2) = kein Gerät. IRQ (in QEMU
  geprüft, `info irq`: 1.185 Interrupts auf IRQ 11 bei XCOPY): PCI-IRQ
  aus Register 3Ch, `ncr_irq` -> `collect()` liest ISTAT, DSTAT/DSPS,
  SIST0/1 (löscht den pegelgesteuerten Interrupt), sammelt per ODER,
  `done`, proc_run; `run()` schläft je 2 Takte und prüft danach selbst
  (wie IDE: verlorener/geteilter IRQ hält nichts auf). `/NOIRQ` oder
  belegter IRQ: Abfragebetrieb wie vorher (Startmeldung nennt den
  Grund). Vom Nutzer auf dem 486 in 86Box bestätigt: MSD zeigt „IRQ 9
  belegt NCR8XX.SYS“ (vorher altes Abbild ohne IRQ – Release `latest`
  neu laden!); mit IRQ den DOS-Ordner per FM mehrfach auf D: (250 MB,
  1.128 Dateien) kopiert und per DELTREE gelöscht, CHKDSK /F ohne
  Fehler. Offen: synchrone/Wide-Übertragung. Vom Nutzer auf seiner 486 in 86Box
  bestätigt: Platte und ZIP-Laufwerk am NCR erkannt, `\DEMO` aufs ZIP
  kopiert (Programme laufen von dort), CHKDSK ohne Fehler.
  Vorladen beim Plattenstart dafür vergrößert: preload.c nimmt bei
  >= 600 KB konventionell 8000:0000 (60 KB, 16 Dateien) statt 0060:0000
  (30 KB, 8); kmain gibt der Speicherverwaltung erst nach CONFIG.SYS den
  Bereich ab 80000h (`mem_init(..., 512, ...)`, dann `mem_free`).
  Seit AHCI.SYS (17.11.2026) reichten 60 KB nicht mehr (ISO9660.IFS
  „nicht gefunden“, 66,8 KB vorgeladen): Stellen in `pre[]` sind jetzt
  Paragraphen (`off`, `pre_used`, `pre_max`), Bereich bei >= 600 KB
  von 8000:0000 bis vor die EBDA (0040:0013 · 64 − 8000h, ~127 KB),
  sonst wie bisher 0060:0000 (`pre_max` 760h); `pre_read` blendet
  SCRATCH2 auf die Datei ein.
- Busdienste (Vorschlag mit dem Nutzer abgestimmt: im Kernel statt
  PCI.SYS/ISA.SYS, wie OEMHLP$ bei OS/2), in QEMU geprüft (PC mit NCR
  und SB16, `isapc` ohne PCI): `kernel/bus.c` in KTEXT2 (erstes
  Codesegment ist mit ~61 KB fast voll). `pci_init` beim Start nach
  fd_init: CF8h erst lesen – Bits 0–1 ungleich 0 = kein PCI-Host,
  nichts schreiben (ISA dekodiert 10 Bit, CF8h wäre 0F8h =
  Koprozessor); Tabelle `pci_tab` (32, Bus 0 + hinter Brücken,
  Mehrfunktion). DevHlp 14–18: PCIFIND (Hersteller/Gerät, n),
  PCICLASS, PCIREAD/PCIWRITE (Wert über 4 Byte im Treiber-DS), CLAIM
  (RES_IO/RES_DMA; DH_SETIRQ trägt RES_IRQ ein, UNSETIRQ und
  gescheitertes INIT löschen). drvlib: `claim`, `pci_find`, `pci_rd`,
  `pci_wr`. Alle Treiber melden ihre Ports an. FAPI 51h DosBusInfo
  (BUS_PCI/BUS_RES) -> MSD: Computer-Seite PCI-Liste mit Hersteller-
  und Klassennamen, IRQ-Seite Besitzer, Treiber-Seite Ports/DMA/IRQ.
  PCI-Mechanismus 2 (frühe Intel-Boards 420TX/ZX, z. B. ASUS PCI/I-
  486SP3/SP3G; in 86Box geprüft: PCI/I-486SP3 zeigt Host-Brücke, den
  eingebauten NCR 53C810 (IRQ 9), ISA-Brücke und ET4000/W32p; NCR8XX.SYS
  startet von der SCSI-Platte, XCOPY + CHKDSK sauber; QEMU mit
  Mechanismus 1 unverändert): bus.c `pci_ok` 1/2, `m2_on` (CF8h = F0h |
  Funktion << 1, CFAh = Bus, Register bei C000h + Gerät · 100h, danach
  CF8h = 0), 16 Geräte je Bus. Erkennung erst nach Mechanismus 1 (sonst
  läse der Kernel auf Mechanismus-1-Boards bei C000h – dort kann ein
  Gerät sitzen): CF8h und CFAh byteweise 00h, dann Kennung der Host-
  Brücke bei C000h. Lehre: 86Box liefert auf Mechanismus-2-Boards beim
  32-Bit-Lesen von CF8h FFFFFFFFh – das galt vorher als „kein PCI“.
  ISA-PnP erledigt (Reihenfolge des Nutzers nach dem SVGA-Zustand; im
  Kernel statt ISAPNP.SYS, passend zu den Busdiensten): `kernel/pnp.c`
  (KTEXT2), `pnp_start` in kernel.c ruft `pnp_init` vor der CONFIG.SYS-
  Schleife (PNP=OFF wird vorab im Puffer gesucht, darf überall stehen).
  Ablauf nach der Spezifikation 1.0a: Initiation Key (LFSR ab 6Ah) an
  279h, CSN zurücksetzen (02h = 04h), Wake[0], Lese-Port aus einer Liste
  (nur einer, der FFh liest), serielle Isolation (72 Paare 55h/AAh,
  Prüfsumme), CSN vergeben; dann zwei Durchgänge über die Ressourcen-
  daten (Status 05h Bit 0, Daten 04h): erst Geräte merken, die ein PnP-
  BIOS schon eingeschaltet hat (30h Bit 0, act = 2, Ressourcen gelten
  als belegt), dann je logischem Gerät die erste abhängige Funktion, die
  ganz passt (`want_io`: Ports frei = alle Bytes FFh bei ausgeschalteter
  Karte und nicht an ein anderes PnP-Gerät vergeben; `want_irq` nach
  Rangfolge 5, 7, 10, 9, 11 …, nie 0/1/2/6/8/12/13/14/15, IRQs der COM-
  Ports aus dem BDA und der PCI-Geräte; `want_dma` 1, 3, 5, 6, 7, 0 zuletzt
  – Refresh –, nie 2/4), schreiben (60h+2k, 70h/71h Flanke steigend,
  74h+k), 30h = 1. Passt keine Funktion, bleibt das Gerät aus. Zuletzt
  02h = 02h (Wait for Key). Tabelle `pnp[8]` in DGROUP (danach 64.990
  Byte), Startmeldung „ISA-PnP: CTL0031 220h 330h 388h, IRQ 5, DMA 1,
  DMA 5“, FAPI_BUSINFO `BUS_PNP` (`struct fapi_pnpdev`), MSD zeigt die
  Geräte auf der Computer-Seite. Ausnahme von „erst lesen“: 279h/A79h
  sind nach der Spezifikation reine Schreibports (279h = Status von
  LPT2, Schreiben harmlos). Geprüft: auf dem Entwicklungsrechner gegen
  eine nachgebildete SB16 PnP (3 abhängige Funktionen + Gameport) und
  ein Modem (`tools/pnptest`, Aufruf im Kopf von sim.c): Normalfall
  220h/IRQ 5/DMA 1+5, 220h belegt -> 240h/300h, vom BIOS eingeschaltet
  -> bleibt, das Modem weicht dessen IRQ aus; in QEMU (keine PnP-Karten)
  Start unverändert, SB16 (nicht PnP) weiter erkannt, isapc mit 4 MB.
  86Box: SB16 PnP / AWE32 PnP starten dort ohne Ressourcen (nur PnP-BIOS
  oder Betriebssystem stellen sie ein, src/sound/snd_sb.c) – Test nur
  beim Nutzer. Danach in 86Box (hier gebaut, s. „Bauen und testen“)
  bestätigt: AWE32 PnP auf dem 486 PVI-4SP3 – alle vier logischen Geräte
  eingeschaltet, SB16.SYS findet die Karte, MSD listet sie. Offen:
  AWE32-Wavetable (620h), Einstellungen von Hand.
- Weitere SCSI-Treiber, Ziel NCR-Familie (in 86Box vorhanden): zeitlich
  passend für 5.0 der ISA-NCR 53C400 (z. B. Trantor T130B, PIO); die
  PCI-Chips 53C810/825/875 (SCRIPTS-Prozessor, PCI-Konfiguration mit
  32-Bit-Portzugriffen) gehören zu 6.0 auf dem 386/486. Die 53C8xx sind
  die Standard-SCSI-Controller des Nutzers auf PCI-Maschinen: für 6.0 der
  wichtigste neue Plattentreiber (`NCR8XX.SYS`, mit Interrupt).
- Adaptec AIC-7xxx (PCI), geplant für 6.0 (Wunsch des Nutzers,
  14.11.2026; 86Box bildet AHA-2940 / AIC-7870, AHA-2940 Ultra /
  AIC-7880 und AHA-2944UW nach): eigener Treiber `AIC7XXX.SYS`, der
  AHA154X-Code passt nicht (anderer Chip: programmierbarer Sequenzer mit
  eigenem Programm im Chip-RAM, SCBs statt Mailboxen). Vorgehen wie
  NCR8XX: PCI-Suche über die Busdienste (Hersteller 9004h, Geräte-IDs
  aus 86Box), BAR I/O, Busmaster; Sequenzer-Programm selbst schreiben
  (einfach: ein Befehl zur Zeit, ohne Trennen/Tagged Queuing), dann IRQ,
  Wechselplatten/CD (DRV_MEDIA, DRV_EJECT, Sense), Sperrgruppe. Register
  und Ablauf aus dem Datenblatt bzw. der 86Box-Nachbildung lesen; Linux
  aic7xxx (GPLv2 bzw. BSD-dual) und FreeBSD ahc nur als Nachschlagewerk,
  deren Sequenzer-Assembler nicht übernehmen. Zuerst prüfen, wie
  vollständig 86Box den Sequenzer nachbildet.
  Stand (14.11.2026, erste Stufe in 86Box geprüft): 86Box (seit Nov. 2026,
  src/scsi/scsi_aic7xxx.c) bildet den Sequenzer Befehl für Befehl nach,
  Bus und DMA laufen über eigene Zeitgeber – also auch bei angehaltenem
  Sequenzer. Erste Stufe `drivers/aic7xxx.c` daher ohne Sequenzer-
  Programm: HCNTRL PAUSE, Auswahl mit ENSELO|ENAUTOATNO, IDENTIFY 80h,
  CDB/Status/Meldungen per automatischem PIO (SPIOEN, SCSIDATL), Daten
  per Chip-DMA (STCNT/HCNT/HADDR, DFCNTRL SCSIEN|SDMAEN|HDMAEN, am Ende
  FIFOFLUSH), Überzähliges per BITBUCKET; Abfragebetrieb (erst pausenlos,
  dann je Takt schlafen). PCI 9004h: 7078/7178/7278/7478 (AIC-7870),
  8078/8178/8278/8478 (AIC-7880). Schmal (IDs 0–7). Test-VM: P3B-F mit
  `scsicard_1 = aha2940u` (Karten-BIOS aus, Vorgabe), SCSI-Platte
  `hdd_02_scsi_location = 0:00`. Geprüft (P3B-F, AHA-2940 Ultra, 100-MB-
  Platte an ID 0): auf Anhieb erkannt und eingehängt (D:), XCOPY C:\DOS
  (86 Dateien), CHKDSK sauber, COMP alle gleich, nach SHUTDOWN fsck
  sauber. IRQ (danach, ebenso geprüft): PCI-IRQ aus 3Ch, `later2(sm0,
  sm1)` – erst 2.000 Abfragen, dann CLRINT SCSIINT, SIMODE0/1 auf die
  erwarteten Ereignisse (Auswahl: SELDO/SELTO, DMA: DMADONE/PHASEMIS/
  BUSFREE, sonst REQINIT/BUSFREE), HCNTRL INTEN, schlafen (höchstens 2
  Takte); `aic_irq` prüft INTEN + INTSTAT (geteilter IRQ), nimmt INTEN weg
  und weckt. `/NOIRQ`. Vom Nutzer in 86Box bestätigt (P3B-F, statt
  NCR8XX): alle vier Platten (63 MB, 2 GB, 600 MB, eine unformatiert) und
  das CD-ROM (ID 6) am Adaptec erkannt, Start von der Adaptec-Platte C:.
  Danach (15.11.2026) ebenso bestätigt: XCOPY von der CD G: gleichzeitig
  auf D: und E: (beide am Adaptec), CHKDSK auf beiden ohne Fehler, DIR G:
  richtig.
  Wide (Wunsch des Nutzers, 15.11.2026; in 86Box geprüft mit AHA-2944UW,
  Platten an ID 0 und ID 9: beide „(Wide)“, XCOPY C:->D:->E:, CHKDSK
  beider sauber, COMP gleich): chip_reset liest beim ersten Mal SBLKCTL
  – SELWIDE ohne SELBUSB = Karte mit 16-Bit-Anschluss (so meldet die
  Karte ihre Verdrahtung nach dem Reset, 86Box wie das Datenbuch) – und
  schreibt danach SELWIDE zurück; Suche dann über IDs 0–15, `/ID:` bis
  15. Je Ziel `wd[id]` (0 offen, 1 Wide, 2 schmal): beim ersten Befehl
  nach IDENTIFY die WDTR-Meldung 01 02 03 01 (ATN erst vor dem letzten
  Byte weg, `mo`/`mon`/`moi`), Antwort in MSG IN als erweiterte Meldung
  (`mi`/`mii`, eine 00 darin ist kein COMMAND COMPLETE), MESSAGE REJECT
  oder keine Antwort = schmal; vor jeder Auswahl SCSIRATE WIDEXFER nach
  wd. chip_reset nach Fehlern setzt wd zurück (neu verhandeln).
  `/NOWIDE`. Alle Längen sind gerade (INQUIRY 36, Sense 18, Sektoren) –
  WIDEODD braucht es nicht. Units weiter höchstens 8 (DRV_MAXUNITS).
  Vom Nutzer in 86Box bestätigt (15.11.2026): Wide-Karte mit einer
  Platte an ID 14 (F:), XCOPY von der CD auf F:, CHKDSK ohne Fehler.
  Offen: synchron/Ultra (SDTR; 86Box überträgt ohnehin ohne Takt), echte
  Hardware.
- Ton (Wunsch des Nutzers: lieber SB16 als AIC-6360; Vorrang Vordergrund
  für Spiele), Stufe 1 und 2 erledigt, in QEMU mit `-device sb16` und
  `-audiodev wav` geprüft (Mitschnitt nach Frequenz je Viertelsekunde
  ausgewertet): `SB16.SYS` (drivers/sb16.c) – DSP-Reset (vorher lesen:
  alle Leseports FFh = nichts), Version E1h, beim SB16 IRQ/DMA aus Mixer
  80h/81h; 16-KB-DMA-Puffer (neuer DevHlp `DH_DMABUF` = kseg_dma, physische
  Adresse in den Treiber), zwei Hälften (seit dem DX4-Test vier Abschnitte),
  Auto-Init (SB16 41h + B6h/C6h,
  DSP 2/3: Zeitkonstante 40h + 48h + 1Ch), IRQ füllt eine nicht volle
  Hälfte mit Stille. Mixer SB16 30h–3Ah, SB Pro 22h/04h/26h/28h/2Eh.
  Kernel: `DH_AUDREG`, `FAPI_AUDIO` (4Fh, ohne Kernelsperre – Schreiben
  wartet im Treiber per ProcBlock), `DRV_AUDIO` mit `struct aud_req` (je
  Programm eine, ein schlafender Schreiber behält seine; Treiber prüft
  `gen` nach dem Aufwachen). Mehrere Programme (NAUD 4): `aud_pick` =
  Vordergrund-Sitzung, sonst zuletzt geöffnet; beim Wechsel AR_STOP +
  AR_START; wer nicht dran ist, schläft Länge / Bytes je Takt (Echtzeit,
  Daten verworfen) – geprüft: Hintergrund 6 s 440 Hz + Vordergrund 2 s
  880 Hz -> 880, dann 440 ab der Echtzeitstelle, zusammen 6 s.
  `PLAY.EXE` (WAV PCM 8/16, VOC Block 1/2/9; nur Esc bricht ab, damit ein
  DETACH-PLAY COMMAND die Tasten nicht wegnimmt), `MIXER.EXE`. Testfalle:
  q.py tippt ~0,45 s je Taste – zeitkritische Abläufe per Stapeldatei.
  Stufe 3/4 erledigt (FM in QEMU mit `-device adlib,iobase=0x380` geprüft
  – QEMU legt die AdLib auf iobase+8 = 388h; MPU-401 nur in 86Box
  prüfbar): `SB16.SYS` erkennt OPL an 388h (Zeitgeber-Test, Status 06h =
  OPL2, sonst OPL3 – QEMU meldet fälschlich OPL3) und MPU-401 (`/M:`,
  Reset FFh mit Bestätigung FEh, UART 3Fh), lädt auch ohne DSP; `/NOFM`,
  `/NOMPU`. FAPI: AUD_CAPS, AUD_FMOPEN/FMWRITE (struct fapi_fmreg)/
  FMCLOSE, AUD_MIDIOPEN/MIDIWRITE/MIDICLOSE, FAPI_QTICKS (50h, Stub:
  BIOS-Takt * 5,5). Kernel: `struct aclient` fmc/mdc, gleiche Vorrangregel
  (`cl_pick`); FM: 512 Register je Programm in einem Kernelsegment
  (`fm_sel`), beim Wechsel `fm_load` (AR_FMRESET, Register mit Tasten
  los) und danach immer auch der laufende Auftrag (sonst fehlt die erste
  Note – Fehler beim ersten Test); MIDI: Programm/Lautstärke je Kanal aus
  dem Strom mitgelesen (`md_track`, laufender Status), beim Wechsel
  AR_MIDIRESET + neuer Stand. PLAY: `apps/midiplay.h` – SMF 0/1 (bis 64 KB,
  32 Spuren, Tempo, SysEx an den MPU), eigene FM-Instrumente (16
  Familien nach GM-Programm/8, 5 Schlagzeugklänge auf Kanal 10), 9/18
  Stimmen, älteste wird abgelöst; IMF (560/700 Hz). Zeit in 10 ms über
  DosQTicks, Rest in µs (`time_add_us`, mul16/div32, `sdiv` begrenzt).
  Geprüft: IMF 440 Hz 1 s, MIDI A3/E4/A4 mit richtigen Frequenzen.
  Klangbeispiele in `\DEMO` (tools/mkaudio.py, beim Bauen erzeugt):
  KLANG.WAV (Arpeggio, 11 kHz 8 Bit), ODE.MID / ODE.IMF (Ode an die
  Freude, gemeinfrei, mit Bass) – in QEMU alle drei hörbar.
  Vom Nutzer auf dem SCAT in 86Box bestätigt: `PLAY AKKORD.WAV` (aus
  Windows 3.1) spielt über den SB16, ebenso über Sound Blaster 2.0;
  nach dem Umbau für alte DSP auch ohne Endlosschleife, FM auf SB 2.0.
  Alte Karten (vom Nutzer gemeldet: SB 1.5 spielte endlos, SB 1.0 stumm):
  DSP 1.xx kennt kein Auto-Init (1Ch) und keine Blockgröße (48h) ->
  `single_block` (14h je Hälfte, im IRQ neu gestartet, der 8237 läuft im
  Auto-Init weiter); vor dem SB16 hält D0h Auto-Init bei DSP 2.00 nicht an
  (DAh erst ab 2.01) -> Anhalten per DSP-Reset. In QEMU mit dem
  Testschalter `/V:105` bzw. `/V:200` (alte DSP-Version vortäuschen)
  nachgestellt: Ton 1 s, danach Stille. Auf SB 1.0/1.5 in 86Box noch zu
  bestätigen (86Box: SB 1.0 = DSP 1.05, SB 1.5 = DSP 2.00).
  Vom Nutzer bestätigt: SB 1.5 spielt und endet sauber. SB 1.0 brach
  nach einer Sekunde ab: 86Box steckt ihn auf IRQ 7, SB16.SYS nahm vor
  dem SB16 fest 5 an – nur der erste Einzelblock lief. Jetzt `find_irq`:
  DSP F2h löst einen Interrupt aus, mit CLI das IRR beider PICs ver-
  gleichen (Kandidaten 9, 3, 5, 7, 10, genau einer neu -> der), danach
  Basis+0Eh lesen; `/I:` geht vor. In 86Box mit SB 1.0 und 2.0 geprüft
  (KLANG.WAV volle 2 s im Mitschnitt).
  IMF/MID auf SB16/AWE in 86Box stumm (vom Nutzer gemeldet): echter OPL3 –
  im OPL3-Betrieb (105h = 1) braucht jeder Kanal in C0h die Ausgänge L/R
  (Bits 4–5); IMF ist für den OPL2 geschrieben -> PLAY schaltet für IMF
  den OPL3-Betrieb nicht ein (`fm_start(0)`), MIDI über FM nutzt ihn mit
  C0h | 30h. QEMUs AdLib (OPL2, 38Ah fehlt) zeigte das nicht. MIDI geht
  bei erkanntem MPU-401 dorthin – in 86Box nur hörbar mit eingestelltem
  MIDI-Ausgang, sonst `PLAY /FM`. SB16.SYS stellt einen FM-Regler, der
  beim Start auf 0 steht, auf 75 %. Danach vom Nutzer in 86Box bestätigt:
  IMF/MID spielen auf SB16/AWE.
  ATDOS.SYS jetzt 73,6 KB (Grenze 80 KB des Diskettenladers) – Platz wird
  knapp, Seltenes nach KTEXT2 verschieben.
  ISA-PnP erledigt (s. Busdienste). Offen:
  (SB16 PnP/AWE32 PnP, nach der Intel/Microsoft-Spezifikation), AWE32-
  Wavetable (6.0). SBEMU/VSBHDA (GPL) nur als Nachschlagewerk für die
  virtuelle SB der DOS-Boxen in 6.0.
- SCSI-Wechselplatten (vom Nutzer auf dem 486 gemeldet: ZIP ohne Medium
  beim Start ließ sich danach nicht mehr einlegen), erledigt für
  NCR8XX.SYS (in QEMU mit `scsi-hd,removable=on` am lsi53c895a geprüft:
  Start mit und ohne Medium, `eject`/`change` im Monitor, Superfloppy
  und ZIP-Abbild mit Partition 4, DIR/TYPE/Schreiben, CHKDSK, fsck
  sauber). Treiber: INQUIRY Byte 1 Bit 7 (RMB, auch Typ 7 = MO) -> Einheit
  auch ohne Medium (blocks 0), `bsize | DRV_BS_REMOVABLE` (8000h);
  neuer Befehl `DRV_MEDIA` (5): TEST UNIT READY, 6/xx -> gewechselt,
  2/3Ah -> DRV_ERR_NOTREADY, nach Wechsel READ CAPACITY (lba = Sektoren,
  count = 1); Unit Attention mitten im Lesen/Schreiben -> neuer Status
  `DRV_ERR_CHANGED` (6). Kernel: `blk[].rem`, `rem_media` (höchstens
  alle 2 s, ohne Medium 1 s, sofort nach DRV_ERR_CHANGED – `blk_chg`),
  Wechsel -> Cache des Geräts weg; kein verzögertes Schreiben
  (bc_writeback); mount_disk gibt einer Wechselplatte genau einen
  Buchstaben (present, eingehängt bei Bedarf). fat.c `revalidate` gilt
  auch für Wechselplatten: `rem_locate` (Sektor 0 mit BPB = ganzes
  Medium, sonst erste FAT-Partition der Tabelle), dann fat_mount;
  `vol_check` (fern) für SELECTDISK/QFSInfo. Meldung „kein Medium
  eingelegt“ (CMD, CHKDSK, FM) für C: und dahinter. AHA154X.SYS und
  NCR5380.SYS genauso umgebaut (`capacity`, `media`, rem/chg, Unit
  Attention -> DRV_ERR_CHANGED; AHA aus dem Auto-Sense `last_sense`,
  NCR5380 per req_sense) – nur in 86Box prüfbar, in QEMU nur der Start
  ohne Karte. Offen: EJECT-Befehl (START STOP UNIT; die Laufwerke haben
  eine Auswurftaste).
  Vom Nutzer auf der 486 in 86Box bestätigt: ZIP ohne Medium gestartet,
  danach eingelegt – das Laufwerk war da.
  Anzeige und Auswerfen (vom Nutzer am 2944UW gemeldet: das leere ZIP
  hieß beim Start „Partition 0, nicht formatiert, 0 MB“; in 86Box
  geprüft): die Laufwerksliste zeigt eine nicht eingehängte Wechsel-
  platte als „Wechselplatte, kein Medium“ bzw. mit Größe. DosEject
  setzt vorher das Sauber-Bit (`ifs_clean(d)` in fat.c, aus
  ifs_shutdown herausgelöst) – ein beschriebenes, ausgeworfenes ZIP galt
  sonst beim nächsten Einlegen als „nicht ordnungsgemäß abgemeldet“
  (AUTOCHECK). Geprüft: Datei aufs ZIP, EJECT, FAT[1] = FFFFh, fsck
  sauber.
- Laufwerkszugriffe asynchron statt synchron (andere Tasks laufen weiter)
- Idee „AT-DOS 5.1“ (vom Nutzer zurückgestellt, DOS-Boxen in 6.0 gehen
  vor): Kompatibilitätsbox wie bei OS/2 1.x – eine einzelne
  Real-Mode-DOS-Sitzung unter 640 KB (z. B. MS-DOS 6 von der SCSI-Platte),
  Rückweg in den Real Mode per CPU-Reset mit Shutdown-Code im CMOS, Box im
  Hintergrund eingefroren. Erweiterung der Zeitlinie (Spezifikation sieht
  Altkompatibilität erst mit DOS 6.0/V86 vor).
  Entwurf (mit dem Nutzer, noch nicht begonnen): DOS in der Box ist das
  FreeDOS-Abbild wie in 6.0 (Vorschlag des Nutzers) – Festplatten sieht
  die Box nicht, A: = Abbild über einen INT-13h-Haken, AT-DOS-Laufwerke
  über den Redirector (INT 2Fh -> INT E0h); jeder Aufruf ist ein Ausflug
  in den PM (hin per LMSW, zurück per CPU-Reset/Dreifachfehler).
  Entscheidung des Nutzers: läuft 5.1 auf einem 386 oder höher, darf der
  Rückweg die schnelle 386-Variante nehmen (PE löschen; kleines Stück
  386-Code mit Laufzeitprüfung, sonst Reset). Dafür zieht der Kernel
  über 1 MB (`PROTECTONLY=NO`, `RMSIZE=` wie OS/2 1.x), 0–640 KB gehört
  der Box, kein Speichertausch. FreeDOS-Kern braucht einen 8086/286-Bau.
  AT-DOS steht vorerst, solange die Box vorn ist (später je Takt kurz
  weiter wie OS/2 1.0). Offen: Zweig/Version (5.1 auf `5.x`?).
- Codesegmente zwischen Instanzen desselben Programms teilen (FX-Kopf muss
  Code und Daten getrennt beschreiben)
- FAPI unter MS-DOS (Wunsch des Nutzers, „EXE darf größer werden“), wie
  die Family API von OS/2 mit BIND, erledigt: Programme rufen die FAPI
  über `call far [2]` (apps/fapi.h, 4 Byte); crt0 beginnt mit `jmp short`
  über den Gate-Zeiger bei Offset 2 (`dw 0, 0023h`) – crt0.o muss zuerst
  gelinkt werden. `mkfx.py --bind=dstub.bin,dstub.map`: statt tools/
  stub.asm kommt `stub/` davor (scrt.asm + fapidos.c, Real Mode, `-0`),
  aufgefüllt um BSS und 1,5 KB Stack (MZ-SS:SP zeigt ans Stubende),
  Stub-Offset 2 = Abstand zum FX-Kopf, FX-Flag `FX_FLAG_DOS`, MZ-minalloc
  bis zum Ende des 64-KB-Programmsegments. DOS lädt den ganzen Rumpf;
  der Stub nimmt das Abbild an Ort und Stelle (image_off - 64 ab CS),
  verkleinert seinen Block (4Ah), nullt BSS, trägt `gate_entry` in den
  Gate-Zeiger ein, setzt INT 23h (Strg+C nur merken) und INT 24h (ohne
  Rückfrage „Fehler“, Code merken -> NOTREADY/WP) und springt hinein.
  `gate_entry` wechselt auf den Stub-Stack und ruft `fapi_dos()`;
  Signale wie im Kernel (Rahmen merken, in sig_tramp springen,
  DosSigReturn stellt zurück). Übersetzt: Dateien (Konsole: LF -> CR LF),
  FindEntry (fortlaufend 4Fh), QCurDir, Umgebung aus dem PSP, ExecPgm
  (4Bh, .EXE anhängen, BG geht nicht), Kbd über INT 16h (Strg+C/Untbr ->
  SIG_BREAK oder Ende 255), Vio direkt in B800/B000, VioSetMode(1)
  sichert den Bildschirm, VioGetBuf als DOS-Block, Grafik über INT 10h +
  Register (Mode X wie im Kernel), Maus INT 33h, QFSInfo (MSCDEX für CD),
  SysInfo aus BIOS. Nicht: Sitzungen, Pipes, DASD, SUBST/JOIN, SetEnv,
  Tastaturbelegung, Zwischenablage (liefert 0). `BINDAPPS` in build.sh.
  Geprüft in DOSBox (Textwerkzeuge mit Umleitung; DOSBox-Shell kann keine
  `|`, ATTRIB ist dort ein interner Befehl) und DOSBox-X mit `autotype`
  und `tools/snap.asm` (TSR: F12 schreibt B800 nach SNAPn.BIN, Anzeige
  `tools/snapshow.py`): EDIT, FM (Betrachter, Befehlszeile über COMSPEC),
  LESS, GRAFIK in allen drei Modi. Unter AT-DOS unverändert.
  Strg+C und Maus unter DOS noch nicht geprüft.
  Alt allein (EDIT-Menü) unter MS-DOS (vom Nutzer gemeldet: ging nicht –
  das BIOS meldet bloßes Alt nicht): Stub `alt_poll`/`kbd_peek_a` liest
  die linke Alt-Taste aus 0418h Bit 1 (ohne erweiterte Tastatur 0417h
  Bit 3), Alt allein unten und wieder los ohne Taste dazwischen ->
  KEY_ALT, erst zwei BIOS-Takte nach dem Loslassen (kommt bis dahin
  eine Taste, verfällt es); eine gelesene Taste bei gedrücktem Alt
  macht das Loslassen wirkungslos (sonst schloss es das eben mit
  Alt+B geöffnete Menü wieder). In QEMU in der Box (FreeCOM, gebundenes
  EDIT) geprüft: Alt, Alt+B/D/S, Esc, Tippen, je zweimal.
  Nachgezogen (vom Nutzer vermisst: XCOPY ging in der Box nicht):
  XCOPY, MOVE, DELTREE, CHOICE, REPLACE, LABEL, MSD gebunden (beide
  Zweige). Auf main dafür MAUSTEST/FPUTEST nicht mehr gebunden und
  KLANG.WAV nur auf der Platte – sonst war die Diskette voll (danach
  11,5 KB frei). Stub `disk_free`: Phantomlaufwerk B: (440Eh meldet einen
  anderen Buchstaben) nicht anfassen – MSD fragte sonst in der Box
  „Insert diskette in drive B:“. In QEMU in der Box (6.0) und in RBOX
  (5.2) geprüft: XCOPY /S, MOVE, DELTREE, REPLACE /A, CHOICE, LABEL,
  MSD /S.
- Lange Namen auf FAT – Entscheidung des Nutzers: Bonus, erst wenn 5.0 alle
  nötigen Funktionen hat, aber auf jeden Fall vor der DOS-Box von 5.1.
  Reihenfolge also: 5.0 komplett -> lange Namen -> 5.1 (Kompatibilitätsbox).
  IBM/OS/2-Modell, also
  `.LONGNAME` als erweitertes Attribut in `EA DATA. SF`, nicht VFAT. Grund:
  MS-DOS-Werkzeuge (CHKDSK, ScanDisk) sehen nur eine normale Datei, während
  sie VFAT-Einträge als Fehler „reparieren“. Dazu ein Prüfprogramm, das
  verwaiste EAs aufräumt. Zusätzlich (Entscheidung des Nutzers): `fat.c`
  liest VFAT-Namen (Windows 95) mindestens, damit Platten und Disketten von
  dort lange Namen zeigen; geschrieben wird weiter per EA. Merker im
  FX-Kopf „kann lange Namen“ (Entscheidung des Nutzers, wie OS/2 1.2):
  Programme ohne Merker bekommen bei der Dateisuche nur 8.3-Kurznamen
  (`BEWERB~1.TXT`), damit ihre Puffer nicht überlaufen; eigene Werkzeuge
  bekommen den Merker, sobald sie lange Namen sauber verarbeiten.
  Entscheidung des Nutzers (Verfahren): **EA-Datei mit Rückverweis**. Grund:
  OS/2 legt die EA-Nummer im Verzeichniseintrag bei Offset 14h ab – genau
  diese zwei Bytes sind bei FAT32 (Pflicht in 6.0) die oberen 16 Bit des
  Startclusters. Deshalb steht im Verzeichniseintrag nichts; `EA DATA. SF`
  speichert zu jedem Satz, wem er gehört (Startcluster des Verzeichnisses +
  8.3-Kurzname), gleich auf FAT12/16 und FAT32. Folgen für den Bau: Cache
  im Kernel (Verzeichnis -> lange Namen), sonst kostet jede Suche
  Plattenzugriffe; Umbenennen/Verschieben/Löschen über das FAPI pflegt den
  Rückverweis mit; das Prüfprogramm (UFAT) findet verwaiste Sätze, deren
  Kurzname im Verzeichnis fehlt, und Dateien, die alte DOS-Werkzeuge
  umbenannt haben. Nicht OS/2-kompatibel (OS/2 sieht die langen Namen
  nicht), dafür FAT32-fest. Hintergrund, warum
  Microsoft VFAT statt EAs nahm: Suche nach langem Namen ohne zusätzliche
  Plattenzugriffe (Name im selben Verzeichnissektor), keine verwaisten EAs
  durch alte DOS-Werkzeuge, Name gehört ins Verzeichnis (wie HPFS/NTFS),
  dazu der Bruch mit IBM 1990–92.
  Stufe 1 erledigt (in QEMU mit einer per mtools beschriebenen VFAT-
  Diskette geprüft): `fat.c` sammelt VFAT-Einträge (`lfn_feed`/
  `lfn_valid`, UCS-2 -> CP437 über `lat2cp`, Prüfsumme `sum83`),
  `lookup_name` findet Pfadteile über 8.3 oder langen Namen (ASCII ohne
  Groß/klein), `fat_readdir` liefert `name` (lang) und `sname` (8.3, ""
  wenn gleich; NT-Kleinschreibungsbits Byte 12 beachtet), `drop_lfn` in
  remove/rmdir/move, neuer IFS-Aufruf `shortpath`. Kernel: IFS_PATHLEN
  261, `task.lfn` aus `FX_FLAG_LONGNAMES` (0x0002, `mkfx.py --lfn`,
  build.sh `LFNAPPS`), FINDENTRY gibt alten Programmen `sname`, QCURDIR
  ihnen den 8.3-Pfad (höchstens 130 Byte). COMMAND und util.c: `"..."` in
  word/next_word, Endung nach dem letzten Punkt, FAPI_CURDIRLEN 263.
  Vom Nutzer in 86Box bestätigt: auf dem Mac angelegter Ordner mit langem
  Namen erscheint unter AT-DOS.
  Aktuelles Verzeichnis in Originalschreibung (IFS-Aufruf `namepath`,
  shortn=0): CHDIR speichert die Namen vom Datenträger, `resolve_v` macht
  daraus beim Auflösen wieder Großbuchstaben, `path_in` vergleicht ohne
  Groß/klein. `CD Neuer Ordner` ohne Anführungszeichen nimmt wie bei
  Windows den Rest der Zeile (Wunsch des Nutzers nach Test in 86Box).
  In 86Box bestätigt (Ordner vom Mac): `cd Neuer Ordner\`, Aufforderung
  `A:\Neuer Ordner`. macOS legt `.`/`..` versteckt an – DIR zeigt genau
  diese beiden immer, andere versteckte (z. B. `.fseventsd`) nur mit /A.
  Merker `FX_FLAG_LONGNAMES` (build.sh `LFNAPPS`): COMMAND, ATTRIB, TREE,
  DELTREE, GREP, PRINT, XCOPY, MOVE, JOIN, EDIT.
  Musterpuffer auf FAPI_PATHLEN, `.`/`..` nur noch genau erkennen (nicht
  jeder Name mit Punkt vorn), Endung nach dem letzten Punkt auch in GREP.
  ATTRIB mit Verzeichnisnamen zeigt/setzt wie NT das Verzeichnis selbst.
  Kernelgröße: erledigt mit KCODE2 (siehe Konventionen).
  Stufe 2 erledigt (in QEMU geprüft, mtools liest alles, fsck sauber):
  Kernel reicht den letzten Pfadteil in Originalschreibung in `ifs_orig`
  (`set_orig` vor create/mkdir/move), `LONGNAMES=` -> `lfn_cfg`. fat.c:
  `vol[].vfat` beim Einhängen (VFAT oder AUTO + lange Einträge im Stamm);
  `name_for`: 8.3 ganz groß -> nur 8.3, ganz klein je Teil -> NT-Bits
  Byte 12, gemischt oder lang -> VFAT-Einträge (`new_entry_lfn`,
  `dir_slots` n freie Plätze am Stück, Unterverzeichnis wächst) und
  Kurzname `gen_short` (NAME~n.EXT, eindeutig). Move gibt den alten Platz
  vorher frei; nur Schreibung ändern (REN kurz.txt Kurz.TXT) erlaubt.
  Stufe 3 erledigt (in QEMU geprüft: frische Diskette und C:, XCOPY von
  VFAT nach EA, REN/MOVE/DEL, Neustart, CHKDSK und fsck sauber):
  `EA DATA. SF` im Stamm (versteckt+System), Sätze zu 32-Byte-Einheiten:
  'L'/0 frei, Einheiten, Verzeichnis-Startcluster (32 Bit), 8.3-Name
  (Rückverweis), Länge, Name. `ea_open` (legt beim ersten langen Namen
  an), `ea_load` (Namen eines Verzeichnisses in ein 16-KB-Kernelsegment,
  vor jeder Schleife über ein Verzeichnis – nie mitten drin, DMABUF!),
  `ea_find`, `ea_add` (freien Satz wiederverwenden, sonst anhängen),
  `ea_del`; Pflege in create/mkdir (`new_entry_n`), remove/rmdir, move.
  `vol[].vfat = 0` heißt EA-Laufwerk. AUTO beim Einhängen: EA-Datei im
  Stamm -> EA (geht vor), sonst lange VFAT-Einträge -> VFAT, sonst EA.
  `dir_cache_reset` vergisst EA-Datei und Namen (Wechsel, Neueinhängen).
  Gemischte Schreibung bei 8.3-Namen wird ebenfalls als Satz gespeichert.
  Merker jetzt auch XCOPY und MOVE; `abs_path` (util.c) schreibt nicht
  mehr groß (nur den Laufwerksbuchstaben). FAPI_ARGLEN 128 (127 Zeichen
  wie MS-DOS), COMMAND-Eingabe bis 126 Zeichen, `\b` am Zeilenanfang
  springt in vio.c in die vorige Zeile. DIR /B und /W. Stufe 4 erledigt
  (in QEMU geprüft): `apps/ufat_lfn.c` – jedes CHKDSK prüft VFAT-Ketten
  (Ordnung, Prüfsumme, direkt vor dem passenden 8.3-Eintrag) und die Sätze
  in `EA DATA. SF` (Verzeichnis + 8.3-Name vorhanden?); /F gibt Verwaistes
  frei. Tab-Ergänzung in COMMAND quotet wie bash: Namen mit Leerzeichen
  bekommen `"`, Datei mit schließendem `"`, Verzeichnis bleibt offen;
  `type "T`+Tab sucht ohne das Anführungszeichen. EDIT hat den Merker
  (in QEMU geprüft): Dateiliste als Namenspool (12 KB, `ent_off[]`),
  Anzeige 12 Zellen, länger -> 11 Zeichen + `\xAF`; Feld und Speichern
  unter mit FAPI_PATHLEN, Pfade nicht mehr groß geschrieben, Titel nur
  bei 8.3-Namen groß; `EDIT Brief an Hans.txt` nimmt wie CD den Rest der
  Zeile. Vom Nutzer in 86Box bestätigt (Dialog mit langem Namen).
  Schreibformat je Laufwerk (Entscheidung des Nutzers): `LONGNAMES=AUTO|
  VFAT|EA` in CONFIG.SYS, Vorgabe AUTO. FAT32 immer VFAT (MS-DOS 6 liest
  FAT32 ohnehin nicht, Austausch mit Windows 95/98 in beide Richtungen).
  FAT12/16: `EA DATA. SF` vorhanden -> EA; VFAT-Einträge vorhanden (beim
  Einhängen im Stamm geprüft) -> VFAT; sonst EA. Nie beide Formate auf
  einem Laufwerk (sonst wechselt eine verschobene Datei das Format, UFAT
  müsste beides prüfen). VFAT-Schreiben braucht: Kurznamen `~1`,
  Prüfsumme, zusammenhängend freie Verzeichnisplätze, lange Einträge beim
  Löschen/Umbenennen mit entfernen, CP437/850 <-> UCS-2. Die EA-Datei mit
  Rückverweis gilt damit praktisch für FAT12/16 und Disketten.
- 287 je Task (in QEMU geprüft): Der 286 setzt bei jedem Hardware-
  Taskwechsel MSW.TS – vorher führte daher jeder 287-Befehl eines
  Programms zu #NM und Abbruch. Jetzt `exc7` (start.asm): CLTS,
  `fpu_nm()` (kernel.c) speichert den Zustand des bisherigen Besitzers
  (`fpu_owner`, FNSAVE 94 Byte in `fpu_area[NTASK]`) und lädt den eigenen
  bzw. FNINIT beim ersten Mal (`fpu_used`); ohne 287 Abbruch wie bisher.
  `fpu_pm_init` beim Start: MSW.MP (auch WAIT prüft TS), FSETPM (der 287
  muss den Protected Mode kennen), IRQ 13 frei. `irq13`: Port F0h
  beschreiben (sonst hält das AT-Latch BUSY und der nächste 287-Befehl
  wartet ewig), aus Ring 3 wie Ausnahme 16 „#MF Koprozessorfehler“ –
  Programm wird beendet. `task_end` -> `fpu_task_end` (Besitz weg,
  `fpu_reset` = CLTS, FNINIT, TS wieder setzen). Demo `\DEMO\FPUTEST
  Start Schritte [/W] [/E]`: zählt im 287 abwechselnd +1/-1 mit DosYield
  dazwischen; zwei gleichzeitig (Stapeldatei mit `start fputest 100
  300000 /w` + `fputest 7 300000`) – Gegenprobe ohne Tausch meldet FEHLER
  bei Schritt 1. `/E`: 1/0 mit unmaskierter Ausnahme -> Abbruch, 287 geht
  danach weiter. Vom Nutzer auf dem SCAT (287XL) bestätigt: 300.000
  Schritte OK, `/e` dreimal hintereinander jeweils #MF. QEMU löst IRQ 13
  nur beim ersten Mal aus (IGNNE nach dem Schreiben auf F0h) – Eigenheit
  von QEMU, nicht des Kernels. Auf dem 286 dauern 300.000 Schritte
  einige Minuten.
- Dateien gleichzeitig: Leser und Schreiber schließen sich aus (FAPI_OPEN
  prüft `open_for_write`, CREATE/Anhängen `in_use`), daher können die
  Größen in den Handles nie auseinanderlaufen (geprüft: `echo >>` auf eine
  Datei, die TYPE gerade liest -> „wird gerade benutzt“). Für Protokolle
  mit `tail -f` bräuchte es Freigabemodi (wie OS/2 DENYNONE) und eine
  gemeinsame Dateigröße – erst bei Bedarf.
- Zweite Referenzmaschine: 286 mit 10–12 MHz für zeitgemäße Geschwindigkeit.
  Nutzer: SCAT mit 12 MHz in 86Box bootet AT-DOS schnell.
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
  auf einem 386SX mit 2 MB. Flache 32-Bit-Programme erst mit 7.0.
  Vorarbeit in 5.0 erledigt: Kernel-Code und -Daten in getrennten Segmenten
  (wie der 16-Bit-Kernel von OS/2 1.x); weitere Tabellen, Stacks und Puffer
  können später in eigene Segmente (`kseg_alloc`).
- Hardware-Zeitraum DOS 6.0 (Entscheidung des Nutzers): Die Zeitlinie muss
  nicht genau stimmen. Obergrenze, bis zu der DOS laufen muss: das Board des
  Nutzers **ASUS P3B-F** (i440BX, PIIX4E, Slot 1, Pentium II/III, AGP, USB,
  APM/ACPI, bis 1 GB SDRAM, Super-I/O W83977EF; in 86Box als `p3bf`).
  Folgen für 6.0: Speicher per E820h bis 1 GB (Bitmap in 4-KB-Seiten:
  32 KB; Anheben auf 2 GB und mehr – Entscheidung des Nutzers – nach
  hinten, erst wenn das Wichtige durch ist: bis 2 GB wachsen nur Bitmap
  und Seitentabellen, darüber stößt der Kernel-Alias ab 80000000h an,
  dann Fenster statt voller Spiegelung bzw. 7.0; XMS der Boxen bekommt
  trotzdem gleich die 32-Bit-Funktionen 88h/89h/8Fh); PIIX4-IDE im Kompatibilitätsmodus wie heute, dazu Busmaster-DMA
  (SFF-8038i/UDMA); Partitionen über 2 GB -> FAT32 ist Pflicht
  (Entscheidung des Nutzers, wegen des Austauschs mit Windows 95/98),
  im Kernel neben FAT12/16 inkl. VFAT-Namen lesen; AGP-Grafik mit VBE 2.0/3.0 und
  linearem Bildspeicher oberhalb 16 MB (über Seitentabellen/Selektoren);
  Tastatur/Maus an USB über die Legacy-Emulation des BIOS (sieht aus wie
  Port 60h/64h), eigener USB-Stack (UHCI) höchstens später; Ausschalten über
  die 16-Bit-Protected-Mode-Schnittstelle von APM 1.2 (passt zum 16-Bit-
  Kernel, ACPI wäre zu groß); Warteschleifen immer über den PIT messen, nie
  über Befehlszählen (Pentium III ist hunderte Male schneller als der 286).
  Dazu PCI, 53C8xx, VESA VBE 1.2/2.0.
  Test des Nutzers: AT-DOS 5.0 läuft auf dem P3B-F in 86Box (IDE, Diskette,
  Tastatur, Sitzungen); nur der PCI-SCSI-Controller NCR 53C8xx wird nicht
  erkannt – erwartet, dafür gibt es noch keinen Treiber (`NCR8XX.SYS`, 6.0).
- DOS-Sitzungen in DOS 6.0 wie OS/2 2.x (MVDM), Wunsch des Nutzers:
  jede Sitzung eine eigene V86-Maschine (1 MB + HMA, präemptiv, geschützt –
  ein Absturz trifft nur die Sitzung); virtuelle Gerätetreiber (VDDs) für
  Bildschirm, Tastatur, Maus, COM/LPT, Zeitgeber, DMA fangen Ports und
  Speicher ab; eingebautes DOS in der Box, das Dateizugriffe an den Kernel
  weiterreicht (alle AT-DOS-Laufwerke sichtbar, auch FAT32/IFS, für DOS-
  Programme als 8.3); DOS-Einstellungen je Sitzung (EMS/XMS/DPMI_MEMORY_
  LIMIT, DOS_HIGH/UMB, IDLE_SENSITIVITY gegen Warteschleifen, VIDEO_
  RETRACE_EMULATION, HW_TIMER, COM_HOLD …), EMS/XMS/DPMI vom Kernel statt
  EMM386/HIMEM in der Box; „bestimmte DOS-Version“ wie VMB: echtes DOS
  (MS-DOS 6, FreeDOS) aus einem Disketten-/Plattenabbild in einer Sitzung
  starten; Windows 3.1 in einer Sitzung (WIN-OS/2-Weg), später seamless.
- Gedankenspiel des Nutzers (nicht beschlossen, nur festgehalten):
  grafische Oberfläche als **Presentation Manager nach OS/2 1.x**
  (Schnittstelle Win*/Gpi* nach Petzold „Programming the OS/2
  Presentation Manager“ 1989 und IBM PM Programming Reference, beide frei
  als PDF; EDM/2-Wiki), aber mit der **Optik und Startoberfläche von
  Windows 3.x**: Systemfarben/-bilder wie 3.1 (graue 3D-Knöpfe, blaue
  Titelleiste), Programm-Manager (Gruppen als MDI-Fenster, Symbole,
  Taskliste Strg+Esc) und Dateimanager als eigene PM-Programme darüber.
  Grundlage heute schon da: VESA mit linearem Bildspeicher für FAPI,
  Maus, Sitzungen, präemptiv. Reizvoll: schnittstellengleich mit OS/2 1.x
  + NE-Lader + DLL-Namen (PMWIN, PMGPI, DOSCALLS) -> echte OS/2-1.x-PM-
  Programme. Win16 ließe sich darauf setzen (wie Odin/WIN-OS/2 seamless):
  USER/GDI (eigen oder Wine mit einem PM-Treiber statt x11drv) bilden
  Fenster und Zeichnen auf PM ab (Ursprung oben links -> unten links,
  Nachrichten, DC -> Presentation Space); Win16-Programme sind 16-Bit-NE
  und passen direkt zum Kernel. Grafiktreiber unter dem PM: zuerst
  **VGA** 640×480×16 (läuft auf allen Maschinen, auch dem 286; ET4000 und
  Cirrus haben im BIOS kein VBE 2.0 mit linearem Bildspeicher), VESA
  dort, wo es da ist. Erste Karte mit eigenem beschleunigtem Treiber:
  **S3 Trio3D** (86C365, Wunsch des Nutzers: höchste Priorität; am
  P3B-F, VBE 2.0 mit linearem Bildspeicher, 2D-Engine der S3-Familie mit
  Trio64-kompatiblen Registern – Rechteck füllen, BitBLT, Linien, Ports
  oder MMIO –, Hardware-Mauszeiger; nur in 86Box testbar, QEMU hat keine
  S3). Danach **Cirrus 54xx** (gute Datenbücher, einfache BitBLT-
  Einheit, QEMU emuliert eine GD5446 `-vga cirrus`), dann ET4000/W32.
  Die ISA-Karten kann der Nutzer in 86Box zwischen den Maschinen
  tauschen; S3-ISA-Chips (801/805/911/924/928) teilen die 2D-Engine mit
  der Trio3D. Nachschlagewerke: Datenblätter, Linux/X.Org-Treiber (GPL,
  Herkunft vermerken), 86Box für das Registerverhalten.
- Win16, Optionen (noch nicht entschieden): 1. echtes Windows 3.1 in
  einer DOS-Sitzung (kommt mit den Sitzungen, braucht Windows-Lizenz);
  2. eigenes Win16-Teilsystem auf Basis von Wine (krnl386/user/gdi, wie
  otvdm/winevdm): Win16-Programme sind 16-Bit-PM (NE-Format) und passen
  direkt zum Kernel – NE-Lader legt die Segmente in die LDT, kein V86,
  keine Emulation; Aufwand ist USER/GDI auf einer eigenen Grafikschicht,
  die auch ein Win32-Teilsystem (Wine, 7.0) bräuchte; LGPL als abgegrenzter
  Teil; 3. ReactOS nur als Nachschlagewerk (NTVDM für DOS, WOW unfertig).
  Vorschlag: erst 1, dann 2 als eigenes Vorhaben zusammen mit Win32.
- Grafik in DOS 6.0: Video-BIOS/VESA über eine V86-Umgebung für Moduswechsel
  (allgemeiner VESA-Treiber), Spezialtreiber je Chip (ET4000 usw.) für Tempo.
  DOS-Boxen brauchen einen virtuellen Bildschirm wie VDD (Windows 3.0) bzw.
  VVGA (OS/2 2.0): Hintergrund-Box schreibt per Seitentabelle in einen
  Schatten bei A0000h–BFFFFh, VGA-Ports 3C0h–3DFh über die I/O-Bitmap
  abfangen, Kartenzustand beim Umschalten sichern/herstellen (SVGA-Erweiterungen
  je Chip). Grafik-Boxen im Hintergrund notfalls einfrieren (wie OS/2 2.0 anfangs).
- Reihenfolge nach dem ESDI-Test (abgestimmt mit dem Nutzer): 1. 43/50
  Textzeilen mit `MODE` (erledigt), 2. EDIT fertig (SIG_SHUTDOWN-Nachfrage,
  Dateiliste – erledigt), 3. Treiber mit Interrupt (DevHlp SetIRQ; IDE
  und AHA154X erledigt, Diskette offen), 4. `MOUSE.SYS`,
  danach der ISA-Bereich für 5.0 (Entscheidung des Nutzers): ISA-SCSI
  (NCR 53C400/Trantor T130B, evtl. AHA-1520/AIC-6360) und VGA-Grafik
  wie OS/2 1.x – Standardmodi (12h 640×480×16, 13h 320×200×256) direkt
  über die VGA-Register (kein BIOS im Protected Mode), FAPI-Zugang zum
  Bildspeicher für das Vordergrundprogramm (wie `VioGetPhysBuf`), beim
  Sitzungswechsel sichern oder Programm einfrieren. PCI (53C8xx) und
  VESA bleiben bei 6.0. Später: FDISK, DISKCOPY, SUBST, UNDELETE usw.,
  lange Namen auf FAT, dann 5.1.
- Hardware-Referenz 86Box (Quellcode, GPL v2): lesen, um Register und
  Verhalten zu verstehen, nie Code übernehmen (Lizenz offen). Datenblätter
  bleiben erste Quelle; der Emulator ist nachsichtiger als echte Hardware.
  Interessant für 5.0: NCR 5380/53C400 (Trantor T130B,
  Rancho RT1000B, Longshine LCS-6821N), AHA-1520A/AIC-6360 (PIO).
  Adaptec 154x und BusLogic laufen in 86Box über denselben Code (`scsi_x54x.c`).
- Speicher in DOS 6.0, Phase 1a erledigt (Entscheidung des Nutzers:
  durchgehend 32 Bit bis 1 GB, alles in 4-KB-Seiten – wegen DOS-Boxen mit
  DPMI/XMS und dem Weg zu 7.0; der SX ist dafür nicht mehr Maßstab).
  start.asm fragt im Real Mode E820h ab (`e820_map`, bis 32 Einträge zu
  20 Byte, `e820_n`), sonst E801h (`e801_lo` KB 1–16 MB, `e801_hi`
  64-KB-Blöcke darüber), zuletzt 88h. mem.c: `pg_t` = unsigned long
  (Seitennummer), `mem_alloc(n)` -> erste Seite (0 = keiner),
  `mem_alloc_low` unter 16 MB (kseg_dma, ISA-DMA), `mem_free(p, n)`,
  `PAGES(bytes)`, `PG_LIN(p)`, Suche ab Merker `hint`. Bitmap bis 256 MB
  (8 KB) fest bei 9000h, darüber im ersten passenden RAM ab 1 MB
  (Seiten reserviert); `MEM_MAX_PG` = 1 GB. Unter 640 KB frei ab
  Kernelende (auf Seiten gerundet). `put_desc` setzt Basis 24–31 (Byte
  7), `desc_base()` liest sie (seg_free). Alle Felder mit Seitennummern
  sind `pg_t` (task img/code_unit, ses unit/save/gfx_save, bc_unit,
  ld_cu); Zähler bleiben `unsigned` (Segmente <= 16 Seiten, nur
  GFX-Puffer mehr). Lehre: Watcom kürzt unsigned long -> unsigned ohne
  Warnung, `(unsigned long)u << 8` in vio.c (Sitzungspuffer) übersehen
  -> #GP erst, als der Speicher über 16 MB lag. Test: `hint` testweise
  auf 256 MB setzen (alles wird oben vergeben). FAPI_MEMINFO: CX =
  Größe, ab 18 Byte `total_kb32`/`free_kb32` (alte Programme 10 Byte,
  gekappt; fapi.h übergibt sizeof). In QEMU geprüft: 2 MB bis 1 GB, 2 GB
  -> 1 GB, isapc; mit allem oberhalb 256 MB: XCOPY über NCR, PLAY (DMA
  unter 16 MB), GRAFIK 12 mit Sitzungswechsel, fsck sauber. Rundung auf
  4 KB kostet bei 2 MB rund 45 KB (frei 976 statt 1.026 KB).
  Erstes Kernel-Codesegment danach bei 63,8 KB -> mem.c nach KTEXT2
  (Einsprünge `__far` in mem.h, `set_desc` und der Cache-Rückruf
  `mem_reclaim` über Thunks `kf_set_desc`/`kf_reclaim`), jetzt 60,6 KB.
  `-os` statt `-ox` brachte nur 0,7 KB – nicht genommen. Geprüft: 3 MB,
  CACHE=1536, TASKB bekommt 640 KB, Cache 1.536 -> 1.408 KB.
  Phase 1b erledigt (in QEMU geprüft): `kernel/paging.c` in KTEXT2,
  `paging_init()` direkt nach mem_init: Seitenverzeichnis + je 4 MB eine
  Seitentabelle (einzeln per mem_alloc, beschrieben über SCRATCH/
  SCRATCH2), 1:1 von 0 bis `mem_top_pg()` (mindestens das erste MB),
  alle Seiten P|W|U (Schutz vorerst weiter über Segmente), dann CR3 und
  CR0.PG (pragma aux `pg_enable`). Die 286-TSS haben kein CR3: ein
  Seitenverzeichnis für alle Tasks. Kosten: 8 KB bei 2 MB, 1 MB bei
  1 GB. start.asm: Vektor 14 jetzt EXC_ERR (386 legt einen Fehlercode
  ab), `fault()` meldet „#PF Seitenfehler bei CS:IP, Adresse“ aus CR2
  (eigener Text, die statische Meldung bleibt unverändert). Startzeile
  zeigt „Paging an (n Seitentabellen)“, freier Speicher ab 64 MB in MB.
  Geprüft: CR0 = 8000001Bh, Zugriff auf 256 MB bei 4 MB RAM ->
  #PF mit Adresse 10000004h; mit allen Vergaben oberhalb 256 MB XCOPY
  über NCR, PLAY, GRAFIK 12 + Sitzungswechsel, SHUTDOWN, fsck sauber;
  isapc mit 2 MB. Vom Nutzer in 86Box bestätigt: 486 mit 64 MB („Paging
  an (16 Seitentabellen)“) und ASUS P3B-F mit 256 MB (255 MB frei, 64
  Seitentabellen; mit FM Dateien über NCR8XX aufs ZIP kopiert, CHKDSK
  ohne Fehler); auf dem P3B-F MEM 261.676 KB erkannt, 259.944 KB frei,
  MSD listet alle PCI-Geräte inkl. S3 auf Bus 1 hinter der AGP-Brücke und
  NCR 53C875 (IRQ 10). BIOS-Name zeigte dort „. Awar,Copyright (C)
  1984-98, Award Softwa“ – `rom_str` beginnt jetzt bei „(C)“/„Copyright“,
  wenn die Folge eines davon enthält (davor steht oft Müll); Cache
  bleibt ohne CACHE= bei 1 MB (dynamischer Cache = freier Speicher kommt
  später). Damit ist Phase 1 fertig; nächste Phase 2
  (präemptiv, Sperren je Gerät, asynchrone Plattenzugriffe).
- DOS-Boxen, Phase 3 Stufe 1 erledigt (in QEMU geprüft): Grundlage V86.
  Umbau des Kerns dafür: (1) **Kernel-Alias**: paging.c trägt jede
  Seitentabelle zusätzlich bei Verzeichniseintrag 512+i ein (physisch
  ab linear 80000000h = `KALIAS`), `alias_on()` rechnet danach alle
  Speicherdeskriptoren der GDT um (Gates nicht) und lädt GDTR/IDTR neu,
  `put_desc` addiert KALIAS selbst, sobald `k_alias` gesetzt ist,
  `desc_base` zieht ihn ab. Physische Adressen (`buf_phys`, DMA) bleiben
  physisch. Linear 0–4 MB gehört damit frei der laufenden Box.
  Lehre: LGDT/LIDT im 16-Bit-Code laden nur 24 Bit Basis – Präfix 66h
  nötig (`k2_lgdt`), sonst bleibt die GDT bei 0002xxxxh. (2) **Alle TSS
  386** (`struct tss386` in kern.h, 104 Byte, `tss_init`, `ACC_TSS`
  89h): CR3 je Task (die CPU lädt es beim Wechsel, schreibt es aber nie
  zurück – deshalb auch `tss_k.cr3` nach paging_init setzen), iomap
  hinter der Grenze (jeder Port aus Ring 3/V86 = #GP). (3) **Alle Gates
  386-Interrupt-Gates** (8Eh): nur sie führen aus V86 in den Kernel.
  Rahmen 32 Bit (EIP, CS, EFLAGS je 4 Byte, aus V86 dazu ESP, SS, ES,
  DS, FS, GS), alle Handler enden mit IRETD, sichern mit PUSHAD (Programme
  in Boxen nutzen 32-Bit-Register). irq0/irq13 prüfen „aus Ring 3“ jetzt
  als EFLAGS.VM oder CS-RPL 3. EXC legt einen 4-Byte-Fehlercode ab.
  Watcom benutzt im Kernel FS/GS (sieht man im Registerabzug) – die
  386-TSS sichern sie jetzt mit.
  Box (`kernel/v86.c`, KTEXT2): .COM -> `load_com` (kernel.c; COMMAND
  lehnt .COM nicht mehr ab), `v86_create`: Seitenverzeichnis (0 = eigene
  Tabelle, ab 512 wie der Kernel), Seitentabelle mit 640 KB eigenen
  Seiten (einzeln, nicht zusammenhängend), ROM C0000–FFFFF 1:1 nur
  lesen, A0000–BFFFF fehlt (Stufe 2), eigene Seite F0000 mit Stummeln
  „ARPL n; IRET“ je Vektor (ARPL ist in V86 #UD -> Dienst n, wie die
  BIOS-Haken von Windows 386), HMA = Umlauf auf 0–64 KB. PSP bei
  1000:0000 (Befehlszeile mit Leerzeichen vorn wie DOS), TSS mit VM|IF,
  IOPL 0. Monitor `v86_exc` aus exc_common (EFLAGS.VM): #GP -> CLI/STI/
  PUSHF(D)/POPF(D)/INT n/INT3/INTO/IRET(D)/HLT/IN/OUT/INS/OUTS mit
  Präfixen, virtuelles IF/IOPL/NT in `vfl[t]`; INT n über die IVT der
  Box, zeigt der Vektor noch auf den Stummel, gleich den Dienst (ein
  Trap statt drei); #DE/#DB/INT3/INTO/BOUND in die IVT der Box; sonst
  (#PF, unbekannter Befehl) beendet `fault()` die Box (`fault_vm`).
  Dienste über die Sitzung des Tasks (`box_ctl` in kernel.c für Task,
  Sitzung, Schlafen, Ende). Box-Speicher über das rohe Fenster `VWIN`
  (Basis ohne Alias, nur im Kontext der Box gültig). `v86_destroy`
  schaltet auf das CR3 des Kernels um, wenn die Box sich selbst beendet,
  bevor ihr Seitenverzeichnis frei wird.
  Lehren: in exc_common erst PUSHAD, dann BP setzen (sonst verliert die
  Box BP); nach `pop ds` ist DS = 0 (aus V86 genullt) – QEMU liest dann
  ohne #GP aus linear 0 der Box, echte CPUs lösen #GP aus: danach nur
  über SS zugreifen. Geprüft: HALLO (Ausgabe, IF, eigener INT 60h,
  32-Bit-Register über Taktinterrupts, Befehlszeile, ERRORLEVEL 5), zwei
  Boxen mit Rechenschleife gleichzeitig in eigenen Sitzungen (COMMAND
  bleibt bedienbar, Strg+C beendet je eine, Speicher kommt ganz zurück),
  #PF auf B800 und `mov eax,cr0` beenden nur die Box; Regression XCOPY
  IDE <-> NCR8XX, CHKDSK, GRAFIK 12, SHUTDOWN, fsck sauber; isapc 2 MB,
  512 MB, alle Vergaben über 256 MB. Erstes Codesegment jetzt 63,3 KB –
  vor weiterem Code Seltenes nach KTEXT2 verschieben. Offen: MEM zählt
  Box-Speicher unter „BIOS, Boot, Puffer“. Vom Nutzer in 86Box
  bestätigt: drei HALLO-Boxen gleichzeitig, dabei Dateien über NCR8XX
  kopiert, CHKDSK ohne Fehler; auf dem 386SX mit 2 MB zwei HALLO-Boxen
  gleichzeitig, dabei kopiert.
  Lehre (Kernel-Panik auf der 486 in 86Box: #GP bei `task_jump`, Fehler-
  code 00E0h = Puffer von Sitzung 3): das 386-TSS sichert ES/FS/GS und
  lädt sie beim Zurückwechseln; Watcom hält Fernzeiger in FS/GS (z. B.
  Sitzungspuffer), `vio_close` löscht den Deskriptor -> beim Wechsel
  zurück in einen Task mit altem FS ein leerer Deskriptor. `task_jump`
  legt jetzt ES = KDATA, FS = GS = 0 ins TSS und holt FS/GS danach vom
  Stack zurück, nur wenn noch gültig (`sanitize_sel`). QEMU traf die Lage
  im Nachstellversuch nicht. Danach vom Nutzer auf der 486 bestätigt:
  drei Box-Sitzungen beendet, dabei kopiert, CHKDSK ohne Fehler, keine
  Panik mehr.
  Stufe 2 erledigt (in QEMU geprüft): Bildschirm – `v86_start` (aus
  task_create, sobald die Sitzung feststeht) schaltet die Sitzung ins
  Vollbild (`vio_setmode(s, 1, t)`, wie EDIT) und trägt die zwei Seiten
  des Sitzungspuffers (`vio_buf_lin`) bei B8000/B9000 in die Seiten-
  tabelle der Box ein; A0000–BFFFF sonst eine Ersatzseite. Änderungen
  erkennt `v86_poll` (im Scheduler vor vio_flush) am Dirty-Bit der beiden
  PTE: löschen, `vio_dirty(s)`; läuft gerade die Box selbst, CR3 neu
  laden (sonst hält der TLB D=1 und die CPU setzt es nie wieder). Ohne
  Kernelsperre, SCRATCH mit win_save/restore. `v86_destroy` gibt B8/B9
  nicht frei, merkt sich den Text bis zur Cursorzeile (`capture`), nach
  `vio_task_end` gibt `v86_replay` ihn in der Sitzung des Aufrufers aus
  (wie die NT-Konsole; sonst verschwände die Ausgabe eines DOS-Programms
  mit dem Vollbild). INT 10h/21h-Ausgabe schreibt selbst in B800 (`vtty`,
  Cursor im BIOS-Datenbereich 450h, `cur_put` -> vio_setcur), kein
  vio_tty/ANSI mehr. BDA beim Anlegen aus dem echten (physisch 400h)
  kopiert, Bildschirmfelder 80x25, Takt 46Ch aus der Echtzeituhr
  (`rtc_ticks`, ohne 32-Bit-Division). Takt: `account` rechnet 100 Hz in
  18,2 Hz um (vt_acc in Tausendsteln); solange INT 8 und 1Ch auf den
  Stummeln stehen, zählt nur 46Ch weiter, sonst virtueller INT 8 (eigener
  Stummel F000:0400 „ARPL 8; INT 1Ch; IRET“). Tastatur: kbd_irq ruft
  `v86_key` (außer Alt+Esc – sonst beendete Esc die Box beim Wegschalten,
  im Test passiert) -> Scancode-Ring je Box im Vordergrund; INT 9 nur
  zugestellt, wenn umgebogen, sonst holt Port 60h aus dem Ring; INT 16h
  weiter über kbd_get (deutsche Belegung). Zustellung `inject` beim
  Rücksprung (Ende von v86_exc und aus irq0 nach preempt: `v86_tick`,
  Zeiger auf EIP im Rahmen), nur bei virtuellem IF, `vimr`/`visr`
  (EOI an Port 20h löscht das niedrigste Bit, die Standard-Stummel für 8/9
  auch). Ports: 20h/21h, 60h/64h, 61h (Refresh-Bit kippt), 40h–43h
  (Zähler läuft), 3DAh/3BAh (Rücklauf kippt), 3D4h/3D5h Cursor 0Eh/0Fh;
  Rest FFh/verpufft. BIOS: INT 10h 00/01/02/03/05/06/07/08/09/0A/0E/0F/
  11/12/13/1A, 11h, 12h, 13h (CF), 15h (86h warten, 88h = 0), 16h (00h
  liefert graue Tasten mit AL 0 wie das AT-BIOS), 1Ah 00–04, 33h AX=0;
  INT 21h dazu 2Ah/2Ch. Test `\DEMO\BOXTEST.COM` (apps/boxtest.asm):
  B800 mit Farben, INT 1Ch zählt (131 Takte in ~7 s), INT 9 mit Port 60h
  und EOI, Rücklauf-Schleife, Rollen per INT 10h; im Hintergrund per
  START läuft der Takt weiter, Alt+Esc hin und zurück, Strg+C, Speicher
  danach wie vorher; XCOPY über NCR8XX neben BOXTEST, fsck sauber; isapc
  2 MB. Beobachtung: eine Box, die an 3DAh wartet, trappt pausenlos und
  nimmt anderen ihre Zeitscheibe – später IDLE_SENSITIVITY wie OS/2.
  Vom Nutzer in 86Box (386SX, 4 MB) bestätigt: zwei BOXTEST gleichzeitig, dabei Dateien
  auf D: kopiert, CHKDSK ohne Fehler.
  Stufe 3, erster Schritt erledigt (in QEMU geprüft): FreeDOS in der
  Box. FreeDOS-Kern (d6791ad, 386, FAT32, ohne UPX) und FreeCOM deutsch
  (d52ba90) vom Nutzer erlaubt aus dem Quelltext gebaut (GitHub-Releases
  und ibiblio sperrt das Netz der Umgebung, git geht), als Binärdateien in
  `freedos/` (README.txt mit Herkunft, COPYING, `tools/freedos.sh` baut
  neu). build.sh legt `build/freedos.img` an (360 KB, `mformat -B
  fat12com.bin`, KERNEL.SYS zuerst, COMMAND.COM, BOXSHELL.COM, CONFIG.SYS
  mit `SWITCHES=/F /N` und `SHELL=A:\BOXSHELL.COM`, AUTOEXEC.BAT) ->
  `\DOS\MDOS\FREEDOS.IMG`; `DOSBOX.CMD` = `START %DOSBOX%`, die Variable
  setzt der Kernel wie COMSPEC. Kernel: Endung `.IMG` -> `load_img`
  (Bootsektor nach 0:7C00, DL = 0, Abbild bleibt offen in `box_img[t]`),
  `box_ctl(BOX_READ)` liest einen Sektor nach `box_sec` (mit Kernel-
  sperre; erst danach legt v86.c VWIN um – ifs_read kann schlafen, eine
  andere Box verbiegt sonst das Fenster). v86.c: INT 13h nur Laufwerk 0
  (00/02/04/08/15/16/17/18, 03 = schreibgeschützt), CHS mit der Geometrie
  aus dem BPB (`v86_disk`), Diskettenparameter bei F000:0800; BDA: ein
  Diskettenlaufwerk, keine Platten (FreeDOS meldet „no hard disks“).
  INT E0h = Box-Schnittstelle (00h Befehlszeile der Box nach ES:DI, 01h
  Box beenden). `apps/boxshell.asm` ist SHELL=: holt die Befehlszeile,
  startet `A:\COMMAND.COM A:\ /E:1024 /K A:\AUTOEXEC.BAT` bzw. `/C
  Befehl`, beendet die Box mit dessen Rückgabewert -> EXIT schließt die
  Box (FreeDOS selbst meldete sonst „Bad or missing Command Interpreter“).
  Strg+C: `v86_fgbox()` – in einer Box mit DOS gehört es dem DOS (kbd.c
  setzt kbd_break_req nicht). Leerlauf: 16 leere INT-16h-Abfragen
  hintereinander, INT 28h und INT 2Fh 1680h schlafen einen Takt; XCOPY
  neben einer wartenden FreeDOS-Box ist nicht langsamer. Geprüft: Start
  bis zur Eingabe, VER, DIR, TIME, deutsche Tasten, Strg+C bricht nur
  die Zeile ab, EXIT. Offen: Box mit DOS hängt -> bisher kein Abschuss
  (Strg+C gehört dem DOS; später eigene Taste oder über die Sitzungs-
  liste); Schreiben aufs Abbild; MEM zählt Box-Speicher unter „BIOS“.
  Vom Nutzer in 86Box (386, AT-DOS386) bestätigt: DOSBOX startet, VER,
  DIR, TIME gehen; COPY auf A: meldet wie vorgesehen „Laufwerk ist
  schreibgeschützt“ (A: ist das gemeinsame Startabbild aller Boxen –
  Schreiben dorthin würde sich zwischen gleichzeitigen Boxen in die
  Quere kommen; beschreibbar werden die AT-DOS-Laufwerke über den
  Redirector).
  Redirector erledigt (in QEMU geprüft: MD/CD/RD, COPY in beide
  Richtungen mit 25/27 KB – Inhalte gleich, REN, DEL *.*, TYPE, Umleitung
  `>`, Programm von C:, VOL; fsck sauber): BOXSHELL trägt die AT-DOS-
  Laufwerke (INT E0h 12h) als Netzlaufwerke in die CDS ein (Flags C000h,
  Backslash-Offset 2), meldet die SDA (5D06h -> INT E0h 11h) und biegt
  INT 2Fh 11xxh auf INT E0h 10h um (`retf 2` mit `inc sp` – ADD zerstört
  CF). `kernel/redir.c` (KTEXT2) erledigt die Unterfunktionen mit den
  FAPI-Funktionen über `box_fapi` (Kernelpuffer: `fapi_kcall`, sonst
  setzt fapi_inner RPL 3 auf den Selektor), Box-Speicher über das
  Fenster `RWIN_SEL(t)` je Task. FreeDOS-Eigenheiten: Argument auf dem
  Stack (beim TSR [SP+8]), Datenpuffer bei READ/WRITE ist die DTA der SDA
  (FreeDOS setzt sie auf den Puffer), CLOSE zählt die SFT selbst herunter,
  DOS prüft vor jedem Schreiben den Modus im SFT (bei CREATE ist das
  Argument das Attribut -> Modus 2 eintragen). Lehren: FreeCOM-COPY setzt
  erst die Größe (Schreiben mit 0 Byte -> FAPI 52h DosNewSize); DEL *.* löscht zwischen
  FINDFIRST/NEXT – Suche zählt Einträge, daher letzten Namen je Suche
  merken (`slast`) und zurückgehen, wenn er fehlt. Bezeichnung (Attribut
  08h) über FAPI_LABEL. Lesen+Schreiben (in QEMU geprüft, auch Kürzen
  über mehrere Cluster, fsck sauber): `DosOpen` CX = `OPEN_RW` (2, Datei
  muss da sein, allein offen wie CREATE – `in_use`; Schreibschutz/
  Verzeichnis -> DENIED), Handle bekommt IFS_F_WRITE, gelesen wird über
  dasselbe Handle. FAPI 52h `DosNewSize` (wie OS/2) -> `ifs_setsize`
  (fat.c): kürzen über den neuen Treiberaufruf `truncate` (letzter Eintrag
  in `struct ifs_driver`, `fat_truncate` gibt die Kette hinter dem
  Cluster mit Byte size-1 frei), verlängern für jedes IFS mit Nullen über
  `write`. Stub: OPEN_RW = 3D02h, NewSize = Seek + Schreiben mit 0 Byte.
  Weiter offen: dieselbe Datei in mehreren Handles gleichzeitig (Leser und
  Schreiber schließen sich aus, Größe je Handle).
  SETVER (Wunsch des Nutzers): `SETVER.EXE` (FAPI, gebunden – läuft auch
  in der Box), Tabelle als Text in `X:\DOS\MDOS\SETVER.LST`
  (Startlaufwerk aus %DOSBOX%, sonst %COMSPEC%), höchstens 48 Einträge
  (BOXSHELL liest 1023 Byte). BOXSHELL holt das Startlaufwerk (INT E0h
  13h), liest die Liste und legt die Tabelle im MS-DOS-Format (Länge,
  Name, Haupt-, Nebenversion, 0 = Ende) resident ab, Zeiger in LoL+37h –
  FreeDOS wertet sie beim EXEC aus (task.c `SetverGetVersion`). BOXSHELL
  gibt FreeCOM eine Umgebung mit `DOSBOX=X:\DOS\MDOS\FREEDOS.IMG` mit.
  Start aus CMD.EXE erledigt (in QEMU geprüft: HALLO, eine DOS-.EXE
  (MZ ohne FX), .BAT, ERRORLEVEL 5/7 kommt an, `COMMAND` interaktiv im
  aktuellen Verzeichnis, DOSSTART=SESSION; FX-Programme, gebundene und
  .CMD weiter nativ): kernel.c `dos_kind()` (.COM, .BAT, .EXE ohne
  FX-Signatur „CH“ bei e_lfanew) -> `load_dos()`: Befehlszeile der Box =
  8.3-Pfad (`ifs_namepath(..., 1)`) + Argumente, `load_img` von
  `X:\DOS\MDOS\FREEDOS.IMG` des Startlaufwerks (fehlt es, ein .COM wie
  früher in der nackten Box über `load_com`). Gilt für jedes ExecPgm,
  also auch START/FM. `DOSSTART=SESSION` (`dos_session`): EXEC_SYNC wird
  für DOS-Programme (`dos_cmd`) zu EXEC_ASYNC. BOXSHELL: bei /C erst
  INT 10h 0003h (sonst gäbe `v86_replay` die FreeDOS-Startmeldungen an
  CMD zurück), dann INT E0h 14h (QCURDIR des Box-Tasks, der Laufwerk und
  Verzeichnis vom Aufrufer erbt; 8.3, weil die Box kein LFN-Merker hat)
  -> 0Eh + 3Bh, A:/B: nicht (gibt es in der Box nicht). CMD: `.BAT` ist
  Typ 4 (geht an ExecPgm, nicht mehr an run_batch), `COMMAND[.COM]
  [/C x]` -> %DOSBOX% mit den Argumenten. Erstes Codesegment danach
  62,7 KB. Tempo (vom Nutzer gemeldet: auf dem 386SX dauert es, bis die
  Ausgabe kommt, auf der 486 deutlich kürzer): gezählt je HALLO-Aufruf
  ≈ 8.400 Monitor-Traps (CLI/STI je ~1.600, INT n 3.300, IRET 1.600)
  und 348 Sektoren vom Abbild – fast alles Start von FreeDOS/FreeCOM.
  BOXSHELL startet `.COM`/`.EXE` jetzt direkt (4B00h, Rest der Zeile als
  Befehlszeile, `direct`), FreeCOM nur für `.BAT`/interaktiv: 167
  Sektoren, ≈ 6.000–6.700 Traps. Der Rest ist der FreeDOS-Start (u. a.
  Startmeldungen über INT 10h je Zeichen). Tasten, die während des Starts
  getippt werden, gehen an die Box und verfallen.
  Box offen halten erledigt (wie NTVDM, in QEMU geprüft: mehrere DOS-
  Programme hintereinander mit Verzeichniswechsel, ERRORLEVEL, .BAT,
  COMMAND nimmt dieselbe Box, nach EXIT des Besitzers ist der Speicher
  wieder frei): BOXSHELL meldet nach jedem Programm INT E0h 15h (AL =
  Rückgabewert) und springt danach an den Anfang (`next`, Stack neu).
  Kernel `BOX_PARK`: hat die Box einen Aufrufer in derselben Sitzung,
  `v86_park` (Text sichern, Vollbild weg, Text ausgeben, `box_ses = -1`
  -> keine Tasten/Strg+C/Bildschirmabfrage mehr), child_rc und Aufrufer
  wecken, `park_owner[t] = Aufrufer + 1`, T_WAIT; sonst wie BOX_EXIT.
  `box_reuse` in EXECPGM (nur EXEC_SYNC): geparkte Box des Aufrufers
  bekommt Befehlszeile (`dos_line`), Name, Laufwerk/Verzeichnis/dcwd,
  `v86_start`, T_READY; `%DOSBOX%`-Abbild = interaktiv (COMMAND).
  `task_end` des Besitzers beendet seine geparkte Box. Erstes Code-
  segment jetzt 63,2 KB.
  Kleinere Punkte erledigt (in QEMU geprüft): COMMAND.COM auch in
  `X:\DOS\MDOS` (BOXFILES), BOXSHELL nimmt es von dort (COMSPEC) und
  wechselt beim Start aufs Startlaufwerk – danach braucht die Box das
  Abbild nicht mehr, und `BOX_DRIVES` meldet A:/B: mit (nur „Laufwerk da“
  über vol[].used/present/floppy_lazy, kein Medienzugriff): die Disketten
  von AT-DOS sind in der Box A:/B: (`a:prog` aus CMD geht). PATH der Box
  `X:\DOS\MDOS;X:\DOS` (build_env ersetzt PATH=, Laufwerksbuchstaben über
  die Tabelle `drvpos`), interaktiv `/K X:\AUTOEXEC.BAT` nur, wenn es sie
  gibt (4300h), Meldung von BOXSHELL; freedos/AUTOEXEC.BAT entfällt. MEM:
  `v86_pages` (vp_alloc/vp_free in v86.c), `fapi_meminfo.box_kb` ab CX ≥
  22 (`MEMINFO_V60` = 18 für total/free_kb32), Zeile „DOS-Boxen“.
  Strg+Alt+Ende (auch grau, E0-Zweig in kbd.c) bei einer Box im Vorder-
  grund -> kbd_break_req -> do_break beendet sie (in QEMU mit `jmp $`
  geprüft). Erstes Codesegment 63,3 KB.
  Phase 4, erster Schritt erledigt: XMS/HMA/UMB (in QEMU mit einem
  Testprogramm geprüft: Erkennung, Version 3.00, Anlegen/Kopieren hin und
  zurück/Sperren -> 110000h/Freigeben, DOS in der HMA (3306h DH Bit 4),
  48 KB mehr konventionell, UMB-Block bei CF01h, Speicher kommt beim Ende
  der Box ganz zurück). v86.c: INT 2Fh 4300h/4310h fängt `do_int` ab
  (FreeDOS reicht 43h nicht an den alten Vektor weiter!), Einsprung
  F000:0500 „ARPL E1h; RETF“ -> `xms()` ohne FLAGS-Schreiben (Fernaufruf,
  kein INT-Rahmen). A20 je Box = PTE 100h–10Fh: eigene Seiten (`hma_pg`,
  bei Bedarf) oder Spiegel von 0–FFFF, danach `tlb()` (CR3 neu). EMBs im
  Adressraum der Box ab Seite 110h (eine Seitentabelle, `XMS_KB` 2048 je
  Box, Lücken über `emb_gap`, 16 Handles), Seiten mit `PTE_OWN` (Bit 9)
  -> v86_destroy gibt sie frei; Move über VWIN + RWIN(t) mit linearer
  Basis (`lwin`). UMB: `umb_scan` einmal (55AA-ROMs ab C0000 in 2-KB-
  Schritten, sonst Seite einheitlich 00/FF), 10h vergibt eigene Seiten,
  11h stellt den ROM-Eintrag 1:1 wieder her. CONFIG.SYS: `DOS=` setzt
  `dos_high`/`dos_umb` (ohne = LOW,NOUMB wie MS-DOS; ausgeliefert mit
  HIGH,UMB), `RMSIZE=` -> `box_kb`. Box-CONFIG.SYS hat fest
  `DOS=HIGH,UMB` und `DEVICE=A:\ATBOX.SYS` (apps/atbox.asm, tut nichts –
  FreeDOS ruft umb_init nur nach einer DEVICE=-Zeile!). Offen: XMS-Grenze
  einstellbar erledigt: `\DOS\MDOS\DOSBOX.INI` (Entscheidung des
  Nutzers: keine Oberfläche -> Datei; beides: CONFIG.SYS für den Start
  der Box, INI je Programm). BOXSHELL liest sie vor jedem Programm
  (`get_pname` = Name aus der Befehlszeile, `ini_apply`/`ini_pass`: erst
  `[*]`, dann `[NAME.EXT]`, Schlüssel ohne Groß/klein, 4 KB per 48h),
  `XMS_MEMORY_LIMIT` -> INT E0h 16h (`xms_lim[t]` = Seiten + 1, 0 =
  Vorgabe 2048, bis 63.424 – seit Phase 4 Rest), `DOS_VERSION` -> INT 2Fh 122Fh (FreeDOS gibt
  os_setver jedem neuen PSP mit, SETVER-Tabelle geht vor), nach dem
  Programm zurück (DX = 0). In QEMU geprüft ([*] 1024, [XT.COM] 512,
  [DOSVER.COM] 6.22, anderes Programm wieder 7.10). Pro Programm nicht
  möglich, weil die Box offen bleibt: DOS=, RMSIZE (beim Start der Box).
  EMS 4.0 erledigt (in QEMU geprüft: Erkennung am Vektor F060:000A und
  über das Gerät EMMXXXX0 = ATBOX.SYS, Rahmen D000h, 128 Seiten, Version
  4.0, zwei logische Seiten im Wechsel behalten ihren Inhalt, Freigabe;
  Speicher nach dem Ende der Box zurück): INT 67h -> F060:0020 „ARPL 67h;
  IRET“, `vec_def(67h)` kennt das, also ein Trap je Aufruf. Rahmen:
  `ems_pick_frame` nach umb_scan (erste 16 freie Seiten ab C8, auf 4
  Seiten ausgerichtet), `umb_run` lässt ihn aus. Logische Seite = 4
  zusammenhängende Seiten (`mem_alloc(4)`, in v86_pages gezählt),
  Einblenden über die PTEs (`ems_show`, leer = Ersatzseite A0), Verwaltung
  je Box in einer Seite (`ems_tab`: Erstseiten, Besitzer, Namen,
  gesicherte Zuordnung), Handles/Zählung/Zuordnung in DGROUP. Funktionen
  40–51h, 53h, 54h (nur 02), 58h, 59h (01), 5Ah. INI `EMS_MEMORY_LIMIT`
  -> INT E0h 17h (`ems_lim`). 57h (kopieren/tauschen, AL 0/1) über
  `x57_win`: konventionell -> VWIN/RWIN mit linearer Basis, EMS -> SCRATCH/
  SCRATCH2 auf die physischen Seiten (Ziel zuerst holen – die Tabellen-
  suche benutzt SCRATCH), Stücke bis zur 16-KB-Grenze, Tauschen über
  512 Byte in KDATA; geprüft mit 20.000 Byte über die Seitengrenze, EMS
  -> EMS und zurück. 55h/56h (Phase 4, Rest; in QEMU mit E56.COM
  geprüft, direkt und über einen eigenen INT-67h-Haken): `ems_maplist`
  (aus 50h herausgelöst), `ems_jmpcall` – INT 67h kommt auf zwei Wegen:
  aus do_int (Vektor unverändert: kein Rahmen, CS:IP = Rücksprung) oder
  über den Stummel F060:0020 (IRET-Rahmen bei SP, FLAGS schreibt der
  Aufrufer danach bei SP+4 – deshalb für 56h den Rahmen nach unten
  umbauen: Ziel, FLAGS, EMS_RET, Aufrufer). 56h merkt die alte Liste
  (`ems_cs`, 3 tief), das RETF des Ziels landet bei F000:0560 „ARPL
  E6h; RETF“ -> `ems_ret` blendet sie ein. 5602h: BX = 8.
  `EMS_FRAME_LOCATION=NONE` (CONFIG.SYS, `ems_none` in kernel.c):
  `ems_pick_frame` wählt keinen Rahmen, INT 67h meldet 80h, die 64 KB
  bleiben UMB (in QEMU: größter freier UMB 68 statt 4 KB). Behoben
  (vom Nutzer gemeldet, 22.11.2026: nach DOOM fehlte in MSD/MEM der
  Seitenrahmen, erst ein Neustart half): die DPMI-Ausnahme-Stummel
  (`DP_EXC`) lagen bei F000:0600–067F und überschrieben beim ersten
  DPMI-Programm „EMMXXXX0“ bei F060:000A und den INT-67h-Stummel
  F060:0020 – INT 67h ging weiter (Abkürzung im Monitor), die Kennung
  nicht. Jetzt DP_EXC 0580h (frei bis 05FFh). Dazu: eine geparkte Box
  wird nur wiederverwendet, wenn der Rahmenwunsch (ini_noframe) gleich
  ist (`box_same`), ems_nf vor v86_create; DMESG „EMS-Rahmen D000h“
  bzw. die freien Bereiche. DPMI 0600h–
  0603h/0702h/0703h (Sperren, Auslagern) gab es schon ohne Wirkung.
  DPMI Stufe 1 erledigt (in QEMU mit eigenem Testprogramm DP/DP32
  geprüft: Moduswechsel 16/32 Bit, INT 10h an den Real Mode, 0300h mit
  INT 21h, 0400h, 0501h + Deskriptor schreiben/lesen, 0205h + INT 60h im
  PM nachgebildet, Ende mit 4Ch aus dem PM, ERRORLEVEL; Speicher nach drei
  Läufen gleich). Aufbau (v86.c, Abschnitt DPMI): 1687h in `do_int`,
  Einsprung F000:0510 „ARPL E2h; RETF“ -> `dp_switch` (LDT-Seite, GDT-
  Eintrag LDT_IDX(t) umgebogen – Basis KALIAS + physisch – und `lldt`,
  Selektoren CS/DS/SS/PSP/Umgebung/Stummel, Standard-PM-Vektoren =
  Stummel „HLT; n; IRET(D)“ bei F000:0C00+4n). start.asm: V86-Weg Rück-
  gabe 2 = Segmente aus den V86-Feldern laden, IRETD mit 5 Doppelworten;
  `.pm` mit CS-RPL 3 -> `dpmi_trap` (FS/GS gesichert, unter dem Rahmen),
  Rückgabe 2 = nach V86 (die vier Segmentfelder liegen über SS – dafür
  `esp0` der Boxen 16 Byte tiefer, load_img). INT n aus Ring 3 = #GP mit
  Fehlercode n*8+2 (IDT-Tore DPL 0, über 48 jenseits der Grenze). Real
  Mode: `ctx_push` (Zustandsseite, bis 6 Ebenen) + `rm_go` (Stapel im
  Host-Bereich des Programms, 1 KB, Rücksprung F000:0520 „ARPL E3h“) ->
  `dp_back`. Speicher 0501h ab Seite 400h (4 MB) bis 1 GB, eigene
  Seitentabellen mit PTE_OWN im Seitenverzeichnis, v86_destroy gibt sie
  frei. Stufe 2 teilweise (Test mit DOOM 1.2 Shareware, DOS/4G
  eingebunden, aus archive.org „Doom_Knee_Deep_in_the_Dead_Shareware“ –
  nur zum Testen, nicht im Repository; DOOM läuft bis „ST_Init“, also
  durch die ganze Initialisierung mit 8 MB DPMI-Speicher): 0306h Raw
  Switch (PM -> RM: HLT bei Stummel:0530, RM -> PM: F000:0534 „ARPL
  E4h“, Register wie in der Spezifikation), 0202h/0203h Ausnahmen
  (Tabelle in der Zustandsseite bei 1536, Standard = HLT bei Stummel:
  0600+4n -> Box beenden, `dp_exc` legt den DPMI-0.9-Rahmen auf den
  Host-Stapel – eine Seite DPMI-Speicher, `dp_exstack` –, Rücksprung per
  RETF nach Stummel:0540 -> `dp_exret`), 0303h/0304h Callbacks (16, bei
  1728, Einsprung F000:0700+4k „ARPL E5h“ -> `dp_cbcall`: Register in die
  Struktur, DS:(E)SI = RM-Stapel über `dp_cbss`, IRET-Rahmen nach
  Stummel:0548 -> `dp_cbret` lädt den Real Mode aus ES:(E)DI), 0702h/
  0703h ohne Wirkung, Präfixe (66h …) vor IN/OUT/CLI/STI im PM.
  Sicherheit: das Seitenverzeichnis der Box bekommt die Einträge ab 512
  (Kernel-Alias) ohne U-Bit – DOS/4G legt flache 4-GB-Selektoren an,
  Ring 3 käme sonst an den Kernel. Lehre: DOS/4G ruft 0202h in einer
  Schleife über alle 32 Ausnahmen und lädt AX nicht neu – ein fehlender
  Dienst (AX = 8001h) brachte die ganze Kette durcheinander. Fehlersuche:
  Meldungen in einem Puffer sammeln und in `v86_replay` ausgeben (im
  Vollbild geht vio_kputs verloren). Nächste Schritte: virtuelle VGA
  (Vordergrund direkt auf der Hardware: Ports 3C0h–3DFh über die
  I/O-Bitmap, A0000–BFFFF physisch, Moduswechsel über das echte
  Video-BIOS, Hintergrund einfrieren + sichern), virtueller PIT (DOOM
  stellt 140 Hz ein), IRQ 0/1 an PM-Handler (auch während Real Mode),
  Takt im PM weiterzählen (46Ch steht im PM),
  mehr als 2,9 MB XMS (erledigt, s. u.),
  Lock für DPMI, EMS, DPMI. Weitere Hebel: Kosten je
  Trap senken (`kf_box_ctl(BOX_TASK)` je Trap, `vwin` vor jedem Byte,
  Präfix-Schleife). QEMU mit `-icount` bildet die teuren 386-Ausnahmen
  nicht nach – Zählen ist der bessere Maßstab. Offen: Programme auf A:/B:.
  Virtuelle VGA, Stufe 1 erledigt (in QEMU geprüft: Modus 13h mit Bild,
  CGA-Modus 4, `start g` in eigener Sitzung, Alt+Esc hin und zurück –
  Bild, Palette und Tasten kommen wieder, Textsitzung mit Zeichensatz
  heil): v86.c `vga_want` vor dem Dienst INT 10h (auch über einen
  umgebogenen Vektor, ARPL-Weg): Grafikmodus (00h nicht 0–3/7, 4F02h) ->
  `vga_enter`: `vio_setgfx(s, t, RAWGFX)` (vgagfx.c, 0x80; Puffer 4×64 KB
  + Register), PTE A0–BF physisch (Ersatzseite in `vga_spare`), IVT 1Fh/
  43h/6Dh aus der echten IVT, Ports 3B0h–3DFh frei (`tss[t].iob`, jedes
  TSS hat jetzt eine I/O-Bitmap für 0–3DFh, Vorgabe alles gesperrt; `tss`
  nicht mehr static), dann ins echte INT 10h (Vektor aus physisch 40h).
  Solange roh, geht jedes INT 10h ans BIOS, ein Textmodus -> `vga_leave`
  und Nachbildung. Rohmodus in vgagfx.c: `raw_out` (Register wie die
  61-Byte-Tabellen, DAC, Ebenen über `raw_flat`), `raw_in`, gfx_plane = 1
  heißt frisch (nichts zurückladen). `vga_freeze` in inject, v86_tick
  (irq0 ruft es jetzt auch für DPMI-Ring-3) und dpmi_trap: im Hintergrund
  schlafen, bis die Sitzung vorn ist und hw_gfx == RAWGFX. v86_poll
  übergeht rohe Boxen, park/destroy rufen vga_leave (vor dem Freigeben –
  A0 würde sonst als Box-Seite freigegeben). Lehre: das SeaVGABIOS von
  QEMU schreibt nach E856Ch (SeaBIOS-Daten im Schattenbereich) -> #PF;
  `rom_cow` gibt jeder Box beim Schreiben auf eine ROM-Seite (C0–FF außer
  F0) eine eigene Kopie (PTE_OWN). Erstes Codesegment 65.202 Byte – voll!
  Virtueller PIT erledigt (Anlass: Digger lief „suboptimal“; in QEMU
  geprüft: 1000 Hz eingestellt, 3000 eigene INT 8 in ~3 s; Lautsprecher
  440 Hz im WAV-Mitschnitt mit `-machine pcspk-audiodev=`): v86.c
  `pit_elapsed` misst echte Zeit (Kerneltakt + gelatchter echter Zähler
  von Kanal 0, Teiler 11932), `pit_run` zählt `pit_acc` gegen den Teiler
  des Programms (`pit_rl`, 0 = 65536) -> `vt_pend` (bis 32) und setzt den
  Zähler `pit_cnt`; Lesen 40h mit Latch und lo/hi-Folge, Schreiben 43h/
  40h stellt den Teiler. `account`: mit eigenem INT 8 oder Teiler die
  Rate des Programms, sonst wie bisher 18,2 Hz für 46Ch. Kanal 2 (43h mit
  Kanal 2, 42h) und 61h Bits 0–1 (`spk`) nur im Vordergrund an die
  Hardware (`box_fg`), hinten/eingefroren/Ende/Parken stumm. Park setzt
  den Teiler zurück.
  IRQ 0/1 an PM-Handler erledigt – DOOM 1.2 (DOS/4GW) läuft in QEMU
  (Demo, Menü, Spiel; hing vorher in DMX_Init): `dp_hwint` aus v86_tick
  (irq0, Ring-3-PM-Rahmen) und nach jedem PM-Trap, `pm_hooked(t, n)`
  (0205h-Vektor nicht der Stummel) -> `dp_push` legt den IRET-Rahmen auf
  den Stapel des Programms. Lehren: (1) nachgeholte Takte direkt
  hintereinander -> DOS/4GW „transfer stack overflow on interrupt 08h“
  -> Takt höchstens einmal je irq0 (`from_tick`), vt_pend bis 2 (über
  100 Hz also gedeckelt – DOOM will 140); (2) das IRET des Handlers
  trappt im PM nicht – ein beim Zustellen gelöschtes virtuelles IF blieb
  bis zum nächsten STI aus (Tasten kamen Sekunden zu spät); jetzt bleibt
  IF an, Schachteln verhindert visr bis zum EOI; (3) Port 60h liefert bei
  PM-Handler für 9 nur vcur (nicht aus dem Ring nehmen). „Y“ in der Beenden-Abfrage wirkte doch (danach
  der Neustart, s. u.); echter Takt über 100 Hz (PIT des Kernels hochstellen).
  Schneller echter Takt (Anlass: Digger fror beim Highscore ein, wartet
  dort auf viele schnelle Takte; DOOM will 140 Hz): `kpit_set` stellt
  den echten PIT-Kanal 0 auf den Teiler der Box im Vordergrund (höchstens
  1 kHz, `KPIT_MIN`), irq0 (start.asm) zählt den Kerneltakt dann nur je
  11932 Schritte (`kpit_div`/`kpit_acc`), preempt/v86_tick laufen bei
  jedem Interrupt; `pit_elapsed` rechnet mit Takt + kpit_acc + (Teiler -
  Zähler). Zurück auf 100 Hz: Box hinten (inject, v86_poll prüft je
  Durchlauf), eingefroren, Ende, Parken. In QEMU geprüft: 1000 Hz -> 3000
  Takte in ~3 s (vorher gedeckelt 30 s), Uhr läuft richtig, DOOM läuft.
  Tasten in Spielen (vom Nutzer: Leertaste/Strg in DOOM wirkungslos):
  Protokoll zeigte Drücken und Loslassen innerhalb eines Spieltakts ->
  DOOM sieht die Taste nie. `key_ready`: Loslassen-Code frühestens 3
  Takte nach dem vorigen Code, IRQ 1 nicht, solange IRQ 0 bedient wird
  (wie der PIC; sonst löschte das EOI des Tastatur-Handlers das Takt-Bit).
  DOOM startete nach dem Beenden endlos neu (vom Nutzer gemeldet; Beenden
  auf deutscher Tastatur mit Z, DOOM liest die Tastenposition): die im
  Spiel gedrückten Tasten landen auch im Tastaturpuffer des Kernels, CMD
  las danach Pfeil hoch (letzter Befehl) + Enter. `v86_park`/`v86_destroy`
  leeren den Puffer (`kf_kbd_flush`), wenn die Box vorn war.
  Dasselbe in einer Box mit FreeCOM (vom Nutzer gemeldet: `COMMAND`,
  dann DOOM -> nach dem Beenden endlos neu; nach START COMMAND + DOOM
  stand ein `z` vor dem nächsten Befehl): die Box parkt dort nicht.
  inject merkt in `k9_def` Bit 1, dass ein Programm INT 9 hatte (Real
  Mode oder DPMI); gibt es ihn zurück, leert es im Vordergrund den
  Puffer. In QEMU geprüft (START COMMAND, DOOM 1.9 mit Pfeil hoch/Enter
  im Spiel, Beenden, `ver` kommt sauber an).
  Gebundenes EDIT in derselben Box zeigte danach nur `_` (vom Nutzer
  gemeldet, nachgestellt): DOOM schaltet über das echte Video-BIOS auf
  13h, das 44Ah = 40 Spalten schreibt; die Nachbildung von INT 10h 00h
  (Textmodus) setzte nur 449h – der Stub (VioShowBuf nur bei 80 Spalten)
  zeigte nichts. Jetzt setzt sie auch 44Ah/44Ch/484h.
  Digger (Remastered, DOS, von digger.org – in QEMU nachgestellt) fror am
  Highscore ein: es wartet in einer Schleife, die den PIT latcht/liest und
  INT 16h 11h/INT 21h 0Bh ruft; dabei trappt die Box so oft, dass irq0
  fast immer im Kernel landet – und der Takt kam nur aus irq0 heraus.
  Jetzt `t8_ok`: aus irq0 immer, sonst höchstens ein INT 8 je Kerneltakt
  (`t8_last`). HLT (`hlt_wait`): schläft nur, wenn kein Interrupt ansteht,
  und erlaubt danach den Takt. Spezifisches EOI (60h+n) am virtuellen PIC.
  Danach läuft Digger bis ins Spiel, DOOM weiter. Offen: PC-Lautsprecher
  bei Digger im QEMU-Mitschnitt stumm (Nutzer hört Knacksen).
  Verwaiste Haken (Nutzer: Digger endet unter MS-DOS mit Strg+C unsauber,
  Ton läuft weiter): die Box bleibt offen, ein abgebrochenes Spiel ließe
  INT 8/9 in freigegebenen Speicher zeigen. INT E0h 00h (Programmstart)
  merkt die Vektoren 08/09/0B–0F/1C/70–77 (`hwvec`, `ivt_save`), INT E0h
  15h stellt sie vor dem Parken zurück und setzt den virtuellen PIC/Takt/
  Tastenring zurück. In QEMU geprüft: Digger mit F10 (Titel, dann Ende)
  beendet, danach PT (eigener INT 8, 1000 Hz) in derselben Box richtig.
  Digger lief auf dem P3B-F zu langsam (Nutzer): die Leerlauf-Erkennung
  (16 leere INT-16h-Abfragen -> 1 Takt schlafen) traf Diggers Warte-
  schleife; sie gilt nicht mehr, sobald das Programm den PIT selbst
  umstellt (`pit_rl`), wie IDLE_SENSITIVITY 100 bei OS/2.
  Digger-Ton/-Spiel etwas zu schnell gegenüber MS-DOS (Nutzer, P3B-F):
  der Kernel-PIT lief in Modus 3 (36h, Rechteck – der Zähler läuft je
  halber Periode durch, in Zweierschritten), `pit_elapsed` nimmt einen
  linearen Zähler an -> Zeit innerhalb eines Takts doppelt geschätzt.
  Jetzt Modus 2 (34h) in pic_pit_init und kpit_set. Geprüft: PT 1000 Hz
  ~3 s, Digger und DOOM laufen.
  Digger bei viel Action langsamer (Nutzer, P3B-F): jeder Ton-Befehl an
  42h/61h war ein Trap. `spk_ports`: nach dem ersten Zugriff im Vorder-
  grund gibt die I/O-Bitmap 42h und 61h direkt frei (43h bleibt gefangen,
  Kanal 0 gehört dem Kernel); hinten (inject, v86_poll, vga_freeze),
  Parken, Ende: wieder gesperrt und Lautsprecher aus.
  Digger-Knacksen untersucht (Phase 4, Rest; QEMUs PC-Lautsprecher gibt
  Diggers Technik nicht wieder – stumm, nur in 86Box hörbar): Digger
  stellt Kanal 2 per B6h auf Modus 3 und schreibt ständig Teiler 0028h
  (29,8 kHz Träger) nach 42h, misst Zeit über Latch (43h = 04h) + zwei
  Lesezugriffe auf 40h und stellt den Teiler von Kanal 0 laufend um –
  direkt über 40h, ohne Befehl an 43h. Versuch „40h/43h frei“ wie OS/2
  HW_TIMER: Uhr des Kernels lief 40 % vor (Hardware schneller, der Kernel
  sah die Teiler nicht) -> verworfen. Jetzt DOSBOX.INI `HW_TIMER=ON`
  (BOXSHELL hk Bit 5, `HK_HWT`, Vorgabe aus): Ports bleiben gefangen,
  aber `kpit_check` setzt `kpit_slow` – der echte Kanal 0 läuft vorn mit
  dem Teiler der Box auch unter 100 Hz, jeder INT 8 kommt von einem
  echten irq0 statt aus dem 100-Hz-Raster. start.asm irq0 zählt dafür je
  Interrupt so viele Kerneltakte, wie 11932er-Schritte voll sind
  (`kpend`, Überlauf über 65536 = 5 × 11932 + 5876). In QEMU geprüft:
  Uhr richtig mit Digger (50 s Uptime in 50 s), SLOW.COM (4000h), DOOM
  (140 Hz) läuft mit Ton. Ob es das Knacksen behebt, nur in 86Box
  prüfbar. Vermutung zum Haken am Anfang bei DOOM + PLAY: DOOM lädt beim
  Start die WAD über den Redirector mit Kernelsperre – PLAY wartet dann
  bei FAPI-Aufrufen mit Sperre (Phase 6: Sperren je Gerät).
  Absturz einer Box sichtbar machen (Anlass: Digger stürzt beim Nutzer
  in 86Box ohne Meldung ab, in QEMU und Bochs nicht nachstellbar): die
  Meldung von `fault()` ging mit dem Vollbild der Box verloren. Jetzt
  merkt fault() sie in `box_fmsg` (kernel.c, `scat`), `v86_replay` gibt
  sie nach dem Text der Box in der Sitzung des Aufrufers aus („DOS-Box
  abgebrochen: #GP … bei CS:IP (Fehlercode …)“). Nur beim Start aus CMD
  (mit START hat die Box keinen Aufrufer in derselben Sitzung).
  Dazu eine Spur (v86.c `trace`/`trace_out`): die letzten 8 Fallen der
  Box (Ausnahme bzw. 80h + zugestellter Interrupt, CS:IP/AX) und die
  Vektoren 08h/09h/1Ch im Moment des Abbruchs, unter der Meldung.
  Anlass: COMMAND und DIGGER brechen beim Nutzer auf dem P2 mit #UD bei
  0000:000B bzw. 0000:0024 ab (HALLO und DOOM laufen) – in QEMU (bis
  1 GB, Pentium II, D: mit 1,8 GB FAT16) und Bochs nicht nachstellbar.
  Ursache (mit der Spur gefunden, danach in QEMU mit `sendkey ret 100`
  nachgestellt): Digger biegt INT 9 um und speichert den alten Vektor
  erst nach `STI; POP DS`. Der Monitor stellte beim emulierten STI eine
  wartende Taste (Loslassen von Enter, `key_ready` verzögert es 3 Takte)
  sofort zu -> Diggers Handler sprang über den leeren Zeiger nach
  0000:0000. Jetzt STI-Schatten wie die CPU (`sti_sh`): schaltet STI IF
  ein und wartet ein Interrupt, läuft der nächste Befehl im Einzelschritt
  (TF, `sti_step`), dessen #DB stellt ihn zu (jede andere Falle löscht TF
  vorher, damit PUSHF es nicht sieht). Erster Versuch „bis zur nächsten
  Falle“ verzerrte Diggers Ton: in seiner Schleife „CLI; Zähler lesen;
  STI“ ist die nächste Falle wieder ein CLI. Das allein reicht für Digger
  nicht (die Taste käme nach `POP DS`, wie auf echter Hardware zu früh):
  der eigentliche Fehler war, dass Tastencodes im Ring liegen blieben,
  solange INT 9 auf dem Stummel stand (dort hätte sie das BIOS längst
  verarbeitet; INT 16h holt seine Tasten aus dem Kernel). Jetzt verwirft
  inject den Ring, sobald INT 9 umgebogen wird (`k9_def`, nicht bei
  PM-Handler). Geprüft: Digger mit gehaltenem Enter (100/300/600 ms),
  BOXTEST (INT 9 + Port 60h), DOOM 1.2 Timedemo, COMMAND /C VER.
  Digger-Ton „unter DOS klarer“ (Nutzer, P2; mit und ohne HW_TIMER
  gleich): Digger schaltet den Lautsprecher in seinem INT 8 um (61h Bit 1,
  Ton = halbe Taktrate; Musik mit Teilern 0D59h–1FBFh = 150–350 Hz). Die
  Takte kamen aus der gemessenen Zeit (`pit_elapsed`) – ein gerade
  fälliger Takt oft erst mit der nächsten Falle, also mit Zittern. Jetzt
  `pit_run`: läuft der echte Kanal 0 mit dem Teiler der Box (kpit_div ==
  Teiler, Box vorn), ist jeder echte irq0 genau ein INT 8 (`pit_n0`
  gegen `irq0_n`), und 40h liefert den echten Zähler (`pit_lastc`). Test
  JT.COM (Zähler im eigenen INT 8 bei 349 Hz): vorher über alle Phasen
  verteilt, jetzt fast immer kurz nach dem Nachladen. Digger, Uhr (Uptime
  gleich), DOOM 1.2 Timedemo geprüft; hörbar nur in 86Box.
  Danach (Build 355) „immer noch leicht verzerrt“: Digger misst die Zeit
  in einer Schleife „CLI; Latch; IN 40h; IN 40h; STI“ – vier Fallen mit
  virtuellem IF aus, ein Takt in diesem Fenster kam erst nach dem STI.
  Jetzt VME (CR4 Bit 0, Pentium+, CPUID 1 EDX Bit 1 wie PVI) für Boxen
  ohne DPMI: CLI/STI/PUSHF/POPF/IRET (16 Bit) laufen ohne Falle auf
  EFLAGS.VIF, INT n fängt weiter der Monitor (Umleitungs-Bitmap `irb[32]`
  im TSS vor der I/O-Bitmap, ganz 1). `vme_in` (Eintritt v86_exc/
  v86_tick, nur wenn `vme_on[t]`) holt VIF nach vfl, `vme_out` (Ausgang
  rc 0 und v86_tick) legt vfl nach VIF, VIP bei wartendem Interrupt
  (dann trappt das STI/POPF/IRET, das IF einschaltet). Andere Ausgänge
  (PM, DPMI) lassen VME aus (vme_in löscht das Bit in `pvi_t`, der
  nächste pvi_cr4 stellt CR4). `pvi_t`/`pvi_cur` sind jetzt Bitmasken
  (1 VME, 2 PVI), pvi_sw `and cl,0FCh`. Mit TF (STI-Einzelschritt) kein
  VME. INI `PVI=OFF` schaltet beides ab. QEMU-TCG kennt VME nicht (dort
  unverändert, Digger/BOXTEST/COMMAND geprüft); in Bochs (p2_klamath)
  geprüft: VME aktiv (Zähler über Port E9h), Digger-Titel läuft, DOOM 1.9
  Timedemo durch.
  Phase 5, Schritt 1 erledigt – Speicher bis knapp 4 GB über Fenster
  (in QEMU geprüft: 3 GB erkannt, DOOM 1.2 Timedemo mit Box-/DPMI-
  Speicher über 2 GB, XCOPY über den Cache über 2 GB + CHKDSK +
  SHUTDOWN, fsck sauber, Inhalte gleich; isapc 4 MB, 512 MB; -m 3584
  liefert unter i440fx 3 GB, der Rest liegt über 4 GB = ohne PAE nicht
  erreichbar): mem.h `MEM_MAX_PG` 0xFFFFF, `MEM_LOW_PG` 0x7FC00 (2 GB -
  4 MB). Der Alias spiegelt nur noch darunter (paging.c: höchstens 511
  Seitentabellen); PDE 1023 (linear FFC00000h, kopieren die Boxen mit)
  zeigt auf `win_pt` mit vier Plätzen zu 32 Seiten: SCRATCH, SCRATCH2,
  Cache-Fenster (`win_csel` = bc_wsel), Rest. `pg_win(sel, base,
  limit)` legt den Platz auf die 64-KB-Gegend um (nur wenn sie sich
  ändert, dann CR3 neu laden – kein INVLPG, 386) und liefert die Basis
  für set_desc; kernel.c `swin` nimmt es für scratch_map/scratch2_map/
  bc_win, sobald base + limit über MEM_LOW_PG liegt. mem.c: `mem_alloc`
  nur unter MEM_LOW_PG (Segmente/Deskriptoren über den Alias),
  `mem_alloc_hi` zuerst darüber (`hint_hi`, erst nach paging_init:
  `mem_hi_ok`) – nur für Speicher, den der Kernel ausschließlich über
  diese Fenster oder Seitentabellen einer Box anfasst: Box-Seiten
  (`vp_alloc_hi`/`own_page_hi`: konventionell, HMA, UMB, EMB, DPMI,
  ROM-Kopien), EMS-Seiten, Platten-Cache. Seitentabellen, Verzeichnisse,
  DPMI-LDT/Zustandsseiten, OPL-Kopie bleiben unten. Bitmap bis 128 KB
  über zwei Selektoren (KSEG_IDX(0)/(1), kseg_alloc überspringt belegte).
  Regel: was ohne Kernelsperre über SCRATCH geht (vio, v86_poll), bildet
  nur Speicher unter MEM_LOW_PG ab – win_restore stellt nur Deskriptoren
  zurück, nicht die Seiten eines Platzes. Dabei gefunden: DPMI 0500h
  meldete 3 GB frei, in Byte über 2^31 – DOS/4GW las das als negativ
  („DOS/16M error [6] not enough memory“); jetzt gekappt auf den DPMI-
  Bereich der Box (64 MB–1 GB). Erstes Codesegment 65.421 Byte.
  Phase 5, Schritt 2 begonnen – VESA mit linearem Bildspeicher, zuerst
  in den Boxen (in QEMU geprüft: `\DEMO\VBETEST.COM` (apps/vbetest.asm), DPMI-Programm, 4F02h 4101h
  im Real Mode, 0800h auf PhysBasePtr FD000000h, Deskriptor 0000h/0007h/
  0008h, 640×480×256 Streifen, zurück auf 03h; dazu START VBETEST, Alt+
  Esc zu CMD + VER, zurück -> Bild wieder da): v86.c DPMI 0800h/0801h,
  `dp_phys[NTASK][NDPP=4]` (lpg/npg/ppg), Lücke über `dmem_gap` (beachtet
  jetzt auch dp_phys), PTEs ohne PTE_OWN (v86_destroy gibt nichts frei),
  gleiche Anfrage -> gleiche Adresse; nur Seiten ab `mem_top_pg()` (nie
  RAM), `dphys_unmap` in 0801h und dpmi_end. `vga_ports` gibt im
  Rohbetrieb zusätzlich 1CEh/1CFh frei (VBE-Register der Bochs-/QEMU-/
  Proxmox-Standard-VGA). Offen: SVGA-Zustand beim Sitzungswechsel auf
  echten Karten (raw_out sichert nur die Standardregister; S3 hat eigene
  CRTC-Register) – nur in 86Box prüfbar; VESA für FAPI-Programme (Moduswechsel
  braucht das Video-BIOS, also einen V86-Aufruf aus dem Kernel). DGROUP
  jetzt 65.002 Byte – fast voll.
  VESA für FAPI-Programme erledigt (Wunsch des Nutzers, auch als Grund-
  lage für eine spätere GUI; in QEMU geprüft: VESA listet die Modi bis
  3840×2160, VDEMO 640×400×8 mit Regenbogenpalette, START VDEMO + Alt+Esc
  weg/zurück -> Bild wieder da, Esc -> Text; danach GRAFIK 13h und
  VBETEST in der Box unverändert). Vom Nutzer in Proxmox (4-GB-VM)
  bestätigt: MEM 3.145.204 KB. Aufbau: start.asm `rm_int10` (KTEXT2,
  fern): Video-BIOS wie OS/2 1.x per Real Mode – PIC ganz maskiert, CR3
  des Kernels (`rm_kcr3`, 1:1 im ersten MB), VWIN und KCODE2 kurz mit
  roher Basis (ohne KALIAS), Paging+PE aus, Real Mode bei `rm_cs16`
  (= KCODE2_LIN >> 4), IVT-IDTR, Register aus physisch 6F00h, Stapel
  darunter, Puffer ab 7000h (VbeInfoBlock, ModeInfo bei 7200h), INT 10h;
  zurück über rohe GDTR (bei 6FD0h abgelegt), PE, Paging, Alias-GDTR,
  Deskriptoren zurück, IDTR, CR3, PIC. `kernel/vesa.c` (KTEXT2):
  `rm_call`, `vbe_info` („VBE2“), `vbe_mode` (Attribute 99h: da, Farbe,
  Grafik, LFB; Modell 4/6; 8/15/16/24/32 Bit; Pitch aus LinBytesPerScan-
  Line), `vesa_bios(mode)` (3 = Text), FAPI 53h `vesa_fapi` (VESA_MODE,
  VESA_SET, Bild höchstens 880 Seiten = 3,4 MB; seit AHCI 16 Seiten weniger). paging.c `pg_lfb`:
  Bildspeicher in die Fenster-Seitentabelle ab Platz 128 (PTE mit U, PDE
  1023 jetzt mit U – die Fensterplätze haben kein U, die Boxen kopieren
  die PDE ohne U). vgagfx.c: Sitzungsart `VESAGFX` (0x81), `ses[].vmode/
  vpg`, Puffer vpg Seiten + Palette (`GFX_UNITS_S`), `vesa_copy` Bank
  für Bank über SCRATCH/SCRATCH2 (Bildspeicher über vesa_lin), gfx_in
  stellt per BIOS ein, `vesa_hw`: vor jedem anderen Modus erst BIOS 03h
  (SVGA-Register kennt der Kernel nicht), `vio_setvesa`, VioSetPlane =
  Bank (`vesa_limit` für den letzten Abschnitt). Grund für das Bank-Fenster: die LDT hat nur 16 Einträge je Task,
  eine Selektorkette über 1–3 MB passte nicht. Vom Nutzer in 86Box
  bestätigt: S3 (P3B-F) – VESA listet viele Modi, VDEMO zeigt den
  Farbverlauf sauber; ET4000 (486) meldet wie erwartet „keine VESA-Karte
  mit linearem Bildspeicher“ (VBE ohne LFB). Sitzungswechsel auf der
  S3 ebenfalls bestätigt (START VDEMO, Wechsel zu DOOM in einer Box und
  zurück). ET4000 und Cirrus CL-GD5434 (Nutzer) haben im BIOS nur VBE
  1.2 ohne linearen Bildspeicher (TLVBE/UniVBE/Treiber-TSRs hat der
  Kernel nicht, zählt nur das BIOS) -> Fenster-Karten erledigt (in QEMU
  geprüft, indem vesa.c testweise LFB übergeht: VDEMO 8 und 32 Bit, Maus,
  Malen über Abschnittsgrenzen, Alt+Esc, Neuzeichnen; LFB danach
  unverändert): vbe_mode nimmt ohne LFB (oder VBE < 2.0) Modi mit
  Fenster A lesbar+beschreibbar, 64 KB, A000h, Granularität teilt 64,
  nicht Attribut Bit 6, ohne 24 Bit (Punkte über der Fenstergrenze);
  `vb_gmul` = 64/Granularität, `model | VESA_BANKED`. Pitch aus +50 nur
  bei VBE 3.0 mit LFB, PhysBasePtr nur ab 2.0. vio_setvesa bekommt
  `gmul` (VP_INFO + 8), gfx_in stellt ohne 4000h ein, `vesa_lin` =
  A0000h. vgagfx.c `vesa_at(b)`: linear Basis + b·64 KB, sonst
  `hwbank(b)` (4F05h über `vesa_bank` in vesa.c, Real Mode, mit
  win_save – rm_call benutzt SCRATCH; `vesa_cb` merkt die Stellung,
  BIOS-Moduswechsel = 0) und A0000h. Benutzt von vesa_copy, gfx_alias,
  vio_gfx_base, VioSetPlane vorn; gcomb_vesa wählt je Punkt den
  Abschnitt und stellt danach das Fenster des Programms zurück. Jede
  Umschaltung ist ein Ausflug in den Real Mode – auf dem 386 spürbar,
  aber nur bei VioSetPlane und Zeigerbewegung über Abschnittsgrenzen.
  VESA.EXE zeigt „linear“/„Fenster“ und die VBE-Version richtig (1.2).
  Vom Nutzer in 86Box bestätigt: Cirrus CL-GD5434 (386), `VDEMO 640 16`
  über das Fenster mit Mauszeiger, ebenso `VDEMO 640 8` (Regenbogen,
  Zeiger, gemalter Punkt); Mauszeiger fühlt sich auf dem 386 flüssig
  an (trotz Fensterumschaltung über das BIOS). Der senkrechte Strich in der Bild-
  mitte ist VDEMO selbst (zeichnet Byte für Byte, Rand bei Byte 639 =
  Punkt 319 in 16 Bit), auch in QEMU zu sehen.
  Fensterwechsel direkt in der Karte (Wunsch des Nutzers, seine Karten:
  ET4000/W32, Cirrus GD5434, S3 Trio3D/2X mit LFB): vgagfx.c `hwbank`
  fragt beim ersten Wechsel `chip_probe` (erst „Tseng“/„Cirrus“ im
  Video-BIOS C000:0000–7FFF, dann Schlüssel und ein Register, das einen
  geschriebenen Wert behalten muss, alter Wert zurück): ET4000 3CDh
  (Bits 0–3 Schreiben, 4–7 Lesen, 64 KB, nur Granularität 64 KB), W32
  („W32“ im BIOS, 3CBh behält 11h) dazu 3CBh Bit 0/4 = Bankbit 4 bis
  2 MB (so in 86Box vid_et4000w32.c, nur gelesen; der X11-Tseng-Treiber
  nutzt den linearen Speicher und sagt dazu nichts); Cirrus GR9 = Stelle
  in Granularitätsschritten wie 4F05h (Index von 3CEh/3C4h bleibt). Alles
  andere weiter über das BIOS. In QEMU mit `-vga cirrus` geprüft (Test-
  weise LFB übergangen und „cirrus“ klein gesucht – SeaVGABIOS nennt
  sich so nur in Debug-Texten): VDEMO 640×480×8, jeder Wechsel direkt,
  Bild richtig; QEMU-Standard-VGA bleibt beim BIOS. ET4000 nur in 86Box
  prüfbar.
  ET4000/W32 meldete beim Nutzer „keine VESA-Karte“: alle Tseng-BIOS
  aus 86Box (roms/video/et4000w32, VBE 1.2, nur gelesen) beschreiben
  ihre Modi mit Fenster A nur schreibbar (Attribut 05h) und Fenster B
  nur lesbar (03h), beide A000h, 64 KB – vbe_mode verlangte A lesbar
  und beschreibbar. Jetzt nimmt es auch diese Teilung (`VB_SPLIT` =
  100h in gmul, vgagfx `vp_split`): BIOS-Weg stellt mit 4F05h beide
  Fenster gleich, der ET4000-Weg setzt ohnehin beide Hälften von 3CDh,
  Cirrus-Direktweg nur ohne Teilung. In QEMU geprüft, indem vesa.c
  testweise LFB übergeht und Fenster A als geteilt behandelt: VESA
  listet die Modi, VDEMO 640 8 über vier Fenster richtig.
  Vom Nutzer in 86Box bestätigt: VESA läuft auf der ET4000/W32.
  Mauszeiger in VESA (in QEMU mit `-serial msmouse` geprüft – die PS/2-
  Maus bekommt mit `-display none` keine Bewegungen –, 8/16/24/32 Bit,
  Rand unten rechts, Alt+Esc hin und zurück, Neuzeichnen unter dem
  Zeiger): `gcomb_vesa` (vgagfx.c) wie gcomb_px, je Zeile ein
  SCRATCH2-Fenster in den Bildspeicher (vesa_lin + y·pitch über mul16),
  Hintergrund nicht in DGROUP (voll), sondern im Palettenblatt des
  Puffers (`VP_SAVE` 784, 2 × 16 × 10 Langworte über SCRATCH); dort bei
  `VP_INFO` 768 auch Breite/Höhe/Pitch/Bit, die gfx_in nach `vp_*`
  holt. Weiß/schwarz: 8 Bit Farben 15/0, sonst direkte Farbe.
  vio.c begrenzt die Maus mit `vp_xm`/`vp_ym` (Mickey = Bildpunkt).
  vio_setvesa nimmt jetzt `struct fapi_vesamode`. Erstes Codesegment
  65.477 Byte, DGROUP 65.062.
  Nutzer danach (P2): Verzerrung unverändert – zurückgestellt („löst sich
  evtl. in einem anderen Fall“). VME bleibt (weniger Fallen für alle
  Boxen). Weitere Verdächtige: die Fallen auf 43h/40h im Messfenster und
  86Boxs Nachbildung des PC-Lautsprechers (Vergleich unter MS-DOS auf
  derselben Maschine wäre der nächste Anhaltspunkt).
  Farbiger Text nach dem Ende (Nutzer: DOOMs ENDOOM unter MS-DOS rot
  hinterlegt, bei uns grau): `capture` merkt Zeichen + Attribut (cap[]
  25×80 Worte, Zeilen bis zum letzten Zeichen oder farbigen Hintergrund),
  `v86_replay` gibt sie als ANSI-Farbfolgen (`ansi_seq`, VGA-BGR ->
  ANSI-RGB, 1 = hell, 5 = Blinken) über vio_tty aus, Zeilenende mit
  ESC[0m, volle 80er-Zeilen ohne \n; bei ANSI OFF (kf_vio_ansi) nur Text.
  In QEMU geprüft (ENDOOM rot/gelb/cyan). DGROUP jetzt 61 KB.
  Musik (AdLib/OPL, Wunsch des Nutzers, Schritt 1 zum Ton für DOOM):
  `opl_ports` gibt 388h–38Bh nach dem ersten Zugriff im Vordergrund
  direkt frei (wie spk_ports), hinten/Parken/Ende gesperrt, alle Stimmen
  aus (`opl_wr` B0h–B8h beider Bänke, BDh). In QEMU (`-device adlib,
  iobase=0x380` + DEFAULT.CFG mit snd_musicdevice 2) startet DOOMs Musik
  hörbar, verstummt aber nach ~3 s – vermutlich QEMUs AdLib (meldet OPL3,
  hat 38Ah nicht); in 86Box prüfen. Konflikt mit FAPI-FM-Programmen
  (SB16.SYS/fm_load) noch nicht geregelt: die Box im Vordergrund schreibt
  direkt. Nächster Schritt: virtuelle Sound Blaster (DSP 220h, DMA 1,
  IRQ 5/7) über SB16.SYS.
  Virtuelle Sound Blaster, Stufe 1 (in QEMU mit `-device sb16` für
  SB16.SYS + DOOM-Konfiguration SB 220h/IRQ 5/DMA 1 geprüft: DOOM läuft,
  Effekte im Mitschnitt): v86.c `struct vsb sb[]` – DSP 2.01 an 226h/22Ah/
  22Ch/22Eh (Reset AAh, E1h Version, 40h Zeitkonstante -> Rate über
  `div3216`, 48h Blocklänge, 14h/91h einmal, 1Ch/90h Auto-Init, D0/D4/DA,
  D1/D3/D8 Lautsprecher, E0/E4/E8, F2 IRQ), 8237-Kanal 1 virtuell (02h/
  03h/0Ah/0Bh/0Ch/83h, andere DMA-Ports verpuffen – nie an die Hardware).
  `sb_pump` (aus inject und dp_hwint): fällige Bytes je 10 ms aus dem
  Box-Speicher (VWIN über `lwin`, 512-Byte-Stücke in `sb_buf`) über
  `kf_box_aud` -> `box_aud` (kernel.c, aud_fapi mit KDATA, ohne Sperre)
  an SB16.SYS, nur vorn und mit Lautsprecher an; Blockende -> `irqp`,
  Leitung = zuletzt per DPMI 0205h eingehängter Vektor 0Dh/0Fh (`irql`;
  DOS/4GW hängt alle PM-Vektoren ein, „0Fh eingehängt“ taugt nicht; ohne
  0205h: 7, wenn 0Fh in der IVT umgebogen ist, sonst 5), `irqp` als
  Bitmaske, RM-Handler über die IVT, PM-Handler über dp_push; Standard-
  Stummel 0Dh/0Fh löschen ihr visr-Bit. DOOM fror beim Levelstart ein:
  DMX macht im PM PUSHF/CLI/POPF – POPF trappt bei IOPL 0 nicht, das
  virtuelle IF blieb aus. Wachhund `dp_cli_t` (PM-CLI merkt die Zeit):
  nach 3 Takten mit IF aus setzt dp_hwint es wieder. Lehren: Leitung über
  die Maske an 21h erkennen geht nicht (DOS/4GW setzt sie nicht);
  Zustellung auf beiden Leitungen ließ DOOM im Demo still beenden. In
  QEMU mit IRQ 5 und 7 geprüft (Spiel läuft, Ton im Mitschnitt).
  Waffe ~2 s verzögert (Nutzer, P3B-F; PC-Lautsprecher ohne): SB16.SYS
  spielte erst los, wenn 8 KB im Puffer lagen, und hielt zwei Hälften zu
  8 KB. Neu `AUD_SMALL` (Bit 7 von `fapi_audfmt.bits`): Hälfte etwa
  1/16 s (rate/16 × Kanäle × Bytes, 512–8192, `half` im Treiber, 8237-
  Zähler und DSP-Blocklänge danach); die Box öffnet damit. Geprüft mit
  `LAT.COM` (Piepser, dann 8.000 Byte per DSP 14h, WAV mit pcspk und
  sb16 auf einem audiodev): neu folgt der SB-Ton direkt, alt kam er gar
  nicht (unter 8 KB, nie gestartet).
  Vom Nutzer auf dem ASUS P3B-F in 86Box bestätigt: DOOM funktioniert
  (Spiel, Tasten, Ton der Waffe ohne Verzögerung).
  DOOM-Ton auf dem DX4-100 langsamer als unter MS-DOS (Nutzer; P2 rund):
  in 86Box nachgemessen (PVI-486SP3C, Am486DX4-100, SB16, IDE-Platte
  mit DOOM 1.9, `doom -timedemo demo1`): FreeDOS direkt 4686 Takte,
  AT-DOS-Box 7123, mit `-nosound` 4765. Gefunden mit einem Stichproben-
  Profil (86Box lokal ergänzt: alle 100 µs CS:EIP/VM/CPL in eine Datei,
  Funktionen über `wdis build/v86.o`; die Stichprobe aus irq0 im Gast
  sieht die Fallen nicht – sie laufen mit IF = 0). (1) 15 % Leerlauf:
  SB16.SYS hatte zwei Hälften, die virtuelle SB liefert im Takt der
  Karte genau eine Hälfte voraus – jeder kleine Vorsprung ließ die Box
  in aud_write bis zum Karten-IRQ schlafen. Jetzt vier Abschnitte
  (`NSEG`, IRQ je Abschnitt, Start bei zwei vollen, `play`/`fill`),
  AUD_SMALL = 1/32 s je Abschnitt (gleiche Latenz), neu `AUD_NOWAIT`
  (40h): voll -> Rest verwerfen, kein Echtzeit-Schlaf im Kernel; die
  Box öffnet damit -> 6395. (2) Jedes CLI im PM (ohne PVI eine Falle,
  ~800/s) kopierte für den POPF-Patch 1 KB und suchte – `cli_done` merkt
  die letzten 16 untersuchten Stellen -> 5794. (3) Je Falle billiger:
  PM-Vektoren 0–15 als Bitmaske `pm_hk` (ändern sich nur über 0205h),
  pit_run liest den echten PIT im Gleichlauf nicht mehr (nur pit_now bei
  Lesen/Latch von 40h), Prüfungen billig zuerst, Basis des letzten
  Selektors gemerkt (`sbc_*`, LDT-Änderungen verwerfen), get_ticks/
  vio_fg/box_ctl(BOX_TASK) direkt (`ticks`, `fg`, `current` – `current`
  in kernel.c dafür nicht mehr static) -> 5091. Rest: ~3000 Fallen/s
  (CLI 800, STI 420, Ports 1320 – PIC 700, SB 366, DMA 258 –, gepatchte
  POPF 380), Kernelanteil 10 %. PLAY (KLANG.WAV) und S16.COM in der Box
  in QEMU mitgeschnitten: richtig, ohne Lücken.
  Zweite Runde (Profil im Interpreter-Modus von 86Box – Sampler auch in
  exec386_common, genau je Befehl; Dynarec- und Interpreter-Modus
  rechnen Takte verschieden, nur gleiche Modi vergleichen): FreeDOS
  4182, Box vorher 4504, jetzt 4452 (+6,5 %). Geändert: `dp_more` –
  nach einer Falle im PM die nächsten Befehle ansehen (MOV EDX,imm32,
  XOR/SUB EAX/EDX mit sich selbst ausführen; folgt CLI/STI, HLT oder
  IN/OUT auf einen gefangenen Port – `io_trap` –, gleich mit erledigen;
  nur 32-Bit-Code, nicht über das Seitenende lesen); lrd/lwr ein Zugriff
  passender Breite (vorher je Byte mit 32-Bit-Schiebeschleife und ES
  neu); `sbc_*` vier Einträge (CS und SS verdrängten sich). Der Rest ist
  der Weg der Falle selbst (CPU, exc_common, Fensterumlegen) – weiter
  nur mit weniger Fallen.
  BLASTER und Länderdaten (Wunsch des Nutzers; in QEMU geprüft):
  BOXSHELL hängt `BLASTER=A220 I5 D1 T3` an die Umgebung der Box, wenn
  sie keins hat (IRQ 5 oder 7 geht beides, siehe `irql`). COMMAND.COM
  zeigte Datum/Zeit im US-Format: `freedos/COUNTRY.SYS` (FreeDOS-
  Submodul country 7f83e04, GPL, mit nasm gebaut) im Startabbild, Box-
  CONFIG.SYS `COUNTRY=049,437,A:\COUNTRY.SYS` -> DATE 03.11.2026, TIME
  17:36:39,83. Fest Deutschland – AT-DOS wertet COUNTRY= selbst noch
  nicht aus.
  Virtuelle SB16 (Wunsch des Nutzers; in QEMU geprüft): DSP 4.05 (E1h),
  41h/42h Rate, Bxh/Cxh (Modus: 20h stereo, 10h mit Vorzeichen; Länge
  in Werten, Stereo zählt beide Kanäle, 16 Bit = Worte), D5/D6/D9, F3,
  Quittung 22Eh (8 Bit) / 22Fh (16 Bit), Mixer 224h/225h (80h IRQ – ein
  geschriebenes 2/4 setzt `irql` 5/7 –, 81h = 22h für DMA 1+5, 82h
  anstehende IRQ, 30h–47h gespeichert, Lautstärken ohne Wirkung).
  16 Bit über DMA 5 (C4h/C6h/D8h/8Bh, Adresse/Zähler in Worten, Seite &
  FEh); die übrigen DMA-Ports verpuffen. Format je Block: Box öffnet
  Rate/Kanäle/Bits passend (`orate/och/obits`); kann die Karte es nicht
  (SB 2.0), `conv`: 8 Bit mono aus dem linken Kanal. Vorzeichen in
  `sb_conv` an die Karte angepasst. DSP 4: Lautsprecher-Befehle wirken
  nicht (`dsp4`). BLASTER jetzt `A220 I5 D1 H5 T6`. Geprüft: eigenes
  Testprogramm 44,1 kHz 16 Bit stereo Auto-Init mit IRQ 5 (78 IRQs in 2 s
  bei 25-ms-Blöcken, 1 kHz auf beiden Kanälen im Mitschnitt), DOOM 1.2
  mit Ton. Ein DOOM-Nachbau hängt bei I_Init (siehe ganz am Ende).
  DOTT ohne Sprache (Nutzer; mit der Demo von archive.org in QEMU
  nachgestellt – nur zum Testen, nicht im Repository – mit `-device
  sb16` plus `-device adlib,iobase=0x380`, je ein `-audiodev wav`, Spur
  über Port E9h mit CS:IP je Portzugriff): DOTTs CT-VOICE-Erkennung
  scheiterte an drei Stellen. (1) OPL bei Basis+8 (228h/229h) – v86.c
  `sb_opl` spiegelt 220h–223h und 228h/229h auf 388h–38Bh (dieselbe
  Behandlung, auch die Registerkopie). (2) DSP E2h (DMA-Erkennung: Byte
  aus Argument und Zähler per DMA in den Speicher, `sb_e2`, Tabelle wie
  in DOSBox; Reset setzt Wert AAh/Zähler 0). (3) Entscheidend: nach 14h
  mit 1 Byte wartet DOTT in einer Zählschleife auf den IRQ, die SB
  meldete den Block erst beim nächsten 10-ms-Takt – Schleife abgelaufen,
  Karte verworfen. Jetzt `quick`: Einzelblock unter einem Takt ist beim
  Rücksprung aus der Falle fertig. Geprüft: Demo mit Sprache im SB-
  Mitschnitt, Musik läuft durch (vorher nach 12 s still); DOOM 1.2 mit
  Effekten und Musik.
  Vom Nutzer in 86Box bestätigt: DOTT (CD-Fassung) spricht.
  AWE32/64-Wavetable in der Box, Schritt 1 (abgestimmt: Ports durch-
  reichen -> virtueller MPU-401 -> EMU8000-Synthesizer in SB16.SYS; in
  86Box auf dem PCI/I-486SP3 mit AWE32 PnP geprüft): v86.c `emu_port`
  (620h/640h/660h/680h + 400h/800h, je 4 Ports), Box vorn -> `emu_take`
  und Zugriff direkt durch den Monitor – als Wort (`k3_inw`/`k3_outw`,
  der EMU8000 verträgt keine Bytezerlegung), 32 Bit (PM, 66h) als zwei
  Wortzugriffe; hinten FFFFh/verworfen. Die I/O-Bitmap reicht nur bis
  3DFh, also bleibt jeder Zugriff eine Falle (spürbar erst bei Spielen
  mit viel AWE-Musik). `emu_off` (bei allen Stellen von opl_ports(t, 0):
  hinten, Parken, Ende) setzt DCYSUSV aller 32 Stimmen auf 807Fh
  (Ausklingen). Test EMUT.COM (PTRX schreiben/lesen): 86Box-Protokoll
  (`-DENABLE_EMU8K_LOG=1 -DEMU8K_DEBUG_REGISTERS=1`) zeigt WRITE/READ
  1234/5678 und beim Parken 32 × DCYSUSV. Lehre: beim Test in 86Box
  darauf achten, wovon gestartet wird – eine SCSI-Platte mit altem
  Kernel ging vor der Diskette.
  OPL3-Erkennung (in 86Box AWE32 jetzt „OPL3“, QEMU-AdLib weiter „OPL2“):
  der Spiegeltest über 102h/104h braucht vorher NEW (105h = 1) – ein
  echter OPL3 leitet die zweite Bank sonst ebenfalls auf die erste (ymfm
  in 86Box tut das wie die Hardware), beim OPL2 trifft es Register 05h.
  Schritt 2, virtueller MPU-401 (in 86Box mit AWE32 PnP geprüft, MPU-
  Protokoll von 86Box um die UART-Daten ergänzt): v86.c `mpu_in`/
  `mpu_out` an 330h/331h – Status Bit 7 = 0 nur bei wartender
  Bestätigung, Bit 6 immer 0 (bereit); Befehl FFh Reset (FEh außer im
  UART-Betrieb, schließt einen offenen MIDI-Platz), 3Fh UART + FEh, alles
  andere nur FEh (intelligenter Betrieb nicht nachgebildet). Datenbytes
  gehen einzeln per `kf_box_aud(AUD_MIDIWRITE)` (Byte `mpu_b` in KDATA)
  an die Audio-FAPI – Vorrang Vordergrund, md_track/md_load beim Wechsel
  wie für FAPI-Programme. Erstes Byte öffnet (AUD_MIDIOPEN; ohne MPU-401
  der Karte verpufft es), `mpu_off` beim Parken und Ende (neben
  sb_stop). `mpu_st[t]` (UART/offen/FEh wartet). BLASTER jetzt mit P330.
  Test MPT.COM (Reset, 3Fh, Note 90 3C 7F): Box sieht „AA“, am echten
  MPU kommen Kanal-Reset/Programme, die Note und beim Parken die
  Kanal-Resets an. Hörbar nur mit MIDI-Ausgang in 86Box.
  Schritt 3 (Wunsch des Nutzers: GM-Synthesizer auf dem EMU8000 mit
  SYNTHGM.SBK von den Creative-Disketten; die SBK kommt nicht ins
  Repository – der Nutzer kopiert sie; MIDI geht dann an den AWE, `/MPU`
  für externe Synthesizer – Entscheidung des Nutzers, er hat keinen;
  ohne SBK bleibt es bei FM). Aufbau wie sfxload: `AWELOAD.EXE` rechnet
  die SoundFont-Parameter in EMU8000-Werte um (Tabellen statt Gleit-
  komma), der Treiber spielt. Stufe 3a erledigt (in 86Box mit AWE32 PnP
  geprüft): `drivers/awe.h` (von sb16.c eingebunden) – Erkennung an
  620h/640h/660h/680h nur bei DSP 4.xx (erst lesen: PTR und DATA1 FFFFh
  = nichts; dann HWCF1/2 schreiben und zurücklesen wie Linux), Init wie
  Linux emu8000.c (Tabellen init1–4 aus dem ADIP, Herkunft im Kopf von
  awe.h, GPL-2.0-or-later), Stimmen 30/31 DRAM-Refresh, RAM-Größe in
  512-KB-Schritten über Stimme 0/1 im DMA-Betrieb; `AUDCAP_AWE` (10h),
  `/NOAWE`, Testton `/AWETEST` (Klavier aus der GM-ROM, Wortadresse
  1EEh, Schleife 2B8Ch–4537h, 1 s). Startmeldung „Wavetable EMU8000
  (AWE) an 620h, 512 KB RAM“. Dabei behoben: `arg()` in sb16.c nahm
  `/AWETEST` als `/A` (Port „WETEST“ = 0) – Treffer nur noch mit `:`,
  `=` oder Ziffer dahinter. Lehre: 86Box mischt die AWE über den
  Wavetable-Puffer (44,1 kHz, givealbuffer_wt), nicht über den
  Hauptpuffer – Mitschnitt dort (lokal: WAVF_WT). Testbänke (nur zum
  Testen, nicht im Repository): Dell-Paket „dell-r18514“ auf archive.org,
  SFBANK.LIB (InstallShield 3, PKWARE-DCL) mit SYNTHGS/SYNTHMT/SAMPLE.SBK.
  Stufe 3b–3d erledigt (in 86Box mit AWE32 PnP, 512 KB, SYNTHGS.SBK
  geprüft: `PLAY \DEMO\ODE.MID` – Melodie (Klavier) und Bass im WT-
  Mitschnitt mit richtigen Tönen; aus der Box über den virtuellen MPU-401
  Klavier-C4 262 Hz mit Abklingen): FAPI `AUD_AWE` (13, `struct
  fapi_awecmd`: INFO, RESET, ZONES, PRESETS, SAMPLE, DONE; Zonen als
  `struct fapi_awezone` 58 Byte schon in EMU8000-Werten) -> `AR_AWE` ->
  `awe_cmd` (awe.h): Zonen in einem DH_DMABUF-Segment (61.440 Byte),
  ein zweites erst, wenn die Bank es braucht (SYNTHGS hat 1.238 Zonen),
  Samples per DMA über Stimme 0 ins Karten-RAM. Synth in awe.h: 30
  Stimmen (älteste/leiseste wird abgelöst), Kanal 10 = Bank 128,
  Rückfall auf Bank 0/Programm 0; CC 0/6/7/10/11/64/100/101/120/121/123,
  Pitch Bend (RPN 0), Lautstärke/Pan/Tonhöhe nach den Tabellen von Linux
  emux (voltab1/2, exprtab, pan_volumes). MIDI geht zum AWE, wenn er da
  ist und eine Bank geladen ist, `SB16.SYS /MPU` schickt es an den
  MPU-401 (externer Synthesizer); AR_CAPS meldet dann MPU-401, damit
  PLAY den MIDI-Weg nimmt. `AWELOAD [Datei.SBK] [/U]` (apps/
  task_aweload.c, Vorgabe X:\DOS\SYSTEM\SFBANK\SYNTHGM.SBK – eigenes
  Verzeichnis, Wunsch des Nutzers, build.sh legt es an; Rückfall auf den
  alten Ort \DOS\SYSTEM\SYNTHGM.SBK, ein Name ohne Pfad wird erst im
  aktuellen Verzeichnis, dann in SFBANK gesucht): RIFF lesen,
  pdta in DosAllocSeg-Segmente, je Preset-Zone × Instrument-Zone eine
  EMU-Zone (Preset-Werte gelten nur, wo das Instrument nichts setzt,
  Bereiche werden geschnitten), SBK -> SF2 (`sbk2sf2`, nur gesetzte
  Werte) und SF2 -> EMU8000 nach den Ganzzahl-Formeln aus awesfx
  (parsesf.c/sbkconv.c/awe_parm.c, GPLv2+, nur nachgerechnet), log2 über
  eine Tabelle (`ilg`, 1200·log2); Samples ohne Schleife bekommen eine
  stille Schleife hinter dem Ende. Lehre: Anschlagstärke-Dämpfung in cB
  ist -2000·log10(v/127) – mit -200 (Faktor 10 daneben) war die Melodie
  fast stumm (IFATN-Dämpfung BAh im Register-Protokoll von 86Box).
  Effekte und Vibrato (in 86Box geprüft): `aw_fx` nach dem Einrichten
  wie die Vorgabe von Linux emu8000.c (Equalizer Bass 0/Höhen +8 dB,
  Chorus 3, Hall 2 – 28 Worte an INIT1–4), Hall-/Chorus-Anteil = Zone +
  CC 91/93 · 9/10 (Vorgabe 40/0 wie GS, gilt ab der nächsten Note);
  Modulationsrad (CC 1) + Kanaldruck (Dx) -> Vibrato bis ~50 Cent
  (`v_lfo`, 5 Schritte im Tonhöhen-Byte – Linux emux nimmt 18/1200 je
  Schritt, kaum hörbar), auf LFO2 nur, wenn die Zone dort eine Frequenz
  hat – SBK-Bänke lassen den Vibrato-LFO auf 0 Hz (Vorgabe −15600,
  FM2FRQ2 = 0500h im Protokoll: Tiefe da, LFO stand) –, sonst auf LFO1
  (FMMOD). Messung: A4 mit Rad 28 Cent Spanne im 93-ms-Fenster, ohne 0.
  86Box rechnet Hall/Chorus nur, solange eine Stimme aktiv ist – ein
  Nachklang ist dort nicht messbar, geprüft sind die Register (PTRX
  72h bei CC 91 = 127). SF2 geprüft mit einer erzeugten Bank (Sinus mit
  Schleife, Grundton 69): A4/A5 mit 441/882 Hz. Echte SF2-Bänke (vom
  Nutzer genannt: ftp.lysator.liu.se/pub/awe32/soundfonts, nur zum
  Testen, nicht im Repository) in 86Box geprüft: `512gm-b.sf2` (153
  ROM- + 53 RAM-Samples, 511 KB; 129 Presets, 573 Zonen) und
  `2MBGMGS.SF2` (AWE32 mit 2 MB in 86Box: `[Sound Blaster AWE32 PnP #1]
  onboard_ram = 2048`; 327 Presets, 3.098 Zonen, 1.801 KB) – Klavier,
  Gitarre, Trompete, Flöte, Bass und Schlagzeug mit richtigen Tönen.
  Dafür: AWELOAD lädt Abschnitte mit 4-Byte-Sätzen bis 256 KB in bis zu
  vier Segmente (`cseg`, `CPTR`; igen dort 191 KB), meldet „keine Klänge
  geladen“ (ERRORLEVEL 1), wenn nichts passt (2-MB-Bank auf 512 KB);
  Treiber: bis 512 Presets, Zonen in bis zu vier Segmenten (`awz`, 4.172
  Zonen) über den neuen DevHlp `DH_KSEG` (19, gewöhnliches Kernel-
  segment – DH_DMABUF belegte doppelt unter 16 MB). Die GDT-Plätze für
  Kernelsegmente reichten dafür nicht mehr (Bitmap, EA-Cache, Disketten-
  puffer, Cache-Fenster + -Tabellen, Pfade, Umgebung, Dateien, Pipes,
  SB-DMA, AWE, bei Bedarf FM-Kopien, Zwischenablage): `NKSEG` 12 -> 16,
  KCODE2/VWIN/KCODE3 rücken nach (kern.h, start.asm, build.sh; kernel.c
  prüft beim Übersetzen, dass die festen Werte zur GDT passen). In QEMU
  danach XCOPY, Box (`command /c ver`), CHKDSK, MEM, fsck sauber.
  Auch 16 reichten nicht (vom Nutzer gemeldet: nach AWELOAD spielte
  `PLAY ODE.MID`, `PLAY ODE.IMF` meldete „keine FM-Synthese“): SYNTHGS
  braucht zwei Zonen-Segmente, dazu Tastatur (KEYB) und Codepages –
  danach war kein Platz für das FM-Segment `fm_sel`, das erst beim
  ersten FmOpen angelegt wird. `NKSEG` 20 (seit 6.2: 28, s. NLOOP 8; KCODE2 208h, VWIN 210h,
  KCODE3 258h); FmOpen meldet dann FAPI_ERR_FULL („kein Platz im Kernel
  für die FM-Register“), AWELOAD „zu viele Zonen oder kein Kernel-
  segment frei“. In 86Box (486, AWE32 ohne PnP) geprüft: AWELOAD, dann
  IMF und MID.
  Virtuelle SB, Rest (in QEMU mit SBT.COM geprüft: Mixer 22h zurück-
  lesbar, 24h füllt 1.000 Byte mit 80h und meldet IRQ 5, Mixer 0Eh = 2
  + 14h mit IRQ, 38h/35h + Reset liefert wieder AAh): `vsb` hat `rec`
  (Block ist Aufnahme: sb_pump schreibt Stille – 80h bzw. 0 – in den
  Puffer der Box, nichts zur Karte; 24h, 2Ch/98h Auto-Init, 99h, Bx/Cx
  mit Bit 3), `m0e` (SB-Pro-Mixer 0Eh; Bit 1 macht 8-Bit-Ausgabe über
  die alten Befehle stereo, `prate` = Rate je Kanal = halbe Zeitkonstan-
  tenrate, sb_pump/sb_start rechnen mit prate), `muart` (34h–37h: jedes
  Byte an 22Ch ist MIDI bis zum DSP-Reset). MIDI der DSP geht wie der
  MPU-401 über `midi_send` (aus mpu_out herausgelöst). SB-Pro-
  Lautstärken (`sbp_reg`) auf die SB16-Register 30h–39h abgebildet
  (4 Bit oben/unten). Echte Aufnahme über die Karte bräuchte einen
  Eingabeweg in SB16.SYS (FAPI AudRead) – noch nicht. DGROUP 65.360.
  AdLib teilen (Wunsch des Nutzers; in QEMU geprüft): greift eine Box im
  Vordergrund auf 388h–38Bh zu, meldet `opl_ports` das dem Kernel
  (`kf_box_aud(BOX_AUD_FM, 1)` -> `fm_box`): FAPI-FM-Programme werden
  angehalten (AR_FMRESET, `fm_cur = -1`) und schreiben, solange
  `fm_boxed`, nur in ihre Registerkopie; gibt die Box den Chip ab
  (hinten, Parken, Ende), lädt der nächste FMWRITE den Stand neu
  (fm_load) – PLAY spielt an der Stelle weiter. Erst melden, dann den
  ersten Wert der Box schreiben (sonst löscht AR_FMRESET ihn). Grenze:
  die Box schreibt direkt (Fallen auf 388h kosteten zu viel, Musik-
  treiber lesen den Status Dutzende Male je Register) – Registerkopie
  nur bei Bedarf, siehe unten. Dabei gefunden: QEMUs AdLib (OPL2) galt als OPL3 –
  ein OPL2 dekodiert nur A0, 38Ah/38Bh spiegeln 388h/389h, fm_load
  überschrieb mit Bank 1 (Nullen) die Instrumente. `opl_detect` startet
  jetzt bei Status „OPL3“ noch Zeitgeber 1 über die zweite Bank (102h/
  104h): läuft er, ist es ein Spiegel -> OPL2. Vermutlich auch der
  Grund, warum DOOMs Musik in QEMU nach 3 s verstummte. Test: `PLAY
  ODE.IMF` in einer DETACH-Schleife, vorn eine Box mit 440 Hz für 3 s
  -> Mitschnitt: ODE, 440 (PLAY still), ODE ab der laufenden Stelle.
  Registerkopie der Box (Phase 4, Rest; in QEMU geprüft): v86.c
  `opl_pg[t]` (eigene Seite, je Bank 256 Byte), `opl_trk[t]` (Bit 0
  mitschreiben, 1 Kopie gilt, 2 Bank 1 benutzt), `opl_idx`. Mitschreiben
  heißt: Ports 388h–38Bh bleiben gesperrt, port_out merkt Index/Wert und
  reicht durch, port_in liest den Chip – nur wenn beim Nehmen des Chips
  (`opl_ports(t, 1)`) ein FAPI-Programm FM offen hat (`BOX_AUD_FMQ` ->
  `fm_count`), die Kopie schon gilt oder DOSBOX.INI `ADLIB_COPY=ON`
  (BOXSHELL hk Bit 4, Vorgabe aus -> `HK_ADLIB`, als einziges Bit „an“).
  Nimmt die Box den Chip wieder und die Kopie gilt: `opl_restore`
  (08h, WSE kurz an, 20h–F5h nur gültige Register `OPL_REG`, Tasten/
  Rhythmus los, 01h zuletzt; Bank 1 und 104h/105h nur, wenn benutzt –
  sonst überschreibt beim OPL2 der Spiegel Bank 0). Kopie gilt bis zum
  Programmende (xms_reset), Seite frei in v86_destroy. Lehre: D0h–DFh
  gibt es nicht, der OPL-Kern von QEMU (MAME) nimmt D0h–D8h aber als
  C0h–C8h – Nullen dort machten aus additiv FM (Obertöne 1320/2640 Hz);
  fm_load (FAPI) schreibt dort jetzt den Wert von C0h–C8h. Test `\DEMO\OPLTEST.COM`
  (440 Hz 1 s, Taste abwarten, dann nur B0h = Taste an): DETACH PLAY
  ODE.IMF, START OPLR, weg, PLAY spielt, zurück, Taste -> 440 Hz sauber
  (ohne Kopie stumm); `ADLIB_COPY=ON` ohne PLAY ebenso; DOOM unverändert.
  Vom Nutzer in 86Box bestätigt: IMF spielt sauber weiter, der Ton der
  Box kommt nach dem Zurückschalten richtig.
  Kernel-Panik mit `START DOOM` (Nutzer, P3B-F; in QEMU nachgestellt:
  #GP bei 0008:03EF = exc_common `.topm`, Fehlercode 1Ch = LDT-Selektor
  1Fh): das TSS einer Box hat `ldt = 0` (nur FX-Programme bekamen
  LDT_SEL), dp_switch lud die DPMI-LDT nur per LLDT – beim nächsten
  Hardware-Taskwechsel zurück in die Box lud die CPU LDTR aus dem TSS
  = 0. Synchron (CMD schläft) gab es keinen Wechsel, mit START läuft die
  zweite Sitzung. Jetzt `tss[t].ldt = LDT_SEL(t)` in dp_switch, 0 in
  dpmi_end. Gefunden mit Ausgaben auf Port E9h (`-debugcon file:`):
  SLDT zeigte 0000 beim Absturz. Geprüft: START DOOM, Alt+Esc zu CMD
  (VER), zurück, spielt weiter.
  Vom Nutzer auf dem P3B-F bestätigt: START DOOM (Musik auf AdLib) und
  `PLAY /FM` mit MIDI laufen nebeneinander, Sitzungswechsel geht; der
  Ton hakte am Anfang kurz, danach sauber (noch nicht untersucht).
  SB-Effekte nach dem Wegschalten weg (Nutzer): `vga_freeze` rief
  `sb_stop` – die virtuelle DSP stand, DMX wartete danach ewig auf den
  Block-IRQ (AdLib-Musik lief weiter). Jetzt bleibt die SB beim
  Einfrieren an (sb_pump gibt hinten ohnehin nichts aus), nach dem
  Auftauen `sb[t].last` = jetzt (Pause nicht nachholen). In QEMU geprüft:
  START DOOM, 6 s weg, zurück -> Effekte im Mitschnitt weiter.
  DOOM 1.9 (Shareware, archive.org „doom19s_202607“, nur zum Testen) in
  QEMU geprüft: synchron und per START mit Alt+Esc hin und zurück, Demo
  läuft, Ton (SB + AdLib) vor und nach dem Wechsel.
  DOOM 1.9 mit Sound Blaster „nicht rund“ (Nutzer; ohne Effekte rund):
  Zähler über Port E9h zeigten 82 statt 140 Takte je Sekunde – DMX
  macht PUSHFD; POP EAX; CLI … PUSH EAX; POPFD, das POPF trappt im PM
  nicht, das virtuelle IF blieb bis zum Wachhund (3 Takte) aus. Versuche:
  Stapelstelle merken (Flags liegen im Register – nichts), Einzelschritt
  mit TF bis POPF/IRET (zu teuer: ~16.000 Fallen/s, die Mischschleife
  hat mehr als 1000 Befehle mit CLI), Hardware-Haltepunkte (DR0/DR1 auf
  das POPF/IRET – gingen in QEMU, 10.345 Ticks, aber 86Box prüft sie
  und mit dem Dynarec auch TF nur mit der Option „Debug-Register bei
  486-Prozessoren und neueren“, src/cpu/386_common.c/386_dynarec.c;
  beim Nutzer blieb es zäh: Menü spät, Ton abgehackt). Lösung jetzt:
  beim CLI im PM nach `PUSHF; POP reg` das erste `PUSH reg` (dasselbe
  Register); `POPF(D)` der nächsten 1 KB suchen (`dp_patch_popf`, Suche
  in `sb_buf`) und das 9Dh im Speicher der Box durch HLT (F4h) ersetzen
  (höchstens 8 Stellen je Box, `dp_patch`, beim Ende von DPMI vergessen).
  Das HLT trappt (#GP), dp_trap bildet POPF(D) nach (Flags vom Stapel,
  IF wie vor dem CLI: `dp_popf_if`). Das passende Register macht einen
  Treffer in Daten praktisch unmöglich; sonst bleibt der Wachhund. In
  QEMU: `-timedemo demo1` mit Ton 7.241 Ticks (ohne Ton 9.040, mit
  Haltepunkten 10.345, vorher nach 5 min nicht fertig); DOOM 1.2 und
  1.9 (START + Alt+Esc) mit Ton. Lehre: Emulatoren bilden Debug-
  Register oft nicht nach – nicht darauf bauen.
  DOOM 1.9 blieb beim Nutzer trotzdem „unspielbar“ (1.2 rund). Fallen
  je 2 s gezählt (Port E9h): 1.9 ~3.900 statt ~2.500, Ports 1.700 statt
  800, V86 550 statt 100, Umleitungen in den Real Mode 150 statt 14. Der
  Grund: DMX 1.9 hat gar keinen IRQ-Handler (liest die DMA-Stelle), die
  virtuelle SB löste trotzdem 55-mal je Sekunde IRQ 7 aus (`irql` aus
  DOS/4GWs eigenem 0205h für 0Fh); DOS/4GW reichte ihn in den Real Mode
  zum leeren Stummel weiter, mit Fragen an den zweiten PIC (A0h). Jetzt:
  landet IRQ 3–7 am PM-Stummel und steht im Real Mode nur der Standard-
  Stummel (`vec_def`), quittiert dp_trap sofort ohne Moduswechsel; für
  5/7 merkt sich die SB die Leitung als ruhend (`sb[].noirq`), bis ein
  Real-Mode-Handler oder 0205h kommt (`sb_line`). Box-CONFIG.SYS hat
  `STACKS=0,0`, damit FreeDOS sich nicht mit Stapel-Handlern vor die
  Stummel hängt (IVT 0Dh zeigte auf 0070:006B). Ergebnis: Umleitungen
  11/s statt 75/s; in QEMU kaum schneller (Fallen sind dort billig),
  der Gewinn zeigt sich erst in 86Box.
  Nutzer danach: „gravierende Verbesserung“, nur bei Kämpfen (viele
  Geräusche) wird 1.9 langsamer, 1.2 nicht. Gemessen (je s, Demo):
  DOOM bekommt ~80 statt 140 Takte, ~60 gehen verloren (vt_pend voll);
  Grund bei 60 % der Versuche: virtuelles IF aus (DMX mischt mit CLI,
  darin weitere Fallen: DMA-Stelle, PIC). `t8_ok` jetzt wie der PIC:
  jeder echte irq0 (`irq0_n`, start.asm) gibt höchstens einen INT 8 frei,
  auch wenn er den Kernel traf (vorher außerhalb von irq0 nur einer je
  Kerneltakt) – in QEMU ohne Wirkung, in 86Box (teurere Fallen) evtl.
  Versuch verworfen: Rückstand bis 8 und Nachholen außerhalb des laufenden
  Handlers -> DOOM 1.9 hing in I_StartupTimer. Nächster großer Hebel:
  PVI (CR4 Bit 1, ab Pentium, 86Box bildet es für P2/P3 nach,
  src/cpu/x86_ops_flag.h) – CLI/STI ohne Falle (~700/s); braucht dann
  einen anderen Weg zum POPF-Patch (CLI trappt nicht mehr).
  Die drei Hilfen sind je Programm abschaltbar (Wunsch des Nutzers, weil
  sie vom echten Verhalten abweichen): DOSBOX.INI `POPF_PATCH`,
  `SB_IRQ_IDLE`, `IF_WATCHDOG` = ON/OFF (auch 1/0), BOXSHELL schickt die
  Maske per INT E0h 18h (BL Bit 0–2 = an), v86.c `box_hk[t]` (Bit = aus,
  0 = Vorgabe alle an, zurück bei jedem Programmstart und in xms_reset).
  Nutzer danach mit DOOM 1.9: wieder besser, bei Kämpfen (Monster auf dem
  Podium in E1M1, Gegner vor dem Levelende) geht es noch deutlich runter.
  PVI erledigt (CR4 Bit 1, CPUID 1 EDX Bit 1 = VME; nur in Bochs geprüft –
  QEMU-TCG kennt VME nicht, auch nicht mit `+vme`): CLI/STI im PM setzen
  nur EFLAGS.VIF. v86.c `pvi_in` (Eintritt dpmi_trap/v86_tick: VIF ->
  vfl, Übergang 1->0 merkt dp_cli_t), `pvi_out` (Ausgang dpmi_trap,
  v86_tick, v86_exc mit rc 2: vfl -> VIF, VIP nur wenn vt_pend/SB-IRQ/
  Taste wartet – dann trappt das nächste STI). CR4 gilt für alle Tasks:
  `pvi_sw` (start.asm) in switch_to stellt es nach `pvi_t[t]` (FAPI-
  Programme behalten #GP bei CLI), v86.c ändert es selbst über `pvi_cr4`;
  `pvi_cur` = Stand in CR4. POPF ändert VIF nicht – der POPF-Patch bleibt
  nötig, findet seine Stellen aber nur über ein trappendes CLI: die erste
  Sekunde nach dp_switch ohne PVI (`pvi_back`), und feuert der Wachhund,
  wieder 1 s ohne (nur solange die Tabelle nicht voll ist). Beim
  gepatchten POPFD nimmt die Nachbildung IF aus Bit 19 (VIF) des vom
  Programm gesicherten Werts (PUSHFD sichert VIF mit). INI `PVI=OFF`.
  Dabei gefunden (wichtiger als PVI selbst): die Patch-Tabelle (8) war
  sofort voll, DOOM 1.9 braucht 9 Stellen – der Wachhund feuerte deshalb
  auch ohne PVI 1–2-mal je s, jedes Mal 3 Takte ohne Interrupts, DOOMs
  Takt verlor Schritte und das Spiel lief in Echtzeit langsamer (je mehr
  Geräusche, desto mehr Mischpfade). Jetzt `NPATCH` 24; der Wachhund
  feuert im Timedemo nicht mehr. QEMU-Timedemo zeigt deshalb mehr
  „realtics“ (8804 statt 6042 bei gleicher Laufzeit – vorher fehlten
  Takte). Fallen je 2 s in Bochs (virtuelle SB, Timedemo): ~7.400 ohne,
  ~4.250 mit PVI. Testumgebung Bochs (apt `bochs bochs-x bochsbios
  vgabios`, Debugger-Build: `c` über stdin, `display_library: x` unter
  Xvfb, Bilder mit `import`, `BIOS-bochs-legacy` – das latest-BIOS stürzt
  in rombios32 ab, `port_e9_hack`, Bochs-eigene SB16 aus: DOOM hing damit
  auch ohne PVI). Dabei gesehen und behoben: nach `DOOM > T.TXT` meldete
  `TYPE T.TXT` „wird gerade geschrieben“ – die geparkte Box hielt die
  Umleitung offen. Jetzt `std_set(t, from)` (kernel.c): BOX_PARK gibt
  die Handles 0–2 frei (Konsole), box_reuse übernimmt die des Aufrufers;
  task_create/task_end nutzen dieselbe Hilfe. In QEMU geprüft: zweimal
  `HALLO.COM > X.TXT` + `TYPE X.TXT`, danach `DEL X.TXT`.
  Vom Nutzer auf dem P3B-F (Pentium II) in 86Box bestätigt: DOOM 1.9 mit
  Sound Blaster läuft flüssig, auch bei Kämpfen.
  INT n ohne Falle mit VME (Anlass, vom Nutzer: MEM von FreeDOS läuft in
  der Box zäher als MEM von MS-DOS – es schreibt jedes Zeichen einzeln
  per INT 21h 40h (prf.c) und liest MEM.DE byteweise): in Bochs gezählt
  je Lauf ~21.000 Fallen, davon INT 16h ~7.000 (Strg+C-Prüfung von
  FreeDOS je DOS-Aufruf), INT 2Ah ~6.400 (kritische Abschnitte), INT 2Fh
  ~5.100 (jedes gelesene Byte über den Redirector, auch wenn BOXSHELL es
  aus rd_cache liefert), INT 10h ~1.500. Jetzt löscht `vme_out` in der
  Umleitungs-Bitmap des TSS (`irb_set`) die Bits für 21h/29h (wenn nicht
  der Stummel), 2Ah (Stummel ist jetzt ein bloßes IRET – der Monitor tat
  dort nichts) und 2Fh, sobald BOXSHELL sich eingehängt hat (INT E0h 1Ch
  -> `b2f[t]`). Die Abfragen, die do_int abfing (1687h, 4300h, 4309h,
  4310h – `mon2f`), beantwortet BOXSHELL dann über INT E0h 1Bh (AX in DX;
  bei 43xx DX zurück). Ohne VME (386/486) unverändert. Ergebnis in Bochs:
  21.035 -> 9.254 Fallen (−56 %), zweiter Lauf 18.686 -> 7.591; XMS/EMS/
  HMA in FreeDOS-MEM und DPMI für DOOM 1.9 (Timedemo) gehen weiter, in
  QEMU ohne VME ebenso. Übrig: INT 16h – wäre nur ohne Falle zu haben,
  wenn ein Merker „keine Taste“ im Speicher der Box die Abfrage im Real
  Mode beantwortete (Leerlauf-Erkennung müsste dann anders zählen).
  Bemerkt: `C:\DOS\MDOS\MEM.EXE > datei` aus CMD landete ebenfalls auf
  dem Bildschirm – erledigt (ATOUT$, s. Packprogramme/„Bemerkt“).
  XMS über 3 MB (Phase 4, Rest; in QEMU geprüft): EMBs im Adressraum
  der Box von 110000h bis 64 MB (`XMS_TOP` 4000h, `XMS_MAXPG` 63.424 KB,
  INI `XMS_MEMORY_LIMIT` bis 63424, Vorgabe weiter 2048). `emb_map`/
  `emb_unmap` gehen über `lpte_set`/`lpte_get` (Seitentabellen ab 4 MB
  bei Bedarf, PTE_OWN), DPMI-Speicher (`dmem_gap`) deshalb erst ab
  64 MB. Dabei behoben: v86_destroy gab nicht freigegebene EMBs unter
  4 MB nicht zurück (Schleife über pt_box nur bis 100h, jetzt bis 400h
  mit PTE_OWN). Geprüft: X2.COM (16 MB anlegen, Muster bei 15 MB hin
  und zurück, Lock 110000h, Freigabe), Box per START mit belegtem EMB
  beendet -> Speicher ganz zurück, DOOM 1.9 Timedemo (DPMI ab 64 MB).
  IDLE_SENSITIVITY (Phase 4, Rest; in QEMU geprüft): v86.c `idle_poll`
  zählt je Kerneltakt leere INT-16h-01/11-Abfragen, INT 1Ah 00h und
  Lesen von 3DAh/3BAh; ab sens/4 + 1 schläft die Box einen Takt
  (BOX_SLEEP). INI `IDLE_SENSITIVITY=n` -> BOXSHELL INT E0h 19h (BX =
  n + 1, 0 = Vorgabe 75), `idle_sens[t]`. Ohne INI-Wert bleibt die
  Erkennung bei Spielen mit eigenem Takt (`pit_rl`) aus (Digger). Test
  POLL.COM (fragt 3DAh und INT 16h 01 ab) per START im Hintergrund,
  BUSY 60000 vorn: 10 s mit Vorgabe, mit 100 nach über 2 min nicht fertig.
  Rücklauf beim Schreiben (vom Nutzer gemeldet: NC in der Box baut das
  Bild langsam auf): wer vor jedem Zeichen auf 3DAh wartet (gegen CGA-
  Schnee), las je Bild ~4.000-mal 3DAh und schlief ~200 Takte. Jetzt
  `idle_poll(t, vid)`: beim Erreichen der Schwelle über 3DAh/3BAh erst
  `scr_written` – Dirty-Bit der PTE B8/B9 (v86_poll löscht es) gesetzt
  -> kein Schlaf. In QEMU mit SNOW.COM (10 Bilder, je Zeichen auf den
  Rücklauf warten) geprüft: 384 -> 7 BIOS-Takte; POLL.COM (nur 3DAh +
  INT 16h) im Hintergrund nimmt BUSY vorn weiter keine Zeit.
  `XMS_MEMORY_LIMIT=-1` bzw. `EMS_MEMORY_LIMIT=-1` (Wunsch des Nutzers)
  = so viel, wie die Box ansprechen kann (63.424 KB XMS, 32.768 KB EMS):
  BOXSHELL `pnum` liefert bei `-` FFFFh, der Kernel kappt.
  Speicher je Box (vom Nutzer auf dem 386 mit 4 MB gemeldet: zwei
  Boxen 2.600 KB, 304 KB frei): in QEMU nachgestellt – eine Box am
  FreeCOM-Prompt kostet ~830 KB, dazu kam eine **geparkte** Box (DOS-
  Programm vorher direkt aus CMD, BOX_PARK hält sie wie NTVDM offen).
  Jetzt gibt `load_img` vor dem Anlegen einer neuen Box die geparkten
  frei, wenn weniger als 4 × RMSIZE (2,5 MB) frei sind. Danach in QEMU
  (4 MB): zwei Boxen 1.656 KB, 1.132 KB frei. Platz dafür: `sys_info`
  (MSD) bis auf die Treiberliste nach k2misc.c (`sys_info2`). Lehre: das
  erste Codesegment darf höchstens 65.520 Byte haben – start.asm rundet
  `code_end` auf 16 auf, darüber läuft die DS-Rechnung über und der
  Kernel hängt beim Start; build.sh bricht jetzt ab. Vom Nutzer auf dem
  386 mit 4 MB bestätigt (Build 336): zwei Boxen per START 1.800 KB,
  1.104 KB frei (vorher 2.600/304). MS-DOS-MEM zeigte in der Box
  „Erweiterung (XMS) 0K“: MEM liest die Handle-Tabelle von HIMEM (INT
  2Fh 4309h, AL = 43h, ES:BX -> Kopf: Kennung, Eintragsgröße 10, Anzahl,
  Fernzeiger; Einträge Art 1 frei/2 belegt/4 leer, Sperren, Adresse und
  Größe in KB). Jetzt `xms_table` (v86.c) bei F000:0900 (`XMS_TAB`), je
  Aufruf neu: belegte Blöcke, dahinter der freie Rest der Box als ein
  Block. Mit HT.COM geprüft (2.048 frei; nach 1 MB anlegen 1.024/1.024);
  MS-DOS-MEM selbst nur beim Nutzer prüfbar.
  AUD_CLOSE nur im
  eigenen Task (`sb_stop`), sonst räumt aud_task_end auf. Offen: BLASTER-
  Variable in der Box, 16-Bit/SB16-DSP, Aufnahme, Mixer-Ports 224h/225h.
  Zweite Grafiksitzung in derselben Box (#UD im SeaVGABIOS bei C000:8008):
  `rom_uncow` verwirft beim Verlassen der Grafik die per rom_cow kopierten
  ROM-Seiten (UMB/EMS-Rahmen bleiben); `umb_scan` lässt bei SeaBIOS
  (Kennung im F-Segment) E0000–EFFFF aus (zonelow des BIOS).
  MS-DOS 6.22 MEM/MSD in der Box (vom Nutzer): XMS 0 K bzw. Extended
  65535K -> CMOS 70h/71h nachgebildet (17h/18h, 30h/31h = HMA + XMS der
  Box, sonst echte CMOS lesend); MSD blinkte -> INT 10h 1003h schaltet
  Attribut-Modusregister Bit 3 (`blink_hw`, bei Ende/Parken zurück).
  MEM zeigte danach weiter „Erweiterung (XMS) 0K“ (auch mit der 4309h-
  Tabelle): MEM nimmt die Gesamtgröße aus LoL+45h („erweiterter Speicher
  beim Start“, MS-DOS-4.0-MEM.C `ExtendedMemory`), Frei/Belegt kappt es
  darauf – FreeDOS setzt das Feld nie. BOXSHELL (`set_xmssize`) trägt
  vor jedem Programm CMOS 30h/31h dort ein; die Nachbildung liefert HMA
  + XMS-Grenze, gekappt auf belegte EMBs + freien Systemspeicher (sonst
  bei -1 riesige „belegt“-Werte). In QEMU geprüft: 2.112 KB (Vorgabe),
  mit -1 bei 16 MB 13.660 KB = 64 + 13.596 frei.
  Vom Nutzer in 86Box bestätigt (Build 339): 386/4 MB mit zwei Boxen
  1.204K/92K/1.112K, 16-MB-VM mit einer und zwei Boxen 2.036K/92K/
  1.944K (92K = vermutlich FreeCOM „XMS_Swap“). Danach (Wunsch des
  Nutzers): `xms_table` meldet jede Lücke zwischen EMBs als eigenen
  freien Eintrag (Gang wie emb_gap, gekappt auf den freien System-
  speicher, Adresse/Größe 32 Bit über `xms_ent`), damit frei + belegt
  die Grenze trifft – in QEMU mit HT2.COM geprüft (100/200/100 KB
  anlegen, mittleren frei: 4 Einträge, 1.848 + 200 = 2.048 KB).
  Virtuelle VGA, Stufe 2 – Grafik-Boxen im Hintergrund (in QEMU geprüft:
  `\DEMO\BGTEST.COM` (apps/bgtest.asm, `4` = CGA, `12` = planar) 13h zeichnet je BIOS-Takt eine Zeile und stellt bei Zeile 100
  Farbe 1 per 3C8h/3C9h auf Rot – START, Alt+Esc weg bei Zeile 71, nach
  5 s zurück bei Zeile 169, ganzes Bild rot; BG4.COM dasselbe in CGA-
  Modus 4: 70 -> 195 Zeilen; CMD vorn sauber; DOOM (Mode Y) hält wie
  bisher an und läuft danach weiter): wie VVGA, aber nur für Modi, deren
  Bild für die CPU linearer Speicher ist. v86.c `vga_allow` merkt beim
  Moduswechsel übers BIOS im Puffer (RAW_ALLOW, Byte 62 hinter den 61
  Registern), ob der Modus taugt (13h -> 1, 4–6 -> 3). vgagfx.c
  `raw_out`: `raw_kind` prüft die Register (Chain-4 bzw. B8000, GC1/GC3
  0, Schreib-/Lesemodus 0, Bitmaske FFh, bei CGA Read Map < 2) und
  kopiert vor `raw_flat` die Sicht der CPU (64 KB A0000 bzw. 32 KB
  B8000) nach RAW_LIN (Puffer jetzt 4×64 KB + 4 KB + 64 KB), Art in
  RAW_KIND; `raw_in` schreibt nach den Registern den Schatten zurück
  (Map Mask kurz 0Fh/03h). v86.c `vga_freeze` (vor jedem Rücksprung in
  die Box): vorn Karte (`vga_map(t, 0)`), hinten mit Art -> `vga_map(t,
  k)`: PTE des Fensters auf den Schatten, Rest Ersatzseite, Ports
  gesperrt; sonst `vga_wait` (wie früher). Ports hinten (`vga_pin`/
  `vga_pout`) gehen an die gesicherte Registerkopie im Puffer, Zustand
  (Indizes, Attribut-Flipflop, DAC-Zähler) bei RAW_ST; was die
  Abbildung ändert (SEQ 4 Chain-4/Odd-Even, GC 1/3/5/6/8 nicht einfach)
  -> `vga_wait`, dann an die Karte. Jedes INT 10h ans Video-BIOS wartet
  ebenfalls (vga_want), auch ein Grafikmodus, der hinten verlangt wird.
  Lehre: `for (o = 0; o < 2 * n; ...)` mit n = 8000h – 2 * n ist in
  16 Bit 0, die Schleife lief nie (der Schatten blieb leer, beim
  Zurückholen überschrieb er das Bild).
  Vom Nutzer in 86Box bestätigt: BGTEST wächst hinten weiter und wird
  rot. `BGTEST 4` blieb cyan – Testfehler: in CGA-Modus 4 zeigt Farbe 1
  über Attributregister 1 auf DAC 13h, nicht DAC 1; BGTEST liest jetzt
  das Attributregister (3DAh, 3C0h = 21h, 3C1h) und stellt diesen
  Eintrag um (prüft so auch das Lesen der Attributkopie hinten; in QEMU
  danach rot).
  Planare Modi hinten (Phase 4, Rest; in QEMU mit `BGTEST 12` geprüft:
  54 -> 200 Zeilen, rot): Art 2 in `raw_kind` (BIOS-Modus 0Dh/0Eh/10h/
  12h -> RAW_ALLOW 2, 13h -> 1 erlaubt auch Mode X; Chain-4 aus, SEQ 4
  Bit 2, GC5 ohne Odd/Even, A0000). Kein Schatten nötig – die vier Ebenen
  liegen schon im Puffer (raw_copy holt sie in raw_in zurück, raw_lin nur
  für Art 1/3). v86.c `vga_plmap`: A0–AF zeigen auf die Ebene der Map
  Mask im Puffer, wenn die Register einfach sind und genau eine Ebene
  gewählt ist (Map Mask 0: Read Map nur lesend), sonst nicht eingeblendet;
  neu nach jedem Schreiben auf SEQ 2 und GC 0–8 (außer 6). Seitenfehler
  dort (`vga_pf`, V86 und dp_trap) -> vga_wait, danach läuft der Befehl
  auf der Karte. DOOM 1.9 (Mode Y) wartet damit gleich bei der ersten
  Latch-Kopie (`mov cl,[ebx]` … `mov [edx],cl` in Schreibmodus 1, GC5 =
  41h, Map Mask 0Fh) – nachbilden hieße einen Befehls-Nachbildner je Byte;
  lohnt nicht (DOOM spielt man nicht hinten, Ton ist dort stumm). In QEMU
  geprüft: START DOOM, weg, VER, zurück, läuft weiter.
  INT 10h hinten (`vga_bgint` vor vga_wait in vga_want): 0Fh aus dem BDA,
  1000h/1001h/1002h/1007h/1008h Attribute, 1010h/1012h/1015h/1017h DAC
  in der Registerkopie – in QEMU mit einer Abwandlung von BGTEST geprüft
  (Zeile 100: 0Fh + 1010h grün, 200 Zeilen, grün).
  SVGA hinten (Art 4; in QEMU geprüft: `\DEMO\SVBG.COM` (apps/svbg.asm) – 640×480×256 über das
  Fenster, je Takt eine Zeile über alle Bänke – per START, nach 5 s weg,
  nach 11 s zurück: 84 -> 346 Zeilen, nahtlos über die Bankgrenzen;
  LFBBG.COM dasselbe als DPMI-Programm über DPMI 0800h: 69 -> 290
  Zeilen; BGTEST, VBETEST, `command /c ver`
  unverändert; DOOM 1.9 mit SB + AdLib per START, Alt+Esc weg und
  zurück: Demo läuft weiter, Ton vor und nach dem Wechsel): raw_svout legt hinter RAW_SVOK Bildgröße, LFB-Adresse,
  Granularität, Teilung und die Stellung der Fenster A/B (4F05h BH = 1,
  `vesa_getbank`) ab und setzt RAW_KIND = 4. v86.c `vga_svmap(t, bg)`:
  hinten zeigen A0000–AFFFF auf die Sicherung ab Bank · 64 KB / gmul
  (gmul ist 2^n), bei LFB die PTEs aller dp_phys-Einblendungen auf die
  Sicherung (Seiten hinter dem Bild: nicht vorhanden); vorn wieder die
  Karte (vga_map(t, 0), auch vga_leave – sonst schriebe die Box in
  freigegebene Seiten), 0800h hinten blendet gleich die Sicherung ein.
  `vga_bgint` bildet 4F05h nach (Stellen/Abfragen, Fenster B ohne
  Teilung -> 014Fh wie das BIOS, nicht warten – SVBG stellt beide);
  raw_svin stellt nach 4F04h die hinten gesetzte Stellung ein
  (`vesa_setwin`). Ports hinten: nur 3DAh nachgebildet, alles andere
  wartet (die Registerkopie gilt im VESA-Modus nicht – Palette steckt im
  4F04h-Zustand, dessen Format das BIOS bestimmt). 1CEh/1CFh (Bochs-VBE)
  bei einer Grafikbox: `vbe_io` wartet und greift als Wort zu (vorher
  verpufften sie hinten). Seitenfehler im Fenster oder im LFB -> vga_pf
  -> warten.
  Dabei behoben (alter Fehler, sichtbar erst jetzt): irq0 sicherte vor
  preempt/v86_tick FS/GS nicht – Watcom-Code im Kernel benutzt sie, ein
  DPMI-Programm fand danach in FS einen Kernelselektor (#PF bei Adresse
  8005506Ch = SCRATCH2-Basis). Jetzt push/pop fs/gs im Ring-3-Zweig.
  Latch-Kopien hinten (Schreibmodus 1, DOOM in Mode Y) bewusst nicht
  gebaut (12.11.2026): die CPU liest dabei ein Byte, das die Karte in
  vier Latches über alle Ebenen hält, und schreibt sie per Map Mask auf
  bis zu vier Ebenen zurück – nachbilden hieße jeden Zugriff auf
  A0000–AFFFF per Seitenfehler fangen und den Befehl selbst ausführen
  (Befehlsdecoder für MOV/MOVS/STOS mit allen Präfixen, 32-Bit-
  Adressierung im PM). Das kostet je Byte eine Falle (DOOM kopiert so
  Zehntausende Bytes je Bild) und bringt nichts: Spiele mit Mode Y spielt
  man vorn, Ton ist hinten ohnehin stumm. Die Box wartet dort wie bisher.
  SVGA-Zustand beim Sitzungswechsel (in QEMU geprüft: BANKT.COM –
  640×480×256 über das Fenster, 5 Bänke gefüllt, Box bleibt auf Bank 2 –
  per START, weg, VER, zurück: Bild gleich, die Box zeichnet danach in
  Bank 2 an der richtigen Stelle; VBETEST mit LFB pixelgleich; BGTEST
  unverändert; VDEMO + BANKT + BGTEST + CMD reihum, VDEMO danach
  pixelgleich): v86.c `vga_allow` merkt den VESA-Modus der Box (4F02h-
  BX ab 100h) im Puffer (`RAW_VMODE`, vioint.h). vgagfx.c `raw_out`
  sichert dann statt der Standardregister: Zustand per VBE 4F04h (vesa.c
  `vesa_state`, Hardware/BIOS/DAC/Register, über RM_BUF, höchstens 3 KB
  bei `RAW_STATE`) und das Bild in eigene Seiten (`RAW_SVPG`/`RAW_SVN`,
  mem_alloc_hi, bis 4 MB) – linear über pg_lfb oder Bank für Bank über
  4F05h (`raw_svimg`, Maße/Fenster aus `vesa_boxinfo` = 4F01h). `raw_in`
  stellt den Modus per BIOS ohne Löschen ein (Bit 15), kopiert das Bild
  zurück, dann 4F04h DL=2 (stellt auch die Bank der Box wieder her).
  Danach `vesa_hw` = 1, damit der nächste Textmodus erst BIOS 03h macht;
  ebenso `raw_svfree` beim Verlassen einer VESA-Box (sonst blieb die VBE-
  Erweiterung an, CMD schrieb in ein Grafikbild). Dabei behoben:
  `vga_ports` gibt auch 1D0h frei – SeaVGABIOS liest die Bank per Wort an
  1CFh zurück, das berührt 1D0h; gesperrt kam FFFFh, 4F05h scheiterte.
  Karten ohne 4F04h fallen auf die Standardregister zurück (wie vorher).
  In 86Box geprüft (15.11.2026, P3B-F lokal: S3 Trio64V+, ET4000/W32p,
  Cirrus GD5434 PCI; BANKT per START, weg, VER, zurück – pixelgleich;
  SVBG zeichnet hinten über alle Bänke weiter). Dabei drei Fehler
  behoben: (1) Tseng-BIOS setzt VBE-Modi intern per `INT 10h AH=00h`
  mit dem Chip-Modus (2Eh) – der verschachtelte Aufruf landete in
  vga_allow und löschte RAW_VMODE, der Rückweg in den Text lief dann
  ohne BIOS 03h über die Standardregister (Streifen statt Text, CMD
  schrieb in den Bildspeicher der Box). Jetzt löscht AH=00h mit Modus
  über 13h den Merker nicht, ohne VESA-Merker gilt er selbst als SVGA
  (0x7F00|m: Text per BIOS 03h). raw_svout setzt vesa_hw schon, bevor
  das Sichern scheitern kann; ohne 4F04h (Tseng VBE 1.2) sichert es das
  Bild trotzdem, dazu nur die Palette (`RAW_SVNOST`, DAC bei +64), den
  Modus stellt beim Zurückholen das BIOS; gfx_in stellt vor BIOS 03h
  beide Fenster auf 0 (Segmentregister 3CDh bleibt sonst stehen).
  (2) Cirrus: 4F00h/4F01h scheiterten in der Box (AX unverändert) – das
  BIOS liest dabei seine Erweiterungsregister, die VGA-Ports der Box
  sind außerhalb des Rohbetriebs gesperrt. Jetzt beantwortet der Kernel
  sie über seinen Real-Mode-Weg (`vesa_boxq` in vesa.c, `vbe_box` in
  v86.c, 512/256 Byte in den Puffer der Box, VBE-2.0-Zeiger auf
  0700h:xxxx umgerechnet). (3) Dazu für PCI-Video-BIOSe: INT 1Ah B1xxh
  lesend (`pci_svc`: 01 da, 02 Gerät, 03 Klasse, 08–0A lesen, 0B–0D
  schreiben nur bestätigt) und CF8h/CFCh lesend (`pci_cfg`/`pci_pin`)
  über die Busdienste. Die ISA-GD5434 von 86Box bleibt auf dem P3B-F im
  Video-BIOS hängen (86Box-Kombination, nicht AT-DOS).
  Grafik-Box mit wenig Speicher (vom Nutzer gemeldet: Digger auf dem
  386SX mit 2 MB – Ton ja, Bild nein, „hängt in der Konsole“; mit 4 MB
  läuft es): vio_setgfx(RAWGFX) holte den 324-KB-Puffer gleich beim
  Umschalten, scheiterte das, blieb die Box im Text und der Moduswechsel
  wurde nur nachgebildet. Jetzt geht Rohgrafik auch ohne Puffer (direkt
  auf der Karte); `gfx_out` holt ihn erst beim Wegschalten (`raw_init`),
  fehlt der Platz dann, ist nur das Bild verloren (gfx_plane 2) und
  `gfx_in` stellt beim Zurückkommen den zuletzt gesetzten BIOS-Modus ein
  (`vio_raw_mode` aus vga_allow, ses[].vmode; vesa_bios nimmt unter 100h
  INT 10h 00h). In QEMU isapc 2 MB: BGTEST per START läuft, Alt+Esc zu
  CMD (Text sauber, 196 KB frei), zurück – Modus 13h, Bild leer; mit
  16 MB Bild wie vorher zurück. Dabei behoben: `rm_call` nahm `intno`
  aus dem Aufrufer, die meisten ließen es ungesetzt (Stack) – stand dort
  15h, wäre ein Video-Aufruf an APM gegangen; jetzt Merker `rm_apm`.
  IDE.SYS `/DMA` am PIIX4 in 86Box geprüft (Testbau, der den BIOS-Modus
  übergeht): beide Platten „UDMA 2“, XCOPY C:->D:, COMP gleich, CHKDSK
  nach hartem Abbruch sauber.
  Entscheidung des Nutzers (Start von DOS-Programmen aus CMD.EXE):
  **wie NT in derselben Sitzung** – DOS-`.EXE`/`.COM`/`.BAT` und
  `COMMAND.COM` laufen synchron in einer Box (Vollbild, danach zurück zum
  Prompt, Text bleibt stehen, ERRORLEVEL kommt an; Stapeldateien laufen
  der Reihe nach). Eigene Sitzung mit `START`. Der OS/2-Weg (jedes
  DOS-Programm in neuer Sitzung) soll per CONFIG.SYS zuschaltbar werden,
  z. B. `DOSSTART=SESSION`. Später: Box je Sitzung offen halten und
  wiederverwenden wie NTVDM (spart den FreeDOS-Start).
- Maus in der DOS-Box (Wunsch des Nutzers: MSD von MS-DOS fand keine;
  in QEMU mit `-serial msmouse` + `MOUSE.SYS /COM1` und einem eigenen
  .COM geprüft: Reset FFFFh/3 Tasten, 24h 8.05, Position, Klickzähler,
  Rückruf mit Maske 7, Zeiger an der richtigen Zelle; danach gehört die
  Maus wieder der Konsole): v86.c `mou33` (INT 33h über svc), Zustand je
  Box in ihrer Stummelseite F000:0B00 (`MOU_ST`, Arbeitskopie `mo`,
  DGROUP ist voll). Reset -> `vio_mou_open` (die Sitzungsmaus gehört der
  Box). Bewegung: vio.c zählt für eine Sitzung mit Maus-Besitzer die
  ungekürzten Mickeys mit (`mou_adx/ady`, `vio_mou_delta`), die Box
  rechnet Position (Mickeys je 8 Punkte, Vorgabe 8/16), Grenzen und
  Zähler selbst; Tasten aus der Ereignisschlange (`vio_mou_read`). Text:
  Zeiger des Kernels an der Zelle der Box (`vio_mou_pos`), Koordinaten
  wie Microsoft (640 × Zeilen·8, Zelle 8×8). Rückruf 0Ch/14h: nur aus
  `v86_exc` (V86, IF an, inject hat nichts zugestellt) – `mou_cb` legt
  FLAGS/CS/IP + AX..ES auf den Stapel der Box, RETF nach F000:0570
  „ARPL E7h“ -> `mou_ret`. Lehre: FreeDOS legt INT 33h auf ein bloßes
  IRET – `mou_off` (INT E0h 00h, Programmstart) setzt den Vektor dann
  auf den Stummel zurück und gibt die Maus frei; v86_park ebenso.
  Vom Nutzer in 86Box (386) bestätigt: MSD von MS-DOS zeigt Treiber
  Microsoft 8.05, PS/2, IRQ 12, 3 Tasten; „Mouse Hardware: Not
  Detected“ (MSD prüft die Hardware selbst – nur Anzeige).
  Offen: Zeiger in Grafikmodi (RAWGFX), 15h–17h (Zustand sichern) nur
  Größe 0.
  Rückruf für DPMI-Programme im PM erledigt (in QEMU mit MCB.COM geprüft
  – 16-Bit-DPMI, 0303h-Callback, INT 33h 0Ch über 0300h mit Maske 7Fh,
  dann 5 s rein im PM ohne INT, Maus per `-serial msmouse` bewegt und
  geklickt, Anzahl als ERRORLEVEL: neuer Kernel ≥ 3, alter 0; DOOM 1.9
  per START mit Alt+Esc unverändert): Extender melden eine Real-Mode-
  Adresse an (0303h), mou_cb lief aber nur aus V86 – im PM kam nie ein
  Rückruf. Jetzt `mou_pmtick` am Ende von dp_hwint (nach jedem PM-Trap
  und aus v86_tick): steht ein Ereignis an, IRET-Rahmen auf den Stapel
  des Programms und weiter beim Stummel F000:0578 `MOU_PM` „HLT; IRET(D)“
  (in dp_switch geschrieben, mo.incb = 1); dessen Falle `mou_pmcb`
  sichert den PM-Stand (`ctx_push`, neuer Typ `CT_MOU`), setzt AX–DI wie
  mou_cb und ruft den Rückruf per `rm_go` (RETF nach DP_BACK); dp_back
  stellt bei CT_MOU alle Register und Flags des PM her und löscht incb,
  das IRET des Stummels kehrt ins Programm zurück. INT 33h 0Ch/14h, die
  aus dem PM ohne Übersetzung kommen (ES = Host-Bereich nach dp_reflect),
  setzen keinen Rückruf (`mou_pmseg`) – ES:DX wäre keine Real-Mode-
  Adresse. Programme auf A:/B: in der Box gingen schon (BOX_DRIVES, in
  QEMU nachgeprüft: `a:hallo` aus CMD, `command /c dir a:`).
  24h nach der echten Maus (Wunsch des Nutzers; in QEMU geprüft: PS/2
  0400h, `/COM1` mit `-serial msmouse` 0204h): DH_MOUREG BL = Tasten,
  BH = Art wie INT 33h (1 Bus, 2 seriell, 3 InPort, 4 PS/2), CX = IRQ
  -> vio.c `mou_kind`/`mou_irqn`; PS/2 meldet IRQ 0 wie Microsoft.
  MSD von AT-DOS aufgehübscht (Wunsch des Nutzers, in QEMU geprüft):
  OK-Knopf in eigener Zeile statt auf dem Rahmen, Fenster auf die
  Bildschirmhöhe begrenzt, lange Werte (PATH) umbrechen nach `;`/` ` in
  Folgezeilen (`line`, Puffer 264 Byte), Mauszeiger erst nach der
  ersten Bewegung (der vermeintliche „Cursorblock“ war der Zeiger in
  der Bildmitte), Maus-Seite zeigt Anschluss (PS/2, COMn, Busmaus-Port)
  und IRQ aus der Belegungsliste (DosBusInfo).
  Alt in MSD 2.11 (MS-DOS 6.22) wirkungslos (Nutzer): INT 16h 02h gab
  die Bits des Kernels (KBDSHIFT_*: 1 Shift, 2 Strg, 4 Alt) statt des
  BIOS-Formats zurück (2 Shift links, 4 Strg, 8 Alt) – Alt kam als Strg
  an; 0417h/0418h blieben ungepflegt. Jetzt `bios_shift` (v86.c): Bits
  wie das BIOS, Sperrtasten bleiben, schreibt 0417h/0418h, auch bei
  jedem inject im Vordergrund; 12h liefert 0418h-Bits in AH. In QEMU mit
  SH.COM geprüft (Alt 0808, Strg 0404, Shift 0202).
  Mausklicks in MSD 2.11 gingen auf dem P3B-F nicht (MSD.EXE aus
  archive.org „msdos-622“, nur zum Testen): MSD ruft nach dem Start nur
  0/0Ah/0Ch/24h/26h/7/8/1/3 und lebt dann allein vom Rückruf; seine
  Warteschleife enthält kein INT, mit VME fallen CLI/STI nicht mehr –
  die Box kam nur noch über den Takt in den Kernel, und v86_tick stellte
  Interrupts zu (Tasten über INT 9), aber keinen Maus-Rückruf (mou_cb
  braucht den vollen Registerrahmen von v86_exc). Jetzt `mou_tick`: steht
  ein Ereignis für den Rückruf an, lenkt v86_tick die Box wie bei einem
  Interrupt auf den Stummel F000:0574 „ARPL E8h; IRET“ (`MOU_TICK`), dessen
  Falle mou_cb(f, t, 1) ruft. In QEMU geprüft, auch mit testweise
  abgeschaltetem Weg über v86_exc (nur Takt): Klick auf „Windows…“
  öffnet das Fenster; seriell und PS/2.
  Vom Nutzer auf dem P3B-F bestätigt: Klicks und Alt in MSD 2.11 gehen.
- **AUTOEXEC.BAT in der DOS-Box** (Wunsch des Nutzers, 20.11.2026, wie
  auf 5.x für die Kompatibilitätsbox: Word legt seinen PATH in der
  AUTOEXEC.BAT an): BOXSHELL `ab_merge` nach build_env (einmal beim Start
  der Box) liest X:\AUTOEXEC.BAT (bis 4 KB, Arbeitsblock per 48h) und
  übernimmt PATH/SET/PROMPT in eine eigene Umgebung (`abseg`, @ vorn,
  %NAME% und %%, PATH groß und ohne doppelte Teile, SET COMSPEC nicht).
  Die bekommen direkt gestartete Programme und COMMAND.COM ohne /K (DOS 5);
  mit `/K X:\AUTOEXEC.BAT` (FreeDOS interaktiv) wie bisher envbuf, sonst
  stünde alles doppelt. Die Hilfsroutinen liegen hinter stack_top (`menv`,
  go_high kopiert bis `trans_end`), danach steht dort die Umgebung und
  BOXSHELL kürzt sich darauf – Kosten 192 Byte Code + Größe der Umgebung.
  BLASTER bleibt die virtuelle Karte. Lehre (wie RBSHELL): nach Dateizugriff
  über den Redirector gilt ES nicht mehr (rd_cache). In QEMU (FreeDOS
  direkt und interaktiv, IBM DOS 5 per MKDOSIMG) und 86Box 386DX/40
  geprüft.
- **Lotus Works 3.0 in der DOS-Box** (vom Nutzer gemeldet, 18.11.2026:
  INSTALL von Diskette meldete „Error loading LW.LLD file“; Abbild
  von winworldpc, nur zum Testen, nicht im Repository). Fünf Abweichungen
  von MS-DOS/BIOS gefunden, Vergleich mit reinem FreeDOS in QEMU und dem
  FreeDOS-Kern (fatdir.c): (1) INSTALL öffnet `LW .LLD` – DOS denkt in
  8+3-Feldern, Leerzeichen vor Punkt/Trenner/Ende fallen weg (redir.c
  `get_fn`). (2) INT 16h AH=05h (Taste ablegen) fehlte – INSTALL legt FFFFh
  ab und wartet mit AH=11h darauf; jetzt Tastaturpuffer der Box im BIOS-
  Datenbereich (41Ah/41Ch, Grenzen 480h/482h, beim Anlegen leer), `key()`
  nimmt ihn zuerst und liefert `long` (FFFFh ist eine Taste, -1L keine).
  (3) INT 10h AH=1Bh (Zustand, 64 Byte nach ES:DI, Tabelle bei F000:0880)
  fehlte – INSTALL nahm Modus 7 und teilte durch 0. (4) INSTALL liest
  Tasten direkt aus dem BIOS-Puffer und kettet seinen INT 9 an den des
  BIOS: der Stummel-INT-9 und inject (INT 9 nicht umgebogen) legen die
  Tasten des Kernels jetzt dort ab (`kb_pump`). (5) FINDFIRST ohne Treffer
  gab 02h statt 12h (FreeDOS fatdir.c, MS-DOS) – INSTALL hielt das für
  einen Lesefehler. (6) INT 21h 36h über den Redirector meldete die
  Sektor- statt der Clusterzahl; INSTALL wählt die Diskettenaufteilung
  aus INSDSK23.RI nach genau diesem Wert (1,2 MB = 2371 Cluster) und
  verlangte sonst eine Datei der 360-KB-Aufteilung. Jetzt `fat_geom`
  (fat.c) mit echter Clustergröße/-zahl. In QEMU geprüft (alle drei
  Disketten, Geräteeinstellung, Schriften, LW startet; DOOM 1.9 Timedemo
  und Digger mit Tasten danach unverändert, keine verirrten Tasten in
  CMD) und in 86Box (386DX/40, 4 MB, 5,25"-Laufwerk A:): Übertragung aller
  drei Disketten mit Wechsel. Lehre: Programme der Zeit prüfen genaue
  Werte (Clusterzahl, Fehlercode 12h) und lesen BIOS-Daten direkt – die
  FreeDOS-Quellen (/home/user/fdos) und MS-DOS 4.0 als Nachschlagewerk
  zuerst ansehen (Hinweis des Nutzers). 86Box-Monitor liest Befehle nur
  von einem Terminal: `script -qfc` um 86Box (run86t.sh).
- **Vergleichstest BIOSCMP** (Wunsch des Nutzers, 18.11.2026: „das BIOS
  komplett durchgehen“, abgestimmt: Vergleichstest + Bestandsliste):
  `tools/bioscmp.asm` (8086, `\DEMO\BIOSCMP.COM`) + `tools/bioscmp.sh`
  (QEMU: FreeDOS direkt gegen Box, `diff`; `rbox` für 5.x über den
  QEMU-Monitor eingetippt), Liste und Funde in `docs/BOX-BIOS.md`. In
  86Box von Hand: Platte mit einem Ketten-MBR, der den Startsektor der
  Diskette lädt (das AMI-BIOS des 386 startet sonst von C:), FreeDOS-
  Diskette als Bezug; SCAT ohne Festplatte im BIOS: beide Läufe auf B:.
  Behoben (6.x redir.c/v86.c, fat.c `IFS_F_TIME`/`IFS_F_ATTR` über
  kernel.c `kf_hmeta`, 5.x rbox_redir.c mit Pfad je Handle): Datum aus
  5701h und Attribut beim Anlegen gingen beim Schließen verloren, 5Bh
  überschrieb (FreeDOS schickt 1117h mit Attribut | 100h), Fehlercodes
  03h/05h/10h, INT 1Eh zeigte auf Code und die Tabelle bei F000:0800 war
  um ein Byte verschoben (alter Fehler), INT 10h/13h/14h/15h/16h/17h-
  Lücken. Geprüft: QEMU 6.x/5.x, 86Box 386DX/40 (6.x) und SCAT (5.x);
  Word 5.5 und Lotus Works danach in QEMU wie vorher, Word-Dateien
  behalten ihr Datum (1991). Lehre: SeaVGABIOS ist kein Maßstab (INT 10h
  1Bh Zeilen 24 statt 25) – mehrere echte BIOSe vergleichen. Offen
  (Entscheidung des Nutzers, s. Liste): zweimal schreibend öffnen,
  Laufwerke als „fern“ (4409h). Drucken aus der Box danach erledigt
  (Vorschlag des Nutzers: Dateidrucker in 86Box): v86.c `lpt_out` –
  INT 17h 00h über FAPI OPEN/WRITE auf `LPTn` im Task der Box (Handle
  `lpt_h[t]` bis zum Ende der Box), Status 90h/30h; in QEMU
  (`-parallel file:`) und 86Box 386DX/40 (`lpt1_device = text_prt` in
  `[Ports (COM & LPT)]`, Ausgabe in `printer\` des VM-Ordners) geprüft.
  VBE-Abfrage 4F00h in der Box (vom Nutzer gemeldet, 19.11.2026: MSD 2.11
  brach bei „MSD is examining your system“ ab, #UD bei 0000:0043, auch
  mit FreeDOS; per git bisect auf 791fe04 zurückgeführt): `vbe_box`
  schrieb immer 512 Byte zurück – nur mit „VBE2“ vorn im Puffer sind es
  512, sonst 256 (MSD legt 256 an, der Rest traf seine Daten). In QEMU
  und 86Box (P3B-F, ET4000/W32p: Video-Seite zeigt VESA 1.02) geprüft.
  Platz: `redir.c` nach KTEXT4 (K4MODS, nur ferne Aufrufe – dmpobj),
  KTEXT3 danach 58.741 Byte. BIOSCMP liegt auch auf Diskette 2
  (\DEMO, DEMOFILES) zum Testen unter MS-DOS.
  SHARE danach (Wunsch des Nutzers, „SHARE als Stub“): im Redirector
  (redir.c `sh[NTASK][12]`/`lk[NTASK][4]`, DGROUP danach 64.872 Byte –
  ~660 frei!; 5.x rbox_redir.c `sh[16]`/`lk[8]`): gleiche Datei (Hash
  des vollen Pfads) -> gleicher Kernel-Handle, SFT+0Bh = E000h | Platz;
  wird ein lesend geteilter Handle zum Schreiben gebraucht, schließt und
  öffnet ihn der Redirector neu (RW); Freigabe-Zähler rd/wr/dr/dw aus dem
  Modus im SFT (+2), Sperren über 110Ah (FreeDOS: BL = entsperren, DS:DX
  -> Stelle/Länge, CX = 1). BOXSHELL/RBSHELL: INT 2Fh 1000h -> FFh,
  10A0h–10A6h -> 0 (FreeDOS fragt sie dann für lokale Dateien).
  Tabellen leert redir_sda (Start der Box). Geprüft in QEMU (BIOSCMP
  6.x/5.x: 20h bei Konflikt, Größe über zwei Handles, Sperren 0/21h),
  Word 5.5 danach wieder vollständig installiert. Reine Programmlogik –
  kein 86Box-Lauf.
  Bezug MS-DOS 6.22 (vom Nutzer, mit und ohne SHARE):
  `docs/bioscmp/msdos622*.txt`; daraus übernommen: Freigabekonflikt beim
  Öffnen 05h statt 20h (beide Linien). FreeDOS-Abweichung gefunden: FCB-
  Suche mit normalem FCB findet versteckte Dateien (fcbfns.c `wAttr =
  D_ALL`) – offen (Kern neu bauen).
  Danach (Entscheidung des Nutzers, „FCB-Fehler beheben und LW als lokal
  melden“): FreeDOS-Kern beider Linien neu gebaut mit
  `freedos/patches/fcb-search.patch` (normales FCB sucht mit Attribut 0
  statt D_ALL; tools/freedos.sh wendet ihn an, README.txt nennt es).
  BOXSHELL/RBSHELL fangen die Laufwerks-IOCTL (4408h/4409h/440Ah/440Dh
  60h/66h/46h/440Eh/440Fh/6900h/6901h) für AT-DOS-Laufwerke ab, Werte
  vom Kernel (6.x INT E0h 21h -> redir.c `redir_dinfo`; 5.x INT E0h 18h
  -> RBOX `dinfo` – 20h–25h ist dort XMS von RBHMA und geht am Programm
  vorbei an den Kernel!). Geprüft: BIOSCMP in QEMU (6.x/5.x) und 86Box
  386DX/40 (6.x, zweimal gleich) und SCAT (5.x, Diskette B: als Wechsel-
  medium FAT12) – DOS-Teil gleich MS-DOS 6.22 bis auf Version, Box-eigene
  Treiber und Kleinigkeiten von FreeDOS (59h-Klasse, 5Ah-Länge); Word 5.5
  in QEMU vollständig. Ein automatischer Lauf auf dem 386 endete einmal
  mit „Stapelverarbeitung abbrechen“ ohne Ergebnis, zweimal danach nicht
  – Ursache offen (vermutlich das F1 gegen die CMOS-Meldung, das in die
  Box ging).
  Platz danach (Wunsch des Nutzers, „Kernel freischaufeln“): die Tabellen
  je Box des Redirectors (Suchverzeichnisse 2,5 KB, SHARE 1,9 KB) liegen
  in einem Kernelsegment für alle Boxen (`struct rbx`, `RBX(t)`, angelegt
  in redir_sda beim ersten Start einer Box; ohne Platz ist der Redirector
  aus), Pfade für FAPI über `fn_dir` (Kontext). DGROUP 64.872 -> 60.502
  Byte. Weitere Kandidaten in v86.c: `dp_mem` 1,5 KB, `sb_buf` 1 KB,
  `xh`/`dp_patch` je 768 Byte.
- **SSH und SFTP** (Wunsch des Nutzers, 20.11.2026, 6.3 auf `main`):
  `apps/ssh.c` (Transport/Anmeldung/Kanal, eine Verbindung), `apps/vt.h`
  (xterm-Teilmenge in den LVB), `apps/ed25519.c` (Prüfung nach RFC 8032,
  fe_* aus crypto.c exportiert; auf dem Rechner gegen Python geprüft),
  `gcm_keyl` (AES-256-GCM). Puffer je 8 KB (`SSH_MAXDATA`, DGROUP: SSH
  60 KB, SFTP knapp 64 KB). Testserver: paramiko im Scratchpad
  (`/tmp/claude-0/sshd/srv.py`, Benutzer test/Geheim123!, Optionen hk=/ci=/
  mac=/kbd) – ein Systembenutzer + sshd war hier nicht erlaubt. In QEMU
  geprüft: ed25519+aes128-gcm (Shell, Farben, exec), ecdsa+aes256-gcm,
  rsa-sha2-512+aes128-ctr+etm, rsa-sha2-256+aes256-ctr+hmac; Fingerabdruck
  gleich `ssh-keygen -lf`. SFTP (Befehlsdatei mit ls, get, put, mkdir,
  mget, rename, chmod, rm, !dir) in QEMU, Dateien MD5-gleich. 86Box P3B-F
  (RTL8139, SLiRP): Anmeldung, `top` im Terminal, SFTP 300 KB in 2,6 s
  (~107 KB/s je Richtung). Dabei gefunden (Mitschnitt per QEMU
  filter-dump + dpkt): `get()` wartete nach Kanaldaten bis zur Frist
  (500 ms je SFTP-Anfrage, 7 KB/s) – kehrt jetzt nach Daten/Fenster
  zurück. Offen: Ed25519-Zeit auf 286/386, echtes OpenSSH, Umlaute über
  die Tastatur, mehrere SFTP-Anfragen gleichzeitig.
- **Prozessor in der Box** (vom Nutzer gemeldet, 20.11.2026: MSD nannte
  auf dem P3B-F „80386“): v86.c POPFD warf das obere Flag-Wort weg – AC/ID
  ließen sich nie umschalten. Jetzt gehen AC (Bit 18) und ID (Bit 21) in
  die echten EFLAGS (der 386 hält AC bei 0, CR0.AM ist aus). Geprüft QEMU
  486/Pentium/Pentium II, 86Box P3B-F und 386DX/40; Einzelheiten in
  `docs/BOX-BIOS.md`. CheckIt bringt 86Box auf dem Mac (ARM64-Dynarec,
  „alloc_reg … version“) zum Absturz – Fehler in 86Box, in Build 11050
  behoben (vom Nutzer bestätigt).
- **CheckIt Pro 1.11 in der DOS-Box** (Upload des Nutzers, 19.11.2026,
  „zum Ausreizen der DOS-Emulation“; nur zum Testen, nicht im
  Repository): Funde und Ergebnis in `docs/BOX-BIOS.md`. Behoben: fat.c
  nimmt Bootsektoren ohne 55AAh mit Sprung EBh/E9h (beide Linien;
  DUPLICAT-Disketten); v86.c `monitor` 0F 20–23 (MOV r32,CRn/DRn lesen,
  Schreiben verworfen), 0F 06/08/09 ohne Wirkung; `rom_skip` (Befehl
  bei Schreibfehler auf Seite F0 decodieren und überspringen); `lpt_reg`/
  `com_reg` (virtuelle LPT-/8250-Register je Box, Basis aus dem BDA,
  Ausgabe über `lpt_out` = FAPI LPTn/COMn); CMOS-Kopie `cmos_ov` (ab 0Eh,
  01h/03h/05h, 0Bh); INT 1Ah 06h/07h (`alrm`, INT 4Ah aus inject);
  `vimr2`/`picw` (zweiter PIC, ICW-Folgen); 0417h nur bei Änderung
  (`shf_last`); `account` stellt 46Ch nach mehr als 1 s Pause aus der
  Echtzeituhr. Absturzmeldung der Box zeigt jetzt 8 Befehlsbytes bei
  CS:IP (`trc_code`) – so war `0F 20 C0` sofort zu sehen. Geprüft: QEMU
  und 86Box 386DX/40 (SYSINFO, Platinen-, Port-, Drucker-, Speicher-,
  Videotest), BIOSCMP unverändert, DOOM 1.9 Timedemo. Lehre: SYSINFO.EXE
  ist gepackt – Befehle nur zur Laufzeit lesbar (Spur über Port E9h mit
  Codebytes).
  Danach DOOM-Effekte kaputt (vom Nutzer gemeldet: „hängt im Echo, dann
  nichts“, Musik heil): DOS/4GW unterscheidet bei Vektor 08h–0Fh Hard-
  ware-IRQ und Ausnahme über OCW3 0Bh + ISR lesen an 20h/A0h. Port 20h
  lieferte immer 00h; vorher rettete es das FFh von A0h (Port gab es
  nicht), mit 00h dort hielt DOS/4GW den SB-IRQ nicht mehr für einen.
  Jetzt OCW3 nachgebildet (`pic_isr`: 20h liest danach `visr`, IRR = 0;
  A0h 00h, kein zweiter PIC), Maske A1h beginnt mit FFh. Gefunden per
  Halbierung des Commits mit `-timedemo demo1` und WAV-Mitschnitt (gute
  Läufe haben leise Abschnitte, kaputte einen Dauerbrei; Lehre: zwei
  QEMU gleichzeitig verfälschten einzelne Läufe – nur Ergebnisse aus
  wiederholten Läufen zählen). Geprüft: QEMU (2 Läufe), 86Box DX4-100.
  Vom Nutzer in 86Box bestätigt (19.11.2026): DOOM mit Effekten,
  Kurztest mit ein paar Schüssen.
  Zweiter Durchgang mit allen Menüs und MS-DOS 6.22 des Nutzers als
  Bezug (86Box 386, Ketten-MBR, Abbild als 1,2-MB-Kopie – CMOS sagt 5¼"):
  BOXSHELL setzt COMSPEC (fehlte bei direkt gestarteten Programmen),
  INT 15h C0h übernimmt Modell/Untermodell/Revision von F000:E6F5,
  LPT bidirektional, COM 2400 Baud, BREAK=OFF in freedos/CONFIG.SYS,
  MSCDEX 1501h mit Treiberkopf bei F000:0AE0. Der Koprozessorfehler
  tritt unter MS-DOS auf derselben VM genauso auf (86Box). Lehre: in
  SYSINFO öffnet Esc wieder das zuletzt benutzte Menü – Tastenfolgen
  dort enden sonst auf „Exit to DOS“.
  NumLock (Wunsch des Nutzers, 19.11.2026): kbd.c kannte keine Num-
  Taste – Ziffernblock gab immer Pfeile, `-`/`+`/`/` fehlten, Pause
  (E1 1D 45) setzte Strg. Jetzt `num` (Start aus 0040:0017 Bit 5 im
  Real Mode, start.asm `bios_kbf`), 45h schaltet, Ziffern bei NumLock
  ungleich Umschalt, Dezimalzeichen `,` bei GR/SP/DK/NO/SV/PL (`kp_dec`),
  E1-Folge übersprungen; KbdShift meldet `KBDSHIFT_NUM`/`_CAPS` (20h/
  40h wie BIOS), bios_shift schreibt sie in 0417h der Box. In QEMU (SeaBIOS: aus) und 86Box 386 (AMI: an,
  Box `20`, nach Num `00`) geprüft.
  Tastatur-LEDs (Wunsch des Nutzers, 23.11.2026): kbd.c `led_go` schickt
  bei Num/Feststell/Rollen ED + Wert (Bit 0 Rollen, 1 Num, 2 Feststell);
  die Antworten FA/FE fängt `led_ack` am Anfang von kbd_irq ab (gehen nicht
  an die Box), FE = nochmal (bis 3), ohne Antwort gilt der Auftrag nach
  0,5 s als erledigt; Tasten während des Auftrags -> danach nochmal
  (`led_more`). Feststell/Rollen beim Start aus 0040:0017 (die LEDs stehen
  schon so), `KBDSHIFT_SCROLL` 10h, bios_shift trägt Bit 4 in die Box.
  Geprüft: QEMU (`-trace ps2_set_ledstate`: 2, 6, 7, 3) und 86Box 386
  (Tasten danach normal).
  Dritter Durchgang mit MSCDEX 2.23 des Nutzers (ASPI4DOS /P334, ASPICD):
  CD-Laufwerke der Box haben jetzt eine CDS wie MSCDEX (`\\X.\A.`,
  C080h, Offset 7; BOXSHELL `cds_sync` fragt INT E0h 200Bh), redir.c
  `get_fn` macht daraus `X:\…`, 0Ch liest den Buchstaben an Stelle 2 und
  meldet für CDs 0 frei und die Größe aus dem PVD (`cd_size`). CheckIt
  nennt das CD auch unter MS-DOS „Network“. Testfalle: mtools verweigert
  ein Abbild, dessen FAT16-Sauber-Bit gelöscht ist („Error reading FAT“)
  – `MTOOLS_SKIP_CHECK=1`.
- **MS-DOS in der DOS-Box** (Wunsch des Nutzers, 19.11.2026, wie „OS/2
  für Windows“; Vorschlag des Nutzers: ein Werkzeug, mit dem man sich sein
  Abbild selbst „backt“): `MKDOSIMG Quelle: [Werkzeuge] [/N:NAME.IMG]`
  (apps/task_mkdosimg.c, nur Platte) -> `\DOS\MDOS\NAME.IMG` (seit
  20.11.2026 das kleinste Format 360/720/1.200/1.440 KB, in das die Dateien
  mit 32 KB Rand passen – Idee des Nutzers; auf 5.x hält die Box das Abbild
  im Speicher, hier spart es Platz und beide Linien legen gleiche Abbilder
  an; doscmp MS-DOS 5.0/6.22/PC DOS 2000: nur A: meldet 360 KB) + Werkzeuge
  und COMMAND.COM (COMSPEC – A: ist nach dem Start die AT-DOS-Diskette)
  in `\DOS\MDOS\NAME\`; Quelle Diskette oder Festplatte mit
  installiertem DOS (Wunsch des Nutzers), Werkzeuge ohne Angabe aus
  Quelle:\DOS (nicht auf einem Laufwerk mit ATDOS.SYS); eigener
  Startsektor `boot/mdosboot.asm` (bootcode.h `boot_md` mit BOOTMD,
  Protokoll DOS 4.0–6.22 nach MSBOOT/MSLOAD von MS-DOS 4.0); PC DOS
  gleich behandelt. `tools/doscmp.sh Diskette Name` (BIOSCMP direkt gegen
  Box, je Version) – geprüft MS-DOS 5.0/6.0/6.20/6.22, PC DOS 5.0/6.3/2000 (= 7.00 Rev. 1)
  (Startdisketten des Nutzers, nur zum Testen): DOS-Teil gleich; PC DOS ab
  6.30 4409h mit Bit 14 (BOXSHELL `a4409`); PC DOS 6.3/2000 meldete bei 6Ch „angelegt“
  als 1 – es löscht EXTOPEN_ON (SDA+2D6h) nach 112Eh nicht, der Redirector
  tut es jetzt (`ext_act`, in QEMU geprüft); DOSBOX.INI `DOS_IMAGE=` ([*], [PROG.EXE],
  [COMMAND.COM] für die Befehlszeile) -> kernel.c `load_mdos`, `box_same`
  (geparkte Box nur mit gleichem Abbild). BOXSHELL: DOS über INT 21h 30h
  BH an INT E0h 11h (BL), Umgebung selbst (MS-DOS gibt SHELL= keine),
  INT E0h 22h = Name des Abbilds. COMMAND.COM bekommt kein Verzeichnis als erstes Argument (vom Nutzer gemeldet: PROMPT/PATH fehlten unter MS-DOS 5 – mit Suchpfad erbt COMMAND.COM die Umgebung nicht, MS-DOS 4.0 INIT.ASM `CHKSRCHSPEC`), dazu `PROMPT=$P$G` (MS-DOS 5 nimmt sonst `$N$G`); in QEMU geprüft. COMMAND.COM kennt `/K` erst ab DOS 6.0 – bei DOS 5 startet BOXSHELL interaktiv ohne `/K X:\AUTOEXEC.BAT` (`nok`; sonst ging die Umgebung wieder verloren; in QEMU mit MS-DOS 5 und vorhandener AUTOEXEC.BAT geprüft). redir.c `ms_dos[t]`: `\` am Pfadende,
  REN mit Platzhaltern (`ren_wild`), FCB (sf_mode Bit 15 bleibt, sf_PID
  setzen), 6Ch-Aktion in CX des Aufrufers (SDA+264h/266h). v86.c
  `xms_snap`: CMOS, XMS 08h und 4309h-Tabelle gleich während eines
  Programms. Geprüft: QEMU (MKDOSIMG aus den Disketten und aus der ZIP-
  Platte des Nutzers, XCOPY/REN/FCB/BIOSCMP), 86Box 386DX/40 4 MB ohne
  Diskette (Abbild aus Plattenabbild über LOOP, Start, DIR, MEM); FreeDOS-Box
  per bioscmp.sh unverändert. MEM von MS-DOS zeigte XMS „Verwendet“
  negativ – erledigt (21.11.2026): MEM rechnet XMS gesamt aus der
  4309h-Tabelle minus oberem Speicher (wie bei EMM386), `xms_table` trägt
  die UMBs als belegten Block ein; geprüft QEMU, 86Box DX4-100
  (docs/BOX-BIOS.md). MS-DOS-Dateien des Nutzers nur
  zum Testen, nie ins Repository. Testfalle: NASM nimmt `\` am Ende eines
  Kommentars als Zeilenfortsetzung.
- **Word 5.5 (deutsch) in der DOS-Box** (Hinweis des Nutzers, 18.11.2026;
  Abbild nur zum Testen, nicht im Repository): SETUP meldete auf der
  Thesaurus-Diskette „MACROCNV.TXT nicht richtig einlesen“. SETUP sucht
  `A:\MACROCNV.???` und setzt die Suche nach mehreren eigenen Suchen und
  Kopien (C:\WORD) mit FINDNEXT fort. Der Redirector hielt das
  Verzeichnis einer Suche nur in 4 Plätzen je Box (reihum) – FINDNEXT
  lief danach in C:\WORD weiter und meldete MACROCNV.TXT auf A:. Jetzt
  wie DOS mit dem Zustand im DTA (21 Byte, gehören dem Redirector): eine
  Suche im selben Verzeichnis nimmt denselben Platz, ein neu belegter
  Platz bekommt eine neue Generation (Byte 16), eine alte Suche endet dann
  mit „keine weiteren Dateien“ statt Falsches zu liefern; der zuletzt
  gefundene Name (Erkennung von Löschen zwischen den Schritten) steht als
  Prüfsumme in Byte 17/18 statt in einer gemeinsamen Tabelle (`slast`
  entfällt). SETUP erkennt die Disketten an der Bezeichnung (SETUP_55,
  PRINT2_55 …) – die Box meldet sie richtig. In QEMU geprüft: alle 10
  Disketten mit Wechsel, Word startet; `DEL *.*` über 80 Dateien in der
  Box, DIR. Den Einfrierer unter 5.x (Kompatibilitätsbox, Druckerdiskette
  2) betrifft das nicht – eigene Ursache, siehe 5.x.
- Taskmanager (Wunsch des Nutzers: hängende DOS-Box beenden; in QEMU
  geprüft: START DOSBOX, TASKMAN /L zeigt sie, im Vollbild Entf + J ->
  beendet): FAPI 54h DosProc (kernel.c, mit Kernelsperre) PROC_INFO
  liefert `struct fapi_proc` je Platz, PROC_KILL = `task_end` wie
  end_programs (rc 255); `proc_prot`: eigener Task, seine Aufrufer und
  die Shell der ersten Sitzung nicht. `TASKMAN.EXE` (apps/task_taskman.c):
  Vollbild mit Liste (jede Sekunde neu), Entf mit Rückfrage, `/L`, `/K n|
  Name` (auch ohne Endung); beendet Kinder zuerst (`kill_tree`).
  Vom Nutzer auf dem P3B-F bestätigt. Taste (Wunsch des Nutzers):
  Strg+Umschalt+Esc wie Windows NT (Strg+Esc wäre OS/2/Win 3.1, der
  Nutzer verwechselt es mit Alt+Esc) – kbd.c setzt `kbd_tm_req` (geht wie
  Alt+Esc nie an die Box), sched ruft `taskman_key` wie do_break, wenn
  die Kernelsperre frei ist: läuft TASKMAN, dessen Sitzung nach vorn,
  sonst X:\DOS\TASKMAN.EXE vom Startlaufwerk in neuer Sitzung. In QEMU
  mit HANG.COM (`CLI; JMP $` in der Box vorn) geprüft: Taste, Box
  beendet, CMD macht weiter. Vom Nutzer auf dem P3B-F bestätigt.
- IDE-Busmaster (Phase 5, Rest; in QEMU mit `DEVICE=IDE.SYS /DMA` geprüft:
  Start, XCOPY \DOS (64 Dateien), CHKDSK, SHUTDOWN, fsck sauber, Kopien
  gleich): drivers/ide.c `bm_find` – PCI-Klasse 01/01, Prog-IF Bit 7
  (Busmaster) und Bits 0/2 = 0 (Kompatibilitätsmodus, sonst nichts),
  BAR 4 I/O, Befehlsregister Busmaster an; `dma_xfer`: PRD-Tabelle im
  Treiber-DS (16-Byte-ausgerichtet in `prdbuf`, physisch über r->base),
  Einträge an 64-KB-Grenzen geteilt, Befehl/Status/Adresse (+0/+2/+4,
  `outl` 32 Bit), READ/WRITE DMA C8h/CAh über `issue`, Warten wie PIO
  (`wait_irq`, BSY weg und DRQ 0), dann Busmaster stoppen, Status
  Bit 1 oder ERR -> Fehler; zwei Fehlversuche -> `u->dma = 0`, PIO.
  DMA nur, wenn IDENTIFY Wort 49 Bit 8 und ein Modus eingestellt ist
  (Wort 63 Bits 8–10 oder Wort 88 Bits 8–14 bei Wort 53 Bit 2) – das macht
  das BIOS (Award auf dem P3B-F); `/DMA` stellt sonst MWDMA 2 per SET
  FEATURES ein (SeaBIOS tut es nicht, ohne /DMA bleibt QEMU bei PIO).
  `/NODMA`. CD-ROMs bleiben PIO. Vom Nutzer auf dem P3B-F bestätigt:
  „IDE-Busmaster an D800h, Einheit 0: Busmaster-DMA“ (Award stellt den
  Modus ein); CD -> IDE-Platte kopiert (744 MB, 1.054 Dateien), FC /B
  auf die 200-MB-Datei gleich, CHKDSK ohne Fehler.
  LBA48 (in QEMU geprüft: 200-GB-Platte, FAT32-Partition ab Sektor
  300.000.000 = 143 GB, vorher mit mtools beschriebene Datei gelesen,
  XCOPY \DOS hin, Inhalte gleich, fsck sauber): IDENTIFY Wort 83 Bit
  10 + Wort 100–103 (`u->lba48` nur über 0FFFFFFFh Sektoren, über
  2^32 gekappt – der Kernel zählt 32 Bit, also bis 2 TB). `issue`
  nimmt die EXT-Befehle (24h/34h/25h/35h) nur, wenn der Auftrag über die
  28-Bit-Grenze reicht; Register doppelt, hohe Bytes zuerst. Start-
  meldung ab 64 GB in GB („(LBA48)“).
  UDMA selbst einstellen (`/DMA`, nur wenn das BIOS keinen Modus gesetzt
  hat): am Intel PIIX4 (8086:7111, `bm_piix4`) UDMA 0–2 – SET FEATURES
  03h mit 40h+n (`set_xfer`, früher set_mwdma2) und Chipsatz: 48h Bit
  Kanal·2+Platte (UDMACTL), 4Ah Feld bei Kanal·8 + Platte·4 (UDMATIM);
  sonst Multiword-DMA 2 wie bisher. Ohne Chipsatz-Umstellung liefe die
  Platte in UDMA und der PIIX im alten Takt – deshalb nur dieser
  Controller. Startmeldung nennt den Modus (`u->mode` aus Wort 88/63,
  auch wenn das BIOS ihn gesetzt hat). In QEMU (PIIX3) nur der Weg
  Multiword-DMA 2 geprüft (XCOPY, fsck sauber); UDMA am PIIX4 nur in
  86Box mit abgeschaltetem DMA im BIOS prüfbar.
  EJECT (in QEMU geprüft: CD am IDE und Wechselplatte `scsi-hd,
  removable=on` am lsi53c895a – `info block` zeigt danach „tray open“,
  DIR meldet „keine CD/kein Medium eingelegt“, nach `change` wieder da,
  vorher geschriebene Datei erhalten; C: abgelehnt): Treiberbefehl
  `DRV_EJECT` (6): NCR8XX/AHA154X/NCR5380 PREVENT ALLOW (1Eh, 0), dann
  START STOP UNIT (1Bh, Byte 4 = 02h), `chg` gesetzt; IDE.SYS dasselbe als
  ATAPI-Paket (nur CDs). FAPI 55h `DosEject` (kernel.c): nur Wechsel-
  platten und CDs, FAPI_ERR_INUSE bei offenen Dateien, vol_lock, dann
  `blk_eject` (Cache des Geräts weg, blk_nm/blk_chg), FAT-Volumes neu
  einhängen (das CD-Modul prüft selbst – vol_reset machte daraus
  „Ungültiges Laufwerk“). `EJECT.EXE` (apps/task_eject.c).
  Nummer 57h (vorher 55h – das ist in 5.1/5.2 `FAPI_RBOX`; Nummern
  bleiben über beide Linien eindeutig, damit ein Programm der anderen
  Linie nie eine fremde Funktion trifft).
  NCR synchron/Wide: geprüft und zurückgestellt (12.11.2026) – 86Box und
  QEMU beantworten SDTR immer mit Offset 0 (asynchron, scsi_ncr53c8xx.c
  `ncr53c8xx_do_sdtr(dev, arg, 0x00)`), Wide nur am 875 mit „wide“, und
  die Emulation wird dadurch nicht schneller. Erst mit echter Hardware.
- APM (Phase 5, Rest; in QEMU geprüft: SHUTDOWN /NOW schaltet aus, QEMU
  endet, fsck sauber; mit `APM=OFF` die alte Meldung; VESA unverändert):
  Ausschalten über die Real-Mode-Schnittstelle des APM-BIOS wie POWER.EXE
  (statt der 16-Bit-PM-Schnittstelle – der Rechner geht ohnehin aus) –
  derselbe Ausflug wie für das Video-BIOS: `struct rmregs` hat `intno`
  (rm_call setzt 10h, außer 15h), start.asm wählt per [RMR+20] INT 10h
  oder 15h. vesa.c `apm_off`: 5300h (BX = 'PM'), 5301h verbinden, 530Eh
  Version 1.2/1.1, 5308h an, 5307h BX = 1 CX = 3; kehrt nur bei Fehler
  zurück. system_down ruft es nach allem Schreiben, nicht bei Neustart.
  CONFIG.SYS `APM=OFF` (`apm_none`). SeaBIOS schaltet dabei per ACPI ab.
  Vom Nutzer auf dem P3B-F in 86Box bestätigt: SHUTDOWN schaltet aus
  (das 86Box-Fenster schließt sich).
  Ausschalten über ACPI (17.11.2026; Anlass: in Proxmox/KVM blieb
  POWEROFF über das APM von SeaBIOS hängen – q35 11.1/8.0 und i440fx
  8.2, nicht nachstellbar ohne KVM): vesa.c `acpi_off` vor apm_off,
  ohne Real-Mode-Ausflug. RSDP im ersten KB der EBDA bzw. E0000h–FFFFFh
  (Prüfsumme), RSDT -> FADT („FACP“): PM1a/PM1b_CNT (+64/+68, bei 0
  X_PM1a_CNT +176, nur I/O), SMI_CMD +48, ACPI_ENABLE +52, DSDT +40; in
  der DSDT NameOp „_S5_“ (auch \_S5_), PackageOp, PkgLength, Elemente
  (BytePrefix 0Ah, Zero/One). SCI_EN aus -> ACPI_ENABLE an SMI_CMD (bis
  3 s warten), dann SLP_TYP << 10 | 2000h an PM1a/PM1b, 1 s warten,
  sonst weiter mit APM. Gelesen über SCRATCH, über 1 MB immer über
  pg_win (die Tabellen liegen hinter dem RAM – über den Alias gab es
  #PF); unter 1 MB nicht über pg_win (win_first 0 heißt dort „leer“,
  Seite 0 würde nie eingeblendet). CONFIG.SYS `ACPI=OFF` (apm_none Bit
  1) nimmt nur APM, `APM=OFF` schaltet gar nicht aus. In QEMU geprüft:
  ACPI allein (APM testweise aus) und mit Rückfall bei i440fx/q35 mit
  16 MB, 2 GB, 3,5 GB, jeweils aus. isapc (kein ACPI) hängt wie vorher
  im APM von SeaBIOS (es hält ohne PM1a-Port an) – Eigenheit des BIOS.
  Vom Nutzer in Proxmox (KVM) bestätigt (17.11.2026): POWEROFF schaltet
  i440fx und q35 (je Version 11) ohne APM=OFF aus.
  Anzeige in MSD erledigt (in QEMU geprüft: „APM: 1.2 (SHUTDOWN
  schaltet aus)“): `apm_ver` (vesa.c, 5300h über rm_call) legt die
  Version ins bisher freie Byte `fapi_sysinfo.rsv` (12h = 1.2, Bit 7 =
  APM=OFF) – Strukturgröße unverändert, alte Programme passen.
  Leerlauf über APM (CPU Idle 5305h) geprüft und zurückgestellt
  (12.11.2026): der Kernel erreicht das APM-BIOS nur per Real-Mode-
  Ausflug (PIC gesperrt, Paging aus) – je Leerlauf viel teurer als das
  HLT, das der Scheduler schon macht, und Interrupts warteten so lange.
  Billig ginge es nur über die 16-Bit-PM-Schnittstelle (5302h, eigene
  Code-/Datendeskriptoren), deren BIOS-Code aber den Selektor 40h als
  BIOS-Datenbereich annehmen darf – bei uns ist 40h SCRATCH2. Wirkung
  hätte es nur auf echten Notebooks (Takt drosseln), in 86Box/QEMU
  keine.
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
    eines Tasks in einer Operation setzt kill_req. end_programs wartet,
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
- Testplan DOS 6.0 (bis Phase 2; ab Phase 3 siehe „Testmaschinen 6.0“
  oben): Messmaschine 386SX mit 2 MB in 86Box, sonst gleiche
  Ausstattung wie der SCAT (ET4000, Adaptec, IDE, SB16), damit Ergebnisse
  vergleichbar sind; erste Phase auf 386SX (24 Adressleitungen, 16-MB-Grenze)
  und 386DX in 86Box, danach Umstieg auf 486DX. Build mit `cpu 386` / `-3`,
  damit keine 486-Befehle (`BSWAP`, `XADD`, `CMPXCHG`, `INVD`, `WBINVD`,
  `INVLPG`) hineinrutschen.
- Komprimierung: Ein DoubleSpace-Container hat Schwächen (feste Größe,
  geschätzter freier Platz, ein Fehler trifft das ganze Laufwerk); besser
  ist sie im Dateisystem eingebaut wie bei NTFS (ab NT 3.51, Attribut pro
  Datei, Blöcke von 16 Clustern) bzw. ZFS/btrfs (pro Block, Unkomprimierbares
  bleibt roh) – braucht Extents statt FAT-Kette, schnelles LZ-Verfahren
  für den 386. FAT32 bleibt davon unberührt. Eigenes Dateisystem mit
  Komprimierung: Option für 6.x/7.0, noch nicht entschieden.
  DoubleSpace bleibt im Plan (Entscheidung des Nutzers), vor allem wegen
  der Grundlage: **Laufwerk aus einer Datei** (Loop-Device) im Kernel –
  eine Datei auf einem eingehängten Laufwerk wird als Blockgerät
  eingehängt (auch für Disketten- und Plattenabbilder nützlich). Darauf
  die Loop-Art LOOPK_DBL (Containerdatei `DBLSPACE.nnn`, Format von MS-DOS 6
  zum Austausch), Einhängen über `LOOP`, Werkzeug `PACKDISK` zum Anlegen,
  Umwandeln und Prüfen (/CREATE, /COMPRESS, /CHECK). Name
  (Entscheidung des Nutzers, 16.11.2026): eigene Programme tragen keine
  Microsoft-Produktnamen; DoubleSpace/DriveSpace nur beschreibend für das
  Format, `DBLSPACE.nnn`/`DRVSPACE.nnn` und `MSDBL6.0`/`MSDSP6.0` bleiben
  (gehören zum Format). Zurückgestellt auf 6.1 (Entscheidung des
  Nutzers, 12.11.2026) – gehört nicht mehr zum Release von 6.0.
- SCSI je Gerät für den Adaptec – erledigt (Wunsch des Nutzers, 15.11.2026:
  der AHA-2940UW ist sein Haupt-Controller, damals im echten Pentium
  166). 86Box bildet beim AIC-7xxx Trennen und Wiederauswahl nach
  (scsi_aic7xxx.c `AFTER_DISC`, `aic_reselect_try`, Gerätezeit über
  `timed_dev`), aber nur beim Lesen mit Trennerlaubnis (`disc_ok`);
  Schreiben bleibt verbunden (ein Puffer je Gerät in der Nachbildung).
  Die AHA-154x-Nachbildung (scsi_x54x.c) arbeitet Mailboxen streng
  nacheinander ab – dort kein Gewinn in 86Box (echte 1542-Firmware
  trennt selbst: dort reichten mehrere CCBs gleichzeitig; offen). Am
  15.11.2026 gegen 86Box-master (6619b5dac) geprüft: unverändert.
  Absprache mit dem Nutzer: ab und zu in master nachsehen (vor dem
  Release von 6.0 noch einmal); kommt Trennen dort dazu, AHA154X.SYS mit
  mehreren CCBs nachziehen.
  Kernel: Sperrgruppen 0–7 je Treiber (`DRV_BS_GROUP`, bsize Bits 12–14);
  jedes Paar (Treiber, Gruppe 1–7) bekommt einen von `NXG` (12) Plätzen
  (`xg_slot`, `xg_drv`/`xg_grp`; blk[].grp = Platz + 1) mit eigener
  Sperre (`dl_owner[NDRV+1+x]`) und eigenem Auftrag (`drq[NDRV+x]`);
  alle belegt -> Sperre des Treibers. FLUSH nimmt alle Plätze des
  Treibers (aufsteigend). DRV_MEDIA und DRV_EJECT gehen jetzt über
  `drv_request_rel` (eigener DMABUF) – sonst hielte ein ZIP-Mediencheck
  die Kernelsperre, während ein anderer Task im Treiber auf den Bus
  wartet. DGROUP 65.060. AIC7XXX.SYS: Einheit n = Gruppe n; Befehl je
  Ziel in `cm[id]` (CDB, Puffer, Zeiger `done`/`sdp`, Meldungen, Frist),
  `run()` kopiert den CDB vor dem ersten Warten; Bus-Besitzer `own`,
  getrennte Befehle `ndisc`. `serve()` führt die Phasen bis Bus frei:
  02h SAVE DATA POINTER, 03h RESTORE, 04h DISCONNECT -> ST_DISC, Bus
  frei (`bus_release`: SCSISEQ ENRSELI, Wartende wecken). Wiederauswahl:
  SSTAT0 SELDI, SELID Bits 4–7, IDENTIFY in MSG IN überlesen, Zeiger
  zurück (`done = sdp`) – `resel()` bedient sie, wer gerade im Treiber
  läuft, auch für einen schlafenden Task (alles steht in cm[], Daten per
  DMA an die physische Adresse). Auswahl bricht bei SELDI ab und versucht
  es danach neu. Interrupt: `rearm()` = Ereignisse des Besitzers
  (own_sm0/1) bzw. bei freiem Bus und ndisc ENSELDI; die Routine nimmt
  INTEN weg und weckt alle (EV_AIC), jeder legt vor dem Schlafen neu an.
  Unerwartete Wiederauswahl oder ein Gerät, das nicht zurückkommt
  (Frist) -> Bus-Reset, alle getrennten Befehle scheitern. chip_reset
  lässt wd[] getrennter Ziele stehen. IDENTIFY C0h nur mit IRQ (im
  Abfragebetrieb kostete jede Wiederauswahl einen Takt Schlaf – FC von
  der CD lief dadurch mehrfach langsamer), `/NODISC` schaltet es ab;
  Startzeile „, Trennen“. Geprüft in 86Box (P3B-F): mit Zählern im
  Treiber – jeder Lesebefehl trennt und kommt zurück; Plattenzugriffe
  sind in 86Box so kurz, dass zwei Platten nichts gewinnen (die Platte
  ist zurück, bevor der andere Task läuft; Suchzeiten zählen dort kaum).
  Mit einer CD am selben Adaptec (2-fach, 12 MB) + 60 MB von der Platte
  gleichzeitig: 42 s statt 50 s mit `/NODISC` (CD 42 s wie allein,
  Platte 14 s nebenher), 29.000 Auswahlen, während ein anderer Befehl
  getrennt war. Belastung (danach fsck sauber, Inhalte gleich): XCOPY
  \DOS nach D: neben CD->E: + XCOPY nach E:; dasselbe mit /NOIRQ;
  2944UW (Wide) mit Platten an ID 0 und ID 9, ZIP an ID 5 (XCOPY drauf,
  CHKDSK, EJECT -> „kein Medium eingelegt“) und CD an ID 6 gleichzeitig.
  QEMU: IDE zweiter Kanal + NCR8XX gleichzeitig, fsck sauber.
- Speicher sparen für den 386SX mit 2 MB (Wunsch des Nutzers, 15.11.2026;
  „mach, du bist der Experte“). Vorgehen: jede Vergabe (mem_alloc*,
  kseg_alloc) vorübergehend auf Port E9h ausgegeben, in QEMU (isapc,
  2 MB) mitgeschnitten und ausgewertet. Gefunden und geändert:
  (1) Fehler im Treiberlader: `load_driver` benutzte `n` (Seitenzahl)
  für die Namenslänge, bevor im Fehlerfall `mem_free(u, n)` lief – jeder
  Treiber ohne Gerät (AHA154X, NCR5380, NCR8XX … in der mitgelieferten
  CONFIG.SYS) behielt seinen Speicher, zusammen 52 KB; (2) LDTs: unter
  3,5 MB RAM 64 statt 512 Einträge je Task (`nldt`, 4 statt 32 KB);
  (3) Namensgedächtnis (Unicode): Hälften 4 statt 16 KB unter 3,5 MB
  (`uni_half`, 20 statt 44 KB); (4) Spurpuffer der Diskette 36 Sektoren
  nur mit 2,88-MB-Laufwerk, sonst 18; (5) unterhalb des Kernels werden
  nach dem Start 1000h–5FFFh und B000h–FFFFh frei (40 KB; Seite 0,
  6000h–7FFFh für Real-Mode-Aufrufe/Bootsektor, 8000h DMABUF, 9000h–
  AFFFh Bitmap bleiben); (6) geparkte DOS-Boxen (~740 KB, BOX_PARK hält
  sie wie NTVDM offen) gibt `mem_get` (Programme laden, DosAllocSeg)
  auf, wenn sonst kein Speicher da ist – vorher meldeten auf 2 MB nach
  einem DOS-Programm aus CMD 7ZDEC und CHKDSK „zu wenig Speicher“.
  Gemessen mit 2 MB direkt nach dem Start: „BIOS, Boot, Puffer“ 373 ->
  229 KB, verfügbar 836 -> 980 KB. Geprüft in QEMU: 2 MB – DOS-Programm,
  dann 7ZDEC t, CHKDSK, DIR A:, XCOPY \DOS, wieder ein DOS-Programm,
  fsck sauber; 16 MB – 7ZDEC mit 4-MB-Wörterbuch ohne Zwischendatei, Box.
  Weitere Kandidaten (klein): SUBST/JOIN-Pfade 24 KB fest, Seite nur
  für den Deskriptor des Cache-Fensters (kseg_alloc(16)), KCODE3 (60 KB
  Box-Code) auch ohne Box.
- Treiber zur Laufzeit laden wie modprobe (Wunsch des Nutzers,
  15.11.2026, vor dem Netzwerk): Stufe 1 Laden – FAPI `DosLoadDriver`
  (mit Kernelsperre) über das vorhandene `load_driver()`, neue Block-
  geräte bekommen gleich den nächsten freien Buchstaben (Partitionen
  einhängen, CDs an ISO9660), Werkzeug `DEVLOAD Treiber [Argumente]`,
  `DEVLOAD /L` listet; `modprobe`/`lsmod` als Makros in LINUX.MAC.
  Stufe 1 erledigt (in QEMU geprüft: Start ohne NCR8XX/ISO9660, beide
  per DEVLOAD nachgeladen – SCSI-Platte und CD bekommen D:/E: in der
  Reihenfolge des Ladens, XCOPY \DOS auf die SCSI-Platte, CHKDSK, DIR
  der CD, SHUTDOWN, fsck sauber, Inhalte gleich; doppelt -> „ist schon
  geladen“, AIC7XXX ohne Karte -> „kein Gerät gefunden“, Platz wieder
  frei): FAPI 58h `FAPI_DRIVER` (`drv_fapi` in kernel.c) – `DRVL_LOAD`
  mit vollem Pfad (die Suche in \DOS\SYSTEM/\DOS macht DEVLOAD, der
  Name kommt groß), `DRVL_IFS` vom Programm nach der Endung; während des
  Ladens `bkl_hold` und `boot_session` = Sitzung des Aufrufers (Meldungen
  von Kernel und Treiber landen dort), danach mount_disk für die neuen
  Geräte und cd_drives (überspringt CDs, die schon einen Buchstaben
  haben). `nd_free()` sucht den nächsten freien Buchstaben (nicht
  belegt, kein SUBST, nicht Z:) – zur Laufzeit liegen Lücken dazwischen.
  `DRVL_INFO` -> `struct fapi_drvinfo` (Name, Art, Geräte, Laufwerke
  als Bitmaske; ein IDE-CD erscheint bei IDE.SYS und bei ISO9660.IFS).
  load_driver nimmt `resolve(current, …)` (mit Laufwerkssperre zur
  Laufzeit). Ein eigenes IFSLOAD gibt es nicht – DEVLOAD erkennt `.IFS`
  (wie modprobe für alle Module). Grenzen: NDRV 6, NIFSMOD 2 (dritter
  IFS -> „kein Treiberplatz“). Erstes Codesegment danach 63.140 Byte.
  Stufe 2 Entladen erledigt (`DEVLOAD /U Name`, in QEMU geprüft: NCR8XX
  mit aktuellem Laufwerk D: abgelehnt, sonst entladen und wieder geladen
  – gleicher Buchstabe, Treiberplatz wiederverwendet –, SB16/MOUSE/
  ISO9660 entladen und neu geladen, PLAY danach, IDE.SYS abgelehnt; zwei
  Runden Laden/Entladen, MEM danach genau gleich): Treiberbefehl
  `DRV_DEINIT` (7, drv.h) – der Treiber hält nur die Hardware an
  (NCR8XX SIEN0/1, DIEN = 0; AIC7XXX SCSISEQ 0, HCNTRL PAUSE ohne INTEN;
  SB16 stop_play, OPL/AWE still, DSP-Reset; MOUSE PS/2 F5h + A7h, seriell
  IER/MCR 0, Bus bus_irqs(0)), wer ihn nicht kennt (DRV_ERR_CMD), bleibt
  geladen. kernel.c `drv_unload` (FAPI 58h `DRVL_UNLOAD`, Name mit oder
  ohne Endung, `drv_byname`): prüft Startlaufwerk (DENIED), offene
  Dateien/DASD, aktuelles Laufwerk jedes Tasks, SUBST/JOIN, offene
  Ton-Clients (aud/fmc/mdc), dann ifs_clean + blk_flush, DEINIT unter
  allen Sperren des Treibers; danach `vol_drop` (fat.c: Caches weg,
  vol[] genullt), Blockgeräte werden Lücken (bsize 0, drv = NDRV –
  load_driver füllt sie wieder, `ld_new` merkt die neuen Geräte, Laden
  zur Laufzeit beginnt bei next_drive = 2), xg-Plätze, IRQs die noch auf
  den Treiber zeigen, `res_free`, Kernelsegmente aus DH_KSEG/DH_DMABUF
  (`kseg_own[NKSEG]` = Treiber + 1), aud_drv, Maus (`mou_drv`,
  `vio_mou_unreg`), Speicher und GDT-Einträge. IFS-Module ohne DEINIT
  (keine Hardware), Platz in ifsmod wird frei. MOUSE.SYS holt nach dem
  Einschalten des Hilfsports alte Bytes ab (sonst scheiterte das erste
  Neuladen). Zur Laufzeit meldet cd_drives „CD-ROM ohne Dateisystem“
  nicht mehr. Erstes Codesegment danach 64.448 Byte (~1 KB frei – vor
  weiterem Code im ersten Segment Seltenes nach KTEXT2), DGROUP 65.128.
  DEINIT für IDE (nIEN, Busmaster aus), AHA154X (IRST) und NCR5380
  (Bus los) seit 25.11.2026, NDRV 16, NIFSMOD 4; geprüft 86Box 486 (AHA-
  154x mit CD neben IDE-Start: entladen, neu laden, DIR D:) und 486 mit
  T130B (NCR5380 entladen und neu laden). Vom Nutzer auf dem P3B-F bestätigt:
  SB16 und MOUSE entladen/neu laden, AIC7XXX mit Startplatte abgelehnt.
  Danach: `DEVLOAD mouse` hängt .SYS an, wenn der Name ohne Endung
  nicht gefunden wird; Startlaufwerk (FAPI_ERR_DENIED) und „Treiber
  kennt DRV_DEINIT nicht“ (FAPI_ERR_NOTREADY) getrennt gemeldet.
  86Box auf dem Mac (vom Nutzer, 15.11.2026): EJECT eines ZIP stürzt
  86Box ab (`MediaMenu::rdiskUpdateMenu` aus dem Emulationsfaden, AppKit
  bricht ab) – Fehler in 86Box, CD-EJECT geht; ZIP dort über das Menü
  auswerfen.
- Netzwerk in 6.x (Wunsch des Nutzers, 15.11.2026; noch nicht begonnen,
  nach dem Release von 6.0): erst die Grundlage, die Domäne zuletzt.
  (1) Netzwerkkartentreiber mit IRQ (RTL8139 zuerst – läuft in
  86Box, QEMU und Proxmox –, dann PCnet – auch VMware (vlance, Vorgabe
  bei DOS-Gästen) und VirtualBox –, dann Intel e1000 – VMware,
  VirtualBox, QEMU/Proxmox –, NE2000 ISA/ne2k_pci zuletzt) und TCP/IP (ARP, IP,
  ICMP, UDP, TCP) als Treiber/Modul mit eigenen Segmenten – DGROUP des
  Kernels ist voll; FAPI-Sockets für Programme. (2) DHCP-Client, DNS,
  SNTP, `PING`, `IPCONFIG`. (3) `WGET` und `CURL` (HTTP/1.1, FTP); HTTPS
  braucht TLS 1.2 (ECDHE/RSA, AES-GCM, SHA-256 – große Zahlen ohne
  32-Bit-Multiplikation in C, also mul16-Hilfen oder Assembler) – als
  eigene Stufe. (4) Als Letztes für 6.x: AD-Beitritt mit Kerberos an
  das Samba-AD des Nutzers: DNS-SRV (`_kerberos._tcp`, `_ldap._tcp`),
  Kerberos v5 (AES-CTS/HMAC-SHA1, RC4-HMAC als Rückfall, Tickets,
  Keytab), LDAP mit SASL/GSSAPI und kpasswd/SAMR für das Rechnerkonto
  (`DOMJOIN`), SMB2/3-Client als `.IFS` (SPNEGO, Signierung HMAC-SHA256/
  AES-CMAC; NTLMv2 als Zwischenschritt, `NET USE`), Anmeldung des
  Domänenbenutzers beim Start, Wechsel des Maschinenkennworts. Kerberos,
  LDAP und Beitritt als FAPI-Programme im Ring 3 (wie die Dienste von
  OS/2 LAN Server), damit sie unter 7.0 unverändert laufen; dort neu nur
  Treiber, TCP/IP und IFS. Später: Netzwerkkarte für die DOS-Boxen
  (virtueller NE2000 oder Packet-Driver-Schnittstelle).
  Entwurf abgestimmt (18.11.2026): `docs/NETZWERK.md` – TCP/IP als
  Ring-0-Modul, eigene Kartenschnittstelle (Muster wie Packet Driver:
  Platz holen, kopieren, fertig melden; Nachlauf wie Linux 2.0), Sockets
  als Handles, IPv6 von Anfang an mitgedacht (Adressen innen 16 Byte,
  sockaddr mit Länge/Familie, net_reg mit Version/Merkmalen).
  Stufe 1 erledigt (18.11.2026; in QEMU geprüft: `-netdev user` – DHCP
  10.0.2.15/Gateway/DNS, PING 10.0.2.2, nicht vorhandene Adresse ->
  Frist; zwei AT-DOS-VMs über `-netdev socket,mcast=230.0.0.1:12345`
  mit festen Adressen – ARP und Echo in beide Richtungen, 1.472 Byte;
  DEVLOAD laden/entladen (Karte abgelehnt, solange TCPIP daran hängt),
  Start über CONFIG.SYS mit 4 MB, isapc ohne PCI): Kernel `kernel/net.c`
  (KTEXT4, ~1,3 KB) – DevHlp 23–30 (`include/net.h`: DH_NETREG/PROTO/RX/
  RXDONE/SEND/CTL/INFO/KICK), Weiterleitung per `nf_call` (fern, DS =
  Treiberdaten, ES:BX = Struktur), `net_poll` aus dem Scheduler-Durchlauf
  und preempt, `FAPI_NET` (5Bh, ohne Kernelsperre) -> call_off des
  Stapels; drv_unload/fehlgeschlagenes INIT -> net_drop, net_inuse.
  Treiber: ferne Einsprünge über `fent0`–`fent4` in dcrt0.asm
  (`drivers/netlib.h`: fent(n, f), inl/outl, fmove). `RTL8139.SYS`
  (drivers/rtl8139.c, 3,4 KB): Ring 8 KB + WRAP, vier Sendepuffer im
  DH_DMABUF-Puffer, IRQ, Mehrfachfilter über CRC-32, NC_LINK/STATS.
  `TCPIP.SYS` (net/tcpip.c, 9 KB): Empfangsring 16 × 1.536 in einem
  DH_KSEG-Segment, ARP (Cache 16, 4 wartende Rahmen), IPv4 ohne
  Zerlegen, ICMP Echo + NET_PING (Warten per proc_block), DHCP (DISCOVER/
  REQUEST/ACK, Erneuern bei T1, Release), NET_IFINFO/NET_DHCP. Programme
  `PING`, `IPCONFIG` (apps/net.h: net_pton/net_ntop mit IPv6/RFC 5952).
  Lehre: in Treibern liegen lokale Felder auf dem Kernelstapel (SS ≠
  DS) – Hilfsfunktionen, die Zeiger darauf bekommen, brauchen `__far`
  (Watcom warnt mit W112 „Pointer truncated“). CONFIG.SYS jetzt 4.009
  Byte (Grenze 4 KB!). Nicht geprüft: 86Box, Proxmox. Weiter: UDP/TCP-
  Sockets als Handles (OF_SOCK), DNS, dann IPv6.
  NE2000 und 286 (Entscheidung des Nutzers, 18.11.2026: auch der SCAT
  soll ins Netz – NE2000.SYS und TCPIP.SYS 286-tauglich, später nach 5.x
  zurück, Version entscheidet der Nutzer): beide mit `$CFLAGS` (-2)
  übersetzt (build.sh Abschnitt „Netzwerk“, Objekt net_*.o), netlib.h
  nur noch 286 (fmove mit movsw, getds), inl/outl stehen in rtl8139.c.
  `NE2000.SYS` (drivers/ne2000.c, 4,5 KB): DP8390, Senden Seiten 40h–45h,
  Ring 46h–7Fh (NE1000 8 Bit: 20h/26h–3Fh), Remote-DMA per insw/outsw
  direkt in den Platz des Stapels, Überlauf nach Datenblatt, Mehrfach-
  filter; Suche /P:, dann PCI-Klone (10EC:8029 …), dann ISA 300h/280h/
  320h/340h/360h/240h – Befehlsregister lesen (QEMU meldet 00h statt
  21h!), Zähler-Probe wie Linux, Reset, PROM mit „WW“ (16 Bit: Bytes
  doppelt); IRQ-Suche: Remote-DMA mit 0 Byte löst RDC aus, IRR der PICs.
  Neu `NC_POLL` (net.h): Karten ohne IRQ (net_reg.irq = 0) holt TCPIP im
  Nachlauf ab. In QEMU geprüft: isapc 4 MB mit ne2k_isa 300h/IRQ 9
  (gefunden) und 320h /NOIRQ, ne2k_pci mit 20 × PING 1.472 Byte (Ring
  läuft mehrfach um) – DHCP, PING, keine Fehler. Nicht geprüft: 86Box
  (NE2000, RTL8019AS PnP), echte 8-Bit-NE1000.
  Firewall (abgestimmt 18.11.2026, `docs/NETZWERK.md`): in TCPIP.SYS,
  zustandsbehaftet, eingehend nur Antworten, Regeln je Programm,
  FIREWALL.INI + FIREWALL.EXE; Entscheidung des Nutzers: ab Werk an,
  PING von außen nur aus dem eigenen Netz. Kommt mit Stufe 2 (TCP).
  Stufe 2a erledigt (18.11.2026; in QEMU geprüft mit einem DNS- und
  UDP-Echo-Dienst auf dem Rechner hinter 10.0.2.2 – Skript im Scratch-
  pad: NSLOOKUP Name/mehrere Adressen/NXDOMAIN, PING mit Namen, NC -u
  Hin und Rück, Port ohne Antwort -> Frist; Firewall: hostfwd udp an
  einen lauschenden NC -l wird abgewiesen, mit /NOFW kommt es an;
  Strg+C beendet ein wartendes NC und gibt das Socket frei, danach
  DEVLOAD /U TCPIP): Kernel `OF_SOCK` (9, f.first = Nummer im Stapel) –
  DosRead/DosWrite ohne Kernelsperre (fapi_nolock) -> `net_srw`,
  of_release -> `net_sclose`; `kf_sock_new`/`kf_sock_id` (kernel.c,
  of_alloc ohne Sperre – schläft nicht). net.c: Socket-Aufrufe tragen
  vorn das Handle, net_fapi übersetzt es (lsl-Prüfung) in `net_call.sock`;
  SOCKET/ACCEPT -> Handle. Stapel `net/sock.h` (in tcpip.c eingebunden):
  16 Sockets, Puffer 16 × 4 KB in einem DH_KSEG-Segment (64 KB),
  Datagramm-Ring je Socket, Absenderports ab 49152, sockaddr wie BSD
  (Port in Netzbytefolge), DNS-Aufloeser (eine Anfrage zur Zeit,
  Puffer static – Kernelstapel knapp!, Cache 8, Suffix aus DHCP-Option
  15), Firewall: Peer-Liste je Socket (4, 2 min). Programme NSLOOKUP,
  NC (-u), PING mit Namen; apps/net.h net_lookup (NET_RESOLVE_FN).
  Lehre: Wer im Ring-0-Modul wartet (proc_block ohne Kernelsperre), kann
  per Strg+C beendet werden – Zustand im Modul darf nicht an der
  wartenden Funktion hängen (Freigabe über NETK_CLOSE beim Schließen).
  Firewall-Regeln je Programm erledigt (18.11.2026, Wunsch des Nutzers
  „baue Werkzeuge, die du brauchst“; in QEMU und 86Box 386/NE2000
  geprüft: eingehend TCP ohne Regel abgewiesen – gezählt, DMESG
  gedrosselt einmal je Sekunde –, mit `ALLOW NC.EXE TCP 5556 FROM
  LOCAL` angenommen (Treffer gezählt), nur 192.168.0.0/16 erlaubt ->
  10.0.2.2 abgewiesen, UDP ohne/mit Regel, `/LOAD` mit Fehlerzeilen
  (Zeilennummer, Rest gilt), OFF/ON, Start mit `FIREWALL /LOAD /Q` in
  AUTOEXEC.CMD still ohne Netz): `net/fw.h` (in tcpip.c hinter
  same_net) – 16 Regeln `struct fapi_fwrule` (Programm, „*“ = jedes,
  Protokoll, Ports, Netz/Präfix oder FWR_LOCAL), nur Erlaubnisse;
  `fw_allow` beim SYN an einen Listener (Programm des Listeners), bei UDP
  ohne Peer-Eintrag, bei ICMP-Echo von außerhalb des eigenen Netzes
  (Programm „“, trifft nur „*“-Regeln). Geschlossene Ports zählen still
  (sonst flutet jeder Rundruf das DMESG). Programmname: der Kernel legt
  ihn in `net_call.prog` (task[current].name, net.c ncall), der Socket
  merkt ihn (`sk[].prog`, Kinder von ACCEPT erben). DevHlp 31 `DH_KLOG`
  (Text nur ins Protokoll, nicht auf den Bildschirm wie DH_PUTS). FAPI
  NET_FWCTL (FW_GET/SET/ADD/DEL/CLEAR/LOG), NET_SOCKLIST. Werkzeuge
  `FIREWALL.EXE` (gleiche Befehle in `\DOS\SYSTEM\FIREWALL.INI`, nur
  Kommentare ab Werk), `NETSTAT [-a]` (Zustände wie im deutschen
  Windows, Programm-Spalte; lokale Adresse einer Verbindung = Adresse
  der Karte über route4), `IPCONFIG /WAIT[:s]` (Stapeldateien warten
  auf DHCP). Testfalle: ein Programm im Hintergrund (DETACH) liest die
  Tastatur der Sitzung mit – NC im Hintergrund interaktiv schluckte die
  Tasten; dort `< NUL` geben. Offen: Regeln je Programm ausgehend,
  Härtung (zufällige ISN, Grenze halboffener Verbindungen).
  86Box-Gegenprobe der Stufen 1–2b (18.11.2026, 386DX/40 4 MB mit
  NE2000 ISA und P3B-F mit RTL8139, SLiRP): DHCP, PING, NSLOOKUP, NC
  UDP/TCP, 1 MB herunter und hinauf (MD5 gleich) neben DETACH XCOPY
  \DOS, eingehend per Weiterleitung mit /NOFW, CHKDSK sauber. Drei
  Funde, die QEMU nicht zeigte: (1) **FAT zerstört** beim Download
  (verlorene Ketten, auch unbeteiligte Dateien): `irq_common` und
  `devhlp_entry_` (start.asm) sicherten FS/GS nicht – bisher riefen
  IRQ-Routinen nur kleine DevHlp, die NE2000 läuft aus dem IRQ durch
  net.c (Fernzeiger in FS/GS) bis in den Stapel; unterbrach sie fat.c,
  schrieb der FAT-Code danach in ein falsches Segment. Jetzt beide
  gesichert, zurückgeladen nur, was `verr` noch als gültig meldet (ein
  DevHlp kann Segmente freigeben – sonst Kernel-Panik beim Start, #GP
  0190h). Lehre: Wer aus einer Interruptroutine Kernel-C ruft, braucht
  FS/GS gesichert. (2) NE2000-IRQ nicht gefunden: 86Box gibt beim
  Remote-DMA mit 0 Byte nur einen Puls (DP8390_FLAG_CLEAR_IRQ), im PIC
  bleibt nichts – find_irq stellt erst RDC her und gibt dann IMR frei
  (INT = ISR & IMR bleibt oben, wie bei der echten Karte), Takt/
  Tastatur/Kaskade ausgeblendet. Auf IRQ 3 (86Box-Vorgabe) kam in
  dieser VM gar nichts an (COM2 sitzt dort) – VM auf IRQ 10. (3)
  `/DNS:` ging bei DHCP verloren, gilt jetzt vor dem DHCP-DNS. Dazu
  vorsorglich: net_poll läuft auf eigenem Stapel (`net_stk`, 1 KB in
  DGROUP; gemessen ~400 Byte), weil er aus dem Scheduler auf dem
  Kernelstapel eines Tasks mitten im Plattenauftrag liefe. Testfalle:
  NC mit Konsole als Eingabe schickt Getipptes an den Server – der
  schließt mit ungelesenen Daten per RST (Download bricht ab).
  Stufe 2b TCP erledigt (18.11.2026; in QEMU geprüft mit Diensten auf
  dem Rechner – Echo 7777, 1-MB-Sender 7780, MD5-Senke 7781, Skript im
  Scratchpad: NC Echo, 1 MB herunter (`NC … > DATEI`, MD5 gleich) und
  hinauf (`NC … < DATEI`, Senke meldet gleiche MD5), eingehend per
  hostfwd: mit Firewall „Keine Verbindung“, mit /NOFW angenommen, Daten
  in beide Richtungen): `net/tcp.h` (in sock.h eingebunden) – Zustände
  wie RFC 793, Senden go-back-N aus dem 4-KB-Puffer des Sockets, RTO
  nach Jacobson in Takten (Rückzug verdoppelt, 60 s Schluss), Slow
  Start/Congestion Avoidance, schnelles Wiederholen nach 3 doppelten
  ACKs, Nagle, verzögertes ACK, Fenster 4 KB, MSS 1460 (aus SYN
  übernommen), TIME_WAIT 2 s, verwaistes FIN_WAIT2 60 s. LISTEN legt
  Kinder an (Rückstau bis 7, Vorgabe 4), ACCEPT liefert ein neues
  Handle. Eingehendes SYN bei Firewall an: verworfen (RST nur ohne
  Firewall). TCPIP.SYS danach 21,9 KB. Nächster Schritt (abgestimmt):
  Firewall-Regeln je Programm (NET_FWCTL, FIREWALL.INI, FIREWALL.EXE)
  vor allem, was lauscht; dann SELECT, IPv6.
  Härtung und SELECT erledigt (18.11.2026, „Ok. Los.“ des Nutzers; in
  QEMU und 86Box (386DX/40 4 MB, NE2000) geprüft: `NC -l -k 5556` mit drei gleichzeitigen Verbindungen vom
  Rechner – Eingänge mit Absender, Trennen einer lässt die anderen
  weiterlaufen, getippte Zeile kommt bei beiden Gegenstellen an;
  NETSTAT -a zeigt zufällige UDP-Ports (53538, 62471); 1 MB hin und
  zurück MD5 gleich, PING): tcpip.c Zufall `rnd32` (xorshift, gemischt
  mit Takt und Länge/IP-Kennung jedes Rahmens), IP-Kopf nur 20 Byte
  (Optionen -> verworfen), Absender 0/127/224+/eigene verworfen, kein
  Echo auf 255.255.255.255. tcp.h: `isn_new` = Takt · 2500 + Hash aus
  `isn_key` (beim ersten Gebrauch aus rnd32) und Adressen/Ports;
  `HALFMAX` 4 halboffene über alle Listener (`syn_drop` zählt); RST
  schließt nur bei seq == rcv_nxt, im Fenster -> ACK (RFC 5961).
  sock.h: Absenderport je Aufruf zufällig 49152–65535; `wake(i)` statt
  proc_run(SEV) weckt zusätzlich die SELECT-Warter (`SEL_EV`, `sel_n`);
  `sk_ready`/`sk_select` (NET_SELECT 1Eh, `struct fapi_select`, bis
  `NSEL_MAX` 8, Frist in ms, FFFFh ohne). Kernel net.c übersetzt die
  Handles auf eine Kopie im Kernelstapel (kf_sock_id) und legt ready
  zurück. NC `-k` (`serve_multi`, Rückstau 7). Testfalle: ein vorher
  hängender NC-Lauf ließ einen Test scheitern – vor jedem Lauf mit
  TASKMAN /K NC aufräumen; eine noch laufende QEMU mit hostfwd auf 5556
  fängt die Verbindungen für 86Box ab (in 86Box kam „nichts an“) – vor
  dem 86Box-Test QEMU beenden. Dabei behoben: NC gab bei zwei Meldungen
  feste, falsche Längen an VioWrtTTY (2 Byte Müll „ S“ bzw. ein Zeichen
  zu wenig). Nicht geprüft: SYN-Flut (kein Werkzeug).
  DETACH ohne Konsole (Meldung des Nutzers: ein NC im Hintergrund nahm
  die getippten Befehle weg; abgestimmt 18.11.2026 – Besitz der Konsole
  wie bei Unix, Verhalten beim Lesen wie OS/2 DETACH, kein Anhalten ohne
  `fg`): DosExecPgm `EXEC_DETACH` (3) statt EXEC_BG nur für DETACH (CMD
  run_program sync 2) und PRINT /WORK; Pipe-Teile (run_bg) bleiben
  EXEC_BG und behalten die Tastatur (MORE). kernel.c: `task.nocon`
  (task.h), gesetzt über `exec_nocon` in task_create, geerbt von Kindern
  in derselben Sitzung (START = eigene Sitzung bekommt wieder eine
  Konsole), auch für eine wiederverwendete Box (box_reuse); `nocon_std`
  ersetzt eine Konsolen-Standardeingabe durch einen NUL-Eintrag (also
  DosQHandType = Gerät, Lesen 0 Byte – NC nimmt dann den Weg ohne
  Tastatur); con_read liefert 0, KbdCharIn/MouOpen `FAPI_ERR_NOCON`
  (FFF3h), KbdPeek 0; eine Box ohne Konsole bekommt keinen Bildschirm
  (v86_start -1). Ausgaben auf den Bildschirm bleiben. In QEMU geprüft:
  `DETACH NC -l -w 60 5556` ohne `< NUL`, Verbindung vom Rechner offen,
  währenddessen VER/DIR im Vordergrund richtig; `DIR | MORE` blättert;
  `DETACH MEM > X`, `DETACH COMMAND /C DIR > X`, PRINT. Stub (MS-DOS):
  EXEC_DETACH wie EXEC_BG abgelehnt. Testfalle: qkde3.py setzt die
  deutsche Belegung voraus – nach `keyb us` tippt es `-` als `/`.
  DETACH mit Umleitung (vom Nutzer gemeldet, 23.11.2026: `DETACH CMD /C
  DIR C:\ > D.TXT` – auf `main` stand in D.TXT nur „ Datenträger in
  Laufwerk “ + „ergrund (DETACH).“): die Umleitung gilt für die ganze
  Zeile, also auch für die Meldung „Das Programm läuft im Hintergrund
  (DETACH).“ von CMD selbst – sie landete in der Datei (in QEMU auch auf
  `6.3`, dort davor statt mitten hinein; ein Bisect hat so keine Grenze).
  CMD schreibt sie jetzt auf `con_out` = Standardausgabe vor der
  Umleitung der Zeile (execute_line). Dazu im Kernel: FAPI READ/WRITE
  lasen `files[k].pos`, bevor ifs_read/ifs_write in VLOCK auf die
  Laufwerkssperre warten konnten – teilen sich zwei Tasks einen Eintrag
  (CMD und das losgelöste Kind), schrieb der Wartende an der alten Stelle
  über den anderen (passt zum Bild beim Nutzer). Jetzt erst `vol_lock`,
  dann die Stelle. Den Wettlauf selbst hat QEMU nicht gezeigt (auch nicht
  mit gedrosselter Platte, 150 ECHO-Zeilen neben DETACH DIR /S in einen
  Eintrag). In QEMU geprüft: D.TXT nur mit der DIR-Ausgabe, Meldung auf
  dem Bildschirm, `TYPE | FIND`, fsck sauber.
  bg/fg wie bei Linux (Frage des Nutzers, 18.11.2026; Entscheidung:
  jetzt nicht bauen, vormerken): volle Jobsteuerung (Strg+Z anhalten –
  kollidiert mit Strg+Z = Dateiende –, Zustand „angehalten“, SIGTSTP/
  SIGCONT, Jobliste in CMD) lohnt nicht, Sitzungen (START, Alt+Esc)
  decken den Fall ab wie bei OS/2/NT. Bei Bedarf die kleine Fassung:
  `JOBS` (losgelöste Programme der Sitzung) und `FG n` (Kernelaufruf
  nimmt nocon zurück, CMD wartet) – wirkt nur bei Programmen, die über
  KbdCharIn lesen, nicht bei schon gelesenem Dateiende der Eingabe.
  Bis dahin in LINUX.MAC `bg=DETACH $*`, `jobs=TASKMAN /L` (in QEMU
  geprüft: `bg mem`, `jobs`).
  IPv6 mit zwei Präfixen (vom Nutzer gemeldet, 20.11.2026: PING -6
  ins Internet ging am echten LAN nicht, IPCONFIG zeigte nur fd00::):
  ip6.h nahm je RA das zuletzt genannte Präfix. Erster Fix (öffentlich
  geht vor) machte ULA-Rechner im LAN unerreichbar (vom Nutzer gemeldet:
  WGET zu seinem Webserver mit fd00:: hing) – jetzt zwei Adressen je
  Karte: `ga` (global) und `ua` (ULA, `IS_ULA` fc00::/7, eigene DAD/
  Lebensdauer), v6_src wählt ULA für ULA-Ziele, sonst global, ohne
  globale die ULA; v6_onlink, Annahme in ip6_in, nd_mine und IFINFO
  kennen beide. sock.h fragt bei Familie 0 AAAA nur zuerst, wenn es
  eine globale gibt. In QEMU mit v6peer2.py (RA mit fd00::/64 und
  2001:db8:1::/64) geprüft: IPCONFIG zeigt beide, PING an fd00::99 geht
  mit fd00-Absender. WGET `/?` brach die Hilfe ab (feste Länge 116).
  IPv6 erledigt (18.11.2026, „weiter mit IPv6“; ohne DHCPv6, MLD,
  Fragmente, Pfad-MTU, Datenschutzadressen): `net/ip6.h` (in tcpip.c
  vor sock.h) – link-lokal fe80::EUI-64 beim Anmelden der Karte, DAD
  (NS von ::, 1 s), RS bis 3 × je 4 s, RA: Standard-Router, Präfix /64
  mit A-Bit -> globale Adresse (auch mit DAD), RDNSS (Option 25) als
  DNS, SLLA des Routers; NS/NA (`nd_mine`, Zustände je Adresse 0 keine,
  1 DAD, 2 gilt, 3 doppelt -> DMESG); ICMPv6-Echo beantworten (nicht an
  Multicast, von außerhalb der eigenen Netze nur per Regel) und senden
  (`ping6`, Fehler 1/3 als 3/11 wie IPv4); `route6`/`v6_src`/`ip6_out`
  (Multicast -> 33:33:xx, sonst Nachbar oder Router). tcpip.c: ein
  Nachbarcache für ARP und ND (Schlüssel 16 Byte, `arp_request` ->
  `nd_ask` bei IPv6, `arp_upd`), `l4sum` für beide (Pseudokopf aus 4
  bzw. 16 Byte), `rx_s`/`rx_d`/`rx_hl` für das Paket in Arbeit (udp_in/
  tcp_in bekommen nur noch Segment + Länge), `ip6_in` (Hop-by-Hop/
  Zieloptionen überspringen, Rest verwerfen; angenommen an eigene
  gültige Adressen, ff02::1, Solicited-Node), `route_any`/`ip_send`/
  `L4OFF` (Nutzdaten ab 34 bzw. 54), Mehrfachliste der Karte 33:33:0:0:
  0:1 und 33:33:ff:xx:xx:xx, IFINFO mit globaler/link-lokaler Adresse,
  gw6, IPv6-DNS, `/NOIPV6`. Rahmen mit der eigenen MAC als Absender
  werden verworfen (QEMUs Socketnetz spiegelt sie zurück, DAD hielt die
  eigene NS für einen Widerspruch – RFC 7527 beschreibt das Problem).
  sock.h: Familienprüfung `fam_ok` (AF_INET nur IPv4, AF_INET6 beide,
  außer V6ONLY), Gegenstellen der Firewall 16 Byte, udp_tx für beide,
  DNS mit AAAA (`dns_ask(name, qt, …)`; Familie 0: AAAA zuerst, wenn es
  eine globale IPv6-Adresse gibt, dann A), Server = IPv4-DNS der Karte,
  dann RDNSS; Cache je Familie. tcp.h: route_any, MSS 1440 bei IPv6.
  fw.h: 16-Byte-Adressen, Präfix über alle 128 Bit, LOCAL = link-lokal
  oder eigenes Präfix, DMESG `[a:b:…]`. Programme: NC dual (AF_INET6-
  Socket, `-4`/`-6`), net_lookup nimmt IPv6-Zahlenadressen (net_pton),
  PING `-4`/`-6` ohne TTL bei IPv6, NSLOOKUP fragt AAAA und A, IPCONFIG
  Einrückung des zweiten Gateways/DNS, FIREWALL-Text „…nach diesen
  Regeln:“. TCPIP.SYS danach 46,8 KB (von 64). Lehre: W112 „Pointer
  truncated“ in Treibern ernst nehmen – snm() bekam einen nahen Zeiger
  auf ein Feld auf dem Stapel (SS ≠ DS).
  Geprüft: QEMU mit Slirp (PING an fec0::2/fe80::2, SLAAC + IPv4 per
  DHCP nebeneinander, IPv4 1 MB hin/zurück, eingehend IPv4 an den
  zweisprachigen NC) und mit einer eigenen Gegenstelle am Socketnetz
  (`v6peer.py` im Scratchpad: RA mit fd00::/64 + RDNSS, ND, Echo, DNS,
  UDP-Echo, kleiner TCP mit Echo/100 KB senden/MD5-Senke, Verbinden zum
  Gast): SLAAC, PING beide Richtungen, NSLOOKUP AAAA+A, NC UDP/TCP,
  100 KB hin und zurück MD5 gleich, eingehend ohne Regel abgewiesen
  (DMESG), mit `FROM LOCAL` angenommen. 86Box (386DX/40 NE2000 und
  P3B-F RTL8139, Mehrfachfilter der Karten): SLAAC, PING global und
  link-lokal, IPv4 1 MB MD5 gleich, CHKDSK sauber. Testfallen: QEMU
  `-netdev user,ipv6=on` ohne `ipv4=on` schaltet IPv4 ab (DHCP schweigt);
  die Umgebung hier hat kein IPv6 im Kernel – Slirp kann IPv6 nicht zum
  Rechner weiterleiten (daher v6peer.py); 86Box schaltet IPv6 für SLiRP
  nur beim Modem ein – in der lokalen Testkopie per Umgebungsvariable
  `SLIRP_V6` (net_slirp.c, run86.sh). Offen: Durchsatz TCP ~14 KB/s in
  QEMU (alter Stand gleich: 730 Segmente in 72 s) – Fenster 4 KB und
  Abarbeitung je Takt; DHCPv6, MLD, Fragmente, Pfad-MTU.
  Störsender (Anregung über eine andere Claude-Instanz, vom Nutzer
  beauftragt, 18.11.2026): `tools/netfuzz.py` (Python, QEMU `-netdev
  socket,mcast=…` mit rtl8139; Gegenstelle mit ARP/ND/DHCP/RA/DNS – DNS
  teils absichtlich kaputt: Zeigerschleifen, Längen über das Ende,
  65.535 Antworten –, dann Runden mit 22 Arten verstümmelter Rahmen:
  verbogene IPv4-/UDP-/TCP-Längen mit richtiger Prüfsumme, TCP-Optionen
  mit Länge 0/1/255 und MSS 0/1, Datenoffset 0/15, SYN-Flut von
  wechselnden Absendern, ICMP-Fehler mit Müll innen, IPv6-Kopfketten,
  ND/RA mit kaputten Optionen, Absender ::, ::1, ::a.b.c.d,
  ::ffff:a.b.c.d, Multicast, TCP an Rundruf/Gruppen, DHCP-Antworten
  ohne Anfrage, Riesen-/Kurzrahmen; nach jeder Runde PING v4/v6 und
  TCP-Handshake). Im Gast TCPIP.SYS /NOFW, DHCP, `DETACH NC -l -k 5556`,
  NSLOOKUP-Schleife. Zwei Läufe mit 12.300 und 20.300 Rahmen: danach
  PING, TCP, DNS, XCOPY, Box, CHKDSK in Ordnung. Gefunden und behoben:
  (1) **RTL8139 empfing nach einem Rahmen unter 64 Byte nie wieder**:
  rx() hielt ihn für einen kaputten Ring, startete den Empfang neu,
  setzte CAPR aber nicht zurück – die Karte hielt den Ring für voll.
  Jetzt erst unter 18 Byte ein Fehler, CAPR = FFF0h beim Neustart.
  (2) **Leck je halboffener Verbindung**: lief ein SYN_EMPFANGEN ab
  oder kam ein RST, blieb der Kind-Socket mit zwei 4-KB-Blöcken für
  immer belegt (ACCEPT nimmt nur verbundene) – gefälschte SYN füllten
  so alle 16 Sockets. tcp_closed gibt nie angenommene Kinder frei (außer
  mit FIN). (3) SYN-Flut: statt neue SYN zu verwerfen (4 gefälschte
  sperrten den Port eine Minute), wird ein zufälliger halboffener
  geopfert (SYN-Cache), SYN_EMPFANGEN nur noch 3 Wiederholungen. (4)
  **Takte gingen unter Last verloren** (Uptime 2 statt 9 Min.):
  preempt rief net_poll im Takt-Interrupt bei gesperrten Interrupts –
  jetzt mit STI (EOI ist durch; ein Takt darin trifft Ring 0 und ruft
  preempt nicht erneut). (5) DHCP: ACK/NAK im gebundenen Zustand nur
  nach eigener Erneuerung (`dwait`, sonst konnte jeder per Rundruf
  Adresse/Maske tauschen), Kennung (xid) zufällig je Anfrage, Adresse
  0/127/224+ abgelehnt, Erneuerung nur vom bisherigen Server. (6) DNS:
  Antwort nur vom gefragten Server, Port und Kennung je Anfrage zufällig
  (gegen Fälschung), Satzlänge über das Ende -> Abbruch. (7) IPv6:
  Absender ::1, ::a.b.c.d, ::ffff:a.b.c.d (täuschte sonst eine IPv4-
  Gegenstelle vor – Firewall, Sockets) und Absender = Ziel verworfen,
  von :: nur ICMPv6 (DAD), TCP an Gruppen verworfen; IPv4 an Rundruf
  oder in der DHCP-Phase nur UDP. (8) MSS unter 64 gilt als 64 (sonst
  Flut winziger Segmente). Testfallen: QEMUs rtl8139 nimmt ungepolsterte
  Rahmen unter 60 Byte an, die Karte im 86Box wohl nicht; nach einer
  Flut bleibt der Empfangsring (16 Plätze) kurz voll – PING direkt
  danach geht verloren, die Wiederholung kommt an. In 86Box (P3B-F,
  RTL8139) danach DHCP, PING, NSLOOKUP, NC UDP/TCP, 1 MB hin und zurück
  MD5 gleich. Bekannt: `nc -u Name` nimmt die IPv6-Adresse zuerst und
  fällt nicht auf IPv4 zurück (`-4` hilft).
  WGET (6.2, 19.11.2026; `apps/task_wget.c`, LFN): HTTP/1.1 mit
  Connection: close, Content-Length/chunked/bis Verbindungsende,
  Weiterleitungen 301/302/303/307/308 (relativ und absolut, bis 5),
  `-c` über Range + DosOpenRW/DosSeek (Größe per DosFindEntry), 416 =
  schon vollständig, User-Agent `Wget/1.0 (AT-DOS)`, Zahlen ohne
  32-Bit-Mul/Div (`udiv`, `mul10`/`mul100`). In QEMU (Testserver
  `/tmp/claude-0/wg/srv.py` im Scratch: Range, chunked in Zufalls-
  stücken, Weiterleitungen, ohne Länge, 404) und 86Box 386DX/40 mit
  NE2000 (~90–150 KB/s) geprüft: 1 MB je Weg bytegleich, Fortsetzen ab
  400.000, langer Name „Mein Text.txt“, ERRORLEVEL 8/3/1. Testfalle: in
  Stapeldateien `%%20` statt `%20` (sonst ersetzt CMD `%2`).
  FTP und TELNET (6.2, 19.11.2026; `apps/task_ftp.c` mit LFN,
  `apps/task_telnet.c`): FTP wie das ftp von MS-DOS/Windows (Befehle,
  eindeutige Abkürzungen, `-s:Datei`, `-n -v -i -d -A -4 -6`), Antworten
  mehrzeilig (`123-` … `123 `), passiv PASV/EPSV (PASV mit privater
  Adresse, die nicht zur Steuerverbindung passt, -> Adresse der
  Steuerverbindung, NAT), aktiv PORT/EPRT über NET_BIND Port 0 +
  NET_GETNAME. Platzhalter bei mget/mdelete selbst (`gmatch` wie Unix,
  NLST des Verzeichnisteils – pyftpdlib und viele Server kennen keine
  Platzhalter bei NLST), Ausgabe über STDOUT, Tastatur-Echo über
  VioWrtTTY. TELNET: Optionen nur bei Zustandsänderung beantworten
  (keine Schleifen), ECHO/SGA vom Server, TTYPE „ANSI“, NAWS 80 × Zeilen
  der Sitzung, Zeilenbetrieb ohne Server-ECHO, Zeichenbetrieb sonst
  (Enter = CR NUL), Tasten als VT100. In QEMU geprüft (pyftpdlib auf dem
  Rechner im Scratchpad, eigener Telnet-Testserver): 700 KB hin/zurück
  bytegleich, mget/mput/mdelete, ASCII, rename/mkdir/rmdir/delete/size,
  550 für fehlende Datei, Mitschrift per `> DATEI`, anonym mit
  umgeleiteter Eingabe; TELNET Verhandlung, Zeichen, ANSI-Farbe, Ende
  durch den Server. Nicht geprüft: aktiver Modus (QEMU-SLiRP leitet die
  Rückverbindung nicht weiter), IPv6/EPSV, 86Box (reine Programmlogik).
  PCNET.SYS und E1000.SYS (6.2, 19.11.2026; `drivers/pcnet.c`,
  `drivers/e1000.c`, Muster RTL8139): PCnet-PCI 1022:2000 (Chip aus
  CSR88/89: Am79C970/970A/971/972/973/975), 16-Bit-Ports (WIO), Reset
  durch Lesen von +14h, erst CSR0 = STOP lesen (Erkennung), BCR20 = 2
  (32-Bit-Deskriptoren zu 16 Byte), Ringe 16/8 zu 1.536 Byte und Init-
  Block in einem DH_DMABUF-Puffer, CSR4 APAD_XMT, Adressfilter ganz
  offen (NF_ALLMULTI), RAP bleibt immer auf CSR0 (IRQ und Senden nur
  dort, Senden unter CLI). E1000: Intel 8254x (100E, 100F, 1004 …),
  Register über BAR 0 mit DH_PHYSMAP (24 KB) – den I/O-Zugang IOADDR/
  IODATA bildet QEMU nicht nach (lieferte nur Nullen); MAC aus RAL0/RAH0
  (sonst EERD), Ringe 8 × 2 KB / 8 × 1,5 KB, RCTL EN|BAM|MPE|SECRC, TCTL
  wie im Handbuch, ein Sendeplatz bleibt frei. Lehre: QEMU schreibt beim
  Empfang das Fehlerbyte nicht neu – Deskriptoren beim Anlegen und nach
  jedem Rahmen ganz nullen, nur Rahmenfehler (97h) zählen (vorher wurde
  das DHCP-Angebot verworfen). IPCONFIG zeigt „I/O“ nur, wenn es Ports
  gibt, ohne IRQ „ohne IRQ (Abfrage)“. DEVLOAD: Meldung, wenn TCPIP
  wegen noch offener Verbindungen (TIME_WAIT) nicht entladen werden kann.
  CONFIG.SYS: Netzkarten in einer REM-Zeile (Grenze 4 KB, jetzt 4.054).
  Geprüft: QEMU `-device pcnet` und `-device e1000` (DHCP, IPv6, PING,
  je 1 MB über FTP hin/zurück und WGET bytegleich, ~3 MB/s, DEVLOAD /U
  und neu laden); PCnet in 86Box (P3B-F, `pcnetpci` = Am79C970A, SLiRP:
  DHCP, IPv6, PING, WGET und FTP je 1 MB bytegleich, ~1 MB/s, entladen/
  neu laden, fsck nach SHUTDOWN sauber – CHKDSK > Datei meldet die
  eigene, noch offene Ausgabedatei als verlorene Kette).
  86Box hat kein e1000 (nur i8255x) – E1000 ungeprüft in 86Box, VMware,
  VirtualBox und auf echter Hardware.
  SNTP (6.2, 19.11.2026; `apps/task_sntp.c` + arcutil.o): eine Anfrage
  (Version 4, Modus 3) an UDP 123, drei Versuche, Antwort Modus 4, Stratum
  0 oder LI 3 = ungültig; Zeit = Sendezeit des Servers + halbe Laufzeit
  (DosQTicks). TZ nach POSIX (Name auch `<+0530>`, Versatz hh[:mm[:ss]],
  Regeln nur `Mm.w.d[/Zeit]`, Süd-Halbkugel über Beginn > Ende); ohne TZ
  CET/CEST. Stellen: auf die nächste gerade Sekunde warten (FAT-Zeit hat
  2-s-Schritte), DosSetDateTime. In QEMU gegen einen NTP-Testserver
  (Python, feste Zeiten) geprüft: Juli/Januar in CET, UTC0, EST5EDT,
  AEST/AEDT, IST-5:30; Umschalten MEZ/MESZ am 29.3. und 25.10.2026,
  EDT/EST am 1.11.; nach dem Stellen Abweichung 0 s; ohne Server
  ERRORLEVEL 1. Testfalle: in CMD ist `<` Umleitung – `SET TZ=<+0530>…`
  geht nur in der CONFIG.SYS. Kein Kernelteil geändert, DosSetDateTime
  wie bei DATE/TIME – kein 86Box-Lauf. Offen: DHCP-Option 42 (NTP-Server).
  Big Lock Teil 6.2 (19.11.2026, docs/BIGLOCK.md „Stand 6.2“): das
  meiste war mit Phase 6 schon da; übrig war die IFS-Brücke. `ireq` liegt
  jetzt im Kontext je Task (kern_ctx), `MOD_DL` entfällt (Laufwerkssperre
  genügt, dl_owner[NDRV] ist frei), ISO9660.IFS hält seinen Zustand in
  vier Plätzen je Gerät (`struct st`, Zeiger `S`, nach jedem rd() neu
  gesetzt, Felder per #define wie bisher benannt; verdrängter Platz hängt
  beim nächsten Auftrag neu ein). Lehre: in QEMU fiel die alte Sperre nicht
  auf (zwei gedrosselte CDs alt wie neu 61 s) – Gewinn ist Struktur, nicht
  Tempo. In QEMU geprüft (s. BIGLOCK.md), kein 86Box (keine Hardware).
  NLOOP 4 -> 8 (Wunsch des Nutzers, 19.11.2026): NBLK 12 -> 16, NKSEG
  20 -> 28 (jedes Abbild braucht ein Kernelsegment; mit 20 waren nach dem
  Start nur 6 frei), Selektoren KCODE2 248h, VWIN 250h, KCODE3 298h,
  KCODE4 2C0h (kern.h, start.asm, build.sh, Prüfung in kernel.c), LOOP=
  in CONFIG.SYS bis LOOP8. Dabei gefunden (alter Fehler): fat.c holte den
  Selektor des EA-Namenscaches (`eac_sel`) erst bei Bedarf – waren die
  Plätze schon von Abbildern belegt, fand fat.c lange Namen nicht mehr
  (XCOPY legte `Ordner 5` zweimal an: ORDNER~1, ~2, dann „Ziel nicht
  anlegbar“). Jetzt holt fat_ksel beide Segmente beim ersten Einhängen.
  In QEMU geprüft: acht ISO-Abbilder + CD, alle Dateien bytegleich, XCOPY
  mit langen Namen, Box auf L:, DOOM 1.9 mit SB (Timedemo läuft), Start
  von Diskette, DriveSpace schreibend (PACKDISK /CHECK sauber), fsck
  sauber; 86Box 386DX/40 4 MB (NE2000, AHA-154x).
  Vom Nutzer in 86Box bestätigt (20.11.2026, P3B-F mit RTL8139 per pcap
  am echten LAN, test-6.2): DHCP, SLAAC, PING -6 www.google.com, TELNET
  zu seinem Postfix über fd00::, FTP passiv gegen test.rebex.net mit
  Binärdownload (MD5 gleich), WGET http über IPv6, SNTP gegen
  de.pool.ntp.org, Kopieren von zwei CD-Laufwerken gleichzeitig (Sperren
  je Gerät), F8, Setup-Disketten (FORMAT C:, SETUP). Dabei: RTL8139 „IRQ
  5 belegt“ – das BIOS gab der PCI-Karte den IRQ der ISA-SB16; mit IRQ 5
  als „Legacy ISA“ im BIOS bekam sie IRQ 9.
  Bemerkt, alt wie neu: in AUTOEXEC.CMD erscheint nach `COMMAND /C DIR F:\
  > X` die Ausgabe eines zweiten `COMMAND /C TYPE … >> X` nicht.
- **AHCI** erledigt (Anregung des Nutzers, 17.11.2026: „für einen guten
  VM-Betrieb“, vor VirtIO; selbstständig gebaut und in QEMU geprüft –
  86Box hat kein AHCI): `drivers/ahci.c` -> `AHCI.SYS` (CONFIG.SYS nach
  AIC7XXX, `/NOIRQ`). PCI-Klasse 01/06/01, ABAR = BAR 5 (Speicher, 64-
  Bit-BAR mit Hochteil 0 geht), Befehlsregister Speicher + Busmaster,
  GHC.AE. Neuer DevHlp `DH_PHYSMAP` (22, drv.h): DX:CX physisch, BX
  Größe (0 = 64 KB) -> Selektor; kernel.c nimmt einen freien KSEG-Platz,
  paging.c `pg_mmio` blendet die Seiten in die letzten 16 Plätze der
  Fenster-Seitentabelle (PDE 1023, in allen Adressräumen, auch den
  Boxen) mit PCD|PWT ohne U ein, `kseg_own` Bit 7 = MMIO (drv_unload
  ruft `pg_mmio_free` statt mem_free). Dafür VESA-Bild höchstens 880
  statt 896 Seiten (`WIN_LFB` rückt 16 Plätze nach vorn). Zugriffe
  32 Bit über ECX (pragma `mrd`/`mwr`, nie zwei 16-Bit-Hälften). Je
  Port (bis 8 Einheiten) 2 KB im Treiber-DS: Befehlsliste (nur Platz 0),
  FIS-Empfang, Befehlstabelle mit einem PRD-Eintrag, 512 Byte Puffer
  (Bereich auf 1 KB ausgerichtet). Port: DET = 3 in SSTS, SIG 101h ATA
  bzw. EB140101h ATAPI; Start = CLB/FB, SUD|POD, `port_run` (erst FRE,
  SERR/IS löschen, auf TFD BSY/DRQ warten, dann ST). Befehl: H2D-FIS
  (27h, C = 80h; LBA48 25h/35h/EAh, sonst C8h/CAh/E7h, Gerät 40h),
  Kopf 5 Dwords + A (ATAPI, Paket A0h mit CDB bei 40h, Features Bit 0 =
  DMA) + W, CI = 1, Warten mit ProcBlock auf den IRQ (je 2 Takte, danach
  CI selbst prüfen) bzw. Abfrage; Fehler/Frist -> Port neu starten,
  ATAPI R_CHECK -> REQUEST SENSE. Lehre: der Neustart nach einem ATAPI-
  Fehler löschte FRE und setzte es nicht wieder – danach lief jeder
  Befehl 10 s in die Frist (DIR auf leeres Laufwerk hing); `port_run`
  setzt FRE jetzt immer. Sperrgruppe je Port (`DRV_BS_GROUP`), REQ nur
  bis zum ersten Schlafen gültig. CD 2048 + Medienwechsel/Sense/EJECT,
  ATAPI-Typ 0 als Wechselplatte, FLUSH, DRV_DEINIT (GHC.IE, Port-IE,
  Ports anhalten). In QEMU geprüft: q35 Start von SATA (über SeaBIOS,
  danach AHCI.SYS), zwei Platten + DVD, XCOPY \DOS auf beide Platten
  gleichzeitig (START + vorn) neben XCOPY von der CD, CHKDSK, FC /B,
  EJECT/`change`, `DEVLOAD /U AHCI` + neu laden (dreimal, gleicher
  Buchstabe, gleiche ABAR-Einblendung), SHUTDOWN, fsck sauber, Inhalte
  gleich; i440fx mit IDE + `-device ahci`; Start von IDE und Diskette
  (isapc 4 MB) unverändert. Vom Nutzer in Proxmox 9.2 bestätigt
  (17.11.2026, VM mit SATA-Platte, Controller an PCI 00:07, IRQ 11):
  Start von C: (63 MB, AHCI.SYS Einheit 0), CD am IDE als D:; danach
  XCOPY von der SATA-CD auf die SATA-Platte, CHKDSK sauber, CD jetzt
  auch am SATA (AHCI.SYS Einheit 1). POWEROFF blieb dort nach „Dateien
  werden geschlossen“ stehen (q35 11.1 und 8.0, i440fx 8.2, alle unter
  KVM; in QEMU ohne KVM ging es) – siehe ACPI-Ausschalten unter APM.
  Ungeprüft:
  echte Hardware, VirtualBox/VMware, Port-Multiplier, NCQ (nicht benutzt).
- VirtIO Stufe 1 erledigt (20.11.2026; in QEMU geprüft, 86Box hat kein
  VirtIO): `drivers/virtio.h` (Legacy-Register im I/O-BAR 0, `vq_setup`
  per DH_DMABUF, `vq_desc`/`vq_put`/`vq_get`, `vio_begin`), `VIOBLK.SYS`
  (1AF4:1001, je Gerät Einheit + Sperrgruppe, Kette Kopf/Daten/Status,
  16 Sektoren je Lesen, F_RO -> WP, F_FLUSH) und `VIONET.SYS` (1AF4:1000,
  Schlange 0 Empfang/1 Senden, Kopf 10 Byte als eigener Deskriptor, F_MAC/
  F_STATUS). Geprüft: zweite VirtIO-Platte (XCOPY \DOS, CHKDSK, fsck,
  Inhalte gleich), Start von VirtIO mit zwei VirtIO-Platten (fsck beider
  sauber), virtio-net mit dem WGET-Testlauf aus 6.2 (DHCP, IPv6, 1 MB
  mehrfach byte-gleich, chunked, Fortsetzen, Weiterleitungen). Offen:
  virtio-scsi, -balloon, -serial/Gastagent, -rng, VirtIO 1.0 ohne Legacy.
- SMB Stufe 1 erledigt (20.11.2026, `docs/NETZWERK.md` „SMB Stufe 1“):
  `SMBCLI.EXE` (SMB 2.0.2/2.1, NTLMv2 in SPNEGO, Signatur HMAC-SHA256,
  dir/cd/get/put/del/md/rd), `crypto.c` + MD4/MD5/HMAC-MD5, Zufall in
  `apps/rnd.c`; in QEMU gegen Samba 4.19 (signing mandatory) geprüft –
  Testserver: `smbd -D -s /tmp/claude-0/smb/smb.conf` (ncalrpc dir und
  /run/samba anlegen). Offen: Domäne, SMB 3.
- NET USE erledigt (20.11.2026, Entscheidung des Nutzers „Ring 3“ wie
  FUSE; `docs/NETZWERK.md` „SMB Stufe 2“): Kernel `kernel/ufs.c` (KTEXT4,
  FAPI 5Dh `FAPI_UFS`, Laufwerk mit `ufs_driver`, Blockgerät `DRV_UFS`),
  Dienst `SMBCLI --serve X:` (Verzeichnisliste mit 8.3-Ersatznamen im
  Segment, Handles 0–2 zu), `NET.EXE` (Kennwort über eine Datei in
  %TEMP%, EXEC_DETACH). Testskript QEMU `/tmp/claude-0/smb/run2.sh`.
  Wiederverbinden erledigt (Wunsch des Nutzers, Reihenfolge danach:
  Domäne, Sperren, SMB 3): `sconnect`/`reconnect` in SMBCLI, offene Dateien
  neu geöffnet, Auftrag einmal wiederholt; Tests run3.sh/run4.sh (Samba
  mit `pkill smbd` ganz beenden – `-x` trifft das Kind nicht).
  Domäne Stufe 1 Kerberos erledigt (20.11.2026, `docs/NETZWERK.md`
  „Domäne Stufe 1“): `apps/krbcrypt.c` (SHA-1, PBKDF2, AES-256-CTS, RFC
  3961/3962; Rechner-Test `tools/krbtest.*`), `apps/krb5.c` (AS/TGS,
  GSS, Ablage %TEMP%\KRB5CC.DAT, Uhr vom KDC), KINIT/KLIST/KDESTROY,
  SMBCLI `-k`, NET USE von selbst mit Kerberos. Test-DC im Scratchpad
  (Samba-AD ATDOS.TEST, `samba-tool` nur mit `python3.12`, Start
  `/tmp/claude-0/ad/start.sh`, QEMU-Tests `/tmp/claude-0/ad/q/k*.sh`,
  Benutzer test/administrator, Kennwort Geheim123!). SMBCLI-DGROUP danach
  60.618 Byte + 4 KB Stapel – voll. Stufe 2 DOMJOIN erledigt
  (`apps/task_domjoin.c`, LDAP + SASL GSSAPI mit Vertraulichkeit,
  `krb_wrap`/`krb_unwrap`, Ablage `\DOS\SYSTEM\DOMAIN.KEY`; TCPIP gibt
  Puffer im TIME_WAIT ohne Handle sofort frei; Test-DC braucht die SPN
  `ldap/dc1.atdos.test` – `samba-tool spn add` mit python3.12; Test
  `/tmp/claude-0/ad/q/j1.sh`). RC4-HMAC als Rückfall (Konto des Nutzers
  hatte nur RC4: KRB-Fehler 14; geprüft per Testbau nur mit Etype 23).
  Stufe 3 Anmeldung erledigt (21.11.2026, `docs/NETZWERK.md` „Domäne
  Stufe 3“): `LOGON.EXE` (Ticket, KDC-Prüfung über das host-Ticket mit dem
  Rechnerschlüssel, Umgebung über FAPI_SETENV `ENV_CALLER`, Heimlaufwerk
  per LDAP + NET USE), LDAP-Teil von DOMJOIN in `apps/ldapc.c`, DOMJOIN
  setzt msDS-SupportedEncryptionTypes 24, KINIT-Realm aus DOMAIN.KEY/DHCP.
  Test `/tmp/claude-0/ad/q/l1.sh` (homeDirectory des Benutzers test per
  ldbmodify, Freigabe `daten`). HOSTS/HOSTNAME (Anregung des Nutzers,
  21.11.2026): `\DOS\SYSTEM\HOSTS` bzw. `%ETC%\HOSTS` in net_lookup
  (Ring 3, vor dem DNS), `HOSTNAME.EXE` + Datei `HOSTNAME`, FAPI_NET
  `NET_HOSTNAME` (7), COMPUTERNAME; LOGON/HOSTNAME nur auf Diskette 2
  (Diskette 1 voll). Stufe 4 erledigt: `DOMJOIN /RENEW` (Kennwortänderung
  delete+add als Rechner selbst, `pwnew` in DOMAIN.KEY gegen Abbruch,
  LOGON nach 30 Tagen und bei unterbrochenem Wechsel; DOMAIN.KEY 576 Byte,
  524 weiter lesbar). Ausweichen auf andere DCs (krb5.c `krb_kdc_list`/
  `krb_kdc_next`, Adressen des Domänennamens, je 4 s; `docs/NETZWERK.md`
  „Domäne: Ausweichen“; Test mit DC2 + FS1 an der Brücke: `/tmp/claude-0/
  fs/start.sh` (nach Neustart des Containers `net.sh`), `/tmp/claude-0/lk/
  fo/fo.sh`). Sperren über das Netz Stufe 1 erledigt
  (`docs/NETZWERK.md` „SMB Stufe 3“): FAPI 5Eh `FAPI_FILELOCK` -> ufs.c
  `ufs_lock` -> `UFSOP_LOCK` -> SMB2 LOCK, `IFS_LOCKED`/`FAPI_ERR_LOCKED`
  (FFF2h), Box 110Ah reicht an den Kernel weiter (21h). Test zwei QEMU
  gleichzeitig mit `/tmp/claude-0/lk` (LK.COM A/B, go2.sh gegen den
  eigenständigen smbd – der Test-DC verliert Freigabeeinträge, AD-Samba
  dafür anhalten). NET USE /PERSISTENT + /RESTORE (LOGON stellt wieder her, `NETUSE.LST`, ohne Kennwortliste) erledigt (21.11.2026, `docs/NETZWERK.md`, Test `/tmp/claude-0/ad/q/p1.sh 1|2`). Freigabemodi beim Server erledigt (21.11.2026, `docs/NETZWERK.md` „SMB Stufe 4“: `OPEN_DENY*` in CX von FAPI_OPEN/CREATE, `ifs_share` -> `fapi_ufsreq.mask`, SMBCLI `share_of`, `IFS_INUSE`; Test `/tmp/claude-0/sh/go.sh`). SRV (`NET_FAM_SRV`), Ticket erneuern (`krb_renew`/`krb_tgt_fresh`, `KINIT /R`) und SMBCLI -k ausweichen erledigt (21.11.2026, `docs/NETZWERK.md`, Test `/tmp/claude-0/lk/srv/srv.sh`). DOSKERN Stufe 1 (DEM herauslösen) erledigt (21.11.2026): `include/dem.h`, `kernel/dem.c` (KTEXT4), `kernel/redir.c` nur noch Eingang, `kernel/dembox.h`; Kontext `dem_ctx` (4. Block in ctx_tab). DOSKERN Stufe 2 erledigt (21.11.2026): `atdoscm/` -> `\DOS\MDOS\ATDOSCM.SYS` (Real Mode, tiny, an 0060:0000; Verteiler, MCB, SFT/JFT/CDS, EXEC/Ende, CON, Strg+C über `ctrlc_stub`), Dateien über INT E0h 30h (redir.c `redir_cm`), E0h 31h = eigener Kern (`box_cm`, v86_fgbox zählt ihn als DOS-Box), kernel.c `load_cm`, DOSBOX.INI `DOS_KERNEL=ATDOSCM.SYS` (Vorgabe bleibt FreeDOS), BOXSHELL `owncm` ohne Redirector/CDS-Abgleich; geprüft QEMU (FreeCOM, MEM, Digger, DOOM 1.9 Timedemo mit SB) und 86Box 386DX/40 – Test-VM `/tmp/claude-0/86b/cm386`. Lehre: FreeDOS-MEM fragt UMBs mit 5803h BX=1 – ohne UMBs Fehler 1, sonst „UMB Kette beschädigt“. Stufe 3 erster Teil (21.11.2026): `tools/bioscmp.sh DIR cm` – DOS-Teil gleich MS-DOS 6.22; FCB (`atdoscm/fcb.c`), DPB-Liste LoL+0 (fehlte: `MEM /D` hing), UMBs per XMS 10h wie DOS=UMB (SC-Block 9FFFh, 5803h); geprüft QEMU + 86Box 386DX/40. Stufe 5 (Entscheidung des Nutzers, 21.11.2026: „Stufe 5“): ATDOSCM.SYS ist Vorgabe aller Boxen (kernel.c `BOX_DOS`), FreeDOS über `DOS_KERNEL=FREEDOS.IMG` in DOSBOX.INI (Rückfall, wenn die Datei fehlt); dafür DOS=HIGH vorgezogen – ATDOSCM als DOS-EXE gelinkt (CGROUP Code ab Offset 10h nach FFFF:0010, DGROUP mit Segment LTEXT = Eingänge unten bei 0060), A20 beim Programmstart aus (EXEPACK), INT-21h-Eingang schaltet bei Umlauf ein; MSCDEX im INT-2Fh-Eingang von ATDOSCM (BOXSHELL hängt sich bei `owncm` nicht ein); `tools/bioscmp.sh DIR fd` = FreeDOS-Box. Stufe 3 Rest (21.11.2026): 5Eh/5Fh, INT 2Fh 12xxh (`atdoscm/dosint.c`), Rahmen wie SAVE_WORLD, Kern ab 0070h, LoL bei DS:0026h (MS-DOS-MEM liest über 2F 1203h an festen Stellen), LoL+63/66/68 wie FreeDOS. Lehre: MS-DOS-MEM als Maßstab in derselben Box laufen lassen (MKDOSIMG aus `/tmp/claude-0/vcmp/s-ms622.img`, `[MEM.EXE] DOS_KERNEL=V.IMG`). Lehre: in Watcom-C stehen Eingänge aus LTEXT als `extern char x[]` (Datensymbol `_x`), nicht als Funktion – sonst falscher Bezug. Stufe 4 (21.11.2026): INT 24h/25h/26h, `\DOS\MDOS\CONFIG.SYS` der Box (`atdoscm/config.c`: DEVICE=/DEVICEHIGH= für Zeichentreiber, BUFFERS=, BREAK=), LOADHIGH über `mem_alloc_prog`; geprüft QEMU, 86Box 386DX/40 und DX4-100 (Test-VM `/tmp/claude-0/86b/cmdx`). Lehre: DOS/4GW sucht in der IVT zwei gleiche benachbarte Vektoren als freie Plätze und kreist sonst ewig – 60h–66h stehen wie beim BIOS auf 0. DOSKEY (von MS-DOS) und COMMAND.COM 4.0 (`msdos4/COMMAND4.COM`, MIT, gebaut mit `tools/msdos4.sh` in dosbox-x, Patch nur der Versionsprüfung; Platte und Setup-Diskette 3, `HDMDOS`) erledigt, Stufe 4 abgeschlossen. Netz in der Box Teil 1 (23.11.2026, `docs/DOSKERN.md` „Stand N1“): `DEM_NETINFO` (24), Box-Kern beantwortet 2Fh 1100h/B800h/B809h, 21h 5E00h, 5F02h/05h und 4409h für NET-USE-Laufwerke (fern, CDS 8000h) – nur mit Netz, Stand je EXEC (`net_sync`); geprüft QEMU + 86Box 386DX/40 NE2000 gegen Samba (Testprogramm im Scratchpad). COMMAND.COM 4.0 deutsch (`msdos4/patches/german.patch`, eigene Übersetzung; `<DIR>` bleibt wie im deutschen MS-DOS, Wunsch des Nutzers), dafür im Box-Kern 6523h, 2F 122Eh, INT-24h-Fehler vorab, Abbrechen bei eigenem Elternprozess; `drive_ok` legte die CDS beim Start bekannter Laufwerke nie an (DIR A: ohne Diskette zeigte C:). PATH aus der AUTOEXEC.BAT ohne `\DOS\MDOS`: BOXSHELL stellt es voran (`ab_mdos`, `BOXAUTO.BAT` bei /K). Lehre: Fehler in COMMAND 4.0 vorher mit der englischen Fassung gegenprüfen – alle drei Hänger lagen im Kern. Box-Kern auf dem 386 schneller (vom Nutzer gemeldet, 22.11.2026: MEM träge, Build 1008): FreeDOS-MEM liest MEM.DE byteweise, jedes Byte war ein Weg über INT E0h 30h in den Kernel – `atdoscm/file.c` hat jetzt einen Lesepuffer (1 KB, `rc_buf`; Lesen unter 512 Byte, jeder andere DEM-Aufruf verwirft ihn), `entry.asm` schaltet beim Stapelwechsel nicht mehr CLI/STI (MOV SS sperrt den nächsten Befehl ohnehin; ohne VME je eine Falle). Gezählt in QEMU: Fallen je MEM 50.177 -> 27.401, DEM-Aufrufe 5.200 -> 86; 86Box 386DX/40 4 MB: vier MEM 46 s -> 22 s, Ausgabe gleich, BIOSCMP unverändert, Box-Kern 1 KB größer. Danach (Nutzer: „Gedenksekunde“ vor der Ausgabe): FreeDOS-MEM liest MEM.DE in kitten.c Byte für Byte – `freedos/patches/mem-kitten.patch` (512-Byte-Blöcke, tools/freedos.sh wendet ihn an); Box-Kern ohne STI beim Eintritt (IF nur beim Warten auf Tasten, con.c `vsti`) und ohne CLI beim Rücksprung (erst Stapel zurück, dann InDOS), `bint` holt die Flags per LAHF statt PUSHF. Fallen je MEM 27.401 -> 3.172; 86Box 386DX/40: vier MEM 22 s -> 6 s. Dabei behoben (Fehler aus Build 1010): der Lesepuffer lieferte bei Lesen über sein Ende nur den Rest – Programme werten das als Dateiende (DOOM: „W_ReadLump: only read 96 of 132“); jetzt Schleife bis voll. Geprüft QEMU (DOOM-Timedemo, MEM, BIOSCMP gleich, Strg+C wie vorher) und 86Box 386DX/40. INT 25h/26h fertig wie MS-DOS 7 (Nutzer, 22.11.2026): Laufwerkssperre 440Dh 4Ah/6Ah (DEM `DEM_DLOCK` = FAPI_OPENDRIVE mit Sperre, Handle je Box in `struct rbx`), Schreiben `DEM_ABSWRITE`, 7305h, INT 25h/26h auf FAT32 0207h; Box-Kern `dlock_fn`/`dlock_end`/`abs7305` (dosint.c). Einzelheiten und Prüfung in `docs/DOSKERN.md` (INT 25h/26h). Grenze: Laufwerk mit SWAPPER.DAT oder LOOP-Abbild nicht sperrbar. LOCK/UNLOCK wie MS-DOS 7 (Hinweis des Nutzers: NT-Installation über eine Win98-Startdiskette): `apps/lock.asm` (Diskette 3), Sperre gehört der Shell (DX 4C4Bh), DEM sperrt mit `DRV_OPEN_OWNER` – der Besitzer darf weiter Dateien benutzen (`vol[].locked` = Task + 2). Lange Dateinamen in der Box (INT 21h 71xxh) und 440Dh 0871h (Wunsch des Nutzers, 22.11.2026): `atdoscm/lfn.c`, DEM `DEM_LPATH`/`DEM_LFIND`/`DEM_FCLUS`, alte Aufrufe nehmen lange Pfadteile wie Windows 95 (`is_long`); Einzelheiten und Prüfung (QEMU, 86Box 386DX/40 FAT32) in `docs/DOSKERN.md`. Dafür FREEDOS.IMG auf Setup-Diskette 3 (Diskette 2 war voll). DEFRAG von MS-DOS 6.22 in der Box (Frage des Nutzers, 22.11.2026): 2Bh/2Dh prüfen das Datum (DESQview-Abfrage), echter DPB/BPB aus dem Bootsektor, 440Dh 0867h, 21h 55h, Blocktreiber im DPB, FASTOPEN-Tabelle bei DS:0D30h – DEFRAG liest FAT und Verzeichnisse, meldet dann aber noch „FASTOPEN entdeckt“ (zurückgestellt – Entscheidung des Nutzers, 25.11.2026: „nicht wichtig“; `docs/DOSKERN.md`). Testprogramm im Scratchpad `/tmp/claude-0/s5/abs` (DSK.COM, r86.sh). SMB 3 kommt in 6.4 (Entscheidung des Nutzers, 21.11.2026), zusammen mit dem eigenen Box-Kern – SMBCLI/NET USE können 3.0/3.0.2/3.1.1 mit AES-GMAC/-CMAC, Prüfung der Server-Signaturen, VALIDATE_NEGOTIATE (3.0.x) und Verschlüsselung AES-128/-256 GCM/CCM (`apps/smb3c.c`, SHA-512 in `apps/sha512.c`; `docs/NETZWERK.md` „SMB 3“; Test `/tmp/claude-0/smb/go3.sh` mit smb.conf-Zusätzen, nach Container-Neustart vor dem Test-DC `/tmp/claude-0/fs/net.sh`). Lehre: DGROUP von SMBCLI ist voll – große Puffer, die nur kurz leben, hinten in `tx` legen. NET wie Windows (Wunsch des Nutzers, 22.11.2026; `docs/NETZWERK.md` „NET wie unter Windows“): HELP/HELPMSG/CONFIG/STATISTICS/TIME in NET.EXE (Zeitzone über `apps/tz.c`, aus SNTP), VIEW über `SMBCLI --view` (srvsvc per DCE/RPC), USER/GROUP/ACCOUNTS /DOMAIN in `NET1.EXE` (LDAP); NET/NET1 auf Setup-Diskette 3 (`HDDOS3`; NET1 seit 27.11.2026 als Hilfsprogramm in `\DOS\SYSTEM`, `HDSYS3`, Wunsch des Nutzers). SMBCLI `-m SMB2` / NET USE `/NOSIGN` (22.11.2026, für 5.x gebaut, gleiche Dateien): nur SMB 2.0.2/2.1, signiert nur auf Verlangen des Servers – auf dem SCAT 1 MB in 38 s statt ~9 min (SMB 3.1.1); SMBCLI danach 64.428 Byte. NET sucht SMBCLI/NET1 zuerst in \DOS des COMSPEC-Laufwerks, dann im PATH (`prog_path`; vorher scheiterte NET USE nach dem Start von Diskette 1, gefunden auf 5.x, 22.11.2026). Tests `/tmp/claude-0/ad/q/kn.sh`, `ku.sh` (Test-DC). Z: als Netzlaufwerk (auf 5.x gemeldet, 22.11.2026): das Vorlade-Laufwerk der CONFIG.SYS (PRE_DRIVE) blieb nach dem Start gesperrt (DIR Z: „Ungültiges Laufwerk“) – die Prüfungen gelten nur noch, solange `pre_on` steht (`IS_PRE`, kern.h); in QEMU geprüft. ISA-DMA über 16 MB (Frage des Nutzers, 22.11.2026: 386/486 mit mehr als
16 MB und ISA-Karten): alles, was ein ISA-Gerät per DMA anfasst, kommt
aus mem_alloc_low/kseg_dma (DMABUF je Task, Schreibpuffer, Spurpuffer,
SB-Puffer, Auslagerungspuffer). Zwei Lücken für ISA-Busmaster (AHA-154x/
BusLogic, 24 Bit) behoben: Treiber kommen jetzt unter 16 MB (load_image
nimmt für FX_FLAG_DRIVER mem_alloc_low, sonst Rückfall) – AHA154X.SYS legt
Mailboxen/CCBs in sein DS; bc_wb ohne Task-Kontext schreibt Blöcke über
16 MB über einen eigenen 512-Byte-Puffer unter 16 MB (`bc_bsel`, nur bei
mehr als 16 MB RAM angelegt). Geprüft in 86Box (486SP3C, 32 MB, AHA-1542C,
Start von der Adaptec-Platte) mit einem Testbau, der alles ab 20 MB
vergibt und bc_wb immer ohne Kontext schreibt: vorher „Startpartition
nicht gefunden“, jetzt XCOPY \DOS (158 Dateien) gleich, fsck sauber.
Testfalle: das Board 486SP3 hat einen NCR 53C810 eingebaut – eine Platte
an „SCSI-Bus 0“ hängt dort am NCR, nicht am Adaptec.
Startmeldung der Auslagerungsdatei (Wunsch des Nutzers, 22.11.2026: auf den 386 mit 2/4 MB überraschte die von selbst angelegte Datei): ohne SWAPPATH= steht darunter „(wenig RAM; SWAPPATH=OFF in CONFIG.SYS schaltet sie ab)“ (swap.c); in QEMU mit 4 MB geprüft.
- TLS Stufe 1 erledigt (20.11.2026, Stand und Prüfung in
  `docs/NETZWERK.md` „TLS“): `apps/crypto.c` (SHA-256, HMAC, PRF, AES-GCM,
  X25519 – 286-Code, `mul16`, auf dem Rechner per `tools/cryptotest.*`
  gegen Python geprüft), `apps/tls.c` (TLS 1.2 ECDHE-X25519 + AES-128-GCM,
  EMS, SNI), WGET https mit `--no-check-certificate`; FAPI 5Ch
  `DosRandom` (Entropie-Pool, start.asm `ENTMIX` in irq1/irq_common).
  Testfalle: für ECDSA-Zertifikate muss secp256r1 in supported_groups
  stehen. Stufe 2 erledigt (`apps/pki.c`: SHA-384/512, Montgomery-RSA
  bis 4096 PKCS#1/PSS, ECDSA P-256/P-384, X.509; Kette gegen
  `\DOS\SYSTEM\CACERT.PEM` aus `certs/cacert.pem` – Mozilla über curl,
  MPL-2.0 –, Name, Gültigkeit ±1 Tag; WGET prüft jetzt standardmäßig,
  `--ca-certificate=`; geprüft Rechner `tools/pkitest.*` 469 Fälle, QEMU
  mit Test-CA, 86Box 386). Testfalle: in Watcom gilt `__far` in
  `const u8 FAR *a, *b;` nur für `a` – jeden Zeiger einzeln vereinbaren.
- VirtIO für Proxmox/QEMU (Wunsch des Nutzers, „letzter Schmankerl“ von
  6.x, nach dem Netzwerk): legacy/transitional-Geräte (1AF4h:1000h–103Fh,
  I/O-BAR, Warteschlange am Stück im Speicher, Seitennummer 32 Bit) –
  bei i440fx (Vorgabe in Proxmox) haben die Geräte den Legacy-Teil; q35
  mit PCIe-Ports schaltet ihn ab, dann nur VirtIO 1.0 über MMIO-BARs,
  evtl. 64 Bit über 4 GB (ohne PAE nicht erreichbar) – zuerst nur
  legacy, Startmeldung bei reinem 1.0-Gerät. Reihenfolge: virtio-blk
  (Platte), virtio-scsi (Platten + CD, Sperrgruppe), virtio-net,
  virtio-balloon (passt zum dynamischen Cache: Seiten abgeben/zurück-
  holen), virtio-serial mit qemu-guest-agent (Proxmox: Herunterfahren,
  IP-Anzeige), virtio-rng. Start von virtio-blk braucht das SeaBIOS-
  INT 13h nur für Bootsektor/preload.
- UEFI (Entscheidung des Nutzers: ab 7.0, mit dem 32-Bit-Kernel): Lader wechselt aus Long Mode in den 32-Bit-
  Protected-Mode. Ersatz für alles, was heute im Real Mode vom BIOS kommt
  (Speicherkarte, Plattenparameter, Zeichensätze, Vorladen von CONFIG.SYS)
  über UEFI-Dienste vor ExitBootServices. Nötig: Konsole im GOP-Framebuffer
  (oberhalb 16 MB, kein B8000h), AHCI/NVMe statt IDE, xHCI/USB-Tastatur
  (oft keine PS/2-Emulation), APIC/HPET, falls PIC/PIT fehlen. 6.0 (Ziel
  P3B-F, hat noch BIOS) braucht UEFI nicht; bis dahin laufen Boards mit
  CSM (bis ~2020) und VMs.
- `COUNTRY=` richtig auswerten (Wunsch des Nutzers, ohne Vorrang – es
  gibt auch andere Länder): heute nimmt der Kernel die Zeile nur an, AT-DOS
  ist fest deutsch, die Box fest `COUNTRY=049,437` (freedos/CONFIG.SYS).
  Ziel: Land aus der CONFIG.SYS für Datum/Zeit/Zahlen/Währung in CMD und
  den Werkzeugen (FAPI-Abfrage wie OS/2 DosGetCtryInfo) und an die Box
  weiterreichen.
  Stufe 1 (Land) erledigt (in QEMU geprüft: `COUNTRY=001,437` -> DIR
  `11/12/2026  06:54p  2,315`, DATE fragt „(MM/TT/JJ)“, TIME 12 h,
  `command /c date` in der Box „mm-dd-[cc]yy“; `SET COUNTRY=046` -> DIR
  `2026-11-12  18.54  2 315`, DATE „(JJ-MM-TT)“): statt eines FAPI-
  Aufrufs (DGROUP des Kernels hat noch ~70 Byte) legt der Kernel
  `COUNTRY=nnn` wie LONGNAMES= in die Systemumgebung – jede Sitzung erbt
  es und kann es mit SET ändern. `apps/country.h` (per #include) hat die
  Tabelle wie MS-DOS 5/6 (27 Länder: Datumsfolge/-trenner, Zeittrenner,
  12/24 h, Tausender/Dezimal, Währung, übliche Codepage), `ctry_init`
  (Vorgabe 049), `ctry_date` (4-stelliges Jahr), `ctry_time`, `ctry_dpat`;
  `CTRY_MIN` nur Tabelle/Trenner. Benutzt von CMD (DIR, DATE mit Umordnen
  der Eingabe, TIME, PROMPT $D/$T, Tausendertrenner in put_numx) und FM
  (Datumsspalte, Größen). Box: `BOX_READ` ersetzt im gelesenen Sektor des
  Startabbilds `COUNTRY=049,437,` durch das Land (`box_ctry`, Datei
  bleibt unverändert) – FreeDOS lädt es aus seiner COUNTRY.SYS.
  Stufe 2 (Codepages, Unicode Stufe 2) erledigt (in QEMU geprüft mit
  `CODEPAGE=850,437`: CHCP zeigt „850“ und „850 437“, TYPE einer Datei mit
  9Dh/D5h zeigt unter 850 Ø/ı, unter 437 ¥/╒; der VFAT-Name „Øre
  Test.txt“ einer Diskette erscheint unter 850 richtig, unter 437 als
  `_re Test.txt`; `CHCP 852` ohne Vorbereitung abgelehnt; XCOPY auf das
  EA-Laufwerk C: legt für ihn einen W-Satz an, fsck sauber; die Box
  startet mit `COUNTRY=049,850`): wie OS/2 `CODEPAGE=850,437` (bis
  `NCP` 4, erste gilt beim Start), systemweit (der Zeichensatz der Karte
  gilt für alle Sitzungen). Zeichensätze `freedos/cp/CPnnn.FNT` (6.400
  Byte: 8x16, 8x8, Unicode 80h–FFh; tools/mkcp.py aus den UPX-gepackten
  CPI-Dateien von FreeDOS cpidos 3.0a, GPL v2 – mit upx -d entpacken,
  Herkunft in freedos/README.txt; nur auf atdos-hd.img, auf der Diskette
  fehlt der Platz) -> `\DOS\SYSTEM`. kernel.c `cp_load` (vor der Shell,
  Startlaufwerk eingehängt) liest sie in ein Kernelsegment `cp_sel`,
  `cp_set` setzt `cp_utab` (aktive Tabelle, fat.c) und `cp_fontlin`
  (vio.c `load_font` nimmt dann die Datei statt des ROM) und ruft
  `vio_refont` (hw_lines = 0, redraw). FAPI 56h `FAPI_CODEPAGE`
  (DosGetCp/DosSetCp/DosCpList), CMD `CHCP` (ohne Zahl: aktiv +
  vorbereitet). fat.c: cp2uni/uni2cp über die aktive Tabelle; Sätze `L` in
  EA DATA. SF sind fest CP437 – ea_load rechnet sie über Unicode in die
  aktive Codepage um (Unpassendes `_` mit UTF-16 wie ein W-Satz), ea_add
  schreibt `L` in CP437 oder, wenn ein Zeichen dort fehlt, `W` aus der
  Codepage (`uni437`, `w437`). 8.3-Kurznamen bleiben wie bei MS-DOS
  Bytes der OEM-Codepage. ISO9660.IFS holt die Tabelle bei jedem
  Einhängen über den neuen DevHlp `DH_CPTAB` (21: BX 0 Selektor, 1
  Offset, Selektor 0 = 437). Box: BOX_READ setzt auch die Codepage in
  `COUNTRY=049,437,` ein. DGROUP danach 65.528 Byte (8 frei!) – vor
  weiteren Daten im Kernel erst Platz schaffen. Offen: Codepage je
  Sitzung wie OS/2.
  CHCP wirkt sofort auf alle Namen (vom Nutzer gemeldet: griechische
  Namen nach Neustart + CHCP 737 weiter `____`; in QEMU mit Joliet-CD
  `genisoimage -input-charset utf-8 -J` und CODEPAGE=850,737 geprüft):
  ea_load merkt die Tabelle (`ea_ctab`) und rechnet bei anderer
  Codepage neu um; ISO9660.IFS holt die Tabelle bei jedem Aufruf statt
  nur beim Einhängen. name_for: Bytes über 7Fh, die in CP437 nicht
  dasselbe Zeichen oder ein Kleinbuchstabe sind (`oem83`), bekommen
  einen langen Eintrag/EA-Satz – vorher landete „Ελλάδα“ unter 737 als
  8.3-Name mit rohen 737-Bytes (unter 850 dann `äóóßøÿ`).
  FM-Rahmen unter 850 (vom Nutzer gemeldet: Ð, Ã, Â statt ╤ ╟ ╢):
  gemischte Rahmenzeichen nur unter 437, 737, 860–863, 865, 866
  (`cp437()` in task_fm.c), sonst ╦ ╠ ╣. Die anderen Programme benutzen
  solche Zeichen nicht (grep nach B5–B8, BD, BE, C6, C7, CF–D8).
  Verzeichnisse lesen (vom Nutzer gemeldet: DIR eines alten Windows-
  Verzeichnisses in der Box auf dem 386DX/40 sehr langsam): fat_readdir
  lief für jede Nummer ab Eintrag 0 – DIR über n Dateien kostete n²/2
  Einträge, in der Box doppelt (der Redirector fragt want - 1 nach). Jetzt
  Lesemerker `rd_drive/rd_dir/rd_want/rd_i0/rd_i1`: dieselbe oder die
  nächste Nummer geht an der gemerkten Stelle weiter; MARK (jede Änderung)
  und dir_cache_reset vergessen ihn. In QEMU: DIR über 800 lange Namen in
  CMD vollständig.
  Vom Nutzer in 86Box bestätigt (14.11.2026, Build nach 8e56ded): DIR im
  alten Windows-Verzeichnis (386DX/40) in CMD und Box deutlich schneller;
  griechische Namen nach Neustart + CHCP 737 (Joliet-CD, groß und klein);
  FM-Rahmen unter 850; ebenso die übrigen Fehlerbehebungen dieses Tages:
  P3B-F startet mit automatisch erkannter Platte (rm_read CHS zuerst),
  DOOM 1.9 in einer Box mit COMMAND startet nach dem Beenden nicht mehr
  neu, gebundenes EDIT danach normal, SB 1.0 spielt durch (find_irq),
  DOSKEY /MACROFILE mit `doskey name=text`-Zeilen, MSD in der Box zeigt
  XMS/EMS. Unter CHCP 737 erscheinen die festen deutschen Umlaute der
  Meldungen griechisch („DatentrEger“ – 84h ist dort Ε): erwartet, die
  Texte sind CP437 (mehrsprachige Programme, s. unten).
  Tastaturbelegungen je Codepage erledigt (Wunsch des Nutzers; in QEMU
  geprüft mit `CODEPAGE=850,865,852`: DK unter 850 æ ø å Æ Ø Å ½ @ [ |,
  Feststelltaste macht Æ/Ø, unter 437 meldet KEYB 5 fehlende Zeichen;
  `KEYB SV,865`; PL unter 852 ą ł ż Ą Ł Ż ó Ó ś Ś mit AltGr, Umschalt+
  AltGr und Feststelltaste; Ó in CMD, EDIT und in der Box): `.KBL`
  Version 2 = "KBL" 02h, Kennung, 4 × 90 Worte Unicode (normal, Umschalt,
  AltGr, Umschalt+AltGr), 728 Byte (`KBL2_SIZE_BYTES`); Version 1 (CP437,
  3 Ebenen) bleibt gültig, die eingebaute GR (kbd_gr.h) ist Version 1.
  kbd.c: Belegung nicht mehr in DGROUP (276 Byte frei, DGROUP 65.252),
  sondern im Kernelsegment `kbd_sel` (Kopf, 4 × 90 abgeleitete Bytes, 4 ×
  90 Worte Vorlage); `kbd_derive` setzt die Bytes über `cp_from_uni`
  (fat.c, aktive Tabelle; § und ¶ fallen auf 15h/14h zurück) und zählt,
  was fehlt – cp_set ruft es bei CHCP. `up_uni` (Feststelltaste: Latin-1,
  Latin Extended-A, griechisch, kyrillisch); AltGr + Umschalt nimmt die
  vierte Ebene, sonst die dritte. FAPI KbdSetLayout -> Zahl der
  fehlenden Zeichen. mkkbl.py: US, GB (aus den CP437-Tabellen), FR, SP,
  IT, DK, NO, SV, PL ohne Tottasten (Akzente sind Zeichen), kein € (keine
  Codepage hier hat es). KEYB: `KEYB xx,nnn` stellt vorher die Codepage
  um. Lehre: E0h ist in 852 (Ó) und 737 (ω) ein Buchstabe, aber auch die
  Kennung grauer Tasten – graue Tasten haben immer Scancode 47h–53h:
  `KEY_EXT(c, sc)` in fapi.h statt `c == 0 || c == 0xE0` (CMD, EDIT, FM,
  LESS, MSD, TASKMAN, Stub); die Box gibt ein getipptes E0h wie Alt+224
  mit AH = 0 (FreeCOM hielt es sonst für eine graue Taste). Dabei
  behoben: die Box-CONFIG.SYS bekam `COUNTRY=049,852` – das Paar kennt
  die COUNTRY.SYS von FreeDOS nicht („could not find country info“);
  `box_cp` gibt der Box nur Paare, die es dort gibt, sonst 850.
- Unicode (Wunsch des Nutzers, abgestimmt in drei Stufen): (1) Datei-
  namen verlustfrei, bald: heute wird jedes Zeichen außerhalb CP437 beim
  Lesen eines VFAT-Namens zu `_` (`lat2cp`) und so auch ins Ziel kopiert;
  der Kernel soll die UCS-2-Namen beim Kopieren/Umbenennen/Verschieben
  unverändert weiterreichen, Programme bekommen weiter die CP437-Fassung.
  EA-Format: Sätze in `EA DATA. SF` speichern den Namen heute als CP437 –
  neues Satzformat mit Kennbyte und UTF-16/UTF-8, bevor viele Platten mit
  EA-Namen unterwegs sind (alte Sätze weiter lesbar). (2) Codepages in
  6.x wie MS-DOS 5/6 und OS/2, zusammen mit `COUNTRY=`: `CHCP` 437/850/
  852 … wirklich umschalten, Zeichensatz laden (`load_font`),
  Umwandlungstabelle UCS-2 <-> Codepage im Kernel. (3) Unicode-
  Schnittstellen für Programme (W-Aufrufe wie Win32) erst mit 7.0 und
  der Grafikoberfläche – der VGA-Textmodus hat nur 256/512 Zeichen.
  Zeitlinie: NT 3.1 (1993) Unicode, OS/2 blieb bei Codepages.
  Stufe 1 erledigt (in QEMU geprüft: FAT16 mit per mtools angelegten
  Namen – 日本語.txt, Ελλάδα 2026.txt, α░β Test.txt, Кириллица\Привет
  мир.txt – per XCOPY auf FAT32 (VFAT) und FAT16 (EA), MOVE in einen
  Unterordner, COPY *.txt, Joliet-CD (genisoimage -J) -> FAT32: mtools
  zeigt überall die Originale; CHKDSK sauber, CONVERT F: /LFN:VFAT ->
  /LFN:EA -> /LFN:VFAT mit gleichem mdir, fsck sauber). Aufbau (fat.c):
  Tabelle `cp_uni` (ganze CP437, ersetzt lat2cp – vorher wurden auch
  CP437-Zeichen außerhalb Latin-1 beim Schreiben zu `_`), `uni2cp`.
  Namensgedächtnis im Kernelsegment von fat.c (`UNI_KSIZE`, hinter EA-
  Namenspuffer und Sprungindex): je Task (+1 für current < 0) Mitschrift
  `UNI_CAP` (lfn_feed schreibt die UCS-2-Einheiten mit, `lfn_lossy` im
  Kontext) und W-Puffer `UNI_WB`, dazu zwei Hälften zu 16 KB mit
  [Task+1][Länge][CP437][UCS-2] (`uni_note`/`uni_find`, volle Hälfte ->
  die andere wird geleert). Gemerkt wird nur, wo ein Name ans Programm
  geht oder ein Pfadteil passt (`uni_take_lfn`/`uni_take_ea` in readdir,
  lookup_name bei Treffer, namepath) – nicht bei jedem gelesenen Eintrag.
  Anlegen: new_entry_lfn nimmt die UCS-2 aus dem Gedächtnis, name_for
  erzwingt dann einen langen Eintrag (`___.txt` aus Japanisch wäre sonst
  ein gültiger 8.3-Name mit NT-Bits), ea_add schreibt Satz `W` (Länge in
  Zeichen, UTF-16LE). Nur derselbe Task: COPY/XCOPY/MOVE/FM lesen und
  schreiben selbst; ein anderer Task, der zufällig `___.txt` anlegt,
  bekommt nichts. DOS-Boxen sehen nur 8.3 (Kurznamen) – dort gibt es
  keinen langen Namen zum Mitnehmen. ISO9660.IFS: eigene cp_uni,
  schreibt in take() `uname` mit und meldet Treffer über den neuen DevHlp
  `DH_UNINOTE` (20) -> `uni_note_ext`. UFAT (ufat_lfn.c), ufat32_conv.c
  (Verzeichnis-Cluster umrechnen) und ufat_e2v.c kennen `W` (E2V_REC,
  e2v_lfn nimmt UTF-16 unverändert, v2e schreibt `W` statt `_`). DGROUP
  danach 65.312 Byte.
- Mehrsprachige Programme (Wunsch des Nutzers, für später, noch nicht
  begonnen): wie FreeDOS (Kitten/`NLSPATH`, `LANG=`) – Programme bringen
  ihre Meldungen in Deutsch und Englisch mit, gewählt über `LANG=DE|EN`
  (Systemumgebung, z. B. per `SET LANG=EN` in CONFIG.SYS; Vorgabe DE,
  sinnvoll auch aus COUNTRY= abgeleitet). Entwurf zum Abstimmen: Texte
  je Programm als Katalogdatei (`\DOS\NLS\NAME.DE`/`.EN`, Zeilen
  `Satz.Nr:Text` wie Kitten) mit deutschem Rückfall im Programm, oder
  beide Sprachen fest im Programm (kostet DGROUP – CMD, UFAT, FDISK
  sind knapp). Kernelmeldungen (Startzeilen, Fehler) zuletzt, dort ist
  DGROUP voll. Zuerst klären: Kitten-Format übernehmen (FreeDOS-Kataloge
  der Box nutzen schon NLSPATH/LANG=DE), welche Programme zuerst.
- Weitere Dateisysteme als `.IFS` (Ideen, Gespräch mit dem Nutzer
  12.11.2026, noch ohne Reihenfolge): je Modul ein Segment (64 KB), dazu
  `U<Name>.EXE` für CHKDSK/FORMAT. Grenzen: FAPI-Dateigröße/-Position 32
  Bit (über 4 GB bräuchte es 64-Bit-Aufrufe wie OS/2 DosOpenL),
  Sektornummern 32 Bit (2 TB), Namen nur so weit CP437 reicht (Unicode-
  Plan). **HPFS** (OS/2 1.2, 1989) passt in die Zeitlinie: lange Namen,
  EAs, B-Baum-Verzeichnisse; lesen + schreiben, UHPFS.EXE; Nachschlage-
  werke „Inside the HPFS“, Linux `fs/hpfs` (GPLv2). **NTFS** (NT 3.1,
  1993): Stufe 1 nur lesend (MFT, Run-Listen, residente Attribute,
  Index), Stufe 2 Schreiben nur auf sauber heruntergefahrene Volumes
  (sonst nur lesend einhängen), später UNTFS.EXE. Nachschlagewerke:
  Linux **ntfs3** (Paragon, seit 5.15, GPLv2-only – mit GPLv2+ verträglich,
  legt aber das Gesamtwerk auf v2 fest, nicht mit GRUB-Code mischen;
  ~25.000 Zeilen 32/64-Bit-C am Linux-Unterbau, also nicht übernehmbar,
  nur als Vorlage – besonders fürs Schreiben: Run-Listen, Bitmap,
  Attributliste, Indexknoten teilen, Fixups/USA, $LogFile nachspielen)
  und ntfs-3g (GPLv2+). **exFAT** (2006, Spezifikation seit 2019 offen)
  eher 7.0 mit USB. Kleinere: UDF, Rock Ridge, Minix.
- Idee: ext4 als `.IFS`, zuerst nur lesend (Vorbild: GRUB `ext2.c`, liest
  ext2/3/4 inkl. Extents; GPLv3+). Voraussetzung: Adaptec, Partitionstabelle,
  32-/64-Bit-Blocknummern im 16-Bit-Kernel. Schreiben (Journal, Prüfsummen)
  erst viel später, wenn überhaupt.
- DOOM-Nachbau „v2.02, Built Oct 9 1999“ erledigt (23.11.2026, Nutzer:
  „wenn die Hänger die Box kompatibler machen“): es ist Boom 2.02 (DJGPP,
  go32-Stub, Allegro; aus archive.org „doom-source-ports-dosbox“, nur zum
  Testen, nicht im Repository – Test /tmp/claude-0/boom/q/run.sh). Drei
  Funde: (1) Hänger in I_Init: Allegro setzt die Tastatur-LEDs direkt
  (EDh an 60h) und wartet per 64h Bit 0 auf FAh – v86.c `kb_out`
  bildet den Controller nach (Antworten FAh/EEh/AA/AB 83, 64h-Befehle
  20h/AAh/ABh/C0h/D0h, Datenbyte zu 60h/D1h–D4h; `kbr`/`kbc` je Box,
  64h Bit 0 solange eine Antwort aussteht), an die echte Tastatur geht
  nichts. (2) Danach Kernel-Panik #GP beim Rücksprung aus einer DPMI-
  Falle: Boom gab per 0001h den Selektor in DS frei – dp_int setzt nach
  jedem INT 31h ES/DS/FS/GS mit nicht mehr belegtem LDT-Selektor auf 0
  wie CWSDPMI. (3) Boom endet nach -timedemo mit exit(-1) = 255, CMD
  fragte „Stapelverarbeitung abbrechen“: task.ab/child_ab (Wort mit
  rc/child_rc, `RCAB`/`CRCAB` – erstes Codesegment war 8 Byte zu voll),
  FAPI_QCHILDRC mit BX = 1 liefert Bit 8 = vom System abgebrochen, CMD
  fragt nur dann (Stub: INT 21h 4Dh AH 1/2). Geprüft: QEMU (Boom
  Timedemo und Spiel, Strg+C bei SLEEP fragt weiter, DOOM 1.9 Timedemo,
  Sam & Max mit DOS/4GW 2.01a) und 86Box P3B-F (Boom 192 fps, DOOM 1.9).
  DOS/4GW 2.01a (Upload des Nutzers, nur zum Testen) lädt DOOM nur aus
  der LE-Datei ohne gebundenen 1.95 (Teil ab dem MZ-Stub bei 25214h).
