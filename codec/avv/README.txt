AV*.COD - Bild- und Tondekoder aus libavcodec
=============================================

Die Dateien AVMPEG.COD, AVVPX.COD, AVPRO.COD, AVLOSS.COD, AVSCRN.COD,
AVOLD.COD, AVRAR1.COD bis AVRAR5.COD (Bild), AVSND.COD, AVSNDO.COD,
AVSNDW.COD und AVSNDL.COD (Ton) in \DOS\SYSTEM sind libavcodec aus
FFmpeg 8.0 als 32-Bit-Bloecke fuer den Medienplayer. Der Player laedt nur den
Block, den ein Film braucht. FFmpeg steht unter der GNU Lesser General Public
License 2.1 oder neuer (LGPL-2.1.txt bzw. AVCODEC.LIC), gebaut ist es ohne
GPL-Teile. Die Huelle darum (codec/avv/) gehoert zu AT-DOS: GPL-2.0-or-later.

This software uses code of FFmpeg (https://ffmpeg.org) licensed under
the LGPLv2.1. Its source can be found in the AT-DOS source tree:
codec/avv/ffmpeg-8.0-bild.tar.xz.

  Quelle:   https://github.com/chaos7x/alt-dos, Verzeichnis codec/avv
  Original: https://ffmpeg.org/releases/ffmpeg-8.0.tar.xz, SHA-256
            b2751fccb6cc4c77708113cd78b561059b6fa904b24162fa0be2d60273d27b8e

AVLOSS.COD, AVSCRN.COD, AVOLD.COD und AVRAR*.COD enthalten den Auspacker aus
zlib 1.3.1:

  Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  Original: https://zlib.net/fossils/zlib-1.3.1.tar.gz, SHA-256
            9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23

ffmpeg-8.0-bild.tar.xz enthaelt beide unveraendert, nur die noetigen Dateien.
build-avv.sh aendert beim Bauen eine Stelle in tta.c (Ende des letzten Rahmens).

Neu bauen (GCC mit -m32, NASM, make, python3), legt die freien Bloecke hier ab:

  codec/avv/build-avv.sh

Einen weiteren Dekoder als eigenes Modul bauen: docs/CODEC-BAUEN.md.

Dekoder, auf deren Verfahren noch Patente laufen (H.264, HEVC, VC-1, VVC, E-AC-3 u. a.,
Art P in module.txt), kommen nicht mit AT-DOS. Fertig liegen sie nicht im
Repository; aus derselben Quelle baut sie "codec/avv/build-avv.sh" mit nach
codec/avv/pat.
