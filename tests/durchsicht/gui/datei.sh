# SPDX-License-Identifier: GPL-2.0-or-later
# datei.sh NAME : Datei-Manager aus $BAUM mit Tasten bedienen (QEMU, rund 90 s):
# Verschieben mit "Nein", Ordner in sich selbst, Datei auf sich selbst, 300
# Dateien auf einmal, Leerzeichen im Pfad. Bilder und ERG.TXT -> r_NAME/
. "$(dirname "$0")/../umgebung.sh"; v=$1; export MTOOLS_SKIP_CHECK=1
B=$(mktemp -d "$PWD/b_$v.XXXX"); I=$B/hd.img; cp --sparse=always $BAUM/build/atdos-hd.img $I; P=$I@@32256
mkdir -p $B/T/{A,B,C,D/SUB,Z,N,BAUM,ZIEL} "$B/T/MIT LEER"
echo neu > $B/T/A/EINS.TXT; echo zwei > $B/T/A/ZWEI.TXT; echo alt > $B/T/B/EINS.TXT
echo inhalt > $B/T/C/SELBST.TXT; echo b > $B/T/BAUM/B.TXT; echo d > $B/T/D/D.TXT; echo s > $B/T/D/SUB/S.TXT
for i in $(seq 1 300); do echo $i > $B/T/N/DATEI$i.TXT; done
printf 'ECHO gestartet %%1 > C:\\O\\START.TXT\r\n' > "$B/T/MIT LEER/PROG.CMD"
mcopy -s -i $P "$B/T" ::
cat > $B/ZEIG.CMD <<'Z'
@ECHO OFF
FOR %%D IN (A B BAUM C D ZIEL) DO DIR /S /B C:\T\%%D >> C:\O\ERG.TXT
TYPE C:\T\B\EINS.TXT >> C:\O\ERG.TXT
TYPE C:\T\C\SELBST.TXT >> C:\O\ERG.TXT
DIR C:\T\Z > C:\O\Z.TXT
Z
sed -i 's/$/\r/' $B/ZEIG.CMD
# ein Lauf je Teil, beide nebeneinander
lauf() {        # NAME, danach je Schritt eine Zeile
  { printf 'p %s ZEIG.CMD\nw %s\n' $B/ZEIG.CMD ${WARTE:-14}; cat; printf 't zeig\nw 4\n'; } > $B/st$1
  python3 "$D/k.py" $v$1 $I $B/st$1
}
lauf a <<'S' &
t gui winfile c:\t\a
w 8
k tab
w 1
k ctrl-shift-7
w 1
k f7
w 2
r c:\t\b
k ret
w 2
s 1frage
k n
w 3
s 2danach
k alt-f4
w 3
t gui winfile c:\t\baum
w 7
k f7
w 2
r c:\t\ziel
k ret
w 4
s 3baum
k esc
w 1
k alt-f4
w 3
S
lauf b <<'S' &
t gui winfile c:\t\d
w 8
k f8
w 2
r c:\t\d\neu
k ret
w 4
s 4selbst
k esc
w 1
k alt-f4
w 3
t gui winfile c:\t\c
w 7
k tab
w 1
k ctrl-shift-7
w 1
k f8
w 2
r c:\t\c
k ret
w 3
s 5datei
k esc
w 1
k alt-f4
w 3
t gui winfile c:\t\n
w 8
k tab
w 1
k ctrl-shift-7
w 1
k f8
w 2
r c:\t\z
k ret
w 15
s 6viele
k esc
w 1
k alt-f4
w 3
S
wait
rm -r "$B"
for t in a b; do echo "== $t"; zeig r_$v$t/o/ERG.TXT; grep -c DATEI r_$v$t/o/Z.TXT; done
