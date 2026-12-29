/* SPDX-License-Identifier: GPL-2.0-or-later */
/* KDC pruefen (LOGON, SSHDOM): nur der echte DC kennt den Schluessel dieses
   Rechners. Ein falscher KDC, der jedes Kennwort annimmt, faellt hier auf. */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "ldapc.h"

/* DER-Text gegen s, Gross/klein egal (AD unterscheidet nicht) -> 1 gleich */
static int teq(const struct tlv *t, const char *s)
{
    unsigned i;
    for (i = 0; i < t->n && s[i]; i++)
        if (up((char)t->p[i]) != up(s[i]))
            return 0;
    return i == t->n && !s[i];
}

/* Kontoname im Ticket gegen den eingetippten: auch "name@domaene", wenn es
   unsere ist (der KDC antwortet mit dem Kontonamen allein) */
static int user_ok(const struct tlv *t, const char *user, const char *realm)
{
    unsigned i, n;
    if (teq(t, user))
        return 1;
    for (i = 0; user[i] && user[i] != '@'; i++)
        ;
    if (!i || !user[i])
        return 0;
    n = i;
    if (!same(user + n + 1, realm) || t->n != n)
        return 0;
    for (i = 0; i < n; i++)
        if (up((char)t->p[i]) != up(user[i]))
            return 0;
    return 1;
}

/* Ticket hs mit dem Rechnerschluessel oeffnen; Sitzungsschluessel darin
   muss der sein, den der KDC uns gab, und das Ticket muss auf user in
   unserer Domaene lauten - sonst koennte ein falscher KDC das Ticket eines
   anderen Kontos vorlegen -> 1 = KDC echt */
int krb_host_ok(const struct kcred *hs, const struct djfile *df, const char *user)
{
    struct tlv t, s, x, c, k;
    const u8 *p, *e;
    u8 *pt;
    unsigned pl, kl, ok = 0;
    u32 et = 0;
    if (hs->tlen > LBUF)
        return 0;
    cr_cpy(tb, hs->tkt, hs->tlen);
    p = tb;
    if (der_get(&p, tb + hs->tlen, &t) || t.tag != 0x61)
        return 0;
    p = t.p;
    if (der_get(&p, t.p + t.n, &s) || s.tag != 0x30)
        return 0;
    for (p = s.p, c.n = 0; !der_get(&p, s.p + s.n, &x);)
        if (x.tag == 0xA3) {            /* enc-part: EncryptedData        */
            e = x.p;
            if (der_get(&e, x.p + x.n, &x) || x.tag != 0x30)
                return 0;
            for (e = x.p; !der_get(&e, x.p + x.n, &t);) {
                const u8 *q = t.p;
                if (der_get(&q, t.p + t.n, &k))
                    return 0;
                if (t.tag == 0xA0)
                    et = der_uint(&k);
                else if (t.tag == 0xA2 && k.tag == 0x04)
                    c = k;
            }
            break;
        }
    if (!c.n)
        return 0;
    if (et == 18) {
        if (krb_dec(df->key, 2, (u8 *)c.p, c.n, &pt, &pl))
            return 0;
    } else if (et == 23) {
        u8 k23[16];
        int r;
        krb_key23(df->pw, slen(df->pw), k23);
        r = krb_dec23(k23, 2, (u8 *)c.p, c.n, &pt, &pl);
        cr_zero(k23, sizeof(k23));
        if (r)
            return 0;
    } else
        return 0;
    /* EncTicketPart ::= [APPLICATION 3] SEQUENCE { [0] flags, [1] key, [2] crealm,
       [3] cname ... } */
    p = pt;
    if (der_get(&p, pt + pl, &t) || t.tag != 0x63)
        return 0;
    p = t.p;
    if (der_get(&p, t.p + t.n, &s) || s.tag != 0x30)
        return 0;
    for (p = s.p; !der_get(&p, s.p + s.n, &x);) {
        e = x.p;
        if (x.tag == 0xA2) {
            if (der_get(&e, x.p + x.n, &k) || !teq(&k, df->realm))
                return 0;
            ok |= 2;
        } else if (x.tag == 0xA3) {     /* PrincipalName: genau ein Teil  */
            if (der_get(&e, x.p + x.n, &x) || x.tag != 0x30)
                return 0;
            for (e = x.p; !der_get(&e, x.p + x.n, &t);)
                if (t.tag == 0xA1) {
                    const u8 *q = t.p;
                    if (der_get(&q, t.p + t.n, &c) || c.tag != 0x30)
                        return 0;
                    q = c.p;
                    if (der_get(&q, c.p + c.n, &k) || q != c.p + c.n || !user_ok(&k, user, df->realm))
                        return 0;
                    ok |= 4;
                }
        } else if (x.tag == 0xA1) {
            if (der_get(&e, x.p + x.n, &x) || x.tag != 0x30)
                return 0;
            for (e = x.p; !der_get(&e, x.p + x.n, &t);)
                if (t.tag == 0xA1) {
                    const u8 *q = t.p;
                    if (der_get(&q, t.p + t.n, &k) || k.tag != 0x04)
                        return 0;
                    kl = hs->etype == 18 ? 32 : 16;
                    if (k.n != kl || !cr_eq(k.p, hs->key, kl))
                        return 0;
                    ok |= 1;
                }
        }
    }
    return ok == 7;
}
