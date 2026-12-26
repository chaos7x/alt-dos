# SPDX-License-Identifier: GPL-2.0-or-later
"""Eine QEMU-Maschine ueber die Tastatur bedienen und ihre Ausgabe pruefen
(Debugport E9h), fuer shelltest.py und cmdtest.py."""
import os, re, shutil, socket, struct, subprocess, tempfile, time

# Taste je Zeichen, QEMU nennt US-Namen
M = {' ': 'spc', '.': 'dot', ':': 'shift-dot', '\\': 'alt_r-minus',
     '/': 'shift-7', 'z': 'y', 'y': 'z', 'ö': 'semicolon', 'ä': 'apostrophe',
     'ü': 'bracket_left', 'ß': 'minus', '<': 'less', '>': 'shift-less',
     '|': 'alt_r-less', '"': 'shift-2', '%': 'shift-5', '&': 'shift-6',
     '=': 'shift-0', '(': 'shift-8', ')': 'shift-9', '?': 'shift-minus',
     '!': 'shift-1', ',': 'comma', '@': 'alt_r-q', '$': 'shift-4',
     '*': 'shift-bracket_right', '+': 'bracket_right', '-': 'slash',
     '_': 'shift-slash'}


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
        self.q = subprocess.Popen(
            ['qemu-system-i386', '-display', 'none', '-net', 'none',
             '-no-reboot', '-debugcon', f'file:{self.T}/log',
             '-monitor', f'unix:{mon},server,nowait', *opt],
            stderr=subprocess.DEVNULL)
        self.wait(bis, 'Start')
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
        self.s.sendall(f'pmemsave 0xb8000 4000 "{f}"\n'.encode())
        for _ in range(40):
            time.sleep(.05)
            if os.path.exists(f) and os.path.getsize(f) == 4000:
                break
        d = open(f, 'rb').read()
        os.remove(f)
        return '\n'.join(d[z:z + 160:2].decode('cp437').rstrip()
                         for z in range(0, 4000, 160))

    def sieht(self, want, what, sek=10):
        for _ in range(sek * 5):
            b = self.bild()
            if re.search(want, b):
                return
            time.sleep(.1)
        self.fehler(f'{what}: "{want}" fehlt im Bild\n{b}')

    def cmd(self, line, want, what=None):
        self.type(line)
        self.keys('ret')
        return self.wait(want, what or line)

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
