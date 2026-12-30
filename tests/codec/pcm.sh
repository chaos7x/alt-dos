#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# pcm.sh WAVE.COD AV.COD LIED.wav [LAEUFE] : PCM in allen Breiten (WAV, AIFF),
# Mehrkanal, hohe Raten, Opus und WMA aus LIED.wav erzeugen, dekodieren
# (avrun.c), mit ffmpeg vergleichen (abst.py), danach LAEUFE verfaelschte
# Dateien je Format. Braucht dasselbe wie av.sh, ffmpeg mit libopus.
T=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -r "$W"' EXIT
gcc -m32 -no-pie -O1 -w -o "$W/avrun" "$T/avrun.c" || exit 1
e() { ffmpeg -loglevel error -y -i "$L" -t 10 "$@"; }; L=$3; C1=$1; C2=$2
M="-af pan=5.1|FL=c0|FR=c1|FC=0.5*c0|LFE=0.3*c1|BL=0.4*c1|BR=0.2*c0"
for c in u8 s16le s24le s32le f32le f64le; do e -c:a pcm_$c "$W/$c.wav"; done
for c in s8 s16be s24be s32be f32be f64be alaw mulaw s16le; do e -c:a pcm_$c -f aiff "$W/$c.aif"; done
e $M -c:a pcm_s24le "$W/sechs.wav"; e $M -c:a pcm_s16be "$W/sechs.aif"; e -ar 96000 -c:a pcm_s24le "$W/r96.wav"
e -c:a libopus -b:a 96k "$W/musik.opus"; e -c:a libopus -b:a 24k -ac 1 -application voip "$W/sprache.opus"
e $M -ar 48000 -c:a libopus -b:a 256k -mapping_family 1 "$W/sechs.opus"
e -c:a wmav1 -b:a 128k "$W/v1.wma"; e -c:a wmav2 -b:a 128k "$W/v2.wma"; e -c:a wmav2 -b:a 48k -ac 1 -ar 22050 "$W/mono.wma"
e -c:a wmav2 -b:a 64k "$W/wma.wav"
B() { case $1 in *.opus|*.wma|wma.wav) echo "$C2";; *) echo "$C1";; esac; }; cd "$W" || exit 1
A=$(ls *.wav *.aif *.opus *.wma)
for f in $A; do
  m=$(./avrun $(B $f) $f x.raw 2>&1); c=2; case "$m" in *" 1 Kan"*) c=1;; esac; echo "$f: $m"
  r=; [ $f = r96.wav ] && r="-ar 48000"
  ffmpeg -loglevel error -y -i $f -ac $c $r -f s16le soll.raw; python3 -I "$T/abst.py" x.raw soll.raw $c
done
for s in $(seq ${4:-0}); do for f in $A; do
  timeout 30 ./avrun $(B $f) $f /dev/null $s >m 2>&1; r=$?
  [ $r -gt 3 ] || grep -q "UEBERLAUF\|steht" m && echo "FEHLER $f Saat $s: $r $(tail -1 m)"
done; done; echo "verfaelscht: ${4:-0} je Datei"
