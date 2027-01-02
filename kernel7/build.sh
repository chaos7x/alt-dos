#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Baut den 7.x-Kernel (Versuch, docs/KERNEL7-START.md): build/k7/atdos7-fd.img
# (Startdiskette 1,44 MB) und atdos7-hd.img (IDE-Platte 130/16/63).
# Unabhaengig von ./build.sh (16 Bit). Werkzeuge: tools/setup-32.sh --cross,
# danach ". ~/.atdos32-env".
#
#   kernel7/build.sh ["Befehlszeile"]      z. B. "TEST=MEM" (test.sh)
#   K7OUT=/pfad kernel7/build.sh           anderes Ausgabeverzeichnis
set -e
cd "$(dirname "$0")"
B=${K7OUT:-../build/k7}; mkdir -p $B
B=$(cd $B && pwd)
P=i486-elf-
command -v ${P}gcc >/dev/null || { echo "Es fehlt ${P}gcc: tools/setup-32.sh --cross, dann . ~/.atdos32-env"; exit 1; }

VER=$(head -n1 VERSION | tr -d ' \r\n')
REV=$(git rev-parse --short HEAD 2>/dev/null || echo unbekannt)
[ -z "$(git status --porcelain -- . 2>/dev/null)" ] || REV=$REV+
D=$(date +%d.%m.%Y); NR=${GITHUB_RUN_NUMBER:-$(git rev-list --count HEAD 2>/dev/null || echo 0)}
printf '#define ATDOS_%s "%s"\n' VER "$VER" BUILD "$NR" REV "$REV" DATE "$D" \
    OEM "$(printf '%-8.8s' "ATDOS$VER")" > $B/atver.h
printf '%%define ATDOS_VER "%s"\n%%define ATDOS_OEM "%-8.8s"\n' "$VER" "ATDOS$VER" > $B/atver.inc

# -Os: auf dem 486 zaehlt jedes Byte im 8-KB-Cache. Ganzzahlregister, damit
# der Kernel die FPU der Programme nie anruehrt. Texte im Quelltext UTF-8,
# im Programm CP437.
CF="-std=gnu11 -march=i486 -mtune=i486 -Os -ffreestanding -fno-pic
 -mgeneral-regs-only -fno-stack-protector -fno-asynchronous-unwind-tables
 -fcf-protection=none -fomit-frame-pointer -fexec-charset=CP437
 -Wall -Wextra -Werror -Iinclude -Ix86 -I$B"

python3 ../tools/mkkbl.py $B                    # kbd_gr.h

# Programme (Ring 3). Die Befehlszeile steckt im Kernel, damit auch die
# Diskette bedienbar ist, PTEST nur fuer seine Pruefung; die anderen liegen
# auf der Platte (DTEST und WTEST nur auf den Testplatten von mkdisk.py).
CHK="chk/fat.c chk/scan.c chk/uhpfs.c chk/uext.c"   # Pruefkerne; die Quellen der 6.x sind nicht unser Stil
# NTFS nimmt den Treiber des Kernels samt dessen Headern
${P}gcc ${CF/-mgeneral-regs-only/} -Ichk -I. -funsigned-char -ffunction-sections -fdata-sections \
    -c chk/ntfs.c -o $B/chkntfs.o
CHK="$CHK $B/chkntfs.o"
CW="-Wno-all -Wno-extra -ffunction-sections -fdata-sections -Wl,--gc-sections"
for f in shell conhost autochk dhcp ptest dtest wtest; do
    x=; q=prog/$f.c
    case $f in shell) x=utf.c;; autochk) q="chk/autochk.c chk/mini.c chk/kind.c utf.c $CHK"; x="-Ifapi -Ichk -funsigned-char $CW";; esac
    ${P}gcc ${CF/-mgeneral-regs-only/} -include atver.h -nostdlib -static -Iprog -Wl,-z,max-page-size=4096 \
        -Wl,-z,noexecstack -T prog/prog.ld $q $x -lgcc -o $B/$f.elf
    python3 ../tools/cpucheck.py --allow cpucheck.erlaubt $B/$f.elf
    ${P}strip -s $B/$f.elf
done
# Anzeigedienst und Programme mit Fenstern (WINTEST nur zum Pruefen)
nat() {                                         # Name, Quellen
    local n=$1; shift
    ${P}gcc ${CF/-mgeneral-regs-only/} -nostdlib -static -Iprog -Wl,-z,max-page-size=4096 \
        -Wl,-z,noexecstack -T prog/prog.ld "$@" -lgcc -o $B/$n.elf
    python3 ../tools/cpucheck.py --allow cpucheck.erlaubt $B/$n.elf
    ${P}strip -s $B/$n.elf
}
nat display display/server.c display/setup.c display/wall.c utf.c display/cards.c display/uifont.c efi/font.c
sym() { python3 mksym.py $B/sym_$1.c "${@:2}"; }     # Name, fenster|text, Symbole
sym term fenster DOS
sym clock fenster CLOCK
sym wintest fenster FENSTER
sym ctltest fenster FENSTER
sym progman fenster PROGMAN GRUPPE STANDARD FENSTER DOS
sym edit text NOTEPAD
sym taskman text TASKMGR
sym notepad fenster NOTEPAD
sym winfile fenster WINFILE
sym calc fenster CALC
sym sol fenster SOL
sym charmap fenster CHARMAP
sym write fenster WRITE
sym terminal fenster TERMINAL
sym calendar fenster CALENDAR
sym taskmgr fenster TASKMGR
sym control fenster CONTROL CPFARBE CPMAUS CPTAST CPZEIT CPLAND CPSCHR CPDESK CPPORT CPDRUCK CPKLANG CPNETZ CPKONSOL CPDIENST DEVMGR CPMIDI CPCODEC
sym ctlsys fenster CPNETZ CPDIENST CPKONSOL
sym ctlmidi fenster CPMIDI
sym ctlcodec fenster CPCODEC
sym printman fenster CPDRUCK
sym winhelp fenster WINHELP
sym ctldesk fenster CPDESK CPSCHR
sym atsaver fenster CPDESK
sym cdplayer fenster CDPLAYER
sym media fenster MEDIA                     # nur zum Pruefen der MCI (mediatest.py)
sym player fenster PLAYER
sym soundrec fenster SOUNDREC
sym mem text SYSINFO
sym sysinfo fenster SYSINFO
sym devmgr fenster DEVMGR
sym diskman fenster DISKMAN
sym cfgedit fenster CFGEDIT
sym pifedit fenster PIFEDIT
sym winmine fenster WINMINE
sym reversi fenster REVERSI
sym cardfile fenster CARDFILE
sym popup fenster POPUP
sym recorder fenster RECORDER
sym pbrush fenster ../osfree/pbrush/paint.ico
sym ipconfig text CPNETZ
sym fdisk text DISKMAN
sym cfdisk text DISKMAN
sym chkdsk text DISKMAN
nat term prog/term.c prog/ui.c prog/dsp.c $B/sym_term.c
for f in clock wintest; do nat $f prog/$f.c prog/dsp.c $B/sym_$f.c; done

# FAPI32 (fapi/) und die Programme darauf. Quellen der 6.x bleiben, wo sie
# sind, und bekommen statt apps/fapi.h die Fassung fuer 32 Bit.
mkdir -p $B/fapi
FF="${CF/-mgeneral-regs-only/} -ffunction-sections -fdata-sections"
L=
for f in fapi/base fapi/env fapi/file fapi/exec fapi/con fapi/info fapi/devinfo fapi/net fapi/ufs fapi/npipe fapi/sound utf; do
    ${P}gcc $FF -c $f.c -o $B/fapi/$(basename $f).o
    L="$L $B/fapi/$(basename $f).o"
done
rm -f $B/libfapi32.a
${P}ar rcs $B/libfapi32.a $L
fapi() {                                        # Name, Schalter, Quellen
    local n=$1 opt=$2; shift 2
    [ ! -f $B/sym_$n.c ] || set -- "$@" $B/sym_$n.c
    ${P}gcc $FF $opt -Ifapi -Iprog -nostdlib -static -Wl,--gc-sections \
        -Wl,-z,max-page-size=4096 -Wl,-z,noexecstack -T prog/prog.ld "$@" \
        $B/libfapi32.a -lgcc -o $B/$n.elf
    python3 ../tools/cpucheck.py --allow cpucheck.erlaubt $B/$n.elf
    cp $B/$n.elf $B/$n.sym                      # mit Namen, fuer den Debugger
    ${P}strip -s $B/$n.elf
}
# Medien: Bibliothek der 6.x (apps/medlib.h), Dateileser (codec/rd/) und der Lader fuer
# die Dekoder *.COD. Gelinkt wird nur, was ein Programm davon braucht
mkdir -p $B/med
MF="$FF -include fapi32.h -Ifapi -Iprog -funsigned-char -Wno-all -Wno-extra"
L=
for f in medlib medmidi medcd codreg; do
    ${P}gcc $MF -c ../apps/$f.c -o $B/med/$f.o; L="$L $B/med/$f.o"
done
for f in ../codec/rd/*.c; do
    n=$(basename $f .c)
    ${P}gcc $MF -include fapi/med32.h -DRDRENTRY=rdr_$n -c $f -o $B/med/rd_$n.o; L="$L $B/med/rd_$n.o"
done
${P}gcc $FF -Ifapi -Iprog -c fapi/media.c -o $B/med/media.o
rm -f $B/libmed32.a; ${P}ar rcs $B/libmed32.a $L $B/med/media.o
# Fenster der FAPI32 (gui/): dieselbe Schnittstelle wie apps/atgui.h
L=
for f in base core video print draw bitmap menu ctl edit list mdi dlg misc pcm snddec sound midi avi mci setting filedlg font fontdlg help helpreq helpsrv journal; do
    ${P}gcc $FF -include fapi32.h -Ifapi -Iprog -Igui -c gui/$f.c -o $B/fapi/gui_$f.o
    L="$L $B/fapi/gui_$f.o"
done
for f in dsp run; do
    ${P}gcc $FF -Ifapi -Iprog -c prog/$f.c -o $B/fapi/gui_$f.o
    L="$L $B/fapi/gui_$f.o"
done
# Drucken: Einstellungen und Seitendatei fuer die Programme, die Module (pdr/) nur
# fuer PRINT. Was sie koennen, fragt mkprn beim Bauen
mkdir -p $B/print
for m in pcl ps dotmatrx; do
    PD="-include print/pdr32.h -DPDIENTRY=pdi_$(echo $m | sed 's/matrx//') -funsigned-char -w"
    gcc $PD -c ../pdr/$m.c -o $B/print/h_$m.o
    ${P}gcc $FF $PD -c ../pdr/$m.c -o $B/print/$m.o
done
gcc -include print/pdr32.h print/mkprn.c $B/print/h_*.o -o $B/print/mkprn
$B/print/mkprn > $B/print/prntab.c
for f in print/set print/page $B/print/prntab; do
    ${P}gcc $FF -include fapi32.h -Ifapi -Iprog -Igui -Iprint -c $f.c -o $B/fapi/prn_$(basename $f).o
    L="$L $B/fapi/prn_$(basename $f).o"
done
# Hinting der TrueType-Schriften: derselbe Text wie in der 6.x
${P}gcc $FF -include fapi32.h -Ifapi -Iprog -Igui -funsigned-char -Wno-all -Wno-extra -c ../gui/ttint.c -o $B/fapi/gui_ttint.o
L="$L $B/fapi/gui_ttint.o"
# Bilddekoder fuer Videos, ebenso
${P}gcc $FF -Igui -funsigned-char -fno-strict-aliasing -Wno-all -Wno-extra -DFAPI32 -c ../gui/vdec.c -o $B/fapi/gui_vdec.o
L="$L $B/fapi/gui_vdec.o"
rm -f $B/libgui32.a
${P}ar rcs $B/libgui32.a $L
fapi hallo "-include fapi32.h" prog/hallo.c
fapi ctltest "-include fapi32.h -Igui" prog/ctltest.c -L$B -lgui32
fapi prntest "-include fapi32.h -Igui" prog/prntest.c -L$B -lgui32
fapi mcitest "-include fapi32.h -Igui" prog/mcitest.c -L$B -lgui32
fapi medtest "-include fapi32.h -funsigned-char -Wno-all -Wno-extra" ../tests/codec/medtest.c ../apps/util.c -L$B -lmed32
fapi progman "-include atver.h -I$B" prog/progman.c prog/grpfile.c prog/run.c prog/uifile.c prog/ui.c prog/dsp.c -L$B -lgui32
fapi notepad "-include atver.h -I$B" prog/notepad.c prog/uifile.c prog/ui.c prog/dsp.c -L$B -lgui32
WFWARN="-Wno-all -Wno-extra"           # nicht unser Stil, Typfehler meldet GCC trotzdem
# Datei-Manager von Microsoft (MIT), siehe winfile/README.md
python3 mkres.py winfile/wfres.rc winfile.h $B/wfres.c
fapi winfile "-include fapi32.h -Igui -Iwinfile -fcommon -funsigned-char $WFWARN" winfile/*.c $B/wfres.c -L$B -lgui32
ALT="-include fapi32.h -include atver.h -I. -I$B -funsigned-char -Wno-all -Wno-extra"
fapi print "$ALT -Igui -Wl,-u,lib_com_open" ../apps/task_print.c print/render.c ../apps/util.c $B/print/pcl.o $B/print/ps.o \
    $B/print/dotmatrx.o -L$B -lgui32
# Bootsektoren der 6.x, fuer die Abbilder unten und als C-Feld fuer SYS
sed -n 's/^#define \(G[HEA]_[A-Z]*\) *\([0-9A-Fa-fx]*\).*/\1 equ \2/p' ../include/gpt.h > $B/gptoff.inc
for f in boot hdboot fat32boot mbr gptmbr cdboot hpfsboot extboot ntfsboot convboot; do
    nasm -f bin -I$B/ -I../boot/ ../boot/$f.asm -o $B/$f.bin
done
python3 - $B > $B/bootcode.h <<'PYEOF'
import sys
for name, f, at in ("boot_fd", "boot", 0), ("boot_hd", "hdboot", 0), \
        ("boot_32", "fat32boot", 0), ("boot_32b", "fat32boot", 512), \
        ("conv_boot", "convboot", 0):
    d = open(f"{sys.argv[1]}/{f}.bin", "rb").read()[at:at + 512]
    print(f"static const unsigned char {name}[512] = {{ {', '.join(map(str, d))} }};")
with open(sys.argv[1] + "/mbrcode.h", "w") as g:        # FDISK und SETUP
    for name, f, n in ("mbr_code", "mbr", 446), ("gpt_code", "gptmbr", 440):
        d = open(f"{sys.argv[1]}/{f}.bin", "rb").read()[:n]
        print(f"static const unsigned char {name}[{n}] = {{ {', '.join(map(str, d))} }};", file=g)
PYEOF
# Programme der 6.x mit Fenster; ihre Texte sind ANSI. Der Pfad ../build der Quellen
# fuehrt nach $B/build
mkdir -p $B/build/icons $B/inc
python3 ../tools/mkcards.py $B/build/icons/cards.h
python3 -c "import sys; sys.path.insert(0, '../tools'); import mkicons; mkicons.devicons('$B/build/icons/devicons.h')"
python3 ../tools/mkmines.py ../osfree/winmine/rc $B/build/icons/mines.h
WINAPPS="calc sol charmap calendar taskmgr write terminal control printman winhelp ctldesk atsaver cdplayer media player sysinfo soundrec devmgr diskman cfgedit popup recorder ctlsys ctlmidi ctlcodec pifedit reversi winmine"
for t in $WINAPPS; do
    case $t in calc) u=;; *) u="../apps/acc.c ../apps/util.c";; esac
    case $t in winhelp) u="../apps/hlpfile.c ../apps/util.c";; esac
    case $t in taskmgr) u="$u fapi/policy.c";; esac
    case $t in cfgedit) u=../apps/util.c;; esac
    case $t in pifedit) u="$u ../apps/pif.c -Wl,-u,med_proc";; esac
    case $t in popup) u="$u fapi/nbapi.c -Wl,-u,med_proc";; recorder) u="$u -Wl,-u,med_proc";; esac
    case $t in diskman) u="../apps/partplan.c ../apps/partlib.c ../apps/gptlib.c ../apps/util.c";; esac
    # othello.c laeuft ueber sq[0][0..63]: GCC darf daraus nichts folgern
    case $t in reversi) u="$u ../apps/othello.c -fno-aggressive-loop-optimizations";; esac
    case $t in devmgr) u="$u -I$B/build/icons";; esac
    case $t in player) u="../apps/util.c -Ifapi -L$B -lmed32";; esac
    case $t in ctlcodec) u="../apps/codedit.c ../apps/util.c -L$B -lmed32 -Wl,-u,med_proc";; esac
    case $t in control) u=../apps/mixini.c;; ctldesk|atsaver) u="-Wl,-u,tt_use -DCRYPTO_HOST -DCRYPT_C32 fapi/crypt32.c ../apps/crypto.c ../apps/util.c";; esac
    fapi $t "$ALT -Igui -I$B/inc -DGUI_ANSI -include atgui.h" ../apps/task_$t.c $u -L$B -lgui32
done
# Win16-Zubehoer aus osfree/, siehe osfree/README.md: windows.h und Laufzeit in osfree/ hier.
# Fremder Code, daher ohne unsere Warnungen
OSF="cardfile pbrush"
for t in $OSF; do
    O="-Iosfree -Igui -Ifapi -Iprog -I../osfree/$t -DGUI_ANSI"
    python3 osfree/rc.py ../osfree/$t/*.rc $B/rc_$t.c -- ${P}gcc -ffreestanding $O
    fapi $t "-include fapi32.h $O -DW_NAME=\"$t\" -funsigned-char -finput-charset=ISO-8859-1 -fexec-charset=ISO-8859-1 -fno-strict-aliasing -std=gnu99 -w -Wl,-u,med_proc" osfree/win.c osfree/gdi.c osfree/commdlg.c ../osfree/$t/*.c $B/rc_$t.c -L$B -lgui32
done
fapi cmd "$ALT -Wl,-u,lib_com_open" ../apps/task_cmd.c ../apps/pif.c fapi/policy.c
fapi cmdhelp "$ALT" ../apps/task_cmdhelp.c
fapi snddec "-include fapi32.h -funsigned-char $(printf -- '-Wl,--wrap=Aud%s ' Open Write Left Drain Close)" prog/snddec.c ../apps/util.c -L$B -lmed32
fapi thumb "$ALT -Wl,--wrap=med_thread" ../apps/task_thumb.c ../apps/util.c -L$B -lmed32
fapi codecs "$ALT" ../apps/task_codecs.c ../apps/codedit.c ../apps/util.c -L$B -lmed32
# Werkzeuge der 6.x, unveraendert neu uebersetzt (Platte, \DOS)
TOOLS="attrib cdplay eject choice deltree edit fc find kill label less mem mixer more move play ps pstree sleep
 lspci sort taskman top tree xcopy"
for t in $TOOLS; do
    u=../apps/util.c
    case $t in play) u="$u -Iprog -L$B -lmed32";; esac
    case $t in less|mem) u=;; mixer) u="$u ../apps/mixini.c";; taskman) u="$u fapi/policy.c";; esac  # less, mem: ohne
    fapi $t "$ALT" ../apps/task_$t.c $u
done

# Programme der 5.x und 6.x, wie sie sind (docs/FAPI16-7X.md)
fapi fapi16 "-include fapi32.h -include atver.h -I$B -Wl,-u,lib_com_open" fapi16/main.c fapi16/calls.c fapi16/ipc.c fapi16/mod.c fapi16/low.c
mkdir -p $B/f16
python3 ../tools/mknative.py ../gui/native.txt ../gui $B/f16
fapi fapi16w "-include fapi32.h -include atver.h -I$B -I$B/f16 -Igui -Wl,-u,lib_com_open -Wl,-u,med_proc" fapi16/main.c fapi16/calls.c \
    fapi16/ipc.c fapi16/mod.c fapi16/low.c fapi16/gui.c -L$B -lgui32
fapi rec "$ALT -I../apps" prog/rec.c ../apps/util.c
for t in ping ipconfig tracert nslookup; do
    fapi $t "$ALT" ../apps/task_$t.c ../apps/util.c
done
C="crypto pki sha512 tls rnd"
fapi wget "$ALT -DCRYPTO_HOST -DCRYPT_C32" fapi/crypt32.c ../apps/task_wget.c ../apps/util.c $(printf '../apps/%s.c ' $C)
# Netzlaufwerke: SMBCLI bedient sie (kernel7/ufs.c), NET verbindet
fapi smbcli "$ALT -DCRYPTO_HOST -DCRYPT_C32" fapi/crypt32.c \
    $(printf '../apps/%s.c ' task_smbcli tz util utf smb3c sha512 rnd crypto arcutil)
fapi nc "$ALT" ../apps/task_nc.c ../apps/util.c
# DOS-Box (docs/BOX-7X.md); -fno-delete-null-pointer-checks: ihr Speicher beginnt bei 0
fapi dosbox "-Wl,-u,lib_com_open -include fapi32.h -fno-delete-null-pointer-checks -fno-strict-aliasing -Wno-maybe-uninitialized" box/main.c box/bios.c box/dev.c \
    box/files.c box/mem.c box/vdd.c box/vems.c box/vmouse.c box/vcom.c box/vsb.c box/snd.c box/ini.c box/dem.c box/vga.c box/insn.c box/bios10.c box/font8.c box/dpmi.c box/dosx.c efi/font.c
fapi netbios "$ALT" ../apps/task_netbios.c ../apps/util.c
fapi lpr "$ALT" ../apps/task_lpr.c ../apps/util.c
fapi net "$ALT" fapi/nbapi.c $(printf '../apps/%s.c ' task_net util arcutil tz)
fapi telnet "$ALT" $(printf '../apps/%s.c ' task_telnet wterm util)
python3 ../tools/mkblow.py | sed -n 's/^ *dd \(.*\)/\1,/p' > $B/inc/blowpi.h
fapi ssh "$ALT -DCRYPTO_HOST -DCRYPT_C32 -DED_SIGN -I$B/inc" fapi/crypt32.c fapi/blow32.c \
    $(printf '../apps/%s.c ' task_ssh ssh wterm util crypto pki sha512 rnd ed25519 keyfile)
TOOLS="$TOOLS ping ipconfig tracert nslookup wget telnet ssh smbcli net lpr netbios nc dosbox fapi16 fapi16w"

# Laufwerke umwandeln: die Dateisysteme des Kernels noch einmal, mit -DCONVERT (conv/conv.c)
mkdir -p $B/conv
for f in fat hpfs ext ntfs cache utf fs conv/kern conv/conv fmt/mkfat fmt/mkntfs; do
    ${P}gcc -Ihost ${CF/-mgeneral-regs-only/} -DCONVERT -Ifmt -Ichk -I. -Iconv -funsigned-char -ffunction-sections -fdata-sections \
        -c $f.c -o $B/conv/$(basename $f).o
done
${P}gcc ${CF/-mgeneral-regs-only/} -Ifapi -include fapi32.h -include atver.h -Wno-all -Wno-extra -ffunction-sections -fdata-sections \
    -c ../apps/gptlib.c -o $B/conv/gptlib.o
${P}objcopy --keep-global-symbol=chk_ntfs $B/chkntfs.o $B/conv/chkntfs.o
${P}gcc ${CF/-mgeneral-regs-only/} -include atver.h -nostdlib -static -Iprog -Ifapi -Ichk -Iconv -funsigned-char $CW \
    -Wl,-z,max-page-size=4096 -Wl,-z,noexecstack -T prog/prog.ld conv/autoconv.c conv/dos.c chk/fat.c chk/scan.c chk/uhpfs.c \
    chk/uext.c chk/kind.c $B/conv/*.o -lgcc -o $B/autoconv.elf
python3 ../tools/cpucheck.py $B/autoconv.elf
cp $B/autoconv.elf $B/autoconv.sym
${P}strip -s $B/autoconv.elf
fapi chkdsk "-include fapi32.h -include atver.h -I$B -Ichk -funsigned-char -Wno-all -Wno-extra" chk/chkdsk.c $CHK ../apps/gptlib.c
fapi convert "" conv/convert.c
fapi format "-include fapi32.h -include atver.h -I$B -Ifmt -Ichk -funsigned-char -Wno-all -Wno-extra" fmt/format.c fmt/mkfat.c fmt/mkntfs.c \
    chk/uhpfs.c chk/uext.c ../apps/gptlib.c ../apps/util.c
PART="../apps/partlib.c ../apps/gptlib.c ../apps/util.c"
fapi fdisk "$ALT -I../apps" ../apps/task_fdisk.c $PART
fapi cfdisk "$ALT -I../apps" ../apps/task_cfdisk.c ../apps/partplan.c $PART
fapi setup "$ALT -I../apps" setup/setup.c $PART
fapi sys "$ALT -Ichk -Dchk_out=puts" \
    ../apps/task_sys.c chk/uext.c ../apps/gptlib.c ../apps/util.c
TOOLS="$TOOLS codecs chkdsk convert format fdisk cfdisk setup sys"

O=
for f in x86/entry x86/trap progs; do
    nasm -f elf32 -I$B/ $([ "$1" != TEST=PROC ] || echo -DPTEST) $f.asm -o $B/$(basename $f).o
    O="$O $B/$(basename $f).o"
done
cc7() {                                         # Quellen -> Objekte, Namen in R
    R=
    for f in "$@"; do
        ${P}gcc $CF -c $f.c -o $B/$(basename $f).o
        R="$R $B/$(basename $f).o"
    done
}
cc7 main dev selftest testsched cons fb print pmem kmem timer sched wait kobj pipe port vm proc syscall \
    cache blk fs fat ufs file utf random drivers/kbd drivers/floppy drivers/ide drivers/dma drivers/serial drivers/parport \
    x86/cpu x86/acpi x86/irq x86/paging x86/user x86/v86
O="$O$R"
grp() { local n=$1; shift; cc7 "$@"; ${P}ld -r $R -o $B/grp_$n.o; O="$O $B/grp_$n.o"; }
grp ahci drivers/ahci
grp nvme drivers/nvme
grp virtio drivers/virtio drivers/vblk drivers/vscsi
grp scsi drivers/scsihost
grp x54x drivers/x54x
grp ncr drivers/ncr8xx
grp aic drivers/aic7xxx
grp net net/net net/sock net/tcp drivers/vnet drivers/rtl8139 drivers/e100
# seltene Netzkarten: jede fuer sich, sie werden einzeln frei
grp tul drivers/tulip
grp pcn drivers/pcnet
grp rhi drivers/rhine
grp epi drivers/epic
grp dpm drivers/dp83815
grp e1k drivers/e1000
grp vmx drivers/vmxnet3
grp ne2k drivers/ne2000
grp el3 drivers/el3
grp wd drivers/wd8003
grp el2 drivers/el2
grp usb drivers/usb drivers/usbkbd drivers/usbmouse drivers/usbstor drivers/usbprn
for h in uhci ohci ehci xhci; do grp $h drivers/$h; done
grp cd iso9660 cdaudio
grp hpfs hpfs
grp ext ext
grp exfat exfat
grp ntfs ntfs
grp snd sound
grp sb drivers/sb
grp isa drivers/isasnd
grp ac97 drivers/ac97
grp es drivers/es137x
grp hda drivers/hda
grp disp display drivers/mouse x86/vga
grp late config drivers/pci drivers/idepci
${P}gcc -nostdlib -static -Wl,--no-warn-rwx-segments -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 \
    -Wl,-Map,$B/kernel.map -T kernel.ld $O -lgcc -o $B/kernel.elf
# nur Befehle, die der 486 kennt
python3 ../tools/cpucheck.py --allow cpucheck.erlaubt $B/kernel.elf
cp $B/kernel.elf $B/kernel.sym                  # mit Symbolen fuer gdb
${P}strip -s $B/kernel.elf

${HOSTCC:-gcc} -O2 -Wall -Wextra -Werror mkpack.c -o $B/mkpack
$B/mkpack $B/kernel.elf $B/kernel.pak
nasm -f bin -I$B/ -DCMDLINE="\"$1\"" loader.asm -o $B/ATDOS.SYS
N=$(stat -c %s $B/ATDOS.SYS)
[ $N -le $((432 * 1024)) ] || { echo "ATDOS.SYS zu gross ($N, Grenze 432 KB)"; exit 1; }

# UEFI-Lader (64-Bit-PE, nur ab x64). Er nimmt den Kernel aus ATDOS.SYS.
EFI=$B/BOOTX64.EFI; W=x86_64-w64-mingw32-gcc
rm -f $EFI
if command -v $W >/dev/null; then
    nasm -f win64 efi/jump.asm -o $B/jump.o
    $W -std=gnu11 -Os -ffreestanding -mno-red-zone -mgeneral-regs-only -fshort-wchar \
        -fno-stack-protector -fno-asynchronous-unwind-tables -fno-ident \
        -Wall -Wextra -Werror -Iinclude -nostdlib -Wl,--subsystem,10 -Wl,-e,efi_main \
        -Wl,--no-insert-timestamp -s efi/loader.c efi/font.c $B/jump.o -o $EFI
else
    echo "Ohne $W (tools/setup-32.sh): die Platte startet nur ueber das BIOS"
fi

# Datentraeger mit den Bootsektoren der 6.x
export MTOOLS_SKIP_CHECK=1
FD=$B/atdos7-fd.img
rm -f $FD
mformat -i $FD -C -f 1440 -v 'AT-DOS 7' -B $B/boot.bin ::
mcopy -i $FD $B/ATDOS.SYS ::ATDOS.SYS           # erste Datei: zusammenhaengend
mattrib -i $FD +r +s +h ::ATDOS.SYS
HD=$B/atdos7-hd.img
rm -f $HD
truncate -s $((130 * 16 * 63 * 512)) $HD
printf 'drive c: file="%s" partition=1\nmtools_skip_check=1\n' "$HD" > $B/mtoolsrc
export MTOOLSRC=$B/mtoolsrc
mpartition -I -B $B/mbr.bin c:
mpartition -c -t 130 -h 16 -s 63 -a c:
mformat -H 63 -v AT-DOS7 c:
python3 ../tools/sysboot.py $HD $((63 * 512)) $B/hdboot.bin
mcopy $B/ATDOS.SYS c:ATDOS.SYS
mattrib +r +s +h c:ATDOS.SYS
mcopy $B/hallo.elf c:HALLO.EXE
mcopy $B/ptest.elf c:PTEST.EXE
mcopy $B/cmd.elf c:CMD.EXE
for f in CONFIG.SYS AUTOEXEC.CMD; do
    sed 's/$/\r/' $f | mcopy - c:$f
done
mmd c:DOS c:DOS/SYSTEM
mcopy $B/conhost.elf c:DOS/SYSTEM/CONHOST.EXE
mcopy $B/snddec.elf c:DOS/SYSTEM/SNDDEC.EXE
mcopy $B/thumb.elf c:DOS/SYSTEM/THUMB.EXE
mcopy $B/autochk.elf c:DOS/SYSTEM/AUTOCHK.EXE
mcopy $B/autoconv.elf c:DOS/SYSTEM/AUTOCONV.EXE
mcopy $B/hpfsboot.bin c:DOS/SYSTEM/HPFSBOOT.BIN     # fuer SYS
mcopy $B/extboot.bin c:DOS/SYSTEM/EXTBOOT.BIN
mcopy $B/ntfsboot.bin c:DOS/SYSTEM/NTFSBOOT.BIN
mcopy $B/dhcp.elf c:DOS/DHCP.EXE
awk '/^##/ || /^-----BEGIN/ {i=1} i {print} /^-----END/ || /^##/ {i=0}' ../certs/cacert.pem | \
    mcopy - c:DOS/SYSTEM/CACERT.PEM
sed 's/$/\r/' GUI.CMD | mcopy - c:DOS/GUI.CMD
for t in $TOOLS rec display progman winfile notepad term clock print $WINAPPS $OSF wintest ctltest prntest; do
    mcopy $B/$t.elf c:DOS/$(echo $t | tr a-z A-Z).EXE
done
# DOS-Box: das DOS der 6.x, unveraendert. ATDOSCM.SYS uebersetzt nur Watcom
mmd c:DOS/MDOS
W=${WATCOM:-$HOME/watcom}
[ -x $W/binl64/wcc ] || W=$HOME/at32/watcom
if [ -x $W/binl64/wcc ]; then
    (cd ..; WATCOM=$W INCLUDE=$W/h PATH=$W/binl64:$PATH bash atdoscm/build.sh $B)
    nasm -f bin -I$B/ ../apps/boxshell.asm -o $B/boxshell.com
    mcopy $B/atdoscm.sys c:DOS/MDOS/ATDOSCM.SYS
    mcopy $B/boxshell.com c:DOS/MDOS/BOXSHELL.COM
    mcopy ../atdoscm/CONFIG.SYS ../freedos/{COMMAND.COM,MEM.EXE,MEM.DE,DOSBOX.INI,BOXAUTO.BAT,COPYING} c:DOS/MDOS
    mcopy ../freedos/README.txt c:DOS/MDOS/README.TXT
    mcopy ../msdos4/COMMAND4.COM c:DOS/MDOS
    mcopy ../msdos4/LICENSE c:DOS/MDOS/COMMAND4.LIC
    # Dekoder des Codec-Dienstes: eigene frisch uebersetzt, die aus libavcodec liegen
    # fertig im Repository. Nur freie (module.txt); MP3F.COD ist nur zum Vergleich
    (cd ..; PATH=$W/binl64:$PATH INCLUDE=$W/h bash codec/build.sh $B/codec >/dev/null)
    for t in mp3 wave mpeg1 msmpeg4 oldvid; do
        mcopy $B/codec/$t.cod c:DOS/SYSTEM/$(echo $t | tr a-z A-Z).COD
    done
else
    echo "Ohne Open Watcom (WATCOM=): DOSBOX.EXE findet kein ATDOSCM.SYS, MP3.COD u. a. fehlen"
fi
mcopy ../codec/av/AV.COD c:DOS/SYSTEM
for t in $(awk '$2 == "F" {print $1}' ../codec/avv/module.txt); do
    mcopy ../codec/avv/$t.COD c:DOS/SYSTEM
done
mcopy ../codec/avv/README.txt c:DOS/SYSTEM/AVVIDEO.TXT
mcopy ../codec/av/README.txt c:DOS/SYSTEM/AVCODEC.TXT
mcopy ../LICENSES/LGPL-2.1.txt c:DOS/SYSTEM/AVCODEC.LIC
for l in de en; do                      # Hilfe: Texte der 6.x ohne das, was hier fehlt
    case $l in de) t="Hilfe zu AT-DOS";; en) t="AT-DOS Help";; esac
    python3 ../tools/mkhlp.py --linie 7 $B/atdos$l.hlp "$t" ../include/athelp.h ../hlp/$l/*.txt
    mcopy $B/atdos$l.hlp c:DOS/ATDOS$(echo $l | tr a-z A-Z).HLP
done
python3 ../tools/mkaudio.py $B                  # Systemklaenge und Hoerproben
mmd c:DEMO
mcopy $B/{BELL,NOTICE,STOP,QUESTION,STAR,ATSTART,ATEND}.WAV c:DOS
mcopy $B/{SOUND.WAV,ODE.MID,ODE.IMF} c:DEMO
mren c:DOS/ATSAVER.EXE c:DOS/ATSAVER.SCR
mmd c:DOS/FONTS                         # eigene Schriften (OFL)
mcopy ../fonts/*.TTF ../fonts/OFL.TXT c:DOS/FONTS
if [ -f $EFI ]; then                    # dieselbe Platte startet auch ohne BIOS
    mmd c:EFI c:EFI/BOOT
    mcopy $EFI c:EFI/BOOT/BOOTX64.EFI
fi
python3 ../tools/syscheck.py $HD                # nimmt SYS /A alles Eigene mit?

# Setup-CD: dieselben Dateien ohne die Pruefprogramme, Start ueber cdboot.asm
# der 6.x oder UEFI (dafuer ein kleines FAT-Abbild mit Lader und Kernel)
CD=$B/atdos7-cd.iso
rm -rf $CD $B/cd $B/efi.img
mkdir $B/cd
mcopy -s -n c:/ $B/cd/
rm $B/cd/{HALLO,PTEST,DOS/MEDIA,DOS/WINTEST,DOS/CTLTEST,DOS/PRNTEST}.EXE
if [ -f $EFI ]; then
    mformat -i $B/efi.img -C -f 720 ::
    mmd -i $B/efi.img ::EFI ::EFI/BOOT
    mcopy -i $B/efi.img $EFI ::EFI/BOOT/BOOTX64.EFI
    mcopy -i $B/efi.img $B/ATDOS.SYS ::
fi
python3 ../tools/mkiso.py $CD --tree $B/cd --boot $B/cdboot.bin --label ATDOS7 \
    $([ ! -f $EFI ] || echo --efi $B/efi.img)

${P}size $B/kernel.sym
echo "ATDOS.SYS $N Byte -> $FD, $HD, $CD"
