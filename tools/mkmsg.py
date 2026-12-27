#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Meldungsdatei fuer OS/2 1.x (wie MKMSGF): Text -> .MSG.

    mkmsg.py eingabe.txt ausgabe.msg

Eingabe (UTF-8): erste Zeile ohne Semikolon = Kennung (3 Zeichen, "SYS"),
danach je Meldung "SYS0002E: Text", weitere Zeilen gehoeren dazu. Art: E
Fehler, W Warnung, H Hilfe, I Hinweis, P Frage. Luecken in den Nummern
werden mit "?" gefuellt. Ausgabe CP437, Zeilenende CR LF; endet eine
Meldung mit %0, folgt kein Zeilenwechsel. Gelesen von os2/msg.c.
"""
import re
import struct
import sys


def main():
    src, dst = sys.argv[1:3]
    lines = [z.rstrip('\r\n') for z in open(src, encoding='utf-8')]
    lines = [z for z in lines if not z.startswith(';')]
    comp = lines.pop(0).strip()
    if len(comp) != 3:
        sys.exit('mkmsg: Kennung "%s" hat nicht 3 Zeichen' % comp)
    msgs, cur = {}, None
    for z in lines:
        m = re.match(re.escape(comp) + r'(\d{4})([EWHIP]): ?(.*)$', z)
        if m:
            cur = int(m.group(1))
            if cur in msgs:
                sys.exit('mkmsg: %s%04d doppelt' % (comp, cur))
            msgs[cur] = [m.group(2), m.group(3)]
        elif cur is not None and z:
            msgs[cur][1] += '\r\n' + z
        elif z:
            sys.exit('mkmsg: Text vor der ersten Meldung: ' + z)
    first, last = min(msgs), max(msgs)
    body = []
    for n in range(first, last + 1):
        art, text = msgs.get(n, ('?', ''))
        if text.endswith('%0'):
            text = text[:-2] + '%0'
        elif art != '?':
            text += '\r\n'
        body.append(art.encode() + text.encode('cp437'))
    size = 31 + 2 * len(body)
    wide = size + sum(map(len, body)) > 0xFFFF
    if wide:
        size = 31 + 4 * len(body)
    head = b'\xffMKMSGF\0' + comp.encode() + struct.pack(
        '<HHBHHH', len(body), first, 0 if wide else 1, 2, 31, 0)
    head += bytes(31 - len(head))
    idx, at = b'', size
    for b in body:
        idx += struct.pack('<L' if wide else '<H', at)
        at += len(b)
    open(dst, 'wb').write(head + idx + b''.join(body))


if __name__ == '__main__':
    main()
