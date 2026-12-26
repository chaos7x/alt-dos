#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bedient die Befehlszeile in QEMU ueber die Tastatur (sendkey) und prueft die
Antworten, samt einer Platte mit zwei defekten Sektoren.

  shelltest.py bauverzeichnis plattenverzeichnis [qemu-Schalter]"""
import os, re, shutil, socket, subprocess, sys, tempfile, time

bau, platten = sys.argv[1:3]
T = tempfile.mkdtemp()
log, mon = T + '/log', T + '/mon'
# Taste je Zeichen, QEMU nennt US-Namen
M = {' ': 'spc', '.': 'dot', ':': 'shift-dot', '\\': 'alt_r-minus',
     '/': 'shift-7', 'z': 'y', 'y': 'z', 'ö': 'semicolon', 'ä': 'apostrophe',
     'ü': 'bracket_left', 'ß': 'minus'}

# defekt: Seite 1 von PTEST.ELF und die Mitte von "mittel ..." auf C:
d0 = open(platten + '/d0.img', 'rb').read()
elf = open(bau + '/ptest.elf', 'rb').read()
defekt = [d0.index(elf[4096:4608]) // 512]
liste = open(platten + '/mittel.bin', 'rb').read()
defekt.append(d0.index(liste[30208:30720]) // 512)
shutil.copy(platten + '/d0.img', T + '/d0.img')
drive = ('if=ide,index=0,driver=raw,file.driver=blkdebug,file.image.driver=file,'
         f'file.image.filename={T}/d0.img')
for i, s in enumerate(defekt):
    drive += (f',file.inject-error.{i}.event=read_aio'
              f',file.inject-error.{i}.sector={s}')
q = subprocess.Popen(
    ['qemu-system-i386', '-display', 'none', '-net', 'none', '-no-reboot',
     '-debugcon', 'file:' + log, '-monitor', f'unix:{mon},server,nowait',
     '-boot', 'a',
     '-drive', f'file={bau}/atdos7-fd.img,if=floppy,format=raw,snapshot=on',
     '-drive', drive,
     '-drive', f'file={platten}/d1.img,index=1,format=raw,snapshot=on',
     *sys.argv[3:]], stderr=subprocess.DEVNULL)
bad = 0
at = 0


def text():
    try:
        return open(log, 'rb').read().decode('cp437')
    except FileNotFoundError:
        return ''


def wait(want, what, sek=20):
    """Ausgabe seit der letzten Pruefung, bis want kommt"""
    global at, bad
    for _ in range(sek * 20):
        m = re.search(want, text()[at:])
        if m:
            at += m.end()
            return m
        time.sleep(.05)
    print(f'  FEHLER {what}: "{want}" fehlt in\n{text()[at:]}')
    bad += 1


def keys(*names):
    for k in names:
        s.sendall(f'sendkey {k} 20\n'.encode())
        time.sleep(.04)


def cmd(line, want, what=None):
    for c in line:
        up = c.isupper()
        c = c.lower()
        keys(('shift-' if up else '') + M.get(c, c))
    keys('ret')
    return wait(want, what or line)


wait(r'>', 'Start')
s = socket.socket(socket.AF_UNIX)
s.connect(mon)
cmd('VOL', r'C: +63 MB  FAT .*\n.*D: .*FAT12\n.*E: .*FAT32\n.*F: .*FAT16\n[^>]*>')
cmd('cd e:\\ünter ordner/zwei', r'E:\\ünter ordner\\zwei>')
cmd('dir', r'700  Größe .uro.txt\n +1 Dateien[^>]*>')
cmd('cd ..', r'E:\\ünter ordner>')
cmd('d:', r'D:\\>')
cmd('cd g1.bin', r'kein Verzeichnis[^>]*>')
cmd('type nichts', r'Nicht gefunden[^>]*>')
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
# defekte Sektoren
for c in 'type c:\\mittel mit langem namen.dat':
    keys(M.get(c, c))
keys('ret')
seite = 0
for _ in range(400):                    # blaettern, bis die Stelle kommt
    if 'Datenträger nicht lesbar' in text()[at:]:
        break
    if text()[at:].count('-- weiter') > seite:
        seite += 1
        keys('spc')
    time.sleep(.02)
wait(r'Datenträger nicht lesbar', 'defekte Datei')
wait(r'>', 'nach der defekten Datei')
cmd('ptest', r'"ptest.ELF" beendet: Datenträger nicht lesbar[^>]*>',
    'defektes Programm')
ende = cmd('mem', r'(\d+) KB frei[^>]*1 Prozesse[^>]*>')
if frei and ende and int(frei[1]) - int(ende[1]) > 16:
    print(f'  FEHLER Speicher fehlt: {frei[1]} -> {ende[1]} KB')
    bad += 1
keys('ctrl-alt-delete')
for _ in range(60):
    if q.poll() is not None:
        break
    time.sleep(.05)
else:
    print('  FEHLER Strg+Alt+Entf startet nicht neu')
    bad += 1
if q.poll() is None:
    q.kill()
q.wait()
shutil.rmtree(T)
print(f'TEST SHELL: {bad} Fehler, ' + ('FEHLER' if bad else 'OK'))
sys.exit(bad != 0)
