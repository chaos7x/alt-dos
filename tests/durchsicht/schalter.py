# SPDX-License-Identifier: GPL-2.0-or-later
# schalter.py CONFIG.SYS : schaltet Treiberzeilen ein: ON="AIC7XXX.SYS NCR5380.SYS"
# (REM faellt weg), OFF="SB16.SYS" (REM davor), OPT=/LINE (Schalter dazu), NET=NE2000.SYS (dazu TCPIP), PCOPT=/V (PCMCIA)
import sys,os,re
f=sys.argv[1]; s=open(f,'rb').read(); e=lambda n:os.environ.get(n,'').encode()
def an(x,opt=b''):
    global s
    s,n=re.subn(rb'(?m)^REM ((?:BASEDEV|DEVICE)='+re.escape(x)+rb')',lambda m:m.group(1)+opt,s,count=1)
    if not n and not re.search(rb'(?m)^(BASEDEV|DEVICE)='+re.escape(x),s): sys.exit('fehlt in CONFIG.SYS: '+x.decode())
if e('PCOPT'): an(b'PCMCIA.SYS',b' '+e('PCOPT'))
if e('NET'): an(e('NET')); an(b'TCPIP.SYS')
for x in e('ON').split(): an(x,b' '+e('OPT') if e('OPT') else b'')
for x in e('OFF').split(): s=re.sub(rb'(?m)^((?:BASEDEV|DEVICE)='+re.escape(x)+rb')',rb'REM \1',s)
open(f,'wb').write(s)
