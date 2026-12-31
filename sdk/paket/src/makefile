# SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
#
# Bibliotheken, Startcode und mkfx aus den Quellen bauen (nur noetig, wenn
# man daran etwas aendert): wmake legt alles hier ab, von Hand nach ../lib
# bzw. ../bin kopieren. Braucht NASM.

CFLAGS = -q -ms -2 -s -zl -zls -zp1 -d0 -ox -wx -we -i=../h

all : crt0.obj stub.bin fapi.lib util.lib atgui.lib netbios.lib mkfx.exe &
      dcrt0.obj dcrt0fx2.obj .SYMBOLIC

fapi.lib : puts.obj sig.obj os2.obj lmath.obj
    wlib -q -n -b $@ +puts.obj +sig.obj +os2.obj +lmath.obj

util.lib : util.obj
    wlib -q -n -b $@ +util.obj

atgui.lib : atgui.obj guiclip.obj guivid.obj guifont.obj
    wlib -q -n -b $@ +atgui.obj +guiclip.obj +guivid.obj +guifont.obj

netbios.lib : nbapi.obj
    wlib -q -n -b $@ +nbapi.obj

stub.bin : stub.asm
    nasm -f bin -o $@ stub.asm

mkfx.exe : mkfx.c
    wcl -q -mh -bt=dos -ox -fe=$@ mkfx.c

dcrt0.obj : ../ddk/src/dcrt0.asm
    nasm -f obj -o $@ ../ddk/src/dcrt0.asm

dcrt0fx2.obj : ../ddk/src/dcrt0.asm
    nasm -f obj -dFX2 -o $@ ../ddk/src/dcrt0.asm

.c.obj : .AUTODEPEND
    wcc $(CFLAGS) -fo=$@ $<

.asm.obj :
    nasm -f obj -o $@ $<

clean : .SYMBOLIC
    rm -f *.obj *.lib *.exe *.bin
