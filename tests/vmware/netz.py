#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# netz.py : Adressen, Rechnername und Systemname beim Wirt (NicInfoV3 im
# XDR-Format), nach dem Freigeben und Erneuern der Adresse; etwa 1 Minute
import socket, struct, time
from vm import *
K = b'SetGuestInfo  10 '


def netz(c):
    c = an(c)
    for t in ('DEVICE=E1000.SYS', 'DEVICE=TCPIP.SYS'):
        if '\n' + t not in c:
            assert 'REM ' + t in c, t
            c = c.replace('REM ' + t, t, 1)
    return c


def karten(v):
    """letzte Meldung zerlegen -> [(mac, [(adresse, laenge, herkunft)])]"""
    r = None
    for f in sorted(os.listdir(v.w)):
        if f.startswith('nic.') and not f.endswith('.neu'):
            b = open(v.w + '/' + f, 'rb').read()
            if b.startswith(K):
                r = b[len(K):]
    if r is None:
        return None
    pos = 0

    def u():
        nonlocal pos
        pos += 4
        return struct.unpack('>I', r[pos - 4:pos])[0]

    def b():
        nonlocal pos
        n = u()
        x = r[pos:pos + n]
        pos += n + (-n & 3)
        return x
    assert u() == 3 and u() == 1
    k = []
    for i in range(u()):
        mac = b().decode()
        a = []
        for j in range(u()):
            art, x, n = u(), b(), u()
            assert len(x) == {1: 4, 2: 16}[art]
            assert u() == 1
            h = u()
            assert u() == 1 and u() == 1
            a.append((socket.inet_ntop(socket.AF_INET if art == 1 else socket.AF_INET6, x), n, h))
        assert [u() for j in range(4)] == [0] * 4
        k.append((mac, a))
    assert [u() for j in range(5)] == [0] * 5 and pos == len(r), (pos, len(r))
    return k


v = VM('netz', netz, args=('-netdev', 'user,id=n,ipv4=on,ipv6=on', '-device', 'e1000,netdev=n,mac=52:54:00:12:34:56'))
assert v.wart('OK ATR toolbox\n', 40)
v.frage('toolbox', 'Capabilities_Register')
v.soll('Systemname', v.wart('RPCI SetGuestInfo  5 AT-DOS 6.', 12) and v.wart('SetGuestInfo  6 dos', 2))
v.soll('guestinfo.ip', v.wart('info-set guestinfo.ip 10.0.2.15', 15))
time.sleep(12)
k = karten(v)
v.soll('IPv4 und IPv6', k and len(k) == 1 and k[0][0] == '52:54:00:12:34:56' and
       ('10.0.2.15', 24, 4) in k[0][1] and any(a.startswith('fe80:') for a, n, h in k[0][1]), k)
n = v.log().count('SetGuestInfo')
time.sleep(6)
v.soll('ohne Aenderung still', v.log().count('SetGuestInfo') == n)
v.frage('toolbox', 'Set_Option broadcastIP 1')
v.soll('auf Verlangen noch einmal', v.wart('info-set guestinfo.ip 10.0.2.15', 8, len(v.log())))
v.tipp('ipconfig /release')
time.sleep(7)
k = karten(v)
v.soll('Adresse freigegeben', k and all(a != '10.0.2.15' for a, n, h in k[0][1]), k)
l = len(v.log())
v.tipp('ipconfig /renew')
v.soll('Adresse wieder da', v.wart('info-set guestinfo.ip 10.0.2.15', 12, l))
print([z for z in v.log().splitlines() if 'SetGuestInfo  1 ' in z][:1])
v.ende()
