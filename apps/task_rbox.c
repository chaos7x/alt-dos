/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RBOX.EXE - Kompatibilitaetsbox (5.1): DOS im echten Real Mode.
 *
 *   RBOX                startet FreeDOS aus X:\DOS\MDOS\FREEDOS.IMG
 *   RBOX Abbild.IMG     startet ein anderes Diskettenabbild (A: in der Box)
 *   RBOX Datei.COM      ein .COM ohne DOS bei 1000:0100 (Test)
 *   RBOX /C Befehl      fuehrt einen DOS-Befehl aus und beendet die Box
 *
 * Die Box laeuft, solange ihre Sitzung vorn ist; Alt+Esc wechselt zu den
 * anderen Sitzungen, zurueck setzt sie fort. Strg+Alt+Entf beendet sie.
 * Die AT-DOS-Laufwerke ab C: erscheinen in der Box als Netzlaufwerke
 * (rbox_redir.c, RBOX erledigt die Zugriffe).
 */
#include "fapi.h"
#include "util.h"

#include "rbox_redir.c"                 /* AT-DOS-Laufwerke in der Box */

/* /W (Symbol "DOS-Box" der Oberflaeche): bei einem Fehler auf eine Taste
   warten - die eigene Sitzung schloss sonst sofort, die Meldung sah man
   nie */
static unsigned char rb_wait;
static void quit(unsigned n)
{
    if (rb_wait) {
        puts("\r\nWeiter mit einer Taste ...");
        KbdCharIn();
    }
    DosExit(n);
}

static char args[FAPI_ARGLEN], path[FAPI_PATHLEN], buf[8192];

static unsigned open_or_die(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h)) {
        puts("Datei nicht gefunden: ");
        puts(p);
        puts("\r\n");
        quit(2);
    }
    return h;
}

static void box_err(unsigned r)
{
    puts(r == FAPI_ERR_INUSE ? "Speicher unter 640 KB ist belegt.\r\n" :
         r == FAPI_ERR_FULL  ? "Zu wenig freier Arbeitsspeicher f\x81r die DOS-Box. Programme schlie\xE1" "en\r\n"
                               "oder in der CONFIG.SYS SWAPPATH= (Auslagerungsdatei) einschalten.\r\n" :
         "Die Box geht hier nicht (Kernel unter 1 MB oder schon belegt).\r\n");
    quit(3);
}

/* Diskettenabbild: nur den Anfang (Bootsektor, FAT, Stamm) gleich laden,
   den Rest holt fetch(), wenn FreeDOS ihn per INT 13h liest (RB_FETCH).
   Die Groesse steht im BPB (Gesamtzahl der Sektoren, Offset 13h). Die
   Datei bleibt offen, solange die Box laeuft. */
static unsigned img_h = 0xFFFF;
static void ctry_patch(unsigned n);

static void load_img(const char *p)
{
    unsigned n, r, secs;

    if (img_h != 0xFFFF)
        DosClose(img_h);
    img_h = open_or_die(p);
    n = DosRead(img_h, buf, sizeof(buf));
    secs = FAPI_FAILED(n) || n < 512 ? 0 : (unsigned char)buf[0x13] |
           (unsigned)(unsigned char)buf[0x14] << 8;
    if (secs < 320 || secs > 5760 || (secs & 1)) {
        puts("Kein Diskettenabbild (160 KB bis 2,88 MB).\r\n");
        quit(3);
    }
    r = DosRBox(RB_BOOT, secs >> 1, 0);
    if (r)
        box_err(r);
    ctry_patch(n);
    if (DosRBox(RB_IMG, (unsigned)buf, n & ~511u)) {
        puts("Abbild unbrauchbar (Bootsektor).\r\n");
        DosRBox(RB_FREE, 0, 0);
        quit(3);
    }
}

/* Land und Codepage von AT-DOS in die Box-CONFIG.SYS des Abbilds tragen
   (nur im geladenen Stueck, die Datei bleibt): "COUNTRY=049,437," wird zu
   COUNTRY=nnn,cp. FreeDOS kennt nicht jedes Paar - dann 850 (wie main). */
static unsigned box_cp(unsigned c, unsigned cp)
{
    int ok;
    switch (cp) {
    case 850: case 858: ok = 1; break;
    case 437: ok = !(c == 2 || c == 36 || c == 38 || c == 40 || c == 42 || c == 45 ||
                     c == 47 || c == 48 || c == 90 || (c >= 351 && c <= 999 &&
                     c != 352 && c != 353 && c != 356 && c != 358));
              break;
    case 852: ok = c == 7 || c == 36 || c == 38 || c == 40 || c == 42 || c == 48 ||
                   c == 355 || (c >= 381 && c <= 387 && c != 384) || c == 420 || c == 421;
              break;
    case 865: ok = c == 45 || c == 46 || c == 47 || c == 354 || c == 358; break;
    case 737: ok = c == 30; break;
    case 857: ok = c == 90; break;
    case 860: ok = c == 351; break;
    case 863: ok = c == 2; break;
    case 866: ok = c == 7 || c == 359 || c == 380; break;
    default:  ok = 0;
    }
    return ok ? cp : 850;
}

static void put3(char *d, unsigned v)
{
    d[0] = (char)('0' + v / 100 % 10);
    d[1] = (char)('0' + v / 10 % 10);
    d[2] = (char)('0' + v % 10);
}

static void ctry_patch(unsigned n)
{
    static const char pat[] = "COUNTRY=049,437,";
    static char cb[12];
    unsigned i, j, c = 49, cp = DosGetCp();
    if (FAPI_FAILED(cp) || cp == 0 || cp > 999)
        cp = 437;                       /* Kernel ohne Codepages       */
    if (!FAPI_FAILED(DosGetEnv("COUNTRY", cb, sizeof(cb))) && cb[0] >= '0' && cb[0] <= '9')
        for (c = 0, i = 0; cb[i] >= '0' && cb[i] <= '9'; i++)
            c = c * 10 + (unsigned)(cb[i] - '0');
    if (c == 49 && cp == 437)
        return;
    for (i = 0; i + 16 <= n; i++) {
        for (j = 0; j < 16 && buf[i + j] == pat[j]; j++)
            ;
        if (j == 16) {
            put3(buf + i + 8, c);
            put3(buf + i + 12, box_cp(c, cp));
            return;
        }
    }
}

/* fehlendes Stueck (4 KB) nachladen, dazu das folgende */
static void fetch(void)
{
    unsigned long pos = (unsigned long)DosRBox(RB_NEED, 0, 0) << 12;
    unsigned n;

    if (FAPI_FAILED(DosSeek(img_h, &pos)) ||
        FAPI_FAILED(n = DosRead(img_h, buf, sizeof(buf))) || (n &= ~511u) == 0 ||
        (ctry_patch(n), DosRBox(RB_IMG, (unsigned)buf, n))) {
        puts("Abbild nicht lesbar.\r\n");
        DosRBox(RB_FREE, 0, 0);
        quit(3);
    }
}

static void load_com(const char *p)
{
    unsigned h, sel, n, i, len = 0, r;
    char __far *seg;

    h = open_or_die(p);
    sel = DosAllocSeg(0);
    if (FAPI_FAILED(sel)) {
        puts("Zu wenig Arbeitsspeicher.\r\n");
        quit(3);
    }
    seg = (char __far *)((unsigned long)sel << 16);
    for (;;) {
        n = DosRead(h, buf, 512);
        if (FAPI_FAILED(n) || n == 0)
            break;
        if (len + n > 0xFE00) {
            puts("Programm zu gro\xE1.\r\n");
            quit(3);
        }
        for (i = 0; i < n; i++)
            seg[len + i] = buf[i];
        len += n;
    }
    DosClose(h);
    r = DosRBox(RB_LOAD, sel, len);
    if (r)
        box_err(r);
}

/* DOSBOX.INI in X:\DOS\MDOS (d endet mit "\"): DOS_IMAGE=NAME.IMG unter
   [*] waehlt das Abbild statt FREEDOS.IMG (Abbild von MKDOSIMG aus der
   eigenen DOS-Kopie, wie in 6.x). Andere Schluessel gelten nur in 6.x. */
static void ini_image(char *d)
{
    static char ip[FAPI_PATHLEN];
    unsigned h, n, i, k, sect = 0, l = slen(d);
    scopy(ip, d, sizeof(ip));
    scat(ip, "DOSBOX.INI", sizeof(ip));
    scat(d, "FREEDOS.IMG", FAPI_PATHLEN);
    if (notstart())                     /* F5: ohne DOSBOX.INI           */
        return;
    h = DosOpen(ip);
    if (FAPI_FAILED(h))
        return;
    n = DosRead(h, buf, sizeof(buf) - 1);
    DosClose(h);
    if (FAPI_FAILED(n))
        return;
    buf[n] = 0;
    for (i = 0; buf[i]; ) {
        while (buf[i] == ' ' || buf[i] == '\t')
            i++;
        if (buf[i] == '[')
            sect = buf[i + 1] == '*' && buf[i + 2] == ']';
        else if (sect) {
            static const char key[] = "DOS_IMAGE=";
            for (k = 0; key[k] && up(buf[i + k]) == key[k]; k++)
                ;
            if (!key[k] && buf[i + k] > ' ') {
                d[l] = 0;
                for (i += k; buf[i] > ' ' && l < FAPI_PATHLEN - 1; i++)
                    d[l++] = buf[i];
                d[l] = 0;
                return;
            }
        }
        while (buf[i] && buf[i] != '\n')
            i++;
        if (buf[i])
            i++;
    }
}

void main(void)
{
    char *a, *e;
    unsigned r, l;

    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && a[1] == '?') {
        puts("Startet DOS in der Kompatibilit\x84tsbox (Real Mode).\r\n\r\n"
             "RBOX [/P] [/W] [Abbild.IMG | Datei.COM | /C Befehl]\r\n\r\n"
             "Ein Abbild ohne Pfad wird auch in \\DOS\\MDOS gesucht.\r\n"
             "Ohne Angabe startet FreeDOS aus \\DOS\\MDOS\\FREEDOS.IMG des\r\n"
             "Startlaufwerks. Alt+Esc wechselt zu den anderen Sitzungen,\r\n"
             "Strg+Alt+Entf beendet die Box.\r\n\r\n"
             "/P: Box beim Start (PROTECTONLY=NO in CONFIG.SYS, wie OS/2 1.x):\r\n"
             "nach dem ersten Prompt zur\x81" "ck zu AT-DOS, EXIT und\r\n"
             "Strg+Alt+Entf starten sie neu.\r\n"
             "/C: f\x81hrt einen DOS-Befehl aus und beendet die Box danach.\r\n"
             "/W: bei einem Fehler auf eine Taste warten (Symbol \"DOS-Box\").\r\n");
        return;
    }
    for (;;) {
        if (a[0] == '/' && (a[1] == 'P' || a[1] == 'p')) {  /* PROTECTONLY=NO */
            rb_perm = 1;                /* (CMD /P startet RBOX /P)      */
            a = skip(a + 2);
        } else if (a[0] == '/' && (a[1] == 'W' || a[1] == 'w')) {
            rb_wait = 1;                /* Oberflaeche: Fehler lesbar    */
            a = skip(a + 2);
        } else if (a[0] == '/' && (a[1] == 'C' || a[1] == 'c')) {
            a = skip(a + 2);            /* der Rest ist der Befehl       */
            if (*a)
                rb_cmd = a;
            a = "";
        } else
            break;
    }
    if (!*a) {                          /* Startlaufwerk aus COMSPEC */
        if (FAPI_FAILED(DosGetEnv("COMSPEC", path, sizeof(path))) || path[1] != ':')
            scopy(path, "C:", sizeof(path));
        path[2] = 0;
        scat(path, "\\DOS\\MDOS\\", sizeof(path));
        ini_image(path);                /* DOS_IMAGE= aus DOSBOX.INI   */
    } else
        word(a, path, sizeof(path));
    a = path;
    l = slen(a);
    e = base_name(a);                   /* ohne Endung: .COM, dann .IMG */
    while (*e && *e != '.')
        e++;
    if (!*e && l + 4 < sizeof(path)) {
        unsigned h;
        scat(a, ".COM", sizeof(path));
        h = DosOpen(a);
        if (FAPI_FAILED(h))
            a[l + 1] = 'I', a[l + 2] = 'M', a[l + 3] = 'G';
        else
            DosClose(h);
        l += 4;
    }
    if (base_name(a) == a) {            /* blosser Name nicht hier: wie   */
        static char t[FAPI_PATHLEN];    /* MKDOSIMG es meldet, in       */
        unsigned h = DosOpen(a);        /* \DOS\MDOS des Startlaufwerks */
        if (FAPI_FAILED(h)) {
            if (FAPI_FAILED(DosGetEnv("COMSPEC", t, sizeof(t))) || t[1] != ':')
                scopy(t, "C:", sizeof(t));
            t[2] = 0;
            scat(t, "\\DOS\\MDOS\\", sizeof(t));
            scat(t, a, sizeof(t));
            scopy(path, t, sizeof(path));
            l = slen(a);
        } else
            DosClose(h);
    }
    e = l >= 4 ? a + l - 4 : a;
    if (same(e, ".IMG")) {              /* Name fuer RBSHELL (INT E0h 19h) */
        const char *b = base_name(a);
        for (r = 0; r < 12 && b[r] && b[r] != '.'; r++)
            rb_iname[r] = up(b[r]);
        rb_iname[r] = 0;
        if (same(rb_iname, "FREEDOS"))
            rb_iname[0] = 0;
    }
again:
    if (same(e, ".COM"))
        load_com(a);
    else
        load_img(a);
    for (l = 0;;) {                     /* l = 1: Register zurueck   */
        r = DosRBox(RB_RUN, (unsigned)&rg, l);
        l = 0;
        if (r == RB_SWITCH)
            continue;
        if (r == RB_FETCH) {            /* Stueck des Abbilds holen  */
            fetch();
            continue;
        }
        if (r == RB_CALL) {             /* INT E0h: Redirector usw.  */
            box_call();
            l = 1;
            continue;
        }
        break;
    }
    if ((r & 0xFF) != RB_EXIT) {
        puts("Box: unerwarteter R\x81" "ckweg.\r\n");
        quit(255);
    }
    l = r >> 8;                         /* Grund (RBSHELL, Kernel)   */
    if (rb_perm && (l == 0xFF || (l >= 0xE0 && l < 0xE8))) {
        puts("Box mit Strg+Alt+Entf zur\x81" "ckgesetzt, startet neu.\r\n");
        rb_perm = 2;                    /* RBSHELL: ohne RBREADY, die */
        goto again;                     /* Box bleibt vorn (OS/2 1.x) */
    }
    if (l >= 0xE0 && l < 0xE8) {        /* Weg im Stummel (Fehlersuche) */
        puts("Box mit Strg+Alt+Entf beendet (Weg ");
        put_num(l & 7, 0, 0);
        puts(").\r\n");
        DosExit(l);
    }
    if (l >= 0xD0 && l < 0xE0) {        /* RBSHELL: EXEC gescheitert   */
        puts("Box beendet: COMMAND.COM lie\xE1 sich nicht starten (DOS-Fehler ");
        put_num(l & 15, 0, 0);
        puts(l == 0xD2 ? ", Datei nicht gefunden" : l == 0xD8 ? ", zu wenig Speicher" :
             l == 0xDB ? ", ung\x81ltiges Format" : "");
        puts(").\r\n");
        quit(l);
    }
    if (rb_cmd)                         /* /C: nur der Rueckgabewert     */
        DosExit(l);
    puts(l == 0xFF ? "Box mit Strg+Alt+Entf beendet.\r\n" :
         l == 0xF1 ? "Box beendet: COMMAND.COM mit Strg+C abgebrochen.\r\n" :
         l == 0xF2 ? "Box beendet: COMMAND.COM durch einen Fehler abgebrochen.\r\n" :
         l == 0xF3 ? "Box beendet: COMMAND.COM blieb resident.\r\n" :
         "Box beendet.\r\n");
    if (l && l < 0xF0) {
        puts("R\x81" "ckgabewert ");
        put_num(l, 0, 0);
        puts("\r\n");
    }
    DosExit(l);
}
