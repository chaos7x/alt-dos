# SPDX-License-Identifier: GPL-2.0-or-later
# alle.sh NAME : Tasks, Sitzungen, SUBST, Box, Pipes und Oberflaeche in QEMU;
# spielt c1 bis c9 mit ../k.py ab, Bilder in r_cN_NAME/
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; I=$BAUM/build/atdos-hd.img
mcopy -n -i $I@@32256 ::/DOS/COMMAND/SLEEP.EXE sl.exe 2>/dev/null; cp "$T/s3.cmd" .
python3 -I - <<'P'
# SLEEP.EXE gleicher Laenge, aber mit lauter UD2: laeuft es, war der alte Code weg
import struct
b=bytearray(open('sl.exe','rb').read()); fx=struct.unpack_from('<H',b,0x3c)[0]
off=struct.unpack_from('<H',b,fx+4)[0]; cs=struct.unpack_from('<H',b,fx+16)[0]
for i in range(off,off+cs,2): b[i:i+2]=b'\x0f\x0b'
open('sl2.exe','wb').write(b)
P
for t in ${FAELLE:-c1 c2 c3 c5 c7 c8 c9}; do python3 "$D/k.py" ${t}_$v $I "$T/$t.txt" & done; wait
cat r_c3_$v/o/S3.TXT | iconv -f cp437 -t utf8; ls r_c*_$v/*.png
