---
name: "atdos-386-rueckport-pruefen"
description: "Use when checking AT-DOS code on main for 386-only constructs without an #ifdef CPU386 switch that would block a backport to the 286 line 5.x, and when deciding whether and how to add such a switch."
---

# 386-Code ohne Weiche aufspüren (Rückport nach 5.x)

`main` (6.x) baut für den 386, `5.x` baut dieselbe Quelle für den 286. Dieser Skill sucht Stellen, die nur auf dem 386 laufen, aber keine Weiche haben, und hilft zu entscheiden, ob eine nötig ist. Antworten auf Deutsch. Erst berichten, Code nur nach Freigabe des Projektinhabers ändern.

## Grundsatz (Entscheidung des Projektinhabers, 02.12.2026)
- `#ifdef CPU386` **nur dort, wo der 386 wirklich etwas anderes braucht** (Rechenkerne mit 32-Bit-Registern, `cpu`-Direktive in crt0/Stub). Nicht vorsorglich überall.
- Alles andere wird so geschrieben, dass es mit `-2` genauso übersetzt: dann braucht es keine Weiche.
- Was ohnehin nur auf dem 386 geht (Paging, V86, DOS-Boxen, 32-Bit-TSS, `cpu_486`), kommt nicht nach 5.x und braucht keine Weiche. Es gehört höchstens als „nicht rückportierbar“ in den Bericht.

## Bauschalter (build.sh, vor der Prüfung frisch nachsehen)
- main: `CFLAGS` = `-3 … -DCPU386` (Programme), `KCFLAGS` = `-3 … -DCPU386` (Kernel, die meisten Treiber in `drivers/`, IFS-Module; seit 12.12.2026 mit `CPU386`, vorher ohne; einige Netztreiber wie `wd8003.c` bauen mit `CFLAGS`). GUI (`GCFLAGS`/`GXFLAGS`) bleibt `-2` ohne `CPU386`.
- 5.x: `CFLAGS` = `-2` ohne `CPU386`. Vergleich: `git show origin/5.x:build.sh | grep -n "CFLAGS="`.
- NASM: `apps/crt0.asm` und `stub/scrt.asm` schalten mit `%ifdef CPU386` zwischen `cpu 386` und `cpu 286`. `drivers/dcrt0.asm` ebenso (seit 12.12.2026, build.sh übergibt `-DCPU386`). Bootcode: `boot/mbr.asm`, `hdboot.asm`, `hpfsboot.asm` bleiben `cpu 286`; `fat32boot.asm` ist `cpu 386` (FAT32 gibt es auf dem 286 nicht).
- Weitere Weichen (12.12.2026): `drivers/ide.c` (`outl` für den Busmaster), `kernel/neload.c` (`xc_cr2`, im `#else` 0).
- Bestehende Weichen als Muster: `apps/crypto.c` mit `apps/crypt386.asm`, `apps/sha512.c` mit `apps/sha5386.asm`, `apps/lzma.c`/`flate.c` mit `apps/arc386.asm`. Die Assembler-Datei wird nur auf main gelinkt, im `#else` steht die C-Fassung.

## Wo 386-Code ohne Weiche steckt
1. **Übersetzen mit `-2` scheitert.** Watcom bricht bei Inline-Assembler mit 386-Registern unter `-2` mit `E1156 'Cannot use 386 register with current CPU setting'` ab. Hilfsroutinen wie `__U4M`/`__I4D` sind dagegen **kein** Unterschied: Watcom 16 Bit ruft sie bei `long`-Multiplikation und -Division mit `-2` und `-3` gleichermaßen, sie sind auf beiden Zweigen verboten (`-zl`). Beides mit Open Watcom (Current-build) am 12.12.2026 nachgeprüft.
2. **Inline-Assembler und `#pragma aux`** mit 386-Registern oder -Befehlen: `eax`…`edi`, `fs`, `gs`, `movzx`, `movsx`, `pushad`, `popad`, `shld`, `shrd`, `bt*`, `set*`, `jecxz`, `cdq`, `cwde`, `lfs`, `lgs`, `lss`, Zugriffe auf `cr*`/`dr*`, sowie handkodierte Präfixe `0x66`/`0x67` in `db`-Folgen.
3. **NASM-Dateien** mit `cpu 386` ohne `%ifdef CPU386`, oder ohne `cpu`-Zeile, aber mit den Befehlen und Registern aus Punkt 2.
4. **C-Code, der sich auf 386-Verhalten verlässt**, zum Beispiel FS/GS als freie Segmentregister, 32-Bit-Portzugriffe (`inpd`/`outpd`, PCI CF8h/CFCh) oder Annahmen über den Speicher über 16 MB. Bei Treibern für ISA-Karten, die auch nach 5.x sollen (Merkliste: WD8003, 3C503, 3C509, PCNETISA), genau hinsehen.
5. **`#ifdef CPU386` an der falschen Stelle.** Bis 12.12.2026 setzte `KCFLAGS` `CPU386` nicht (behoben; damals gab es dort keine Weiche, die Abbilder blieben bytegleich). Heute greift eine Weiche nur in GUI-Code (`GCFLAGS`/`GXFLAGS`, `-2`) nie: dort steht immer der `#else`-Zweig im Bau. Nach jeder Änderung an den Schaltern in build.sh nachsehen, ob jeder Bau mit `-3` auch `-DCPU386` hat.

## Vorgehen
1. Frischen Stand holen: `git pull --rebase`, dazu `git fetch origin 5.x`.
2. Umfang festlegen: nur Dateien, die nach 5.x sollen (Merkliste „Beim nächsten Rückport mitnehmen“ in der CLAUDE.md von `5.x`, typisch `apps/`, `gui/`, `ifs/`, einzelne `drivers/`, `boot/`). Kernel-Teile für Paging/V86 weglassen.
3. **Probebau mit 5.x-Schaltern**, je C-Datei in ein Scratch-Verzeichnis unter /tmp:
   `wcc -q -ms -2 -s -zl -zls -zp1 -d0 -ox -wx -we -fo=/tmp/r386/x.o datei.c`
   (nach einem Bau `-i=build` für `atver.h`/`version.h`, für Treiber/IFS `-zu`, für GUI die Schalter von `GCFLAGS`/`GXFLAGS`). Fehlermeldungen notieren. In einer frischen Cloud-Sitzung Open Watcom erst einrichten wie in CLAUDE.md „Bauen und testen“.
4. **NASM-Probe:** die Datei mit `cpu 286` als erster Zeile übersetzen (Kopie in /tmp mit vorangestellter Zeile). NASM meldet jeden Befehl, den der 286 nicht kennt.
5. **Textsuche** für Inline-Assembler und Pragmas, zum Beispiel
   `grep -nE "\b(e[abcd]x|e[sd]i|e[bs]p|fs|gs|movzx|movsx|pushad|popad|shld|shrd|jecxz|cdq|cwde)\b|0x66|0x67" datei.c`.
   Treffer in `#ifdef CPU386`-Blöcken aussortieren.
6. **Bericht** als Tabelle: Datei:Zeile, Art (Inline-ASM, NASM, Verhalten, Weiche wirkungslos), Vorschlag. Nichts ändern ohne Freigabe.

## Wann eine Weiche, wann nicht
- **Keine Weiche**, wenn sich der Code mit `-2` gleichwertig schreiben lässt. Beispiele: `long`-Rechnung durch Schieben oder 16-Bit-Teile ersetzen (die Regel „keine 32-Bit-Division/-Multiplikation“ gilt ohnehin), Inline-ASM auf 16-Bit-Register umstellen.
- **Weiche**, wenn der 386-Weg messbar schneller ist (Rechenkern, enge Schleife) oder der 286 dafür eine ganz andere Technik braucht. Dann:
  - C: `#ifdef CPU386` mit 386-Fassung (oft Aufruf in eine eigene `*386.asm`), `#else` mit gleichwertiger C-Fassung. Beide Zweige testen.
  - NASM: wie `apps/crt0.asm`, `%ifdef CPU386` → `cpu 386`, `%else` → `cpu 286`. Reine 386-Kerne in eine eigene Datei, die build.sh nur auf main linkt.
  - In Kernel-, Treiber- und IFS-Code wirkt `CPU386` seit 12.12.2026 (KCFLAGS). In GUI-Code nicht: dort 286-tauglich schreiben.
  - 486-Befehle nur im Kernel hinter `cpu_486` und immer mit 386-Weg daneben; das betrifft 5.x nicht.
- Jede neue Weiche in `docs/KERNEL.md` (Abschnitt „Programme als 386-Code“) vermerken. Was nach 5.x soll, kommt in die Merkliste von `5.x`.
