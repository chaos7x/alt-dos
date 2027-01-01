<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Versionen, Zweige und Rückporte (5.x)

Aus CLAUDE.md von `5.x` hierher verschoben (08.12.2026, Wunsch des Nutzers:
CLAUDE.md nur noch mit Regeln und Verweisen). Text unverändert.

AT-DOS 5.8.2 ist fertig (Testfassung und Freigabe am 31.12.2026, zusammen mit 6.8.3):
Zweig `5.8` = 5.8.1 plus neun Fehlerbehebungen, keine neuen Funktionen: von
`5.x` 5c8e8ff9 (CompactFlash), 71afa161 (SETUP), a3d012ac (SB16), 4410c970
(`StretchBlt`, auf dem 286 ohne Wirkung: nur Modi bis 256 Farben), 673ed50c
(Tseng W32), von `main` be711b8a (DosWrite ohne Schreibrecht),
59bc9e5d (Löschen auf verschlüsselten Netzlaufwerken; QEMU gegen Samba, AES-GCM und
unverschlüsselt), c90ad2e9 (CD beim Nachladen entfernt; QEMU mit dem Office-Setup) und
8287292c (`OpenFile` mit `OF_REOPEN` ohne Namen; 86Box, 286 mit 8 MB). Ein Push auf
`5.8` baut per CI das Release `v5.8.2` (`--latest=false`, löscht `test-5.8.2`);
`v5.8.1` und `v5.8` bleiben daneben stehen. Quellen wie Testfassung Build 240.859
(918709fa), danach nur CI und Doku. Text: `docs/releases/5.8.2.md`.
Geprüft: QEMU SETUP /HW mit drei IDE-Zeilen, vollem Pfad und fremdem Treiber;
86Box, 286 mit 16 MB und ET4000/W32i: Start und Oberfläche mit `W32.SYS`.
CompactFlash (Platte mit 848Ah, Kopie, CHKDSK) und Ton auf demselben 286 mit
dem Bau von `5.x`, die Treiber sind dieselben Dateien. Echte Karten nicht geprüft.
Update von 5.8.1 mit der Setup-CD in QEMU (Build 240.858).

AT-DOS 5.8.1 ist fertig (als Testfassung seit 29.12.2026, Freigabe am
31.12.2026, zusammen mit 6.8.2): Zweig `5.8` = 5.8 plus die Härtung der
Netzprogramme von `main` (Merkliste 326), keine neuen Funktionen. Release `v5.8.1`,
`v5.8` bleibt daneben stehen. Quellen wie Testfassung Build
240.847 (b3535866), danach nur CI und Doku. Text: `docs/releases/5.8.1.md`. Geprüft: QEMU mit NE2000 gegen OpenSSH, Samba
(SMB 2.1 und 3.1.1, falsches Kennwort, LOGON am DC und an einem falschen) und
Testserver (SFTP-Namen, Weiterleitung). Dieser Teil nicht auf dem 286 in 86Box.
Am selben Tag („Ja, alle aufnehmen“) kamen die Dateien und Sperren unter Win16
und `FAPI_SEEK` dazu (Merkliste 327, 328). Geprüft: QEMU R_FIL 0 ungeklärt,
R_KRNL, R_USER, R_CTL, R_DLG, R_SHR, R_IPC, R_MF wie vorher; 86Box, 286 mit 16 MB: R_FIL in Ordnung.
Nachtrag vom selben Tag: Die Härtung von SMBCLI (22e220c8) brach jede
Verbindung ab, wenn der Server Verschlüsselung verlangt; behoben, geprüft in
QEMU gegen Samba (AES-128-GCM, AES-128-CCM, AES-256-GCM: `ls`, `get`, `put`,
Dateien gleich; ohne Verschlüsselung weiter in Ordnung).
Dazu auf Wort des Nutzers (29.12.2026; gefundene Fehler seitdem ohne
Rückfrage) die Durchsicht nach gewöhnlichen Fehlern: 439a1625, 192691c0 und
e97b1340 von `main` (MOVE, COPY, XCOPY, IF EXIST, FOR, Pipes, SED, GREP, FIND,
DIFF, PATCH, SEQ, UNIQ, TEE, TOUCH, Registry-Dienst, `DlgDirSelectComboBox`;
Liste dort in `docs/VERSIONEN.md`). Geprüft in QEMU: 322 Aufrufe der
Werkzeuge gegen Linux, Dateibefehle, volle Diskette, Pipes, eigenes Prüfprogramm
für `DlgDirSelectComboBox`. Nicht auf dem 286 in 86Box.
Vom Nutzer gemeldet (30.12.2026): „Anzeige“ in der Systemsteuerung machte beim
ersten Öffnen den Bildschirm für Sekunden schwarz, weil der Kernel die Modi der
Karte dann erst durchprobiert (`sv_listmodes`). Die GUI fragt jetzt schon beim
Start, solange vorn Text steht. 86Box, 286/25 mit 4 MB und ET4000/W32i: vorher
1,6 s schwarz, jetzt nicht mehr; dafür dauert der erste Start der Oberfläche
um diese Zeit länger.
Dazu 411301eb (30.12.2026), die Durchsicht von `fat.c`, von Hand übertragen (FAT12/16): Schreibfehler der letzten
Diskettenspur, offene Datei über den Kurznamen löschen, Ordner in sich selbst
verschieben, voller Datenträger mit `EA DATA. SF`, `LONGNAMES=` auf Platten aus
`BASEDEV=`, Kurznamen ab 999, E5h als erstes Zeichen, beschädigte
Verzeichnisse (Einzelheiten auf `main`, „Teil 6“). Geprüft in QEMU, alt gegen
neu, danach `fsck.fat`. `panic.c` liegt jetzt in KTEXT3 (KTEXT2 war voll).
Dazu 7e59e31d (30.12.2026), die Durchsicht der Dateisystem-Module, hier
`HPFS.IFS` und `ISO9660.IFS`: HPFS bei vollem Datenträger, EAs von Ordnern,
Kurzname von `.profile`, Kurznamen auf CD, Weiterlesen auf CD nach dem Setzen des
Datums (Einzelheiten auf `main`, „Teil 7“). Geprüft in QEMU, danach `hpfsck.py`.
Dazu ef8daa6b (30.12.2026), die Durchsicht der Prüfprogramme, hier `UFAT` und
`UHPFS`: `CHKDSK /F` bei unlesbaren oder sehr tiefen Ordnern, Ordnerketten im
Kreis, Schadliste und überzähliger Platz auf HPFS, HPFS nach FAT mit Attributen an
Ordnern, DEFRAG bei Querverbundenem, Schreibfehler bei FORMAT und CONVERT
(Einzelheiten auf `main`, „Teil 8“). Geprüft in QEMU, danach `fsck.fat` und
`hpfsck.py`.

Dazu 624039c8 (30.12.2026), die Durchsicht des Kernels (Tasks, Handles, Signale):
Strg+C neben losgelösten Programmen, Eingabe in zwei Sitzungen, ersetzte Datei
eines laufenden Programms, `SUBST` und gemerkte Verzeichnisse, dazu Sperren bei
`SET`, Programmstart und ganzen Platten (Einzelheiten auf `main`, „Teil 9“).
Geprüft in QEMU alt gegen neu.

Dazu e76e33ce (30.12.2026, vom Nutzer gemeldet): Windows-Programme bekommen
DOS 6.22 gemeldet statt 6.0 (`GetVersion`, INT 21h 30h/3306h), wie Programme in
der DOS-Box. Geprüft in QEMU mit der Systeminfo aus Office.

Dazu 1cd16307 (30.12.2026, vom Nutzer gemeldet): Dateien mit Pfaden über 127
Zeichen öffnen sich aus dem Dateimanager; WinExec wechselt dazu in ihr
Verzeichnis und übergibt nur den Namen. MCI, Schreibprogramm, Kalender,
Terminal, Makro- und Klangrecorder halten Namen in voller Länge und nehmen
Namen mit Leerzeichen aus der Befehlszeile an. Geprüft in QEMU.

Teil 10 (30.12.2026), Kernel: Start, CONFIG.SYS, Treiberlader und Platten-Cache
(`kernel.c`, zweite Hälfte). Funde:
- `CACHE=kb,s`: Die Frist rechnete mit 18 Takten je Sekunde, der Kernel zählt aber
  100. Aus den eingestellten 5 Sekunden wurde knapp eine, aus 12 gut zwei. Jetzt
  stimmt sie: Geändertes bleibt in der Vorgabe 5 Sekunden (auf einem ausgelasteten
  Rechner bis zu 10) nur im Speicher, wie immer beschrieben und von MEM angezeigt.
- `CACHE=1024, 5` mit Leerzeichen hinter dem Komma schaltete das verzögerte
  Schreiben ab.

Geprüft in QEMU: Zeit bis zum Schreiben, zwei `XCOPY` nebeneinander mit 4 und
16 MB und danach abgeschaltet (alle Dateien gleich, `fsck.fat` sauber). Skripte auf
`main` unter `tests/durchsicht/kern/`.

Teil 11 (30.12.2026), Kernel: Speicherverwaltung und Auslagerung
(`mem.c`, `shrseg.c`, Auslagerung in `kernel.c`). Funde:
- Passte `SWAPPER.DAT` nicht auf die Platte, blieb sie halb angelegt liegen: ihr
  gehörte der ganze freie Platz, im Verzeichnis stand sie mit 0 Byte, und AT-DOS
  meldete nur „Keine Auslagerungsdatei“. Jetzt verschwindet sie wieder.
- `SWAPPATH=C:\SWAP 65532` gab 6,5 MB statt der höchstens möglichen 8 MB (ab 65.530
  wurden die letzten Ziffern übergangen).
- War der Speicher voll, scheiterte das Verkleinern eines Segments (`SEG_REALLOC`,
  also `GlobalReAlloc`), weil es erst einen neuen Block für die Kopie brauchte.
  Jetzt wird an Ort und Stelle gekürzt, das spart auch die Kopie.

Geprüft in QEMU mit 2, 4 und 8 MB (42 gescheiterte Verkleinerungen vorher, keine
nachher), zwei `XCOPY` nebeneinander, R_KRNL mit 4 MB, die Seitensuche in `mem.c` mit
12 Zufallsläufen gegen eine Referenz. Skripte auf `main` unter `tests/durchsicht/`.

Teil 12 (30.12.2026), Kernel: Semaphoren, Warteschlangen, Pipes, NetBIOS-Brücke,
Netzvermittlung, Uhr, Ton. Funde, die ersten beiden aus derselben Ursache
(aus Bytes zusammengesetzte Zahl, deren unteres Wort ab 8000h als negativ galt und das
obere überschrieb; im ganzen Quellbaum gesucht):
- `DIR /O:D` stellte alles mit einer Uhrzeit ab 16:00 ans Ende, das Datum galt nicht.
- MIDI-Dateien: Hinter einer Spur von mehr als 32 KB fielen alle weiteren weg.
- Warteschlangen: `QUEUE_PEEK` hinter einem inzwischen gelesenen Eintrag wartete
  für immer; jetzt meldet es wie `QUEUE_READ`, dass es ihn nicht gibt. OS/2-Programme
  bekommen dafür 333 (`ERROR_QUE_ELEMENT_NOT_EXIST`) und bei falscher Warteart 433
  statt 340 (Zahlen aus `bseerr.h`).
- `DATE 31.02.2026` stellte die Uhr auf einen Tag, den es nicht gibt.

Geprüft in QEMU, Skript auf `main`: `tests/durchsicht/kern/zahlen.sh`.

Schreiben auf Netzlaufwerke (30.12.2026, vom Nutzer gemeldet, kein Rückschritt):
`TCPIP.SYS` wartete nach jedem 4-KB-Block von `COPY` rund 42 ms auf das ACK des
Servers (Nagle gegen dessen verzögertes ACK). QEMU: 1,5 MB in 2,7 statt
19 s; 286 in 86Box: 500 KB unverändert in 69 s (dort bestimmt die CPU das Tempo).
Einzelheiten auf `main`: `docs/NETZWERK.md` „Schreiben auf Netzlaufwerke“.

Teil 13 (30.12.2026), Kompatibilitätsbox (`rbox.c`, Real-Mode-Teil in `start.asm`):
- Lief neben der DOS-Box ein anderes Programm, blieb die Laufzeit in der Statuszeile
  und bei `UPTIME` fast stehen (nach 2¾ Minuten „seit 1 Min.“): Jeder Besuch in der
  Box dauert dann nur 1 bis 4 Takte, der Rest unter einer Sekunde ging verloren.

Geprüft in QEMU alt gegen neu.

Teil 15 (30.12.2026), Bildschirm, Programmlader, Startcode, PnP:
- Rückschritt aus Teil 10 behoben: Mit der längeren Frist von `CACHE=` füllte beim
  Kopieren mit wenig Speicher Ungeschriebenes den ganzen Cache. Jetzt wird schon
  geschrieben, sobald mehr als die Hälfte wartet (`bc_full`).
- Jeder Programmstart ließ die Programmdatei offen. Auf einem Netzlaufwerk blieb
  sie am Server offen, nach 32 Starts ging dort nichts mehr auf.
- Tabulatoren in der CONFIG.SYS gehörten zum Dateinamen, der Treiber fehlte.
- `TITLE` malte bei einem Vollbildprogramm die Titelleiste in dessen erste Zeile;
  eine leere Zeile in der Maus-Markierung behielt ein Leerzeichen.
- DLLs mit mehr als acht importierten DLLs ließen sich nicht laden (jetzt 16); ein
  Verweis an Offset FFFFh des Segments las beim Lader über das Ende hinaus.
- Start von HPFS hing, wenn das BIOS bei INT 13h/08h ES:DI verändert.

Geprüft in QEMU; die Funde alt gegen neu auf `main` (`tests/durchsicht/`).

Teil 16 (30.12.2026), CMD, EDIT, FM, LESS, MSD:
- FM: Beim Verschieben auf eine vorhandene Datei löschte „Überschreiben? Nein“
  die Quelle. Ein Verzeichnis ließ sich in sich selbst kopieren (28 Ebenen tief)
  oder verschieben; jetzt gibt es eine Meldung.
- EDIT: Ausschneiden (auch Strg+Y) löschte Text, der nicht in die Zwischenablage
  passte (über 64 KB oder kein Speicher). Nach einem Lesefehler beim Laden stand nur
  der Anfang im Editor, und Speichern kürzte die Datei. Schreibfehler beim
  Schließen werden gemeldet.
- CMD: `FOR %F IN (*.TMP) DO DEL %F` ließ jede zweite Datei stehen; Namen für
  `FOR`, `COPY` und `REN` werden jetzt vorher gesammelt. `COPY *.TXT *.BAK` und
  `REN A.TXT *.BAK` gehen, `?` passt auch hinter das Namensende (`T?.X` findet `T.X`),
  `SHIFT` kennt mehr als neun Argumente. `"C:\PFAD\PROG.EXE"` und Programme mit
  Leerzeichen im Pfad starten, `CD..`, `CD\DOS`, `DIR/B` und `DIR /B/ON` ebenso.
  `DIR C:` nennt das Verzeichnis, das es zeigt; `/P` gilt auch bei `/W` und `/B`;
  `TYPE` hängt in einer Umleitung nichts an. Rückfragen und `PAUSE` nehmen die
  Antwort aus einer Pipe (`ECHO J| DEL *.*` wartete auf die Tastatur).
- Laufwerk ohne Datenträger: FM und rund 40 weitere Werkzeuge sahen dort
  einen Eintrag, den es nicht gab (den zuletzt gelesenen); CAT, MORE, FIND, GREP
  und MD5SUM hielten den Fehlercode beim Lesen für eine Länge.
- LESS: `/` findet auch die oberste Zeile, `n` kommt auf der letzten Seite weiter,
  Pfeiltasten schreiben nichts in die Suche, Namen in Anführungszeichen gehen.

Geprüft in QEMU; die Funde alt gegen neu auf `main` (`tests/durchsicht/`).

Teil 17 (30.12.2026), SETUP, FDISK, SYS, BACKUP:
- FDISK und CFDISK: Eine FAT-Partition mit der vorgeschlagenen Höchstgröße wurde durch das Runden auf den Zylinder größer als 2 GB, FORMAT
  lehnte sie ab. Jetzt sind es 2047 MB, und FORMAT nimmt auch die zu großen von früher.
- FDISK: Ab 64 GB stimmten die Größen nicht (100 GB erschienen als 36 GB, so groß
  wurde auch der Vorschlag). Laufwerke mit Leerzeichen oder Umlaut in der Bezeichnung ließen sich nicht
  löschen.
- CFDISK: Ende und Größe klebten bei großen Platten aneinander.
- Der Startcode im MBR lässt die Datenträgerkennung von Windows NT (Byte 440) stehen.
- FORMAT nimmt `/V:"MEIN NAME"` (vorher hieß das Laufwerk `"MEIN`).
- BACKUP: Nach einem Lesefehler galt die Datei als vollständig gesichert und verlor
  das Archivbit. Jetzt Warnung, Fehlercode 4, und RESTORE stellt sie nicht her.
  `/S/M` zusammengeschrieben ließ den zweiten Schalter still weg, ein Startordner mit
  Kurznamen (`LANGER~1`) ergab eine leere Sicherung.
- `SETUP /HW` legt die alte CONFIG.SYS zurück, wenn das Schreiben scheitert.

Geprüft in QEMU; die Funde alt gegen neu auf `main` (`tests/durchsicht/platte/`).

Teil 18 (30.12.2026), Packprogramme:
- GZIP, ZIP, 7ZA, LHA, ARJ, ZOO: Ein Lesefehler galt als Dateiende. Das halbe
  Archiv wurde fertig geschrieben, GZIP und LHA `m` löschten danach die Quelle.
  Jetzt Meldung und Fehlercode, die Quelle bleibt, das vorhandene Archiv auch.
- ZIP: Reichte beim Ergänzen der Platz nicht oder kam Strg+C, war das ganze Archiv
  verloren. Jetzt ist es danach wie vorher.
- PACKDISK `/CHECK /F`: War ein Sektor der inneren FAT nicht lesbar, wurden die
  Dateien darin freigegeben. Jetzt bleibt der Container unverändert.
  `/COMPRESS` löscht ein Original erst, wenn die Kopie auf der Platte steht.
- 7ZDEC: 7z-Archive, die mit mehreren Threads gepackt sind (LZMA2 in
  Blöcken), brachen mit „Daten fehlerhaft“ ab.
- TAR: Ein abgeschnittenes Archiv wird gemeldet, `-C D:\ZIEL` wirkt auch auf einem
  anderen Laufwerk, `UNTER\` geht wie `UNTER` (ZIP ebenso), `ZIP -r A.ZIP .` legt
  den Inhalt ohne den Ordnernamen ab.
- EXPAND: unvollständige Dateien und volle Platte ohne halbes Ziel und mit
  Fehlercode; GZIP mit Platzhalter ließ einzelne Dateien aus.
- Unter reinem DOS meldete MOVE auf ein anderes Laufwerk seit 6.8/5.8 immer einen
  Schreibfehler (`FAPI_BUFRESET` fehlte im DOS-Stub, `stub/`), EDIT beim Speichern
  ebenso, das aber nur in den Testfassungen vom 30.12.2026.

Geprüft alt gegen neu in QEMU und unter FreeDOS, Archive mit Linux gegengeprüft
(`packen/` unter `tests/durchsicht/` auf `main`).

Teil 19 (30.12.2026), Netz:
- TCPIP.SYS: Nennt der Router zwei IPv6-Präfixe, wechselte die eigene Adresse mit
  jeder seiner Meldungen. Nach Strg+C während einer Namenssuche schlug jede weitere
  fehl. Zog eine Adresse auf eine andere Karte um, blieb sie bis zu mehreren Minuten
  unerreichbar. Hatte ein Programm seine Senderichtung schon geschlossen, stockte der
  Empfang; liest die Gegenseite lange nichts, bleibt die Verbindung jetzt bestehen.
- FTP: `get` einer Datei, die es auf dem Server nicht gibt, löschte die gleichnamige
  auf der Platte. Aktiver Modus holte statt des Dateinamens die eigene Portangabe.
  Abgebrochene Übertragungen galten als fertig, lange Listen endeten mit einem halben Namen.
- WGET und CURL: Weiterleitungen mit kurzem Ziel (`neu/datei`, `../x`, `//host`),
  in CURL auch solche über 127 Zeichen, Zwischenantworten (103), abgebrochene
  Übertragungen ohne Längenangabe (jetzt Fehlercode) und Fristen über 65 Sekunden.
  CURL `-d` über 2 KB meldet das.
- NC `-w` gilt auch für die Antwort, Fehler ergeben ERRORLEVEL 1. NSLOOKUP nennt
  „verweigert“ und Serverfehler. TERMINAL meldet Schreibfehler beim Empfang.
- FIREWALL `SAVE` schnitt eine Regeldatei über 4 KB ab. IPCONFIG setzt lange
  IPv6-Adressen in die nächste Zeile, NETSTAT trennt sie vom Zustand.

Geprüft alt gegen neu in QEMU mit eigener Gegenstelle, auch 900 s ohne Abnahme
(`netz/` unter `tests/durchsicht/` auf `main`).

Teil 20 (30.12.2026), Registry, SMB und Domäne:
- Registry: Zeichenketten mit Variablen und Mehrfachwerte wuchsen mit jedem Neustart um ein
  Zeichen, Werte über 21.600 Byte und 64-Bit-Zahlen kamen gekürzt zurück, und Pfade mit
  Leerzeichen gingen in der `NETUSE.LST` verloren. Ließ sich eine Datei nur halb lesen,
  schrieb der Dienst den Rest darüber; jetzt bleibt sie stehen. `REG ADD` weist
  ungültige Zahlen und Hexbytes ab, `REG QUERY` ergibt ERRORLEVEL 1, wenn es nichts findet.
- Netzlaufwerke (SMBCLI): Brach die Verbindung beim Schreiben ab, wiederholte SMBCLI bei
  verschlüsselten Freigaben den schon verschlüsselten Block, die Datei am Server war
  still beschädigt. Fehler erst beim Schließen (volle Platte, Kontingent) gingen verloren,
  ebenso Fehler beim Löschen. Ordner zeigten höchstens rund 1.500 Einträge, jetzt
  etwa 14.000. Gleich beginnende lange Namen bekommen eindeutige Kurznamen, vorher traf
  `LANGER~1.TXT` die falsche Datei. Zeiten gelten in Ortszeit, Dateien über 4 GB
  werden gemeldet, Freigaben mit Leerzeichen gehen in Anführungszeichen.
- LOGON, KINIT, NET USER, NET GROUP und GPUPDATE mit Umlauten in Namen und Kennwort
  (RC4: „Kennwort falsch“). Scheitert das Heimlaufwerk, laufen die Gruppenrichtlinien
  trotzdem (ERRORLEVEL 3). Ist SYSVOL nicht lesbar, bleiben die bisherigen
  Richtlinien, GPUPDATE meldet „nicht vollständig“.
- Mit Kerberos verbindet sich ein Netzlaufwerk nach einem Abbruch aus dem gemerkten Ticket neu.
- Nur 5.x: SMBCLI und das wartende Programm blockierten sich bis zu 30 Sekunden, weil 5.x
  die Kernelsperre beim Warten behält: beim Wiederverbinden (das Kopieren brach ab)
  und wenn Teile des Dienstes ausgelagert waren.
- TCPIP.SYS: Sind alle 16 Verbindungen belegt, macht die älteste schon geschlossene
  Platz; kurz nach LOGON scheiterte sonst `NET USE`.

Geprüft alt gegen neu in QEMU, gegen Samba (offen und verschlüsselt, mit
abgeschnittener Verbindung) und eine Samba-Domäne (`reg/`, `smb/` unter `tests/durchsicht/` auf `main`).

Teil 21 (30.12.2026), Zeichenschicht (GDI) gegen ein echtes Windows 3.11:
- Zeichnen mit gespiegelter oder vergrößerter Abbildung: Rechtecke, Blöcke und Linien lagen bei
  y nach oben einen Punkt daneben, `FloodFill` füllte zu wenig oder zu viel. Große
  gerasterte Flächen behielten beim Füllen Löcher, `FloodFill` fehlte in Metadateien.
  Große Flächen füllen sich auf dem 386 in Sekunden statt Minuten.
- Stifte über 255 Punkte Breite wurden dünn, Vielecke über 256 Punkte und solche mit vielen
  Teilen blieben unvollständig. Vieleckregionen sind Vielecke, vorher nur ihr Rechteck.
- `SaveDC` sichert bis 128 Stufen (vorher 16 für alle Programme zusammen) und stellt auch
  Bitmap und Region wieder her. Eine Bitmap lässt sich wie bei Windows nur in einen DC wählen,
  und mit einer gelöschten zeichnet ein DC nicht mehr auf den Bildschirm.
- Die Systemschrift beachtet Abbildung, Zeichenabstand, `lpDx` und Blocksatz.
- Metadateien und Schwarzweißbilder über 64 KB, Bilder mit Palettennummern
  (`DIB_PAL_COLORS`), 64 statt 8 Paletten gleichzeitig.

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_GD2 (vorher 106 Abweichungen, jetzt
keine ungeklärte) und alt gegen neu mit allen übrigen Reihen in QEMU, dazu 86Box
(386DX/40 mit 4 MB, P3B-F mit Matrox).

Teil 22 (30.12.2026), Fenster, Menüs, Textfelder und Dialoge gegen ein echtes Windows 3.11:
- Textfelder: sehr lange Texte (nahe 64 KB) liefen über, Rückgängig und Einfügen meldeten
  sich nicht beim Programm, Doppelklick nimmt das Leerzeichen dahinter mit.
- Listen: keine Grenze bei 500 Einträgen mehr, lange Einträge kommen ganz zurück, Meldungen
  kommen erst beim Loslassen der Maus, Umlaute beim Suchen mit der Tastatur.
- Menüs bis 250 Einträge und mit langen Texten; `ModifyMenu` gab das alte Untermenü nicht frei.
- Knöpfe: Herausziehen, Verlust des Fokus, Leertaste und Doppelklick wie unter Windows. Der
  schwarze Rand des Vorgabeknopfs lag außerhalb des Fensters und war nie zu sehen.
- Meldungsfenster: zweiter und dritter Knopf als Vorgabe, Tab, Pfeiltasten, Kürzel aus dem
  Text; zwei Programme können gleichzeitig fragen, ohne ihre Antworten zu vertauschen.
- Fenster: Reihenfolge samt zugehöriger Fenster, `SetWindowPos` hinter ein anderes Fenster,
  Aufräumen nach abgelehntem `CreateWindow`, `FindWindow` nennt das oberste.
- Bildlaufleisten mit großen Bereichen und beim Ziehen; Mausbewegungen stauen sich nicht mehr.
- `DrawText` bis 1024 Zeichen je Zeile (vorher 160), `SetCommState` mit `CBR_*` und
  Markierungs-Parität.

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_US2 (316 Werte gleich, keine
Abweichung), alt gegen neu mit allen übrigen Reihen und mit Word 6, Excel 5 und
PowerPoint 4 in QEMU, dazu 86Box (386DX/40, P3B-F mit Matrox).

Teil 23 (30.12.2026), Win16-Kernel, Programmlader, Zwischenablage, DDE und Registrierung
gegen ein echtes Windows 3.11:
- Lokale Halde: ging nach dem Volllaufen nie wieder auf, doppeltes Freigeben beschädigte den
  Nachbarn, Verkleinern und Vergrößern an Ort und Stelle, verwerfbare Blöcke.
- Globaler Speicher: Blöcke bis 16 MB (vorher 4), Merkmale (verwerfbar, geteilt) je Block statt
  in einer Liste mit 16 Plätzen, `GlobalReAlloc` ändert bei einem Fehler nichts mehr.
- Dateien: `OpenFile` mit richtigen Fehlernummern, Datum, Laufwerksart; „.“ und „..“ in
  Pfaden; Attribute beim Anlegen; Zeit und Attribut über das Handle; Fehler beim Schließen
  kommen an.
- Dateisuche: bis 32 Suchen gleichzeitig, ohne sich zu stören.
- INT 21h: Datum und Uhrzeit stellen, Landesdaten, PSP, Fehlerklassen, Fehler 6 bei
  ungültigem Handle.
- Endet ein Programm oder eine DLL, bleiben keine Zeitgeber, Rückrufe und
  `MakeProcInstance`-Plätze zurück.
- Lader: Importnamen bis 127 Zeichen.
- Registrierung der Oberfläche: wird erst neben der alten Datei geschrieben und dann getauscht;
  bei voller Platte bleibt die alte.
- Zwischenablage und DDE: nicht gelieferte Formate verschwinden, abgelehnte Blöcke werden
  freigegeben.

Geprüft gegen Windows 3.11 mit der neuen Messreihe R_KR2 (155 Werte gleich, 5 gewollt
anders, keiner ungeklärt), alt gegen neu mit allen übrigen Reihen in QEMU.
Nachtrag (31.12.2026): Die Prüfung auf einen leeren Namen in `OpenFile` las den Namen auch
bei `OF_REOPEN`, wo er NULL sein darf. Das Lernprogramm von Excel 5 und Word 6 (Modul
PLAY, `EXCELCBT.CBT`, „Kurzübersicht“ beim ersten Start) endete deshalb mit einer
Schutzverletzung, seit 6.8.2 und 5.8.1. Behoben; R_KR2 „OpenFile.Reopen.NULL“ stimmt mit
Windows 3.11 überein, 86Box (386DX/40, 8 MB, Excel 5) zeigt den Fehler vorher und danach
die Kurzübersicht, auf dem 286 (`mr286`, 8 MB) mit 5.8.2 ebenso. QEMU zeigt ihn nicht (Zugriff über den Selektor 0).

**Anordnung der Gruppensymbole** (31.12.2026, in der Testfassung 240.894
gemeldet; Merkliste 383, von `main`): „Symbole anordnen“ ging nach dem Platz
in der Fenstertabelle, und der Platz der verkleinerten Gruppen wurde nie
gesichert. `ArrangeIconicWindows` behält jetzt die Reihenfolge auf dem
Schirm, PROGMAN sichert den Platz in `[Gruppen]` (zwei Felder mehr) und
stellt ihn wieder her. Gesichert wird wie bei Windows 3.1 nur mit
„Einstellungen beim Beenden speichern“. Geprüft in QEMU alt gegen
neu: Ziehen, Anordnen, frei gelegtes Symbol, Neustart der Oberfläche; RUNALL gleich.

**SETUP über einer 6.x** (31.12.2026, entschieden am selben Tag): SETUP hielt
eine 6.x auf dem Ziellaufwerk für ein älteres AT-DOS 5 und aktualisierte sie.
Ihre Treiber (V*.SYS, USB, E1000 …, 386-Code) und `RUN=NETBIOS.EXE` blieben
in der CONFIG.SYS. Jetzt erkennt `find_v6` die 6.x an der Meldung vorn in
ihrer ATDOS.SYS („braucht einen 80386“, seit 6.0 gleich, in 6.0, 6.1, 6.5,
6.8.3 und 6.10 nachgesehen), fragt nach und schreibt CONFIG.SYS und
AUTOEXEC.CMD neu; die alten bleiben als CONFIG.BAK und AUTOEXEC.BAK.
Programme der 6.x, die es hier nicht gibt, bleiben liegen. Geprüft in QEMU:
über 6.8.3 (FAT) und 6.9 (HPFS, Geräte wie in VMware), Gegenprobe über 5.8.2
(aktualisiert wie bisher).

Aus der 5.8.2 nachgeprüft (31.12.2026): CD im Office-Setup entfernt (QEMU, alt „Nicht genug
Speicher“, neu Wiederholen und Abbrechen), Excel-Lernprogramm auf `mr286` mit 8 MB in 86Box.

Teil 24 (31.12.2026), Schriften, Drucken und Standarddialoge der Oberfläche
gegen ein echtes Windows 3.11:
- Standarddialoge (Öffnen, Suchen, Farbe, Schrift, Drucken): Zwei Programme mit gleichzeitig
  offenen Dialogen überschrieben einander die Einstellungen; das zweite bekam „OK“ ohne
  Dateinamen. Jetzt hat jeder Dialog seinen eigenen Stand.
- Öffnen und Speichern: Pfad und „Datei gibt es nicht. Neu anlegen?“ werden geprüft wie
  verlangt, schreibgeschützte Ziele abgelehnt, eigene Dateitypen, Muster mit Pfad, Fehlernummern;
  der Dateityp lässt einen getippten Namen stehen.
- Schrift: Größe außerhalb der Grenzen und unbekannte Namen werden gemeldet.
- Zwei Druckaufträge zugleich vermischten ihre Ausgabe. Bis zu zwölf Druckerkontexte
  (vorher vier); endet ein Programm mitten im Auftrag, wird dieser verworfen.
- Hoch-/Querformat zwischen zwei Seiten (`ResetDC`) kam beim Laser- und Farbdrucker nicht an.
- Volle Platte oder ein Fehler beim Spoolen wird dem Programm gemeldet; Ausgabedateien wie
  `LPTEST.PRN` gelten nicht mehr als Anschluss.
- Drucken-Dialog: ungültige Exemplare und Seiten werden abgelehnt, Exemplare druckt entweder das
  Programm oder der Drucker, nie beide.
- TrueType: verkleinerte, gedrehte und gespiegelte Teile zusammengesetzter Zeichen; eine
  entfernte Schrift lässt sich wieder anmelden, `RemoveFontResource` meldet Unbekanntes.

Geprüft in QEMU gegen Windows 3.11 mit der Messreihe R_PR2 (nur auf `main`): 274 Werte
gleich, 41 gewollt anders oder von der Maschine abhängig, 23 nicht messbar, weil die 5.x kein
`GetGlyphOutline` hat; die übrigen Reihen wie vorher, die Druckausgaben der drei Drucker
bytegleich mit der 6.9.

Teil 25 (31.12.2026), OLE 2 (eingebettete Objekte, Verbunddateien, Automatisierung)
gegen ein echtes Windows 3.11 mit den OLE-2-DLLs:
- Verbunddateien (das Dateiformat von Word 6 und Excel 5): Schließen und Freigeben in anderer
  Reihenfolge, geklonte Ströme, Transaktionen in Unterordnern, Kopieren in sich selbst,
  Freigabe zwischen zwei Öffnern. Ein geklonter Strom ließ ein Programm abstürzen. Beim Sichern
  auf eine volle Platte bleibt jetzt die alte Datei erhalten.
- Endet ein Programm, werden seine offenen Verbunddateien geschlossen; wer gerade auf einen
  Aufruf an dieses Programm wartet, bekommt einen Fehler, statt ewig zu warten.
- Bildspeicher eingebetteter Objekte: mehrere Darstellungen (Bild, Symbol, weitere Formate)
  je Objekt, auch beim Sichern und Laden; zwei Aufrufe fehlten ganz und führten ins Leere.
- Benachrichtigungen: Aufzählen, „nur beim Ende“ und „nur einmal“ wie Windows.
- Zwischenablage: Bitmaps und Paletten werden kopiert statt nach dem Freigeben weiterbenutzt; ein
  gescheitertes Kopieren lässt den vorigen Inhalt stehen. Beim Ziehen mit der Maus gingen
  Menübefehle und Zeitgeber anderer Fenster verloren.
- Verknüpfungen (Moniker): Dateinamen werden zusammengesetzt, relative Pfade und gemeinsame
  Verzeichnisse gebildet, mehr als acht Teile gehen.
- Datum aus Text: „1994 Dezember 15“ ergab das Jahr 3894; Uhrzeit vor dem Datum, „3 PM“,
  „24:00“ und „Mai 1994“ gehen jetzt. 23:59:59,9 gilt als Mitternacht des nächsten Tages.
- Typbibliotheken: Aufzählungen und umbenannte Typen als Argument sind Zahlen, keine Objekte.

Geprüft in QEMU gegen Windows 3.11 mit der neuen Messreihe R_OL2 und mit R_STG.

Teil 26 (31.12.2026), Klang, MIDI, Video und Windows Sockets, gegen ein echtes
Windows 3.11 mit Sound Blaster 16:
- Mehrere WAV- und MIDI-Dateien dürfen gleichzeitig offen sein; bisher bekam das zweite Programm
  einen Fehler.
- Klangdateien mit ungerader Länge ließen das Programm hängen, Klänge aus dem Speicher über
  64 KB und Klänge aus Ressourcen eines Programms gingen nicht. Endet ein Programm, hört sein
  Klang auf.
- Wer beim Öffnen eines Klangs kein Format angibt, bekommt einen Fehler statt einer Schutzverletzung.
- MIDI-Dateien bis knapp 64 KB (bisher 32 KB), Tempo bei SMPTE-Dateien, wiederkehrende Zeitgeber
  laufen auf Dauer nicht mehr nach.
- MCI-Befehle: Benachrichtigungen (abgebrochen, ersetzt), Fehlernummern und Bereiche wie Windows.
- Video: AVI-Dateien mit einem Füllstück vor dem ersten Bild zeigten Bildmüll.
  Endet ein Programm, werden seine Zeichengriffe frei.
- Windows Sockets: Während ein Programm auf das Netz wartet, bleibt sein Fenster bedienbar
  (Nachrichten werden zugestellt wie unter Windows); angenommene Verbindungen erben den
  nicht wartenden Betrieb, ein zweites `connect` meldet das Ergebnis, leere UDP-Pakete gelten nicht mehr
  als Ende der Verbindung.
- `PLAY`: Eine beschädigte VOC-Datei hielt das ganze System an.

Geprüft in QEMU gegen Windows 3.11 mit der neuen Messreihe R_MM.

Teil 28 (31.12.2026), OS/2-Programme (OS/2 1.x im Textmodus):
- Dateien: Wer hinter das Dateiende sprang und die Datei danach vergrößerte, bekam sie beim
  nächsten Schreiben wieder gekürzt. Zwei Handles aus `DosDupHandle` haben wie bei OS/2 eine
  gemeinsame Stelle. `DosOpen` mit einer Größe, die nicht auf den Datenträger passt, meldet das und
  lässt nichts zurück; Attribute wie Nur-Lesen gelten auch für neu angelegte Dateien.
- Lange Namen und der Stamm (`C:\`) wurden bei `DosQFileMode`, `DosQPathInfo` und `DosFindFirst`
  nicht gefunden; Programme in Ordnern mit Leerzeichen starteten nicht. `DosQFileInfo` meldet ein
  ungültiges Handle, `DosQFSInfo` nennt bei einer CD keine Fantasiegröße mehr.
- Das Infosegment zählt die Millisekunden (bisher immer 0).
- Maus: `MouGetPtrPos` folgt dem Zeiger; ein Tastendruck während der Bewegung kam als Bewegung an.
- Bildschirm: `VioGetAnsi` und `VioGetState` antworten richtig; `DosInsMessage` kürzt wie OS/2 mit
  Fehler 316.

Geprüft in QEMU mit dem Prüfprogramm OS2DUR (alt 25 von 43 Werten falsch, neu 0), dazu die übrigen
OS/2-Prüfprogramme unverändert, und in 86Box (386DX/40 mit 4 MB).

Teil 29 (31.12.2026), Programme der Oberfläche (Dateien, Programme, Schreibprogramm, Hilfe,
Task-Manager):
- Dateien: Die Rückfrage „Datei ersetzen?“ kam nie, gleichnamige Dateien im Ziel wurden still
  überschrieben. Sie kommt jetzt, mit „Ja“, „Alle“, „Nein“ und „Abbrechen“; nach „Nein“ bleibt beim
  Verschieben auch die Quelle stehen.
- Dateien: Strg+/ und Strg+\ gingen auf der deutschen Tastatur nicht. Ein Verzeichnis ließ sich nicht
  verschieben, solange das Fenster darin stand (es blieb ein leeres zurück). Mehr als rund 150
  ausgewählte Dateien wurden abgeschnitten. Dazu: Verzeichnis in sich selbst unter neuem Namen,
  Programme mit Leerzeichen im Pfad, Ablegen auf überlappende Fenster, neue Verzeichnisse im Baum.
- Programme: Ein Befehl mit `|` war nach dem nächsten Start verstümmelt. Anführungszeichen in
  Befehlen, Auswahl in vorher leeren Gruppen, neue Symbole außerhalb des Bildes, Lage der Gruppen,
  wenn ein Setup Symbole anlegt.
- Hilfe: Von mehreren Startmakros einer Hilfedatei lief nur das erste, und nur, wenn es in den ersten
  2 KB stand; Knöpfe fehlten deshalb. Nach dem Drucken blieb der Text für das Papier umbrochen. Beim
  Ändern der Fenstergröße sprang er an den Anfang. Kurzerklärungen aus einer anderen Datei verloren
  das Thema dahinter, Sprünge in eine andere Datei das Ziel.
- Schreibprogramm: „Ausschneiden“ löscht nur noch, wenn der Text in der Ablage angekommen ist.
- Task-Manager: „Task beenden“ prüft nach der Rückfrage, ob es noch dasselbe Programm ist.

Geprüft mit nachgespielten Tasten in QEMU, alt gegen neu, dazu Hilfedateien von Windows 3.11.

Teil 30 (31.12.2026), übrige Programme der Oberfläche (Systemsteuerung, Zubehör, Spiele, Klang,
Druck-Manager):
- Notizen: Von einer Datei über 60 KB ist nur der Anfang geladen, „Speichern“ überschrieb sie trotzdem
  und schnitt sie ab. Es ist jetzt wirklich gesperrt, ebenso nach einem Lesefehler und bei Dateien mit
  Nullbytes. Lässt sich eine Datei nicht öffnen, bleibt der alte Text samt Namen stehen.
- Kartei: Beim Herunterfahren fragt sie nach ungesicherten Karten, bisher waren sie weg. Fehlt der
  Speicher für den Text einer Karte, bleibt sie stehen, statt den Text zu verlieren. „Suchen“ findet
  auch gerade erst Getipptes; „Speichern unter“ behält nach einem Fehler den alten Namen. Der
  Klangrecorder fragt beim Herunterfahren ebenso.
- PRINT und Druck-Manager: `PRINT /H:LPT1` hielt nur Aufträge an LPT1 auf, nicht die an PRN (die
  Vorgabe von PRINT). Im Druck-Manager sprang die Auswahl auf den nächsten Auftrag, sobald einer fertig
  war, „Löschen“ traf dann den falschen. Alt+Buchstabe, Tab und Entf gehen dort jetzt.
- Rechner: `3-4*+5` ergab -6 statt 4, `(-5)*2` ergab 10, Einfügen von `-5` rechnete minus 5, `0,1^-20`
  meldete einen Fehler, Hex/Okt/Bin rechneten bei Kettenrechnungen mit Bruchteilen weiter.
- Systemsteuerung: Deutschland, USA und zurück ohne Neustart ließ USA in der CONFIG.SYS stehen.
  „Anschlüsse“ stellte mit OK alle Anschlüsse um, auch nicht angefasste. Eine gesperrte CONFIG.SYS galt
  als leer. Klang: Ordner mit Umlauten. Dazu falsche Nummern der Setup-Disketten in Meldungen.
- Dateien mit Leerzeichen im Namen lassen sich jetzt auch in Notizen, Klangrecorder, Kartei und
  Paintbrush aus dem Datei-Manager öffnen.
- Paintbrush: „Ausschneiden“ löscht nur nach gelungenem Kopieren; jeder zweite schnelle Klick rechts
  ging verloren. Klangrecorder: Nach einer abgelehnten Datei lief der alte Klang im falschen Format.
  Solitär: Zweimal „Neu geben“ löschte den Stand nach Vegas. Makrorecorder: Löschen oder Öffnen während
  der Wiedergabe. Schreibfehler beim Schließen melden jetzt alle diese Programme.
- Reversi (6.8.2 und 5.x, 6.9 hat eine eigene Fassung): Die Pfeiltasten wirkten nicht, der letzte Zug
  einer Partie wurde nicht gezeichnet. Minesweeper: „Custom…“ mit „Cancel“ brach das laufende Spiel ab.

Geprüft mit nachgespielten Tasten in QEMU, alt gegen neu.

Teil 31 (31.12.2026), kleine Werkzeuge, SFTP, DOS-Stub:
- Namen mit Leerzeichen: Der gemeinsame Vergleich (`same` in util.c) hörte am Leerzeichen auf, „Mein
  Text.txt“ war nie gleich „Mein Text.txt“. REPLACE und TOUCH -r fanden solche Dateien nicht, MOVE konnte
  die Schreibung nicht ändern, ZIP und TAR hätten sich selbst mit eingepackt, WGET setzte nicht fort,
  Netzlaufwerke auf Freigaben mit Leerzeichen galten als fremd. Umgekehrt hielt er „Courier New“ für
  „Courier“. Jetzt vergleichen alle ganze Namen (`same_full`).
- UNDELETE fand in Ordnern mit langem Namen nie etwas (das Prüfprogramm kennt nur 8.3-Namen).
- AT: Nach langer Pause lief ein wiederkehrender Auftrag Tag für Tag nach, jetzt gleich ab heute.
- SFTP: `mget` holte nur, was in 2 KB Namen passte (93 von 300 Dateien), der Rest fehlte ohne Meldung.
- BASE64, COREFONT und HEXEDIT melden Schreibfehler. In HEXEDIT verwarf jede andere Taste an der Frage „speichern?“ die
  Änderungen, und F5 machte aus der Hex-Suche eine Textsuche.
- XARGS gibt Namen mit Leerzeichen wieder in Anführungszeichen weiter. Textwerkzeuge liefen an einer
  gesperrten Stelle einer Netzdatei endlos, jetzt endet das Lesen dort.
- TIMEOUT rechnet bis 99.999 Sekunden und lehnt Unsinn ab, CHOICE endet nicht mehr bei Funktionstasten,
  UPTIME -s stimmt über den Monatswechsel, `PS -fp 5` und `DF -hT` gelten, KEYB meldet eine fehlende
  Belegung auch als Rückgabewert, PSTREE kommt mit tiefen Bäumen aus.
- Unter reinem DOS: Schreiben von 0 Byte kürzte die Datei, Wartezeiten sprangen etwa stündlich.

Geprüft in QEMU, alt gegen neu (`tests/durchsicht/werkzeug/klein.sh`, `netz/sftp.sh`,
`packen/unterdos.sh`). Nicht nachgestellt: gesperrte Netzdatei.

AT-DOS 5.8 freigegeben (Entscheidung des Nutzers, 28.12.2026: „Beide
freigeben“, zusammen mit der 6.8.1): Zweig `5.8`, Quellen wie `test-5.8`
Build 240.789 (070611aa), danach nur CI und Doku. Ein Push dorthin baut per
CI das Release `v5.8` (`--latest=false`), `test-5.8` entfällt; `v5.7` und
`v5.7.1` bleiben stehen. Text: `docs/releases/5.8.md`, Inhalt und Prüfungen
unter „Neu in 5.8“ weiter unten. Nur in QEMU geprüft: der Doppelklick auf das
Systemfeld eines maximierten Dokuments (070611aa); der Nutzer meldete danach
„word schließt jetzt“. Office auf dem 286: 16 MB empfohlen (Einschätzung des
Nutzers), mit 4 MB startet Word 6, bleibt aber zäh.

AT-DOS 5.7.1 freigegeben (Entscheidungen des Nutzers, 26.12.2026: „Ja, auch
5.7.1“, Freigabe 27.12.2026): Zweig `5.7` = 5.7 plus Fehlerbehebungen, keine neuen Funktionen.
Textfelder geben den richtigen Zeichenplatz frei (nach etwa zehn offenen
Notizen stand die Oberfläche), keine leere Sitzung nach `START GUI`,
COM1–COM4 empfangen über den Interrupt (`kernel/comirq.c`), CLI/STI in
Win16-Programmen, dazu die Win16-Funde aus den Programmtests der 6.8
(Merkliste 230, 250, 252, 253, 256–258, 260, jeweils nur die Fehler). Quellen
wie Testbuild 240.673 (1abf451e), danach nur CI und Doku. Ein Push auf
`5.7` baut per CI das Release `v5.7.1` (`--latest=false`, löscht
`test-5.7.1`); `v5.7` bleibt stehen. Text:
`docs/releases/5.7.1.md`. Geprüft: QEMU (Win16-Testreihe mit 16 und 256
Farben ohne Abweichung; zwölf Notizen: 5.7 bleibt stehen, 5.7.1 nicht;
`START GUI`) und 86Box mr286 (286/25, 16 MB: 12.000 Zeichen mit 9.600 Baud
ohne Verlust, 5.7 verliert dabei 35; Oberfläche).

AT-DOS 5.7 freigegeben (Entscheidung des Nutzers, 26.12.2026: „Beide
freigeben“, zusammen mit der 6.7): Zweig `5.7`, Programmcode wie in
`test-5.7` Build 240.658 (4b7665de). Ein Push dorthin baut per CI das
Release `v5.7` (`--latest=false`), `test-5.7` entfällt; `v5.6`, `v5.6.1`
und `v5.6.2` bleiben stehen. Text: `docs/releases/5.7.md`.

## 5.10 (Weiterarbeit auf `5.x`, seit 31.12.2026)

### Die letzte Fassung mit Neuem

Entschieden am 01.01.2027: Die 5.10 ist die letzte 5.x mit neuen Funktionen.
Danach gibt es keine 5.11, nur noch 5.10.1, 5.10.2 … für Abstürze,
Datenverlust und Sicherheitslücken.

- Gepflegt wird immer nur die neueste freigegebene 5.x: bis zur Freigabe der
  5.10 die 5.9.1, danach die 5.10. 5.8 und älter bekommen nichts mehr.
- Die Merkliste in `CLAUDE.md` nimmt ab der Freigabe nur noch solche schweren
  Fehler auf. Was bis dahin als neue Funktion oder Tempo offen ist, verfällt.
- Vor der Freigabe zu beheben, weil danach keine reguläre Fassung mehr kommt:
  Mit 2 MB RAM bleibt `COPY` stehen, wenn die Dienste mehrerer Netzlaufwerke
  ausgelagert sind.

### Abschluss: mehr Unterstützung für virtuelle Maschinen

Entschieden am 01.01.2027, noch nicht gebaut. Aus der 6.10 (Zweig `6.x`), nur ab
dem 386 und soweit Kernel, Speicher und Disketten es hergeben:

- Platte und Netz: `PVSCSI.SYS`, `NVME.SYS`, `VMXNET3.SYS`.
- USB 3: `XHCI.SYS` mit `USBD.SYS`, `USBHID.SYS` und `USBSTOR.SYS`. Dazu gehört
  die Korrektur für zwei gleichzeitig meldende Mäuse (`mou_held`, Merkliste 404),
  spätestens mit der ersten USB-Maus.
- VMware-Grafik mit der Maus: `VMSVGA.SYS` und die Maus von VMware
  (`drivers/chip/vmmouse.h`, `DH_MOUABS`). Zuerst nur prüfen, ob die Grafik mit
  höchstens 256 Farben geht; der Treiber der 6.x kennt nur True Color
  (`docs/TREIBER.md`). Umgebaut wird erst nach dem Ergebnis.

Auf einem echten 286 darf nichts davon Speicher kosten: Treiber laden nur, wenn
das Gerät da ist, und was im Kernel dazukommt, wird vorher und nachher mit `MEM`
verglichen.

### Umfang

`VERSION` 5.10 (`FAPI_VERSION` 0564h, OEM „ATDOS510“). VER, NET
CONFIG und Diagnose zeigen dreistellige Neben * 10 richtig (main 45e6e2f7).
Vorgesehen sind Neuerungen der 6.10, die der 286 kann, zuerst der Pfad des
eigenen Programms (Merkliste 378). Entschieden am 01.01.2027: Die
Verbesserungen der 6.10 kommen nach der Merkliste hierher, soweit der 286 sie
tragen kann.

Umgesetzt:

- Textprogramme liegen in `\DOS\COMMAND`, SETUP und SYS räumen beim
  Aktualisieren auf (entschieden am 31.12.2026, `docs/WERKZEUGE.md`
  „Textprogramme“, main d7218851).
- Erstes Paket aus der 6.10 (01.01.2027, Merkliste 386 bis 393, 404, 409, 412):
  - SETUP und `SYS` lassen geänderte `FIREWALL.INI`, `DOSBOX.INI` und
    `LINUX.MAC` stehen; die neue Fassung liegt als `DOSBOX.NEW` bzw.
    `LINUX.NEW` daneben (`apps/keepcfg.h`, CRC jeder ausgelieferten Fassung;
    wer eine der Dateien ändert, trägt ihre CRC dort dazu, sonst bricht
    `tools/keepcheck.py` den Bau ab).
  - `COPY`, `XCOPY`, `MOVE`, FM und Datei-Manager kopieren größere Dateien in
    16-KB-Stücken über ein eigenes Segment statt in 4 KB; ist keins frei,
    bleibt es beim alten Weg (`COPY_GROSS` in util.c, `utilgr.o`).
  - FAT16: Die Suche nach freiem Platz überspringt Belegtes am Stück
    (`fat_belegt`); Öffnen auf CD durchsucht nicht mehr den ganzen Platten-Cache.
  - Oberfläche: Strich im Systemfeld von Dokumentfenstern kurz und bündig,
    Symbol-Felder in Dialogen wie Windows 3.1 (Systemsymbol, 32 x 32),
    Schriftressourcen unter anderem Dateinamen, kein Strich mehr beim Ziehen
    eines Fensters; der Rechner rechnet immer Punkt vor Strich.
  - Setup-CD: Eine Platte ohne Startcode gilt als nicht startfähig.
  - Netzkartentreiber: Die Startmeldung überschrieb mit `/NOIRQ` fremde
    Variablen (`line` war zu kurz).
  Geprüft in QEMU: R_DLG (Symbolwerte wie Windows 3.11), R_USER und R_MSG gleich
  wie vorher, FAT-Reihe aus `tests/durchsicht` (Zweig `6.x`), 5-MB-Kopien auf
  eine zu drei Vierteln volle FAT16-Platte verglichen, `SYS C: D: /A`, Setup-CD,
  Programm-Manager.
- Netzlaufwerke schneller (01.01.2027, Merkliste 405, 406):
  - Ab 4 MB bekommt eine Verbindung, die viel überträgt, Puffer in einem eigenen
    Segment (48 KB Empfang, 16 KB Senden, höchstens sechs zugleich; `net/sock.h`),
    ab 8 MB dazu einen längeren Rahmenring. Darunter bleibt es bei 4 KB. Wie viel
    frei ist, sagt `DH_PAGES` (hier nur BX = 2, `mem_kb3` in k2misc.c).
  - SMBCLI fragt beim Lesen voraus und nimmt beim Schreiben Daten an, bevor sie
    beim Server sind (`UFS_LAZY`). Fehler gehen nicht verloren: `DosClose` und
    `DosBufReset` (`UFSOP_SYNC`) melden sie, `COPY` löscht die halbe Datei.
  - Nur hier: Auf dem 286 kostet die Signatur (AES-CMAC, SMB 3 verlangt sie) fast
    die ganze Zeit, 4 KB brauchten eine halbe Sekunde. SMBCLI rechnet jetzt mit
    `apps/crypt286.asm` wie SSH (`crypto_s.o`, `crypt28s.o`, ohne Kurven und RSA,
    `NO_PK`) und gibt alle 1 KB ab (`cr_pause`). Ohne das Abgeben blieb TCPIP.SYS
    so lange stehen, dass der Server alles doppelt schickte, und die großen
    Fenster machten das Lesen langsamer statt schneller.
  Gemessen mit Samba 4.19, signiert. 286/25, 16 MB, NE2000 (86Box): 500 KB lesen
  16,3 statt 68,5 s, schreiben 15,7 s (vorher nach 90 s Testzeit erst 61 KB).
  QEMU, 3 MB: E1000 4,5 statt 18,3 s lesen, 5,5 statt 13,8 s schreiben, NE2000
  mit 4 MB 14,8 statt 15,9 und 8,9 statt 12,0 s (noch ohne den neuen Rechenkern).
  Dateien verglichen, auch `XCOPY` mit 40 kleinen Dateien, verschlüsselte
  Freigabe, `/NOSIGN` und voller Server (`COPY` meldet 0 Dateien).
  Bekannt, auch schon vorher: Mit 2 MB und so vielen Netzlaufwerken, dass ihre
  Dienste ausgelagert werden, bleibt das Kopieren stehen (QEMU, drei Laufwerke;
  mit E1000 jetzt schon bei zweien, der Treiber hat 33 KB mehr Empfangspuffer).

## 5.9 (freigegeben 31.12.2026, Zweig `5.9`, Release `v5.9`)

Testfassung und Freigabe am 31.12.2026; ein Push auf `5.9` baut per CI das
Release `v5.9` (`--latest=false`), `v5.8.2` bleibt daneben stehen. Quellen wie
Testfassung Build 240.913 (5918f471), danach nur CI und Doku. Text in
`docs/releases/5.9.md`. `5.x` ist die 5.10. Gesamttest vor der Freigabe: QEMU
(Einrichten von CD und Disketten, Aktualisieren von 5.8.2, Dateisysteme, Netz,
Win16-Reihen, Office mit 4 und 256 MB) und 86Box, 286 mit 2, 4 und 16 MB.

**5.9.1 ist fertig** (Testfassung und Freigabe am 01.01.2027, zusammen mit
6.9.1), Zweig `5.9`: 5.9 plus die Fehlerbehebungen in `TCPIP.SYS`
(Merkliste 418), keine neuen Funktionen. Ein Push auf `5.9` baut das
Release `v5.9.1` neu (`--latest=false`), `v5.9` bleibt daneben stehen. Quellen
wie Testfassung Build 240.916 (9d7cbb42), danach nur CI und Doku. Text: `docs/releases/5.9.1.md`. Geprüft in QEMU (NE2000 und E1000,
reine Programmlogik): gestörte und 6.000 zufällige Rahmen, 12 MB vom und zum
Netzlaufwerk, 1,5 MB mit 1 % Verlust, Dateien gleich.

Entschieden am 31.12.2026: zehn Neuerungen der 6.9, die auf dem 286 sinnvoll
sind. `VERSION` steht dort auf 5.9 (`FAPI_VERSION` 055Ah). Neues aus der 6.10
kommt erst in die 5.10, der SSH-Server gar nicht.

| Nr. | Neuerung | Merkliste | Stand |
|---|---|---|---|
| 1 | CMD wie NT/4DOS: Verlauf mit Suche, Blöcke, `CALL :Marke`, `2>`, Strg+D (auch COMMAND.COM der Box) | 347, 307 | fertig 31.12.2026, QEMU |
| 2 | Hängende Laufwerke und Karten zurücksetzen und wiederholen | 308 | fertig 31.12.2026, QEMU und 86Box (286) |
| 3 | Tempo der Oberfläche: Word/Excel neu zeichnen, StretchBlt zeilenweise | 329, 320c | fertig 31.12.2026, QEMU und 86Box (286) |
| 4 | Lautstärken über den Neustart merken (`MIXER.INI`) | – | fertig 31.12.2026, QEMU |
| 5 | Netzwerkdrucker `LPR`, `NET USE LPTn` | 309 | fertig 31.12.2026, QEMU |
| 6 | `DD` | 310 | fertig 31.12.2026, QEMU |
| 7 | Datei-Manager: Dateisystem im Baum, „Datenträger formatieren“ | 361, 366 | fertig 31.12.2026, QEMU |
| 8 | Reversi, Minesweeper, Ablage als FAPI-Programme | 365, 360 | fertig 31.12.2026, QEMU |
| 9 | Build-Nummer im Info-Fenster, MSD-Laufwerke, Registrierungs-Editor in „Verwaltung“ | 359, 315, 368 | fertig 31.12.2026, QEMU |
| 10 | Farbschema „Redmond“, Menüs und Dialoge folgen dem Schema | 354 | fertig 31.12.2026, QEMU |

Fehler, die auch in der 5.8.1 stecken, behoben am 31.12.2026: CompactFlash
an `IDE.SYS` (848Ah), mehrere Zeilen eines Treibers und fremde Treiber in
SETUP, Interrupts ohne Ursache in `SB16.SYS`, Tabelle der Verknüpfung in
StretchBlt (hier ohne Folgen), Grundstellung der Tseng-Einheit in `W32.SYS`,
Fehlercode von DosWrite auf eine nur zum Lesen geöffnete Datei (379).
Prüfung: SETUP in QEMU, die übrigen in 86Box (`mr286`, 286/25, 4 MB).
Dazu DEL, RD und `SMBCLI del` auf verschlüsselten Netzlaufwerken (380,
main 59bc9e5d, dort und auf `5.8` gegen Samba geprüft, hier nur übernommen).

**Zu 3** (main b97861b4 und `blt_str` aus 3ed4e77e, ohne die Teile, die der
Karte Auftragslisten schicken – die gibt es hier nicht): Schriftsuche mit
Merker, Suche nach Kindfenstern und freien GDI-Plätzen ohne Leerlauf, `dptr`
ohne Multiplikation, Masken ganzer Bytes direkt ins Ziel. StretchBlt mit
SRCCOPY rechnet in 256 Farben zeilenweise. 86Box `mr286` (286/25, 16 MB,
W32i), 100×75 auf 200×150 Punkte: 2.915 ms vorher, 50 ms jetzt, Bild gleich.
QEMU, alt gegen neu: RUNALL (12 Reihen samt Bildern) in 16 und 256 Farben
bytegleich, dazu 96 Strecken- und Stauchfälle (gespiegelt, beschnitten,
einfarbige Quelle). Die Zeiten in Word und Excel sind hier nicht gemessen.

**Zu 4** (main b6e09195): MIXER und „Klang“ in der Systemsteuerung schreiben
gestellte Regler nach `\DOS\SYSTEM\MIXER.INI`, der Kernel stellt sie beim
Start und nach DEVLOAD (`aud_mixboot`, `aud_mixset` in audio.c, 420 Byte im
dritten Codesegment). QEMU mit SB16: Neustart, Entladen und Laden.

**Zu 5** (main 458355eb, ohne USB-Drucker): `LPR.EXE` und
`NET USE LPTn: tcp://…|lpr://…|ipp://…`. Anders als auf `main` musste der
Kernel nachgeben: LPR legt für lpr:// während des Auftrags eine Spooldatei an
und wartete auf die Kernelsperre, die der Druckende hielt – beide standen
30 s. Schreiben und Schließen auf einen umgeleiteten LPT laufen deshalb ohne
Sperre (`lpt_net` in kernel.c). QEMU (NE2000) gegen nachgebildete Drucker:
60.000 Byte gleich mit LPR und COPY auf allen drei Wegen, `DIR >`, PRINT,
falsche Schlange, `/DELETE`, `/RESTORE` nach Neustart, Drucker aus und
wieder an (ein lpr-Auftrag wartet und wird nachgeholt, ein zweiter bekommt
bis dahin „nicht bereit“). An einem echten Drucker nicht gelaufen.

**Zu 6** (main b4799ff4): `DD.EXE` unverändert. QEMU, verglichen mit dem dd
von Linux: Diskette lesen und schreiben, zweite Platte, `skip`, `seek`,
`count`, `notrunc`, `sync`, Pipe; Startlaufwerk und Startplatte lehnt es ab.

**Zu 7** (main 81629a0c, 5386f39e): Die Stammzeile nennt das Dateisystem
(„C:\ - FAT“). „Datenträger formatieren“ wie unter NT, hier mit FAT und HPFS.
Ohne Threads liest das Fortschrittsfenster die Ausgabe von FORMAT im Takt aus
einer benannten Pipe, die nicht wartet (`NPM_NOWAIT`). QEMU: Diskette mit
Bezeichnung, FAT mit QuickFormat, HPFS, Abbrechen, schreibgeschützte Diskette.

**Zu 8** (main 0108e1f9, 10c1295d): Reversi, Minesweeper und Ablage sind
eigene Programme, deutsch, und laden `WIN16.DLL` nicht mehr; die
Win16-Fassungen entfallen. Neu dafür sechs Aufrufe der Oberfläche
(`gui/clipvw.c`, `apps/guiclip.c`), Nummern wie in der 6.9. QEMU: Minesweeper
bis zur Bestzeit (`tests/spiele/minen.py`), der Rechner von Reversi gegen den
alten (1.200 Suchen gleich), CLIPTEST samt Win16-Gegenstelle ohne Fehler,
Fensterbild als `.CLP` gespeichert, gelöscht und wieder geöffnet. Offen, schon
vorher und auch in der 6.x: nach Alt+Druck ist die Menüleiste aktiv, weil die
Tastatur dabei ein künstliches Alt schickt (B8 38 54); Esc hebt es auf.

**Zu 9** (main eed5208, b762bd47, d0caa96f): Build-Nummer im Info-Fenster,
Registrierungs-Editor mit Symbol in „Verwaltung“ (vorhandene Installationen:
Datei/„Standardgruppen wiederherstellen“), MSD mit allen Laufwerken samt SUBST
und hellgrauem ROM in der Speicherkarte (die gibt es nur unter DOS, angesehen
in der DOS-Box der 6.10).

**Zu 10** (main 6d069333, 049d41e8): neues Schema „Redmond“; Menüs, Meldungen
und Dialoge nehmen jetzt ihre Farben aus dem Schema, der Desktop der Vorgabe
„AT-DOS“ ist das Blau 58 110 165 (mit 16 Farben weiter glatt Türkis). Felder
auf farbigem Grund sind vertieft, die grauen Fenster eigener Programme mit
vertieften Feldern (main 258aa843) sind nicht dabei. QEMU mit 16 und 256
Farben: Schema gewählt, nach Neustart erhalten, Menüs, Meldung, Dialoge; die
Win16-Testreihe (RUNALL) ist in beiden Farbtiefen gleich wie vorher.

**Nachtrag: virtuelle Maschinen** (gewünscht am 31.12.2026): Netzkarte Intel
PRO/1000, Platte und CD am AHCI-Controller und 256 Farben auf der Grafikkarte
von VMware, alles aus der 6.x und nur ab einem 386. Einzelheiten und Prüfung:
`docs/TREIBER.md` „Virtuelle Maschinen“. Auf Diskette 1 kam `AHCI.SYS` dazu,
`REPLACE.EXE` zog dafür auf Diskette 6, dort liegt auch `E1000.SYS`. Nach dem
ersten Lauf in VMware am selben Tag dazu: `PCNET.SYS` und `ES137X.SYS`
(Diskette 6), und das Vorauslesen endet jetzt am Ende der CD (`cd_end` in
`kernel/blkmnt.c`, 5.8 hat den Fehler noch). Danach `MPTSCSI.SYS` (LSI Logic, in VMware Fusion
bestätigt). Hängt die Startplatte später an einem anderen Controller, sucht der
Start den Treiber selbst (`boot_disk`), und der Startstapel hat 2.048 Byte.

**Nachtrag: Absturz der Kurzübersicht** (gemeldet am 31.12.2026, auch 5.8, 6.8
und 6.9): PROJECTR, Ausnahme 13. Die Kurzübersicht von PowerPoint 4
legt bei WM_ACTIVATEAPP(0) ein eigenes Fenster an, zeigt es und nimmt es bei
WM_ACTIVATEAPP(1) wieder weg. AT-DOS verschickte daraufhin jedes Mal neue
Meldungen, die beiden Programme aktivierten sich im Kreis, bis der Stapel voll
war. Windows 3.11 (mit einem Haken mitgelesen) meldet nur, wenn das zuletzt
gemeldete Programm wechselt, also nie aus der Behandlung heraus, und aktiviert
danach trotzdem das neue Fenster. Ebenso jetzt `activate` (`app_act`, `app_in`),
`app_call` und `act_apps` in `gui/user.c` und `gui/user2.c`; ein noch wartendes
Abmelden wird vor dem nächsten Aktivieren zugestellt. Dazu behalten in
`gui/pal.c` reservierte Paletteneinträge (PC_RESERVED) ihre Plätze je Palette,
auch im Hintergrund; vorher blieb das Bild bei 256 Farben schwarz.
QEMU: Kurzübersicht allein und aus PowerPoint; Win16-Testreihe R_MSG, R_USER,
R_DLG und R_PAL (16 und 256 Farben) unverändert.

**Nachtrag: gelbgrüner Desktop** bei PowerPoint 4 (gemeldet am 31.12.2026, bei
256 Farben): Die Vorgabefarbe des Desktops liegt im Farbwürfel auf den freien
Plätzen der Systempalette. PowerPoint belegt sie mit eigenen Farben, sobald es
seine Palette realisiert; der Desktop behielt aber die alte Farbnummer, bis ihn
etwas neu zeichnete (z. B. ein Fenster auf Vollbild und zurück). `user_palchg`
in `gui/user.c` merkt ihn jetzt zum Neuzeichnen vor, wenn die gezeichnete Farbe
nicht mehr stimmt (`desk_chg` in `gui/user2.c`); er nimmt dann den nächsten
passenden Platz. Ein Hintergrundbild behält seine Farbnummern.
QEMU: PowerPoint mit 256 Farben über dem Desktop, vorher gelbgrün, jetzt blau;
R_PAL mit 256 Farben 0 ungeklärt.

**Nachtrag: falsche Meldung nach der Kurzübersicht** (31.12.2026). Nach der Kurzübersicht meldete PowerPoint 4, es habe sie „nicht finden oder
starten“ können. Es prüft gleich nach `LoadModule`, ob es selbst noch aktiv ist.
Zeigt das gestartete Programm ein Fenster, meldet Windows 3.11 den Aufrufer noch
in `WinExec` ab (WM_NCACTIVATE, WM_ACTIVATE, WM_ACTIVATEAPP, WM_KILLFOCUS, mit
`tests/durchsicht/gui/winexec.c` auf `main` gemessen); hier lagen die Meldungen bis zum
nächsten GetMessage in der Schlange. `WinExec` stellt sie jetzt vor der Rückkehr
zu (`act_flush`, `user_active_task` in `gui/user2.c`).
QEMU: PowerPoint samt Kurzübersicht, `winexec.c` wie Windows; R_MSG und R_USER
unverändert.

**Nachtrag: kein Aufblitzen des Desktops mehr** (31.12.2026, aus der 6.10, main
18214f2b): beim Öffnen von PowerPoint 4 mit 256 Farben zeigte der Desktop noch
kurz falsche Farben, bis er neu gezeichnet war. `pal_realize` lässt ihn jetzt vor
dem Laden des DAC auf einen freien Platz mit seiner Farbe umziehen (`desk_slot`,
`desk_to`, `desk_move`, `flush_now`); belegt eine Palette alle Plätze, nimmt er die
nächste Farbe. Mit Muster oder Hintergrundbild kann er weiter kurz
aufblitzen. QEMU mit 256 Farben: PowerPoint beim Öffnen dicht abgelichtet, der
Desktop bleibt gleich; R_PAL (16 und 256 Farben) 0 ungeklärt, R_MSG und R_USER
bytegleich zum Stand davor.
Danach berichtigt (Build 240.912 hatte den Fehler): Nach dem Beenden von Excel 5,
das alle Plätze belegt, blieb der Desktop auf dem ausgewichenen Türkis;
`desk_chg` wählt jetzt neu, sobald es eine nähere Farbe gibt. QEMU: Excel aus dem
Programm-Manager gestartet und beendet, der Desktop ist wieder blau.

**Nachtrag: Hänger mit vollen 16 MB** (gemeldet am 31.12.2026, VMware mit
256 MB): Office fror samt Mauszeiger ein, mit einer 16-MB-VM nicht (deren BIOS
behält etwas für sich). Sind alle 15.360 KB über 1 MB nutzbar, endet die
Speicherkarte bei Einheit FFFFh; so hoch steigt auch der Merker `kl_lo` je Größe
in mem.c, und der Vergleich `kl_lo + 14` in `release_range` lief über. War der
Platten-Cache gewachsen und der Rest einmal voll, fand danach keine Anforderung
unter 15 Einheiten mehr Platz über 1 MB, und der Kernel schob in `seg_slide`
endlos Segmente zusammen. Seit dem 23.12.2026, also auch in 5.7 und 5.8. Dazu
derselbe Überlauf in `seg_compact` für Segmente in den obersten 64 KB. QEMU mit
256 MB und 3 bis 7 MB vorbelegt: Word und PowerPoint blieben vorher stehen und
starten jetzt; mit 16 MB wie bisher. `main` hat eine andere Speicherverwaltung,
die 6.9 läuft mit 256 MB.

**Nachtrag: HPFS nach hartem Ausschalten** (31.12.2026, wie 6.9): Die Marke
„in Benutzung“ lag bei HPFS wie die Daten im Platten-Cache. Ging der Rechner
kurz nach dem Schreiben aus, konnte das Laufwerk beschädigt sein und als sauber
gelten. `mod_state` schreibt sie jetzt sofort, „in Benutzung“ vor den Daten,
„sauber“ nach ihnen; SETUP leert den Cache vor der Fertigmeldung. QEMU,
Aktualisieren am LSI-Controller, bei der Fertigmeldung hart beendet: vorher
1 Fehler in `hpfsck.py`, jetzt 0. Die falsche Marke selbst zeigte sich nur in der
6.9, der Code ist derselbe. 5.8.2 hat den Fehler noch.

**Nachtrag: Programmplätze** (gemeldet am 31.12.2026): „CMD.EXE ließ sich
nicht starten“, während COREFONT lädt. Alle 10 Plätze waren belegt (CMD, GUI,
REGSRV, PROGMAN, WINFILE, CONTROL, CTLDESK, CONHOST, COREFONT, WGET), ein
Textprogramm im Fenster braucht zwei. `NTASK` ist jetzt 14 (KCODE2/KCODE3
378h/380h, MEMMAP_SEL 238h); Verzeichnis, Argumente und 287-Zustand je Task
liegen dafür nicht mehr in DGROUP, sondern in `subst_sel` (`TX()` in kern.h),
und das Namensgedächtnis in `fat.c` hat Hälften zu 15 statt 16 KB, sonst käme
das Segment über 64 KB (Prüfung beim Übersetzen: `uni_passt`). Kosten 29 KB
mit 2 MB, 37 KB mit 16 MB. PS, TOP, KILL, PSTREE und TASKMAN zeigen
zweistellige Nummern (Quellen von main). Ist doch alles belegt, sagt die
Meldung das (WinExec meldet Fehler 8 statt 2). COREFONT gibt beim Prüfen und
Entpacken die Zeitscheibe ab (`ABGEBEN`), vorher stand die Oberfläche rund
50 s, und prüft jedes Paket nur einmal. Geprüft: Fall in QEMU nachgestellt und
behoben, 30 Schriften bytegleich entpackt, alle 14 Plätze belegt; 86Box mr286
mit 4 MB 13 Programme zugleich, zwei Programme mit eigenem 287-Zustand. Mit
2 MB reicht der Speicher wie vorher nicht für die Oberfläche. 6.x hat 32 bis
96 Plätze und ist nicht betroffen.

**Dateisystem-Liste in SETUP** (31.12.2026, gewünscht, wie 6.x): Statt F4 auf
der letzten Seite, wo der Text zur HPFS-Umwandlung auch bei „FAT (bleibt)“
stand, fragt SETUP vorher in einer Liste: beibehalten, mit FAT oder HPFS
formatieren, FAT in HPFS umwandeln (`choose_fs` in `apps/task_setup.c`, aus
main; ohne FAT32, ext2, ext3 und die Zusatz-Tools). Ein vorhandenes Laufwerk
lässt sich damit auch gleich neu formatieren; über 32 GB sagt SETUP, dass es
zu groß ist. FAT auf einer HPFS-Partition behält wie bei 6.x den Typ 07h.
Geprüft in QEMU von der Setup-CD, je mit Neustart von der Platte und
`fsck.fat` bzw. `hpfsck.py`: alle vier Wege, leere Partition, zwei Laufwerke
mit ESC, 40-GB-Partition. In 86Box auf dem 286 (SCAT,
4 MB, Diskette 1 und Setup-CD) mit HPFS formatiert, eingerichtet, gestartet.

**Gesamttest auf dem 286** (31.12.2026, 86Box mr286 mit AHA-154xC, Build
240.344): Stapelsprache wie in QEMU (4 MB); Netzdruck über NE2000 roh, LPD
und IPP bytegleich; mit 2 MB 257 Dateien kopiert, FC, DD und CHKDSK ohne
Fehler; mit 16 MB und 256 Farben „Redmond“, Reversi mit Gegenzug,
Minesweeper (nur Start), Datei-Manager, CLIPTEST samt Win16-Gegenstelle ohne
Fehler. Kein echter Drucker, keine echte Karte.

## 5.8 (Weiterarbeit auf `5.x`, seit 25.12.2026)

Entscheidung des Nutzers, 25.12.2026: 5.7 und 6.7 sind eingefroren, Neues
kommt als 5.8 und 6.8. Den Umfang begrenzt der 286: was er nicht kann,
bleibt der 6.8 vorbehalten.

**`WIN16.DLL`** (wie 6.8, main 1c2131c8): die Win16-Schicht (Lader für
fremde Programme, Win16-Seite von KERNEL/USER/GDI, COMMDLG, SHELL, DDEML,
OLE 2, MMSYSTEM) liegt in `\DOS\SYSTEM\WIN16.DLL` und kommt erst mit dem
ersten Win16-Programm in den Speicher. GUI.EXE schrumpft von 1.044.584 auf
689.176 Byte (mit der neuen Systemsteuerung 692.904), WIN16.DLL hat 362.030 Byte. Es bleibt ein Prozess und ein
Linklauf: `tools/w16split.py` teilt das fertige Programm, beide Dateien
tragen dieselbe Kennung. Fehlt die DLL oder passt sie nicht, meldet der
Programm-Manager das, die Oberfläche läuft weiter. Die Plätze der
Segmente stehen in GUI.EXE mit je 1 Byte und werden beim Laden gefüllt.

Anders als auf main: `SEG_ABSENT` nimmt auf dem 286 nur Codesegmente, die
Datenplätze behalten daher ihr 1 Byte; jedes Segment braucht
zusammenhängenden Speicher; die Oberfläche verwirft eigenen Code nicht,
es gibt keine Threads. DGROUP der GUI unverändert A900h.

Geprüft (alter gegen neuen Stand): QEMU mit 16 und 4 MB: RUNALL (12
Reihen) bytegleich; Word 6 und Excel 5 mit Eingabe laden und zeichnen
gleich; die eigenen Programme laufen ohne die DLL; Programm-Manager 298 KB
weniger. 3 MB: der Programm-Manager startet jetzt (vorher nicht), ein
Win16-Programm dort nur mit Auslagerungsdatei. 2 MB: die Oberfläche
startet weiterhin nicht. 86Box SCAT 286/25, 4 MB:
R_KRNL, R_USER, R_MSG, R_CTL, R_DLG, R_GDI und die erste Hälfte von R_TXT
gleich (danach abgebrochen, zu langsam). Zusammen mit der neuen
Systemsteuerung (07c0e7c9): RUNALL in QEMU mit 16 und 4 MB bytegleich,
auf dem SCAT R_KRNL, R_MF, R_PRN, R_PAL, R_IPC, R_DISP gleich; CONTROL,
CTLDESK, CTLSYS und der Bildschirmschoner laufen in QEMU ohne die DLL.

Funde aus dem Betatest der 5.7 (26.12.2026, auch 5.7; 86Box mr286, ohne
Prüfplan wie ein Nutzer):
- **Datum**: Das MR BIOS lässt das Jahrhundert im CMOS (32h) auf 19, AT-DOS
  zeigte dann 1980. `rtc_stamp` nimmt bei Jahren unter 80 das Jahrhundert 20.
- **CD als Slave** am Kabel der Platte: `IDE.SYS` fand sie nicht, wenn das
  BIOS vorher auf die Platte zugriff, denn das überschreibt auch die
  ATAPI-Signatur des Slaves. Bei Status 00h jetzt immer IDENTIFY PACKET
  DEVICE.
- **Programm-Manager**: Ist eine Gruppe maximiert, wird es auch die nächste,
  die man wählt (`mdi_act`, von `main` 02e7ef07).
- **Dateien**: Doppelklick auf WAV/MID startete `MPLAYER.EXE`, das es nicht
  gibt (jetzt `MEDIA.EXE`), dazu AVI, CRD und HLP; „Suchen“ ohne Punkt im
  Muster gilt für jede Endung wie bei `DIR`; Verzeichnis erstellen und
  Umbenennen nehmen auch ganze Pfade; keine Phantasiegröße bei CDs (auch
  `DF`); „Umsch+Strg+N“ nicht mehr abgeschnitten.
- **Notizen** und andere Programme mit `GuiFileDialog`: Speichern hängt die
  Endung des Filters an.
- **Kartei**: siehe `osfree/README.md`.
- **MSD** zeigt alle Treiber statt sechs (`DosDrvInfo`), **FDISK** sagt am
  Ende richtig, dass Esc das System neu startet (beides von `main`
  56990a77).
- Umlaute in Meldungen von CMD, NET, NET1, MD5SUM, RBOX, SMBCLI, W32.SYS und
  CIRRUS.SYS.

Geprüft: QEMU (RUNALL vorher und nachher bytegleich), 86Box mr286 mit 16 MB
(alles oben), 4 MB (Start, CMD-Fenster, Dateien, Kompatibilitätsbox),
Aktualisieren einer 5.6.2 von Disketten. Build 240.657 ebenso: Einrichten
von der Setup-CD auf eine leere Platte; Word 6 und Excel 5 zugleich,
Excel-Tabelle in Word bearbeitet und aus Word gedruckt (PCL, Seite aus
86Box dekodiert und angesehen).

Funde aus dem Betatest der 6.7 (25.12.2026, wie 6.7 c2f634a3, auch 5.7):
Alt+Tab, Task-Manager und Strg+Umschalt+Esc holen den offenen Dialog
(`pop_up`), Symbole (`icon_open`) und minimiertes Vollbild (`RMAX`) zurück,
`SetFocus` lehnt gesperrte Fenster ab (`foc_off`, wie Windows 3.11), 20
Win16-Programme (`NWT`; eigene Programme begrenzt weiter `NTASK` 10, seit der 5.9 14, daher
bleibt `NQUE` bei 16), 32 Zeitgeber (`NTIM`), Tasten in Meldungen
der GUI (`VW_FOCUS` 7FFFh), `START` eines Programms der Oberfläche ohne
leere Textsitzung, Textzeile in Reversi. Geprüft: QEMU (RUNALL vorher und
nachher gleich), 86Box auf dem 286 (mr286, 16 MB, 256 Farben: Notizblock mit
Meldung, minimiertes Vollbild, Task-Manager, `START CALC`, viele Programme).

AT-DOS 5.6.1 freigegeben (Entscheidung des Nutzers, 24.12.2026: „dann hauen
wir die 5.6.1 und 6.6.1 raus“; vorbereitet seit 23.12.2026): Zweig `5.6` = 5.6 plus Korrekturen von `5.x` (24d8e9e3
SEG_REALLOC auf 64 KB und Code nie gelaufener Programme, 581928e2
Programme bei vollem Speicher, 30cc66b6 „Anzeige“ löschte den Bildschirm,
a424c7ea Programm-Manager verschwand still) und von `main` (3407eacf
leere Hilfe im Office-Ratgeber, a476f1d5 Mauszeiger als CURSORICONINFO,
bb7e7e4b SetWindowPos versteckt ohne zu deaktivieren), dazu Platz für
„5.6.1“ in Bootsektor und Titelzeile. Ein Push dorthin baut per CI das
Release `v5.6.1` (`--latest=false`, löscht `test-5.6.1`); das Release
`v5.6` bleibt unverändert stehen. Text: `docs/releases/5.6.1.md`. Jeder Fehler mit v5.6 in QEMU
nachgestellt (4 MB: 8 KB fremder Speicher überschrieben, #TS-Panik beim
Programmstart, NOTEPAD ohne Fenster, Programm-Manager weg nach Abfrage
eines leeren Laufwerks, „Anzeige“ schwarz bei 16 Farben) und
mit 5.6.1 nicht mehr aufgetreten; RUNALL wie v5.6; 86Box SCAT 286/25,
4 MB. Die beiden Office-Korrekturen (a476f1d5, bb7e7e4b) hier nur mit den
neuen Fällen der Testreihe geprüft. Mit Office 4.3c selbst (23.12.2026):
Office-Manager zeigt die Kurzhilfe, v5.6 stürzt ab (QEMU, 86Box SCAT 4 MB);
Access lädt, verlangt ohne eigenes Setup aber eine Personalisierung,
daher bb7e7e4b weiter nur mit der Testreihe.
Dazu auf 5.6.1 und 5.7 (Entscheidung des Nutzers, 23.12.2026: Word, Excel
und Access sollen laufen): 1024 (5.7: 816, dort sind es
10 statt 8 Tasks) statt 512 LDT-Einträge je Task ab 3 MB (`NLDT_MAX`,
alle LDTs zusammen höchstens 64 KB in LDTD; Bedarf der GUI-LDT:
Word 6 611, Access 2.0 595, Excel 5 519) und INT 21h 5Ch meldet Erfolg,
weil der 5.x-Kernel FAPI_FILELOCK nicht kennt (Word brach mit „SHARE.EXE
laden“ ab). SetFocus auf ein unsichtbares Hauptfenster macht es aktiv
(main e6acb1e0) – sonst nahm Word nach „Tips und Tricks“ keine Taste mehr an.
QEMU: Word und Excel laufen samt Eingabe mit 8 MB (Excel mit SWAPPATH),
PowerPoint mit 6 MB; mit weniger enden sie mit einer Schutzverletzung,
weil der Speicher fehlt. 86Box SCAT 286/25 mit 8 MB (5.6.1): Word nimmt
Text an, Excel Zahlen. Grenze: Kommt NOTEPAD noch mit der Oberfläche in Verbindung und
fehlt erst danach Speicher (Menü), endet es weiter ohne Meldung.
Office-Tempo auf dem 286 (Entscheidung des Nutzers, 24.12.2026: „Ja,
alles“; GUI und HPFS.IFS auch in 6.7, dort `docs/OPTIMIERUNG.md` B25). 86Box, 286/25 mit MR BIOS,
16 MB, 640×480×256, FAT, Start von Word 6 auf frischer Platte bis zur
letzten Bildausgabe 35,7 -> 19,6 s (Windows 3.1: 14,0), zweiter Start in
derselben Sitzung Word 29,0 -> 15,0 s (12,4), Excel 5 15,2 -> 10,5 s (7,7).
Bedienen, Mittel in ms (Windows / vorher / jetzt): Excel Bild ab
234/311/205, Bild auf 224/299/198, Pfeil 166/224/154, rechts 189/248/172,
Tippen 36/51/34, Neuzeichnen 747/1079/855; Word Bild ab 874/1163/912,
Bild auf 560/788/612.
- FAT: Suchen nach 8.3-Namen gemerkt (`dn_slot`, 64 Plätze in fat.c). Ein
  Treffer prüft sich am gemerkten Platz selbst, „gibt es nicht“ gilt bis
  zum nächsten Schreiben in ein Verzeichnis; auch das Fehlen von
  `EA DATA. SF` wird gemerkt (vorher je Pfadteil ein Lauf durch den Stamm).
- HPFS: dieselbe Idee in HPFS.IFS (`find_nc`, 64 Namen bis 14 Zeichen, bis
  zum nächsten Schreiben), Datum mit `DIV` statt Bit für Bit; Word bis zur
  Ruhe 42,8 -> 28,0 s (Modul 3,6 KB größer).
- Uhr ohne Kernelaufruf: `SEG_TICKS` (`FAPI_SEGCTL` 17) gibt der GUI einen
  nur lesbaren Selektor auf die Kerneluhr (`gui_tick`); Word fragte sie beim
  Start 27.000-mal. Volle Runden der Hauptschleife auf dem 286 alle 20 ms,
  solange Programme rechnen (`RUNDE`).
- Schriften: Hinten wird erst beim ersten Zeichen eingerichtet, mit genau
  so viel Speicher wie nötig (vorher 64 KB je Schrift); Zeichen und
  Vorschübe stehen in `X:\DOS\SYSTEM\GLYPHS.DAT` (darf gelöscht werden,
  höchstens 516 KB, gilt nur für diese Schriftliste und diesen Bau;
  geschrieben im Leerlauf, beim Verdrängen und am Ende der GUI). Freier
  Speicher zählt jetzt den Platten-Cache mit: vorher blieb es auch bei
  16 MB bei acht statt 16 gleichzeitig eingerichteten Schriften.
- MDI „Nebeneinander“ und „Überlappend“ (`gui/mdi.c`, 25.12.2026) gaben auch
  verkleinerten Fenstern eine Fenstergröße. Jetzt bleiben sie Symbole am
  unteren Rand, die offenen Fenster reichen bis an das oberste Symbol.
- Schriftmaße (25.12.2026): Die Höhentabelle der eigenen Schriften (`ATht`,
  `hoehen` in ttf.c, seit 24.12. abends) wurde Größe für Größe abwechselnd
  mit `OS/2` gelesen, jedes Mal mit neuem Dateipuffer – 0,2 s je Schrift.
  Jetzt am Stück und beim Laden nur die gebrauchte Größe, dazu merkt
  `ras_row` seine Antworten. Word auf dem mr286 (25 MHz, 16 MB, 256 Farben,
  vor der Tabelle / mit ihr / jetzt): erster Start auf frischer Platte bis
  zur Ruhe 15,1 / 19,2 / 15,1 s, Start nach dem Einschalten bis zur letzten
  Bildausgabe 11,9 / 12,6 / 11,9 s. RUNALL mit 16 und 256 Farben gleich.
- INI: Zeilensuche mit `REPNE SCASB`, letzter Abschnitt gemerkt; NE-Lader
  behält seine Reserve (`np_give`) statt sie je Segment neu zu holen;
  CD-Maske für INT 2Fh 15xxh 5 s gemerkt; MEMINFO zählt in ganzen Bytes.
- Kernel: Lesen aus dem Platten-Cache geht direkt ins Programm
  (`kf_blk_copy`, vorher über einen Zwischenpuffer); die Speichersuche
  prüft große Bereiche wortweise (`word_lo`, `skip_usedw`) und merkt sich
  den belegten Anfang (`hint_up`; gegen die alte Fassung mit 150 zufälligen
  Folgen zu 6.000 Schritten verglichen).
- Zeichnen mit 256 Farben: Kerne in Assembler (`mono8`, `nib8`, `map8`,
  `rop_*`), Symbole als ganzes Rechteck statt je Zeile (`fast8`),
  angeschnittene Buchstaben byteweise statt je Punkt, Schattenbild zur Karte
  über `blk_rows` (gcrt.asm).
- Fenster: sichtbarer Bereich je Fenster gemerkt (`clip_win`, gilt, bis
  sich `win_gen` oder `cw_gen` ändert – wer Stil oder Ende eines Fensters
  ändert, erhöht `cw_gen`), Suche in der Fenstertabelle in Assembler
  (`wkid`, `wscan_up`, feste Versätze in `struct wnd`, beim Übersetzen
  geprüft); Schrift je Font-Griff gemerkt (`tt_memo`, `tm_gen`).
Geprüft: RUNALL (13 Protokolle) wie vorher, Dateioperationen auf FAT
(Anlegen, Umbenennen, Löschen, Verschieben, lange Namen) wie vorher und
`fsck.fat` sauber in QEMU, ebenso auf HPFS (`hpfsck.py`); 86Box MR BIOS und SCAT, Bild mit und ohne
GLYPHS.DAT gleich.

Registry auch ohne SHUTDOWN gespeichert (Entscheidung des Nutzers,
24.12.2026, 5.6.1 und 5.7): REGSRV sicherte 2 s nach der letzten Änderung
über einen zweiten Thread, den 5.x nicht kennt – gespeichert wurde nur bei
SHUTDOWN und `REGSRV /STOP`. Jetzt wartet der Dienst, solange etwas offen
ist, mit Frist auf den nächsten Kunden (`NPIPE_CONNECT`, DX = ms) und
sichert 5 s nach der letzten Anfrage, spätestens nach 60 s. Das Schreiben
rechnet Zeiten und Zahlen mit 16 Bit (Datei gleich, mit 98 KB verglichen). Excel trug seine
rund 3.400 Einträge sonst nach jedem harten Ausschalten neu ein (86Box
286/25 mit 16 MB, SCAT und MR BIOS, Start bis Ruhe: 5.6.1 55 -> 30 s,
5.7 45 -> 20 s).
Mehrere Office-Programme zugleich (vom Nutzer gemeldet auf 6.6, hier
nachgestellt 23.12.2026): Alle Win16-Programme teilen sich die LDT der
Oberfläche. War sie voll (Excel neben Word 6), scheiterte das Nachladen
eines Codesegments, und die ganze Oberfläche endete samt offenen
Dokumenten. Jetzt hält sie 6 Plätze dafür zurück (`np_hold` in
gui/w16ldr.c): Excel wird mit Meldung abgelehnt, Word läuft weiter.
Mit 256 Farben realisiert nur noch das aktive Programm die Palette im
Vordergrund (main 701e5147). Dazu wächst die Klassentabelle (main 96e01e95). Geprüft in QEMU mit 16 MB (Word + Excel,
Excel + PowerPoint: hier abgelehnt) und RUNALL,
86Box SCAT 286/25 mit 16 MB (Word + Excel, auf 5.6.1 und 5.7).
Danach (Entscheidung des Nutzers, 24.12.2026: mehrere Office-Programme
gleichzeitig, 5.7 und 5.6.1) wächst die LDT je Task bei Bedarf: Start mit
512 Einträgen (unter 3 MB 256), `kf_ldt_grow` (shrseg.c) verdoppelt bis
8.192 in einen eigenen Block, nach dem Taskende wieder klein. Statt LDTD
(alle LDTs in 64 KB) hat jeder Task ein GDT-Fenster `LDTW(t)`; `ldt_free`
sucht ab der letzten Fundstelle, das oberste Achtel der ersten 512 bleibt
den gemeinsamen DLL-Segmenten.
Zwei Kernelfehler fielen dabei auf, beide älter:
(1) `SEG_TOCODE`/`TODATA`/`REALLOC`/`ALIAS` lehnten ein ausgelagertes
Segment still ab. Ging ein Codesegment zwischen Laden und `SEG_TOCODE`
hinaus, blieb es Daten, der erste Aufruf endete mit #GP (PowerPoint neben
Word und Excel). `seg_back` in neload.c holt es jetzt zuerst zurück.
(2) Codesegmente, die ein Programm noch nie gebraucht hatte, belegten vollen
Speicher (Word, Excel und PowerPoint: 7,5 von 16 MB). Fehlt Speicher, gibt
`abs_drop` ihn frei (`CODE_GONE`), `seg_back` holt ihn genullt zurück, wenn
die GUI das Segment lädt. Schon geladener Code: siehe `SEG_DISCARD` unten.
Bedarf der GUI-LDT: Word + Excel 1.103, mit PowerPoint rund 1.520.
Geprüft in QEMU auf beiden Linien: Word, Excel, PowerPoint und Access (dieses
bis zur Personalisierung) zusammen mit 16 MB, Word + Excel mit 8 MB, DOS-Box
daneben, RUNALL unverändert (16 Farben, 5.6.1 auch 256); nur 5.6.1: Word +
PowerPoint mit 6 MB, Word allein startet mit 4 MB (vorher Schutzverletzung).
SWAPPATH=C:\SWAP 8192.
86Box SCAT 286/25 mit 16 MB: Word + Excel mit
Eingabe; mit 8 MB Word + PowerPoint; mit 4 MB Start der GUI und NOTEPAD
(jeweils 5.6.1 und 5.7).

Voller Speicher und Office-Setup (Auftrag des Nutzers, 24.12.2026; 5.7 und
5.6.1):
(1) Waren RAM und SWAPPER.DAT voll, scheiterte in der GUI ein Nachladen und
beendete alle Programme samt offenen Dokumenten. Jetzt:
- `SEG_DISCARD` gibt es auch auf dem 286: Bit „conforming“ im Zugriffsbyte
  (`ACC_DISC`) = der #NP-Handler lädt das Segment neu. Fehlt Speicher, nimmt
  `seg_out` mit einer gemeinsamen Uhr Daten (auslagern) und Win16-Code
  (`disc_one`: verwerfen); Selektoren auf dem Kernelstapel bleiben
  (`scan_w`). Bit 6 im reservierten Deskriptorbyte taugt dafür nicht: der
  386 (QEMU) liest es als D/B-Bit. Der eigene Code von GUI.EXE bleibt fest.
- Die Plätze der Auslagerungsdatei sind verkettet (`SWN`), ein Segment muss
  nicht mehr am Stück hineinpassen. 256 KB (`SW_RES`) bleiben für das
  Nachladen zurück, neue Anforderungen bekommen sie nicht.
- `seg_slide` schiebt als letztes Mittel belegte Segmente zusammen.
- Reicht es trotzdem nicht, endet nur das Programm, das nachladen wollte
  („Nicht genug Speicher: … wurde beendet.“, `xc_nomem` in gui/krnl.c).
(2) Der letzte Dialog des Office-Setups („Windows neu starten“) lag hinter
„Programme“, das Setup schien zu hängen. Beim Anlegen der Gruppe setzte
`mdi_act` den Fokus und holte so den Rahmen nach vorn; das tut es jetzt nur,
wenn kein anderes Programm aktiv ist.
(3) „Windows-Neustart“ endete mit 4 MB (beim zweiten Mal auch mit 8 MB) in
CMD mit „zu wenig Speicher für die Grafik“: Dem Kernel fehlte `EXEC_REPLACE`,
die alte GUI blieb liegen. Nachgezogen aus 6.6. Eigen auf 5.x: Passen alte und
neue GUI nicht zugleich in den Speicher (4 MB, vorher Word offen), gibt
`EXEC_REPLACE` erst die Segmente des Aufrufers frei und lädt dann.
(4) Access neben Word und PowerPoint: „WZBLDR.MDA nicht gefunden“, die
Dateitabelle war voll. `FILES=` jetzt wie 6.x mindestens 64 ab 4 MB, 120 ab
8 MB, höchstens 219 (mehr passte nie in das Kernelsegment).
(5) Excel blieb beim allerersten Start (`Basics=0`) und bei „? /
Kurzübersicht“ auf dem Startbild stehen. Nachgezogen von main (755be342,
b669c76c): Haken gelten systemweit, WH_JOURNALPLAYBACK, InSendMessage und
ReplyMessage. Dazu behoben (auch 6.x): `WinExec` wartet, solange der erste
Rundruf des neuen Programms läuft, auch wenn er noch bei einem anderen
Programm ist – sonst hing Excel nach der Rückkehr.
(6) Platten-Cache (main f47c7378): Beim Vorauslesen konnte der alte Inhalt
eines gerade geschriebenen Sektors in den Cache kommen. `blk_read_n` liest
nur noch bis zum ersten Sektor, der schon im Cache steht, `bc_put` ersetzt
beim Vorauslesen keinen gültigen Sektor.
Geprüft in QEMU auf beiden Linien: Office 4.2c und Access 2.0 aus ihrem
Setup installiert (5.6.1 mit 8 MB; 5.7 Office mit 4 MB, Access mit 8 MB),
danach Word, PowerPoint und Access zusammen mit 8 MB, Access mit der
Beispieldatenbank (5.6.1); drei Speichertests zugleich ohne Datenfehler;
RUNALL unverändert. Excel-Erststart mit Eingabe danach, Access-
Ratgeber daneben. 86Box SCAT 286/25 auf beiden Linien: Start mit 4 und 8 MB,
Word mit 4 MB (lädt einige Minuten) und 8 MB, PowerPoint mit 8 MB, Neustart
der Oberfläche mit 4 MB nach Word.
(7) Mauszeiger (vom Nutzer gemeldet, 24.12.2026: beim Office-Setup auf dem
286 stand er): Die Oberfläche bewegte ihn nur in ihrer Hauptschleife, also
nie, während ein Win16-Programm rechnete oder Dateien las und schrieb. Beim
reinen Rechnen wechselte auch der Task nicht – alle Sitzungen standen (QEMU:
3 bis 5 s am Stück). Jetzt ruft der Takt, wenn er ein Win16-Programm im
Ring 3 unterbricht, `ptr_entry` in gcrt.asm (`SEG_PTRHND`, `ne_ptr` in
neload.c): neueste Mausstelle mit `MOU_PEEK` nachsehen, Zeiger nachziehen,
nach 50 ms abgeben. Unterbricht er Code der Oberfläche, geschieht nichts (sie
zeichnet vielleicht). Dazu sieht `gdi_ptrpoll` in `f_rw`, `dos_int` und beim
Laden von Programmen nach. Klicks bleiben in der Warteschlange; Bewegungen
ersetzen ab vier Einträgen die letzte, sonst fehlte den Klicks der Platz.
Symbol von Access (WM_QUERYDRAGICON) und Alt+Tab-Feld aus einer Bitmap: wie
6.6.1 (main e791d61c).
Geprüft in QEMU auf beiden Linien mit 16 und 256 Farben (Programm, das 12 s
rechnet und 12 s kopiert, Zeiger in jedem Bild; mitlaufendes Programm höchstens
0,3 s aufgehalten), Office-4.2c-Setup mit bewegter Maus ganz durchgelaufen
(5.6.1), RUNALL unverändert. 86Box SCAT 286/25 mit 16 MB:
Zeiger läuft auf beiden Linien, das mitlaufende Programm wartet höchstens
0,7 s (vorher bis 13,9 s).
(8) Listen mit eigenem Zeichnen (LBS_OWNERDRAW*) melden jeden Wechsel von
Auswahl und Fokus sofort per WM_DRAWITEM (ODA_SELECT/ODA_FOCUS), Folge an
WfW 3.11 gemessen (R_CTL „USER.Ctl.Owner“); vorher nur WM_PAINT, das
Setup von Office und Access (Mehrfachauswahl) führt Balken und
Beschreibung aber nur an ODA_FOCUS nach. LB_ADDSTRING/-INSERT/-DELETE
zeichnen auch nach dem ersten Bild neu, die Auswahl behält dabei ihre
Nummer (3.1). Geprüft: beide Setups in QEMU auf beiden Linien, RUNALL ohne
neue Abweichung, R_CTL in 86Box SCAT 286/25 mit 16 MB.

Dieselbe Mappe zweimal (24.12.2026; 5.7 und 6.7, Merkliste (185)):
Einträge auf Dokumente gehen per DDE an das laufende Programm, ein
zweites Excel öffnet die Mappe schreibgeschützt, schreibgeschützte
Mappen mit Makros sind nicht mehr leer. Geprüft in QEMU mit Excel 5
(16 MB), Sollwerte aus Windows 3.11 mit SHARE auf `main`.

Kopieren von CD und auf HPFS (Entscheidung des Nutzers, 24.12.2026; 5.7
und 6.7, die Platzsuche auch 5.6.1 und 6.6.1): `alloc_run` in hpfs.c
überspringt belegte Bytes am Stück; HPFS liest bis 15 Sektoren voraus
(`DH_BLKREAD`, BX Bits 8–15); `cd_ra` (blkmnt.c) liest Dateidaten zu 32 KB
je Befehl (unter 4 MB RAM 16) und merkt sich 8 einzelne Blöcke
(Verzeichnisse), höchstens 2 s und nicht über einen Lesefehler hinweg –
IDE.SYS und AHA154X.SYS melden dafür `DRV_CNT_CDRUN`; `bc_wb` schreibt bis
16 benachbarte Sektoren eines 16-KB-Stücks in einem Auftrag; `far_cpy`
in hpfs.c und iso9660.c wortweise. 86Box SCAT 286/25, 16 MB, AHA-154xC,
CD 8x, Sekunden bis Programmende (5.6 -> 5.7): 81 Office-Dateien
(12,7 MB) CD -> HPFS 135,6 -> 67,5; 100 Dateien zu 12 KB -> HPFS 90,9 ->
22,4, -> FAT 22,7 -> 15,8; 8 MB CD lesen 14,1 -> 11,0, HPFS lesen 33,0 ->
17,1, schreiben 37,6 -> 16,2, FAT schreiben 31,3 -> 16,6. Geprüft: Inhalte
gleich, hpfsck und fsck sauber; SCAT auch mit 4 MB und CD an IDE; vier
XCOPY gleichzeitig (QEMU, SCAT); Setup von Office 4.2c von CD auf eine
HPFS-Startplatte (QEMU). Dazu `alloc_more`: Schrieben
mehrere Programme zugleich, zerfiel eine große Datei in Hunderte Bereiche
und meldete nach 480 „Datenträger voll“; ab neun Bereichen geht es jetzt
512 KB weiter in einem freien Lauf weiter (COPY 8 MB neben drei XCOPY: 438
-> 13 Bereiche).

Rückport aus 6.3/6.4, Teil 1 Fehlerbehebungen (Auftrag des Nutzers,
27.11.2026: „nimm das, was aus 6.x wichtig für 5.x ist“): of_release
hält refs = 1 bis zum Ende des Schließens (Eintrag wurde sonst derweil
neu vergeben), FAPI_SEEK gibt die begrenzte Stelle zurück, DETACH-Meldung
von CMD nicht in die Umleitung (`con_out`), FORMAT nimmt Köpfe/Sektoren
aus der BIOS-Geometrie (`fapi_fsinfo.disk`, DosDiskInfo), WGET mit
Weiterleitungen bis 512 Zeichen, CMD fragt „Stapelverarbeitung
abbrechen“ nur nach einem Abbruch durch das System (`task.ab`/`child_ab`,
`RCAB`/`CRCAB`, FAPI_QCHILDRC BX = 1). In QEMU geprüft (isapc 4 MB: drei
DETACH mit Umleitung zugleich, FORMAT einer zweiten Platte mit 8/32 ->
BPB 32/8, CHKDSK, fsck sauber). Erstes Codesegment danach 65.267 Byte
(253 frei!) – neuer Kernelcode nur noch nach KTEXT2 (52.390).
Teil 2 Werkzeuge ohne Kernelbedarf (27.11.2026, Quelltexte unverändert
aus main): DIFF, PATCH (lines.h), SED, HEXEDIT, WHERE, DU, DF, TOUCH, TEE,
XARGS, SEQ, SLEEP, TIMEOUT, BASE64, SHA256SUM (task_md5sum.c aus main),
FREE, UNAME, WHOIS, DIG und NSLOOKUP (dnsq.h), AT; alle in HDDOS (Platte,
Setup-Disketten füllen sich selbst). In QEMU geprüft (isapc 4 MB:
diff/patch/sed/base64/Prüfsummen gegen den Rechner, where/du/df/free/
uname, AT-Liste). Noch offen aus 6.3/6.4: PS/KILL/TOP und UPTIME
(PROC_INFO2), ARP (NET_NEIGH), TRACERT (ttl_out), BACKUP/RESTORE
(FIND_SNAME, FAPI_UNINAME), CURL (TLS herausnehmen), CMD-Erweiterungen
(BEEP/TITLE brauchen FAPI 61h/62h), Kernel: PANIC.LOG, RUN=, LEDs/MODE
CON RATE, Netzdrucker, NDRV 16 + DEINIT, Treiber-Startcode freigeben,
CD-Vorauslesen – alles nur mit Platz im ersten Codesegment bzw. in KTEXT2.
Platz (27.11.2026): der Ton-Teil (FAPI_AUDIO, aud_*/fm_*/md_*) steht
jetzt in `kernel/audio.c` (KTEXT2; Einsprünge `aud_fapi`, `aud_task_end`,
`aud_reg`/`aud_busy`/`aud_gone` für DevHlp und drv_unload, Thunks
`kf_aud_drvcall`, `kf_task_ses`). Danach Code 62.773 + 54.975 Byte. In
QEMU geprüft (isapc 4 MB mit sb16 + adlib: PLAY KLANG.WAV und ODE.IMF im
Mitschnitt, MIXER).
Teil 3 (27.11.2026): Rechenzeit je Task (`task.cpu`/`born`, gezählt am
Eingang von `sched`, FAPI_PROC `PROC_INFO2`) mit PS, KILL, PSTREE, TOP,
UPTIME (proc.h aus main); CMD-Befehle aus FreeCOM/NT (Patch 8a90e5a aus
main passte ohne Änderung: PUSHD/POPD/DIRS, HISTORY, ALIAS, WHICH, CDD,
SET /P /A /E, IF /I/DEFINED/EQU…, FOR /D /R /L /F, CALL /Y, COPY /Y /V
/A /B, DEL /P /Q /S, DATE/TIME /T, DIR /L, BEEP, TITLE; Stand in
`docs/CMD-FREECOM.md`), dazu FAPI 61h `FAPI_BEEP` und 62h
`FAPI_SETTITLE`. In QEMU geprüft (isapc 4 MB: ps/pstree/uptime/kill,
Stapeldatei mit den neuen Befehlen). Code 63.169 + 54.975 Byte, CMD
63.766 Byte (voll).
Teil 4 Netz (27.11.2026): TCPIP.SYS `NET_NEIGH` (Patch f196e5a aus main),
ARP, TRACERT, ROUTE, CURL – CURL mit `apps/tlsstub.c` statt TLS (https
meldet „erst ab 6.3“). In QEMU geprüft (isapc 4 MB, ne2k_isa: DHCP, PING,
ARP -a, TRACERT -d, ROUTE PRINT, CURL gegen einen HTTP-Server auf dem
Rechner).
Teil 5 (27.11.2026): Tastatur-LEDs (kbd.c `led_go`/`led_ack`, Patch
bce26f8 aus main; Feststell/Rollen beim Start aus dem BIOS,
`KBDSHIFT_SCROLL`) – geprüft QEMU (`-trace ps2_set_ledstate`: 2, 6, 7, 5)
und 86Box SCAT (286: Num/Feststell/Rollen gedrückt, Tippen danach
normal); `RUN=` in der CONFIG.SYS (`cfg_nth`, `run_boot` nach PROTSHELL,
nicht beim F5-Notstart; ausgeliefert mit `RUN=AT.EXE /SERVICE`) – in
QEMU geprüft (TAIL -f läuft losgelöst, fehlendes Programm gemeldet, AT-
Dienst endet ohne Aufträge). Code 64.014 + 54.975 Byte. Offen aus 6.3/6.4:
MODE CON RATE/DELAY (FAPI 60h), BACKUP/RESTORE (FIND_SNAME, UNINAME),
PANIC.LOG, Netzdrucker, NDRV 16 + DEINIT für IDE/AHA154X/NCR5380,
Treiber-Startcode freigeben, CD-Vorauslesen.
Teil 6 (27./28.11.2026): `rtc_stamp`/`rtc_set` nach k2misc.c (fern;
Thunk kf_rtc_stamp entfällt); `MODE CON RATE=/DELAY=` (FAPI 60h, Patch
068e359) – QEMU und 86Box SCAT (Wert angenommen und zurückgemeldet,
Tippen danach; ob die Wiederholung langsamer wird, zeigt der Test dort
nicht – xdotool wiederholt selbst); BACKUP/RESTORE mit `FIND_SNAME`,
FAPI 63h `FAPI_UNINAME` (fat.c `uni_fapi`) und FORMAT `/BACKUP` – QEMU
(Platte -> Platte mit langen Namen, ß und griechischem Namen: Inhalte
gleich, fsck sauber); Netzdrucker `NET USE LPT1: \\server\drucker`
(ufs.c `ufs_lpt*`, UFS_GETT, SMBCLI/NET aus main) – QEMU mit ne2k_isa
gegen Samba (/tmp/claude-0/prn/run5.sh: COPY auf LPT1, ECHO > PRN, /D).
Lehre: Patches aus main mit `patch` ohne `-F3` einspielen – mit Unschärfe
landeten Blöcke mitten in fremden Strukturen und Kommentaren (baute
trotzdem). Code 63.492 + 56.531 Byte, SMBCLI 64.496 Byte (voll). Offen:
PANIC.LOG, NDRV 16 + DEINIT für IDE/AHA154X/NCR5380, Treiber-Startcode
freigeben, CD-Vorauslesen.
Teil 7 (28.11.2026): `NDRV` 6 -> 10 (MEMMAP_SEL 1A8h, KCODE2 268h –
kern.h, mem.h, build.sh; mehr kostete DGROUP und GDT-Plätze ohne Bedarf,
main hat 16), `DRV_DEINIT` für IDE (nIEN), AHA154X (IRST) und NCR5380
(Bus los) aus 8a90e5a; Startcode der Treiber nach dem Laden frei (Patch
64ea466: Startfunktionen in `ITEXT`/`ICODE` hinter dem BSS, dcrt0 meldet
`_init_start` in `buf_off`, load_driver kürzt beide Deskriptoren und gibt
die Einheiten dahinter frei; mkfx `FX_FLAG_GAP` lässt die BSS-Nullen aus
der Datei, load_image setzt sie ein; `tools/initcheck.py` prüft in
build.sh je Treiber, dass Laufzeitcode nichts in ITEXT ruft). Neue
Startfunktionen in Treibern gehören in ITEXT. Geprüft: QEMU (IDE, SB16
mit Mitschnitt, NE2000 + TCPIP, DEVLOAD /U SB16 und IDE + neu laden,
XCOPY, CHKDSK, fsck sauber) und 86Box SCAT (286 prüft die gekürzten
Segmentgrenzen: AHA-154x mit IRQ, Maus, SB16 mit PLAY, XCOPY, CHKDSK,
fsck sauber; AHA154X entladen und neu laden). Absturzprotokoll
(`kernel/panic.c`, KTEXT2): anders als main nur der Plattenweg – der
Kernel liegt hier nicht an fester Stelle (PROTECTONLY=), und die BIOSe
der 286er testen beim Neustart den Speicher. `pn_boot` (kmain, vor
chk_pending; nicht bei F5, Diskette, Wechselplatte) hängt ein Protokoll
aus `\DOS\SYSTEM\PANIC.DAT` (2 KB, SH, Kennung „ATPNDAT1“ + Zeit in
Sektor 0, Sektoren über ifs_bmap gemerkt, Datei bleibt zu) an PANIC.LOG
und legt die Kennung neu an; `panic()` -> `pn_save` (Meldung, Build,
Task, Ende des DMESG-Rings in einen 2,5-KB-Puffer aus kseg_dma) schreibt
über `kf_pn_io` direkt über den Treiber – nur wenn niemand im Treiber
steckt (`drv_busy` in drv_request) und die Kennung noch dort steht;
current = -1, der Treiber wartet in der HLT-Schleife. Gelingt es, wartet
die Panik auf eine Taste und startet neu, sonst hält sie an wie bisher.
klog_head/len/mid heißen jetzt pn_khead/pn_klen/pn_kmid (sichtbar für
panic.c), KLOG_OFF steht in kern.h. Testweg: vorübergehend
`if (a1 == 4242) panic(...)` in FAPI_BEEP, `BEEP 4242`
(/tmp/claude-0/t5/pn.sh). Geprüft: QEMU (IDE) und 86Box SCAT (AHA-154x).
CD-Vorauslesen (cdra.c) bewusst nicht übernommen: es wirkt nur mit
Treibern, die 32 KB je Befehl melden (IDE.SYS-ATAPI, AIC7XXX – den gibt
es hier nicht), braucht einen 32-KB-Puffer (auf 2 MB zu teuer) und das
CD-Laufwerk des SCAT hängt am Adaptec. Damit ist der Rückport aus
6.3/6.4 durch; über IPC (FAPI 68h–6Ah) ist nicht entschieden.

`5.0` = AT-DOS 5.0 mit Fehlerbehebungen bis vor 5.1 (fd41ed9), Release
`v5.0`; `5.1` = das freigegebene 5.1 (7838b78, Build 240.76 im Release
`v5.1`; der Tag `v5.1` zeigt noch auf b7a9c89 – die CI hat beim Erneuern
des Releases den alten Tag stehen lassen); `5.2` = das freigegebene 5.2
(Entscheidung des Nutzers, 14.11.2026; ein Push auf `5.2` erzeugt per CI
das fertige Release `v5.2`); `5.3` = das freigegebene 5.3 (Entscheidung
des Nutzers, 15.11.2026, ein Push auf `5.3` erzeugt das Release `v5.3`,
„neueste“ bis 5.3.1); `5.3.1` = Fehlerbehebungen für 5.3 (15.11.2026,
Release `v5.3.1`); `5.3.2` = 5.3.1 plus DIR /S (15.11.2026, Release
`v5.3.2`; „neueste“ ist seitdem `v6.0`, die 5.x-Releases setzen
`--latest=false`); `5.4` = 5.3.2 plus Rückportierungen aus 6.1
(Entscheidung des Nutzers, 17.11.2026: Speicher wie OS/2 1.x, LOOP/
DoubleSpace/DriveSpace/PACKDISK, DEVLOAD, DMESG, STRINGS, MD5SUM/SHA1SUM,
HEXDUMP/XXD, schnellere Maussuche, Mode-X-Zeiger; Titel/VER „5.4“,
FAPI_VERSION 0528h, Bootsektoren „5.4“; Release `v5.4`, ebenfalls
`--latest=false`). Nach dem Release behoben (17.11.2026, auch auf
main): lief ein DriveSpace-Container beim Kopieren voll, blieben im
Inneren verlorene Ketten – loop.c hielt den Cluster, der nicht mehr
passte, gepuffert, danach scheiterte jeder Zugriff auf andere Cluster
(auch Verzeichnisse), die FAT bekam die Ketten, die Einträge nicht.
Jetzt fragt fat.c `alloc_cluster` vorher `loop_room` (Platz für den
gepufferten und einen neuen Cluster, ungepackt), dbl_load verwirft
einen Cluster, der nicht mehr passt; in QEMU (isapc 4 MB) geprüft:
2-MB-Container voll, CHKDSK/PACKDISK /CHECK/cvfchk/fsck sauber, Inhalte
gleich. SYS /A kopiert jetzt auch `\DOS\MDOS`, `\DOS\SYSTEM\SFBANK` und
`\DEMO`, ATSYS ebenso (vom Nutzer gemeldet; Fix aus main), beide ohne
Systemdateien. `5.x` = Weiterarbeit, die CI
veröffentlicht die Vorabversion `v5.x`; `main` = 6.0.
Zweige anlegen und löschen geht aus der Umgebung (seit 13.11.2026).

5.6 in Arbeit (Auftrag des Nutzers, 01.12.2026: Rückport aus 6.5 mit
Win16 und GUI; er nimmt auf dem 286 eine ET4000 oder Cirrus). Schritt 1
(aa5437b): drittes Codesegment KTEXT3 (KCODE3 270h), LDTs aller Tasks
am Stück im Segment LDTD (512 Einträge, unter 3,5 MB 64), Merker D_ALIAS.
Schritt 2 IPC (02.12.2026): `kernel/sem.c`, `shrseg.c`, `npipe.c`,
`ipc7.c` aus main in KTEXT3 (K3MODS), `kernel/task.h` wie auf main
(`PR(t)` = t – ein Thread je Task, THREAD_CREATE -> FAPI_ERROR, SELF/
STATE/EXIT gehen), Speicher in 256-Byte-Einheiten statt Seiten (shrseg
`PG_LIN(u)` = u << 8, Deskriptorbasis 24 Bit; sem.c RAM-Semaphore mit
Basis | 80000000h), Thunks kf_* am Ende von kernel.c, QHANDTYPE meldet
OF_NPIPE als Pipe. Lehre: k2.h hatte kein Inline-`irq_restore` – sem.c/
ipc7.c riefen es nah aus KTEXT3 ins erste Segment (Kernel-Panik #UD beim
Start); vor jedem Commit nahe Fremdaufrufe der K2/K3-Module prüfen (wdis,
`E8` auf Namen, die nicht im Objekt stehen). IPCTEST überspringt die
Thread-Teile, wenn DosCreateThread scheitert (gleiche Quelle auf main).
Geprüft QEMU isapc 4 MB und 86Box SCAT (286): SEMTEST, SHRTEST S/C,
NPTEST S/C, IPCTEST alles in Ordnung. Erstes Codesegment 65.298 Byte
(222 frei!).
Schritt 3 NE-Lader (02.12.2026): `kernel/neload.c` aus main in KTEXT3
(pg_t = 256-Byte-Einheit, PAGES/PG_LIN dafür, kein Kernel-Alias, NEX je
Task hinter den Modulen im Segment `ne_sel`, keine Ladersperre – jeder
FAPI-Aufruf hält ohnehin klock; NEMOD 6 statt 15 = 25 KB Tabelle, erst
beim ersten NE-Programm). FAPI 64h–67h verteilt `ne_fapi` in neload.c
(erstes Segment voll; Thunks kf_user_str/kf_resolve/kf_mem_get/
kf_seg_free/kf_klog). `ldt_free` überspringt DLL-Einträge (NE_SH),
kf_seg_alias dient jetzt auch VioGetBuf/VioGetPhysBuf. INT n aus Ring 3
(SEG_INTHND der GUI): start.asm `exc13` -> `gp_r3` -> `ne_r3int` mit dem
286-Rahmen (Fehlercode, IP, CS, FLAGS, SP, SS). Platz auf Diskette 1:
COMPRESS und CUT nach HDDOS. Geprüft QEMU und 86Box SCAT mit einem NE-
Testprogramm + DLL (format os2, nur im Scratchpad): Import, LibMain,
DosLoadModule/GetProcAddr, SEG_INTHND mit INT 21h; viermal, MEM gleich.
Erstes Codesegment 65.434 Byte (86 frei!).
Schritt 4 GUI (02.12.2026): `gui/`, `apps/atgui.*`, die FX-Programme
(programm, dateien, notizen, uhr, rechner, sysinfo, gtest, corefont mit
lzx.c), `include/guiproto.h`, `tools/mk{exp,native,icons}.py`,
`rc2dlg.py`, `bp2check.py`, `w16imp.py`, mkfx `--gui` – gleiche Dateien
wie main, build.sh-Abschnitt „GUI (Win16)“; GUI-Dateien kommen über
EXTRA auf die weiteren Disketten (\DOS, \DOS\GUI, \DEMO) und die Platte.
Kernel: SIG_IGNORE (FAPI_SETSIGHANDLER ohne Weiche), `ctrlc_key`
(k2misc.c) für kbd.c, do_break stellt ohne Weiche nichts zu. Ohne
Threads läuft der Ton über die Hauptschleife (mmsystem.c hat den
Rückfall). Dabei auf main behoben (7f2e197, auch 6.5): statischer
PAINTSTRUCT in DefWindowProc (Rechner aus der Shell mit Resten), DC-
Generation, `gui_drive()` für Start von Diskette 1. Geprüft QEMU isapc
4 MB (Shell, HALLOW, Rechner mit Strg+C, Dateien) und 86Box SCAT 286
mit ET4000 (Start von Diskette, GUI von C:, Shell -> Rechner sauber).
Erstes Codesegment 65.456 Byte (64 frei!).
MEM wie auf main (02.12.2026, „/C /P wie unter DOS und eine bessere
Übersicht“): `MEMINFO_V65` füllt k2misc.c `mem_detail` (Einheiten statt
Seiten, Treiber über ihre GDT-Deskriptoren, KSEG_IDX(0) = Bitmap
ausgelassen, LDTD als Taskverwaltung, Sitzungen aus ses[], DLLs/
gemeinsame Segmente über ne_pages/shr_pages, total/free_kb32 mit), der
PROC-Fall ist als `proc_fill5` nach KTEXT2 gewandert (mit PROC_INFO3) –
erstes Codesegment danach 65.198 Byte. Geprüft QEMU isapc 4 MB (zwei CMD:
geteilter Code) und 86Box SCAT. Mit `PROTECTONLY=NO` steht der Kernel
über 1 MB – „Konventionell frei“ ist dann fast alles.
256 Farben (02.12.2026, Auftrag des Nutzers: „Mach noch die 256 Farben
fertig, dann raus mit der Fassung“): Modus `VIO_SVGA8` (5Fh, 640×480×256
über das 64-KB-Fenster) in kernel/vgagfx.c – Chip wie main erkannt
(Kennung im Video-BIOS, dann ein Register, das einen Wert behalten muss;
„cirrus“ klein für das SeaVGABIOS von QEMU), Register: Zeiten von 12h,
Chain-4 und GC5 40h wie 13h, CRTC 13h = 50h (ET4000 14h/17h = 40h/A3h,
Cirrus SR7 Bit 0, 14h/17h = 00h/E3h, GRB = 0), Bank ET4000 3CDh, Cirrus
GR9 in 4-KB-Schritten (`sv_setbank`); `sv_ext(0)` in vga_regs vor jedem
anderen Modus. Kein Sichern beim Wechsel (300 KB): der Puffer ist nur eine
64-KB-Attrappe für Schreibzugriffe im Hintergrund, VioSetPlane scheitert
hinten und liefert nach der Rückkehr 1 = alles neu zeichnen (wie OS/2
VioSavRedrawWait). Oberfläche (gui/gdi.c, gleiche Datei wie main): 8 Bit
je Punkt, Schattenbild in 8 Segmenten zu 64 Zeilen, Palette 0–15 Grund-
farben (feste Farbnummern im Code bleiben), 16–231 Würfel, 232–254 Grau,
255 Weiß; `inv8` Gegenfarbe, `i16` nächste Grundfarbe; `SET GUICOLORS=16`.
`\DEMO\FARBEN.EXE`, GetDeviceCaps für FX-Programme (native.txt hinten).
Dabei aus dem 386-Video des Nutzers (6.5): schnelles BitBlt (fast_row),
Programme/Systeminfo zeichnen weniger neu, Ausgabe in Streifen.
Geprüft: QEMU `-vga cirrus` (FARBEN, Alt+Esc hin und zurück, Shell),
86Box SCAT 286 mit ET4000/W32i (FARBEN mit 256 Farben) und 386DX/40
mit GD5434 ISA (`n386`: FARBEN, Alt+Esc zur Textsitzung und zurück).
Lehre (nur 86Box zeigte es): die Cirrus zeigt ohne CRTC 1Bh Bit 1 nur
256 KB an – ab Zeile 409 erschien der Anfang des Bildes wieder.
VESA 1.2 als Rückfall (15.12.2026, `kernel/vbe12.c`): Karten ohne
eigenen Chipweg (Trident, Video7 …) bekommen `VIO_SVGA8` über das
Video-BIOS, wenn es VBE 1.2 mit Modus 101h kann. Der Moduswechsel
(101h bzw. zurück auf 3) läuft als kurzer Ausflug in den Real Mode über
den Stummel der Kompatibilitätsbox (286: Reset, 386: PE löschen) in
einem Block bei 1000h; was dort und in der IVT stand, sichert der
Kernel vorher, für den Aufruf gilt die IVT von vor der Box. Die Bank
wählt die Fensterfunktion der Karte direkt im Protected Mode über einen
Code-Deskriptor – nie per Reset. Vorher liest der Kernel ihren Code
(nur Register-, Port- und Sprungbefehle, Speicher nur über CS:) und
prüft die Umschaltung mit einem Muster in drei Bänken; sonst bleibt es
bei 16 Farben. DMESG nennt das Ergebnis. Geprüft in 86Box: SCAT 286 und
386DX/40 mit Trident TVGA 8900D-R (256 Farben, Alt+Esc zur Text-
sitzung und zur FreeDOS-Box und zurück), IBM VGA, OAK OTI-077 und
Paradise WD90C30 ohne VBE im ROM (16 Farben), ET4000/W32i unverändert. Version 5.6:
Titel/VER „AT-DOS 5.6“, `FAPI_VERSION` 053Ch, Bootsektoren „5.6“; ein Push
auf `5.6` baut per CI die Testfassung `test-5.6` (Vorabversion, nicht
neueste); erst nach der Freigabe kommt der Schritt für `v5.6` dazu.
Fehlerbehebungen dann auf `5.6` und `5.x`.

Versionsnummer seit 14.12.2026 nur in der Datei `VERSION` (wie main
73ddb44): build.sh erzeugt `build/atver.h` (`ATDOS_VER`, `ATDOS_OEM`,
`ATDOS_FAPI` = Haupt << 8 | Neben * 10) und `build/atver.inc` für NASM
(`%include "atver.inc"`, `NASMENV=-Ibuild/`); Titel, Startmeldung, VER,
Prompt $V, Panik, CMD, EDIT, FDISK, Boot-/HD-Sektor und ATSYS nehmen sie
daher. Die Build-Nummer 240.n bleibt unabhängig davon. In QEMU geprüft:
VER „AT-DOS 5.6 … FAPI-Version 5.60“.

SMB ohne Signatur für den 286 (Frage/Wunsch des Nutzers, 22.11.2026):
SMBCLI `-m SMB2` bietet nur 2.0.2/2.1 an (NEGOTIATE ohne Kontexte, 40
Byte) – dann signiert es nur, wenn der Server es verlangt; bei SMB 3
signiert SMBCLI immer, Abschalten am Server allein hilft dort nicht. NET
USE `/NOSIGN` reicht es weiter und merkt es in NETUSE.LST (/RESTORE liest
die Schalter jetzt wortweise). Auch auf main (gleiche Dateien). Gemessen
86Box SCAT (NE2000, SLiRP, Test-Samba): `server signing = auto` + /NOSIGN
300 KB hoch 8 s, 1 MB herunter 38 s; `mandatory` (SMB 2.1, HMAC-SHA256)
68 s / 252 s; vorher SMB 3.1.1 GMAC ~9 min für 1 MB. QEMU: beide Fälle,
Inhalte gleich. SMBCLI danach 64.428 Byte (Grenze 64 KB!).

NET USE „Kein Platz für ein weiteres Netzlaufwerk“ (vom Nutzer in 86Box
gemeldet, 22.11.2026, Z: und N:): je NET-USE-Laufwerk braucht ufs.c ein
Kernelsegment (kseg_alloc) und einen Blockgeräteplatz – mit SB16,
TCPIP, Codepages, KEYB usw. waren die 16 KSEG-Plätze belegt. Jetzt
`NKSEG` 24 (KCODE2 228h statt 1E8h, kern.h/build.sh) und `NBLK` 12. Dazu
war Z: (PRE_DRIVE, Vorlade-Laufwerk der CONFIG.SYS) für immer gesperrt
(DIR Z: „Ungültiges Laufwerk“): die Prüfungen gelten nur noch, solange
`pre_on` steht (`IS_PRE`, auch auf main). Erstes Codesegment danach
65.514 Byte – 6 Byte frei! Vor weiterem Kernelcode Seltenes nach KTEXT2.
Strg+C an der Eingabezeile verwirft sie wie COMMAND.COM (aus main
e9c14a2, `on_break` in read_line). Geprüft QEMU (isapc 4 MB, zwei
Disketten, zwei IDE-Platten, CD, SB16, NE2000, CODEPAGE: vorher der
Fehler, danach Z:/N:, DIR, Strg+C) und 86Box SCAT (Z:, N:, COPY, MEM).
Freier Platz über 2 GB (Wunsch des Nutzers, 22.11.2026, wie main
a812964): FAPI 1Eh mit BX | `FREESPACE_KB` liefert Bytes + KB
(`ifs_driver.space` füllt r[0]/r[1]; fat.c rechnet KB, ufs.c nimmt
`size` von SMBCLI), DIR in CMD zeigt ab 2 GB MB, Stub rechnet KB aus den
DOS-Bytes. Dabei behoben: ufs.c schrieb r[1] schon, der Kernel gab aber
nur ein Langwort – überschrieb die Variable dahinter. Platz: `rom_str`
(MSD) nach `kernel/k2misc.c` (KTEXT2), erstes Codesegment 65.020 Byte.
Geprüft QEMU (Z: „2.474 MB frei“, C: in Bytes) und 86Box SCAT (DIR Z:,
COPY, MSD /S mit BIOS-Namen).
Spiele mit eigenem Takt in der Kompatibilitätsbox (vom Nutzer gemeldet,
22.11.2026: Digger mit schwankendem Tempo bei Bild und Ton): läuft im
Hintergrund ein Programm, macht die Box je 2/4 BIOS-Takte einen Ausflug
zu AT-DOS (RBSLICE) – und jeder Eintritt stellt den Zeitgeber auf
18,2 Hz zurück, das Spiel verliert seinen Takt, bis es ihn neu setzt.
Jetzt prüft der INT-8-Stummel (start.asm `rbs_int8`) den Zähler von
Kanal 0: unter 8000h (schneller als 18,2 Hz) kein Ausflug. Den Vektor
zu prüfen ging nicht – FreeDOS hängt INT 8 selbst um (0070h). Geprüft
mit TT.COM (1000 Hz, 5 s nach der Echtzeituhr): QEMU und 86Box 386DX/40
mit `DETACH CMD /C L.CMD` (Endlosschleife) vorher 58–91, jetzt 5.000
Takte, 86Box SCAT ebenso 5.000; am Box-Prompt bekommt der Hintergrund
weiter Zeit (QEMU). Testfalle: mit `PROTECTONLY=NO` lädt CMD /P die Box
schon beim Start – ein zweites RBOX aus AUTOEXEC.CMD fand dann keine
Shell („Bad or missing Command Interpreter“).
MEM zeigt die Auslagerungsdatei (Wunsch des Nutzers, 22.11.2026, wie
6.1): FAPI_MEMINFO füllt mit CX >= `MEMINFO_V61` (30) `swap_kb`/
`swapped_kb` an derselben Stelle wie main (SWAPPATH=, sw_slots/sw_used),
MEM gibt „Auslagerungsdatei n K, davon belegt m K“ aus. In QEMU (isapc
4 MB, SWAPPATH=C:\SWAP 2048) geprüft.
Danach beim Nutzer auf dem SCAT weiter Ton -> kein Ton -> Ton und eine
um 3–4 s verspätete Todesmelodie, auch ohne Hintergrundlast. Ursache:
Digger fragt die Tastatur über INT 21h 0Bh ab, und RBSHELL glich dabei
einmal je Sekunde die Laufwerke ab (`cds_sync`, INT E0h 12h über RBOX) –
ein Ausflug je Sekunde, auf dem 286 ein CPU-Reset, Zeitgeber danach auf
18,2 Hz. Jetzt legt `rb_entry_prep` bei jedem Eintritt die belegten
Laufwerke (vol[].used/present) in den Stummelblock (Byte 90–93, 94 = A5h),
RBSHELL vergleicht nur diese Maske und ruft cds_sync nur bei einer
Änderung (ohne A5h wie früher je Sekunde). Gezählt über Port E9h in QEMU:
während Digger 0 statt einem Ausflug je Sekunde, IRQ 0 im Spiel 233 statt
49 je Sekunde; NET USE per DETACH bei vorn laufender (dauerhafter) Box,
danach DIR Z: in der Box geht. 86Box SCAT mit TK.COM (wie TT.COM, fragt
dazu die Tastatur über INT 21h 0Bh ab, ohne Hintergrundlast): vorher
186–217, jetzt 5.000 von 5.000 Takten in 5 s.

Setup-Disketten und Netzlaufwerke in der Kompatibilitätsbox (Wunsch des
Nutzers, 22.11.2026: „Das weiterreichen an die Penalty-Box nicht
vergessen. Auch hier, einfach mehrere Disketten erstellen, auch mit
setup Programm. Wie in Version 6.x“): build.sh – Diskette 1 `dos5.img`
(Stamm, \DOS mit SETUP.EXE, \DOS\SYSTEM mit NE2000/TCPIP/FIREWALL.INI,
**\DOS\MDOS** – anders als 6.x, weil der SCAT von Diskette startet und die
Box sonst fehlt; 51 KB frei), `autoexec.fd` mit `SETUP /START`, Rest
(`EXTRA`: Zeichensätze, HDDOS, Demos) der Reihe nach auf `dos5-2.img`
ff. (je Datei geprüft, ob sie passt; heute zwei Disketten), SETUP.ID wie
6.x. `apps/task_setup.c` von main (Titel „AT-DOS 5“, Erkennung nur
NE2000, kein FAT32). CI veröffentlicht `dos5*.img`. RBSHELL `cds_sync`
(wie BOXSHELL von 6.x): Abgleich der CDS mit INT E0h 12h bei INT 21h
4Bh/0Eh und bei Tastaturfunktionen 01h–0Ch höchstens einmal je Sekunde
(BIOS-Takt) – die dauerhafte Box (PROTECTONLY=NO) läuft schon, wenn NET
USE kommt. NET (task_net.c, auch main) sucht SMBCLI/NET1 auch im PATH.
Geprüft: QEMU isapc 4 MB (SETUP auf leere Partition: FORMAT, beide
Disketten, Start von C: mit freigeschalteter NE2000/TCPIP, Inhalt gleich
atdos-hd.img bis CONFIG.SYS/TEMP, fsck sauber; dauerhafte Box: NET USE
danach, in der Box DIR/COPY/MD/TYPE auf E:, nach NET USE /DELETE weg),
86Box SCAT (SETUP auf leere IDE-Platte mit Diskettenwechsel, NE2000
erkannt, Inhalt gleich; Start von Diskette 1, NET USE, in der Box DIR und
MD auf E:).

Samba/SMB aus 6.3 auf 5.x (Wunsch des Nutzers, 22.11.2026: „Dann noch
rein damit in die 5.x“ – **bewusst außerhalb der Zeitlinie**: der Nutzer
will auch auf der 286-Linie Daten übers Netz tauschen). Programme
wörtlich von main (SMBCLI, NET, NET1, KINIT/KLIST/KDESTROY, DOMJOIN,
LOGON, HOSTNAME; crypto/smb3c/sha512/krb5/krbcrypt/ldapc/tz/rnd), nur auf
der Platte (`HDDOS`). TCPIP.SYS/sock.h/tcp.h von main (NET_HOSTNAME, SRV,
TIME_WAIT). Kernel: `ENTMIX` (286-Fassung, start.asm irq1/irq_common,
`ent_pool`) + FAPI 5Ch DosRandom, FAPI_SETENV `ENV_CALLER`,
`kernel/ufs.c` in KTEXT2 (aus main, Thunks kf_proc_run/kf_kseg_free/
kf_drv_busy/kf_net_who, `irq_restore` inline; Auftrag wartet mit
proc_block **unter der einen Kernelsperre** – der Dienst SMBCLI --serve
braucht nur sperrfreie FAPI (UFS, NET); ohne Freigabemodi und
FAPI_FILELOCK), `DRV_UFS` (-3), FSI_REMOTE in QFSInfo, ufs_task_end.
Dabei behoben (alter Fehler): `disk_blk` zählte Loop-Geräte (drv -2)
mit – jetzt nur drv >= 0. Kernel danach Code 65.427 + 51.049 (erstes
Segment: 93 Byte frei!), Daten 53.014. Geprüft: QEMU isapc 4 MB ne2k_isa
gegen Samba 4.19 (SMBCLI 3.1.1 GMAC, NET USE, COPY 1 MB hin/300 KB zurück
bytegleich, MD, DIR, NET USE /DELETE, NET TIME) und 86Box SCAT (286/25
MHz, NE2000 300h/IRQ 10, SLiRP, Start von Diskette mit C: über IDE.SYS:
NET USE, COPY 1 MB in ~9 min – die Signatur kostet auf dem 286 –, 300 KB
hin, beide bytegleich). Testfalle: NET sucht SMBCLI in \DOS des
COMSPEC-Laufwerks – Start von Diskette braucht `SET COMSPEC=C:\CMD.EXE`.
Ungeprüft auf 5.x: Kerberos/DOMJOIN/LOGON (gleicher Code wie main).

AT-DOS 5.6 ist fertig (Entscheidung des Nutzers, 23.12.2026: „Beide
freigeben“, zusammen mit 6.6): Zweig `5.6` = Stand der Freigabe (geprüfte
Testfassung Build 240.469, a0621658, danach nur CI und Doku), ein Push
dorthin baut per CI das Release `v5.6` (`--latest=false`, neueste ist
`v6.6`) und löscht `test-5.6`. Text des Releases mit allen Änderungen von
5.5 zu 5.6: `docs/releases/5.6.md` (die CI liest ihn von dort).
Fehlerbehebungen für 5.6 auf `5.6` und `5.x` (bei Bedarf 5.6.1).

AT-DOS 5.5 ist fertig (Entscheidung des Nutzers, 20.11.2026: „freigeben
bitte“, nach seinen Tests auf SCAT und mr286 – Lotus Works mit und ohne
LTEMM, MSCDEX in MSD, CONFIG.SYS über 4 KB): Zweig `5.5` = Stand der
Freigabe, ein Push dorthin baut per CI das Release `v5.5`
(`--latest=false`, neueste bleibt `v6.2`) und löscht `test-5.5`.
Fehlerbehebungen für 5.5 auf `5.5` und `5.x`; `5.x` baut weiter die
Vorabversion `v5.x`.

F8 beim Start und CONFIG.SYS bis 8 KB (wie 6.2/main, Wunsch des Nutzers
„überall“, 20.11.2026; Anlass auf 6.2: in EDIT gespeichert – CR LF statt
LF – wurde die CONFIG.SYS über 4 KB und still übergangen): `startup[8192]`
(DGROUP 51.898), read_cfg meldet eine zu große Datei; start.asm sammelt
im Real Mode F8 aus dem BIOS-Tastenpuffer (`boot_f8`), kernel.c
`f8_wait` (1 s), `cfg_ask` je Zeile (J/Eingabe, N, Esc = Rest ohne
Fragen), `step_arg` -> CMD `/STEP` (`step_ask`: AUTOEXEC.CMD und jede
(F8 gilt nur für die AUTOEXEC.CMD beim Start – CMD setzt `step` danach
zurück; vom Nutzer gemeldet: ein späterer Aufruf fragte weiter.)
Zeile außer REM). Erstes Codesegment 65.035 Byte (485 frei!). Geprüft:
QEMU (Platte, MOUSE/IDE übersprungen, AUTOEXEC.CMD) und 86Box SCAT von
Diskette (F8 ab dem Einschalten, MOUSE.SYS übersprungen).

F5-Notstart und `BASEDEV=` wie main (Entscheidung des Nutzers, 24./
25.11.2026; Entwurf `docs/NOTSTART.md` auf main, Abschnitt „5.x“): ohne
INT-13h-Rückfall – fehlt das Startlaufwerk, bleibt es bei „Startpartition
nicht gefunden“. start.asm merkt F5 (3Fh) in `boot_f5`; kernel.c
`config_sys` liest in zwei Durchgängen (erst `BASEDEV=` wie DEVICE=, dann
der Rest – im Notstart nicht), keine Auslagerungsdatei/LOOP=, NOTSTART=1
in der Systemumgebung, „Notstart“ in der Statuszeile; preload.c lädt
BASEDEV= vor (im Notstart nur das). CMD /P meldet den Notstart und
vorgemerkte Prüfungen und lässt AUTOEXEC.CMD aus; RBOX liest DOSBOX.INI
nicht, RBSHELL die AUTOEXEC.BAT nicht (INT E0h 13h AH Bit 1). SETUP
behandelt BASEDEV= wie DEVICE=; die mitgelieferte CONFIG.SYS lädt AHA154X,
IDE und NCR5380 über BASEDEV=. Platz: der CONFIG.SYS-Start (F5/F8-Fenster
`cfg_wait`, `cfg_ask`, `cfg_skip`, `cfg_step`) liegt jetzt in k2misc.c
(KTEXT2, Thunks kf_vio_kputs/kf_env_set) – erstes Codesegment 65.129
Byte (391 frei). Geprüft: QEMU isapc (Notstart, F8 mit BASEDEV= zuerst,
Box mit und ohne AUTOEXEC.BAT, normaler Start) und 86Box SCAT
(Start von der Adaptec-Platte über BASEDEV=AHA154X.SYS, Notstart, Box
mit und ohne Notstart).

IPv6 wie 6.2/main (20.11.2026, vom Nutzer am echten LAN gemeldet):
net/ip6.h, tcpip.c, sock.h von main – je Karte globale und ULA-Adresse
(fd00::), ULA-Ziele bekommen die ULA als Absender, sonst die globale;
vorher nahm TCPIP.SYS nur das zuletzt angekündigte Präfix. Geprüft auf
main in QEMU (gleicher Quelltext, auch dort mit -2 übersetzt).

5.5 (Wunsch des Nutzers, 19.11.2026: „Falls da noch was aus 6.2 fehlen
sollte, noch backporten. Branch erstellen.“ – er testet; Fehler werden
auf `5.5` und `5.x` behoben, danach Release `v5.5`): 5.4 plus das Netz
aus 6.2. Kernel: `kernel/net.c` (KTEXT2 statt KTEXT4; Task und Programm-
name über `kf_net_who`, weil `task[]` hier static ist), `OF_SOCK`,
`kf_sock_new/id`, DevHlp 23–31 (DH_NETREG … DH_KLOG), FAPI 5Bh, net_poll
im Scheduler-Durchlauf (kein preempt – kooperativ), DETACH ohne Konsole
(`task.nocon`, `EXEC_DETACH`), DH_CLAIM -> 0 und PCIREAD/PCIWRITE -> 1
ausdrücklich (vorher fiel CLAIM auf FFFFh = „belegt“: NE2000 fand keine
Karte). Vorladen bis vor die EBDA (preload.c wie 6.x, sonst passte
TCPIP.SYS nicht mehr). Treiber/Stapel/Werkzeuge wörtlich von main:
NE2000.SYS, TCPIP.SYS (beide schon 286), PING, IPCONFIG, NSLOOKUP, NC,
NETSTAT, FIREWALL, WGET, FTP, TELNET, SNTP – nur auf der Platte (Diskette
24 KB frei), FIREWALL.INI in \DOS\SYSTEM. XCOPY /I. FAPI_VERSION 0532h
(VER „5.50“). CI: Zweig `5.5` -> Testfassung `test-5.5`. Kernel danach
Code 64.582 + 47.729, Daten 47.696 Byte. Geprüft: QEMU isapc 4 MB mit
ne2k_isa (DHCP, SLAAC, PING, WGET 1 MB und chunked, NC-Upload 1 MB – MD5
gleich, XCOPY /I, DETACH NC nimmt keine Tasten, fsck sauber) und 86Box
SCAT (286/25 MHz, 4 MB, NE2000 300h/IRQ 10, SLiRP; Start von Diskette,
DEVLOAD NE2000/TCPIP von C: – „16 Bit“, DHCP, link-lokale IPv6-Adresse,
PING, WGET 1 MB mit 54 KB/s, NC-Upload 1 MB, MD5 beider gleich, DETACH NC
lauscht, VER danach normal, NETSTAT zeigt ihn, SHUTDOWN, fsck sauber).

5.3.1 (Entscheidung des Nutzers, 15.11.2026): Fehlerbehebungen aus 6.0 –
`load_driver` gab einen Treiber ohne Gerät nicht frei (`n` = Seiten-
zahl wurde für die Namenslänge benutzt, `mem_free(u, n)` lief danach
mit dem falschen Wert), DosEject setzt vorher das Sauber-Bit
(`ifs_clean`, aus ifs_shutdown herausgelöst), die Laufwerksliste nennt
eine leere Wechselplatte „Wechselplatte, kein Medium“. Titel/VER „5.3.1“
(Titelzeile: Trenner zwei Spalten weiter), FAPI_VERSION bleibt 051Eh
(Schnittstelle unverändert), Bootsektoren melden weiter „5.3“ (kein
Platz). Zweig `5.3.1` -> Release `v5.3.1` (neueste). In QEMU (isapc,
2 MB) geprüft: Start, VER, XCOPY, MEM, SHUTDOWN, fsck sauber.

5.3 (Entscheidung des Nutzers, 15.11.2026: „Tools sind ja hinzu-
gekommen“): 5.2 plus aus 6.0 die Packprogramme GZIP/GUNZIP, TAR, ZIP/
UNZIP, UNARJ/UNZOO/UNLHA, LHA/ARJ/ZOO, 7ZDEC/7ZA (Quellen wörtlich von
main: flate.c, arcutil.c, lzh.c, lzhenc.c, lzpack.c, unarc.c, lzma.c,
lzmaenc.c, bcj.c), CAT, `\DOS\LINUX.MAC` (Beispiel in AUTOEXEC.CMD), der
Lesemerker in fat_readdir (DIR großer Verzeichnisse, 962fe91) und die
Musterteilung am letzten Punkt (util.c, CMD, GREP). Packer nur auf
atdos-hd.img (`HDDOS`), gebunden + LFN wie auf main. Grenze: 16 LDT-
Einträge je Task (14 frei) – 7ZDEC entpackt große Wörterbücher über die
Zwischendatei, 7ZA bleibt bei 128 KB Wörterbuch (lme_open halbiert, bis
es passt). Titel/VER „5.3“, FAPI_VERSION 051Eh. In QEMU geprüft: 7ZA
-mx=9 (7-Zip „Everything is Ok“), 7ZDEC x eines 7-Zip-Archivs mit 4-MB-
Wörterbuch über die Zwischendatei (Inhalte gleich), gzip -k (zcat
gleich), TAR czf (GNU tar liest es), ZIP + UNZIP -t (Info-ZIP fehler-
frei), LHA/ARJ/ZOO a + UN* t (lhasa und arj t sauber), CAT -n gleich GNU
cat, DIR \DOS vollständig, fsck sauber.

5.2 (Entscheidung des Nutzers, 13.11.2026, nach Phase 6 auf main): aus
6.0 zurück kommen Kleinkram (CMD-Umleitung mit "...", MSD, OPL3-
Erkennung, ISO 9660:1999/Rock Ridge, CONVERT /LFN für FAT12/16), Länder/
Codepages/Tastatur (COUNTRY=, CODEPAGE=/CHCP, KEYB in Unicode, Unicode-
Dateinamen) und Platten/Ton (Wechselplatten an AHA154X/NCR5380, EJECT,
IDE LBA48, AWE32-Wavetable). Kein FAT32, kein VESA. Titel/VER „5.2“,
FAPI_VERSION 0514h. FAPI-Nummern bleiben über beide Linien eindeutig:
55h = DosRBox (nur 5.x), DosEject ist auf beiden 57h.
Kleinkram erledigt (in QEMU geprüft): CMD-Umleitung nach `"Name mit
Leerzeichen"` (take_name), MSD und DOS-Stub (fapidos.c) wörtlich von
main – MSD erkennt fehlendes DosBusInfo/total_kb32 selbst und nimmt die
Version jetzt aus DosGetVersion („AT-DOS 5.20“); dafür in fapi_abi.h
FAPI_BUSINFO + BUS_*/fapi_pcidev/fapi_res/fapi_pnpdev (5.x antwortet
FAPI_ERROR), fapi_meminfo mit total/free_kb32 und box_kb (5.x lässt sie
0), DosMemInfo übergibt sizeof, KEY_EXT in fapi.h. SB16.SYS opl_detect
wie main (OPL2-Spiegel, NEW vor dem Bank-1-Test), fm_load schreibt
D0h–D8h mit dem Wert von C0h–C8h. CONVERT.EXE (nur /LFN; /FS:FAT32 ->
„erst ab AT-DOS 6.0“, Prüfung über DosGetVersion, dieselbe Quelle wie
main), task_ufat.c/ufat_e2v.c/ufat_lfn.c/ufat_undel.c von main (/LFN,
W-Sätze, UNDELETE-Anzeige der Dateiangaben). Geprüft: zweite FAT16-
Platte, lange Namen per CMD angelegt, CONVERT D: /LFN:VFAT (mtools zeigt
die VFAT-Namen, fsck sauber), /LFN:EA zurück (DIR gleich), CHKDSK, MSD.
fat.c im zweiten Codesegment wie auf main (03d3b31 übernommen: `__far`
in ifs.h, Thunks kf_blk_*/kf_kseg_alloc), dazu `kf_rtc_stamp` (auf 5.x
liegt rtc_stamp noch in kernel.c). Danach Code 51.019 + 30.584 Byte –
Platz für Unicode/Codepages im ersten Segment. Mit dmpobj geprüft:
fat.o ruft nichts Nahes außerhalb, kernel.o nur ferne ifs_*/vol_*.
In QEMU: XCOPY C:\DOS nach „D:\Kopie von DOS“ (Inhalte gleich, fsck
sauber), CHKDSK, RBOX sieht D:.
Unicode Stufe 1 aus main (fb8845f übernommen; in QEMU geprüft: Diskette
mit 日本語.txt, Ελλάδα 2026.txt, α░β Test.txt, Кириллица\Привет мир.txt
per mtools -> XCOPY A:\ D:\UNI\ /S auf ein EA-Laufwerk -> CONVERT D:
/LFN:VFAT -> mtools zeigt alle Originale, fsck sauber). Anders als auf
main: kein Sprungindex, darum liegt das Namensgedächtnis direkt hinter
dem EA-Namenspuffer (`UNI_OFF` = EA_CSIZE, ein Kernelsegment über
fat_ksel, auch für ea_load), kein Kontext je Task; `current` in
kernel.c nicht mehr static. drv.h: DH_UNINOTE 20 und DH_KSEG 19 mit
denselben Nummern wie main (14–18 gibt es auf 5.x nicht).
COUNTRY= und Codepages aus main (4103300, 36f6b24; in QEMU geprüft mit
`COUNTRY=001` + `CODEPAGE=850,437`: DIR/DATE im US-Format, CHCP zeigt
850 und 850 437, TYPE von 9Dh/D5h unter 850 Ø/ı, unter 437 ¥/╒, CHCP
852 abgelehnt; RBOX: FreeDOS-DATE „mm-dd-[cc]yy“, danach in AT-DOS
wieder Zeichensatz 850). Kein BOX_READ auf 5.x: RBOX.EXE trägt Land
und Codepage beim Laden des Abbilds selbst in die Box-CONFIG.SYS ein
(`ctry_patch` + `box_cp` wie main, Land aus %COUNTRY%, Codepage über
DosGetCp). cp_fontlin aus base_lo/base_hi der GDT (5.x hat kein
desc_base). ISO9660.IFS ganz von main (ISO 9660:1999, Rock Ridge,
Codepage über DH_CPTAB 21).
KEYB in Unicode aus main (5759162; in QEMU mit `CODEPAGE=850,865,852`
geprüft wie dort: GR eingebaut, DK unter 850 mit Feststelltaste, unter
437 „5 Zeichen fehlen“, PL unter 852 mit Ó/ł). KbdGetLayout mit CX ≥ 278
bleibt (RBOX): liefert Kopf + 3 × 90 abgeleitete Bytes aus kbd_sel, Byte
3 auf 1 gesetzt. In der Box kommen die Bytes der Codepage an (DK unter
850: æ ø å Æ), angezeigt mit dem ROM-Zeichensatz 437 – das Video-BIOS
lädt ihn beim Moduswechsel der Box; dafür bräuchte die Box DISPLAY.SYS.
KEY_EXT, Stub, MSD, TASKMAN usw. wie main.
Vorladen beim Plattenstart nach 80000h (60 KB, 16 Dateien) wie main
(104dd70): mit dem größeren ISO9660.IFS passten die Treiber der
Standard-CONFIG.SYS nicht mehr in 0600h–7BFFh („ISO9660.IFS: nicht
gefunden“). Der Bereich geht erst nach CONFIG.SYS an die Speicher-
verwaltung (auch im Fall kmoved, `pc`). In QEMU geprüft: Rock-Ridge-CD
(genisoimage -R) zeigt „Ein ziemlich langer Dateiname über Größe.txt“,
MEM danach gleich bis auf das geladene Modul.
Platten und Ton aus main (in QEMU geprüft: PLAY KLANG.WAV über SB16 im
Mitschnitt, EJECT der CD am IDE – danach „keine CD eingelegt“; 160-GB-
Platte mit FAT16-Partition ab Sektor 300.000.000: TYPE, COPY dorthin,
Kopie gleich, fsck sauber). Treiber ide.c/aha154x.c/ncr5380.c/sb16.c/
awe.h, drvlib.h und drv.h wörtlich von main (dcrt0 bleibt `cpu 286`);
ide.c: `outl` nur mit `_M_IX86 >= 300` als 32-Bit-OUT, sonst zwei Wort-
OUT (ohne PCI gibt es auf 5.x keinen Busmaster, wird nie gerufen).
Kernel: Wechselplatten aus d0e8795 (rem_media/blk_chg/rem_locate/
vol_check, mit dem einen `req` statt Treibersperren), bsize-Bits 12–14
(Sperrgruppe) ausmaskiert, FAPI 57h DosEject + blk_eject, AUD_AWE ->
AR_AWE, DH_KSEG (19). DH_PCI*/DH_CLAIM gibt es nicht – Standardantwort
FFFFh (pci_find: keins; claim wird nicht ausgewertet). EJECT.EXE und
AWELOAD.EXE von main. AWE und Wechselplatten an AHA/NCR5380 nur in
86Box prüfbar (QEMU hat beides nicht).
DOSKEY-Makros (Wunsch des Nutzers, auch 5.2; in QEMU geprüft): in
CMD (apps/task_cmd.c, `mac_*`) – `DOSKEY name=text`, `name=`,
`/MACROS`, `/MACROFILE=` (Zeilen name=text, `;` Kommentar), im Text
`$1`–`$9`, `$*`, `$T` (-> `&`), `$G`, `$G$G`, `$L`, `$B`, `$$`.
Speicher 4 KB per DosAllocSeg erst beim ersten Makro. Ersetzt wird nur
die getippte Zeile in der Hauptschleife (nicht in Stapeldateien, nicht
bei CMD /C), führendes Leerzeichen umgeht es. Je Sitzung (wie NT);
run_program gibt sie an eine gestartete CMD-Sitzung (nicht /C) weiter:
`%TEMP%\DKxxxx.MAC` + Variable DOSKEYF, die neue Sitzung lädt und
löscht die Datei (`mac_pass`/`mac_inherit`). Geprüft: anlegen, $1/$2/$*,
$T, $G, Liste, Löschen, Leerzeichen, Stapeldatei, MACROFILE, START CMD
erbt, Datei danach weg.
Kernelsegmente (vom Nutzer gemeldet: nach AWELOAD spielte IMF nicht –
„keine FM-Synthese“): mit 12 GDT-Plätzen scheiterte schon AWELOAD am
zweiten Zonen-Segment, danach fehlte der Platz für das FM-Segment
`fm_sel`. Wie main 6.0: `NKSEG` 16, KCODE2 1E8h (kern.h, build.sh;
kernel.c prüft beim Übersetzen KCODE2 == KCODE2_IDX · 8). FmOpen meldet
dann FAPI_ERR_FULL. In 86Box (486, AWE32 ohne PnP) geprüft: AWELOAD
mit SYNTHGS, danach IMF und MID.
Vom Nutzer auf dem SCAT-286 in 86Box bestätigt (Abbild mit NKSEG 16 –
also keine 386-Befehle aus dem 6.0-Code durchgerutscht): von CD nach C:
(IDE) und D: (SCSI) kopiert, CHKDSK /F auf beiden ohne Fehler; AWELOAD,
danach IMF und MID mit Ton; COPY in RBOX, CHKDSK danach sauber.
Ebenso bestätigt: KEYB PL und KEYB DK (Zeichen werden angezeigt),
EJECT wirft die CD aus.
AWELOAD sucht Klangbänke in X:\DOS\SYSTEM\SFBANK (Wunsch des Nutzers,
build.sh legt es an), Rückfall \DOS\SYSTEM\SYNTHGM.SBK – wie main.
Gebunden auch XCOPY, MOVE, DELTREE, CHOICE, REPLACE, LABEL, MSD (vom
Nutzer vermisst: XCOPY ging in RBOX nicht); Stub übergeht das Phantom-
laufwerk B: (440Eh). In QEMU in RBOX geprüft.
Vom Nutzer bestätigt: SBK-Dateien in RBOX per XCOPY von CD nach
\DOS\SYSTEM\SFBANK kopiert, AWELOAD lädt sie von dort.
Mitgelieferte CONFIG.SYS (Wunsch des Nutzers): alle Schlüsselwörter und
Treiberschalter mit REM-Erklärung, Ungenutztes als REM-Beispiel, dazu
die RBOX-Einstellungen (PROTECTONLY, RBXMS, RBSLICE, RBRESET); AHA154X
mit DEVICE. Grenze 4 KB (heute 3,4 KB). Neue Schlüsselwörter dort mit
eintragen.

Entscheidung des Nutzers (11.11.2026): Die 5.x-Linie ist mit 5.1 vorerst
abgeschlossen. Was später aus 6.0 zurückportiert wird, wird AT-DOS 5.2
(Zweig `5.x`, dann Titel/VER „5.2“ und Release `v5.2`).
VESA für FAPI-Programme in 5.x: verworfen (Entscheidung des Nutzers).
Moduswechsel ginge über den Reset-Ausflug wie RBOX, aber jeder
Fensterwechsel bräuchte einen Chip-Treiber (ET4000 3CDh usw.) oder
einen Reset je Bank. SVGA-Programme laufen in der 5.1-Box direkt auf
der Karte (SVGA-Zustand nach Alt+Esc nicht gesichert).

Meilensteine (Zählung des Nutzers): 7 = Werkzeuge wie MS-DOS 5/6 und
Treiber; 8 = lange Namen komplett (Stufen 1–4, EDIT), Platten-Cache im
Kernel, ANSI, JOIN, CD auf andere Laufwerke, Stapelsprache komplett
(MS-DOS 6.22 + OS/2 CMD), Dateimanager FM, DISKCOMP/COMP/REPLACE/EXPAND;
9 = 5.0 fertig: Textwerkzeuge nach GNU (CUT, HEAD, TAIL, WC, UNIQ, TR),
287 je Task, CD ohne Medium „nicht bereit“, FAPI-Programme unter MS-DOS
(gebundener Stub), gemeinsame Codesegmente (FX-Version 2), Joliet, Ton
(SB16.SYS: digital SB 1.0–SB16/AWE, FM OPL2/OPL3, MPU-401, Mixer; PLAY,
MIXER), Lizenz GPL-2.0-or-later. Getaggt als `v5.0`, Zweig `5.x` für
Fehlerbehebungen; `main` wird 6.0.
Plan (Entscheidung des Nutzers): 6.0 auf `main`;
asynchrone Plattenzugriffe in 6.0 bauen (Sperren je Gerät statt `klock`,
ohne 386-Abhängigkeit) und danach nach 5.x zurückübertragen. 5.1
(Kompatibilitätsbox) zurückgestellt – die echten DOS-Boxen in 6.0 gehen vor.
Aus 6.0 übernommen (Build 240.n, in QEMU mit 16 und 4 MB geprüft): REN
mit Platzhaltern (`ren_pat`), FC mit Platzhaltern (`apps/namepat.h`, auch
COMP), SHUTDOWN `/NOW`/`/T:n`, MSD-BIOS-Name ab „(C)“/„Copyright“,
QCURDIR nicht mehr ohne Kernelsperre (liest für Programme ohne LFN-Merker
die Platte, während ein anderer im Treiber schläft), dynamischer Cache
`CACHE=kb,s,max` wie in 6.0 (`bc_minch`, `bc_rsv`, `cache_max`; RAM =
mem_conv_kb + mem_ext_kb; DosCacheInfo mit CX = Größe liefert min/max).
Geprüft: 16 MB -> Cache 1.024 -> 7.920 KB; 4 MB: 1.776 KB, drei TASKB
(1.920 KB) gleichzeitig ohne Fehlschlag, danach wieder 1.776 KB; XCOPY,
CHKDSK, fsck sauber. Unbekannte FAPI-Nummern (51h–53h aus 6.0) liefern
FAPI_ERROR.
Dazu TASKMAN (FAPI 54h DosProc, `proc_prot`, kind immer 0, Größe aus
256-Byte-Einheiten >> 2) und Strg+Umschalt+Esc (`kbd_tm_req`,
`taskman_key` im Scheduler bei freier Sperre); in QEMU geprüft (/L, /K
tail mit DETACH TAIL -f, Taste öffnet ihn in neuer Sitzung). Erstes
Codesegment danach 62.534 Byte. Testfalle: ein DETACH-MORE liest von der
Tastatur und nimmt CMD die Eingaben weg.

Abgestimmt: (1) Werkzeuge STRINGS, MD5SUM/SHA1SUM, HEXDUMP/XXD (erledigt,
nur Platte – `HDDOS`, gebunden + LFN; in QEMU isapc 2 MB geprüft,
Prüfsummen gleich md5sum/sha1sum des Rechners), (2) DMESG (erledigt:
kernel.c `klog` wie 6.1, Ring im Segment `subst_sel`, FAPI 5Ah, auch auf
Diskette 1; vio.c liegt hier im ersten Segment – kein Thunk; in QEMU
isapc 2 MB geprüft: -n, Pipe, -C), DEVLOAD (erledigt: FAPI 58h
LOAD/INFO/UNLOAD wie 6.1 ohne Treibersperren/xg, `kseg_own` – Kernel-
segmente aus DH_KSEG/DH_DMABUF werden über ihren Deskriptor frei –,
DRV_DEINIT in SB16.SYS und MOUSE.SYS; IDE/AHA154X/NCR5380 bleiben
geladen. Dabei behoben: load_driver hatte auf 5.x noch `n = 0` – ein
Treiber ohne Gerät behielt seinen Speicher (der 5.3.1-Rückport war
unvollständig). In QEMU isapc 2 MB mit SB16 und serieller Maus geprüft:
Entladen/Laden je dreimal, „Verfügbar“ danach gleich (MEM „Frei“
schwankt, weil der Cache Freies alle 5 s zurückholt), Maus und CD
danach, IDE abgelehnt (Startlaufwerk)),
(3) Auslagern von Segmenten (docs/SWAP-5X.md): Stufe 1 erledigt –
Code verwerfen wie 6.1 codeswap.c, hier direkt in kernel.c (erstes
Segment hatte Platz): `code_note` beim Laden (Laufwerk, Pfad, Wortsumme
in `cs_sel`), `mem_get` = mem_alloc, sonst `code_drop` (Uhr über das
A-Bit von LDT-Eintrag 0, nicht current, nicht `code_pin` – den Code,
den load_image gerade teilt –, nicht von Wechselmedien), P = 0 und
`task.code_gone`; start.asm `exc11` -> `code_np` (Fehlercode 0004h,
mit Kernelsperre nachladen oder vom Teilhaber übernehmen, sonst Ende
des Programms); neue Tasks bekommen das A-Bit (zweite Chance).
`MEMMAN=NOSWAP` schaltet es ab. In QEMU isapc 2 MB geprüft (EDIT und FM
in eigenen Sitzungen, dreimal TASKB gleichzeitig: Code von CMD, EDIT und
FM verworfen und beim Zurückkehren nachgeladen, über Port E9h gezählt;
EDIT, FM, CMD danach normal). Stufe 2 erledigt – Segmente verschieben
(MEMMAN=MOVE wie 6.1 `seg_compact`, in Einheiten zu 256 Byte): mem_get
ruft vor code_drop `seg_compact(n)` – Bitmap „Einheit gehört einem
verschiebbaren Segment“ in einer geliehenen Einheit über SCRATCH2 (mem.c
`mem_used`/`mem_take`/`mem_top`), erstes Fenster aus n Einheiten, freie
festhalten, Segmente kleiner als n umziehen (nur Basis im Deskriptor,
img_unit bei Eintrag 1), Erfolg nur bei ganz freiem Fenster.
Verschiebbar: Eintrag 1 und DosAllocSeg-Segmente von FX-Programmen,
keine Aliase, nicht der Inhaber der Kernelsperre; der laufende Task nur
aus seg_alloc (`seg_cur`). FRAGTEST kam dafür mit (`/T:s` wartet s
Sekunden statt auf eine Taste – für DETACH). In QEMU isapc 2 MB geprüft:
zwei `DETACH FRAGTEST /S:32 /T:25 > Fn.TXT` halten 32-KB-Löcher,
`FRAGTEST /B` bekommt 8 × 64 KB (4 Umzüge, über Port E9h gezählt), beide
Halter finden danach ihre Muster unverändert. Stufe 3 erledigt –
Datensegmente in eine Auslagerungsdatei, nur mit `SWAPPATH=[X:]\Verz
[KB]` (1024–8192, Vorgabe 2 × frei; ohne Angabe keine Datei – anders als
6.x, wie in SWAP-5X.md geplant): fat.c `ifs_bmap` (aus 6.1, 16-Bit-
Cluster), kernel.c `swap_boot` (nach der Dateitabelle: Datei über einen
Eintrag mit owner -1 offen, IFS_F_WRITE – DEL/REN „wird benutzt“;
setsize, versteckt+System, blk_flush, Bereiche in `sw_sel`, Puffer
`kseg_dma(4096)`), `sw_slot` liest/schreibt 4-KB-Plätze sektorweise
direkt über den Treiber (am Cache vorbei), `seg_out` (Uhr über Tasks und
LDT-Einträge, A-Bit als zweite Chance, nicht current/klock/rb_task) –
P = 0, base_lo = erster Platz, base_hi = SW_MARK (A5h), Einheiten frei;
`seg_np` aus code_np für jeden LDT-Selektor (start.asm exc11 und neu
exc12 für #SS) holt es unter klock zurück; seg_free/task_end geben
Plätze über `seg_drop_sw` frei. mem_get: mem_alloc, seg_compact,
code_drop, seg_out. In QEMU isapc 2 MB mit `SWAPPATH=C:\SWAP 2048`
geprüft: drei `DETACH FRAGTEST /S:32 /T:40` + `FRAGTEST /B` – 18
Segmente hinaus und zurück (Port E9h), das große Programm bekam 14 ×
64 KB, alle Muster gleich; DEL der Datei abgelehnt, CHKDSK, SHUTDOWN,
fsck sauber. Nicht geprüft: echter 286 (SCAT in 86Box).
Platte am Stück (14.12.2026, wie main 8530906): IDE.SYS und AHA154X.SYS
melden `DRV_CNT_WMULTI` und schreiben `count` Sektoren je Auftrag (IDE
PIO je Sektor auf DRQ); `sw_slot` liest/schreibt einen 4-KB-Platz in
Aufträgen bis `drv_runmax` (Treiber ohne das Bit: 1 Sektor), `dev_read`
liest über `kf_dev_read` auch in fremde Puffer, `hd_ra` (blkmnt.c,
KTEXT3) liest mehr als 4 Sektoren über einen 8-KB-Puffer in den Cache,
`fat_read` liest über aufeinanderfolgende Cluster bis 16 Sektoren
voraus. Geprüft QEMU (XCOPY 3,7 MB, COMP, CHKDSK, fsck) und 86Box
mr286 (IDE) und n386 (AHA-154xC), je 4 MB mit `SWAPPATH=C:\SWAP 2048`:
drei DETACH FRAGTEST + FRAGTEST /B, XCOPY \DOS, COMP 133 gleich,
CHKDSK und fsck sauber; n386 alle Muster gleich, mr286 je ein
Musterfehler in zwei Haltern – genauso ohne diese Änderung (Stand
3fd92fb, ebenso in QEMU isapc 2 MB; 4fb5620 war sauber): älterer
Fehler der Auslagerung, behoben (nächster Absatz).
Auslagerung bei Speichernot (14.12.2026, Suche per git bisect: sichtbar
seit aa5437b, LDT mit 64/512 statt 16 Einträgen – seitdem hält ein
Programm genug Segmente, um RAM und Datei zu füllen). FRAGTEST meldet
Fehler jetzt mit Selektor, Wort und gefundenem Muster; das zeigte: stets
die ersten 4 KB eines Segments als Nullen. Vier Fehler: (1) `seg_out`
setzte P = 0 erst nach dem letzten Platz – während der Treiber auf die
Platte wartet, lief der Besitzer weiter und füllte sein frisches Segment,
der erste Platz war veraltet. Jetzt P = 0 vor dem ersten Platz (bei
Schreibfehler zurück), `seg_np` prüft erst nach `klock_enter`. (2) Ein
Task, der noch nie lief, hat im TSS SS = Segment 1; fehlte es, war der
Taskwechsel #TS (QEMU, nicht abfangbar) – Panik „#TS Ungültiges TSS“;
dieses Segment wird nicht mehr ausgelagert. (3) `mem_get` (seg_compact/
seg_out) legte SCRATCH/SCRATCH2 um, `load_image` las danach die EXE aus
fremdem Speicher (FRAGTEST /B mit Müll im eigenen DS, vermutlich auch
„Programmcode nicht nachladbar“) – jetzt `win_save`/`win_restore` in
`mem_get` wie main swap.c. (4) Erschöpfung: die letzten 128 KB der Datei
(`SW_RES`, am Stück – ein Segment braucht seine Plätze zusammenhängend)
nehmen nur `seg_np` und `code_load` (`sw_inres`); `seg_np` darf dabei
eigene Segmente verschieben und (außer Segment 1) auslagern – vorher
brach ein Programm mit „Ausgelagertes Segment: kein Speicher“ bzw. CMD
mit „Programmcode nicht nachladbar“ ab, sobald RAM und Datei voll waren.
Geprüft QEMU isapc 2 MB (`SWAPPATH=C:\SWAP 2048`, drei DETACH FRAGTEST
/S:32 mit je bis 62 Segmenten + FRAGTEST /B, Datei bis 1.984 KB belegt):
15 Läufe in Folge ohne Fehler, vorher in etwa jedem zweiten
Musterfehler, Panik oder Abbruch; 86Box mr286 (IDE) und n386
(AHA-154xC), je 4 MB, mit `w64.aut` (drei FRAGTEST + /B, XCOPY,
COPY/COMP 2× 1 MB, CHKDSK): alle Muster gleich, COMP gleich, CHKDSK
und `fsck.fat -n` sauber, Auslagerungsdatei 928 KB belegt.
Firewall wie iptables (15.12.2026, aus main e57bc0c, Merkliste (39)):
`DENY`, erste passende Regel je Richtung, ausgehend `ALLOW|DENY OUT …
[TO Netz]`, `POLICY OUT`, `SAVE`; net/fw.h, tcpip.c, FIREWALL/NC/PING
unverändert übernommen, TCPIP.SYS mit `-2`. Geprüft QEMU isapc 4 MB
(NE2000 ISA, SLiRP): POLICY OUT DENY sperrt PING, ALLOW OUT PING.EXE
lässt durch, SAVE und /LOAD ergeben dieselben Regeln. Reine Logik im
Stapel, ohne 86Box.
TCPIP.SYS-Netzreste (15.12.2026, aus main 47b720f, Merkliste (45)):
Pfad-MTU (`tcp_pmtu`/`mss_cap`), Zusammensetzen von Bruchstücken v4/v6
(`ra_add`, bis 8 KB), MLDv2/v1, DHCPv6 zustandslos (DNS, Suchdomäne);
net/ unverändert übernommen, TCPIP.SYS mit `-2` ohne 32-Bit-Hilfsroutinen
(34.093 -> 37.941 Byte, nur Platte). `tools/netfuzz.py` mitgenommen; der
TLS-Teil (`tls_why`) entfällt, 5.x hat kein TLS. Geprüft QEMU isapc 8 MB,
NE2000 ISA (5.x hat kein PCI), Socketnetz mit netfuzz 15 Runden (6.226
Rahmen): Gast bleibt erreichbar (PING v4/v6, TCP); dreimal kam das Echo
erst beim zweiten Versuch – mit dem alten TCPIP.SYS genauso (3 von 15),
also kein Folgefehler. Kein Treiber berührt, daher ohne 86Box.
Codepage je Sitzung (15.12.2026, aus main 670c3e0, Merkliste (47)):
`cp_ses[NTASK]`, `cp_defi`/`cp_hwi`/`cp_ktab`, `cp_hw()` und
`cp_set(s, cp)` in kernel.c, CHCP gilt für die Sitzung des Aufrufers,
EXECPGM (START) erbt; vio.c stellt in `vio_focus` Zeichensatz und Tasten
um; fat.c rechnet Namen mit `cp_tab()` der Sitzung des laufenden Tasks
um (auch DH_CPTAB), Tasten über `cp_ktab`. Geprüft QEMU isapc 4 MB
(`CODEPAGE=850,437,737`: START erbt 737, CHCP 437 nur in Sitzung 2,
Α (80h) heißt in 737 Α, in 437 `_A.TXT`; Alt+Esc wechselt den
Zeichensatz) und 86Box mr286 (ET4000/W32i) und n386 (GD5434): Wechsel
437 ↔ 737 mit Alt+Esc hin und zurück.
Setup mit Hardware-Erkennung (15.12.2026, aus main c9fbcfc, 3f7f0e6,
f83f8c0, Merkliste (69)): `tools/treiber.def` mit den Treibern von 5.x
(AHA154X, IDE, NCR5380, MOUSE, SB16, NE2000, TCPIP, ISO9660, HPFS; ohne
PCI-Kennungen, der 286-Kernel kennt keinen PCI-Bus), `tools/mkhw.py`
unverändert aus main – build.sh erzeugt daraus CONFIG.SYS mit Marken,
`\DOS\CONFIG.TXT` und `\DOS\SYSTEM\HW.LST`; die CONFIG.SYS des
Repositorys hat nur noch die Marken. SETUP aus main (Titel „AT-DOS 5“,
kein FAT32): ISA probeweise mit Protokoll SETUPHW.LOG, nur gefundene
Treiber, `SETUP /HW`, Aktualisieren in der vorhandenen CONFIG.SYS
(eigene Zeilen und Schalter bleiben; alte Dateien ohne Marken werden
umgestellt, den alten Netzkommentar erkennt SETUP wörtlich). SYS nimmt
CONFIG.TXT mit. SETUP wuchs um 5,7 KB – PLAY, MIXER, AWELOAD liegen
dafür auf Diskette 2. Geprüft QEMU isapc 4 MB: Neuinstallation auf leere
FAT16-Platte mit NE2000 ISA (IDE, MOUSE, NE2000, TCPIP erkannt, DHCP
nach dem Start), `SETUP /HW` ohne Karte (NE2000 fällt weg, CONFIG.BAK),
Aktualisieren einer alten CONFIG.SYS mit `/P:300 /I:10`, `/HOST:EIGEN`
und eigenen Zeilen (alles erhalten, HOSTNAME EIGEN), `fsck.fat` sauber;
86Box mr286 (nur IDE.SYS, ISA-Suche ohne Hänger), n386 (AHA154X) und
n386hw (AHA154X, NE2000 an 300h, TCPIP) mit `SETUP /HW` und Neustart.
Registrierung und Gruppenrichtlinien (15.12.2026, aus main 0fbb6d6,
5fc3d63, 4496b5a, 9a16e8f, 919d16c, 13721b9, 055ab21, 545cf0d, 1da7c8b,
79c10ab; Merkliste (36), (37), (40)–(44)): REGSRV.EXE (startet bei
Bedarf aus regcli, Dateien in `\DOS\SYSTEM\CONFIG`, spiegelt HOSTNAME,
FIREWALL.INI als REG_MULTI_SZ und NETUSE.LST nach HKCU\Network), REG.EXE,
GPUPDATE.EXE (Rechner- und Benutzerteil, Registry.pol, Laufwerke,
Printers.xml, Rechnerticket NAME$), polcli.c für CMD (DisableCMD),
REG (DisableRegistryTools), TASKMAN (DisableTaskMgr), SNTP (W32Time);
FIREWALL liest die Firewall-Richtlinie (`FWR_GPO`). REG/GPUPDATE/REGSRV
auf Diskette 2, CMD.EXE +724 Byte (Diskette 1: 2.560 Byte frei). Reine
Programmlogik, geprüft in QEMU isapc 4 MB mit NE2000 ISA: REG ADD/QUERY,
HOSTNAME-Spiegel, DisableRegistryTools und DisableCMD wirken; gegen einen
Samba-AD-Testserver GPUPDATE /V mit Rechnerticket (Firewall-Regeln „G“,
POLICY OUT DENY), nach KINIT Benutzerteil (DisableCMD/DisableTaskMgr,
Drucker LPT3), NET USE erscheint unter HKCU\Network; `fsck.fat` sauber.
Der TASKMGR-Teil von (42) und regcli in der GUI kommen mit dem
GUI-Rückport.
CONFIG.SYS bis 16 KB (15.12.2026, aus main e91a3ec, Merkliste (68)):
der Puffer liegt nicht mehr als `startup[8192]` in DGROUP, sondern in
einem Kernelsegment (`cfg_sel`, `kseg_alloc`), das nach der letzten
Zeile wieder frei wird – DGROUP des Kernels 8 KB kleiner (EB3Ah ->
CB3Eh); Meldung „größer als 16 KB“. SETUP liest bis 16 KB und schreibt
nie abgeschnitten zurück (CONVERT hatte 16 KB schon, CONTROL fehlt auf
5.x). Geprüft QEMU isapc 4 MB: CONFIG.SYS mit 13 KB – Treiber geladen,
SET aus der letzten Zeile gesetzt; 23 KB – Meldung, ohne Treiber.
Box neben der GUI (15.12.2026, vom Nutzer gemeldeter Hänger auf dem
SCAT, Build 240.184): kam man aus der Kompatibilitätsbox zur GUI zurück,
zeichnete die GUI unsichtbar weiter – `ldt_set` (vgagfx.c, Umlegen des
Bildspeicher-Selektors zwischen A0000h und der Sicherung) setzte über
put_desc `rsv` auf 0 und löschte damit D_ALIAS; beim nächsten Wechsel
blieb der Selektor auf der Sicherung. Jetzt eigenes `ldt_set` in
vgagfx.c (KTEXT2), das D_ALIAS behält (`_TEXT` hat danach 59 Byte
frei; build.sh prüft wie main 65.520 Byte). Dazu: neben einer
laufenden GUI startete die Box nicht („Speicher unter 640 KB ist
belegt“, dann „Zu wenig erweiterter Speicher für das Abbild“). rbox.c
`rb_vacate` räumt 64–640 KB: Verzögertes Schreiben, Cache-Stücke
abgeben, freie Einheiten festhalten, dann Programmcode (auch geteilten
und den von RBOX selbst), verschiebbare Datensegmente (Regeln wie
seg_movable), gemeinsame Segmente (`shr_at`/`shr_moved` in shrseg.c)
und Sitzungspuffer (Text, Vollbild-, Grafiksicherung) nach oben
umziehen; Alias-Einträge (D_ALIAS) auf umgezogene Puffer legt es mit
um. Das FreeDOS-Abbild liegt in 4-KB-Stücken (`rb_cu`), belegt erst beim
ersten Lesen, und bei Speichermangel gibt `bc_reclaim` nach dem Cache
auch Abbild-Stücke ab (`rb_reclaim`, nie das erste; die Box liest das
Abbild nur, RBOX holt ein fehlendes Stück wie beim Start nach). Neu
FAPI_RBOX `RB_SHOW` (9): Sitzung der laufenden Box nach vorn; `RBOX /W`
wartet bei einem Fehler auf eine Taste. Geprüft: QEMU isapc 4 MB (GUI
256 Farben, Box über das Symbol, je mehrfach Box ↔ GUI ↔ CMD; FRAGTEST
/S:16 nimmt 31 von 32 Abbild-Stücken, Box läuft weiter, VER/MEM;
`RBOX /W` bei laufender Box wartet); 86Box SCAT 286 4 MB ET4000/W32i:
Hänger vorher nachgestellt, jetzt Box über das Symbol neben der GUI,
FreeDOS bootet, Alt+Esc zurück – GUI sauber und bedienbar, Symbol
schaltet zur laufenden Box, Eingaben dort gehen.
Symbol „DOS-Box“ wieder in Ordnung (22.12.2026, auch in 5.6): (1) der
GUI-Rückport vom 16.12.2026 (75da7f3) hatte den Start über `RBOX /W` bzw.
`RB_SHOW` in PROGMAN mit der Fassung von main überschrieben – „COMMAND.COM
ließ sich nicht starten“. Der Zweig steht jetzt unter `#ifndef CPU386`,
auch auf main, damit der nächste Rückport ihn behält. (2) Mit
PROTECTONLY=YES danach Kernel Panic (#GP in `far_copy`) auf dem 286:
`rv_move` rechnete die Blocklänge in 16 Bit, die Grafiksicherung der GUI
hat aber 259 (256 Farben) bzw. 603 Einheiten zu 256 Byte; jetzt in
Stücken zu 32 KB. QEMU prüft die Grenze nicht und lief weiter. Dazu nimmt
`rb_vacate` Alias-Selektoren auf umgezogene Datensegmente mit
(`rv_alias`; Win16-Aliase, nur durchgesehen, kein eigener Test). (3) Mit
der VESA-Moduswahl neben der GUI (4 MB, YES) „Speicher unter 640 KB ist
belegt“: die Sicherung von `vbe12.c` liegt in einem Kernelsegment, das
unten lag. `rb_vacate` verschiebt jetzt auch Segmente aus `kseg_alloc`
(`D_KMOVE` im Deskriptor; nicht die von Treibern, nicht die für DMA) – wer
sich eine lineare Adresse darin merkt, muss dort nachziehen
(`cp_fontlin`). (4) Zieht der Textpuffer einer Sitzung um, stimmt nun auch
sein Selektor `SCR_IDX` (blieb auf dem alten Speicher). Geprüft:
QEMU 4 MB; 86Box SCAT 286 ET4000/W32i 640×480×256: 4 MB mit PROTECTONLY
YES und NO, 16 MB mit YES – Box über das Symbol, VER/DIR, Alt+Esc und
Symbol hin und zurück, EXIT, zweiter Start neben offenen Notizen; MEM
nach dem Ende der GUI mit und ohne Box gleich (QEMU).
Nachtrag (23.12.2026, vom Nutzer gemeldet, auch in 5.6): mit Ton- und
Netztreibern und 4 MB kam „Speicher unter 640 KB ist belegt“ weiter. Unten
lag mehr, als oben frei war (Systeminfo „verfügbar 311 KB“), und
`rb_vacate` verschob nur. Jetzt schafft es Platz wie `mem_get`
(`kf_mem_shrink`: zusammenschieben, Code ruhender Programme verwerfen,
Datensegmente in die Auslagerungsdatei) und beginnt den Durchgang danach
neu (`rv_pass`); 96 KB bleiben für das Abbild frei. Reicht es auch so
nicht, meldet RBOX das als Speichermangel (`FAPI_ERR_FULL`) und nennt
SWAPPATH=. 86Box SCAT 4 MB, ET4000/W32i 256 Farben, SB16, NE2000, TCP/IP,
SWAPPATH 2048: vorher die Meldung, jetzt Box mit VER/DIR, Alt+Esc, EXIT.
Zweiter Nachtrag (23.12.2026): die Meldung kam bei 4 MB immer noch, wenn
die GUI erst nach einer Pause von Hand gestartet wurde. Im Leerlauf füllt
der Platten-Cache den Speicher oben, `mem_alloc` nimmt dann erst den freien
Speicher unter 640 KB, und rund 350 KB Code von GUI.EXE lagen unten.
Segmente mit Code zog `rv_pass` nicht um. Jetzt (1) ziehen NE-Code (GUI.EXE,
Win16), DLLs (`ne_at`/`ne_moved`) und der Startstummel mit um, (2) kommen
NE-Code und DMA-Puffer gleich nach oben, der Cache gibt dafür Platz ab
(`mem_alloc_hi`), (3) nennt DMESG, was trotzdem fest unten liegt
(`RBOX: fest …`: Einheit, Anzahl, Deskriptor). 86Box SCAT 4 MB mit
AHA-154x, CD, SB16, NE2000, TCP/IP, GUI nach 55 s von Hand gestartet, auch
mit absichtlich unten geladenem Code: Box, Alt+Esc, EXIT, Ende der GUI,
Auslagerungsdatei danach leer. Umzug von DLLs nur durchgesehen.
Loop/DoubleSpace/DriveSpace/PACKDISK erledigt: `kernel/loop.c` aus 6.1
unverändert bis auf die Laufwerkssperren (vk_owner weg – auf 5.x läuft
alles unter klock) und `blk[].grp`; übersetzt mit `-2` ohne 32-Bit-
Hilfsroutinen, in KTEXT2 (K2MODS, Code danach 63.437 + 45.730 Byte).
kern.h `DRV_LOOP` (-2), `IS_FLOPPY` jetzt `drv == -1`, dev_read/
blk_read_n/blk_write/blk_flush wie 6.1; klock_leave ruft vor dem Abgeben
`loop_sync_all` (statt loop_vsync je Laufwerk). kernel.c `loop_glue`/
`loop_att`/`loop_boot`/`loop_undo`/`kseg_drop`, `drives_busy` (aus
drv_unload herausgelöst), FAPI 59h, `LOOP=` -> LOOP1..4. LOOP.EXE und
PACKDISK nur auf der Platte (HDDOS), mount/umount in LINUX.MAC. Nicht
übernommen: fat.c reicht -3 (Container voll) noch als IFS_ERR statt
IFS_FULL durch. In QEMU isapc 2 MB geprüft: ISO als E: (TYPE),
`PACKDISK /CREATE C:\DBLSPACE.001 8`, LOOP als F:, XCOPY C:\DOS (106
Dateien), CHKDSK, COMP 73 gleich/0 Unterschiede, FC /B, Aushängen,
PACKDISK /CHECK „Keine Fehler“ (233 von 261 Clustern gepackt), SHUTDOWN,
fsck sauber, cvfchk.py 0 Fehler, fsck des Inneren sauber.
FAT32 gehört nicht zu 5.x (Entscheidung des Nutzers).

LTEMM (17.11.2026, Wunsch des Nutzers: EMS in der Kompatibilitätsbox für
Lotus & Co.): `ltemm/` = EMS-Treiber der Lo-tech-EMS-Karte (lo-tech.co.uk
LTEMM-r01, BSD-3-Clause, Herkunft und Änderungen in `ltemm/HERKUNFT.txt`),
gebaut mit Open Watcom wasm (PUSH/POP mit mehreren Registern aufgeteilt,
REPZ MOVS -> REP), PAGE_MAX 255 (4080 KB, Seite 255 = FFh bleibt als
Abschaltsignal frei), `aliaschk` gegen Spiegelseiten einer 2-MB-Karte.
Die 4-MB-Fassung von hkzlab nicht übernommen (CC BY-NC-SA). build.sh legt
LTEMM.EXE + LTEMM.TXT (Lizenz) ins Box-Abbild, dessen CONFIG.SYS hat
`REM DEVICE=A:\LTEMM.EXE /p:D000 /i:260`. In 86Box geprüft (asus386,
4 MB, AHA-154xC, Lo-tech-Karte bei 260h, Rahmen D000h – Abschnitt
`[Other peripherals]`, `isamem0_type = lotechems`): 4-MB-Karte ->
FreeDOS-MEM „Expanded (EMS) 4.080K“, 2-MB-Karte -> 2048K; das Original
von lo-tech ebenso (2048K). Mehrere Karten zusammen kann LTEMM nicht. Vom Nutzer auf dem SCAT
(286) bestätigt: 4.080K EMS in der Box. Danach (vom Nutzer bemerkt) kein
Klicken mehr im PC-Lautsprecher beim Speichertest (imgchk schaltete Port
61h Bit 1 um); Box-CONFIG.SYS mit `STACKS=9,256` (vorher keine Angabe, FreeDOS
legte mehr an; Wunsch des Nutzers „1 KB mehr für 600K“; mit 0,0 waren
es in 86Box 604K, 9,256 nach Absprache als sichere Mitte: 602K = 616.480 Byte). Vorgabe-
Rahmen /p:D000 (Entscheidung des Nutzers: E000h ging bei ihm auf dem
SCAT, auf dem asus386 in 86Box fand LTEMM dort nichts – D000h geht auf
beiden, auf dem SCAT vom Nutzer bestätigt).
Everex EV-159: in 86Box als erweiterter Speicher einstellbar (Start-
adresse hinter dem RAM, zusammenhängende Größe 3072, EMS aus) – dann
nutzt AT-DOS ihn ohne Treiber.

- Fehlerbehebungen aus dem 6.0-Test (14.11.2026, aus main übernommen):
  CHCP wirkt sofort auf EA-Namen (`ea_ctab`) und eingehängte CDs
  (ISO9660.IFS holt die Tabelle je Aufruf); Bytes über 7Fh, die in CP437
  anders oder klein sind, bekommen einen langen Eintrag (`oem83`);
  SB16.SYS erkennt den IRQ alter Karten über DSP F2h (`find_irq`, SB 1.0
  in 86Box auf IRQ 7); DOSKEY /MACROFILE duldet `[@]DOSKEY` vor
  name=text, REM und Leerzeilen; MSD unter DOS: erweiterter Speicher aus
  CMOS 17h/18h. In QEMU geprüft (CODEPAGE=850,737 + Joliet-CD,
  SB16.SYS /V:200 mit SB auf IRQ 7).

GUI-Rückport aus 6.6 (16.12.2026, Fahrplan Schritt 3, Vorlage für 5.6):
`gui/` und die GUI-Programme (PROGMAN, WINFILE, NOTEPAD, CLOCK, CALC,
CONHOST, CONTROL, TASKMGR, DRUCKMAN, WINHELP, REGEDIT-Fenster) stehen auf
dem Stand von main da4fab2, dazu `apps/atgui.c`, `apps/hlpfile.c`,
PRINT mit Warteschlange (`apps/printq.h`), die Werkzeuge `mkexp.py`,
`w16imp.py`, `w16cov.py`, `mkfon.py`, `mkicons.py` und die Testreihe
(`gui/demo/r_*.c`, `w16ref.img`, `tools/w16cmp.py`). `include/
fapi_abi.h` hat am Ende einen Block „aus 6.6“ mit den Nummern und
Strukturen, die die GUI braucht; was der 5.x-Kernel nicht kann
(VioDirect, VESA-Aufrufe, DosDevIOCtl, Joystick, Power), lehnt er ab, die
GUI nimmt dann den alten Weg. Das alte PROGRAMM/DATEIEN/NOTIZEN/UHR/
RECHNER ist durch die Programme von main ersetzt. Windows-Verzeichnis
ist `\DOS` wie auf main (Symbole, WIN.INI, GUI.LOG), alte Installationen
mit `\DOS\GUI\WIN.INI` behalten es. Freie Schriften (`fonts/`, SIL OFL
1.1) liegen in `\DOS\FONTS`, SYS /A und ATSYS kopieren sie mit.

Kernel (neload.c, KTEXT3; start.asm): FAPI_SEGCTL kann jetzt auch
`SEG_NPHND`/`SEG_ABSENT` (Laden bei Bedarf: Codesegmente ohne PRELOAD
bekommen P = 0, der #NP aus Ring 3 geht an den Handler der GUI, die
Inhalt und Relokationen nachliest – Daten mit P = 0 gehören weiter der
Segment-Auslagerung), `SEG_XCPTHND` (Absturzschutz wie Windows 3.1:
eine Ausnahme in einem Win16-Programm beendet nur dieses), `SEG_SEL40`
(Selektor 0040h nachgebildet), `SEG_ALIAS`/`GETDESC`/`SETDESC`/`NEWSEL`/
`HUGE` (AllocSelector & Co., Blöcke über 64 KB als Kacheln zu je
64 KB). Alle Ausnahmen aus Ring 3 laufen über `r3_try` in start.asm zu
`ne_r3int`, das den Rahmen samt Registern sieht. `SEG_DISCARD`
kam erst am 24.12.2026 dazu (nur Win16-Code, oben „Voller Speicher“). `sel_readable` meldet Code mit P = 0 als nicht lesbar
(sonst #NP im Kernel). Die Zwischenablage legt `vio_open` an, nicht
erst der Maustreiber (main 5c770c1). Erstes Codesegment danach 65.484
von 65.520 Byte.

Falle beim Testen: QEMU 8.2 springt in 16 Bit über 64 KB falsch
(`tools/wrapcheck.py`), und weil die Segmente hier nur auf 256 Byte
ausgerichtet sind, trifft es GUI.EXE je nach Speichergröße (gdi_TEXT
ist fast 64 KB lang: Ausnahme 13 in `pal_def` bei 8 und 16 MB, bei
12 MB nicht). Kein Fehler im Code; seit 17.12.2026 legt der NE-Lader
Codesegmente ab 32 KB auf 4 KB ausgerichtet an (`mem_get_code`), damit
läuft die GUI in QEMU mit jeder Speichergröße.

Geprüft: QEMU 12 MB (GUI, Programme, Testreihe RUNALL: 42 Reste wie auf
main, nur Bildpunkte in R_GDI und R_MF); 86Box SCAT 286/25 MHz 4 MB
mit IDE und ET4000/W32i (Start, GUI, Uhr; Testreihe RUNALL läuft in
256 und 16 Farben durch, ~75 Minuten; mit `SET GUICOLORS=16` – die
Sollwerte gelten für 16 Farben – dieselben 42 Reste plus 12 Werte in
R_PRN: die Seitenbitmap für 300 dpi (~1 MB am Stück) bekommt der 286 mit
4 MB nicht, der Drucker-DC fällt wie vorgesehen auf 150 dpi zurück).
Mit 256 Farben weichen die GDI-Werte erwartungsgemäß ab (Palettengerät).

Nachträge 17.12.2026: Kernel-Tabellen erst bei Bedarf (Merkliste (83):
NE-Modultabelle mit der ersten DLL, `NEX()` in eigenem kleinen Segment,
Pipe-Puffer je Instanz) und REGSRV-Puffer nur beim Laden (82); zwei alte
Fehler im NE-Lader gaben beim Entladen (DosFreeModule, Abbruch beim Laden)
Speicher mit `>> 12` statt `>> 8` (Einheiten zu 256 Byte) frei. Fund beim
Test mit 4 MB in QEMU (3.583 KB): unter 3,5 MB bekam jeder Task nur 64
LDT-Einträge – die GUI trägt alle Win16-Programme in ihrer LDT, Symbole,
Bitmaps und Steuerelemente schlugen fehl (Testreihe 4.181 Abweichungen).
Jetzt 256 Einträge unter 3 MB, 512 darüber. `kernel/vio.c` liegt jetzt
in KTEXT3 (wie main KTEXT4, Funktionen `__far`, k2.h zuletzt): erstes
Codesegment 58.405 Byte, Platz für die Kernelteile der Zeichenschicht.
Geprüft: QEMU 12 MB 42 Reste, 4 MB 42 + 14 in R_PRN (150 dpi wie oben).

x87-Emulator (17.12.2026, Merkliste (78)): `EMU387.SYS` mit dem
Rechenkern von main (fpcore.c/fptrans.c unverändert) und einem
Treiberteil in 286-Form; der Kernel setzt nach der Anmeldung MSW.EM,
exc7 ruft `fpu_emu` mit dem Rahmen. Diskette 2 ff. (`\DOS\SYSTEM`),
SETUP schaltet ihn ohne 287 frei. Prüffolge `\DEMO\FPT.EXE`: QEMU mit
`/F` Byte für Byte wie der Emulator auf main, 86Box SCAT ohne 287
dasselbe; GUI und Uhr laufen dort ohne 287.

Ebenfalls 17.12.2026: CMOS-Ports 70h/71h für Win16-Code (MSINFO, main
330d431) und DosGetModName mit Kennung 0 (eigenes NE-Programm, main
9031895) – Testreihe QEMU 4 MB unverändert 42 + 14.

Direktes Zeichnen (17.12.2026, Merkliste (1), main VioDirect): ohne
I/O-Bitmap bekommt die GUI-Task IOPL 3, solange ihre Grafiksitzung
(640×480×16) vorn ist. Der Kernel merkt die Task in `gdir_t1` (vgagfx.c,
gesetzt beim Zurückholen der Sitzung, gelöscht beim Wegschalten und mit
`vio_setgfx(0)`); start.asm setzt das IOPL-Feld der FLAGS bei jedem
Rücksprung nach Ring 3 (`r3_fix` vor den IRETs, FAPI-Rückweg), daher
gilt es nie für eine andere Task. Hinten kommt IN/OUT als #GP(0) an;
`gp_r3` wartet dann, bis die Sitzung wieder vorn ist (wie die I/O-Bitmap
auf main), sonst geht der Fall wie bisher an `ne_r3int` (CMOS).
Schattenbild entfällt in diesem Modus (GUI.LOG „direkt“); 256 Farben
bleiben beim alten Weg. IOPL 3 gibt der GUI vorn alle Ports und CLI/STI
– wie Windows 3.x im Standardmodus, vertretbar, weil die GUI die einzige
solche Task ist. Geprüft: QEMU 12 MB mit `SET GUICOLORS=16` 42 Reste,
Sitzungswechsel GUI ↔ CMD in beide Richtungen; 86Box SCAT (286/25,
ET4000W32i, 4 MB) Sitzungswechsel, die Uhr
wartet hinten und läuft vorn sauber weiter.

W32.SYS (17.12.2026, Merkliste (67)/(51)): Beschleuniger und Zeiger der
ET4000/W32 für die Oberfläche in 256 Farben, dazu DosDevIOCtl,
DH_PHYSMAP, DH_GFXFG/GFXREG und DRV_GFX im Kernel (`docs/TREIBER.md`).
86Box SCAT mit ET4000/W32i geprüft.
Ebenso CIRRUS.SYS (GD5426–GD5480, 86Box SCAT mit GD5428 ISA).

Testfassung `test-5.6` neu (17.12.2026, Zweig `5.6` auf den Stand von
`5.x` vorgezogen, Plan des Nutzers vom 15.12.2026: 5.6 = 5.x nach dem
GUI-Rückport). Gesamttest: QEMU 4 MB Setup von den vier Disketten auf
eine leere 64-MB-Platte (FDISK, FORMAT, Hardware-Erkennung, Neustart,
GUI; `fsck.fat` sauber); 86Box SCAT 286/25 4 MB mit 287 RUNALL mit
`SET GUICOLORS=16`: 54 ungeklärt = 37 R_GDI + 4 R_MF + 12 R_PRN (150 dpi)
+ 1, genau wie der Lauf vom 16.12.2026. Beobachtung: im ersten Gesamtlauf
blieb R_DISP einmal nach `cvt.tovariant` stehen; R_DISP allein und ein
zweiter Gesamtlauf liefen durch (0 ungeklärt) – nicht nachgestellt.

Fund aus der Prüfung des Nutzers (17.12.2026, 286 in 86Box mit
ET4000/W32i, AHA154X mit CD, PROTECTONLY=NO): mit W32.SYS startete die
GUI nicht („Warteschlange \QUEUES\ATGUI nicht angelegt“), ohne lief sie.
W32.SYS blendet drei Bereiche über DH_PHYSMAP ein, die Plätze für eigene
Kernelsegmente teilt es mit `kseg_alloc` (Tabellen, Warteschlangen, je
Named Pipe ein Puffer) – 24 waren zu wenig. Jetzt 40 wie auf `main`
(KCODE2/KCODE3 rücken auf 2E8h/2F0h), und die GUI schreibt den
Fehlercode von DosQueue mit ins GUI.LOG. 86Box SCAT mit W32i, AHA-154xC
mit CD, SB16 und PROTECTONLY=NO: GUI startet.

Weitere Funde aus der Prüfung des Nutzers (17.12.2026, Build 240.339):
- **Höhere Auflösungen** (Merkliste (66)): FAPI_VESA gibt es jetzt auch
  auf 5.x, nur 256 Farben und immer über das Fenster (`VESA_BANKED`).
  Liste in `kernel/vbe12.c` (KTEXT3, KTEXT2 war voll): VBE-Modi aus
  4F00h/4F01h (8 Bit gepackt, Fenster A bei A000h, 64 KB), auf
  Tseng-BIOS ohne VBE die Modi 30h/38h; jeder Modus wird einmal gesetzt
  und mit einem Muster in erster und letzter Bank geprüft, der
  Bildspeicher gezählt. Gesetzt wird beim Wechsel per BIOS-Ausflug
  (wie VBE 1.2), Bänke weiter über die Chipregister (ET4000 3CDh,
  Cirrus GR09h) bzw. die Fensterfunktion; Grafiktreiber und Maus
  bekommen Breite/Höhe/Zeilenlänge. GUI.EXE unverändert (vesa_pick,
  Systemsteuerung „Anzeige“). QEMU Cirrus 800×600 und 1024×768 mit
  Sitzungswechsel; 86Box SCAT ET4000/W32i 800×600 mit W32.SYS
  (2D-Einheit, Zeiger) und Sitzungswechsel (8 MB: mit 4 MB,
  PROTECTONLY=NO und zweiter Sitzung reicht der Speicher für das
  Schattenbild von 800×600 nicht mehr).
- **„Befehlszeile“ in der GUI** meldete „Das Programm läßt sich nicht
  starten“, und nach dem Ende der GUI stand CMD mit „<<<<“ in der
  Konsole: CONHOST startet mit EXEC_WINDOW (6.6), der 5.x-Kernel nahm
  das als EXEC_SYNC – CMD lief unsichtbar in der Sitzung der GUI und
  bekam deren Maus-/Tastenreste. Jetzt lehnt der Kernel EXEC_WINDOW ab,
  CONHOST.EXE gehört nicht mehr zu 5.x, die GUI startet Textprogramme in
  eigener Sitzung (QEMU: CMD in Sitzung 2, GUI-Ende sauber). Seit 5.7
  gibt es CONHOST und EXEC_WINDOW auch hier (siehe „Neu in 5.7“).
- SYSINFO nennt auf dem 286 den 287XL (387-Kern) wie MSD.

Nachgezogen aus 6.6 (17.12.2026 abends, Merkliste (87)–(99) ohne die
ext-/exFAT-Punkte, Entscheidung des Nutzers):
- **Multimedia**: Klang der Systemsteuerung und Systemklänge wie
  Windows 3.1 (WAV-Dateien in `\DOS`), Aufnahme über SB16.SYS
  (`AUD_RECOPEN`/`AUD_READ`/`AUD_RECCLOSE`), Klangrecorder KLANGREC.EXE,
  CD-Audio über IDE/AHA154X/NCR5380 (`DRV_CDAUDIO`, FAPI 72h), CDPLAY.EXE
  und CD-Spieler CDSPIEL.EXE. 5.x hat keine Threads: KLANGREC liest und
  füttert die Karte aus dem Zeitgeber (alle 50 ms, großer Vorrat, beim
  Abspielen `AUD_NOWAIT`); waveIn in MMSYSTEM bleibt ohne Thread aus.
  Die Box-Funktion `AUD_BLASTER`/`AR_BLASTER` rückt auf 17/16, damit die
  Aufnahme dieselben Nummern hat wie auf main. MSCDEX-Audio der Box
  fehlt (5.x hat keinen Redirector).
- **Oberfläche** ganz von main: Alt+Tab, Access-2.0-Aufklapplisten,
  Dialogeinheiten, Druck-Manager mit Standarddrucker, PROGMAN mit
  Bildlauf und Gruppe Zubehör, SYSINFO; Grafik über `DISPLAY$` (DDI
  1.0, W32.SYS/CIRRUS.SYS melden `DDI_INFO`).
- Geprüft in 86Box SCAT (gw286ct, 287XL, AHA-154xC mit Audio-CD, SB16,
  8 MB): Start ohne Lesefehler, CDPLAY mit Inhaltsliste und Spur 2,
  CD-Spieler in der GUI spielt, KLANGREC nimmt 6 s auf und spielt sie ab.

Nachgezogen aus `6.6` (22.12.2026, Wunsch des Nutzers: „alles Relevante
von 6.6“; Zweig `6.6` bis 938c5f0, Merkliste (107)–(139)):
- **Video**: AVI-Wiedergabe über MCI `avivideo` (MS Video 1, Cinepak),
  MSVIDEO eingebaut, Medienwiedergabe MEDIA.EXE (Diskette 4), Alias je
  Programm, Oberfläche neben dem Video bedienbar; Test-AVIs nur auf der
  Platte (`\DEMO\AVITEST.AVI`, `CVTEST.AVI`).
- **Setup-CD** wie NT/2000 (`atdos-cd.iso`, El Torito ohne Emulation,
  `boot/cdboot.asm`): alle Disketten auf einer CD; der SCAT startet nicht
  von CD, dort SETUP von Diskette 1. SETUP schreibt Startcode in einen
  leeren MBR, setzt die Zielpartition aktiv und behält `MOUSE.SYS`.
- **Task-Manager**: Speicherauslastung ohne Platten-Cache, der Cache
  steht unter „Leistung“ in eigener Zeile (Merkliste (140)).
- **Kernel**: SYS schreibt ATDOS.SYS am Stück (FAT, HPFS), Mausereignisse
  mit Zeitpunkt (`MOU_TIME`, Doppelklick), IDE.SYS erkennt ATAPI mit
  Status 00h, CD-Audio lehnt Wechselplatten ab, Zwischenablage erst beim
  ersten Kopieren. `audio.c` liegt jetzt in KTEXT3 (KTEXT2 war voll).
- **Oberfläche**: Access-2.0-Funde (CS_SAVEBITS, Menü, Symbolleiste,
  Aktivieren erst nach WM_MOUSEACTIVATE, SWP_NOREDRAW), GetKeyState nach
  Menüwahl, Doppelklick nach dem Zeitpunkt des Klicks, Größenpfeil in
  FX-Programmen, Kinder schneiden nur im Arbeitsbereich, FX-Vertreter
  wartet auf seine Fernprozedur (Office-Setup), PROGMAN sichert beim
  Herunterfahren und merkt die Lage laufend; MOVE mit Platzhaltern;
  CONFIG.SYS-Kopf mit der Nummer aus `VERSION`.
- Funde dabei (86Box SCAT): CD-Abfragen (FAPI_CDAUDIO) legten ihre
  Antwort in DMABUF, der Kernel hielt dort aber noch den zuletzt
  gelesenen Sektor für gültig – Dateien, die ein Programm neben dem
  CD-Spieler schrieb, bekamen am Anfang jedes Sektors 16 Byte Müll.
  `blk_cmd` vergisst den Sektor jetzt (`lc_dev`). Ohne Tonthread fütterte
  nur die Hauptschleife den Ton nach, der kleine Vorrat lief beim
  Dekodieren eines Bildes leer: MCI waveaudio und AVI-Ton nehmen dann
  den großen Puffer (2-s-Film auf dem 286 in 5,5 statt 13 s, Cinepak 30
  Bilder 21 statt 54 s – Video braucht eigentlich einen 386, wie VfW).
- Geprüft: QEMU (Setup-CD auf leere 40-MB-Platte bis zum Start von
  Platte, MMTEST AVI/V 0 Fehler, RUNALL 42 ungeklärt wie bisher) und
  86Box SCAT (286/25, 8 MB, IDE-Platte, AHA-154xC mit Audio-CD, SB16:
  Start, MMTEST AVI spielt, MMTEST C mit sauberer Protokolldatei).
- Nicht übernommen: SUBST/JOIN-Pfade bei Bedarf (5.x legt sie anders
  ab), Startstapel 4 KB (5.x braucht beim CD-Start nur ~200 Byte),
  Auslagerung mit Boxen, VNE2000 und ATDOSCM (keine V86-Boxen).
- Fund des Nutzers (22.12.2026, Build 240.446): 286 mit 4 MB,
  `PROTECTONLY=NO` und 800×600 mit 256 Farben – GUI meldete nur
  „Programm nicht geladen“. Die 640 KB der DOS-Box plus das Schattenbild
  (~470 KB) ließen ohne Auslagerungsdatei keinen Platz für die Shell.
  Jetzt gibt GUI.EXE dann das Schattenbild ab, läuft mit 640×480 und 16
  Farben (direkt) und sagt es in einem Hinweis (Abhilfe SWAPPATH= oder
  PROTECTONLY=YES); geht auch das nicht, nennt die Meldung den
  Speichermangel. 86Box SCAT 4 MB: Rückfall mit Hinweis; mit
  `SWAPPATH=C:\SWAP 2048` startet 800×600 wie eingestellt.
  Nachtrag (22.12.2026, Nutzer: mit Auslagerungsdatei kam die GUI nach
  ~10 Minuten Auslagern hoch und blieb zäh): GUI.EXE prüft jetzt vor dem
  Schattenbild, ob danach noch 768 KB echter Speicher bleiben (frei +
  Cache, ohne Auslagerungsdatei; gemessen braucht GUI + Programme nach
  dem Start ~440 KB) – sonst gleich 640×480 mit 16 Farben direkt und der
  Hinweis. 86Box SCAT 4 MB, PROTECTONLY=NO, mit und ohne
  Auslagerungsdatei: 16 Farben, Menü unter 1 s, Systeminfo in ~10 s,
  Auslagerungsdatei 0 KB belegt; mit PROTECTONLY=YES bleibt es bei 256
  Farben. GUI.LOG nennt die Werte („Speicher: frei + Cache“).
- SETUP schaltet bei höchstens 4 MB RAM die Auslagerungsdatei ein
  (`SWAPPATH=C:\SWAP 2048` vor der REM-Beispielzeile, beim Aktualisieren
  nur, wenn keine eigene `SWAPPATH`-Zeile steht; braucht 2,5 MB Platz
  neben dem System; Entscheidung des Nutzers, 22.12.2026). Die GUI
  rechnet sie beim Schattenbild nicht mit (siehe oben), sie fängt nur
  Programme auf, die sonst mit „zu wenig Speicher“ abbrächen. QEMU
  Setup-CD (Aktualisieren): 4 MB mit Zeile und SWAPPER.DAT beim Start,
  8 MB ohne.
- **Tempo auf dem 286** (Fund und Auftrag des Nutzers, 22.12.2026: „Dos
  und Win 3.1 laufen flüssiger“, „die ganze Liste“). Gemessen in 86Box
  auf dem SCAT (286/25, 4 MB, ET4000/W32i, 640×480) mit einem
  Win16-Messprogramm und Taktprofil, zum Vergleich Windows 3.1 auf
  derselben Maschine.
  Kernel: `far_copy` in Worten (`start.asm`; die C-Schleife brauchte 143
  Takte je Byte und 45 % der Startzeit der GUI), Speichersuche
  (`mem.c`) byteweise über die Belegungskarte und ab der ersten freien
  Stelle, `bc_victim` überspringt abgegebene Cache-Stücke (ein ganz
  abgegebener Cache ließ jeden Sektor die Tabelle zweimal durchlaufen),
  `sys_info` sucht die BIOS-Texte nur einmal.
  GUI: `text_run` setzt bei 16 Farben die ganze Textzeile erst im
  Speicher zusammen (`tx_*`), 256 Farben über eine Vierertabelle
  (`g8_tab`) statt Punkt für Punkt, `fast_row` am Stück, Bildschirm nach
  Bildschirm immer über `gdi_move` (dessen verschobener Weg jetzt mit
  `shlrow`), dünne Linien direkt (`fline`), TrueType mit MUL/DIV
  (`umd286`, `udiv32` in `gcrt.asm`; gegen 120.000 Zufallswerte geprüft)
  und schnellerem Aussortieren der Kanten (`fill`), `srv_idle` wartet
  nicht mehr, solange ein Programm läuft.
  Nebenbei behoben: BitBlt auf dem Bildschirm ein Stück nach rechts in
  sich selbst verschmierte ab 256 Farben die Zeile.
  In ms, alt -> neu (Windows 3.1 mit 16 Farben):

  | Messung | 16 Farben | 256 Farben | Windows |
  |---|---|---|---|
  | GUI-Start bis Programm-Manager | | 28.000 -> 12.600 | |
  | Fenster öffnen und schließen | 308 -> 126 | 700 -> 411 | 81 |
  | Fenster neu zeichnen | 240 -> 60 | 473 -> 200 | 40 |
  | Fenster verschieben | 63 -> 62 | 525 -> 35 | 43 |
  | Bildlauf | 85 -> 67 | 915 -> 95 | 55 |
  | Textzeile | 29 -> 5,9 | 55 -> 19 | 3,9 |
  | TrueType, neue Größe | 2.234 -> 901 | 2.214 -> 918 | 261 |
  | TrueType-Zeile | 40 -> 23 | 43 -> 28 | 7,0 |
  | Bitmap 300×200 anzeigen | 248 -> 173 | 1.211 -> 18 | 49 |
  | Bild auf dem Schirm kopieren | 559 -> 123 | 1.211 -> 12 | 97 |
  | PeekMessage ohne Nachricht | 5,3 -> 1,7 | 5,3 -> 1,7 | 0,1 |
  | 64 KB aus dem Cache lesen | 367 -> 41 | 367 -> 41 | 31 |
  | NOTEPAD starten | 2.433 -> 1.455 | 2.738 -> 1.802 | 396 |
  | WRITE starten | 7.115 -> 2.648 | 6.755 -> 2.801 | 1.179 |

  Geprüft: QEMU RUNALL mit 16 und 256 Farben, alle 13 Protokolle wie
  vorher; Bildvergleich Programm-Manager, WRITE und ein Zeichenprogramm
  (Text, TrueType, BitBlt, Linien) punktgleich, bei 256 Farben bis auf
  den behobenen Fehler; 86Box SCAT wie oben. Offen bleibt vor allem der
  Programmstart (viele kleine Posten: FAT-Kette, Segmente, Ressourcen).
- **Tempo auf dem 286, zweite Runde** (Auftrag des Nutzers, 22.12.2026:
  „Ja, und den Rest auch“). Kernel: `fat_walk` läuft die Clusterkette in
  einem Zug vor (Programme laden heißt vor allem Dateizeiger versetzen),
  `fat_read` merkt sich zusammenhängende Stücke, `try_range` springt bei
  großen Anforderungen von Lücke zu Lücke, `ldt_free` mit laufendem
  Zeiger, DosSysInfo mit CX = 1 ohne die BIOS-Texte (die GUI suchte sie
  beim ersten Programmstart im ROM, 0,6 s).
  GUI: Textfelder zeichnen Text am Stück (`ed_run`) und beim Tippen nur
  die Zeile der Schreibmarke; 256 Farben mit `g8_rows`, TrueType mit
  `bd_col`, verschobene Zeilen wortweise mit `shlrow` (alle in
  `gcrt.asm`), Bitmaps bei 16 Farben ohne Zwischenspeicher auf die Karte
  (`blt_card`), TrueType-Kanten tragen sich in Listen je Zeile ein
  (`cross`, `hits`) statt je Zeile alle abzusuchen.
  Nebenbei behoben: Textfelder zeigten rechts der 96. Spalte nichts (ab
  800×600 sichtbar).
  In ms auf dem SCAT wie oben, erste Runde -> zweite Runde:

  | Messung | 16 Farben | 256 Farben | Windows |
  |---|---|---|---|
  | NOTEPAD starten | 1.455 -> 777 | 1.802 -> 1.182 | 396 |
  | WRITE starten | 2.648 -> 2.165 | 2.801 -> 2.390 | 1.179 |
  | CALC starten | 1.518 -> 1.366 | | 646 |
  | Zeichen im Textfeld | 34 -> 12 | 61 -> 19 | 7,5 |
  | Textzeile | 5,9 | 19 -> 15 | 3,9 |
  | TrueType-Zeile | 23 -> 14 | 28 | 7,0 |
  | TrueType, neue Größe | 901 -> 752 | 918 -> 782 | 261 |
  | Bitmap 300×200 anzeigen | 173 -> 71 | 18 | 49 |

  Geprüft: QEMU RUNALL mit 16 und 256 Farben, alle 13 Protokolle wie
  vorher; Bildvergleich NOTEPAD (Tippen, Löschen, Markieren, Umbruch),
  WRITE und Zeichenprogramm mit 412 Bitmaps in allen Lagen punktgleich
  (16, 256, High Color); `fill` und `try_range` gegen die alte Fassung
  mit Zufallswerten, `shlrow` mit 3.000 Fällen im CPU-Emulator;
  zerstückelte Dateien und 150 kleine kopiert, Inhalt gleich, `fsck.fat`
  sauber; 86Box SCAT wie oben. Der Rest beim Programmstart und beim
  TrueType-Rastern (Hinting) verteilt sich auf viele kleine Posten.
- MSD.EXE liegt nicht mehr auf Diskette 1 (war auf 512 Byte voll),
  sondern wie auf `main` auf einer späteren.

5.7 (seit 22.12.2026 auf `5.x`, Entscheidung des Nutzers): Der Zweig `5.6`
ist bei 564b440e eingefroren und bekommt nur noch Fehlerbehebungen
(`cherry-pick -x`), Neues zählt zur 5.7. `VERSION` steht auf 5.7
(`FAPI_VERSION` 0546h). Die CI baut aus `5.x` weiter die Vorabversion
`v5.x`, aus `5.6` seit der Freigabe
(23.12.2026) das Release `v5.6`, seit 24.12.2026 `v5.6.1`, dann `v5.6.2`.

5.7 war bis 26.12.2026 zur Prüfung (Auftrag des Nutzers, 25.12.2026): Zweig `5.7` = Stand von
`5.x` nach dem Nachziehen der 6.7-Punkte. Ein Push dorthin baut per CI nur
die Testfassung `test-5.7` (Vorabversion, nicht neueste); fertig ist weiter
`v5.6.2`. Die Freigabe als `v5.7` gibt nur der Nutzer. Bis dahin
Fehlerbehebungen auf `5.x` und per `cherry-pick -x` auf `5.7`. Text:
`docs/releases/5.7.md`.

5.8 (seit 25.12.2026 auf `5.x`, Entscheidung des Nutzers): `VERSION` steht
auf 5.8 (`FAPI_VERSION` 0550h), der Zweig `5.7` ist eingefroren.
Am 28.12.2026 zuerst als Testfassung `test-5.8`, am selben Tag als `v5.8`
freigegeben (Zweig `5.8`, siehe oben), Text `docs/releases/5.8.md`.

Neu in 5.8:

- **Zubehör wie in der 6.8** (28.12.2026, Wunsch des Nutzers; Merkliste
  (243), (251), (258), (259), (262), (266), aus (269) die Druck-Taste):
  - *Neu:* Schreibprogramm (WRITE), Paintbrush (PBRUSH, aus osFree),
    Zeichentabelle (CHARMAP), Terminal (COM1–COM4, SSH, Telnet), Kalender,
    Makrorecorder, Objekt-Manager (PACKAGER), Ablage (CLIPBRD), Solitär,
    Minesweeper und CONFIG.SYS-Editor (CFGEDIT), alle auf Diskette 5.
  - *Erneuert:* Rechner mit wissenschaftlicher Ansicht, Notizen mit Drucken
    und Uhrzeit/Datum, Uhr, CD-Spieler, Medienwiedergabe, Hilfe,
    Dateimanager und Programm-Manager; Hilfe zu jedem Programm mit F1
    (`ATDOSDE.HLP`, `hlp/de`).
  - *Unterbau:* Mausrad (PS/2 und seriell, `MOUSE.SYS /NOWHEEL` schaltet es
    ab) und Kontextmenüs mit der rechten Maustaste, auch in FM, LESS, EDIT und
    REGEDIT; Druck und Alt+Druck legen ein Bild in die Zwischenablage;
    Strg+Untbr; Aufzeichnen und Abspielen von Eingaben (`gui/journal.c`, ohne
    `WH_JOURNALRECORD` für Win16-Programme); Named Pipes ohne Warten
    (`DosQNmPipeState`, `NPM_NOWAIT`).
  - *Nicht dabei:* Festplatten-Manager und Geräte-Manager (GPT, PCI, USB),
    PIF-Editor, MIDI-Mapper und Klangbank, englische Hilfe.
  - Geprüft in QEMU (8 MB): alle Programme gestartet und bedient, SSH und
    Telnet gegen einen Linux-Rechner, Drucken auf LPT1, Makro aufgezeichnet
    und abgespielt; Win16-Testreihe (16 Farben, 16 MB) gleich mit dem Stand
    vorher; Einrichten von fünf Disketten, `fsck.fat` sauber. 86Box mr286,
    256 Farben: alle neuen Programme starten mit 4 MB, serielle Radmaus und
    Kontextmenü mit 16 MB. Das Terminal ist auf dem 286 nur gestartet, nicht
    verbunden.
- **Dateimanager FM wie in der 6.8** (28.12.2026, Wunsch des Nutzers;
  Merkliste (282), (283)): Menüleiste (F9, Alt), Sortierung nach Name,
  Erweiterung, Zeit und Größe, Raster bei versteckten und System-Dateien,
  Dateiattribute, Fenster tauschen. Links (ext2/ext3) entfallen, 5.x hat kein
  Dateisystem damit. Geprüft in QEMU (Menüs, Verzeichnis anlegen, Kopieren,
  Löschen, Attribute) und 86Box mr286 (16 MB, im Fenster der Oberfläche).
- **Auslagerungsdatei von selbst** (28.12.2026, vom Nutzer auf dem SCAT mit
  4 MB gemeldet, wie 6.x): Die Platte kam aus einem Rechner mit 16 MB, die
  `CONFIG.SYS` hatte daher keine `SWAPPATH`-Zeile. Mit 4 MB endete der
  Programm-Manager mit „Programmcode nicht nachladbar“, Word 6 mit „kein
  Speicher fuer Segment“. Nur das volle SETUP trug die Zeile ein, `SETUP /HW`
  nicht. Jetzt legt der Kernel die Datei bis 8 MB RAM beim Start selbst an
  (`swap_auto` in `kernel/blkmnt.c`: `\SWAP` des Startlaufwerks, 8 MB, bei
  wenig Platz 4 oder 2 MB, 512 KB bleiben frei; nur feste Platten);
  `SWAPPATH=OFF` oder `MEMMAN=NOSWAP` schaltet sie ab, die Systemsteuerung
  kennt dafür „Automatisch“ und „Keine“. SETUP trägt nichts mehr ein und
  nimmt bis 8 MB RAM seine alte Zeile `SWAPPATH=C:\SWAP 2048` heraus, auch
  mit `/HW`: 2 MB reichen für Word mit Microsofts OLE 2 bei 4 MB RAM nicht.
  Geprüft: QEMU mit 4 MB, NE2000 und TCP/IP (vorher bricht Word ohne Datei
  und mit 2 MB ab, jetzt startet es aus dem Programm-Manager und nimmt
  Eingaben an), 8 MB, 16 MB (keine Datei), `OFF`, fast volle Platte (4 MB),
  `SETUP /HW` mit Neustart, `fsck.fat` ohne Fehler.
- **Weniger warten beim Auslagern** (28.12.2026, vom Nutzer gemeldet: „Word
  startet mit 4 MB, macht aber keinen Spaß auf dem 286“). Die Platte war
  nicht die Bremse: über die Hälfte der Rechenzeit suchte `seg_compact` nach
  jedem ausgelagerten Segment ein Fenster zum Zusammenschieben, Einheit für
  Einheit und über alle LDT-Einträge auch freier Tasks. Zusammenschieben und
  Suchen stehen jetzt in `kernel/segmove.c` (KTEXT3, `segmove.h`): einmal
  eine Karte der festen Einheiten, dann byteweise mit Zeichenkettenbefehlen
  das Fenster, das am wenigsten zu verschieben hat. `mem_get` schiebt erst
  zusammen, wenn genug frei ist, und nach einem Fehlschlag erst wieder, wenn
  genug dazugekommen ist. `seg_out` überspringt freie Tasks und Einträge
  ohne Speicher, `code_sum` ist Assembler, und `abs_drop`/`rb_reclaim`
  (neload.c, rbox.c) suchen nicht
  mehr, wenn es nichts abzugeben gibt. Auf Vorrat auslagern
  brachte nichts und blieb draußen. Der Platten-Cache behält 64 KB
  (`BC_FLOOR`) und wächst wieder: ganz abgegeben blieb er für immer leer,
  weil die ruhende Oberfläche den Leerlauf nur anstieß, wenn Daten zu
  schreiben waren (`bc_short`; vom Nutzer mit 8 MB gemeldet: 1,1 MB frei,
  „Platten-Cache: keiner“). Geprüft: 86Box SCAT (286,
  4 MB, AHA-1542CF, NE2000, TCP/IP): Word aus dem Programm-Manager steht nach
  119 s, vorher nach rund 13 Minuten; Win16-Testreihe mit 4 MB (QEMU)
  Zeile für Zeile gleich dem alten Stand mit 16 MB.
- **`C:\SWAP` versteckt und System** (28.12.2026, Wunsch des Nutzers): nur,
  wenn der Kernel das Verzeichnis selbst anlegt; ein vorhandenes bleibt, wie
  es ist (`ATTRIB +S +H C:\SWAP`). BACKUP, ZIP, TAR, LHA und 7ZA lassen
  die Auslagerungsdatei weg (`is_swapfile` in `apps/util.h`: Name
  `SWAPPER.DAT` und Attribut System), andere versteckte Dateien nehmen sie
  weiter mit. Geprüft: QEMU.
- **MSD wie in der 6.8** (28.12.2026, Wunsch des Nutzers; Merkliste (290)):
  14 Knöpfe mit Schatten, Menüleiste, Netzwerk, Geräte, Oberfläche und
  Programme, in der DOS-Box Speicherkarte und Grafikkarte. Gleiche Quelle wie
  6.8; Treibertexte (`dtx[]`) und Mausanschluss stehen auf 5.x im Programm,
  PCI, USB und Mausrad entfallen. Geprüft in QEMU (alle Seiten neben der 6.8,
  DOS-Box, Fenster der Oberfläche) und 86Box mr286 (16 MB).
- **Schreibfehler erreichen das Programm** (28.12.2026, aus 6.8,
  `docs/KERNEL.md` „Schreibfehler“): Geht beim verzögerten Schreiben etwas
  verloren, melden es COPY, XCOPY, MOVE, FM, WINFILE, die OS/2-Schicht,
  Win16 und die Oberfläche; MOVE löscht die Quelle erst, wenn die Kopie auf
  der Platte ist, CHKDSK trägt nicht mehr fälschlich „sauber“ ein. Dazu:
  Word speichert wieder auf eine leere Diskette (INT 21h 4300h/4Eh auf
  einen leeren Stamm).
  Geprüft: QEMU mit künstlichen Schreibfehlern (`blkdebug`, FAT16 an IDE)
  auf allen und auf einzelnen Sektoren, im Vergleich mit dem alten Stand
  (dort meldete COPY Erfolg und MOVE löschte die Quelle); 86Box mr286 mit
  4 MB (IDE ohne FLUSH CACHE): Kopieren und Verschieben ohne Fehlmeldung,
  Kopien gleich, CHKDSK sauber. Die SCSI-Treiber sind nur übersetzt. Kernel
  +1,5 KB.
- **IDE und Netzdrucker** (28.12.2026, aus 6.9): IDE.SYS wertet einen vom
  Laufwerk gemeldeten Gerätefehler (DF) beim Schreiben als Fehler (vorher galt
  der Sektor als geschrieben). Die Korrektur für vorzeitig abgebrochene DMA ist
  mit übernommen, betrifft 5.x aber nicht (kein PCI, also kein Busmaster).
  Gemerkte Netzdrucker kommen mit `NET USE /RESTORE` wieder: NET schrieb sie
  ohne Nummer in `NETUSE.LST`; einmal neu verbinden, alte Einträge fallen weg.
  Geprüft: IDE in QEMU und 86Box mr286 (16 MB) – Kopieren ohne Fehlmeldung,
  CHKDSK sauber; der Gerätefehler selbst ließ sich nicht nachstellen.
  Netzdrucker in QEMU gegen Samba (NE2000): nach dem Neustart fand der alte
  Stand keine Verbindung, der neue stellt `LPT1` mit `/RESTORE` wieder her.
- **Weitere Fehlerbehebungen aus der 6.8** (28.12.2026, Merkliste 293–302
  und 306, ohne neue Funktionen):
  - *Setup:* erkennt fehlende und falsche Disketten, Disketten einer anderen
    Version und unvollständig gelesene Verzeichnisse (zweite Zeile in
    `SETUP.ID`); nach einem leeren Laufwerk liest A: die nächste Diskette
    wieder. `SYS /A` behält lange Namen (`SHA256SUM.EXE`).
  - *Oberfläche:* Rechtsklick weit unten wählt beim Loslassen keinen Eintrag
    mehr, Eingabeaufforderungen beginnen in `C:\`, WINFILE startet Programme
    in ihrem Verzeichnis.
  - *OLE:* Ein zum zweiten Mal geöffnetes Objekt des eingebauten OLE 2 kam
    leer (Datenverlust); Zeitgeber beendeter Programme und Fenster enden mit
    ihnen; Aktivierung kommt auch bei gefiltertem Warten an.
  - *Win16:* Funde mit WordStar 2.0 (Haken, INT 21h 5Ah/5Bh), Visual Basic
    4.0 (Task-Handles sind Selektoren, `_lread` über 64 KB, Programme neben
    dem Aufrufer), Westwood Monopoly (Zeitgeber über 65 s, FD_READ, DIB-
    Abschnitte nur in den gezeichneten Zeilen) und Visual C++ 1.5 (Plätze hart
    beendeter Programme, Pfade mit `/`). Delphi 1.0: Startcode fest
    eingebundener DLLs läuft in der neuen Task, Menüs per Tastatur (F10 und
    Alt beim Loslassen), Listenfelder und kleine Fenster, Dialogtexte als
    Nummer, DDEML (Absturz beim Schließen, CONVINFO), TOOLHELP, 64 statt 16
    Listen. Der Debugger von Delphi fehlt (neue Funktion).
  - *Programm-Manager:* Gruppen dürfen 39 statt 23 Zeichen lange Namen haben,
    auch über DDE. Vorher legte das Setup von Visual Basic 4 dreimal dieselbe,
    abgeschnittene Gruppe an.
  - *Programmprüfung* (28.12.2026, 16 MB, 256 Farben): In QEMU laufen Word 6
    (auf leere Diskette speichern), WordStar 2.0 (Setup, Speichern, Öffnen),
    Visual Basic 4 (16 Bit: Setup, EXE, Jet, OLE-Automatisierung) und Delphi
    1.0 (Setup, Übersetzen, BDE). In Delphi scheitert F9 mit integriertem
    Debugger; ohne ihn (Optionen, Umgebung) läuft es. Monopoly braucht Win32s
    und startet auf 5.x nicht. In 86Box auf dem 286 (mr286) laufen Word,
    WordStar, Visual Basic und eine damit erzeugte EXE; Delphi und das damit
    übersetzte FISHFACT brechen mit Ausnahme 6 ab (bei Delphi in dessen
    COMPLIB), sie brauchen einen 386.
  - *Kommandozeile:* `%NAME%` an der Eingabezeile, kopierte Pipes bleiben
    offen, bis das letzte Handle schließt. SFTP und SCP melden beim Holen
    einen Schreibfehler.
  - Geprüft in QEMU: Einrichten von fünf Disketten samt leerem Laufwerk und
    falscher Diskette (Dateien bytegleich, `fsck.fat` sauber), `SYS /A`,
    Win16-Testreihe (16 Farben, 16 MB) in allen Protokollen gleich mit dem
    Stand vorher. 86Box mr286 mit 16 und 4 MB, 256 Farben: Oberfläche,
    Programm-Manager, R_USER, R_CTL und R_DLG gleich mit dem Stand vorher,
    gleiche Zeiten, bei 16 MB 3 KB weniger frei. Die Prüfprogramme der 6.8
    (QEMU, 16 Farben, Sollwerte aus Windows 3.11) weichen nur noch in 276
    statt 476 Werten ab, fast alle in R_GDI (Funktionen der 6.8). Mit den genannten
    Fremdprogrammen auf 5.x nicht nachgestellt, die Funde stammen von `main`.
- **Fehlerbehebungen aus der 6.8** (27.12.2026, Entscheidung des Nutzers:
  nur Fehler, keine neuen Funktionen; Merkliste bis (292), main bis
  ed91b7df). Die meisten stecken auch in 5.7.1.
  - *Datenverlust:* DELTREE, `DEL /S`, FM, WINFILE und PACKDISK löschen
    nicht mehr durch eingehängte Laufwerke (JOIN) hindurch, sie bleiben mit
    Hinweis stehen (`apps/mnt.c`). FDISK und CFDISK erkennen Datenträger
    ohne Partitionstabelle und lesen deren Startcode nicht mehr als
    Tabelle. COPY nach `NUL` fragt nicht mehr, SMBCLI holt das Verzeichnis
    neu.
  - *Win16:* Funde mit Borland C++ 3.1/4.52, Resource Workshop, StarOffice
    4.0, WordPerfect 6.0, Lotus 1-2-3, PageMaker, Visual C++ 1.5/4.1 und den
    Microsoft-Paketen: Programme schließen nur eigene Handles, Dialoge und
    DDEML bleiben in ihrer Task, Atomtabelle wächst, Strukturen der
    Fensternachrichten liegen auf dem Stapel, `_lread` & Co. lassen ES und
    DX stehen, Listen mit Zeilen verschiedener Höhe, Mehrfachauswahl im
    Dateidialog, Farben und Rahmen der Steuerelemente, `timeGetTime` mit 32
    Bit und anderes.
  - *Oberfläche:* Ein zweites `GUI` meldet, dass sie schon läuft (vorher
    640x480). Hilfe (Knopfleiste, Fokus, Tasten), Rechner hängt bei `3+(=`
    nicht mehr. Fehlt beim Start eines Textfensters der Speicher am Stück,
    versucht der Kernel es nach dem Auslagern noch einmal.
  - *OS/2-Schicht:* Aufrufe ändern nur AX, CX und BP beim Programmstart,
    gepackte Segmente, Dateizeiger hinter dem Dateiende, DosFindFirst2 und
    DosQPathInfo Stufe 2, `longjmp` aus dem Strg+C-Handler.
  - *Setup-CD am AHA-1542CF* (28.12.2026, vom Nutzer gemeldet): das BIOS der
    Karte nennt dem Startblock die falsche Laufwerksnummer, er sucht die CD
    jetzt selbst (86Box, 286 mit 4 MB: startfähige, leere und keine Platte).
  - *Sonst:* Taste an der Abfrage der Setup-CD (USB-Tastatur), IDE-Meldung
    ohne Laufwerk, Fristen beim Aufnehmen mit SB16, `FAPI_SEEK` im
    DOS-Stub.
  - Bewusst nicht dabei (neue Funktionen oder Tempo): in der Merkliste
    weiter „offen“. Aus den Entwicklerpaketen (276) fehlen drei Korrekturen
    der OS/2-Schicht, die sich nicht sauber trennen ließen.
  - Geprüft in QEMU: Win16-Testreihe mit 16 Farben gegen Windows 3.11,
    77 -> 21 ungeklärt (alle in R_KRNL: Selektor 0040h/CMOS und
    Debugger-Aufrufe von TOOLHELP, beides 6.8), Löschen mit JOIN, CFDISK
    mit Datenträger ohne Tabelle, Setup-CD, OS2TEST, CLIBTEST, OS2NTEST,
    Dateidialog, Hilfe, Rechner, Word 6 (Tippen, Speichern, Öffnen) und
    Excel 5 (Formel, Menüs).
  - Geprüft in 86Box (mr286, 286/25, ET4000/W32i, 256 Farben): mit 16 MB
    Testreihe gleich QEMU, OS/2-Prüfprogramme; mit 4 MB ebenso; mit 2 MB
    OS/2-Prüfprogramme und Strg+C, die Oberfläche braucht wie bisher mehr
    Speicher. Office und die Setup-CD liefen nur in QEMU.
  - Bekannt, nicht neu: Mit 4 MB antwortet am Ende der ganzen Testreihe
    manchmal der Registry-Dienst nicht (R_IPC, Fehler 2 bzw. 20); der alte
    Stand tut das in QEMU ebenso, einzeln gestartet läuft R_IPC.
- **SSH, SFTP und SCP** (27.12.2026, Entscheidung des Nutzers; ein
  SSH-Server kommt auf dem 286 nicht):
  - `SSH.EXE` und `SFTP.EXE` von main (`apps/ssh.c`, `ed25519.c`, `pki.c`,
    `task_ssh.c`, `vt.h`); ohne das Fenster von TERMINAL
    (`apps/wtstub.c` statt `wterm.c`), Empfangspaket 6 KB statt 8 KB
    (`SSH_MAXDATA`, DGROUP von SFTP).
  - Neu `SCP.EXE` (`apps/task_scp.c`): `SCP [-r] [-O] [-q] [-v] [-4|-6]
    [-P Port] Quelle... Ziel`, eine Seite `[Benutzer@]Rechner:Pfad`; `*`
    und `?` auf beiden Seiten, `-r` für Verzeichnisse. Es läuft über SFTP
    wie OpenSSH seit 9.0; kann der Server das nicht oder mit `-O`, über
    das alte Verfahren (`scp -t`/`scp -f`). Namen vom Server, die aus dem
    Ziel hinausführen, lehnt es ab. Dateizeiten übernimmt es nicht
    (`-p`). ERRORLEVEL 0, 1 (eine Datei scheiterte), 255 (Verbindung).
    SFTP und SCP teilen sich den Kern `apps/sftpc.c`.
  - Rechenkerne in 286-Assembler (`apps/crypt286.asm`, Weiche
    `CR_ASM286` in `crypto.c` und `pki.c`, nur für diese drei Programme):
    Feldrechnung, AES, GHASH, lange Zahlen. Mit der C-Fassung dauerte
    allein die Rechnung der Anmeldung 21 s und GCM schaffte 1,7 KB/s.
  - Gemessen in 86Box (mr286, 4 MB, NE2000, OpenSSH 9.6), Verbinden bis
    Anmeldung mit Ed25519-Hostschlüssel: 5,4 s bei 25 MHz, 10,9 s bei
    12,5 MHz; die Prüfung eines ECDSA- oder RSA-3072-Schlüssels kostet
    12,5 bzw. 9,9 s (25 MHz) und 25 bzw. 20 s (12,5 MHz) statt 2,5 bzw.
    4,9 s. OpenSSH trennt nach 120 s ohne Anmeldung (`LoginGraceTime`).
    Übertragung 15 KB/s bzw. 7 KB/s in beiden Richtungen.
  - Geprüft: Rechenkerne gegen Referenzwerte (X25519-Kette mit 200
    Schritten, AES-256-GCM mit 0 bis 595 Byte, 14 Unterschriften mit RSA
    2048 bis 4096 und P-256, jede auch verfälscht); QEMU gegen OpenSSH
    mit allen drei Schlüsselarten: Shell, alle SFTP-Befehle außer chmod,
    SCP hin und her samt Verzeichnissen, Server ohne SFTP, Fehlerfälle,
    Inhalte gleich, `fsck.fat` sauber; 86Box: SCP mit allen drei
    Schlüsselarten, 200 KB hin und her gleich.
  - Alle drei liegen auf Diskette 5.
- **Fertige 600-MB-Platte als dynamische VHD** (25.12.2026, Wunsch des
  Nutzers, wie main seit 6.6, auch in 5.7): `build/atdos-hd600.vhd`, im Release
  `atdos-vhd.zip` (1219/16/63, FAT16 mit 16-KB-Clustern, Datei rund
  10 MB), aus `tools/mkvhd.py`. Geprüft in QEMU (Start, CHKDSK, Inhalt
  gleich `atdos-hd.img`) und in 86Box (mr286, 286/25, 16 MB, IDE, Platte
  im Setup mit `?`): Start, CHKDSK, Lesen und Schreiben hinter Zylinder
  1024, danach `fsck.fat` sauber.
- **Systemsteuerung nach Windows NT 3.51** (25.12.2026, Auswahl des
  Nutzers; Merkliste (219), wie main 6.8):
  - „Netzwerk“: Knopf „Domäne...“ zum Beitreten und Austreten (`KINIT`,
    `DOMJOIN`, Anmeldung beim Start über `LOGON`).
  - Desktop, Schriftarten und Cursor in `CTLDESK.EXE` (CONTROL.EXE war an
    der Größengrenze): schnelle Alt+Tab-Umschaltung, Fenster ausgefüllt
    ziehen, Raster, Rahmenbreite, Symbolabstand; Schriftmuster und
    TrueType-Schalter; Schemata und eigene `.CUR`-Dateien.
  - `ATSAVER.SCR`: Laufzeile, Polygone, Sternenfeld, schwarzer Schirm,
    dazu ein Kennwort (gilt nur in der Oberfläche).
  - Konsole: Farben, Zeilen, Cursor, Vollbild und Rückfrage für
    Textfenster (WIN.INI `[Conhost]`, Kernelaufruf `VW_LINES`).
  - Dienste: Programme aus `RUN=` starten, beenden, beim Systemstart an
    oder aus. Der Kernel schützt sie nicht mehr wie die erste Shell.
  - Nur in 6.8: Geräte (Geräte-Manager), QEMU-Gastagent.
  - Geprüft in QEMU mit 4 MB (alle Bereiche, Schoner, Beitritt zu einem
    Samba-AD-DC mit NE2000) und in 86Box (mr286, 286/25, 16 MB,
    ET4000/W32i, serielle Maus): Desktop öffnet in gut einer Sekunde,
    die Schoner laufen flüssig, ein ausgefüllt gezogenes Fenster folgt der
    Maus mit kurzem Nachlauf. MR BIOS richtet die Platte im Setup mit `?`
    selbst ein.
- **Diagnose** (25.12.2026, Auswahl des Nutzers; Merkliste (221), wie main
  6.8, `apps/task_sysinfo.c`): `SYSINFO.EXE` zeigt nach dem Vorbild der
  Windows-NT-Diagnose zehn Seiten: Version, System, Anzeige, Laufwerke,
  Speicher, Treiber, Dienste, Ressourcen (IRQ, DMA, Ports), Umgebung,
  Netzwerk. „Bericht“ schreibt alles als Textdatei. Im Programm-Manager
  heißt der Eintrag bei neuen Installationen „Diagnose“.
  - Unterschiede zu 6.8: Der Kernel kennt hier kein `DRV_INFO`, Art und Text
    der Treiber stehen in `dt[]` im Programm (neue Treiber dort
    nachtragen). Besitzer eines IRQ sind nur bei IDE, PS/2-Maus und
    Netzkarte bekannt, sonst steht „belegt“. Kein PCI, kein APM, keine
    Sprache.
  - Geprüft in QEMU (alle Seiten, Bericht, Maus, Vollbild) und in 86Box
    (mr286, 286/25, 16 MB, ET4000/W32i, NE2000: alle Seiten).
- **Ordnerbaum in den Dateidialogen** (27.12.2026, Merkliste (267), von
  `main`): Weg zum aktuellen Verzeichnis und Ordnersymbole wie Windows 3.1,
  Laufwerke mit Symbol, Eingabetaste öffnet das Verzeichnis. QEMU.
- **Lange Dateinamen in den Dateidialogen** (25.12.2026, Merkliste (222),
  wie main 6.8, dort `docs/GUI-WIN16.md`): „Öffnen“ und „Speichern unter“
  der eingebauten COMMDLG zeigen lange Namen, das Win16-Programm bekommt den
  8.3-Namen. Tippt man einen neuen langen Namen ein, trägt ihn die Datei
  auch (`f_lnote` in `gui/krnl.c`). `OFN_LONGNAMES` liefert lange Namen, mit
  `OFN_NOLONGNAMES` oder eigenem Hook bleibt es bei 8.3. Eigene Programme
  bekommen sie über `GuiFileDialog` (`GFD_SHORTNAME` = 8.3).
  - Kernel: `FIND_LNAME` (DosFindEntry) und `CURDIR_LNAME` (DosQCurDir).
  - Grenze: Programme mit eigenen Dialogen (Word, Kartei) zeigen 8.3.
  - Geprüft in QEMU mit 4 MB (mit und ohne Hook, Notizen; Win16-Testreihe
    mit 16 MB: 0 ungeklärt) und in 86Box (mr286, 286/25, 16 MB): Öffnen,
    Speichern, Umbenennen einer Zwischendatei, Notizen.

Neu in 5.7:

- **Stand der 6.7 nachgezogen** (25.12.2026, Entscheidung des Nutzers;
  Merkliste (142), (143), (148), (153), (157)–(161), (181), (188), (189),
  (192), (197), (199)–(208) und Funde aus dem Gesamttest der 6.7):
  - Oberfläche: Makro-Dialog von Excel 5, Graph-Achsen und Schriftmaße,
    Menü des Office-Managers, Symboltabelle wächst; Excel-Tabelle in Word
    mit Microsofts OLE-DLLs (main 6750ced7, `of_dup`/`of_sync` in
    `kernel/shrseg.c`). Breite Stifte, Bögen, gestrichelte Kanten wie
    Windows 3.1. Bereichssperren gelten zwischen zwei Handles (nur 5.x:
    der Kernel antwortet dort FAPI_ERROR, die GUI führt die Tabelle).
  - Programm-Manager: Ausführen mit Durchsuchen, „Standardgruppen
    wiederherstellen“, Gruppe „Verwaltung“ (Task-Manager, Systeminfo),
    Info-Fenster mit Speicher und Ressourcen, zweizeilige Symboltitel,
    Wiederherstellen-Knopf vergrößerter Gruppen mit der Maus.
  - Zwischenablage und `GuiUnregisterClass` für eigene Programme,
    SDK-Schnittstellen (`DH_VERSION`, `fapiver.h`, Packung, eCos-Ausnahme).
  - `RUN=`: Meldet das Startlaufwerk ein unsauberes Ende, starten die
    Dienste erst nach der Plattenprüfung (`boot_late`, `LOOP_BOOTLATE`,
    CMD `run_late`); CHKDSK /AUTO fragt nicht. Auslagerungsdatei und
    `LOOP=` holt 5.x danach nicht nach (anders als main).
  - Kernel: `drv_drop` räumt gescheiterte Treiber ganz ab. Setup-CD: Start
    auch per CHS, `HPFS.IFS` früher vorgeladen, Neustart nach 5 Sekunden.
  - Disketten: FM und LESS liegen auf einer späteren Diskette, Diskette 1
    hat danach 47 KB frei.
  - CHKDSK auf HPFS meldet im Betrieb nicht mehr „nicht sauber
    abgemeldet“ (`FSI_DIRTY` vom Einhängen); beim Start von Diskette 1/CD
    keine Zeile für `RUN=`-Programme späterer Disketten (210). SETUP
    vergleicht PCI-Klassen mit sechs Ziffern (209).
  - SETUP von Diskette 1 fragt, ob es von den Disketten oder von der
    Setup-CD einrichten soll (214): der Adaptec AHA-154x und die BIOS der
    286-Zeit starten nicht von CD. Eine CD anderer Version lehnt SETUP ab.
    Geprüft in QEMU (leere Platte bis zum Start von C:, CD einer anderen
    Version, Weg über Disketten) und 86Box (mr286, 286/25,
    8 MB, AHA-154xC mit Platte und SCSI-CD: bis zum Start von C:).
  - Geprüft in QEMU: Win16-Testreihe mit 16 Farben ohne ungeklärte
    Abweichung (vorher 850), CLIPTEST, Treibertest mit gescheitertem INIT,
    Programm-Manager, Start nach hartem Ende, Installation von CD auf eine
    leere Platte, Aktualisierung mit den fünf Disketten, CD-Start mit
    HPFS- und FAT-Platte (HPFS bleibt C:), Excel 5 und Word 6: Makro-
    Dialog, Excel-Tabelle in Word, auch mit Microsofts OLE-DLLs
    gespeichert und wieder bearbeitet.
  - Geprüft in 86Box (mr286, 286/25, 16 MB, ET4000/W32i): Win16-
    Testreihe mit 16 und 256 Farben ohne neue Abweichung, CLIPTEST,
    Treiber laden und entladen, Word 6 und Excel 5 einzeln; Programm-
    Manager mit Ausführen/Durchsuchen auch mit 4 MB.
  - Excel-Tabelle in Word stürzte auf dem 286 immer ab, in QEMU je nach
    Zeitverhalten (vor dem Rückport genauso, in 5.6 vermutlich auch), zwei
    Ursachen: (1) Words Aufruf (LRPC) lief schon, während Excel beim Start
    auf eine Antwort von Word wartete; jetzt warten OLE-Querrufe wie unter
    Windows, bis die Nachrichtenschleife sie holt (`send_msg`,
    `user_get_msg` in gui/user.c). (2) Excel sucht seinen GDI-Griff in der
    lokalen Halde von GDI, die es hier nicht gibt; `LocalLock` meldet einen
    Griff hinter der Segmentgrenze jetzt als ungültig (gui/krnl.c). In
    86Box (mr286) geprüft: Tabelle einfügen, Wert eingeben; Testreihe in
    QEMU ohne Abweichung.
  - Menü öffnen stürzte bei 256 Farben und mehr je nach Zeitverhalten ab
    (vom Nutzer gemeldet: Word, Info, Systeminformation, dann „Ansicht“):
    `gdi_save` (Hintergrund unter dem Menü sichern) nahm mit `row8` das Ziel
    der letzten Ausgabe, und das konnte noch eine Bitmap des Programms sein.
    Danach hing die Oberfläche: das Menü des beendeten Programms behielt Maus
    und Tastatur, auch das OK der Fehlermeldung; `menu_task_end` gibt sie jetzt
    frei. Vor der Fehlermeldung zeichnen die übrigen Programme neu (höchstens
    2 s), damit vom beendeten nichts stehen bleibt. Geprüft in 86Box (mr286,
    286/25, 16 MB, ET4000/W32i, 800x600 mit 256 Farben): vorher in Word genau
    die gemeldete Ausnahme 13 bei 001F:0D89 samt Hänger, danach nicht mehr;
    Win16-Testreihe in QEMU ohne ungeklärte Abweichung.
  - Nicht übernommen: Seriell-DDI (150), Mehrsprachigkeit (151),
    Festplatten-Manager (173), GPT (174), Partitionen verlängern (178),
    Geräte-Manager (187), SCSI/IDE-Treiber (194), Audio-CD als WAV (195).
- **CFDISK** (23.12.2026, Entscheidung des Nutzers: 6.7 und 5.7):
  Partitionsprogramm im Vollbild nach Art von cfdisk, alle Platten auf
  einer Seite, neue Aufteilung meist ohne Neustart gültig
  (`docs/WERKZEUGE.md` „CFDISK“); FDISK bleibt.
- **CMD im Fenster** (23.12.2026, Entscheidung des Nutzers; Merkliste
  (115), nicht in 5.6): Textprogramme der FAPI laufen in der GUI in einem
  Fenster (CONHOST.EXE, wie 6.x), Alt+Eingabe schaltet zwischen Fenster
  und Vollbild um, die Maus geht an das Programm. Grafik und die DOS-Box
  (RBOX, Real Mode) brauchen das Vollbild: Grafik zeigt im Fenster einen
  Hinweis, RBOX schaltet selbst um und kehrt nach EXIT ins Fenster zurück.
  Startet CONHOST nicht (Speicher, Tasks), bekommt das Programm wie bisher
  eine eigene Sitzung.
  Kernel: `EXEC_WINDOW`, `FAPI_VIOWIN`, in vio.c getrennt `fg` (Sitzung auf
  dem Bildschirm, `vio_front`) und `kfg` (Sitzung mit den Tasten,
  `vio_fg`), `kwin` = Fenster mit den Tasten. Tasten der GUI (Strg+Esc,
  Alt+Tab, Alt+Leertaste, Strg+Alt+Entf) nehmen dem Fenster die Tasten
  (`vio_unwin`, kbd.c `gui_key`). Ein Fenster belegt zwei Tasks, daher
  NTASK 8 -> 10; Selektoren KCODE2/KCODE3 318h/320h, MEMMAP_SEL 1D8h.
  Kosten, 86Box SCAT 286/25, 4 MB, 256 Farben: 44 KB je Fenster (CONHOST;
  der Code ist beim zweiten geteilt), Kerneldaten +4,7 KB fest, 200 Zeilen
  Ausgabe 1,97 s (Vollbild 1,47 s), Rechenprogramm im Fenster 4 %
  langsamer. Ohne Tastatur fragt CONHOST nach 1 s Ruhe nur noch alle
  0,5 s (Task-Manager: 20 statt 42 % Last, ohne Fenster 13 %).
  Grenze bei 4 MB: aus dem Fenster startet die DOS-Box nur mit
  `SWAPPATH=` (SETUP schaltet es bis 4 MB ein), sonst meldet sie zu wenig
  Speicher. QEMU (8 MB) und 86Box SCAT (4 MB, 16 und 256 Farben, zwei
  Fenster, RBOX hin und zurück, `PROTECTONLY=NO`).
- **Schriftliste gemerkt** (23.12.2026, auf `main` B19): das erste
  Programm mit TrueType-Text sucht die Schriften nicht mehr jedes Mal neu;
  die Liste steht in `X:\DOS\SYSTEM\FONTS.LST` (darf gelöscht werden).
- GUI, zweite Durchsicht nach Profil (23.12.2026, Einzelheiten auf main
  `docs/OPTIMIERUNG.md` B20): kurze Runde der Hauptschleife, schräge
  Linien und runde Formen, Text mit 256 Farben, Verschieben und Rollen,
  `GlobalAlloc`. 86Box SCAT 286/25, 16 Farben: PeekMessage 1,71 -> 0,39 ms,
  Linien 10,9 -> 1,5 ms, Ellipse 43 -> 17,5 ms, TrueType-Text 14,1 ->
  10,3 ms, CALC 803 -> 557 ms; 256 Farben mit W32.SYS: Neuzeichnen 161 ->
  100 ms, Rollen 83 -> 35 ms, CALC 1.009 -> 814 ms. Bilder alt gegen neu
  punktgleich (QEMU 4/8/16 Bit, 86Box 16 und 256 Farben), RUNALL
  unverändert.
- Kernel `mem.c`: `kl_lo` merkt je Blockgröße unter 60 KB, wo frühestens
  Platz ist – kleine Anforderungen suchen nicht mehr jedes Mal von vorn.
  86Box SCAT, QEMU RUNALL.
  Sie gilt, wenn `[fonts]` in WIN.INI und `\DOS\FONTS` unverändert sind;
  `\DOS\SYSTEM`, `\DOS` und `\PSFONTS` vergleicht `tt_idle` (gui/ttf.c)
  danach im Leerlauf. 86Box SCAT 286/25, 256 Farben, erster WRITE-Start
  nach dem Start der Oberfläche: 2.371 -> 1.730 ms. QEMU: Schriften
  neu/gelöscht, Liste beschädigt, WIN.INI geändert; RUNALL 16/256 Farben
  unverändert.
- **WRITE: erster Tastendruck** (23.12.2026, auf `main` B18): die
  eigenen Schriften bringen die Breiten der gehinteten Zeichen in einer
  Tabelle `ATwd` mit (`tt_widths` in gui/ttf.c, erzeugt von
  tools/mkfonts.py auf `main`), statt jedes Zeichen dafür zu rastern.
  86Box SCAT 286/25: 10,2 -> 0,5 s. 88.704 Breiten gleich wie vorher,
  RUNALL 16/256 Farben unverändert.
- **Behoben: Daten blieben bei ruhender Oberfläche im Speicher**
  (23.12.2026): die GUI wartet an ihrer Schlange, dort schrieb niemand
  den Platten-Cache. Eine eben gespeicherte Datei war nach hartem
  Ausschalten leer, auch Minuten später. Jetzt nach 5 s wie sonst
  (`idle_write`, `docs/DATEISYSTEME.md`; auch in 5.6).
- **Programmstart mit 256 Farben** (23.12.2026, auf `main` B17 in
  `docs/OPTIMIERUNG.md`): Flächen ab 8 Bit je Punkt werden am Stück
  gefüllt (`fillpx`/`rect_pat` in gui/gdi.c), `blit8` prüft die Bank nur
  beim Wechsel, `rgb2c` rechnet in Worten, Textfelder zeichnen beim
  Fokuswechsel nur die Zeile mit der Schreibmarke (`focus_draw`), und
  verzögerte Daten schreibt der Kernel nicht mehr mitten in einen
  Programmstart (`docs/DATEISYSTEME.md`). 86Box SCAT 286/25, 4 MB,
  640×480 mit 256 Farben, erster/zweiter Start: NOTEPAD 785/572 ->
  636/440 ms, WRITE 1.721/1.341 -> 1.598/1.176 ms, CALC 1.182/1.107 ->
  1.012/947 ms, CARDFILE 1.070/980 -> 840/741 ms, Fenster mit Text 369 ->
  294 ms; mit W32.SYS NOTEPAD 466/389 ms. RUNALL 16/256 Farben
  unverändert, Bildvergleiche (8 und 16 Bit) punktgleich, Kopiertest mit
  `fsck.fat` und hartem Abschalten sauber.
- **Schnellere Videoausgabe** (Auftrag des Nutzers, 22.12.2026, wie auf
  `main` für 6.7): Bilder von Filmen und StretchDIBits 1:1 gehen ohne
  Umweg über eine Bitmap in den Grafikspeicher (`gdi_video`, `vid_out`
  in gui/gdi.c, Zeilenroutinen `vr_*` in gui/gcrt.asm, 286-Code), Filme
  ohne Palette werden gleich in Punktwerte des Bildschirms entpackt
  (gui/avi.c), wirkungsloses RealizePalette kehrt sofort zurück
  (gui/pal.c). `W32.SYS` und `CIRRUS.SYS` verdoppeln beim Vergrößern
  gleiche Zeilen selbst (`DDI_ROWS`, Grafik-DDI 1.1, `docs/DDI.md`).
  86Box 286/25 (SCAT) mit 16 Farben, MS Video 1 8 Bit, je Bild ohne
  Entpacken: 160×120 2300 -> 109 ms, 320×240 10,4 s -> 275 ms, 640×400
  34,6 s -> 609 ms; Entpacken 185 -> 176 ms. Mit 256 Farben auf demselben
  286 und `W32.SYS` (ET4000/W32i): 38, 162 und 382 ms; `CIRRUS.SYS`
  dort mit GD5428 geprüft (GD5434 ISA zeigt im SCAT der 86Box schon
  beim BIOS kein Bild, geprüft auf dem 386DX/40 mit `main`). QEMU: RUNALL
  mit 16 und 256 Farben unverändert, MMTEST AVI/V/T 0 Fehler.
- **Große Bildschirmmodi nur mit genug RAM** (Entscheidung des Nutzers,
  22.12.2026, auch 6.7): Ab 256 Farben hält die GUI eine Kopie des
  Bildschirms im RAM. Die Systemsteuerung („Anzeige“, `res_scan`) bietet
  einen Modus nur an, wenn die Kopie höchstens ein Achtel des RAM belegt
  und in den freien Speicher passt; der laufende Modus und 640×480 mit
  16 Farben bleiben immer wählbar, sonst steht dort „Größere Modi brauchen
  mehr Arbeitsspeicher.“. „Erweitert…“ zeigt weiter alle Modi. Reicht der
  Speicher beim Start nicht einmal für die Warteschlange der eigenen
  Programme, fällt die GUI jetzt wie beim Start der Shell auf 640×480 mit
  16 Farben zurück (`gui_main`, `srv_init`), und der Bildschirm wird
  danach ganz neu gezeichnet. QEMU (`-vga cirrus`, 4 und 12 MB): Auswahl
  und Hinweis richtig, RUNALL mit 16 Farben unverändert.
- **Systemsteuerung, Stufe 1** (Entscheidung des Nutzers, 23.12.2026,
  Merkliste (149)): neue Bereiche Desktop (Hintergrundbild, Muster,
  Bildschirmschoner `SCHONER.SCR`, Blinkrate) und Anschlüsse (`[ports]`),
  Ländereinstellungen (`[intl]` und COUNTRY=), Farben einzeln mit eigenen
  Schemata, Zeigergeschwindigkeit der Maus (MouShowPtr BX = 2,
  `MOU_ACCEL`; BX = 3, `MOU_ISFG`, fragt, ob die Sitzung vorn ist),
  Statuszeile. Ein Hintergrundbild kostet RAM (der Dialog nennt ihn), ohne
  Bild nichts. Beschreibung auf `main` in `docs/GUI-NATIV.md`. Geprüft in
  QEMU (4 MB; Win16-Testreihe unverändert) und 86Box (SCAT 286/25, 4 MB,
  ET4000/W32i, AHA-154xC): serielle Maus, Sitzungswechsel.
- **Systemsteuerung, Stufe 2** (23.12.2026, Merkliste (152)): „System“
  (Auslagerungsdatei, Platten-Cache) und „Netzwerk“ (Adresse oder DHCP,
  DNS, Rechnername, Firewall, IPv6; Zustand der Karten) in `CTLSYS.EXE`.
  Geändert wird nur die betroffene Zeile der CONFIG.SYS, die alte Fassung
  ist `CONFIG.BAK`. QEMU 4 MB und 16 MB mit NE2000: Werte nach dem
  Neustart wirksam. Seit 25.12.2026 stehen dort auch die IPv6-Adressen und
  das IPv6-Gateway (Merkliste (213)).
- **Systemsteuerung, Stufe 3** (23.12.2026, Merkliste (154)): fremde
  Win16-Module (`.CPL`) aus `\DOS\SYSTEM` und `[MMCPL]` der CONTROL.INI
  (dort auch `.DLL`: ODBC aus Office) als weitere Symbole. Der Helfer
  `CPLRUN.EXE` liest sie einmal je Datei
  ein und öffnet sie; ohne `.CPL` startet er nie. Win32- und beim Laden
  abstürzende Module bleiben draußen. QEMU 4 und 16 MB mit dem Prüfmodul
  `\DEMO\CPLTEST.CPL`. Stufe 2 und 3 in 86Box auf dem 286 (25 MHz, 4 MB,
  NE2000) durchgegangen: Auslagerungsdatei und feste Adresse nach dem
  Neustart, DHCP freigeben/erneuern, ODBC und Prüfmodul.
- **Ländereinstellungen** (24.12.2026, Merkliste (158)): EUR ist die
  Vorgabe für Deutschland und die übrigen Euro-Länder, das Jahr
  vierstellig („Jahrhundert“ angekreuzt); „Stellung“ zeigt das
  eingetragene Symbol. € mit AltGr+E in der Oberfläche. QEMU.
- **„Anzeige“ löschte den Bildschirm** (23.12.2026): beim ersten Öffnen
  probiert der Kernel die Modi der Karte durch (`sv_listmodes`); das Bild
  der GUI, die direkt zeichnet, war danach außerhalb des Fensters
  schwarz. `sv_fprep` sichert es jetzt vorher (`gfx_out`). QEMU und 86Box
  (ET4000/W32i). Der Fehler steckt auch in 5.6.
- **OS/2-1.x-Schicht** (Entscheidung des Nutzers, 22.12.2026; Merkliste
  (124)–(129), `docs/OS2-1X.md`): Textprogramme für OS/2 1.x und
  gebundene Family-API-Programme laufen nativ. DOSCALLS, VIOCALLS,
  KBDCALLS, MOUCALLS, NLS, MSG, QUECALLS und SESMGR liegen in
  `\DOS\SYSTEM` (Diskette 4, 29 KB). Kernel: Umgebungssegment beim Start
  (`ne_env`, `SEG_OS2ENV`), DosSeek ab hier/Ende, Cursor abfragen,
  `FAPI_FHINFO` (74h), `EXEC_PID` und `FAPI_CWAIT` (75h), 8 statt 6 DLLs
  (Tabelle 32 KB, erst mit der ersten DLL), Signale mit CS/DS des
  Aufrufers (`sig_cs`/`sig_ds` – vorher nur Programme mit einem
  Codesegment, GUI.EXE bekam SIG_SHUTDOWN nie). Anders als auf `main`:
  keine Threads (DosCreateThread meldet Fehler 87), keine
  Dateifreigabe bei DosOpen, kein NETAPI, kein `BOUND=BOX` (fehlt eine
  DLL oder Funktion, meldet CMD es; der DOS-Teil geht über RBOX).
  Geprüft: OS2TEST, CLIBTEST, OS2NTEST und OS2THR (`\DEMO` der Platte) in
  QEMU und 86Box (SCAT, 4 MB) mit gleichem Ergebnis, Strg+C an den
  Handler, fehlende DLL, RUNALL unverändert (21), `fsck.fat` sauber.
- **Strg+Alt+Entf in der Oberfläche** hielt den Rechner an (22.12.2026;
  auch 5.6): Wartet das laufende Programm in ProcBlock (Warteschlange der
  GUI), läuft der Scheduler mit gesperrten Interrupts; `end_programs`
  wartete dort auf die Uhr, die dann steht. `system_down` gibt sie jetzt
  wie `main` frei. Geprüft in QEMU und 86Box (SCAT).
- **Dialog bei Strg+Alt+Entf** (22.12.2026, von `main`, nur 5.7): In der
  Oberfläche fragt „AT-DOS-Sicherheit“ (`TASKMGR /C`): Task-Manager, Neu
  starten, Herunterfahren, Abbrechen; Programme mit nicht gespeicherten
  Texten fragen vorher. Strg+Umschalt+Esc öffnet dort den grafischen
  Task-Manager. Nochmals Strg+Alt+Entf startet sofort neu – auch nach
  mehr als 3 s, solange der Dialog da ist (`cad_key` in gui/user2.c,
  ebenso auf `main` und `6.6` behoben). Eigen auf 5.x: Liest die GUI die
  Taste nicht, wartet der Kernel 10 s statt 3 s (ein 286 lädt Programme
  länger), und weil ein Programm hier den Scheduler ganz anhalten kann,
  zählt IRQ 0 mit (`gk_cad`): Neustart nach 16 s (`docs/KERNEL.md`).
  Geprüft in QEMU (Dialog, Speichern-Frage, Ablehnen, Herunterfahren,
  Task-Manager, zweites Strg+Alt+Entf, Win16-Programm in Endlosschleife,
  Textmodus unverändert, RUNALL 21) und 86Box (SCAT, 4 MB: Dialog,
  Speichern-Frage, Neustart, zweites Strg+Alt+Entf).
- **Tempo auf dem 286, vierte Runde** (Auftrag des Nutzers, 22.12.2026:
  auch die größeren Umbauten für 5.7). GUI: Die Datei der zuletzt
  geladenen Ressource bleibt offen (`rh_drop` schließt sie im Leerlauf,
  beim Entladen und vor Schreiben/Löschen/Umbenennen), `LoadString`
  behält vier Textblöcke, `reg_get_str` den letzten Schlüssel (500 ms,
  `reg_drop` vor jedem Schreiben), Textfelder füllen ihren Grund beim
  Start nur einmal, 1- und 4-Bit-Bilder wandeln byteweise (`dib_row1`,
  `nib4`). Runde Rechtecke füllen den geraden Teil am Stück
  (`shp_draw`), `gdi_dirty` erkennt vorab, was schon vermerkt ist.
  TrueType: `mulfix` und `dot14` ohne 32-Bit-Schieben, Gewichtetabelle
  für Kurven, Füllen in ganzen Bytes. Kernel: `try_range` überspringt
  belegte Bereiche (`full_lo`), `ldt_free` beginnt am ersten freien
  Platz (`ldt_lo`). In ms auf dem SCAT (286/25, 4 MB), dritte -> vierte
  Runde:

  | Messung | 16 Farben | 256 Farben | Windows (16) |
  |---|---|---|---|
  | NOTEPAD starten | 561 -> 375 | 967 -> 787 | 396 |
  | NOTEPAD, zweiter Start | 487 -> 303 | 752 -> 571 | 301 |
  | WRITE starten | 1.728 -> 1.459 | 1.960 -> 1.721 | 1.179 |
  | WRITE, zweiter Start | 1.095 -> 867 | 1.592 -> 1.352 | 884 |
  | CALC starten | 1.014 -> 809 | 1.758 -> 1.172 | 646 |
  | CARDFILE starten | 827 -> 658 | 1.238 -> 1.070 | 680 |
  | TrueType, neue Größe | 565 -> 485 | 595 -> 514 | 261 |

  Geprüft: QEMU RUNALL mit 16 und 256 Farben, alle 13 Protokolle wie
  vorher; Bildvergleich NOTEPAD, WRITE, CALC, Textfelder, Bitmaps und
  TrueType punktgleich; `try_range` mit `full_lo` gegen die alte Fassung
  mit 445.000 Vergaben am Stück; zwei XCOPY gleichzeitig, Inhalt gleich,
  `fsck.fat` sauber; 86Box SCAT wie oben.

- **Tempo auf dem 286, dritte Runde** (Auftrag des Nutzers, 22.12.2026:
  Programmstart und TrueType „für 5.7 und 6.7“). `LoadString` behält den
  letzten Textblock (`ls_drop` verwirft ihn beim Entladen des Moduls) –
  NOTEPAD öffnete dafür beim Start über 40-mal seine Datei. Kleine Stücke
  einer Schriftdatei kommen aus einem 512-Byte-Abschnitt (`f_rd`),
  GUI.LOG schreibt zeilenweise statt stückweise. Der Hinting-Interpreter
  hat den Kopf seiner Schrift nah (`struct tih`), Kurven rechnen mit
  16-Bit-Gewichten (`quad`). Kernel: `try_range` prüft gemischte Bytes am
  Stück, `lookup`/`lookup_name` laufen im selben Sektor ohne `dir_entry`.
  In ms auf dem SCAT (286/25, 4 MB), zweite Runde -> dritte Runde:

  | Messung | 16 Farben | 256 Farben | Windows |
  |---|---|---|---|
  | NOTEPAD starten | 777 -> 561 | 1.182 -> 967 | 396 |
  | NOTEPAD, zweiter Start | 696 -> 487 | 752 | 301 |
  | WRITE starten | 2.165 -> 1.728 | 2.390 -> 1.960 | 1.179 |
  | WRITE, zweiter Start | 1.363 -> 1.095 | 1.592 | 884 |
  | CALC starten | 1.366 -> 1.014 | 1.758 | 646 |
  | CARDFILE starten | 962 -> 827 | 1.238 | 680 |
  | TrueType, neue Größe | 752 -> 565 | 782 -> 595 | 261 |

  Geprüft: QEMU RUNALL mit 16 und 256 Farben, alle 13 Protokolle wie
  vorher; Bildvergleich TrueType (viele Schriften und Größen)
  punktgleich; `try_range` gegen die alte Fassung mit 60.000
  Zufallsfällen; 210 Dateien mit langen und kurzen Namen kopiert und
  gelöscht, Inhalt gleich, `fsck.fat` sauber; 86Box SCAT wie oben. Der
  Rest verteilt sich auf viele kleine Posten (Bilder und Flächen
  zeichnen, Segmente anlegen, Hinting) – weiter in der vierten Runde.
- **Oberfläche endete nach dem Speicher-Hinweis** (22.12.2026; auch 5.6
  und `main`): Mit 4 MB und `PROTECTONLY=NO` weicht GUI.EXE auf 16 Farben
  aus und zeigt einen Hinweis. Er kam, bevor PROGMAN verbunden war; blieb
  er länger als 10 s stehen, war dessen Startfrist (`srv_pending`) vorbei
  und die GUI beendete sich mit OK. Der Hinweis wartet jetzt auf die Shell.
  Geprüft in 86Box (SCAT, 4 MB, mit und ohne `RMSIZE=384`).
- **Auslagerung: zwei Fehler behoben** (Merkliste (134), 22.12.2026; auch
  5.6). (1) `SEG_ALIAS`/`SEG_SETDESC` (AllocSelector, AllocDStoCSAlias,
  Thunks von MakeProcInstance): der Alias-Eintrag kopiert die Basis. Wurde
  das Segment selbst danach verschoben (`seg_compact`) oder ausgelagert
  (`seg_out`), zeigte der Alias weiter auf den alten Speicher – Win16-
  Programme liefen mit wenig Speicher in fremden Inhalt
  („Schutzverletzung bei 01C7:…“). Solche Segmente tragen jetzt `D_PIN`
  (kern.h) und bleiben liegen (gemessen 4 KB; beim Räumen der unteren
  640 KB für die DOS-Box ziehen beide um, `rv_alias`). (2) Kommt #NP
  mitten in einer Kernelkopie, legte `seg_np` das Fenster SCRATCH um und
  die Kopie ging an fremden Speicher: `code_np` erhält beide Fenster. Die
  Muster von main (`sw_buf`, `code_pin`) gibt es hier nicht, `klock`
  bleibt auf 5.x beim Warten auf den Treiber gehalten.
  QEMU 4 MB mit `SWAPPATH=C:\SWAP 2048`, RUNALL: vorher
  Schutzverletzungen in R_TXT, R_PRN oder R_IPC, jetzt keine. Grenze: mit
  zusätzlich `PROTECTONLY=NO` reichen 2 MB Auslagerungsdatei für die
  ganzseitigen Drucktests manchmal nicht („Ausgelagertes Segment: kein
  Speicher“, der Speicher ist dann zerstückelt); mit 4 MB Datei liefen
  sie durch.
- `RMSIZE=n` (256–640 KB): Speicher der DOS-Box einstellbar, der Rest
  bleibt AT-DOS (`docs/KOMPATBOX.md`). QEMU, 86Box SCAT.
- Netzkarten `WD8003.SYS`, `3C503.SYS`, `3C509.SYS`, `PCNETISA.SYS` aus der
  6.x (`docs/TREIBER.md`). 86Box SCAT.
- GUI-Abgleich mit main (Win16-Korrekturen, Merkliste (105), (106), (121)):
  Linienstile an Ellipsen, Ellipsentabelle, Atomtabelle, BuildCommDCB,
  kleine Puffer bei GetSystem-/GetWindowsDirectory, CloseWindow, SetParent;
  gemeinsame Fehlertabelle `include/fapi_err.h` und die `NK_*`-Namen aus
  `include/natapi.h` ((129), (130), Kernel und Nummern unverändert). QEMU
  RUNALL (12 MB, 16 Farben): 21 statt 42 ungeklärte Abweichungen
  (R_GDI 20, nur Ellipsenringe wie main).
- CMD `EXIT n` gibt n als Rückgabewert zurück; FM zeigt versteckte und
  Systemdateien (Alt+. blendet um), Dialogknöpfe mit Tab und Pfeilen. QEMU.
- Programm-Manager wie Windows 3.1 (Merkliste (116)): Gruppen aus `.GRP`
  bzw. PROGMAN.INI von Windows übernehmen (Datei → Windows-Gruppen
  übernehmen), `[Restrictions]`, Eigenschaften mit Arbeitsverzeichnis,
  Tastenkombination (als Text „Strg+Alt+N“) und „Als Symbol“, Gruppe
  Autostart. QEMU: erster Start mit vier Gruppen, Strg+Alt+D startet den
  Dateimanager; Übernahme von `.GRP` auf main geprüft (gleiche Quelle).
- Kartei und Reversi aus osFree (`osfree/README.md`), GW-BASIC für die
  DOS-Box in `\DOS\MDOS` (`gwbasic/README.txt`), alle auf Diskette 4.
  Kartei/Reversi in QEMU, GW-BASIC im 86Box-SCAT (Programm eingeben,
  RUN, SAVE).
- **MEM /D** (23.12.2026, Entscheidung des Nutzers statt PROCFS aus 6.7,
  Merkliste (147)): Karte aller Blöcke unter 640 KB mit Adresse, Größe,
  Besitzer und Art – fest, beweglich (zieht um, wenn die DOS-Box den Platz
  braucht) oder abgebbar (Platten-Cache) –, darunter die Summen.
  `kernel/memmap.c` (KTEXT3, 1,5 KB) sammelt sie beim Aufruf aus den
  Tabellen des Kernels, nichts wird mitgezählt. Dabei gefunden: RBOX
  räumte nur die Segmente der ersten sechs DLLs beiseite, seit der
  OS/2-Schicht sind es acht (`rv_pass`). QEMU (2 und 4 MB, mit GUI, mit
  DOS-Box), 86Box SCAT.
- **Platten-Cache schreibt gebündelt** (23.12.2026, main f0bc899,
  Merkliste (146)): Benachbarte geänderte Sektoren eines 2-KB-Blocks gehen
  in einem Auftrag an IDE und AHA154X, nach einem Fehler einzeln. QEMU,
  Auslagerungsdatei mit 4 MB anlegen und 145 Programme kopieren: 3.789
  statt 14.884 Schreibbefehle. 86Box SCAT (286/25, 4 MB, AHA-1542C):
  dasselbe Kopieren 34 statt 38 s, auf die IDE-Platte 38 statt 42 s;
  Inhalte gleich, CHKDSK und `fsck.fat` sauber.
- **Englische Dateinamen**: Dateinamen seit 24.12.2026 englisch (Wunsch des Nutzers; 6.7 und 5.7,
  6.6/5.6 unverändert): DRUCKMAN -> PRINTMAN, KLANGREC -> SOUNDREC, CDSPIEL ->
  CDPLAYER, SCHONER.SCR -> ATSAVER.SCR; Klänge GLOCKE -> BELL, HINWEIS ->
  NOTICE, STOPP -> STOP, FRAGE -> QUESTION, STERN -> STAR, ATENDE -> ATEND;
  `\DEMO`: GRAFIK -> GRAPHICS, FARBEN -> COLORS, MAUSTEST -> MOUSETST, HALLO
  -> HELLO (nur 6.7), HALLOW -> HELLOW, KLANG.WAV -> SOUND.WAV. Beim
  Aktualisieren löscht SETUP die alten Fassungen (`old_names`), wenn die neue
  da ist und die alte sicher von uns stammt (FX-Kopf bzw. CRC-32). PROGMAN
  übersetzt alte Gruppeneinträge beim Laden (`renamed`) und stellt einmal
  WIN.INI `[sounds]`/`[Extensions]` und SYSTEM.INI `SCRNSAVE.EXE` um
  (`ren_ini`, Merker `Names=1` in ATPROG.INI) – nicht, wenn die alte Datei
  noch da ist (eigener Klang des Nutzers). Auch die INI-Dateien sind
  umbenannt (Entscheidung des Nutzers, 24.12.2026): PROGRAMM.INI ->
  ATPROG.INI, DATEIEN.INI -> ATFILE.INI; nicht PROGMAN.INI/WINFILE.INI, die
  gehören Windows, wenn WINDIR dorthin zeigt (PROGMAN übernimmt daraus
  Gruppen). GUI.EXE gibt alten Dateien beim Start den neuen Namen
  (`windir` in gui/ini.c), solange es die neue noch nicht gibt; Abschnitte
  und Schlüssel bleiben. Geprüft in QEMU: Aktualisieren von 6.6.2 bzw. 5.6.1
  über die Setup-CD, `fsck.fat` sauber.
- **Programme beenden ging nicht** (24.12.2026, gefunden mit `REFTEST` aus
  dem SDK von `main`): Seit der MEM-Übernahme (752cd656) galt `PROC_KILL`
  (1) im Kernel als Abfrage, weil es zwischen `PROC_INFO` (0) und
  `PROC_INFO3` (3) liegt. `KILL`, TASKMAN und der Task-Manager meldeten
  Erfolg, das Programm lief weiter; mit Zeiger 0 überschrieb der Kernel den
  Anfang der Daten des Aufrufers. 5.6 und 5.6.1 haben den Fehler auch
  (in 5.6.2 behoben). 86Box `mr286` (286/25, 4 MB): `KILL SLEEP` beendet
  das Programm, `REFTEST` 170 Prüfungen, 0 Fehler (vorher Schutzverletzung).
  Endet ein Programm der Oberfläche so, wird jetzt das nächste Fenster
  aktiv (`user_task_end`, vorher nahm keins mehr Tasten an), und der
  Task-Manager gibt nach einer Rückfrage den Fokus an seine Liste zurück;
  auch in 5.6.2 und auf `main`. QEMU, mit 5.6.2 auch 86Box `mr286`.
- **Standard-Modus auf dem 286** (25.12.2026, vom Nutzer an der
  Systeminformation aus Word bemerkt, Entscheidung des Nutzers):
  `GetWinFlags` meldet auf dem 286 WF_PMODE | WF_STANDARD | WF_CPU286
  (0013h, mit Koprozessor 0413h) wie Windows 3.1, vorher „Erweiterter Modus
  für 386-PC“. Ab dem 386 unverändert der erweiterte Modus (WordPerfect 6.0
  verlangt ihn). 86Box `mr286` (286/25, 16 MB, 287, 256 Farben): MSINFO zeigt
  „Standardmodus“; Word, Excel, PowerPoint und eine Excel-Tabelle in Word
  laufen. QEMU als 486: weiter „Erweiterter Modus“.
- **Setup von Access 2.0 stürzte ab** (25.12.2026, hier gefunden, ebenso
  auf `main`): (1) Die Frage nach den CD-Laufwerken (INT 2Fh 1500h/150Bh)
  gab `DosQFSInfo` einen fernen Puffer, die FAPI schreibt aber nur ins
  eigene DS – 24 Byte landeten in fremden Daten der GUI, und welche
  Laufwerke als CD galten, war Zufall (seit 24.12.2026, nicht in 5.6/6.6).
  (2) Das Setup sucht auf CD-Laufwerken mit der DTA 0:0; das Schreiben
  dorthin gab Ausnahme 13. `dta_ptr` nimmt dann einen eigenen Puffer. QEMU
  zeigt (2) nicht. 86Box `mr286`: Setup von CD und von der Platte läuft
  weiter; Testreihe Win16 vorher und nachher gleich.
- **SHARE.EXE** (25.12.2026, aus 6.x): Platzhalter wie auf `main` – die
  Dateisperren macht AT-DOS selbst. Im Standard-Modus verlangt das Setup von
  Access 2.0 die Datei. 86Box `mr286`: das Setup läuft damit weiter.
- **Setup von Access 2.0 läuft bis zum Schluss** (25.12.2026, ebenso auf
  `main`; vorher „nicht vollständig durchgeführt“, keine SYSTEM.MDA): Das
  Setup kopiert Microsofts OLE 2 und lädt danach OLE2.DLL. `LoadLibrary`
  gab noch das eingebaute Modul, `GetProcAddress` darauf aber keine Adresse
  mehr, weil inzwischen die Dateien galten. Jetzt sieht `LoadLibrary` bei
  den OLE-Modulen neu nach (`exp_rescan`), und ein Handle auf ein eingebautes
  Modul bleibt gültig (`exp_ord`). QEMU: Setup vollständig, Access startet
  mit dem Ratgeber; 86Box `mr286` (286/25, 16 MB) ebenso; Testreihe Win16
  vorher und nachher gleich.
- **Office mit 8 und 12 MB** (25.12.2026): Word 6 und Excel 5 nebeneinander,
  86Box `mr286` (286/25, 256 Farben): 12 MB ohne Auslagerungsdatei gehen,
  8 MB nur mit (`SWAPPATH=C:\SWAP 8192`), sonst meldet `WinExec` Fehler 8.
  QEMU mit 8 MB: 4096 KB reichen für Word + Excel und eine Excel-Tabelle in
  Word, 2048 KB nicht. Graph 5
  aus Word (QEMU): 12 und 16 MB ohne, 8 MB mit 2048 KB; ohne Datei meldet
  Word „Server-Anwendungsprogramm nicht gefunden“. SETUP schaltet die Datei
  seitdem bis 8 MB RAM ein: bis 4 MB wie bisher 2048 KB, darüber 4096 KB
  (Entscheidung des Nutzers, 25.12.2026; QEMU, Setup-CD mit 8 und 12 MB).
- **Setup-CD auf HPFS** (25.12.2026): QEMU mit 8 MB, Einrichten von der CD
  auf eine HPFS-Partition, Start davon, `hpfsck.py` 0 Fehler.
- **DOS-Programm beim Neustart der Oberfläche** (25.12.2026): Setups von
  Microsoft beenden Windows mit `ExitWindowsExec`, lassen das DOS-Programm
  `_MSRSTRT.EXE` laufen und starten Windows neu. Hier lehnte der Kernel es
  ab, der Ordner `C:\~MSSTF*.T` blieb liegen. Jetzt führt es die DOS-Box
  aus (`RBOX /C`, `docs/KOMPATBOX.md`). QEMU: ganzes Access-Setup, der Ordner
  ist danach weg; 86Box `mr286` (286/25, 4 MB): Prüfprogramm mit Argumenten.
  Grenze: mit `PROTECTONLY=NO` ist die Box schon belegt, dann läuft das
  Programm wie bisher nicht.
- **Tasten im Access-Setup** (25.12.2026, von `main`): nach „Setup beenden“
  und „Setup fortsetzen“ hatte kein Feld mehr den Fokus. An Windows 3.11
  gemessen (R_MSG „Kweg.*“, „Kakt.*“), QEMU: Testreihe Win16 0 ungeklärt.
