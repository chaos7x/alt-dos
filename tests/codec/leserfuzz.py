# SPDX-License-Identifier: GPL-2.0-or-later
"""leserfuzz.py LESER ANZAHL FILM ... : Dateileser (codec/rd/LESER.c) mit
verfaelschten Filmen unter ASAN/UBSAN laufen lassen (Linux, gcc -m32).
Gemeldet werden Zugriffe ausserhalb, Ueberlaeufe und alles ueber 60 Sekunden;
die Datei dazu bleibt im Arbeitsverzeichnis liegen."""
import os, random, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

hier = os.path.dirname(os.path.abspath(__file__))
leser, anzahl, filme = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
tmp = tempfile.mkdtemp()
prog = tmp + "/lauf"
subprocess.run(["gcc", "-m32", "-w", "-O1", "-g", "-fsanitize=address,undefined",
                "-fno-sanitize=alignment,shift", hier + "/rdump.c",
                "%s/../../codec/rd/%s.c" % (hier, leser), "-o", prog], check=True)
filme = [f for f in filme if 0 < os.path.getsize(f) < 3000000]
muster = (b"\xff" * 4, b"\x7f\xff\xff\xff", b"\0" * 4, b"\x80\0\0\0")


def lauf(s):
    f = filme[s % len(filme)]
    r = random.Random(s)
    d = bytearray(open(f, "rb").read())
    art = s % 5
    n = min(len(d), 6000) if s & 8 else len(d)
    if art == 0:
        d = d[:r.randrange(1, len(d) + 1)]
    else:
        for _ in range(r.choice((1, 4, 40, 400))):
            i = r.randrange(n)
            if f.endswith("mp4") and not s & 8:     # moov liegt oft am Ende
                i = len(d) - 1 - r.randrange(min(len(d), 20000))
            d[i] = r.choice((0, 255, 127, 128, r.randrange(256)))
            if art == 2:
                d[i:i + 4] = r.choice(muster)[:len(d) - i]
        if art == 3:
            i = r.randrange(len(d))
            del d[i:i + r.randrange(1, 5000)]
    n = "%s/%s_%d%s" % (tmp, leser, s, os.path.splitext(f)[1])
    open(n, "wb").write(d)
    spur = r.choice(([], ["0"], ["1"], ["0", "0"], ["0", "700"], ["0", "2500"], ["1", "1500"]))
    try:
        p = subprocess.run([prog, n] + spur, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                           timeout=60, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        e = p.stderr.decode("latin1")
        was = [z for z in e.splitlines() if "runtime error" in z or "ERROR: Add" in z or " #0" in z]
        if p.returncode < 0:
            was.append("Signal %d" % -p.returncode)
    except subprocess.TimeoutExpired:
        was = ["haengt"]
    if was:
        print(f, s, spur, was[:3], flush=True)
        shutil.move(n, ".")
    else:
        os.unlink(n)
    return bool(was)


with ThreadPoolExecutor(os.cpu_count()) as pool:
    fehler = sum(pool.map(lauf, range(anzahl)))
print("%s: %d Filme, %d Fehler in %d Laeufen" % (leser, len(filme), fehler, anzahl))
shutil.rmtree(tmp)
sys.exit(fehler > 0)
