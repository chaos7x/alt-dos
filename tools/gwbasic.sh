#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# GW-BASIC fuer die DOS-Boxen bauen und als gwbasic/GWBASIC.EXE ablegen
# (siehe gwbasic/README.txt). Quellen: Microsoft GW-BASIC (MIT) in der
# Fassung von osFree/TK Chia, die mit JWasm uebersetzt; gelinkt mit wlink
# aus Open Watcom (statt JWlink).
#   tools/gwbasic.sh [Arbeitsverzeichnis]
# Braucht git, gcc, make, awk und Open Watcom (wlink im PATH).
set -e
R=$(pwd)
D=${1:-/tmp/gwbasic-build}
GWB_REV=daf285e         # github.com/osfree-project/GW-BASIC
JWASM_REV=b2d4720       # github.com/Baron-von-Riedesel/JWasm
mkdir -p "$D"
[ -d "$D/GW-BASIC" ] || git clone -q https://github.com/osfree-project/GW-BASIC "$D/GW-BASIC"
[ -d "$D/JWasm" ] || git clone -q https://github.com/Baron-von-Riedesel/JWasm "$D/JWasm"
git -C "$D/GW-BASIC" checkout -q $GWB_REV
git -C "$D/JWasm" checkout -q $JWASM_REV
make -s -C "$D/JWasm" -f GccUnix.mak > /dev/null
cd "$D/GW-BASIC"
git clean -qfdx
cp "$D/JWasm/build/GccUnixR/jwasm" ./jwasm
printf '#!/bin/sh\nexec wlink "$@"\n' > ./jwlink
chmod +x ./jwasm ./jwlink
make GWBASIC.EXE > "$D/make.log" 2>&1
cp GWBASIC.EXE "$R/gwbasic/GWBASIC.EXE"
cp LICENSE "$R/gwbasic/LICENSE"
echo "gwbasic/GWBASIC.EXE erneuert (GW-BASIC $GWB_REV, JWasm $JWASM_REV)"
