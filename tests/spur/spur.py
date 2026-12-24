# SPDX-License-Identifier: GPL-2.0-or-later
# SPUR.BIN lesbar ausgeben: python3 spur.py SPUR.BIN
import struct,sys
d=open(sys.argv[1],'rb').read()
for i in range(0,len(d),64):
    r=d[i:i+64]; w=struct.unpack('<13H',r[:26])
    t=''.join(chr(c) if 32<=c<127 else '.' for c in r[32:64])
    print('%02X ax%04X bx%04X cx%04X dx%04X es%04X di%04X ds%04X -> ax%04X bx%04X cx%04X dx%04X fl%04X'%w, t)
