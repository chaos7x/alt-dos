@ECHO OFF
REM AT-DOS 7.x - Startdatei des Befehlsinterpreters (CMD.EXE /P).
REM DOSKEY-Makros, z. B.:
REM DOSKEY ll=DIR /W /O $*
VER
REM Von der CD gestartet: gleich einrichten
IF "%CDSTART%"=="1" SETUP
IF NOT "%CDSTART%"=="1" ECHO EDIT aendert die Startdateien: EDIT C:\CONFIG.SYS und EDIT C:\AUTOEXEC.CMD
