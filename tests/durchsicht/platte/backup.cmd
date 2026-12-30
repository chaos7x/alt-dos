MD C:\Q
MD C:\Q\UNTER
ECHO eins > C:\Q\A.TXT
ECHO zwei > C:\Q\UNTER\B.TXT
MD "C:\Langer Name mit Leer"
ECHO drei > "C:\Langer Name mit Leer\C.TXT"
ECHO == 1 Schalter zusammen, Unterordner dabei: 2 Dateien > C:\O\ERG.TXT
BACKUP C:\Q D: /M/S >> C:\O\ERG.TXT
ECHO rc %ERRORLEVEL% >> C:\O\ERG.TXT
REN D:\BACKUP B1
ECHO == 2 Startordner als Kurzname >> C:\O\ERG.TXT
BACKUP C:\LANGER~1 D: >> C:\O\ERG.TXT
TYPE D:\BACKUP\NAMES.001 >> C:\O\ERG.TXT
REN D:\BACKUP B2
ECHO == 3 CD: jeder Ordner mit eigenem Kurznamen >> C:\O\ERG.TXT
BACKUP F:\ D: /S >> C:\O\ERG.TXT
TYPE D:\BACKUP\NAMES.001 >> C:\O\ERG.TXT
REN D:\BACKUP B3
ECHO == 4 Lesefehler: rc 4, FEHL.BIN behaelt A >> C:\O\ERG.TXT
BACKUP E:\ D: >> C:\O\ERG.TXT
ECHO rc %ERRORLEVEL% >> C:\O\ERG.TXT
ATTRIB E:\*.* >> C:\O\ERG.TXT
MD C:\Z
RESTORE D: E:\*.* >> C:\O\ERG.TXT
ECHO == 5 falsches Laufwerk >> C:\O\ERG.TXT
BACKUP C:\Q R: >> C:\O\ERG.TXT
