# SPDX-License-Identifier: GPL-2.0-or-later
# audiocd.sh NAME ANZEIGE : Audio-CD mit Spuren hinter Rahmen 32768 (7:17 min)
# am ATAPI-Laufwerk des P3B-F: Verzeichnis, Groesse, Inhalt der hinteren Spuren
. "$(dirname "$0")/../umgebung.sh"; N=$1; C=$(mktemp -d "$PWD/cd_$N.XXXX")
python3 - $C <<'P'
import sys,os
d=sys.argv[1]; f=open(d+'/cd.bin','wb'); q=open(d+'/cd.cue','w'); q.write('FILE "cd.bin" BINARY\n'); a=0
for i,n in enumerate([27000,27000,900,750],1):          # 6 min, 6 min, 12 s, 10 s
    q.write('  TRACK %02d AUDIO\n    INDEX 01 %02d:%02d:%02d\n'%(i,a//4500,a//75%60,a%75))
    if n<1000:
        b=os.urandom(n*2352); f.seek(a*2352); f.write(b); open(d+'/s%d'%i,'wb').write(b)
    a+=n
P
sed "/^fdd_01_type/a cdrom_01_image_path = $C/cd.cue\ncdrom_01_parameters = 1, atapi\ncdrom_01_ide_channel = 1:0" "$T/p3ide.cfg" > $C/m.cfg
printf 'DIR D:\\ > C:\\OUT\\DIR.TXT\nDF > C:\\OUT\\DF.TXT\nCOPY D:\\SPUR03.WAV C:\\OUT\\S3.WAV > C:\\OUT\\C3.TXT\nCOPY D:\\SPUR04.WAV C:\\OUT\\S4.WAV > C:\\OUT\\C4.TXT\n' > $C/a.txt
cd "$T"; bash lauf.sh "$N" "$2" $C/m.cfg $C/a.txt 120 | grep '^=='; cd "$W/r_$N/o"
zeig DIR.TXT; zeig DF.TXT; zeig C3.TXT
for i in 3 4; do tail -c +45 S$i.WAV 2>/dev/null | cmp -s - $C/s$i && echo "Spur $i stimmt" || echo "Spur $i FEHLT oder falsch"; done
