# SPDX-License-Identifier: GPL-2.0-or-later
# lader.sh NAME : DLL mit zehn importierten DLLs, Tabulatoren in der CONFIG.SYS,
# TITLE im Vollbild (vb.c), leere Zeile in der Markierung mit der Maus.
# Bilder r_lader_NAME/voll.png (oben darf keine Titelleiste stehen), maus.png
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; A=$BAUM/build/atdos-hd.img; P=$A@@32256
S=$(mktemp -d "$W/lader.XXXX"); cd "$S" || exit 1
O="-q -bt=os2 -ms -zl -s -zu -i=$WATCOM/h/os21x"; I=
for i in 1 2 3 4 5 6 7 8 9 10; do
  echo "int __far __pascal __export F$i(void) { return $i; }" > m$i.c; wcc $O m$i.c
  wlink option quiet format os2 dll name M$i.DLL option nodefaultlibs, modname=M$i file m$i.o export F$i >/dev/null 2>&1
  I="$I import F$i M$i.F$i"
done
{ for i in 1 2 3 4 5 6 7 8 9 10; do echo "int __far __pascal F$i(void);"; done
  echo 'int __far __pascal __export ALLE(void) { return F1()+F2()+F3()+F4()+F5()+F6()+F7()+F8()+F9()+F10(); }'; } > viele.c
wcc $O viele.c; wlink option quiet format os2 dll name VIELE.DLL option nodefaultlibs, modname=VIELE file viele.o export ALLE $I >/dev/null 2>&1
printf '#include <stdio.h>\nint __far __pascal ALLE(void);\nint main(void) { printf("Summe %%d, erwartet 55\\n", ALLE()); return 0; }\n' > dllz.c
wcc -q -bt=os2 -ms -i=$WATCOM/h/os21x -i=$WATCOM/h dllz.c; wlink option quiet system os2 name dllz.exe file dllz.o import ALLE VIELE.ALLE
bash "$D/sdkprog.sh" "$T/vb.c" || exit 1
# Tabulator vor und hinter dem Treibernamen (TAB=0: Leerzeichen)
TA=$([ "${TAB:-1}" = 1 ] && echo "\t" || echo " ")
mtype -i $P ::/CONFIG.SYS | tr -d '\r' | sed "s/^BASEDEV=\([A-Z0-9]*\.SYS\) */BASEDEV=$TA\1$TA/;s/^DEVICE=\([A-Z0-9]*\.SYS\) */DEVICE=\1$TA/;s/\$/\r/" > c.sys
{ echo "p c.sys CONFIG.SYS"; for i in *.DLL dllz.exe vb.exe; do echo "p $i $i"; done; cat "$T/lader.txt"; } > s.txt
python3 -I "$D/k.py" lader_$v $A s.txt; echo "== $v"; zeig r_lader_$v/o/dll.txt; cat -A r_lader_$v/o/clip.txt
ln -sfn "$(realpath r_lader_$v)" "$W/r_lader_$v"
