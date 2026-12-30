# SPDX-License-Identifier: GPL-2.0-or-later
"""dienste.py PORT : HTTP (PORT) und FTP (PORT+1) mit den Sonderfaellen fuer
web.sh. Schreibt mit, was die Programme schicken."""
import socket,struct,sys,threading,time
P=int(sys.argv[1])
def log(*a): print(*a,flush=True)
def listen(p):
    l=socket.socket(); l.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); l.bind(('127.0.0.1',p)); l.listen(5); return l
def rst(c): c.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('ii',1,0)); c.close()
def http(c):
    h=b''
    while b'\r\n\r\n' not in h:
        d=c.recv(4096)
        if not d: return c.close()
        h+=d
    z=h.split(b'\r\n')[0].decode().split(); w=z[1]; log('HTTP',z[0],w[:60],len(w))
    ok=lambda t:b'HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n'%len(t)+t
    to=lambda l:b'HTTP/1.1 302 Found\r\nLocation: '+l.encode()+b'\r\nContent-Length: 0\r\n\r\n'
    if w=='/a/rel': c.sendall(to('neu/datei'))
    elif w=='/a/hoch': c.sendall(to('../oben?x=1#teil'))
    elif w=='/a/dop': c.sendall(to('//10.0.2.2:%d/gut'%P))
    elif w=='/lang': c.sendall(to('/'+'x'*300))
    elif w=='/hint': c.sendall(b'HTTP/1.1 103 Early Hints\r\nLink: </a>\r\n\r\n'); time.sleep(.3); c.sendall(ok(b'nach103\r\n'))
    elif w=='/reset': c.sendall(b'HTTP/1.1 200 OK\r\n\r\n'+b'halb\r\n'*50); time.sleep(1); return rst(c)
    elif w=='/warte': time.sleep(9); c.sendall(ok(b'spaet\r\n'))
    else: c.sendall(ok(b'gut '+w[:20].encode()+b'\r\n'))
    c.close()
def ftp(c):
    say=lambda t:c.sendall(t.encode()+b'\r\n'); f=c.makefile('rb'); p=None; act=None; say('220 da')
    def data(b,ab=0):
        say('150 los')
        d=p.accept()[0] if p else None
        if not d: return say('425 aktiv geht hier nicht')
        try: d.sendall(b)
        except OSError: pass
        if ab: time.sleep(1); rst(d); say('226 fertig (gelogen)')
        else: d.close(); say('226 fertig')
    for z in f:
        z=z.decode('latin-1').strip(); log('FTP',z); k,_,a=z.partition(' '); k=k.upper()
        if k=='USER': say('331 Kennwort')
        elif k=='PASS': say('230 ok')
        elif k=='PASV': p=listen(0); n=p.getsockname()[1]; say('227 ok (10,0,2,2,%d,%d)'%(n>>8,n&255))
        elif k in('PORT','EPRT'): p=None; say('200 ok')
        elif k=='RETR':
            if a=='fehlt.txt': say('550 gibt es nicht')
            elif a=='halb.txt': data(b'x'*3000,1)
            else: data(b'Inhalt von '+a.encode()+b'\r\n')
        elif k=='NLST': data(b''.join(b'datei%04d.txt\r\n'%i for i in range(600)))
        elif k=='STOR': say('150 los'); d=p.accept()[0]; n=0
        elif k=='QUIT': say('221 tschuess'); break
        else: say('200 ok')
        if k=='STOR':
            while (b:=d.recv(4096)): n+=len(b)
            log('  bekommen',n); say('226 ok')
    c.close()
def serve(l,f):
    while 1: threading.Thread(target=f,args=(l.accept()[0],),daemon=True).start()
threading.Thread(target=serve,args=(listen(P+1),ftp),daemon=True).start(); serve(listen(P),http)
