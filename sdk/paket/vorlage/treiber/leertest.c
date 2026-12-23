/* SPDX-License-Identifier: GPL-2.0-or-later */
/* LEERTEST - Programm, das LEER.SYS ueber DosDevIOCtl ruft */
#include "fapi.h"
#include "util.h"
#include "leer.h"

static char text[] = "text vom programm";
static struct fapi_devioctl io;

static unsigned ruf(unsigned fn, void *buf, unsigned n)
{
    scopy(io.name, "LEER.SYS", sizeof(io.name));
    io.fn = (unsigned char)fn;
    io.buf = (unsigned)buf;
    io.len = n;
    return DosDevIOCtl(&io);
}

void main(void)
{
    static unsigned n;
    if (ruf(LEER_ZAEHLER, &n, sizeof(n)) != 0) {
        puts("LEER.SYS ist nicht geladen (DEVLOAD LEER.SYS)\r\n");
        DosExit(1);
    }
    ruf(LEER_GROSS, text, sizeof(text));
    puts("Aufruf ");
    put_num(n, 0, 0);
    puts(": ");
    puts(text);
    puts("\r\n");
}
