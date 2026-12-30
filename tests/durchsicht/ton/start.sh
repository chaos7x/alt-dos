# SPDX-License-Identifier: GPL-2.0-or-later
# start.sh NAME qemu TREIBER.SYS QEMU-ARGUMENTE...   (Karte an audiodev=a)
# start.sh NAME box  TREIBER.SYS KARTE [MASCHINE.cfg] (KARTE = sndcard in 86Box)
# Spielt A.WAV bis E.WAV (fuenf Formate), nimmt mit aufn.c in fuenf Formaten
# auf und nennt die gehoerten Toene. Soll: 440, 1000/1500, 700, 600/900,
# 500/800 Hz, je 2 s; Aufnahme 600/900 Hz (mono beide). Braucht pulseaudio,
# numpy, fuer aufn.c Open Watcom. ZEILE = weitere Befehle, OFF = Treiber aus
# (Vorgabe SB16.SYS), OPT = Schalter des Treibers.
. "$(dirname "$0")/../umgebung.sh"; N=$1; A=$2; TR=$3; shift 3
export XDG_RUNTIME_DIR=$W/pulse; mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
[ -f E.WAV ] || python3 "$T/mkwav.py"
[ -f aufn.exe ] && [ aufn.exe -nt "$T/aufn.c" ] || bash "$D/sdkprog.sh" "$T/aufn.c" || exit 1
( flock 9; pactl info >/dev/null 2>&1 || { rm -rf "$XDG_RUNTIME_DIR/pulse"; pulseaudio -n --daemonize=yes --exit-idle-time=-1 -L module-native-protocol-unix -L "module-null-sink sink_name=quelle rate=48000" 9>&-
  sleep 1; python3 - <<X
import wave; r=wave.open('D.WAV'); w=wave.open('dauer.wav','wb'); w.setparams(r.getparams()); d=r.readframes(96000)
for i in range(900): w.writeframes(d)
X
  }
  # der Pruefton laeuft eine halbe Stunde; zu Ende -> von vorn
  pgrep -f 'paplay -d quelle' >/dev/null || { nohup paplay -d quelle dauer.wav >/dev/null 2>&1 9>&- & sleep 1; } ) 9> sperre
S=aus_$N; pactl list short sinks | grep -q "	$S	" || pactl load-module module-null-sink sink_name=$S rate=48000 >/dev/null
parec -d $S.monitor --format=s16le --rate=48000 --channels=2 --file-format=wav $N.wav & PR=$!
P=$([ $A = box ] && echo 'C:\DOS\SYSTEM' || echo C:)
{ [ $A = box ] || echo 'MD C:\OUT'; printf 'DEVLOAD /L > C:\\OUT\\DEV.TXT\nMIXER > C:\\OUT\\MIX.TXT\nMIXER MASTER 60 >> C:\\OUT\\MIX.TXT\nMIXER WAVE 80 >> C:\\OUT\\MIX.TXT\nMIXER MASTER 90\nMIXER WAVE 90\nMIXER FM 90\n'
  for i in A B C D E; do echo "PLAY /Q $P\\$i.WAV >> C:\\OUT\\PLAY.TXT"; done; echo "$ZEILE"; echo "$P\\AUFN.EXE > C:\\OUT\\AUFN.TXT"; [ $A = box ] || echo 'COPY C:\OUT\*.* C:\O > NUL'; } > $N.txt
export PULSE_SINK=$S PULSE_SOURCE=quelle.monitor ALSOFT_DRIVERS=pulse OFF=${OFF-$([ $TR = SB16.SYS ] || echo SB16.SYS)} ON=$TR
if [ $A = box ]; then
  printf '[Sound]\nsndcard = %s\nsound_input_enabled = 1\n%s\n' "$1" "$KARTE" > $N.cfg
  mkdir -p "$DURCHSICHT/box"; CFG2=$W/$N.cfg PUT="$(echo $W/{A,B,C,D,E}.WAV $W/aufn.exe $MEHR)" bash "$D/box/lauf.sh" ton_$N ${ANZEIGE:-7} ${2:-p3.cfg} $W/$N.txt 200 > $N.log 2>&1; O=$DURCHSICHT/box/r_ton_$N
else
  CFG=${CFG-"s/^DEVICE=SB16.SYS/REM &/;s/^REM DEVICE=$TR/DEVICE=$TR/"} PUT="$(echo {A,B,C,D,E}.WAV aufn.exe)" bash "$D/ft.sh" $N $BAUM/build/atdos-hd.img $N.txt 60 -audiodev pa,id=a,out.name=$S,in.name=quelle.monitor "$@" > $N.log 2>&1; O=r_$N
fi
sleep 1; kill $PR; O=$O/o
echo "=== $N"; zeig $O/DEV.TXT | grep -i -A1 "${TR:-SB16.SYS}"; zeig $O/MIX.TXT; zeig $O/PLAY.TXT; zeig $O/AUFN.TXT
echo "Wiedergabe:"; python3 "$T/ana.py" $N.wav; echo "Aufnahme:"; for i in 1 2 3 4 5; do python3 "$T/ana.py" $O/R$i.WAV; done
