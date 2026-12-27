/* SPDX-License-Identifier: GPL-2.0-or-later */
/* KDC pruefen (LOGON, SSHDOM): nur der echte DC kennt den Schluessel dieses
   Rechners. Ein falscher KDC, der jedes Kennwort annimmt, faellt hier auf. */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "ldapc.h"

/* Ticket hs mit dem Rechnerschluessel oeffnen; Sitzungsschluessel darin
   muss der sein, den der KDC uns gab -> 1 = KDC echt */
int krb_host_ok(const struct kcred *hs, const struct djfile *df)
{
    struct tlv t, s, x, c, k;
    const u8 *p, *e;
    u8 *pt;
    unsigned pl, kl;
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
    /* EncTicketPart ::= [APPLICATION 3] SEQUENCE { [0] flags, [1] key } */
    p = pt;
    if (der_get(&p, pt + pl, &t) || t.tag != 0x63)
        return 0;
    p = t.p;
    if (der_get(&p, t.p + t.n, &s) || s.tag != 0x30)
        return 0;
    for (p = s.p; !der_get(&p, s.p + s.n, &x);)
        if (x.tag == 0xA1) {
            e = x.p;
            if (der_get(&e, x.p + x.n, &x) || x.tag != 0x30)
                return 0;
            for (e = x.p; !der_get(&e, x.p + x.n, &t);)
                if (t.tag == 0xA1) {
                    const u8 *q = t.p;
                    if (der_get(&q, t.p + t.n, &k) || k.tag != 0x04)
                        return 0;
                    kl = hs->etype == 18 ? 32 : 16;
                    return k.n == kl && cr_eq(k.p, hs->key, kl);
                }
            return 0;
        }
    return 0;
}
