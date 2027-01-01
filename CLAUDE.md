# alt-dos

Hobby-Betriebssystem aus einer alternativen Zeitlinie: Microsoft führt das
Multitasking-DOS 4.0 (1986) als offizielle DOS-Linie fort, statt auf OS/2 zu
setzen. Spezifikation der ganzen Zeitlinie (DOS 5.0–9.0, FAPI, NT-Linie):
https://claude.ai/code/artifact/43b28dce-1011-46c8-ad1a-e3a2255adff8

Sprache im Projekt: Deutsch (Kommentare, Commits, Doku).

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

Fremde Programme, Abbilder und Daten nur zum Testen unter /tmp/claude-0, nie
ins Repository oder auf die Disketten. Doku (README, CLAUDE.md, `docs/`)
im selben Commit wie der Code nachziehen; gepusht wird direkt auf `5.x`.
Versionsnummer nur in der Datei `VERSION` (seit 14.12.2026, wie main;
build.sh erzeugt `build/atver.h`/`atver.inc`) – Versionstexte nie fest
schreiben.

## Aktueller Stand: AT-DOS 5.9.1 fertig (Zweig `5.9`, Release `v5.9.1`), Weiterarbeit auf `5.x` (5.10, Titel/VER seit 31.12.2026 „5.10“, `FAPI_VERSION` 0564h: Neben zählt * 10)

AT-DOS 5.6 ist fertig (Entscheidung des Nutzers, 23.12.2026: „Beide
freigeben“): Release `v5.6`, bleibt unverändert stehen, Text in
`docs/releases/5.6.md`.
**5.6.1 und 5.6.2 sind freigegeben** (Entscheidungen des Nutzers,
24.12.2026): ein Push auf `5.6` baut per CI das Release `v5.6.2`
(`--latest=false`, neueste ist die 6.6-Linie), `v5.6` und `v5.6.1` bleiben
stehen; weitere Korrekturen daher erst sammeln, dann als 5.6.3 mit
Testfassung (`docs/VERSIONEN.md`, `docs/releases/`).
**`5.6` bleibt eingefroren** (Entscheidung des Nutzers, 22.12.2026):
dorthin nur Fehlerbehebungen, einzeln per `cherry-pick -x` von `5.x`
(bei Bedarf 5.6.3) – nicht per Nachziehen auf den Stand von `5.x`. Alles
Neue nur auf `5.x`, es zählt seit 25.12.2026 zur 5.8 (Entscheidung des
Nutzers: die 5.7 ist eingefroren).

**5.7 ist freigegeben** (Entscheidung des Nutzers, 26.12.2026: „Beide
freigeben“): Zweig `5.7`, Release `v5.7`, Text in `docs/releases/5.7.md`.
**5.7.1 ist freigegeben** (Entscheidung des Nutzers, 27.12.2026): ein Push
auf `5.7` baut das Release `v5.7.1` (`--latest=false`), `v5.7` bleibt stehen.
Auf `5.7` nur noch Fehlerbehebungen, erst auf `5.x`, dann per
`cherry-pick -x`; erst sammeln, dann als 5.7.2 mit Testfassung. Neues nur
auf `5.x`.

**5.8 ist freigegeben** (Entscheidung des Nutzers, 28.12.2026: „Beide
freigeben“, zusammen mit der 6.8.1): Zweig `5.8` = Stand der Freigabe,
**eingefroren**, Text in `docs/releases/5.8.md`.
**5.9 ist freigegeben** (entschieden am 31.12.2026): zehn Neuerungen der 6.9
(`docs/VERSIONEN.md` „5.9“), Zweig `5.9` = Stand der Freigabe, **eingefroren**;
`v5.8.2` bleibt stehen. Korrekturen erst auf `5.x` sammeln, dann auf Wort des Nutzers per
`cherry-pick -x` als 5.9.2 mit Testfassung. Text in `docs/releases/5.9.md`.
**5.9.1 ist freigegeben** (entschieden am 01.01.2027, nur Fehlerbehebungen in
`TCPIP.SYS`): ein Push auf `5.9` baut `v5.9.1` neu (`--latest=false`), `v5.9` bleibt
stehen; Weiteres erst auf Wort des Nutzers als 5.9.2.
**Neues auf `5.x` ist die 5.10**, auch aus der 6.10.
**5.8.1 ist freigegeben** (entschieden am 31.12.2026, zusammen mit der 6.8.2):
`v5.8` bleibt stehen.
**5.8.2 ist freigegeben** (entschieden am 31.12.2026, zusammen mit der 6.8.3):
ein Push auf `5.8` baut das Release `v5.8.2` (`--latest=false`), `v5.8.1` und
`v5.8` bleiben stehen. Korrekturen erst auf `5.x` sammeln, dann auf Wort des
Nutzers per `cherry-pick -x` als 5.8.3 mit Testfassung.

**`WIN16.DLL`** (5.8, 25.12.2026, wie 6.8 auf main; `docs/VERSIONEN.md`
„5.8“): die Win16-Schicht liegt neben GUI.EXE und kommt erst mit dem ersten
Win16-Programm in den Speicher. Ein Linklauf, `tools/w16split.py` teilt
danach; GUI.EXE und WIN16.DLL gehören immer zusammen (gemeinsame Kennung,
beim Testen beide kopieren). Neue Win16-Quellen in `W16FILES` (build.sh), in
krnl.c/w16ldr.c auf `#pragma code_seg` achten; ruft die Oberfläche
Win16-Code, bricht der Bau ab, wenn der Aufruf nicht in `gui/win16.txt`
steht (nur, was ohne Win16-Programm nie läuft).

Erledigt (15.12.2026, vom Nutzer gemeldet 03.12.2026, Build 240.184):
Hänger der GUI nach dem Wechsel aus der Kompatibilitätsbox – `ldt_set`
löschte D_ALIAS, der Bildspeicher-Selektor blieb auf der Sicherung
(jetzt in vgagfx.c); dazu räumt die Box beim Start die 640 KB
(`rb_vacate`), das Abbild liegt in 4-KB-Stücken, die bei Speichermangel
zurückgehen, und das GUI-Symbol „DOS-Box“ schaltet zur laufenden Box
(`RB_SHOW`). 86Box SCAT geprüft, `docs/VERSIONEN.md` „Box neben der GUI“.
`_TEXT` hat seit 17.12.2026 6.613 Byte frei (vio.c nach KTEXT3, danach
VioDirect; build.sh prüft 65.520), am 28.12.2026 noch 1.660: Zusammenschieben
des Speichers steht seitdem in `kernel/segmove.c` (KTEXT3). Dort legte
Watcom den Selektor einer lokalen `__far`-Zeigervariablen nie ab, die auch
an Inline-Assembler ging (#GP in 86Box und QEMU) – die Karte daher immer über `MAP` ansprechen.

Beim nächsten Rückport mitnehmen (Wunsch des Nutzers, 03.12.2026): (1) die
Zeichenschicht von 6.6 Stufe 1 (main b315ef8 und folgende: VioDirect, Rollen
über die Latches, Symbol-Zwischenspeicher) – Kernel ohne I/O-Bitmap: der
GUI-Task bekommt vorn IOPL 3 in seinem TSS, hinten IOPL 0 (Portzugriff ->
#GP -> warten wie auf main); nur 640×480×16, 256 Farben (ET4000/Cirrus)
bleiben vorerst beim alten Weg; kein Schattenbild mehr (~150 KB). VioDirect
erledigt 17.12.2026 (`docs/VERSIONEN.md` „Nachträge“, `gdir_t1`). (2) die Win16-API seit fa0d81a (Registrierung
REGEDIT4, TrueType-Ressourcen, VER, WM_ENTERIDLE, UnicodeToAnsi,
timeSetEvent, 128 Menüs, COMBOLBOX, GUITRACEDLL) per Cherry-Pick; Excel 5
selbst läuft seit 23.12.2026 mit 8 MB, siehe (167). (3) GUI.EXE-
DGROUP entlastet (main 11af576: `ww[]`/`dcv[]` fern, Zeiger `struct wnd
FAR *`/`struct dcs FAR *`; reiner GUI-Commit, auf 5.x ebenso -2). (4) Dialogschrift
wie Windows 3.1 (main 1b4a16e: DS_SETFONT, Basiseinheiten, WM_SETFONT
der Steuerelemente; reiner GUI-Commit). (5) Regionen der GDI
in eigenem Segment, 96 statt 24 (main d242fa4; reiner GUI-Commit, hilft
auch anderen Programmen mit vielen Regionen). (6) Zeichenschicht
Stufe 2: Menü-Sicherung im freien Bildspeicher und Fenster verschieben
per Latch-Kopie (`sv_vram`, `gdi_move`, `move_bits`), dazu der Fix für
`calc_client` aus der Hauptschleife (Ziehen mit der Maus) – main
8728818, reiner GUI-Commit; auf dem 286 Schreibmodus 1 genauso. (7) Grafischer Task-Manager
TASKMGR.EXE (main f301f7e: Programm, GnTaskInfo/GnEndTask, Erkennung
hängender Programme, Fristen für FX-Kunden in gsrv.c) und Strg+
Umschalt+Esc als `KEY_TASKMGR` an die GUI (main 8c33272, Kernel:
`vio_tm_key` in vio.c, Tastenring in kbd.c global; Rückfall TASKMAN
nach 3 s) – auf dem 286 Platz im ersten Codesegment prüfen. (8) Strg+Alt+Entf in
der GUI: Dialog `TASKMGR /C`, ExitWindows mit EW_REBOOTSYSTEM/
EW_ATDOS_POWEROFF/EW_ATDOS_FORCE, SIG_SHUTDOWN-Handler in GUI.EXE
(`TASKMGR /Q`), MessageBox-Kürzel (main 2b41342, GUI) und im Kernel
`KEY_CTRLALTDEL` über `vio_gui_key` sowie Signale mit CS/DS der Weiche
(`TSIGCS`/`TSIGDS`, main 2b41342^ – Signalteil erledigt 22.12.2026, `sig_cs`/`sig_ds` in task.h; `KEY_CTRLALTDEL`/`KEY_TASKMGR` über `vio_gui_key` erledigt 22.12.2026, eigen `gk_cad`: IRQ 0 startet neu, wenn ein Programm den Scheduler anhält). (9) Bildlauf und
BitBlt vom Bildschirm über die Latches (main 8304622, GUI): `win_scroll`
mit `gdi_move`, ScrollDC verschiebt Bits (`gdi_dcscroll`), BitBlt
Bildschirm -> Bildschirm über `gdi_move`, W16TEST `t_scroll`; setzt
Stufe 1/2 der Zeichenschicht voraus. (10) Absturzschutz wie Windows
3.1: Kernel FAPI_SEGCTL `SEG_XCPTHND` (main 6e2207e, `ne_r3x`/`ne_hreset`
in neload.c, #PF erst an die Auslagerung – auf 5.x ohne Paging entfällt
das; Ablage im Taskbereich prüfen), GUI `xcpt_entry`/`gui_xcpt`,
Meldung „Anwendungsfehler“, MessageBox-Umbruch mit Symbol, W16TEST
`t_fault` (main e24e685). (11) Rechenkerne mit 32-Bit-Registern (main
ac26a2d, `apps/crypt386.asm`, `#ifdef CPU386` in crypto.c/pki.c): für
5.x nichts zu übernehmen außer den `#ifdef`-Stellen selbst (5.x baut
ohne CPU386, nimmt also die C-Fassung; crypt386.o nicht linken).
(11a) erledigt 14.12.2026 (dcrt0.asm mit `%ifdef CPU386` von main
übernommen, ide.c `outl` über `CPU386` – IDE.SYS bytegleich; `xc_cr2`
kommt mit dem Absturzschutz der GUI, neload.c hat es hier noch nicht) – 386-Weichen (main 0a54dca; mit dem FX-2-/HPFS-Rückport
übernehmen, dort wird dcrt0.asm ohnehin getauscht): `drivers/dcrt0.asm` schaltet mit
`%ifdef CPU386` zwischen `cpu 386` und `cpu 286` (5.x-build.sh ohne
`-DCPU386`, also wie bisher 286), `drivers/ide.c` `outl` über `CPU386`
statt `_M_IX86`, `kernel/neload.c` `xc_cr2` im `#else` 0 – damit lassen
sich diese Dateien von main übernehmen.
(12) erledigt 14.12.2026 (MSD/SYSINFO/UNAME, Text für cpu = 3 über
`T386`) – 486 zur Laufzeit (main 4a8358b): Kernelteil (cpu_486, INVLPG)
entfällt auf dem 286; mitnehmen nur MSD/SYSINFO/UNAME (`cpu` = 4 ->
80486/i486, gemeinsame Quelle) und den Kommentar in fapi_abi.h.
(13) RLE-DIBs und SetDIBits-Bänder (main 4176481, nur gui/): `dib_rlebm`
statt `dib_unrle` (zeilenweise in die Bitmap, über 64 KB), SetDIBits mit
start/n, SetDIBitsToDevice gibt den Kopf frei und liefert n; W16TEST
`t_rle`. Reiner 286-Code, direkt übernehmbar.
(14) Leerlauf mit Task-Manager (main ae85c24 gui/, 3095206 apps/):
InvalidateRect macht Kinder nur im Rechteck ungültig (gui/user.c, wie
Windows); TASKMGR zeichnet nur Geändertes, Stifte einmal, neues
`GuiSelectObjectB` in atgui.c/h. Reiner 286-Code, direkt übernehmbar.
(15) Drucken in Graustufen (main aca7c7d, gui/): `prfill`/`pdot`/
`prn_sdib` in gdi.c, `prn_isbm` in print.c, Blit-Zeilen über 640 Punkte
in Stücken; W16TEST t_print. Reiner 286-Code, direkt übernehmbar.
(16) Farbdrucker PCL 5c (main d1adac3, gui/): zweites Gerät in print.c
(`devn`, `page_outc`, Einstellungen je Drucker), `gdi_pagebm`/
`gdi_bmwhite`/`gdi_rowcmy` und Farbweg in `prfill`/`prn_sdib` (gdi.c),
ini.c-Vorgaben; W16TEST t_printc. Reiner 286-Code; Seite braucht bei
150 dpi ~2 MB Streifen – auf dem 286 mit wenig Speicher fällt sie auf
75 dpi zurück.
(17) Druckerwahl (main a095740 gui/, ea131a3 apps/): Anschluss je
Drucker aus [devices], Vorgaben je Druck neu gelesen, Einrichtungsdialog
mit beiden Druckern und Optionsfeldern; CONTROL-Seite „Drucker“ mit
CPDRUCK.ICO (mkicons.py), W16TEST /P. Reiner 286-Code.
(18) W16TEST prüft GetDriveType (main 7ade574, gui/demo/), dazu der
Stand der PowerPoint-Suche in docs/GUI-WIN16.md. Reiner 286-Code.
(19) Echte 8×8-Musterpinsel (main f55018f, gui/gdi.c, gui/demo/): Muster
je Pinsel im fernen Segment (`pb_sel`, `pbk`, `patfill`, `gfill`),
SetBrushOrg/GetBrushOrgEx, Schraffuren, CreateBrushIndirect mit
BS_HATCHED/PATTERN/DIBPATTERN; PatBlt mit beliebiger ROP über `blt_i`.
W16TEST t_pat. Reiner 286-Code; Bildschirmweg über `PL`/`plsel` wie
`slow_row`, kommt also mit der Zeichenschicht 6.6 mit.

(20) GetUpdateRect/GetUpdateRgn/ExcludeUpdateRgn wie Windows (main
70b9cee, gui/user.c `vis_all`, gui/user2.c): unsichtbares Fenster ohne
ungültigen Bereich, leeres Rechteck = NULLREGION, ExcludeUpdateRgn echt.
Reiner 286-Code.

(21) WM_GETFONT an Dialoge und IsWindowVisible über die Elternkette
(main 85d7ad9, gui/dlg.c `dlg_core`, gui/user.c): behebt PowerPoints
„Unzureichende Systemressourcen“ nach der leeren Präsentation.
Reiner 286-Code.
(21) teils erledigt 14.12.2026 (HPFS.IFS mit modfs.c/blkmnt.c,
IFS_CLASS_DISK, DH_BLKWRITE, mount_mods; UHPFS.EXE CHKDSK/FORMAT,
CONVERT FAT16 <-> HPFS mit IFS=HPFS.IFS vorn in der CONFIG.SYS,
vorgemerkte Umwandlung beim Start (AUTOCHK.LST, CMD `autochk`),
DosOpenDrive mit DRV_OPEN_LBA; Start von HPFS: boot/hpfsboot.asm,
`boot_hpfs` in preload.c, SYS mit HPFSBOOT.BIN, build/atdos-hpfs.img;
QEMU + 86Box mr286; SETUP F4 und FDISK (30) ebenso erledigt) – HPFS (Wunsch des Nutzers: Rückport nach 5.x, Code 286-tauglich,
`docs/HPFS-NTFS.md` auf main): HPFS.IFS mit modfs.c/IFS_CLASS_DISK/
DH_BLKWRITE und mod_reprobe (Stufe 0–2a, main 2b0650e/bc309f4),
UHPFS.EXE CHKDSK/FORMAT (dbbe862), Start von HPFS (5cbea5f:
`boot/hpfsboot.asm` ist 286-Code, `boot_hpfs` in preload.c, SYS),
CONVERT FAT <-> HPFS und SETUP mit F4 = HPFS (27323fd:
`apps/uhpfs_conv.c`, `apps/uhpfs_tofat.c`, task_convert.c,
task_setup.c – reine Programmlogik; auf 5.x ohne FAT32 nur FAT16).
(22) WinG/DIB schneller (main 16f0088, gui/gdi.c `dib_rowfast`,
Farbtabellen-Merker in `gdi_dibhdr`) und GetWindow(0, GW_CHILD) (gui/
user2.c). Reiner 286-Code.
(23) erledigt 14.12.2026 – Tunneling langer Namen (main c49acd6, kernel/fat.c `tun_note`/
`tun_take`): Speichern über Zwischendatei behält den langen Namen (VFAT
und EA). Reiner 286-Code, braucht nur `get_ticks`.
(24) Dialoge ohne WS_POPUP und GetParent wie Windows (main, gui/dlg.c
`dlg_from`, gui/user.c `GetParent`): Text der MS-Setup-Meldungen lag
über dem OK-Knopf. Reiner 286-Code.
(25) erledigt 14.12.2026 – PRINT macht bei nicht bereitem Drucker mit dem Rest weiter statt von
vorn (main 0493834, apps/task_print.c `worker`), und druckt selbst, wenn
der Hintergrund-Task nicht startet (main 9f04c0f). Reine Programmlogik.
(26) erledigt 14.12.2026 (mit dem HPFS-Start; cfg_drvpath/cfg_hpfs_mod
in blkmnt.c, _TEXT war voll) – Vorladen voll (main 1dbc905, kernel/preload.c, kernel.c
`cfg_drvpath`/`cfg_dupifs`): erst BASEDEV=, beim HPFS-Start HPFS.IFS,
NPRE 32, Rest von der Startpartition, doppelte IFS=-Zeile „schon
geladen“; dazu dca154a (`cfg_hpfs_mod`: HPFS.IFS zu Beginn des
zweiten Durchgangs laden, sonst fehlen nicht vorgeladene Treiber vor
der IFS=HPFS.IFS-Zeile) und 77e3c19 (CONVERT schreibt IFS=HPFS.IFS wie
OS/2 vorn in die CONFIG.SYS). Real-Mode-Teil ist 286-Code; mit dem
HPFS-Start zusammen übernehmen.

(27) erledigt 14.12.2026 (mit UHPFS) – UHPFS-Bitmaps nach Laufwerksgröße (main 552318e, `bm_seg` in
apps/task_uhpfs.c, uhpfs_conv.c): CONVERT C: /FS:HPFS lief mit 2 MB
beim Neustart (ohne Auslagerungsdatei) in „Zu wenig Arbeitsspeicher“.
Reine Programmlogik, mit UHPFS zusammen übernehmen – auf dem 286 mit
wenig Speicher erst recht nötig.

(28) GUI: fehlgeschlagenen Start von PRINT erkennen (main f657e22,
gui/gsrv.c `fx_detach`/`fx_start`, gui/print.c): DosExecPgm meldet bei
EXEC_DETACH/EXEC_ASYNC Fehler als 1..5, geprüft wurde mit FAPI_FAILED.
Mit dem Spooler (Drucken Stufe 3b) übernehmen.
(29) GUI: Systemverzeichnis \DOS\GUI\SYSTEM beim ersten
GetSystemDirectory anlegen (gui/ini.c), INT 21h 36h und DPB 32h über
`dfree()` mit Clustern bis 16 KB (gui/krnl.c) – main 2db279b,
Office-4.2c-Setup.
(30) erledigt 14.12.2026 (FAT/HPFS, ohne FAT32) – FDISK mit Wahl FAT/FAT32/HPFS beim Erstellen, 07h als „PRI HPFS“,
ohne Startfrage nach großen Platten (apps/task_fdisk.c); Kernel
`mount_ent` (blkmnt.c): leere 07h-Partition behält ihren Buchstaben;
FORMAT ohne /FS auf leerer 07h -> HPFS – main 2520125, mit HPFS.IFS
übernehmen.
(31) GUI: Gruppenrahmen (BS_GROUPBOX) schneidet Geschwister nicht weg
(`clip_window`) und lässt Mausklicks durch (`child_at`) – main bbb7648,
Office-Setup „Verzeichnis ändern“.
(32) GUI: Programmpfad „F:SETUP.EXE“ (Laufwerk ohne Backslash) in WinExec
und main.c per `full_path` voll machen – main 451d3ac.
(33) erledigt 14.12.2026 – UHPFS /CONVERT liest lange Namen direkt aus `EA DATA. SF`
(`ea_load`/`ea_dir`/`ea_name` in uhpfs_conv.c), CONVERT /FS:HPFS ruft
vorher kein UFAT /LFN:VFAT mehr – main 54b51c8 (mit dem HPFS-Rückport).
(34) GUI w16ldr.c: LOADONCALL-Codesegmente mit NE-Flag 1000h gleich per
SEG_DISCARD melden (main 9f6fa88); Kernel-Gegenstück auf main ist segpg.c
`sa_dlz` (9be9479) – auf 5.x mit codeswap.c prüfen, ob nie geladener
Code dort als Zusage zählt (PRINT neben Excel auf 4 MB).
(35) Rechenkerne mit 32-Bit-Code (main 1ee25c7): apps/sha5386.asm,
arc386.asm und aes_enc32/gmul32 in crypt386.asm sind 386-Code und
bleiben auf 5.x draußen – nur die `#ifdef CPU386`-Blöcke in sha512.c,
crypto.c, lzma.c, lzmaenc.c, flate.c, lzh.c, task_7za.c mitnehmen (die
C-Fassung im `#else` gilt dort weiter), build.sh-Zeilen nicht.
(36) erledigt 15.12.2026 – Registry Stufe 3 (main 9a16e8f): REGSRV spiegelt HOSTNAME
(`mir[]`, mirror_in/out in task_regsrv.c), regcli `rc_nostart`,
HOSTNAME trägt in die Registry ein – reiner C-Code, mit REGSRV
übernehmbar.
(37) erledigt 15.12.2026 – Registry Stufe 3, mehrzeilig (main 919d16c): FIREWALL.INI als
REG_MULTI_SZ (`multi` in `mir[]`, m_rules/m_multi_out), dazu die
Korrektur in task_reg.c (REG QUERY ohne `\0` am Ende).
(38) erledigt 14.12.2026 – Versionsnummer zentral (main 73ddb44): Datei `VERSION`, build.sh
erzeugt build/atver.h/.inc, `%include "atver.inc"` in Bootsektoren,
start.asm, atsys.asm, boxshell.asm; auf 5.x mit `5.6` und der dortigen
FAPI_VERSION-Regel übernehmen (Build-Nummer 240.n bleibt).
(39) erledigt 15.12.2026 – Firewall wie iptables (main e57bc0c): net/fw.h (fw_find,
FWR_DENY/FWR_OUT, fw_opol, fw_out in tcp_connect/sk_send/net_ping,
fw_local), fapi_abi.h (FW_OPOL, opol), FIREWALL.EXE DENY/OUT/POLICY/
SAVE, NC/PING-Meldung – reiner C-Code, TCPIP.SYS baut auf 5.x mit -2.
(40) erledigt 15.12.2026 – Registry Stufe 3, NETUSE.LST (main 13721b9): netuse_in/out in
task_regsrv.c (HKCU\Network\<L> wie NT, SaveConnections) – reiner
C-Code, mit REGSRV übernehmbar.
(41) erledigt 15.12.2026 – Gruppenrichtlinie Registry.pol + Firewall (main 055ab21):
GPUPDATE Rechnerseite und Registry.pol -> Software\Policies, FIREWALL
liest WindowsFirewall-Richtlinie (FWR_GPO 08h in fapi_abi.h), regcli.c
RC_TRACE statt RC_SEGDS für rc_trace, regcli_s.o in build.sh, KINIT auf
Diskette 2 – reiner C-Code; Platz auf den 5.x-Disketten prüfen.
(42) erledigt 15.12.2026 (TASKMGR-Teil kommt mit dem GUI-Rückport) – Weitere Richtlinien-Abnehmer (main 545cf0d): apps/polcli.c (neu,
in build.sh für cmd/taskman/taskmgr/sntp), DisableCMD in CMD,
DisableRegistryTools in REG, DisableTaskMgr in TASKMGR/TASKMAN, W32Time
in SNTP, GPUPDATE leert auch CurrentVersion\Policies – reiner C-Code;
CMD-Größe auf Diskette 1 von 5.x prüfen.
(43) erledigt 15.12.2026 – Printers.xml in GPUPDATE (main 1da7c8b): SharedPrinter -> NET USE
LPTn, Standarddrucker über Device in HKCU\...\Windows NT\CurrentVersion\
Windows – reiner C-Code; DGROUP von GPUPDATE (main F354h) beachten.
(44) erledigt 15.12.2026 – Rechnerticket in GPUPDATE (main 79c10ab): Computerteil als NAME$
mit dem Kennwort aus DOMAIN.KEY, Ablage %TEMP%\KRB5MACH.DAT, auch ohne
Anmeldung; REM-Beispiel in AUTOEXEC.CMD – reiner C-Code; DGROUP von
GPUPDATE (main F522h) beachten.
(45) erledigt 15.12.2026 (ohne tls.c, 5.x hat kein TLS) – TCPIP.SYS-Netzreste (main 47b720f): Pfad-MTU (tcp_pmtu/mss_cap in
net/tcp.h), Zusammensetzen von Fragmenten (ra_add in net/tcpip.c, zwei
benachbarte Pufferbloecke), MLDv2/v1 und DHCPv6 zustandslos (net/ip6.h,
neue Felder in struct nif), DHCP v4 laesst ein Suffix aus DHCPv6 stehen;
tools/netfuzz.py mit fuenf neuen Stoerungen; tls.c nennt bei Ablehnung
die Alert-Nummer (tls_why) – alles C ohne 386-Befehle, keine 32-Bit-
Multiplikation (dh6n * 400 als unsigned).
(46) erledigt 14.12.2026 (dazu `rm_read` mit LBA) – LBA in den Startsektoren (main 6838a30): boot/mbr.asm, hdboot.asm,
hpfsboot.asm lesen hinter Zylinder 1023 per INT 13h/42h (DAP auf dem
Stapel, Byte uselba im MBR), sonst CHS wie bisher; hdboot.asm zaehlt
DX:AX in read weiter (Platz). Alles schon 286-Code, direkt uebernehmbar;
auf dem SCAT bleibt der CHS-Weg.
(47) erledigt 15.12.2026 (Sitzungen = NTASK, `vio_fg`; keine Box-Codepage nötig) – Codepage je Sitzung (main 670c3e0): cp_ses[NSES]/cp_defi/cp_hwi/
cp_ktab in kernel.c, cp_hw() und cp_set(s, cp), FAPI_CODEPAGE je
Sitzung, EXECPGM erbt; vio.c vio_focus stellt um, vio_front; fat.c
cp_tab() statt cp_utab, uni2cp_t, cp_from_uni mit cp_ktab; BOX_READ
mit der Codepage der Box-Sitzung (nur, wenn 5.x CODEPAGE= hat).

(48) entfällt 14.12.2026 (Entscheidung des Nutzers: ext2/3 und exFAT nicht auf 5.x – auf dem 286 zu schwer für den Nutzen, keine Linux-/USB-Partner, zeitlich zu spät) – EXT2.IFS und EXFAT.IFS nur lesend (main 7a294f6): ifs/ext2.c,
ifs/exfat.c, ifs/modutil.h, build.sh (IFS-Schleife, HDSYS4), CONFIG.SYS
REM-Zeilen. Setzen modfs.c/IFS_CLASS_DISK/DH_BLKREAD (aus (HPFS)) und
DH_CPTAB/DH_UNINOTE voraus; 32-Bit-Arithmetik nur über udivmod und
Schieben, also -2-tauglich (mit -2 übersetzen und prüfen).
(49) entfällt 14.12.2026 wie (48); CMD `is_dir` daraus übernommen (14.12.2026) – EXFAT.IFS schreibend + Modul-Laufwerke auf Wechselplatten (main
036497a): ifs/exfat.c (Schreibteil, mit -2 ohne __U4/__I4 geprüft),
kernel/fat.c (rem_locate liefert 1 für Nicht-FAT, mod_reprobe in
revalidate, vol_present prüft Modul-Laufwerke, mark_in_use ohne
mod_state auf Wechselplatten), apps/task_cmd.c is_dir (Verzeichnis des
Laufwerks aus dem Pfad zurückstellen – Fehler auch auf 5.x). UHCI.SYS
nicht: 286-Boards haben kein USB (braucht 32-Bit-PCI-Zugriffe).

(50) entfällt 14.12.2026 wie (48) – UEXFAT.EXE – CHKDSK für exFAT (main b1cd3c5): apps/task_uexfat.c
neu, in build.sh in beiden App-Schleifen und in HDSYS4; reines
Programm, mit -2 ohne __U4/__I4 geprüft.
(51) Erledigt 17.12.2026 mit W32.SYS (`dev_ioctl` in kernel.c). DosDevIOCtl 71h / DRV_IOCTL 10 (main 3c44139): `dev_ioctl` in
kernel/apm.c, `struct drv_ioc` in drv.h, `struct fapi_devioctl` in
fapi_abi.h – allgemein nützlich (Programme sprechen Treiber an). Erster
Nutzer VIOSER.SYS/QEMUGA.EXE (VirtIO, auf dem 286 ohne Sinn, nicht
mitnehmen); QEMUGA rechnet ohne 32-Bit-Division.
(52) DH_ENTROPY 35 / DH_PAGES 36 (main 73d8a6f, 7e3e2cc): nur für
VIORNG/VIOBAL (VirtIO) – auf dem 286 nicht mitnehmen. Lehre daraus
gilt auch hier: Module im zweiten Codesegment rufen Kernelhilfen des
ersten nur über Thunks (mem_avail_kb -> kf_mem_avail_kb).
(53) Geteilte IRQs (main a42d6eb): `irq_hoff/hcs/hds` mit drei Plätzen
je IRQ (Index Platz * 16 + IRQ, im BSS), `irq_common` in start.asm ruft
alle (nur 16-Bit-Befehle, 286-tauglich), `DH_SETIRQ` mit `IRQ_SHARE`
(100h), Logik in apm.c `irq_set`/`irq_unset`, procfs zeigt alle Plätze.
Auf ISA-Rechnern selten nötig (Flanken-IRQs teilen sich nicht) – nur
mitnehmen, wenn ein Treiber es braucht. NKSEG 40 und WIN_MMIO 32
gehören zu 6.x (Paging, VirtIO), nicht mitnehmen.
(54) NE-Lader Segment für Segment (main de78b0b): je Segment lesen,
gleich relozieren, sofort weiterreichen statt alle Segmente zugleich im
Speicher zu halten; Selektoren der DLL-Segmente vorab (`sh_alloc` vor
der Schleife, Relokationen zeigen nach vorn), EXE-Selektor = Segment + 1.
Auf `main` zieht das Segment in den auslagerbaren Programmbereich
(Paging, gibt es auf dem 286 nicht); auf `5.x` hilft dieselbe Reihenfolge
der Segment-Auslagerung (`docs/SWAP-5X.md`), große NE-Programme bei
wenig Speicher zu laden. Die Box-Änderungen desselben Tages (DPMI-Zusage
mit Auslagerungsdatei, LDT freiräumen) gehören zu 6.x.
(55) GUI: Liste geänderter Rechtecke und Text nur im Textbereich
(main f817e1f, `gdi_dirty`/`dr_blit`/`dirty_in` in gui/gdi.c) – spart
auch ohne Treiber Busverkehr, auf dem 286 lohnend. Die 2D-Einheit
(`acc_*`, MGA.SYS, `DH_GFXFG`, main 335aefc) braucht VESA mit linearem
Bild und PCI-Matrox – auf `5.x` nur, wenn VESA nachkommt (Treiber
dann mit `-2`, 32-Bit-MMIO-Zugriffe als zwei 16-Bit-Hälften geht bei
den MGA-Registern nicht – erst prüfen).
(56) Mauszeiger in Hardware (main cbbc706/63364ca): `DH_GFXREG` 38 ->
`DRV_GFX` 11 aus `gfx_in`/`gfx_out`, `DH_GFXFG` mit BX = 1, `hwc_*` in
gui/gdi.c – nur zusammen mit MGA.SYS (siehe 55). Unabhängig davon
mitnehmen, falls VESA kommt: frische Sitzung ohne Sicherung
(`VESA_SETNS`) beim ersten Einschalten löschen (`gfx_lost` = 2 in
`vio_setvesa`/`vesa_copy`, sonst steht das alte Bild da), und die
GUI.LOG-Zeilen bei abgelehntem Modus/fehlendem Schattenbild; dazu
`vbe_size` (Matrox-BIOS meldet vor dem ersten Modus nur 2 MB, main
9a9b177) und die Neuwahl der GUI (`vmem0`, ec0895d).
(57) Matrox Stufe 2 (main 4c3107d/86f4b56/a3e8178): Bild bis 16 MB
(`pg_lfb_tab`, PDE 1019–1022, `MEM_LOW_PG` 2 GB − 20 MB) gibt es auf
dem 286 nicht (kein Paging, Bild über Fenster) – nur die GUI-Grenzen
(`SCR_WMAX`/`SCR_HMAX` 1920/1200, `NS8` 150, CONTROL bis 1920×1200 und
16 Auflösungen) mitnehmen, soweit VESA kommt. `MGA.SYS /R:nn`
(Bildwiederholrate über die PLL, 32-Bit-Rechnung als Inline-386-
Befehle) nur zusammen mit MGA.SYS (siehe 55), auf dem 286 die
Rechnung mit 16-Bit-Hilfen.
(58) erledigt 14.12.2026 (ohne hpfsboot) – Start von logischen Laufwerken (main b27f2df): boot/mbr.asm folgt
der EBR-Kette (286-Code, unverändert übernehmbar), FDISK aktiviert
logische Laufwerke per Buchstabe und ersetzt fremden MBR-Startcode,
SYS setzt Byte 28 (Partitionsanfang) absolut – reiner C-/NASM-Code;
`hpfsboot`-Teil erst mit dem HPFS-Rückport.
(59) teils erledigt 14.12.2026 (krb5.c, tz.c, arcutil.c; Rest mit den
jeweiligen Rückports) – Datum nach 2038/2100 (main e6f585a, b2a5f4e, fd76980): 2100 ist
kein Schaltjahr – Makro `SCHALT` (gregorianisch) statt `y & 3` in
`apps/krb5.c`, `apps/tz.c`, `apps/arcutil.c` (hier sofort möglich),
dazu mit den jeweiligen Rückports `task_regsrv.c`, HPFS (`hpfs.c`,
`task_uhpfs.c`), `kernel/apm.c` (`day_of`), `gui/k16x.c` (`ft_dos`);
ext-Modul (`mtime_fat`, Epoche-Bits, `MU_LEAP` in modutil.h) entfällt
mit (48). Reiner C-Code ohne 32-Bit-Division.
(60) entfällt 14.12.2026 wie (48) – ext2/ext3 schreibend (main f7b70b5, aefaaea, 0ea56bc, 683249f):
`EXT2.IFS` Stufe 0–3 aus `docs/EXT-SCHREIBEN.md` (ext2 schreibend,
Journal nachspielen, ext3 mit eigenen Transaktionen) – C-Code, 286-
tauglich (CRC32C bitweise). Braucht im Kernel `DH_TZ` 39 (`mod_tz` in
modfs.c), `DH_BLKSYNC` 40 (BX = 0 `blk_flush`, BX = 1 nur `lc_dev` =
-1, weil das Modul den DMA-Puffer selbst füllt) und `DH_KSEG` für die
fernen Puffer; Setup-Diskette 5 (`HDSYS5`) für die Dateisystem-Module.

(61) erledigt 14.12.2026 (load_image/load_driver mit `drv[].cunit`,
Startcode kürzt nur den Code, MEM zählt ihn mit; QEMU: CD lesen,
DEVLOAD /U und wieder laden) – IFS-Module als FX 2 (main 8e37c01): Code und Daten getrennt, je
bis 64 KB. `drivers/dcrt0.asm` mit `-DFX2` (CGROUP `_TEXT`+`ITEXT`,
DGROUP ab `BEGDATA` align 16), build.sh linkt die `.IFS` mit `format
dos` (`DLINK`), `mkfx.py --driver` schreibt FX 2. Kernel: `load_image`
lädt den Code eines Treibers/IFS mit FX 2 über `drv_cload` in eigene
Seiten, `load_driver`/`drv_unload` nehmen `drv_desc`/`drv_trim`/
`drv_free` (modfs.c, Größen aus den Deskriptorgrenzen; FX 2 = Code- und
Datenbasis verschieden). C- und NASM-Code 286-tauglich (dcrt0 hat oben
`cpu 386` – auf 5.x wie bisher `cpu 286`); auf dem 286 prüfen, dass die
GDT-Grenzen der Deskriptoren (keine Granularität) und `mem_detail`
passen. Doku `docs/HPFS-NTFS.md` „FX 2 für Module“.

(62) entfällt 14.12.2026 wie (48) – FORMAT /FS:EXT2|EXT3 (main 04132ca, 10d8a4b): `apps/uext2_fmt.c`
(in `task_uext2.c` eingebunden, `UEXT2 X: /FORMAT [/FS:EXT3]`), FORMAT
leitet EXT2/EXT3 an UEXT2 weiter, FDISK „4. ext2“ (83h, `wipe83`).
Kernel: `mod_refit` und `mod_rawok` in modfs.c (vol_reset hängt von
Modul zu Modul um; leere 83h behält in `mount_ent` einen Buchstaben).
C-Code ohne 32-Bit-Division, 286-tauglich; setzt (60) voraus.
(63) Systemsteuerung, Schriftarten mit Anzeigenamen wie Windows 3.1
(main 8feff1c, apps/task_control.c `f_ttname`/`f_fill`): Name aus der
Tabelle 'name' der TTF/OTF in \DOS\FONTS, dazu WIN.INI [fonts],
Liste sortiert, Entfernen löscht Datei bzw. Schlüssel. Reine
Programmlogik, ohne 32-Bit-Multiplikation; mit CONTROL übernehmen.
(64) erledigt 14.12.2026 (`sw_slot` schreibt/liest einen Platz in Aufträgen bis `drv_runmax`, `hd_ra` in blkmnt.c (KTEXT3), Vorauslesen in `fat_read`; QEMU, 86Box mr286 IDE und n386 AHA-154xC) – Platte am Stück (main 8530906): `DRV_CNT_WMULTI` (40h im
INIT-count, drv.h) – IDE.SYS und AHA154X.SYS schreiben `count` Blöcke;
`hd_ra` (cdra.c) liest mehr als 4 Sektoren in einen 8-KB-Puffer in den
Cache, `fat_read` liest über aufeinanderfolgende Cluster voraus. Auf
5.x die Segment-Auslagerung (`docs/SWAP-5X.md`) auf Mehrsektor-
Schreiben prüfen; C-Code 286-tauglich, erstes Codesegment knapp.

(65) Kernelteil entfällt vorerst (14.12.2026: 5.x hat weder PROCFS noch `lock_waiter` – kooperativ, ohne Treibersperren; `prof_tick` erst, falls PROCFS nachkommt), GUI-Teil mit dem GUI-Rückport – Stichproben und Rechenzeit (main 0ec1d61, 275583f): `SET
PROFILE=ON` (irq0 -> `prof_tick` fern, Ring in procfs.c, Datei
`PROFILE`, `tools/profsym.py`) – 286-tauglich, auf 5.x liegt CS:IP im
Interruptrahmen ohne die 32-Bit-Teile (Offsets anpassen); `lock_waiter`
ohne `% NTASK`. GUI: gcrt.asm/ttint.c-Weichen stehen unter `CPU386` –
5.x baut ohne und behält die 286-Fassung; mitnehmen `fast_row`-
Mittelbytes, `bm_setbits` 8 Punkte je Byte, `rgb2c` mit 256 fernen
Plätzen (spart DGROUP).
(66) VESA 1.2 gebankt für ISA-Karten (Wunsch des Nutzers, 13.12.2026:
„VESA 1.2 funktioniert ja bei den alten ISA-Karten“): auf 5.x gibt es
heute kein VESA, nur die eigenen 256-Farben-Wege für ET4000/Cirrus.
VBE 1.2 braucht kein lineares Bild und kein Paging – das 64-KB-Fenster
bei A0000h mit Bankumschaltung reicht, also 286-tauglich; damit liefen
auch Trident, OAK, Paradise usw. und höhere Auflösungen. Kernelteil
(Rückport-Sitzung): `kernel/vesa.c` (VBE-Aufrufe im Real Mode, KTEXT4)
und `kernel/vgagfx.c` (`vio_setvesa`, `vesa_copy`, `vesa_at` mit
`hwbank` statt linearem Bild, `vesa_banks`/`vesa_limit`, Sicherung je
Bank), dazu `vesa_wipe` (main 442748c: beim Beenden Bild aus über
SR01 Bit 5 und schwarze DAC, ganzen Bildspeicher Bank für Bank löschen –
sonst steht beim nächsten GUI-Start das alte Bild), `gfx_lost` = 2
(main cbbc706), `vbe_size` (9a9b177), Palette nur 8 Bit (4307b67).
Nicht mitnehmen: lineares Bild, Bild bis 16 MB (4c3107d), MGA.SYS.
Prüfen: Kosten des Real-Mode-Ausflugs auf dem 286 (Bank lieber über
4F05h-Fensterfunktion bzw. Chipregister), Platz im ersten Codesegment,
86Box SCAT mit ISA-Karte mit VBE 1.2 im BIOS. GUI-Teil (VESA-Modi in
GUI.EXE, CONTROL „Anzeige“ d6f19d8/1a1f371, Neuwahl ec0895d) erst mit
den GUI-Rückports, wenn die Testreihe stabil ist. Stand auf main:
`docs/TREIBER.md` (VGA/VESA), `docs/GUI-NATIV.md`.
(67) Grafiktreiber W32.SYS und CIRRUS.SYS (Wunsch des Nutzers,
13.12.2026; entstehen erst auf main, CLAUDE.md dort „Treiber“): W32
zuerst (wird aktiv genutzt; ACL im MMU-Fenster B8000h–BFFFFh, Sprite
über 217Ah/217Bh), dann Cirrus (BitBLT/Zeiger nur über Ports). Auf
dem 286 am ISA-Bus der größte Gewinn; setzt hier die Zeichenschicht
6.6 (1) voraus, sonst zeichnet die GUI ins Schattenbild. Präzisierung
zu (66): auf 5.x Chipwege zuerst (ET4000/Cirrus, weitere Auflösungen),
VESA 1.2 nur als Rückfall für unbekannte Chips; Bankwechsel nie über
den Real Mode (Reset auf dem 286) – Chipregister, sonst WinFuncPtr über
einen Code-Deskriptor (Basis Segment × 16) mit Probe beim Start, sonst
kein VESA.
Rückfall erledigt (15.12.2026, `kernel/vbe12.c` in KTEXT3, nur
Kernel, GUI.EXE unverändert): `VIO_SVGA8` auf Karten ohne Chipweg über
VBE 1.2 – Modus 101h und zurück auf 3 per BIOS-Ausflug über den
RBOX-Stummel (Block 1000h–2FFFh und IVT vorher gesichert, für den
Aufruf IVT von vor der Box `rb_ivt_lin`, `rb_svc` lässt `blk_flush`
in `kf_rb_hw` aus), Bank über die Fensterfunktion im Protected Mode
(freier KSEG-Platz als Code-Deskriptor; ihr Code wird vorher gelesen –
nur Register/Ports/Sprünge, Speicher nur über CS: –, dann Muster in
Bank 4/1/0). Ergebnis in DMESG („VESA …“). 86Box: SCAT mit Trident
TVGA 8900D-R 256 Farben, auch mit FreeDOS-Box im Hintergrund (Alt+Esc
reihum), 386DX asus386 ebenso (PE-Weg); IBM VGA, OAK OTI-077, Paradise
WD90C30 (kein VBE im ROM) bleiben bei 16 Farben, ET4000/W32i
unverändert. Weitere Auflösungen erledigt 17.12.2026 (FAPI_VESA mit
`VESA_BANKED`, Liste in vbe12.c, `kernel/svm.h`, `docs/VERSIONEN.md`
„Weitere Funde“).
W32.SYS erledigt 17.12.2026 (`docs/TREIBER.md`, mit DH_PHYSMAP,
DH_GFXFG/GFXREG/DRV_GFX und DosDevIOCtl (51); 86Box SCAT). Ursprünglicher Plan:
W32.SYS ist auf main fertig (cd5ff82 Treiber, 3e51320 GUI, 15.12.2026):
286-Code ohne 32-Bit-Befehle, braucht hier `DH_PHYSMAP` (3 Seiten:
C0000h für die ROM-Erkennung, B8000h, BF000h – ohne Paging nur ein
Deskriptor) und `DH_GFXFG`/`DH_GFXREG`/`DRV_GFX` aus (56); `acc_setup`
fragt MGA.SYS, dann W32.SYS. Auf 5.x muss `acc_setup` auch im
256-Farben-Chipweg (ohne VESA) laufen – der Treiber braucht nur Breite,
Höhe, Zeilenlänge, Bit und Bildspeicher. Achtung: die Chipwege
schalten die Bank über 3CDh, W32.SYS stellt GDC 6 kurz auf 64 KB bei
A0000h und zurück – mit der Bankumschaltung des Kernels prüfen.
CIRRUS.SYS erledigt 17.12.2026 (`docs/TREIBER.md`, Speichergröße aus
SR0Fh, auch auf main e24accd; 86Box SCAT GD5428 ISA). Ursprünglicher Plan:
CIRRUS.SYS ist auf main fertig (bb111bc Treiber, 6f9824c GUI,
15.12.2026): 286-Code, nur Ports und `DH_PHYSMAP` für 4 Seiten bei
A0000h (Muster und Zeiger über GR09h/GR0Bh mit CLI, danach zurück –
der Kernel stellt GR09h beim Bankwechsel selbst); `acc_setup` fragt
als dritten Namen CIRRUS.SYS. Auf 5.x gilt dasselbe wie für W32.SYS
(256-Farben-Chipweg ohne VESA); Erkennung ohne ROM (SR06h 0Fh/12h,
CR27h). In 86Box geprüft mit GD5434 (8/16/32 Bit) und GD5428 (16 Bit).
(68) erledigt 15.12.2026 (CONTROL gibt es auf 5.x nicht, CONVERT hatte 16 KB schon) – CONFIG.SYS bis 16 KB (main e91a3ec): `CFG_MAX` 16384 in kernel.c
(Kernelsegment, nach dem Start frei), Meldung „größer als 16 KB“;
CONTROL `cfg_country` schnitt eine Datei über 8 KB beim Zurückschreiben
ab (bis 60 KB lesen, sonst unberührt), CONVERT `cfg_hpfs` und SETUP
`write_cfg` mit 16-KB-Puffer und Abbruch statt Abschneiden. Reiner
C-Code. Danach folgen auf main die Treiberliste HW.LST/CONFIG.TXT und
die kurze CONFIG.SYS aus SETUP (CLAUDE.md dort „Setup mit Hardware-
Erkennung“) – mit übernehmen, sobald fertig.

(69) erledigt 15.12.2026 (treiber.def mit den 9 Treibern von 5.x, ohne PCI-Kennungen; PLAY/MIXER/AWELOAD für den Platz auf Diskette 2) – Hardware-Erkennung in SETUP (main c9fbcfc, 3f7f0e6, f83f8c0; fertig
14.12.2026): `tools/treiber.def` + `tools/mkhw.py` (build.sh erzeugt
CONFIG.SYS mit Marken `REM @TREIBER x@` … `REM @ENDE@`, `\DOS\CONFIG.TXT`,
`\DOS\SYSTEM\HW.LST`; die Repository-CONFIG.SYS hat nur Marken), SETUP
liest HW.LST (PCI über DosBusInfo, ISA probeweise mit Protokoll
SETUPHW.LOG, ESC überspringt), schreibt nur gefundene Treiber, `SETUP
/HW`, Aktualisieren in der vorhandenen CONFIG.SYS (eigene Zeilen/
Schalter bleiben, alte Dateien ohne Marken werden umgestellt), SYS nimmt
CONFIG.TXT mit. Reiner C-/Python-Code. Für 5.x: treiber.def auf die
Treiber von 5.x kürzen (mkhw.py prüft gegen build.sh), Klassen ohne PCI
gibt es auf dem 286 kaum – DosBusInfo liefert dann nichts, die ISA-Suche
trägt die Last; Platz auf Diskette 1 prüfen (main: 1 KB frei).

(70) Funde aus Archivprogrammen (14.12.2026, `docs/GUI-WIN16.md`):
Kernel main 1fdbe50 – FAPI_SEGCTL `SEG_SEL40` (13), `ne_sel40` in
neload.c bildet MOV Sreg/POP Sreg/LES/LDS mit 0040h–0043h nach (#GP mit
Fehlercode 40h, Ersatzselektor `TSEL40` im Taskbereich TD_CS+48); auf
dem 286 gleich (Fehlercode und Befehle), 66h/67h-Präfixe gibt es dort
nicht. GUI (reiner 286-Code, direkt übernehmbar): 6fa8466 BDA-Abbild
`bda_init` + INT 1Ah in `dos_int1`; 1ac4325 DDEML 32 Instanzen (`in[]`
fern); 485df7e LoadResource über 64 KB als `g_huge`-Block; 3364411
reservierte Paletteneinträge im Hintergrund (pal.c); 009f5b4 Schrift im
DC vor WM_DRAWITEM (dlg.c/combo.c); 0d26f98 hInstance ohne Modul in
`find_class`, `ds_fb` in `ds_of_code` (Delphi-TMemo); 2baeac1 WM_SIZE
mit SIZE_MINIMIZED beim ersten Zeigen, WM_QUERYOPEN ausgewertet
(Calmira); 0166cce Desktop-Fenster `desktop` hinter ww[], ScrollDC in
Speicher-DCs (`gdi_memscroll`), StretchBlt ohne Streckung wie BitBlt
(WNeko); 4b65dd4 OLE 2 Stufe 1: gui/ole2.c (COMPOBJ/OLE2/STORAGE,
GXFLAGS-Datei in build.sh, MODS in mkexp.py, ordinals.txt), `_call16c`
in gcrt.asm, `ole_data` in exp_find, Vorrang echter COMPOBJ.DLL
(`exp_rescan` in w16_load); 3bcd874 OLE 2 Stufe 2: gui/stg.c +
gui/ole2.h (Verbunddateien, Speicherströme, `stg` in GXFILES und
Linkliste, Test gui/demo/r_stg.c), 3b02d1b gui/olereg.c (ProgID, TreatAs,
OleReg*, GetClassFile; `olereg` in GXFILES), c8dd2c3 gui/olerpc.c
(Querruf zwischen Tasks, `olerpc` in GXFILES, `ole_xpend`/`user_sent_wait`
in user.c, `ole_task_end` in krnl.c, CoGetClassObject startet Server,
`gcs_hi` bis vor main13_DATA in main.c + Prüfung in build.sh, Tests
gui/demo/r_ole.c/r_olesv.c), 7095b2f gui/oledh.c (Standard-Handler,
Bildcache, OleCreate/OleLoad/OleDraw, `oledh` in GXFILES, OLE2 58/59/69
in ordinals.txt, ReleaseStgMedium TYMED_MFPICT), 03bb09c LB_SETTABSTOPS/
LBS_USETABSTOPS in gui/dlg.c (`lb_tabs`, `LBTAB`, LB_TXT 3180) und
LPtoDP in oledh.c `draw`, 27a8a12 gui/oleclip.c (OLE-Zwischenablage,
`oleclip` in GXFILES, Klasse „#OLECLIP“ als cl[13] in user.c,
`ole_clip_task_end` in ole2.c, R_OLE Teil 3), cac0eea gui/olemon.c
(Moniker, Bindekontext, ROT, `olemon` in GXFILES, OLE2 22/25/44-47 in
ordinals.txt, `ole_mon_task_end`, R_OLE Teil 4, R_OLESV mit
IPersistFile), 57ef480 Verknuepfungen in gui/oledh.c (OleCreateLink*,
IOleLink, "\1Ole", OLE2 11 in ordinals.txt, R_OLE Teil 5),
73c528d Ziehen und Ablegen in gui/oleclip.c (RegisterDragDrop,
DoDragDrop, IDropTarget 0x122 in olerpc.c, `ole_drag_task_end`,
R_OLE Teil 6, R_OLESV Verb 3),
06bfef1 In-Place-Aktivierung (neu gui/oleip.c, `oleip` in GXFILES,
ole_menu_cwp/ole_menu_getmsg in hook_cwp/hook_getmsg von u16x.c,
IOleInPlace*-Tabellen in olerpc.c, Weiterreichen in oledh.c un_qi,
`ole_ip_task_end`, R_OLE Teil 7, R_OLESV Verb -5),
f0ad80d Office-Gegenprobe (neu gui/oleadv.c Benachrichtigungshalter,
`oleadv` in GXFILES; ole2.c ProgID in CLSIDFromString, Warten auf
EXE-Server, CoInitialize je Task; gdi.c NDC 64 + NOBJ 1024 in eigenen
Segmenten (dcv/ob als Fernzeiger, dcrg_sel bei Bedarf); user.c
DeferWindowPos sammelt, MessageBox-Text in der Spur),
e0b29df (user.c SetParent legt alte Fläche frei, dlg.c
listbox_proc beantwortet WM_SETREDRAW selbst),
1a14894 WordArt 2 (gdi.c bm[] fern NBM 512; oledh.c OleNoteObjectVisible,
GetConvertStg, OleConvert*, OleRegEnumFormatEtc + ordinals.txt; user.c
owned_up/above_foreign in activate; olerpc.c Querruf-Spur),
db84b4f Klick wie Windows 3.1 (user.c click_mark/click_notify:
WM_PARENTNOTIFY + WM_MOUSEACTIVATE beim Abholen, DefWindowProc
WM_MOUSEACTIVATE an die Eltern),
b01a692 Standard-Handler (oledh.c oo_enumverbs/oo_usertype erst
Registrierung, dann Server),
b11c707 OLE2DISP/OLE2NLS eingebaut (neu gui/odisp.c, gui/onls.c,
gui/demo/r_disp.c + Soll; exports.c disp_native + gui_now (DGROUP-Puffer
fuer DosGetDateTime, auch ole2.c CoFileTimeNow), ole2.c odisp_data,
mkexp.py MODS, ordinals.txt; x87 per #pragma aux – auf dem 286 braucht
das einen 287, sonst Gleitkomma-Umwandlungen sperren),
fddeffe CreateDispTypeInfo/CreateStdDispatch/DispInvoke (odisp.c,
R_DISP Teil 7 + Soll),
20ef1e5 Untermenues in Aufklappmenues (menu.c: Ebenen pw_/pm_/ps_,
lv_open/sub_open/lv_mouse/lv_key),
034478f TYPELIB eingebaut (neu gui/otlb.c, gui/demo/r_tlb.c ohne Soll im
Repository; odisp.c od_call ausgelagert, ole2.h OD_PD/OD_MD, exports.c
tlb_native, ordinals.txt TYPELIB, mkexp.py MODS, build.sh GXFILES;
NET1/REGSRV von Diskette 3 auf 5 – auf 5.x Diskettenaufteilung prüfen),
7a31a71 OnDataChange bekommt eine Kopie des Mediums (olerpc.c med_loan/
A_MLOAN, krnl.c GlobalFree ruft ole_unloan, gui.h),
CONHOST/NET/CALC/CLOCK/CONTROL/WINFILE
auf Diskette 5; auf 5.x
eigene Diskettenaufteilung prüfen.

(71) Systemverzeichnisse (main ff5aeee, `docs/SYSTEM-DATEN.md`
„Systemverzeichnisse“, 14.12.2026): Windows-Verzeichnis `X:\DOS` statt
`X:\DOS\GUI` (gui/ini.c `windir`, alte Installationen mit
`\DOS\GUI\WIN.INI` behalten es), REGSRV sucht ATREG.REG ebenso, Symbole
in build.sh nach `DOS/`; SYS lässt Win16-Dateien in `\DOS`/`\DOS\SYSTEM`
liegen (`foreign`), `/A` mit `\DOS\FONTS` und `\DOS\GUI`, ATSYS mit
`DOS\FONTS\`; VerInstallFile ersetzt keine FX-Programme, VIF-Werte
berichtigt (gui/cpl.c). Alles 286-tauglich; Diskette 1 von 5.x auf Platz
für SYS.EXE prüfen.
(72) erledigt 17.12.2026 (ohne UEXT2/HOSTNAME, die gibt es auf 5.x
nicht bzw. AUTOEXEC ruft es nicht; Diskette 1 voll: HEAD/TAIL/WC/UNIQ/TR
dafür auf Diskette 2, wie main; 6 KB frei) – SETUP auf HPFS-Partition aus FDISK (main e4ff018, 15.12.2026,
vom Nutzer gemeldet: „UHPFS.EXE fehlt“, SETUP fragte immer wieder):
SETUP lädt HPFS.IFS von Diskette 1 (`DRVL_IFS`) und richtet direkt auf
HPFS ein, `is_target` nur FAT/FAT32/HPFS/leer (kein 83h), `drv_on`
HPFS.IFS aktiv bei HPFS-Ziel, `run()` lässt Fehlermeldungen bis zur
EINGABETASTE stehen; build.sh: HPFS.IFS, UHPFS.EXE, HPFSBOOT.BIN,
UEXT2.EXE und HOSTNAME.EXE (AUTOEXEC ruft es) auf Diskette 1, dafür
CACERT.PEM auf eine spätere. Mit dem HPFS-Rückport (21) mitnehmen;
Platz auf Diskette 1 von 5.x prüfen.
(73) WM_PAINT nach DispatchMessage nicht verlieren (main 268e506,
15.12.2026, vom Nutzer gemeldet: Reste von Dateimanager und Menü in der
Hauptgruppe): gui/user.c `DispatchMessage` setzt `need_paint` = 2 vor
dem Aufruf und löscht danach nur bei 2 (neues InvalidateRect während
des Zeichnens bleibt). Die Stelle gibt es auf 5.x schon – einzeln
übernehmbar, 286-tauglich.

(74) MSINFO (Word 6 Info/Systeminfo; main 330d431 Kernel, 3d84fe5 GUI,
15.12.2026, vom Nutzer gemeldet): kernel/neload.c `ne_cmos` bildet
IN/OUT AL auf die CMOS-Ports 70h/71h für Prozesse mit Win16-INT-Handler
nach (Aufruf in `ne_r3int1` bei #GP(0)), gui/krnl.c beantwortet INT 11h/
12h. Beides 286-tauglich; auf dem 286 liefert die GUI-Task die Ports nur
über die I/O-Rechte – prüfen, ob IN/OUT dort auch mit #GP(0) ankommt
(IOPL 3 vorn im TSS der GUI würde den Zugriff einfach durchlassen).
Erledigt 17.12.2026: `ne_cmos` in neload.c (Rahmen von `r3_try`: AX =
f[-2], DX = f[-4]); IN/OUT kommt auf dem 286 ohne IOPL als #GP(0) an.
Nicht eigens mit MSINFO geprüft (Testreihe unverändert).

(75) Platzprüfung Office-Setup (main c8cd336, 15.12.2026, vom Nutzer
gemeldet: negative Werte „Erforderlich/Verfügbar“ bei „Vollständig“):
OpenFile(OF_EXIST) meldet eingebaute Module mit Pfad nur noch im
Systemverzeichnis; dort liefert INT 21h 4Eh einen Eintrag (Größe 0,
10.03.1992), 4300h Attribut 20h, GetFileVersionInfo 3.11.0.1000
(`bmod_name`/`bmod_sys` in gui/krnl.c, `bm_ver` in gui/cpl.c). Vorher
rechnete das Setup von Office 4.2c mit Stapelresten als Größe von
COMMDLG.DLL. 286-tauglich, gehört zum Win16-Rückport.

(76) REGEDIT.EXE (main ff18353, 15.12.2026) ist übernommen: Kommandozeile,
Textmodus und Fenster, REGSRV `RQ_RENAME`/ENUMKEY-Kennung, regcli
`rc_rename`/`rc_kflags`, Ablage `\DOS` (Disketten der Reihe nach), in
QEMU geprüft. Beim GUI-Rückport noch: `-DRE_NOTABS` in build.sh
streichen (die 5.x-GUI kann LB_SETTABSTOPS noch nicht, Spalten bis dahin
mit Leerzeichen) und `we_regedit` aus gui/krnl.c samt main 1371d98
(WinExec("REGEDIT") ohne Datei startet REGEDIT.EXE, mit Datei trägt
GUI.EXE selbst ein); im 5.x-GUI.EXE gibt es weder das eine noch das
andere.
(77) Tempo-Schritt 2 von main (16.12.2026, `docs/OPTIMIERUNG.md`): A1
Platz in der Auslagerungsdatei behalten (main 66a2474, kernel/segpg.c
`ps_sel`/`sa_unkeep`, swap.c) – auf 5.x nur, wenn die Segment-Auslagerung
einen vergleichbaren Platz je Segment hat (`docs/SWAP-5X.md`), sonst
weglassen; BitBlt mit zwei Operanden byteweise `fast_row78` (main 3a98015,
gui/gdi.c, reiner 286-C-Code), `src_align` (main daf8f08) und der
kleinere Symbol-Zwischenspeicher unter 6 MB (main 22a8817) mit dem
GUI-Rückport mitnehmen.
(78) x87-Emulator `EMU387.SYS` (main fadfac0, 16.12.2026,
`docs/OPTIMIERUNG.md` D3) – lohnt auf dem 286 ohne 287 besonders.
Rechenkern `drivers/fpcore.c`/`fptrans.c` ist 16-Bit-C ohne
386-Befehle (mit `-2` übersetzen, `tools/fptest.c` auf dem Wirt
mitnehmen); `drivers/emu387.c` braucht eine 286-Fassung: Adressen nur
16 Bit (66h/67h ablehnen, kein SIB, kein D-Bit), LAR/LSL/VERR/VERW mit
16 Bit, `rd8`/`wr8` ohne EDX, keine V86-Boxen (`EMR_VM` entfällt).
Kernel: `DH_FPUEMU` 42, `emu_reg`/`fpu_emu` in kernel.c, `exc7` mit
Fall 2 (start.asm; auf dem 286 ohne PUSHAD – Rahmen anpassen), MSW.EM
ohne 287 setzen, Zustand in `TD_FPU` bzw. dem 5.x-Gegenstück.
SETUP/`tools/treiber.def`: Klasse `CPU`, Erkennung `NOFPU`.
Erledigt 17.12.2026: Rechenkern unverändert von main, `drivers/emu387.c`
in 286-Form (ohne `#ifdef`, eigene Datei), Kernel wie beschrieben
(Rahmen `es ds PUSHA ip cs flags sp ss`, Zustand in `TX_FPU`, jetzt 96
Byte; nach der Kompatibilitätsbox setzt `emu_msw` EM wieder), SETUP und
treiber.def mit `CPU`/`NOFPU`, `\DEMO\FPT.EXE` (apps/fpt.asm ohne CPU386
ohne 32-Bit-Adressen). QEMU mit `/F`: FPT Byte für Byte wie der Emulator
auf main; 86Box SCAT ohne 287: FPT gleich, GUI und Uhr laufen.
(79) Importe beim Laden eines Segments schneller (main 0a8baed,
16.12.2026, `docs/OPTIMIERUNG.md` B9, reiner 286-C-Code): `exp_builtin`
merkt sich das letzte Modul (zurückgesetzt in `exp_rescan`), `exp_find`
sucht binär (Länge `n` in `modtab`, `tools/mkexp.py` trägt jede Funktion
nur einmal ein), `fstricmp` ohne `up` je Zeichen – mit dem GUI-Rückport
mitnehmen; hilft auf dem 286 mit wenig Speicher, wo Code oft nachgeladen
wird.
(80) Clipping/Ungültigmachen schneller (main 6f4e97f, 16.12.2026,
`docs/OPTIMIERUNG.md` B10, reiner C-Code in gui/user.c): `clip_window`
und `inval_kids` mit Bezugswerten je Ebene und Schleifen bis `ww_top`
(gesetzt in CreateWindow) – mit dem GUI-Rückport mitnehmen.
(81) Musterfüllung 16 Farben ohne `ropb` je Byte (main, 16.12.2026,
`docs/OPTIMIERUNG.md` B11, gui/gdi.c `pat_core`, reiner C-Code) – mit
dem GUI-Rückport mitnehmen.
(82) REGSRV hält die 128 KB Zeilen-/Datenpuffer nur beim Laden und
Importieren (main 3fbda42, `bufs_get`/`bufs_put` in apps/task_regsrv.c,
16.12.2026) – gleich übernehmbar, gerade auf dem 286 mit wenig Speicher.
(83) Kernel-Tabellen erst bei Bedarf (main feb8255, 16.12.2026,
`docs/OPTIMIERUNG.md` A4): NE-Modultabelle (60 KB) erst mit der ersten
DLL (`ne_tab`, `ne_ok` für NEX()), Pipe-Puffer je Instanz (`np_bs`)
statt 8 × 4 KB beim ersten DosMakeNmPipe – kernel/neload.c und
kernel/npipe.c gibt es hier schon, gleich übernehmbar (spart ~90 KB).
(84) GUI.EXE verwirft eigenen Code statt ihn auszulagern (main 9031895
Kernel + acb89eb GUI, 16.12.2026, `docs/OPTIMIERUNG.md` A3): Kernel
`ne_modname` mit Kennung 0 = eigenes NE-Programm, `user_ok` prüft P=1
(LAR) – beides gleich übernehmbar; GUI `gx_discard`/`gx_reload` in
gui/w16ldr.c mit dem GUI-Rückport (Segmentbereich über `np_load` und
`win_flags` bestimmt, auf 5.x nach dem Rückport neu prüfen).
(85) Zwischenablage auch ohne Maus (main 5c770c1, 16.12.2026): kernel/
vio.c legte `clip_sel` erst in `vio_mou_reg` an – ohne Maustreiber
liefen DosClipPut/DosClipGet ins Leere (Kopieren/Einfügen in EDIT und in
Eingabefeldern der Oberfläche). Auf main ruft `vio_open` `clip_init()`;
hier steht derselbe Fehler (clip_init nur in vio_mou_reg) – gleich
übernehmbar. Erledigt 16.12.2026 mit dem GUI-Rückport.
(86) GUI-Rückport aus 6.6 (16.12.2026, `docs/VERSIONEN.md` „GUI-Rückport
aus 6.6“): `gui/` und die GUI-Programme vom Stand main da4fab2, dazu
die Kernelteile `SEG_NPHND`/`ABSENT`/`XCPTHND`/`SEL40`/`ALIAS`/`GETDESC`/
`SETDESC`/`NEWSEL`/`HUGE` (neload.c) und `r3_try` (start.asm). Damit
erledigt: alle reinen GUI-Punkte oben ((1)–(7), (13)–(22), (24), (28),
(29), (31), (32), (34), der GUI-Teil von (42), (55), (63), (65), (70),
(73), (75), (76), (77), (79)–(81), (84)), aus (71) Windows-Verzeichnis,
`\DOS\FONTS` (SYS /A, ATSYS) und REGSRV, (85). `include/fapi_abi.h` hat
dafür einen Block „aus 6.6“ – bei weiteren GUI-Übernahmen dort ergänzen.
Noch offen: Kernel-Gegenstücke, die die GUI nur nutzt, wenn es sie gibt –
VioDirect (1, erledigt 17.12.2026), VESA-Aufrufe (66), DosDevIOCtl (51, erledigt 17.12.2026), Grafiktreiber mit
2D-Einheit/Zeiger (56)/(57)/(67; W32.SYS und CIRRUS.SYS erledigt 17.12.2026), MSINFO-CMOS (74, erledigt 17.12.2026), `SEG_DISCARD` (84,
erledigt 24.12.2026 für Win16-Code), `ne_modname` Kennung 0 (84, erledigt
17.12.2026; `user_ok` mit P-Bit bewusst nicht – auf 5.x hat ein
ausgelagertes Datensegment P=0 und wird beim Zugriff nachgeladen); außerdem (78)
(erledigt 17.12.2026),
(82), (83) – (82)/(83) erledigt 17.12.2026 (`docs/VERSIONEN.md`
„Nachträge“, dazu LDT 256 unter 3 MB und vio.c in KTEXT3). Mit jeder weiteren GUI-Übernahme `gui/` wieder ganz von main
nehmen und nur build.sh (ohne `-DCPU386`) anpassen.
(87) erledigt 17.12.2026 (`gui/` ganz von main) – GUI-Feinschliff (main 5c5a19c, 17.12.2026): gui/gdi.c `gfx_fbase`
Basiseinheit x aus „A..Za..z“/52 (MSINFO aus Word 6 zu schmal),
gui/user.c Beschriftung minimierter Fenster in MS Sans Serif 8 (`ic_font`),
PROGMAN Klassensymbole GRUPPE.ICO/PROGMAN.ICO (tools/mkicons.py neu
gezeichnet), DRUCKMAN zeigt den Standarddrucker; auf main liegt
DRUCKMAN.EXE jetzt auf Diskette 5 – hier die Disketteneinteilung prüfen.
Reiner C-Code, 286-tauglich; kommt mit der nächsten GUI-Übernahme
(`gui/` ganz von main) mit, Programme apps/task_progman.c,
apps/task_druckman.c einzeln.
(88) erledigt 17.12.2026 (CONTROL Klang, WAVs in \DOS) – Multimedia Stufe 1, Klang wie Windows 3.1 (main 4caf5d0, 17.12.2026,
`docs/MULTIMEDIA.md` auf main; Multimedia kommt laut Nutzer noch in 5.6):
CONTROL Bereich Klang (apps/task_control.c `a_klang`: Ereignisse aus
`[sounds]`, WAV-Dateien, Test, Beep=), neuer Kernaufruf `sndPlaySound`
hinten in gui/native.txt (`GuiPlaySound` in apps/atgui.c/.h), eigene
Klänge aus tools/mkaudio.py (GLOCKE/HINWEIS/STOPP/FRAGE/STERN/ATSTART/
ATENDE.WAV nach `\DOS`, auf main Diskette 5 über HDDOS5) mit Vorgaben in
gui/ini.c `v_snd`, MessageBox spielt den Klang zum Symbol (gui/user.c),
Beep=no macht MessageBeep still, Start-/Endeklang (gui/main.c `st_snd`,
gui/mmsystem.c `mm_sysnd`), Tonthread `PRTYC_TIMECRITICAL` (auf 5.x
kooperativ: prüfen, ob FAPI_PRTY dort wirkt, sonst weglassen),
sndPlaySound ohne `AUD_SMALL`. Reiner C-Code, 286-tauglich; GUI-Teil
kommt mit der nächsten GUI-Übernahme, CONTROL/atgui/mkaudio/build.sh
einzeln. Die weiteren Stufen (Aufnahme, CD-Audio, AVI) folgen hier als
eigene Punkte.

(89) erledigt 17.12.2026 (5.x hat keine Threads: KLANGREC liest/füttert ohne Thread aus dem Zeitgeber, 50 ms, ohne AUD_SMALL; MMSYSTEM-waveIn bleibt ohne Thread aus; AUD_BLASTER/AR_BLASTER der Box nach 17/16 verschoben, damit 14–16/13–15 wie main) – Multimedia Stufe 2, Aufnahme (main 1d719ce Treiber/Kernel, b181cfd
GUI, 17.12.2026, `docs/MULTIMEDIA.md` auf main): SB16.SYS nimmt auf
(`AR_RECSTART`/`AR_READ`/`AR_RECSTOP` 13–15 in include/drv.h, DMA-Modus
54h, SB16 42h + BEh/CEh, DSP 2.01–3.xx 40h + 48h + 2Ch, `AUDCAP_REC`),
kernel/audio.c `AUD_RECOPEN`/`AUD_READ`/`AUD_RECCLOSE` (14–16,
`rec_task`, `areq[NAUD + 1]`). MMSYSTEM: waveIn* mit Aufnahmethread
(`wi_thread`, braucht den Tonthread wegen der Sperre; Threads gibt es
auf 5.x, kooperativ prüfen, ob der Leser oft genug drankommt), MCI waveaudio
record/save/„open new“ (`mr_*` in gui/mmsystem.c, gui/mci.c).
KLANGREC.EXE (apps/task_klangrec.c, eigener Thread für AUD_READ/
AUD_WRITE) mit Symbol aus tools/mkicons.py, PROGMAN-/ddeprog-Gruppe Zubehör;
gui/demo/mmtest.c. Treiber 286-tauglich prüfen (nur 8/16-Bit-Ports).

(90) erledigt 17.12.2026 (287XL bleibt, CPUID nur mit CPU386) – SYSINFO (main 971c361, 17.12.2026): Version aus build/atver.h,
Fenster nach der längsten Zeile (`GuiGetTextExtent`, `GuiMoveWindow`),
BIOS-Text ganz, ab 486 „FPU eingebaut“; CPUID-Erkennung (Name, Pentium
III …) nur unter `#ifdef CPU386` – hier entfällt sie, der 286-Weg bleibt.
(91) erledigt 17.12.2026 (mit `gui/`) – Alt+Tab wie Windows 3.1 (main e16b9ef, 17.12.2026): gui/user.c
`cs_step`/`cs_draw`/`cs_poll` (Kasten mit Symbol und Titel, Wechsel beim
Loslassen von Alt, `user_input` fragt den Umschaltzustand ab), Strg+Esc
und `SC_TASKLIST` -> `taskmgr_key` (TASKMGR). Reiner C-Code; kommt mit
der nächsten GUI-Übernahme. Prüfen, dass der 5.x-Kernel Alt+Tab und
Strg+Esc durchreicht (main: nur Alt+Esc bleibt beim Kernel).
(92) erledigt 17.12.2026 (zusammen mit (72)) – HPFS-Buchstaben in
Plattenreihenfolge (main a728bd9, 6.6 edaa30f, vom Nutzer gemeldet:
Setup-Diskette, HPFS auf SCSI-Einheit 0 fehlte, FAT auf Einheit 1 wurde
C:): `cfg_hpfs_line` sucht vorab eine aktive Zeile `IFS=...HPFS.IFS`,
`cfg_hpfs_mod` (blkmnt.c, auf main cfgboot.c/kernel.c) lädt das Modul
dann vor allen Treibern, beim Start von HPFS ebenso (vorher nach
BASEDEV=); Diskette 1 mit aktiver Zeile (build.sh `config.fd`), SETUP
schreibt sie aktiv, wenn es ein HPFS-Laufwerk gibt (`hpfs_vol`). QEMU:
Diskette 1 mit HPFS an IDE 0 und FAT an IDE 1 -> C: HPFS, Setup von vier
Disketten auf HPFS, Neustart von HPFS.
(93) erledigt 17.12.2026 ohne MSCDEX-Audio der Box (5.x hat kein redir.c) – Multimedia Stufe 3, CD-Audio (main 2cceea6 Treiber/Kernel/CDPLAY,
1933cab GUI, 7d93332 Haken beim Task-Ende, 17.12.2026, `docs/MULTIMEDIA.md`
auf main): drivers/cdaudio.h + `DRV_CDAUDIO` (12, include/drv.h) in IDE,
AHCI, AHA154X, NCR8XX, AIC7XXX, NCR5380, VIOSCSI (Sense 5 beim Lesen
einer CD still); FAPI 72h `FAPI_CDAUDIO`/`CDA_*`/`struct fapi_cdaudio`
(include/fapi_abi.h), kernel/audio.c `cd_fapi`, kernel.c `blk_cmd` statt
`blk_eject`-Innenteil (Prüfung gemeinsam mit FAPI_EJECT). CDPLAY.EXE
(apps/task_cdplay.c, HDDOS5). GUI: MCI cdaudio in gui/mci.c (`T_CD`,
`cd_*`, Zeitformate MSF/TMSF, `mci_poll`), gui/ini.c `sys_mcicda`,
gui/u16x.c `hook_task_end` aus `user_task_end`, gui/demo/mmtest.c `CD`.
Alles C/16 Bit, 286-tauglich (Sektor-/MSF-Rechnung ohne Division).
Dazu main f36d391: MSCDEX-Audio der Box in kernel/redir.c (`cd_req`,
`kf_cdaud` in audio.c) – nur, soweit 5.x MSCDEX in redir.c hat.
Dazu main ee3359c: CD-Spieler CDSPIEL.EXE (apps/task_cdspiel.c, GUIAPPS,
HDDOS5, Symbol in tools/mkicons.py, Zubehör in task_progman.c/ddeprog.c).
(94) Matrox im Textmodus (main 0463e49, 17.12.2026, vom Nutzer gemeldet:
1024x768 True Color abgelehnt): kernel/vesa.c `vbe_size` merkt sich im
Probemodus Liste, Speicher und ModeInfo-Blöcke (`vb_mx`, `mx_sel` per
kseg_alloc, 64 Byte je Modus), neues `vbe_mi` statt 4F01h in `vbe_mode`/
`vesa_boxinfo`, `vesa_bios` schaltet vorher den Probemodus ein. Nur
nötig, soweit 5.x `vbe_size` und eine Matrox-Karte (AGP/PCI) bedient.
(95) erledigt 17.12.2026 – PROGMAN-Gruppen (main 51d82a7, 17.12.2026): Bildlaufleiste, wenn
Symbole herausstehen (`sb_upd`/`set_sy`, `sy` in `struct grp`),
Symboltitel in MS Sans Serif 8 mit `wrap_title`. Reiner C-Code in
apps/task_progman.c, kommt mit der nächsten Programmübernahme.
(96) erledigt 17.12.2026 direkt hier – Symbole im Programm (main
0dbbc38): Ressourcenteil im FX-Format (`include/fx.h` `FX_FLAG_RES`,
`mkfx.py --res`, build.sh `icons_of`), ExtractIcon in gui/icon.c (wie
main), PROGMAN/CONTROL/ddeprog ohne .ICO-Dateien; dabei aus (87) die
Klassensymbole von PROGMAN (Symbol 0/1 aus PROGMAN.EXE, ohne die
Schrift). KLANGREC/CDSPIEL bekommen ihr Symbol über `icons_of`, sobald
sie mit Multimedia herkommen (in PROGMAN-Vorgaben dann ohne .ICO).
(97) entfällt 17.12.2026 wie (48) (Entscheidung des Nutzers, ext/exFAT nicht auf 5.x) – Start von ext2/ext3 und exFAT (main 387f4a3, 17.12.2026, Wunsch
des Nutzers): `boot/extboot.asm` (Schein-BPB in Sektor 0/1, Micro-FSD im
Inode 5) und `boot/exfatboot.asm` (Sektoren 0–8, zwei NASM-Schritte,
build.sh) sind 286-Code; preload.c `boot_mufs` statt `boot_hpfs` (1 HPFS,
2 ext, 3 exFAT), `cfg_hpfs_mod` lädt EXT.IFS/EXFAT.IFS, `find_boot_vol`
Byte 100 bei exFAT, `cfg_ifsalias` (cfgboot.c). Umbenennung EXT2.IFS ->
EXT.IFS (ifs/ext.c), UEXT2.EXE -> UEXT.EXE (task_uext.c, uext_fmt.c,
neu uext_boot.c für /BOOT), treiber.def, SYS (task_sys.c) und FORMAT /S.
EXFAT.IFS: IFSM_BMAP; UEXFAT /BOOT nur mit EXFAT_RW. Kommt mit dem
HPFS-Rückport (modfs.c, IFS_CLASS_DISK fehlen hier noch, siehe (72)).
(98) erledigt 17.12.2026 (GUI spricht nur noch DISPLAY$; W32/CIRRUS mit DDI_INFO) – Grafik-DDI 1.0 (main 6a50c5f, 17.12.2026, Wunsch des Nutzers:
eine stabile Treiberschnittstelle, `docs/DDI.md`): include/fapi_abi.h
`DDI_*`/`struct ddi_info`/`DDIC_*`/`DDIB_*` (alte `MGA_*` als
Gleichsetzung), drivers/gfxddi.h (`ddi_info_put`), W32.SYS/CIRRUS.SYS
`DDI_INFO`, kernel/apm.c `dev_ioctl`: Name `DISPLAY$` -> `gfx_drv`
(DH_GFXREG), gui/gdi.c `acc_setup` nur noch über `DISPLAY$` und `caps`.
Alles 286-tauglich; docs/DDI.md mit übernehmen.
(99) DRV_INFO für die Plattentreiber (main 2fb81e6, 17.12.2026, DDI
Stufe 3, `docs/DDI.md`): include/drv.h `DRV_INFO`/`struct drv_info`/
`DRVC_*`/`DRVB_*`/`DRVF_*`, drivers/drvinfo.h, die Plattentreiber (hier
nur die vorhandenen), kernel/apm.c `drv_info_load`/`drv_info_user`
(kseg), kernel.c `load_driver` (nach drv_trim) und `drv_fapi`
(`DRVL_DDI` 3), apps/fapi.h `DosDrvDdi`, DEVLOAD /L zweite Zeile.
(99) erledigt 17.12.2026 (mit `gui/`) – Access-2.0-Aufklapplisten (main fc115d8, 17.12.2026, vom Nutzer
gemeldet): gui/user.c `q_route`/`ht_route` (WM_NCHITTEST beim Abholen,
HTTRANSPARENT, Mausfang für wartende Nachrichten, WM_SETCURSOR-Ziel),
`mkey`/`mkey_sync` für GetKeyState, DefWindowProc WM_NCHITTEST,
SetWindowPos SWP_SHOWWINDOW ohne Aktivieren bei SWP_NOACTIVATE;
gui/gui.h `rt` in `struct wtask`, IsChild; gui/mdi.c `mdi_click_act`;
Test R_MSG „USER.Durch.*“ samt Soll. Reine C-Logik, 286-tauglich.
(100) entfällt 17.12.2026 wie (48) (Entscheidung des Nutzers, ext/exFAT nicht auf 5.x) – SETUP-Dateisystemwahl wie Windows NT (main eeeee37 + 5ee1876,
17.12.2026, Wunsch des Nutzers): apps/task_setup.c `choose_fs` (Liste
beibehalten/FAT/FAT32/HPFS/ext2/ext3/in HPFS umwandeln, ersetzt F4),
`has_linux`/`ext_load`/`ext_target` (seit main e53e4b8 EXT.IFS auf
Diskette 1 ohne Wechsel, FC.EXE dafür auf 5; auf 5.x Platz auf
Diskette 1 prüfen), `is_target` nimmt EXT und jede leere
Partition; Kernel `mod_unbusy` (modfs.c, vor DRV_OPEN_LOCK in
kernel.c) – kommt mit dem HPFS-/ext-Rückport (72)/(97). 286-tauglich.
(101) entfällt 17.12.2026 wie (48) (Entscheidung des Nutzers, ext/exFAT nicht auf 5.x) – CONVERT FAT -> ext2/ext3 an Ort und Stelle (main 982b679,
17.12.2026, Wunsch des Nutzers): apps/uext_conv.c (neu),
apps/task_uextcv.c (UEXTCV.EXE = task_uext.c mit UEXT_CV, nur tz.o,
DGROUP 65.362 Byte – auf 5.x mit -2 neu messen), task_uext.c `boff` in
rd_secs/wr_secs, uext_boot.c `bt_load`/`bt_inst`, uext_fmt.c `f_hook`,
task_convert.c `need_ext`/`cfg_ext` und /FS:EXT2|EXT3, build.sh
UEXTCV in HDSYS5. Reine C-Logik, 286-tauglich; kommt mit (97).
  Rückweg ext -> FAT16/FAT32 (main 6486828): apps/uext_tofat.c
  (/TO16|/TO32 [/NOEA], braucht bootcode.h mit BOOT32 – auf 5.x nur
  FAT16, wie uhpfs_tofat.c mit NOFAT32 weichen), UEXTCV ohne Prüfung
  (`#ifndef UEXT_CV` in task_uext.c, do_boot in uext_boot.c),
  task_convert.c Zweig fsname EXT bei /FS:FAT16|FAT32.
(102) PCMCIA.SYS (main 7263779, 17.12.2026, Freigabe des Nutzers):
drivers/pcmcia.c (neu, 286-Code), build.sh Treiberliste und HDSYS5,
tools/treiber.def (HAND, `REM BASEDEV=PCMCIA.SYS` vor AHA154X),
NE2000.SYS mit /P: auch ohne PROM-Kennung "WW". UNGETESTET, nur nach
Datenblatt (kein Emulator hat einen PCMCIA-Controller) – Warnbox in
docs/TREIBER.md mitnehmen. Braucht DH_PHYSMAP (auf 5.x vorhanden, für
das 4-KB-Fenster bei D000h prüfen) und DRV_INFO (drvinfo.h fehlt auf
5.x noch, kommt mit dem DDI-Rückport – sonst den Fall weglassen).

(103) Druck-DDI 1.0 (main 2a81ece, 17.12.2026, Entscheidung des Nutzers,
`docs/DDI.md` „Drucker“): include/pdi.h, pdr/ (pcl.c, ps.c, pdrlib.h –
286-Code, `-mc -zc -zu -zdp -2`, ohne Datensegment; NIE `-zdf`, sonst
lädt Watcom DS um), build.sh (Bau + Prüfung „kein DGROUP“, HDSYS3 mit
PCL.PDR/PS.PDR), gui/pdi.c (+ in GCFLAGS-Liste und Link), gui/pdev.h,
gui/print.c (PCL/PostScript raus, pcall/page_out), gui/commdlg.c `fd_e`
nicht mehr static. Braucht DosLoadModule (vorhanden). Prüfen: W16TEST
schreibt W16TEST*.PRN/.PS Byte für Byte gleich wie vorher.

(104) DRV_INFO in allen übrigen Treibern (main fcc4c31, 17.12.2026,
Auftrag des Nutzers, `docs/DDI.md` „Übrige Klassen“): je `case DRV_INFO`
+ `#include "drvinfo.h"` in SB16, MOUSE, den Netzkarten (Makro
`NET_INFO` in drivers/netlib.h aus `net_reg`; NE2000 `n_loc`), MGA
(`g_loc`), W32, CIRRUS, VIOSER, VIORNG, VIOBAL, EMU387 – auf 5.x nur
die Treiber, die es dort gibt; setzt (99) voraus (drvinfo.h, DRV_INFO
im Kernel). Doku: Ton-/Maus-DDI 1.0, Entwürfe DH_KBDEVENT/DH_COMREG/USB.

(105) erledigt 22.12.2026 – GDI-Pixelreste (main 23a2485 und 901d8f3, 17.12.2026, Auftrag des
Nutzers, Fahrplan Schritt 5): gui/gdi.c `ell_sty` (Linienstile an
Ellipse/Arc/Chord/Pie), `sty_bk`, Chord-Sehne ab Endpunkt auf dem Strahl,
`pfill` mit floor(x + 1/2) und in GDI2_TEXT, `ex_build` a = 0; dazu das
Messprogramm gui/demo/r_ell.c (build.sh, w16ref.img). Reiner GUI-Code,
286-tauglich (-2); kommt mit dem nächsten gui/-Abgleich von main.
Prüfen: RUNALL wie main (R_MF 2, R_GDI 37 ungeklärt).

(106) erledigt 22.12.2026 – Ellipsen-Tabelle (main 7cf9d5a, 18.12.2026, Entscheidung des
Nutzers): gui/gdi.c `ex_ftab`/`ex_fix` (GDI2_TEXT, 66 gemessene Zeilen
für a <= 35, b <= 31), Aufruf am Ende von `ex_build`. Reiner GUI-Code,
286-tauglich; mit dem nächsten gui/-Abgleich. Prüfen: RUNALL wie main
(R_MF 0, R_GDI 20 ungeklärt, nur Ringe).

(107) erledigt 22.12.2026 (Rückport aus 6.6, MMTEST AVI/V in QEMU 0 Fehler) – AVI-Wiedergabe, MCI avivideo, Medienwiedergabe (main ac738e8,
18.12.2026, Entscheidung des Nutzers: Multimedia auch in 5.6): neu
gui/avi.c (GX), apps/task_media.c (MEDIA.EXE, GUIAPPS, Diskette 5),
tools/mkavi.py (AVITEST.AVI nur auf die Platte), MMTEST AVI/P; Aenderungen
in gui/mci.c, mmsystem.c (Besitzer 4, mm_lkfree/mm_lkback), ini.c, user.c
(Klasse AVIWnd), native.txt (mciSendString, mciGetErrorString hinten),
apps/atgui.c/h (GuiMciSend/GuiMciError), mkicons.py, PROGMAN/ddeprog.
5.x hat KEINE Threads: av_feed laeuft dort nur aus mm_pump (Hauptschleife,
wie KLANGREC) - pruefen, ob der Ton auf dem 286 reicht (sonst Vorrat
groesser). mm_lkfree/mm_lkback sind ohne Thread wirkungslos. Pruefen:
MMTEST AVI im SCAT (scata, SB16), RUNALL wie main.

(108) erledigt 22.12.2026 – PROGMAN sichert bei WM_ENDSESSION (main 53f8cfc, 18.12.2026, vom
Nutzer gemeldet): Lage/Größe der Gruppen gingen bei Ende über
Strg+Alt+Entf, TASKMGR /Q oder ExitWindows verloren. Nur
apps/task_progman.c (ein `case`), reine Programmlogik, 286-tauglich.
Prüfen: Nebeneinander, Strg+Alt+Entf -> Herunterfahren, PROGRAMM.INI.

(109) erledigt 22.12.2026 – GetKeyState nach Menüwahl (main, 18.12.2026): `kmsg_sync()` in
gui/user.c, Aufruf in gui/menu.c vor WM_COMMAND (menu_track,
TrackPopupMenu), Deklaration gui/gui.h. Reiner GUI-Code, 286-tauglich.
Prüfen: Datei, Umschalt+B gehalten -> kein Dialog, PROGRAMM.INI.

(109) erledigt 22.12.2026 (ohne dem.c, gibt es auf 5.x nicht) – Audio-CD neben leerer Wechselplatte (main 0f4b8e8 + e037c6c,
18.12.2026, vom Nutzer am P3B-F mit ZIP und AIC7XXX gemeldet): Der
CD-Spieler nahm die leere ZIP (meldete „nicht bereit“) für das
CD-Laufwerk. Kernel: FAPI_CDAUDIO lehnt Laufwerke mit Blockgröße
ungleich 2048 sofort mit FAPI_ERR_DENIED ab (kernel.c `case FAPI_EJECT`);
dem.c `dem_cd_size` meldet 0 statt FFFFFFFFh (Datei-Manager zeigte
4.294.967.294 KB frei). WINFILE (`set_drive`): CD ohne Sektoren ->
Hinweis „Keine Dateien auf dieser CD (Audio-CD?)“. Prüfen: SCAT scata
mit leerem Wechselträger vor der CD, CDPLAY ohne Laufwerk, WINFILE.

(110) erledigt 22.12.2026 – IDE.SYS: ATAPI mit Status 00h nach dem Reset (main d6b5164,
18.12.2026): Paketgeräte löschen DRDY (ATA-4), `probe` hielt Status 00h
für „kein Gerät“ (86Box `ide_isa` fand das CD nicht). Jetzt bei 00h
Signatur 14h/EBh prüfen und direkt zu IDENTIFY PACKET (Marke `atapi`).
Nur drivers/ide.c, 286-tauglich. Prüfen: SCAT mit ATAPI-CD am IDE.

(111) erledigt 22.12.2026 – Cinepak + schneller Weg für 24-Bit-DIBs (main 4c37e1e, 18.12.2026):
gui/avi.c `d_cvid` (Codebücher in eigenem Segment 48 KB, `cvsel`),
gui/gdi.c `dib_rowfast` mit 24 Bit + `rgb2c`-Speicher 1024 Plätze
(`RCN`, fern), tools/mkavi.py `--cvid` -> CVTEST.AVI (nur Platte),
MMTEST AVI/T. Reiner GUI-Code, 286-tauglich (keine 32-Bit-Rechnung außer
DWORD-Masken). Auf dem 286 langsam erwartet (jedes Bild wird dekodiert);
prüfen: MMTEST AVI im SCAT, RUNALL.

(112) erledigt 22.12.2026 – MSVIDEO als eingebautes Modul (main 9c27943, 18.12.2026): neu
gui/msvideo.c (GX), MSVIDEO-Zeilen in gui/ordinals.txt, `MSVIDEO` in
tools/mkexp.py MODS (hinten), exports.c `vfw_native` (MSVIDEO.DLL im
Suchweg geht vor), build.sh GXFILES/Linkliste, MMTEST V. Reiner GUI-Code,
286-tauglich. Prüfen: MMTEST V, RUNALL.

(110) erledigt 22.12.2026 (FAT und HPFS) – ATDOS.SYS am Stück (main 31d2244, 18.12.2026, Wunsch des Nutzers
wie OS/2 OS2KRNL): SYS `cp_kernel` (alte Datei löschen, DosNewSize auf
volle Größe, dann Daten); Kernel `ifs_setsize` ruft bei leerer Datei
`fat_prealloc` (fat.c, Belegungszeiger auf freien Lauf) bzw.
`mod_prealloc` (modfs.c, neuer Auftrag `IFSM_PREALLOC` 24h in
include/ifsmod.h); HPFS.IFS `do_prealloc` (belegt den Lauf). Auf 5.x
ohne exFAT-Teil. 286-tauglich. Prüfen: HPFS mit zerstückelter
ATDOS.SYS, `SYS A: C:` -> ein Bereich (tools/hpfsck.py); FAT16 mit
Lücken -> mshowfat ein Lauf. Der HPFS-Zählfehler (9. Bereich) ist auf
5.x schon behoben (b45acb6).

(111) erledigt 22.12.2026 (nur Zwischenablage; Cache-Segmente und cdra.c gibt es auf 5.x nicht) – Kernel-Tabellen erst bei Bedarf (main dc88fbc, 18.12.2026,
Freigabe des Nutzers, docs/OPTIMIERUNG.md A6): Zwischenablage (16 KB)
erst beim ersten Kopieren (`clip_init` aus `vio_open`/`vio_mou_reg` in
`sel_finish` und `vio_clip_put`, kernel/vio.c) – gilt auch hier. Die
beiden anderen Teile nur, wenn 5.x den Code hat: Cache-Einträge
segmentweise mit dem Cache (`bc_seg_add`, `bc_nmax`), CD-Vorauslesepuffer
(kernel/cdra.c) erst nach dem ersten gelesenen Block, unter 4 MB 16 KB.
286-tauglich. Prüfen: MEM vorher/nachher, Kopieren mit Maus und EDIT.
(112) erledigt 22.12.2026 – Access-2.0: Feld nach Auswahl aus der Aufklappliste leer (main
5f9d59f, 18.12.2026, vom Nutzer gemeldet; setzt (99) voraus):
gui/user.c `sw_nored` – SetWindowPos mit SWP_NOREDRAW lässt ShowWindow
beim Zeigen/Verstecken nichts ungültig machen; Test R_MSG
„USER.Expose.nr.*“ samt Soll. Reine C-Logik, 286-tauglich.
(113) erledigt 22.12.2026 – Access-2.0: Klick aktiviert erst nach WM_MOUSEACTIVATE (main
681bb45, 18.12.2026, vom Nutzer gemeldet; setzt (99) und (112) voraus):
gui/user.c `mc_act` – Hauptschleife aktiviert bei Klicks in den
Arbeitsbereich von Win16-Fenstern nicht mehr selbst, `click_notify`
aktiviert nach WM_MOUSEACTIVATE außer bei MA_NOACTIVATE(ANDEAT); Test
R_MSG „USER.Durch.Auswahl.*“ samt Soll. Reine C-Logik, 286-tauglich.
(113) Virtuelle NE2000 der DOS-Boxen VNE2000.SYS, DH_NETTAP 43 (main
86e453d, 18.12.2026): entfällt auf 5.x – keine V86-Boxen und kein
ATDOSCM. Nur falls die Kompatibilitätsbox je Netz bekommt: DH_NETTAP
(kernel/net.c) als Vorlage. Nichts zu tun.
(114) erledigt 22.12.2026 (ohne v86.c) – Doppelklick nach dem Zeitpunkt des Klicks (main a12dce3 Kernel,
ce1cada GUI, 18.12.2026, vom Nutzer gemeldet: Fenster sprang beim
Verschieben auf Vollbild): kernel/vio.c `struct mouev` mit Takt `t`,
`vio_mou_read` 10 Byte (Puffer in kernel.c/v86.c), MouReadEvent
`MOU_TIME` (4) und `struct fapi_mouevtime` in include/fapi_abi.h;
gui/user.c `mev_t`/`ev_ticks`/`dbl_near`/`ldown_t` (Titel, CS_DBLCLKS,
Systemfeld, MSG.time) und `mv_req` in `user_get_msg` gleich erledigen.
Auf 5.x kein v86.c-Teil, falls dort kein `kf_vio_mou_read`. Kernel und
GUI getrennt übernehmen; 286-tauglich. Prüfen: Programm, das nach
einem Klick beschäftigt ist, Titel anklicken und kurz danach ziehen.
(115) erledigt 23.12.2026 für 5.7 mit CONHOST und EXEC_WINDOW (`docs/VERSIONEN.md` „CMD im Fenster“, NTASK 10; `kfg` = Sitzung mit den Tasten, `fg` = auf dem Bildschirm) – Maus im Fenster einer Textsitzung (main 833ffb5, 18.12.2026, vom
Nutzer gemeldet: MSD in DOS-Box und CMD-Fenster ohne Maus, im Vollbild
mit): FAPI_VIOWIN `VW_MOUSE` (5) in include/fapi_abi.h, kernel/vio.c
`vio_wmouse` + `wm_s`/`wm_br`/`wm_bc`/`wm_dx`/`wm_dy` (vio_mou_pos merkt
die Zelle der Box, vio_mou_delta gibt den Weg dazu), apps/task_conhost.c
`mouse()` mit SetCapture. Reiner 286-Code; Box-Teil nur, wenn 5.x
VMOUSE/VM_POS hat (sonst nur MouOpen-Programme). Prüfen: MAUSTEST/MSD
im CONHOST-Fenster klicken.
(116) erledigt 22.12.2026 – Programm-Manager wie Windows 3.1 (main 022c883f + cc172423,
21.12.2026): erst GUI (gui/user.c `GnSetHotKey`/`hotkey_hit` vor der
F12-Spur in `key_event`, gui/krnl.c `GnExecDir`, gui/ddeprog.c AddItem
mit DefDir, ENT 260, gui/native.txt hinten GnSetHotKey, GnExecDir),
dann apps/atgui.c/h (`GuiSetHotKey`, `GuiExecDir`, WM_HOTKEY) und
apps/task_progman.c (.GRP-Import, [Restrictions], Eigenschaftsdialog,
Autostart; DGROUP 52 KB). Reiner 286-Code. Prüfen: PROGMAN.INI mit
.GRP im Windows-Verzeichnis, erster Start, Strg+Alt+Taste, EditLevel=2.
(117) erledigt 22.12.2026 (QEMU: CD auf leere Platte bis zum Start von Platte) – Setup-CD wie NT/2000 (main 924fd54, 21.12.2026): boot/cdboot.asm
(El Torito ohne Emulation, ISO 9660 als Micro-FSD bei B200h, ist schon
286-Code), kernel/preload.c `boot_mufs` 4 (Ersatz-BPB "CD" bei Byte 54,
ISO9660.IFS vorladen), kernel.c find_boot_vol (PVD Byte 80/821), kein
bios_attach/vol_move bei 4, ks_20c, TEMP; apps/task_setup.c `on_cd`/`sub`
(\DISK2..\DISKn), SETUP in LFNAPPS; tools/mkiso.py, build.sh
atdos-cd.iso, CI. Auf 5.x gibt es keinen INT-13h-Rückfall – nichts zu
überspringen. Prüfen: QEMU -cdrom -boot d mit leerer Platte bis zum Start
von Platte; der SCAT startet nicht von CD (dort SETUP D: von Diskette 1).
(118) erledigt 22.12.2026 (nur Kartei und Reversi, Auswahl des Nutzers) – Zubehör aus osFree (main 37f42ab, 21.12.2026): Verzeichnis
osfree/ (Kartei, Reversi, Minesweeper, Paintbrush, w16libc.c,
w16math.asm, README.md) übernehmen, build.sh `osf_app` hinter dem
mmtest-Block, HDDOS5 (und WITH_GUI=0-Liste), apps/task_progman.c
Standardgruppen (Kartei/Paintbrush in Zubehör, Gruppe Spiele). Win16-
Code mit -2, läuft auf dem 286 ohne Änderung. Prüfen: die vier Programme
aus dem Programm-Manager starten, Kartei speichern.
(119) erledigt 22.12.2026 (samt 9bdb0dc, 1c4eb70, 3b3fe75, 948e10b) – Access 2.0: CS_SAVEBITS, Menü, Nachrichten an zerstörte Fenster
(main c2ecca4, 21.12.2026): gui/user.c `sb_cls`/`sb_chk`/`erase_now`,
Sichern beim Zeigen, Zurückstellen beim Verstecken, `vis_all` in
expose/paint_win, `user_get_msg` überspringt Nachrichten an zerstörte
Fenster; gui/gdi.c `gdi_sbon`/`sb_out` in `gdi_dirty`, `sb_chk` in
`dc_release`; gui/menu.c `inv_item`; R_MSG USER.Expose.popup/sb,
USER.Post.tot (Soll + Gegenproben). Reiner GUI-Code (-2). Prüfen:
Access-Formular „Artikel und Lieferanten“, Liste wählen, Beenden.
Dazu main 9bdb0dc: gui/gdi.c `bm_keep`/`bm_reuse` (neue kompatible
Bitmap gleicher Größe behält den alten Inhalt, R_MSG GDI.NeuBitmap) –
Access-Symbolleiste nach Datenbank schließen grau statt schwarz.
Dazu main 1c4eb70 (6.6 0815f47): gui/user.c `mc_ht` – Klick in die
Bildlaufleiste eines nicht aktiven Win16-Fensters erst nach
WM_MOUSEACTIVATE (HTVSCROLL) aktivieren (R_MSG USER.Durch.Bild.*,
UnionRect nach user2.c); gui/gdi.c `NKEEP` 4 gemerkte Bitmaps,
`bm_keepfree`. Prüfen: Liste „Gesuchter Artikel“ rollen und wählen,
Kategorie-Liste öffnen (Leiste bleibt grau).
Dazu main 3b3fe75 (6.6 0aaebce): gui/gdi.c `bk_band` – auch zwei
Streifen-Bitmaps (über 64 KB, High/True Color) merken; gui/user.c
`clip_window`: Symbole schneiden keine Kinder aus, Kinder eines
Symbols unsichtbar. Prüfen: Access in 1024×768 True Color (Leiste
grau), Access verkleinern (Beschriftung sauber).
Dazu main 948e10b (6.6 34f047e): gui/user.c `clip_window` schneidet
bei WS_CLIPCHILDREN nur den Teil jedes Kindes im Arbeitsbereich aus
(fehlender Rahmen rechts/unten nach Vergrößern/Verkleinern, Linie unter
Access-Menü). Prüfen: Programm-Manager verkleinern, vergrößern,
wiederherstellen (Rahmen vollständig).

(112) SUBST/JOIN-Pfade und Pipe-Puffer erst bei Bedarf (main b099dff,
21.12.2026, docs/OPTIMIERUNG.md A7): Pfade in eigenem Segment `pt_sel`
über `pt_get` (erster SUBST/JOIN, verdeckter Platz), Kernelprotokoll
allein in `subst_sel` (`KLOG_OFF` 0, kern.h); Pipe-Puffer `pipe_sel` in
`FAPI_PIPE` statt beim Start (Meldung ks_71 fällt weg). 286-tauglich,
nur wenn 5.x die verdeckten Plätze (NHID) schon hat, sonst nur SUBST/JOIN.
Prüfen: SUBST, JOIN, Pipe, DMESG, MEM vorher/nachher.

(120) USB-DDI 1.0 und DH_KBDEVENT (main aec6d34, 21.12.2026,
docs/USB.md): nur die Schnittstellen übernehmen, nicht die Treiber
(UHCI/OHCI/EHCI/USBD/USBSTOR/USBHID sind 386-Code). include/usbddi.h
unverändert; include/drv.h DH_IDCREG 44, DH_ATTACHDD 45, DH_POLL 46,
DH_KBDEVENT 47 und struct idc_ent (Nummern frei halten); kernel/kbd.c
`kbd_event`, kernel/net.c IDC-Tabellen, `drv_poll` in `net_poll`,
devhlp_dispatch in kernel.c. 286-tauglich. Prüfen: bauen, Tastatur,
Netz (net_poll) unverändert.
(121) erledigt 22.12.2026 – Funde aus osFree-win16test (main 60c56b2, 21.12.2026,
docs/WIN16-TEST.md): gui/krnl.c Atomtabelle (eigenes 8-KB-Segment,
128 Einträge, Namen bis 255), gui/u16x.c BuildCommDCB streng (vorher
Endlosschleife), gui/ini.c GetSystem-/GetWindowsDirectory mit zu kleinem
Puffer, gui/user.c CloseWindow, WM_SYSCOMMAND bei WS_DISABLED,
SetParent-Antwort. Reiner GUI-Code (-2). Prüfen: RUNALL ohne neue
Abweichung.
(122) erledigt 22.12.2026 (Diskette 4) – GW-BASIC für die Box (main d296c38, 21.12.2026): gwbasic/
(GWBASIC.EXE, LICENSE, README.txt), tools/gwbasic.sh, build.sh HDMDOS5
auf Diskette 5 bzw. \DOS\MDOS der Platte. 8086-Code, läuft auch in der
5.x-Box. Prüfen: GWBASIC in der Box, Datei schreiben, SYSTEM.
(123) erledigt 22.12.2026 – FX-Vertreter stellt den Aufruf des Kunden zurück, bis seine
Fernprozedur fertig ist (main 08fba1a, 21.12.2026, Office-Setup hing
bei „Setup aktualisiert Ihr System“): gui/gsrv.c px_wait mit hold,
px_proc merkt incall, px_batch zählt incall. Reiner GUI-Code (-2).
Prüfen: Office-Setup aus „Programme“ mit Mausbewegung, RUNALL.
(124) erledigt 22.12.2026 (docs/VERSIONEN.md „OS/2-1.x-Schicht“) – OS/2-1.x-Schicht Stufe 1 (main f3d87088 Kernel, 034295da DLLs,
21.12.2026, docs/OS2-1X.md): Kernel ne_env (Umgebungssegment wie OS/2,
AX/BX beim Start, SEG_OS2ENV 14), FAPI_SEEK DX = 0/1/2, FAPI_VIOSETCURPOS
BX = FFFEh fragt ab; os2/ (DOSCALLS/VIOCALLS/KBDCALLS/MOUCALLS/NLS/MSG,
-2, ohne 386-Befehle), tools/os2stubs.py, os2/ordinals.txt,
tests/os2/os2test.c, build.sh (Diskette 5, OS2TEST nur Platte). Auf 5.x
SEG_HUGE/SEG_ALIAS/SEG_GETDESC pruefen (DosAllocHuge, DosCreateCSAlias,
DosSizeSeg). Prüfen: \DEMO\OS2TEST > Datei, alle rc=0 wie auf main.
(125) erledigt 22.12.2026 ohne BOUND=BOX/Rückfall in die Box – OS/2-1.x-Schicht Stufe 2/3 (main b7360ae9 Kernel, 3c140a5e DLLs,
21.12.2026): kernel.c dos_session als Bitfeld (DS_SESSION/DS_BOUNDBOX/
DS_BOUND/DS_FORCE), dos_kind erkennt NEBOUND (0800h) und laesst
gebundene Programme nativ laufen, task_create wiederholt bei
EXEC_ERR_DLL als DOS-Programm im Boxplatz (Marke again), neload.c
Relokationsfehler -> EXEC_ERR_DLL, CONFIG BOUND=BOX (ks_86) + REM-Block;
os2/quecalls.c, os2/sesmgr.c, DosQAppType in doscalls.c,
tests/os2/clibtest.c, build.sh (Liste der DLLs, CLIBTEST nur Platte).
Prüfen: \DEMO\CLIBTEST alle Zeilen wie auf main, gebundenes Programm
nativ und mit fehlender DLL (Box).
(126) erledigt 22.12.2026 (docs/VERSIONEN.md „OS/2-1.x-Schicht“) – OS/2-1.x-Schicht Stufe 4 (main c2636b06, 21.12.2026): os2/dosproc.c
(in DOSCALLS gelinkt, build.sh o2src/o2obj, tools/os2stubs.py mit
Komma-Liste), MOUCALLS ueber FAPI_MOUOPEN/READEVENT/SHOWPTR, os2dll.h
os2_pid/os2_tid, tests/os2/os2thr.c (nur Platte). Reine DLL-Seite, kein
Kernel. 5.x hat keine Threads: DosCreateThread meldet dort Fehler (im
Test erwartet), Rest wie main. Prüfen: \DEMO\OS2THR ausser den
Thread-Zeilen.
(127) erledigt 22.12.2026 (docs/VERSIONEN.md „OS/2-1.x-Schicht“) – main e90372f7: DOSCALLS DosSetFileInfo/DosSetPathInfo (Pfad je
Handle, Datum beim Schliessen), DosQFileInfo mit Datum. Nur os2/doscalls.c.
(128) erledigt 22.12.2026 (docs/VERSIONEN.md „OS/2-1.x-Schicht“) – main f3b79e9a: FAPI sanft an OS/2 angeglichen: Kernel FAPI_FHINFO
74h (kernel.c, nutzt kf_hmeta), EXEC_PID/EXEC_PIDRET in FAPI_EXECPGM,
task.bg = 2, FAPI_CWAIT 75h + cw_end in ipc7.c (Tabelle hinter den
Warteschlangen, ipc_seg), FAPI_OS2ERR in fapi_abi.h, apps/fapios2.h
(286-tauglich), OS2NTEST, DOSCALLS DosCWait/DosQ/SetFileInfo ohne
Pfadtabelle (ersetzt (127) weitgehend).
(129) erledigt 22.12.2026 – main 9f006623 + 60bf732a (21.12.2026): eine Fehlertabelle
FAPI -> DOS/OS/2 in include/fapi_err.h (FAPI_ERRCODE, FAPI_ERRCODE_ALT;
FAPI_OS2ERR in fapi_abi.h ist jetzt FAPI_ERRCODE(.., FERR_OS2)), benutzt
von os2/os2lib.c, kernel/dem.c (errmap) und gui/krnl.c (derr, Win16
INT 21h; neu: Sperrverletzung -> 5 statt 2). Reine Makros, 286-tauglich.
Doku docs/SUBSYSTEME-6X.md. Prüfen: OS2TEST/OS2NTEST, Box, RUNALL.
(130) GUI-Teil erledigt 22.12.2026 – main 5f7cc50b..030c7f09 (21.12.2026): native API 6.x N0–N4 –
include/natapi.h (NK_*/NKD_* = zweite Namen der FAPI-Nummern, Klassen
N/D/H/V, NK_E_*/NK_ERROR/NK_FAILED), fapi_err.h auf NK_E_*,
tools/nkcheck.py in build.sh; os2/, kernel/dem.c, redir.c (auf 5.x nur,
soweit vorhanden) und gui/*.c umbenannt (gui.h bindet natapi.h ein,
os2/nls.c FAPI_FAILED als Brücke für apps/country.h). Reine Namen,
286-tauglich; auf main bytegleich. Doku docs/NATIVE-API-6X.md.
(131) erledigt 22.12.2026 – main 49fc6c91 (21.12.2026): MOVE.EXE mit Platzhaltern in ein
Verzeichnis mit gleich langem Pfad (`MOVE C:\Z1\*.DAT C:\Z2`) meldete
„Datei nicht gefunden“ – `same(sdir, to)` statt Längenvergleich, gleiche
Zeile in apps/task_move.c. (e643e717, DIR/DEL in der Box, betrifft nur
ATDOSCM.SYS, nicht 5.x.)
(132) erledigt 22.12.2026 – main c301732d (21.12.2026): SETUP behält `DEVICE=MOUSE.SYS` immer
(`drv_on` C_MAUS -> 2, `hw_names` zeigt sie nur, wenn geladen) und
MOUSE.SYS nennt beim Fehlschlag die COM-Ports (`com_seen`). 286-tauglich.
(133) entfällt 22.12.2026 (5.x startet .COM nicht nativ, eine .COM vor der .EXE gäbe nur eine Meldung) – main 7b8be76c (22.12.2026): CMD sucht `.COM` vor `.EXE`, `.CMD`,
`.BAT` wie MS-DOS (`find_program` und Tab-Ergänzung in apps/task_cmd.c,
reines C); auf 5.x die Reihenfolge der Tabelle `ext` und die Folgen für
`.COM` (Box) prüfen. Der Rest (atdoscm/, dem.c, boxshell.asm) betrifft
nur 6.x.
(134) erledigt 22.12.2026 (eigene Ursache: Alias auf verschobenes Segment, `D_PIN`; `code_np` erhält SCRATCH) – main 54e0675e (22.12.2026): Fehler beim Auslagern mit mehreren
Programmen (docs/SPEICHER.md dort). Auf 5.x prüfen, ob dieselben Muster
bestehen: `sw_buf` in seg_out/seg_in (kernel.c), wenn der Treiber beim
Warten `klock` abgibt; load_image teilt den Code, bevor es für die Daten
schläft (Benutzer kann enden, `code_pin`), und hält SCRATCH über den
Schlaf. d5d865a1 (XMS/EMS mit Auslagerung) betrifft nur die Box auf 6.x.

(135) erledigt 22.12.2026 – PROGMAN merkt die normale Lage der Gruppen laufend (main 63a62808,
22.12.2026, vom Nutzer gemeldet): `grp_rect()` bei WM_SIZE/WM_MOVE,
Zustand 2 = vergrößert; vorher verlor eine Gruppe, die beim Sichern
Symbol war, ihre Größe. Nur apps/task_progman.c, mit (108). Prüfen:
Nebeneinander, Gruppe zum Symbol, Herunterfahren, PROGRAMM.INI.

(136) erledigt 22.12.2026 – Größenpfeil der Maus blieb in FX-Programmen stehen (main 35cde724,
22.12.2026, vom Nutzer gemeldet): Klassen der FX-Programme bekommen den
Pfeil (RegisterClass), Vorgabezeiger für sie über `cur_pending` statt
direkt in `cur_req`. Nur gui/user.c.

(137) erledigt 22.12.2026 – MCI-Alias und Gerätename je Programm wie unter Windows (main
6d71fc8, 6.6 c78b454, 22.12.2026, vom Nutzer gemeldet: zweite
Medienwiedergabe „Der Alias wird schon benutzt“): `m_open` prüft
doppelte Aliase nur im eigenen Task, `mciGetDeviceID` findet nur eigene
Geräte (gui/mci.c); MEDIA.EXE erklärt MCIERR_DEVICE_OPEN
(apps/task_media.c).

(138) erledigt 22.12.2026 – Oberfläche neben einem Video bedienbar (main 51cc1cd, 6.6 938c5f0,
22.12.2026, vom Nutzer gemeldet): `av_tick` dekodiert je Durchlauf ein
Bild und zeichnet beim Ziel bzw. alle 250 ms; `mm_pump_b(busy)` lässt
das Video neben laufenden Programmen höchstens alle 50 ms dran
(gui/avi.c, gui/mmsystem.c, gui/main.c, gui/gui.h).

(139) erledigt 22.12.2026 – Rückport des Zweigs `6.6` bis 938c5f0
(Wunsch des Nutzers, 22.12.2026: „alles Relevante von 6.6“): dazu ohne
eigene Nummer SETUP schreibt Startcode in einen leeren MBR
(6.6 12c3f25) und setzt die Zielpartition aktiv (6.6 c2f1dc6),
CONFIG.SYS-Kopf mit `@VERSION@` (tools/mkhw.py, 6.6 52dccd0). Nicht
übernommen: 9e40ad4 (SUBST/JOIN bei Bedarf, siehe (112) oben – 5.x
legt Pfade und Pipe-Tabelle anders ab), 80bab7f (Startstapel; 5.x hat
kein Stapelfenster; die Messung „818 der 1.024 Byte nie berührt“ galt der
nicht mehr benutzten unteren Kopie, wirklich waren 926 benutzt – `kstack`
hat seit 31.12.2026 2.048 Byte), 9546b70
(Auslagerung mit Boxen, siehe (134)), VNE2000 und alles zu ATDOSCM.
audio.c liegt dafür in KTEXT3 (KTEXT2 war um 4 Byte zu voll).
(140) erledigt 22.12.2026 – TASKMGR zieht den Platten-Cache von der
Speicherauslastung ab und zeigt ihn unter „Leistung“ in eigener Zeile
(main 5642190, 6.6 836b2e1; Wunsch des Nutzers, auch für 5.6).
(141) erledigt 22.12.2026 – TASKMGR „Leistung“: Säulen ragten ab etwa 80 % aus dem
Feld, die Karte flackerte (main af85780, 22.12.2026; `GuiScrollWindow`
in native.txt, `gdi_move` ohne 2D-Einheit bei 256 Farben, `eqs`; alles
286-Code). Der SYSINFO-Teil (Threads) betrifft 5.x nicht. `ScrollWindow`
steht in native.txt auf 5.x direkt hinter mciGetErrorString – GnSetHotKey/
GnExecDir (Programm-Manager 21.12.) beim Rückport dahinter anhängen.
(142) erledigt 25.12.2026 – Grafik-DDI 1.2 `DDI_SYNC` (main 8f4f4f74), GUI-Seite; W32.SYS/CIRRUS.SYS
können es nicht, für sie ändert sich nichts.
(143) erledigt 23.12.2026 – SYSINFO sucht das BIOS-ROM nur einmal ab
(main 0e3c9c88, auch 5.6).

(143) erledigt 25.12.2026 – Kinder versteckter Fenster machen darunter nichts
ungültig (main 5d2c9df3, `expose_kid`/`vis_all`).

(144) erledigt 23.12.2026 – SETUP löscht beim Aktualisieren die alten
.ICO-Dateien aus `\DOS` und `\DOS\GUI` (main 933d5eda, nur nach Name,
Größe und CRC-32 mitgelieferte), PROGMAN findet alte Verweise auch mit
Pfad. Nur 5.7, nicht 5.6 (eingefroren).

(145) erledigt 23.12.2026 – mehr als 48 Schriftschnitte (main 0e5d22fe):
neben Office fehlten die Core Fonts aus `\DOS\FONTS`. `gui/ttf.c`
`fc_room`: Tabelle wächst bis 240; auch auf 5.6 (Fehlerbehebung). QEMU.

(146) erledigt 23.12.2026 – Cache schreibt benachbarte Sektoren eines Blocks in einem Auftrag
(main f0bc899): `bc_wb` in kernel.c schickt hier ebenfalls jeden Sektor
einzeln, IDE und AHA154X melden `DRV_CNT_WMULTI` schon. Vor allem beim
Anlegen der Auslagerungsdatei spürbar. QEMU, 86Box SCAT.

(147) erledigt 23.12.2026 (als `MEM /D`) – PROCFS nach Linux (main fcbf5e3): nicht als Ganzes übernehmen –
18 KB Code, die auf 5.x immer im Speicher blieben (kein PTEXT-Verfahren),
frei waren _TEXT 3,0, KTEXT2 1,8, KTEXT3 19,3 KB (c00afa5).
Stattdessen (Entscheidung des Nutzers) `MEM /D`: Belegung unter 640 KB
mit Besitzer, fest/beweglich/abgebbar (`kernel/memmap.c`, KTEXT3,
`PROC_MEMMAP`/`PROC_MEMNAME`, nur 5.x). Ändern sich die Regeln in
`rv_pass` (rbox.c), dort nachziehen. `apps/task_mem.c` hat den Teil unter
`#ifdef PROC_MEMMAP`, auf main fällt er weg.

(148) erledigt 25.12.2026 – SDK/DDK-Schnittstellen (main 4a1df493, 93d9c3b6,
f9023afa): Packung in den Headern, `@INTERN`, OS/2-Namen in `fapi.h`,
`fapiver.h`, `DH_VERSION` 48, `tests/sdk/groessen.c` im Bau, eCos-Ausnahme.
`FAPI.LIB`, `mkfx.c`, `sdkcheck.py` bleiben auf main (Archiv gilt für beide).
(149) erledigt 23.12.2026 – Systemsteuerung Stufe 1 (main bd1ee2c4,
22d9cd64): `gui/desk.c` (Hintergrundbild, Muster, Bildschirmschoner,
SystemParametersInfo, `[ports]` für OpenComm), blinkende Schreibmarke,
`apps/ctl_win.c`, `SCHONER.SCR`, MouShowPtr `MOU_ACCEL`/`MOU_ISFG`.
`gui/` und `apps/` wie main, native.txt eigene Nummern. Nicht nötig:
`sa_phys` (3a1d7424, Direktzeichnen nach Alt+Esc) – 5.x hat kein
Paging, die Basis ist physisch. Win16-Testreihe wie vorher.
(150) Seriell-DDI 1.0 (main 8969ecee, 23.12.2026): `include/comddi.h`
(`DH_COMREG` 49), `kernel/comreg.c` (286-Code), Weichen in kernel.c
(`dev_name`, `dev_open`, `com_io`, `FAPI_COMCTL`, `devhlp_dispatch`),
MODE, CTTY, `gui/u16x.c` `NCOMM` 9, `DRV_VERSION` 0101h. `USBSER.SYS`
(386-Code) nur zusammen mit der USB-DDI; dort auch die schnellen Plätze
(`NFAST`) und das Rounding-Bit der Daueraufträge in OHCI.SYS mitnehmen.
(151) Mehrsprachige Programme (`SET LANG=EN`, main b2e5440d, c0191e67,
0cfc1517, f1220a93, d38a868a, 60ca92bb, 23.12.2026,
`docs/MEHRSPRACHIG.md` dort): `kernel/nls.c`
(16-Bit-Code, in `load_image` vor dem Verteilen des Abbilds),
`tools/nls.py`, `nls/en/*.po`, `mkfx.py`/`mkfx.c` `--lang`,
Ressource `FXR_LANG`, `FX_LOADMAX` (Symbole dürfen hinter 65.280 Byte
liegen), Sprachfrage in SETUP; GUI.EXE (`nls_ne` in neload.c), Kernel
(`nls_ktab` in cfgboot.c, `boot_lang` in preload.c), Treiber
(`nls.py drv`, `drv_*.po`). Braucht je Programm 10–20 % mehr
Diskettenplatz (main hat dafür Diskette 6). Ob 5.7 es bekommt, ist noch
nicht entschieden; Quelltext übernehmen geht auch ohne die .po-Dateien.
(152) erledigt 23.12.2026 – Systemsteuerung Stufe 2 (main 68c271eb und
der Nachtrag /HOST:): `apps/task_ctlsys.c` (System, Netzwerk),
`apps/ctl_cfg.c` (CONFIG.SYS zeilenweise), `apps/ctl_util.c`. Dieselbe
Quelle wie main; ohne CPU386 keine Sprachwahl, Grenzen der
Auslagerungsdatei 1024–8192 KB („Automatisch“ seit 28.12.2026 wie main:
`swap_auto` in blkmnt.c legt sie bis 8 MB RAM selbst an, `SWAPPATH=OFF`).
(153) erledigt 25.12.2026 – Zwischenablage und `GuiUnregisterClass` (main eb167bfc);
Nummern in `gui/native.txt` ab SystemParametersInfo wie auf main,
`ScrollWindow` steht wie in 5.6 davor. CLIPTEST/CLIPW16 nur im Plattenabbild.
(154) erledigt 23.12.2026 – Systemsteuerung Stufe 3 (main 4c54ee97,
29dac338 ODBC aus Office):
fremde `.CPL`-Module, `apps/ctl_cpl.c`, Win16-Helfer `gui/cplrun.c`,
Prüfmodul `gui/demo/cpltest.c`; Quelle wie main.
(155) erledigt 23.12.2026 (Programme bei vollem Speicher): Tabellen, die
ein FAPI-Aufruf bei Bedarf anlegt, über `kseg_tab` (shrseg.c, auf `main`
segpg.c) – schafft erst Platz, kann schlafen, also Namen und Plätze erst
danach suchen; `GQ_NOMEM`: abgewiesene FX-Programme enden mit Meldung statt
unsichtbar zu warten; GUI hält Kopf und Puffer zum Nachladen ihres Codes
vor (`gx_ts`, `gx_buf`; `np_res` nur mit CPU386). QEMU 3/4 MB, IPC-Tests.
(156) erledigt 23.12.2026 – Excel flüssiger (main 47716131): MSCDEX-Frage
ab C:, `pend_gen` in `gui/user.c`, `NDR` 24. Der Kernelteil dazu (main
a3ee48f6: `chain_run`, `TLDTLO`, `try_alloc`) ist hier sinngemäß schon da
(`fat_walk`, `ldt_lo`, `full_lo`); `sa_trim` gibt es nur auf main.
Dazu der Hänger bei wenig Speicher: `exports` liegt beim Lader
(`np_load`, main 5fbc7489), Prüfung in build.sh.
(157) erledigt – nichts zu tun, das Archiv aus `main` gilt für beide Linien.
(158) erledigt 25.12.2026 – FAPI-Referenz liegt auf main; `REFTEST` lief am
24.12. auf dem 286 (198).
(159) erledigt 25.12.2026 – lange Texte in gesammelten Aufrufen (`BATCHT`) und
Konstanten in `apps/atgui.h` (main 4a872c3a); die Referenz liegt auf main.
(160) erledigt 25.12.2026 – Setup-CD, `HPFS.IFS` früher vorladen (main 5fa36d95);
Platz hier 88 statt 104 KB (Bereich ab 80000h), `tools/precheck.py`.
(161) erledigt 25.12.2026 – `drv_drop` (main 9291bcfa) ohne IDC, `DH_POLL`,
`DH_COMREG`; wer die später bringt, räumt sie dort zwingend mit auf.
(162) erledigt 23.12.2026 (Fenstertabelle wächst, 64 bis 256 statt fest
96; Quelle wie main). Dabei zwei alte Fehler nur in 5.x behoben:
`SEG_REALLOC` auf 64 KB belegte nur 4 KB (16 Einheiten zu 256 Byte statt
4 KB) und überschrieb fremden Speicher; `code_drop` verwarf den Code eines
Programms, das noch nie gelaufen war – #TS im Kernel beim ersten
Taskwechsel (QEMU, 4 MB). Beide stecken auch in 5.6.
(163) erledigt 23.12.2026 – leere Hilfe im Office-Ratgeber (main
3407eacf, WINHELP führt Makros der Themen aus), auch auf `5.6`.
(164) erledigt 26.12.2026 (auch 5.7.1): Platz für dreistellige Versionen in `hdboot.asm` und
der Titelzeile (vio.c `TCOL`).
(165) erledigt 23.12.2026 (main 472a29a9, Programm-Manager verschwand
still): `ifs_notready` gilt nur unter der Kernelsperre, `gwait` in
`apps/atgui.c` endet nur noch, wenn eine Schlange wirklich weg ist, und
meldet den Fehler im GUI.LOG. Steckt auch in 5.6.
(166) erledigt 23.12.2026 (main bb7e7e4b, a476f1d5): SetWindowPos
versteckt ohne zu deaktivieren (Access 2.0), Mauszeiger im Speicher als
CURSORICONINFO (Office-Manager stürzte mit Ausnahme 0 ab); steckt auch in
5.6. Der LDT-Vorrat für DLLs (main d242042c) hier seit 24.12.2026 ebenso
(oberstes Achtel der ersten 512 Einträge). Geprüft: RUNALL in QEMU, 86Box SCAT-286.
(167) erledigt 23.12.2026 (nur 5.x und 5.6.1, nichts von main): mehr LDT-
Einträge je Task ab 3 MB – 5.6.1 1024 (NTASK 8), 5.x 816 (NTASK 10), denn
alle LDTs zusammen müssen in LDTD (64 KB) passen; mit 1024 startete 5.x auf
dem 286 nicht (#GP in `ldt_init`, QEMU zeigt es nicht). Dazu meldet INT 21h
5Ch Erfolg – damit laufen Word 6 und Excel 5 ab 8 MB (`docs/VERSIONEN.md`).
(168) erledigt 23.12.2026 (main e6acb1e0): SetFocus auf ein unsichtbares
Hauptfenster macht es aktiv – Word 6 nahm nach „Tips und Tricks“ keine
Tasten an; auch in 5.6.1.
(169) erledigt 23.12.2026 (main 6.7, OPTIMIERUNG B23): Word, PowerPoint und
Access schneller – ScrollWindow mit Ausschnitt (`win_scroll` mit `kids`,
Kinder wandern mit), ScrollDC ab 256 Farben, `tt_adv` merkt Breiten, `NRF`
16 (main 32), `np_c`/`pal_gen`, `pend_any` 2, Pause der Hauptschleife je
Sekunde, `rtc_user` (hier ein gemeinsamer Merker statt `TRTC` je Task);
build.sh prüft GUI-Codesegmente auf 64 KB; R_USER `USER.Scroll.Aus.*`.
(170) erledigt 23.12.2026 (main 1bd16fe2, 74484bc8, nur 5.7): CFDISK,
`apps/partlib.c` gemeinsam mit FDISK, `DRVL_RESCAN` (Partitionstabelle
ohne Neustart neu einlesen), `QFS_HIDDEN`. Hier ohne FAT32 und ext2
(`#ifdef CPU386`), CFDISK.EXE auf Diskette 2. `partlib.*` und
`task_cfdisk.c` sind auf beiden Zweigen gleich.
(171) erledigt 23.12.2026 (main 05bab735, d76a3a4d, OPTIMIERUNG B24, nur
5.7): Word-Start – `mono_row` (Farbe -> Schwarzweiß je Zeile), DSna in 256
Farben am Stück, `QFS_NOPROBE` für `GetDriveType` und INT 21h 4408h.
(172) erledigt 23.12.2026 (main 96e01e95, 701e5147): Klassentabelle
wächst (nur 5.7), `NMOD` 64, `MSEGS` 8, Palette nur im aktiven Programm
(auch 5.6.1). Dazu nur hier: `np_hold` hält LDT-Plätze zum Nachladen
frei, sonst endete die GUI bei voller LDT. Umbau der LDT
(wächst je Task bis 8.192 Einträge, `kf_ldt_grow`) erledigt 24.12.2026,
auch 5.6.1; dazu `seg_back` und `abs_drop` in neload.c, nur 5.x
(`docs/VERSIONEN.md`).
(173) Festplatten-Manager (main 9a493eba Kernel, 3d4f4653 Programm,
24.12.2026): `vol_swap` (fat.c), `vol_assign`/`vol_covers` (blkmnt.c),
`DRVL_ASSIGN`, `DRV_OPEN_TABLE`, `MOUNT=` mit `X:`/`-`; `apps/partplan.c`
(CFDISK umstellen), `task_diskman.c`, `i_diskman`, PROGMAN-Eintrag.
286-Code, FAT32/ext2/ext3 weglassen. Kein Auftrag für 5.7, erst fragen.
(174) GPT-Platten (main 09fbb49, 24.12.2026): `include/gpt.h`,
`kernel/gpt.c`, `apps/gptlib.c`, `boot/gptmbr.asm` (286-Code), dazu
partlib/partplan/CFDISK/FDISK/SETUP/FORMAT/CONVERT und `FSI_GPT`.
Kein Auftrag für 5.7, erst fragen.
(175) erledigt 24.12.2026 (auch 5.6.1, `docs/VERSIONEN.md` „Voller
Speicher“): `SEG_DISCARD` für Win16-Code (`ACC_DISC`), verkettete Plätze
der Auslagerungsdatei, `seg_slide`, `EXEC_REPLACE`, `FILES=` mindestens
64/120, `mdi_act` ohne Fokus im Hintergrund (auch `main`).
(176) erledigt 24.12.2026 (main 755be342, b669c76c; auch 5.6.1): Haken
systemweit (`hk[]` fern), WH_JOURNALPLAYBACK, InSendMessage/ReplyMessage,
`WinExec` wartet auf den Rundruf des neuen Programms (`s_bc`).
(177) erledigt 24.12.2026 (main f47c7378, auch 5.6.1): `blk_read_n` liest
nur bis zum ersten Sektor voraus, der schon im Cache steht, `bc_put`.
(178) Partitionen verlängern (main 5f593e50, 22440139, 274ac495, 73fdf98f,
24.12.2026): `UGROW.EXE` (`task_ugrow.c`, `ugrow_*.c`), `CONVERT /GROW`,
`grow_open` in modfs.c, DosWrite mit 0 Byte leert den Cache (`dasd_rw`),
`part_rescan` behält verlängerte Laufwerke; Bedienung in DISKMAN (173).
Kein Auftrag für 5.7, erst fragen.
(179) erledigt 24.12.2026 (main e791d61c, auch 5.6.1): Symbol über
WM_QUERYDRAGICON (`wic_draw`), Alt+Tab-Feld aus einer Bitmap (`cs_paint`).
(180) erledigt 24.12.2026 (5.7, 5.6.1, 6.6.1 und main zugleich):
Mauszeiger läuft, während ein Win16-Programm rechnet (`SEG_PTRHND` 16,
`MOU_PEEK` 8, `gdi_ptrpoll`); nur auf 5.x gibt der Handler auch ab.
(158) erledigt 24.12.2026 – Ländereinstellungen (main 2efad55e): EUR und
vierstelliges Jahr als Vorgabe, „Stellung“ mit dem eingetragenen Symbol,
€ mit AltGr+E (Bild auf D5h der eingebauten Schrift); Quelle wie main.
(181) erledigt 25.12.2026 – FM-Betrachter (main acd67472).
(182) erledigt 24.12.2026 (5.7 und main zugleich, nicht 5.6): Einträge
des Programm-Managers auf Dokumente (`shell_doc`, `GnCmdIcon`,
Zuordnung auch aus der Registrierung), Symbol für WINHELP.EXE.
(183) erledigt 24.12.2026 (5.7, 5.6.1, 6.6.1 und main zugleich): Listen
mit eigenem Zeichnen melden ODA_SELECT/ODA_FOCUS sofort, neue Einträge
erscheinen in sichtbaren Listen (`lb_odmove`, `lb_item` in gui/dlg.c).
(184) erledigt 24.12.2026 (5.7 und main zugleich; nur `alloc_run` und
`alloc_more` auch 5.6.1/6.6.1): Kopieren von CD und auf HPFS
(`docs/VERSIONEN.md` „Kopieren von CD“): `cd_ra` in blkmnt.c, `bc_wb`
bis 16 Sektoren, Vorauslesen über `DH_BLKREAD` BX Bits 8–15.
(185) erledigt 24.12.2026 (5.7 und main zugleich, nicht 5.6): dieselbe
Excel-Mappe ein zweites Mal öffnen wie unter Windows 3.1 – DDE an das
laufende Programm (`dde_doc`, `dde_exec`), Freigabe offener Dateien
(`f_reopen`, `sh_open` in stg.c), Besitzer eines Dialogs wird wieder
aktiv (`activate_next`); Prüfprogramm `gui/demo/r_shr.c`, Beschreibung
auf `main` in `docs/GUI-WIN16.md` „Freigabe“.
(186) erledigt 24.12.2026 (5.7 und 5.6.1): Registry auch ohne SHUTDOWN
gespeichert (`save_idle` in task_regsrv.c, Frist bei `NPIPE_CONNECT`);
`main` hat dafür den Thread, die Frist und das schnellere Schreiben fehlen
dort noch.
(187) Geräte-Manager `DEVMGR.EXE` (main b1895e5d, 24.12.2026, nur Anzeige,
`docs/WERKZEUGE.md` „DEVMGR“ auf `main`): für 5.7 nur vorgemerkt, noch kein
Auftrag. Vorher prüfen, ob `DosBusInfo`, `DosDrvInfo`/`DosDrvDdi` und
`HW.LST` hier gleich sind und der Platz auf den Disketten reicht; der Knopf
in `task_ctlsys.c` steht unter `#ifdef CPU386`.
(188) erledigt 25.12.2026 – Menü des Office-Managers (main f8882b99).
(189) erledigt 25.12.2026 – Symbol von Access in 16 Farben (main f33734a3); war
auf 5.x doch noch nicht gleich.
(190) erledigt 24.12.2026 (main f2067eb, 5.7, nicht 5.6): ExcludeClipRect
fasst Reste mit `rnorm` zusammen (Treppe im Startbild des Multimedia
Viewers von Office 4.3c), Messfall `GDI.Rgn.Winkel.*` in R_GDI.
(191) erledigt 24.12.2026 (main 3b2ab0ea, 5.7, nicht 5.6): Auswahllisten der
Excel-Symbolleiste und Klappmenüs schließen per Mausklick (`activate`,
`mouse_event`, `SetActiveWindow` in gui/user.c, `menu_track` in
gui/menu.c), Messfall `USER.Seq.Oben.*` in R_MSG.
(192) erledigt 25.12.2026 – Symboltabelle wächst (main eba4618, c8e915e).
(193) 24.12.2026 auf 5.x gebaut, GUI und HPFS.IFS auf `main` (c2da482e),
die Kernelteile bleiben 5.x: Office-Tempo
(Suchcache in fat.c, `SEG_TICKS`, GLYPHS.DAT, INI, `np_give`,
`kf_blk_copy`, mem.c, `fast8`, `blk_rows`, `clip_win`, `tt_memo`),
`docs/VERSIONEN.md` „Office-Tempo auf dem 286“.
(194) SCSI- und IDE-Treiber (main b98674de bis 5f504ef9, 24.12.2026):
`AIC6360.SYS` (286-Code), `AM53C974.SYS`, `drivers/scsilib.h`, AIC-789x in
AIC7XXX.SYS, `IDE.SYS` mit Kanaltabelle (3./4. Kanal ISA, PCI-Karten).
Der größere Vorladebereich (`PRE_HI`) und die Speicherkarte (`mem_cap`)
betreffen nur `main`. Kein Auftrag für 5.7, erst fragen.
(195) Audio-CD als WAV-Dateien (main 7d6c8700, 24.12.2026):
`cdda_*` in ISO9660.IFS, `DH_CDDA`/`cd_dda` (cdra.c), `CDA_READ` in
`drivers/cdaudio.h` und allen CD-Treibern, `cd_toc`, `dem_cd_size`;
286-Code. Warten im `cd_dda` über `kf_ufs_block` (Kernelsperre abgeben).
Kein Auftrag für 5.7, erst fragen.
(196) erledigt 24.12.2026 (5.7, nicht 5.6): englische Dateinamen
(DRUCKMAN -> PRINTMAN, KLANGREC -> SOUNDREC, CDSPIEL -> CDPLAYER, SCHONER ->
ATSAVER, Klänge, Demos; auch die Quellen `apps/task_*.c`), `docs/VERSIONEN.md`.
Ältere Einträge hier nennen noch die alten Namen.
Dazu PROGRAMM.INI -> ATPROG.INI, DATEIEN.INI -> ATFILE.INI (`windir` in
gui/ini.c benennt alte Dateien um).
(197) erledigt 25.12.2026 – Ellipse/RoundRect mit breitem Stift (main f1ca5f86).
(198) SDK auf dem 286 geprüft (24.12.2026, `docs/SDK-DDK.md` auf `main`):
Programme und Vorlagen aus dem Archiv von `main` laufen auf 5.7. Dabei
`PROC_KILL` repariert (`docs/VERSIONEN.md` „Programme beenden ging nicht“),
in 5.6.2 übernommen (Release `v5.6.2`). Beim Rückport
von (157)/(158) `REFTEST` mitnehmen, es kennt 5.x (ohne Threads).
(199) erledigt 25.12.2026 – Arc, Chord, Pie, schräge Linien (main 1593c177).
(200) erledigt 25.12.2026 – Office-Reste (main b08435e1, 412e7452, 3ec9d454,
f5c6c74c).
(201) erledigt 25.12.2026 – gestrichelte Kanten (main fc874224).
(202) erledigt 25.12.2026 – SETUP von CD startet selbst neu (main 0d9c15a6).
(203) erledigt 25.12.2026 – „Standardgruppen wiederherstellen“ (main d4c21e46),
ohne DISKMAN.
(204) erledigt 25.12.2026 – Info-Fenster (main 840a6c53).
(205) erledigt 25.12.2026 – Ausführen mit Durchsuchen (main d4792633).
(206) erledigt 25.12.2026 – zweizeilige Symboltitel, eigene Symbole (main
e3b0dbc1, 9c55fc3).
(207) erledigt 25.12.2026 – Gruppe „Verwaltung“ (main 47489447) mit Task-Manager
und Systeminfo; Festplatten- und Geräte-Manager gibt es hier nicht (173, 187).
(208) erledigt 25.12.2026 – Wiederherstellen-Knopf vergrößerter MDI-Fenster
(main 08a92344).
(209) erledigt 25.12.2026 – SETUP: PCI-Klassen mit sechs Ziffern (Teil von
main 8f1150ee); USB, 24 Treiberplätze und geteilte IRQs gehören nur zu 6.7.
(210) erledigt 25.12.2026 – CHKDSK im Betrieb ohne „nicht sauber abgemeldet“,
Setup-Medium ohne RUN-Fehlzeile (main 207f4eff).
(211) erledigt 25.12.2026 – Excel-Tabelle in Word: OLE-Querrufe erst aus der
Nachrichtenschleife, `LocalLock` prüft die Segmentgrenze (hier gefunden, auf
main übernommen).
(212) erledigt 25.12.2026 – `# @FEST` in gui/native.txt: tools/mknative.py
bricht ab, wenn sich freigegebene Funktionsnummern ändern (main 5e52ec23);
die Nummern sind in 5.x und 6.x gleich.
(213) erledigt 25.12.2026 – Systemsteuerung „Netzwerk“ zeigt IPv6-Adressen
und IPv6-Gateway, Dialog enger für 640x480.
(214) erledigt 25.12.2026 – SETUP von Diskette 1 fragt: Disketten oder
Setup-CD (`ask_medium`, für AHA-154x und BIOS ohne Start von CD).
(215) erledigt 25.12.2026 – Absturz beim Öffnen eines Menüs mit 256 Farben
(`gdi_save` immer über `SR8`), Hänger nach dem Absturz (`menu_task_end`),
Neuzeichnen vor der Fehlermeldung (hier gefunden, auf main übernommen).
(215a) nur 5.x, 25.12.2026 – `win_flags()` meldet auf dem 286 den
Standard-Modus (0013h/0413h), ab 386 den erweiterten wie `main`.
(216) erledigt 25.12.2026 – MSCDEX-Abfrage mit nahem Puffer, FindFirst mit
DTA 0:0 (`dta_ptr` in gui/krnl.c), hier gefunden, auf main übernommen.
(217) erledigt 25.12.2026 – SHARE.EXE (Platzhalter, `\DOS`).
(218) erledigt 25.12.2026 – Win16-Schicht als `WIN16.DLL` (main 1c2131c8),
Unterschiede zu main in `docs/VERSIONEN.md` „5.8“. Die SYS-Korrektur
(`own_ne`, main 6066677a) betrifft 5.x nicht, SYS überspringt hier keine
NE-Dateien.

(219) erledigt (25.12.2026, 5.8) – Systemsteuerung nach NT 3.51 (main
41cc0113, a7ff62df, b5673b3a, dort `docs/GUI-NATIV.md` „Ausbau 6.8“):
Domäne, `CTLDESK.EXE` (Desktop, Schriftarten, Cursor), vier Schoner mit
Kennwort, Konsole (`VW_LINES`), Dienste. Weicht ab: kein „Geräte“ (kein
DEVMGR), kein NetBIOS-Dienst und Gastagent; `proc_prot` erkennt Dienste an
der Eingabe NUL (`nocon_std`), `task.nocon` gibt es hier nicht.
(220) erledigt 25.12.2026 – `LoadLibrary` sieht bei OLE-Modulen neu nach,
Handles eingebauter Module bleiben gültig (`exp_ord`), hier gefunden, auf main
übernommen.
(221) erledigt (25.12.2026, 5.8) – Diagnose `SYSINFO.EXE` mit zehn Seiten
(main 9afd1987, dort `docs/GUI-NATIV.md` „Diagnose“); gleiche Quelle, ohne
`DRVL_DDI` gilt die Treiberliste `dt[]` – neue Treiber dort eintragen.
(222) erledigt (25.12.2026, 5.8) – lange Namen in den Dateidialogen (main
`docs/GUI-WIN16.md` „Lange Dateinamen in den Dateidialogen“): `commdlg.c`,
`f_lnote` in krnl.c, `FIND_LNAME`/`CURDIR_LNAME`, `GFD_SHORTNAME`.
(223) erledigt 25.12.2026 – Höhentabelle der Schriften am Stück gelesen
(`hoehen`, `ras_row` in gui/ttf.c), Word-Start wieder wie vorher; hier
gefunden, auf main übernommen.
(224) erledigt 29.12.2026 (mit 323) – Office auf dem 486 (main bcc779c, dort
`docs/OPTIMIERUNG.md` B26): `tt_memo` mit Maßstab und Drucker (`dc_fkey`),
`hi_row` für High Color, `rect_and` in acq.c, Griff `hdl` im DC, leere
Bytes in `bits_draw`; 286-Weg steht im `#else`, mit `-2` ohne `CPU386`
übersetzt; hier steht `rect_and` in gui/misc.c. Nicht auf 5.7/5.8 (eingefroren).
(225) offen – Programm-Manager ohne sichtbaren Aufbau (main d74e1ee8, dort
`docs/GUI-NATIV.md` „Symbole direkt auf die Karte“): Breitentabelle und
gebündeltes Zeichnen in `apps/task_progman.c` passen unverändert;
`icon_card` in gui/gdi.c braucht `DDI_LIST` und bleibt auf main. Nur
für 5.8, nicht 5.7, auf dem 286 nicht gemessen. `mdi_arrange`
(verkleinerte Fenster bleiben Symbole, main 6b54dca5 und Folgecommit)
ist hier und auf 5.7 erledigt.
(226) erledigt 25.12.2026 (main zugleich, auch 5.7) – Löschen in einer
Suchschleife (INT 21h 41h oder `OpenFile` mit OF_DELETE nach 4Eh/4Fh) ließ
jede zweite Datei liegen: `del_gen` in gui/krnl.c. 5.6 und 6.6 haben den
Fehler auch (nur am Quelltext geprüft), dort Kandidat für 5.6.3/6.6.3.
(227) erledigt 25.12.2026 (main c5b6dba3, auch 5.7 und 6.7) – Lücken in
USER, gefunden mit Win32s: `WM_DELETEITEM` für selbst gezeichnete Listen,
neue Lage in `WM_WINDOWPOSCHANGING`, `InsertMenu` nach Kennung in
Untermenüs, Tabulatoren in statischen Texten, `GetWindowPlacement` bei
versteckten Fenstern. Win32s selbst bleibt auf `main`.
(228) erledigt 25.12.2026 (5.7 und 5.8) – fertige 600-MB-Platte als dynamische
VHD (`atdos-hd600.vhd`, Release `atdos-vhd.zip`, `tools/mkvhd.py` von main).
(229) erledigt 29.12.2026 (mit 323) – Word-Start mit vielen Schriften (main 4a4ea7b0, dort
`docs/OPTIMIERUNG.md` B27): Maße in `struct face`/`FONTS.LST` (`ATFL2`),
`tt_nurmass` für `EnumFonts`, `tt_adv` ab 32 Punkten ohne Bild, vier
Dateipuffer (4 KB fern), `ATDOS_TTSUM` in build.sh.
(230) erledigt 26.12.2026 (auch 5.7.1, in `ne_cmos`; offen nur die neuen Fälle in
`r_krnl.c`) – CLI/STI in Win16-Programmen gibt #GP und beendet das Programm
(main 8f75e908: wirkungslos wie unter Windows 3.1, dort `gui/w16gp.c`; hier
gehört es neben `ne_cmos` in `kernel/neload.c`), dazu die neuen Fälle
`KERNEL.Bios40`/`KERNEL.Cmos` in `gui/demo/r_krnl.c` mit Sollwerten aus
Windows 3.11. Im Quelltext gelesen, auf dem 286 nicht nachgestellt.
(231) erledigt 25.12.2026 (main c8a53870, auch 5.7 und 6.7) – Fokus beim
Zerstören von Kind-Dialogen wie Windows 3.1 (`dw_focus`, `dlg_kidact`;
Access-Setup nahm nach „Setup fortsetzen“ keine Tasten an), dazu der
Rückgabewert von Hooks der Standarddialoge (Pinsel bei WM_CTLCOLOR).
(232) erledigt 25.12.2026 (nur 5.x, auch 5.7) – `ExitWindowsExec` mit einem
DOS-Programm über `RBOX /C Befehl` (INT E0h 1Ch, `docs/KOMPATBOX.md`).
(233) erledigt 27.12.2026 (5.8) – Win16: `_lread`/`_lwrite` lassen den Offset des Puffers in DX
stehen (Linker in Borland C++ 3.1), `CS_CLASSDC` ist ein DC je Klasse
(`dc_own`, `cc_of`, `dc_cls_drop`); main b2541355, reiner GUI-Code, passt
unverändert für den 286. Nicht übernehmen: INT 21h aus dem Protected Mode
(main e46f69cd, kernel/dosx.c) – 5.x hat keine DPMI-Box.
(234) erledigt 27.12.2026 (5.8) – Win16 (main 738716a2): Modul-Handles ab 33 (`HM1`, `IS_HMOD`;
Borland Resource Workshop), `GWL_WNDPROC` eigener Programme als aufrufbare
Adresse (`proc_out`/`proc_in`; WinSight), `LocalCompact` ohne die nächste
Grifftabelle, Register im GUI.LOG. 286-Code.
(235) erledigt 27.12.2026 (5.8) – Win16 (main 02e7ef07, StarOffice 4.0/WordPerfect 6.0,
`docs/GUI-WIN16.md` dort): Dialoge und DDEML-Fenster nur in ihrer Task
(`own_only`), ExitWindows/Enum* von vorn nach hinten samt Enkeln,
WM_NCACTIVATE mit lParam, `own_sel`, sättigender Beschnitt (`dev_rect`),
WNetGetUser mit zwei Argumenten, MDI-Kinder maximiert, ANSI_VAR_FONT,
OpenJob/SpoolFile; alles 286-Code, neue Testfälle mitnehmen.
(236) offen – `ISO9660.IFS` (main 473a87fb): Lesemarken für READDIR und
gemerktes Verzeichnis, DIR auf CDs nicht mehr quadratisch; nur
`ifs/iso9660.c`, reines C, passt für den 286 (braucht ~3,5 KB mehr Daten
im Modul). DEM und `vscroll` (dort auch 241b2f9c) gibt es auf 5.x nicht.
(237) erledigt 27.12.2026 (5.8) – Win16 (main 79102801, Setup und Oberfläche von Borland C++
4.52): Namenstabelle mit Typnamen, `h_mine`/`f_shut`/`f_own` (Programme
schließen nur eigene Handles), leere Segmente mit Dateistelle (w16ldr.c und
neload.c), Modul-Handle als hInstance (`ds_fb`), `TranslateMessage` mehrfach
je Taste, MDICLIENT füllt bei `WM_ERASEBKGND`, INT 21h 33h; alles 286-Code.
(238) erledigt 27.12.2026 (5.8) – IDE.SYS (main 0e21279c): ohne Laufwerk „IDE-Controller
vorhanden, aber kein Laufwerk angeschlossen“ statt der Busmaster-Zeile
(286-Code); DEVMGR und USBD.SYS (`UQ_LIST`) desselben Commits nur, falls
beide nach 5.x kommen.
(238) erledigt 25.12.2026 (main 31a958d6, auch 5.7 und 6.7) – `PeekMessage`
mit `PM_NOREMOVE` verbrauchte fällige Zeitgeber, `WM_TIMER` mit
Fensterfilter; `BeginPaint` mit logischem `rcPaint` bei `CS_OWNDC`/
`CS_CLASSDC`; `waveOutWrite` über 64 KB (`wo_pump`).
(239) erledigt 25.12.2026 (main daa0bba3, auch 5.7 und 6.7) – Speicher nach
dem Ende eines Win16-Programms: Modulkreise (`w16_gc`), Besitzer je Block
(`own_set`/`own_free`), Bitmaps; `docs/GUI-WIN16.md` dort. 86Box auf dem 286:
nach drei Word-Läufen 19 statt 61 % von 16 MB belegt, Startzeit gleich.
(240) teils erledigt 27.12.2026 (5.8) – Win16 (main 33f6a395 Kernel, 07d097ad GUI): eingebauter
Debugger von Borland C++ 4.52 (`InterruptRegister`, `TaskSwitch`,
`NFY_LOADSEG`, `DirectedYield`, Ausnahme 1 aus Ring 3) und `PALETTEINDEX`
ohne eigene Palette (`rpd`, `def_pal`); 286-tauglich, bis auf start.asm
`.k0` (32-Bit-Rahmen, hier 16 Bit).
Auf 5.x ist `PALETTEINDEX` ohne eigene Palette; der Debugger bleibt
offen (neue Funktion).
(241) erledigt 25.12.2026 (auch 5.7) – Betatest der 6.7 (main 1700ffe0 GUI, 54cfbde6 CMD und Reversi):
Alt+Tab, Task-Manager und Strg+Umschalt+Esc zu Programmen mit Meldung
(`pop_up`), zu Symbolen (`icon_open`) und zu minimiertem Vollbild (`RMAX`),
`SetFocus` lehnt gesperrte Fenster ab (`foc_off`), 20 Programme (`NWT`,
`NQUE` 24, hier nicht: `NTASK` 14), 32 Zeitgeber (`NTIM`), `VW_FOCUS` 7FFFh, `START` ohne leere
Sitzung; 286-tauglich, `docs/GUI-NATIV.md` „Alt+Tab“ dort. Die CR2-Korrektur
(main d9be4bd9) betrifft nur den 386.
(242) erledigt 25.12.2026 (main c3b21014, nur der Win16-Teil, auch 5.7 und
6.7) – Word 6 speicherte kein Dokument mit eingebettetem Objekt (stg.c
`df_shut`), `OleCreateFromFile`, `WS_CLIPSIBLINGS`, aktives MDI-Kind beim
Zerstören, `ExtTextOut` mit verkehrtem Rechteck (dazu `dev_rect` aus
02e7ef07), Querrufe halten den Stellvertreter; `docs/GUI-WIN16.md` auf main
„Einbetten und überdeckte Kinder“.
(243) erledigt 28.12.2026 (5.8) – `CFGEDIT.EXE` (main 5b8fb7ab): CONFIG.SYS im eigenen Fenster
bearbeiten, dazu Knopf in CTLSYS „System“ und Eintrag in der Gruppe
„Verwaltung“ (task_progman.c, ddeprog.c); reiner C-Code, 286-tauglich.
Schlüsselwörter in `is_rem()` und Diskette hier prüfen; nicht für 5.7.
(244) erledigt 26.12.2026 (main 892133c8, nur `gui/wsock.c` ohne den
Win32-Teil, auch 5.7 und 6.7) – `WSAAsyncGet…ByName` kopierte nach Erfolg von
einem Nullzeiger (Schutzverletzung), eigener Rechnername löst auf, Fehler
von `listen`/`recv`/`send` und `getsockname` wie Windows;
`docs/GUI-WIN16.md` auf main „WINSOCK, gefunden mit WSOCK32“.
(245) erledigt 26.12.2026 (main 14a5fa9e, nur `ctrlc_key` in
`kernel/k2misc.c`, auch 5.7 und 6.7) – Strg+C kam in der Oberfläche nicht an,
wenn kein eigenes Programm lief (`GUI PROG.EXE` ohne Programm-Manager).
RICHED32 aus demselben Commit gehört zu Win32s, nicht für 5.x.
(246) offen – 127.0.0.1, eigene Adresse und `localhost` (main 3a7d91f6:
`net/`, `apps/net.h`) und HOSTS für WINSOCK (main 9f821dfb,
`gui/wsock.c`); reiner C-Code, 286-tauglich, Kernel unberührt. Neue
Funktion, also nicht für 5.7. `docs/NETZWERK.md` auf main „Schleife“. Der
dritte Commit (b2cfa411) ist Win32s, nicht für 5.x.
(247) offen – Plattencontroller (main 9a9c1543, 77b2658e, 96ba18c7,
26.12.2026): `WD33C93.SYS` (Maynard, ISA, nur 286-Befehle) und
`/CMD640` in `IDE.SYS` gehen auf dem 286; NCR5380 mit Speicherfenster
nur mit `DH_PHYSMAP`. EISA- und PCI-Treiber nicht übernehmen.
(248) erledigt 27.12.2026 (5.8) – Dateidialog (main 46fcb877, 26.12.2026): `gui/commdlg.c`
kann Mehrfachauswahl (`OFN_ALLOWMULTISELECT` fehlte ganz) und setzt
`nFilterIndex` 0 nach OK auf 1; `gui/krnl.c` INT 21h 56h mit Zielpfad
über 127 Zeichen. Win32s-Teile (`fd_set32`, `OFN_EXPLORER`) weglassen.
Der Kernelteil (295164d0, lange Namen bei knappem Speicher) entfällt:
5.x hat einen festen Zwischenspeicher.
(249) offen – FAPI-Hinweis statt „This is an OS/2 executable“ in GUI.EXE,
WIN16.DLL und den OS/2-DLLs (main 7c856032, 26.12.2026):
`tools/nestub.asm` und `option stub=$B/nestub.exe` an den
`wlink`-Aufrufen in build.sh; auf dem 286 unbedenklich.
(250) offen – Druck-Taste (main 1b1a84eb Kernel, 328ef74a GUI,
26.12.2026): `prt_key`/`vio_prt_key`, `KEY_PRTSC`/`KEY_ALTPRTSC`,
`sys_key`/`clip_screen` in `gui/clipbd.c`, WM_KEYUP in CONHOST. In
328ef74a stecken auch zwei Fehler, die 5.x ebenso hat: `GetDIBits` über
64 KB und `_lwrite` hinter dem Dateiende; diese beiden sind erledigt
(26.12.2026, auch 5.7.1). Alles 286-Code.
(251) erledigt 28.12.2026 (5.8) – Zubehör (main c0d664e2, 8dcbfc18, 26.12.2026): Paintbrush neu
(`osfree/pbrush`, `osfree/w16math.asm` mit `__I4D`/`__U4D`), Notizen mit
Drucken und Uhrzeit/Datum, Rechner mit wissenschaftlicher Ansicht; reiner
C-Code, 286-tauglich.
(252) erledigt 26.12.2026 (auch 5.7.1) – Steuerelemente (main 125d0ffa, 26.12.2026): `gui/edit.c`
`EM_SETRECT` begrenzt den Text (vorher ohne Wirkung), WM_PAINT mit DC in
`wParam` (`ctl_bp`/`ctl_ep` in `gui/dlg.c`), `CB_SETCURSEL` markiert bei
Fokus (`gui/combo.c`), Leerzeichen am Ende brechen Textfelder nicht um; die
Teile hinter `is_w32` weglassen. Dazu aus main 5a72b12b nur `gx_polypoly`
in `gui/gdi.c`: Haken je DC statt für alle.
(253) offen, der Umzug in `task_end` erledigt (26.12.2026, auch 5.7.1) – Windows-Programme aus CMD (main 8d670305 Kernel, 4e01340f GUI
und CMD, 26.12.2026): `VW_FRONT`, Umzug losgelöster Programme in
`task_end` (die leere Sitzung nach `START GUI` dürfte es hier auch geben),
`GQ_EXEC`/`struct gnexec`, `ex_run` in `gui/gsrv.c`, `gui_kind`/`run_win`
in `apps/task_cmd.c`; 286-tauglich, den PE-Zweig in `gui_kind` weglassen.
(254) offen – Nadeldrucker und Druck-DDI 1.1 (main ad652985, 26.12.2026):
`pdr/dotmatrx.c` (286-Code, `DOTMATRX.PDR`), `include/pdi.h`, `gui/pdi.c`,
`gui/pdev.h`, `gui/print.c`, `gdi_rowcmy` in `gui/gdi.c`, `gui/ini.c`,
CONTROL und PRINTMAN (NPRN 7), `tools/nadelbild.py`; Dateiliste und Regeln
in `docs/DDI.md` auf `main`.
(255) offen – ältere Soundkarten (main 0dce32cc, 26.12.2026):
`drivers/audlib.h`, `wss.c`, `pas16.c`, `ess.c`, `gus.c`, `sb16.c` darauf
umgestellt; alles 286-tauglich (keine 32-Bit-Division, INSW/OUTSW nicht
nötig), in QEMU/86Box hier noch zu prüfen. Kernel: `DH_AUDREG` mit BX = 1;
SETUP `snd_free`/`snd_back`; treiber.def (vor SB16.SYS), nls,
SYSINFO-Tabelle `dt[]` (Zeilen stehen auf `main` schon im `#else`),
Diskettenplatz ~35 KB.
(256) erledigt 26.12.2026 (auch 5.7.1) – Fenster, Menüs, Listen (main 7c9d3f26, 26.12.2026): `q_purge`
(Nachrichten zerstörter Fenster verfallen, WM_QUIT gilt), `SetProp` mit
Ketten je Fenster und 1278 Plätzen, Klick auf gesperrtes Fenster, `cdib`
liest nur die Maße (#GP auf echter Hardware), `WM_MDIDESTROY`,
`SetKeyboardState`, `LB_DIR`/`LB_ADDFILE` (`dir_fill` in `gui/cpl.c`),
`WM_MENUSELECT`/`WM_ENTERIDLE` in `gui/menu.c` (baut auf `menu_abort`, main
3247bbd0, auf), `DWL_MSGRESULT`. 286-tauglich; `docs/GUI-WIN16.md` „Fenster,
Menüs und Listen“. Nicht mitnehmen: Win32-Abschnitte in `gui/gdi.c` (ds_*).
(257) erledigt 26.12.2026 (auch 5.7.1) – Textfelder geben den falschen DC frei (main
2dbe8892, 26.12.2026): `paint` in `gui/edit.c` hält BeginPaint-Struktur und
Farben statisch, nach etwa zehn offenen Notizen sind alle 64 DCs vergeben
und die Oberfläche scheint zu stehen; auf den Stapel legen (Menüs ebenso).
(258) erledigt 28.12.2026 (5.8) ohne `WH_JOURNALRECORD` und OLE-Reste, `menu_abort` erledigt (26.12.2026, auch 5.7.1) – Aufzeichnen/Abspielen, Makrorecorder, OLE-Reste (main 9b56cb76,
b4213227, 3247bbd0, 260b6f7e, 26.12.2026): `gui/journal.c`, `KEY_BREAK`,
`GuiJournal*`, `menu_abort`, 64 Tastenkürzel, `apps/guijrn.c`,
`apps/task_recorder.c`; `gui/olemon.c`, `olerpc.c`, `oledh.c` (IEnumMoniker,
IParseDisplayName, statische Objekte). 286-tauglich.
(259) erledigt 28.12.2026 (5.8) – Objekt-Manager (main c88525f1, 26.12.2026): `gui/packager/`
(`osf_app`, `own_ne` in SYS), `gui/oleicon.c`, `pk_seed` in `gui/reg.c`,
`has_server`/`ole_pic_from` in `gui/oledh.c`, `oleclip.c`. 286-tauglich.
(260) offen, erledigt sind 8d6152d5, 8d332a8f und 6cbfcbe9 (`kernel/comirq.c`
in KTEXT3, 26.12.2026, auch 5.7.1) – Zubehör und Empfangspuffer (main 060f343b, 8d6152d5,
8d332a8f, 6cbfcbe9, 6bd21d27, 0c66f127, cd284efd, 26.12.2026): CHARMAP,
CLIPBRD, SOL, TERMINAL, CALENDAR, WRITE (`apps/task_*.c`, `GuiFontList`,
Bitmaps und CF_DIB für eigene Programme), Umlaute als Zugriffstasten,
Puffer für COM1–COM4 `kernel/comirq.c` (Kernel, eigener Commit). Die
Programme sind 286-tauglich, brauchen aber eine weitere Setup-Diskette
(auf `main` Diskette 7).
(261) offen, die Uhr erledigt 27.12.2026 (5.8) – MIDI und Video (main ab48a442 Kernel/Treiber, 7115d74c,
52ac9d3e, 0133e330, 26.12.2026): Ton-DDI 1.1 mit MIDI-Eingang, `midiIn*`,
Uhr hinter `timeGetTime` mit 32 Bit (Fehlerbehebung, auch einzeln),
MIDI-Mapper (`gui/midimap.c`, `CTLMIDI.EXE`; ohne CPU386 andere
Symbolnummer in CONTROL), Dekoder `gui/vdec.c`, IC*, `gui/idrv.c`,
MCIWnd. Alles 286-Code; auf `5.x` ohne WIN16.DLL in GUI.EXE einhängen und
DGROUP vergleichen (`docs/MULTIMEDIA.md` Stufe 5–7 auf `main`).
Auf 5.x ist nur `timeGetTime` mit 32 Bit.
(262) erledigt 28.12.2026 (5.8, nur deutsch: `hlp/de`, `tools/mkhlp.py`; bei neuen Tasten/Menüs nachziehen), WINHELP 27.12.2026 – Hilfe zu den eigenen Programmen (main 0fbc642f, 26.12.2026):
`hlp/`, `tools/mkhlp.py`, `include/athelp.h`, `apps/guihelp.c` (Haken in
atgui.c), `AtHelp()` in `osfree/w16libc.c`, `WinHelp` hinten in
`gui/native.txt`; alles 286-tauglich, Themen und `HELPAPPS` auf die
Programme von 5.x kürzen. Einzeln lohnt aus `apps/task_winhelp.c`:
`lay_bar()` nach dem Öffnen (`<<`/`>>` lagen übereinander), Fokus nach
einem Knopf zurück auf den Text, Buchstabe drückt den Knopf.
Auf 5.x sind nur die Korrekturen an WINHELP selbst (Knopfleiste, Fokus,
Tasten); eigene Hilfetexte fehlen.
(263) Fehler erledigt 27.12.2026 (5.8) – fremde Videoprogramme (26.12.2026, `docs/MULTIMEDIA.md` auf
`main`): a71fd83e (`HI_NONE`, Texte ab 255 Zeichen), 3c9468b8
(`FreeResource` verzögert, `GetModuleHandle("TIMER")`; der Port-Teil steht
in `gui/w16gp.c`, das es hier nicht gibt), 279d266d (mehrere Filme; hier
ohne Threads, `aud_sel` anpassen), a7f66923, ebc9c27b, d0734286 (nach 261).
Alles 286-tauglich.
Offen bleibt als neue Funktion: mehrere Filme zugleich.
(264) offen – Klangbank der AWE32/64 im Fenster (main c7c4b634, 26.12.2026,
`docs/MULTIMEDIA.md` „Stufe 8“ auf `main`): `CTLAWE.EXE`, Kern von AWELOAD
in `apps/awebank.c`, `AWE_STATUS`/`AWE_NAME` in `drivers/awe.h`, Knopf in
CONTROL „Klang“; das Hilfethema erst mit (262). 286-tauglich gedacht, mit
`-2` nicht gebaut.
(265) nichts zu tun – echter Prozessorname im Info-Fenster und in MSD
(main 0783c6d4, 26.12.2026): `include/cpuname.h` braucht 32-Bit-Register
(CPUID), alles hinter `#ifdef CPU386`; die Quellen lassen sich unverändert
übernehmen, hier bleibt „286“ bzw. „386 oder neuer“.
(266) erledigt 28.12.2026 (5.8) – Mausrad und rechte Maustaste (main eaf30099 Kernel, Treiber,
Textprogramme; 94e04c77 Oberfläche, 26.12.2026): `DH_MOUEVENT2` (52), Feld
`wheel` in `fapi_mouevent`, MOUSE.SYS (PS/2, seriell „MZ“), USBHID.SYS und
VMOUSE.SYS nur, wo es sie auf 5.x gibt; `gui/wheel.c` und Kontextmenüs der
eigenen Programme. 286-tauglicher Code; Codesegment von gui/user.c ist voll,
daher liegen dort Teile in acq_TEXT.
(267) erledigt 27.12.2026 (nur 5.8) – Dateidialoge mit Ordnerbaum und
Symbolen wie Windows 3.1 (main, dort `docs/GUI-WIN16.md` „Ordnerbaum und
Symbole“).
(268) offen – Funde aus dem Betatest der 6.8 (main b1776ab3, 27.12.2026,
dort `docs/VERSIONEN.md` „Betatest der 6.8“): Kalender, Terminal,
Makrorecorder, MCIWnd, Klangbank und das Mausrad kommen mit ihren eigenen
Rückports (gleich den Stand von `main` nehmen); schon jetzt betroffen ist
nur „&Info...“ im Hilfe-Menü, falls dort auch „&Inhalt“ steht.
(269) offen (Druck-Taste erledigt 28.12.2026), Gruppenrahmen und Farben der Steuerelemente erledigt 27.12.2026 (5.8) – PIF-Editor und PIF-Dateien (main 3d308f72 Kernel/BOXSHELL,
1039603e GUI, a7c82374 Programme, 27.12.2026, dort `docs/DOSBOX.md`
„PIF-Dateien und PIFEDIT“): 1039603e (Titel von Gruppenrahmen) lässt sich
einzeln übernehmen. PIFEDIT/`pif.c` sind 286-tauglich gedacht, mit `-2`
nicht gebaut; `BOXINI=` und INT E0h AH = 32h brauchen den Box-Start von
5.x, EMS/XMS/DPMI wirken dort nur, soweit die Box sie kennt.
Dazu 5beee188 (Alt+Pfeil bei Kombinationsfeldern mit Eingabe, einzeln
übernehmbar) und 8b83c4e7 (Feld DOS-Kern; `ATDOSCM.SYS` als Standard gibt es
auf 5.x nicht, dort ist FREEDOS.IMG der Standard).
Ferner 258aa843 (vertiefte Steuerelemente in grauen Fenstern, `cc_over`; GUI-Code,
286-tauglich; dort `docs/GUI-NATIV.md` „Vertiefte Steuerelemente“) und 8d1419c1
(Dialoge von Solitär und Geräte-Manager).
(270) erledigt 27.12.2026 (5.8) – USB-Tastatur an der Abfrage der Setup-CD (main 499517c,
27.12.2026, dort `docs/USB.md`): nur `kbc_ff` in `boot/cdboot.asm`
(286-Code) übernehmen; die USB-Treiber auf der CD gibt es auf 5.x nicht.
Dazu ed91b7df (zweite Ursache, SCSI-CD mit USB-Maus): `kbc_ff` schaltet
USBSMIEN über das PCI-BIOS aus und an; 386-Code, läuft erst nach der
Prüfung auf ein PCI-BIOS (INT 1Ah B101h), auf dem 286 also nie.
(271) Fehler erledigt 27.12.2026 (5.8) – OS/2-Schicht Stufe 5 (main 01a8cb6 Kernel, 05ee8cd Schicht,
27.12.2026, dort `docs/OS2-1X.md` „Stufe 5“): Fehlerbehebungen, die auch
5.x betreffen: Aufrufe ändern nur AX (`#pragma aux __pascal`, `API_ES` in
`os2dll.h`), CX/BP beim Programmstart (`ne_stubc`, `NE_RSTUB`), gepackte
Segmente (`nread_iter`), `ENT_CONST`, Dateizeiger hinter dem Ende,
Stufe 2/3 bei DosQFileInfo/DosFindFirst, E0h bei KbdCharIn. Neu:
NAMPIPES.DLL, MONCALLS, Zeitgeber, `OSO001.MSG`, `EXEC_ENV`,
`NPIPE_STATE`; alles als 286-Code geschrieben (`-2`), `_TEXT` ist auf 5.x
aber fast voll.
Auf 5.x: Register, CX/BP, gepackte Segmente, Dateizeiger hinter dem
Ende, DosFindFirst2/DosQPathInfo Stufe 2, Platzhalter. `longjmp` aus
dem Signal-Handler. Offen sind nur die neuen Aufrufe der Stufe 5.
(272) offen – letzte Lücken der Win16-Schnittstelle (main f33b01bb Kernel,
d9312351 GUI, 27.12.2026, dort `docs/WIN16-TEST.md` „Lücken bis zur 6.8“):
Schriftdaten in `gui/g16y.c` (GetGlyphOutline, GetOutlineTextMetrics,
GetKerningPairs, GetFontData, dazu die Umrisse in `gui/ttf.c`), Menüs mit
MF_OWNERDRAW/Bitmaps/Spalten, OpenPathName, ClassFirst/ClassNext, Info-
Dialog, OLECLI und WNet* in `gui/u16y.c` (WNet* braucht `NET USE /K:Datei`
in `apps/task_net.c`), Dateien ziehen (`GuiDropAccept` & Co., `wheel.c`,
setzt (266) voraus). Alles 286-Code. Vom Kernel: `COM_LINES` (DTR, RTS,
Break; setzt die Seriell-DDI voraus) und `MOU_SETXY`. Prüfreihe `R_GAP`
mit Sollwerten übernehmen; user_TEXT ist auf 5.x knapp.
(273) gemeinsame Kartenkerne (Entscheidung des Nutzers, 27.12.2026;
`docs/TREIBERKERN.md` auf `main`): `drivers/chip/` ist auf `main`, `5.x`
und dem 7.x-Zweig **dieselbe Datei**, Korrekturen auf alle drei
übernehmen. Erledigt: NE2000 (`drivers/ne2000.c` ebenfalls dieselbe Datei
wie auf `main`, in 86Box auf dem mr286 geprüft: DHCP, PING, 3 MB laden und
senden, MD5 gleich) und AHA-154x (`drivers/aha154x.c` ebenso dieselbe
Datei, Kern `chip/aha154x.h` + `x54x.h`; mr286 mit AHA-1542B neben IDE:
Kopien aus zwei Sitzungen, CHKDSK, MD5 gleich); build.sh prüft die Kerne
mit `-2` und GCC. Die übrigen (RTL8139, PRO/100, BusLogic, NCR 53C8xx,
AIC-7xxx) sind PCI und bleiben auf `main`.
(274) erledigt 27.12.2026 (5.8) – Betatest der 6.8, zweiter Durchgang (main bd3e25b8, 6af98e30,
ac5f15f4, 27.12.2026, dort `docs/VERSIONEN.md` „Betatest der 6.8“ und
`docs/GUI-WIN16.md` „Lotus 1-2-3, StarOffice und PageMaker“), alles
Fehlerbehebungen in 286-Code: ES bleibt in `_lopen` … `_llseek` erhalten,
kein Fenster mit ungültigem Elternfenster, Dialogschrift 10 Punkt, Ausnahme
im `WEP` einer DLL, Verzeichnis je Programm (`cd_sync`/`cd_note`),
`AddFontResource` mit bloßem Namen, Zeichen 0–31 in Rasterschriften,
Alt+Buchstabe in `IsDialogMessage`, Fehler im `LibEntry` (`lib_call`,
1ebf06a1). Kernel: `vio_open` bei `DosExecPgm`
holt den Bildschirmpuffer mit `mem_alloc` (ohne Auslagern; auf `main`
`mem_get`). `avi.c`: Blocklänge, `nBlockAlign` 0; sb16: Aufnahme beim
Entladen anhalten. `audlib.h` gibt es hier nicht.
(275) erledigt 27.12.2026 (5.8) – Funde aus den Beispielen von Visual C++ 4.1 (main c67d01a0,
27.12.2026, dort `docs/GUI-WIN16.md` „Funde aus den Beispielen von Visual
C++“ und `docs/REGISTRY.md` „Texte über die ...Ex-Aufrufe“), alles
286-Code: Listen mit `LBS_OWNERDRAWVARIABLE` (Höhe je Zeile, `gui/dlg.c`,
`gui/combo.c`), OLE-Handler meldet sich mit `DAdvise` beim Server an
(`gui/oledh.c`), `RegSetValueEx`/`RegQueryValueEx`/`RegEnumValue` setzen
Texte zwischen ANSI und UTF-16 um (`apps/regcli.c`, `-DRC_ANSI` für
gui_regcli.o in build.sh).
(276) teils erledigt 27.12.2026 (5.8) – Entwicklerpakete von Microsoft (main 00beb915 GUI, fc16875a
Kernel, 9aac9370 Schicht, 27.12.2026, dort `docs/OS2-1X.md` „Mit den
Entwicklerpaketen“): feste `LocalAlloc`-Blöcke auf 4 Byte gerundet
(`lh_fixed` in `gui/krnl.c`, Fehlerbehebung, steckt auch in 5.7.1);
`LIBPATH=`/PATH bei der DLL-Suche, vererbte Handles (`DUP_INHERIT`),
`FREESPACE_GEO`, `VIOSM_KEEP`, DosFreeSeg auf DS/ES, Tastaturmonitor,
Scancodes, DosDevIOCtl, DosRead 95. Alles 286-Code; der Teil zu Threads
(`THREAD_SUSPREQ`, Register beim Start) und die DPMI-Änderungen
(f4274c18) betreffen 5.x nicht. Danach mit Microsoft C 6.0 prüfen.
Auf 5.x ist `lh_fixed`; aus Kernel und OS/2-Schicht noch nichts. Darunter
sind Fehlerbehebungen, die sich nicht sauber von den neuen Funktionen
trennen ließen: Scancodes wie das BIOS, DosFreeSeg auf das eigene DS,
DosRead nach Strg+C.
(277) offen – gemusterte Flächen auf der Karte (main ac40ef9d,
27.12.2026, dort `docs/OPTIMIERUNG.md` B28): `pat_card` in `gui/gdi.c`,
286-Code, kein Treiber geändert; braucht `gui/acq.c` (die Karte zeichnet
selbst, `DDI_LIST`) und `DDIC_COPY`.
(278) erledigt 27.12.2026 (5.8) – Datenträger ohne Partitionstabelle (main 0b1c75f7): FDISK
liest den Startcode vieler USB-Sticks als Tabelle und könnte das
Dateisystem beschädigen; `no_table`/`nopart` in `apps/partlib.c`,
`apps/task_fdisk.c`, `apps/task_cfdisk.c` (hier noch ohne partplan.c,
Zustand `DS_FS` dort von Hand einsetzen). Dazu main b7729891: SMBCLI holt das Verzeichnis neu,
COPY nach NUL fragt nicht. 286-Code, nichts Kernelseitiges.
(279) erledigt 27.12.2026 (5.8) – Abschlussdurchgang der 6.8 (main 48d3e5af):
`drivers/ne2000.c` ist schon hier (dieselbe Datei; der geteilte IRQ für
PCI wirkt nur auf `main`, 5.x kennt kein PCI; „belegt“ nennt jetzt den
IRQ, ISA-Karte in QEMU geprüft). Offen: `apps/task_calc.c` hängt auch hier bei
„3 + ( =“ und teilt durch sehr große Zahlen falsch (`key`, `ndiv`);
`gui/clipbrd` nur, falls das Zubehör übernommen wird (Text über 64 KB).
(280) offen – SSH und Telnet im Fenster von TERMINAL (main 4a3d9b49, 324de3e5), nur
falls das Zubehör übernommen wird: `apps/wterm.c` (hier steht dafür
`apps/wtstub.c`), `task_telnet.c`, `task_terminal.c`; `wterm.c` braucht
DosQNmPipeState, das 5.x nicht hat. SSH selbst siehe (291).
(281) nichts zu tun, geprüft 27.12.2026 (5.8) – Kernelsegmente gehen aus (main 5b8b2655, `NKSEG`
64): bei vielen Treibern mit PROCFS `KSEG` nachsehen, ob hier noch Plätze
frei sind; feste Selektoren in kern.h, start.asm, build.sh.
Mit CIRRUS, SB16, NE2000, TCPIP, HPFS, zwei Loop-Laufwerken, REGSRV,
PRINT, GUI und DOS-Box sind 25 von 40 belegt (QEMU, GDT ausgelesen);
`NKSEG` bleibt.
(282) FM erledigt 28.12.2026 (5.8, `task_fm.c` wie main, Links über Ersatzmakros abgeschaltet), Links offen – Dateimanager FM mit Menüleiste, Raster für versteckte
Dateien, Sortierung, Schutz eingehängter Laufwerke (main 042b7c1d,
`apps/task_fm.c`, 286-tauglich) und Links auf ext2/ext3 (main 83137e9b:
`ifs/ext.c` `walk_at`/`do_link`, `IFSM_LINK`, `FAPI_LINK`, `lnk_fapi` und
`mod_same` in `kernel/modfs.c`, `kf_upath` in kernel.c, DELTREE, DIR,
`tests/sdk/linktest.c`). FM geht ohne die Links: die drei Aufrufe
`DosLinkCaps`/`DosReadLink`/`DosSymLink` liefern dann Fehler.
(283) Löschen erledigt 27.12.2026 (5.8) – Löschen durch eingehängte
Laufwerke hindurch (JOIN, MOUNT=): DELTREE, `DEL /S`, WINFILE, PACKDISK und
FM löschten das andere Laufwerk mit; main a934b003: `apps/mnt.c`
(`mounted()`), `in_use` in kernel.c, `is_dir` in util.c (aktuelles
Verzeichnis eines anderen Laufwerks blieb verstellt), DELTREE nennt den
Grund, wenn etwas stehen bleibt. Ohne die Teile mit `DosReadLink`. Dazu FM
„Attribute…“ (neu, `do_attr`). 286-tauglich, auf 5.x nicht gebaut; steckt
auch in 5.7.1.
„Attribute…“ in FM erledigt 28.12.2026 (5.8).
(284) offen – LSOF, offene Dateien und aktuelle Verzeichnisse je Programm
(main 30b20e3d): `apps/task_lsof.c`, `kernel/oflist.c` (`of_list`),
`DosProc(PROC_FILES)` = 6 mit `struct fapi_ofile`, `np_nameof` in npipe.c,
`PR_NOTWO` in apps/proc.h, `nls/en/task_lsof.po`. C ohne 386-Befehle, auf
5.x nicht gebaut; Lage der Verzeichnisse je Laufwerk (`TD_DCWD`) und der
geerbten Handles (`hnd_got`) dort nachsehen.
(285) offen, der DOS-Stub erledigt 27.12.2026 (5.8) – BZIP2/BUNZIP2/BZCAT und `TAR -j` (main fe45d64b):
`apps/bz2.c`, `bz2enc.c`, `bz2.h`, `task_bzip2.c`/`task_bunzip2.c`/
`task_bzcat.c`, `task_tar.c`, `flate.c` (`fl_win`), `LICENSES/bzip2-1.0.6.txt`,
`nls/en/task_bzip2.po`. Übersetzt mit `-2` ohne `CPU386` (C-Fassung der
Kerne, `bz386.asm`/`bzenc386.asm` nicht dazulinken), auf dem 286 nicht
gelaufen. Unabhängig davon **Fehlerbehebung im DOS-Stub** (`two_dots` in
`stub/fapidos.c`): Namen mit zwei Punkten ablehnen, sonst meldet GZIP in
manchem DOS „existiert bereits“.
(286) offen – DMESG nach Linux (main 278d21b4): `kernel/klog.c`/`klog.h`
(Stufen, Ring nach RAM, `KL`/`KI`), `apps/task_dmesg.c`, `KLOG_SEQ`,
`klog_disk` in `drv_request`, `nls/en/task_dmesg.po`. `cpuid()` steht
unter `CPU386`, sonst C und 286-tauglich; BIOS-Karte (E820) und `cpu_486`
gibt es auf 5.x nicht. Auf 5.x nicht gebaut. PROCFS hat 5.x nicht, der Ausbau
im selben Commit entfällt dort.
(287) offen, der DOS-Stub erledigt 27.12.2026 (5.8) – kleine Linux-Werkzeuge (main 4ecb991e): XZ/UNXZ/XZCAT
(`task_xz.c`, `lzma.c/.h`, `lzmaenc.c/.h`, Objekt `lzmaencx.o` mit
`-DLME_SHARE`), `TAR -J` (nach (285)), SPLIT, CMP, PASTE, COMM, NL, FOLD,
TAC, COLUMN, STAT, WATCH, FILE, ICONV, LSPCI (`targ.h`, `txtkind.h`,
`textin.h`, `pcinames.h`; DEVMGR gibt es auf 5.x nicht), `nls/en/*.po` dazu. Übersetzt
mit `-2` ohne `CPU386`, auf 5.x nicht gebaut und auf dem 286 nicht gelaufen.
Unabhängig davon **Fehlerbehebung im DOS-Stub** (`stub/fapidos.c`):
`FAPI_SEEK` beachtet DX (ab hier, ab Ende) und gibt die Stelle zurück.
(288) erledigt 27.12.2026 (5.8) – `GUI`, während die Oberfläche schon läuft (main 3067eb2f):
Meldung statt Rückfall auf 640x480 (`srv_up` in gui/gsrv.c, `gui_twice` in
gui/main.c, `nls/en/gui_main.po`). Derselbe Fehler steckt auf 5.x. Den
zweiten Satz der Meldung („in CMD einfach ihren Namen eingeben“) nur
übernehmen, wenn CMD dort `GQ_EXEC` kennt.
Ohne den zweiten Satz.
(289) nichts zu tun – Umgebungsvariable `DOSBOX` heißt auf main `MDOS`
(main ac6aa0ae, nur der Ordner `X:\DOS\MDOS`). 5.x setzt und liest `DOSBOX`
nicht; beim Übernehmen von SETVER, MKDOSIMG oder CMD aus main beachten.
(290) erledigt 28.12.2026 (5.8) – MSD wie das Vorbild (main 16d7b392): `apps/task_msd.c` übersetzt mit
`-2` ohne Warnung (USB und Treibertexte hinter `#ifdef DRVL_DDI`); dazu
`apps/pcinames.h`, `nls/en/task_msd.po`. Prüfen: PROC_INFO/NET_IFINFO auf
5.x, `WIN16.DLL`-Zeile (dort steckt Win16 in GUI.EXE), Platz auf den
Disketten. Dazu die Speicherkarte in der DOS-Box (main ed63e667, `dos_mem`;
übersetzt ebenso mit `-2`, auch ohne EMS/UMB der Box brauchbar) und
Grafikkarte/PCI/VESA/XMS-Treiber dort (main 9246b4d9, `pci_scan`; ohne
PCI-BIOS in der Box bleibt es bei „VGA“).
(291) erledigt 27.12.2026 (nur 5.8) – SSH, SFTP und neu SCP (`docs/VERSIONEN.md`
„SSH, SFTP und SCP“). Eigen auf 5.x: `apps/crypt286.asm` mit der Weiche
`CR_ASM286` in `crypto.c`/`pki.c`, `SSH_MAXDATA` 6144, `apps/wtstub.c`.
`apps/sftpc.c`, `task_scp.c` und das umgebaute `task_sftp.c` sind für beide
Linien gedacht. Kein SSH-Server auf dem 286 (Entscheidung des Nutzers).
`DosQTicks` hat 16 Bit und läuft nach 655 s um: Fristen als
`(unsigned)(DosQTicks() - t0)` rechnen, längere Zeiten mit `sf_tick`.
(292) erledigt 27.12.2026 (5.8) – Funde mit Visual C++ 1.5 (main 4ccccd71,
818c493b): Atomtabelle wächst, lokale Atome gehören ihrem Modul;
CREATESTRUCT, MINMAXINFO, DRAWITEMSTRUCT usw. auf dem Stapel, Menüname
kopiert, ganze Zeilen in Listen. Ohne die selbst gezeichneten Menüs.
main 2b50fb92 (DPMI) betrifft 5.x nicht.
(293) erledigt 28.12.2026 (5.8) – Funde mit WordStar für Windows 2.0 (main 5a9a669e):
`hook_kbd`/`hook_cbt*` in gui/u16x.c werten nur AX aus (sonst lässt sich in
WordStar nichts tippen), INT 21h 5Ah neu und 5Bh ohne Überschreiben
(`dos_int1`, gui/krnl.c), Muster im Dateidialog markiert (`fd_ok`,
gui/commdlg.c), WM_NCPAINT ohne Rand (`nc_paint`, gui/user.c). Die Stellen
stehen auf 5.x genauso, 286-Code.
(294) erledigt 28.12.2026 (5.8) – Funde mit Visual Basic 4.0, 16 Bit (main 0afdba19;
`docs/GUI-WIN16.md` dort „Visual Basic 4.0“): Task-Handles sind Selektoren
der TDB (`th_out`/`th_in`/`win_task`, gui/thelp.c, user2.c und alle Rufer),
`GetCurrentTask` nie 0, `GetModuleHandle("OLE2")` erst nach Gebrauch,
`we_rel` und `f_rwx` (gui/krnl.c), Meldung des Kombinationsfelds
(gui/combo.c), Stapelzugabe nur bei kleinem Stapel (gui/w16ldr.c),
WM_SYSCHAR und `SetMenu`/`win_move` (gui/user.c), `CreateBitmap` mit vier
Ebenen (gui/gdi.c), Startverzeichnis in PROGMAN und WINFILE. Reiner C-Code
ohne 386-Befehle; Platz in den Codesegmenten prüfen, auf 5.x nicht gebaut.
(295) erledigt 28.12.2026 (5.8) – Funde mit Westwood Monopoly (main 31f07295 bis 849d219f;
`docs/GUI-WIN16.md` dort „Westwood Monopoly“). Am Quelltext geprüft, auf
5.x genauso enthalten: Zeitgeber über 65.526 ms feuern dauernd (`TM_STEP`
in gui/user.c, mmsystem.c, `SetDoubleClickTime`), der niedrigste Zeitgeber
verdrängt die anderen (`timer_due`), FD_READ erst aus der Hauptschleife
(`ws_one`, gui/wsock.c), halbe Sätze bei nicht blockierendem `send`
(`TX_LOW`, net/tcp.h und sock.h), DIB-Abschnitte immer ganz abgeglichen
(`ds_in`, gui/gdi.c), GetDriveType für CDs 3 statt 4 (gui/user2.c). Reiner
C-Code ohne 386-Befehle, auf 5.x nicht gebaut. Der Win32s-Teil bleibt weg.
(296) erledigt 28.12.2026 (5.8) – weitere Funde mit Visual C++ 1.5 (main 2c8096fb, 7e0118c7,
28552aeb, 35d14ed3). Am Quelltext geprüft, auf 5.x genauso enthalten: Endet
ein Programm hart, bleiben die Plätze seiner MDI-Clients, Dialoge, Listen,
Kombinations- und Textfelder belegt (`user_task_end` in gui/user.c, neu
`mdi_gone`/`dlg_gone`/`cb_gone`/`ed_gone`); Programmpfade mit `/` gehen
unverändert an das Programm (`WinExec` und `full_path` in gui/krnl.c,
gui/main.c; aus 7e0118c7 nur dieser Teil, der Rest ist Win32s); eine mit
`FAPI_DUP` kopierte Pipe schließt schon mit der ersten Kopie (kernel.c,
`of_twin`); CMD ersetzt `%NAME%` an der Eingabezeile nicht (`expand` in
apps/task_cmd.c). Reiner C-Code ohne 386-Befehle, auf 5.x nicht gebaut.
(297) erledigt 28.12.2026 (5.8), ohne `TaskSwitch` – Funde mit Delphi 1.0 (main a6f9943b, be3174a6, 61e233de,
71e5b19c, 72327537; `docs/GUI-WIN16.md` dort „Delphi 1.0“). LibEntry fest
eingebundener DLLs in der neuen Task (`task_libs`, gui/krnl.c), gerader
Stapelzeiger und `seg_here`, unbelegte Nummern in `ent_lookup`
(gui/w16ldr.c; Absturz von ODBC), TOOLHELP (`GlobalHandleToSel`,
`GLOBALENTRY.wData`, Stapelablauf, gui/thelp.c), PM_NOYIELD, `def_key`
(gui/user2.c), Lage und Rand der Listenfelder, Atom 8002h für CTL3D,
Dialogtexte als Nummer und Zusatzdaten (gui/dlg.c), `rs_tab`,
`EnumChildWindows` für den Desktop, INT 21h mit `/`, Klasse über den
Besitzer eines Speicherblocks (`own_mod`), DDEML (gui/ddeml.c: Absturz des
Servers beim Schließen, CONVINFO), Menüs per Tastatur (gui/menu.c), `&` beim
Umbruch. Der Debugger braucht dazu `TaskSwitch` aus Borland C++ 4.52,
auf 5.x noch nicht vorhanden (gleich die Fassung ohne `th_halt` nehmen). Mehr Listen (64 statt 16)
sind drin: feste Tabellen +2,6 KB, ein Segment je Liste erst beim Anlegen.
Offen: der Debugger (`TaskSwitch`, `th_loadseg`, INT 1/3; neue Funktion) und
R_MSG „USER.MenuLeiste.Tasten“ (Buchstabe in der Leiste nach Pfeil links).
(298) betrifft 5.x nicht – MSD: Übersicht schneidet bei serieller Maus und Busmaus die
Tastenzahl ab (main 141a3b8d, apps/task_msd.c). Die Übersicht von 5.x nennt
nur die Tastenzahl ohne Anschluss, das passt ins Feld (am Quelltext geprüft).
(299) Fehler erledigt 28.12.2026 (5.8), OLE 1 offen – Objekt-Manager und Funde dabei (main 8289affa;
`docs/GUI-WIN16.md` dort „OLE 1“). Fehler auch auf 5.x: Zeitgeber eines
zerstörten Fensters oder beendeten Programms (`q_purge`, `tm_task_end`,
gui/user2.c), eingebautes OLE 2 mit leerem Objekt beim zweiten Öffnen
(`loaded`, gui/oledh.c, `ps_save`/`ps_done`; Datenverlust),
Aktivierungsnachrichten bei gefiltertem Warten (`act_flush`,
gui/user2.c). Nicht nötig: IsBadReadPtr mit 32-Bit-Grenze (auf dem 286
endet jedes Segment bei 64 KB). OLE 1 im `PACKAGER.EXE` ist eine neue
Funktion und kommt nur mit dem Programm selbst.
(300) erledigt 28.12.2026 (5.8) – Diskettenabfrage im SETUP (main 1e1b5f69): `apps/task_setup.c`,
`walk_tree` in apps/util.c (Lesefehler im Verzeichnis galt als Ende, Dateien
fehlten ohne Meldung), zweite Zeile in SETUP.ID (build.sh), Kernel: beim
Start von Diskette `floppy_lazy |= 1` und `vol[0].present = 1`, `fd_ok`
in gui/commdlg.c. Fehlerbehebung; auf 5.x weder gelesen noch gebaut.
(301) erledigt 28.12.2026 (5.8) – Kontextmenü (main 6b1da718, gui/menu.c `pop_at`,
`menu_popup`): Rechtsklick weit unten wählte beim Loslassen den Eintrag
unter dem Zeiger (Visual Basic 4.0: „Delete“). Fehlerbehebung; `MP_TRACK`
gibt es hier genauso. Die Druckwarteschlange (main 648239d1) ist schon
übernommen (8224498b).
(302) erledigt 28.12.2026 (5.8) – `SYS /A` (main 0531f0a6): `sys` gehört in `LFNAPPS` (build.sh),
sonst kommt `SHA256SUM.EXE` als `SHA256~1.EXE` an. Die fehlende Hilfe und
die DLLs betreffen 5.x nicht (kein Filter `own_ne`, keine ATDOSxx.HLP; am
Quelltext geprüft).
(303) erledigt 28.12.2026 (5.8) – Schreibfehler (main a15cf415): Geht beim verzögerten
Schreiben etwas verloren, erfährt es das Programm (`kernel/werr.c`,
`DosBufReset` 77h, `FAPI_ERR_WRITE`, `DRV_FLUSH` mit Ergebnis,
`DH_BLKSYNC` BX = 2, `drivers/scsisync.h`, COPY/XCOPY/MOVE/FM/WINFILE).
Fehlerbehebung für Datenverlust; der Cache von 5.x verwirft ebenso
(`bc_wb`). `docs/KERNEL.md` „Schreibfehler“ auf `main`.
(304) erledigt 28.12.2026 (5.8) – Nachprüfung dazu (main 824b1dd8), nur zusammen mit (303):
Zähler mit Bit „gelesen“ und `wbad` 2 in `kernel/werr.c`, COPY mit
Platzhaltern, CHKDSK trägt „sauber“ erst nach `all_written` ein
(`U*.EXE`), VIOBLK 30 s, HPFS-Bezeichnung im CHKDSK.
(305) erledigt 28.12.2026 (5.8) – Word speichert nicht auf eine leere Diskette (main 824b1dd8,
gui/krnl.c `no_dir`, nur GUI, ohne (303) übernehmbar): INT 21h 4300h/4Eh
auf einen leeren Stamm melden 3 statt 2/18. Fehlerbehebung, steckt auch
auf `5.x`.
(306) erledigt 28.12.2026 (5.8) – Eingabeaufforderungen beginnen in C:\ (main 227a7d41,
apps/task_progman.c `is_shell`/`start_dir`, 286-tauglich): `start_dir`
fehlt hier noch, sonst nur `it->dir` durch den Stamm des Startlaufwerks
ersetzen, wenn es leer ist und `is_shell` zutrifft.
(307) erledigt 31.12.2026 (5.9) – Strg+D in leerer Eingabezeile beendet CMD wie EXIT (main
fd1a670, apps/task_cmd.c `line_eof`/`read_line`, 286-tauglich) und ebenso
COMMAND.COM der DOS-Box (main 2ff03b6, `freedos/COMMAND.COM` samt
`freedos/patches/freecom-strg-d.patch`). Neue Funktion.
(308) erledigt 31.12.2026 (5.9, `docs/TREIBER.md` „Wenn ein Laufwerk hängt“; zuerst 28.12.2026: `dma_xfer` in ide.c liest den Status vor dem
  Anhalten, DF gilt als Fehler, auch beim Schreiben per PIO; 5.x kennt kein PCI,
  der DMA-Weg läuft dort nie) – Treiber setzen hängende Laufwerke und Karten zurück (main
  52866041, 6.9; `docs/TREIBER.md` „Wenn ein Laufwerk hängt oder Fehler
  meldet“, `docs/NETZWERK.md` „Wenn eine Karte nicht mehr sendet“): IDE.SYS,
  `drivers/scsierr.h` und alle SCSI-Treiber, USB (`UD_RESET`), `tx_stuck` in
  netlib.h, `kernel/floppy.c`, dazu die gemeinsamen Kerne `drivers/chip/`
  (scsi.h, ncr8xx.h, aic7xxx.h, aha154x.h, buslogic.h, rtl8139.h, e100.h).
  Am wichtigsten: `dma_xfer` in ide.c las den Busmaster-Status erst nach dem
  Anhalten, eine zu kurze DMA galt als gelungen (Datenverlust möglich).
(309) erledigt 28./31.12.2026 (5.9, ohne USBPRINT und Drucker-DDI; hier zusätzlich `lpt_net` in kernel.c) (main 458355eb): NET merkt Netzdrucker mit ihrer
  Nummer (`LPT1:` statt `LPT:`), `NET USE /RESTORE` stellt sie wieder her; die
  neuen Druckfunktionen USBPRINT und Drucker-DDI nicht übernommen.

(310) entfällt – Paketverlust im RTL8139-Kern (main 3f7d1c05): die
Karte gibt es auf 5.x nicht (kein PCI). DD und TCPDUMP (main, neue
Funktionen) sind laut ihrem Autor 286-tauglich (DD übernommen 31.12.2026, 5.9; TCPDUMP nicht gewählt), SSHKEY braucht 386-Code.
(311) erledigt 28.12.2026 (5.8) – Setup-CD startet am AHA-1542CF (main
14a5d404): das BIOS der Karte übergibt in DL 06h statt 80h/81h, `cd_find` in
cdboot.asm sucht die CD (86Box `gw286ct`, 4 MB, bis SETUP).
(312) erledigt 28.12.2026 (5.8) – `ATTRIB /D` listet auch Verzeichnisse
auf (main 2276df26, apps/task_attrib.c gleich).
(313) erledigt 28.12.2026 (5.8) – Klick auf ein Programm als Symbol trifft
das Symbol, nicht die unsichtbaren Kinder darunter (Word 6: Doppelklick
stellt wieder her); Rechtsklick aufs Symbol öffnet das Systemmenü
(main 9cd64cea, gui/user.c `child_at`, `sys_menu` gleich).
(314) erledigt 28.12.2026 (5.8) – Doppelklick auf das Systemfeld eines
maximierten MDI-Kindes in der Menüleiste schließt es (Word 6): der Rahmen
bekommt WM_NCLBUTTONDBLCLK mit HTMENU (main 360d36db, gui/menu.c `bar_dbl`,
`menu_ncdbl`, `menu_again` gleich; R_MSG MDI5/MDI6 wie Windows 3.11).
(315) erledigt 31.12.2026 (5.9) – MSD (6.9): alle Laufwerke mit Doppelpunkt samt SUBST, ROM in
der Speicherkarte hellgrau (main d0caa96f, apps/task_msd.c, übersetzt mit
`-2`). CPU ab 486, PCI ohne Host-Brücke auf Platz 0 und 387 in der DOS-Box
(main ac046707, 2c2c3b3f) hängen an V86 bzw. `CPU386` und entfallen hier.
(316) Fehlerbehebung erledigt 31.12.2026 (5.9), NEWHW offen – main 77a512ca: *Fehlerbehebung* in SETUP: `/HW` und das
Aktualisieren behielten innerhalb der Marken nur die erste Zeile eines
Treibers (zweite AIC7XXX-/IDE-Zeile weg) und warfen Treiber weg, die HW.LST
nicht kennt (`wr_own`, `n_mig` in apps/task_setup.c). *Neue Funktion*:
`NEWHW.EXE` bietet neue PCI-Karten beim Start an (task_newhw.c, `newhw()` in
task_cmd.c, `SETUP /HW /NEU`), nur auf Wort des Nutzers.
(317) erledigt 31.12.2026 (5.9, SB16; TULIP gibt es hier nicht) – *Fehlerbehebungen* aus dem Umbau auf Kartenkerne: TULIP.SYS,
der Setup-Rahmen überlappte den ersten Empfangspuffer (main b5b33470);
SB16.SYS, ein Interrupt ohne Ursache zählt nicht mehr als fertiger Abschnitt
(main 63ecc4bd). Nur diese Stellen übernehmen, sofern der Treiber hier liegt.
(318) offen, *Umbau* ohne neue Funktion, nur auf Wort des Nutzers – die
Kartenkerne `drivers/chip/` für USB, Ton und alle Netzkarten (main afb99a5f,
63ecc4bd, b5b33470; Hüllen `usbhost.h`, `audlib.h`, `nethull.h`,
`nethullp.h`). Sie übersetzen mit `-2`; dabei `hw.h`, `scsi.h`, `ne2000.h`
und `aha154x.h` von `main` nachziehen (dieselbe Datei auf allen Zweigen).
`chip/ata.h` (main f95b8ff5) kommt nicht: IDE.SYS bleibt hier eigen
(Entscheidung des Nutzers, 28.12.2026).
(319) offen – *Fehlerbehebung*: Buchstaben für ext, exFAT und HPFS in
Plattenreihenfolge statt hinter allen Laufwerken (main 57c9e785, `vol_order` in
k2misc.c, Aufruf in `config_sys` zwischen `mount_mods` und `cd_drives`;
286-Code). Verschiebt bei bestehenden Systemen einmal Buchstaben.
(320) (a) erledigt 31.12.2026 (5.9, hier ohne Folgen: keine Modi über 256 Farben), (b) entfällt (hier sammelt niemand Aufträge), (c) erledigt 31.12.2026 (5.9, nur 256 Farben), (d) offen – aus „Karten verknüpfen selbst“ (main 29.12.2026,
`docs/OPTIMIERUNG.md` B29): (a) *Fehlerbehebung* StretchBlt mit einer
Verknüpfung außer SRCCOPY in High und True Color rechnete mit der
Tabelle des vorigen BitBlt (`mint`/`nmint` in gui/gdi.c `blt_i` vor
der langsamen Schleife setzen); (b) *Fehlerbehebung* `gdi_move`
schickt vor `DDI_COPY` erst die gesammelten Aufträge ab; (c)
*Tempo* `blt_str` (StretchBlt zeilenweise, 286-Code, 200×150 Punkte
103 -> 3–4 ms auf dem P3B-F); (d) `DRV_INFO` der Grafiktreiber nennt
die Karte, CONTROL zeigt sie (`card_drv`). Die Verknüpfungen auf der
Karte (`DDIC_ROP`, `DDIL_COPY`) sind bis 6.10 vorläufig:
nicht übernehmen.
(321) offen, *Tempo* – Lesen vom Bildschirm gleich in die Bitmap (main
95c4bcbd, `docs/OPTIMIERUNG.md` B30): `blt_read` und `blit8r` in
gui/gdi.c, `rd_rows` in gcrt.asm (mit 286-Weg); lohnt nur zusammen mit
`acq_on` (die Karte ist maßgeblich statt des Schattens).
(322) Tseng erledigt 31.12.2026 (5.9, `acl_init` in drivers/w32.c), die anderen Karten gibt es hier nicht – *Fehler echter Karten* – bekannte Macken der Grafikchips (main
db4d565e, 29.12.2026, Tabelle in `docs/TREIBER.md` „Macken echter
Grafikchips“): Matrox-Lesepuffer nach dem Warten leeren (CRTC-Index
schreiben), Tseng `w32_init` (32h/34h), ATI-Fehlerbits nach dem
Zurücksetzen gelten auch für die Treiber von `5.x`; die ViRGE-Umwege
kommen mit den Kartenkernen, sobald (320) übernommen ist.
(323) erledigt 29.12.2026 (Wunsch des Nutzers: „Die Bremsen können aber
auch in der 5 noch raus“) – Start von Word und Excel (main 611374f0, dort
`docs/OPTIMIERUNG.md` B31), nur die Oberfläche: Druckerbild erst bei
`StartDoc` löschen, Modulkopf und Relokationen am Stück lesen, RLE-Bitmaps
läuferweise, Typbibliothek, Breiten der Druckerschrift aus `hdmx`/`LTSH`
(`lt_adv`). Der Kernelteil (main 1670f3af) bleibt dort: Namenscache
(`dn_look`) und direktes Kopieren (`kf_blk_copy`) gibt es hier schon.
86Box mr286 (286/25, 16 MB, W32i, 53 Schriften von Microsoft, frische
Platte), Sekunden vorher/jetzt: Word 1. Start 37,4/18,9, 2. Start 21,6/10,4, Dokument
öffnen 94,2/26,3; Excel 34,0/29,3, 8,6/6,9 und Mappe 25,4/20,0 (Ruhezeit abgezogen). Testreihe (`gui/demo`) in 8 Bit und R_GDI/R_TXT in
32 Bit vorher und nachher gleich (QEMU).
(324) erledigt 31.12.2026 (5.9; PCMCIA.SYS offen) – CompactFlash an `IDE.SYS` (main a5bd0643,
29.12.2026): die Karte meldet Wort 0 = 848Ah, `drivers/ide.c` hält sie an
zwei Stellen (Bit 15 von `id[0]`) für ein Paketgerät bzw. „kein
ATA-Gerät“; 848Ah wie eine Platte behandeln. Dazu `PCMCIA.SYS` (102) in
der Fassung von main: VG-469, PD6729, dort in 86Box geprüft.
(325) offen, *Neu* – PCMCIA in SETUP, 3Com 3C589 und Adaptec APA-1460 (main
b46870fd, 29.12.2026): `treiber.def` ISA statt HAND, `pc_cards`/`for_socket`
in task_setup.c, `el3_pcfind`/`el3_pcon` in `chip/el3.h` (286-Code),
`HULL_WAKES` in nethullp.h, Probe-IRQ in aic6360.c.
(326) erledigt 29.12.2026 (auch 5.8.1) – Härtung der Netzprogramme (main
7bc3923c, 22e220c8, 35d24f8e, 9ce95e76, 6bb10060): SSH, SFTP, SCP, SMBCLI,
KINIT/LOGON, CURL, WGET, FTP. `krb_host_ok` steht hier in `task_logon.c`
(auf main `krbhost.c`), kein TLS, kein SSH-Server.
(327) erledigt 29.12.2026 (auch 5.8.1) – Dateien und Sperren unter Win16 (main d905fb0b,
29.12.2026, auch in 5.8): `gui/krnl.c` – volle Sperrtabelle
meldete Erfolg (`lk_set` jetzt 33/36), alte Größe nach Kürzen über ein
zweites Handle (`f_rw`), `h_task_end`, Registersicherung in `dos_int` auf dem
Stapel, `we_keep` in WinExec; dazu `gui/print.c` (`f_own`). Prüfen mit
`gui/demo/r_fil.c`, Soll `R_FIL.LOG`. 286-Code.
(328) erledigt 29.12.2026 (auch 5.8.1) – `FAPI_SEEK` prüft das Ergebnisfeld nur auf Lesen (main
97288f6b, 29.12.2026, auch in 5.8): in kernel.c `user_ok(usel, a2, 4, 1)`.
Der Rest des Commits (AudMidiRead) ist 6.8. Aus derselben Durchsicht nicht
nötig: a974cc53 (DEM) und 41dfaf81 (Threads in der OS/2-Schicht).
(329) erledigt 31.12.2026 (5.9, ohne `acq_str`), *Tempo* – Neuzeichnen von Word und Excel (main b97861b4,
29.12.2026, dort `docs/OPTIMIERUNG.md` B32): Schriftsuche (`tt_find1`,
`tt_realize`), `acq_str`/`orb1`/`orb2` (acq.c), `rn_scan`, `wscan_kid`,
`ob_lo`, `dcvo`, `ladd`, `fast8`. Alles 286-Code, `ROP32` ist ohne `CPU386` leer.
(330) erledigt 29.12.2026 (auch 5.8.1) – Dateibefehle, Pipes und Textwerkzeuge
(main 439a1625, 192691c0, e97b1340), Liste in `docs/VERSIONEN.md`. Gefundene
Fehler seitdem ohne Rückfrage in 5.8.1 (Entscheidung des Nutzers).
(331) erledigt 30.12.2026 (auch 5.8.1) – Aufnahme in SB16.SYS (main 3912324d):
  ein langsamer Leser verliert keinen zweiten Abschnitt ungezählt; der Rest
  jenes Commits betrifft nur 6.x.
(332) erledigt 30.12.2026 (auch 5.8.1) – Prüfsumme der Codepage-Tabelle in
  HPFS (main a6f4f6b5): FORMAT, CONVERT, mkhpfs.py; CHKDSK /F trägt sie nach.
(333) erledigt 30.12.2026 (auch 5.8.1) – „Anzeige“ ohne schwarzes Bild (main
  1ca0bba2): nur die Abfrage in `gdi_init`; das Merken der Liste in vesa.c ist 6.x,
  `vbe12.c` merkt sie schon.
(334) erledigt 30.12.2026 (auch 5.8.1) – PROGMAN zeichnet sein Fenster samt
  Gruppen fertig, bevor der Autostart lädt (main 6072cae0).
(335) erledigt 30.12.2026 (auch 5.8.1) – `NCR5380.SYS` löst einen hängenden
  Bus, CD-Audio in `IDE.SYS`, NTFS in FDISK, Reversi „Experte“ (main
  20b4754e); der Rest (VirtIO, `DRQ_SIZE`, AIC7XXX, AHCI) betrifft nur 6.x.
(336) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht von `fat.c` (main
  411301eb, dort `docs/VERSIONEN.md` „Teil 6“), von Hand übertragen; ohne
  FAT32 und die 4-GB-Grenze. `panic.c` seitdem in KTEXT3 (KTEXT2 voll).
(337) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht der Dateisystem-Module
  (main 7e59e31d, dort `docs/VERSIONEN.md` „Teil 7“): `hpfs.c` gleich wie auf
  `main`, `iso9660.c` und FAPI_FHINFO von Hand; ext und exFAT gibt es hier nicht.
(338) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht der Prüfprogramme
  (main ef8daa6b, dort `docs/VERSIONEN.md` „Teil 8“): `ufat*.c`, `uhpfs*.c`
  gleich wie auf `main` (in `lfn_toea` bleibt der Weg ohne leere EA DATA. SF);
  FAT32, ext, exFAT und UGROW gibt es hier nicht.
(339) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht des Kernels, Teil 1
  (main 624039c8, dort `docs/VERSIONEN.md` „Teil 9“): Strg+C, Eingabepuffer,
  Codeteilung (Summe steckt hier in `ld_key`), SUBST, SETENV, ganze Platten;
  Box und Umgebung je Start gibt es hier nicht.
(340) erledigt 30.12.2026 (auch 5.8.1) – Win16-Programme sehen DOS 6.22
  statt 6.0 (main e76e33ce, `gui/krnl.c`).
(340) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht des Kernels, Teil 2
(main „Teil 10“): Frist von `CACHE=` mit 100 statt 18 Takten je Sekunde,
Leerzeichen in `CACHE=1024, 5`. SWAPPINESS und `cfg_env` gibt es hier nicht.

(341) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht der Speicherverwaltung
(main „Teil 11“): halb angelegte SWAPPER.DAT wieder weg, Größe in SWAPPATH=,
`SEG_REALLOC` verkleinert an Ort und Stelle. Paging und VEMS.SYS gibt es hier nicht.

(342) erledigt 30.12.2026 (auch 5.8.1) – `TCPIP.SYS`: Schreiben auf
Netzlaufwerke wartete je Block rund 42 ms auf das ACK (`net/tcp.h`, Nagle nach
Minshall). QEMU 1,5 MB in 2,7 statt 19 s, 286 in 86Box unverändert.

(343) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht IPC, Uhr, Ton (main
„Teil 12“): `DIR /O:D` ab 16 Uhr, MIDI-Spur über 32 KB, QUEUE_PEEK, 31.2.
Die Audio-CD als Dateien gibt es hier nicht.

(344) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht DOS-Box (main „Teil 13“):
hier nur die Laufzeit neben der Box (`rbox.c`); die Funde in `v86.c` betreffen
nur 6.x, die Box der 5.x benutzt das BIOS selbst.

(345) erledigt 30.12.2026 (auch 5.8.1) – Win16-Sperrtabelle wächst bis 2.048
Einträge statt fest 32 (main 6b5d89e6, `gui/krnl.c`): Access 2.0 meldete
„Anzahl der MS-DOS-Dateisperrungen überschritten“.

(346) offen – `DMESG` in der DOS-Box (main „DMESG läuft in der DOS-Box, auch
aus MSD“): gebunden, holt das Protokoll über INT E0h 34h. Die Box der 5.x
(RBOX) hat diesen Aufruf nicht, dort bräuchte es einen eigenen Weg. Für
sich nützlich: Strg+C bricht `DosSleep` im Stub ab (`stub/fapidos.c`).

(347) erledigt 31.12.2026 (5.9, ohne `EXEC` und Übersetzung) – CMD: Verlauf mit Suche, Klammerblöcke, `IF … ELSE`,
`CALL :Marke`, `EXIT /B`, `%~`, `2>` (main a4cd2eb2, 6.9): `apps/task_cmd.c`,
`apps/task_cmdhelp.c`, build.sh (`cmdhelp`, Stapel 4 KB), Übersetzung;
übersetzt mit `-2`, braucht keinen neuen Kernelaufruf. Prüfung
`tests/durchsicht/cmd/stapel.sh`.

(348) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht Bildschirm, Lader, Start
(main „Teil 15“): `img_read`/`ifs_close` in `load_image` und im NE-Lader, `NEDEP` 16,
Tabulatoren in der CONFIG.SYS, `TITLE` im Vollbild, `hpfsboot.asm`, `bc_full`
(Schreibcache höchstens halb ungeschrieben). PnP und FAT32 gibt es hier nicht.

(349) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht CMD, EDIT, FM, LESS, MSD
(main „Teil 16“): `nl_make`/`nl_next`, `b_arg`, `sw_split`, `key_in` in task_cmd.c, `op_keep` in
task_fm.c, `copy_sel` in task_edit.c, `DosFindEntry` überall mit `FAPI_FAILED`, `split_cmd`.

(350) erledigt 30.12.2026 (auch 5.8.1) – Aufklappliste „Laufwerke“ in Word 6
(main b84a8766): SCROLLBAR nimmt den Fokus nur mit WS_TABSTOP, `child_at`
übergeht gesperrte Kinder, `pop_click` (`gui/user.c`, `gui/user2.c`).

(351) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht SETUP, FDISK, SYS, BACKUP (main
„Teil 17“): `fat_end`/`FAT_MAX`, `MBR_LEN` in partlib.c und task_cfdisk.c, `mb()` 32 Bit, `same_label` in
task_fdisk.c, `/V:"…"` in task_format.c, Lesefehler und Schalter in task_backup.c.

(352) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht Packprogramme (main „Teil 18“):
`flist.c`, `rderr` je Packer, `restore` in task_zip.c, `dbase`/`NPROB` in lzma.c, `blind` in
task_packdisk.c, lzpack.c, `FAPI_BUFRESET` in stub/fapidos.c.

(353) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht Netz (main „Teil 19“):
`nd_prefix`, `pg_new`, `dns_t`, FINW2/Fenster in tcp.h, `apps/urlrel.h`, `pb`/`OH_FILE` in
task_ftp.c, `hpool` in task_curl.c, `fbuf` in task_firewall.c.
(354) erledigt 31.12.2026 (5.9) – Farbschema „Redmond“ (Fortsetzung main 049d41e8: Menüs/Dialoge folgen dem Schema, Vorgabe „AT-DOS“ mit demselben Blau, `ctl_def`/`face_br`/`GetSysColorBrush` in gui/desk.c; zuerst main
6d069333, 30.12.2026): task_control.c, `c2k`/`C2K_FACE` in gui/gdi.c, `desk_paint` in gui/desk.c.

(355) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht Registry/SMB (main „Teil 20“):
`wsave`, `lsend`, `lalias` in task_smbcli.c, `apps/utf.c` (neu), `cat_q` in task_net.c,
regsrv/regcli, `sk_slot` in net/tcp.h. Nur hier: `kf_ufs_in`, `seg_srv` (kernel.c),
`ufs_busy` (ufs.c), FAPI_CLOSE eines Sockets ohne Kernelsperre.
(356) erledigt 30.12.2026 (auch 5.8.1) – Pfade über 127 Zeichen aus dem Dateimanager
öffnen (main 1cd16307): `we_args` in gui/krnl.c, Dateinamen in voller Länge in MCI
und Zubehör.

(357) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht GDI (main „Teil 21“): gdi.c, g16x.c,
pal.c, `FrameRect` in user.c, `SELECTOBJECT16` in ordinals.txt; Messreihe R_GD2 nur auf main.

(358) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht Fenster, Menüs, Textfelder, Dialoge
(main „Teil 22“): user.c, user2.c, u16x.c, menu.c, edit.c, dlg.c, combo.c; Messreihe R_US2 nur auf main.
(359) erledigt 31.12.2026 (5.9) – Build-Nummer im
  Info-Fenster hinter der Version (main eed5208, `gui/about.c`, eine Zeile;
  `atver.h` -> `version.h`).
(360) erledigt 30.12.2026 (auch 5.8.1) – Datei-Manager: Strg+Alt+Buchstabe öffnete
  zugleich ein Menü (main 78a91b48).
(361) erledigt 31.12.2026 (5.9) – Datei-Manager: Dateisystem in
  der Stammzeile des Baums wie NT (main „Dateisystem in der Stammzeile“, `fs_name`).
(366) erledigt 31.12.2026 (5.9, benannte Pipe statt Thread) – Datei-Manager: Dialog
  „Datenträger formatieren“ wie NT (main 5386f39e, `cmd_format`).
(360) erledigt 31.12.2026 (5.9) – Ablage als
  FAPI-Programm (main 10c1295d: `gui/clipvw.c`, `apps/task_clipbrd.c`,
  sechs Aufrufe in `apps/guiclip.c`, `gui/clipbrd/` entfällt; 286-Code).
(361) erledigt 30.12.2026 (auch 5.8.1) – `bmp_dibp` in `gui/clipbd.c`:
  Bild mit 256 Farben als CF_DIB mit der Palette der Ablage (main 10c1295d).
(364) erledigt 30.12.2026 (auch 5.8.1) – `px_kill` in `gui/gsrv.c`: WinExec wartet nicht
  mehr 5 s auf ein Programm, das ohne Fenster endet.
(362) erledigt 30.12.2026 (auch 5.8.1) – Leerzeichen im Programmpfad, Umlaute in der
  Befehlszeile von GUI.EXE (main 17aa6137): gui/main.c, krnl.c, gsrv.c.
(363) offen (neue Funktion, nur auf Wort des Nutzers) – grafische FAPI-Programme
  starten aus CMD die Oberfläche mit (main b6a97063: `FX_FLAG_GUITEXT`,
  `mkfx --text`); braucht `run_win`/`GQ_EXEC` aus 6.8, das hier fehlt.
(365) erledigt 31.12.2026 (5.9) – Reversi und
  Minesweeper als FAPI-Programme, deutsch (main 0108e1f9: `apps/othello.c`,
  `task_reversi.c`, `task_winmine.c`, `acc_rnd` in `acc.c`, `tools/mkmines.py`,
  `nls/en/`, build.sh; mit `-2` übersetzt, dort ungeprüft).

(367) erledigt 30.12.2026 (auch 5.8.1) – Durchsicht Win16-Kernel, Lader, Zwischenablage,
DDE, Registrierung (main „Teil 23“): krnl.c, w16ldr.c, k16x.c, gsrv.c, reg.c, clipbd.c, ddeml.c, neload.c;
Messreihe R_KR2 und WIN.INI [Compatibility] nur auf main.
(368) erledigt 31.12.2026 (5.9) – Registrierungs-Editor in der
  Gruppe „Verwaltung“ mit eigenem Symbol (main b762bd47: `tools/mkicons.py`,
  `icons_of` in build.sh, `apps/task_progman.c`, `gui/ddeprog.c`, `nls/en/`).
(369) erledigt 31.12.2026 (auch 5.8.1) – Eingabetaste bei verkleinerter Gruppe startete ein
  Programm der vorher aktiven (main b0014cfb: `mdi_foc` in `gui/mdi.c`, `sel_of` in PROGMAN).

(370) erledigt 31.12.2026 (auch 5.8.1) – Durchsicht Schriften, Drucken, Standarddialoge
(main „Teil 24“): commdlg.c (jetzt gleich main), print.c (hier ohne Druckmodule: `job_set`,
`ps_dev`), ttf.c, gdi.c, krnl.c; Messreihe R_PR2 nur auf main.

(371) erledigt 31.12.2026 (auch 5.8.1) – Durchsicht OLE 2 (main „Teil 25“): stg.c, ole2.c,
oleadv.c, oleclip.c, oledh.c, olemon.c, olereg.c, olerpc.c, odisp.c, otlb.c; dabei
IEnumMoniker aus (258) und `GlobalSize` eines freigegebenen Blocks = 0 (krnl.c) mitgenommen;
`OleCreateStaticFromData` und der Paket-Rückfall aus (259) bleiben auf main. Soll zu R_OL2 nur dort.

(372) erledigt 31.12.2026 (auch 5.8.1) – Durchsicht Multimedia und WinSock (main „Teil 26“): mmsystem.c,
mmmidi.c, mmio.c, mm16x.c, mci.c, avi.c, msvideo.c, wsock.c, task_play.c; je Art darf mehr als eine WAV-/MIDI-Datei offen sein,
von AVI weiter nur eine. Messreihe R_MM nur auf main, hier 402 gleich, 0 ungeklärt; waveIn bleibt ohne Threads aus.

(373) erledigt 31.12.2026: OS/2-Schicht (Durchsicht Teil 28), nur was es hier gibt; Threads, `DosCopy`, Named Pipes und `VioPopUp` fehlen auf 5.x weiter. (374) erledigt 31.12.2026: Programme der Oberfläche (Durchsicht Teil 29): WINFILE, PROGMAN, WINHELP, WRITE, TASKMGR, `gui/ddeprog.c`. (375) erledigt 31.12.2026: übriges Zubehör der Oberfläche (Durchsicht Teil 30): Systemsteuerung, NOTEPAD, CALC, PRINTMAN/`printq.h`, SOUNDREC, SOL, RECORDER, `osfree/`. (376) erledigt 31.12.2026: kleine Werkzeuge (Durchsicht Teil 31): `same`/`same_full` in util, UNDELETE, AT, SFTP, HEXEDIT u. a., `stub/fapidos.c`. **Fehlerbehebungen aus 6.8 sind bis (306) übernommen** (28.12.2026; bis (377) erledigt 31.12.2026: Cremetöne bei 256 Farben (`rgb2c_calc` in `gui/gdi.c`, main c4146846). Nicht nötig: main 007d9c86 (Auslagerungsdatei auf ext3), hier gibt es kein ext.
(292) = main ed91b7df am 27.12.2026). Was darüber „offen“ heißt, sind neue Funktionen oder Tempo
und kommt nur auf Wort des Nutzers; beim nächsten Durchgang ab (307)
weiterlesen. Prüfung: die Prüfprogramme von `main` (`gui/demo`) mit dessen
Sollwerten auf 5.x laufen lassen; R_KRNL endet dort mit einer
Schutzverletzung (Selektor 0020h, eine Funktion der 6.8), Meldung bestätigen.

(378) vorgemerkt für die **5.10**, nicht früher (entschieden am 31.12.2026; die 5.9
bekommt vorher sinnvolle Funktionen aus der 6.9): `DosGetModName(0, b)` nennt auch
FX-Programmen ihren eigenen Pfad (main 45e6e2f7: `fx_setpath`/`ne_modname` in
`kernel/neload.c`, `start_fx`; hier gibt es keinen Taskbereich `TD_PATH`, der Pfad
braucht ein eigenes Kernelsegment wie `NEX()`).

(379) erledigt 31.12.2026 (5.9) (kleine Fehlerbehebung) – `DosWrite` auf eine nur zum Lesen geöffnete
Datei meldet FAPI_ERR_WRITE statt FAPI_ERROR (main be711b8a: `FAPI_WRITE` in kernel.c,
dazu der Prüffall und die Referenz zu `DosGetEnv`); in 5.8.1 und 6.8.2 noch so.

(380) erledigt 31.12.2026 (5.9, auch `5.8`) – Löschen auf verschlüsselten Netzlaufwerken
(main 59bc9e5d: `setinfo` in task_smbcli.c).
(381) erledigt 31.12.2026 (5.9) – Lautstärken merken (main b6e09195, `include/mixini.h`).
(382) offen (auch 5.8 und `main`) – nach Alt+Druck bleibt die Menüleiste aktiv: die Tastatur
schickt B8 38 54 … D4 B8 38, das erste B8 sieht aus wie ein einzelnes Alt (`alt_only` in
kernel/kbd.c). Eine Sperre nur nach dem Loslassen von Druck reicht nicht; das einzelne Alt
müsste zwei Takte warten, ob 38 54 folgt.

(383) erledigt (31.12.2026, auch auf Zweig 5.9; offen in 5.8 und 6.8) – Anordnung der Gruppensymbole im Programm-Manager behalten
(main 2cc30878: `ArrangeIconicWindows` in gui/user.c nach der Lage, `ico_*` in
task_progman.c, zwei Felder mehr in `[Gruppen]`; 286-tauglicher Code).

(384) erledigt (31.12.2026, auch auf Zweig 5.9; in 5.8 seit 534e5ba3) – CD beim Nachladen entfernt beendet nicht mehr die ganze
Oberfläche (main c90ad2e9: `np_fail` in gui/krnl.c, `np_load` in gui/w16ldr.c, `mm_isthr` in
gui/mmsystem.c; 286-tauglicher Code, Kontextkonflikte in krnl.c und w16ldr.c wegen `ingui`).
(385) erledigt 31.12.2026 (nur 5.x, nicht 5.9) – Textprogramme nach `\DOS\COMMAND` (main d7218851,
`docs/WERKZEUGE.md` „Textprogramme“): `tools/comdir.py`, `apps/cmddir.h`, SETUP `fix_paths`, dazu
`RBOX.EXE` und der Suchpfad der Kompatibilitätsbox. `EXPAND.EXE` liegt jetzt auf Diskette 6.
(386) erledigt 01.01.2027 (5.10; offen: auch 5.8, 5.9 und 6.8) – Setup-CD: Platte mit aktiver Partition, aber ohne
Startcode (MBR oder Startsektor leer) gilt als nicht startfähig, vorher Sprung in Nullen nach
5 s ohne Taste (main 03539101, `hd_check` in boot/cdboot.asm; Datei hier gleich, 286-Code).
(387) erledigt 01.01.2027 (5.10; offen: auch 5.8 und 6.8) – Systemfeld von Dokumentfenstern wie Windows 3.1: kurzer
Strich, `OBM_CLOSE` flach, Bitmaps in der Menüzeile bündig am Rand (main 92f5ee47,
`ui_sysbar`/`ui_updown`/`bar_item` in gui/menu.c, gui/user.c; 286-tauglicher Code).
(388) erledigt 01.01.2027 (5.10; nur Tempo, nicht in 5.8) – Öffnen auf CD durchsucht nicht mehr den ganzen
Platten-Cache nach Disketten (main f76cc2b5, `mod_mount_` in kernel/modfs.c, B33 in
`docs/OPTIMIERUNG.md` dort; 286-tauglich). `cd_size` und `PG_LIN` von dort gibt es hier nicht.
(389) erledigt (31.12.2026, auch auf Zweig 5.9), **Absturz** (in 5.8 seit 918709fa; seit „Teil 23“, also auch in v5.8.1) – `OpenFile` mit
`OF_REOPEN` und Name NULL liest über den Selektor 0: #GP im Lernprogramm von Excel 5 und
Word 6 („PLAY“, erster Start nach dem Setup), QEMU zeigt es nicht (main 8287292c, eine Zeile
in gui/krnl.c, dazu Prüfwerte in R_KR2; 286-tauglicher Code).
(390) erledigt 01.01.2027 (5.10; offen: auch 5.8 und 6.8) – Symbol-Felder in Dialogen wie Windows 3.1: Nummer eines
Systemsymbols in der Vorlage, immer 32 x 32 (main cb597615, `ic_size` in gui/dlg.c,
`LoadIcon` in gui/icon.c, Prüfwerte in R_DLG; 286-tauglicher Code;
nur zusammen mit main cf691792, sonst ist das 64 x 64 große Zeichen im Info-Fenster
abgeschnitten).
(391) erledigt 01.01.2027 (5.10): Rechner ohne den Menüpunkt „Punkt vor
Strich“, er rechnet immer so (`main` 5b98583, `apps/task_calc.c`, Hilfe, `nls/`).
(392) erledigt 01.01.2027 (5.10; nur Tempo, nicht in 5.8) – Suche nach freiem Platz überspringt Belegtes
am Stück, spürbar bei jedem Schreiben kleiner Dateien auf einer vollen Platte (main e6290ae7,
`fat_belegt` in kernel/fat.c, B33; 286-tauglich, hier zählt nur der FAT16-Teil).
(393) erledigt 01.01.2027 (5.10; offen: auch 5.8 und 6.8) – `AddFontResource` nimmt eine .FOT auch unter anderem
Dateinamen (Zierschrift im Setup von Access 2.0; main 1ea2ad85, gui/ttf.c, gui/gdi.c; 286-tauglicher Code).
(394) entfällt auf 5.x und 5.8, solange `vbe12.c` nur 256-Farben-Modi meldet (in QEMU und auf `mr286` mit ET4000/W32i ohne Fehler, 31.12.2026; offen in 6.8) – nach dem Wechsel der Farbtiefe zur Laufzeit gilt die gemerkte
DIB-Farbtabelle nicht mehr, sonst falsche Farben in Symbolen bis zum Neustart (main 4f33e47e,
`dh_gen++` in `gdi_mode`, gui/gdi.c; 286-tauglicher Code).
(395) offen (nicht in 5.8) – HPFS bis 64 GB statt 32 GB (FORMAT, CHKDSK, UGROW, SETUP) und freier
Platz schneller gezählt (main 8d9787fc, apps/uhpfs*, apps/ugrow_hpfs.c, `count_free` in ifs/hpfs.c;
286-tauglicher Code, braucht bei 64 GB 16 MB Speicher; Vorauslesen `rd_n` prüfen).
(396) erledigt 31.12.2026 (5.x und 5.9) – `AHCI.SYS`, `E1000.SYS`, PCI im Kernel, geteilte
Interrupts, 256 Farben über linearen Bildspeicher (VBE 2.0) in virtuellen Maschinen. Frühere
Einträge „5.x kennt kein PCI“ gelten damit nur noch für den 286; andere PCI-Treiber von `main`
nur auf Wunsch übernehmen. `REPLACE.EXE` liegt jetzt auf Diskette 6.
Dazu `PCNET.SYS`, `ES137X.SYS` (mit `audlib.h`) und das Vorauslesen bis zum CD-Ende (`cd_end`
in kernel/blkmnt.c, offen auf 5.8), außerdem `MPTSCSI.SYS` (mit `scsihull.h`, `scsilib.h`)
und die Treibersuche bei umgehängter Startplatte (`pre_alt` in preload.c, `boot_disk` in blkmnt.c).
(397) erledigt 31.12.2026 (5.x und 5.9, offen in 5.8, eigener Fehler der 5.x) – Hänger mit vollen 16 MB:
`kl_lo` in kernel/mem.c lief über, dazu `seg_compact` (`docs/VERSIONEN.md` „Hänger mit vollen 16 MB“).
(398) erledigt 31.12.2026 (5.x und 5.9, offen in 5.8 und 6.8) – HPFS nach hartem Ausschalten beschädigt
und trotzdem „sauber“: Marke sofort schreiben (main 9b21529c, `mod_state` in kernel/modfs.c, SETUP).
(399) erledigt 31.12.2026 (5.x, 5.9, main und 6.9, offen in 5.8 und 6.8) – PROJECTR (Kurzübersicht von
PowerPoint 4) stürzte ab: WM_ACTIVATEAPP nur beim Wechsel des Programms (`docs/VERSIONEN.md`).
(400) erledigt 31.12.2026 (5.x, 5.9, main und 6.9, offen in 5.8 und 6.8) – Desktop wurde bei
PowerPoint 4 mit 256 Farben gelbgrün: `desk_chg` in `gui/user2.c` (`docs/VERSIONEN.md`).
(401) erledigt 31.12.2026 (5.x, 5.9 und main, offen in 5.8, 6.8 und 6.9) – PowerPoint 4 meldete nach
der Kurzübersicht, es habe sie nicht starten können: `act_flush` am Ende von `WinExec` (`docs/VERSIONEN.md`).
(402) erledigt 31.12.2026 (5.x, 5.9 und main, offen in 5.8, 6.8 und 6.9) – Desktop blitzte beim Öffnen von PowerPoint 4 mit
256 Farben kurz falsch auf: zieht jetzt vor dem Laden des DAC um (`desk_slot`, `desk_to`, `desk_move`, `flush_now`).
(403) 31.12.2026 (main c3e989af, entfällt auf 5.x: kein DEVMGR; offen in 6.8 und 6.9) – Geräte-Manager: SCSI-/SAS-Controller ohne
Laufwerk ist kein fehlender Treiber (`read_cfg` in `apps/task_devmgr.c`), `SETUP /HW` ohne Neustartfrage (`LN_NODEV`).
(404) 31.12.2026 (main 7c806e97, `clip_win` erledigt 01.01.2027 auf 5.x, `mou_held` entfällt ohne USB-Maus; offen in 5.9, 5.8, 6.8 und 6.9) – Maus: PS/2 und USB zugleich, die eine
  hob das Halten der Taste auf der anderen auf (`mou_held` in vio.c, `mbtns` in usbhid.c); `clip_win` in
  gui/gdi.c: Bildschirm (h = 0) nie aus dem Merker, sonst Striche beim Ziehen. DH_MOUABS gibt es auf 5.x nicht.
(405) 01.01.2027 (main b5bed2a0, erledigt 01.01.2027 auf 5.x; offen in 5.9, 5.8, 6.8 und 6.9) – Lesen von Netzlaufwerken bis siebenmal so
  schnell: großes TCP-Fenster in eigenem Segment (`net/sock.h`, `tcp.h`), READ voraus in SMBCLI, 16-KB-Abruf in
  `kernel/ufs.c`, `chip/e1000.h` mit 24 Empfangspuffern (Kern, auch für 7.x). SMBCLI-DGROUP und Diskettenplatz prüfen.
(406) 01.01.2027 (main b464c2b9, erledigt 01.01.2027 auf 5.x; offen in 5.9, 5.8, 6.8 und 6.9) – Schreiben auf Netzlaufwerke voraus: SMBCLI `w_put`/`w_push`,
  `UFSOP_SYNC`, `UFS_LAZY`/`UFS_LOST`, `werr_net` in `kernel/werr.c`, COPY wertet `DosClose` aus. Nur zusammen übernehmen.
  Auf 5.x dazu: SMBCLI mit `crypt286.asm` und `cr_pause` (wer dort länger rechnet, muss alle paar KB einen
  FAPI-Aufruf machen, sonst steht TCPIP.SYS), `DH_PAGES` nur mit BX = 2. SMBCLI hat noch 458 Byte Daten frei.
  Offen: mit 2 MB bleibt das Kopieren stehen, wenn Dienste mehrerer Netzlaufwerke ausgelagert sind (alt).
(407) 01.01.2027 (main 460376fb, offen wie 405) – Fensterskalierung, 256-KB-Ringe, zwölf Aufträge (auf dem 286 nur mit
  viel Speicher sinnvoll), Prüfsumme und ACKs je Schub, `chip/e1000.h` mit `mem2`/`E1K_ITR` (Kern, auch für 7.x).
  Fehlerbehebung für alle Zweige (erledigt 01.01.2027 auf 5.x): `line` in den Netzkartentreibern (`nethull.h`, `nethullp.h`, `rtl8139.c`, `e100.c`)
  war zu kurz, mit `/NOIRQ` überschrieb die Startmeldung fremde Variablen.
(408) 01.01.2027 (main 23cb7079, offen in 5.x und 5.9) – Dateien über 4 GB vom Netzlaufwerk lesen: `FAPI_SEEKL` 78h
  (`DosSetFilePtrL`), `posh` in der Dateitabelle, `of_read`/`of_seek` in `kernel/oflist.c`, `n` in UFSOP_OPEN/READ,
  `ra_hi` in SMBCLI. Auf dem 286 nur für die gleiche FAPI nützlich; Schreiben an der 4-GB-Grenze prüfen (`u_write`).
(409) 01.01.2027 (main d0f057ff, erledigt 01.01.2027 auf 5.x; offen in 5.9, 5.8, 6.5 bis 6.9) – SETUP und SYS überschrieben beim Aktualisieren
  eigene FIREWALL.INI, DOSBOX.INI, LINUX.MAC (6.x auch HOSTS, CONFIG.SYS der Box): `apps/keepcfg.h`, `tools/keepcheck.py`.
  Die CRCs der 5.x-Fassungen stehen schon darin; HOSTS und die zwei CONFIG-Dateien gibt es auf 5.x nicht (Tabelle kürzen).
(410) 01.01.2027 (main 360d4a49, 530cfc35, offen wie 405, für die 5.10 vorgemerkt) – Netz weiter, nach 405 bis 407:
  TCP mit SACK (`struct oo` in `net/sock.h`, `tcp.h`), Ringe wachsen auch mit Daten darin (`tx_grow`, `rx_grow`), Vorauslesen an
  vier Stellen (`rs[]` in SMBCLI), `chip/e1000.h` mit `memx` und seltenerem RDT (Kern, auch für 7.x), crypto ohne X25519/RSA
  für SMBCLI (`NO_PK`, spart Platz). DIR mit echter Größe über 4 GB (`size2`, `put_num2` in CMD, braucht 408), FM und
  Datei-Manager „> 4 GB“ (braucht nichts). Statuszeile
  des Datei-Managers bei großen Platten (`add_kb`, main 6c65947f, braucht nichts). `NKSEG` ist hier 40: mit drei Netzlaufwerken prüfen, ob es reicht.
  Geht hier nicht: 512-/256-KB-Ringe und 28 Aufträge (ab 64 MB frei, der 286 hat höchstens 16 MB, also Ringe bis
  48 KB), AES-NI/PCLMULQDQ samt 005cc012 (`crypt386.asm` gibt es hier nicht), CPUINFO (kein PROCFS). `run_pref` in
  `rq_go` gibt es hier nicht: 5.x ist kooperativ und geht reihum; erst messen, ob das Lesen neben einem rechnenden
  Programm leidet.
(411) 01.01.2027 – geprüft, nichts zu übernehmen: main bd1f4dbf und abc21927 (HD-/UHD-Filme, Leser über 4 GB, HEVC mit
  SSE4.1: 32-Bit-Codecs, Medien-Bibliothek mit Threads), 01295726 und 8273e8f3 (32-Bit-Fenster bis 512 MB, Absturz eines
  Programms mit mehreren Threads), 7555d735 (`SSHD /ON`, SSH-Server nur 6.x).
(412) 01.01.2027 (main aa664e1a, 16-KB-Stücke in `COPY` und `copy_file` erledigt 01.01.2027 auf 5.x; Rest offen wie 405/410) – weniger CPU-Last beim Kopieren übers Netz:
  16-KB-Stücke in `COPY` (task_cmd.c `copy_one`) und `copy_file` (util.c `COPY_GROSS`, `utilgr.o` in build.sh für XCOPY,
  MOVE, FM, WINFILE) sind 286-Code und helfen auch hier; `NF_CORK`/`NC_CORK` (net.h, nethull.h, tcpip.c `tx_cork`/
  `tx_uncork`) und `chip/e1000.h` (gemeinsamer Kern, 64 Sendepuffer, `inl`, `E1K_ITR`) zusammen übernehmen; `irq_common` in
  start.asm liest den Zeitgeber nur einmal je Takt (`ent_t`). Nicht: 1-MB-Fenster, 60 Aufträge (`HU_N`, `RA_N`).
(413) 01.01.2027 (main 4db1b2b, für die 5.10 vorgemerkt) – Plattenaufträge bis 32 KB (`DRV_BIGCNT` in `lba` bei `DRV_INIT`,
  `big_buf`/`ra_max` in cdra.c, `fat_read`): nur mit den Treibern der VMs und ab 16 MB RAM, hier also kaum von Nutzen. Klein
  und 286-tauglich ist der andere Teil: VIOBLK, VIOSCSI und AHCI melden `DRV_CNT_WMULTI` (schrieben jeden Sektor
  einzeln), soweit es sie hier gibt, und `HPFS.IFS` fragt beim Vorauslesen nach 4 statt 16 Sektoren wieder an.
  Nachtrag (main b70c767 IDE, bbfb88d HPFS): IDE.SYS mit 64 Sektoren je Befehl (kleine Änderung in `xfer`) und Vorauslesen für
  HPFS (`seq_ra` in modfs.c, `n` in `IFSM_READ`). Lohnt auch hier ab 16 MB: auf derselben IDE-Platte kopieren 18 % (386DX/40, PIO)
  bis 53 % (P3B-F, DMA) kürzer, weil der Kopf seltener springt; braucht dann auch `big_buf` in cdra.c.
(414) 01.01.2027 (main a5d6f50e) – AHCI.SYS: BIOS-Übergabe, CLO, Chip-Sonderfälle (JMicron, ULi, Marvell, VT8251), leere Anschlüsse gemeinsam
  abwarten (VMware 3 s); IDE.SYS: Platten mit fehlerhafter DMA per PIO (`drivers/chip/atabad.h`, 286-tauglich); `FDISK /?`.
(415) 01.01.2027 (main a7b597b1) – NCR8XX und AIC7XXX schreiben mehrere Sektoren je Auftrag (`DRV_CNT_WMULTI`): auf derselben Platte
  kopieren viermal so schnell, lohnt auch ohne (413); dazu 32 KB je Auftrag bei AHA154X, AIC7XXX, BUSLOGIC, NCR8XX (braucht (413)).
(416) 01.01.2027 (main 13eeb0df) – Wechselplatten (USB-Sticks, ZIP): FAT schreibt ganze Sektoren eines Aufrufs am Stück statt
  einzeln (`rem_write` in cdra.c, `kf_rem_write`, `fat_write`), weiter sofort; 4- bis 7-mal so schnell, lohnt auch ohne (413).
  `USBSTOR.SYS` mit 32 KB (braucht (413)) geht an heiklen Geräten auf 16 Sektoren zurück.
(417) 01.01.2027 (main 91d5000b) – `FORMAT` ohne `/Q`, `CHKDSK /R`: `dasd_read` in cdra.c liest ein ganzes Laufwerk voraus (braucht (413)),
  nach einem Fehler in dem Stück nur noch einzeln (`bad_dev` in `hd_ra`). Prüfung `tests/durchsicht/platte/format.sh`.
(418) 01.01.2027 (main f17fb625) – **Fehlerbehebungen in TCPIP.SYS** (Längenprüfung ohne Überlauf, Bruchstücke, unmögliche ACKs,
  zweites FIN, Nachlauf begrenzt), auch für 5.9.1: betrifft 5.8, 5.9 und 5.x gleich; SACK-Teile gibt es hier nicht. Erledigt am 01.01.2027 auf `5.x` und `5.9`.
(419) vorgemerkt für die **5.10** als Abschluss (entschieden am 01.01.2027, `docs/VERSIONEN.md` „Abschluss“) – Treiber für
  virtuelle Maschinen ab dem 386 aus `6.x`: PVSCSI (cc1e4584), NVME (4ea13454, eae11315), VMXNET3 (cc286e68, 22c11db3),
  XHCI (45819b92) mit USB-DDI (120), USBD, USBHID, USBSTOR, dazu `mou_held` (404). VMSVGA (49009ece, b9dde88e) mit VMware-Maus
  (`chip/vmmouse.h`, `DH_MOUABS`): erst prüfen, ob es mit 256 Farben geht, und das Ergebnis melden. Ein echter 286 darf
  dadurch keinen Speicher verlieren. `NKSEG` (40) und die IRQ- und Treiberplätze vorher nachsehen.

Zweige und Freigaben (Verlauf in `docs/VERSIONEN.md`): `5.0` … `5.5`
(und `5.3.1`/`5.3.2`) halten die freigegebenen Stände fest, ein Push
dorthin baut per CI das Release `vX.Y` mit `--latest=false` („neueste“
gehört der 6.x-Linie auf `main`). Vor einer Freigabe baut ein Push auf
den Zweig die Testfassung `test-X.Y`. `5.x` = Weiterarbeit, die CI
veröffentlicht dort die Vorabversion `v5.x`. Fehlerbehebungen auf dem
Freigabezweig und `5.x`. Build-Nummer fest 240 + Commits seit 5.0.

5.6 (Rückport aus 6.5, Auftrag des Nutzers, 01.12.2026; Stand und
Schritte in `docs/VERSIONEN.md`): KTEXT3, LDTs am Stück (512 Einträge,
unter 3 MB 256, vor dem 17.12.2026 unter 3,5 MB 64), IPC (Semaphoren, gemeinsame Segmente, Named Pipes,
`PR(t)` = t, keine Threads), NE-Lader, FAPI 66h, GUI mit Win16 und den
eigenen Programmen (ET4000/Cirrus 256 Farben). Zur Prüfung als
`test-5.6`.

Rückports von `main` (Wunsch des Nutzers): was aus 6.x kommt, auf den
286 umsetzen – Segmente statt Seiten, keine V86-Boxen (DOS-Programme in
der Kompatibilitätsbox, `docs/KOMPATBOX.md`), kein 32-Bit-Code. Nach
Fertigstellung der GUI auf `main` folgt der nächste Rückport (Merkliste
unten). Die CLAUDE.md von `main` hat für 6.x eigene Regeln – nicht
mischen.

README aktuell halten (Wunsch des Nutzers): jede Neuerung gleich im
README („Was läuft“, FAPI-Tabelle, Meilenstein in der Überschrift)
nachtragen, im selben Commit.

## Regeln auf 5.x

- **Alles 16 Bit.** Kein 32-Bit-Code, kein Flat Memory – das kommt erst mit DOS 7.0.
- **Nur 286-Befehle.** NASM-Dateien beginnen mit `cpu 286`, Watcom baut mit `-2`.
  Keine 386-Präfixe (66h/67h), kein Paging, kein V86.
  Ausnahme seit 31.12.2026 (gewünscht, für virtuelle Maschinen): PCI
  (`kernel/pci.c`), `AHCI.SYS`, `E1000.SYS` und linearer Bildspeicher, einzelne
  Befehle mit 66h nur hinter `cpu_386` bzw. nach gefundenem PCI-Gerät. Sie müssen
  die oberen Registerhälften erhalten (der Kernel sichert sie nicht),
  `docs/TREIBER.md` „Virtuelle Maschinen“.
- **Protected Mode, segmentiert**, Adressraum bis 16 MB.
- **Kooperatives Multitasking.** Kein präemptiver Scheduler vor DOS 6.0.
- **FAPI ist der einzige Weg zur Hardware.** Anwendungen laufen in Ring 3 mit
  IOPL 0 und haben keine Selektoren auf Hardware-Speicher. Nur der Kernel
  spricht Hardware an. Nie eine Abkürzung an der FAPI vorbei einbauen.
- **IFS** (Installable File System) ist Teil der FAPI-Architektur. FAT12/16
  steckt wie bei OS/2 fest im Kernel; weitere Dateisysteme (ISO 9660, das
  DOS-6.0-Dateisystem) kommen als nachladbare `.IFS`-Treiber.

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
  Diskette); `\DOS\COMMAND` Textprogramme (seit 5.10; build.sh ordnet
  sie über `tools/comdir.py` am fertigen Programm zu, eigene Aufrufe nennen
  `X:\DOS\COMMAND\NAME.EXE`); `\DOS` Programme der Oberfläche;
  `\DOS\SYSTEM` was das System
  nachlädt (Treiber, IFS, `U*.EXE` für CHKDSK, `.KBL`); `\DEMO` TASKA–C.
  `build.sh`: `FILES`, `DOSFILES`, `SYSFILES`, `DEMOFILES`. `load_driver()`
  und `KEYB` fallen bei reinem Dateinamen auf `\DOS\SYSTEM`, dann `\DOS`
  zurück; CHKDSK sucht `U*.EXE` fest in `\DOS\SYSTEM` des Startlaufwerks,
  erst danach im PATH. Standard-PATH `X:\DOS\COMMAND;X:\DOS;X:\`,
  Box `X:\DOS\MDOS;X:\DOS\COMMAND`. `ATSYS` kopiert die
  Unterverzeichnisse aus der Tabelle `subdirs` (Eltern zuerst).
- `tools/atsys.asm` – `ATSYS.COM` für MS-DOS (wie SYS); `tools/sysboot.py`
  macht dasselbe für Abbilder beim Bauen
- `kernel/` – `start.asm` (Einstieg, Gate, ISRs, CPU-Hilfsroutinen), `kernel.c`,
  `mem.c` (physische Speicherverwaltung, Bitmap in 256-Byte-Einheiten),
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
  (`struct ifs_file`, `ifs_dirent`, `ifs_req`; seit 14.12.2026 wie main
  mit 32-Bit-Feldern und schreibenden Befehlen). Im Kernel überbrückt
  `mod_driver` (`kernel/modfs.c`, KTEXT3; kernel.c nur `kt_modreq`) die
  `struct ifs_driver`-Aufrufe zum Modul, alle Befehle auch schreibend.
  IFS-Module sind seit 14.12.2026 FX 2 wie auf main (`dcrt0.asm -DFX2`,
  `format dos`): Code in eigenem Speicher (`drv[].cunit/ccnt`), CS ≠
  DS-Basis, nichts über CS lesen;
  `cd_drives()` gibt CD-Einheiten (bsize 2048) nach `CONFIG.SYS` Buchstaben.
- `CONFIG.SYS` – `DEVICE=` lädt Treiber, `IFS=` Dateisystem-Module (beides
  wird beim Plattenstart vorgeladen)
  **Jeder neue Treiber/IFS gehört in `tools/treiber.def`** (seit
  15.12.2026 wie main: Erklärung, Zeile, Klasse, Erkennung; `tools/mkhw.py`
  erzeugt beim Bauen die volle CONFIG.SYS, `\DOS\CONFIG.TXT` und
  `\DOS\SYSTEM\HW.LST`) – nie direkt in die CONFIG.SYS des Repositorys,
  die nur Marken `REM @TREIBER x@` hat (mkhw.py bricht bei Treiberzeilen
  dort ab). Diskette 1: nach SETUP mit Erkennung 15,8 KB frei (15.12.2026).
- `apps/task_cmd.c` – `CMD.EXE`, der Befehlsinterpreter (früher
  `COMMAND.EXE`; umbenannt wie bei OS/2 und NT – Wunsch des Nutzers –, damit
  er nicht mit `COMMAND.COM` verwechselt wird; steht in einer alten
  CONFIG.SYS noch `PROTSHELL=COMMAND.EXE`, nimmt der Kernel `CMD.EXE /P`), mit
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
  Partitionstabellen nur über `partlib.c` (FDISK und CFDISK, 23.12.2026,
  `docs/WERKZEUGE.md` „CFDISK“).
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
- `NTASK` ist 14 (5.9, 31.12.2026, `docs/VERSIONEN.md` „Programmplätze“),
  höchstens 16 (`fpu_used`). Beim Ändern nachziehen: KCODE2/KCODE3 (kern.h,
  build.sh), `MEMMAP_SEL` (mem.h), `NP`/`NT` in `apps/proc.h` und task_taskmgr.c,
  DGROUP des Kernels (31.12.2026 noch 490 Byte frei), jedes Segment mit Platz je Task (`kseg_alloc` legt über
  64 KB still nichts an). Verzeichnis, Argumente und 287-Zustand je Task
  liegen in `subst_sel` (`TX()`), nicht in DGROUP.
- Jeder Task hat eine eigene LDT: Eintrag 0 Code, 1 Daten/Stack, ab 2 per
  `DosAllocSeg`. Seit 24.12.2026 wächst sie: Zahl der Einträge ist
  `LDTN(t)` (nie `NLDT_MAX`/`nldt` als Schleifenende), Fenster `LDTW(t)`,
  Selektoren vom Programm vorher gegen `LDTN` prüfen. Codesegmente können
  ohne Speicher sein (`CODE_GONE`, neload.c): Basis dann nicht benutzen.
  Ein Lesezugriff ohne Ziel holt nichts zurück, Watcom streicht ihn auch
  mit volatile (`seg_touch`).
  Anwendungen sehen keine GDT-Segmente außer dem FAPI-Gate.
  Der Kernel greift über das GDT-Fenster `SCRATCH` (30h) auf beliebigen
  Speicher zu (zweites Fenster `SCRATCH2`, 40h), Laufwerke lesen per DMA in
  `DMABUF` (38h, linear 8000h, 2 KB für CD-Blöcke; Platten nutzen 512).
- Blockgeräte haben eine Blockgröße (`blk[].bsize`, Treiber melden sie in
  `drv_req.bsize`): 512 für Platten/Diskette, 2048 für CD-ROMs. FAT und
  Partitionen nur auf 512er-Geräten, CDs nur lesend.
- Kernelstack je Task 768 Worte: FAPI -> IFS-Modul -> DevHlp -> Treiber
  schachtelt tief. Die Kernelstacks bleiben in DGROUP (Kernel-C setzt
  SS = DS voraus). Seit der Trennung: Code ~33 KB, Daten ~27 KB, je 64 KB.
- Was mit der Konfiguration wächst, gehört nicht nach DGROUP, sondern in
  eigene Kernelsegmente: `kseg_alloc(bytes)` -> Selektor (GDT-Plätze
  `KSEG_IDX`, `NKSEG`), Zugriff über `__far`-Zeiger. Beispiel: Dateitabelle
  `files` (Größe `FILES=`). `KSEG_IDX(0)` ist fest die Belegungs-Bitmap der
  Speicherverwaltung bei linear 9000h–AFFFh (`MEMMAP_SEL`).
  `struct ifs_file` wird überall als `__far`-Zeiger übergeben.
- Kernel ab 10000h (Code, dann Daten); `ATDOS.SYS` (Code + initialisierte Daten): der
  Diskettenbootsektor lädt seit 5.1 so viele Sektoren, wie die Datei groß
  ist (vorher fest 160 = 80 KB – Disketten mit altem Bootsektor mit SYS
  erneuern), Grenze in build.sh 448 KB; BSS dahinter nullt `start.asm`
  selbst.
- Zweites Kernel-Codesegment KCODE2 (Selektor 1E8h, bis 5.2 1C8h, `KCODE2_IDX` am Ende
  der GDT): selten gebrauchte, abgeschlossene Teile werden mit
  `wcc -nt=KTEXT2` übersetzt (build.sh `K2MODS`, heute `floppy`, `vgagfx`).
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
  Stand: Code 48 + 8 KB (vorher 56 KB in einem Segment). `hdboot.asm` folgt der FAT-Kette, ATSYS/SYS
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
- Zeitscheibe: `fapi_dispatch` ruft nach jedem FAPI-Aufruf
  `schedule_next()`, wenn die Scheibe (`SLICE`, 50 ms seit `slice_start`)
  um ist oder Strg+C/Alt+Esc/Neustart anstehen. So bleiben Strg+C und der
  Sitzungswechsel auch bei `grep -r` über große Platten bedienbar. Rechnen
  ohne FAPI-Aufrufe hält das System weiter an (präemptiv erst 6.0).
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
  Neue FAPI-Funktionen immer in `include/fapi_abi.h` und im README eintragen.
- FAPI-Schnittstellen für Dateien müssen lange Namen und Pfade annehmen
  können (bis 260 Zeichen, wie bei OS/2), auch wenn FAT nur 8.3 kennt – der
  IFS-Treiber lehnt ab, was er nicht kann. So laufen Programme später unter
  DOS 6.0 mit langen Namen ohne Neuübersetzung.
- Hardware-Erkennung liest immer erst, bevor sie schreibt: Eine Adresse gilt
  nur als Treffer, wenn die gelesenen Werte zur gesuchten Karte passen. Nie
  blind auf einen Port schreiben – dort kann ein anderes Gerät sitzen.
- Mitgelieferte Dateien, die der Nutzer ändert (FIREWALL.INI, DOSBOX.INI,
  LINUX.MAC): SETUP und SYS behalten geänderte (5.10, `apps/keepcfg.h`, CRC
  jeder ausgelieferten Fassung; nach einer Änderung dort ergänzen).
- Bildschirmtexte in CP437: Umlaute als Escape (`\x84` ä, `\x94` ö, `\x81` ü,
  `\xE1` ß), auf folgende Hex-Ziffern achten.

## Bauen und testen

    ./build.sh          # NASM + Open Watcom -> build/dos5.img

Werkzeuge in einer neuen Umgebung einrichten (wie `.github/workflows/build.yml`):

    sudo apt-get install -y nasm mtools qemu-system-x86 dosfstools
    curl -sSL -o ow.tar.xz https://github.com/open-watcom/open-watcom-v2/releases/download/Current-build/ow-snapshot.tar.xz
    mkdir -p ~/watcom && tar -xJf ow.tar.xz -C ~/watcom
    export WATCOM=~/watcom INCLUDE=~/watcom/h PATH=~/watcom/binl64:$PATH

CI: `tools/ci-tools.sh` installiert NASM und mtools per apt (drei
Versuche), sonst aus dem Quelltext (nasm.us, ftp.gnu.org) nach
`$HOME/citools` – im November 2026 löste der GitHub-Rechner die Ubuntu-
Paketquellen nicht auf. `CI_FORCE_SRC=1` erzwingt den Quelltext-Weg.

QEMU-Tests ohne Bildschirm: `-display none -monitor unix:...`, Tasten per
`sendkey`, Bild per `screendump` (PPM -> PNG mit Pillow) ansehen.

86Box-Referenzmaschine SCAT-286 (`86box/scat-286.cfg`) und weitere
Maschinen: `docs/TESTMASCHINEN.md`.

Start von Platte in QEMU: `qemu-system-i386 -hda build/atdos-hd.img -boot c`.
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

Schnelltest headless in QEMU (`qemu-system-i386 -fda build/dos5.img`), der
echte Test ist eine 286-Maschine in 86Box. QEMU emuliert keinen echten 286
und prüft Segmentgrenzen nicht – ein Zugriff über die Grenze läuft in QEMU
durch und endet auf dem SCAT mit #GP. Deshalb bei jedem Zugriff über ein
Fenster (`SCRATCH`, `SCRATCH2`, Anwendungssegmente) die Grenze selbst prüfen.

Build-Nummer (Wunsch des Nutzers, auch auf main): build.sh schreibt
`build/version.h` (Kurz-Hash, `+` bei ungesicherten Änderungen, Datum),
VER zeigt „Build n (hash, Datum)“; CI mit `fetch-depth: 0`. Auf 5.x
(Wunsch des Nutzers, wie Windows 10 19045.n): fest 240 (CI-Lauf von
5.0, Commit 8d7f54f), hinter dem Punkt die Commits seither, z. B.
240.5; lokal mit „lokal“. Die CI setzt den Titel des Releases v5.0 auf
„AT-DOS 5.0, Build 240.n“. main zählt weiter die CI-Lauf-Nummer.

CI baut bei jedem Push und veröffentlicht `dos5.img` als Release `latest`.

Zweite Meinung: Der Nutzer hat einen Gemini-MCP-Server verbunden
(`gemini_chat_completion`). Funktioniert mit `model: gemini-3.5-flash`;
3.1 Pro ist im kostenlosen Kontingent gesperrt (Limit 0), die 2.x-Modelle
gibt Google nicht mehr heraus. Projektbeschreibung als `systemInstruction`
mitgeben – Gemini kennt AT-DOS nicht. Antworten gegen den Code prüfen:
beim CHKDSK-Review waren 2 von 8 Punkten echte Fehler (Verzeichnisschleifen,
unlesbare FAT 1), der Rest war schon gelöst oder passte nicht.

## Offene Pläne

- **Ende der 5.x** (entschieden am 01.01.2027, `docs/VERSIONEN.md` „5.10“):
  5.10 ist die letzte mit Neuem, danach nur 5.10.x für Abstürze, Datenverlust
  und Sicherheitslücken. Merkliste ab der Freigabe nur noch dafür führen.
  Gepflegt wird nur die neueste freigegebene 5.x („offen in 5.8“ verfällt).
  Vor der Freigabe beheben: `COPY` bleibt mit 2 MB stehen, wenn Dienste
  mehrerer Netzlaufwerke ausgelagert sind (Merkliste 406).
- **Nächster Rückport nach Fertigstellung der GUI auf `main`** (Wunsch
  des Nutzers, 08.12.2026): Merkliste „Beim nächsten Rückport
  mitnehmen“ oben unter „Aktueller Stand“ – dort nachtragen, was auf
  `main` dazukommt (Zeichenschicht 6.6, Win16-API seit fa0d81a,
  Office-Lücken ohne große LDT, EXEC_REPLACE).
- GUI hängt nach Rückkehr aus der Kompatibilitätsbox (oben vorgemerkt).
- Segmente auslagern auf dem 286 (Plan auf `main` in `docs/SWAP-5X.md`).
- Ideen und Leitlinien: `docs/LEITLINIEN.md`.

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
  auf einem 386SX mit 2 MB. Flache 32-Bit-Programme erst mit 7.0.
  Vorarbeit in 5.0 erledigt: Kernel-Code und -Daten in getrennten Segmenten
  (wie der 16-Bit-Kernel von OS/2 1.x); weitere Tabellen, Stacks und Puffer
  können später in eigene Segmente (`kseg_alloc`).
- Hardware-Referenz 86Box (Quellcode, GPL v2): lesen, um Register und
  Verhalten zu verstehen, nie Code übernehmen (Lizenz offen). Datenblätter
  bleiben erste Quelle; der Emulator ist nachsichtiger als echte Hardware.
  Interessant für 5.0: NCR 5380/53C400 (Trantor T130B,
  Rancho RT1000B, Longshine LCS-6821N), AHA-1520A/AIC-6360 (PIO).
  Adaptec 154x und BusLogic laufen in 86Box über denselben Code (`scsi_x54x.c`).


## Lehren (Kurzfassung)

- QEMU emuliert keinen echten 286 und prüft Segmentgrenzen nicht – der
  echte Test ist der SCAT in 86Box; bei jedem Zugriff über ein Fenster
  die Grenze selbst prüfen.
- Module in KTEXT2/KTEXT3 rufen das erste Segment nur über k2.h; vor
  jedem Commit nahe Fremdaufrufe prüfen (wdis, `E8` auf Namen, die nicht
  im Objekt stehen) – sonst Kernel-Panik #UD beim Start.
- Watcom: Escape vor Hex-Buchstaben mit `" "` trennen; unsigned long ->
  unsigned kürzt ohne Warnung; Konstanten über 32.767 mit `U`; `__far`
  gilt je Zeiger einzeln; Aufrufreihenfolge in Ausdrücken ist nicht fest.
- Treiber: SS ≠ DS – keine Adressen lokaler Variablen weitergeben.
- Auslagerung (14.12.2026): P=0 setzen, bevor die Plätze geschrieben
  werden (der Besitzer läuft während der Treiber-E/A weiter);
  `mem_get` kann SCRATCH umlegen (win_save/win_restore); SS eines nie
  gelaufenen Tasks nicht auslagern; Zurückholen und Codenachladen
  brauchen die Reserve am Stück (`SW_RES`), `docs/VERSIONEN.md`.
- Fremde Binärdateien nie zerlegen, fremdes Material nur unter
  /tmp/claude-0, nie ins Repository.

## Wo steht was

| Dokument | Inhalt |
|---|---|
| `docs/VERSIONEN.md` | Rückporte aus 6.x (Teile 1–7), 5.2–5.6, Zweige, Meilensteine |
| `docs/OS2-1X.md` | OS/2-1.x-Schicht (5.7): `os2/`, `tools/os2stubs.py`, `tests/os2/`; Abweichungen von `main` am Anfang |
| `docs/KOMPATBOX.md` | Kompatibilitätsbox (5.1): Real-Mode-Ausflug, Redirector, Speicher, MS-DOS-Abbilder, Box-Ende |
| `docs/KERNEL.md` | Treiber mit Interrupt, 287, Pfad-Regeln |
| `docs/DATEISYSTEME.md` | Cache, CHKDSK/FORMAT, lange Namen, Joliet, JOIN |
| `docs/TREIBER.md` | VGA, Maus, IDE/MFM/ESDI, SCSI, Ton |
| `docs/WERKZEUGE.md` | EDIT, FM, Textwerkzeuge, Stapelsprache, Stub |
| `docs/LEITLINIEN.md` | Ideen, Zeitlinie, Pläne für 6.0/7.0 (Stand von damals) |
| `docs/TESTMASCHINEN.md` | 86Box SCAT und Testplan |
| `docs/BOX-BIOS.md` | BIOSCMP |
| `docs/CMD-FREECOM.md` | Befehle aus FreeCOM |
