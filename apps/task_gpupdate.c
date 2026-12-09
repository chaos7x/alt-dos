/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GPUPDATE.EXE - Gruppenrichtlinien der Domaene anwenden (AT-DOS 6.6)
 *
 *   GPUPDATE [/R] [/V] [/Q]
 *
 * Wie die Benutzerseite von gpupdate/gpresult unter Windows, aber nur
 * fuer die Laufwerkszuordnungen der Gruppenrichtlinien-Einstellungen
 * (Group Policy Preferences, Drives.xml). Eigener Code nach [MS-GPOL]
 * (GPO-Suche) und [MS-GPPREF] (Drives.xml), nur gelesen.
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
 *      nach %TEMP% - vom DC, mit dem LDAP sprach (ohne DFS: \\Domaene\
 *      SysVol liegt auf jedem DC).
 *   4. Drives.xml: je <Drive> Aktion C/R/U/D, Buchstabe, Pfad,
 *      Zielgruppenadressierung (FilterGroup, FilterUser,
 *      FilterCollection mit UND/ODER/NICHT) -> NET USE ... /NOSAVE bzw.
 *      NET USE X: /DELETE. Variablen %LogonUser%, %LogonDomain%, ... und
 *      Umgebungsvariablen im Pfad. Wie beim Heimlaufwerk wird nur die
 *      Freigabe verbunden, ein tieferer Pfad nicht.
 *
 * /R zeigt nur, was gelten wuerde (wie GPRESULT /R), /V zeigt jeden
 * Schritt, /Q schweigt (LOGON).
 * ERRORLEVEL: 0 ok, 1 Fehler (Netz, LDAP, SYSVOL), 2 Aufruf, 3 ein
 * Laufwerk liess sich nicht verbinden.
 */
#include "fapi.h"
#include "util.h"
#include "krb5.h"
#include "ldapc.h"

#define NGPO    16                      /* GPOs je Lauf                   */
#define NSID    64                      /* SIDs des Kontos                */
#define NCONT   12                      /* Ebenen (Domaene + OUs)         */

static char args[FAPI_ARGLEN], w[300], user[64], udn[256], tmp[FAPI_PATHLEN];
static char cl[FAPI_ARGLEN], share[80], ev[160];
static unsigned report, verbose, quiet, nfail;

/* SIDs des Kontos (binaer, je bis 28 Byte; [0] = Laenge) */
static u8 sids[NSID][29];
static unsigned nsid;

/* GPOs */
struct gpo {
    char dn[120];                       /* CN={GUID},CN=Policies,...      */
    char name[48];                      /* displayName                    */
    char path[128];                     /* gPCFileSysPath                 */
    u8   enforced, cont, state;         /* state: GS_*                    */
};
#define GS_NEW      0
#define GS_APPLY    1                   /* gilt                           */
#define GS_OFF      2                   /* Benutzerteil abgeschaltet      */
#define GS_DENIED   3                   /* Sicherheitsfilter              */
#define GS_GONE     4                   /* GPO nicht lesbar/weg           */
#define GS_SHARE    5                   /* anderer Server/Freigabe        */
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
    if (n < 8 || n > 28 || nsid >= NSID || 8 + 4u * v[1] != n)
        return;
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
static char lk[1024];                   /* gPLink                         */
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
    case W_LINK:
        if (is(a, an, "gPLink"))
            vcopy(lk, sizeof(lk), v, vn);
        else if (is(a, an, "gPOptions")) {
            vcopy(ev, sizeof(ev), v, vn);
            gpopt = (unsigned)dnum(ev, 0);
        }
        break;
    case W_GPO:
        if (is(a, an, "displayName"))
            vcopy(cg->name, sizeof(cg->name), v, vn);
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
        oct(user);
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
        if (opt & 1) {                  /* Verknuepfung deaktiviert       */
            if (verbose) {
                *e = 0;
                out("  Verkn\x81pfung abgeschaltet: ");
                out(dn);
                out("\r\n");
            }
            continue;
        }
        if (ngp >= NGPO)
            break;
        vcopy(gp[ngp].dn, sizeof(gp[ngp].dn), (u8 *)dn, (unsigned)(e - dn));
        gp[ngp].enforced = (u8)((opt & 2) != 0);
        gp[ngp].cont = (u8)c;
        gp[ngp].state = GS_NEW;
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
            for (i = n = 0; i < ngp; i++)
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
    unsigned i, j, n = 0;
    for (i = 0; i < ngp; i++)           /* nicht erzwungene nach vorn     */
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
    for (i = 0; i < ngp; i++) {
        cg = &gp[i];
        sdn = 0;
        gflags = 0;
        want = W_GPO;
        if (!search(cg->dn, 0, 1, at_gpo) || !cg->path[0])
            cg->state = GS_GONE;
        else if (gflags & 1)            /* GPO_FLAG_USER_DISABLE          */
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

/* %TEMP%\GPn.XML */
static void xml_name(char *d, unsigned i)
{
    unsigned n = slen(tmp);
    scopy(d, tmp, FAPI_PATHLEN);
    d[n++] = 'G';
    d[n++] = 'P';
    if (i >= 10)
        d[n++] = (char)('0' + i / 10);
    d[n++] = (char)('0' + i % 10);
    d[n] = 0;
    scat(d, ".XML", FAPI_PATHLEN);
}

static void prog(char *d, const char *name)
{
    if (FAPI_FAILED(DosGetEnv("COMSPEC", d, FAPI_ARGLEN)) || !d[0])
        scopy(d, "C:", FAPI_ARGLEN);
    d[2] = 0;
    scat(d, "\\DOS\\", FAPI_ARGLEN);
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
        if (gp[i].state != GS_APPLY)
            continue;
        r = unc_split(gp[i].path, s2, sizeof(s2));
        if (!r)
            continue;
        if (!share[0])
            scopy(share, s2, sizeof(share));
        else if (!same(share, s2)) {    /* bleibt bei einem Lauf           */
            gp[i].state = GS_SHARE;
            continue;
        }
        DosWrite(h, "get \\", 5);
        DosWrite(h, r, slen(r));
        wline(h, "\\User\\Preferences\\Drives\\Drives.xml ", w, 0);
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
            fail("Kann SMBCLI.EXE nicht starten (\\DOS, CMD.EXE).", 1);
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

/* CP437 ab 80h -> Unicode (wie SMBCLI) */
static const unsigned short cp437u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

static char to437(unsigned u)
{
    unsigned i;
    if (u < 0x80)
        return (char)u;
    for (i = 0; i < 128; i++)
        if (cp437u[i] == u)
            return (char)(0x80 + i);
    return '?';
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
        } else if (u >= 0xC0 && u < 0xE0 && (*p & 0xC0) == 0x80)
            u = (u & 0x1F) << 6 | (*p++ & 0x3F);
        else if (u >= 0xE0 && u < 0xF0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) {
            u = (u & 0x0F) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F);
            p += 2;
        } else if (u >= 0x80) {
            while ((*p & 0xC0) == 0x80)
                p++;
            u = '?';
        }
        if (n < max - 1)
            d[n++] = to437(u);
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
    return same(n, user);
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

static void net_use(char letter, const char *unc)
{
    unsigned rc;
    prog(cl, "NET.EXE USE ");
    w[0] = letter;
    w[1] = ':';
    w[2] = 0;
    scat(cl, w, sizeof(cl));
    if (unc) {
        scat(cl, " ", sizeof(cl));
        scat(cl, unc, sizeof(cl));
        scat(cl, " /NOSAVE", sizeof(cl));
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
        out("Laufwerk ");
        out(w);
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
    same_unc = mapped && same(rg.name, unc);
    switch (act) {
    case 'C':                           /* erstellen: nur, wenn frei       */
        if (!mapped)
            net_use(L, unc);
        break;
    case 'D':
        if (mapped)
            net_use(L, 0);
        break;
    default:                            /* R/U: auf den neuen Pfad         */
        if (same_unc)
            break;
        if (mapped)
            net_use(L, 0);
        net_use(L, unc);
        break;
    }
}

static void apply_xml(unsigned gi)
{
    static char f[FAPI_PATHLEN], b[8];
    unsigned in_drive = 0, in_filt = 0;
    xml_name(f, gi);
    xh = DosOpen(f);
    if (FAPI_FAILED(xh)) {
        if (verbose) {
            out("  keine Laufwerkszuordnungen\r\n");
        }
        return;
    }
    xn = xp = xeof = 0;
    while (!next_tag()) {
        if (is_tag("Drive")) {
            in_drive = 1;
            attr("disabled", b, sizeof(b));
            d_off = b[0] == '1';
            d_act[0] = d_letter[0] = d_path[0] = d_label[0] = 0;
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
            if (!d_letter[0]) {         /* aeltere Form: name="X:"        */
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
        } else if (in_drive && ncase(tag, "/Drive", 6) && (tag[6] == 0 || tag[6] == ' ')) {
            in_drive = 0;
            drive_done(gp[gi].name);
        }
    }
    DosClose(xh);
    if (!verbose)
        DosDelete(f);
}

/* ---- Hauptprogramm ----------------------------------------------------- */

static const char *state_txt(unsigned s)
{
    switch (s) {
    case GS_APPLY:  return "angewendet";
    case GS_OFF:    return "Benutzerteil deaktiviert";
    case GS_DENIED: return "Sicherheitsfilter (nicht \x81" "bernommen)";
    case GS_SHARE:  return "anderer SYSVOL-Pfad - \x81" "bersprungen";
    default:        return "nicht lesbar";
    }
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
        else
            fail("Aufruf: GPUPDATE [/R] [/V] [/Q]\r\n"
                 "  Laufwerkszuordnungen der Gruppenrichtlinien (Benutzer) anwenden.\r\n"
                 "  /R nur anzeigen, was gilt   /V jeden Schritt zeigen   /Q still", 2);
    }
    if (krb_cc_open() <= 0 || krb_cc_get(0, &tgt))
        fail("Kein Kerberos-Ticket (erst LOGON oder KINIT).", 1);
    scopy(user, tgt.cname, sizeof(user));
    if (FAPI_FAILED(DosGetEnv("TEMP", tmp, sizeof(tmp) - 16)) || !tmp[0])
        scopy(tmp, "C:\\", sizeof(tmp));
    n = slen(tmp);
    if (tmp[n - 1] != '\\')
        tmp[n++] = '\\';
    tmp[n] = 0;
    krb_bufs(sb, rb);                   /* nur fuer das ldap-Ticket (vor
                                           der ersten Anfrage)          */
    krb_kdc_list(0, tgt.realm);
    say("Gruppenrichtlinien f\x81r ");
    say(user);
    say("@");
    say(tgt.realm);
    say(" werden ");
    say(report ? "ermittelt" : "aktualisiert");
    say("...\r\n");
    lconnect();
    rootdse();
    sasl_bind();

    /* Konto und Gruppen */
    want = W_USER;
    if (!search(base, 2, 0, at_user) || !udn[0])
        fail("Konto im Verzeichnis nicht gefunden.", 1);
    want = W_TOKEN;
    search(udn, 0, 0, at_tok);
    sid_add((const u8 *)"\x01\x01\0\0\0\0\0\x01\0\0\0\0", 12);  /* Jeder (S-1-1-0) */
    sid_add((const u8 *)"\x01\x01\0\0\0\0\0\x05\x0B\0\0\0", 12); /* Authentifizierte Benutzer */
    if (verbose) {
        out("Konto ");
        out(udn);
        out(", SIDs: ");
        utoa(nsid, w);
        out(w);
        out("\r\n");
    }

    find_gpos();
    order_gpos();
    read_gpos();
    ldap_close();

    if (verbose || report)
        for (i = 0; i < ngp; i++) {
            out(i ? "" : "Gruppenrichtlinienobjekte (in der Reihenfolge der Anwendung):\r\n");
            out("  ");
            out(gp[i].name);
            out(gp[i].enforced ? " [erzwungen]: " : ": ");
            out(state_txt(gp[i].state));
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
    if (!k) {
        say("Keine Gruppenrichtlinie gilt f\x81r dieses Konto.\r\n");
        DosExit(0);
    }
    fetch();
    if (verbose || report)
        out("Laufwerkszuordnungen:\r\n");
    for (i = 0; i < ngp; i++)
        if (gp[i].state == GS_APPLY) {
            if (verbose) {
                out(" ");
                out(gp[i].name);
                out(":\r\n");
            }
            apply_xml(i);
        }
    if (report) {
        for (i = 0; i < ngp; i++) {
            xml_name(w, i);
            DosDelete(w);
        }
        DosExit(0);
    }
    if (nfail) {
        say("Gruppenrichtlinien angewendet, nicht alle Laufwerke verbunden.\r\n");
        DosExit(3);
    }
    say("Gruppenrichtlinien angewendet.\r\n");
    DosExit(0);
}
