# Treiberschnittstellen (DDI) – stabil und versioniert

Stand 21.12.2026 (begonnen 17.12.2026), Wunsch des Nutzers: „sonst hätten wir ja das gleiche wie
bei DOS früher“ – also nicht jedes Programm mit eigenem Treiber je Karte.
Ziel: für jede Geräteklasse **eine** feste, dokumentierte Schnittstelle,
gegen die Treiber geschrieben werden und die sich nur nach festen Regeln
ändert (wie das DDK unter Windows 3.1/NT oder die Device Driver Reference
unter OS/2). Gilt für 6.x und 5.x; 7.0 übernimmt die Begriffe und
Strukturen (32-Bit-Kernel, gleiche Aufträge).

**Grundsatz (Entscheidung des Nutzers, 17.12.2026): Die Schnittstellen
werden in 6.x so weit wie möglich festgezurrt und nach 5.x
zurückportiert; 7.x übernimmt sie dann nur noch.** In 6.x ist alles
Watcom-C, 16 Bit und FX – der Weg nach 5.x ist kurz. Aus 7.x (ELF, GCC,
flacher Speicher) wäre jeder Rückport ein halber Neubau; nach dem
Wechsel auf 7 muss deshalb nichts mehr an einer Schnittstelle zurück.

Wie sich 5.x, 6.x und 7.x den Quelltext eines Kartentreibers teilen
können, ohne diese Schnittstellen zu ändern: `docs/TREIBERKERN.md`
(seit 27.12.2026: RTL8139 und NE2000).

## Regeln für alle Klassen

1. **Nichts ändert seine Bedeutung.** Funktionsnummern (DevHlp, Befehle,
   IOCTL-Aufträge), Strukturfelder und Fehlerwerte bleiben, wie sie sind.
2. **Neues kommt hinten dazu**: neue Nummer, neues Feld am Ende, neues
   Fähigkeitsbit. Strukturen, die wachsen können, tragen `version`/`size`
   (Netz) bzw. der Treiber meldet, wie viele Byte er geliefert hat
   (Grafik `ddi_info.size`). Wer weniger liefert, gilt als älter – der
   Aufrufer nimmt für fehlende Felder die alte Bedeutung.
3. **Fähigkeiten statt Kartennamen**: der Aufrufer fragt, was der Treiber
   kann (Bitmaske), und fällt sonst auf den eigenen Weg zurück (CPU
   zeichnet selbst, Kernel liest ohne Mehrblock usw.). Kein Programm und
   kein Kernelteil fragt nach „MGA“ oder „RTL8139“.
4. **Hauptversion = Bruch.** Ändert sich etwas unverträglich (soll nicht
   vorkommen), steigt die Hauptversion; der Aufrufer nimmt einen Treiber
   mit fremder Hauptversion nicht und arbeitet ohne ihn.
5. **Treiber laufen auf 5.x**, wenn ihre Hardware es zulässt: die
   Schnittstellen selbst brauchen keine 386-Befehle (Strukturen mit
   festen Breiten, 16-Bit-Felder, Fernzeiger).
6. Jede Änderung einer Schnittstelle steht hier und in der Kopfdatei.

## Der gemeinsame Rahmen (stabil seit 5.0)

`include/drv.h`: Treiberdatei im FX-Format (Version 1, `FX_FLAG_DRIVER`),
Kopf `DRV1` + Strategie, Anforderung `struct drv_req` (Befehle `DRV_*`,
Fehler `DRV_ERR_*`), DevHlp über einen Ferneinsprung (`DH_*`, Nummern
fortlaufend, nie neu vergeben). Programme erreichen einen Treiber über
`FAPI_DEVIOCTL` (71h, `DRV_IOCTL`). Treiber mit eigener Hardware
beantworten `DRV_DEINIT`, `DRV_SUSPEND`/`DRV_RESUME`. Das bleibt so –
die Klassen unten setzen darauf auf.

**Version** (seit 6.7, 23.12.2026): `DH_VERSION` (48) liefert mit BX =
`DHV_KERNEL` die Version des Kernels (wie `DosGetVersion`, 6.7 = 0646h),
mit `DHV_DDI` die der Treiberschnittstelle (`DRV_VERSION`, heute 1.13).
Kernel vor 6.7 antworten auf jede unbekannte Nummer FFFFh, auch hier: ein
Treiber fragt also zuerst und nimmt bei FFFFh nur, was es schon in 6.6
gab. Die Nebenversion steigt mit jedem neuen `DRV_*`, `DH_*` oder Feld.

**Aufräumen** (seit 6.7, 23.12.2026): scheitert `DRV_INIT` oder wird der
Treiber entladen, nimmt der Kernel alles zurück, was der Treiber über
DevHlp angemeldet hat (`drv_drop` in kernel.c: Interrupts, Segmente,
MMIO, Netz, IDC, Nachlauf, seriell, Box-Modul, Maus, Grafik, Ton). Vorher
blieben nach einem gescheiterten INIT Interrupts, IDC-Namen und
`DH_POLL` stehen und zeigten in freien Speicher (Panik, nachgestellt mit
`tests/sdk/drvtest.c` `/F`). Eine neue Anmeldung gehört dort hinein.

Für Treiberautoren ausführlich: `docs/TREIBER-HANDBUCH.md`.

**Packung**: die Kopfdateien setzen `#pragma pack(push, 1)` selbst, ein
Treiber darf mit jeder `-zp`-Einstellung gebaut werden.
`tests/sdk/groessen.c` hält die Größe aller gemeinsamen Strukturen fest
(Teil von build.sh); wächst eine davon hinten, dort nachtragen.

## Klassen

| Klasse | Schnittstelle | Ist | Maßnahme |
|---|---|---|---|
| Massenspeicher | `drv_req` READ/WRITE/MEDIA/EJECT/FLUSH, `DRV_INFO` | einheitlich (IDE, AHCI, AHA154X, AIC7XXX, NCR8XX, NCR5380, VIOBLK, VIOSCSI, UHCI; seit 6.7 AIC6360, AM53C974, seit 6.8 BUSLOGIC, QLOGIC, AHA1740, WD33C93, seit 6.10 PVSCSI, MPTSCSI, MEGASAS, NVME) | Version 1 festgeschrieben; `DRV_INFO` **umgesetzt 17.12.2026** |
| Netz | `include/net.h` (DH_NETREG … DH_NETKICK) | einheitlich, mit `version`/`size` und `NF_*` (13 Kartentreiber, TCPIP.SYS) | nur Doku; bleibt Version 1 |
| Grafik (2D) | Grafik-DDI, `FAPI_DEVIOCTL` an `DISPLAY$` | **umgesetzt 17.12.2026** (MGA, W32, CIRRUS; S3VIRGE seit 23.12.2026, MACH64 seit 24.12.2026, S3 seit 29.12.2026) | siehe unten |
| Drucker | Druck-DDI 1.0, `include/pdi.h`, `*.PDR`-Module | **umgesetzt 17.12.2026** (PCL.PDR, PS.PDR) | siehe unten |
| Ton, CD-Audio | `DH_AUDREG`/`aud_req` (`AR_*`), `DRV_CDAUDIO` | einheitlich (SB16; CD-Audio in allen CD-Treibern) | Ton-DDI 1.0 festgeschrieben, `DRV_INFO` (17.12.2026) |
| Maus | `DH_MOUREG`/`DH_MOUEVENT`, mit Rad `DH_MOUEVENT2` (52) | einheitlich (MOUSE.SYS: PS/2, seriell, Bus; USBHID.SYS) | Maus-DDI 1.0 festgeschrieben (17.12.2026), 1.1 mit Mausrad (26.12.2026) |
| Tastatur | im Kernel (`kernel/kbd.c`), `DH_KBDEVENT` (47) | **umgesetzt 21.12.2026** (USBHID.SYS) | siehe unten |
| Seriell | COM1–4 im Kernel (16550), COM5–9 über `DH_COMREG` (49), `include/comddi.h` | **umgesetzt 23.12.2026** (USBSER.SYS) | Seriell-DDI 1.0, siehe unten |
| Druckeranschluss | LPT1–3 im Kernel (Parallelanschluss), Treiber über `DH_LPTREG` (53), `include/lptddi.h` | **umgesetzt 28.12.2026** (USBPRINT.SYS) | Drucker-DDI 1.0, siehe unten |
| USB | USB-DDI 1.0, `include/usbddi.h`, IDC (`DH_IDCREG`/`DH_ATTACHDD`) | **umgesetzt 21.12.2026** (USBD, UHCI/OHCI/EHCI, USBSTOR, USBHID, USBSER), 1.1 seit 31.12.2026 (XHCI) | `docs/USB.md` |
| Box-Module | `include/vdd.h` (`DH_VDDREG`/`DH_VDDSVC`, `VDD_VERSION` 1) | einheitlich (VCOM, VSB, VEMS, VMOUSE, VNETBIOS …) | Version 1, beschrieben in `docs/VDD.md` |
| Dateisysteme | `include/ifsmod.h` (`IFS_CLASS_*`, `IFSM_*`) | einheitlich (HPFS, EXT, EXFAT, ISO9660) | IFS-DDI 1.0 festgeschrieben (18.12.2026, unten) |

### Netz

Neben den Aufrufen für Kartentreiber (`docs/NETZWERK.md`) gibt es zwei für
den Protokollstapel: `DH_NETINFO` (BX = Nummer der Karte, CX = `struct
net_reg` im DS → 0, 1 = keine Karte) liefert die Anmeldung einer Karte,
`DH_NETCTL` (BX = `struct net_ctl` im DS, `ifc` = Karte) reicht einen
Auftrag an deren Steuerroutine weiter (→ deren Ergebnis, 1 = keine Karte
oder keine Routine).

### Massenspeicher

Alle Plattentreiber sprechen dieselbe Anforderung: `DRV_INIT` meldet
Einheiten, Blöcke und Blockgröße (`bsize`, 512 bzw. 2048, Bits
`DRV_BS_REMOVABLE`, `DRV_BS_HOTPLUG`, Sperrgruppe `DRV_BS_GROUP`), die
Höchstzahl je Auftrag und `DRV_CNT_WMULTI`/`DRV_CNT_CDRUN` in `count`, über 63 in `lba` (6.10);
danach `DRV_READ`/`DRV_WRITE` (LBA 32 Bit, Puffer physisch und als
Ring-0-Zeiger), `DRV_MEDIA`, `DRV_EJECT`, `DRV_FLUSH`, `DRV_CDAUDIO`.
Der Kernel kennt keinen Controller beim Namen. Das ist schon die DDI –
was fehlt, ist nur:

- Die Fähigkeiten stecken in Einzelbits von `count`/`bsize`; neue haben
  dort kaum noch Platz (`count` Bits 6/7 belegt, `bsize` Bits 0/12–15).
  Daher **`DRV_INFO` (13), umgesetzt 17.12.2026** (Wunsch des Nutzers):
  `struct drv_info` in `include/drv.h` (44 Byte): `version`
  (`DRVI_VERSION` 1.0), `size`, Klasse (`DRVC_DISK`, `_NET`, `_DISPLAY`,
  `_AUDIO`, `_INPUT`), Bus (`DRVB_ISA`, `_PCI`, `_USB`), Fähigkeiten
  (`DRVF_IRQ`, `_DMA`, `_FLUSH`, `_MEDIA`, `_EJECT`, `_CDAUDIO`,
  `_SUSPEND`, `_DEINIT`, `_IOCTL`), Beschreibung (32 Zeichen), Port,
  IRQ (0 = Abfragebetrieb), ISA-DMA (FFh = keiner), PCI-Ort.
  - Der Kernel fragt **einmal direkt nach `DRV_INIT`** (`drv_info_load`
    in `kernel/apm.c`) und merkt die Antwort in einem Kernelsegment
    (NDRV Plätze). Später geht nie mehr eine Anfrage in den Treiber –
    ein Plattentreiber kann mitten in einem Auftrag schlafen. Wer
    `DRV_ERR_CMD` antwortet, gilt als Version 1 ohne Angaben (alle
    Treiber außer den Plattentreibern, bis sie es lernen). IFS-Module
    fragt er nicht (andere Befehlsnummern).
  - Treiber: `drivers/drvinfo.h` `drv_info_put()`; AHA154X, AHCI,
    AIC6360, AIC7XXX, AM53C974, BUSLOGIC, QLOGIC, AHA1740, WD33C93, IDE, NCR5380, NCR8XX, VIOBLK, VIOSCSI, UHCI, PCMCIA; seit
    dem Durchgang der übrigen Klassen (17.12.2026, unten) **alle
    Treiber**: SB16, MOUSE, die 13 Netzkarten (`NET_INFO` in
    `drivers/netlib.h` nimmt Name, Port und IRQ aus `net_reg`), MGA,
    W32, CIRRUS, VIOSER, VIORNG, VIOBAL, EMU387.
  - Programme: FAPI 58h `DRVL_DDI` (3): CX = Platz, DX = `struct
    drv_info` -> 0, FAPI_ERR_NOTREADY (Treiber ohne `DRV_INFO`).
    `DEVLOAD /L` zeigt darunter eine zweite Zeile („Adaptec AHA-154x
    (SCSI), Port 334h, IRQ 11, DMA 6“).
  - Neue Treiber jeder Klasse sollen `DRV_INFO` beantworten.
  - Geprüft: QEMU (IDE an PIIX, AHCI, VirtIO-Platte, VirtIO-SCSI, UHCI
    mit USB-Stick: jeweils Beschreibung, Port, IRQ bzw. Abfragebetrieb
    – VIOBLK/UHCI teilten in QEMU IRQ 11 mit AHCI und liefen deshalb
    ohne Interrupt, das zeigt DEVLOAD jetzt), 86Box asus386 mit
    AHA-154xC („Port 334h, IRQ 11, DMA 6“ wie in der Konfiguration).
    Größe: Plattentreiber je 200–310 Byte mehr, DGROUP Kernel +2 Byte.
- `drv_req` wächst nicht; 48-Bit-LBA käme mit 7.0 als eigener Befehl.

### Netz

`include/net.h` ist von Anfang an als Schnittstelle gebaut (6.2): Karte
meldet sich mit `DH_NETREG` (`struct net_reg`, `version`, `size`, MAC,
MTU, `NF_*`), Empfang über `DH_NETRX`/`DH_NETRXDONE`, Senden über
`send_off`, Steuerung über `ctl_off` (`NC_LINK`, `NC_MCAST`,
`NC_PROMISC`, `NC_STATS`, `NC_POLL`); der Stapel (TCPIP.SYS) meldet sich
mit `DH_NETPROTO`. Der Kernel vermittelt nur. Seit 18.12.2026 hinten angefügt:
`DH_NETTAP` (43) für einen zweiten Abnehmer an einer Karte (virtuelle
NE2000 der Boxen, `struct net_tap` Version 1, `docs/DOSBOX.md`), seit 6.10 `NF_CORK`/`NC_CORK` (Rahmen gesammelt
senden; Karten ohne das Merkmal sehen den Befehl nie). Neue Karten (zuletzt
WD8003 bis DP83815) kamen ohne Änderung am Stapel dazu. Keine Änderung
nötig; Beschreibung in `docs/NETZWERK.md` „Kartentreiber <-> Kernel“.

### Grafik (2D) – Version 1.3, umgesetzt (1.4 vorläufig, siehe unten)

Kopfdatei `include/fapi_abi.h` (Abschnitt „Grafik-DDI“), Hilfe für
Treiber `drivers/gfxddi.h`.

- **Ein Name für alle Karten:** Programme rufen `FAPI_DEVIOCTL` mit dem
  Namen `DISPLAY$` (`DDI_DISPLAY`). Der Kernel (`dev_ioctl` in
  `kernel/apm.c`) reicht das an den Treiber weiter, der sich mit
  `DH_GFXREG` als Grafiktreiber angemeldet hat (einer je System). Ohne
  angemeldeten Treiber: Fehler, die GUI zeichnet selbst. Den Dateinamen
  (`MGA.SYS`) zu nennen geht weiter.
- **Aufträge** (Nummern wie bisher, nur neutrale Namen; die alten
  `MGA_*`-Namen bleiben als Gleichsetzung):

  | Nr. | Auftrag | Puffer | Bedeutung |
  |---|---|---|---|
  | 0 | `DDI_INFO` | `struct ddi_info` | Chip, Version, Fähigkeiten, Farbtiefen, Name |
  | 1 | `DDI_SETUP` | `struct ddi_setup` | Breite, Höhe, Byte je Zeile, Bit je Punkt, Bildspeicher |
  | 2 | `DDI_FILL` | `struct ddi_fill` | Rechteck mit Punktwert füllen |
  | 3 | `DDI_COPY` | `struct ddi_copy` | Rechteck verschieben (überlappend erlaubt) |
  | 4 | `DDI_CURSOR` | `struct ddi_cursor` | Zeigerform 32×32, UND/XOR |
  | 5 | `DDI_CURPOS` | `struct ddi_curpos` | Zeiger an x, y (x = −32768: aus) |
  | 6–9 | vorgesehen | – | Strecken, Musterfüllung 8×8, einfarbige Bitmap aufziehen (Text); die Linie ist seit 6.9 Teil von `DDI_LIST` |
  | 10 | `DDI_ROWS` (ab 1.1) | `struct ddi_rows` | gestreckte Bilder: im Rechteck bekommt jede Zeile mit gesetztem Bit den Inhalt der Zeile darüber |
  | 11 | `DDI_SYNC` (ab 1.2) | – | warten, bis die Einheit fertig ist; schaltet das Arbeiten ohne Warten ein |
  | 12 | `DDI_LIST` (ab 1.3) | Folge von `struct ddi_lfill`, `ddi_lmono`, `ddi_lcolor`, mit `DDIC_LINE` auch `ddi_lline`, mit `DDIC_ROP` auch `ddi_lcopy` (6.9, vorläufig) | Flächen (setzen/XOR), einfarbige Bitmaps (Text), farbige Bitmaps, schräge Linien und Kopien im Bild am Stück, mit `DDIC_ROP` jeweils verknüpft |
  | 13 | `DDI_MAP` (ab 1.4, vorläufig) | `struct ddi_map` | Modul für Ring 3 nennen, Register einblenden |

- **`struct ddi_info`** (26 Byte): `dev`, `rev` (wie bisher die ersten
  4 Byte), `ver` (`DDI_VERSION`, Haupt << 8 | Neben), `size` (gelieferte
  Byte), `caps` (`DDIC_FILL`, `DDIC_COPY`, `DDIC_CURSOR`, `DDIC_XMODE`, `DDIC_ROWS`, `DDIC_SYNC`, `DDIC_LIST`, `DDIC_LINE`, `DDIC_ROP`;
  vorgesehen `DDIC_STRETCH`, `DDIC_PATTERN`, `DDIC_MONO`),
  `bpps` (`DDIB_8/15/16/24/32`), `vendor` (PCI, 0 = ISA), `name`.
  Nach `DDI_SETUP` gelten `caps` für den eingestellten Modus (W32 hat den
  Zeiger nur in 256 Farben, Mystique nur mit freiem letzten KB).
- **Ablauf der Oberfläche** (`acc_setup` in `gui/gdi.c`): `DDI_SETUP` an
  `DISPLAY$`; angenommen -> `DDI_INFO`; fremde Hauptversion -> ohne
  Treiber; nur 4 Byte (Treiber vor der DDI) -> Füllen, Kopieren, Zeiger
  wie bisher; sonst nur, was `caps` meldet. GUI.LOG: „DDI: <Name>“ und
  „2D-Einheit (DDI), Bit (hex) <caps>“.
- **`DDI_ROWS`** (1.1, 22.12.2026, `docs/MULTIMEDIA.md` „Schnellere
  Ausgabe“ auf `main`): Puffer 8 + (h + 7) / 8 Byte, Bit i = Zeile y + i,
  Reihenfolge von oben nach unten. Ein Treiber mit eigener
  Kopierroutine bekommt den Auftrag über `ddi_rows_do()`
  (`drivers/gfxddi.h`) geschenkt; wer je Kopie auf die Karte warten
  müsste, schreibt eine eigene Fassung (`DDI_ROWS_OWN`, `m2_rows()` in
  `drivers/mga2d.h`). Ohne `DDIC_ROWS` schreibt die GUI alle Zeilen selbst.
- **`DDI_SYNC`** (1.2, 23.12.2026): bis 1.1 wartet jeder Auftrag, bis
  die Karte fertig ist – die CPU steht so lange. Meldet der Treiber
  `DDIC_SYNC` und ruft der Aufrufer nach `DDI_SETUP` einmal `DDI_SYNC`,
  dürfen `DDI_FILL`, `DDI_COPY` und `DDI_ROWS` vor dem Ende
  zurückkehren. Der Aufrufer ruft `DDI_SYNC` dafür selbst, bevor er in
  den Bildspeicher schreibt oder liest; Aufträge untereinander bleiben
  in der Reihenfolge. Jedes neue `DDI_SETUP` schaltet zurück auf
  Warten. Vor einem Sitzungswechsel (`DRV_GFX`), Schlaf und Entladen
  wartet der Treiber. Alte Treiber mit neuer GUI und umgekehrt: alles
  wie bisher. `S3VIRGE.SYS`,
  `MGA.SYS` und `MACH64.SYS` können es; W32 und CIRRUS warten weiter je Auftrag: 86Box
  rechnet deren Aufträge ohne Zeitbedarf schon beim Startbefehl
  (`vid_et4000w32.c`, `vid_cl54xx.c`), ein Gewinn ließe sich dort nicht
  messen. In der GUI genügt eine Stelle: `b8_bank` in `gui/gdi.c`
  kommt vor jedem Zugriff auf den Bildspeicher (256 Farben und mehr)
  vorbei und ruft `acc_sync`, wenn noch etwas läuft.
- **`DDI_LIST`** (1.3, 24.12.2026): viele kleine Aufträge in einem
  Aufruf, denn der Weg durch den Kernel kostet mehr als die Karte für
  eine Textzeile. Der Puffer enthält die Aufträge hintereinander,
  Bildpunkte gleich hinter ihrem Kopf, jede Bildzeile auf ein
  Doppelwort aufgefüllt; der Treiber stellt den Zustand der Einheit nur
  einmal ein. Eine Bitmap hat höchstens 1.792 Doppelworte.
  Meldet der Treiber `DDIC_SYNC` nicht, ist bei der Rückkehr alles
  gezeichnet. Ein Treiber mit `DDIC_LIST` bekommt in der GUI die Karte
  als maßgebliches Bild (`docs/GUI-NATIV.md` „Die Karte zeichnet
  selbst“). Alle können es: `MGA.SYS`, `W32.SYS`, `S3VIRGE.SYS`,
  `CIRRUS.SYS`, `MACH64.SYS`.
- **Zustand und Sitzungen** bleiben wie gehabt: `DH_GFXFG` (darf ich
  zeichnen?), `DRV_GFX` (Bild kommt/geht, Zeiger herstellen),
  `DH_GFXMODE` (eigene Modi). Lehnt der Treiber hinten ab
  (`FAPI_ERR_NOTREADY`), zeichnet die GUI selbst.
- **Neue Karte** = neuer Treiber, der `DH_GFXREG` ruft und die Aufträge
  beantwortet; an der GUI ändert sich nichts. Vorlage: `drivers/cirrus.c`
  (nur Ports, 286-tauglich) bzw. `drivers/mga.c` (PCI, linear).
- Geprüft (17.12.2026) in 86Box: asus386 mit Cirrus GD5434 (GUI.LOG
  „DDI: CIRRUS.SYS“, Fähigkeiten 0007), arb1374 mit ET4000/W32i
  („DDI: W32.SYS“, 0007), P3B-F mit Millennium II AGP („DDI: MGA.SYS“,
  000F), je 800×600 in 256 Farben mit Zeiger in Hardware; QEMU mit
  `-vga cirrus` (linearer Bildspeicher, den CIRRUS.SYS ablehnt) zeichnet
  wie ohne Treiber. Größe: Treiber je ~170 Byte mehr, DGROUP Kernel
  +14 Byte, GUI.EXE +16 Byte.
- 7.0: dieselben Aufträge und Strukturen hinter dem 32-Bit-GDI; die
  vorgesehenen Aufträge 6–9 kommen, sobald ein Treiber sie kann (zuerst
  einfarbige Bitmap für Text – dort liegt die meiste Zeit).
  In 7.x bleibt nur dieser hardwarenahe Teil (Miniport) im Kernel;
  USER/GDI laufen in Ring 3 über einem neutralen Anzeigedienst
  (`docs/GRAFIK-7X.md`).

### Zweiteilige Grafiktreiber – Grafik-DDI 1.4, **vorläufig** (6.9, 28.12.2026)

Entscheidung des Nutzers (28.12.2026): der geteilte Grafiktreiber kommt in
die 6.9 (vorher 6.99), zuerst für Matrox; Ziel ist eine gemeinsame
Treiberschnittstelle mit der 7.x. Die Nummern sind noch **nicht
festgeschrieben**: was 6.x und 7.x am Ende gemeinsam bekommen, wird mit den
übrigen Grafikfragen entschieden; endgültig festgelegt wird es in der 6.10
(Nutzer, 29.12.2026).

Seit 29.12.2026 auch S3, Cirrus, ATI Mach64 und Tseng W32 (Entscheidung des
Nutzers: „Alle, auch ATI und Tseng“); die Punkte hier nennen Matrox als
Beispiel, Unterschiede stehen unter „Die übrigen Karten“.

- **Ring 0** (`MGA.SYS`): Karte finden, Register und Speicher einblenden,
  Modi, Bildwiederholrate. Er kann weiter alles allein, wie bis 6.8.
- **Ring 3** (`MGA.GDR`, `\DOS\SYSTEM`, Quelle `gdr/mga.c`, Schnittstelle
  `include/gdr.h`): 2D-Einheit und Mauszeiger, im Programm der Oberfläche.
  Dieselben Aufträge `DDI_*`, aber als gewöhnlicher Fernaufruf statt als
  Kernelaufruf. Eine NE-DLL mit genau einem Codesegment ohne
  Verschiebungen; `gui/gdr.c` liest sie selbst, denn `DosLoadModule` legt für
  die erste DLL die Modultabelle des Kernels an (60 KB).
- **Eine Quelle**: beide zeichnen über `drivers/mga2d.h` und den Kartenkern
  `drivers/chip/mga.h`, den auch die 7.x benutzt (`docs/TREIBERKERN.md`).
- **Ausschalten**: `SET GUIRING3=0` vor dem Start der Oberfläche, dann
  zeichnet der Treiber in Ring 0. Ohne den Schalter gilt der Weg in Ring 3
  (Entscheidung des Nutzers, 29.12.2026: in 6.9 schon benutzen und testen;
  im ersten Stand vom 28.12. war es umgekehrt). Meldet ein Treiber `DDIC_MAP`
  nicht oder fehlt das Modul, bleibt ebenfalls alles beim Alten. GUI.LOG:
  „DDI: Ring 3 MGA.GDR“ bzw. „DDI: ohne Modul“.
- **`DDI_MAP`** (13, `struct ddi_map`): der Treiber nennt den Namen des
  Moduls und blendet dem Programm die Register ein (`DH_GFXMAP`).
- **Sitzungswechsel**: geht die Oberfläche nach hinten, legt der Kernel den
  Selektor der Register auf unbenutzten Speicher (`gmap_park` in
  `kernel/vgagfx.c`), auch mitten in einer Registerfolge. Das Modul merkt es
  an der Segmentgrenze und meldet `GDR_NOTREADY`; vorn holt die Oberfläche
  die Register mit `DDI_MAP` zurück und zeichnet neu.
- **Schutz**: das Programm sieht nur die Register der Karte. Damit es über
  sie keinen fremden Speicher erreicht, schaltet `MGA.SYS` die eigenen
  Buszugriffe der Karte ab.

Gemessen in 86Box (P3B-F, Pentium II 233, Millennium II, 1024×768,
16 Bit), Rechenzeit je Vorgang in µs, Median aus drei Läufen:

| Vorgang | bis 6.8 | 6.9 Ring 0 | 6.9 Ring 3 |
|---|---|---|---|
| Fläche 8×8 | 11,0 | 11,3 | 11,5 |
| Kopie 40×16 auf dem Bildschirm | 30,2 | 31,3 | 22,9 |
| Fenster rollen, eine neue Zeile | 349 | 345 | 316 |
| Textzeile, 60 Zeichen | 305 | 299 | 289 |
| Bild 300×200 | 4.524 | 4.524 | 4.519 |
| Fenster neu zeichnen, 30 Zeilen | 9.086 | 8.898 | 8.624 |
| schräge Linie (ohne Linienauftrag, siehe unten) | 1.262 | 1.336 | 1.389 |

Der Gewinn ist der gesparte Kernelaufruf, rund 7 µs. Weil `DDI_LIST` die
Aufträge schon sammelt, fällt er nur bei einzelnen Aufträgen auf. Die
Rechenzeit der Karte lässt sich in 86Box nicht vergleichen: sie läuft dort in
einem eigenen Thread des Gastgebers und schwankt um die Hälfte, davon sind
auch Linien und Flächen betroffen, wenn die Warteschlange voll ist.
Speicher: Treiber und GUI.EXE 8 KB mehr, das Modul in Ring 3 weitere 12 KB.

Geprüft in 86Box (P3B-F): Millennium, Millennium II, Mystique, Mystique 220
in 8, 16 und 32 Bit; elf Zufallsbilder und ein gestrecktes Video auf der Karte
punktgleich mit 6.8, in Ring 0 und Ring 3 (nicht jede Karte in jeder
Farbtiefe); Sitzungswechsel mitten im Zeichnen, Start im Hintergrund,
Abbruch mit KILL, `DEVLOAD /U`, DOS-Box, 1152×864 mit `/R:75`. In QEMU (Cirrus,
ohne Modul) startet die Oberfläche wie bisher. Nicht geprüft: echte Karten.

Dabei berichtigt: nach `DEVLOAD /U MGA` blieb das Bild der Oberfläche schwarz
(auch schon in 6.8), jetzt zeichnet die CPU weiter. Und viele Flächen über das
ganze Bild hintereinander überschritten die Frist von 200 ms, danach zeichnete
die Karte gar nicht mehr; die Frist ist jetzt 1 s.

#### Die übrigen Karten (29.12.2026)

| Treiber (Ring 0) | Modul (Ring 3) | Kern | Schicht | Fenster des Moduls |
|---|---|---|---|---|
| `S3VIRGE.SYS` | `S3V.GDR` | `chip/s3v.h` | `drivers/s3v2d.h` | Register 12 KB, Bilddaten 4 KB |
| `CIRRUS.SYS` | `CL.GDR` | `chip/cl.h` | `drivers/cl2d.h` | B8000h, A0000h |
| `MACH64.SYS` | `M64.GDR` | `chip/m64.h` | `drivers/m642d.h` | Registerseite 4 KB |
| `W32.SYS` | `W32.GDR` | `chip/w32.h` | `drivers/w322d.h` | BF000h, B8000h |
| `S3.SYS` | `S3.GDR` | `chip/s3t.h` | `drivers/s32d.h` | Register 64 KB hinter 16 MB (868, 968, Trio64V+/V2) |
| `TDFX.SYS` | `TDFX.GDR` | `chip/tdfx.h` | `drivers/tdfx2d.h` | 2D-Register und Bilddaten 4 KB |

- **`VMSVGA.SYS` (VMware, 29.12.2026) hat kein Modul** und meldet weder
  `DDI_LIST` noch `DDIC_ROP`: ob die Karte fertig ist, sagt nur ein Port, den
  Ring 3 nicht lesen darf; Text, Bilder und Verknüpfungen kann sie nicht; und
  der Bildspeicher einer VM ist für die CPU so schnell wie jeder andere. Es
  bleibt bei Kopien, Flächen (wo gemeldet), Zeiger und Auflösungen.
- **Gemeinsam für alle**: `drivers/gfx2d.h` prüft die Aufträge, wartet und
  zerlegt `DDI_LIST`; `gdr/gdrmain.h` ist der Rumpf der Module. Eine neue
  Karte liefert nur ihren Kern und die zehn Funktionen, die oben in
  `gfx2d.h` stehen, und eine Hülle in Ring 0. (Matrox hat dafür das ältere
  `mga2d.h`.)
- **Der Mauszeiger bleibt im Treiber** (`ddi_map.curs_ok` = 2): seine Register
  liegen bei S3, Cirrus und Tseng hinter Indexports, die auch der Kernel
  benutzt. Die Oberfläche schickt `DDI_CURSOR` und `DDI_CURPOS` dann weiter an
  `DISPLAY$`; `curs` ist das zweite Fenster des Moduls.
- **Cirrus**: in Ring 3 gibt es keine Ports. Ab dem GD5429 zeigt die Karte die
  Register ihrer 2D-Einheit bei B8000h (SR17h Bit 2), das schaltet der Treiber
  bei `DDI_MAP` ein und beim Sitzungswechsel aus. GD5426 und GD5428 können es
  nicht, dort zeichnet weiter der Treiber.
- **Tseng**: ebenso bei B8000h (CRTC 36h Bit 3); bisher schaltete jeder Auftrag
  das Fenster ein und aus, jetzt bleibt es an, solange die Oberfläche vorn ist.
- **Ältere S3** (`S3.SYS`, später am 29.12.2026): Karten, deren Register nur
  Ports sind (801 bis Vision864, 964, Trio32, Trio64), zeichnen weiter im
  Treiber. Er meldet dem Kernel außerdem den linearen Bildspeicher, den das
  BIOS verschweigt (`DH_GFXLIN`), `docs/TREIBER.md`.
- **Buszugriffe**: bei S3 und ATI schaltet der Treiber sie wie bei Matrox ab;
  Cirrus und Tseng haben keine. Bei 3dfx ebenfalls ab.
- Auf den Setup-Disketten liegen die Module auf Diskette 1 (`SYSFILES`),
  die Treiber dazu auf 5; `S3.*` und `TDFX.*` auf 8.

Rechenzeit je Vorgang in µs, bis 6.8 und 6.9 in Ring 3 (86Box P3B-F,
Pentium II 233, 800×600, 16 Bit, Median aus drei Läufen):

| Vorgang | Trio3D/2X | GD5446 | Rage Pro | W32p |
|---|---|---|---|---|
| Fläche 8×8 | 13,5 → 13,2 | 14,9 → 14,3 | 12,2 → 12,9 | 12,2 → 13,9 |
| Kopie 40×16 auf dem Bildschirm | 32,8 → 23,6 | 34,7 → 26,2 | 37,2 → 27,6 | 32,8 → 24,3 |
| Fenster rollen, eine neue Zeile | 392 → 390 | 364 → 338 | 382 → 350 | 649 → 500 |
| Textzeile, 60 Zeichen | 313 → 298 | 316 → 304 | 328 → 318 | 612 → 472 |
| Fenster neu zeichnen, 30 Zeilen | 9.310 → 8.858 | 9.405 → 9.033 | 9.744 → 9.433 | 18.119 → 13.951 |
| schräge Linie (ohne Linienauftrag, siehe unten) | 1.912 → 1.834 | 2.287 → 2.130 | 1.570 → 1.750 | 1.565 → 2.014 |

Bei Tseng rechnet `w32_bits` die Textbits jetzt je Zeile im eigenen Segment um
und schickt Doppelworte statt Byte; der erste Entwurf mit einzelnen Byte war in
Ring 3 um 21 % langsamer als 6.8 (jeder Zugriff lud ein Segment). Speicher
mehr als 6.8: 16 bis 20 KB, davon 4 bis 8 KB im Treiber. Die Wartezeit auf
die Karte ist bei S3 in 86Box nicht vergleichbar: der Emulator hält die
CPU an, wenn CMD_SET bei voller Warteschlange geschrieben wird, und der alte
Treiber schrieb es bei jeder Fläche, der neue nur bei Änderung.

Geprüft in 86Box, jeweils elf Zufallsbilder punktgleich mit 6.8 (Karten in
`docs/TREIBER.md`), je eine Karte aller fünf Familien auch mit gestrecktem
Video (Matrox siehe oben), 15 Sitzungswechseln mitten im Zeichnen und
`DEVLOAD /U` aus einer Textsitzung, danach zeichnet die CPU weiter. Nicht
geprüft: echte Karten, True Color bei Tseng (kein BIOS in 86Box bietet es an).

#### Schräge Linien (29.12.2026, Wunsch des Nutzers)

Bis dahin zerlegte `gdi.c` eine schräge Linie in Flächen, oft eine je
Bildpunkt; bei ATI und Tseng war das über das Modul sogar langsamer als in
6.8. Jetzt gibt es dafür einen Auftrag, `struct ddi_lline` in `DDI_LIST`
(Art `DDIL_LINE`, 18 Byte). Er ist wie die ganze zweiteilige Schnittstelle
**vorläufig bis 6.10**; `GUI.EXE` schickt ihn nur, wenn der Treiber
`DDIC_LINE` meldet, sonst zeichnet sie wie bisher.

- **Inhalt**: Anfang, Zahl der Punkte, Farbe, setzen oder XOR und die Werte
  des Bresenham-Verfahrens. `e` ist der Fehler für den ersten Schritt: nach
  jedem Punkt kommt `ai` dazu, ist `e` dann größer als 0, geht es in der
  Nebenrichtung weiter und `ad` wird abgezogen. Beschneiden erledigt die
  Oberfläche und gibt den passenden Fehlerwert mit; deshalb hat die Linie auch
  hinter einem Fenster dieselben Punkte.
- **Die Karte zeichnet dieselben Punkte wie die CPU.** Kann sie eine Linie
  nicht genau so, gibt der Kern 0 zurück, und `g2_runs` in
  `drivers/gfx2d.h` setzt sie aus waagerechten oder senkrechten Stücken
  zusammen. Die Oberfläche merkt davon nichts.
- Waagerechte und senkrechte Linien bleiben Flächen, breite Stifte und Muster
  zeichnet wie bisher die Oberfläche.

| Karte | Linie in der Karte | Aus Stücken |
|---|---|---|
| Matrox (alle) | `LINE_CLOSE`, Werte unverändert in AR0, AR1, AR2 | – |
| S3 ViRGE bis Trio3D/2X | 2D-Linie: Anfang und Steigung als Bruch je Zeile (`chip/line.h` rechnet um) | True Color; Linien, bei denen der Bruch einen Punkt verschöbe (6 von 100 im Zufallstest) |
| ATI Mach64 | `DST_BRES_ERR`, `_INC`, `_DEC` | – |
| Tseng ET4000/W32p | Linie der MMU (Fehler, Delta) | `ad` über 4.095 (Register mit 12 Bit); ET4000/W32 und W32i haben keine Linie |
| 3dfx Banshee, Voodoo3 | Linie zwischen zwei Endpunkten (`tdfx_bres`, siehe unten) | Strecke über 4.095 Punkte oder Endpunkt außerhalb von ±4.096 |
| Cirrus GD54xx | keine | alle |

**3dfx**: die Karte bekommt nur Anfang und Ende und beginnt immer mit dem
halben Fehler. Der Kern rechnet eine beschnittene Linie deshalb bis zu ihrem
Anfang zurück, lässt sie von dort zeichnen und beschneidet sie auf der Karte
auf das verlangte Stück. Soll bei Gleichstand schon der Schritt zur Seite
kommen, zeichnet die Karte dieselbe Linie vom anderen Ende her. Einen eigenen
Startwert (Register bresError0) gibt es auch, 86Box bildet ihn bei Linien
aber nicht nach.

**„CAD-Modus“ der Matrox**: den gibt es nicht als Betriebsart des Chips.
Matrox lieferte zur Millennium eigene CAD-Treiber (DynaView für AutoCAD und
MicroStation, „MGA CAD Drivers“ im Handbuch der Karte). Eine eigene
Linienart dafür kennt das Datenblatt des MGA-2064W nicht, nur die Linie von
oben, mit Schattierung und Z-Puffer für 3D. Für die Oberfläche bleibt davon genau die Linie.

Gemessen in 86Box (P3B-F, Pentium II 233, 16 Bit), Rechenzeit der CPU für
dieselbe Linie wie in den Tabellen oben, in µs, Median aus drei Läufen:

| Karte | bis 6.8 | 6.9 vor dem Linienauftrag | 6.9 mit Linie, Ring 3 |
|---|---|---|---|
| Millennium II, 1024×768 | 1.262 | 1.389 | 16 |
| Trio3D/2X, 800×600 | 1.912 | 1.834 | 20 |
| Rage Pro, 800×600 | 1.570 | 1.750 | 17 |
| W32p, 800×600 | 1.565 | 2.014 | 18 |
| GD5446, 800×600 (Stücke) | 2.287 | 2.130 | 375 |

Auch mit Warten auf die Karte sind es höchstens 28 µs, beim GD5446 501; echte
Karten brauchen länger als der Emulator. Die übrigen Vorgänge sind unverändert.

#### Verknüpfungen auf der Karte (29.12.2026, Wunsch des Nutzers)

„Da, wo die HW es hergibt, wird es genutzt“: Alle fünf Familien können beim
Zeichnen Quelle und Bild verknüpfen (UND, ODER, XOR, umkehren …). Bis 6.8
nutzte die Oberfläche davon nur XOR bei Flächen; für alles andere las die CPU
das Bild von der Karte, rechnete und schrieb es zurück. Meldet der Treiber
`DDIC_ROP`, gilt in `DDI_LIST` zusätzlich:

- **Bits 4–7 von `fl`** jedes Auftrags nennen die Verknüpfung (`DDL_ROP(r)`).
  Das Ergebnis ist je Bit das Bit `Quelle << 1 | Bild` von `r`, also das
  untere Halbbyte der Rasteroperation von Windows: 8 UND, 14 ODER, 6 XOR,
  2 Bild und nicht Quelle. 0 heißt wie bisher: kopieren, bei Flächen und
  Linien XOR nach Bit 0.
- **`struct ddi_lcopy`** (Art `DDIL_COPY`) kopiert ein Rechteck im Bild wie
  `DDI_COPY`, auch überlappend, aber in der Reihenfolge der Liste und mit
  Verknüpfung.

| Karte | Womit |
|---|---|
| Matrox | `BOP` in DWGCTL, Quelle als Zahl der Karte (`MG_MIX`) |
| S3 ViRGE bis Trio3D/2X | Rasteroperation in CMD_SET; Text mit Hintergrund in True Color in zwei Durchgängen |
| Cirrus GD54xx | GR32 (`cl_rops`) |
| ältere S3 (801 bis Trio64V2) | Vorder- und Hintergrund-Mix (`s3a_rop`) |
| ATI Mach64 | `DP_MIX` (`m64_mixes`) |
| 3dfx Banshee, Voodoo3 | Rasteroperation im Befehlswort |
| Tseng ET4000/W32 | FGROP/BGROP der MMU |

Die Oberfläche (`gui/gdi.c`) schickt damit an die Karte: `BitBlt` mit
Verknüpfung aus farbigen und einfarbigen Bitmaps und vom Bildschirm auf den
Bildschirm (`blt_rop`; so entstehen Symbole und Masken), Muster und
Schraffuren mit Verknüpfung oder durchsichtig (`pat_rop`), Flächen, Rahmen
und Linien mit seltenen ROP2 (`rop_rect`, `cfill`, `fline`). Ausgenommen ist
nur, was in 256 Farben über die Gegenfarbe läuft (Tabelle `inv8`), und in
True Color und 555, was das ungenutzte Byte oder Bit setzen würde.

Dazu zwei Dinge, die nur die Oberfläche betreffen:

- **Hintergrund unter Menüs und Listen** (`CS_SAVEBITS`, `sv_card`): er liegt
  jetzt hinter dem Bild im Speicher der Karte, statt über den Bus in den
  Hauptspeicher und zurück zu wandern. `acc_setup` nennt dem Treiber dafür
  ein höheres Bild; lehnt er ab, bleibt es beim alten Weg.
- **Strecken** (`blt_str`): die Quellpunkte einer Zeile werden einmal
  ausgerechnet statt für jeden Bildpunkt neu, gleiche Zeilen kopiert die
  Karte (`DDIL_COPY`).

Gemessen in 86Box (P3B-F, Pentium II 233, 16 Bit, 800×600, W32p 640×480),
Rechenzeit der CPU in µs, 6.9 davor -> danach, Median aus zwei Läufen:

| | Millennium II | Trio3D/2X | GD5446 | Rage Pro | W32p |
|---|---|---|---|---|---|
| Maske und Bild 16×16 (Symbol) | 582 -> 87 | 1.437 -> 104 | 322 -> 104 | 338 -> 104 | 278 -> 117 |
| Bild mit XOR 40×40 | 1.004 -> 112 | 2.097 -> 134 | 887 -> 124 | 992 -> 204 | 644 -> 133 |
| Bild mit UND 200×150 | 9.819 -> 1.317 | 14.570 -> 1.458 | 16.113 -> 1.415 | 13.627 -> 3.069 | 9.809 -> 1.439 |
| Bildschirm auf Bildschirm mit XOR 100×60 | 10.223 -> 18 | 20.558 -> 19 | 19.024 -> 19 | 19.251 -> 18 | 10.229 -> 19 |
| Rahmen aus XOR-Muster | 2.957 -> 370 | 5.783 -> 463 | 2.233 -> 501 | 2.304 -> 398 | 2.024 -> 625 |
| Schraffur, durchsichtig, 100×80 | 3.651 -> 132 | 7.167 -> 174 | 5.030 -> 364 | 4.334 -> 170 | 3.385 -> 393 |
| Bild umgekehrt 40×40 | 591 -> 112 | 613 -> 134 | 606 -> 124 | 684 -> 204 | 613 -> 134 |
| einfarbige Bitmap 64×64 | 614 -> 93 | 653 -> 123 | 639 -> 134 | 852 -> 108 | 650 -> 245 |
| Fokusrahmen | 1.886 -> 588 | 2.583 -> 610 | 837 -> 616 | 880 -> 597 | 817 -> 643 |
| Muster 20×20 | 274 -> 151 | 284 -> 161 | 280 -> 171 | 298 -> 154 | 284 -> 184 |
| Strecken 100×75 auf 200×150 | 102.843 -> 2.696 | 102.095 -> 2.922 | 104.295 -> 2.930 | 101.579 -> 4.051 | 102.809 -> 2.925 |
| Fenster 150×200 öffnen und schließen | 18.107 -> 9.922 | 22.565 -> 9.366 | 20.486 -> 9.422 | 21.357 -> 9.810 | 21.484 -> 14.939 |

Ellipsen, breite und gepunktete Linien, Text und unverknüpfte Bitmaps
kosten so viel wie vorher (bis 7 % mehr).

Lesen vom Bildschirm (`BitBlt` in eine Bitmap, 100×100, Mikrosekunden,
P3B-F, 6.8 -> jetzt): Millennium II 2.019 -> 1.818, Trio3D/2X 3.947 ->
3.750, GD5446 3.563 -> 3.345. `blt_read` (`gui/gdi.c`) holt die Zeilen gleich
von der Karte in die Bitmap, so viele am Stück, wie in die Bank passen, und
richtet die Zugriffe auf die Karte aus (`rd_rows` in `gcrt.asm`); vorher ging
jede Zeile erst in den Schatten und von dort in die Bitmap. Den Rest kostet
der Bus: die CPU wartet auf jedes Doppelwort. Was schon im Schatten steht,
kommt weiter von dort.

ISA-Karten am 386DX/40 (asus386, 640×480×8, Millisekunden, 6.8 -> jetzt):

| Vorgang | Cirrus GD5434 | Tseng W32i |
|---|---|---|
| Bild mit XOR 40×40 | 3,4 -> 0,9 | 3,6 -> 1,1 |
| Bild mit UND 200×150 | 38 -> 6 | 45 -> 5 |
| Bildschirm auf Bildschirm mit XOR 100×60 | 37 -> 0,3 | 44 -> 0,3 |
| Rahmen aus XOR-Muster | 25 -> 6 | 25 -> 7 |
| Schraffur, durchsichtig, 100×80 | 30 -> 5 | 31 -> 5 |
| Strecken 100×75 auf 200×150 | 1.297 -> 28 | 1.298 -> 28 |
| Fenster 150×200 öffnen und schließen | 148 -> 119 | 221 -> 177 |
| Ellipse 100×80 | 19,8 -> 19,3 | 16,3 -> 17,3 |
| Lesen vom Bildschirm 100×100 | 8 -> 6 | 9,5 -> 7,5 |

Auf dem W32i kosteten viele kleine Flächen (Ellipsen, breite Linien) mit dem
zweiteiligen Treiber zuerst rund 20 % mehr als in 6.8: jede schrieb alle
Register der Einheit. `w32_fill` schreibt jetzt für die nächste Fläche nur
noch Farbe, Größe und Ziel. Dasselbe auf der Matrox (Ellipse 21 %,
breite Linien 15 % über 6.8): `mga_next` für Flächen, die in der Liste
aufeinander folgen, jetzt gleichauf mit 6.8 (bis 2 %).

**Geprüft in 86Box**, Punkt für Punkt gegen 6.8 mit den beiden Korrekturen
unten: neun Szenen aus zufälligen Verknüpfungen, Mustern, Symbolen, Linien,
gestreckten Bildern und Fenstern mit `CS_SAVEBITS`, jeweils mit Ausschnitt.
P3B-F: Millennium II (8, 16, 32 Bit, auch Ring 0), Trio3D/2X (8, 16, 32 Bit),
GD5446 und Rage Pro (8, 16 Bit), W32p (8, 16 Bit). 386DX/40 mit ISA-Karten:
GD5428, W32 und W32i (8 Bit), GD5426, GD5434 und W32i (16 Bit). Einziger
Unterschied: in True Color hebt die Karte jetzt auch den Hintergrund großer
Fenster auf (über 64 KB), vorher zeichnete das Programm darunter neu.
Sitzungswechsel auf allen fünf Familien. Echte Karten: nicht geprüft.

Dabei gefunden und behoben, beide auch in 6.8.1:

- `StretchBlt` mit einer anderen Verknüpfung als Kopieren rechnete in High
  und True Color mit der Verknüpfung des vorigen `BitBlt` (`mint` in
  `blt_i` nicht gesetzt).
- Eine Kopie im Bild überholte Aufträge, die noch in der Liste lagen
  (`gdi_move`): einzelne Punkte fehlten danach.

Offen: gepunktete und breite Linien zeichnet weiter die CPU. Beim Schließen
eines Fensters wird das darunter aktivierte ganz neu gezeichnet, auch wenn
nur ein Stück verdeckt war (`activate`, `self_new`).
Preis: GUI.EXE wächst um 320 Byte, Treiber und Module um je 1 bis 2 KB.

Geprüft: der Linienkern der S3 mit 1.000.000 Zufallslinien gegen die Regel
ohne Abweichung; in 86Box je Karte acht Bilder mit je 600 Linien (Ausschnitt-
bereiche, setzen, XOR, umkehren, Anfang und Ende weit außerhalb, Mischung mit
Flächen, Text und Kopien) punktgleich mit 6.8, in Ring 0 und Ring 3:
Millennium und Millennium II, Mystique, Trio3D/2X, Mach64 GX, VT2 und Rage
Pro, GD5446, W32p; 8, 16 und 32 Bit, nicht jede Karte in jeder Farbtiefe. Die
W32i (386DX/40, 256 Farben, Ring 3) zeichnet dieselben Bilder wie 6.8 auf der
W32p. Dazu die elf Zufallsbilder von oben auf je einer Karte aller fünf
Familien und 20 Sitzungswechsel auf Matrox und S3. Nicht geprüft: echte Karten.

### Drucker – Druck-DDI 1.0, umgesetzt (17.12.2026)

Bis 17.12.2026 erzeugte GUI.EXE die Seite als Raster (`gui/print.c`) und
setzte sie selbst in PCL oder PostScript um; ein neuer Drucker hieß Code
in der GUI. Seit der Druck-DDI (Entscheidung des Nutzers: jetzt auf
`main`, kommt mit 6.7):

- **Aufteilung wie bei Windows 3.1, nur einfacher:** GDI rastert weiter
  selbst (eine Stelle für alle Drucker, gleiche Ergebnisse wie am
  Bildschirm), das Druckmodul setzt nur Rasterzeilen in die Sprache des
  Druckers um. Anschluss, Spooler (PRINT), Abbrechen-Dialog, Dialoge und
  WIN.INI bleiben in der GUI.
- **Druckmodul = NE-DLL ohne Datensegment** in `\DOS\SYSTEM` (`*.PDR`),
  geladen mit `DosLoadModule` (FAPI 67h); einziger Einsprung `PDIENTRY`
  (fern, pascal) mit einer Anforderung `struct pdi_req` – wie `drv_req`
  bei den Gerätetreibern, neue Befehle und Felder nur hinten. Das Modul
  hält keinen Zustand außer im **Arbeitsbereich des Auftrags** (`work`,
  Größe aus `PDI_INFO`, von der GUI angelegt und genullt); mehrere
  Aufträge gleichzeitig gehen damit von selbst. Gebaut mit `-mc -zc -zu
  -zdp -2` (Texte im Code, DS bleibt das des Aufrufers, 286-Code für
  5.x); build.sh bricht ab, wenn ein Modul Daten bekommt. Lehre: mit
  `-zdf` lud Watcom DS um und gab es nicht zurück – die GUI stürzte
  danach in ihrer eigenen Protokollfunktion ab.

  | Befehl | Bedeutung |
  |---|---|
  | `PDI_INFO` (0) | Gerät `dev` -> `struct pdi_info`: Version, Größe, Zahl der Geräte, Arbeitsbereich, Fähigkeiten (`PDC_COLOR` immer farbig, `PDC_COLOROPT` Farbe wählbar, `PDC_PS` PostScript-Escapes, `PDC_COPIES`), höchste und Vorgabe-Auflösung, Name, Technik (GETTECHNOLOGY) |
  | `PDI_START` (1) | Auftrag beginnt, Kopf ausgeben |
  | `PDI_PAGE` (2) | Seite beginnt, Rasterzeilen folgen |
  | `PDI_ROWS` (3) | n Zeilen ab y: Zeiger je Ebene (1 = schwarz, 3 = C/M/Y), Byte je Zeile, 1 Bit je Punkt (1 = Punkt, Füllbits 0) |
  | `PDI_ENDPAGE` (4) | Seite fertig |
  | `PDI_END` / `PDI_ABORT` (5/6) | Auftrag fertig bzw. abgebrochen |
  | `PDI_ESCAPE` (7) | Escape durchreichen; `rc` = `PDIR_RAW`: die GUI hängt die Daten roh an (PASSTHROUGH, bei PostScript in die Seite) |

  Jeder Befehl trägt die aktuellen Einstellungen (`struct pdi_job`:
  dpi, Papier, Lage, Kopien, Farbe, Maße in Punkten, Ausgabe an LPT/COM,
  Titel) – ResetDC kann zwischen den Seiten umstellen. Ausgabe ohne
  Rückruf: die GUI gibt vor jedem Befehl mindestens `PDI_OUTMIN` (4 KB)
  in ihrem Puffer, eine Zeile bis `PDI_BPRMAX` (512 Byte = 4096 Punkte)
  passt in jeder Sprache hinein; passt es nicht, meldet das Modul
  `PDI_ERR_SPACE`.
- **Druckerliste**: `gui/pdi.c` sucht beim ersten Gebrauch alle `*.PDR`
  in `\DOS\SYSTEM` des GUI-Laufwerks, lädt sie nach Namen geordnet und
  fragt die Geräte mit `PDI_INFO` ab (bis 4 Module, 8 Geräte); die Liste
  nimmt print.c für Druckerwahl, CreateDC, DEVMODE und WIN.INI (wie
  Windows: `device=Name,ATPCL,LPT1:`, Treibername bleibt `ATPCL`).
  Ohne Modul gibt es keinen Drucker (CreateDC 0, PrintDlg
  PDERR_NODEFAULTPRN).
- **Erste Module**: `PCL.PDR` („AT-DOS Laserdrucker“, „AT-DOS
  Farbdrucker“, 2 KB) und `PS.PDR` („AT-DOS PostScript-Drucker“, 4 KB),
  aus print.c herausgelöst, auf Diskette 3 neben GUI.EXE. GUI.EXE wurde
  10 KB kleiner, DGROUP +128 Byte (a410h -> a490h).
- Geprüft in QEMU (reine Programmlogik, kein 86Box nötig): W16TEST
  schreibt W16TEST.PRN, W16TESTC.PRN, W16TESTP.PS und W16TESTQ.PS **Byte
  für Byte gleich** wie vor dem Umbau (147 OK, 1 bekannter Fehler wie
  vorher), R_PRN.LOG gleich.
- Neue Drucker (HP DeskJet, PCL 5 mit Text)
  brauchen nur ein Modul. Gilt auch für 5.x (Module sind 286-Code) und
  für 7.0 (GDI32 rastert ebenso, die Befehle bleiben).
- **Druck-DDI 1.1** (26.12.2026, 6.8, mit den Nadeldruckern
  `DOTMATRX.PDR`; Module für 1.0 laufen unverändert, ihre Ausgabe ist
  Byte für Byte gleich geblieben):
  - `pdi_info.res[4]`: Auflösungen des Geräts, höchste zuerst. Dialoge,
    DEVMODE, WIN.INI und `DeviceCapabilities` richten sich danach; leer
    heißt 300/150/75. Bis dahin standen die drei Werte fest in print.c.
  - `PDI_MORE`: ein Modul darf mehr ausgeben, als in den Puffer passt. Ein
    Streifen von 24 Zeilen hat 4,3 KB je Farbe, `PDI_OUTMIN` sichert nur
    4 KB zu. Die GUI holt ab und wiederholt den Aufruf.
  - `PDC_PORTRAIT`: die GUI dreht Querseiten (`page_rot`, in Streifen bis
    60 KB, unter Speichermangel kleiner). `job` beschreibt dann das Blatt
    hochkant, die Ränder bleiben die des Blatts.
  - `PDC_FANFOLD`: Endlospapier 8 1/2 × 12 Zoll (`DMPAPER_FANFOLD_STD_GERMAN`).
  - Ohne `PDC_COPIES` wiederholt die GUI die Seite. Das Bit gab es schon,
    ausgewertet wurde es nicht, weil beide alten Module es melden.
  - Bis 12 Geräte (`NPDV`). Fehlt der Drucker aus der WIN.INI, gilt der
    Laserdrucker, nicht das erste Modul der Liste.
- Offen für den Nutzer: zusätzlich echte Win-3.1-Druckertreiber
  (`HPPCL.DRV`, `PSCRIPT.DRV` …) laden? Das wäre die DDI von Windows
  selbst (Enable/Output/StretchBlt …) – viele Drucker auf einen Schlag,
  aber großer Aufwand und fremder Code; Vorschlag: höchstens später.

### Übrige Klassen – Durchgang 17.12.2026

Auftrag des Nutzers (17.12.2026, „Ja“): Ton/CD-Audio, Maus/Tastatur,
seriell und USB nach den DDI-Regeln durchgehen und wo nötig nachziehen,
alles noch in 6.x (Grundsatz oben).

**Ton – Ton-DDI 1.0 (festgeschrieben).** `DH_AUDREG` (13) meldet den
Treiber als Audiogerät, Aufträge kommen als `DRV_AUDIO` mit `struct
aud_req` (`include/drv.h`): `AR_CHECK` … `AR_RECSTOP` (0–15) behalten
ihre Nummern und Bedeutung, neue nur hinten. Fähigkeiten statt Namen
gibt es schon: `AR_CAPS` -> `AUDCAP_*` (`include/fapi_abi.h`: OPL2/3,
MPU-401, AWE, Aufnahme …), Name der Karte über `AR_INFO`. Neu nur
`DRV_INFO` (Klasse `DRVC_AUDIO`, Port, IRQ, 8-Bit-DMA). Ein zweiter
Tontreiber (AC'97, ES1371, HDA; seit 30.12.2026 auch in 6.9) schreibt gegen genau diese
Aufträge; FAPI 4Fh und MMSYSTEM ändern sich dafür nicht.
Nachtrag für 6.8 (26.12.2026): WSS.SYS, PAS16.SYS, ESS.SYS und GUS.SYS
bestätigen das – kein neuer Auftrag, keine Änderung an FAPI, Box oder
Oberfläche. Gemeinsames steht in `drivers/audlib.h`; `DH_AUDREG` mit
BX = 1 fragt, ob schon ein anderer Tontreiber gemeldet ist
(`docs/TREIBER.md` „Ältere Soundkarten“).
**Ton-DDI 1.1** (6.8, 26.12.2026): MIDI-Eingang mit `AR_MIDIIN` (16) und
`AR_MIDIREAD` (17), gemeldet durch `AUDCAP_MIDIIN`; ein Treiber ohne
Eingang ändert nichts.
**CD-Audio**: `DRV_CDAUDIO` mit `drivers/cdaudio.h` in allen
CD-fähigen Plattentreibern, `DRVF_CDAUDIO` in `DRV_INFO` – festgeschrieben.
Nachtrag für 6.7 (24.12.2026, Treiberschnittstelle 1.2): Unterbefehl
`CDA_READ` (80h, READ CD) liest Audiorahmen roh; `cda_cdb()` baut auch ihn.
Der Kernel reicht ihn als `DH_CDDA` (50) an ISO9660.IFS weiter
(`docs/MULTIMEDIA.md` „Audio-CD als WAV-Dateien“). Ein Treiber ohne
`CDA_READ` antwortet `DRV_ERR_CMD`.

**Maus – Maus-DDI 1.0 (festgeschrieben).** `DH_MOUREG` (9: Tasten, Art
wie INT 33h 24h, IRQ) und `DH_MOUEVENT` (10: Tasten `MOU_*`, dx/dy in
Mickeys aus der Interruptroutine) bleiben, wie sie sind; MOUSE.SYS
beantwortet jetzt `DRV_INFO` (Klasse `DRVC_INPUT`, „PS/2-Maus“, „Serielle
Maus“, „Busmaus“).Für absolute
Lage (Tablett, VirtIO-Eingabe) kommt ein **neuer** DevHlp hinten dazu.

**Maus-DDI 1.1** (6.8, 26.12.2026): `DH_MOUEVENT2` (52) ist
`DH_MOUEVENT` mit Mausrad: DL = Tasten, DH = Rasten mit Vorzeichen (> 0 zum
Benutzer hin, also abwärts). Ein Treiber ohne Rad ruft weiter
`DH_MOUEVENT`, das bleibt, wie es ist; ein Kernel vor 6.8 kennt 52 nicht.

**Maus-DDI 1.2** (6.10, 31.12.2026, `DRV_VERSION` 1.13): `DH_MOUABS` (57) nimmt
eine Stelle im Bild statt Schritten, und die drei Mausaufrufe sagen im
Ergebnis, was die Sitzung vorn haben will (`MOUR_REL`, `MOUR_ABS`). Erster
Benutzer ist `MOUSE.SYS` in virtuellen Maschinen (`docs/TREIBER.md` „Freie
Maus“). Ältere Treiber übergehen das Ergebnis wie bisher.

**Tastatur – `DH_KBDEVENT` 1.0 (festgeschrieben 21.12.2026).** Die
Tastatur am Tastaturcontroller gehört weiter dem Kernel (IRQ 1,
`kernel/kbd.c`, Belegungen aus `.KBL`). Eine Tastatur, die nicht dort
hängt (USB-HID, später VirtIO-Eingabe), meldet ihre Tasten mit
`DH_KBDEVENT` (47): BX = Scancode Satz 1, ein E0h-Vorsatz steht im
oberen Byte (0 = nur abfragen); der Kernel gibt sie an `kbd_irq`, so
dass Belegung, Sitzungswechsel, Strg+Alt+Entf und die Boxen (INT 9)
ohne Änderung weiterlaufen – wie die USB-Tastaturemulation im BIOS, nur
ohne SMI. Rückgabe AX: LEDs (Bit 0 Rollen, 1 Num, 2 Feststell) | Rate
und Verzögerung wie Befehl F3h << 8 – die Wiederholung macht der
Treiber selbst. Erster Abnehmer `USBHID.SYS`.

**Seriell – Seriell-DDI 1.0 (festgeschrieben 23.12.2026).** COM1–4
bedient der Kernel selbst (16550 im Abfragebetrieb, `com_io`, belegt von
der seriellen Maus über `com_busy`). Treiber mit eigenen Anschlüssen
(USB-seriell, Mehrfachkarten) melden jeden davon mit `DH_COMREG` (49,
`include/comddi.h`) an: BX = `struct com_reg` (`version`/`size`,
Einsprung `io_off`, eigene Nummer `unit`), Rückgabe ist der Name als
Zahl (4 = COM5 … 8 = COM9, der niedrigste freie; FFFFh = kein Platz).
BX = 0 mit CX = Anschluss meldet ihn ab, etwa nach dem Abziehen – das
darf auch aus dem Nachlauf (`DH_POLL`) kommen.

Der Kernel ruft den Einsprung fern mit DS = Daten des Treibers und ES:BX
= `struct com_io`, immer aus einer Aufgabe, der Treiber darf also
schlafen. Vier Befehle: `CM_READ` (abholen, was da ist), `CM_WRITE`
(nehmen, was gerade geht), `CM_SET` (Baud als Zahl, Datenformat wie das
UART-Register LCR, seit 6.8 auch Bit 6 = Break, DTR/RTS) und `CM_STAT` (dasselbe zurück, dazu LSR und
MSR wie am UART). Ergebnis `CS_OK`, `CS_BAD` (Einstellung oder Befehl
nicht möglich), `CS_BUSY` (gleich nochmal) oder `CS_GONE` (abgezogen).
Gewartet wird nur im Kernel (`kernel/comreg.c`), mit denselben Fristen
wie bei COM1–4: Senden gibt nach 30 s ohne Fortschritt auf, Lesen wartet
bis 5 s auf das erste Zeichen. Für Programme ist alles gleich: `COM5` ist
ein Gerätename, `DosComCtl` und MODE stellen ihn ein, Win16 öffnet ihn
mit `OpenComm`. Nur Ports gibt es keine (`fapi_comcfg.base` = 0), deshalb
bleiben die DOS-Boxen bei COM1–4. Erster Abnehmer und Vorlage
`USBSER.SYS`. VIOSER spricht Programme weiter über `DRV_IOCTL` an.

### Druckeranschlüsse – Drucker-DDI 1.0 (6.9, 28.12.2026)

LPT1–3 am Parallelanschluss bedient der Kernel selbst. Treiber mit eigenen
Druckeranschlüssen (USB) melden jeden mit `DH_LPTREG` (53,
`include/lptddi.h`) an: BX = `struct lpt_reg` (Einsprung `io_off`, eigene
Nummer `unit`, `want` 0 = nächster freier LPT, 1–3 = genau dieser),
Rückgabe ist der Anschluss (0 = LPT1, FFFFh = kein Platz); BX = 0 mit CX =
Anschluss meldet ab. Der Kernel (`kernel/lptreg.c`) ruft den Einsprung mit
`struct lpt_io` aus einer Aufgabe: `LM_WRITE` (nehmen, was gerade geht),
`LM_STAT` (Statusbyte wie am Port 379h) und `LM_CLOSE` (Auftrag zu Ende,
Gesammeltes hinaus). Gewartet wird nur im Kernel, mit denselben Fristen
wie am Parallelanschluss. Reihenfolge je LPTn: Netzdrucker (`NET USE`),
fest gewünschter Treiber, Parallelanschluss, sonstiger Treiber. DOS-Boxen
bekommen für solche Drucker einen Port im BIOS-Datenbereich, INT 17h geht
damit wie sonst. Erster Abnehmer und Vorlage `USBPRINT.SYS`. Was gedruckt
wird, macht weiter die Druck-DDI (`*.PDR`).

**USB – USB-DDI 1.0 (festgeschrieben 21.12.2026).** Aufgeteilt wie bei
OS/2: Host-Treiber je Controller (`UHCI.SYS`, `OHCI.SYS`, `EHCI.SYS`),
der USB-Kern `USBD.SYS` (Anmelden, Hubs, Zuteilung) und Klassentreiber
(`USBSTOR.SYS`, `USBHID.SYS`, `USBSER.SYS`). Verbunden über IDC zwischen Treibern
(`DH_IDCREG` 44, `DH_ATTACHDD` 45, `struct idc_ent`), Nachlauf über
`DH_POLL` (46). Strukturen mit `version`/`size` in
`include/usbddi.h`; Aufrufe, Zusammenhänge (Aufgabe, Nachlauf,
Interrupt) und Grenzen in `docs/USB.md`. 1.1 (6.10): Aufrufe `HC_OPEN`,
`HC_CLOSE`, `HC_HUB` für Controller, die die Adressen selbst vergeben
(`XHCI.SYS`), Tempo `USB_SUPER`; ältere Treiber laufen unverändert.

### Dateisysteme – IFS-DDI 1.0 (festgeschrieben 18.12.2026)

Keine Codeänderung: die Schnittstelle der nachladbaren Dateisysteme
(`include/ifsmod.h`, Kernelseite `kernel/modfs.c`) erfüllt die Regeln
schon. Sie wird hiermit als **IFS-DDI 1.0** festgeschrieben – Stand 6.6,
wie ihn ISO9660.IFS, HPFS.IFS, EXT.IFS und EXFAT.IFS sprechen.

- **Modul**: FX-Datei mit Treiberkopf `DRV1` wie ein Gerätetreiber,
  seit 12.12.2026 FX 2 (Code in eigenen Seiten). Geladen mit `IFS=`.
  `DRV_INIT` über `struct drv_req` meldet in `units` die
  **Medienklassen** (`IFS_CLASS_CD` 01h = Geräte mit 2048er-Blöcken,
  `IFS_CLASS_DISK` 02h = Partitionen auf 512er-Geräten). Die Klassen
  sind die Fähigkeiten – der Kernel kennt kein Dateisystem beim Namen,
  er fragt reihum mit `IFSM_PROBE`.
- **Aufträge**: danach nur noch `struct ifs_req` mit `IFSM_*` ab 10h
  (`DRV_*`-Nummern liegen darunter, daher kein Zusammenstoß mit
  `DRV_INFO` 13). Lesend: `MOUNT` 10h, `OPEN`, `READ`, `READDIR`,
  `ISDIR`, `LABEL`, `NAMEPATH` 16h. Seit 6.6 Partitionen und Schreiben:
  `PROBE` 17h, `CREATE`, `WRITE`, `CLOSE`, `REMOVE`, `MKDIR`, `RMDIR`,
  `MOVE`, `SPACE`, `SETINFO`, `TRUNCATE`, `BMAP`, `STATE` 23h.
  Als erster Nachtrag nach der Regel unten (18.12.2026): `PREALLOC`
  24h – leere Datei, `pos` = künftige Größe: Platz dafür möglichst am
  Stück vorbereiten. Nur ein Hinweis, die Größe bleibt; der Kernel ruft
  es in `ifs_setsize` (DosNewSize auf eine leere Datei) und schreibt
  danach wie immer Nullen bis `pos`. HPFS.IFS belegt einen freien Lauf
  gleich, EXFAT.IFS (nur `EXFAT_RW`) stellt seinen Belegungszeiger
  darauf, FAT im Kernel ebenso (`fat_prealloc`); EXT.IFS und
  ISO9660.IFS kennen es nicht (Fehler, wird übergangen). Zweiter
  Nachtrag (6.8, 27.12.2026): `LINK` 25h – harte und symbolische Links
  anlegen, lesen, Fähigkeit melden (`IFSL_*`) –, dazu in `READDIR` das
  Attribut `ATTR_LINK` 40h. Module ohne Links antworten mit Fehler, der
  Kernel meldet dann „kann keine“. Abnehmer von `PREALLOC`: SYS
  für `ATDOS.SYS`.  Dritter Nachtrag (6.10, 01.01.2027): in `READ` nennt `n`, wie viele
  Sektoren das Modul voraus lesen darf (Hinweis, 0 = keine).
- **Unbekannte Aufträge** (die Versionsregel dieser Klasse): Der Kernel
  setzt vor jedem Aufruf `status` = 1 und in `result` die Antwort für
  „kennt das Modul nicht“ (bei schreibenden Aufträgen `IFS_WP`). Ein
  Modul lässt beides bei jedem Befehl, den es nicht kennt, unverändert.
  So lief ISO9660.IFS (nur lesend) ohne Änderung weiter, als 6.6 das
  Schreiben brachte – und so kommen künftige Aufträge dazu: **neue
  Nummern nur ab 24h**, alte Module melden sie automatisch als
  „nicht unterstützt“.
- **Strukturen**: `struct ifs_req` wächst nur hinten (`start`, `psize`,
  `path2`, `ftime` sind die Felder „ab 6.6“); Bedeutung und Lage der
  vorhandenen Felder bleiben. `struct ifs_dirent` ist bis `time` gleich
  `struct fapi_dirent` und geht so an die Programme – dieser Teil ist
  zugleich Programmschnittstelle und ändert sich nie. In
  `struct ifs_file` gehören `first`, `cache_*`, `dir_clus`, `dir_idx`
  und `fsdata` dem Dateisystem; der Kernel trägt sie nur weiter.
  Fehler sind die negativen `IFS_*`-Werte (`IFS_ERR` … `IFS_INUSE`),
  neue nur unterhalb von `IFS_INUSE` (-7).
- **Pfade**: kanonisch `\DIR\DATEI`, bis 260 Zeichen (`IFS_PATHLEN`),
  lange Namen immer erlaubt – das Modul lehnt ab, was es nicht kann.
- **Zustand**: je Gerät und Startsektor (`dev`, `start`), nie je
  Laufwerksbuchstabe (`vol_move` beim Start, Sticks mit Buchstaben bei
  Bedarf). Schutz durch die Laufwerkssperre des Kernels.
- **DevHlp für Module**: `DH_BLKREAD` (3), `DH_BLKWRITE` (34),
  `DH_BLKSYNC` (40), `DH_KSEG` (19), `DH_CPTAB` (21), `DH_UNINOTE` (20),
  `DH_TZ` (39), `DH_KLOG` (31) – Nummern und Bedeutung fest wie alle
  DevHlp.
- **Offen, nur bei Bedarf**: ein `IFSM_INFO` (25h) mit `version`/`size`
  und Fähigkeitsbits (z. B. „schreibt“, „lange Namen“, „Journal“),
  falls Programme wie SETUP oder CHKDSK das einmal fragen müssen. Heute
  reicht die Regel oben; `DRV_INFO` fragt der Kernel bei IFS-Modulen
  weiterhin nicht.
- **7.x**: Aufträge und Fehlercodes 1:1, Felder auf 32 Bit (Zeiger
  statt `sel:off`); `IFS_CLASS_*` und die Nummern bleiben.

## Konsole und Oberfläche (festgeschrieben 25.12.2026)

Keine Treiber, aber dieselben Regeln: Über diese beiden Schnittstellen
reden Kernel, `CONHOST.EXE`, `GUI.EXE` und die FX-Programme der
Oberfläche miteinander, und fertige Programme tragen sie in sich.

- **Konsole**: `FAPI_VIOWIN` mit `VW_*` und `struct fapi_viowin`
  (`include/fapi_abi.h`). Unbekannte Unterfunktionen liefern
  `FAPI_ERROR` – so fragt ein neuer CONHOST einen älteren Kernel ab.
- **Oberfläche**: `include/guiproto.h` (Kennwörter `GQ_*`, Aufteilung
  des gemeinsamen Segments `GN_*`, `struct gnhdr`, `gnfr`, `gtask`,
  `gnexec`, `EW_*`)
  und die Funktionsnummern aus `gui/native.txt`.

1. Nummern und Werte ändern sich nie und werden nie neu vergeben, Neues
   kommt hinten dazu.
2. Die fünf Strukturen haben **feste Größe**: Der Kernel bzw. die GUI
   schreibt sie in einen Puffer des Programms, das nur die alte Größe
   kennt. Neue Angaben bekommen eine neue Unterfunktion oder Funktion mit
   eigener Struktur, nicht ein weiteres Feld.
3. `GN_VERSION` bleibt 1, solange das gilt. Ein Bruch wäre eine neue
   Version, und GUI.EXE müsste die alte weiter bedienen.
4. `tools/abicheck.py` prüft das bei jedem Bau gegen
   `tests/sdk/schnittstellen.txt` und bricht bei jeder Abweichung ab.
   Neues trägt `tools/abicheck.py --neu` dort hinten ein; Zeilen darin
   ändert niemand von Hand.

In 7.x sind das die Vorläufer der Protokolle von Konsolendienst und
Anzeigedienst (`docs/GRAFIK-7X.md`, `docs/KERNEL-7X.md`).

## Reihenfolge

1. **Grafik** – erledigt (17.12.2026): Version 1.0, `DISPLAY$`, MGA/W32/
   CIRRUS umgestellt, GUI nur noch gegen die DDI.
2. **Doku Rahmen, Massenspeicher, Netz** – erledigt mit diesem Dokument
   (keine Codeänderung nötig).
3. **Massenspeicher `DRV_INFO`** – erledigt (17.12.2026), DEVLOAD /L
   zeigt ihn; Netz-, Grafik- und Tontreiber können ihn nach und nach
   lernen.
4. **Druck-DDI** – erledigt (17.12.2026, auf `main`, kommt mit 6.7):
   PCL.PDR und PS.PDR.
5. Ton/CD-Audio, Maus/Tastatur, seriell, USB durchgegangen (17.12.2026):
   Ton- und Maus-DDI 1.0 festgeschrieben, `DRV_INFO` in allen Treibern;
   Tastatur (`DH_KBDEVENT`), seriell (`DH_COMREG`) und USB-DDI als
   Entwürfe oben, umgesetzt mit ihrem ersten Abnehmer, noch in 6.x.
   Tastatur und USB-DDI umgesetzt (21.12.2026, Ziel 6.7, `docs/USB.md`);
   seriell umgesetzt (23.12.2026, `USBSER.SYS`).
6. **Dateisysteme** – erledigt (18.12.2026): IFS-DDI 1.0 beschrieben und
   festgeschrieben, keine Codeänderung (oben).

## Rückport 5.x

`DH_VERSION` und Packung (23.12.2026): `include/drv.h` u. a.,
kernel.c `devhlp_dispatch`, `tools/sdkcheck.py`, `tests/sdk/groessen.c`.

Seriell-DDI (23.12.2026): `include/comddi.h`, `kernel/comreg.c`
(286-Code), Weichen in kernel.c
(`dev_name`, `dev_open`, `com_io`, `FAPI_COMCTL`, `devhlp_dispatch`),
MODE, `gui/u16x.c` `NCOMM`. `USBSER.SYS` nur mit dem USB-Rückport.

Drucker-DDI (28.12.2026): `include/lptddi.h`, `kernel/lptreg.c`
(286-Code), Weichen in kernel.c (`dev_open`, `lpt_write`, `of_release`,
`FAPI_COMCTL`, `devhlp_dispatch`); `USBPRINT.SYS` nur mit dem USB-Rückport.

`DRV_INFO`: `include/drv.h`, `drivers/drvinfo.h`, die neun
Plattentreiber, `kernel/apm.c` (`drv_info_load`/`drv_info_user`),
kernel.c (`load_driver`, `drv_fapi`), DEVLOAD.

`DRV_INFO` aller Treiber: SB16, MOUSE, 13 Netzkarten (`NET_INFO` in
`drivers/netlib.h`, NE2000 merkt `n_loc`), MGA (`g_loc`), W32, CIRRUS,
VIOSER, VIORNG, VIOBAL, EMU387 – je ein `case DRV_INFO` und
`#include "drvinfo.h"`.

Druck-DDI 1.1 (26.12.2026): dazu `pdr/dotmatrx.c` (286-Code),
`gui/gdi.c` `gdi_rowcmy` (Bereich), `gui/ini.c`, CONTROL, PRINTMAN.

Druck-DDI: `include/pdi.h`, `pdr/` (PCL.PDR, PS.PDR, Bau in build.sh,
HDSYS3), `gui/pdi.c`, `gui/pdev.h`, `gui/print.c`, `fd_e` in
`gui/commdlg.c`; braucht DosLoadModule (auf 5.x seit dem Rückport aus
6.5 vorhanden).

Grafik-DDI: `include/fapi_abi.h`, `drivers/gfxddi.h`, `kernel/apm.c`
(`DISPLAY$`), W32.SYS/CIRRUS.SYS, `gui/gdi.c` `acc_setup`, seit
23.12.2026 `acc_sync` (`DDI_SYNC`) – alles 286-tauglich (S3VIRGE.SYS
nicht: 386-Befehle, PCI). Merkliste in der CLAUDE.md von `5.x`.
