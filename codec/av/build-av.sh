#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# build-av.sh [QUELLE [BAUVERZEICHNIS [ZIEL.cod]]] : libavcodec als Dekoder-
# block AV.COD bauen (docs/CODEC-AV.md, README.txt). Braucht GCC mit -m32,
# NASM, make, python3. QUELLE = Verzeichnis oder Archiv, Vorgabe die Dateien
# aus ffmpeg-8.0-teil.tar.xz; fuer andere Schalter die ganze Quelle nehmen.
# FMT="aac alac flac vorbis opus wmav1 wmav2 ac3", CPU=486, OPT=-O2, FIX=1 (AAC ohne Koprozessor),
# WORK=Arbeitsspeicher, LC= (leer) = AAC auch mit SBR, PS und USAC (Patente)
set -e
A=$(cd "$(dirname "$0")" && pwd); Q=${1:-$A/ffmpeg-8.0-teil.tar.xz}; T=
[ -n "$2" ] || { T=$(mktemp -d); trap 'rm -r "$T"' EXIT; }
B=${2:-$T}; mkdir -p "$B"; B=$(realpath "$B"); Z=$(realpath -m "${3:-$B/av.cod}"); [ -n "$2" ] || Z=$A/AV.COD
[ -f "$Q" ] && { mkdir -p "$B/quelle"; tar xf "$Q" -C "$B/quelle"; Q=$(echo "$B"/quelle/*); }; S=$(realpath "$Q")
LC=${LC-1}
FMT=${FMT:-aac alac flac vorbis opus wmav1 wmav2 ac3}; OPT=${OPT:--O2}; CPU=${CPU:-486}
case " $FMT" in *" vorbis"*|*" opus"*|*" wma"*|*" ac3"*) FL=0x17 ;; *" aac"*) FL=0x17; [ -n "$FIX" ] && FL=0x16 ;; *) FL=0x16 ;; esac
F="-m32 -march=i$CPU -mtune=i586 -mno-mmx -mno-sse -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -U_FORTIFY_SOURCE -ffunction-sections -fdata-sections"
D=; N=; M=; for f in aac alac flac vorbis opus wmav1 wmav2 ac3; do
    case " $FMT " in *" $f "*) d=$f; [ $f = aac ] && [ -n "$FIX" ] && d=aac_fixed; D="$D,$d"; case $f in opus|ac3) M="$M $f" ;; wmav*) M="$M wma${f#wmav}" ;; vorbis) N="$N vorb" ;; *) N="$N $f" ;; esac ;; *) X="$X -DNO${f^^}" ;; esac; done
cd "$B"
# Fourier-Tabellen nur bis 8192 Punkte (die groesseren belegen 16 MB)
[ -d src ] || { cp -r "$S" src; python3 - src/libavutil/tx_template.c <<'P'
import re, sys
f = sys.argv[1]; s = open(f).read()
for n in (16384, 32768, 65536, 131072, 262144, 524288, 1048576, 2097152):
    s = re.sub(r'(?m)^ *SR_TABLE\(%d\).*\n' % n, '', s)
    s = re.sub(r'(?m)^DECL_SR_CODELET\(%d,.*\n' % n, '', s)
    s = re.sub(r'(?m)^ *&TX_NAME\(ff_tx_fft%d_ns_def\),\n' % n, '', s)
open(f, 'w').write(s)
P
# Opus ohne libswresample (avstub.c hat das Noetige)
sed -i 's/^opus_decoder_deps="swresample"//' src/configure
sed -i 's/#include "options_table.h"/static const AVOption avcodec_options[] = {{ NULL }};/' src/libavcodec/options.c
# nur AAC-LC: von HE-AAC bleibt der Kern (halbe Bandbreite)
[ -n "$LC" ] && python3 - src/libavcodec/aac/aacdec.c <<'P'
import sys
f = sys.argv[1]; s = open(f).read()
for a, b in (("    case EXT_SBR_DATA:\n", "    case EXT_SBR_DATA:\n        skip_bits_long(gb, 8 * cnt - 4);\n        return res;\n"),
             ("    if (m4ac->frame_length_short && m4ac->sbr == 1) {", "    m4ac->sbr = m4ac->ps = 0;\n    if (m4ac->frame_length_short && m4ac->sbr == 1) {")):
    assert s.count(a) == 1, a
    s = s.replace(a, b)
open(f, 'w').write(s)
P
}; S=$B/src; [ -n "$LC" ] && X="$X -DLCONLY"
[ -f libavcodec/libavcodec.a ] || {
"$S/configure" --enable-cross-compile --target-os=none --arch=x86_32 --cpu=i$CPU --cc="gcc -m32" \
    --extra-cflags="$F" --optflags="$OPT" --extra-ldflags="-m32 -no-pie" --disable-everything --disable-autodetect \
    --disable-programs --disable-doc --disable-avdevice --disable-avformat --disable-avfilter --disable-swscale \
    --disable-swresample --disable-network --disable-pthreads --disable-asm --disable-x86asm --disable-debug \
    --disable-error-resilience --disable-runtime-cpudetect --disable-logging --enable-hardcoded-tables $CONF --enable-decoder=${D#,} > conf.log
make -j4 libavcodec/libavcodec.a libavutil/libavutil.a > make.log 2>&1; }
gcc $F $OPT $X ${FIX:+-DAACFIX} -I. -I"$S" -c "$A/avblk.c" -o avblk.o
gcc $F -O2 -fno-builtin -fno-tree-loop-distribute-patterns -w -c "$A/avlibc.c" -o avlibc.o
gcc $F -O2 $X -c "$A/avtab.c" -o avtab.o
gcc $F $OPT $X ${FIX:+-DAACFIX} -I. -I"$S" -w -c "$A/avstub.c" -o avstub.o
nasm -f elf32 -dAV_WORK=${WORK:-0x200000} -dAV_NAME="'libavcodec'" -dAV_FMTS="'${N# }'" -dAV_MORE="'${M# }'" -dAV_FLAGS=$FL "$A/avstart.asm" -o avstart.o
ld -m elf_i386 -T "$A/av.ld" --gc-sections -z muldefs --no-warn-rwx-segments -Map av.map -o av.elf avstart.o avblk.o avstub.o avtab.o --start-group libavcodec/libavcodec.a libavutil/libavutil.a avlibc.o --end-group
objcopy -O binary -j .all av.elf "$Z"
size av.elf; ls -l "$Z"
