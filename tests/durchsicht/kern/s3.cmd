@ECHO OFF
SET O=C:\O\S3.TXT
MD C:\AA
MD C:\AA\SUB
MD C:\BB
ECHO 1 SUBST nach Aufheben > %O%
SUBST X: C:\AA
CD X:\SUB
SUBST X: /D
SUBST X: C:\BB
CD X: >> %O%
SUBST X: /D
ECHO 2 RD auf SUBST-Ziel >> %O%
SUBST X: C:\BB
RD C:\BB >> %O%
IF EXIST C:\BB\NUL ECHO BB noch da >> %O%
DIR X:\ >> %O%
SUBST X: /D
ECHO 3 fuenf Laufwerke >> %O%
FOR %%d IN (P Q R S T) DO MD C:\V%%d
FOR %%d IN (P Q R S T) DO MD C:\V%%d\U%%d
FOR %%d IN (P Q R S T) DO SUBST %%d: C:\V%%d
P:
CD \UP
Q:
CD \UQ
R:
CD \UR
S:
CD \US
T:
CD \UT
P:
CD >> %O%
C:
CD Q: >> %O%
CD R: >> %O%
CD S: >> %O%
CD T: >> %O%
ECHO fertig >> %O%
