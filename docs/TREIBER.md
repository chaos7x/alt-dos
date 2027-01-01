<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Treiber und Hardware

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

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

- ATAPI-Laufwerke mit Status 00h (18.12.2026): Nach dem Reset löschen
  Paketgeräte DRDY (ATA-4), der Status lautet dann 00h – `IDE.SYS` hielt
  das für „kein Gerät“ und fand das CD-ROM am ISA-IDE von 86Box
  (`ide_isa`, CD als primärer Master) nicht. Jetzt gilt bei 00h die
  Signatur 14h/EBh im Zylinderregister (nur lesen) als ATAPI-Gerät,
  weiter mit IDENTIFY PACKET DEVICE. Geprüft in 86Box `n386` mit
  `ide_isa`: CD erkannt, CDPLAY spielt, MMTEST CD 0 Fehler.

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
  wäre nur Kosmetik. Den nativen 32-Bit-Betrieb (PCI, VLB, EISA) macht
  seit 6.8 `BUSLOGIC.SYS` (unten).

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

- Mausrad (6.8, Wunsch des Nutzers, 26.12.2026): `MOUSE.SYS` schaltet eine
  PS/2-Maus mit der Folge Abtastrate 200, 100, 80 um (Kennung 03h, danach
  Pakete zu vier Byte) und erkennt serielle Radmäuse an „MZ“; `/NOWHEEL`
  lässt das weg. Nach dem APM-Schlaf schaltet `DRV_RESUME` das Rad wieder
  ein; vergisst die Maus es von selbst, merkt der Treiber es am ersten
  Byte und liest wieder drei. `USBHID.SYS` liest die Berichtsbeschreibung
  (`docs/USB.md`). Gemeldet wird über `DH_MOUEVENT2` (`docs/DDI.md`),
  gelesen im Feld `wheel` von `MouReadEvent`. Sitzungen im Vollbild, deren
  Programm die Maus nicht öffnet und den Cursor versteckt, bekommen
  Pfeiltasten. Was die Oberfläche daraus macht: `docs/GUI-NATIV.md`
  „Mausrad und rechte Maustaste“. Geprüft in QEMU (PS/2, USB) und in 86Box:
  386DX/40 mit serieller Maus, P3B-F mit PS/2- und mit USB-Maus. Falle:
  Die SDL-Fassung von 86Box zählt eine Raste nur als 1/120 (die Qt-Fassung
  richtig), im Test also `xdotool click --repeat 120`. Nach
  `POWER SUSPEND` (echter Schlaf auf dem P3B-F) gehen Rad und rechte Taste
  weiter.

- Freie Maus in virtuellen Maschinen (6.10, 31.12.2026): Unter VMware
  (Fusion, Workstation, ESXi), QEMU und Proxmox fängt der Wirt den Zeiger
  nicht mehr, er wandert frei zwischen dem Fenster der VM und dem übrigen
  Bildschirm. `MOUSE.SYS` erkennt das selbst und meldet beim Start „Zeiger
  wandert frei …“; `/NOVM` schaltet es ab. Gefragt wird nur, wenn CPUID einen
  Hypervisor nennt oder eine Karte von VMware am PCI hängt; auf echten
  Rechnern bleibt alles, wie es war.
  - Weg: die „Hintertür“ von VMware am Port 5658h (Kern
    `drivers/chip/vmmouse.h`, auch für 7.x; Ablauf nachgelesen in Linux
    `vmmouse.c` und in QEMU). Die PS/2-Maus bleibt angemeldet, ihre Pakete
    kündigen nur an, dass beim Wirt Ereignisse warten. Kommen 40 Pakete ohne
    ein Ereignis oder meldet der Wirt einen Fehler, der sich nicht beheben
    lässt, arbeitet der Treiber als gewöhnliche PS/2-Maus weiter.
  - An den Kernel gehen Stellen statt Schritte (`DH_MOUABS`, `docs/DDI.md`
    „Maus-DDI 1.2“), umgerechnet auf den Modus der Sitzung vorn. DOS-Programme
    im Textmodus bekommen dieselbe Stelle (`VM_DELTA` mit x, y, `VMOUSE.SYS`).
  - **DOS-Box in Grafik im Vollbild** (Spiele, Windows 3.1): Dort zählen
    Schritte ohne Rand, also stellt der Treiber auf die PS/2-Maus um, und der
    Wirt fängt den Zeiger wie früher. Zurück geht es mit der ersten Bewegung,
    sobald wieder eine andere Sitzung vorn ist.
  - Geprüft in QEMU mit `tests/durchsicht/kern/vmmaus.sh` (Textsitzung mit 25
    und 50 Zeilen, DOS-Box in Text und Grafik, Oberfläche mit 16 Farben, dazu
    True Color 1024×768 mit `VMSVGA.SYS`, 6000 Ereignisse hintereinander,
    DEVLOAD), ohne Hintertür wie zuvor; in 86Box P3B-F (PS/2) und
    386DX/40 (seriell) bewegt sich der Zeiger wie bisher. **In VMware selbst ungeprüft.**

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

- Weitere SCSI- und IDE-Controller für 6.7 (Entscheidung des Nutzers,
  24.12.2026: „zuerst AIC-6360, AIC-789x und AMD 53C974, dazu weitere
  IDE-Controller“; Karten nur für den XT entfallen). Register aus den
  Datenblättern, Verhalten in 86Box nachgelesen, kein fremder Code. Alles
  in 86Box geprüft (P3B-F, wo nichts anderes steht): erkennen, XCOPY von
  \DOS auf die Platte und dort noch einmal, CHKDSK, danach `fsck.fat` und
  Vergleich der Inhalte gegen das Abbild, CD lesen.
  - `drivers/scsilib.h`: gemeinsame obere Schicht der neuen SCSI-Treiber
    (Suche, READ/WRITE(10) bis 16 Blöcke, Sense, Wechselplatten, CD-Audio,
    EJECT, FLUSH). Der Treiber liefert nur `run(id, cdblen, len, tmo)`.
  - `AM53C974.SYS` (`drivers/am53c974.c`, PCI 1022:2020): Auswahl mit ATN
    und Befehl aus dem FIFO, Daten per DMA des Chips, Überzähliges
    verworfen, IRQ geteilt. Auch in QEMU (`-device am53c974`, `dc390`) mit
    `/NOIRQ`, DEVLOAD /U und Neuladen; Start von der Platte am DC-390 über
    dessen BIOS; SETUP von CD auf eine Platte am 53C974 und Start davon
    (QEMU).
  - `AIC6360.SYS` (`drivers/aic6360.c`): Erkennung erst nur lesend, dann
    Ports belegen, dann Probe über den STACK-Zeiger. PIO über den FIFO mit
    Interrupt je Phase. Dazu 386DX/40 mit 4 MB und AHA-1520A, Start von
    der Platte am Karten-BIOS.
  - `AIC7XXX.SYS`: Ultra2 (PCI 9005h: 0010, 0011, 001F, 0050, 0051, 005F).
    Unterschiede: SCSIID bei 0Fh (05h ist SCSIOFFSET), Daten über die
    Vorstufe (HADDR, HCNT, SG_CACHE_PRE = LAST_SEG, dann DFCNTRL
    PRELOADEN; STCNT lädt der Chip), SBLKCTL Bit 3/2 = Art der Treiber
    statt Kanal B, SXFRCTL0 DFON. Übertragen wird weiter asynchron.
    `find_card` nimmt die erste Karte, deren Ports frei sind – zweite Zeile
    für den zweiten Kanal der 3950U2. Geprüft: 2940U2W, 3950U2 (beide
    Kanäle, IRQ 10 und 11), 2940U wie vorher.
  - `IDE.SYS`: Kanaltabelle `chan[]` (höchstens 8) statt fester Ports; 0/1
    primär/sekundär, dann `pci_chans` (nativer Modus: BAR 0/2 Befehl, BAR
    1/3 + 2 Steuerung, BAR 4 Busmaster), dann `isa_chan` für 1E8h und 168h
    (erst nur lesen: Status = zweiter Status und Laufwerk ruht). Sperr-
    gruppe je Kanal, beim CMD 640 eine für beide. Die Interruptroutine
    bedient alle Kanäle des IRQ; CMD 646–649 halten ihn außerdem in
    MRDMODE (Busmaster + 1) fest. Geprüft mit gleichzeitigem Kopieren von
    Platte und CD: `ide_ter` + `ide_qua`, CMD 646, 648, 649, Promise
    Ultra133 TX2 mit `/DMA` (UDMA), Start der Setup-CD am Promise; CMD
    640B auf dem ASUS PCI/I-P5SP4 (Platten ohne LBA). QEMU: PIIX3 wie
    vorher, Weg ohne IDENTIFY (WD1003) mit 00h statt ECh. PCI-Karten im Ruhezustand (APM) sind nicht geprüft.
    Seit 26.12.2026 gehört ein Kanal dem ersten Treiber, der ihn belegt:
    Stand `IDE.SYS` doppelt in der CONFIG.SYS, bekam jede Platte zwei
    Buchstaben mit getrennten Puffern, und Schreiben zerstörte das
    Dateisystem (86Box). `AHA154X.SYS` und `NCR5380.SYS` halten es ebenso.
  - Nicht gemacht: Wide/synchron an den neuen Chips.
  - Dabei gefunden (P5SP4 mit 8 MB, Award 4.51G): INT 15h E820h und E801h
    nennen immer 14 MB ab 1 MB. Der Kernel vergab Speicher, den es nicht
    gibt, und schrieb ihn als FFh in die FAT. `start.asm` („mem_cap“):
    meldet die Karte über 16 MB nichts, endet der RAM spätestens dort, wo
    AH=88h es sagt.

- BusLogic und QLogic für 6.8 (Wunsch des Nutzers, 26.12.2026), auf
  `scsilib.h`. Nachgelesen in den Linux-Treibern BusLogic.c und qla1280.c
  und in 86Box, kein fremder Code. Alles in 86Box geprüft, P3B-F, wo nichts
  anderes steht: Start von der Platte an der Karte, zwei Sitzungen kopieren
  gleichzeitig zwischen zwei Platten und CD, CHKDSK, danach `fsck.fat` und
  Vergleich der Inhalte. Beide Treiber sind 286-tauglicher Code.
  - `scsilib.h`: `sl_ids` = 8, 16 (Wide) oder 32 (zwei Kanäle; ID Bit 4 =
    Kanal B). Vor dem Einbinden `SL_CDBOUT` (Treiber braucht die Daten-
    richtung im Voraus, `cdb_out()`) und `SL_CARDID` (Karte kennt ihre ID,
    kein `/ID:`).
  - `BUSLOGIC.SYS` (`drivers/buslogic.c`, PCI 104B:1040 und 0140):
    MultiMaster im 32-Bit-Betrieb (Befehl 81h, erweiterte Mailboxen und
    CCB), dadurch auch über 16 MB ohne Umkopieren. Steht vor
    `AHA154X.SYS`: Die PCI-Karten zeigen sich wahlweise auch unter 330h,
    diesen Zugang schaltet der Treiber ab (95h), und `AHA154X.SYS` lässt
    belegte Ports in Ruhe. VLB- und EISA-Karten (BT-445, BT-74x) sehen aus
    wie ein Adaptec, laufen ohne Zutun weiter mit `AHA154X.SYS` und nur
    mit `/P:330` hier. IRQ, eigene ID und Wide nennt die Karte. Geprüft:
    BT-958D (IDs 0–12, `/NOIRQ`, ohne Karten-BIOS neben einer IDE-Platte)
    und BT-445S im 486DX2/66 mit VL-Bus.
  - `QLOGIC.SYS` (`drivers/qlogic.c`, PCI 1077: 1020, 1080, 1240, 1280,
    1016, 1216): Anforderungs- und Antwortring zu je 16 Einträgen,
    Auto-Sense der Karte. Die Karten brauchen eine Firmware, deren Lizenz
    nicht zur GPL passt. Der Treiber bringt keine mit, sondern startet die,
    die das Karten-BIOS beim Einschalten geladen hat. Ist das BIOS
    abgeschaltet, sagt er das und lädt nicht. Geprüft: ISP1020A, 1040B,
    1080, 1240, 1280 und 12160A mit den BIOS-Fassungen aus 86Box, Wide-IDs,
    Kanal B, `/NOIRQ`, BIOS aus. Der ISP10160 ist nicht geprüft (86Box hat
    ihn nicht). Kein APM-Schlaf (nach dem Aufwachen fehlt die Firmware).
  - Die Suche an Zweikanalkarten dauert rund 13 s: 250 ms Wartezeit je
    leere ID.
  - Gegenprobe nach der Änderung an `scsilib.h`: AHA-1542CP, DC-390,
    AHA-1520A. Die Advanced Core AC-520 (AIC-6360) läuft ohne Zutun mit
    `AIC6360.SYS`.

- `AIC7XXX.SYS` am EISA-Bus (6.8, 26.12.2026): AHA-274x mit AIC-7770.
  - Suche über `drivers/eisa.h` (für alle EISA-Treiber): erst „EISA“ im
    BIOS bei F000:FFD9, dann die Kennung je Steckplatz (zC80h; ADP7770/
    7771). Register ab zC00h wie bei den PCI-Chips.
  - Anders: BCTL Bit 0 gibt Busmaster und Interrupt frei; IRQ, ID,
    Abschluss und FIFO-Schwelle stehen bei 5Ah–5Dh (vom EISA-BIOS
    geladen). Ohne EISA-Einrichtung ist der IRQ 0: Abfragebetrieb oder
    `/I:9`–`/I:15`. Ob Pegel oder Flanke (HCNTRL IRQMS), sagt das ELCR.
  - Der zweite Kanal der 274xT wird nicht bedient (beide Kanäle liegen
    hinter denselben Registern, ein Treiber je Chip).
  - 86Box, AIR 54TDP (EISA/PCI, Pentium 100, Start von Diskette): 274x mit
    IRQ und Abfrage, 274xW mit Wide-Platte an ID 12, 274xT; Dauertest mit
    zwei Sitzungen, CD, CHKDSK, Vergleich. Gegenprobe 2940U und 2940U2W.

- `AHA1740.SYS` (`drivers/aha1740.c`, 6.8, 26.12.2026): AHA-174x am
  EISA-Bus auf `scsilib.h` und `eisa.h` (Kennungen ADP0000–0002, ADP0400).
  - Erweiterter Modus: Adresse des ECB nach zCD0h (32 Bit), `40h | Ziel`
    nach ATTN zCD4h; Ergebnis in G2INTST zCD6h und im Statusblock (Byte 2
    Fehler der Karte, 0Ah = keine Antwort, Byte 3 Status des Ziels). Sense
    holt der Treiber mit REQUEST SENSE wie die anderen.
  - PORTADR zCC0h Bit 7 = erweiterter Modus. Ist nur ein ISA-Port
    eingestellt, lehnt der Treiber ab (`AHA154X.SYS`); ist gar nichts
    eingerichtet, schaltet er den Modus selbst ein, IRQ dann mit `/I:n`,
    sonst Abfragebetrieb.
  - 86Box (AIR 54TDP, Pentium 100): 1740 mit IRQ 11, 1742A in Platz 3 mit
    Abfrage, doppelte Zeile abgewiesen; Dauertest wie bei der 274x. Der
    Standardmodus ist nicht geprüft, 86Box bildet ihn nicht nach.

- `IDE.SYS` (6.8, 26.12.2026): HighPoint (1103h: 0004, 0005, 0007, 0008).
  Der HPT366 hat je Kanal eine PCI-Funktion (Ausgabe unter 3), die
  späteren beide in einer. Nur PIO wie bei den älteren Promise-Karten.
  86Box: HPT366 (ABIT BE6-II), HPT370 (BE6-II 1.2), Promise Ultra66 mit
  Platte; CD am Ultra66 ungeprüft, das BIOS der Karte bleibt dort schon vor
  AT-DOS stehen. VL-Bus im 486DX2/66: QDI QD6500, OPTi 82C611, Winbond
  W83769F laufen ohne Zutun.
  `/CMD640`: der CMD 640 am VL-Bus lässt sich nur über Port 78h/178h
  finden (schreibend, daher nicht von selbst); der Schalter macht den
  zweiten Kanal auf und stellt das Vorauslesen ab wie am PCI.
- `RES_PCI` (DDI 1.3): PCI-Geräte ohne eigene Ports in der Belegungsliste.
  `AHCI.SYS` doppelt in der CONFIG.SYS zeigte jede Platte zweimal, VirtIO
  hielt den Start an; die zweite Zeile findet jetzt nichts (QEMU, AHCI,
  VirtIO-Block und -SCSI, alt und 1.0).
- `WD33C93.SYS` (`drivers/wd33c93.c`, 6.8, 26.12.2026): Maynard-Karte auf
  `scsilib.h`. „Select and Transfer“ (08h) macht Auswahl, Befehl und Status
  allein; die Daten gehen über das Datenregister, sobald DBR steht. Meldet
  der Chip eine Datenphase zurück (18h/19h, 48h/49h), macht „Transfer Info“
  (20h) weiter, bei weniger Daten als bestellt holt Befehlsphase 46h den
  Status. Erkannt wird nur lesend (Hilfsstatus in Ruhe), dann über zwei
  Befehlsregister. 86Box (54TDP): Dauertest wie bei der 274x, doppelte
  Zeile abgewiesen. Auf Diskette 5: die Karte hat kein BIOS, starten kann
  man von ihr nicht.
- SETUP probiert die Plattentreiber der ISA-Suche schon vor der Wahl des
  Ziels, wenn sonst keine Platte da ist (`isa_disks`; 86Box: Einrichten auf
  einer Platte an der AHA-1740).

- `NCR5380.SYS` mit Speicherfenster (6.8, 26.12.2026): Trantor T128 und
  T130, Longshine LCS-6821N, Rancho RT1000B, Corel LS2000. Bisher ging
  nur der T130B über Ports.
  - Zwei Bauarten: 53C400 im Fenster (5380 bei 3880h, Puffer 3900h,
    Steuerung 3980h) und Trantor T128 (Steuerung 1C00h, 5380 bei 1D00h mit
    32 Byte je Register, Daten 1E00h, Blöcke zu 512 Byte). Alle Zugriffe
    laufen über `rd`/`wr`/`bufcpy`, der Rest des Treibers ist gemeinsam.
  - Suche C800h–DC00h in 16-KB-Schritten nach den Ports. `DH_PHYSMAP`
    blendet je Versuch nur die eine Seite mit den Registern ein,
    `DH_PHYSFREE` (51, neu) gibt sie wieder her: am Ende ist eine Seite
    belegt statt bis zu zwölf.
  - Dort kann RAM einer anderen Karte liegen. Geschrieben wird erst, wenn
    alle Register zu einem 5380 passen („Phase passt“ gegen Bus und
    Zielbefehlsregister gerechnet), und das Bit muss dem Register folgen.
  - Das Longshine-BIOS lässt das letzte Gerät in der Meldungsphase
    hängen: die Suche verlangt deshalb keinen freien Bus, `init` setzt ihn
    dann zurück.
  - `RES_MEM` (4, neu) meldet das Fenster in der Belegungsliste an (Segment,
    Paragraphen): eine doppelte Zeile findet die Karte nicht noch einmal;
    MSD, Geräte-Manager und `iomem` zeigen es.
  - 86Box (P3B-F, dazu IDE): alle fünf und der T130B, zwei Sitzungen
    kopieren gleichzeitig, CD, CHKDSK, Inhalte verglichen. Mit dem BIOS
    8.10R des Rancho hängt der P3B-F schon vor dem Start des Systems, mit
    8.20R läuft er. Auf 5.x fehlt `DH_PHYSMAP`, dort bleibt es beim T130B.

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
  des Karten-BIOS (C800h–DC00h), seit 6.8 (siehe unten); AHA-1520A und
  SB16-SCSI: AIC-6360.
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
  Bereich ab 80000h (seit 24.12.2026 ab 7C000h, seit 27.12.2026 ab 7D000h, seit 28.12.2026 ab 79000h, `PRE_HI`; `mem_init(..., 512, ...)`, dann `mem_free`).
  Seit AHCI.SYS (17.11.2026) reichten 60 KB nicht mehr (ISO9660.IFS
  „nicht gefunden“, 66,8 KB vorgeladen): Stellen in `pre[]` sind jetzt
  Paragraphen (`off`, `pre_used`, `pre_max`), Bereich bei >= 600 KB
  von 8000:0000 bis vor die EBDA (0040:0013 · 64 − 8000h, ~127 KB),
  sonst wie bisher 0060:0000 (`pre_max` 760h); `pre_read` blendet
  SCRATCH2 auf die Datei ein.
  Vorladen voll (10.12.2026, vom Nutzer gemeldet: nach `CONVERT C:
  /FS:HPFS` „Vorladebereich voll“, „HPFS.IFS: nicht gefunden“ – mit Ton,
  Netz (TCPIP.SYS 33 KB), Boxen und CD war bei 16 Dateien bzw. ~127 KB
  Schluss, und `HPFS.IFS` für die HPFS-Startpartition kam als letztes
  dran). Jetzt: (1) Reihenfolge wie OS/2 – erst `BASEDEV=`, beim Start
  von HPFS dann `HPFS.IFS`, danach `DEVICE=`/`IFS=`; (2) `NPRE` 32
  statt 16; (3) doppelte Zeilen nur einmal (`have`); (4) was nicht mehr
  passt, holt `config_sys` von der Startpartition (`cfg_drvpath`, ITEXT:
  Name ohne Laufwerk, nicht auf Z: -> `find_boot_vol`, bei HPFS vorher
  `mount_mods`; gesucht im Pfad, `\DOS\SYSTEM`, `\DOS`) – die
  BASEDEV-Platten sind dann schon eingehängt; Meldung „Vorladebereich
  voll - Rest von der Startpartition“; (5) eine zweite `IFS=`-Zeile
  für ein schon geladenes Modul meldet „schon geladen“ (`cfg_dupifs`).
  In QEMU geprüft: FAT-Start mit 34 Dateien in CONFIG.SYS (22
  vorgeladen, Rest von C:, kein „nicht gefunden“), dazu der Weg des
  Nutzers – große CONFIG.SYS, `CONVERT C: /FS:HPFS`, Neustart: C: als
  HPFS eingehängt, übrige Treiber von `C:\DOS\SYSTEM` auf HPFS.
  86Box `n386p` (386DX/40, 4 MB, AHA-154x): 13 Zeilen plus zehn
  Netztreiber und zweimal `IFS=HPFS.IFS` – Rest von `C:\DOS\SYSTEM`,
  HPFS.IFS geladen, die zweite Zeile „schon geladen“.
  Nachtrag (10.12.2026, vom Nutzer gemeldet: danach fehlten VSB.SYS,
  VEMS.SYS und ISO9660.IFS – „CD-ROM ohne Dateisystem“): in seiner
  CONFIG.SYS stehen sie vor `IFS=HPFS.IFS`; beim Start von HPFS kam der
  Rückgriff auf C: erst an das Laufwerk, wenn das Modul bei seiner
  eigenen Zeile geladen war. Jetzt lädt `config_sys` es zu Beginn des
  zweiten Durchgangs, gleich nach den BASEDEV-Zeilen (`cfg_hpfs_mod`),
  die eigene Zeile meldet „schon geladen“. Geprüft mit dieser
  Reihenfolge (ISO9660/VSB/VEMS vorn, zweimal `IFS=HPFS.IFS` hinten,
  Vorladebereich voll) auf `atdos-hpfs.img`: QEMU (IDE, CD als D:) und
  86Box (386DX/40, 4 MB, AHA-154xC) – alle Treiber geladen, D: mit
  Dateisystem, hpfsck 0 Fehler.
  Nachtrag (14.12.2026, Wunsch des Nutzers): Die eigene `IFS=HPFS.IFS`-
  Zeile sah nach einem Fehler aus – sie erschien zweimal im Start-
  protokoll, die zweite mit „schon geladen“, obwohl sie nur einmal in
  der CONFIG.SYS steht. `cfg_hpfs_mod` liefert jetzt den Platz des
  selbst geladenen Moduls (`cfg_dupifs` gibt Platz + 1), `config_sys`
  übergeht dessen Zeile still; andere doppelte `IFS=`-Zeilen melden
  weiter „schon geladen“. In QEMU geprüft (HPFS-Start mit aktiver
  `IFS=HPFS.IFS` und doppelter `IFS=ISO9660.IFS`: HPFS einmal im
  Protokoll, ISO9660 „schon geladen“).

- Busdienste (Vorschlag mit dem Nutzer abgestimmt: im Kernel statt
  PCI.SYS/ISA.SYS, wie OEMHLP$ bei OS/2), in QEMU geprüft (PC mit NCR
  und SB16, `isapc` ohne PCI): `kernel/bus.c` in KTEXT2 (erstes
  Codesegment ist mit ~61 KB fast voll). `pci_init` beim Start nach
  fd_init: CF8h erst lesen – Bits 0–1 ungleich 0 = kein PCI-Host,
  nichts schreiben (ISA dekodiert 10 Bit, CF8h wäre 0F8h =
  Koprozessor); Tabelle `pci_tab` (32, Bus 0 + hinter Brücken; PCI-Brücken selbst nur in der ersten Hälfte, VMware hat 33,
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
  Karte und nicht an ein anderes PnP-Gerät vergeben; ein Bereich mit dem
  Lese-Port gilt als belegt – Lesen dort holt das nächste Byte der
  Ressourcendaten, 09.12.2026: PCnet-ISA+ in 86Box, 200h–217h mit
  Lese-Port 20Bh, bekam weder IRQ noch DMA; `want_irq` nach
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

- SB16-IRQ (26.12.2026): Beim SB16 (DSP 4.xx) steht der IRQ nur im
  Mixerregister 80h. Liegt auf dem eingestellten ein PCI-Gerät (P3B-F: USB
  und RTL8139 an IRQ 5) oder ein anderer Treiber, nimmt `take_irq` den
  nächsten freien aus 5, 7, 10, 9 und schreibt ihn in den Mixer; `/I:`
  gilt immer. Vorher meldete der Treiber nur OPL3, und es gab keinen Ton.
  86Box P3B-F mit AWE32: IRQ 7, PLAY mit WAV und MIDI, Klangrecorder.
- **Ältere Soundkarten** (Wunsch des Nutzers, 26.12.2026, 6.8). Neben
  `SB16.SYS` vier Treiber, je Karte nur die Hardware; alles andere
  (Ringpuffer, Aufträge, OPL, MPU-401, Formatwandlung, Wahl von IRQ und
  DMA) steht in `drivers/audlib.h`. Seit 6.9 kennt die Karte selbst ein
  Kartenkern in `drivers/chip/`, den die 7.x mitbenutzt
  (`docs/TREIBERKERN.md` „Ton“):

  | Treiber | Karten | Besonderes |
  |---|---|---|
  | `SB16.SYS` | Sound Blaster 1.0 bis AWE64, Thunder Board, AdLib | 8-Bit-Karten spielen jetzt auch 16 Bit und Stereo (umgerechnet) |
  | `WSS.SYS` | Windows Sound System, AD1848/CS4231 an 530h, 604h, E80h, F40h | 16 Bit, 48 kHz |
  | `PAS16.SYS` | Pro Audio Spectrum 16, 16D, Plus | Plus: 8 Bit, kein Mixer; die SB-Nachbildung der Karte ist aus |
  | `ESS.SYS` | ESS ES688, ES1688 | 16 Bit; mit `SB16.SYS` laufen sie als SB Pro mit 8 Bit |
  | `GUS.SYS` | Gravis Ultrasound, 3.7, MAX | Ton im Speicher der Karte (GF1-Stimmen), Aufnahme nur 8 Bit, keine FM, kein GF1-Synthesizer für MIDI |

  `/A:` Port, `/I:` IRQ, `/D:` DMA von Hand; `/NOFM`, `/NOMPU` wie bei
  SB16.SYS. `/P:n` nennt den eigenen Interrupt einer MPU-401 für den
  MIDI-Eingang (`docs/MULTIMEDIA.md` „Stufe 5“; SB16, ESS1688 und GUS
  brauchen ihn nicht, PAS16 wird nur alle 10 ms abgefragt). Nur einer kann geladen sein (`DH_AUDREG` mit BX = 1), der
  erste gilt – in `tools/treiber.def` stehen die vier deshalb vor
  SB16.SYS. SETUP entlädt vor der Tonsuche SB16.SYS (Diskette 1 lädt ihn
  immer; nicht bei einer SB16/AWE) und lädt ihn wieder, wenn keiner der
  vier seine Karte findet (`snd_free`/`snd_back` in task_setup.c).

  **Formatwandlung** (`conv` in audlib.h): `hw_fmt` der Karte sagt, was
  sie statt des verlangten Formats spielt; Bits, Kanäle und Rate rechnet
  der Treiber beim Füllen um (ohne 32-Bit-Division, 286-tauglich).
  Aufnahme wird nicht umgerechnet: Was die Karte nicht kann, lehnt
  `AUD_RECOPEN` ab (SB 1.x/2.0 über 15 kHz und Stereo; PAS16 mit 44,1 kHz
  stereo, weil ihr Zähler nur 42,6 oder 45,9 kHz trifft).

  **GF1**: Stimme 0 und 1 laufen im Kreis über die 16 KB im Kartenspeicher
  (stereo verschachtelt, Schritt 2), eine dritte, stumme Stimme meldet je
  Viertelabschnitt den IRQ; die fertigen Abschnitte gehen per DMA hinauf.

  Geprüft in 86Box, 386DX/40 mit 4 MB (`asus386`), Mitschnitt nach
  Frequenz ausgewertet: fünf Formate (8/16 Bit, mono/stereo, 8–44,1 kHz)
  ohne Lücken auf SB 1.0, 1.5, 2.0, Pro v1/v2, 16, Thunder Board, WSS,
  PAS16, PAS16D, PAS Plus, ES688, ES1688, GUS, GUS 3.7, GUS MAX; Aufnahme
  (Takt und Länge, 86Box liefert Stille), Mixer und FM auf je einer Karte
  jeder Art, AdLib allein, AWE32 (Erkennung, WAV, FM); Ton der DOS-Box und
  `MMTEST` der Oberfläche auf GUS, WSS und SB 1.5 (die zwei Meldungen
  „nach 2 s“ kommen vom Startklang, der die Karte noch belegt; mit dem
  alten SB16.SYS genauso); `SETUP /HW` mit WSS, ESS, GUS MAX, PAS16, SB Pro.
  Nicht geprüft: MIDI am Ausgang (86Box ohne MIDI-Gerät), APM-Schlaf,
  PnP-Karten mit CS4231 (nur von Hand mit `/A /I /D` oder als SB Pro).
- **Soundkarten am PCI-Bus** (Wunsch des Nutzers, 30.12.2026, 6.9; „die
  vorhandenen zurückportieren“): Die Kartenkerne `chip/es137x.h`, `ac97.h`
  und `hda.h` kamen aus der 7.x, in der 6.9 fehlten nur die Hüllen.

  | Treiber | Karten | Besonderes |
  |---|---|---|
  | `ES137X.SYS` | Ensoniq AudioPCI (ES1370, ES1371), Sound Blaster PCI 64/128 (ES1373, CT5880), Ton von VMware | der ES1370 nimmt nur mit 44,1 kHz auf (ein Takt für beide Richtungen) |
  | `AC97.SYS` | Ton auf der Hauptplatine: Intel ICH bis ICH7, 440MX | |
  | `HDA.SYS` | HD Audio: Intel ICH6 bis Serie 7, VIA, ATI/AMD, VMware | Register im Speicher (`DH_PHYSMAP`); kein Regler MASTER |
  | `CMI8X38.SYS` | C-Media CMI8338, CMI8738 | acht feste Raten; FM (388h) und MPU-401 (330h) |
  | `SOLO1.SYS` | ESS Solo-1 (ES1938, ES1946) | FM (388h), MPU-401 am Port des BIOS |
  | `AWE64D.SYS` | Creative Sound Blaster AWE64D (EMU8008) | spielt über zwei Stimmen der Wavetable aus dem Hauptspeicher, eine dritte gibt den Takt; FM und MPU-401; mit einer Klangbank spielen die übrigen 29 Stimmen MIDI, siehe unten |
  | `YMF7XX.SYS` | Yamaha YMF724, 740, 744, 754 (DS-1, WaveForce 192 XG) | nur in 86Box, siehe unten; FM und MPU-401 (330h) |
  | `AU8830.SYS` | Aureal Vortex 2 (SQ2500, Monster Sound MX300) | MPU-401 (330h); keine FM: der Chip merkt sich nur die Register, den Klang rechnet bei Aureal der Treiber |

  Alle spielen und nehmen mit 16 Bit stereo auf, den Rest rechnet
  `audlib.h` um – seit 6.9 auch bei der Aufnahme (`AUD_RECCONV`, dieselbe
  `conv()` andersherum; die ISA-Karten lehnen Fremdes weiter ab). `/LINE`
  nimmt vom Line-Eingang statt vom Mikrofon auf. FM und MIDI haben die
  ersten drei nicht; 388h und 330h schalten die anderen nur ein, wenn dort
  noch keine Karte antwortet (`/NOFM`, `/NOMPU`). In der DOS-Box spielt die
  nachgebildete Sound Blaster über sie. SETUP findet sie an der PCI-Kennung, ohne den Treiber zu laden
  (vor `SB16.SYS`; der erste geladene gilt). Diskette 8.
  Gemeinsames für PCI: `AUD_PCI` in `audlib.h` (`aud_pci` sucht und belegt,
  IRQ immer geteilt, `hw_dead` meldet eine stumme Karte, `aud_pause` für
  Wartezeiten auch ohne Interrupts).
  **MIDI auf der AWE64D** (30.12.2026, Anlass: Musik in Doom kam nur mit
  „Sound Blaster“, also über FM): `AWELOAD Datei.SF2` bzw. `CTLAWE` lädt eine
  Klangbank wie bei der AWE32, danach geht MIDI – auch „General MIDI“ aus der
  DOS-Box – an die Wavetable statt an den MIDI-Anschluss (`/MPU` lässt es dort,
  `/NOAWE` schaltet sie ab). Die Klänge liegen seitenweise im Hauptspeicher
  (`DH_PAGES`, höchstens 28 MB, dem System bleiben 2 MB bzw. ein Sechzehntel)
  und werden mit `AWELOAD /U` wieder frei; der Kern `drivers/awesyn.h` ist
  derselbe wie in `SB16.SYS`. **Die Karte hat kein GM-ROM**: Bänke wie
  `SYNTHGM.SBK`, die sich dort bedienen, bleiben ganz oder zum Teil stumm
  (AWELOAD nennt die Zahl), gebraucht wird eine SF2 mit eigenen Klängen. Aus
  demselben Grund geht in Spielen die Einstellung „AWE32“ nicht. Ohne Bank
  braucht MIDI ein Gerät am Anschluss (86Box: „MIDI Out Device“).
  Geprüft in 86Box P3B-F mit einer erzeugten Bank von 5 MB
  (`tests/durchsicht/ton/mksf2.py`): PLAY, `MPU.COM` in der DOS-Box, Digitalton
  dazu, `DEVLOAD /U`; Gegenprobe AWE32 (ISA). Doom selbst und fertige
  GM-Bänke sind auf dieser Karte nicht geprüft.
  **Yamaha auf echter Hardware**: Die beiden Prozessoren im Chip brauchen
  ein Programm (Mikrocode), das Yamaha gehört und das niemand frei
  weitergeben darf; wir legen es nicht bei. Ohne es bleibt eine echte
  Karte stumm, auch ihre FM. 86Box bildet nur das Ergebnis nach und
  braucht es nicht. Wo es zu laden wäre, steht in `chip/ds1.h`.
  Geprüft mit `tests/durchsicht/ton/start.sh` (fünf Formate spielen, fünf
  aufnehmen, Frequenzen ausgewertet): QEMU ES1370, AC'97, HD Audio; 86Box
  P3B-F ES1370, ES1371, ES1373, CT5880, CMI8338, CMI8738, Solo-1,
  AWE64D, YMF724, YMF744, YMF754 (die letzten sieben auch FM), Vortex 2; Gegenprobe SB16 und SB Pro;
  `SETUP /HW`. AC'97 und HD Audio kennt 86Box nicht. Nicht geprüft:
  APM-Schlaf, `/LINE` mit Signal, echte Hardware.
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
  Aufnahme (6.6, `docs/MULTIMEDIA.md` Stufe 2): `AR_RECSTART`/`AR_READ`/
  `AR_RECSTOP` (13–15), derselbe Puffer mit DMA-Modus 54h, SB16 42h +
  BEh/CEh, DSP 2.01–3.xx 40h + 48h + 2Ch; `AUDCAP_REC`; in 86Box geprüft
  (Eingang Stille), QEMU kann keine SB16-Aufnahme.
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
  AR_MIDIRESET + neuer Stand. PLAY: `apps/midiplay.h` (Instrumente und
  Stimmen seit 28.12.2026 in `apps/fmsynth.h`, auch für die 7.x) – SMF 0/1 (bis 64 KB,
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
  Vom Nutzer bestätigt: SB 1.5 spielt und endet sauber. SB 1.0 brach
  nach einer Sekunde ab: 86Box steckt ihn auf IRQ 7, SB16.SYS nahm vor
  dem SB16 fest 5 an – nur der erste Einzelblock lief. Jetzt `find_irq`:
  DSP F2h löst einen Interrupt aus, mit CLI das IRR beider PICs ver-
  gleichen (Kandidaten 9, 3, 5, 7, 10, genau einer neu -> der), danach
  Basis+0Eh lesen; `/I:` geht vor. In 86Box mit SB 1.0 und 2.0 geprüft
  (SOUND.WAV volle 2 s im Mitschnitt).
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
  CD-Audio (6.6, `docs/MULTIMEDIA.md` Stufe 3): Treiberbefehl
  `DRV_CDAUDIO` (12; count = `CDA_*`, lba/blocks[0] = Anfang/Ende,
  blocks[1] = Länge der Antwort, Daten in den Puffer der Anforderung),
  in IDE.SYS, AHCI.SYS, AHA154X.SYS, NCR8XX.SYS, AIC7XXX.SYS,
  NCR5380.SYS und VIOSCSI.SYS; Befehle aus `drivers/cdaudio.h` (READ
  TOC 43h, PLAY AUDIO MSF 47h, PAUSE/RESUME 4Bh, STOP PLAY 4Eh, READ
  SUB-CHANNEL 42h, START STOP UNIT 1Bh, seit 6.7 READ CD BEh für
  `CDA_READ`: Audiorahmen roh, bis 32 KB), nach einem Fehler einmal
  wiederholt (Unit Attention). AHA154X/NCR5380 melden Lesefehler mit
  Sense 5 (Audiospur, beim Einhängen) nicht mehr.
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
  keine. Bleibt zurückgestellt (Entscheidung des Nutzers, 09.12.2026:
  APM Stufe 1+2 ohne Leerlauf).

- APM-Schlaf und -Ereignisse (6.6, 09.12.2026, Wunsch des Nutzers aus
  dem Abgleich mit den 90er-Systemen): `kernel/apm.c` (KTEXT2) verbindet
  sich beim ersten Takt mit dem Real-Mode-APM (5300h, 5301h – 02h „schon
  verbunden“ gilt –, 530Eh 1.2, 5308h/530Fh an), außer bei `APM=OFF`.
  Real-Mode-Ausflug mit `intno` 0115h = INT 15h in BIOS-Umgebung wie der
  INT-13h-Rückfall (PIC auf BIOS-Vektoren, PIT 18,2 Hz, STI; start.asm
  stellt beides danach zurück) – das BIOS braucht während 5307h seine
  Interrupts. `do_sleep`: Kernelsperre, `blk_flush`, `DRV_SUSPEND` (8)
  an alle Treiber (IFS-Module nicht, Erkennung an der Endung), Bild
  sichern (`vio_pm`), PCI-Kopfbereich aller Geräte sichern (`pci_pm`,
  Dwords 1–15 in eine Seite), 5307h CX = 1/2; danach PCI zurück (nur
  geänderte Dwords, Befehlswort zuletzt), `DRV_RESUME` (9), Tastatur-
  Wiederholrate, Bild neu (`hw_gfx`/`hw_lines` ungültig, `redraw`);
  Uhr: geschlafene Sekunden aus der RTC (Tagesrechnung nur mit Schieben)
  auf `ticks` (Boxen stellen sich über `account` selbst nach). Treiber:
  IDE (nIEN, Busmaster aus, PIIX-Zeitregister 40h–48h, danach Geometrie
  und PIO/DMA-Modus neu, `wait_idle` 1,5 s), NE2000 und RTL8139 (Chip
  neu starten, Ring/Multicast neu), Maus (PS/2 nur F4 – das Befehlsbyte
  des KBC nicht anfassen, sonst kam eine Geistertaste; die Quittung FAh
  verwirft `ack_skip`, sonst waren alle Pakete verschoben), virtuelle
  Geräte und TCPIP nur OK. Treiber, die nicht OK melden, zeigt POWER
  („Ohne Wiederaufnahme“). Ereignisse: `apm_poll` aus `tmr_poll` jede
  Sekunde (bei offener Anforderung alle 0,2 s) 530Bh: 1/9 Bereitschaft,
  2/0Ah Schlaf, 8 kritisch (sofort), 3/4/0Bh Aufwachen, das der Kernel
  nicht selbst ausgelöst hat (Treiber neu), 5 Akku schwach (Meldung).
  Befolgt wird nur ohne gehaltene Sperre und ohne Task mitten in einer
  Operation, sonst bei APM 1.1+ 5307h CX = 4 („in Arbeit“, BIOS wartet);
  `POWER EVENTS OFF` antwortet CX = 5 (abgelehnt).
  Geprüft: QEMU (SeaBIOS meldet nur „APM suspend request“ und kehrt
  zurück): POWER 1.2 verbunden, SUSPEND/STANDBY kehren zurück, Ping über
  NE2000 und RTL8139, GRAFIK-Bild und Maus danach, keine Geistertasten.
  86Box P3B-F (Award, 8 MB, PIIX4-IDE, RTL8139, Trio3D/2X): echter
  Schlaf (Bild schwarz, 86Box hält an, Monitor `pause` weckt), danach
  „Wieder wach.“, Ping, Uhr nachgestellt („zuletzt 12 s“), GRAFIK-Bild
  und Mauszeiger zurück; nach zwei Schlafphasen XCOPY \DOS (252
  Dateien), FC ohne Unterschied, CHKDSK sauber. BIOS-Ereignisse ließen
  sich in keinem Emulator auslösen: SeaBIOS kennt keine, der Award-
  Zeitgeber des P3B-F („Suspend Mode 30 Sec“) schaltet nur das Bild ab
  und meldet über 530Bh nichts – der Ereignisweg ist damit nur auf
  echter Hardware zu prüfen.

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
  `DRVL_DDI` -> `struct drv_info` aus `DRV_INFO` (seit 17.12.2026, alle
  Treiber; `docs/DDI.md`), DEVLOAD /L zeigt es als zweite Zeile.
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

- **USB-Sticks** erledigt (11.12.2026, Anregung des Nutzers: „Das
  p3b-f hat zumindest usb“, vorgezogen aus 7.0): `drivers/uhci.c` ->
  `UHCI.SYS` (`DEVICE=UHCI.SYS [/NOIRQ]`, REM-Beispiel in CONFIG.SYS,
  Diskette 4/`HDSYS4`, 7,4 KB). Eigener kleiner USB-Stapel nach der
  Intel-UHCI-Spezifikation 1.1 und „USB Mass Storage Class – Bulk-Only
  Transport“, kein fremder Code: PCI-Klasse 0C03h mit Prog-IF 00h (bis
  4 Controller), I/O aus BAR 4, Befehlsregister I/O + Busmaster,
  LEGSUP (C0h) 8F00h schaltet die SMI-Emulation des BIOS ab, danach
  2000h (PIRQDEN). Ein DH_DMABUF-Block von 3 Seiten: Rahmenliste (1024
  Zeiger auf eine QH), QH, 127 TDs zu 32 Byte, SETUP/CBW/CSW, 512 Byte
  Daten. 32-Bit-Felder werden am Stück gelesen/geschrieben (`rd32`/
  `wr32`). Übertragung: TDs an die QH hängen, Element-Zeiger abfragen,
  mit IRQ (IOC/Fehler/Short Packet) per ProcBlock warten, sonst Abfrage
  (`/NOIRQ`); Fehler -> STALL: CLEAR_FEATURE(HALT), bei Bedarf Reset
  Recovery (21h/FFh); Datenumschaltbit (Toggle) wird nach einem Abbruch
  aus der Zahl der fertigen TDs nachgeführt. Jeder Anschluss des
  Root-Hubs ist eine Einheit (`DRV_BS_REMOVABLE`, je ein Laufwerks-
  buchstabe): Port-Reset 60 ms, Low-Speed übergangen, GET_DESCRIPTOR,
  SET_ADDRESS, Konfiguration mit Schnittstelle 08h/06h (auch 05h/02h)/
  50h und zwei Bulk-Endpunkten, SET_CONFIGURATION; danach SCSI über CBW/
  CSW: TEST UNIT READY (3Ah = kein Medium, 0204h abwarten), READ
  CAPACITY (nur 512-Byte-Sektoren), MODE SENSE(6) für Schreibschutz,
  READ(10)/WRITE(10) bis 16, seit 6.10 bis 64 Sektoren (Schreiben seit 17.12.2026 auch,
  `DRV_CNT_WMULTI`; vorher je Sektor ein Auftrag), SYNCHRONIZE CACHE bei FLUSH,
  START STOP (LoEj) bei EJECT. Ein- und Ausstecken: DRV_MEDIA prüft
  CSC/CCS des Anschlusses, steckt ein neues Gerät an und meldet den
  Wechsel (dmesg „USB-Anschluß n: Hersteller Produkt, Größe“);
  abgezogen -> „Laufwerk nicht bereit“. APM: DRV_RESUME setzt den
  Controller neu auf, alle Anschlüsse gelten als gewechselt. Hubs,
  Tastatur/Maus (bleiben bei der BIOS-Emulation – die endet allerdings,
  sobald UHCI.SYS den Controller übernimmt) und OHCI/EHCI fehlen.
  Auf dem Stick: FAT12/16/32 oder, mit `IFS=EXFAT.IFS`, exFAT (schreibend
  nur mit `EXFAT_RW=1`, `docs/EXFAT-BOOT.md`) – der
  Kernel bietet eine Partition, die kein FAT ist, bei jedem Medium-
  wechsel den Modulen an (`rem_locate` liefert 1, `mod_reprobe` in
  `revalidate`, `vol_present` prüft Modul-Laufwerke auf Wechsel);
  Schreiben auf Modul-Laufwerken einer Wechselplatte setzt kein
  „unsauber“ (wie bei FAT, Sticks werden selten ausgeworfen).
  In QEMU geprüft (`piix3-usb-uhci` + `usb-storage`, FAT32- und exFAT-
  Stick): DIR, COPY hin und zurück, XCOPY \DOS (259 Dateien), CHKDSK,
  `fsck.fat`/`fsck.exfat` sauber, Inhalte gleich; Ein-/Ausstecken an
  beiden Anschlüssen, Wechsel FAT32 <-> exFAT im laufenden Betrieb. In
  86Box geprüft (P3B-F, PIIX4-UHCI, „86Box USB Flash Drive“ 64 MB, IRQ
  10): FAT32- und exFAT-Stick, XCOPY der Schriften, 1,5 MB hin und
  zurück gleich, CHKDSK, fsck von außen sauber. Ein- und Ausstecken nur
  in QEMU geprüft.
  **Buchstaben bei Bedarf, EJECT, Abfragebetrieb** (17.12.2026, vom
  Nutzer gemeldet: Stick in 86Box „sehr langsam, am Anfang hängt es“ –
  danach nicht mehr nachzustellen; dazu Wunsch des Nutzers: Buchstaben
  für Sticks dynamisch wie Windows 9x/NT, EJECT ging nicht).
  `DRV_BS_HOTPLUG` (Bit 0 der INIT-bsize neben `DRV_BS_REMOVABLE`,
  `blk[].rem` = 2, `IS_HOT`): ein leerer Anschluss hat keinen
  Buchstaben. `hot_start` (blkmnt.c, am Ende des Starts) merkt die
  Grenze hinter den festen Laufwerken (Platten, CD) und hängt gesteckte
  Sticks ein; danach fragt `hot_scan` die Sticks ohne Buchstaben, wenn
  jemand einen freien Buchstaben anspricht (`vol_present`: CMD „F:“, DIR,
  Dateimanager, DOS-Box – der Treiber höchstens einmal je Sekunde über
  `rem_media`), und gibt den ersten freien dahinter (dmesg „F: USB-Stick
  eingehängt“). Abgezogen (revalidate sieht kein Medium) oder EJECT:
  `hot_drop` gibt den Buchstaben frei, solange dort nichts offen ist
  („USB-Stick abgemeldet“). DRV_EJECT in UHCI.SYS: SYNCHRONIZE CACHE,
  START STOP (LoEj), dann Anschluss aus (PE) und Zustand 3 „ausgeworfen“
  – der Stick bleibt weg, bis er abgezogen und neu gesteckt wird (86Box
  und viele Sticks kennen LoEj nicht; vorher hing der Kernel ihn nach
  EJECT sofort wieder ein). Abfragebetrieb (`/NOIRQ`, oder IRQ belegt):
  `run()` hielt einen fertigen TD, hinter den der Controller den QH noch
  nicht weitergestellt hatte, für ein kurzes Paket und brach den
  Steuerauftrag ab – der Stick galt als „anderes Gerät“. Jetzt zählt nur
  ein TD mit weniger Bytes als verlangt als kurz, sonst wird weiter
  gewartet. Geprüft in QEMU (Start mit/ohne Stick, /NOIRQ, EJECT,
  Abziehen und neu Stecken, zwei Sticks E:/F:, Kopien gleich) und 86Box
  (P3B-F 256 MB, AHA-2940U, Stick-Abbild wie ZIP-250 mit Partition 4:
  XCOPY \DOS zweimal auf den Stick, EJECT, fsck sauber, Inhalte gleich;
  /NOIRQ vorher dort „anderes Gerät“).

- **USB 6.7: geteilte Treiber, Hubs, Tastatur/Maus, OHCI, EHCI**
  (21.12.2026, Wunsch des Nutzers vom 18.12.2026): `UHCI.SYS` ist nur
  noch Host-Treiber; dazu `USBD.SYS` (USB-Kern mit Hubs), `OHCI.SYS`,
  `EHCI.SYS`, `USBSTOR.SYS` (der Stick-Teil von oben, Verhalten gleich)
  und `USBHID.SYS` (Tastatur über `DH_KBDEVENT`, Maus über
  `DH_MOUEVENT`). CONFIG.SYS braucht jetzt `DEVICE=USBD.SYS` vor dem
  Host-Treiber und `DEVICE=USBSTOR.SYS` dahinter. Alle auf Diskette 5.
  Aufbau, USB-DDI 1.0, Grenzen und Prüfung (QEMU UHCI/OHCI/EHCI, 86Box
  P3B-F mit PIIX4-UHCI und OPTi-OHCI-Karte): `docs/USB.md`.

- VirtIO Stufe 1 erledigt (20.11.2026; in QEMU geprüft, 86Box hat kein
  VirtIO): `drivers/virtio.h` (Legacy-Register im I/O-BAR 0, `vq_setup`
  per DH_DMABUF, `vq_desc`/`vq_put`/`vq_get`, `vio_begin`), `VIOBLK.SYS`
  (1AF4:1001, je Gerät Einheit + Sperrgruppe, Kette Kopf/Daten/Status,
  16 Sektoren je Lesen, seit 6.10 64 je Auftrag, F_RO -> WP, F_FLUSH) und `VIONET.SYS` (1AF4:1000,
  Schlange 0 Empfang/1 Senden, Kopf 10 Byte als eigener Deskriptor, F_MAC/
  F_STATUS). Geprüft: zweite VirtIO-Platte (XCOPY \DOS, CHKDSK, fsck,
  Inhalte gleich), Start von VirtIO mit zwei VirtIO-Platten (fsck beider
  sauber), virtio-net mit dem WGET-Testlauf aus 6.2 (DHCP, IPv6, 1 MB
  mehrfach byte-gleich, chunked, Fortsetzen, Weiterleitungen). VirtIO
  1.0 ohne Legacy, -scsi, -serial/Gastagent, -rng und -balloon erledigt,
  siehe unten.

- Fristüberschreitung bei VIOBLK und VIOSCSI (30.12.2026): der Auftrag gehört
  danach noch dem Gerät. Der Treiber setzt es deshalb zurück und richtet die
  Schlangen neu ein (`vio_restart`, `#define VIO_RESTART` vor `virtio.h`),
  bevor er wiederholt; nie einfach weitermachen, sonst zählt die späte Antwort
  für den nächsten Auftrag (`docs/VERSIONEN.md` „Teil 5“).
- VIOSCSI.SYS (11.12.2026, virtio-scsi, Gerät 1AF4:1004; in Proxmox die
  Vorgabe für neue VMs): `drivers/vioscsi.c` nach der Spezifikation 1.0,
  Abschnitt 5.6, Legacy-Schnittstelle über `virtio.h`. Je Controller die
  erste Anfrage-Schlange (2), ein Auftrag zur Zeit, Sperrgruppe =
  Controller („VirtIO SCSI single“: ein Controller je Platte, die Platten
  arbeiten gleichzeitig). Auftrag = Kopf (LUN-Format 1/Ziel/4000h|LUN,
  CDB 32 Byte) – Daten – Antwort (Status, Sense 96 Byte, beides in der
  Gerätekonfiguration gesetzt); Datenrichtung aus dem Befehl, lesbare
  Deskriptoren vor schreibbaren. Sense kommt mit der Antwort, REQUEST
  SENSE entfällt. Suche: Ziele 0–15, je Ziel REPORT LUNS (Proxmox hängt
  bei „VirtIO SCSI“ alle Platten als LUNs an Ziel 0, QEMU von Hand als
  Ziele), sonst LUN 0; antwortet ein Ziel mit BAD_TARGET, gibt es es
  nicht. SCSI-Teil wie NCR8XX: READ/WRITE(10) bis 64 Sektoren (6.10), CD 2048
  Byte, Wechselplatten mit DRV_MEDIA, EJECT, SYNCHRONIZE CACHE, DATA
  PROTECT -> schreibgeschützt. Auf Diskette 1 (SETUP braucht es vor dem
  Kopieren: `HW.LST`), `BASEDEV=` in CONFIG.SYS.
  In QEMU geprüft (86Box hat kein VirtIO): ein Controller mit Platte an
  Ziel 0 LUN 0, Platte an Ziel 0 LUN 1 und CD an Ziel 2 – DIR, TYPE,
  XCOPY \DOS auf beide Platten (auch gleichzeitig), CD wechseln im
  Betrieb (`change`), EJECT, „keine CD eingelegt“; Start von
  VirtIO-SCSI mit zweitem Controller (zwei Kopien gleichzeitig auf C:
  und D:); ganze Installation von Diskette auf eine leere VirtIO-SCSI-
  Platte (FDISK, Neustart, FORMAT, vier Disketten, Start von der
  Platte, `BASEDEV=VIOSCSI.SYS` freigeschaltet). Danach `fsck.fat -n`
  sauber, Kopien mit dem Original gleich.

- PVSCSI.SYS, MPTSCSI.SYS, MEGASAS.SYS (6.10, `MPTSCSI.SYS` auch 6.9, 31.12.2026, gewünscht: jeder
  SCSI-Controller, den QEMU, Proxmox oder VMware anbieten, soll ohne Zutun
  gehen). Kerne `drivers/chip/pvscsi.h`, `mpt.h`, `megasas.h`, gemeinsame
  Hülle `drivers/scsihull.h` (nur 6.x: warten, Sperre, IRQ, Suche), darüber
  wie immer `scsilib.h`.

  | Treiber | Controller | Name in der VM | PCI |
  |---|---|---|---|
  | `PVSCSI.SYS` | VMware Paravirtual SCSI | Proxmox „VMware PVSCSI“, VMware „Paravirtual“ | 15AD:07C0 |
  | `MPTSCSI.SYS` | LSI Logic Fusion-MPT (53C1020/1030, SAS1064/1068/1068E) | VMware „LSI Logic Parallel“ und „LSI Logic SAS“, QEMU `mptsas1068` | 1000:0030, 0050, 0054, 0056, 0058 |
  | `MEGASAS.SYS` | MegaRAID SAS (1078, 2108) | Proxmox „MegaRAID SAS 8708EM2“, QEMU `megasas`, `megasas-gen2` | 1000:0060, 0078, 0079, 007C |

  Die übrigen gab es schon: „LSI 53C895A“ und „53C810“ `NCR8XX.SYS`, VirtIO
  SCSI `VIOSCSI.SYS`, DC-390 `AM53C974.SYS`, „BusLogic“ `BUSLOGIC.SYS`.
  Je Treiber bis zu vier Controller (eine Zeile in CONFIG.SYS genügt), alle in
  einer Sperrgruppe: ein Auftrag zur Zeit; Ziele je nach Karte (PVSCSI
  0–63, das eigene ausgenommen), LUNs über REPORT LUNS, Platten,
  Wechselplatten, CD-ROMs samt CD-Audio; `/NOIRQ` = Abfragebetrieb. Der Sense
  kommt mit der Antwort. Nach einer Fristüberschreitung setzt die Hülle den
  Controller zurück und richtet ihn neu ein, bevor sie wiederholt. Platten
  über 2 TB: nutzbar sind die ersten 2 TB.
  QEMU-Eigenheiten: MegaRAID versteht FFFFFFFFh im Maskenregister als
  Rücksetzen; `mptsas1068` lässt höchstens LUN 1 zu.
  Herkunft: eigener Code, Register und Aufbau der Aufträge nachgelesen in
  Linux, SeaBIOS und QEMU.
  Geprüft in QEMU (86Box hat keinen dieser Controller): Lesen, Kopieren
  zwischen zwei Platten, CD, CHKDSK, danach Vergleich und `fsck.fat`, mit und
  ohne Interrupt, mit zwei Controllern an einem IRQ, mit Zielen und mit LUNs
  (`tests/durchsicht/scsi/vm.sh`); zweimal 14 s Stillstand der Platte mitten im
  Kopieren, Daten danach gleich (`scsi/vio.sh`); Setup von der CD am selben Controller auf
  eine leere Platte, Neustart und Start von der Platte; Platten mit 100 GB
  und 3 TB; `atdos-hd.img` am Controller (INT-13h-Rückfall, `SETUP /HW` trägt
  den Treiber ein). **Ungeprüft**: VMware selbst, echte Karten und der
  53C1030 („LSI Logic Parallel“), den QEMU nicht nachbildet.

- NVME.SYS (6.10, 31.12.2026, gewünscht als gemeinsamer Treiber mit der 7.x):
  SSDs am PCI-Bus und die NVMe-Platte der VMs (VMware 15AD:07F0, QEMU
  `-device nvme`), erkannt an der PCI-Klasse 01/08/02. Kern
  `drivers/chip/nvme.h` für alle Linien, Hülle `drivers/nvme.c`; Diskette 1.
  Bis zu vier Controller und acht Namensräume (jeder eine Platte), eine Zeile
  in CONFIG.SYS genügt. Je Controller 16 KB für die Warteschlangen, eine eigene
  Sperrgruppe, ein Auftrag zur Zeit mit bis zu 16 Blöcken, geteilter
  PCI-Interrupt (INTx, kein MSI). Kommt der Interrupt dreimal nicht an, geht es
  im Abfragebetrieb weiter, `/NOIRQ` erzwingt ihn. Antwortet der Controller
  nicht, wird er neu gestartet und der Auftrag wiederholt; bleibt er
  stumm, verliert er den Buszugriff, damit er nicht später in fremden
  Speicher schreibt. FLUSH nur, wenn er einen Schreibcache meldet; vor
  APM-Schlaf und Entladen wird er ordentlich angehalten.
  Grenzen: nur Sektoren mit 512 Byte (4 KB wird mit Meldung abgelehnt), über
  2 TB sind die ersten 2 TB nutzbar. Der Start läuft über INT 13h: das
  BIOS muss von NVMe starten können, UEFI kann die 6.x nicht.
  Die Setup-CD lädt ihn mit `DEVICE=` aus ihrer CONFIG.SYS, nicht vorab:
  `BASEDEV=/PCI:` prüft Kennungen, keine Klassen.
  Geräte-Manager und MSD nennen die Klasse „NVMe-Controller“ (vorher
  „Massenspeicher-Controller“).
  Herkunft: eigener Code nach der NVMe-Spezifikation und dem Treiber der 7.x.
  Geprüft in QEMU (86Box hat kein NVMe): zwei Controller, zwei Namensräume an
  einem, `/NOIRQ`, zwei Kopien gleichzeitig, danach Vergleich und `fsck.fat`
  (`tests/durchsicht/scsi/vm.sh`); ausbleibender Interrupt (Testbau); zweimal 40 s
  Stillstand der Platte beim Kopieren (`scsi/vio.sh`); Setup von der CD auf
  eine leere 4-GB-Platte und Start davon über SeaBIOS; `atdos-hd.img` ohne
  Treiberzeile (INT-13h-Rückfall); 100 GB, 3 TB, 4-KB-Sektoren; Entladen und
  neu laden. Der erste Stand (4ea13454) hielt in VMware beim Laden mit
  #GP an: die Auskunft (4 KB) ging in den Puffer von `DRV_INIT`, der nur 2 KB
  hat; QEMU prüft die Segmentgrenze nicht. Sie steht jetzt im Speicher des
  Treibers (`NV_INFO`). **Ungeprüft**: die Korrektur in VMware, echte SSDs,
  APM-Schlaf.

- VIOSER.SYS und Gastagent QEMUGA.EXE (11.12.2026, virtio-serial, Gerät
  1AF4:1003; in Proxmox „QEMU Guest Agent“ unter Optionen): Spezifikation
  1.0, Abschnitt 5.3, mit F_MULTIPORT. Steuerschlangen 2 (Empfang, acht
  Puffer zu 64 Byte) und 3 (Senden); beim Start DEVICE_READY, dann 30
  Takte Steuernachrichten abwarten (PORT_ADD -> PORT_READY, PORT_NAME,
  PORT_OPEN des Wirts, PORT_REMOVE) und die Ports mit Namen anzeigen
  (bis 8). Datenschlangen eines Ports (2n+2/2n+3, Port 0: 0/1) erst beim
  Öffnen: acht Empfangspuffer zu 256 Byte, ein Sendepuffer zu 1 KB.
  Alles im Abfragebetrieb (NO_INTERRUPT in allen Schlangen) – der Agent
  fragt alle 50 ms, der Treiber wartet nie länger als 20 Takte auf den
  Wirt. Kein Blockgerät (0 Einheiten), Programme erreichen ihn über die
  neue FAPI-Funktion DosDevIOCtl (71h, `kernel/apm.c` in KTEXT2: Treiber
  nach Namen, Anforderung `DRV_IOCTL` = 10 mit `struct drv_ioc`, Puffer
  als Selektor:Offset des Programms). VIOSER kennt `VSER_FIND` (Name ->
  Port), `OPEN`, `READ` (nie wartend), `WRITE` (bis 1 KB), `STATE`,
  `CLOSE`; Port in den oberen vier Bits von `fn`.
  `apps/task_qemuga.c` (QEMUGA.EXE, `RUN=` in CONFIG.SYS) liest JSON vom
  Port `org.qemu.guest_agent.0` (Klammern und Zeichenketten gezählt, FFh
  setzt den Leser zurück) und beantwortet `guest-sync(-delimited)`,
  `-ping`, `-info`, `-get-osinfo` (Version aus `VERSION`), `-get-host-name`,
  `-network-get-interfaces` (lo und eth0–3 aus NET_IFINFO: MAC, IPv4/IPv6
  mit Präfix, Paketzähler), `-fsfreeze-status/-freeze/-freeze-list/-thaw`
  (seit 6.10 schreibt `-freeze` den Cache auf die Platten; angehalten wird
  nichts) und
  `-shutdown` (Modus `reboot` -> Neustart, sonst Ausschalten über
  DosShutdown, wie vom Protokoll verlangt ohne Antwort); alles andere ->
  `CommandNotFound`. Beide auf Diskette 4 (`\DOS\SYSTEM`).
  In QEMU geprüft (86Box hat kein VirtIO; `-device virtio-serial-pci`,
  `virtserialport name=org.qemu.guest_agent.0` an einem Unix-Socket, Wirt
  als kleines Python-Programm wie Proxmox): alle Befehle mit gültigem
  JSON, Antworten über 1 KB in zwei Stücken, 10 Befehle hintereinander
  (Empfangspuffer kommen zurück), `guest-shutdown` mit `reboot` (danach
  antwortet der Agent wieder) und ohne (QEMU geht aus), danach
  `fsck.fat -n` sauber. Fehler beim Test: die Leseschleife nahm `io.len`
  als Grenze, das `send()` überschreibt – Antworten über 256 Byte ließen
  den Befehl doppelt ausführen.

- **Gastagent in der 6.10** (01.01.2027):
  - **Einrichten**: in Proxmox unter Optionen den „QEMU Guest Agent“
    einschalten und die VM einmal ganz aus- und wieder einschalten (erst dann
    steckt das Gerät). SETUP trägt `DEVICE=VIOSER.SYS` und `RUN=QEMUGA.EXE` dann
    selbst ein, auch beim Aktualisieren; wer eine Zeile `RUN=` mit REM
    abgeschaltet hat, behält das. Kam der Agent erst nach der Installation dazu:
    `SETUP /HW`, danach neu starten. Nur der Typ „VirtIO“, nicht „ISA“.
  - **Uhr** (`guest-set-time`): Proxmox schickt die Zeit nach Pause, Ruhezustand,
    Schnappschuss und Umzug, wenn beim Agenten `sync-time-on-resume` an ist (ab
    qemu-server 9.2.19, Vorgabe aus): `qm set <Nr> --agent
    enabled=1,sync-time-on-resume=1`. Nötig ist das selten: AT-DOS liest die Uhr
    der VM, und die läuft in QEMU auch während einer Pause weiter. Falsch geht
    sie eher um ganze Stunden, weil Proxmox sie für „Other“ in UTC laufen lässt
    – Abhilfe ist die Option „Use local time for RTC“ = Yes.
    Der Wirt nennt UTC. Welche Zeitzone gilt: `TZ`, sonst der Abstand der Uhr zu
    UTC, wenn er auf Viertelstunden genau ist, sonst (auch bei einer Uhr in
    UTC) die Vorgabe Mitteleuropa wie bei SNTP. Bis 2 s Abweichung bleibt die
    Uhr, wie sie ist. `guest-get-time` und `-get-timezone` rechnen ebenso.
  - **Laufwerke** (`guest-get-fsinfo`): Platten und CDs mit Dateisystem, Größe
    und Belegung; keine Disketten und keine Netzlaufwerke. Dazu
    `guest-get-vcpus` (einer) und `guest-get-users` (leer).
  - **Bewusst nicht**: `guest-exec`, `guest-file-*`, `guest-set-user-password`
    – der Wirt kann keine Programme starten und keine Dateien schreiben.
  - VirtIO bleibt auch hier ohne Kern in `drivers/chip/` (`docs/TREIBERKERN.md`).
  - Geprüft in QEMU mit `tests/gastagent/` (Nachrichten wie Proxmox): alle Befehle,
    IP-Adresse, Uhr in UTC, in Ortszeit, um Jahre verstellt und mit `TZ`, 15 s
    Pause, `-freeze` bei gerade geschriebener Datei, Herunterfahren mit
    sauberem Dateisystem, Gerät nur mit VirtIO 1.0, Setup-CD (neu,
    aktualisieren, abgeschaltet, ohne Gerät). In Proxmox selbst noch nicht.

- VIORNG.SYS (11.12.2026, virtio-rng, Gerät 1AF4:1005; in Proxmox
  „VirtIO RNG“ unter Hardware, Quelle /dev/urandom): Spezifikation 1.0,
  Abschnitt 5.4, eine Schlange mit einem schreibbaren Puffer zu 64 Byte,
  ohne Interrupt. Beim Start und bei `DRV_RESUME` füllt der Wirt ihn
  (bis 0,5 s gewartet – Proxmox kann die Rate begrenzen), der Treiber
  kopiert die Bytes in sein DS, löscht den Puffer und reicht sie mit dem
  neuen DevHlp `DH_ENTROPY` (35, `ent_feed` in kernel/apm.c, KTEXT2)
  an den Kernel: je Byte ein Doppelwort des Pools drehen, verknüpfen,
  addieren wie ENTMIX in start.asm. Bisher kam der Pool von FAPI_RANDOM
  nur aus den Zeitpunkten der Hardware-Interrupts – in einer frisch
  gestarteten VM ohne Tastatur (Proxmox, Dienst) dünn, gerade dort
  brauchen TLS und SSH (Schlüssel, Zufallszahlen) aber Zufall.
  In QEMU geprüft (`-device virtio-rng-pci`): Startmeldung „64 Byte in
  den Entropie-Pool“; der Ereigniszähler `ent_i` (im Monitor mit `xp`
  gelesen) springt bei `DEVLOAD VIORNG.SYS` um 64 mehr als bei einer
  gleich langen Gegenprobe; `DEVLOAD /U` und erneutes Laden gehen.

- VIOBAL.SYS (11.12.2026, virtio-balloon, Gerät 1AF4:1002; in Proxmox
  unter Speicher „Ballooning Device“, Vorgabe an): Spezifikation 1.0,
  Abschnitt 5.5. Schlange 0 aufblasen, 1 ablassen (je Meldung bis 256
  Seitennummern = 1 MB), 2 Statistik (F_STATS_VQ; frei, gesamt,
  verfügbar, Cache als u16 Kennung + u64 Byte), alle ohne Interrupt.
  Der Wirt setzt num_pages in der Gerätekonfiguration, der Treiber holt
  Seiten über den neuen DevHlp `DH_PAGES` (36, `drv_pages` in
  kernel/apm.c: `mem_alloc(1)`, also ab 1 MB und bei Mangel gibt der
  Platten-Cache ab; nie konventioneller Speicher) und meldet erst, dann
  trägt er „actual“ ein; beim Ablassen meldet er zuerst und gibt die
  Seiten danach zurück. Reserve: verfügbar (frei + Cache) bleibt über
  max(2 MB, RAM/16) + 1 MB, sonst bleibt „actual“ unter der Vorgabe,
  bis der Wirt eine neue setzt. Liste der Seiten in einem Kernelsegment
  (64 KB, höchstens 64 MB Balloon). Treiber haben keinen Takt: QEMUGA
  ruft jede Sekunde DosDevIOCtl `VBAL_POLL` (bis 8 MB je Aufruf),
  läuft dafür auch ohne Gastagent-Port. `DEVLOAD /U` lässt alles ab.
  MEM zählt die abgegebenen Seiten unter „System“.
  Fehler beim Test: (1) `apm.c` (KTEXT2) rief `mem_avail_kb` nah im
  ersten Segment – Panik am `retf` von `pg_lfb`; Thunk
  `kf_mem_avail_kb`. (2) Mit `mem_alloc_top` bzw. nur Seiten über
  16 MB blieb der Balloon bei 24 MB stehen: der Cache gibt beim
  Zurückfordern zuerst seine zuletzt geholten, tiefsten Seiten ab
  (auch konventionelle); `drv_pages` fordert jetzt weiter, bis eine
  Seite über 1 MB frei wird.
  In QEMU geprüft (`-m 64 -device virtio-balloon-pci`, Monitor
  `balloon`, `info balloon`, `qom-get … guest-stats`): 64 -> 40 -> 60
  -> 1 MB (bleibt bei 7 MB stehen, 4,3 MB verfügbar, konventionell
  frei), unter Druck CHKDSK und XCOPY von 265 Dateien, zurück auf 64,
  Statistik beim Wirt (frei/gesamt/verfügbar/Cache stimmen mit MEM),
  `DEVLOAD /U` bei 32 MB gibt alles zurück; danach `fsck.fat -n`
  sauber.

- VirtIO 1.0 ohne Legacy (11.12.2026; in QEMU geprüft, 86Box hat kein
  VirtIO): q35 mit PCIe-Ports oder `disable-legacy=on` gibt Geräte
  1AF4:1041 (Netz), 1042 (Platte), 1043 (Konsole), 1044 (Zufall), 1045
  (Ballon), 1048 (SCSI) ohne I/O-BAR. `drivers/virtio.h` sucht dann die
  PCI-Capabilities (Kennung 09h, Spezifikation 1.0 Abschnitt 4.1.4):
  gemeinsame Konfiguration, Anstoß (mit Multiplikator), ISR und
  Gerätekonfiguration; alle vier müssen in einem Speicher-BAR unter 4 GB
  liegen (SeaBIOS legt die 64-Bit-BARs dorthin), Spanne bis 64 KB.
  `vio_modern` schaltet Speicher + Busmaster ein und blendet die Spanne
  per `DH_PHYSMAP` ein; der Treiber bekommt statt eines Ports eine Nummer
  1..8 (`VIO_MOD`). Alle Zugriffe gehen über `vio_status`, `vio_isr`,
  `vio_c8`/`c16`/`c32`/`vio_w32` und `vq_kick`, die beide Wege kennen.
  `vio_begin` handelt VIRTIO_F_VERSION_1 (Bit 32) und FEATURES_OK aus;
  `vq_setup` setzt Größe (höchstens VQ_MAX), MSI-X aus (FFFFh, INTx),
  die drei Ringadressen einzeln und `queue_enable`. Die Ringe bleiben im
  Legacy-Aufbau (am Stück, 4 KB ausgerichtet). virtio-net hat bei 1.0
  einen Kopf von 12 Byte (num_buffers). Meldung „(PCI 00:03, VirtIO
  1.0)“ statt „an C040h“.

  Dabei aufgefallen, gilt auch für Legacy (Proxmox legt alle VirtIO-
  Geräte auf wenige IRQs, pegelgesteuert):
  - **Geteilte IRQs** im Kernel: `irq_hoff/hcs/hds` haben drei Plätze je
    IRQ (Index Platz * 16 + IRQ, im BSS), `irq_common` (start.asm) ruft
    alle; jede Routine prüft ihr Gerät (VirtIO: ISR lesen quittiert).
    `DH_SETIRQ` mit `IRQ_SHARE` (100h) in BX teilt, nur wenn alle
    Beteiligten teilen wollen; die Tabelle pflegen `irq_set`/`irq_unset`
    in apm.c (KTEXT2), das erste Segment schaltet nur die PIC-Maske.
    Vorher blieb VIOSCSI neben VIOBLK auf IRQ 11 im Abfragebetrieb, sein
    Gerät meldete trotzdem – Interruptsturm beim Start. VIOBLK, VIOSCSI
    und VIONET melden sich teilbar an; VIOSER und VIOBAL (Ringe ohne
    Interrupt) melden eine Routine an, die nur das ISR quittiert
    (Konfigurationsänderung: neues Ballonziel, Port dazu). Andere PCI-
    Treiber (RTL8139, AHCI ...) teilen noch nicht; E1000 seit 6.7.
  - `vq_setup` legt jede Schlange mit VRING_AVAIL_F_NO_INTERRUPT an,
    `vq_irq` schaltet die Meldungen erst ein, wenn die Routine
    eingetragen ist – sonst meldet das Gerät während der Probe auf einer
    Leitung, die ein anderer Treiber schon freigegeben hat.
  - `NKSEG` 28 -> 40: jede Warteschlange ist ein DH_DMABUF-Segment, jedes
    1.0-Gerät ein DH_PHYSMAP; alle sechs Treiber brachen vorher beim
    Start mit „Kein Speicher für die Dateitabelle (FILES=)“ ab. Die
    festen Selektoren dahinter rücken um 60h (KCODE2 288h, VWIN 290h,
    KCODE3 298h, KCODE4 2C0h, KCODEI 2C8h, KIDATA 2D0h, KSTKPT 2D8h,
    KCODE5 2E8h; kern.h, start.asm, build.sh).
  - MMIO-Fenster (paging.c `WIN_MMIO`) 16 -> 32 Seiten; ein 1.0-Gerät
    braucht vier. Das VESA-Bild darf dafür 864 statt 880 Seiten haben.
  - Diskette 1 war damit voll: `CACERT.PEM` wird beim Bauen ohne Namen
    und Fingerabdrücke kopiert (TLS liest nur die BEGIN/END-Blöcke, −22 KB).

  Geprüft in QEMU (i440fx, -m 64), alle sechs Geräte mit
  `disable-legacy=on`: VIOBLK und VIOSCSI auf IRQ 11 mit VIORNG und
  VIOBAL, VIONET und VIOSER auf IRQ 10; XCOPY \DOS (265 Dateien) auf
  beide Platten, DHCP/IPv6 über VIONET, QEMUGA (sync, ping, Rechnername,
  osinfo), Ballon 64 -> 40 -> 64 MB, Herunterfahren über den Agenten,
  `fsck.fat -n` aller drei Platten sauber. Gegenprobe Legacy mit
  denselben Geräten (gleiche IRQs): Meldungen mit Ports, XCOPY auf beide
  Platten, PING, QEMUGA, Ballon 64 -> 48 -> 64, Herunterfahren, fsck
  sauber. Der geänderte Interruptverteiler in 86Box (n386, 386DX/40 4 MB,
  AHA-1542C an IRQ 11): zwei XCOPY \DOS hintereinander (530 Dateien),
  `fsck.fat -n` sauber.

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

- Grafik-DDI (17.12.2026): `MGA.SYS`, `W32.SYS` und `CIRRUS.SYS`
  beantworten denselben Auftragssatz (`DDI_*` in `include/fapi_abi.h`,
  früher `MGA_*`, Nummern gleich) und sind für Programme unter dem
  Namen `DISPLAY$` erreichbar (Kernel: der mit `DH_GFXREG` angemeldete
  Treiber). `DDI_INFO` liefert zusätzlich Version, Fähigkeiten
  (`DDIC_*`), Farbtiefen und Namen (`drivers/gfxddi.h`), seit 22.12.2026
  `DDI_ROWS` (Zeilen verdoppeln für vergrößerte Filme). GUI.LOG zeigt
  „DDI: <Treiber>“ und „2D-Einheit (DDI), Bit (hex) <Fähigkeiten>“.
  Geprüft in 86Box: asus386 GD5434 (0007), arb1374 W32i (0007), P3B-F
  Millennium II AGP (000F), je 800×600×256 mit Zeiger in Hardware;
  QEMU (cirrus, linearer Bildspeicher) zeichnet wie ohne Treiber.
  Seit 23.12.2026 auch `S3VIRGE.SYS` (0307), dazu `DDI_SYNC`.
  Regeln für neue Treiber: `docs/DDI.md`.
- Matrox `MGA.SYS` (6.6, 11.12.2026, Wunsch des Nutzers – er nutzt eine
  Millennium II): 2D-Einheit der Millennium (2064W, 102B:0519), Mystique
  (1064SG/1164SG, 051A) und Millennium II (2164W, 051B PCI, 051F AGP)
  für die GUI. Den Modus stellt weiter das VESA-BIOS der Karte ein, der
  Treiber nimmt der GUI nur zwei Dinge ab: Rechtecke füllen (Trapez-
  Füllung, einfarbig) und Bereiche auf dem Bildschirm kopieren (BITBLT,
  Richtung je nach Überlappung wie im XFree86-Treiber `mga`, MIT) – in
  256 Farben, High Color (5-5-5 und 5-6-5) und True Color.
  Register nach den Matrox-Unterlagen und XFree86 nachgelesen, Aufteilung
  der BARs in der Nachbildung von 86Box (`vid_mga.c`, nur gelesen):
  Millennium und Mystique bis Rev. 2 BAR 0 = Register, ab Mystique 220
  und Millennium II BAR 1. Der Treiber blendet die 16 KB Register mit
  `DH_PHYSMAP` ein und prüft beim Start lesend (STATUS nicht FFFFFFFFh).
  - Schnittstelle: DosDevIOCtl an `MGA.SYS` (`MGA_INFO`, `MGA_SETUP`
    Breite/Höhe/Byte je Zeile/Bit, `MGA_FILL`, `MGA_COPY`, Strukturen in
    `fapi_abi.h`). Jede Operation stellt MACCESS, PITCH, YDSTORG,
    Clipping und Ebenenmaske neu ein (nach einem Sitzungswechsel hat das
    BIOS oder Windows in der Box alles umgestellt) und wartet, bis die
    Einheit fertig ist (STATUS Bit 16; nach 20 Takten gilt die Karte als
    hängend, der Treiber lehnt dann alles ab). Die Pitch muss ein
    Vielfaches von 32 Punkten sein, sonst lehnt `MGA_SETUP` ab und die
    GUI arbeitet wie ohne Treiber.
    Seit 24.12.2026 (6.7) nimmt er außerdem `DDI_LIST` (Grafik-DDI 1.3):
    Flächen, XOR, Text und Bitmaps am Stück, Bildpunkte über das
    ILOAD-Fenster bei 0–1BFFh (OPMODE Bit 2); die GUI hält dann kein
    Schattenbild mehr nach (`docs/GUI-NATIV.md` „Die Karte zeichnet
    selbst“, dort auch die Zeiten).
    Seit 23.12.2026 (6.7) wartet er am Ende nur noch, wenn der Aufrufer
    `DDI_SYNC` nicht benutzt: mit der GUI arbeitet die Karte neben der
    CPU, vor jedem Auftrag müssen nur 16 Plätze der Warteschlange frei
    sein. Vor Sitzungswechsel, Schlaf, Entladen und dem Laden der
    Zeigerform wartet er. 86Box P3B-F, Millennium II, ms je Vorgang
    vorher/nachher:

    | Vorgang | 640×480×256 | 1024×768×16 | 1024×768×32 |
    |---|---|---|---|
    | Rollen | 3,6 / 2,7 | 5,6 / 5,1 | 5,7 / 5,1 |
    | Verschieben | 1,7 / 1,0 | 2,0 / 1,2 | 3,0 / 2,4 |
    | Füllen | 1,7 / 1,3 | 3,0 / 2,6 | 9,8 / 9,3 |
    | Fenster mit Text | 16,3 / 14,3 | 32,3 / 30,6 | 60,8 / 60,6 |
    | Fenster mit Steuerelementen | 21,8 / 18,9 | 28,1 / 24,6 | 57,0 / 51,8 |

    Bild mit und ohne Treiber punktgleich: Millennium II 800×600×256
    und 1024×768×32, Mystique 800×600×16, Millennium mit Film (AVI) in
    1024×768×16; Wechsel zur Textsitzung und zurück mit Mystique und
    Millennium II gleich.
  - Neuer DevHlp `DH_GFXFG` (37): 1, wenn die Sitzung des aufrufenden
    Tasks vorn ist und die Karte ihr Grafikbild hält. Ohne die Prüfung
    zeichnete die GUI im Hintergrund (Uhr) in das Bild einer anderen
    Sitzung im selben Matrox-Modus (Windows 3.1 mit VBESVGA in der Box,
    VDEMO). Sitzungswechsel laufen nur im Kernel, nie im Interrupt –
    zwischen Prüfung und Ende der Anforderung wechselt nichts. Dazu prüft
    der Treiber CRTCEXT3 Bit 7 (MGA-Modus des BIOS).
  - Die GUI-Seite (Schattenbild bleibt maßgeblich, Liste geänderter
    Rechtecke) steht in `docs/GUI-NATIV.md` „2D-Einheit“.
  - Mauszeiger in Hardware (11.12.2026, zweiter Schritt): `MGA_CURSOR`
    (Bild 32×32, AND/XOR-Masken wie Windows, Brennpunkt) und
    `MGA_CURPOS` (x = -32768: aus). Millennium und Millennium II zeichnen
    ihn im TVP3026 (XGA-Art, Bild über 3C0Bh, Lage 3C0Ch–3C0Fh mit
    +64), die Mystique im eigenen DAC: Bild im Bildspeicher (letztes KB,
    `XCURADDR`, je Zeile 8 Byte XOR, 8 Byte AND), Lage `CURPOS`. Der
    Treiber blendet dafür die letzte Seite des Bildspeichers ein (aus
    BAR des Bildspeichers und `mem_kb` von `MGA_SETUP`) und nutzt sie nur,
    wenn das Bild der GUI davor endet.
  - Haken beim Sitzungswechsel: neuer DevHlp `DH_GFXREG` (38) meldet
    einen Grafiktreiber an; der Kernel schickt ihm `DRV_GFX` (11) aus
    `gfx_in`/`gfx_out` (kernel/vgagfx.c über `gfx_note` in apm.c):
    unit 1 = Sitzung count−1 ist im VESA-Modus `lba` vorn (blocks[0] =
    Breite | Höhe << 16, blocks[1] = Byte je Zeile | Bit << 16), unit 0
    = das Bild geht weg. `MGA.SYS` schaltet den Zeiger danach ein bzw.
    aus – nur für die Sitzung, die `MGA_SETUP` gerufen hat (`DH_GFXFG`
    liefert dafür jetzt Sitzung + 1, mit BX = 1 auch, wenn die GUI beim
    Einrichten hinten liegt – START CMD vor GUI). Sonst bliebe der Zeiger über der
    Textsitzung oder einer Box stehen.
  - Grafikspeicher (vom Nutzer gemeldet, Millennium II mit 16 MB, Video
    11.12.2026): das BIOS meldet in 4F00h nur 2048 KB, bis zum ersten Mal
    ein VESA-Modus eingeschaltet war; die Modusliste ist bis dahin auf
    2 MB gekürzt (kein 1024×768×32). Die Systemsteuerung zeigte daher
    erst nach einem Wechsel auf 256 Farben 16384 KB. Jetzt schaltet der
    Kernel vor der ersten VESA-Abfrage einmal kurz den ersten
    256-Farben-Modus mit linearem Bild ein und wieder auf Text
    (`vbe_size` in kernel/vesa.c) – nur bei OEM-Text „Matrox“, nur wenn
    vorn Text steht, nur bei höchstens 2 MB; DMESG sagt, ob es wirkte.
    Die GUI wählt zusätzlich neu, wenn nach dem Einschalten mehr
    Speicher gemeldet wird als bei der Wahl (`vmem0` in gui/gdi.c). In
    86Box (Build vom 01.12.2026) meldet das BIOS auch danach 2 MB –
    nachgestellt nur der Ablauf: Probe läuft, Textsitzung danach heil,
    GUI startet wie vorher, QEMU unberührt; die Wirkung zeigt erst die
    Karte des Nutzers.
    Nachtrag 17.12.2026 (vom Nutzer gemeldet: Systemsteuerung lehnt
    1024×768 True Color ab, auch ohne MGA.SYS; in 86Box 7.0 P3B-F mit
    Millennium II AGP 16 MB nachgestellt): das BIOS meldet in **jedem**
    VESA-Modus 16 MB und alle Modi (auch 0118h, 0119h, 011Ah, 011Dh,
    011Eh), im Textmodus aber immer wieder nur 2 MB – und 4F01h/4F02h
    kennen 0118h dann nicht. Die GUI geht beim Wechsel über Text, der
    Kernel schaltet jeden Grafikmodus aus Text ein, also scheiterte es.
    Jetzt merkt sich `vbe_size` im Probemodus Liste, Speicher und die
    ModeInfo-Blöcke (64 Byte je Modus in einem `kseg_alloc`-Segment,
    `vb_mx`); `vbe_info` und `vbe_mi` liefern danach diese, und
    `vesa_bios` schaltet vor jedem VESA-Modus erst den Probemodus ein
    (dann nimmt das BIOS auch 0118h). In 86Box geprüft: VESA zeigt im
    Text alle Modi, die Systemsteuerung schaltet auf True Color 32 Bit
    um, Sitzungswechsel Text ↔ GUI in 32 Bit; QEMU unverändert. Andere
    Karten berührt das nicht (nur OEM „Matrox“ mit höchstens 2 MB im
    Text).
    Nachtrag 30.12.2026 (vom Nutzer gemeldet: „Anzeige“ in der
    Systemsteuerung zeigt etwa 3 s lang ein schwarzes Bild): `vesa_fapi`
    ging für jeden Modus die ganze Liste von vorn durch, also Hunderte
    Aufrufe von 4F00h/4F01h, und das BIOS der Matrox zeigt dabei nichts.
    Jetzt geht `vc_fill` die Liste einmal durch und merkt sie sich (in der
    Seite der ModeInfo-Blöcke, ab `VC_OFF`); neu geholt wird sie nur, wenn
    ein Treiber Zusatzmodi oder linearen Bildspeicher meldet oder die
    Matrox erst danach vermessen wird. Die GUI fragt schon beim Start
    einmal, solange vorn Text steht, auch bei 16 Farben. 86Box P3B-F,
    Millennium II AGP: vorher 1,6 s schwarz, jetzt gar nicht (256 und 16
    Farben, mit und ohne MGA.SYS, Umschalten auf 1280×1024 High Color,
    1152×864 weiter in der Liste); Trio3D/2X und ViRGE GX waren nie
    schwarz. QEMU: „Anzeige“ nach 0,04 statt 2,1 s offen.
  - Großes Bild (Stufe 2, 11.12.2026): der Kernel blendet jetzt bis
    16 MB linearen Bildspeicher ein statt 3,375 MB. Bis 864 Seiten
    bleibt es bei den Plätzen der Fenster-Seitentabelle (PDE 1023);
    darüber legt `pg_lfb_tab` (kernel/paging.c) beim ersten großen
    Modus bis zu vier eigene Seitentabellen in den Verzeichniseinträgen
    1019–1022 an (linear FEC00000h, 4 KB je 4 MB Bild) und trägt sie in
    den Kernel (mit U) und in alle laufenden Boxen (ohne U) ein; neue
    Boxen übernehmen sie wie alle Einträge ab 512. Dafür endet der
    Kernel-Alias 16 MB früher (`MEM_LOW_PG` 7EC00h = 2 GB − 20 MB;
    Speicher darüber über Fenster wie bisher). `vesa_fapi` meldet Modi
    bis 4096 Seiten und lehnt VESA_SET ab, wenn die Tabellen nicht
    angelegt werden können. Gilt für jede Karte mit linearem Bild, nicht
    nur Matrox. Geprüft: QEMU (Bochs-VGA, 16 MB) GUI 1600×1200×32 und
    1920×1200×32, DOS-Box vor der GUI angelegt und Alt+Esc Box <-> GUI
    in 1600×1200; 86Box P3B-F mit S3 Trio3D/2X (BIOS meldet 4 MB)
    1152×864×32 (3,98 MB) und 1600×1200×16 (3,84 MB), Box <-> GUI.
    Die Millennium II meldet in 86Box nur 2 MB (siehe oben), dort lässt
    sich das große Bild nicht nachstellen.
  - SETUP schaltet `DEVICE=MGA.SYS` bei erkannter Karte (PCI-Kennung)
    selbst ein (Entscheidung des Nutzers, 22.12.2026; vorher nur als REM),
    ebenso `SETUP /HW` und Aktualisieren; ohne `/R` bleibt die Rate des
    BIOS. Geprüft in 86Box P3B-F: Setup von CD mit Millennium II AGP (6.6)
    und Millennium PCI (main), Start von Platte, Treiber geladen, GUI
    800×600 mit 256 Farben über die 2D-Einheit und Zeiger in Hardware.
  - Bildwiederholrate (Stufe 2, 11.12.2026): `DEVICE=MGA.SYS /R:nn`
    (50–160 Hz). Das BIOS schaltet jeden VESA-Modus mit seiner Rate ein
    (bei der Millennium II 60 Hz). Nach jedem Einschalten (`DRV_GFX`,
    also auch nach jedem Sitzungswechsel, bei dem das BIOS den Modus neu
    setzt) liest der Treiber die Länge von Zeile und Bild aus den CRTC-
    Registern (Gesamtzeile = CRTC 0 + CRTCEXT1 Bit 0, + 5, mal 8 Punkte;
    Gesamtbild = CRTC 6/7 + CRTCEXT2 Bit 0–1, + 2) und den Pixeltakt
    aus der PLL, rechnet den Takt für die gewünschte Rate und setzt die
    PLL neu – nur im MGA-Modus und wenn der Takt aus der PLL kommt (MISC
    Bit 2–3 = 3). TVP3026 (Millennium, Millennium II): Pixel-PLL über
    das Adressregister 2Ch/Daten 2Dh, Fvco = 8 · 14,318 MHz · (65 − M) /
    (65 − N) im Bereich 110–220 MHz, Fpix = Fvco / 2^P; die Loop-PLL
    behält N:M des BIOS (hängt an Farbtiefe und Speicherbreite), P und Q
    (Register 39h) folgen dem neuen Takt. Mystique: Satz C (4Ch–4Fh),
    Fvco = 14,318 MHz · (N + 1) / (M + 1), N 100–127, ab 50 MHz, Fpix =
    Fvco / (P + 1), Filter S nach Fvco, Takt währenddessen aus (XPIXCLK-
    CTRL Bit 2). Obergrenze 175 MHz (Millennium), 220 MHz (Millennium II,
    Mystique 220), 170 MHz (Mystique); darüber gilt die höchste mögliche
    Rate. Formeln nach dem XFree86-Treiber mga (MIT, `mga_dac3026.c`,
    `mga_dacG.c`), eigene Umsetzung in Ganzzahlen (32-Bit-Multiplikation
    und -Division als Inline-Befehle, keine Watcom-Hilfsroutinen). Beim
    ersten Mal je Modus misst der Treiber die Rate eine Sekunde lang an
    der Bildaustastung (INSTS1 Bit 3, 100 Systemtakte) und schreibt eine
    Zeile ins DMESG, z. B. „MGA.SYS: 1024x768x16, Pixeltakt 65,1 ->
    81,1 MHz, 60 -> 75 Hz, gemessen 75 Hz“. Der Monitor muss die höhere
    Zeilenfrequenz können – die Rate wählt der Nutzer. Geprüft in 86Box
    P3B-F (die Nachbildung rechnet die Bildzeiten aus denselben PLL-
    Registern): Millennium II PCI 1024×768×16 mit /R:75 (gemessen 75 Hz,
    Bild heil), nach Alt+Esc CMD <-> GUI wieder 75 Hz; Millennium II AGP
    800×600×32 /R:85 (86 Hz); Mystique 1024×768×16 /R:85 (85 Hz) und
    800×600×32 /R:72 (72 Hz).
  - Eigener Modus 1152×864 (Stufe 2, 12.12.2026, Wunsch des Nutzers):
    das VESA-BIOS der Karten kennt ihn nicht (Millennium II in 86Box:
    640×400 bis 1600×1200, kein 1152×864). Neuer DevHlp `DH_GFXMODE`
    (41): der Grafiktreiber meldet bis zu vier eigene Modi an (`struct
    gfx_xmode` in include/drv.h: Grundmodus des BIOS, Breite, Höhe,
    Byte je Zeile, Bit). Der Kernel (kernel/vesa.c) zeigt sie Programmen
    als Modus 3E00h + i hinter denen des BIOS (VESA, CONTROL, Wahl der
    GUI aus SYSTEM.INI), wenn der Grundmodus da ist, die Farbtiefe passt
    und das Bild in den Speicher passt; beim Einschalten (auch nach jedem
    Sitzungswechsel) setzt `vesa_bios` den Grundmodus, `DRV_GFX` meldet
    die Nummer 3E00h + i. `MGA.SYS` meldet 1152×864 in 8, 15, 16 und
    32 Bit mit 1024×768 derselben Farbtiefe (105h, 116h, 117h, 118h) als
    Grundmodus: MGA-Modus, Farbtiefe, Speicher- und DAC-Einstellung
    bleiben vom BIOS, der Treiber stellt die CRTC-Register samt CRTCEXT0–2
    (Zeiten in Zeichen zu 8 Punkten, Zeilenlänge in 16 Byte, wie im
    XFree86-Treiber mga, MIT, eigene Umsetzung) auf VESA DMT 1152×864
    75 Hz (1600 × 900 Punkte je Bild, 108 MHz, Sync positiv: TVP3026
    Register 1Dh bzw. MISC der Mystique) und den Pixeltakt über die PLL.
    Steht der Grundmodus nicht mit 1024 Punkten Breite im CRTC, bleibt
    alles beim BIOS. `/R:nn` wirkt danach wie bei den anderen Modi.
    32 Bit braucht 4 MB Bildspeicher. vesa.c liegt dafür jetzt in KTEXT4
    (KTEXT2 war voll; `rm_int10` bleibt in KTEXT2). Geprüft in 86Box
    P3B-F (Karten mit 2 MB): Millennium II PCI 1152×864×16 und ×8,
    gemessen 75 Hz, Bild heil, Alt+Esc GUI -> CMD -> GUI wieder
    1152×864; Millennium II AGP und Mystique 1152×864×16 (75 bzw. 74 Hz
    gemessen). QEMU (Bochs-VGA, ohne MGA.SYS): VESA-Liste unverändert.
    Auf echter Hardware noch nicht – der Monitor muss 67,5 kHz Zeilen-
    frequenz können.
  - Geprüft in 86Box P3B-F (Mauszeiger, Fenster verschieben per Tastatur,
    Uhr öffnen/schließen): Millennium II 1024×768 mit 256 Farben und High
    Color, 800×600 True Color; Mystique 1024×768 High Color (86Box zeigt
    dort Weiß als 248/252/248 – auch ohne Treiber, Nachbildung);
    Sitzungswechsel CMD <-> GUI mit Einheit; `VDEMO 1024 16` vorn in
    einer zweiten Sitzung, 17 s lang, während die Uhr der GUI hinten
    tickt – im VDEMO-Bild nichts von der GUI; Millennium II ohne
    `MGA.SYS` unverändert. Prüfbauten (`-DMGA_TEST`) wie in
    `docs/GUI-NATIV.md` „2D-Einheit“. QEMU (Bochs-VGA) mit
    `DEVICE=MGA.SYS`: Treiber findet keine Karte, GUI 800×600 High Color
    wie bisher. Mauszeiger in Hardware (86Box P3B-F, Millennium II und
    Mystique, 1024×768×16 und 800×600×32): Pfeil richtig gezeichnet,
    GUI.LOG „Mauszeiger in Hardware“; Alt+Esc GUI -> CMD -> GUI -> CMD:
    in der Textsitzung kein Zeiger, in der GUI wieder da. Bewegen ließ
    sich der Zeiger in 86Box unter Xvfb nicht (keine Maus angeschlossen)
    – das prüft der Nutzer an seiner Millennium II. Millennium II AGP
    (051F, die Karte des Nutzers; hinter der AGP-Brücke, die PCI-Suche
    folgt den Brücken): 1024×768×16 mit 2D-Einheit und Zeiger in
    Hardware, Alt+Esc GUI <-> CMD wie bei der PCI-Karte; Speicherprobe
    läuft (das BIOS in 86Box meldet auch hier 2 MB). Auf echter Hardware
    noch nicht.

- Tseng `W32.SYS` (6.6, 15.12.2026, Wunsch des Nutzers – er nutzt eine
  ET4000/W32): Beschleuniger (ACL) der ET4000/W32, W32i und W32p und das
  Sprite als Mauszeiger für die GUI, mit denselben Aufträgen wie
  `MGA.SYS` (`MGA_SETUP`, `MGA_FILL`, `MGA_COPY`, `MGA_CURSOR`,
  `MGA_CURPOS`; `MGA_INFO` liefert 3200h und die Ausgabe des Chips).
  Den Modus stellt weiter das VESA-BIOS ein (Fenster bei A0000h). Register
  nach der Nachbildung von 86Box (`vid_et4000w32.c`, nur gelesen) und
  VGADOC, eigene Umsetzung:
  - Erkennung erst lesend: „Tseng“ im Video-BIOS (erste 4 KB, eingeblendet
    mit `DH_PHYSMAP`), dann Tseng-Schlüssel und IMA-Indexport 217Ah: der
    geschriebene Index ECh muss sich zurücklesen lassen (nur die W32-Reihe
    hat ihn, alter Index zurück), 217Bh Bit 4–7 = Ausgabe (0 W32, 1/3/B
    W32i, 2/5/6/7 W32p).
  - Jede Operation: CRTC 36h Bit 3 setzen und GDC 6 auf 64 KB bei A0000h,
    dann liegt die MMU bei B8000h – Fenster 0 (8 KB, Basis im Register
    00h) und die ACL-Register in den letzten 256 Byte (BFF00h). Der
    Treiber blendet nur die zwei Seiten B8000h und BF000h ein. Alle
    Register werden neu geschrieben, Start mit 31h = 09h, Warten auf
    36h Bit 1/2, danach CRTC 36h und GDC 6 wie vorher – die GUI schreibt
    weiter selbst über A0000h. Linearer Modus (CRTC 36h Bit 4) oder
    Textmodus: Auftrag abgelehnt, die GUI zeichnet selbst.
  - Füllen: ROP F0h mit 4-Byte-Muster der Farbe (Umlauf 02h: 4 Byte,
    eine Zeile) in den letzten 4 KB des Bildspeichers, geschrieben über
    Fenster 0; Kopieren: ROP CCh, Richtung (8Fh Bit 0/1) je nach
    Überlappung wie bei `MGA.SYS`. 256 Farben, High und True Color.
  - Mauszeiger: 64×64-Sprite mit 2 Bit je Punkt im letzten KB des
    Bildspeichers (00 schwarz, 01 weiß, 10 durchsichtig, 11 umkehren =
    UND << 1 | XOR), Lage über IMA E0h–E6h (Versatz statt negativer
    Stelle), an/aus F7h Bit 7, beim Sitzungswechsel (`DRV_GFX`) aus bzw.
    wieder an. Nur in 256 Farben und nicht auf der ersten W32 (Rev. 0:
    in 86Box anderes Feld bei großem Versatz, in High Color doppelt
    breit) – dort zeichnet die GUI selbst.
  - Code bleibt 286-tauglich (keine 32-Bit-Befehle, Doppelwörter als zwei
    Worte) für den Rückport nach `5.x`; dort fehlt `DH_PHYSMAP`.
  - Auf Diskette 5 (`HDSYS5`, Diskette 4 ist voll); CONFIG.SYS-Block nur
    eine Zeile, Diskette 1 hatte noch 38 Byte bis zum nächsten Cluster
    (mit CIRRUS.SYS gekürzt, siehe dort).
  - Geprüft in 86Box (asus386, 386DX/40, ET4000/W32i ISA, Rev. 3):
    DMESG „Tseng ET4000/W32i (Rev. 3)“, GUI.LOG „2D-Einheit (W32.SYS)“
    in 256 Farben (800×600) und High Color (640×480), in 256 Farben dazu
    „Mauszeiger in Hardware“ (Pfeil als Sprite richtig). Prüfbau mit
    umgekehrter Füllfarbe (`-DW32_TEST`): die gefüllten Flächen kommen
    von der Einheit und bleiben stehen, beim Verschieben des Programm-
    managers per Tastatur (Alt+Leertaste, Verschieben) kopiert die
    Einheit den Inhalt richtig. Mit dem echten Treiber gegen einen Lauf
    ohne `W32.SYS` (Start, nach dem Verschieben, Alt+Esc und zurück)
    pixelgleich, in 256 Farben und High Color. Sitzungswechsel CMD <->
    GUI: Bild der GUI wieder richtig, Sprite in der GUI an, in der
    Textsitzung aus. W32 (Rev. 0) nicht geprüft; auf echter Hardware
    noch nicht.
  - `DDI_LIST` (6.7, 24.12.2026): Text und einfarbige Bitmaps als Auswahl
    zwischen zwei 4-Byte-Mustern (9Ch = 2, je Byte des Bildspeichers ein
    Bit), farbige Bitmaps als Quelle (9Ch = 1); die Daten gehen durch
    Fenster 0, solange 13h Bit 0 steht. W32 und W32i startet das erste
    Byte, die W32p Register 31h (dort dazu A4h/A8h). Die GUI hält dann
    kein Schattenbild mehr nach (`docs/GUI-NATIV.md` „Die Karte zeichnet
    selbst“). 86Box: W32i ISA (asus386, 386DX/40) und W32p PCI (P3B-F),
    Zufallsszenen in 256 Farben und High Color ohne einen abweichenden
    Punkt, dazu Word/Excel/Access, DOS-Box und Win16-Testreihe auf der
    W32p. True Color nicht geprüft: das BIOS der Karte in 86Box bietet
    keinen solchen Modus an.
  - 6.9 (29.12.2026): zeichnet im Programm der Oberfläche über `W32.GDR`,
    Kern `drivers/chip/w32.h`, `docs/DDI.md` „Die übrigen Karten“. 86Box
    punktgleich mit 6.8: ET4000/W32 und W32i ISA (asus386, 386DX/40),
    W32p PCI (P3B-F); eine ISA-Karte im P3B-F bleibt in 86Box schon im
    BIOS stehen, auch mit 6.8.
- Cirrus `CIRRUS.SYS` (6.6, 15.12.2026, Wunsch des Nutzers – seine
  zweite Karte in 86Box ist eine GD5434): BitBLT der Cirrus Logic GD5426,
  GD5428, GD5429, GD5430/40, GD5434, GD5436, GD5446 und GD5480 und der
  Mauszeiger in Hardware für die GUI, mit denselben Aufträgen wie
  `MGA.SYS` (`MGA_INFO` liefert 5400h und die Kennung aus CR27h). Den
  Modus stellt weiter das VESA-BIOS ein (Fenster bei A0000h). Register
  nach der Nachbildung von 86Box (`vid_cl54xx.c`, nur gelesen) und
  VGADOC, eigene Umsetzung, nur über Ports:
  - Erkennung ohne Video-BIOS: SR06h liest bei Cirrus 0Fh (gesperrt)
    oder 12h (frei) – nur bei 0Fh schreibt der Treiber 12h und liest
    zurück; dann CR27h Bit 2–7 = Kennung. GD5420/22/24 (ohne BitBLT)
    lehnt er ab.
  - BLT über die Grafikregister: GR20h–23h Breite/Zeilen − 1,
    GR24h–27h Zeilenabstand, GR28h–2Ah Ziel, GR2Ch–2Eh Quelle, GR30h
    Art, GR32h ROP 0Dh (Quelle), GR31h = 02h startet, Warten auf GR31h
    Bit 0/3. Grenzen: Breite 2048 Byte (ab GD5434 8192), Zeilen 1024 (ab
    GD5436 2048) – höhere Rechtecke in Streifen; True Color erst ab
    GD5434 (Farbregister 32 Bit), sonst lehnt `MGA_SETUP` ab und die GUI
    zeichnet selbst.
  - Füllen: Musterkopie mit aufgeweiteter Farbe (GR30h C0h + Byte je
    Punkt), Muster 8 Byte FFh am Anfang der letzten 16 KB, Farbe in
    GR01h/GR11h (GR13h/GR15h ab GD5434); GR00h/GR01h (Setzen/Rücksetzen
    der VGA) stellt der Treiber danach zurück. Kopieren: normaler BLT,
    rückwärts (GR30h Bit 0, ab dem letzten Byte der letzten Zeile), wenn
    das Ziel hinter der Quelle liegt.
  - Mauszeiger 32×32 im letzten 256-Byte-Platz (SR13h = 3Fh): Ebene 0 =
    XOR, Ebene 1 (ab 80h) = NICHT UND – 00 durchsichtig, 01 Farbe 0,
    10 umkehren, 11 Farbe 15 der erweiterten Palette (SR12h Bit 1, der
    Treiber setzt Schwarz und Weiß). Lage SR10h/SR11h (untere 3 Bit im
    Index); Versatzregister gibt es nicht, am linken/oberen Rand lädt
    der Treiber die Form verschoben. In 256 Farben, High und True Color.
  - Bildspeicher (Muster, Zeiger) schreibt der Treiber über das Fenster
    bei A0000h: GR0Bh Bit 5 (16-KB-Schritte) und GR09h kurz umgestellt,
    mit CLI, danach zurück – der Kernel stellt GR09h beim Bankwechsel
    selbst (`hwbank`). Linearer Bildspeicher (SR07h Bit 4–7) oder
    Textmodus: Auftrag abgelehnt, die GUI zeichnet selbst.
  - Code 286-tauglich (keine 32-Bit-Befehle, keine 32-Bit-Multiplikation)
    für den Rückport nach `5.x`; braucht dort `DH_PHYSMAP` nur für das
    Fenster bei A0000h (4 Seiten).
  - Auf Diskette 5 (`HDSYS5`). Für den CONFIG.SYS-Block wurden die
    Erklärungen zu MGA.SYS und W32.SYS gekürzt (Diskette 1: CONFIG.SYS
    jetzt 8.030 Byte, 162 Byte bis zum nächsten Cluster).
  - Geprüft in 86Box (asus386, 386DX/40, 16 MB): GD5434 ISA (4 MB) –
    DMESG „Cirrus Logic GD5434 (ID A8)“, GUI.LOG „2D-Einheit
    (CIRRUS.SYS)“ und „Mauszeiger in Hardware“ in 256 Farben, High Color
    und True Color (je 800×600); Prüfbau mit umgekehrter Füllfarbe
    (`-DCL_TEST`): gefüllte Flächen kommen von der Einheit, beim
    Verschieben des Programmmanagers kopiert sie den Inhalt richtig. Mit
    dem echten Treiber gegen einen Lauf ohne `CIRRUS.SYS` (Start, nach
    dem Verschieben, Alt+Esc und zurück) pixelgleich in allen drei
    Farbtiefen. Sitzungswechsel CMD <-> GUI: GUI wieder richtig, Zeiger
    in der GUI an, in der Textsitzung aus. GD5428 ISA (ID 98) in High
    Color: ebenso pixelgleich. Andere Chips, linearer Bildspeicher und
    echte Hardware nicht geprüft.
  - `DDI_LIST` (6.7, 24.12.2026): Text und einfarbige Bitmaps als
    Farbaufweitung mit Daten von der CPU (GR30h Bit 7 + Bit 2, je Zeile
    ganze Byte, am Ende auf 4 Byte aufgefüllt), durchsichtig mit Bit 3
    (GD5426/28 vergleichen dabei mit GR34h/35h, der Treiber stellt dort
    die Hintergrundfarbe ein); farbige Bitmaps mit Bit 2 allein, XOR mit
    ROP 59h. 86Box ohne einen abweichenden Punkt: GD5434 PCI 256 Farben
    und True Color, GD5446 und GD5480 High Color (P3B-F), GD5428 ISA 256
    Farben und GD5426 ISA High Color (asus386, 386DX/40); mit GD5434
    außerdem Word/Excel/Access, DOS-Box und Win16-Testreihe.
  - Speichergröße (17.12.2026, beim Rückport nach `5.x`): der Zeiger
    liegt fest in den letzten 16 KB des eingebauten Bildspeichers. Der
    Treiber liest ihn jetzt selbst aus SR0Fh (Bit 3/4 Busbreite 512 KB/
    1 MB/2 MB, Bit 7 vor dem GD5436 zweite Bank, wie Linux `cirrusfb`)
    und nimmt den größeren von diesem und dem gemeldeten Wert – auf 5.x
    meldet die Oberfläche im Chipweg nur 512 KB. 86Box asus386 GD5434
    (4 MB, VESA 640×480×256): Zeiger und Muster richtig wie vorher.
  - 6.9 (29.12.2026): ab dem GD5429 zeichnet die Oberfläche selbst über
    `CL.GDR`, Kern `drivers/chip/cl.h`, `docs/DDI.md` „Die übrigen Karten“.
    86Box punktgleich mit 6.8: GD5430, GD5434, GD5436, GD5446 (P3B-F),
    GD5428 (Treiber) und GD5429 (Modul) ISA (asus386, 386DX/40).
    Beim GD5480 stellt das BIOS in 86Box den linearen Bildspeicher ein
    (SR07h = F7h), dann lehnt der Treiber wie in 6.8 ab und die CPU
    zeichnet.
- VMware `VMSVGA.SYS` (6.9, 29.12.2026, Wunsch des Nutzers: AT-DOS in
  VMware Fusion; nur `main`): Karte „SVGA II“ (PCI 15AD:0405) jeder VM von
  VMware, in QEMU `-vga vmware`. Kern `chip/vmsvga.h` nach den freigegebenen
  Unterlagen von VMware (Registernummern aus `svga_reg.h`, GPL-2.0 OR MIT;
  Ablauf nachgelesen im X.Org-Treiber und in QEMU, beide MIT).
  - Gibt der Oberfläche den Mauszeiger des Gastgebers, Kopien im Bild (Rollen,
    Verschieben) und Flächen, sofern die Karte sie meldet, dazu die Auflösungen
    1280×800, 1440×900, 1680×1050 und 1920×1080 in 16 und 32 Bit, die das BIOS
    der VM nicht kennen muss (Systemsteuerung, „Anzeige“). Als Grundmodus
    nimmt der Kernel irgendeinen Modus gleicher Farbtiefe
    (`gfx_xmode.base` = 0, neu; bis zu acht Zusatzmodi statt vier).
  - Aufträge gehen über einen Ring im Speicher (BAR 2, 20 KB eingeblendet).
    Er ist nur an, solange das Bild der Oberfläche oder ein Zusatzmodus vorn
    steht; sonst zeigt die Karte den Bildspeicher wieder selbst an, wie ihn
    das BIOS einstellt (Textmodus, DOS-Boxen).
  - Karten ohne laufende Anzeige bei eingeschaltetem Ring (QEMU) bekommen
    alle vier Takte eine Meldung „ganzes Bild“. Am Abholen der ersten
    erkennt der Treiber, dass der neue Modus gilt: QEMU stellt ihn erst mit
    dem nächsten Bild um und verwarf vorher Flächen („Unknown command 0x02“).
    Bis dahin zeichnet die CPU.
  - Kein Modul für Ring 3 und kein `DDI_LIST`, Gründe in `docs/DDI.md`.
  - Von Hand `DEVICE=VMSVGA.SYS`, SETUP schaltet ihn bei erkannter Karte frei.
  - Geprüft in QEMU 8.2 (True Color; High Color kann die Karte dort nicht, der
    Treiber lehnt sauber ab): 1024×768 nach Zeichnen, Rollen und Verschieben
    punktgleich mit und ohne Treiber, 800×600, 1280×800 und 1920×1080,
    Zeigerform über VNC, Sitzungswechsel, Entladen und neu Laden. **In VMware
    selbst nicht geprüft**, 86Box hat die Karte nicht.
  - Seit 6.10 stellt sie auch die Größe ein, die das Fenster der VM gerade hat
    (Auftrag `VMSVGA_FIT`, `include/vmtools.h`): 640×480 bis 1920×1200,
    Breite auf 8 abgerundet, zwei Plätze abwechselnd hinter den festen
    Zusatzmodi (`GFX_NXMODE` 10, `bpp` 0 = leerer Platz).
- VMware-Werkzeuge `VMTOOLS.SYS` und `VMTOOLS.EXE` (6.10, 31.12.2026,
  gewünscht; nur `main`, 32-Bit-Register): Uhr, Ausschalten, Zwischenablage,
  Auflösung. Bedienung in `docs/VMWARE.md` „Werkzeuge“.
  - Der Treiber befördert nur Nachrichten über den Port 5658h (Befehl 1Eh),
    Kern `chip/vmrpc.h`, auch für die 7.x. Er meldet sich nur an, wenn die
    Gegenstelle antwortet und sich ein RPCI-Kanal öffnen lässt; QEMU hat den
    Port, den Kanal aber nicht, dort bleibt er also aus.
  - Der Dienst hält zwei Kanäle offen, auf denen VMware fragt (TCLO):
    `toolbox` für Uhr und Ausschalten, `toolbox-dnd` für Zwischenablage
    (Fassung 4) und Auflösung. Nach Aufwachen oder Wiederherstellen einer
    Sicherung meldet VMware die Kanäle ab, er baut sie neu auf und stellt die Uhr.
  - Im Paketkopf der Zwischenablage nennt `dndCPMsgV4.h` das zweite Feld „Art“
    und das dritte „Absender“; `CopyPasteRpcV4` füllt sie vertauscht (Wirt 1/2,
    Gast 3/2). Bis 31.12.2026 verwarf der Dienst deshalb alles vom Wirt. Er
    sendet jetzt ebenso und achtet beim Empfang nur auf den Befehl.
    `Set_Option copypaste`: nur 0 schaltet aus; nach jedem
    Einschalten bietet er die Ablage neu an.
  - Die Fassung fragt er mit `vmx.capability.copypaste_version` **ohne**
    Leerzeichen am Ende (mit einem kennt der Wirt den Befehl nicht, der Dienst
    bot die Ablage dann gar nicht an), davor wie die open-vm-tools
    `tools.capability.dnd_version 4`; Pakete `dnd.transport` nimmt er an und
    verwirft sie. Kennt der Wirt Fassung 4 nicht oder schweigt er 24 s auf das
    Ping, geht es nach alter Art weiter (Fassung 1: `VMT_ALT`, Aufträge 4 und
    6–9 der Hintertür, Tausch beim Wechsel der Maus). Kommt doch ein Paket,
    zurück zur Fassung 4.
  - Fusion fragt nach dem ersten Text aus AT-DOS in derselben Sekunde noch
    einmal. Darauf schickt der Dienst denselben Text wieder (zehn Sekunden
    lang, höchstens fünfmal), erst danach „unverändert“
    (in Fusion in beide Richtungen bestätigt, 01.01.2027). Ob die Ablage aktiv
    ist, steht im Kopf in Feld 8 (`param4`, `cpInfo` in `rpcBase.h`).
  - Die Oberfläche erfährt die Größe über `GQ_DISPLAY` (`include/guiproto.h`)
    und stellt sich um, sobald sie vorn ist.
  - Karten und Adressen meldet er als `NicInfoV3` (XDR, `SetGuestInfo` 10), dazu
    `guestinfo.ip`, Rechnername und Systemname; alle fünf Sekunden vergleicht
    er und sendet nur bei einer Änderung oder wenn VMware danach fragt.
  - Verfahren nachgelesen in den open-vm-tools (LGPL-2.1), eigener Code.
  - Geprüft in QEMU 8.2 mit einer nachgebauten Gegenstelle
    (`tests/vmware/`): alle vier Teile, Aufwachen, Sicherung, SETUP neu und
    als Aktualisierung. 86Box (386DX/40 mit 4 MB, P3B-F): Treiber und Dienst
    lehnen ohne VMware ab, die Matrox stellt 1152×864 weiter ein. In VMware
    Fusion bestätigt: Ausschalten, Auflösung, IP-Adresse (31.12.2026); der
    Rest dort ungeprüft.
- ATI `MACH64.SYS` (6.7, 24.12.2026, Entscheidung des Nutzers; nur
  `main`): 2D-Einheit und Mauszeiger der Mach64-Familie mit PCI oder AGP –
  GX/CX, CT/ET, VT bis VT4, 3D Rage, Rage II/II+/IIC, LT/LT Pro, Rage
  Pro, Rage XL/XC, Rage Mobility. Nicht: ISA- und VLB-Karten des GX (kein
  PCI-Fenster für die Register), Mach8 und Mach32 (andere Einheit).
  Register nach dem X.Org-Treiber xf86-video-mach64 (MIT) und der
  Nachbildung in 86Box (`vid_ati_mach64*.c`, nur gelesen), eigene
  Umsetzung:
  - Den Modus stellt das VESA-BIOS ein. Die Register liegen im letzten KB
    der ersten 8 MB des Bildfensters (GX auch der ersten 4 MB); der
    Treiber nimmt sie nur an, wenn dort die Kennung des Chips steht.
  - Fähigkeiten 0707h: `DDI_FILL`, `DDI_COPY`, `DDI_ROWS`, `DDI_CURSOR`/
    `DDI_CURPOS`, `DDI_SYNC`, `DDI_LIST`. Die Einheit kennt 8, 15, 16 und
    32 Bit direkt, beschneidet selbst und nimmt die Bilddaten über
    dieselbe Warteschlange (16 Plätze) wie die Register.
  - Ab VT-B wartet der Treiber nach jeder Kopie (die Einheit beginnt die
    nächste sonst manchmal zu früh, X.Org) und leert vor dem Lesen durch
    die CPU den Lesepuffer.
  - Zeiger 64×64 mit 2 Bit je Punkt, Bild 8 KB vor dem Ende des
    Bildspeichers.
  - **Kein True Color**: die BIOS melden dafür nur Modi mit 24 Bit je
    Punkt (neun Karten in 86Box nachgesehen), die GUI braucht 32 und
    nimmt dann High Color. Der Weg mit 32 Bit im Treiber ist deshalb
    ungeprüft.
  - Auf Diskette 5 (`HDSYS5`), SETUP trägt sie bei erkannter Karte ein;
    von Hand `DEVICE=MACH64.SYS`.
  - Geprüft in 86Box (P3B-F, 640×480): Zufallsszenen ohne einen
    abweichenden Punkt mit GX, Rage Pro (8 und 16 Bit, dazu
    1024×768×16), CT, VT2, Rage IIC und Rage XL (16 Bit), VT und Rage II
    (8 Bit); GX, VT, Rage II und XL mit dauernd bewegtem Mauszeiger.
    Prüfbau mit umgekehrter Füllfarbe (`-DM64_TEST`) zeigt, dass die Karte
    zeichnet. Rage Pro: Win16-Testreihe (256 Farben) bytegleich, Word und
    Excel, Wechsel zu einer DOS-Box mit Grafik und zurück.
  - 6.9 (29.12.2026): zeichnet im Programm der Oberfläche über `M64.GDR`,
    Kern `drivers/chip/m64.h`, `docs/DDI.md` „Die übrigen Karten“. 86Box
    (P3B-F) punktgleich mit 6.8: Mach64 GX, VT2, Rage IIC, Rage XL; Video
    auch mit der Rage Pro.
- S3 `S3VIRGE.SYS` (6.7, 23.12.2026, Entscheidung des Nutzers; nur
  `main`): 2D-Einheit und Mauszeiger der Trio3D/2X (5333:8A13) sowie der
  ViRGE (5631), ViRGE/VX (883D), DX (8A01) und GX2 (8A10), die dieselbe
  Einheit haben. Die Trio3D ohne „/2X“ (8904) ist bewusst nicht
  eingetragen, die älteren S3 (801 bis Trio64) haben eine andere Einheit
  und mit `S3.SYS` (unten) einen eigenen Treiber.
  Register nach dem X.Org-Treiber xf86-video-s3virge (MIT) und der
  Nachbildung in 86Box (`vid_s3_virge.c`, nur gelesen), eigene Umsetzung:
  - Den Modus stellt das VESA-BIOS ein. Register im neuen MMIO 16 MB
    hinter dem Bildspeicher, 12 KB eingeblendet; braucht PCI/AGP und
    einen 386, daher kein Rückport nach `5.x`.
  - `DDI_FILL`, `DDI_COPY`, `DDI_ROWS`, `DDI_CURSOR`/`DDI_CURPOS`,
    `DDI_SYNC` (Fähigkeiten 0307h). Die Einheit kennt 8, 16 und 24 Bit je
    Punkt; 32 Bit laufen als doppelt so viele 16-Bit-Punkte, Füllen dann
    mit einem senkrechten Streifenmuster. Passt der Zeilenabstand nicht
    in das Register (höchstens 4.088 Byte, 1024×768×32 hat 4.096), gibt
    es einen Auftrag je Zeile mit neuer Basis.
  - Die Karte arbeitet neben der CPU (`DDI_SYNC`, `docs/DDI.md`): die
    erste Fassung wartete nach jedem Auftrag und war beim Füllen mit
    3,6 statt 1,4 ms langsamer als ohne Treiber. Freie Plätze der
    Warteschlange werden mitgezählt, der Zustand (langsames Lesen über
    den Bus) wird nur gelesen, wenn keiner mehr bekannt frei ist.
  - `DDI_LIST` (24.12.2026): Flächen, XOR, Text und Bitmaps am Stück,
    Bildpunkte über das Datenfenster am Anfang des MMIO; Beschnitt macht
    die Karte. In True Color laufen Texte mit verdoppelten Bits, bei
    verschiedenen Worthälften in zwei Durchgängen; je Zeile nimmt die
    Karte genau so viele Doppelworte, wie die Breite braucht. Passt die
    Bildbreite nicht in das Beschnittregister (über 2048 Einheiten),
    meldet der Treiber die Fähigkeit nicht. 86Box: ViRGE/DX und
    Trio3D/2X, 8/16/32 Bit in 640×480 und 1024×768×32 ohne einen
    abweichenden Punkt, Word/Excel/Access, DOS-Box, Win16-Testreihe.
  - Senkrecht überlappende Kopien (Rollen) laufen ab 4 Zeilen Versatz in
    Streifen von der Höhe des Versatzes: so überlappt keine einzelne
    Kopie, und 86Box kopiert zeilenweise statt Punkt für Punkt.
  - Zeiger 64×64 über CR45h–4Fh und CR55h, Bild im letzten KB des
    Bildspeichers. Die BIOS von ViRGE, DX und VX stellen den Modus mit
    dem Fenster bei A0000h ein, der lineare Bildspeicher ist dann aus
    (der Zeiger war ein schwarzer Block): CR58h schaltet ihn für das
    Laden kurz ein, mit gesperrten Interrupts.
  - Auf Diskette 5 (`HDSYS5`), SETUP trägt sie bei erkannter Karte ein;
    von Hand `DEVICE=S3VIRGE.SYS`.
  - Geprüft in 86Box (P3B-F, Pentium II/233), Bildvergleich mit und ohne
    Treiber (Fenster, Text, Rollen, Verschieben, Zeiger): 0 abweichende
    Bildpunkte mit Trio3D/2X AGP in 640×480×256, 1024×768×16,
    1024×768×32 und 640×480×32, mit ViRGE, DX, VX und GX2 in 800×600×16,
    VX 1024×768×256, GX2 640×480×32. Prüfbau mit umgekehrter Füllfarbe
    (`-DS3V_TEST`): die Flächen kommen von der Karte (Trio3D/2X, DX).
    Sitzungswechsel, DOS-Box und zurück, `SETUP /HW`. QEMU ohne
    S3-Karte: der Treiber meldet sich ab, die GUI läuft wie vorher.
    Film (AVI, Cinepak 160×120, auf 600×430 und 480×340 vergrößert,
    `DDI_ROWS`) in 1024×768×16: ebenfalls 0. Gegenprobe der geänderten
    GUI mit `MGA.SYS` (Millennium II, 800×600×256): 0. Nicht geprüft:
    ViRGE/GX, Schlaf (APM).
  - 6.9 (29.12.2026): zeichnet im Programm der Oberfläche über `S3V.GDR`,
    Kern `drivers/chip/s3v.h` (derselbe wie in der 7.x), `docs/DDI.md` „Die übrigen Karten“.
    86Box (P3B-F) punktgleich mit 6.8: Trio3D/2X, ViRGE,
    ViRGE/DX, ViRGE/VX, ViRGE/GX2.
  - Zeiten in ms je Vorgang (Trio3D/2X, 86Box; die Einheit läuft dort in
    einem Thread des Wirtsrechners, die Werte schwanken mit dessen Last):

    | Vorgang | 640×480×256 ohne/mit | 1024×768×16 | 1024×768×32 |
    |---|---|---|---|
    | Rollen | 5,5 / 2,6 | 10,0 / 4,8 | 11,9 / 5,2 |
    | Fenster mit Text | 15,9 / 13,2 | 34,8 / 27,2 | 67,6 / 55,6 |
    | Fenster mit Steuerelementen | 21,1 / 17,5 | 28,0 / 21,4 | 60,4 / 52,5 |
    | Verschieben | 1,1 / 1,0 | 1,7 / 1,3 | 2,5 / 2,7 |
    | Füllen | 1,4 / 1,3 | 2,8 / 2,8 | 9,8 / 9,8 |

    Der Rest der Zeit ist fast ganz das Schattenbild im RAM (50–80 %
    Kopieren und Füllen im Speicher), der Anteil des Treibers liegt
    unter 10 %. Windows 3.1 ohne Schattenbild rollt in 640×480×256 in
    0,5 ms.

- S3 `S3.SYS` (6.9, 29.12.2026, Wunsch des Nutzers): 2D-Einheit und
  Mauszeiger der älteren S3: 86C801/805, 928, Vision864/866/868, 964/968,
  Trio32, Trio64, Trio64V+ und Trio64V2, als ISA-, VLB- oder PCI-Karte.
  Kern `drivers/chip/s3t.h` (derselbe wie in der 7.x), Schicht
  `drivers/s32d.h`, Ring-3-Modul `S3.GDR`. Register nach X.Org
  (xf86-video-s3, MIT) und 86Box (`vid_s3.c`, nur gelesen):
  - Den Modus stellt weiter das VESA-BIOS ein. Erkannt wird die Karte an
    der PCI-Kennung, sonst an „S3 “ im Karten-BIOS, der Chip dann an
    CR30h und CR2Dh–2Fh. Die 911 und 924 sind nicht dabei.
  - **Register im Speicher** haben nur 868, 968, Trio64V+ und Trio64V2:
    dort zeichnet das Modul in Ring 3, und Bilddaten gehen in Blöcken von
    Doppelworten hinaus. Die übrigen kennen nur Ports (42E8h bis E2E8h),
    dort zeichnet der Treiber in Ring 0.
  - **Linearer Bildspeicher** auch ohne VBE 2.0: die BIOS dieser Karten
    kennen (bis auf die Trio64V2) nur das Fenster von 64 KB. Der Treiber
    schaltet den linearen Bildspeicher selbst ein (CR58h–5Ah) und meldet
    ihn dem Kernel mit `DH_GFXLIN` (56, `docs/TREIBER-HANDBUCH.md`), die
    Oberfläche spart damit den Bankwechsel. Nur PCI; am ISA-Bus und am VLB
    bleibt das Fenster. Beim Wechsel zu Text oder DOS-Box schaltet er ihn
    wieder ab, sonst antwortet A0000h nicht.
  - **Mauszeiger** im Chip bei 864/868 und Trio, bei 801 bis 928 nur mit
    256 Farben. Die 964 und 968 haben ihn im Wandlerbaustein (RAMDAC),
    davon gibt es zu viele verschiedene: dort zeichnet ihn die GUI.
  - `DEVLOAD /U` lehnt er ab, solange die Oberfläche den linearen
    Bildspeicher benutzt.
  - Ports xxE8h: ein COM4 auf 2E8h stört sie (steht in der CONFIG.SYS).
  - Ohne den Treiber wechselt der Kernel das Fenster dieser Karten jetzt
    ebenfalls selbst (`kernel/vgagfx.c`, CR35h/CR51h bzw. CR6Ah).
  - Verknüpfungen (`DDIC_ROP`): die 16 Mix-Funktionen der Karte decken alle
    ab (`s3a_rop`), auch bei Text und Bitmaps in einem Durchgang.
  - S3.SYS und S3.GDR liegen auf Diskette 8; SETUP trägt den Treiber bei
    erkannter Karte ein.
  - Geprüft in 86Box, Bildvergleich gegen denselben Bau ohne Treiber
    (Füllen, Rollen, Text, Linien, Verknüpfungen, Symbole, `SAVEBITS`):
    P3B-F mit 928, Vision864/868/964/968, Trio32, Trio64, 64V+ und 64V2 in
    8/16 Bit 800×600 und 32 Bit 640×480 (928 ohne 32 Bit, das kennt ihr
    BIOS nicht), 805, Vision864 und Trio64 am VLB (486DX2), 801 und 928
    am ISA-Bus (386DX/40, 4 MB), 8 Bit: kein Punkt anders (Verknüpfungen
    am VLB nur 805, am ISA-Bus nur 801). Einzige Ausnahme ist der gewollte Unterschied bei 32 Bit, dass
    die Karte auch den Hintergrund großer Fenster aufhebt. Vision868
    außerdem Video, Sitzungswechsel mitten im Zeichnen, `DEVLOAD /U` und
    Mauszeiger. Setup-CD mit acht Disketten in QEMU, `SETUP /HW` erkennt
    die Vision868 in 86Box. Echte Karten nicht geprüft.
  - Rechenzeit der CPU in µs, P3B-F, 16 Bit 800×600, ohne Treiber/Ring 0/
    Ring 3 (die Wartezeit der Karte ist in 86Box nicht vergleichbar):

    | | Vision868 | Trio64 |
    |---|---|---|
    | Fläche 100×20 | 41 / 13 / 13 | 41 / 12 / – |
    | Rollen und eine Zeile | 8.122 / 3.156 / 4.545 | 8.122 / 3.061 / – |
    | Textzeile | 1.768 / 783 / 943 | 1.767 / 766 / – |
    | Fenster neu zeichnen | 56.654 / 21.343 / 26.209 | 56.656 / 22.852 / – |
    | schräge Linie | 1.150 / 16 / 17 | 1.150 / 16 / – |
    | Bild 300×200 | 923 / 5.465 / 5.461 | 923 / 4.524 / – |

    „Bild“ zählt ohne Treiber nur das Schattenbild im RAM, der Weg zur
    Karte fehlt darin; die anderen Karten liegen ebenso bei 4.524.
- 3dfx `TDFX.SYS` (6.9, 29.12.2026, Wunsch des Nutzers): 2D-Einheit und
  Mauszeiger der Voodoo Banshee, Voodoo3 (1000, 2000, 3000, 3500) und
  Velocity (100, 200), PCI und AGP. Kein 3D, kein Glide; die reinen 3D-Karten
  Voodoo und Voodoo2 haben keine 2D-Einheit. Kern `drivers/chip/tdfx.h` (auch
  für die 7.x gedacht), Schicht `drivers/tdfx2d.h`, Ring-3-Modul `TDFX.GDR`.
  Nach den 3dfx-Datenbüchern (Banshee 2D 1998, Voodoo3 1999) und dem
  X.Org-Treiber xf86-video-tdfx 1.4.3 (MIT); 86Box (`vid_voodoo_banshee.c`)
  nur gelesen:
  - Alle Karten der Reihe haben dieselbe Einheit; erkannt werden sie an der
    PCI-Kennung (121Ah: 0003h Banshee, 0005h Voodoo3 und Velocity). Den Modus
    stellt das VESA-BIOS ein, linearer Bildspeicher inbegriffen.
  - Zustand, Register und das Fenster für Bilddaten liegen zusammen in einer
    Seite (BAR 0 + 100000h): mehr sieht das Modul in Ring 3 nicht. Zeiger und
    Bildausgabe stehen in der ersten Seite von BAR 0 und bleiben im Treiber.
  - Die Karte sagt, wie viele der 32 Plätze ihrer Warteschlange frei sind:
    Aufträge und Bilddaten gehen in Stücken dieser Größe hinaus, die CPU wird
    nie am Bus angehalten.
  - Text und einfarbige Bitmaps samt Beschnitt in einem Durchgang, in jeder
    Farbtiefe, alle Verknüpfungen (`DDIC_ROP`). 15 Bit gilt der Einheit als
    16: sie rechnet nicht mit den Farben.
  - Schräge Linien kennt die Karte nur über zwei Endpunkte. Wie der Kern
    trotzdem auch beschnittene Linien punktgenau zeichnet, steht in
    `docs/DDI.md` „Schräge Linien“.
  - Vor einer Kopie, die dicht an der vorigen liest, wartet die Karte auf
    deren Ende (NOP, wie X.Org; Eigenheit der Hardware, 86Box braucht es
    nicht).
  - Steht der Bildschirm gekachelt oder beginnt er nicht am Anfang des
    Bildspeichers, lehnt der Treiber den Modus ab und die CPU zeichnet.
  - TDFX.SYS und TDFX.GDR liegen auf Diskette 8; SETUP trägt den Treiber bei
    erkannter Karte ein.
  - Geprüft in 86Box (P3B-F), Bildvergleich gegen denselben Bau ohne
    Treiber (Füllen, Rollen, Text, Linien, Verknüpfungen, Symbole,
    `SAVEBITS`): elf Karten – Banshee PCI/AGP, Voodoo3 1000/2000/3000
    je PCI/AGP, 3500, Velocity 100/200 – in 8/16 Bit 800×600 und 32 Bit
    640×480, dazu 15 Bit: kein Byte anders, Voodoo3 3000 AGP in Ring 0
    und Ring 3, die übrigen in Ring 3. Außerdem Video, Mauszeiger auch an
    den Rändern, Sitzungswechsel mitten im Zeichnen, `DEVLOAD /U` und die
    Erkennung in `SETUP /HW`; ohne 3dfx-Karte lädt der Treiber nicht
    (QEMU). Echte Karten nicht geprüft.
  - Rechenzeit der CPU in µs, Voodoo3 3000 AGP im P3B-F, 16 Bit 800×600,
    ohne Treiber/Ring 0/Ring 3 (die Wartezeit der Karte ist in 86Box
    nicht vergleichbar; die Banshee liegt gleichauf):

    | Vorgang | ohne | Ring 0 | Ring 3 |
    |---|---|---|---|
    | Fläche 100×20 | 40,7 | 12,2 | 12,1 |
    | Fläche Fenster | 4.686 | 9,3 | 9,3 |
    | Kopie 40×16 | 41,5 | 35,7 | 24,3 |
    | Rollen und eine Zeile | 8.125 | 358 | 337 |
    | Textzeile | 1.767 | 312 | 304 |
    | schräge Linie | 1.146 | 16,9 | 16,4 |
    | Fenster neu zeichnen | 56.723 | 9.279 | 9.028 |
    | farbiges Bild 300×200 | 926 | 4.160 | 4.155 |

    Beim farbigen Bild zählt ohne Treiber nur das Schattenbild, der Weg
    auf die Karte fehlt dort; mit Treiber ist er enthalten (Banshee 6.067).
- Macken echter Grafikchips (6.9, 29.12.2026, Wunsch des Nutzers): 86Box
  bildet die Karten nach, aber nicht ihre Fehler. Alle Grafiktreiber sind
  deshalb mit den Treibern verglichen, die auf echten Karten liefen: X.Org und
  XFree86 3.3.6 (beide MIT) und die fbdev-Treiber von Linux. Deren Dateien
  stehen meist nur unter GPLv2, darum stammt daraus nur das Verfahren, kein
  Code. Eingebaut:

  | Karte | Macke | Abhilfe |
  |---|---|---|
  | Matrox (alle) | nach dem Zeichnen liest die CPU veraltete Punkte aus dem Lesepuffer | `mga_flush`: CRTC-Index schreiben, sobald die Einheit steht |
  | Mystique, Fassung 0 und 1 | Abfragen des Bits „beschäftigt“ hält den Rechner an | nur auf die leere Warteschlange sehen |
  | S3 ViRGE, VX | Kopien mit Verknüpfung in bestimmten Breiten falsch (51–64 Punkte bei 8 Bit, 26–32 bei 16) | `s3v_badw`: in zwei Teilen |
  | S3 ViRGE, VX | Bilddaten mit Verknüpfung, deren Zeile knapp über 64 Byte endet | `s3v_datw`: breiter mit Ausschnitt |
  | S3 ViRGE bis Trio3D | verknüpfte Fläche als Rechteck hängt | als BitBLT mit Muster |
  | S3 ViRGE bis Trio3D | Bilddaten mit einer Verknüpfung, die sie nicht braucht, hängen | Fläche mit fester Farbe (`s2_nosrc`) |
  | S3 ViRGE bis Trio3D | Muster nach einer Linie | nach Linien ein leerer Auftrag beim Warten |
  | S3 ViRGE/GX2, Trio3D/2X | nimmt den nächsten Auftrag nur bei leerer Schlange | vor jedem Auftrag prüfen |
  | S3 Trio32, Trio64, 968 | Mix „Ziel bleibt“ beim Aufweiten von Text | XOR mit Farbe 0 (die 6.9 hatte es schon, jetzt auch der Weg der 7.x) |
  | ATI Mach64 | nach einem Zurücksetzen bleibt ein Fehler der Schlange stehen | in `BUS_CNTL` quittieren |
  | Tseng W32 bis W32p | Bilddaten schneller als die Einheit gehen verloren | `w32_init`: sie hält die CPU an (32h Bit 0), Ausweg aus Verklemmungen (34h Bit 2) |

  Schon vorher richtig: Lesepuffer und Kopien der ATI ab VT-B, Farbregister
  der Cirrus zugleich als Register der VGA, NOP und dreifache Abfrage bei
  3dfx, Warten vor jedem Auftrag bei Tseng.

  Bewusst nicht eingebaut, weil die Quellen einander widersprechen oder keinen
  Grund nennen: durchsichtiger Text der ViRGE (X.Org meidet ihn auf Verdacht,
  XFree86 3.3.6 benutzte ihn), einfarbige Bilddaten der Tseng (XFree86 schaltet
  sie wegen eines ungeklärten Fehlers ab) und die 4-MB-Grenze der Matrox
  Millennium bei 1280×1024 in 32 Bit. X.Org schaltet beim GX2 einfarbige
  Bilddaten ganz ab, weil sie die Karte gelegentlich anhalten; hier bleiben sie
  an. Vor jedem Bild auf die ruhende Einheit zu warten, machte Symbole in 86Box
  um zwei Drittel langsamer.

  Rechenzeit unverändert, nur Trio3D/2X und GX2 brauchen 2 bis 10 % mehr
  (Symbole 2, Ellipsen und breite Linien 9 bis 10 %).

  Geprüft in 86Box: Bildvergleich mit allen Verknüpfungen gegen die 6.8 mit
  Millennium II, Mystique, ViRGE, ViRGE/VX, Trio3D/2X, Rage Pro und ET4000/W32p
  am P3B-F und W32i am 386DX/40, dazu schräge Linien auf der ViRGE: kein Punkt
  anders; 32 Bit (ViRGE, Trio3D/2X) gleich dem Stand vor dieser Änderung. Das
  zeigt nur, dass die Umwege richtig zeichnen; **ob sie die Macken treffen,
  kann nur eine echte Karte zeigen – nicht geprüft.** Die Änderungen an ATI
  (nur nach einem Hänger) und am Weg der 7.x für ältere S3 sind nur übersetzt.
- x87-Emulator `EMU387.SYS` (6.6, 16.12.2026, Freigabe des Nutzers):
  für Rechner ohne 387 (386SX/DX), kein Gerät, sondern ein Dienst des
  Kernels über `DH_FPUEMU` (42, `struct emu_req`/`emu_regs` in
  `include/drv.h`). Aufbau, Schalter `/NB` `/F` und Prüfung in
  `docs/OPTIMIERUNG.md` D3. Nicht entladbar (DEVLOAD /U: `DRV_ERR_CMD`).
  Geprüft in QEMU (`/F`) und 86Box 386DX/40 4 MB ohne 387.

## PCMCIA (PC-Cards, 16 Bit)

Geprüft in 86Box (Stand 29.12.2026, das seitdem PCMCIA-Controller und
-Karten nachbildet), Einzelheiten unten; nicht geprüft sind CardBus-Brücken
(`/CB`) und der Intel 82365SL selbst, die 86Box nicht hat.

`drivers/pcmcia.c` -> `PCMCIA.SYS` (17.12.2026, Freigabe des Nutzers,
Fahrplan Schritt 4; Diskette 5, `\DOS\SYSTEM`, 6 KB). Seit 6.9
(29.12.2026, Auswahl des Nutzers) **trägt SETUP ihn selbst ein**, auch
`SETUP /HW`: Erkennung ISA in `tools/treiber.def`, SETUP lädt ihn also
probeweise und behält ihn, wenn ein Controller da ist. Danach lässt es
`IDE.SYS`, `AIC6360.SYS` und die Netzkarten noch einmal suchen
(`pc_cards` in task_setup.c). `IDE.SYS` und `AIC6360.SYS` bleiben mit
einem Sockel immer eingeschaltet, weil die Karte beim Einrichten fehlen
kann; eine Netzkarte sollte dann stecken, sonst später `SETUP /HW`. `/CB`
bleibt von Hand. In den fertigen Abbildern steht die Zeile weiter als REM.
Von Hand gehört sie vor `IDE.SYS`, `AIC6360.SYS` und die Netzkarten:

    BASEDEV=PCMCIA.SYS [/I:n] [/M:D000] [/S:n] [/CB] [/V]

Arbeitsweise wie die „Point Enabler“ der DOS-Zeit, nicht wie Card und
Socket Services: der Treiber bietet anderen Treibern keine Schnittstelle,
sondern richtet beim Start jede gesteckte Karte so ein, dass sie wie
eine gewöhnliche ISA-Karte aussieht. Danach findet sie der vorhandene
Treiber mit seiner eigenen Suche.

- Controller: Intel 82365SL und alle ExCA-kompatiblen (Cirrus PD67xx,
  Vadem, Ricoh, IBM; Kennungsbyte 82h–84h oder 88h–8Ah wie Linux),
  Indexport 3E0h und 3E2h, je Sockel A (Index 00h) und B (40h), bis
  4 Sockel. Erst lesen: der Indexport muss etwas anderes als FFh
  liefern, bevor ein Index geschrieben wird. Der Vadem VG-469 liest aber
  FFh, bis ein Index gewählt ist: nur wenn sonst kein Controller da ist,
  schreibt ein zweiter Durchgang Index 00h auch an stummen Ports
  (ein Byte 00h an 3E0h/3E2h, wie Linux es beim Suchen tut). Der
  Cirrus PD6729 (PCI 1013:1100) liegt an der Adresse, die das BIOS
  vergeben hat; seine Karten müssen ihre IRQs wie im Notebook auf die
  ISA-Leitungen legen, PCI INTA# wird nicht bedient. CardBus-Brücken (PCI,
  Klasse 0607h) zeigen ihre ExCA-Register an 3E0h nur, wenn das BIOS
  den 16-Bit-Altbetrieb eingeschaltet hat; `/CB` setzt ihn selbst
  (PCI 44h = 3E1h) und leitet die Kartenunterbrechungen auf ISA
  (Brückensteuerung 3Eh Bit 7). Ob sie dort ankommen, hängt vom Chip
  ab (TI: Register 92h, serielle IRQs) – das bleibt dem BIOS.
- Karte einschalten: Vcc 5 V, 300 ms warten, Ausgänge an, Reset los,
  bis 5 s auf READY. Dann das CIS aus dem Attributspeicher (4-KB-Fenster,
  Vorgabe D000h, `/M:` ändert es; nur benutzt, wenn der Bereich vorher
  FFh liest; nur während des Einrichtens eingeblendet). Gelesen werden
  FUNCID, CONFIG (Adresse der Konfigurationsregister), VERS_1 (Name fürs
  Protokoll) und die Einträge der Konfigurationstabelle (Ports,
  Adressleitungen, IRQ, Vorgabeeintrag).
- **ATA-Karten** (Funktion 4: PC-Card-Platten, CompactFlash im Adapter):
  Konfiguration „sekundärer IDE-Kanal“ (170h–177h/376h, Index 3, IRQ 15),
  ist der belegt, „primärer“ (1F0h/3F6h, Index 2, IRQ 14) – beides
  schreibt der PC-Card-ATA-Standard jeder Karte vor; steht ein passender
  Eintrag im CIS, gilt dessen Index. Ein Kanal gilt als frei, wenn alle
  seine Ports FFh lesen. `IDE.SYS` findet die Platte dann am Kanal wie
  eine fest eingebaute. Zwei Karten belegen beide Kanäle; `IDE.SYS` zählt
  den primären zuerst, die Karte im zweiten Sockel wird also D:. Auf
  Mainboards mit zwei eingeschalteten IDE-Kanälen muss man einen im BIOS
  abschalten, sonst meldet der Treiber „beide IDE-Kanäle belegt“.
- **Netzkarten** (Funktion 6, NE2000-kompatibel): 32 Ports an 300h,
  sonst 320h, 340h, 360h (frei und zur Ausrichtung der Karte passend;
  Karten mit festem Port bekommen ihn, wenn er frei ist), IRQ 10 oder
  der erste aus 10, 11, 5, 9, 3, 15, den das CIS erlaubt (`/I:n` legt
  ihn fest). `NE2000.SYS` findet die Karte an 300h; viele PC-Card-
  Nachbauten haben im Adress-PROM nicht die Kennung „WW“ – dann
  `DEVICE=NE2000.SYS /P:300`: mit von Hand gewähltem Port nimmt der
  Treiber seit 17.12.2026 auch eine Karte ohne Kennung, wenn das PROM
  eine Einzeladresse liefert (in QEMU mit ISA-NE2000 geprüft, `/P:300`
  verhält sich mit Kennung wie vorher).
- **3Com 3C589** (EtherLink III, 3C589C/D; seit 6.9): erkannt am
  Hersteller (MANFID 0101h:0589h), nur 16 Ports an 300h, 320h, 340h oder
  360h – auch wenn das CIS bloß 300h nennt, die Karte nimmt jeden (wie
  Linux). Treiber ist `3C509.SYS`, das dort zuerst nach der Karte sieht
  (`docs/NETZWERK.md` „3C509.SYS“).
- **Adaptec APA-1450/1460** (SCSI, AIC-6360; seit 6.9): ohne FUNCID,
  erkannt am Namen im CIS. 32 Ports an 340h, sonst 140h, IRQ aus 9, 10,
  11, 12. Treiber ist `AIC6360.SYS`: die Karte hat keine Steckbrücken
  (PORTA liest FFh), den IRQ ermittelt der Treiber mit einem Probe-
  Interrupt (SWINT), `/I:n` legt ihn fest.
- Zwei Karten bekommen verschiedene IRQs, solange einer frei ist, und
  keinen, den das BIOS einer PCI-Karte gegeben hat (Register 3Ch; auf dem
  P3B-F lag USB auf IRQ 10). Was andere ISA-Treiber später belegen, weiß PCMCIA.SYS nicht: bei „IRQ belegt“
  arbeitet der Kartentreiber im Abfragebetrieb, `/I:n` ändert den der
  Netzkarte.
- Andere Karten (Modem, SRAM-/Flash-Speicherkarten ohne ATA):
  nur gemeldet, Sockel wird abgeschaltet.
- Karten nur bei ausgeschaltetem Rechner wechseln: kein Ein- und
  Ausstecken im Betrieb (`IDE.SYS` und `NE2000.SYS` rechnen nicht damit,
  dass ihr Gerät verschwindet). Nach dem APM-Schlaf richtet
  `DRV_RESUME` die Karten wieder ein, bevor die Treiber dahinter ihren
  Chip neu aufsetzen (der Kernel ruft in Ladereihenfolge).
  `DRV_INFO`, `DRV_DEINIT` (Sockel stromlos) ebenso.
- Nachschlagewerke: Intel 82365SL/82365SL DF (Datenblatt), PC Card
  Standard (Metaformat/CIS, ATA), Linux `i82365.c`/`cistpl.c` nur
  gelesen. 286-Code, läuft auch auf `5.x` (Merkliste dort).
- **Geprüft in 86Box** (29.12.2026; Aufbau in `docs/TESTMASCHINEN.md`
  „PCMCIA“). 386DX/40 mit 4 MB: Cirrus PD6722 und Vadem VG-469 (an 3E0h
  und 3E2h), CompactFlash im ersten und zweiten Sockel, zwei CF-Karten
  zugleich, NE2000-Netzkarte (TE100-PC16, DHCP und Ping), CF und Netz
  zugleich. P3B-F: PD6729 am PCI mit beiden Karten, APM-Schlaf (Ping und
  Kopieren gehen nach dem Aufwachen weiter). Je CF-Lauf 3-MB-Datei und
  28 Programme bytegleich, CHKDSK ohne Fehler. Ohne Controller sauberes
  „nicht gefunden“ (386DX/40, P3B-F, QEMU).
- Dabei behoben: CompactFlash meldet sich mit 848Ah und galt in `IDE.SYS`
  als unbekanntes Paketgerät (`chip/ata.h`; betraf auch CF-Karten in
  einfachen IDE-Adaptern); VG-469 nicht gefunden; PD6729 nicht unterstützt;
  Name der vorigen Karte beim nächsten Sockel.
- 3C589D und APA-1460 in 86Box (29.12.2026): 386DX/40 mit 4 MB an PD6722
  und VG-469, P3B-F am PD6729. DHCP und Ping, SCSI-Platte an der Karte
  (3-MB-Datei und 28 Programme gleich, CHKDSK und `fsck.fat` ohne
  Fehler), APA-1460 mit CompactFlash zugleich, beide nach dem APM-Schlaf
  weiter benutzbar. Gegenprobe mit 3C509B und AHA-1520A am ISA-Bus.
  `/BNC` und APA-1450 nicht geprüft.
- SETUP in 86Box: `SETUP /HW` auf dem 386DX/40 mit 3C589D + APA-1460, mit
  CF + TE100 und ohne Controller (trägt nichts ein); Neueinrichtung von
  der Setup-CD auf dem P3B-F mit PD6729.
- Offen: 3,3-V-Karten (Spannungserkennung der DF-Stufe), Modemkarten als
  COM2/COM4, Speicherkarten (SRAM als Blockgerät, Flash braucht FTL), Ein-
  und Ausstecken im Betrieb (Statusänderungs-IRQ), CardBus-Karten (32 Bit).

## Treiberplätze und geteilte IRQs (6.7, 25.12.2026)

Gemeldet vom Nutzer (P3B-F mit AHA-2940U, RTL8139, Ton, Box-Modulen):
`DEVLOAD USBD` und `UHCI` gingen, `USBSTOR` und `USBHID` meldeten „kein
Treiberplatz mehr frei“.

- `NDRV` 16 -> 24. Die Grenze gilt für Gerätetreiber und IFS-Module
  zusammen, bei `DEVLOAD` ebenso wie bei `DEVICE=`; eine volle
  Ausstattung mit USB kommt auf 18 bis 20. Kosten: 548 Byte DGROUP
  (danach 60.864 von 61.440). Die festen Selektoren dahinter rücken um
  80h: MEMMAP_SEL 1C8h, KCODE2 308h, VWIN 310h, KCODE3 318h, KCODE4 340h,
  KCODEI 348h, KIDATA 350h, KSTKPT 358h, KCODE5 368h (kern.h, mem.h,
  start.asm, build.sh; kernel.c prüft beim Übersetzen).
- `NKSEG` 64 -> 96 -> 160 (01.01.2027): Netzringe (bis 42), Rahmenring (18) und die
  Puffer von `VMXNET3.SYS` (16) ließen in einer VM mit vielen Treibern nichts mehr frei; es gibt
  dann keine Meldung, nur kleinere Puffer. Stand in `P:\KSEG`. Feste Selektoren +300h.
- `NKSEG` 40 -> 64 (27.12.2026): viele Treiber, 256 MB (vier Segmente
  für den Cache) und die GUI zusammen füllten die Tabelle, danach gab es
  keine Named Pipe mehr. Kosten: 216 Byte DGROUP (danach 57.554). Die
  festen Selektoren rücken um C0h: KCODE2 3C8h, VWIN 3D0h, KCODE3 3D8h,
  KCODE4 400h, KCODEI 408h, KIDATA 410h, KSTKPT 418h, KCODE5 428h,
  KCODE6 430h. Belegung ansehen: PROCFS `KSEG`.
- `struct fapi_power`: `noresume` ist eine Maske mit 16 Bit; die Plätze
  16–23 stehen im bisher freien Byte `noresume2`, Größe und Lage der
  Felder bleiben.
- `IRQ_SHARE` jetzt auch in RTL8139, NE2000 (nur PCI, 27.12.2026), PCNET (nicht PCNETISA), E100, TULIP,
  RHINE, EPIC, DP83815, NCR8XX und AHCI (vorher nur VirtIO, E1000,
  AIC7XXX, AM53C974, IDE an PCI-Karten und USB). Ihre Interruptroutinen
  fragen zuerst den Status der eigenen Karte und kehren sonst zurück.
  Neue PCI-Treiber immer so.
- Geprüft in QEMU, je an einem IRQ mit UHCI: RTL8139 (auch zu dritt mit
  OHCI und EHCI), PCNET, E100, TULIP, dazu zu dritt mit der RTL8139
  NCR8XX und AHCI als Startplatte (PING, XCOPY vom USB-Stick).
- 86Box P3B-F: RTL8139 und PIIX4-UHCI an IRQ 5, 18 Plätze belegt, Stick
  kopiert, PING, DOS-Box, GUI. RHINE, EPIC und DP83815 mit geteiltem IRQ
  nur am Quelltext geprüft.

## Serielle Anschlüsse (6.8, 26.12.2026)

`kernel/comirq.c` (KTEXT5) bedient COM1 bis COM4, solange ein Programm sie
offen hat. Bis 6.7 fragte `com_io` nur ab: Ein 8250 hält ein einziges Zeichen,
beim Empfang ging daher fast alles verloren.

- Empfang über IRQ 4 (COM1/COM3) bzw. IRQ 3 (COM2/COM4) in einen Ring von
  4 KB je Anschluss (eigenes Kernelsegment, erst beim ersten Öffnen). Ein
  16550A bekommt seine Warteschlange, Interrupt ab 8 Zeichen.
- Die Leitung ist flankengesteuert: `comi_isr` geht erst, wenn beide
  Anschlüsse nichts mehr melden. Freigegeben wird die Leitung am PIC beim
  Öffnen und gesperrt beim letzten Schließen (`pic_mask`).
- Gehört die Leitung einem Treiber (Maus, Netzkarte), kommt
  `FAPI_ERR_INUSE`. Kommt kein Interrupt an, holt der Leser selbst ab.
- `retry` Bit 2 in `DosComCtl` schaltet RTS/CTS ein: RTS fällt, wenn der Ring
  drei viertel voll ist, gesendet wird nur bei CTS. Senden bleibt Abfrage.
- COM5 bis COM9 (USB) laufen weiter über die Seriell-DDI.

Geprüft in QEMU und 86Box (386DX/40, COM2 mit 16450 ohne Warteschlange).
QEMU zeigte die fehlende Freigabe am PIC nicht, 86Box verlor damit vier von
fünf Zeichen. Jetzt: 28.000 Zeichen am Stück bei laufender Anzeige, 9.600
Baud: 2 verloren, 19.200: 9. Ohne Warteschlange hält irgendein Abschnitt mit
gesperrten Interrupts also länger als 1 ms an; Übertragungen mit Prüfsumme
(XMODEM) gleichen das aus. Ein 16550 war in 86Box nicht dabei.

## Wenn ein Laufwerk hängt oder Fehler meldet (6.9, 28.12.2026)

Abgleich mit der Fehlerbehandlung von Linux 6.12 (nur gelesen, nichts
übernommen; Auftrag des Nutzers: „Besonders wichtig, wo es auf Daten
ankommt“). Grundsatz: lange genug warten, dann zurücksetzen und
wiederholen, und jeden Rest als Fehler melden. Was verzögert Geschriebenes
verliert, meldet der Kernel (`docs/KERNEL.md` „Schreibfehler“).

**IDE.SYS**: Lesen und Schreiben warten 30 s (vorher 3 s: eine Platte, die
Sektoren umlagert oder anläuft, galt als kaputt), das Leeren des Caches
60 s. Danach setzt der Treiber den Kanal zurück (SRST), wartet bis 31 s,
stellt alle Geräte daran neu ein und wiederholt. Hilft das nicht, gelten
für den Kanal kurze Fristen. DF (Gerätefehler) zählt als Fehler.
Prüfsummenfehler auf dem Kabel senken das UDMA-Tempo stufenweise (PIIX4 und
Promise ab Ultra100 TX2). Die DMA wird nur noch abgeschaltet, wenn derselbe Auftrag mit
PIO gelingt. **Behoben:** Der Treiber hielt den Busmaster an, bevor er
dessen Status las; das löscht das Bit „läuft noch“, und eine zu kurz
geratene Übertragung galt als gelungen.

**SCSI** (`drivers/scsierr.h`): Fristen wie oben, 30 s je Befehl. BUSY und
voller Befehlspuffer werden bis zu 30 s lang wiederholt. Sense Key 1
(Laufwerk hat selbst berichtigt) ist kein Fehler mehr und steht im DMESG:
häuft es sich, stirbt die Platte. Übertragungen mit weniger Daten als
verlangt gelten bei READ/WRITE als Fehler. NCR8XX.SYS setzt nach einer
Frist den Bus zurück.

- Parität am SCSI-Bus prüfen jetzt auch `NCR8XX`, `AIC7XXX`, `NCR5380` und
  `AIC6360`. `/NOPAR` schaltet das ab (sehr alte Laufwerke ohne Parität).
- `AHA154X.SYS` lehnt eine AHA-1740 im Standardmodus ab, `BUSLOGIC.SYS` die
  BT-445S mit Firmware vor 3.37 und eingeschaltetem BIOS (verfälscht Daten
  über 16 MB).

**AHCI.SYS**: alle Fehlerbits des Anschlusses zählen (vorher nur einer von
acht), DF auch; nach einer Frist COMRESET. Beim Lesen wird die übertragene
Menge geprüft.

Seit 01.01.2027 (6.10; Linux 6.12 `ahci.c`, AHCI 1.3, nur gelesen):
- Übergabe vom BIOS über BOHC (AHCI ab 1.2, 10.6.3): benutzt das BIOS den
  Controller noch selbst (SMM), setzt es nach der Aufforderung ab; der Treiber
  wartet dafür 50 ms, mit gesetztem BB 2 s. Linux macht das nicht.
- Steht BSY oder DRQ nach dem Zurücksetzen noch, löscht CLO es, wenn der
  Controller das kann; der VIA VT8251 gilt schon mit der Signatur als fertig.
- JMicron und ULi M5288 melden IFS bei gewöhnlichen Fehlern: zählt dort nicht.
- JMB361 hat nur einen Anschluss, Marvell 6121/6145 zwei bzw. vier (dahinter
  liegt PATA). Nennt ein Controller vor 1.3 keine oder zu viele Anschlüsse,
  gilt ihre Zahl aus CAP.
- Leere Anschlüsse wartet der Treiber gemeinsam ab (100 ms) statt einzeln:
  VMware meldet 30, der Start dauerte dort 3 s länger.
- Bewusst nicht übernommen: Intel PCS (PCI 92h), Umschalten der JMicron-
  Funktionen, Controller in der Klasse RAID (Zugriff an der RAID-Verwaltung
  vorbei), Reset des ganzen Controllers.

**Platten ohne DMA** (IDE.SYS, seit 01.01.2027, `drivers/chip/atabad.h`):
einige alte WD Caviar (AC11000H bis AC33100H) und Flash-Karten melden DMA,
übertragen damit aber falsch oder hängen. Der Treiber erkennt sie am Modell
(Liste aus Linux 6.12), meldet es beim Start und nimmt PIO, auch mit `/DMA`.

Geprüft in QEMU: AHCI unverändert, dazu ein Testbau mit erzwungenen
Sonderwegen und je 15 Lese- und Schreibfehlern; IDE mit einer Platte, die sich
WDC AC31600H nennt. Die Chips und Platten selbst hat kein Emulator: Wirkung auf
echter Hardware ungeprüft.

**Chipsätze** (IDE.SYS): RZ1000/RZ1001 ohne Vorauslesen (verfälscht sonst
Daten), VIA 686A/B und 8231 mit berichtigter Busvergabe der Nordbrücke.

**USB-Sticks** (`USBSTOR.SYS`): übertragene Menge und Rest werden geprüft,
Frist 30 s, vier Versuche; nach dem zweiten Übertragungsfehler setzt
`UD_RESET` den Anschluss zurück. Geräte, die den Rest falsch melden,
erkennt der Treiber und wertet ihn dann nicht.

**Disketten** (`kernel/floppy.c`): Bleibt der Controller beim Suchen,
Rückstellen oder Formatieren stehen, wird er zurückgesetzt (vorher ging bis
zum Neustart nichts mehr). 5,25-Zoll-Laufwerke bekommen 500 ms Anlauf, vor
dem Schreiben ruht der Kopf nach einem Spurwechsel.

Geprüft in QEMU: ohne Fehler, mit dauernden und einmaligen Schreibfehlern
(IDE, AHCI, NCR, AM53C974, VIOSCSI, USB), mit 10 s Stillstand (IDE) und mit
einem Testbau von IDE.SYS, der jeden 60. Befehl verschluckt. In 86Box ohne
Fehlerfälle: P3B-F mit IDE, AHA-2944UW, NCR 53C875, BT-958D und AM53C974,
386DX/40 mit AHA-154xC, je 384 Dateien verglichen. Auf dem P3B-F lief dort
auch der Testbau mit verschluckten Befehlen und das Schreiben auf Diskette.
Nicht prüfbar mit
Emulatoren und nur nach Datenblatt bzw. Linux: Parität, RZ1000, VIA,
BT-445S, AHA-1740 im Standardmodus, Reset nach Hänger außer bei IDE, zu
kurze USB-Übertragungen und das Senken des UDMA-Tempos.

## ECC-Speicher (6.8, 26.12.2026)

`DEVICE=ECC.SYS` (`drivers/ecc.c`, Diskette 5) zählt die Speicherfehler,
die der Chipsatz mit ECC-Speicher findet, und die Diagnose zeigt sie auf
der Seite „Speicher“ (Wunsch des Nutzers). Nützlich auf alter Hardware:
häufen sich berichtigte Fehler in einer Bank, stirbt der Riegel.

- Chipsätze: Intel 440BX und 440GX (PCI 8086:7190, 7192, 71A0, 71A2).
  Register nach dem Datenblatt 290633, gegengelesen mit Linux
  `i82443bxgx_edac.c`: Betriebsart in NBXCFG (50h, Bit 8:7), Adresse in
  EAP (80h), Bank in ERRSTS (91h).
- Der Chipsatz merkt sich nur den ersten Fehler, bis Software ihn löscht.
  Der Treiber sieht daher jede Sekunde nach (`DH_POLL`); mehrere Fehler
  in derselben Sekunde zählen als einer. Kosten: zwei PCI-Lesezugriffe je
  Sekunde und rund 2,3 KB.
- Ist ECC aus oder fehlen ECC-Riegel, lädt er nicht.
  **Das BIOS des P3B-F hat ECC in der Vorgabe aus**: Advanced, Chip
  Configuration, ganz unten „Data Integrity Mode“ auf ECC.
- Fehler aus dem Speichertest des BIOS werden beim Laden verworfen. Der
  1., 2., 4., 8. … Fehler steht mit Adresse und Bank im Protokoll (DMESG).
- Abfrage für Programme: `DosDevIOCtl`, `ECC_QUERY`, `struct fapi_ecc`
  (`include/fapi_abi.h`). Treiber für andere Chipsätze nehmen dieselbe
  Struktur.
- Eine Bank ist eine Seite eines Riegels, meist gehören 0/1 zum ersten,
  2/3 zum zweiten Steckplatz und so weiter.
- SETUP probiert den Treiber wie eine ISA-Karte und trägt ihn nur ein,
  wenn ECC an ist.

**Nicht berichtigbare Fehler halten das System an** (6.9, 28.12.2026).
Das Programm hat dann falsche Daten gelesen, und die sollen nicht auf die
Platte gelangen. Der Chipsatz meldet den Fehler über SERR# sofort als NMI
(ERRCMD 90h Bit 1, PCI-Befehlsregister Bit 8, Port 61h Bit 2). Der Kernel
fragt den Treiber (`DH_MEMERR`, `nmi_hit` in `kernel/net.c`) und zeigt
„KERNEL PANIC: Speicherfehler (ECC), Adresse …, Bank …“, ohne den
Platten-Cache zu schreiben. Was noch im Cache stand, geht verloren, das
Dateisystem prüft der nächste Start. Kommt der NMI nicht an, hält der
Nachlauf spätestens nach einer Sekunde an. Arbeitet gerade
der Plattentreiber, fehlt danach der Eintrag in `PANIC.LOG`. Bei der Betriebsart „nur
erkennen“ gilt jeder Fehler als nicht berichtigt.

- `/NOHALT` zählt nur, wie bisher (so auch die Vorgabe von Linux).
- Eine Bank mit 10, 100, 1.000 … Fehlern steht als Warnung im Protokoll:
  Riegel tauschen.
- Ein NMI ohne Treiber: SERR# und IOCHK# (Port 61h Bit 7/6) halten mit
  dieser Ursache an. Ein NMI ohne erkennbare Ursache (Taster, VM) beendet
  seitdem kein Programm mehr, es läuft alles weiter.

Geprüft in 86Box auf dem P3B-F mit einem dafür geänderten 86Box, das jeden
40. Fehler als Mehrbitfehler meldet, einmal mit NMI und einmal ohne
(Nachlauf), während XCOPY schrieb; dazu `/NOHALT`. NMI ohne Ursache mit
QEMU (`nmi` im Monitor). Auf Maschinen ohne ECC-Chipsatz bleibt es bei
der Meldung über Port 61h, die kein Emulator auslöst.

Zählen und Anzeige (6.8) geprüft in 86Box (master vom 26.12.2026, P3B-F, 128 MB, `mem_ecc = 1`,
`mem_ecc_rate = 1200` im Abschnitt `[Machine]`): Anzahl, Adresse und
Verteilung auf die Bänke stimmen mit der nachgerechneten Zufallsfolge von
86Box überein; Entladen, Laden, `SETUP /HW`, englische Fassung. QEMU (kein
ECC-Chipsatz): kein Abschnitt. Nicht
berichtigbare Fehler bildet 86Box nicht nach; ihre Zählung ist mit einem
dafür geänderten 86Box geprüft (ungerade Bänke melden Mehrbitfehler).
