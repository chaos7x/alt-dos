# SPDX-License-Identifier: GPL-2.0-or-later
# packen.sh NAME : Packprogramme bei Lesefehlern, voller Platte und mit
# Archiven anderer Programme (braucht xz, 7z, zip, unzip, tar, genau wie lha)
. "$(dirname "$0")/../umgebung.sh"
N=$1; Z=$(mktemp -d "$PWD/p_$N.XXXX")
platte() {      # Datei KB FAT-Art Kennung : eine Partition ab Sektor 63
    truncate -s $2K $1
    python3 - $1 $4 <<'P'
import os,struct,sys
n=os.path.getsize(sys.argv[1])//512-63
f=open(sys.argv[1],'r+b'); f.seek(446); f.write(struct.pack('<8BII',0,1,1,0,int(sys.argv[2]),15,63,255,63,n)); f.seek(510); f.write(b'\x55\xaa')
P
    mkfs.fat -F $3 -s 4 -h 63 --offset 63 $1 $((($2 * 2 - 63) / 2)) > /dev/null
}
platte $Z/d.img 65536 16 6; platte $Z/e.img 2048 12 1; platte $Z/f.img 65536 16 6
cd $Z
python3 - <<'P'
import random,struct,os
random.seed(1)
open('GROSS.BIN','wb').write(random.randbytes(3000000))
open('FEHL.BIN','wb').write(random.randbytes(200000))
w=[bytes(random.choice(b'abcdefghijklmnopqrstuvwxyz') for _ in range(random.randint(2,9))) for _ in range(3000)]
t=b' '.join(random.choice(w) for _ in range(1000000)); open('TEXT.BIN','wb').write(t[:5000000])
# EXPAND: SZDD nur mit Literalen
g=open('GROSS.BIN','rb').read()
def sz(d): return b'SZDD\x88\xf0\x27\x33A\0'+struct.pack('<I',len(d))+b''.join(b'\xff'+d[i:i+8] for i in range(0,len(d),8))
open('GROSS.BI_','wb').write(sz(g)); open('HALB.BI_','wb').write(sz(g[:40000])[:30000])
os.makedirs('VIELE'); os.makedirs('q/UNTER')
for i in range(150): open('VIELE/D%03d.TXT'%i,'w').write('Datei %d\n'%i)
for n,s in (('A.TXT','eins '*3000),('B.TXT','zwei '),('UNTER/C.TXT','drei ')): open('q/'+n,'w').write(s)
os.makedirs('px/Ein recht langer Verzeichnisname fuer den Test')
for i in range(3): open('px/Ein recht langer Verzeichnisname fuer den Test/und ein ebenfalls sehr langer Dateiname, damit hundert Zeichen nicht reichen %d.txt'%i,'w').write('Inhalt %d\n'%i)
P
tar --format=pax -C px -cf PAX.TAR .
tar --format=pax --mtime=2026-01-02T03:04:05.5 -C px -cf PAX.TAR "Ein recht langer Verzeichnisname fuer den Test"
head -c 200000 GROSS.BIN > h.bin; tar -cf h.tar h.bin; head -c 100000 h.tar > HALB.TAR
xz -k -c --lzma2=preset=6,lc=4,lp=0 TEXT.BIN > LC4.XZ
{ xz -c q/A.TXT; head -c 8 /dev/zero; } > PAD.XZ
7z a -m0=lzma2:d=256k:c=1m -mmt=4 MT.7Z TEXT.BIN > /dev/null
head -c 700000 TEXT.BIN > ALT.BIN; zip -q VOLL.ZIP ALT.BIN; ln ALT.BIN V.BIN; lha a V.LZH V.BIN > /dev/null 2>&1
mcopy -i d.img@@32256 GROSS.BI_ HALB.BI_ PAX.TAR HALB.TAR LC4.XZ PAD.XZ MT.7Z TEXT.BIN ::/
mcopy -s -i d.img@@32256 VIELE ::/
mcopy -i e.img@@32256 VOLL.ZIP ::/; [ -s V.LZH ] && mcopy -i e.img@@32256 V.LZH ::/
echo gut > GUT.TXT; mcopy -i f.img@@32256 FEHL.BIN GUT.TXT ::/
S=$(python3 -c "
d=open('f.img','rb').read(); print(d.index(open('FEHL.BIN','rb').read(512))//512)")
printf '[inject-error]\nevent = "read_aio"\nsector = "%d"\nerrno = "5"\nonce = "off"\n' $((S + 300)) > bd.cfg
cp --sparse=always $BAUM/build/atdos-hd.img c.img
cp GROSS.BIN q/; mcopy -s -i c.img@@32256 q ::/Q
cd - > /dev/null
bash "$D/ft.sh" k$N $Z/c.img "$T/packen.cmd" ${FRIST:-400} \
    -drive file=$Z/d.img,format=raw,if=ide,index=1,cache=unsafe \
    -drive file=$Z/e.img,format=raw,if=ide,index=2,cache=unsafe \
    -drive file=blkdebug:$Z/bd.cfg:$Z/f.img,format=raw,if=ide,index=3,cache=unsafe,rerror=report
O=r_k$N/o; zeig $O/ERG.TXT
echo "== Gegenprobe unter Linux"
for z in A VOLL P P2; do unzip -tq $O/$z.ZIP; unzip -Z1 $O/$z.ZIP | tr '\n' ' '; echo; done
tar -tf $O/P.TAR
mcopy -i $Z/e.img@@32256 ::/VOLL.ZIP $Z/voll2.zip && unzip -p $Z/voll2.zip ALT.BIN | cmp - $Z/ALT.BIN && echo VOLL.ZIP gut
