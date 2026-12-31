# SPDX-License-Identifier: GPL-2.0-or-later
# vm.py : eine AT-DOS-VM im gepatchten QEMU (bauen.sh) und der "Wirt" dazu,
# gemeinsam fuer die Pruefungen in diesem Verzeichnis
import os, socket, struct, subprocess, sys, tempfile, time
from PIL import Image
QEMU = os.environ.get('VMQEMU', 'qemu-system-i386')
BAUM = os.path.abspath(os.path.join(os.path.dirname(__file__), '../..'))
K = {'"': 'shift-2', '=': 'shift-0', '_': 'shift-slash', ' ': 'spc', '.': 'dot', '-': 'slash',
     '>': 'shift-less', ':': 'shift-dot', '\\': 'alt_r-minus', 'y': 'z', 'z': 'y',
     '/': 'shift-7', '*': 'shift-bracket_right'}
ENV = dict(os.environ, MTOOLS_SKIP_CHECK='1')


class VM:
    def __init__(self, name, conf=None, img=None, args=(), rtc='localtime', vga='vmware', mem=32, boot='c', qemu=QEMU):
        self.d = tempfile.mkdtemp(prefix='vmt_%s.' % name)
        self.w = self.d + '/w'
        os.mkdir(self.w)
        os.mkdir(self.d + '/o')
        self.hd = self.d + '/hd.img'
        self.I = self.hd + '@@32256'
        subprocess.run(['cp', '--sparse=always', img or BAUM + '/build/atdos-hd.img', self.hd], check=True)
        subprocess.run(['mmd', '-i', self.I, '::/O'], env=ENV)
        c = self.get('CONFIG.SYS').decode('latin-1')
        if conf:
            self.put('CONFIG.SYS', conf(c).encode('latin-1'))
        self.nr = 0
        self.fehler = 0
        m = self.d + '/mon'
        self.q = subprocess.Popen(
            [qemu, '-L', '/usr/share/qemu', '-L', '/usr/share/seabios', '-L', '/usr/lib/ipxe/qemu',
             '-nic', 'none', '-m', str(mem), '-display', 'none',
             '-monitor', 'unix:%s,server,nowait' % m, '-rtc', 'base=' + rtc, '-vga', vga,
             '-drive', 'file=%s,format=raw,if=ide,cache=unsafe' % self.hd, '-boot', boot, *args],
            env=dict(os.environ, VMRPC_DIR=self.w))
        for i in range(50):
            time.sleep(.1)
            if os.path.exists(m):
                break
        self.c = socket.socket(socket.AF_UNIX)
        self.c.connect(m)

    def get(self, f):
        return subprocess.run(['mcopy', '-i', self.I, '::/' + f, '-'], env=ENV, stdout=subprocess.PIPE).stdout

    def put(self, f, b):
        subprocess.run(['mcopy', '-o', '-i', self.I, '-', '::/' + f], env=ENV, input=b, check=True)

    def mon(self, x, t=.05):
        self.c.sendall((x + '\n').encode())
        time.sleep(t)

    def key(self, *ks):
        for k in ks:
            self.mon('sendkey ' + k, .3)

    def tipp(self, s, enter=True):
        for ch in s:
            self.mon('sendkey ' + K.get(ch, ch.lower()))
        if enter:
            self.key('ret')

    def bild(self, n):
        p = '%s/%s' % (self.d, n)
        self.mon('screendump %s.ppm' % p, .8)
        im = Image.open(p + '.ppm')
        im.save(p + '.png')
        return im.size

    # ---- Wirt ----
    def log(self):
        try:
            return open(self.w + '/log').read()
        except OSError:
            return ''

    def wart(self, text, t=20, ab=0):
        for i in range(t * 10):
            if text in self.log()[ab:]:
                return True
            time.sleep(.1)
        return False

    def frage(self, app, b, t=10):
        """Nachricht an den Gast -> 1, wenn er sie abgeholt hat"""
        if isinstance(b, str):
            b = b.encode()
        self.nr += 1
        p = '%s/%s.%04d' % (self.w, app, self.nr)
        with open(p + '.neu', 'wb') as f:
            f.write(b)
        os.rename(p + '.neu', p)
        for i in range(t * 10):
            if not os.path.exists(p):
                return True
            time.sleep(.1)
        return False

    def bins(self):
        r = []
        for f in sorted(os.listdir(self.w)):
            if f.startswith('bin.') and not f.endswith('.neu'):
                b = open(self.w + '/' + f, 'rb').read()
                r.append((struct.unpack('<14I', b[:56]), b[56:]))
        return r

    def ablage(self, text, ses, extra=b''):
        """RECV_CLIPBOARD wie von VMware: Art und Absender im Kopf sind dort
        vertauscht gefuellt (Wirt 1, 2, Gast 3, 2)"""
        t = text.encode('utf-8') + b'\0' if isinstance(text, str) else text
        c = struct.pack('<IBI', 11, 1 if t else 0, len(t)) + t
        c += struct.pack('<BI', 1 if extra else 0, len(extra)) + extra
        c += struct.pack('<BI', 0, 0) * 8 + b'\1'
        h = struct.pack('<14I', 2002, 1, 2, ses, 0, 4, 0, 0, 1, 0, 0, len(c), 0, len(c))
        return self.frage('toolbox-dnd', b'copypaste.transport ' + h + c)

    def will(self, ses):
        """REQUEST_CLIPBOARD -> Text des Gastes, None = unveraendert"""
        n = len(self.bins())
        self.frage('toolbox-dnd', b'copypaste.transport ' +
                   struct.pack('<14I', 2000, 1, 2, ses, 0, 4, 0, 0, 1, 0, 0, 0, 0, 0))
        for i in range(100):
            b = self.bins()
            if len(b) > n:
                h, c = b[-1]
                assert h[0] == 2003 and h[1] == 3 and h[2] == 2 and h[3] == ses and h[8] == 1, h
                assert h[11] == h[13] == len(c), h
                mx, ex, l = struct.unpack('<IBI', c[:9])
                assert mx == 11 and len(c) == 9 + l + 9 * 5 + 1, (mx, ex, l, len(c))
                assert c[-1] == ex, c[-1]
                return c[9:9 + l] if ex else None
            time.sleep(.1)
        return 'keine Antwort'

    # ---- Ergebnis ----
    def soll(self, name, ok, info=''):
        print('%-52s %s%s' % (name, 'ok' if ok else 'FEHLER', '' if ok and not info else '  ' + str(info)), flush=True)
        if not ok:
            self.fehler += 1

    def ende(self):
        time.sleep(1)
        if self.q.poll() is None:
            self.q.kill()
        self.q.wait()
        print(self.d, '-', 'alles ok' if not self.fehler else '%d Fehler' % self.fehler)
        sys.exit(self.fehler != 0)


def an(c, *weg):
    """CONFIG.SYS: Werkzeuge und Grafiktreiber einschalten"""
    for t in ('DEVICE=VMTOOLS.SYS', 'DEVICE=VMSVGA.SYS', 'RUN=VMTOOLS.EXE'):
        if t not in weg:
            assert 'REM ' + t in c, t
            c = c.replace('REM ' + t, t, 1)
    return c
