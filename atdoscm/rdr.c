/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ATDOSCM.SYS - Netzlaufwerke eines Redirectors in der Box
 *
 * Ein Netz-Client in der Box (MS Network Client 3.0 ueber VNE2000.SYS)
 * traegt bei NET USE sein Laufwerk selbst in die CDS ein: Bit 15 (fern)
 * und als Pfad den UNC-Namen "\\SERVER\FREIGABE", curdir_end (4Fh) zeigt
 * auf den Backslash hinter der Freigabe. Die Dateiaufrufe auf so einem
 * Laufwerk gehen wie bei MS-DOS 4.0 (ISEARCH.ASM, OPEN.ASM, CREATE.ASM,
 * CLOSE.ASM, DISK.ASM) als INT 2Fh 11xxh an den Redirector statt an das
 * DEM. Namen und Zeiger stehen dafuer in der SDA im Aufbau von MS-DOS
 * 4.0-6.22 (MS_DATA.ASM: OPENBUF 9Eh, RenBuf 11Eh, SEARCHBUF 19Eh,
 * SATTRIB 24Dh, THISSFT 27Eh, THISCDS 282h, WFP_START 292h); gerufen wird
 * mit SS = DS = Datensegment des Kerns, wie es Redirectoren erwarten.
 *
 * Die Laufwerke des AT-DOS-Kernels selbst (NET USE in AT-DOS, CDS-Pfad
 * "X:\") laufen weiter ueber das DEM (dosint.c net_drive).
 */
#include "cm.h"

extern u16 bint_pw;
u8 rdr_d = 0xFF;

#define rbuf (sda + 0x19E)              /* SEARCHBUF der SDA wie MS-DOS:
                                           Suchblock (21) + Eintrag (32) */
static u8 lkpb[8];                      /* 110Ah: Position, Laenge       */

int rdr_drive(unsigned d)
{
    return d < NDRV && (cdstab[d].flags & 0x8000) && !net_drive(d);
}

/* Ende von "\\SERVER\FREIGABE" in einem UNC-Namen (Stelle des naechsten
   Backslash bzw. der Null) */
unsigned rdr_root(const char *p)
{
    unsigned i, n = 0;
    if (!IS_UNC(p))                     /* "X:\..." (IFSHLP): Stamm "X:" */
        return 2;
    for (i = 0; p[i]; i++)
        if (p[i] == '\\' && ++n == 4)
            break;
    return i;
}

static void scopy(u8 *d, const char *s, unsigned max)
{
    unsigned i;
    for (i = 0; s[i] && i < max - 1; i++)
        d[i] = (u8)s[i];
    d[i] = 0;
}

/* SDA wie MS-DOS vor dem Aufruf des Redirectors */
static void prep(unsigned d, const char *p1, const char *p2)
{
    if (p1)
        scopy(sda + SDA_FN1, p1, 128);
    if (p2)
        scopy(sda + SDA_FN2, p2, 128);
    *(u16 *)(sda + SDA_WFP) = (u16)(sda + SDA_FN1);
    *(u16 *)(sda + SDA_RWFP) = (u16)(sda + SDA_FN2);
    *(u16 *)(sda + SDA_CDE) = 0xFFFF;   /* kein aktuelles Verzeichnis    */
    if (d < NDRV) {
        *(u16 *)(sda + SDA_CDS) = (u16)&cdstab[d];
        *(u16 *)(sda + SDA_CDS + 2) = kseg;
    }
    sda[SDA_CURDRV] = cur_drv;
}

static void sft_ptr(struct sft *f, struct rregs *r)
{
    *(u16 *)(sda + SDA_SFT) = (u16)f;
    *(u16 *)(sda + SDA_SFT + 2) = kseg;
    r->es = kseg;
    r->di = (u16)f;
}

/* INT 2Fh ax; w: Wort vor dem INT auf dem Stapel -> 0 oder Fehler */
static unsigned call(unsigned ax, struct rregs *r, u16 w)
{
    r->ax = ax;
    r->ds = kseg;                       /* wie MS-DOS: DS mit der SDA     */
    if (!r->es)
        r->es = kseg;
    sda_date();                         /* Datum in der SDA wie MS-DOS   */
    bint_pw = w;
    bint(0x2F, r);
    if (!(r->fl & FL_CF))
        return 0;
    return r->ax ? r->ax : E_FUNC;
}

static void rz(struct rregs *r)
{
    r->bx = r->cx = r->dx = r->si = r->di = r->bp = r->es = 0;
}

/* Aufruf nur mit Namen (1101h RD, 1103h MD, 1105h CD, 110Eh/110Fh
   Attribut, 1111h umbenennen, 1113h loeschen); w: Wort auf dem Stapel */
unsigned rdr_path(unsigned fn, const char *p1, const char *p2, u16 w, struct rregs *r)
{
    rz(r);
    prep(rdr_d, p1, p2);
    return call(fn, r, w);
}

/* 4Eh/4Fh -> q.find/attr/time/date/size/name wie das DEM (find_out) */
unsigned rdr_find(int first, const char *p, unsigned attr, u16 dseg, u16 doff)
{
    struct rregs r;
    u32 odta = *(u32 *)(sda + SDA_DTA);
    unsigned e, i;
    rz(&r);
    if (first) {
        prep(rdr_d, p, 0);
        sda[SDA_SATTR] = (u8)attr;
    } else {
        for (i = 0; i < 21; i++)
            rbuf[i] = B(dseg, doff + i);
        i = (rbuf[0] & 0x1F) - 1;       /* Laufwerk im Suchblock         */
        prep(rdr_drive(i) ? i : 0xFF, 0, 0);
    }
    *(u16 *)(sda + SDA_DTA) = (u16)rbuf;
    *(u16 *)(sda + SDA_DTA + 2) = kseg;
    e = call(first ? 0x111B : 0x111C, &r, 0);
    *(u32 *)(sda + SDA_DTA) = odta;
    if (e)
        return e == E_NOFILE && !first ? E_NOMORE : e;
    for (i = 0; i < 21; i++)
        q.find[i] = rbuf[i];
    for (i = 0; i < 11; i++)
        q.name[i] = rbuf[21 + i];
    q.attr = rbuf[21 + 0x0B];
    q.time = *(u16 *)(rbuf + 21 + 0x16);
    q.date = *(u16 *)(rbuf + 21 + 0x18);
    q.size = *(u32 *)(rbuf + 21 + 0x1C);
    return 0;
}

/* Oeffnen/Anlegen wie 6Ch (act: unten 0 Fehler/1 oeffnen/2 ersetzen,
   oben 1 anlegen); res = 1 geoeffnet, 2 angelegt, 3 ersetzt */
unsigned rdr_open(int s, const char *p, unsigned mode, unsigned act,
                  unsigned attr, unsigned *res)
{
    struct sft *f = &sftab[s];
    struct rregs r;
    unsigned e, ex;
    if (act == 1)                       /* nur oeffnen: gleich 1116h wie */
        ex = 1;                         /* MS-DOS $OPEN, ohne 110Fh      */
    else {
        e = rdr_path(0x110F, p, 0, 0, &r);  /* gibt es sie schon?        */
        if (!e && (r.ax & 0x18))
            return E_DENIED;            /* Verzeichnis, Bezeichnung      */
        ex = !e;
        if (e && e != E_NOFILE)
            return e;
        if (ex && !(act & 0x0F))
            return 0x50;                /* existiert schon               */
        if (!ex && !(act & 0xF0))
            return E_NOFILE;
    }
    /* SFN, JFN und PJFN wie MS-DOS $OPEN/$CREAT: IFSHLP.SYS merkt sich
       darueber, welche SFT-Eintraege dem Redirector gehoeren. Mit 0 im SFN
       hielt es Eintrag 0 fuer die Netzdatei und reichte Handle-Aufrufe wie
       5701h nicht weiter - COPY nach X: verlor das Datum der Quelle. */
    {
        u16 ps = cur_psp(), n = W(ps, 0x32), h, js = W(ps, 0x36), jo = W(ps, 0x34);
        *(u16 *)(sda + SDA_SFN) = (u16)s;
        for (h = 0; h < n && B(js, jo + h) != 0xFF; h++)
            ;
        *(u16 *)(sda + SDA_JFN) = h;
        *(u16 *)(sda + SDA_JFN + 2) = jo + h;
        *(u16 *)(sda + SDA_JFN + 4) = js;
    }
    rz(&r);
    prep(rdr_d, p, 0);
    f->mode = (u16)(ex && (act & 0x0F) == 1 ? mode & 0xFF : (mode & 0xF0) | 2);
    sft_ptr(f, &r);
    if (ex && (act & 0x0F) == 1)
        e = call(0x1116, &r, mode & 0xFF);
    else
        e = call(0x1117, &r, attr);
    if (e)
        return e;
    f->refs = 1;                        /* zaehlt DOS selbst             */
    f->flags |= 0x8000;
    f->psp = cur_psp();
    if (res)
        *res = !ex ? 2 : (act & 0x0F) == 1 ? 1 : 3;
    return 0;
}

/* 3Fh/40h: Puffer ueber die DTA der SDA, CX Bytes -> *cnt */
unsigned rdr_rw(struct sft *f, int wr, u16 seg, u16 off, unsigned n, unsigned *cnt)
{
    struct rregs r;
    u32 odta = *(u32 *)(sda + SDA_DTA);
    unsigned e;
    rz(&r);
    sft_ptr(f, &r);
    r.cx = n;
    *(u16 *)(sda + SDA_DTA) = off;
    *(u16 *)(sda + SDA_DTA + 2) = seg;
    e = call(wr ? 0x1109 : 0x1108, &r, 0);
    *(u32 *)(sda + SDA_DTA) = odta;
    *cnt = e ? 0 : r.cx;
    return e;
}

/* Schliessen: der Redirector zaehlt die Verweise selbst herunter (2Fh
   1208h); tut er es nicht, hier */
void rdr_close(struct sft *f)
{
    struct rregs r;
    u16 n = f->refs;
    rz(&r);
    sft_ptr(f, &r);
    call(0x1106, &r, 0);
    if (f->refs == n && n)
        f->refs--;
}

/* 42h AL=2: vom Ende -> neue Position */
unsigned rdr_seekend(struct sft *f, u32 off, u32 *pos)
{
    struct rregs r;
    unsigned e;
    rz(&r);
    sft_ptr(f, &r);
    r.cx = (u16)(off >> 16);
    r.dx = (u16)off;
    e = call(0x1121, &r, 0);
    if (!e)
        *pos = ((u32)r.dx << 16) | r.ax;
    return e;
}

/* 5Ch: sperren (0) / freigeben (1) */
unsigned rdr_lock(struct sft *f, unsigned un, u32 pos, u32 len)
{
    struct rregs r;
    rz(&r);
    sft_ptr(f, &r);
    *(u32 *)lkpb = pos;
    *(u32 *)(lkpb + 4) = len;
    r.bx = un;
    r.cx = 1;
    r.dx = (u16)lkpb;
    return call(0x110A, &r, 0);
}

/* 36h: freier Platz -> AX Sektoren je Cluster, BX frei, CX Bytes je
   Sektor, DX gesamt (Reihenfolge von 36h) */
unsigned rdr_space(unsigned d, struct rregs *r)
{
    unsigned e, t;
    rz(r);
    prep(d, 0, 0);
    r->es = kseg;
    r->di = (u16)&cdstab[d];
    e = call(0x110C, r, 0);
    if (e)
        return e;
    t = r->bx;                          /* 110Ch: BX gesamt, DX frei     */
    r->bx = r->dx;
    r->dx = t;
    r->ax &= 0xFF;
    return 0;
}

/* Netz-Haken von MS-DOS, die Redirectoren erwarten (DISP.ASM DSKROUT,
   ABORT.ASM, CTRLC.ASM reset_environment): INT 2Ah AH = 82h "alle
   kritischen Abschnitte zu Ende" vor jedem Aufruf ab 0Dh, bei
   Programmende ausserdem 2Fh 111Dh (Dateien des Prozesses schliessen)
   und 2Fh 1122h (Umgebung zuruecksetzen). Ohne fremden Haken auf INT 2Ah
   bzw. ohne eigenen Redirector der Box geschieht nichts. */
void net_crit(void)
{
    struct rregs r;
    extern char int2a_entry[];
    if (W(0, 0x2A * 4) == (u16)int2a_entry && W(0, 0x2A * 4 + 2) == kseg)
        return;
    rz(&r);
    r.ax = 0x8200;
    r.ds = r.es = kseg;
    bint(0x2A, &r);
}

void net_end(int keep)
{
    struct rregs r;
    if (!box_redir())
        return;
    if (!keep) {
        rz(&r);
        call(0x111D, &r, 0);            /* Fehler: kein Redirector       */
    }
    net_crit();
    rz(&r);
    call(0x1122, &r, 0);
}
