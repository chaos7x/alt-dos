#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# ReelMagic-Zusatzpaket (docs/REELMAGIC.md): nach ./build.sh aufrufen, nimmt
# dessen Zwischenstaende. Ergebnis: build/rmagic/ und build/atdos-rmagic-X.Y.zip
set -e
cd "$(dirname "$0")/.."
B=build; R=$B/rmagic; mkdir -p $R
KC="-q -ms -3 -s -zl -zls -zp1 -d0 -ox -wx -we -DCPU386"
map() { echo "option map=$1 order clname CODE clname DATA clname BSS clname ICODE"; }
wcc $KC -zu -fo=$R/vrmagic.o rmagic/vrmagic.c
python3 tools/initcheck.py -q --near-ok --roots init_ --seg ITEXT $R/vrmagic.o
wlink option quiet format raw bin option offset=0 option nodefaultlibs name $R/vrmagic.bin \
      $(map $R/vrmagic.map) file $B/dcrt0.o file $R/vrmagic.o 2>&1 | grep -v W1014 || true
$B/mkfx --driver $B/stub.bin $R/vrmagic.bin $R/vrmagic.map $R/VRMAGIC.SYS
nasm -f bin rmagic/fmpdrv.asm -o $R/FMPDRV.EXE

# Dekoder: flacher 32-Bit-Code ohne Laufzeitbibliothek und ohne
# Gleitkomma (-fpc: der Linker faende sonst __FDM & Co. nicht), Basis RW_CODE
nasm -f obj -o $R/rmstart.o rmagic/rmstart.asm
wcc386 -q -mf -3r -fpc -s -zl -zls -zld -ox -w3 -wcd=202 -we -zp4 -za99 -ze \
       -fo=$R/rmdec.o rmagic/rmdec.c
wlink option quiet format raw bin option nodefaultlibs, offset=0x10000 \
      option map=$R/rmdec.map name $R/RMAGIC.BIN file $R/rmstart.o file $R/rmdec.o

# Spieler
CF="-q -ms -3 -s -zl -zls -zp1 -d0 -ox -wx -we -DCPU386"
nasm -f obj -o $R/rmthunk.o rmagic/rmthunk.asm
wcc $CF -fo=$R/rmagic.o rmagic/rmagic.c
wlink option quiet format dos option nodefaultlibs name $R/rmagic.bin \
      option map=$R/rmagic.map order clname CODE clname BEGDATA clname DATA clname BSS \
      file $B/crt0.o file $R/rmagic.o file $B/util.o file $R/rmthunk.o file $B/lmath.o 2>&1 | grep -v W1014 || true
$B/mkfx --stack=4096 $B/stub.bin $R/rmagic.bin $R/rmagic.map $R/RMAGIC.EXE
nasm -f bin rmagic/rmtest.asm -o $R/RMTEST.COM

# Paket: ZIP und Diskette mit INSTALL.CMD (Texte CP437, CR LF). RMFILM=datei
# legt einen Film zum Ausprobieren als TEST.MPG dazu.
V=$(cat VERSION); P=$B/atdos-rmagic-$V
for f in INSTALL.CMD LIESMICH.TXT; do
    sed "s/@VERSION@/$V/" rmagic/$f | iconv -f UTF-8 -t CP437 | sed 's/$/\r/' > $R/$f
done
F="$R/INSTALL.CMD $R/LIESMICH.TXT $R/FMPDRV.EXE $R/RMAGIC.EXE $R/RMAGIC.BIN $R/RMTEST.COM $R/VRMAGIC.SYS"
if [ -n "$RMFILM" ]; then cp "$RMFILM" $R/TEST.MPG; F="$F $R/TEST.MPG"; fi
rm -f $P.zip $P.img
python3 -c 'import sys, zipfile
z = zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED)
for f in sys.argv[2:]:
    z.write(f, f.rsplit("/", 1)[1])' $P.zip $F
mformat -C -f 1440 -v RMAGIC -i $P.img ::
mcopy -i $P.img $F ::
ls -l $P.zip $P.img
