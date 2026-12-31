#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""precheck.py - passt beim Start von der Setup-CD alles Noetige in den
Vorladebereich (kernel/preload.c)?

Aufruf: precheck.py cd-verzeichnis

Der Kernel laedt CONFIG.SYS, die BASEDEV=-Treiber, ISO9660.IFS und
HPFS.IFS als erste in den Bereich ab 7D000h (PRE_HI). Er reicht bis zur EBDA, bei
600 KB konventionellem Speicher (darunter nimmt preload.c den kleinen
Bereich) sind das 104 KB. Fehlt HPFS.IFS dort, bekommen HPFS-Platten ihren
Buchstaben erst hinter allen FAT-Laufwerken und SETUP richtet auf dem
falschen C: ein (vom Nutzer gemeldet, 17., 21. und 23.12.2026). Alles
Weitere laedt der Kernel notfalls von der CD.
"""
import os
import sys

GRENZE = (600 - 496) * 1024
GRENZE_PCI = (630 - 496) * 1024


def main():
    wurzel = sys.argv[1]
    basis, ifs, pci = [], [], []
    with open(os.path.join(wurzel, "CONFIG.SYS"), "rb") as f:
        for z in f.read().decode("cp437").splitlines():
            wort, gl, wert = z.strip().partition("=")
            wort = wort.strip().upper()
            if gl and wert.strip():
                teile = wert.split()
                if teile[0].upper().startswith("/PCI:"):
                    pci.append(teile[1].upper())
                    continue
                name = teile[0].replace("\\", "/").split("/")[-1].upper()
                if wort == "BASEDEV":
                    basis.append(name)
                elif wort == "IFS":
                    ifs.append(name)
    for n in ("ISO9660.IFS", "HPFS.IFS"):
        if n not in ifs:
            sys.exit("precheck.py: IFS=%s ist in der CONFIG.SYS der Setup-CD nicht aktiv" % n)
    dateien = ["CONFIG.SYS"]
    dateien += ["DOS/SYSTEM/" + n for n in basis + ["ISO9660.IFS", "HPFS.IFS"]]
    summe = sum((os.path.getsize(os.path.join(wurzel, d)) + 15) & ~15 for d in dateien)
    if summe > GRENZE:
        sys.exit("precheck.py: Vorladebereich zu klein fuer den CD-Start: "
                 "%d Byte (CONFIG.SYS, BASEDEV=, ISO9660.IFS, HPFS.IFS), hoechstens %d"
                 % (summe, GRENZE))
    # Zeilen mit /PCI: laedt preload.c nur, wenn die Karte da ist: zwei
    # verschiedene Controller, Rechner mit PCI haben mindestens 630 KB
    pg = sorted((os.path.getsize(os.path.join(wurzel, "DOS/SYSTEM", n)) for n in pci), reverse=True)
    if summe + sum(pg[:2]) + 32 > GRENZE_PCI:
        sys.exit("precheck.py: mit zwei PCI-Controllern %d Byte, hoechstens %d"
                 % (summe + sum(pg[:2]) + 32, GRENZE_PCI))
    print("  Setup-CD: Vorladen %d von %d Byte (bis HPFS.IFS)" % (summe, GRENZE))


main()
