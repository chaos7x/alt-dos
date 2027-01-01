#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Baut build/dos5.img (1,44-MB-Diskette): Bootsektor + Kernel + 3 Anwendungen
# Benoetigt: nasm, Open Watcom 2.0 (WATCOM gesetzt, wcc/wlink im PATH)
set -e
cd "$(dirname "$0")"
B=build
mkdir -p $B

CFLAGS="-q -ms -2 -s -zl -zls -zp1 -d0 -ox -wx -we"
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

# Build-Nummer fuer VER: Zweig 5.x zaehlt wie Windows 10 (19045.n) nur
# hinter dem Punkt weiter - 240 ist der CI-Lauf von AT-DOS 5.0 (8d7f54f),
# dahinter die Anzahl der Commits seither; lokal mit Zusatz "lokal"
BUILDBASE=240
BUILDN=$(git rev-list --count 8d7f54f..HEAD 2>/dev/null || echo "?")
BUILDNO="$BUILDBASE.$BUILDN"
[ -n "$GITHUB_RUN_NUMBER" ] || BUILDNO="$BUILDNO lokal"
BUILDREV=$(git rev-parse --short HEAD 2>/dev/null || echo unbekannt)
git diff --quiet HEAD 2>/dev/null || BUILDREV="$BUILDREV+"
# Versionsnummer zentral in der Datei VERSION (eine Zeile, z. B. 5.6 oder
# 5.3.2, wie main seit 73ddb44): daraus Titel/VER/Bootsektoren (ATDOS_VER),
# OEM-Name (ATDOS_OEM, 8 Zeichen) und FAPI_VERSION (Haupt << 8 |
# Neben * 10, 5.6 -> 053Ch; dritte Stelle zaehlt nicht). Die Build-Nummer
# 240.n oben bleibt davon unberuehrt.
ATDOS_VER=$(head -n1 VERSION | tr -d ' \r\n')
case "$ATDOS_VER" in
    [0-9].[0-9]|[0-9].[0-9][0-9]|[0-9].[0-9].[0-9]|[0-9].[0-9][0-9].[0-9]) ;;
    *) echo "FEHLER: VERSION enthaelt '$ATDOS_VER' (erwartet z. B. 5.6)"; exit 1 ;;
esac
VMAJ=${ATDOS_VER%%.*}; VMIN=${ATDOS_VER#*.}; VMIN=${VMIN%%.*}
ATDOS_FAPI=$(printf '0x%02X%02X' $VMAJ $((VMIN * 10)))
ATDOS_OEM="ATDOS$ATDOS_VER"             # zu lang (5.10): ohne Punkt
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

# SDK/DDK: Strukturen der gemeinsamen Header gleich gross bei jeder Packung
# (aus 6.7; FAPI.LIB, mkfx.c und das Archiv kommen fuer beide Linien von main)
for z in 1 2 4 8; do
    wcc -q -ms -2 -zl -zls -zp$z -d0 -wx -we -i=$B -fo=$B/groessen.o tests/sdk/groessen.c ||
        { echo "FEHLER: Struktur mit -zp$z anders gross (tests/sdk/groessen.c)"; exit 1; }
done
rm -f $B/groessen.o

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

echo "Bootsektoren"
nasm -f bin boot/boot.asm -o $B/boot.bin
nasm -f bin boot/hdboot.asm -o $B/hdboot.bin
nasm -f bin boot/hpfsboot.asm -o $B/hpfsboot.bin    # HPFS-Bootblock (8 KB, Rueckport 6.6)
nasm -f bin boot/mdosboot.asm -o $B/mdosboot.bin    # MKDOSIMG
nasm -f bin boot/cdboot.asm -o $B/cdboot.bin        # Setup-CD, El Torito (2 KB, 6.6)
# Bootcode fuer FORMAT/SYS (UFAT.EXE, SYS.EXE) als C-Feld
python3 - $B/boot.bin $B/hdboot.bin $B/mdosboot.bin > $B/bootcode.h <<'PYEOF'
import sys
for name, path in (("boot_fd", sys.argv[1]), ("boot_hd", sys.argv[2]), ("boot_md", sys.argv[3])):
    d = open(path, "rb").read()
    if name == "boot_fd":
        print("#ifndef BOOTMD                  /* MKDOSIMG nur boot_md */")
    if name == "boot_md":
        print("#else")
    print("static const unsigned char %s[512] = {" % name)
    for i in range(0, 512, 16):
        print("    " + ", ".join("0x%02X" % b for b in d[i:i+16]) + ",")
    print("};")
print("#endif")
PYEOF
nasm -f bin boot/mbr.asm -o $B/mbr.bin
# Startcode des MBR (ohne Partitionstabelle) fuer FDISK
python3 - $B/mbr.bin > $B/mbrcode.h <<'PYEOF'
import sys
d = open(sys.argv[1], "rb").read()[:446]
print("static const unsigned char mbr_code[446] = {")
for i in range(0, 446, 16):
    print("    " + ", ".join("0x%02X" % b for b in d[i:i+16]) + ",")
print("};")
PYEOF
nasm -f bin tools/atsys.asm -o $B/atsys.com     # braucht hdboot.bin

echo "Tastaturbelegungen"
python3 tools/mkkbl.py $B

echo "Kernel"
nasm -f obj kernel/start.asm -o $B/start.o
KOBJ="$B/start.o"
# KTEXT2: Kernelteile im zweiten Codesegment (KCODE2, siehe kernel/k2.h)
K2MODS="floppy vgagfx rbox fat loop net ufs k2misc"
# KTEXT3 (5.6): IPC, NE-Lader, seit 17.12.2026 vio.c (Platz in _TEXT,
# wie main KTEXT4), seit 22.12.2026 audio.c und seit 30.12.2026 panic.c
# (KTEXT2 voll), seit 31.12.2026 pci.c (KCODE3)
K3MODS="sem shrseg npipe ipc7 neload modfs blkmnt vbe12 vio audio memmap comirq werr segmove panic pci"
for m in kernel mem floppy fat vio kbd preload vgagfx rbox loop net ufs audio k2misc panic sem shrseg npipe ipc7 neload modfs blkmnt vbe12 memmap comirq werr segmove pci k2thunk; do
    S=""
    case " $K2MODS " in *" $m "*) S="-nt=KTEXT2 -os" ;; esac   # selten: klein statt schnell
    case " $K3MODS " in *" $m "*) S="-nt=KTEXT3 -os" ;; esac
    wcc $CFLAGS $S -fo=$B/$m.o kernel/$m.c
    KOBJ="$KOBJ file $B/$m.o"
done
# Code (CGROUP) und Daten (DGROUP) sind getrennte Segmente: als DOS-EXE
# linken, damit Datenoffsets relativ zu DGROUP sind, dann den Kopf abtrennen
wlink option quiet format dos option nodefaultlibs \
      option map order clname CODE clname DATA clname BSS \
      name $B/kernel.exe option map=$B/kernel.map file $KOBJ 2>&1 | grep -v W1014 || true
python3 - $B/kernel.exe $B/kernel.bin $B/kernel.map <<'PYEOF'
import struct, sys
d = bytearray(open(sys.argv[1], 'rb').read())
nrel, hdr, relo = struct.unpack('<H', d[6:8])[0], struct.unpack('<H', d[8:10])[0], \
                  struct.unpack('<H', d[0x18:0x1A])[0]
g = {}
for l in open(sys.argv[3]):
    f = l.split()
    if len(f) == 3 and f[0] in ('CGROUP', 'CGROUP2', 'CGROUP3', 'DGROUP') and ':' in f[1]:
        s, o = f[1].split(':')
        g[f[0]] = (int(s, 16) * 16 + int(o, 16), int(f[2], 16))
code, data = g['CGROUP'][1], g['DGROUP'][1]
c2 = g.get('CGROUP2', ((code + 15) & ~15, 0))
if c2[0] != (code + 15) & ~15:
    sys.exit('FEHLER: CGROUP2 liegt nicht direkt hinter CGROUP')
c3 = g.get('CGROUP3', ((c2[0] + c2[1] + 15) & ~15, 0))
if c3[0] != (c2[0] + c2[1] + 15) & ~15:
    sys.exit('FEHLER: CGROUP3 liegt nicht direkt hinter CGROUP2')
if g['DGROUP'][0] != (c3[0] + c3[1] + 15) & ~15:
    sys.exit('FEHLER: DGROUP liegt nicht direkt hinter dem Code')
# Fernaufrufe zwischen CGROUP und CGROUP2: der Kernel liegt immer bei
# 10000h, also die Segmentwerte gleich als Selektoren eintragen
# (KCODE 08h, KCODE2 378h, KCODE3 380h, siehe kern.h); alles andere ist ein Fehler
img = hdr * 16
for i in range(nrel):
    o, s = struct.unpack('<HH', d[relo + 4 * i:relo + 4 * i + 4])
    at = img + s * 16 + o
    v = struct.unpack('<H', d[at:at + 2])[0]
    if v == 0:
        sel = 0x08
    elif v == c2[0] >> 4:
        sel = 0x378
    elif c3[1] and v == c3[0] >> 4:
        sel = 0x380
    else:
        sys.exit('FEHLER: Segment-Relokation auf %04Xh (nur KCODE/KCODE2 erlaubt)' % v)
    d[at:at + 2] = struct.pack('<H', sel)
open(sys.argv[2], 'wb').write(d[img:])
if code > 65520:                    # wie main: start.asm rundet auf 16
    sys.exit('FEHLER: erstes Kernel-Codesegment %d Bytes ueber 65520 (start.asm rundet auf 16)' % code)
if code > 65536 or c2[1] > 65536 or c3[1] > 65536 or data > 65536:
    sys.exit('FEHLER: Kernel-Code %d/%d/%d oder -Daten %d Bytes ueber 64 KB' % (code, c2[1], c3[1], data))
print('  kernel: %d Bytes Datei, Code %d + %d + %d Bytes, Daten %d Bytes mit BSS (je max. 65536), %d Fernaufrufe'
      % (len(d) - img, code, c2[1], c3[1], data, nrel))
PYEOF
# der Diskettenbootsektor laedt 160 Sektoren; BSS dahinter nullt der Kernel selbst
[ $(stat -c %s $B/kernel.bin) -le 458752 ] || { echo "FEHLER: ATDOS.SYS groesser als 448 KB"; exit 1; }

echo "Anwendungen"
nasm -f obj apps/crt0.asm -o $B/crt0.o
# Programme (FX-Version 2): Code und Daten getrennt, als DOS-EXE gelinkt
# wie der Kernel (gruppenrelative Offsets), mkfx.py nimmt den Kopf ab
ALINK="option quiet format dos option nodefaultlibs \
      option map order clname CODE clname BEGDATA clname DATA clname BSS"
# Werkzeuge mit gemeinsamer Hilfsbibliothek (apps/util.c)
ARCAPPS="gzip gunzip tar zip unzip"
LZHAPPS="unarj unzoo unlha lha arj zoo"        # ARJ/ZOO/LHA (lzh.c, lzhenc.c)
ACCAPPS="charmap sol reversi winmine terminal calendar recorder write"                       # Zubehoer mit acc.o (5.8, aus 6.8)
HELPAPPS="progman winfile notepad clock calc sysinfo control taskmgr printman winhelp charmap sol reversi winmine terminal calendar recorder write soundrec cdplayer media cfgedit clipbrd"      # mit Hilfe (guihelp.o)
GUIAPPS="gtest progman winfile notepad clock calc sysinfo conhost control colors taskmgr printman winhelp regedit charmap sol reversi winmine terminal calendar recorder write soundrec cdplayer media atsaver ctlsys ctldesk cfgedit clipbrd cliptest"                # Programme der Oberflaeche (5.6, atgui.o, mkfx --gui)
UTILAPPS="$ARCAPPS $LZHAPPS 7zdec 7za cat attrib move deltree tree label choice sort fc xcopy format sys edit mode mousetst graphics fputest fpt fdisk cfdisk diskcopy subst join ansi fm diskcomp comp replace expand compress cut head tail wc uniq tr strings md5sum sha1sum hexdump xxd dmesg fragtest semtest shrtest nptest ipctest os2ntest play mixer undel scandisk msd print defrag taskman rbox convert eject aweload cdplay devload loop packdisk mkdosimg ping ipconfig nslookup nc netstat firewall wget lpr dd ftp telnet ssh sftp scp sntp smbcli net net1 kinit klist kdestroy domjoin logon gpupdate hostname regsrv reg setup diff patch where du df touch tee xargs seq sleep timeout base64 sha256sum sed hexedit whois dig free uname at ps kill pstree top uptime share tracert arp route curl backup restore $GUIAPPS corefont"
wcc $CFLAGS -fo=$B/util.o apps/util.c
wcc $CFLAGS -DCOPY_GROSS -fo=$B/utilgr.o apps/util.c     # copy_file in 16-KB-Stuecken
# Programme der Oberflaeche: eigene Schnittstelle zu GUI.EXE (docs/GUI-NATIV.md)
python3 tools/mknative.py gui/native.txt gui $B
wcc $CFLAGS -fo=$B/atgui.o apps/atgui.c
wcc $CFLAGS -fo=$B/guiclip.o apps/guiclip.c    # Zwischenablage, nur wo gebraucht (cliptest)
wcc $CFLAGS -fo=$B/guifont.o apps/guifont.c    # Schriftliste, Schriftdialog (charmap, write)
wcc $CFLAGS -fo=$B/guihelp.o apps/guihelp.c    # Hilfe: F1, Menue "Inhalt" (HELPAPPS)
wcc $CFLAGS -fo=$B/guijrn.o apps/guijrn.c      # Eingaben aufzeichnen/abspielen (recorder)
wcc $CFLAGS -fo=$B/acc.o apps/acc.c            # Zubehoer: Datum, Drucken
nasm -f obj sdk/lmath.asm -o $B/lmath.o        # long * und / fuer das Zubehoer
wcc $CFLAGS -fo=$B/lzx.o apps/lzx.c          # LZX (Cabinet, COREFONT)
wcc $CFLAGS -fo=$B/flate.o apps/flate.c      # Deflate, CRC-32 (Packprogramme)
wcc $CFLAGS -fo=$B/partlib.o apps/partlib.c  # Partitionstabellen (FDISK, CFDISK)
wcc $CFLAGS -fo=$B/arcutil.o apps/arcutil.c
wcc $CFLAGS -fo=$B/flist.o apps/flist.c
wcc $CFLAGS -fo=$B/tlsstub.o apps/tlsstub.c    # CURL ohne TLS
wcc $CFLAGS -fo=$B/tz.o apps/tz.c              # Zeitzone (SNTP, NET TIME)
wcc $CFLAGS -fo=$B/crypto.o apps/crypto.c      # SHA-256, HMAC, AES-GCM (SMB)
wcc $CFLAGS -DCR_ASM286 -fo=$B/crypto_a.o apps/crypto.c  # dasselbe mit den 286-Kernen (SSH)
nasm -f obj apps/crypt286.asm -o $B/crypt286.o  # X25519, Ed25519, AES, GHASH in 286-Assembler
wcc $CFLAGS -DCR_ASM286 -DNO_PK -DCR_PAUSE -fo=$B/crypto_s.o apps/crypto.c  # SMBCLI: 286-Kerne ohne Kurven
nasm -f obj -DNO_PK apps/crypt286.asm -o $B/crypt28s.o
wcc $CFLAGS -fo=$B/sha512.o apps/sha512.c      # SHA-512 (SMB 3.1.1)
wcc $CFLAGS -DCR_ASM286 -fo=$B/pki.o apps/pki.c            # RSA, ECDSA (Hostschluessel von SSH)
wcc $CFLAGS -fo=$B/ed25519.o apps/ed25519.c    # Ed25519-Pruefung (SSH)
wcc $CFLAGS -DSSH_MAXDATA=6144 -fo=$B/ssh.o apps/ssh.c            # SSH-2-Client (SSH, SFTP, SCP)
wcc $CFLAGS -fo=$B/sftpc.o apps/sftpc.c        # SFTP-Kunde (SFTP, SCP)
wcc $CFLAGS -fo=$B/wterm.o apps/wterm.c        # SSH/TELNET hinter dem Fenster von TERMINAL
wcc $CFLAGS -fo=$B/smb3c.o apps/smb3c.c        # AES-CMAC/CCM, KDF (SMB 3)
wcc $CFLAGS -fo=$B/rnd.o apps/rnd.c            # Zufall (FAPI_RANDOM gehasht)
wcc $CFLAGS -fo=$B/krbcrypt.o apps/krbcrypt.c  # SHA-1, PBKDF2, AES-CTS (Kerberos)
wcc $CFLAGS -os -fo=$B/krb5.o apps/krb5.c          # Kerberos v5 (KINIT, SMBCLI)
wcc $CFLAGS -fo=$B/utf.o apps/utf.c            # UTF-8 <-> CP437 (Kerberos, LDAP)
wcc $CFLAGS -fo=$B/ldapc.o apps/ldapc.c        # LDAP-Client (DOMJOIN, LOGON, NET1)
wcc $CFLAGS -fo=$B/regcli.o apps/regcli.c    # Registrierung: Kunde von REGSRV
wcc $CFLAGS -DRC_SEGDS -DRC_NO_OEM -fo=$B/regcli_s.o apps/regcli.c  # dasselbe, Puffer in eigenem Segment
wcc $CFLAGS -fo=$B/regedit_g.o apps/regedit_g.c  # REGEDIT: Fenster (docs/REGEDIT.md)
wcc $CFLAGS -fo=$B/mixini.o apps/mixini.c    # Lautstaerken merken (MIXER, CONTROL)
wcc $CFLAGS -fo=$B/polcli.o apps/polcli.c    # Richtlinien lesen (CMD, TASKMAN, TASKMGR, SNTP)
wcc $CFLAGS -fo=$B/hlpfile.o apps/hlpfile.c  # Hilfedateien lesen (WINHELP)
wcc $CFLAGS -fo=$B/mnt.o apps/mnt.c            # eingehaengte Laufwerke erkennen (Loeschen, Verschieben)
wcc $CFLAGS -fo=$B/lzh.o apps/lzh.c          # LH5-Familie, lh1, ARJ, ZOO-LZW
wcc $CFLAGS -fo=$B/lzhenc.o apps/lzhenc.c    # Packer LH5-Familie (LHA, ARJ)
wcc $CFLAGS -fo=$B/lzma.o apps/lzma.c        # LZMA/LZMA2, Delta (7ZDEC)
wcc $CFLAGS -fo=$B/bcj.o apps/bcj.c          # BCJ x86 (7ZDEC, 7ZA)
wcc $CFLAGS -fo=$B/lzmaenc.o apps/lzmaenc.c  # LZMA-Packer (7ZA)
nasm -f obj apps/fpt.asm -o $B/fpt.o          # x87-Pruefolge fuer FPT.EXE
# Symbole der eigenen GUI-Programme (eigene Zeichnungen, tools/mkicons.py)
# stecken seit 17.12.2026 im Programm selbst (Ressourcenteil im FX-Format,
# include/fx.h, mkfx --res; Wunsch des Nutzers, wie main 0dbbc38):
# Reihenfolge = Nummer fuer ExtractIcon. Keine .ICO-Dateien mehr.
rm -rf $B/icons
python3 tools/mkicons.py $B/icons
python3 tools/mkcards.py $B/icons/cards.h     # Karten (SOL)
python3 tools/mkmines.py osfree/winmine/rc $B/icons/mines.h     # Bilder (WINMINE)
wcc $CFLAGS -fo=$B/othello.o apps/othello.c  # Rechner von REVERSI
icons_of() {
    case $1 in
        progman) N="PROGMAN GRUPPE STANDARD FENSTER DOS" ;;    # 0-4
        control) N="CONTROL CPFARBE CPANZ CPMAUS CPTAST CPZEIT CPLAND CPKLANG CPSCHR CPDRUCK" ;;
        printman) N="CPDRUCK" ;;
        cfgedit) N="CFGEDIT" ;;
        winfile|notepad|clock|calc|sysinfo|charmap|sol|terminal|calendar|recorder|write|soundrec|cdplayer|media) N=$(echo $1 | tr a-z A-Z) ;;
        *) N="" ;;
    esac
    R=""
    for n in $N; do R="$R${R:+,}$B/icons/$n.ICO"; done
    echo "$R"
}
for t in cmd keyb a b c mem more find grep less chkdsk ufat uhpfs cmdhelp $UTILAPPS; do
    U=""
    case " $UTILAPPS " in *" $t "*) U="file $B/util.o" ;; esac
    case $t in xcopy|move|fm|winfile) U="file $B/utilgr.o" ;; esac
    case " $ARCAPPS " in *" $t "*) U="$U file $B/flate.o file $B/arcutil.o" ;; esac
    case " gzip gunzip compress " in *" $t "*) U="$U file $B/flist.o" ;; esac
    case " $LZHAPPS " in *" $t "*) U="$U file $B/lzh.o file $B/arcutil.o" ;; esac
    case " fdisk cfdisk " in *" $t "*) U="$U file $B/partlib.o" ;; esac   # Partitionstabellen
    case " fm deltree winfile packdisk " in *" $t "*) U="$U file $B/mnt.o" ;; esac
    [ $t = sntp ] && U="$U file $B/tz.o file $B/arcutil.o"
    [ $t = net ] && U="$U file $B/tz.o file $B/arcutil.o"
    [ $t = net1 ] && U="$U file $B/tz.o"
    case " sha256sum atsaver ctldesk " in *" $t "*) U="$U file $B/crypto.o" ;; esac
    [ $t = fpt ] && U="$U file $B/fpt.o"      # x87-Pruefolge (EMU387, aus main)
    case " $GUIAPPS " in *" $t "*) U="$U file $B/atgui.o" ;; esac
    [ $t = corefont ] && U="$U file $B/crypto.o file $B/lzx.o"
    case " ssh sftp scp " in *" $t "*) U="$U file $B/ssh.o file $B/ed25519.o file $B/pki.o file $B/sha512.o file $B/rnd.o file $B/crypto_a.o file $B/crypt286.o" ;; esac
    case " ssh telnet " in *" $t "*) U="$U file $B/wterm.o" ;; esac
    case " sftp scp " in *" $t "*) U="$U file $B/sftpc.o" ;; esac
    [ $t = curl ] && U="$U file $B/tlsstub.o"          # kein TLS auf dem 286
    [ $t = smbcli ] && U="$U file $B/tz.o file $B/smb3c.o file $B/sha512.o file $B/krb5.o file $B/krbcrypt.o file $B/utf.o file $B/rnd.o file $B/crypto_s.o file $B/crypt28s.o file $B/arcutil.o"
    case " domjoin logon net1 gpupdate " in *" $t "*) U="$U file $B/ldapc.o" ;; esac
    case " kinit klist kdestroy domjoin logon net1 gpupdate " in *" $t "*) U="$U file $B/krb5.o file $B/krbcrypt.o file $B/utf.o file $B/rnd.o file $B/crypto.o file $B/arcutil.o" ;; esac
    case " reg hostname firewall regedit " in *" $t "*) U="$U file $B/regcli.o" ;; esac
    [ $t = regedit ] && U="$U file $B/regedit_g.o"
    [ $t = gpupdate ] && U="$U file $B/regcli_s.o"   # Puffer im eigenen Segment (DGROUP voll)
    case " cmd taskman taskmgr sntp " in *" $t "*) U="$U file $B/polcli.o" ;; esac
    case " mixer control " in *" $t "*) U="$U file $B/mixini.o" ;; esac
    [ $t = winhelp ] && U="$U file $B/hlpfile.o"      # Hilfedateien (docs/WINHELP.md)
    case " cliptest clipbrd charmap terminal calendar write " in *" $t "*) U="$U file $B/guiclip.o" ;; esac       # Zwischenablage (apps/guiclip.c)
    case " charmap write " in *" $t "*) U="$U file $B/guifont.o" ;; esac
    [ $t = recorder ] && U="$U file $B/guijrn.o"
    case " $HELPAPPS " in *" $t "*) U="$U file $B/guihelp.o" ;; esac
    case " $ACCAPPS " in *" $t "*) U="$U file $B/acc.o file $B/lmath.o" ;; esac      # Zubehoer (acc.h)
    [ $t = reversi ] && U="$U file $B/othello.o"
    case " lha arj zoo " in *" $t "*) U="$U file $B/lzhenc.o" ;; esac
    [ $t = 7zdec ] && U="$U file $B/lzma.o file $B/bcj.o file $B/arcutil.o"   # 7z (lzma.c)
    [ $t = 7za ] && U="$U file $B/lzmaenc.o file $B/bcj.o file $B/arcutil.o"  # 7z-Packer
    X=""; [ $t = smbcli ] && X="-os"; [ $t = uhpfs ] && X="-DNOFAT32"     # 5.x: HPFS nur nach FAT16
    wcc $CFLAGS $X -fo=$B/task_$t.o apps/task_$t.c
    wlink $ALINK name $B/task_$t.bin option map=$B/task_$t.map \
          file $B/crt0.o file $B/task_$t.o $U 2>&1 | grep -v W1014 || true
done

echo "DOS-Stub mit FAPI-Uebersetzung (stub/)"
nasm -f obj stub/scrt.asm -o $B/scrt.o
wcc -q -ms -0 -s -zl -zls -zp1 -d0 -os -wx -we -fo=$B/fapidos.o stub/fapidos.c
wlink $LINK name $B/dstub.bin option map=$B/dstub.map \
      file $B/scrt.o file $B/fapidos.o 2>&1 | grep -v W1014 || true

echo "Programme (FX mit DOS-Stub)"
nasm -f bin tools/stub.asm -o $B/stub.bin
# Programme, die auch unter MS-DOS laufen (gebunden wie mit BIND bei OS/2:
# der Stub uebersetzt die FAPI in DOS-/BIOS-Aufrufe, die .EXE wird groesser)
BINDAPPS="$ARCAPPS $LZHAPPS 7zdec 7za cat more find grep less sort fc comp cut head tail wc uniq tr strings md5sum sha1sum hexdump xxd expand compress edit fm tree attrib graphics mousetst fputest xcopy move deltree choice replace label msd"
# Programme, die lange Namen sauber verarbeiten (FX_FLAG_LONGNAMES); alle
# anderen bekommen bei der Dateisuche nur 8.3-Namen (wie OS/2 1.2)
LFNAPPS="$ARCAPPS $LZHAPPS 7zdec 7za cat cmd attrib tree deltree grep print xcopy move join edit fm comp replace expand compress cut head tail wc uniq tr strings md5sum sha1sum hexdump xxd packdisk wget lpr ftp smbcli sftp scp diff patch where du touch tee sed hexedit base64 sha256sum curl backup restore setup sys undel"
# Symbole der eigenen GUI-Programme (eigene Zeichnungen, tools/mkicons.py)
# stecken seit 17.12.2026 im Programm selbst (Ressourcenteil im FX-Format,
# include/fx.h, mkfx --res; Wunsch des Nutzers, wie main 0dbbc38):
# Reihenfolge = Nummer fuer ExtractIcon. Keine .ICO-Dateien mehr.
rm -rf $B/icons
python3 tools/mkicons.py $B/icons
icons_of() {
    case $1 in
        progman) N="PROGMAN GRUPPE STANDARD FENSTER DOS" ;;    # 0-4
        control) N="CONTROL CPFARBE CPANZ CPMAUS CPTAST CPZEIT CPLAND CPKLANG CPSCHR CPDRUCK CPDESK CPPORT CPSYS CPNETZ CPCURSOR CPKONSOL CPDIENST" ;;
        printman) N="CPDRUCK" ;;
        cfgedit) N="CFGEDIT" ;;
        winfile|notepad|clock|calc|sysinfo|taskmgr|winhelp|regedit|charmap|clipbrd|sol|reversi|winmine|terminal|calendar|recorder|write|soundrec|cdplayer|media) N=$(echo $1 | tr a-z A-Z) ;;
        *) N="" ;;
    esac
    R=""
    for n in $N; do R="$R${R:+,}$B/icons/$n.ICO"; done
    echo "$R"
}
for t in cmd keyb a b c mem more find grep less chkdsk ufat uhpfs cmdhelp $UTILAPPS; do
    L=""
    case " $LFNAPPS " in *" $t "*) L="--lfn" ;; esac
    case " $BINDAPPS " in *" $t "*) L="$L --bind=$B/dstub.bin,$B/dstub.map" ;; esac
    case " $GUIAPPS " in *" $t "*) L="$L --lfn --gui --stack=8192" ;; esac
    [ $t = regsrv ] && L="$L --stack=4096"
    [ $t = cmd ] && L="$L --stack=4096"      # Bloecke in Stapeldateien rekursiv
    R=$(icons_of $t)
    [ -n "$R" ] && L="$L --res=$R"
    python3 tools/mkfx.py $L $B/stub.bin $B/task_$t.bin $B/task_$t.map $B/task_$t.exe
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
rm -f $B/chip.c $B/chip.o
nasm -f obj drivers/dcrt0.asm -o $B/dcrt0.o
for t in aha154x ide ahci mouse ncr5380 sb16 es137x mptscsi emu387 w32 cirrus; do
    wcc $CFLAGS -zu -fo=$B/drv_$t.o drivers/$t.c
    python3 tools/initcheck.py -q --roots init_ --seg ITEXT $B/drv_$t.o || exit 1
    wlink $LINK name $B/drv_$t.bin option map=$B/drv_$t.map \
          file $B/dcrt0.o file $B/drv_$t.o 2>&1 | grep -v W1014 || true
    python3 tools/mkfx.py --driver $B/stub.bin $B/drv_$t.bin $B/drv_$t.map $B/drv_$t.sys
done

echo "Dateisysteme (IFS)"
# FX 2 (wie main seit 6.6, docs/HPFS-NTFS.md): Code und Daten getrennt,
# je bis 64 KB; gelinkt wie Programme als DOS-EXE, mkfx.py nimmt den Kopf ab
nasm -f obj -DFX2 drivers/dcrt0.asm -o $B/dcrt0x.o
DLINK="option quiet format dos option nodefaultlibs \
       option map order clname CODE clname ICODE clname BEGDATA clname DATA clname BSS"
for t in iso9660 hpfs; do
    wcc $CFLAGS -zu -fo=$B/ifs_$t.o ifs/$t.c
    wlink $DLINK name $B/ifs_$t.bin option map=$B/ifs_$t.map \
          file $B/dcrt0x.o file $B/ifs_$t.o 2>&1 | grep -v W1014 || true
    python3 tools/mkfx.py --driver $B/stub.bin $B/ifs_$t.bin $B/ifs_$t.map $B/ifs_$t.ifs
done

echo "GUI (Win16)"
# GUI.EXE (NE, Modell medium, SS != DS) und das Win16-Beispiel HELLOW.EXE
# (ohne Laufzeitbibliothek, Importe aus gui/ordinals.txt) - docs/GUI-WIN16.md
python3 tools/mkexp.py gui $B >/dev/null
python3 tools/rc2dlg.py gui/res/commdlg.rc $B/cdlgtpl.h
GCFLAGS="-q -mm -zu -2 -s -zl -zls -zp1 -d0 -ox -wx -we -i=$B"
for f in main krnl w16ldr gdi user cursor menu edit dlg combo commdlg misc reg ini icon mdi user2 mmsystem mmio mmmidi mci cpl ttf t1 ttint ddeprog gsrv; do
    wcc $GCFLAGS -fo=$B/gui_$f.o gui/$f.c
done
# WIN16.DLL (5.8 wie 6.8, docs/GUI-WIN16.md auf main "WIN16.DLL"): Quellen, die nur Win16-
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
GXFILES="print pal clipbd clipvw avi desk about wheel journal"
for f in $GXFILES; do
    wcc $GXFLAGS -fo=$B/gui_$f.o gui/$f.c
done
W16FILES="k16x u16x g16x s16x thelp ddeml wsock mm16x wing ole2 stg olereg olerpc oledh oleclip olemon oleip oleadv odisp onls otlb msvideo"
for f in $W16FILES; do
    wcc $GXFLAGS $W16C -fo=$B/gui_$f.o gui/$f.c
done
python3 tools/w16split.py class $(for f in exports ole $W16FILES; do echo $B/gui_$f.o; done) || exit 1
wcc $GCFLAGS -DRC_SEGDS -DRC_TRACE -DRC_ANSI -DRC_NO_OEM -DRC_NO_STR -DRC_NO_RENAME -DREGCLI_NO_WIN32 -fo=$B/gui_regcli.o apps/regcli.c  # Kunde von REGSRV
# get_bp2() (DS des Aufrufers) nur in Exporten ohne gesicherte Register vor BP
for f in $B/gui_*.o; do wdis $f; done | python3 tools/bp2check.py
nasm -f obj -o $B/gui_gcrt.o gui/gcrt.asm
o() { for f in "$@"; do printf "%s" "$c$B/gui_$f.o"; c=,; done; c=; }
c=
wlink option quiet format os2 name $B/gui.exe option stack=8192 \
      option nodefaultlibs option map=$B/gui.map \
      order clname BEGDATA clname DATA clname BSS clname STACK clname CODE \
            clname FAR_DATA clname W16CODE clname W16_DATA \
      file $(o gcrt main krnl w16ldr) \
      file $(o gdi user cursor menu edit dlg combo commdlg misc reg ini icon mdi user2 mmsystem mmio mmmidi mci cpl ttf t1 ttint ddeprog gsrv gnatab regcli) \
      file $(o $GXFILES) \
      file $(o exports ole $W16FILES)
# ein Codesegment mit genau 64 KB baut wlink ohne Meldung, GUI.EXE faellt dann
# beim ersten Aufruf mit Ausnahme 12 bei xxxx:FFFF um
if ! python3 - $B/gui.map <<'EOF'
import re, sys
bad = 0
for l in open(sys.argv[1], encoding='latin-1'):
    m = re.match(r'(\w+_TEXT)\s+(?:W16)?CODE\s+AUTO\s+\w+:(\w+)\s+(\w+)', l)
    if m and int(m.group(2), 16) + int(m.group(3), 16) > 0xFFF0:
        print('FEHLER: gui.map - Codesegment mit %s reicht ueber FFF0h' % m.group(1))
        bad = 1
sys.exit(bad)
EOF
then
    exit 1
fi
# WIN16.DLL herausteilen und die Grenze pruefen
python3 tools/w16split.py split $B gui/win16.txt || exit 1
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
# Pruefprogramm der Aufnahme in MMSYSTEM (nur Platte, docs/MULTIMEDIA.md)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/mmtest.o gui/demo/mmtest.c
python3 tools/w16imp.py $B/mmtest.o $B/w16crt.o > $B/mmtest.lnk
wlink option quiet format windows name $B/mmtest.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/mmtest.o @$B/mmtest.lnk
# Win16-Gegenstelle zu CLIPTEST (nur Platte)
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -i=$WATCOM/h/win \
    -fo=$B/clipw16.o gui/demo/clipw16.c
python3 tools/w16imp.py $B/clipw16.o $B/w16crt.o > $B/clipw16.lnk
wlink option quiet format windows name $B/clipw16.exe \
      option stack=8192, heapsize=4096 option nodefaultlibs \
      file $B/w16crt.o,$B/clipw16.o @$B/clipw16.lnk
# Win16-Zubehoer aus osFree (osfree/README.md: Kartei, Reversi,
# Minesweeper, Paintbrush; BSD-3-Clause bzw. LGPL-2.1+), ohne die
# Watcom-Bibliotheken: osfree/w16libc.c + w16math.asm (eigener Code)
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
for o2m in doscalls viocalls kbdcalls moucalls nls msg quecalls sesmgr; do
    o2M=$(echo $o2m | tr a-z A-Z)
    wcc $O2FLAGS -fo=$B/os2_$o2m.o os2/$o2m.c
    o2src=os2/$o2m.c; o2obj=$B/os2_$o2m.o
    if [ $o2m = doscalls ]; then        # Stufe 4: Threads, Signale, Semaphoren ...
        wcc $O2FLAGS -fo=$B/os2_dosproc.o os2/dosproc.c
        o2src=$o2src,os2/dosproc.c; o2obj=$o2obj,$B/os2_dosproc.o
    fi
    python3 tools/os2stubs.py $o2M os2/ordinals.txt $o2src $B/os2_${o2m}_s.asm $B/os2_$o2m.exp
    nasm -f obj -o $B/os2_${o2m}_s.o $B/os2_${o2m}_s.asm
    wlink option quiet format os2 dll name $B/$o2m.dll \
          option manyautodata, nodefaultlibs, modname=$o2M \
          file $o2obj,$B/os2_${o2m}_s.o,$B/os2lib.o @$B/os2_$o2m.exp
    O2DLLS="$O2DLLS  $B/$o2m.dll $o2M.DLL"
done
# Pruefprogramm mit dem OS/2-1.x-Laufzeitsystem von Watcom (tests/os2)
wcl -q -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2test.o -fe=$B/os2test.exe tests/os2/os2test.c
wcl -q -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/clibtest.o -fe=$B/clibtest.exe tests/os2/clibtest.c
wcl -q -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2thr.o -fe=$B/os2thr.exe tests/os2/os2thr.c
wcl -q -s -bt=os2 -l=os2 -i=$WATCOM/h/os21x -fo=$B/os2dur.o -fe=$B/os2dur.exe tests/os2/os2dur.c
# Test-AVI fuer MCI avivideo (MMTEST AVI, Medienwiedergabe; eigenes Bild
# und eigener Ton, MS Video 1 - docs/MULTIMEDIA.md Stufe 4)
python3 tools/mkavi.py $B/avitest.avi
python3 tools/mkavi.py --cvid $B/cvtest.avi   # Cinepak (Stufe 4 Schritt 2)
# Win16-Vergleichstests R_*.EXE (docs/WIN16-TEST.md): nur Exporte des
# Windows-3.1-SDK, damit sie unter echtem Windows 3.1 laden (--check31);
# dazu build/w16ref.img, eine Diskette fuer den Sollwert-Lauf
wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
    -fo=$B/w16log.o gui/demo/w16log.c
for t in r_krnl r_user r_msg r_ctl r_dlg r_gdi r_txt r_mf r_prn r_pal r_ipc r_cls2 r_stg r_olesv r_ole r_disp r_tlb r_ell r_shr r_ol2 r_fil runall; do
    wcc -q -bt=windows -zW -ms -s -zl -zls -2 -ox -wx -we -wcd=303 -i=$WATCOM/h/win \
        -fo=$B/$t.o gui/demo/$t.c
    python3 tools/w16imp.py $B/$t.o $B/w16log.o $B/w16crt.o > $B/$t.lnk
    wlink option quiet format windows name $B/$t.exe \
          option stack=8192, heapsize=4096 option nodefaultlibs \
          file $B/w16crt.o,$B/$t.o,$B/w16log.o @$B/$t.lnk
done
# R_USER hat zwei Symbole als Ressource (USER.Icon)
wrc -q -bt=windows -r -i=$B/icons -i=$WATCOM/h/win -fo=$B/r_user.res gui/demo/r_user.rc
wrc -q -bt=windows $B/r_user.res $B/r_user.exe
python3 tools/w16cov.py --check31 $B/r_krnl.exe $B/r_user.exe $B/r_msg.exe $B/r_ctl.exe $B/r_dlg.exe $B/r_gdi.exe $B/r_txt.exe $B/r_mf.exe $B/r_prn.exe $B/r_pal.exe $B/r_ipc.exe $B/r_cls2.exe $B/r_stg.exe $B/r_olesv.exe $B/r_ole.exe $B/r_disp.exe $B/r_tlb.exe $B/r_ell.exe $B/r_shr.exe $B/r_ol2.exe $B/r_fil.exe $B/runall.exe
truncate -s 0 $B/w16ref.img
truncate -s 1474560 $B/w16ref.img
MTOOLS_SKIP_CHECK=1 mformat -i $B/w16ref.img -f 1440 -v W16REF ::
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_krnl.exe ::R_KRNL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_user.exe ::R_USER.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_msg.exe ::R_MSG.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ctl.exe ::R_CTL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_dlg.exe ::R_DLG.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_gdi.exe ::R_GDI.EXE
MTOOLS_SKIP_CHECK=1 mmd -i $B/w16ref.img ::GDI
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_txt.exe ::R_TXT.EXE
python3 tools/mkfon.py $B/r_test.fon
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_test.fon ::R_TEST.FON
MTOOLS_SKIP_CHECK=1 mmd -i $B/w16ref.img ::TXT
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_mf.exe ::R_MF.EXE
MTOOLS_SKIP_CHECK=1 mmd -i $B/w16ref.img ::MF
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_prn.exe ::R_PRN.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_pal.exe ::R_PAL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ipc.exe ::R_IPC.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_fil.exe ::R_FIL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ol2.exe ::R_OL2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_cls2.exe ::R_CLS2.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_stg.exe ::R_STG.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_olesv.exe ::R_OLESV.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ole.exe ::R_OLE.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_disp.exe ::R_DISP.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_ell.exe ::R_ELL.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/r_shr.exe ::R_SHR.EXE
MTOOLS_SKIP_CHECK=1 mcopy -i $B/w16ref.img $B/runall.exe ::RUNALL.EXE

echo "Diskette (FAT12)"
IMG=$B/dos5.img
export MTOOLS_SKIP_CHECK=1
truncate -s 0 $IMG
truncate -s 1474560 $IMG
dd if=$B/boot.bin of=$IMG conv=notrunc status=none
# beide FATs initialisieren: Medienbyte F0h, Cluster 1 = Ende
for fat in 1 10; do
    printf '\360\377\377' | dd of=$IMG bs=1 seek=$((fat * 512)) conv=notrunc status=none
done
# ATDOS.SYS als erste Datei, damit sie zusammenhaengend ab Cluster 2 liegt;
# der Bootsektor laedt so viele Sektoren, wie sie gross ist (BSS nullt
# start.asm selbst)
cp $B/kernel.bin $B/ATDOS.SYS
mcopy -i $IMG $B/ATDOS.SYS ::ATDOS.SYS
mattrib -i $IMG +r +s +h ::ATDOS.SYS
# CONFIG.SYS (Vorlage mit Marken "REM @TREIBER x@"), CONFIG.TXT und HW.LST
# aus der Treiberliste tools/treiber.def - neue Treiber nur dort eintragen
python3 tools/mkhw.py tools/treiber.def CONFIG.SYS $B build.sh || exit 1
# alle uebrigen Dateien: Quelle Ziel (Stamm), dann \DOS
FILES="$B/task_cmd.exe CMD.EXE
       $B/CONFIG.SYS CONFIG.SYS  AUTOEXEC.CMD AUTOEXEC.CMD"
echo "Netzwerk"
# 286-Befehle ($CFLAGS): NE2000.SYS und TCPIP.SYS wie auf main (6.2)
# E1000.SYS (5.9): 386-Befehle nur in den Zugriffen aus drivers/hw386.h
for t in tcpip ne2000 e1000; do
    S=net; [ $t = tcpip ] || S=drivers
    wcc $CFLAGS -zu -fo=$B/net_$t.o $S/$t.c
    python3 tools/initcheck.py -q --roots init_ --seg ITEXT $B/net_$t.o || exit 1
    wlink $LINK name $B/net_$t.bin option map=$B/net_$t.map \
          file $B/dcrt0.o file $B/net_$t.o 2>&1 | grep -v W1014 || true
    python3 tools/mkfx.py --driver $B/stub.bin $B/net_$t.bin $B/net_$t.map $B/net_$t.sys
done
# WD8003.SYS und 3C503.SYS: DP8390 mit gemeinsamem Speicher, eine Quelle
# (3C503 mit -DEL2), 286-tauglich wie NE2000.SYS
for t in wd8003 3c503; do
    D=""; [ $t = 3c503 ] && D="-DEL2"
    wcc $CFLAGS -zu $D -fo=$B/net_$t.o drivers/wd8003.c
    python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/net_$t.o || exit 1
    wlink $LINK name $B/net_$t.bin option map=$B/net_$t.map \
          file $B/dcrt0.o file $B/net_$t.o 2>&1 | grep -v W1014 || true
    python3 tools/mkfx.py --driver $B/stub.bin $B/net_$t.bin $B/net_$t.map $B/net_$t.sys
done
# 3C509.SYS: 3Com EtherLink III ISA (3C509/3C509B), Port-E/A mit FIFO;
# PCNETISA.SYS: PCnet-ISA/ISA+/ISA II/32 aus drivers/pcnet.c mit -DISA,
# PCNET.SYS (5.9) = PCnet-PCI ohne
for t in 3c509 pcnetisa pcnet; do
    S=drivers/el3.c; D=""; [ $t = pcnetisa ] && S=drivers/pcnet.c && D="-DISA"
    [ $t = pcnet ] && S=drivers/pcnet.c
    wcc $CFLAGS -zu $D -fo=$B/net_$t.o $S
    python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $B/net_$t.o || exit 1
    wlink $LINK name $B/net_$t.bin option map=$B/net_$t.map \
          file $B/dcrt0.o file $B/net_$t.o 2>&1 | grep -v W1014 || true
    python3 tools/mkfx.py --driver $B/stub.bin $B/net_$t.bin $B/net_$t.map $B/net_$t.sys
done
DOSFILES="$B/CONFIG.TXT CONFIG.TXT  LINUX.MAC LINUX.MAC  $B/task_dmesg.exe DMESG.EXE  $B/task_cmdhelp.exe CMDHELP.EXE  $B/task_keyb.exe KEYB.EXE  $B/task_mem.exe MEM.EXE
       $B/task_more.exe MORE.EXE  $B/task_find.exe FIND.EXE  $B/task_grep.exe GREP.EXE
       $B/task_chkdsk.exe CHKDSK.EXE
       $B/task_attrib.exe ATTRIB.EXE  $B/task_move.exe MOVE.EXE  $B/task_deltree.exe DELTREE.EXE
       $B/task_tree.exe TREE.EXE  $B/task_label.exe LABEL.EXE  $B/task_choice.exe CHOICE.EXE
       $B/task_sort.exe SORT.EXE  $B/task_fc.exe FC.EXE  $B/task_xcopy.exe XCOPY.EXE
       $B/task_format.exe FORMAT.EXE  $B/task_sys.exe SYS.EXE  $B/task_convert.exe CONVERT.EXE  $B/task_eject.exe EJECT.EXE  $B/task_devload.exe DEVLOAD.EXE
       $B/task_edit.exe EDIT.EXE  $B/task_mode.exe MODE.EXE  $B/task_fdisk.exe FDISK.EXE
       $B/task_diskcopy.exe DISKCOPY.EXE  $B/task_subst.exe SUBST.EXE  $B/task_join.exe JOIN.EXE  $B/task_ansi.exe ANSI.EXE  $B/task_diskcomp.exe DISKCOMP.EXE  $B/task_comp.exe COMP.EXE
       $B/task_undel.exe UNDELETE.EXE  $B/task_scandisk.exe SCANDISK.EXE
       $B/task_print.exe PRINT.EXE  $B/task_defrag.exe DEFRAG.EXE  $B/task_taskman.exe TASKMAN.EXE  $B/task_rbox.exe RBOX.EXE  $B/task_setup.exe SETUP.EXE"
# \DOS\SYSTEM: was das System nachlaedt (Treiber, IFS, Pruefprogramme, Belegungen)
SYSFILES="$B/HW.LST HW.LST  $B/ifs_hpfs.ifs HPFS.IFS  $B/task_uhpfs.exe UHPFS.EXE  $B/hpfsboot.bin HPFSBOOT.BIN  $B/drv_aha154x.sys AHA154X.SYS  $B/drv_ide.sys IDE.SYS  $B/drv_ahci.sys AHCI.SYS  $B/drv_mouse.sys MOUSE.SYS  $B/drv_ncr5380.sys NCR5380.SYS  $B/drv_sb16.sys SB16.SYS
       $B/ifs_iso9660.ifs ISO9660.IFS  $B/task_ufat.exe UFAT.EXE
       $B/US.KBL US.KBL  $B/GB.KBL GB.KBL  $B/FR.KBL FR.KBL  $B/SP.KBL SP.KBL  $B/IT.KBL IT.KBL
       $B/DK.KBL DK.KBL  $B/NO.KBL NO.KBL  $B/SV.KBL SV.KBL  $B/PL.KBL PL.KBL"
# Hilfe zu den Programmen (hlp/, docs/WINHELP.md "Eigene Hilfe")
python3 tools/mkhlp.py $B/atdosde.hlp "Hilfe zu AT-DOS" include/athelp.h hlp/de/*.txt || exit 1
python3 tools/mkaudio.py $B                # Klangbeispiele fuer PLAY
nasm -f bin apps/rbtest.asm -o $B/rbtest.com  # Test der Kompatibilitaetsbox (5.1)
nasm -f bin apps/rbgfx.asm -o $B/rbgfx.com
nasm -f bin apps/rbfpu.asm -o $B/rbfpu.com
nasm -f bin apps/rbtime.asm -o $B/rbtime.com
nasm -f bin tools/bioscmp.asm -o $B/bioscmp.com          # Vergleichstest (docs/BOX-BIOS.md)
DEMOFILES="$B/bioscmp.com BIOSCMP.COM  $B/task_a.exe TASKA.EXE  $B/task_b.exe TASKB.EXE  $B/task_fragtest.exe FRAGTEST.EXE  $B/task_semtest.exe SEMTEST.EXE  $B/task_shrtest.exe SHRTEST.EXE  $B/task_nptest.exe NPTEST.EXE  $B/task_ipctest.exe IPCTEST.EXE  $B/task_c.exe TASKC.EXE
       $B/task_mousetst.exe MOUSETST.EXE  $B/task_graphics.exe GRAPHICS.EXE  $B/task_fputest.exe FPUTEST.EXE  $B/task_fpt.exe FPT.EXE
       $B/SOUND.WAV SOUND.WAV  $B/ODE.MID ODE.MID  $B/ODE.IMF ODE.IMF  $B/rbtest.com RBTEST.COM  $B/rbgfx.com RBGFX.COM  $B/rbfpu.com RBFPU.COM  $B/rbtime.com RBTIME.COM"
# Startabbild der Kompatibilitaetsbox (5.1): 360-KB-Diskette mit FreeDOS-
# Bootsektor, KERNEL.SYS zuerst (8086-Bau), FreeCOM, RBSHELL
echo "Box: Startabbild freedos.img"
nasm -f bin apps/rbshell.asm -o $B/rbshell.com
nasm -f bin apps/rbready.asm -o $B/rbready.com
nasm -f bin apps/rbhma.asm -o $B/rbhma.sys
# LTEMM (EMS-Treiber der Lo-tech-Karte, BSD, ltemm/HERKUNFT.txt): wasm
(cd ltemm && wasm -q -fo=../$B/ltemm.o LTEMM.ASM) || exit 1
wlink op quiet format dos name $B/ltemm.exe file $B/ltemm.o 2>&1 | grep -v -i "stack" || true
[ -s $B/ltemm.exe ] || { echo "FEHLER: ltemm.exe"; exit 1; }
rm -f $B/freedos.img
mformat -i $B/freedos.img -C -f 360 -B freedos/fat12com.bin -v FREEDOS ::
for f in KERNEL.SYS COMMAND.COM CONFIG.SYS COUNTRY.SYS; do
    mcopy -i $B/freedos.img freedos/$f ::$f
done
mcopy -i $B/freedos.img $B/rbshell.com ::RBSHELL.COM
mcopy -i $B/freedos.img $B/rbhma.sys ::RBHMA.SYS
mcopy -i $B/freedos.img $B/ltemm.exe ::LTEMM.EXE
mcopy -i $B/freedos.img ltemm/LICENSE.txt ::LTEMM.TXT
BOXFILES="$B/freedos.img FREEDOS.IMG  $B/rbready.com RBREADY.COM  $B/rbshell.com RBSHELL.COM  $B/rbhma.sys RBHMA.SYS  $B/ltemm.exe LTEMM.EXE  ltemm/LICENSE.txt LTEMM.TXT  freedos/DOSBOX.INI DOSBOX.INI  freedos/COMMAND.COM COMMAND.COM  freedos/MEM.EXE MEM.EXE  freedos/MEM.DE MEM.DE  freedos/CTMOUSE.COM CTMOUSE.COM  freedos/README.txt README.TXT  freedos/COPYING COPYING"
# Netz und Werkzeuge, die nicht auf Diskette 1 passen (Packprogramme, Netz-
# werkzeuge); Zeichensaetze fuer CODEPAGE=/CHCP (freedos/cp, tools/mkcp.py)
# HEAD/TAIL/WC/UNIQ/TR seit 17.12.2026 hier statt auf Diskette 1 (Platz
# fuer HPFS.IFS/UHPFS/HPFSBOOT, wie main)
HDDOS="$B/task_compress.exe COMPRESS.EXE  $B/task_cut.exe CUT.EXE  $B/task_head.exe HEAD.EXE  $B/task_tail.exe TAIL.EXE  $B/task_wc.exe WC.EXE  $B/task_uniq.exe UNIQ.EXE  $B/task_tr.exe TR.EXE  $B/task_gzip.exe GZIP.EXE  $B/task_gunzip.exe GUNZIP.EXE  $B/task_tar.exe TAR.EXE  $B/task_zip.exe ZIP.EXE  $B/task_unzip.exe UNZIP.EXE  $B/task_unarj.exe UNARJ.EXE  $B/task_unzoo.exe UNZOO.EXE  $B/task_unlha.exe UNLHA.EXE  $B/task_7zdec.exe 7ZDEC.EXE  $B/task_lha.exe LHA.EXE  $B/task_arj.exe ARJ.EXE  $B/task_zoo.exe ZOO.EXE  $B/task_7za.exe 7ZA.EXE  $B/task_cat.exe CAT.EXE  $B/task_strings.exe STRINGS.EXE  $B/task_md5sum.exe MD5SUM.EXE  $B/task_sha1sum.exe SHA1SUM.EXE  $B/task_hexdump.exe HEXDUMP.EXE  $B/task_xxd.exe XXD.EXE  $B/task_loop.exe LOOP.EXE  $B/task_packdisk.exe PACKDISK.EXE  $B/task_mkdosimg.exe MKDOSIMG.EXE  $B/task_ping.exe PING.EXE  $B/task_ipconfig.exe IPCONFIG.EXE  $B/task_nslookup.exe NSLOOKUP.EXE  $B/task_nc.exe NC.EXE  $B/task_wget.exe WGET.EXE  $B/task_ftp.exe FTP.EXE  $B/task_telnet.exe TELNET.EXE  $B/task_sntp.exe SNTP.EXE  $B/task_netstat.exe NETSTAT.EXE  $B/task_firewall.exe FIREWALL.EXE  $B/task_smbcli.exe SMBCLI.EXE  $B/task_net.exe NET.EXE  $B/task_net1.exe NET1.EXE  $B/task_kinit.exe KINIT.EXE  $B/task_klist.exe KLIST.EXE  $B/task_kdestroy.exe KDESTROY.EXE  $B/task_domjoin.exe DOMJOIN.EXE  $B/task_logon.exe LOGON.EXE  $B/task_hostname.exe HOSTNAME.EXE  $B/task_diff.exe DIFF.EXE  $B/task_patch.exe PATCH.EXE  $B/task_where.exe WHERE.EXE  $B/task_du.exe DU.EXE  $B/task_df.exe DF.EXE  $B/task_touch.exe TOUCH.EXE  $B/task_tee.exe TEE.EXE  $B/task_xargs.exe XARGS.EXE  $B/task_seq.exe SEQ.EXE  $B/task_sleep.exe SLEEP.EXE  $B/task_timeout.exe TIMEOUT.EXE  $B/task_share.exe SHARE.EXE  $B/task_base64.exe BASE64.EXE  $B/task_sha256sum.exe SHA256SUM.EXE  $B/task_sed.exe SED.EXE  $B/task_hexedit.exe HEXEDIT.EXE  $B/task_whois.exe WHOIS.EXE  $B/task_dig.exe DIG.EXE  $B/task_free.exe FREE.EXE  $B/task_uname.exe UNAME.EXE  $B/task_at.exe AT.EXE  $B/task_ps.exe PS.EXE  $B/task_kill.exe KILL.EXE  $B/task_pstree.exe PSTREE.EXE  $B/task_top.exe TOP.EXE  $B/task_uptime.exe UPTIME.EXE  $B/task_tracert.exe TRACERT.EXE  $B/task_arp.exe ARP.EXE  $B/task_route.exe ROUTE.EXE  $B/task_curl.exe CURL.EXE  $B/task_backup.exe BACKUP.EXE  $B/task_restore.exe RESTORE.EXE"
CPFILES=""
for f in freedos/cp/CP*.FNT; do CPFILES="$CPFILES $f $(basename $f)"; done
# Diskette 1 (startfaehig, Notfall, wie 6.x): System, \DOS, \DOS\SYSTEM mit
# Netztreibern (SETUP erkennt die Karte damit) und der Kompatibilitaetsbox
# (\DOS\MDOS - anders als 6.x, die Box muss auch von Diskette gehen);
# Disketten 2, 3, ...: Rest (Zeichensaetze, Packprogramme, Netzwerkzeuge, Demos),
# der Reihe nach aufgefuellt. Die Platte bekommt alles, SETUP.EXE kopiert
# dasselbe von den Disketten.
# Textprogramme nach \DOS\COMMAND (5.10, aus der 6.10): tools/comdir.py
# entscheidet am FX-Kopf, die Listen nennen weiter nur \DOS
COMDIR=$(python3 tools/comdir.py $DOSFILES)
case "$COMDIR" in *" SETUP.EXE "*) ;; *) echo "FEHLER: comdir.py kennt SETUP.EXE nicht"; exit 1 ;; esac
copy_files() {   # Ziel-Laufwerk fuer mcopy, z. B. "-i dos5.img ::"
    copy_list "$FILES" ""
    mmd $TARGET "${TO}DOS" "${TO}DOS/COMMAND" "${TO}DOS/SYSTEM" "${TO}DOS/SYSTEM/SFBANK"
    copy_list "$DOSFILES" "DOS/"
    copy_list "$SYSFILES" "DOS/SYSTEM/"
    copy_list "$B/net_tcpip.sys TCPIP.SYS  $B/net_ne2000.sys NE2000.SYS  FIREWALL.INI FIREWALL.INI" "DOS/SYSTEM/"
    mmd $TARGET "${TO}DOS/MDOS"         # Kompatibilitaetsbox auch von
    copy_list "$BOXFILES" "DOS/MDOS/"   # Diskette 1 (SCAT startet von A:)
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
# Rest als Liste "Quelle Ziel" mit Verzeichnis
EXTRA=""
add_extra() {
    sub=$2
    [ "$sub" = DOS/ ] && COMDIR="$COMDIR$(python3 tools/comdir.py $1)"
    set -- $1
    while [ $# -gt 0 ]; do
        s=$sub
        [ "$sub" = DOS/ ] && case "$COMDIR" in *" $2 "*) s=DOS/COMMAND/ ;; esac
        EXTRA="$EXTRA $1 $s$2"
        shift 2
    done
}
add_extra "$DEMOFILES" "DEMO/"
add_extra "$CPFILES" "DOS/SYSTEM/"
add_extra "$HDDOS" "DOS/"
# Tonwerkzeuge seit 15.12.2026 nicht mehr auf Diskette 1 (Platz fuer die
# Hardware-Erkennung in SETUP: HW.LST, CONFIG.TXT)
add_extra "$B/task_play.exe PLAY.EXE  $B/task_mixer.exe MIXER.EXE  $B/task_aweload.exe AWELOAD.EXE" "DOS/"
# MSD seit 22.12.2026 ebenso (Diskette 1 war auf 512 Byte voll; wie main)
add_extra "$B/task_msd.exe MSD.EXE" "DOS/"
# FM und LESS seit 25.12.2026 (Diskette 1 war ganz voll; wie main)
add_extra "$B/task_fm.exe FM.EXE  $B/task_less.exe LESS.EXE" "DOS/"
# CFDISK (5.7, wie main 6.7): FDISK bleibt auf Diskette 1
add_extra "$B/task_cfdisk.exe CFDISK.EXE" "DOS/"
# Netzwerkdrucker und blockweises Kopieren (5.9, aus der 6.9)
add_extra "$B/task_lpr.exe LPR.EXE  $B/task_dd.exe DD.EXE" "DOS/"
# Registrierung (Rueckport von main 6.6, 15.12.2026): REG und GPUPDATE in
# \DOS, der Dienst REGSRV (startet bei Bedarf) in \DOS\SYSTEM
add_extra "$B/task_reg.exe REG.EXE  $B/task_gpupdate.exe GPUPDATE.EXE  $B/task_regedit.exe REGEDIT.EXE" "DOS/"
add_extra "$B/task_regsrv.exe REGSRV.EXE" "DOS/SYSTEM/"
# HPFS (Rueckport von main 6.6, 14.12.2026): seit 17.12.2026 auf Diskette 1
# (SYSFILES, wie main e4ff018): SETUP formatiert HPFS-Partitionen aus FDISK
# und richtet darauf ein
# x87-Emulator (Rueckport von main 6.6, 17.12.2026, Merkliste (78)):
# SETUP schaltet ihn ohne 287 frei (treiber.def NOFPU)
add_extra "$B/drv_emu387.sys EMU387.SYS" "DOS/SYSTEM/"
add_extra "$B/drv_w32.sys W32.SYS  $B/drv_cirrus.sys CIRRUS.SYS" "DOS/SYSTEM/"
add_extra "$B/net_wd8003.sys WD8003.SYS  $B/net_3c503.sys 3C503.SYS  $B/net_3c509.sys 3C509.SYS  $B/net_pcnetisa.sys PCNETISA.SYS" "DOS/SYSTEM/"
# 5.6: Oberflaeche (GUI.EXE, eigene Programme mit ihren Symbolen)
add_extra "$B/win16.dll WIN16.DLL" "DOS/SYSTEM/"   # Win16-Schicht der GUI.EXE (5.8)
add_extra "$B/gui.exe GUI.EXE  $B/task_progman.exe PROGMAN.EXE  $B/task_winfile.exe WINFILE.EXE  $B/task_notepad.exe NOTEPAD.EXE  $B/task_clock.exe CLOCK.EXE  $B/task_calc.exe CALC.EXE  $B/task_sysinfo.exe SYSINFO.EXE  $B/task_conhost.exe CONHOST.EXE  $B/task_control.exe CONTROL.EXE  $B/task_taskmgr.exe TASKMGR.EXE  $B/task_printman.exe PRINTMAN.EXE  $B/task_winhelp.exe WINHELP.EXE  $B/task_corefont.exe COREFONT.EXE" "DOS/"
# freie Schriften der Oberflaeche (fonts/, SIL OFL 1.1, aus 6.6)
for f in fonts/*.TTF fonts/OFL.TXT fonts/README.txt; do add_extra "$f $(basename $f | tr a-z A-Z)" "DOS/FONTS/"; done
add_extra "$B/hellow.exe HELLOW.EXE  $B/cpltest.cpl CPLTEST.CPL  $B/task_gtest.exe GTEST.EXE  $B/task_colors.exe COLORS.EXE  $B/mmtest.exe MMTEST.EXE" "DEMO/"
# Multimedia (Rueckport von main 6.6, 17.12.2026, Merkliste (88)/(89)/(93)):
# Klangrecorder, CD-Spieler, CDPLAY und die Systemklaenge im Windows-
# Verzeichnis (WIN.INI [sounds], CONTROL "Klang")
add_extra "$B/task_soundrec.exe SOUNDREC.EXE  $B/task_cdplayer.exe CDPLAYER.EXE  $B/task_cdplay.exe CDPLAY.EXE  $B/task_media.exe MEDIA.EXE  $B/task_atsaver.exe ATSAVER.SCR  $B/task_ctlsys.exe CTLSYS.EXE  $B/task_ctldesk.exe CTLDESK.EXE  $B/cplrun.exe CPLRUN.EXE  $B/BELL.WAV BELL.WAV  $B/NOTICE.WAV NOTICE.WAV  $B/STOP.WAV STOP.WAV  $B/QUESTION.WAV QUESTION.WAV  $B/STAR.WAV STAR.WAV  $B/ATSTART.WAV ATSTART.WAV  $B/ATEND.WAV ATEND.WAV" "DOS/"
# Zubehoer aus osFree (Rueckport main 6.7, Merkliste (118)) und GW-BASIC
# (MIT, gwbasic/README.txt) fuer die Kompatibilitaetsbox (122)
add_extra "$B/cardfile.exe CARDFILE.EXE  $B/task_reversi.exe REVERSI.EXE" "DOS/"
add_extra "gwbasic/GWBASIC.EXE GWBASIC.EXE  gwbasic/LICENSE GWBASIC.LIC" "DOS/MDOS/"
# OS/2-1.x-Schicht (Rueckport main 6.7, Merkliste (124)-(128))
add_extra "$O2DLLS" "DOS/SYSTEM/"
# SSH, SFTP und SCP (Rueckport von main, 27.12.2026): letzte Diskette, dort ist Platz
add_extra "$B/task_ssh.exe SSH.EXE  $B/task_sftp.exe SFTP.EXE  $B/task_scp.exe SCP.EXE" "DOS/"
# Zubehoer aus 6.8 (28.12.2026, Wunsch des Nutzers) mit der Hilfe dazu
add_extra "$B/task_write.exe WRITE.EXE  $B/pbrush.exe PBRUSH.EXE  $B/task_charmap.exe CHARMAP.EXE  $B/task_terminal.exe TERMINAL.EXE  $B/task_calendar.exe CALENDAR.EXE  $B/task_recorder.exe RECORDER.EXE  $B/task_clipbrd.exe CLIPBRD.EXE  $B/packager.exe PACKAGER.EXE
       $B/task_cfgedit.exe CFGEDIT.EXE  $B/task_sol.exe SOL.EXE  $B/task_winmine.exe WINMINE.EXE  $B/atdosde.hlp ATDOSDE.HLP" "DOS/"
# E1000.SYS (5.9); REPLACE machte Platz fuer AHCI.SYS auf Diskette 1
add_extra "$B/net_e1000.sys E1000.SYS  $B/net_pcnet.sys PCNET.SYS  $B/drv_es137x.sys ES137X.SYS  $B/drv_mptscsi.sys MPTSCSI.SYS" "DOS/SYSTEM/"
# EXPAND ebenso (5.10: SETUP wuchs um den Umzug nach \DOS\COMMAND)
add_extra "$B/task_replace.exe REPLACE.EXE  $B/task_expand.exe EXPAND.EXE" "DOS/"
TARGET="-i $IMG" TO="::" copy_files
# Diskette 1 laedt HPFS.IFS: HPFS-Partitionen bekommen beim Start von
# Diskette ihre Buchstaben in Plattenreihenfolge (wie main 6.6,
# 17.12.2026, cfg_hpfs_line); Festplattenabbilder behalten die REM-Zeile
sed 's/^REM IFS=HPFS\.IFS/IFS=HPFS.IFS/' $B/CONFIG.SYS > $B/config.fd
grep -q '^IFS=HPFS\.IFS' $B/config.fd || { echo "build.sh: REM IFS=HPFS.IFS fehlt in CONFIG.SYS"; exit 1; }
mcopy -o -i $IMG $B/config.fd ::CONFIG.SYS
mcopy -i $IMG $B/atsys.com ::ATSYS.COM
# Startdatei der Diskette 1 ruft SETUP auf (SETUP laesst die Zeile weg)
{ cat AUTOEXEC.CMD; printf 'SETUP /START\r\n'; } > $B/autoexec.fd
mcopy -o -i $IMG $B/autoexec.fd ::AUTOEXEC.CMD
mlabel -i $IMG '::AT-DOS 1'
# Disketten 2 .. n: Dateien der Reihe nach, bei "voll" die naechste (1 KB
# Rand fuer SETUP.ID); Verzeichnisse je Diskette bei Bedarf
NFD=1
rm -f $B/dos5-[0-9]*.img
new_fd() {
    NFD=$((NFD + 1))
    FD=$B/dos5-$NFD.img
    rm -f $FD
    mformat -i $FD -C -f 1440 -v "AT-DOS $NFD" ::
    mmd -i $FD ::DOS ::DOS/COMMAND ::DOS/SYSTEM ::DOS/GUI ::DOS/FONTS ::DOS/MDOS ::DEMO
}
new_fd
set -- $EXTRA
while [ $# -gt 0 ]; do
    need=$(( ($(stat -c %s "$1") + 511) / 512 * 512 + 1024 ))
    free=$(mdir -i $FD :: 2>/dev/null | grep "bytes free" | sed 's/bytes free.*//' | tr -dc '0-9')
    [ "$free" -lt "$need" ] && new_fd
    mcopy -o -i $FD "$1" "::$2" || { echo "FEHLER: $2 passt auf keine Diskette"; exit 1; }
    shift 2
done
# SETUP.ID: Nummer, belegte KB aller Disketten (Fortschritt, Platz; SETUP
# fordert so viele Disketten an, wie Groessen dastehen)
used_kb() { mdu -s -i "$1" :: | awk '{print int($2 / 2)}'; }
KBS=$(used_kb $IMG)
for n in $(seq 2 $NFD); do KBS="$KBS $(used_kb $B/dos5-$n.img)"; done
# zweite Zeile (5.8): Version und Zahl der Dateien samt SETUP.ID - SETUP lehnt
# Disketten anderer Versionen ab und merkt, wenn ein Verzeichnis nicht ganz
# lesbar war
for n in $(seq 1 $NFD); do
    [ $n = 1 ] && I=$IMG || I=$B/dos5-$n.img
    printf 'ATDOS %s %s\r\nV%s %s\r\n' $n "$KBS" "$(head -1 VERSION | tr -d ' \r')" \
        $(($(mdir -/ -a -b -i $I :: | grep -vc '/$') + 1)) > $B/setup$n.id
    if [ $n = 1 ]; then mcopy -o -i $IMG $B/setup1.id ::SETUP.ID
    else mcopy -o -i $B/dos5-$n.img $B/setup$n.id ::SETUP.ID; fi
done
mdir -a -i $IMG :: | sed 's/^/  /'
mdir -i $IMG ::DOS | tail -2 | sed 's/^/  /'
for n in $(seq 2 $NFD); do
    echo "Setup-Diskette $n (dos5-$n.img)"
    mdir -i $B/dos5-$n.img :: | tail -1 | sed 's/^/  /'
done

# Setup-CD (6.6/5.6, wie NT/2000): Stamm = Diskette 1, \DISK2..\DISK5 die
# weiteren Disketten; startet per El Torito ohne Emulation (cdboot.asm,
# Micro-FSD fuer ISO 9660), Kernel liest sie danach mit IDE.SYS und
# ISO9660.IFS; SETUP kopiert alles ohne Diskettenwechsel
echo "Setup-CD (atdos-cd.iso)"
rm -rf $B/cdtree && mkdir -p $B/cdtree
mcopy -s -n -m -Q -i $IMG ::* $B/cdtree/
for n in $(seq 2 $NFD); do
    mkdir -p $B/cdtree/DISK$n
    mcopy -s -n -m -Q -i $B/dos5-$n.img ::* $B/cdtree/DISK$n/
done
# Platte oder CD kann an AHCI oder LSI Logic haengen (virtuelle Maschinen):
# die Treiber sind auf der CD aktiv, damit die Platte gleich C: ist; SETUP
# uebernimmt die Zeile nur mit passendem Controller. MPTSCSI.SYS liegt sonst
# auf Diskette 6
cp $B/drv_mptscsi.sys $B/cdtree/DOS/SYSTEM/MPTSCSI.SYS
sed 's/^REM BASEDEV=\(AHCI\|MPTSCSI\)\.SYS/BASEDEV=\1.SYS/' $B/config.fd > $B/cdtree/CONFIG.SYS
for t in AHCI MPTSCSI; do
    grep -q "^BASEDEV=$t\.SYS" $B/cdtree/CONFIG.SYS || { echo "build.sh: REM BASEDEV=$t.SYS fehlt in CONFIG.SYS"; exit 1; }
done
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
mmd c:DEMO c:DOS/GUI c:DOS/FONTS
set -- $EXTRA
while [ $# -gt 0 ]; do mcopy -o "$1" "c:$2"; shift 2; done
# Test-AVIs fuer MCI avivideo (MMTEST AVI, Medienwiedergabe), nur Platte
mcopy -o $B/avitest.avi c:DEMO/AVITEST.AVI
mcopy -o $B/cvtest.avi c:DEMO/CVTEST.AVI
# Pruefprogramme der OS/2-1.x-Schicht, nur Platte
for f in clipw16 task_cliptest; do mcopy -o $B/$f.exe c:DEMO/$(echo ${f#task_} | tr a-z A-Z).EXE; done   # nur Platte
for f in os2test clibtest os2thr os2dur; do mcopy -o $B/$f.exe c:DEMO/$(echo $f | tr a-z A-Z).EXE; done
mcopy -o $B/task_os2ntest.exe c:DEMO/OS2NTEST.EXE
mdir -a c: | sed 's/^/  /'
mdir c:DOS | sed 's/^/  /'
# Startplatte mit HPFS (Rueckport 6.6): derselbe Inhalt, Bootblock boot/hpfsboot.asm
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
