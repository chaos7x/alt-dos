#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Medien-Bibliothek in QEMU: medlibtest.py BUILD CODVERZEICHNIS [-nur=T1,T2] [-uefi]
[weitere QEMU-Schalter]

MEDTEST (tests/codec/medtest.c) spielt Filme und Musik ab, die ffmpeg hier erzeugt:
jedes Bild muss auf jedem Weg gleich aussehen, Spruenge und Ende stimmen. Aufgenommen
wird, was die Soundkarte ausgibt. CODVERZEICHNIS: wo codec/build.sh seine Bloecke
ablegt (build/codec); die grossen kommen aus codec/av und codec/avv."""
import glob, os, re, shutil, subprocess, sys, tempfile
import numpy as np
from qemutty import Maschine, anzeigen

build, cods, *opt = sys.argv[1:]
nur = None
for x in opt[:]:
    if x.startswith('-nur='):
        nur = x[5:].split(',')
        opt.remove(x)
T = tempfile.mkdtemp()
B = ['-f', 'lavfi', '-i', 'testsrc2=s=320x240:r=25:d=10']
HD = ['-f', 'lavfi', '-i', 'testsrc2=s=1280x720:r=25:d=10']
A = ['-f', 'lavfi', '-i', 'sine=440:d=10:r=44100:b=0', '-ac', '2']
FILME = {                                       # Name: Eingabe, Ausgabe, Bild, Ton
    'T1.MPG': (B + A, '-c:v mpeg1video -b:v 1M -c:a mp2 -b:a 128k -f mpeg', 'mpg1'),
    'T2.AVI': (B + A, '-c:v msmpeg4 -b:v 900k -c:a libmp3lame -b:a 128k -f avi', 'div3'),
    'T3.AVI': (B + A, '-c:v cinepak -c:a pcm_s16le -f avi', 'cvid'),
    'T4.MP4': (B + A, '-c:v mpeg4 -b:v 900k -c:a aac -f mp4', 'mp4v'),
    'T5.MKV': (B + A, '-c:v libvpx -b:v 900k -c:a libvorbis -f matroska', 'vp8'),
    'T6.TS': (HD + A, '-c:v mpeg2video -b:v 6M -g 12 -bf 2 -c:a mp2 -f mpegts', 'mpg2'),
    'T7.FLA': (A, '-c:a flac -f flac', ''),
    'T8.MP3': (A, '-c:a libmp3lame -f mp3', ''),
    'T9.MKV': (B + A, '-c:v libvpx-vp9 -cpu-used 8 -b:v 900k -c:a libopus -f matroska', 'vp9'),
}
if nur:
    FILME = {n: f for n, f in FILME.items() if n[:2] in nur}
ps = [subprocess.Popen(['ffmpeg', '-v', 'error', '-y', *e, '-shortest', *a.split(), f'{T}/{n}'])
      for n, (e, a, _) in FILME.items()]
if any([p.wait() for p in ps]):
    sys.exit('ffmpeg geht nicht')
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
hd = T + '/hd.img'
shutil.copy(build + '/atdos7-hd.img', hd)
for f in glob.glob(cods + '/*.cod') + glob.glob('../codec/av*/*.COD'):
    subprocess.run(['mcopy', '-D', 'o', '-i', hd + '@@32256', f,
                    '::DOS/SYSTEM/' + os.path.basename(f).upper()], check=True, env=env)
subprocess.run(['mcopy', '-i', hd + '@@32256', *(f'{T}/{n}' for n in FILME), '::'],
               check=True, env=env)
subprocess.run(['mcopy', '-i', hd + '@@32256', build + '/medtest.elf', '::MEDTEST.EXE'],
               check=True, env=env)
m = Maschine()
rec = T + '/rec.wav'
if not any(x == '-m' for x in opt):
    opt += ['-m', '128']
m.start('-drive', f'file={hd},format=raw,if=ide', '-audiodev', f'wav,id=a,path={rec}',
        '-device', 'ES1370,audiodev=a', *opt)
for n in FILME:
    ab = m.at
    m.cmd('C:\\MEDTEST C:\\' + n + ' 3', r'Fehler: 0', n, 90)
    print(anzeigen(m.text())[ab:m.at])
if 'T8.MP3' in FILME:
    m.cmd('PLAY /T C:\\T8.MP3', r'mp3, 128 kbit/s, 44\.?100 Hz, stereo(.|\n)*s Ton, Rechenzeit .* 0 Fehler', 'PLAY /T', 60)
    m.cmd('PLAY C:\\T8.MP3', r'mp3, 128 kbit/s(.|\n)*\n[A-Z]:\\>$', 'PLAY', 40)
    m.cmd('CODECS', r'MP3\.COD', 'CODECS', 20)
m.keys('ctrl-alt-delete')
m.aus([hd])
d = np.fromfile(rec, '<i2', offset=44)[::2].astype(float)
sek = np.count_nonzero(np.abs(d) > 100) / 44100
hz = np.argmax(np.abs(np.fft.rfft(d))) * 44100 / len(d)
print(f'Ton: {sek:.0f} s hoerbar, {hz:.0f} Hz')
if sek < 4 * len(FILME) or abs(hz - 440) > 3:
    m.fehler('Ton in der Aufnahme')
sys.exit(m.ende('Medien-Bibliothek'))
