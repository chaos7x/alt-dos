#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# build-avv.sh [QUELLE [BAUVERZEICHNIS [MODUL ...]]] : die Bilddekoder aus
# libavcodec als Dekoderbloecke (module.txt, docs/CODEC-AVV.md) bauen. Ergebnis
# in BAUVERZEICHNIS/*.COD; ohne BAUVERZEICHNIS landen die freien Module hier.
# QUELLE = Verzeichnis oder Archiv von FFmpeg 8.0, Vorgabe das Archiv hier.
# Braucht GCC mit -m32, NASM, make, python3.
set -e -o pipefail
A=$(cd "$(dirname "$0")" && pwd); Q=${1:-$A/ffmpeg-8.0-bild.tar.xz}; T=
[ -n "$2" ] || { T=$(mktemp -d); trap 'rm -r "$T"' EXIT; }
B=${2:-$T}; mkdir -p "$B"; B=$(realpath "$B"); shift $(($# < 2 ? $# : 2))
[ -f "$Q" ] && { mkdir -p "$B/quelle"; tar xf "$Q" -C "$B/quelle"; Q=$(echo "$B"/quelle/ffmpeg*); }; S=$(realpath "$Q")
liste() { grep -v "^#" "${LISTE:-$A/module.txt}"; }     # LISTE: eigene Liste, docs/CODEC-BAUEN.md
F="-m32 -march=i586 -mtune=generic -mno-mmx -mno-sse -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -U_FORTIFY_SOURCE -ffunction-sections -fdata-sections -mno-red-zone"
cd "$B"
# zlib (nur Auspacken) fuer PNG, ZMBV, TSCC, CSCD; liegt neben FFmpeg
Z=$(echo "$(dirname "$S")"/zlib-1.3.1)
[ -f zl/libz.a ] || { mkdir -p zl; for f in adler32 crc32 inflate inftrees inffast zutil uncompr; do
    gcc $F -O2 -w -DNO_GZIP -c "$Z/$f.c" -o zl/$f.o; done; ar rcs zl/libz.a zl/*.o; }
D=$(liste | tr ' ' '\n' | sed -n 's/^\([a-z0-9_]*\):.*/\1/p' | paste -sd,)
[ "$(cat fertig 2>/dev/null)" = "$D" ] || {
P=aac,aac_latm,ac3,dca,mlp,amr,gsm,h264,hevc,mpeg4video,mpegvideo,vp8,vp9,vc1,vvc,mjpeg,dnxhd,h263,h261,flv
"$S/configure" --enable-cross-compile --target-os=linux --arch=x86_32 --cc="gcc -m32" --extra-cflags="$F -I$Z" \
    --optflags=-O2 --extra-ldflags="-m32 -no-pie -L$B/zl" --enable-zlib --disable-everything --disable-autodetect --disable-programs \
    --disable-doc --disable-avdevice --disable-avformat --disable-avfilter --disable-swscale --disable-swresample \
    --disable-network --disable-pthreads --disable-debug --disable-logging --enable-runtime-cpudetect \
    --disable-avx --enable-decoder=$D --enable-parser=$P > conf.log
make -j$(nproc) libavcodec/libavcodec.a libavutil/libavutil.a > make.log 2>&1; echo "$D" > fertig; }
G="$F -march=i686 -O2 -w -I. -I$S -I$Z"
gcc $G -fno-builtin -fno-tree-loop-distribute-patterns -DHEAP_LOW -c "$A/../av/avlibc.c" -o x_libc.o
gcc $G -fno-builtin -fno-tree-loop-distribute-patterns -c "$A/ssemem.c" -o x_mem.o
nasm -f elf32 "$A/../vidmmx.asm" -o x_mmx.o
liste | while read N ART W X L; do
    [ $# = 0 ] || case " $* " in *" $N "*) ;; *) continue ;; esac
    mkdir -p m_$N
    python3 - "$N" $L > m_$N/liste.h <<'P'
import sys
# Parser je Dekoder: der von libavcodec haette alle in jedem Modul
P = dict(h264='h264', svq3='', hevc='hevc', mpeg4='mpeg4video', mpeg2video='mpegvideo', vp8='vp8', vp9='vp9',
         aac='aac', aac_latm='aac_latm', dca='dca', truehd='mlp', eac3='ac3', amrnb='amr', amrwb='amr',
         vc1='vc1', vvc='vvc', mjpeg='mjpeg', dnxhd='dnxhd', h263='h263', h261='h261')
print("/* erzeugt von build-avv.sh */\n#define DECS", end='')
ps = []
for a in sys.argv[2:]:
    d, k = a.split(':')
    c = [c for c in k.ljust(4)]
    print(" \\\n    D(%s, CODEC_ID('%s','%s','%s','%s'), 0)" % (d, *c), end='')
    if P.get(d):
        ps.append(P[d])
print("\n#define PARS" + "".join(" P(%s)" % p for p in dict.fromkeys(ps)))
P
    K=$(echo $L | tr ' ' '\n' | sed 's/.*://' | paste -sd' ')
    K1=; K2=; for k in $K; do [ -z "$K2" ] && [ $((${#K1} + ${#k})) -lt 23 ] && K1="$K1 $k" || K2="$K2 $k"; done
    [ ${#K2} -le 40 ] || { echo "FEHLER: $N hat zu viele Kennungen"; exit 1; }
    H=vidblk; E=; [ $X != 0 ] || { H=sndblk; E=SND; }
    gcc $G ${E:+-D$E} -Im_$N -c "$A/$H.c" -o m_$N/huelle.o
    LC=; [ $N != AVSND ] || LC=-DLCONLY         # AAC ohne SBR, PS und USAC (Patente)
    gcc $G ${E:+-D$E} $LC -Im_$N -c "$A/avvstub.c" -o m_$N/stub.o
    nasm -f elf32 ${E:+-dAV_$E} -dAV_WORK=$W -dAV_WPIX=$X -dAV_NAME="'$N'" -dAV_FMTS="'${K1# }'" -dAV_MORE="'${K2# }'" "$A/avvstart.asm" -o m_$N/start.o
    O=                      # TTA in Matroska nennt die Laenge nicht: Ende des letzten Rahmens am Rest erkennen
    case $L in *tta:*) O=m_$N/tta.o
        sed 's/if (i == s->last_frame_length &&/if ((i == s->last_frame_length || framelen - i > 7) \&\&/; s/framelen = s->last_frame_length;/framelen = i;/' "$S/libavcodec/tta.c" > m_$N/tta.c
        grep -q 'framelen - i > 7' m_$N/tta.c && gcc $G -I$S/libavcodec -c m_$N/tta.c -o $O ;; esac
    [ -z "$LC" ] || { python3 - "$S/libavcodec/aac/aacdec.c" m_$N/aacdec.c <<'P'
import sys
s = open(sys.argv[1]).read()            # wie codec/av/build-av.sh
for a, b in (("    case EXT_SBR_DATA:\n", "    case EXT_SBR_DATA:\n        skip_bits_long(gb, 8 * cnt - 4);\n        return res;\n"),
             ("    if (m4ac->frame_length_short && m4ac->sbr == 1) {", "    m4ac->sbr = m4ac->ps = 0;\n    if (m4ac->frame_length_short && m4ac->sbr == 1) {")):
    assert s.count(a) == 1, a
    s = s.replace(a, b)
open(sys.argv[2], 'w').write(s)
P
        gcc $G -DHAVE_AV_CONFIG_H -I$S/libavcodec/aac -I$S/libavcodec -c m_$N/aacdec.c -o m_$N/aacdec.o; O="$O m_$N/aacdec.o"; }
    [ -n "$E" ] || O=x_mem.o
    # HEVC: eigene SSE4.1-Kerne (hevcsse.c), dazu dieselben C-Quellen von libavcodec
    # noch einmal, vom Uebersetzer fuer SSE4.1 umgesetzt
    case $L in *hevc:*) V="$(echo "$G" | sed 's/-O2/-O3/; s/-mno-sse//') -I$S/libavcodec -I$S/libavcodec/hevc -msse4.1 -mno-mmx -mtune=haswell"
        gcc $G -msse4.1 -mno-mmx -c "$A/hevcsse.c" -o m_$N/hsse.o
        gcc $V -Dff_hevc_dsp_init=hevc_dsp_auto -Dff_hevc_epel_filters=xe -Dff_hevc_qpel_filters=xq -c "$S/libavcodec/hevc/dsp.c" -o m_$N/dspa.o
        gcc $V -Dff_hevc_pred_init=hevc_pred_auto -c "$S/libavcodec/hevc/pred.c" -o m_$N/preda.o
        O="$O --wrap=ff_hevc_dsp_init --wrap=ff_hevc_pred_init m_$N/hsse.o m_$N/dspa.o m_$N/preda.o" ;; esac
    ld -m elf_i386 -z noexecstack -T "$A/../av/av.ld" --gc-sections -z muldefs --no-warn-rwx-segments -Map m_$N/map -o m_$N/elf m_$N/start.o \
        m_$N/huelle.o m_$N/stub.o $O x_mmx.o --start-group libavcodec/libavcodec.a libavutil/libavutil.a zl/libz.a x_libc.o --end-group
    objcopy -O binary -j .all m_$N/elf $N.COD
    size m_$N/elf | awk -v n=$N 'NR == 2 {printf "%-8s %5d KB, im Speicher %5d KB\n", n, $1 / 1024, $4 / 1024}'
    [ -z "$T" ] || { [ $ART = P ] && { mkdir -p "$A/pat"; cp $N.COD "$A/pat/"; } || cp $N.COD "$A/"; }
done
