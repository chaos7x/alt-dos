#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ac3.sh AV.COD [LAEUFE] : AC-3 in fuenf Fassungen erzeugen, mit AV.COD
# dekodieren (ac3run.c), mit ffmpeg vergleichen (Rauschabstand), danach
# LAEUFE verfaelschte Stroeme (docs/CODEC-AV.md).
T=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -r "$W"' EXIT
gcc -m32 -no-pie -O1 -w -o "$W/ac3run" "$T/ac3run.c" || exit 1
s="aevalsrc=0.3*sin(400*t*(1+t))|0.3*sin(900*t*(1+t/3))|0.2*sin(1500*t)|0.05*random(0)|0.2*sin(2500*t)|0.1*sin(3300*t)"
e() { ffmpeg -loglevel error -y -f lavfi -i "$s:c=5.1:s=48000:d=5" -c:a ac3 "$@"; }
e -b:a 448k "$W/51.ac3"; e -ac 2 -b:a 192k "$W/st.ac3"; e -ac 1 -b:a 96k "$W/mo.ac3"
e -ac 2 -ar 44100 -b:a 192k "$W/44.ac3"; e -ac 2 -ar 32000 -b:a 128k "$W/32.ac3"
for f in 51 st mo 44 32; do
  echo "$f: $("$W/ac3run" "$1" "$W/$f.ac3" "$W/x.raw")"; c=2; [ $f = mo ] && c=1
  ffmpeg -loglevel error -y -downmix stereo -i "$W/$f.ac3" -c:a pcm_s16le -ac $c "$W/r.wav"
  python3 -I "$T/snr.py" "$W/x.raw" "$W/r.wav" $c
done
for n in $(seq ${2:-0}); do for f in 51 st mo 44; do
  timeout 20 "$W/ac3run" "$1" "$W/$f.ac3" /dev/null $n > "$W/m" 2>&1; r=$?
  [ $r = 0 ] || echo "FEHLER $f Saat $n: $r $(tail -1 "$W/m")"
done; done; echo "verfaelscht: ${2:-0} je Datei"
