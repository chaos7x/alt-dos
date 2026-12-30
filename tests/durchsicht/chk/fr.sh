# SPDX-License-Identifier: GPL-2.0-or-later
# fr.sh : CHKDSK /F auf HPFS mit stark zerstueckelten Dateien falscher Groesse
. "$(dirname "$0")/../umgebung.sh"; 
for i in 0 1 2 3; do mkdir -p ffq/T$i; for k in $(seq -w 0 499); do head -c 3000 /dev/zero > ffq/T$i/D$k.AAA; head -c 400 /dev/zero > ffq/T$i/D$k.BBB; done; done
S=$((20*2048)); python3 -I "$QUELL/tools/mkhpfs.py" ff.img --sectors $((S-63)) --offset 63 --add ffq | tail -2 || exit
python3 -I - <<'E'
import struct
S=20*2048
m=bytearray(512); m[446:462]=struct.pack('<BBBBBBBBII',0,1,1,0,7,15,63,7,63,S-63); m[510:]=b'\x55\xaa'
f=open('ff.img','r+b'); f.write(m); f.truncate(S*512)
b=b''.join(struct.pack('<I',i) for i in range(1500000//4)); open('BIG.BIN','wb').write(b)
E
python3 -I "$QUELL/tools/hpfsck.py" ff.img --offset 63 | tail -3
CFG='1i IFS=HPFS.IFS\r' PUT=BIG.BIN bash "$D/ft.sh" ff1 $BAUM/build/atdos-hd.img "$T/ff1.cmd" 200 -drive file=ff.img,format=raw,if=ide,index=1 2>&1 | grep ==
cat r_ff1/o/[123].TXT; python3 -I "$QUELL/tools/hpfsck.py" ff.img --offset 63 | tail -3
python3 -I - <<'E'
import struct
f='ff.img'; d=bytearray(open(f,'rb').read()); B=63*512
g=lambda s:B+s*512
n=20*2048-63
for want,new in ((b'BIG1.BIN',700001),(b'BIG2.BIN',0),(b'BIG3.BIN',1000)):
    for i in range(n):
        if d[g(i):g(i)+4]==struct.pack('<I',0xF7E40AAE) and bytes(d[g(i)+13:g(i)+13+8])==want:
            h=g(i)+56; print(want,'Fnode',i,'flag',hex(d[h]),'benutzt',d[h+5], 'alt',struct.unpack_from('<I',d,g(i)+0xA0)[0])
            struct.pack_into('<I',d,g(i)+0xA0,new); k=0
            while (k:=d.find(want,k+1))>=0:
                e=k-31
                if struct.unpack_from('<I',d,e+4)[0]==i and d[e+30]==8: struct.pack_into('<I',d,e+12,new)
d[g(17)+8]|=1
open(f,'wb').write(d)
E
CFG='1i IFS=HPFS.IFS\r' PUT=BIG.BIN bash "$D/ft.sh" ff2 $BAUM/build/atdos-hd.img "$T/ff2.cmd" 200 -drive file=ff.img,format=raw,if=ide,index=1 2>&1 | grep ==
python3 -I "$QUELL/tools/hpfsck.py" ff.img --offset 63 | tail -5; iconv -f cp437 -t utf8 r_ff2/o/1.TXT r_ff2/o/4.TXT | head -40; ls -l r_ff2/o; cmp -n 700001 BIG.BIN r_ff2/o/B1.BIN; cmp -n 1000 BIG.BIN r_ff2/o/B3.BIN
