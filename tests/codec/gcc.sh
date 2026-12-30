# SPDX-License-Identifier: GPL-2.0-or-later
# gcc.sh LIED.mp3 : dieselben Quellen mit GCC (32 Bit, i486, wie spaeter in
# der 7.x) uebersetzen und die Ausgabe mit der des Blocks vergleichen; die
# beiden runden die 64-Bit-Produkte verschieden, erlaubt ist 1 Stufe
L=$(realpath "$1") && [ -f "$L" ] || exit 1; cd "$(dirname "$0")/../.." || exit 1
W=$(mktemp -d); trap 'rm -r "$W"' EXIT; M=codec/mp3/mad
gcc -m32 -no-pie -O1 -w -o $W/block tests/codec/codrun.c || exit 1
gcc -m32 -no-pie -march=i486 -O2 -fgnu89-inline -w -DDIREKT -DFPM_64BIT -DOPT_SSO -DSIZEOF_INT=4 -DHAVE_LIMITS_H -DNDEBUG -DMP3_WORK=65536 \
    -o $W/direkt tests/codec/codrun.c codec/mp3/mp3mad.c $M/bit.c $M/stream.c $M/frame.c $M/layer12.c $M/layer3.c $M/huffman.c $M/synth.c || exit 1
$W/block build/codec/mp3.cod "$L" $W/a.raw || exit 1
$W/direkt build/codec/mp3.cod "$L" $W/b.raw || exit 1
python3 - $W/a.raw $W/b.raw <<'P'
import sys, array
a, b = (array.array('h', open(f, 'rb').read()) for f in sys.argv[1:3])
m = max((abs(x - y) for x, y in zip(a, b)), default=0)
print('groesste Abweichung %d Stufe(n)' % m)
sys.exit(len(a) != len(b) or m > 1)
P
