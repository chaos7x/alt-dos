/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TCPIP.SYS - Firewall: Regeln je Programm (in tcpip.c eingebunden, hinter
 * same_net). Entwurf docs/NETZWERK.md, Abschnitt Firewall.
 *
 * Regeln wie Ketten bei iptables: je Richtung gilt die erste passende
 * (ALLOW oder DENY, FWR_DENY), danach die Vorgabe. Eingehend ist ohne
 * Regel alles gesperrt ausser Antworten (TCP ueber die Verbindung, UDP
 * ueber die Gegenstellen, denen der Socket geschrieben hat); eine Regel
 * prueft Programm des lauschenden Sockets ("*" = jedes), Protokoll, Ports,
 * Herkunft. Lauschen allein oeffnet nichts. PING von aussen: eigenes Netz,
 * solange keine DENY-Regel passt, sonst nur per Regel (Programm "*",
 * Protokoll ICMP). Ausgehend (FWR_OUT, seit 6.6): Programm, Protokoll,
 * Zielport, Ziel bei connect, jedem Datagramm und NET_PING; ohne Regel
 * die Vorgabe fw_opol (ab Werk frei). Verkehr des Stapels selbst (DHCP,
 * DNS-Aufloesung, NDP, Antworten) ist nie betroffen. Abgewiesenes zaehlt
 * fw_drop und geht hoechstens einmal je Sekunde ins DMESG (DH_KLOG).
 */
#define NFWR    16

static struct fapi_fwrule fwr[NFWR];
static unsigned char fw_n;              /* Regeln belegt                   */
static unsigned char fw_opol;           /* ausgehend ohne Regel: 1 = sperren */
static unsigned char fw_log = 1;        /* Abgewiesenes ins DMESG          */
static unsigned long fw_drop, fw_pass;
static unsigned long fw_lsec = 0xFFFFFFFFUL;    /* letzte Meldung          */
static unsigned fw_quiet;               /* seitdem verschluckt             */

/* Der eigene Rechner (Schleife) ist immer erlaubt. Als Absender kommt so
   ein Paket nie von aussen (ip4_in laesst es fallen). */
static int own16(const unsigned char __far *a)
{
    return is_v4(a) && own4(a + 12);
}

static int up(int c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

static int prog_eq(const char *r, const char __far *p)
{
    unsigned k;
    if (r[0] == '*' && !r[1])
        return 1;
    for (k = 0; k < 13; k++) {
        if (up(r[k]) != up(p[k]))
            return 0;
        if (!r[k])
            return 1;
    }
    return 1;
}

/* Absender a (16 Byte, IPv4 als ::ffff:a.b.c.d) im Netz der Regel?
   LOCAL: IPv4 im Netz der Karte, IPv6 link-lokal oder eigenes Praefix.
   Sonst die ersten plen Bit (ANY = 0: alle; IPv4-Netze haben 96 + n). */
static int net_in(struct fapi_fwrule *r, const unsigned char __far *a, int i)
{
    unsigned b = r->plen, k;
    if (r->flags & FWR_LOCAL) {
        if (i >= 0)
            return is_v4(a) ? same_net(&nif[i], a + 12) : v6_onlink(i, a);
        for (k = 0; k < NNETIF; k++)    /* ausgehend: irgendeine Karte    */
            if (nif[k].up && (is_v4(a) ? same_net(&nif[k], a + 12) : v6_onlink(k, a)))
                return 1;
        return 0;
    }
    for (k = 0; k < 16 && b; k++) {
        unsigned char m = b >= 8 ? 0xFF : (unsigned char)(0xFF << (8 - b));
        if ((a[k] & m) != (r->net[k] & m))
            return 0;
        b = b >= 8 ? b - 8 : 0;
    }
    return 1;
}

static char fw_line[144];

static char *fw_dec(char *p, unsigned v)
{
    char t[6];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *p++ = t[--n];
    return p;
}

static char *fw_hex(char *p, unsigned w)
{
    static const char hx[] = "0123456789abcdef";
    if (w >= 0x1000) *p++ = hx[w >> 12];
    if (w >= 0x100) *p++ = hx[(w >> 8) & 15];
    if (w >= 0x10) *p++ = hx[(w >> 4) & 15];
    *p++ = hx[w & 15];
    return p;
}

static void fw_note(unsigned char proto, const unsigned char __far *a, unsigned sp,
                    unsigned dp, const char __far *prog, int out)
{
    char *p = fw_line;
    unsigned k, v6 = !is_v4(a);
    fw_drop++;
    if (!fw_log)
        return;
    if (secs == fw_lsec) {              /* gedrosselt                      */
        fw_quiet++;
        return;
    }
    fw_lsec = secs;
    p = scat(p, "Firewall: ");
    p = scat(p, proto == FWP_TCP ? "TCP" : proto == FWP_UDP ? "UDP" : "ICMP");
    p = scat(p, out ? " nach " : " von ");
    if (v6) {                           /* [a:b:...]:port, ohne "::"     */
        *p++ = '[';
        for (k = 0; k < 16; k += 2) {
            p = fw_hex(p, (unsigned)a[k] << 8 | a[k + 1]);
            *p++ = k < 14 ? ':' : ']';
        }
        *p++ = ':';
    } else
        for (k = 12; k < 16; k++) {
            p = fw_dec(p, a[k]);
            *p++ = k < 15 ? '.' : ':';
        }
    if (proto == FWP_ICMP || out)
        p--;
    else {
        p = fw_dec(p, sp);
        p = scat(p, " an Port ");
    }
    if (out && proto != FWP_ICMP)
        *p++ = ':';
    if (proto != FWP_ICMP)
        p = fw_dec(p, dp);
    if (prog && prog[0]) {
        p = scat(p, " (");
        for (k = 0; k < 12 && prog[k]; k++)
            *p++ = prog[k];
        *p++ = ')';
    }
    p = scat(p, out ? " gesperrt (ausgehend)" : " abgewiesen");
    if (fw_quiet) {
        p = scat(p, ", ");
        p = fw_dec(p, fw_quiet);
        p = scat(p, " weitere");
        fw_quiet = 0;
    }
    *p++ = '\n';
    devhlp(DH_KLOG, 0, (unsigned)fw_line, p - fw_line);
}

/* erste passende Regel der Richtung dir (0 / FWR_OUT) -> Index, -1 = keine */
static int fw_find(unsigned char dir, const char __far *prog, unsigned char proto,
                   unsigned port, const unsigned char __far *a, int i)
{
    unsigned k;
    struct fapi_fwrule *r;
    for (k = 0; k < fw_n; k++) {
        r = &fwr[k];
        if ((r->flags & FWR_OUT) != dir)
            continue;
        if (r->proto && r->proto != proto)
            continue;
        if (proto != FWP_ICMP && (port < r->lo || port > r->hi))
            continue;
        if (!prog_eq(r->prog, prog) || !net_in(r, a, i))
            continue;
        r->hits++;
        return (int)k;
    }
    return -1;
}

/* Eingehendes ohne Antwortbezug: erlaubt eine Regel es? Zaehlt und meldet,
   wenn nicht. prog = Programm des Sockets ("" ICMP/System), a = Absender
   (16 Byte). */
static int fw_allow(const char __far *prog, unsigned char proto, unsigned dp,
                    const unsigned char __far *a, unsigned sp, int i)
{
    int k;
    if (!fw_on || own16(a))
        return 1;
    k = fw_find(0, prog, proto, dp, a, i);
    if (k >= 0 && !(fwr[k].flags & FWR_DENY)) {
        fw_pass++;
        return 1;
    }
    fw_note(proto, a, sp, dp, prog, 0);
    return 0;
}

/* PING aus dem eigenen Netz: frei, ausser eine DENY-Regel passt */
static int fw_local(const unsigned char __far *a, int i)
{
    int k;
    if (!fw_on || own16(a))
        return 1;
    k = fw_find(0, "", FWP_ICMP, 0, a, i);
    if (k < 0 || !(fwr[k].flags & FWR_DENY))
        return 1;
    fw_note(FWP_ICMP, a, 0, 0, "", 0);
    return 0;
}

/* Ausgehend: darf prog nach a (16 Byte), Port dp? Programme ohne Namen
   (der Stapel selbst) immer. */
static int fw_out(const char __far *prog, unsigned char proto, unsigned dp,
                  const unsigned char __far *a)
{
    int k;
    if (!fw_on || !prog[0] || own16(a))
        return 1;
    k = fw_find(FWR_OUT, prog, proto, dp, a, -1);
    if (k >= 0 ? !(fwr[k].flags & FWR_DENY) : !fw_opol)
        return 1;
    fw_note(proto, a, 0, dp, prog, 1);
    return 0;
}

static void __far *uptr(unsigned sel, unsigned off, unsigned n);

static unsigned fw_ctl(struct net_call __far *c)
{
    struct fapi_fwctl __far *u = uptr(c->usel, c->p, sizeof(struct fapi_fwctl));
    unsigned k;
    if (!u || c->n < sizeof(struct fapi_fwctl))
        return FAPI_ERROR;
    switch (u->op) {
    case FW_SET:
        fw_on = u->on ? 1 : 0;
        break;
    case FW_LOG:
        fw_log = u->on ? 1 : 0;
        break;
    case FW_OPOL:
        fw_opol = u->on ? 1 : 0;
        break;
    case FW_ADD:
        if (fw_n == NFWR)
            return FAPI_ERR_FULL;
        cpy(&fwr[fw_n], &u->r, sizeof(struct fapi_fwrule));
        fwr[fw_n].prog[12] = 0;
        fwr[fw_n].hits = 0;
        return fw_n++;
    case FW_DEL:
        if (u->idx >= fw_n)
            return FAPI_ERROR;
        for (k = u->idx; k + 1 < fw_n; k++)
            cpy(&fwr[k], &fwr[k + 1], sizeof(struct fapi_fwrule));
        fw_n--;
        break;
    case FW_CLEAR:
        fw_n = 0;
        break;
    case FW_GET:
        break;
    default:
        return FAPI_ERROR;
    }
    u->on = fw_on;
    u->log = fw_log;
    u->opol = fw_opol;
    u->drop = fw_drop;
    u->pass = fw_pass;
    u->nrules = fw_n;
    u->maxrules = NFWR;
    if (u->op == FW_GET && u->idx < fw_n)
        cpy(&u->r, &fwr[u->idx], sizeof(struct fapi_fwrule));
    return 0;
}
