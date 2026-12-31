<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Treiber und Hardware (5.x)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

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
  Programmende/VioSetGfx(0): `ldt_drop`. Demo `\DEMO\GRAPHICS.EXE` (zeichnet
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

- Plattentreiber doppelt in der CONFIG.SYS (26.12.2026): `cfg_dup`
  (blkmnt.c) lässt eine zweite BASEDEV=/DEVICE=-Zeile aus, wenn der
  Treiber schon Platten hat („schon geladen“). Vorher bekam jede Platte
  zwei Buchstaben mit getrennten Puffern, und Schreiben zerstörte das
  Dateisystem. `main` prüft das in den Treibern (Belegungsliste). 86Box
  (P3B-F) mit doppeltem IDE.SYS und AHA154X.SYS.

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
  `\DEMO\MOUSETST.EXE`; in QEMU mit `-serial msmouse` und Monitor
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
  Meldung mit Grund (21.12.2026, Fund des Nutzers: serielle Maus auf dem
  386 in 86Box nicht erkannt): „keine Maus gefunden, keine COM-Schnitt-
  stelle vorhanden“ bzw. „…, ohne Antwort: COM1 und COM2“ (keine
  Microsoft-/Logitech-Maus; Mouse Systems meldet sich nicht mit 'M' und
  wird nicht unterstützt). 86Box 386DX/40, 4 MB: ohne COM-Karte, mit
  Karte an COM1 und COM2 (IRQ 3, NE2000 gesteckt), Zeiger in der GUI.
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
  SOUND.WAV (Arpeggio, 11 kHz 8 Bit), ODE.MID / ODE.IMF (Ode an die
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
- W32.SYS (17.12.2026, aus main cd5ff82, Merkliste (67)): 2D-Einheit
  und Sprite der Tseng ET4000/W32, W32i, W32p für die Oberfläche in
  256 Farben (Chipweg `VIO_SVGA8`, 640×480). Der Treiber ist derselbe
  Quelltext wie auf main (286-Code); dazu im Kernel `DH_PHYSMAP` 22
  (auf 5.x nur ein Deskriptor auf die physische Adresse unter 16 MB,
  `kseg_own` | 80h, DEVLOAD /U gibt ihn frei), `DH_GFXFG` 37,
  `DH_GFXREG` 38 mit `DRV_GFX` 11 aus `gfx_in`/`gfx_out`/`vga_regs`
  (`gfx_note`, Zeiger an/aus beim Sitzungswechsel) und FAPI_DEVIOCTL
  71h (`dev_ioctl` in kernel.c, Merkliste (51)). Die GUI meldet im
  Chipweg 512 KB Bildspeicher (Muster und Zeiger hinter dem Bild).
  `DEVICE=W32.SYS` (REM), SETUP probiert ihn (ISA). 86Box SCAT 286
  mit ET4000/W32i: GUI.LOG „2D-Einheit (W32.SYS)“ und „Mauszeiger in
  Hardware“, Prüfbau `-DW32_TEST` (Flächen invertiert) zeigt, dass die
  Einheit zeichnet; Sitzungswechsel ohne Zeigerreste im Text.
- CIRRUS.SYS (17.12.2026, aus main bb111bc/e24accd, Merkliste (67)):
  BitBLT und Zeiger der Cirrus GD5426–GD5480 in 256 Farben (Chipweg),
  dieselben Kerneldienste wie W32.SYS, `DH_PHYSMAP` für das Fenster bei
  A0000h. Den eingebauten Bildspeicher liest der Treiber aus SR0Fh (der
  Zeiger liegt fest in den letzten 16 KB; die GUI meldet im Chipweg nur
  512 KB). 86Box SCAT 286 mit GD5428 ISA: DMESG „Cirrus Logic GD5428
  (ID 98)“, GUI.LOG „2D-Einheit (CIRRUS.SYS)“ und „Mauszeiger in
  Hardware“, Zeiger folgt der Maus, Sitzungswechsel GUI ↔ CMD sauber.
- Weitere Netzkarten für den ISA-Bus (5.7, 22.12.2026, aus main): `WD8003.SYS`
  (WD8003/WD8013, SMC Elite16; DP8390 mit gemeinsamem Speicher, `/P:280
  /I:3 /M:D000`), `3C503.SYS` (3Com EtherLink II, dieselbe Quelle mit
  `-DEL2`; `/AUI`), `3C509.SYS` (EtherLink III, sucht über den ID-Port
  selbst) und `PCNETISA.SYS` (AMD PCnet-ISA/ISA+/ISA II/32, Busmaster,
  `/P:300 /I:3 /D:5`). Quellen `drivers/wd8003.c`, `el3.c`, `pcnet.c` wie
  auf main, hier mit `-2` übersetzt; `DRV_INFO` beantworten sie schon,
  der Kernel fragt auf 5.x noch nicht danach. Auf Setup-Diskette 4,
  Schalter in `\DOS\CONFIG.TXT`, SETUP und `SETUP /HW` suchen sie.
  86Box SCAT (286/25, 4 MB, SLiRP), je Karte Suche ohne Schalter, DHCP,
  PING ohne Verlust, 200 KB per WGET Byte für Byte gleich, `SETUP /HW`
  findet jeweils genau die gesteckte: WD8003EB
  280h/IRQ 3, 3C503 300h/IRQ 3, 3C509B 300h/IRQ 10, Am79C960 300h/IRQ 3/
  DMA 5.

## Wenn ein Laufwerk hängt oder Fehler meldet (5.9, 31.12.2026, aus 6.9)

Grundsatz: lange genug warten, dann zurücksetzen und wiederholen, und jeden
Rest als Fehler melden (Abgleich mit Linux 6.12, nur gelesen).

**IDE.SYS**: Lesen und Schreiben warten 30 s (vorher 3 s: eine Platte, die
Sektoren umlagert oder anläuft, galt als kaputt), das Leeren des Caches 60 s.
Danach setzt der Treiber den Kanal zurück (SRST), wartet bis 31 s, stellt alle
Geräte daran neu ein und wiederholt. Hilft das nicht, gelten für den Kanal
kurze Fristen, bis wieder ein Auftrag gelingt. DF (Gerätefehler) zählt als
Fehler.

**SCSI** (`drivers/scsierr.h`, AHA154X und NCR5380): 30 s je Befehl. BUSY und
voller Befehlspuffer werden bis zu 30 s lang wiederholt. Sense Key 1 (Laufwerk
hat selbst berichtigt) ist kein Fehler mehr und steht im DMESG: häuft es sich,
stirbt die Platte. Fehlen bei READ/WRITE Daten, ist das ein Fehler.
`NCR5380.SYS` prüft die Parität am Bus, `/NOPAR` schaltet das ab (sehr alte
Laufwerke ohne Parität), und befreit beim Start einen Bus, den das BIOS
belegt hinterließ.

**Disketten** (`kernel/floppy.c`): Bleibt der Controller beim Suchen,
Rückstellen oder Formatieren stehen, wird er zurückgesetzt (vorher ging bis
zum Neustart nichts mehr). 5,25-Zoll-Laufwerke bekommen 500 ms Anlauf, vor dem
Schreiben ruht der Kopf nach einem Spurwechsel.

**Netzkarten** (`tx_stuck()` in `drivers/netlib.h`: NE2000, WD8003, 3C503,
3C509, PCNETISA): Sind die Sendepuffer 3 Sekunden lang voll, obwohl gesendet
werden soll, richtet der Treiber den Sender neu ein. Der 1., 2., 4. … Neustart
steht im DMESG. Was in den Puffern lag, geht verloren; TCP holt es nach.

Geprüft in QEMU: Kopieren mit einmaligem und dauerndem Schreibfehler, dazu ein
Testbau, der jeden 60. IDE-Befehl verschluckt, und einer, der die NE2000 immer
wieder neu einrichtet. In 86Box (`mr286`, 286/25, 4 MB): AHA-154xC, Trantor
T130B, Diskette 1,44 MB, IDE mit verschluckten Befehlen und alle fünf
Netzkarten mit erzwungenen Neustarts, Dateien jedes Mal gleich. Nicht prüfbar:
Parität, BUSY, Reset des SCSI-Busses nach einem echten Hänger.

## Virtuelle Maschinen: PCI, AHCI, Intel PRO/1000, VMware-Grafik (5.9, 31.12.2026)

Gewünscht am 31.12.2026, damit die 5.9 in VMware läuft: Dort gibt es immer eine
Intel PRO/1000, neuere VMs haben Platte und CD am AHCI-Controller. Alles hier
gilt ab einem 386. Auf dem 286 prüft der Kernel `cpu_386`, sucht keinen PCI-Bus
und die Treiber melden „kein Gerät gefunden“.

- **PCI im Kernel** (`kernel/pci.c`, KTEXT3): Mechanismus 1 (CF8h/CFCh), Liste
  mit bis zu 32 Geräten beim Start, `DH_PCIFIND`, `DH_PCICLASS`, `DH_PCIREAD`,
  `DH_PCIWRITE` und `FAPI_BUSINFO` (nur `BUS_PCI`) wie auf `main`. Die 32-Bit-
  Zugriffe sind Befehle mit 66h davor und erhalten die obere Hälfte von EAX,
  weil der Kernel sie weder beim Interrupt noch beim Taskwechsel sichert.
  `DH_CLAIM` kennt `RES_PCI`, `DH_PHYSMAP` blendet ab einem 386 auch Adressen
  über 16 MB ein (Byte 7 des Deskriptors).
- **Geteilte Interrupts** (`IRQ_SHARE`): zwei Plätze je Leitung, Index
  Platz * 16 + IRQ. ISA-Treiber belegen die Leitung weiter allein.
- **`AHCI.SYS`** (Diskette 1): dieselbe Quelle wie auf `main`, Zugriffe auf die
  Register mit 66h. Auf der Setup-CD ist die Zeile aktiv, sonst trägt SETUP sie
  ein. **`E1000.SYS`** (Diskette 6): dieselbe Quelle samt Kern
  `drivers/chip/e1000.h`, dazu `drivers/hw386.h` für die Zugriffe auf Register.
- **`PCNET.SYS`** (Diskette 6): AMD PCnet-PCI, die Karte älterer VM-Typen von
  VMware („vlance“); dieselbe Quelle wie `PCNETISA.SYS`, ohne `-DISA`.
- **`ES137X.SYS`** (Diskette 6): Ensoniq AudioPCI (ES1370/ES1371) und Sound
  Blaster PCI, die Soundkarte von VMware. Quelle, `audlib.h` und Kern wie auf
  `main`, Portzugriffe mit 32 Bit aus `hw386.h`. Wiedergabe und Aufnahme, keine
  FM-Synthese, kein MIDI. `SB16.SYS` bleibt, wie er ist.
- **`MPTSCSI.SYS`** (Diskette 6, auf der Setup-CD auch vorn und aktiv): LSI
  Logic Parallel (53C1030, Vorgabe von VMware für ältere VM-Typen) und LSI Logic
  SAS (1064/1068). Quelle, `scsihull.h`, `scsilib.h` und Kern `chip/mpt.h` wie
  auf `main`. Einrichten auf einer Platte am LSI geht nur von der Setup-CD, von
  Disketten lädt SETUP den Treiber nicht rechtzeitig.
- **Platte an einem anderen Controller**: Wird die Platte nach dem Einrichten
  umgehängt (AHCI, IDE, LSI Logic), fehlt der Treiber in der CONFIG.SYS, und der
  Start brach mit „Startpartition nicht gefunden“ ab. Einen Rückfall auf INT 13h
  wie in der 6.x gibt es auf 5.x nicht (kein V86). Stattdessen liest `preload()`
  auf einem 386 mit PCI-BIOS zusätzlich `IDE.SYS`, `AHCI.SYS` und `MPTSCSI.SYS`
  vor, soweit sie nicht in der CONFIG.SYS stehen (`pre_alt`), und `boot_disk`
  (`kernel/blkmnt.c`) probiert sie der Reihe nach, wenn die Startpartition fehlt.
  Eine Meldung nennt die Zeile, `SETUP /HW` trägt sie ein. Findet die
  CONFIG.SYS die Platte, wird nichts davon geladen. QEMU: CONFIG.SYS nur mit
  AHCI an LSI und IDE, je FAT16 und HPFS; 86Box P3B-F ohne Plattentreiber in der
  CONFIG.SYS, `mr286` startet unverändert.
- **PCI-Brücken**: VMware hat 33 davon. In die Geräteliste kommen sie nur noch,
  solange sie halb leer ist, sonst fehlten die Geräte dahinter (auch auf `main`).
- **CD-Ende**: Der Kernel las beim Vorauslesen bis zu 15 Blöcke hinter das Ende
  der CD, weil die Treiber für CDs keine Größe melden. VMware warnt dann vor
  einem beschädigten Abbild. `cd_ra` nimmt jetzt die Größe aus dem PVD.
  Dazu hängt `tools/mkiso.py` 300 KB Auslauf an die Setup-CD, falls das BIOS
  oder eine ältere Fassung zu weit liest.
- **Nebenwirkung:** `IDE.SYS` und `NE2000.SYS` konnten PCI schon und finden es
  jetzt. IDE-Platten laufen am PIIX und an Verwandten mit Busmaster-DMA
  (`/NODMA` schaltet ab), NE2000-Karten gehen auch als PCI-Karte (RTL8029).
- **Grafik von VMware und QEMU**: Deren BIOS wechselt die Bank mit
  386-Befehlen, die der Kernel im Protected Mode nicht aufruft. Bisher blieb
  es daher bei 640×480 mit 16 Farben. Findet sich kein anderer Weg, nimmt der
  Kernel jetzt VBE 2.0 mit linearem Bildspeicher (`vbe_lfb` in `vbe12.c`,
  `SV_LFB` in `vgagfx.c`): `VioSetPlane` biegt den Selektor des Programms auf
  die nächsten 64 KB um. GUI.EXE ist unverändert. DMESG: „VESA 2.0 …“.
- **`VMSVGA.SYS` gibt es hier nicht.** Der Treiber stellt den Modus nicht ein,
  er beschleunigt nur (Zeiger, Kopien im Bild), und in QEMU nur mit True Color,
  das die 5.x nicht hat. In 256 Farben ließe er sich nirgends prüfen.

Geprüft in QEMU 8.2: Setup-CD auf leerer Platte am AHCI von q35 mit `e1000e`
(FORMAT, SETUP erkennt beide Treiber, Start von der Platte, DHCP); `e1000` und
AHCI auf derselben Leitung (IRQ 10), dabei zwei Übertragungen mit WGET neben
XCOPY von der CD, Dateien gleich, `fsck.fat` ohne Fehler, ebenso alles mit
`/NOIRQ`; Rechner ohne PCI (`isapc`) mit NE2000 und Oberfläche; `-vga vmware`
und `-vga std` mit 640×480, 800×600 und 1024×768, Sitzungswechsel. In 86Box:
`mr286` (286/25, 4 MB) mit Oberfläche, Kopieren und beiden Treibern ohne Gerät,
P3B-F mit IDE-DMA und Trio3D/2X (vorher 16 Farben, jetzt 256 in 1024×768).
Nachtrag: PCnet in QEMU (SETUP, DHCP, Ping) und 86Box (P3B-F); Ton mit
`tests/durchsicht/ton/start.sh` von `main`: ES1370 in QEMU, ES1371 in 86Box,
fünf Formate Wiedergabe, Aufnahme in QEMU; 32 PCI-Brücken in QEMU; CD-Zugriffe von
Start, SETUP und Kopieren in QEMU aufgezeichnet, keiner hinter dem Ende. In VMware selbst nicht gelaufen.
LSI Logic (QEMU `mptsas1068`): Setup-CD auf leerer Platte mit HPFS, Start von der
Platte, `\DOS` kopiert und mit FC verglichen, CHKDSK und `hpfsck.py` sauber, Netz
auf derselben Interruptleitung, Setup-CD selbst am LSI. Den 53C1030 bildet QEMU
nicht nach.
