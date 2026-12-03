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

Rückport aus 6.3/6.4, Teil 1 Fehlerbehebungen (Auftrag des Nutzers,
27.11.2026: „nimm das, was aus 6.x wichtig für 5.x ist“): of_release
hält refs = 1 bis zum Ende des Schließens (Eintrag wurde sonst derweil
neu vergeben), FAPI_SEEK gibt die begrenzte Stelle zurück, DETACH-Meldung
von CMD nicht in die Umleitung (`con_out`), FORMAT nimmt Köpfe/Sektoren
aus der BIOS-Geometrie (`fapi_fsinfo.disk`, DosDiskInfo), WGET mit
Weiterleitungen bis 512 Zeichen, CMD fragt „Stapelverarbeitung
abbrechen“ nur nach einem Abbruch durch das System (`task.ab`/`child_ab`,
`RCAB`/`CRCAB`, FAPI_QCHILDRC BX = 1). In QEMU geprüft (isapc 4 MB: drei
DETACH mit Umleitung zugleich, FORMAT einer zweiten Platte mit 8/32 ->
BPB 32/8, CHKDSK, fsck sauber). Erstes Codesegment danach 65.267 Byte
(253 frei!) – neuer Kernelcode nur noch nach KTEXT2 (52.390).
Teil 2 Werkzeuge ohne Kernelbedarf (27.11.2026, Quelltexte unverändert
aus main): DIFF, PATCH (lines.h), SED, HEXEDIT, WHERE, DU, DF, TOUCH, TEE,
XARGS, SEQ, SLEEP, TIMEOUT, BASE64, SHA256SUM (task_md5sum.c aus main),
FREE, UNAME, WHOIS, DIG und NSLOOKUP (dnsq.h), AT; alle in HDDOS (Platte,
Setup-Disketten füllen sich selbst). In QEMU geprüft (isapc 4 MB:
diff/patch/sed/base64/Prüfsummen gegen den Rechner, where/du/df/free/
uname, AT-Liste). Noch offen aus 6.3/6.4: PS/KILL/TOP und UPTIME
(PROC_INFO2), ARP (NET_NEIGH), TRACERT (ttl_out), BACKUP/RESTORE
(FIND_SNAME, FAPI_UNINAME), CURL (TLS herausnehmen), CMD-Erweiterungen
(BEEP/TITLE brauchen FAPI 61h/62h), Kernel: PANIC.LOG, RUN=, LEDs/MODE
CON RATE, Netzdrucker, NDRV 16 + DEINIT, Treiber-Startcode freigeben,
CD-Vorauslesen – alles nur mit Platz im ersten Codesegment bzw. in KTEXT2.
Platz (27.11.2026): der Ton-Teil (FAPI_AUDIO, aud_*/fm_*/md_*) steht
jetzt in `kernel/audio.c` (KTEXT2; Einsprünge `aud_fapi`, `aud_task_end`,
`aud_reg`/`aud_busy`/`aud_gone` für DevHlp und drv_unload, Thunks
`kf_aud_drvcall`, `kf_task_ses`). Danach Code 62.773 + 54.975 Byte. In
QEMU geprüft (isapc 4 MB mit sb16 + adlib: PLAY KLANG.WAV und ODE.IMF im
Mitschnitt, MIXER).
Teil 3 (27.11.2026): Rechenzeit je Task (`task.cpu`/`born`, gezählt am
Eingang von `sched`, FAPI_PROC `PROC_INFO2`) mit PS, KILL, PSTREE, TOP,
UPTIME (proc.h aus main); CMD-Befehle aus FreeCOM/NT (Patch 8a90e5a aus
main passte ohne Änderung: PUSHD/POPD/DIRS, HISTORY, ALIAS, WHICH, CDD,
SET /P /A /E, IF /I/DEFINED/EQU…, FOR /D /R /L /F, CALL /Y, COPY /Y /V
/A /B, DEL /P /Q /S, DATE/TIME /T, DIR /L, BEEP, TITLE; Stand in
`docs/CMD-FREECOM.md`), dazu FAPI 61h `FAPI_BEEP` und 62h
`FAPI_SETTITLE`. In QEMU geprüft (isapc 4 MB: ps/pstree/uptime/kill,
Stapeldatei mit den neuen Befehlen). Code 63.169 + 54.975 Byte, CMD
63.766 Byte (voll).
Teil 4 Netz (27.11.2026): TCPIP.SYS `NET_NEIGH` (Patch f196e5a aus main),
ARP, TRACERT, ROUTE, CURL – CURL mit `apps/tlsstub.c` statt TLS (https
meldet „erst ab 6.3“). In QEMU geprüft (isapc 4 MB, ne2k_isa: DHCP, PING,
ARP -a, TRACERT -d, ROUTE PRINT, CURL gegen einen HTTP-Server auf dem
Rechner).
Teil 5 (27.11.2026): Tastatur-LEDs (kbd.c `led_go`/`led_ack`, Patch
bce26f8 aus main; Feststell/Rollen beim Start aus dem BIOS,
`KBDSHIFT_SCROLL`) – geprüft QEMU (`-trace ps2_set_ledstate`: 2, 6, 7, 5)
und 86Box SCAT (286: Num/Feststell/Rollen gedrückt, Tippen danach
normal); `RUN=` in der CONFIG.SYS (`cfg_nth`, `run_boot` nach PROTSHELL,
nicht beim F5-Notstart; ausgeliefert mit `RUN=AT.EXE /SERVICE`) – in
QEMU geprüft (TAIL -f läuft losgelöst, fehlendes Programm gemeldet, AT-
Dienst endet ohne Aufträge). Code 64.014 + 54.975 Byte. Offen aus 6.3/6.4:
MODE CON RATE/DELAY (FAPI 60h), BACKUP/RESTORE (FIND_SNAME, UNINAME),
PANIC.LOG, Netzdrucker, NDRV 16 + DEINIT für IDE/AHA154X/NCR5380,
Treiber-Startcode freigeben, CD-Vorauslesen.
Teil 6 (27./28.11.2026): `rtc_stamp`/`rtc_set` nach k2misc.c (fern;
Thunk kf_rtc_stamp entfällt); `MODE CON RATE=/DELAY=` (FAPI 60h, Patch
068e359) – QEMU und 86Box SCAT (Wert angenommen und zurückgemeldet,
Tippen danach; ob die Wiederholung langsamer wird, zeigt der Test dort
nicht – xdotool wiederholt selbst); BACKUP/RESTORE mit `FIND_SNAME`,
FAPI 63h `FAPI_UNINAME` (fat.c `uni_fapi`) und FORMAT `/BACKUP` – QEMU
(Platte -> Platte mit langen Namen, ß und griechischem Namen: Inhalte
gleich, fsck sauber); Netzdrucker `NET USE LPT1: \\server\drucker`
(ufs.c `ufs_lpt*`, UFS_GETT, SMBCLI/NET aus main) – QEMU mit ne2k_isa
gegen Samba (/tmp/claude-0/prn/run5.sh: COPY auf LPT1, ECHO > PRN, /D).
Lehre: Patches aus main mit `patch` ohne `-F3` einspielen – mit Unschärfe
landeten Blöcke mitten in fremden Strukturen und Kommentaren (baute
trotzdem). Code 63.492 + 56.531 Byte, SMBCLI 64.496 Byte (voll). Offen:
PANIC.LOG, NDRV 16 + DEINIT für IDE/AHA154X/NCR5380, Treiber-Startcode
freigeben, CD-Vorauslesen.
Teil 7 (28.11.2026): `NDRV` 6 -> 10 (MEMMAP_SEL 1A8h, KCODE2 268h –
kern.h, mem.h, build.sh; mehr kostete DGROUP und GDT-Plätze ohne Bedarf,
main hat 16), `DRV_DEINIT` für IDE (nIEN), AHA154X (IRST) und NCR5380
(Bus los) aus 8a90e5a; Startcode der Treiber nach dem Laden frei (Patch
64ea466: Startfunktionen in `ITEXT`/`ICODE` hinter dem BSS, dcrt0 meldet
`_init_start` in `buf_off`, load_driver kürzt beide Deskriptoren und gibt
die Einheiten dahinter frei; mkfx `FX_FLAG_GAP` lässt die BSS-Nullen aus
der Datei, load_image setzt sie ein; `tools/initcheck.py` prüft in
build.sh je Treiber, dass Laufzeitcode nichts in ITEXT ruft). Neue
Startfunktionen in Treibern gehören in ITEXT. Geprüft: QEMU (IDE, SB16
mit Mitschnitt, NE2000 + TCPIP, DEVLOAD /U SB16 und IDE + neu laden,
XCOPY, CHKDSK, fsck sauber) und 86Box SCAT (286 prüft die gekürzten
Segmentgrenzen: AHA-154x mit IRQ, Maus, SB16 mit PLAY, XCOPY, CHKDSK,
fsck sauber; AHA154X entladen und neu laden). Absturzprotokoll
(`kernel/panic.c`, KTEXT2): anders als main nur der Plattenweg – der
Kernel liegt hier nicht an fester Stelle (PROTECTONLY=), und die BIOSe
der 286er testen beim Neustart den Speicher. `pn_boot` (kmain, vor
chk_pending; nicht bei F5, Diskette, Wechselplatte) hängt ein Protokoll
aus `\DOS\SYSTEM\PANIC.DAT` (2 KB, SH, Kennung „ATPNDAT1“ + Zeit in
Sektor 0, Sektoren über ifs_bmap gemerkt, Datei bleibt zu) an PANIC.LOG
und legt die Kennung neu an; `panic()` -> `pn_save` (Meldung, Build,
Task, Ende des DMESG-Rings in einen 2,5-KB-Puffer aus kseg_dma) schreibt
über `kf_pn_io` direkt über den Treiber – nur wenn niemand im Treiber
steckt (`drv_busy` in drv_request) und die Kennung noch dort steht;
current = -1, der Treiber wartet in der HLT-Schleife. Gelingt es, wartet
die Panik auf eine Taste und startet neu, sonst hält sie an wie bisher.
klog_head/len/mid heißen jetzt pn_khead/pn_klen/pn_kmid (sichtbar für
panic.c), KLOG_OFF steht in kern.h. Testweg: vorübergehend
`if (a1 == 4242) panic(...)` in FAPI_BEEP, `BEEP 4242`
(/tmp/claude-0/t5/pn.sh). Geprüft: QEMU (IDE) und 86Box SCAT (AHA-154x).
CD-Vorauslesen (cdra.c) bewusst nicht übernommen: es wirkt nur mit
Treibern, die 32 KB je Befehl melden (IDE.SYS-ATAPI, AIC7XXX – den gibt
es hier nicht), braucht einen 32-KB-Puffer (auf 2 MB zu teuer) und das
CD-Laufwerk des SCAT hängt am Adaptec. Damit ist der Rückport aus
6.3/6.4 durch; über IPC (FAPI 68h–6Ah) ist nicht entschieden.

Vergleichstest BIOSCMP (Wunsch des Nutzers, 18.11.2026; wie auf main):
`tools/bioscmp.asm` -> `\DEMO\BIOSCMP.COM`, `tools/bioscmp.sh X rbox`
(QEMU: FreeDOS-8086 direkt gegen RBOX, eingetippt über den Monitor),
Liste in `docs/BOX-BIOS.md`. Behoben in `apps/rbox_redir.c`: Datum aus
5701h und Attribut beim Anlegen gingen beim Schließen verloren (jetzt
Pfad je Handle `hp[]`, nach DosClose DosSetFInfo), 5Bh überschrieb
(Attribut | 100h), Fehlercodes 03h/05h/10h (RMDIR des aktuellen über
die CDS bei SDA+282h). Das BIOS ist das echte – dort nichts geändert.
Geprüft: QEMU und 86Box SCAT (286, beide Läufe auf B:); Unterschiede
nur noch erwartete (s. Liste), offen: zweimal schreibend öffnen,
Laufwerke als „fern“, Drucken.

Umgebung der Kompatibilitätsbox (Wunsch des Nutzers, 20.11.2026: Word
legt seinen PATH in einer AUTOEXEC.BAT an, die die Box nicht ausführt;
dazu fehlte BLASTER): RBSHELL `ab_load` (Code hinter stack_top, danach
frei) holt einen Block, kopiert die Umgebung hinein, setzt BLASTER über
INT E0h 1Ah (RBOX -> FAPI `AUD_BLASTER` 14 -> SB16.SYS `AR_BLASTER`
13, Text aus base/irq/dma8/dma16/mpu/ebase/DSP-Version) und wertet aus
X:\AUTOEXEC.BAT (bis 4 KB) die Zeilen PATH/SET/PROMPT aus (@ vorn,
%NAME% und %%, PATH groß, `PATH ;` löscht, SET COMSPEC nicht), dann 4Ah
auf die Umgebung (bis 512 Byte). Lehre: nach Dateizugriffen über den
Redirector gilt ES in RBSHELL nicht mehr (rd_cache). In QEMU geprüft
(FreeDOS und IBM DOS 5 als Box-DOS, mit/ohne AUTOEXEC.BAT, mit/ohne SB16)
und in 86Box SCAT. Auf 6.x (BOXSHELL) noch nicht.

A20 in der Kompatibilitätsbox (vom Nutzer gemeldet, 20.11.2026: Lotus
Works 3.0 hing auf der mr286 nach dem Startbild, ein anderes Mal „Packed
file is corrupt“): RBHMA antwortete auf XMS 03h–06h nur mit Erfolg, A20
blieb immer an. FreeDOS schaltet A20 beim EXEC über XMS 06h ab (wie
MS-DOS mit HIMEM) – EXEPACK-Programme, die unter 64 KB geladen werden
(die Box belegt nur ~27 KB), rechnen mit dem Umlauf bei 1 MB. Jetzt
schaltet RBHMA wie HIMEM über den 8042 (D1h, DFh/DDh; global 03h/04h,
lokal 05h/06h mit Zähler, 07h über den Umlauftest 0:500/FFFF:510), und
der Stummel in start.asm merkt beim Verlassen der Box den Zustand
(Stummeldaten +88) und stellt ihn beim Zurückkehren wieder her. Geprüft:
QEMU (LW installiert und läuft, BIOSCMP rbox gleich) und 86Box mr286
(LW bis ins Hauptmenü, serielle Maus bewegt den Zeiger).

Lotus Works mit EMS in der Kompatibilitätsbox (vom Nutzer gemeldet,
20.11.2026: läuft auf dem SCAT nur ohne EMS-Treiber; in 86Box SCAT mit
Lo-tech-Karte + LTEMM nachgestellt: „Invalid Opcode at B871 D479“, CS im
Seitenrahmen D000h; FreeDOS direkt mit LTEMM lief, die Box auch ohne
RBHMA nicht): Lotus Works liest seine Overlays per DOS direkt in den
EMS-Rahmen. RBOX schreibt Redirector-Daten über RB_MEM, und rb_mem nahm
nur 0 .. rb_lin an – der Fehler von poke wurde in xfer übergangen, DOS
meldete Erfolg, im Rahmen stand Altes. Jetzt nimmt rb_mem auch
A0000h–10FFEFh (Rahmen, UMB, Bildspeicher, HMA; Box im Real Mode, linear
= physisch), und xfer meldet einen nicht erreichbaren Puffer als Fehler
statt still weiterzumachen. Geprüft: 86Box SCAT mit LTEMM (Hauptmenü,
Tabellenkalkulation), BIOSCMP rbox in QEMU.

MSCDEX in der Kompatibilitätsbox (Wunsch des Nutzers, 20.11.2026, „ein
Stub“): RBSHELL reicht INT 2Fh 1500h–1510h über INT E0h 1Bh an RBOX
(rbox_redir.c `mscdex`, wie main redir.c), ZF = erledigt, CF = Fehler;
für 1501h übergibt RBSHELL in DX:SI seinen Treiberkopf `cdhdr`
(„MSCD001“, RBOX trägt Laufwerk/Einheiten ein). CD-Laufwerke = AT-DOS-
Laufwerke mit 2048-Byte-Blöcken, gelesen über DosOpenDrive (ohne Sperre)
+ DosSeek/DosRead. Unterfunktionen 00–05, 08, 09, 0B–0D, 10 (IOCTL 0/1/
4/6–12/15, READ LONG gekocht); kein CD-Audio. Die CDS bleibt wie bei den
anderen Laufwerken (C000h, nicht `\\X.\A.` wie in 6.x). Geprüft mit
einem Testprogramm und einer genisoimage-CD: QEMU und 86Box mr286 (CD am
AHA-154x): 1500h 1 CD ab D:, 150Bh 5AD8h/ADADh, 150Ch 2.21, 1501h Kopf,
1505h/1508h „CD001“, 1502h Copyright-Datei, 1510h Größe und READ LONG.

Speicher der Kompatibilitätsbox (20.11.2026, beim Test des Nutzers auf
der 4-MB-VM mit PROTECTONLY=NO: „BIOS, Boot, Puffer“ 2.784K, verfügbar nur
386K): die Box hält ihr Startabbild ganz im erweiterten Speicher (rbox.c
`rb_boot`), MKDOSIMG legte immer 1,44 MB an, dazu blieb der 257-KB-Puffer
für die Grafik nach dem ersten Alt+Esc belegt, auch bei einer Textbox.
Jetzt: MKDOSIMG summiert die Dateien (+ 32 KB Rand, Idee des Nutzers) und
nimmt das kleinste Format 360/720/1.200/1.440 KB (`fmts`, BPB danach) –
MS-DOS 5.0 bis PC DOS 2000 passen in 360 KB; rbox.c holt den Grafikpuffer
nur, wenn die Karte im Grafikbetrieb ist (`rb_is_gfx`, GC 6 Bit 0), und
gibt ihn nach dem Zurückladen frei (`rb_gfx_drop`). Gemessen auf dem SCAT
(4 MB, MS-DOS 5 in der Box, Textbox hinten): 1.306K statt 2.784K.
`RBOX NAME` sucht ein Abbild ohne Pfad auch in `\DOS\MDOS` (MKDOSIMG
meldet es so). Dabei (vom Nutzer gemeldet): Alt allein öffnete das Menü
von gebundenem EDIT in der Box nicht – `alt_poll` im Stub (stub/fapidos.c)
gab es nur auf main; übernommen. Geprüft: QEMU (doscmp für MS-DOS 5.0,
6.22, PC DOS 2000 aus 360-KB-Abbildern; RBGFX hin und zurück, MEM) und
86Box SCAT 286/4 MB über den Adaptec (MKDOSIMG, RBGFX „OK“, MEM, EDIT
mit Alt und Alt+D).

MS-DOS in der Kompatibilitätsbox (Wunsch des Nutzers, 19.11.2026,
Rückport von main): `MKDOSIMG Quelle: [Werkzeuge] [/N:NAME.IMG]`
(apps/task_mkdosimg.c, nur Platte – HDDOS) baut aus der eigenen DOS-Kopie
(Startdiskette oder Platte mit installiertem DOS 4.0–6.22 bzw. PC DOS)
`\DOS\MDOS\NAME.IMG` mit eigenem Startsektor (`boot/mdosboot.asm`, wie
main), RBSHELL.COM/RBHMA.SYS und eigener CONFIG.SYS (mit LTEMM.EXE/.TXT
aus `\DOS\MDOS`, jetzt in BOXFILES, und der Zeile `REM DEVICE=A:\LTEMM.EXE
/p:D000 /i:260` wie im FreeDOS-Abbild – Wunsch des Nutzers); COMMAND.COM und die
Werkzeuge nach `\DOS\MDOS\NAME\`. `DOS_IMAGE=NAME.IMG` unter `[*]` in
`\DOS\MDOS\DOSBOX.INI` (jetzt mitgeliefert, BOXFILES) wählt es für RBOX
ohne Angabe (task_rbox.c `ini_image`, `rb_iname`); `RBOX NAME.IMG` geht
auch. RBSHELL `other_dos`: bei BH ≠ FDh (INT 21h 30h) und Namen (INT E0h
19h) COMMAND.COM aus `\DOS\MDOS\NAME\` ohne Verzeichnis als erstes
Argument (sonst erbt COMMAND.COM von MS-DOS die Umgebung nicht), eigene
Umgebung PATH=NAME;MDOS;DOS, COMSPEC, DIRCMD, PROMPT=$P$G; 4409h für PC DOS
ab 6.30 mit Bit 14. Redirector (rbox_redir.c `ms_dos`): `\` am Pfadende,
REN mit Platzhaltern (`ren_wild`), FCB (sf_mode Bit 15, sf_PID), 6Ch-
Aktion in CX des Aufrufers. boot_drv() sucht dann
`\DOS\MDOS\NAME\COMMAND.COM`. Dabei gefunden (eigener Fehler vor dem
Commit): other_dos nahm das Startlaufwerk aus AL, das vorher schon
überschrieben war – „Diskette in Laufwerk B: einlegen“ bzw. DOS-Fehler 3.
Geprüft: QEMU mit `tools/doscmp.sh` (5.x-Fassung: BIOSCMP direkt gegen
RBOX, über den Monitor eingetippt) für MS-DOS 5.0/6.0/6.20/6.22 und PC DOS
5.0/6.3/2000 – DOS-Teil gleich, offen wie auf main 6Ch bei PC DOS 6.3/
2000; FreeDOS-RBOX per `bioscmp.sh … rbox` unverändert; SET mit PROMPT/
PATH. 86Box SCAT (286, 4 MB, Start von Diskette, C: über IDE.SYS): MS-DOS
5.00 startet in RBOX, SET/DIR, BIOSCMP – DOS-Teil gleich wie in QEMU,
übrig nur das BIOS des SCAT. Danach (vom Nutzer gemeldet: MS-DOS 5 mit PROTECTONLY=NO schaltete nicht
zurück zu AT-DOS, PATH/PROMPT fehlten): COMMAND.COM kennt `/K` erst ab DOS
6.0 (MS-DOS 6.0, PC DOS 6.x) – MS-DOS/PC DOS 5 hielt den Pfad hinter /K
für einen Suchpfad, erbte die Umgebung nicht und führte RBREADY nie aus.
RBSHELL (`nok`) meldet „bereit“ bei DOS < 6 selbst (INT E0h 17h) und
startet COMMAND.COM ohne /K. In QEMU und 86Box (386DX/40, 4 MB,
PROTECTONLY=NO) geprüft: AT-DOS kommt von selbst nach vorn, Alt+Esc ->
MS-DOS 5.00 mit PATH/PROMPT. Dazu 6Ch-Aktionscode unter PC DOS 6.3/2000
(EXTOPEN_ON, SDA+2D6h, wie main; in QEMU geprüft). Dazu NumLock in kbd.c wie main (acfb3d5; in QEMU geprüft: Ziffernblock ohne Num Pfeile, mit Num `12-+/`).

Laufwerke lokal, FCB-Suche (Entscheidung des Nutzers, 18.11.2026, wie
auf main): FreeDOS-Kern (8086) mit `freedos/patches/fcb-search.patch`
neu gebaut; RBSHELL fängt die Laufwerks-IOCTL ab, Werte über INT E0h
18h -> rbox_redir.c `dinfo` (20h–25h ist XMS von RBHMA und erreicht RBOX
nicht). Geprüft: BIOSCMP in QEMU (rbox) und 86Box SCAT (B: als
Wechselmedium FAT12).

Disketten ohne 55AAh (19.11.2026, wie auf main, gefunden mit CheckIt Pro
1.11 – dessen Disketten schrieb das Kopierprogramm „DUPLICAT“ ohne
Kennung): fat.c `fat_mount` nimmt einen Bootsektor mit Sprung EBh/E9h
auch ohne 55AAh (wie MS-DOS). In QEMU geprüft (`dir a:` zeigt die
Dateien). Die übrigen CheckIt-Korrekturen von main betreffen den V86-
Monitor – die Kompatibilitätsbox läuft im echten Real Mode.

SHARE in der Kompatibilitätsbox (Wunsch des Nutzers, 18.11.2026, wie
auf main): rbox_redir.c `sh[16]`/`lk[8]` – mehrfach geöffnete Datei =
ein Handle von AT-DOS (SFT+0Bh = E000h | Platz), Freigabemodi (20h),
Sperren über 110Ah (BL, DS:DX), ein lesender Handle wird bei Bedarf RW
neu geöffnet (`hp_note` neu); Datum aus 5701h eines früher schließenden
SFT bis zum letzten Schließen gemerkt (`hpd`). RBSHELL: INT 2Fh 1000h ->
FFh, 10A0h–10A6h -> 0. In QEMU mit BIOSCMP (rbox) geprüft.

Word 5.5 und Lotus Works 3.0 in der Kompatibilitätsbox (vom Nutzer
gemeldet, 18.11.2026: Word-SETUP fror auf dem SCAT bei „Druckerdiskette
2“ ein; Abbilder nur zum Testen, nicht im Repository): Fehler im
Redirector `apps/rbox_redir.c`, dieselben wie in der Box von 6.x (dort
redir.c): (1) Suche wie DOS mit dem Zustand im DTA (Byte 15 Platz,
16 Generation `sgen`, 17/18 Prüfsumme `h11` des zuletzt gefundenen
Namens, Verzeichnis `ff_dir`) – vorher 4 Plätze reihum, ein FINDNEXT
nach mehreren eigenen Suchen (Word-SETUP: `A:\MACROCNV.???`) lief im
falschen Verzeichnis weiter; (2) FINDFIRST ohne Treffer 12h statt 02h;
(3) Namen wie DOS als 8+3-Felder (`LW .LLD`: Leerzeichen vor Punkt,
Trenner und Ende fallen weg); (4) INT 21h 36h mit echter Cluster-
größe/-zahl: neu `DosQFSInfo` mit DX = 1 -> `struct fapi_fsinfo2`
(spc, clusters; nur FAT) – Programme wählen nach der Clusterzahl die
Diskettenaufteilung. In QEMU geprüft (alle 10 Word-Disketten, Lotus
Works), in 86Box auf dem SCAT (286, 4 MB, B: 3,5″): Word-SETUP mit
allen Disketten inkl. Druckerdiskette 2 (Drucker TA 7020, Treiber in
Unterverzeichnissen), Word startet.

Box-Ende mit Grund (Anlass: der Nutzer sah nach 5–10 Wechseln „Box
beendet“, in QEMU mit 25 Wechseln nicht nachgestellt): RBSHELL gibt
nach FreeCOM AL = F0h + Art aus INT 21h 4Dh weiter, wenn COMMAND.COM
nicht per EXIT endete (1 Strg+C, 2 Fehler/Absturz, 3 resident), der
Kernel meldet Strg+Alt+Entf mit FFh (vorher kam dort die Taktdifferenz
als Rückgabewert heraus); RBOX nennt den Grund.
Danach auf dem SCAT (286-Weg): „Box mit Strg+Alt+Entf beendet“, ohne
dass die Tasten gedrückt wurden – nur Alt+Esc am FreeDOS-Prompt, auch
mit RBSLICE=0 (also nicht Stufe 5). In Bochs (286-Weg erzwungen, ohne
Tasten) läuft die Box stabil, QEMU kann den Reset-Rückweg nicht (startet
neu). Zur Fehlersuche trägt der Stummel im Hochbyte von [30] ein, wer
Grund 2 gesetzt hat (1 eigener INT 9, 2 INT 15h/4Fh, 3 INT 20h, +4 über
den vertagten Wechsel [79] = Grund | Weg << 2 | 40h); der Kernel gibt
E0h + Weg zurück, RBOX zeigt „(Weg n)“.
Ergebnis auf dem SCAT: Meldung ohne „(Weg n)“, also Wert FFh = RBSHELL
selbst – EXEC von A:\COMMAND.COM war gescheitert (nicht der Stummel).
RBSHELL gibt jetzt D0h + DOS-Fehler zurück, RBOX nennt ihn (in QEMU mit
einem Abbild ohne COMMAND.COM geprüft: „DOS-Fehler 2“).
Auch damit weiter FFh: FreeCOM startet und endet mit 255 (so beendet
der FreeDOS-Kern ein Programm nach einer CPU-Ausnahme, z. B. Invalid
Opcode). RBSHELL hält jetzt bei jedem Ende mit Code ungleich 0 an
(Meldung + Taste), damit der Bildschirm der Box lesbar bleibt.
Danach (Nutzer): „rbox geht prinzipiell, nur schnelle oder häufige
Wechsel nicht“ – Box hängt danach schwarz ohne Tasten. Vermutete
Ursache: Alt+Esc kam mitten aus dem INT 9 des BIOS (INT 15h/4Fh, IF
aus); lag beim Zurückkehren schon ein Tastenbyte im 8042 (schnelles
Umschalten), stellte der Stummel einen INT 9 genau dort zu – der
INT-9-Handler des BIOS lief verschachtelt. Jetzt merkt INT 15h/4Fh
Alt+Esc und Strg+Alt+Entf nur vor ([86] = Grund | Weg << 8, Taste mit
CF = 0 verbraucht), `rbs_int8` führt den Wechsel beim nächsten Takt aus
(Rahmen = unterbrochenes Programm, IF an); der nachgeholte INT 9 nur noch
bei IF im Rahmen. Geprüft: QEMU (386-Weg: Wechsel, VER, Strg+Alt+Entf
„Weg 2“) und Bochs mit erzwungenem 286-Weg (25 schnelle Wechsel per
USER-Taste – `keyboard: user_shortcut=alt-esc`, Klick per xdotool auf
USER und dann OK, Box danach heil). Grenze: biegt ein Programm INT 8
ohne Weiterreichen um, wirkt Alt+Esc erst nach dessen Ende.
Nächster Stand auf dem SCAT: FreeDOS selbst stürzte ab (endlos „Enter
the full shell command line: ÉÉÉ“, Invalid Opcode, „MCB chain
corrupted“). Wahrscheinliche Ursache: rbs_int13 liest das Abbild per
INT 15h/87h des BIOS; ein 286-BIOS kehrt dabei per Reset zurück und
legt seinen Stapel nach 0030:0100 – mitten in die IVT 300h–3FFh (INT
E0h!). Kam im Fenster zwischen der Rückkehr des BIOS und rbs_ivrest ein
Ausflug (Takt, Alt+Esc), überschrieb rbs_saved die gute Kopie bei 1B00h
mit der zerstörten Tabelle. Bochs/QEMU kopieren ohne Reset, daher dort
nie gesehen. Jetzt [88] = 1 während 87h, rbs_saved sichert dann nicht.
Dazu rb_keys nur bei stimmigen Zeigern 41Ch/480h/482h (sonst schrieb
RBS(400h + t) irgendwohin in den DOS-Speicher). In QEMU (386-Weg) und
Bochs (286-Weg, 25 schnelle Wechsel) geprüft – das Fenster selbst ist
dort nicht nachstellbar.
Auch damit noch Absturz (SCAT: Invalid Opcode bei F000:E03E bzw.
0000:001F). Zwei Umbauten, danach in Bochs (286-Weg erzwungen) mit 25
schnellen Wechseln während FreeDOS COMMAND.COM lädt sauber, vorher
reproduzierbar Absturz (RBSHELL „Invalid Opcode at 76D7:8911“):
(1) INT 13h der Box liest das Abbild nicht mehr über INT 15h/87h des
BIOS, sondern per Ausflug (Grund 5, `rb_disk` in rbox.c: CHS aus dem
Zustandsblock, Kopie im PM, AX/CF zurück, gleich weiter in die Box).
(2) Der Kern des Absturzes (gefunden mit Ausgaben auf Port E9h je
Rückweg: Grund, CS:IP, AX/CX/DX/ES:BX): der beim Eintritt nachgereichte
INT 9 ([78], Rahmen am Fortsetzungspunkt der Box) störte FreeDOS mitten
im Laden – ohne ihn lief alles. Jetzt ruft rbs_entry den INT 9 der Box
selbst auf seinem Stapel (SS = CS); Alt+Esc/Strg+Alt+Entf merkt INT 15h/
4Fh ohnehin nur vor, ein Takt dabei läuft über [79]. [78] ist frei.
Testaufbau Bochs: `t/bx/rsw2.sh Wartezeit Wechsel Abstand` (AUTOEXEC mit
START CMD + RBOX, Klicks auf USER/OK), Testkernel mit `nop` statt
`mov byte [_cpu_386], 1` in start.asm (über eine Kopie, nie mit `git
checkout` zurück – das verwirft ungesicherte Änderungen).
Danach auf dem SCAT: nach `DIR` über den Redirector, Wechsel weg und
zurück friert alles ein. In Bochs (286-Weg) mit einer Endlosschleife
`DIR C:\DOS` in der Box nachgestellt (Testabbild: RBSHELL-Befehlszeile
auf `/K A:\L.BAT` gepatcht) – FreeCOM stürzte nach einigen hundert
Redirector-Aufrufen auch ohne Wechsel ab („Invalid Opcode at 0108:0064“),
in QEMU (386-Weg) nie. Wegmarken (Buchstabe in der letzten Bildschirm-
zelle je Eintrittsschritt) zeigten: der Stummel springt sauber zurück.
Ein Protokoll der Box-Vektoren bei jeder Rückkehr zeigte, dass FreeDOS
INT 8/9 mit seinen STACKS-Handlern (0070:000F/0016) belegt. Ursache:
rbs_topm erkannte „Ausflug mitten im Eintritt“ an SS = CS – ein Takt
während des Eintritts läuft aber erst durch FreeDOS, das auf einen
eigenen Stapel schaltet; dann sicherte der Ausflug den halben Stummel als
Zustand der Box. Jetzt Merker [78] (gesetzt am Anfang von rbs_entry,
gelöscht direkt vor dem IRET in die Box). Danach in Bochs mehrere Minuten
DIR-Schleife mit 30 Wechseln ohne Absturz.
Vom Nutzer auf dem SCAT bestätigt: oft mitten im DIR umgeschaltet, kein
Absturz. COMSPEC der Box (Wunsch des Nutzers, wie 6.0): COMMAND.COM liegt
jetzt auch in `X:\DOS\MDOS` (BOXFILES); RBOX `boot_drv` (Startlaufwerk aus
COMSPEC, nur wenn die Datei dort liegt) -> INT E0h 13h, RBSHELL startet
FreeCOM von dort (`shellx`/`tailx`), drive_mask meldet dann auch A:/B:
(die Disketten von AT-DOS über den Redirector); sonst wie bisher vom
Abbild. In QEMU geprüft (COMSPEC=C:\DOS\MDOS\COMMAND.COM, TYPE/DIR A:
auf einer AT-DOS-Diskette; ohne die Datei Start vom Abbild).
Ausflüge nur bei Bedarf (Nutzer auf dem SCAT: RBTIME 638 mit RBSLICE=0,
344 mit Ausflügen, 329 bei laufendem XCOPY): kernel.c `kf_rb_busy` – will
außer dem Box-Task ein Programm Rechenzeit (T_BLOCK oder T_READY ohne
`kwait`; `kwait` setzt KbdCharIn um sein sleep_ticks, die Tasten hat ja
die Box)? Sonst setzt rb_entry_prep [80] = 0 (keine Ausflüge). Vorgabe
RBSLICE (0xFF) = 2 auf dem 386, 4 auf dem 286. In QEMU geprüft: Platte
auf 40 KB/s gedrosselt, DETACH XCOPY + RBOX vorn -> alle 46 Dateien
kopiert, RBTIME am Prompt wie mit RBSLICE=0. Erstes Codesegment jetzt
65.511 Byte (Grenze 65.520)!
MEM in der Box (Wunsch des Nutzers, wie OS/2 \OS2\MDOS): FreeDOS MEM
1.11 (github.com/FDOS/mem 2b2c833, GPL-2, Open Watcom 8086 ohne UPX,
tools/freedos.sh) als `freedos/MEM.EXE` + `MEM.DE` in `\DOS\MDOS`
(BOXFILES). RBSHELL gibt FreeCOM bei COMMAND.COM aus X:\DOS\MDOS eine
eigene Umgebung (`envblk`): PATH=X:\DOS\MDOS;X:\DOS, NLSPATH=X:\DOS\MDOS,
LANG=DE. In QEMU geprüft (MEM deutsch: 631K konventionell, 490K frei).
Verzeichnis der Box heißt jetzt `\DOS\MDOS` statt `\DOS\BOX` (Wunsch
des Nutzers, wie OS/2 `\OS2\MDOS`; passt auch für die V86-Boxen von 6.0
und später 32 Bit) – auf 5.x und main gleich. Alte Platten: Inhalt von
`\DOS\BOX` nach `\DOS\MDOS` verschieben.
MEM im Stil des FreeDOS-MEM (Tabelle Größe/Anteil, /C), gleiche Quelle
wie main (`#ifdef MEMINFO_V60` für 32 Bit und DOS-Boxen).
Maus in der Box (Wunsch des Nutzers, Weg 1 abgestimmt): CuteMouse 2.1b4
(github.com/FDOS/mouse dd26852, GPL) mit JWasm (selbst gebaut, Erlaubnis
des Nutzers) + `wlink format dos com` -> freedos/CTMOUSE.COM, Bau in
tools/ctmouse.sh (Gross/klein-Links, drei Anpassungen an das strengere
JWasm). Falle: `jwasm -bin` taugt nicht – CuteMouse legt uninitialisierte
Variablen über PSP und Startsprung, -bin schreibt dort Nullen und lässt
die Daten falsch liegen (lief, gab aber nichts aus); OMF + wlink wie
früher tlink/exe2bin. Kernel rb_entry_prep: IRQ 3/4/12 nicht mehr im
Box-PIC maskiert (gehören vorn der Box). RBOX INT E0h 16h: MouOpen ->
AX = Tasten (die Sitzung behält die Maus, keine Konsolenmaus über dem
Box-Bild), BL = 'P'/'1'/'2' aus den freigegebenen IRQs (DosSysInfo
irq_used: 12 PS/2, 4 COM1, 3 COM2); RBSHELL `mouse_load` startet
X:\DOS\MDOS\CTMOUSE.COM mit /P bzw. /S1//S2 (ohne Schalter nahm
CuteMouse in QEMU den PS/2-Anschluss statt der seriellen Maus von
MOUSE.SYS). In QEMU mit `-serial msmouse` + MOUSE.SYS /COM1 geprüft:
INT 33h Reset 3 Tasten, Version 7.05, Bewegung, Klick, Rückruf; danach
MAUSTEST in AT-DOS geht. PS/2 nur in 86Box prüfbar (QEMU ohne Bildschirm
schickt der PS/2-Maus keine Bewegungen).
Vom Nutzer in 86Box bestätigt: CuteMouse geht, MEM in der Box geht.
HMA für die Box (Wunsch des Nutzers): `apps/rbhma.asm` -> RBHMA.SYS im
Startabbild (CONFIG.SYS `DEVICE=A:\RBHMA.SYS`, `DOS=HIGH`), XMS 3.00 nur
mit HMA (00h–08h; 01h/02h vergeben/freigeben, 03h–07h melden Erfolg und
lassen A20 offen, 08h kein XMS). Die HMA (100000h–10FFEFh) hält der Kernel
ohnehin frei (KMOVE_BASE 110000h), INT 15h/87h lehnt der Stummel ab; beim
Eintritt (rbs_entry) jetzt auch rbs_a20 – falls das BIOS nach dem Reset
A20 schließt. In QEMU (386-Weg) und Bochs (286-Weg, 10 Wechsel) geprüft:
„FreeDOS verwendet die HMA“, 536 KB frei (vorher ~488).
Box beim Start wie OS/2 1.x (Wunsch des Nutzers): CONFIG.SYS
`PROTECTONLY=NO` -> rbox.c `rb_perm`; CMD /P fragt FAPI_RBOX `RB_PERM`
(7) und startet `X:\DOS\RBOX.EXE /P` per EXEC_ASYNC. rb_common setzt
`rb_hold` – rb_free gibt die 640 KB dann nicht mehr ab, ein neues RBOX
bekommt sie ohne Prüfung. RBOX /P: INT E0h 13h liefert AH = 1 (erster
Start) bzw. 2 (nach Strg+Alt+Entf, RBOX startet die Box dann neu, sie
bleibt vorn); RBSHELL ruft beim ersten Mal `COMMAND.COM ... /K
X:\DOS\MDOS\RBREADY.COM` (apps/rbready.asm, INT E0h 17h -> rb_run macht
daraus RB_SWITCH = zurück zu AT-DOS), nach jedem Ende von COMMAND.COM
startet RBSHELL es neu. Platz im ersten Codesegment dafür: FAPI_RBOX
ganz nach rbox.c (`rb_fapi`, Thunk `kf_user_ok`), RBSLICE=/RBRESET=/
PROTECTONLY= in `rb_cfg` -> 65.079 Byte.
Lesepuffer in RBSHELL (vom Nutzer gemeldet: MEM startet in der Box sehr
langsam): FreeDOS-MEM (kitten.c) liest MEM.DE byteweise, jedes Byte war
ein Redirector-READ = Ausflug (286: CPU-Reset). `rd_cache`: READ mit CX
<= 1 KB an derselben SFT (+ Handle +0Bh) innerhalb des Puffers ohne
Ausflug, sonst 1 KB über INT E0h 10h in `cbuf` (DTA in der SDA kurz
umgebogen, Lage in der SFT danach zurück); jeder andere Redirector-
Aufruf verwirft ihn. In Bochs (286-Weg) MEM in unter 5 s.
Dazu (23.11.2026, aus main fb21291): `freedos/patches/mem-kitten.patch`
– MEM liest MEM.DE in 512-Byte-Blöcken, also auch keine Byte-für-Byte-
Aufrufe an FreeDOS/RBSHELL mehr; MEM.EXE gleich dem von main (vorher
schon bytegleich). In QEMU (isapc 4 MB, RBOX, MEM deutsch) geprüft.
Abbild bei Bedarf (Nutzer: auf dem 286 dauerte es ~5 s bis zur ersten
FreeDOS-Meldung): RBOX las FREEDOS.IMG zweimal ganz (Größe zählen, dann
laden = 720 KB). Jetzt Größe aus dem BPB (Sektoren, +13h), anfangs nur
8 KB (Bootsektor, FAT, Stamm); rbox.c merkt je 4 KB ein Bit (`rb_have`),
fehlt bei INT 13h ein Stück -> `rb_dpend`, rb_run gibt RB_FETCH (6),
RBOX holt per RB_NEED (8, setzt rb_img_pos) + RB_IMG 8 KB aus der offen
gehaltenen Datei, das nächste RB_RUN erledigt den INT 13h zuerst. In
QEMU gezählt: 120 KB statt 720 KB; COMMAND.COM vom Abbild (Rückfall
ohne \DOS\MDOS\COMMAND.COM) und KERNEL.SYS per COPY gelesen, gleich.
Vom Nutzer auf dem SCAT bestätigt (Build 240.63): Start deutlich schneller. Auch mit 8 MHz
startet die Box mit PROTECTONLY=NO noch relativ schnell (Nutzer).
XMS für die Box (Wunsch des Nutzers; FreeCOM blieb mit 74 KB fest im
Speicher, weil XMS_Swap keinen Block bekam): RBHMA reicht XMS 08h–0Ch/
0Eh als INT E0h 20h–25h an den Kernel (rbox.c `rb_xms`, im rb_run-
Kreis wie RB_DISK, ohne RBOX). Blöcke per mem_alloc (8 Handles,
`emb_u/emb_n`), Kopieren 0Bh in 32-KB-Stücken über SCRATCH/SCRATCH2
(Handle 0 = seg:off in der Box, Grenze rb_lin), 0Dh ohne Wirkung, 0Fh
nicht. Verfügbar = min(RBXMS-Rest, frei + Cache über der Mindestgröße −
256 KB; `kf_mem_avail_kb` in kernel.c). rb_free gibt alles zurück. In
QEMU und Bochs (286-Weg) geprüft: COMMAND 3,5 KB statt 74 KB, 605 statt
533 KB frei, XMS 921 KB frei, Programme mehrmals hintereinander, nach
EXIT ist der Speicher von AT-DOS wie vorher.
Vom Nutzer in 86Box bestätigt: im Schnitt 606 KB frei in der Box.
DIR in der Box zeigt Verzeichnisse zuerst: RBSHELL setzt `DIRCMD=/OGN`
(Wunsch des Nutzers, wie DIR /O). In QEMU geprüft.
Dabei gefunden: CONFIG.SYS über 512 Byte wurde ganz übergangen
(`startup[512]`) -> 4 KB (auch auf main und 5.0).

## Zweige und Releases (5.x)

`5.0` = AT-DOS 5.0 mit Fehlerbehebungen bis vor 5.1 (fd41ed9), Release
`v5.0`; `5.1` = das freigegebene 5.1 (7838b78, Build 240.76 im Release
`v5.1`; der Tag `v5.1` zeigt noch auf b7a9c89 – die CI hat beim Erneuern
des Releases den alten Tag stehen lassen); `5.2` = das freigegebene 5.2
(Entscheidung des Nutzers, 14.11.2026; ein Push auf `5.2` erzeugt per CI
das fertige Release `v5.2`); `5.3` = das freigegebene 5.3 (Entscheidung
des Nutzers, 15.11.2026, ein Push auf `5.3` erzeugt das Release `v5.3`,
„neueste“ bis 5.3.1); `5.3.1` = Fehlerbehebungen für 5.3 (15.11.2026,
Release `v5.3.1`); `5.3.2` = 5.3.1 plus DIR /S (15.11.2026, Release
`v5.3.2`; „neueste“ ist seitdem `v6.0`, die 5.x-Releases setzen
`--latest=false`); `5.4` = 5.3.2 plus Rückportierungen aus 6.1
(Entscheidung des Nutzers, 17.11.2026: Speicher wie OS/2 1.x, LOOP/
DoubleSpace/DriveSpace/PACKDISK, DEVLOAD, DMESG, STRINGS, MD5SUM/SHA1SUM,
HEXDUMP/XXD, schnellere Maussuche, Mode-X-Zeiger; Titel/VER „5.4“,
FAPI_VERSION 0528h, Bootsektoren „5.4“; Release `v5.4`, ebenfalls
`--latest=false`). Nach dem Release behoben (17.11.2026, auch auf
main): lief ein DriveSpace-Container beim Kopieren voll, blieben im
Inneren verlorene Ketten – loop.c hielt den Cluster, der nicht mehr
passte, gepuffert, danach scheiterte jeder Zugriff auf andere Cluster
(auch Verzeichnisse), die FAT bekam die Ketten, die Einträge nicht.
Jetzt fragt fat.c `alloc_cluster` vorher `loop_room` (Platz für den
gepufferten und einen neuen Cluster, ungepackt), dbl_load verwirft
einen Cluster, der nicht mehr passt; in QEMU (isapc 4 MB) geprüft:
2-MB-Container voll, CHKDSK/PACKDISK /CHECK/cvfchk/fsck sauber, Inhalte
gleich. SYS /A kopiert jetzt auch `\DOS\MDOS`, `\DOS\SYSTEM\SFBANK` und
`\DEMO`, ATSYS ebenso (vom Nutzer gemeldet; Fix aus main), beide ohne
Systemdateien. `5.x` = Weiterarbeit, die CI
veröffentlicht die Vorabversion `v5.x`; `main` = 6.0.
Zweige anlegen und löschen geht aus der Umgebung (seit 13.11.2026).

## Aktueller Stand: AT-DOS 5.6 zur Prüfung (Zweig 5.6, test-5.6), Weiterarbeit in 5.x

Vorgemerkt (vom Nutzer gemeldet, 03.12.2026, 86Box SCAT, 286 mit 4 MB,
Build 240.184): wechselt man von der Kompatibilitätsbox zurück zur GUI,
hängt die GUI; das Bild ist zerstört (senkrechte Streifen über dem oberen
Teil, Fenster halb neu gezeichnet – Systeminfo zeigt 110 KB frei, 2 MB
Auslagerungsdatei, 0 belegt). Für später, noch nicht untersucht.
Verdacht: Wiederherstellen des Grafikmodus/Schattenbilds nach der Box
(Real-Mode-Ausflug, wenig Speicher).

Beim nächsten Rückport mitnehmen (Wunsch des Nutzers, 03.12.2026): (1) die
Zeichenschicht von 6.6 Stufe 1 (main b315ef8 und folgende: VioDirect, Rollen
über die Latches, Symbol-Zwischenspeicher) – Kernel ohne I/O-Bitmap: der
GUI-Task bekommt vorn IOPL 3 in seinem TSS, hinten IOPL 0 (Portzugriff ->
#GP -> warten wie auf main); nur 640×480×16, 256 Farben (ET4000/Cirrus)
bleiben vorerst beim alten Weg; kein Schattenbild mehr (~150 KB). Danach
den Hänger oben neu prüfen. (2) die Win16-API seit fa0d81a (Registrierung
REGEDIT4, TrueType-Ressourcen, VER, WM_ENTERIDLE, UnicodeToAnsi,
timeSetEvent, 128 Menüs, COMBOLBOX, GUITRACEDLL) per Cherry-Pick; Excel 5
selbst nicht (braucht 2048 LDT-Einträge und mehr Speicher).

5.6 in Arbeit (Auftrag des Nutzers, 01.12.2026: Rückport aus 6.5 mit
Win16 und GUI; er nimmt auf dem 286 eine ET4000 oder Cirrus). Schritt 1
(aa5437b): drittes Codesegment KTEXT3 (KCODE3 270h), LDTs aller Tasks
am Stück im Segment LDTD (512 Einträge, unter 3,5 MB 64), Merker D_ALIAS.
Schritt 2 IPC (02.12.2026): `kernel/sem.c`, `shrseg.c`, `npipe.c`,
`ipc7.c` aus main in KTEXT3 (K3MODS), `kernel/task.h` wie auf main
(`PR(t)` = t – ein Thread je Task, THREAD_CREATE -> FAPI_ERROR, SELF/
STATE/EXIT gehen), Speicher in 256-Byte-Einheiten statt Seiten (shrseg
`PG_LIN(u)` = u << 8, Deskriptorbasis 24 Bit; sem.c RAM-Semaphore mit
Basis | 80000000h), Thunks kf_* am Ende von kernel.c, QHANDTYPE meldet
OF_NPIPE als Pipe. Lehre: k2.h hatte kein Inline-`irq_restore` – sem.c/
ipc7.c riefen es nah aus KTEXT3 ins erste Segment (Kernel-Panik #UD beim
Start); vor jedem Commit nahe Fremdaufrufe der K2/K3-Module prüfen (wdis,
`E8` auf Namen, die nicht im Objekt stehen). IPCTEST überspringt die
Thread-Teile, wenn DosCreateThread scheitert (gleiche Quelle auf main).
Geprüft QEMU isapc 4 MB und 86Box SCAT (286): SEMTEST, SHRTEST S/C,
NPTEST S/C, IPCTEST alles in Ordnung. Erstes Codesegment 65.298 Byte
(222 frei!).
Schritt 3 NE-Lader (02.12.2026): `kernel/neload.c` aus main in KTEXT3
(pg_t = 256-Byte-Einheit, PAGES/PG_LIN dafür, kein Kernel-Alias, NEX je
Task hinter den Modulen im Segment `ne_sel`, keine Ladersperre – jeder
FAPI-Aufruf hält ohnehin klock; NEMOD 6 statt 15 = 25 KB Tabelle, erst
beim ersten NE-Programm). FAPI 64h–67h verteilt `ne_fapi` in neload.c
(erstes Segment voll; Thunks kf_user_str/kf_resolve/kf_mem_get/
kf_seg_free/kf_klog). `ldt_free` überspringt DLL-Einträge (NE_SH),
kf_seg_alias dient jetzt auch VioGetBuf/VioGetPhysBuf. INT n aus Ring 3
(SEG_INTHND der GUI): start.asm `exc13` -> `gp_r3` -> `ne_r3int` mit dem
286-Rahmen (Fehlercode, IP, CS, FLAGS, SP, SS). Platz auf Diskette 1:
COMPRESS und CUT nach HDDOS. Geprüft QEMU und 86Box SCAT mit einem NE-
Testprogramm + DLL (format os2, nur im Scratchpad): Import, LibMain,
DosLoadModule/GetProcAddr, SEG_INTHND mit INT 21h; viermal, MEM gleich.
Erstes Codesegment 65.434 Byte (86 frei!).
Schritt 4 GUI (02.12.2026): `gui/`, `apps/atgui.*`, die FX-Programme
(programm, dateien, notizen, uhr, rechner, sysinfo, gtest, corefont mit
lzx.c), `include/guiproto.h`, `tools/mk{exp,native,icons}.py`,
`rc2dlg.py`, `bp2check.py`, `w16imp.py`, mkfx `--gui` – gleiche Dateien
wie main, build.sh-Abschnitt „GUI (Win16)“; GUI-Dateien kommen über
EXTRA auf die weiteren Disketten (\DOS, \DOS\GUI, \DEMO) und die Platte.
Kernel: SIG_IGNORE (FAPI_SETSIGHANDLER ohne Weiche), `ctrlc_key`
(k2misc.c) für kbd.c, do_break stellt ohne Weiche nichts zu. Ohne
Threads läuft der Ton über die Hauptschleife (mmsystem.c hat den
Rückfall). Dabei auf main behoben (7f2e197, auch 6.5): statischer
PAINTSTRUCT in DefWindowProc (Rechner aus der Shell mit Resten), DC-
Generation, `gui_drive()` für Start von Diskette 1. Geprüft QEMU isapc
4 MB (Shell, HALLOW, Rechner mit Strg+C, Dateien) und 86Box SCAT 286
mit ET4000 (Start von Diskette, GUI von C:, Shell -> Rechner sauber).
Erstes Codesegment 65.456 Byte (64 frei!).
MEM wie auf main (02.12.2026, „/C /P wie unter DOS und eine bessere
Übersicht“): `MEMINFO_V65` füllt k2misc.c `mem_detail` (Einheiten statt
Seiten, Treiber über ihre GDT-Deskriptoren, KSEG_IDX(0) = Bitmap
ausgelassen, LDTD als Taskverwaltung, Sitzungen aus ses[], DLLs/
gemeinsame Segmente über ne_pages/shr_pages, total/free_kb32 mit), der
PROC-Fall ist als `proc_fill5` nach KTEXT2 gewandert (mit PROC_INFO3) –
erstes Codesegment danach 65.198 Byte. Geprüft QEMU isapc 4 MB (zwei CMD:
geteilter Code) und 86Box SCAT. Mit `PROTECTONLY=NO` steht der Kernel
über 1 MB – „Konventionell frei“ ist dann fast alles.
256 Farben (02.12.2026, Auftrag des Nutzers: „Mach noch die 256 Farben
fertig, dann raus mit der Fassung“): Modus `VIO_SVGA8` (5Fh, 640×480×256
über das 64-KB-Fenster) in kernel/vgagfx.c – Chip wie main erkannt
(Kennung im Video-BIOS, dann ein Register, das einen Wert behalten muss;
„cirrus“ klein für das SeaVGABIOS von QEMU), Register: Zeiten von 12h,
Chain-4 und GC5 40h wie 13h, CRTC 13h = 50h (ET4000 14h/17h = 40h/A3h,
Cirrus SR7 Bit 0, 14h/17h = 00h/E3h, GRB = 0), Bank ET4000 3CDh, Cirrus
GR9 in 4-KB-Schritten (`sv_setbank`); `sv_ext(0)` in vga_regs vor jedem
anderen Modus. Kein Sichern beim Wechsel (300 KB): der Puffer ist nur eine
64-KB-Attrappe für Schreibzugriffe im Hintergrund, VioSetPlane scheitert
hinten und liefert nach der Rückkehr 1 = alles neu zeichnen (wie OS/2
VioSavRedrawWait). Oberfläche (gui/gdi.c, gleiche Datei wie main): 8 Bit
je Punkt, Schattenbild in 8 Segmenten zu 64 Zeilen, Palette 0–15 Grund-
farben (feste Farbnummern im Code bleiben), 16–231 Würfel, 232–254 Grau,
255 Weiß; `inv8` Gegenfarbe, `i16` nächste Grundfarbe; `SET GUICOLORS=16`.
`\DEMO\FARBEN.EXE`, GetDeviceCaps für FX-Programme (native.txt hinten).
Dabei aus dem 386-Video des Nutzers (6.5): schnelles BitBlt (fast_row),
Programme/Systeminfo zeichnen weniger neu, Ausgabe in Streifen.
Geprüft: QEMU `-vga cirrus` (FARBEN, Alt+Esc hin und zurück, Shell),
86Box SCAT 286 mit ET4000/W32i (FARBEN mit 256 Farben) und 386DX/40
mit GD5434 ISA (`n386`: FARBEN, Alt+Esc zur Textsitzung und zurück).
Lehre (nur 86Box zeigte es): die Cirrus zeigt ohne CRTC 1Bh Bit 1 nur
256 KB an – ab Zeile 409 erschien der Anfang des Bildes wieder. Version 5.6:
Titel/VER „AT-DOS 5.6“, `FAPI_VERSION` 053Ch, Bootsektoren „5.6“; ein Push
auf `5.6` baut per CI die Testfassung `test-5.6` (Vorabversion, nicht
neueste); erst nach der Freigabe kommt der Schritt für `v5.6` dazu.
Fehlerbehebungen dann auf `5.6` und `5.x`.

SMB ohne Signatur für den 286 (Frage/Wunsch des Nutzers, 22.11.2026):
SMBCLI `-m SMB2` bietet nur 2.0.2/2.1 an (NEGOTIATE ohne Kontexte, 40
Byte) – dann signiert es nur, wenn der Server es verlangt; bei SMB 3
signiert SMBCLI immer, Abschalten am Server allein hilft dort nicht. NET
USE `/NOSIGN` reicht es weiter und merkt es in NETUSE.LST (/RESTORE liest
die Schalter jetzt wortweise). Auch auf main (gleiche Dateien). Gemessen
86Box SCAT (NE2000, SLiRP, Test-Samba): `server signing = auto` + /NOSIGN
300 KB hoch 8 s, 1 MB herunter 38 s; `mandatory` (SMB 2.1, HMAC-SHA256)
68 s / 252 s; vorher SMB 3.1.1 GMAC ~9 min für 1 MB. QEMU: beide Fälle,
Inhalte gleich. SMBCLI danach 64.428 Byte (Grenze 64 KB!).

NET USE „Kein Platz für ein weiteres Netzlaufwerk“ (vom Nutzer in 86Box
gemeldet, 22.11.2026, Z: und N:): je NET-USE-Laufwerk braucht ufs.c ein
Kernelsegment (kseg_alloc) und einen Blockgeräteplatz – mit SB16,
TCPIP, Codepages, KEYB usw. waren die 16 KSEG-Plätze belegt. Jetzt
`NKSEG` 24 (KCODE2 228h statt 1E8h, kern.h/build.sh) und `NBLK` 12. Dazu
war Z: (PRE_DRIVE, Vorlade-Laufwerk der CONFIG.SYS) für immer gesperrt
(DIR Z: „Ungültiges Laufwerk“): die Prüfungen gelten nur noch, solange
`pre_on` steht (`IS_PRE`, auch auf main). Erstes Codesegment danach
65.514 Byte – 6 Byte frei! Vor weiterem Kernelcode Seltenes nach KTEXT2.
Strg+C an der Eingabezeile verwirft sie wie COMMAND.COM (aus main
e9c14a2, `on_break` in read_line). Geprüft QEMU (isapc 4 MB, zwei
Disketten, zwei IDE-Platten, CD, SB16, NE2000, CODEPAGE: vorher der
Fehler, danach Z:/N:, DIR, Strg+C) und 86Box SCAT (Z:, N:, COPY, MEM).
Freier Platz über 2 GB (Wunsch des Nutzers, 22.11.2026, wie main
a812964): FAPI 1Eh mit BX | `FREESPACE_KB` liefert Bytes + KB
(`ifs_driver.space` füllt r[0]/r[1]; fat.c rechnet KB, ufs.c nimmt
`size` von SMBCLI), DIR in CMD zeigt ab 2 GB MB, Stub rechnet KB aus den
DOS-Bytes. Dabei behoben: ufs.c schrieb r[1] schon, der Kernel gab aber
nur ein Langwort – überschrieb die Variable dahinter. Platz: `rom_str`
(MSD) nach `kernel/k2misc.c` (KTEXT2), erstes Codesegment 65.020 Byte.
Geprüft QEMU (Z: „2.474 MB frei“, C: in Bytes) und 86Box SCAT (DIR Z:,
COPY, MSD /S mit BIOS-Namen).
Spiele mit eigenem Takt in der Kompatibilitätsbox (vom Nutzer gemeldet,
22.11.2026: Digger mit schwankendem Tempo bei Bild und Ton): läuft im
Hintergrund ein Programm, macht die Box je 2/4 BIOS-Takte einen Ausflug
zu AT-DOS (RBSLICE) – und jeder Eintritt stellt den Zeitgeber auf
18,2 Hz zurück, das Spiel verliert seinen Takt, bis es ihn neu setzt.
Jetzt prüft der INT-8-Stummel (start.asm `rbs_int8`) den Zähler von
Kanal 0: unter 8000h (schneller als 18,2 Hz) kein Ausflug. Den Vektor
zu prüfen ging nicht – FreeDOS hängt INT 8 selbst um (0070h). Geprüft
mit TT.COM (1000 Hz, 5 s nach der Echtzeituhr): QEMU und 86Box 386DX/40
mit `DETACH CMD /C L.CMD` (Endlosschleife) vorher 58–91, jetzt 5.000
Takte, 86Box SCAT ebenso 5.000; am Box-Prompt bekommt der Hintergrund
weiter Zeit (QEMU). Testfalle: mit `PROTECTONLY=NO` lädt CMD /P die Box
schon beim Start – ein zweites RBOX aus AUTOEXEC.CMD fand dann keine
Shell („Bad or missing Command Interpreter“).
MEM zeigt die Auslagerungsdatei (Wunsch des Nutzers, 22.11.2026, wie
6.1): FAPI_MEMINFO füllt mit CX >= `MEMINFO_V61` (30) `swap_kb`/
`swapped_kb` an derselben Stelle wie main (SWAPPATH=, sw_slots/sw_used),
MEM gibt „Auslagerungsdatei n K, davon belegt m K“ aus. In QEMU (isapc
4 MB, SWAPPATH=C:\SWAP 2048) geprüft.
Danach beim Nutzer auf dem SCAT weiter Ton -> kein Ton -> Ton und eine
um 3–4 s verspätete Todesmelodie, auch ohne Hintergrundlast. Ursache:
Digger fragt die Tastatur über INT 21h 0Bh ab, und RBSHELL glich dabei
einmal je Sekunde die Laufwerke ab (`cds_sync`, INT E0h 12h über RBOX) –
ein Ausflug je Sekunde, auf dem 286 ein CPU-Reset, Zeitgeber danach auf
18,2 Hz. Jetzt legt `rb_entry_prep` bei jedem Eintritt die belegten
Laufwerke (vol[].used/present) in den Stummelblock (Byte 90–93, 94 = A5h),
RBSHELL vergleicht nur diese Maske und ruft cds_sync nur bei einer
Änderung (ohne A5h wie früher je Sekunde). Gezählt über Port E9h in QEMU:
während Digger 0 statt einem Ausflug je Sekunde, IRQ 0 im Spiel 233 statt
49 je Sekunde; NET USE per DETACH bei vorn laufender (dauerhafter) Box,
danach DIR Z: in der Box geht. 86Box SCAT mit TK.COM (wie TT.COM, fragt
dazu die Tastatur über INT 21h 0Bh ab, ohne Hintergrundlast): vorher
186–217, jetzt 5.000 von 5.000 Takten in 5 s.

Setup-Disketten und Netzlaufwerke in der Kompatibilitätsbox (Wunsch des
Nutzers, 22.11.2026: „Das weiterreichen an die Penalty-Box nicht
vergessen. Auch hier, einfach mehrere Disketten erstellen, auch mit
setup Programm. Wie in Version 6.x“): build.sh – Diskette 1 `dos5.img`
(Stamm, \DOS mit SETUP.EXE, \DOS\SYSTEM mit NE2000/TCPIP/FIREWALL.INI,
**\DOS\MDOS** – anders als 6.x, weil der SCAT von Diskette startet und die
Box sonst fehlt; 51 KB frei), `autoexec.fd` mit `SETUP /START`, Rest
(`EXTRA`: Zeichensätze, HDDOS, Demos) der Reihe nach auf `dos5-2.img`
ff. (je Datei geprüft, ob sie passt; heute zwei Disketten), SETUP.ID wie
6.x. `apps/task_setup.c` von main (Titel „AT-DOS 5“, Erkennung nur
NE2000, kein FAT32). CI veröffentlicht `dos5*.img`. RBSHELL `cds_sync`
(wie BOXSHELL von 6.x): Abgleich der CDS mit INT E0h 12h bei INT 21h
4Bh/0Eh und bei Tastaturfunktionen 01h–0Ch höchstens einmal je Sekunde
(BIOS-Takt) – die dauerhafte Box (PROTECTONLY=NO) läuft schon, wenn NET
USE kommt. NET (task_net.c, auch main) sucht SMBCLI/NET1 auch im PATH.
Geprüft: QEMU isapc 4 MB (SETUP auf leere Partition: FORMAT, beide
Disketten, Start von C: mit freigeschalteter NE2000/TCPIP, Inhalt gleich
atdos-hd.img bis CONFIG.SYS/TEMP, fsck sauber; dauerhafte Box: NET USE
danach, in der Box DIR/COPY/MD/TYPE auf E:, nach NET USE /DELETE weg),
86Box SCAT (SETUP auf leere IDE-Platte mit Diskettenwechsel, NE2000
erkannt, Inhalt gleich; Start von Diskette 1, NET USE, in der Box DIR und
MD auf E:).

Samba/SMB aus 6.3 auf 5.x (Wunsch des Nutzers, 22.11.2026: „Dann noch
rein damit in die 5.x“ – **bewusst außerhalb der Zeitlinie**: der Nutzer
will auch auf der 286-Linie Daten übers Netz tauschen). Programme
wörtlich von main (SMBCLI, NET, NET1, KINIT/KLIST/KDESTROY, DOMJOIN,
LOGON, HOSTNAME; crypto/smb3c/sha512/krb5/krbcrypt/ldapc/tz/rnd), nur auf
der Platte (`HDDOS`). TCPIP.SYS/sock.h/tcp.h von main (NET_HOSTNAME, SRV,
TIME_WAIT). Kernel: `ENTMIX` (286-Fassung, start.asm irq1/irq_common,
`ent_pool`) + FAPI 5Ch DosRandom, FAPI_SETENV `ENV_CALLER`,
`kernel/ufs.c` in KTEXT2 (aus main, Thunks kf_proc_run/kf_kseg_free/
kf_drv_busy/kf_net_who, `irq_restore` inline; Auftrag wartet mit
proc_block **unter der einen Kernelsperre** – der Dienst SMBCLI --serve
braucht nur sperrfreie FAPI (UFS, NET); ohne Freigabemodi und
FAPI_FILELOCK), `DRV_UFS` (-3), FSI_REMOTE in QFSInfo, ufs_task_end.
Dabei behoben (alter Fehler): `disk_blk` zählte Loop-Geräte (drv -2)
mit – jetzt nur drv >= 0. Kernel danach Code 65.427 + 51.049 (erstes
Segment: 93 Byte frei!), Daten 53.014. Geprüft: QEMU isapc 4 MB ne2k_isa
gegen Samba 4.19 (SMBCLI 3.1.1 GMAC, NET USE, COPY 1 MB hin/300 KB zurück
bytegleich, MD, DIR, NET USE /DELETE, NET TIME) und 86Box SCAT (286/25
MHz, NE2000 300h/IRQ 10, SLiRP, Start von Diskette mit C: über IDE.SYS:
NET USE, COPY 1 MB in ~9 min – die Signatur kostet auf dem 286 –, 300 KB
hin, beide bytegleich). Testfalle: NET sucht SMBCLI in \DOS des
COMSPEC-Laufwerks – Start von Diskette braucht `SET COMSPEC=C:\CMD.EXE`.
Ungeprüft auf 5.x: Kerberos/DOMJOIN/LOGON (gleicher Code wie main).

AT-DOS 5.5 ist fertig (Entscheidung des Nutzers, 20.11.2026: „freigeben
bitte“, nach seinen Tests auf SCAT und mr286 – Lotus Works mit und ohne
LTEMM, MSCDEX in MSD, CONFIG.SYS über 4 KB): Zweig `5.5` = Stand der
Freigabe, ein Push dorthin baut per CI das Release `v5.5`
(`--latest=false`, neueste bleibt `v6.2`) und löscht `test-5.5`.
Fehlerbehebungen für 5.5 auf `5.5` und `5.x`; `5.x` baut weiter die
Vorabversion `v5.x`.

F8 beim Start und CONFIG.SYS bis 8 KB (wie 6.2/main, Wunsch des Nutzers
„überall“, 20.11.2026; Anlass auf 6.2: in EDIT gespeichert – CR LF statt
LF – wurde die CONFIG.SYS über 4 KB und still übergangen): `startup[8192]`
(DGROUP 51.898), read_cfg meldet eine zu große Datei; start.asm sammelt
im Real Mode F8 aus dem BIOS-Tastenpuffer (`boot_f8`), kernel.c
`f8_wait` (1 s), `cfg_ask` je Zeile (J/Eingabe, N, Esc = Rest ohne
Fragen), `step_arg` -> CMD `/STEP` (`step_ask`: AUTOEXEC.CMD und jede
(F8 gilt nur für die AUTOEXEC.CMD beim Start – CMD setzt `step` danach
zurück; vom Nutzer gemeldet: ein späterer Aufruf fragte weiter.)
Zeile außer REM). Erstes Codesegment 65.035 Byte (485 frei!). Geprüft:
QEMU (Platte, MOUSE/IDE übersprungen, AUTOEXEC.CMD) und 86Box SCAT von
Diskette (F8 ab dem Einschalten, MOUSE.SYS übersprungen).

F5-Notstart und `BASEDEV=` wie main (Entscheidung des Nutzers, 24./
25.11.2026; Entwurf `docs/NOTSTART.md` auf main, Abschnitt „5.x“): ohne
INT-13h-Rückfall – fehlt das Startlaufwerk, bleibt es bei „Startpartition
nicht gefunden“. start.asm merkt F5 (3Fh) in `boot_f5`; kernel.c
`config_sys` liest in zwei Durchgängen (erst `BASEDEV=` wie DEVICE=, dann
der Rest – im Notstart nicht), keine Auslagerungsdatei/LOOP=, NOTSTART=1
in der Systemumgebung, „Notstart“ in der Statuszeile; preload.c lädt
BASEDEV= vor (im Notstart nur das). CMD /P meldet den Notstart und
vorgemerkte Prüfungen und lässt AUTOEXEC.CMD aus; RBOX liest DOSBOX.INI
nicht, RBSHELL die AUTOEXEC.BAT nicht (INT E0h 13h AH Bit 1). SETUP
behandelt BASEDEV= wie DEVICE=; die mitgelieferte CONFIG.SYS lädt AHA154X,
IDE und NCR5380 über BASEDEV=. Platz: der CONFIG.SYS-Start (F5/F8-Fenster
`cfg_wait`, `cfg_ask`, `cfg_skip`, `cfg_step`) liegt jetzt in k2misc.c
(KTEXT2, Thunks kf_vio_kputs/kf_env_set) – erstes Codesegment 65.129
Byte (391 frei). Geprüft: QEMU isapc (Notstart, F8 mit BASEDEV= zuerst,
Box mit und ohne AUTOEXEC.BAT, normaler Start) und 86Box SCAT
(Start von der Adaptec-Platte über BASEDEV=AHA154X.SYS, Notstart, Box
mit und ohne Notstart).

IPv6 wie 6.2/main (20.11.2026, vom Nutzer am echten LAN gemeldet):
net/ip6.h, tcpip.c, sock.h von main – je Karte globale und ULA-Adresse
(fd00::), ULA-Ziele bekommen die ULA als Absender, sonst die globale;
vorher nahm TCPIP.SYS nur das zuletzt angekündigte Präfix. Geprüft auf
main in QEMU (gleicher Quelltext, auch dort mit -2 übersetzt).

5.5 (Wunsch des Nutzers, 19.11.2026: „Falls da noch was aus 6.2 fehlen
sollte, noch backporten. Branch erstellen.“ – er testet; Fehler werden
auf `5.5` und `5.x` behoben, danach Release `v5.5`): 5.4 plus das Netz
aus 6.2. Kernel: `kernel/net.c` (KTEXT2 statt KTEXT4; Task und Programm-
name über `kf_net_who`, weil `task[]` hier static ist), `OF_SOCK`,
`kf_sock_new/id`, DevHlp 23–31 (DH_NETREG … DH_KLOG), FAPI 5Bh, net_poll
im Scheduler-Durchlauf (kein preempt – kooperativ), DETACH ohne Konsole
(`task.nocon`, `EXEC_DETACH`), DH_CLAIM -> 0 und PCIREAD/PCIWRITE -> 1
ausdrücklich (vorher fiel CLAIM auf FFFFh = „belegt“: NE2000 fand keine
Karte). Vorladen bis vor die EBDA (preload.c wie 6.x, sonst passte
TCPIP.SYS nicht mehr). Treiber/Stapel/Werkzeuge wörtlich von main:
NE2000.SYS, TCPIP.SYS (beide schon 286), PING, IPCONFIG, NSLOOKUP, NC,
NETSTAT, FIREWALL, WGET, FTP, TELNET, SNTP – nur auf der Platte (Diskette
24 KB frei), FIREWALL.INI in \DOS\SYSTEM. XCOPY /I. FAPI_VERSION 0532h
(VER „5.50“). CI: Zweig `5.5` -> Testfassung `test-5.5`. Kernel danach
Code 64.582 + 47.729, Daten 47.696 Byte. Geprüft: QEMU isapc 4 MB mit
ne2k_isa (DHCP, SLAAC, PING, WGET 1 MB und chunked, NC-Upload 1 MB – MD5
gleich, XCOPY /I, DETACH NC nimmt keine Tasten, fsck sauber) und 86Box
SCAT (286/25 MHz, 4 MB, NE2000 300h/IRQ 10, SLiRP; Start von Diskette,
DEVLOAD NE2000/TCPIP von C: – „16 Bit“, DHCP, link-lokale IPv6-Adresse,
PING, WGET 1 MB mit 54 KB/s, NC-Upload 1 MB, MD5 beider gleich, DETACH NC
lauscht, VER danach normal, NETSTAT zeigt ihn, SHUTDOWN, fsck sauber).


5.3.1 (Entscheidung des Nutzers, 15.11.2026): Fehlerbehebungen aus 6.0 –
`load_driver` gab einen Treiber ohne Gerät nicht frei (`n` = Seiten-
zahl wurde für die Namenslänge benutzt, `mem_free(u, n)` lief danach
mit dem falschen Wert), DosEject setzt vorher das Sauber-Bit
(`ifs_clean`, aus ifs_shutdown herausgelöst), die Laufwerksliste nennt
eine leere Wechselplatte „Wechselplatte, kein Medium“. Titel/VER „5.3.1“
(Titelzeile: Trenner zwei Spalten weiter), FAPI_VERSION bleibt 051Eh
(Schnittstelle unverändert), Bootsektoren melden weiter „5.3“ (kein
Platz). Zweig `5.3.1` -> Release `v5.3.1` (neueste). In QEMU (isapc,
2 MB) geprüft: Start, VER, XCOPY, MEM, SHUTDOWN, fsck sauber.


5.3 (Entscheidung des Nutzers, 15.11.2026: „Tools sind ja hinzu-
gekommen“): 5.2 plus aus 6.0 die Packprogramme GZIP/GUNZIP, TAR, ZIP/
UNZIP, UNARJ/UNZOO/UNLHA, LHA/ARJ/ZOO, 7ZDEC/7ZA (Quellen wörtlich von
main: flate.c, arcutil.c, lzh.c, lzhenc.c, lzpack.c, unarc.c, lzma.c,
lzmaenc.c, bcj.c), CAT, `\DOS\LINUX.MAC` (Beispiel in AUTOEXEC.CMD), der
Lesemerker in fat_readdir (DIR großer Verzeichnisse, 962fe91) und die
Musterteilung am letzten Punkt (util.c, CMD, GREP). Packer nur auf
atdos-hd.img (`HDDOS`), gebunden + LFN wie auf main. Grenze: 16 LDT-
Einträge je Task (14 frei) – 7ZDEC entpackt große Wörterbücher über die
Zwischendatei, 7ZA bleibt bei 128 KB Wörterbuch (lme_open halbiert, bis
es passt). Titel/VER „5.3“, FAPI_VERSION 051Eh. In QEMU geprüft: 7ZA
-mx=9 (7-Zip „Everything is Ok“), 7ZDEC x eines 7-Zip-Archivs mit 4-MB-
Wörterbuch über die Zwischendatei (Inhalte gleich), gzip -k (zcat
gleich), TAR czf (GNU tar liest es), ZIP + UNZIP -t (Info-ZIP fehler-
frei), LHA/ARJ/ZOO a + UN* t (lhasa und arj t sauber), CAT -n gleich GNU
cat, DIR \DOS vollständig, fsck sauber.


5.2 (Entscheidung des Nutzers, 13.11.2026, nach Phase 6 auf main): aus
6.0 zurück kommen Kleinkram (CMD-Umleitung mit "...", MSD, OPL3-
Erkennung, ISO 9660:1999/Rock Ridge, CONVERT /LFN für FAT12/16), Länder/
Codepages/Tastatur (COUNTRY=, CODEPAGE=/CHCP, KEYB in Unicode, Unicode-
Dateinamen) und Platten/Ton (Wechselplatten an AHA154X/NCR5380, EJECT,
IDE LBA48, AWE32-Wavetable). Kein FAT32, kein VESA. Titel/VER „5.2“,
FAPI_VERSION 0514h. FAPI-Nummern bleiben über beide Linien eindeutig:
55h = DosRBox (nur 5.x), DosEject ist auf beiden 57h.
Kleinkram erledigt (in QEMU geprüft): CMD-Umleitung nach `"Name mit
Leerzeichen"` (take_name), MSD und DOS-Stub (fapidos.c) wörtlich von
main – MSD erkennt fehlendes DosBusInfo/total_kb32 selbst und nimmt die
Version jetzt aus DosGetVersion („AT-DOS 5.20“); dafür in fapi_abi.h
FAPI_BUSINFO + BUS_*/fapi_pcidev/fapi_res/fapi_pnpdev (5.x antwortet
FAPI_ERROR), fapi_meminfo mit total/free_kb32 und box_kb (5.x lässt sie
0), DosMemInfo übergibt sizeof, KEY_EXT in fapi.h. SB16.SYS opl_detect
wie main (OPL2-Spiegel, NEW vor dem Bank-1-Test), fm_load schreibt
D0h–D8h mit dem Wert von C0h–C8h. CONVERT.EXE (nur /LFN; /FS:FAT32 ->
„erst ab AT-DOS 6.0“, Prüfung über DosGetVersion, dieselbe Quelle wie
main), task_ufat.c/ufat_e2v.c/ufat_lfn.c/ufat_undel.c von main (/LFN,
W-Sätze, UNDELETE-Anzeige der Dateiangaben). Geprüft: zweite FAT16-
Platte, lange Namen per CMD angelegt, CONVERT D: /LFN:VFAT (mtools zeigt
die VFAT-Namen, fsck sauber), /LFN:EA zurück (DIR gleich), CHKDSK, MSD.
fat.c im zweiten Codesegment wie auf main (03d3b31 übernommen: `__far`
in ifs.h, Thunks kf_blk_*/kf_kseg_alloc), dazu `kf_rtc_stamp` (auf 5.x
liegt rtc_stamp noch in kernel.c). Danach Code 51.019 + 30.584 Byte –
Platz für Unicode/Codepages im ersten Segment. Mit dmpobj geprüft:
fat.o ruft nichts Nahes außerhalb, kernel.o nur ferne ifs_*/vol_*.
In QEMU: XCOPY C:\DOS nach „D:\Kopie von DOS“ (Inhalte gleich, fsck
sauber), CHKDSK, RBOX sieht D:.
Unicode Stufe 1 aus main (fb8845f übernommen; in QEMU geprüft: Diskette
mit 日本語.txt, Ελλάδα 2026.txt, α░β Test.txt, Кириллица\Привет мир.txt
per mtools -> XCOPY A:\ D:\UNI\ /S auf ein EA-Laufwerk -> CONVERT D:
/LFN:VFAT -> mtools zeigt alle Originale, fsck sauber). Anders als auf
main: kein Sprungindex, darum liegt das Namensgedächtnis direkt hinter
dem EA-Namenspuffer (`UNI_OFF` = EA_CSIZE, ein Kernelsegment über
fat_ksel, auch für ea_load), kein Kontext je Task; `current` in
kernel.c nicht mehr static. drv.h: DH_UNINOTE 20 und DH_KSEG 19 mit
denselben Nummern wie main (14–18 gibt es auf 5.x nicht).
COUNTRY= und Codepages aus main (4103300, 36f6b24; in QEMU geprüft mit
`COUNTRY=001` + `CODEPAGE=850,437`: DIR/DATE im US-Format, CHCP zeigt
850 und 850 437, TYPE von 9Dh/D5h unter 850 Ø/ı, unter 437 ¥/╒, CHCP
852 abgelehnt; RBOX: FreeDOS-DATE „mm-dd-[cc]yy“, danach in AT-DOS
wieder Zeichensatz 850). Kein BOX_READ auf 5.x: RBOX.EXE trägt Land
und Codepage beim Laden des Abbilds selbst in die Box-CONFIG.SYS ein
(`ctry_patch` + `box_cp` wie main, Land aus %COUNTRY%, Codepage über
DosGetCp). cp_fontlin aus base_lo/base_hi der GDT (5.x hat kein
desc_base). ISO9660.IFS ganz von main (ISO 9660:1999, Rock Ridge,
Codepage über DH_CPTAB 21).
KEYB in Unicode aus main (5759162; in QEMU mit `CODEPAGE=850,865,852`
geprüft wie dort: GR eingebaut, DK unter 850 mit Feststelltaste, unter
437 „5 Zeichen fehlen“, PL unter 852 mit Ó/ł). KbdGetLayout mit CX ≥ 278
bleibt (RBOX): liefert Kopf + 3 × 90 abgeleitete Bytes aus kbd_sel, Byte
3 auf 1 gesetzt. In der Box kommen die Bytes der Codepage an (DK unter
850: æ ø å Æ), angezeigt mit dem ROM-Zeichensatz 437 – das Video-BIOS
lädt ihn beim Moduswechsel der Box; dafür bräuchte die Box DISPLAY.SYS.
KEY_EXT, Stub, MSD, TASKMAN usw. wie main.
Vorladen beim Plattenstart nach 80000h (60 KB, 16 Dateien) wie main
(104dd70): mit dem größeren ISO9660.IFS passten die Treiber der
Standard-CONFIG.SYS nicht mehr in 0600h–7BFFh („ISO9660.IFS: nicht
gefunden“). Der Bereich geht erst nach CONFIG.SYS an die Speicher-
verwaltung (auch im Fall kmoved, `pc`). In QEMU geprüft: Rock-Ridge-CD
(genisoimage -R) zeigt „Ein ziemlich langer Dateiname über Größe.txt“,
MEM danach gleich bis auf das geladene Modul.
Platten und Ton aus main (in QEMU geprüft: PLAY KLANG.WAV über SB16 im
Mitschnitt, EJECT der CD am IDE – danach „keine CD eingelegt“; 160-GB-
Platte mit FAT16-Partition ab Sektor 300.000.000: TYPE, COPY dorthin,
Kopie gleich, fsck sauber). Treiber ide.c/aha154x.c/ncr5380.c/sb16.c/
awe.h, drvlib.h und drv.h wörtlich von main (dcrt0 bleibt `cpu 286`);
ide.c: `outl` nur mit `_M_IX86 >= 300` als 32-Bit-OUT, sonst zwei Wort-
OUT (ohne PCI gibt es auf 5.x keinen Busmaster, wird nie gerufen).
Kernel: Wechselplatten aus d0e8795 (rem_media/blk_chg/rem_locate/
vol_check, mit dem einen `req` statt Treibersperren), bsize-Bits 12–14
(Sperrgruppe) ausmaskiert, FAPI 57h DosEject + blk_eject, AUD_AWE ->
AR_AWE, DH_KSEG (19). DH_PCI*/DH_CLAIM gibt es nicht – Standardantwort
FFFFh (pci_find: keins; claim wird nicht ausgewertet). EJECT.EXE und
AWELOAD.EXE von main. AWE und Wechselplatten an AHA/NCR5380 nur in
86Box prüfbar (QEMU hat beides nicht).
DOSKEY-Makros (Wunsch des Nutzers, auch 5.2; in QEMU geprüft): in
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
Kernelsegmente (vom Nutzer gemeldet: nach AWELOAD spielte IMF nicht –
„keine FM-Synthese“): mit 12 GDT-Plätzen scheiterte schon AWELOAD am
zweiten Zonen-Segment, danach fehlte der Platz für das FM-Segment
`fm_sel`. Wie main 6.0: `NKSEG` 16, KCODE2 1E8h (kern.h, build.sh;
kernel.c prüft beim Übersetzen KCODE2 == KCODE2_IDX · 8). FmOpen meldet
dann FAPI_ERR_FULL. In 86Box (486, AWE32 ohne PnP) geprüft: AWELOAD
mit SYNTHGS, danach IMF und MID.
Vom Nutzer auf dem SCAT-286 in 86Box bestätigt (Abbild mit NKSEG 16 –
also keine 386-Befehle aus dem 6.0-Code durchgerutscht): von CD nach C:
(IDE) und D: (SCSI) kopiert, CHKDSK /F auf beiden ohne Fehler; AWELOAD,
danach IMF und MID mit Ton; COPY in RBOX, CHKDSK danach sauber.
Ebenso bestätigt: KEYB PL und KEYB DK (Zeichen werden angezeigt),
EJECT wirft die CD aus.
AWELOAD sucht Klangbänke in X:\DOS\SYSTEM\SFBANK (Wunsch des Nutzers,
build.sh legt es an), Rückfall \DOS\SYSTEM\SYNTHGM.SBK – wie main.
Gebunden auch XCOPY, MOVE, DELTREE, CHOICE, REPLACE, LABEL, MSD (vom
Nutzer vermisst: XCOPY ging in RBOX nicht); Stub übergeht das Phantom-
laufwerk B: (440Eh). In QEMU in RBOX geprüft.
Vom Nutzer bestätigt: SBK-Dateien in RBOX per XCOPY von CD nach
\DOS\SYSTEM\SFBANK kopiert, AWELOAD lädt sie von dort.
Mitgelieferte CONFIG.SYS (Wunsch des Nutzers): alle Schlüsselwörter und
Treiberschalter mit REM-Erklärung, Ungenutztes als REM-Beispiel, dazu
die RBOX-Einstellungen (PROTECTONLY, RBXMS, RBSLICE, RBRESET); AHA154X
mit DEVICE. Grenze 4 KB (heute 3,4 KB). Neue Schlüsselwörter dort mit
eintragen.

Entscheidung des Nutzers (11.11.2026): Die 5.x-Linie ist mit 5.1 vorerst
abgeschlossen. Was später aus 6.0 zurückportiert wird, wird AT-DOS 5.2
(Zweig `5.x`, dann Titel/VER „5.2“ und Release `v5.2`).
VESA für FAPI-Programme in 5.x: verworfen (Entscheidung des Nutzers).
Moduswechsel ginge über den Reset-Ausflug wie RBOX, aber jeder
Fensterwechsel bräuchte einen Chip-Treiber (ET4000 3CDh usw.) oder
einen Reset je Bank. SVGA-Programme laufen in der 5.1-Box direkt auf
der Karte (SVGA-Zustand nach Alt+Esc nicht gesichert).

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
MIXER), Lizenz GPL-2.0-or-later. Getaggt als `v5.0`, Zweig `5.x` für
Fehlerbehebungen; `main` wird 6.0.
Plan (Entscheidung des Nutzers): 6.0 auf `main`;
asynchrone Plattenzugriffe in 6.0 bauen (Sperren je Gerät statt `klock`,
ohne 386-Abhängigkeit) und danach nach 5.x zurückübertragen. 5.1
(Kompatibilitätsbox) zurückgestellt – die echten DOS-Boxen in 6.0 gehen vor.
Aus 6.0 übernommen (Build 240.n, in QEMU mit 16 und 4 MB geprüft): REN
mit Platzhaltern (`ren_pat`), FC mit Platzhaltern (`apps/namepat.h`, auch
COMP), SHUTDOWN `/NOW`/`/T:n`, MSD-BIOS-Name ab „(C)“/„Copyright“,
QCURDIR nicht mehr ohne Kernelsperre (liest für Programme ohne LFN-Merker
die Platte, während ein anderer im Treiber schläft), dynamischer Cache
`CACHE=kb,s,max` wie in 6.0 (`bc_minch`, `bc_rsv`, `cache_max`; RAM =
mem_conv_kb + mem_ext_kb; DosCacheInfo mit CX = Größe liefert min/max).
Geprüft: 16 MB -> Cache 1.024 -> 7.920 KB; 4 MB: 1.776 KB, drei TASKB
(1.920 KB) gleichzeitig ohne Fehlschlag, danach wieder 1.776 KB; XCOPY,
CHKDSK, fsck sauber. Unbekannte FAPI-Nummern (51h–53h aus 6.0) liefern
FAPI_ERROR.
Dazu TASKMAN (FAPI 54h DosProc, `proc_prot`, kind immer 0, Größe aus
256-Byte-Einheiten >> 2) und Strg+Umschalt+Esc (`kbd_tm_req`,
`taskman_key` im Scheduler bei freier Sperre); in QEMU geprüft (/L, /K
tail mit DETACH TAIL -f, Taste öffnet ihn in neuer Sitzung). Erstes
Codesegment danach 62.534 Byte. Testfalle: ein DETACH-MORE liest von der
Tastatur und nimmt CMD die Eingaben weg.

**5.1 (Kompatibilitätsbox, in Arbeit auf diesem Zweig)** – Entwurf mit
dem Nutzer: eine DOS-Sitzung im echten Real Mode mit dem FreeDOS-Abbild
(8086-Bau) wie in 6.0, Festplatten sieht die Box nicht, A: = Abbild über
einen INT-13h-Haken, AT-DOS-Laufwerke über den Redirector (INT E0h);
jeder Aufruf ein Ausflug in den PM (hin per LMSW, zurück per Reset, auf
dem 386 per PE löschen – erlaubt, Entscheidung des Nutzers). AT-DOS steht,
solange die Box vorn ist. Stufen: 1 Kernel über 1 MB, 2 Wechsel mit
leerer Box, 3 INT 13h/INT E0h -> FreeDOS startet, 4 Redirector/Bild-
schirm/Tastatur/PIC/PIT/287, 5 AT-DOS läuft je Takt weiter, später UMBs.
Stufe 1 erledigt (in QEMU geprüft: Platte und Diskette, 16/2/1 MB, XCOPY
\DOS, COPY auf A: + FC /B, CHKDSK, SHUTDOWN, fsck sauber, Kopien gleich):
`kmove_prep` (aus gdt_build, noch im Real Mode) legt bei A20 und mindestens
512 KB erweitertem Speicher DMA-Puffer (100000h), Bitmap (101000h) und
den Kernel (103000h, Code + Daten wie ab 10000h; inzwischen 110000h ff., s. u.) über 1 MB; die GDT
entsteht gleich mit den neuen Basen. start.asm `kmove` kopiert danach
10000h..bss_end per INT 15h/87h in 32-KB-Stücken (A20 danach neu an;
scheitert es, `kmove_fail` und gdt_build noch einmal für unten), der
Sprung nach KCODE:pm_entry landet in der Kopie. kern.h: KCODE_LIN/
KDATA_LIN/DMABUF_LIN/MEMMAP_LIN sind jetzt Variablen (`kcode_lin` …,
`kmoved`); mem_init gibt 10000h–640 KB frei, `mem_reserve` belegt den
Kernelbereich über 1 MB. Damit sind 0–640 KB bis auf 0–FFFFh (BIOS,
Vorladebereich, alter DMA-Puffer/Bitmap) frei – Programme bekommen
109 KB mehr konventionellen Speicher, die Box später alles.
Vom Nutzer auf dem SCAT in 86Box (16 MB) bestätigt: Start über den
Adaptec (drei Platten + CD), MEM 109 KB Kernel, Cache 7.936 KB;
Dateien auf Adaptec- und IDE-Platte kopiert, CHKDSK auf beiden sauber.
Danach: Kernel ab 110000h statt 100000h (`KMOVE_BASE`) – die HMA
(100000h–10FFEFh) bleibt frei für DOS=HIGH in der Box, mem_init belegt
sie. mem.c sucht zuerst ab 1 MB (`try_range`), erst dann darunter, damit
0–640 KB möglichst frei bleibt.
Stufe 2 erledigt (386-Weg in QEMU geprüft: RBTEST läuft im Real Mode,
CR0.PE = 0, BIOS-Takt zählt; Alt+Esc zurück, in der zweiten Sitzung VER,
DIR, XCOPY; Alt+Esc wieder in die Box, Text da, Tippen geht; `q` ->
„Box beendet.“; fsck sauber). FAPI 55h `DosRBox` (RB_LOAD Selektor +
Länge eines .COM, RB_RUN -> RB_SWITCH/RB_EXIT, RB_FREE), `RBOX.EXE`
(apps/task_rbox.c), Test `\DEMO\RBTEST.COM` (apps/rbtest.asm, 8086).
kernel.c `rb_load`: Box = 0–(640 KB - 8 KB) (`mem_is_free`/`mem_reserve`,
nur bei `kmoved`), PSP 1000:0000, IVT 9/20h/E0h auf den Stummel (alte
Werte in `rb_ivt`, rb_free stellt sie und 413h zurück), Stummel
`rbs_code` (start.asm) mit Zustandsblock am Ende des konventionellen
Speichers (`rb_lin`, Text der Box ab +400h). `rb_run`: wartet, bis die
Sitzung vorn ist, blk_flush, 287 sichern, 40:67 = Stummel, CMOS 0Fh =
0Ah, `rb_enter` (start.asm): PIC auf 08h/70h, PIT 18,2 Hz; 286: 8042-
Reset (`out 64h, FEh`), 386: LIDT Real-Mode-IVT, Sprung in den Stummel
über SCRATCH/SCRATCH2 (Basis rb_lin) und PE löschen. Stummel `rbs_entry`:
PIC-Masken, INT 10h 03h, Text + Cursor zurück, IRET in die Box. Zurück
(Alt+Esc über INT 9, INT 20h, INT E0h): Register, Masken, Cursor und
B800 sichern, LGDT/LMSW, `rb_reentry` (KCODE): Stack, IDTR, Busy-Bit des
TSS löschen, LTR, LLDT. Danach pic_pit_init, A20, 287, Takte des BIOS
(46Ch) auf den Kerneltakt, `vio_rehw` (Textmodus + redraw), kbd_flush.
Lehre: die alte IVT muss zurück – sonst zeigt INT 9 beim zweiten RBOX
auf den eigenen Stummel (Hänger). Der 286-Weg ist in QEMU nicht prüfbar:
dessen 8042-Reset startet die Maschine neu (SeaBIOS bootet, CMOS 0Ah
wirkt nicht) – nur auf dem SCAT in 86Box. Erstes Codesegment danach
64.969 Byte (seit Stufe 3 liegt der Box-Code in KTEXT2). Vom Nutzer auf dem SCAT
(286, Reset-Weg) bestätigt: START CMD, RBTEST in der Box, hin und her
gewechselt, XCOPY in der anderen Sitzung, `q` zurück zu CMD.
Stufe 3 erledigt (in QEMU geprüft, 386-Weg: RBOX startet FreeDOS bis
`A:\>`, VER, DIR; START CMD, Alt+Esc hin und her, dabei XCOPY \DOS und
CHKDSK in der anderen Sitzung, EXIT -> „Box beendet.“, Strg+Alt+Entf
beendet die Box, fsck sauber, Kopien gleich): Box-Code in
`kernel/rbox.c` (KTEXT2, Thunks kf_mem_is_free/kf_mem_reserve/kf_vio_fg,
in kernel.c kf_sleep_ticks/kf_cur/kf_cur_ses und `kf_rb_hw` = blk_flush,
287 sichern, Fenster für den 386-Weg, rb_enter, danach PIC/PIT, A20,
287, vio_rehw, kbd_flush); der Stummel liegt in KTEXT2 (start.asm) und
ab rb_lin + 80h (erst lagen neue Felder des Zustandsblocks über seinem
Anfang), Stapel bis 2000h. Erstes Codesegment danach 63,5 KB. FAPI
RB_BOOT (Größe in KB, 160–2880) belegt das Abbild per mem_alloc im
erweiterten Speicher (unter 16 MB), RB_IMG hängt Stücke an (das erste
liefert Bootsektor nach 0:7C00 und Geometrie aus dem BPB), RB_RUN startet
bei 0:7C00 mit DL = 0. `rb_common` sichert IVT und BIOS-Daten (0–4FFh)
nach rb_lin + 1400h, rb_free stellt sie ohne 46Ch zurück. Stummel:
INT 13h Laufwerk 0 = Abbild, gelesen per INT 15h/87h des BIOS aus dem
erweiterten Speicher (kein Ausflug zu AT-DOS je Sektor – auf dem 286
wäre jeder ein Reset), Schreiben -> 03h schreibgeschützt, 08h aus dem
BPB, andere Laufwerke 80h (410h: ein Diskettenlaufwerk, 475h = 0);
INT 15h: 88h meldet 0, 87h/89h/E801h/E820h abgelehnt (der erweiterte
Speicher gehört AT-DOS – HIMEM/RAMDRIVE finden nichts); 4Fh (Tastatur-
abfang des BIOS) erkennt Alt+Esc (Taste verbraucht, CF = 0) und
Strg+Alt+Entf (Box beenden statt Neustart des Rechners). Lehre: der
INT-9-Haken las Port 60h ein zweites Mal – QEMU legt dann schon das
nächste Byte nach, bei Strg+Alt+Entf ging Alt verloren und das BIOS
startete neu; INT 9 liest jetzt nur noch, solange das BIOS kein 4Fh
ruft (Merker +72). FreeDOS biegt INT 9 über STACKS um – der Haken
bleibt dahinter erreichbar. INT E0h AH = 01h beendet die Box (AL =
Rückgabewert, RB_RUN liefert ihn in AH, RBOX gibt ihn per DosExit
weiter); andere INT-E0h-Aufrufe -> AX = FFFFh. FreeDOS-Kern als
8086-Bau (`XCPU=86`, „808x compatible“, `tools/freedos.sh`), FreeCOM wie
in 6.0 (Watcom baut 8086-Code), Startabbild `build/freedos.img` ->
`\DOS\MDOS\FREEDOS.IMG` mit `RBSHELL.COM` (apps/rbshell.asm: startet
`A:\COMMAND.COM A:\ /E:1024`, nach EXIT INT E0h 01h). `RBOX` ohne
Argument nimmt das Abbild des Startlaufwerks (COMSPEC), `RBOX x.IMG`
ein anderes, `.COM` wie Stufe 2. Offen: Tastatur in der Box US (BIOS-
Belegung, kein KEYB), AT-DOS-Laufwerke (Redirector, Stufe 4), Bild nur
Text 80×25 beim Wechsel, 287-Zustand der Box geht beim Wechsel verloren.
286-Weg nur auf dem SCAT prüfbar (dort ruft auch INT 15h/87h des BIOS
selbst einen Reset).
Erster Test auf dem SCAT: FreeDOS startet, VER/DIR gehen, aber EXIT und
Task-Wechsel enden mit „Invalid Opcode at 00B1 F000“ und danach „Bad or
missing Command Interpreter“. Grund: nach jedem Reset (Rückkehr in die
Box, jedes INT 15h/87h) nimmt das AT-BIOS 0030:0100 als Stapel – mitten
in der IVT (300h–3FFh, Vektoren C0h–FFh) – und überschreibt INT E0h mit
einer Rücksprungadresse. Jetzt sichert der Stummel 300h–3FFh vor jedem
Reset (`rbs_ivsave` in rbs_topm und vor INT 15h/87h) und holt ihn danach
zurück (`rbs_ivrest` in rbs_entry und nach 87h); rb_common legt den
Anfangsstand ab. In QEMU nachgestellt, indem rb_run vor jedem Eintritt
INT E0h auf F000:00B1 setzt: EXIT geht. Dabei wurde der Stummel größer als
380h und lief in den Bildschirmtext bei 400h hinein (der 386-Weg legte
seinen Stapel sogar bei 400h hinein -> #GP, Neustart); neue Aufteilung
der 8 KB: Zustand 0, Stummel 80h–5FFh (rb_common prüft `RB_STUBMAX`),
Text 600h, IVT/BIOS-Daten 1600h, Vektoren C0h–FFh 1B00h, GDT für 87h
1C00h, Stapel bis 2000h (auch der 386-Weg). Danach auf dem SCAT (Build 240.14):
RBTEST wechselt mit Alt+Esc hinaus, dann steht AT-DOS. Vermutung: das
AT-BIOS schaltet zu Beginn von INT 9 die Tastatur am 8042 ab (ADh) und am
Ende wieder ein (AEh); Alt+Esc springt aber mitten aus INT 15h/4Fh
hinaus -> Tastatur bleibt aus. kf_rb_hw schickt nach jeder Rückkehr AEh
(SeaBIOS macht ADh/AEh nicht, QEMU zeigte es daher nicht). Vom Nutzer
bestätigt (Build 240.15): RBTEST wechselt hin und her. Mit FreeDOS weiter
„Invalid Opcode“ beim Alt+Esc: das AT-BIOS schaltet nach INT 15h/87h A20
ab (RBTEST liest nie vom Abbild) – der Sprung in den PM fand GDT und
Kernel über 1 MB nicht. rbs_topm schaltet A20 jetzt vor LGDT über den
8042 ein (`rbs_a20`). Vom Nutzer auf dem SCAT bestätigt (Build 240.16):
FreeDOS in der Box, Alt+Esc hinaus und zurück, EXIT – alles geht. Lehren
für den Reset-Weg des 286 (in QEMU unsichtbar, SeaBIOS + 386-Weg): das
AT-BIOS legt seinen Stapel nach dem Reset in die IVT (300h–3FFh), schaltet
die Tastatur in INT 9 ab/an (ADh/AEh) und A20 nach INT 15h/87h ab.
Stufe 4, Redirector erledigt (in QEMU geprüft, 386-Weg: DIR C:, CD,
TYPE, MD, COPY A: -> C: und C: -> C:, REN, DEL, EXIT; fsck sauber, Kopie
gleich): wie BOXSHELL in 6.0, aber die Arbeit macht RBOX selbst im
Benutzermodus (wie eine VDM) statt der Kernel – spart das volle erste
Codesegment, ein Fehler trifft nur RBOX. Kernel: INT E0h AH ungleich 01h
-> RB_RUN liefert RB_CALL; RB_REGS (struct fapi_rbregs, setzen nur
AX..ES und die Rechenbits von FLAGS) und RB_MEM (struct fapi_rbmem,
Speicher der Box 0..rb_lin lesen/schreiben) in rbox.c. RBOX
(apps/rbox_redir.c, aus kernel/redir.c von main übernommen): SFT,
Suchzustand, SDA-Felder über RB_MEM in lokale Kopien, Daten über 8 KB
`xbuf`, Dateien sind Handles von RBOX; AH 11h SDA, 12h Laufwerke ab C:
(DosQFSInfo ok oder NOTREADY). RBSHELL: 5D06h -> INT E0h 11h, 12h, CDS
ab C: mit Flags C000h, INT 2Fh 11xxh -> INT E0h 10h; 1123h (Namen
prüfen, FreeDOS fragt das für jeden Pfad) geht ohne Ausflug gleich
weiter. Dafür aus main zurückgeholt: DosOpen mit `OPEN_RW` und FAPI 52h
`DosNewSize` (fat_truncate, ifs_setsize; Commit 6dabf16). Lehren: EXEC
braucht ES:BX auf den Parameterblock – nach redir_install zeigte ES
woanders hin, FreeCOM bekam Unsinn als Befehlszeile („Pfad zur
COMMAND.COM muss vollständig …“). Nach einem Ausflug mitten im Tippen
stand die Tastatur: ein Byte wartete im 8042, der neu eingestellte PIC
sah die schon hohe IRQ-Leitung nie als Flanke – rbs_entry ruft dann
selbst INT 9 (Maus-Byte: verwerfen), kf_rb_hw liest es weg. A20 schaltet
rbs_a20 nur noch ein, wenn sie aus ist (Umlauf-Test). In der Box gilt
die US-Belegung (Testskript: Tastennamen ohne y/z-Tausch). Auf dem 286
kostet jeder Redirector-Aufruf einen Reset. Vom Nutzer auf dem SCAT bestätigt
(Build 240.18): Laufwerke da, CHKDSK danach ohne Fehler; aber DIR und
andere Befehle flackerten, die Box begann auf A:, Tastatur US. Flackern:
nach jedem Dienst zeichnete AT-DOS seinen Bildschirm (vio_rehw in
kf_rb_hw) und der Stummel setzte Modus 03h neu. Jetzt `vio_frozen`
(vio.c: redraw/vio_flush tun nichts), solange die Box vorn ist und nur
für einen Dienst (RB_CALL) zu AT-DOS kommt; rbox.c `rb_quiet` -> Byte 74
im Zustandsblock, rbs_entry überspringt dann Modus/Text/Cursor. Erst bei
RB_SWITCH/RB_EXIT (oder wenn die Sitzung derweil weggeschaltet wurde,
oder RBOX in rb_free endet) vio_rehw + kbd_flush. Tasten, die AT-DOS
während eines Dienstes bekommt, schreibt `rb_keys` in den BIOS-Puffer
der Box (41Ah/41Ch, Grenzen 480h/482h; Format wie kbd_get). Start-
verzeichnis: INT E0h 14h liefert das aktuelle Verzeichnis von RBOX
(8.3, nur ab C:), RBSHELL wechselt vor dem Start von FreeCOM dorthin.
Tastatur in der Box wie AT-DOS (Wunsch des Nutzers: „wie AT-DOS 6 das
KEYB übernehmen“ – in 6.0 bedient der Kernel INT 16h der Box aus kbd.c;
in 5.1 steht AT-DOS, solange die Box vorn ist, also gleiche Belegung statt
gleichem Treiber; in QEMU geprüft: y/z, ü, Umschalt- und AltGr-Zeichen
(\ | ~ [), Alt+Esc und EXIT weiter): FAPI 13h KbdGetLayout mit CX >=
`KBL_BYTES` (278) liefert die ganze aktive Belegung (KEYB GR/US/GB),
RBOX gibt die drei Ebenen per INT E0h 15h an RBSHELL. RBSHELL hängt sich
in INT 15h/4Fh (vor den Stummel): Zeichentasten legt es selbst als
Zeichen | Scancode in den BIOS-Puffer und meldet CF = 0, Regeln wie
kbd.c (Umschalt, Feststelltaste für Buchstaben und Umlaute, Strg+Buch-
stabe nach der Belegung, AltGr aus E0 38 selbst gemerkt – das AT-BIOS
hält die rechte Alt-Taste für Alt); Umschalt-/Strg-/Alt-, Funktions-
und Ziffernblocktasten, Alt+Taste und Umschalt+Tab bleiben beim BIOS. Vom
Nutzer auf dem SCAT bestätigt (Build 240.20): deutsche Tastatur in der Box geht.
386-Weg: rbs_386 löschte nur PE – MP/TS blieben vom Taskwechsel gesetzt,
der erste 287-Befehl in der Box löste INT 7 aus (im Real Mode meist ein
bloßes IRET -> Endlosschleife; in QEMU mit FPT.COM nachgestellt: steht
bei IP 0100h, CR0 = 1Ah). Jetzt `and al, 0F0h` wie der Reset des 286
(PE, MP, EM, TS); FPT rechnet 1 + 1 = 2. Den 287-Zustand der Box beim
Wechsel sichert noch niemand. Vom Nutzer auf
dem 386 in 86Box bestätigt: DIR usw. in der Box gehen; dabei schien ab
und zu die Uptime von AT-DOS durch (Zeile 25, mit der Ausgabe der Box
hochgerollt): `vio_status` schrieb die Statuszeile am Freeze vorbei
direkt in den Bildspeicher – prüft jetzt `vio_frozen`. In QEMU: fünf DIR
über mehrere Sekunden, keine Uptime mehr im Bild. Vom Nutzer auf dem
386 (ASUS ISA-386SIQ in 86Box, Build 240.23) bestätigt: DIR ohne Durchscheinen.
287-Zustand der Box (in QEMU mit FPT2.COM geprüft: 1.0 laden, auf eine
Taste warten, Alt+Esc hin und zurück, + 1.0 -> „2“; vorher „1“, weil
AT-DOS beim Zurückkommen FNINIT macht): rbs_topm sichert ihn vor jedem
Ausflug (auch Diensten) mit FNSAVE nach rb_lin + 1C40h (Byte 77 = gilt),
rbs_entry setzt den 287 über Port F1h zurück (auf dem 286 holt nur das
ihn aus dem Protected Mode – AT-DOS macht FSETPM), FNINIT, dann FRSTOR.
Byte 76 = fpu_ok (rb_common).
Grafik der Box über Alt+Esc (in QEMU mit GFX.COM geprüft: 13h mit Muster
und roter Farbe 1, Alt+Esc, VER in der anderen Sitzung, zurück -> Bild
und Palette gleich, „OK“): kommt die Box mit RB_SWITCH zurück und meldet
GC 6 Grafik (auch Mode X), sichert `rb_gfx_save` (vgagfx.c, wie raw_out
in 6.0) Register (61 Byte), DAC und vier Ebenen in 257 KB erweiterten
Speicher (`rb_gfx_u`, beim ersten Mal per mem_alloc, frei in rb_free),
bevor vio_rehw die Karte auf Text stellt; vor dem nächsten Eintritt lädt
`rb_gfx_load` alles zurück, und der Stummel überspringt das Einstellen
(Byte 74 wie bei Diensten). Text bleibt beim Stummel (B800). Die Text-
palette von AT-DOS merkt `gfx_textdac` beim Anlegen der Box (hw_text
braucht sie, wenn AT-DOS selbst nie Grafik hatte). Offen: SVGA-Register
(nur Standard-VGA), Zeichensätze einer Box im Textmodus. Testprogramme
`\DEMO\RBGFX.COM` (apps/rbgfx.asm) und `RBFPU.COM` (apps/rbfpu.asm), Start mit
`RBOX \DEMO\RBGFX.COM`.
Schnellerer Reset (Vorbild OS/2 1.x, vom Nutzer gewünscht; Vorbereitung
für Stufe 5): CONFIG.SYS `RBRESET=FAULT` (Vorgabe KBC) – der 286-Weg in
rb_enter lädt eine IDT mit Grenze 0 (`rb_noidt`) und löst INT 3 aus ->
#GP -> #DF -> Shutdown, das Board setzt die CPU zurück, das BIOS springt
wie beim 8042-Reset über CMOS 0Ah nach 40:67. Hält ein Board nach dem
Shutdown einfach an, hängt es – deshalb nur zuschaltbar. Messprogramm
`\DEMO\RBTIME.COM` (apps/rbtime.asm): 10 s INT E0h mit unbekanntem
Dienst, Zeit aus der CMOS-Uhr (der BIOS-Takt der Box steht während der
Ausflüge) -> „n Ausflüge/s“. QEMU (386-Weg): 579/s. In Bochs (Legacy-
BIOS, 286-Weg per Testbau erzwungen) gehen beide Wege, 46.895 8042-
Resets bzw. 43.669 Dreifachfehler mit Fortsetzung über 0Ah; Bochs bildet
die Verzögerung des 8042 nicht nach (je Ausflug gleich, ~4.260 Befehle)
– messen lässt sich der Unterschied nur auf dem SCAT. Vom Nutzer auf
dem SCAT (286, 25 MHz) gemessen: KBC 270, FAULT 277 Ausflüge/s – der
Reset ist nicht der teure Teil (~3,7 ms je Ausflug). Verdächtig: blk_flush
vor jedem Eintritt (geht über alle Cache-Blöcke, bei 16 MB ~4.000), die
FAPI-Aufrufe von RBOX je Dienst (RB_RUN, RB_REGS holen/setzen), B800
sichern im Stummel. Mit RBRESET=FAULT läuft die Box auf dem SCAT normal,
auch Alt+Esc zurück zu AT-DOS (vom Nutzer bestätigt).
Bremsen gelöst (in QEMU, 386-Weg: RBTIME 579 -> 3.945/s, mit zweiter
Sitzung 2.377/s): (1) der Stummel sichert B800 bei Diensten (Grund 3)
nicht mehr – 4.000 Byte aus dem ISA-Bildspeicher; wird während eines
Dienstes weggeschaltet, sichert `rb_save_screen` (rbox.c) Grafik bzw.
Text selbst; (2) kf_rb_hw schaltet A20 nur ein, wenn `a20_is_on` sie aus
findet (Zellen 0:0500/1 MB + 0500, ohne 8042); (3) RB_RUN nimmt mit CX
den Registerpuffer (bei RB_CALL gefüllt, DX = 1 setzt ihn vorher) – ein
FAPI-Aufruf je Dienst statt drei. blk_flush war kein Verdächtiger (läuft
nur, solange Blöcke geändert sind).
Alt+Esc während RBTIME blieb in der Box (vom Nutzer gemeldet): Alt und
Esc kamen zu verschiedenen Seiten (Box/AT-DOS), jede sah nur ihre Hälfte.
Jetzt gleicht der Kernel die Umschalttasten bei jedem Wechsel ab:
kbd.c `kbd_mods` (Umschalt, Strg, Alt, AltGr), rbox.c `rb_mods_to_box`/
`rb_mods_from_box` <-> 417h/418h/496h (AltGr = 496h Bit 3, RBSHELL führt
es dort statt in einer eigenen Variablen), aufgerufen in kf_rb_hw mit
gesperrten Interrupts direkt vor rb_enter bzw. danach (rb_enter kommt mit
IF = 0 zurück) – mit einem Abgleich früher im Ablauf ging eine Alt-Taste
im Fenster dazwischen auf beiden Seiten verloren (über Port E9h gefunden).
Ein im 8042 wartendes Byte nach dem Wechsel geht an kbd_irq statt
verworfen zu werden (Maus-Bytes weiter weg). Der Stummel löscht Alt beim
Zurückkommen nicht mehr selbst. In QEMU 3 von 3 Läufen: Alt+Esc während
RBTIME schaltet. ATDOS.SYS stieß dabei an die 80 KB des Diskettenladers
(82.146 Byte): K2MODS jetzt mit `-os` (selten gebraucht), 81.698 Byte.
Testfalle: build.sh meldet das mit „FEHLER: ATDOS.SYS groesser als
80 KB“ – nach Fehlern auch danach filtern, sonst testet man das alte
Abbild weiter; q.py mit `timeout 10` bricht lange Eingaben ab.
Hänger nach ein paar Alt+Esc (vom Nutzer auf dem SCAT mit RBTIME gemeldet,
in QEMU mit LOOP.COM – INT E0h ohne Ende – nachgestellt; Box lief mit IF = 0
bei 0000:002B, SS = Stummel): zwei Wege, auf denen ein Alt+Esc den halb
fertigen Eintrittscode als Zustand der Box sicherte – (1) das Nachholen
eines wartenden 8042-Bytes rief INT 9 im Stummel selbst; jetzt legt
rbs_entry einen zweiten IRET-Rahmen auf den Stapel der Box (Byte 78), INT 9
läuft also wie ein Hardware-Interrupt genau am Fortsetzungspunkt;
(2) ein echter IRQ 1 während INT 10h im Eintrittscode (IF an); jetzt prüft
rbs_topm, ob es auf dem eigenen Stapel läuft (SS = CS): dann nur Grund in
Byte 79 merken und IRET, rbs_entry führt den Wechsel am Ende mit dem
unveränderten Zustand aus (Sprungziel `rbs_saved`). Danach in QEMU 5 × 30
Wechsel ohne Hänger. Dabei gefunden: die Uptime sprang beim Start von
FreeDOS um die Zeit seit dem Start von AT-DOS – FreeDOS stellt den BIOS-
Takt 46Ch selbst; rb_run deckelt die Box-Zeit jetzt mit der Echtzeituhr
(`rtc_secs`, CMOS 0/2/4, BCD oder binär). RBOX nimmt Namen ohne Endung
(erst .COM, dann .IMG). ATDOS.SYS damit über 80 KB: der Diskettenboot-
sektor liest jetzt wie in 6.0 so viele Sektoren, wie die Datei groß ist
(Größe aus dem Verzeichniseintrag, `nsect`), build.sh füllt nicht mehr auf
und prüft 448 KB – alte Disketten brauchen SYS (neuer Bootsektor); Start
von Platte unberührt (hdboot folgt der FAT-Kette). In QEMU: Diskette
startet, Uptime nach Box-Sitzung richtig. Vom Nutzer auf dem SCAT bestätigt (Build
240.34): RBTIME mit vielen Alt+Esc läuft ohne Hänger.
Stufe 5 erledigt – AT-DOS läuft weiter, während die Box vorn ist (wie OS/2
1.x; in QEMU geprüft: XCOPY \DOS in Sitzung 2 kopiert alle 46 Dateien,
während die Box vorn ist, Kopien gleich, fsck sauber; 2 × 30 Alt+Esc mit
LOOP.COM ohne Hänger): der Stummel hängt sich in INT 8 (`rbs_int8`, alter
Vektor in Byte 82): BIOS-Takt zuerst, dann je [80] Takte (`RBSLICE=n` in
CONFIG.SYS, Vorgabe 2, 0 = aus) ein Ausflug mit Grund 4 (`RB_TICK`);
rb_run gibt dann mit `kf_yield` den anderen Programmen eine Runde (gibt
dabei die Kernelsperre ab) und kehrt ohne RBOX gleich zurück, Bild bleibt
der Box (rb_quiet). Auf dem eigenen Stapel des Stummels wird ein Takt-
Ausflug einfach ausgelassen. Lehre: den Zähler [81] nur bei 0 neu setzen
reichte nicht – nach jedem Eintritt wartet sofort ein IRQ 0, die Box kam
zwischen zwei Ausflügen kaum voran (FreeDOS blieb beim Start stehen);
jetzt setzt `rb_entry_prep` ihn bei jedem Eintritt auf slice + 1.
`rb_entry_prep` addiert außerdem die Zeit, die AT-DOS seit der letzten
Rückkehr lief, auf den BIOS-Takt der Box (10 ms je Kerneltakt, Rest in
`rb_ms`, Mitternacht -> 470h) und maskiert die IRQs der AT-DOS-Treiber
(`irq_hcs`) im PIC der Box; kf_rb_hw liest nach der Rückkehr das IRR
beider PICs vor der Neueinstellung und ruft für jedes Treiber-IRQ dessen
Routine über `irq_replay` (start.asm, wie irq_common ohne EOI) – sonst
gingen die Interrupts von IDE/NCR/SB16 an die BIOS-Routinen der Box.
Versionsangaben jetzt 5.1 (VER, Titel, MSD, Bootsektoren, ATSYS),
FAPI_VERSION 050Ah (VER zeigt die Nebenversion dezimal: „5.10“).
Kosten: auch ohne Hintergrundarbeit ~9 Ausflüge/s (CMD-Sitzungen warten
mit sleep_ticks) – auf dem 286 einige Prozent; dann `RBSLICE=0`.

- **Alles 16 Bit.** Kein 32-Bit-Code, kein Flat Memory – das kommt erst mit DOS 7.0.
- **Nur 286-Befehle.** NASM-Dateien beginnen mit `cpu 286`, Watcom baut mit `-2`.
  Keine 386-Präfixe (66h/67h), kein Paging, kein V86.
- **Protected Mode, segmentiert**, Adressraum bis 16 MB.
- **Kooperatives Multitasking.** Kein präemptiver Scheduler vor DOS 6.0.
- **FAPI ist der einzige Weg zur Hardware.** Anwendungen laufen in Ring 3 mit
  IOPL 0 und haben keine Selektoren auf Hardware-Speicher. Nur der Kernel
  spricht Hardware an. Nie eine Abkürzung an der FAPI vorbei einbauen.
- **IFS** (Installable File System) ist Teil der FAPI-Architektur. FAT12/16
  steckt wie bei OS/2 fest im Kernel; weitere Dateisysteme (ISO 9660, das
  DOS-6.0-Dateisystem) kommen als nachladbare `.IFS`-Treiber.

Was zu einer späteren Version gehört (präemptiv, Paging/Swap, V86, Journaling-FS,
Win32s), nicht vorziehen, sondern nachfragen.

## Weiterarbeit 5.4 (Rückport aus 6.1, Wunsch des Nutzers, 17.11.2026)

Abgestimmt: (1) Werkzeuge STRINGS, MD5SUM/SHA1SUM, HEXDUMP/XXD (erledigt,
nur Platte – `HDDOS`, gebunden + LFN; in QEMU isapc 2 MB geprüft,
Prüfsummen gleich md5sum/sha1sum des Rechners), (2) DMESG (erledigt:
kernel.c `klog` wie 6.1, Ring im Segment `subst_sel`, FAPI 5Ah, auch auf
Diskette 1; vio.c liegt hier im ersten Segment – kein Thunk; in QEMU
isapc 2 MB geprüft: -n, Pipe, -C), DEVLOAD (erledigt: FAPI 58h
LOAD/INFO/UNLOAD wie 6.1 ohne Treibersperren/xg, `kseg_own` – Kernel-
segmente aus DH_KSEG/DH_DMABUF werden über ihren Deskriptor frei –,
DRV_DEINIT in SB16.SYS und MOUSE.SYS; IDE/AHA154X/NCR5380 bleiben
geladen. Dabei behoben: load_driver hatte auf 5.x noch `n = 0` – ein
Treiber ohne Gerät behielt seinen Speicher (der 5.3.1-Rückport war
unvollständig). In QEMU isapc 2 MB mit SB16 und serieller Maus geprüft:
Entladen/Laden je dreimal, „Verfügbar“ danach gleich (MEM „Frei“
schwankt, weil der Cache Freies alle 5 s zurückholt), Maus und CD
danach, IDE abgelehnt (Startlaufwerk)),
(3) Auslagern von Segmenten (docs/SWAP-5X.md): Stufe 1 erledigt –
Code verwerfen wie 6.1 codeswap.c, hier direkt in kernel.c (erstes
Segment hatte Platz): `code_note` beim Laden (Laufwerk, Pfad, Wortsumme
in `cs_sel`), `mem_get` = mem_alloc, sonst `code_drop` (Uhr über das
A-Bit von LDT-Eintrag 0, nicht current, nicht `code_pin` – den Code,
den load_image gerade teilt –, nicht von Wechselmedien), P = 0 und
`task.code_gone`; start.asm `exc11` -> `code_np` (Fehlercode 0004h,
mit Kernelsperre nachladen oder vom Teilhaber übernehmen, sonst Ende
des Programms); neue Tasks bekommen das A-Bit (zweite Chance).
`MEMMAN=NOSWAP` schaltet es ab. In QEMU isapc 2 MB geprüft (EDIT und FM
in eigenen Sitzungen, dreimal TASKB gleichzeitig: Code von CMD, EDIT und
FM verworfen und beim Zurückkehren nachgeladen, über Port E9h gezählt;
EDIT, FM, CMD danach normal). Stufe 2 erledigt – Segmente verschieben
(MEMMAN=MOVE wie 6.1 `seg_compact`, in Einheiten zu 256 Byte): mem_get
ruft vor code_drop `seg_compact(n)` – Bitmap „Einheit gehört einem
verschiebbaren Segment“ in einer geliehenen Einheit über SCRATCH2 (mem.c
`mem_used`/`mem_take`/`mem_top`), erstes Fenster aus n Einheiten, freie
festhalten, Segmente kleiner als n umziehen (nur Basis im Deskriptor,
img_unit bei Eintrag 1), Erfolg nur bei ganz freiem Fenster.
Verschiebbar: Eintrag 1 und DosAllocSeg-Segmente von FX-Programmen,
keine Aliase, nicht der Inhaber der Kernelsperre; der laufende Task nur
aus seg_alloc (`seg_cur`). FRAGTEST kam dafür mit (`/T:s` wartet s
Sekunden statt auf eine Taste – für DETACH). In QEMU isapc 2 MB geprüft:
zwei `DETACH FRAGTEST /S:32 /T:25 > Fn.TXT` halten 32-KB-Löcher,
`FRAGTEST /B` bekommt 8 × 64 KB (4 Umzüge, über Port E9h gezählt), beide
Halter finden danach ihre Muster unverändert. Stufe 3 erledigt –
Datensegmente in eine Auslagerungsdatei, nur mit `SWAPPATH=[X:]\Verz
[KB]` (1024–8192, Vorgabe 2 × frei; ohne Angabe keine Datei – anders als
6.x, wie in SWAP-5X.md geplant): fat.c `ifs_bmap` (aus 6.1, 16-Bit-
Cluster), kernel.c `swap_boot` (nach der Dateitabelle: Datei über einen
Eintrag mit owner -1 offen, IFS_F_WRITE – DEL/REN „wird benutzt“;
setsize, versteckt+System, blk_flush, Bereiche in `sw_sel`, Puffer
`kseg_dma(4096)`), `sw_slot` liest/schreibt 4-KB-Plätze sektorweise
direkt über den Treiber (am Cache vorbei), `seg_out` (Uhr über Tasks und
LDT-Einträge, A-Bit als zweite Chance, nicht current/klock/rb_task) –
P = 0, base_lo = erster Platz, base_hi = SW_MARK (A5h), Einheiten frei;
`seg_np` aus code_np für jeden LDT-Selektor (start.asm exc11 und neu
exc12 für #SS) holt es unter klock zurück; seg_free/task_end geben
Plätze über `seg_drop_sw` frei. mem_get: mem_alloc, seg_compact,
code_drop, seg_out. In QEMU isapc 2 MB mit `SWAPPATH=C:\SWAP 2048`
geprüft: drei `DETACH FRAGTEST /S:32 /T:40` + `FRAGTEST /B` – 18
Segmente hinaus und zurück (Port E9h), das große Programm bekam 14 ×
64 KB, alle Muster gleich; DEL der Datei abgelehnt, CHKDSK, SHUTDOWN,
fsck sauber. Nicht geprüft: echter 286 (SCAT in 86Box).
Loop/DoubleSpace/DriveSpace/PACKDISK erledigt: `kernel/loop.c` aus 6.1
unverändert bis auf die Laufwerkssperren (vk_owner weg – auf 5.x läuft
alles unter klock) und `blk[].grp`; übersetzt mit `-2` ohne 32-Bit-
Hilfsroutinen, in KTEXT2 (K2MODS, Code danach 63.437 + 45.730 Byte).
kern.h `DRV_LOOP` (-2), `IS_FLOPPY` jetzt `drv == -1`, dev_read/
blk_read_n/blk_write/blk_flush wie 6.1; klock_leave ruft vor dem Abgeben
`loop_sync_all` (statt loop_vsync je Laufwerk). kernel.c `loop_glue`/
`loop_att`/`loop_boot`/`loop_undo`/`kseg_drop`, `drives_busy` (aus
drv_unload herausgelöst), FAPI 59h, `LOOP=` -> LOOP1..4. LOOP.EXE und
PACKDISK nur auf der Platte (HDDOS), mount/umount in LINUX.MAC. Nicht
übernommen: fat.c reicht -3 (Container voll) noch als IFS_ERR statt
IFS_FULL durch. In QEMU isapc 2 MB geprüft: ISO als E: (TYPE),
`PACKDISK /CREATE C:\DBLSPACE.001 8`, LOOP als F:, XCOPY C:\DOS (106
Dateien), CHKDSK, COMP 73 gleich/0 Unterschiede, FC /B, Aushängen,
PACKDISK /CHECK „Keine Fehler“ (233 von 261 Clustern gepackt), SHUTDOWN,
fsck sauber, cvfchk.py 0 Fehler, fsck des Inneren sauber.
FAT32 gehört nicht zu 5.x (Entscheidung des Nutzers).

LTEMM (17.11.2026, Wunsch des Nutzers: EMS in der Kompatibilitätsbox für
Lotus & Co.): `ltemm/` = EMS-Treiber der Lo-tech-EMS-Karte (lo-tech.co.uk
LTEMM-r01, BSD-3-Clause, Herkunft und Änderungen in `ltemm/HERKUNFT.txt`),
gebaut mit Open Watcom wasm (PUSH/POP mit mehreren Registern aufgeteilt,
REPZ MOVS -> REP), PAGE_MAX 255 (4080 KB, Seite 255 = FFh bleibt als
Abschaltsignal frei), `aliaschk` gegen Spiegelseiten einer 2-MB-Karte.
Die 4-MB-Fassung von hkzlab nicht übernommen (CC BY-NC-SA). build.sh legt
LTEMM.EXE + LTEMM.TXT (Lizenz) ins Box-Abbild, dessen CONFIG.SYS hat
`REM DEVICE=A:\LTEMM.EXE /p:D000 /i:260`. In 86Box geprüft (asus386,
4 MB, AHA-154xC, Lo-tech-Karte bei 260h, Rahmen D000h – Abschnitt
`[Other peripherals]`, `isamem0_type = lotechems`): 4-MB-Karte ->
FreeDOS-MEM „Expanded (EMS) 4.080K“, 2-MB-Karte -> 2048K; das Original
von lo-tech ebenso (2048K). Mehrere Karten zusammen kann LTEMM nicht. Vom Nutzer auf dem SCAT
(286) bestätigt: 4.080K EMS in der Box. Danach (vom Nutzer bemerkt) kein
Klicken mehr im PC-Lautsprecher beim Speichertest (imgchk schaltete Port
61h Bit 1 um); Box-CONFIG.SYS mit `STACKS=9,256` (vorher keine Angabe, FreeDOS
legte mehr an; Wunsch des Nutzers „1 KB mehr für 600K“; mit 0,0 waren
es in 86Box 604K, 9,256 nach Absprache als sichere Mitte: 602K = 616.480 Byte). Vorgabe-
Rahmen /p:D000 (Entscheidung des Nutzers: E000h ging bei ihm auf dem
SCAT, auf dem asus386 in 86Box fand LTEMM dort nichts – D000h geht auf
beiden, auf dem SCAT vom Nutzer bestätigt).
Everex EV-159: in 86Box als erweiterter Speicher einstellbar (Start-
adresse hinter dem RAM, zusammenhängende Größe 3072, EMS aus) – dann
nutzt AT-DOS ihn ohne Treiber.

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
  (`struct ifs_file`, `ifs_dirent`, `ifs_req`). Im Kernel überbrückt
  `mod_driver` (kernel.c) die `struct ifs_driver`-Aufrufe zum Modul;
  `cd_drives()` gibt CD-Einheiten (bsize 2048) nach `CONFIG.SYS` Buchstaben.
- `CONFIG.SYS` – `DEVICE=` lädt Treiber, `IFS=` Dateisystem-Module (beides
  wird beim Plattenstart vorgeladen)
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
  `DosAllocSeg`. Anwendungen sehen keine GDT-Segmente außer dem FAPI-Gate.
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
  Dialoge mit Mausknöpfen (`buttons`/`button_hit`); `box()` hat einen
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
  (Muster auf Datei 2 übertragen, `apply_pat`), REPLACE (/S über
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
  Gerätenamen (Liste vom Nutzer, wie MS-DOS/Windows): CON, PRN, AUX, NUL,
  COM1–9, LPT1–9, auch mit Endung, sind als Datei- und Verzeichnisname
  verboten – kernel.c `res_name` in CREATE (nach `dev_name`: echte
  Geräte öffnen weiter), MKDIR und MOVE-Ziel -> FAPI_ERR_DENIED.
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
  SHUTDOWN, fsck sauber). In 6.0 dann wie NT: Seiten statt Stücke, Cache
  = freier Speicher.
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

- Fehlerbehebungen aus dem 6.0-Test (14.11.2026, aus main übernommen):
  CHCP wirkt sofort auf EA-Namen (`ea_ctab`) und eingehängte CDs
  (ISO9660.IFS holt die Tabelle je Aufruf); Bytes über 7Fh, die in CP437
  anders oder klein sind, bekommen einen langen Eintrag (`oem83`);
  SB16.SYS erkennt den IRQ alter Karten über DSP F2h (`find_irq`, SB 1.0
  in 86Box auf IRQ 7); DOSKEY /MACROFILE duldet `[@]DOSKEY` vor
  name=text, REM und Leerzeilen; MSD unter DOS: erweiterter Speicher aus
  CMOS 17h/18h. In QEMU geprüft (CODEPAGE=850,737 + Joliet-CD,
  SB16.SYS /V:200 mit SB auf IRQ 7).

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

## Geplant (noch nicht umgesetzt)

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
  `mod_namepath` im Kernel. Offen: ISO 9660:1999 (Level 4, bis 207
  Zeichen) und Rock Ridge. Kopieren auf FAT braucht dann die
  `.LONGNAME`-EAs (siehe unten), sonst 8.3-Ersatznamen. UDF (DVD, ab 1996)
  als eigenes `UDF.IFS` – zeitlich DOS 6.0/7.0.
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
- Weitere SCSI-Treiber, Ziel NCR-Familie (in 86Box vorhanden): zeitlich
  passend für 5.0 der ISA-NCR 53C400 (z. B. Trantor T130B, PIO); die
  PCI-Chips 53C810/825/875 (SCRIPTS-Prozessor, PCI-Konfiguration mit
  32-Bit-Portzugriffen) gehören zu 6.0 auf dem 386/486. Die 53C8xx sind
  die Standard-SCSI-Controller des Nutzers auf PCI-Maschinen: für 6.0 der
  wichtigste neue Plattentreiber (`NCR8XX.SYS`, mit Interrupt).
- Ton (Wunsch des Nutzers: lieber SB16 als AIC-6360; Vorrang Vordergrund
  für Spiele), Stufe 1 und 2 erledigt, in QEMU mit `-device sb16` und
  `-audiodev wav` geprüft (Mitschnitt nach Frequenz je Viertelsekunde
  ausgewertet): `SB16.SYS` (drivers/sb16.c) – DSP-Reset (vorher lesen:
  alle Leseports FFh = nichts), Version E1h, beim SB16 IRQ/DMA aus Mixer
  80h/81h; 16-KB-DMA-Puffer (neuer DevHlp `DH_DMABUF` = kseg_dma, physische
  Adresse in den Treiber), zwei Hälften, Auto-Init (SB16 41h + B6h/C6h,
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
  Offen: ISA-PnP
  (SB16 PnP/AWE32 PnP, nach der Intel/Microsoft-Spezifikation), AWE32-
  Wavetable (6.0). SBEMU/VSBHDA (GPL) nur als Nachschlagewerk für die
  virtuelle SB der DOS-Boxen in 6.0.
- Laufwerkszugriffe asynchron statt synchron (andere Tasks laufen weiter)
- Idee „AT-DOS 5.1“ (vom Nutzer zurückgestellt, DOS-Boxen in 6.0 gehen
  vor): Kompatibilitätsbox wie bei OS/2 1.x – eine einzelne
  Real-Mode-DOS-Sitzung unter 640 KB (z. B. MS-DOS 6 von der SCSI-Platte),
  Rückweg in den Real Mode per CPU-Reset mit Shutdown-Code im CMOS, Box im
  Hintergrund eingefroren. Erweiterung der Zeitlinie (Spezifikation sieht
  Altkompatibilität erst mit DOS 6.0/V86 vor).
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
  32 KB); PIIX4-IDE im Kompatibilitätsmodus wie heute, dazu Busmaster-DMA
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
- Speicher in DOS 6.0: Erkennung per INT 15h E820h (Speicherkarte mit
  Lücken), E801h als Rückfall, 88h zuletzt (nur 16 Bit KB, max. 64 MB).
  Ziel: auch VMs mit 128 MB und mehr (Nutzer hat DOS/Windows-VMs mit
  128 MB) richtig erkennen. Bitmap dann in 4-KB-Seiten (Paging) statt
  256-Byte-Einheiten, sonst 64 KB Bitmap für 128 MB.
- Testplan DOS 6.0: Messmaschine 386SX mit 2 MB in 86Box, sonst gleiche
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
  `DBLSPACE.IFS` (Containerdatei `DBLSPACE.nnn`, Format von MS-DOS 6 zum
  Austausch), Werkzeuge `DBLSPACE.EXE` (anlegen, einhängen) und
  `UDBLSPACE.EXE` (CHKDSK). Zeitlich 6.0.
- UEFI (Entscheidung des Nutzers: ab 7.0, mit dem 32-Bit-Kernel): Lader wechselt aus Long Mode in den 32-Bit-
  Protected-Mode. Ersatz für alles, was heute im Real Mode vom BIOS kommt
  (Speicherkarte, Plattenparameter, Zeichensätze, Vorladen von CONFIG.SYS)
  über UEFI-Dienste vor ExitBootServices. Nötig: Konsole im GOP-Framebuffer
  (oberhalb 16 MB, kein B8000h), AHCI/NVMe statt IDE, xHCI/USB-Tastatur
  (oft keine PS/2-Emulation), APIC/HPET, falls PIC/PIT fehlen. 6.0 (Ziel
  P3B-F, hat noch BIOS) braucht UEFI nicht; bis dahin laufen Boards mit
  CSM (bis ~2020) und VMs.
- Idee: ext4 als `.IFS`, zuerst nur lesend (Vorbild: GRUB `ext2.c`, liest
  ext2/3/4 inkl. Extents; GPLv3+). Voraussetzung: Adaptec, Partitionstabelle,
  32-/64-Bit-Blocknummern im 16-Bit-Kernel. Schreiben (Journal, Prüfsummen)
  erst viel später, wenn überhaupt.
