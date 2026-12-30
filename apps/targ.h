/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Schalter und Dateinamen fuer die kleinen Textwerkzeuge (SPLIT, CMP,
 * PASTE ...): Schalter wie bei getopt, auch gehaeuft (-sb) und hinter den
 * Namen, Wert angehaengt oder als naechstes Wort. Wird per #include
 * eingebunden, nicht gelinkt; vorher PROG (Name fuer Meldungen) festlegen
 * und usage() schreiben. Meldungen gehen nach STDERR - die Ausgabe ist
 * meist umgeleitet.
 */
#ifndef TARG_H
#define TARG_H

static void usage(void);

static char ta_args[FAPI_ARGLEN], ta_ops[FAPI_ARGLEN], ta_w[FAPI_PATHLEN], ta_v[FAPI_PATHLEN];
static char *ta_p, *opt_arg;            /* opt_arg: Wert des Schalters   */
static unsigned ta_i, ta_on, nops, ta_end;

static void eputs(const char *s)
{
    DosWrite(STDERR, s, slen(s));
}

void fail(const char *a, const char *b)     /* "PROG: a b" */
{
    eputs(PROG ": ");
    eputs(a);
    eputs(b);
    eputs("\r\n");
}

static void ta_open(void)
{
    DosGetArgs(ta_args);
    ta_p = skip(ta_args);
}

/* naechster Schalter (spec wie getopt: "ab:c") oder 0; Namen landen in op() */
static char opt_next(const char *spec)
{
    char c;
    const char *s;
    for (;;) {
        if (ta_i && (c = ta_w[ta_i]) != 0) {
            ta_i++;
            for (s = spec; *s && (*s != c || c == ':'); s++)
                ;
            if (!*s) {
                fail("unbekannter Schalter ", ta_w);
                DosExit(2);
            }
            if (s[1] == ':') {
                opt_arg = ta_w + ta_i;
                if (!*opt_arg) {
                    if (!*ta_p) {
                        fail("Wert fehlt hinter ", ta_w);
                        DosExit(2);
                    }
                    ta_p = word(ta_p, ta_v, sizeof(ta_v));
                    opt_arg = ta_v;
                }
                ta_i = 0;
            }
            return c;
        }
        ta_i = 0;
        if (!*ta_p)
            return 0;
        ta_p = word(ta_p, ta_w, sizeof(ta_w));
        if ((ta_w[0] == '/' && ta_w[1] == '?' && !ta_w[2]) || same(ta_w, "--help")) {
            usage();
            DosExit(0);
        }
        if (!ta_end && ta_w[0] == '-' && ta_w[1] == '-' && !ta_w[2])
            ta_end = 1;
        else if (!ta_end && ta_w[0] == '-' && ta_w[1])
            ta_i = 1;
        else {
            scopy(ta_ops + ta_on, ta_w, sizeof(ta_ops) - ta_on);
            ta_on += slen(ta_w) + 1;
            nops++;
        }
    }
}

char *op(unsigned i)                    /* i-ter Name (ab 0)             */
{
    char *s = ta_ops;
    while (i--)
        s += slen(s) + 1;
    return s;
}

/* Zahl mit K/M; Fehler beendet das Programm */
unsigned long num(const char *s)
{
    unsigned long v = 0;
    const char *a = s;
    while (*s >= '0' && *s <= '9')
        v = (v << 3) + (v << 1) + (unsigned)(*s++ - '0');
    if (up(*s) == 'K') { v <<= 10; s++; }
    else if (up(*s) == 'M') { v <<= 20; s++; }
    if (s == a || *s) {
        fail("keine Zahl: ", a);
        DosExit(2);
    }
    return v;
}

unsigned open_in(const char *n)         /* "-" = Standardeingabe         */
{
    unsigned h;
    if (n[0] == '-' && !n[1])
        return STDIN;
    h = DosOpen(n);
    if (FAPI_FAILED(h))
        fail("Datei nicht gefunden: ", n);
    return h;
}

#ifdef TA_FILES
/* fn fuer jeden Namen, Platzhalter aufgeloest; ohne Namen fn("-") */
static void each_file(void (*fn)(const char *))
{
    static struct fapi_dirent de;
    static char dir[FAPI_PATHLEN], pat[FAPI_PATHLEN], path[FAPI_PATHLEN];
    unsigned i, n, any;
    char *b;
    if (!nops)
        fn("-");
    for (i = 0; i < nops; i++) {
        if (!has_wild(op(i))) {
            fn(op(i));
            continue;
        }
        scopy(path, op(i), sizeof(path));
        b = base_name(path);
        scopy(pat, b, sizeof(pat));
        scopy(dir, path, sizeof(dir));
        dir[b - path] = 0;              /* mit \ bzw. : am Ende          */
        abs_path(dir[0] ? dir : ".", path);
        for (n = 0, any = 0; !FAPI_FAILED(DosFindEntry(&de, n, path)); n++) {
            if ((de.attr & 0x18) || !match(de.name, pat))
                continue;
            any = 1;
            scopy(ta_v, dir, sizeof(ta_v));
            scat(ta_v, de.name, sizeof(ta_v));
            fn(ta_v);
        }
        if (!any)
            fail("Datei nicht gefunden: ", op(i));
    }
}
#endif

#ifdef TA_RD                            /* mehrere Eingaben gleichzeitig */
struct rd {
    unsigned h, pos, len;
    unsigned char b[TA_RD];
};

static int rd_get(struct rd *r)
{
    if (r->pos >= r->len) {
        r->len = DosRead(r->h, r->b, TA_RD);
        r->pos = 0;
        if (FAPI_FAILED(r->len) || !r->len) {
            r->len = 0;
            return -1;
        }
    }
    return r->b[r->pos++];
}
#endif

#endif
