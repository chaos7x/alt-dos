# SPDX-License-Identifier: GPL-2.0-or-later
# os2.sh NAME [TEIL...] : OS/2-1.x-Schicht: OS2DUR (tests/os2/os2dur.c) mit
# fast voller Diskette, CD und Maus, danach die uebrigen Pruefprogramme.
# TEIL: dur (Vorgabe), wett (3000 Threads), maus, alt (OS2TEST, CLIBTEST, OS2THR, OS2NEU, OS2RACE)
. "$(dirname "$0")/../umgebung.sh"; v=${1:-neu}; shift; [ $# = 0 ] && set -- dur wett maus alt
S=$(mktemp -d "$PWD/o_$v.XXXX"); ln -sfn "$S" "o_$v"; P=$S/hd.img@@32256
export WATCOM=${WATCOM:-$HOME/watcom}; export INCLUDE=$WATCOM/h PATH=$WATCOM/binl64:$PATH
(cd "$S" && wcl -q -s -bt=os2 -l=os2 -i="$WATCOM/h/os21x" -fe=os2dur.exe "$QUELL/tests/os2/os2dur.c") || exit 1
# Diskette: 1,44 MB, davon rund 100 KB frei; CD: 3 MB
mformat -C -f 1440 -i "$S/a.img" ::; head -c 1350000 /dev/zero > "$S/voll"; mcopy -i "$S/a.img" "$S/voll" ::
mkdir "$S/cd"; head -c 3000000 /dev/urandom > "$S/cd/GROSS.BIN"; genisoimage -quiet -V CDTEST -o "$S/cd.iso" "$S/cd"
kb=$(($(isoinfo -d -i "$S/cd.iso" | sed -n 's/^Volume size is: //p') * 2))
lauf() {        # lauf TEIL SEKUNDEN BEFEHL...
    t=$1; m=$2; shift 2; cp --sparse=always "$BAUM/build/atdos-hd.img" "$S/hd.img"
    mcopy -o -i "$P" "$S/os2dur.exe" ::DEMO/OS2DUR.EXE; echo x > "$S/x"; mcopy -i "$P" "$S/x" "::LANGER DATEINAME.TEXT"
    mmd -i "$P" ::O
    { echo '@ECHO OFF'; echo 'CD \DEMO'; echo "SET CDKB=$kb"; printf '%b\n' "$@"; echo 'ECHO x > C:\O\FERTIG'; echo 'SHUTDOWN /NOW'; } |
        sed 's/$/\r/' > "$S/a.cmd"; mcopy -o -i "$P" "$S/a.cmd" ::AUTOEXEC.CMD
    timeout "$m" qemu-system-i386 -m 16 -drive "file=$S/hd.img,format=raw,if=ide,cache=unsafe" -fda "$S/a.img" \
        -cdrom "$S/cd.iso" -boot c -M pc,vmport=off -display none -monitor "unix:$S/mon,server,nowait" -no-reboot > "$S/q.txt" 2>&1 &
    Q=$!
    while kill -0 $Q 2>/dev/null; do
        sleep 2; mdir -b -i "$P" ::O/FERTIG 2>/dev/null | grep -q FERTIG && break
        [ "$t" = maus ] && python3 -I - "$S/mon" 2>/dev/null <<'PY'
import socket,sys,time
s=socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])
def k(z): s.sendall(z.encode()+b'\n'); time.sleep(.05)
for i in range(3): k('mouse_move 20 12')
time.sleep(.3); k('mouse_button 1'); k('mouse_move 30 20'); k('mouse_button 0'); k('mouse_move -30 -20')
PY
    done
    sleep 1; kill $Q 2>/dev/null; wait $Q 2>/dev/null
    rm -rf "$S/$t"; mkdir "$S/$t"; mcopy -n -i "$P" "::O/*" "$S/$t/" 2>/dev/null
}
for x; do case $x in
    dur)  lauf dur 120 'OS2DUR > C:\\O\\DUR' ;;
    wett) lauf wett 150 'OS2DUR T > C:\\O\\WETT' ;;
    maus) lauf maus 60 'OS2DUR M > C:\\O\\MAUS' ;;
    alt)  lauf alt 200 'OS2TEST > C:\\O\\TEST' 'CLIBTEST > C:\\O\\CLIB' 'OS2THR > C:\\O\\THR' 'OS2NEU > C:\\O\\NEU' 'OS2RACE > C:\\O\\RACE' 'NBOS2 > C:\\O\\NB' ;;
esac
echo "=== $v $x: $([ -e "$S/$x/FERTIG" ] && echo fertig || echo NICHT FERTIG)"
for f in "$S/$x"/*; do [ "${f##*/}" = FERTIG ] || { echo "-- ${f##*/}"; if [ "$x" = alt ]; then zeig "$f" | tail -3; else zeig "$f" | grep -v ' ok$'; fi; }; done; done
