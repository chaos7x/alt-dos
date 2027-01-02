<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# SSH-Server mit SFTP (6.9)

Stand 28.12.2026, auf `main` für die 6.9 (Wunsch des Nutzers: Dateien vom
DOS-Rechner mit `sftp`/`scp` holen, dazu eine Kommandozeile). Nur 6.x: für den
286 ist die Verschlüsselung zu langsam (Entscheidung des Nutzers). Eigener
Code auf der Grundlage von `SSH.EXE`, kein fremder.

## Einrichten

```
SSHD /USER karl              Benutzer anlegen (fragt nach dem Kennwort)
SSHD /KEY karl A:\ID.PUB     öffentlichen Schlüssel eintragen
SSHD /ON                     Firewall öffnen und starten
```

Danach vom anderen Rechner: `ssh karl@DOSRECHNER`, `sftp karl@DOSRECHNER`,
`scp karl@DOSRECHNER:/c/dokument.txt .` – die Laufwerke stehen als `/c`, `/d`
oder `/C:/` im Stamm; ein Pfad ohne `/` beginnt im Stamm des Startlaufwerks.

| Befehl | Wirkung |
|---|---|
| `SSHD /USER Name` | anlegen oder Kennwort ändern; leeres Kennwort = nur mit Schlüsseldatei |
| `SSHD /USER Name /DOMAIN` | Konto der Domäne zulassen (Rechner vorher mit DOMJOIN beigetreten) |
| `SSHD /KEY Name Datei` | Schlüssel im Format von OpenSSH (`.pub`: ed25519, ecdsa 256/384, rsa) |
| `SSHD /DEL Name` | Benutzer samt Schlüsseln löschen |
| `SSHD /LIST` | Benutzer, Schlüssel, Fingerabdruck des Rechners |
| `SSHD /NEWKEY` | neuer Hostschlüssel |
| `SSHD /ON`, `/OFF` | starten (losgelöst) bzw. beenden, auch laufende Verbindungen |
| `SSHD` | im Vordergrund, Strg+C beendet |

**Nichts startet von selbst.** Bei jedem Start läuft er mit `RUN=SSHD.EXE` in
der CONFIG.SYS (als REM-Zeile dabei) oder über Systemsteuerung, Dienste. Ohne
Benutzer oder Hostschlüssel endet er gleich wieder. `/ON` trägt die
Firewall-Regel `ALLOW SSHD.EXE TCP 22 FROM LOCAL` ein, wenn noch keine da ist
(seit 6.10 auch, wenn der Dienst schon läuft, etwa über `RUN=`):
erreichbar ist er damit nur aus dem eigenen Netz.

Einstellungen in `\DOS\SYSTEM\SSHD.INI` (fehlt sie, gelten die Vorgaben; außer
`Port` und `MaxConn` wirken sie ab der nächsten Verbindung):

| Schlüssel | Vorgabe | Bedeutung |
|---|---|---|
| `Port` | 22 | dazu die Firewall-Regel anpassen (`/ON` tut es) |
| `Password` | 1 | 0 = nur Schlüsseldateien |
| `Shell` | 1 | 0 = keine Befehle, nur SFTP |
| `Sftp` | 1 | 0 = kein SFTP |
| `ReadOnly` | 0 | 1 = SFTP nur lesend, keine Befehle |
| `MaxConn` | 3 | Verbindungen zugleich, höchstens 4 |
| `Grace` | 120 | Sekunden bis zur fertigen Anmeldung |

Dateien daneben: `SSHD.USR` (Benutzer), `SSHD.AUT` (Schlüssel der Benutzer),
`SSHD.KEY` (geheimer Hostschlüssel), `SSHD.PUB` (öffentlicher), `SSHD.LOG`
(Protokoll, ab 64 KB nach `SSHD.OLD`).

## Sicherheit

- **Hostschlüssel**: ed25519 aus dem Zufallsvorrat des Kernels. Hat der noch
  zu wenig gesammelt (unter 256 Ereignisse), bittet SSHUSER um Tasten.
- **Kennwörter** stehen nur als PBKDF2-HMAC-SHA256 mit 16 Byte Salz da. Die
  Rundenzahl misst SSHUSER auf dem Rechner aus (rund 2 s, mindestens 1.024):
  ein 386DX/40 schafft wenig mehr als das Mindeste, ein Pentium II Zehn-
  tausende. Unbekannte Namen kosten dieselbe Zeit wie bekannte. Gerechnet wird
  über UTF-8, Umlaute passen also zu dem, was Mac und Linux schicken.
- **Anmeldung mit Schlüsseldatei**: ed25519, ecdsa-sha2-nistp256/384,
  rsa-sha2-256/512; kein SHA-1. Mit `Password=0` geht nur noch sie.
  Von AT-DOS aus: `SSHKEY` legt den Schlüssel an, `SSH -i Datei` nimmt ihn
  (`docs/NETZWERK.md` „Anmeldung mit Schlüsseldatei“).
- **Bremse**: jedes falsche Kennwort kostet 1, 2, 3 s, nach dreien trennt der
  Server. Der Dienst zählt je Adresse (Fehlversuch 3 Punkte, abgebrochene
  Anmeldung 1); ab 6 Punkten ist sie 5 Minuten gesperrt, bei Wiederholung
  doppelt so lang (bis 80). Eine gelungene Anmeldung löscht die Punkte.
- **Domäne** (Entscheidung des Nutzers: „Eigene Liste und Domäne“): nur
  freigeschaltete Konten. `SSHDOM.EXE` holt mit dem Kennwort ein Ticket beim
  DC und prüft dann den DC selbst über den Schlüssel dieses Rechners aus
  `DOMAIN.KEY` (`apps/krbhost.c`, dieselbe Prüfung wie LOGON) – ein falscher DC
  kann niemanden hereinlassen. Das Kennwort geht durch eine Pipe, nie über die
  Befehlszeile; Tickets bleiben nicht liegen. Fehlversuche zählen auch beim DC.
- Schlüsseltausch curve25519-sha256 mit strenger Reihenfolge gegen „Terrapin“,
  AES-GCM oder AES-CTR mit HMAC-SHA2.

Grenzen, die man kennen muss: AT-DOS hat keine Benutzerrechte. **Wer sich
anmeldet, darf alles**, was man an der Tastatur darf, auch `SSHD.KEY` und
`DOMAIN.KEY` lesen. Wer an die Platte kommt, ebenso.

## Aufbau

| Programm | Aufgabe |
|---|---|
| `SSHD.EXE` | lauscht, bremst, startet je Verbindung einen Helfer (12 KB, der dauernde Teil) |
| `SSHSRV.EXE` | eine Verbindung: Protokoll, Anmeldung, SFTP, Befehle, Terminal (rund 145 KB) |
| `SSHUSER.EXE` | Verwaltung, von SSHD aufgerufen |
| `SSHDOM.EXE` | Kennwortprüfung am DC, nur während der Anmeldung im Speicher |

- `apps/ssh.c` ist für Kunde und Server dieselbe Quelle (`-DSSH_SERVER` ->
  `sshs.o`). Der Kunde des Servers darf mehrere Sitzungen nacheinander auf
  einer Verbindung öffnen; unsere Kanalnummer wechselt zwischen 0 und 1,
  damit ein verspätetes CLOSE nicht die neue trifft.
- `apps/sftpsrv.c`: SFTP Version 3 mit `posix-rename@openssh.com` und
  `limits@openssh.com`, lange Namen, Zeiten, UTF-8.
- **Befehle** (`ssh rechner befehl`) laufen losgelöst mit Named Pipes als
  Ein- und Ausgabe. Die Bytes gehen unverändert durch (Zeichensatz von DOS;
  mit `ssh -t` kommt lesbares UTF-8), der Rückgabewert kommt an.
- **Terminal** (`apps/sshpty.c`): CMD läuft in einer eigenen Textsitzung im
  Hintergrund. SSHSRV vergleicht ihren Bildschirm mit dem, was der Kunde
  schon sieht, und schickt nur den Unterschied. So laufen auch EDIT, FM und
  die DOS-Box, ohne von SSH zu wissen. Grafik geht nicht. Größe des Fensters:
  80 Spalten, 25/43/50 Zeilen, ein kleineres Fenster zeigt den Ausschnitt.
- **Kernel**: `VW_KEY` (Taste in die Sitzung), `VW_BREAK` (Strg+C) und
  `VW_SNAP` (Bild am Stück) in FAPI 111. Gestartet wird sie mit
  `EXEC_WINDOW | EXEC_REMOTE`; die Tasten warten hinter dem Sitzungspuffer. Rollt ein FAPI-Programm den
  Schirm, wartet es, bis der Wirt die Zeilen gesehen hat (`vio_rwait`), sonst
  fehlten bei `DIR` Zeilen. Alt+Esc am Rechner überspringt Fernsitzungen.

## Geprüft (27.12.2026)

QEMU (4 und 16 MB) gegen OpenSSH 9.6 und paramiko: Anmeldung mit allen drei
Schlüsselarten, Kennwort, Umlaut im Kennwort; Befehle mit Ein- und Ausgabe und
Rückgabewert, 60 hintereinander über eine Verbindung; `scp` hin und her (3 MB)
und `sftp` mit langen Namen gleich; Schlüsselwechsel mitten in der
Übertragung; EDIT, FM, DOS-Box, Strg+C, 50 Zeilen, Größe ändern; Abbruch der
Verbindung räumt alle Programme weg; Bremse, `Password=0`, `Shell=0`,
`ReadOnly=1`, `Grace`, Müll statt SSH. Domäne gegen Samba 4.19 als DC:
richtig, falsch, nicht freigeschaltet, DC aus, DC mit falschem Rechnerschlüssel
(abgelehnt).

86Box, 386DX/40 mit 4 MB, NE2000, AHA-154xC:

| | Zeit |
|---|---|
| Anmeldung ed25519 samt Befehl | 3,3 s |
| Anmeldung ecdsa bzw. rsa | 5,7 s |
| Anmeldung mit Kennwort | 4,8 s |
| Anmeldung mit Domänenkonto | 13 s |
| 300 KB holen oder bringen, aes128-ctr | 12–13 s |
| dasselbe mit aes128-gcm | 16 s |
| `DIR \DOS` im Terminal (210 Zeilen) | 2 s |

Die Domänenanmeldung brauchte erst 28 s, fast alles davon für die 4.096
Runden PBKDF2 mit SHA-1. `apps/sha1386.asm` rechnet sie mit 32-Bit-Registern;
LOGON, KINIT (24 -> 14 s) und DOMJOIN (48 -> 25 s) haben auch etwas davon.

Mit 2 MB (QEMU, Rauchtest) gehen Befehl und `scp` ebenfalls. Neben der
Oberfläche geprüft, auch dass Konsolenfenster und Vollbild unverändert laufen.

Zwei Terminals zugleich, eins davon in einer DOS-Box, laufen dort mit 4 MB.
Wer viel überträgt, nimmt auf einem 386 `-c aes128-ctr`.

Schreibfehler (28.12.2026, `docs/KERNEL.md` „Schreibfehler“): Beim Schließen
einer geschriebenen Datei ruft der Server `DosBufReset` und meldet „ok“ erst,
wenn alles auf der Platte ist; SFTP und SCP prüfen beim Holen ebenso. QEMU mit
`blkdebug` (ein defekter Sektor): von fünf Dateien melden `scp` und `SCP` genau
die beschädigte. Auf dem 386DX/40 kostet das bei 20 Dateien zu 5 KB nichts
Merkliches (7,8 s samt Anmeldung). Ein leeres Disketten- oder CD-Laufwerk
heißt „nicht gefunden“; vorher suchte der Server auf A: endlos.

Startet ein Befehl nicht, nennt der Server seit 01.01.2027 statt „zu wenig
Speicher?“ die Fehlernummer der FAPI (`include/fapi_err.h`, 65533 = kein Platz)
und schreibt sie auch ins Protokoll. In VMware Fusion kam die alte Meldung
einmal beim zweiten Befehl neben einem laufenden; in QEMU (4 und 32 MB, bis zu
drei Befehle zugleich) ließ sie sich nicht nachstellen.

## Offen

- `scp -O` und `scp` vor OpenSSH 9.0 (altes Protokoll) gehen nicht, dafür
  müsste `SCP.EXE` die Gegenseite (`-t`/`-f`) spielen; `sftp` geht immer.
- `ssh -t rechner befehl` meldet immer den Rückgabewert 0; `df` in `sftp`
  gibt es nicht; keine Weiterleitung von Ports oder Agenten.
- Rollt ein Programm in der DOS-Box schnell, fehlen Zeilen dazwischen.
