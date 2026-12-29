/* SPDX-License-Identifier: GPL-2.0-or-later */
/* GFXT: VW_GFX einer DOS-Box lesen (Inhalt, Rand des Puffers, Grenze).
   Bauen wie ein SDK-Beispiel; vorher "start g13.com" (g13.asm), mit
   Alt+Esc zurueck. Soll: "Art 1 falsch 0 Grenze ok". */
#include "fapi.h"
static struct fapi_viogfx v;
static unsigned char b[400];
static void num(unsigned n){ static char t[8]; int i=6; t[6]=32; t[7]=0; do t[--i]=(char)(48+n%10); while(n/=10); puts(t+i); }
unsigned myds(void);
#pragma aux myds = "mov ax,ds" __value [__ax];
void main(void)
{
    unsigned t, i, bad, r;
    puts("GFXT\r\n");
    for (t = 0; t < 32; t++) {
        for (i = 0; i < 400; i++) b[i] = 0xEE;
        v.task = t; v.len = 320; v.off = 0; v.gfx = 0; v.kind = 0;
        v.bufo = (unsigned)(b + 40); v.bufs = myds();
        r = fapi_call(FAPI_VIOWIN, VW_GFX, 0, (unsigned)&v);
        if (r || !v.gfx) continue;
        for (bad = i = 0; i < 320; i++) if (b[40 + i] != 0x5A) bad++;
        for (i = 0; i < 40; i++) if (b[i] != 0xEE || b[360 + i] != 0xEE) bad += 1000;
        puts("Task "); num(t); puts("Art "); num(v.kind); puts("falsch "); num(bad);
        v.bufo = 0xFFF0;
        r = fapi_call(FAPI_VIOWIN, VW_GFX, 0, (unsigned)&v);
        puts(FAPI_FAILED(r) ? "Grenze ok\r\n" : "Grenze FEHLER\r\n");
    }
    puts("ENDE\r\n");
}
