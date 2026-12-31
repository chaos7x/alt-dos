#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Alte AVI-Verfahren (OLDVID.COD, AVI.RDR) unter Linux gegen ffmpeg pruefen
# (docs/MEDIEN.md). Braucht gcc -m32 und ffmpeg; nach codec/build.sh.
#   oldvid.sh [ORDNER] [weitere AVI-Dateien ...]
set -e
cd "$(dirname "$0")/../.."
T=${1:-/tmp/otest}; [ $# -gt 0 ] && shift; mkdir -p $T
mk() {
    o=$1; sz=$2; shift 2
    [ -f $T/$o.avi ] || ffmpeg -v error -y -f lavfi -i "testsrc2=size=$sz:rate=15,trim=duration=16" \
        -f lavfi -i "aevalsrc=sin(2*PI*t*(200+20*t)):s=22050:d=16" -g 60 "$@" -c:a pcm_u8 $T/$o.avi
}
mk cvid 320x240 -c:v cinepak
mk cvidklein 164x124 -c:v cinepak
mk cram16 320x240 -c:v msvideo1
mk rle8 320x240 -c:v msrle -pix_fmt pal8
mk raw24 160x120 -c:v rawvideo -pix_fmt bgr24
mk raw16 162x120 -c:v rawvideo -pix_fmt rgb555le
mk raw8 160x120 -c:v rawvideo -pix_fmt pal8
python3 tests/codec/oldvid.py $T
C="gcc -m32 -w tests/codec/vrun.c codec/rd/avi.c"
$C -DCODFILE='"build/codec/oldvid.cod"' -O2 -o $T/ocod
$C codec/oldvid/oldvid.c -O1 -g -fsanitize=address,undefined \
   -fno-sanitize=shift,alignment -fno-sanitize-recover=undefined -o $T/oasan
rc=0
for f in $T/*.avi "$@"; do
    echo "== $(basename "$f")"
    ffmpeg -v quiet -y -i "$f" -map 0:v -fps_mode passthrough -f rawvideo -pix_fmt bgr24 $T/ff.raw
    $T/ocod "$f" bgr 24 | cmp - $T/ff.raw && echo "Bilder gleich" || rc=1
    $T/ocod "$f" seek 40 || rc=1
done
export ASAN_OPTIONS=detect_leaks=0
for f in cvid cvidklein cram16 cram8 rle8 rle4 raw8 raw24 palette; do
    $T/oasan $T/$f.avi fuzz ${FUZZ:-30}
done
echo; [ $rc = 0 ] && echo fertig || echo FEHLER
exit $rc
