# SPDX-License-Identifier: GPL-2.0-or-later
# format.sh NAME TREIBER [MB] : FORMAT ohne /Q und CHKDSK /R auf FAT16, FAT32 und
# HPFS mit Sektoren, die sich nie lesen lassen: genau die Cluster bzw. Sektoren mit
# solchen Stellen muessen gesperrt sein (zaehlt hier auch nach), dazu Zeit und
# Zahl der Leseauftraege. TREIBER: IDE, AHCI, MPTSCSI. HD= anderes Abbild,
# GUT=1 ohne Fehler (dann auch ext2).
. "$(dirname "$0")/../umgebung.sh"; N=$1; DR=$2; MB=${3:-32}
cd "$(mktemp -d "$PWD/f_$N.XXXX")" || exit 1; pwd
cp --sparse=always ${HD:-$BAUM/build/atdos-hd.img} hd.img; I=hd.img@@32256
python3 -I - $GUT <<'P'
import struct,sys
A=[(6,200),(12,300),(7,100)]+([(0x83,100)] if sys.argv[1:] else [])
m=bytearray(512); p=63; C=16*63; bad=[]; f=open('d.img','wb'); q=open('teile.txt','w')
for i,(t,mb) in enumerate(A):
    e=(p+mb*2048)//C*C; n=e-p; m[446+16*i:462+16*i]=b'\0\xfe\xff\xff'+bytes([t])+b'\xfe\xff\xff'+struct.pack('<II',p,n)
    b=[] if sys.argv[1:] else [p+k for k in (20001,20002,20063,40000,40100,77777,n-3000)]
    q.write('%d %d %s\n'%(p,n,','.join(map(str,b)))); bad+=b; f.seek(0); p=e
m[510:]=b'\x55\xaa'; f.write(m); f.truncate(p*512)
open('dbg.txt','w').write(''.join('[inject-error]\nevent = "none"\niotype = "read"\nerrno = "5"\nsector = "%d"\n\n'%s for s in bad))
P
mmd -i $I ::/O; mtype -i $I ::/CONFIG.SYS | grep -v -i "^\(REM \)\?[A-Z]*=$DR" | sed 's/^REM IFS=HPFS/IFS=HPFS/;s/^REM IFS=EXT.IFS/IFS=EXT.IFS/' > cfg
printf "BASEDEV=$DR.SYS\r\nSET PROCFS=C:\\\\PROC\r\n" >> cfg; mcopy -o -i $I cfg ::/CONFIG.SYS
u() { echo "TYPE C:\\PROC\\UPTIME > C:\\O\\U$1"; }
{ echo '@ECHO OFF'; printf 'J\nTEST\n' > ja.txt; u 0; echo 'FORMAT D:  /V:TEST /BACKUP < C:\JA.TXT > C:\O\F1.TXT'; u 1; echo 'FORMAT E: /FS:FAT32  /V:TEST /BACKUP < C:\JA.TXT > C:\O\F2.TXT'; u 2
  echo 'FORMAT F: /FS:HPFS  /V:TEST /BACKUP < C:\JA.TXT > C:\O\F3.TXT'; u 3; [ -n "$GUT" ] && echo 'FORMAT G: /FS:EXT2  /V:TEST /BACKUP < C:\JA.TXT > C:\O\F4.TXT'; u 4
  echo 'CHKDSK D: /R > C:\O\K1.TXT'; echo 'CHKDSK E: /R > C:\O\K2.TXT'; u 5; echo 'DMESG > C:\O\DM.TXT'; echo 'ECHO x > C:\O\DONE'; } | sed 's/$/\r/' > a.cmd
mcopy -o -i $I a.cmd ::/AUTOEXEC.CMD; sed -i 's/$/\r/' ja.txt; mcopy -i $I ja.txt ::/JA.TXT
case $DR in IDE) V="-device ide-hd,drive=d,bus=ide.1,unit=0" ;; AHCI) V="-device ich9-ahci,id=a -device ide-hd,drive=d,bus=a.0" ;; *) V="-device mptsas1068 -device scsi-hd,drive=d,scsi-id=0" ;; esac
qemu-system-i386 -m $MB -display none -monitor unix:mon,server,nowait -drive file=hd.img,format=raw,if=ide,cache=unsafe \
  -drive id=d,if=none,format=raw,cache=unsafe,file.driver=blkdebug,file.config=dbg.txt,file.image.driver=file,file.image.filename=d.img $V -boot c > q.log 2>&1 & P=$!
for i in $(seq ${FRIST:-500}); do mtype -i $I ::/O/DONE >/dev/null 2>&1 && break; kill -0 $P 2>/dev/null || break; sleep .5; done; sleep 2
echo "info blockstats" | socat - unix:mon | tr -d '\r' | grep "^d" | grep -o "rd_bytes=[0-9]*\|rd_operations=[0-9]*" | tr '\n' ' '; echo
echo "screendump s.ppm" | socat - unix:mon >/dev/null; sleep .5; kill $P; wait $P 2>/dev/null; grep -v "signal 15" q.log; mkdir o; mcopy -n -i $I '::/O/*' o/
python3 -I - <<'P'
import struct
U=[float(open('o/U%d'%i,encoding='cp437').read().split()[0]) for i in range(6)]
print('FAT16 %.2f s, FAT32 %.2f s, HPFS %.2f s, ext2 %.2f s, CHKDSK /R %.2f s'%tuple(U[i+1]-U[i] for i in range(5)))
d=open('d.img','rb')
def rd(s,n=1): d.seek(s*512); return d.read(n*512)
for z in open('teile.txt'):
    p,n,*b=z.split(); p=int(p); n=int(n); b=[int(x)-p for x in b[0].split(',')] if b else []
    s=rd(p); w=lambda o:struct.unpack_from('<H',s,o)[0]
    if s[0x36:0x3b]==b'FAT16' or s[0x52:0x57]==b'FAT32':
        k=s[0x52:0x57]==b'FAT32'; spf=struct.unpack_from('<I',s,36)[0] if k else w(22)
        da=w(14)+s[16]*spf+(w(17)*32+511)//512; F=rd(p+w(14),spf); c=(n-da)//s[13]
        g={i for i in range(2,c+2) if (struct.unpack_from('<I',F,4*i)[0]&0xFFFFFFF==0xFFFFFF7 if k else struct.unpack_from('<H',F,2*i)[0]==0xFFF7)}
        x={(l-da)//s[13]+2 for l in b}; t='FAT32' if k else 'FAT16'
    elif s[0x36:0x3a]==b'HPFS':
        q=rd(p+16); l=struct.unpack_from('<I',q,32)[0]; B=rd(p+l,4); g={v for v in struct.unpack_from('<511I',B,4) if v}; x=set(b); t='HPFS'
    else: print('Teil ab %d: kein FAT/HPFS'%p); continue
    print(t,'gesperrt %d:'%len(g),'genau richtig' if g==x else 'FALSCH, %s statt %s'%(sorted(g),sorted(x)))
P
for k in F1 F2 F3 F4 K1 K2; do [ -f o/$k.TXT ] && zeig o/$k.TXT | grep -v Prozent | tail -3; done
