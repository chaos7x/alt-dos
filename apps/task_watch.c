/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WATCH.EXE - einen Befehl immer wieder ausfuehren und seine Ausgabe
 * zeigen, wie watch von Linux:
 *   WATCH [-n Sekunden] [-d] [-t] [-g] Befehl [Argumente]
 * Der Befehl laeuft im Hintergrund an einer Pipe; der Bildschirm wird erst
 * mit dem fertigen Bild neu beschrieben, darum flackert nichts. Esc oder q
 * beendet, die Leertaste fuehrt sofort aus.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN], w[FAPI_PATHLEN], cl[FAPI_PATHLEN + FAPI_ARGLEN];
static char scr[2][50][81], buf[512], hd[81];
static unsigned rows, cur;
static int o_d, o_t, o_g, first = 1;

static void usage(void)
{
    puts("F\x81hrt einen Befehl immer wieder aus und zeigt seine Ausgabe (wie watch).\r\n\r\n"
         "WATCH [-n Sekunden] [-d] [-t] [-g] Befehl [Argumente]\r\n\r\n"
         "  -n  Abstand in Sekunden (Vorgabe 2)   -d  \x8Enderungen hervorheben\r\n"
         "  -t  ohne Kopfzeile                    -g  beenden, sobald sich etwas \x84ndert\r\n\r\n"
         "Esc oder q beendet, Leertaste f\x81hrt sofort aus.  Beispiel: WATCH -d NETSTAT\r\n");
}

static void bad(const char *s)
{
    puts(s);
    DosExit(2);
}

/* Befehl laufen lassen, Ausgabe nach scr[cur]; Taste waehrenddessen egal */
static void run(void)
{
    static unsigned hh[2];
    unsigned so, si, r = 0, c = 0, n, i, pid;
    char ch;

    for (r = 0; r < rows; r++) {
        for (c = 0; c < 80; c++)
            scr[cur][r][c] = ' ';
        scr[cur][r][80] = 0;
    }
    if (DosPipe(hh))
        bad("WATCH: keine Pipe mehr frei\r\n");
    so = DosDup(STDOUT);
    si = DosDup(STDIN);
    DosDup2(hh[1], STDOUT);
    DosClose(hh[1]);
    n = DosOpen("NUL");                 /* der Befehl liest keine Tasten */
    if (!FAPI_FAILED(n)) {
        DosDup2(n, STDIN);
        DosClose(n);
    }
    pid = DosExecPgm(cl, EXEC_BG);
    DosDup2(so, STDOUT);
    DosDup2(si, STDIN);
    DosClose(so);
    DosClose(si);
    if (pid)
        bad("WATCH: Befehl l\x84sst sich nicht starten\r\n");
    r = c = 0;
    while ((n = DosRead(hh[0], buf, sizeof(buf))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            ch = buf[i];
            if (ch == '\n') {
                r++;
                c = 0;
            } else if (ch == '\r')
                c = 0;
            else if (ch == '\t')
                c = (c & ~7U) + 8;
            else if (ch == '\b') {
                if (c)
                    c--;
            } else {
                if (c >= 80) {          /* umbrechen wie die Konsole     */
                    c = 0;
                    r++;
                }
                if (r < rows)
                    scr[cur][r][c] = ch;
                c++;
            }
        }
    DosClose(hh[0]);
}

static int show(void)                   /* != 0: anders als vorher       */
{
    unsigned r, c, k, top = o_t ? 0 : 2;
    int diff = 0;
    char *a, *b, s;
    for (r = 0; r < rows - top; r++) {
        a = scr[cur][r];
        b = scr[cur ^ 1][r];
        VioWrtStrAtt(r + top, 0, a, 7);
        for (c = 0; !first && c < 80; c = k) {
            k = c + 1;
            if (a[c] == b[c])
                continue;
            while (k < 80 && a[k] != b[k])
                k++;
            diff = 1;
            if (o_d) {
                s = a[k];
                a[k] = 0;
                VioWrtStrAtt(r + top, c, a + c, 0x70);
                a[k] = s;
            }
        }
    }
    first = 0;
    return diff;
}

static void head(unsigned sec, const char *cmd)
{
    static unsigned dt[2];
    unsigned i, n;
    char *p = hd, t[6];
    static const char ev[] = "Alle ", sl[] = " s: ";
    for (i = 0; ev[i]; i++)
        *p++ = ev[i];
    for (n = 0; sec || !n; sec /= 10)
        t[n++] = (char)('0' + sec % 10);
    while (n)
        *p++ = t[--n];
    for (i = 0; sl[i]; i++)
        *p++ = sl[i];
    while (*cmd && p < hd + 68)
        *p++ = *cmd++;
    while (p < hd + 72)
        *p++ = ' ';
    DosGetDateTime(dt);
    i = dt[1];
    n = i >> 11;
    *p++ = (char)('0' + n / 10); *p++ = (char)('0' + n % 10); *p++ = ':';
    n = (i >> 5) & 63;
    *p++ = (char)('0' + n / 10); *p++ = (char)('0' + n % 10); *p++ = ':';
    n = (i & 31) << 1;
    *p++ = (char)('0' + n / 10); *p++ = (char)('0' + n % 10);
    *p = 0;
    VioWrtStrAtt(0, 0, hd, 15);
}

void main(void)
{
    char *a, *o;
    unsigned sec = 2, k, i;

    DosGetArgs(args);
    a = skip(args);
    while (*a == '-' || *a == '/') {
        a = word(a, w, sizeof(w));
        if (w[1] == '?' || same(w, "--help")) {
            usage();
            return;
        }
        for (o = w + 1; *o; o++)
            if (*o == 'd') o_d = 1;
            else if (*o == 't') o_t = 1;
            else if (*o == 'g') o_g = 1;
            else if (*o == 'n') {
                if (!*++o) {
                    a = word(a, w, sizeof(w));
                    o = w;
                }
                for (sec = 0; *o >= '0' && *o <= '9'; o++)
                    sec = sec * 10 + (*o - '0');
                if (*o || sec > 3600)
                    bad("WATCH: -n braucht ganze Sekunden bis 3600\r\n");
                break;
            } else
                bad("WATCH: unbekannter Schalter (WATCH /? zeigt sie)\r\n");
    }
    if (!*a) {
        usage();
        DosExit(2);
    }
    if (FAPI_FAILED(DosGetEnv("COMSPEC", cl, FAPI_PATHLEN)) || !cl[0])
        scopy(cl, "CMD.EXE", sizeof(cl));
    scat(cl, " /C ", sizeof(cl));
    if (slen(cl) + slen(a) >= FAPI_PATHLEN)
        bad("WATCH: Befehlszeile zu lang\r\n");
    scat(cl, a, sizeof(cl));
    if (DosQHandType(STDOUT) != HT_CONSOLE)
        bad("WATCH: nur am Bildschirm\r\n");
    rows = VioGetRows();
    if (rows > 50)
        rows = 50;
    VioCls();
    VioSetCurPos(0xFF, 0);
    for (;;) {
        run();
        if (!o_t)
            head(sec, a);
        i = show();
        if (i && o_g)
            break;
        cur ^= 1;
        k = 0;
        for (i = 0; i < sec * 10 || !i; i++) {
            if (KbdPeek()) {
                k = KbdCharIn() & 0xFF;
                break;
            }
            DosSleep(100);
        }
        if (k == 27 || k == 'q' || k == 'Q' || k == 3)
            break;
    }
    VioSetCurPos(rows - 1, 0);
    puts("\r\n");
}
