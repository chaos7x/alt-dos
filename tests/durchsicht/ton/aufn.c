/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AUFN.EXE : nimmt in fuenf Formaten je rund 1,5 s auf -> C:\OUT\R1.WAV bis
   R5.WAV (mit sdkprog.sh gebaut, von ton/lauf.sh benutzt) */
#include "fapi.h"
static unsigned char kopf[44] = {
    'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,
    0,0, 0,0,0,0, 0,0,0,0, 0,0, 0,0, 'd','a','t','a',0,0,0,0 };
static struct fapi_audfmt f;
static unsigned long null;
static unsigned char b[4096];
static char n[] = "C:\\OUT\\R1.WAV";
static void l32(unsigned i, unsigned long v)
{
    kopf[i] = (unsigned char)v; kopf[i + 1] = (unsigned char)(v >> 8);
    kopf[i + 2] = (unsigned char)(v >> 16); kopf[i + 3] = (unsigned char)(v >> 24);
}
static void auf(unsigned rate, unsigned ch, unsigned bits)
{
    unsigned h, k, bl = (bits >> 3) == 2 ? ch << 1 : ch;
    unsigned long soll = rate, ist = 0;
    if (bl > 1) soll <<= 1;
    if (bl > 2) soll <<= 1;
    kopf[22] = (unsigned char)ch; l32(24, rate); l32(28, soll);
    kopf[32] = (unsigned char)bl; kopf[34] = (unsigned char)bits;
    soll += soll >> 1;
    f.rate = rate; f.channels = (unsigned char)ch; f.bits = (unsigned char)bits;
    if (FAPI_FAILED(AudRecOpen(&f))) { puts("AUFN: "); puts(n); puts(": kein Aufnehmen\r\n"); n[8]++; return; }
    h = DosCreate(n);
    DosWrite(h, kopf, 44);
    while (ist < soll) {
        k = AudRead(b, sizeof b);
        if (!k || FAPI_FAILED(k)) { puts("AUFN: Lesefehler\r\n"); break; }
        DosWrite(h, b, k);
        ist += k;
    }
    AudRecClose();
    l32(4, ist + 36); l32(40, ist);
    DosSeek(h, &null);
    DosWrite(h, kopf, 44);
    DosClose(h);
    puts(n); puts(" fertig\r\n");
    n[8]++;
}
void main(void)
{
    auf(11025, 1, 8);
    auf(44100, 2, 16);
    auf(22050, 1, 16);
    auf(48000, 2, 16);
    auf(8000, 2, 8);
}
