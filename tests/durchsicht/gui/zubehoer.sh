# SPDX-License-Identifier: GPL-2.0-or-later
# zubehoer.sh NAME : Zubehoer der Oberflaeche aus $BAUM mit Tasten bedienen
# (QEMU, rund 70 s, vier Laeufe nebeneinander): Rechner, Notizen mit zu grosser
# Datei, Kartei, Paintbrush, Klangrecorder und Textfenster mit Leerzeichen im
# Pfad, Laendereinstellungen hin und zurueck. Bilder und o/ -> r_NAME[a-d]/
. "$(dirname "$0")/../umgebung.sh"; v=$1; export MTOOLS_SKIP_CHECK=1
B=$(mktemp -d "$PWD/b_$v.XXXX"); I=$B/hd.img; cp --sparse=always $BAUM/build/atdos-hd.img $I; P=$I@@32256
mkdir -p "$B/T/MIT LEER"
python3 - "$B/T" <<'P'
import sys,struct
T=sys.argv[1]; L=T+'/MIT LEER/'
open(T+'/GROSS.TXT','wb').write(b''.join(b'Zeile %05d\r\n'%i for i in range(6000)))
open(T+'/NULL.TXT','wb').write(b'vorn\r\nmit\0Null\r\nhinten\r\n')
open(L+'KURZ TEXT.TXT','wb').write(b'alt\r\n')
def crd(*k):
    p=5+52*len(k); a=b'MGC'+struct.pack('<H',len(k)); d=b''
    for n,t in k:
        a+=struct.pack('<6xIB',p+len(d),0)+n.ljust(41,b'\0'); d+=struct.pack('<HH',0,len(t))+t
    return a+d
open(L+'NAMEN LISTE.CRD','wb').write(crd((b'Anton',b'erste'),(b'Berta',b'zweite')))
row=b'\x0f'*32; bm=row*64
open(L+'MEIN BILD.BMP','wb').write(b'BM'+struct.pack('<IHHI',118+len(bm),0,0,118)+struct.pack('<IiiHHIIiiII',40,64,64,1,4,0,len(bm),0,0,0,0)+
  b''.join(bytes((i*17,)*3)+b'\0' for i in range(16))+bm)
s=bytes((128+(i%50)) for i in range(16000))
open(L+'MEIN TON.WAV','wb').write(b'RIFF'+struct.pack('<I',36+len(s))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,1,1,8000,8000,1,8)+b'data'+struct.pack('<I',len(s))+s)
# X.COM schreibt seine Parameter nach C:\O\PIF.TXT
c=bytes.fromhex('b43c31c9ba2001cd2189c3b4408a0e800030edba8100cd21b8004ccd21').ljust(32,b'\x90')+b'C:\\O\\PIF.TXT\0'
open(L+'X.COM','wb').write(c)
p=bytearray(0x171); p[2:32]=b'Mein Spiel'.ljust(30); p[0x20:0x24]=struct.pack('<HH',640,128)
p[0x24:0x63]=b'C:\\T\\MIT LEER\\X.COM'.ljust(63,b'\0'); p[0x63]=2; p[0x65:0xa5]=b'C:\\T'.ljust(64,b'\0'); p[0xa5:0xe5]=b'aus der PIF'.ljust(64,b'\0')
open(L+'MEIN SPIEL.PIF','wb').write(p)
P
mcopy -s -i $P "$B/T" ::
printf '@ECHO OFF\r\nDIR C:\\T > C:\\O\\DIR.TXT\r\nCOPY C:\\T\\*.TXT C:\\O\r\nCOPY "C:\\T\\MIT LEER\\*.*" C:\\O\r\nCOPY C:\\CONFIG.SYS C:\\O\r\n' > $B/ZEIG.CMD
NUR=${NUR:-abcd}                # NUR=ad: nur diese Laeufe
lauf() {        # NAME, danach je Schritt eine Zeile
  case $NUR in *$1*) ;; *) return ;; esac
  { printf 'p %s ZEIG.CMD\nw %s\n' $B/ZEIG.CMD ${WARTE:-14}; cat; printf 't zeig\nw 5\n'; } > $B/st$1
  python3 "$D/k.py" $v$1 $I $B/st$1
}
lauf a <<'S' &
t gui calc
w 7
r 3-4*+5=
w 1
s 1vier
k esc
r (-5)*2=
w 1
s 2minus10
k esc
r 5
k f9
k ctrl-c
k esc
r 3*
k ctrl-v
r =
w 1
s 3minus15
k esc
r 0
k comma
r 1
k grave_accent
k spc
r 20
k f9
r =
w 2
s 4hoch
k alt-f4
w 2
t cd \t
t gui sol
w 7
k alt-s
k o
w 1
k alt-v
k ret
w 2
s 5vegas52
k spc
w 1
k f2
w 2
s 6vegas104
k f2
w 2
s 7vegas104
k alt-f4
w 2
S
lauf b <<'S' &
t gui notepad c:\t\gross.txt
w 8
s 1gross
k ret
w 2
k alt-d
k s
w 2
s 2gesperrt
k ret
w 1
k alt-f4
w 2
t gui notepad c:\t\null.txt
w 7
s 3null
k ret
w 1
k alt-d
k s
w 2
k ret
w 1
k alt-f4
w 2
t gui notepad "c:\t\mit leer\kurz text.txt"
w 7
s 4kurz
r neu
k alt-d
k s
w 2
k alt-f4
w 2
S
lauf c <<'S' &
t cd "c:\t\mit leer"
t gui cardfile "namen liste.crd"
w 8
s 1kartei
r zusatz
k alt-s
w 1
r zusatz
k ret
w 2
s 2gefunden
k alt-s
w 1
s 3nochmal
k esc
w 1
k ctrl-s
w 2
k f3
w 2
t gui pbrush "mein bild.bmp"
w 8
s 4bild
k alt-f4
w 2
t gui soundrec "mein ton.wav"
w 7
s 5ton
k alt-f4
w 2
S
lauf d <<'S' &
t gui conhost "c:\t\mit leer\mein spiel.pif"
w 12
s 1pif
k ret
w 3
s 2ende
k alt-f4
w 2
t gui control
w 7
k right
k right
k right
k right
k right
k ret
w 2
k u
s 3usa
k ret
w 2
s 4meldung
k ret
w 1
k ret
w 2
k d
k d
s 5deutsch
k ret
w 2
s 6meldung
k ret
w 1
k alt-f4
w 2
S
wait
rm -r "$B"
for t in $(echo $NUR | sed 's/./& /g'); do echo "== $t"; ls -l r_$v$t/o | awk '{print $5,$9,$10,$11}' | grep -iv "^ *$"; done
[ -e r_${v}d ] || exit 0
cat r_${v}d/o/PIF.TXT; echo; grep -a ^COUNTRY r_${v}d/o/CONFIG.SYS    # nach USA und zurueck: 049
