/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Schluesseldateien fuer SSH (keyfile.h). Eigene Umsetzung nach den
 * Beschreibungen (nur gelesen): OpenSSH PROTOCOL.key, bcrypt_pbkdf
 * (OpenBSD, T. Unangst), Blowfish (B. Schneier; Kern in blow386.asm).
 *
 * Arbeitsspeicher w: 0..4167 Blowfish, ab W_TXT Text bzw. Blob der Datei.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "tls.h"
#include "pki.h"
#include "keyfile.h"

#define W_TXT   4176                    /* Datei; danach der Blob darin   */
#define TXTMAX  (KF_WORK - W_TXT)

void bf_init(u32 *st);
void bf_expand(u32 *st, const u32 *key, const u32 *dat);
void bf_enc(u32 *st, u32 *b);

static const char MAGIC[] = "openssh-key-v1";   /* mit der 0 dahinter     */
static const char TYP[] = "ssh-ed25519";
static const char K_BEG[] = "-----BEGIN OPENSSH PRIVATE KEY-----";
static const char K_END[] = "-----END OPENSSH PRIVATE KEY-----";

/* Stellen im Blob von kf_load (0 = unverschluesselt) */
static u8 *b_salt, *b_priv;
static unsigned n_salt, n_priv, n_round;
static u8 is_cbc;

static u8 *p32(u8 *p, unsigned v)
{
    p[0] = p[1] = 0;
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
    return p + 4;
}

static u8 *pstr(u8 *p, const void *s, unsigned n)
{
    p = p32(p, n);
    cr_cpy(p, s, n);
    return p + n;
}

/* Zeichenkette ab *p -> Laenge, *s; -1 = laeuft ueber e hinaus */
static int gstr(u8 **p, u8 *e, u8 **s)
{
    unsigned n;
    if (e - *p < 4 || (*p)[0] || (*p)[1])
        return -1;
    n = (unsigned)(*p)[2] << 8 | (*p)[3];
    if (n > (unsigned)(e - *p) - 4)
        return -1;
    *s = *p + 4;
    *p += 4 + n;
    return (int)n;
}

void kf_blob(u8 *b, const u8 *pub)
{
    pstr(pstr(b, TYP, 11), pub, 32);
}

char *kf_b64(char *o, const u8 *d, unsigned n)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned a, b, c;
    while (n) {
        a = d[0];
        b = n > 1 ? d[1] : 0;
        c = n > 2 ? d[2] : 0;
        *o++ = t[a >> 2];
        *o++ = t[(a & 3) << 4 | b >> 4];
        *o++ = n > 1 ? t[(b & 15) << 2 | c >> 6] : '=';
        *o++ = n > 2 ? t[c & 63] : '=';
        n = n > 3 ? n - 3 : 0;
        d += 3;
    }
    *o = 0;
    return o;
}

static int unb64(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

/* ---- bcrypt_pbkdf --------------------------------------------------------- */
static u32 be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u16)p[2] << 8 | p[3];
}

static void sha(const u8 *a, unsigned an, const u8 *b, unsigned bn, u32 *o)
{
    static struct sha512 c;
    static u8 h[64];
    unsigned i;
    sha512_init(&c, 0);
    sha512_add(&c, a, an);
    if (bn)
        sha512_add(&c, b, bn);
    sha512_end(&c, h);
    for (i = 0; i < 16; i++)            /* Blowfish rechnet Big Endian    */
        o[i] = be32(h + 4 * i);
    cr_zero(h, sizeof(h));
    cr_zero(&c, sizeof(c));
}

static void bhash(u32 *st, const u32 *pw, const u32 *salt, u8 *out)
{
    static const u32 zero[16] = { 0 };
    static u32 d[8];
    unsigned i, k;
    bf_init(st);
    bf_expand(st, pw, salt);
    for (i = 0; i < 64; i++) {
        bf_expand(st, salt, zero);
        bf_expand(st, pw, zero);
    }
    for (i = 0; i < 8; i++)
        d[i] = be32((const u8 *)"OxychromaticBlowfishSwatDynamite" + 4 * i);
    for (i = 0; i < 64; i++)
        for (k = 0; k < 8; k += 2)
            bf_enc(st, d + k);
    cr_cpy(out, d, 32);                 /* je Doppelwort Little Endian    */
    cr_zero(d, sizeof(d));
}

void kf_kdf(const char *pass, const u8 *salt, unsigned sn, unsigned rounds, u8 *out,
            unsigned n, u8 *w)
{
    static u32 pw[16], sa[16];
    static u8 t[32], o[32], cnt[4];
    unsigned count, i, r, stride = (n + 31) / 32;
    sha((const u8 *)pass, slen(pass), 0, 0, pw);
    for (count = 1; count <= stride; count++) {
        p32(cnt, count);
        sha(salt, sn, cnt, 4, sa);
        bhash((u32 *)w, pw, sa, t);
        cr_cpy(o, t, 32);
        for (r = 1; r < rounds; r++) {
            sha(t, 32, 0, 0, sa);
            bhash((u32 *)w, pw, sa, t);
            for (i = 0; i < 32; i++)
                o[i] ^= t[i];
        }
        for (i = 0; i < 32 && i * stride + count - 1 < n; i++)
            out[i * stride + count - 1] = o[i];
    }
    cr_zero(w, W_TXT);
    cr_zero(pw, sizeof(pw));
    cr_zero(sa, sizeof(sa));
    cr_zero(t, sizeof(t));
    cr_zero(o, sizeof(o));
}

/* aes256 mit Schluessel und Startwert ki (48 Byte) ueber d; n % 16 == 0 */
static void crypt(const u8 *ki, u8 *d, unsigned n, int cbc)
{
    static struct aes a;
    static u8 iv[16], ks[16], c[16];
    unsigned i, k;
    aes_keyl(&a, ki, 32);
    cr_cpy(iv, ki + 32, 16);
    for (i = 0; i < n; i += 16) {
        if (cbc) {
            cr_cpy(c, d + i, 16);
            aes_dec(&a, c, ks);
            for (k = 0; k < 16; k++)
                d[i + k] = ks[k] ^ iv[k];
            cr_cpy(iv, c, 16);
            continue;
        }
        aes_enc(&a, iv, ks);
        for (k = 0; k < 16; k++)
            d[i + k] ^= ks[k];
        for (k = 16; k--; )
            if (++iv[k])
                break;
    }
    cr_zero(&a, sizeof(a));
    cr_zero(ks, 16);
}

/* ---- Datei ---------------------------------------------------------------- */
/* geheimen Teil auswerten; er steht danach auf 0 */
static int priv(struct keyf *k)
{
    u8 *p = b_priv, *e = b_priv + n_priv, *s;
    int n, r = KF_PASS;
    if (n_priv >= 8 && cr_eq(p, p + 4, 4)) {
        r = KF_BAD;
        p += 8;
        if (gstr(&p, e, &s) != 11 || !cr_eq(s, TYP, 11))
            r = KF_TYPE;
        else if (gstr(&p, e, &s) == 32 && cr_eq(s, k->pub, 32) &&
                 gstr(&p, e, &s) == 64 && cr_eq(s + 32, k->pub, 32)) {
            cr_cpy(k->seed, s, 32);
            n = gstr(&p, e, &s);
            if (n >= (int)sizeof(k->note))
                n = sizeof(k->note) - 1;
            if (n > 0)
                cr_cpy(k->note, s, n);
            k->note[n > 0 ? n : 0] = 0;
            k->enc = 0;
            r = KF_OK;
        }
    }
    cr_zero(b_priv, n_priv);
    return r;
}

int kf_load(const char *path, struct keyf *k, u8 *w)
{
    char *t = (char *)w + W_TXT, *q;
    u8 *o, *p, *e, *s;
    unsigned h, n, acc = 0, bits = 0;
    int v, i;
    cr_zero(k, sizeof(*k));
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return KF_NONE;
    n = DosRead(h, t, TXTMAX - 1);
    DosClose(h);
    if (FAPI_FAILED(n))
        return KF_BAD;
    t[n] = 0;
    for (q = t; *q && !cr_eq(q, K_BEG, sizeof(K_BEG) - 1); q++)
        ;
    if (!*q) {
        for (q = t; *q && !cr_eq(q, "PRIVATE KEY-----", 16); q++)
            ;
        v = *q ? KF_TYPE : KF_BAD;      /* altes PEM-Format: RSA, ECDSA   */
        cr_zero(w + W_TXT, TXTMAX);
        return v;
    }
    o = p = (u8 *)t;                    /* an Ort und Stelle: wird kuerzer */
    for (q += sizeof(K_BEG) - 1; *q && *q != '-' && *q != '='; q++) {
        v = unb64(*q);
        if (v < 0)
            continue;
        acc = acc << 6 | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            *o++ = (u8)(acc >> bits);
        }
    }
    e = o;
    cr_zero(e, (unsigned)((u8 *)t + TXTMAX - e));
    v = KF_BAD;
    b_salt = 0;
    if ((unsigned)(e - p) < sizeof(MAGIC) || !cr_eq(p, MAGIC, sizeof(MAGIC)))
        goto out;
    p += sizeof(MAGIC);
    i = gstr(&p, e, &s);                /* Verfahren                      */
    if (i < 0)
        goto out;
    is_cbc = i == 10 && cr_eq(s, "aes256-cbc", 10);
    k->enc = !(i == 4 && cr_eq(s, "none", 4));
    if (k->enc && !is_cbc && !(i == 10 && cr_eq(s, "aes256-ctr", 10)))
        goto out;
    i = gstr(&p, e, &s);                /* Ableitung                      */
    if (k->enc && !(i == 6 && cr_eq(s, "bcrypt", 6)))
        goto out;
    i = gstr(&p, e, &s);
    if (i < 0)
        goto out;
    if (k->enc) {
        o = s;
        i = gstr(&o, p, &b_salt);
        if (i < 1 || p - o != 4 || o[0] || o[1])
            goto out;
        n_salt = i;
        n_round = (unsigned)o[2] << 8 | o[3];
        if (!n_round)
            goto out;
    }
    if (e - p < 4 || p[3] != 1)         /* genau ein Schluessel           */
        goto out;
    p += 4;
    if (gstr(&p, e, &s) < 15)
        goto out;
    if (!cr_eq(s + 4, TYP, 11) || s[3] != 11) {
        v = KF_TYPE;
        goto out;
    }
    s += 15;
    if (p - s != 36 || gstr(&s, p, &o) != 32)
        goto out;
    cr_cpy(k->pub, o, 32);
    i = gstr(&p, e, &b_priv);
    if (i < 8 || (k->enc && (i & 15)))
        goto out;
    n_priv = i;
    if (k->enc)
        return KF_OK;
    v = priv(k);
    if (v == KF_PASS)
        v = KF_BAD;
out:
    cr_zero(w + W_TXT, TXTMAX);
    return v;
}

int kf_open(struct keyf *k, const char *pass, u8 *w)
{
    static u8 ki[48];
    u8 *keep = w + KF_WORK - 512;       /* Datei fuellt es nie so weit    */
    int r;
    if (!k->enc)
        return KF_OK;
    if (n_priv > 512 || b_priv + n_priv > keep)
        return KF_BAD;
    cr_cpy(keep, b_priv, n_priv);       /* fuer den naechsten Versuch     */
    kf_kdf(pass, b_salt, n_salt, n_round, ki, 48, w);
    crypt(ki, b_priv, n_priv, is_cbc);
    cr_zero(ki, sizeof(ki));
    r = priv(k);
    if (r == KF_PASS)
        cr_cpy(b_priv, keep, n_priv);
    else
        cr_zero(keep, n_priv);
    return r;
}

int kf_save(const char *path, const struct keyf *k, const char *pass, unsigned rounds, u8 *w)
{
    static u8 ki[48], salt[16];
    u8 *b = w + W_TXT, *p, *s;
    char *t = (char *)w, *q;
    unsigned h, n, i, t0;
    int bad;
    if (pass[0]) {
        tls_random(salt, 16);
        if (!rounds) {                  /* eine Runde = zwei bhash        */
            t0 = DosQTicks();
            kf_kdf("x", salt, 16, 1, ki, 48, w);
            t0 = DosQTicks() - t0;
            rounds = t0 < 50 ? 16 : t0 > 200 ? 4 : 800 / t0;
        }
        kf_kdf(pass, salt, 16, rounds, ki, 48, w);
    }
    cr_cpy(b, MAGIC, sizeof(MAGIC));
    p = b + sizeof(MAGIC);
    if (pass[0]) {
        p = pstr(p, "aes256-ctr", 10);
        p = pstr(p, "bcrypt", 6);
        p = p32(p, 24);
        p = pstr(p, salt, 16);
        p = p32(p, rounds);
    } else {
        p = pstr(p, "none", 4);
        p = pstr(p, "none", 4);
        p = p32(p, 0);
    }
    p = p32(p, 1);
    p = p32(p, KF_BLOB);
    kf_blob(p, k->pub);
    p += KF_BLOB + 4;                   /* + Laenge des geheimen Teils    */
    s = p;
    tls_random(p, 4);
    cr_cpy(p + 4, p, 4);
    p = pstr(p + 8, TYP, 11);
    p = pstr(p, k->pub, 32);
    p = p32(p, 64);
    cr_cpy(p, k->seed, 32);
    cr_cpy(p + 32, k->pub, 32);
    p = pstr(p + 64, k->note, slen(k->note));
    for (i = 1; (p - s) & (pass[0] ? 15 : 7); i++)
        *p++ = (u8)i;
    n = (unsigned)(p - s);
    p32(s - 4, n);
    if (pass[0])
        crypt(ki, s, n, 0);
    cr_zero(ki, sizeof(ki));
    n = (unsigned)(p - b);
    cr_cpy(t, K_BEG, sizeof(K_BEG) - 1);
    q = t + sizeof(K_BEG) - 1;
    *q++ = '\n';
    q = kf_b64(q, b, n);                /* passt: Blob < 700, w < 4176    */
    /* Zeilen zu 70 Zeichen: von hinten auseinanderziehen */
    n = (unsigned)(q - t) - sizeof(K_BEG);
    i = (n + 69) / 70;
    for (h = n; h--; )
        t[sizeof(K_BEG) + h + h / 70] = t[sizeof(K_BEG) + h];
    for (h = 1; h <= i; h++)
        t[sizeof(K_BEG) + (h < i ? h * 71 - 1 : n + i - 1)] = '\n';
    q = t + sizeof(K_BEG) + n + i;
    cr_cpy(q, K_END, sizeof(K_END) - 1);
    q += sizeof(K_END) - 1;
    *q++ = '\n';
    n = (unsigned)(q - t);
    h = DosCreate(path);
    bad = FAPI_FAILED(h) || DosWrite(h, t, n) != n;
    if (!FAPI_FAILED(h) && DosClose(h))
        bad = 1;
    cr_zero(w, KF_WORK);
    return bad ? KF_NONE : KF_OK;
}

const char *kf_err(int r)
{
    return r == KF_NONE ? "nicht gefunden" :
           r == KF_TYPE ? "nur ssh-ed25519 geht (SSHKEY legt einen an)" :
           r == KF_PASS ? "Passphrase falsch" : "kein Schl\x81ssel im Format von OpenSSH";
}

/* ---- Namen ---------------------------------------------------------------- */
void kf_path(char *p)
{
    if (!FAPI_FAILED(DosGetEnv("SSH_KEY", p, 128)) && p[0])
        return;
    if (FAPI_FAILED(DosGetEnv("COMSPEC", p, 128)) || p[1] != ':')
        scopy(p, "C:", 128);
    p[2] = 0;
    scat(p, "\\DOS\\SYSTEM\\SSHID.KEY", 128);
}

void kf_pubname(char *p, unsigned max)
{
    char *b = base_name(p), *d = 0;
    for (; *b; b++)
        if (*b == '.')
            d = b;
    if (d)
        *d = 0;
    scat(p, ".PUB", max);
}
