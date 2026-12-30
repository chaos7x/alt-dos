# SPDX-License-Identifier: GPL-2.0-or-later
# hpfs.sh NAME : BACKUP von HPFS (Ordner mit gleichem Anfang) und auf ein
# Diskettenlaufwerk, in dem beim Aufruf noch keine Diskette liegt
. "$(dirname "$0")/../umgebung.sh"
N=$1; Z=$(mktemp -d "$PWD/p_$N.XXXX")
cp --sparse=always $BAUM/build/atdos-hpfs.img $Z/h.img
CFG='s/^REM IFS=HPFS/IFS=HPFS/' bash "$D/ft.sh" h$N $BAUM/build/atdos-hd.img "$T/hpfs.cmd" ${FRIST:-60} \
    -drive file=$Z/h.img,format=raw,if=ide,index=1,cache=unsafe
zeig r_h$N/o/ERG.TXT
mformat -C -f 1440 -i $Z/fd.img ::
sed "s|DISK|$Z/fd.img raw|" "$T/leer.txt" > $Z/leer.txt
python3 "$D/k.py" l$N $BAUM/build/atdos-hd.img $Z/leer.txt
mdir -b -i $Z/fd.img ::
