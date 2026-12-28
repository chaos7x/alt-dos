FreeDOS fuer die DOS-Boxen von AT-DOS 6.0
=========================================

KERNEL.SYS, COUNTRY.SYS, COMMAND.COM, MEM.EXE, MEM.DE und fat12com.bin stammen aus dem FreeDOS-Projekt
und stehen unter der GNU General Public License, Version 2 oder spaeter
(siehe COPYING). Sie wurden aus dem Quelltext gebaut, unveraendert bis auf
je eine Aenderung im Kern, in FreeCOM und in MEM (unten):

  KERNEL.SYS    FreeDOS-Kern, https://github.com/FDOS/kernel, Stand d6791ad
                (Submodul country 7f83e04), Open Watcom, 386, FAT32, ohne UPX:
                  make all COMPILER=owlinux XCPU=386 XFAT=32 XUPX=
                Geaendert (AT-DOS, 18.11.2026): patches/fcb-search.patch -
                die FCB-Suche (21h/11h) mit normalem FCB fand auch
                versteckte und Systemdateien (fcbfns.c wAttr = D_ALL), wie
                MS-DOS 6.22 jetzt nur normale (BIOSCMP, docs/BOX-BIOS.md)
  fat12com.bin  FAT12-Bootsektor aus demselben Stand (boot/fat12com.bin)
  COUNTRY.SYS   Laenderdaten aus demselben Stand (Submodul country 7f83e04):
                  nasm -o country.sys country.asm
  COMMAND.COM   FreeCOM, https://github.com/FDOS/freecom, Stand d52ba90,
                deutsch:  LNG=german ./build.sh wc
                mit patches/freecom-strg-d.patch (AT-DOS, 28.12.2026:
                Strg+D in leerer Eingabezeile wirkt wie EXIT, wie in
                CMD.EXE und unter Linux)
  MEM.EXE       FreeDOS MEM 1.11, https://github.com/FDOS/mem, Stand 2b2c833,
                Open Watcom, 8086, ohne UPX:
                  wcl -bt=dos -ms -0 -oahls -s -j mem.c prf.c kitten.c
                mit patches/mem-kitten.patch (AT-DOS, 22.11.2026: die
                Meldungsdatei wird in 512-Byte-Bloecken statt Byte fuer
                Byte gelesen - in der DOS-Box kostete jedes Byte einen
                DOS-Aufruf, auf dem 386 eine Sekunde vor der Ausgabe)
  MEM.DE        deutsche Meldungen dazu (nls/mem.de); MEM liest sie ueber
                NLSPATH und LANG=DE, die BOXSHELL in der Box setzt

Neu bauen: tools/freedos.sh (holt die Quellen per git und baut beide).

build.sh legt daraus das Startabbild der DOS-Box an (build/freedos.img,
360 KB, auf dem Ziel \DOS\MDOS\FREEDOS.IMG): FreeDOS-Bootsektor, KERNEL.SYS,
COMMAND.COM, COUNTRY.SYS, BOXSHELL.COM (apps/boxshell.asm) und CONFIG.SYS
aus diesem Ordner (COUNTRY=049,437: deutsches Datum und Zeit). COMMAND.COM, MEM.EXE und MEM.DE liegen in \DOS\MDOS (wie \OS2\MDOS bei OS/2;
der PATH der Box beginnt dort - MEM in der Box ist das von FreeDOS und zeigt
XMS, EMS und UMB der Box, MEM in AT-DOS das eigene):
nach dem Start braucht die Box das Abbild nicht mehr, ihre Laufwerke A:/B:
sind dann die Disketten von AT-DOS. Eine AUTOEXEC.BAT im Stamm des
Startlaufwerks fuehrt die interaktive Box aus.

cp/CPnnn.FNT  Zeichensaetze fuer CODEPAGE=/CHCP von AT-DOS (850, 852, 857,
              858, 860, 863, 865, 866, 737): 8x16 und 8x8 aus den CPI-
              Dateien des FreeDOS-Pakets cpidos 3.0a (Henrique Peron,
              GNU GPL Version 2; gitlab.com/FreeDOS/base/cpidos, CPI/*.CPX,
              UPX-gepackt), dazu die Unicode-Tabelle 80h-FFh aus den
              Python-Codecs. Neu erzeugen: CPX mit `upx -d` entpacken, dann
              tools/mkcp.py <Ordner mit *.cpi> freedos/cp

BOXAUTO.BAT (AT-DOS, 21.11.2026, eigene Datei): setzt die AUTOEXEC.BAT
den PATH ohne X:\DOS\MDOS, startet BOXSHELL die interaktive Shell mit
/K X:\DOS\MDOS\BOXAUTO.BAT X:\AUTOEXEC.BAT X:\DOS\MDOS - sie ruft die
AUTOEXEC.BAT und stellt X:\DOS\MDOS danach vor den PATH (in X:\DOS liegt
das MEM von AT-DOS, das in der Box nicht laeuft).
