#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
mkzusatz.py - Zusatz-CD mit freien DOS-Programmen fuer die DOS-Box (6.8)

Laedt ausgewaehlte Pakete aus dem Archiv von FreeDOS 1.4 (ibiblio), prueft
ihre Pruefsumme und legt daraus eine Daten-CD an: \\PROG\\NAME Programm samt
Lizenztext, \\QUELLEN Quelltexte wie im Paket, LIESMICH.TXT, INSTALL.CMD.
Im Repository liegt nur diese Liste, kein fremdes Programm; die CD gehoert
nicht zu den Setup-Disketten (docs/FUNKTIONEN.md "Zusatz-CD").

Aufnahme nur, wenn das Programm in der Box laeuft, der Quelltext beiliegt
und die Lizenz die Weitergabe erlaubt; kein GPL-3-only, kein DOS4GW.
CWSDPMI bleibt weg - DPMI stellt die Box.

  mkzusatz.py ABBILD.iso [--cache VERZEICHNIS] [--baum VERZEICHNIS]
  mkzusatz.py --setup VERZEICHNIS [--rmagic VERZEICHNIS] [--offline] [--cache ...]

--setup legt den Inhalt von \\ZUSATZ der Setup-CD an (build.sh): dieselben
Programme, dazu das ReelMagic-Paket (rmagic/) und ADDONS.LST fuer das
Auswahlmenue ADDONS.EXE (apps/task_addons.c). Fehlen Pakete (kein Netz,
Archiv weg, --offline und nicht im Zwischenspeicher), bleiben die
FreeDOS-Programme ganz weg - der Bau von AT-DOS haengt nicht daran.
"""
import argparse
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile

URL = 'https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.4/'

# Paket, Verzeichnis auf der CD, Titel, Lizenz, Aufruf, SHA-256
PAKETE = [
    ('debug', 'base', 'DEBUG', 'DEBUG 2.51, Debugger wie bei MS-DOS',
     'MIT', 'DEBUG',
     'edece56e84709d23c745733bcd1fbd076b8a6ee2aea2e2bd814f9dd1ca9ca479'),
    ('insight', 'devel', 'INSIGHT', 'Insight 1.24, Debugger mit Vollbild',
     'GPLv2', 'INSIGHT',
     'b73f797299017d9e531a66fe329da00fe5d8d1926877f1ac36f22b68498748fe'),
    ('nasm', 'devel', 'NASM', 'NASM 3.02, Assembler',
     'BSD', 'NASM -f bin X.ASM -o X.COM',
     'f3497ec94f76b508a74904926a479cf33d75f6da332c432dfa72d5aaa2903cbe'),
    ('fasm', 'devel', 'FASM', 'flat assembler 1.73',
     'BSD', 'FASMD (mit Editor), FASM',
     '27f347a47e9690ac8e30cec31414c1b34cf06611b0ca66865dbbc1e9c99c73e4'),
    ('regina', 'devel', 'REXX', 'Regina REXX 3.97, Skriptsprache',
     'LGPLv2', 'REXX X.REX',
     'bb56d5dcaba028b5ba7da68dc2b0663020181d54ede10a43b716ee75140252fb'),
    ('dos32a', 'util', 'REXX', '',
     '', '',
     '1cb89287703b3dad7ae279c18ae53ce4699fd33d685ddb7e7f46879d2fd953c1'),
    ('lua', 'devel', 'LUA', 'Lua 5.5, Skriptsprache',
     'MIT', 'BIN\\LUA',
     'ff640089921398182ee9b92aefa97662f90c279f8476234360643990e32361d5'),
    ('gnubc', 'unix', 'BC', 'GNU bc 1.02, Rechner mit beliebig vielen Stellen',
     'GPLv2', 'BC',
     '93b5b319cc7261992ea74ee01af739cc1c47539d52910ea57314f5939eba9db9'),
    ('bz2', 'archiver', 'BZIP2', 'bzip2 1.0.8, Packprogramm',
     'BSD-artig', 'BZIP2, BUNZIP2',
     'e191902f36bf529cef97eabd83004d050a874faa7c92a76a795dc92d592a1cbd'),
    ('lynx', 'net', 'LYNX', 'Lynx 2.9, Webbrowser im Textmodus',
     'GPLv2', 'NETZ http://...',
     '29b8763ae9fc27070eb516897d6a7db7c249b5dfe20510275548fb7c71c40b63'),
    ('links', 'net', 'LINKS', 'Links 2.30, Webbrowser, auch mit Bildern',
     'GPLv2', 'NETZ http://...',
     '6997f6044be7a937ef9afa7101b760f0b0ec319b4a79338c3fe1dcc54bfc2457'),
    ('crynwr', 'net', 'NE2000', 'Crynwr, Packet-Treiber f\u00fcr LYNX und LINKS',
     'GPL', 'NE2000 0x60 3 0x300',
     'b5761639a1bf4ad4fa93bfa4643ca62ae46d08412c78d45ae1b5e10d91d0b9c8'),
    ('nansi', 'base', 'NANSI', 'NANSI.SYS 4.0, ANSI-Farben',
     'GPLv2', 'DEVICE=... NANSI.SYS',
     '5e17dfd767e9e4f93206da0cfcf17b03a36dd578417e6fc30a4135a311ac9c56'),
    ('doszip', 'apps', 'DOSZIP', 'Doszip 2.68, Dateimanager mit zwei Fenstern',
     'GPLv2', 'DZ',
     'd1dfa5f050e7282eafb4b8ceca9d1d445629e370994563285ef4cec67f554b37'),
    ('dosview', 'util', 'DOSVIEW', 'DosView 1.7, Bilder ansehen (JPG, PNG, GIF)',
     'MIT', 'DOSVIEW BILD.JPG',
     '017ec6c80a4eb0acac27ed35990b5e8a776b055eee12ca132788d05bd0a9a29e'),
    ('zmiy', 'games', 'ZMIY', 'Zmiy, Schlange im Textmodus',
     'BSD', 'ZMIY',
     'bcfa0602568678a5180787ac19b064e62d131fc586fe67af9b567dddd0f4c464'),
    ('sudoku86', 'games', 'SUDOKU86', 'Sudoku86',
     'BSD', 'SUDOKU86',
     '12c13caecd098748f5a8ace6667bbcacc333da209a70f26e49504fd11cb21eb3'),
    ('vitetris', 'games', 'VITETRIS', 'Vitetris, fallende Steine',
     'BSD', 'TETRIS',
     '53a0be1c42ae9f2cb3e501d9cbf5e4b9d1d829b934966e2ca0d6ab0486dd7843'),
    ('wing', 'games', 'WING', 'Wing, Ballerspiel in SVGA',
     'GPLv2', 'WING',
     'dfafabe3aacb6cdd503b34dcff4b90870a2ed7e2a7373ccf3b257e93f511affd'),
    ('kraptor', 'games', 'KRAPTOR', 'Kraptor, Ballerspiel',
     'MIT', 'KRAPTOR',
     'd14e3a780a488be427dbaa577aef8e878f2d62e8b6ab516902c4e9fc99c929cd'),
    ('mirmagic', 'games', 'MIRMAGIC', 'Mirror Magic, Denkspiel mit Laserstrahl (6.8)',
     'GPLv2', 'MIRROR',
     'e5cba89357adff4fb9bda8847fa81f8616071489fc386f1274cfae7850063998'),
    ('lincrawl', 'games', 'CRAWL', 'Dungeon Crawl 4.0, Rollenspiel',
     'Crawl GPL', 'CRAWL',
     '2ed0e387c74620b639cd7048b10ba3b787a5b6dc972114e130f20e90160ebab4'),
    ('nethack', 'games', 'NETHACK', 'NetHack 3.6.7, Rollenspiel',
     'NetHack GPL', 'NETHACK',
     '79e3f4e0f84a391f6a3488ba9bbb251a581df60996c0bc29822da3afbb6b54c8'),
]

# Auswahlmenue der Setup-CD: Gruppen (deutsch, englisch), darin Programm ->
# (englischer Titel, braucht). Titel hoechstens 50 Zeichen.
GRUPPEN = [
    ('Entwicklung', 'Development', {
        'DEBUG': ('DEBUG 2.51, debugger as in MS-DOS', ''),
        'INSIGHT': ('Insight 1.24, full-screen debugger', ''),
        'NASM': ('NASM 3.02, assembler', ''),
        'FASM': ('flat assembler 1.73', ''),
        'REXX': ('Regina REXX 3.97, scripting language', ''),
        'LUA': ('Lua 5.5, scripting language', '')}),
    ('Werkzeuge', 'Tools', {
        'BC': ('GNU bc 1.02, arbitrary precision calculator', ''),
        'BZIP2': ('bzip2 1.0.8, file compressor', ''),
        'DOSZIP': ('Doszip 2.68, two-pane file manager', ''),
        'DOSVIEW': ('DosView 1.7, image viewer (JPG, PNG, GIF)', ''),
        'NANSI': ('NANSI.SYS 4.0, ANSI colours', '')}),
    ('Netz', 'Network', {
        'LYNX': ('Lynx 2.9, text mode web browser', 'NE2000'),
        'LINKS': ('Links 2.30, web browser, also with images', 'NE2000'),
        'NE2000': ('Crynwr, packet driver for LYNX and LINKS', '')}),
    ('Spiele', 'Games', {
        'ZMIY': ('Zmiy, text mode snake', ''),
        'SUDOKU86': ('Sudoku86', ''),
        'VITETRIS': ('Vitetris, falling blocks', ''),
        'WING': ('Wing, shoot-em-up in SVGA', ''),
        'KRAPTOR': ('Kraptor, shoot-em-up', ''),
        'MIRMAGIC': ('Mirror Magic, laser beam puzzle game', ''),
        'CRAWL': ('Dungeon Crawl 4.0, role-playing game', ''),
        'NETHACK': ('NetHack 3.6.7, role-playing game', '')}),
]
RMDATEIEN = ('INSTALL.CMD', 'LIESMICH.TXT', 'FMPDRV.EXE', 'RMAGIC.EXE', 'RMAGIC.BIN',
             'RMTEST.COM', 'VRMAGIC.SYS')
RMAGIC = ('Hardware der DOS-Box', 'DOS box hardware',
          'ReelMagic, MPEG-Karte f\u00fcr DOS-Spiele', 'ReelMagic, MPEG card for DOS games')

# Nicht mitnehmen: DPMI-Host, Windows-Teile, Namenslisten von FreeDOS
WEG = ('cwsdpmi.exe', 'cwsdpmi.doc', 'cwsdpmi.txt', 'cwsparam.exe', 'lfnfiles.zip',
       'debxxvdd.dll', 'dz.ico', 'dz.pif', 'file_id.diz')

# Crynwr: nur der Treiber der NE2000 (die SMC-Treiber sind nicht frei)
NUR = {'crynwr': ('ne2000.com', 'gpl.doc', 'copying.doc', 'readme.txt')}

# Lizenztext steht nur im Quelltext: Paket -> (Datei, erste, letzte Zeile)
LIZENZ = {'debug': ('src/debug.asm', 'copyright', 'dealings in the software'),
          'lua': ('src/lua.h', '* copyright (c)', 'dealings in the software'),
          'kraptor': ('license', '', '')}

NETZ = '''@ECHO OFF
REM Netz fuer die Box: braucht DEVICE=VNE2000.SYS in der CONFIG.SYS
REM Aus diesem Verzeichnis starten: NETZ http://...  (%s)
..\\NE2000\\NE2000 0x60 3 0x300
SET WATTCP.CFG=.
SET HOME=.
%s
'''

DATEIEN = {
    'LYNX/NETZ.BAT': NETZ % ('LYNX', 'LYNX %1 %2 %3 %4'),
    'LINKS/NETZ.BAT': NETZ % ('LINKS', 'LINKS -g -mode 640x480x64k %1 %2 %3 %4'),
    'LYNX/WATTCP.CFG': 'my_ip = dhcp\n',
}
DATEIEN['LINKS/WATTCP.CFG'] = DATEIEN['LYNX/WATTCP.CFG']

INSTALL = '''@ECHO OFF
REM INSTALL [Ziel] - kopiert die Programme auf die Platte (ohne Quelltexte)
SET ZIEL=%1
IF "%1"=="" SET ZIEL=C:\\ZUSATZ
ECHO Kopiere die Programme nach %ZIEL% ...
XCOPY PROG %ZIEL% /S /E /I /Y
ECHO Fertig. Was wozu da ist, steht in LIESMICH.TXT.
SET ZIEL=
'''

KOPF_SETUP = '''Zusatz-Programme der Setup-CD von AT-DOS
========================================

Diese Programme geh\u00f6ren nicht zu AT-DOS. Sie stammen unver\u00e4ndert aus dem
Archiv von FreeDOS 1.4 (www.freedos.org) und laufen in der DOS-Box.
Jedes hat seine eigene Lizenz; der Text liegt beim Programm oder im
Quelltext, die Quelltexte liegen auf der CD in \\ZUSATZ\\QUELLEN.

Einrichten: Das Setup fragt danach. Sp\u00e4ter auf dem CD-Laufwerk
\\ZUSATZ\\ADDONS aufrufen. Auf der Festplatte liegen sie in \\ZUSATZ.

Programme (Verzeichnis, Aufruf, Lizenz):

'''

KOPF_EN = '''Additional programs on the AT-DOS setup CD
==========================================

These programs are not part of AT-DOS. They come unmodified from the
FreeDOS 1.4 archive (www.freedos.org) and run in the DOS box. Each has its
own licence; the text is next to the program or in its source code, and
the sources are on the CD in \\ZUSATZ\\QUELLEN.

To install: Setup asks for them. Later, run \\ZUSATZ\\ADDONS on the CD
drive. On the hard disk they are in \\ZUSATZ.

Programs (directory, command, licence):

'''

FUSS_EN = '''
Notes
-----
- LYNX and LINKS need a network: enable the lines for the network card,
  TCPIP.SYS and VNE2000.SYS in the CONFIG.SYS of AT-DOS, then run
  NETZ.BAT in the directory of the program.
- NANSI.SYS interprets ANSI colours in the DOS box (e.g. for TETRIS16).
  Add this line to the CONFIG.SYS of the DOS box (\\DOS\\MDOS):
  DEVICE=C:\\ZUSATZ\\NANSI\\NANSI.SYS
- REXX needs a DOS extender called DOS4GW.EXE. The free DOS/32A is
  included under that name ("This product uses DOS/32 Advanced DOS
  Extender technology").
- All programs come without any warranty.
'''

KOPF = '''AT-DOS Zusatz-CD: freie DOS-Programme f\u00fcr die DOS-Box
======================================================

Diese Programme geh\u00f6ren nicht zu AT-DOS. Sie stammen unver\u00e4ndert aus dem
Archiv von FreeDOS 1.4 (www.freedos.org) und laufen in der DOS-Box.
Jedes hat seine eigene Lizenz; der Text liegt beim Programm oder im
Quelltext, die Quelltexte liegen in \\QUELLEN.

Einrichten: auf das CD-Laufwerk wechseln und INSTALL aufrufen, auf Wunsch
mit Ziel (INSTALL D:\\ZUSATZ, sonst C:\\ZUSATZ). Vieles l\u00e4uft auch direkt
von der CD; Spiele und LYNX wollen aber in ihr Verzeichnis schreiben.

Programme (Verzeichnis unter \\PROG, Aufruf, Lizenz):

'''

FUSS = '''
Hinweise
--------
- LYNX und LINKS brauchen Netz: in der CONFIG.SYS von AT-DOS die Zeilen
  f\u00fcr Netzkarte, TCPIP.SYS und VNE2000.SYS einschalten, dann im
  Verzeichnis des Programms NETZ.BAT aufrufen.
- NANSI.SYS wertet ANSI-Farben in der Box aus (etwa f\u00fcr TETRIS16).
  Eintragen:
  DEVICE=C:\\ZUSATZ\\NANSI\\NANSI.SYS in der CONFIG.SYS der Box
  (\\DOS\\MDOS).
- REXX braucht einen DOS-Extender namens DOS4GW.EXE. Beigelegt ist unter
  diesem Namen das freie DOS/32A ("This product uses DOS/32 Advanced DOS
  Extender technology").
- Alle Programme ohne Gew\u00e4hr.
'''


class Fehlt(Exception):
    pass


def hole(paket, gruppe, sha, cache, offline=False):
    f = os.path.join(cache, paket + '.zip')
    if not os.path.exists(f):
        if offline:
            raise Fehlt('%s nicht im Zwischenspeicher' % paket)
        print('  lade', paket, flush=True)
        for n in range(3):
            try:
                with urllib.request.urlopen(URL + gruppe + '/' + paket + '.zip', timeout=60) as r, \
                        open(f + '.neu', 'wb') as o:
                    shutil.copyfileobj(r, o)
                break
            except OSError as e:
                if n == 2:
                    raise Fehlt('%s: %s' % (paket, e))
                time.sleep(5)
        os.replace(f + '.neu', f)
    d = open(f, 'rb').read()
    if hashlib.sha256(d).hexdigest() != sha:
        os.remove(f)
        raise Fehlt('Pruefsumme von %s stimmt nicht' % paket)
    return zipfile.ZipFile(io.BytesIO(d))


def schreibe(ziel, daten):
    os.makedirs(os.path.dirname(ziel), exist_ok=True)
    with open(ziel, 'wb') as f:
        f.write(daten)


def lizenz(daten, datei, von, bis):
    z = zipfile.ZipFile(io.BytesIO(daten))
    n = [x for x in z.namelist() if x.lower() == datei][0]
    zeilen = z.read(n).decode('latin-1').splitlines()
    klein = [x.lower() for x in zeilen]
    a = next(i for i, x in enumerate(klein) if von in x)
    b = next(i for i, x in enumerate(klein) if i > a and bis in x) if bis else len(zeilen)
    return '\r\n'.join(x.strip(' ;*') for x in zeilen[a:b + 1]).encode('latin-1') + b'\r\n'


def text(s):
    return s.replace('\n', '\r\n').encode('cp437')


def programme(tmp, cache, offline=False):
    """PROG und QUELLEN unter tmp anlegen; erst alles holen, dann schreiben"""
    os.makedirs(cache, exist_ok=True)
    zips = [hole(p[0], p[1], p[6], cache, offline) for p in PAKETE]
    for (paket, _, name, _, _, _, _), z in zip(PAKETE, zips):
        quelle = False
        for i in z.infolist():
            t = i.filename.lower().split('/')
            if i.is_dir() or '..' in t:
                continue
            if t[0] == 'source':
                qn = 'DOS32A' if paket == 'dos32a' else name
                rest = [qn] + t[2:]
                if rest == [qn, 'sources.zip']:
                    rest = [qn + '.ZIP']
                    if paket in LIZENZ:
                        schreibe(os.path.join(tmp, 'PROG', name, 'LIZENZ.TXT'),
                                 lizenz(z.read(i), *LIZENZ[paket]))
                schreibe(os.path.join(tmp, 'QUELLEN', *[x.upper() for x in rest]), z.read(i))
                quelle = True
                continue
            if t[0] in ('appinfo', 'nls', 'links') or t[-1] in WEG:
                continue
            if paket in NUR and t[-1] not in NUR[paket]:
                continue
            # bin/x, doc/paket/x, gruppe/paket/... -> \\PROG\\NAME\\...
            rest = t[1:] if t[0] == 'bin' else t[2:]
            if paket == 'dos32a':               # nur der Extender, fuer REXX
                if t[-1] == 'dos32a.exe':
                    rest = ['dos4gw.exe']
                elif t[-1] == 'license':
                    rest = ['dos32a.lic']
                else:
                    continue
            schreibe(os.path.join(tmp, 'PROG', name, *[x.upper() for x in rest]), z.read(i))
        if not quelle:
            sys.exit('mkzusatz.py: %s hat keinen Quelltext' % paket)
    for f, s in DATEIEN.items():
        schreibe(os.path.join(tmp, 'PROG', *f.split('/')), text(s))


def liste(titel=None):
    """Programmliste fuer LIESMICH.TXT; titel: Name -> englischer Titel"""
    s = ''
    for _, _, name, t, liz, ruf, _ in PAKETE:
        if t:
            s += '%-9s %-46s %s\n%-9s %s: %s\n' % (name, titel[name] if titel else t, liz, '',
                                                   'Command' if titel else 'Aufruf', ruf)
    return s


def groesse(d):
    n = [os.path.getsize(os.path.join(p, f)) for p, _, fs in os.walk(d) for f in fs]
    return (sum(n) + 1023) // 1024, len(n)


def zeile(name, d, de, en, braucht=''):
    if max(len(de), len(en)) > 50:
        sys.exit('mkzusatz.py: Titel von %s laenger als 50 Zeichen' % name)
    return '%s|%d|%d|%s|%s|%s\n' % ((name,) + groesse(d) + (de, en, braucht))


def setup(ziel, rmagic, cache, offline):
    """\\ZUSATZ der Setup-CD"""
    lst = ''
    try:
        programme(ziel, cache, offline)
    except Fehlt as e:
        # ::warning:: zeigt GitHub auf der Seite des Laufs an
        print('::warning::Setup-CD ohne FreeDOS-Programme: %s' % e)
    else:
        de = {p[2]: p[3] for p in PAKETE if p[3]}
        en = {n: t[0] for g in GRUPPEN for n, t in g[2].items()}
        if set(de) != set(en):
            sys.exit('mkzusatz.py: GRUPPEN und PAKETE passen nicht zusammen: %s' % (set(de) ^ set(en)))
        for gde, gen, namen in GRUPPEN:
            lst += '*%s|%s\n' % (gde, gen)
            for n, (t, braucht) in namen.items():
                lst += zeile(n, os.path.join(ziel, 'PROG', n), de[n], t, braucht)
        schreibe(os.path.join(ziel, 'LIESMICH.TXT'), text(KOPF_SETUP + liste() + FUSS))
        schreibe(os.path.join(ziel, 'README.TXT'), text(KOPF_EN + liste(en) + FUSS_EN))
    if rmagic:
        d = os.path.join(ziel, 'RMAGIC')
        for f in RMDATEIEN:
            schreibe(os.path.join(d, f), open(os.path.join(rmagic, f), 'rb').read())
        lst += '*%s|%s\n' % RMAGIC[:2] + zeile('RMAGIC', d, *RMAGIC[2:])
    schreibe(os.path.join(ziel, 'ADDONS.LST'), text(lst))
    print('  \\ZUSATZ: %d KB in %d Dateien' % groesse(ziel))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('image', nargs='?')
    ap.add_argument('--cache', default='build/zusatz')
    ap.add_argument('--baum')
    ap.add_argument('--setup')
    ap.add_argument('--rmagic')
    ap.add_argument('--offline', action='store_true')
    a = ap.parse_args()
    if a.setup:
        setup(a.setup, a.rmagic, a.cache, a.offline)
        return
    if not a.image:
        ap.error('ABBILD.iso fehlt')
    tmp = a.baum or tempfile.mkdtemp()
    if os.path.isdir(tmp) and os.listdir(tmp):
        sys.exit('mkzusatz.py: %s ist nicht leer' % tmp)
    try:
        programme(tmp, a.cache, a.offline)
    except Fehlt as e:
        sys.exit('mkzusatz.py: %s' % e)
    schreibe(os.path.join(tmp, 'INSTALL.CMD'), text(INSTALL))
    schreibe(os.path.join(tmp, 'LIESMICH.TXT'), text(KOPF + liste() + FUSS))
    subprocess.check_call([sys.executable, os.path.join(os.path.dirname(__file__), 'mkiso.py'),
                           a.image, '--tree', tmp, '--label', 'ATDOS_ZUSATZ'])
    if not a.baum:
        shutil.rmtree(tmp)


if __name__ == '__main__':
    main()
