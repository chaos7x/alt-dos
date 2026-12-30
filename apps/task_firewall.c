/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FIREWALL.EXE - Firewall von TCPIP.SYS zeigen und einstellen:
 *   FIREWALL                          Zustand, Zaehler, Regeln
 *   FIREWALL ON | OFF                 an/aus (ab Werk an)
 *   FIREWALL LOG ON | OFF             Abgewiesenes ins DMESG
 *   FIREWALL ALLOW|DENY [IN] Programm Protokoll [Port[-Port]]
 *            [FROM Netz[/n] | LOCAL | ANY]
 *                                     eingehend erlauben/sperren (Programm
 *                                     "*" = jedes; TCP, UDP, ICMP, ANY)
 *   FIREWALL ALLOW|DENY OUT Programm Protokoll [Port[-Port]]
 *            [TO Netz[/n] | LOCAL | ANY]
 *                                     ausgehend (Zielport, Ziel)
 *   FIREWALL POLICY OUT ALLOW|DENY    ausgehend ohne Regel (ab Werk ALLOW)
 *   FIREWALL DELETE n | CLEAR         Regel n bzw. alle loeschen
 *   FIREWALL SAVE [Datei]             laufende Einstellung in die Datei
 *                                     (Kommentare der Datei bleiben)
 *   FIREWALL /LOAD [Datei] [/Q]       Regeln neu aus der Datei (Vorgabe
 *                                     X:\DOS\SYSTEM\FIREWALL.INI, X =
 *                                     Startlaufwerk); /Q still, auch ohne Netz
 * Die Datei hat dieselben Befehle je Zeile (ohne FIREWALL), ';' oder REM
 * leitet Kommentare ein. Je Richtung gilt die erste passende Regel wie bei
 * iptables. Ohne Regel ist eingehend alles zu ausser Antworten auf eigene
 * Anfragen; PING aus dem eigenen Netz geht, solange keine DENY-Regel passt.
 *
 * Gruppenrichtlinie (wie Windows, GPUPDATE schreibt sie nach HKLM\Software\
 * Policies\Microsoft\WindowsFirewall): DomainProfile mit EnableFirewall,
 * DefaultOutboundAction, AllowLocalPolicyMerge, Logging\LogDroppedPackets
 * und FirewallRules (Regeln "v2.x|Action=..|Dir=..|..."). /LOAD setzt
 * zuerst die Regeln der Richtlinie (DENY vor ALLOW), dann die der Datei
 * (bei AllowLocalPolicyMerge 0 keine), die Einstellungen der Richtlinie
 * gewinnen. Solche Regeln und Einstellungen lassen sich hier nicht aendern.
 * Die Registrierung wird nur auf Domaenenrechnern (DOMAIN.KEY) gefragt.
 * ERRORLEVEL: 0 ok, 1 Fehler, 2 kein Netz.
 */
#include "fapi.h"
#include "util.h"
#include "net.h"
#include "regcli.h"

static char args[FAPI_ARGLEN], ts[64], file[FAPI_PATHLEN], ev[FAPI_PATHLEN];
static char fbuf[16384];
static struct fapi_fwctl fc;
static int quiet;
static unsigned lineno;
static const char *pname;               /* Regel der Richtlinie (Meldung) */
static unsigned char rflag;             /* FWR_GPO beim Anlegen           */
static int pg_on = -1, pg_opol = -1, pg_log = -1;   /* -1 = frei          */
static int pg_merge = 1, pg_read;
static char ptxt[160], pnm[64], pbuf[600];
static char *dec(char *p, unsigned v);
#define FWPOL "HKLM\\Software\\Policies\\Microsoft\\WindowsFirewall"

static void msg(const char *m)
{
    if (!quiet)
        puts(m);
}

static void err(const char *m)
{
    if (pname && quiet)                 /* /LOAD /Q beim Start, GPUPDATE  */
        return;
    if (pname) {
        puts("Gruppenrichtlinie, Regel ");
        puts(pname);
        puts(": ");
    } else if (lineno) {
        puts("Zeile ");
        put_num(lineno, 0, 0);
        puts(": ");
    }
    puts(m);
    puts("\r\n");
}

static unsigned ctl(unsigned char op)
{
    unsigned r;
    fc.op = op;
    r = DosNet(NET_FWCTL, &fc, sizeof(fc));
    if (r == FAPI_ERR_NONET) {
        if (!quiet)
            puts("Kein Netz: TCPIP.SYS ist nicht geladen.\r\n");
        DosExit(quiet ? 0 : 2);
    }
    return r;
}

static int kw(const char *a, const char *k)     /* Wort a == k?        */
{
    while (*k)
        if (up(*a++) != *k++)
            return 0;
    return *a == 0 || *a == ' ' || *a == '\t';
}

static unsigned pnum(const char **pp, int *ok)
{
    const char *p = *pp;
    unsigned v = 0, d;
    *ok = *p >= '0' && *p <= '9';
    for (; *p >= '0' && *p <= '9'; p++) {
        d = *p - '0';
        if (v > 6553 || (v == 6553 && d > 5))
            *ok = 0;                    /* ueber 65535                     */
        v = v * 10 + d;
    }
    *pp = p;
    return v;
}

static char *wnext(char *a)                     /* naechstes Wort        */
{
    while (*a && *a != ' ' && *a != '\t')
        a++;
    while (*a == ' ' || *a == '\t')
        a++;
    return a;
}

/* ALLOW|DENY [IN|OUT] Programm Protokoll [Ports] [FROM|TO ...] -> 0 ok */
static int rule(char *a, int deny)
{
    struct fapi_fwrule *r = &fc.r;
    const char *q;
    unsigned k, n;
    int ok;
    char nb[48], *s;

    for (k = 0; k < sizeof(*r); k++)
        ((char *)r)[k] = 0;
    r->flags = rflag;
    if (deny)
        r->flags |= FWR_DENY;
    if (kw(a, "OUT") || kw(a, "AUSGEHEND")) {
        r->flags |= FWR_OUT;
        a = wnext(a);
    } else if (kw(a, "IN") || kw(a, "EINGEHEND"))
        a = wnext(a);
    for (k = 0; a[k] && a[k] != ' ' && a[k] != '\t' && k < 12; k++)
        r->prog[k] = up(a[k]);
    if (!k) {
        err("ALLOW|DENY [IN|OUT] Programm Protokoll [Port[-Port]] [FROM|TO Netz/n | LOCAL | ANY]");
        return 1;
    }
    a = wnext(a);
    if (kw(a, "TCP")) r->proto = FWP_TCP;
    else if (kw(a, "UDP")) r->proto = FWP_UDP;
    else if (kw(a, "ICMP")) r->proto = FWP_ICMP;
    else if (kw(a, "ANY")) r->proto = FWP_ANY;
    else {
        err("Protokoll: TCP, UDP, ICMP oder ANY");
        return 1;
    }
    a = wnext(a);
    r->lo = 1;
    r->hi = 65535;
    if (*a >= '0' && *a <= '9') {
        q = a;
        r->lo = r->hi = pnum(&q, &ok);
        if (ok && *q == '-') {
            q++;
            r->hi = pnum(&q, &ok);
        }
        if (!ok || !r->lo || r->hi < r->lo || (*q && *q != ' ' && *q != '\t')) {
            err("Ung\x81ltiger Port (1-65535 oder von-bis)");
            return 1;
        }
        a = wnext(a);
    } else if ((r->proto == FWP_TCP || r->proto == FWP_UDP) && !(r->flags & ~FWR_GPO)) {
        err("Port fehlt (eingehend erlauben nur mit Port, alle: 1-65535)");
        return 1;
    }
    if (kw(a, "FROM") || kw(a, "VON") || kw(a, "TO") || kw(a, "NACH")) {
        a = wnext(a);
        if (kw(a, "LOCAL") || kw(a, "LOKAL"))
            r->flags |= FWR_LOCAL;
        else if (!kw(a, "ANY") && !kw(a, "ALLE")) {
            for (n = 0; a[n] && a[n] != ' ' && a[n] != '/' && n < sizeof(nb) - 1; n++)
                nb[n] = a[n];
            nb[n] = 0;
            if (net_pton(nb, r->net)) {
                err("Ung\x81ltiges Netz (a.b.c.d/n, LOCAL oder ANY)");
                return 1;
            }
            s = a + n;
            k = net_is4(r->net) ? 32 : 128;
            if (*s == '/') {
                q = s + 1;
                k = pnum(&q, &ok);
                if (!ok || k > (net_is4(r->net) ? 32 : 128)) {
                    err("Ung\x81ltige Pr\x84" "fixl\x84nge");
                    return 1;
                }
            }
            r->plen = (unsigned char)(net_is4(r->net) ? 96 + k : k);
        }
        a = wnext(a);
    }
    if (*a) {
        err("Unerwartet am Ende der Regel");
        return 1;
    }
    if (ctl(FW_ADD) >= 0xFFF0) {
        err("Kein Platz f\x81r weitere Regeln");
        return 1;
    }
    return 0;
}

/* ---- Gruppenrichtlinie --------------------------------------------------- */

/* Domaenenrechner (X:\DOS\SYSTEM\DOMAIN.KEY da)? Sonst wird REGSRV fuer
   die Richtlinie nicht eigens gestartet. */
static int member(void)
{
    unsigned h;
    char d = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", ev, sizeof(ev))) && ev[1] == ':')
        d = up(ev[0]);
    ev[0] = d;
    ev[1] = 0;
    scat(ev, ":\\DOS\\SYSTEM\\DOMAIN.KEY", sizeof(ev));
    h = DosOpen(ev);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static int dw(const char *key, const char *name)    /* 0/1, -1 = keiner */
{
    unsigned long v = rc_get_dword(key, name, 0xFFFFFFFFUL);
    return v == 0xFFFFFFFFUL ? -1 : v != 0;
}

static void pol_read(void)
{
    if (pg_read)
        return;
    pg_read = 1;
    if (!member())
        rc_nostart();
    pg_on = dw(FWPOL "\\DomainProfile", "EnableFirewall");
    pg_opol = dw(FWPOL "\\DomainProfile", "DefaultOutboundAction");
    pg_merge = dw(FWPOL "\\DomainProfile", "AllowLocalPolicyMerge") != 0;
    pg_log = dw(FWPOL "\\DomainProfile\\Logging", "LogDroppedPackets");
}

/* Feld k=... aus der Regel s ("v2.10|Action=Allow|...|") -> d, 0 = fehlt */
static int field(const char *s, const char *k, char *d, unsigned max)
{
    unsigned n = slen(k), i;
    for (; *s; s++) {
        if (*s != '|')
            continue;
        for (i = 0; i < n && up(s[1 + i]) == up(k[i]); i++)
            ;
        if (i == n && s[1 + n] == '=') {
            s += n + 2;
            for (i = 0; *s && *s != '|' && i < max - 1; i++)
                d[i] = *s++;
            d[i] = 0;
            return 1;
        }
    }
    return 0;
}

/* Felder, die die Regel nur einschraenken wuerden und hier fehlen */
static int unknown(const char *s)
{
    static const char *const ok[] = { "Action", "Active", "Dir", "Protocol",
        "LPort", "RPort", "App", "RA4", "RA6", "Name", "Desc", "Profile",
        "EmbedCtxt", "Edge", "Defer", "ICMP4", "ICMP6", 0 };
    unsigned i, n;
    for (; *s; s++) {
        if (*s != '|' || !s[1])
            continue;
        for (n = 1; s[n] && s[n] != '=' && s[n] != '|'; n++)
            ;
        if (s[n] != '=')
            continue;
        for (i = 0; ok[i]; i++)
            if (slen(ok[i]) == n - 1) {
                unsigned k;
                for (k = 0; k < n - 1 && up(ok[i][k]) == up(s[1 + k]); k++)
                    ;
                if (k == n - 1)
                    break;
            }
        if (!ok[i])
            return 1;
    }
    return 0;
}

/* Maske a.b.c.d -> Praefixlaenge, 99 = keine Maske */
static unsigned masklen(const char *m)
{
    unsigned n = 0, b, k, oct = 0;
    const char *q = m;
    int ok, end = 0;
    for (;;) {
        b = pnum(&q, &ok);
        if (!ok || b > 255)
            return 99;
        for (k = 0x80; k; k >>= 1)
            if (b & k) {
                if (end)
                    return 99;
                n++;
            } else
                end = 1;
        if (++oct == 4)
            return *q ? 99 : n;
        if (*q++ != '.')
            return 99;
    }
}

/* Regel s der Richtlinie -> Befehl in ptxt, anlegen; want: 1 DENY, 0 ALLOW */
static void pol_rule(const char *s, int want)
{
    char act[8], dir[8], pr[8], app[80], port[40], ra[64], *p, *e;
    unsigned n;
    int deny, out;
    if (!field(s, "Action", act, sizeof(act)))
        return;
    deny = up(act[0]) == 'B';
    if (deny != want || (field(s, "Active", act, sizeof(act)) && up(act[0]) == 'F'))
        return;
    if (field(s, "Profile", app, sizeof(app))) {
        for (p = app; *p && !(up(p[0]) == 'D' && up(p[1]) == 'O' && up(p[2]) == 'M'); p++)
            ;
        if (!*p)
            return;                     /* nicht fuers Domaenenprofil      */
    }
    if (unknown(s)) {
        err("Feld nicht unterst\x81tzt - \x81" "bersprungen");
        return;
    }
    out = field(s, "Dir", dir, sizeof(dir)) && up(dir[0]) == 'O';
    scopy(ptxt, out ? "OUT " : "IN ", sizeof(ptxt));
    if (field(s, "App", app, sizeof(app))) {
        for (p = e = app; *p; p++)
            if (*p == '\\' || *p == ':')
                e = p + 1;
        if (slen(e) > 12 || !*e) {
            err("Programmname l\x84nger als 8.3 - \x81" "bersprungen");
            return;
        }
        scat(ptxt, e, sizeof(ptxt));
    } else
        scat(ptxt, "*", sizeof(ptxt));
    if (!field(s, "Protocol", pr, sizeof(pr)))
        scopy(pr, "ANY", sizeof(pr));
    scat(ptxt, same(pr, "6") ? " TCP" : same(pr, "17") ? " UDP" :
               same(pr, "1") || same(pr, "58") ? " ICMP" : same(pr, "ANY") ? " ANY" : " ?", sizeof(ptxt));
    port[0] = 0;
    if (field(s, out ? "LPort" : "RPort", port, sizeof(port))) {
        err("Port der Gegenseite bzw. eigener Port nicht unterst\x81tzt - \x81" "bersprungen");
        return;
    }
    if (!field(s, out ? "RPort" : "LPort", port, sizeof(port)) &&
        (same(pr, "6") || same(pr, "17")))
        scopy(port, "1-65535", sizeof(port));
    ra[0] = 0;
    if (field(s, "RA4", ra, sizeof(ra)) || field(s, "RA6", ra, sizeof(ra))) {
        if (same(ra, "LocalSubnet"))
            scopy(ra, "LOCAL", sizeof(ra));
        else if (same(ra, "*") || same(ra, "Any"))
            scopy(ra, "ANY", sizeof(ra));
        else {
            for (p = ra; *p && *p != '/'; p++)
                if (*p == '-' || *p == ',') {
                    err("Adressbereiche und -listen nicht unterst\x81tzt - \x81" "bersprungen");
                    return;
                }
            if (*p == '/' && p[1] && slen(p + 1) > 3) {     /* /m.m.m.m   */
                n = masklen(p + 1);
                if (n == 99) {
                    err("Ung\x81ltige Netzmaske - \x81" "bersprungen");
                    return;
                }
                dec(p + 1, n);
            }
        }
    }
    /* Portliste "80,443": je Port eine Regel */
    n = slen(ptxt);
    p = port;
    do {
        ptxt[n] = 0;
        for (e = p; *e && *e != ','; e++)
            ;
        if (*p) {
            scat(ptxt, " ", sizeof(ptxt));
            act[0] = *e;
            *e = 0;
            scat(ptxt, p, sizeof(ptxt));
            *e = act[0];
        }
        if (ra[0]) {
            scat(ptxt, out ? " TO " : " FROM ", sizeof(ptxt));
            scat(ptxt, ra, sizeof(ptxt));
        }
        rflag = FWR_GPO;
        rule(ptxt, deny);
        rflag = 0;
        p = *e ? e + 1 : e;
    } while (*p);
}

/* alle Regeln der Richtlinie anlegen: DENY zuerst (wie Windows: Sperren
   gewinnt), dann ALLOW */
static void pol_rules(void)
{
    HKEY_T root, h;
    const char RC_FAR *rest;
    unsigned long nl, l;
    unsigned i, pass;
    pol_read();
    if (rc_root(FWPOL "\\FirewallRules", &root, &rest) ||
        rc_open(root, rest, 0, &h))
        return;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; ; i++) {
            nl = sizeof(pnm);
            if (rc_enumval(h, i, pnm, &nl, 0, 0, 0))
                break;
            l = sizeof(pbuf);
            if (rc_get_sz(h, pnm, pbuf, &l))
                continue;
            pname = pnm;
            field(pbuf, "Name", pnm, sizeof(pnm));
            pol_rule(pbuf, pass == 0);
            pname = 0;
        }
    rc_close(h);
}

/* Einstellungen der Richtlinie (gewinnen ueber die Datei) */
static void pol_set(void)
{
    if (pg_on >= 0) {
        fc.on = (unsigned char)pg_on;
        ctl(FW_SET);
    }
    if (pg_log >= 0) {
        fc.on = (unsigned char)pg_log;
        ctl(FW_LOG);
    }
    if (pg_opol >= 0) {
        fc.on = (unsigned char)pg_opol;
        ctl(FW_OPOL);
    }
}

static int pol_fixed(int v)
{
    if (v < 0)
        return 0;
    err("Von der Gruppenrichtlinie festgelegt");
    return 1;
}

/* ein Befehl (Befehlszeile oder Zeile der Datei) -> 0 ok */
static int command(char *a)
{
    a = skip(a);
    if (!lineno)                        /* Befehlszeile: Richtlinie da?    */
        pol_read();
    if (kw(a, "ON") || kw(a, "OFF")) {
        if (!lineno && pol_fixed(pg_on))
            return 1;
        fc.on = kw(a, "ON");
        ctl(FW_SET);
        return 0;
    }
    if (kw(a, "LOG")) {
        a = wnext(a);
        if (!kw(a, "ON") && !kw(a, "OFF")) {
            err("LOG ON oder LOG OFF");
            return 1;
        }
        if (!lineno && pol_fixed(pg_log))
            return 1;
        fc.on = kw(a, "ON");
        ctl(FW_LOG);
        return 0;
    }
    if (!lineno && !pg_merge && (kw(a, "ALLOW") || kw(a, "ERLAUBE") ||
                                 kw(a, "DENY") || kw(a, "SPERRE")))
        return pol_fixed(1);            /* AllowLocalPolicyMerge 0         */
    if (kw(a, "ALLOW") || kw(a, "ERLAUBE"))
        return rule(wnext(a), 0);
    if (kw(a, "DENY") || kw(a, "SPERRE"))
        return rule(wnext(a), 1);
    if (kw(a, "POLICY") || kw(a, "VORGABE")) {
        a = wnext(a);
        if (kw(a, "OUT") || kw(a, "AUSGEHEND")) {
            a = wnext(a);
            if (kw(a, "ALLOW") || kw(a, "DENY")) {
                if (!lineno && pol_fixed(pg_opol))
                    return 1;
                fc.on = kw(a, "DENY");
                if (ctl(FW_OPOL)) {
                    err("TCPIP.SYS kennt keine Regeln f\x81r ausgehend (zu alt)");
                    return 1;
                }
                return 0;
            }
        }
        err("POLICY OUT ALLOW oder POLICY OUT DENY");
        return 1;
    }
    if (kw(a, "CLEAR")) {               /* Regeln der Richtlinie bleiben   */
        ctl(FW_CLEAR);
        pol_rules();
        return 0;
    }
    if (kw(a, "DELETE") || kw(a, "DEL")) {
        const char *q = wnext(a);
        int ok;
        unsigned n = pnum(&q, &ok);
        fc.idx = n - 1;
        if (ok && n && !ctl(FW_GET) && n <= fc.nrules && (fc.r.flags & FWR_GPO)) {
            err("Regel aus der Gruppenrichtlinie");
            return 1;
        }
        fc.idx = n - 1;
        if (!ok || !n || ctl(FW_DEL)) {
            err("Keine solche Regel");
            return 1;
        }
        return 0;
    }
    err("Unbekannter Befehl (ON, OFF, LOG, ALLOW, DENY, POLICY, DELETE, CLEAR, SAVE, /LOAD)");
    return 1;
}

/* Dateiname aus a oder Vorgabe X:\DOS\SYSTEM\FIREWALL.INI -> file */
static void fname(char *a)
{
    a = skip(a);
    if (*a && *a != '/') {
        word(a, file, sizeof(file));
    } else {
        char d = 'C';
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", ev, sizeof(ev))) && ev[1] == ':')
            d = up(ev[0]);
        file[0] = d;
        file[1] = 0;
        scat(file, ":\\DOS\\SYSTEM\\FIREWALL.INI", sizeof(file));
    }
}

/* Kommentar- oder Leerzeile (beim Laden ueberspringen, beim Sichern
   behalten)? */
static int remline(char *a)
{
    a = skip(a);
    return !*a || *a == ';' || *a == '#' || kw(a, "REM");
}

static int load(char *a)
{
    unsigned h, n, i, k, bad = 0;
    char line[128];

    fname(a);
    ctl(FW_GET);                        /* Netz da? (sonst Ende mit /Q)  */
    pol_read();
    n = 0;
    h = DosOpen(file);
    if (FAPI_FAILED(h)) {
        if (pg_on < 0 && pg_opol < 0 && pg_merge) {     /* keine Richtlinie */
            if (!quiet) {
                puts(file);
                puts(" nicht gefunden.\r\n");
            }
            return quiet ? 0 : 1;
        }
    } else {
        n = DosRead(h, fbuf, sizeof(fbuf) - 1);
        DosClose(h);
        if (FAPI_FAILED(n))
            n = 0;
    }
    fbuf[n] = 0;
    ctl(FW_CLEAR);                      /* Ausgangszustand wie ab Werk,    */
    fc.on = 1;                          /* die Datei setzt den Rest        */
    ctl(FW_SET);
    ctl(FW_LOG);
    fc.on = 0;
    ctl(FW_OPOL);
    pol_rules();                        /* Richtlinie vor der Datei        */
    for (i = 0; fbuf[i];) {
        lineno++;
        for (k = 0; fbuf[i] && fbuf[i] != '\r' && fbuf[i] != '\n'; i++)
            if (k < sizeof(line) - 1)
                line[k++] = fbuf[i] == '\t' ? ' ' : fbuf[i];
        line[k] = 0;
        while (fbuf[i] == '\r' || fbuf[i] == '\n')
            i++;
        a = skip(line);
        if (remline(a))
            continue;
        if (kw(a, "FIREWALL"))
            a = wnext(a);
        if (!pg_merge && (kw(a, "ALLOW") || kw(a, "ERLAUBE") || kw(a, "DENY") || kw(a, "SPERRE")))
            continue;                   /* Richtlinie: keine eigenen Regeln */
        bad |= command(a);
    }
    lineno = 0;
    pol_set();
    return bad;
}

static char *dec(char *p, unsigned v)    /* Zahl anhaengen, -> Ende       */
{
    char t[6];
    int m = 0;
    do {
        t[m++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (m)
        *p++ = t[--m];
    *p = 0;
    return p;
}

/* Netz der Regel r als Text -> ts */
static void nettext(struct fapi_fwrule *r)
{
    if (r->flags & FWR_LOCAL)
        scopy(ts, "LOCAL", sizeof(ts));
    else if (!r->plen || (r->plen == 96 && net_is4(r->net)))
        scopy(ts, "ANY", sizeof(ts));
    else {
        net_ntop(r->net, ts);
        scat(ts, "/", sizeof(ts));
        dec(ts + slen(ts), net_is4(r->net) ? r->plen - 96 : r->plen);
    }
}

/* Ports der Regel r -> p (leer bei ICMP und ANY ohne Einschraenkung) */
static void porttext(struct fapi_fwrule *r, char *p)
{
    *p = 0;
    if (r->proto == FWP_ICMP || (r->proto == FWP_ANY && r->lo == 1 && r->hi == 65535))
        return;
    p = dec(p, r->lo);
    if (r->hi != r->lo) {
        *p++ = '-';
        dec(p, r->hi);
    }
}

static unsigned wh, wbad;

static void wr(const char *t)
{
    if (slen(t) && DosWrite(wh, t, slen(t)) != slen(t))
        wbad = 1;
}

/* SAVE [Datei]: Kommentare der alten Datei, dann Zustand und Regeln */
static int save(char *a)
{
    unsigned i, k, n, h;
    static char line[256];
    char pt[12];
    struct fapi_fwrule *r = &fc.r;

    fname(a);
    fc.idx = 0xFFFF;
    ctl(FW_GET);
    n = 0;
    h = DosOpen(file);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, fbuf, sizeof(fbuf) - 1);
        DosClose(h);
        if (FAPI_FAILED(n) || n == sizeof(fbuf) - 1) {
            puts(file);                 /* nicht kuerzen, was da steht     */
            puts(FAPI_FAILED(n) ? " ist nicht lesbar.\r\n" : " ist zu gro\xE1 (h\x94" "chstens 16 KB).\r\n");
            return 1;
        }
    }
    fbuf[n] = 0;
    wh = DosCreate(file);
    if (FAPI_FAILED(wh)) {
        puts(file);
        puts(" l\x84sst sich nicht schreiben.\r\n");
        return 1;
    }
    for (i = 0; fbuf[i];) {             /* Kommentare behalten             */
        for (k = 0; fbuf[i] && fbuf[i] != '\r' && fbuf[i] != '\n'; i++)
            if (k < sizeof(line) - 1)
                line[k++] = fbuf[i];
        line[k] = 0;
        if (fbuf[i] == '\r')
            i++;
        if (fbuf[i] == '\n')
            i++;
        if (remline(line)) {
            wr(line);
            wr("\r\n");
        }
    }
    pol_read();                         /* Festgelegtes nicht in die Datei */
    if (!fc.on && pg_on < 0)
        wr("OFF\r\n");
    if (!fc.log && pg_log < 0)
        wr("LOG OFF\r\n");
    if (fc.opol && pg_opol < 0)
        wr("POLICY OUT DENY\r\n");
    n = fc.nrules;
    for (i = 0; i < n; i++) {
        fc.idx = i;
        if (ctl(FW_GET))
            break;
        if (r->flags & FWR_GPO)
            continue;
        wr(r->flags & FWR_DENY ? "DENY " : "ALLOW ");
        if (r->flags & FWR_OUT)
            wr("OUT ");
        wr(r->prog);
        wr(r->proto == FWP_TCP ? " TCP" : r->proto == FWP_UDP ? " UDP" :
           r->proto == FWP_ICMP ? " ICMP" : " ANY");
        porttext(r, pt);
        if (pt[0]) {
            wr(" ");
            wr(pt);
        }
        nettext(r);
        if (ts[0] != 'A') {             /* ANY ist die Vorgabe             */
            wr(r->flags & FWR_OUT ? " TO " : " FROM ");
            wr(ts);
        }
        wr("\r\n");
    }
    if (FAPI_FAILED(DosClose(wh)) || wbad) {
        puts("Schreiben fehlgeschlagen (Datentr\x84ger voll?).\r\n");
        return 1;
    }
    msg("Firewall-Einstellung gesichert in ");
    msg(file);
    msg(".\r\n");
    return 0;
}

static void show(void)
{
    unsigned i;
    struct fapi_fwrule *r = &fc.r;
    fc.idx = 0xFFFF;
    ctl(FW_GET);
    puts("Firewall: ");
    puts(fc.on ? "an" : "AUS");
    puts(fc.log ? " (Abgewiesenes ins DMESG)\r\n" : "\r\n");
    puts("Abgewiesen: ");
    put_num(fc.drop, 0, 1);
    puts(", per Regel erlaubt: ");
    put_num(fc.pass, 0, 1);
    if (!fc.on) {
        puts("\r\n\r\nEingehend ist alles offen (FIREWALL ON schaltet sie wieder ein).\r\n");
        return;
    }
    puts("\r\n\r\nEingehend ohne Regel: nur Antworten auf eigene Anfragen und PING aus\r\n"
         "dem eigenen Netz. Ausgehend ohne Regel: ");
    puts(fc.opol ? "GESPERRT (POLICY OUT DENY)\r\n" : "frei\r\n");
    pol_read();
    if (pg_on >= 0 || pg_opol >= 0 || pg_log >= 0 || !pg_merge)
        puts(pg_merge ? "Einstellungen teils aus der Gruppenrichtlinie.\r\n"
                      : "Gruppenrichtlinie: nur ihre Regeln (keine eigenen).\r\n");
    if (!fc.nrules) {
        puts("Keine Regeln (FIREWALL ALLOW|DENY ...).\r\n");
        return;
    }
    puts("Regeln (je Richtung gilt die erste passende):\r\n\r\n"
         "  Nr  Akt.  Ri   Programm      Proto  Ports        Netz                 Treffer\r\n");
    for (i = 0; i < fc.nrules; i++) {
        fc.idx = i;
        if (ctl(FW_GET))
            break;
        puts(r->flags & FWR_GPO ? " G" : "  ");
        put_num(i + 1, 2, 0);
        puts(r->flags & FWR_DENY ? "  DENY  " : "  ALLOW ");
        puts(r->flags & FWR_OUT ? "aus  " : "ein  ");
        puts(r->prog);
        for (fc.op = (unsigned char)slen(r->prog); fc.op < 14; fc.op++)
            putc(' ');
        puts(r->proto == FWP_TCP ? "TCP    " : r->proto == FWP_UDP ? "UDP    " :
             r->proto == FWP_ICMP ? "ICMP   " : "ANY    ");
        if (r->proto != FWP_ICMP && r->lo == 1 && r->hi == 65535)
            scopy(ts, "alle", sizeof(ts));
        else
            porttext(r, ts);
        puts(ts);
        for (fc.op = (unsigned char)slen(ts); fc.op < 13; fc.op++)
            putc(' ');
        nettext(r);
        if (r->flags & FWR_LOCAL)
            scopy(ts, "eigenes Netz", sizeof(ts));
        else if (ts[0] == 'A')
            scopy(ts, "alle", sizeof(ts));
        puts(ts);
        for (fc.op = (unsigned char)slen(ts); fc.op < 21; fc.op++)
            putc(' ');
        put_num(r->hits, 0, 1);
        puts("\r\n");
    }
    for (i = 0; i < fc.nrules; i++) {
        fc.idx = i;
        if (!ctl(FW_GET) && (r->flags & FWR_GPO)) {
            puts("\r\nG = aus der Gruppenrichtlinie (GPUPDATE, nicht \x84nderbar).\r\n");
            break;
        }
    }
}

void main(void)
{
    char *a;
    DosGetArgs(args);
    a = skip(args);
    if (*a == '/' && a[1] == '?') {
        puts("Zeigt und stellt die Firewall von TCPIP.SYS ein.\r\n\r\n"
             "FIREWALL [ON | OFF | LOG ON|OFF | CLEAR | DELETE n]\r\n"
             "FIREWALL ALLOW|DENY [IN] Programm Protokoll [Port[-Port]] [FROM Netz/n|LOCAL|ANY]\r\n"
             "FIREWALL ALLOW|DENY OUT Programm Protokoll [Port[-Port]] [TO Netz/n|LOCAL|ANY]\r\n"
             "FIREWALL POLICY OUT ALLOW|DENY\r\n"
             "FIREWALL SAVE [Datei]\r\n"
             "FIREWALL /LOAD [Datei] [/Q]\r\n\r\n"
             "  Programm  z. B. FTPD.EXE, * = jedes\r\n"
             "  Protokoll TCP, UDP, ICMP oder ANY\r\n"
             "  OUT       ausgehend: Zielport und Ziel (TO)\r\n"
             "  POLICY    ausgehend ohne passende Regel (ab Werk ALLOW)\r\n"
             "  SAVE      laufende Regeln in die Datei, Kommentare bleiben\r\n"
             "  /LOAD     Regeln neu aus der Datei (Vorgabe \\DOS\\SYSTEM\\FIREWALL.INI)\r\n"
             "  /Q        still, auch ohne Netz\r\n\r\n"
             "Je Richtung gilt die erste passende Regel. Ohne Regel ist eingehend\r\n"
             "alles zu ausser Antworten auf eigene Anfragen.\r\n");
        return;
    }
    if (*a == '/' && up(a[1]) == 'L') {
        char *q;
        for (q = a; *q; q = next_word(q))
            if (*q == '/' && up(q[1]) == 'Q')
                quiet = 1;
        if (load(wnext(a)))
            DosExit(1);
        msg("Firewall-Regeln geladen.\r\n");
        return;
    }
    if (!*a) {
        show();
        return;
    }
    if (kw(a, "SAVE") || kw(a, "SICHERN")) {
        ctl(FW_GET);                    /* Netz da?                        */
        DosExit(save(wnext(a)));
    }
    if (command(a))
        DosExit(1);
    show();
}
