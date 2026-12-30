@ECHO OFF
CALL :TIEF 1
ECHO nach Tiefe
IF 1==1 (
  FOR %%A IN (1 2) DO (
    FOR %%B IN (a b) DO (
      IF %%B==a (
        ECHO %%A%%B
      ) ELSE (
        ECHO sonst %%A%%B %%~nxA
      )
    ) > C:\O\I%%A.TXT
    TYPE C:\O\I%%A.TXT
  )
  ECHO fertig
) ELSE (
  ECHO falsch
  FOR %%A IN (1) DO (
    ECHO falsch
  )
)
IF 1==2 (
  ECHO falsch (mit Klammer)
)
(
  ECHO umgeleitet
  DEL C:\NIX.NIX
) > C:\O\B1.TXT 2> C:\O\B2.TXT
ECHO B1: & TYPE C:\O\B1.TXT
ECHO B2: & TYPE C:\O\B2.TXT
(
  ECHO pipe
) | FIND "pipe"
ECHO nach Pipe
(
  FOR /F "delims=" %%L IN (C:\N1.TXT) DO (
    ECHO Zeile [%%L]
  )
)
FOR %%I IN (a "b c") DO CALL :ZEIG %%I
FOR /F %%I IN ('DIR /B C:\CMD.EXE') DO IF EXIST C:\%%I (ECHO hat %%~nI) ELSE ECHO falsch
SET P=C:\DOS\SYSTEM
IF EXIST %P% (SET Q=ja) ELSE SET Q=nein
ECHO Q=%Q%
IF "%Q%"=="ja" IF DEFINED P (ECHO beide) ELSE (ECHO falsch)
IF 1==2 IF DEFINED P (ECHO falsch) ELSE (ECHO falsch)
IF ERRORLEVEL 9 (ECHO falsch) ELSE ECHO kein Fehler
ECHO 50%% und %%~ und ~ ist frei
ECHO Preis: 5>C:\O\P.TXT
TYPE C:\O\P.TXT
ECHO a2 2>NUL
CMD /C EXIT 4
ECHO EL %ERRORLEVEL%
CALL C:\UNT.CMD & ECHO Rest der Zeile
CMD /C C:\UNT.CMD
ECHO EL2 %ERRORLEVEL%
(ECHO ohne Ende
EXIT /B
:ZEIG
ECHO zeig [%~1] [%1] %~f0
GOTO :EOF
:TIEF
ECHO T%1
SET /A N=%1+1
IF %N% LSS 4 CALL :TIEF %N%
ECHO Z%1
