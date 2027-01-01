/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VMTOOLS.EXE - Werkzeuge fuer VMware (Fusion, Workstation, ESXi), AT-DOS 6.10
 *
 * CONFIG.SYS:  DEVICE=VMTOOLS.SYS
 *              RUN=VMTOOLS.EXE [/NOTIME] [/NOPOWER] [/NOCLIP] [/NORES]
 *                              [/NOINFO] [/V]
 *              VMTOOLS /S      Stand der Zwischenablage zeigen
 *
 * Was der Wirt damit kann:
 *  - Uhr: beim Start, nach dem Aufwachen der VM und danach jede Minute steht
 *    die Uhr des Gastes nach der des Wirts (/NOTIME: nie)
 *  - Herunterfahren und Neustart aus dem Menue von VMware wie SHUTDOWN
 *  - Zwischenablage: Text in beide Richtungen, bis CLIP_MAX Zeichen
 *  - Aufloesung der Oberflaeche nach der Groesse des Fensters (VMSVGA.SYS)
 *  - IP-Adressen, Rechnername und "AT-DOS 6.10" sehen (vmrun
 *    getGuestIPAddress, ESXi in der Uebersicht)
 * Den Stand der Zwischenablage schreibt der Dienst nach \DOS\SYSTEM\VMTOOLS.LOG
 * (ohne den Text selbst), /S zeigt die Datei.
 * /V zeigt jede Nachricht (von Hand gestartet, zur Fehlersuche).
 *
 * Zwei Kanaele TCLO (Wirt fragt): "toolbox" (Uhr, Ausschalten) und
 * "toolbox-dnd" (Zwischenablage, Aufloesung), wie die Werkzeuge fuer Linux
 * sie aufteilen; eigene Fragen gehen je ueber einen kurzen Kanal RPCI.
 * Namen und Ablauf nachgelesen in den open-vm-tools (LGPL-2.1, VMware),
 * eigene Umsetzung. Den Port bedient VMTOOLS.SYS (include/vmtools.h).
 *
 * Zeitzone: der Wirt nennt UTC. Steht TZ in der Umgebung, gilt sie. Sonst
 * ergibt sie sich beim Start aus der Uhr der VM: VMware stellt sie auf die
 * Ortszeit des Wirts.
 */
#include "fapi.h"
#include "util.h"
#include "arcutil.h"
#include "tz.h"
#include "utf.h"
#define NET_NO_PTON
#include "net.h"
#include "../build/version.h"
#include "../include/vmtools.h"
#include "../include/guiproto.h"

#define TCMAX       512                 /* laengster Befehl, den wir lesen */
#define MAXDRIFT    3                   /* Sekunden (die Uhr hat 2-s-Schritte) */

static struct fapi_devioctl io;
static unsigned char wb[512];           /* Schreibpuffer                  */
static unsigned wn;
static unsigned char wbad;
static unsigned long l1;

static struct tc {
    const char *app;
    unsigned char open, ready;          /* ready: "reset" ist beantwortet */
    unsigned char cfg;                  /* Faehigkeiten melden            */
    unsigned h;
    char re[64];                        /* Antwort auf den letzten Befehl */
} tc[2] = { { "toolbox" }, { "toolbox-dnd" } };
static struct tc *cur;

static char msg[TCMAX + 4], rep[80], cmd[96];
static unsigned char o_time = 1, o_power = 1, o_clip = 1, o_res = 1, o_info = 1, verb;
static unsigned char down;              /* 1 = Aus, 2 = Neustart, sobald
                                           die Antwort weg ist            */
static unsigned char stch;              /* Zustandswechsel zu bestaetigen  */

static int ioc(unsigned fn, unsigned h, void *buf, unsigned len)
{
    unsigned r;
    scopy(io.name, "VMTOOLS.SYS", sizeof(io.name));
    io.fn = (unsigned char)(fn | h << 4);
    io.len = len;
    io.buf = (unsigned short)buf;
    r = DosDevIOCtl(&io);
    return FAPI_FAILED(r) ? -1 : 0;
}

static void show(const char *a, const char *s)
{
    char t[2];
    if (!verb)
        return;
    t[1] = 0;
    puts(a);
    for (; *s; s++) {
        t[0] = (unsigned char)*s < 32 ? '.' : *s;
        puts(t);
    }
    puts("\r\n");
}

/* ---- Protokoll der Zwischenablage (VMTOOLS.LOG) ------------------------- */
#define NEV     9
static char ev[NEV][72];                /* letzte Ereignisse              */
static unsigned evn;
static unsigned char lchg;              /* Datei ist zu schreiben         */
static char logp[FAPI_PATHLEN];

static char *num(char *p, unsigned v);
static void note(const char *a, const char *s)
{
    unsigned char dt[4];
    char *p = ev[evn++ % NEV];
    unsigned t, i, v;
    DosGetDateTime(dt);
    t = dt[2] | (unsigned)dt[3] << 8;
    for (i = 0; i < 3; i++) {
        v = !i ? t >> 11 : i == 1 ? t >> 5 & 63 : (t & 31) * 2;
        *p++ = (char)('0' + v / 10);
        *p++ = (char)('0' + v % 10);
        *p++ = i < 2 ? ':' : ' ';
    }
    *p = 0;
    scat(p, a, 60);
    scat(p, s, 60);
    lchg = 1;
}

/* ---- Schreiben und Lesen in Stuecken ------------------------------------ */
static int kopen(unsigned long proto, unsigned *h)
{
    l1 = proto;
    if (ioc(VMT_OPEN, 0, &l1, 4))
        return -1;
    *h = io.len;
    return 0;
}
static void wbegin(unsigned h, unsigned long total)
{
    wn = 0;
    l1 = total;
    wbad = ioc(VMT_SIZE, h, &l1, 4) != 0;
}
#define ALT     0xFE                    /* kein Kanal: Fassung 1          */
static unsigned altn;                   /* noch so viele Byte an den Wirt */
static void wflush(unsigned h)
{
    if (h == ALT) {
        if (wn > altn)
            wn = altn;
        altn -= wn;
        while (wn & 3)
            wb[wn++] = 0;
        if (wn)
            ioc(VMT_ALT, 9, wb, wn);
        wn = 0;
        return;
    }
    if (wn && !wbad && ioc(VMT_PUT, h, wb, wn))
        wbad = 1;
    wn = 0;
}
static void wput(unsigned h, const void *p, unsigned n)
{
    const unsigned char *s = p;
    while (n--) {
        wb[wn++] = *s++;
        if (wn == sizeof(wb))
            wflush(h);
    }
}
/* Laenge der naechsten Nachricht, 0 = keine; -1 = Fehler */
static long rnext(unsigned h)
{
    l1 = 0;
    if (ioc(VMT_NEXT, h, &l1, 4))
        return -1;
    return io.len ? (long)l1 : 0;
}
static int rget(unsigned h, void *p, unsigned n)    /* n Vielfaches von 4 */
{
    if (h == ALT)
        return ioc(VMT_ALT, 7, p, (n + 3) & ~3u) ? -1 : (int)n;
    if (ioc(VMT_GET, h, p, n))
        return -1;
    return io.len;
}
/* Rest wegwerfen und quittieren */
static int rdone(unsigned h)
{
    int n;
    while ((n = rget(h, rep, sizeof(rep))) > 0)
        ;
    return n < 0 ? -1 : ioc(VMT_DONE, h, 0, 0);
}

/* ---- Fragen an den Wirt (RPCI) ------------------------------------------ */
static unsigned rh;
/* Antwort lesen und schliessen -> 1 = "1 ...", Rest steht in rep */
static int rpc_end(void)
{
    int n, i;
    long l;
    wflush(rh);
    rep[0] = 0;
    n = 0;
    if (!wbad && (l = rnext(rh)) > 0) {
        n = rget(rh, msg, l > 76 ? 76 : (unsigned)l);
        if (n < 0 || rdone(rh))
            n = 0;
    }
    ioc(VMT_CLOSE, rh, 0, 0);
    if (n < 0)
        n = 0;
    msg[n] = 0;
    show(" <- ", msg);
    if (n < 1 || msg[0] != '1')
        return 0;
    for (i = 2; i < n; i++)
        rep[i - 2] = msg[i];
    rep[n > 2 ? n - 2 : 0] = 0;
    return 1;
}
static int rpc(const char *s)
{
    unsigned try;
    show("Wirt: ", s);
    for (try = 0; try < 3; try++) {     /* Schnappschuss dazwischen: noch einmal */
        if (kopen(VMT_P_RPCI, &rh))
            return 0;
        wbegin(rh, slen(s));
        wput(rh, s, slen(s));
        if (rpc_end())
            return 1;
        if (!wbad && msg[0])
            break;                      /* eine Antwort war da: "0 ..."   */
    }
    return 0;
}

static char *num(char *p, unsigned v)
{
    char t[6];
    unsigned n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}
static unsigned getnum(const char **s)
{
    unsigned v = 0;
    const char *p = *s;
    while (*p && (*p < '0' || *p > '9'))
        p++;
    for (; *p >= '0' && *p <= '9'; p++)
        v = v > 6553 ? 65535U : v * 10 + (*p - '0');
    *s = p;
    return v;
}
static int pre(const char *s, const char *a)
{
    while (*a)
        if (*s++ != *a++)
            return 0;
    return 1;
}

/* ---- Uhr ---------------------------------------------------------------- */
static struct vmt_time vt;
static unsigned char fixoff;            /* Zeitzone aus der Uhr der VM    */
static long off;

static unsigned long guest(void)
{
    unsigned char dt[4];
    DosGetDateTime(dt);
    return fat2unix(dt[0] | (unsigned)dt[1] << 8, dt[2] | (unsigned)dt[3] << 8);
}

static void zone(void)
{
    long d, a, q;
    int dst;
    tz_init();
    if (DosGetEnv("TZ", cmd, sizeof(cmd)) != FAPI_ERROR && cmd[0])
        return;
    if (ioc(VMT_TIME, 0, &vt, sizeof(vt)))
        return;
    d = (long)(guest() - vt.utc);
    a = d < 0 ? -d : d;
    for (q = 0; a > 450; a -= 900)      /* auf Viertelstunden             */
        q += 900;
    if (a < -60 || a > 60 || q > 50400L)
        return;                         /* die Uhr der VM ist verstellt:
                                           Vorgabe wie SNTP               */
    if (d < 0)
        q = -q;
    /* Uhr der VM laeuft in UTC (Einstellung fuer Linux): sagt nichts aus;
       passt die Vorgabe, bleibt sie, mit Sommerzeit */
    if (!q || q == tz_off(vt.utc, &dst))
        return;
    fixoff = 1;
    off = q;
}

static void clock(void)
{
    unsigned long loc, g;
    unsigned char dt[4];
    unsigned date, time, k;
    long d;
    int dst;
    if (!o_time || ioc(VMT_TIME, 0, &vt, sizeof(vt)))
        return;
    loc = vt.utc + (fixoff ? off : tz_off(vt.utc, &dst));
    g = guest();
    d = (long)(loc - g);
    if (d > -MAXDRIFT && d < MAXDRIFT)
        return;
    /* die Uhr kennt nur gerade Sekunden: so lange warten */
    k = 1000 - vt.ms;
    loc++;
    if (loc & 1) {
        k += 1000;
        loc++;
    }
    DosSleep(k);
    unix2fat(loc, &date, &time);
    dt[0] = (unsigned char)date;
    dt[1] = (unsigned char)(date >> 8);
    dt[2] = (unsigned char)time;
    dt[3] = (unsigned char)(time >> 8);
    if (!DosSetDateTime(dt))
        ioc(VMT_TIMESET, 0, 0, 0);
    show("Uhr gestellt", "");
}

/* ---- Zwischenablage (Fassung 4) ----------------------------------------- */
#define CP_HDR      56                  /* 14 Doppelworte                 */
#define CP_PING     1
#define CP_PONG     2
#define CP_REQUEST  2000
#define CP_RECV     2002
#define CP_SEND     2003
#define CP_CAPS     0x15UL              /* gueltig, Kopieren, nur Text    */
static const char cp_tag[] = "copypaste.transport ";
#define CP_TAGLEN   20
static unsigned csel;                   /* Text des Kerns (CP437)         */
static unsigned long hd[CP_HDR / 4];
static unsigned long chash;             /* zuletzt getauschter Text       */
static unsigned char clip_en = 1, cp_new;   /* cp_new: neu anbieten        */
static unsigned char cp_mode;           /* Fassung: 4 = Pakete, 1 = alt   */
static unsigned char cp_pong;           /* der Wirt hat in Fassung 4 geantwortet */
static unsigned cp_ping, cp_sec;
static char a_set[24], a_vmx[24], a_dnd[24], a_snd[24], a_opt[4];
static unsigned n_req, n_recv, n_oth, n_out, n_alt;
static unsigned hh[CP_HDR / 4];         /* letzter Kopf vom Wirt          */
static unsigned long hcaps;

#define CB ((unsigned char __far *)((unsigned long)csel << 16))

static unsigned long hash(unsigned n)
{
    unsigned long h = 5381 + n;
    unsigned i;
    for (i = 0; i < n; i++)
        h = (h << 5) + h + CB[i];
    return h;
}

/* Text aus csel als UTF-8 (mit 0 am Ende), CR LF -> LF. h = FFFFh: nur
   zaehlen -> Laenge */
static unsigned cp_text(unsigned h, unsigned n)
{
    static char o[2], u[6];
    unsigned i, k, t = 1;
    for (i = 0; i < n; i++) {
        o[0] = CB[i];
        if (!o[0])
            break;
        if (o[0] == '\r' && i + 1 < n && CB[i + 1] == '\n')
            continue;
        utf_from(o, u, sizeof(u));
        k = slen(u);
        t += k;
        if (h != 0xFFFF)
            wput(h, u, k);
    }
    o[0] = 0;
    if (h != 0xFFFF)
        wput(h, o, 1);
    return t;
}

/* Paket an den Wirt. clip: 0 = ohne Inhalt, 1 = leere Ablage ("unveraendert"),
   2 = Text (n Zeichen in csel) */
static void cp_send(unsigned c, unsigned long ses, unsigned long p1, unsigned long p2,
                    unsigned long p3, int clip, unsigned n)
{
    static unsigned char z[8];
    unsigned i, try, tl = 0;
    unsigned long bin = 0;
    if (clip == 2)
        tl = cp_text(0xFFFF, n);
    if (clip)
        bin = 4 + 10 * 5 + 1 + (unsigned long)tl;
    for (i = 0; i < CP_HDR / 4; i++)
        hd[i] = 0;
    hd[0] = c;
    /* Die Kopfdatei von VMware nennt Feld 1 Art (2 = Ablage) und Feld 2
       Absender (1 = Wirt, 3 = Gast). Ihre Werkzeuge fuellen beide aber
       vertauscht, also genauso; beim Empfang zaehlt nur der Befehl         */
    hd[1] = 3;
    hd[2] = 2;
    hd[3] = ses;
    hd[5] = p1;
    hd[6] = p2;
    hd[c == CP_SEND ? 8 : 7] = p3;      /* Text: Feld 8 = aktiv          */
    hd[11] = hd[13] = bin;
    for (try = 0; try < 3; try++) {
        if (kopen(VMT_P_RPCI, &rh))
            return;
        wbegin(rh, CP_TAGLEN + CP_HDR + bin);
        wput(rh, cp_tag, CP_TAGLEN);
        wput(rh, hd, CP_HDR);
        if (clip) {
            z[0] = 11;
            wput(rh, z, 4);
            z[0] = 0;
            for (i = 1; i <= 10; i++)   /* 1 = Text, der Rest fehlt       */
                if (i == 1 && tl) {
                    z[0] = 1;
                    z[1] = (unsigned char)tl;
                    z[2] = (unsigned char)(tl >> 8);
                    wput(rh, z, 5);
                    cp_text(rh, n);
                    z[0] = z[1] = z[2] = 0;
                } else
                    wput(rh, z, 5);
            z[0] = tl != 0;             /* geaendert?                     */
            wput(rh, z, 1);
            z[0] = 0;
        }
        show("Zwischenablage an den Wirt", "");
        i = rpc_end();
        scopy(a_snd, msg, sizeof(a_snd));
        lchg = 1;
        if (i || (!wbad && msg[0]))
            return;
    }
}

/* der Wirt will den Text des Gastes. Fusion fragt gleich nach der ersten
   Antwort noch einmal und nimmt wohl die letzte: kurz darauf also denselben
   Text wieder schicken, nicht "unveraendert"                              */
static unsigned long t_out;             /* erste Antwort damit            */
static unsigned char k_out;             /* so oft geschickt, 0 = vom Wirt */
static void cp_give(unsigned long ses, unsigned long act)
{
    char t[8];
    unsigned n = DosClipGet(csel, 0, CLIP_MAX);
    unsigned long h;
    if (FAPI_FAILED(n))
        n = 0;
    if (n > CLIP_MAX)
        n = CLIP_MAX;
    h = hash(n);
    if (!n || h == chash && (!k_out || k_out >= 5 || DosQTicks() - t_out >= 1000)) {
        note("  nichts Neues", "");
        cp_send(CP_SEND, ses, 4, 0, act, 1, 0);
        return;
    }
    cp_send(CP_SEND, ses, 4, 0, act, 2, n);
    if (h != chash) {
        k_out = 0;
        t_out = DosQTicks();
    }
    k_out++;
    chash = h;
    n_out++;
    num(t, n);
    note("Text an den Wirt, Zeichen: ", t);
}

/* Zeichen des Wirts nach csel[n] -> neues n. macOS setzt von selbst
   Gedankenstriche und runde Anfuehrungszeichen, die CP437 nicht hat */
static unsigned cp_put(unsigned n, unsigned u)
{
    const char *t = 0;
    char c;
    if (u >= 0x2010 && u <= 0x2015)
        t = "-";
    else if (u >= 0x2018 && u <= 0x201B)
        t = "'";
    else if (u >= 0x201C && u <= 0x201F)
        t = "\"";
    else if (u == 0x2022)
        t = "*";
    else if (u == 0x2026)
        t = "...";
    else if (u == 0x20AC)
        t = "EUR";
    else if (u == 0xA0 || u >= 0x2000 && u <= 0x200A || u == 0x202F)
        t = " ";
    else if (u == 0x200B || u == 0x200D || u == 0xFEFF || u >= 0xFE00 && u <= 0xFE0F)
        return n;                       /* unsichtbar                     */
    if (!t) {
        c = uni_437(u);
        CB[n++] = c;
        return n;
    }
    while (*t)
        CB[n++] = *t++;
    return n;
}

/* Text des Wirts: steht vorn in der Ablage, UTF-8. Gelesen wird in Stuecken,
   ein Zeichen kann ueber die Grenze gehen */
static int cp_body(unsigned h, unsigned long left, unsigned have);
static unsigned char b[260];
static int cp_take(unsigned h)
{
    unsigned long left;
    unsigned have;
    int r;
    if ((r = rget(h, b, 12)) < 0)
        return -1;
    if (r < 12 || b[0] < 2 || !b[4])
        return 0;                       /* kein Text (Bild, Datei)        */
    left = b[5] | (unsigned)b[6] << 8 | (unsigned long)(b[7] | (unsigned)b[8] << 8) << 16;
    b[0] = b[9];
    b[1] = b[10];
    b[2] = b[11];
    have = 3;
    if (left <= 3)
        have = (unsigned)left;
    return cp_body(h, left - have, have);
}

/* have Byte stehen schon in b, left kommen noch */
static int cp_body(unsigned h, unsigned long left, unsigned have)
{
    const unsigned char *p, *e;
    unsigned n = 0, u, last = 0;
    char t[8];
    int r;
    for (;;) {
        e = b + have;
        p = b;
        while (p < e && n < CLIP_MAX - 3) {
            if (left && e - p < 4)
                break;                  /* vielleicht ein halbes Zeichen  */
            u = utf_get(&p, e);
            if (!u) {
                left = 0;
                p = e;
                break;
            }
            if (u == '\n' && last != '\r')
                CB[n++] = '\r';
            n = cp_put(n, u);
            last = u;
        }
        have = 0;
        while (p < e)
            b[have++] = *p++;
        if (!left || n >= CLIP_MAX - 3)
            break;
        u = left > 256 ? 256 : (unsigned)left;
        if ((r = rget(h, b + have, u)) < 0)
            return -1;
        if (!r)
            break;
        have += r;
        left -= r;
    }
    if (n && clip_en && o_clip) {
        DosClipPut(csel, 0, n);
        chash = hash(n);
        k_out = 0;
        show("Zwischenablage vom Wirt", "");
        num(t, n);
        note("Text vom Wirt, Zeichen: ", t);
    }
    return 0;
}

/* ---- Aufloesung --------------------------------------------------------- */
static struct vmt_fit want;             /* Wunsch des Wirts, w = 0: keiner */
static unsigned sentpid;                /* diese Oberflaeche kennt ihn    */
static struct fapi_queue q;

static int svga(struct vmt_fit *f)
{
    static struct fapi_devioctl d;
    unsigned r;
    scopy(d.name, "VMSVGA.SYS", sizeof(d.name));
    d.fn = VMSVGA_FIT;
    d.len = sizeof(*f);
    d.buf = (unsigned short)f;
    r = DosDevIOCtl(&d);
    return FAPI_FAILED(r) ? -1 : 0;
}

/* laeuft eine Oberflaeche, die den Wunsch noch nicht kennt? */
static void fit(void)
{
    if (!want.w)
        return;
    q.hq = 0;
    if (DosOpenQueue(&q, GN_QUEUE)) {
        sentpid = 0;
        return;
    }
    if (q.pid != sentpid && !svga(&want)) {
        q.request = GQ_DISPLAY;
        q.len = 0;
        q.prty = 0;
        q.data = (unsigned long)want.h << 16 | want.w;
        if (!DosWriteQueue(&q))
            sentpid = q.pid;
    }
    DosCloseQueue(&q);
}

/* ---- Adressen und Namen an den Wirt -------------------------------------- */
#define GI_NAME     '1'                 /* SetGuestInfo: Rechnername      */
#define GI_OSFULL   '5'
#define GI_OS       '6'
static struct fapi_netif ni;
static unsigned long isum;              /* zuletzt gemeldeter Stand       */
static unsigned char inew = 1;          /* 1 = alles neu melden           */
static unsigned xn, xw;                 /* XDR: Laenge; 1 = schreiben     */

static void xput(const void *p, unsigned n)
{
    if (xw)
        wput(rh, p, n);
    xn += n;
}
static void xlong(unsigned v)           /* XDR: 32 Bit, hoechstes zuerst  */
{
    static unsigned char b[4];
    b[2] = (unsigned char)(v >> 8);
    b[3] = (unsigned char)v;
    xput(b, 4);
}
static void xbytes(const void *p, unsigned n)   /* Laenge, Bytes, Rand 4  */
{
    static const unsigned char z[4];
    xlong(n);
    xput(p, n);
    xput(z, (0 - n) & 3);
}
static int netif(unsigned i)
{
    ni.ifc = i;
    return DosNet(NET_IFINFO, &ni, sizeof(ni)) == 0;
}

/* Karten und Adressen als NicInfoV3 (nicinfo.x der open-vm-tools) */
static void nics(unsigned cnt)
{
    static const char hx[] = "0123456789abcdef";
    static char mac[18];
    unsigned i, k, four;
    char *p;
    xn = 0;
    xput("SetGuestInfo  10 ", 17);
    xlong(3);                           /* Fassung 3, Zeiger besetzt      */
    xlong(1);
    xlong(cnt);
    for (i = 0; i < cnt; i++) {
        if (!netif(i))
            ni.naddr = 0;
        p = mac;
        for (k = 0; k < 6; k++) {
            *p++ = hx[ni.mac[k] >> 4];
            *p++ = hx[ni.mac[k] & 15];
            *p++ = ':';
        }
        xbytes(mac, 17);
        if (ni.naddr > NET_MAXADDR)
            ni.naddr = NET_MAXADDR;
        xlong(ni.naddr);
        for (k = 0; k < ni.naddr; k++) {
            four = net_is4(ni.addr[k].a);
            xlong(four ? 1 : 2);
            xbytes(ni.addr[k].a + (four ? 12 : 0), four ? 4 : 16);
            xlong(four ? ni.addr[k].plen - 96 : ni.addr[k].plen);
            xlong(1);                   /* Herkunft                       */
            xlong(ni.addr[k].kind == NA_DHCP ? 4 : ni.addr[k].kind == NA_STATIC ? 2 : 5);
            xlong(1);                   /* Zustand: gilt                  */
            xlong(1);
        }
        for (k = 0; k < 4; k++)         /* DNS, WINS, DHCP je Karte: ohne */
            xlong(0);
    }
    for (k = 0; k < 5; k++)             /* Wege, DNS, WINS, DHCP: ohne    */
        xlong(0);
}

static void ginfo(char art, const char *s)
{
    if (!s[0])
        return;
    scopy(cmd, "SetGuestInfo  1 ", sizeof(cmd));
    cmd[14] = art;
    scat(cmd, s, sizeof(cmd));
    rpc(cmd);
}

/* alle paar Sekunden: hat sich etwas geaendert? */
static void info(void)
{
    static char name[68], ip[48];
    unsigned long s = 5381;
    unsigned i, k, n;
    const unsigned char *p;

    if (inew) {
        ginfo(GI_OSFULL, "AT-DOS " ATDOS_VER);
        ginfo(GI_OS, "dos");
    }
    name[0] = ip[0] = 0;
    for (n = 0; n < 4 && netif(n); n++) {
        if (ni.naddr > NET_MAXADDR)
            ni.naddr = NET_MAXADDR;
        if (!n) {
            scopy(name, ni.host, sizeof(name));
            if (name[0] && ni.domain[0]) {
                scat(name, ".", sizeof(name));
                scat(name, ni.domain, sizeof(name));
            }
        }
        for (k = 0; k < ni.naddr; k++)
            if (!ip[0] && net_is4(ni.addr[k].a))
                net_ntop(ni.addr[k].a, ip);
        p = (const unsigned char *)ni.addr;
        for (i = 0; i < ni.naddr * sizeof(ni.addr[0]); i++)
            s = (s << 5) + s + p[i];
        s = (s << 5) + s + ni.naddr;
    }
    for (i = 0; name[i]; i++)
        s = (s << 5) + s + (unsigned char)name[i];
    if (!inew && s == isum)
        return;
    inew = 0;
    isum = s;
    if (!n)
        return;                         /* kein Netz geladen              */
    ginfo(GI_NAME, name);
    show("Wirt: ", "SetGuestInfo  10 (Netzkarten)");
    if (!kopen(VMT_P_RPCI, &rh)) {
        xw = 0;
        nics(n);
        wbegin(rh, xn);
        xw = 1;
        nics(n);
        rpc_end();
        if (!msg[0])                    /* keine Antwort: noch einmal     */
            inew = 1;
    } else
        inew = 1;
    if (ip[0]) {
        scopy(cmd, "info-set guestinfo.ip ", sizeof(cmd));
        scat(cmd, ip, sizeof(cmd));
        rpc(cmd);
    }
}

/* ---- Befehle des Wirts -------------------------------------------------- */
static void answer(const char *a)
{
    scopy(cur->re, a, sizeof(cur->re));
}

static void setopt(const char *s)
{
    if (pre(s, "copypaste ")) {
        clip_en = s[10] != '0';         /* neuere Fassungen melden auch 2 */
        cp_new = clip_en;
        a_opt[0] = s[10];
        note("Set_Option copypaste ", a_opt);
    } else if (pre(s, "broadcastIP 1"))
        inew = 1;
}

/* Zwischenablage anbieten: nach der Anmeldung und nach jedem Einschalten.
   Reihenfolge und Wortlaut wie die open-vm-tools, die Frage nach der Fassung
   ohne Leerzeichen am Ende. Ziehen koennen wir nicht, gemeldet wird es dort
   aber immer vor der Ablage */
static void cp_offer(void)
{
    unsigned v = 1;
    const char *p = rep;
    cp_new = 0;
    if (!o_clip)
        return;
    rpc("tools.capability.dnd_version 4");
    rpc("vmx.capability.dnd_version");
    scopy(a_dnd, msg, sizeof(a_dnd));
    if (rpc("tools.capability.copypaste_version 4")) {
        scopy(a_set, msg, sizeof(a_set));
        if (rpc("vmx.capability.copypaste_version"))
            v = getnum(&p);
        scopy(a_vmx, msg, sizeof(a_vmx));
    } else
        scopy(a_set, msg, sizeof(a_set));
    cp_pong = 0;
    cp_ping = cp_sec = 0;
    cp_mode = v >= 4 ? 4 : 1;
    if (v == 3)                         /* koennen wir nicht              */
        rpc("tools.capability.copypaste_version 1");
    note(cp_mode == 4 ? "angeboten, Fassung 4" : "angeboten, Fassung 1", "");
    if (cp_mode == 4) {
        cp_ping++;
        cp_send(CP_PING, 0, 4, 0, CP_CAPS, 0, 0);
    }
}

/* jede Sekunde: Schweigt der Wirt auf das Ping (die open-vm-tools tauschen
   nichts, bevor er antwortet), noch fuenfmal fragen, dann die alte Art */
static void cp_wait(void)
{
    if (cp_mode != 4 || cp_pong || !clip_en || ++cp_sec < 4)
        return;
    cp_sec = 0;
    if (cp_ping < 6) {
        cp_ping++;
        cp_send(CP_PING, 0, 4, 0, CP_CAPS, 0, 0);
        return;
    }
    rpc("tools.capability.copypaste_version 1");
    cp_mode = 1;
    note("keine Antwort auf Ping, weiter mit Fassung 1", "");
}

/* Fassung 1, alle 100 ms: kommt die Maus in die VM, den Text des Wirts holen,
   geht sie hinaus, den eigenen hinterlegen. Der Wirt braucht nach dem
   Wechsel einen Moment, daher mehrere Versuche (wie die open-vm-tools) */
static unsigned long alt(unsigned c, unsigned long v)
{
    l1 = v;
    return ioc(VMT_ALT, c, &l1, 4) ? 0xFFFFFFFFUL : l1;
}
static void cp_old(void)
{
    static unsigned char in, tries;
    unsigned char now;
    unsigned long l;
    unsigned n;
    char t[8];
    if (cp_mode != 1 || !clip_en || !o_clip)
        return;
    l = alt(4, 0);
    now = (int)(unsigned)(l >> 16) != -100;
    if (now && !in) {
        tries = 9;
        note("Maus kommt in die VM", "");
    }
    if (!now && in) {
        n = DosClipGet(csel, 0, CLIP_MAX);
        if (FAPI_FAILED(n))
            n = 0;
        if (n > CLIP_MAX)
            n = CLIP_MAX;
        l = hash(n);
        if (!n || l == chash)
            alt(8, 0);
        else {
            altn = cp_text(0xFFFF, n) - 1;
            alt(8, altn);
            wn = 0;
            cp_text(ALT, n);
            wflush(ALT);
            chash = l;
            n_out++;
            num(t, n);
            note("Text hinterlegt, Zeichen: ", t);
        }
    }
    in = now;
    if (!now || !tries || --tries >= 6)
        return;
    l = alt(6, 0);
    if (l > 0xFFFFUL)                   /* -1: noch nichts                */
        return;
    tries = 0;
    n_alt++;
    if (l)
        cp_body(ALT, l, 0);
    else
        note("Wirt hat keinen Text", "");
}

/* VMTOOLS.LOG, eine Bildschirmseite */
static char lb[1600];
static void lnum(const char *a, unsigned v)
{
    char t[8];
    scat(lb, a, sizeof(lb));
    num(t, v);
    scat(lb, t, sizeof(lb));
}
static void lstr(const char *a, const char *s)
{
    scat(lb, a, sizeof(lb));
    scat(lb, s[0] ? s : "-", sizeof(lb));
}
static void logfile(void)
{
    unsigned h, i;
    if (!lchg)
        return;
    lchg = 0;
    lb[0] = 0;
    scat(lb, "VMTOOLS " ATDOS_VER " Build " ATDOS_BUILD, sizeof(lb));
    lstr("\r\nSet_Option copypaste: ", a_opt);
    lnum("  Fassung: ", cp_mode);
    lstr("\r\ncopypaste_version 4: ", a_set);
    lstr("  vmx: ", a_vmx);
    lstr("  dnd: ", a_dnd);
    lnum("\r\nPing: ", cp_ping);
    lnum("  Antwort: ", cp_pong);
    lnum("  Faehigkeiten: ", (unsigned)hcaps);
    lstr("  letztes Paket: ", a_snd);
    lnum("\r\nvom Wirt: Anfragen ", n_req);
    lnum(", Texte ", n_recv);
    lnum(", anderes ", n_oth);
    lnum(", Fassung 1 ", n_alt);
    lnum("; an den Wirt ", n_out);
    scat(lb, "\r\nKopf:", sizeof(lb));
    for (i = 0; i < CP_HDR / 4; i++)
        lnum(" ", hh[i]);
    scat(lb, "\r\n", sizeof(lb));
    for (i = evn > NEV ? evn - NEV : 0; i < evn; i++) {
        scat(lb, ev[i % NEV], sizeof(lb));
        scat(lb, "\r\n", sizeof(lb));
    }
    h = DosCreate(logp);
    if (FAPI_FAILED(h))
        return;
    DosWrite(h, lb, slen(lb));
    DosClose(h);
}

static void caps(void)
{
    if (cur == &tc[0]) {
        if (o_power) {
            rpc("tools.capability.statechange ");
            rpc("tools.capability.softpowerop_retry ");
        }
        /* 7FFFFFFFh = nicht von VMware verwaltet, Art 4 = freie Fassung */
        if (!rpc("tools.set.versiontype 2147483647 4"))
            rpc("tools.set.version 2147483647");
        inew = 1;
        return;
    }
    if (o_res) {
        rpc("tools.capability.resolution_server toolbox-dnd 1");
        rpc("tools.capability.display_topology_set 2");
        rpc("tools.capability.display_global_offset 1");
        rpc("tools.capability.resolution_set 1");
    }
    cp_offer();
}

static void state(unsigned n, unsigned dn)
{
    if (!o_power) {
        answer("ERROR Unknown Command");
        return;
    }
    stch = (unsigned char)n;
    down = (unsigned char)dn;
    answer("OK ");
}

static void command(void)
{
    const char *s;
    unsigned w, h;
    show(cur->app, "");
    show(" fragt: ", msg);
    if (same(msg, "reset")) {
        scopy(cur->re, "OK ATR ", sizeof(cur->re));
        scat(cur->re, cur->app, sizeof(cur->re));
        cur->ready = 2;
    } else if (pre(msg, "ping")) {
        answer("OK ");
    } else if (pre(msg, "Capabilities_Register")) {
        answer("OK ");
        cur->cfg = 1;
    } else if (pre(msg, "Set_Option ")) {
        setopt(msg + 11);
        answer("OK ");
    } else if (cur == &tc[0] && pre(msg, "OS_Halt")) {
        state(1, 1);
    } else if (cur == &tc[0] && pre(msg, "OS_Reboot")) {
        state(2, 2);
    } else if (cur == &tc[0] && pre(msg, "OS_PowerOn")) {
        state(3, 0);
    } else if (cur == &tc[0] && pre(msg, "OS_Resume")) {
        state(4, 0);
    } else if (cur == &tc[0] && pre(msg, "OS_Suspend")) {
        state(5, 0);
    } else if (cur == &tc[0] && pre(msg, "Time_Synchronize")) {
        answer("OK ");
        clock();
    } else if (cur == &tc[1] && o_res &&
               (pre(msg, "Resolution_Set ") || pre(msg, "DisplayTopology_Set "))) {
        s = msg + 15;
        if (msg[0] == 'D') {            /* Zahl , x y w h , ...: der erste */
            s = msg + 20;
            getnum(&s);
            getnum(&s);
            getnum(&s);
        }
        w = getnum(&s);
        h = getnum(&s);
        if (w && h) {
            if (want.w != w || want.h != h)
                sentpid = 0;
            want.w = w;
            want.h = h;
            answer("OK ");
        } else
            answer("ERROR Invalid arguments");
    } else
        answer("ERROR Unknown Command");
}

/* Antwort abgeben, naechsten Befehl holen -> 1 = es war einer da */
static int poll(void)
{
    static unsigned char tail[CP_HDR + 4];
    struct tc *c = cur;
    long l;
    int n, i;
    if (!c->open) {
        if (kopen(VMT_P_TCLO, &c->h))
            return 0;
        c->open = 1;
        c->ready = c->cfg = 0;
        c->re[0] = 0;
    }
    n = slen(c->re);
    wbegin(c->h, n);
    wput(c->h, c->re, n);
    wflush(c->h);
    if (wbad)
        goto bad;
    c->re[0] = 0;
    if (c->ready == 2) {                /* erste Antwort ist angekommen   */
        c->ready = 1;
        scopy(cmd, "vmx.capability.unified_loop ", sizeof(cmd));
        scat(cmd, c->app, sizeof(cmd));
        rpc(cmd);
        clock();
    }
    if (c->cfg) {
        c->cfg = 0;
        caps();
    }
    if (cp_new && c == &tc[1])
        cp_offer();
    if (stch && c == &tc[0]) {          /* erst jetzt ist die Antwort weg */
        scopy(cmd, "tools.os.statechange.status 1 ", sizeof(cmd));
        num(cmd + slen(cmd), stch);
        if (stch == 4)
            clock();
        stch = 0;
        rpc(cmd);
    }
    if (down && c == &tc[0]) {
        i = down;
        down = 0;
        DosShutdown(i == 2);
    }
    if ((l = rnext(c->h)) < 0)
        goto bad;
    if (!l)
        return 0;
    /* Pakete der Zwischenablage sind bis 64 KB gross: erst den Anfang */
    if ((n = rget(c->h, msg, CP_TAGLEN)) < 0)
        goto bad;
    msg[n] = 0;
    if (n == CP_TAGLEN && pre(msg, cp_tag)) {
        if ((n = rget(c->h, tail, CP_HDR)) < 0)
            goto bad;
        for (i = 0; i < CP_HDR; i++)
            ((unsigned char *)hd)[i] = tail[i];
        answer("OK ");
        i = n == CP_HDR ? (int)hd[0] : 0;
        num(cmd, i);
        show("Zwischenablage, Befehl des Wirts: ", cmd);
        scat(cmd, ", Sitzung ", sizeof(cmd));
        num(cmd + slen(cmd), (unsigned)hd[3]);
        note("Paket vom Wirt, Befehl ", cmd);
        cp_pong = 1;
        if (cp_mode == 1)               /* doch noch: zurueck zu Fassung 4 */
            cp_new = 1;
        if (i == CP_PONG)
            hcaps = hd[7];
        if (i == CP_REQUEST)
            n_req++;
        else if (i == CP_RECV)
            n_recv++;
        else
            n_oth++;
        for (n = 0; n < CP_HDR / 4; n++)
            hh[n] = (unsigned)hd[n];
        if (i == CP_RECV && !hd[12] && hd[13]) {
            if (cp_take(c->h))
                goto bad;
            i = 0;
        }
        if (rdone(c->h))
            goto bad;
        if (i == CP_REQUEST && clip_en && o_clip)
            cp_give(hd[3], hd[8]);
        else if (i == CP_PING)
            cp_send(CP_PONG, hd[3], 4, 0, CP_CAPS, 0, 0);
        return 1;
    }
    if (n == CP_TAGLEN && l > CP_TAGLEN) {
        i = rget(c->h, msg + n, l - n > TCMAX - CP_TAGLEN ? TCMAX - CP_TAGLEN
                                                          : (unsigned)(l - n));
        if (i < 0)
            goto bad;
        msg[n + i] = 0;
    }
    if (rdone(c->h))
        goto bad;
    if (pre(msg, "dnd.transport")) {    /* Ziehen: annehmen, nichts tun   */
        answer("OK ");
        return 1;
    }
    command();
    return 1;
bad:                                    /* Schnappschuss oder Kanal weg: von
                                           vorn, der Wirt schickt "reset"  */
    ioc(VMT_CLOSE, c->h, 0, 0);
    c->open = 0;
    clock();
    return 0;
}

void main(void)
{
    static char args[FAPI_ARGLEN], w[16];
    unsigned last, now, tick = 0, sec = 0, net = 0, busy;
    char *p;

    logp[0] = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", args, sizeof(args))) && args[1] == ':')
        logp[0] = args[0];
    logp[1] = 0;
    scat(logp, ":\\DOS\\SYSTEM\\VMTOOLS.LOG", sizeof(logp));
    DosGetArgs(args);
    for (p = skip(args); *p; p = skip(p)) {
        p = word(p, w, sizeof(w));
        if (same(w, "/NOTIME")) o_time = 0;
        else if (same(w, "/NOPOWER")) o_power = 0;
        else if (same(w, "/NOCLIP")) o_clip = 0;
        else if (same(w, "/NORES")) o_res = 0;
        else if (same(w, "/NOINFO")) o_info = 0;
        else if (same(w, "/V")) verb = 1;
        else if (same(w, "/S")) {
            now = DosOpen(logp);
            if (FAPI_FAILED(now)) {
                puts("VMTOOLS: noch kein Protokoll, der Dienst l\x84uft nicht.\r\n");
                DosExit(1);
            }
            while ((last = DosRead(now, lb, sizeof(lb) - 1)) != 0 && !FAPI_FAILED(last)) {
                lb[last] = 0;
                puts(lb);
            }
            DosExit(0);
        }
        else {
            puts("VMTOOLS [/NOTIME] [/NOPOWER] [/NOCLIP] [/NORES] [/NOINFO] [/V] [/S]\r\n"
                 "Werkzeuge f\x81r VMware: Uhr, Herunterfahren, Zwischenablage,\r\n"
                 "Aufl\x94sung nach dem Fenster. Start: RUN=VMTOOLS.EXE in der CONFIG.SYS.\r\n");
            DosExit(2);
        }
    }
    if (ioc(VMT_TIME, 0, &vt, sizeof(vt)) && ioc(VMT_TIMESET, 0, 0, 0)) {
        puts("VMTOOLS: VMTOOLS.SYS fehlt, oder dies ist keine VM von VMware.\r\n");
        DosExit(1);
    }
    csel = DosAllocSeg(CLIP_MAX);
    if (FAPI_FAILED(csel))
        o_clip = 0;
    want.w = want.h = 0;
    if (o_res && svga(&want))           /* ohne VMSVGA.SYS nicht anbieten */
        o_res = 0;
    zone();
    clock();
    puts("VMTOOLS: Werkzeuge f\x81r VMware laufen.\r\n");
    last = (unsigned)DosQTicks();
    for (;;) {
        cur = &tc[0];
        busy = poll();
        if (o_clip || o_res) {
            cur = &tc[1];
            busy |= poll();
        }
        if (busy)
            continue;
        cp_old();
        DosSleep(100);
        now = (unsigned)DosQTicks();
        if (now - last >= 100) {        /* jede Sekunde                   */
            last = now;
            cp_wait();
            if (++tick >= 2) {
                tick = 0;
                logfile();
                fit();
            }
            if (o_info && ++net >= 5) {
                net = 0;
                info();
            }
            if (++sec >= 60) {
                sec = 0;
                clock();
            }
        }
    }
}
