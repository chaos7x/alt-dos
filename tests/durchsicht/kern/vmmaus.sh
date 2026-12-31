# SPDX-License-Identifier: GPL-2.0-or-later
# vmmaus.sh NAME : freie Maus der VM (drivers/chip/vmmouse.h) in Textsitzung,
# DOS-Box und Oberflaeche. r_vmmaus_NAME/mice.txt nennt je Schritt, wer die
# Maus liest: ueberall "vmmouse (absolute)", nur bei "boxgrafik" die PS/2-Maus;
# in den Bildern steht der Zeiger dort, wo vmmaus.txt ihn hinsetzt.
# OHNE=1: PC ohne vmmouse, alles laeuft ueber PS/2 (Schritte "a" tun nichts)
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}
nasm -f bin "$T/vmmaus.asm" -o vmmaus.com || exit 1
python3 -I "$D/k.py" vmmaus_$v $BAUM/build/atdos-hd.img "$T/vmmaus.txt" ${OHNE:+-M pc,vmport=off}
cat r_vmmaus_$v/mice.txt
