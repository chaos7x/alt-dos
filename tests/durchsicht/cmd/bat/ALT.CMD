@ECHO OFF
ECHO %0 %1 %2 %3 %%x%% [%NIXDA%]
SET A=Wert
ECHO %A%&ECHO zwei
IF "%A%"=="Wert" ECHO gleich
IF NOT ERRORLEVEL 1 ECHO el0
IF /I wert EQU %A% ECHO ic
IF 5 GTR 10 ECHO falsch
FOR %%F IN (C:\CMD.EXE C:\CONFIG.SYS) DO ECHO %%F
FOR %%F IN (C:\*.SYS) DO ECHO wild %%F
FOR /L %%N IN (1,2,5) DO ECHO n%%N
FOR /F "tokens=2 delims==" %%N IN ('SET A ^| FIND "A="') DO ECHO f%%N
FOR %%F IN (a b) DO ECHO %%F > C:\O\F%%F.TXT
TYPE C:\O\FA.TXT
FOR %%F IN (a b) DO ECHO %%F >> C:\O\FALLE.TXT
TYPE C:\O\FALLE.TXT
FOR %%F IN (a b) DO ECHO g%%F > C:\O\FG.TXT
TYPE C:\O\FG.TXT
FOR /R C:\DEMO %%F IN (*.EXE) DO ECHO %%F
ECHO c> C:\O\S.TXT
ECHO a>> C:\O\S.TXT
ECHO b>> C:\O\S.TXT
SORT < C:\O\S.TXT
TYPE C:\O\S.TXT | SORT | FIND "b"
REM > C:\O\LEER.TXT
IF EXIST C:\O\LEER.TXT ECHO leer da
SETLOCAL
CD \DOS
SET A=lokal
ENDLOCAL
CD
ECHO %A%
PUSHD C:\DOS\SYSTEM
CD
POPD
CD
SET /A Z=(3+4)*2
ECHO %Z%
ECHO "a & b" ^& c
ECHO x || ECHO falsch
GIBTSNICHT > NUL && ECHO falsch
GIBTSNICHT > NUL || ECHO fehler
CALL C:\A2.CMD arg
CALL ECHO callecho
ECHO.
ECHO (klammer) text
ECHO.
IF EXIST C:\DOS\NUL ECHO ordner
IF EXIST C:\*.SYS ECHO muster
SHIFT
ECHO %1
GOTO ENDE
ECHO falsch
:ENDE
ECHO ende
CMD /C ECHO kind ^& mehr
CMD /C "C:\A2.CMD" x
A2 ohnecall
ECHO falsch: nie
