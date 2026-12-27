/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Kennwoerter und Schluessel der Benutzer pruefen (SSHSRV), siehe sshcfg.h */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "sshcfg.h"

/* HMAC mit festem Schluessel: nur die beiden Zwischenstaende kopieren, das
   spart je Runde zwei der vier Bloecke */
void cf_pbkdf2(const char *pw, const u8 *salt, unsigned long *iter, u8 *out, unsigned t100)
{
    static struct sha256 in, ot, c;
    static u8 k[64], u[32];
    static const u8 one[4] = { 0, 0, 0, 1 };
    unsigned i, n = slen(pw), t0;
    unsigned long it = 0;
    cr_zero(k, 64);
    if (n > 64) {
        sha256_init(&c);
        sha256_add(&c, pw, n);
        sha256_end(&c, k);
    } else
        cr_cpy(k, pw, n);
    for (i = 0; i < 64; i++)
        k[i] ^= 0x36;
    sha256_init(&in);
    sha256_add(&in, k, 64);
    for (i = 0; i < 64; i++)
        k[i] ^= 0x36 ^ 0x5C;
    sha256_init(&ot);
    sha256_add(&ot, k, 64);
    cr_cpy(&c, &in, sizeof(c));
    sha256_add(&c, salt, 16);
    sha256_add(&c, one, 4);
    sha256_end(&c, u);
    t0 = DosQTicks();
    cr_zero(out, 32);
    for (;;) {
        cr_cpy(&c, &ot, sizeof(c));
        sha256_add(&c, u, 32);
        sha256_end(&c, u);
        for (i = 0; i < 32; i++)
            out[i] ^= u[i];
        it++;
        if (t100) {                     /* ausmessen: nur volle 64 Runden */
            if (!((unsigned)it & 63) && it >= 1024 &&
                (it >= 400000UL || (unsigned)(DosQTicks() - t0) >= t100))
                break;
        } else if (it >= *iter)
            break;
        cr_cpy(&c, &in, sizeof(c));
        sha256_add(&c, u, 32);
        sha256_end(&c, u);
    }
    *iter = it;
    cr_zero(k, 64);
    cr_zero(u, 32);
    cr_zero(&in, sizeof(in));
    cr_zero(&ot, sizeof(ot));
}

/* Unbekannte Benutzer kosten dieselbe Rechenzeit wie bekannte: die Antwort
   verraet nicht, welche Namen es gibt */
int cf_pwok(const char *name, const char *pw)
{
    static struct cf_user u;
    static u8 h[32];
    int ok = !cf_user(name, &u) && !u.lock;
    if (!ok) {                          /* Runden wie beim ersten mit     */
        unsigned h = cf_open("SSHD.USR");       /* Kennwort               */
        u.lock = 1;
        if (!FAPI_FAILED(h)) {
            while (u.lock && cf_line(h))
                if (cf_parse(cf_l, &u))
                    u.lock = 1;
            cf_done(h);
        }
        if (u.lock)
            u.iter = 1024;
        cr_zero(u.salt, 16);
    }
    if (slen(pw) > 100)
        ok = 0;
    cf_pbkdf2(pw, u.salt, &u.iter, h, 0);
    ok = cr_eq(h, u.hash, 32) && ok && *pw;
    cr_zero(h, 32);
    cr_zero(&u, sizeof(u));
    return ok;
}

/* SSHD.AUT: "Benutzer ssh-ed25519 AAAA... Bemerkung" */
int cf_keyok(const char *name, const u8 *blob, unsigned n)
{
    static struct cf_user u;
    static u8 b[800];
    static char w[32];
    unsigned h;
    char *p;
    int ok = 0;
    if (cf_user(name, &u))
        return 0;
    h = cf_open("SSHD.AUT");
    if (FAPI_FAILED(h))
        return 0;
    while (!ok && cf_line(h)) {
        if (cf_l[0] == ';' || cf_l[0] == '#')
            continue;
        p = cf_word(cf_l, w, sizeof(w));
        if (!same(w, name))
            continue;
        p = cf_word(p, w, sizeof(w));
        ok = cf_b64d(p, b, sizeof(b)) == (int)n && cr_eq(b, blob, n);
    }
    cf_done(h);
    return ok;
}
