#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""mkhw.py - Treiberliste tools/treiber.def -> CONFIG.SYS, CONFIG.TXT, HW.LST

Aufruf: mkhw.py treiber.def CONFIG.SYS-Vorlage ausgabeverzeichnis [build.sh]

Die Vorlage ist die CONFIG.SYS des Repositorys mit den Marken
"REM @TREIBER name@"; jede Marke wird durch den Abschnitt name ersetzt,
@VERSION@ durch die Versionsnummer aus der Datei VERSION neben der Vorlage.
Mit build.sh prueft das Skript, dass jeder Treiber dort gebaut wird.
Liegen neben der Vorlage nls/en/config.sys und nls/en/treiber.def,
entstehen daraus ebenso CONFIGEN.SYS und CONFIGEN.TXT (englische
Erklaerungen, docs/MEHRSPRACHIG.md); Treiberzeilen und wirksame Zeilen
muessen dieselben sein, fehlende Uebersetzungen meldet das Skript nur.
Bricht bei jedem Fehler ab (Rueckgabe 1).
"""
import os
import re
import sys

KLASSEN = {"PLATTE", "NETZ", "PROTO", "GRAFIK", "TON", "MAUS", "USB", "VM",
           "BOX", "IFS", "CPU"}
ERKENNUNG = {"AN", "PCI", "ISA", "NETZ", "USB", "HAND", "NOFPU"}
PCI_RE = re.compile(r"^([0-9A-F]{4}:[0-9A-F]{4}|K[0-9A-F]{4}|K[0-9A-F]{6})$")
ZEILE_RE = re.compile(r"^(REM )?(DEVICE|BASEDEV|IFS)=([A-Z0-9_]+\.(SYS|IFS))\b")


def fehler(datei, nr, text):
    sys.stderr.write("mkhw: %s:%d: %s\n" % (datei, nr, text))
    sys.exit(1)


def lesen(pfad):
    """-> Abschnitte {name: [eintrag]}, Treiber in Reihenfolge"""
    absch = {}
    treiber = []
    cur = None          # aktueller Abschnitt (Liste)
    ein = None          # aktueller Eintrag
    namen = set()
    with open(pfad, encoding="latin-1") as f:
        zeilen = f.read().split("\n")
    for nr, z in enumerate(zeilen, 1):
        z = z.rstrip("\r")
        if z.startswith(";") or (not z.strip() and ein is None):
            continue
        if z.startswith("@"):
            t = z[1:].split()
            if not t:
                fehler(pfad, nr, "leere @-Zeile")
            if t[0] == "abschnitt":
                if len(t) != 2:
                    fehler(pfad, nr, "@abschnitt NAME")
                if t[1] in absch:
                    fehler(pfad, nr, "Abschnitt %s doppelt" % t[1])
                cur = absch[t[1]] = []
                ein = None
                continue
            if cur is None:
                fehler(pfad, nr, "@%s vor dem ersten @abschnitt" % t[0])
            if t[0] == "text":
                ein = {"art": "text", "zeilen": [], "nr": nr}
            elif t[0] == "treiber":
                if len(t) not in (4, 5):
                    fehler(pfad, nr, "@treiber DATEI KLASSE ERKENNUNG [PCI]")
                name, kl, erk = t[1].upper(), t[2], t[3]
                if name in namen:
                    fehler(pfad, nr, "%s doppelt" % name)
                if kl not in KLASSEN:
                    fehler(pfad, nr, "Klasse %s unbekannt" % kl)
                if erk not in ERKENNUNG:
                    fehler(pfad, nr, "Erkennung %s unbekannt" % erk)
                pci = t[4].upper().split(",") if len(t) == 5 else []
                for p in pci:
                    if not PCI_RE.match(p):
                        fehler(pfad, nr, "PCI-Kennung %s" % p)
                if erk == "PCI" and not pci:
                    fehler(pfad, nr, "Erkennung PCI ohne Kennungen")
                namen.add(name)
                ein = {"art": "treiber", "name": name, "klasse": kl,
                       "erk": erk, "pci": pci, "zeilen": [], "nr": nr}
                treiber.append(ein)
            else:
                fehler(pfad, nr, "unbekannt: @%s" % t[0])
            cur.append(ein)
            continue
        if ein is None:
            fehler(pfad, nr, "Zeile ausserhalb eines Eintrags")
        if not z.strip():
            ein["leer"] = ein.get("leer", 0) + 1
            continue
        if ein.get("leer"):
            fehler(pfad, nr, "Leerzeile mitten im Eintrag")
        if not z.startswith("REM") and ein["art"] == "text":
            fehler(pfad, nr, "@text darf nur REM-Zeilen haben")
        if len(z) > 127:
            fehler(pfad, nr, "Zeile laenger als 127 Zeichen")
        ein["zeilen"].append(z)
    for e in treiber:
        if not e["zeilen"]:
            fehler(pfad, e["nr"], "%s ohne Zeile" % e["name"])
        m = ZEILE_RE.match(e["zeilen"][-1])
        if not m or m.group(3) != e["name"]:
            fehler(pfad, e["nr"], "letzte Zeile muss DEVICE=/BASEDEV=/IFS=%s sein"
                   % e["name"])
        for z in e["zeilen"][:-1]:
            if not z.startswith("REM"):
                fehler(pfad, e["nr"], "Erklaerung von %s nicht als REM" % e["name"])
        aktiv = m.group(1) is None
        if aktiv != (e["erk"] == "AN"):
            fehler(pfad, e["nr"], "%s: aktive Zeile genau bei Erkennung AN"
                   % e["name"])
        e["zeile"] = e["zeilen"][-1]
    return absch, treiber


# Marken um jeden Treiberteil: SETUP ersetzt, was dazwischen steht, durch
# die gefundenen Treiber (Bloecke aus CONFIG.TXT); alles andere bleibt
ANFANG = "REM @TREIBER %s@ bis @ENDE@ schreibt SETUP /HW neu, alle: \\DOS\\CONFIG.TXT"
ANFANG_EN = "REM @TREIBER %s@ to @ENDE@: written by SETUP /HW, all: \\DOS\\CONFIGEN.TXT"
ENDE = "REM @ENDE@"


def abschnitt_text(eintraege):
    out = []
    for e in eintraege:
        out.extend(e["zeilen"])
        out.extend([""] * e.get("leer", 0))
    while out and not out[-1]:
        out.pop()
    return out


def uebersetzen(absch, pfad):
    """Abschnitte mit den Erklaerungen aus pfad (@abschnitt, @text der
    Reihe nach, @treiber DATEI); ohne Uebersetzung bleibt der Text"""
    tab, name, nr_t, cur = {}, "", 0, None
    with open(pfad, encoding="latin-1") as f:
        zeilen = f.read().split("\n")
    for nr, z in enumerate(zeilen, 1):
        z = z.rstrip("\r")
        if z.startswith(";") or not z.strip():
            continue
        if z.startswith("@"):
            t = z[1:].split()
            if t[0] == "abschnitt" and len(t) == 2:
                name, nr_t, cur = t[1], 0, None
                continue
            if t[0] == "text":
                key = (name, nr_t)
                nr_t += 1
            elif t[0] == "treiber" and len(t) == 2:
                key = t[1].upper()
            else:
                fehler(pfad, nr, "unbekannt: %s" % z)
            if key in tab:
                fehler(pfad, nr, "%s doppelt" % z)
            cur = tab[key] = []
            continue
        if cur is None or not z.startswith("REM") or len(z) > 127 or \
                ZEILE_RE.match(z):
            fehler(pfad, nr, "nur REM-Erklaerungen bis 127 Zeichen: %s" % z)
        cur.append(z)
    neu, offen = {}, []
    for a, ein in absch.items():
        neu[a], n = [], 0
        for e in ein:
            e = dict(e)
            if e["art"] == "text":
                key, rest = (a, n), []
                n += 1
            else:
                key, rest = e["name"], e["zeilen"][-1:]
            t = tab.pop(key, None)
            if t is None or bool(t) != (len(e["zeilen"]) > len(rest)):
                offen.append("%s %d" % key if isinstance(key, tuple) else key)
            else:
                e["zeilen"] = t + rest
            neu[a].append(e)
    if tab:
        fehler(pfad, 0, "nicht in treiber.def: %s"
               % ", ".join(str(k) for k in tab))
    if offen:
        print("  en: Erklaerungen noch deutsch (%s): %s" % (pfad, ", ".join(offen)))
    return neu


def config_sys(vorl, defp, ver, absch, anfang, ziel):
    """Vorlage mit den Treiberabschnitten -> Datei ziel"""
    with open(vorl, encoding="latin-1") as f:
        v = f.read()
    if "@VERSION@" not in v:
        fehler(vorl, 0, "Marke @VERSION@ fehlt")
    v = v.replace("@VERSION@", ver).split("\n")
    out = []
    benutzt = set()
    for nr, z in enumerate(v, 1):
        m = re.match(r"^REM @TREIBER ([A-Z]+)@\s*$", z)
        if not m:
            if re.match(r"^\s*(REM )?(DEVICE|BASEDEV|IFS)=", z, re.I):
                fehler(vorl, nr, "Treiberzeile in der Vorlage - gehoert nach %s"
                       % defp)
            out.append(z)
            continue
        if m.group(1) not in absch:
            fehler(vorl, nr, "Abschnitt %s fehlt in %s" % (m.group(1), defp))
        benutzt.add(m.group(1))
        out.append(anfang % m.group(1))
        out.extend(abschnitt_text(absch[m.group(1)]))
        out.append(ENDE)
    for a in absch:
        if a not in benutzt:
            fehler(vorl, 0, "Marke REM @TREIBER %s@ fehlt" % a)
    cfg = "\n".join(out)
    # mit CR LF: so schreibt sie ein Editor zurueck
    if len(cfg.encode("latin-1")) + len(out) > 16384 - 64:
        fehler(vorl, 0, "CONFIG.SYS groesser als 16 KB (CFG_MAX)")
    with open(ziel, "w", encoding="latin-1", newline="") as f:
        f.write(cfg)
    return [z for z in out if z.strip() and not z.startswith("REM")]


def config_txt(absch, txt, kopf, ziel):
    for a, ein in absch.items():        # Bloecke durch Leerzeilen getrennt
        txt += ["", "REM --- %s ---" % kopf.get(a, a),
                "REM @TREIBER %s@" % a]
        for e in ein:
            txt += e["zeilen"] + [""]
        txt.append(ENDE)
    with open(ziel, "w", encoding="latin-1", newline="") as f:
        f.write("\n".join(txt) + "\n")


def main():
    if len(sys.argv) not in (4, 5):
        sys.stderr.write(__doc__)
        sys.exit(1)
    defp, vorl, aus = sys.argv[1:4]
    absch, treiber = lesen(defp)
    if len(sys.argv) == 5:
        with open(sys.argv[4], encoding="latin-1") as f:
            bs = f.read()
        for e in treiber:
            if (" " + e["name"]) not in bs:
                fehler(defp, e["nr"], "%s wird in build.sh nicht gebaut"
                       % e["name"])
    basis = os.path.dirname(vorl)
    with open(os.path.join(basis, "VERSION"), encoding="latin-1") as f:
        ver = f.readline().strip()

    aktiv = config_sys(vorl, defp, ver, absch, ANFANG, aus + "/CONFIG.SYS")
    config_txt(absch,
               ["REM ========================================",
                "REM CONFIG.TXT - alle Treiber und Dateisystem-Module",
                "REM Zum Einschalten die Zeile ohne REM in die CONFIG.SYS",
                "REM uebernehmen (oder SETUP /HW suchen lassen). Suche der Dateien:",
                "REM Stamm, \\DOS\\SYSTEM, \\DOS",
                "REM ========================================"],
               {"GERAETE": "Geraetetreiber", "IFS": "Dateisysteme"},
               aus + "/CONFIG.TXT")

    en = os.path.join(basis, "nls/en/config.sys")
    en_def = os.path.join(basis, "nls/en/treiber.def")
    if os.path.exists(en) and os.path.exists(en_def):
        absch = uebersetzen(absch, en_def)
        if config_sys(en, defp, ver, absch, ANFANG_EN,
                      aus + "/CONFIGEN.SYS") != aktiv:
            fehler(en, 0, "wirksame Zeilen anders als in %s" % vorl)
        config_txt(absch,
                   ["REM ========================================",
                    "REM CONFIGEN.TXT - all drivers and file system modules",
                    "REM To enable one, copy its line without REM to CONFIG.SYS",
                    "REM (or let SETUP /HW search). Files are searched in:",
                    "REM root, \\DOS\\SYSTEM, \\DOS",
                    "REM ========================================"],
                   {"GERAETE": "Device drivers", "IFS": "File systems"},
                   aus + "/CONFIGEN.TXT")

    hw = ["; HW.LST - von tools/mkhw.py aus tools/treiber.def erzeugt",
          "; Datei Klasse Erkennung [PCI-Kennungen]"]
    for e in treiber:
        z = "%s %s %s" % (e["name"], e["klasse"], e["erk"])
        if e["pci"]:
            z += " " + ",".join(e["pci"])
        hw.append(z)
    with open(aus + "/HW.LST", "w", encoding="latin-1", newline="") as f:
        f.write("\r\n".join(hw) + "\r\n")


if __name__ == "__main__":
    main()
