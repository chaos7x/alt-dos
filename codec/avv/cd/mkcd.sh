#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# mkcd.sh ZIEL.iso BUILD : Codec-CD zum Nachruesten einer 6.10 (docs/CODEC-AVV.md).
# BUILD = erster Bau auf GitHub, zu dem sie passt. Braucht den Bau in build/ und
# die Module aus build-avv.sh in codec/avv/pat.
set -e -o pipefail
H=$(cd "$(dirname "$0")" && pwd); R=$(realpath "$H/../../.."); T=$(mktemp -d); trap 'rm -r "$T"' EXIT
mkdir -p "$T/MODULE/FREI"
cp "$H"/../pat/*.COD "$T/MODULE/"; cp "$H"/../*.COD "$T/MODULE/FREI/"
for f in mp4 mkv flv ts asf ogv rm mxf apempc; do cp "$R/build/$f.rdr" "$T/MODULE/FREI/${f^^}.RDR"; done
cp "$H/../README.txt" "$T/AVVIDEO.TXT"; cp "$R/LICENSES/LGPL-2.1.txt" "$T/AVCODEC.LIC"
for f in INSTALL.CMD LIESMICH.TXT; do
    sed "s/@BUILD@/$2/; s/\$/\r/" "$H/$f" | iconv -f UTF-8 -t CP437 > "$T/$f"; done
python3 "$R/tools/mkiso.py" "$1" --tree "$T" --label ATDOS_CODEC
