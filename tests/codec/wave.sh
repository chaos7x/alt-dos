#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# wave.sh WAVE.COD MP3.COD LIED.wav [LAEUFE] : verdichtete WAV-Dateien aus
# LIED.wav erzeugen, dekodieren (avrun.c), mit ffmpeg vergleichen, danach
# LAEUFE verfaelschte Dateien je Format. Braucht dasselbe wie av.sh.
T=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -r "$W"' EXIT
gcc -m32 -no-pie -O1 -w -o "$W/avrun" "$T/avrun.c" || exit 1
e() { ffmpeg -loglevel error -y -i "$L" -t 10 "$@"; }; L=$3
e -c:a adpcm_ms "$W/ms.wav"; e -c:a adpcm_ms -ac 1 -ar 11025 "$W/ms1.wav"
e -c:a adpcm_ima_wav "$W/ima.wav"; e -c:a adpcm_ima_wav -ac 1 -ar 22050 "$W/ima1.wav"
e -c:a pcm_alaw "$W/alaw.wav"; e -c:a pcm_mulaw -ac 1 -ar 8000 "$W/ulaw1.wav"; e -c:a libmp3lame -b:a 128k "$W/mp3.wav"
B() { case $1 in mp3*) echo "$C3";; *) echo "$C1";; esac; }; C1=$1; C3=$2
for f in ms ms1 ima ima1 alaw ulaw1 mp3; do
  m=$("$W/avrun" $(B $f) "$W/$f.wav" "$W/x.raw" 2>&1); echo "$f: $m"; c=2; case "$m" in *" 1 Kan"*) c=1;; esac
  python3 -I "$T/snr.py" "$W/x.raw" "$W/$f.wav" $c
done
for s in $(seq ${4:-0}); do for f in ms ms1 ima ima1 alaw mp3; do
  timeout 20 "$W/avrun" $(B $f) "$W/$f.wav" /dev/null $s >"$W/m" 2>&1; r=$?
  [ $r -gt 3 ] || grep -q "UEBERLAUF\|steht" "$W/m" && echo "FEHLER $f Saat $s: $r $(tail -1 "$W/m")"
done; done; echo "verfaelscht: ${4:-0} je Datei"
