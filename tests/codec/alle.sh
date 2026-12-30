# SPDX-License-Identifier: GPL-2.0-or-later
# alle.sh BLOCK.COD VERZEICHNIS : alle *.mp3/*.mp2 dort dekodieren und mit
# ffmpeg vergleichen. Braucht gcc-multilib, ffmpeg, numpy (docs/CODEC.md).
T=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -r "$W"' EXIT
gcc -m32 -no-pie -O1 -w -o "$W/codrun" "$T/codrun.c" || exit 1
for f in "$2"/*.mp[23]; do
  n=$(basename "$f"); m=$("$W/codrun" "$1" "$f" "$W/$n.raw")
  echo "$m"; c=2; case "$m" in *" 1 Kan"*) c=1;; esac
  python3 -I "$T/snr.py" "$W/$n.raw" "$f" $c
done
