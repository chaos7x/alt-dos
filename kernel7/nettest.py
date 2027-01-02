#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Netz: DHCP, PING, Namen, WGET gegen einen Webserver auf dem Baurechner
(QEMU, -nic user: der Rechner ist 10.0.2.2), dazu NC, das angerufen wird.

  nettest.py Verzeichnis [-nic=virtio|virtio-alt|rtl8139|e100|pcnet|tulip|e1000|vmxnet3|
                          ne2k|ne2k-isa] [-uefi]
             [-cpu 486|max] [-m MB]
             [-verlust]     zwei Prozent verloren, andere vertauscht oder doppelt
"""
import hashlib, http.server, os, random, re, shutil, socket, ssl, subprocess
import struct, sys, tempfile, threading, time
from qemutty import Maschine

opt = sys.argv[1:]
hd = opt.pop(0) + '/atdos7-hd.img'
nic, mb = 'virtio', '16'
verlust = '-verlust' in opt
for x in opt:
    if x.startswith('-nic='):
        nic = x[5:]
if '-m' in opt:
    mb = opt[opt.index('-m') + 1]
GERAET = {'virtio': 'virtio-net-pci', 'virtio-alt': 'virtio-net-pci,disable-modern=on',
          'rtl8139': 'rtl8139', 'e100': 'i82557b', 'pcnet': 'pcnet', 'tulip': 'tulip',
          'e1000': 'e1000', 'vmxnet3': 'vmxnet3', 'ne2k': 'ne2k_pci', 'ne2k-isa': 'ne2k_isa,iobase=0x300,irq=9'}
NAME = {'virtio': 'VirtIO', 'virtio-alt': 'VirtIO', 'rtl8139': 'RTL8139',
        'e100': 'PRO/100', 'pcnet': 'PCnet', 'tulip': 'Tulip', 'e1000': 'PRO/1000', 'vmxnet3': 'VMXNET3',
        'ne2k': 'NE2000', 'ne2k-isa': 'NE2000'}[nic]

DATEN = random.Random(7).randbytes(3000000 if verlust else 6000000)


class Web(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == '/um':
            self.send_response(302)
            self.send_header('Location', '/stueck.bin')
            self.send_header('Content-Length', '0')
            self.end_headers()
            return
        d = DATEN if self.path == '/gross.bin' else DATEN[:100000]
        self.send_response(200)
        if self.path == '/stueck.bin':
            self.send_header('Transfer-Encoding', 'chunked')
            self.end_headers()
            for i in range(0, len(d), 7777):
                s = d[i:i + 7777]
                self.wfile.write(b'%x\r\n%s\r\n' % (len(s), s))
            self.wfile.write(b'0\r\n\r\n')
            return
        self.send_header('Content-Length', str(len(d)))
        self.end_headers()
        self.wfile.write(d)


web = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Web)
port = web.server_port
threading.Thread(target=web.serve_forever, daemon=True).start()

# dasselbe mit TLS; das Zeugnis kommt als CACERT.PEM ins Abbild
ca = tempfile.mkdtemp()
subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '30',
                '-keyout', ca + '/key', '-out', ca + '/crt', '-subj', '/CN=10.0.2.2',
                '-addext', 'subjectAltName=DNS:10.0.2.2,IP:10.0.2.2'],
               check=True, capture_output=True)
webs = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Web)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(ca + '/crt', ca + '/key')
webs.socket = ctx.wrap_socket(webs.socket, server_side=True, do_handshake_on_connect=False)
threading.Thread(target=webs.serve_forever, daemon=True).start()
ports = webs.server_port


# ein Namensdienst, der nur web.test kennt; mehrere Pruefungen teilen Port 53
dns = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
dns.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
dns.bind(('127.0.0.1', 53))


def namen():
    while True:
        q, wer = dns.recvfrom(512)
        e = q.index(b'\0', 12) + 5
        ja = q[12:].lower().startswith(b'\3web\4test\0')
        dns.sendto(q[:2] + (b'\x81\x80' if ja else b'\x81\x83') + b'\0\1\0' + bytes([ja]) +
                   bytes(4) + q[12:e] + (b'\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4\x0a\0\2\2'
                                         if ja else b''), wer)


threading.Thread(target=namen, daemon=True).start()

m = Maschine()
img = m.T + '/hd.img'
shutil.copy(hd, img)
mt = {**os.environ, 'MTOOLS_SKIP_CHECK': '1'}
subprocess.run(['mcopy', '-o', '-i', img + '@@32256', ca + '/crt', '::DOS/SYSTEM/CACERT.PEM'],
               check=True, env=mt)
shutil.rmtree(ca)
vor = None
with socket.create_server(('127.0.0.1', 0)) as x:       # so ruft der Baurechner an
    ruf = x.getsockname()[1]
fwd = f'tcp:127.0.0.1:{ruf}-:7777'
if verlust:
    # das Netz liegt in einem zweiten QEMU, dazwischen sitzt dieser Filter
    lis = [socket.create_server(('127.0.0.1', 0)) for _ in 'ab']
    vor = subprocess.Popen(
        ['qemu-system-i386', '-M', 'none', '-display', 'none', '-monitor', 'none',
         '-netdev', 'user,id=u,hostfwd=' + fwd, '-netdev', 'hubport,hubid=1,id=a,netdev=u',
         '-netdev', f'socket,id=s,connect=127.0.0.1:{lis[0].getsockname()[1]}',
         '-netdev', 'hubport,hubid=1,id=b,netdev=s'], stderr=subprocess.DEVNULL)
    weg = [0, 0]
    ende = [None, None]

    def rohr(i):
        ein, aus, halt = ende[i].makefile('rb'), ende[1 - i], b''
        z = random.Random(i)
        try:
            while True:
                n = ein.read(4)
                if len(n) < 4:
                    return
                p = n + ein.read(struct.unpack('>I', n)[0])
                x = z.random()
                if x < .02:
                    weg[i] += 1             # verloren
                elif x < .04 and not halt:
                    halt = p                # ueberholt
                else:
                    aus.sendall(p + halt + (p if x > .99 else b''))   # doppelt
                    halt = b''
        except OSError:
            pass

    def los():
        ende[0], ende[1] = lis[0].accept()[0], lis[1].accept()[0]
        for i in 0, 1:
            threading.Thread(target=rohr, args=(i,), daemon=True).start()
    threading.Thread(target=los, daemon=True).start()
    netz = ['-netdev', f'socket,id=n,connect=127.0.0.1:{lis[1].getsockname()[1]}']
else:
    netz = ['-netdev', 'user,id=n,hostfwd=' + fwd]
m.start('-m', mb, '-drive', f'file={img},format=raw,if=ide', '-nic', 'none', *netz,
        '-device', GERAET[nic] + ',netdev=n',
        *(['-cpu', opt[opt.index('-cpu') + 1]] if '-cpu' in opt else []),
        *(['-uefi'] if '-uefi' in opt else []))
print(f'{nic}, {mb} MB')
if not re.search(NAME + r': Karte 0, 52-54-00-12-34-56', m.text()):
    m.fehler('Karte nicht gemeldet\n' + m.text())
m.cmd('ipconfig /all /wait:30', r'10\.0\.2\.15[\s\S]*255\.255\.255\.0[\s\S]*gateway[^\n]*10\.0\.2\.2[\s\S]*'
      r'DHCP-Server[^\n]*10\.0\.2\.2[\s\S]*DNS-Server[^\n]*10\.0\.2\.3', 'ipconfig')
m.wait('>', 'Prompt')
m.cmd('ping -n 2 10.0.2.2', r'Empfangen = [12]' if verlust else r'Empfangen = 2')
m.wait('>', 'Prompt')
m.cmd('ping -n 1 127.0.0.1', r'Empfangen = 1')
m.wait('>', 'Prompt')
m.cmd('ping -n 1 10.0.2.15', r'Empfangen = 1')
m.wait('>', 'Prompt')
t = time.time()
m.cmd(f'wget -O gross.bin http://10.0.2.2:{port}/gross.bin', r'\(100%\)[^\n]*\n', 'WGET', 60)
print(f'  {len(DATEN) / 1e6:.0f} MB in {time.time() - t:.1f} s')
m.wait('>', 'Prompt')
m.cmd(f'wget http://10.0.2.2:{port}/um', r'100000 Byte[^\n]*\n', 'Weiterleitung, chunked')
m.wait('>', 'Prompt')
m.cmd(f'wget -O tls.bin https://10.0.2.2:{ports}/klein', r'\(100%\)[^\n]*\n', 'https')
m.wait('>', 'Prompt')
m.cmd('wget http://10.0.2.2:1/', 'abgelehnt', 'niemand da')
m.wait('>', 'Prompt')
m.cmd('ipconfig /renew', r'10\.0\.2\.15')
m.wait('>', 'Prompt')
m.cmd('ipconfig /release', r'IPv4-Adresse[^\n]*noch keine')
m.wait('>', 'Prompt')
m.cmd('ping -n 1 10.0.2.2', 'Kein Netz')
m.wait('>', 'Prompt')
m.cmd('dhcp /ip:10.0.2.15/24 /gw:10.0.2.2 /dns:10.0.2.2', r'10\.0\.2\.15.*\(fest\)')
m.wait('>', 'Prompt')
m.cmd(f'wget -O name.bin http://web.test:{port}/klein', r'\(100%\)[^\n]*\n', 'WGET mit Namen')
m.wait('>', 'Prompt')
m.cmd('nc -l 7777 > ruf.bin', 'Warte auf')      # angerufen werden
with socket.create_connection(('127.0.0.1', ruf), 20) as c:
    c.settimeout(60)
    m.wait('Verbunden mit 10.0.2.2', 'NC -l nimmt an')
    m.type('hallo zurueck')
    m.keys('ret')
    if c.recv(100) != b'hallo zurueck\r\n':
        m.fehler('NC -l antwortet nicht')
    c.sendall(DATEN[:1000000])
    c.shutdown(socket.SHUT_WR)
    if c.recv(100):
        m.fehler('NC -l schickt zu viel')
m.wait('>', 'Prompt')
m.cmd('nc -l -k 7777', 'Warte auf')             # gleich noch einmal, dieselbe Nummer
viele = [socket.create_connection(('127.0.0.1', ruf), 20) for _ in range(6)]
for i, c in enumerate(viele):
    c.sendall(b'Ruf %d\r\n' % i)
for i, c in enumerate(viele):
    m.sieht(f'Ruf {i}', 'mehrere Anrufe')
for c in viele:
    c.close()
m.keys('ctrl-c')
m.wait('>', 'Strg+C in NC')
m.cmd('ping gibt.es.nicht', 'nicht (finden|gefunden)')
m.wait('>', 'Prompt')
m.cmd('ping -n 1 10.0.2.99', r'Empfangen = 0')
m.wait('>', 'Prompt')
m.type('ping -t 10.0.2.2')
m.keys('ret')
m.wait('Antwort von', 'ping -t')
m.keys('ctrl-c')
m.wait('>', 'Strg+C in PING')
m.type('shutdown')
m.keys('ret', 'j')
m.aus([img], 'SHUTDOWN schaltet nicht aus')
if vor:
    vor.kill()
    print('  verloren:', weg)
for f, d in ('GROSS.BIN', DATEN), ('STUECK.BIN', DATEN[:100000]), ('TLS.BIN', DATEN[:100000]), \
            ('NAME.BIN', DATEN[:100000]), ('RUF.BIN', DATEN[:1000000]):
    r = subprocess.run(['mcopy', '-i', img + '@@32256', '::' + f, '-'],
                       capture_output=True, env=mt)
    if r.stdout != d:
        m.fehler(f'{f}: {len(r.stdout)} Byte, Inhalt falsch')
sys.exit(m.ende('Netz, ' + nic))
