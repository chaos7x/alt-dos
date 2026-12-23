# SPDX-License-Identifier: GPL-2.0-or-later
SDK  = ../../..
PROG = leer
OBJS = leer.obj

all : leer.sys leertest.exe .SYMBOLIC

!include $(SDK)/ddk/ddk.mif

# Pruefprogramm: eigenes Makefile, weil es ein gewoehnliches Programm ist
leertest.exe : leertest.c leer.h
    $(MAKE) -h -f leertest.mak
