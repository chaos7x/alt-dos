#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# othtest.sh [VON BIS STUFE]: apps/othello.c gegen den alten Rechner (osFree)
# Zufallspartien VON..BIS-1, Suchtiefe 2 bis STUFE. Vorgabe 0 20 3 (Sekunden);
# Stufe 4 dauert Minuten, denn die alte Fassung ist langsam. Die kommt aus dem
# letzten Commit vor der Umstellung (7e3b9ac6). Einzige Abweichung in der
# Bewertung: Feld 7,5 (Schreibfehler der Vorlage), die Zuege sind gleich.
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d) || exit 1
trap 'rm -rf "$T"' EXIT
{ cat <<'H'
#include <stdlib.h>
#include <string.h>
#define EMPTY 0
#define PLAYER 1
#define COMPUTER 5
#define IND 32767
#define TRUE 1
#define FALSE 0
typedef int BOOL; typedef struct { short left, top, right, bottom; } RECT; typedef void *HWND;
#define InvalidateRect(a,b,c)
#define rand() 0
typedef struct { short sField[8][8]; } BOARD; typedef BOARD *PBOARD;
short sFlipped(PBOARD, short, short, short); void CopyBoard(PBOARD, PBOARD);
BOOL fIsMovePossible(BOARD, short, short, short); BOOL fMustPass(BOARD, short);
short sSquare(BOARD, short, short, short, short);
H
  git show 7e3b9ac6:osfree/reversi/reversi.c | LC_ALL=C sed -n '/^static short asFlipped/,$p'
} > "$T/old.c"
gcc -w -O2 -I"$T" -o "$T/t" tests/spiele/othtest.c || exit 1
"$T/t" "${1:-0}" "${2:-20}" "${3:-3}"
