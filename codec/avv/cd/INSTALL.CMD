@ECHO OFF
REM SPDX-License-Identifier: GPL-2.0-or-later
REM Codec-CD: Dekoder für den Medienplayer einrichten (docs/CODEC-AVV.md)
SETLOCAL
SET Q=%~dp0MODULE
FOR %%I IN (%COMSPEC%) DO SET Z=%%~dI\DOS\SYSTEM
IF NOT "%1"=="" SET Z=%1\DOS\SYSTEM
SET E=0
IF /I "%LANG%"=="EN" SET E=1
IF NOT EXIST %Z%\MPEG.RDR GOTO ALT
IF %E%==0 ECHO Dekoder für den Medienplayer werden nach %Z% kopiert ...
IF %E%==1 ECHO Copying decoders for the Media Player to %Z% ...
REM Erst das neueste Modul: kennt AT-DOS es nicht, bleibt alles andere, wie es ist
COPY /Y %Q%\AVSNDX.COD %Z%\AVSNDX.COD >NUL || GOTO VOLL
CODECS | FIND "AVSNDX.COD" >NUL
IF ERRORLEVEL 1 GOTO ZUALT
FOR %%I IN (%Q%\*.COD) DO COPY /Y %%I %Z%\%%~nxI >NUL || GOTO VOLL
REM Freies nur, wo es fehlt: die Fassung von AT-DOS kann neuer sein
FOR %%I IN (%Q%\FREI\*.*) DO IF NOT EXIST %Z%\%%~nxI COPY %%I %Z%\%%~nxI >NUL || GOTO VOLL
REM MXF kennt AT-DOS erst seit Build 3523 von selbst
CODECS | FIND "MXF.RDR" >NUL
IF ERRORLEVEL 1 CODECS /ADD %Z%\MXF.RDR >NUL
ECHO.
IF %E%==0 ECHO Fertig. Der Medienplayer spielt jetzt auch H.264, HEVC, VC-1 und VVC.
IF %E%==1 ECHO Done. Media Player now also plays H.264, HEVC, VC-1 and VVC.
GOTO ENDE
:VOLL
IF %E%==0 ECHO Kopieren nicht möglich. Ist auf dem Laufwerk genug Platz (13 MB)?
IF %E%==1 ECHO Cannot copy. Is there enough space on the drive (13 MB)?
GOTO ENDE
:ZUALT
DEL %Z%\AVSNDX.COD
:ALT
IF %E%==0 ECHO Dieses AT-DOS ist zu alt. Nötig ist die 6.10 ab Build @BUILD@ (Befehl VER).
IF %E%==0 ECHO Bitte erst AT-DOS aktualisieren, dann diese CD noch einmal starten.
IF %E%==1 ECHO This AT-DOS is too old. You need 6.10 build @BUILD@ or later (command VER).
IF %E%==1 ECHO Please update AT-DOS first, then run this CD again.
:ENDE
ECHO.
PAUSE
