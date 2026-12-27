# Ein Kartenkern für 5.x, 6.x und 7.x

Stand 27.12.2026: **Umbau freigegeben** (Entscheidung des Nutzers:
„Netzkarten und Controller“, IDE bleibt je Linie eigen). Fertig: RTL8139
und NE2000, siehe „Stand“. Anlass: der Nutzer möchte eine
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
  IDE bleibt getrennt.

## Stand

| Karte | Kern | Hülle | geprüft (27.12.2026) |
|---|---|---|---|
| Realtek RTL8139 | `chip/rtl8139.h` | 6.x | QEMU, 86Box P3B-F (RTL8139C+) |
| NE1000/NE2000, RTL8029 | `chip/ne2000.h` | 6.x, 5.x (dieselbe Datei) | QEMU (ISA, PCI, `/NOIRQ`), 86Box 386DX/40 (NE2000, NE1000), P3B-F (RTL8029), 286 mit 5.x (mr286) |

Prüfung je Karte: DHCP, PING, 3 MB laden, dann 3 MB senden und zugleich 2
MB laden, MD5 aller Dateien gleich; DEVLOAD /U und wieder laden. Auf dem
386DX/40 ist die NE2000 so schnell wie vorher (Senden neben Laden 28,9 s
gegen 28,6 s). Nicht nachzustellen war der Überlauf des Empfangsrings der
NE2000: der Ablauf ist aus der alten Fassung übernommen, kein Emulator
löst ihn aus. Nicht geprüft: APM-Schlaf mit den neuen Hüllen.

## Was heute schon gemeinsam ist

| Teil | 5.x und 6.x | 7.x (Zweig, 27.12.2026) |
|---|---|---|
| Auftrag an Platten | `struct drv_req`, ein Puffer am Stück | `struct blkdev`/`dmadev`, Liste von Speicherstücken |
| Netz | `include/net.h`, Kernel ruft in den Treiber und zurück | im Bau, gleiche Bedeutung der `NC_*`- und `NS_*`-Werte |
| Auskunft | `DRV_INFO` | noch keine |
| PCI-Kennungen | `tools/treiber.def` | Tabelle in `kernel7/drivers/pci.c` |
| Treiberdatei | FX, 16 Bit | im Kernel enthalten |

Von den Netz- und Plattentreibern auf `main` sind `el3.c` und `wd8003.c`
auf `5.x` heute dieselbe Datei. `ide.c`, `aha154x.c`, `ncr5380.c`, `ne2000.c` und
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

- Der Auftrag trägt Ziel, Befehl, Richtung, Frist und eine Liste von
  Speicherstücken. 5.x und 6.x geben ein Stück, 7.x mehrere; der Kern
  nennt, wie viele er kann.
- Plattentreiber laufen in allen Linien in einer Aufgabe, nie im
  Interrupt. Ihr Kern darf deshalb warten, aber nur über einen Namen, den
  die Hülle liefert (6.x `proc_block`, 7.x `irqwait`).
- Karten ohne Busmaster (NCR 5380, AIC-6360, WD33C93) schieben die Daten
  selbst; dafür kommt zu den Zugriffsnamen das blockweise Lesen und
  Schreiben eines Ports.

Dieser Teil ist durchgesehen, aber noch **nicht erprobt**.

**IDE bleibt getrennt.** 6.x und 7.x haben je einen eigenen Treiber.
Zusammenlegen spart wenig und gefährdet Daten auf allen drei Linien.

## Größe

| im Speicher (Code, Daten, BSS) | vorher | mit Kern |
|---|---|---|
| RTL8139.SYS | 3.011 Byte | 3.230 Byte |
| NE2000.SYS (mit Startcode) | 6.588 Byte | 5.294 Byte |

Bei der RTL8139 kostet der Zugriff über die Struktur 219 Byte; beide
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
2. **Netz:** NE2000 (erledigt) und PRO/100 (Kern aus der 7.x). Die NE2000
   ist die Karte, die alle drei Linien brauchen: 286, 386 und der 486 mit
   ISA. Danach PCnet, 3C509 und WD8003, der Rest bei Bedarf.
3. **Platten:** zuerst BusLogic als Probe des Schnitts, dann AHA-154x (auch
   5.x), NCR 53C8xx und AIC-7xxx.
4. **Ton und Grafik** erst, wenn die 7.x dort anfängt.

Regeln dabei:

- Freigegebene Linien (5.7, 6.7) bleiben unberührt; es geht um `main`
  (6.8), `5.x` und den 7.x-Zweig.
- Ein Kern liegt auf allen Zweigen als **dieselbe Datei**. Eine Korrektur
  wird einmal gemacht und mit `cherry-pick` übernommen.
- Jede umgebaute Karte wird mit der vorigen Fassung verglichen: Größe,
  Datenprobe, 86Box, soweit es die Karte dort gibt.
