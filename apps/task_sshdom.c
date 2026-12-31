/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SSHDOM.EXE - Kennwort eines Domaenenkontos fuer den SSH-Server pruefen
 * (AT-DOS 6.9). SSHSRV startet es je Anmeldung losgeloest; Name und Kennwort
 * (UTF-8) stehen als zwei Zeilen in der Standardeingabe.
 *   1. Ticket fuer krbtgt mit Name und Kennwort holen (krb_kinit).
 *   2. KDC pruefen: Dienstticket fuer den eigenen Rechner mit dem Schluessel
 *      aus DOMAIN.KEY oeffnen (krbhost.c), sonst koennte ein falscher DC
 *      jeden hereinlassen.
 * Tickets werden nicht abgelegt. ERRORLEVEL 0 = Kennwort stimmt; warum
 * nicht, steht in SSHD.LOG. docs/SSH-SERVER.md.
 */
#include "fapi.h"
#include "util.h"
#define NET_RESOLVE_FN
#include "net.h"
#include "krb5.h"
#include "ldapc.h"
#include "sshcfg.h"

static char user[64], pass[132], kpath[FAPI_PATHLEN], fq[96];
static struct djfile df;
static struct kcred hs;
static u8 kb1[KBUF], kb2[KBUF];

void fail(const char *m, unsigned rc)
{
    cr_zero(&df, sizeof(df));
    cr_zero(pass, sizeof(pass));
    cr_zero(&tgt, sizeof(tgt));
    cr_zero(&hs, sizeof(hs));
    if (rc) {
        scopy(fq, "Dom\x84ne, ", sizeof(fq));
        net_ntop(krb_kdc, fq + slen(fq));
        cf_log(fq, ": ", m);
    }
    DosExit(rc);
}

static void line(char *b, unsigned max)
{
    unsigned n = 0;
    char c;
    while (DosRead(STDIN, &c, 1) == 1 && c != '\n')
        if (n < max - 1)
            b[n++] = c;
    b[n] = 0;
}

static int kread(void)
{
    return dj_path(kpath, sizeof(kpath)) || dj_read(&df, kpath);
}

void main(void)
{
    static char cl[48] = "C:\\DOS\\COMMAND\\DOMJOIN.EXE /RENEW /Q";
    const char *e;
    if (DosQHandType(STDIN) == HT_CONSOLE) {
        puts("Teil des SSH-Servers, siehe SSHD /?\r\n");
        DosExit(2);
    }
    line(user, sizeof(user));
    line(pass, sizeof(pass));
    if (!user[0] || !pass[0])
        fail("kein Kennwort", 1);
    if (kread())
        fail("Rechner ist nicht beigetreten (DOMJOIN)", 2);
    if (net_lookup(df.dc, krb_kdc) && net_lookup(df.domain, krb_kdc))
        fail("Controller nicht gefunden (Netz, DNS)", 2);
    krb_kdc_list(df.dc, df.domain);
    krb_bufs(kb1, kb2);
    e = krb_kinit(user, df.realm, pass, &tgt);
    cr_zero(pass, sizeof(pass));
    if (e)
        fail(e, 1);
    if (df.pwnew[0]) {                  /* Kennwortwechsel des Rechners    */
        cl[0] = cf_drive();             /* blieb stehen, wie in LOGON      */
        DosExecPgm(cl, EXEC_SYNC);
        if (kread())
            fail("DOMAIN.KEY ist nicht lesbar", 2);
    }
    lower(fq, df.name, sizeof(fq));
    scat(fq, ".", sizeof(fq));
    scat(fq, df.domain, sizeof(fq));
    if ((e = krb_tgs(&tgt, "host", fq, &hs)) != 0)
        fail(e, 2);
    if (!krb_host_ok(&hs, &df, user))
        fail("Der Controller konnte sich nicht ausweisen", 2);
    fail("", 0);
}
