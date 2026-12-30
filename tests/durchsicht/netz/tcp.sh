# SPDX-License-Identifier: GPL-2.0-or-later
# tcp.sh NAME : zwei Sonderfaelle von TCP. Die Gegenseite liest STILL Sekunden
# lang nichts (Drucker ohne Papier), die Datei muss danach ganz ankommen; und
# nach dem Schliessen der Senderichtung muss der Empfang zuegig weiterlaufen.
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$BAUM/build/atdos-hd.img; ST=${STILL:-270}
S=$(mktemp -d "$W/t_$N.XXXX"); P=${PORT:-$((20000 + $$ % 20000))}
KN=RTL8139 KQ=rtl8139; [ "$KARTE" = ne2000 ] && { KN=NE2000; KQ=ne2k_isa,iobase=0x300,irq=10; }
mtype -i $A@@32256 ::/CONFIG.SYS | tr -d '\r' | sed "s/^REM DEVICE=$KN.SYS.*/DEVICE=$KN.SYS/;s!^REM DEVICE=TCPIP.SYS.*!DEVICE=TCPIP.SYS!;s/^DEVICE=SB16.SYS/REM X/;s/\$/\r/" > $S/config.sys
head -c 1500000 /dev/urandom > $S/gross; head -c 3000 /dev/urandom > $S/klein
cat > $S/srv.py <<'P'
import socket,sys,time
S,P,ST=sys.argv[1],int(sys.argv[2]),int(sys.argv[3])
def L(p):
    l=socket.socket(); l.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); l.setsockopt(socket.SOL_SOCKET,socket.SO_RCVBUF,8192); l.bind(('127.0.0.1',p)); l.listen(1); l.settimeout(400); return l
a,b=L(P),L(P+1)
c,_=b.accept(); c.settimeout(60); n=0
while (d:=c.recv(4096)): n+=len(d)
G=open(S+'/gross','rb').read()
try: c.sendall(G); c.shutdown(1)
except Exception as e: print('Abbruch',e)
print('halb zu: %d Byte empfangen'%n,flush=True); c.close()
c,_=a.accept(); time.sleep(ST); t=time.time(); c.settimeout(100); h=b''
try:
    while (d:=c.recv(65536)): h+=d; t1=time.time()
except Exception as e: print('Abbruch',e)
print('%d s nichts gelesen, danach %d von %d Byte, %s, in %.1f s'%(ST,len(h),len(G),'gleich' if h==G else 'FALSCH',t1-t),flush=True)
P
cat > $S/s.txt <<C
p $S/config.sys CONFIG.SYS
p $S/gross GROSS
p $S/klein KLEIN
w 25
t nc 10.0.2.2 $((P+1)) < klein > c:\\o\\emp
w ${EMP:-60}
t nc 10.0.2.2 $P < gross > c:\\o\\leer
w $((ST+40))
C
python3 -I $S/srv.py $S $P $ST > $S/srv.txt & G=$!
python3 -I "$D/k.py" tcp_$N $A $S/s.txt -netdev user,id=n -device $KQ,netdev=n -object filter-dump,id=f,netdev=n,maxlen=80,file=$S/dump
wait $G; echo "== $N"; cat $S/srv.txt; cmp $S/gross r_tcp_$N/o/emp && echo Empfang gleich
python3 - $S/dump $((P+1)) <<'P'
import struct,sys
d=open(sys.argv[1],'rb').read(); o=24; z=[]
while o+16<=len(d):
    s,u,n,m=struct.unpack('<IIII',d[o:o+16]); f=d[o+16:o+16+n]; o+=16+n
    if f[12:14]==b'\x08\0' and f[23]==6 and struct.unpack('>H',f[34:36])[0]==int(sys.argv[2]) and m>200: z.append(s+u/1e6)
print('halb zu: Empfang dauerte %.1f s'%(z[-1]-z[0]))
P
