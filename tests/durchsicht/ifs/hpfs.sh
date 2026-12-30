# SPDX-License-Identifier: GPL-2.0-or-later
# hpfs.sh NAME : D: FAT16 -> HPFS -> FAT16, E: FORMAT HPFS, danach die Pruefsumme
# der Codepage-Tabelle auf 0 (wie vor dem 30.12.2026) und CHKDSK /F, in QEMU
. "$(dirname "$0")/../umgebung.sh"; N=${1:-neu}; HD=$BAUM/build/atdos-hd.img; cd "$(mktemp -d "$PWD/k_$N.XXXX")" || exit 1; pwd
cp --sparse=always $HD hd.img; I=hd.img@@32256
python3 -I - <<'P'
import struct
def disk(n,typ):
    c=64;s=c*16*63
    with open(n,'wb') as f:
        f.truncate(s*512); m=bytearray(512)
        def chs(l): cy,r=divmod(l,16*63); h,x=divmod(r,63); return bytes([h,(x+1)|(cy>>8)<<6,cy&255])
        m[446:462]=b'\0'+chs(63)+bytes([typ])+chs(s-1)+struct.pack('<II',63,s-63); m[510:]=b'\x55\xaa'; f.write(m)
disk('d.img',6);disk('e.img',7)
P
mkfs.fat -F16 -h 63 -n TESTFAT --offset 63 d.img $(( (64*16*63-63)/2 )) >/dev/null
J=d.img@@32256; mkdir q; for i in $(seq 1 12); do seq -f "Zeile %06g" $((i * 200)) > q/t$i.txt; done; seq 1 9000 > q/big.txt; : > q/empty.txt; head -c 70001 /dev/zero > q/zero.dat; head -c 9378 /dev/urandom > q/bin.dat; cp q/big.txt "q/Ein langer Dateiname mit Leerzeichen.txt"; head -c 3000000 /dev/urandom > q/gross.bin
mcopy -i $J q/* ::/; mmd -i $J ::/UNTER; for i in $(seq 1 60); do echo "Datei $i" > "x.tmp"; mcopy -i $J x.tmp "::/UNTER/Lange Datei $i.txt"; done
mmd -i $I ::/O; mtype -i $I ::/CONFIG.SYS > cfg; { printf "IFS=HPFS.IFS\r\n"; cat cfg; } > cfg2; mcopy -o -i $I cfg2 ::/CONFIG.SYS
printf '%s\r\n' '@ECHO OFF' 'CONVERT D: /FS:HPFS > C:\O\CONV.TXT < C:\JA.TXT' 'CHKDSK D: > C:\O\CHKD.TXT' 'DIR D:\UNTER > C:\O\DIRD.TXT' 'FORMAT E: /FS:HPFS /BACKUP /Q > C:\O\FORM.TXT < C:\JA.TXT' 'COPY D:\*.txt E:\ > C:\O\COPY.TXT' 'CHKDSK E: > C:\O\CHKE.TXT' 'ECHO x > C:\O\DONE' > a.cmd
printf 'J\r\nJ\r\nJ\r\nJ\r\n' > ja; mcopy -o -i $I ja ::/JA.TXT; mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD
run(){ qemu-system-i386 -m 16 -display none -monitor unix:mon,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe -drive file=d.img,format=raw,if=ide,cache=unsafe -drive file=e.img,format=raw,if=ide,cache=unsafe -boot c >/dev/null 2>&1 & P=$!
for i in $(seq 100); do sleep 1; mtype -i $I ::/O/DONE >/dev/null 2>&1 && break; done; sleep 3; echo "screendump s$1.ppm"|socat - unix:mon >/dev/null; sleep .5; kill $P; wait $P 2>/dev/null; python3 -c "from PIL import Image;Image.open('s$1.ppm').save('s$1.png')"; echo "Lauf $1: $i s"; mkdir o$1; mcopy -n -i $I '::/O/*' o$1/; }
run 1; for f in o1/*; do echo "--- $f"; tr -d '\r' < $f | iconv -f cp437 -t utf8 | tail -8; done
cat > sum.py <<'P'
import sys,struct
f=open(sys.argv[1],'r+b'); B=63*512
def r(s): f.seek(B+s*512); return bytearray(f.read(512))
def w(s,b): f.seek(B+s*512); f.write(b)
sp=r(17); cp=struct.unpack_from('<I',sp,32)[0]; c=r(cp); cd=struct.unpack_from('<I',c,24)[0]; d=r(cd)
if len(sys.argv)>2: c[20:24]=d[8:12]=bytes(4); w(cp,c); w(cd,d)
print(sys.argv[1],'Verz',c[20:24].hex(),'Daten',d[8:12].hex())
P
for x in d e; do python3 -I "$QUELL/tools/hpfsck.py" $x.img --offset 63 2>&1 | tail -3; python3 -I sum.py $x.img; python3 -I sum.py $x.img 0; done
printf '%s\r\n' '@ECHO OFF' 'CHKDSK E: > C:\O\A1.TXT' 'CHKDSK E: /F > C:\O\A2.TXT' 'CHKDSK E: > C:\O\A3.TXT' 'CHKDSK D: /F > C:\O\A4.TXT' 'DIR E:\ > C:\O\A5.TXT' 'ECHO x > C:\O\DONE' > a.cmd
mdel -i $I ::/O/DONE; mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD; run 2; for f in o2/A?.TXT; do echo "--- $f"; tr -d '\r' < $f | iconv -f cp437 -t utf8 | tail -14; done
for x in d e; do python3 -I "$QUELL/tools/hpfsck.py" $x.img --offset 63 2>&1 | tail -3; python3 -I sum.py $x.img; done
mdel -i $I ::/O/DONE; printf '%s\r\n' '@ECHO OFF' 'CONVERT D: /FS:FAT16 > C:\O\TOFAT.TXT < C:\JA.TXT' 'ECHO x > C:\O\DONE' > a.cmd;  mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD; run 3; tr -d '\r' < o3/TOFAT.TXT | iconv -f cp437 -t utf8 | tail -5
dd if=d.img of=p.img skip=63 2>/dev/null; fsck.fat -n p.img|tail -3; mkdir r; mcopy -n -i p.img '::/*.*' r/; for f in q/*; do cmp "$f" "r/${f#q/}" || echo UNGLEICH $f; done; echo "verglichen: $(ls q|wc -l)"
