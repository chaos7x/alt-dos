AV.COD - Dekoder fuer AAC, ALAC, FLAC, Vorbis, Opus, WMA und AC-3
===========================================================

AV.COD (\DOS\SYSTEM) ist libavcodec aus FFmpeg 8.0 als 32-Bit-Block fuer
PLAY. FFmpeg steht unter der GNU Lesser General Public License 2.1 oder
neuer (LGPL-2.1.txt bzw. AVCODEC.LIC), gebaut ist es ohne GPL-Teile. Die
Huelle darum (codec/av/) gehoert zu AT-DOS: GPL-2.0-or-later.

This software uses code of FFmpeg (https://ffmpeg.org) licensed under
the LGPLv2.1. Its source can be found next to this file in the AT-DOS
source tree: codec/av/ffmpeg-8.0-teil.tar.xz.

  Quelle:   https://github.com/chaos7x/alt-dos, Verzeichnis codec/av
  Original: https://ffmpeg.org/releases/ffmpeg-8.0.tar.xz, SHA-256
            b2751fccb6cc4c77708113cd78b561059b6fa904b24162fa0be2d60273d27b8e

ffmpeg-8.0-teil.tar.xz enthaelt unveraendert alle Dateien daraus, die der
Block braucht. Die Aenderungen macht build-av.sh beim Bau: Fourier-Tabellen
nur bis 8192 Punkte, keine Optionstabelle, AAC nur als LC. Statt grosser
fester Tabellen rechnet avtab.c sie beim Oeffnen aus, statt libswresample
(Opus) steht eine kleine Umrechnung in avstub.c.

Neu bauen (GCC mit -m32, NASM, make, python3), legt AV.COD hier ab:

  codec/av/build-av.sh
