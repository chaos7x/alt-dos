# SPDX-License-Identifier: GPL-2.0-or-later
"""schnitt.py ADRESSE:PORT ZIELPORT BYTES : reicht SMB weiter (Port 445 vom
Gast) und trennt genau einmal, nachdem der Gast BYTES gesendet hat; 0 = nie."""
import fcntl, os, signal, socket, struct, sys, threading
a, p = sys.argv[1].rsplit(':', 1); ziel = int(sys.argv[2]); grenze = int(sys.argv[3])
st = {'n': 0, 'weg': grenze == 0}
def leite(q, z, zaehl):
    try:
        while True:
            d = q.recv(8192)
            if not d:
                break
            if zaehl and not st['weg']:
                st['n'] += len(d)
                if st['n'] >= grenze:
                    st['weg'] = True
                    print('getrennt nach', st['n'], flush=True)
                    break                       # das letzte Stueck fehlt dem Server
            z.sendall(d)
    except OSError:
        pass
    for s in (q, z):
        try: s.shutdown(socket.SHUT_RDWR)
        except OSError: pass
def adresse(an):                                # eigene Adresse an lo (ohne iproute2)
    k = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    n = ('lo:' + a.split('.')[3]).encode()
    if an:
        sa = struct.pack('16sHH4s8x', n, socket.AF_INET, 0, socket.inet_aton(a))
        fcntl.ioctl(k, 0x8916, sa)              # SIOCSIFADDR
        fcntl.ioctl(k, 0x891C, struct.pack('16sHH4s8x', n, socket.AF_INET, 0, b'\xff' * 4))
    else:
        fcntl.ioctl(k, 0x8914, struct.pack('16sH14x', n, 0))    # SIOCSIFFLAGS: weg
    k.close()
def ende(*_):
    try: adresse(False)
    finally: os._exit(0)
signal.signal(signal.SIGTERM, ende)
adresse(True)
l = socket.create_server((a, int(p)))
while True:
    c, _ = l.accept()
    try: s = socket.create_connection(('127.0.0.1', ziel))
    except OSError: c.close(); continue
    threading.Thread(target=leite, args=(c, s, True), daemon=True).start()
    threading.Thread(target=leite, args=(s, c, False), daemon=True).start()
