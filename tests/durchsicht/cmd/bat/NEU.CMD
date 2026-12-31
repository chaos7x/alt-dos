@ECHO OFF
ECHO alle=[%*]
ECHO 0=%~nx0 dp0=%~dp0 2=%~2 n3=%~n3 x3=%~x3 dpnx3=%~dpnx3 z3=%~z3
SHIFT
ECHO nach SHIFT 1=%1 alle=[%*]
CALL :SUB a "b c" d
ECHO zurueck %ERRORLEVEL%
CALL :FEHLT
ECHO nach FEHLT %ERRORLEVEL%
IF EXIST C:\CMD.EXE (ECHO da) ELSE ECHO falsch
IF EXIST C:\NIX.EXE (ECHO falsch) ELSE (ECHO nicht da & ECHO zwei)
IF EXIST C:\NIX.EXE (
  ECHO falsch
) ELSE IF 1==2 (
  ECHO falsch2
) ELSE (
  ECHO dritter Zweig
  IF 1==1 (
    ECHO innen
    IF NOT 1==1 (ECHO falsch3) ELSE ECHO innen2
  )
  ECHO nach innen
)
ECHO nach IF
FOR %%I IN (A B C) DO (
  ECHO Datei %%I
  IF %%I==B (
    ECHO B gefunden
  ) ELSE (
    ECHO kein B: %%I
  )
)
FOR %%I IN (C:\DOS\COMMAND\MEM.EXE) DO ECHO n=%%~nI x=%%~xI d=%%~dI p=%%~pI z=%%~zI
FOR %%I IN (C:\GIBTSNICHT*.*) DO (
  ECHO falsch4
)
ECHO nach leerem FOR
FOR /L %%I IN (1,1,2) DO FOR %%J IN (x y) DO (
  ECHO %%I%%J
)
(
  ECHO in Datei 1
  ECHO in Datei 2 ^) maskiert ^& so
) > C:\O\BLK.TXT
TYPE C:\O\BLK.TXT
(ECHO e1 & ECHO e2) > C:\O\BLK2.TXT
TYPE C:\O\BLK2.TXT
(ECHO p1 & ECHO p2) | FIND "p2"
DEL C:\NIX.TXT 2>NUL
ECHO nach DEL
DEL C:\NIX.TXT 2>C:\O\ERR.TXT
DIR C:\NIX.TXT > C:\O\OUT.TXT 2>&1
ECHO auf Fehler >&2
GIBTSNICHT 2> C:\O\ERR2.TXT
ECHO EL=%ERRORLEVEL% CD=%CD%
IF NOT DEFINED X (
  :: Kommentar mit ) Klammer
  REM noch einer )
  ECHO "Klammer ) in Text"
  GOTO WEITER
  ECHO falsch5
)
ECHO falsch6
:WEITER
CALL :REK 3
FOR /F "tokens=1,2" %%A IN ('ECHO eins zwei') DO (
  ECHO [%%B %%A]
)
FOR %%I IN (1 2 3) DO (
  IF %%I==2 GOTO RAUS
  ECHO Lauf %%I
)
:RAUS
ECHO a ^& b ^| c ^> d ^^ e
ECHO 1 & ECHO 2 && ECHO 3 || ECHO falsch7
IF 1==1 ECHO x1 & ECHO x2
IF 1==2 ECHO falsch8 & ECHO falsch9
SETLOCAL
SET X=innen
CALL :LOK
ENDLOCAL
ECHO X=[%X%]
IF 1==1 (
  CALL :SUB blk
  ECHO nach CALL im Block %ERRORLEVEL%
)
IF 1==2 (ECHO falsch) & ECHO nach Klammer
FOR %%I IN (a) DO (ECHO f%%I) & ECHO g%%I
IF 1==1 (ECHO offen
ECHO zwei) ELSE ECHO falsch10
EXIT /B 7
ECHO falsch11
:SUB
ECHO SUB 0=%0 1=%1 2=%~2 alle=[%*]
EXIT /B 5
ECHO falsch12
:LOK
ECHO LOK X=%X%
GOTO :EOF
:REK
ECHO Tiefe %1
IF %1==0 GOTO :EOF
SET /A N=%1-1
CALL :REK %N%
ECHO wieder %1
