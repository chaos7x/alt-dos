#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# agent.py utc|lokal|falsch|tz|modern : Gastagent QEMUGA.EXE gegen einen
# "Wirt" mit den Nachrichten von Proxmox (qemu-server QMPClient, Agent.pm),
# je Lauf unter einer Minute, braucht build/atdos-hd.img
# utc     Uhr der VM in UTC (Vorgabe von Proxmox fuer "Other")
# lokal   Uhr der VM in Ortszeit, VM 15 s angehalten
# falsch  Uhr der VM um Jahre verstellt
# tz      SET TZ=EST5EDT,... in der CONFIG.SYS
# modern  Geraet nur mit der Schnittstelle von VirtIO 1.0
import json, os, random, re, socket, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../vmware'))
ZONE = 'EST5EDT,M3.2.0,M11.1.0' if sys.argv[1] == 'tz' else 'CET-1CEST,M3.5.0,M10.5.0/3'
os.environ['TZ'] = ZONE
time.tzset()
from vm import *
A = sys.argv[1]
SO = '/tmp/qga.%d' % os.getpid()


class Wirt:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(SO)

    def zeile(self, t):
        self.s.settimeout(t)
        b = b''
        while not b.endswith(b'\n'):
            x = self.s.recv(4096)
            if not x:
                raise OSError('zu')
            b += x
        return b

    def ruf(self, cmd, t=5, **a):
        """wie Proxmox: FFh + guest-sync-delimited, dann der Befehl"""
        i = random.randrange(1 << 31)
        self.s.sendall(b'\xff' + json.dumps({'execute': 'guest-sync-delimited', 'arguments': {'id': i}}).encode() + b'\n')
        b = self.zeile(t)
        while b'\xff' not in b or json.loads(b.split(b'\xff')[-1].decode()) != {'return': i}:
            b = self.zeile(t)
        q = {'execute': cmd}
        if a:
            q['arguments'] = a
        self.s.sendall(json.dumps(q).encode() + b'\n')
        if cmd == 'guest-shutdown':
            return None
        return json.loads(self.zeile(t).decode('ascii'))


def conf(c):
    for z in ('DEVICE=VIOSER.SYS', 'RUN=QEMUGA.EXE', 'DEVICE=RTL8139.SYS', 'DEVICE=TCPIP.SYS'):
        assert 'REM ' + z in c, z
        c = c.replace('REM ' + z, z, 1)
    return 'SET TZ=%s\r\n' % ZONE + c if A == 'tz' else c


def rtc():
    """Uhr der VM, unabhaengig vom Agenten"""
    try:
        v.c.settimeout(.3)
        while v.c.recv(65536):
            pass
    except OSError:
        pass
    v.c.settimeout(None)
    v.mon('qom-get /machine rtc-time', .3)
    d = {k: int(w) for k, w in re.findall(r'"(tm_\w+)": (-?\d+)', v.c.recv(65536).decode('latin-1'))}
    return '%04d-%02d-%02d %02d:%02d:%02d' % (d['tm_year'] + 1900, d['tm_mon'] + 1, d['tm_mday'],
                                              d['tm_hour'], d['tm_min'], d['tm_sec'])


def nah(a, t):
    return abs(time.mktime(time.strptime(a, '%Y-%m-%d %H:%M:%S')) - t) <= 3     # Uhr in ganzen Sekunden, Abfrage dauert 0,3 s


v = VM('qga', conf, vga='std', rtc={'utc': 'utc', 'falsch': '2024-05-06T07:08:09'}.get(A, 'localtime'), args=(
    '-device', 'virtio-serial-pci,id=qga0' + (',disable-legacy=on,disable-modern=off' if A == 'modern' else ''),
    '-chardev', 'socket,path=%s,server=on,wait=off,id=c0' % SO,
    '-device', 'virtserialport,bus=qga0.0,chardev=c0,name=org.qemu.guest_agent.0',
    '-nic', 'user,model=rtl8139'))
w = Wirt()
for n in range(40):
    try:
        w.ruf('guest-ping', 1)
        break
    except OSError:
        pass
else:
    v.soll('Agent antwortet', False)
    v.bild('aus')
    v.ende()
info = w.ruf('guest-info')['return']
namen = [c['name'] for c in info['supported_commands']]
v.soll('guest-info', len(namen) > 15 and not [n for n in namen if 'exec' in n or 'file' in n], len(namen))
for n in namen:
    if n not in ('guest-shutdown', 'guest-set-time', 'guest-sync', 'guest-sync-delimited'):
        r = w.ruf(n, 10)
        v.soll(n, 'return' in r, json.dumps(r['return'])[:200] if 'return' in r else r)
fs = w.ruf('guest-get-fsinfo')['return']
v.soll('Laufwerk C:', fs[0]['mountpoint'] == 'C:\\' and 0 < fs[0]['used-bytes'] < fs[0]['total-bytes'] <= os.path.getsize(v.hd))
v.soll('guest-exec abgelehnt', w.ruf('guest-exec', path='X')['error']['class'] == 'CommandNotFound')

for n in range(20):
    n = w.ruf('guest-network-get-interfaces')['return'][1:]
    if n and n[0]['ip-addresses']:
        break
    time.sleep(.5)
v.soll('IP-Adresse', n and n[0]['ip-addresses'][0]['ip-address'] == '10.0.2.15', json.dumps(n)[:260])

vor = rtc()
if A == 'lokal':
    v.mon('stop')
    time.sleep(15)
    v.mon('cont')
    v.soll('Uhr nach Pause auch ohne Befehl richtig', nah(rtc(), time.time()), rtc())
r = w.ruf('guest-set-time', time=int(time.time()) * 1000000000)
v.soll('guest-set-time', r == {'return': {}}, '%s -> %s' % (vor, rtc()))
v.soll('Uhr der VM = Ortszeit', nah(rtc(), time.time()), time.strftime('%H:%M:%S'))
r = w.ruf('guest-get-time')['return']
v.soll('guest-get-time', abs(r / 1e9 - time.time()) <= 3, r / 1e9 - time.time())
r = w.ruf('guest-get-timezone')['return']
v.soll('guest-get-timezone', r['offset'] == time.localtime().tm_gmtoff, r)
for n in range(40):                 # darf nichts verstellen
    r = w.ruf('guest-set-time', time=int(time.time()) * 1000000000)
    u, t = rtc(), time.time()
    if r != {'return': {}} or not nah(u, t):
        break
    time.sleep(.13)
else:
    u = ''
v.soll('40 Mal hintereinander: nichts verstellt', not u, '%s %s %.2f' % (r, u, t) if u else '')
v.soll('ohne Zeit', w.ruf('guest-set-time') == {'return': {}})
for x in (-1, 5, 99999999999999999999):
    v.soll('falsche Zeit %d' % x, 'error' in w.ruf('guest-set-time', time=x) and nah(rtc(), time.time()))

# vor einer Sicherung: das Geschriebene muss auf der Platte stehen
K.update({'%': 'shift-5', '(': 'shift-8', ')': 'shift-9'})
v.tipp('for %i in (1 2 3 4 5 6) do type c:\\dos\\config.txt >> c:\\o\\x.txt')
time.sleep(.5)
r = w.ruf('guest-fsfreeze-freeze', 30)
v.mon('stop', .3)
x, y = v.get('O/X.TXT'), v.get('DOS/CONFIG.TXT')
v.mon('cont')
v.soll('guest-fsfreeze-freeze: alles auf der Platte', r == {'return': 0} and len(y) > 5000 and x == y * 6, '%d %d' % (len(x), len(y)))
w.ruf('guest-fsfreeze-thaw')

w.ruf('guest-shutdown', mode='powerdown')
for i in range(200):
    if v.q.poll() is not None:
        break
    time.sleep(.1)
v.soll('guest-shutdown', v.q.poll() == 0, '%.1f s' % (i / 10))
r = subprocess.run('dd if=%s bs=512 skip=63 of=%s/p status=none conv=sparse; fsck.fat -n %s/p' % (v.hd, v.d, v.d),
                   shell=True, stdout=subprocess.PIPE).stdout.decode()
v.soll('Dateisystem danach sauber', 'dirty' not in r.lower() and ' files, ' in r, r if 'irty' in r else '')
v.ende()
