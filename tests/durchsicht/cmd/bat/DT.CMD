@REM SPDX-License-Identifier: GPL-2.0-or-later
@ECHO OFF
MD C:\W
MD C:\W\S
C:
CD C:\W
FOR %%F IN (1 2 3 4 5 6) DO ECHO %%F> F%%F.TMP
ECHO == FOR DEL, soll leer sein
FOR %%F IN (*.TMP) DO DEL %%F
DIR /B *.TMP
DEL /Q *.TMP
ECHO == COPY Muster, soll A.BAK B.BAK
ECHO a> A.TXT
ECHO b> B.TXT
COPY *.TXT *.BAK
DIR /B *.BAK
COPY A.TXT *.NEU
DIR /B *.NEU
ECHO == Fragezeichen, soll T.X T1.X
ECHO a> T.X
ECHO a> T1.X
DIR /B T?.X
ECHO == auf sich selbst, soll 1 Zeile bleiben
COPY A.TXT C:\W\A.TXT
TYPE A.TXT
ECHO == TYPE haengt nichts an: soll 3 Byte
ECHO abc> C3.TXT
FOR %%F IN (C3.TXT) DO ECHO %%~zF
TYPE C3.TXT > C4.TXT
FOR %%F IN (C4.TXT) DO ECHO %%~zF
ECHO == FOR in FOR, FOR REN, soll 4 mal, dann P1.C P2.C P3.C
ECHO a> P1.B
ECHO a> P2.B
ECHO a> P3.B
FOR %%F IN (P1.B P2.B) DO FOR %%G IN (T*.X) DO ECHO %%F %%G
FOR %%F IN (*.B) DO REN %%F *.C
DIR /B *.C
ECHO == COPY mit Muster und Ordner, soll S\A.OLD S\B.OLD, dann S\A.UND
COPY *.TXT S\*.OLD
DIR /B S
COPY A.TXT S\*.UND
DIR /B S\*.UND
ECHO == ohne Zeilenende: soll 3, COPY A+B
COPY A.TXT+B.TXT AB.NEU
TYPE AB.NEU
ECHO == SHIFT, soll 12 Woerter
CALL ZAEHL 1 2 3 4 5 6 7 8 9 10 11 12
ECHO == CD.. und CD\
CD S
CD..
CD
CD\DOS
CD
CD \W
DIR/B S
DIR /B/ON S
DIR/W/ON S
ECHO == Laufwerksverzeichnis C: aus A:
CD C:\W\S
ECHO x> DRIN.TXT
A:
DIR C:
DIR C: /S /B
C:
ECHO == langer Name mit Zeit
CD C:\W
MD "Neuer Ordner"
COPY C:\DOS\COMMAND\CHKDSK.EXE "Neuer Ordner\Lang Name.exe"
COPY "Neuer Ordner\Lang Name.exe" X.EXE
DIR "Neuer Ordner"
DIR X.EXE
ECHO == Programm mit Leerzeichen
COPY C:\DOS\COMMAND\UPTIME.EXE "Neuer Ordner\Up Time.exe"
COPY C:\ZX.CMD "Neuer Ordner\Z X.CMD"
"Neuer Ordner\Up Time.exe"
"Neuer Ordner\Up Time.exe"
"C:\DOS\COMMAND\UPTIME.EXE"
"Neuer Ordner\Up Time.exe" /?
CALL "Neuer Ordner\Z X.CMD" a "b c"
IF ERRORLEVEL 1 ECHO falsch
C:\GIBTSNICHT.EXE || ECHO richtig
PAUSE < NUL
ECHO == Antwort aus der Pipe
ECHO J| DEL *.*
DIR /B
ECHO == FOR mit Verzeichnis und Muster, soll C:\W\S\A.OLD C:\W\S\B.OLD
FOR %%F IN (C:\W\S\*.OLD) DO ECHO %%F
ECHO fertig
