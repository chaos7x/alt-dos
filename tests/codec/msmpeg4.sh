#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Dateileser AVI.RDR und Dekoder MSMPEG4.COD unter Linux gegen ffmpeg pruefen
# (docs/MEDIEN.md). Braucht gcc -m32 und ffmpeg; nach codec/build.sh.
#   msmpeg4.sh [ORDNER] [FILM.MPG mit DivX 3 ...]
set -e
cd "$(dirname "$0")/../.."
T=${1:-/tmp/mtest}; [ $# -gt 0 ] && shift; mkdir -p $T
C="gcc -m32 -w tests/codec/vrun.c"
mk() {
    o=$1; shift
    [ -f $T/$o ] || ffmpeg -v error -y -f lavfi -i "testsrc2=size=320x240:rate=25,trim=duration=40" \
        -f lavfi -i "aevalsrc=sin(2*PI*t*(200+20*t)):s=44100:d=40" -b:v 500k -g 100 "$@" $T/$o
}
mk v3mp3.avi -c:v msmpeg4 -c:a libmp3lame -b:a 128k
mk v2pcm.avi -c:v msmpeg4v2 -c:a pcm_s16le
mk v3adpcm.avi -c:v msmpeg4 -c:a adpcm_ms
mk v3film.avi -c:v msmpeg4 -c:a pcm_s16le -r 24000/1001
[ -f $T/zwei.avi ] || ffmpeg -v error -y -i $T/v3mp3.avi -i $T/v2pcm.avi -map 0:v -map 0:a -map 1:a -c copy $T/zwei.avi
python3 -c "
import sys
d = open(sys.argv[1] + '/v3mp3.avi', 'rb').read()
open(sys.argv[1] + '/ohneidx.avi', 'wb').write(d[:d.rindex(b'idx1')])
open(sys.argv[1] + '/halb.avi', 'wb').write(d[:len(d) // 2])" $T
$C codec/rd/avi.c -DCODFILE='"build/codec/msmpeg4.cod"' -O2 -o $T/acod
$C codec/rd/mpeg.c -DCODFILE='"build/codec/msmpeg4.cod"' -O2 -o $T/mcod
$C codec/rd/avi.c codec/msmpeg4/msmpeg4.c -O1 -g -fsanitize=address,undefined \
   -fno-sanitize=shift,alignment,signed-integer-overflow -fno-sanitize-recover=undefined -o $T/aasan
gcc -m32 -w -O2 tests/codec/avicheck.c codec/rd/avi.c -o $T/acheck
rc=0
for f in v3mp3 v2pcm v3adpcm v3film zwei ohneidx halb; do
    echo "== $f"
    $T/acod $T/$f.avi info
    if [ $f != halb ]; then             # letztes Bild unvollstaendig
        ffmpeg -v quiet -y -flags bitexact -idct simple -i $T/$f.avi -map 0:v -fps_mode passthrough \
            -f rawvideo -pix_fmt yuv420p $T/ff.yuv
        $T/acod $T/$f.avi yuv 2>/dev/null | cmp - $T/ff.yuv && echo "Bilder gleich" || rc=1
    fi
    $T/acod $T/$f.avi seek 60 || rc=1
    $T/acheck $T/$f.avi 100 || rc=1
done
for f; do echo "== $f"; $T/mcod "$f" seek 100 || rc=1; done
export ASAN_OPTIONS=detect_leaks=0
$T/aasan $T/v3mp3.avi fuzz ${FUZZ:-40}
$T/aasan $T/v2pcm.avi fuzz ${FUZZ:-40}
echo; [ $rc = 0 ] && echo fertig || echo FEHLER
exit $rc
