# SPDX-License-Identifier: GPL-2.0-or-later
# part.py ABBILD NR ZIEL : loest eine Partition heraus (0 bis 3)
import struct,sys
f=open(sys.argv[1],'rb'); m=f.read(512); i=int(sys.argv[2]); s,n=struct.unpack_from('<II',m,446+16*i+8); f.seek(s*512); open(sys.argv[3],'wb').write(f.read(n*512)); print(s,n,hex(m[446+16*i+4]))
