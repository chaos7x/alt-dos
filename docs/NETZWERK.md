<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Netzwerk (seit AT-DOS 6.2)

Stand 18.11.2026, abgestimmt mit dem Nutzer: TCP/IP als **Ring-0-Modul**
(nicht im Kernel – erstes Codesegment und DGROUP sind voll –, nicht als
Ring-3-Dienst – Taskwechsel je Paket kosten auf dem 386 zu viel), Karten-
treiber über eine **eigene schlanke Schnittstelle** statt NDIS 2 (ein
Stapel, also kein Protocol Manager; je Richtung genau eine Kopie).
Vorbild für die Aufteilung: OS/2 TCP/IP 1.x (INET.SYS + Socket-Aufrufe).
Der Entwurf ist umgesetzt (mit 6.2 freigegeben) und seitdem gewachsen: IPv6,
Firewall, TLS, SSH, SMB, Domäne, weitere Netzkarten – Stand in den
Abschnitten unten.

Zukunftsfähig gebaut (Wunsch des Nutzers): die Treiberanmeldung trägt
Version und Merkmale (später DMA direkt in die Puffer des Stapels für
Gigabit), und **IPv6 wird von Anfang an mitgedacht** – Adressen,
Sockets, Verteiler, TCP/UDP sind familienunabhängig; umgesetzt wird
zuerst IPv4, IPv6 als eigene Stufe ohne neues API und ohne neue Treiber.

## Schichten

```
 Programme (Ring 3)      PING  IPCONFIG  WGET ...   (FAPI, 286-Code)
        |  FAPI_NET (Sockets, Schnittstellen, Namen)
 Kernel  -- net.c: Socket-Handles in der Dateitabelle, Weiterleitung,
        |           Netz-Schnittstellen, Weckruf ("Unterbrechungsnachlauf")
 TCPIP.SYS (Ring 0, eigenes Codesegment + Kernelsegmente für Puffer)
        |  ARP, IPv4, ICMP, UDP, TCP, DHCP, DNS-Auflöser
        |  DevHlp DH_NET*: Rahmen senden / Empfangsring
 RTL8139.SYS, PCNET.SYS, E1000.SYS, NE2000.SYS (Ring 0, mit IRQ)
```

## Kartentreiber <-> Kernel

Ein Kartentreiber ist ein gewöhnlicher Treiber (DRV1, `DRV_INIT` meldet
0 Blockgeräte wie MOUSE.SYS, `DRV_DEINIT` hält die Karte an). Neu:

- `DH_NETREG` (23): BX = Zeiger auf `struct net_reg` im Treiber-DS
  -> AX = Schnittstelle 0..3 (`NNETIF` 4) bzw. Fehler. Inhalt:
  `version` (1), `size` (Strukturgröße – spätere Felder hängen hinten
  an, der Kernel liest nur, was er kennt), MAC 6 Byte, MTU,
  Sendeeinsprung und Steuereinsprung im Treiber-CS, `features`:
  - `NF_MCAST`: Mehrfachempfang mit Adressliste (IPv6 braucht ihn von
    Anfang an: Neighbor Discovery schickt an 33:33:FF:xx:xx:xx),
    sonst `NF_ALLMULTI` (alles Mehrfache annehmen) – eins von beiden
    ist Pflicht;
  - `NF_RXDMA` (später): der Treiber nimmt physische Adressen von
    Empfangsplätzen vorab (`DH_NETRXPOST`) und lässt die Karte direkt
    hineinschreiben – keine Kopie mehr (Gigabit, e1000 in Proxmox);
  - `NF_TXSG` (später): Senden aus bis zu vier Stücken (Kopf + Daten
    getrennt, kein Zusammenkopieren);
  - `NF_CSUM4`/`NF_CSUM6` (später): Karte rechnet Prüfsummen.
  Heute meldet RTL8139 nur `NF_MCAST`; der Kernel wählt je Merkmal den
  schnelleren Weg, alte Treiber laufen unverändert.
- **Empfang:** der Kernel legt je Schnittstelle einen Empfangsring an
  (Kernelsegment, Plätze zu 1.536 Byte, Vorgabe 16 = 24 KB, unter 3,5 MB
  RAM 8). Der Treiber kopiert im IRQ den Rahmen direkt von der Karte in
  den nächsten freien Platz (`DH_NETRX` 24: BX = Schnittstelle -> AX =
  Offset des Platzes, Selektor fest aus der Anmeldung; danach
  `DH_NETRXDONE` 25 mit CX = Länge). Ring voll -> Rahmen verworfen und
  gezählt (wie eine echte Karte bei Überlauf). Kein Speicher wird im IRQ
  geholt.
- **Senden:** TCPIP.SYS ruft über den Kernel den Sendeeinsprung fern mit
  DS = Treiberdaten, ES:BX = Rahmen, CX = Länge (mit Ethernet-Kopf, ohne
  FCS). Der Treiber kopiert in seinen Sendepuffer (RTL8139: vier Puffer
  zu 2 KB über `DH_DMABUF`, PCnet/e1000: Deskriptorringe) und kehrt sofort
  zurück; alle Puffer belegt -> AX = 1 (später nochmal), TCPIP hält den
  Rahmen in seiner Schlange.
- Steuereinsprung `net_ctl`: Verbindung (Kabel, Geschwindigkeit),
  Zähler, Liste der Mehrfachadressen (IPv4 224.0.0.1, IPv6 ff02::1 und
  die Solicited-Node-Adressen), Promiscuous für die DOS-Boxen.
- Der Kernel verteilt empfangene Rahmen nach Ethertyp: 0800h (IPv4),
  0806h (ARP), 86DDh (IPv6) an TCPIP.SYS, der Rest später an Packet-
  Driver-Boxen.

Ein Packet Driver (INT 60h-Schnittstelle von FTP Software) für die
DOS-Boxen kommt später obendrauf: eine Box bekommt eigene Ethertypen oder
alle Rahmen, die TCPIP.SYS nicht für sich nimmt.

Zweiter Abnehmer (6.6, 18.12.2026): `DH_NETTAP` (43, `struct net_tap`)
hängt `VNE2000.SYS`, die virtuelle NE2000 der DOS-Boxen, an eine Karte.
Der Kernel verteilt Empfang nach der Zieladresse (AT-DOS, Boxen, Rundruf
an beide), die Karte läuft dafür mit `NC_PROMISC`; Senden der Boxen geht
über `DH_NETSEND`, Rahmen zwischen AT-DOS und Boxen ohne Karte. Einzelheiten
`docs/DOSBOX.md` „Netzwerkkarte in der Box“.

## Wo die Protokolle laufen

Im IRQ nur kopieren und `net_kick` (Merker setzen). Die eigentliche
Arbeit (ARP beantworten, IP zerlegen, TCP-Zustände, Zeitgeber für
Wiederholungen) macht ein **Nachlauf** wie die Softirqs von Linux 2.0:
der Scheduler ruft vor HLT, nach jedem FAPI-Aufruf und aus dem 100-Hz-
Takt (nur aus Ring 3, wie preempt) `net_run()`, wenn Arbeit ansteht –
das ruft `TCPIP.SYS` mit `NETM_RUN`. Der Nachlauf schläft nie, nimmt
nicht `klock`, nur die Sperre des Moduls (`MOD_NET`); ist sie belegt,
erledigt es der Besitzer beim Abgeben. Damit antwortet AT-DOS auf PING
und ARP auch, wenn kein Programm das Netz benutzt.

## Sockets für Programme

`FAPI_NET` (5Bh), BX = Unterfunktion, **ohne Kernelsperre** (BIGLOCK.md:
Netzstapel von Anfang an ohne `klock`), Wartende schlafen per ProcBlock
im Modul und wachen über `net_kick` bzw. Fristen auf.

- Sockets sind **Handles in der Dateitabelle** (`OF_SOCK`): DosRead/
  DosWrite/DosClose gehen (Umleitung, Pipes in CMD), task_end schließt
  sie, Kinder erben sie wie Dateien. Abbildung auf den Socket des Moduls
  über `files[k].first`.
- Aufrufe wie BSD (OS/2 TCP/IP, Winsock dachten genauso): SOCKET
  (Familie AF_INET/AF_INET6, TCP/UDP), BIND, CONNECT, LISTEN, ACCEPT, SEND/RECV, SENDTO/RECVFROM,
  SHUTDOWN, SELECT (bis 8 Handles, Frist in ms; umgesetzt 18.11.2026), GETOPT/SETOPT
  (nicht blockierend, Fristen, Puffergrößen), GETNAME/GETPEER.
  Signale (Strg+C) brechen Warten ab.
- Adressen wie BSD/RFC 3493: `struct fapi_sockaddr` mit Länge und
  Familie vorn, Platz für 28 Byte (`sockaddr_in6`: Port, Flowinfo,
  16 Byte Adresse, Scope); `sockaddr_in` (16 Byte) ist der Anfang davon.
  Jeder Aufruf bekommt Zeiger + Länge, nie eine feste Struktur – IPv6
  braucht kein neues API. Ein AF_INET6-Socket nimmt auch IPv4 als
  ::ffff:a.b.c.d (IPV6_V6ONLY schaltet es ab). Programme schreiben
  Adressen nur über Hilfen in `apps/net.h` (`net_pton`/`net_ntop`,
  RFC 5952 mit `::`), nie selbst.
- Namen wie `getaddrinfo`: RESOLVE liefert eine Liste von Adressen mit
  Familie (A und AAAA), Reihenfolge nach RFC 6724 vereinfacht (IPv6 vor
  IPv4, wenn eine globale IPv6-Adresse da ist).
- Schnittstellen und Namen: IFINFO (je Schnittstelle eine Liste von
  Adressen beider Familien mit Präfixlänge und Herkunft – fest, DHCP,
  SLAAC, link-lokal –, Gateways, DNS, MAC, Zähler, Leases), IFSET
  (feste Adresse), RESOLVE (DNS-Auflöser im Modul, kleiner Cache), PING (ICMP-Echo direkt,
  spart einen Roh-Socket).
- Unter MS-DOS (gebundener Stub) gibt es kein Netz -> Fehler; Packet
  Driver dort erst, wenn es jemand braucht.

## TCPIP.SYS

- Ein Codesegment (Ziel unter 48 KB), Daten im DS (Tabellen) plus
  Kernelsegmente über `DH_KSEG` für Puffer: Sendeschlange, je TCP-
  Verbindung Empfangs- und Sendefenster (Vorgabe je 8 KB, `/W:`),
  höchstens 32 Sockets (`/S:`). Speicher wird erst bei SOCKET geholt.
- **Familienunabhängig innen:** jede Adresse 16 Byte (IPv4 als
  ::ffff:a.b.c.d, RFC 4291), Socket-/TCP-/UDP-Blöcke, Routing-Tabelle
  (Präfix + Länge, längster Treffer), Nachbarn-Tabelle und Prüfsumme
  (Pseudokopf mit 4 oder 16 Byte) gibt es nur einmal. Nur die
  Netzwerkschicht ist doppelt: `ip4_in/out` und `ip6_in/out`.
  Nachbarn: ein Cache für ARP und Neighbor Discovery (Zustände wie
  RFC 4861: unvollständig, erreichbar, veraltet, prüfen).
- ARP (Cache 16 Einträge, Warteschlange je Ziel 1 Rahmen), IPv4 ohne
  Optionen, Zerlegen/Zusammensetzen (Zusammensetzen bis 8 KB, ein
  Datagramm gleichzeitig), ICMP Echo/Unerreichbar, UDP, TCP nach RFC 793/
  1122: MSS, Fenster, Wiederholung mit RTT-Schätzung (Jacobson/Karels),
  verzögertes ACK, Nagle (Minshall), TIME_WAIT gekürzt; Fensterskalierung
  und SACK seit 6.10 („Netzlaufwerke an schnellen Leitungen“).
- IPv6 umgesetzt 18.11.2026 (`net/ip6.h`), abweichend vom Entwurf
  unten: keine Datenschutzadressen, DHCPv6 nur zustandslos; Kennung
  EUI-64 statt RFC 7217. Fragmente (IPv4 und IPv6), Pfad-MTU, MLD und
  DHCPv6 seit 11.12.2026 (Abschnitt „Pfad-MTU, Fragmente, MLD,
  DHCPv6“). Ein Nachbarcache für ARP und ND (16-Byte-Schlüssel),
  eigene gespiegelte Rahmen (gleiche Absender-MAC) werden verworfen.
  Je Karte eine globale und eine lokale Adresse (ULA fc00::/7) neben
  der link-lokalen: kündigt der Router beide Präfixe an (Fritz!Box:
  öffentlich + fd00::/64), bekommt jedes Ziel den passenden Absender –
  ULA-Ziele die ULA (direkt im LAN), alles andere die globale, ohne
  globale die ULA. Vorher nahm TCPIP.SYS nur das zuletzt genannte Präfix
  (oft die ULA, kein IPv6 ins Internet); der erste Fix (nur die
  öffentliche) machte ULA-Rechner im LAN unerreichbar (beides vom Nutzer
  an seinem LAN gemeldet, 20.11.2026). Eine ULA zählt beim Auflösen von
  Namen nicht als globale Adresse (AAAA nicht zuerst).
- IPv6 (eigene Stufe): Kopf + Erweiterungsköpfe überspringen (Hop-by-
  Hop, Routing Typ 0 verwerfen, Fragment – Zusammensetzen wie IPv4),
  ICMPv6 (Echo, Fehler, Packet Too Big -> Pfad-MTU je Ziel), Neighbor
  Discovery (NS/NA/RS/RA, DAD), SLAAC mit EUI-64 bzw. stabiler Kennung
  (RFC 7217), link-lokale Adresse immer, MLDv2 nur senden (Melden der
  Solicited-Node-Gruppen), RDNSS aus RA (RFC 8106), DHCPv6 zustandslos
  für DNS. Mindest-MTU 1280, zerlegt wird nur beim Absender.
- Prüfsummen über eine kleine Assembler-Routine (16-Bit-Einerkomplement
  mit ADC, 32-Bit-Register erlaubt – Ring 0, 386-Regeln).
- Zahlen: Sequenznummern 32 Bit nur addieren/vergleichen, keine
  32-Bit-Mul/Div (RTT in 10-ms-Takten, Schieben).
- DHCP-Client im Modul (DISCOVER/OFFER/REQUEST/ACK, Lease erneuern bei
  T1), Vorgabe beim Laden; feste Werte über Schalter:
  `DEVICE=TCPIP.SYS /IP:192.168.1.20/24 /GW:192.168.1.1 /DNS:192.168.1.1`,
  `/HOST:name`. Ergebnis zusätzlich in der Systemumgebung (HOSTNAME,
  DOMAIN), wie LONGNAMES=.
- Laden/Entladen über DEVLOAD (DRV_DEINIT: alle Sockets zurücksetzen,
  abgelehnt solange Programme Sockets offen haben).

## Programme (FAPI, gebunden nicht nötig)

Stufe 1: `PING` (wie Windows: -n -t -l -w, -4/-6, Name oder Adresse),
`IPCONFIG` (/ALL, /RELEASE, /RENEW; zeigt beide Familien). Stufe 2: `NETSTAT`, `NSLOOKUP`,
`TFTP`, `FTP`, `TELNET`. Stufe 3: `WGET`/`CURL` (HTTP/1.1, FTP; WGET,
FTP und TELNET erledigt 19.11.2026), danach
TLS als eigene Stufe. Zuletzt Kerberos/LDAP/SMB (siehe CLAUDE.md).

## Reihenfolge

1. DevHlp DH_NETREG/NETRX/NETRXDONE, `kernel/net.c` (KTEXT2 oder
   KTEXT4), Empfangsring, Weiterleitung zum Modul.
2. `RTL8139.SYS` (PCI 10ECh:8139h, auch der C+ im klassischen Betrieb):
   Reset, MAC aus IDR0–5, Empfangsring 8 KB + 16 + 1.500 (WRAP), vier
   Sendepuffer, IRQ (ROK/TOK/RER/TER/RXOVW), Abfragebetrieb `/NOIRQ`.
3. `TCPIP.SYS` mit ARP, IPv4, ICMP, UDP, DHCP; `PING`, `IPCONFIG`.
   Test in QEMU (`-netdev user -device rtl8139`: DHCP 10.0.2.15,
   Gateway 10.0.2.2, PING auf das Gateway), danach 86Box P3B-F (RTL8139C+
   über pcap am LAN des Nutzers) und Proxmox.
4. TCP, Sockets komplett, DNS. Test gegen einen Server auf dem Rechner
   (QEMU `guestfwd`/10.0.2.2), Durchsatz messen.
5. IPv6: ND, SLAAC, ICMPv6, RDNSS/DHCPv6 – TCP/UDP und Sockets
   bleiben, wie sie sind. (Erledigt 18.11.2026 ohne DHCPv6; DHCPv6,
   MLD, Fragmente, Pfad-MTU 11.12.2026.) Test in QEMU (`ipv6=on`, fec0::/64) und am
   LAN des Nutzers.
6. Weitere Karten: PCnet (VMware, VirtualBox), e1000, NE2000 ISA/
   ne2k_pci (86Box SCAT/486). Erledigt: NE2000 (18.11.2026), PCNET.SYS
   und E1000.SYS (19.11.2026; E1000 nur in QEMU geprüft, 86Box hat keine).
   WD8003.SYS und 3C503.SYS (09.12.2026), siehe unten.

## Weitere Netzkarten (Wunsch des Nutzers, 09.12.2026)

Statt PPP/Modem mehr Karten. Reihenfolge (abgestimmt): erst verbreitete
ISA-Karten, die auch der 286 nutzen kann, dann PCI. Was es schon gab:
NE2000.SYS (NE1000/NE2000, RTL8019AS über ISA-PnP, RTL8029 und weitere
ne2k_pci), RTL8139.SYS, PCNET.SYS (nur PCI), E1000.SYS, VIONET.SYS.
Seit 6.9 (29.12.2026) stehen die Karten selbst in `drivers/chip/`, gemeinsam
mit der 7.x, und der Rahmen in `drivers/nethull.h` und `nethullp.h`
(`docs/TREIBERKERN.md`); Schalter und Meldungen sind geblieben.

1. **WD8003/WD8013 (SMC Elite) und 3C503** – erledigt (unten).
2. **3Com 3C509B (EtherLink III)** – erledigt (unten).
3. **PCnet-ISA/ISA+ (Am79C960/961)** – erledigt als PCNETISA.SYS (unten).
4. **Intel PRO/100 (i8255x, EtherExpress Pro/100)** – erledigt als
   E100.SYS (unten).
5. **DEC Tulip 21140/21143** – erledigt als TULIP.SYS (unten).
6. **VIA Rhine** – erledigt als RHINE.SYS (unten).
7. **SMC EPIC/100** – erledigt als EPIC.SYS (unten).
8. **National DP83815** – erledigt als DP83815.SYS (unten).

Die 3C905 (PCI) emuliert weder 86Box (nur die EISA-Verwandten 3C592/
3C597) noch QEMU – ohne Prüfstufe zurückgestellt.

### WD8003.SYS und 3C503.SYS (09.12.2026)

Eine Quelle `drivers/wd8003.c` für beide (3C503 mit `-DEL2`, build.sh
Abschnitt „Netzwerk“, `$CFLAGS` wie NE2000.SYS, nur 286-Befehle), je
etwa 5 KB. Beide haben einen DP8390 wie die NE2000, blenden aber ihren
Puffer (8 KB, WD8013 im 16-Bit-Steckplatz 16 KB) in den oberen Speicher
ein; der Treiber greift über `DH_PHYSMAP` darauf zu (2–4 der 16 Seiten
für alle Treiber). Seiten: sechs Sendepuffer, der Rest Empfangsring;
gelesen und geschrieben wird direkt im Fenster (`fmove`), keine Remote-
DMA. Der WD8013 schaltet `MEM16` (LAAR) nur während des Kopierens ein,
damit 8-Bit-Karten im selben 128-KB-Block nicht stören (wie Linux).

- WD: Suche 280h, 300h, 240h, 260h, 2A0h, 2C0h, 340h, 380h, 200h, 220h
  – nur lesen: Summe der Bytes 8–Fh = FFh, Typbyte (0Eh) und Adresse
  plausibel, dahinter ein DP8390. Typ 2xh (Schnittstellenchip, z. B.
  WD8003EB) meldet die Speicheradresse im MSR (A13–A18, A19 fest 1);
  sonst `/M:D000` (Vorgabe D000h, vorher muss der Bereich FFh lesen).
  Danach Reset, Adresse ins MSR, MENB, Mustertest im Sendepuffer, IEN
  im IRR (nicht beim alten WD8003E). IRQ wie NE2000.SYS (Remote-DMA mit
  0 Byte löst RDC aus, IRR der PICs) oder `/I:`.
- 3C503: Suche 300h, 310h, 330h, 350h, 250h, 280h, 2A0h, 2E0h – BCFR
  (Basis + 403h) muss genau den Port melden, PCFR (404h) ein Fenster
  (DC00h, D800h, CC00h, C800h; 0 = Speicher per Steckbrücke aus – dann
  lehnt der Treiber ab, PIO über das Gate-Array fehlt noch), Adresse
  aus dem PROM (CTRL EALO) mit Kennung von 3Com (02:60:8C, 00:20:AF,
  00:00:62). IRQ wählt der 3C503 in Software (IDCFR): der Treiber
  probiert 3, 4, 5, 2/9 und nimmt die Leitung, die sich meldet. `/AUI`
  schaltet auf den äußeren Transceiver (sonst BNC).
- Schalter beider: `/P:` `/I:` `/NOIRQ` `/PROMISC`, WD `/M:` `/8`.
  `DEVLOAD /U` hält die Karte an.
- SETUP: beide auf Diskette 4 (`HDSYS4`), erkannt über
  `HW.LST` (aus `tools/treiber.def`, siehe `docs/FUNKTIONEN.md`).

Geprüft in 86Box (386DX/40, 4 MB, `asus386`, AHA-154xC, SLiRP): WD8013EBT
280h/IRQ 3/D000h 16 KB 16 Bit, 3C503 300h/IRQ 5/CC00h und WD8003EB
300h/IRQ 3/D800h 8 KB (Adresse aus dem MSR) – jeweils DHCP, PING auf
10.0.2.2, WGET 400 KB vom Rechner (HTTP über 10.0.2.2) mit gleicher
SHA-256, keine Empfangs-/Sendefehler. SETUP von den vier Disketten mit
WD8003EB: NE2000.SYS findet nichts (stört die WD-Karte nicht), nach
Diskette 4 „Netzkarte erkannt: WD8003.SYS“, CONFIG.NEW mit
`DEVICE=WD8003.SYS` und `DEVICE=TCPIP.SYS`, `fsck.fat` sauber, danach
Start von Platte mit Netz. Nicht geprüft: echte Karten, 5.x (dort fehlt
`DH_PHYSMAP`), 3C503 ohne gemeinsamen Speicher.

### 3C509.SYS (09.12.2026)

Seit 6.9 (29.12.2026) auch für die PC Card **3C589**: `PCMCIA.SYS` blendet
sie an 300h, 320h, 340h oder 360h ein, der Treiber sieht dort zuerst nur
lesend nach (`el3_pcfind` in `chip/el3.h`), sonst sucht er wie bisher am
ID-Port. Die Karte steht intern fest auf IRQ 3, die Leitung verteilt der
Sockel; den IRQ zeigt ein angeforderter Interrupt. Vorgabe 10BASE-T,
`/BNC` für Koax. Nach dem APM-Schlaf schaltet der Treiber die PC Card
wieder ein, ISA-Karten stehen weiter unter „Ohne Wiederaufnahme“.
Geprüft in 86Box, `docs/TREIBER.md` „PCMCIA“.

`drivers/el3.c` für die 3Com EtherLink III ISA (3C509, 3C509B), build.sh
Abschnitt „Netzwerk“, `$CFLAGS` wie NE2000.SYS (nur 286-Befehle, reine
Port-E/A, kein `DH_PHYSMAP`), knapp 4 KB. Die Karte hat keinen Puffer im
Speicher, sondern je einen FIFO für Senden und Empfangen hinter 16 Ports
(Fenster 0–7, Befehle an Basis + 0Eh als Nummer << 11 | Argument).

- Suche nur über die ID-Sequenz der 3Com-Karten: ID-Port 110h, 120h …
  1F0h – nur ein Port, der FFh liest und frei ist (`claim`); zwei
  Nullen, dann 255 Byte aus dem LFSR (FFh, links schieben, bei Übertrag
  XOR CFh). Danach liest der Treiber das EEPROM über den ID-Port
  (Befehl 80h + Wort, 16 Bit einzeln): Wort 7 muss 6D50h (3Com) sein,
  Wörter 0–2 MAC, 8 Basis und Anschluss, 9 IRQ. Belegte Karten
  (Markierung) bleiben stumm; die gefundene bekommt Markierung 1 und
  wird an ihrer Basis aus dem EEPROM eingeschaltet (`E0h | Basis`), wenn
  die 16 Ports frei sind oder schon die Karte zeigen (Hersteller 6D50h
  in Fenster 0). Ein 3C509B im PnP-Betrieb, den der Kernel schon
  eingeschaltet hat (`kernel/pnp.c`, z. B. 210h), zieht damit an die
  Basis aus dem EEPROM um; der IRQ bleibt der aus dem Ressourcenregister
  (bei PnP der vom Kernel vergebene).
- IRQ: Karte löst über „Request Interrupt“ einen aus, der Treiber liest
  das IRR der PICs (wie NE2000.SYS); `/I:n` schreibt ihn ins
  Ressourcenregister. Anschluss aus dem EEPROM: 10BASE-T (Link-Beat und
  Jabber an), AUI, BNC (Koax-Wandler an).
- Senden: Länge + Füllwort vor die Daten, auf 60 Byte und Doppelwort
  aufgefüllt; reicht der Platz im Sende-FIFO nicht, meldet der Treiber
  `NS_FULL`. Empfang im IRQ: RX-Status bis Bit 15, Fehler zählen, sonst
  `DH_NETRX`, Daten mit `insw`, „RX Discard“. Sendefehler (Status 30h/
  38h) setzen den Sender zurück. Filter: eigene Adresse und Broadcast,
  Multicast als „alle“, `/PROMISC`.
- Schalter `/P:` `/I:` `/NOIRQ` `/PROMISC`; `DEVLOAD /U` hält die Karte
  an und setzt sie zurück (Markierung 0, aus).
- SETUP: auf Diskette 4 (`HDSYS4`), `HW.LST` wie WD8003/3C503.

Geprüft in 86Box (386DX/40, 4 MB, `asus386`, AHA-154xC, SLiRP, 3C509B
mit EEPROM ab Werk): mit ISA-PnP (Kernel gibt 210h/IRQ 5, Treiber nimmt
300h/IRQ 5) und mit `PNP=OFF` (300h) je DHCP, PING auf 10.0.2.2 und WGET
400 KB vom Rechner mit gleicher SHA-256 (195 bzw. 176 KB/s). NE2000.SYS
davor findet die Karte nicht (wie SETUP sie probiert). Nicht geprüft:
echte Karten, 3C509 ohne B, AUI/BNC, 5.x (der Treiber braucht dort
nichts Neues).

Dabei gefunden (Kernel): Mit dem 3C509B im PnP-Betrieb endete jeder
Kaltstart in einer Kernel-Panik (#GP bei KCODEI, 0268:015D). Ursache in
`kernel/pnp.c`: der `switch` über die Ressourcen-Einträge wurde eine
Sprungtabelle im Startcode (ITEXT); Watcom setzt deren Offsets relativ
zu ITEXT, die Gruppe CGROUPI beginnt aber seit 6.3 mit PTEXT (PROCFS,
1850h Byte) – der Sprung beim ersten „logischen Gerät“ ging daneben.
Das trifft jede ISA-PnP-Karte (6.3 bis 6.5; vorher lag ITEXT vorn).
Jetzt eine if-Kette; build.sh bricht ab, wenn ein Kernelmodul eine
Sprungtabelle in ITEXT hat (`wdis`). Mit PNP=OFF lief es auch vorher.

### PCNETISA.SYS (09.12.2026)

Aus derselben Quelle wie PCNET.SYS (`drivers/pcnet.c` mit `-DISA`, build.sh
Abschnitt „Netzwerk“, `$CFLAGS`), etwa 5 KB, eigene Datei, damit
PCNET.SYS auf der vollen Diskette 1 nicht wächst (PCNET.SYS bleibt bei
3,5 KB). Chips: Am79C960 PCnet-ISA, Am79C961 PCnet-ISA+, Am79C961A
PCnet-ISA II (CSR88/89: 0003h, 2260h, 2261h) und Am79C965 PCnet-32 (VLB,
2430h).

- Suche nur lesend: 300h, 320h, 340h, 360h (Steckbrücken des Am79C960),
  danach 200h–3E0h in 20h-Schritten (ISA+/II bekommen ihre Basis über
  ISA-PnP vom Kernel). Treffer: Kennung „WW“ im Adress-PROM (Bytes 14/15),
  MAC weder 0 noch FFh; erst dann Reset (Lesen von +14h) und CSR0 = STOP.
- Software-Stil 0 (LANCE): die ISA-Chips kennen kein BCR20 – 8-Byte-
  Deskriptoren mit 24-Bit-Adressen, Initialisierungsblock mit 24 Byte.
  Die Statusbits liegen an denselben Stellen wie in Stil 2, der Treiber
  greift über `rx_stat`/`tx_stat`/`rx_give` zu. PCnet-32 nimmt Stil 2
  wie PCI. Puffer aus `DH_DMABUF` (unter 16 MB, Busmaster über ISA).
- DMA-Kanal im Kaskadenbetrieb (8237: Modus C0h, Kanal frei). ISA+/II
  melden IRQ und DMA in ISACSR8 (vom Kernel vergeben); beim Am79C960
  probiert der Treiber 5, 3, 6, 7 – nur auf dem richtigen Kanal läuft die
  Initialisierung durch (IDON). IRQ: Initialisierung mit IENA, IDON zieht
  die Leitung, das IRR der PICs zeigt sie (wie NE2000.SYS). Schalter
  `/P:` `/I:` `/D:` `/NOIRQ` `/PROMISC`; `DEVLOAD /U` hält die Karte an
  und sperrt den Kanal wieder.
- SETUP: Diskette 4 (`HDSYS4`), `HW.LST`.

Geprüft in 86Box (386DX/40, 4 MB, `asus386`, AHA-154xC, SLiRP):
Am79C960 300h/IRQ 3/DMA 5 und 340h/IRQ 10 (DMA 6 eingestellt) – DHCP,
PING 10.0.2.2, WGET 400 KB mit gleicher SHA-256 (182 KB/s); Am79C961 über
ISA-PnP 220h/IRQ 5/DMA 3 ebenso. 86Box prüft den DMA-Kanal eines ISA-
Busmasters nicht – dort läuft schon der erste probierte Kanal (5), der
Treiber meldet dann 5 statt 6; auf echter Hardware entscheidet IDON.
PCNET.SYS (PCI, umgebaut auf die gemeinsamen Teile) in QEMU `pcnet`
geprüft (DHCP, PING, WGET mit gleicher SHA-256), danach auch in 86Box
(P3B-F, Pentium II 233, 8 MB, AHA-154xC, PCnet-PCI II Am79C970A, SLiRP):
PCI 00:09, D000h, IRQ 10; DEVLOAD TCPIP.SYS, DHCP, PING 10.0.2.2, WGET
400 KB mit gleicher SHA-256 (930 KB/s). Nicht geprüft: echte Karten, PCnet-ISA II, PCnet-32 (VLB-Board).

Dabei gefunden (Kernel, eigener Commit): ISA-PnP prüfte freie Ports durch
Lesen und las dabei auch den eigenen Lese-Port (20Bh im Bereich 200h–
217h) – das holte ein Byte der Ressourcendaten weg, die PCnet-ISA+ bekam
weder IRQ noch DMA. Ein Bereich mit dem Lese-Port gilt jetzt als belegt
(`docs/TREIBER.md`).

### E100.SYS (09.12.2026)

Intel PRO/100 (8255x): 82557, 82558, 82559, 82559ER, 82550/82551 und die
82562-Netzteile der ICH-Chipsätze (PCI 8086h:1229h, 1209h, 1029h/1030h,
103xh, 105xh, 106xh, 109xh, 2449h, 2459h, 245Dh, 27DCh); erste gefundene
Karte. Eigene Quelle `drivers/e100.c`, 386-Code wie die übrigen PCI-
Treiber, auf Setup-Diskette 4 (`HDSYS4`, `HW.LST`).

- Register über den I/O-Bereich (BAR 1, 32 Byte). Basis von CU und RU
  ist 0, alle Verweise sind physische Adressen.
- Einfacher Betrieb („simplified“): RFD und Sendeblöcke tragen die Daten
  selbst hinter dem 16-Byte-Kopf. 16 RFD und 8 Befehlsblöcke zu je
  1.536 Byte in einem DH_DMABUF-Puffer (36 KB).
- Beide Ringe mit wanderndem EL-Bit (statt S-Bit + CU Resume: ein
  Resume, während die CU schon weiter ist, führte einen alten Block noch
  einmal aus). Geht die CU in den Leerlauf, bevor sie das gelöschte EL
  sieht, startet der Treiber sie beim CNA-Interrupt am ältesten offenen
  Block neu; die RU ebenso bei RNR.
- Configure (22 Byte, Werte aus dem Handbuch, alle Mehrfachen,
  `NF_ALLMULTI`) und IA Setup laufen über denselben Befehlsring, ebenso
  Promiscuous zur Laufzeit.
- MAC aus dem seriellen EEPROM (Wort 0–2; Adressbreite 6 oder 8 Bit wird
  am Dummy-Null-Bit erkannt), PHY-Adresse aus Wort 6, Verbindung und
  Tempo über das MDI (BMSR, ausgehandelte Fähigkeiten).
- Schalter `/NOIRQ`, `/PROMISC`; `DEVLOAD /U` hält CU/RU per
  selektivem Reset an.
- Nachschlagewerk: Intel „8255x 10/100 Mbps Ethernet Controller Family
  Open Source Software Developer Manual“; Nachbildungen in 86Box/QEMU
  nur gelesen.

Geprüft: QEMU `i82557b` (DHCP, PING 10.0.2.2, WGET 400 KB mit gleicher
SHA-256, 6,6 MB/s); 86Box (P3B-F, Pentium II 233, 8 MB, AHA-154xC,
SLiRP) mit Intel PRO/100 (82557B) und PRO/100+ als 82559ER – je DHCP,
PING, WGET 400 KB mit gleicher SHA-256 (3,1 bzw. 3,3 MB/s). Nicht
geprüft: echte Karten, ICH-Netzteile (82562).

### TULIP.SYS (09.12.2026)

DEC „Tulip“ 21040, 21041, 21140 und 21142/21143 (PCI 1011h:0002h,
0014h, 0009h, 0019h) – DE-435/450/500, die „ältere Netzwerkkarte“ von
Hyper-V und Virtual PC (21140), QEMU `tulip` (21143). Erste gefundene
Karte, `drivers/tulip.c`, Diskette 4 (`HDSYS4`, `HW.LST`).

- CSR über den I/O-Bereich (BAR 0, Abstand 8 Byte). Ringe mit
  16-Byte-Deskriptoren (RER/TER am Ende), 16 Empfangs- und 8 Sendepuffer
  zu 1.536 Byte in einem DH_DMABUF-Puffer (37 KB).
- Adressfilter über einen Setup-Rahmen (192 Byte, 16 Einträge: eigene
  Adresse, Rundruf, Rest wie die eigene) über den Sendering; dazu
  CSR6.PM (alle Mehrfachen, `NF_ALLMULTI`), Promiscuous über CSR6.PR.
- MAC: 21041/21140/2114x aus dem seriellen SROM über CSR9 (ab
  Formatversion 1 Byte 20, sonst Byte 0; Adressbreite am Dummy-Null-Bit
  erkannt), 21040 aus dem Adress-ROM hinter CSR9.
- 21140/2114x: CSR6 mit PS und HBD (Port MII/SYM, 100 Mbit). Die
  Medienliste im SROM (GP-Port CSR12, SIA-Register des 21143) wertet der
  Treiber nicht aus, die Verbindung fragt er nicht ab – echte Karten mit
  SYM-Port oder 10BASE-2/AUI brauchen das noch.
- Schalter `/NOIRQ`, `/PROMISC`; `DEVLOAD /U` hält Senden/Empfang an.
- Nachschlagewerk: DEC/Intel „21140A/21143 Hardware Reference Manual“;
  Nachbildungen in 86Box/QEMU nur gelesen.

Geprüft: QEMU `tulip` (21143) – DHCP, PING 10.0.2.2, WGET 400 KB mit
gleicher SHA-256 (1,5 MB/s); 86Box (P3B-F, Pentium II 233, 8 MB,
AHA-154xC, SLiRP) mit 21140 und 21143 – je DHCP, PING, WGET 400 KB mit
gleicher SHA-256 (1,3 MB/s). Nicht geprüft: echte Karten, 21040/21041.

### RHINE.SYS (09.12.2026)

VIA Rhine: VT86C100A (Rhine I), VT6102 (Rhine II, auch in den
Südbrücken VT8233/8235/8237), VT6105/VT6105M (Rhine III) – PCI
1106h:3043h, 3065h, 3106h, 3053h. Erste gefundene Karte,
`drivers/rhine.c`, Diskette 4 (`HDSYS4`, `HW.LST`).

- Register über den I/O-Bereich (BAR 0). Deskriptoren zu 16 Byte mit
  Verweis auf den nächsten (Kette als Ring), 16 Empfangs- und 8
  Sendepuffer zu 1.536 Byte in einem DH_DMABUF-Puffer; Senden mit
  STP/EDP/IC in einem Deskriptor, Puffer vierbyte-ausgerichtet (Rhine I
  verlangt das).
- MAC: nach dem Software-Reset lädt der Chip sie aus dem EEPROM nach PAR
  (EECSR.AUTOLD). Hash-Filter ganz offen (`NF_ALLMULTI`), RCR.PROM für
  Promiscuous. Verbindung und Tempo aus MIISR.
- Nach Empfangs- oder Sendefehlern schaltet der Treiber Empfang (RDMD)
  bzw. Sender (TXON, TDMD) wieder an.
- Schalter `/NOIRQ`, `/PROMISC`; `DEVLOAD /U` hält die Karte an (STOP).
- Nachschlagewerk: VIA-Datenblatt VT6102; Nachbildung in 86Box nur
  gelesen. QEMU kennt die Karte nicht.

Geprüft in 86Box (P3B-F, Pentium II 233, 8 MB, AHA-154xC, SLiRP) mit
VT6102 und VT86C100A – je DHCP, PING 10.0.2.2, WGET 400 KB mit gleicher
SHA-256. Nicht geprüft: echte Karten, Rhine III.

### EPIC.SYS (09.12.2026)

SMC EtherPower II: 83C170 „EPIC/100“ und 83C175 „EPIC/C“ (PCI
10B8h:0005h, 0006h). `drivers/epic.c`, Diskette 4 (`HDSYS4`,
`HW.LST`).

- Register über den I/O-Bereich (BAR 0, 32 Bit). Deskriptoren zu 16 Byte
  (Status mit OWN in Bit 15 und Länge oben, Puffer, Pufferlänge,
  nächster) als Ring, 16 Empfangs- und 8 Sendepuffer zu 1.536 Byte.
  Senden: Länge im Status, Steuerwort 14h (letztes Stück, Interrupt) in
  der Pufferlänge, danach COMMAND.TXQUEUED; Empfang wieder an mit
  STARTRX/RXQUEUED.
- MAC aus LAN0–2 (der Chip lädt sie beim Start aus dem EEPROM), alle
  Mehrfachen (RXCON 0Ch, `NF_ALLMULTI`), Promiscuous RXCON 20h.
  TEST1 = 8 schaltet die MII-Schnittstelle frei; erstes antwortendes PHY,
  Verbindung aus BMSR und den ausgehandelten Fähigkeiten.
- Schalter `/NOIRQ`, `/PROMISC`; `DEVLOAD /U` hält Empfang und DMA an.
- Nachschlagewerk: SMC-Datenblatt 83C170; Nachbildung in 86Box nur
  gelesen. QEMU kennt die Karte nicht.

Geprüft in 86Box (P3B-F, Pentium II 233, 8 MB, AHA-154xC, SLiRP):
DHCP, PING 10.0.2.2, WGET 400 KB mit gleicher SHA-256. Nicht geprüft:
echte Karten, 83C175.

### Wenn eine Karte nicht mehr sendet (6.9, 28.12.2026)

Abgleich mit der Fehlerbehandlung der Linux-Treiber (6.12, nur gelesen).
Vorher blieb eine Karte, deren Sender einmal stand, bis zum Neustart des
Rechners tot.

- `tx_stuck()` in `drivers/netlib.h` (vor dem Einbinden `NET_WATCH`
  definieren): Sind die Sendepuffer 3 Sekunden lang voll, obwohl gesendet
  werden soll, richtet der Treiber die Karte neu ein. Der 1., 2., 4. …
  Neustart steht im DMESG. Was in den Puffern lag, geht verloren; TCP holt
  es nach. Gilt für RTL8139, E100, NE2000, PCNET/PCNETISA, E1000, TULIP,
  EPIC, RHINE, DP83815, WD8003/3C503 und 3C509, nicht für VIONET. Der Neustart wartet auf den Takt, daher
  nur bei einem Senden mit offenen Interrupts, sonst beim nächsten.
- RTL8139: Nach einem abgebrochenen Rahmen (16 Kollisionen) steht der
  Sender, bis CLRABT in TCR gesetzt wird. Das fehlte.
- Kommt der PCI-Bus beim Senden nicht nach (Unterlauf), beginnen DP83815
  und RHINE künftig später; EPIC holt dann erst den ganzen Rahmen. TULIP
  arbeitet ohnehin so.
- DP83815 (bis DP83816 A4): Bei 100 Mbit an kurzem Kabel kann sich der
  Entzerrer falsch einstellen, erkennbar an vielen Prüfsummenfehlern. Der
  Treiber sieht jede Sekunde nach und setzt dann den Wert, den National
  dafür nennt. Hat sich das PHY von selbst zurückgesetzt, richtet er die
  Karte neu ein. Antwortet das PHY auf die Einstellung nicht, bleibt alles
  wie vorher.
- 82557 (Revision bis 3): alle zwei Sekunden ein leerer Multicast-Befehl,
  der Empfänger kann sich sonst festfahren.
- RHINE: Reset wird ab VT6102 erzwungen, wenn er hängt; der VT86C100A
  bekommt danach zwei Takte Ruhe vor dem Lesen des EEPROM.

Geprüft in QEMU mit einem Testbau, der die Karte bei jedem 40. Senden neu
einrichtet (RTL8139, i82557B, Tulip, NE2000-PCI, PCnet, E1000): WGET von
3 MB, Datei jedes Mal gleich. In
86Box (P3B-F) ebenso DP83815, EPIC und VT6102 mit je zwei Neustarts.
Nur nach Datenblatt bzw. Linux und nicht geprüft: Unterlauf, Entzerrer und
Neustart nach einem echten Hänger, WD8003, 3C503 und 3C509.

### DP83815.SYS (09.12.2026)

National Semiconductor DP83815/DP83816 „MacPhyter“ (PCI 100Bh:0020h) –
Netgear FA311/FA312 und viele Boards. `drivers/dp83815.c`, Diskette 4
(`HDSYS4`, `HW.LST`).

- Register über den I/O-Bereich (BAR 0, 32 Bit). Deskriptoren (Verweis,
  CMDSTS, Puffer; je 16 Byte Platz) als Ring, 16 Empfangs- und 8
  Sendepuffer zu 1.536 Byte. OWN ist beim Empfang umgekehrt (1 = gefüllt);
  läuft der Empfang leer, geht er in den Leerlauf – nach dem Zurückgeben
  der Puffer schaltet der Treiber ihn mit CR.RXE wieder an.
- ISR löscht sich beim Lesen. MAC aus dem Adressfilter (RFCR/RFDR 0, 2,
  4; der Chip lädt sie aus dem EEPROM), RFCR mit RFEN/AAB/AAM/APM (alle
  Mehrfachen, `NF_ALLMULTI`), AAU für Promiscuous. Verbindung, Tempo und
  Duplex aus CFG. PCI-Energiezustand D0 und CLKRUN (PME) beim Start.
- PHY nach Datenblatt eingestellt und, seit 6.9, bei 100 Mbit an kurzem
  Kabel nachgebessert (siehe „Wenn eine Karte nicht mehr sendet“).
- Schalter `/NOIRQ`, `/PROMISC`; `DEVLOAD /U` schaltet Senden/Empfang ab.
- Nachschlagewerk: National-Datenblatt DP83815; Nachbildung in 86Box nur
  gelesen. QEMU kennt die Karte nicht.

Geprüft in 86Box (P3B-F, Pentium II 233, 8 MB, AHA-154xC, SLiRP):
DHCP, PING 10.0.2.2, WGET 400 KB mit gleicher SHA-256. Nicht geprüft:
echte Karten, DP83816.

### Intel 82574L, „e1000e“ (E1000.SYS, 6.7, 24.12.2026)

Wunsch des Nutzers, auch wenn AT-DOS sonst kein PCI Express kennt: im
Konfigurationsraum ist die Karte ein gewöhnliches PCI-Gerät, der Weg über
das PCI-BIOS genügt. Kennungen 8086:10D3 (82574L) und 10F6 (82574LA) im
vorhandenen `drivers/e1000.c`; Ringe, Deskriptoren und Register sind
dieselben wie beim 8254x. Anders (Zweige über `pcie`):

- Vor dem Reset (`pcie_stop`): ASPM L0s/L1 auf der Karte aus (Errata),
  Senden/Empfang aus, CTRL.GIO Master Disable und auf STATUS Bit 19
  warten.
- Nach dem Reset (`pcie_init`): EECD.AUTO_RD abwarten, dann 30–40 ms für
  die PHY-Einstellung; Errata-Bits in TXDCTL, TARC0, CTRL, CTRL_EXT, GCR
  und GCR2; CTRL_EXT.DRV_LOAD meldet der Firmware den Treiber (`DEVLOAD
  /U` nimmt es zurück).
- EERD: Adresse ab Bit 2, fertig in Bit 1 (8254x: 8 und 4). TIPG 8/8/6.
- INTx statt MSI (Bit 10 im PCI-Befehlsregister wird gelöscht), IRQ für
  alle E1000-Karten jetzt teilbar (`IRQ_SHARE`), weil PCIe-Rechner viele
  Geräte auf wenige IRQs legen.

Nachschlagewerk: Intel-Datenblatt 82574L; Errata-Bits in Linux e1000e
und Nachbildung in QEMU nur gelesen.

Geprüft in QEMU 8.2 (ohne KVM): `e1000e` am i440fx mit geteiltem IRQ 11
neben VIOBLK (dazu XCOPY auf die VirtIO-Platte), am q35 direkt und hinter
`pcie-root-port` (Bus 1, Start über AHCI), mit `/NOIRQ`, dazu `e1000` als
Gegenprobe: DHCP, IPv6, PING (32 und 1.400 Byte), 1 MB per WGET und per
FTP hinauf, beides bytegleich, entladen und neu laden, `fsck.fat` sauber.
Nicht geprüft: Proxmox, VMware, echte Karten (86Box hat keine).

## Firewall (abgestimmt 18.11.2026, Regeln je Programm umgesetzt 18.11.2026)

- In TCPIP.SYS: je ein Prüfpunkt am Eingang und Ausgang der IP-Schicht,
  ein Code für IPv4 und IPv6, Regelliste linear (auch auf dem 286 billig).
- Zustandsbehaftet, Vorgabe wie Windows: eingehend gesperrt außer
  Antworten (TCP über die Verbindungstabelle, UDP-Anfragen 30–60 s
  gemerkt), ausgehend frei; ARP, DHCP-Antworten und später ND immer.
  Geschlossene Ports schweigen (kein RST, kein „Port unerreichbar“).
- Entscheidung des Nutzers: **ab Werk an** (`FIREWALL OFF` schaltet ab);
  **PING von außen nur aus dem eigenen Netz** (Präfix der Schnittstelle),
  sonst still.
- Regeln je Programm (der Stapel kennt den Besitzer jedes Sockets):
  „FTPD.EXE darf auf 21 lauschen, nur aus 192.168.1.0/24“ – Lauschen
  allein öffnet nichts.
- `\DOS\SYSTEM\FIREWALL.INI` (CONFIG.SYS ist voll; seit 6.6 hält REGSRV
  sie mit `HKLM\SYSTEM\CurrentControlSet\Services\ATFW\Parameters`,
  Wert `Rules`, gleich – `docs/REGISTRY.md` Stufe 3) und `FIREWALL.EXE`
  (Regeln/Zähler zeigen, zur Laufzeit ändern, an/aus); Abgewiesenes
  gedrosselt in DMESG.
- Härtung: zufällige ISN und Absenderports, keine IP-Optionen/Source-
  Routing, ICMP-Redirects ignorieren, kein Echo auf Rundruf, Grenze für
  halboffene Verbindungen, strenge Längen-/Prüfsummenprüfung.
- Wie iptables (Wunsch des Nutzers, 10.12.2026): `FIREWALL DENY …`
  sperrt, je Richtung gilt die **erste passende Regel** (`DENY` vor
  `ALLOW` nimmt einen Teil heraus, z. B. `DENY NC.EXE TCP 5556 FROM
  10.0.2.0/24`, dann `ALLOW NC.EXE TCP 5556`); PING aus dem eigenen
  Netz geht, solange keine DENY-Regel passt. **Ausgehend**: `ALLOW|DENY
  OUT Programm Protokoll [Port] [TO Netz]` (Zielport, Ziel), geprüft bei
  CONNECT (TCP), jedem Datagramm (SENDTO/SEND) und NET_PING; ohne Regel
  gilt `POLICY OUT ALLOW|DENY` (ab Werk ALLOW, wie Windows). Verkehr des
  Stapels selbst (DHCP, DNS-Auflösung, NDP, Antworten) ist ausgenommen,
  damit `POLICY OUT DENY` das Netz nicht abschneidet. Gesperrtes meldet
  FAPI_ERR_DENIED (NC/PING: „Von der Firewall gesperrt“) und DMESG
  („TCP nach a.b.c.d:p (NC.EXE) gesperrt (ausgehend)“). `FIREWALL SAVE
  [Datei]` schreibt Zustand (OFF, LOG OFF, POLICY OUT DENY) und Regeln in
  FIREWALL.INI (SETUP und SYS lassen eigene Regeln seit 6.10 stehen),
  Kommentare der Datei bleiben vorn; `/LOAD` setzt vorher
  alles auf ab Werk zurück. ABI: `FWR_DENY` 02h, `FWR_OUT` 04h,
  `FW_OPOL` 6, `fapi_fwctl.opol`. In QEMU geprüft (RTL8139, SLiRP mit
  hostfwd): DENY OUT PING.EXE, POLICY OUT DENY sperrt TCP/UDP, ALLOW OUT
  NC.EXE TCP 8000 TO 10.0.2.0/24 kommt durch, DENY vor ALLOW weist
  eingehend ab, nach DELETE der DENY-Regel kommt die Verbindung an;
  SAVE/LOAD ergeben dieselben Regeln. Reine Logik im Stapel (kein
  Treiber-/Hardwareteil), daher ohne 86Box.
  Umgesetzt 18.11.2026: ISN = Zeitanteil (4 µs-Schritte wie RFC 6528)
  + Hash aus geheimem Schlüssel und Adressen/Ports, Absenderports
  zufällig ab 49152, Zufall aus Takt und Ankunftszeiten der Rahmen;
  höchstens 4 halboffene Verbindungen über alle Listener; RST nur bei
  genau passender Folgenummer, sonst ACK (RFC 5961); IP-Kopf mit
  Optionen und Absender 0/127/224+/eigene Adresse verworfen; ICMP kennt
  nur Echo (Redirects fallen weg), kein Echo auf 255.255.255.255.
  Geprüft mit dem Störsender `tools/netfuzz.py` (über 30.000 verstümmelte
  Rahmen, 18.11.2026); dabei behoben: RTL8139 nach Kurzrahmen taub,
  Leck je abgelaufener halboffener Verbindung, SYN-Flut sperrte den Port
  (jetzt zufälliger halboffener geopfert), verlorene Takte unter Last,
  DHCP-ACK ohne Anfrage, DNS-Antworten von Fremden, IPv6-Absender
  ::ffff:a.b.c.d/::1/::a.b.c.d, MSS unter 64.
- Reihenfolge: Prüfpunkte und Vorgabe zusammen mit TCP (Stufe 2), Regeln
  je Programm, INI und Werkzeug direkt danach – bevor ein Programm lauscht.
- Packet-Driver-Boxen laufen später durch denselben Filter.

## Pfad-MTU, Fragmente, MLD, DHCPv6 (6.6, 11.12.2026)

Die Reste aus dem IPv6-Entwurf, dazu dasselbe für IPv4 (TCPIP.SYS
danach 37,6 KB, Speicher C74Dh -> D37Ch):

- **Pfad-MTU** (RFC 1191, RFC 8201; `tcp_pmtu`/`mss_cap` in
  `net/tcp.h`): ICMP 3/4 („zerlegen nötig“, gesendet wird immer mit DF)
  und ICMPv6 Packet Too Big senken die Segmentgröße der Verbindung, die
  das zu große Segment geschickt hat, und senden ab `snd_una` sofort
  kleiner neu. Angenommen wird die Meldung nur, wenn das zitierte
  Segment zu einer offenen Verbindung passt (Adressen, Ports, Folge-
  nummer zwischen `snd_una` und `snd_max`, RFC 5927) – gefälschte
  Meldungen können eine Verbindung nicht kleinrechnen. Untergrenze 576
  bzw. 1280 (MSS 536/1220). Alte Router ohne MTU-Angabe: Stufen 1492,
  1006, 576 nach der Länge des zitierten Pakets. Die Grenze gilt je
  Ziel 10 Minuten (4 Einträge), neue Verbindungen fangen gleich klein
  an. Anlass: DSL mit PPPoE (1492) und IPv6-Tunnel (1480) – ohne
  Pfad-MTU hängen große Übertragungen, sobald der Router kein MSS-
  Clamping macht. UDP sendet weiter höchstens eine MTU (DNS, DHCP,
  Kerberos über UDP sind klein).
- **Fragmente zusammensetzen** (RFC 791, RFC 8200 4.5; `ra_add` in
  `net/tcpip.c`): ein Datagramm zur Zeit, bis 8 KB, in zwei
  benachbarten 4-KB-Blöcken des Pufferpools (nur solange es läuft).
  Reihenfolge egal; überlappende Bruchstücke verwerfen das ganze
  Datagramm (RFC 5722, auch bei IPv4 – sonst lassen sich Filter
  umgehen); nach 10 s ohne Vollständigkeit verworfen, ein anderes
  Datagramm verdrängt ein angefangenes erst nach 2 s. IPv6 „atomare“
  Bruchstücke (Offset 0, kein Rest, RFC 6946) gehen ohne Puffer durch;
  Bruchstücke mit weiteren Erweiterungsköpfen werden verworfen. Selbst
  zerlegt wird nie.
- **MLDv2** (RFC 3810, nur als Teilnehmer; `mld_send`/`mld_query` in
  `net/ip6.h`): Alle eigenen Adressen haben dieselbe Kennung, also eine
  Solicited-Node-Gruppe. Sie wird beim Anmelden der Karte gemeldet
  (vor der DAD mit Absender ::, RFC 3590) und nach 1 s noch einmal,
  auf eine Anfrage (allgemein oder für unsere Gruppe, Hop-Limit 1,
  Absender link-lokal) nach zufälliger Wartezeit bis zur erlaubten
  Antwortzeit (höchstens 1 s). Hop-by-Hop-Kopf mit Router Alert.
  Fragt ein MLDv1-Router (24-Byte-Anfrage), antwortet TCPIP.SYS fortan
  mit MLDv1-Berichten (RFC 2710). Anlass: Switches mit MLD-Snooping
  lassen sonst Neighbor Solicitations an die Gruppe nicht mehr durch –
  der Rechner ist dann über IPv6 nach einigen Minuten nicht mehr
  erreichbar.
- **DHCPv6 zustandslos** (RFC 8415, Information-Request;
  `dh6_send`/`dh6_in`): Setzt der Router im RA das O- oder M-Bit und
  nennt keinen RDNSS, fragt TCPIP.SYS ff02::1:2 (bis 4 Versuche, je
  4 s) nach DNS-Servern (Option 23, erster wird DNS) und Suchliste
  (24, erste Domäne wird das DNS-Suffix, wenn DHCP für IPv4 keins
  nennt). Adressen per DHCPv6 (zustandsbehaftet) weiter nicht – SLAAC
  reicht in Heimnetzen, Windows-Server-Netze ohne SLAAC bleiben offen.

Geprüft in QEMU (Socketnetz) mit einer eigenen Gegenstelle in Python
(Router, ND, DHCP, TCP-Senke mit MTU-Grenze, zerlegte UDP-Antworten,
MLD-Anfragen, DHCPv6-Server): `NC Ziel 7000 < TCPIP.SYS` über IPv4
(Grenze 1000) und IPv6 (Grenze 1280) – je zwei Meldungen, danach alle
37.603 Byte, MD5 gleich; Router ohne MTU-Angabe: Stufen 1500 -> 1492
-> 1006 -> 576, MD5 gleich. Zerlegte UDP-Antwort (3.030 Byte in 3
Stücken) in umgekehrter und richtiger Reihenfolge über beide Familien
vollständig bei NC; mit einem überlappenden Stück nichts. MLD:
Beitritt von :: und von der link-lokalen Adresse, Antwort auf v2-
Anfrage (Satzart 2) nach 0,6 s, auf v1-Anfrage ein v1-Bericht an die
Gruppe. DHCPv6: IPCONFIG zeigt fd00::53 und Suffix `atdos.test`.
`tools/netfuzz.py` kennt fünf neue Störungen (Bruchstücke v4/v6 mit
wilden Längen und Lagen, ICMP 3/4 und Packet Too Big mit Müll innen,
MLD-Anfragen und DHCPv6-Antworten ohne Anfrage): 15 Runden, 6.117
Rahmen, Gast lebt, TCP jede Runde; kurze PING-Aussetzer in 3 Runden –
der alte TCPIP.SYS zeigt mit demselben Lauf 2 (voller Empfangsring,
siehe Testfallen beim Störsender). Treiber und Karten sind nicht
berührt, daher kein 86Box-Lauf (reine Protokolllogik).
Gefunden dabei: DHCP für IPv4 löschte bei jeder Antwort das DNS-
Suffix, auch wenn es aus DHCPv6 kam – jetzt nur, solange DHCPv6 keins
geliefert hat.

### TLS mit Cloudflare (11.12.2026)

Vom Nutzer gemeldet (86Box, echtes Netz): SourceForge hinter
Cloudflare lehnte den Handshake von WGET ab (`docs/GUI-WIN16.md`,
COREFONT). Heute nicht nachzustellen: Über den Tunnel dieser Umgebung
(Relais auf dem Rechner, das nach SNI per CONNECT weiterreicht; im
Gast HOSTS -> 10.0.2.2, echtes Zertifikat, kein Proxy dazwischen)
schließt WGET in QEMU den Handshake mit downloads.sourceforge.net
(ECDHE-ECDSA, Kette YE2 -> Root YE -> ISRG Root X2, Server geprüft),
www.cloudflare.com (1,3 MB), cdnjs.cloudflare.com, one.one.one.one
und discord.com ab. www.npmjs.com antwortet nach dem Handshake mit
HTTP 403 – eine Bot-Regel von Cloudflare für „Wget“ als User-Agent
(curl mit demselben Namen bekommt auch 403), kein TLS-Fehler. Der
ClientHello selbst (2 Verfahren, SNI, x25519/secp256r1, EMS,
renegotiation_info) wird von allen angenommen. Damit sich ein neuer Fehler
einordnen lässt, nennt WGET bei „der Server hat die Verbindung
abgelehnt“ jetzt die Alert-Nummer des Servers (`tls_why`, z. B. 040 =
handshake_failure, 070 = protocol_version, 112 = unrecognized_name);
bleibt der Fehler am Netz des Nutzers, diese Zeile nachreichen lassen.

## Offene Punkte

- Kernelsegmente für Empfangsringe und Modulpuffer: erledigt, `NKSEG`
  steht heute bei 40.
- Speicher: 16-Byte-Adressen kosten je TCP-Block ~24 Byte mehr – bei
  32 Sockets unter 1 KB, dafür kein zweiter Code für IPv6 in TCP/UDP.
- IPv6-Datenschutzadressen (RFC 4941), DHCPv6 mit Adressvergabe,
  Mobile IPv6: später nach Bedarf. Selbst zerlegen (UDP über eine MTU)
  ebenso.

## TLS (6.3, Stufe 1: Verschlüsselung)

Eigener TLS-1.2-Client für FAPI-Programme (Ring 3, 286-Code wie alle
Programme): `apps/crypto.c` und `apps/tls.c`, benutzt von WGET.

- Kryptografie (`crypto.h`): SHA-256, HMAC-SHA256, TLS-PRF, AES-128 (nur
  Verschlüsseln), GCM (GHASH bitweise), X25519 (16 Worte zu 16 Bit,
  2^256 = 38 mod p, Multiplikation nur 16 × 16 -> 32 Bit über `mul16`,
  keine Watcom-Hilfen). Auf dem Rechner mit gcc übersetzbar
  (`CRYPTO_HOST`): `tools/cryptotest.c` + `tools/cryptotest.py` rechnen
  je Lauf 300 Fälle (Zufallslängen bis 2.900 Byte, Zufallsschlüssel)
  gegen Python `hashlib`/`cryptography` nach – alle gleich.
- Ablauf (`tls.c`): ClientHello mit ECDHE_ECDSA/ECDHE_RSA_WITH_AES_128_
  GCM_SHA256, SNI (nicht bei Zahlenadressen), supported_groups X25519 und
  secp256r1 (ohne die Kurve des Zertifikats nimmt OpenSSL sein ECDSA-
  Zertifikat nicht – RFC 8422 5.1; ECDHE nur mit X25519), signature_
  algorithms, Extended Master Secret (RFC 7627), renegotiation_info.
  Handshake-Strom über Datensätze hinweg, Nachrichten bis 2 KB im Puffer,
  größere (Certificate) nur in den Verlauf gerechnet. Datensätze bis 2^14
  + 2048 Byte, AES-GCM mit expliziter Nonce = Folgenummer. Meldungen:
  close_notify = Ende, Warnungen übergangen, HelloRequest mit
  no_renegotiation beantwortet. Alles statisch (~22 KB DGROUP).
- Zufall: FAPI 5Ch `DosRandom` – Pool im Kernel, den jeder Hardware-
  Interrupt außer dem Takt mit dem laufenden PIT-Zähler mischt (start.asm
  `ENTMIX` in irq1 und irq_common; alle anderen Leser von Kanal 0 latchen
  bei gesperrten Interrupts). `tls_random` hasht ihn mit Datum/Zeit und
  dem Zittern einer Zählschleife je Takt, danach Zähler + Pool je Block.
- Stufe 1 prüft den Server NICHT (Zertifikatskette, Signatur des
  ServerKeyExchange, Name, Datum): ohne `TLS_NOVERIFY` liefert tls_open
  TLSE_NOVERIFY, WGET verlangt `--no-check-certificate` (ERRORLEVEL 5).
  Stufe 2: X.509 lesen, RSA (PKCS#1 v1.5, PSS) und ECDSA P-256/P-384,
  SHA-384, CA-Liste, Name (SAN) und Gültigkeit.
- Geprüft in QEMU gegen `openssl s_server -WWW -tls1_2` mit RSA-2048- und
  ECDSA-P-256-Zertifikat: je 1 MB byte-gleich, ohne Schalter ERRORLEVEL 5;
  86Box 386DX/40 mit NE2000 (Entropie im Interruptpfad): beide 1 MB
  byte-gleich.

## TLS Stufe 2: Prüfung des Servers (20.11.2026)

- `apps/pki.c` (Schnittstelle `pki.h`): SHA-384/512 (64-Bit-Worte als
  Paare, Konstanten aus Python nachgerechnet), Großzahlen in 16-Bit-Worten
  mit Montgomery-Multiplikation (CIOS, `mul16`, R² mod m durch Verdoppeln,
  Inverses von m[0] nach Newton) bis 4096 Bit; RSA PKCS#1 v1.5 (DigestInfo
  SHA-256/384/512) und PSS (MGF1, Salz beliebiger Länge); ECDSA P-256 und
  P-384 (Jacobi-Koordinaten mit a = -3, dbl-2001-b/add-2007-bl, Shamir für
  u1·G + u2·Q, Inverse nach Fermat); DER-Leser und X.509 (tbs, Aussteller/
  Subjekt roh für den Vergleich, Gültigkeit, Schlüssel RSA/EC, Signatur-
  verfahren, subjectAltName, basicConstraints, CN). RSA und EC teilen sich
  die Montgomery-Arbeitsbereiche (DGROUP von WGET 60,7 KB).
- `tls.c`: Certificate-Nachricht (bis 40 KB) in einem DosAllocSeg-Segment,
  bis 8 Zertifikate; Signatur des ServerKeyExchange über client_random +
  server_random + Parameter mit dem Schlüssel des ersten Zertifikats
  (0401/0501/0601, 0804/0805/0806, 0403/0503); Name des ersten
  Zertifikats (dNSName, `*.` für genau ein Etikett, IP-Adresse, ohne
  dNSName der CN); Gültigkeit jedes Glieds auf den Tag mit einem Tag
  Spielraum (AT-DOS-Uhr ist Ortszeit); Kette: Aussteller zuerst in der CA-
  Liste suchen (PEM Zeile für Zeile, Base64 in das Segment, Subjekt
  vergleichen, Signatur prüfen – gleichnamige Querzertifikate werden der
  Reihe nach versucht), sonst in der gesendeten Kette (muss CA sein).
  Meldungen mit Einzelheit (`tls_why`): Name, unbekannter Aussteller von
  CN, Gültig bis. Fehler beantwortet der Client mit dem passenden Alert.
- CA-Liste `certs/cacert.pem` -> `\DOS\SYSTEM\CACERT.PEM` (Diskette 5, bis 15.12.2026
  Diskette 1, und Platte; Herkunft und Lizenz in `certs/README.txt`).
- Geprüft: auf dem Rechner `tools/pkitest.*` (469 Fälle: SHA-384/512, RSA
  2048/3072/4096 PKCS#1/PSS mit SHA-256/384/512 echt und verfälscht, ECDSA
  P-256/P-384 mit SHA-256/384 echt und verfälscht, alle selbstsignierten
  Wurzeln der Mozilla-Liste mit dem eigenen Schlüssel, Namensregeln). QEMU
  gegen `openssl s_server` mit einer Test-CA (Wurzel RSA-3072 an die Liste
  angehängt): RSA-Blatt (PSS im ServerKeyExchange) und Kette RSA-Wurzel ->
  P-384-Zwischenzertifikat -> P-256-Blatt (ecdsa-with-SHA384) je 1 MB
  byte-gleich; falscher Name, selbstsigniert und abgelaufen jeweils mit dem
  richtigen Grund abgelehnt (ERRORLEVEL 5), mit --no-check-certificate
  angenommen. 86Box 386DX/40 mit NE2000: beide Ketten angenommen.
- Offen: SHA-1-Signaturen (alte Zwischenzertifikate), Sperrlisten/OCSP,
  ECDHE über P-256 (nur X25519), TLS 1.3.

## SMB Stufe 1: SMBCLI (20.11.2026)

`apps/task_smbcli.c` nach [MS-SMB2], [MS-NLMP] und RFC 4178 (nur gelesen):
NEGOTIATE mit 2.0.2 und 2.1 (CreditCharge ab 2.1), SESSION_SETUP zweimal
(NTLMSSP NEGOTIATE in SPNEGO NegTokenInit, CHALLENGE aus der Antwort
gesucht, AUTHENTICATE in NegTokenResp), NTLMv2: NTOWFv2 = HMAC-MD5(MD4
(UTF-16 Kennwort), UTF-16(GROSS(Benutzer) + Domäne)), Blob mit
MsvAvTimestamp des Servers, Client-Challenge aus `tls_random` (jetzt in
`apps/rnd.c`), NTProofStr, Sitzungsschlüssel = HMAC-MD5(NTOWFv2,
NTProofStr) ohne KEY_EXCH; Signatur HMAC-SHA256 der Nachricht (16 Byte),
wenn der Server sie verlangt (Gast: nie). TREE_CONNECT, CREATE/CLOSE,
QUERY_DIRECTORY (FileDirectoryInformation, Datum über FILETIME -> FAT wie
7ZDEC), READ/WRITE in 16 KB, Löschen über SET_INFO (FileDispositionInformation), Verzeichnis über
FILE_CREATE + FILE_DIRECTORY_FILE; Zwischenantworten STATUS_PENDING
werden übergangen. `crypto.c` hat dafür MD4, MD5 und HMAC-MD5 (auf dem
Rechner gegen Python geprüft, `tools/cryptotest.*`).

Geprüft in QEMU gegen Samba 4.19 (standalone, `server signing =
mandatory`, Freigabe mit Benutzer): dir, get 1 MB byte-gleich (0,4 s),
put byte-gleich, md/cd/put/dir/del/rd, Ordner „Ordner Ä“ (Umlaut,
Leerzeichen), Befehle aus umgeleiteter Eingabe, falsches Kennwort ->
ERRORLEVEL 4. Reine Programmlogik (kein Kernelteil) – kein 86Box-Lauf.

## SMB Stufe 2: NET USE über einen Dienst in Ring 3 (20.11.2026)

Entscheidung des Nutzers („Ring 3“): kein Redirector als Ring-0-IFS,
sondern ein Dateisystem, das ein Programm bedient – wie FUSE bei Linux.
Der Kernel kennt nur den Weg dorthin (`kernel/ufs.c`, KTEXT4, FAPI 5Dh
`FAPI_UFS`); SMB, Anmeldung, Signatur bleiben in SMBCLI im Ring 3 und
laufen so unter 7.0 unverändert.

- Kernel: bis 4 Dienste (`NUFS`), je Dienst ein Laufwerk (`vol[]` mit
  `ufs_driver`, Name „SMB“), ein Blockgerät ohne Blöcke (`DRV_UFS` -3,
  nur damit Laufwerkssperre und Liste passen) und ein Kernelsegment:
  Auftrag (`struct fapi_ufsreq`, 584 Byte) bei 0, Daten (bis 16 KB) bei
  1024. Ein IFS-Aufruf (open/read/readdir/create/write/close/remove/
  mkdir/rmdir/move/space/setinfo/label/namepath/truncate) füllt den
  Auftrag, weckt den Dienst und schläft (`kf_ufs_block`, gibt die
  Kernelsperre ab wie ein Treiberauftrag; Frist 30 s). Der Dienst holt
  mit `UFS_GET` (wartet ohne Kernelsperre, WRITE-Daten gleich in seinen
  Puffer) und antwortet mit `UFS_PUT` (Folgenummer gegen veraltete
  Antworten). `UFS_REG` meldet ein Laufwerk an, `UFS_DEL` lässt den
  Dienst enden (abgelehnt, solange Dateien offen oder ein Task dort
  steht), `UFS_INFO` nennt Dienst und `\\Rechner\Freigabe`. Endet der
  Dienst (auch abgeschossen), gibt `ufs_task_end` Laufwerk, Segment und
  Gerät frei und weckt Wartende mit Fehler.
- `SMBCLI … --serve X:` (losgelöst gestartet): nach TREE_CONNECT
  `UFS_REG`, dann Schleife GET/PUT. Bis 32 offene Dateien (FileId je
  Handle), Öffnen erst lesend+schreibend, bei „Zugriff verweigert“ nur
  lesend; Datum/Attribut beim Schließen und SETINFO über SET_INFO
  FileBasicInformation (FAT -> FILETIME über 16-Bit-Multiplikationen),
  Umbenennen FileRenameInformation, Kürzen FileEndOfFileInformation,
  freier Platz QUERY_INFO FileFsSizeInformation (gekappt auf 2 GB).
  Verzeichnislisten bleiben je Verzeichnis in einem 64-KB-Segment
  zwischengespeichert (verworfen bei jeder Änderung), mit 8.3-Ersatz-
  namen wie Windows 95 (`BASIS~k.EXT`) für Programme ohne LFN-Merker
  und die DOS-Boxen; Pfade des Kernels mit `~` werden darüber in die
  echten Namen zurückübersetzt, der Originalname beim Anlegen kommt aus
  `ifs_orig`. Der Stamm hat kein `.`/`..`. Die Handles 0–2 schließt der
  Dienst (sonst hielte er eine Umleitung von NET belegt).
- `NET.EXE`: `NET USE` listet, `NET USE X: \\Rechner\Freigabe
  [Kennwort|*] [/USER:[Domäne\]Name]` legt das Kennwort in eine Datei in
  %TEMP% (nicht in die Befehlszeile – TASKMAN zeigt sie), startet
  `X:\DOS\COMMAND\SMBCLI.EXE … -P Datei --serve X:` mit EXEC_DETACH und wartet,
  bis das Laufwerk da ist oder SMBCLI „!Meldung“ in die Datei schreibt
  (SMBCLI löscht das Kennwort gleich nach dem Lesen). `NET USE X:
  /DELETE` (/D) trennt.

Geprüft in QEMU gegen Samba 4.19 (signing mandatory): falsches Kennwort
-> Meldung, NET USE + Liste, DIR (Umlaute, Leerzeichen, Unterordner), COPY
1 MB vom Laufwerk byte-gleich, MD, XCOPY C:\DOS\*.EXE hinüber (87
Dateien byte-gleich), COPY auf einen langen Namen, REN, TYPE, CD auf das
Laufwerk, `COMMAND /C DIR` in der DOS-Box (8.3-Namen), Trennen, danach
„Ungültiges Laufwerk“. Ebenso in 86Box (386DX/40, 4 MB, NE2000, SLiRP zum
Samba des Rechners): alle Schritte gleich, Kopien byte-gleich, Datum der
Quelle bleibt erhalten.
Wiederverbinden (20.11.2026): bricht die Verbindung ab (Netz weg, Server
neu gestartet – Sende-/Empfangsfehler oder NT-Status SESSION_EXPIRED,
USER_SESSION_DELETED, NETWORK_NAME_DELETED), baut der Dienst beim
nächsten Auftrag Sitzung und Freigabe neu auf (`sconnect`, aus `main`
herausgelöst; das Kennwort bleibt dafür im Speicher des Dienstes), öffnet
alle offenen Dateien wieder (Pfad und Zugriff je Handle in einem eigenen
Segment, neue FileIds) und wiederholt den Auftrag einmal – WRITE-Daten
werden vorher gerettet, weil der Aufbau den Sendepuffer braucht.
Scheitert das Neuverbinden, bekommt nur dieser Auftrag einen Fehler, der
nächste versucht es wieder. Ein CLOSE ohne Server gibt den Handle trotzdem
frei. Eine Datei, die nach dem Neuverbinden nicht mehr zu öffnen ist, gibt
für jeden weiteren Zugriff einen Fehler. Geprüft in QEMU (Samba auf dem
Rechner ganz beendet, 4 s später neu gestartet): DIR, COPY hin und zurück
(1 MB byte-gleich) danach; NC mit Ausgabe auf das Netzlaufwerk, Samba-
Neustart, dann 2.100 Byte Daten – kommen vollständig in der wieder
geöffneten Datei an. Lehre beim Testen: `pkill -x smbd` beendet nur den
Elternprozess, die Verbindung bedient ein Kind („smbd: client …“).

## Domäne Stufe 1: Kerberos (20.11.2026)

Reihenfolge (Entscheidung des Nutzers): Wiederverbinden, Domäne, Sperren,
SMB 3. Alles in Ring 3 (Programme), damit es unter 7.0 unverändert läuft.

- `apps/krbcrypt.c` (eigene Umsetzung nach den Normen, nur gelesen):
  SHA-1, HMAC-SHA1 (vorbereiteter Schlüsselzustand – PBKDF2 braucht so
  zwei statt vier Blöcke je Runde), PBKDF2-HMAC-SHA1, n-fold, DK,
  Schlüssel aus Kennwort und der Rahmen aes256-cts-hmac-sha1-96 (RFC
  3961/3962: Konfusor, AES-CBC mit Ciphertext Stealing, HMAC-SHA1-96 mit
  Ki/Ke/Kc). `crypto.c` kennt dafür AES-256 und Entschlüsseln (`aes_keyl`,
  `aes_dec`, umgekehrte S-Box einmal aus der S-Box). Auf dem Rechner
  geprüft: `tools/krbtest.c` | `tools/krbtest.py` (Testwerte RFC 3962
  Anhang B, n-fold, 404 Zufallsfälle gegen hashlib/cryptography),
  `tools/cryptotest` danach unverändert.
- `apps/krb5.c` (RFC 4120, RFC 4121): DER schreiben (Kennung + 3 Byte
  Platz für die Länge, beim Schließen kürzeste Form und Inhalt nach
  vorn; Zustand wird für verschachtelte Teile gesichert) und lesen. KDC
  über TCP 88 (4 Byte Länge vorn; UDP lohnt nicht – Tickets mit PAC sind
  größer als ein Datagramm). AS-REQ zuerst ohne Vorauthentisierung: die
  KRB-ERROR-Antwort PREAUTH_REQUIRED liefert Salz und Iterationen
  (PA-ETYPE-INFO2) und die Uhr des KDC (`stime` -> `krb_off`, UTC =
  Ortszeit + krb_off – so stört weder die Zeitzone noch eine falsche Uhr
  von AT-DOS); dann mit PA-ENC-TIMESTAMP. TGS-REQ mit PA-TGS-REQ (AP-REQ
  mit Authenticator, Prüfsumme hmac-sha1-96-aes256 über den Request-Body,
  Verwendung 6/7, Antwort 8). Nur Etype 18 (AES-256). GSS-Hülle RFC 4121
  ohne gegenseitige Anmeldung (Merker Integrität + Vertraulichkeit) –
  kein AP-REP, Sitzungsschlüssel = der des Dienst-Tickets. Arbeitspuffer
  (je 4 KB) stellt der Aufrufer (`krb_bufs`): SMBCLI nimmt seine Sende-/
  Empfangspuffer, sonst passte DGROUP nicht (SMBCLI jetzt 60.618 Byte +
  4 KB Stapel). Ablage `%KRB5CCNAME%`, sonst `%TEMP%\KRB5CC.DAT`: Kopf
  (Uhrversatz, KDC) + bis 4 Einträge (TGT zuerst, dann Diensttickets),
  eintragsweise gelesen/geschrieben.
- `KINIT [Name[@REALM]] [/KDC:Adresse]` (Name/Realm sonst aus %USERNAME%/
  %USERDNSDOMAIN%; KDC sonst der Name der Domäne – im AD hat er die
  Adressen der DCs; Kennwort von der Tastatur ohne Echo, bei umgeleiteter
  Eingabe aus deren erster Zeile), `KLIST`, `KDESTROY` (überschreibt die
  Ablage vor dem Löschen). Meldungen nach KRB-ERROR-Code (Kennwort
  falsch, Benutzer unbekannt, Uhr, gesperrt …).
- `SMBCLI -k`: TGT aus der Ablage, `cifs/rechner` aus der Ablage oder vom
  KDC (und abgelegt), AP-REQ in SPNEGO (Mechanismus krb5), signiert wie
  bisher mit den ersten 16 Byte des Sitzungsschlüssels. `NET USE X:
  \\Rechner\Freigabe` ohne Kennwort und `/USER:` nimmt Kerberos von
  selbst, wenn die Ablage da ist und der Rechner mit Namen angegeben ist
  (wie Windows); sonst NTLMv2 wie bisher.

Test-DC (nur im Scratchpad, nicht im Repository): Samba 4.19 als AD-DC
„ATDOS.TEST“ (`samba-tool domain provision`, Python 3.12 – Ubuntu startet
3.13 –, Samba nur an 127.0.0.1, Container ohne IPv6, winbind
nachinstalliert, Freigabe außerhalb eines 700-Verzeichnisses), DNS-Einträge
der Domäne und von `dc1` auf 10.0.2.2 (aus QEMU über SLiRP), Gast mit
`TCPIP.SYS /DNS:10.0.2.2`. Geprüft in QEMU: KINIT mit falschem Kennwort
(„Kennwort falsch“), unbekanntem Benutzer, richtig (AES-256-Ticket bis 10
Std.), KLIST, KDESTROY; SMBCLI -k dir/get/put signiert, beim zweiten Mal
mit dem abgelegten Dienstticket; NET USE mit Kerberos, DIR, COPY + FC /B
gleich, Trennen; ohne Tickets „Anmeldung abgelehnt“, mit `/USER:` NTLMv2;
Verbindung auf dem Server abgeschossen (`smbd: client`), danach DIR und
COPY über das Wiederverbinden mit Kerberos. Reine Programmlogik – kein
86Box.

## Domäne Stufe 2: DOMJOIN (20.11.2026)

Seit 6.8 auch in der Oberfläche: Systemsteuerung, „Netzwerk“, „Domäne...“
(`docs/GUI-NATIV.md` „Ausbau 6.8“).

`DOMJOIN Name [/OU:DN]`, `DOMJOIN /LEAVE`, `DOMJOIN` (Stand) – Ring 3 wie
Stufe 1, vorher `KINIT` mit einem Konto, das Rechner anlegen darf.

- LDAP (RFC 4511) über TCP 389 zum KDC aus der Ticket-Ablage; BER mit den
  DER-Hilfen aus krb5.c (`der_*`, jetzt öffentlich). rootDSE anonym:
  `defaultNamingContext`, `dnsHostName`.
- Anmeldung SASL GSSAPI (RFC 4752): AP-REQ für `ldap/<dnsHostName>` (aus
  der Ablage oder vom KDC), dann das Angebot der Sicherheitsstufen
  (Wrap-Token, 4 Byte) prüfen und Stufe 4 (Vertraulichkeit) wählen – AD
  setzt `unicodePwd` nur über eine verschlüsselte Verbindung. Danach
  jede LDAP-Nachricht als 4 Byte Länge + Wrap-Token (RFC 4121, versiegelt,
  Verwendung 24 senden/22 empfangen; `krb_wrap`/`krb_unwrap` in krb5.c,
  auch ungesiegelte Token mit Prüfsumme und RRC werden gelesen).
- addRequest `CN=Name,CN=Computers,<Basis>` (oder `/OU:`): objectClass
  computer, sAMAccountName `Name$`, userAccountControl 4096,
  dNSHostName, SPN `HOST/Name` und `HOST/name.domäne`, unicodePwd
  (`"Kennwort"` als UTF-16LE, 28 Zufallszeichen aus `tls_random`). Gibt es
  das Konto schon (68), wird nur das Kennwort ersetzt (modify replace).
  50 = keine Berechtigung, 32 = Konto an anderer Stelle.
- Probe: `krb_kinit("Name$")` mit dem neuen Kennwort. Ablage
  `X:\DOS\SYSTEM\DOMAIN.KEY` (Startlaufwerk, versteckt+System): Realm,
  Domäne, Name, DC, DN, Kennwort, AES-256-Schlüssel (Salz REALM + "host" +
  name.domäne, 4096 Runden) – Grundlage für die Anmeldung beim Start und
  den Wechsel des Maschinenkennworts. `/LEAVE` löscht das Konto per LDAP
  delRequest und überschreibt die Datei vor dem Löschen.

TCPIP.SYS dabei: eine Verbindung im TIME_WAIT ohne Handle gibt ihre zwei
Pufferblöcke sofort ab (`tw_release`) – KINIT + zwei DOMJOIN hintereinander
hielten sonst 2 s lang alle 16 Blöcke („kein Socket frei“).

Test-DC: Samba hatte die SPN `ldap/dc1…` des DC nicht angelegt
(`samba_spnupdate` scheiterte an einem fehlenden Python-Modul); ein echtes
AD hat sie – im Test von Hand mit `samba-tool spn add` nachgetragen.
Geprüft in QEMU: Beitritt (Konto neu und vorhanden), Stand, zweimal
hintereinander erneut beitreten, Benutzer ohne Recht („Keine
Berechtigung“), `/LEAVE` (Konto auf dem DC weg, DOMAIN.KEY weg),
Probe-Anmeldung als `ATPC1$`. Reine Programmlogik – kein 86Box.

RC4-HMAC als Rückfall (20.11.2026; Anlass: beim Nutzer meldete KINIT
gegen sein Samba 4.22.11 Fehler 14 – das Konto hatte nur einen RC4-
Schlüssel, Kennwort aus der Zeit vor AES): `krbcrypt.c` `krb_key23`
(MD4 des Kennworts in UTF-16LE), `krb_enc23`/`krb_dec23` (RFC 4757:
K1 = HMAC-MD5(Schlüssel, Verwendung), Prüfsumme HMAC-MD5(K1, Konfusor 8 ||
Daten), RC4 mit HMAC-MD5(K1, Prüfsumme); Verwendung 3 gilt als 8),
`krb_cksum23` (hmac-md5, Typ −138). krb5.c bietet 18 und 23 an, nimmt aus
PA-ETYPE-INFO2 AES, wenn da, sonst RC4; Sitzungsschlüssel je Ticket 18
oder 23 (`kcred.etype`), Authenticator und TGS-Prüfsumme danach. DOMJOIN
verlangt für LDAP weiter einen AES-Sitzungsschlüssel (Wrap-Token nach
RFC 4121). Geprüft in QEMU: k2.sh wie bisher (AES) und mit einem Testbau,
der nur 23 anbietet – KINIT, Dienstticket, SMBCLI -k signiert, get/put.
Dazu NET `/USER:\\DOM\Name` (Backslashes vorn wurden Teil des Namens –
Anmeldung als Gast, Freigabe verweigert).

## Domäne Stufe 3: Anmeldung beim Start (21.11.2026)

`LOGON [Name] [/NOHOME] [/Q]` (apps/task_logon.c) – Zeile in
AUTOEXEC.CMD eines beigetretenen Rechners, Ablauf wie die Anmeldung von
Windows NT:

1. `DOMAIN.KEY` lesen (Realm, Domäne, DC, Rechnerschlüssel), KDC = DC aus
   der Datei (sonst der Name der Domäne). Name aus dem Aufruf, sonst
   `%USERNAME%`, sonst Frage; Kennwort ohne Echo. Drei Versuche an der
   Tastatur, bei umgeleiteter Eingabe einer (Name und Kennwort je eine
   Zeile).
2. KDC prüfen wie pam_krb5/sssd („validate“): Dienstticket für den eigenen
   Rechner `host/name.domäne` holen und mit dem Rechnerschlüssel öffnen
   (Etype 18: AES-Schlüssel aus DOMAIN.KEY; 23: MD4 des Rechnerkennworts),
   Verwendung 2; der Sitzungsschlüssel im EncTicketPart muss der sein, den
   der KDC in der TGS-Antwort nannte. Nur der echte DC kennt den
   Rechnerschlüssel – ein falscher KDC, der jedes Kennwort annimmt, wird
   abgewiesen und es wird nichts abgelegt.
3. Tickets ablegen (TGT + host-Ticket), Umgebung setzen: `USERNAME`,
   `USERDOMAIN` (erster Teil der Domäne, groß), `USERDNSDOMAIN`,
   `LOGONSERVER` (`\\DC`). Damit die Werte in CMD ankommen, kennt
   FAPI_SETENV jetzt CX = `ENV_CALLER` (1): Eintrag in der Umgebung des
   Aufrufers (task.parent) – drei Zeilen im Kernel; spätere Programme und
   START-Sitzungen erben sie von CMD.
4. Heimlaufwerk (außer `/NOHOME`): LDAP über `apps/ldapc.c` (aus DOMJOIN
   herausgelöst: Verbindung, rootDSE, SASL GSSAPI mit Vertraulichkeit),
   Suche `(sAMAccountName=Name)` im Baum nach `homeDirectory` und
   `homeDrive`; `\\Rechner\Freigabe` aus homeDirectory wird mit `NET USE`
   verbunden (Kerberos, Vorgabe H:), `HOMEDRIVE`/`HOMESHARE`/`HOMEPATH`
   (Rest des Pfads, Windows bindet das Laufwerk an den tieferen Pfad –
   hier nur die Freigabe).

ERRORLEVEL 0 angemeldet, 1 gescheitert, 2 Aufruf, 3 angemeldet, aber
Heimlaufwerk nicht verbunden. DOMJOIN setzt jetzt
`msDS-SupportedEncryptionTypes` = 24 (AES) wie Windows – sonst gab Samba
das host-Ticket mit RC4 aus (beides wird geprüft). KINIT ohne `@REALM`:
`%USERDNSDOMAIN%`, dann DOMAIN.KEY, dann der DNS-Suffix der Karte (DHCP).

Geprüft in QEMU gegen den Samba-Test-DC: Beitritt, KDESTROY, `LOGON test`
mit homeDirectory `\\dc1.atdos.test\daten\test` – Umgebung in CMD,
KLIST mit host-, ldap- und cifs-Ticket, `DIR H:\`, TYPE der Datei im
Heimverzeichnis; falsches Kennwort -> abgewiesen; DOMAIN.KEY mit
verfälschtem Kennwort (RC4-Ticket) und verfälschtem AES-Schlüssel
(Konto mit Typ 24) -> „Der DC konnte sich nicht ausweisen“; KINIT ohne
Realm mit und ohne DOMAIN.KEY (QEMU `domainname=`). Reine Programmlogik
und eine FAPI-Erweiterung ohne Hardware – kein 86Box.

## Schleife: 127.0.0.1 und die eigene Adresse (26.12.2026)

Pakete an 127.0.0.0/8 oder an eine Adresse des Rechners verlassen ihn nicht.
`ip4_out` legt sie mit gesperrten Interrupts in den Empfangsring, der Nachlauf
stellt sie zu wie ein Paket der Karte (`lo_put`, `e_run`, `net/tcpip.c`). Das
geht auch ohne Netzkarte; `TCPIP.SYS` muss geladen sein.

- **Firewall**: Der eigene Rechner ist immer erlaubt, ein geschlossener Port
  lehnt ihn sofort ab (RST) statt zu schweigen. Pakete von außen mit einer
  eigenen Adresse oder 127.x als Absender fallen weg.
- **An 127.0.0.1 gebunden** heißt: von außen nicht erreichbar (`lo_ok`).
  Andere Adressen beim Binden zählen weiter nicht, der Port gilt für alle.
- **Port wieder frei**: `bind` stört sich nicht mehr an Verbindungen, deren
  Programm schon weg ist und die nur noch abgebaut werden. Ein Dienst lässt
  sich dadurch sofort neu starten.
- **Namen**: `localhost` ist 127.0.0.1, außer HOSTS sagt etwas anderes. HOSTS
  lesen jetzt auch Win16- und Win32-Programme (`gui/wsock.c`), auch rückwärts
  (`gethostbyaddr`). IPv6-Zeilen überspringen sie.
- **Nicht dabei**: `::1` (IPv6). Der Ring hält höchstens 15 Pakete,
  darüber gehen UDP-Pakete verloren wie im Netz.

Geprüft in QEMU und 86Box (386DX/40 mit NE2000, P3B-F mit RTL8139): PING auf
127.0.0.1, `localhost`, die eigene Adresse und einen Namen aus HOSTS;
`W32NTEST` (`docs/WIN32S.md`) mit TCP und UDP, 20-mal 6000 Byte je Verbindung.

## HOSTS und HOSTNAME (21.11.2026, Anregung des Nutzers)

- `HOSTS` wie `/etc/hosts`: `X:\DOS\SYSTEM\HOSTS` (X = Laufwerk von
  COMSPEC) oder `%ETC%\HOSTS` (Variable wie bei OS/2 TCP/IP). Gelesen in
  Ring 3 von `net_lookup` (apps/net.h) vor dem DNS: jede Zeile `Adresse
  Name [Namen]`, `#` bis Zeilenende Kommentar, Namen ohne Groß/klein,
  Familie wie `-4`/`-6`. Kein Laden, kein Cache – Änderungen gelten sofort,
  TCPIP.SYS bleibt unberührt. NSLOOKUP fragt weiter nur den DNS (wie
  nslookup unter Windows/Linux). Mitgeliefert nur mit Kommentaren;
  `localhost` gilt auch ohne Eintrag (26.12.2026, „Schleife“). Puffer klein
  (64 + 160 Byte) – SFTP steht knapp an 64 KB.
- `HOSTNAME.EXE` wie `/etc/hostname`: Datei `HOSTNAME` am selben Ort, eine
  Zeile. `HOSTNAME Name` schreibt sie und setzt den Namen,
  `HOSTNAME /LOAD [/Q]` (AUTOEXEC.CMD, vor `IPCONFIG /WAIT`) setzt ihn aus
  der Datei, `HOSTNAME` zeigt ihn. Gesetzt über FAPI_NET `NET_HOSTNAME`
  (7) in TCPIP.SYS (`host`, DHCP-Option 12; eine gebundene Adresse wird
  gleich erneuert, damit der DHCP-Server den neuen Namen sieht) und als
  `COMPUTERNAME` in der Umgebung von CMD (`ENV_CALLER`). Ohne Datei
  bleibt es bei `/HOST:` bzw. „ATDOS“.

Geprüft in QEMU: PING über drei HOSTS-Namen (Kommentar am Zeilenende,
Tabulator, letzte Zeile ohne Zeilenende, Groß/klein), `PING -4` auf einen
reinen IPv6-Eintrag -> nicht gefunden; HOSTNAME setzen, falsche Namen
abgelehnt, IPCONFIG /ALL zeigt ihn, PING nach dem Erneuern; nach Neustart
`HOSTNAME /LOAD /Q` -> Name und COMPUTERNAME wieder da. LOGON und
HOSTNAME liegen auf Diskette 2 (Diskette 1 war voll).
Seit 6.6 steht der Name auch in der Registry (`HKLM\SYSTEM\
CurrentControlSet\Control\ComputerName\ComputerName`), REGSRV führt
die Datei mit – `docs/REGISTRY.md` „Stand Stufe 3“.

## Domäne Stufe 4: Maschinenkennwort wechseln (21.11.2026)

`DOMJOIN /RENEW [/Q]` – wie Windows (alle 30 Tage) und `net ads
changetrustpw`: als `Name$` mit dem Kennwort aus DOMAIN.KEY anmelden
(eigenes TGT, die Ablage des Benutzers bleibt unberührt – `ld_nocache` in
ldapc.c legt auch das ldap-Ticket nicht ab), SASL GSSAPI, dann modify auf
das eigene Konto mit `delete unicodePwd "alt"` + `add unicodePwd "neu"`
in einer Anfrage – das ist eine Kennwortänderung, die jedes Konto selbst
darf (replace wäre Zurücksetzen und braucht ein Recht). Danach neuer
AES-Schlüssel (Salz REALM + host + name.domäne) und Probe-Anmeldung.

Sicher gegen Abbruch: das neue Kennwort steht vor der LDAP-Anfrage als
`pwnew` in DOMAIN.KEY. Der nächste Lauf meldet sich erst mit `pw`, sonst
mit `pwnew` an und übernimmt, was der DC kennt. LOGON schließt einen
unterbrochenen Wechsel vor der DC-Prüfung ab (sonst passte der Schlüssel
nicht) und ruft `/RENEW /Q`, wenn `pwset` älter als 30 Tage ist. DOMAIN.KEY
hat dafür 52 Byte mehr (`pwnew`, `pwset`, 576 Byte); alte Dateien (524)
gelten weiter, `pwset` = Beitritt (`dj_read` in ldapc.c). DOMJOIN zeigt
„Kennwort gesetzt“ und einen unterbrochenen Wechsel.

Geprüft in QEMU gegen den Samba-Test-DC: Beitritt, /RENEW (Kennwort am DC
neu, KLIST zeigt weiter nur die Tickets von Administrator), LOGON prüft
danach mit dem neuen Schlüssel; DOMAIN.KEY mit altem Kennwort und dem
beim DC gültigen als `pwnew` -> LOGON schließt ab und meldet an; Datei im
alten Format mit 40 Tage altem Beitritt -> LOGON wechselt, Datei danach
576 Byte; j1.sh (Beitritt, erneut, ohne Recht, /LEAVE) wie vorher.

## Domäne: Ausweichen auf andere DCs (21.11.2026)

Anlass (Aufbau des Nutzers: zwei DCs, Dateiserver und Mailserver mit
winbind): bisher fragten KINIT, LOGON und DOMJOIN genau einen DC – den
Namen aus DOMAIN.KEY, nur wenn der sich gar nicht auflösen ließ den
Domänennamen, und davon die erste Adresse. War dieser DC aus, scheiterte
die Anmeldung, obwohl der zweite lief.

Jetzt (krb5.c): `krb_kdc_list(a, b)` legt die Liste an – erst die schon
gewählte Adresse (net_lookup, also auch HOSTS und Zahlenadressen), dann
alle Adressen der Namen a und b aus dem DNS (NET_RESOLVE, bis 4, ohne
doppelte). Im AD trägt jeder DC seine Adresse beim Domänennamen ein, die
Liste enthält also alle DCs; SRV-Sätze (`_kerberos._tcp`) braucht es dafür
nicht. `kdc_call` versucht bei mehreren Einträgen je 4 s (sonst wie
bisher 10 s) und geht bei „nicht erreichbar“ oder „keine Antwort“ zum
nächsten; AS- und TGS-Anfragen lassen sich wiederholen. Der DC, der
geantwortet hat, bleibt in `krb_kdc` – die Ablage merkt ihn, LDAP
(`lconnect`, ebenso mit Ausweichen) nimmt denselben, der Dienstname für
LDAP kommt aus dem rootDSE des erreichten DCs (`dnsHostName`). LOGON und
DOMJOIN: Liste aus DC-Name und Domäne, KINIT: aus dem Domänennamen bzw.
/KDC:. Programme, die nur die Ablage lesen (SMBCLI -k), nehmen den dort
gemerkten DC ohne Ausweichen – NET USE braucht den KDC nur für das
cifs-Ticket, das meist schon in der Ablage liegt. Der DNS-Auflöser in
TCPIP.SYS wechselte schon vorher zwischen den DNS-Servern aus DHCP.

Geprüft in QEMU mit zwei Samba-DCs (DC2 per `samba-tool domain join`,
192.168.77.3, eigener Mount-Namensraum) und FS1 an der Brücke: Beitritt
und LOGON über DC1; dann DC1 angehalten (Ports zu, Adresse antwortet mit
RST) und ganz weg (Adresse vom Netz, Fristen): KINIT, LOGON mit KDC-
Prüfung, `DOMJOIN /RENEW` und NET USE mit Kerberos laufen über DC2, ohne
DC1 dauert jeder Schritt etwa 4 s länger. Testfallen des Testaufbaus (bei
echten DCs von selbst richtig): die DNS-Zone und neue Konten musste ich
von Hand nach DC2 replizieren (`samba-tool drs replicate --local`), der
Domänenname bekam die Adresse von DC2 nicht von selbst, und DC2 fehlten
die `ldap/`-SPNs (sonst „Dienst in der Domäne unbekannt“ beim LDAP-
Ticket). Reine Programmlogik – kein 86Box.

## Domäne: SRV-Sätze, Ticket erneuern, SMBCLI -k (21.11.2026)

- TCPIP.SYS: `NET_RESOLVE` mit `family = NET_FAM_SRV` (33) fragt den
  SRV-Satz (RFC 2782) und liefert die Adressen der Ziele nach Priorität
  (je Ziel A, sonst AAAA; bis 4). `dns_ask` ist dafür in `dns_query`
  (Server, Senden, Warten, RCODE) und das Auswerten geteilt, `dns_name`
  liest Namen mit Verweisen, `dns_srv` sortiert. Der Cache gilt auch
  für SRV (Familie im Eintrag).
- krb5.c: `krb_kdc_list(a, b)` hängt zuerst die DCs aus
  `_kerberos._tcp.b` an, dann wie bisher die Adressen von a und b.
  KINIT gibt jetzt den Domänennamen als b mit (auch bei /KDC:), SMBCLI -k
  baut die Liste aus dem Realm der Ablage – damit weicht auch NET USE
  beim cifs-Ticket auf einen anderen DC aus.
- Erneuern: das TGT wird schon immer „erneuerbar“ (7 Tage) geholt.
  `krb_renew` schickt einen TGS-REQ für krbtgt/REALM mit der Option
  RENEW (RFC 4120 3.3.3, ohne Kennwort), `krb_tgt_fresh` erneuert, wenn
  weniger als eine Stunde bleibt, und ersetzt Eintrag 0 der Ablage
  (`krb_cc_put` ersetzt jetzt auch das TGT, vorher hing es ein zweites
  an). SMBCLI ruft es vor jeder Anmeldung mit Kerberos – also auch beim
  Wiederverbinden, wenn der Server die Sitzung nach Ablauf des Tickets
  beendet (STATUS_NETWORK_SESSION_EXPIRED). `KINIT /R` erneuert von Hand
  (wie `kinit -R`).

Geprüft in QEMU gegen die beiden Samba-DCs und FS1 (`/tmp/claude-0/lk/
srv/srv.sh`), Ticketdauer am KDC auf 1 Std. gesetzt (`kdc:user ticket
lifetime = 1`): KINIT, `KINIT /R`, NET USE erneuert das TGT selbst (ein
Eintrag, neue Endzeit) und holt cifs/fs1; ohne A-Satz der Domäne und mit
`/KDC:192.168.77.99` (gibt es nicht) findet KINIT den DC über SRV; DC1
angehalten: NET USE mit dem Ticket von DC1 holt sein cifs-Ticket bei DC2
(KLIST: KDC 192.168.77.3). Testfalle: DC2 stand im Testaufbau nicht im
SRV-Satz (von Hand nachgetragen). Reine Programmlogik – kein 86Box.

## SMB Stufe 3: Bereichssperren über das Netz (21.11.2026)

Reihenfolge des Nutzers: Domäne, dann Sperren, dann SMB 3. Bisher galten
Sperren aus der Box (INT 2Fh 110Ah) nur innerhalb der Box; SMBCLI öffnet
mit ShareAccess 7 (alles teilen), der Server erzwang also nichts.

- FAPI 5Eh `FAPI_FILELOCK` (`DosFileLock`, wie OS/2 DosSetFileLocks):
  Handle + `struct fapi_lock` (Stelle, Länge, LOCK_UNLOCK, LOCK_SHARED).
  Kernel ruft `ufs_lock` (ufs.c): auf NET-USE-Laufwerken neuer Auftrag
  `UFSOP_LOCK` an den Dienst, lokal 0 – zwei Schreiber auf eine Datei
  lässt der Kernel lokal ohnehin nicht zu.
- SMBCLI: SMB2 LOCK (0Ah) mit einer Sperre, exklusiv bzw. geteilt mit
  FAIL_IMMEDIATELY, Freigeben mit UNLOCK; LOCK_NOT_GRANTED,
  FILE_LOCK_CONFLICT (auch bei READ/WRITE) und RANGE_NOT_LOCKED ->
  `IFS_LOCKED` -> `FAPI_ERR_LOCKED` (FFF2h). ufs.c reicht IFS_LOCKED beim
  Lesen durch, kernel.c meldet es bei READ/WRITE.
- Box: 110Ah prüft wie bisher die eigenen Sperren der Box, dann
  `FAPI_FILELOCK` auf den Kernel-Handle; Ablehnung -> 21h. Der Redirector
  bildet FAPI_ERR_LOCKED überall auf 21h ab (Lesen, Schreiben).
- Beim Wiederverbinden (SMBCLI öffnet Dateien neu) gehen Sperren verloren
  – wie bei einem echten Verbindungsabbruch unter DOS.

Geprüft in QEMU mit zwei Rechnern gleichzeitig gegen smbd (Test-
programm LK.COM im Scratchpad, Mitschnitt per filter-dump): A sperrt
0–100, B scheitert an 50–60 mit 21h, Lesen bei 60 ebenfalls 21h, A gibt
frei, B sperrt danach; NET-USE-Test run2.sh wie vorher. Testfalle: der
Samba-AD-DC des Testaufbaus verliert zwischen zwei Verbindungen Einträge
der Freigabedatenbank („Could not delete share entry“, B sieht
num_share_modes=0) und damit Sperren – mit dem eigenständigen smbd
(`/tmp/claude-0/smb`) nicht; Ursache im Container, nicht in AT-DOS. Reine
Programmlogik – kein 86Box.

Nachgestellt wie beim Nutzer (Mitgliedsserver mit winbind, 21.11.2026):
FS1 (`net ads join`, idmap rid, 192.168.77.2) neben dem DC (192.168.77.1)
an einer Brücke im Container, beide AT-DOS-Rechner per Tap, feste
Adressen. NET USE mit Kennwort (NTLM über winbind) und nach `KINIT
test@ATDOS.TEST` ohne Kennwort (Kerberos, cifs/fs1 aus der Keytab) gehen,
der Sperrtest wie oben. Testfallen des Containers (nicht bei getrennten
Rechnern): DC und FS1 teilen sonst NSS und den festen winbind-Socket
/run/samba/winbindd (smbd des DC fragt den winbind von FS1 und umgekehrt –
Schleife, Zeitüberschreitung); FS1 läuft deshalb in eigenem Mount-
Namensraum, NSS nur `files`. Und smbd hält dort, sobald er unter der
Kennung des Domänenbenutzers läuft, den Prozess der anderen Verbindung für
beendet („PID … does not exist anymore“) und räumt dessen Sperren als
verwaist ab – mit einem Python-Client (smbprotocol) genauso, mit `force
user = root` nicht; der eigenständige smbd mit lokalem Benutzer zeigt es
nicht. Der Sperrtest lief deshalb mit `force user = root`.

Offen: Sperren über das Netz zwischen zwei FAPI-Programmen auf demselben
Rechner (lokal schließt der Kernel zweite Schreiber aus).

## SMB Stufe 4: Freigabemodi beim Server (21.11.2026)

Bisher öffnete SMBCLI jede Datei mit ShareAccess 7 (alles teilen) und
immer lesend+schreibend (lesend nur als Rückfall) – ein zweiter Rechner
konnte eine Datei überschreiben, die AT-DOS gerade schrieb.

- FAPI_OPEN/FAPI_CREATE: CX Bits 4–6 = Freigabe wie INT 21h 3Dh
  (`OPEN_DENYALL` 10h, `OPEN_DENYWRITE` 20h, `OPEN_DENYREAD` 30h,
  `OPEN_DENYNONE` 40h, 0 = Vorgabe). Lokal ändert sich nichts (die Regel
  „Leser und Schreiber schließen sich aus“ bleibt). FAPI_OPEN wertet
  den Zugriff jetzt nach Bits 0–1 aus (vorher galt jedes CX ungleich 0
  als lesen+schreiben).
- Kernel -> IFS: `ifs_share` (fat.c, im Kontext je Task wie `ifs_orig`)
  vor ifs_open/ifs_create, 80h = alte Art für alle anderen Aufrufer
  (Auslagerungsdatei, LOOP, Kernel-Dateien). ufs.c legt es in
  `fapi_ufsreq.mask` von UFSOP_OPEN/CREATE.
- SMBCLI: Zugriff nach dem Modus (lesend nur noch 120089h), ShareAccess
  nach `share_of`: DENYALL 0, DENYWRITE 1, DENYREAD 2, DENYNONE 7; ohne
  Angabe lesend 7 (wie TYPE unter NT), schreibend/anlegen 1 (andere dürfen
  lesen). Beim Wiederverbinden mit derselben Freigabe (`hsh[]`).
  STATUS_SHARING_VIOLATION -> `IFS_INUSE` (neu, -7) -> FAPI_ERR_INUSE;
  der Kernel gibt es bei FAPI_OPEN jetzt weiter (vorher FAPI_ERROR), beim
  Anhängen (>>) wird dann nicht neu angelegt.
- Box: redir.c reicht die Bits 4–6 aus dem Modus von 3Dh/6Ch an FAPI_OPEN/
  CREATE (auch beim Wiederöffnen lesend+schreibend innerhalb der Box).

Geprüft in QEMU mit zwei Rechnern gegen smbd (Testprogramm SH.COM im
Scratchpad): A hält die Datei mit 3D22h (lesen+schreiben, Schreiben
verweigern); B: 3D40h ok, 3D42h 20h, 3D10h 05h, 3D00h ok, 3D02h 20h, TYPE
ok, COPY auf die Datei „wird gerade benutzt“, nach dem Schließen von A
geht COPY. Sperrtest (LK.COM, beide 3D42h) wie vorher; BIOSCMP lokal vor
und nach der Änderung zeilengleich (31 bekannte Abweichungen). Reine
Programmlogik – kein 86Box.

## SMB 3 (6.4, 21.11.2026)

Wunsch des Nutzers („in 6.4 sollte noch SMB 3 mit rein“). SMBCLI (und
damit NET USE) handelt jetzt 2.0.2, 2.1, 3.0, 3.0.2 und 3.1.1 aus, eigene
Umsetzung nach [MS-SMB2] (nur gelesen):

- NEGOTIATE mit fünf Dialekten, Capabilities ENCRYPTION, für 3.1.1 zwei
  Kontexte: Vorab-Prüfsumme SHA-512 mit 32 Byte Salz, Verschlüsselung
  AES-128-GCM vor AES-128-CCM. 3.0/3.0.2 verschlüsseln immer mit CCM
  (wenn der Server ENCRYPTION meldet).
- 3.1.1: `pih` = SHA-512 über NEGOTIATE-Anfrage/-Antwort und jede
  SESSION_SETUP-Anfrage und -Antwort außer der letzten (Erfolg);
  SHA-512 dafür aus `apps/pki.c` nach `apps/sha512.c` herausgelöst.
- Schlüssel nach SP 800-108 (Zählerbetrieb, HMAC-SHA256) aus dem
  Sitzungsschlüssel (NTLMv2 SessionBaseKey bzw. die ersten 16 Byte des
  Kerberos-Schlüssels): 3.0.x „SMB2AESCMAC“/„SmbSign“,
  „SMB2AESCCM“/„ServerIn “/„ServerOut“, 3.1.1 „SMBSigningKey“,
  „SMBC2SCipherKey“, „SMBS2CCipherKey“ mit `pih` als Kontext
  (`apps/smb3c.c`: AES-CMAC nach RFC 4493, CCM mit 11-Byte-Nonce,
  `smb_kdf`; auf dem Rechner gegen Python `cryptography` geprüft).
- Als angemeldeter Benutzer (nicht Gast) signiert SMB 3 immer, mit
  AES-CMAC über die ganze Nachricht.
- Verschlüsseln, wenn die Sitzung (SessionFlags 4) oder die Freigabe
  (ShareFlags 8000h) es verlangt: TRANSFORM_HEADER (52 Byte) vor dem
  Kopf, Nonce = 4 Byte Zähler + 8 (GCM) bzw. 7 (CCM) Byte Zufall je
  Verbindung, AAD = Kopf ab Nonce (32 Byte). `tx`/`rx` haben dafür 48
  bzw. 52 Byte Vorlauf; eine Antwort mit FDh vorn wird an Ort und Stelle
  entschlüsselt, ein falscher Tag trennt die Verbindung.
- Platz in DGROUP: die großen Puffer der NTLM-Anmeldung liegen jetzt
  hinten in `tx` (die Anmeldung schickt nur ~1 KB) – Daten + BSS +
  Stapel danach 63.468 von 65.536 Byte.

Geprüft in QEMU gegen Samba 4.19 (`server signing = mandatory`): 3.1.1
signiert; `server smb encrypt = required` -> 3.1.1 mit GCM, mit
`server smb3 encryption algorithms = AES-128-CCM` -> CCM; `server max
protocol = SMB3_00` + Verschlüsselung -> 3.0 mit CCM; SMB3_02; SMB2_10
wie bisher. Je SMBCLI dir/get/put (1 MB herunter, 300 KB Zufall hinauf)
und NET USE + COPY, alles bytegleich; Wiederverbinden nach Neustart des
Servers bei verschlüsselter Sitzung; Kerberos gegen den Test-DC
(ATDOS.TEST) mit 3.1.1 signiert. Reine Programmlogik – kein 86Box.
Vom Nutzer in 86Box bestätigt (21.11.2026, P3B-F mit RTL8139 am echten
LAN): LOGON mit Kerberos gegen sein Samba-AD, Heimlaufwerk auf dem
Dateiserver (Samba 4.22, `server smb encrypt = required` an der
Freigabe) – `smbstatus` zeigt SMB3_11, Signatur AES-128-CMAC, Freigabe
verschlüsselt mit AES-128-GCM; eine 4-MB-SoundFont über das Laufwerk
kopiert, `FC /B` gegen das Original ohne Unterschied. Der Stand von 6.3
(nur SMB 2) bekommt dort „Zugriff verweigert“.
AES-GMAC und AES-256 (21.11.2026, Wunsch des Nutzers): 3.1.1 bietet
zusätzlich den Kontext SIGNING_CAPABILITIES (8) mit AES-GMAC vor AES-CMAC
an; GMAC = AES-128-GCM über die ganze Nachricht als AAD ohne Daten, Nonce
= MessageId (8 Byte) + 4 Nullbytes (Anfrage). Verschlüsselung bietet
AES-128-GCM, AES-128-CCM, AES-256-GCM, AES-256-CCM an (128 zuerst – auf
dem 386 schneller; der Server wählt). Bei AES-256 werden die beiden
Verschlüsselungsschlüssel aus dem ganzen Sitzungsschlüssel (`fsk`:
Kerberos AES256-CTS 32 Byte, sonst 16) mit L = 256 abgeleitet, der
Signaturschlüssel bleibt 128 Bit (`smb_kdf` mit Schlüssel-/Ausgabelänge;
256 Bit auf dem Rechner gegen Python geprüft). In QEMU gegen Samba 4.19:
Vorgabe -> „signiert (GMAC)“, mit `server smb3 signing algorithms =
AES-128-CMAC` wieder CMAC, `server smb3 encryption algorithms` AES-256-GCM
bzw. AES-256-CCM (NTLM), 3.0 mit CCM unverändert – je dir/get/put und
NET USE bytegleich; Kerberos gegen den Test-DC mit AES-256-GCM (32-Byte-
Schlüssel). SMBCLI danach 63.552 von 65.536 Byte.
Vom Nutzer in 86Box bestätigt (22.11.2026, P3B-F, Samba 4.22 mit
`server smb3 encryption algorithms = AES-256-GCM`): LOGON mit Kerberos,
Heimlaufwerk N: verbunden; `smbstatus` zeigt SMB3_11, Signatur
AES-128-GMAC, Freigabe AES-256-GCM. Das Abbild davor (nur AES-128)
bekommt dort „Zugriff auf die Freigabe verweigert“.
Signaturen des Servers und VALIDATE_NEGOTIATE (22.11.2026, Wunsch des
Nutzers): `mkmac` rechnet die Signatur für Anfrage und Antwort (GMAC-
Nonce: Byte 8 Bit 0 = Rolle, 1 für den Server), `sig_ok` prüft rx. In
`smb()` wird jede nicht verschlüsselte Antwort geprüft, solange signiert
wird: signiert und falsch -> Verbindung getrennt (0xFFFFFFFD, „Signatur/
Verschlüsselung des Servers falsch“), unsigniert mit Erfolg ebenso
(gegen Abstreifen der Signatur); unsignierte Fehler sind erlaubt (z. B.
abgelaufene Sitzung). Die letzte SESSION_SETUP-Antwort prüft `sconnect`
nach dem Ableiten der Schlüssel – bei 3.1.1 muss sie signiert sein.
Bei 3.0/3.0.2 schickt SMBCLI nach TREE_CONNECT FSCTL_VALIDATE_NEGOTIATE_
INFO (IOCTL 0Bh, 00140204h, Fähigkeiten 40h, ClientGuid, SecurityMode 1,
die fünf Dialekte) und vergleicht die signierte Antwort mit Fähigkeiten,
ServerGuid, SecurityMode und Dialekt aus NEGOTIATE (`vneg`); 3.1.1
schützt die Vorab-Prüfsumme. In QEMU gegen Samba 4.19 geprüft (3.1.1
GMAC/CMAC, 3.0, 3.0.2, 2.1, AES-256-GCM, 3.0 mit CCM, Wiederverbinden
verschlüsselt, Kerberos gegen den Test-DC), alles bytegleich; Gegen-
proben per Testbau mit verfälschtem Prüfwert: Anmeldung scheitert bei
GMAC, CMAC und HMAC, normale Antworten (dir/get/put) werden bei 3.1.1
und 2.1 abgewiesen, verfälschtes `vneg` bei 3.0 -> „Aushandlung
verfälscht“. SMBCLI danach 63.744 von 65.536 Byte.
Vom Nutzer in 86Box bestätigt (22.11.2026, Samba 4.22, AES-256-GCM
verlangt): LOGON mit Heimlaufwerk geht auch mit der Prüfung der
Server-Signaturen (GMAC).

Vom Nutzer in 86Box gegen sein Samba-Heimlaufwerk bestätigt (21.11.2026,
test-6.3, gleichzeitig vom Mac eingehängt): `COPY CON N:\SPERRE.TXT`
offen -> der Mac liest, Anhängen per `echo >>` scheitert („Resource
temporarily unavailable“), nach Strg+Z geht es; der Mac öffnet mit
`O_EXLOCK` -> `TYPE` in AT-DOS meldet „wird gerade benutzt“. Mit
`O_SHLOCK` (Schreiben verweigern): `TYPE` geht, `ECHO x >>` scheitert. Dabei
gefunden: `COPY CON` ging gar nicht (CON war beim Öffnen kein Gerät).

Domänenanmeldung beim Start vom Nutzer in 86Box bestätigt (21.11.2026,
test-6.3, P3B-F mit RTL8139 an seinem Samba-AD): AUTOEXEC.CMD mit
`IPCONFIG /WAIT`, `LOGON Name` – Kennwort, Ticket vom DC, Heimlaufwerk
N: aus homeDrive/homeDirectory (`\\fs\…`, Kurzname über das DNS-Suffix
aus DHCP), weitere Freigaben per NET USE ohne Kennwort (Kerberos).
Testfalle: DOMAIN.KEY gehört zum Plattenabbild – ein frisches
atdos-hd.img braucht wieder DOMJOIN (vorhandenes Konto wird übernommen).

## Dauerhafte Verbindungen: NET USE /PERSISTENT (21.11.2026)

Wunsch des Nutzers („persistent wäre nicht schlecht“). Wie Windows für
Workgroups/NT, aber ohne Kennwortliste (.PWL): mit der Domäne braucht es
keine, Kerberos meldet jede Freigabe ohne Kennwort an.

- `X:\DOS\SYSTEM\NETUSE.LST` (Startlaufwerk aus COMSPEC): Kopfzeile
  `PERSISTENT=YES|NO` (Vorgabe für neue Verbindungen), dann je Laufwerk
  `X: \\Rechner\Freigabe [/USER:Dom\Name]`. Seit 6.6 hält REGSRV sie
  mit `HKCU\Network\<X>` gleich wie NT (`docs/REGISTRY.md` Stufe 3).
- `/PERSISTENT:x` mit einer Verbindung setzt die Vorgabe und gilt für sie,
  allein nur die Vorgabe. `/DELETE` nimmt den Eintrag mit heraus (auch
  einen nur gemerkten). Ein schon gleich verbundenes Laufwerk ist kein
  Fehler mehr (LOGON zweimal).
- `/RESTORE`: gemerkte, nicht verbundene Laufwerke verbinden; mit `/USER:`
  fragt `ask_pass`. LOGON ruft es nach dem Heimlaufwerk, das selbst mit
  `/NOSAVE` verbunden wird (wie Windows: Heimlaufwerk kommt aus dem AD).
- Geprüft in QEMU gegen den Test-DC (ATDOS.TEST, zwei Starts):
  P: gemerkt, Q: mit /PERSISTENT:NO nicht, R: nach /DELETE weg, H: nicht;
  zweiter Start: `NET USE` zeigt P: „Getrennt“, LOGON verbindet H: und P:,
  DIR P: richtig, P: /DELETE leert die Liste. Reine Programmlogik.
- Vom Nutzer in 86Box bestätigt (21.11.2026, P3B-F, Samba-AD, test-6.3):
  `NET USE O: \\fs\av` gemerkt, nach Neustart verbindet `LOGON` erst N:
  (Heimlaufwerk aus dem AD), dann O: aus der Liste – Anmeldung beim DC
  über IPv6 (fd00::4).

## Gruppenrichtlinien: Laufwerkszuordnungen (6.6, 09.12.2026)

Frage des Nutzers: ob der SMB-Client auch die Gruppenrichtlinien
abfragen kann – dort stehen Netzlaufwerke. Umgesetzt (Freigabe des
Nutzers, 09.12.2026) als `GPUPDATE [/R] [/V] [/Q]`
(`apps/task_gpupdate.c`, \DOS, Setup-Diskette 2 wie LOGON), nur die
Benutzerseite und nur die Laufwerkszuordnungen der
Gruppenrichtlinien-Einstellungen (Group Policy Preferences). Eigener Code
nach [MS-GPOL] und [MS-GPPREF], nur gelesen.

1. LDAP wie NET1 (ldapc.c, Ticket aus der Ablage): Konto über
   `sAMAccountName` -> DN und `objectSid`, dann `tokenGroups` am Konto
   (alle Gruppen, auch geschachtelte und die primäre); dazu Jeder
   (S-1-1-0) und Authentifizierte Benutzer (S-1-5-11).
2. GPO-Suche: `gPLink`/`gPOptions` der Domäne (Basis aus dem rootDSE)
   und jeder OU über dem Konto, von oben nach unten. Je Ebene gelten die
   Verknüpfungen in der Reihenfolge der Zeichenkette (vorn = zuerst
   angewendet, wie Samba `gpclass.py`), Bit 0 = abgeschaltet fällt weg;
   `gPOptions` 1 (Vererbung deaktivieren) wirft die nicht erzwungenen von
   weiter oben hinaus. Erzwungene (Bit 1) kommen ans Ende, die weiter
   oben verknüpften zuletzt – sie gewinnen wie unter Windows. Sites und
   lokale Richtlinie gibt es nicht.
3. Je GPO: `displayName`, `gPCFileSysPath`, `flags` (Bit 0: Benutzerteil
   aus) und `nTSecurityDescriptor` mit der Steuerung SD_FLAGS
   (1.2.840.113556.1.4.801, nur DACL – ohne sie gibt AD das Attribut
   einem Benutzer gar nicht). Sicherheitsfilter: das Recht
   „Gruppenrichtlinie übernehmen“ (Steuerzugriff 100h, Objekt-GUID
   edacfd8f-ffb3-11d1-b41d-00a0c968f939, oder ACE ohne Objekttyp) für
   eine SID des Kontos, die erste passende ACE entscheidet,
   INHERIT_ONLY zählt nicht.
4. SYSVOL ohne DFS: `\\Domäne\SysVol\…` liegt auf jedem DC, GPUPDATE
   nimmt den DC, mit dem LDAP sprach (`dnsHostName`), und holt mit
   einem einzigen `SMBCLI \\dc\SysVol -k` (Befehle aus einer Datei)
   je GPO `User\Preferences\Drives\Drives.xml` nach `%TEMP%\GPn.XML`;
   Ausgabe von SMBCLI in `%TEMP%\GPUPDATE.LOG` (mit `/V` auf den
   Bildschirm, dann bleiben auch die XML-Dateien liegen).
5. `Drives.xml` (UTF-8, BOM, Entitäten -> CP437) als Strom von Tags
   gelesen: je `<Drive>` `disabled`, aus `<Properties>` `action`
   (C/R/U/D), `letter`, `path`, `label`; `<Filters>` mit `FilterGroup`
   (SID gegen die Token-SIDs), `FilterUser` (SID oder Name),
   `FilterCollection` (bis 8 tief), `bool` AND/OR und `not` wie GPMC;
   unbekannte Filter treffen nicht zu (`/V`, `/R` nennen sie).
   Variablen `%LogonUser%`, `%LogonDomain%`, `%LogonServer%`,
   `%ComputerName%` und sonst Umgebungsvariablen im Pfad.
6. Anwenden über `NET USE X: \\Server\Freigabe /NOSAVE` bzw.
   `/DELETE`: Erstellen nur, wenn der Buchstabe frei ist; Ersetzen und
   Aktualisieren trennen eine andere Verbindung und verbinden neu (gleiche
   Freigabe bleibt); Löschen trennt. Wie beim Heimlaufwerk nur die
   Freigabe, ein tieferer Pfad wird angezeigt, aber nicht eingebunden.
   `useLetter=0` (erster freier Buchstabe) nimmt den angegebenen.

LOGON ruft nach Heimlaufwerk und `NET USE /RESTORE` `GPUPDATE /Q` auf
(fehlt die Datei, nichts; `/NOGPO` schaltet es ab) – die Richtlinie
gewinnt damit über gemerkte Verbindungen. ERRORLEVEL von GPUPDATE: 0, 1
Fehler (Netz, LDAP, SYSVOL), 2 Aufruf, 3 ein Laufwerk nicht verbunden.

Zwei Lehren:
- Kinder mit umgeleiteter Ein-/Ausgabe startet GPUPDATE über `CMD /C …
  < datei > datei`, nicht mit DosDup/DosDup2: DosDup kopiert den
  Eintrag der Dateitabelle; schreibt ein Programm nach dem Zurückstellen
  über die Kopie weiter und hat der Aufrufer die Datei mit `>>`
  geöffnet, setzt dessen Schließen die alte Länge zurück – die Ausgabe
  nach dem Kind fehlte in der Datei.
- TCPIP.SYS hat 16 Sockets, jede geschlossene Verbindung steht 2 s im
  TIME_WAIT. LOGON (5 Verbindungen), LDAP, SYSVOL und je Laufwerk ein
  Dienst kommen nahe heran; in QEMU laufen die Takte unter Last langsam
  (gemessen mit Port E9h: die ganze Anmeldung in gut 3 s Systemzeit), so
  dass ab dem dritten Laufwerk „kein Socket frei“ kam. GPUPDATE wartet
  dann 2,5 s und versucht es einmal neu. Kein Fehler im Stapel.

Geprüft in QEMU (RTL8139, SLiRP) gegen einen Samba-4.19-Test-DC
(ATDOS.TEST, Scratchpad `/tmp/gpt`): OU `Verkauf` mit GPO „Laufwerke“
(S: Aktualisieren, T: nur Gruppe Technik, U: nur Gruppe Andere, V: NICHT
Andere UND Benutzer test, W: Element abgeschaltet) und abgeschalteter
Verknüpfung, Domäne mit „Domaenenweit“ (P:, S: auf netlogon) und
„NurAndere“ (Sicherheitsfilter nur Andere, Q:). `LOGON test` verbindet
P:, S: (daten, die OU ersetzt netlogon), T:, V:; DIR S:\ und TYPE auf P:
richtig, ein zweites GPUPDATE ändert nichts. Benutzer test2 (in
Andere, CN=Users) bekommt NurAndere und Domaenenweit. Vererbung an der
OU blockiert: nur „Laufwerke“; „Domaenenweit“ dazu erzwungen: kommt
zuletzt, sein S: (Erstellen) lässt das vorhandene S: stehen. Reine
Programmlogik – kein 86Box. Nicht gebaut: Anmeldeskripte
(`scriptPath`, NETLOGON – bewusst gestrichen, siehe „Kein NETLOGON“), andere Einstellungen (Drucker, Umgebung …),
Zielgruppen außer Gruppe/Benutzer, Loopback, Sites. Rechnerseite und
Registrierungsrichtlinien seit 10.12.2026, siehe nächsten Abschnitt.

## Registrierungsrichtlinien und Firewall aus der Gruppenrichtlinie (6.6, 10.12.2026)

Anregung des Nutzers: „wenn man die Registry hat, das wie NT machen“.
Abgestimmt in drei Teilen – (1) Benutzerseite `Registry.pol` ->
`HKCU\Software\Policies`, (2) Rechnerseite, (3) Programme, die die
Richtlinien beachten; Entscheidung des Nutzers: „Punkt 1 und die
Firewall zuerst“. Weil Windows die Firewall-Richtlinie auf der
Rechnerseite führt (`HKLM\Software\Policies\Microsoft\WindowsFirewall`),
ist die Rechnerseite für die Registrierungsrichtlinien mit gebaut.

GPUPDATE (`apps/task_gpupdate.c`, eigener Code nach [MS-GPREG]):
- **Rechnerseite** (`/TARGET:COMPUTER`, ohne Schalter beide Seiten):
  DN des Rechnerkontos aus `DOMAIN.KEY`, `objectSid` und `tokenGroups`
  des Kontos (liefert der DC sie nicht, gilt Domänencomputer, RID 515),
  dazu Jeder und Authentifizierte Benutzer; GPO-Suche wie beim Benutzer
  über die Ebenen über dem Rechnerkonto, `flags` Bit 1 schaltet den
  Computerteil ab, Sicherheitsfilter gegen die SIDs des Rechners.
  Seit 11.12.2026 wie Windows mit eigenem Rechnerticket: GPUPDATE meldet
  sich als `NAME$` mit dem Kennwort aus `DOMAIN.KEY` an (wie `DOMJOIN
  /RENEW`, bei laufendem Kennwortwechsel auch mit `pwnew`), Ablage
  `%TEMP%\KRB5MACH.DAT` (`KRB5CCNAME` nur in GPUPDATE und seinen
  Kindern; die Ablage des Benutzers bleibt unberührt). Der Rechnerteil
  geht damit auch ohne Anmeldung – beim Start `GPUPDATE /TARGET:COMPUTER
  /Q` in AUTOEXEC.CMD (Beispiel dort), Firewall-Richtlinie vor dem
  ersten Benutzer. Ohne Rechnerticket (DC nicht erreichbar, Kennwort
  falsch) nimmt der Computerteil das Ticket des Benutzers wie vorher;
  ohne beide entfällt er mit Meldung. Ohne Benutzerticket wendet
  GPUPDATE nur den Computerteil an (`/TARGET:USER` meldet den Fehler).
  SMBCLI holt SYSVOL mit der Ablage des Benutzers, ohne Anmeldung mit
  der des Rechners. Je Seite eine eigene LDAP-Verbindung; dabei wurde
  einmal ein Socket knapp (TIME_WAIT), das Nachfassen von `NET USE`
  fängt es ab. GPUPDATE: DGROUP F522h.

  Geprüft in QEMU gegen den Samba-Test-DC: Start ohne KINIT, `GPUPDATE
  /V` -> „Rechnerticket für ATPC1$“, Computerteil angewendet, „Kein
  Benutzerticket – nur der Computerteil“, FIREWALL zeigt die G-Regeln,
  `%TEMP%\KRB5MACH.DAT` angelegt; danach KINIT test und `GPUPDATE /V`:
  Computerteil mit Rechnerticket, Benutzerteil (Registry, Drucker) mit
  dem Ticket des Benutzers, KLIST zeigt nur dessen Tickets. Reine
  Programmlogik – kein 86Box.
- **SYSVOL**: im selben SMBCLI-Lauf je GPO `Machine\Registry.pol` bzw.
  `User\Registry.pol` nach `%TEMP%\GPn.POL` (fehlt die Datei, nichts).
- **Registry.pol** (`PReg`, Version 1, je Eintrag `[Schlüssel;Wert;Typ;
  Größe;Daten]` in UTF-16LE): zuerst wird `Software\Policies` der Seite
  ganz geleert (wie Windows, das alle Richtlinienschlüssel neu schreibt –
  so verschwinden Werte einer abgehängten GPO), dann die Dateien der GPOs
  in Anwendungsreihenfolge (spätere gewinnen). Werte über die Registry-
  Bibliothek (Puffer in eigenem Segment, `regcli_s.o` mit `RC_SEGDS` –
  DGROUP von GPUPDATE ist mit 61 KB voll), REG_SZ roh in UTF-16.
  Sonderwerte: `**del.Name`, `**delvals.`, `**DeleteValues` (Liste
  `a;b;`), `**DeleteKeys` (Schlüssel samt Unterschlüsseln), `**soft.Name`
  (nur, wenn noch nicht da); `**SecureKey` und Unbekanntes werden
  übergangen. Eintrag ohne Wertnamen und ohne Daten legt den Schlüssel
  an. Daten über 8 KB werden übersprungen, eine beschädigte Datei bricht
  bei der Stelle ab (Meldung). `/R` zeigt jeden Wert (`HKLM\… Name = …`),
  schreibt aber nichts. Danach `FIREWALL /LOAD /Q`, wenn die Rechnerseite
  gelesen wurde.

FIREWALL (`apps/task_firewall.c`) als erster Abnehmer, Werte wie Windows
(nur das Domänenprofil, AT-DOS kennt kein privates/öffentliches Netz):
`…\WindowsFirewall\DomainProfile` EnableFirewall, DefaultOutboundAction
(1 = ausgehend sperren), AllowLocalPolicyMerge (0 = keine eigenen
Regeln), `…\DomainProfile\Logging` LogDroppedPackets, und
`…\WindowsFirewall\FirewallRules` mit je einer Regel als REG_SZ
`v2.10|Action=Allow|Active=TRUE|Dir=Out|Protocol=6|RPort=8000|App=…\NC.EXE|RA4=10.0.2.0/255.255.255.0|Name=…|`.
- `/LOAD` (beim Start aus AUTOEXEC.CMD, nach GPUPDATE): ab Werk, dann
  die Regeln der Richtlinie – erst alle Block-, dann alle Allow-Regeln
  (bei Windows gewinnt Sperren, bei uns die erste passende) –, dann die
  Datei (bei AllowLocalPolicyMerge 0 ohne ihre Regeln), zuletzt die
  Einstellungen der Richtlinie (gewinnen über OFF/LOG/POLICY der Datei).
  Die Registry wird nur auf Domänenrechnern gefragt (`DOMAIN.KEY` da),
  sonst startet FIREWALL keinen REGSRV (`rc_nostart`).
- Übersetzt werden Action, Active, Dir, Protocol (6, 17, 1/58 = ICMP,
  fehlt = ANY), App (Dateiname, höchstens 8.3), LPort (ein) bzw. RPort
  (aus) als Zahl, Bereich `a-b` oder Liste `a,b` (je Port eine Regel),
  RA4/RA6 (`LocalSubnet`, `a.b.c.d`, `/n`, `/m.m.m.m`; nur das erste
  Feld), Profile (Regel nur, wenn `Domain` darin steht); ICMP4/ICMP6
  gelten für jedes ICMP. Felder, die die Regel enger machen würden und
  hier fehlen (LA4, Svc, Port der Gegenseite, Bereiche/Listen von
  Adressen …), lassen die Regel weg – mit Meldung, unter `/Q` still.
- Regeln der Richtlinie tragen `FWR_GPO` (08h, TCPIP.SYS merkt es nur);
  `FIREWALL` zeigt sie mit `G`, `DELETE` lehnt sie ab, `CLEAR` lässt sie
  stehen, `SAVE` schreibt sie nicht in die Datei. ON/OFF, LOG, POLICY OUT
  und (bei AllowLocalPolicyMerge 0) ALLOW/DENY melden „Von der
  Gruppenrichtlinie festgelegt“.

FIREWALL.EXE wuchs dabei von 8,8 auf 17,9 KB (Registry-Bibliothek); KINIT
ist dafür auf Diskette 2 gewandert (`docs/VERSIONEN.md`).

Geprüft in QEMU (RTL8139, SLiRP) gegen einen frisch aufgesetzten
Samba-4.19-Test-DC (ATDOS.TEST, Scratchpad): GPO „Rechner-Firewall“ an
der Domäne mit `Machine\Registry.pol` (Domänenprofil an, ausgehend
sperren, Protokoll an, acht Regeln: Allow NC TCP 8000 nach
10.0.2.0/255.255.255.0, Allow TCP 88,389,445 und UDP 53,88, Block PING,
Allow ein TCP 5556 mit Profile=Domain, dazu eine mit LA4, eine inaktive
und eine nur für Public), GPO „Benutzer-Richtlinie“ an der OU Verkauf
mit `User\Registry.pol` (DWORD, REG_SZ, `**del.`, `**soft.`, leerer
Schlüssel). DOMJOIN ATPC1, KINIT test: `GPUPDATE /R` zeigt beide Seiten,
`GPUPDATE` schreibt HKLM/HKCU, vorher angelegte `Software\Policies\Stale`
sind weg, `**del.` hat gelöscht, `**soft.` gesetzt. FIREWALL zeigt acht
G-Regeln (Port-Liste als drei Regeln, Maske als /24, LA4-Regel mit
Meldung übersprungen, inaktive und Public-Regel fehlen), NC zum Wirt
auf 8000 kommt durch, PING meldet „Von der Firewall gesperrt“, NC auf
9000 gesperrt (DMESG „… (NC.EXE) gesperrt (ausgehend)“), `DELETE 1` und
`OFF` werden abgelehnt. Neustart: `FIREWALL /LOAD /Q` übernimmt die
Richtlinie aus der Registry, KINIT und GPUPDATE laufen trotz gesperrter
Vorgabe (Regeln für 88/389/445/53). Eigene Regel mit `ALLOW OUT
TELNET.EXE` bleibt bei AllowLocalPolicyMerge 1 hinter den G-Regeln,
`SAVE` schreibt nur sie; bei 0 fehlt sie. GPO abgehängt: GPUPDATE leert
HKLM\Software\Policies, Firewall wieder ab Werk, PING geht. Reine
Programmlogik (TCPIP.SYS unverändert) – kein 86Box.

### Weitere Abnehmer (10.12.2026)

GPUPDATE leert neben `Software\Policies` auch
`Software\Microsoft\Windows\CurrentVersion\Policies` beider Seiten
(Windows zählt ihn ebenfalls zu den Richtlinienschlüsseln). Gelesen wird
mit `apps/polcli.c` (`pol_dword`, `pol_str`): je eine Nachricht RQ_OPEN
(voller Pfad) und RQ_QUERYVAL über `\PIPE\REGISTRY`, Puffer auf dem
Stapel, startet keinen REGSRV (ohne Dienst keine Richtlinie – GPUPDATE
hat ihn gestartet, wenn es welche gibt). Kostet CMD 165 Byte DGROUP und
rund 0,7 KB Datei.

| Programm | Wert (wie Windows) | Wirkung |
|---|---|---|
| CMD | `HKCU\Software\Policies\Microsoft\Windows\System` DisableCMD | 2: neue Eingabeaufforderungen (START CMD, Befehlszeile der GUI, CMD in CMD) melden „Die Eingabeaufforderung wurde vom Administrator deaktiviert.“ und enden nach einer Taste; 1: dazu Stapeldateien. Die Start-Shell (`/P`, AUTOEXEC.CMD) bleibt, `CMD /C Befehl` auch (Umleitungen, Pipes, GPUPDATE) – bei 1 ohne Stapeldateien (Entscheidung des Nutzers, 10.12.2026) |
| REG | `HKCU\…\CurrentVersion\Policies\System` DisableRegistryTools (auch HKLM) | 1 sperrt REG („Die Bearbeitung der Registrierung wurde vom Administrator deaktiviert.“), 2 lässt `REG IMPORT` zu (wie `REGEDIT /S`) |
| TASKMGR, TASKMAN | `HKCU\…\CurrentVersion\Policies\System` DisableTaskMgr | TASKMGR-Fenster meldet die Sperre, im Strg+Alt+Entf-Dialog ist „Task-Manager“ grau (Neu starten/Herunterfahren bleiben, `/Q` auch); TASKMAN nur noch `/L` |
| SNTP | `HKLM\Software\Policies\Microsoft\W32Time\Parameters` Type, NtpServer | NoSync: kein Abgleich (Errorlevel 0), NT5DS: Domänencontroller aus `DOMAIN.KEY`, NTP/AllSync: erster Eintrag von NtpServer (`name,0x9 …`). Reihenfolge: Server auf der Befehlszeile, Richtlinie, `%NTPSERVER%`, pool.ntp.org |

Geprüft in QEMU gegen den Samba-Test-DC (Werte in beiden Registry.pol,
Firewall-Regel für UDP 123, kleiner NTP-Antwortgeber auf dem Wirt):
`CMD /C ECHO` läuft, `CMD /C X.CMD` bei 2 ja, bei 1 gesperrt, `CMD`
zeigt die Meldung und wartet auf die Taste; `REG QUERY` gesperrt;
`TASKMAN /L` geht, `/K` gesperrt; SNTP fragt bei NTP 10.0.2.2, bei
NT5DS dc1.atdos.test; in der GUI meldet Strg+Umschalt+Esc die Sperre,
Strg+Alt+Entf zeigt „Task-Manager“ grau. Reine Programmlogik – kein
86Box.

### Druckerverbindungen aus `Printers.xml` (11.12.2026, Wunsch des Nutzers)

Gruppenrichtlinien-Einstellungen „Drucker“ (`User\Preferences\Printers\
Printers.xml` je GPO, im selben SMBCLI-Lauf nach `%TEMP%\GPn.PRN`),
ausgewertet mit dem Parser von `Drives.xml` samt Zielgruppen:

- `<SharedPrinter>`: Pfad `\\Server\Drucker` (Variablen wie bei den
  Laufwerken), Anschluss `port="LPT1:"`–`LPT3:`. Fehlt er, nimmt
  GPUPDATE die LPT, die schon mit dem Pfad verbunden ist, sonst die
  erste freie (lokaler Drucker an LPT1: Anschluss in der GPO angeben).
  Aktionen: Erstellen (nur, wenn die LPT frei ist), Ersetzen/
  Aktualisieren (andere LPT mit demselben Pfad werden getrennt – eine
  Verbindung je Drucker wie bei Windows), Löschen (LPT mit dem Pfad
  bzw. dem Anschluss; `deleteAll="1"` trennt alle Netzdrucker). Alles
  über `NET USE LPTn … /NOSAVE` bzw. `/DELETE`.
- „Als Standard“ (`default="1"`): in
  `HKCU\Software\Microsoft\Windows NT\CurrentVersion\Windows`
  `Device` wird nur der Anschluss ersetzt, Name und Treiber (Laser,
  Farbe, PostScript aus CONTROL) bleiben – `Printers.xml` nennt keinen
  Treiber. Die GUI liest `Device` dort zuerst (`gui/ini.c`).
- `<PortPrinter>` (TCP/IP) und `<LocalPrinter>` werden mit Meldung
  übergangen (unter `/V`, `/R`); bereitgestellte Drucker der
  Druckverwaltung (msPrint-ConnectionPolicy im AD) nicht gebaut.

GPUPDATE: DGROUP F354h (mit 2 KB Stapel knapp unter 64 KB).

Geprüft in QEMU gegen den Samba-Test-DC mit zwei Druckfreigaben
(`drucker`, `farbe`, Ausgabe in Dateien) und `Printers.xml` in der GPO
„Benutzer-Richtlinie“: Aktualisieren `drucker` auf LPT2 als Standard,
Erstellen `\\%LogonServer%\farbe` ohne Anschluss (-> LPT1) mit
Gruppenfilter, ein Eintrag nur für test2 (übergangen), ein TCP/IP-
Drucker (übergangen). `NET USE` zeigt LPT1/LPT2, `Device` endet auf
`LPT2:`, `COPY … LPT2`/`LPT1` kommt byte-gleich in der jeweiligen
Freigabe an, ein zweites GPUPDATE ändert nichts. Danach (GPO im Lauf
geändert) Ersetzen auf LPT3 und Löschen von `farbe`: LPT2 und LPT1
getrennt, nur LPT3 bleibt, `Device` auf `LPT3:`. Registry.pol im selben
Lauf weiter angewendet. Reine Programmlogik – kein 86Box.

### Kein NETLOGON (Entscheidung des Nutzers, 10.12.2026)

Die Freigabe NETLOGON hatte zwei Aufgaben, beide sind abgedeckt oder
passen nicht zu AT-DOS:

- Systemrichtlinien `NTCONFIG.POL` (NT 4/Windows 95): seit Windows 2000
  durch `Registry.pol` aus SYSVOL ersetzt – das liest GPUPDATE.
- Anmeldeskripte (`scriptPath` am Konto, Skripte aus der GPO): ihre
  üblichen Aufgaben übernehmen schon `Drives.xml` und das Heimlaufwerk
  (Laufwerke), `Printers.xml` (Drucker), `Registry.pol` (Einstellungen)
  und die W32Time-Richtlinie (Uhrzeit). Die Skripte einer echten Domäne sind für Windows
  geschrieben (`.bat` mit cmd-Eigenheiten, `.vbs`, `.ps1`, KiXtart,
  `msiexec`, `reg add`) und gäben auf AT-DOS bei jeder Anmeldung Fehler;
  `.BAT` gehört hier zudem der DOS-Box.

Daher werden Anmeldeskripte nicht ausgeführt. Falls doch einmal Bedarf
entsteht (alte NT4-/Samba-NT4-Domänen), wäre der kleine Weg: LOGON
`/SCRIPT` führt nur ein eigenes `\\Domäne\NETLOGON\ATDOS\<scriptPath>.CMD`
aus, nichts für Windows; DisableCMD=1 sperrt es wie unter Windows.

## NET wie unter Windows (6.4, 22.11.2026, Wunsch des Nutzers)

Anlass: der Nutzer hat die Unterbefehle von `net` unter Windows 11
gezeigt. Abgestimmt: alles, was zu einem Arbeitsplatz passt; Server-
befehle (SHARE, SESSION, FILE, START/STOP/PAUSE/CONTINUE, COMPUTER) und
lokale Konten/Gruppen gibt es unter AT-DOS nicht (Meldung).

- `NET.EXE` ist der Verteiler (`apps/task_net.c`): ohne Argument die
  Syntax, `HELP`/`/?`, `HELPMSG` (Tabelle häufiger Nummern: 2, 3, 5, 53,
  67, 86, 1326, 2221, 2250 …), `CONFIG WORKSTATION` (COMPUTERNAME bzw.
  Name aus DHCP, DNS-Suffix, USERNAME, Karten mit MAC und Adressen aus
  NET_IFINFO, Version aus DosGetVersion, Domäne aus DOMAIN.KEY,
  USERDOMAIN/LOGONSERVER von LOGON), `STATISTICS WORKSTATION` (seit =
  jetzt − DosQTicks, Rahmen/Fehler je Karte, Zahl der UFS-Laufwerke).
- `NET TIME`: NET schickt selbst ein SMB2-NEGOTIATE (Dialekte 2.0.2–
  3.0.2, ohne Anmeldung) an Port 445 und nimmt SystemTime (FILETIME) aus
  der Antwort – 64 Bit über 16-Bit-Teilungen (`dv64`), minus 11644473600 s.
  Zeitzone über `apps/tz.c` (aus SNTP herausgelöst, POSIX-TZ, Vorgabe
  Mitteleuropa). Ohne `\\Rechner`: `/DOMAIN[:Name]` (USERDNSDOMAIN oder
  DOMAIN.KEY), sonst LOGONSERVER. `/SET` fragt wie Windows (J/N, `/Y`
  ohne Frage), rechnet die Wartezeit dazu und stellt auf die nächste
  gerade Sekunde (FAT-Uhr).
- `NET VIEW \\Rechner [/ALL]`: `SMBCLI \\Rechner --view` – IPC$, Pipe
  `srvsvc` öffnen, DCE/RPC BIND (srvsvc 3.0, NDR) und NetrShareEnum
  (Opnum 15, Ebene 1) per FSCTL_PIPE_TRANSCEIVE, weitere Bruchstücke per
  READ; Freigaben mit `$` bzw. Typ-Bit 31 nur mit /ALL; „Verwendet als“
  über UFS_INFO. Anmeldung mit Kerberos (Tickets da, Name statt Zahl),
  `/USER:[Dom\]Name` (Kennwort fragt SMBCLI), sonst Gast. Lehre: Felder
  einer RPC-PDU vorher nullen – eine Assoc-Group aus Pufferresten ergab
  BIND_NAK (Grund 0).
- `NET USER/GROUP/ACCOUNTS … /DOMAIN` startet `NET1.EXE`
  (`apps/task_net1.c`, wie net1.exe bei Windows): Ticket aus der Ablage,
  LDAP über ldapc.c (SASL GSSAPI, versiegelt), Suche mit sAMAccountType
  805306368 (Benutzer) bzw. objectClass=group, Namen in einem Segment
  sortiert. Konto: displayName, description, userAccountControl (aktiv,
  Kennwort nötig/läuft nie ab), accountExpires, pwdLastSet (+ min/maxPwdAge
  der Domäne), lastLogon/lastLogonTimestamp, Pfade, memberOf und die
  primäre Gruppe über die Domänen-SID + primaryGroupID (objectSid-Suche).
  ACCOUNTS: minPwdLength, Kennwortalter, Chronik, Sperrschwelle/-dauer/
  -fenster, forceLogoff (Zeitspannen als negative 100-ns-Werte). Nur
  lesend – Änderungen lehnt NET1 ab.

Geprüft in QEMU: gegen den Test-DC (Samba 4.19 AD) NET USER/GROUP/
ACCOUNTS mit Kerberos, NET VIEW mit Kerberos und Kennwort (mit NET USE
E: „Verwendet als E:“), NET TIME (auch /DOMAIN:, /SET /Y – Uhr danach
auf Ortszeit), CONFIG, STATISTICS, HELP, HELPMSG, Serverbefehle
abgelehnt. Der eigenständige Test-smbd startet seinen RPC-Dienst
(samba-dcerpcd) in dieser Umgebung nicht – NET VIEW dort nicht prüfbar.
NET.EXE und NET1.EXE liegen auf Setup-Diskette 3 (`HDDOS3` in build.sh),
Disketten 1 und 2 sind voll. NET1.EXE ist ein Hilfsprogramm (getrennt,
weil die Daten von LDAP/Kerberos nicht mit in das 64-KB-Datensegment von
NET passen – Windows NT hat ebenfalls NET.EXE und NET1.EXE) und liegt
seit 27.11.2026 wie die U*.EXE in `\DOS\SYSTEM` (`HDSYS3`, Wunsch des
Nutzers); NET sucht dort zuerst, dann in `\DOS` und im PATH (auch dessen
`SYSTEM\`). In QEMU geprüft: `NET USER /DOMAIN` startet NET1 von dort.

## NetBIOS über TCP/IP und gerichteter Rundruf (6.6, 21.12.2026)

`NETBIOS.EXE` (Dienst zu `VNETBIOS.SYS`, NetBIOS INT 5Ch in den
DOS-Boxen) spricht den NBT-Namensdienst auf UDP 137 – Einzelheiten in
`docs/NETBIOS-BOX.md`. Dafür nimmt `TCPIP.SYS` jetzt auch den
gerichteten Rundruf ins eigene Netz an (a.b.c.255 bei /24; vorher nur
255.255.255.255) und sendet ihn an die Rundruf-MAC statt per ARP
(`net_bcast` in `net/tcpip.c`, eingehend nur UDP wie bisher bei
255.255.255.255). So rufen Samba und Windows NetBIOS-Namen und
Browser-Ankündigungen. `CONFIG.SYS` startet den Dienst mit
`RUN=NETBIOS.EXE` (endet gleich ohne TCPIP.SYS); er trägt sich selbst
in die Firewall ein (UDP 137–138 aus dem eigenen Netz). Geprüft in
QEMU gegen Samba-nmbd.

## Härtung der Netzprogramme (6.9, 29.12.2026)

Durchsicht des Codes, geprüft in QEMU gegen OpenSSH, paramiko, Samba (auch als
DC) und Testserver mit verfälschten Antworten:

- **SSH, SFTP, SCP** (`apps/ssh.c`, `apps/sftpc.c`): Während des
  Schlüsseltauschs und vor der Anmeldung nimmt die Schicht nur noch
  Nachrichten an, die dorthin gehören. `SSHHOSTS.TXT` darf beliebig lang
  werden, neue Rechner kommen hinten an. `mget` und `scp -r` legen nur
  einfache Dateinamen an („Name nicht erlaubt“).
- **SMB** (`apps/task_smbcli.c`): Jede Antwort muss zur Anfrage gehören;
  wird signiert, gilt das auch für Meldungen wie „Ende der Datei“. Wer
  Name und Kennwort oder `-k` angibt, wird nicht mehr still als Gast
  verbunden, sondern bekommt eine Meldung; ohne Benutzer geht Gast wie
  bisher. SMB 2.x signiert als angemeldeter Benutzer jetzt immer (außer mit
  `/NOSIGN` bzw. `-m SMB2`).
- **TLS und Zertifikate** (`apps/tls.c`, `apps/pki.c`): Die Nachrichten des
  Handschlags müssen in der richtigen Reihenfolge und je einmal kommen,
  Längen werden ohne Überlauf geprüft, RSA-Schlüssel unter 1024 Bit
  abgelehnt. Nicht ausgewertet werden pathLen, Schlüsselverwendung und
  Namensbeschränkungen der Zertifikate.
- **Kerberos und LOGON** (`apps/krb5.c`, `apps/krbhost.c`): Die Prüfung des
  DC über das Rechnerkonto vergleicht jetzt auch Domäne und Benutzer im
  Ticket mit der Eingabe. Anmelden muss man sich deshalb mit dem Kontonamen
  oder `konto@domäne`, ein abweichender UPN geht nicht. Zahl der Iterationen
  4.096 bis 100.000.
- **CURL, WGET, FTP**: Bei einer Weiterleitung auf einen anderen Rechner,
  Port oder von https auf http schickt CURL `-u`, `Authorization` und
  `Cookie` nicht mit. FTP verbindet passiv immer mit der Adresse der
  Steuerverbindung.

## Durchsicht von TCPIP.SYS (6.10, 01.01.2027)

Der ganze Stapel (`net/`), der Empfangsweg von VMXNET3.SYS und die Vermittlung
im Kernel (`kernel/net.c`) auf Fehler und auf Verhalten bei kaputten Paketen
gelesen. Behoben, nur Fehler, keine neuen Funktionen:

- **Längen**: Angaben in IPv4-Köpfen, DHCPv6- und Nachbar-Optionen werden über
  den Abstand zum Ende geprüft, nicht mehr über eine 16-Bit-Summe, die
  überlaufen kann (`nd_fit`).
- **Zusammensetzen**: Widersprechen sich Bruchstücke über das Ende des
  Datagramms, wird es verworfen (`ra_max`).
- **TCP**: Ein ACK für nie Gesendetes und Daten hinter dem Fenster zählen nicht
  mehr, die Gegenseite bekommt nur ein ACK (RFC 793, RFC 5961). War das Ende
  einer Übertragung verloren und wurde nachgesendet, schickte der Stapel nach
  der Bestätigung ein zweites FIN mit falscher Nummer und hielt den Socket bis
  zum Ablauf der Wiederholungen fest (`finsent`). SACK-Angaben in einem
  teilweise schon bekannten Segment las er an der falschen Stelle.
- **Dauerlast**: Der Nachlauf nimmt höchstens einen Ring voll Rahmen je Durchgang
  und lässt dann die Programme weiterlaufen.
- **Kleineres**: PING-Antworten bleiben in einem Rahmen; DHCP-Laufzeiten unter
  60 s gelten als 60 s; BIND und CONNECT auf eine bestehende Verbindung ändern
  deren Adressen nicht mehr.

Geprüft in QEMU: eigene Gegenstelle mit gestörten Rahmen (alt gegen neu, danach
6.000 zufällige Rahmen), 12 MB vom und zum Netzlaufwerk mit VMXNET3 (64 MB) und
RTL8139 (8 MB), auch mit 1 % Verlust: alle Dateien gleich, Tempo wie vorher.
TCPIP.SYS belegt 64.760 von 65.536 Byte, mehr passt dort kaum noch hinein.

## Schreiben auf Netzlaufwerke: Warten auf das ACK (30.12.2026)

Vom Nutzer gemeldet: `COPY` von 11 MB nach N: dauerte anderthalb Minuten, der
Rückweg 15 Sekunden. `COPY` schreibt in Stücken von 4 KB, ein SMB-Auftrag sind
damit 4.212 Byte, also zwei volle Segmente und ein kurzer Rest. Den Rest hielt
Nagle zurück, bis alles davor bestätigt war; Linux bestätigt ein einzelnes
kurzes Segment aber erst nach rund 40 ms. Das kostete je 4 KB einmal 42 ms und
war in allen Fassungen so.

Jetzt gilt Nagle in der Fassung von Minshall (wie bei Linux): Ein kurzes
Segment wartet nur, wenn schon eines unterwegs ist (`snd_sml`). Stücke, die
mitten in einem `NET_SEND` anfallen, weil der Sendering (4 KB) voll ist,
zählen dabei nicht (`more`). Kleine Schreibaufrufe (Telnet, SSH) werden weiter
gebündelt.

Gemessen in 86Box am eigenen Samba-Server mit Signatur: P3B-F mit RTL8139,
12 MB schreiben 148 -> 17 s, lesen unverändert 18 s; 386DX/40 mit 4 MB und
NE2000, 1 MB schreiben 30 -> 18 s. Auf dem 286 (5.8.1, 500 KB)
unverändert 69 s, dort bestimmt die CPU das Tempo; in QEMU schreibt die 5.8.1
1,5 MB in 2,7 statt 19 s. In QEMU SFTP und SCP
gleich schnell, dazu 3 % verlorene Rahmen; alle Dateien gleich.

## Lesen von Netzlaufwerken: Fenster und Vorauslesen (6.10, 31.12.2026)

Gemeldet: 193 MB vom Netzlaufwerk zu kopieren dauert Minuten, ein Mac braucht am
selben Server Sekunden. Das TCP-Fenster war 4 KB groß, und jeder Auftrag wartete
auf den vorigen: je Laufzeit im Netz kamen höchstens 4 KB an. Am Kabel fällt das
wenig auf, bei 2 ms (WLAN) sind es 0,6 MB/s, gleich wie schnell die Leitung ist.

- **TCPIP.SYS** (`net/sock.h`, `net/tcp.h`): Eine Verbindung, über die mehr als
  32 KB gelaufen sind, tauscht ihren leeren 4-KB-Ring gegen ein eigenes
  64-KB-Segment (`big_get`: 48 KB Empfang, 16 KB Senden; höchstens sechs, nur ab
  4 MB verfügbarem Speicher, danach weiterverwendet). Das gilt für jedes Programm,
  auch WGET, FTP und SFTP. Der Rahmenring hat 42 statt 16 Plätze (ab 8 MB frei).
- **Lücken**: Segmente hinter einem verlorenen bleiben im Ring stehen (ein
  zusammenhängendes Stück, `oo_s`/`oo_e`), vorher kam alles noch einmal. Jede
  Lücke halbiert das gemeldete Fenster (`wmax`, wächst langsam wieder): Karten mit
  kleinem Puffer (NE2000) bekommen so keine Schübe, die sie nicht fassen.
- **Kernel** (`kernel/ufs.c`, `struct ufs_ra`): Wer fortlaufend in kleinen Stücken
  liest (COPY 4 KB), löst einen vollen Auftrag von 16 KB aus, den Rest gibt es ohne
  Taskwechsel. Nur für genau die nächste Stelle, höchstens 1 s, und nur, bis ein
  anderer Auftrag auf dem Laufwerk kommt.
- **SMBCLI --serve** (`ra_read`, `ra_more`): schickt bei fortlaufendem Lesen bis zu
  drei READ voraus, soweit die Credits des Servers reichen. Antworten außer der
  Reihe werden über die MessageId zugeordnet. Schreiben, Sperren, Schließen und
  Umbenennen verwerfen alles, ebenso ein Alter über 2 s.
- **E1000.SYS** (`chip/e1000.h`): 24 statt 8 Empfangspuffer.

| Aufbau | vorher | jetzt |
|---|---|---|
| QEMU, E1000, 20 MB, ohne Laufzeit | 10,1 s | 5,0 s |
| QEMU, E1000, 20 MB, 2 ms Laufzeit | 33,7–36 s (0,6 MB/s) | 4,5 s (4,5 MB/s) |
| QEMU, E1000, 20 MB, 5 ms Laufzeit | nicht gemessen | 6,0 s |
| QEMU, E1000, 20 MB, 1 % Verlust je Richtung, 1 ms | 0,14 MB/s | 0,68 MB/s |
| 86Box P3B-F 233 MHz, RTL8139, 3 MB, ohne Laufzeit | 3,4 s | 1,4 s |
| 86Box 386DX/40, 4 MB, NE2000, 1 MB, ohne Laufzeit | 20,6 s | 14,7 s |

Gemessen am Mitschnitt auf dem Wirt (QEMU ohne KVM), COPY von N: nach C: gegen
Samba, jede Kopie Byte für Byte gleich. Dazu in QEMU: verschlüsselte Freigabe,
WGET, Kopie von N: nach N:, Abbruch der TCP-Verbindung mitten im Kopieren
(verbindet neu, Datei gleich). Die Änderung in `E1000.SYS` ist nur in QEMU
geprüft (86Box hat keine solche Karte), VMware selbst noch nicht.

Schreiben: nächster Abschnitt; große Fenster ab 16 MB: der übernächste.

## Schreiben auf Netzlaufwerke: Schreiben voraus (6.10, 01.01.2027)

COPY schreibt 4 KB je Aufruf, und jedes Stück wartete auf die Antwort des
Servers. Jetzt nimmt der Dienst (`SMBCLI --serve`) die Daten an, antwortet
sofort und sammelt sie zu WRITE von 16 KB, von denen bis zu drei unterwegs sind
(`w_put`, `w_push`, `w_reap`).

- **Nichts geht still verloren**: Die Daten bleiben im Dienst, bis der Server sie
  bestätigt hat, und gehen nach einem Abbruch der Verbindung noch einmal hinaus.
  Einen Fehler des Servers merkt sich das Handle (`werr`) und meldet ihn beim
  nächsten `DosWrite`, `DosBufReset` oder `DosClose`. Wer das Ergebnis von
  `DosClose` nicht ansieht, bekommt wie bei Platten die Zeile am Bildschirm und
  die Meldung der Oberfläche (`werr_net` in `kernel/werr.c`).
- **Aufträge** (`include/fapi_abi.h`): `UFSOP_SYNC` schreibt alles und wartet, der
  Kernel schickt ihn bei `DosBufReset`. `UFS_LAZY` in der Antwort auf WRITE:
  angenommen, noch nicht geschrieben. `UFS_LOST` in der Antwort auf CLOSE:
  Angenommenes ist verloren. Ein Dienst ohne diese Bits arbeitet wie bisher.
- **„Datenträger voll“** soll das Programm weiter sofort erfahren: Der Dienst
  fragt den freien Platz ab und schreibt unter 2 MB Rest wieder einzeln. Meldet
  der Server einen falschen Platz, kommt der Fehler spätestens beim Schließen.
- **Nur ohne fremde Schreiber**: nicht für Dateien, in die auch ein anderer
  Rechner schreiben darf (Freigabemodus beim Öffnen), nicht für Drucker.
- Vor jedem anderen Auftrag des Laufwerks wird alles geschrieben, nach 1 s Ruhe
  auch von selbst.
- COPY meldet jetzt jeden Fehler von `DosBufReset` und `DosClose`, auch „voll“,
  und löscht die halbe Kopie; DOS-Programme bekommen ihn beim Schließen.

| Aufbau (COPY von C: nach N:) | vorher | jetzt |
|---|---|---|
| QEMU, E1000, 20 MB, 2 ms Laufzeit | 24,0 s (0,86 MB/s) | 10,6 s (1,9 MB/s) |
| QEMU, E1000, 20 MB, ohne Laufzeit | nicht gemessen | 10,0 s |
| QEMU, E1000, 3 MB, 1 % Verlust je Richtung, 0,5 ms | 8,4 s | 2,2 s |
| 86Box P3B-F 233 MHz, RTL8139, 3 MB, ohne Laufzeit | 2,6 s | 1,5 s |
| 86Box 386DX/40, 4 MB, NE2000, 1 MB, ohne Laufzeit | 15,5 s | 14,7 s |

Gemessen wie oben (je ein Lauf), jede Kopie Byte für Byte gleich. Dazu in QEMU:
Server voll in drei Fällen (sofort, mitten in der Datei bei falsch gemeldetem
Platz, erst beim Schließen) und Server plötzlich weg – jedes Mal Fehler statt
„1 Datei(en) kopiert“; dreimal die Verbindung mitten im Kopieren getrennt,
verschlüsselte Freigabe, XCOPY mit 168 Dateien, MOVE, `>` und `>>`, COPY von N:
nach N: und aus der DOS-Box – alles gleich.

## Netzlaufwerke an schnellen Leitungen (6.10, 01.01.2027)

Vorbild Linux: Dort liest SMB3 bis zu 4 MB je Auftrag, und das Empfangsfenster
wächst von 128 KB bis 32 MB. Übernommen ist das Verfahren in einer Größe, die zum
16-Bit-System passt, und nur, wo der Speicher da ist.

- **Fensterskalierung** (RFC 7323, `snd_win`, `opt_ws` in `net/tcp.h`): ab 16 MB
  verfügbarem Speicher (`HU_KB`) bietet TCPIP.SYS den Faktor 8 an. Lehnt die
  Gegenseite ab, bleibt es bei höchstens 64 KB.
- **Große Ringe** (`hu_get` in `net/sock.h`): bis zu vier Verbindungen zugleich bekommen
  256 KB Empfang und 128 KB Senden aus 64-KB-Segmenten, weitere wie bisher 48 und
  16 KB. Der Sendering wird auch getauscht, wenn noch Daten darin warten
  (`tx_grow`); bei fortlaufendem Senden wird er nie leer.
- **Zwölf statt drei Aufträge** zu 16 KB unterwegs, lesend und schreibend
  (`RA_N`, `ra_max` in `SMBCLI`), ab 32 MB Arbeitsspeicher.
- **Weniger Arbeit je Paket**: Prüfsumme und Kopieren mit 32-Bit-Befehlen
  (`sum16`, `move4`; ohne `CPU386` 16 Bit). ACKs erst am Ende eines Schubs oder
  nach 14 Segmenten (`tcp_acks`).
- **Rahmenring** 80 Plätze (38 + 42) ab 16 MB, 38 ab 8 MB, darunter 16. Die vier
  auf ARP wartenden Rahmen liegen dahinter statt im Datensegment des Treibers,
  das sonst über 64 KB gewachsen wäre.
- **E1000.SYS**: 48 Empfangspuffer ab 16 MB, sonst 24; freie Plätze meldet der
  Treiber zu acht, und die Karte unterbricht höchstens 10.000-mal je Sekunde. In
  einer VM kostet jeder Registerzugriff mehr als das Kopieren des Pakets.

| QEMU ohne KVM, E1000, 20 MB, 128 MB RAM | lesen vorher | lesen jetzt | schreiben jetzt |
|---|---|---|---|
| ohne Laufzeit | 5,0 s | 4,8 s | 6,9 s |
| 4 ms Laufzeit | nicht gemessen | 5,0 s | 6,7 s |
| 20 ms Laufzeit | 18,7 s | 6,2 s | 7,1 s |

Die Laufzeit spielt kaum noch eine Rolle. Was hier bleibt, ist Rechenzeit, zum größten
Teil die Signatur der SMB-Pakete (AES-CMAC in `SMBCLI`), und das Schreiben auf die
Platte in Stücken von 8 KB (seit 01.01.2027 mit den Treibern der VMs und IDE 32 KB,
`docs/OPTIMIERUNG.md` „Plattenaufträge über 8 KB“).

Geprüft in QEMU, Dateien jeweils Byte für Byte gleich: 1 % Verlust, sieben
Abbrüche der Verbindung auf einer verschlüsselten Freigabe, Server voll (auch mit
falsch gemeldetem Platz), Server endgültig weg (COPY meldet keinen Erfolg, die Zeile „Schreibfehler“
erscheint), 4, 12, 16, 64 und 128 MB RAM, RTL8139, PCnet, 82574L, eingehende
Verbindung mit Skalierung. 86Box: P3B-F mit RTL8139, 3 MB lesen und schreiben je
1,5 s; 386DX/40 mit 4 MB und NE2000, 1 MB je 14,5 s, beides wie vorher.

### Im WLAN: Schübe und Verluste

In VMware Fusion auf einem Rechner im WLAN (gemessen am 01.01.2027, E1000, 3 GB RAM,
Server mit SMB 3.1.1 und Signatur) brachte das 6 bis 10 MB/s, obwohl der Prozessor
nur halb belegt war. Ursachen und Abhilfe:

- **Der Rahmenring lief über.** Ein WLAN liefert nach einer Pause ein ganzes Fenster
  in einem Schub, 80 Plätze (120 KB) reichen dafür nicht. Jede Lücke halbierte danach
  unser Fenster und das Überlastfenster des Servers. Jetzt 374 Plätze ab 64 MB
  freiem Speicher (`HU2_KB`; seit Build 3569 752, „Im WLAN“ unten), 206 ab 32 MB, 80 ab 16 MB (`SLOTS1`, `SLOTSN`, `NSEG`
  in `net/tcpip.c`). Länge und Karte stehen hinten im Platz. `E1000.SYS` hält
  dazu bis 120 Puffer bereit.
- **SACK** (RFC 2018, `struct oo`, `oo_add`, `so_in`, `so_skip` in `net/tcp.h`): Der
  Empfänger merkt sich bis zu vier Stücke hinter Lücken und nennt sie, die
  Gegenseite sendet nur das Fehlende nach. Beim Senden überspringt AT-DOS, was die
  Gegenseite schon hat, und verkleinert das Überlastfenster nur einmal je Fenster
  auf 5/8. Mit SACK und großen Ringen bleibt das Empfangsfenster nach einer Lücke so
  groß, wie es war.
- **Zu wenig unterwegs**: bei 10 bis 20 ms Laufzeit sind zwölf Aufträge (192 KB) je
  Laufzeit höchstens 10 bis 19 MB/s. Jetzt ab 64 MB Speicher für die erste große
  Verbindung 60 Aufträge, 1 MB Empfangs- und 512 KB Sendering (`RA_N`, `WB_N`, `HU_N`,
  `HU_M`; Maßstab `RWS` 5; bis Build 3552 die Hälfte). Drei weitere Verbindungen
  bekommen 256 und 128 KB (`NHUGE`, vorher nur eine), und Kernelsegmente gab es damit 96
  statt 64 (`NKSEG`, inzwischen 160): Waren sie aufgebraucht, blieb ein drittes Netzlaufwerk bei 4 KB
  Puffer und brauchte Minuten für 193 MB, und Programme starteten nicht mehr. Liegt ein
  Stück lange, bevor es gebraucht wird (Filme lesen langsam), liest `SMBCLI` weniger
  weit voraus (`ra_cap`), sonst würde es nach 2 s (`RA_OLD`) verworfen.
- **Ring wächst auch voll** (`rx_grow` in `net/tcp.h`): Der Empfangsring wurde nur
  gegen einen größeren getauscht, wenn er gerade leer war. Mit Vorauslesen ist er das
  nie, wenn das Netz schneller liefert, als jemand liest. Jetzt ziehen die Daten mit um,
  auch die Stücke hinter Lücken, die per SACK schon zugesagt sind.
- **Mehrere Lesestellen** (`rs[RA_S]` in `apps/task_smbcli.c`): Vorausgelesen wird an
  bis zu vier Stellen zugleich, auch in einer Datei (Filme lesen Bild, Ton und
  Verzeichnis an verschiedenen Orten) und über kleine Lücken hinweg. Stellen, die ein
  Viertel Sekunde niemand mehr liest, geben ihre Plätze ab.
- **Neben einem Programm, das rechnet**, fiel das Lesen auf 0,75 MB/s, ein
  16-KB-Block je Zeittakt (Filme über 4 GB mit Dekoder). `SMBCLI` war beim nächsten
  Auftrag noch mit dem Vorauslesen beschäftigt, also nicht „geweckt“, und die CPU bekam
  das rechnende Programm. Wer auf einen Dienst wartet, lässt ihn jetzt als Nächsten laufen
  (`rq_go` in `kernel/ufs.c`, `run_pref`).

Gemessen in QEMU (10 ms Laufzeit, Datei mit 90 GB, 6 MB je Zeile; „mit Last“ = daneben
rechnet ein Programm ohne Pause):

| Zugriff | vorher | jetzt | vorher mit Last | jetzt mit Last |
|---|---|---|---|---|
| fortlaufend, über 4 GB | 10 MB/s | 9 MB/s | 0,75 MB/s | 6–8 MB/s |
| jeder vierte Block woanders | 1,0–1,3 MB/s | 2,3 MB/s | 0,38 MB/s | 1,5 MB/s |

Drei Netzlaufwerke zugleich (signiert, verschlüsselt, signiert), auch mit 0,3 % Verlust:
Empfangspuffer 512, 256 und 256 KB, alle Kopien gleich. In 86Box geprüft: P3B-F mit
RTL8139 (3 MB in 1,2 bis 1,4 s), 386DX/40 mit NE2000 (1 MB in 14 s).

In VMware Fusion (Build 3550, 01.01.2027, 193 MB, unsigniert): schreiben 13,2 bis 13,9 s, lesen 8,7
bis 9,6 s (Build 3545: 16,3 s), lesen auf die Platte 13,7 statt 17,4 s. Das dritte von drei Laufwerken
schreibt in 12,5 und liest in 8,2 s statt 226 und 388 s. Ein UHD-Film mit 84 GB liest mit 4,5 MB/s. Last auf
allen drei Laufwerken zugleich und signierte Laufwerke sind dort noch nicht gemessen.

Größen über 4 GB: Ein Verzeichniseintrag nennt höchstens FFFFFFFFh. `DIR` öffnet solche
Dateien kurz und fragt mit `DosSetFilePtrL` nach der echten Größe, auch für die Summe.
FM und der Datei-Manager der Oberfläche zeigen „> 4 GB“.
- **Systemzeit am Kabel** (in VMware Fusion 90 % CPU bei 10 MB/s Schreiben, ohne einen
  einzigen Verlust): nicht die Leitung bremste, sondern die Zahl der Übergänge. Gezählt
  in QEMU, 20 MB zum Server: 15.200 Meldungen an die Karte, eine je Rahmen; 5.600
  Interrupts mit je drei Registerzugriffen; 13.400 Zugriffe auf den Zeitgeber für den
  Zufallsvorrat. Dagegen:
  - `NF_CORK`/`NC_CORK` (`include/net.h`): `TCPIP.SYS` lässt die Karte sammeln und gibt
    frei, bevor es wartet oder zurückkehrt (`tx_cork`, `tx_uncork`); `E1000.SYS` meldet bis
    16 Rahmen auf einmal und hat 64 statt 8 Sendepuffer.
  - `E1000.SYS` höchstens 4.000 statt 10.000 Interrupts je Sekunde, ohne Maskieren je
    Interrupt (`inl`), denn die Hülle holt alles schon in der Interruptroutine ab.
  - Der Zufallsvorrat liest den Zeitgeber nach den ersten 1.024 Interrupts nur noch
    einmal je Takt (`irq_common` in `kernel/start.asm`).
  - `COPY`, `XCOPY`, `MOVE`, FM und der Datei-Manager kopieren nach den ersten 4 KB in
    Stücken zu 16 KB, also mit einem Viertel der Aufträge an `SMBCLI`. Die übrigen
    Werkzeuge bleiben bei 4 KB (Platz auf den Disketten, `COPY_GROSS` in `apps/util.c`).

  In QEMU ohne KVM, ohne Laufzeit: 20 MB schreiben 1,9 statt 3,2 s, Meldungen an die
  Karte auf ein Viertel, Zeitgeber auf ein Zehntel; 64 MB lesen bei 10 ms Laufzeit 4,5 statt
  5,8 s. Mit 0,3 % Verlust unverändert. In 86Box P3B-F mit RTL8139 und 386DX/40 mit NE2000
  wie vorher.

  In VMware Fusion am Gigabit-Kabel (193 MB, unsigniert, je drei Läufe, CPU-Anteil dahinter):

  | | Build 3550 | Build 3554 |
  |---|---|---|
  | schreiben | 18,3–19,0 s, 88–90 % | 7,4–7,5 s (26 MB/s), 86–89 % |
  | lesen nach NUL | 7,0–7,4 s, 85–93 % | 5,3 s (37 MB/s), 85–94 % |
  | lesen auf die Platte | 14,5–17,8 s, 83–85 % | 9,0–9,2 s (21 MB/s), 68–71 % |
  | Platte nach NUL (ein Lauf) | 6,0 s, 41 % | 2,4 s (82 MB/s), 38 % |

  Lesen auf die Platte wartet jetzt vermutlich auf die Platte: rechnerisch ein Interrupt
  je 8 KB (höchstens 16 Sektoren je Auftrag).

  Im WLAN (Build 3558, derselbe Netzstand, sonst wie oben):

  | | Build 3550 | Build 3558 |
  |---|---|---|
  | schreiben | 12,5–13,9 s | 6,1–6,4 s (31 MB/s), 77–82 % |
  | lesen nach NUL | 8,2–9,6 s | 7,2–8,3 s (23–27 MB/s), 11–14 % |
  | lesen auf die Platte | 13,7 s | 7,8–8,2 s (24 MB/s), 72–79 % |

  Beim Lesen wartete AT-DOS dort auf das Netz. Mehr Vorauslesen half nicht: Der
  Rahmenring in `TCPIP.SYS` hatte 542 Plätze, ein Fenster von 1 MB sind aber 718 Rahmen.
  Kam es in einem Schub, gingen Rahmen verloren (`RxRingDrops` und `TCPOFOQueue` in
  `P:\NET\NETSTAT`, in Fusion 18 und 1.105 je 193 MB), und der Server sendete danach
  langsamer. Jetzt ab 64 MB freiem Speicher 752 Plätze (`NSEG` 17, 320 KB mehr). Wer das
  Fenster (`HU_N`) vergrößert, muss `NSEG` mitziehen. In QEMU bei 40 ms Laufzeit ohne
  Verluste statt mit 188, 64 MB in 6,2 statt 6,8 s. In Fusion mit Build 3569 (WLAN, drei
  Läufe) ebenfalls keine Verluste mehr, das Tempo blieb aber innerhalb der Streuung gleich:
  193 MB nach NUL in 5,6–6,1 s (32–34 MB/s, CPU 15–22 %; Build 3566 5,8–6,1 s), auf die
  Platte 7,2–8,0 s, schreiben 5,1 s. Die Verluste waren dort also nicht die Bremse. Der
  Server antwortet der VM unter Last in 23 ms, dem Mac selbst in 4 ms: Die übrige
  Wartezeit entsteht vermutlich zwischen Mac und VM.

  `rtt` in `P:\NET\TCPINFO` zählt in Takten zu 10 ms; alles unter einem Takt zeigt es
  als 18. Signierte Laufwerke sind noch nicht gemessen.
- **VMXNET3** (`VMXNET3.SYS`, Kern `drivers/chip/vmxnet3.h`, 01.01.2027): die Karte, die
  VMware nur für VMs gebaut hat. Statt nachgebildeter Register gibt es Ringe im
  Speicher; im Betrieb bleiben je Interrupt zwei Registerzugriffe und je gesammeltem
  Senden höchstens einer (`txThreshold`: sieht der Wirt ohnehin nach, auch der nicht).
  Empfangsring 512 Plätze mit 20, 60, 180 oder 500 Puffern zu 1.536 Byte nach freiem Speicher
  (ab 16, 64 und 128 MB), Senden 8 oder 64. Keine Prüfsummen durch die Karte, kein LRO. `NC_LINK`
  nennt ab 10 Gbit 255. Geprüft in QEMU 8.2 ohne KVM mit SMB 3.1.1 (64 MB lesen, 20 MB hin und
  zurück, Byte für Byte gleich): 4, 16, 64 MB und 3 GB RAM, 10 ms Laufzeit, 0,3 % Verlust,
  geteilter Interrupt neben drei PCI-Karten, `/NOIRQ`, entladen und neu laden, SETUP trägt
  sie ein. Gegen `E1000.SYS` 64 MB lesen 3,9 statt 4,5 s, 20 MB schreiben 1,5 statt 1,7 s. 86Box
  hat die Karte nicht. In VMware Fusion (Build 3578, WLAN, 193 MB, unsigniert) auf Anhieb
  erkannt: schreiben 4,0–4,8 s, lesen nach NUL 6,5–7,5 s (`E1000.SYS` 6,0–6,1 s), nach C:
  7,2–7,3 s. Dabei gingen je Lesen 12 bis 18 Rahmen verloren (`TCPOFOQueue` 1.242–1.603):
  Der Wirt legt einen Schub auf einmal ab, und es gab nur 184 Puffer. Seitdem 500 (480 KB mehr
  ab 128 MB freiem Speicher). In QEMU mit Ankunft in Schüben von 10 ms nachgestellt: 64 MB
  zweimal und 20 MB lesen vorher 301 verlorene Rahmen, jetzt 0, das zweite Lesen 3,6 statt
  4,4 s; 4, 24 und 96 MB RAM ohne Verluste. In Fusion waren die Verluste damit weg (Build
  3580), das Tempo aber auch: lesen 15–22 s, schreiben 41–44 s. Die acht zusätzlichen Puffer-
  stücke belegen je ein Kernelsegment, und in einer VM mit vielen Treibern waren die 96
  Plätze damit aufgebraucht: Für die großen Ringe blieb nichts, die Verbindung lief mit
  48 KB Fenster und 16 KB Sendepuffer. In QEMU nachgestellt (alle Plätze belegt: 64 MB lesen
  9,3 statt 4,4 s, `rcvbuf` 49.152 statt 1.048.576). Jetzt 160 Plätze (`NKSEG`), mit derselben
  Belegung bleiben 54 frei. Nachsehen: `P:\KSEG` (letzte Zeile „frei“) und `rcvbuf` in
  `P:\NET\TCPINFO`. In Fusion bestätigt: Build 3580 hatte 0 von 96 frei, Build 3582 60 von
  160. Damit (WLAN, 193 MB) lesen nach NUL 5,5–5,7 s (CPU 20–24 %), nach C: 7,2 s, schreiben
  5,5–6,2 s (CPU 52–66 %), Dateien gleich. Lesen also wie `E1000.SYS`, Schreiben langsamer
  als damit (4,2 s).
  Offen, für die 6.10 zurückgestellt: beim Lesen gehen je Lauf noch 1 bis 19 Rahmen ohne
  Puffer verloren (`drop`), beim Schreiben gibt es 20 bis 1.393 Wiederholungen, mit
  `E1000.SYS` keine. Die Ursache ist nicht untersucht, das WLAN nicht ausgeschlossen. Rahmen, für die die
  Karte keinen Puffer hatte, zählt `P:\NET\DEV` jetzt wie Linux unter `drop` statt `errs`
  (alle Treiber auf `nethull.h`).
- **Signatur und Verschlüsselung**: `apps/crypt386.asm` nimmt AES-NI und PCLMULQDQ,
  wenn die CPU sie hat (`docs/KERNEL.md`). Davor ging ein Drittel der Zeit in AES.
  Seit dem 01.01.2027 rechnet `SMBCLI` AES-GCM und AES-GMAC damit in ganzen Puffern statt
  Block für Block aus C (`GCM_BULK`: `ghashni`, `aesni_ctr`; eigene Objekte `cryptog.o` und
  `crypt38g.o`, die übrigen Programme bleiben gleich groß). QEMU ohne KVM, `VMXNET3.SYS`,
  64 MB lesen: verschlüsselt 4,3 statt 5,6 s, 20 MB schreiben 1,7 statt 2,1 s. Signiert mit
  AES-CMAC (das Samba 4.19 aus Ubuntu kann kein GMAC) unverändert 3,9 s, ohne Signatur
  3,1 s: CMAC ist eine Kette und lief schon am Stück. Ohne AES-NI (Pentium III) 7,7 s
  signiert, 20 s verschlüsselt, auch das wie vorher. Prüfwerte gegen OpenSSL:
  `tests/netz/gcmtest.c` und `.py` (GCM und GMAC, 128 und 256 Bit, 0 bis 16.400 Byte),
  mit und ohne AES-NI; GMAC gegen einen Server nicht erneut geprüft.
- **Zugriffe auf die Karte**: Jeder Registerzugriff verlässt die VM (rund 30 µs).
  ACKs gehen bei großen Ringen nach 44 statt 14 Segmenten heraus, freie Plätze meldet
  `E1000.SYS` erst nach einem Viertel des Rings.

Gemessen in QEMU ohne KVM, 256 MB RAM, 12 ms Laufzeit, Pakete in Schüben alle 8 ms,
Server mit Cubic, Zeiten je Befehl aus `P:\UPTIME`:

| | vorher | jetzt |
|---|---|---|
| 64 MB lesen nach NUL | 18,6 s | 5,4 s |
| dasselbe, 1 % Verlust (Server mit BBR) | 210 s | 11,3 s |
| 20 MB auf die Platte | 11,8 s | 2,5 s |
| 20 MB zum Server | 5,2 s | 3,2 s |
| dasselbe, 1 % Verlust | 31,6 s | 11,7 s |
| verschlüsselte Freigabe, 20 MB lesen / schreiben | 10,3 / 8,5 s | 2,7 / 3,3 s |
| dasselbe ohne AES-NI (Pentium III) | nicht gemessen | 6,9 / 7,6 s |

Ein Verlust drosselt weiterhin auch den Server, das ist bei Linux nicht anders:
20 MB lesen dauern mit 1 % Verlust und Cubic 23 s (vorher 67 s).

Geprüft: QEMU mit 4, 8, 16, 32, 64, 100, 256 MB und 3 GB RAM, E1000 und RTL8139, mit
und ohne AES-NI, mit Verlust, Dateien jeweils Byte für Byte gleich; TLS (`WGET`) mit
AES-NI, auf Pentium III und 486. 86Box: P3B-F mit RTL8139 (3 MB lesen 1,3 s,
schreiben 1,4 s) und 386DX/40 mit 4 MB und NE2000 (1 MB in 14 s). Die Werte aus VMware
mit dieser Fassung stehen noch aus.

Nachsehen lässt sich das mit `SET PROCFS=P:` in `P:\NET\TCPINFO` (Fenster, Puffer,
Wiederholungen je Verbindung), `P:\NET\SNMP`, `P:\NET\NETSTAT` und
`P:\FS\CIFS\STATS`.

Dabei behoben: Die Startmeldung der Netzkartentreiber passte mit `/NOIRQ` nicht in
ihren Puffer (`line` in `nethull.h`, `nethullp.h`, `rtl8139.c`, `e100.c`) und
überschrieb, was dahinter lag.

### Dateien über 4 GB

Dateien auf Netzlaufwerken liest AT-DOS auch jenseits von 4 GB (Filme). Programme
setzen die Stelle mit `DosSetFilePtrL` (`FAPI_SEEKL`, 78h, `docs/FAPI-REFERENZ.md`);
`DosRead` liest über die Grenze hinweg weiter, `DosSeek` bleibt wie es war. Nur
lesend: Schreiben endet an der 4-GB-Grenze (`FAPI_ERR_FULL`), und alle anderen
Dateisysteme lehnen Stellen ab 4 GB ab.

Den oberen Teil der Stelle hält `posh` in der Dateitabelle (`kernel/oflist.c`:
`of_read`, `of_seek`). Im Auftrag an den Dienst steht er bei UFSOP_READ in `n`, die
Größe kommt bei UFSOP_OPEN in `pos` (unten) und `n` (oben) zurück. Ein Lauf des
Vorauslesens in `SMBCLI` hat ein festes oberes Wort und beginnt an der Grenze neu.

Prüfen: `tests/sdk/seektest.py` legt eine dünn belegte Datei an, in der je acht
Byte ihre eigene Stelle nennen, `SEEKTEST Datei [MB]` (`tests/sdk/seektest.c`)
liest und vergleicht. Geprüft am 01.01.2027 mit 80 GB an Samba in QEMU (64, 32 und
4 MB RAM, verschlüsselte Freigabe, 1 % Verlust, zwei Abbrüche der Verbindung) und
in 86Box auf dem P3B-F mit RTL8139, 69 Prüfungen ohne Fehler. Am Stück in Stücken
von 16 KB: 7,6 MB/s in QEMU ohne KVM bei 2 ms Laufzeit, 2,2 MB/s auf dem P3B-F. Der
386DX/40 mit 4 MB und NE2000 kopiert so schnell wie vorher (1 MB in 14 s).

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- Netzdrucker (beauftragt vom Nutzer, 23.11.2026, Punkt 7): `NET USE
  LPT1: \\server\drucker` -> NET startet `SMBCLI --serve LPT1:`, das per
  UFS_REG einen Platz mit drive = `UFS_LPT` (80h) + n anmeldet (ufs.c:
  kein Laufwerk/Blockgerät). kernel.c: dev_open nimmt LPTn auch ohne
  Anschluss, wenn `ufs_lpt(n)`; lpt_write -> `ufs_lpt_write(n, k + 1, …)`
  (UFSOP_WRITE, h = Eintrag der Dateitabelle + 1, mehrere Handles warten
  über `lpt_slot`), of_release -> `ufs_lpt_close` (UFSOP_CLOSE). SMBCLI:
  je Handle ein Auftrag (CREATE „AT-DOS“ auf der Druckfreigabe, schreiben,
  CLOSE = drucken), anderes Handle beendet den laufenden; neu `UFS_GETT`
  (wartet höchstens rq.n s -> `UFSOP_IDLE`), damit endet ein Auftrag nach
  15 s ohne Daten (`PTMO`; DOS-Boxen halten LPTn offen, wie NT). Lehre:
  c_open benutzt BODY – die Daten des ersten WRITE vorher retten (hseg
  WOFF), sonst stand „A T - D O S“ am Anfang jedes Auftrags. NET: `ldrv`
  versteht LPT1–3/PRN, NETUSE.LST merkt „LPT1: …“. Test-Samba mit
  Druckfreigabe: /etc/samba/smb.conf = Kopie von /tmp/sbprn/smb.conf
  (Spool/Zustand unter /tmp/sbprn – /tmp/claude-0 ist 700, der Benutzer
  test kommt dort nicht hin; samba-dcerpcd liest nur /etc/samba), ohne
  valid users/force user in [drucker], Ausgabe /tmp/sbprn/out; Test
  /tmp/claude-0/prn/run.sh. Geprüft: QEMU und 86Box 386DX/40 (NE2000):
  COPY CONFIG.SYS LPT1 byte-gleich, ECHO > PRN, zwei INT-17h-Läufe aus der
  Box in einem Auftrag (Ende nach 15 s), DIR > PRN, NET USE /D. Erstes
  Codesegment danach 65.471 Byte (49 frei!).

- **Netzwerkdrucker über TCP/IP** (6.9, Wunsch des Nutzers, 27.12.2026):
  `NET USE LPTn: tcp://…|lpr://…|ipp://…` startet `LPR --serve LPTn: Ziel`
  losgelöst; der Dienst meldet sich über denselben Platz `UFS_LPT` + n wie
  SMBCLI, der Kernel blieb unverändert. Der Drucker darf beim Verbinden aus
  sein, nur sein Name muss sich auflösen lassen. Ein Auftrag endet beim
  Schließen bzw. nach 15 s ohne Daten (DOS-Programme); einzelne Zeichen
  aus der Box werden gesammelt. **tcp** und **ipp** senden gleich weiter:
  ist der Drucker aus, bekommt das Programm „nicht bereit“, PRINT versucht
  es alle 5 s neu. **lpr** (RFC 1179) muss die Länge vorher nennen: der
  Auftrag liegt bis zum Ende in `\DOS\SYSTEM\SPOOL\LPRn.TMP`, das Programm
  ist sofort fertig, und der Dienst versucht es alle 15 s, bis er
  angenommen ist – auch nach einem Neustart. Bei roh über 9100 gibt es keine
  Bestätigung, erst LPD und IPP sagen, ob der Auftrag angenommen ist. IPP
  ohne TLS und Anmeldung, mit `application/octet-stream` (der Drucker
  erkennt die Sprache selbst). IPv6-Adressen in `[ ]`, nicht für ipp. Der
  Dienst antwortet dem Kernel immer in unter 30 s (`TMO` in ufs.c), sonst
  käme Gedrucktes doppelt. Kein mDNS, die Drucker im Netz sucht er nicht.
  Dabei behoben: `NETUSE.LST` merkte sich Netzdrucker (auch
  `\\Rechner\Drucker`) als „LPT:“ ohne Nummer, `NET USE /RESTORE` stellte
  sie deshalb nie wieder her (auch in 6.8 und auf `5.x`).
  Geprüft in QEMU (RTL8139) gegen nachgebildete Druckserver für alle drei
  Wege: 60.000 Byte gleich mit LPR und COPY, PRINT, DOS-Box, falsche
  Schlange, Server aus und wieder an (PRINT und lpr drucken nach, lpr auch
  nach einem Neustart mit `NET USE /RESTORE`),
  `/DELETE`. An einem echten Drucker noch nicht gelaufen. Reine
  Programmlogik, deshalb nicht in 86Box.

- TRACERT/ARP/ROUTE/WHOIS/CURL (Wunsch des Nutzers, 23.11.2026; Setup-
  Diskette 3): TRACERT über NET_PING mit ttl_out (Typ 11 = Router),
  PTR über dnsq.h (`DQ_MIN` lässt die Teile für DIG weg), ARP über neues
  `NET_NEIGH` (8, `struct fapi_neigh`, tcpip.c `net_neigh` aus `arpc[]`),
  ROUTE nur Anzeige aus NET_IFINFO (eigene Routen kennt TCPIP.SYS nicht),
  CURL eigenes Programm mit dem HTTP-Teil von WGET (DGROUP 65 KB – voll),
  `-w` auf die Standardausgabe. Testserver `/tmp/claude-0/cu/srv.py`
  (HTTP-Echo 8081, Whois 4343). Ungeprüft: HTTPS bei CURL, mehrere Hops.
  ARP zeigt wie Windows nur IPv4 (`-6` IPv6) – vom Nutzer gemeldet (25.11.
  2026: „nur ein Rechner“): PING mit Namen nimmt bei globaler IPv6-Adresse
  AAAA zuerst, die Nachbarn stehen dann unter `ARP -a -6`; ARP nennt jetzt
  die Zahl der Nachbarn der anderen Familie. `IPCONFIG /WAIT` nahm schon
  eine IPv6-Adresse (fe80:: steht sofort) – jetzt IPv4, erst nach der
  halben Zeit reicht IPv6 außer link-lokal. In QEMU geprüft (Testfalle:
  `-netdev user,ipv6=on` ohne `ipv4=on` hat kein DHCP).

- DIG/NSLOOKUP (Wunsch des Nutzers, 23.11.2026; `apps/dnsq.h` gemeinsamer
  DNS-Teil, task_dig.c wie BIND-dig, task_nslookup.c wie Windows) und
  HOSTNAME gebunden mit Netz in der Box: Stub (stub/fapidos.c `net_box`)
  ruft in einer AT-DOS-Box (IVT E0h -> F000, ARPL-Stummel) INT E0h 23h
  (CX = NET_*, ES:DI Block, DX Größe; CX = FFFFh schließt Socket DX),
  v86.c ruft net_fapi über RWIN; Socket-Handles tragen im Stub Bit 4000h
  (DosClose). Testserver `/tmp/claude-0/dig/dnssrv.py` (dnspython,
  127.0.0.1:5353, im Gast @10.0.2.2 -p 5353). Geprüft QEMU + 86Box 386.
  MSD 2.11 in der Box (vom Nutzer gemeldet): „No Network“ -> INT 2Ah
  AH=00h im Box-Kern (`int2a_entry`, `net_st`); NET-USE-Laufwerk als
  Festplatte -> 4408h/440Dh scheitern für NET-USE-Laufwerke (E_FUNC);
  B: fehlte -> BDA 0410h mit zwei Disketten, INT 13h 08h für A:/B: aus
  CMOS 10h (`flop_geo`); INT 41h/46h zeigen auf `bios_fdpt` bei
  F000:08C0. Gemessen mit einer Spur über `wtr_want`/`wtrace` (v86.c,
  vorübergehend auf Port E9h), MSD /P schreibt den Bericht in eine Datei.

- **SSH-Server** `SSHD` mit SFTP und Kommandozeile (6.9, 27.12.2026):
  `docs/SSH-SERVER.md`.
- **SSH und SFTP** (Wunsch des Nutzers, 20.11.2026, 6.3 auf `main`):
  `apps/ssh.c` (Transport/Anmeldung/Kanal, eine Verbindung), `apps/vt.h`
  (xterm-Teilmenge in den LVB), `apps/ed25519.c` (Prüfung nach RFC 8032,
  fe_* aus crypto.c exportiert; auf dem Rechner gegen Python geprüft),
  `gcm_keyl` (AES-256-GCM). Puffer je 8 KB (`SSH_MAXDATA`, DGROUP: SSH
  60 KB, SFTP knapp 64 KB). Testserver: paramiko im Scratchpad
  (`/tmp/claude-0/sshd/srv.py`, Benutzer test/Geheim123!, Optionen hk=/ci=/
  mac=/kbd) – ein Systembenutzer + sshd war hier nicht erlaubt. In QEMU
  geprüft: ed25519+aes128-gcm (Shell, Farben, exec), ecdsa+aes256-gcm,
  rsa-sha2-512+aes128-ctr+etm, rsa-sha2-256+aes256-ctr+hmac; Fingerabdruck
  gleich `ssh-keygen -lf`. SFTP (Befehlsdatei mit ls, get, put, mkdir,
  mget, rename, chmod, rm, !dir) in QEMU, Dateien MD5-gleich. 86Box P3B-F
  (RTL8139, SLiRP): Anmeldung, `top` im Terminal, SFTP 300 KB in 2,6 s
  (~107 KB/s je Richtung). Dabei gefunden (Mitschnitt per QEMU
  filter-dump + dpkt): `get()` wartete nach Kanaldaten bis zur Frist
  (500 ms je SFTP-Anfrage, 7 KB/s) – kehrt jetzt nach Daten/Fenster
  zurück. Seit 27.12.2026 auch gegen OpenSSH (Ubuntu 24.04) samt
  Umlauten über die Tastatur geprüft, im Fenster über TERMINAL
  (`docs/GUI-NATIV.md` „Terminal“; `SSH -W` und `TELNET -W` sind nur für
  dieses Programm gedacht). `SCP.EXE` (27.12.2026, `apps/task_scp.c`)
  teilt sich mit SFTP den Kern `apps/sftpc.c`; das alte Verfahren braucht
  nach dem abgelehnten Subsystem einen zweiten Kanal (`ssh_close`). Auf
  dem 286 (nur `5.x`, eigene Kerne `crypt286.asm`) dauert die Anmeldung
  mit Ed25519 5,4 s bei 25 MHz. Offen: mehrere SFTP-Anfragen
  gleichzeitig.

- **Anmeldung mit Schlüsseldatei** (6.9, 28.12.2026): `apps/keyfile.c`
  liest und schreibt das Format von OpenSSH (nur ssh-ed25519), `SSHKEY.EXE`
  legt Schlüssel an, `ssh_login` in `apps/ssh.c` probiert erst die Datei,
  dann Kennwort und keyboard-interactive. Bei einer Datei mit Passphrase
  fragt es erst den Server, ob er den Schlüssel kennt, und dann den
  Benutzer. Die Passphrase läuft durch bcrypt (`apps/blow386.asm`,
  Anfangswerte aus `tools/mkblow.py`); die Rundenzahl misst SSHKEY aus
  (4 bis 16). Umlaute in der Passphrase gelten als CP437, passen also
  nicht zu Linux. Für den Platz in DGROUP sendet der Kunde in kleineren
  Stücken, die Tabelle von ed25519 liegt im Codesegment. Geprüft in QEMU
  gegen OpenSSH 9.6 und den eigenen SSHD: ohne und mit Passphrase
  (aes256-ctr und -cbc), Dateien von `ssh-keygen` und umgekehrt, SFTP und
  SCP (auch `-O`) mit 700 KB in beide Richtungen, Inhalt gleich. Dabei
  behoben: `SSH Rechner Befehl < Datei` hing nach kurzen Eingaben, und
  Anführungszeichen um den ganzen Befehl gingen an den Server. Nicht
  gemessen: Dauer auf einem echten 386.
- **Mitschnitt** (6.9, 28.12.2026): ein Socket `AF_PACKET`/`SOCK_RAW` wie bei
  Linux (`net/sock.h` `cap_put`, `include/fapi_abi.h`), einer zur Zeit. Der
  Stapel legt jeden empfangenen, gesendeten und an sich selbst gerichteten
  Rahmen (Schleife) mit Takt in einen Ring von 32 KB; `NET_RECV` holt so
  viele ganze Sätze, wie passen, `SO_PKTDROP` zählt Verlorene. Der Ring wird
  beim ersten Mal geholt und bleibt; ohne Mitschnitt kostet er nur eine
  Abfrage je Rahmen. `SO_PROMISC` schaltet die Karten über `NC_PROMISC` um;
  der Kernel führt getrennt Buch über Stapel und Boxen (`prom[]`,
  `kernel/net.c`), damit keiner dem anderen den Empfang abdreht, und gibt
  dem Stapel dann auch die Rahmen der Boxen. `frame_in` verwirft seitdem
  Rahmen an fremde Adressen. `TCPDUMP.EXE` (`apps/task_tcpdump.c`): Filter als
  Baum, Anzeige immer mit Zahlen und absoluten Folgenummern (wie
  `tcpdump -n -S`), Zeit auf 10 ms genau, Uhr beim Start auf 2 s. Geprüft in
  QEMU: 90 Pakete Zeile für Zeile gleich dem tcpdump von Linux, 20 Filter
  mit denselben Treffern. Nicht geprüft: fremde Rahmen an einem Hub.
  Dabei gefunden und behoben: `rtl_mode` (`drivers/chip/rtl8139.h`)
  schrieb RCR bei laufendem Empfang. QEMU fängt den Ring dann von vorn an,
  und der Treiber las Unsinn: nach jedem Umschalten und jeder neuen
  Mehrfachliste ging ein Rahmen verloren. Jetzt schreibt er RCR nur bei
  einer Änderung und setzt den Empfang dabei neu auf (QEMU und 86Box
  P3B-F mit RTL8139C+: kein Verlust mehr).

- Netzwerk in 6.x (Wunsch des Nutzers, 15.11.2026; noch nicht begonnen,
  nach dem Release von 6.0): erst die Grundlage, die Domäne zuletzt.
  (1) Netzwerkkartentreiber mit IRQ (RTL8139 zuerst – läuft in
  86Box, QEMU und Proxmox –, dann PCnet – auch VMware (vlance, Vorgabe
  bei DOS-Gästen) und VirtualBox –, dann Intel e1000 – VMware,
  VirtualBox, QEMU/Proxmox –, NE2000 ISA/ne2k_pci zuletzt) und TCP/IP (ARP, IP,
  ICMP, UDP, TCP) als Treiber/Modul mit eigenen Segmenten – DGROUP des
  Kernels ist voll; FAPI-Sockets für Programme. (2) DHCP-Client, DNS,
  SNTP, `PING`, `IPCONFIG`. (3) `WGET` und `CURL` (HTTP/1.1, FTP); HTTPS
  braucht TLS 1.2 (ECDHE/RSA, AES-GCM, SHA-256 – große Zahlen ohne
  32-Bit-Multiplikation in C, also mul16-Hilfen oder Assembler) – als
  eigene Stufe. (4) Als Letztes für 6.x: AD-Beitritt mit Kerberos an
  das Samba-AD des Nutzers: DNS-SRV (`_kerberos._tcp`, `_ldap._tcp`),
  Kerberos v5 (AES-CTS/HMAC-SHA1, RC4-HMAC als Rückfall, Tickets,
  Keytab), LDAP mit SASL/GSSAPI und kpasswd/SAMR für das Rechnerkonto
  (`DOMJOIN`), SMB2/3-Client als `.IFS` (SPNEGO, Signierung HMAC-SHA256/
  AES-CMAC; NTLMv2 als Zwischenschritt, `NET USE`), Anmeldung des
  Domänenbenutzers beim Start, Wechsel des Maschinenkennworts. Kerberos,
  LDAP und Beitritt als FAPI-Programme im Ring 3 (wie die Dienste von
  OS/2 LAN Server), damit sie unter 7.0 unverändert laufen; dort neu nur
  Treiber, TCP/IP und IFS. Später: Netzwerkkarte für die DOS-Boxen
  (virtueller NE2000 oder Packet-Driver-Schnittstelle).
  Entwurf abgestimmt (18.11.2026): `docs/NETZWERK.md` – TCP/IP als
  Ring-0-Modul, eigene Kartenschnittstelle (Muster wie Packet Driver:
  Platz holen, kopieren, fertig melden; Nachlauf wie Linux 2.0), Sockets
  als Handles, IPv6 von Anfang an mitgedacht (Adressen innen 16 Byte,
  sockaddr mit Länge/Familie, net_reg mit Version/Merkmalen).
  Stufe 1 erledigt (18.11.2026; in QEMU geprüft: `-netdev user` – DHCP
  10.0.2.15/Gateway/DNS, PING 10.0.2.2, nicht vorhandene Adresse ->
  Frist; zwei AT-DOS-VMs über `-netdev socket,mcast=230.0.0.1:12345`
  mit festen Adressen – ARP und Echo in beide Richtungen, 1.472 Byte;
  DEVLOAD laden/entladen (Karte abgelehnt, solange TCPIP daran hängt),
  Start über CONFIG.SYS mit 4 MB, isapc ohne PCI): Kernel `kernel/net.c`
  (KTEXT4, ~1,3 KB) – DevHlp 23–30 (`include/net.h`: DH_NETREG/PROTO/RX/
  RXDONE/SEND/CTL/INFO/KICK), Weiterleitung per `nf_call` (fern, DS =
  Treiberdaten, ES:BX = Struktur), `net_poll` aus dem Scheduler-Durchlauf
  und preempt, `FAPI_NET` (5Bh, ohne Kernelsperre) -> call_off des
  Stapels; drv_unload/fehlgeschlagenes INIT -> net_drop, net_inuse.
  Treiber: ferne Einsprünge über `fent0`–`fent4` in dcrt0.asm
  (`drivers/netlib.h`: fent(n, f), inl/outl, fmove). `RTL8139.SYS`
  (drivers/rtl8139.c, 3,4 KB): Ring 8 KB + WRAP, vier Sendepuffer im
  DH_DMABUF-Puffer, IRQ, Mehrfachfilter über CRC-32, NC_LINK/STATS.
  `TCPIP.SYS` (net/tcpip.c, 9 KB): Empfangsring 16 × 1.536 in einem
  DH_KSEG-Segment, ARP (Cache 16, 4 wartende Rahmen), IPv4 ohne
  Zerlegen, ICMP Echo + NET_PING (Warten per proc_block), DHCP (DISCOVER/
  REQUEST/ACK, Erneuern bei T1, Release), NET_IFINFO/NET_DHCP. Programme
  `PING`, `IPCONFIG` (apps/net.h: net_pton/net_ntop mit IPv6/RFC 5952).
  Lehre: in Treibern liegen lokale Felder auf dem Kernelstapel (SS ≠
  DS) – Hilfsfunktionen, die Zeiger darauf bekommen, brauchen `__far`
  (Watcom warnt mit W112 „Pointer truncated“). CONFIG.SYS jetzt 4.009
  Byte (Grenze 4 KB!). Nicht geprüft: 86Box, Proxmox. Weiter: UDP/TCP-
  Sockets als Handles (OF_SOCK), DNS, dann IPv6.
  NE2000 und 286 (Entscheidung des Nutzers, 18.11.2026: auch der SCAT
  soll ins Netz – NE2000.SYS und TCPIP.SYS 286-tauglich, später nach 5.x
  zurück, Version entscheidet der Nutzer): beide mit `$CFLAGS` (-2)
  übersetzt (build.sh Abschnitt „Netzwerk“, Objekt net_*.o), netlib.h
  nur noch 286 (fmove mit movsw, getds), inl/outl stehen in rtl8139.c.
  `NE2000.SYS` (drivers/ne2000.c, 4,5 KB): DP8390, Senden Seiten 40h–45h,
  Ring 46h–7Fh (NE1000 8 Bit: 20h/26h–3Fh), Remote-DMA per insw/outsw
  direkt in den Platz des Stapels, Überlauf nach Datenblatt, Mehrfach-
  filter; Suche /P:, dann PCI-Klone (10EC:8029 …), dann ISA 300h/280h/
  320h/340h/360h/240h – Befehlsregister lesen (QEMU meldet 00h statt
  21h!), Zähler-Probe wie Linux, Reset, PROM mit „WW“ (16 Bit: Bytes
  doppelt); IRQ-Suche: Remote-DMA mit 0 Byte löst RDC aus, IRR der PICs.
  Neu `NC_POLL` (net.h): Karten ohne IRQ (net_reg.irq = 0) holt TCPIP im
  Nachlauf ab. In QEMU geprüft: isapc 4 MB mit ne2k_isa 300h/IRQ 9
  (gefunden) und 320h /NOIRQ, ne2k_pci mit 20 × PING 1.472 Byte (Ring
  läuft mehrfach um) – DHCP, PING, keine Fehler. Nicht geprüft: 86Box
  (NE2000, RTL8019AS PnP), echte 8-Bit-NE1000.
  Firewall (abgestimmt 18.11.2026, `docs/NETZWERK.md`): in TCPIP.SYS,
  zustandsbehaftet, eingehend nur Antworten, Regeln je Programm,
  FIREWALL.INI + FIREWALL.EXE; Entscheidung des Nutzers: ab Werk an,
  PING von außen nur aus dem eigenen Netz. Kommt mit Stufe 2 (TCP).
  Stufe 2a erledigt (18.11.2026; in QEMU geprüft mit einem DNS- und
  UDP-Echo-Dienst auf dem Rechner hinter 10.0.2.2 – Skript im Scratch-
  pad: NSLOOKUP Name/mehrere Adressen/NXDOMAIN, PING mit Namen, NC -u
  Hin und Rück, Port ohne Antwort -> Frist; Firewall: hostfwd udp an
  einen lauschenden NC -l wird abgewiesen, mit /NOFW kommt es an;
  Strg+C beendet ein wartendes NC und gibt das Socket frei, danach
  DEVLOAD /U TCPIP): Kernel `OF_SOCK` (9, f.first = Nummer im Stapel) –
  DosRead/DosWrite ohne Kernelsperre (fapi_nolock) -> `net_srw`,
  of_release -> `net_sclose`; `kf_sock_new`/`kf_sock_id` (kernel.c,
  of_alloc ohne Sperre – schläft nicht). net.c: Socket-Aufrufe tragen
  vorn das Handle, net_fapi übersetzt es (lsl-Prüfung) in `net_call.sock`;
  SOCKET/ACCEPT -> Handle. Stapel `net/sock.h` (in tcpip.c eingebunden):
  16 Sockets, Puffer 16 × 4 KB in einem DH_KSEG-Segment (64 KB),
  Datagramm-Ring je Socket, Absenderports ab 49152, sockaddr wie BSD
  (Port in Netzbytefolge), DNS-Aufloeser (eine Anfrage zur Zeit,
  Puffer static – Kernelstapel knapp!, Cache 8, Suffix aus DHCP-Option
  15), Firewall: Peer-Liste je Socket (4, 2 min). Programme NSLOOKUP,
  NC (-u), PING mit Namen; apps/net.h net_lookup (NET_RESOLVE_FN).
  Lehre: Wer im Ring-0-Modul wartet (proc_block ohne Kernelsperre), kann
  per Strg+C beendet werden – Zustand im Modul darf nicht an der
  wartenden Funktion hängen (Freigabe über NETK_CLOSE beim Schließen).
  Firewall-Regeln je Programm erledigt (18.11.2026, Wunsch des Nutzers
  „baue Werkzeuge, die du brauchst“; in QEMU und 86Box 386/NE2000
  geprüft: eingehend TCP ohne Regel abgewiesen – gezählt, DMESG
  gedrosselt einmal je Sekunde –, mit `ALLOW NC.EXE TCP 5556 FROM
  LOCAL` angenommen (Treffer gezählt), nur 192.168.0.0/16 erlaubt ->
  10.0.2.2 abgewiesen, UDP ohne/mit Regel, `/LOAD` mit Fehlerzeilen
  (Zeilennummer, Rest gilt), OFF/ON, Start mit `FIREWALL /LOAD /Q` in
  AUTOEXEC.CMD still ohne Netz): `net/fw.h` (in tcpip.c hinter
  same_net) – 16 Regeln `struct fapi_fwrule` (Programm, „*“ = jedes,
  Protokoll, Ports, Netz/Präfix oder FWR_LOCAL), nur Erlaubnisse;
  `fw_allow` beim SYN an einen Listener (Programm des Listeners), bei UDP
  ohne Peer-Eintrag, bei ICMP-Echo von außerhalb des eigenen Netzes
  (Programm „“, trifft nur „*“-Regeln). Geschlossene Ports zählen still
  (sonst flutet jeder Rundruf das DMESG). Programmname: der Kernel legt
  ihn in `net_call.prog` (task[current].name, net.c ncall), der Socket
  merkt ihn (`sk[].prog`, Kinder von ACCEPT erben). DevHlp 31 `DH_KLOG`
  (Text nur ins Protokoll, nicht auf den Bildschirm wie DH_PUTS). FAPI
  NET_FWCTL (FW_GET/SET/ADD/DEL/CLEAR/LOG), NET_SOCKLIST. Werkzeuge
  `FIREWALL.EXE` (gleiche Befehle in `\DOS\SYSTEM\FIREWALL.INI`, nur
  Kommentare ab Werk), `NETSTAT [-a]` (Zustände wie im deutschen
  Windows, Programm-Spalte; lokale Adresse einer Verbindung = Adresse
  der Karte über route4), `IPCONFIG /WAIT[:s]` (Stapeldateien warten
  auf DHCP). Testfalle: ein Programm im Hintergrund (DETACH) liest die
  Tastatur der Sitzung mit – NC im Hintergrund interaktiv schluckte die
  Tasten; dort `< NUL` geben. Regeln je Programm ausgehend seit 6.6
  (oben, „Wie iptables“). Offen: Härtung (zufällige ISN, Grenze halboffener Verbindungen).
  86Box-Gegenprobe der Stufen 1–2b (18.11.2026, 386DX/40 4 MB mit
  NE2000 ISA und P3B-F mit RTL8139, SLiRP): DHCP, PING, NSLOOKUP, NC
  UDP/TCP, 1 MB herunter und hinauf (MD5 gleich) neben DETACH XCOPY
  \DOS, eingehend per Weiterleitung mit /NOFW, CHKDSK sauber. Drei
  Funde, die QEMU nicht zeigte: (1) **FAT zerstört** beim Download
  (verlorene Ketten, auch unbeteiligte Dateien): `irq_common` und
  `devhlp_entry_` (start.asm) sicherten FS/GS nicht – bisher riefen
  IRQ-Routinen nur kleine DevHlp, die NE2000 läuft aus dem IRQ durch
  net.c (Fernzeiger in FS/GS) bis in den Stapel; unterbrach sie fat.c,
  schrieb der FAT-Code danach in ein falsches Segment. Jetzt beide
  gesichert, zurückgeladen nur, was `verr` noch als gültig meldet (ein
  DevHlp kann Segmente freigeben – sonst Kernel-Panik beim Start, #GP
  0190h). Lehre: Wer aus einer Interruptroutine Kernel-C ruft, braucht
  FS/GS gesichert. (2) NE2000-IRQ nicht gefunden: 86Box gibt beim
  Remote-DMA mit 0 Byte nur einen Puls (DP8390_FLAG_CLEAR_IRQ), im PIC
  bleibt nichts – find_irq stellt erst RDC her und gibt dann IMR frei
  (INT = ISR & IMR bleibt oben, wie bei der echten Karte), Takt/
  Tastatur/Kaskade ausgeblendet. Auf IRQ 3 (86Box-Vorgabe) kam in
  dieser VM gar nichts an (COM2 sitzt dort) – VM auf IRQ 10. (3)
  `/DNS:` ging bei DHCP verloren, gilt jetzt vor dem DHCP-DNS. Dazu
  vorsorglich: net_poll läuft auf eigenem Stapel (`net_stk`, 1 KB in
  DGROUP; gemessen ~400 Byte), weil er aus dem Scheduler auf dem
  Kernelstapel eines Tasks mitten im Plattenauftrag liefe. Testfalle:
  NC mit Konsole als Eingabe schickt Getipptes an den Server – der
  schließt mit ungelesenen Daten per RST (Download bricht ab).
  Stufe 2b TCP erledigt (18.11.2026; in QEMU geprüft mit Diensten auf
  dem Rechner – Echo 7777, 1-MB-Sender 7780, MD5-Senke 7781, Skript im
  Scratchpad: NC Echo, 1 MB herunter (`NC … > DATEI`, MD5 gleich) und
  hinauf (`NC … < DATEI`, Senke meldet gleiche MD5), eingehend per
  hostfwd: mit Firewall „Keine Verbindung“, mit /NOFW angenommen, Daten
  in beide Richtungen): `net/tcp.h` (in sock.h eingebunden) – Zustände
  wie RFC 793, Senden go-back-N aus dem 4-KB-Puffer des Sockets, RTO
  nach Jacobson in Takten (Rückzug verdoppelt, 60 s Schluss), Slow
  Start/Congestion Avoidance, schnelles Wiederholen nach 3 doppelten
  ACKs, Nagle, verzögertes ACK, Fenster 4 KB, MSS 1460 (aus SYN
  übernommen), TIME_WAIT 2 s, verwaistes FIN_WAIT2 60 s. LISTEN legt
  Kinder an (Rückstau bis 7, Vorgabe 4), ACCEPT liefert ein neues
  Handle. Eingehendes SYN bei Firewall an: verworfen (RST nur ohne
  Firewall). TCPIP.SYS danach 21,9 KB. Nächster Schritt (abgestimmt):
  Firewall-Regeln je Programm (NET_FWCTL, FIREWALL.INI, FIREWALL.EXE)
  vor allem, was lauscht; dann SELECT, IPv6.
  Härtung und SELECT erledigt (18.11.2026, „Ok. Los.“ des Nutzers; in
  QEMU und 86Box (386DX/40 4 MB, NE2000) geprüft: `NC -l -k 5556` mit drei gleichzeitigen Verbindungen vom
  Rechner – Eingänge mit Absender, Trennen einer lässt die anderen
  weiterlaufen, getippte Zeile kommt bei beiden Gegenstellen an;
  NETSTAT -a zeigt zufällige UDP-Ports (53538, 62471); 1 MB hin und
  zurück MD5 gleich, PING): tcpip.c Zufall `rnd32` (xorshift, gemischt
  mit Takt und Länge/IP-Kennung jedes Rahmens), IP-Kopf nur 20 Byte
  (Optionen -> verworfen), Absender 0/127/224+/eigene verworfen, kein
  Echo auf 255.255.255.255. tcp.h: `isn_new` = Takt · 2500 + Hash aus
  `isn_key` (beim ersten Gebrauch aus rnd32) und Adressen/Ports;
  `HALFMAX` 4 halboffene über alle Listener (`syn_drop` zählt); RST
  schließt nur bei seq == rcv_nxt, im Fenster -> ACK (RFC 5961).
  sock.h: Absenderport je Aufruf zufällig 49152–65535; `wake(i)` statt
  proc_run(SEV) weckt zusätzlich die SELECT-Warter (`SEL_EV`, `sel_n`);
  `sk_ready`/`sk_select` (NET_SELECT 1Eh, `struct fapi_select`, bis
  `NSEL_MAX` 8, Frist in ms, FFFFh ohne). Kernel net.c übersetzt die
  Handles auf eine Kopie im Kernelstapel (kf_sock_id) und legt ready
  zurück. NC `-k` (`serve_multi`, Rückstau 7). Testfalle: ein vorher
  hängender NC-Lauf ließ einen Test scheitern – vor jedem Lauf mit
  TASKMAN /K NC aufräumen; eine noch laufende QEMU mit hostfwd auf 5556
  fängt die Verbindungen für 86Box ab (in 86Box kam „nichts an“) – vor
  dem 86Box-Test QEMU beenden. Dabei behoben: NC gab bei zwei Meldungen
  feste, falsche Längen an VioWrtTTY (2 Byte Müll „ S“ bzw. ein Zeichen
  zu wenig). Nicht geprüft: SYN-Flut (kein Werkzeug).
  DETACH ohne Konsole (Meldung des Nutzers: ein NC im Hintergrund nahm
  die getippten Befehle weg; abgestimmt 18.11.2026 – Besitz der Konsole
  wie bei Unix, Verhalten beim Lesen wie OS/2 DETACH, kein Anhalten ohne
  `fg`): DosExecPgm `EXEC_DETACH` (3) statt EXEC_BG nur für DETACH (CMD
  run_program sync 2) und PRINT /WORK; Pipe-Teile (run_bg) bleiben
  EXEC_BG und behalten die Tastatur (MORE). kernel.c: `task.nocon`
  (task.h), gesetzt über `exec_nocon` in task_create, geerbt von Kindern
  in derselben Sitzung (START = eigene Sitzung bekommt wieder eine
  Konsole), auch für eine wiederverwendete Box (box_reuse); `nocon_std`
  ersetzt eine Konsolen-Standardeingabe durch einen NUL-Eintrag (also
  DosQHandType = Gerät, Lesen 0 Byte – NC nimmt dann den Weg ohne
  Tastatur); con_read liefert 0, KbdCharIn/MouOpen `FAPI_ERR_NOCON`
  (FFF3h), KbdPeek 0; eine Box ohne Konsole bekommt keinen Bildschirm
  (v86_start -1). Ausgaben auf den Bildschirm bleiben. In QEMU geprüft:
  `DETACH NC -l -w 60 5556` ohne `< NUL`, Verbindung vom Rechner offen,
  währenddessen VER/DIR im Vordergrund richtig; `DIR | MORE` blättert;
  `DETACH MEM > X`, `DETACH COMMAND /C DIR > X`, PRINT. Stub (MS-DOS):
  EXEC_DETACH wie EXEC_BG abgelehnt. Testfalle: qkde3.py setzt die
  deutsche Belegung voraus – nach `keyb us` tippt es `-` als `/`.
  DETACH mit Umleitung (vom Nutzer gemeldet, 23.11.2026: `DETACH CMD /C
  DIR C:\ > D.TXT` – auf `main` stand in D.TXT nur „ Datenträger in
  Laufwerk “ + „ergrund (DETACH).“): die Umleitung gilt für die ganze
  Zeile, also auch für die Meldung „Das Programm läuft im Hintergrund
  (DETACH).“ von CMD selbst – sie landete in der Datei (in QEMU auch auf
  `6.3`, dort davor statt mitten hinein; ein Bisect hat so keine Grenze).
  CMD schreibt sie jetzt auf `con_out` = Standardausgabe vor der
  Umleitung der Zeile (execute_line). Dazu im Kernel: FAPI READ/WRITE
  lasen `files[k].pos`, bevor ifs_read/ifs_write in VLOCK auf die
  Laufwerkssperre warten konnten – teilen sich zwei Tasks einen Eintrag
  (CMD und das losgelöste Kind), schrieb der Wartende an der alten Stelle
  über den anderen (passt zum Bild beim Nutzer). Jetzt erst `vol_lock`,
  dann die Stelle. Den Wettlauf selbst hat QEMU nicht gezeigt (auch nicht
  mit gedrosselter Platte, 150 ECHO-Zeilen neben DETACH DIR /S in einen
  Eintrag). In QEMU geprüft: D.TXT nur mit der DIR-Ausgabe, Meldung auf
  dem Bildschirm, `TYPE | FIND`, fsck sauber.
  bg/fg wie bei Linux (Frage des Nutzers, 18.11.2026; Entscheidung:
  jetzt nicht bauen, vormerken): volle Jobsteuerung (Strg+Z anhalten –
  kollidiert mit Strg+Z = Dateiende –, Zustand „angehalten“, SIGTSTP/
  SIGCONT, Jobliste in CMD) lohnt nicht, Sitzungen (START, Alt+Esc)
  decken den Fall ab wie bei OS/2/NT. Bei Bedarf die kleine Fassung:
  `JOBS` (losgelöste Programme der Sitzung) und `FG n` (Kernelaufruf
  nimmt nocon zurück, CMD wartet) – wirkt nur bei Programmen, die über
  KbdCharIn lesen, nicht bei schon gelesenem Dateiende der Eingabe.
  Bis dahin in LINUX.MAC `bg=DETACH $*`, `jobs=TASKMAN /L` (in QEMU
  geprüft: `bg mem`, `jobs`).
  IPv6 mit zwei Präfixen (vom Nutzer gemeldet, 20.11.2026: PING -6
  ins Internet ging am echten LAN nicht, IPCONFIG zeigte nur fd00::):
  ip6.h nahm je RA das zuletzt genannte Präfix. Erster Fix (öffentlich
  geht vor) machte ULA-Rechner im LAN unerreichbar (vom Nutzer gemeldet:
  WGET zu seinem Webserver mit fd00:: hing) – jetzt zwei Adressen je
  Karte: `ga` (global) und `ua` (ULA, `IS_ULA` fc00::/7, eigene DAD/
  Lebensdauer), v6_src wählt ULA für ULA-Ziele, sonst global, ohne
  globale die ULA; v6_onlink, Annahme in ip6_in, nd_mine und IFINFO
  kennen beide. sock.h fragt bei Familie 0 AAAA nur zuerst, wenn es
  eine globale gibt. In QEMU mit v6peer2.py (RA mit fd00::/64 und
  2001:db8:1::/64) geprüft: IPCONFIG zeigt beide, PING an fd00::99 geht
  mit fd00-Absender. WGET `/?` brach die Hilfe ab (feste Länge 116).
  IPv6 erledigt (18.11.2026, „weiter mit IPv6“; ohne DHCPv6, MLD,
  Fragmente, Pfad-MTU, Datenschutzadressen): `net/ip6.h` (in tcpip.c
  vor sock.h) – link-lokal fe80::EUI-64 beim Anmelden der Karte, DAD
  (NS von ::, 1 s), RS bis 3 × je 4 s, RA: Standard-Router, Präfix /64
  mit A-Bit -> globale Adresse (auch mit DAD), RDNSS (Option 25) als
  DNS, SLLA des Routers; NS/NA (`nd_mine`, Zustände je Adresse 0 keine,
  1 DAD, 2 gilt, 3 doppelt -> DMESG); ICMPv6-Echo beantworten (nicht an
  Multicast, von außerhalb der eigenen Netze nur per Regel) und senden
  (`ping6`, Fehler 1/3 als 3/11 wie IPv4); `route6`/`v6_src`/`ip6_out`
  (Multicast -> 33:33:xx, sonst Nachbar oder Router). tcpip.c: ein
  Nachbarcache für ARP und ND (Schlüssel 16 Byte, `arp_request` ->
  `nd_ask` bei IPv6, `arp_upd`), `l4sum` für beide (Pseudokopf aus 4
  bzw. 16 Byte), `rx_s`/`rx_d`/`rx_hl` für das Paket in Arbeit (udp_in/
  tcp_in bekommen nur noch Segment + Länge), `ip6_in` (Hop-by-Hop/
  Zieloptionen überspringen, Rest verwerfen; angenommen an eigene
  gültige Adressen, ff02::1, Solicited-Node), `route_any`/`ip_send`/
  `L4OFF` (Nutzdaten ab 34 bzw. 54), Mehrfachliste der Karte 33:33:0:0:
  0:1 und 33:33:ff:xx:xx:xx, IFINFO mit globaler/link-lokaler Adresse,
  gw6, IPv6-DNS, `/NOIPV6`. Rahmen mit der eigenen MAC als Absender
  werden verworfen (QEMUs Socketnetz spiegelt sie zurück, DAD hielt die
  eigene NS für einen Widerspruch – RFC 7527 beschreibt das Problem).
  sock.h: Familienprüfung `fam_ok` (AF_INET nur IPv4, AF_INET6 beide,
  außer V6ONLY), Gegenstellen der Firewall 16 Byte, udp_tx für beide,
  DNS mit AAAA (`dns_ask(name, qt, …)`; Familie 0: AAAA zuerst, wenn es
  eine globale IPv6-Adresse gibt, dann A), Server = IPv4-DNS der Karte,
  dann RDNSS; Cache je Familie. tcp.h: route_any, MSS 1440 bei IPv6.
  fw.h: 16-Byte-Adressen, Präfix über alle 128 Bit, LOCAL = link-lokal
  oder eigenes Präfix, DMESG `[a:b:…]`. Programme: NC dual (AF_INET6-
  Socket, `-4`/`-6`), net_lookup nimmt IPv6-Zahlenadressen (net_pton),
  PING `-4`/`-6` ohne TTL bei IPv6, NSLOOKUP fragt AAAA und A, IPCONFIG
  Einrückung des zweiten Gateways/DNS, FIREWALL-Text „…nach diesen
  Regeln:“. TCPIP.SYS danach 46,8 KB (von 64). Lehre: W112 „Pointer
  truncated“ in Treibern ernst nehmen – snm() bekam einen nahen Zeiger
  auf ein Feld auf dem Stapel (SS ≠ DS).
  Geprüft: QEMU mit Slirp (PING an fec0::2/fe80::2, SLAAC + IPv4 per
  DHCP nebeneinander, IPv4 1 MB hin/zurück, eingehend IPv4 an den
  zweisprachigen NC) und mit einer eigenen Gegenstelle am Socketnetz
  (`v6peer.py` im Scratchpad: RA mit fd00::/64 + RDNSS, ND, Echo, DNS,
  UDP-Echo, kleiner TCP mit Echo/100 KB senden/MD5-Senke, Verbinden zum
  Gast): SLAAC, PING beide Richtungen, NSLOOKUP AAAA+A, NC UDP/TCP,
  100 KB hin und zurück MD5 gleich, eingehend ohne Regel abgewiesen
  (DMESG), mit `FROM LOCAL` angenommen. 86Box (386DX/40 NE2000 und
  P3B-F RTL8139, Mehrfachfilter der Karten): SLAAC, PING global und
  link-lokal, IPv4 1 MB MD5 gleich, CHKDSK sauber. Testfallen: QEMU
  `-netdev user,ipv6=on` ohne `ipv4=on` schaltet IPv4 ab (DHCP schweigt);
  die Umgebung hier hat kein IPv6 im Kernel – Slirp kann IPv6 nicht zum
  Rechner weiterleiten (daher v6peer.py); 86Box schaltet IPv6 für SLiRP
  nur beim Modem ein – in der lokalen Testkopie per Umgebungsvariable
  `SLIRP_V6` (net_slirp.c, run86.sh). Offen: Durchsatz TCP ~14 KB/s in
  QEMU (alter Stand gleich: 730 Segmente in 72 s) – Fenster 4 KB und
  Abarbeitung je Takt; DHCPv6, MLD, Fragmente, Pfad-MTU.
  Störsender (Anregung über eine andere Claude-Instanz, vom Nutzer
  beauftragt, 18.11.2026): `tools/netfuzz.py` (Python, QEMU `-netdev
  socket,mcast=…` mit rtl8139; Gegenstelle mit ARP/ND/DHCP/RA/DNS – DNS
  teils absichtlich kaputt: Zeigerschleifen, Längen über das Ende,
  65.535 Antworten –, dann Runden mit 22 Arten verstümmelter Rahmen:
  verbogene IPv4-/UDP-/TCP-Längen mit richtiger Prüfsumme, TCP-Optionen
  mit Länge 0/1/255 und MSS 0/1, Datenoffset 0/15, SYN-Flut von
  wechselnden Absendern, ICMP-Fehler mit Müll innen, IPv6-Kopfketten,
  ND/RA mit kaputten Optionen, Absender ::, ::1, ::a.b.c.d,
  ::ffff:a.b.c.d, Multicast, TCP an Rundruf/Gruppen, DHCP-Antworten
  ohne Anfrage, Riesen-/Kurzrahmen; nach jeder Runde PING v4/v6 und
  TCP-Handshake). Im Gast TCPIP.SYS /NOFW, DHCP, `DETACH NC -l -k 5556`,
  NSLOOKUP-Schleife. Zwei Läufe mit 12.300 und 20.300 Rahmen: danach
  PING, TCP, DNS, XCOPY, Box, CHKDSK in Ordnung. Gefunden und behoben:
  (1) **RTL8139 empfing nach einem Rahmen unter 64 Byte nie wieder**:
  rx() hielt ihn für einen kaputten Ring, startete den Empfang neu,
  setzte CAPR aber nicht zurück – die Karte hielt den Ring für voll.
  Jetzt erst unter 18 Byte ein Fehler, CAPR = FFF0h beim Neustart.
  (2) **Leck je halboffener Verbindung**: lief ein SYN_EMPFANGEN ab
  oder kam ein RST, blieb der Kind-Socket mit zwei 4-KB-Blöcken für
  immer belegt (ACCEPT nimmt nur verbundene) – gefälschte SYN füllten
  so alle 16 Sockets. tcp_closed gibt nie angenommene Kinder frei (außer
  mit FIN). (3) SYN-Flut: statt neue SYN zu verwerfen (4 gefälschte
  sperrten den Port eine Minute), wird ein zufälliger halboffener
  geopfert (SYN-Cache), SYN_EMPFANGEN nur noch 3 Wiederholungen. (4)
  **Takte gingen unter Last verloren** (Uptime 2 statt 9 Min.):
  preempt rief net_poll im Takt-Interrupt bei gesperrten Interrupts –
  jetzt mit STI (EOI ist durch; ein Takt darin trifft Ring 0 und ruft
  preempt nicht erneut). (5) DHCP: ACK/NAK im gebundenen Zustand nur
  nach eigener Erneuerung (`dwait`, sonst konnte jeder per Rundruf
  Adresse/Maske tauschen), Kennung (xid) zufällig je Anfrage, Adresse
  0/127/224+ abgelehnt, Erneuerung nur vom bisherigen Server. (6) DNS:
  Antwort nur vom gefragten Server, Port und Kennung je Anfrage zufällig
  (gegen Fälschung), Satzlänge über das Ende -> Abbruch. (7) IPv6:
  Absender ::1, ::a.b.c.d, ::ffff:a.b.c.d (täuschte sonst eine IPv4-
  Gegenstelle vor – Firewall, Sockets) und Absender = Ziel verworfen,
  von :: nur ICMPv6 (DAD), TCP an Gruppen verworfen; IPv4 an Rundruf
  oder in der DHCP-Phase nur UDP. (8) MSS unter 64 gilt als 64 (sonst
  Flut winziger Segmente). Testfallen: QEMUs rtl8139 nimmt ungepolsterte
  Rahmen unter 60 Byte an, die Karte im 86Box wohl nicht; nach einer
  Flut bleibt der Empfangsring (16 Plätze) kurz voll – PING direkt
  danach geht verloren, die Wiederholung kommt an. In 86Box (P3B-F,
  RTL8139) danach DHCP, PING, NSLOOKUP, NC UDP/TCP, 1 MB hin und zurück
  MD5 gleich. Bekannt: `nc -u Name` nimmt die IPv6-Adresse zuerst und
  fällt nicht auf IPv4 zurück (`-4` hilft).
  WGET (6.2, 19.11.2026; `apps/task_wget.c`, LFN): HTTP/1.1 mit
  Connection: close, Content-Length/chunked/bis Verbindungsende,
  Weiterleitungen 301/302/303/307/308 (relativ und absolut, bis 5),
  `-c` über Range + DosOpenRW/DosSeek (Größe per DosFindEntry), 416 =
  schon vollständig, User-Agent `Wget/1.0 (AT-DOS)`, Zahlen ohne
  32-Bit-Mul/Div (`udiv`, `mul10`/`mul100`). In QEMU (Testserver
  `/tmp/claude-0/wg/srv.py` im Scratch: Range, chunked in Zufalls-
  stücken, Weiterleitungen, ohne Länge, 404) und 86Box 386DX/40 mit
  NE2000 (~90–150 KB/s) geprüft: 1 MB je Weg bytegleich, Fortsetzen ab
  400.000, langer Name „Mein Text.txt“, ERRORLEVEL 8/3/1. Testfalle: in
  Stapeldateien `%%20` statt `%20` (sonst ersetzt CMD `%2`).
  FTP und TELNET (6.2, 19.11.2026; `apps/task_ftp.c` mit LFN,
  `apps/task_telnet.c`): FTP wie das ftp von MS-DOS/Windows (Befehle,
  eindeutige Abkürzungen, `-s:Datei`, `-n -v -i -d -A -4 -6`), Antworten
  mehrzeilig (`123-` … `123 `), passiv PASV/EPSV (seit 29.12.2026 immer
  mit der Adresse der Steuerverbindung), aktiv PORT/EPRT über NET_BIND Port 0 +
  NET_GETNAME. Platzhalter bei mget/mdelete selbst (`gmatch` wie Unix,
  NLST des Verzeichnisteils – pyftpdlib und viele Server kennen keine
  Platzhalter bei NLST), Ausgabe über STDOUT, Tastatur-Echo über
  VioWrtTTY. TELNET: Optionen nur bei Zustandsänderung beantworten
  (keine Schleifen), ECHO/SGA vom Server, TTYPE „ANSI“, NAWS 80 × Zeilen
  der Sitzung, Zeilenbetrieb ohne Server-ECHO, Zeichenbetrieb sonst
  (Enter = CR NUL), Tasten als VT100. In QEMU geprüft (pyftpdlib auf dem
  Rechner im Scratchpad, eigener Telnet-Testserver): 700 KB hin/zurück
  bytegleich, mget/mput/mdelete, ASCII, rename/mkdir/rmdir/delete/size,
  550 für fehlende Datei, Mitschrift per `> DATEI`, anonym mit
  umgeleiteter Eingabe; TELNET Verhandlung, Zeichen, ANSI-Farbe, Ende
  durch den Server. Nicht geprüft: aktiver Modus (QEMU-SLiRP leitet die
  Rückverbindung nicht weiter), IPv6/EPSV, 86Box (reine Programmlogik).
  PCNET.SYS und E1000.SYS (6.2, 19.11.2026; `drivers/pcnet.c`,
  `drivers/e1000.c`, Muster RTL8139): PCnet-PCI 1022:2000 (Chip aus
  CSR88/89: Am79C970/970A/971/972/973/975), 16-Bit-Ports (WIO), Reset
  durch Lesen von +14h, erst CSR0 = STOP lesen (Erkennung), BCR20 = 2
  (32-Bit-Deskriptoren zu 16 Byte), Ringe 16/8 zu 1.536 Byte und Init-
  Block in einem DH_DMABUF-Puffer, CSR4 APAD_XMT, Adressfilter ganz
  offen (NF_ALLMULTI), RAP bleibt immer auf CSR0 (IRQ und Senden nur
  dort, Senden unter CLI). E1000: Intel 8254x (100E, 100F, 1004 …),
  Register über BAR 0 mit DH_PHYSMAP (24 KB) – den I/O-Zugang IOADDR/
  IODATA bildet QEMU nicht nach (lieferte nur Nullen); MAC aus RAL0/RAH0
  (sonst EERD), Ringe 8 × 2 KB / 8 × 1,5 KB, RCTL EN|BAM|MPE|SECRC, TCTL
  wie im Handbuch, ein Sendeplatz bleibt frei. Lehre: QEMU schreibt beim
  Empfang das Fehlerbyte nicht neu – Deskriptoren beim Anlegen und nach
  jedem Rahmen ganz nullen, nur Rahmenfehler (97h) zählen (vorher wurde
  das DHCP-Angebot verworfen). IPCONFIG zeigt „I/O“ nur, wenn es Ports
  gibt, ohne IRQ „ohne IRQ (Abfrage)“. DEVLOAD: Meldung, wenn TCPIP
  wegen noch offener Verbindungen (TIME_WAIT) nicht entladen werden kann.
  CONFIG.SYS: Netzkarten in einer REM-Zeile (Grenze 4 KB, jetzt 4.054).
  Geprüft: QEMU `-device pcnet` und `-device e1000` (DHCP, IPv6, PING,
  je 1 MB über FTP hin/zurück und WGET bytegleich, ~3 MB/s, DEVLOAD /U
  und neu laden); PCnet in 86Box (P3B-F, `pcnetpci` = Am79C970A, SLiRP:
  DHCP, IPv6, PING, WGET und FTP je 1 MB bytegleich, ~1 MB/s, entladen/
  neu laden, fsck nach SHUTDOWN sauber – CHKDSK > Datei meldet die
  eigene, noch offene Ausgabedatei als verlorene Kette).
  86Box hat kein e1000 (nur i8255x) – E1000 ungeprüft in 86Box, VMware,
  VirtualBox und auf echter Hardware.
  SNTP (6.2, 19.11.2026; `apps/task_sntp.c` + arcutil.o): eine Anfrage
  (Version 4, Modus 3) an UDP 123, drei Versuche, Antwort Modus 4, Stratum
  0 oder LI 3 = ungültig; Zeit = Sendezeit des Servers + halbe Laufzeit
  (DosQTicks). TZ nach POSIX (Name auch `<+0530>`, Versatz hh[:mm[:ss]],
  Regeln nur `Mm.w.d[/Zeit]`, Süd-Halbkugel über Beginn > Ende); ohne TZ
  CET/CEST. Stellen: auf die nächste gerade Sekunde warten (FAT-Zeit hat
  2-s-Schritte), DosSetDateTime. In QEMU gegen einen NTP-Testserver
  (Python, feste Zeiten) geprüft: Juli/Januar in CET, UTC0, EST5EDT,
  AEST/AEDT, IST-5:30; Umschalten MEZ/MESZ am 29.3. und 25.10.2026,
  EDT/EST am 1.11.; nach dem Stellen Abweichung 0 s; ohne Server
  ERRORLEVEL 1. Testfalle: in CMD ist `<` Umleitung – `SET TZ=<+0530>…`
  geht nur in der CONFIG.SYS. Kein Kernelteil geändert, DosSetDateTime
  wie bei DATE/TIME – kein 86Box-Lauf. Offen: DHCP-Option 42 (NTP-Server).
  Big Lock Teil 6.2 (19.11.2026, docs/BIGLOCK.md „Stand 6.2“): das
  meiste war mit Phase 6 schon da; übrig war die IFS-Brücke. `ireq` liegt
  jetzt im Kontext je Task (kern_ctx), `MOD_DL` entfällt (Laufwerkssperre
  genügt, dl_owner[NDRV] ist frei), ISO9660.IFS hält seinen Zustand in
  vier Plätzen je Gerät (`struct st`, Zeiger `S`, nach jedem rd() neu
  gesetzt, Felder per #define wie bisher benannt; verdrängter Platz hängt
  beim nächsten Auftrag neu ein). Lehre: in QEMU fiel die alte Sperre nicht
  auf (zwei gedrosselte CDs alt wie neu 61 s) – Gewinn ist Struktur, nicht
  Tempo. In QEMU geprüft (s. BIGLOCK.md), kein 86Box (keine Hardware).
  NLOOP 4 -> 8 (Wunsch des Nutzers, 19.11.2026): NBLK 12 -> 16, NKSEG
  20 -> 28 (jedes Abbild braucht ein Kernelsegment; mit 20 waren nach dem
  Start nur 6 frei), Selektoren KCODE2 248h, VWIN 250h, KCODE3 298h,
  KCODE4 2C0h (kern.h, start.asm, build.sh, Prüfung in kernel.c), LOOP=
  in CONFIG.SYS bis LOOP8. Dabei gefunden (alter Fehler): fat.c holte den
  Selektor des EA-Namenscaches (`eac_sel`) erst bei Bedarf – waren die
  Plätze schon von Abbildern belegt, fand fat.c lange Namen nicht mehr
  (XCOPY legte `Ordner 5` zweimal an: ORDNER~1, ~2, dann „Ziel nicht
  anlegbar“). Jetzt holt fat_ksel beide Segmente beim ersten Einhängen.
  In QEMU geprüft: acht ISO-Abbilder + CD, alle Dateien bytegleich, XCOPY
  mit langen Namen, Box auf L:, DOOM 1.9 mit SB (Timedemo läuft), Start
  von Diskette, DriveSpace schreibend (PACKDISK /CHECK sauber), fsck
  sauber; 86Box 386DX/40 4 MB (NE2000, AHA-154x).
  Vom Nutzer in 86Box bestätigt (20.11.2026, P3B-F mit RTL8139 per pcap
  am echten LAN, test-6.2): DHCP, SLAAC, PING -6 www.google.com, TELNET
  zu seinem Postfix über fd00::, FTP passiv gegen test.rebex.net mit
  Binärdownload (MD5 gleich), WGET http über IPv6, SNTP gegen
  de.pool.ntp.org, Kopieren von zwei CD-Laufwerken gleichzeitig (Sperren
  je Gerät), F8, Setup-Disketten (FORMAT C:, SETUP). Dabei: RTL8139 „IRQ
  5 belegt“ – das BIOS gab der PCI-Karte den IRQ der ISA-SB16; mit IRQ 5
  als „Legacy ISA“ im BIOS bekam sie IRQ 9.
  Bemerkt, alt wie neu: in AUTOEXEC.CMD erscheint nach `COMMAND /C DIR F:\
  > X` die Ausgabe eines zweiten `COMMAND /C TYPE … >> X` nicht.

- SMB Stufe 1 erledigt (20.11.2026, `docs/NETZWERK.md` „SMB Stufe 1“):
  `SMBCLI.EXE` (SMB 2.0.2/2.1, NTLMv2 in SPNEGO, Signatur HMAC-SHA256,
  dir/cd/get/put/del/md/rd), `crypto.c` + MD4/MD5/HMAC-MD5, Zufall in
  `apps/rnd.c`; in QEMU gegen Samba 4.19 (signing mandatory) geprüft –
  Testserver: `smbd -D -s /tmp/claude-0/smb/smb.conf` (ncalrpc dir und
  /run/samba anlegen). Offen: Domäne, SMB 3.

- NET USE erledigt (20.11.2026, Entscheidung des Nutzers „Ring 3“ wie
  FUSE; `docs/NETZWERK.md` „SMB Stufe 2“): Kernel `kernel/ufs.c` (KTEXT4,
  FAPI 5Dh `FAPI_UFS`, Laufwerk mit `ufs_driver`, Blockgerät `DRV_UFS`),
  Dienst `SMBCLI --serve X:` (Verzeichnisliste mit 8.3-Ersatznamen im
  Segment, Handles 0–2 zu), `NET.EXE` (Kennwort über eine Datei in
  %TEMP%, EXEC_DETACH). Testskript QEMU `/tmp/claude-0/smb/run2.sh`.
  Wiederverbinden erledigt (Wunsch des Nutzers, Reihenfolge danach:
  Domäne, Sperren, SMB 3): `sconnect`/`reconnect` in SMBCLI, offene Dateien
  neu geöffnet, Auftrag einmal wiederholt; Tests run3.sh/run4.sh (Samba
  mit `pkill smbd` ganz beenden – `-x` trifft das Kind nicht).
  Domäne Stufe 1 Kerberos erledigt (20.11.2026, `docs/NETZWERK.md`
  „Domäne Stufe 1“): `apps/krbcrypt.c` (SHA-1, PBKDF2, AES-256-CTS, RFC
  3961/3962; Rechner-Test `tools/krbtest.*`), `apps/krb5.c` (AS/TGS,
  GSS, Ablage %TEMP%\KRB5CC.DAT, Uhr vom KDC), KINIT/KLIST/KDESTROY,
  SMBCLI `-k`, NET USE von selbst mit Kerberos. Test-DC im Scratchpad
  (Samba-AD ATDOS.TEST, `samba-tool` nur mit `python3.12`, Start
  `/tmp/claude-0/ad/start.sh`, QEMU-Tests `/tmp/claude-0/ad/q/k*.sh`,
  Benutzer test/administrator, Kennwort Geheim123!). SMBCLI-DGROUP danach
  60.618 Byte + 4 KB Stapel – voll. Stufe 2 DOMJOIN erledigt
  (`apps/task_domjoin.c`, LDAP + SASL GSSAPI mit Vertraulichkeit,
  `krb_wrap`/`krb_unwrap`, Ablage `\DOS\SYSTEM\DOMAIN.KEY`; TCPIP gibt
  Puffer im TIME_WAIT ohne Handle sofort frei; Test-DC braucht die SPN
  `ldap/dc1.atdos.test` – `samba-tool spn add` mit python3.12; Test
  `/tmp/claude-0/ad/q/j1.sh`). RC4-HMAC als Rückfall (Konto des Nutzers
  hatte nur RC4: KRB-Fehler 14; geprüft per Testbau nur mit Etype 23).
  Stufe 3 Anmeldung erledigt (21.11.2026, `docs/NETZWERK.md` „Domäne
  Stufe 3“): `LOGON.EXE` (Ticket, KDC-Prüfung über das host-Ticket mit dem
  Rechnerschlüssel, Umgebung über FAPI_SETENV `ENV_CALLER`, Heimlaufwerk
  per LDAP + NET USE), LDAP-Teil von DOMJOIN in `apps/ldapc.c`, DOMJOIN
  setzt msDS-SupportedEncryptionTypes 24, KINIT-Realm aus DOMAIN.KEY/DHCP.
  Test `/tmp/claude-0/ad/q/l1.sh` (homeDirectory des Benutzers test per
  ldbmodify, Freigabe `daten`). HOSTS/HOSTNAME (Anregung des Nutzers,
  21.11.2026): `\DOS\SYSTEM\HOSTS` bzw. `%ETC%\HOSTS` in net_lookup
  (Ring 3, vor dem DNS), `HOSTNAME.EXE` + Datei `HOSTNAME`, FAPI_NET
  `NET_HOSTNAME` (7), COMPUTERNAME; LOGON/HOSTNAME nur auf Diskette 2
  (Diskette 1 voll). Stufe 4 erledigt: `DOMJOIN /RENEW` (Kennwortänderung
  delete+add als Rechner selbst, `pwnew` in DOMAIN.KEY gegen Abbruch,
  LOGON nach 30 Tagen und bei unterbrochenem Wechsel; DOMAIN.KEY 576 Byte,
  524 weiter lesbar). Ausweichen auf andere DCs (krb5.c `krb_kdc_list`/
  `krb_kdc_next`, Adressen des Domänennamens, je 4 s; `docs/NETZWERK.md`
  „Domäne: Ausweichen“; Test mit DC2 + FS1 an der Brücke: `/tmp/claude-0/
  fs/start.sh` (nach Neustart des Containers `net.sh`), `/tmp/claude-0/lk/
  fo/fo.sh`). Sperren über das Netz Stufe 1 erledigt
  (`docs/NETZWERK.md` „SMB Stufe 3“): FAPI 5Eh `FAPI_FILELOCK` -> ufs.c
  `ufs_lock` -> `UFSOP_LOCK` -> SMB2 LOCK, `IFS_LOCKED`/`FAPI_ERR_LOCKED`
  (FFF2h), Box 110Ah reicht an den Kernel weiter (21h). Test zwei QEMU
  gleichzeitig mit `/tmp/claude-0/lk` (LK.COM A/B, go2.sh gegen den
  eigenständigen smbd – der Test-DC verliert Freigabeeinträge, AD-Samba
  dafür anhalten). NET USE /PERSISTENT + /RESTORE (LOGON stellt wieder her, `NETUSE.LST`, ohne Kennwortliste) erledigt (21.11.2026, `docs/NETZWERK.md`, Test `/tmp/claude-0/ad/q/p1.sh 1|2`). Freigabemodi beim Server erledigt (21.11.2026, `docs/NETZWERK.md` „SMB Stufe 4“: `OPEN_DENY*` in CX von FAPI_OPEN/CREATE, `ifs_share` -> `fapi_ufsreq.mask`, SMBCLI `share_of`, `IFS_INUSE`; Test `/tmp/claude-0/sh/go.sh`). SRV (`NET_FAM_SRV`), Ticket erneuern (`krb_renew`/`krb_tgt_fresh`, `KINIT /R`) und SMBCLI -k ausweichen erledigt (21.11.2026, `docs/NETZWERK.md`, Test `/tmp/claude-0/lk/srv/srv.sh`). DOSKERN Stufe 1 (DEM herauslösen) erledigt (21.11.2026): `include/dem.h`, `kernel/dem.c` (KTEXT4), `kernel/redir.c` nur noch Eingang, `kernel/dembox.h`; Kontext `dem_ctx` (4. Block in ctx_tab). DOSKERN Stufe 2 erledigt (21.11.2026): `atdoscm/` -> `\DOS\MDOS\ATDOSCM.SYS` (Real Mode, tiny, an 0060:0000; Verteiler, MCB, SFT/JFT/CDS, EXEC/Ende, CON, Strg+C über `ctrlc_stub`), Dateien über INT E0h 30h (redir.c `redir_cm`), E0h 31h = eigener Kern (`box_cm`, v86_fgbox zählt ihn als DOS-Box), kernel.c `load_cm`, DOSBOX.INI `DOS_KERNEL=ATDOSCM.SYS` (Vorgabe bleibt FreeDOS), BOXSHELL `owncm` ohne Redirector/CDS-Abgleich; geprüft QEMU (FreeCOM, MEM, Digger, DOOM 1.9 Timedemo mit SB) und 86Box 386DX/40 – Test-VM `/tmp/claude-0/86b/cm386`. Lehre: FreeDOS-MEM fragt UMBs mit 5803h BX=1 – ohne UMBs Fehler 1, sonst „UMB Kette beschädigt“. Stufe 3 erster Teil (21.11.2026): `tools/bioscmp.sh DIR cm` – DOS-Teil gleich MS-DOS 6.22; FCB (`atdoscm/fcb.c`), DPB-Liste LoL+0 (fehlte: `MEM /D` hing), UMBs per XMS 10h wie DOS=UMB (SC-Block 9FFFh, 5803h); geprüft QEMU + 86Box 386DX/40. Stufe 5 (Entscheidung des Nutzers, 21.11.2026: „Stufe 5“): ATDOSCM.SYS ist Vorgabe aller Boxen (kernel.c `BOX_DOS`), FreeDOS über `DOS_KERNEL=FREEDOS.IMG` in DOSBOX.INI (Rückfall, wenn die Datei fehlt); dafür DOS=HIGH vorgezogen – ATDOSCM als DOS-EXE gelinkt (CGROUP Code ab Offset 10h nach FFFF:0010, DGROUP mit Segment LTEXT = Eingänge unten bei 0060), A20 beim Programmstart aus (EXEPACK), INT-21h-Eingang schaltet bei Umlauf ein; MSCDEX im INT-2Fh-Eingang von ATDOSCM (BOXSHELL hängt sich bei `owncm` nicht ein); `tools/bioscmp.sh DIR fd` = FreeDOS-Box. Stufe 3 Rest (21.11.2026): 5Eh/5Fh, INT 2Fh 12xxh (`atdoscm/dosint.c`), Rahmen wie SAVE_WORLD, Kern ab 0070h, LoL bei DS:0026h (MS-DOS-MEM liest über 2F 1203h an festen Stellen), LoL+63/66/68 wie FreeDOS. Lehre: MS-DOS-MEM als Maßstab in derselben Box laufen lassen (MKDOSIMG aus `/tmp/claude-0/vcmp/s-ms622.img`, `[MEM.EXE] DOS_KERNEL=V.IMG`). Lehre: in Watcom-C stehen Eingänge aus LTEXT als `extern char x[]` (Datensymbol `_x`), nicht als Funktion – sonst falscher Bezug. Stufe 4 (21.11.2026): INT 24h/25h/26h, `\DOS\MDOS\CONFIG.SYS` der Box (`atdoscm/config.c`: DEVICE=/DEVICEHIGH= für Zeichentreiber, BUFFERS=, BREAK=), LOADHIGH über `mem_alloc_prog`; geprüft QEMU, 86Box 386DX/40 und DX4-100 (Test-VM `/tmp/claude-0/86b/cmdx`). Lehre: DOS/4GW sucht in der IVT zwei gleiche benachbarte Vektoren als freie Plätze und kreist sonst ewig – 60h–66h stehen wie beim BIOS auf 0. DOSKEY (von MS-DOS) und COMMAND.COM 4.0 (`msdos4/COMMAND4.COM`, MIT, gebaut mit `tools/msdos4.sh` in dosbox-x, Patch nur der Versionsprüfung; Platte und Setup-Diskette 3, `HDMDOS`) erledigt, Stufe 4 abgeschlossen. Netz in der Box Teil 1 (23.11.2026, `docs/DOSKERN.md` „Stand N1“): `DEM_NETINFO` (24), Box-Kern beantwortet 2Fh 1100h/B800h/B809h, 21h 5E00h, 5F02h/05h und 4409h für NET-USE-Laufwerke (fern, CDS 8000h) – nur mit Netz, Stand je EXEC (`net_sync`); geprüft QEMU + 86Box 386DX/40 NE2000 gegen Samba (Testprogramm im Scratchpad). COMMAND.COM 4.0 deutsch (`msdos4/patches/german.patch`, eigene Übersetzung; `<DIR>` bleibt wie im deutschen MS-DOS, Wunsch des Nutzers), dafür im Box-Kern 6523h, 2F 122Eh, INT-24h-Fehler vorab, Abbrechen bei eigenem Elternprozess; `drive_ok` legte die CDS beim Start bekannter Laufwerke nie an (DIR A: ohne Diskette zeigte C:). PATH aus der AUTOEXEC.BAT ohne `\DOS\MDOS`: BOXSHELL stellt es voran (`ab_mdos`, `BOXAUTO.BAT` bei /K). Lehre: Fehler in COMMAND 4.0 vorher mit der englischen Fassung gegenprüfen – alle drei Hänger lagen im Kern. Box-Kern auf dem 386 schneller (vom Nutzer gemeldet, 22.11.2026: MEM träge, Build 1008): FreeDOS-MEM liest MEM.DE byteweise, jedes Byte war ein Weg über INT E0h 30h in den Kernel – `atdoscm/file.c` hat jetzt einen Lesepuffer (1 KB, `rc_buf`; Lesen unter 512 Byte, jeder andere DEM-Aufruf verwirft ihn), `entry.asm` schaltet beim Stapelwechsel nicht mehr CLI/STI (MOV SS sperrt den nächsten Befehl ohnehin; ohne VME je eine Falle). Gezählt in QEMU: Fallen je MEM 50.177 -> 27.401, DEM-Aufrufe 5.200 -> 86; 86Box 386DX/40 4 MB: vier MEM 46 s -> 22 s, Ausgabe gleich, BIOSCMP unverändert, Box-Kern 1 KB größer. Danach (Nutzer: „Gedenksekunde“ vor der Ausgabe): FreeDOS-MEM liest MEM.DE in kitten.c Byte für Byte – `freedos/patches/mem-kitten.patch` (512-Byte-Blöcke, tools/freedos.sh wendet ihn an); Box-Kern ohne STI beim Eintritt (IF nur beim Warten auf Tasten, con.c `vsti`) und ohne CLI beim Rücksprung (erst Stapel zurück, dann InDOS), `bint` holt die Flags per LAHF statt PUSHF. Fallen je MEM 27.401 -> 3.172; 86Box 386DX/40: vier MEM 22 s -> 6 s. Dabei behoben (Fehler aus Build 1010): der Lesepuffer lieferte bei Lesen über sein Ende nur den Rest – Programme werten das als Dateiende (DOOM: „W_ReadLump: only read 96 of 132“); jetzt Schleife bis voll. Geprüft QEMU (DOOM-Timedemo, MEM, BIOSCMP gleich, Strg+C wie vorher) und 86Box 386DX/40. INT 25h/26h fertig wie MS-DOS 7 (Nutzer, 22.11.2026): Laufwerkssperre 440Dh 4Ah/6Ah (DEM `DEM_DLOCK` = FAPI_OPENDRIVE mit Sperre, Handle je Box in `struct rbx`), Schreiben `DEM_ABSWRITE`, 7305h, INT 25h/26h auf FAT32 0207h; Box-Kern `dlock_fn`/`dlock_end`/`abs7305` (dosint.c). Einzelheiten und Prüfung in `docs/DOSKERN.md` (INT 25h/26h). Grenze: Laufwerk mit SWAPPER.DAT oder LOOP-Abbild nicht sperrbar. LOCK/UNLOCK wie MS-DOS 7 (Hinweis des Nutzers: NT-Installation über eine Win98-Startdiskette): `apps/lock.asm` (Diskette 3), Sperre gehört der Shell (DX 4C4Bh), DEM sperrt mit `DRV_OPEN_OWNER` – der Besitzer darf weiter Dateien benutzen (`vol[].locked` = Task + 2). Lange Dateinamen in der Box (INT 21h 71xxh) und 440Dh 0871h (Wunsch des Nutzers, 22.11.2026): `atdoscm/lfn.c`, DEM `DEM_LPATH`/`DEM_LFIND`/`DEM_FCLUS`, alte Aufrufe nehmen lange Pfadteile wie Windows 95 (`is_long`); Einzelheiten und Prüfung (QEMU, 86Box 386DX/40 FAT32) in `docs/DOSKERN.md`. Dafür FREEDOS.IMG auf Setup-Diskette 3 (Diskette 2 war voll). DEFRAG von MS-DOS 6.22 in der Box (Frage des Nutzers, 22.11.2026): 2Bh/2Dh prüfen das Datum (DESQview-Abfrage), echter DPB/BPB aus dem Bootsektor, 440Dh 0867h, 21h 55h, Blocktreiber im DPB, FASTOPEN-Tabelle bei DS:0D30h – DEFRAG liest FAT und Verzeichnisse, meldet dann aber noch „FASTOPEN entdeckt“ (zurückgestellt – Entscheidung des Nutzers, 25.11.2026: „nicht wichtig“; `docs/DOSKERN.md`). Testprogramm im Scratchpad `/tmp/claude-0/s5/abs` (DSK.COM, r86.sh). SMB 3 kommt in 6.4 (Entscheidung des Nutzers, 21.11.2026), zusammen mit dem eigenen Box-Kern – SMBCLI/NET USE können 3.0/3.0.2/3.1.1 mit AES-GMAC/-CMAC, Prüfung der Server-Signaturen, VALIDATE_NEGOTIATE (3.0.x) und Verschlüsselung AES-128/-256 GCM/CCM (`apps/smb3c.c`, SHA-512 in `apps/sha512.c`; `docs/NETZWERK.md` „SMB 3“; Test `/tmp/claude-0/smb/go3.sh` mit smb.conf-Zusätzen, nach Container-Neustart vor dem Test-DC `/tmp/claude-0/fs/net.sh`). Lehre: DGROUP von SMBCLI ist voll – große Puffer, die nur kurz leben, hinten in `tx` legen. NET wie Windows (Wunsch des Nutzers, 22.11.2026; `docs/NETZWERK.md` „NET wie unter Windows“): HELP/HELPMSG/CONFIG/STATISTICS/TIME in NET.EXE (Zeitzone über `apps/tz.c`, aus SNTP), VIEW über `SMBCLI --view` (srvsvc per DCE/RPC), USER/GROUP/ACCOUNTS /DOMAIN in `NET1.EXE` (LDAP); NET/NET1 auf Setup-Diskette 3 (`HDDOS3`; NET1 seit 27.11.2026 als Hilfsprogramm in `\DOS\SYSTEM`, `HDSYS3`, Wunsch des Nutzers). SMBCLI `-m SMB2` / NET USE `/NOSIGN` (22.11.2026, für 5.x gebaut, gleiche Dateien): nur SMB 2.0.2/2.1, signiert nur auf Verlangen des Servers – auf dem SCAT 1 MB in 38 s statt ~9 min (SMB 3.1.1); SMBCLI danach 64.428 Byte. NET sucht SMBCLI/NET1 zuerst in \DOS des COMSPEC-Laufwerks, dann im PATH (`prog_path`; vorher scheiterte NET USE nach dem Start von Diskette 1, gefunden auf 5.x, 22.11.2026). Tests `/tmp/claude-0/ad/q/kn.sh`, `ku.sh` (Test-DC). Z: als Netzlaufwerk (auf 5.x gemeldet, 22.11.2026): das Vorlade-Laufwerk der CONFIG.SYS (PRE_DRIVE) blieb nach dem Start gesperrt (DIR Z: „Ungültiges Laufwerk“) – die Prüfungen gelten nur noch, solange `pre_on` steht (`IS_PRE`, kern.h); in QEMU geprüft. ISA-DMA über 16 MB (Frage des Nutzers, 22.11.2026: 386/486 mit mehr als
16 MB und ISA-Karten): alles, was ein ISA-Gerät per DMA anfasst, kommt
aus mem_alloc_low/kseg_dma (DMABUF je Task, Schreibpuffer, Spurpuffer,
SB-Puffer, Auslagerungspuffer). Zwei Lücken für ISA-Busmaster (AHA-154x/
BusLogic, 24 Bit) behoben: Treiber kommen jetzt unter 16 MB (load_image
nimmt für FX_FLAG_DRIVER mem_alloc_low, sonst Rückfall) – AHA154X.SYS legt
Mailboxen/CCBs in sein DS; bc_wb ohne Task-Kontext schreibt Blöcke über
16 MB über einen eigenen 512-Byte-Puffer unter 16 MB (`bc_bsel`, nur bei
mehr als 16 MB RAM angelegt). Geprüft in 86Box (486SP3C, 32 MB, AHA-1542C,
Start von der Adaptec-Platte) mit einem Testbau, der alles ab 20 MB
vergibt und bc_wb immer ohne Kontext schreibt: vorher „Startpartition
nicht gefunden“, jetzt XCOPY \DOS (158 Dateien) gleich, fsck sauber.
Testfalle: das Board 486SP3 hat einen NCR 53C810 eingebaut – eine Platte
an „SCSI-Bus 0“ hängt dort am NCR, nicht am Adaptec.
Startmeldung der Auslagerungsdatei (Wunsch des Nutzers, 22.11.2026: auf den 386 mit 2/4 MB überraschte die von selbst angelegte Datei): ohne SWAPPATH= steht darunter „(wenig RAM; SWAPPATH=OFF in CONFIG.SYS schaltet sie ab)“ (swap.c); in QEMU mit 4 MB geprüft.

- TLS Stufe 1 erledigt (20.11.2026, Stand und Prüfung in
  `docs/NETZWERK.md` „TLS“): `apps/crypto.c` (SHA-256, HMAC, PRF, AES-GCM,
  X25519 – 286-Code, `mul16`, auf dem Rechner per `tools/cryptotest.*`
  gegen Python geprüft), `apps/tls.c` (TLS 1.2 ECDHE-X25519 + AES-128-GCM,
  EMS, SNI), WGET https mit `--no-check-certificate`; FAPI 5Ch
  `DosRandom` (Entropie-Pool, start.asm `ENTMIX` in irq1/irq_common).
  Testfalle: für ECDSA-Zertifikate muss secp256r1 in supported_groups
  stehen. Stufe 2 erledigt (`apps/pki.c`: SHA-384/512, Montgomery-RSA
  bis 4096 PKCS#1/PSS, ECDSA P-256/P-384, X.509; Kette gegen
  `\DOS\SYSTEM\CACERT.PEM` aus `certs/cacert.pem` – Mozilla über curl,
  MPL-2.0 –, Name, Gültigkeit ±1 Tag; WGET prüft jetzt standardmäßig,
  `--ca-certificate=`; geprüft Rechner `tools/pkitest.*` 469 Fälle, QEMU
  mit Test-CA, 86Box 386). Testfalle: in Watcom gilt `__far` in
  `const u8 FAR *a, *b;` nur für `a` – jeden Zeiger einzeln vereinbaren.
