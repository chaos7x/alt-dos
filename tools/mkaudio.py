#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Klangbeispiele fuer \\DEMO erzeugen: mkaudio.py ZIELVERZEICHNIS

KLANG.WAV  Akkord-Arpeggio C-E-G-C, 11025 Hz, 8 Bit mono (PLAY, digital)
ODE.MID    "Ode an die Freude" (Beethoven, gemeinfrei) mit Bass, Format 1
ODE.IMF    dieselbe Melodie als AdLib-Registerfolge (560 Hz) fuer den OPL
"""
import math, struct, sys, wave

out = sys.argv[1]

# ---- WAV ----------------------------------------------------------------
rate = 11025
data = bytearray()
for i, note in enumerate((60, 64, 67, 72)):
    f = 440 * 2 ** ((note - 69) / 12)
    for k in range(int(rate * 0.5)):
        t = k / rate
        env = math.exp(-3 * t)
        v = sum(math.sin(2 * math.pi * f * h * t) / h for h in (1, 2, 3)) * 0.45 * env
        data.append(max(0, min(255, int(128 + v * 127))))
w = wave.open(out + '/KLANG.WAV', 'wb')
w.setnchannels(1); w.setsampwidth(1); w.setframerate(rate)
w.writeframes(bytes(data)); w.close()

# ---- Melodie (Viertel = 1) ----------------------------------------------
E, F, G, A, D, C, B = 64, 65, 67, 69, 62, 60, 59
mel = [(E,1),(E,1),(F,1),(G,1),(G,1),(F,1),(E,1),(D,1),(C,1),(C,1),(D,1),(E,1),(E,1.5),(D,.5),(D,2),
       (E,1),(E,1),(F,1),(G,1),(G,1),(F,1),(E,1),(D,1),(C,1),(C,1),(D,1),(E,1),(D,1.5),(C,.5),(C,2)]
bass = [(48,4),(43,4),(48,4),(43,2),(43,2),(48,4),(43,4),(48,4),(43,2),(48,2)]

def vlq(n):
    b = [n & 0x7F]; n >>= 7
    while n:
        b.insert(0, (n & 0x7F) | 0x80); n >>= 7
    return bytes(b)

div = 240
def track(notes, ch, prog, vel):
    ev = vlq(0) + bytes([0xC0 | ch, prog])
    for n, d in notes:
        ev += vlq(0) + bytes([0x90 | ch, n, vel]) + vlq(int(d * div * 0.9)) + bytes([0x80 | ch, n, 0])
        ev += vlq(int(d * div) - int(d * div * 0.9)) + bytes([0xB0 | ch, 0x50, 0])   # Luecke
    ev += vlq(0) + bytes([0xFF, 0x2F, 0])
    return b'MTrk' + struct.pack('>I', len(ev)) + ev

t0 = vlq(0) + bytes([0xFF, 0x51, 3]) + (500000).to_bytes(3, 'big') + vlq(0) + bytes([0xFF, 0x2F, 0])
mid = b'MThd' + struct.pack('>IHHH', 6, 1, 3, div) + b'MTrk' + struct.pack('>I', len(t0)) + t0
mid += track(mel, 0, 0, 100) + track(bass, 1, 32, 80)
open(out + '/ODE.MID', 'wb').write(mid)

# ---- IMF (560 Hz, Kanal 0 Melodie, Kanal 1 Bass) ------------------------
def fnum(n):
    f = 440 * 2 ** ((n - 69) / 12)
    for b in range(8):
        fn = round(f * 2 ** (20 - b) / 49716)
        if fn <= 1023:
            return fn, b
    return 1023, 7

regs = []
def r(reg, val, delay=0):
    regs.append(struct.pack('<BBH', reg, val, delay))
r(0x01, 0x20)
for c, op in ((0, 0), (1, 1)):          # Instrument: weiches Klavier
    r(0x20 + op, 0x01); r(0x23 + op, 0x01); r(0x40 + op, 0x1C); r(0x43 + op, 0x00)
    r(0x60 + op, 0xF3); r(0x63 + op, 0xF2); r(0x80 + op, 0x34); r(0x83 + op, 0x45)
    r(0xC0 + c, 0x0A)
q = 280                                  # Viertel = 0,5 s = 280 Takte
ev = []                                  # (Zeit, Kanal, Note, an)
t = 0
for n, d in mel:
    ev.append((t, 0, n, 1)); ev.append((t + int(d * q * 0.9), 0, n, 0)); t += int(d * q)
t = 0
for n, d in bass:
    ev.append((t, 1, n, 1)); ev.append((t + int(d * q * 0.9), 1, n, 0)); t += int(d * q)
ev.sort(key=lambda e: (e[0], e[3]))
for i, (t, c, n, on) in enumerate(ev):
    fn, b = fnum(n)
    nxt = ev[i + 1][0] if i + 1 < len(ev) else t + 280
    if on:
        r(0xA0 + c, fn & 0xFF)
    r(0xB0 + c, (0x20 if on else 0) | (b << 2) | (fn >> 8), nxt - t)
body = b''.join(regs)
open(out + '/ODE.IMF', 'wb').write(struct.pack('<H', len(body)) + body)

# ---- Systemklaenge (Klang der Systemsteuerung, WIN.INI [sounds]) --------
# Eigene, hier berechnete Klaenge (keine fremden Dateien): 22050 Hz, 8 Bit
# mono, nach \DOS. Vorgaben in gui/ini.c (v_snd).
srate = 22050

def note(n):
    return 440 * 2 ** ((n - 69) / 12)

def tone(buf, start, f, dur, amp=0.5, decay=4.0, parts=((1, 1),), attack=0.004):
    s0 = int(start * srate)
    n = int(dur * srate)
    if len(buf) < s0 + n:
        buf.extend([0.0] * (s0 + n - len(buf)))
    for k in range(n):
        t = k / srate
        env = math.exp(-decay * t) * min(1.0, t / attack)
        if k > n - 200:                   # sanft enden, kein Knacken
            env *= (n - k) / 200
        v = 0.0
        for m, a in parts:
            v += a * math.sin(2 * math.pi * f * m * t)
        buf[s0 + k] += v * amp * env

def save(name, buf):
    peak = max(1e-9, max(abs(x) for x in buf))
    g = 0.85 / peak if peak > 0.85 else 1.0
    d = bytes(max(0, min(255, int(round(128 + x * g * 127)))) for x in buf)
    w = wave.open(out + '/' + name, 'wb')
    w.setnchannels(1); w.setsampwidth(1); w.setframerate(srate)
    w.writeframes(d); w.close()

glocke = ((1, 1), (2.76, 0.35), (5.4, 0.15))       # Glocke: unharmonisch
weich = ((1, 1), (2, 0.3), (3, 0.12))

b = []; tone(b, 0, note(88), 0.7, 0.6, 6.5, glocke)
save('GLOCKE.WAV', b)                               # Standard
b = []
for n in (72, 76, 79):
    tone(b, 0, note(n), 0.9, 0.3, 4.0, weich)
save('HINWEIS.WAV', b)                              # Hinweis (Ausrufezeichen)
b = []; tone(b, 0, note(67), 0.22, 0.45, 3, weich); tone(b, 0.2, note(62), 0.5, 0.5, 5, weich)
tone(b, 0.2, note(55), 0.5, 0.3, 5, weich)
save('STOPP.WAV', b)                                # Kritischer Abbruch
b = []; tone(b, 0, note(72), 0.2, 0.45, 4, weich); tone(b, 0.17, note(79), 0.45, 0.45, 5, weich)
save('FRAGE.WAV', b)                                # Frage
b = []
for i, n in enumerate((88, 91, 96)):
    tone(b, i * 0.07, note(n), 0.45, 0.35, 8, glocke)
save('STERN.WAV', b)                                # Sternchen (Information)
b = []
for i, n in enumerate((60, 64, 67, 72)):
    tone(b, i * 0.12, note(n), 1.4 - i * 0.12, 0.22, 2.2, weich)
tone(b, 0.48, note(76), 0.95, 0.18, 2.5, weich); tone(b, 0.48, note(48), 0.95, 0.22, 2.0, weich)
save('ATSTART.WAV', b)                              # Start der Oberflaeche
b = []
for i, n in enumerate((72, 67, 64, 60)):
    tone(b, i * 0.14, note(n), 1.2 - i * 0.14, 0.24, 2.8, weich)
tone(b, 0.42, note(48), 0.8, 0.2, 3.0, weich)
save('ATENDE.WAV', b)                               # Ende der Oberflaeche
