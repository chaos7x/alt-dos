# SPDX-License-Identifier: GPL-2.0-or-later
# alle.sh NAME : FAT in QEMU (Schreibfehler, lange Namen, volle und kaputte
# Platten, 4-GB-Grenze) mit dem Stand in $BAUM. F32=0 ohne FAT32 (5.x)
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
[ -f ea32.img ] || python3 "$T/mk.py" || exit 1
dd if=/dev/zero of=fd_$v.img bs=1024 count=1440 2>/dev/null; mkfs.fat fd_$v.img >/dev/null
PUT="F.BIN Z.TXT" bash "$D/ft.sh" t1$v $BAUM/build/atdos-hd.img "$T/t1.cmd" 90 -drive if=floppy,index=0,format=raw,file.driver=blkdebug,file.config=$T/bd.cfg,file.image.filename=$PWD/fd_$v.img
iconv -f cp437 -t utf8 r_t1$v/o/C.TXT; mdir -i fd_$v.img ::/ | grep -E "BIN|TXT"
cp leer16.img l_$v.img; cp ea.img e_$v.img
PUT="K.TXT LEER" bash "$D/ft.sh" t2$v $BAUM/build/atdos-hd.img "$T/t2.cmd" 90 -drive file=l_$v.img,format=raw,if=ide,index=1 -drive file=e_$v.img,format=raw,if=ide,index=2
for f in MV E5 MD D E2; do echo "-- $f"; iconv -f cp437 -t utf8 r_t2$v/o/$f.TXT 2>/dev/null | grep -v "^.\?$"; done
for x in l e; do dd if=${x}_$v.img of=p.img skip=63 2>/dev/null; fsck.fat -n p.img | grep -v irty; done
for K in b c d; do cp krank.img k_$v$K.img
if [ $K = d ]; then dr="-drive if=ide,index=1,format=raw,file.driver=blkdebug,file.config=$T/bdr.cfg,file.image.filename=$PWD/k_$v$K.img"; else dr="-drive if=ide,index=1,format=raw,file=k_$v$K.img"; fi
PUT="K.TXT LEER" bash "$D/ft.sh" t3$K$v $BAUM/build/atdos-hd.img "$T/t3$K.cmd" 60 $dr
iconv -f cp437 -t utf8 r_t3$K$v/o/D.TXT | grep -c DIR; cmp -l krank.img k_$v$K.img | awk '{print "geaendert Sektor " int($1/512)}' | sort | uniq -c; done
if [ "$F32" != 0 ]; then
{ cat "$T/t5.cmd"; for i in $(seq -w 0 89); do printf 'TYPE C:\\K.TXT > "F:\\V\\Urlaubsbild Nummer A%s.txt"\n' $i; done; } > t5.cmd
cp --sparse=always gross.img g_$v.img; cp viele.img vv_$v.img; cp ea32.img ee_$v.img
CFG='s/^LONGNAMES=AUTO/LONGNAMES=EA/' PUT="K.TXT Z.TXT" bash "$D/ft.sh" t5$v $BAUM/build/atdos-hd.img t5.cmd 280 -drive if=ide,index=1,format=raw,file=g_$v.img -drive if=ide,index=2,format=raw,file=ee_$v.img -drive if=ide,index=3,format=raw,file=vv_$v.img
for f in D F CD; do iconv -f cp437 -t utf8 r_t5$v/o/$f.TXT 2>/dev/null| grep -E "Datei|DAT|txt|TXT|:.L"; done
mtype -i g_$v.img@@32256 ::/BIG.DAT 2>/dev/null | head -c 16; echo; for x in vv ee; do dd if=${x}_$v.img of=p.img skip=63 2>/dev/null; fsck.fat -n p.img | grep -v irty | head -8; done
fi
