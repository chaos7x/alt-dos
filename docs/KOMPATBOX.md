<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Kompatibilitätsbox (5.1 und später)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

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

Ein einzelner Befehl (25.12.2026): `RBOX /C Befehl` startet die Box, führt
den Befehl mit `COMMAND.COM /C` aus und beendet sie ohne Meldung und ohne
Tastendruck. RBSHELL (`one_cmd`) holt ihn über INT E0h 1Ch (ES:DI Puffer,
CX Platz, AX = 0: da) und hängt ihn an die Befehlszeile von COMMAND.COM,
zusammen höchstens 125 Zeichen. Die GUI nimmt es für `ExitWindowsExec` mit
einem DOS-Programm (`ewx_run` in gui/gsrv.c). Neben der dauerhaften Box
(`PROTECTONLY=NO`) geht es nicht. Geprüft: QEMU und 86Box mr286 mit 4 MB.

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
Umgebung PATH=NAME;MDOS;COMMAND, COMSPEC, DIRCMD, PROMPT=$P$G; 4409h für PC DOS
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
eigene Umgebung (`envblk`): PATH=X:\DOS\MDOS;X:\DOS\COMMAND (bis 5.9 X:\DOS), NLSPATH=X:\DOS\MDOS,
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
MOUSETST in AT-DOS geht. PS/2 nur in 86Box prüfbar (QEMU ohne Bildschirm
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
(7) und startet `X:\DOS\COMMAND\RBOX.EXE /P` per EXEC_ASYNC. rb_common setzt
`rb_hold` – rb_free gibt die 640 KB dann nicht mehr ab, ein neues RBOX
bekommt sie ohne Prüfung. RBOX /P: INT E0h 13h liefert AH = 1 (erster
Start) bzw. 2 (nach Strg+Alt+Entf, RBOX startet die Box dann neu, sie
bleibt vorn); RBSHELL ruft beim ersten Mal `COMMAND.COM ... /K
X:\DOS\MDOS\RBREADY.COM` (apps/rbready.asm, INT E0h 17h -> rb_run macht
daraus RB_SWITCH = zurück zu AT-DOS), nach jedem Ende von COMMAND.COM
startet RBSHELL es neu. Platz im ersten Codesegment dafür: FAPI_RBOX
ganz nach rbox.c (`rb_fapi`, Thunk `kf_user_ok`), RBSLICE=/RBRESET=/
PROTECTONLY= in `rb_cfg` -> 65.079 Byte.
Speicher der Box einstellbar (5.7, 22.12.2026, Auftrag des Nutzers):
CONFIG.SYS `RMSIZE=n` KB wie bei OS/2 1.x und 6.x (256–640, Vorgabe 640).
`rb_common` legt den Zustandsblock der Box (`rb_lin`) an das Ende von
min(RMSIZE, BIOS-Speicher), belegt nur bis dorthin und meldet DOS die
kleinere Größe; darüber laufen AT-DOS-Programme weiter. Kein Schutz: im
Real Mode kann ein Programm der Box auch dort hineinschreiben, deshalb
bleibt die Vorgabe 640. Gemessen mit 4 MB (MEM „Verfügbar“ in AT-DOS,
FreeDOS MEM in der Box):

| CONFIG.SYS | AT-DOS verfügbar | frei in der Box |
|---|---|---|
| PROTECTONLY=YES | 2.776 KB (Box belegt nur, solange sie läuft) | 603 KB |
| PROTECTONLY=NO | 1.916 KB | 603 KB |
| PROTECTONLY=NO, RMSIZE=512 | 2.043 KB | 476 KB |
| PROTECTONLY=NO, RMSIZE=384 | 2.171 KB | 348 KB |
| PROTECTONLY=NO, RMSIZE=256 | 2.299 KB | 220 KB |

QEMU isapc und 86Box SCAT (286-Weg): beide Einstellungen von
PROTECTONLY, Alt+Esc hin und zurück, GW-BASIC in der Box, EXIT.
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
Vom Nutzer auf dem SCAT bestätigt (Build 240.63): Start deutlich schneller.
Seit 15.12.2026 belegt der Kernel das Abbild nicht mehr am Stück, sondern
je 4 KB beim ersten Lesen (`rb_cu`, `rb_chunk`); bei Speichermangel gibt
`bc_reclaim` nach den Cache-Stücken auch Abbild-Stücke ab (`rb_reclaim`,
von hinten, nie das erste) – nach dem Start liest FreeDOS das Abbild
kaum noch (A:/C: zeigen dann auf AT-DOS-Laufwerke), fehlt doch ein Stück,
holt RBOX es wie beim Start nach. Liegt beim Start schon etwas zwischen
64 und 640 KB (GUI läuft), räumt `rb_vacate` den Bereich (Verlauf in
`docs/VERSIONEN.md`, „Box neben der GUI“). `RB_SHOW` (9) holt die Sitzung
der laufenden Box nach vorn (Symbol „DOS-Box“ der GUI, wie die
Kompatibilitätsbox bei OS/2 1.x); `RBOX /W` wartet bei einem Fehler auf
eine Taste (die GUI startet RBOX so in eigener Sitzung). Auch mit 8 MHz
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
