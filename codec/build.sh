#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Dekoderbloecke *.COD (6.9, docs/CODEC.md): flacher 32-Bit-Code
# ohne Laufzeitbibliothek, Basis CODEC_BASE. Eigenstaendig oder aus ../build.sh.
set -e
cd "$(dirname "$0")/.."
B=${1:-build/codec}; mkdir -p $B     # anderes Ziel: voller Pfad
C="wcc386 -q -mf -3r -s -zl -zls -zld -ox -ob -oh -w3 -wcd=202 -we -zp4 -za99 -ze"
# block NAME ARBEITSSPEICHER START.asm OBJEKTE...
block() {
    rm -f $B/$1.cod
    N=$1; W=$2; A=$3; shift 3
    nasm -f obj -i codec/ -dMP3_WORK=$W -o $B/$N.s.o $A
    F="file $B/$N.s.o"; for o in "$@"; do F="$F file $o"; done
    wlink option quiet format raw bin option nodefaultlibs, offset=0x10000 \
          option map=$B/$N.map name $B/$N.cod $F 2>&1 | grep -v W1014 || true
    [ -s $B/$N.cod ]
    # beschreibbare Variablen darf es nicht geben (mehrere Stroeme, DLL in 7.x)
    ! grep -Eq '^_(DATA|BSS) .* 0000[0-9a-f]*[1-9a-f][0-9a-f]*$' $B/$N.map ||
        { echo "$N.COD hat beschreibbare Daten:"; grep -E '^_(DATA|BSS)' $B/$N.map; exit 1; }
}
# Festkomma: libmad. MADDEF waehlt den Rechenweg: OPT_SSO rechnet die
# Synthese mit 32-Bit-Produkten (13 % schneller auf dem 486, 78 statt 81 dB
# Abstand zum Gleitkomma-Dekoder), ohne OPT_SSO mit 64 Bit
D="${MADDEF:--dFPM_WATCOM -dOPT_SSO} -dSIZEOF_INT=4 -dHAVE_LIMITS_H -dNDEBUG"
O=
for f in mp3mad mad/bit mad/stream mad/frame mad/layer12 mad/layer3 mad/huffman mad/synth; do
    o=$B/$(basename $f).o; O="$O $o"
    $C -fpc $D -dMP3_WORK=65536 -wcd=200 -fo=$o codec/mp3/$f.c
done
block mp3 65536 codec/mp3/mp3mad.asm $O
# ADPCM, A-law, u-law
$C -fpc -fo=$B/wave.o codec/wave/wave.c
block wave 4096 codec/wave/wave.asm $B/wave.o
# Farbumrechnung mit MMX (vidout.h), wo der Prozessor es kann
nasm -f obj -o $B/vidmmx.o codec/vidmmx.asm
nasm -f obj -o $B/bldmmx.o codec/bldmmx.asm
# MPEG-1-Video (6.10, docs/MEDIEN.md): Bildkern aus rmagic/pl_mpeg.h
$C -fpc -dVO_MMX -fo=$B/mpeg1.o codec/mpeg1/mpeg1.c
block mpeg1 0 codec/mpeg1/mpeg1.asm $B/mpeg1.o $B/vidmmx.o $B/bldmmx.o
# MS-MPEG4 v2/v3 (DivX 3), Tabellen aus FFmpeg (LGPL-2.1+)
$C -fpc -dVO_MMX -fo=$B/msmpeg4.o codec/msmpeg4/msmpeg4.c
block msmpeg4 0 codec/msmpeg4/msmpeg4.asm $B/msmpeg4.o $B/vidmmx.o $B/bldmmx.o
# Cinepak, Video 1, RLE, unverdichtet
$C -fpc -fo=$B/oldvid.o codec/oldvid/oldvid.c
block oldvid 0 codec/oldvid/oldvid.asm $B/oldvid.o
# Gleitkomma: minimp3 (nur Vergleich)
$C -fp5 -fpi87 -zro -zp8 -dMP3_WORK=8192 -fo=$B/mp3mini.o codec/mp3/mp3mini.c
block mp3f 8192 codec/mp3/mp3mini.asm $B/mp3mini.o
ls -l $B/*.cod
