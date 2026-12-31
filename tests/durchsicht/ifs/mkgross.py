# SPDX-License-Identifier: GPL-2.0-or-later
# mkgross.py ABBILD SEKTOREN : leere Platte (belegt nichts), eine Partition 07h ab Sektor 63
import struct,sys
n=int(sys.argv[2])
with open(sys.argv[1],'wb') as f:
    f.truncate((63+n)*512); m=bytearray(512)
    m[446:462]=b'\0\1\1\0\7\xfe\xff\xff'+struct.pack('<II',63,n); m[510:]=b'\x55\xaa'; f.write(m)
