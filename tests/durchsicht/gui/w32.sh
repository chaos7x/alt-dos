# SPDX-License-Identifier: GPL-2.0-or-later
# w32.sh NAME [GRUPPEN]    baut w32dur.c und startet unter $BAUM in QEMU jede
#                          Gruppe (Vorgabe "1 2 3 4 5 6 7 8 9") fuer sich
# w32.sh NAME reihen [T..] die Reihen W32<T>TEST aus \DEMO gegen tests/win32/soll*
# Ergebnis r_NAME/. $QUELL: gebauter Quellbaum. MB= Speicher, MAX= Sekunden
. "$(dirname "$0")/../umgebung.sh"; v=$1; shift; G=$QUELL/build; W=$T/w32dur.c
V=$(mktemp -d "$PWD/r_$v.XXXX"); ln -sfn "$V" "r_$v"; cd "$V"; P=hd.img@@32256
cp --sparse=always $BAUM/build/atdos-hd.img hd.img; mmd -i $P ::DU
if [ "$1" = reihen ]; then
    shift; R=${*:-K U A G T R L V O C P}; L=
    for t in $R; do S=; [ $t = K ] && S=" Arg1 zwei"; [ $t = U ] && S=" /S"    # sonst wartet W32UTEST auf OK, bei L und V heisst /S stehen bleiben
        L="${L}GUI C:\\\\DEMO\\\\W32${t}TEST.EXE$S\r\n"; done
    printf '@ECHO OFF\r\nCD \\DEMO\r\n'"$L" > A.CMD
else
    F="-q -bt=nt -mf -3s -s -os -wx -we -wcd=303 -wcd=202 -i=$WATCOM/h/nt -i=$WATCOM/h"
    wcc386 $F -fo=w32dur.o "$W" || exit 1
    python3 - <<'PY'
import struct
for n, l in (('kurz.wav', 4000), ('lang.wav', 100000)):     # der zweite ueber 64 KB
    d = bytes((i // 20 % 2) * 40 + 108 for i in range(l))
    open(n, 'wb').write(b'RIFF' + struct.pack('<I', 36 + l) + b'WAVEfmt ' +
                        struct.pack('<IHHIIHH', 16, 1, 1, 22050, 22050, 1, 8) + b'data' + struct.pack('<I', l) + d)
PY
    printf 'KLANG WAVE kurz.wav\n5 WAVE lang.wav\n' > w.rc
    wlink option quiet format windows nt runtime windows=3.10 name w32dur.exe option stack=0x40000 file w32dur.o \
        libpath $WATCOM/lib386 libpath $WATCOM/lib386/nt \
        library clib3s.lib,math3s.lib,kernel32.lib,user32.lib,gdi32.lib,shell32.lib,winmm.lib || exit 1
    wrc -q -bt=nt -i=$WATCOM/h/nt -i=$WATCOM/h -fo=w.res w.rc w32dur.exe || exit 1
    # W32HALB.DLL: holt eine vorhandene und eine fehlende Funktion aus W32KDLL.DLL
    N=$(sed -n "s/^export *'*\([A-Za-z_]*\)'*.*/\1/p" $QUELL/tests/win32/w32kdll.lnk | head -1)
    printf 'extern void __cdecl da(void);\nextern void __cdecl weg(void);\nvoid __cdecl a(void) { da(); weg(); }\nint __stdcall DllMain(void *h, unsigned long r, void *p) { return 1; }\n' > halb.c
    wcc386 $F -zl -zls -fo=halb.o halb.c || exit 1
    wlink option quiet format windows nt dll runtime windows=3.10 name w32halb.dll option nodefaultlibs option start="'_DllMain@12'" \
        file halb.o import _da "w32kdll.$N" import _weg w32kdll.GibtEsNicht export a=_a || exit 1
    mcopy -o -i $P w32dur.exe ::DU/W32DUR.EXE; mcopy -o -i $P w32halb.dll ::DU/W32HALB.DLL
    mcopy -o -i $P $G/w32kdll.dll ::DU/W32KDLL.DLL; mcopy -o -i $P $G/w32kdll.dll ::DU/W32LANGERNAME16.DLL
    X=$(printf 'x%.0s' $(seq 1 100)); L=
    for g in ${*:-1 2 3 4 5 6 7 8 9}; do L="${L}GUI C:\\\\DU\\\\W32DUR.EXE $g\r\n"; done
    printf '@ECHO OFF\r\nCD \\DU\r\nSET LANGER='"$X"'\r\nSET LANGER=%%LANGER%%'"${X:0:95}"'\r\nSET LANGER=%%LANGER%%%%LANGER%%\r\nSET ZULETZT=ja\r\n'"$L" > A.CMD
fi
printf 'ECHO x > C:\\FERTIG.TXT\r\nSHUTDOWN /NOW\r\n' >> A.CMD; mcopy -o -i $P A.CMD ::AUTOEXEC.CMD
timeout ${MAX:-300} qemu-system-i386 -m ${MB:-16} -drive file=hd.img,format=raw,if=ide,cache=unsafe -boot c -display none -no-reboot \
    -audiodev none,id=a -device sb16,audiodev=a > q.txt 2>&1 & Q=$!
while kill -0 $Q 2>/dev/null; do sleep 2; mdir -b -i $P ::FERTIG.TXT 2>/dev/null | grep -q FERTIG && { sleep 3; break; }; done
kill $Q 2>/dev/null; wait $Q 2>/dev/null; mcopy -n -i $P '::DU/*.LOG' . 2>/dev/null; mcopy -n -i $P '::DEMO/*.LOG' ::W32PTEST.LOG . 2>/dev/null
[ -f W32DUR.LOG ] && cat W32DUR.LOG
for t in $R; do s=soll-$(echo $t | tr A-Z a-z).txt; [ $t = K ] && s=soll.txt
    echo "== W32${t}TEST"; python3 $QUELL/tests/win32/vergleich.py W32${t}TEST.LOG $s 2>&1 | tail -${ZEILEN:-12}; done; true
