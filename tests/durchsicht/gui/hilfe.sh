# SPDX-License-Identifier: GPL-2.0-or-later
# hilfe.sh NAME : WINHELP, Programm-Manager, WRITE und TASKMGR aus $BAUM mit
# Tasten bedienen (QEMU, rund 90 s). Bilder -> r_NAMEa/ (Hilfe) und r_NAMEb/
. "$(dirname "$0")/../umgebung.sh"; v=$1; export MTOOLS_SKIP_CHECK=1
B=$(mktemp -d "$PWD/b_$v.XXXX"); I=$B/hd.img; cp --sparse=always $BAUM/build/atdos-hd.img $I; P=$I@@32256
mkdir $B/T; : > $B/leer.h
python3 - > $B/hilfe.txt <<'Z'
print('@thema INHALT Inhalt der Probe\n@stichwort Anfang\n')
for i in range(1, 60): print('Absatz %d mit etwas Text, damit die Seite lang wird und jeder Absatz im Fenster über mehr als eine Zeile läuft, auf dem Papier aber anders umbricht. {{KURZ|Kurz %d}} [[ZWEI|Zwei %d]]\n' % (i, i, i))
print('@thema ZWEI Das zweite Thema\n@stichwort Anfang; Zwilling\n')
for i in range(1, 40): print('Zeile %d im zweiten Thema.\n' % i)
print('@thema KURZ Kurz erklärt\n\nEin kurzer Text im kleinen Fenster.\n')
Z
# |SYSTEM laenger als 2 KB: das Makro fuer den Knopf steht dahinter
sed "s|rec(4, b'BrowseButtons()\\\\0')|rec(2, b'x' * 2600 + b'\\\\0') + rec(4, b'BrowseButtons()\\\\0') + rec(4, b'CreateButton(\"b1\",\"E\&xtra\",\"JumpId(\`\\\\x27,\`ZWEI\\\\x27)\")\\\\0')|" $BAUM/tools/mkhlp.py > $B/mk.py
python3 $B/mk.py $B/T/PROBE.HLP Probe $B/leer.h $B/hilfe.txt
for i in $(seq 1 400); do echo "Zeile $i des Textes"; done | sed 's/$/\r/' > $B/T/W.TXT
mcopy -s -i $P "$B/T" ::
lauf() { { printf 'w %s\n' ${WARTE:-14}; cat; } > $B/st$1; python3 "$D/k.py" $v$1 $I $B/st$1; }
lauf a <<'S' &
t gui winhelp c:\t\probe.hlp
w 9
k pgdn
k pgdn
k pgdn
w 1
s 1unten
k tab
k ret
w 1
s 2popup
k esc
w 1
k alt-spc
k x
w 2
s 3gross
k alt-d
k d
w 12
s 4druck
k pgdn
w 1
s 5danach
k s
w 2
r anfang
w 1
s 6suchen
k ret
w 1
s 7themen
k alt-t
k down
k alt-g
w 2
s 8gehezu
k x
w 2
s 9extra
k y
w 1
s 9zurueck
S
lauf b <<'S' &
t gui
w 9
k alt-d
k n
w 1
k ret
w 1
r kette
k tab
r cmd /c type c:\autoexec.cmd | find "e" > c:\o\pipe.txt
k ret
w 2
k ret
w 1
k end
w 1
s 1neu
k alt-f4
w 1
k ret
w 4
s 2ende
t gui
w 8
k end
w 1
s 3wieder
k alt-ret
w 1
s 4eigen
k esc
k ret
w 6
s 5lief
k alt-f4
w 1
k ret
w 4
t gui write c:\t\w.txt
w 8
k ctrl-end
r neu
k shift-home
k ctrl-x
k ctrl-v
k ctrl-v
w 1
s 6write
k alt-f4
w 2
s 7frage
k n
w 3
t gui taskmgr
w 6
s 8task
k alt-f4
w 2
t copy c:\dos\atprog.ini c:\o
w 2
S
wait
rm -r "$B"
zeig r_${v}b/o/atprog.ini | grep -a -i kette | cat -v; ls -l r_${v}b/o/
