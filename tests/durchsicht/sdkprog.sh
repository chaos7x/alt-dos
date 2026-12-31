# SPDX-License-Identifier: GPL-2.0-or-later
# sdkprog.sh QUELLE.c : uebersetzt mit dem SDK aus $BAUM/build -> NAME.exe hier
# GUI=1: Programm der Oberflaeche
# (braucht Open Watcom im PATH und einen fertigen Bau)
q=$(realpath "$1"); n=$(basename "$q" .c); d=$(mktemp -d "$PWD/sdk.XXXX")
cp -r "$BAUM/build/atsdk" "$d/s"; mkdir "$d/s/p"; cp "$q" "$d/s/p/$n.c"
printf 'SDK = ..\nPROG = %s\nOBJS = %s.obj\n%s\n!include $(SDK)/sdk.mif\n' $n $n "${GUI:+GUI = 1}" > "$d/s/p/makefile"
(cd "$d/s/p" && wmake -h) > "$n.log" 2>&1 && cp "$d/s/p/$n.exe" . || { cat "$n.log"; exit 1; }
