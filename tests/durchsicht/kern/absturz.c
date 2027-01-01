/* SPDX-License-Identifier: GPL-2.0-or-later */
/* absturz.c - Ausnahme in einem Programm, dessen zweiter Thread gerade auf die
   Platte schreibt: das System muss weiterlaufen (bis 01.01.2027 drehte
   proc_quit ohne Interrupts). Davor: flaches Fenster so gross wie moeglich
   (bis 300 MB), jede Seite beschreibbar? */
#include "fapi.h"
#include <i86.h>

static struct fapi_w32mem wm;
static struct fapi_thread th;
static unsigned char stk[1024], buf[8192];
static volatile unsigned long nwr;

static void num(unsigned long n)
{
    char b[12];
    int i = 11;
    b[i] = 0;
    do {
        b[--i] = '0' + (int)(n % 10);
        n /= 10;
    } while (n);
    puts(b + i);
}

static unsigned mem(unsigned s, unsigned op, unsigned long off, unsigned long len)
{
    wm.op = op;
    wm.off = off;
    wm.len = len;
    return fapi_call(FAPI_SEGCTL, SEG_W32MEM, s + 8, (unsigned)&wm);
}

static void schreib(void)
{
    static unsigned long q;
    unsigned h = DosCreate("C:\\ABSTURZ.DAT");
    if (FAPI_FAILED(h))
        DosExitThread(0);
    for (;;) {
        q = 0;
        DosSeek(h, &q);
        DosWrite(h, buf, 8192);
        DosBufReset(h);
        nwr++;
    }
}

void main(void)
{
    unsigned s, n, i, a, bad = 0;
    unsigned long k;
    unsigned __far *p;
    for (n = 4800; n >= 75; n >>= 1) {
        s = fapi_call(FAPI_SEGCTL, SEG_W32WIN, n, 0);
        if (FAPI_FAILED(s))
            continue;
        k = n / 2;                      /* eine Belegung fasst hoechstens 128 MB */
        if (!FAPI_FAILED(mem(s, W32M_COMMIT, 0x10000UL, (k - 1) << 16)) &&
            !FAPI_FAILED(mem(s, W32M_COMMIT, k << 16, (n - 2 - k) << 16)))
            break;
        DosFreeSeg(s + 8);
    }
    if (n < 75) {
        puts("kein Fenster\n");
        DosExit(1);
    }
    th.ip = (unsigned)schreib;
    th.sp = (unsigned)(stk + 1020);
    if (FAPI_FAILED(DosCreateThread(&th)))
        puts("kein Thread\n");
    for (k = 1; k < n - 2; k++) {
        a = mem(s, W32M_SEG, k << 16, 0x10000UL);
        if (FAPI_FAILED(a)) {
            bad++;
            continue;
        }
        p = MK_FP(a, 0);
        for (i = 0; i < 16; i++)
            p[i * 2048] = (unsigned)k + i;
        DosFreeSeg(a);
    }
    puts("Fenster ");
    num(n);
    puts(" Plaetze, ");
    num(bad);
    puts(" fehlen\n");
    DosSleep(300);
    puts(nwr ? "schreibt, jetzt Ausnahme\n" : "schreibt nicht\n");
    *(char __far *)MK_FP(4, 0xFFF0) = 1;
    *(char __far *)MK_FP(0x0FFC, 0) = 1;
    puts("FEHLER: keine Ausnahme\n");
}
