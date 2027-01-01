# SPDX-License-Identifier: GPL-2.0-or-later
# gwin.sh NAME : Grafik der DOS-Box im Fenster der Oberflaeche (gwin.asm,
# docs/DOSBOX.md "Grafik im Fenster"), QEMU. Vergleicht die Farbtabellen von 13h und
# CGA im Fenster mit denen des Video-BIOS; die Bilder in r_g_NAME*/ ansehen:
# g13 Farbfelder mit Schrift, gbalk Balken, g4/g6 CGA, g4b wieder Modus 4 (wie g4), gvoll Vollbild, gzur
# zurueck im Fenster (wie g13), gmaus Stelle und Tasten, gega Vollbild, gtext
. "$(dirname "$0")/../umgebung.sh"; N=${1:-neu}; I=$BAUM/build/atdos-hd.img
nasm -f bin -o GWIN.COM "$T/gwin.asm" || exit 1
for b in 4 8 16; do
  printf '[display]\r\nBitsPerPixel=%s\r\nwidth=800\r\nheight=600\r\n' $b > S$b.INI
  { printf 'p GWIN.COM GWIN.COM\np S%s.INI DOS/SYSTEM.INI\nw 14\nt CD O\n' $b
    printf 't GUI C:\\DOS\\CONHOST.EXE C:\\GWIN.COM\nw 9\n'
    printf 'k %s\nw 2\ns %s\n' 1 g13; printf 'k d\nk a\nw 5\ns gbalk\n'
    printf 'k %s\nw 2\ns %s\nk d\n' 4 g4 6 g6 4 g4b
    printf 'k 1\nw 1\nk alt-ret\nw 3\ns gvoll\nk alt-ret\nw 3\ns gzur\n'
    printf 'k m\nv 200 100\nm mouse_button 1\nw 1\ns gmaus\nm mouse_button 0\nk ret\n'
    printf 'k 0\nw 3\ns gega\nk 3\nw 1\nk alt-ret\nw 3\ns gtext\nk q\nw 2\n'; } > g$b.txt
  python3 "$D/k.py" g_$N$b "$I" g$b.txt -M pc,vmport=off > /dev/null 2>&1 &
done
printf 'p GWIN.COM GWIN.COM\nw 14\nt CD O\nt C:\\GWIN.COM\nw 3\nk 1\nw 1\nk d\nk 4\nw 1\nk d\nk 6\nw 1\nk d\nw 1\nk q\nw 2\n' > gs.txt
python3 "$D/k.py" g_${N}s "$I" gs.txt > /dev/null 2>&1 & wait
for b in 4 8 16; do for m in C 4 6; do
  cmp r_g_${N}s/o/DAC$m.BIN r_g_$N$b/o/DAC$m.BIN && echo "$b Bit, Modus $m: Farben gleich"; done; done
