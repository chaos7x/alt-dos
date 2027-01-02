# SPDX-License-Identifier: GPL-2.0-or-later
"""rdr16.py LESER.RDR ANZAHL FILM ... [-s ERSTER]: den fertigen Dateileser
(16-Bit-Code aus build/, nicht die Linux-Fassung wie leserfuzz.py) in einem
Prozessor-Emulator (pip: unicorn) mit verfaelschten Filmen laufen lassen.

So zeigen sich auch Fehler, die es nur mit 16-Bit-Zahlen gibt. Zustand, Puffer,
Auftrag und Stapel sind genau so gross, wie AT-DOS sie gibt; jeder Zugriff
dahinter, jeder Schreibzugriff auf den Code, ein Stueck groesser als der Puffer
und alles ueber 20 Sekunden je Aufruf wird gemeldet. Die Datei dazu bleibt im
Arbeitsverzeichnis liegen. ANZAHL 0: nur die heilen Dateien."""
import os, random, struct, sys, time
from multiprocessing import Pool
from unicorn import *
from unicorn.x86_const import *

PG = 0x1000
CODE, STATE, BUF, REQ, STK, RET = 0x10000, 0x30000, 0x50000, 0x60000, 0x70000, 0x80000
STACK = 3072                        # so viel bleibt einem Thread des Players
MINBUF = 0x7000
RD_INFO, RD_OPEN, RD_NEXT, RD_SEEK, RD_TRACK, RD_SEEKT = range(6)
muster = (b"\xff" * 4, b"\x7f\xff\xff\xff", b"\0" * 4, b"\x80\0\0\0", b"\0\1\0\0", b"\0\0\xff\xff",
          b"\xff\xff\0\0", b"\0\0\x80\0", b"\xff\x7f\0\0")


class Fehler(Exception):
    pass


def code_of(path):
    d = open(path, "rb").read()
    n = struct.unpack_from("<I", d, 0x3C)[0]
    w = lambda o: struct.unpack_from("<H", d, n + o)[0]
    assert d[n:n + 2] == b"NE" and w(0x1C) == 1
    off, ln, fl, _ = struct.unpack_from("<4H", d, n + w(0x22))
    off <<= w(0x32)
    ln = ln or 65536
    assert not fl & 0x101
    e = n + w(4)                    # Eingangstabelle: ein Eingang, festes Segment
    assert d[e] >= 1 and d[e + 1] == 1
    return d[off:off + ln], struct.unpack_from("<H", d, e + 3)[0]


class Leser:
    def __init__(self, path):
        code, self.entry = code_of(path)
        code = code.replace(b"\x9a\0\0\x23\0", b"\xcd\x80\x90\x90\x90")     # FAPI
        u = self.u = Uc(UC_ARCH_X86, UC_MODE_16)
        u.mem_map(CODE, 0x10000, UC_PROT_READ | UC_PROT_EXEC)
        u.mem_write(CODE, code)
        u.mem_map(RET, PG)
        self.ends = {}
        self.stk = self.block(STK, STACK)
        self.req = self.block(REQ, 128)     # struct rdr_req
        self.buf = self.block(BUF, MINBUF)
        u.hook_add(UC_HOOK_INTR, self.fapi)
        u.hook_add(UC_HOOK_MEM_INVALID, self.bad)
        self.why = None
        self.state = 0
        self.data, self.pos = b"", 0
        self.call(RD_INFO, state=0, bufsize=164)
        abi, size = struct.unpack("<HH", bytes(u.mem_read(self.buf, 4)))
        self.size = size
        self.state = self.block(STATE, size)

    def block(self, at, n):             # Ende genau vor einer Luecke
        m = (n + PG - 1) & -PG
        self.u.mem_map(at, m)
        return at + ((m - n) & ~15)

    def bad(self, u, art, adr, n, v, x):
        self.why = "Zugriff %d auf %05X bei %04X" % (art, adr, u.reg_read(UC_X86_REG_IP))
        return False

    def fapi(self, u, nr, x):
        r = u.reg_read
        ax, ds, cx, dx = r(UC_X86_REG_AX), r(UC_X86_REG_DS), r(UC_X86_REG_CX), r(UC_X86_REG_DX)
        if nr != 0x80:
            self.why = "Ausnahme %d bei %04X" % (nr, r(UC_X86_REG_IP))
            u.emu_stop()
            return
        res = 0
        if ax == 0x0F:
            k = self.data[self.pos:self.pos + dx]
            lin = ds * 16 + cx
            if cx + dx > 65536:
                self.why = "Lesen ueber 64 KB"
                return u.emu_stop()
            try:
                u.mem_read(lin, max(dx, 1))      # AT-DOS prueft den ganzen Bereich
            except UcError:
                self.why = "FAPI_READ %04X Byte nach %05X, zu weit" % (dx, lin)
                return u.emu_stop()
            u.mem_write(lin, k)
            self.pos += len(k)
            res = len(k)
            self.lesen += 1
        elif ax in (0x2C, 0x78):
            lo, hi = struct.unpack("<II", bytes(u.mem_read(ds * 16 + cx, 8)))
            p = lo | (hi << 32 if ax == 0x78 else 0)
            p += (0, self.pos, len(self.data))[dx]
            self.pos = p
            u.mem_write(ds * 16 + cx, struct.pack("<II", p & 0xFFFFFFFF, p >> 32)[:4 if ax == 0x2C else 8])
        elif ax == 0x50:
            res = int(time.time() * 100) & 0xFFFF
        elif ax != 4:
            self.why = "FAPI %02X?" % ax
            return u.emu_stop()
        u.reg_write(UC_X86_REG_AX, res)

    def call(self, fn, **k):
        u = self.u
        f = dict(flags=0, bufsize=MINBUF, track=0, pace=0, mask=0, pts=0, now=0, pos=0)
        f.update(k)
        st = f.get("state", self.state)
        q = bytearray(u.mem_read(self.req, 128)) if fn not in (RD_INFO, RD_OPEN) else bytearray(128)
        struct.pack_into("<HHH", q, 0, 124, fn, 5)
        if fn == RD_OPEN:
            struct.pack_into("<H", q, 6, f["flags"])
        far = lambda a: (a & 15) | (a >> 4) << 16
        struct.pack_into("<IIH", q, 8, far(st), far(self.buf), f["bufsize"])
        if fn == RD_SEEK:
            struct.pack_into("<I", q, 34, f["pos"])
        if fn in (RD_TRACK, RD_SEEKT):
            struct.pack_into("<H", q, 44, f["track"])
        struct.pack_into("<H", q, 48, f["pace"])
        struct.pack_into("<I", q, 50, f["mask"])
        if fn == RD_SEEKT:
            struct.pack_into("<Q", q, 54, f["pts"])
        struct.pack_into("<I", q, 62, f["now"])
        u.mem_write(self.req, bytes(q))
        sp = STACK - 8
        u.mem_write(self.stk + sp, struct.pack("<HHI", 0, RET >> 4, far(self.req)))
        w = u.reg_write
        w(UC_X86_REG_SS, self.stk >> 4)
        w(UC_X86_REG_ESP, sp)
        w(UC_X86_REG_DS, self.req >> 4)
        w(UC_X86_REG_ES, 0)
        w(UC_X86_REG_EFLAGS, 2)
        w(UC_X86_REG_CS, CODE >> 4)
        self.why = None
        self.lesen = 0
        t = time.time()
        try:
            u.emu_start(CODE + self.entry, RET, timeout=20000000)
        except UcError as e:
            raise Fehler("fn %d: %s (%s)" % (fn, self.why, e))
        if self.why:
            raise Fehler("fn %d: %s" % (fn, self.why))
        if time.time() - t > 19:
            raise Fehler("fn %d: haengt, %d Lesezugriffe, CS:IP %04X" % (fn, self.lesen, u.reg_read(UC_X86_REG_IP)))
        if u.reg_read(UC_X86_REG_SP) != STACK:
            raise Fehler("fn %d: Stapel verschoben" % fn)
        q = bytes(u.mem_read(self.req, 128))
        self.off, self.len, self.chans = struct.unpack_from("<HHH", q, 18)
        self.ntracks, self.track, self.pflags = struct.unpack_from("<HHH", q, 44 - 2)
        self.flags = struct.unpack_from("<H", q, 6)[0]
        if fn in (RD_OPEN, RD_TRACK) and self.off + self.len > MINBUF and self.ret_ok():
            raise Fehler("fn %d: Angaben %u+%u ausserhalb" % (fn, self.off, self.len))
        if fn == RD_NEXT and self.len > f["bufsize"]:
            raise Fehler("Stueck von %u Byte" % self.len)
        return u.reg_read(UC_X86_REG_AX)

    def ret_ok(self):
        return self.u.reg_read(UC_X86_REG_AX) == 0

    def film(self, data, r, n):
        self.data, self.pos = data, 0
        self.u.mem_write(self.state, bytes(self.size))
        if self.call(RD_OPEN, flags=r.randrange(2) if n < 9999 else 1):
            return 0
        nt = self.ntracks
        for i in range(min(nt, 40)):
            self.call(RD_TRACK, track=i)
        k = 0
        for lauf in range(4):
            m = r.choice((0, 0, 1, 2, 3))
            for _ in range(n):
                if self.call(RD_NEXT, mask=m, now=r.choice((0, 0, 1000, 100000))) or not self.len:
                    break
                k += self.len
            if nt and r.randrange(4):
                self.call(RD_SEEKT, track=r.randrange(nt), pts=r.choice((0, 10, 50, 2000, 60000, 1 << 31, (1 << 40) + 5)))
            else:
                self.call(RD_SEEK, pos=r.choice((0, 1000, 50000, 100000, 1 << 31)))
        return k


def verfaelscht(f, s):
    r = random.Random(s)
    d = bytearray(open(f, "rb").read())
    art = s % 6
    vorn = s & 8
    if art == 0:
        del d[r.randrange(1, len(d) + 1):]
    else:
        for _ in range(r.choice((1, 2, 4, 40, 400))):
            i = r.randrange(min(len(d), r.choice((200, 1000, 6000))) if vorn else len(d))
            if f.endswith(("mp4", "mov", "m4a", "mxf")) and not vorn and s & 16:
                i = len(d) - 1 - r.randrange(min(len(d), 20000))
            if art in (2, 4):
                m = r.choice(muster)
                if r.randrange(2):
                    m = m[::-1]
                m = m[:r.choice((2, 4, 4))]
                d[i:i + len(m)] = m[:len(d) - i]
            else:
                d[i] = r.choice((0, 255, 127, 128, r.randrange(256)))
        if art == 3 and d:
            i = r.randrange(len(d))
            del d[i:i + r.randrange(1, 5000)]
    return bytes(d)


def lauf(a):
    rdr, f, s = a
    L = lauf.__dict__.get(rdr) or Leser(rdr)
    lauf.__dict__[rdr] = L
    try:
        d = open(f, "rb").read() if s < 0 else verfaelscht(f, s)
        k = L.film(d, random.Random(s), 9999 if s < 0 else 60)
        return (f, s, None, k)
    except Fehler as e:
        lauf.__dict__.pop(rdr)
        return (f, s, str(e), 0)


if __name__ == "__main__":
    av = sys.argv[1:]
    ab = 0
    if "-s" in av:
        i = av.index("-s")
        ab = int(av[i + 1])
        del av[i:i + 2]
    rdr, anzahl, filme = av[0], int(av[1]), av[2:]
    name = os.path.basename(rdr).split(".")[0]
    jobs = [(rdr, f, -1) for f in filme] + [(rdr, filme[s % len(filme)], s) for s in range(ab, ab + anzahl)]
    n = 0
    with Pool() as p:
        for f, s, e, k in p.imap_unordered(lauf, jobs, 4):
            if s < 0:
                print("%s: heil, %d Byte%s" % (os.path.basename(f), k, " " + e if e else ""))
            if e:
                n += 1
                print(name, os.path.basename(f), s, e, flush=True)
                if s >= 0 and n < 20:
                    open("%s_%d%s" % (name, s, os.path.splitext(f)[1]), "wb").write(verfaelscht(f, s))
    print("%s: %d Filme, %d Fehler in %d Laeufen" % (name, len(filme), n, len(jobs)))
    sys.exit(n > 0)
