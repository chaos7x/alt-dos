#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# av.sh AV.COD LIED.wav [LAEUFE] : AAC, ALAC, FLAC und Vorbis aus LIED.wav
# erzeugen, mit AV.COD dekodieren (avrun.c), mit ffmpeg vergleichen, danach
# LAEUFE verfaelschte Dateien je Format. Braucht gcc-multilib, ffmpeg, numpy
# (docs/CODEC-AV.md).
T=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -r "$W"' EXIT
gcc -m32 -no-pie -O1 -w -o "$W/avrun" "$T/avrun.c" || exit 1
e() { ffmpeg -loglevel error -y -i "$L" -t 10 "$@"; }; L=$2
e -c:a aac -b:a 128k "$W/a.m4a"; e -c:a aac -profile:a aac_main "$W/main.m4a"; e -c:a aac -b:a 96k -f adts "$W/b.aac"
e -c:a aac -ac 1 -ar 22050 "$W/m.m4a"; e -c:a alac "$W/l.m4a"; e -c:a flac "$W/f.flac"
e -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 "$W/g.flac"
e -c:a libvorbis -q:a 4 "$W/v.ogg"; e -c:a libvorbis -ac 1 -q:a 8 "$W/w.ogg"
for f in a.m4a main.m4a b.aac m.m4a l.m4a f.flac g.flac v.ogg w.ogg; do
  m=$("$W/avrun" "$1" "$W/$f" "$W/x.raw" 2>&1); echo "$f: $m"; c=2; case "$m" in *" 1 Kan"*) c=1;; esac
  python3 -I "$T/snr.py" "$W/x.raw" "$W/$f" $c
done
for s in $(seq ${3:-0}); do for f in a.m4a main.m4a b.aac l.m4a f.flac v.ogg; do
  timeout 20 "$W/avrun" "$1" "$W/$f" /dev/null $s >"$W/m" 2>&1; r=$?
  [ $r -gt 3 ] || grep -q "UEBERLAUF\|steht" "$W/m" && echo "FEHLER $f Saat $s: $r $(tail -1 "$W/m")"
done; done; echo "verfaelscht: ${3:-0} je Datei"
