@ECHO OFF
:R
IF 1==1 (
  IF 2==2 (
    FOR %%A IN (x) DO (
      IF 3==3 (
        IF 4==4 (
          IF 5==5 (
            ECHO ebene %1
            (IF 6==6 (IF 7==7 (ECHO tief & (ECHO tiefer) > C:\O\Q.TXT))) > C:\O\QX.TXT
            SET /A N=%1+1
            CALL :S
          ) ELSE (
            ECHO falsch
          )
        )
      )
    ) > C:\O\Q%1.TXT 2>&1
  )
)
ECHO zurueck %1
GOTO :EOF
:S
IF %N% LSS 4 CALL C:\DEEP.CMD %N%
