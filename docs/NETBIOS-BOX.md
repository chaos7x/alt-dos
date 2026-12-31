<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# NetBIOS in der DOS-Box (Teil 2, „N2“)

Stand: 21.12.2026, Weg A freigegeben (Nutzer, 21.12.2026); Stufen
N2a–N2e umgesetzt (ab Abschnitt 8), Mailslots und Nachrichten seit 6.9 (Abschnitt 14), auch `NetBios*` für FAPI- und
OS/2-Programme samt `NETAPI.DLL`; auf `main`, nicht im Zweig `6.6`. Anlass: MSD zeigt in der Box
„NetBIOS Present: No“ (Meldung des Nutzers, 86Box, ATDOSCM). Wunsch
des Nutzers: „man sucht die maximale Kompatibilität“ – NetBIOS soll in
jeder Box da sein, ohne dass man den MS Client 3.0 lädt.

Vorgeschichte: Teil 1 (Redirector-Antworten, `docs/DOSKERN.md` „Netz in
der Box“) ist seit 23.11.2026 da. Teil 2 ruhte („Reicht erst einmal“,
09.12.2026); stattdessen kam die virtuelle NE2000 (`VNE2000.SYS`,
18.12.2026), mit der der MS Client 3.0 sein eigenes NetBIOS (NMTSR)
mitbringt. Messungen am MS Client: `project-files/konzepte/
netbios-referenz.md` (Kurzfassung unten).

## 1. Was gebraucht wird

- **Erkennung**: MSD und andere Programme prüfen NetBIOS, indem sie über
  INT 5Ch einen ungültigen Befehl (7Fh) schicken – ist NetBIOS da, kommt
  Fehler 03h („ungültiger Befehl“) zurück, sonst bleibt das NCB
  unberührt. Dazu INT 2Ah AH=00h (Netz installiert) – das beantwortet
  Teil 1 schon.
- **Benutzer**: Programme, die NetBIOS direkt sprechen – Mehrspieler-
  Spiele der Zeit, Chat/Nachrichten (NET SEND-artig), Host-Emulationen,
  Datenbanken mit eigenem Server (Btrieve, Clipper-/Paradox-Netz),
  Lotus Notes 2/3, Backup- und Fernwartungsprogramme. Laufwerke laufen
  nicht darüber: Der Redirector des MS Client ruft NetBIOS nicht über
  INT 5Ch (gemessen, 09.12.2026), und in der Box kommen Netzlaufwerke
  ohnehin über NET USE von AT-DOS.
- **Draht**: NetBIOS über TCP/IP nach RFC 1001/1002 (NBT), wie Windows
  und Samba – Namensdienst UDP 137 (Rundruf und WINS), Datagramme UDP
  138, Sitzungen TCP 139. NetBEUI (eigenes Protokoll ohne IP) nicht:
  braucht Rohzugriff auf die Karte und trägt nur im eigenen Segment.
  Gegenstellen: Samba (DCs des Nutzers), Windows, andere AT-DOS-Rechner.

## 2. Wege (Abwägung)

| | Weg | Dafür | Dagegen |
|---|---|---|---|
| A | **Dienst in Ring 3** (`NETBIOS.EXE`, FAPI) + Box-Modul `VNETBIOS.SYS` | Ein NetBIOS je Rechner wie bei NT/OS/2 (ein Namenstisch, Port 137/138/139 einmal); alle Boxen gleichzeitig; später auch Win16 (`NetBIOSCall`, KERNEL.103, heute Attrappe) und FAPI-Programme; wie SMBCLI im Ring 3, läuft in 7.0 weiter | Kleine Kernelbrücke Box -> Dienst nötig (wie `ufs.c`) |
| B | TSR in der Box (`NBT.COM`), spricht die Sockets über INT E0h 23h | Kein Kernelcode | Kostet jeder Box 20–40 KB unten; Port 137/139 kann nur eine Box binden; Arbeit im Takt-Interrupt der Box |
| C | Alles im Box-Modul (Ring 0) | Kein Dienst | Sockets gehören immer einem Task – das Modul hätte sie nur im Namen einer Box (endet die Box, ist der Namenstisch weg); viel Protokollcode im Ring 0 |

**Empfehlung A.** Es ist der Weg von NT (VDD `vdmredir`/`netbios` ->
ein NetBIOS des Systems) und OS/2 (VNETBIOS.SYS -> NETBIOS des LAN
Managers), passt zur Entscheidung „SMB im Ring 3“ und zur 7.x-Linie
(Dienste in Ring 3, `docs/KERNEL-7X.md`).

## 3. Aufbau (Weg A)

```
 Box: Programm --INT 5Ch--> Stummel F000 --Falle--> VNETBIOS.SYS (Ring 0)
                                                         |  NCB kopieren
                                     Kernel: Warteschlange NBQ (KTEXT4/5)
                                                         |  NBQ_GET / NBQ_PUT
                                         NETBIOS.EXE (Ring 3, Sockets)
                                          UDP 137 / UDP 138 / TCP 139
```

- **`VNETBIOS.SYS`** (Box-Modul, `DEVICE=` wie VMOUSE): hängt INT 5Ch
  (und INT 2Ah 01h/04h, „Befehl über INT 2Ah“, wie Windows es nimmt)
  ein. Prüft das NCB (64 Byte), kopiert es mit dem Puffer in die
  Schlange und
  - **mit Warten** (Bit 7 von Befehl 0): legt die Box schlafen, bis die
    Antwort da ist (wie ein Treiberauftrag; Strg+C/Box-Ende brechen ab);
  - **ohne Warten**: setzt `NCB_RETCODE`/`NCB_CMD_CPLT` = FFh, kehrt
    sofort zurück; kommt die Antwort, schreibt das Modul Rückgabe,
    Länge, LSN, Namen und Daten in den Box-Speicher und ruft die
    POST-Routine (`NCB_POST`, ES:BX = NCB, AX = Rückgabe, mit IRET-Rahmen
    wie bei echter Karte) über `VS_CBARM`; ohne POST pollt das Programm
    `NCB_CMD_CPLT`.
  - Box endet: alle Namen, Sitzungen und offenen Aufträge dieser Box
    beim Dienst abmelden (Ereignis an den Dienst).
  - Steht der Vektor nicht mehr auf unserem Stummel (MS Client/NMTSR
    geladen), geht INT 5Ch an dessen NetBIOS – beide stören sich nicht
    (der MS Client hat über die VNE2000 eine eigene IP-Adresse).
- **Kernelbrücke `NBQ`** (neu, klein, nach dem Muster von `ufs.c`):
  ein Dienst meldet sich an (`FAPI_NBQ` neu in `fapi_abi.h`), holt
  Aufträge (`NBQ_GET`, wartet ohne Kernelsperre, mit Frist für die
  Zeitgeber des Dienstes) und antwortet (`NBQ_PUT`, mit Folgenummer).
  Je Auftrag: Box/Task, NCB-Kopie, Puffer bis 64 KB in einem eigenen
  Segment. Ohne Dienst antwortet das Modul selbst: 7Fh -> 03h, RESET
  und ADAPTER STATUS örtlich, alles andere „Schnittstelle belegt/
  nicht bereit“ (Fehler 23h/40h) – MSD zeigt dann trotzdem „Yes“.
  Die Schlange ist allgemein gehalten (Auftrag = Kopf + Puffer), damit
  später IPX (NWLINK in der Box) oder Win16 `NetBIOSCall` sie mitnutzen.
- **`NETBIOS.EXE`** (FAPI-Dienst in `\DOS\COMMAND`, gestartet aus AUTOEXEC.CMD
  bzw. von `NET START NETBIOS`, losgelöst wie SMBCLI): ein Namenstisch
  für den Rechner (je Eintrag: Name, Nummer, Gruppe/eindeutig, Besitzer-
  Box), bis 32 Sitzungen, Datagramm-Empfangsaufträge. Hält SELECT über
  die Sockets und die Schlange.

## 4. Befehle (NCB) und NBT

| NCB | Befehl | NBT |
|---|---|---|
| 32h RESET | Tische der Box leeren, Größen setzen | – |
| 33h ADAPTER STATUS | örtlich: MAC, Namen; fern: Name -> | Knotenstatus (NBSTAT, UDP 137) |
| 30h/36h ADD (GROUP) NAME | Namen eintragen | Registrierung: Rundruf 3× bzw. WINS, Verteidigung bei fremder Anfrage |
| 31h DELETE NAME | | Freigabe |
| 10h CALL / 11h LISTEN | Sitzung auf / warten | Name auflösen (Rundruf + WINS, LMHOSTS), TCP 139, Session Request; LISTEN = Annahme auf 139 |
| 14h/15h/17h SEND/RECEIVE/CHAIN SEND, 71h/72h SEND NO-ACK | Daten | Session Message (Länge 17 Bit) |
| 16h RECEIVE ANY | | |
| 12h HANG UP, 34h SESSION STATUS | | |
| 20h/21h SEND/RECEIVE DATAGRAM, 22h/23h BROADCAST | | UDP 138 (Direkt-/Gruppen-/Rundruf-Datagramm, Fragmente) |
| 35h CANCEL, 70h UNLINK, 7Fh | | |
| 78h/79h FIND NAME (NetBIOS 3.0) | | Namensabfrage |

- **Ein Adapter (LANA 0).** Namenstisch 16 + 1 Einträge je Box
  (Vorgabe wie IBM, Name 1 = fester Knotenname aus der MAC), Sitzungen
  bis 32 je Box, Grenzen über RESET wie üblich.
- **Rechnername**: der AT-DOS-Name (`HOSTNAME`, Domäne `NAME$`) wird beim
  Start des Dienstes als `NAME<00>` angemeldet – damit findet man den
  Rechner auch mit `nmblookup`/NET VIEW, wenn kein Box-Programm läuft.
  Antworten auf Knotenstatus wie Windows (Namen + MAC).
- **WINS**: Adresse aus der Konfiguration des Netzes (DHCP Option 44,
  sonst `NBNS=` in `\DOS\SYSTEM\TCPIP.INI` o. ä. – wo es heute die DNS-
  Server gibt), `LMHOSTS` wie HOSTS. Bereich (Scope) leer, auf Wunsch
  einstellbar.
- **Firewall**: eingehend 137/138/139 nur, solange der Dienst läuft
  (Regel je Programm, wie die übrigen Dienste).

## 5. Stufen

1. **N2a Erkennung + örtlich**: Box-Modul mit Stummel, 7Fh -> 03h,
   RESET, ADAPTER STATUS örtlich, ADD/DELETE NAME nur im Tisch, ohne
   Dienst. Ergebnis: MSD „NetBIOS Present: Yes“.
2. **N2b Brücke + Namensdienst**: `NBQ`, `NETBIOS.EXE`, Registrierung/
   Abfrage/Verteidigung, Knotenstatus, WINS, LMHOSTS, FIND NAME,
   ADAPTER STATUS fern.
3. **N2c Datagramme**: UDP 138, Rundruf, RECEIVE (BROADCAST) DATAGRAM.
4. **N2d Sitzungen**: CALL/LISTEN/SEND/RECEIVE/HANG UP/SESSION STATUS,
   mit und ohne Warten, POST-Rückrufe, CANCEL.
5. **N2e (freigegeben 21.12.2026, Win16-Teil umgesetzt)**: Win16 `NetBIOSCall` und eine FAPI-
   Schnittstelle (`NetBios*` wie der LAN Manager von OS/2) über denselben
   Dienst; Rückport 5.x prüfen (die 5.x-Box ist eine echte DOS-Box ohne
   Module – dort ginge nur ein TSR nach Weg B).

## 6. Prüfung

- MSD 2.11 (Windows 3.1 des Nutzers): „NetBIOS Present: Yes“ in
  ATDOSCM- und MS-DOS-6.22-Box.
- Eigenes Prüfprogramm `NBTEST.COM` (in `tests/`, nicht auf den
  Disketten): alle Befehle mit und ohne Warten/POST, gegen Samba 4.19
  auf dem Rechner (QEMU-Tap/Brücke wie bei VNE2000): `nmblookup -A`
  sieht die Namen der Box, `nmblookup NAME` findet sie, Sitzung zu Samba
  139 mit Session Request (positive Antwort), Datagramm von
  `nmblookup`/`smbclient` kommt in RECEIVE DATAGRAM an, zwei Boxen
  sprechen über NetBIOS miteinander (CALL/LISTEN, lokal und über das
  Netz zwischen zwei QEMU).
- 86Box n386 (NE2000) und P3B-F: dasselbe – Netz und Zeitverhalten
  (Pflicht: Hardware im Spiel).
- Ein echtes NetBIOS-Programm der Zeit als Prüfstein (Vorschlag: ein
  Mehrspielerspiel mit NetBIOS-Modus oder ein Chat-Programm; Auswahl
  des Nutzers).

## 7. Entscheidungen

- Weg A (Nutzer, 21.12.2026).
- Der Dienst läuft immer mit, wenn TCP/IP geladen ist (wie bei Windows
  „NetBIOS über TCP/IP aktiviert“), abschaltbar – Vorschlag, gilt bis
  der Nutzer anders entscheidet.

## 8. Stand N2a (21.12.2026)

- `drivers/vnetbios.c` -> `VNETBIOS.SYS` (Diskette 5, `tools/treiber.def`
  Klasse BOX, Erkennung NETZ: SETUP trägt es ein, wenn es ein Netz gibt).
  Meldet sich mit `DH_VDDREG` für INT 5Ch an; der Monitor reicht jetzt
  jeden Interrupt, den er nicht selbst kennt, an ein Modul weiter, das
  den Vektor angemeldet hat (`kernel/v86.c` `svc`, `default`).
- **Vektor**: Microsofts Erkennung (LAN-Handbuch; MSD) sieht nach, ob
  INT 5Ch gesetzt ist und nicht ins BIOS-Segment F000h zeigt, und schickt
  dann 7Fh. Der Kernel stellt alle Vektoren auf Stummel bei F000:n*4. Das
  Modul setzt beim Anlegen der Box 5Ch auf EF00:1170 – dieselbe Stelle
  wie F000:0170, aber ein anderes Segment (wie EMS F060:0020). Ohne
  Modul bleibt F000:0170, also „kein NetBIOS“.
- Befehle: 7Fh (und jeder unbekannte) -> 03h, RESET (Sitzungszahl aus
  NCB_LSN), ADAPTER STATUS `*` (60-Byte-Kopf wie IBM, MAC vorerst lokal
  verwaltet 02-41-54-4E-42-Box, 06h bei zu kurzem Puffer), ADD NAME/ADD
  GROUP NAME (Nummern 2–254, 0Dh doppelt, 0Eh voll, 15h ungültig),
  DELETE NAME, SESSION STATUS (keine Sitzungen), CANCEL (24h), UNLINK,
  LANA ≠ 0 -> 23h. Bis zum Dienst: Sitzungsbefehle 08h, CALL/FIND NAME
  14h, LISTEN/Datagramme 40h, fremder ADAPTER STATUS 05h. Ohne Warten
  (Bit 7) ist der Befehl bei der Rückkehr fertig; POST folgt mit N2d.
  Aufrufe aus dem PM ohne Übersetzung (DPMI) gehen am Modul vorbei.
- Geprüft mit `tests/netbios/nbtest.asm` (`NBTEST.COM`, alle Befehle
  oben, Ausgabe je Befehl AL/Rückgabe/CPLT/Nummer): QEMU in der Box mit
  ATDOSCM und mit FreeDOS, 86Box n386 (386DX/40, 4 MB, AHA-154xC) mit
  ATDOSCM – alle Werte wie erwartet, Vektor EF00:1170. MSD 2.11 (von
  der MS-DOS-6.22-Diskette 1 des Nutzers, `MSD /F Datei < Eingaben`) in
  der ATDOSCM-Box: „Network Detected: Yes“, „NetBIOS Present: Yes“,
  „NetBIOS INT 5C Address: EF00:1170“ (QEMU).

## 9. Stand N2b (21.12.2026)

- **Kernelbrücke** `kernel/nbq.c` (KTEXT5): 16 Aufträge, Tabelle und
  NCB-Kopien in einem Kernelsegment (DGROUP ist voll), angelegt bei
  `NBQ_REG`. Box-Seite über `VS_NBQ` (`include/vdd.h`): `NBQ_POST`
  kopiert das NCB und weckt den Dienst, `NBQ_WAIT` legt die Box schlafen
  (`kf_ufs_block`, wie ein Netzlaufwerk), `NBQ_GONE` beim Ende der Box.
  Dienst-Seite über `FAPI_NBQ` 73h (`include/fapi_abi.h`): `NBQ_GET`
  ohne Kernelsperre (`fapi_nolock` nur für GET), `NBQ_XFER` liest und
  schreibt nur in der Box des laufenden Auftrags, `NBQ_DONE` schreibt
  das NCB zurück. Box-Speicher nur über `v86_xfer` und nur, solange
  der Box-Code geladen ist (`k3_on`, `docs/BOXCODE-BEDARF.md`): ein
  Auftrag lebt nie länger als seine Box. Endet der Dienst, bekommen
  offene Aufträge 40h; endet eine Box, verwirft der Kernel ihre
  Aufträge.
- **Modul**: reicht jedes gültige NCB (LANA 0, nicht 7Fh) an den Dienst;
  mit Warten schläft die Box bis `NBQ_DONE` (AL = NCB_RETCODE), ohne
  Warten setzt es NCB_RETCODE/NCB_CMD_CPLT = FFh und kehrt zurück. Ohne
  Dienst (oder Schlange voll) antwortet es wie in N2a.
- **Dienst** `NETBIOS.EXE` (`apps/task_netbios.c`, Diskette 5,
  `RUN=NETBIOS.EXE`): wartet beim Start bis 2 min auf eine IPv4-Adresse
  (DHCP), bindet UDP 137, meldet den Rechnernamen als `NAME<00>` an.
  Ein Thread: die Schleife holt abwechselnd Aufträge der Boxen
  (`NBQ_GET` ohne Warten) und Pakete von UDP 137 (bis 20 ms); wartet der
  Dienst auf eine Antwort aus dem Netz, beantwortet er eingehende
  Anfragen weiter. Namenstisch 72 Einträge, 16 je Box. (Erst gebaut mit
  zwei Threads und RAM-Semaphore: in QEMU gut, in 86Box n386 #SS im
  Dienst – mit einem Thread ohne Sperren ist das weg und einfacher.)
  Namensdienst nach RFC 1001/1002 als B-Knoten
  (Rundruf ins eigene Netz, a.b.c.255, 3 × 750 ms wie Windows), mit
  `/WINS:a.b.c.d` erst WINS (2 × 1,5 s, WACK beachtet). ADD NAME prüft
  erst die eigenen Boxen (eindeutiger Name einer anderen Box -> 16h,
  Gruppen teilen sich), dann das Netz (Einspruch -> 16h). Eingehend:
  Abfrage eines eigenen Namens -> positive Antwort, Anmeldung eines
  eigenen eindeutigen Namens -> Einspruch (ACT_ERR), Knotenstatus ->
  alle Namen + MAC. Auflösen (FIND NAME, ADAPTER STATUS fern, CALL):
  eigene Boxen, `LMHOSTS` (Ort wie `HOSTS`: `%ETC%` bzw.
  `X:\DOS\SYSTEM`), WINS, Rundruf. ADAPTER STATUS fern = Knoten-
  status-Anfrage, umgesetzt in den IBM-Aufbau (Nummern ab 2, Status
  aus den NBT-Flags). FIND NAME: 1 Knoten, Absender-IPv4 in den
  letzten vier Byte der Adressfelder. Bis N2c/N2d: CALL auf einen
  gefundenen Namen 12h, sonst 14h; LISTEN/Datagramme 40h.
- **Firewall**: der Dienst trägt `ALLOW NETBIOS.EXE UDP 137-138` aus
  dem eigenen Netz ein (nur im Speicher; `FIREWALL /LOAD` aus
  AUTOEXEC.CMD setzt die Regeln zurück, der Dienst prüft sie bei jedem
  Auftrag und alle 10 s).
- **TCP/IP**: `TCPIP.SYS` nahm bisher nur 255.255.255.255 als Rundruf
  an und schickte a.b.c.255 per ARP ins Leere. Samba und Windows rufen
  NetBIOS-Namen aber ins eigene Netz – jetzt geht beides
  (`net_bcast` in `net/tcpip.c`, nur UDP).
- Geprüft: QEMU (RTL8139, Tap + Brücke) gegen Samba-nmbd: ADD NAME
  `NBBOX1` 00h, ADD NAME `SAMBAPI<00>` -> 16h (Einspruch von Samba),
  FIND NAME `SAMBAPI<20>` 00h, ADAPTER STATUS `SAMBAPI` 00h mit 7 Namen
  (`__MSBROWSE__`, Gruppe/Domäne), ADD NAME ohne Warten (CPLT FFh, dann
  00h). Von außen: `nmblookup ATDOS` (Rundruf und unicast) antwortet,
  `nmblookup -A` zeigt `ATDOS<00>`, `NBBOX1<20>`, `NBBOX2<20>` und die
  MAC.
  86Box n386 (386DX/40, 4 MB, AHA-154xC, NE2000 ISA 300h/IRQ 10, SLiRP
  ohne NBT-Gegenstelle): alle Befehle laufen über den Dienst (CALL auf
  einen eigenen Namen 12h), ADD NAME ohne Einspruch, ohne Warten FFh ->
  00h, kein Absturz. Offen: warum der Dienst mit zwei Threads in 86Box
  #SS bekam (Thread-Wechsel im Kernel oder eigener Fehler) – lohnt eine
  Gegenprobe mit THRTEST in 86Box.

## 10. Stand N2c (21.12.2026)

- **Datagramme** über den NBT-Datagrammdienst (RFC 1002 4.4, UDP 138):
  SEND DATAGRAM (20h), SEND BROADCAST DATAGRAM (22h), RECEIVE DATAGRAM
  (21h, für eine Namensnummer oder FFh = alle Namen der Box), RECEIVE
  BROADCAST DATAGRAM (23h). Daten bis 512 Byte (wie NetBIOS), längere
  -> 01h; Puffer zu klein -> 06h mit den ersten Bytes. Absendername
  steht nach dem Empfang in NCB_CALLNAME.
- Senden: zuerst an die eigenen Boxen (offene RECEIVE der Box, die den
  Zielnamen hat; Rundruf an alle offenen RECEIVE BROADCAST, auch der
  sendenden Box). Ist der Zielname eindeutig hier, geht nichts ins Netz.
  Sonst: eindeutiger Name, den LMHOSTS/WINS/Rundruf auflöst -> DIRECT
  UNIQUE (10h) direkt an dessen Adresse; Gruppe oder unbekannt -> DIRECT
  GROUP (11h) als Rundruf; SEND BROADCAST -> BROADCAST (12h) an a.b.c.255.
- Empfang: ganze Datagramme (Bruchstücke verwirft der Dienst, eigene
  Pakete ebenso). 10h/11h an jede Box, die den Zielnamen hat, 12h an
  alle offenen RECEIVE BROADCAST.
- **Offene Befehle**: RECEIVE (mit und ohne Warten) bleiben im Dienst
  liegen (24 Plätze, voll -> 22h), bis ein Datagramm kommt. CANCEL
  (35h, NCB_BUFFER = Adresse des offenen NCB) beendet ihn mit 0Bh
  (unbekannt/schon fertig: 24h), RESET mit 0Bh, DELETE NAME die
  Empfänge dieses Namens mit 17h; endet die Box, vergisst der Dienst
  ihre Befehle. Die Kernelschlange hat dafür jetzt 32 Plätze (vorher
  16; ein offener Befehl hält seinen Platz bis zum Ende).
- Der Dienst wartet auf UDP 137 und 138 zugleich (`NET_SELECT`); die
  Firewallregel deckt 137–138 schon seit N2b ab.
- POST-Rückruf (NCB_POST) noch nicht: ohne Warten fragen Programme
  NCB_CMD_CPLT ab (wie bisher); kommt mit N2d.
- Geprüft: QEMU (RTL8139, Tap + Brücke, Samba-nmbd als Nachbar,
  `tests/netbios/nbtest.asm` Teil 3): RECEIVE BROADCAST und RECEIVE ohne
  Warten (FFh), SEND DATAGRAM an den eigenen Namen -> 00h, 12 Byte,
  Absender `NBBOX1`; SEND BROADCAST -> kommt im eigenen RECEIVE
  BROADCAST an; SEND DATAGRAM an `SAMBAPI<20>` geht laut tcpdump als
  10h direkt an 10.9.0.1, der Rundruf als 12h an 10.9.0.255; ein
  Rundruf-Datagramm vom Linux-Rechner (Python, Absender `HOSTPY`) kommt
  im RECEIVE BROADCAST an; CANCEL -> 00h, der abgebrochene RECEIVE
  meldet 0Bh. 86Box n386 (386DX/40, 4 MB, NE2000 ISA, SLiRP ohne
  NBT-Gegenstelle): dieselben Abläufe ohne Netz-Gegenstelle gleich
  (RECEIVE BROADCAST von außen bleibt erwartungsgemäß FFh), kein Absturz.

## 11. Stand N2d (21.12.2026)

- **Sitzungen** nach RFC 1002 4.3 über TCP 139: CALL (10h), LISTEN
  (11h, NCB_CALLNAME `*` = jeder), SEND (14h), CHAIN SEND (17h, zweiter
  Puffer: Länge bei NCB_CALLNAME, Adresse +2), SEND NO ACK/CHAIN SEND
  NO ACK (71h/72h wie 14h/17h), RECEIVE (15h), RECEIVE ANY (16h,
  Nummer oder FFh), HANG UP (12h), SESSION STATUS (34h, Kopf 4 Byte, je
  Sitzung 36 Byte nach IBM). Nachrichten bis 128 KB (NBT-Längenbit);
  ist der Puffer zu klein, gibt RECEIVE 06h und der Rest kommt mit dem
  nächsten RECEIVE. Gegenseite weg -> 0Ah (geschlossen) bzw. 18h
  (abgebrochen) beim nächsten Befehl der Sitzung oder beim offenen
  RECEIVE/RECEIVE ANY; HANG UP beendet offene SEND/RECEIVE der Sitzung
  mit 0Ah. Sitzungen je Box: RESET NCB_LSN (Vorgabe 6, höchstens 32),
  im Dienst zusammen 16 (`NSS`; Sockets von TCPIP.SYS sind knapp: 16
  für alle Programme).
- CALL: Name einer Box dieses Rechners -> Sitzung im Dienst ohne Netz
  (TCPIP.SYS kennt keinen Rückweg an die eigene Adresse); sonst Auflösen
  (LMHOSTS, WINS, Rundruf), TCP 139, SESSION REQUEST. Antwort 83h ->
  12h (abgelehnt), keine Verbindung -> 14h. Eingehend: der Dienst hört
  auf TCP 139 (belegt -> nur abgehend) und nimmt einen Anruf an, wenn
  eine Box mit LISTEN auf dem gerufenen Namen wartet; sonst 83h mit 80h
  (Name da, niemand hört) bzw. 82h (Name unbekannt). Firewall: der
  Dienst trägt dafür `NETBIOS.EXE TCP 139` aus dem eigenen Netz ein.
- Zwischen zwei Boxen: SEND bleibt offen, bis die andere Seite RECEIVE
  ruft; der Dienst kopiert in Stücken von 512 Byte von Box zu Box.
- **POST-Rückruf** (`kernel/nbq.c` + `kernel/v86.c`): ein Befehl ohne
  Warten mit NCB_POST ungleich 0 merkt sich beim Abschluss einen
  Rückruf (`QS_CB`, Bitmaske `nbq_cbm` je Box). Die Box bekommt ihn wie
  den Rückruf eines Moduls (`cb_v86`, VS_CBARM): sobald sie im
  V86-Modus mit IF an läuft, ruft der Kernel die POST-Routine mit ES:BX
  = NCB (dasselbe ES:BX wie beim INT 5Ch, VNETBIOS gibt BX mit), AL =
  NCB_RETCODE, IF aus; sie endet mit IRET (der Kernel legt dafür FLAGS
  unter die Rücksprungadresse F000:0570). Maus-Rückruf und POST stören
  sich nicht (Art in `cb_in`). Während ein DPMI-Programm im PM läuft,
  wartet der POST, bis die Box wieder im V86-Modus ist. Beginnt ein
  neues Programm in der Box (VDD_EV_PROG), ruft der Kernel für ältere
  Befehle keine POST-Routine mehr (`NBQ_PROG`).
- Geprüft: QEMU (RTL8139, Tap + Brücke; Gegenstelle ein kleiner
  NBT-Dienst in Python auf 10.9.0.1:139 unter dem Namen `SAMBAPI`,
  `tests/netbios/nbtest.asm` Teil 4/5): CALL `SAMBAPI<20>` -> 00h, SEND
  „HALLO AT-DOS“, RECEIVE „ECHO:HALLO AT-DOS“, HANG UP; LISTEN ohne
  Warten, Anruf vom Linux-Rechner als `HOSTPY` (vorher, ohne LISTEN,
  83h/80h bzw. 82h), RECEIVE „HI FROM HOST“, SEND kommt dort an, HANG
  UP schließt die Verbindung; Box zu Box: LISTEN `NBBOX2`, CALL von
  `NBBOX1`, CHAIN SEND ohne Warten (FFh), RECEIVE mit 8 Byte -> 06h,
  Rest „-DOS“ -> 00h, CHAIN SEND danach 00h, SESSION STATUS 1 Sitzung
  im Zustand 3, HANG UP -> Gegenseite RECEIVE 0Ah; POST: RECEIVE
  DATAGRAM ohne Warten mit POST, SEND DATAGRAM an sich -> POST einmal
  gerufen, AL 00h, ES:BX = NCB, IF aus.
  86Box n386 (386DX/40, 4 MB, AHA-154xC, NE2000 ISA, SLiRP ohne
  NBT-Gegenstelle): Box zu Box (LISTEN/CALL, CHAIN SEND, 06h/00h,
  SESSION STATUS, HANG UP -> 0Ah) und POST wie in QEMU, CALL ins Netz
  14h (keine Gegenstelle), kein Absturz. Lehre aus dem 86Box-Lauf: ein
  NCB, dessen Befehl ohne Warten noch läuft, darf das Programm nicht
  wiederverwenden – der Dienst schreibt es später zurück (NBTEST wartet
  deshalb nach RESET ohne Warten auf NCB_CMD_CPLT).
- Für Samba als Gegenstelle (AD-DC): `disable netbios = no`, für
  DOS-Clients über die Sitzungen `server min protocol = NT1` (Samba ab
  4.11 erlaubt sonst nur SMB2).
- Gegen echtes Samba (smbd 4.x, `server min protocol = LANMAN1`,
  `smb ports = 139`, QEMU über Tap): `tests/netbios/nbsmb.asm` (ADD
  NAME, CALL `SAMBAPI<20>`, SMB1 NEGOTIATE mit LANMAN1.0/NT LM 0.12,
  RECEIVE, HANG UP) -> alle 00h, Antwort 107 Byte `FF 'SMB' 72h`,
  Status 0, Dialekt 1 (NT LM 0.12).

## 12. Stand N2e (21.12.2026)

Freigabe des Nutzers (21.12.2026, Auswahlkarte „Ja, N2e + MSD-Anzeige“):
NetBIOS auch für Win16-Programme, dazu ein richtiger Netzname in MSD
(Abschnitt in `docs/DOSKERN.md`, `wksta_info`).

- **NetBIOSCall** (KERNEL.103, `gui/netbios.c`, Einsprung `REGCALL` in
  `gui/gcrt.asm`): wie INT 5Ch, NCB bei ES:BX, Ergebnis in AL. Ohne
  Dienst wie bisher FBh („nicht geladen“).
- **Weg**: nicht über den Kernel, sondern über ein gemeinsames Segment
  `\SHAREMEM\NETBIOS` (60 KB, `include/nbw.h`), das `NETBIOS.EXE` beim
  Start anlegt. 16 Plätze (Zustand, Reihenfolge, RAM-Semaphore, NCB),
  dahinter ein Datenbereich. GUI.EXE kopiert NCB und Puffer (beim
  Senden) hinein, schreibt NCB_BUFFER (bei CHAIN SEND auch den zweiten
  Puffer) als 0:Versatz um und meldet den Platz; der Dienst führt das
  NCB aus wie für eine Box (Kunde 8, Kennung mit Bit 7 – die Kennungen
  des Kernels haben unten höchstens 31) und schreibt Daten und NCB in
  das Segment zurück. Alle Zugriffe des Dienstes auf Box-Speicher laufen
  dafür über `nbq_xfer`/`nbq_done`, die beides unterscheiden. Der Dienst
  nimmt die Plätze in der Reihenfolge der Aufrufe (`seq`) – sonst kam ein
  SEND DATAGRAM vor dem RECEIVE DATAGRAM an, das das Programm vorher
  abgeschickt hatte. Startet die GUI neu (`gen`), vergisst der Dienst
  Namen, Sitzungen und offene Befehle des alten Laufs.
- **Mit Warten**: die GUI wartet auf die Semaphore des Platzes (die ganze
  Oberfläche steht so lange, wie unter Windows 3.1 im Standard-Modus).
  **Ohne Warten**: Rückkehr mit 00h, NCB_RETCODE/NCB_CMD_CPLT FFh; die
  Hauptschleife der GUI (`nb_poll`) holt fertige Befehle ab, schreibt
  Daten und NCB ins Programm und ruft POST mit ES:BX = NCB, AL = Ergebnis
  und DS des Programms (`ds_of_code`). Die POST-Routine darf mit IRET
  oder RETF enden (FLAGS liegen unter dem Rücksprung, SP kommt aus einer
  Ablage zurück). Interrupts bleiben dabei an – CLI ist in Ring 3 ein
  #GP (erster Lauf: Ausnahme 13 in `nb_postcall`).
- **Grenzen**: POST kommt aus der Hauptschleife, nicht zur
  Interruptzeit – ein Programm, das ohne GetMessage/PeekMessage/Yield
  auf NCB_CMD_CPLT wartet, wartet ewig. Puffer eines Befehls zusammen
  höchstens 59 KB (sonst 01h). Endet ein Programm mit offenen Befehlen,
  schreibt die GUI nichts mehr in sein Gedächtnis (`nb_task_end`); seine
  Namen bleiben beim Dienst bis zum nächsten RESET bzw. GUI-Start. Die
  FAPI-Schnittstelle `NetBios*` folgt in Abschnitt 13.
- **Prüfprogramm** `NBW16.EXE` (`gui/demo/nbw16.c`, nur Platte): RESET,
  ADD NAME (zwei Namen, doppelt -> 0Dh), RECEIVE DATAGRAM ohne Warten
  mit POST + SEND DATAGRAM an den eigenen Namen, CANCEL (-> 0Bh),
  Sitzung zwischen den beiden Namen (LISTEN ohne Warten, CALL, SEND/
  RECEIVE, CHAIN SEND ohne Warten gegen RECEIVE mit Warten, SESSION
  STATUS, HANG UP -> Gegenseite 0Ah), ADAPTER STATUS, FIND NAME, DELETE
  NAME; `NBW16 NAME` ruft zusätzlich NAME an, `/X` beendet die GUI.
  Schreibt `NBW16.TXT`.
- Geprüft: QEMU (RTL8139, Tap + Brücke, nmbd/smbd auf 10.9.0.1): 27 OK,
  0 Fehler; `NBW16 /X SAMBAPI` ruft dazu echtes smbd über TCP 139 an
  (CALL und HANG UP 00h). 86Box n386 (386DX/40, 4 MB, NE2000, SLiRP):
  27 OK, 0 Fehler.

## 13. FAPI und OS/2: NetBios* (21.12.2026)

Freigabe des Nutzers (21.12.2026: „Bau es schnell. Das wäre das Thema
erledigt“): NetBIOS auch für FAPI-Programme und die OS/2-1.x-Schicht,
mit den Namen des LAN Manager für OS/2 (Regel „neue FAPI-Aufrufe mit
OS/2-Namen“). Damit erreichen DOS-Boxen (INT 5Ch), Win16 (`NetBIOSCall`),
FAPI- und OS/2-Programme denselben Dienst.

- **Schnittstelle** wie NETAPI.DLL: `NetBiosOpen(Gerät, Reserve,
  Option, &Handle)`, `NetBiosClose(Handle, Reserve)`,
  `NetBiosSubmit(Handle, Option, NCB)`, `NetBiosEnum(Server, Stufe,
  Puffer, Größe, &gelesen, &gesamt)`, `NetBiosGetInfo(Server, Gerät,
  Stufe, Puffer, Größe, &benötigt)`. Ein Gerät `NET1` (Stufe 0 = 17
  Byte, Stufe 1 = 42 Byte mit Treibername `NETBIOS`, 16 Sitzungen/NCBs/
  Namen). Fehler wie beim LAN Manager: 2102 (`NERR_NetNotStarted`,
  Dienst läuft nicht), 2123 (`NERR_BufTooSmall`), 6, 87, 124, 234. Was
  das NCB selbst ergibt, steht in dessen Rückgabebyte. Handle 0 bei
  `NetBiosSubmit` öffnet das erste Gerät stillschweigend. Verkettete NCBs
  (Option ungleich 0) gibt es nicht (87).
- **Ohne Warten** (Befehl mit Bit 7): Rückkehr sofort, NCB_RETCODE/
  NCB_CMD_CPLT FFh; in NCB_POST steht wie bei OS/2 eine Semaphore
  (RAM-Semaphore als Fernzeiger oder Systemsemaphore), 0 = keine. Ein
  Helfer-Thread des Programms (beim ersten Befehl ohne Warten angelegt,
  Stapel in den eigenen Daten) wartet an der Semaphore seines
  Kundenplatzes, schreibt fertige Befehle samt Daten ins Programm und
  gibt die Semaphore aus NCB_POST frei.
- **Weg**: dasselbe gemeinsame Segment wie die GUI. Ein Kern für alle
  Kunden: `include/nbwcli.h` (Plätze belegen, Puffer hin und zurück,
  CANCEL), `include/nbapi.h` (NetBios*, Helfer-Thread), eingebunden von
  `apps/nbapi.c` (FAPI-Programme, `apps/nbapi.h`), `os2/netapi.c`
  (NETAPI.DLL) und `gui/netbios.c`. Jeder Prozess bekommt einen der
  Kundenplätze 1–7 (`nbw_cli`: PID, `gen`, eigene Semaphore für fertige
  Befehle); Plätze beendeter Prozesse nimmt der nächste und räumt
  liegengebliebene Befehle ab. Beim Dienst sind das die Kunden 9–15
  (GUI 8, Boxen 0–7), jeder mit eigenen Namen und Sitzungen.
  `NetBiosClose` des letzten Handles erhöht `gen`: der Dienst vergisst
  Namen und Sitzungen des Prozesses.
- **NETAPI.DLL** (Diskette 5, `\DOS\SYSTEM`): die Ordinalzahlen des
  echten NETAPI.DLL sind nicht bekannt (keine freie Quelle); exportiert
  wird über den Namen und hohe eigene Zahlen (901–905), damit ein
  Programm, das per Zahl importiert, nie eine falsche Funktion bekommt –
  der Lader meldet sie dann. Weitere Net*-Funktionen des LAN Manager
  gibt es nicht.
- **Fund beim gleichzeitigen Betrieb**: Der Dienst prüfte `gen` nur am
  Anfang seiner Runde; liefen GUI, FAPI- und OS/2-Programm zugleich,
  arbeitete er Aufträge ab, ohne die Runde zu verlassen, und setzte die
  GUI erst mitten im Test zurück (Namen weg, 16 Fehler). Jetzt prüft
  `w_gen` vor jedem Auftrag, nachdem er gewählt ist – der Kunde erhöht
  `gen`, bevor er neue Aufträge stellt.
- **Prüfprogramme** (nur Platte, `\DEMO`): `NBFTEST.EXE`
  (`apps/task_nbftest.c`): Enum/GetInfo/Fehlerfälle, Open, ADD NAME,
  RECEIVE DATAGRAM ohne Warten mit RAM-Semaphore in NCB_POST, SEND
  DATAGRAM an sich selbst, DELETE NAME, Close; `NBFTEST NAME` ruft
  zusätzlich NAME an (CALL/HANG UP). `NBOS2.EXE` (`tests/os2/nbos2.c`,
  Watcom für OS/2 1.x, importiert NETAPI per Name): dasselbe über
  NETAPI.DLL.
- Geprüft: QEMU (RTL8139, Brücke, smbd): NBFTEST und NBOS2 je 0 Fehler,
  mit `SAMBAPI` auch CALL/HANG UP gegen echtes smbd; gleichzeitig
  NBOS2 und NBFTEST (DETACH) neben NBW16 in der GUI: alle drei 0 Fehler.
  86Box n386 (386DX/40, 4 MB, NE2000, SLiRP): dieselbe gleichzeitige
  Folge, alle drei 0 Fehler.

## 14. Mailslots und Nachrichten: NET SEND, NET NAME, POPUP (6.9, 29.12.2026)

Freigabe des Nutzers per Karte (29.12.2026: „Ja, in die 6.9“). AT-DOS
tauscht kurze Nachrichten mit WinPopup von Windows für Workgroups, NET
SEND von Windows NT und anderen AT-DOS-Rechnern. Eigener Entwurf nach dem
Verhalten im Netz (Mitschnitt zweier WfW-3.11-VMs mit dem Original), kein
Code von Microsoft; WINPOPUP.EXE wurde nicht zerlegt. Die 7.x benutzt dieselben
Quellen über einen Port statt der Kernelbrücke (`docs/KERNEL7-START.md`
„Nachrichten im Netz“).

**Was über die Leitung geht**

- An einen Benutzer oder Rechner: NetBIOS-Sitzung (TCP 139) vom eigenen
  Namen <03> an NAME<03>. Bis 128 Zeichen ein Block (SMB D0h: `04 Von 0
  04 An 0 01 Länge Text`), länger in Teilen (D5h Anfang, D7h Text, D6h
  Ende). Das Original antwortet auf D0h/D6h mit Fehlerklasse 0, aber
  Fehlernummer 54h, obwohl es annimmt: es zählt nur die Klasse.
- An die Arbeitsgruppe: Mailslot-Datagramm (UDP 138, SMB TRANSACTION, 3
  Setup-Worte 1/Vorrang/Klasse) an GRUPPE<00>, `\MAILSLOT\MESSNGR`,
  Inhalt `Von 0 An 0 Text 0`. WfW schickt es je Protokoll einmal; der
  Dienst lässt gleiche Nachrichten binnen 5 s weg. Ob jemand sie bekommen
  hat, erfährt der Absender nicht. Höchstens 512 Byte samt SMB-Kopf.
- Zeilen trennt CR LF, der LAN Manager nimmt 14h; POPUP versteht beides.
  Texte sind in der OEM-Codepage.

**Dienst** (`apps/nbmsg.h`, Teil von NETBIOS.EXE): meldet RECHNER<03> und
ARBEITSGRUPPE<00> an, nimmt Sitzungen und Datagramme an und verteilt sie
auf Mailslots (13 im System, 40 Nachrichten, 28 KB in einem eigenen
Segment, erst bei Bedarf belegt). Die Arbeitsgruppe steht in
`/GROUP:Name`, sonst in `SET WORKGROUP=`, sonst `USERDOMAIN` (Anmeldung
an der Domäne), sonst WORKGROUP. `/NOMSG` schaltet den Empfang ab. LOGON
meldet den Benutzernamen zusätzlich an, NET NAME weitere.

**Ein Befehl für alle** (`include/nbmail.h`): NCB-Befehl 5Ah mit der
Kennung „ATMS“; bei IBM gibt es ihn nicht, ohne Kennung antwortet der
Dienst wie bisher mit 03h. So brauchen Kernel und `VNETBIOS.SYS` nichts
Neues, und DOS-Box, FAPI- und Win16-Seite nehmen denselben Weg.

- FAPI (`apps/nbapi.h`, Namen und Reihenfolge wie LAN Manager/OS/2):
  `DosMakeMailslot`, `DosDeleteMailslot`, `DosMailslotInfo`,
  `DosReadMailslot`, `DosPeekMailslot`, `DosWriteMailslot`,
  `NetMessageBufferSend`, `NetMessageNameAdd`, `NetMessageNameDel`, dazu
  `NbMessageNames`. NETAPI.DLL hat sie noch nicht.
- DOS-Box (`atdoscm/dosint.c`, `mail_fn`): 21h 5F40h
  NetMessageBufferSend, 5F4Dh–5F52h Mailslots, Register nach Ralf Browns
  Interruptliste; NetWkstaGetInfo meldet Mailslots, MSD 2.11 zeigt
  „Mailslot Support: Yes“. Lesen mit Frist wartet in Stücken von 0,5 s.
  Nur im eigenen Box-Kern ATDOSCM, nicht in FREEDOS.IMG.
- `NET SEND {Name | * | /DOMAIN[:Name]} Text`, `NET NAME [Name [/ADD |
  /DELETE]]`, Fehler mit den Nummern des LAN Manager (2273 Name nicht
  gefunden, 2282 Empfänger nimmt nichts an …).

**POPUP.EXE** (`apps/task_popup.c`, Diskette 8): Liste, ganzer Text,
Antworten, neue Nachricht, Löschen; Klang und „Fenster nach vorn“
abschaltbar (Registry `HKCU\Software\AT-DOS\Popup`). Fragt den Mailslot
einmal je Sekunde. Läuft es nicht, hebt der Dienst Nachrichten auf und
startet `POPUP /AUTO`: mit Oberfläche als Fenster, das nach der letzten
gelöschten Nachricht von selbst geht, sonst als eigene Textsitzung vorn.
Steht eine DOS-Box in Grafik vorn (Spiel), wartet die Textsitzung und
piepst nur. Nachrichten werden nicht gespeichert.

**Sicherheit**: wie beim Vorbild ist der Absender nicht geprüft und nichts
verschlüsselt. Wer das nicht will, nimmt `/NOMSG`.

**Grenzen**: Rechner in anderen Netzen nur über WINS oder LMHOSTS;
Arbeitsgruppen nur im eigenen Teilnetz (Rundruf). Windows ab Vista nimmt
solche Nachrichten nicht mehr an. Win16- und OS/2-Programme haben noch
keine eigenen Mailslot-Aufrufe.

**Prüfung** (29.12.2026): `tests/netbios/nachr.py` (Gegenstelle auf
Linux: senden, Gruppe, Mailslot, horchen), `tests/netbios/mailtest.asm`
(DOS-Box, 14 Schritte). QEMU gegen WfW 3.11 mit dem Original-WinPopup
über TCP/IP: einzeln, an den Rechnernamen und an die Arbeitsgruppe, in
beide Richtungen; Antworten aus POPUP; Textsitzung; Spiel in 13h bleibt
ungestört; MAILTEST ohne Fehler, MSD „Yes“. 86Box (386DX/40, 4 MB, NE2000, 29.12.2026): `NET SEND` an Benutzer und Rechner unter WfW 3.11, Empfang im Textmodus und als Fenster der Oberfläche, `MAILTEST` ohne Fehler.
