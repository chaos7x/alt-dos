#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# SDK-Archiv pruefen (docs/SDK-DDK.md, S3): in ein leeres Verzeichnis
# auspacken und alle Beispiele, Vorlagen und Bibliotheken nur daraus bauen.
# Aufruf aus build.sh: paket.sh ARCHIV.ZIP ZIEL; die Ergebnisse bleiben in
# ZIEL/atsdk liegen (zum Ausprobieren in AT-DOS).
Z=$(realpath "$1")
T=$2
rm -rf "$T"
mkdir -p "$T"
T=$(realpath "$T")
python3 -m zipfile -e "$Z" "$T"
chmod +x "$T/atsdk/bin/mkfx"            # zipfile laesst das x-Bit weg
cd "$T/atsdk" || exit 1
rc=0
bau() {                                 # Ordner, erwartete Dateien ...
    d=$1; shift
    if ! (cd "$d" && wmake -h -e) > "$T/bau.log" 2>&1 || grep -q 'Warning!' "$T/bau.log"; then
        echo "FEHLER: $d baut nicht aus dem SDK-Archiv"
        cat "$T/bau.log"
        rc=1
    fi
    for f in "$@"; do
        [ -s "$d/$f" ] || { echo "FEHLER: $d/$f fehlt"; rc=1; }
    done
}
for b in beispiel/*; do
    bau "$b" "$(basename "$b").exe"
done
V=ddk/vorlage
bau $V/treiber leer.sys leertest.exe
bau $V/platte ramplatt.sys
bau $V/netz spiegel.sys
bau $V/dateisys tarfs.ifs
bau $V/drucker pbm.pdr
bau $V/box zaehler.sys
bau $V/grafik grafik.sys
if awk '$1=="DGROUP" && $3!="00000000" {e=1} END {exit !e}' $V/drucker/pbm.map; then
    echo "FEHLER: pbm.pdr hat ein Datensegment"; rc=1
fi
# die Quellen im Paket ergeben dieselben Bibliotheken: hallo damit binden
bau src crt0.obj fapi.lib util.lib atgui.lib netbios.lib stub.bin mkfx.exe dcrt0.obj dcrt0fx2.obj
mkdir -p "$T/neu/beispiel" "$T/neu/lib"
cp -r sdk.mif h bin "$T/neu/"
cp src/*.lib src/*.bin src/crt0.obj "$T/neu/lib/"
for b in hallo fenster; do
    cp -r beispiel/$b "$T/neu/beispiel/"
    rm -f "$T/neu/beispiel/$b/"*.exe
    (cd "$T/neu/beispiel/$b" && wmake -h) > "$T/bau.log" 2>&1
    cmp "$T/neu/beispiel/$b/$b.exe" beispiel/$b/$b.exe || { cat "$T/bau.log"; rc=1; }
done
rm -rf "$T/neu" "$T/bau.log"
[ $rc = 0 ] && echo "  Beispiele, Vorlagen und Bibliotheken bauen aus dem Archiv"
exit $rc
