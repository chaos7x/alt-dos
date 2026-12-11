@ECHO OFF
REM AT-DOS 6.2 - Startdatei des Befehlsinterpreters (CMD.EXE /P).
REM AUTOEXEC.BAT bleibt der DOS-Box vorbehalten (ab AT-DOS 6.0).
REM Weitere Programme in eigenen Sitzungen: START Programm
REM Temporaere Dateien: TEMP und TMP stellt der Kernel auf X:\TEMP
REM (Startlaufwerk, von Diskette C:); anderer Ort z. B.:
REM SET TEMP=D:\TEMP
REM SET TMP=D:\TEMP
REM DOSKEY-Makros, z. B.:
REM DOSKEY ll=DIR /W /O $*
REM DOSKEY /MACROFILE=C:\DOS\MAKROS.TXT
REM Gewohnte Namen von Linux (ll, ls, cat, cp, mv, rm, ...):
REM DOSKEY /MACROFILE=C:\DOS\LINUX.MAC
REM Rechnername aus \DOS\SYSTEM\HOSTNAME (HOSTNAME Name legt ihn an):
HOSTNAME /LOAD /Q
REM Regeln der Firewall (nur wenn TCPIP.SYS geladen ist):
FIREWALL /LOAD /Q
REM Uhr aus dem Netz stellen (Zeitzone: SET TZ=CET-1CEST,M3.5.0,M10.5.0/3):
REM IPCONFIG /WAIT:10 > NUL
REM SNTP /Q
REM Computerteil der Gruppenrichtlinien schon vor der Anmeldung (nach
REM DOMJOIN, Rechnerticket aus DOMAIN.KEY, z. B. Firewall-Richtlinie):
REM IPCONFIG /WAIT:10 > NUL
REM GPUPDATE /TARGET:COMPUTER /Q
REM Anmeldung an der Domaene (nach DOMJOIN), verbindet das Heimlaufwerk
REM und die Laufwerke aus den Gruppenrichtlinien (GPUPDATE, /NOGPO aus):
REM IPCONFIG /WAIT:10 > NUL
REM LOGON
PROMPT $P$G
