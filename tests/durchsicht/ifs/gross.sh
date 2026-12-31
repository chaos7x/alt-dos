# SPDX-License-Identifier: GPL-2.0-or-later
# gross.sh NAME [SEKTOREN ...] : HPFS auf grossen Platten (Vorgabe 60 GB, die
# Grenze 64 GB - 1 Sektor, ein Sektor zu viel): FORMAT, Baum hin und zurueck,
# CHKDSK, hpfsck.py. Das Verzeichnisband liegt in der Mitte, an der Grenze also
# genau ueber 32 GB. MB = Speicher, TREIBER=ahci am AHCI-Controller
. "$(dirname "$0")/../umgebung.sh"; N=${1:-neu}; shift
[ $# = 0 ] && set -- 125820928 134217727 134217728
[ -n "$HD" ] || { HD=hd600_$N.img; qemu-img convert -f vpc -O raw $BAUM/build/atdos-hd600.vhd $HD || exit 1; }
printf 'J\r\nJ\r\nJ\r\n' > JA.TXT
eins() {
  n=$1; g=g_${N}_$n.img; rm -f $g; python3 -I "$T/mkgross.py" $g $n
  A="-drive file=$g,format=raw,if=ide,index=1,cache=unsafe"; C='1i IFS=HPFS.IFS\r'
  if [ "$TREIBER" = ahci ]; then
    A="-device ich9-ahci,id=ah -drive file=$g,format=raw,if=none,id=d1,cache=unsafe -device ide-hd,drive=d1,bus=ah.0"
    C='1i IFS=HPFS.IFS\r\nDEVICE=AHCI.SYS\r'; fi
  CFG="$C" PUT=JA.TXT bash "$D/ft.sh" g${N}_$n $HD "$T/gross.cmd" ${FRIST:-150} -m ${MB:-16} $A
  R=r_g${N}_$n; for f in T0 F D C1 C2 D2; do echo "-- $n $f"; zeig $R/o/$f.TXT; done
  python3 -I "$QUELL/tools/hpfsck.py" $g --offset 63 | tail -4
  python3 -I "$T/hinten.py" $g
  mkdir -p $R/q; mcopy -s -n -i $R/hd.img@@32256 '::/O/Z' $R/o/ 2>/dev/null; mcopy -s -n -i $R/hd.img@@32256 ::/DOS $R/q/ 2>/dev/null
  diff -rq -x PANIC.DAT -x 'SHA256*' $R/q/DOS $R/o/Z && echo "Baum gleich: $(find $R/o/Z -type f | wc -l) Dateien"
}
for x; do eins $x > aus_${N}_$x.txt 2>&1 & done; wait
for x; do cat aus_${N}_$x.txt; done
