MD "D:\T"
MD "D:\T\Eigene Dateien"
MD "D:\T\Eigene Bilder"
MD "D:\T\Eigene Musik"
MD "D:\T\Eigene Musik\Tief genug eins"
ECHO d > "D:\T\Eigene Dateien\Langer Brief eins.txt"
ECHO b > "D:\T\Eigene Bilder\Langer Brief eins.txt"
ECHO m > "D:\T\Eigene Musik\Langer Brief eins.txt"
ECHO t > "D:\T\Eigene Musik\Tief genug eins\Lied.txt"
BACKUP D:\T C: /S > C:\O\ERG.TXT
TYPE C:\BACKUP\NAMES.001 >> C:\O\ERG.TXT
RD /S /Q D:\T
RESTORE C: D:\*.* /S >> C:\O\ERG.TXT
DIR /S /B D:\T >> C:\O\ERG.TXT
