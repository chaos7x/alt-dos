#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Dateileser MPEG.RDR und Dekoder MPEG1.COD unter Linux gegen ffmpeg pruefen
# (docs/MEDIEN.md). Braucht gcc -m32 und ffmpeg; nach codec/build.sh.
set -e
cd "$(dirname "$0")/../.."
T=${1:-/tmp/vtest}; mkdir -p $T
C="gcc -m32 -w tests/codec/vrun.c codec/rd/mpeg.c"
[ -f $T/df.mpg ] || {
    F="ffmpeg -v error -y -f lavfi -i"
    A="-f lavfi -i sine=440:sample_rate=44100,atrim=duration=12 -c:a mp2 -b:a 192k -f mpeg"
    for r in 25 30000/1001; do
        $F "testsrc2=size=352x288:rate=$r,trim=duration=12" $A -c:v mpeg1video -b:v 1150k -bf 2 -g 15 $T/t${r%%/*}.mpg
    done
    ffmpeg -v error -y -i $T/t25.mpg -an -c:v copy $T/t25.m1v
    $F "testsrc2=size=720x576:rate=25,trim=duration=4" -c:v mpeg1video -b:v 4M -bf 0 -g 12 -timecode 01:59:58:00 $T/big.mpg
    $F "testsrc2=size=352x240:rate=30000/1001,trim=duration=8" -c:v mpeg1video -b:v 1M -bf 2 -g 18 -timecode "00:00:58;20" $T/df.mpg
    # Video-CD: Sektoren zu 2352 Byte in RIFF CDXA
    python3 - $T <<'P'
import sys, struct
d = open(sys.argv[1] + '/t25.mpg', 'rb').read(); o = b''
for i in range(0, len(d), 2324):
    o += bytes(24) + d[i:i+2324].ljust(2324, b'\0') + bytes(4)
open(sys.argv[1] + '/vcd.dat', 'wb').write(b'RIFF' + struct.pack('<I', len(o) + 36) + b'CDXAfmt ' +
    struct.pack('<I', 16) + bytes(16) + b'data' + struct.pack('<I', len(o)) + o)
P
}
$C -DCODFILE='"build/codec/mpeg1.cod"' -O2 -o $T/vcod
$C codec/mpeg1/mpeg1.c -O1 -g -fsanitize=address,undefined -fno-sanitize=shift,alignment -fno-sanitize-recover=undefined -o $T/vasan
for f in t25.mpg t30000.mpg t25.m1v vcd.dat big.mpg df.mpg; do
    echo "== $f"
    $T/vcod $T/$f info
    ffmpeg -v error -y -i $T/$f -map 0:v:0 -fps_mode passthrough -pix_fmt yuv420p -f rawvideo $T/ff.yuv 2>/dev/null ||
        cp $T/t25.yuv $T/ff.yuv
    $T/vcod $T/$f yuv > $T/our.yuv 2> $T/$f.txt
    [ $f = t25.mpg ] && cp $T/ff.yuv $T/t25.yuv
    python3 tests/codec/psnr.py $T/our.yuv $T/ff.yuv
    $T/vcod $T/$f seek 60
done
export ASAN_OPTIONS=detect_leaks=0
$T/vasan $T/t25.mpg fuzz ${FUZZ:-40}
$T/vasan $T/big.mpg fuzz ${FUZZ:-40}
echo; echo fertig
