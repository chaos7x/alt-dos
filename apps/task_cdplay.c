/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CDPLAY.EXE - Audio-CDs von der Befehlszeile (6.6, FAPI_CDAUDIO):
 *   CDPLAY [X:]                Inhalt und Zustand
 *   CDPLAY [X:] n [m]          Spur n (bis einschliesslich m) spielen
 *   CDPLAY [X:] STOP|PAUSE|WEITER|ZU
 * Der Ton laeuft im Laufwerk und kommt ueber das CD-Kabel in die
 * Soundkarte (MIXER CD). Ohne Laufwerk nimmt CDPLAY das erste CD-ROM.
 * ERRORLEVEL: 0 ok, 1 Fehler/keine CD, 4 falscher Aufruf.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN], w[16];
static struct fapi_cdaudio q;
static unsigned char buf[808];
static unsigned long st[100], lead;
static unsigned char ctl[100], first, last;

static unsigned cd(unsigned d, unsigned fn, unsigned long a, unsigned long b, unsigned n)
{
    q.a = a;
    q.b = b;
    q.len = n;
    q.buf = (unsigned)buf;
    return fapi_call(FAPI_CDAUDIO, d, fn, (unsigned)&q);
}
static unsigned long be32(unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
/* Bloecke (75 je Sekunde) als m:ss */
static void put_time(unsigned long f, int wd)
{
    unsigned s = 0, m = 0;
    while (f >= 4500UL) {
        f -= 4500UL;
        m++;
    }
    while (f >= 75) {
        f -= 75;
        s++;
    }
    put_num(m, wd, 0);
    putc(':');
    putc((char)('0' + s / 10));
    putc((char)('0' + s % 10));
}
static void err(unsigned d, unsigned rc)
{
    putc((char)('A' + d));
    puts(rc == FAPI_ERR_NOTREADY ? ": Keine CD im Laufwerk.\r\n" :
         rc == FAPI_ERR_DENIED ? ": Kein CD-Laufwerk mit Audio (Treiber kennt es nicht).\r\n" :
         ": Fehler beim Zugriff auf die CD.\r\n");
    DosExit(1);
}
static void toc(unsigned d)
{
    unsigned rc, n;
    unsigned char *e;
    rc = cd(d, CDA_TOC, 0, 0, sizeof(buf));
    if (FAPI_FAILED(rc))
        err(d, rc);
    n = q.len;
    first = buf[2];
    last = buf[3];
    if (n < 12 || !first || last < first || last - first > 98) {
        unsigned i;
        puts("Unlesbares Inhaltsverzeichnis (");
        put_num(n, 1, 0);
        puts(" Byte:");
        for (i = 0; i < 12 && i < n; i++) {
            putc(' ');
            putc("0123456789ABCDEF"[buf[i] >> 4]);
            putc("0123456789ABCDEF"[buf[i] & 15]);
        }
        puts(").\r\n");
        DosExit(1);
    }
    for (e = buf + 4; e + 8 <= buf + n; e += 8) {
        if (e[2] == 0xAA)
            lead = be32(e + 4);
        else if (e[2] >= first && e[2] <= last) {
            st[e[2] - first] = be32(e + 4);
            ctl[e[2] - first] = e[1];
        }
    }
}

void main(void)
{
    char *a;
    unsigned d = 0xFFFF, rc, i, t1 = 0, t2 = 0, cmd = 0xFFFF, v;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[0] == '/' && a[1] == '?') {
            puts("Spielt Audio-CDs im CD-ROM-Laufwerk.\r\n\r\n"
                 "CDPLAY [Laufwerk:]               Inhalt und Zustand\r\n"
                 "CDPLAY [Laufwerk:] n [m]         Spur n bis m spielen\r\n"
                 "CDPLAY [Laufwerk:] STOP | PAUSE | WEITER | ZU\r\n");
            return;
        }
        word(a, w, sizeof(w));
        if (w[1] == ':' && !w[2])
            d = (unsigned)(up(w[0]) - 'A');
        else if (w[0] >= '0' && w[0] <= '9') {
            for (v = 0, i = 0; w[i] >= '0' && w[i] <= '9'; i++)
                v = v * 10 + (w[i] - '0');
            if (!t1)
                t1 = (unsigned)v;
            else
                t2 = (unsigned)v;
        } else if (same(w, "STOP"))
            cmd = CDA_STOP;
        else if (same(w, "PAUSE"))
            cmd = CDA_PAUSE;
        else if (same(w, "WEITER") || same(w, "RESUME"))
            cmd = CDA_RESUME;
        else if (same(w, "ZU") || same(w, "CLOSE"))
            cmd = CDA_CLOSE;
        else {
            puts("Unbekannter Schalter (CDPLAY /? zeigt die Hilfe).\r\n");
            DosExit(4);
        }
    }
    if (d >= 26) {                      /* erstes CD-Laufwerk             */
        for (d = 2; d < 26; d++) {
            rc = cd(d, CDA_STATUS, 0, 0, 16);
            if (!FAPI_FAILED(rc) || rc == FAPI_ERR_NOTREADY)
                break;
            if (rc == FAPI_ERROR && !FAPI_FAILED(cd(d, CDA_TOC, 0, 0, 4)))
                break;                  /* ohne Unterkanal (QEMU)         */
        }
        if (d == 26) {
            puts("Kein CD-Laufwerk mit Audio gefunden.\r\n");
            DosExit(1);
        }
    }
    if (cmd != 0xFFFF) {
        rc = cd(d, cmd, 0, 0, 0);
        if (FAPI_FAILED(rc))
            err(d, rc);
        return;
    }
    toc(d);
    if (t1) {
        if (!t2)
            t2 = last;
        if (t1 < first || t1 > last || t2 < t1 || t2 > last) {
            puts("Diese Spur gibt es nicht.\r\n");
            DosExit(4);
        }
        rc = cd(d, CDA_PLAY, st[t1 - first],
                t2 < last ? st[t2 + 1 - first] : lead, 0);
        if (FAPI_FAILED(rc))
            err(d, rc);
        return;
    }
    puts("CD in ");
    putc((char)('A' + d));
    puts(":\r\n\r\n Spur   Anfang  L\x84nge\r\n");
    for (i = 0; i <= (unsigned)(last - first); i++) {
        put_num(first + i, 5, 0);
        put_time(st[i], 3);
        puts("   ");
        put_time((i < (unsigned)(last - first) ? st[i + 1] : lead) - st[i], 3);
        puts((ctl[i] & 4) ? "  Daten\r\n" : "\r\n");
    }
    puts("\r\nGesamt ");
    put_time(lead - st[0], 1);
    rc = cd(d, CDA_STATUS, 0, 0, 16);
    if (!FAPI_FAILED(rc)) {
        puts(buf[1] == 0x11 ? ", spielt Spur " : buf[1] == 0x12 ? ", Pause bei Spur " : "");
        if (buf[1] == 0x11 || buf[1] == 0x12) {
            put_num(buf[6], 1, 0);
            puts(" (");
            put_time(be32(buf + 12), 1);
            puts(")");
        }
    }
    puts("\r\n");
}
