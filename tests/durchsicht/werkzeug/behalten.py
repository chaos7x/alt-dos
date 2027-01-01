#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""behalten.py cd|sys [BAUM] : bleiben eigene Einstellungen beim Aktualisieren?

cd:  Setup-CD ueber eine Installation mit eigenen Dateien, daneben alte, aber
     unveraenderte Fassungen (die muessen neu werden) - zwei Laeufe zugleich
sys: SYS C: D: /A auf eine zweite Platte mit denselben Dateien"""
import os, re, subprocess, sys, threading, time
T = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, T + '/../../vmware')
import vm
if len(sys.argv) > 2:
    vm.BAUM = os.path.abspath(sys.argv[2])
Q = T + '/../../..'
S, M = 'DOS/SYSTEM/', 'DOS/MDOS/'
SRC = {S + 'FIREWALL.INI': 'FIREWALL.INI', S + 'HOSTS': 'HOSTS',
       M + 'CONFIG.SYS': 'atdoscm/CONFIG.SYS', M + 'CONFIG.WIN': 'atdoscm/CONFIG.WIN',
       M + 'DOSBOX.INI': 'freedos/DOSBOX.INI', 'DOS/LINUX.MAC': 'LINUX.MAC'}
NEU = {M + 'DOSBOX.INI': M + 'DOSBOX.NEW', 'DOS/LINUX.MAC': 'DOS/LINUX.NEW'}
ROH = {f: open(Q + '/' + q, 'rb').read() for f, q in SRC.items()}
EIGEN = {f: b + b'REM eigen\r\n' for f, b in ROH.items()}
EIGEN[S + 'FIREWALL.INI'] = ROH[S + 'FIREWALL.INI'] + b'ALLOW SSHD.EXE TCP 22 FROM LOCAL\r\n'


def pruefe(v, get, name, eigen):
    for f in SRC:
        b = get(f)
        v.soll(name + ' ' + f, b == (EIGEN if eigen else ROH)[f], len(b))
        if f in NEU:
            n = get(NEU[f])
            v.soll(name + ' ' + NEU[f], n == (ROH[f] if eigen else b''), len(n))


def alt(f):
    """eine aeltere, unveraenderte Fassung aus der Historie, sonst die heutige"""
    g = lambda *a: subprocess.run(['git', '-C', Q, *a], stdout=subprocess.PIPE).stdout
    for c in g('log', '--format=%H', '--', SRC[f]).decode().split()[1:]:
        b = g('show', c + ':' + SRC[f])
        if b and b != ROH[f]:
            return b
    return ROH[f]


def cd(eigen):
    v = vm.VM('behalten', vga='std', qemu='qemu-system-i386', boot='d',
              args=('-cdrom', vm.BAUM + '/build/atdos-cd.iso'))
    for f in SRC:                       # die CD startet erst nach 5 s
        v.put(f, EIGEN[f] if eigen else alt(f))
    v.key(*['ret'] * 6)
    time.sleep(14)
    for w in (2.5, 2.5, 5):
        v.key('ret')
        time.sleep(w)
    v.bild('bereit')
    v.key('ret')
    time.sleep(22)
    v.bild('ende')
    v.q.kill()
    pruefe(v, v.get, 'cd eigen' if eigen else 'cd alt  ', eigen)
    print(v.d, flush=True)
    return v.fehler


if sys.argv[1] == 'cd':
    r = [1, 1]
    t = [threading.Thread(target=lambda i=i: r.__setitem__(i, cd(i))) for i in (0, 1)]
    [x.start() for x in t]
    [x.join() for x in t]
    print('alles ok' if not any(r) else 'FEHLER')
    sys.exit(any(r))
import tempfile
d = tempfile.mktemp(suffix='.img')
subprocess.run(['cp', '--sparse=always', vm.BAUM + '/build/atdos-hd.img', d], check=True)
for f in SRC:
    subprocess.run(['mcopy', '-o', '-i', d + '@@32256', '-', '::/' + f], env=vm.ENV, input=EIGEN[f], check=True)
v = vm.VM('behalten', vga='std', qemu='qemu-system-i386',
          args=('-drive', 'file=%s,format=raw,if=ide,index=1,cache=unsafe' % d))
time.sleep(12)
v.tipp('sys c: d: /a')
time.sleep(20)
v.bild('sys')
v.q.kill()
pruefe(v, lambda f: subprocess.run(['mcopy', '-i', d + '@@32256', '::/' + f, '-'], env=vm.ENV,
                                   stdout=subprocess.PIPE).stdout, 'sys', 1)
os.remove(d)
v.ende()
