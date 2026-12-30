# SPDX-License-Identifier: GPL-2.0-or-later
# Gemeinsames der Pruefskripte: mit ". .../umgebung.sh" einlesen, wechselt
# in das Arbeitsverzeichnis der Gruppe. Alles laesst sich von aussen setzen.
T=$(cd "$(dirname "$0")" && pwd)                # Verzeichnis des Skripts
D=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd) # tests/durchsicht
QUELL=$(cd "$D/../.." && pwd)                   # der Quellbaum
BAUM=${BAUM:-$QUELL}                            # geprueft wird $BAUM/build
DURCHSICHT=${DURCHSICHT:-/tmp/durchsicht}       # hier entsteht alles
BOX86=${BOX86:-/tmp/claude-0/ref/86Box/build/src/86Box}
ROMS=${ROMS:-/tmp/claude-0/ref/roms}
export MTOOLS_SKIP_CHECK=1 BAUM DURCHSICHT
W=$DURCHSICHT/$(basename "$T"); mkdir -p "$W"; cd "$W" || exit 1
zeig() { iconv -f cp437 -t utf8 "$1" 2>/dev/null | tr '\r' '\n' | grep -v '^.\?$'; }
