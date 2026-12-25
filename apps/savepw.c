/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * savepw.c - Kennwort des Bildschirmschoners, per #include in
 * task_atsaver.c (fragt) und ctl_desk.c (aendert). CONTROL.INI
 * [Schoner.AT-DOS] Kennwort= Salz (8 Byte) und SHA-256 hexadezimal, Schutz=
 * 1 = beim Beenden fragen. Der Schutz haelt nur in der Oberflaeche:
 * Sitzungswechsel (Alt+Esc) und Neustart gehen am Schoner vorbei.
 */
#define PW_MAX 32
static const char pw_ini[] = "CONTROL.INI", pw_sec[] = "Schoner.AT-DOS";

static void pw_hex(char *o, const BYTE *b, short n)
{
    static const char z[] = "0123456789ABCDEF";
    while (n--) {
        *o++ = z[*b >> 4];
        *o++ = z[*b++ & 15];
    }
    *o = 0;
}
/* 64 Runden: auf einem 286 noch unter einer Sekunde */
static void pw_hash(const BYTE *salt, const char *pw, BYTE *out)
{
    static struct sha256 c;
    short n, i;
    for (n = 0; pw[n]; n++)
        ;
    for (i = 0; i < 64; i++) {
        sha256_init(&c);
        if (i)
            sha256_add(&c, out, 32);
        sha256_add(&c, salt, 8);
        sha256_add(&c, pw, n);
        sha256_end(&c, out);
    }
}
static short pw_nib(char c) { return c >= 'A' ? c - 'A' + 10 : c - '0'; }

/* 1 = stimmt; pw = 0: gibt es ueberhaupt eins? */
static short pw_ok(const char *pw)
{
    static char t[84], v[68];
    static BYTE salt[8], h[32];
    short i;
    if (GuiGetProfile(pw_ini, pw_sec, "Kennwort", "", t, sizeof(t)) != 80)
        return !pw ? 0 : 1;                     /* keins: alles stimmt    */
    if (!pw)
        return 1;
    for (i = 0; i < 8; i++)
        salt[i] = (BYTE)(pw_nib(t[i * 2]) << 4 | pw_nib(t[i * 2 + 1]));
    pw_hash(salt, pw, h);
    pw_hex(v, h, 32);
    for (i = 0; i < 64 && v[i] == t[16 + i]; i++)
        ;
    return i == 64;
}
