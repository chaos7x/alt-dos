# USB in AT-DOS 6.7

Stand 25.12.2026. Wunsch des Nutzers (18.12.2026): Hubs, USB-Tastatur
und -Maus, OHCI und EHCI für 6.7, über eine stabile USB-DDI wie bei den
anderen Treiberklassen (`docs/DDI.md`). Bis 6.6 war `UHCI.SYS` Host
und Massenspeicher in einem (`docs/TREIBER.md` „USB-Sticks“).

## Aufbau (wie OS/2)

| Datei | OS/2-Gegenstück | Aufgabe |
|---|---|---|
| `USBD.SYS` | USBD.SYS | USB-Kern: Ein-/Ausstecken an Root-Hub und Hubs, Adressen, Deskriptoren, Umschaltbits, Zuteilung an Klassentreiber; bedient Hubs selbst |
| `UHCI.SYS` | USBUHCD.SYS | Host-Treiber UHCI (Intel PIIX3/PIIX4/ICH, VIA auch als PCI-Karte VT83C572) |
| `OHCI.SYS` | USBOHCD.SYS | Host-Treiber OHCI (SiS, ALi, OPTi, NEC, Apple) |
| `EHCI.SYS` | USBEHCD.SYS | Host-Treiber USB 2.0, gibt Full/Low-Speed an den Begleiter (UHCI/OHCI) ab |
| `XHCI.SYS` | USBXHCD.SYS | Host-Treiber USB 3 (6.10, 31.12.2026), bedient jedes Tempo selbst, ohne Begleiter |
| `USBSTOR.SYS` | USBMSD.ADD | Sticks und Platten (Bulk-Only, SCSI), bis 4 Einheiten |
| `USBHID.SYS` | USBHID.SYS + USBKBD/USBMOUSE | Tastatur im Boot-Protokoll, Maus mit Rad |
| `USBSER.SYS` | USBCOM.SYS | USB-seriell-Adapter mit FTDI-Chip als COM5 aufwärts, bis 4 (23.12.2026) |
| `USBPRINT.SYS` | USBPRT.SYS | USB-Drucker (Druckerklasse) als LPT1–LPT3, bis 2 (6.9, 28.12.2026) |

    DEVICE=USBD.SYS
    DEVICE=XHCI.SYS
    DEVICE=EHCI.SYS          (vor den Begleitern)
    DEVICE=UHCI.SYS          bzw. OHCI.SYS, beide gehen auch zusammen
    DEVICE=USBSTOR.SYS
    DEVICE=USBHID.SYS
    DEVICE=USBSER.SYS
    DEVICE=USBPRINT.SYS

Alle Host-Treiber kennen `/NOIRQ` (Abfragebetrieb). Wer bisher nur
`DEVICE=UHCI.SYS` hatte, braucht `USBD.SYS` davor und `USBSTOR.SYS`
dahinter (UHCI.SYS meldet sonst „USBD.SYS fehlt“). Alle liegen
auf Diskette 5 (`HDSYS5`), nur `XHCI.SYS` auf 8 (`HDSYS8`), Einträge in `tools/treiber.def` (Klasse USB). Größen: USBD 8,1 KB, UHCI 6,8 KB, OHCI 8,0 KB, EHCI 9,2 KB, XHCI 15 KB
(dazu 32 KB Arbeitsspeicher, bei Controllern mit großen Einträgen 60 KB),
USBSTOR 4,3 KB, USBHID 3,2 KB,
USBSER 3,3 KB (dazu 12 KB Puffer).

**SETUP trägt die Treiber selbst ein** (Entscheidung des Nutzers,
25.12.2026: „Ja, automatisch“), beim Einrichten, Aktualisieren und mit
`SETUP /HW`: den Host-Treiber, dessen PCI-Klasse passt (UHCI 0C0300h,
OHCI 0C0310h, EHCI 0C0320h, xHCI 0C0330h), dazu `USBD.SYS`, `USBSTOR.SYS` und
`USBHID.SYS` (Erkennung `USB` in `tools/treiber.def`); `USBSER.SYS`
steht nur als REM-Zeile dabei. Ohne USB-Controller kommt nichts davon in
die CONFIG.SYS. Wird eine USB-Karte später eingebaut, bietet AT-DOS die
Treiber seit 6.9 beim nächsten Start an und lädt sie gleich (`NEWHW.EXE`,
`docs/FUNKTIONEN.md` „Neue PCI-Karten beim Start“). Dabei behoben: SETUP schnitt die sechsstelligen
PCI-Klassen auf 16 Bit ab und erkannte USB-Controller daher nie.

## USB-DDI 1.0 (`include/usbddi.h`)

Die Treiber verbinden sich über IDC (neu im Kernel, `kernel/net.c`):
`DH_IDCREG` (44) meldet einen Namen mit Einsprung an, `DH_ATTACHDD`
(45) liefert ihn einem anderen Treiber (`struct idc_ent` ip/cs/ds).
USBD meldet sich als `USBD$   `. Ein Aufruf ist fern mit DS = Daten des
Gerufenen, ES:BX = `struct usb_call` (fn, hc, port, arg, res, p),
Ergebnis in AX. Jede Struktur hat vorn `version`/`size`, Neues nur
hinten, nur 16-Bit-Felder und `unsigned long` (286-tauglich, Regeln aus
`docs/DDI.md`).

- Host-Treiber -> USBD: `UD_HCREG` (Controller mit Einsprung,
  Anschlusszahl, Art, Tempo), `UD_HCRESET` (nach dem Aufwachen).
- USBD -> Host-Treiber: `HC_XFER` (Auftrag `struct usb_req`),
  `HC_CANCEL`, `HC_PORT` (`PO_GET/RESET/DISABLE/CLRCHG` -> `UP_*`),
  `HC_POLL` (ohne IRQ: fertige Dauerauftraege melden).
- Klassentreiber -> USBD: `UD_CLREG` (Klasse/Unterklasse/Protokoll bzw.
  Hersteller/Produkt, FFh = jede), `UD_XFER`, `UD_CANCEL`, `UD_SCAN`
  (Anschlüsse jetzt prüfen), `UD_PORTOFF` (EJECT), `UD_RELEASE`, `UD_RESET`,
  `UD_INFO`.
- USBD -> Klassentreiber: `CL_ATTACH` (`struct usb_dev`, 0 = genommen),
  `CL_DETACH`.
- Programm -> USBD (seit 25.12.2026): `DosDevIOCtl` an `USBD.SYS` mit
  `UQ_LIST` und `struct usb_item` nennt je Nummer eine Schnittstelle der
  gesteckten Geräte (Klasse, Kennung, ob ein Treiber sie bedient);
  bei einem laufenden Gerät fehlen Schnittstellen ohne Treiber, etwa die
  Sondertasten einer Tastatur;
  `FAPI_ERR_NOTREADY` hinter der letzten. So füllt DEVMGR seine Liste.

Steuer- und Massenaufträge sind synchron (der Aufruf kehrt fertig
zurück), Interrupt-Aufträge (`UT_INTR`) sind Daueraufträge: der
Host-Treiber ruft je Bericht die Fertigmeldung (`usb_req.done`) im
Interrupt und stellt den Auftrag neu, bis `UD_CANCEL`. Ergebnisse
`US_*`; `UF_NOSLEEP` für Aufrufe, die nicht schlafen dürfen (ein
belegter Controller meldet dann `US_BUSY`).

Drei Zusammenhänge: Aufgabe (Treiberauftrag, INIT – darf schlafen),
Nachlauf (`DH_POLL` 46, jeder Takt auf dem Stapel des Netz-Nachlaufs,
darf nicht schlafen: Ein-/Ausstecken, Tastenwiederholung, LEDs) und
Interrupt (Fertigmeldungen, IF aus).

Tastatur: `DH_KBDEVENT` (47) reicht Scancodes Satz 1 (E0h-Vorsatz im
oberen Byte) an `kbd_irq` – Belegung, Sitzungswechsel, Strg+Alt+Entf und
die Boxen (INT 9) laufen unverändert; Rückgabe sind die LEDs und die
Wiederholrate. Maus über die vorhandenen `DH_MOUREG`/`DH_MOUEVENT`.

## Einzelheiten

- **Anschlüsse** (USBD): Zustände leer -> Entprellen 100 ms -> Reset ->
  Gerät/Fehler/aus. Root-Hub über `HC_PORT`, Hubs über ihren
  Interrupt-Endpunkt (Wechselbits); meldet er nichts, sieht USBD reihum
  je Durchgang an einem Anschluss nach (jeder etwa alle 2 s, Frist 20 ms statt
  0,5 s, seit 01.01.2027: der Nachlauf hält solange das System an, und die Hubs von
  VMware Fusion antworten gut 2 s nach dem Anmelden eine Weile nicht, die
  Tastatur stand nach dem Start 0,5 bis 2,5 s). Abgezogen: rekursiv
  mit allem dahinter, `CL_DETACH` an den Klassentreiber, dmesg „USB:
  abgezogen, Bus n, Anschluß m“. Bis 4 Hubs, 16 Geräte, 6 Busse.
- **UHCI**: Rahmenliste, jeder 8. Rahmen läuft durch 8 Interrupt-QHs (die
  letzten beiden in jedem Rahmen, für Daueraufträge mit `interval` = 1),
  dahinter der Async-QH für den laufenden Steuer-/Massenauftrag. LEGSUP
  wie bisher (BIOS-Nachbildung aus).
- **OHCI** (eigener Code nach OpenHCI 1.0a): Register über
  `DH_PHYSMAP`, HCCA, je ein Steuer- und Massen-ED, der für jeden Auftrag
  neu beschrieben wird; jeder 4. Rahmen 8 Interrupt-EDs mit zwei
  wechselnden TDs (die letzten beiden in jedem Rahmen, wie UHCI; seit
  23.12.2026 mit Rounding, vorher ging der Inhalt kurzer Pakete
  verloren). Kurze Pakete der Massenaufträge wie bei Linux: TD ohne Rounding ->
  Data Underrun hält den ED an und gilt als kurzes Paket. Vom BIOS (SMM)
  über OCR übernommen.
- **EHCI** (eigener Code nach EHCI 1.0): Übernahme vom BIOS über
  USBLEGSUP, `CONFIGFLAG` = 1; Low-Speed sofort, Full-Speed nach dem
  Reset (PE bleibt aus) an den Begleiter (Port Owner, `UP_OTHER`); nach
  dem Abziehen fällt der Anschluss von selbst an EHCI zurück. Async-QH
  wird je Auftrag bei angehaltener Async-Liste beschrieben; qTDs bis
  16 KB, „Alternate Next“ auf einen leeren qTD beendet kurze Pakete.
  Interrupt-QHs in Mikrorahmen 0 jedes 8. Rahmens.
- **xHCI** (6.10, 31.12.2026, eigener Code nach xHCI 1.1, Kern
  `drivers/chip/xhci.h`): je Endpunkt ein Ring, ein Befehls- und ein
  Ereignisring. Übernahme vom BIOS über USBLEGSUP (wartet bis zu einer
  Sekunde, dann ohne Antwort). Der Controller vergibt die Adressen selbst und
  führt Endpunkte und Umschaltbits; der Kern liest dafür SET_CONFIGURATION,
  SET_INTERFACE und CLEAR_FEATURE mit und richtet einen Endpunkt beim ersten
  Auftrag ein. Bis 14 Geräte je Controller, zwei Controller. Speicher, den der
  Controller für sich verlangt (Scratchpad), kommt seitenweise.
- **Gemeinsame Kerne** (6.9, 28.12.2026, `docs/TREIBERKERN.md`): Was den
  Controller angeht, steht in `drivers/chip/uhci.h`, `ohci.h` und `ehci.h`,
  gemeinsam mit der 7.x, der Rest der drei Treiber in `drivers/usbhost.h`.
  EHCI hat seitdem je Endpunkt eine bleibende Warteschlange, und die
  Async-Liste läuft durch, solange etwas zu tun ist (nach einer halben
  Sekunde Ruhe hält sie an). Full- und Low-Speed-Geräte hinter einem
  USB-2.0-Hub gehen über dessen Umsetzer (Split): USBD nennt in `tt_hub` und
  `tt_port` den nächsten High-Speed-Hub und seinen Anschluss (ab 0).
  **Dieser Weg ist ungeprüft**, weder QEMU noch 86Box haben einen
  USB-2.0-Hub. `USBHID.SYS` liest Berichte mit `chip/hid.h` und nimmt auch
  Mäuse ohne Boot-Protokoll (Funkempfänger), `USBSTOR.SYS` packt Befehle mit
  `chip/bot.h`.
- **USBSTOR**: wie der alte Massenspeicherteil von UHCI.SYS (Buchstaben
  bei Bedarf, EJECT, `DRV_BS_HOTPLUG`), Geräte kommen über `CL_ATTACH`.
- **USBSTOR an Geräten, die nicht antworten** (6.10, 02.01.2027): In VMware
  Fusion stand der Start mit einer USB-SSD, und was danach kam, war
  langsam. Der Treiber wartete je Versuch 5 s und fing bei jeder Abfrage
  des Mediums von vorn an. Jetzt fragt er zuerst INQUIRY wie Windows und
  Linux; bleibt die Antwort zweimal aus (dazwischen Port-Reset), gilt das
  Gerät bis zum Abziehen als stumm und kostet höchstens rund 12 s, einmal. Die
  Meldung nennt den Befehl und den Schritt (1 Befehl, 2 Daten, 3 Antwort):
  `antwortet nicht (Befehl 12h, Schritt 2), ausgelassen`.
  Den Schreibschutz liest er mit MODE SENSE(6), Seite 3Fh, 192 Byte; mit
  4 Byte bleiben manche Brücken hängen. Hängt das Gerät auch dabei, wird es
  zurückgesetzt und nie wieder danach gefragt. Sektoren zu 4096 Byte gehen
  nicht, das steht dann im Startprotokoll.
- **Laufwerke mit UAS** (6.10, 02.01.2027): Solche Brücken (gemeldet:
  2109:0715) haben zwei Fassungen der Schnittstelle, 0 Bulk-Only und 1 UAS.
  In VMware Fusion stellt macOS sie auf UAS, bevor die VM sie bekommt. Ohne
  SET_INTERFACE lehnt Fusion den ersten Befehl ab („invalid pipe“), mit ihm
  nimmt die Brücke ihn trotzdem nicht an. Gemessen in Fusion 26.5 an einer
  Platte mit dieser Brücke: nach dem ersten Reset keine Antwort, nach dem
  zweiten und 0,2 s Pause antwortet sie, wenn kein SET_INTERFACE folgt. Mit
  SET_INTERFACE 0 nach jedem Reset (Build 3623) blieb sie in allen sechs
  Versuchen stumm. Ein Weg ging auch mit: vorher Konfiguration 0. Deshalb
  wählt USBD Fassung 0 nur beim Anmelden ausdrücklich, nach `UD_RESET` nicht
  (der Reset stellt sie ohnehin ein). USBSTOR setzt ein Laufwerk mit mehreren
  Fassungen vor dem ersten Befehl zurück und wartet 0,3 s (`prepare`).
  Antwortet es nicht in 2 s, folgen ein weiterer Reset mit 0,3 s und einer mit
  Konfiguration 0, 1 und Fassung 0 (`URF_ALT`) mit 1 s Pause (`silent`). Dieser
  Ablauf ist an der Brücke selbst noch nicht bestätigt.
  Nachgestellt in QEMU mit XHCI und EHCI: `stumm.sh uas` und `uas2`.
- **Panik beim Start mit USB-Speicher** (6.10, 02.01.2027): Verschwand ein
  Stick oder eine SSD, während der Kernel die Laufwerke sucht, lief
  `hot_drop` über die Dateitabelle, die es noch nicht gab (#GP im Kernel,
  0700:8769). Das galt für jeden USB-Speicher, auch für gewöhnliche Sticks.
  Die Tabelle kommt jetzt vor den Sticks, ebenso das Absturzprotokoll
  (`docs/KERNEL.md`).
- **USBHID**: SET_PROTOCOL Boot, SET_IDLE 0; Tastatur-Berichte werden
  gegen den letzten verglichen (Umschalttasten, losgelassen, neu
  gedrückt, Pause als E1-Folge), Wiederholung im Nachlauf nach der
  eingestellten Rate (Verzögerung 250–1000 ms), LEDs per SET_REPORT.
  Maus: Tasten 1–3, dx/dy und Rad an `DH_MOUEVENT2`; meldet sich beim
  ersten Gerät mit `DH_MOUREG` an. Seit 6.8 (26.12.2026) liest der Treiber
  die Berichtsbeschreibung der Maus und sucht Tasten, X, Y und Rad darin
  (auch 12 oder 16 Bit breit, mit Berichtsnummer); versteht er sie nicht,
  bleibt es beim Boot-Protokoll ohne Rad.
- **USBSER** (23.12.2026, erster Treiber der Seriell-DDI,
  `docs/DDI.md`): FTDI-Chips (Hersteller 0403h: FT232, FT2232, FT4232,
  FT-X), jeder Anschluss des Chips ein COM-Name. Nach dem Stecken 9600
  8N1, DTR und RTS an, keine Flusssteuerung; einstellen mit `MODE
  COM5:115200,N,8,1`. Teiler nach AN232B-05 (3 MHz in Achteln), 7 oder 8
  Datenbits, ab 184 Baud bis 3 MBaud (MODE bis 115200) – was der Chip
  nicht kann, lehnt MODE ab. Empfang als Dauerauftrag mit `interval` = 1
  am Massen-Endpunkt, also auch, wenn gerade niemand liest: die ersten
  zwei Bytes jedes Pakets sind MSR und LSR, der Rest kommt in einen Ring
  von 2 KB je Anschluss; läuft er über, geht der Rest verloren und LSR
  Bit 1 meldet es. Senden je Aufruf bis 512 Byte als Massenauftrag.
  Abziehen gibt den Namen frei, offene Programme bekommen beim Lesen 0
  Bytes, beim Schreiben „nicht bereit“. Nicht in der DOS-Box (die kennt
  nur Ports, COM1–4).

- **USBPRINT** (6.9, 28.12.2026, erster Treiber der Drucker-DDI,
  `docs/DDI.md` „Druckeranschlüsse“): Geräte der Klasse 7/1 mit Protokoll
  1 oder 2 (nur Senden, Senden und Empfangen); 1284.4 und IPP über USB
  nicht. Der Drucker wird der erste LPT ohne Parallelanschluss und ohne
  Umleitung, mit `/LPT1` bis `/LPT3` genau dieser (geht dann einem
  Parallelanschluss vor). Alles, was auf LPTn druckt, kommt an: `COPY`,
  PRINT, die Oberfläche und INT 17h in der DOS-Box. **Der Drucker muss
  PCL, PostScript oder reinen Text verstehen** – die Kennung (`CMD:`)
  steht in DMESG, fehlt beides, warnt der Treiber. Reine
  Windows-Drucker (GDI) gehen nicht.
  Puffer 4 KB je Drucker. Die Aufträge beginnen mit einem Paket und
  wachsen, solange der Drucker schnell genug abnimmt; nimmt er nichts
  (Papier, rechnet), bleibt der Rest stehen und der Nachlauf fragt zweimal
  je Sekunde mit einem Paket nach. Nach 30 s ohne Fortschritt meldet der
  Kernel dem Programm „nicht bereit“; „kein Papier“ (GET_PORT_STATUS)
  steht in DMESG. Bis zu 4 KB des abgebrochenen Auftrags druckt er noch.
- **Frist und Zählung** (6.9, 28.12.2026): Die Frist eines Massenauftrags
  gilt an UHCI und OHCI ab dem letzten fertigen Paket, nicht ab Beginn.
  Läuft sie ab, hält der Host-Treiber die Schlange an, lässt das laufende
  Paket ausklingen und meldet in `actual` genau, was angekommen ist (EHCI
  aus dem Overlay des QH) – sonst käme der Rest eines Drucks doppelt.
  In einer VM mit durchgereichtem Drucker bleibt ein Rest Unschärfe,
  wenn er mitten in einem großen Auftrag stockt (der Emulator schickt
  Pakete im Voraus).

- Merker je Hub-Anschluss (`C_PORT_*`): USBD löscht alle fünf. Bis
  24.12.2026 blieben `C_PORT_ENABLE` und `C_PORT_SUSPEND` stehen, wenn
  sich sonst nichts geändert hatte; der Hub meldete sich dann bei jeder
  Abfrage, und der Rechner war im Leerlauf ausgelastet (gefunden im
  Gesamttest der 6.7, QEMU mit UHCI, Hub, Tastatur und Maus: 88 % Last
  vorher, unter 5 % danach; OHCI ebenso geprüft; P3B-F in 86Box: UHCI
  ohne Geräte startet wie vorher – 86Box bildet keine USB-Hubs nach).

- **Geteilter IRQ** (25.12.2026): „UHCI.SYS: IRQ belegt, Abfragebetrieb“
  kam auf dem P3B-F des Nutzers, weil das BIOS dem USB-Controller und der
  RTL8139 denselben IRQ gibt und `RTL8139.SYS` ihn allein beanspruchte.
  USB lief dann trotzdem, nur ohne Interrupt. Jetzt melden alle
  PCI-Treiber ihren IRQ mit `IRQ_SHARE` an (`docs/TREIBER.md`
  „Treiberplätze und geteilte IRQs“). Die Meldung bleibt richtig, wenn
  eine ISA-Karte auf dem IRQ sitzt oder schon drei Treiber daran hängen.

## USB-DDI 1.1 (6.10): Controller, die Adressen selbst vergeben

Rückwärtsverträglich: `USB_DDI_VER` bleibt 0100h (die Treiber prüfen auf
Gleichheit), alte Host- und Klassentreiber laufen unverändert.

- `USB_SUPER` (3) als Tempo, `UP_SUPER` im Anschlusszustand, `burst` in
  `struct usb_req` (Pakete je Zug aus dem Begleitdeskriptor, setzt USBD).
- Ein Host-Treiber mit `HCS_OPEN` in `speeds` bekommt statt SET_ADDRESS den
  Aufruf `HC_OPEN` (`struct usb_hcdev`: Tempo, Root-Anschluss, Weg über die
  Hubs, Umsetzer) und nennt die Adresse; `HC_CLOSE` beim Abziehen, `HC_HUB`,
  wenn das Gerät ein Hub ist. `UD_RESET` schließt und öffnet neu.
- USBD verwaltet die Anschlüsse aller Root-Hubs in einem gemeinsamen Vorrat
  von 64 (vorher 8 je Controller; xHCI hat bis zu 30 und mehr).
- Hubs nach USB 3 (Deskriptor 2Ah, SET_HUB_DEPTH, andere Bits im
  Anschlusszustand) sind eingebaut, aber **ungeprüft**, kein Emulator hat
  einen.

## Nicht unterstützt

- Isochrone Übertragungen (USB-Audio, Kameras), Sondertasten
  der Tastatur, USB-seriell mit anderen Chips
  (CP210x, CH340, PL2303, CDC-ACM).
- Abfrageabstände der Interrupt-Endpunkte: nur 1 ms (zwei Plätze, UHCI
  und OHCI) oder fest (UHCI 8 ms, OHCI 4 ms, EHCI 8 ms).
- Vor `USBHID.SYS` gibt es nur die USB-Tastatur des BIOS („USB Legacy
  Support“): diese Nachbildung endet, sobald ein Host-Treiber den
  Controller übernimmt.

## USB-Tastatur beim Start der Setup-CD

Vom Nutzer gemeldet (27.12.2026, P3B-F mit „USB Legacy Support“): an
„Zum Starten von CD eine Taste drücken“ kam keine Taste an, nach 5 s
startete die Platte. Ursache: das Award-BIOS schaltet A20 über den
Tastaturcontroller (64h <- D1h, 60h <- Wert) und schließt die Folge nicht
mit 64h <- FFh ab. Der UHCI-Controller lässt sie durch und meldet bis zu
ihrem Ende kein USB-Ereignis per SMI (LEGSUP, C0h Bit 6 PSS; UHCI Design
Guide 1.1, 5.2.1) – die Tastaturnachbildung des BIOS steht still, INT 16h
sieht nichts. `boot/cdboot.asm` schickt deshalb vor der Abfrage FFh an 64h
(`kbc_ff`; für den 8042 ein Leerbefehl).

Das reichte nicht, wenn vor der Abfrage schon ein USB-Ereignis kam
(vom Nutzer gemeldet, 27.12.2026 abends: Platten und CD am AHA-2940U,
USB-Tastatur und USB-Maus): die Meldung steht dann während der offenen
Folge an (USBSTS Bit 0, LEGSUP C1h Bit 4), der Chip löst am Ende der Folge
keinen neuen SMI aus, das BIOS holt sie nie ab, und es kommt keine
weitere. `kbc_ff` schaltet deshalb danach über das PCI-BIOS bei jedem
UHCI-Controller, dessen USBSMIEN (C0h Bit 4) das BIOS gesetzt hat, dieses
Bit einmal aus und wieder an; das meldet das Ereignis neu. Tasten, die
schon vorher gedrückt wurden, kommen dadurch auch an.

Danach lud die Setup-CD keine USB-Treiber: im Setup ging eine
USB-Tastatur nur, wo das BIOS sie weiter nachbildet (P3B-F ja, SeaBIOS
nein). Jetzt lädt die CONFIG.SYS der CD `USBD`, `EHCI`, `UHCI`, `OHCI` und
`USBHID` aus `\DISK5\DOS\SYSTEM` (build.sh), seit 6.10 auch `XHCI` aus
`\DISK8\DOS\SYSTEM`. Ohne USB-Controller trägt
SETUP sie nicht ins Ziel ein. Setup-Diskette 1 lädt sie nicht (kein
Platz), dort bleibt es bei der Nachbildung des BIOS.

Geprüft: 86Box P3B-F mit USB-Tastatur (Abfrage, Setup bis zur
Tastaturwahl, ohne Taste Start von der Platte) und mit PS/2-Tastatur;
dort auch mit Platte und CD am AHA-2940U, USB-Maus, Matrox Millennium II
und PRO/100 (IRQ mit der UHCI geteilt): eine Taste genügt, auch bei
bewegter Maus, Setup (Aktualisieren) bis zum Ende und Start des Systems
danach mit USB-Tastatur;
QEMU: Aktualisieren von der CD mit USB-Tastatur (UHCI) und ohne
USB-Controller, CONFIG.SYS des Ziels in beiden Fällen richtig, `fsck.fat`
sauber, Start danach mit USB-Tastatur.

## Prüfung

- QEMU 8.2: UHCI (`piix3-usb-uhci`), OHCI (`pci-ohci`), EHCI
  (`usb-ehci`, und `ich9-usb-ehci1` mit drei `ich9-usb-uhci*` als
  Begleiter). Stick (FAT32, 64 MB): XCOPY von 148 Programmen, `fsck.fat
  -n` sauber, alle 148 gleich – an UHCI, OHCI und EHCI (480 Mbit/s);
  Umstecken, EJECT, Stick hinter einem Hub, `/NOIRQ` mit Tastatur und
  Stick gleichzeitig. Tastatur (Umschalt, Feststell, Wiederholung)
  und Maus über UHCI, OHCI und EHCI (QEMU meldet usb-kbd
  dort als High-Speed). EHCI mit Begleitern: Hub (nur Full-Speed) geht
  an die Begleit-UHCI, Maus dahinter; Stecken im Betrieb (High-Speed
  bleibt bei EHCI, Hub geht an den Begleiter), Abziehen.
  Tempo 4-MB-Datei vom Stick auf C:: EHCI 4,2 s, UHCI 5,9 s.
- Stumme Geräte (02.01.2027, `tests/durchsicht/usb/stumm.sh`, nachgebildete
  SSD in QEMU an XHCI und EHCI): Start bis AUTOEXEC.CMD mit gesundem Gerät
  1,8 s; hängt bei MODE SENSE mit 4 Byte 1,8 s (vorher nach 150 s noch nicht
  fertig), bei jedem MODE SENSE 8 s und danach normal; antwortet nie 11 bis
  14 s, danach ohne Verzögerung; beim Einhängen abgezogen 1,8 s,
  ohne Panik. 86Box P3B-F (UHCI, gewöhnlicher Stick, `box/stick.sh`): 168
  Dateien gleich, `fsck.fat` sauber. VMware Fusion mit der SSD: offen.
- Große Aufträge von `USBSTOR.SYS` (32 KB, 01.01.2027): alle vier
  Host-Treiber in QEMU, UHCI und OHCI in 86Box, Messwerte in
  `docs/OPTIMIERUNG.md` „Plattenaufträge über 8 KB“.
- Gemeinsame Kerne (28.12.2026), alte gegen neue Fassung: QEMU mit UHCI,
  OHCI und EHCI, je auch mit `/NOIRQ`, UHCI und OHCI hinter einem Hub: 10
  Dateien vom Stick, 63 auf den Stick und zurück, alle gleich, `fsck.fat`
  sauber; Umstecken, Tastatur mit Wiederholung, Maus in der Oberfläche. 16 MB
  vom Stick lesen: UHCI 24 s und OHCI 11,5 s wie vorher, EHCI 4,0 statt
  16,6 s. USB-Drucker (nachgebildet, gebremst, drei Störungen mitten im
  Auftrag): 165.538 Byte gleich an allen dreien. 86Box P3B-F: Stick an PIIX4,
  VIA VT83C572 und OPTi 82C861, dieselben Dateien gleich, daneben
  USB-Tastatur und -Maus am Board.
- 86Box (P3B-F, PIIX4-UHCI IRQ 11 bzw. 10): Stick 64 MB an UHCI
  (148 Dateien, fsck sauber, alle gleich, EJECT); USB-Tastatur und
  USB-Maus (beide Low-Speed, ohne PS/2-Tastatur) an UHCI – Tippen mit
  Umschalt-/AltGr-Zeichen, Mauszeiger bewegt sich; PCI-Karte OPTi
  82C861 (OHCI, IRQ 11) mit dem Stick (148 Dateien, fsck sauber, alle
  gleich) neben Tastatur/Maus an der UHCI. 86Box hat kein EHCI.
- PCI-Karten am 486 (28.12.2026, Wunsch des Nutzers für 6.9): VIA VT83C572
  (UHCI, 1106:3038) und OPTi 82C861 (OHCI, 1045:C861) laufen mit
  `UHCI.SYS`/`OHCI.SYS` ohne Änderung. 86Box PVI-486SP3C, 486DX2-66,
  16 MB, Millennium II, AHA-2940U, Karte auf IRQ 10, Treiber der 6.8:
  `SETUP /HW` auf dem eingerichteten System trägt die Treiber ein, nach dem
  Wechsel von der VIA zur OPTi ersetzt es `UHCI.SYS` durch `OHCI.SYS`.
  An beiden Karten Stick (FAT32, 12 Dateien gelesen, 62 geschrieben, alle
  gleich, `fsck.fat` sauber), USB-Tastatur und USB-Maus (Oberfläche). Die
  VIA auch im P3B-F neben der PIIX4-UHCI: Stick an der Karte (alle Dateien
  gleich), Tastatur und Maus am Board. Das BIOS des 486 kennt keine
  USB-Tastatur: hängt nur eine solche am Rechner, dort vorher mit einer
  PS/2-Tastatur „Halt On: All, But Keyboard“ einstellen, sonst bleibt es
  bei „Keyboard error“ stehen.
- xHCI (31.12.2026), nur QEMU 8.2 (`qemu-xhci`, `nec-usb-xhci`), 86Box hat
  keinen; **unter VMware und an echten Controllern noch nicht gelaufen**,
  ebenso Controller mit großen Einträgen (64 Byte) oder Scratchpad und der
  APM-Schlaf. Stick als USB 3, USB 2 (480) und hinter zwei Hubs (12 Mbit/s): 151
  Dateien (10 MB) hin und zurück gleich, `fsck.fat` sauber, mit Interrupt
  und mit `/NOIRQ`; Abziehen mitten im Kopieren und Wiederstecken, EJECT;
  Tastatur und Maus in der Oberfläche, Maus umgesteckt; Drucker
  (`tools/usbprn.py`) 15.502 Byte gleich; neben UHCI und EHCI im selben
  Rechner. Setup-CD nur mit USB-Tastatur am xHCI: FDISK, FORMAT, Einrichten,
  SETUP trägt `XHCI.SYS` ein, Start von der Platte, Geräte-Manager.
  Die geänderten gemeinsamen Teile (USBD, `usbhost.h`): QEMU an UHCI, OHCI
  und EHCI (hinter Hubs, mit Begleitern), 86Box P3B-F: Stick an der PIIX4-UHCI und
  an der OPTi 82C861 (dieselben 151 Dateien gleich, `fsck.fat` sauber),
  daneben USB-Tastatur und -Maus.
- SETUP und geteilter IRQ (25.12.2026): QEMU (Setup-CD mit UHCI, mit
  OHCI+EHCI und ohne USB; Start danach mit 18 Treibern, Stick kopiert,
  Dateien gleich); 86Box P3B-F mit AHA-2940U, Trio3D/2X, SB16 und
  RTL8139 am selben IRQ wie die UHCI: `SETUP /HW`, danach 18 Treiber und
  Module geladen, Stick kopiert (Dateien gleich), PING, DOS-Box, GUI.
- USB-Drucker (28.12.2026): nur in QEMU, dort als nachgebildeter Drucker
  über `usb-redir` (`tools/usbprn.py`, 86Box hat keinen USB-Drucker); **an
  einem echten Drucker noch nicht gelaufen**. UHCI, OHCI und EHCI:
  60.014 Byte mit gedrosseltem Drucker und zwei Störungen mitten im
  Auftrag gleich, „kein Papier“, Abbruch nach der Frist, Abziehen und
  Wiederstecken; UHCI dazu PRINT, `MODE LPT1` und `COPY` in der DOS-Box.
  QEMU 8.2 selbst bricht am OHCI gelegentlich mit
  `usb_cancel_packet: Assertion` ab, wenn ein Auftrag im selben Moment
  fertig wird, in dem er abläuft (Fehler im Emulator).
- Host-Treiber mit Frist ab dem letzten Paket (28.12.2026): Stick an UHCI,
  OHCI und EHCI in QEMU und an PIIX4-UHCI und OPTi-OHCI in 86Box (P3B-F,
  32 MB): je 193 Programme vom Stick und auf ihn kopiert, alle gleich,
  `fsck.fat` sauber.
- USB-seriell (23.12.2026): nur in QEMU (`usb-serial`), 86Box hat keinen
  solchen Adapter, an echter Hardware noch nicht gelaufen. UHCI und OHCI:
  20.000 zufällige Bytes in beide Richtungen gleich (`COPY /B`), MODE mit
  19200,E,7,2 und 115200,N,8,1, 110 Baud abgelehnt, Abziehen im Lesen,
  Wiederstecken (wieder COM5), zwei Adapter neben USB-Tastatur und
  -Maus (UHCI dabei hinter einem Hub). An EHCI allein kommt der Adapter
  nicht (12 Mbit/s). Die geänderten Host-Treiber in 86Box (P3B-F, 16 MB):
  Tastatur und Maus je einmal an PIIX4-UHCI und an der OPTi-OHCI-Karte.
