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
- **Dasselbe in der 7.x** (02.01.2027): Dort wartet der Start höchstens 2 s
  auf Sticks (15 s, wenn das Startlaufwerk fehlt), ein stummes Gerät hält
  ihn nicht an. Den Schreibschutz fragte aber auch sie mit 4 Byte ab, danach
  war eine solche SSD nicht lesbar; an USB jetzt ebenfalls 192 Byte
  (`kernel7/drivers/scsihost.c`), geprüft in QEMU mit `fakestick.py`.
  SET_INTERFACE 0 schickt die 7.x ebenso (`kernel7/drivers/usb.c`).
