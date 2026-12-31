#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# medtest.sh ZIEL : MEDTEST.EXE (medtest.c) nach dem Bau (build.sh) nach ZIEL
# bauen. Braucht WATCOM/INCLUDE/PATH wie build.sh; laeuft in AT-DOS.
set -e
cd "$(dirname "$0")/../.."; B=build
CFLAGS=$(sed -n 's/^CFLAGS="\(.*\)"$/\1/p' build.sh)
wcc $CFLAGS -i=$B -fo=$B/medtest.o tests/codec/medtest.c
wlink option quiet format dos option nodefaultlibs \
  option map order clname CODE clname BEGDATA clname DATA clname BSS \
  name $B/medtest.bin option map=$B/medtest.map file $B/crt0.o,$B/medtest.o,$B/medlib.o,$B/util.o,$B/codstr.o,$B/codreg.o,$B/codblk.o,$B/codthk.o,$B/lmath.o
python3 tools/mkfx.py $B/stub.bin $B/medtest.bin $B/medtest.map "$1"
