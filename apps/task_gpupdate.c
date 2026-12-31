/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GPUPDATE.EXE - Gruppenrichtlinien der Domaene anwenden (AT-DOS 6.6)
 *
 *   GPUPDATE [/TARGET:COMPUTER|USER] [/R] [/V] [/Q]
 *
 * Wie gpupdate/gpresult unter Windows fuer zwei Teile: die
 * Registrierungsrichtlinien (Registry.pol, administrative Vorlagen) beider
 * Seiten und die Laufwerkszuordnungen der Gruppenrichtlinien-
 * Einstellungen (Group Policy Preferences, Drives.xml) und die
 * Druckerverbindungen (Printers.xml). Eigener Code nach [MS-GPOL]
 * (GPO-Suche), [MS-GPREG] (Registry.pol) und [MS-GPPREF] (Drives.xml,
 * Printers.xml), nur gelesen.
 *
 *   0. Rechnerseite (nach DOMJOIN, DN aus DOMAIN.KEY): Schritte 1-3 fuer
 *      das Rechnerkonto (objectSid, tokenGroups), GPO-Flag 2 schaltet den
 *      Computerteil ab. Abgefragt wie bei Windows mit dem Ticket des
 *      Rechners (NAME$, Kennwort aus DOMAIN.KEY, Ablage %TEMP%\
 *      KRB5MACH.DAT) - geht also auch ohne Anmeldung (beim Start); ohne
 *      Rechnerticket mit dem des Benutzers.
 *
 *   1. LDAP (ldapc.c, SASL GSSAPI, Ticket aus der Ablage von LOGON oder
 *      KINIT): Konto (sAMAccountName) -> DN, tokenGroups (alle Gruppen,
 *      auch geschachtelte, als SID).
 *   2. GPO-Suche: gPLink/gPOptions der Domaene und jeder OU ueber dem
 *      Konto, von oben nach unten. Abgeschaltete Verknuepfungen fallen
 *      weg, "Vererbung deaktivieren" (gPOptions 1) laesst von weiter oben
 *      nur erzwungene; erzwungene kommen zuletzt (weiter oben gewinnt).
 *      Je GPO: flags (Benutzerteil aus?), gPCFileSysPath und die DACL
 *      (Steuerung SD_FLAGS): das Recht "Gruppenrichtlinie uebernehmen"
 *      muss fuer eine SID des Kontos gelten (Sicherheitsfilterung).
 *   3. SYSVOL: SMBCLI -k holt je GPO User\Preferences\Drives\Drives.xml
 *      und User\Registry.pol (Rechner: Machine\Registry.pol) nach %TEMP%
 *      - vom DC, mit dem LDAP sprach (ohne DFS: \\Domaene\SysVol liegt
 *      auf jedem DC).
 *   3a. Registry.pol: Software\Policies unter HKLM bzw. HKCU wird geleert
 *      und aus den Dateien der GPOs in ihrer Reihenfolge neu geschrieben
 *      (wie Windows; die spaeteren gewinnen), samt **del., **delvals.,
 *      **DeleteValues, **DeleteKeys, **soft.. Danach FIREWALL /LOAD /Q
 *      (Richtlinie der Firewall, HKLM\...\WindowsFirewall).
 *   4. Drives.xml: je <Drive> Aktion C/R/U/D, Buchstabe, Pfad,
 *      Zielgruppenadressierung (FilterGroup, FilterUser,
 *      FilterCollection mit UND/ODER/NICHT) -> NET USE ... /NOSAVE bzw.
 *      NET USE X: /DELETE. Variablen %LogonUser%, %LogonDomain%, ... und
 *      Umgebungsvariablen im Pfad. Wie beim Heimlaufwerk wird nur die
 *      Freigabe verbunden, ein tieferer Pfad nicht.
 *   5. Printers.xml: je <SharedPrinter> Aktion C/R/U/D, Pfad, Anschluss
 *      (port="LPT2:"; fehlt er: LPT, die schon mit dem Pfad verbunden
 *      ist, sonst die erste freie), "Als Standard" und "alle loeschen"
 *      -> NET USE LPTn ... /NOSAVE; Standard: HKCU\Software\Microsoft\
 *      Windows NT\CurrentVersion\Windows Device bekommt den Anschluss
 *      (Druckertyp bleibt). TCP/IP- und lokale Drucker werden uebergangen.
 *
 * /R zeigt nur, was gelten wuerde (wie GPRESULT /R), /V zeigt jeden
 * Schritt, /Q schweigt (LOGON).
 * ERRORLEVEL: 0 ok, 1 Fehler (Netz, LDAP, SYSVOL), 2 Aufruf, 3 ein
 * Laufwerk oder Drucker liess sich nicht verbinden.
 */
#include "fapi.h"
#include "util.h"
#include "krb5.h"
#include "ldapc.h"
#include "regcli.h"
#include "utf.h"

#define NGPO    16                      /* GPOs je Lauf                   */
#define NSID    64                      /* SIDs des Kontos                */
#define NCONT   12                      /* Ebenen (Domaene + OUs)         */

static char args[FAPI_ARGLEN], w[300], user[64], udn[256], tmp[FAPI_PATHLEN];
static char cl[FAPI_ARGLEN], share[80], ev[160];
static unsigned report, verbose, quiet, nfail;
static unsigned npol;                   /* geschriebene Registry-Werte    */
static unsigned have_user;              /* Ticket des Benutzers da        */
static char occ[80];                    /* KRB5CCNAME beim Aufruf         */
static unsigned target = 3;             /* 1 Rechner, 2 Benutzer          */
static unsigned mach, g0, mdone;        /* Durchgang Rechner; erster GPO
                                           des Durchgangs; Rechnerseite
                                           gelesen                       */

/* SIDs des Kontos (binaer, je bis 28 Byte; [0] = Laenge) */
static u8 sids[NSID][29];
static unsigned nsid;
static unsigned cutl;                   /* Grenze erreicht: melden        */

/* GPOs */
struct gpo {
    char dn[120];                       /* CN={GUID},CN=Policies,...      */
    char name[48];                      /* displayName                    */
    char path[128];                     /* gPCFileSysPath                 */
    u8   enforced, cont, state;         /* state: GS_*                    */
    u8   mach;                          /* Computerkonfiguration          */
};
#define GS_NEW      0
#define GS_APPLY    1                   /* gilt                           */
#define GS_OFF      2                   /* Benutzer-/Computerteil aus     */
#define GS_DENIED   3                   /* Sicherheitsfilter              */
#define GS_GONE     4                   /* GPO nicht lesbar/weg           */
#define GS_SHARE    5                   /* anderer Server/Freigabe        */
#define GS_FETCH    6                   /* Dateien nicht zu holen         */
static struct gpo gp[NGPO];
static unsigned ngp;

/* Ebenen: Anfang des Container-DN in udn */
static unsigned cont[NCONT], ncont;

static void out(const char *s) { DosWrite(STDOUT, s, slen(s)); }
static void say(const char *s) { if (!quiet) out(s); }
static void vsay(const char *s) { if (verbose) out(s); }

void fail(const char *m, unsigned rc)
{
    out("GPUPDATE: ");
    out(m);
    out("\r\n");
    if (sh)
        DosClose(sh);
    DosExit(rc);
}

/* ---- Hilfen ----------------------------------------------------------- */

static void vcopy(char *d, unsigned max, const u8 *v, unsigned n)
{
    if (n > max - 1)
        n = max - 1;
    cr_cpy(d, v, n);
    d[n] = 0;
}

static int is(const u8 *a, unsigned an, const char *s)
{
    unsigned n = slen(s), i;
    if (an != n)
        return 0;
    for (i = 0; i < n; i++)
        if (up((char)a[i]) != up(s[i]))
            return 0;
    return 1;
}

/* Gross/klein egal, n Zeichen */
static int ncase(const char *a, const char *b, unsigned n)
{
    while (n--) {
        if (up(*a) != up(*b))
            return 0;
        if (!*a)
            return 1;
        a++, b++;
    }
    return 1;
}

static unsigned long dnum(const char *s, const char **end)
{
    unsigned long v = 0;
    for (; *s >= '0' && *s <= '9'; s++)
        v = (v << 3) + (v << 1) + (unsigned)(*s - '0');
    if (end)
        *end = s;
    return v;
}

/* "S-1-5-21-a-b-c-r" -> binaer (b[0] = Laenge) -> 0 = ok */
static int sid_parse(const char *s, u8 *b)
{
    unsigned long v;
    unsigned n = 0;
    if (up(s[0]) != 'S' || s[1] != '-')
        return 1;
    v = dnum(s + 2, &s);                /* Revision                       */
    if (*s != '-')
        return 1;
    b[1] = (u8)v;
    v = dnum(s + 1, &s);                /* Autoritaet (48 Bit, gross)     */
    b[3] = b[4] = 0;
    b[5] = (u8)(v >> 24); b[6] = (u8)(v >> 16); b[7] = (u8)(v >> 8); b[8] = (u8)v;
    while (*s == '-' && n < 5) {
        v = dnum(s + 1, &s);
        b[9 + 4 * n] = (u8)v;
        b[10 + 4 * n] = (u8)(v >> 8);
        b[11 + 4 * n] = (u8)(v >> 16);
        b[12 + 4 * n] = (u8)(v >> 24);
        n++;
    }
    if (*s)
        return 1;
    b[2] = (u8)n;
    b[0] = (u8)(8 + 4 * n);
    return 0;
}

static void sid_add(const u8 *v, unsigned n)
{
    if (n < 8 || n > 28 || 8 + 4u * v[1] != n)
        return;
    if (nsid >= NSID) {
        cutl = 1;
        return;
    }
    sids[nsid][0] = (u8)n;
    cr_cpy(sids[nsid] + 1, v, n);
    nsid++;
}

/* SID v (n Byte) im Konto? */
static int sid_have(const u8 *v, unsigned n)
{
    unsigned i;
    for (i = 0; i < nsid; i++)
        if (sids[i][0] == n && cr_eq(sids[i] + 1, v, n))
            return 1;
    return 0;
}

/* ---- LDAP-Suche --------------------------------------------------------- */

#define AT_SID      1                   /* objectSid, tokenGroups         */
static unsigned want;                   /* W_*: was die Antworten fuellen */
#define W_USER  1
#define W_TOKEN 2
#define W_LINK  3
#define W_GPO   4
#define W_MACH  5
static char lk[1600];                   /* gPLink                         */
static unsigned gpopt, gflags, sdn;
#define sd tb                           /* nTSecurityDescriptor (DACL):
                                           tb ist frei, solange keine
                                           Anfrage gesendet wird        */
static struct gpo *cg;

static void take(const u8 *a, unsigned an, const u8 *v, unsigned vn)
{
    switch (want) {
    case W_USER:
        if (is(a, an, "objectSid"))
            sid_add(v, vn);
        break;
    case W_TOKEN:
        if (is(a, an, "tokenGroups"))
            sid_add(v, vn);
        break;
    case W_MACH:                        /* Rechnerkonto                   */
        if (is(a, an, "objectSid") || is(a, an, "tokenGroups"))
            sid_add(v, vn);
        break;
    case W_LINK:
        if (is(a, an, "gPLink")) {
            vcopy(lk, sizeof(lk), v, vn);
            if (vn >= sizeof(lk))
                cutl = 1;
        }
        else if (is(a, an, "gPOptions")) {
            vcopy(ev, sizeof(ev), v, vn);
            gpopt = (unsigned)dnum(ev, 0);
        }
        break;
    case W_GPO:
        if (is(a, an, "displayName"))
            utf_437(cg->name, sizeof(cg->name), v, vn);
        else if (is(a, an, "gPCFileSysPath"))
            vcopy(cg->path, sizeof(cg->path), v, vn);
        else if (is(a, an, "flags")) {
            vcopy(ev, sizeof(ev), v, vn);
            gflags = (unsigned)dnum(ev, 0);
        } else if (is(a, an, "nTSecurityDescriptor") && vn <= LBUF) {
            cr_cpy(sd, v, vn);
            sdn = vn;
        }
        break;
    }
}

/* Suche: scope 0 = Objekt dn, 2 = Baum unter dn mit (sAMAccountName=user);
   sdflags: Steuerung SD_FLAGS (DACL) mitschicken -> Zahl der Treffer */
static unsigned search(const char *dn, unsigned scope, int sdflags,
                       const char *const *attrs)
{
    struct tlv m, e, t, a, v, s, x;
    const u8 *p, *q, *r, *z;
    unsigned n = 0;
    msg_beg();
    der_open(0x63);
    oct(dn);
    der_num(0x0A, scope);
    der_num(0x0A, 0);                   /* derefAliases: nie              */
    der_num(0x02, scope ? 2 : 1);
    der_num(0x02, 30);
    der_prim(0x01, "\0", 1);
    if (scope) {
        der_open(0xA3);                 /* (sAMAccountName=user)          */
        oct("sAMAccountName");
        utf_from(user, ev, sizeof(ev));
        oct(ev);
        der_close();
    } else
        der_prim(0x87, "objectClass", 11);
    der_open(0x30);
    for (; *attrs; attrs++)
        oct(*attrs);
    der_close();
    der_close();
    if (sdflags) {                      /* Controls [0]                   */
        der_open(0xA0);
        der_open(0x30);
        oct("1.2.840.113556.1.4.801");  /* LDAP_SERVER_SD_FLAGS_OID       */
        der_prim(0x04, "\x30\x03\x02\x01\x04", 5);  /* DACL_SECURITY_INFO */
        der_close();
        der_close();
    }
    lsend(msg_end());
    for (;;) {
        lrecv(&m);
        p = m.p;
        if (der_get(&p, m.p + m.n, &t) || der_get(&p, m.p + m.n, &e))
            fail("Antwort des DC ung\x81ltig.", 1);
        if (e.tag == 0x65)              /* searchResDone (Fehler: 0 Treffer) */
            return n;
        if (e.tag != 0x64)
            continue;
        n++;
        q = e.p;
        if (der_get(&q, e.p + e.n, &t) || der_get(&q, e.p + e.n, &a))
            continue;
        if (want == W_USER)             /* objectName = DN des Kontos     */
            vcopy(udn, sizeof(udn), t.p, t.n);
        for (q = a.p; !der_get(&q, a.p + a.n, &s);) {
            r = s.p;
            if (der_get(&r, s.p + s.n, &t) || der_get(&r, s.p + s.n, &v))
                continue;
            for (z = v.p; !der_get(&z, v.p + v.n, &x);)
                if (x.tag == 0x04)
                    take(t.p, t.n, x.p, x.n);
        }
    }
}

static const char *const at_user[] = { "objectSid", 0 };
static const char *const at_tok[] = { "tokenGroups", 0 };
static const char *const at_mach[] = { "objectSid", "tokenGroups", 0 };
static const char *const at_link[] = { "gPLink", "gPOptions", 0 };
static const char *const at_gpo[] = { "displayName", "gPCFileSysPath", "flags",
                                      "nTSecurityDescriptor", 0 };

/* ---- Sicherheitsfilter ---------------------------------------------------- */

/* "Gruppenrichtlinie uebernehmen" edacfd8f-ffb3-11d1-b41d-00a0c968f939 */
static const u8 apply_gp[16] = { 0x8F, 0xFD, 0xAC, 0xED, 0xB3, 0xFF, 0xD1, 0x11,
                                 0xB4, 0x1D, 0x00, 0xA0, 0xC9, 0x68, 0xF9, 0x39 };

static u32 get32(const u8 *p)
{
    return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

/* DACL in sd[0..sdn) -> 1 = Konto darf die GPO uebernehmen. Die erste
   passende ACE entscheidet (DACL in kanonischer Reihenfolge). Ohne
   lesbare Beschreibung: uebernehmen (Windows braucht dann ohnehin Lesen). */
static int may_apply(void)
{
    u32 off;
    unsigned n, cnt, sz, i, flags, hd;
    const u8 *a, *s;
    if (sdn < 20)
        return 1;
    off = get32(sd + 16);
    if (!off || off + 8 > sdn)
        return 1;
    a = sd + (unsigned)off;
    cnt = a[4] | a[5] << 8;
    n = (unsigned)off + 8;
    for (i = 0; i < cnt && n + 8 <= sdn; i++, n += sz) {
        a = sd + n;
        sz = a[2] | a[3] << 8;
        if (sz < 8 || n + sz > sdn)
            break;
        if (a[1] & 0x08)                /* INHERIT_ONLY                   */
            continue;
        if (!(get32(a + 4) & 0x100))    /* ADS_RIGHT_DS_CONTROL_ACCESS    */
            continue;
        hd = 8;
        if (a[0] == 5 || a[0] == 6) {   /* Objekt-ACE                     */
            flags = (unsigned)get32(a + 8);
            hd = 12;
            if (flags & 1) {
                if (!cr_eq(a + 12, apply_gp, 16))
                    continue;
                hd += 16;
            }
            if (flags & 2)
                hd += 16;
        } else if (a[0] > 1)
            continue;
        s = a + hd;
        if (hd + 8 > sz || hd + 8 + 4u * s[1] > sz || !sid_have(s, 8 + 4u * s[1]))
            continue;
        return a[0] == 0 || a[0] == 5;
    }
    return 0;
}

/* ---- GPO-Suche ------------------------------------------------------------ */

/* gPLink "[LDAP://cn={..},cn=policies,...;0][...]" -> gp[] anhaengen */
static void add_links(unsigned c)
{
    char *p = lk, *e, *dn;
    unsigned opt;
    while (*p) {
        while (*p && *p != '[')
            p++;
        if (!*p)
            break;
        p++;
        if (ncase(p, "LDAP://", 7))
            p += 7;
        dn = p;
        while (*p && *p != ';' && *p != ']')
            p++;
        e = p;
        opt = *p == ';' ? (unsigned)dnum(p + 1, 0) : 0;
        while (*p && *p != ']')
            p++;
        if (!*p)                        /* abgeschnitten                  */
            break;
        if (opt & 1) {                  /* Verknuepfung deaktiviert       */
            if (verbose) {
                *e = 0;
                out("  Verkn\x81pfung abgeschaltet: ");
                out(dn);
                out("\r\n");
            }
            continue;
        }
        if (ngp >= NGPO) {
            cutl = 1;
            break;
        }
        vcopy(gp[ngp].dn, sizeof(gp[ngp].dn), (u8 *)dn, (unsigned)(e - dn));
        gp[ngp].enforced = (u8)((opt & 2) != 0);
        gp[ngp].cont = (u8)c;
        gp[ngp].state = GS_NEW;
        gp[ngp].mach = (u8)mach;
        gp[ngp].name[0] = gp[ngp].path[0] = 0;
        ngp++;
    }
}

/* Domaene und OUs ueber dem Konto, von oben nach unten */
static void find_gpos(void)
{
    unsigned i, k, bl = slen(base), n;
    const char *d;
    /* Ebenen: jeder Rest des DN nach einem Komma (\, maskiert) */
    for (i = 0; udn[i] && ncont < NCONT; i++) {
        if (udn[i] == '\\' && udn[i + 1]) {
            i++;
            continue;
        }
        if (udn[i] != ',')
            continue;
        d = udn + i + 1;
        if (ncase(d, "OU=", 3) || (slen(d) == bl && ncase(d, base, bl)))
            cont[ncont++] = i + 1;
        if (slen(d) == bl && ncase(d, base, bl))
            break;
    }
    for (k = ncont; k--;) {
        d = udn + cont[k];
        lk[0] = 0;
        gpopt = 0;
        want = W_LINK;
        search(d, 0, 0, at_link);
        if (verbose) {
            out("Ebene ");
            out(d);
            out(gpopt & 1 ? " (Vererbung deaktiviert)\r\n" : "\r\n");
        }
        if (gpopt & 1)                  /* Vererbung deaktiviert: von oben
                                           nur noch erzwungene            */
            for (i = n = g0; i < ngp; i++)
                if (gp[i].enforced) {
                    if (n != i)
                        cr_cpy(&gp[n], &gp[i], sizeof(gp[0]));
                    n++;
                } else if (verbose) {
                    out("  geblockt: ");
                    out(gp[i].dn);
                    out("\r\n");
                }
        if (gpopt & 1)
            ngp = n;
        add_links(k);
    }
}

/* erzwungene ans Ende, weiter oben verknuepfte zuletzt (gewinnen) */
static void order_gpos(void)
{
    static struct gpo t;
    unsigned i, j, n = g0;
    for (i = g0; i < ngp; i++)          /* nicht erzwungene nach vorn     */
        if (!gp[i].enforced) {
            cr_cpy(&t, &gp[i], sizeof(t));
            for (j = i; j > n; j--)
                cr_cpy(&gp[j], &gp[j - 1], sizeof(t));
            cr_cpy(&gp[n++], &t, sizeof(t));
        }
    /* erzwungene: tiefere Ebene (cont klein) zuerst - stabil sortieren */
    for (i = n + 1; i < ngp; i++)
        for (j = i; j > n && gp[j].cont < gp[j - 1].cont; j--) {
            cr_cpy(&t, &gp[j], sizeof(t));
            cr_cpy(&gp[j], &gp[j - 1], sizeof(t));
            cr_cpy(&gp[j - 1], &t, sizeof(t));
        }
}

static void read_gpos(void)
{
    unsigned i;
    for (i = g0; i < ngp; i++) {
        cg = &gp[i];
        sdn = 0;
        gflags = 0;
        want = W_GPO;
        if (!search(cg->dn, 0, 1, at_gpo) || !cg->path[0])
            cg->state = GS_GONE;
        else if (gflags & (mach ? 2 : 1))   /* GPO_FLAG_USER_DISABLE bzw.
                                               _MACHINE_DISABLE           */
            cg->state = GS_OFF;
        else if (!may_apply())
            cg->state = GS_DENIED;
        else
            cg->state = GS_APPLY;
        if (!cg->name[0])
            vcopy(cg->name, sizeof(cg->name), (u8 *)cg->dn, 41);
    }
}

/* ---- SYSVOL -------------------------------------------------------------- */

/* \\Server\Freigabe\Rest -> Freigabe in s, Rest (ohne \ vorn) zurueck */
static const char *unc_split(const char *p, char *s, unsigned max)
{
    unsigned n = 0;
    if (p[0] != '\\' || p[1] != '\\')
        return 0;
    for (p += 2; *p && *p != '\\'; p++)
        ;
    if (!*p)
        return 0;
    for (p++; *p && *p != '\\'; p++)
        if (n < max - 1)
            s[n++] = *p;
    s[n] = 0;
    return *p ? p + 1 : p;
}

/* %TEMP%\GPn.XML bzw. GPn.POL */
static void gp_file(char *d, unsigned i, const char *ext)
{
    unsigned n = slen(tmp);
    scopy(d, tmp, FAPI_PATHLEN);
    d[n++] = 'G';
    d[n++] = 'P';
    if (i >= 10)
        d[n++] = (char)('0' + i / 10);
    d[n++] = (char)('0' + i % 10);
    d[n] = 0;
    scat(d, ext, FAPI_PATHLEN);
}
#define xml_name(d, i)  gp_file(d, i, ".XML")
#define pol_name(d, i)  gp_file(d, i, ".POL")
#define prn_name(d, i)  gp_file(d, i, ".PRN")
#define ini_name(d, i)  gp_file(d, i, ".INI")

static void prog(char *d, const char *name)
{
    if (FAPI_FAILED(DosGetEnv("COMSPEC", d, FAPI_ARGLEN)) || !d[0])
        scopy(d, "C:", FAPI_ARGLEN);
    d[2] = 0;
    scat(d, "\\DOS\\COMMAND\\", FAPI_ARGLEN);
    scat(d, name, FAPI_ARGLEN);
}

/* Kind cl mit Ein-/Ausgabe auf Dateien (0 = unveraendert) -> ERRORLEVEL,
   0xFFFF = nicht gestartet. Die Umleitung macht CMD /C: DosDup kopiert
   einen Eintrag der Dateitabelle - schriebe GPUPDATE danach ueber die
   Kopie weiter, setzte der Aufrufer (CMD mit >>) beim Schliessen die
   alte Laenge zurueck. */
static unsigned run(const char *in, const char *outf)
{
    static char x[FAPI_PATHLEN];
    unsigned n;
    if (FAPI_FAILED(DosGetEnv("COMSPEC", x, sizeof(x))) || !x[0])
        scopy(x, "C:\\CMD.EXE", sizeof(x));
    n = slen(x);
    scat(x, " /C ", sizeof(x));
    scat(x, cl, sizeof(x));
    if (in) {
        scat(x, " < ", sizeof(x));
        scat(x, in, sizeof(x));
    }
    if (outf && slen(x) - n + 4 + slen(outf) < FAPI_ARGLEN) {
        scat(x, " > ", sizeof(x));
        scat(x, outf, sizeof(x));
    }
    if (slen(x) - n >= FAPI_ARGLEN || DosExecPgm(x, EXEC_SYNC))
        return 0xFFFF;
    return DosQChildRC();
}

static void wline(unsigned h, const char *a, const char *b, const char *c)
{
    DosWrite(h, a, slen(a));
    if (b)
        DosWrite(h, b, slen(b));
    if (c)
        DosWrite(h, c, slen(c));
    DosWrite(h, "\r\n", 2);
}

/* Drives.xml aller geltenden GPOs mit einem SMBCLI-Lauf holen */
static void fetch(void)
{
    static char f[FAPI_PATHLEN], s2[80];
    const char *r;
    unsigned i, h, any = 0;
    scopy(f, tmp, sizeof(f));
    scat(f, "GPGET.TXT", sizeof(f));
    h = DosCreate(f);
    if (FAPI_FAILED(h))
        fail("Kann in %TEMP% nicht schreiben.", 1);
    for (i = 0; i < ngp; i++) {
        xml_name(w, i);
        DosDelete(w);
        prn_name(w, i);
        DosDelete(w);
        ini_name(w, i);
        DosDelete(w);
        pol_name(w, i);                 /* w bleibt der Name fuer .pol     */
        DosDelete(w);
        if (gp[i].state != GS_APPLY)
            continue;
        r = unc_split(gp[i].path, s2, sizeof(s2));
        if (!r)
            continue;
        if (!share[0])
            scopy(share, s2, sizeof(share));
        else if (!same_full(share, s2)) {    /* bleibt bei einem Lauf           */
            gp[i].state = GS_SHARE;
            continue;
        }
        DosWrite(h, "get \\", 5);
        DosWrite(h, r, slen(r));
        wline(h, gp[i].mach ? "\\Machine\\Registry.pol " : "\\User\\Registry.pol ", w, 0);
        if (!gp[i].mach) {
            xml_name(w, i);
            DosWrite(h, "get \\", 5);
            DosWrite(h, r, slen(r));
            wline(h, "\\User\\Preferences\\Drives\\Drives.xml ", w, 0);
            prn_name(w, i);
            DosWrite(h, "get \\", 5);
            DosWrite(h, r, slen(r));
            wline(h, "\\User\\Preferences\\Printers\\Printers.xml ", w, 0);
        }
        /* GPT.INI hat jede GPO: kommt auch sie nicht an, ist SYSVOL nicht
           zu erreichen - und nicht nur die Datei davor nicht vorhanden */
        ini_name(w, i);
        DosWrite(h, "get \\", 5);
        DosWrite(h, r, slen(r));
        wline(h, "\\GPT.INI ", w, 0);
        any = 1;
    }
    wline(h, "quit", 0, 0);
    DosClose(h);
    if (any) {
        static char lg[FAPI_PATHLEN];
        prog(cl, "SMBCLI.EXE \\\\");
        scat(cl, dchost, sizeof(cl));
        scat(cl, "\\", sizeof(cl));
        scat(cl, share, sizeof(cl));
        scat(cl, " -k", sizeof(cl));
        vsay("SYSVOL: ");
        vsay(cl);
        vsay("\r\n");
        scopy(lg, tmp, sizeof(lg));
        scat(lg, "GPUPDATE.LOG", sizeof(lg));
        if (run(f, verbose ? 0 : lg) == 0xFFFF)
            fail("Kann SMBCLI.EXE nicht starten (CMD.EXE).", 1);
        for (i = 0; i < ngp; i++)
            if (gp[i].state == GS_APPLY) {
                ini_name(w, i);
                if (FAPI_FAILED(DosDelete(w)))
                    gp[i].state = GS_FETCH;
            }
    }
    DosDelete(f);
}

/* ---- Drives.xml ------------------------------------------------------------ */

static unsigned xh, xn, xp, xeof;
/* nach ldap_close frei: Lesepuffer in rb, Tag in sb */
#define XBN     1536
#define xb      ((char *)rb)
#define tag     ((char *)sb)
#define TAGN    1024

/* naechster Tag <...> ohne < > nach tag -> 0, 1 = Ende */
static int next_tag(void)
{
    unsigned n = 0, st = 0;
    for (;;) {
        char c;
        if (xp >= xn) {
            if (xeof)
                return 1;
            xn = DosRead(xh, xb, XBN);
            xp = 0;
            if (FAPI_FAILED(xn) || !xn) {
                xn = 0;
                xeof = 1;
                return 1;
            }
        }
        c = xb[xp++];
        if (!st) {
            if (c == '<')
                st = 1;
            continue;
        }
        if (c == '>') {
            tag[n] = 0;
            if (tag[0] == '?' || tag[0] == '!') {   /* Kopf, Kommentar    */
                n = st = 0;
                continue;
            }
            return 0;
        }
        if (n < TAGN - 1)
            tag[n++] = c;
    }
}

/* Attribut name="..." aus tag -> d (UTF-8 und Entitaeten nach CP437);
   0 = nicht da */
static int attr(const char *name, char *d, unsigned max)
{
    const char *p = tag;
    unsigned nl = slen(name), n = 0, u;
    char q;
    d[0] = 0;
    for (;;) {
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
            p++;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            p++;
        if (!*p)
            return 0;
        if (ncase(p, name, nl) && p[nl] == '=' && (p[nl + 1] == '"' || p[nl + 1] == '\''))
            break;
        while (*p && *p != '"' && *p != '\'')   /* Wert ueberspringen     */
            p++;
        if (!*p)
            return 0;
        q = *p++;
        while (*p && *p != q)
            p++;
        if (*p)
            p++;
    }
    p += nl + 1;
    q = *p++;
    while (*p && *p != q) {
        u = (unsigned char)*p++;
        if (u == '&') {
            if (ncase(p, "amp;", 4)) u = '&', p += 4;
            else if (ncase(p, "lt;", 3)) u = '<', p += 3;
            else if (ncase(p, "gt;", 3)) u = '>', p += 3;
            else if (ncase(p, "quot;", 5)) u = '"', p += 5;
            else if (ncase(p, "apos;", 5)) u = '\'', p += 5;
            else if (*p == '#') {
                const char *e;
                u = (unsigned)dnum(p + 1, &e);
                p = *e == ';' ? e + 1 : e;
            }
        } else if (u >= 0x80) {
            const u8 *z = (const u8 *)p - 1;
            u = utf_get(&z, (const u8 *)p + 3);
            p = (const char *)z;
        }
        if (n < max - 1)
            d[n++] = uni_437(u);
    }
    d[n] = 0;
    return 1;
}

static int is_tag(const char *t)
{
    unsigned n = slen(t);
    return ncase(tag, t, n) && (!tag[n] || tag[n] == ' ' || tag[n] == '/' ||
                                tag[n] == '\t' || tag[n] == '\r' || tag[n] == '\n');
}

static int closing(void) { unsigned n = slen(tag); return n && tag[n - 1] == '/'; }

/* Zielgruppenadressierung: Stapel je FilterCollection */
#define FDEPTH 8
static u8 f_acc[FDEPTH], f_any[FDEPTH], f_or[FDEPTH], f_not[FDEPTH];
static unsigned fd;
static char fmsg[64];                   /* unbekannter Filter (fuer /V)   */

static void f_push(int v)
{
    char b[8];
    int orr, nt;
    attr("bool", b, sizeof(b));
    orr = same(b, "OR");
    attr("not", b, sizeof(b));
    nt = b[0] == '1';
    if (nt)
        v = !v;
    if (!f_any[fd])
        f_acc[fd] = (u8)v;
    else if (orr)
        f_acc[fd] = (u8)(f_acc[fd] || v);
    else
        f_acc[fd] = (u8)(f_acc[fd] && v);
    f_any[fd] = 1;
}

static int f_group(void)
{
    static u8 b[29];
    if (attr("sid", ev, sizeof(ev)) && ev[0]) {
        if (sid_parse(ev, b))
            return 0;
        return sid_have(b + 1, b[0]);
    }
    /* ohne SID nicht pruefbar */
    attr("name", ev, sizeof(ev));
    scopy(fmsg, "Gruppe ohne SID: ", sizeof(fmsg));
    scat(fmsg, ev, sizeof(fmsg));
    return 0;
}

static int f_user(void)
{
    static u8 b[29];
    char *p, *n;
    if (attr("sid", ev, sizeof(ev)) && ev[0] && !sid_parse(ev, b))
        return nsid && sids[0][0] == b[0] && cr_eq(sids[0] + 1, b + 1, b[0]);
    attr("name", ev, sizeof(ev));       /* DOMAENE\Name                    */
    for (p = n = ev; *p; p++)
        if (*p == '\\')
            n = p + 1;
    return same_full(n, user);
}

/* %LogonUser% usw. und Umgebungsvariablen */
static void expand(const char *s, char *d, unsigned max)
{
    static char nm[40], v[80];
    unsigned n = 0, k;
    const char *e, *x;
    while (*s && n < max - 1) {
        if (*s == '%' && (e = s + 1, 1)) {
            for (k = 0; e[k] && e[k] != '%' && k < sizeof(nm) - 1; k++)
                nm[k] = e[k];
            if (e[k] == '%') {
                nm[k] = 0;
                x = same(nm, "LogonUser") || same(nm, "UserName") ? "USERNAME" :
                    same(nm, "LogonDomain") || same(nm, "DomainName") ? "USERDOMAIN" :
                    same(nm, "LogonServer") ? "LOGONSERVER" :
                    same(nm, "ComputerName") ? "COMPUTERNAME" : nm;
                if (!FAPI_FAILED(DosGetEnv(x, v, sizeof(v))) && v[0]) {
                    x = v;
                    if (same(nm, "LogonServer"))    /* ohne \\ vorn       */
                        while (*x == '\\')
                            x++;
                    while (*x && n < max - 1)
                        d[n++] = *x++;
                    s = e + k + 1;
                    continue;
                }
            }
        }
        d[n++] = *s++;
    }
    d[n] = 0;
}

static struct fapi_ufsreg rg;

/* dev = "X:" oder "LPTn" */
static void net_use(const char *dev, const char *unc)
{
    unsigned rc;
    prog(cl, "NET.EXE USE ");
    scat(cl, dev, sizeof(cl));
    if (unc) {
        scat(cl, " \"", sizeof(cl));
        scat(cl, unc, sizeof(cl));
        scat(cl, "\" /NOSAVE", sizeof(cl));
    } else
        scat(cl, " /DELETE", sizeof(cl));
    rc = run(0, verbose ? 0 : "NUL");
    if (rc && unc) {                    /* TCPIP.SYS hat 16 Sockets; nach
                                           LOGON stehen viele 2 s im
                                           TIME_WAIT - einmal nachfassen */
        DosSleep(2500);
        rc = run(0, verbose ? 0 : "NUL");
    }
    if (rc && unc) {
        out(dev[0] == 'L' ? "Drucker " : "Laufwerk ");
        out(dev);
        out(" nicht verbunden (");
        out(unc);
        out(").\r\n");
        nfail++;
    }
}

/* ein <Drive> fertig: anwenden */
static char d_act[4], d_letter[4], d_path[200], d_label[64];
static unsigned d_off, d_filt;

static void drive_done(const char *gname)
{
    static char unc[128], sh2[80], rest[80];
    unsigned i, k, drv, mapped, same_unc;
    char act = (char)up(d_act[0]), L = (char)up(d_letter[0]);
    if (!act)
        act = 'U';
    if (L < 'C' || L > 'Z')
        return;
    expand(d_path, unc, sizeof(unc));
    /* nur \\Server\Freigabe (wie das Heimlaufwerk) */
    for (i = 2, k = 0; unc[i]; i++)
        if (unc[i] == '\\' && ++k == 2)
            break;
    scopy(rest, unc + i, sizeof(rest));
    unc[i] = 0;
    sh2[0] = L;
    sh2[1] = ':';
    sh2[2] = 0;
    if (verbose || report) {
        out("  ");
        out(sh2);
        out(act == 'C' ? " erstellen " : act == 'R' ? " ersetzen " :
            act == 'D' ? " l\x94schen  " : " aktualisieren ");
        if (act != 'D')
            out(unc);
        if (rest[0] && act != 'D') {
            out(" (ohne ");
            out(rest);
            out(")");
        }
        if (d_label[0]) {
            out(" \"");
            out(d_label);
            out("\"");
        }
        if (d_off)
            out(" - Element abgeschaltet");
        else if (!d_filt) {
            out(" - Zielgruppe trifft nicht zu");
            if (fmsg[0]) {
                out(" (");
                out(fmsg);
                out(")");
            }
        }
        out("\r\n");
    }
    if (d_off || !d_filt || report)
        return;
    if (act != 'D' && (unc[0] != '\\' || unc[1] != '\\' || k < 1)) {
        out("Laufwerk ");
        out(sh2);
        out(": Pfad ist keine Freigabe (");
        out(gname);
        out(").\r\n");
        nfail++;
        return;
    }
    drv = (unsigned)(L - 'A');
    mapped = !fapi_call(FAPI_UFS, UFS_INFO, drv, (unsigned)&rg);
    same_unc = mapped && same_full(rg.name, unc);
    switch (act) {
    case 'C':                           /* erstellen: nur, wenn frei       */
        if (!mapped)
            net_use(sh2, unc);
        break;
    case 'D':
        if (mapped)
            net_use(sh2, 0);
        break;
    default:                            /* R/U: auf den neuen Pfad         */
        if (same_unc)
            break;
        if (mapped)
            net_use(sh2, 0);
        net_use(sh2, unc);
        break;
    }
}

/* ein <SharedPrinter> fertig: anwenden. LPT1-3 sind die Plaetze; ohne
   Anschluss die LPT, die den Pfad schon hat, sonst die erste freie */
static char p_port[8], p_def[4], p_all[4];
static unsigned p_kind;                 /* 1 freigegeben, 2 TCP/IP, 3 lokal */
#define PDEV "HKCU\\Software\\Microsoft\\Windows NT\\CurrentVersion\\Windows"

static int lpt_unc(unsigned n, const char *unc)     /* 1 = verbunden    */
{
    if (fapi_call(FAPI_UFS, UFS_INFO, UFS_LPT + n, (unsigned)&rg))
        return 0;
    return !unc || same_full(rg.name, unc);
}

static void set_default(const char *dev)
{
    static char dv[120];
    unsigned i, k;
    if (rc_get_str(PDEV, "Device", dv, sizeof(dv)) || !dv[0])
        scopy(dv, "AT-DOS Laserdrucker,ATPCL,LPT1:", sizeof(dv));
    for (i = k = 0; dv[i] && k < 2; i++)    /* Name,Treiber, | Anschluss  */
        if (dv[i] == ',')
            k++;
    if (k < 2) {
        dv[i] = ',';
        dv[++i] = 0;
        if (k < 1) {
            scat(dv, "ATPCL,", sizeof(dv));
            i = slen(dv);
        }
    }
    dv[i] = 0;
    scat(dv, dev, sizeof(dv));
    scat(dv, ":", sizeof(dv));
    if (rc_set_str(PDEV, "Device", dv)) {
        out("Standarddrucker nicht gesetzt (Registrierung).\r\n");
        nfail++;
    } else
        npol++;
}

static void printer_done(const char *gname)
{
    static char unc[128], dev[8];
    unsigned i, n = 0xFFFF;
    char act = (char)up(d_act[0]);
    if (!act)
        act = 'U';
    expand(d_path, unc, sizeof(unc));
    if (p_port[0] && ncase(p_port, "LPT", 3) && p_port[3] >= '1' && p_port[3] <= '3')
        n = (unsigned)(p_port[3] - '1');
    if (verbose || report) {
        out("  ");
        if (p_kind != 1)
            out(p_kind == 2 ? "TCP/IP-Drucker " : "lokaler Drucker ");
        out(d_label[0] ? d_label : unc);
        if (p_kind != 1)
            out(" - \x81" "bergangen (nur freigegebene Drucker)");
        else {
            out(act == 'C' ? " erstellen" : act == 'R' ? " ersetzen" :
                act == 'D' ? " l\x94schen" : " aktualisieren");
            if (p_all[0] == '1' && act == 'D')
                out(" (alle Druckerverbindungen)");
            if (p_port[0]) {
                out(" auf ");
                out(p_port);
            }
            if (p_def[0] == '1' && act != 'D')
                out(", Standard");
            if (d_off)
                out(" - Element abgeschaltet");
            else if (!d_filt) {
                out(" - Zielgruppe trifft nicht zu");
                if (fmsg[0]) {
                    out(" (");
                    out(fmsg);
                    out(")");
                }
            }
        }
        out("\r\n");
    }
    if (p_kind != 1 || d_off || !d_filt || report)
        return;
    if (act == 'D') {
        for (i = 0; i < 3; i++)
            if (p_all[0] == '1' ? lpt_unc(i, 0) :
                n != 0xFFFF ? i == n && lpt_unc(i, 0) : lpt_unc(i, unc)) {
                scopy(dev, "LPT1", sizeof(dev));
                dev[3] = (char)('1' + i);
                net_use(dev, 0);
            }
        return;
    }
    if (unc[0] != '\\' || unc[1] != '\\') {
        out("Drucker: Pfad ist keine Freigabe (");
        out(gname);
        out(").\r\n");
        nfail++;
        return;
    }
    if (n == 0xFFFF) {                  /* kein Anschluss: schon verbunden? */
        for (i = 0; i < 3 && !lpt_unc(i, unc); i++)
            ;
        if (i == 3)
            for (i = 0; i < 3 && lpt_unc(i, 0); i++)
                ;
        if (i == 3) {
            out("Drucker ");
            out(unc);
            out(": LPT1-LPT3 sind belegt.\r\n");
            nfail++;
            return;
        }
        n = i;
    }
    scopy(dev, "LPT1", sizeof(dev));
    dev[3] = (char)('1' + n);
    if (act == 'C') {                   /* erstellen: nur, wenn frei       */
        if (!lpt_unc(n, 0))
            net_use(dev, unc);
    } else {                            /* R/U: auf den neuen Pfad; eine
                                           Verbindung je Drucker wie bei
                                           Windows - andere LPT mit dem
                                           Pfad trennen                  */
        for (i = 0; i < 3; i++)
            if (i != n && lpt_unc(i, unc)) {
                static char d2[8];
                scopy(d2, "LPT1", sizeof(d2));
                d2[3] = (char)('1' + i);
                net_use(d2, 0);
            }
        if (!lpt_unc(n, unc)) {
            if (lpt_unc(n, 0))
                net_use(dev, 0);
            net_use(dev, unc);
        }
    }
    if (p_def[0] == '1' && lpt_unc(n, unc))
        set_default(dev);
}

/* Drives.xml (prn = 0) bzw. Printers.xml (prn = 1) einer GPO anwenden */
static void apply_xml(unsigned gi, unsigned prn)
{
    static char f[FAPI_PATHLEN], b[8];
    unsigned in_drive = 0, in_filt = 0, k;
    if (prn)
        prn_name(f, gi);
    else
        xml_name(f, gi);
    xh = DosOpen(f);
    if (FAPI_FAILED(xh)) {
        if (verbose)
            out(prn ? "  keine Druckerverbindungen\r\n"
                    : "  keine Laufwerkszuordnungen\r\n");
        return;
    }
    xn = xp = xeof = 0;
    while (!next_tag()) {
        k = prn ? (is_tag("SharedPrinter") ? 1 : is_tag("PortPrinter") ? 2 :
                   is_tag("LocalPrinter") ? 3 : 0) : is_tag("Drive");
        if (k) {
            in_drive = 1;
            p_kind = k;
            attr("disabled", b, sizeof(b));
            d_off = b[0] == '1';
            d_act[0] = d_letter[0] = d_path[0] = d_label[0] = 0;
            p_port[0] = p_def[0] = p_all[0] = 0;
            d_filt = 1;
            fmsg[0] = 0;
            if (closing()) {
                in_drive = 0;
            }
        } else if (in_drive && is_tag("Properties")) {
            attr("action", d_act, sizeof(d_act));
            attr("letter", d_letter, sizeof(d_letter));
            attr("path", d_path, sizeof(d_path));
            attr("label", d_label, sizeof(d_label));
            if (prn) {
                attr("port", p_port, sizeof(p_port));
                attr("default", p_def, sizeof(p_def));
                attr("deleteAll", p_all, sizeof(p_all));
                if (!d_path[0])         /* TCP/IP: ipAddress, lokal: name */
                    attr(p_kind == 2 ? "ipAddress" : "name", d_path, sizeof(d_path));
                if (!d_label[0] && p_kind == 1)
                    attr("comment", d_label, sizeof(d_label));
            } else if (!d_letter[0]) {         /* aeltere Form: name="X:"        */
                if (attr("name", ev, sizeof(ev)) && ev[1] == ':') {
                    d_letter[0] = ev[0];
                    d_letter[1] = 0;
                }
            }
        } else if (in_drive && is_tag("Filters")) {
            if (!closing()) {
                in_filt = 1;
                fd = 0;
                f_any[0] = 0;
                f_acc[0] = 1;
            }
        } else if (in_drive && ncase(tag, "/Filters", 8)) {
            in_filt = 0;
            d_filt = !f_any[0] || f_acc[0];
        } else if (in_filt && is_tag("FilterCollection")) {
            if (closing())
                continue;               /* leere Sammlung zaehlt nicht    */
            if (fd < FDEPTH - 1) {
                char t[8];
                fd++;
                attr("bool", t, sizeof(t));
                f_or[fd] = (u8)same(t, "OR");
                attr("not", t, sizeof(t));
                f_not[fd] = (u8)(t[0] == '1');
                f_any[fd] = 0;
                f_acc[fd] = 1;
            }
        } else if (in_filt && ncase(tag, "/FilterCollection", 17)) {
            if (fd) {
                int v = !f_any[fd] || f_acc[fd];
                int orr = f_or[fd];
                if (f_not[fd])
                    v = !v;
                fd--;
                if (!f_any[fd])
                    f_acc[fd] = (u8)v;
                else if (orr)
                    f_acc[fd] = (u8)(f_acc[fd] || v);
                else
                    f_acc[fd] = (u8)(f_acc[fd] && v);
                f_any[fd] = 1;
            }
        } else if (in_filt && is_tag("FilterGroup")) {
            f_push(f_group());
        } else if (in_filt && is_tag("FilterUser")) {
            f_push(f_user());
        } else if (in_filt && tag[0] != '/') {
            unsigned k;                 /* unbekannt: trifft nicht zu     */
            for (k = 0; tag[k] && tag[k] != ' ' && tag[k] != '/' && k < 30; k++)
                ;
            scopy(fmsg, "unbekannt: ", sizeof(fmsg));
            vcopy(fmsg + 11, sizeof(fmsg) - 11, (u8 *)tag, k);
            f_push(0);
        } else if (in_drive && tag[0] == '/' &&
                   (prn ? ncase(tag + 1, p_kind == 1 ? "SharedPrinter" :
                                p_kind == 2 ? "PortPrinter" : "LocalPrinter",
                                p_kind == 1 ? 13 : p_kind == 2 ? 11 : 12)
                        : ncase(tag + 1, "Drive", 5) && (tag[6] == 0 || tag[6] == ' '))) {
            in_drive = 0;
            if (prn)
                printer_done(gp[gi].name);
            else
                drive_done(gp[gi].name);
        }
    }
    DosClose(xh);
    if (!verbose)
        DosDelete(f);
}

/* ---- Registry.pol ([MS-GPREG]) ----------------------------------------- */

/* "PReg", Version 1, dann je Eintrag in UTF-16LE
   [Schluessel\0;Wert\0;Typ(4);Groesse(4);Daten]. Lesen ueber xb wie das XML,
   Namen nach ANSI (bis U+00FF, sonst '?'), Daten roh (REG_SZ bleibt
   UTF-16 wie in der Registrierung). */
#define pkey    ((char *)sb)            /* Schluessel (ANSI)              */
#define pval    ((char *)sb + 520)      /* Wertname                       */
#define okey    ((char *)sb + 800)      /* offener Schluessel             */
#define pnam    ((char *)sb + 1320)     /* Name beim Loeschen             */
#define PDATN   LBUF                    /* Daten in tb                    */
static HKEY_T proot, ph;                /* HKLM/HKCU; offen zu okey       */

static int pbyte(void)
{
    if (xp >= xn) {
        if (xeof)
            return -1;
        xn = DosRead(xh, xb, XBN);
        xp = 0;
        if (FAPI_FAILED(xn) || !xn) {
            xn = 0;
            xeof = 1;
            return -1;
        }
    }
    return (u8)xb[xp++];
}

static unsigned pword(void)             /* 0xFFFF = Ende                  */
{
    int a = pbyte(), b = pbyte();
    return a < 0 || b < 0 ? 0xFFFF : (unsigned)a | (unsigned)b << 8;
}

static u32 pdword(void)
{
    u32 v = pword();
    return v | (u32)pword() << 16;
}

/* Zeichenkette bis 0 -> d (ANSI), danach ';' -> 0 ok */
static int pstr(char *d, unsigned max)
{
    unsigned u, n = 0;
    while ((u = pword()) != 0) {
        if (u == 0xFFFF)
            return 1;
        if (n < max - 1)
            d[n++] = (char)(u < 0x100 ? u : '?');
    }
    d[n] = 0;
    return pword() != ';';
}

static int pre(const char *s, const char *p)    /* p am Anfang von s?   */
{
    return ncase(s, p, slen(p));
}

/* UTF-16-Daten (Liste "a;b;") -> naechstes Element nach pnam, 0 = Ende */
static unsigned plist(unsigned i, unsigned n)
{
    unsigned k = 0, u;
    for (; i + 1 < n; i += 2) {
        u = tb[i] | tb[i + 1] << 8;
        if (!u)
            break;
        if (u == ';') {
            if (k)
                break;
            continue;
        }
        if (k < 259)
            pnam[k++] = (char)(u < 0x100 ? u : '?');
    }
    pnam[k] = 0;
    return k ? i + 2 : 0;
}

/* okey mit allen Unterschluesseln loeschen (Unterschluessel zuerst) */
static void del_tree(HKEY_T root, const char *key)
{
    HKEY_T hs[8];
    unsigned d = 0;
    if (rc_open(root, key, REG_OPTION_OPEN_LINK, &hs[0]))
        return;
    for (;;) {
        if (!rc_enumkey(hs[d], 0, pnam, 260, 0)) {
            if (d + 1 >= 8 || rc_open(hs[d], pnam, REG_OPTION_OPEN_LINK, &hs[d + 1]))
                break;
            d++;
            continue;
        }
        rc_delkey(hs[d], "");
        rc_close(hs[d]);
        if (!d)
            break;
        d--;
    }
    while (d)                           /* abgebrochen: Griffe zu         */
        rc_close(hs[d--]);
}

static void pclose(void)
{
    if (ph)
        rc_close(ph);
    ph = 0;
    okey[0] = 0;
}

/* Schluessel pkey oeffnen (anlegen, wenn mk) -> 0 ok */
static int popen(int mk)
{
    if (ph && same(okey, pkey))
        return 0;
    pclose();
    if (mk ? rc_create(proot, pkey, 0, 0, &ph, 0) : rc_open(proot, pkey, 0, &ph)) {
        ph = 0;
        return 1;
    }
    scopy(okey, pkey, 520);
    return 0;
}

/* Wert fuer /R und /V zeigen */
static void pshow(const char *was, u32 type, unsigned n)
{
    unsigned i, u;
    out(proot == HKEY_LOCAL_MACHINE ? "  HKLM\\" : "  HKCU\\");
    out(pkey);
    out(" ");
    out(pval[0] ? pval : "(Standard)");
    out(was);
    if (type == REG_DWORD && n == 4) {
        out(" = ");
        put_num(get32(tb), 0, 0);
    } else if ((type == REG_SZ || type == 2) && n) {
        out(" = \"");
        for (i = 0; i + 1 < n && i < 160; i += 2) {
            u = tb[i] | tb[i + 1] << 8;
            if (!u)
                break;
            ev[0] = uni_437(u);
            ev[1] = 0;
            out(ev);
        }
        out("\"");
    } else if (!*was) {
        out(" (Typ ");
        put_num(type, 0, 0);
        out(", ");
        put_num(n, 0, 0);
        out(" Byte)");
    }
    out("\r\n");
}

static void pentry(u32 type, unsigned n)
{
    unsigned i;
    u32 t, l;
    if (pre(pval, "**")) {
        if (pre(pval, "**del.")) {
            cr_cpy(pval, pval + 6, slen(pval + 6) + 1);
            if (report || verbose)
                pshow(" l\x94schen", 0, 0);
            if (!report && !popen(0))
                rc_delval(ph, pval);
        } else if (pre(pval, "**delvals")) {
            pval[0] = 0;
            if (report || verbose)
                pshow(" - alle Werte l\x94schen", 0, 0);
            if (!report && !popen(0))
                while (l = 260, !rc_enumval(ph, 0, pnam, &l, 0, 0, 0))
                    if (rc_delval(ph, pnam))
                        break;
        } else if (pre(pval, "**DeleteValues")) {
            if (!report && !popen(0))
                for (i = 0; (i = plist(i, n)) != 0;)
                    rc_delval(ph, pnam);
        } else if (pre(pval, "**DeleteKeys")) {
            for (i = 0; (i = plist(i, n)) != 0;) {
                pclose();
                l = slen(pkey);
                if (l + slen(pnam) + 2 > 520)
                    continue;
                pkey[l] = '\\';
                scopy(pkey + l + 1, pnam, 520 - l - 1);
                if (!report)
                    del_tree(proot, pkey);
                pkey[l] = 0;
            }
        } else if (pre(pval, "**soft.")) {
            cr_cpy(pval, pval + 7, slen(pval + 7) + 1);
            if (report || verbose)
                pshow(" (nur wenn neu)", type, n);
            if (!report && !popen(1) && (l = 0, rc_query(ph, pval, &t, 0, &l))) {
                rc_set(ph, pval, type, tb, n);
                npol++;
            }
        }                               /* **SecureKey u. a.: nichts      */
        return;
    }
    if (!pval[0] && !n) {               /* nur den Schluessel anlegen     */
        if (!report)
            popen(1);
        return;
    }
    if (report || verbose)
        pshow("", type, n);
    if (!report && !popen(1) && !rc_set(ph, pval, type, tb, n))
        npol++;
}

/* Registry.pol des GPO gi anwenden */
static void apply_pol(unsigned gi)
{
    static char f[FAPI_PATHLEN];
    unsigned n, i, bad = 0;
    u32 type, size;
    pol_name(f, gi);
    xh = DosOpen(f);
    if (FAPI_FAILED(xh)) {
        vsay("  keine Registrierungsrichtlinien\r\n");
        return;
    }
    xn = xp = xeof = 0;
    if (pdword() != 0x67655250UL || pdword() != 1) {    /* "PReg", 1      */
        bad = 1;
        goto done;
    }
    while ((n = pword()) != 0xFFFF) {
        if (n != '[' || pstr(pkey, 520) || pstr(pval, 260)) {
            bad = 1;
            break;
        }
        type = pdword();
        if (pword() != ';') {
            bad = 1;
            break;
        }
        size = pdword();
        if (pword() != ';') {
            bad = 1;
            break;
        }
        for (i = 0; (u32)i < size; i++) {
            int c = pbyte();
            if (c < 0)
                break;
            if (i < PDATN)
                tb[i] = (u8)c;
        }
        if ((u32)i < size || pword() != ']') {
            bad = 1;
            break;
        }
        if (size <= PDATN)
            pentry(type, (unsigned)size);
        else {
            out("  ");
            out(pkey);
            out(" ");
            out(pval);
            out(": zu gro\xE1, \x81" "bersprungen\r\n");
        }
    }
done:
    pclose();
    DosClose(xh);
    if (bad && !quiet) {
        out("  ");
        out(gp[gi].name);
        out(": Registry.pol besch\x84" "digt - Rest \x81" "bersprungen\r\n");
    }
    if (!verbose)
        DosDelete(f);
}

/* Software\Policies einer Seite leeren und aus allen GPOs neu schreiben */
static void apply_pols(unsigned m)
{
    unsigned i;
    proot = m ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    for (i = 0; i < ngp; i++)           /* nicht leeren, was wir nicht neu */
        if (gp[i].state == GS_FETCH && gp[i].mach == (u8)m) {   /* holen  */
            out(gp[i].name);
            out(": SYSVOL nicht lesbar, Registrierungsrichtlinien bleiben.\r\n");
            nfail++;
            return;
        }
    if (!report) {                      /* beide Richtlinienschluessel */
        del_tree(proot, "Software\\Policies");
        del_tree(proot, "Software\\Microsoft\\Windows\\CurrentVersion\\Policies");
    }
    if (verbose || report)
        out(m ? "Registrierungsrichtlinien (Computer):\r\n"
              : "Registrierungsrichtlinien (Benutzer):\r\n");
    for (i = 0; i < ngp; i++)
        if (gp[i].state == GS_APPLY && gp[i].mach == (u8)m) {
            if (verbose) {
                out(" ");
                out(gp[i].name);
                out(":\r\n");
            }
            apply_pol(i);
        }
}

/* ---- Hauptprogramm ----------------------------------------------------- */

static const char *state_txt(unsigned i)
{
    switch (gp[i].state) {
    case GS_APPLY:  return "angewendet";
    case GS_OFF:    return gp[i].mach ? "Computerteil deaktiviert" : "Benutzerteil deaktiviert";
    case GS_DENIED: return "Sicherheitsfilter (nicht \x81" "bernommen)";
    case GS_SHARE:  return "anderer SYSVOL-Pfad - \x81" "bersprungen";
    default:        return "nicht lesbar";
    }
}

/* Konto (udn) -> GPOs des Durchgangs ab g0 */
static void gpo_pass(void)
{
    ncont = 0;
    find_gpos();
    order_gpos();
    read_gpos();
}

/* Rechnerseite: DN aus DOMAIN.KEY (gelesen nach tb), SIDs des Kontos */
/* Ablage waehlen: m = 1 Rechner (%TEMP%\KRB5MACH.DAT), 0 wie beim Aufruf
   (SMBCLI -k erbt die Umgebung) */
static void use_cache(unsigned m)
{
    scopy(ev, "KRB5CCNAME=", sizeof(ev));
    if (m) {
        scat(ev, tmp, sizeof(ev));
        scat(ev, "KRB5MACH.DAT", sizeof(ev));
    } else
        scat(ev, occ, sizeof(ev));
    DosSetEnv(ev);
}

/* LDAP mit dem TGT in tgt */
static void bind(void)
{
    lconnect();
    rootdse();
    sasl_bind();
}


/* Adresse eines DCs nach krb_kdc (Name per DNS, Zahlenadresse direkt) */
static int dc_addr(const char *n)
{
    struct fapi_resolve r;              /* auf dem Stapel (SS = DS)      */
    scopy(r.name, n, sizeof(r.name));
    r.family = 0;
    r.count = 0;
    if (!n[0] || DosNet(NET_RESOLVE, &r, sizeof(r)) || !r.count)
        return 1;
    cr_cpy(krb_kdc, r.addr[0], 16);
    return 0;
}

static void machine_pass(void)
{
    struct djfile *d = (struct djfile *)tb;
    const char *e;
    if (dj_path(w, sizeof(w)) || dj_read(d, w) || !d->dn[0]) {
        vsay("Rechner nicht in der Dom\x84ne (DOMAIN.KEY) - Computerteil entf\x84llt.\r\n");
        return;
    }
    scopy(udn, d->dn, sizeof(udn));
    /* Rechnerticket wie DOMJOIN /RENEW: NAME$ mit dem Kennwort */
    scopy(w, d->name, sizeof(w));
    scat(w, "$", sizeof(w));
    e = "Dom\x84nencontroller nicht gefunden (Netz, DNS).";
    if (!dc_addr(d->dc) || !dc_addr(d->domain)) {
        krb_kdc_list(d->dc, d->domain);
        e = krb_kinit(w, d->realm, d->pw, &tgt);
        if (e && d->pwnew[0])           /* Kennwortwechsel lief gerade     */
            e = krb_kinit(w, d->realm, d->pwnew, &tgt);
    }
    cr_zero(d, sizeof(*d));
    if (!e) {
        use_cache(1);
        krb_cc_init(&tgt);              /* ldap-Ticket kommt dazu          */
        vsay("Rechnerticket f\x81r ");
        vsay(w);
        vsay("\r\n");
    } else {
        if (!have_user) {
            if (!quiet) {
                out("Kein Rechnerticket f\x81r ");
                out(w);
                out(": ");
                out(e);
                out(" - Computerteil entf\x84llt.\r\n");
            }
            return;
        }
        if (verbose) {
            out("Kein Rechnerticket (");
            out(e);
            out(") - Computerteil mit dem Ticket des Benutzers.\r\n");
        }
        krb_cc_open();
        krb_cc_get(0, &tgt);
    }
    bind();
    mach = 1;
    nsid = 0;
    want = W_MACH;
    if (!search(udn, 0, 0, at_mach)) {
        if (!quiet) {
            out("Rechnerkonto ");
            out(udn);
            out(" nicht gefunden - Computerteil entf\x84llt.\r\n");
        }
        mach = 0;
        ldap_close();
        return;
    }
    if (nsid == 1) {                    /* tokenGroups nicht lesbar:
                                           Domaenencomputer (RID 515)    */
        cr_cpy(sids[1], sids[0], sids[0][0] + 1);
        sids[1][sids[1][0] - 3] = 0x03;
        sids[1][sids[1][0] - 2] = 0x02;
        sids[1][sids[1][0] - 1] = 0;
        sids[1][sids[1][0]] = 0;
        nsid = 2;
    }
    sid_add((const u8 *)"\x01\x01\0\0\0\0\0\x01\0\0\0\0", 12);  /* Jeder (S-1-1-0) */
    sid_add((const u8 *)"\x01\x01\0\0\0\0\0\x05\x0B\0\0\0", 12); /* Authentifizierte Benutzer */
    if (verbose) {
        out("Rechner ");
        out(udn);
        out(", SIDs: ");
        utoa(nsid, w);
        out(w);
        out("\r\n");
    }
    gpo_pass();
    ldap_close();
    mdone = 1;
    mach = 0;
    g0 = ngp;
}

void main(void)
{
    char *a;
    unsigned i, n, k;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        word(a, w, sizeof(w));
        if (w[0] == '/' && up(w[1]) == 'R' && !w[2])
            report = 1;
        else if (w[0] == '/' && up(w[1]) == 'V' && !w[2])
            verbose = 1;
        else if (w[0] == '/' && up(w[1]) == 'Q' && !w[2])
            quiet = 1;
        else if (ncase(w, "/TARGET:COMPUTER", 17))
            target = 1;
        else if (ncase(w, "/TARGET:USER", 13))
            target = 2;
        else
            fail("Aufruf: GPUPDATE [/TARGET:COMPUTER|USER] [/R] [/V] [/Q]\r\n"
                 "  Gruppenrichtlinien anwenden: Registrierungsrichtlinien (Computer und\r\n"
                 "  Benutzer, Software\\Policies) und Laufwerkszuordnungen (Benutzer).\r\n"
                 "  /TARGET  nur eine Seite   /R nur anzeigen, was gilt\r\n"
                 "  /V jeden Schritt zeigen   /Q still", 2);
    }
    if (FAPI_FAILED(DosGetEnv("KRB5CCNAME", occ, sizeof(occ))))
        occ[0] = 0;
    have_user = krb_cc_open() > 0 && !krb_cc_get(0, &tgt);
    if (!have_user && target == 2)
        fail("Kein Kerberos-Ticket (erst LOGON oder KINIT).", 1);
    if (have_user)
        utf_437(user, sizeof(user), tgt.cname, slen(tgt.cname));
    if (FAPI_FAILED(DosGetEnv("TEMP", tmp, sizeof(tmp) - 16)) || !tmp[0])
        scopy(tmp, "C:\\", sizeof(tmp));
    n = slen(tmp);
    if (tmp[n - 1] != '\\')
        tmp[n++] = '\\';
    tmp[n] = 0;
    krb_bufs(sb, rb);                   /* Rechnerticket, ldap-Tickets   */
    say("Gruppenrichtlinien ");
    if (have_user && (target & 2)) {
        say("f\x81r ");
        say(user);
        say("@");
        say(tgt.realm);
        say(" ");
    } else
        say("des Rechners ");
    say(report ? "werden ermittelt" : "werden aktualisiert");
    say("...\r\n");

    if (target & 1)
        machine_pass();
    if ((target & 2) && !have_user)
        say("Kein Benutzerticket (LOGON, KINIT) - nur der Computerteil.\r\n");
    else if (target & 2) {
        use_cache(0);                   /* Ablage des Benutzers          */
        krb_cc_open();
        krb_cc_get(0, &tgt);
        krb_kdc_list(0, tgt.realm);
        bind();
        /* Konto und Gruppen */
        nsid = 0;
        want = W_USER;
        if (!search(base, 2, 0, at_user) || !udn[0])
            fail("Konto im Verzeichnis nicht gefunden.", 1);
        want = W_TOKEN;
        search(udn, 0, 0, at_tok);
        sid_add((const u8 *)"\x01\x01\0\0\0\0\0\x01\0\0\0\0", 12);  /* Jeder (S-1-1-0) */
        sid_add((const u8 *)"\x01\x01\0\0\0\0\0\x05\x0B\0\0\0", 12); /* Authentifizierte Benutzer */
        if (verbose) {
            out("Konto ");
            utf_437(w, sizeof(w), udn, slen(udn));
            out(w);
            out(", SIDs: ");
            utoa(nsid, w);
            out(w);
            out("\r\n");
        }
        gpo_pass();
        ldap_close();
    }
    if (!mdone && !(have_user && (target & 2)))
        fail("Keine Gruppenrichtlinie anwendbar (kein Rechner- und kein Benutzerticket).", 1);
    if (!have_user)
        target &= 1;                    /* Benutzerteil entfaellt         */

    if (cutl)
        out("Zu viele Gruppen oder Richtlinien, der Rest gilt nicht.\r\n");
    if (verbose || report)
        for (i = 0; i < ngp; i++) {
            if (!i || gp[i].mach != gp[i - 1].mach)
                out(gp[i].mach ? "Computerkonfiguration, Gruppenrichtlinienobjekte "
                                 "(in der Reihenfolge der Anwendung):\r\n"
                               : "Benutzerkonfiguration, Gruppenrichtlinienobjekte "
                                 "(in der Reihenfolge der Anwendung):\r\n");
            out("  ");
            out(gp[i].name);
            out(gp[i].enforced ? " [erzwungen]: " : ": ");
            out(state_txt(i));
            out("\r\n");
            if (verbose && gp[i].path[0]) {
                out("    ");
                out(gp[i].path);
                out("\r\n");
            }
        }
    for (i = k = 0; i < ngp; i++)
        if (gp[i].state == GS_APPLY)
            k++;
    if (k)
        fetch();
    else
        say("Keine Gruppenrichtlinie gilt f\x81r dieses Konto.\r\n");
    /* Registrierungsrichtlinien: auch ohne GPO leeren (Richtlinie weg) */
    if (mdone)
        apply_pols(1);
    if (target & 2)
        apply_pols(0);
    if (npol && !report)
        rc_flush();
    if ((target & 2) && k) {
        if (verbose || report)
            out("Laufwerkszuordnungen:\r\n");
        for (i = 0; i < ngp; i++)
            if (gp[i].state == GS_APPLY && !gp[i].mach) {
                if (verbose) {
                    out(" ");
                    out(gp[i].name);
                    out(":\r\n");
                }
                apply_xml(i, 0);
            }
        if (verbose || report)
            out("Druckerverbindungen:\r\n");
        for (i = 0; i < ngp; i++)
            if (gp[i].state == GS_APPLY && !gp[i].mach) {
                if (verbose) {
                    out(" ");
                    out(gp[i].name);
                    out(":\r\n");
                }
                apply_xml(i, 1);
            }
        if (npol && !report)
            rc_flush();
    }
    if (report) {
        for (i = 0; i < ngp; i++) {
            xml_name(w, i);
            DosDelete(w);
            prn_name(w, i);
            DosDelete(w);
            pol_name(w, i);
            DosDelete(w);
        }
        DosExit(0);
    }
    if (mdone) {                        /* Richtlinie der Firewall         */
        prog(cl, "FIREWALL.EXE /LOAD /Q");
        run(0, 0);
    }
    if (nfail) {
        say("Gruppenrichtlinien nicht vollst\x84ndig angewendet.\r\n");
        DosExit(3);
    }
    say("Gruppenrichtlinien angewendet.\r\n");
    DosExit(0);
}
