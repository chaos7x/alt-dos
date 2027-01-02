#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Netzlaufwerke: NET USE, NET VIEW und Arbeiten auf der Freigabe eines Samba
auf dem Baurechner (Paket samba, als root, eigener Netz-Namensraum).

  smbtest.py Verzeichnis [-nic=virtio|rtl8139|e100|vmxnet3] [-uefi] [-cpu 486|max] [-m MB]
             [-smb=SMB2_02|SMB2_10|SMB3_00|SMB3_11] [-krypt]
             [-kurz]     ohne den Teil, in dem der Server verschwindet
             [-abbruch]  nur diesen
             [-tap]      echtes Netz (tap) statt des eingebauten von QEMU: nur dort
                         verzoegert Linux seine Quittungen wie ein Server im Haus
"""
import fcntl, os, random, shutil, signal, socket, struct, subprocess, sys
import tempfile, time
from qemutty import Maschine

opt = sys.argv[1:]
hd = opt.pop(0) + '/atdos7-hd.img'
wert = {x.split('=')[0]: x.split('=')[1] for x in opt if '=' in x}
mb = opt[opt.index('-m') + 1] if '-m' in opt else '16'
GERAET = {'virtio': 'virtio-net-pci', 'rtl8139': 'rtl8139', 'e100': 'i82557b', 'vmxnet3': 'vmxnet3'}


class Samba:
    """eigenes smbd mit einem Benutzer test/geheim, alles unter T"""

    def __init__(self):
        self.T = tempfile.mkdtemp()
        self.F = self.T + '/frei'
        for n in 'frei', 'druck', 'l', 's', 'c', 'p', 'd', 'n':
            os.mkdir(f'{self.T}/{n}')
        open(self.T + '/map', 'w').write('root = test\n')
        open(self.T + '/conf', 'w').write(f'''[global]
interfaces = lo{' 10.0.2.2/24' if '-tap' in opt else ''}
bind interfaces only = yes
smb ports = 445
disable netbios = yes
server role = standalone server
passdb backend = smbpasswd:{self.T}/pw
username map = {self.T}/map
map to guest = never
load printers = no
printing = bsd
printcap name = /dev/null
unix extensions = no
{f"server max protocol = {wert['-smb']}" if '-smb' in wert else ''}
{'server smb encrypt = required' if '-krypt' in opt else ''}
''' + ''.join(f'{k} = {self.T}/{n}\n' for k, n in (
            ('lock directory', 'l'), ('state directory', 's'), ('cache directory', 'c'),
            ('pid directory', 'p'), ('private dir', 'd'), ('ncalrpc dir', 'n'),
            ('log file', 'log'))) + f'''
[frei]
path = {self.F}
comment = Zum Testen
read only = no
[nurlesen]
path = {self.F}
read only = yes
[laser]
path = {self.T}/druck
printable = yes
print command = mv %s {self.T}/auftrag.neu; mv {self.T}/auftrag.neu {self.T}/auftrag
lpq command = true
lprm command = true
''')
        subprocess.run(['smbpasswd', '-c', self.T + '/conf', '-L', '-a', '-s', 'root'],
                       input=b'geheim\ngeheim\n', check=True, capture_output=True)
        self.p = None
        self.an()

    def an(self):
        self.p = subprocess.Popen(['smbd', '-F', '--no-process-group', '-s',
                                   self.T + '/conf'], start_new_session=True,
                                  stdin=subprocess.DEVNULL,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)

    def aus(self):
        if self.p:
            os.killpg(self.p.pid, signal.SIGKILL)   # nur die eigenen Prozesse
            self.p.wait()
            self.p = None

    def ende(self):
        self.aus()
        shutil.rmtree(self.T)


def ist(name, d, was):
    try:
        x = open(f'{smb.F}/{name}', 'rb').read()
    except FileNotFoundError:
        x = None
    if x != d:
        m.fehler(f'{was}: {name} hat {x and len(x)} statt {d and len(d)} Byte'
                 if not x or not d or len(x) != len(d) else f'{was}: Inhalt von {name} falsch')


# eigener Netz-Namensraum: Port 445 stoert so niemanden, mehrere Laeufe
# gehen zugleich (braucht root, wie smbd auf Port 445 auch)
os.unshare(os.CLONE_NEWNET)
with socket.socket() as so:             # lo einschalten: SIOCSIFFLAGS, IFF_UP
    fcntl.ioctl(so, 0x8914, struct.pack('16sH14x', b'lo', 0x41))
    if '-tap' in opt:
        tun = os.open('/dev/net/tun', os.O_RDWR)
        fcntl.ioctl(tun, 0x400454CA, struct.pack('16sH22x', b'tap9', 0x1002))
        fcntl.ioctl(tun, 0x400454CB, 1)         # bleibt, bis der Namensraum endet
        os.close(tun)
        ip = lambda x: struct.pack('16sHH4s16x', b'tap9', 2, 0, socket.inet_aton(x))
        fcntl.ioctl(so, 0x8916, ip('10.0.2.2'))
        fcntl.ioctl(so, 0x891C, ip('255.255.255.0'))
        fcntl.ioctl(so, 0x8914, struct.pack('16sH14x', b'tap9', 0x1043))
signal.signal(signal.SIGTERM, lambda *a: sys.exit('abgebrochen nach:\n' + m.rest()))   # auch dann aufraeumen
smb = Samba()
m = Maschine()
try:
    DATEN = random.Random(3).randbytes(3000000)
    open(smb.F + '/gross.bin', 'wb').write(DATEN)
    open(smb.F + '/text.txt', 'wb').write(b'Hallo aus dem Netz\r\n')
    os.mkdir(smb.F + '/Ordner mit langem Namen')
    open(smb.F + '/Ordner mit langem Namen/Übung.txt', 'wb').write(b'Umlaute\r\n')
    os.mkdir(smb.F + '/viele')
    for i in range(300):
        open(f'{smb.F}/viele/datei{i:03}.txt', 'wb').write(b'x' * i)

    img = m.T + '/hd.img'
    shutil.copy(hd, img)
    m.start('-m', mb, '-drive', f'file={img},format=raw,if=ide', '-nic', 'none',
            '-netdev', 'tap,id=n,ifname=tap9,script=no,downscript=no' if '-tap' in opt
            else 'user,id=n', '-device',
            GERAET[wert.get('-nic', 'virtio')] + ',netdev=n',
            *(['-cpu', opt[opt.index('-cpu') + 1]] if '-cpu' in opt else []),
            *(['-uefi'] if '-uefi' in opt else []))

    def c(zeile, will, was=None, sek=20):
        r = m.cmd(zeile, will, was, sek)
        m.wait(r'\n[A-Z]:\\[^ >\n]*>', 'Prompt nach ' + zeile, sek)
        if m.bad > 5:
            sys.exit('zu viele Fehler')
        return r

    if '-tap' in opt:
        c('dhcp /ip:10.0.2.15/24', '')
    c('ipconfig /wait:30', r'10\.0\.2\.15')
    c('net use', 'Keine Netzlaufwerke')
    c('net use n: \\\\10.0.2.2\\frei falsch /user:test', 'Anmeldung abgelehnt')
    c('net use n: \\\\10.0.2.2\\fehlt geheim /user:test', 'gibt es nicht')
    c('net use n: \\\\10.0.2.2\\frei geheim /user:test', r'Laufwerk N: ist mit .* verbunden')
    c('net use', r'OK +N: +\\\\10\.0\.2\.2\\frei')
    if '-abbruch' not in opt:
        c('dir n:', r'(?i)(?=[\s\S]*3\.000\.000 gross\.bin)[\s\S]*Ordner mit langem Namen')
        c('type n:text.txt', 'Hallo aus dem Netz')
        if int(mb) > 2:                 # je Verbindung ein SMBCLI mit 160 KB
            c('net use lpt2: \\\\10.0.2.2\\laser geheim /user:test', 'verbunden')
            c('copy /b n:gross.bin lpt2', '1 Datei', sek=60)
            for _ in range(100):
                if os.path.exists(smb.T + '/auftrag'):
                    break
                time.sleep(.1)
            else:
                m.fehler('Drucker: kein Auftrag')
            if m.bad == 0 and open(smb.T + '/auftrag', 'rb').read() != DATEN:
                m.fehler('Drucker: Auftrag falsch')
            c('net use lpt2: /delete', 'getrennt')
        c('dir n:viele', r' 300 Datei\(en\), +44\.850 ')
        t = time.time()
        c('copy n:gross.bin c:', '1 Datei', sek=60)
        t1 = time.time()
        c('copy c:gross.bin n:kopie.bin', '1 Datei', sek=60)
        print(f'  3 MB lesen {t1 - t:.1f} s, schreiben {time.time() - t1:.1f} s')
        ist('kopie.bin', DATEN, 'COPY auf das Netz')
        c('fc /b c:gross.bin n:kopie.bin', r'(?i)keine Unterschiede|identisch', sek=60)
        c('type "n:\\Ordner mit langem Namen\\Übung.txt"', 'Umlaute')

        c('md n:\\neu', '', 'MD')
        c('echo eins> n:\\neu\\a.txt', '')
        c('echo zwei>> n:\\neu\\a.txt', '')
        ist('neu/a.txt', b'eins\nzwei\n', 'Umleitung')
        c('ren n:\\neu\\a.txt b.txt', '')
        c('move n:\\neu\\b.txt n:\\viele\\c.txt', '')
        ist('viele/c.txt', b'eins\nzwei\n', 'REN, MOVE')
        ist('neu/a.txt', None, 'REN')
        c('attrib +r n:\\viele\\c.txt', '')
        c('attrib n:\\viele\\c.txt', r'R +N:')
        c('del n:\\viele\\c.txt', '(?i)verweigert|schreibgesch')
        c('attrib -r n:\\viele\\c.txt', '')
        c('del n:\\viele\\c.txt', '')
        ist('viele/c.txt', None, 'DEL')
        c('rd n:\\neu', '')
        if os.path.exists(smb.F + '/neu'):
            m.fehler('RD')

        # ein anderer aendert: jedes Oeffnen sieht das Neue
        open(smb.F + '/text.txt', 'wb').write(b'Geaendert vom Server\r\n')
        c('type n:text.txt', 'Geaendert vom Server')
        os.remove(smb.F + '/text.txt')
        time.sleep(2)
        c('type n:text.txt', '(?i)nicht gefunden|nicht finden')

        # Programm vom Netz, viele kleine Dateien
        shutil.copy(sys.argv[1] + '/tree.elf', smb.F + '/baum.exe')
        c('n:\\baum n:\\', 'Ordner mit langem Namen')
        t = time.time()
        c('xcopy n:\\viele c:\\viele\\', '300 Datei', sek=60)
        t1 = time.time()
        c('xcopy c:\\viele n:\\zurueck\\', '300 Datei', sek=60)
        print(f'  300 kleine Dateien holen {t1 - t:.1f} s, bringen {time.time() - t1:.1f} s')
        n = len(os.listdir(smb.F + '/zurueck'))
        if n != 300:
            m.fehler(f'XCOPY auf das Netz: {n} Dateien')

    if '-kurz' not in opt:
        m.cmd('net view \\\\10.0.2.2 /user:test', '(?i)kennwort')
        c('geheim', '(?i)frei[^\\n]*Zum Testen', 'NET VIEW')
        # zwei Programme zugleich auf dem Laufwerk
        m.cmd('start xcopy n:\\viele n:\\zugleich\\', 'gelesen')
        m.keys('alt-esc')
        m.type('copy n:gross.bin n:zwei.bin')
        m.keys('ret')
        m.wait('300 Datei', 'XCOPY neben COPY', 40)
        for _ in range(100):
            if os.path.exists(smb.F + '/zwei.bin') and \
                    os.path.getsize(smb.F + '/zwei.bin') == len(DATEN):
                break
            time.sleep(.1)
        time.sleep(1)
        ist('zwei.bin', DATEN, 'COPY neben XCOPY')
        for i in range(300):
            ist(f'zugleich/datei{i:03}.txt', b'x' * i, 'XCOPY neben COPY')
        # der Server startet neu, danach ist er ganz weg
        smb.aus()
        smb.an()
        c('type "n:\\Ordner mit langem Namen\\Übung.txt"', 'Umlaute', 'nach Neustart des Servers')
        smb.aus()
        t = time.time()
        c('dir n:', '(?i)lesefehler', 'Server weg', 30)
        print(f'  Server weg: DIR meldet es nach {time.time() - t:.1f} s')
        c('copy c:\\cmd.exe n:weg.bin', '(?i)fehler|nicht', 'COPY, Server weg', 30)
        c('dir c:\\dos\\net.exe', '(?i)net\\.exe', 'C: geht weiter')
        smb.an()
        time.sleep(5)               # so lange fragt SMBCLI nicht erneut an
        c('dir n:', '(?i)gross\\.bin', 'Server wieder da', 20)
    c('net use n: /delete', 'getrennt')
    c('dir n:', '(?i)laufwerk|nicht')
    c('net use', 'Keine Netz')
    c('net use r: \\\\10.0.2.2\\nurlesen geheim /user:test', 'verbunden')
    c('echo x> r:\\x.txt', '(?i)verweigert|schreibgesch|fehler|nicht')
    m.type('shutdown')
    m.keys('ret', 'j')
    m.aus([img], 'SHUTDOWN schaltet nicht aus')
finally:
    smb.ende()
    m.q.kill()
sys.exit(m.ende('Netzlaufwerke'))
