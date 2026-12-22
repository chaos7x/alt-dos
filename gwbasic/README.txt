GW-BASIC fuer die DOS-Boxen von AT-DOS
======================================

GWBASIC.EXE ist der BASIC-Interpreter GW-BASIC aus den Quellen, die
Microsoft 2020 unter der MIT-Lizenz veroeffentlicht hat (siehe LICENSE,
in der Box GWBASIC.LIC):

  https://github.com/microsoft/GW-BASIC (Quellen von 1983)

Den Quellen fehlte der herstellerabhaengige Teil (OEM: Bildschirm,
Tastatur, Ton, Strg+Untbr). Ergaenzt haben ihn Stjepan Gros und TK Chia,
teils nach BASICA.COM aus MS-DOS 1.25 (ebenfalls MIT). Gebaut wird aus
deren Fassung bei osFree, ebenfalls MIT:

  https://github.com/osfree-project/GW-BASIC, Stand daf285e
  uebersetzt mit JWasm (github.com/Baron-von-Riedesel/JWasm, b2d4720),
  gelinkt mit wlink aus Open Watcom (statt JWlink)

In AT-DOS nicht geaendert. Laeuft in der DOS-Box (\DOS\MDOS\GWBASIC.EXE,
von Diskette 5): Text, Dateien, SYSTEM, Grafik ueber SCREEN 1/2
(geprueft in QEMU, 21.12.2026).

Neu bauen: tools/gwbasic.sh (holt beide Quellen per git, braucht gcc,
make, awk und Open Watcom).
