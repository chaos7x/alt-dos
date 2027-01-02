<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Treiberhandbuch: Treiber und Module für AT-DOS schreiben

Für alle, die einen Gerätetreiber, ein Dateisystem, ein Druckmodul oder
ein Modul für die DOS-Box schreiben. Beschrieben ist die Schnittstelle
von AT-DOS 6.7 (Treiberschnittstelle 1.2); wo etwas jünger ist als 6.5,
steht die Version dabei. Alles hier Genannte ist fest: eine Nummer oder
ein Feld ändert nie seine Bedeutung, Neues kommt nur hinten dazu.

Die Header im Ordner `ddk/h` sind die genaue Fassung von allem, was hier
steht; dieses Handbuch erklärt den Zusammenhang. Zu jeder Klasse gibt es
in `ddk/vorlage` ein Gerüst, das baut und läuft. Programme beschreibt die
FAPI-Referenz.

## Der kürzeste Weg

1. Den Ordner `ddk/vorlage/treiber` kopieren, im Makefile `PROG` und
   `OBJS` ändern und `SDK` auf den Weg zum SDK setzen.
2. `wmake` aufrufen (in AT-DOS selbst `wmaker`).
3. Die `.SYS`-Datei auf eine virtuelle Maschine mit AT-DOS kopieren und
   mit `DEVLOAD NAME.SYS` laden, ohne Neustart.
4. `DEVLOAD /L` zeigt den Treiber, `DMESG` seine Meldungen, `DEVLOAD /U
   NAME` entlädt ihn. Danach ändern, neu kopieren, neu laden.
5. Läuft er, kommt er als `DEVICE=NAME.SYS` in die CONFIG.SYS.

Das Startlaufwerk hängt an einem Plattentreiber. Einen neuen
Plattentreiber deshalb zuerst mit einer zweiten Platte ausprobieren.

## Welche Vorlage

| Gerät | Vorlage | Header | Art im Makefile |
|---|---|---|---|
| irgendetwas Eigenes, das Programme ansprechen | treiber | drv.h | sys |
| Platte, CD, Speicherkarte | platte | drv.h | sys |
| Netzkarte | netz | net.h | sys |
| Grafikkarte mit 2D-Einheit | grafik | fapi_abi.h (Grafik-DDI) | sys |
| Soundkarte, Maus, Tastatur | treiber | drv.h | sys |
| serielle Anschlüsse | treiber | comddi.h | sys |
| Druckeranschlüsse | treiber | lptddi.h | sys |
| USB-Gerät | treiber | usbddi.h, usblib.h | sys, CPU = -3 |
| Dateisystem | dateisys | ifsmod.h | ifs |
| Drucker | drucker | pdi.h | pdr |
| nachgebildetes Gerät für DOS-Programme | box | vdd.h | sys |

## Was ein Treiber ist

Ein Treiber ist eine FX-Datei mit gesetztem Treiberkennzeichen. Sie wird
in Ring 0 geladen und bekommt eigene Selektoren für Code und Daten. Am
Anfang des Abbilds stehen die Kennung `DRV1` und der Einsprung; beides
liefert der Startcode `dcrt0.obj`. Der Kernel ruft den Einsprung mit
einer Anforderung, der Startcode ruft die Funktion `strategy()` des
Treibers. Umgekehrt ruft der Treiber den Kernel über `devhlp()`.

| Register beim Aufruf | Inhalt |
|---|---|
| DS | Daten des Treibers |
| ES:BX | Anforderung, `struct drv_req` (in C: `REQ`) |
| SS | Stapel des Kernels, nicht DS |

Gerätetreiber (`.SYS`) haben ein Segment: Code, Daten und BSS zusammen
bis 64 KB. Dateisysteme (`.IFS`) haben zwei, je bis 64 KB für Code und
Daten; dort darf Code nie Daten über CS lesen.

Es gibt keine C-Laufzeitbibliothek und keine Gleitkommarechnung. Auch die
Hilfsroutinen für `long`-Multiplikation und -Division fehlen: schieben,
addieren oder in 16 Bit rechnen.

Die Grenzen: 24 Treiber und Dateisysteme zusammen (bis 6.6: 16),
16 Blockgeräte im System, 8 Einheiten je Treiber, 4 Dateisystem-Module, 4 Netzkarten,
8 Box-Module, 5 Anschlüsse COM5 bis COM9.

## Die fünf Regeln

An ihnen hängen fast alle Abstürze:

1. **SS ist nicht DS.** Die Adresse einer lokalen Variablen darf nie als
   naher Zeiger weitergegeben werden, auch nicht an `devhlp()`. Puffer
   und Strukturen `static` anlegen. Die Warnung W112 „Pointer truncated“
   von Open Watcom meint genau das.
2. **Der Stapel ist klein.** Er gehört dem Kernel, Interrupts laufen
   darauf mit. Mehr als einige hundert Byte sind zu viel, Rekursion ist
   verboten. Der Nachlauf (`DH_POLL`) hat nur 1 KB.
3. **Nur dort schlafen, wo es erlaubt ist** (nächster Abschnitt). Nach
   jedem Schlafpunkt kann sich alles Gemeinsame geändert haben.
4. **Erst lesen, dann schreiben.** Bei der Suche nach dem Gerät kann an
   der Adresse eine fremde Karte sitzen. Ein Port wird erst beschrieben,
   wenn die gelesenen Werte zur gesuchten Karte passen.
5. **Jede Warteschleife hat ein Ende.** Hängt die Karte, darf der Rechner
   nicht mithängen: eine Frist in Takten setzen und `DRV_ERR_IO` melden.

Ein Fehler in Ring 0 hält den Rechner mit KERNEL PANIC an. Nach dem
Neustart steht das Protokoll in `\DOS\SYSTEM\PANIC.LOG`.

## Wo der Code läuft

| Zusammenhang | Beispiele | Interrupts | darf schlafen |
|---|---|---|---|
| Auftrag | `DRV_INIT`, `DRV_READ`, `DRV_AUDIO`, Dateisysteme, `CM_*` | an | ja |
| Auftrag ohne Warten | `DRV_IOCTL`, `DRV_GFX`, `DRV_INFO` | an | nein |
| Nachlauf | `DH_POLL`, `run_off` des Netzstapels | an | nein |
| Interrupt | Routine aus `DH_SETIRQ`, `rx_off`, `done_off` | gesperrt | nein |

Schlafen heißt: `DH_PROCBLOCK` oder `DH_DELAY` rufen, oder eine Funktion,
die auf eine Platte wartet (`DH_BLKREAD`, `DH_BLKWRITE`, `DH_BLKSYNC`).

**Unterbrochen** wird Treibercode nur von Interrupts, nie von einem
anderen Programm: das Betriebssystem schaltet Programme nur aus Ring 3
heraus um. Solange ein Treiber nicht schläft, gehört ihm der Rechner.
Deshalb nie lange rechnen oder in einer Schleife warten.

**Während er schläft**, laufen andere Programme, und der Treiber kann
erneut gerufen werden. Bei Platten hält der Kernel dafür eine Sperre: je
Treiber ist nur ein Auftrag unterwegs, mit `DRV_BS_GROUP` einer je
Gruppe. `DRV_AUDIO`, `DRV_IOCTL` und die Einsprünge der seriellen
Schnittstelle haben diese Sperre nicht. Wer dort schläft, führt eine
eigene Belegt-Marke und meldet dem zweiten Aufrufer „belegt“.

Die Anforderung selbst (`REQ`) steht in zwei Variablen des Startcodes,
die der nächste Aufruf überschreibt. Ein Treiber, der schläft, liest den
Zeiger deshalb gleich am Anfang in eine lokale Variable: `struct drv_req
__far *r = REQ;`. Ein Fernzeiger auf dem Stapel ist erlaubt.

**Gemeinsame Daten** mit der Interruptroutine werden zwischen `cli()` und
`sti()` geändert. Im Interrupt sind sie schon gesperrt; dort nie `sti()`
rufen.

## Auf die Hardware warten

Der Ablauf eines Auftrags mit Interrupt: Marke löschen, Befehl an die
Karte geben, mit gesperrten Interrupts prüfen, ob sie schon fertig ist,
sonst schlafen. Der Interrupt setzt die Marke und weckt.

```c
#define EV_FERTIG 1                     /* Ereignis, frei wählbar */
static volatile unsigned char fertig;
static unsigned port = 0x300, nr = 5;

void irq(unsigned n)                    /* Interrupts sind gesperrt */
{
    if (!(inp(port + 1) & 0x80))        /* unsere Karte? (geteilt) */
        return;
    outp(port + 1, 0x80);               /* Anforderung löschen */
    fertig = 1;
    proc_run(EV_FERTIG);
    n = n;                              /* Nummer des IRQ */
}

unsigned befehl(unsigned char b)        /* -> DRV_OK, DRV_ERR_IO */
{
    unsigned t0 = ticks();

    fertig = 0;                         /* vor dem Befehl! */
    outp(port, b);
    for (;;) {
        cli();
        if (fertig) {
            sti();
            return DRV_OK;
        }
        if ((unsigned)(ticks() - t0) >= 500) {  /* 5 Sekunden */
            sti();
            return DRV_ERR_IO;
        }
        proc_block(EV_FERTIG, 50);      /* kehrt mit STI zurück */
    }
}

unsigned anmelden(void)                 /* beim INIT */
{
    return set_irq(nr | IRQ_SHARE, irq);
}
```

Die Reihenfolge `cli()`, prüfen, `proc_block()` ist wichtig. Prüft man
vorher, kann der Interrupt zwischen Prüfung und Schlaf kommen, und das
Wecken geht verloren. Die Frist ist auch mit Interrupt nötig: ein
verstellter Jumper darf den Rechner nicht anhalten. Gute Treiber prüfen
nach Ablauf der Frist den Status der Karte und arbeiten ohne Interrupt
weiter, wenn sie in Wahrheit fertig war.

`proc_block()` geht auch beim Start, bevor es Programme gibt; der
Rechner hält dann einfach bis zum Interrupt an.

## Lebenslauf

1. **Laden.** `DEVICE=` in der CONFIG.SYS oder `DEVLOAD` lädt die Datei.
   Ein Name ohne Weg wird auch in `\DOS\SYSTEM` und `\DOS` gesucht.
2. **`DRV_INIT`** kommt genau einmal und immer als Erstes. Der Treiber
   sucht sein Gerät und meldet sich an.
3. **`DRV_INFO`** folgt sofort danach, ebenfalls einmal.
4. **Arbeit**: Aufträge seiner Klasse.
5. **`DRV_SUSPEND` und `DRV_RESUME`**, wenn der Rechner schläft.
6. **`DRV_DEINIT`** bei `DEVLOAD /U`. Danach ist der Treiber weg.

Scheitert INIT (Status ungleich `DRV_OK`), entlädt der Kernel den Treiber
und meldet „kein Gerät gefunden“. In beiden Fällen, Scheitern und
Entladen, räumt er alles auf, was der Treiber über DevHlp geholt oder
angemeldet hat: Interrupts, Einträge der Belegungsliste, Segmente,
eingeblendete Register, Netzkarte, serielle Anschlüsse, Box-Modul, Maus,
Grafik, Ton, IDC-Namen und Nachlauf (vollständig ab 6.7; ältere Kernel
vergaßen nach einem gescheiterten INIT Interrupts und Segmente, dort
vorher `unset_irq()` rufen). Die Karte selbst anhalten muss der Treiber:
ein Busmaster, der weiterläuft, schreibt in fremden Speicher.

Code, der nur beim INIT läuft, gehört in das Segment ITEXT. Der Kernel
gibt ihn danach frei:

```c
#pragma code_seg("ITEXT", "ICODE")      /* nur beim INIT */
unsigned suchen(void)
{
    return inp(0x300) == 0x42;
}
#pragma code_seg("_TEXT", "CODE")

unsigned da;

void init(void)
{
    da = suchen();
    REQ->units = 0;
    REQ->status = da ? DRV_OK : DRV_ERR_NODEV;
}
```

Eine Funktion in ITEXT später noch einmal zu rufen, führt zum Absturz.
Im Beispiel liegt `init()` im normalen Code; in den Vorlagen steht es
ebenfalls in ITEXT.

## Aufträge des Kernels

Jeder Auftrag trägt vorn `cmd`, `unit` und `status`. Der Treiber setzt
`status` auf `DRV_OK` oder einen Fehler. Unbekannte Befehle
beantwortet er mit `DRV_ERR_CMD`, daran erkennt der Kernel, was ein
Treiber kann.

| Status | Bedeutung |
|---|---|
| `DRV_OK` | erledigt |
| `DRV_ERR_NODEV` | kein Gerät gefunden (INIT) |
| `DRV_ERR_IO` | Lese- oder Schreibfehler, Frist abgelaufen |
| `DRV_ERR_CMD` | Befehl unbekannt oder nicht möglich |
| `DRV_ERR_WP` | schreibgeschützt |
| `DRV_ERR_NOTREADY` | kein Medium, Gerät nicht bereit |
| `DRV_ERR_CHANGED` | Medium gewechselt; der Kernel liest neu ein |

### DRV_INIT

Nummer 0. Der Treiber holt sich zuerst die Adresse der DevHlp-Dienste,
vorher darf er keine Hilfsfunktion benutzen:
`devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);`

| Feld | hinein | heraus |
|---|---|---|
| `args` | Text hinter dem Namen, bis 80 Zeichen | |
| `base` | lineare Adresse der Treiberdaten | |
| `buf_sel` | DMA-Puffer des Kernels (Dateisysteme merken ihn) | |
| `units` | 0 | Zahl der Blockgeräte; Dateisystem: `IFS_CLASS_*` |
| `blocks[]` | | Blöcke je Einheit |
| `bsize[]` | 0 | Blockgröße und Merkmale, 0 = 512 |
| `count` | 0 | höchste Blockzahl je Auftrag, `DRV_CNT_*` |
| `lba` | 0 | höchste Blockzahl je Auftrag, wenn sie über 63 liegt (ab 6.10) |
| `status` | `DRV_ERR_NODEV` | Ergebnis |

Ein Treiber ohne Blockgeräte meldet `units` = 0 und `DRV_OK`. Schalter in
`args` prüft `has_opt()`, Zahlen liest man selbst. Der Treiberspeicher
liegt unter 16 MB: `base` + Offset ist die physische Adresse einer
Variablen für einen Busmaster. Für ISA-DMA, das keine 64-KB-Grenze
überschreiten darf, nimmt man besser `DH_DMABUF`.

### DRV_INFO

Nummer 13, ab 6.6. `buf_sel:buf_off` zeigt auf eine genullte `struct
drv_info`. Die Hilfe `drv_info_put()` aus `drvinfo.h` füllt sie: Klasse
(`DRVC_*`), Bus (`DRVB_*`), Fähigkeiten (`DRVF_*`), Beschreibung (bis 31
Zeichen, Codepage 437), Port, IRQ (0 = Abfragebetrieb), DMA-Kanal (FFh =
keiner) und PCI-Ort (FFFFh = keiner). `DEVLOAD /L` zeigt diese Angaben.
Keine Hardware anfassen und nicht warten. Dateisysteme werden nicht
gefragt.

### DRV_DEINIT

Nummer 7. Der Treiber hält die Karte an, sperrt deren Interrupts und
antwortet `DRV_OK`. Alles, was über DevHlp angemeldet wurde, nimmt der
Kernel danach selbst zurück. Mit `DRV_ERR_CMD` bleibt der Treiber
geladen. Das ist richtig, wenn andere Treiber ihn über `DH_ATTACHDD`
gefunden haben: deren Zeiger würden ins Leere zeigen.

Der Kernel fragt gar nicht erst, wenn das Startlaufwerk am Treiber hängt,
auf seinen Laufwerken etwas offen ist, der Netzstapel die Karte benutzt
oder noch Ton läuft.

### DRV_SUSPEND, DRV_RESUME

Nummern 8 und 9, ab 6.6. Vor dem Schlaf: Busmaster anhalten, Interrupts
der Karte aus. Nach dem Aufwachen: die Karte einrichten, als wäre sie
eben zurückgesetzt worden, denn das war sie vermutlich auch. Die
PCI-Köpfe (Adressen, Freigaben) stellt der Kernel vorher wieder her. Wer
`DRV_ERR_CMD` antwortet, steht in `POWER` unter „Ohne Wiederaufnahme“.

### DRV_IOCTL

Nummer 10, ab 6.6. Ein Programm ruft den Treiber mit `DosDevIOCtl` beim
Dateinamen. Die Anforderung ist hier eine `struct drv_ioc`: `fn` ist die
Funktion (legt der Treiber fest), `sel:off` der Puffer des Programms,
`len` seine Größe. Die Grenze hat der Kernel geprüft; der Treiber prüft,
ob `len` für seine Funktion reicht, und trägt die Länge des Ergebnisses
ein. **Nicht warten**: ist nichts da, `DRV_ERR_NOTREADY` melden, das
Programm fragt wieder. Unbekannte Funktionen: `DRV_ERR_CMD`.

Beispiel mit Prüfprogramm: Vorlage `treiber`.

### DRV_READ, DRV_WRITE

Nummern 1 und 2, siehe „Platten und CDs“.

### DRV_FLUSH, DRV_MEDIA, DRV_EJECT

Nummern 3, 5 und 6, siehe „Platten und CDs“.

### DRV_CDAUDIO

Nummer 12, ab 6.6, siehe „Platten und CDs“.

### DRV_AUDIO

Nummer 4, siehe „Ton“.

### DRV_GFX

Nummer 11, ab 6.6, siehe „Grafik“.

## DevHlp: Dienste des Kernels

In C: `unsigned devhlp(unsigned fn, unsigned dx, unsigned bx, unsigned
cx)`. **Die Reihenfolge ist Funktion, DX, BX, CX**, so stehen die
Argumente auch unten. Zeiger sind immer Offsets im Datensegment des
Treibers. Für die häufigsten Aufrufe gibt es kürzere Funktionen in
`drvlib.h`; sie stehen dabei.

Jeder Eintrag nennt die Nummer und den erlaubten Zusammenhang: „Auftrag“
heißt nur aus Aufträgen und INIT, „überall“ schließt Nachlauf und
Interrupt ein.

Eine Nummer, die der Kernel nicht kennt, ergibt FFFFh. Das ist auch bei
Funktionen so, die sonst einen Selektor liefern: wer auf älteren Kerneln
laufen will, fragt zuerst `DH_VERSION`.

### DH_VERSION

Nummer 48 · ab 6.7 · überall

- `devhlp(DH_VERSION, 0, was, 0)`: `DHV_KERNEL` liefert die Version des
  Kernels wie `DosGetVersion` (6.7 = 0646h), `DHV_DDI` die der
  Treiberschnittstelle (`DRV_VERSION`). FFFFh: Kernel vor 6.7.

### DH_PUTS, DH_KLOG

Nummern 0 und 31 · `DH_PUTS` Auftrag, `DH_KLOG` überall

- `devhlp(DH_PUTS, 0, text, 0)`: Text mit 0 am Ende (bis 200 Zeichen,
  Codepage 437, Zeilenende `\n`) auf den Bildschirm und ins Protokoll
  (`DMESG`). Kurz: `dputs(text)`. Beim INIT zwei Leerzeichen voranstellen.
- `devhlp(DH_KLOG, 0, text, laenge)`: nur ins Protokoll, bis 200 Zeichen,
  auch aus dem Interrupt. Ab 6.8 darf der Text mit `<n>` beginnen: n ist
  die Stufe der Zeile (3 Fehler, 4 Warnung, 5 Beachtenswertes, 6 Hinweis,
  ohne Angabe 6), `DMESG -l warn+` zeigt dann nur die wichtigen. Kernel vor
  6.8 geben die drei Zeichen mit aus.

### DH_TICKS, DH_DELAY

Nummern 1 und 2 · `DH_TICKS` überall, `DH_DELAY` Auftrag

- `devhlp(DH_TICKS, 0, 0, 0)`: Systemtakt, 100 je Sekunde, untere 16 Bit.
  Kurz: `ticks()`. Dauer immer als `(unsigned)(ticks() - t0)` rechnen,
  dann stört der Überlauf nicht.
- `devhlp(DH_DELAY, 0, takte, 0)`: schlafen. Kurz: `delay(takte)`.

### DH_PROCBLOCK, DH_PROCRUN

Nummern 7 und 8 · `DH_PROCBLOCK` Auftrag, `DH_PROCRUN` überall

- `devhlp(DH_PROCBLOCK, 0, ereignis, frist)`: mit gesperrten Interrupts
  rufen, nachdem die Bedingung geprüft ist. Schläft, bis jemand das
  Ereignis meldet oder die Frist (Takte, 0 = keine) abläuft. Kehrt mit
  freigegebenen Interrupts zurück: 0 geweckt, 1 Frist abgelaufen. Kurz:
  `proc_block(ereignis, frist)`.
- `devhlp(DH_PROCRUN, 0, ereignis, 0)`: weckt alle, die darauf warten,
  und liefert ihre Zahl. Kurz: `proc_run(ereignis)`.

Die Nummer des Ereignisses ist frei wählbar und gilt je Treiber. Nach dem
Aufwachen die Bedingung immer neu prüfen.

### DH_SETIRQ, DH_UNSETIRQ

Nummern 5 und 6 · Auftrag

- `devhlp(DH_SETIRQ, 0, irq, routine)`: meldet eine ferne Routine an.
  Aus C nimmt man `set_irq(irq, f)` mit `void f(unsigned irq)`; der
  Startcode vermittelt. Ergebnis 0, oder 1: belegt oder ungültig.
- `devhlp(DH_UNSETIRQ, 0, irq, 0)`: meldet ab. Kurz: `unset_irq(irq)`.

Erlaubt sind IRQ 3 bis 15 außer 6. Je Treiber und IRQ geht es einmal; in
C führen alle IRQs eines Treibers in dieselbe Funktion, sie bekommt die
Nummer. Mit `irq | IRQ_SHARE` teilen sich bis zu drei Treiber einen IRQ,
wenn alle das angeben (ab 6.6, bei PCI der Normalfall). Dann werden
immer alle gerufen: jede Routine prüft zuerst, ob ihre Karte gemeldet
hat. Das Ende (EOI) schickt der Kernel, auch falsche Interrupts 7 und 15
sortiert er aus.

Die Karte erst nach der Anmeldung freigeben.

### DH_CLAIM

Nummer 18 · Auftrag

- `devhlp(DH_CLAIM, laenge, art, anfang)`: trägt Ports (`RES_IO`) oder
  DMA-Kanäle (`RES_DMA`) in die Belegungsliste ein, die auch MSD zeigt.
  Ergebnis 0, 1 (gehört einem anderen Treiber), 2 (Liste voll). Kurz:
  `claim(art, anfang, laenge)`. Ab 6.8 auch Speicher unter 1 MB
  (`RES_MEM`): Anfang als Segment, Länge in Paragraphen, und ganze
  PCI-Geräte ohne Ports (`RES_PCI`: Anfang = `loc`, Länge 1).

Bei der Suche **vor** dem ersten Zugriff rufen: so greift man einem schon
geladenen Treiber nicht in die Ports. Interrupts trägt `DH_SETIRQ`
selbst ein (`RES_IRQ`).

### DH_KSEG, DH_DMABUF

Nummern 19 und 12 · Auftrag

- `devhlp(DH_KSEG, 0, bytes, 0)`: genulltes Segment (0 = 64 KB) für
  Tabellen und Puffer. Ergebnis Selektor, 0 = kein Speicher.
- `devhlp(DH_DMABUF, 0, bytes, adresse)`: Puffer für ISA-DMA, unter 16
  MB und ohne 64-KB-Grenze. Die physische Adresse kommt in die
  `unsigned long`-Variable. Ergebnis Selektor, 0 = keiner. Der Inhalt ist
  nicht gelöscht.

Beides gibt es nur einmal zurück, nämlich beim Entladen. Das System hat
insgesamt 40 solcher Selektoren: lieber ein Segment holen und aufteilen.

### DH_PHYSMAP

Nummer 22 · nicht auf 5.x · Auftrag

- `devhlp(DH_PHYSMAP, adresse_hoch, bytes, adresse_tief)`: blendet die
  Register einer PCI-Karte ein, ohne Cache. Ergebnis Selektor, 0 = kein
  Platz. Er gilt überall, auch im Interrupt.

Für alle Treiber zusammen gibt es 32 Seiten zu 4 KB: nur den Teil
einblenden, den man braucht.

### DH_PHYSFREE

Nummer 51 · ab 6.8 · nicht auf 5.x · Auftrag

- `devhlp(DH_PHYSFREE, 0, selektor, 0)`: blendet aus, was `DH_PHYSMAP`
  geholt hat. Ergebnis 0, 1 = der Selektor gehört dem Treiber nicht.

Für die Suche nach einer Karte an mehreren Adressen: einblenden, prüfen,
wieder ausblenden. Beim Entladen räumt der Kernel selbst auf.

### DH_MEMERR

Nummer 54 · ab 6.9 (`DRV_VERSION` 0109h) · nicht auf 5.x · Auftrag

- `devhlp(DH_MEMERR, 0, einsprung, 0)`: der Treiber überwacht den Speicher
  (`ECC.SYS`), Einsprung aus `fent()`, 0 meldet ab. Ergebnis 0, 1 = ein
  anderer Treiber macht das schon.

Bei einem NMI ruft der Kernel den Einsprung mit ES:BX auf Platz für 64
Zeichen. Rückgabe 0: am Speicher liegt es nicht. Rückgabe 1: es wurden
falsche Daten gelesen, der Grund steht als Text mit 0 am Ende dort. Der
Kernel hält dann an und schreibt den Platten-Cache nicht mehr. Findet der
Treiber den Fehler selbst, etwa im Nachlauf, löst er `INT 2` aus und
antwortet auf die Rückfrage mit 1.

### DH_PCIFIND, DH_PCICLASS

Nummern 14 und 15 · Auftrag

- `devhlp(DH_PCIFIND, n, hersteller, geraet)`: Ort der n-ten Karte (ab
  0), Gerät FFFFh = jedes. FFFFh: keine. Kurz: `pci_find(hersteller,
  geraet, n)`.
- `devhlp(DH_PCICLASS, n, klasse, 0)`: Suche nach Klasse << 8 |
  Unterklasse, Unterklasse FFh = jede.

Der Ort ist Bus << 8 | Gerät << 3 | Funktion.

### DH_PCIREAD, DH_PCIWRITE

Nummern 16 und 17 · Auftrag

- `devhlp(DH_PCIREAD, wert, ort, register)`: Doppelwort aus dem
  Konfigurationsraum in die `unsigned long`-Variable. Ergebnis 0, 1 =
  kein PCI. Kurz: `pci_rd(ort, register)` liefert den Wert.
- `devhlp(DH_PCIWRITE, wert, ort, register_groesse)`: schreibt 1, 2 oder
  4 Byte, Größe im oberen Byte von CX. Kurz: `pci_wr(ort, register, wert,
  groesse)`.

```c
unsigned karte_da(void)                 /* -> Portadresse, 0 = keine */
{
    unsigned ort = pci_find(0x10EC, 0x8139, 0);

    if (ort == 0xFFFF)
        return 0;
    pci_wr(ort, 4, pci_rd(ort, 4) | 5, 2);  /* Ports, Busmaster an */
    return (unsigned)pci_rd(ort, 0x10) & 0xFFFC;
}
```

### DH_BIOSDISK

Nummer 4 · Auftrag

- `devhlp(DH_BIOSDISK, 0, platte, ziel)`: kopiert die 16 Byte
  Plattentabelle des BIOS (Platte 0 oder 1, INT 41h/46h) nach `ziel`.
  Ergebnis 0, 1 = so viele Platten kennt das BIOS nicht.

### DH_POLL

Nummer 46 · ab 6.7 · Auftrag

- `devhlp(DH_POLL, 0, einsprung, abstand)`: ruft den Einsprung alle
  `abstand` Takte (mindestens 1). Einsprung 0 meldet ab. Ergebnis 0, 1 =
  Tabelle voll (4 Treiber).

Für alles, was ohne Interrupt regelmäßig nachzusehen ist. Der Einsprung
kommt aus `fent()` (nächster Abschnitt), ES:BX zeigt auf eine `struct
net_run` mit dem Systemtakt. Er darf nicht schlafen und hat nur 1 KB
Stapel.

### DH_IDCREG, DH_ATTACHDD

Nummern 44 und 45 · ab 6.7 · Auftrag

- `devhlp(DH_IDCREG, 0, name, einsprung)`: meldet einen Einsprung für
  andere Treiber an. Der Name hat genau 8 Zeichen, mit Leerzeichen
  aufgefüllt. Ergebnis 0, 1 = belegt oder kein Platz (8 im System).
- `devhlp(DH_ATTACHDD, 0, name, ziel)`: sucht ihn und füllt `struct
  idc_ent`. Ergebnis 0, 1 = unbekannt.

Der Aufrufer ruft dann fern mit DS des anderen Treibers und ES:BX =
Struktur; das macht `idc_call()` aus `usblib.h`. Wer gefunden werden
will, muss vorher geladen sein. Er darf sich danach nicht mehr entladen
lassen (`DRV_DEINIT` ablehnen).

### DH_MOUREG, DH_MOUEVENT, DH_MOUEVENT2, DH_MOUABS

Nummern 9, 10, 52 und 57 · `DH_MOUREG` Auftrag und Nachlauf, die Ereignisse
überall, `DH_MOUEVENT2` ab 6.8 (`DRV_VERSION` 0105h), `DH_MOUABS` ab 6.10
(010Dh)

- `devhlp(DH_MOUREG, 0, art_tasten, irq)`: meldet die Maus an. Unteres
  Byte Zahl der Tasten, oberes die Art: 1 Bus, 2 seriell, 3 InPort,
  4 PS/2, 0 unbekannt.
- `devhlp(DH_MOUEVENT, dy, tasten, dx)`: eine Bewegung in Mickeys, dy > 0
  nach unten; Tasten `MOU_LEFT`, `MOU_RIGHT`, `MOU_MIDDLE`.
- `devhlp(DH_MOUEVENT2, dy, tasten | rad << 8, dx)`: dasselbe mit Rad.
  Das obere Byte sind Rasten mit Vorzeichen seit dem letzten Ereignis,
  > 0 zum Benutzer hin (runter). Ein Treiber ohne Rad bleibt bei
  `DH_MOUEVENT`; auf einem Kernel vor 6.8 gibt es nur dieses.
- `devhlp(DH_MOUABS, y, tasten | rad << 8, x)`: für Zeiger, die ihre Stelle
  nennen statt Schritte (Maus einer virtuellen Maschine, Tablett). `x` und
  `y` laufen von 0 bis FFFFh über das ganze Bild, der Kernel rechnet sie auf
  den Modus der Sitzung vorn um. Ergebnis 0 oder `MOUR_REL` (1): Vorn steht
  eine DOS-Box in Grafik, die Schritte braucht, übernommen wurden nur die
  Tasten. Kann das Gerät beides, schaltet der Treiber jetzt um.
- `DH_MOUEVENT` und `DH_MOUEVENT2` geben seit 6.10 `MOUR_ABS` (2) zurück, wenn
  die Sitzung vorn auch Stellen annimmt, sonst 0. Wer nur Schritte kennt,
  übergeht das. Vorbild: `drivers/mouse.c` mit `drivers/chip/vmmouse.h`.
- Mehrere Maustreiber zugleich (PS/2 und USB): Jeder nennt nur seine eigenen
  Tasten, der Kernel merkt sie je Treiber und verknüpft sie (6.10). Wer eine
  gedrückte Taste gemeldet hat, muss auch das Loslassen melden, auch wenn das
  Gerät abgezogen wird.

### DH_KBDLOCK, DH_KBDEVENT

Nummern 11 und 47 · `DH_KBDLOCK` Auftrag, `DH_KBDEVENT` ab 6.7, überall

- `devhlp(DH_KBDLOCK, 0, bits, 0)`: Bit 0 sperrt den Tastaturinterrupt,
  solange der Treiber selbst mit dem Tastaturcontroller spricht. Bit 1:
  der Mauskanal ist in Betrieb, der Kernel lässt dessen Bytes liegen.
- `devhlp(DH_KBDEVENT, 0, scancode, 0)`: Taste einer Tastatur, die nicht
  am Tastaturcontroller hängt. Scancode aus Satz 1, Loslassen mit 80h,
  ein Vorsatz E0h im oberen Byte; 0 fragt nur ab. Ergebnis: unten die
  Leuchten (1 Rollen, 2 Num, 4 Feststell), oben die Wiederholrate wie beim
  Befehl F3h. Die Wiederholung macht der Treiber selbst.

### DH_AUDREG

Nummer 13 · Auftrag

- `devhlp(DH_AUDREG, 0, 0, 0)`: dieser Treiber ist das Audiogerät. Danach
  kommt `DRV_AUDIO`. Der zuletzt geladene gewinnt. Ergebnis 0; seit 6.8
  auch 1, wenn ein anderer Tontreiber gemeldet ist und gerade benutzt
  wird (dann bleibt der alte).
- `devhlp(DH_AUDREG, 0, 1, 0)` (ab 6.8): nur fragen. 1 = ein anderer
  Tontreiber ist schon gemeldet, sonst 0. Die mitgelieferten Treiber
  fragen vor der Kartensuche und laden dann nicht. Ältere Kernel melden
  dabei an und geben 0 zurück.

### DH_GFXREG, DH_GFXFG, DH_GFXMODE

Nummern 38, 37 und 41 · ab 6.6 · Auftrag

- `devhlp(DH_GFXREG, 0, an, 0)`: 1 meldet den Treiber als `DISPLAY$` an,
  0 ab. Einer je System, der letzte gewinnt.
- `devhlp(DH_GFXFG, 0, immer, 0)`: Sitzung + 1, wenn die Sitzung des
  Aufrufers vorn ist und ihr Grafikbild auf der Karte steht, sonst 0. Mit
  `immer` = 1 die Sitzung + 1 in jedem Fall.
- `devhlp(DH_GFXMODE, 0, tabelle, anzahl)`: eigene Auflösungen, die das
  BIOS nicht kennt, als `struct gfx_xmode` (bis `GFX_NXMODE`). Programme
  sehen sie als Modus `GFX_XMODE` + i. Der Kernel schaltet den Grundmodus
  ein, der Treiber stellt bei `DRV_GFX` um. Ab 6.9 bis zu acht (vorher
  vier), und `base` = 0 heißt: der Kernel sucht den Grundmodus selbst
  (gleiche Farbtiefe). Ab 6.10 bis zu zehn, und `bpp` = 0 ist ein leerer
  Platz: Der Treiber kann ihn später füllen und die Tabelle neu melden.

### DH_GFXLIN

Nummer 56 · ab 6.9 (`DRV_VERSION` 010Bh), **vorläufig** · nicht auf 5.x ·
Anmeldung und Auftrag

Nur für Grafiktreiber: Die Karte kann linearen Bildspeicher,
ihr BIOS (VBE 1.2) kennt aber nur das Fenster bei A0000h.

- `devhlp(DH_GFXLIN, adresse_oben, kb, adresse_unten)` bei `DRV_INIT`: Der
  Kernel meldet Programmen die Modi des BIOS danach als linear, soweit das Bild
  in `kb` passt. Ergebnis 0.
- `DRV_GFX` mit `unit` = 1 und Bit 14 in `lba`: Der Modus steht, der Treiber
  schaltet jetzt den linearen Bildspeicher ein – der Kernel greift gleich
  danach darauf zu.
- `DRV_GFX` mit `unit` = 0 und `lba` = 3: Als Nächstes ruft der Kernel das
  BIOS. Der Treiber schaltet zurück auf das Fenster. `unit` = 0 mit `lba` = 0
  reicht dafür nicht, der Kernel sichert dann noch das Bild.
- `devhlp(DH_GFXLIN, 0, 0, 0)` meldet ab. Ergebnis 1: geht nicht, eine Sitzung
  steht in einem VESA-Modus; `DRV_DEINIT` dann mit `DRV_ERR_NOTREADY` ablehnen.

Vorbild: `drivers/s3.c`.

### DH_GFXMAP

Nummer 55 · ab 6.9 (`DRV_VERSION` 010Ah), **vorläufig** · nicht auf 5.x ·
Auftrag

- `devhlp(DH_GFXMAP, 0, sel, platz)`: blendet dem aufrufenden Programm die
  Register ein, die der Treiber mit `DH_PHYSMAP` als `sel` bekommen hat
  (`platz` 0 oder 1). Ergebnis ist ein Selektor für Ring 3, 0 = geht gerade
  nicht: Sitzung hinten, kein VESA-Modus oder einer, dessen Bild der Kernel
  sichert.
- `devhlp(DH_GFXMAP, 0, 0, 0)`: nimmt beide zurück, vor `DH_PHYSFREE` und
  beim Entladen.

Sobald die Sitzung den Vordergrund verlässt oder die Karte umgestellt wird,
legt der Kernel den Selektor auf unbenutzten Speicher mit der Grenze FFFFh.
Dort bleibt er, bis der Treiber `DH_GFXMAP` wieder ruft. Ein Programm, das
mitten in einer Folge von Registern unterbrochen wurde, schreibt den Rest so
ins Leere. Der Treiber wartet in `DRV_GFX`, bis die Einheit frei ist, und
bringt ein angefangenes Bild selbst zu Ende. Eigene Buszugriffe der Karte
(Bus-Master) schaltet er vorher ab, sonst könnte das Programm über die Karte
fremden Speicher lesen.

### DH_NETREG, DH_NETRX, DH_NETRXDONE

Nummern 23, 25 und 26 · `DH_NETREG` Auftrag, die anderen mit gesperrten
Interrupts

- `devhlp(DH_NETREG, 0, reg, 0)`: meldet eine Karte an (`struct
  net_reg`). Ergebnis ist ihre Nummer, FFFFh = kein Platz.
- `devhlp(DH_NETRX, 0, pkt, 0)`: ein Rahmen ist da, `ifc` und `len`
  gesetzt. Ergebnis 0: `sel:off` zeigt auf den Platz dafür. 1: verwerfen.
- `devhlp(DH_NETRXDONE, 0, pkt, 0)`: der Rahmen ist dorthin kopiert.

Siehe „Netzkarten“.

### DH_NETPROTO, DH_NETSEND, DH_NETCTL, DH_NETINFO, DH_NETKICK, DH_NETTAP

Nummern 24, 27, 28, 29, 30 und 43 · Auftrag, `DH_NETSEND`, `DH_NETCTL` und
`DH_NETKICK` auch Nachlauf

Die Seite des Protokollstapels. Nur wer TCPIP.SYS ersetzt oder die Karte
mitbenutzt, braucht sie.

- `devhlp(DH_NETPROTO, 0, proto, 0)`: meldet den Stapel an (`struct
  net_proto`). Ergebnis 0, 1 = es gibt schon einen.
- `devhlp(DH_NETSEND, 0, pkt, 0)`: Rahmen an die Karte `ifc`, Ergebnis
  `NS_OK`, `NS_FULL` oder `NS_ERR`.
- `devhlp(DH_NETCTL, 0, ctl, 0)`: Befehl `NC_*` an die Karte, 0 = gut.
- `devhlp(DH_NETINFO, 0, ifc, ziel)`: Anmeldung der Karte nach `ziel`,
  1 = keine solche Karte.
- `devhlp(DH_NETKICK, 0, 0, 0)`: den Nachlauf des Stapels bald rufen.
- `devhlp(DH_NETTAP, 0, tap, 0)`: zweiter Abnehmer mit eigenen
  Hardwareadressen an einer Karte (`struct net_tap`, ab 6.6); `ifc` =
  FFFFh meldet ab. Ergebnis 0, 1 = belegt oder ungültig.

### DH_COMREG

Nummer 49 · ab 6.7 · Auftrag und Nachlauf

- `devhlp(DH_COMREG, 0, reg, 0)`: meldet einen seriellen Anschluss an
  (`struct com_reg`). Ergebnis 4 = COM5 bis 8 = COM9, FFFFh = kein Platz.
- `devhlp(DH_COMREG, 0, 0, anschluss)`: meldet ihn ab.

Siehe „Serielle Anschlüsse“.

### DH_LPTREG

Nummer 53 · ab 6.9 · Auftrag und Nachlauf

- `devhlp(DH_LPTREG, 0, reg, 0)`: meldet einen Drucker an (`struct
  lpt_reg`). `want` = 0 nimmt den ersten Namen ohne Parallelanschluss,
  1 bis 3 genau diesen. Ergebnis 0 = LPT1 bis 2 = LPT3, FFFFh = kein
  Platz.
- `devhlp(DH_LPTREG, 0, 0, anschluss)`: meldet ihn ab.

Siehe „Druckeranschlüsse“.

### DH_VDDREG, DH_VDDSVC

Nummern 32 und 33 · Auftrag

- `devhlp(DH_VDDREG, 0, reg, 0)`: meldet ein Box-Modul an (`struct
  vdd_reg`). Ergebnis 0.
- `devhlp(DH_VDDSVC, 0, svc, 0)`: Dienst `VS_*` für das Modul (`struct
  vdd_svc`).

Siehe „Module für die DOS-Box“.

### DH_BLKREAD, DH_BLKWRITE, DH_BLKSYNC

Nummern 3, 34 und 40 · nur Dateisysteme · Auftrag; `DH_BLKWRITE` und
`DH_BLKSYNC` ab 6.6

- `devhlp(DH_BLKREAD, lba_hoch, geraet, lba_tief)`: Block in den
  DMA-Puffer lesen (`buf_sel` aus INIT, Offset 0). Ergebnis 0, 1 =
  Fehler. Ab 6.7 nehmen die Bits 8 bis 15 von `geraet` die Zahl der
  Blöcke auf, die das Modul gleich danach lesen wird (`geraet | n << 8`,
  bis 15): Der Kernel holt sie mit demselben Auftrag. Im Puffer steht
  weiter nur der eine Block. Ältere Kernel melden dann einen Fehler.
- `devhlp(DH_BLKWRITE, lba_hoch, geraet, lba_tief)`: den Puffer
  schreiben. Ergebnis 0, 1 = Fehler oder schreibgeschützt.
- `devhlp(DH_BLKSYNC, 0, art, 0)`: 0 schreibt alles Verzögerte auf die
  Platten (Schranke für ein Journal). 1 teilt nur mit, dass das Modul
  den Puffer selbst neu beschrieben hat; ohne diesen Aufruf hält
  `DH_BLKREAD` desselben Blocks den Puffer für aktuell.
- `devhlp(DH_BLKSYNC, start_hoch, 2 | geraet << 8, start_tief)` ab 6.8:
  ging auf der Partition, die beim Sektor `start` beginnt, seit der letzten
  Frage etwas verloren? 1 = ja, 0 = nein (ältere Kernel: immer 0). Ein
  Journal fragt nach jeder Schranke und schreibt bei 1 keinen Commit.

### DH_CDDA

Nummer 50 · ab 6.7 · nur Dateisysteme · Auftrag

- `devhlp(DH_CDDA, 0, geraet | CDDA_TOC, 0)`: Spurverzeichnis der CD
  (READ TOC, Format 0, Blocknummern) in den DMA-Puffer. Ergebnis 0,
  1 = Fehler oder keine CD, 2 = das Laufwerk kann es nicht.
- `devhlp(DH_CDDA, rahmen_hoch, geraet | voraus << 8, rahmen_tief)`: die
  ersten 1176 Byte eines Audiorahmens in den DMA-Puffer, mit `CDDA_HALF`
  die zweiten. Ein Rahmen hat `CDA_FRAME` (2352) Byte: 1/75 Sekunde,
  16 Bit, stereo. `voraus` (bis 63) sind die Rahmen, die das Modul gleich
  danach lesen wird; der Kernel holt so viele, wie er unterbringt.

Datenspuren liest der Aufruf nicht, dafür ist `DH_BLKREAD` da.

### DH_CPTAB, DH_UNINOTE, DH_TZ

Nummern 21, 20 und 39 · nur Dateisysteme · Auftrag; `DH_TZ` ab 6.6

- `devhlp(DH_CPTAB, 0, teil, 0)`: Unicode-Tabelle der Codepage des
  aufrufenden Programms, 128 Worte für 80h bis FFh. Teil 0 liefert den
  Selektor (0 = Codepage 437), 1 den Offset. Bei jedem Auftrag neu
  holen.
- `devhlp(DH_UNINOTE, laenge, name, unicode)`: das Original eines Namens,
  der in der Codepage Zeichen verliert. Beim Kopieren bekommt das Ziel
  dann den richtigen Namen.
- `devhlp(DH_TZ, 0, puffer, groesse)`: Wert von `TZ` aus der Umgebung des
  Programms. Ergebnis Länge, 0 = nicht gesetzt.

`modutil.h` enthält fertige Hilfen dafür.

### DH_ENTROPY, DH_PAGES, DH_FPUEMU

Nummern 35, 36 und 42 · ab 6.6 · Auftrag

Für Sonderfälle, je ein Treiber im System benutzt sie.

- `devhlp(DH_ENTROPY, 0, bytes, anzahl)`: echte Zufallszahlen für
  `DosRandom` beisteuern, bis 256 Byte.
- `devhlp(DH_PAGES, wert, was, 0)`: 0 holt eine Speicherseite (Nummer in
  die `unsigned long`-Variable), 1 gibt sie zurück, 2 liefert drei Werte
  in KB: eingebaut, frei, verfügbar. Ab 6.9 (`DRV_VERSION` 010Ch) beschreibt
  3 eine geholte Seite; `wert` zeigt auf drei `unsigned long`: Seitennummer,
  Versatz und Länge (oben) in Byte, Quelle als Fernzeiger. Ergebnis 0 = gut.
  So füttert `AWE64D.SYS` die Karte, die ihre Klänge selbst aus dem
  Hauptspeicher holt.
- `devhlp(DH_FPUEMU, 0, einsprung, art)`: Gleitkomma-Emulator anmelden
  (`struct emu_req`, `EMU_FORCE`, `EMU_NOBOX`). Ergebnis 0, 1 = es gibt
  einen Koprozessor, 2 = schon einer angemeldet. Nicht entladbar.

## Ferne Einsprünge

Netz, serielle Anschlüsse, USB, Nachlauf und Box-Module werden nicht über
`strategy()` gerufen, sondern über eigene Einsprünge. Der Kernel ruft
fern mit DS = Daten des Treibers und ES:BX = Struktur und erwartet das
Ergebnis in AX. Der Startcode hat dafür fünf Stück, `fent0` bis `fent4`.
Die Hilfe `fent(n, f)` aus `netlib.h` (für USB aus `usblib.h`) legt
Einsprung n auf eine C-Funktion und liefert den Offset zum Anmelden:

```c
#include "netlib.h"

static unsigned long letzter;

unsigned nachsehen(void __far *v)       /* alle 10 Takte */
{
    struct net_run __far *r = v;

    letzter = r->ticks;
    return 0;
}

unsigned starten(void)                  /* 0 = angemeldet */
{
    return devhlp(DH_POLL, 0, fent(2, nachsehen), 10);
}
```

## Platten und CDs

Der Treiber liefert Blöcke, sonst nichts. Partitionen, Dateisysteme,
Cache und Buchstaben sind Sache des Kernels. Vorlage: `platte`, 64 KB
Speicher als Laufwerk.

INIT meldet je Einheit `blocks[]` und `bsize[]`: 512 für Platten, 2048
für CDs, dazu Merkmale in denselben 16 Bit:

| Merkmal | Bedeutung |
|---|---|
| `DRV_BS_REMOVABLE` | Wechselplatte: Buchstabe auch ohne Medium, der Kernel fragt mit `DRV_MEDIA` |
| `DRV_BS_HOTPLUG` | zusätzlich: Gerät zum Einstecken, Buchstabe erst, wenn es steckt (ab 6.6) |
| `DRV_BS_GROUP(n)` | Sperrgruppe 1 bis 7: Einheiten verschiedener Gruppen dürfen gleichzeitig arbeiten |

`count` ist die höchste Blockzahl je Auftrag (bis 63, 0 = einer), dazu
`DRV_CNT_WMULTI` (WRITE nimmt ebenso viele, ab 6.6) und `DRV_CNT_CDRUN`
(CD liest mehrere Blöcke am Stück). Kann der Treiber mehr als 63, meldet
er die Zahl ab 6.10 zusätzlich in `lba` (bis 127, üblich `DRV_BIGCNT` = 64,
also 32 KB); `count` behält den Wert für ältere Kernel. Der Kernel schickt
nur ab 16 MB RAM so große Aufträge, der Puffer überschreitet keine
64-KB-Grenze. CD-Blöcke (2048 Byte) bleiben bei höchstens 16 je Auftrag.

**`DRV_READ` (1) und `DRV_WRITE` (2):** `lba` ist der erste Block,
`count` die Anzahl (0 = einer). Der Puffer liegt unter 16 MB und ist
zusammenhängend. Er kommt doppelt: `buf_phys` für Busmaster und
`buf_sel:buf_off` für Ports. Die Grenzen (`lba`, `count`, `unit`) prüft
der Treiber trotzdem. Ohne `DRV_CNT_WMULTI` schreibt der Kernel Block für
Block.

**`DRV_FLUSH` (3):** Schreib-Cache aller Einheiten leeren. Er kommt
nur, wenn seit dem letzten Mal geschrieben wurde. Kennt die Platte den
Befehl nicht, `DRV_OK` melden und darauf achten, dass das Fehlerbit den
nächsten Befehl nicht stört. Ab 6.8 zählt das Ergebnis: `DRV_ERR_IO`
heißt, dass Daten vielleicht nicht auf der Platte sind, `lba` nennt dann die
betroffenen Einheiten als Bitmaske (0 = keine Angabe, der Kernel nimmt alle
beschriebenen). Er meldet es den Programmen, die dort gerade schreiben, und
lässt das Laufwerk als nicht sauber stehen. SCSI-Treiber nehmen
`drivers/scsisync.h`.

**`DRV_MEDIA` (5):** nur für Wechselplatten, höchstens alle zwei
Sekunden. `DRV_OK` oder `DRV_ERR_NOTREADY`, `count` = 1 bei einem Wechsel
seit der letzten Frage, `lba` = Größe des Mediums.

**`DRV_EJECT` (6):** auswerfen, `DRV_ERR_CMD`, wenn das Gerät es nicht
kann.

**`DRV_CDAUDIO` (12):** `count` ist `CDA_*`, die Parameter stehen in `lba`
und `blocks[]`. `cda_cdb()` aus `cdaudio.h` macht daraus den fertigen
SCSI- oder ATAPI-Befehl, 6, 10 oder 12 Byte lang. Ab 6.7 kommt dazu
`CDA_READ` (80h, nur vom Kernel): Audiorahmen zu je 2352 Byte roh lesen,
bis 8 am Stück. Die Antwort (`cda_n` Byte) kann deshalb größer sein als
2048 Byte und geht in einen eigenen Puffer: immer `buf_phys` bzw.
`buf_sel:buf_off` aus dem Auftrag nehmen und nur gegen `CDA_MAX` prüfen.

Zwei Treiber für denselben Controller stören sich: vor der Suche
`claim()` rufen.

## Netzkarten

Vorlage: `netz`, eine Karte ohne Hardware, die PING beantwortet. Der
Treiber füllt eine `struct net_reg` (`version` = 1, `size`, `mac`, `mtu`,
`features`, `send_off`, `ctl_off`, `name`, `irq`, `io`) und ruft
`DH_NETREG`. TCPIP.SYS findet die Karte von selbst.

**Senden:** `send_off` bekommt eine `struct net_pkt` mit einem fertigen
Ethernet-Rahmen ohne Prüfsumme. In den Sendepuffer der Karte kopieren
(kurze Rahmen auf 60 Byte auffüllen) und sofort zurück: `NS_OK`,
`NS_FULL` (kein Puffer frei, der Stapel versucht es wieder) oder
`NS_ERR`.

**Empfangen** im Interrupt: `ifc` und `len` setzen, `DH_NETRX` rufen; bei
0 den Rahmen nach `sel:off` kopieren und `DH_NETRXDONE` melden, sonst
verwerfen und zählen. Beide Aufrufe verlangen gesperrte Interrupts.

**Steuern:** `ctl_off` bekommt eine `struct net_ctl` und liefert 0, bei
unbekannten Befehlen 1.

| Befehl | Aufgabe |
|---|---|
| `NC_LINK` (1) | `result`: Bit 0 Verbindung, Bit 1 vollduplex, oberes Byte Mbit/10, 255 = 10 Gbit (6.10) |
| `NC_MCAST` (2) | Empfangsliste: `len` / 6 Adressen bei `sel:off` |
| `NC_PROMISC` (3) | `arg` = 1: alles empfangen, 0: aus. Boxen und Mitschnitt wollen es unabhängig voneinander; der Kernel führt Buch und ruft den Treiber nur beim Wechsel |
| `NC_STATS` (4) | `struct net_stats` nach `sel:off` |
| `NC_POLL` (5) | Karte ohne Interrupt: jetzt abholen |
| `NC_CORK` (6) | ab 6.10, nur an Karten mit `NF_CORK`: `arg` = 1: es folgen gleich weitere Rahmen, die Karte darf sie sammeln; 0: jetzt alles senden |

Eine Karte ohne IRQ meldet `irq` = 0; der Stapel ruft dann je Takt
`NC_POLL`. Kann die Karte die Empfangsliste filtern, setzt sie
`NF_MCAST`, kann sie nur alles Mehrfache durchlassen, `NF_ALLMULTI`.

`NF_CORK` setzt, wer Rahmen in den Sendering legen und der Karte gesammelt
melden kann (in einer VM kostet jede Meldung mehr als der Rahmen). Der
Stapel gibt das Sammeln immer frei, bevor er schläft oder zurückkehrt; ist
der Ring voll, meldet der Treiber von sich aus. Vorlage:
`drivers/e1000.c` mit `chip/e1000.h`.

## Grafik

Vorlage: `grafik`. Den Modus stellt das VESA-BIOS der Karte ein, dafür
braucht es keinen Treiber. Ein Grafiktreiber beschleunigt: er lässt die
2D-Einheit füllen und kopieren und zeigt den Mauszeiger in Hardware.

Nach `DH_GFXREG` erreichen ihn Aufträge an den Namen `DISPLAY$` als
`DRV_IOCTL`; `fn` ist der Auftrag. Was der Treiber nicht kann, lehnt er
mit `DRV_ERR_CMD` ab, dann zeichnet die CPU.

| Auftrag | Aufgabe |
|---|---|
| `DDI_INFO` (0) | Chip, Version, Fähigkeiten `DDIC_*`, Farbtiefen `DDIB_*`; Hilfe `ddi_info_put()` |
| `DDI_SETUP` (1) | Breite, Höhe, Byte je Zeile, Farbtiefe des eingestellten Modus |
| `DDI_FILL` (2) | Rechteck füllen |
| `DDI_COPY` (3) | Rechteck kopieren, darf überlappen |
| `DDI_CURSOR` (4) | Zeigerform 32 × 32 |
| `DDI_CURPOS` (5) | Zeiger bewegen, x = -32768: aus |
| `DDI_ROWS` (10) | Zeilen verdoppeln (gestreckte Bilder); Hilfe `ddi_rows_do()` |
| `DDI_SYNC` (11) | warten, bis die Einheit fertig ist |
| `DDI_LIST` (12) | mehrere Flächen (`struct ddi_lfill`), einfarbige (`struct ddi_lmono`, Text) und farbige Bitmaps (`struct ddi_lcolor`) am Stück; mit `DDIC_LINE` (6.9, vorläufig bis 6.10) auch schräge Linien (`struct ddi_lline`), Punkt für Punkt nach der Regel in `fapi_abi.h`; mit `DDIC_ROP` (6.9, ebenso vorläufig) Kopien im Bild (`struct ddi_lcopy`) und in den Bits 4–7 von `fl` jedes Auftrags eine Verknüpfung (`DDL_ROP`); Fähigkeit `DDIC_LIST`; ohne `DDIC_SYNC` muss bei der Rückkehr alles gezeichnet sein. Falsche Angabe: den Rest verwerfen und `DRV_ERR_CMD` melden, die Oberfläche zeichnet dann alles neu; was davor stand, läuft noch, `DDI_SYNC` muss auch dann darauf warten |
| `DDI_MAP` (13) | ab 6.9, **vorläufig**: Register für das Modul in Ring 3 einblenden (`struct ddi_map`, `DH_GFXMAP`) und dessen Dateinamen nennen; Fähigkeit `DDIC_MAP`. Danach bis zum nächsten `DDI_SETUP` selbst nicht mehr zeichnen. Aufbau des Moduls: `gdr.h`, Vorbild `gdr/s3v.c` mit `gdr/gdrmain.h`, Matrox eigen in `gdr/mga.c`. `curs_ok` = 2: Zeichenaufträge ans Modul, der Mauszeiger bleibt beim Treiber |

Die Strukturen (`ddi_info`, `ddi_setup`, …) stehen in `fapi_abi.h`. Vor
jedem Auftrag prüfen, ob das Bild noch der Oberfläche gehört: liefert
`DH_GFXFG` etwas anderes als bei `DDI_SETUP`, mit `DRV_ERR_NOTREADY`
ablehnen. Koordinaten gegen das Bild prüfen, sonst schreibt die Karte in
fremden Speicher.

Normal wartet jeder Auftrag, bis die Karte fertig ist. Meldet der Treiber
`DDIC_SYNC` und ruft die Oberfläche nach `DDI_SETUP` einmal `DDI_SYNC`,
darf er vorher zurückkehren. Vor `DRV_GFX`, Schlaf und Entladen wartet er
immer.

**`DRV_GFX` (11):** `unit` = 1: das Bild der Sitzung `count` - 1 steht
wieder auf der Karte, Zeiger und eigene Einstellungen herstellen (`lba` =
Modus, `blocks[0]` = Breite | Höhe << 16, `blocks[1]` = Byte je Zeile |
Farbtiefe << 16). `unit` = 0: es geht gleich weg, Zeiger ausschalten.

## Ton

Nach `DH_AUDREG` kommt `DRV_AUDIO` (4) mit einer `struct aud_req`. Der
Kernel mischt nicht, er entscheidet, welches Programm zu hören ist; der
Treiber spielt einen Datenstrom.

| Auftrag | Aufgabe |
|---|---|
| `AR_CHECK` (0) | geht das Format? `a1` Rate, `a2` Kanäle, `a3` Bits |
| `AR_START` (1) | Format einstellen |
| `AR_WRITE` (2) | Daten annehmen, `result` = Bytes; wartet auf Platz |
| `AR_DRAIN` (3) | warten, bis alles gespielt ist |
| `AR_STOP` (4) | sofort aufhören |
| `AR_MIXER` (5) | Regler `a1` (`AUDMIX_*`) auf `a2` (0 bis 100, FFFFh = nur lesen). Der Kernel ruft ihn seit 6.9 auch selbst, mit den gemerkten Lautstärken: nach dem Laden und nach dem Schlaf |
| `AR_INFO` (6) | Name der Karte, 64 Byte |
| `AR_CAPS` (7) | `result` = `AUDCAP_*` |
| `AR_FMWRITE` (8) | Register des OPL schreiben |
| `AR_FMRESET` (9) | OPL stumm |
| `AR_MIDIWRITE` (10) | Bytes an den MIDI-Anschluss |
| `AR_MIDIRESET` (11) | alle Noten aus |
| `AR_AWE` (12) | Wavetable-Synthesizer |
| `AR_RECSTART` (13) | Aufnahme beginnen, Format wie `AR_CHECK` |
| `AR_READ` (14) | Aufnahme abholen; wartet auf den ersten Abschnitt |
| `AR_RECSTOP` (15) | Aufnahme beenden, `result` = verlorene Abschnitte |
| `AR_MIDIIN` (16) | MIDI-Eingang an (`a1` = 1, Puffer leer) oder aus (0), `result` = verlorene Bytes; nur mit `AUDCAP_MIDIIN` (ab 6.8) |
| `AR_MIDIREAD` (17) | empfangene MIDI-Bytes holen, wartet nie, `result` = Bytes |

`AR_WRITE` und `AR_READ` schlafen auf den Interrupt der Karte. In dieser
Zeit kann `AR_STOP` kommen: es weckt den Schläfer, und der kehrt mit dem
zurück, was er schon geschafft hat. Den DMA-Puffer liefert `DH_DMABUF`.
Was eine Karte nicht hat, meldet `AR_CAPS` nicht und wird mit
`DRV_ERR_CMD` abgelehnt.

## Maus und Tastatur

Eine Maus meldet sich mit `DH_MOUREG` an und gibt jede Bewegung mit
`DH_MOUEVENT` weiter, meist aus dem Interrupt. Zeiger, Doppelklick und
Verteilung an Programme und DOS-Boxen macht der Kernel.

Die Tastatur am Tastaturcontroller bedient der Kernel. Andere Tastaturen
melden ihre Tasten mit `DH_KBDEVENT`; Belegung, Sitzungswechsel und
DOS-Boxen arbeiten damit ohne weiteres Zutun.

## Serielle Anschlüsse

COM1 bis COM4 bedient der Kernel. Ein Treiber mit eigenen Anschlüssen
meldet jeden mit `DH_COMREG` an und nennt den Namen in seiner
Startmeldung. Der Einsprung `io_off` bekommt eine `struct com_io`:

| Befehl | Aufgabe |
|---|---|
| `CM_READ` (1) | abholen, was da ist, bis `len` Byte nach `sel:off`, `count` setzen |
| `CM_WRITE` (2) | nehmen, was gerade geht, `count` setzen |
| `CM_SET` (3) | Baudrate `baud`, Format `lcr` (seit 6.8 auch Bit 6 = Break; wer es nicht kennt, übergeht es), Leitungen `mcr` |
| `CM_STAT` (4) | dieselben Werte zurück, dazu `lsr` und `msr` |

Ergebnis `CS_OK`, `CS_BAD` (kann der Anschluss nicht), `CS_BUSY` (gleich
nochmal) oder `CS_GONE` (abgezogen). Gewartet wird im Kernel: 0 Bytes
sind keine Störung. Die Bits sind die eines 16550, auch wenn die Hardware
ganz anders aussieht. Kommt der Aufruf, während der Treiber schon in
einem anderen schläft, `CS_BUSY` melden.

DOS-Boxen sehen diese Anschlüsse nicht, weil es keine Ports gibt.

## Druckeranschlüsse

Parallelanschlüsse bedient der Kernel. Ein Treiber mit eigenen Druckern
(USB) meldet jeden mit `DH_LPTREG` an, Header `lptddi.h`. Der Einsprung
`io_off` bekommt eine `struct lpt_io`:

| Befehl | Aufgabe |
|---|---|
| `LM_WRITE` (1) | nehmen, was gerade geht, höchstens `len` Byte ab `sel:off`, `count` setzen |
| `LM_STAT` (2) | `stat` setzen: Bit 3 kein Fehler, 4 angewählt, 5 kein Papier, 7 nimmt Daten |
| `LM_CLOSE` (3) | ein Programm ist fertig: Gesammeltes hinausgeben |

Ergebnis `LS_OK`, `LS_BAD` (unbekannter Befehl), `LS_BUSY` (gleich
nochmal), `LS_GONE` (abgezogen) oder `LS_OFFLINE` (Papier fehlt, Fehler
am Gerät: der Kernel gibt gleich auf). Gewartet wird im Kernel: 0 Bytes
sind keine Störung, erst nach 30 s ohne Fortschritt meldet er dem Programm
einen Fehler. Was der Treiber mit `count` annimmt, muss er auch drucken;
er darf es puffern.

DOS-Boxen drucken über diese Anschlüsse wie über einen Parallelanschluss,
wenn der Drucker beim Start der Box schon da ist.

## USB

Drei Schichten: Host-Treiber (UHCI, OHCI, EHCI, xHCI), der USB-Kern USBD.SYS
und Klassentreiber für die Geräte. Neu zu schreiben ist fast immer nur
ein Klassentreiber. Er braucht `CPU = -3` und `usblib.h` und läuft nicht
auf 5.x.

1. INIT: `usbd_find()` sucht USBD.SYS. Mit `UD_CLREG` anmelden, für
   welche Geräte (Klasse, Unterklasse, Protokoll oder Hersteller und
   Produkt, FFh und FFFFh = egal).
2. `CL_ATTACH`: ein passendes Gerät steckt, `struct usb_dev` beschreibt es
   samt Endpunkten. 0 = übernommen, 1 = nicht meins. Schon gesteckte
   Geräte kommen gleich nach der Anmeldung.
3. Übertragen mit `UD_XFER` und einer `struct usb_req`.
4. `CL_DETACH`: abgezogen. Laufende Aufträge enden mit `US_GONE`.

Ein Aufruf an USBD geht über `IDC(&usbd, &ruf)` mit einer `struct
usb_call`.

| Aufruf | Aufgabe |
|---|---|
| `UD_HCREG` (1) | Host-Treiber meldet einen Controller an |
| `UD_HCRESET` (2) | Host-Treiber: Controller neu, alle Geräte weg |
| `UD_CLREG` (3) | Klassentreiber anmelden |
| `UD_XFER` (4) | übertragen, Ergebnis `US_*` |
| `UD_CANCEL` (5) | Dauerauftrag beenden |
| `UD_SCAN` (6) | Anschlüsse jetzt prüfen |
| `UD_PORTOFF` (7) | Anschluss abschalten („sicher entfernen“) |
| `UD_RELEASE` (8) | Gerät abgeben |
| `UD_INFO` (9) | `struct usb_dev` eines Geräts |
| `CL_ATTACH` (1) | an den Klassentreiber: Gerät da |
| `CL_DETACH` (2) | an den Klassentreiber: Gerät weg |
| `HC_XFER` (1) | an den Host-Treiber: übertragen |
| `HC_CANCEL` (2) | an den Host-Treiber: Dauerauftrag beenden |
| `HC_PORT` (3) | an den Host-Treiber: Anschluss abfragen, zurücksetzen (`PO_*`, `UP_*`) |
| `HC_POLL` (4) | an den Host-Treiber: ohne Interrupt nachsehen |
| `HC_OPEN` (5) | an den Host-Treiber mit `HCS_OPEN`: Adresse vergeben (6.10) |
| `HC_CLOSE` (6) | ebenso: Gerät abgezogen, Adresse in `arg` |
| `HC_HUB` (7) | ebenso: das Gerät ist ein Hub mit `nports` Anschlüssen |
| `UD_RESET` (10) | Anschluss zurücksetzen, Adresse und Konfiguration neu setzen; die Kennung bleibt (6.9); `p` = `URF_QUIET`: ohne Meldung, `URF_ALT`: bei mehreren Fassungen (UAS) danach Konfiguration 0, wieder die eigene und Fassung 0 (6.10) |

`UT_CTRL` und `UT_BULK` sind synchron: der Aufruf kehrt zurück, wenn die
Daten da sind. Er schläft; aus dem Nachlauf deshalb `UF_NOSLEEP` setzen
und bei `US_BUSY` später wieder versuchen. `UT_INTR` ist ein
Dauerauftrag: die Funktion in `done` wird je Bericht im Interrupt
gerufen, bis `UD_CANCEL`. Puffer sind physische Adressen und liegen in
einem Segment aus `DH_DMABUF`. `CL_ATTACH` und `CL_DETACH` kommen oft aus
dem Nachlauf und dürfen nicht schlafen.

Ein Host-Treiber, dessen Controller die Adressen selbst vergibt (xHCI),
meldet in `speeds` zusätzlich `HCS_OPEN`. USBD setzt dann selbst
keine Adresse, sondern ruft `HC_OPEN` mit einer `struct usb_hcdev` (Tempo,
Root-Anschluss, Weg über die Hubs). `HC_OPEN`, `HC_CLOSE` und `HC_HUB`
dürfen nicht schlafen.

## Dateisysteme

Vorlage: `dateisys`, ein tar-Archiv als Laufwerk. Geladen wird mit
`IFS=NAME.IFS`. `DRV_INIT` meldet in `units`, wofür sich das Modul
interessiert: `IFS_CLASS_CD` (Medien mit 2048-Byte-Blöcken),
`IFS_CLASS_DISK` (Partitionen, die kein FAT sind). Danach kommen nur noch
Aufträge `IFSM_*` als `struct ifs_req`; `DRV_INFO`, `DRV_DEINIT` und die
anderen `DRV_*` gibt es für Dateisysteme nicht.

`status` steht beim Aufruf auf 1 und `result` auf der passenden Antwort
für „kann ich nicht“. **Unbekannte Aufträge also gar nicht anfassen.**
Erledigt heißt `status` = 0. Fehler beim Schreiben: `status` ungleich 0
und `result` = `IFS_ERR`, `IFS_WP`, `IFS_FULL`, `IFS_EXIST`,
`IFS_DENIED`, `IFS_LOCKED` oder `IFS_INUSE`.

| Auftrag | hinein | heraus |
|---|---|---|
| `IFSM_PROBE` (17h) | `dev`, `start`, `psize`, `n` = Partitionstyp | `status` 0: gehört mir; `result` Bit 0: nicht sauber abgemeldet |
| `IFSM_MOUNT` (10h) | `n` = 1: alles neu einlesen | `status`; kommt vor jedem Zugriff |
| `IFSM_OPEN` (11h) | `path` | `f` |
| `IFSM_READ` (12h) | `f`, `pos`, `sel:off`, `len`; `n` (ab 6.10) = so viele Sektoren ab `pos` darf das Modul am Stück in den Cache holen, auch über `len` hinaus, 0 = nur `len` (Hinweis) | `result` Bytes |
| `IFSM_READDIR` (13h) | `path`, `n` = Nummer | `de` |
| `IFSM_ISDIR` (14h) | `path` | `status` 0: Verzeichnis |
| `IFSM_LABEL` (15h) | | `de.name`, `de.size` = Seriennummer |
| `IFSM_NAMEPATH` (16h) | `path`, `n` = 1: kurze Namen | `path` in der Schreibung des Datenträgers |
| `IFSM_CREATE` (18h) | `path`, `de.name` = Name wie getippt | `f` |
| `IFSM_WRITE` (19h) | `f`, `pos`, `sel:off`, `len` | `result` Bytes, `f` |
| `IFSM_CLOSE` (1Ah) | `f` mit `IFS_F_*` | |
| `IFSM_REMOVE` (1Bh) | `path` | |
| `IFSM_MKDIR` (1Ch) | `path`, `de.name` | |
| `IFSM_RMDIR` (1Dh) | `path` | |
| `IFSM_MOVE` (1Eh) | `path`, `path2`, `de.name` | |
| `IFSM_SPACE` (1Fh) | | `pos` = freie Bytes, `f.size` = freie KB |
| `IFSM_SETINFO` (20h) | `path`, `n` = 1 Attribut, 2 Zeit | |
| `IFSM_TRUNCATE` (21h) | `f`, `pos` = neue Größe | `f` |
| `IFSM_BMAP` (22h) | `f`, `sel:off`, `n` | `result` = Zahl der Stücke |
| `IFSM_STATE` (23h) | `n` = 1 in Benutzung, 0 abmelden | |
| `IFSM_PREALLOC` (24h) | `f`, `pos` = künftige Größe | nur ein Hinweis |
| `IFSM_LINK` (25h) | `n` = `IFSL_HARD` (`path` neu, `path2` vorhanden, `de.name`), `IFSL_SYM` (`path` neu, `path2` Text), `IFSL_READ` (`path`), `IFSL_CAPS` | READ: `path2` = Text; CAPS: `result` = 1 harte, 2 symbolische Links (ab 6.8, DDI 1.6; Module ohne Links antworten mit Fehler) |

- **Pfade** sind kanonisch und groß geschrieben: `\DIR\DATEI`, bis 260
  Zeichen. Beim Vergleich Groß und Klein gleich behandeln.
- **Lange Namen** kommen in `de.name`, ein 8.3-Name dazu in `de.sname`.
  Er muss eindeutig sein und immer gleich bleiben, DOS-Programme öffnen
  die Datei damit.
- **Zustand** nur je `dev` und `start` halten, nie je Buchstabe.
- **Schlafen:** `DH_BLKREAD` schläft. Inzwischen kann ein Auftrag für ein
  anderes Laufwerk kommen. Was über einen Lesezugriff hinweg gelten muss,
  gehört in einen Zustand je Datenträger. Der Block liegt nur bis zum
  nächsten Lesen im Puffer.
- **Schreiben:** nach jedem Auftrag muss der Datenträger stimmig sein.
  Nach jedem Test mit einem fremden Prüfprogramm nachsehen
  (`e2fsck`, `fsck.exfat`).

## Drucker

Vorlage: `drucker`. Ein Druckmodul ist kein Treiber in Ring 0, sondern
eine DLL ohne Datensegment, die die Oberfläche aus `\DOS\SYSTEM` lädt.
Die Oberfläche zeichnet die Seite selbst als Raster. Das Modul setzt die
Zeilen nur in die Sprache des Druckers um.

Einziger Einsprung ist `PDIENTRY` mit einer `struct pdi_req`; Ergebnis
`PDI_OK`, `PDI_ERR_CMD`, `PDI_ERR_PARM` oder `PDI_ERR_SPACE`.

| Befehl | Aufgabe |
|---|---|
| `PDI_INFO` (0) | Angaben zu Gerät `dev`: Name, Auflösung, Fähigkeiten `PDC_*`, Größe des Arbeitsbereichs |
| `PDI_START` (1) | Auftrag beginnt |
| `PDI_PAGE` (2) | Seite beginnt |
| `PDI_ROWS` (3) | `n` Zeilen ab `y`, je Ebene ein Zeiger in `row[]`, 1 = Punkt |
| `PDI_ENDPAGE` (4) | Seite fertig |
| `PDI_END` (5) | Auftrag fertig |
| `PDI_ABORT` (6) | Auftrag abgebrochen, nichts mehr schreiben |
| `PDI_ESCAPE` (7) | Befehl eines Windows-Programms durchreichen |

Seit Druck-DDI 1.1:

- **Auflösungen** in `pdi_info.res[]`, höchste zuerst, 0 = Ende. Steht
  dort nichts, gelten 300, 150 und 75 dpi.
- **`PDI_MORE`** (4) als Ergebnis von `PDI_ROWS` oder `PDI_ENDPAGE`: der
  Puffer ist voll, die Arbeit noch nicht fertig. Die Oberfläche holt die
  Ausgabe ab und wiederholt denselben Aufruf mit leerem Puffer, bis
  `PDI_OK` kommt. Wie weit das Modul war, merkt es sich in `work`.
- **`PDC_PORTRAIT`**: der Drucker kann nicht drehen. Querseiten kommen
  dann schon gedreht, `job` beschreibt sie als Hochformat.
- **`PDC_FANFOLD`**: Endlospapier 8 1/2 x 12 Zoll (`paper` = 40).
- Ohne `PDC_COPIES` schickt die Oberfläche die Seite so oft, wie Kopien
  verlangt sind.

Geschrieben wird in den Puffer `out` mit den Hilfen aus `pdrlib.h`
(`put()`, `pstr()`, `numtxt()`). Vor jedem Befehl sind dort mindestens
`PDI_OUTMIN` Byte frei. Zustand gibt es nur in `work`, statische
Variablen sind verboten. In der `.MAP`-Datei muss DGROUP die Länge 0
haben.

## Module für die DOS-Box

Vorlage: `box`. Ein Box-Modul bildet für DOS-Programme ein Gerät nach. Es
meldet sich mit `DH_VDDREG` und einer `struct vdd_reg` an: `name`, `flags`
und bis zu vier Einsprünge. Jeder bekommt eine `struct vdd_call`.

| Einsprung | gerufen mit |
|---|---|
| `io_off` | Portzugriffen, die der Kernel nicht selbst behandelt, wenn `flags` `VDDF_ANYPORT` hat |
| `int_off` | Software-Interrupts aus `ints[]` |
| `ev_off` | Ereignissen `VDD_EV_*` |
| `tick_off` | dem Takt, wenn mit `VS_TICK` bestellt |

Geht der Zugriff das Modul nichts an, antwortet es `VDD_NOTMINE`. Bei
`VDDF_ANYPORT` kommen alle fremden Ports hierher, also zuerst den Port
prüfen. Der Wert eines `VDD_IN` kommt in `val`, das Ergebnis ist 0.

Zustand immer je Box halten (`task`, bis `VDD_NTASK`) und bei
`VDD_EV_CREATE` zurücksetzen. Bei `VDD_EV_DESTROY` alles schließen, was
die Box offen hatte.

Dienste über `DH_VDDSVC`:

| Dienst | Aufgabe |
|---|---|
| `VS_RD` (1), `VS_WR` (2) | Speicher der Box lesen, schreiben |
| `VS_FAPI` (3) | FAPI-Aufruf im Namen der Box |
| `VS_IRQ` (4) | virtuellen Interrupt auslösen |
| `VS_VECDEF` (5) | welche Interrupts das Programm nicht übernommen hat |
| `VS_TICK` (6) | Takt bestellen |
| `VS_IOPERM` (7) | Ports freigeben oder abfangen |
| `VS_FGRES` (8) | die Box bekam echte Hardware |
| `VS_AUD` (9) | Tonausgabe |
| `VS_HK` (10) | Schalter aus DOSBOX.INI |
| `VS_PGALLOC` (11), `VS_PGFREE` (12) | Speicherseiten holen, freigeben |
| `VS_MAP` (13) | Seiten im Oberen Speicher einblenden |
| `VS_COPY` (14) | zwischen Box, Modul und Seiten kopieren |
| `VS_INFO` (15) | Angaben `VI_*` |
| `VS_VREGS` (16) | Registerstand eines Grafikmoduls |
| `VS_MOUSE` (17) | Maus der Sitzung |
| `VS_CBARM` (18) | Rückruf in die Box |
| `VS_NBQ` (19) | NetBIOS-Dienst |
| `VS_VRES` (20), `VS_VFREE` (21), `VS_VMAP` (22) | auslagerbarer Speicher |

`VS_FAPI` und `VS_VMAP` können schlafen. Welche Felder ein Dienst liest,
steht in `vdd.h`.

## Prüfen

1. **In einer virtuellen Maschine anfangen.** QEMU startet schnell und
   ist nachsichtig: Zugriffe über die Segmentgrenze fallen dort nicht
   auf, Wartezeiten der Hardware auch nicht.
2. **Danach 86Box.** Es bildet einzelne Karten, IRQ, DMA und Zeitverhalten
   genauer nach. Was dort läuft, läuft meist auch auf dem echten Gerät.
3. **Laden, entladen, wieder laden**, mehrmals hintereinander. Ohne
   Gerät laden: es muss bei „kein Gerät gefunden“ bleiben.
4. **Unter Last**: zwei Sitzungen kopieren gleichzeitig, dabei Töne oder
   Netzverkehr. Fehler beim Schlafen zeigen sich erst so.
5. **Ohne Interrupt**: einen Schalter `/NOIRQ` vorsehen. Er hilft auch
   Benutzern mit einem IRQ-Konflikt.
6. **Mit wenig Speicher**: 4 MB sind die Untergrenze von 6.x.

Werkzeuge in AT-DOS: `DEVLOAD /L` (Treiber, Port, IRQ), `DMESG`
(Meldungen), `MSD` (Belegungsliste), `MEM` (Speicher). Beim Start zeigt
F8 jede Zeile der CONFIG.SYS zur Bestätigung, F5 übergeht sie: so kommt
man an einem Treiber vorbei, der den Start aufhält.

## Auch für AT-DOS 5.x

Die Schnittstelle ist auf 5.x dieselbe, soweit der Kernel die Nummer
kennt. Damit ein Treiber auf dem 286 läuft: `CPU = -2` lassen (Vorgabe),
keine 32-Bit-Register und -Ports, kein `DH_PHYSMAP`. USB gibt es dort
nicht.

## Lizenz

Das DDK steht unter der GPL, Version 2 oder neuer, ohne Ausnahme. Ein
Treiber enthält den Startcode und die Hilfen aus `ddk/h`, er steht damit
ebenfalls unter der GPL. Fremder Code muss dazu passen; seine Herkunft
gehört in den Kopf der Datei.
