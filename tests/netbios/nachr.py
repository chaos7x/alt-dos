#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Gegenstelle fuer Mailslots und Kurznachrichten (NET SEND, WinPopup,
# docs/NETBIOS-BOX.md "Mailslots und Nachrichten"), ohne Samba:
#   nachr.py send IP NAME "Text" [Von]     Sitzung mit NAME<03> (SMB D0h,
#                                          ueber 128 Zeichen D5h/D7h/D6h)
#   nachr.py gruppe RUNDRUF GRUPPE "Text" [Von]   Datagramm an MESSNGR
#   nachr.py slot IP NAME SLOT "Text"      Datagramm an \MAILSLOT\SLOT
#   nachr.py hoeren NAME [GRUPPE] [Sek]    Namen beantworten, alles zeigen
#                                          (eigene IP: ATIP, UDP 137/138,
#                                          TCP 139)
import os, socket, struct, sys, threading, time

MYIP = os.environ.get('ATIP', '10.9.0.1')
MY = 'LINUX'

def nb(n, t):
    b = n.upper().encode('cp850')[:15].ljust(15) + bytes([t])
    return b' ' + b''.join(bytes([65 + (c >> 4), 65 + (c & 15)]) for c in b) + b'\0'

def unnb(p):
    return bytes((p[1 + 2 * i] - 65) << 4 | (p[2 + 2 * i] - 65) for i in range(16))

def smb(cmd, words=b'', data=b''):
    return b'\xffSMB' + bytes([cmd]) + bytes(27) + bytes([len(words) // 2]) + words + \
        struct.pack('<H', len(data)) + data

def rd(s, n):
    b = b''
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c:
            raise EOFError
        b += c
    return b

def rec(s):
    t, f, l = struct.unpack('>BBH', rd(s, 4))
    return t, rd(s, l | (f & 1) << 16)

def xchg(s, m):
    s.sendall(struct.pack('>I', len(m)) + m)
    t, a = rec(s)
    assert t == 0 and a[:4] == b'\xffSMB' and a[4] == m[4], a.hex()
    assert a[5] == 0, 'Fehler ' + a[5:9].hex()    # WfW: Klasse 0, Nummer 54h
    return a

def send(ip, name, text, von):
    s = socket.create_connection((ip, 139), 5)
    b = nb(name, 3) + nb(MY, 3)
    s.sendall(struct.pack('>BBH', 0x81, 0, len(b)) + b)
    t, a = rec(s)
    if t != 0x82:
        sys.exit('abgelehnt: %02X %s' % (t, a.hex()))
    va = b'\4' + von.encode('cp850') + b'\0\4' + name.encode('cp850') + b'\0'
    t = text.encode('cp850').replace(b'\n', b'\x14')
    tx = lambda p: b'\1' + struct.pack('<H', len(p)) + p
    if len(t) <= 128:
        xchg(s, smb(0xD0, b'', va + tx(t)))
    else:
        g = xchg(s, smb(0xD5, b'', va))[33:35]
        for i in range(0, len(t), 128):
            xchg(s, smb(0xD7, g, tx(t[i:i + 128])))
        xchg(s, smb(0xD6, g))
    s.close()
    print('zugestellt')

def dgram(ip, dst, typ, slot, data, bc):
    n = b'\\MAILSLOT\\' + slot.encode() + b'\0'
    o = 32 + 1 + 34 + 2 + len(n)
    w = struct.pack('<HHHHBBHIHHHHHBBHHH', 0, len(data), 0, 0, 0, 0, 0, 0, 0,
                    0, o, len(data), o, 3, 0, 1, 1, 2)
    m = smb(0x25, w, n + data)
    d = nb(MY, 0) + nb(dst, typ) + m
    p = struct.pack('>BBH4sHHH', 0x11 if bc else 0x10, 2, int(time.time()) & 0xFFFF,
                    socket.inet_aton(MYIP), 138, len(d), 0) + d
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.sendto(p, (ip, 138))
    print('gesendet')

def show(a, *b):
    print(a, *b, flush=True)

def ns(names):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('', 137))
    while True:
        p, a = s.recvfrom(600)
        if a[0] == MYIP or p[2] & 0xF8 or len(p) < 50:
            continue
        n = unnb(p[12:46])
        if n in names and p[46:48] == b'\0\x20':
            s.sendto(p[:2] + b'\x85\0\0\0\0\1\0\0\0\0' + p[12:46] + b'\0\x20\0\1\0\0\1\0\0\6' +
                     (b'\x80\0' if n[15] == 0 else b'\0\0') + socket.inet_aton(MYIP), a)

def dg():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('', 138))
    while True:
        p, a = s.recvfrom(600)
        if a[0] == MYIP or p[0] not in (0x10, 0x11):
            continue
        m = p[82:]
        if m[:5] != b'\xffSMB\x25':
            continue
        l, o = struct.unpack('<HH', m[32 + 23:32 + 27])
        show('DATAGRAMM', a[0], unnb(p[14:48]), '->', unnb(p[48:82]),
             m[69:].split(b'\0')[0].decode(), m[o:o + l])

def sess(s, a, names):
    try:
        t, b = rec(s)
        cn = unnb(b[:34])
        if t != 0x81 or cn not in names:
            s.sendall(b'\x83\0\0\1\x82')
            return
        s.sendall(b'\x82\0\0\0')
        buf = b''
        while True:
            t, m = rec(s)
            show('SITZUNG', a[0], unnb(b[34:68]), '->', cn, '%02Xh' % m[4], m[33 + 2 * m[32] + 2:])
            r = m[:9] + bytes([m[9] | 0x80]) + m[10:32]
            r += (b'\1\7\0' if m[4] == 0xD5 else b'\0') + b'\0\0'
            s.sendall(struct.pack('>I', len(r)) + r)
    except EOFError:
        pass
    finally:
        s.close()

def hoeren(name, grp, sek):
    raw = lambda n, t: n.upper().encode().ljust(15) + bytes([t])
    names = {raw(name, 3), raw(name, 0)}
    threading.Thread(target=ns, args=(names,), daemon=True).start()
    threading.Thread(target=dg, daemon=True).start()
    l = socket.create_server((MYIP, 139))
    l.settimeout(sek)
    show('bereit')
    end = time.time() + sek
    while time.time() < end:
        try:
            s, a = l.accept()
        except TimeoutError:
            break
        s.settimeout(30)
        threading.Thread(target=sess, args=(s, a, names), daemon=True).start()

a = sys.argv[1:]
if a[0] == 'send':
    send(a[1], a[2], a[3], a[4] if len(a) > 4 else MY)
elif a[0] == 'gruppe':
    v = a[4] if len(a) > 4 else MY
    dgram(a[1], a[2], 0, 'MESSNGR', b'\0'.join(x.encode('cp850') for x in (v, a[2], a[3])) + b'\0', True)
elif a[0] == 'slot':
    dgram(a[1], a[2], 0, a[3], a[4].encode('cp850'), False)
elif a[0] == 'hoeren':
    hoeren(a[1], a[2] if len(a) > 2 else '', float(a[3]) if len(a) > 3 else 60)
