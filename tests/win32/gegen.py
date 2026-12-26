#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Gegenstelle fuer W32NTEST.EXE (docs/WIN32S.md "Stand WSOCK32")

    gegen.py [Adresse]          Vorgabe 127.0.0.1 (QEMU: 10.0.2.2 im Gast)

TCP 7701 Echo ("!..." erst nach 0,5 s), 7702 nimmt alles an und nennt Laenge
und Summe, 7703 schickt 100.000 Byte, UDP 7701 Echo. 7799 bleibt frei.
"""
import socketserver
import sys
import threading
import time


def summe(b):
    x = 0
    for c in b:
        x = (x * 33 + c) & 0xFFFFFFFF
    return x


class Echo(socketserver.BaseRequestHandler):
    def handle(self):
        while (b := self.request.recv(4096)):
            if b[:1] == b'!':
                time.sleep(0.5)
            self.request.sendall(b)


class Nimm(socketserver.BaseRequestHandler):
    def handle(self):
        b = b''
        while (x := self.request.recv(65536)):
            b += x
        self.request.sendall(b'%d %08X' % (len(b), summe(b)))


class Gib(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.sendall(bytes((i * 13 + (i >> 9)) & 255 for i in range(100000)))


class Paket(socketserver.BaseRequestHandler):
    def handle(self):
        self.request[1].sendto(self.request[0], self.client_address)


if __name__ == '__main__':
    ad = sys.argv[1] if len(sys.argv) > 1 else '127.0.0.1'
    socketserver.TCPServer.allow_reuse_address = True
    ds = [socketserver.ThreadingTCPServer((ad, p), h) for p, h in ((7701, Echo), (7702, Nimm), (7703, Gib))]
    ds.append(socketserver.UDPServer((ad, 7701), Paket))
    for d in ds:
        d.daemon_threads = True
        threading.Thread(target=d.serve_forever).start()
