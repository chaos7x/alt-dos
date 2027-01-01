#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Baut build/atdos-fd.img (1,44-MB-Diskette): Bootsektor + Kernel + 3 Anwendungen
# Benoetigt: nasm, Open Watcom 2.0 (WATCOM gesetzt, wcc/wlink im PATH)
set -e
cd "$(dirname "$0")"
B=build
mkdir -p $B

# Kernel, Treiber, IFS: 386 (-3) ab AT-DOS 6.0; Programme (6.6) auch.
# Watcom setzt bei -3 kein __386__ - eigenes Makro CPU386 fuer
# 32-Bit-Stellen, ueberall wo mit -3 gebaut wird (seit 12.12.2026 auch
# KCFLAGS: vorher griff ein #ifdef CPU386 in Kernel, Treibern und IFS nie).
# 5.x uebersetzt dieselbe Quelle mit -2 ohne CPU386.
CFLAGS="-q -ms -3 -s -zl -zls -zp1 -d0 -ox -wx -we -DCPU386"
KCFLAGS="-q -ms -3 -s -zl -zls -zp1 -d0 -ox -wx -we -DCPU386"
# exFAT schreibend (EXFAT.IFS, UEXFAT /F) nur mit EXFAT_RW=1: Microsoft-
# Patente laufen bis 2027/2028, Abbilder und Releases bleiben lesend
# (Entscheidung des Nutzers, 11.12.2026, docs/EXFAT-BOOT.md)
XFRW=""
[ "${EXFAT_RW:-0}" = 1 ] && XFRW="-DEXFAT_RW"
LINK="option quiet format raw bin option offset=0 option nodefaultlibs \
      option map order clname CODE clname DATA clname BSS clname ICODE"

# Ende von DGROUP (inkl. BSS) aus der Map-Datei
group_end() {
    python3 -c "import sys
e=0
for l in open(sys.argv[1]):
    f=l.split()
    if len(f)>=5 and f[1]=='BSS' and f[2]=='DGROUP': e=int(f[3],16)+int(f[4],16)
print(e)" "$1"
}

check_size() {   # Datei, Map, Maximum, Name
    end=$(group_end "$2")
    [ "$end" -le "$3" ] || { echo "FEHLER: $4 belegt $end Bytes, erlaubt $3"; exit 1; }
    echo "  $4: $(stat -c %s "$1") Bytes Datei, $end Bytes mit BSS (max. $3)"
}

# Build-Nummer fuer VER (Anzahl der Commits, Kurz-Hash, Datum)
# in der CI die Lauf-Nummer von GitHub (wie auf der Actions-Seite und im
# Release), lokal die Anzahl der Commits mit Zusatz "lokal"
if [ -n "$GITHUB_RUN_NUMBER" ]; then
    BUILDNO=$GITHUB_RUN_NUMBER
else
    BUILDNO="$(git rev-list --count HEAD 2>/dev/null || echo 0) lokal"
fi
BUILDREV=$(git rev-parse --short HEAD 2>/dev/null || echo unbekannt)
git diff --quiet HEAD 2>/dev/null || BUILDREV="$BUILDREV+"
# Versionsnummer zentral in der Datei VERSION (eine Zeile, z. B. 6.6 oder
# 6.5.1): daraus Titel/VER/Bootsektoren (ATDOS_VER), OEM-Name der
# Bootsektoren (ATDOS_OEM, 8 Zeichen) und FAPI_VERSION (Haupt << 8 |
# Neben * 10, 6.6 -> 063Ch; dritte Stelle zaehlt nicht)
ATDOS_VER=$(head -n1 VERSION | tr -d ' \r\n')
case "$ATDOS_VER" in
    [0-9].[0-9]|[0-9].[0-9][0-9]|[0-9].[0-9].[0-9]|[0-9].[0-9][0-9].[0-9]) ;;
    *) echo "FEHLER: VERSION enthaelt '$ATDOS_VER' (erwartet z. B. 6.6)"; exit 1 ;;
esac
VMAJ=${ATDOS_VER%%.*}; VMIN=${ATDOS_VER#*.}; VMIN=${VMIN%%.*}
# Neben * 10 reicht im Byte bis 6.25; Versuche wie 6.99 darueber zaehlen
# selbst (6.99 -> 0663h: nach 6.9 = 90, vor 6.10 = 100)
VFAPI=$((VMIN * 10)); [ $VMIN -le 25 ] || VFAPI=$VMIN
ATDOS_FAPI=$(printf '0x%02X%02X' $VMAJ $VFAPI)
ATDOS_OEM="ATDOS$ATDOS_VER"             # zu lang (6.99): ohne Punkt
[ ${#ATDOS_OEM} -le 8 ] || ATDOS_OEM=$(echo "$ATDOS_OEM" | tr -d .)
ATDOS_OEM=$(printf '%-8.8s' "$ATDOS_OEM")
export ATDOS_VER ATDOS_OEM
cat > $B/atver.h <<VEREOF
/* erzeugt von build.sh aus VERSION */
#define ATDOS_VER   "$ATDOS_VER"
#define ATDOS_OEM   "$ATDOS_OEM"
#define ATDOS_FAPI  $ATDOS_FAPI
VEREOF
cat > $B/atver.inc <<VEREOF
; erzeugt von build.sh aus VERSION
%define ATDOS_VER "$ATDOS_VER"
%define ATDOS_OEM "$ATDOS_OEM"
VEREOF
export NASMENV="-I$B/"          # %include "atver.inc" in allen .asm

# Pruefsumme des Schriftrasterers: GLYPHS.DAT gilt, bis er sich aendert
# (vorher fiel sie mit jedem Bau weg, der erste Word-Start danach war langsam)
TTSUM=$(cat gui/ttf.[ch] gui/ttint.[ch] gui/t1.[ch] gui/gcrt.asm | sha1sum | cut -c1-16)
cat > $B/version.h <<VEREOF
/* erzeugt von build.sh */
#include "atver.h"
#define ATDOS_BUILD "$BUILDNO"
#define ATDOS_REV   "$BUILDREV"
#define ATDOS_DATE  "$(date +%d.%m.%Y)"
#define ATDOS_TTSUM "$TTSUM"
VEREOF

# Native API (docs/NATIVE-API-6X.md): jeder FAPI-Aufruf hat eine Klasse,
# die Subsysteme nennen Kernelaufrufe nur ueber include/natapi.h
python3 tools/nkcheck.py || exit 1
python3 tools/abicheck.py || exit 1      # Konsole, Oberflaeche: festgeschrieben
# SDK/DDK (docs/SDK-DDK.md): Namen, Nummern und Doku der FAPI und der
# DevHlp stimmen ueberein; Strukturen gleich gross bei jeder Packung
python3 tools/sdkcheck.py || exit 1
# FAPI-Referenz: jeder Name mit Eintrag, Beispiele uebersetzbar
python3 tools/refcheck.py $B || exit 1
for z in 1 2 4 8; do
    wcc -q -ms -2 -zl -zls -zp$z -d0 -wx -we -i=$B -fo=$B/groessen.o tests/sdk/groessen.c ||
        { echo "FEHLER: Struktur mit -zp$z anders gross (tests/sdk/groessen.c)"; exit 1; }
done
# jeder Header fuer SDK und DDK laesst sich allein einbinden
sh tests/sdk/header.sh $B || exit 1
rm -f $B/groessen.o

# FX-Dateien baut mkfx.py; die C-Fassung fuer das SDK (tools/mkfx.c) muss
# jedes Mal dieselbe Datei liefern
MKFXC=
if cc -O1 -o $B/mkfx tools/mkfx.c 2>/dev/null; then
    MKFXC=$B/mkfx
else
    echo "Hinweis: kein C-Compiler (cc), tools/mkfx.c nicht verglichen"
fi
mkfx() {
    python3 tools/mkfx.py "$@" || exit 1
    [ -n "$MKFXC" ] || return 0
    MKA=
    for MKO in "$@"; do
        case $MKO in *.exe|*.sys|*.ifs) MKA="$MKA $B/mkfxc.out"; MKZ=$MKO ;; *) MKA="$MKA $MKO" ;; esac
    done
    $MKFXC $MKA >/dev/null && cmp $B/mkfxc.out $MKZ ||
        { echo "FEHLER: mkfx.c und mkfx.py verschieden ($MKZ)"; exit 1; }
}

echo "Bootsektoren"
nasm -f bin boot/boot.asm -o $B/boot.bin
nasm -f bin boot/hdboot.asm -o $B/hdboot.bin
nasm -f bin boot/fat32boot.asm -o $B/fat32boot.bin
nasm -f bin boot/mdosboot.asm -o $B/mdosboot.bin    # MKDOSIMG
nasm -f bin boot/hpfsboot.asm -o $B/hpfsboot.bin    # HPFS-Bootblock (8 KB, 6.6)
nasm -f bin boot/cdboot.asm -o $B/cdboot.bin        # Setup-CD, El Torito (2 KB, 6.6)
nasm -f bin boot/extboot.asm -o $B/extboot.bin      # ext2/3: Bootbereich + Inode 5 (6.6)
nasm -f bin boot/exfatboot.asm -o $B/exfatflat.bin  # exFAT: Sektor 0 + Micro-FSD am Stueck,
nasm -f bin -DPACK boot/exfatboot.asm -o $B/exfatboot.bin  # dann Sektoren 0-8 mit 55AA (6.6)
# Bootcode fuer FORMAT/SYS (UFAT.EXE, SYS.EXE) als C-Feld
python3 - $B/boot.bin $B/hdboot.bin $B/fat32boot.bin $B/mdosboot.bin > $B/bootcode.h <<'PYEOF'
import sys
for name, path, at in (("boot_fd", sys.argv[1], 0), ("boot_hd", sys.argv[2], 0),
                       ("boot_32", sys.argv[3], 0), ("boot_32b", sys.argv[3], 512),
                       ("boot_md", sys.argv[4], 0)):
    d = open(path, "rb").read()[at:at + 512]   # FAT32: zweite Haelfte = Sektor 2
    if name == "boot_fd":
        print("#ifndef BOOTMD                  /* MKDOSIMG nur boot_md */")
    if name == "boot_32":
        print("#endif")
        print("#ifdef BOOT32                   /* nur SYS braucht FAT32 */")
    if name == "boot_md":
        print("#ifdef BOOTMD                   /* nur MKDOSIMG */")
    print("static const unsigned char %s[512] = {" % name)
    for i in range(0, 512, 16):
        print("    " + ", ".join("0x%02X" % b for b in d[i:i+16]) + ",")
    print("};")
    if name in ("boot_32b", "boot_md"):
        print("#endif")
PYEOF
nasm -f bin boot/mbr.asm -o $B/mbr.bin
# GPT-Startcode (6.7); die Offsets der Tabelle stehen in include/gpt.h
sed -n 's/^#define \(G[HEA]_[A-Z]*\) *\([0-9A-Fa-fx]*\).*/\1 equ \2/p' include/gpt.h > $B/gptoff.inc
nasm -f bin boot/gptmbr.asm -o $B/gptmbr.bin || exit 1
# Startcode des MBR (ohne Partitionstabelle) fuer FDISK
python3 - $B/mbr.bin $B/gptmbr.bin > $B/mbrcode.h <<'PYEOF'
import sys
for f, name, n in ((sys.argv[1], "mbr_code", 446), (sys.argv[2], "gpt_code", 440)):
    d = open(f, "rb").read()[:n]
    print("static const unsigned char %s[%d] = {" % (name, n))
    for i in range(0, n, 16):
        print("    " + ", ".join("0x%02X" % b for b in d[i:i+16]) + ",")
    print("};")
PYEOF
nasm -f bin tools/atsys.asm -o $B/atsys.com     # braucht hdboot.bin

echo "Tastaturbelegungen"
python3 tools/mkkbl.py $B

# Watcom liest Hex-Escapes beliebig lang: "\x81ber" ist \x81be -> BEh.
# Hinter \xNN keine weitere Hex-Ziffer (mit " " trennen).
if grep -rnE '\\x[0-9A-Fa-f]{3}' --include=*.c --include=*.h apps gui kernel drivers net ifs stub atdoscm 2>/dev/null; then
    echo "build.sh: Hex-Escape mit folgender Hex-Ziffer (s. oben)"; exit 1
fi

echo "Kernel"
nasm -f obj kernel/start.asm -o $B/start.o
KOBJ="$B/start.o"
# KTEXT2: Kernelteile im zweiten Codesegment (KCODE2, siehe kernel/k2.h)
K2MODS="floppy vgagfx bus pnp mem paging k2misc fat swap apm"
# KTEXT3: DOS-Boxen im dritten Codesegment (KCODE3)
K3MODS="v86"
# KTEXT4: viertes Codesegment (KCODE4), Erreichbarkeit wie KTEXT2 (k2.h)
K4MODS="w16proc loop vio net vdd ufs panic cdra cfgboot biosdisk vesa progkind env oflist klog werr dncache blkmnt"
# KTEXT6: uebriger Code der DOS-Box (KCODE6), mit KTEXT3 nur bei Bedarf im
# Speicher (docs/BOXCODE-BEDARF.md); Erreichbarkeit wie KTEXT4
K6MODS="redir dem dosx boxld boxumb vddbox boxvga"
# KTEXT5: fuenftes Codesegment (KCODE5): IPC und NE-Lader (6.5), wie KTEXT4
K5MODS="sem shrseg npipe ipc7 neload segpg modfs audio joy nbq vmem nls comreg comirq gpt lptreg"
for m in kernel mem floppy fat vio kbd preload vgagfx bus pnp paging v86 redir dem dosx k2misc vesa loop swap blkmnt segpg net vdd ufs sem shrseg w16proc npipe ipc7 panic procfs procsys cdra cfgboot biosdisk env oflist klog werr dncache neload apm modfs audio boxld boxumb progkind vddbox boxvga joy nbq vmem nls comreg comirq gpt lptreg boxcode k2thunk; do
    S=""
    case " $K2MODS " in *" $m "*) S="-nt=KTEXT2" ;; esac
    case " $K3MODS " in *" $m "*) S="-nt=KTEXT3" ;; esac
    case " $K4MODS " in *" $m "*) S="-nt=KTEXT4" ;; esac
    case " $K5MODS " in *" $m "*) S="-nt=KTEXT5" ;; esac
    case " $K6MODS " in *" $m "*) S="-nt=KTEXT6" ;; esac
    # PROCFS: eigene Datei PROCFS.BIN, nur mit SET PROCFS= geladen (cfgboot.c)
    case $m in procfs|procsys) S="-nt=PTEXT" ;; esac
    # kernel.c ohne Einsetzen eigener Funktionen: sonst setzt -ox die Thunks
    # kt_* des Startcodes ein (naher Aufruf ueber die Grenze von ITEXT)
    case " kernel mem paging floppy bus k2misc biosdisk " in *" $m "*) S="$S -oe=0" ;; esac
    wcc $KCFLAGS $S -fo=$B/$m.o kernel/$m.c
    KOBJ="$KOBJ file $B/$m.o"
    # Sprungtabellen (switch) im Startcode: Watcom setzt ihre Offsets relativ
    # zu ITEXT; bis 6.7 begann die Gruppe CGROUPI mit PTEXT, der Sprung ging
    # um dessen Groesse daneben (pnp.c, 09.12.2026). switch dort als Kette.
    if wdis $B/$m.o 2>/dev/null | awk '/^Segment:/{s=$2} s=="ITEXT" && /cs:L\$|DW[ \t]+offset/{f=1} END{exit !f}'; then
        echo "FEHLER: Sprungtabelle im Startcode (ITEXT) von kernel/$m.c - switch dort als if-Kette schreiben"
        exit 1
    fi
done
# Code (CGROUP) und Daten (DGROUP) sind getrennte Segmente: als DOS-EXE
# linken, damit Datenoffsets relativ zu DGROUP sind, dann den Kopf abtrennen
klink() {
wlink option quiet format dos option nodefaultlibs \
      option map order clname CODE clname FAR_DATA clname DATA clname BSS \
      name $B/kernel.exe option map=$B/kernel.map file $KOBJ 2>&1 | grep -v W1014 || true
python3 - $B/kernel.exe $B/kernel.bin $B/kernel.map <<'PYEOF'
import struct, sys, os, zlib
d = bytearray(open(sys.argv[1], 'rb').read())
nrel, hdr, relo = struct.unpack('<H', d[6:8])[0], struct.unpack('<H', d[8:10])[0], \
                  struct.unpack('<H', d[0x18:0x1A])[0]
g = {}
for l in open(sys.argv[3]):
    f = l.split()
    if len(f) == 3 and f[0] in ('CGROUP', 'CGROUP2', 'CGROUP3', 'CGROUP4', 'CGROUP5', 'CGROUP6', 'CGROUPP', 'CGROUPI', 'CGROUPD', 'DGROUP') and ':' in f[1]:
        s, o = f[1].split(':')
        g[f[0]] = (int(s, 16) * 16 + int(o, 16), int(f[2], 16))
code, data = g['CGROUP'][1], g['DGROUP'][1]
c2 = g.get('CGROUP2', ((code + 15) & ~15, 0))
if c2[0] != (code + 15) & ~15:
    sys.exit('FEHLER: CGROUP2 liegt nicht direkt hinter CGROUP')
c3 = g.get('CGROUP3', ((c2[0] + c2[1] + 15) & ~15, 0))
if c3[0] != (c2[0] + c2[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUP3 liegt nicht direkt hinter CGROUP2')
c6 = g.get('CGROUP6', ((c3[0] + c3[1] + 15) & ~15, 0))
if c6[0] != (c3[0] + c3[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUP6 liegt nicht direkt hinter CGROUP3')
cp = g['CGROUPP']
if cp[0] != (c6[0] + c6[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUPP (PROCFS) liegt nicht direkt hinter CGROUP6')
c4 = g.get('CGROUP4', ((cp[0] + cp[1] + 15) & ~15, 0))
if c4[0] != (cp[0] + cp[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUP4 liegt nicht direkt hinter CGROUPP')
c5 = g.get('CGROUP5', ((c4[0] + c4[1] + 15) & ~15, 0))
if c5[0] != (c4[0] + c4[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUP5 liegt nicht direkt hinter CGROUP4')
ci = g.get('CGROUPI', ((c5[0] + c5[1] + 15) & ~15, 0))
if ci[0] != (c5[0] + c5[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUPI (Startcode) liegt nicht direkt hinter CGROUP5')
cd = g.get('CGROUPD', ((ci[0] + ci[1] + 15) & ~15, 0))
if cd[0] != (ci[0] + ci[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUPD (Texte des Startcodes) liegt nicht direkt hinter CGROUPI')
if g['DGROUP'][0] != (cd[0] + cd[1] + 15) & ~15:
    sys.exit('FEHLER: DGROUP liegt nicht direkt hinter dem Code')
# Fernaufrufe zwischen CGROUP und CGROUP2: der Kernel liegt immer bei
# 10000h, also die Segmentwerte gleich als Selektoren eintragen
# (KCODE 08h, KCODE2 6C8h, KCODE3 6D8h, KCODE4 700h, KCODE5 728h, KCODE6 730h, KPROCFS 740h, KCODEI 708h, KIDATA 710h, siehe kern.h); alles andere ist ein Fehler
img = hdr * 16
for i in range(nrel):
    o, s = struct.unpack('<HH', d[relo + 4 * i:relo + 4 * i + 4])
    at = img + s * 16 + o
    v = struct.unpack('<H', d[at:at + 2])[0]
    if v == 0:
        sel = 0x08
    elif v == c2[0] >> 4:
        sel = 0x6C8
    elif v == c3[0] >> 4:
        sel = 0x6D8
    elif v == c4[0] >> 4 and c4[1]:
        sel = 0x700
    elif v == c5[0] >> 4 and c5[1]:
        sel = 0x728
    elif v == c6[0] >> 4 and c6[1]:
        sel = 0x730
    elif v == cp[0] >> 4:
        sel = 0x740
    elif v == ci[0] >> 4 and ci[1]:
        sel = 0x708
    elif v == cd[0] >> 4 and cd[1]:
        sel = 0x710
    else:
        sys.exit('FEHLER: Segment-Relokation auf %04Xh (nur KCODE bis KCODE6 erlaubt)' % v)
    d[at:at + 2] = struct.pack('<H', sel)
# Box-Code (CGROUP3, CGROUP6) aus dem Abbild nehmen: eigene Datei BOXCODE.BIN
# (kernel/boxcode.c struct k3_head: "ATBX", Kennung, Groessen; Sektor 1 KTEXT3,
# dahinter KTEXT6, je auf Sektoren aufgefuellt). Die Kennung steht auch im
# Kernel (k3_id): Pruefsumme ueber beide Teile, Kernel und Datei gehoeren zusammen
cut = c4[0] - c3[0]
body = d[img:]
if body.count(b'K3ID') != 1:
    sys.exit('FEHLER: Marke K3ID (start.asm k3_id) nicht genau einmal im Kernel')
kid = struct.pack('<L', zlib.crc32(body))
at = body.find(b'K3ID')
body[at:at + 4] = kid
sec = lambda b: bytes(b) + bytes(-len(b) % 512)
open(os.path.dirname(sys.argv[2]) + '/boxcode.bin', 'wb').write(
    sec(b'ATBX' + kid + struct.pack('<HH', c3[1], c6[1])) +
    sec(body[c3[0]:c3[0] + c3[1]]) + sec(body[c6[0]:c6[0] + c6[1]]))
# PROCFS (CGROUPP) ebenso: PROCFS.BIN, Kopf "ATPF", Kennung, Groesse, 6 Byte
# frei, dahinter der Code (kernel/cfgboot.c procfs_boot)
open(os.path.dirname(sys.argv[2]) + '/procfs.bin', 'wb').write(
    b'ATPF' + kid + struct.pack('<H', cp[1]) + bytes(6) + body[cp[0]:cp[0] + cp[1]])
body = body[:c3[0]] + body[c4[0]:]
open(sys.argv[2], 'wb').write(body)
if code > 65520:
    sys.exit('FEHLER: erstes Kernel-Codesegment %d Bytes ueber 65520 (start.asm rundet auf 16)' % code)
if code > 65536 or c2[1] > 65536 or c3[1] > 65536 or c4[1] > 65536 or c5[1] > 65536 or c6[1] > 65536 or ci[1] > 65536 or data > 65536:
    sys.exit('FEHLER: Kernel-Code %d/%d/%d/%d/%d oder -Daten %d Bytes ueber 64 KB' % (code, c2[1], c3[1], c4[1], c5[1], data))
# Stapelfenster (6.5 Stufe 5): erste ganze Seite hinter DGROUP, im selben
# 64-KB-Segment wie DS (kernel.c kstk_off)
dlin = 0x10000 + g['DGROUP'][0] - cut
koff = ((dlin + data + 4095) & ~4095) - dlin
if koff + 4096 > 65536:
    if os.environ.get('KSTK_SOFT'):             # Auffuellen von IDATA folgt
        print('  Stapelfenster passt noch nicht hinter DGROUP - IDATA wird aufgefuellt')
    else:
        sys.exit('FEHLER: Stapelfenster passt nicht hinter DGROUP (%d Bytes Daten, Fenster bei %d) - NTASK kleiner oder Daten aus DGROUP' % (data, koff))
print('  kernel: %d Bytes Datei, Code %d + %d + %d + %d Bytes, Box-Code %d + %d, PROCFS %d Bytes, Start %d + %d Bytes, Daten %d Bytes mit BSS (je max. 65536), %d Fernaufrufe'
      % (len(body), code, c2[1], c4[1], c5[1], c3[1], c6[1], cp[1], ci[1], cd[1], data, nrel))
PYEOF
}
export KSTK_SOFT=1                      # Pruefung des Stapelfensters erst am Ende
klink || exit 1
# Spruenge ueber die 64-KB-Grenze (tools/wrapcheck.py): QEMU 8.2 kuerzt den
# IP dabei nicht, wenn das ungekuerzte Ziel auf derselben Seite liegt - dann
# KTEXT4 bzw. KTEXT5 durch Auffuellen der Gruppe davor verschieben (KTEXT3
# liegt immer auf einer Seitengrenze, dort kommt es nicht vor)
K3OBJ=$(for m in $K3MODS; do echo -n "$B/$m.o,"; done)
K4OBJ=$(for m in $K4MODS; do echo -n "$B/$m.o,"; done)
K5OBJ=$(for m in $K5MODS; do echo -n "$B/$m.o,"; done)
K2OBJ=$(for m in $K2MODS; do echo -n "$B/$m.o,"; done)
KPAD2=0; KPAD4=0
for pass in 1 2 3 4 5; do
    W=$(python3 tools/wrapcheck.py $B/kernel.map CGROUP3=${K3OBJ%,} CGROUP4=${K4OBJ%,} CGROUP5=${K5OBJ%,} CGROUP2=${K2OBJ%,}) || exit 1
    set -- $W
    [ "${11}" = 0 ] || { echo "FEHLER: KTEXT2 hat Spruenge ueber 64 KB, die QEMU 8.2 falsch ausfuehrt (tools/wrapcheck.py)"; exit 1; }
    [ "$2" = 0 ] || { echo "FEHLER: KTEXT3 hat Spruenge ueber 64 KB auf derselben Seite (tools/wrapcheck.py)"; exit 1; }
    [ "$5" = 0 ] && [ "$8" = 0 ] && break
    [ $pass = 5 ] && { echo "FEHLER: wrapcheck findet keine Lage"; exit 1; }
    [ "$5" -ge 4096 ] || [ "$8" -ge 4096 ] && { echo "FEHLER: wrapcheck findet keine Lage"; exit 1; }
    KPAD2=$((KPAD2 + $5)); KPAD4=$((KPAD4 + $8))
    nasm -f obj -DKPAD2=$KPAD2 -DKPAD4=$KPAD4 kernel/start.asm -o $B/start.o
    echo "  Spruenge ueber 64 KB (QEMU 8.2): KTEXT2 +$KPAD2, KTEXT4 +$KPAD4 Byte"
    klink || exit 1
done
# Box-Code (KTEXT3, KTEXT6) nur bei Bedarf im Speicher (docs/BOXCODE-BEDARF.md):
# Aufrufe von aussen nur ueber die Weichen in boxcode.c bzw. Box-Wege
python3 tools/k3check.py $B/kernel.exe $B/kernel.map || exit 1
if grep -n "KCODE[36]:" kernel/start.asm | grep -v "KCODE3:v86_exc_"; then
    echo "FEHLER: start.asm ruft den Box-Code direkt - nur ueber boxcode.c (k3_*)"; exit 1
fi
# Seitengrenze hinter den Starttexten (docs/INIT-SEGMENT.md): kinit_done gibt
# nur ganze Seiten frei, der Rest der letzten Seite teilt sie mit DGROUP.
# Ist dieser Rest groesser als das Auffuellen bis zur Grenze, IDATA bis dorthin
# auffuellen (DGROUP rueckt nach) - es wird mehr frei, als die Datei waechst
IPAD=$(python3 - $B/kernel.map <<'PYEOF'
import sys
e = data = None
box = {}
for l in open(sys.argv[1]):
    f = l.split()
    if len(f) == 3 and f[0] == 'CGROUPD' and ':' in f[1]:
        s, o = f[1].split(':')
        e = 0x10000 + int(s, 16) * 16 + int(o, 16) + int(f[2], 16)
    if len(f) == 3 and f[0] in ('CGROUP3', 'CGROUP4') and ':' in f[1]:
        s, o = f[1].split(':')
        box[f[0]] = int(s, 16) * 16 + int(o, 16)
    if len(f) == 3 and f[0] == 'DGROUP' and ':' in f[1]:
        data = int(f[2], 16)
e -= box['CGROUP4'] - box['CGROUP3']           # BOXCODE.BIN
r = e & 4095
pad = 4096 - r if r > 2048 else 0
# Stapelfenster (erste ganze Seite hinter DGROUP) muss ins 64-KB-Segment
# von DS passen - sonst bis zur Seitengrenze auffuellen (DGROUP beginnt
# dann auf einer Seite)
def fits(p):
    dl = ((e + p + 15) & ~15)
    return ((dl + data + 4095) & ~4095) - dl + 4096 <= 65536
# Das Auffuellen darf das Kernelende nicht ueber PRE_HI schieben (Pruefung
# unten): dann lieber die halbe Seite nicht freigeben
if pad and fits(0) and ((e + pad + 15) & ~15) + data + 8192 > 0x79000:
    pad = 0
if not fits(pad) and r and fits(4096 - r):
    pad = 4096 - r
print(pad)
PYEOF
)
if [ "${IPAD:-0}" -gt 0 ]; then
    nasm -f obj -DKPAD2=$KPAD2 -DKPAD4=$KPAD4 -DIDATA_PAD=$IPAD kernel/start.asm -o $B/start.o
    echo "  Starttexte bis zur Seitengrenze aufgefuellt: $IPAD Byte"
fi
unset KSTK_SOFT
klink || exit 1
# der Diskettenbootsektor laedt 160 Sektoren; BSS dahinter nullt der Kernel selbst
# der Diskettenbootsektor laedt nach Dateigroesse ab 1000:0000; Platz bis
# 79000h (darueber Real-Mode-Reste, ab 9FC00h das EBDA)
# Startcode (ITEXT): nur aus Startcode gerufen, fern ueber Segmentgrenzen
python3 tools/initcheck.py -q --roots kmain_,gdt_build_,preload_ --seg ITEXT $B/start.o \
    $(for m in kernel mem floppy fat vio kbd preload vgagfx bus pnp paging v86 redir dem k2misc vesa loop swap blkmnt segpg net vdd ufs sem shrseg w16proc npipe ipc7 panic procfs procsys cdra cfgboot biosdisk klog werr neload apm modfs audio boxld boxumb progkind vddbox boxvga joy nbq vmem boxcode k2thunk; do echo $B/$m.o; done) || exit 1
# Uebersetzte Kerneltexte (nls/*/kernel_*.po, docs/MEHRSPRACHIG.md)
python3 tools/nls.py kernel $B $(ls nls | paste -sd,) || exit 1
[ $(stat -c %s $B/kernel.bin) -le 425984 ] || { echo "FEHLER: ATDOS.SYS groesser als 416 KB"; exit 1; }
# ab 79000h liegen die vorgeladenen Treiber (PRE_HI in kernel/kern.h): Kernel
# samt BSS, Auffuellung und Stapelfenster (2 Seiten) muessen darunter enden
# (Segmente von CGROUP3 bis CGROUP4: Box-Code, nicht im Abbild)
awk 'NF == 3 && $1 ~ /^(CGROUP3|CGROUP4|DGROUP)$/ { split($2, a, ":"); s = s " " a[1]; if ($1 == "DGROUP") g = $3 } END { print s, g }' $B/kernel.map | {
    read s3 s4 seg gr
    e=$((0x10000 + (0x$seg - 0x$s4 + 0x$s3) * 16 + 0x$gr + 8192))
    [ $e -le $((0x79000)) ] || { echo "FEHLER: Kernel endet bei $e, ab 79000h (PRE_HI) liegen die vorgeladenen Treiber"; exit 1; }
    echo "  Kernel bis $((e / 1024)) KB, Vorladebereich ab 484 KB"
} || exit 1

echo "Anwendungen"
nasm -f obj -DCPU386 apps/crt0.asm -o $B/crt0.o
# Programme (FX-Version 2): Code und Daten getrennt, als DOS-EXE gelinkt
# wie der Kernel (gruppenrelative Offsets), mkfx.py nimmt den Kopf ab
ALINK="option quiet format dos option nodefaultlibs \
      option map order clname CODE clname BEGDATA clname DATA clname BSS"
# Werkzeuge mit gemeinsamer Hilfsbibliothek (apps/util.c)
ARCAPPS="gzip gunzip tar zip unzip"
BZAPPS="bzip2 bunzip2 bzcat"                  # bzip2-Format (bz2.c, bz2enc.c)
LZHAPPS="unarj unzoo unlha lha arj zoo"        # ARJ/ZOO/LHA (lzh.c, lzhenc.c)
ACCAPPS="pifedit charmap sol reversi winmine terminal calendar recorder write popup"              # Zubehoer mit acc.o
HELPAPPS="pifedit progman winfile notepad clock calc sysinfo control taskmgr printman winhelp regedit charmap sol reversi winmine terminal calendar recorder write soundrec cdplayer player ctlmidi ctlawe ctlcodec diskman devmgr cfgedit popup clipbrd"      # mit Hilfe (guihelp.o)
GUIAPPS="gtest fapi32w progman winfile notepad clock calc sysinfo conhost control colors taskmgr printman winhelp regedit pifedit charmap sol reversi winmine terminal calendar recorder write soundrec cdplayer player atsaver ctlsys ctldesk ctlmidi ctlawe ctlcodec diskman devmgr cfgedit popup clipbrd cliptest"        # Programme der Oberflaeche (atgui.o, mkfx --gui)
XZAPPS="xz unxz xzcat"                          # xz-Format (lzma.c, lzmaenc.c)
TXTAPPS="split cmp paste comm nl fold tac column stat watch file iconv"  # kleine Textwerkzeuge (targ.h)
UTILAPPS="fapi32s thumb $ARCAPPS $BZAPPS $XZAPPS $TXTAPPS w16proc lspci newhw dd tcpdump $LZHAPPS cliptest 7zdec 7za attrib move deltree tree label choice sort fc xcopy format sys edit mode mousetst graphics fputest fpt busy joytest fdisk cfdisk diskcopy subst join ansi fm diskcomp comp replace expand compress cut head tail wc uniq tr cat strings md5sum sha1sum hexdump xxd dmesg fragtest swptest semtest shrtest nptest thrtest ipctest os2ntest nbftest $GUIAPPS play codecs mixer undel ugrow scandisk msd print at backup restore defrag setver vesa vdemo taskman convert aweload eject cdplay devload loop packdisk setup addons ping ipconfig nslookup dig nc netstat firewall mkdosimg wget ftp lpr telnet sntp netbios smbcli net kinit klist kdestroy ssh sftp scp sshkey domjoin logon gpupdate hostname net1 sshd sshsrv sshuser sshdom ps kill pstree top diff patch tracert arp route whois curl where du df touch tee xargs seq sleep share timeout uptime free lsof power uname base64 sha256sum sed hexedit corefont regsrv reg qemuga vmtools"
wcc $CFLAGS -fo=$B/util.o apps/util.c
wcc $CFLAGS -DCOPY_GROSS -fo=$B/utilgr.o apps/util.c     # copy_file in 16-KB-Stuecken
# Programme der Oberflaeche: eigene Schnittstelle zu GUI.EXE (docs/GUI-NATIV.md)
python3 tools/mknative.py gui/native.txt gui $B
wcc $CFLAGS -fo=$B/atgui.o apps/atgui.c
wcc $CFLAGS -fo=$B/guiclip.o apps/guiclip.c    # Zwischenablage, nur wo gebraucht (clipbrd ...)
wcc $CFLAGS -fo=$B/guivid.o apps/guivid.c      # Filme (docs/MEDIEN.md)
wcc $CFLAGS -fo=$B/guifont.o apps/guifont.c    # Schriftliste, Schriftdialog (charmap, write)
wcc $CFLAGS -fo=$B/guihelp.o apps/guihelp.c    # Hilfe: F1, Menue "Inhalt" (HELPAPPS)
wcc $CFLAGS -fo=$B/guijrn.o apps/guijrn.c      # Eingaben aufzeichnen/abspielen (recorder)
wcc $CFLAGS -fo=$B/wterm.o apps/wterm.c        # SSH/TELNET hinter dem Fenster von TERMINAL
wcc $CFLAGS -fo=$B/acc.o apps/acc.c            # Zubehoer: Datum, Drucken
nasm -f obj apps/codthk.asm -o $B/codthk.o
nasm -f obj apps/f32thk.asm -o $B/f32thk.o
wcc $CFLAGS -fo=$B/f32dsp.o apps/f32dsp.c    # Fenster der FAPI32-Programme (FAPI32W)
wcc $CFLAGS -fo=$B/codblk.o apps/codblk.c
wcc $CFLAGS -fo=$B/codstr.o apps/codstr.c
wcc $CFLAGS -fo=$B/codreg.o apps/codreg.c
wcc $CFLAGS -fo=$B/medlib.o apps/medlib.c      # Medien-Bibliothek (docs/MEDIEN.md)
wcc $CFLAGS -fo=$B/medmidi.o apps/medmidi.c    # ... MIDI-Dateien
wcc $CFLAGS -fo=$B/medcd.o apps/medcd.c        # ... Audio-CD
wcc $CFLAGS -fo=$B/codedit.o apps/codedit.c
sh codec/build.sh
nasm -f obj sdk/lmath.asm -o $B/lmath.o        # long * und / fuer das Zubehoer
wcc $CFLAGS -fo=$B/flate.o apps/flate.c      # Deflate, CRC-32 (Packprogramme)
wcc $CFLAGS -fo=$B/arcutil.o apps/arcutil.c
wcc $CFLAGS -os -fo=$B/arcutils.o apps/arcutil.c   # klein, fuer SMBCLI (Ladegrenze)
wcc $CFLAGS -fo=$B/flist.o apps/flist.c
wcc $CFLAGS -fo=$B/bz2.o apps/bz2.c          # bzip2 entpacken, packen
wcc $CFLAGS -fo=$B/bz2enc.o apps/bz2enc.c
wcc $CFLAGS -dbz_work=fl_win -fo=$B/bz2tar.o apps/bz2.c          # TAR -j: Arbeits-
wcc $CFLAGS -dbz_work=fl_win -fo=$B/bz2enctar.o apps/bz2enc.c    # bereich = Fenster von flate.c
nasm -f obj apps/bz386.asm -o $B/bz386.o     # Rechenkerne dazu
nasm -f obj apps/bzenc386.asm -o $B/bzenc386.o
wcc $CFLAGS -os -fo=$B/tz.o apps/tz.c
wcc $CFLAGS -fo=$B/crypto.o apps/crypto.c      # SHA-256, AES-GCM, X25519 (TLS)
nasm -f obj apps/fpt.asm -o $B/fpt.o
nasm -f obj apps/sha1386.asm -o $B/sha1386.o   # 6.9: SHA-1 (Kerberos)
wcc $CFLAGS -DNO_PK -fo=$B/cryptos.o apps/crypto.c     # ohne X25519 und RSA
wcc $CFLAGS -DNO_PK -DGCM_BULK -fo=$B/cryptog.o apps/crypto.c  # ebenso fuer SMBCLI (Ladegrenze): GCM in ganzen Puffern
nasm -f obj -DNO_PK apps/crypt386.asm -o $B/crypt38s.o
nasm -f obj -DNO_PK -DGCM_BULK apps/crypt386.asm -o $B/crypt38g.o
nasm -f obj apps/crypt386.asm -o $B/crypt386.o  # 6.6: Rechenkerne mit 32-Bit-Registern
nasm -f obj apps/arc386.asm -o $B/arc386.o      # 6.6: CRC-32, LZMA-Bit (Packprogramme)
nasm -f obj apps/sha5386.asm -o $B/sha5386.o    # 6.6: SHA-384/512-Block (zu sha512.o)
wcc $CFLAGS -fo=$B/tls.o apps/tls.c            # TLS-1.2-Client (WGET)
wcc $CFLAGS -fo=$B/pki.o apps/pki.c            # X.509, RSA, ECDSA
wcc $CFLAGS -fo=$B/sha512.o apps/sha512.c      # SHA-384/512 (pki, ed25519, SMB 3.1.1)
wcc $CFLAGS -fo=$B/smb3c.o apps/smb3c.c        # AES-CMAC/CCM, KDF (SMB 3)
wcc $CFLAGS -fo=$B/rnd.o apps/rnd.c            # Zufall (FAPI_RANDOM gehasht)
python3 tools/mkblow.py > $B/blowpi.inc       # Blowfish: Nachkommastellen von Pi
nasm -f obj -I$B/ apps/blow386.asm -o $B/blow386.o      # 6.9: bcrypt (keyfile.c)
wcc $CFLAGS -fo=$B/keyfile.o apps/keyfile.c    # Schluesseldateien (SSHKEY, SSH, SFTP, SCP)
wcc $CFLAGS -fo=$B/ssh.o apps/ssh.c            # SSH-2-Client (SSH, SFTP, SCP)
wcc $CFLAGS -fo=$B/sftpc.o apps/sftpc.c        # SFTP-Kunde (SFTP, SCP)
# SSH-Server (6.9, docs/SSH-SERVER.md): dieselben Quellen mit der Gegenseite
wcc $CFLAGS -DED_SIGN -fo=$B/ed25519s.o apps/ed25519.c    # Ed25519 pruefen und unterschreiben
wcc $CFLAGS -DSSH_SERVER -fo=$B/sshs.o apps/ssh.c
wcc $CFLAGS -DUTIL_KLEIN -fo=$B/utilk.o apps/util.c      # ohne copy_file, walk_tree
for t in sshcfg sshpw sshcs sftpsrv sshpty; do wcc $CFLAGS -fo=$B/$t.o apps/$t.c; done
wcc $CFLAGS -os -fo=$B/krbcrypt.o apps/krbcrypt.c  # SHA-1, PBKDF2, AES-CTS (Kerberos)
wcc $CFLAGS -os -fo=$B/krb5.o apps/krb5.c          # Kerberos v5 (KINIT, SMBCLI)
wcc $CFLAGS -fo=$B/utf.o apps/utf.c            # UTF-8 <-> CP437 (Kerberos, LDAP)
wcc $CFLAGS -fo=$B/ldapc.o apps/ldapc.c        # LDAP-Client (DOMJOIN, LOGON)
wcc $CFLAGS -fo=$B/krbhost.o apps/krbhost.c    # KDC pruefen (LOGON, SSHDOM)
wcc $CFLAGS -fo=$B/partlib.o apps/partlib.c  # Partitionstabellen (FDISK, CFDISK)
wcc $CFLAGS -fo=$B/gptlib.o apps/gptlib.c  # GPT (partlib, SETUP, Formatierer)
wcc $CFLAGS -fo=$B/mnt.o apps/mnt.c            # eingehaengte Laufwerke erkennen (Loeschen, Verschieben)
wcc $CFLAGS -fo=$B/partplan.o apps/partplan.c  # Aufteilung im Speicher (CFDISK, DISKMAN)
wcc $CFLAGS -fo=$B/lzh.o apps/lzh.c          # LH5-Familie, lh1, ARJ, ZOO-LZW
wcc $CFLAGS -fo=$B/lzhenc.o apps/lzhenc.c    # Packer LH5-Familie (LHA, ARJ)
wcc $CFLAGS -fo=$B/lzma.o apps/lzma.c        # LZMA/LZMA2, Delta (7ZDEC)
wcc $CFLAGS -fo=$B/bcj.o apps/bcj.c          # BCJ x86 (7ZDEC, 7ZA)
wcc $CFLAGS -fo=$B/lzmaenc.o apps/lzmaenc.c  # LZMA-Packer (7ZA)
wcc $CFLAGS -DLME_SHARE -fo=$B/lzmaencx.o apps/lzmaenc.c  # dasselbe, Tabellen in denen von lzma.o (XZ)
wcc $CFLAGS -fo=$B/lzx.o apps/lzx.c          # LZX (Cabinet, COREFONT)
wcc $CFLAGS -fo=$B/regcli.o apps/regcli.c    # Registrierung: Kunde von REGSRV
wcc $CFLAGS -DRC_SEGDS -DRC_NO_OEM -fo=$B/regcli_s.o apps/regcli.c  # dasselbe, Puffer in eigenem Segment
wcc $CFLAGS -fo=$B/pif.o apps/pif.c          # PIF-Dateien (PIFEDIT, CONHOST, CMD)
wcc $CFLAGS -fo=$B/polcli.o apps/polcli.c    # Richtlinien lesen (CMD, TASKMAN, TASKMGR, SNTP)
wcc $CFLAGS -fo=$B/awebank.o apps/awebank.c  # Klangbank der AWE32/64 (AWELOAD, CTLAWE)
wcc $CFLAGS -fo=$B/mixini.o apps/mixini.c    # Lautstaerken merken (MIXER, CONTROL)
wcc $CFLAGS -fo=$B/hlpfile.o apps/hlpfile.c  # Hilfedateien lesen (WINHELP)
wcc $CFLAGS -fo=$B/nbapi.o apps/nbapi.c      # NetBios* wie LAN Manager (NBFTEST, docs/NETBIOS-BOX.md)
wcc $CFLAGS -fo=$B/regedit_g.o apps/regedit_g.c  # REGEDIT in der Oberflaeche (docs/REGEDIT.md)
mkdir -p $B/icons                           # frischer Baum (CI)
python3 tools/mkcards.py $B/icons/cards.h     # Karten (SOL)
python3 tools/mkmines.py osfree/winmine/rc $B/icons/mines.h     # Bilder (WINMINE)
wcc $CFLAGS -fo=$B/othello.o apps/othello.c  # Rechner von REVERSI
python3 tools/mkicons.py $B/icons            # Symbole (icons_of), devicons.h
for t in cmd keyb a b c mem more find grep less chkdsk ufat ufat32 uhpfs uexfat uext uextcv cmdhelp $UTILAPPS; do
    U=""
    case " $UTILAPPS " in *" $t "*) U="file $B/util.o" ;; esac
    case $t in xcopy|move|fm|winfile) U="file $B/utilgr.o" ;; esac
    case " $ARCAPPS " in *" $t "*) U="$U file $B/flate.o file $B/arcutil.o file $B/arc386.o" ;; esac
    case " $BZAPPS " in *" $t "*) U="$U file $B/bz2.o file $B/bz386.o file $B/arcutil.o" ;; esac
    [ $t = tar ] && U="$U file $B/bz2tar.o file $B/bz2enctar.o file $B/bz386.o file $B/bzenc386.o"
    [ $t = bzip2 ] && U="$U file $B/bz2enc.o file $B/bzenc386.o"
    case " $GUIAPPS " in *" $t "*) U="$U file $B/atgui.o" ;; esac
    case " $LZHAPPS " in *" $t "*) U="$U file $B/lzh.o file $B/arcutil.o file $B/arc386.o" ;; esac
    case " lha arj zoo " in *" $t "*) U="$U file $B/lzhenc.o" ;; esac
    [ $t = 7zdec ] && U="$U file $B/lzma.o file $B/bcj.o file $B/arcutil.o file $B/arc386.o"   # 7z (lzma.c)
    case " $XZAPPS " in *" $t "*) U="$U file $B/lzma.o file $B/bcj.o file $B/arcutil.o file $B/arc386.o file $B/crypto.o file $B/crypt386.o" ;; esac
    [ $t = xz ] && U="$U file $B/lzmaencx.o"
    case " fdisk cfdisk diskman " in *" $t "*) U="$U file $B/partlib.o file $B/gptlib.o" ;; esac   # Partitionstabellen
    case " fm deltree winfile packdisk " in *" $t "*) U="$U file $B/mnt.o" ;; esac
    case " cfdisk diskman " in *" $t "*) U="$U file $B/partplan.o" ;; esac
    case " ufat32 uhpfs uext uextcv setup " in *" $t "*) U="$U file $B/gptlib.o" ;; esac   # Typ in der GPT
    [ $t = fpt ] && U="$U file $B/fpt.o"      # x87-Prueffolge (EMU387)
    [ $t = stat ] && U="$U file $B/arcutil.o"
    case " gzip gunzip $BZAPPS $XZAPPS compress " in *" $t "*) U="$U file $B/flist.o" ;; esac
    [ $t = sntp ] && U="$U file $B/tz.o file $B/arcutil.o"
    [ $t = net ] && U="$U file $B/tz.o file $B/arcutil.o"
    [ $t = net1 ] && U="$U file $B/tz.o"
    [ $t = vmtools ] && U="$U file $B/tz.o file $B/arcutil.o file $B/utf.o"   # VMware (docs/VMWARE.md)
    [ $t = qemuga ] && U="$U file $B/tz.o file $B/arcutil.o"
    [ $t = tcpdump ] && U="$U file $B/tz.o file $B/arcutil.o"
    [ $t = uextcv ] && U="$U file $B/tz.o"   # TZ fuer FAT -> ext
    [ $t = wget -o $t = curl ] && U="$U file $B/tls.o file $B/pki.o file $B/sha512.o file $B/sha5386.o file $B/rnd.o file $B/crypto.o file $B/crypt386.o"
    case " ssh sftp scp " in *" $t "*) U="$U file $B/ssh.o file $B/ed25519s.o file $B/keyfile.o file $B/blow386.o file $B/pki.o file $B/sha512.o file $B/sha5386.o file $B/rnd.o file $B/crypto.o file $B/crypt386.o" ;; esac
    case " sftp scp " in *" $t "*) U="$U file $B/sftpc.o" ;; esac
    [ $t = sshkey ] && U="$U file $B/ed25519s.o file $B/keyfile.o file $B/blow386.o file $B/sha512.o file $B/sha5386.o file $B/rnd.o file $B/crypto.o file $B/crypt386.o"
    [ $t = sshuser ] && U="$U file $B/sshcs.o file $B/sshcfg.o file $B/sshpw.o file $B/ed25519s.o file $B/sha512.o file $B/sha5386.o file $B/rnd.o file $B/crypto.o file $B/crypt386.o"
    [ $t = sshd ] && U="$U file $B/sshcfg.o"
    [ $t = sshsrv ] && U="file $B/utilk.o file $B/sshs.o file $B/sshcfg.o file $B/sshpw.o file $B/sftpsrv.o file $B/sshpty.o file $B/sshcs.o file $B/ed25519s.o file $B/pki.o file $B/sha512.o file $B/sha5386.o file $B/rnd.o file $B/crypto.o file $B/crypt386.o file $B/arcutil.o file $B/tz.o"
    case " ssh telnet " in *" $t "*) U="$U file $B/wterm.o" ;; esac
    [ $t = smbcli ] && U="$U file $B/smb3c.o file $B/sha512.o file $B/sha5386.o file $B/krb5.o file $B/krbcrypt.o file $B/utf.o file $B/sha1386.o file $B/rnd.o file $B/cryptog.o file $B/crypt38g.o file $B/arcutils.o file $B/tz.o"
    case " domjoin logon net1 gpupdate sshdom " in *" $t "*) U="$U file $B/ldapc.o" ;; esac
    case " logon sshdom " in *" $t "*) U="$U file $B/krbhost.o" ;; esac
    [ $t = sshdom ] && U="$U file $B/sshcfg.o"
    case " kinit klist kdestroy domjoin logon net1 gpupdate sshdom " in *" $t "*) U="$U file $B/krb5.o file $B/krbcrypt.o file $B/utf.o file $B/sha1386.o file $B/rnd.o file $B/crypto.o file $B/crypt386.o file $B/arcutil.o" ;; esac
    case " sha256sum atsaver ctldesk " in *" $t "*) U="$U file $B/cryptos.o file $B/crypt38s.o" ;; esac
    [ $t = corefont ] && U="$U file $B/crypto.o file $B/crypt386.o file $B/lzx.o"
    case " reg hostname firewall regedit " in *" $t "*) U="$U file $B/regcli.o" ;; esac
    [ $t = regedit ] && U="$U file $B/regedit_g.o"    # Fenster (Stufe 3)
    [ $t = gpupdate ] && U="$U file $B/regcli_s.o"   # Puffer im eigenen Segment (DGROUP voll)
    case " cmd taskman taskmgr sntp " in *" $t "*) U="$U file $B/polcli.o" ;; esac
    case " cmd conhost pifedit " in *" $t "*) U="$U file $B/pif.o" ;; esac
    case " aweload ctlawe " in *" $t "*) U="$U file $B/awebank.o" ;; esac
    case " mixer control " in *" $t "*) U="$U file $B/mixini.o" ;; esac
    [ $t = winhelp ] && U="$U file $B/hlpfile.o"      # Hilfedateien (docs/WINHELP.md)
    case " cliptest clipbrd charmap terminal calendar write " in *" $t "*) U="$U file $B/guiclip.o" ;; esac       # Zwischenablage (docs/SDK-DDK.md)
    case " charmap write " in *" $t "*) U="$U file $B/guifont.o" ;; esac
    case " recorder jrntest " in *" $t "*) U="$U file $B/guijrn.o" ;; esac
    case " $HELPAPPS " in *" $t "*) U="$U file $B/guihelp.o" ;; esac
    case " $ACCAPPS " in *" $t "*) U="$U file $B/acc.o file $B/lmath.o" ;; esac      # Zubehoer (acc.h)
    [ $t = reversi ] && U="$U file $B/othello.o"
    case " net logon popup nbftest " in *" $t "*) U="$U file $B/nbapi.o" ;; esac        # NetBios*, Mailslots (docs/NETBIOS-BOX.md)
    case " play player thumb codecs ctlcodec " in *" $t "*) U="$U file $B/codstr.o file $B/codreg.o file $B/codblk.o file $B/codthk.o file $B/lmath.o" ;; esac   # Codec-Dienst (docs/CODEC.md)
    case " play player thumb " in *" $t "*) U="$U file $B/medlib.o" ;; esac
    [ $t = player ] && U="$U file $B/medmidi.o file $B/medcd.o"    # MIDI, Audio-CD
    case " player winfile conhost " in *" $t "*) U="$U file $B/guivid.o" ;; esac
    case " codecs ctlcodec " in *" $t "*) U="$U file $B/codedit.o file $B/regcli.o" ;; esac
    [ $t = fapi32w ] && U="$U file $B/f32dsp.o file $B/guiclip.o"
    case $t in fapi32s|fapi32w) U="$U file $B/f32thk.o file $B/codthk.o file $B/utf.o file $B/lmath.o" ;; esac   # FAPI32 (docs/FAPI32S.md)
    [ $t = 7za ] && U="$U file $B/lzmaenc.o file $B/bcj.o file $B/arcutil.o file $B/arc386.o"  # 7z-Packer
    X=""; [ $t = uexfat ] && X="$XFRW"
    [ $t = devmgr ] && X="-i=$B/icons"      # devicons.h
    [ $t = smbcli ] && X="-os"              # Programm nahe an der Ladegrenze (65.280)
    wcc $CFLAGS $X -fo=$B/task_$t.o apps/task_$t.c
    wlink $ALINK name $B/task_$t.bin option map=$B/task_$t.map \
          file $B/crt0.o file $B/task_$t.o $U 2>&1 | grep -v W1014 || true
done

echo "DOS-Stub mit FAPI-Uebersetzung (stub/)"
nasm -f obj -DCPU386 stub/scrt.asm -o $B/scrt.o
wcc -q -ms -0 -s -zl -zls -zp1 -d0 -os -wx -we -DCPU386 -fo=$B/fapidos.o stub/fapidos.c
wlink $LINK name $B/dstub.bin option map=$B/dstub.map \
      file $B/scrt.o file $B/fapidos.o 2>&1 | grep -v W1014 || true

echo "Eigener Box-Kern (atdoscm/)"
nasm -f obj atdoscm/entry.asm -o $B/cmentry.o
for f in kern file fcb con exec dosint config lfn rdr; do
    wcc -q -ms -0 -s -zl -zls -zp1 -d0 -os -wx -we -fo=$B/cm_$f.o atdoscm/$f.c
done
# Code und Daten getrennt (DOS=HIGH: Code in die HMA), als DOS-EXE gelinkt
# wie der Kernel; Kopf ab, keine Segment-Relokationen, DGROUP direkt hinter
# dem Code (entry.asm rechnet so)
wlink option quiet format dos option nodefaultlibs \
      option map order clname CODE clname DATA clname BSS \
      name $B/atdoscm.exe option map=$B/atdoscm.map file $B/cmentry.o \
      file $B/cm_kern.o file $B/cm_file.o file $B/cm_fcb.o file $B/cm_con.o file $B/cm_exec.o file $B/cm_dosint.o file $B/cm_config.o file $B/cm_lfn.o file $B/cm_rdr.o \
      2>&1 | grep -v W1014 || true
python3 - $B/atdoscm.exe $B/atdoscm.sys $B/atdoscm.map <<'PYEOF'
import struct, sys
d = open(sys.argv[1], 'rb').read()
nrel, hdr = struct.unpack('<HH', d[6:10])
if nrel:
    sys.exit('FEHLER: ATDOSCM.SYS hat %d Segment-Relokationen' % nrel)
g = {}
for l in open(sys.argv[3]):
    f = l.split()
    if len(f) == 3 and f[0] in ('CGROUP', 'DGROUP') and ':' in f[1]:
        s, o = f[1].split(':')
        g[f[0]] = (int(s, 16) * 16 + int(o, 16), int(f[2], 16))
code, data = g['CGROUP'][1], g['DGROUP'][1]
if g['CGROUP'][0] != 0 or g['DGROUP'][0] != (code + 15) & ~15:
    sys.exit('FEHLER: ATDOSCM.SYS: DGROUP nicht direkt hinter dem Code')
if code > 65520 - 16 or data > 65520:
    sys.exit('FEHLER: ATDOSCM.SYS: Code %d oder Daten %d zu gross' % (code, data))
open(sys.argv[2], 'wb').write(d[hdr * 16:])
print('  atdoscm: Code %d Bytes (HMA), Daten %d Bytes mit BSS' % (code, data))
PYEOF

echo "Programme (FX mit DOS-Stub)"
nasm -f bin tools/stub.asm -o $B/stub.bin
# derselbe Hinweis fuer NE/PE-Dateien des Systems (sonst setzt wlink seinen ein)
nasm -f bin -I$B/ tools/nestub.asm -o $B/nestub.exe
# FAPI.LIB fuer das SDK (sdk/, docs/SDK-DDK.md): puts, Signalweiche, OS/2-
# Signaturen, Rechnen mit long; 286-Code fuer 5.x und 6.x. Das Pruef-
# programm libtest.exe bindet sie so ein wie ein fremdes Programm
rm -f $B/fapi.lib
nasm -f obj sdk/lmath.asm -o $B/lib_lmath.o
for t in puts sig os2; do
    wcc -q -ms -2 -s -zl -zls -zp1 -d0 -ox -wx -we -i=$B -fo=$B/lib_$t.o sdk/$t.c
done
wlib -q -n -b $B/fapi.lib +$B/lib_puts.o +$B/lib_sig.o +$B/lib_os2.o +$B/lib_lmath.o
for t in libtest libtes2; do
    wcc -q -ms -2 -s -zl -zls -zp2 -d0 -ox -wx -we -i=$B -fo=$B/$t.o tests/sdk/$t.c
done
wlink $ALINK name $B/libtest.bin option map=$B/libtest.map \
      file $B/crt0.o file $B/libtest.o file $B/libtes2.o library $B/fapi.lib 2>&1 | grep -v W1014 || true
mkfx $B/stub.bin $B/libtest.bin $B/libtest.map $B/libtest.exe
# SDK- und DDK-Archiv (docs/SDK-DDK.md): Bibliotheken als 286-Code (laufen
# auf 5.x und 6.x), mkfx fuer DOS, Windows und Linux; danach baut
# tests/sdk/paket.sh alle Beispiele und Vorlagen nur aus dem Archiv
echo "SDK/DDK"
mkdir -p $B/sdk
SFLAGS="-q -ms -2 -s -zl -zls -zp1 -d0 -ox -wx -we -dFAPI_LIB -i=$B"
nasm -f obj apps/crt0.asm -o $B/sdk/crt0.obj
nasm -f obj drivers/dcrt0.asm -o $B/sdk/dcrt0.obj
nasm -f obj -DFX2 drivers/dcrt0.asm -o $B/sdk/dcrt0fx2.obj
cp $B/stub.bin $B/fapi.lib $B/sdk/
for t in util atgui guiclip guivid guifont guijrn guihelp nbapi; do
    wcc $SFLAGS -fo=$B/sdk/$t.obj apps/$t.c
done
rm -f $B/sdk/util.lib $B/sdk/atgui.lib $B/sdk/netbios.lib
wlib -q -n -b $B/sdk/util.lib +$B/sdk/util.obj
wlib -q -n -b $B/sdk/atgui.lib +$B/sdk/atgui.obj +$B/sdk/guiclip.obj +$B/sdk/guivid.obj +$B/sdk/guifont.obj +$B/sdk/guijrn.obj +$B/sdk/guihelp.obj
wlib -q -n -b $B/sdk/netbios.lib +$B/sdk/nbapi.obj
# pruefen Aussagen der Referenzen am laufenden System (nur bauen)
wcc -q -ms -2 -s -zl -zls -d0 -ox -wx -we -i=$B -fo=$B/reftest.o tests/sdk/reftest.c
wlink $ALINK name $B/reftest.bin option map=$B/reftest.map file $B/crt0.o file $B/reftest.o \
      library $B/sdk/util.lib library $B/fapi.lib 2>&1 | grep -v W1014 || true
mkfx $B/stub.bin $B/reftest.bin $B/reftest.map $B/reftest.exe
wcc -q -ms -2 -s -zl -zls -d0 -ox -wx -we -i=$B -fo=$B/linktest.o tests/sdk/linktest.c   # ext-Links
wlink $ALINK name $B/linktest.bin option map=$B/linktest.map file $B/crt0.o file $B/linktest.o \
      library $B/sdk/util.lib library $B/fapi.lib 2>&1 | grep -v W1014 || true
mkfx --lfn $B/stub.bin $B/linktest.bin $B/linktest.map $B/linktest.exe
wcc -q -ms -2 -s -zl -zls -d0 -ox -wx -we -i=$B -fo=$B/seektest.o tests/sdk/seektest.c   # Dateien ueber 4 GB
wlink $ALINK name $B/seektest.bin option map=$B/seektest.map file $B/crt0.o file $B/seektest.o \
      library $B/sdk/util.lib library $B/fapi.lib 2>&1 | grep -v W1014 || true
mkfx --lfn $B/stub.bin $B/seektest.bin $B/seektest.map $B/seektest.exe
wcc -q -ms -2 -s -zl -zls -d0 -ox -wx -we -i=$B -fo=$B/guitest.o tests/sdk/guitest.c
wlink $ALINK name $B/guitest.bin option map=$B/guitest.map file $B/crt0.o file $B/guitest.o \
      library $B/sdk/atgui.lib library $B/sdk/util.lib library $B/fapi.lib 2>&1 | grep -v W1014 || true
mkfx --lfn --gui --stack=8192 $B/stub.bin $B/guitest.bin $B/guitest.map $B/guitest.exe
wcl -q -mh -bt=dos -ox -fo=$B/sdk/mkfxdos.obj -fe=$B/sdk/mkfx.exe tools/mkfx.c
wcl386 -q -bt=nt -l=nt -ox -fo=$B/sdk/mkfxnt.obj -fe=$B/sdk/mkfxnt.exe tools/mkfx.c
INCLUDE=$WATCOM/lh wcl386 -q -bt=linux -l=linux -ox -fo=$B/sdk/mkfxlnx.obj -fe=$B/sdk/mkfx tools/mkfx.c
SDKZIP=$B/atdos-sdk-$(cat VERSION).zip
python3 tools/mksdk.py $B $SDKZIP
tests/sdk/paket.sh $SDKZIP $B/sdktest

nasm -f bin apps/hello.asm -o $B/hello.com   # Test der DOS-Boxen (V86)
nasm -f bin apps/boxtest.asm -o $B/boxtest.com
nasm -f bin tools/bioscmp.asm -o $B/bioscmp.com          # Vergleichstest (docs/BOX-BIOS.md)
nasm -f bin tools/dosbench.asm -o $B/dosbench.com        # Messung Stufe 0 (docs/DOSKERN.md)
nasm -f bin tools/dosstruc.asm -o $B/dosstruc.com
nasm -f bin apps/bgtest.asm -o $B/bgtest.com
nasm -f bin apps/bankt.asm -o $B/bankt.com
nasm -f bin apps/svbg.asm -o $B/svbg.com
nasm -f bin apps/vbetest.asm -o $B/vbetest.com
nasm -f bin apps/opltest.asm -o $B/opltest.com
nasm -f bin apps/fpuprob.asm -o $B/fpuprob.com
nasm -f bin -DCOM apps/fpt.asm -o $B/fptv86.com
# Programme, die auch unter MS-DOS laufen (gebunden wie mit BIND bei OS/2:
# der Stub uebersetzt die FAPI in DOS-/BIOS-Aufrufe, die .EXE wird groesser)
BINDAPPS="split cmp paste comm nl fold tac column iconv file semtest share $ARCAPPS $BZAPPS $XZAPPS $LZHAPPS 7zdec 7za setver hostname dig nslookup more find grep less sort fc comp cut head tail wc uniq tr cat strings md5sum sha1sum hexdump xxd expand compress edit fm tree attrib graphics xcopy move deltree choice replace label msd dmesg"
# Programme, die lange Namen sauber verarbeiten (FX_FLAG_LONGNAMES); alle
# anderen bekommen bei der Dateisuche nur 8.3-Namen (wie OS/2 1.2)
LFNAPPS="fapi32s thumb fapi32w $TXTAPPS $ARCAPPS $BZAPPS $XZAPPS $LZHAPPS 7zdec 7za diff patch cmd attrib tree deltree grep print backup restore xcopy move join edit fm comp replace expand compress cut head tail wc uniq tr cat strings md5sum sha1sum hexdump xxd packdisk play wget curl ftp lpr smbcli sftp scp where du touch tee sed hexedit base64 sha256sum setup addons lsof sys sshsrv undel"
wcc $CFLAGS -fo=$B/polcli.o apps/polcli.c    # Richtlinien lesen (CMD, TASKMAN, TASKMGR, SNTP)
# Symbole der eigenen GUI-Programme (eigene Zeichnungen, tools/mkicons.py)
# stecken seit 17.12.2026 im Programm selbst (Ressourcenteil im FX-Format,
# include/fx.h, mkfx --res; Wunsch des Nutzers): Reihenfolge = Nummer fuer
# ExtractIcon. Keine .ICO-Dateien mehr auf den Disketten. Gezeichnet werden
# sie schon vor den Programmen (DEVMGR braucht devicons.h).
icons_of() {
    case $1 in
        progman) N="PROGMAN GRUPPE STANDARD FENSTER DOS" ;;    # 0-4
        control) N="CONTROL CPFARBE CPANZ CPMAUS CPTAST CPZEIT CPLAND CPKLANG CPSCHR CPDRUCK CPDESK CPPORT CPSYS CPNETZ CPCURSOR CPKONSOL CPDIENST DEVMGR CPMIDI CPCODEC" ;;
        printman) N="CPDRUCK" ;;
        diskman) N="DISKMAN" ;;
        devmgr) N="DEVMGR" ;;
        cfgedit) N="CFGEDIT" ;;
        ctlmidi) N="CPMIDI" ;;
        ctlawe) N="CPKLANG" ;;
        ctlcodec) N="CPCODEC" ;;
        winfile|notepad|clock|calc|sysinfo|taskmgr|winhelp|regedit|pifedit|charmap|clipbrd|sol|reversi|winmine|terminal|calendar|recorder|write|soundrec|cdplayer|player|popup) N=$(echo $1 | tr a-z A-Z) ;;
        *) N="" ;;
    esac
    R=""
    for n in $N; do R="$R${R:+,}$B/icons/$n.ICO"; done
    echo "$R"
}
# Hilfe zu den Programmen (hlp/, docs/WINHELP.md "Eigene Hilfe")
python3 tools/mkhlp.py $B/atdosde.hlp "Hilfe zu AT-DOS" include/athelp.h hlp/de/*.txt || exit 1
python3 tools/mkhlp.py $B/atdosen.hlp "AT-DOS Help" include/athelp.h hlp/en/*.txt || exit 1
# Uebersetzte Texte (nls/en/*.po, docs/MEHRSPRACHIG.md): Sprachteil je Programm
echo "Sprachen"
for l in $(ls nls); do
    python3 tools/nls.py bau $B $l cmd keyb mem more find grep less chkdsk ufat ufat32 uhpfs uexfat uext uextcv cmdhelp $UTILAPPS || exit 1
done
for t in cmd keyb a b c mem more find grep less chkdsk ufat ufat32 uhpfs uexfat uext uextcv cmdhelp $UTILAPPS; do
    L=""
    for l in $(ls nls); do
        [ -f $B/nls/$t.$l ] && L="$L --lang=$(echo $l | tr a-z A-Z)=$B/nls/$t.$l"
    done
    case " $LFNAPPS " in *" $t "*) L="$L --lfn" ;; esac
    case " $BINDAPPS " in *" $t "*) L="$L --bind=$B/dstub.bin,$B/dstub.map" ;; esac
    case " $GUIAPPS " in *" $t "*) L="$L --lfn --gui --stack=8192" ;; esac
    case $t in regedit|popup) L="$L --text" ;; esac     # auch im Textmodus
    [ $t = regsrv ] && L="$L --stack=4096"
    [ $t = fapi32s ] && L="$L --stack=4096"
    [ $t = cmd ] && L="$L --stack=4096"      # Bloecke in Stapeldateien rekursiv
    R=$(icons_of $t)
    [ -n "$R" ] && L="$L --res=$R"
    mkfx $L $B/stub.bin $B/task_$t.bin $B/task_$t.map $B/task_$t.exe
done

echo "Treiber"
# Kartenkerne (docs/TREIBERKERN.md) sind fuer 5.x, 6.x und 7.x dieselbe
# Datei: jeder muss auch mit -2 und mit GCC (32 Bit) ohne Warnung durch
for t in drivers/chip/*.h; do
    echo "#include \"$t\"" > $B/chip.c
    wcc -q -ms -2 -s -zl -zls -zp1 -d0 -ox -wx -we -zu -dCHIP_CHECK -i=. -fo=$B/chip.o $B/chip.c || exit 1
    if command -v gcc >/dev/null; then
        gcc -m32 -march=i486 -Os -ffreestanding -fsyntax-only -Wall -Wextra -Werror -DCHIP_CHECK -I. $B/chip.c || exit 1
    fi
done
# Berichte von USB-Tastaturen und -Maeusen, Umschlaege der Sticks
if command -v gcc >/dev/null; then
    gcc -Wall -Wextra -Werror -o $B/hidtest tests/chip/hidtest.c && $B/hidtest || exit 1
fi
rm -f $B/chip.c $B/chip.o $B/hidtest
nasm -f obj -DCPU386 drivers/dcrt0.asm -o $B/dcrt0.o
for t in aha154x ahci aic7xxx aic6360 aha1740 am53c974 buslogic qlogic wd33c93 ide mouse ncr5380 ncr8xx rtl8139 pcnet e1000 vmxnet3 e100 tulip rhine epic dp83815 wss pas16 ess gus sb16 es137x ac97 cmi8x38 solo1 awe64d ymf7xx au8830 hda vcom vsb vems vega vmouse vne2000 vnetbios vioblk vioscsi pvscsi mptscsi megasas nvme vioser vmtools viorng vioball vionet usbd xhci ehci uhci ohci usbstor usbhid usbser usbprint mga w32 cirrus s3virge s3 mach64 vmsvga tdfx emu387 pcmcia ecc; do
    wcc $KCFLAGS -zu -fo=$B/drv_$t.o drivers/$t.c
    python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/drv_$t.o || exit 1
    wlink $LINK name $B/drv_$t.bin option map=$B/drv_$t.map \
          file $B/dcrt0.o file $B/drv_$t.o 2>&1 | grep -v W1014 || true
    mkfx --driver $B/stub.bin $B/drv_$t.bin $B/drv_$t.map $B/drv_$t.sys
done
# prueft Aussagen des Treiberhandbuchs am laufenden System (nur bauen)
wcc $KCFLAGS -zu -fo=$B/drvtest.o tests/sdk/drvtest.c
wlink $LINK name $B/drvtest.bin option map=$B/drvtest.map \
      file $B/dcrt0.o file $B/drvtest.o 2>&1 | grep -v W1014 || true
mkfx --driver $B/stub.bin $B/drvtest.bin $B/drvtest.map $B/drvtest.sys
# VCGA.SYS = VEGA.SYS mit -DCGA (Grafikmodul der DOS-Box fuer die CGA)
wcc $KCFLAGS -zu -DCGA -fo=$B/drv_vcga.o drivers/vega.c
python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/drv_vcga.o || exit 1
wlink $LINK name $B/drv_vcga.bin option map=$B/drv_vcga.map \
      file $B/dcrt0.o file $B/drv_vcga.o 2>&1 | grep -v W1014 || true
mkfx --driver $B/stub.bin $B/drv_vcga.bin $B/drv_vcga.map $B/drv_vcga.sys

echo "Netzwerk"
# $CFLAGS wie Programme (main 386, 5.x 286): NE2000.SYS und TCPIP.SYS gibt es auch auf 5.x
for t in tcpip ne2000; do
    S=net; X="-os"                      # TCPIP.SYS nahe an 64 KB; Kopieren und
    [ $t = ne2000 ] && S=drivers X=""   # Pruefsumme sind dort ohnehin Assembler
    wcc $CFLAGS $X -zu -fo=$B/net_$t.o $S/$t.c
    python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/net_$t.o || exit 1
    wlink $LINK name $B/net_$t.bin option map=$B/net_$t.map \
          file $B/dcrt0.o file $B/net_$t.o 2>&1 | grep -v W1014 || true
    mkfx --driver $B/stub.bin $B/net_$t.bin $B/net_$t.map $B/net_$t.sys
done
# WD8003.SYS und 3C503.SYS: DP8390 mit gemeinsamem Speicher, eine Quelle
# (3C503 mit -DEL2), 286-tauglich wie NE2000.SYS
for t in wd8003 3c503; do
    D=""; [ $t = 3c503 ] && D="-DEL2"
    wcc $CFLAGS -zu $D -fo=$B/net_$t.o drivers/wd8003.c
    python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/net_$t.o || exit 1
    wlink $LINK name $B/net_$t.bin option map=$B/net_$t.map \
          file $B/dcrt0.o file $B/net_$t.o 2>&1 | grep -v W1014 || true
    mkfx --driver $B/stub.bin $B/net_$t.bin $B/net_$t.map $B/net_$t.sys
done
# 3C509.SYS: 3Com EtherLink III ISA (3C509/3C509B), Port-E/A mit FIFO;
# PCNETISA.SYS: PCnet-ISA/ISA+/ISA II/32 aus drivers/pcnet.c mit -DISA
for t in 3c509 pcnetisa; do
    S=drivers/el3.c; D=""; [ $t = pcnetisa ] && S=drivers/pcnet.c && D="-DISA"
    wcc $CFLAGS -zu $D -fo=$B/net_$t.o $S
    python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/net_$t.o || exit 1
    wlink $LINK name $B/net_$t.bin option map=$B/net_$t.map \
          file $B/dcrt0.o file $B/net_$t.o 2>&1 | grep -v W1014 || true
    mkfx --driver $B/stub.bin $B/net_$t.bin $B/net_$t.map $B/net_$t.sys
done

echo "Dateisysteme (IFS)"
# FX 2 seit 6.6 (Entscheidung des Nutzers, 09.12.2026, docs/HPFS-NTFS.md):
# Code und Daten getrennt, je bis 64 KB; gelinkt wie Programme als
# DOS-EXE (gruppenrelative Offsets), mkfx.py nimmt den Kopf ab
nasm -f obj -DCPU386 -DFX2 drivers/dcrt0.asm -o $B/dcrt0x.o
DLINK="option quiet format dos option nodefaultlibs \
       option map order clname CODE clname ICODE clname BEGDATA clname DATA clname BSS"
for t in iso9660 hpfs ext exfat; do
    X=""; [ $t = exfat ] && X="$XFRW"
    wcc $KCFLAGS -zu $X -fo=$B/ifs_$t.o ifs/$t.c
    wlink $DLINK name $B/ifs_$t.bin option map=$B/ifs_$t.map \
          file $B/dcrt0x.o file $B/ifs_$t.o 2>&1 | grep -v W1014 || true
    mkfx --driver $B/stub.bin $B/ifs_$t.bin $B/ifs_$t.map $B/ifs_$t.ifs
done

# Uebersetzte Texte der Treiber und Module (nls/*/drv_*.po)
python3 tools/nls.py drv $B $(ls nls | paste -sd,) $B/drv_*.sys $B/net_*.sys $B/ifs_*.ifs || exit 1

echo "GUI (Win16)"
# GUI.EXE (NE, Modell medium, SS != DS) und das Win16-Beispiel HELLOW.EXE
# (ohne Laufzeitbibliothek, Importe aus gui/ordinals.txt) - docs/GUI-WIN16.md
python3 tools/mkexp.py gui $B >/dev/null
python3 tools/rc2dlg.py gui/res/commdlg.rc $B/cdlgtpl.h
# -DCPU386 (6.6): nur Rechenkerne mit 386-Weiche (gcrt.asm, ttint.c) -
# der Code bleibt -2, 5.x baut ohne
GCFLAGS="-q -mm -zu -2 -s -zl -zls -zp1 -d0 -ox -wx -we -DCPU386 -i=$B"
for f in main krnl split w16ldr gdi acq user cursor menu edit dlg combo commdlg misc reg ini icon mdi user2 mmsystem mmio mmmidi midimap mci cpl ttf t1 ttint ddeprog gsrv pdi gdr; do
    wcc $GCFLAGS -fo=$B/gui_$f.o gui/$f.c
done
# WIN16.DLL (6.8, docs/GUI-WIN16.md "WIN16.DLL"): Quellen, die nur Win16-
# Programme brauchen, bekommen eigene Segmentklassen (Code W16CODE, ferne
# Daten W16_DATA; krnl.c und w16ldr.c je Funktion ueber code_seg). Gelinkt
# wird alles zusammen, tools/w16split.py nimmt diese Segmente danach heraus.
# FAR_DATA liegt dazwischen, sonst packt wlink CODE und W16CODE zusammen
W16C="-nc=W16CODE -DW16_MOD"
for f in ole exports; do
    wcc $GCFLAGS $W16C -fo=$B/gui_$f.o gui/$f.c
done
wcc $GCFLAGS -fo=$B/gui_gnatab.o $B/gnatab.c
# Win16-Zusaetze nach dem Umfang von Wine (docs/GUI-WIN16.md "Win16 nach
# Wine"): Modell large mit -zc -zt0 -zdp - Texte im Code, Daten in eigenen
# Segmenten, nichts in DGROUP (dort sind nur noch wenige Bytes frei)
GXFLAGS="-q -ml -zc -zt0 -zdp -zu -2 -s -zl -zls -zp1 -d0 -ox -wx -we -i=$B"
GXFILES="print pal clipbd clipvw gvideo avi mmdec vdec desk about journal wheel"
for f in $GXFILES; do
    d=; [ $f = about ] && d=-DCPU386  # Prozessorname (include/cpuname.h)
    wcc $GXFLAGS $d -fo=$B/gui_$f.o gui/$f.c
done
W16FILES="k16x u16x g16x g16y s16x thelp ddeml wsock mm16x midiin wing ole2 stg olereg olerpc oledh oleclip olemon oleip oleicon oleadv odisp onls otlb msvideo mciwnd idrv netbios u16y w16gp"
for f in $W16FILES; do
    d=; [ $f = w16gp ] && d=-DCPU386  # Rahmen mit PUSHAD (w16gpa.asm)
    wcc $GXFLAGS $d $W16C -fo=$B/gui_$f.o gui/$f.c
done
python3 tools/w16split.py class W16_DATA $(for f in exports ole $W16FILES; do echo $B/gui_$f.o; done) || exit 1
wcc $GCFLAGS -DRC_SEGDS -DRC_TRACE -DRC_ANSI -DRC_NO_OEM -DRC_NO_STR -DRC_NO_RENAME -DREGCLI_NO_WIN32 -fo=$B/gui_regcli.o apps/regcli.c  # Kunde von REGSRV
# get_bp2() (DS des Aufrufers) nur in Exporten ohne gesicherte Register vor BP
for f in $B/gui_*.o; do wdis $f; done | python3 tools/bp2check.py
nasm -f obj -DCPU386 -o $B/gui_gcrt.o gui/gcrt.asm
nasm -f obj -DCPU386 -o $B/gui_w16gpa.o gui/w16gpa.asm
# WIN32S.DLL (6.8, docs/WIN32S.md): ebenso mit W32CODE und W32_DATA, geladen
# beim ersten 32-Bit-Programm
W32FILES="w32 w32thr w32pipe w32api w32res w32msg w32user w32gdi w32dlg w32tab w32mm w32ut w32dde w32ole w32sock w32file w32w95"
for f in $W32FILES; do
    wcc $GXFLAGS -nc=W32CODE -i=include -fo=$B/gui_$f.o gui/$f.c
done
python3 tools/w16split.py class W32_DATA $(for f in $W32FILES; do echo $B/gui_$f.o; done) || exit 1
nasm -f obj -o $B/gui_w32thk.o gui/w32thk.asm
# cursor hinter acq: das Segment von menu bis commdlg ist fast voll
o() { for f in "$@"; do printf "%s" "$c$B/gui_$f.o"; c=,; done; c=; }
c=
wlink option quiet format os2 name $B/gui.exe option stub=$B/nestub.exe option stack=8192 \
      option nodefaultlibs option map=$B/gui.map \
      order clname BEGDATA clname DATA clname BSS clname STACK clname CODE \
            clname FAR_DATA clname W16CODE clname W16_DATA \
            clname W32CODE clname W32_DATA \
      file $(o gcrt main krnl split w16ldr) \
      file $(o gdi acq cursor user menu edit dlg combo commdlg misc reg ini icon mdi user2 mmsystem mmio mmmidi midimap mci cpl ttf t1 ttint ddeprog gsrv gnatab pdi gdr regcli) \
      file $(o $GXFILES) \
      file $(o exports ole $W16FILES w16gpa) \
      file $(o $W32FILES w32thk)
# Druckmodule (Druck-DDI, include/pdi.h, docs/DDI.md): NE-DLLs ohne
# Datensegment fuer DosLoadModule, 286-Code (-2, wie auf 5.x), Texte im
# Code (-zc), DS bleibt das der GUI (-zdp, nie umgeladen); keine Relokationen,
# kein Datensegment
for f in pcl ps dotmatrx; do
    wcc -q -mc -zc -zu -zdp -2 -s -zl -zls -zp1 -d0 -ox -wx -we -wcd=202 -fo=$B/pdr_$f.o pdr/$f.c
    wlink option quiet format os2 dll name $B/$f.pdr option stub=$B/nestub.exe option nodefaultlibs \
          option map=$B/pdr_$f.map file $B/pdr_$f.o
    if awk '$1=="DGROUP" && $3!="00000000" {e=1} END {exit !e}' $B/pdr_$f.map; then
        echo "FEHLER: $f.pdr hat Daten (Druckmodule ohne Datensegment)"
        exit 1
    fi
done
# Grafikmodule (Ring-3-Teil der Grafiktreiber, include/gdr.h, 6.9): gebaut
# wie die Druckmodule, aber 386-Code - die Karten dazu brauchen einen 386
for f in mga s3v s3 cl m64 w32 tdfx; do
    wcc -q -mc -zc -zu -zdp -3 -DCPU386 -s -zl -zls -zp1 -d0 -ox -wx -we -wcd=202 -fo=$B/gdr_$f.o gdr/$f.c
    wlink option quiet format os2 dll name $B/$f.gdr option stub=$B/nestub.exe option nodefaultlibs \
          option map=$B/gdr_$f.map file $B/gdr_$f.o
    if awk '$1=="DGROUP" && $3!="00000000" {e=1} END {exit !e}' $B/gdr_$f.map; then
        echo "FEHLER: $f.gdr hat Daten (Grafikmodule ohne Datensegment)"
        exit 1
    fi
    # die Oberflaeche liest das Modul selbst (gui/gdr.c)
    python3 - $B/$f.gdr <<'EOF' || exit 1
import struct, sys
d = open(sys.argv[1], 'rb').read()
n = struct.unpack_from('<H', d, 0x3C)[0]
w = lambda o: struct.unpack_from('<H', d, n + o)[0]
if len(d) >= 0x8000 - 256 or w(0x1C) != 1 or w(w(0x22) + 4) & 0x101 or w(w(4)) != 0x0101:
    sys.exit("FEHLER: %s: nur ein Codesegment ohne Verschiebungen und ein Einsprung" % sys.argv[1])
EOF
done
# Dateileser (codec/reader.h, docs/CODEC.md): wie die Druckmodule, 386-Code
for f in audio mpeg avi mp4 mkv asf ogv ts flv rm mxf apempc; do
    wcc -q -mc -zc -zu -zdp -3 -DCPU386 -s -zl -zls -zp1 -d0 -os -wx -we -wcd=202 -fo=$B/rdr_$f.o codec/rd/$f.c
    wlink option quiet format os2 dll name $B/$f.rdr option stub=$B/nestub.exe option nodefaultlibs \
          option map=$B/rdr_$f.map file $B/rdr_$f.o
    if awk '$1=="DGROUP" && $3!="00000000" {e=1} END {exit !e}' $B/rdr_$f.map; then
        echo "FEHLER: $f.rdr hat Daten (Dateileser ohne Datensegment)"
        exit 1
    fi
done
# Uebersetzte Texte der Oberflaeche selbst (nls/*/gui_*.po, docs/MEHRSPRACHIG.md)
python3 tools/nls.py ne $B $(ls nls | paste -sd,) gui || exit 1
# ein Codesegment mit genau 64 KB baut wlink ohne Meldung, GUI.EXE faellt dann
# beim ersten Aufruf mit Ausnahme 12 bei xxxx:FFFF um
if ! python3 - $B/gui.map <<'EOF'
import re, sys
bad = 0
for l in open(sys.argv[1], encoding='latin-1'):
    m = re.match(r'(\w+_TEXT)\s+(?:W16|W32)?CODE\s+AUTO\s+\w+:(\w+)\s+(\w+)', l)
    if m and int(m.group(2), 16) + int(m.group(3), 16) > 0xFFF0:
        print('FEHLER: gui.map - Codesegment mit %s reicht ueber FFF0h' % m.group(1))
        bad = 1
sys.exit(bad)
EOF
then
    exit 1
fi
# WIN16.DLL und WIN32S.DLL herausteilen und die Grenzen pruefen
python3 tools/w16split.py split $B gui/win16.txt gui/win32s.txt || exit 1
# KERNEL32.DLL (win32/, docs/WIN32S.md): 32-Bit-DLL an fester Adresse, ohne
# Laufzeitbibliothek; Exporte und die Importe aus WIN32S.DLL nennt w32exp.py
K32FLAGS="-q -bt=nt -mf -3s -s -zl -zls -zld -zp8 -os -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h"
K32OBJ=$B/k32asm.o
nasm -f obj -o $B/k32asm.o win32/k32asm.asm
for f in str mem ldr file nls misc pipe thr seh user ut lz w95 lazy; do
    wcc386 $K32FLAGS -fo=$B/k32$f.o win32/k32$f.c
    K32OBJ=$K32OBJ,$B/k32$f.o
done
python3 tools/w32exp.py gui/w32api.c $B/k32*.o -- win32/*.c win32/*.asm > $B/k32.lnk || exit 1
wlink option quiet format windows nt dll runtime windows=3.10 name $B/kernel32.dll option stub=$B/nestub.exe \
      option nodefaultlibs, offset=0x3F00000 option map=$B/kernel32.map \
      file $K32OBJ @$B/k32.lnk
python3 tools/petrim.py $B/kernel32.dll || exit 1
# CRTDLL.DLL (win32/crt/): die C-Laufzeit fremder Win32-Programme, eigener
# Code ohne die Bibliothek von Watcom, braucht nur KERNEL32.DLL
CRTOBJ=$B/crtasm.o
nasm -f obj -o $B/crtasm.o win32/crt/crtasm.asm
for f in str fmt std io time; do
    wcc386 $K32FLAGS -fpi87 -fo=$B/crt$f.o win32/crt/crt$f.c
    CRTOBJ=$CRTOBJ,$B/crt$f.o
done
python3 tools/w32exp.py --crt win32/crt/*.c win32/crt/crtasm.asm > $B/crt.lnk || exit 1
wlink option quiet format windows nt dll runtime windows=3.10 name $B/crtdll.dll option stub=$B/nestub.exe \
      option nodefaultlibs, offset=0x3E00000 option map=$B/crtdll.map \
      file $CRTOBJ @$B/crt.lnk libpath $WATCOM/lib386/nt library kernel32.lib
python3 tools/petrim.py $B/crtdll.dll || exit 1
# COMCTL32.DLL (win32/cctl/): Statuszeile, Werkzeugleiste, Bilderlisten ...,
# zeichnet nur ueber USER32/GDI32
CCOBJ=$B/ccstd.o
wcc386 $K32FLAGS -fo=$B/ccstd.o win32/cctl/ccstd.c
for f in main stat tip tool misc img prop view head tab list tree; do
    wcc386 $K32FLAGS -fo=$B/cc$f.o win32/cctl/cc$f.c
    CCOBJ=$CCOBJ,$B/cc$f.o
done
python3 tools/w32exp.py --cc $B/cc*.o -- win32/cctl/*.c > $B/cc.lnk || exit 1
wlink option quiet format windows nt dll runtime windows=3.10 name $B/comctl32.dll option stub=$B/nestub.exe \
      option nodefaultlibs, offset=0x3D00000 option map=$B/comctl32.map \
      file $CCOBJ @$B/cc.lnk libpath $WATCOM/lib386/nt library kernel32.lib,user32.lib,gdi32.lib
wrc -q -bt=nt -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/cc.res win32/cctl/cc.rc $B/comctl32.dll || exit 1
python3 tools/petrim.py $B/comctl32.dll || exit 1
# OLE32.DLL, OLEAUT32.DLL und OLEDLG.DLL (win32/ole/): OLE 2 fuer 32 Bit, vor
# dem eingebauten der Win16-Schicht (gui/w32ole.c)
ol_dll() { # DLL Adresse Bibliotheken Quellen... (Verzeichnis: OL_V)
    OL_D=$1; OL_A=$2; OL_L=$3; shift 3
    OL_O=; OL_Q=
    for f in "$@"; do
        wcc386 $K32FLAGS $OL_F -fo=$B/ol_$f.o win32/$OL_V/$f.c || return 1
        OL_O="$OL_O${OL_O:+,}$B/ol_$f.o"; OL_Q="$OL_Q win32/$OL_V/$f.c"
    done
    python3 tools/w32exp.py --ol $(echo $OL_O | tr , ' ') -- $OL_Q > $B/$OL_D.lnk || return 1
    wlink option quiet format windows nt dll runtime windows=3.10 name $B/$OL_D.dll option stub=$B/nestub.exe \
          option nodefaultlibs, offset=$OL_A option map=$B/$OL_D.map \
          file $OL_O @$B/$OL_D.lnk libpath $WATCOM/lib386/nt library $OL_L || return 1
    python3 tools/petrim.py $B/$OL_D.dll
}
OL_V=ole
ol_dll ole32 0x3C00000 kernel32.lib,user32.lib,gdi32.lib,advapi32.lib olemarsh olemem olemain || exit 1
OL_F=-fpi87
ol_dll oleaut32 0x3B80000 kernel32.lib,user32.lib oleaut oavar oaarr || exit 1
OL_F=
ol_dll oledlg 0x3B00000 kernel32.lib,user32.lib,advapi32.lib,comdlg32.lib,ole32.lib oledlg || exit 1
# WSOCK32.DLL (win32/sock/): Windows Sockets 1.1 vor gui/wsock.c
OL_V=sock
ol_dll wsock32 0x3A80000 kernel32.lib wsock32 || exit 1
# W32GDI.DLL (win32/gdi/): seltene Funktionen, EMF; laedt KERNEL32 bei Bedarf
OL_V=gdi
OL_F=-fpi87
ol_dll w32gdi 0x3900000 kernel32.lib,user32.lib,gdi32.lib,shell32.lib gdimisc gdipath gdiemf gdiwmf gdishell gdibrows gdisdk || exit 1
OL_F=
OL_V=ver
ol_dll version 0x3A00000 kernel32.lib version || exit 1
# WING32.DLL (win32/wing/): WinG fuer 32 Bit, auf den DIB-Abschnitten von GDI32
OL_V=wing
ol_dll wing32 0x3880000 kernel32.lib,gdi32.lib wing32 || exit 1
# RICHED32.DLL (win32/rich/): formatiertes Textfeld RICHEDIT
OL_V=rich
ol_dll riched32 0x3980000 kernel32.lib,user32.lib,gdi32.lib richtext richline richrtf richmain || exit 1
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/hellow.o gui/demo/hellow.c
nasm -f obj -o $B/w16crt.o gui/demo/w16crt.asm
python3 tools/w16imp.py $B/hellow.o $B/w16crt.o > $B/hellow.lnk
wlink option quiet format windows name $B/hellow.exe \
      option stack=8192, heapsize=1024 option nodefaultlibs \
      file $B/w16crt.o,$B/hellow.o @$B/hellow.lnk
# CPLRUN.EXE: Helfer der Systemsteuerung fuer fremde .CPL (Diskette 6),
# CPLTEST.CPL: Pruefmodul dazu (nur Platte, \DEMO)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -os -wx -we -i=$WATCOM/h/win \
    -fo=$B/cplrun.o gui/cplrun.c
python3 tools/w16imp.py $B/cplrun.o $B/w16crt.o > $B/cplrun.lnk
wlink option quiet format windows name $B/cplrun.exe \
      option stack=8192, heapsize=1024 option nodefaultlibs \
      file $B/w16crt.o,$B/cplrun.o @$B/cplrun.lnk
nasm -f obj -o $B/w16dll.o gui/demo/w16dll.asm
wcc -q -bt=windows -zW -zu -ms -s -zl -zls -2 -os -wx -we -i=$WATCOM/h/win \
    -fo=$B/cpltest.o gui/demo/cpltest.c
python3 tools/w16imp.py $B/cpltest.o $B/w16dll.o > $B/cpltest.lnk
wlink option quiet format windows dll name $B/cpltest.cpl \
      option heapsize=1024 option nodefaultlibs \
      file $B/w16dll.o,$B/cpltest.o @$B/cpltest.lnk
wrc -q -bt=windows -r -i=$B/icons -i=$WATCOM/h/win -fo=$B/cpltest.res gui/demo/cpltest.rc
wrc -q -bt=windows $B/cpltest.res $B/cpltest.cpl
# Pruefprogramm der Win16-Ergaenzungen nach Wine (nur Platte)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/w16test.o gui/demo/w16test.c
python3 tools/w16imp.py $B/w16test.o $B/w16crt.o > $B/w16test.lnk
wlink option quiet format windows name $B/w16test.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/w16test.o @$B/w16test.lnk
# Win32s: 32-Bit-Programm W32TEST.EXE und dieselbe Quelle fuer
# Win16 (W32TST16.EXE) zum Vergleich der Kosten (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -zl -zls -ox -wx -we -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32test.o tests/win32/w32test.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32test.exe \
      option nodefaultlibs, start=_start option stack=65536 file $B/w32test.o \
      library $WATCOM/lib386/nt/kernel32.lib,$WATCOM/lib386/nt/user32.lib,$WATCOM/lib386/nt/gdi32.lib
wcc -q -bt=windows -zW -ms -s -zl -zls -3 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/w32tst16.o tests/win32/w32test.c
python3 tools/w16imp.py $B/w32tst16.o $B/w16crt.o > $B/w32tst16.lnk
wlink option quiet format windows name $B/w32tst16.exe \
      option stack=8192, heapsize=1024 option nodefaultlibs \
      file $B/w16crt.o,$B/w32tst16.o @$B/w32tst16.lnk
# W32KTEST.EXE und W32KDLL.DLL: Pruefprogramm fuer KERNEL32, Lader und
# Ausnahmen (nur Platte, \DEMO), mit der C-Laufzeit von Open Watcom
W32T="-q -bt=nt -mf -3s -s -zl -zls -os -wx -we -i=$WATCOM/h/nt -i=$WATCOM/h"
wcc386 $W32T -fo=$B/w32kdll.o tests/win32/w32kdll.c
wlink option quiet format windows nt dll runtime windows=3.10 name $B/w32kdll.dll \
      option nodefaultlibs, offset=0x400000 @tests/win32/w32kdll.lnk file $B/w32kdll.o
wcc386 -q -bt=nt -mf -3s -s -os -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32ktest.o tests/win32/w32ktest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32ktest.exe \
      option stack=0x100000 file $B/w32ktest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,gdi32.lib,advapi32.lib
wrc -q -bt=nt -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/w32ktest.res tests/win32/w32ktest.rc $B/w32ktest.exe
# W32UTEST.EXE: USER32, GDI32, ADVAPI32 gegen Wine (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -os -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32utest.o tests/win32/w32utest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32utest.exe \
      option stack=0x40000 file $B/w32utest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,gdi32.lib,advapi32.lib
wrc -q -bt=nt -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/w32utest.res tests/win32/w32utest.rc $B/w32utest.exe
# W32ATEST.EXE: Pruefprogramm fuer OLEAUT32 (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -os -fpi87 -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32atest.o tests/win32/w32atest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32atest.exe \
      option stack=0x40000 file $B/w32atest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,oleaut32.lib,uuid.lib
# W32TTEST.EXE: Threads, Warten, Sperren (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -os -fpi87 -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32ttest.o tests/win32/w32ttest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32ttest.exe \
      option stack=0x40000 file $B/w32ttest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib
wcc386 -q -bt=nt -mf -3s -s -os -fpi87 -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32ptest.o tests/win32/w32ptest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32ptest.exe \
      option stack=0x40000 file $B/w32ptest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib
wcc386 -q -bt=nt -mf -3s -s -os -fpi87 -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32pcon.o tests/win32/w32pcon.c
wlink option quiet format windows nt runtime console=3.10 name $B/w32pcon.exe \
      option stack=0x40000 file $B/w32pcon.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib
# W32GTEST.EXE: Menues, Regionen, Kurven, EMF (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -os -fpi87 -wx -we -wcd=303 -wcd=202 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32gtest.o tests/win32/w32gtest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32gtest.exe \
      option stack=0x40000 file $B/w32gtest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,gdi32.lib,shell32.lib
# W32OTEST.EXE: OLE32 gegen Wine (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -os -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32otest.o tests/win32/w32otest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32otest.exe \
      option stack=0x40000 file $B/w32otest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,gdi32.lib,ole32.lib,uuid.lib
# W32CTEST.EXE: CRTDLL gegen Wine, ohne eigene Laufzeit (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -zl -zls -os -fpi87 -wx -we -wcd=303 -wcd=202 \
    -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/w32ctest.o tests/win32/w32ctest.c
sed -n "s/^export '*\([^'=]*\)'*='*\(_[A-Za-z0-9_]*\)'*.*/import '\2' crtdll.'\1'/p" $B/crt.lnk |
    grep -v '?' > $B/w32ctest.lnk
echo "option start='_start@0'" >> $B/w32ctest.lnk
wlink option quiet format windows nt runtime windows=3.10 name $B/w32ctest.exe \
      option nodefaultlibs option stack=0x20000 file $B/w32ctest.o @$B/w32ctest.lnk \
      libpath $WATCOM/lib386/nt library kernel32.lib,user32.lib
# W32VTEST.EXE: COMCTL32 gegen Wine (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -zl -zls -os -wx -we -wcd=303 -wcd=202 \
    -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/w32vtest.o tests/win32/w32vtest.c
{ sed -n "s/^export \([^=.]*\)[^=]*='\(.*\)'/import '\2' comctl32.'\1'/p" $B/cc.lnk
  echo "option start='_start@0'"; } > $B/w32vtest.lnk
wlink option quiet format windows nt runtime windows=3.10 name $B/w32vtest.exe \
      option nodefaultlibs option stack=0x20000 file $B/w32vtest.o @$B/w32vtest.lnk \
      libpath $WATCOM/lib386/nt library kernel32.lib,user32.lib,gdi32.lib,version.lib
wrc -q -bt=nt -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/w32vtest.res tests/win32/w32vtest.rc $B/w32vtest.exe
# W32LTEST.EXE: Listen, Baum, Karten, Spaltenkopf gegen Wine (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -zl -zls -os -wx -we -wcd=303 -wcd=202 \
    -i=$WATCOM/h/nt -i=$WATCOM/h -fo=$B/w32ltest.o tests/win32/w32ltest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32ltest.exe \
      option nodefaultlibs option stack=0x20000 file $B/w32ltest.o @$B/w32vtest.lnk \
      libpath $WATCOM/lib386/nt library kernel32.lib,user32.lib,gdi32.lib
# W32NTEST.EXE: WSOCK32 gegen Wine (nur Platte, \DEMO; Gegenstelle gegen.py)
wcc386 -q -bt=nt -mf -3s -s -os -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32ntest.o tests/win32/w32ntest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32ntest.exe \
      option stack=0x40000 file $B/w32ntest.o libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
      library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,wsock32.lib
# W32RTEST.EXE: RICHED32 gegen Wine (nur Platte, \DEMO)
wcc386 -q -bt=nt -mf -3s -s -os -wx -we -wcd=303 -i=$WATCOM/h/nt -i=$WATCOM/h \
    -fo=$B/w32rtest.o tests/win32/w32rtest.c
wlink option quiet format windows nt runtime windows=3.10 name $B/w32rtest.exe \
      option stack=0x20000 file $B/w32rtest.o libpath $WATCOM/lib386 \
      libpath $WATCOM/lib386/nt library clib3s.lib,kernel32.lib,user32.lib,gdi32.lib
# Pruefprogramm der Aufnahme in MMSYSTEM (nur Platte, docs/MULTIMEDIA.md)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/mmtest.o gui/demo/mmtest.c
python3 tools/w16imp.py $B/mmtest.o $B/w16crt.o > $B/mmtest.lnk
wlink option quiet format windows name $B/mmtest.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/mmtest.o @$B/mmtest.lnk
# Pruefprogramm fuer MSVIDEO samt Treiber-DLL (nur Platte, Stufe 7)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/vfwtest.o gui/demo/vfwtest.c
python3 tools/w16imp.py $B/vfwtest.o $B/w16crt.o > $B/vfwtest.lnk
wlink option quiet format windows name $B/vfwtest.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/vfwtest.o @$B/vfwtest.lnk
wcc -q -bt=windows -zW -zu -ms -s -zl -zls -2 -os -wx -we -i=$WATCOM/h/win \
    -fo=$B/vfwdrv.o gui/demo/vfwdrv.c
python3 tools/w16imp.py $B/vfwdrv.o $B/w16dll.o > $B/vfwdrv.lnk
wlink option quiet format windows dll name $B/vfwdrv.dll \
      option heapsize=1024 option nodefaultlibs \
      file $B/w16dll.o,$B/vfwdrv.o @$B/vfwdrv.lnk
# MSACM.DLL: ACM fuer Win16-Programme (gui/acm.c, docs/CODEC.md), 386-Code
# wegen der Dekoderbloecke; codreg/codblk noch einmal fuer SS ungleich DS
A="-q -bt=windows -zW -zu -ms -s -zl -zls -3 -DCPU386 -DCB_MULTI -os -wx -we -wcd=202 -i=$WATCOM/h/win"
wcc $A -zp2 -fo=$B/acm.o gui/acm.c
wcc $A -fo=$B/acmreg.o apps/codreg.c
wcc $A -fo=$B/acmblk.o apps/codblk.c
wcc $A -fo=$B/dllutil.o gui/dllutil.c
python3 tools/w16imp.py $B/acm.o $B/w16dll.o > $B/acm.lnk
awk '!/^#/{print "export " $1 "." $2}' gui/msacm.txt >> $B/acm.lnk
wlink disable 1121 option quiet format windows dll name $B/msacm.dll option stub=$B/nestub.exe, map=$B/acm.map \
      option modname=MSACM option nodefaultlibs @$B/acm.lnk \
      file $B/w16dll.o,$B/acm.o,$B/acmreg.o,$B/acmblk.o,$B/dllutil.o,$B/codthk.o
# WAVEDEC.DLL: derselbe Dienst fuer waveOut, MCI und AVI (gui/wavedec.c); NE-
# DLL fuer DosLoadModule wie die OS/2-Schicht, laeuft ohne WIN16.DLL
A="-q -bt=os2 -zu -ms -s -zl -zls -3 -DCPU386 -os -wx -we -wcd=202"
nasm -f obj -o $B/wavedeca.o gui/wavedeca.asm
wcc $A -fo=$B/wavedec.o gui/wavedec.c
wcc $A -fo=$B/wdreg.o apps/codreg.c
wcc $A -fo=$B/wdblk.o apps/codblk.c
wlink option quiet format os2 dll name $B/wavedec.dll option stub=$B/nestub.exe, map=$B/wavedec.map \
      option manyautodata, nodefaultlibs, modname=WAVEDEC export WAVEDEC.1 \
      file $B/wavedeca.o,$B/wavedec.o,$B/wdreg.o,$B/wdblk.o,$B/dllutil.o,$B/codthk.o
# Pruefprogramm dazu (nur Platte)
wcc -q -bt=windows -zW -ms -s -zl -zls -3 -ox -wx -we -zp2 -i=$WATCOM/h/win \
    -fo=$B/acmtest.o gui/demo/acmtest.c
{ python3 tools/w16imp.py $B/acmtest.o $B/w16crt.o
  awk '!/^#/{print "import " $1 " MSACM." $2}' gui/msacm.txt; } > $B/acmtest.lnk
wlink option quiet format windows name $B/acmtest.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/acmtest.o @$B/acmtest.lnk
# und fuer waveOut/MCI/sndPlaySound mit verdichtetem Ton
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -zp2 -i=$WATCOM/h/win \
    -fo=$B/wavetest.o gui/demo/wavetest.c
python3 tools/w16imp.py $B/wavetest.o $B/w16crt.o > $B/wavetest.lnk
wlink option quiet format windows name $B/wavetest.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/wavetest.o @$B/wavetest.lnk
# Pruefprogramm fuer NetBIOSCall (nur Platte, docs/NETBIOS-BOX.md N2e)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/nbw16.o gui/demo/nbw16.c
python3 tools/w16imp.py $B/nbw16.o $B/w16crt.o > $B/nbw16.lnk
wlink option quiet format windows name $B/nbw16.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/nbw16.o @$B/nbw16.lnk
# Win16-Gegenstelle zu CLIPTEST (nur Platte, docs/SDK-DDK.md)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/clipw16.o gui/demo/clipw16.c
python3 tools/w16imp.py $B/clipw16.o $B/w16crt.o > $B/clipw16.lnk
wlink option quiet format windows name $B/clipw16.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/clipw16.o @$B/clipw16.lnk
# Win16-Zubehoer aus osFree (osfree/README.md: Kartei, Paintbrush;
# BSD-3-Clause bzw. LGPL-2.1+), ohne die Watcom-Bibliotheken:
# osfree/w16libc.c + w16math.asm (eigener Code)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -os -wx -i=$WATCOM/h/win \
    -fo=$B/w16libc.o osfree/w16libc.c
nasm -f obj -o $B/w16math.o osfree/w16math.asm
osf_app() {     # osf_app NAME VERZ "EXPORTE" [CFLAGS]
    osf_n=$1; osf_d=$2; [ -d $osf_d ] || osf_d=osfree/$2; osf_cf=$4; osf_objs=""
    for osf_f in $osf_d/*.c; do
        osf_o=$B/osf_$(basename $osf_f .c).o
        wcc -q -bt=windows -zW -ms -s -zl -zls -2 -os $osf_cf -i=$WATCOM/h/win -i=$osf_d -fo=$osf_o $osf_f
        osf_objs="$osf_objs,$osf_o"
    done
    python3 tools/w16imp.py $(echo $osf_objs | tr , " ") $B/w16libc.o $B/w16crt.o > $B/$osf_n.lnk
    for osf_f in $3; do     # eigene Rueckrufe nicht importieren
        grep -v "^import $osf_f " $B/$osf_n.lnk > $B/$osf_n.lnk2 || true
        mv $B/$osf_n.lnk2 $B/$osf_n.lnk
        echo "export $osf_f" >> $B/$osf_n.lnk
    done
    wlink option quiet format windows name $B/$osf_n.exe \
          option stack=8192, heapsize=4096 option nodefaultlibs \
          file $B/w16crt.o$osf_objs,$B/w16libc.o,$B/w16math.o @$B/$osf_n.lnk
    wrc -q -bt=windows -r -i=$osf_d -i=$B/icons -i=$WATCOM/h/win -fo=$B/$osf_n.res $osf_d/*.rc
    wrc -q -bt=windows $B/$osf_n.res $B/$osf_n.exe
    rm -f $B/osf_*.o
}
osf_app cardfile cardfile "WNDPROC SEARCHDLGPROC ADDDLGPROC INDEXDLGPROC ABOUTDLGPROC"
osf_app pbrush pbrush "MAINWNDPROC CANVASWNDPROC PALETTEWNDPROC TOOLBOXWNDPROC SIZEDLGPROC" -DSTRICT
# Objekt-Manager: OLE-2- und OLE-1-Server fuer Pakete
osf_app packager gui/packager "WNDPROC INPUTPROC ICONPROC DDEPROC"
# OS/2-1.x-Schicht (docs/OS2-1X.md): DLLs wie bei OS/2 1.x, ein NE-Modul
# je DLL mit eigenen Daten je Prozess (manyautodata = MULTIPLEDATA);
# fehlende Funktionen als Stummel aus tools/os2stubs.py
O2FLAGS="-q -bt=os2 -ms -zu -2 -s -zl -zls -zp1 -os -wx -we -i=$B"
wcc $O2FLAGS -fo=$B/os2lib.o os2/os2lib.c
O2DLLS=""
for o2m in doscalls viocalls kbdcalls moucalls nls msg quecalls sesmgr nampipes moncalls netapi; do
    o2M=$(echo $o2m | tr a-z A-Z)
    wcc $O2FLAGS -fo=$B/os2_$o2m.o os2/$o2m.c
    o2src=os2/$o2m.c; o2obj=$B/os2_$o2m.o; o2ini=
    if [ $o2m = doscalls ]; then        # Stufe 4: Threads, Signale, Semaphoren ...
        wcc $O2FLAGS -fo=$B/os2_dosproc.o os2/dosproc.c
        wcc $O2FLAGS -fo=$B/os2_dosmisc.o os2/dosmisc.c     # Stufe 5
        o2src=$o2src,os2/dosproc.c,os2/dosmisc.c,os2/dosinit.asm; o2obj=$o2obj,$B/os2_dosproc.o,$B/os2_dosmisc.o
        nasm -f obj -o $B/os2_dosinit.o os2/dosinit.asm     # Umgebung je Prozess
        o2obj=$o2obj,$B/os2_dosinit.o; o2ini=" initinstance"
    fi
    o2imp=
    if [ $o2m = moncalls ]; then        # Tastaturmonitor sitzt in KBDCALLS.DLL
        o2imp="import ATMONREG KBDCALLS.201 import ATMONREAD KBDCALLS.202 import ATMONWRITE KBDCALLS.203"
    fi
    python3 tools/os2stubs.py $o2M os2/ordinals.txt $o2src $B/os2_${o2m}_s.asm $B/os2_$o2m.exp
    nasm -f obj -o $B/os2_${o2m}_s.o $B/os2_${o2m}_s.asm
    wlink option quiet format os2 dll$o2ini name $B/$o2m.dll option stub=$B/nestub.exe \
          option manyautodata, nodefaultlibs, modname=$o2M \
          file $o2obj,$B/os2_${o2m}_s.o,$B/os2lib.o $o2imp @$B/os2_$o2m.exp
    python3 tools/neconst.py $o2M os2/ordinals.txt $B/$o2m.dll || exit 1
    O2DLLS="$O2DLLS  $B/$o2m.dll $o2M.DLL"
done
# Systemmeldungen fuer DosGetMessage (os2/msg.c): Vorgabe deutsch, LANG=EN
python3 tools/mkmsg.py os2/msg/oso001_de.txt $B/oso001.msg
python3 tools/mkmsg.py os2/msg/oso001_en.txt $B/oso001en.msg
# Pruefprogramm mit dem OS/2-1.x-Laufzeitsystem von Watcom (tests/os2)
wcl -q -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2test.o -fe=$B/os2test.exe tests/os2/os2test.c
wcl -q -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/clibtest.o -fe=$B/clibtest.exe tests/os2/clibtest.c
wcl -q -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2thr.o -fe=$B/os2thr.exe tests/os2/os2thr.c
wcl -q -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2neu.o -fe=$B/os2neu.exe tests/os2/os2neu.c
wcl -q -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2race.o -fe=$B/os2race.exe tests/os2/os2race.c
wcl -q -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2dur.o -fe=$B/os2dur.exe tests/os2/os2dur.c
wcc -q -bt=os2 -ms -i=$WATCOM/h/os21x -fo=$B/nbos2.o tests/os2/nbos2.c   # NETAPI.DLL (NetBios*)
wlink option quiet system os2 name $B/nbos2.exe file $B/nbos2.o \
      import NETBIOSOPEN NETAPI.NETBIOSOPEN import NETBIOSCLOSE NETAPI.NETBIOSCLOSE \
      import NETBIOSENUM NETAPI.NETBIOSENUM import NETBIOSGETINFO NETAPI.NETBIOSGETINFO \
      import NETBIOSSUBMIT NETAPI.NETBIOSSUBMIT
# Test-AVI fuer MCI avivideo (MMTEST AVI, Medienwiedergabe; eigenes Bild
# und eigener Ton, MS Video 1 - docs/MULTIMEDIA.md Stufe 4)
python3 tools/mkavi.py $B/avitest.avi
python3 tools/mkavi.py --cvid $B/cvtest.avi   # Cinepak (Stufe 4 Schritt 2)
# Win16-Vergleichstests R_*.EXE (docs/WIN16-TEST.md): nur Exporte des
# Windows-3.1-SDK, damit sie unter echtem Windows 3.1 laden (--check31);
# dazu build/w16ref.img, eine Diskette fuer den Sollwert-Lauf
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
    -fo=$B/w16log.o gui/demo/w16log.c
for t in r_krnl r_user r_msg r_ctl r_dlg r_gdi r_txt r_mf r_prn r_pal r_ipc r_cls2 r_stg r_olesv r_ole r_disp r_tlb r_ell r_shr r_jrn r_pkg r_gap r_gd2 r_us2 r_kr2 r_pr2 r_ol2 r_mm r_fil runall; do
    wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
        -fo=$B/$t.o gui/demo/$t.c
    python3 tools/w16imp.py $B/$t.o $B/w16log.o $B/w16crt.o > $B/$t.lnk
    wlink option quiet format windows name $B/$t.exe \
          option stack=8192, heapsize=4096 option nodefaultlibs \
          file $B/w16crt.o,$B/$t.o,$B/w16log.o @$B/$t.lnk
done
# R_LIB: Start fest eingebundener DLLs (R_LIB1 -> R_LIB2, R_LIB3 lehnt ab)
for t in 1 2 3; do
    wcc -q -bt=windows -zW -zu -ms -s -zl -zls -2 -os -wx -we -wcd=303 -dLIBNR=$t -i=$WATCOM/h/win \
        -fo=$B/r_lib$t.o gui/demo/r_libd.c
    python3 tools/w16imp.py $B/r_lib$t.o $B/w16dll.o > $B/r_lib$t.lnk
    [ $t != 1 ] || echo "export WEP.1, LIB1GET.12" >> $B/r_lib$t.lnk
    [ $t = 2 ] || echo "import LIB2NEXT R_LIB2.LIB2NEXT" >> $B/r_lib$t.lnk
    wlink option quiet format windows dll name $B/r_lib$t.dll \
          option heapsize=1024 option nodefaultlibs \
          file $B/w16dll.o,$B/r_lib$t.o @$B/r_lib$t.lnk
done
for t in r_lib r_libx; do
    wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
        -fo=$B/$t.o gui/demo/$t.c
    python3 tools/w16imp.py $B/$t.o $B/w16log.o $B/w16crt.o > $B/$t.lnk
    if [ $t = r_lib ]; then
        echo "import LIB1GET R_LIB1.LIB1GET, LIB2GET R_LIB2.LIB2GET" >> $B/$t.lnk
    else
        echo "import LIB3GET R_LIB3.LIB3GET" >> $B/$t.lnk
    fi
    wlink option quiet format windows name $B/$t.exe \
          option stack=8192, heapsize=4096 option nodefaultlibs \
          file $B/w16crt.o,$B/$t.o,$B/w16log.o @$B/$t.lnk
done
wrc -q -bt=windows -i=$WATCOM/h/win -fo=$B/r_lib.res gui/demo/r_lib.rc $B/r_lib.exe
# R_WAIT: startet sich selbst als zweites Programm
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
    -fo=$B/r_wait.o gui/demo/r_wait.c
python3 tools/w16imp.py $B/r_wait.o $B/w16log.o $B/w16crt.o > $B/r_wait.lnk
wlink option quiet format windows name $B/r_wait.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/r_wait.o,$B/w16log.o @$B/r_wait.lnk
# XW_TEST: Win16 in eigenem Prozess (6.99): Zeit je Aufruf, Rechnen, Fehler
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
    -fo=$B/xw_test.o gui/demo/xw_test.c
python3 tools/w16imp.py $B/xw_test.o $B/w16crt.o > $B/xw_test.lnk
wlink option quiet format windows name $B/xw_test.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/xw_test.o @$B/xw_test.lnk
# R_USER hat zwei Symbole als Ressource (USER.Icon)
wrc -q -bt=windows -r -i=$B/icons -i=$WATCOM/h/win -fo=$B/r_user.res gui/demo/r_user.rc
wrc -q -bt=windows $B/r_user.res $B/r_user.exe
python3 tools/w16cov.py --check31 $B/r_krnl.exe $B/r_user.exe $B/r_msg.exe $B/r_ctl.exe $B/r_dlg.exe $B/r_gdi.exe $B/r_txt.exe $B/r_mf.exe $B/r_prn.exe $B/r_pal.exe $B/r_ipc.exe $B/r_cls2.exe $B/r_stg.exe $B/r_olesv.exe $B/r_ole.exe $B/r_disp.exe $B/r_tlb.exe $B/r_ell.exe $B/r_shr.exe $B/r_jrn.exe $B/r_pkg.exe $B/r_gap.exe $B/r_gd2.exe $B/r_us2.exe $B/r_kr2.exe $B/r_pr2.exe $B/r_ol2.exe $B/r_mm.exe $B/r_fil.exe $B/runall.exe
truncate -s 0 $B/w16ref.img
truncate -s 1474560 $B/w16ref.img
MTOOLS_SKIP_CHECK=1 mformat -i $B/w16ref.img -f 1440 -v W16REF ::
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_krnl.exe ::R_KRNL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_user.exe ::R_USER.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/xw_test.exe ::XW_TEST.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_msg.exe ::R_MSG.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ctl.exe ::R_CTL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_dlg.exe ::R_DLG.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_gdi.exe ::R_GDI.EXE
MTOOLS_SKIP_CHECK=1 mmd -i $B/w16ref.img ::GDI
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_txt.exe ::R_TXT.EXE
python3 tools/mkfon.py $B/r_test.fon
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_test.fon ::R_TEST.FON
python3 tools/mkttf.py $B/r_zus.ttf
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_zus.ttf ::R_ZUS.TTF
MTOOLS_SKIP_CHECK=1 mmd -i $B/w16ref.img ::TXT
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_mf.exe ::R_MF.EXE
MTOOLS_SKIP_CHECK=1 mmd -i $B/w16ref.img ::MF
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_prn.exe ::R_PRN.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_pal.exe ::R_PAL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ipc.exe ::R_IPC.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_gap.exe ::R_GAP.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_gd2.exe ::R_GD2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_us2.exe ::R_US2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ol2.exe ::R_OL2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_kr2.exe ::R_KR2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_pr2.exe ::R_PR2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_mm.exe ::R_MM.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_fil.exe ::R_FIL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_cls2.exe ::R_CLS2.EXE
for t in r_wait.exe r_lib.exe r_libx.exe r_lib1.dll r_lib2.dll r_lib3.dll; do
    MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/$t ::$(echo $t | tr a-z A-Z)
done
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_stg.exe ::R_STG.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_olesv.exe ::R_OLESV.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ole.exe ::R_OLE.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_disp.exe ::R_DISP.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_shr.exe ::R_SHR.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/runall.exe ::RUNALL.EXE
# Aufzeichnen/Abspielen: braucht echte Eingaben, nicht in RUNALL
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_jrn.exe ::R_JRN.EXE
# Pakete des Objekt-Managers, von Hand (GUI A:\R_PKG DATEI)
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_pkg.exe ::R_PKG.EXE
# Messprogramm fuer Ellipsen/Linienstile, nicht in RUNALL (WIN A:\R_ELL.EXE /X bzw. /S)
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ell.exe ::R_ELL.EXE

echo "Diskette (FAT12)"
IMG=$B/atdos-fd.img
export MTOOLS_SKIP_CHECK=1
truncate -s 0 $IMG
truncate -s 1474560 $IMG
dd if=$B/boot.bin of=$IMG conv=notrunc status=none
# beide FATs initialisieren: Medienbyte F0h, Cluster 1 = Ende
for fat in 1 10; do
    printf '\360\377\377' | dd of=$IMG bs=1 seek=$((fat * 512)) conv=notrunc status=none
done
# ATDOS.SYS als erste Datei, damit sie zusammenhaengend ab Cluster 2 liegt
# (der Bootsektor liest so viele Sektoren, wie die Datei gross ist)
cp $B/kernel.bin $B/ATDOS.SYS
mcopy -i $IMG $B/ATDOS.SYS ::ATDOS.SYS
mattrib -i $IMG +r +s +h ::ATDOS.SYS
# CONFIG.SYS (Vorlage mit Marken "REM @TREIBER x@"), CONFIG.TXT und HW.LST
# aus der Treiberliste tools/treiber.def - neue Treiber nur dort eintragen
python3 tools/mkhw.py tools/treiber.def CONFIG.SYS $B build.sh || exit 1
# alle uebrigen Dateien: Quelle Ziel (Stamm), dann \DOS
FILES="$B/task_cmd.exe CMD.EXE
       $B/CONFIG.SYS CONFIG.SYS  AUTOEXEC.CMD AUTOEXEC.CMD"
DOSFILES="$B/task_nc.exe NC.EXE  $B/CONFIG.TXT CONFIG.TXT  $B/CONFIGEN.TXT CONFIGEN.TXT  LINUX.MAC LINUX.MAC  $B/task_dmesg.exe DMESG.EXE  $B/task_cmdhelp.exe CMDHELP.EXE  $B/task_keyb.exe KEYB.EXE  $B/task_mem.exe MEM.EXE
       $B/task_more.exe MORE.EXE  $B/task_find.exe FIND.EXE  $B/task_grep.exe GREP.EXE
  $B/task_chkdsk.exe CHKDSK.EXE
       $B/task_attrib.exe ATTRIB.EXE  $B/task_move.exe MOVE.EXE  $B/task_deltree.exe DELTREE.EXE
       $B/task_label.exe LABEL.EXE
       $B/task_sort.exe SORT.EXE  $B/task_xcopy.exe XCOPY.EXE
       $B/task_format.exe FORMAT.EXE  $B/task_sys.exe SYS.EXE  $B/task_convert.exe CONVERT.EXE
       $B/task_edit.exe EDIT.EXE  $B/task_mode.exe MODE.EXE  $B/task_fdisk.exe FDISK.EXE  $B/task_cfdisk.exe CFDISK.EXE
       $B/task_diskcopy.exe DISKCOPY.EXE  $B/task_join.exe JOIN.EXE  $B/task_devload.exe DEVLOAD.EXE  $B/task_setup.exe SETUP.EXE
  $B/task_undel.exe UNDELETE.EXE  $B/task_scandisk.exe SCANDISK.EXE
  $B/task_print.exe PRINT.EXE  $B/task_at.exe AT.EXE  $B/task_taskman.exe TASKMAN.EXE  $B/task_firewall.exe FIREWALL.EXE  $B/task_hostname.exe HOSTNAME.EXE
       apps/dosbox.cmd DOSBOX.CMD"
# \DOS\SYSTEM: was das System nachlaedt (Treiber, IFS, Pruefprogramme, Belegungen)
# *.GDR (Ring-3-Teil der Grafiktreiber, 6.9) hier, die Treiber dazu sind auf
# Diskette 5; MGA.GDR auf 4, S3.GDR mit S3.SYS auf 8
SYSFILES="$B/task_newhw.exe NEWHW.EXE  $B/HW.LST HW.LST  $B/CONFIGEN.SYS CONFIGEN.SYS  $B/drv_aha154x.sys AHA154X.SYS  $B/drv_ide.sys IDE.SYS  $B/drv_mouse.sys MOUSE.SYS  $B/drv_ncr5380.sys NCR5380.SYS  $B/drv_ncr8xx.sys NCR8XX.SYS  $B/drv_aic7xxx.sys AIC7XXX.SYS  $B/drv_aic6360.sys AIC6360.SYS  $B/drv_am53c974.sys AM53C974.SYS  $B/drv_buslogic.sys BUSLOGIC.SYS  $B/drv_qlogic.sys QLOGIC.SYS  $B/drv_aha1740.sys AHA1740.SYS  $B/drv_ahci.sys AHCI.SYS  $B/drv_sb16.sys SB16.SYS  $B/drv_rtl8139.sys RTL8139.SYS  $B/drv_pcnet.sys PCNET.SYS  $B/drv_e1000.sys E1000.SYS  $B/net_ne2000.sys NE2000.SYS  $B/drv_vcom.sys VCOM.SYS  $B/drv_vsb.sys VSB.SYS  $B/drv_vems.sys VEMS.SYS  $B/drv_vega.sys VEGA.SYS  $B/drv_vcga.sys VCGA.SYS  $B/drv_vmouse.sys VMOUSE.SYS  $B/drv_vioblk.sys VIOBLK.SYS  $B/drv_vioscsi.sys VIOSCSI.SYS  $B/drv_pvscsi.sys PVSCSI.SYS  $B/drv_mptscsi.sys MPTSCSI.SYS  $B/drv_megasas.sys MEGASAS.SYS  $B/drv_nvme.sys NVME.SYS  $B/drv_vionet.sys VIONET.SYS  FIREWALL.INI FIREWALL.INI  HOSTS HOSTS
       $B/ifs_iso9660.ifs ISO9660.IFS  $B/task_ufat.exe UFAT.EXE  $B/task_ufat32.exe UFAT32.EXE
       $B/ifs_hpfs.ifs HPFS.IFS  $B/task_uhpfs.exe UHPFS.EXE  $B/hpfsboot.bin HPFSBOOT.BIN  $B/task_uext.exe UEXT.EXE  $B/extboot.bin EXTBOOT.BIN  $B/ifs_ext.ifs EXT.IFS
       $B/US.KBL US.KBL  $B/GB.KBL GB.KBL  $B/FR.KBL FR.KBL  $B/SP.KBL SP.KBL  $B/IT.KBL IT.KBL
       $B/DK.KBL DK.KBL  $B/NO.KBL NO.KBL  $B/SV.KBL SV.KBL  $B/PL.KBL PL.KBL"
python3 tools/mkaudio.py $B                # Klangbeispiele fuer PLAY
DEMOFILES="$B/bioscmp.com BIOSCMP.COM  $B/task_a.exe TASKA.EXE  $B/task_b.exe TASKB.EXE  $B/task_c.exe TASKC.EXE
       $B/task_graphics.exe GRAPHICS.EXE  $B/hello.com HELLO.COM  $B/boxtest.com BOXTEST.COM
       $B/ODE.MID ODE.MID  $B/ODE.IMF ODE.IMF"
# Werkzeuge der Setup-Diskette 2 (Packprogramme, GNU-Textwerkzeuge, ...)
# COMP.EXE seit 26.12.2026 hier (BUSLOGIC.SYS und QLOGIC.SYS auf Diskette 1)
# REPLACE.EXE und CALC.EXE seit 26.12.2026 hier (Diskette 2): 1 und 3
# waren voll
# TREE.EXE seit 31.12.2026, SUBST.EXE seit 01.01.2027 hier (Diskette 1 war voll)
# SEMTEST.EXE seit 01.01.2027 nur noch auf der Platte; dafuer ARP von Diskette 3,
# ANSI von 5 und LSOF von 7 hierher (Grafik im Fenster liess GUI.EXE,
# CONHOST.EXE und BOXCODE.BIN wachsen)
HDDOS="$B/task_arp.exe ARP.EXE  $B/task_ansi.exe ANSI.EXE  $B/task_lsof.exe LSOF.EXE  $B/task_subst.exe SUBST.EXE  $B/task_tree.exe TREE.EXE  $B/task_pstree.exe PSTREE.EXE  $B/task_calc.exe CALC.EXE  $B/task_sshkey.exe SSHKEY.EXE  $B/task_sftp.exe SFTP.EXE  $B/task_replace.exe REPLACE.EXE  $B/task_comp.exe COMP.EXE  $B/task_setver.exe SETVER.EXE  $B/task_klist.exe KLIST.EXE  $B/task_kdestroy.exe KDESTROY.EXE  $B/task_gzip.exe GZIP.EXE  $B/task_gunzip.exe GUNZIP.EXE  $B/task_tar.exe TAR.EXE  $B/task_zip.exe ZIP.EXE  $B/task_unzip.exe UNZIP.EXE  $B/task_unarj.exe UNARJ.EXE  $B/task_unzoo.exe UNZOO.EXE  $B/task_unlha.exe UNLHA.EXE  $B/task_7zdec.exe 7ZDEC.EXE  $B/task_lha.exe LHA.EXE  $B/task_arj.exe ARJ.EXE  $B/task_7za.exe 7ZA.EXE  $B/task_cat.exe CAT.EXE  $B/task_strings.exe STRINGS.EXE  $B/task_md5sum.exe MD5SUM.EXE  $B/task_sha1sum.exe SHA1SUM.EXE  $B/task_hexdump.exe HEXDUMP.EXE  $B/task_xxd.exe XXD.EXE  $B/task_loop.exe LOOP.EXE  $B/task_packdisk.exe PACKDISK.EXE  $B/task_mkdosimg.exe MKDOSIMG.EXE  $B/task_aweload.exe AWELOAD.EXE  $B/task_cut.exe CUT.EXE  $B/task_head.exe HEAD.EXE  $B/task_tail.exe TAIL.EXE  $B/task_wc.exe WC.EXE  $B/task_uniq.exe UNIQ.EXE  $B/task_tr.exe TR.EXE  $B/task_compress.exe COMPRESS.EXE  "
# Testprogramme (Setup-Diskette 2)
HDDEMO="$B/hellow.exe HELLOW.EXE  $B/cpltest.cpl CPLTEST.CPL  $B/w32test.exe W32TEST.EXE  $B/w32tst16.exe W32TST16.EXE  $B/w16test.exe W16TEST.EXE  $B/mmtest.exe MMTEST.EXE  $B/dosbench.com DOSBENCH.COM  $B/dosstruc.com DOSSTRUC.COM  $B/task_fragtest.exe FRAGTEST.EXE  $B/task_swptest.exe SWPTEST.EXE  $B/task_shrtest.exe SHRTEST.EXE  $B/task_nptest.exe NPTEST.EXE  $B/task_thrtest.exe THRTEST.EXE  $B/task_ipctest.exe IPCTEST.EXE  $B/task_os2ntest.exe OS2NTEST.EXE  $B/task_gtest.exe GTEST.EXE  $B/task_colors.exe COLORS.EXE  $B/task_mousetst.exe MOUSETST.EXE  $B/task_fputest.exe FPUTEST.EXE  $B/task_busy.exe BUSY.EXE  $B/task_joytest.exe JOYTEST.EXE  $B/bgtest.com BGTEST.COM $B/bankt.com BANKT.COM  $B/svbg.com SVBG.COM  $B/opltest.com OPLTEST.COM  $B/fpuprob.com FPUPROB.COM  $B/task_fpt.exe FPT.EXE  $B/fptv86.com FPTV86.COM  $B/vbetest.com VBETEST.COM  $B/task_vdemo.exe VDEMO.EXE"
# Startabbild der DOS-Box (Phase 3): 360-KB-Diskette mit FreeDOS-Bootsektor,
# KERNEL.SYS zuerst (der Bootsektor folgt der FAT-Kette), FreeCOM, BOXSHELL
echo "DOS-Box: Startabbild freedos.img"
nasm -f bin apps/boxshell.asm -o $B/boxshell.com
rm -f $B/freedos.img
mformat -i $B/freedos.img -C -f 360 -B freedos/fat12com.bin -v FREEDOS ::
for f in KERNEL.SYS COMMAND.COM CONFIG.SYS COUNTRY.SYS; do
    mcopy -i $B/freedos.img freedos/$f ::$f
done
mcopy -i $B/freedos.img $B/boxshell.com ::BOXSHELL.COM
nasm -f bin apps/atbox.asm -o $B/atbox.sys     # damit FreeDOS die UMBs nimmt
nasm -f bin apps/lock.asm -o $B/lock.com       # LOCK/UNLOCK wie MS-DOS 7
nasm -f bin -DUNLOCK apps/lock.asm -o $B/unlock.com
nasm -f bin apps/winldr.asm -o $B/winldr.com     # Windows 3.1 statt DOSX
mcopy -i $B/freedos.img $B/atbox.sys ::ATBOX.SYS
BOXFILES="$B/atdoscm.sys ATDOSCM.SYS  atdoscm/CONFIG.SYS CONFIG.SYS  atdoscm/CONFIG.WIN CONFIG.WIN  $B/boxshell.com BOXSHELL.COM  $B/atbox.sys ATBOX.SYS  $B/winldr.com WINLDR.COM  freedos/COMMAND.COM COMMAND.COM  freedos/MEM.EXE MEM.EXE  freedos/MEM.DE MEM.DE  freedos/DOSBOX.INI DOSBOX.INI  freedos/BOXAUTO.BAT BOXAUTO.BAT  freedos/README.txt README.TXT  freedos/COPYING COPYING"
# Diskette 3 (Diskette 2 ist voll): FreeDOS-Abbild (Rueckfall, DOS_KERNEL=
# FREEDOS.IMG), LOCK/UNLOCK; COMMAND.COM 4.0 (msdos4/, MIT) seit
# 24.12.2026 auf Diskette 5 (GUI.EXE wuchs)
HDMDOS="$B/freedos.img FREEDOS.IMG  $B/lock.com LOCK.COM  $B/unlock.com UNLOCK.COM"
# GW-BASIC (MIT, gwbasic/README.txt) fuer die Box: Diskette 3 ist voll,
# daher Diskette 5 (21.12.2026)
HDMDOS5="msdos4/COMMAND4.COM COMMAND4.COM  msdos4/README.txt COMMAND4.TXT  msdos4/LICENSE COMMAND4.LIC  gwbasic/GWBASIC.EXE GWBASIC.EXE  gwbasic/LICENSE GWBASIC.LIC"
# Diskette 3, \DOS (Disketten 1 und 2 sind voll): NET mit Unterbefehlen
# Hilfsprogramme, die nur andere aufrufen (wie U*.EXE): \DOS\SYSTEM
# seit 15.12.2026 abends leer: NET1/REGSRV auf Diskette 5 (TYPELIB im
# GUI.EXE, Diskette 3 war voll)
HDSYS3="$B/drv_viorng.sys VIORNG.SYS  $B/comctl32.dll COMCTL32.DLL  $B/ps.pdr PS.PDR  $B/dotmatrx.pdr DOTMATRX.PDR  $B/w32gdi.dll W32GDI.DLL"   # Druckmodule (Druck-DDI, 17.12.2026); Win32s-DLLs seit 26.12.2026, Diskette 6 war voll
# Diskette 6, \DOS\SYSTEM: Win16-Schicht der GUI.EXE (6.8, 25.12.2026)
HDSYS6="$B/win16.dll WIN16.DLL  $B/task_w16proc.exe W16PROC.EXE  $B/win32s.dll WIN32S.DLL  $B/kernel32.dll KERNEL32.DLL  $B/crtdll.dll CRTDLL.DLL  $B/ole32.dll OLE32.DLL  $B/oleaut32.dll OLEAUT32.DLL  $B/oledlg.dll OLEDLG.DLL  $B/wsock32.dll WSOCK32.DLL  $B/version.dll VERSION.DLL  $B/wing32.dll WING32.DLL"   # die letzten drei von Diskette 3 (voll, 31.12.2026)
# Diskette 4, \DOS\SYSTEM: weitere Netzkarten (Diskette 1 ist voll; SETUP
# probiert sie nach dem Kopieren vom Ziel aus, probe_late in task_setup.c)
# Diskette 5 (12.12.2026, Entscheidung des Nutzers): Dateisystem-Module
# und ihre Werkzeuge - EXT.IFS (bis 17.12.2026 EXT2.IFS) mit Journal
# passte nicht mehr auf 4;
# seit 15.12.2026 auch W32.SYS und CIRRUS.SYS (Diskette 4 ist voll).
# Seit 15.12.2026 abends liegen HPFS.IFS, UHPFS.EXE, HPFSBOOT.BIN und
# UEXT.EXE (bis 17.12.2026 UEXT2.EXE) auf Diskette 1 (SETUP formatiert
# HPFS-Partitionen aus FDISK, FORMAT /FS:EXT2 von der Notfalldiskette,
# Wunsch des Nutzers), seit 17.12.2026 auch EXTBOOT.BIN (SYS); dafuer
# kam die CA-Liste CACERT.PEM (TLS, MPL-2.0) hierher; seit 17.12.2026
# abends auch EXT.IFS auf Diskette 1 (SETUP bietet ext ohne
# Diskettenwechsel an, Entscheidung des Nutzers), dafuer FC.EXE hierher
HDSYS5="$B/codec/oldvid.cod OLDVID.COD  $B/codec/msmpeg4.cod MSMPEG4.COD  $B/drv_ess.sys ESS.SYS  $B/drv_gus.sys GUS.SYS  $B/net_tcpip.sys TCPIP.SYS  $B/drv_usbd.sys USBD.SYS  $B/drv_ehci.sys EHCI.SYS  $B/drv_uhci.sys UHCI.SYS  $B/drv_ohci.sys OHCI.SYS  $B/drv_usbstor.sys USBSTOR.SYS  $B/drv_usbhid.sys USBHID.SYS  $B/drv_usbser.sys USBSER.SYS  $B/drv_usbprint.sys USBPRINT.SYS  $B/task_net1.exe NET1.EXE  $B/task_uextcv.exe UEXTCV.EXE  $B/task_regsrv.exe REGSRV.EXE  $B/ifs_exfat.ifs EXFAT.IFS  $B/task_uexfat.exe UEXFAT.EXE  $B/drv_w32.sys W32.SYS  $B/drv_cirrus.sys CIRRUS.SYS  $B/drv_s3virge.sys S3VIRGE.SYS  $B/drv_mach64.sys MACH64.SYS  $B/drv_emu387.sys EMU387.SYS  $B/drv_pcmcia.sys PCMCIA.SYS  $B/drv_ecc.sys ECC.SYS  $B/drv_vne2000.sys VNE2000.SYS  $B/drv_vnetbios.sys VNETBIOS.SYS  $B/cacert.pem CACERT.PEM$O2DLLS"
# Startcode fuer exFAT (SYS ueber UEXFAT /BOOT) nur im Bau mit EXFAT_RW:
# ein Startlaufwerk muss beschreibbar sein (docs/EXFAT-BOOT.md, 17.12.2026)
[ -n "$XFRW" ] && HDSYS5="$HDSYS5  $B/exfatboot.bin EXFATBOO.BIN"
HDSYS4="$B/codec/wave.cod WAVE.COD  $B/avi.rdr AVI.RDR  $B/net_wd8003.sys WD8003.SYS  $B/net_3c503.sys 3C503.SYS  $B/net_3c509.sys 3C509.SYS  $B/net_pcnetisa.sys PCNETISA.SYS  $B/drv_e100.sys E100.SYS  $B/drv_tulip.sys TULIP.SYS  $B/drv_rhine.sys RHINE.SYS  $B/drv_epic.sys EPIC.SYS  $B/drv_dp83815.sys DP83815.SYS   $B/drv_vioser.sys VIOSER.SYS  $B/task_qemuga.exe QEMUGA.EXE  $B/drv_vioball.sys VIOBAL.SYS  $B/drv_mga.sys MGA.SYS  $B/mga.gdr MGA.GDR  $B/drv_wss.sys WSS.SYS  $B/drv_pas16.sys PAS16.SYS  $B/drv_wd33c93.sys WD33C93.SYS"
# Symbole: bis 17.12.2026 als .ICO-Dateien in \DOS, jetzt im Programm
# (oben, icons_of); HDGUI3 bleibt fuer weitere Dateien der Oberflaeche
HDGUI3=""
# seit 26.12.2026 (6.8) PLAY (vorher Diskette 5)
HDDOS3="$B/task_route.exe ROUTE.EXE  $B/task_mixer.exe MIXER.EXE  $B/task_watch.exe WATCH.EXE  $B/gui.exe GUI.EXE"
# Seit 17.12.2026 spaet (Diskette 1 hatte 1 KB frei, Entscheidung des
# Nutzers: Kern-OS bleibt auf 1, Zusatzwerkzeuge wandern) auch die
# Netzprogramme samt TCPIP.SYS (Kartentreiber bleiben fuer die Erkennung
# auf 1), FM, LESS, PLAY und MIXER hier
# Diskette 5 (\DOS): PSTREE/TOP seit 14.12.2026 (Diskette 3 mit den
# Metadatei-Saetzen im GUI.EXE wieder voll, Diskette 4 ebenso), PS dazu
# (14.12.2026, Lader selbstladender Module, REGSRV passte nicht mehr),
# SYSINFO dazu (14.12.2026 abends, OLE 2 im GUI.EXE), NET dazu
# (14.12.2026, Systempalette mit Windows-Plaetzen im GUI.EXE), CONHOST
# mit den Verbunddateien (OLE 2 Stufe 2), CALC mit dem OLE-Querruf, CLOCK
# mit dem Standard-Handler, CONTROL mit den Monikern, WINFILE mit
# OLE2DISP/OLE2NLS (15.12.2026), NOTEPAD mit der schnelleren Videoausgabe
# (22.12.2026)
HDDOS5="$B/task_whois.exe WHOIS.EXE  $B/task_clock.exe CLOCK.EXE  $B/task_choice.exe CHOICE.EXE  $B/task_notepad.exe NOTEPAD.EXE  $B/task_ps.exe PS.EXE  $B/task_less.exe LESS.EXE $B/task_fm.exe FM.EXE $B/task_fc.exe FC.EXE  $B/task_ping.exe PING.EXE $B/task_ipconfig.exe IPCONFIG.EXE $B/task_wget.exe WGET.EXE $B/task_ftp.exe FTP.EXE  $B/task_netbios.exe NETBIOS.EXE $B/task_smbcli.exe SMBCLI.EXE $B/task_netstat.exe NETSTAT.EXE  $B/task_cdplay.exe CDPLAY.EXE  $B/task_printman.exe PRINTMAN.EXE  $B/task_sysinfo.exe SYSINFO.EXE  $B/task_conhost.exe CONHOST.EXE  $B/task_net.exe NET.EXE  $B/task_control.exe CONTROL.EXE  $B/task_winfile.exe WINFILE.EXE  $B/task_regedit.exe REGEDIT.EXE  $B/pbrush.exe PBRUSH.EXE"
# Diskette 4 (Platz, 07.12.2026, zweimal am 08.12.2026, 09.12.2026 und 12.12.2026 (TIMEOUT/UPTIME, dann SHARE, dann XARGS/SEQ/SLEEP, dann TOUCH/TEE mit dem GDI-Umbau, 13.12.2026 ARP/ROUTE, 14.12.2026 KILL mit den selbstladenden Programmen): Diskette 3 war mit dem groesseren GUI.EXE voll;
# NC/TELNET seit 09.12.2026 hier: Diskette 1 war mit APM im Kernel voll)
HDDOS4="  $B/task_top.exe TOP.EXE  $B/task_dd.exe DD.EXE  $B/task_kill.exe KILL.EXE  $B/task_power.exe POWER.EXE  $B/task_nslookup.exe NSLOOKUP.EXE  $B/task_telnet.exe TELNET.EXE  $B/task_free.exe FREE.EXE $B/task_uname.exe UNAME.EXE $B/task_base64.exe BASE64.EXE $B/task_sha256sum.exe SHA256SUM.EXE  $B/task_diff.exe DIFF.EXE  $B/task_patch.exe PATCH.EXE  $B/task_sed.exe SED.EXE  $B/task_hexedit.exe HEXEDIT.EXE  $B/task_reg.exe REG.EXE  $B/task_taskmgr.exe TASKMGR.EXE  $B/task_winhelp.exe WINHELP.EXE  $B/task_timeout.exe TIMEOUT.EXE $B/task_share.exe SHARE.EXE $B/task_xargs.exe XARGS.EXE $B/task_seq.exe SEQ.EXE $B/task_sleep.exe SLEEP.EXE $B/task_touch.exe TOUCH.EXE $B/task_tee.exe TEE.EXE $B/task_du.exe DU.EXE $B/task_df.exe DF.EXE $B/task_where.exe WHERE.EXE $B/task_tracert.exe TRACERT.EXE  "
# Diskette 6 (23.12.2026): die Sprachteile der Programme (nls/) machten 2 bis
# 5 zu gross; dafuer diese Programme und die Klaenge hierher
HDDOS6="$B/task_uptime.exe UPTIME.EXE  $B/task_sntp.exe SNTP.EXE  $B/task_backup.exe BACKUP.EXE  $B/task_restore.exe RESTORE.EXE
       $B/task_dig.exe DIG.EXE  $B/task_logon.exe LOGON.EXE  $B/task_kinit.exe KINIT.EXE
       $B/task_progman.exe PROGMAN.EXE  $B/task_atsaver.exe ATSAVER.SCR  $B/task_ctlsys.exe CTLSYS.EXE  $B/task_ctldesk.exe CTLDESK.EXE  $B/task_cfgedit.exe CFGEDIT.EXE  $B/task_ugrow.exe UGROW.EXE  $B/cplrun.exe CPLRUN.EXE
       $B/task_corefont.exe COREFONT.EXE  $B/BELL.WAV BELL.WAV
       $B/NOTICE.WAV NOTICE.WAV  $B/STOP.WAV STOP.WAV  $B/QUESTION.WAV QUESTION.WAV
       $B/STAR.WAV STAR.WAV  $B/ATSTART.WAV ATSTART.WAV  $B/ATEND.WAV ATEND.WAV"
# CMP.EXE seit 28.12.2026 hier (BOXCODE.BIN wuchs, Diskette 7 war voll)
HDDOS6="$HDDOS6  $B/task_cmp.exe CMP.EXE"
HDSYS6="$HDSYS6  $B/task_thumb.exe THUMB.EXE"
HDDOS6="$HDDOS6  $B/task_defrag.exe DEFRAG.EXE  $B/task_zoo.exe ZOO.EXE"  # von 8, AV.COD wuchs um AC-3 (31.12.)
HDDOS6="$HDDOS6  $B/task_diskcomp.exe DISKCOMP.EXE  $B/task_eject.exe EJECT.EXE  $B/task_vesa.exe VESA.EXE"  # Diskette 1 war voll (31.12.)
# Diskette 7 (26.12.2026, 6.8): Zubehoer der Oberflaeche - mit WRITE und
# RECORDER waren die Disketten 1 bis 6 voll; DISKMAN und DEVMGR von 6
# Diskette 7, \DOS\SYSTEM: OS/2-1.x-Schicht, seit 27.12.2026 dort Neues
HDSYS7="$B/drv_vmtools.sys VMTOOLS.SYS  $B/task_fapi32s.exe FAPI32S.EXE  $B/task_fapi32w.exe FAPI32W.EXE  $B/boxcode.bin BOXCODE.BIN  $B/procfs.bin PROCFS.BIN  $B/oso001.msg OSO001.MSG  $B/oso001en.msg OSO001EN.MSG"
HDDOS7="$B/task_vmtools.exe VMTOOLS.EXE  $B/task_msd.exe MSD.EXE  $B/task_ssh.exe SSH.EXE  $B/task_scp.exe SCP.EXE  $B/task_lpr.exe LPR.EXE  $B/task_xz.exe XZ.EXE  $B/task_unxz.exe UNXZ.EXE  $B/task_xzcat.exe XZCAT.EXE  $B/task_split.exe SPLIT.EXE
       $B/task_paste.exe PASTE.EXE  $B/task_comm.exe COMM.EXE  $B/task_nl.exe NL.EXE
       $B/task_fold.exe FOLD.EXE  $B/task_tac.exe TAC.EXE  $B/task_column.exe COLUMN.EXE  $B/task_stat.exe STAT.EXE
       $B/task_file.exe FILE.EXE  $B/task_iconv.exe ICONV.EXE  $B/task_lspci.exe LSPCI.EXE
       $B/task_bzip2.exe BZIP2.EXE  $B/task_bunzip2.exe BUNZIP2.EXE  $B/task_bzcat.exe BZCAT.EXE  $B/task_expand.exe EXPAND.EXE  $B/task_ctlmidi.exe CTLMIDI.EXE  $B/task_ctlawe.exe CTLAWE.EXE  $B/task_write.exe WRITE.EXE  $B/task_recorder.exe RECORDER.EXE  $B/task_calendar.exe CALENDAR.EXE
       $B/task_terminal.exe TERMINAL.EXE  $B/task_charmap.exe CHARMAP.EXE  $B/task_pifedit.exe PIFEDIT.EXE  $B/task_sol.exe SOL.EXE
       $B/task_clipbrd.exe CLIPBRD.EXE  $B/packager.exe PACKAGER.EXE
       $B/task_diskman.exe DISKMAN.EXE  $B/task_devmgr.exe DEVMGR.EXE

       $B/atdosde.hlp ATDOSDE.HLP  $B/atdosen.hlp ATDOSEN.HLP"
# Diskette 8 (29.12.2026, 6.9): 1 bis 7 waren voll; S3-Treiber, dazu Zubehoer,
# Ton, SSH-Server und Netzwerkzeuge von 1 und 3 bis 7. Neues zuerst hierher
HDSYS8="$B/pcl.pdr PCL.PDR  $B/drv_xhci.sys XHCI.SYS  $B/drv_vmxnet3.sys VMXNET3.SYS  $B/riched32.dll RICHED32.DLL  $B/cl.gdr CL.GDR  $B/m64.gdr M64.GDR  $B/drv_au8830.sys AU8830.SYS  $B/drv_ymf7xx.sys YMF7XX.SYS  $B/drv_awe64d.sys AWE64D.SYS  $B/drv_solo1.sys SOLO1.SYS  $B/drv_cmi8x38.sys CMI8X38.SYS  $B/drv_es137x.sys ES137X.SYS  $B/drv_ac97.sys AC97.SYS  $B/drv_hda.sys HDA.SYS  $B/drv_s3.sys S3.SYS  $B/s3.gdr S3.GDR  $B/drv_vmsvga.sys VMSVGA.SYS  $B/drv_tdfx.sys TDFX.SYS  $B/tdfx.gdr TDFX.GDR  $B/s3v.gdr S3V.GDR  $B/w32.gdr W32.GDR  $B/codec/mp3.cod MP3.COD  $B/msacm.dll MSACM.DLL  $B/wavedec.dll WAVEDEC.DLL  $B/audio.rdr AUDIO.RDR  $B/mpeg.rdr MPEG.RDR  $B/codec/mpeg1.cod MPEG1.COD  codec/av/AV.COD AV.COD  codec/av/README.txt AVCODEC.TXT  LICENSES/LGPL-2.1.txt AVCODEC.LIC"
HDDOS8="$B/task_play.exe PLAY.EXE  $B/task_codecs.exe CODECS.EXE  $B/task_ctlcodec.exe CTLCODEC.EXE  $B/task_popup.exe POPUP.EXE
       $B/task_soundrec.exe SOUNDREC.EXE  $B/task_cdplayer.exe CDPLAYER.EXE  $B/task_player.exe PLAYER.EXE  $B/task_tcpdump.exe TCPDUMP.EXE
       $B/task_curl.exe CURL.EXE  $B/task_gpupdate.exe GPUPDATE.EXE  $B/task_domjoin.exe DOMJOIN.EXE  $B/task_sshd.exe SSHD.EXE  $B/task_sshsrv.exe SSHSRV.EXE
       $B/task_sshuser.exe SSHUSER.EXE  $B/task_sshdom.exe SSHDOM.EXE  $B/cardfile.exe CARDFILE.EXE  $B/task_reversi.exe REVERSI.EXE  $B/task_winmine.exe WINMINE.EXE"
# Win16-Oberflaeche (GUI.EXE, HELLOW.EXE, COREFONT.EXE) auf Platte und
# Disketten; die CI baut den Zweig 6.4 mit WITH_GUI=0 (Freigabe ohne GUI,
# Entscheidung des Nutzers 26.11.2026). Gebaut wird sie trotzdem.
WITH_GUI=${WITH_GUI:-1}
if [ "$WITH_GUI" = 0 ]; then
    HDDEMO=$(echo "$HDDEMO" | sed 's|[^ ]*/hellow\.exe HELLOW\.EXE||; s|[^ ]*/w16test\.exe W16TEST\.EXE||; s|[^ ]*/mmtest\.exe MMTEST\.EXE||; s|[^ ]*/task_gtest\.exe GTEST\.EXE||')
    HDDOS=$(echo "$HDDOS" | sed 's|[^ ]*/task_calc\.exe CALC\.EXE||')
    HDDOS4=$(echo "$HDDOS4" | sed 's|[^ ]*/task_corefont\.exe COREFONT\.EXE||; s|[^ ]*/task_taskmgr\.exe TASKMGR\.EXE||; s|[^ ]*/task_winhelp\.exe WINHELP\.EXE||')
    HDDOS3=$(echo "$HDDOS3" | sed 's|[^ ]*/gui\.exe GUI\.EXE||; s|[^ ]*/task_winfile\.exe WINFILE\.EXE||; s|[^ ]*/task_clock\.exe CLOCK\.EXE||; s|[^ ]*/task_calc\.exe CALC\.EXE||; s|[^ ]*/task_sysinfo\.exe SYSINFO\.EXE||; s|[^ ]*/task_conhost\.exe CONHOST\.EXE||; s|[^ ]*/task_control\.exe CONTROL\.EXE||')
    HDDOS5=$(echo "$HDDOS5" | sed 's|[^ ]*/task_notepad\.exe NOTEPAD\.EXE||; s|[^ ]*/task_printman\.exe PRINTMAN\.EXE||; s|[^ ]*/task_soundrec\.exe SOUNDREC\.EXE||; s|[^ ]*/task_cdplayer\.exe CDPLAYER\.EXE||; s|[^ ]*/task_sysinfo\.exe SYSINFO\.EXE||; s|[^ ]*/task_conhost\.exe CONHOST\.EXE||; s|[^ ]*/task_calc\.exe CALC\.EXE||; s|[^ ]*/task_clock\.exe CLOCK\.EXE||; s|[^ ]*/task_control\.exe CONTROL\.EXE||; s|[^ ]*/task_winfile\.exe WINFILE\.EXE||; s|[^ ]*/cardfile\.exe CARDFILE\.EXE||; s|[^ ]*/reversi\.exe REVERSI\.EXE||; s|[^ ]*/winmine\.exe WINMINE\.EXE||; s|[^ ]*/pbrush\.exe PBRUSH\.EXE||')
    HDGUI3=""
    HDSYS3="$B/drv_viorng.sys VIORNG.SYS"
    HDSYS6=""
    HDDOS7="$B/task_ssh.exe SSH.EXE  $B/task_sftp.exe SFTP.EXE  $B/task_scp.exe SCP.EXE  $B/task_sshkey.exe SSHKEY.EXE"
    HDDOS8="$B/task_watch.exe WATCH.EXE  $B/task_play.exe PLAY.EXE  $B/task_codecs.exe CODECS.EXE  $B/task_ctlcodec.exe CTLCODEC.EXE  $B/task_mixer.exe MIXER.EXE  $B/task_curl.exe CURL.EXE  $B/task_tcpdump.exe TCPDUMP.EXE"
    echo "ohne GUI (WITH_GUI=0)"
fi
# Diskette 1 (startfaehig, Notfall): System, Werkzeuge in \DOS, Treiber;
# Diskette 2: DOS-Box, Zeichensaetze, Packprogramme, Demos. Die Platte
# bekommt beides (copy_files + copy_extra), SETUP.EXE kopiert dasselbe.
CPFILES=""
for f in freedos/cp/CP*.FNT; do CPFILES="$CPFILES $f $(basename $f)"; done
# CA-Liste (Diskette 5, bis 15.12.2026 Diskette 1) ohne Namen und Fingerabdruecke (TLS liest nur
# die BEGIN/END-Bloecke, tls.c ca_find; spart ~22 KB, 11.12.2026); Kopf
# mit Quelle und Stand (## ...) bleibt
awk '/^##/ || /^-----BEGIN/ {i=1} i {print} /^-----END/ || /^##/ {i=0}' certs/cacert.pem > $B/cacert.pem
# Textprogramme nach \DOS\COMMAND (6.10, wie Windows 9x), Programme der
# Oberflaeche und Daten bleiben in \DOS: tools/comdir.py entscheidet am
# FX-Kopf, die Listen oben nennen weiter nur \DOS
COMDIR=$(python3 tools/comdir.py $DOSFILES $HDDOS $HDDOS3 $HDDOS4 $HDDOS5 $HDDOS6 $HDDOS7 $HDDOS8) || exit 1
copy_files() {   # Ziel-Laufwerk fuer mcopy, z. B. "-i atdos-fd.img ::"
    copy_list "$FILES" ""
    mmd $TARGET "${TO}DOS" "${TO}DOS/COMMAND" "${TO}DOS/SYSTEM" "${TO}DOS/SYSTEM/SFBANK"
    copy_list "$DOSFILES" "DOS/"
    copy_list "$SYSFILES" "DOS/SYSTEM/"
}
copy_extra() {
    mmd $TARGET "${TO}DOS/MDOS" "${TO}DEMO"
    copy_list "$BOXFILES" "DOS/MDOS/"
    copy_list "$CPFILES" "DOS/SYSTEM/"
    copy_list "$HDDOS" "DOS/"
    copy_list "$DEMOFILES" "DEMO/"
    copy_list "$B/SOUND.WAV SOUND.WAV" "DEMO/"
    copy_list "$HDDEMO" "DEMO/"
}
copy_list() {
    sub=$2
    set -- $1
    while [ $# -gt 0 ]; do
        s=$sub
        [ "$sub" = DOS/ ] && case "$COMDIR" in *" $2 "*) s=DOS/COMMAND/ ;; esac
        mcopy -o $TARGET "$1" "$TO$s$2"
        shift 2
    done
}
TARGET="-i $IMG" TO="::" copy_files
# Diskette 1 laedt HPFS.IFS (liegt seit 15.12.2026 dort): HPFS-Partitionen
# bekommen beim Start von Diskette ihre Buchstaben in Plattenreihenfolge
# (vom Nutzer gemeldet, 17.12.2026: sonst fehlte C:, cfg_hpfs_line);
# Festplattenabbilder behalten die REM-Zeile
sed 's/^REM IFS=HPFS\.IFS/IFS=HPFS.IFS/' $B/CONFIG.SYS > $B/config.fd
grep -q '^IFS=HPFS\.IFS' $B/config.fd || { echo "build.sh: REM IFS=HPFS.IFS fehlt in CONFIG.SYS"; exit 1; }
mcopy -o -i $IMG $B/config.fd ::CONFIG.SYS
mcopy -i $IMG $B/atsys.com ::ATSYS.COM
# Startdatei der Diskette 1 ruft SETUP auf (SETUP laesst die Zeile weg)
{ cat AUTOEXEC.CMD; printf 'SETUP /START\r\n'; } > $B/autoexec.fd
mcopy -o -i $IMG $B/autoexec.fd ::AUTOEXEC.CMD
mlabel -i $IMG '::AT-DOS 1'
# Diskette 2 (nicht startfaehig)
IMG2=$B/atdos-fd2.img
rm -f $IMG2
mformat -i $IMG2 -C -f 1440 -v 'AT-DOS 2' ::
mmd -i $IMG2 ::DOS ::DOS/COMMAND ::DOS/SYSTEM
TARGET="-i $IMG2" TO="::" copy_extra
# Diskette 3 (nicht startfaehig, Erlaubnis des Nutzers: weitere Disketten,
# wenn 2 nicht reichen)
IMG3=$B/atdos-fd3.img
rm -f $IMG3
mformat -i $IMG3 -C -f 1440 -v 'AT-DOS 3' ::
mmd -i $IMG3 ::DOS ::DOS/COMMAND ::DOS/MDOS ::DOS/SYSTEM
TARGET="-i $IMG3" TO="::" copy_list "$HDGUI3" "DOS/"
TARGET="-i $IMG3" TO="::" copy_list "$HDMDOS" "DOS/MDOS/"
TARGET="-i $IMG3" TO="::" copy_list "$HDDOS3" "DOS/"
TARGET="-i $IMG3" TO="::" copy_list "$HDSYS3" "DOS/SYSTEM/"
# Diskette 4: freie Schriften der Oberflaeche (fonts/, SIL OFL 1.1,
# Wunsch des Nutzers 05.12.2026: ganz ohne Core Fonts geht es nicht)
FONTFILES=""
for f in fonts/*.TTF fonts/OFL.TXT fonts/README.txt; do
    FONTFILES="$FONTFILES $f $(basename $f | tr a-z A-Z)"
done
IMG4=$B/atdos-fd4.img
rm -f $IMG4
mformat -i $IMG4 -C -f 1440 -v 'AT-DOS 4' ::
mmd -i $IMG4 ::DOS ::DOS/COMMAND ::DOS/FONTS ::DOS/SYSTEM
TARGET="-i $IMG4" TO="::" copy_list "$FONTFILES" "DOS/FONTS/"
TARGET="-i $IMG4" TO="::" copy_list "$HDDOS4" "DOS/"
TARGET="-i $IMG4" TO="::" copy_list "$HDSYS4" "DOS/SYSTEM/"
IMG5=$B/atdos-fd5.img
rm -f $IMG5
mformat -i $IMG5 -C -f 1440 -v 'AT-DOS 5' ::
mmd -i $IMG5 ::DOS ::DOS/COMMAND ::DOS/SYSTEM ::DOS/MDOS
TARGET="-i $IMG5" TO="::" copy_list "$HDDOS5" "DOS/"
TARGET="-i $IMG5" TO="::" copy_list "$HDSYS5" "DOS/SYSTEM/"
TARGET="-i $IMG5" TO="::" copy_list "$HDMDOS5" "DOS/MDOS/"
IMG6=$B/atdos-fd6.img
rm -f $IMG6
mformat -i $IMG6 -C -f 1440 -v 'AT-DOS 6' ::
mmd -i $IMG6 ::DOS ::DOS/COMMAND ::DOS/SYSTEM
TARGET="-i $IMG6" TO="::" copy_list "$HDDOS6" "DOS/"
TARGET="-i $IMG6" TO="::" copy_list "$HDSYS6" "DOS/SYSTEM/"
IMG7=$B/atdos-fd7.img
rm -f $IMG7
mformat -i $IMG7 -C -f 1440 -v 'AT-DOS 7' ::
mmd -i $IMG7 ::DOS ::DOS/COMMAND ::DOS/SYSTEM
TARGET="-i $IMG7" TO="::" copy_list "$HDDOS7" "DOS/"
TARGET="-i $IMG7" TO="::" copy_list "$HDSYS7" "DOS/SYSTEM/"
IMG8=$B/atdos-fd8.img
rm -f $IMG8
mformat -i $IMG8 -C -f 1440 -v 'AT-DOS 8' ::
mmd -i $IMG8 ::DOS ::DOS/COMMAND ::DOS/SYSTEM
TARGET="-i $IMG8" TO="::" copy_list "$HDDOS8" "DOS/"
TARGET="-i $IMG8" TO="::" copy_list "$HDSYS8" "DOS/SYSTEM/"
# SETUP.ID: Nummer, belegte KB aller Disketten (Fortschritt, Platz; SETUP
# fordert so viele Disketten an, wie Groessen dastehen)
used_kb() { mdu -s -i "$1" :: | awk '{print int($2 / 2)}'; }
KB1=$(used_kb $IMG); KB2=$(used_kb $IMG2); KB3=$(used_kb $IMG3); KB4=$(used_kb $IMG4)
KB5=$(used_kb $IMG5); KB6=$(used_kb $IMG6); KB7=$(used_kb $IMG7); KB8=$(used_kb $IMG8)
# zweite Zeile (6.8): Version und Zahl der Dateien samt SETUP.ID - SETUP lehnt
# Disketten anderer Versionen ab und merkt, wenn ein Verzeichnis nicht ganz
# lesbar war
for n in 1 2 3 4 5 6 7 8; do
    [ $n = 1 ] && I=$IMG || I=$B/atdos-fd$n.img
    printf 'ATDOS %s %s %s %s %s %s %s %s %s\r\nV%s %s\r\n' $n $KB1 $KB2 $KB3 $KB4 $KB5 $KB6 $KB7 $KB8 \
        "$(head -1 VERSION | tr -d ' \r')" $(($(mdir -/ -a -b -i $I :: | grep -vc '/$') + 1)) > $B/setup$n.id
done
mcopy -i $IMG $B/setup1.id ::SETUP.ID
mcopy -i $IMG2 $B/setup2.id ::SETUP.ID
mcopy -i $IMG3 $B/setup3.id ::SETUP.ID
mcopy -i $IMG4 $B/setup4.id ::SETUP.ID
mcopy -i $IMG5 $B/setup5.id ::SETUP.ID
mcopy -i $IMG6 $B/setup6.id ::SETUP.ID
mcopy -i $IMG7 $B/setup7.id ::SETUP.ID
mcopy -i $IMG8 $B/setup8.id ::SETUP.ID
# \DISK9, nur auf der Setup-CD (6.10): MP4/MOV, MKV/WebM und die Bilddekoder aus
# libavcodec (docs/CODEC-AVV.md); SETUP uebergeht sie, wo sie nicht laufen. Dekoder,
# deren Patente noch laufen (Art P in module.txt), liegen weder im Repository noch
# in den Abbildern: AVPAT=1 nimmt sie aus codec/avv/pat/ dazu (build-avv.sh)
HDSYS9="$B/mp4.rdr MP4.RDR  $B/mkv.rdr MKV.RDR  $B/asf.rdr ASF.RDR  $B/ogv.rdr OGV.RDR  $B/ts.rdr TS.RDR  $B/flv.rdr FLV.RDR  $B/rm.rdr RM.RDR  $B/mxf.rdr MXF.RDR  $B/apempc.rdr APEMPC.RDR  codec/avv/README.txt AVVIDEO.TXT"
for m in $(awk '$2 == "F" {print $1}' codec/avv/module.txt); do HDSYS9="$HDSYS9  codec/avv/$m.COD $m.COD"; done
if [ "$AVPAT" = 1 ]; then
    for m in $(awk '$2 == "P" {print $1}' codec/avv/module.txt); do HDSYS9="$HDSYS9  codec/avv/pat/$m.COD $m.COD"; done
fi
rm -rf $B/disk9 && mkdir -p $B/disk9/DOS/SYSTEM
set -- $HDSYS9
while [ $# -gt 0 ]; do cp $1 $B/disk9/DOS/SYSTEM/$2 || exit 1; shift 2; done
KB9=$(du -sk --apparent-size $B/disk9 | cut -f1)
for n in 1 2 3 4 5 6 7 8 9; do
    [ $n = 9 ] && k=$(($(find $B/disk9 -type f | wc -l) + 1)) || k=$(sed -n 's/^V[^ ]* \([0-9]*\).*/\1/p' $B/setup$n.id)
    printf 'ATDOS %s %s %s %s %s %s %s %s %s %s\r\nV%s %s\r\n' $n $KB1 $KB2 $KB3 $KB4 $KB5 $KB6 $KB7 $KB8 $KB9 \
        "$(head -1 VERSION | tr -d ' \r')" $k > $B/setup$n.cd
done
mdir -a -i $IMG :: | sed 's/^/  /'
mdir -i $IMG ::DOS | sed 's/^/  /'
echo "Setup-Diskette 2 (atdos-fd2.img)"
mdir -i $IMG2 :: | tail -2 | sed 's/^/  /'
echo "Setup-Diskette 3 (atdos-fd3.img)"
mdir -i $IMG3 :: | tail -2 | sed 's/^/  /'
echo "Setup-Diskette 4 (atdos-fd4.img)"
mdir -i $IMG4 :: | tail -2 | sed 's/^/  /'
echo "Setup-Diskette 5 (atdos-fd5.img)"
mdir -i $IMG5 :: | tail -2 | sed 's/^/  /'
echo "Setup-Diskette 6 (atdos-fd6.img)"
mdir -i $IMG6 :: | tail -2 | sed 's/^/  /'
echo "Setup-Diskette 7 (atdos-fd7.img)"
mdir -i $IMG7 :: | tail -2 | sed 's/^/  /'
echo "Setup-Diskette 8 (atdos-fd8.img)"
mdir -i $IMG8 :: | tail -2 | sed 's/^/  /'

# Setup-CD (6.6, wie NT/2000): Stamm = Diskette 1, \DISK2..\DISK8 die
# weiteren Disketten; startet per El Torito ohne Emulation (cdboot.asm,
# Micro-FSD fuer ISO 9660), Kernel liest sie danach mit IDE.SYS und
# ISO9660.IFS; SETUP kopiert alles ohne Diskettenwechsel
echo "Setup-CD (atdos-cd.iso)"
rm -rf $B/cdtree && mkdir -p $B/cdtree
mcopy -s -n -m -Q -i $IMG ::* $B/cdtree/
n=2
for im in $IMG2 $IMG3 $IMG4 $IMG5 $IMG6 $IMG7 $IMG8; do
    mkdir -p $B/cdtree/DISK$n
    mcopy -s -n -m -Q -i $im ::* $B/cdtree/DISK$n/
    n=$((n + 1))
done
cp -r $B/disk9 $B/cdtree/DISK9
for n in 1 2 3 4 5 6 7 8 9; do
    [ $n = 1 ] && d=$B/cdtree || d=$B/cdtree/DISK$n
    rm -f $d/SETUP.ID; cp $B/setup$n.cd $d/SETUP.ID
done
# USB-Tastatur in SETUP (27.12.2026): die Treiber liegen auf Diskette 5 und 8, nur
# die CONFIG.SYS der CD laedt sie; ohne USB-Controller bleibt nichts davon
# in der CONFIG.SYS des Ziels (drv_on in task_setup.c)
# Plattentreiber fuer PCI-Karten (6.10): haengt das CD-Laufwerk selbst an so
# einem Controller (VMs), braucht der Kernel ihn schon beim Start. Mit /PCI:
# laedt er sie nur, wenn die Karte da ist (preload.c). NVMe (nach Klasse, K...)
# hat keine CD-Laufwerke: spaeter als DEVICE= von der CD, die Platte bekommt
# trotzdem ihren Buchstaben vor dem CD-Laufwerk
awk '$2 == "PLATTE" && $3 == "PCI" && $4 !~ /^K/ { print "s|^REM (BASEDEV=)(" $1 ")|\\1/PCI:" $4 " \\2|" }' $B/HW.LST | tr -d '\r' > $B/cdpci.sed
rm -f $B/cdtree/CONFIG.SYS
sed -E 's/^REM DEVICE=((USBD|EHCI|UHCI|OHCI|USBHID)\.SYS)/DEVICE=\\DISK5\\DOS\\SYSTEM\\\1/; s/^REM DEVICE=(XHCI\.SYS)/DEVICE=\\DISK8\\DOS\\SYSTEM\\\1/' $B/config.fd | sed -E -f $B/cdpci.sed -e 's/^REM BASEDEV=(NVME\.SYS)/DEVICE=\1/' > $B/cdtree/CONFIG.SYS
grep -q '^DEVICE=NVME.SYS' $B/cdtree/CONFIG.SYS || { echo "build.sh: NVME.SYS fehlt in der CONFIG.SYS der Setup-CD"; exit 1; }
[ "$(grep -c '^BASEDEV=/PCI:' $B/cdtree/CONFIG.SYS)" = "$(wc -l < $B/cdpci.sed)" ] || { echo "build.sh: PCI-Zeilen fehlen in der CONFIG.SYS der Setup-CD"; exit 1; }
[ "$(grep -c '^DEVICE=.DISK5\|^DEVICE=.DISK8.*XHCI' $B/cdtree/CONFIG.SYS)" = 6 ] || { echo "build.sh: USB-Zeilen fehlen in der CONFIG.SYS der Setup-CD"; exit 1; }
# Zusatz-Programme (27.12.2026, docs/FUNKTIONEN.md "Zusatz-Programme auf der
# Setup-CD"): \ZUSATZ mit ReelMagic (rmagic/) und den FreeDOS-Programmen.
# ZUSATZ=1 laedt fehlende Pakete (CI), sonst nur, was in build/zusatz liegt;
# ZUSATZ=0 laesst alles weg
if [ "$ZUSATZ" != 0 ]; then
    rmagic/build.sh || exit 1
    OFF=--offline; [ "$ZUSATZ" = 1 ] && OFF=""
    python3 tools/mkzusatz.py --setup $B/cdtree/ZUSATZ --rmagic $B/rmagic $OFF || exit 1
    cp $B/task_addons.exe $B/cdtree/ZUSATZ/ADDONS.EXE
fi
python3 tools/precheck.py $B/cdtree || exit 1
python3 tools/keepcheck.py || exit 1    # SETUP/SYS: Fassungen der Dateien, die der Nutzer aendert
python3 tools/mkiso.py $B/atdos-cd.iso --tree $B/cdtree --boot $B/cdboot.bin \
    --label "ATDOS_$(cat VERSION | tr . _)" || exit 1

echo "Festplatte (atdos-hd.img, 130/16/63 = 63 MB, FAT16)"
HD=$B/atdos-hd.img
rm -f $HD
truncate -s $((130 * 16 * 63 * 512)) $HD
printf 'drive c: file="%s" partition=1\nmtools_skip_check=1\n' "$PWD/$HD" > $B/mtoolsrc
export MTOOLSRC=$B/mtoolsrc
mpartition -I -B $B/mbr.bin c: 2>/dev/null
mpartition -c -t 130 -h 16 -s 63 -a c: 2>/dev/null
mformat -H 63 -v AT-DOS c:
python3 tools/sysboot.py $HD $((63 * 512)) $B/hdboot.bin
mcopy $B/ATDOS.SYS c:ATDOS.SYS
mattrib +r +s +h c:ATDOS.SYS
TARGET="" TO="c:" copy_files
TARGET="" TO="c:" copy_extra
TARGET="" TO="c:" copy_list "$B/task_semtest.exe SEMTEST.EXE" "DEMO/"
TARGET="" TO="c:" copy_list "$HDMDOS" "DOS/MDOS/"
TARGET="" TO="c:" copy_list "$HDMDOS5" "DOS/MDOS/"
TARGET="" TO="c:" copy_list "$HDDOS3" "DOS/"
TARGET="" TO="c:" copy_list "$HDDOS4" "DOS/"
TARGET="" TO="c:" copy_list "$HDDOS5" "DOS/"
TARGET="" TO="c:" copy_list "$HDDOS6" "DOS/"
TARGET="" TO="c:" copy_list "$HDDOS7" "DOS/"
TARGET="" TO="c:" copy_list "$HDDOS8" "DOS/"
TARGET="" TO="c:" copy_list "$HDSYS3" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDSYS4" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDSYS5" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDSYS6" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDSYS9" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDSYS7" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDSYS8" "DOS/SYSTEM/"
TARGET="" TO="c:" copy_list "$HDGUI3" "DOS/"
TARGET="" TO="c:" copy_list "$B/avitest.avi AVITEST.AVI  $B/cvtest.avi CVTEST.AVI  $B/vfwtest.exe VFWTEST.EXE  $B/vfwdrv.dll VFWDRV.DLL  $B/acmtest.exe ACMTEST.EXE  $B/wavetest.exe WAVETEST.EXE" "DEMO/"   # nur Platte (133 KB)
TARGET="" TO="c:" copy_list "$B/os2test.exe OS2TEST.EXE  $B/clibtest.exe CLIBTEST.EXE  $B/os2thr.exe OS2THR.EXE  $B/os2neu.exe OS2NEU.EXE  $B/os2race.exe OS2RACE.EXE  $B/os2dur.exe OS2DUR.EXE" "DEMO/"   # nur Platte (Diskette 2 voll)
TARGET="" TO="c:" copy_list "$B/w32ktest.exe W32KTEST.EXE  $B/w32kdll.dll W32KDLL.DLL  $B/w32utest.exe W32UTEST.EXE  $B/w32ctest.exe W32CTEST.EXE $B/w32vtest.exe W32VTEST.EXE  $B/w32ltest.exe W32LTEST.EXE  $B/w32otest.exe W32OTEST.EXE  $B/w32atest.exe W32ATEST.EXE  $B/w32gtest.exe W32GTEST.EXE  $B/w32ttest.exe W32TTEST.EXE  $B/w32ntest.exe W32NTEST.EXE  $B/w32rtest.exe W32RTEST.EXE  $B/w32ptest.exe W32PTEST.EXE  $B/w32pcon.exe W32PCON.EXE" "DEMO/"   # nur Platte (Diskette 2 voll), Win32s
TARGET="" TO="c:" copy_list "$B/nbw16.exe NBW16.EXE  $B/task_nbftest.exe NBFTEST.EXE  $B/nbos2.exe NBOS2.EXE  $B/task_cliptest.exe CLIPTEST.EXE  $B/clipw16.exe CLIPW16.EXE" "DEMO/"   # nur Platte (Diskette 2 voll), NetBIOSCall/NetBios*
mmd c:DOS/FONTS
TARGET="" TO="c:" copy_list "$FONTFILES" "DOS/FONTS/"
mdir -a c: | sed 's/^/  /'
mdir c:DOS | sed 's/^/  /'
python3 tools/syscheck.py $HD       # nimmt SYS /A alles Eigene mit?
# Startplatte mit HPFS (6.6): derselbe Inhalt, Bootblock boot/hpfsboot.asm
echo "Festplatte mit HPFS (atdos-hpfs.img, 63 MB)"
rm -rf $B/hpfstree && mkdir -p $B/hpfstree
mcopy -s -n -Q c:* $B/hpfstree/
python3 - $B/mbr.bin $B/atdos-hpfs.img $((130 * 16 * 63 - 63)) <<'PYEOF'
import struct, sys
mbr = bytearray(open(sys.argv[1], 'rb').read()[:446]) + bytes(66)
n = int(sys.argv[3])
mbr[446:462] = struct.pack('<BBBBBBBBII', 0x80, 1, 1, 0, 0x07, 0xFE, 0xFF, 0xFF, 63, n)
mbr[510], mbr[511] = 0x55, 0xAA
with open(sys.argv[2], 'wb') as f:
    f.write(mbr)
    f.truncate((63 + n) * 512)
PYEOF
python3 tools/mkhpfs.py $B/atdos-hpfs.img --sectors $((130 * 16 * 63 - 63)) --offset 63 \
    --label AT-DOS --boot $B/hpfsboot.bin --add $B/hpfstree || exit 1
python3 tools/hpfsck.py $B/atdos-hpfs.img --offset 63 | tail -1 | sed 's/^/  /'
# 600-MB-Platte als dynamische VHD (86Box, VirtualBox, Hyper-V, QEMU vpc):
# derselbe Inhalt, FAT16 mit 16-KB-Clustern, Geometrie 1219/16/63 wie
# sie die VHD-Spezifikation fuer diese Groesse ergibt (Fusszeile =
# Partitionstabelle). Das Rohabbild ist nur Zwischenschritt.
echo "Festplatte als VHD (atdos-hd600.vhd, 1219/16/63 = 600 MB, FAT16)"
VR=$B/hd600.raw
rm -f $VR $B/atdos-hd600.vhd
truncate -s $((1219 * 16 * 63 * 512)) $VR
printf 'drive d: file="%s" partition=1\nmtools_skip_check=1\n' "$PWD/$VR" >> $B/mtoolsrc
mpartition -I -B $B/mbr.bin d: 2>/dev/null
mpartition -c -t 1219 -h 16 -s 63 -a d: 2>/dev/null
mformat -H 63 -c 32 -v AT-DOS d:
python3 tools/sysboot.py $VR $((63 * 512)) $B/hdboot.bin
mcopy $B/ATDOS.SYS d:ATDOS.SYS
mattrib +r +s +h d:ATDOS.SYS
for f in $B/hpfstree/*; do
    [ "$(basename "$f")" = ATDOS.SYS ] || mcopy -s -Q "$f" d: || exit 1
done
mdir d: | tail -2 | sed 's/^/  /'
python3 tools/mkvhd.py $VR $B/atdos-hd600.vhd --chs 1219,16,63 || exit 1
rm -f $VR
rm -rf $B/hpfstree
unset MTOOLSRC
rm -f $B/ATDOS.SYS
