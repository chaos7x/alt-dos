# SPDX-License-Identifier: GPL-2.0-or-later
# grafik.sh : grafische Programme aus CMD in QEMU (docs/GUI-NATIV.md
# "Programme starten"): ohne laufende Oberflaeche (aus), mit (an), ueber SSH
# (ssh, nur die Variable SSH_CLIENT). Bilder ansehen: r_NAME/*.png in
# $DURCHSICHT/cmd; bei ssh zusaetzlich o/R.TXT.
. "$(dirname "$0")/../umgebung.sh"
H=$T
for f in "$H"/grafik/*.CMD; do sed 's/$/\r/' "$f" > "$(basename "$f")"; done
for n in aus an ssh; do
  sed "s!@!$W/!" "$H/grafik/$n.txt" > "g_$n.txt"
  python3 "$H/../k.py" "$n" "$BAUM/build/atdos-hd.img" "g_$n.txt" &
done
wait
zeig r_ssh/o/R.TXT
