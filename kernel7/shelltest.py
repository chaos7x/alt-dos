#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bedient die Befehlszeile in QEMU ueber die Tastatur (sendkey) und prueft die
Antworten, samt einer Platte mit zwei defekten Sektoren.

  shelltest.py bauverzeichnis plattenverzeichnis [qemu-Schalter]"""
import os, shutil, sys, time
from qemutty import M, Maschine, anschluss

bau, platten = sys.argv[1:3]
rest = sys.argv[3:]
ort = anschluss(rest)
v = Maschine()
T, cmd, keys, wait, text = v.T, v.cmd, v.keys, v.wait, v.rest

# defekt: Seite 1 von PTEST.EXE und die Mitte von "mittel ..." auf C:
d0 = open(platten + '/d0.img', 'rb').read()
elf = open(bau + '/ptest.elf', 'rb').read()
defekt = [d0.index(elf[4096:4608]) // 512]
liste = open(platten + '/mittel.bin', 'rb').read()
defekt.append(d0.index(liste[30208:30720]) // 512)
shutil.copy(platten + '/d0.img', T)
shutil.copy(platten + '/d1.img', T)
# ohne CMD.EXE startet die kleine Befehlszeile aus dem Kernelabbild
os.system(f'MTOOLS_SKIP_CHECK=1 mdel -i {T}/d0.img@@32256 ::CMD.EXE')
drive = (ort(0)[0] + ',driver=raw,file.driver=blkdebug,file.image.driver=file,'
         f'file.image.filename={T}/d0.img')
for i, s in enumerate(defekt):
    drive += (f',file.inject-error.{i}.event=read_aio'
              f',file.inject-error.{i}.sector={s}')
v.start('-boot', 'a', '-global', 'isa-fdc.bootindexA=0',
        '-drive', f'file={bau}/atdos7-fd.img,if=floppy,format=raw,snapshot=on',
        '-drive', drive, *ort(0)[1],
        '-drive', f'file={T}/d1.img,format=raw,{ort(1)[0]}', *ort(1)[1], *rest)
cmd('VOL', r'C: +63 MB, +\d+ MB frei  FAT16 .*\n.*D: .*FAT12\n.*E: .*FAT32\n.*F: .*FAT16\n[^>]*>')
cmd('cd e:\\ünter ordner/zwei', r'E:\\ünter ordner\\zwei>')
cmd('dir', r'700  Größe .uro.txt\n +1 Dateien[^>]*>')
cmd('cd ..', r'E:\\ünter ordner>')
cmd('d:', r'D:\\>')
cmd('cd g1.bin', r'kein Verzeichnis[^>]*>')
cmd('type nichts', r'Nicht gefunden[^>]*>')
cmd('hallo größe', r'Argumente: größe[^>]*>')
cmd('hallo eins zwei', r'Argumente: eins zwei[^>]*>')
# Verlauf und Bearbeiten: "hallo eins zwei" zurueckholen, Ende aendern
keys('up', 'backspace', 'backspace', 'backspace', 'backspace', 'home',
     'delete', 'shift-h', 'end')
cmd('drei', r'Argumente: eins drei[^>]*>', 'Verlauf')
cmd('c:gibtesnicht', r'nicht gefunden[^>]*>')
cmd('c:\\g512.bin', r'>')
cmd('c:\\liste.txt', r'kein Programm[^>]*>')
# laufendes Programm abbrechen; beim ersten Mal fuellt es den Cache, danach
# darf kein Speicher mehr fehlen
for _ in range(2):
    cmd('dtest', r'krummen', 'DTEST')
    keys('ctrl-c')
    wait(r'\^C\n[^>]*>', 'Strg+C')
    if not _:
        frei = cmd('mem', r'(\d+) KB frei[^>]*>')
# schreiben
cmd('c:', r'C:\\>')
cmd('md neuer ordner', r'C:\\>')
cmd('md neuer ordner', r'Gibt es schon[^>]*>')
cmd('copy g4097.bin "neuer ordner"', r'Kopiert[^>]*>')
cmd('copy hallo.exe "neuer ordner\\grüße aus c.exe"', r'Kopiert[^>]*>')
cmd('copy hallo.exe "neuer ordner\\g4097.bin"', r'Kopiert[^>]*>')
cmd('cd neuer ordner', r'C:\\neuer ordner>')
cmd('rd c:\\neuer ordner', r'nicht leer[^>]*>')
cmd('c:hallo in eine datei > a.txt', r'>')
cmd('dir >> a.txt', r'ordner>')
cmd('type a.txt', r'Argumente: in eine datei\n[^>]*g4097.bin\n[^>]*grüße aus c.exe\n'
    r'[^>]*a.txt\n +3 Dateien[^>]*>')
cmd('ren a.txt "b c.txt"', r'>')
cmd('ren "b c.txt" ..\\weg.txt', r'>')
cmd('ren c:\\weg.txt d:\\weg.txt', r'innerhalb eines[^>]*>')
cmd('del ..\\weg.txt', r'>')
cmd('type c:\\weg.txt', r'Nicht gefunden[^>]*>')
cmd('copy c:\\gross.bin d:\\eins', r'Kopiert[^>]*>')
cmd('copy c:\\gross.bin d:\\zwei', r'voll[^>]*>')
cmd('type d:\\zwei', r'Nicht gefunden[^>]*>')
cmd('dir', r' 2 Dateien[^>]*>')
frei = cmd('mem', r'(\d+) KB frei[^>]*>')
# defekte Sektoren
for c in 'type c:\\mittel mit langem namen.dat':
    keys(M.get(c, c))
keys('ret')
seite = 0                               # die Zeile wird ueberschrieben: roh zaehlen
for _ in range(400):                    # blaettern, bis die Stelle kommt
    if 'Datenträger nicht lesbar' in text():
        break
    if v.text().count('-- weiter') > seite:
        seite += 1
        keys('spc')
    time.sleep(.02)
wait(r'Datenträger nicht lesbar', 'defekte Datei')
wait(r'>', 'nach der defekten Datei')
cmd('ptest', r'"ptest.EXE" beendet: Datenträger nicht lesbar[^>]*>',
    'defektes Programm')
ende = cmd('mem', r'(\d+) KB frei[^>]*2 Prozesse[^>]*>')
if frei and ende and int(frei[1]) - int(ende[1]) > 16:
    v.fehler(f'Speicher fehlt: {frei[1]} -> {ende[1]} KB')
keys('ctrl-alt-delete')
v.aus([f'{T}/d0.img', f'{T}/d1.img'])
sys.exit(v.ende('SHELL'))
