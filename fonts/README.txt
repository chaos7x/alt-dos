Freie Schriften fuer die Oberflaeche (GUI.EXE) von AT-DOS
==========================================================

AT Sans, AT Serif, AT Mono (je normal, fett, kursiv, fett kursiv,
ATSANS*.TTF, ATSERIF*.TTF, ATMONO*.TTF) sind eine Teilmenge der
Liberation Fonts 2.1.5 (Red Hat; Digitalisierung Google, Arimo/Tinos/
Cousine), Lizenz SIL Open Font License 1.1 (OFL.TXT). Sie haben dieselben
Masse wie Arial, Times New Roman und Courier New: Texte, die fuer diese
Schriften gesetzt sind, laufen gleich um.

Veraendert (deshalb eigene Namen - "Liberation" ist ein reservierter Name
der OFL): nur die Zeichen der Codepages (Westeuropa, Mitteleuropa,
Griechisch, Kyrillisch, Rahmen und Symbole von CP437/850), ohne die
OpenType-Layouttabellen. Erzeugt mit tools/mkfonts.py (fontTools) aus dem
Debian-Paket fonts-liberation. Dazu eine eigene Tabelle "ATwd" mit
den Breiten der gehinteten Zeichen (gui/ttf.c).

Die Oberflaeche nimmt sie, wenn ein Programm Arial, Helvetica, Times New
Roman, Times, Courier New usw. verlangt und die Schrift nicht da ist
(gui/ttf.c, eigene Zuordnungen in WIN.INI [FontSubstitutes]). Installiert
COREFONT die Core Fonts von Microsoft, gehen diese vor.

Ablage: X:\DOS\FONTS (Platte, Setup-Diskette 4).
