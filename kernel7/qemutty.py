# SPDX-License-Identifier: GPL-2.0-or-later
"""Eine QEMU-Maschine ueber die Tastatur bedienen und ihre Ausgabe pruefen
(Debugport E9h), fuer shelltest.py und cmdtest.py. Mit dem Schalter "-uefi"
startet sie ueber OVMF statt ueber das BIOS."""
import os, re, shutil, socket, struct, subprocess, tempfile, time

# Taste je Zeichen, QEMU nennt US-Namen
M = {';': 'shift-comma', ' ': 'spc', '.': 'dot', ':': 'shift-dot', '\\': 'alt_r-minus',
     '/': 'shift-7', 'z': 'y', 'y': 'z', 'ö': 'semicolon', 'ä': 'apostrophe',
     'ü': 'bracket_left', 'ß': 'minus', '<': 'less', '>': 'shift-less',
     '|': 'alt_r-less', '"': 'shift-2', '%': 'shift-5', '&': 'shift-6',
     '=': 'shift-0', '(': 'shift-8', ')': 'shift-9', '?': 'shift-minus',
     '!': 'shift-1', ',': 'comma', '@': 'alt_r-q', '$': 'shift-4',
     '*': 'shift-bracket_right', '+': 'bracket_right', '-': 'slash',
     '_': 'shift-slash', '[': 'alt_r-8', ']': 'alt_r-9', '{': 'alt_r-7',
     '}': 'alt_r-0', '~': 'alt_r-bracket_right'}


def anschluss(opt):
    """-bus=ide|blk|blk-alt|scsi|single|ahci|ncr|nvme aus den Schaltern nehmen. Ergebnis:
    Funktion Plattennummer -> (Teil fuer -drive, weitere Schalter)"""
    bus = 'ide'
    for x in [x for x in opt if x.startswith('-bus=')]:
        opt.remove(x)
        bus = x[5:]

    def f(i):
        d = {'ide': [],
             'blk': [f'virtio-blk-pci,drive=p{i}'],
             'blk-alt': [f'virtio-blk-pci,drive=p{i},disable-modern=on'],
             # ein Controller, Platten als LUNs wie in Proxmox
             'scsi': ['virtio-scsi-pci,id=s'] * (not i) +
             [f'scsi-hd,drive=p{i},bus=s.0,scsi-id=0,lun={i}'],
             'single': [f'virtio-scsi-pci,id=s{i}', f'scsi-hd,drive=p{i},bus=s{i}.0'],
             'ncr': ['lsi53c895a,id=s'] * (not i) +
             [f'scsi-hd,drive=p{i},bus=s.0,scsi-id={i}'],
             # SeaBIOS sucht sie nebeneinander: ohne bootindex mal diese vorn, mal jene
             'nvme': [f'nvme,serial=k{i},drive=p{i},bootindex={i + 1}'],
             'ahci': ['ahci,id=sata'] * (not i) + [f'ide-hd,drive=p{i},bus=sata.{i}'],
             }[bus]
        return (f'if=none,id=p{i}' if d else f'if=ide,index={i}',
                [y for x in d for y in ('-device', x)])
    return f


OVMF = '/usr/share/OVMF/OVMF_%s_4M.fd'


def zeichensatz():
    """efi/font.c als {16 Byte: Zeichen}; gleiche Bilder: das erste zaehlt"""
    q = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'efi/font.c')
    b = bytes(int(x, 16) for x in re.findall(r'\b0x(..),', open(q).read()))
    d = {}
    for i in [*range(32, 256), 0]:
        d.setdefault(b[i * 16:i * 16 + 16], bytes([i]).decode('cp437'))
    return d


def anzeigen(t):
    """wie auf dem Bildschirm: \\b und \\r bewegen nur den Cursor"""
    out, z, c = [], [], 0
    for ch in t:
        if ch == '\n':
            out.append(''.join(z))
            z, c = [], 0
        elif ch == '\r':
            c = 0
        elif ch == '\b':
            c = max(0, c - 1)
        elif ch >= ' ':
            z[c:c + 1] = [ch]
            c += 1
    return '\n'.join(out + [''.join(z)])


class Maschine:
    def __init__(self):
        self.T = tempfile.mkdtemp()
        self.bad = self.at = 0

    def start(self, *opt, bis='>'):
        mon = self.T + '/mon'
        self.uefi = '-uefi' in opt
        qemu = ['qemu-system-i386']
        if self.uefi:
            opt = [o for o in opt if o != '-uefi']
            self.font = zeichensatz()
            qemu = ['qemu-system-x86_64']
            for n, f in ('on', OVMF % 'CODE'), ('off', self.T + '/vars'):
                qemu += ['-drive', f'if=pflash,format=raw,readonly={n},file={f}']
            shutil.copy(OVMF % 'VARS', self.T + '/vars')
        self.q = subprocess.Popen(
            [*qemu, '-display', 'none', *([] if '-nic' in opt else ['-net', 'none']),
             '-no-reboot', '-debugcon', f'file:{self.T}/log',
             '-monitor', f'unix:{mon},server,nowait', *opt],
            stderr=subprocess.DEVNULL)
        self.wait(bis, 'Start', 60 if self.uefi else 20)
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(mon)

    def text(self):
        try:
            return open(self.T + '/log', 'rb').read().decode('cp437')
        except FileNotFoundError:
            return ''

    def rest(self):
        """Ausgabe seit der letzten Pruefung"""
        return anzeigen(self.text())[self.at:]

    def fehler(self, was):
        print('  FEHLER ' + was)
        self.bad += 1

    def wait(self, want, what, sek=20):
        for _ in range(sek * 20):
            m = re.search(want, self.rest())
            if m:
                self.at += m.end()
                return m
            time.sleep(.05)
        self.fehler(f'{what}: "{want}" fehlt in\n{self.rest()}')

    def keys(self, *names):
        for k in names:
            self.s.sendall(f'sendkey {k} 20\n'.encode())
            time.sleep(.04)

    def type(self, line):
        for c in line:
            lo = c.lower()
            self.keys(('shift-' if c != lo else '') + M.get(lo, lo))

    def bild(self):
        """das Textbild der Karte, wo der Debugport nichts sieht (EDIT)"""
        f = self.T + '/bild'
        if self.uefi:
            return self.punkte(f)
        d = self.zellen()
        return '\n'.join(d[z:z + 160:2].decode('cp437').rstrip()
                         for z in range(0, 4000, 160))

    def zellen(self):
        """Textspeicher der Karte: je Zelle Zeichen und Farbe"""
        f = self.T + '/zellen'
        self.s.sendall(f'pmemsave 0xb8000 4000 "{f}"\n'.encode())
        for _ in range(40):
            time.sleep(.05)
            if os.path.exists(f) and os.path.getsize(f) == 4000:
                break
        d = open(f, 'rb').read()
        os.remove(f)
        return d

    def punkte(self, f):
        """dasselbe aus den Bildpunkten gelesen; ? = kein ganzes Zeichen"""
        self.s.sendall(f'screendump "{f}"\n'.encode())
        n = None
        for _ in range(100):
            time.sleep(.05)
            if os.path.exists(f) and os.path.getsize(f) == n:
                break
            n = os.path.exists(f) and os.path.getsize(f)
        d = open(f, 'rb').read()
        os.remove(f)
        w, h = map(int, d.split(b'\n', 2)[1].split())
        d = d[-w * h * 3:]
        z = min(w // 640, h // 400)
        x0, y0 = (w - 640 * z) // 2, (h - 400 * z) // 2
        out = ''
        for r in range(25):
            for c in range(80):
                p = [[d[i:i + 3] for i in range(a, a + 24 * z, 3 * z)]
                     for a in (((y0 + (r * 16 + y) * z) * w + x0 + c * 8 * z) * 3
                               for y in range(16))]
                zz = '?'
                for grund in {q for l in p for q in l}:
                    b = bytes(sum((q != grund) << 7 - x for x, q in enumerate(l))
                              for l in p)
                    cur = b[:13] + b'\0\0' + b[15:]
                    zz = self.font.get(b) or self.font.get(cur) or zz
                    if zz != '?':
                        break
                out += zz
            out = out.rstrip(' \0') + '\n'
        return out.replace('\0', ' ')

    def sieht(self, want, what, sek=10):
        for _ in range(sek * 5):
            b = self.bild()
            if re.search(want, b):
                return
            time.sleep(.1)
        self.fehler(f'{what}: "{want}" fehlt im Bild\n{b}')

    def cmd(self, line, want, what=None, sek=20):
        self.type(line)
        self.keys('ret')
        return self.wait(want, what or line, sek)

    def aus(self, platten, neu='Strg+Alt+Entf startet nicht neu'):
        """QEMU endet von selbst; danach sind die Platten ohne Befund und
        die erste ist als "sauber" gekennzeichnet"""
        for _ in range(100):
            if self.q.poll() is not None:
                break
            time.sleep(.05)
        else:
            self.fehler(neu)
            self.q.kill()
        self.q.wait()
        for n, name in enumerate(platten):
            d = open(name, 'rb').read()
            a, k = struct.unpack_from('<II', d, 0x1C6)
            d = d[a * 512:(a + k) * 512]
            open(self.T + '/p.img', 'wb').write(d)
            r = subprocess.run(['fsck.fat', '-n', self.T + '/p.img'],
                               capture_output=True)
            if r.returncode or not n and not \
                    d[struct.unpack_from('<H', d, 14)[0] * 512 + 3] & 0x80:
                self.fehler(f'Platte {n} danach: {r.stdout.decode("latin-1")}')

    def ende(self, name):
        shutil.rmtree(self.T)
        print(f'TEST {name}: {self.bad} Fehler, ' +
              ('FEHLER' if self.bad else 'OK'))
        return self.bad != 0
