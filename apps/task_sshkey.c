/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSHKEY.EXE - Schluessel fuer SSH, SFTP und SCP (wie ssh-keygen):
 *   SSHKEY [-f Datei] [-C Text] [-N Passphrase] [-a Runden]   anlegen
 *   SSHKEY -l|-y [-f Datei]     Fingerabdruck / oeffentlichen Schluessel zeigen
 *   SSHKEY -p [-f Datei] [-P alt] [-N neu] [-a Runden]   Passphrase aendern
 *   SSHKEY -R Rechner[:Port]    Rechner aus SSHHOSTS.TXT nehmen
 * Dateien im Format von OpenSSH (keyfile.h), nur ssh-ed25519. Vorgabe
 * %SSH_KEY% bzw. X:\DOS\SYSTEM\SSHID.KEY, der oeffentliche Teil daneben
 * als .PUB. ERRORLEVEL: 0 ok, 1 Fehler, 2 Aufruf.
 */
#include "fapi.h"
#include "util.h"
#include "tls.h"
#include "keyfile.h"

#define PROG "SSHKEY"
#include "targ.h"

static u8 work[KF_WORK];
static struct keyf k;
static char path[130], pub[130], pw[128], pw2[128], line[256];

static void usage(void)
{
    puts("SSHKEY [-f Datei] [-C Text] [-N Passphrase] [-a Runden]   Schl\x81ssel anlegen\r\n"
         "SSHKEY -l | -y [-f Datei]    Fingerabdruck / \x94" "ffentlichen Schl\x81ssel zeigen\r\n"
         "SSHKEY -p [-f Datei] [-P alt] [-N neu]    Passphrase \x84ndern\r\n"
         "SSHKEY -R Rechner[:Port]     bekannten Rechner vergessen\r\n"
         "Ohne -f gilt %SSH_KEY%, sonst \\DOS\\SYSTEM\\SSHID.KEY.\r\n");
}

static void die(const char *a, const char *b)
{
    cr_zero(&k, sizeof(k));
    cr_zero(pw, sizeof(pw));
    cr_zero(pw2, sizeof(pw2));
    if (a)
        fail(a, b);
    DosExit(1);
}

static void get_pw(const char *ask, char *d)
{
    unsigned n = 0, c;
    puts(ask);
    for (;;) {
        c = KbdCharIn() & 0xFF;
        if (c == '\r')
            break;
        if (c == 27 || c == 3) {
            puts("\r\n");
            die("Abgebrochen.", "");
        }
        if (c == 8) {
            if (n)
                n--;
        } else if (c >= ' ' && n < sizeof(pw) - 1)
            d[n++] = (char)c;
    }
    d[n] = 0;
    puts("\r\n");
}

static void new_pw(void)
{
    get_pw("Passphrase (leer = keine): ", pw);
    get_pw("Noch einmal: ", pw2);
    if (slen(pw) != slen(pw2) || !cr_eq(pw, pw2, slen(pw)))
        die("Die Passphrasen sind verschieden.", "");
}

/* der Zufall des Kernels stammt aus den Zeitpunkten der Interrupts; gleich
   nach dem Start sind das wenige: mit Tasten nachhelfen (wie SSHUSER) */
static void entropy(void)
{
    static u8 pool[34];
    unsigned n;
    for (;;) {
        fapi_call(FAPI_RANDOM, (unsigned)pool, sizeof(pool), 0);
        n = pool[32] | (unsigned)pool[33] << 8;
        if (n >= 256)
            return;
        puts("\rF\x81r den Schl\x81ssel bitte beliebige Tasten dr\x81" "cken ... ");
        put_num(256 - n, 4, 0);
        if (KbdCharIn() == 0)
            die("Abgebrochen.", "");
    }
}

static void pub_line(void)              /* -> line                        */
{
    static u8 b[KF_BLOB];
    char *p;
    kf_blob(b, k.pub);
    scopy(line, "ssh-ed25519 ", sizeof(line));
    p = kf_b64(line + 12, b, KF_BLOB);
    if (k.note[0]) {
        *p++ = ' ';
        scopy(p, k.note, sizeof(k.note));
    }
    scat(line, "\n", sizeof(line));     /* LF: haengt man auf dem Server an */
}

static void fprint(void)
{
    static struct sha256 c;
    static u8 b[KF_BLOB], h[32];
    char *p;
    kf_blob(b, k.pub);
    sha256_init(&c);
    sha256_add(&c, b, KF_BLOB);
    sha256_end(&c, h);
    scopy(line, "256 SHA256:", sizeof(line));
    p = kf_b64(line + 11, h, 32);
    p[-1] = 0;                          /* ohne '=' wie OpenSSH           */
    puts(line);
    putc(' ');
    puts(k.note[0] ? k.note : "-");
    puts(" (ED25519)\r\n");
}

static void save_pub(void)
{
    unsigned h, n;
    int bad;
    pub_line();
    n = slen(line);
    h = DosCreate(pub);
    bad = FAPI_FAILED(h) || DosWrite(h, line, n) != n;
    if (!FAPI_FAILED(h) && DosClose(h))
        bad = 1;
    if (bad)
        die("Kann nicht schreiben: ", pub);
}

static void load(void)
{
    int r = kf_load(path, &k, work);
    if (r) {
        puts(path);
        puts(": ");
        die(kf_err(r), "");
    }
}

static void save(unsigned rounds)
{
    static char neu[134];
    if (pw[0])
        puts("Passphrase wird verrechnet ...\r\n");
    scopy(neu, path, sizeof(neu));      /* erst neu, dann tauschen        */
    kf_pubname(neu, sizeof(neu));
    scopy(neu + slen(neu) - 3, "NEW", 4);
    if (kf_save(neu, &k, pw, rounds, work)) {
        DosDelete(neu);
        die("Kann nicht schreiben: ", neu);
    }
    DosDelete(path);
    if (DosMove(neu, path))
        die("Kann nicht schreiben: ", path);
}

/* Rechner aus der Liste der bekannten nehmen */
static void forget(const char *host)
{
    static char f[2048], o[2048], w[160];
    unsigned h, n, i, j, m = 0, hit = 0;
    if (FAPI_FAILED(DosGetEnv("SSH_HOSTS", path, 128)) || !path[0]) {
        if (FAPI_FAILED(DosGetEnv("COMSPEC", path, 128)) || path[1] != ':')
            scopy(path, "C:", sizeof(path));
        path[2] = 0;
        scat(path, "\\DOS\\SYSTEM\\SSHHOSTS.TXT", sizeof(path));
    }
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        die("Noch kein Rechner bekannt.", "");
    n = DosRead(h, f, sizeof(f) - 1);
    DosClose(h);
    if (FAPI_FAILED(n))
        die("Lesefehler: ", path);
    f[n] = 0;
    for (i = 0; i < n; i = j) {
        for (j = i; j < n && f[j] != '\n'; j++)
            ;
        if (j < n)
            j++;
        word(f + i, w, sizeof(w));
        if (same(w, host)) {
            hit = 1;
            continue;
        }
        cr_cpy(o + m, f + i, j - i);
        m += j - i;
    }
    if (!hit)
        die("Nicht in der Liste: ", host);
    h = DosCreate(path);
    n = FAPI_FAILED(h) || (m && DosWrite(h, o, m) != m);
    if (!FAPI_FAILED(h) && DosClose(h))
        n = 1;
    if (n)
        die("Kann nicht schreiben: ", path);
    puts(host);
    puts(" ist vergessen.\r\n");
}

void main(void)
{
    static struct fapi_netif ni;
    char c, what = 0;
    int have_n = 0, have_p = 0, r;
    unsigned rounds = 0, h;
    ta_open();
    while ((c = opt_next("t:f:C:N:P:a:R:lyp")) != 0)
        switch (c) {
        case 't':
            if (!same(opt_arg, "ed25519")) {
                fail("nur ed25519 geht, nicht ", opt_arg);
                DosExit(2);
            }
            break;
        case 'f': scopy(path, opt_arg, sizeof(path) - 5); break;
        case 'C': scopy(k.note, opt_arg, sizeof(k.note)); break;
        case 'N': scopy(pw, opt_arg, sizeof(pw)); have_n = 1; break;
        case 'P': scopy(pw2, opt_arg, sizeof(pw2)); have_p = 1; break;
        case 'a':
            rounds = (unsigned)num(opt_arg);
            if (!rounds || rounds > 1000) {
                fail("Runden: 1 bis 1000", "");
                DosExit(2);
            }
            break;
        case 'R':
            forget(opt_arg);
            DosExit(0);
        default: what = c;
        }
    if (nops) {
        usage();
        DosExit(2);
    }
    if (!path[0])
        kf_path(path);
    scopy(pub, path, sizeof(pub));
    kf_pubname(pub, sizeof(pub));
    if (same(pub, path)) {
        fail("-f nennt die geheime Datei, nicht die .PUB: ", path);
        DosExit(2);
    }
    if (what == 'l' || what == 'y') {   /* der oeffentliche Teil steht
                                           auch verschluesselt offen da   */
        load();
        cr_zero(k.seed, 32);
        if (what == 'l')
            fprint();
        else {
            pub_line();
            puts(line);
        }
        DosExit(0);
    }
    if (what == 'p') {
        load();
        if (k.enc) {
            if (!have_p)
                get_pw("Bisherige Passphrase: ", pw2);
            r = kf_open(&k, pw2, work);
            if (r)
                die(kf_err(r), "");
        }
        if (!have_n)
            new_pw();
        save(rounds);
        cr_zero(&k, sizeof(k));
        cr_zero(pw, sizeof(pw));
        cr_zero(pw2, sizeof(pw2));
        puts("Passphrase ge\x84ndert: ");
        puts(path);
        puts("\r\n");
        DosExit(0);
    }
    h = DosOpen(path);
    if (!FAPI_FAILED(h)) {
        DosClose(h);
        puts(path);
        puts(" gibt es schon. \x9A" "berschreiben (J/N)? ");
        if (!ask_yn())
            die(0, 0);
    }
    if (!have_n)
        new_pw();
    if (!k.note[0]) {                   /* Benutzer@Rechner               */
        if (FAPI_FAILED(DosGetEnv("USER", k.note, 32)) || !k.note[0])
            scopy(k.note, "atdos", sizeof(k.note));
        if (!DosNet(NET_IFINFO, &ni, sizeof(ni)) && ni.host[0]) {
            scat(k.note, "@", sizeof(k.note));
            scat(k.note, ni.host, sizeof(k.note));
        }
    }
    entropy();
    puts("\rSchl\x81ssel wird angelegt ...                                   \r\n");
    tls_random(k.seed, 32);
    ed25519_pub(k.pub, k.seed);
    save(rounds);
    cr_zero(k.seed, 32);
    cr_zero(pw, sizeof(pw));
    cr_zero(pw2, sizeof(pw2));
    save_pub();
    puts("Geheim:      ");
    puts(path);
    puts("\r\n\x99" "ffentlich:  ");
    puts(pub);
    puts("   (geh\x94rt auf den Server, authorized_keys)\r\n");
    fprint();
    DosExit(0);
}
