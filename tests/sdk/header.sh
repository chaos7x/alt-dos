#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Jeder Header fuer SDK und DDK muss sich allein einbinden lassen
# (docs/SDK-DDK.md, Aufraeumen Punkt 5): je Header eine Datei, die nur
# ihn einbindet, mit wcc -zs (nur pruefen). Neue Header fuer Programme
# oder Treiber hier eintragen. Aufruf aus build.sh: header.sh BAUVERZ
B=${1:-build}
R=$(pwd)
T=$B/hdrtest.c
rc=0
VOR=                                    # Zeile vor dem Einbinden
pruef() {                               # Datei, Schalter ...
    h=$1; shift
    { [ -n "$VOR" ] && echo "$VOR"; echo "#include \"$R/$h\""; } > $T
    if ! wcc -q -zs -ms -2 -s -zl -zls -w0 "$@" $T > $B/hdrtest.txt 2>&1; then
        echo "FEHLER: $h laesst sich nicht allein einbinden"
        grep Error $B/hdrtest.txt | head -3
        rc=1
    fi
}
# Programme
for h in fapiver fapi_abi fapi_err natapi fx guiproto regproto nbw; do
    pruef include/$h.h
done
for h in fapi fapios2 atgui nbapi; do
    pruef apps/$h.h
done
# nbapi.h (mit nbwcli.h) ist Quelltext: der Einbinder liefert den Aufruf
VOR="#define NBA_F(fn, a1, a2, a3) 0"
pruef include/nbapi.h
VOR=
# feste Zielversion ohne build/atver.h
pruef include/fapi_abi.h -dFAPI_VERSION=0x063C
# Treiber, Module, Druckmodule, Box-Module
for h in include/drv include/ifsmod include/net include/usbddi include/comddi include/lptddi include/vdd \
         include/pdi include/gdr drivers/drvlib drivers/drvinfo drivers/gfxddi \
         drivers/netlib drivers/cdaudio ifs/modutil; do
    pruef $h.h -zu
done
pruef drivers/usblib.h -zu -3           # 32-Bit-Zugriffe auf den DMA-Speicher
rm -f $T $B/hdrtest.txt $B/hdrtest.err hdrtest.err
exit $rc
