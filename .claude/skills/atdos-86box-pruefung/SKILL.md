---
name: "atdos-86box-pruefung"
description: "Use when an AT-DOS change must be checked on emulated real hardware in 86Box (386SX 2 MB, 386DX 4 MB with AHA-154xC, P3B-F)."
---

# Prüfung in 86Box

86Box ist die Referenz und Pflicht vor dem Commit, sobald Hardware im Spiel ist (Treiber, Ports, IRQ/DMA, Zeitverhalten, BIOS-Aufrufe, Start/Bootblöcke, Boxen). Reine Programmlogik reicht in QEMU. Einzelheiten zu Bau und Bedienung: docs/TESTMASCHINEN.md, Konfigurationen in 86box/*.cfg.

## Maschinen
- 386SX/40, 2 MB (`86box/386sx.cfg`, `arb1374`, ET4000/W32i, AHA-154xC): nur noch Rauchtest (starten, FAPI-Programme, Kopieren, CHKDSK, eine Box).
- 386DX/40, 4 MB mit Adaptec AHA-154xC (`86box/386dx.cfg`, `asus386`; lokal `n386` mit NE2000): Untergrenze für 6.x, dort muss alles laufen (auch zwei DOS-Boxen); SCSI-Start, CHS-Weg.
- ASUS P3B-F (Award, `86box/p3bf.cfg`; lokal `p3n` mit 8 MB und AHA-154xC): Obergrenze; große IDE-Platten, LBA über Zylinder 1023, PCI-Karten.
- Der SCAT-286 (`86box/scat-286.cfg`) läuft nur mit dem Zweig `5.x`, nicht mit `6.x`.

## Fallen
- Neue VM ohne nvr-Kopie meldet beim Start einen CMOS-Fehler und wartet auf F1: einmal F1 drücken oder den nvr-Ordner aus einer funktionierenden VM kopieren.
- P3B-F/Award: Testabbild mit CHS-Feldern für 16 Köpfe lässt das BIOS eine andere Übersetzung wählen, INT 13h/42h liefert dann Nullen. Partitionstabellen mit 255/63 anlegen.
- Fehler, die nur am AHA auftreten, gegen QEMU/IDE gegenprüfen, bevor man sie einer Änderung zuschreibt.

## Ablauf
1. Stand des Zweigs bauen (`6.x` bzw. `main` = 7.x), Abbild erzeugen.
2. Auf der passenden Maschine starten, Prüfschritte wie in QEMU.
3. Ergebnis je Maschine im Bericht, im Commit und in der passenden docs/-Datei vermerken (Prüfstufe nennen, nicht „ungeprüft auf echter Hardware“ schreiben).
