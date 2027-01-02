# Ein Kartenkern für 5.x, 6.x und 7.x

Stand 28.12.2026: **Umbau freigegeben** (Entscheidungen des Nutzers,
27.12.2026: „Netzkarten und Controller“; 28.12.2026: „Netz, USB und Ton“ und
IDE samt ATAPI „als Letztes“, 6.9 und 7.x so weit wie möglich gemeinsam). Fertig: die
Netzkarten RTL8139, NE2000 und PRO/100 und die Controller BusLogic,
AHA-154x, NCR 53C8xx und AIC-7xxx, seit 28.12.2026 auf der 6.9 auch USB,
seit 29.12.2026 Ton, die übrigen Netzkarten und IDE samt ATAPI, siehe „Stand“. Anlass: der Nutzer möchte eine
Treiberschnittstelle für alle drei Linien und ist bereit, 5.x und 6.x
dafür zu ändern, solange der Weg von 7.x zurück nach 6.x und 5.x offen
bleibt. Die Schnittstellen selbst beschreibt `docs/DDI.md`.

## Kurzfassung

- Geteilt wird der **Quelltext des Kartenkerns**, nicht die fertige
  Treiberdatei. Ein Kern kennt die Karte: Register, Ringe, Rahmen,
  Befehle. Um ihn herum liegt je Linie eine **Hülle**: Karte suchen,
  Speicher und Interrupt holen, beim Kernel anmelden, Meldungen ausgeben.
- Die Schnittstelle Treiber <-> Kernel der 5.x und 6.x (`DRV_*`, `DH_*`,
  `include/net.h`) **bleibt, wie sie ist**. Vorhandene Treiber laufen
  weiter, umgebaut wird je Karte und nur im Inneren.
- Umgebaut wird Karte für Karte, jede mit Vergleich zur vorigen Fassung.
  IDE kam zuletzt.

## Stand

| Karte | Kern | Hülle | geprüft (27.12.2026) |
|---|---|---|---|
| Realtek RTL8139 | `chip/rtl8139.h` | 6.x | QEMU, 86Box P3B-F (RTL8139C+) |
| NE1000/NE2000, RTL8029 | `chip/ne2000.h` | 6.x, 5.x (dieselbe Datei) | QEMU (ISA, PCI, `/NOIRQ`), 86Box 386DX/40 (NE2000, NE1000), P3B-F (RTL8029), 286 mit 5.x (mr286) |
| Intel PRO/100 | `chip/e100.h` | 6.x | QEMU (82557B), 86Box P3B-F (82558) |
| AMD PCnet (PCI, ISA, VLB) | `chip/pcnet.h` | 6.9 (`nethull.h`), 7.x (`netcard.h`) | QEMU (Am79C970A), 86Box P3B-F (PCnet-PCI, FAST+), 386DX/40 (PCnet-ISA, PCnet-32 VLB), 29.12.2026 |
| DEC Tulip | `chip/tulip.h` | 6.9 (`nethull.h`), 7.x (`netcard.h`) | QEMU (21143), 86Box P3B-F (21143, 21040); den 21140 hat 86Box hier nicht angenommen |
| VIA Rhine I bis III | `chip/rhine.h` | 6.9 (`nethull.h`), 7.x (`netcard.h`) | 86Box P3B-F (VT86C100A, VT6102, VT6105) |
| SMC EPIC/100, NatSemi DP83815 | `chip/epic.h`, `chip/dp83815.h` | 6.9 (`nethull.h`), 7.x (`netcard.h`) | 86Box P3B-F |
| Intel PRO/1000, 82574L | `chip/e1000.h` | 6.9 (`nethull.h`), 7.x (`netcard.h`) | QEMU (82540EM, auch `/NOIRQ`; 82574L); 6.10 (01.01.2027) mit `memx`/`physx`/`nx` (bis 120 Empfangspuffer in bis zu vier weiteren Stücken), `E1K_ITR`, RDT erst nach einem Viertel des Rings, 64 Sendepuffern in `memt`/`physt` (`tx`), gesammeltem Senden (`cork`, `e1k_push`) und `inl` (kein Maskieren je Interrupt, wenn die Hülle gleich in der Interruptroutine abholt), in der 7.x noch zu übernehmen |
| VMware VMXNET3 | `chip/vmxnet3.h` | 6.10 (`nethull.h`, 01.01.2027); nicht 5.x (Register nur im Speicher); 7.x seit 02.01.2027 | QEMU (`-device vmxnet3`, auch `/NOIRQ`, geteilter Interrupt); 86Box hat keine; VMware Fusion (Build 3578) |
| 3Com 3C509B, 3C589 (PC Card, `el3_pcfind`/`el3_pcon`, bisher nur 6.9) | `chip/el3.h` | 6.9 (`nethullp.h`), 7.x (`netcard.h`) | 86Box 386DX/40, P3B-F |
| WD8003, WD8013, 3C503 | `chip/wd8003.h`, `chip/el2.h` (beide auf `ne2000.h`) | 6.9 (`nethullp.h`), 7.x (`netcard.h`) | 86Box 386DX/40 (WD8003E, WD8013EBT, 3C503) |
| BusLogic MultiMaster | `chip/buslogic.h` | 6.x | 86Box P3B-F (BT-958D) |
| Adaptec AHA-154x | `chip/aha154x.h` | 6.x, 5.x (dieselbe Datei) | 86Box 386DX/40 (1542C), 286 mit 5.x (1542B, neben IDE) |
| NCR/Symbios 53C8xx | `chip/ncr8xx.h` | 6.x | QEMU (53C895A), 86Box P3B-F (53C875) |
| Adaptec AIC-7xxx | `chip/aic7xxx.h` | 6.x | 86Box P3B-F (AHA-2944UW, zwei Platten zugleich) |
| Intel AC'97 (auch Aufnahme) | `chip/ac97.h` | nur 7.x | QEMU |
| Ensoniq ES1370 bis CT5880 (auch Aufnahme) | `chip/es137x.h` | nur 7.x | QEMU (ES1370), 86Box P3B-F (ES1371, CT5880) |
| HD Audio (auch Aufnahme) | `chip/hda.h` | nur 7.x | QEMU (ICH6, ICH9) |
| USB: UHCI, OHCI, EHCI | `chip/uhci.h`, `ohci.h`, `ehci.h`, `usb.h` | 6.9 (`usbhost.h`), 7.x (`kernel7/drivers/usbhost.h`) | QEMU (alle drei), 86Box P3B-F (PIIX4, VIA VT83C572, OPTi 82C861; EHCI gibt es dort nicht), 28.12.2026 |
| USB-Tastatur und -Maus, Sticks | `chip/hid.h`, `chip/bot.h` | 6.9, 7.x | wie oben, dazu `tests/chip/hidtest.c` bei jedem Bau |
| VMware PVSCSI, LSI Fusion-MPT, MegaRAID SAS (31.12.2026) | `chip/pvscsi.h`, `mpt.h`, `megasas.h` | 6.10 (`scsihull.h`), `mpt.h` auch 6.9 und 5.9 | QEMU; 53C1030 nur in VMware Fusion |
| NVMe (31.12.2026) | `chip/nvme.h` | 6.10 (`nvme.c`), 7.x (`kernel7/drivers/nvme.c`, 31.12.2026) | QEMU, 6.10 auch VMware Fusion; echte SSDs nicht |
| USB 3: xHCI (31.12.2026) | `chip/xhci.h` | 6.10 (`usbhost.h`) | QEMU (`qemu-xhci`, `nec-usb-xhci`); VMware und echte Controller nicht |
| Sound Blaster 1.0 bis AWE32, Thunder Board, AdLib | `chip/sb.h`, `opl.h`, `isadma.h` | 6.9 (`audlib.h`, `sb16.c`), 7.x | 86Box 386DX/40: SB 1.0, 1.5, 2.0, Pro, Pro 2, 16, AWE32, Thunder Board, AdLib, 29.12.2026 |
| ESS ES688, ES1688 | `chip/ess.h` | 6.9 (`ess.c`), 7.x (`isasnd.c`) | 86Box 386DX/40, 7.x P3B-F, beide |
| Windows Sound System (AD1848) | `chip/wss.h` | 6.9 (`wss.c`), 7.x (`isasnd.c`) | 86Box 386DX/40, 7.x P3B-F |
| Pro Audio Spectrum 16, 16D, Plus | `chip/pas16.h` | 6.9 (`pas16.c`), 7.x (`isasnd.c`) | 86Box 386DX/40, alle drei; 7.x P3B-F (16, Plus) |
| Gravis Ultrasound, 3.7, MAX | `chip/gus.h` | 6.9 (`gus.c`), 7.x (`isasnd.c`) | 86Box 386DX/40, alle drei; 7.x P3B-F (GUS, MAX) |
| AC'97, ES1370/1371, HD Audio | `chip/ac97.h`, `es137x.h`, `hda.h` | 7.x, seit 30.12.2026 6.9 (`ac97.c`, `es137x.c`, `hda.c` auf `audlib.h`) | QEMU (alle drei), 86Box P3B-F (ES1370, ES1371, ES1373, CT5880) |
| C-Media CMI8338/8738, ESS Solo-1 (30.12.2026) | `chip/cmi8x38.h`, `solo1.h` | 6.9 (`cmi8x38.c`, `solo1.c`) | 86Box P3B-F |
| Sound Blaster AWE64D, Yamaha YMF724–754, Aureal Vortex 2 (30.12.2026) | `chip/emu8008.h`, `ds1.h`, `au8830.h` | 6.9 (`awe64d.c`, `ymf7xx.c`, `au8830.c`) | 86Box P3B-F; echte Yamaha-Karten brauchen Mikrocode (`docs/TREIBER.md`) |
| IDE-Platten und CD-Laufwerke (ATA, ATAPI, Busmaster) | `chip/ata.h` | 6.9 (`IDE.SYS`), 7.x (`ide.c`, `idepci.c`); 5.x behält ihren Treiber | 29.12.2026: QEMU (DMA, PIO, ohne IRQ, 200-GB-Platte, gestörte Platte), 86Box 386DX/40 (CHS, RLL-Platte am WD1003), P3B-F (UDMA 2, Promise Ultra133, CMD 649), 7.x P3B-F und 486SP3C; CompactFlash (Kennung 848Ah) seit 29.12.2026, nur 6.9 geprüft |
| IDE-Platten ohne brauchbare DMA (Modell-Liste) | `chip/atabad.h` | 6.10 (`IDE.SYS`), 5.x und 7.x noch nicht | 01.01.2027: QEMU |
| Matrox Millennium, II, Mystique (28.12.2026) | `chip/mga.h` | 6.x (Ring 0 `MGA.SYS`, Ring 3 `MGA.GDR`), 7.x (`kernel7/display/cards.c`, Ring 3) | 86Box P3B-F (alle drei), in der 7.x auch 486SP3C (Millennium), `docs/DDI.md` „Zweiteilige Grafiktreiber“ |
| S3 ViRGE, DX, VX, GX2, Trio3D/2X (29.12.2026) | `chip/s3v.h` | 6.x (`S3VIRGE.SYS`, `S3V.GDR`), 7.x | 86Box P3B-F, ebenda „Die übrigen Karten“ |
| S3 801/805, 928, Vision864–968, Trio32/64/64V+/64V2 (29.12.2026) | `chip/s3t.h` | 6.x (`S3.SYS`, `S3.GDR`; übernimmt den Modus des BIOS), 7.x (stellt ihn bei Trio selbst ein) | 86Box P3B-F, 386DX/40 (ISA), 486DX2 (VLB) |
| Cirrus GD5426 bis GD5480 (29.12.2026) | `chip/cl.h` | 6.x (`CIRRUS.SYS`, `CL.GDR`), 7.x (PCI ab GD5430) | 86Box P3B-F |
| ATI Mach64 GX bis Rage XL (29.12.2026) | `chip/m64.h` | 6.x (`MACH64.SYS`, `M64.GDR`) | 86Box P3B-F |
| VMware SVGA II (29.12.2026) | `chip/vmsvga.h` | 6.x (`VMSVGA.SYS`) | QEMU `-vga vmware`; VMware selbst nicht |
| Freie Maus der VM (VMware, QEMU, 31.12.2026) | `chip/vmmouse.h` | 6.10 (`MOUSE.SYS`) | QEMU, VMware Fusion (31.12.2026). Mit `-2` leer (32-Bit-Register) |
| Nachrichtenkanal von VMware (31.12.2026) | `chip/vmrpc.h` | 6.10 (`VMTOOLS.SYS`) | QEMU mit nachgebauter Gegenstelle (`tests/vmware/`); VMware selbst nicht |
| Tseng ET4000/W32, W32i, W32p (29.12.2026) | `chip/w32.h` | 6.x (`W32.SYS`, `W32.GDR`) | 86Box P3B-F, 386DX/40 |
| 3dfx Voodoo Banshee, Voodoo3, Velocity (29.12.2026) | `chip/tdfx.h` | 6.x (`TDFX.SYS`, `TDFX.GDR`; Modus vom BIOS) | 86Box P3B-F, PCI und AGP |

Die Grafikkerne laufen in Ring 3 und übersetzen auch mit Watcom für 286 und 386.

Schräge Linien (29.12.2026): `chip/line.h` beschreibt die Linie für alle
Kerne (`struct hw_line`), dazu je Karte `mga_bres`, `s3v_bres`, `m64_bres`,
`w32_bres`, `tdfx_bres`; 0 = die Karte kann diese Linie nicht punktgenau, der Aufrufer
zeichnet sie anders (`docs/DDI.md` „Schräge Linien“).

Verknüpfungen (29.12.2026): jeder Kern kennt die 16 Verknüpfungen aus Quelle
und Bild (`MG_MIX`, `SC_ROPS`/`SC_ROPP`, `W32_ROPS`/`W32_ROPP`, `M64_MIX`,
`cl_rops`), Nummer = unteres Halbbyte der Rasteroperation von Windows
(`docs/DDI.md` „Verknüpfungen auf der Karte“). Nur Zusätze: wer sie nicht
setzt, bekommt wie bisher Kopieren.

Prüfung der Netzkarten: DHCP, PING, 3 MB laden, dann 3 MB senden und
zugleich 2 MB laden, MD5 aller Dateien gleich; bei RTL8139 und NE2000
auch DEVLOAD /U und wieder laden. Prüfung der Controller: Start von der
Platte, zwei Kopien zugleich aus zwei Sitzungen, dann 5 MB
zusammenkopieren, eine Datei von CD, CHKDSK, danach auf dem Baurechner MD5
aller Kopien und `fsck.fat` ohne Befund. Auf dem
386DX/40 ist die NE2000 so schnell wie vorher (Senden neben Laden 28,9 s
gegen 28,6 s). Nicht nachzustellen war der Überlauf des Empfangsrings der
NE2000: der Ablauf ist aus der alten Fassung übernommen, kein Emulator
löst ihn aus. Ebenso nicht geprüft: APM-Schlaf mit den neuen Hüllen,
Wechselplatten und Ton-CDs an den Controllern nach dem Umbau, AIC-789x und
AIC-7770, BusLogic am VL-Bus und Karten im Fristablauf. Die Befehle dafür
stehen unverändert in den Hüllen.

Prüfung der übrigen Netzkarten (29.12.2026): dieselben Übertragungen, dazu
Entladen, neu laden und noch einmal übertragen, alte und neue Fassung unter
gleicher Last nebeneinander. Alle Dateien sind gleich, die Zeiten liegen
innerhalb der Streuung (P3B-F: 3 MB laden 1,1 s; 386DX/40: rund 15 s). Mit
einem Testbau, der alle 700 Sendeaufträge einen hängenden Sender vortäuscht,
startet jede Karte mitten in der Übertragung neu, die Dateien stimmen
trotzdem. APM-Schlaf ist bei den Karten mit Busmaster neu dabei und
ungeprüft. Die Treiber sind 0,4 bis 1,2 KB größer als vorher, NE2000.SYS
100 Byte kleiner. `VIONET.SYS` bleibt für sich: VirtIO ist keine Karte,
sondern eine Schnittstelle, die beide Linien schon mit Platte, SCSI und
Zufallszahlen teilen (`drivers/virtio.h`, `kernel7/drivers/virtio.c`).

Zwei Hüllen für alle: `drivers/nethull.h` für Karten mit Busmaster
(Kerne auf `chip/netring.h`), `drivers/nethullp.h` für Karten, bei denen der
Rechner jeden Rahmen selbst holt. Ein Treiber besteht damit nur noch aus
Suche und Besonderheiten der Karte. Nur RTL8139 und PRO/100 haben noch
eine eigene.

In der 7.x übernimmt `kernel7/drivers/netcard.h` beide Rollen (29.12.2026); PCnet
gibt es dort nur für PCI. Prüfung: `docs/KERNEL7-START.md` „Netz“ auf dem Zweig der 7.x.

Prüfung der Tonkarten (29.12.2026): dasselbe Programm mit der alten und der
neuen Fassung, 18 Karten: alle Regler, acht Formate abspielen, FM, sechs
Formate aufnehmen. Der Mitschnitt hat links und rechts dieselben Töne in
derselben Lautstärke und Länge, die Aufnahme verliert nichts. Der Eingang ist
in 86Box stumm, der Inhalt der Aufnahme also nicht geprüft; ebenso nicht MIDI
und der APM-Schlaf mit den neuen Hüllen. Anders als vorher: ein Interrupt der
Sound Blaster 16, zu dem sie keine Ursache nennt, zählt nicht mehr als fertiger
Abschnitt.

**7.x** (Zweig, 27.12.2026): RTL8139, PRO/100 und alle vier Controllerkerne
sind angebunden. Damit sind auch die Listen aus mehreren Speicherstücken
geprüft, in 86Box mit BT-958D, BT-542B, AHA-154xCF, 53C810, 53C875, AHA-2944UW,
AHA-2940U2W (AIC-789x) und AHA-274x (AIC-7770), `docs/KERNEL7-START.md`
„SCSI-Controller“.

Berichtigt dabei in `chip/ncr8xx.h`: Schickt das Laufwerk weniger Daten als
angefordert, oder steht es ohne Daten in der Datenphase (QEMU bei SYNCHRONIZE
CACHE), geht der Befehl jetzt zu Ende. Vorher galt er als gescheitert.

Geändert hat sich dabei am Verhalten: `AHA154X.SYS` setzt die Karte nach
einer abgelaufenen Frist zurück (vorher konnte sie später noch in den
Befehlsblock des nächsten Auftrags schreiben) und lässt Laufwerken dafür
10 statt 3 Sekunden; `E100.SYS` kennt APM-Schlaf.

## Was heute schon gemeinsam ist

| Teil | 5.x und 6.x | 7.x (Zweig, 27.12.2026) |
|---|---|---|
| Auftrag an Platten | `struct drv_req`, ein Puffer am Stück | `struct blkdev`/`dmadev`, Liste von Speicherstücken |
| Netz | `include/net.h`, Kernel ruft in den Treiber und zurück | `kernel7/net/`, gleiche Bedeutung der `NC_*`- und `NS_*`-Werte |
| Auskunft | `DRV_INFO` | noch keine |
| PCI-Kennungen | `tools/treiber.def` | Tabelle in `kernel7/drivers/pci.c` |
| Treiberdatei | FX, 16 Bit | im Kernel enthalten |

Von den Netz- und Plattentreibern auf `main` waren `el3.c` und `wd8003.c`
auf `5.x` bis zur 6.8 dieselbe Datei. `ide.c`, `aha154x.c`, `ncr5380.c`, `ne2000.c` und
`pcnet.c` sind auseinandergelaufen, jede Korrektur wird dort zweimal gemacht.

## Wo 16 und 32 Bit wirklich auseinandergehen

| Punkt | 5.x / 6.x | 7.x | Folge für den Kern |
|---|---|---|---|
| Puffer | ferner Zeiger, ein Segment | flacher Zeiger | Name `HWMEM`, höchstens 64 KB je Karte |
| Stapel | SS ungleich DS | gleich | keine Adresse einer lokalen Variablen weitergeben |
| `int` | 16 Bit | 32 Bit | `uint8_t`, `uint16_t`, `uint32_t` |
| Rechnen | keine 32-Bit-Division, 286 ohne 32-Bit-Ports | alles | nur Schieben und Addieren; 32-Bit-Register nur bei PCI-Karten |
| Interrupt | die Routine kopiert den Rahmen sofort | die Routine weckt nur einen Thread | der Kern läuft in beidem und wartet nie |
| Zustand | eine Karte je geladenem Treiber | mehrere Karten je Treiber | alles in einer Struktur je Karte |
| DMA | ein Puffer am Stück | Seiten, auch über 16 MB | Adresse kommt von der Hülle; ISA-Karten brauchen in 7.x einen Zwischenpuffer |

## Aufbau

`drivers/chip/` (neu): `hw.h` mit den Zugriffsnamen und je Karte eine
Kopfdatei. Die Hülle bindet sie ein, der Übersetzer sieht beides zusammen
und erzeugt keine zusätzlichen Fernaufrufe.

`hw.h` ist die einzige Stelle mit Unterschieden zwischen den Übersetzern:
`hw_rd8/16/32`, `hw_wr8/16/32` (Port, in 7.x auch Speicherregister),
`HWMEM`, `hw_get16`.

### Netzkarten: der Kern wird gefragt

Mit dem 7.x-Netzteil abgestimmt. Der Kern ruft nie nach außen, die Hülle
holt sich, was sie braucht. Nur so kann die 7.x den Rahmen im Ring lesen,
ohne ihn zu kopieren, und die 6.x ihn gleich in den Platz des Stapels
kopieren. (`xx` = Karte, `c` = ihre Struktur)

| Aufruf | Bedeutung |
|---|---|
| `xx_reset`, `xx_ready`, `xx_start`, `xx_stop` | Einrichten in Schritten, gewartet wird in der Hülle |
| `xx_irq(c)` | Ursache holen, Karte stumm schalten; 0 = nicht unsere |
| `xx_rx(c)` | nächster Rahmen im Ring, Länge in `c->len`; 0 = keiner |
| `xx_rxdone(c)` | Rahmen freigeben |
| `xx_txbuf(c)` | freier Sendepuffer, 0 = alle belegt |
| `xx_send(c, len)` | abschicken |
| `xx_unmask(c, txwait)` | Interrupts wieder an |
| `xx_mode(c)`, `xx_link(c)`, `xx_count(c)` | Filter, Verbindung, Zähler |

Karten mit Datenport statt Busmaster (NE2000) haben keinen Ring, in den
man zeigen könnte. Dort nennt `xx_rx` nur die Länge, `xx_copy(c, ziel)`
holt den Rahmen und `xx_send(c, rahmen, len)` schiebt ihn hinaus. Weil es
Datenport und Registerseiten nur einmal gibt, schaltet die Hülle die Karte
vor dem Senden mit `xx_mute` stumm; ein Interrupt in dieser Zeit bleibt
in der Karte stehen und meldet sich nach `xx_unmask`.

Fallen beim Schreiben von `#pragma aux`: in einem Registerpaar wie
`[ax si]` legt Watcom fest, wer Segment ist (AX und BX sind immer der
Offset). Für ferne Zeiger ES:DI bzw. ES:SI nehmen.

### Plattencontroller: ein SCSI-Befehl als Schnitt

Alle Linien kommen am selben Punkt vorbei: „führe diesen SCSI-Befehl an
diesem Ziel aus“. In 6.x ist das `run()` unter `drivers/scsilib.h`, in 7.x
sind es `go` und `packet` in `dma.h`. Darüber darf jede Linie bleiben, wie
sie ist (Cache, Wiederholungen, Wechselplatten).

- Der Auftrag (`struct scsi_req` in `chip/scsi.h`) trägt Ziel, Befehl,
  Richtung und eine Liste von Speicherstücken. 5.x und 6.x geben ein
  Stück, die 7.x setzt `SCSI_SEGS` höher. Heraus kommen `rc` und, wenn der
  Controller ihn selbst holt (AHA-154x), der Sense.
  Seit 6.10 dazu `lun` und die Hilfe `scsi_sense`; `chip/scsi.h` bei der
  nächsten Übernahme nach 5.x und 7.x mitnehmen.
- Die drei Kerne von 6.10 haben denselben Schnitt: `start`, `step` (Einrichten
  in Schritten, 0 = weiter, 1 = fertig, 2 = Fehler), `target`, `go`, `done`,
  `irq`, `int`, `stop`. Darum genügt eine Hülle für alle.
- Karten, die einen Befehl selbst zu Ende führen (BusLogic, AHA-154x, NCR):
  `xx_go` startet, `xx_done` sagt, ob er fertig ist, `xx_irq` bzw. `x5_irq`
  quittiert. **Gewartet wird nur in der Hülle** (6.x `proc_block`, 7.x
  `irqwait`), ebenso die Frist und das Zurücksetzen danach.
- Karten, deren Bus der Prozessor Phase für Phase führt (AIC-7xxx),
  brauchen eine Funktion, die erst mit dem fertigen Befehl zurückkommt:
  `aic_run`. Uhr, Sperre, Schlafen und Wecken stellt die Hülle als Makros
  (`AIC_TICKS`, `AIC_LOCK`, `AIC_SLEEP`, `AIC_WAKE`).
- `chip/x54x.h` enthält, was AHA-154x und BusLogic gemeinsam haben:
  Register, Befehle an die Karte, Auskunft über Modell und Firmware.
- Was nur beim Start läuft, legt die Hülle mit `HW_ITEXT` ins Segment
  ITEXT, dessen Speicher danach frei wird. Das geht nur, wenn die Karte
  nach dem Schlaf oder einem Fristablauf ohne diese Teile auskommt.
- Karten ohne Busmaster (NCR 5380, AIC-6360, WD33C93) schieben die Daten
  selbst; das blockweise Lesen und Schreiben eines Ports (`hw_ins16` ...)
  gibt es schon, umgebaut sind sie nicht.

**NVMe** (6.10, 31.12.2026) spricht kein SCSI, der Auftrag (`struct nv_req`) nennt
darum Lesen, Schreiben, FLUSH oder IDENTIFY, die Blocknummer mit 64 Bit und bis
zu `NV_SEGS` Speicherstücke. Der Kern wartet nie: `nv_start`/`nv_step`
richten in Schritten ein (0 = weiter, 1 = bereit, 2 = Fehler; die Hülle wartet
dazwischen `pause` ms), `nv_go` startet, `nv_irq` und `nv_done` holen das Ende ab,
`nv_stop`/`nv_stopped` halten an. Die Hülle gibt vier Seiten je Controller und
das Registerfenster von 8 KB.

**IDE samt ATAPI** (Entscheidung des Nutzers, 28.12.2026, bis dahin „bleibt
getrennt“; umgesetzt 29.12.2026): `chip/ata.h` kennt Register, Befehle,
Adressen (CHS, 28 und 48 Bit), IDENTIFY und den Busmaster. Es wartet nie:
Fristen, Wiederholung, Sperre je Kanal, die Suche der Kanäle und die
Macken der Chipsätze bleiben in der Hülle, denn dort unterscheiden sich
beide Linien wirklich. Die 5.x behält ihren eigenen Treiber.

- Verglichen wurde die Folge aller Registerzugriffe der alten und der neuen
  Fassung (`--trace ide_ioport_write` in QEMU). Einziger Unterschied, gewollt:
  Platten mit 48 Bit bekommen FLUSH CACHE EXT (EAh) statt E7h, wie es die
  7.x schon tat.
- Schreibprobe: zwei Sitzungen kopieren zugleich zwischen zwei Platten und
  lesen von der CD, danach alle Dateien verglichen und `fsck.fat`.
  Auf dem 386DX/40 gleich schnell wie vorher (147 s).

### USB: der Auftrag ist der Schnitt

`chip/usb.h` beschreibt einen Auftrag (`struct usb_xfer`: Gerät, Endpunkt,
Umschaltbit, Liste von Speicherstücken, bei Geräten hinter einem
USB-2.0-Hub dessen Umsetzer) und die Namen, die alle drei Kerne haben:

| Aufruf | Bedeutung |
|---|---|
| `xx_go(c, x)` | starten; 1 = der Controller ist noch nicht so weit, gleich noch einmal |
| `xx_done(c)` | fertig? `c->prog` ändert sich, solange Pakete durchgehen (Fristen ab dem letzten Paket) |
| `xx_halt`, `xx_still` | Frist abgelaufen: anhalten und warten, bis das laufende Paket durch ist |
| `xx_end(c)` | auswerten; 1 = das nächste Stück läuft schon |
| `xx_ion`, `xx_inext`, `xx_iarm`, `xx_ioff` | Daueraufträge (Tastatur, Maus, Hubs) |
| `xx_port`, `xx_prst`, `xx_poff`, `xx_pclr` | Anschlüsse des Root-Hubs |

Gewartet wird auch hier nur in der Hülle. In der 6.x teilen sich die
Host-Treiber `drivers/usbhost.h`; in `uhci.c`, `ohci.c` und `ehci.c` steht nur
noch Suchen, Einrichten und der Anschluss-Reset.

`chip/xhci.h` (6.10) hat denselben Schnitt und dazu, was nur dieser Controller
braucht: `xhci_open`, `xhci_close` und `xhci_hub` melden ein Gerät an und ab
und laufen in Schritten, die Hülle ruft `xhci_step`, bis es nicht mehr 0
liefert (1 = fertig, die Adresse steht in `res`; 2 = Fehler), und `xhci_abort`,
wenn ihr das zu lange dauert. `xhci_xcap` geht die erweiterten Fähigkeiten
durch (BIOS ablösen, Anschlüsse mit USB 3). Alle Aufrufe außer dem Einrichten
verlangen gesperrte Interrupts, weil sie den Ereignisring lesen. Die 7.x hat
noch ihren eigenen xHCI-Treiber und kann später auf den Kern umsteigen.

Zwei Fallen aus dem Umbau: UHCI braucht je Paket einen Eintrag, und was der
Treiber zwischen zwei Aufträgen rechnet, muss in einen Rahmen (1 ms) passen,
sonst kostet jeder Auftrag einen Rahmen mehr (gemessen: 20 % beim Lesen).
Und die Async-Liste von EHCI dauernd laufen zu lassen, ist auf Karten
richtig, QEMU sieht aber erst nach Millisekunden wieder hinein; die Klingel
(IAAD) weckt es sofort, verlangt aber, dass jemand sie quittiert.

### Ton: der Ring ist der Schnitt

Bei allen Karten läuft ein Ring aus gleich langen Abschnitten von selbst um,
nach jedem kommt ein Interrupt. Die ISA-Karten teilen sich `chip/isasnd.h`
(`struct isnd`: Adresse und Länge des Rings, Format, Teiler):

| Aufruf | Bedeutung |
|---|---|
| `xx_there(c)` | ist die Karte da? Liest erst, schreibt dann |
| `xx_setup(c)` | IRQ, DMA und Mixer einstellen, auch nach dem Schlaf |
| `xx_start(c)`, `xx_stop(c)` | abspielen bzw. aufnehmen (`rec`) |
| `xx_irq(c)` | nicht 0: ein Abschnitt ist fertig |
| `xx_mixer(c, regler, wert)` | 0 bis 100, FFh liest nur |

Umrechnen von Formaten, MIDI-Warteschlange und Wartezeiten bleiben in der Hülle
(6.x `audlib.h`, 7.x der Mischer im Kernel). Der Teiler braucht eine lange
Division, auch den rechnet sie. `chip/isadma.h` enthält den DMA-Baustein,
`chip/opl.h` die FM. Die Wellentabelle der AWE ist noch Teil des 6.x-Treibers.

## Größe

| im Speicher (Code, Daten, BSS) | vorher | mit Kern |
|---|---|---|
| RTL8139.SYS | 3.011 Byte | 3.230 Byte |
| NE2000.SYS (mit Startcode) | 6.588 Byte | 5.294 Byte |
| E100.SYS | 3.117 Byte | 4.013 Byte |
| BUSLOGIC.SYS | 4.647 Byte | 4.989 Byte |
| AHA154X.SYS | 4.364 Byte | 5.192 Byte |
| NCR8XX.SYS | 5.107 Byte | 5.672 Byte |
| AIC7XXX.SYS | 8.096 Byte | 8.158 Byte |
| UHCI.SYS (mit Startcode) | 7.253 Byte | 9.085 Byte |
| OHCI.SYS (mit Startcode) | 8.810 Byte | 10.552 Byte |
| EHCI.SYS (mit Startcode) | 9.685 Byte | 13.387 Byte |
| XHCI.SYS (mit Startcode) | – | 17.029 Byte |
| USBHID.SYS (mit Startcode) | 4.577 Byte | 6.582 Byte |
| USBSTOR.SYS (mit Startcode) | 4.852 Byte | 4.988 Byte |
| SB16.SYS (Datei) | 19.408 Byte | 20.048 Byte |
| ESS.SYS (Datei) | 8.512 Byte | 9.024 Byte |
| WSS.SYS (Datei) | 8.272 Byte | 8.784 Byte |
| PAS16.SYS (Datei) | 8.192 Byte | 8.576 Byte |
| GUS.SYS (Datei) | 9.328 Byte | 10.224 Byte |

Von den Netz- und Plattentreibern braucht dadurch keiner eine Speicherseite
(4 KB) mehr. Bei USB ist der Zuwachs das, was dazukam: Listen aus mehreren
Stücken, der Umsetzer in USB-2.0-Hubs, das volle Lesen der
Berichtsbeschreibung. Bei `E100.SYS`
und `AHA154X.SYS` ist der Zuwachs vor allem das Neueinrichten nach dem
Schlaf bzw. nach einer abgelaufenen Frist. Bei der RTL8139 kostet der Zugriff über die Struktur 219 Byte; beide
Fassungen passen in eine Speicherseite. Dafür meldet sich die Karte nicht
mehr nach jedem Senden. Die NE2000 spart den zweiten Sendepuffer im RAM,
der Rahmen geht direkt vom Stapel in die Karte.

## Verworfen

- **Eine Treiberdatei für alle.** OS/2 2.0 lud 16-Bit-Treiber in einen
  32-Bit-Kernel. Für die 7.x hieße das 16-Bit-Segmente und Puffer unter
  16 MB mitten im Kernel, und eine Sperre um jeden Treiber.
- **Dieselbe Aufruftabelle in allen Linien.** Sie bräche die
  Schnittstelle, die seit 6.7 für fremde Treiber zugesagt ist, und brächte
  ohne gemeinsamen Quelltext nichts.

## Stufen

1. **Grundlage** auf `main` (6.8), erledigt: `drivers/chip/hw.h`, RTL8139 auf den
   Kern, QEMU und 86Box. build.sh übersetzt jeden Kern zusätzlich mit `-2`
   (ISA) und prüft ihn mit GCC, damit ihn keine Linie unbemerkt
   verdirbt. Die 7.x bindet dieselbe Datei ein.
2. **Netz:** NE2000 und PRO/100 (Kern aus der 7.x), erledigt. Die NE2000
   ist die Karte, die alle drei Linien brauchen: 286, 386 und der 486 mit
   ISA. Danach PCnet, 3C509 und WD8003, der Rest bei Bedarf.
3. **Platten:** zuerst BusLogic als Probe des Schnitts, dann AHA-154x (auch
   5.x), NCR 53C8xx und AIC-7xxx, erledigt (alle Linien).
4. **USB**, **Ton**, die übrigen Netzkarten und **IDE mit ATAPI** (6.9 und
   7.x), erledigt 29.12.2026. Grafik
   hat einen eigenen Umbau (`docs/DDI.md`).
   Die Kerne für Ton (`sb.h`, `ac97.h`, `es137x.h`, `hda.h`) sind mit der 7.x
   entstanden und bauen auch mit Watcom und `-2`.

Regeln dabei:

- Freigegebene Linien (5.7, 6.7) bleiben unberührt; es geht um `main`
  (6.8), `5.x` und den 7.x-Zweig.
- Ein Kern liegt auf allen Zweigen als **dieselbe Datei**. Eine Korrektur
  wird einmal gemacht und mit `cherry-pick` übernommen.
- Jede umgebaute Karte wird mit der vorigen Fassung verglichen: Größe,
  Datenprobe, 86Box, soweit es die Karte dort gibt.
