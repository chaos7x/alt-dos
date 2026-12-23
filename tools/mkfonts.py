#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# mkfonts.py: freie Gegenstuecke zu den Core Fonts fuer die Oberflaeche.
#
# Quelle: Liberation 2.1.5 (Red Hat, SIL Open Font License 1.1, Debian-
# Paket fonts-liberation, /usr/share/fonts/truetype/liberation) - in den
# Massen gleich Arial, Times New Roman und Courier New, Texte laufen also
# gleich um. Verkleinert auf die Zeichen der Codepages (Westeuropa,
# Mitteleuropa, Griechisch, Kyrillisch, Rahmen/Symbole von CP437/850),
# Tabellen fuer OpenType-Layout weg (die Oberflaeche liest sie nicht).
#
# Die OFL behaelt den Namen "Liberation" (Reserved Font Name) der
# unveraenderten Fassung vor: veraenderte Fassungen (hier: Teilmenge)
# tragen eigene Namen - "AT Sans", "AT Serif", "AT Mono". Lizenz und
# Copyright bleiben in der Schrift (name 0/13/14) und in fonts/OFL.TXT.
#
# Dazu eine eigene Tabelle "ATwd" mit den Breiten der gehinteten Zeichen
# (Aufbau bei tt_widths in gui/ttf.c): ohne sie muss die Oberflaeche fuer
# die Breiten jedes Zeichen rastern. Gerechnet mit FreeType (Interpreter
# v35, wie gui/ttint.c), nur die ueblichen Groessen SIZES und nur, wo die
# Breite vom gerundeten linearen Wert abweicht - eine volle hdmx-Tabelle
# waere rund 100 KB groesser und passte nicht auf die Disketten.
#
# Aufruf: python3 tools/mkfonts.py [Quellverzeichnis] -> fonts/*.TTF
#         python3 tools/mkfonts.py --breiten   (nur ATwd in fonts/ erneuern)
# (braucht fontTools und freetype-py: pip install fonttools freetype-py).
# Die Ergebnisse liegen im Repository, build.sh braucht das Skript nicht.
import os, struct, sys
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables.DefaultTable import DefaultTable

SRC = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/liberation"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "fonts")

FAMS = [("Sans", "AT Sans", "ATSANS"), ("Serif", "AT Serif", "ATSERIF"),
        ("Mono", "AT Mono", "ATMONO")]
STYLES = [("Regular", "Regular", ""), ("Bold", "Bold", "B"),
          ("Italic", "Italic", "I"), ("BoldItalic", "Bold Italic", "Z")]

UNI = ("U+0020-007E,U+00A0-017F,U+0192,U+0218-021B,U+02C6,U+02C7,"
       "U+02D8-02DD,U+0384-03CE,U+0401-045F,U+0490,U+0491,U+2013-2015,"
       "U+2018-201E,U+2020-2022,U+2026,U+2030,U+2039,U+203A,U+207F,U+20AC,"
       "U+2122,U+2190-2195,U+221A,U+221E,U+2229,U+2248,U+2261,U+2264,U+2265,"
       "U+2302,U+2310,U+2320,U+2321,U+2500-257F,U+2580-25A1,U+25B2,U+25BA,"
       "U+25BC,U+25C4,U+25CB,U+25D8,U+25D9,U+263A-263C,U+2640,U+2642,"
       "U+2660-266B")


def rename(f, fam, sty, ps):
    nt = f["name"]
    keep = []
    for n in nt.names:
        if n.nameID in (16, 17, 18, 21, 22, 25):
            continue                    # bevorzugte Namen: weg
        keep.append(n)
    nt.names = keep
    full = fam if sty == "Regular" else fam + " " + sty
    for n in nt.names:
        if n.nameID == 1:
            n.string = fam
        elif n.nameID == 3:
            n.string = full + "; AT-DOS"
        elif n.nameID == 4:
            n.string = full
        elif n.nameID == 6:
            n.string = ps
        elif n.nameID == 10:
            n.string = ("Teilmenge von Liberation 2.1.5 (SIL OFL 1.1) fuer "
                        "AT-DOS, massgleich mit Arial/Times New Roman/Courier New")


# Punkte je em: 8-28 Punkt bei 96 dpi, 8-11 Punkt bei 300 dpi (Drucker,
# WRITE misst damit) und was Programme sonst verlangen
SIZES = [10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 24, 27, 29, 32,
         33, 37, 38, 42, 46]


def widths(path):
    """Tabelle ATwd in die Schrift schreiben."""
    os.environ["FREETYPE_PROPERTIES"] = "truetype:interpreter-version=35"
    import freetype
    f = TTFont(path, recalcTimestamp=False)
    if "ATwd" in f:
        del f["ATwd"]
    f.save(path)
    face = freetype.Face(path)
    upem = face.units_per_EM
    adv = [f["hmtx"][n][0] for n in f.getGlyphOrder()]
    recs = []
    for ppem in SIZES:
        face.set_pixel_sizes(0, ppem)
        out, skip = bytearray(), 0
        for g, a in enumerate(adv):
            face.load_glyph(g, freetype.FT_LOAD_TARGET_MONO)
            d = (face.glyph.advance.x >> 6) - (a * ppem + upem // 2) // upem
            if not d:
                skip += 1
                continue
            while skip > 63:
                out.append(63 << 2 | 3)
                skip -= 63
            out.append(skip << 2 | (0 if d == -1 else 1 if d == 1 else 2))
            if d not in (-1, 1):
                out.append(d & 0xFF)
            skip = 0
        assert len(out) <= 256
        recs.append((ppem, bytes(out)))
    if not any(d for p, d in recs):
        recs = [(0, b"")]               # Mono: in jeder Groesse linear
    data = struct.pack(">HH", 1, len(recs))
    off = 4 + 6 * len(recs)
    for p, d in recs:
        data += struct.pack(">HHH", p, off, len(d))
        off += len(d)
    t = DefaultTable("ATwd")
    t.data = data + b"".join(d for p, d in recs)
    f["ATwd"] = t
    f.save(path)
    return len(t.data)


def main():
    if sys.argv[1:] == ["--breiten"]:
        for n in sorted(os.listdir(OUT)):
            if n.endswith(".TTF"):
                print(n, "ATwd", widths(os.path.join(OUT, n)))
        return
    os.makedirs(OUT, exist_ok=True)
    opt = subset.Options()
    opt.drop_tables += ["GPOS", "GSUB", "GDEF", "FFTM"]
    opt.name_IDs = ["*"]
    opt.name_languages = ["*"]
    opt.notdef_outline = True
    for src, fam, fn in FAMS:
        for ss, sty, suf in STYLES:
            f = TTFont(os.path.join(SRC, "Liberation%s-%s.ttf" % (src, ss)))
            s = subset.Subsetter(opt)
            s.populate(unicodes=subset.parse_unicodes(UNI))
            s.subset(f)
            rename(f, fam, sty, fam.replace(" ", "") + "-" + ss)
            out = os.path.join(OUT, fn + suf + ".TTF")
            f.save(out)
            widths(out)
            print(out, os.path.getsize(out))


if __name__ == "__main__":
    main()
