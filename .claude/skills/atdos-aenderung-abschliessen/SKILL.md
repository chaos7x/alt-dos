---
name: "atdos-aenderung-abschliessen"
description: "Use when finishing an approved AT-DOS change: build, test, commit and push to main, update docs and the 5.x backport list."
---

# Änderung an AT-DOS abschließen

Nur nach Freigabe des Projektinhabers am Code ändern. Antworten auf Deutsch.

## Schritte
1. Vor dem Commit `git pull --rebase`, vor dem Push noch einmal; parallele Sitzungen ändern oft dieselben Dateien (z. B. gui/user.c, build.sh).
2. Bauen: main mit `-3 -DCPU386`; 5.x baut dieselbe Quelle mit `-2`. 386-Eigenes nur per `#ifdef CPU386`, NASM-Bootcode (mbr, hdboot, hpfsboot) bleibt `cpu 286`.
3. Testen: QEMU für Logik, 86Box für Hardwarenahes (dann Pflicht vor dem Commit, Skill atdos-86box-pruefung). Dateisysteme mit e2fsck/hpfsck/fsck.exfat gegenprüfen.
4. Commit direkt auf `main` und pushen, keine PRs, kein Force-Push. Ein Commit je Fund, wenn mehrere Fehler behoben werden.
5. Doku: passende Datei in docs/ nachziehen, Verweis aus CLAUDE.md. Neue Funktionen in docs/FUNKTIONEN.md; README nur bei Größerem, in einfachen Worten.
6. Rückport: Eintrag in der Merkliste „Beim nächsten Rückport mitnehmen“ in der CLAUDE.md des Zweigs 5.x, mit laufender Nummer.
7. Platz prüfen: Setup-Disketten sind knapp (Diskette 5 für Dateisystem-Module); Module sind FX 2.

## Nie
- Keine Microsoft-Programme oder -Abbilder und keine anderen fremden Programme/Daten ins Repo oder auf die Disketten (nur zum Testen unter /tmp/claude-0).
- Nichts aus geleakten NT-Quellen.
- Kein 32-Bit-Kernelcode auf main ohne Entscheidung des Projektinhabers.
- exFAT-Schreiben nur hinter EXFAT_RW, nicht in Releases.
