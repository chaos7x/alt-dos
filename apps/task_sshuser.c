/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSHUSER.EXE - Verwaltung des SSH-Servers (AT-DOS 6.9): Hostschluessel,
 * Benutzer, Schluessel. Aufgerufen wird es ueber SSHD (SSHD /USER ...),
 * das die Schalter weiterreicht: so bleibt der Dienst klein.
 * docs/SSH-SERVER.md.
 */
#include "fapi.h"
#include "util.h"
#include "tls.h"
#include "sshcfg.h"
#include "sshio.h"

static void say(const char *a, const char *b, const char *c)
{
    puts(a);
    puts(b);
    puts(c);
}

static int oops(const char *a, const char *b)
{
    say("SSHD: ", a, b);
    puts("\r\n");
    return 1;
}

static int wr(unsigned h, const char *s)
{
    unsigned n = slen(s);
    return DosWrite(h, s, n) != n;
}

/* SHA256-Fingerabdruck wie bei OpenSSH */
static void fprint(const u8 *blob, unsigned n)
{
    static struct sha256 c;
    static u8 h[32];
    static char o[48];
    sha256_init(&c);
    sha256_add(&c, blob, n);
    sha256_end(&c, h);
    cf_b64e(o, h, 32)[-1] = 0;
    say("SHA256:", o, "\r\n");
}

/* oeffentlichen Hostschluessel als Blob */
static unsigned hblob(u8 *b, const u8 *pub)
{
    cr_cpy(b, "\0\0\0\x0Bssh-ed25519\0\0\0 ", 19);
    cr_cpy(b + 19, pub, 32);
    return 51;
}

/* Kennwort ohne Anzeige; -1 = abgebrochen */
static int getpw(const char *ask, char *d, unsigned max)
{
    unsigned n = 0, c;
    puts(ask);
    for (;;) {
        c = KbdCharIn() & 0xFF;
        if (c == '\r')
            break;
        if (c == 27 || c == 3 || !c) {
            puts("\r\n");
            return -1;
        }
        if (c == 8) {
            if (n)
                n--;
        } else if (c >= 32 && n < max - 1)
            d[n++] = (char)c;
    }
    d[n] = 0;
    puts("\r\n");
    return (int)n;
}

/* Hostschluessel anlegen, wenn keiner da ist (neu: immer) */
static int hostkey(int neu)
{
    static u8 seed[32], pub[32], pool[34], b[52];
    static char l[150];
    unsigned h, n;
    char *p;
    if (!neu && !cf_hostkey(seed, pub)) {
        cr_zero(seed, 32);
        return 0;
    }
    /* der Zufall des Kernels stammt aus den Zeitpunkten der Interrupts;
       gleich nach dem Start sind das noch wenige: mit Tasten nachhelfen */
    for (;;) {
        fapi_call(FAPI_RANDOM, (unsigned)pool, sizeof(pool), 0);
        n = pool[32] | (unsigned)pool[33] << 8;
        if (n >= 256)
            break;
        puts("\rF\x81r den Schl\x81ssel bitte beliebige Tasten dr\x81" "cken ... ");
        put_num(256 - n, 4, 0);
        if (KbdCharIn() == 0)
            return oops("Abgebrochen.", "");
    }
    tls_random(seed, 32);
    puts("\rHostschl\x81ssel wird angelegt ...                              \r\n");
    ed25519_pub(pub, seed);
    p = l;
    cr_cpy(p, "ed25519 ", 8);
    p = cf_hex(p + 8, seed, 32);
    *p++ = ' ';
    p = cf_hex(p, pub, 32);
    cr_zero(seed, 32);
    scat(l, "\r\n", sizeof(l));
    h = DosCreate(cf_path("SSHD.KEY"));
    n = FAPI_FAILED(h) || wr(h, l);
    if (!FAPI_FAILED(h) && DosClose(h))
        n = 1;
    cr_zero(l, sizeof(l));
    if (n)
        return oops("Kann nicht schreiben: ", cf_path("SSHD.KEY"));
    cr_cpy(l, "ssh-ed25519 ", 12);
    cf_b64e(l + 12, b, hblob(b, pub));
    scat(l, " AT-DOS\r\n", sizeof(l));
    h = DosCreate(cf_path("SSHD.PUB"));
    if (!FAPI_FAILED(h)) {
        wr(h, l);
        DosClose(h);
    }
    puts("Fingerabdruck dieses Rechners: ");
    fprint(b, 51);
    return 0;
}

/* Datei f ohne die Zeilen des Benutzers name (trenn = Zeichen dahinter)
   neu schreiben, dazu die Zeile add -> Zahl der entfernten, -1 Fehler */
static int rewrite(const char *f, const char *name, char trenn, const char *add)
{
    static char neu[48], w[32];
    unsigned h, o, i;
    int n = 0, bad = 0;
    scopy(neu, cf_path("SSHD.NEW"), sizeof(neu));
    o = DosCreate(neu);
    if (FAPI_FAILED(o))
        return -1;
    h = cf_open(f);
    if (!FAPI_FAILED(h)) {
        while (cf_line(h)) {
            for (i = 0; i < 31 && cf_l[i] && cf_l[i] != trenn; i++)
                w[i] = cf_l[i];
            w[i] = 0;
            if (name && cf_l[i] == trenn && same(w, name)) {
                n++;
                continue;
            }
            bad |= wr(o, cf_l) | wr(o, "\r\n");
        }
        cf_done(h);
    }
    if (add)
        bad |= wr(o, add) | wr(o, "\r\n");
    if (DosClose(o) || bad) {
        DosDelete(neu);
        return -1;
    }
    DosDelete(cf_path(f));
    return DosMove(neu, cf_path(f)) ? -1 : n;
}

static int name_ok(const char *s)
{
    unsigned i;
    for (i = 0; s[i]; i++)
        if (!((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z') && !(s[i] >= '0' && s[i] <= '9') &&
            s[i] != '-' && s[i] != '_' && s[i] != '.')
            return 0;
    return i > 0 && i < 32;
}

/* Konto der Domaene freischalten: das Kennwort prueft spaeter der DC */
static int domuser(const char *nm)
{
    static char l[48];
    unsigned h = DosOpen(cf_path("DOMAIN.KEY"));
    int n;
    if (!name_ok(nm))
        return oops("Ung\x81ltiger Name (Buchstaben, Ziffern, - _ .): ", nm);
    if (FAPI_FAILED(h))
        return oops("Dieser Rechner ist keiner Dom\x84ne beigetreten (DOMJOIN).", "");
    DosClose(h);
    if (hostkey(0))
        return 1;
    scopy(l, nm, sizeof(l));
    scat(l, ":@", sizeof(l));
    n = rewrite("SSHD.USR", nm, ':', l);
    if (n < 0)
        return oops("Kann nicht schreiben: ", cf_path("SSHD.USR"));
    say("Dom\x84nenkonto ", nm, " freigeschaltet.\r\n");
    return 0;
}

static int user(const char *nm)
{
    static char a[101], b[304], l[180];
    static struct cf_user u;
    char *p;
    unsigned i;
    int n;
    if (!name_ok(nm))
        return oops("Ung\x81ltiger Name (Buchstaben, Ziffern, - _ .): ", nm);
    say("Kennwort f\x81r ", nm, " (mindestens 8 Zeichen, leer = nur mit Schl\x81sseldatei)\r\n");
    n = getpw("Kennwort: ", a, sizeof(a));
    if (n < 0)
        return oops("Abgebrochen.", "");
    if (n && n < 8)
        return oops("Das Kennwort ist zu kurz.", "");
    if (n && (getpw("Noch einmal: ", b, sizeof(b)) != n || !cr_eq(a, b, n))) {
        cr_zero(a, sizeof(a));
        cr_zero(b, sizeof(b));
        return oops("Die Kennw\x94rter sind verschieden.", "");
    }
    if (hostkey(0))
        return 1;
    cs_init();                          /* gerechnet wird mit UTF-8       */
    for (p = b, i = 0; a[i]; i++)
        p = cs_put(p, (u8)a[i]);
    *p = 0;
    if (slen(b) > 100) {
        cr_zero(a, sizeof(a));
        cr_zero(b, sizeof(b));
        return oops("Das Kennwort ist zu lang.", "");
    }
    scopy(l, nm, sizeof(l));
    if (!n)
        scat(l, ":*", sizeof(l));
    else {
        tls_random(u.salt, 16);
        cf_pbkdf2(b, u.salt, &u.iter, u.hash, 200);     /* rund 2 s        */
        p = l + slen(l);
        *p++ = ':';
        p = cf_hex(p, u.salt, 16);
        *p++ = ':';
        p = cf_dec(p, u.iter);
        *p++ = ':';
        cf_hex(p, u.hash, 32);
    }
    cr_zero(a, sizeof(a));
    cr_zero(b, sizeof(b));
    n = rewrite("SSHD.USR", nm, ':', l);
    if (n < 0)
        return oops("Kann nicht schreiben: ", cf_path("SSHD.USR"));
    say("Benutzer ", nm, n ? " ge\x84ndert.\r\n" : " angelegt.\r\n");
    return 0;
}

static const char *const ktyp[] = { "ssh-ed25519", "ecdsa-sha2-nistp256",
                                    "ecdsa-sha2-nistp384", "ssh-rsa", 0 };

/* Zeilen einer .pub-Datei uebernehmen */
static int addkey(const char *nm, const char *file)
{
    static u8 b[800];
    static char w[32], src[FAPI_PATHLEN];
    static char l[CF_LINE + 40];
    static struct cf_user u;
    unsigned h, i, any = 0;
    int n;
    char *p, *t;
    if (!name_ok(nm))
        return oops("Ung\x81ltiger Name: ", nm);
    if (cf_user(nm, &u))
        return oops("Diesen Benutzer gibt es nicht (SSHD /USER Name): ", nm);
    abs_path(file, src);
    for (;;) {
        h = DosOpen(src);
        if (FAPI_FAILED(h))
            return oops("Datei nicht gefunden: ", file);
        cf_reset();
        for (i = 0; i <= any && (n = cf_line(h)) != 0; i++)
            ;
        cf_done(h);
        if (!n)
            break;
        any++;                          /* die any. Zeile                 */
        for (t = cf_l; *t == ' '; t++)
            ;
        p = cf_word(t, w, sizeof(w));
        for (i = 0; ktyp[i] && !same(ktyp[i], w); i++)
            ;
        n = ktyp[i] ? cf_b64d(p, b, sizeof(b)) : -1;
        if (n < 40 || b[3] != slen(w) || !cr_eq(b + 4, w, slen(w)))
            return oops("Das ist kein \x94" "ffentlicher Schl\x81ssel (.pub) im Format von OpenSSH: ", file);
        puts("Schl\x81ssel ");
        puts(w);
        putc(' ');
        fprint(b, (unsigned)n);
        if (cf_keyok(nm, b, (unsigned)n)) {
            puts("  ist schon eingetragen.\r\n");
            continue;
        }
        h = DosOpen(src);               /* cf_keyok hat cf_l benutzt      */
        cf_reset();
        for (i = 0; i < any && !FAPI_FAILED(h) && cf_line(h); i++)
            ;
        cf_done(h);
        for (t = cf_l; *t == ' '; t++)
            ;
        scopy(l, nm, sizeof(l));
        scat(l, " ", sizeof(l));
        scat(l, t, sizeof(l));
        if (rewrite("SSHD.AUT", 0, ' ', l) < 0)
            return oops("Kann nicht schreiben: ", cf_path("SSHD.AUT"));
        say("  eingetragen f\x81r ", nm, ".\r\n");
    }
    return any ? 0 : oops("Die Datei ist leer: ", file);
}

static int list(void)
{
    static u8 seed[32], pub[32], b[800];
    static char w[32];
    static struct cf_user u;
    unsigned h, any = 0;
    int n;
    char *p;
    if (cf_hostkey(seed, pub))
        puts("Noch kein Hostschl\x81ssel (SSHD /USER legt ihn mit an).\r\n");
    else {
        puts("Dieser Rechner: ");
        fprint(b, hblob(b, pub));
    }
    cr_zero(seed, 32);
    h = cf_open("SSHD.USR");
    if (!FAPI_FAILED(h)) {
        while (cf_line(h))
            if (!cf_parse(cf_l, &u)) {
                any = 1;
                say("Benutzer ", u.name, u.lock == CF_DOM ? "  (Dom\x84ne)\r\n" : u.lock ? "  (nur mit Schl\x81sseldatei)\r\n" :
                    "  (Kennwort)\r\n");
            }
        cf_done(h);
    }
    cr_zero(&u, sizeof(u));
    if (!any)
        puts("Noch kein Benutzer. Anlegen: SSHD /USER Name\r\n");
    h = cf_open("SSHD.AUT");
    if (FAPI_FAILED(h))
        return 0;
    while (cf_line(h)) {
        p = cf_word(cf_l, w, sizeof(w));
        say("Schl\x81ssel von ", w, ": ");
        p = cf_word(p, w, sizeof(w));
        n = cf_b64d(p, b, sizeof(b));
        puts(w);
        putc(' ');
        if (n > 0)
            fprint(b, (unsigned)n);
        else
            puts("?\r\n");
    }
    cf_done(h);
    return 0;
}

static int cmd(char *args)
{
    static char w[16], nm[40], f[FAPI_ARGLEN];
    char *p = cf_word(args, w, sizeof(w));
    int n, k;
    p = cf_word(p, nm, sizeof(nm));
    word(p, f, sizeof(f));
    if (same(w, "/NEWKEY"))
        return hostkey(1);
    if (same(w, "/USER") && nm[0])
        return !f[0] ? user(nm) : same(f, "/DOMAIN") ? domuser(nm) : -1;
    if (same(w, "/KEY") && nm[0] && f[0])
        return addkey(nm, f);
    if (same(w, "/DEL") && nm[0]) {
        n = rewrite("SSHD.USR", nm, ':', 0);
        k = rewrite("SSHD.AUT", nm, ' ', 0);
        if (n < 0 || k < 0)
            return oops("Kann nicht schreiben: ", cf_path("SSHD.USR"));
        if (!n && !k)
            return oops("Diesen Benutzer gibt es nicht: ", nm);
        say("Benutzer ", nm, " gel\x94scht.\r\n");
        return 0;
    }
    if (same(w, "/LIST"))
        return list();
    return -1;
}

void main(void)
{
    static char args[FAPI_ARGLEN];
    int r;
    DosGetArgs(args);
    r = cmd(skip(args));
    if (r < 0) {
        puts("Teil des SSH-Servers, siehe SSHD /?\r\n");
        r = 2;
    }
    DosExit(r);
}
