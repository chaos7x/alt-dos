#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# grund.py : Anmeldung beim Wirt, Uhr, Neustart, Ausschalten (etwa 1 Minute)
import datetime as D, re, subprocess, sys, time
sys.path.insert(0, sys.path[0])
from vm import *
now = D.datetime.now(D.timezone.utc).replace(tzinfo=None)
# Uhr der VM: Ortszeit (Mitteleuropa, Winter) plus 17 Minuten Fehler
v = VM('grund', an, rtc=(now + D.timedelta(minutes=77)).strftime('%Y-%m-%dT%H:%M:%S'))


def stempel(f):
    v.tipp('echo x>c:\\o\\' + f)
    time.sleep(1)
    t = D.datetime.now(D.timezone.utc).replace(tzinfo=None)
    for i in range(12):                 # der Cache schreibt verzoegert
        time.sleep(1)
        o = subprocess.run(['mdir', '-a', '-i', v.I, '::/O/' + f], env=ENV, stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL).stdout.decode()
        if ' 2 20' in o:
            break
    m = re.search(r'(\d{4}-\d\d-\d\d) +(\d+:\d\d)', o)
    return (D.datetime.strptime(' '.join(m.groups()), '%Y-%m-%d %H:%M') - t).total_seconds() / 60 if m else o


v.soll('Kanal toolbox', v.wart('OK ATR toolbox\n', 40))
v.soll('Kanal toolbox-dnd', v.wart('OK ATR toolbox-dnd', 5))
v.frage('toolbox', 'Capabilities_Register')
v.frage('toolbox-dnd', 'Capabilities_Register')
time.sleep(2)
for t in ('unified_loop toolbox\n', 'unified_loop toolbox-dnd', 'tools.capability.statechange', 'softpowerop_retry',
          'tools.set.versiontype 2147483647 4', 'resolution_set 1', 'copypaste_version 4'):
    v.soll(t.strip(), t in v.log())
b = v.bins()
v.soll('Ping der Zwischenablage', b and b[0][0][0] == 1 and b[0][0][5:8] == (4, 0, 0x15), b[:1])
s = stempel('A')
v.soll('Uhr beim Start (UTC + 60 min)', isinstance(s, float) and 57 < s < 61.5, s)
open(v.w + '/timeoff', 'w').write('-10800')
v.soll('Set_Option', v.frage('toolbox', 'Set_Option synctime 1') and v.wart('TCLO toolbox OK \n', 3))
v.frage('toolbox', 'Time_Synchronize 1')
time.sleep(3)
s = stempel('B')
v.soll('Uhr drei Stunden zurueck', isinstance(s, float) and -123 < s < -118.5, s)
open(v.w + '/timeoff', 'w').write('86400')
v.frage('toolbox', 'OS_Resume')
v.soll('Aufwachen bestaetigt', v.wart('statechange.status 1 4', 8))
s = stempel('C')
v.soll('Uhr nach dem Aufwachen', isinstance(s, float) and 1497 < s < 1501.5, s)
v.frage('toolbox', 'unbekannt 1')
v.soll('unbekannter Befehl', v.wart('TCLO toolbox ERROR Unknown Command', 3))
open(v.w + '/checkpoint', 'w').write('2')
time.sleep(1.5)
n = len(v.log())
v.soll('nach Schnappschuss', v.frage('toolbox', 'ping') and v.wart('OK', 3, n))
v.bild('vor')
v.soll('toolbox lebt', v.frage('toolbox', 'ping'))
n = len(v.log())
v.frage('toolbox', 'OS_Reboot')
v.soll('Neustart bestaetigt', v.wart('statechange.status 1 2', 5, n))
v.soll('neu gestartet', v.wart('OK ATR toolbox\n', 50, n))
n = len(v.log())
v.frage('toolbox', 'OS_Halt')
v.soll('Ausschalten bestaetigt', v.wart('statechange.status 1 1', 5, n))
for i in range(150):
    if v.q.poll() is not None:
        break
    time.sleep(.1)
else:
    v.bild('aus')
v.soll('VM ist aus', v.q.poll() is not None)
r = subprocess.run('dd if=%s of=%s/p.img bs=512 skip=63 status=none; fsck.fat -n %s/p.img' % (v.hd, v.d, v.d),
                   shell=True, stdout=subprocess.PIPE)
v.soll('Dateisystem sauber', r.returncode == 0, r.stdout.decode()[-200:] if r.returncode else '')
v.ende()
