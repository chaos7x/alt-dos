/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SMBCLI.EXE - Dateien auf Windows-/Samba-Freigaben (SMB2), Bedienung
 * angelehnt an smbclient, eigener Code nach [MS-SMB2], [MS-NLMP] und
 * RFC 4178 (SPNEGO), nur gelesen:
 *   SMBCLI \\Rechner\Freigabe [-U Benutzer[%Kennwort]] [-W Domaene]
 *          [-k] [-c "Befehl; Befehl"] [-p Port] [-4|-6] [-m SMB2]
 *
 * -m SMB2 bietet nur SMB 2.0.2/2.1 an: dann wird nur signiert, wenn der
 * Server es verlangt (SMB 3 signiert immer) - fuer den 286, wo die
 * Signatur je Nachricht den Durchsatz bestimmt.
 * Befehle: dir/ls [Muster], cd [Verz|..|\], pwd, get Datei [lokal],
 * put lokal [Datei], del Datei, md Verz, rd Verz, lcd [Verz], help, quit.
 * Dialekte SMB 2.0.2 und 2.1, Anmeldung NTLMv2 in SPNEGO (ohne Kennwort:
 * Gast) oder mit -k Kerberos (Ticket von KINIT, krb5.c), signiert mit HMAC-SHA256, wenn der Server es verlangt. Namen in
 * CP437 <-> UTF-16. Dateien bis 4 GB, Stuecke zu 16 KB.
 * ERRORLEVEL: 0 ok, 1 ein Befehl scheiterte, 2 Aufruf, 4 Netz/Anmeldung.
 */
#include "fapi.h"
#include "util.h"
#define NET_RESOLVE_FN
#include "net.h"
#include "crypto.h"
#include "smb3c.h"
#include "pki.h"                        /* SHA-512 (SMB 3.1.1)           */
#include "tls.h"                        /* tls_random (rnd.c)            */
#include "arcutil.h"
#ifndef FAPI32
#include "krb5.h"
#endif
#include "tz.h"

#ifdef FAPI32                           /* 7.x: der Kernel wartet 30 s     */
#define TMO     (srv ? 15000u : 30000u)
#define CHUNK   UFS_DATA
#else
#define TMO     30000u
#define CHUNK   16384u
#endif
#include "../include/ifsmod.h"

static char args[FAPI_ARGLEN], line[300], host[128], share[128], user[64], pass[64];
static char dom[64], rdir[FAPI_PATHLEN], a1[FAPI_PATHLEN], a2[FAPI_PATHLEN], ts[64];
static char cmds[FAPI_ARGLEN];
static struct fapi_socket so;
static struct fapi_sockio io;
static unsigned char ad[16];
static unsigned sock = 0xFFFF, port = 445, failed, havepass, kerb;
static unsigned smb2only;               /* -m SMB2: nur 2.0.2/2.1 (286)  */
static const char *kmsg;                 /* Meldung der Kerberos-Anmeldung */
/* Vor tx/rx je 52 Byte Platz fuer den TRANSFORM_HEADER (SMB 3) */
#define TXSZ    (64 + 128 + CHUNK + 4)
#define RXSZ    (64 + 64 + CHUNK + 8)
static u8 txb[48 + TXSZ], rxb[52 + RXSZ];
#define tx      (txb + 48)
#define rx      (rxb + 52)
static unsigned rxn;                    /* Laenge der Antwort (ohne NetBIOS) */
static u8 skey[16];
static unsigned signing, dialect;
static unsigned recon;                  /* UFSI_RECON fuer die naechste Antwort */
/* SMB 3: Schluessel aus skey (Signatur, an den Server, vom Server),
   cipher wie [MS-SMB2]: 0 keins, 1/2 AES-128-CCM/-GCM, 3/4 AES-256-CCM/
   -GCM; salg Signatur 1 AES-CMAC, 2 AES-GMAC; encr = verschluesseln;
   fsk = ganzer Sitzungsschluessel (Kerberos AES256: 32 Byte, fuer AES-256) */
static u8 sgk[16], enk[32], dek[32], pih[64], npre[8], fsk[32];
static unsigned cipher, encr, salg, fskl;
#define C_GCM   (cipher == 2 || cipher == 4)
#define C_KL    (cipher >= 3 ? 32 : 16)
static u32 nctr;
static u8 cgd[16], vneg[24];            /* ClientGuid; Antwort NEGOTIATE:
                                           Faehigkeiten, ServerGuid,
                                           SecurityMode, Dialekt       */
static struct gcm gc;
static u32 msgid;
static u8 sess[8], tree[4];
static u16 ub[300];                     /* UTF-16                        */
static char pwf[FAPI_PATHLEN];          /* -P: Kennwortdatei (NET USE)    */
static unsigned srv;                    /* --serve: Laufwerk + 1          */
static unsigned lost;                   /* Dienst: Verbindung verloren    */
#define FAR8 /* nah */
#ifdef FAPI32
#include <i86.h>
#else
#define MK_FP(s, o) ((void __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))
#endif

extern const unsigned short cp437u[128];         /* utf.c                     */

/* ---- Ausgabe ------------------------------------------------------ */
static void out(const char *s) { DosWrite(STDOUT, s, slen(s)); }
static void con(const char *s, unsigned n) { VioWrtTTY(s, n); }

static char *ldec(unsigned long v, char *p)    /* -> Ende (ohne Division) */
{
    static const unsigned long p10[10] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned i, d, any = 0;
    for (i = 0; i < 10; i++) {
        for (d = 0; v >= p10[i]; d++)
            v -= p10[i];
        if (d || any || i == 9) {
            *p++ = (char)('0' + d);
            any = 1;
        }
    }
    *p = 0;
    return p;
}

/* n Byte zwischen Segmenten kopieren */
#ifdef FAPI32
#define TOF(seg, off, p, n)     cr_cpy(MK_FP(seg, off), (p), (n))
#define FROMF(p, seg, off, n)   cr_cpy((p), MK_FP(seg, off), (n))
#else
static void fcpy(unsigned ds, unsigned d, unsigned ss, unsigned s, unsigned n);
#pragma aux fcpy =          \
    "push ds"               \
    "mov  ds, dx"           \
    "cld"                   \
    "shr  cx, 1"            \
    "rep  movsw"            \
    "adc  cx, cx"           \
    "rep  movsb"            \
    "pop  ds"               \
    __parm [__es] [__di] [__dx] [__si] [__cx] __modify [__cx __si __di];
unsigned mydsr(void);
#pragma aux mydsr = "mov ax, ds" __value [__ax] __modify [];
#define TOF(seg, off, p, n)     fcpy(seg, off, mydsr(), (unsigned)(p), n)
#define FROMF(p, seg, off, n)   fcpy(mydsr(), (unsigned)(p), seg, off, n)
#endif

static void put16(u8 *p, unsigned v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void put32(u8 *p, u32 v) { put16(p, (unsigned)v); put16(p + 2, (unsigned)(v >> 16)); }
static unsigned get16(const u8 *p) { return p[0] | (unsigned)p[1] << 8; }
static u32 get32(const u8 *p) { return get16(p) | (u32)get16(p + 2) << 16; }

/* CP437 -> UTF-16 (ub), -> Zahl der Zeichen */
static unsigned to16(const char *s, u16 *d, unsigned max)
{
    unsigned n = 0;
    u8 c;
    while ((c = (u8)*s++) != 0 && n < max)
        d[n++] = c < 0x80 ? c : cp437u[c - 0x80];
    return n;
}

char uni_437(unsigned u);               /* utf.c                          */
static char from16(unsigned u)
{
    char c = uni_437(u);
    return c == '?' && u != '?' ? '_' : c;      /* in Namen kein Platzhalter */
}

/* ---- Eingabe (wie FTP) --------------------------------------------- */
static char ib[512];
static unsigned ipos, ilen, ieof;

static int in_byte(void)
{
    if (ipos >= ilen) {
        unsigned r = DosRead(STDIN, ib, sizeof(ib));
        if (r == 0 || FAPI_FAILED(r))
            return -1;
        ilen = r;
        ipos = 0;
    }
    return (unsigned char)ib[ipos++];
}

static int get_line(const char *pr, char *b, unsigned max, int echo)
{
    unsigned n = 0, c;
    int k;
    if (pr)
        out(pr);
    if (DosQHandType(STDIN) != HT_CONSOLE) {
        if (ieof)
            return -1;
        while ((k = in_byte()) >= 0 && k != '\n')
            if (k != '\r' && n < max - 1)
                b[n++] = (char)k;
        b[n] = 0;
        if (k < 0) {
            ieof = 1;
            if (!n)
                return -1;
        }
        if (echo)
            out(b);
        out("\r\n");
        return 0;
    }
    for (;;) {
        c = KbdCharIn();
        if ((c & 0xFF) == '\r') {
            b[n] = 0;
            con("\r\n", 2);
            return 0;
        }
        if ((c & 0xFF) == '\b') {
            if (n) {
                n--;
                if (echo)
                    con("\b \b", 3);
            }
        } else if (!KEY_EXT(c & 0xFF, c >> 8) && (c & 0xFF) >= ' ' && n < max - 1) {
            b[n++] = (char)c;
            if (echo)
                con(b + n - 1, 1);
        }
    }
}

/* ---- Netz ------------------------------------------------------------ */
static unsigned sio(unsigned fn, void *b, unsigned len)
{
    io.h = sock;
    io.buf = (unsigned)b;
    io.len = len;
    io.flags = 0;
    io.timeout = TMO;
    return DosNet(fn, &io, sizeof(io));
}

static int sget(u8 *d, unsigned n)
{
    unsigned r;
    while (n) {
        r = sio(NET_RECV, d, n);
        if (r == 0 || FAPI_FAILED(r))
            return 1;
        d += r;
        n -= r;
    }
    return 0;
}

static int sput(const u8 *d, unsigned n)
{
    unsigned r;
    while (n) {
        r = sio(NET_SEND, (void *)d, n);
        if (r == 0 || FAPI_FAILED(r))
            return 1;
        d += r;
        n -= r;
    }
    return 0;
}

/* ---- SMB2 ------------------------------------------------------------ */
#define S_OK            0x00000000UL
#define S_PENDING       0x00000103UL
#define S_MORE          0xC0000016UL
#define S_NOMORE        0x80000006UL
#define S_EOF           0xC0000011UL
#define C_NEG   0
#define C_SESS  1
#define C_LOGOFF 2
#define C_TREE  3
#define C_TDIS  4
#define C_CREATE 5
#define C_CLOSE 6
#define C_READ  8
#define C_LOCK  0x0A
#define C_IOCTL 0x0B
#define C_WRITE 9
#define C_QDIR  0x0E

/* SMB 3.1.1: Vorab-Pruefsumme pih = SHA-512(pih || Nachricht) */
static void pi_add(const u8 *m, unsigned n)
{
    static struct sha512 c;
    sha512_init(&c, 0);
    sha512_add(&c, pih, 64);
    sha512_add(&c, m, n);
    sha512_end(&c, pih);
}

/* Nonce: 4 Byte Zaehler + 8 Byte Zufall je Verbindung (CCM nimmt 11) */
static void nonce(u8 *t)
{
    cr_zero(t, 16);
    put32(t, nctr++);
    cr_cpy(t + 4, npre, C_GCM ? 8 : 7);
}

/* Signatur einer Nachricht (Kopf h, n Byte, Feld 48..63 muss 0 sein) ->
   mac (16 Byte). srv = 1: Antwort des Servers (GMAC-Nonce Bit 0) */
static void mkmac(const u8 *h, unsigned n, int srv, u8 *mac)
{
    static u8 m[32];
    static struct hmac hm;
    if (dialect >= 0x0300 && salg == 2) {   /* AES-GMAC: Nachricht als AAD,
                                           Nonce = MessageId + Rolle  */
        u8 iv[12];
        cr_cpy(iv, h + 24, 8);
        cr_zero(iv + 8, 4);
        iv[8] = (u8)srv;
        gcm_key(&gc, sgk);
        gcm_seal(&gc, iv, h, n, (u8 *)h, 0, m);
    } else if (dialect >= 0x0300) {     /* AES-CMAC                      */
        aes_key(&gc.k, sgk);
        aes_cmac(&gc.k, h, n, m);
    } else {                            /* SMB 2.x: HMAC-SHA256          */
        hmac_init(&hm, skey, 16);
        hmac_add(&hm, h, n);
        hmac_end(&hm, m);
    }
    cr_cpy(mac, m, 16);
}

/* Signatur der Antwort in rx pruefen -> 1 = stimmt */
static int sig_ok(void)
{
    u8 s[16], c[16];
    unsigned i, d = 0;
    cr_cpy(s, rx + 48, 16);
    cr_zero(rx + 48, 16);
    mkmac(rx, rxn, 1, c);
    cr_cpy(rx + 48, s, 16);
    for (i = 0; i < 16; i++)
        d |= s[i] ^ c[i];
    return d == 0;
}

static unsigned cred;                   /* so viele Anfragen nimmt der
                                           Server noch an                 */
static int ra_take(u32 id, u32 st);
static int w_take(u32 id, u32 st);

/* Anfrage: Kopf in tx+4 bauen, Rumpf liegt schon ab tx+4+64 (blen Byte),
   senden -> 0, Verbindung weg 1 */
static int smb_send(unsigned cmd, unsigned blen)
{
    u8 *h = tx + 4, *o = tx;
    unsigned n = 64 + blen, i, sn = n;
    for (i = 0; i < 64; i++)
        h[i] = 0;
    h[0] = 0xFE; h[1] = 'S'; h[2] = 'M'; h[3] = 'B';
    h[4] = 64;
    if (dialect >= 0x0210)
        h[6] = 1;                       /* CreditCharge                  */
    put16(h + 12, cmd);
    put16(h + 14, 64);                  /* CreditRequest                 */
    put32(h + 24, msgid);
    msgid++;
    if (cred)
        cred--;
    put32(h + 32, 0xFEFFUL);            /* ProcessId                     */
    cr_cpy(h + 36, tree, 4);
    cr_cpy(h + 40, sess, 8);
    if (cmd == C_NEG || cmd == C_SESS)
        pi_add(h, n);
    if (encr && cmd != C_NEG && cmd != C_SESS) {
        u8 *t = h - 52;                 /* TRANSFORM_HEADER               */
        t[0] = 0xFD; t[1] = 'S'; t[2] = 'M'; t[3] = 'B';
        nonce(t + 20);
        put32(t + 36, n);
        t[40] = 0;
        t[41] = 0;
        put16(t + 42, 1);               /* verschluesselt                 */
        cr_cpy(t + 44, sess, 8);
        if (C_GCM) {
            gcm_keyl(&gc, enk, C_KL);
            gcm_seal(&gc, t + 20, t + 20, 32, h, n, t + 4);
        } else {
            aes_keyl(&gc.k, enk, C_KL);
            ccm_seal(&gc.k, t + 20, t + 20, 32, h, n, t + 4);
        }
        o = t - 4;
        sn = n + 52;
    } else if (signing && cmd != C_NEG && cmd != C_SESS) {
        h[16] |= 8;                     /* SMB2_FLAGS_SIGNED             */
        mkmac(h, n, 0, h + 48);
    }
    o[0] = 0;
    o[1] = 0;
    o[2] = (u8)(sn >> 8);
    o[3] = (u8)sn;
    if (sput(o, sn + 4)) {
        lost = 1;
        return 1;
    }
    return 0;
}

/* Antwort auf die Anfrage id nach rx holen -> NT-Status. Antworten auf
   vorausgeschickte READ und WRITE, die dazwischen kommen, nehmen ra_take
   und w_take. */
static u32 smb_recv(unsigned cmd, u32 id)
{
    unsigned wasenc;
    u32 st;
    for (;;) {                          /* (Zwischenantwort PENDING uebergehen) */
        u8 nb[4];
        unsigned long l;
        if (sget(nb, 4)) {
            lost = 1;
            return 0xFFFFFFFFUL;
        }
        l = (unsigned long)nb[1] << 16 | (unsigned)nb[2] << 8 | nb[3];
        if (l < 64 || l > RXSZ + 52UL || (l > RXSZ && !encr)) {
            while (l) {                 /* zu gross: verwerfen            */
                unsigned k = l > RXSZ ? RXSZ : (unsigned)l;
                if (sget(rx, k)) {
                    lost = 1;
                    return 0xFFFFFFFFUL;
                }
                l -= k;
            }
            return 0xFFFFFFFEUL;
        }
        if (sget(rx, 4)) {
            lost = 1;
            return 0xFFFFFFFFUL;
        }
        wasenc = 0;
        if (rx[0] == 0xFD && cipher && l > 52 + 64) {   /* verschluesselt */
            u8 *t = rx - 52;
            int bad;
            wasenc = 1;
            cr_cpy(t, rx, 4);
            if (sget(t + 4, 48) || sget(rx, (unsigned)l - 52)) {
                lost = 1;
                return 0xFFFFFFFFUL;
            }
            l -= 52;
            if (get32(t + 36) != l)
                bad = 1;
            else if (C_GCM) {
                gcm_keyl(&gc, dek, C_KL);
                bad = gcm_open(&gc, t + 20, t + 20, 32, rx, (unsigned)l, t + 4);
            } else {
                aes_keyl(&gc.k, dek, C_KL);
                bad = ccm_open(&gc.k, t + 20, t + 20, 32, rx, (unsigned)l, t + 4);
            }
            if (bad) {
                lost = 1;               /* Verbindung ist nicht mehr zu trauen */
                return 0xFFFFFFFDUL;
            }
        } else if (l > RXSZ || sget(rx + 4, (unsigned)l - 4)) {
            lost = 1;
            return 0xFFFFFFFFUL;
        }
        rxn = (unsigned)l;
        st = get32(rx + 8);
        /* nur die Antwort auf genau diese Anfrage gilt (Nummer nicht aus h
           lesen: verschluesselt steht dort Geheimtext) */
        cred += get16(rx + 14);
        if (cred > 512)
            cred = 512;
        if (get32(rx + 28) || (get32(rx + 24) != id ? get16(rx + 12) != C_READ &&
                                                      get16(rx + 12) != C_WRITE :
                                                      get16(rx + 12) != cmd)) {
            lost = 1;
            return 0xFFFFFFFDUL;
        }
        if (st == S_PENDING && (rx[16] & 2))
            continue;
        if (cmd == C_NEG || (cmd == C_SESS && st != S_OK))
            pi_add(rx, rxn);
        /* Signatur des Servers: signierte Antworten pruefen, eine
           unsignierte Erfolgsmeldung gilt als gefaelscht, ebenso Dateiende
           und Listenende (Fehler darf der Server unsigniert schicken,
           z. B. abgelaufene Sitzung) */
        if (signing && !wasenc && cmd != C_NEG && cmd != C_SESS &&
            ((rx[16] & 8) ? !sig_ok() : st < 0xC0000000UL || st == S_EOF)) {
            lost = 1;
            return 0xFFFFFFFDUL;
        }
        if (st == 0xC000035CUL || st == 0xC0000203UL || st == 0xC00000C9UL)
            lost = 1;                   /* Sitzung/Freigabe weg (Server neu) */
        if (get32(rx + 24) != id) {
            if (lost)
                return st;
            if (get16(rx + 12) == C_WRITE ? w_take(get32(rx + 24), st) :
                                            ra_take(get32(rx + 24), st))
                continue;
            lost = 1;                   /* nie gestellte Anfrage          */
            return 0xFFFFFFFDUL;
        }
        return st;
    }
}

static u32 smb(unsigned cmd, unsigned blen)
{
    return smb_send(cmd, blen) ? 0xFFFFFFFFUL : smb_recv(cmd, msgid - 1);
}

#define BODY (tx + 4 + 64)
#define RB   (rx + 64)

/* Liegen n Byte ab Offset o ganz in der Antwort? (ohne Umlauf) */
static int in_rx(unsigned o, u32 n)
{
    return o <= rxn && n <= rxn - o;
}

/* ---- Vorauslesen (6.10) ------------------------------------------------
   Liest das System eine Datei fortlaufend in vollen Auftraegen, schickt der
   Dienst nach jeder Antwort schon die naechsten READ (bis RA_N, nach und
   nach mehr). Die Antworten warten im Empfangspuffer der Verbindung, bis der
   passende Auftrag kommt; nur was ausser der Reihe eintrifft, geht in die
   Segmente ra_sg. Was aelter als RA_OLD ist, wird neu gelesen; Schreiben,
   Sperren, Umbenennen usw. verwerfen alles (ra_drop). */
#define RA_N    60                      /* ab 64 MB; ab 32 MB 12, sonst 3  */
#define RA_OLD  200                     /* 2 s                            */
#define RS_FREE 0
#define RS_SENT 1                       /* unterwegs                      */
#define RS_HERE 2                       /* liegt in ra_sg                 */
#define RS_VOID 3                       /* unterwegs, wird weggeworfen    */
static struct {
    u32      pos, id;
    unsigned len, t;
    u8       s, state;                  /* Folge                          */
} ra[RA_N];
static unsigned ra_sg[RA_N / 4];        /* je vier Stuecke                */
static unsigned ra_max;                 /* so viele werden benutzt, 0 = noch
                                           nicht entschieden              */
/* Folgen: ein Film liest Bild, Ton und Tabellen an verschiedenen Stellen
   abwechselnd, ein zweites Programm eine andere Datei */
#define RA_S    4
static struct {
    u32      end, nx;                   /* erwartete Stelle, naechste Anfrage */
    unsigned hi, run, cap, t;           /* Stelle / 4 GB; wie oft fortlaufend;
                                           so weit voraus: ein Film holt seine
                                           Daten langsam, 60 Stuecke waeren
                                           zu alt, bis sie drankommen      */
    u8       h;                         /* Handle                          */
} rs[RA_S];
static unsigned ra_c;                   /* die Folge des letzten Auftrags  */
#define RSEG(k) ra_sg[(k) >> 2]
#define ROFF(k) (((k) & 3) * CHUNK)
static u32 szl, szh;                    /* c_open: Groesse unten, oben     */
static u32 hsz[32];                     /* Groesse je Handle (Oeffnen)    */

#ifdef FAPI32
static unsigned ra_held;                /* ra_sg ist (teils) belegt       */
#endif
/* Platz fuer Stueck k -> 0 kein Speicher */
static unsigned ra_mem(unsigned k)
{
    unsigned s;
    if (!RSEG(k)) {
#ifdef FAPI32
        s = DosAllocSeg(4 * CHUNK);
        ra_held = 1;
#else
        s = DosAllocSeg(ra_max > 3 ? 0 : 3 * CHUNK);
#endif
        if (!FAPI_FAILED(s))
            RSEG(k) = s;
    }
    return RSEG(k);
}

static void ra_drops(unsigned f)        /* Folge f verwerfen              */
{
    unsigned k;
    for (k = 0; k < RA_N; k++)
        if (ra[k].s == f)
            ra[k].state = ra[k].state == RS_SENT || ra[k].state == RS_VOID ? RS_VOID : RS_FREE;
    rs[f].run = 0;
}

static void ra_drop(void)
{
    unsigned f;
    for (f = 0; f < RA_S; f++)
        ra_drops(f);
}

static void ra_reset(void)              /* neue Verbindung                */
{
    unsigned k;
    ra_drop();
    for (k = 0; k < RA_N; k++)
        ra[k].state = RS_FREE;
}

/* Antwort id (Status st) in rx ist nicht die erwartete -> 1 abgelegt */
static int ra_take(u32 id, u32 st)
{
    unsigned k, i, n;
    for (k = 0; k < RA_N; k++)
        if ((ra[k].state == RS_SENT || ra[k].state == RS_VOID) && ra[k].id == id)
            break;
    if (k == RA_N)
        return 0;
    i = ra[k].state;
    ra[k].state = RS_FREE;              /* Fehler, Ende: spaeter neu lesen */
    if (i == RS_VOID || st || get32(RB + 4) > CHUNK || !in_rx(RB[2], get32(RB + 4)))
        return 1;
    if (!ra_mem(k))
        return 1;
    n = (unsigned)get32(RB + 4);
    TOF(RSEG(k), ROFF(k), rx + RB[2], n);
    ra[k].len = n;
    ra[k].state = RS_HERE;
    return 1;
}

/* Eintrag einer Verzeichnisliste ab o -> Name nach nm (260 Byte), Laenge;
   0xFFFF = passt nicht in die Antwort. Der Name dient auf unserer Seite als
   Dateiname: was dort trennt, wird _ */
/* ---- Schreiben voraus (6.10) -------------------------------------------
   Schreibt das System eine Datei fortlaufend, nimmt der Dienst die Daten an
   und antwortet sofort. Er sammelt sie zu vollen WRITE (CHUNK) und schickt bis
   zu wb_max davon los, ohne auf die Antwort zu warten. Die Daten bleiben im
   Segment ra_sg, bis der Server sie bestaetigt hat: reisst die Verbindung,
   gehen sie nach dem Wiederverbinden noch einmal hinaus. Vor jedem anderen
   Auftrag wird alles geschrieben (w_drain), nach 1 s Ruhe auch von selbst.
   Einen Fehler des Servers merkt sich das Handle (werr) und meldet ihn beim
   naechsten WRITE, SYNC oder CLOSE. Nur fuer Dateien, in die kein anderer
   Rechner schreiben darf, und nur, solange der Server genug Platz meldet -
   "voll" erfaehrt das Programm so wie bisher sofort. */
#define WB_N    32
#define WS_HAVE 0                       /* noch nicht (neu) geschickt     */
#define WS_SENT 1
#define WS_DONE 2                       /* bestaetigt oder gescheitert    */
static struct {
    u32      pos, id;
    unsigned len;
    u8       h, state;
} wb[WB_N];
static unsigned wb_max;                 /* so viele, hoechstens WB_N      */
static unsigned wb_a, wb_n;             /* aelteste, Anzahl               */
static unsigned wdead;                  /* Verbindung beim Senden verloren */
static signed char werr[32];            /* Fehler je Handle               */
static short ierr(u32 st);

static unsigned w_ix(unsigned k)        /* k-te seit der aeltesten        */
{
    k += wb_a;
    return k >= wb_max ? k - wb_max : k;
}

/* Antwort auf Anfrage k liegt in rx */
static void w_eval(unsigned k, u32 st)
{
    short e = st ? ierr(st) : get32(RB + 4) < wb[k].len ? IFS_FULL : 0;
    if (e && !werr[wb[k].h])
        werr[wb[k].h] = (signed char)e;
    wb[k].state = WS_DONE;
}

static int w_take(u32 id, u32 st)
{
    unsigned i, k;
    for (i = 0; i < wb_n; i++) {
        k = w_ix(i);
        if (wb[k].state == WS_SENT && wb[k].id == id) {
            w_eval(k, st);
            return 1;
        }
    }
    return 0;
}

static unsigned ent_name(unsigned o, char *nm)
{
    unsigned i, n;
    char c;
    if (!in_rx(o, 64) || !in_rx(o + 64, get32(rx + o + 60)))
        return 0xFFFF;
    n = (unsigned)get32(rx + o + 60) / 2;
    for (i = 0; i < n && i < 259; i++) {
        c = from16(get16(rx + o + 64 + 2 * i));
        nm[i] = (char)(c == '\\' || c == '/' || c == ':' || (u8)c < ' ' ? '_' : c);
    }
    nm[i] = 0;
    return i;
}

/* DER-Kopf (Etikett t, Laenge n) nach d -> Laenge des Kopfes */
static unsigned dh(u8 *d, unsigned t, unsigned n)
{
    d[0] = (u8)t;
    if (n < 128) {
        d[1] = (u8)n;
        return 2;
    }
    if (n < 256) {
        d[1] = 0x81;
        d[2] = (u8)n;
        return 3;
    }
    d[1] = 0x82;
    d[2] = (u8)(n >> 8);
    d[3] = (u8)n;
    return 4;
}

static unsigned dl(unsigned n) { return n < 128 ? 2 : n < 256 ? 3 : 4; }

static const u8 oid_spnego[] = { 0x06, 0x06, 0x2B, 0x06, 0x01, 0x05, 0x05, 0x02 };
static const u8 oid_ntlm[] = { 0x06, 0x0A, 0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x02, 0x0A };

static const u8 oid_krb5[] = { 0x06, 0x09, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x12, 0x01, 0x02, 0x02 };

/* Token t (tl Byte, NTLM oder Kerberos) in SPNEGO nach d -> Laenge */
static unsigned spnego2(u8 *d, const u8 *t, unsigned tl, int first, const u8 *mo, unsigned lm)
{
    unsigned l4 = dl(tl) + tl, la2 = dl(l4) + l4, p = 0;
    if (first) {                        /* NegTokenInit                  */
        unsigned l30a = dl(lm) + lm, la0 = dl(l30a) + l30a;
        unsigned l30 = la0 + la2, la0o = dl(dl(l30) + l30) + dl(l30) + l30;
        unsigned tot = sizeof(oid_spnego) + la0o;
        p += dh(d + p, 0x60, tot);
        cr_cpy(d + p, oid_spnego, sizeof(oid_spnego)); p += sizeof(oid_spnego);
        p += dh(d + p, 0xA0, dl(l30) + l30);
        p += dh(d + p, 0x30, l30);
        p += dh(d + p, 0xA0, l30a);
        p += dh(d + p, 0x30, lm);
        cr_cpy(d + p, mo, lm); p += lm;
    } else {                            /* NegTokenResp                  */
        unsigned l30 = la2;
        p += dh(d + p, 0xA1, dl(l30) + l30);
        p += dh(d + p, 0x30, l30);
    }
    p += dh(d + p, 0xA2, l4);
    p += dh(d + p, 0x04, tl);
    cr_cpy(d + p, t, tl);
    return p + tl;
}

static unsigned spnego(u8 *d, const u8 *t, unsigned tl, int first)
{
    return spnego2(d, t, tl, first, oid_ntlm, sizeof(oid_ntlm));
}

static unsigned hseg;                   /* Pfade je Handle, Schreibdaten  */
#define HREC 264                        /* Pfad je Handle in hseg         */
#define WOFF (32 * HREC)                /* geretteter WRITE (16 KB)       */
#define BOFF (WOFF + UFS_DATA)          /* Bitfeld: Kurznamen der Liste   */
#define BLEN 2048
#define KOFF (BOFF + BLEN)              /* Kerberos: Ticket fuer den Server */

/* Anmeldung mit Kerberos (-k): TGT aus der Ablage (KINIT), Dienstticket
   cifs/Rechner aus der Ablage oder vom KDC; Puffer: Anfrage/TGT in tx,
   Antwort/Dienstticket in rx (DGROUP ist knapp) -> 0 ok */
#ifdef FAPI32
static int klogin(void)                 /* KINIT fehlt der 7.x noch       */
{
    kmsg = "Kerberos gibt es in dieser Version noch nicht.";
    return 1;
}
#else
static int klogin(void)
{
    static u8 kcopy;
    struct kcred *tgt = (struct kcred *)(tx + KBUF), *sc = (struct kcred *)(rx + KBUF);
    static char sn[100];
    unsigned n, i;
    u32 st;
    krb_bufs(tx, rx);
    if (kcopy) {                        /* Wiederverbinden: ohne Datei, das */
        for (i = 0; i < sizeof(*sc); i++)   /* wartende Programm haelt auf */
            ((u8 *)sc)[i] = *(u8 __far *)MK_FP(hseg, KOFF + i); /* 5.x die */
        if (krb_now() + 60 < sc->end)       /* Kernelsperre               */
            goto have;
    }
    if (krb_cc_open() <= 0 || krb_cc_get(0, tgt)) {
        kmsg = "Kein Kerberos-Ticket (erst KINIT).";
        return 1;
    }
    krb_bufs(tx, rx);
    krb_kdc_list(0, tgt->realm);        /* weitere DCs (SRV, Domaene)     */
    if ((kmsg = krb_tgt_fresh(tgt, sc)) != 0)   /* bald ab: erneuern      */
        return 1;
    scopy(sn, "cifs/", sizeof(sn));
    for (i = 0; host[i] && i + 6 < sizeof(sn); i++)
        sn[5 + i] = (char)(host[i] >= 'A' && host[i] <= 'Z' ? host[i] + 32 : host[i]);
    sn[5 + i] = 0;
    if (krb_cc_find(sn, sc) < 0 || krb_now() + 60 >= sc->end) {
        krb_bufs(tx, rx);
        if ((kmsg = krb_tgs(tgt, "cifs", host, sc)) != 0)
            return 1;
        krb_cc_put(sc);
    }
    if (srv && hseg) {
        for (i = 0; i < sizeof(*sc); i++)
            *(u8 __far *)MK_FP(hseg, KOFF + i) = ((u8 *)sc)[i];
        kcopy = 1;
    }
have:
    cr_cpy(skey, sc->key, 16);          /* SMB2: erste 16 Byte            */
    fskl = sc->etype == 18 ? 32 : 16;   /* AES256-CTS: ganzer Schluessel  */
    cr_cpy(fsk, sc->key, fskl);
    n = krb_gss(sc, rx, KBUF);
    if (!n) {
        kmsg = "Ticket zu gro\xE1.";
        return 1;
    }
    cr_zero(BODY, 24);
    n = spnego2(BODY + 24, rx, n, 1, oid_krb5, sizeof(oid_krb5));
    BODY[0] = 25;
    BODY[3] = 1;
    put16(BODY + 12, 64 + 24);
    put16(BODY + 14, n);
    st = smb(C_SESS, 24 + n);
    if (st != S_OK) {
        kmsg = "Server lehnt das Kerberos-Ticket ab.";
        return 1;
    }
    cr_cpy(sess, rx + 40, 8);
    return 0;
}
#endif

static void field(u8 *m, unsigned at, unsigned len, unsigned off)
{
    put16(m + at, len);
    put16(m + at + 2, len);
    put32(m + at + 4, off);
}

/* Anmeldung (NTLMv2) -> 0 ok */
static int login(void)
{
    /* grosse Puffer hinten in tx (die Anmeldung schickt nur ~1 KB) */
#define M3N     700
#define TIN     400
#define BLN     (16 + 8 + TIN + 8)
    u8 *m3 = tx + 8192, *tok = m3 + M3N, *tinfo = tok + 800, *blob = tinfo + TIN;
    u8 *nt = blob + BLN;
    static u8 m1[40], ntv[16], h[16], cch[8], pr[16];
    static struct md5 md;
    static u16 w[160];
    const u8 *sb, *t2 = 0;
    unsigned sl, i, n, tl, til, ul, dl2, wl, p, bl, k, ts_found = 0;
    u32 st, fl;

    /* 1: NEGOTIATE */
    cr_zero(m1, sizeof(m1));
    cr_cpy(m1, "NTLMSSP", 8);
    m1[8] = 1;
    put32(m1 + 12, 0xA0088205UL);   /* UNICODE REQUEST_TARGET NTLM ALWAYS_SIGN ESS 128 56 */
    n = spnego(tok, m1, 32, 1);
    cr_zero(BODY, 24);
    BODY[0] = 25;
    BODY[3] = 1;                        /* SecurityMode: signieren moeglich */
    put16(BODY + 12, 64 + 24);
    put16(BODY + 14, n);
    cr_cpy(BODY + 24, tok, n);
    st = smb(C_SESS, 24 + n);
    if (st != S_MORE)
        return 1;
    cr_cpy(sess, rx + 40, 8);
    if (!in_rx(get16(RB + 4), get16(RB + 6)))
        return 1;
    sb = rx + get16(RB + 4);
    sl = get16(RB + 6);
    for (i = 0; i + 32 <= sl; i++)      /* CHALLENGE im SPNEGO suchen    */
        if (cr_eq(sb + i, "NTLMSSP", 8) && sb[i + 8] == 2) {
            t2 = sb + i;
            tl = sl - i;
            break;
        }
    if (!t2 || tl < 48)
        return 1;
    fl = get32(t2 + 20);
    til = get16(t2 + 40);
    if (til > tl || get32(t2 + 44) > tl - til || til > TIN)
        return 1;
    cr_cpy(tinfo, t2 + (unsigned)get32(t2 + 44), til);
    if (!dom[0]) {                      /* Domaene des Servers nehmen    */
        unsigned dn = get16(t2 + 12), doff = (unsigned)get32(t2 + 16);
        if (dn > tl || get32(t2 + 16) > tl - dn)
            dn = 0;
        for (i = 0; i < dn / 2 && i < sizeof(dom) - 1; i++)
            dom[i] = from16(get16(t2 + doff + 2 * i));
        dom[i] = 0;
    }

    /* NTOWFv2 = HMAC-MD5(MD4(UTF-16 Kennwort), UTF-16(GROSS(Benutzer) Domaene)) */
    wl = to16(pass, w, 64);
    md5_init(&md, 1);
    for (i = 0; i < wl; i++) {
        u8 b[2];
        b[0] = (u8)w[i];
        b[1] = (u8)(w[i] >> 8);
        md5_add(&md, b, 2);
    }
    md5_end(&md, h);
    ul = to16(user, w, 64);
    for (i = 0; i < ul; i++)
        if (w[i] >= 'a' && w[i] <= 'z')
            w[i] -= 32;
    dl2 = to16(dom, w + ul, 64);
    for (i = 0; i < ul + dl2; i++) {
        tok[2 * i] = (u8)w[i];
        tok[2 * i + 1] = (u8)(w[i] >> 8);
    }
    hmac_md5(h, 16, tok, 2 * (ul + dl2), ntv);

    /* Blob: 0101 0000 0000 0000, Zeit, Client-Challenge, 0, TargetInfo, 0 */
    tls_random(cch, 8);
    cr_zero(blob, BLN);
    blob[0] = 1;
    blob[1] = 1;
    for (i = 0; i + 4 <= til; i += 4 + get16(tinfo + i + 2)) {
        if (get16(tinfo + i) == 7 && get16(tinfo + i + 2) == 8 && i + 12 <= til) {   /* MsvAvTimestamp */
            cr_cpy(blob + 8, tinfo + i + 4, 8);
            ts_found = 1;
        }
        if (get16(tinfo + i) == 0 || get16(tinfo + i + 2) > til)
            break;
    }
    cr_cpy(blob + 16, cch, 8);
    cr_cpy(blob + 28, tinfo, til);
    bl = 28 + til + 4;
    cr_cpy(pr, t2 + 24, 8);             /* Server-Challenge              */
    cr_cpy(nt, pr, 8);
    cr_cpy(nt + 8, blob, bl);
    hmac_md5(ntv, 16, nt, 8 + bl, pr);  /* NTProofStr                    */
    cr_cpy(nt, pr, 16);
    cr_cpy(nt + 16, blob, bl);          /* NtChallengeResponse           */
    hmac_md5(ntv, 16, pr, 16, skey);    /* SessionBaseKey                */
    cr_cpy(fsk, skey, 16);
    fskl = 16;
    (void)ts_found;

    /* 3: AUTHENTICATE */
    cr_zero(m3, 64);
    cr_cpy(m3, "NTLMSSP", 8);
    m3[8] = 3;
    p = 64;
    field(m3, 12, 24, p);               /* LM: 24 Nullen (NTLMv2 mit Zeit) */
    cr_zero(m3 + p, 24);
    p += 24;
    field(m3, 20, 16 + bl, p);
    cr_cpy(m3 + p, nt, 16 + bl);
    p += 16 + bl;
    k = to16(dom, w, 64);
    field(m3, 28, 2 * k, p);
    for (i = 0; i < k; i++) { m3[p++] = (u8)w[i]; m3[p++] = (u8)(w[i] >> 8); }
    k = to16(user, w, 64);
    field(m3, 36, 2 * k, p);
    for (i = 0; i < k; i++) { m3[p++] = (u8)w[i]; m3[p++] = (u8)(w[i] >> 8); }
    k = to16("ATDOS", w, 16);
    field(m3, 44, 2 * k, p);
    for (i = 0; i < k; i++) { m3[p++] = (u8)w[i]; m3[p++] = (u8)(w[i] >> 8); }
    field(m3, 52, 0, p);
    put32(m3 + 60, (fl & 0xA0088205UL) | 1);
    if (p > M3N)
        return 1;
    n = spnego(tok, m3, p, 0);
    cr_zero(BODY, 24);
    BODY[0] = 25;
    BODY[3] = 1;
    put16(BODY + 12, 64 + 24);
    put16(BODY + 14, n);
    cr_cpy(BODY + 24, tok, n);
    st = smb(C_SESS, 24 + n);
    if (st != S_OK)
        return 1;
    if (get16(RB + 2) & 1)              /* als Gast: nicht signieren     */
        signing = 0;
    return 0;
}

/* Pfad in der Freigabe aus rdir + Name (ohne fuehrenden \) -> UTF-16 in
   ub, -> Bytes */
static unsigned rpath(const char *name)
{
    static char p[FAPI_PATHLEN * 2];
    unsigned n = 0, i = 0;
    if (name && name[0] == '\\')
        name++;
    else
        for (; rdir[i] && n < sizeof(p) - 2; i++)
            p[n++] = rdir[i];
    if (name && *name) {
        if (n)
            p[n++] = '\\';
        while (*name && n < sizeof(p) - 1)
            p[n++] = *name++;
    }
    while (n && p[n - 1] == '\\')
        n--;
    p[n] = 0;
    return 2 * to16(p, ub, 280);
}

static u8 fid[16];
static u32 c_share = 7;                 /* ShareAccess beim naechsten CREATE */

/* CREATE -> 0 ok (fid gesetzt) */
static u32 c_open(const char *name, u32 access, u32 disp, u32 opt, u32 *size, unsigned *attr)
{
    unsigned nl = rpath(name), i;
    u32 st;
    cr_zero(BODY, 56);
    BODY[0] = 57;
    put32(BODY + 4, 2);                 /* Impersonation                 */
    put32(BODY + 24, access);
    put32(BODY + 28, 0x80);             /* FILE_ATTRIBUTE_NORMAL         */
    put32(BODY + 32, c_share);          /* 7: lesen, schreiben, loeschen */
    put32(BODY + 36, disp);
    put32(BODY + 40, opt);
    put16(BODY + 44, 64 + 56);
    put16(BODY + 46, nl);
    for (i = 0; i < nl / 2; i++)
        put16(BODY + 56 + 2 * i, ub[i]);
    if (!nl)
        BODY[56] = 0;
    st = smb(C_CREATE, 56 + (nl ? nl : 1));
    if (st == S_OK) {
        cr_cpy(fid, RB + 64, 16);
        if (size)                       /* ueber 4 GB: FFFFFFFFh         */
            *size = (szh = get32(RB + 52)) ? 0xFFFFFFFFUL : get32(RB + 48);
        szl = get32(RB + 48);
        if (attr)
            *attr = get16(RB + 56);
    }
    return st;
}

static u32 c_close(void)                /* Antwort: Angaben wie bei CREATE */
{
    cr_zero(BODY, 24);
    BODY[0] = 24;
    BODY[2] = 1;                        /* POSTQUERY_ATTRIB              */
    cr_cpy(BODY + 8, fid, 16);
    return smb(C_CLOSE, 24);
}

/* SET_INFO (Datei, Klasse) mit len Byte ab BODY+32 */
static u32 setinfo(unsigned cls, unsigned len)
{
    BODY[0] = 33;
    BODY[1] = 0;                        /* sonst Rest des verschluesselten */
    BODY[2] = 1;                        /* Auftrags davor                  */
    BODY[3] = (u8)cls;
    put32(BODY + 4, len);
    put16(BODY + 8, 64 + 32);
    BODY[10] = BODY[11] = 0;
    put32(BODY + 12, 0);
    cr_cpy(BODY + 16, fid, 16);
    return smb(0x11, 32 + len);
}

/* Datei oder Verzeichnis loeschen. Ueber FileDispositionInformation: bei
   DELETE_ON_CLOSE sagt nicht jeder Server, dass er es nicht getan hat
   (Verzeichnis nicht leer) */
static u32 c_rm(const char *n, int dir)
{
    u32 st = c_open(n, 0x00110080UL, 1, dir ? 1UL : 0x40UL, 0, 0), c;
    if (st != S_OK)
        return st;
    BODY[32] = 1;
    st = setinfo(13, 1);
    c = c_close();
    return st ? st : c;
}

static void status(const char *what, u32 st)
{
    out(what);
    out(": ");
    if (st == 0xC0000034UL || st == 0xC000003AUL)
        out("nicht gefunden");
    else if (st == 0xC0000022UL || st == 0xC0000121UL)
        out("Zugriff verweigert");
    else if (st == 0xC000007FUL || st == 0xC0000044UL)
        out("Datentr\x84ger voll");
    else if (st == 0xC0000035UL)
        out("gibt es schon");
    else if (st == 0xC0000101UL)
        out("Verzeichnis nicht leer");
    else if (st == 0xC00000BAUL)
        out("ist ein Verzeichnis");
    else if (st == 0xC0000103UL)
        out("ist kein Verzeichnis");
    else if (st == 0xC0000043UL)
        out("wird benutzt");
    else if (st >= 0xFFFFFFFEUL)
        out("Verbindung unterbrochen");
    else if (st == 0xFFFFFFFDUL)
        out("Signatur/Verschluesselung des Servers falsch, Verbindung getrennt");
    else {
        unsigned i, d;
        out("Fehler ");
        for (i = 0; i < 8; i++) {
            d = (unsigned)(st >> (28 - 4 * i)) & 15;
            ts[i] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        }
        ts[8] = 'h';
        ts[9] = 0;
        out(ts);
    }
    out("\r\n");
    failed = 1;
}

/* Platzhalter wie DOS/Unix (* ?) ohne Gross/klein */
static int gmatch(const char *n, const char *p)
{
    for (; *p; p++, n++) {
        if (*p == '*') {
            if (!p[1])
                return 1;
            for (; *n; n++)
                if (gmatch(n, p + 1))
                    return 1;
            return 0;
        }
        if (!*n || (*p != '?' && up(*p) != up(*n)))
            return 0;
    }
    return !*n;
}

/* FILETIME -> FAT-Datum/-Zeit, -> 0 ok (vor 1980: 1) */
#ifdef FAPI32
static unsigned long dv16(unsigned hi, unsigned lo, unsigned d)
{
    unsigned long v = (unsigned long)hi << 16 | lo;
    return v / d | v % d << 16;
}
#else
unsigned long dv16(unsigned hi, unsigned lo, unsigned d);
#pragma aux dv16 = "div bx" __parm [__dx] [__ax] [__bx] __value [__dx __ax];
#endif
static int ft2fat(const u8 FAR8 *f, unsigned *fd, unsigned *ft)
{
    static const unsigned div[2] = { 10000, 1000 };
    unsigned short w[4];
    unsigned i, r, k;
    int dst;
    unsigned long q, lo, hi;
    lo = get32(f);
    hi = get32(f + 4);
    w[0] = (unsigned short)(hi >> 16); w[1] = (unsigned short)hi;
    w[2] = (unsigned short)(lo >> 16); w[3] = (unsigned short)lo;
    for (k = 0; k < 2; k++)
        for (i = 0, r = 0; i < 4; i++) {
            q = dv16(r, w[i], div[k]);
            w[i] = (unsigned short)q;
            r = (unsigned)(q >> 16);
        }
    lo = ((unsigned long)w[2] << 16) | w[3];
    hi = ((unsigned long)w[0] << 16) | w[1];
    if (lo < 0xB6109100UL)
        hi--;
    lo -= 0xB6109100UL;
    hi -= 2;
    if ((long)hi >= 0)                  /* UTC -> Ortszeit (TZ)          */
        lo += tz_off(lo, &dst);
    if ((long)hi < 0 || lo < 315532800UL) {
        *fd = 0x21;
        *ft = 0;
        return 1;
    }
    unix2fat(lo, fd, ft);
    return 0;
}

/* FILETIME -> TT.MM.JJJJ HH:MM nach d */
static void ftime(const u8 *f, char *d)
{
    unsigned k, fd, ft;
    if (ft2fat(f, &fd, &ft)) {
        scopy(d, "                ", 17);
        return;
    }
    d[0] = (char)('0' + (fd & 31) / 10); d[1] = (char)('0' + (fd & 31) % 10); d[2] = '.';
    d[3] = (char)('0' + ((fd >> 5) & 15) / 10); d[4] = (char)('0' + ((fd >> 5) & 15) % 10); d[5] = '.';
    k = (fd >> 9) + 1980;
    d[6] = (char)('0' + k / 1000); d[7] = (char)('0' + k / 100 % 10);
    d[8] = (char)('0' + k / 10 % 10); d[9] = (char)('0' + k % 10); d[10] = ' ';
    d[11] = (char)('0' + (ft >> 11) / 10); d[12] = (char)('0' + (ft >> 11) % 10); d[13] = ':';
    d[14] = (char)('0' + ((ft >> 5) & 63) / 10); d[15] = (char)('0' + ((ft >> 5) & 63) % 10);
    d[16] = 0;
}

static void c_dir(const char *pat)
{
    static char nm[260], nb[12];
    unsigned first = 1, off, n, files = 0;
    u32 st, next;
    u8 *e;
    unsigned long tot = 0;
    if (!pat || !*pat || same(pat, "*.*"))      /* wie DOS: alle         */
        pat = "*";
    if ((st = c_open(0, 0x00100081UL, 1, 1, 0, 0)) != S_OK) {
        status("dir", st);
        return;
    }
    for (;;) {
        n = to16("*", ub, 2);
        cr_zero(BODY, 32);
        BODY[0] = 33;
        BODY[2] = 1;                    /* FileDirectoryInformation      */
        BODY[3] = first ? 1 : 0;        /* RESTART_SCANS                 */
        cr_cpy(BODY + 8, fid, 16);
        put16(BODY + 24, 64 + 32);
        put16(BODY + 26, 2 * n);
        put32(BODY + 28, CHUNK);
        put16(BODY + 32, ub[0]);
        st = smb(C_QDIR, 32 + 2);
        first = 0;
        if (st == S_NOMORE)
            break;
        if (st != S_OK) {
            status("dir", st);
            break;
        }
        for (off = get16(RB + 2); ent_name(off, nm) != 0xFFFF; off += (unsigned)next) {
            e = rx + off;
            next = get32(e);
            if (gmatch(nm, pat) && !same(nm, ".") && !same(nm, "..")) {
                ftime(e + 24, ts);
                out(ts);
                if (get32(e + 56) & 0x10)
                    out("    <DIR>      ");
                else {
                    unsigned long sz = get32(e + 40), lim = 1000000000UL;
                    unsigned pad;
                    char *q = ldec(sz, nb);
                    pad = (unsigned)(q - nb);
                    out(" ");
                    for (; pad < 14; pad++)
                        out(" ");
                    out(nb);
                    out(" ");
                    tot += sz;
                    (void)lim;
                }
                out(nm);
                out("\r\n");
                files++;
            }
            if (!next || !in_rx(off, next))
                break;
        }
    }
    c_close();
    ldec(files, nb);
    out("      ");
    out(nb);
    out(" Eintr\x84ge, ");
    ldec(tot, nb);
    out(nb);
    out(" Byte\r\n");
}

static void c_cd(const char *d)
{
    static char nd[FAPI_PATHLEN];
    unsigned n, attr = 0;
    u32 st;
    if (!d || !*d) {
        out("\\");
        out(rdir);
        out("\r\n");
        return;
    }
    if (same(d, "\\")) {
        rdir[0] = 0;
        return;
    }
    scopy(nd, rdir, sizeof(nd));
    if (same(d, "..")) {
        for (n = slen(nd); n && nd[n - 1] != '\\'; n--)
            ;
        nd[n ? n - 1 : 0] = 0;
    } else if (d[0] == '\\')
        scopy(nd, d + 1, sizeof(nd));
    else {
        n = slen(nd);
        if (n && n < sizeof(nd) - 1)
            nd[n++] = '\\';
        scopy(nd + n, d, sizeof(nd) - n);
    }
    n = slen(nd);
    while (n && nd[n - 1] == '\\')
        nd[--n] = 0;
    scopy(a2, rdir, sizeof(a2));
    scopy(rdir, nd, sizeof(rdir));
    st = c_open(0, 0x00100081UL, 1, 1, 0, &attr);       /* Verzeichnis?  */
    if (st != S_OK) {
        scopy(rdir, a2, sizeof(rdir));
        status("cd", st);
        return;
    }
    c_close();
}

static void x_report(unsigned long n, unsigned t0)
{
    unsigned t = (unsigned)DosQTicks() - t0;
    out("      ");
    ldec(n, ts);
    out(ts);
    out(" Byte");
    if (t) {
        out(" in ");
        ldec(t / 100, ts);
        out(ts);
        out(",");
        ts[0] = (char)('0' + t / 10 % 10);
        ts[1] = 0;
        out(ts);
        out(" s");
    }
    out("\r\n");
}

static void c_get(const char *r, const char *l)
{
    u8 *lb;
    unsigned long off = 0, size = 0;
    unsigned n, t0 = (unsigned)DosQTicks(), k;
    int h;
    u32 st, sz;
    const char *b;
    if (!r || !*r) {
        out("get: Datei fehlt\r\n");
        failed = 1;
        return;
    }
    if (!l || !*l) {
        for (b = r + slen(r); b > r && b[-1] != '\\' && b[-1] != '/'; b--)
            ;
        l = b;
    }
    if ((st = c_open(r, 0x00120089UL, 1, 0x40, &sz, 0)) != S_OK) {
        status(r, st);
        return;
    }
    size = sz;
    if (sz == 0xFFFFFFFFUL) {
        c_close();
        out(r);
        out(": \x81" "ber 4 GB\r\n");
        failed = 1;
        return;
    }
    h = DosCreate(l);
    if (FAPI_FAILED(h)) {
        c_close();
        out(l);
        out(": l\x84\xE1t sich nicht anlegen\r\n");
        failed = 1;
        return;
    }
    while (off < size) {
        n = size - off > CHUNK ? CHUNK : (unsigned)(size - off);
        cr_zero(BODY, 48);
        BODY[0] = 49;
        BODY[2] = 0x50;
        put32(BODY + 4, n);
        put32(BODY + 8, off);
        cr_cpy(BODY + 16, fid, 16);
        st = smb(C_READ, 49);
        if (st != S_OK && st != S_EOF) {
            status(r, st);
            break;
        }
        k = st == S_EOF ? 0 : (unsigned)get32(RB + 4);
        lb = rx + RB[2];                /* direkt aus der Antwort         */
        if (!k) {                       /* inzwischen gekuerzt            */
            out(r);
            out(": unvollst\x84ndig\r\n");
            failed = 1;
            break;
        }
        if (!in_rx(RB[2], k) || k > n) {
            status(r, 0xFFFFFFFEUL);
            break;
        }
        if (DosWrite(h, lb, k > 0x7FFF ? 0x7FFF : k) != (k > 0x7FFF ? 0x7FFF : k) ||
            (k > 0x7FFF && DosWrite(h, lb + 0x7FFF, k - 0x7FFF) != k - 0x7FFF)) {
            out(l);
            out(": Schreibfehler\r\n");
            failed = 1;
            break;
        }
        off += k;
    }
    if (DosClose(h)) {
        out(l);
        out(": Schreibfehler\r\n");
        failed = 1;
    }
    c_close();
    out(r);
    x_report(off, t0);
}

static void c_put(const char *l, const char *r)
{
    unsigned long off = 0;
    unsigned n, t0 = (unsigned)DosQTicks(), k;
    int h;
    u32 st;
    const char *b;
    if (!l || !*l) {
        out("put: Datei fehlt\r\n");
        failed = 1;
        return;
    }
    if (!r || !*r) {
        for (b = l + slen(l); b > l && b[-1] != '\\' && b[-1] != ':'; b--)
            ;
        r = b;
    }
    h = DosOpen(l);
    if (FAPI_FAILED(h)) {
        out(l);
        out(": nicht gefunden\r\n");
        failed = 1;
        return;
    }
    if ((st = c_open(r, 0x0012019FUL, 5, 0x40, 0, 0)) != S_OK) {     /* OVERWRITE_IF */
        DosClose(h);
        status(r, st);
        return;
    }
    for (;;) {
        n = DosRead(h, BODY + 48, 0x4000);     /* direkt in die Anfrage   */
        if (FAPI_FAILED(n)) {
            out(l);
            out(": Lesefehler\r\n");
            failed = 1;
            break;
        }
        if (!n)
            break;
        cr_zero(BODY, 48);
        BODY[0] = 49;
        put16(BODY + 2, 64 + 48);
        put32(BODY + 4, n);
        put32(BODY + 8, off);
        cr_cpy(BODY + 16, fid, 16);
        st = smb(C_WRITE, 48 + n);
        if (st != S_OK) {
            status(r, st);
            break;
        }
        k = (unsigned)get32(RB + 4);
        off += k;
        if (k != n) {
            status(r, 0xC000007FUL);
            break;
        }
    }
    DosClose(h);
    if ((st = c_close()) != S_OK && !failed)
        status(r, st);
    out(r);
    x_report(off, t0);
}

static void c_del(const char *n, int dir)
{
    u32 st;
    if (!n || !*n) {
        out("Name fehlt\r\n");
        failed = 1;
        return;
    }
    if ((st = c_rm(n, dir)) != S_OK)
        status(n, st);
}

static void c_md(const char *n)
{
    u32 st;
    if (!n || !*n) {
        out("Name fehlt\r\n");
        failed = 1;
        return;
    }
    st = c_open(n, 0x00100081UL, 2, 1, 0, 0);          /* FILE_CREATE, Verzeichnis */
    if (st != S_OK) {
        status(n, st);
        return;
    }
    c_close();
}

/* naechstes Wort aus *p (auch "..."), -> 0 wenn keins */
static char *tok(char **p, char *d, unsigned max)
{
    char *s = *p;
    unsigned n = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s)
        return 0;
    if (*s == '"') {
        s++;
        while (*s && *s != '"' && n < max - 1)
            d[n++] = *s++;
        if (*s)
            s++;
    } else
        while (*s && *s != ' ' && *s != '\t' && n < max - 1)
            d[n++] = *s++;
    d[n] = 0;
    *p = s;
    return d;
}

static int run(char *l)
{
    static char c[32];
    char *p = l, *x, *y;
    if (!tok(&p, c, sizeof(c)))
        return 0;
    x = tok(&p, a1, sizeof(a1));
    y = tok(&p, a2, sizeof(a2));
    if (same(c, "dir") || same(c, "ls"))
        c_dir(x);
    else if (same(c, "cd"))
        c_cd(x);
    else if (same(c, "pwd"))
        c_cd(0);
    else if (same(c, "get"))
        c_get(x, y);
    else if (same(c, "put"))
        c_put(x, y);
    else if (same(c, "del") || same(c, "rm"))
        c_del(x, 0);
    else if (same(c, "md") || same(c, "mkdir"))
        c_md(x);
    else if (same(c, "rd") || same(c, "rmdir"))
        c_del(x, 1);
    else if (same(c, "lcd")) {
        if (x && DosChDir(x)) {
            out("lcd: Verzeichnis nicht gefunden\r\n");
            failed = 1;
        }
        DosQCurDir(a2);
        out(a2);
        out("\r\n");
    } else if (same(c, "quit") || same(c, "exit") || same(c, "bye") || same(c, "q"))
        return 1;
    else if (same(c, "help") || same(c, "?"))
        out("dir [Muster]  cd [Verz|..|\\]  pwd  get Datei [lokal]  put lokal [Datei]\r\n"
            "del Datei  md Verz  rd Verz  lcd [Verz]  quit\r\n");
    else {
        out("Unbekannter Befehl (help zeigt alle)\r\n");
        failed = 1;
    }
    return 0;
}

/* ---- Dienst fuer NET USE (--serve X:, kernel/ufs.c) ----------------- */
#ifdef FAPI32
#define mul16x(a, b) ((unsigned long)(a) * (b))
#define NODOTS  1                       /* 7.x: kein Dateisystem nennt sie */
#define IFS_LINK (-8)                   /* Verbindung weg, nicht "fehlt"  */
#else
unsigned long mul16x(unsigned a, unsigned b);
#pragma aux mul16x = "mul dx" __parm [__ax] [__dx] __value [__dx __ax];
#define NODOTS  0
#define IFS_LINK IFS_ERR
#endif
static struct fapi_ufsreq rq;
static struct fapi_ufsreg rg;
static struct ifs_dirent ide;
#define NLSEG 8
static unsigned lsegs[NLSEG];           /* Verzeichnisliste (je 64 KB)    */
static unsigned lsend[NLSEG];           /* belegt je Segment              */
static unsigned lsn;                    /* Segment, das gefuellt wird     */
static unsigned lcnt;
static unsigned lat_n;                  /* lst_at: letzte Nummer, Stelle  */
static u32 lat_o;
static char ldir[FAPI_PATHLEN];         /* Liste gilt fuer dieses Verz.   */
static unsigned char hu[32];            /* Handles: belegt                */
static u8 hf[32][16];                   /* FileId je Handle               */
static u8 hacc[32];                     /* 1 = lesend+schreibend geoeffnet */
static u8 hsh[32];                      /* ShareAccess beim Oeffnen      */
static const char *sconnect(void);
static void die(const char *m, unsigned rc);
/* Satz: attr(1) size(4) date(2) time(2) nlen(1) alias(13) name(nlen) */
#define LREC(o) ((u8 __far *)MK_FP(lsegs[(unsigned)((o) >> 16)], (unsigned short)(o)))
#define LNONE   0xFFFFFFFFUL
#define LNO     ((unsigned)-1)          /* lcnt: keine Liste              */

/* naechster Satz (gezaehlt wird ueber lcnt) */
static u32 lnext(u32 o)
{
    unsigned s = (unsigned)(o >> 16), k = (unsigned short)o + 23 + LREC(o)[9];
    return k >= lsend[s] ? (u32)(s + 1) << 16 : (u32)s << 16 | k;
}

#ifndef FAPI32
static int is83(const char *n)
{
    unsigned b = 0, e = 0, dot = 0;
    if (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2])))
        return 1;
    for (; *n; n++) {
        if (*n == '.') {
            if (dot++)
                return 0;
            continue;
        }
        if (*n == ' ' || *n == '+' || *n == ',' || *n == ';' || *n == '=' ||
            *n == '[' || *n == ']' || (u8)*n < 32)
            return 0;
        if (dot)
            e++;
        else
            b++;
    }
    return b && b <= 8 && e <= 3;
}

static unsigned nhash(const char *n)
{
    unsigned h = 0;
    for (; *n; n++)
        h = (h << 5) + h + (u8)up(*n);
    return h;
}

static char achr(char c)
{
    return (char)(c == '+' || c == ',' || c == ';' || c == '=' ||
                  c == '[' || c == ']' || c == ' ' ? '_' : up(c));
}

/* 8.3-Ersatzname wie Windows: BASIS~k.EXT, ab dem fuenften gleichen zwei
   Zeichen, vier Hexziffern aus dem ganzen Namen und ~1 */
static void alias(const char *n, char *a, unsigned k)
{
    const char *d = 0, *p;
    unsigned i = 0, j, h, m = k > 4 ? 2 : 6;
    for (p = n; *p; p++)
        if (*p == '.')
            d = p;
    for (p = n; *p && p != d && i < m; p++)
        if (*p != ' ' && *p != '.' && (u8)*p > 32)
            a[i++] = achr(*p);
    if (k > 4) {
        k -= 5;
        h = nhash(n) + k / 9;
        k = k % 9 + 1;
        for (j = 0; j < 4; j++, h <<= 4)
            a[i++] = (char)((h >> 12) < 10 ? '0' + (h >> 12) : 'A' - 10 + (h >> 12));
    }
    a[i++] = '~';
    a[i++] = (char)('0' + k);
    if (d && d[1]) {
        a[i++] = '.';
        for (j = 0, p = d + 1; *p && j < 3; p++, j++)
            a[i++] = achr(*p);
    }
    a[i] = 0;
}

#endif

/* Name (n Byte, fern) gegen b ohne Gross/klein -> 0 gleich */
static int cmpn(const u8 __far *a, unsigned n, const char *b)
{
    for (; n && *b; a++, b++, n--)
        if (up((char)*a) != up(*b))
            return 1;
    return n || *b;
}

static int cmpi(const char __far *a, const char *b)  /* ohne Gross/klein */
{
    for (; *a && *b; a++, b++)
        if (up(*a) != up(*b))
            return 1;
    return *a || *b;
}

#ifndef FAPI32
/* Kurzname a in der Liste -> Satz oder LNONE. Das Bitfeld sagt vorweg,
   dass es ihn nicht gibt: sonst kostete jeder lange Name einen Durchlauf */
static u32 lfind(const char *a)
{
    unsigned h = nhash(a) & (BLEN * 8 - 1), i;
    u32 o = 0;
    u8 __far *r;
    if (!(*(u8 __far *)MK_FP(hseg, BOFF + (h >> 3)) & (1 << (h & 7))))
        return LNONE;
    for (i = 0; i < lcnt; i++, o = lnext(o)) {
        r = LREC(o);
        if (r[10] ? !cmpi((char __far *)r + 10, a) : !cmpn(r + 23, r[9], a))
            return o;
    }
    return LNONE;
}

static void lmark(const char *a)
{
    unsigned h = nhash(a) & (BLEN * 8 - 1);
    *(u8 __far *)MK_FP(hseg, BOFF + (h >> 3)) |= (u8)(1 << (h & 7));
}

/* freien Ersatznamen fuer nm in den Satz r */
static void lalias(u8 __far *r, const char *nm)
{
    static char al[13];
    unsigned k;
    for (k = 1; k < 100; k++) {
        alias(nm, al, k);
        if (lfind(al) == LNONE)
            break;
    }
    lmark(al);
    for (k = 0; k < 13; k++)
        r[10 + k] = al[k];
}

#endif

/* Verzeichnis (SMB-Pfad ohne fuehrenden \) in die Liste lesen -> 0 */
static unsigned lst_t;                  /* wann gelesen (Takte)          */
#define LST_OLD 100                     /* 1 s: aelter wird neu geholt    */
static u32 lst_load(const char *dir)
{
    static char nm[260];
    unsigned first = 1, i, n, fd, ft, k, off;
    u32 st, next, o;
    u8 *e;
    u8 __far *r;
    static char sv[FAPI_PATHLEN];
    if (lcnt != LNO && same_full(ldir, dir))
        return 0;
    lst_t = (unsigned)DosQTicks();
    lcnt = LNO;
    scopy(sv, rdir, sizeof(sv));
    scopy(rdir, dir, sizeof(rdir));
    st = c_open(0, 0x00100081UL, 1, 1, 0, 0);
    scopy(rdir, sv, sizeof(rdir));
    if (st)
        return st;
    lcnt = lat_n = lsend[0] = 0;
    lat_o = 0;
    while (lsn)                         /* weitere Segmente einer langen  */
        DosFreeSeg(lsegs[lsn--]);       /* Liste zurueckgeben             */
    for (k = 0; k < BLEN; k++)
        *(u8 __far *)MK_FP(hseg, BOFF + k) = 0;
    for (;;) {
        n = to16("*", ub, 2);
        cr_zero(BODY, 32);
        BODY[0] = 33;
        BODY[2] = 1;
        BODY[3] = first ? 1 : 0;
        cr_cpy(BODY + 8, fid, 16);
        put16(BODY + 24, 64 + 32);
        put16(BODY + 26, 2 * n);
        put32(BODY + 28, CHUNK);
        put16(BODY + 32, ub[0]);
        st = smb(C_QDIR, 34);
        first = 0;
        if (st != S_OK)
            break;
        for (off = get16(RB + 2); (i = ent_name(off, nm)) != 0xFFFF; off += (unsigned)next) {
            e = rx + off;
            next = get32(e);
            if ((NODOTS || dir[0] == 0) && (same(nm, ".") || same(nm, "..")))
                i = 0;
            if (i && lsend[lsn] >= 0xFF00U - 23 - i) {  /* Segment voll   */
                if (lsn + 1 < NLSEG && !FAPI_FAILED(k = DosAllocSeg(0))) {
                    lsegs[++lsn] = k;
                    lsend[lsn] = 0;
                } else
                    i = 0;
            }
            if (i) {
                o = (u32)lsn << 16 | lsend[lsn];
                r = LREC(o);
                r[0] = (u8)get32(e + 56);
                r[1] = e[40]; r[2] = e[41]; r[3] = e[42]; r[4] = e[43];
                if (get32(e + 44))      /* ueber 4 GB                     */
                    r[1] = r[2] = r[3] = r[4] = 0xFF;
                ft2fat(e + 24, &fd, &ft);
                r[5] = (u8)fd; r[6] = (u8)(fd >> 8);
                r[7] = (u8)ft; r[8] = (u8)(ft >> 8);
                r[9] = (u8)i;
                for (k = 0; k < i; k++)
                    r[23 + k] = nm[k];
                o = LNONE;
#ifdef FAPI32                           /* 7.x: lange Namen ueberall     */
                r[10] = 0;
#else
                if (is83(nm)) {         /* heisst so wie ein Ersatzname?  */
                    r[10] = 0;
                    o = lfind(nm);
                    lmark(nm);
                } else
                    lalias(r, nm);
#endif
                lsend[lsn] += 23 + i;
                lcnt++;
                if (o != LNONE && LREC(o)[10]) {
                    r = LREC(o);        /* der andere weicht aus          */
                    for (k = 0; k < r[9]; k++)
                        nm[k] = r[23 + k];
                    nm[k] = 0;
                    lalias(r, nm);
                }
            }
            if (!next || !in_rx(off, next))
                break;
        }
    }
    c_close();
    if (st != S_NOMORE && st != 0xC000000FUL) {
        lcnt = LNO;                  /* abgebrochen: keine halbe Liste */
        return st;
    }
    scopy(ldir, dir, sizeof(ldir));
    return 0;
}

/* Satz Nummer n (< lcnt) der Liste; der Reihe nach ohne Suchen */
static u32 lst_at(unsigned n)
{
    if (n < lat_n) {
        lat_n = 0;
        lat_o = 0;
    }
    for (; lat_n < n; lat_n++)
        lat_o = lnext(lat_o);
    return lat_o;
}

/* Pfad des Kernels (\GROSS\NAME~1) -> SMB-Pfad (ohne \, echte Namen);
   mode 0: Teile mit ~ ueber die Liste aufloesen, sonst wie sie sind,
   mode 1: jeder Teil als 8.3-Ersatzname, wenn er lang ist (NAMEPATH fuer
   alte Programme), mode 2: jeder Teil in der Schreibung des Servers */
static void kpath(const char *k, char *o, int mode)
{
    static char comp[260], par[FAPI_PATHLEN];
    unsigned n = 0, c, i, need;
    u32 x, hit;
    u8 __far *r;
    if (*k == '\\')
        k++;
    o[0] = 0;
    while (*k) {
        for (c = 0; *k && *k != '\\' && c < sizeof(comp) - 1; )
            comp[c++] = *k++;
        comp[c] = 0;
        if (*k)
            k++;
        for (need = mode != 0, i = 0; comp[i]; i++)
            if (comp[i] == '~')
                need = 1;
        if (need) {
            scopy(par, o, sizeof(par));
            hit = LNONE;
            if (lst_load(par) == 0)     /* echter Name vor Ersatzname     */
                for (i = 0, x = 0; i < lcnt; i++, x = lnext(x)) {
                    r = LREC(x);
                    if (!cmpn(r + 23, r[9], comp)) {
                        hit = x;
                        break;
                    }
                    if (hit == LNONE && r[10] && !cmpi((char __far *)r + 10, comp))
                        hit = x;
                }
            if (hit != LNONE) {
                r = LREC(hit);
                if (mode == 1 && r[10])
                    for (c = 0; r[10 + c] && c < 12; c++)
                        comp[c] = r[10 + c];
                else
                    for (c = 0; c < r[9] && c < sizeof(comp) - 1; c++)
                        comp[c] = r[23 + c];
                comp[c] = 0;
            }
        }
        if (n && n < FAPI_PATHLEN - 2)
            o[n++] = '\\';
        for (i = 0; comp[i] && n < FAPI_PATHLEN - 1; i++)
            o[n++] = comp[i];
        o[n] = 0;
    }
}

/* letzter Teil von o durch die Originalschreibung orig ersetzen */
static void with_orig(char *o, const char *orig)
{
    unsigned n = slen(o), b = n;
    while (b && o[b - 1] != '\\')
        b--;
    if (orig && orig[0] && slen(orig) == n - b)
        scopy(o + b, orig, FAPI_PATHLEN - b);
}

static unsigned hnew(const char *path, unsigned rw)
{
    unsigned i, k;
    char __far *q;
    for (i = 0; i < 32 && hu[i]; i++)
        ;
    if (i == 32)
        return 0;
    hu[i] = 1;
    werr[i] = 0;
    hacc[i] = (u8)rw;
    hsh[i] = (u8)c_share;
    cr_cpy(hf[i], fid, 16);
    q = (char __far *)MK_FP(hseg, i * HREC);
    for (k = 0; k < HREC - 1 && path[k]; k++)
        q[k] = path[k];
    q[k] = 0;
    return i + 1;
}

static int hget(unsigned long h)
{
    if (!h || h > 32 || hu[(unsigned)h - 1] != 1)
        return 0;
    cr_cpy(fid, hf[(unsigned)h - 1], 16);
    return 1;
}

/* UFSOP_OPEN/CREATE mask -> ShareAccess (1 lesen, 2 schreiben, 4 loeschen).
   Ohne Angabe wie die Regel im Kernel: lesend darf jeder alles (wie TYPE
   unter NT), schreibend duerfen andere nur lesen - zwei Schreiber auf
   verschiedenen Rechnern gibt es dann nicht, wie lokal. */
static u32 share_of(unsigned m)
{
    if (m & 0x80)
        return 7;                       /* alte Art                      */
    switch ((m >> 4) & 7) {
    case 1: return 0;                   /* DENYALL                       */
    case 2: return 1;                   /* DENYWRITE                     */
    case 3: return 2;                   /* DENYREAD                      */
    case 4: return 7;                   /* DENYNONE                      */
    }
    return (m & 3) ? 1 : 7;             /* Vorgabe / Kompatibilitaet     */
}

/* FILETIME f, Groesse sz (8 Byte), Attribut -> Antwort: size, attr, date,
   time, pos = Kennung des Inhalts (aendert sich mit der Schreibzeit). Die
   6.x liest davon nur, was in fapi_abi.h bei der Anfrage steht. */
static void info(const u8 *f, const u8 *sz, unsigned at)
{
    unsigned fd, ft;
    rq.size = get32(sz + 4) ? 0xFFFFFFFFUL : get32(sz);
    rq.attr = at & 0x37;
    ft2fat(f, &fd, &ft);
    rq.date = fd;
    rq.time = ft;
    rq.pos = get32(f) ^ get32(f + 4);
}

static short ierr(u32 st)
{
    if (st == 0xC0000022UL || st == 0xC00000A2UL || st == 0xC0000121UL)
        return IFS_DENIED;
    if (st == 0xC0000035UL)
        return IFS_EXIST;
    if (st == 0xC000007FUL || st == 0xC0000044UL)       /* auch Kontingent */
        return IFS_FULL;
    if (st == 0xC0000101UL)
        return IFS_DENIED;
    if (st == 0xC0000054UL || st == 0xC0000055UL)   /* LOCK_CONFLICT/NOT_GRANTED */
        return IFS_LOCKED;
    if (st == 0xC0000043UL)             /* SHARING_VIOLATION             */
        return IFS_INUSE;
    if (st >= 0xFFFFFFFDUL)
        return IFS_LINK;
    return IFS_ERR;
}

/* FAT -> FILETIME (8 Byte) */
static void fat2ft(unsigned d, unsigned t, u8 *o)
{
    unsigned long u = fat2unix(d, t);
    unsigned short w[4], uw[2];
    unsigned c, i;
    int dst;
    unsigned long p;
    static const unsigned m[2] = { 0x9680, 0x0098 };        /* 10^7      */
    u -= tz_off(u - tz_off(u, &dst), &dst);     /* Ortszeit -> UTC        */
    uw[0] = (unsigned short)u;
    uw[1] = (unsigned short)(u >> 16);
    w[0] = w[1] = w[2] = w[3] = 0;
    for (i = 0; i < 2; i++) {           /* u * 10^7                       */
        unsigned j;
        c = 0;
        for (j = 0; j < 2; j++) {
            p = mul16x(uw[i], m[j]) + w[i + j] + c;
            w[i + j] = (unsigned short)p;
            c = (unsigned)(p >> 16);
        }
        for (j = i + 2; j < 4 && c; j++) {
            p = (unsigned long)w[j] + c;
            w[j] = (unsigned short)p;
            c = (unsigned)(p >> 16);
        }
    }
    {                                   /* + 116444736000000000           */
        static const unsigned a[4] = { 0x8000, 0xD53E, 0xB1DE, 0x019D };
        c = 0;
        for (i = 0; i < 4; i++) {
            p = (unsigned long)w[i] + a[i] + c;
            w[i] = (unsigned short)p;
            c = (unsigned)(p >> 16);
        }
    }
    for (i = 0; i < 4; i++)
        put16(o + 2 * i, w[i]);
}

/* ---- NET VIEW: Freigaben ueber DCE/RPC (srvsvc NetrShareEnum, Ebene 1) ----
   IPC$, Pipe "srvsvc" oeffnen, BIND und Anfrage per FSCTL_PIPE_TRANSCEIVE,
   weitere Bruchstuecke per READ. Stubdaten der Antwort ab tx + 1024. */
static unsigned vall, view;             /* NET VIEW [/ALL]              */

static void rpc_hdr(u8 *p, unsigned type, unsigned len, unsigned id)
{
    cr_zero(p, 16);
    p[0] = 5;
    p[2] = (u8)type;
    p[3] = 3;                           /* erstes und letztes Stueck      */
    p[4] = 0x10;                        /* Little Endian, ASCII, IEEE    */
    put16(p + 8, len);
    put32(p + 12, id);
}

/* PDU ab BODY+56 (n Byte) senden -> Antwort-PDU in rx, Zeiger/Laenge */
static u8 *rpc_tx(unsigned n, unsigned *len, u32 *st)
{
    unsigned k;
    cr_zero(BODY, 56);
    BODY[0] = 57;
    put32(BODY + 4, 0x0011C017UL);      /* FSCTL_PIPE_TRANSCEIVE         */
    cr_cpy(BODY + 8, fid, 16);
    BODY[24] = 64 + 56;
    put32(BODY + 28, n);
    put32(BODY + 44, 8192);             /* MaxOutputResponse             */
    BODY[48] = 1;
    *st = smb(C_IOCTL, 56 + n);
    if (*st != S_OK && *st != 0x80000005UL)
        return 0;
    k = (unsigned)get32(RB + 32);
    *len = (unsigned)get32(RB + 36);
    if (!in_rx(k, *len) || *len < 24)
        return 0;
    return rx + k;
}

static void v_str(const u8 *b, unsigned *o, unsigned end, char *d, unsigned max)
{
    unsigned n, i, k = 0;
    if (*o + 12 > end) {
        *d = 0;
        return;
    }
    n = (unsigned)get32(b + *o + 8);
    *o += 12;
    for (i = 0; i < n && *o + 2 <= end; i++, *o += 2) {
        unsigned u = get16(b + *o);
        if (u && k < max - 1)
            d[k++] = from16(u);
    }
    d[k] = 0;
    *o = (*o + 3) & ~3u;
}

static void pad(const char *s, unsigned w)
{
    unsigned n = slen(s);
    out(s);
    while (n++ < w)
        out(" ");
}

static void c_view(void)
{
    u8 *q, *sb = tx + 1024, *b;
    unsigned n, len, sn = 0, o, cnt, i, e, k;
    u32 st, ty;
    static const u8 srvsvc[20] = { 0xC8, 0x4F, 0x32, 0x4B, 0x70, 0x16, 0xD3, 0x01,
        0x12, 0x78, 0x5A, 0x47, 0xBF, 0x6E, 0xE1, 0x88, 3, 0, 0, 0 };
    static const u8 ndr[20] = { 0x04, 0x5D, 0x88, 0x8A, 0xEB, 0x1C, 0xC9, 0x11,
        0x9F, 0xE8, 0x08, 0x00, 0x2B, 0x10, 0x48, 0x60, 2, 0, 0, 0 };
    static char nm[80], rm[80];

    st = c_open("srvsvc", 0x0012019FUL, 1, 0, 0, 0);
    if (st != S_OK)
        die("Freigabeliste nicht lesbar (Pipe srvsvc).", 1);
    q = BODY + 56;                      /* BIND                          */
    cr_zero(q, 72);
    rpc_hdr(q, 11, 72, 1);
    put16(q + 16, 4280);
    put16(q + 18, 4280);
    q[24] = 1;                          /* ein Kontext                   */
    put16(q + 28, 0);
    q[30] = 1;
    cr_cpy(q + 32, srvsvc, 20);
    cr_cpy(q + 52, ndr, 20);
    b = rpc_tx(72, &len, &st);
    if (b) {                            /* BIND_ACK: Ergebnis 0          */
        o = get16(b + 24);
        o = o > 256 ? len : (26 + o + 3) & ~3u;
        if (b[2] != 12 || o + 6 > len || !b[o] || get16(b + o + 4))
            b = 0;
    }
    if (!b)
        die("Server nimmt den RPC-Dienst srvsvc nicht an.", 1);

    q = BODY + 56;                      /* NetrShareEnum (Opnum 15)      */
    n = slen(host);
    cr_zero(q, 80 + 2 * n);
    o = 24;
    put32(q + o, 0x00020000UL);         /* ServerName [unique]           */
    put32(q + o + 4, n + 3);
    put32(q + o + 8, 0);
    put32(q + o + 12, n + 3);
    o += 16;
    put16(q + o, '\\'); put16(q + o + 2, '\\');
    o += 4;
    for (i = 0; i < n; i++, o += 2)
        put16(q + o, (u8)host[i]);
    put16(q + o, 0);
    o = (o + 2 + 3) & ~3u;
    put32(q + o, 1);                    /* Level                         */
    put32(q + o + 4, 1);                /* Union                         */
    put32(q + o + 8, 0x00020004UL);     /* SHARE_INFO_1_CONTAINER        */
    put32(q + o + 12, 0);
    put32(q + o + 16, 0);
    put32(q + o + 20, 0xFFFFFFFFUL);    /* PreferedMaximumLength         */
    put32(q + o + 24, 0x00020008UL);    /* ResumeHandle                  */
    put32(q + o + 28, 0);
    o += 32;
    rpc_hdr(q, 0, o, 2);
    put32(q + 16, o - 24);              /* alloc_hint                    */
    put16(q + 22, 15);
    b = rpc_tx(o, &len, &st);
    for (;;) {
        if (!b || len < 24 || b[2] != 2 || get16(b + 8) > len || get16(b + 8) < 24)
            die("Keine g\x81ltige Antwort von srvsvc.", 1);
        k = get16(b + 8) - 24;
        if (sn + k > 15000)
            die("Freigabeliste zu lang.", 1);
        cr_cpy(sb + sn, b + 24, k);
        sn += k;
        if (b[3] & 2)
            break;
        cr_zero(BODY, 48);              /* weiteres Bruchstueck          */
        BODY[0] = 49;
        put32(BODY + 4, 8192);
        cr_cpy(BODY + 16, fid, 16);
        st = smb(C_READ, 49);
        if (st != S_OK && st != 0x80000005UL)
            die("Lesefehler an der Pipe srvsvc.", 1);
        len = (unsigned)get32(RB + 4);
        b = rx + RB[2];
        if (!in_rx(RB[2], len))
            b = 0;
    }
    c_close();
    if (sn < 24 || get32(sb + sn - 4))
        die("Der Server verweigert die Freigabeliste.", 1);
    cnt = (unsigned)get32(sb + 12);
    if (cnt > 400)
        die("Keine g\x81ltige Antwort von srvsvc.", 1);
    e = 24;                             /* Eintraege (nach max. count)   */
    o = e + 12 * cnt;
    out("Freigegebene Ressourcen auf \\\\");
    out(host);
    out("\r\n\r\n\r\n\r\nFreigabename  Typ     Verwendet als  Kommentar\r\n\r\n"
        "-------------------------------------------------------------------------------\r\n");
    for (i = 0; i < cnt; i++, e += 12) {
        nm[0] = rm[0] = 0;
        if (get32(sb + e))
            v_str(sb, &o, sn, nm, sizeof(nm));
        ty = get32(sb + e + 4);
        if (get32(sb + e + 8))
            v_str(sb, &o, sn, rm, sizeof(rm));
        if ((ty & 0x80000000UL) && !vall)
            continue;
        k = slen(nm);
        if (!vall && k && nm[k - 1] == '$')
            continue;
        pad(nm, 13);
        out(" ");
        ty &= 0xFF;
        pad(ty == 0 ? "Platte" : ty == 1 ? "Drucker" : ty == 3 ? "IPC" : "Ger\x84t", 8);
        line[0] = 0;
        for (k = 2; k < 26; k++)        /* mit NET USE verbunden?         */
            if (!fapi_call(FAPI_UFS, UFS_INFO, k, (unsigned)&rg)) {
                scopy(a1, "\\\\", sizeof(a1));
                scopy(a1 + 2, host, sizeof(a1) - 2);
                n = slen(a1);
                a1[n++] = '\\';
                scopy(a1 + n, nm, sizeof(a1) - n);
                if (same_full(rg.name, a1)) {
                    line[0] = (char)('A' + k);
                    line[1] = ':';
                    line[2] = 0;
                    break;
                }
            }
        pad(line, 15);
        out(rm);
        out("\r\n");
    }
    out("Der Befehl wurde erfolgreich ausgef\x81hrt.\r\n");
}

static char sp[FAPI_PATHLEN], sp2[FAPI_PATHLEN];
static unsigned h;                      /* READ: Daten ab rx + h          */

/* Netzdrucker (--serve LPTn:): ein Auftrag beim Server = eine Datei auf
   der Druckfreigabe (Samba/Windows drucken sie beim Schliessen). Je
   Handle des Kernels ein Auftrag (pk = Kennung), Ende beim Schliessen
   des Handles, beim Wechsel auf ein anderes Handle oder nach PTMO
   Sekunden ohne Daten (DOS-Programme halten LPTn offen, wie NT). */
#define PTMO 15
static unsigned pj;                     /* Handle des Auftrags, 0 = keiner */
static unsigned long pk, pp;            /* Kennung, Stelle                */

static void prn_end(void)
{
    if (pj && hget(pj))
        c_close();
    if (pj)
        hu[pj - 1] = 0;
    pj = 0;
}

static int prn_begin(void)
{
    u32 st;
    if (pj && pk == rq.h)
        return 0;
    TOF(hseg, WOFF, BODY + 48, rq.len); /* Daten retten: CREATE und CLOSE */
                                        /* benutzen denselben Puffer      */
    prn_end();
    rdir[0] = 0;
    c_share = 7;
    st = c_open("AT-DOS", 0x0012019FUL, 5, 0x40, 0, 0);
    FROMF(BODY + 48, hseg, WOFF, rq.len);
    if (st)
        return ierr(st);
    if (!(pj = hnew("AT-DOS", 1))) {
        c_close();
        return IFS_FULL;
    }
    pk = rq.h;
    pp = 0;
    return 0;
}

#ifdef FAPI32
static u32 fs_kb(const u8 *n, u32 unit)  /* n Einheiten in KB             */
{
    uint64_t v = (uint64_t)get32(n + 4) << 32 | get32(n);
    v = unit >= 1024 ? v * (unit >> 10) : v >> 1;
    return v >> 32 ? 0xFFFFFFFFUL : (u32)v;
}
#endif
static int read_send(u32 pos, unsigned n)       /* READ auf fid            */
{
    cr_zero(BODY, 48);
    BODY[0] = 49;
    BODY[2] = 0x50;
    put32(BODY + 4, n);
    put32(BODY + 8, pos);
    BODY[12] = (u8)rs[ra_c].hi;
    cr_cpy(BODY + 16, fid, 16);
    return smb_send(C_READ, 49);
}

/* READ fuer das System: Handle hd, Stelle pos, n Byte. Antwort danach in rx,
   auch wenn sie vorausgelesen war -> NT-Status */
static u32 ra_read(unsigned hd, u32 pos, unsigned n)
{
    unsigned k, f, a, now = (unsigned)DosQTicks();
    u32 st;
    for (f = 0; f < RA_S; f++)          /* geht eine Folge weiter?        */
        if (rs[f].run && rs[f].h == hd && rs[f].hi == rq.n && rs[f].end == pos)
            break;
    for (k = 0; k < RA_N; k++)
        if ((ra[k].state == RS_SENT || ra[k].state == RS_HERE) && ra[k].pos == pos &&
            rs[ra[k].s].h == hd && rs[ra[k].s].hi == rq.n) {
            f = ra[k].s;                /* auch mit einem Sprung nach vorn */
            break;
        }
    if (f == RA_S) {                    /* neue: statt der aeltesten      */
        for (a = f = 0; a < RA_S; a++)
            if (!rs[a].run || (rs[f].run && now - rs[a].t > now - rs[f].t))
                f = a;
        ra_drops(f);
        rs[f].h = (u8)hd;
        rs[f].hi = rq.n;
        rs[f].nx = pos + n;
        rs[f].cap = RA_N;
    } else
        for (a = 0; a < RA_N; a++)      /* uebersprungen                  */
            if (ra[a].s == f && ra[a].pos < pos && ra[a].state != RS_FREE)
                ra[a].state = ra[a].state == RS_HERE ? RS_FREE : RS_VOID;
    ra_c = f;
    rs[f].run++;
    rs[f].t = now;
    rs[f].end = pos + n;
    if (k < RA_N) {
        a = now - ra[k].t;
        if (a < RA_OLD / 4)
            rs[f].cap += rs[f].cap < RA_N;
        else if (a > RA_OLD / 2)
            rs[f].cap -= rs[f].cap > 2;
        if (n != CHUNK || a >= RA_OLD) {
            rs[f].cap = (rs[f].cap >> 1) + 1;
            ra_drops(f);
            k = RA_N;
            rs[f].run = 1;
            rs[f].nx = pos + n;
        }
    }
    if (rs[f].end < n)                  /* 4-GB-Grenze: neue Folge danach */
        rs[f].run = 0;
    if (k < RA_N && ra[k].state == RS_HERE) {
        FROMF(rx + 80, RSEG(k), ROFF(k), ra[k].len);
        RB[2] = 80;
        put32(RB + 4, ra[k].len);
        rxn = 80 + ra[k].len;
        ra[k].state = RS_FREE;
        return S_OK;
    }
    if (k < RA_N) {
        ra[k].state = RS_FREE;
        st = smb_recv(C_READ, ra[k].id);
        if (lost || !st || st == S_EOF)
            return st;
    }
    if (rs[f].nx - pos < n)
        rs[f].nx = pos + n;             /* war schon verworfen            */
    return read_send(pos, n) ? 0xFFFFFFFFUL : smb_recv(C_READ, msgid - 1);
}

/* nach der Antwort: die naechsten READ schon losschicken (fid steht noch) */
static void ra_more(void)
{
    unsigned k, f = ra_c, d, m = 0, fr = 0, now = (unsigned)DosQTicks();
    for (k = 0; k < RA_S; k++)          /* teilen: wer las zuletzt auch?  */
        m += rs[k].run > 1 && now - rs[k].t < 25;
    m = m > 1 ? ra_max / m : ra_max;
    d = rs[f].run < 2 ? 0 : rs[f].run - 1;
    if (d > rs[f].cap)
        d = rs[f].cap;
    if (d > m)
        d = m;
    for (k = 0; k < RA_N; k++) {
        if (ra[k].state == RS_HERE && now - ra[k].t >= RA_OLD)
            ra[k].state = RS_FREE;      /* holt keiner mehr               */
        if (ra[k].state == RS_FREE)
            fr += k < ra_max;
        else if (ra[k].s == f && d)
            d--;
    }
    if (d > fr)                         /* Platz: was gerade ruht, weg    */
        for (k = 0; k < RA_S; k++)
            if (now - rs[k].t >= 25)
                ra_drops(k);
    for (k = 0; k < ra_max && d; k++) {
        if (ra[k].state != RS_FREE)
            continue;
        if (cred < 3 || rs[f].nx >= hsz[rs[f].h - 1] || rs[f].nx > 0xFFFF0000UL)
            return;
        if (read_send(rs[f].nx, CHUNK))
            return;                     /* merkt der naechste Auftrag     */
        ra[k].id = msgid - 1;
        ra[k].pos = rs[f].nx;
        ra[k].t = now;
        ra[k].s = (u8)f;
        ra[k].state = RS_SENT;
        rs[f].nx += CHUNK;
        d--;
    }
}

static struct fapi_ufsreq rq0;          /* der Auftrag, wie er kam        */
static unsigned kept;                   /* seine Daten liegen bei WOFF    */

/* Daten eines WRITE retten, bevor etwas anderes BODY benutzt */
static void keep(void)
{
    if (kept || rq0.op != UFSOP_WRITE)
        return;
    kept = 1;
    TOF(hseg, WOFF, BODY + 48, rq0.len);
}

static void unkeep(void)
{
    if (kept)
        FROMF(BODY + 48, hseg, WOFF, rq0.len);
}

static int write_send(u32 pos, unsigned n)      /* WRITE auf fid, Daten ab */
{                                               /* BODY + 48               */
    cr_zero(BODY, 48);
    BODY[0] = 49;
    put16(BODY + 2, 64 + 48);
    put32(BODY + 4, n);
    put32(BODY + 8, pos);
    cr_cpy(BODY + 16, fid, 16);
    return smb_send(C_WRITE, 48 + n);
}

/* die aelteste ist fertig: auf ihre Antwort warten -> 1 Verbindung weg */
static int w_reap(void)
{
    u32 st;
    if (wb[wb_a].state == WS_SENT) {
        st = smb_recv(C_WRITE, wb[wb_a].id);
        if (lost)
            return 1;
        w_eval(wb_a, st);
    }
    wb_a = w_ix(1);
    wb_n--;
    return 0;
}

/* Gesammeltes losschicken: volle, mit all auch die angefangene. Benutzt BODY */
static int w_push(int all)
{
    unsigned i, k;
    for (i = 0; i < wb_n; i++) {
        k = w_ix(i);
        if (wb[k].state != WS_HAVE || (!all && wb[k].len < CHUNK && i == wb_n - 1))
            continue;
        if (!hget(wb[k].h + 1)) {       /* nach Wiederverbinden nicht da  */
            if (!werr[wb[k].h])
                werr[wb[k].h] = IFS_ERR;
            wb[k].state = WS_DONE;
            continue;
        }
        while (cred < 2 && i) {         /* der Server nimmt gerade nichts */
            if (w_reap())
                return 1;
            i--;
        }
        FROMF(BODY + 48, RSEG(k), ROFF(k), wb[k].len);
        if (write_send(wb[k].pos, wb[k].len))
            return 1;
        wb[k].id = msgid - 1;
        wb[k].state = WS_SENT;
    }
    return 0;
}

static int w_drain(void)                /* alles schreiben und abwarten   */
{
    if (wb_n) {
        keep();
        if (w_push(1))
            return 1;
        while (wb_n)
            if (w_reap())
                return 1;
    }
    return 0;
}

/* Server nicht mehr zu erreichen: was noch fehlt, ist verloren */
static void w_fail(void)
{
    unsigned i, k;
    for (i = 0; i < wb_n; i++) {
        k = w_ix(i);
        if (wb[k].state != WS_DONE && !werr[wb[k].h])
            werr[wb[k].h] = IFS_ERR;
    }
    wb_n = 0;
    wdead = 0;
}

/* Platz beim Server in KB; rq.pos = Byte, gekappt */
static u32 w_room;                      /* noch ohne Nachfrage, KB        */
static unsigned w_roomt;
#define W_ROOM  2048                    /* darunter wird sofort geschrieben */
static u32 srv_space(u32 *bytes);

/* WRITE annehmen -> 1 angenommen, 0 nicht (dann ist alles Fruehere
   geschrieben), -1 Verbindung weg */
static int w_put(void)
{
    unsigned hd = (unsigned)rq.h - 1, k, n = rq.len, at = 0, m;
    u32 pos = rq.pos;
    if (!wb_max || (srv & 0x80) || !n || n > CHUNK || !hget(rq.h) || (hsh[hd] & 2))
        return w_drain() ? -1 : 0;
    if (!ra_mem(w_ix(wb_n)))
        return w_drain() ? -1 : 0;
    k = w_ix(wb_n - 1);
    if (wb_n && (wb[k].h != hd || wb[k].pos + wb[k].len != pos))
        if (w_drain())                  /* Reihenfolge wahren             */
            return -1;
    if ((unsigned)DosQTicks() - w_roomt >= (w_room < W_ROOM + 16 ? 100U : 1000U)) {
        keep();
        w_room = srv_space(0);
        if (lost)
            return -1;
        w_roomt = (unsigned)DosQTicks();
    }
    if (w_room < W_ROOM + 16)
        return w_drain() ? -1 : 0;
    /* reicht der Platz in der angefangenen nicht, muss eine frei sein */
    if (wb_n == wb_max && (wb[k].state != WS_HAVE || wb[k].len + n > CHUNK)) {
        if (wb[wb_a].state == WS_HAVE) {        /* nach Wiederverbinden   */
            keep();
            if (w_push(0))
                return -1;
        }
        if (w_reap())
            return -1;
    }
    if (werr[hd])
        return 0;
    unkeep();
    while (at < n) {
        k = w_ix(wb_n - 1);
        if (!wb_n || wb[k].state != WS_HAVE || wb[k].len >= CHUNK) {
            k = w_ix(wb_n++);
            wb[k].state = WS_HAVE;
            wb[k].h = (u8)hd;
            wb[k].pos = pos + at;
            wb[k].len = 0;
        }
        m = CHUNK - wb[k].len;
        if (m > n - at)
            m = n - at;
        TOF(RSEG(k), ROFF(k) + wb[k].len, BODY + 48 + at, m);
        wb[k].len += m;
        at += m;
    }
    w_room -= 1 + (n >> 10);
    return 1;
}

/* freier Platz beim Server in KB (0 = nicht zu erfahren); *bytes gekappt */
static u32 srv_space(u32 *bytes)
{
    u32 kb = 0;
    rdir[0] = 0;
    if (bytes)
        *bytes = 0x7FFFFFFFUL;
    if (c_open(0, 0x00100081UL, 1, 1, 0, 0) == 0) {
        cr_zero(BODY, 40);
        BODY[0] = 41;
        BODY[2] = 2;            /* Dateisystem                    */
        BODY[3] = 3;            /* FileFsSizeInformation          */
        put32(BODY + 4, 24);
        cr_cpy(BODY + 24, fid, 16);
        if (smb(0x10, 41) == S_OK) {
            u8 *b = rx + get16(RB + 2);
            unsigned long au = get32(b + 8), sc = get32(b + 16),
                          bs = get32(b + 20);
            unsigned long fb = au, hi = get32(b + 12), lo = au;
            int e = -10;            /* KB = frei * sc * bs / 1024     */
            while (sc > 1 && fb < 0x40000000UL) { fb <<= 1; sc >>= 1; }
            while (bs > 1 && fb < 0x40000000UL) { fb <<= 1; bs >>= 1; }
            if (hi || sc > 1 || bs > 1)
                fb = 0x7FFFFFFFUL;
            if (bytes)
                *bytes = fb;
            for (sc = get32(b + 16); sc > 1; sc >>= 1)
                e++;
            for (bs = get32(b + 20); bs > 1; bs >>= 1)
                e++;
            for (; e < 0; e++) {    /* 64 Bit hi:lo schieben          */
                lo = (lo >> 1) | (hi << 31);
                hi >>= 1;
            }
            for (; e > 0 && !(hi & 0x80000000UL); e--) {
                hi = (hi << 1) | (lo >> 31);
                lo <<= 1;
            }
            kb = (hi || e) ? 0xFFFFFFFFUL : lo;
        }
        c_close();
    }
    return kb;
}

/* einen Auftrag (rq) erledigen */
static void op(void)
{
    u32 st, sz;
    unsigned at, n;
    int w;
    rq.status = 0;
    h = 0;
    if (wdead) {                        /* gleich neu verbinden           */
        lost = 1;
        return;
    }
    if (rq.op != UFSOP_WRITE && w_drain())
        return;
    if (rq.op != UFSOP_READ && rq.op != UFSOP_OPEN && rq.op != UFSOP_READDIR &&
        rq.op != UFSOP_STAT && rq.op != UFSOP_SPACE && rq.op != UFSOP_LABEL &&
        rq.op != UFSOP_NAMEPATH)
        ra_drop();                      /* aendert etwas (oder sperrt)    */
    switch (rq.op) {
    case UFSOP_OPEN:
        kpath(rq.path, sp, 0);
        rdir[0] = 0;
        c_share = share_of(rq.mask);
        n = rq.mask & 0x80 || (rq.mask & 3);    /* alte Art: RW versuchen */
        st = n ? c_open(sp, 0x0012019FUL, 1, 0x40, &sz, &at) : 0xC0000022UL;
        if (st == 0xC0000022UL && (rq.mask & 0x80 || !(rq.mask & 3))) {
            n = 0;
            st = c_open(sp, 0x00120089UL, 1, 0x40, &sz, &at);
        }
        if (st) {
            c_share = 7;
            rq.status = ierr(st);
            break;
        }
        if (!(rq.h = hnew(sp, n))) {
            c_close();
            rq.status = IFS_FULL;
            break;
        }
        c_share = 7;
        hsz[(unsigned)rq.h - 1] = sz;
#ifdef FAPI32
        info(RB + 24, RB + 48, at);
#else
        rq.size = sz;
        rq.pos = szl;
        rq.n = (unsigned)szh;
        rq.attr = at & 0x37;
#endif
        break;
    case UFSOP_CREATE:
        kpath(rq.path, sp, 0);
        with_orig(sp, rq.path2);
        rdir[0] = 0;
        c_share = share_of(rq.mask | 2);
#ifdef FAPI32
        st = c_open(sp, 0x0012019FUL, 2, 0x40, 0, 0);   /* nur neu       */
#else
        st = c_open(sp, 0x0012019FUL, 5, 0x40, 0, 0);
#endif
        if (st) {
            c_share = 7;
            rq.status = ierr(st);
            break;
        }
        lcnt = LNO;
        if (!(rq.h = hnew(sp, 1))) {
            c_close();
            rq.status = IFS_FULL;
        } else
            hsz[(unsigned)rq.h - 1] = 0;
        c_share = 7;
        break;
    case UFSOP_READ:
        if (!hget(rq.h)) {
            rq.status = IFS_ERR;
            break;
        }
        n = rq.len > CHUNK ? CHUNK : rq.len;
        st = ra_read((unsigned)rq.h, rq.pos, n);
        if (st == S_EOF) {              /* nichts gelesen                 */
            rq.len = 0;
            break;
        }
        if (st) {
            rq.status = ierr(st);
            break;
        }
        if (get32(RB + 4) > n || !in_rx(RB[2], get32(RB + 4))) {
            rq.status = IFS_ERR;
            break;
        }
        rq.len = (unsigned)get32(RB + 4);
        h = RB[2];                  /* Daten ab rx + h                */
        break;
    case UFSOP_WRITE:
        if (srv & 0x80) {           /* Drucker: in den Auftrag        */
            if ((rq.status = prn_begin()) != 0) {
                rq.len = 0;
                break;
            }
            rq.h = pj;
            rq.pos = pp;
        } else {
            w = w_put();
            if (w < 0)
                break;
            n = (unsigned)rq.h - 1;
            if (rq.h && rq.h <= 32 && werr[n]) {
                rq.status = werr[n];    /* frueher Angenommenes ging     */
                werr[n] = 0;            /* verloren: jetzt melden         */
                rq.len = 0;
                h = 0xFFFF;
                break;
            }
            if (w) {
                rq.mask = UFS_LAZY;
                h = 0xFFFF;
                break;
            }
            if (encr)                   /* verschluesselt an Ort und Stelle */
                keep();
            unkeep();
        }
        if (!hget(rq.h)) {
            rq.status = IFS_ERR;
            break;
        }
        n = rq.len;                 /* Daten stehen schon ab BODY+48  */
        st = write_send(rq.pos, n) ? 0xFFFFFFFFUL : smb_recv(C_WRITE, msgid - 1);
        if (st) {
            rq.status = ierr(st);
            rq.len = 0;
        } else
            rq.len = get32(RB + 4) < n ? (unsigned)get32(RB + 4) : n;
        pp += rq.len;
        h = 0xFFFF;                 /* keine Daten zurueck            */
        break;
    case UFSOP_CLOSE:
        if (srv & 0x80) {           /* Drucker: Auftrag dieses Handles */
            if (pj && pk == rq.h)
                prn_end();
            break;
        }
        if (rq.h && rq.h <= 32 && hu[(unsigned)rq.h - 1] == 2)
            hu[(unsigned)rq.h - 1] = 0;     /* nach Wiederverbinden verloren */
        if (!hget(rq.h))
            break;
        if (rq.mask) {
            cr_zero(BODY, 32 + 40);
            if (rq.mask & 2)
                fat2ft(rq.date, rq.time, BODY + 32 + 16);
            if (rq.mask & 1)
                put32(BODY + 32 + 32, rq.attr ? (u32)(rq.attr & 0x27) : 0x80);
            setinfo(4, 40);
        }
        st = c_close();
        if (st == S_OK)
            info(RB + 24, RB + 48, get16(RB + 56));
        else if (!lost && hacc[(unsigned)rq.h - 1])
            rq.status = ierr(st);
        if (!lost)                      /* sonst noch einmal (reconnect)  */
            hu[(unsigned)rq.h - 1] = 0;
        lcnt = LNO;
        break;
    case UFSOP_READDIR:
        kpath(rq.path, sp, 0);
        /* neue Aufzaehlung: was andere Rechner geaendert haben, soll zu
           sehen sein; mitten in einer bleibt die Liste, wie sie ist */
        if (!rq.n && (unsigned)DosQTicks() - lst_t > LST_OLD)
            lcnt = LNO;
        if (lst_load(sp) || rq.n >= lcnt) {
            rq.status = -1;
            break;
        }
        {
            u8 __far *r;
            unsigned k;
            u32 o = lst_at(rq.n);
            r = LREC(o);
            cr_zero(&ide, sizeof(ide));
            for (k = 0; k < r[9] && k < IFS_NAMELEN - 1; k++)
                ide.name[k] = r[23 + k];
            ide.attr = r[0] & 0x37;
            ide.size = r[1] | (u32)r[2] << 8 | (u32)r[3] << 16 | (u32)r[4] << 24;
            ide.date = r[5] | r[6] << 8;
            ide.time = r[7] | r[8] << 8;
            for (k = 0; k < 13; k++)
                ide.sname[k] = r[10 + k];
        }
        rq.len = sizeof(ide);
        break;
    case UFSOP_STAT:
        kpath(rq.path, sp, 0);
        rdir[0] = 0;
        st = c_open(sp, 0x00100080UL, 1, 0, 0, &at);
        if (st) {
#ifdef FAPI32
            rq.status = ierr(st);
#else
            rq.status = -1;
#endif
            break;
        }
        info(RB + 24, RB + 48, at);
        c_close();
        break;
    case UFSOP_REMOVE:
    case UFSOP_RMDIR:
        kpath(rq.path, sp, 0);
        rdir[0] = 0;
        st = c_rm(sp, rq.op == UFSOP_RMDIR);
        if (st)
            rq.status = ierr(st);
        lcnt = LNO;
        break;
    case UFSOP_MKDIR:
        kpath(rq.path, sp, 0);
        with_orig(sp, rq.path2);
        rdir[0] = 0;
        st = c_open(sp, 0x00100081UL, 2, 1, 0, 0);
        if (st)
            rq.status = ierr(st);
        else
            c_close();
        lcnt = LNO;
        break;
    case UFSOP_MOVE:
        kpath(rq.path, sp, 0);
        kpath(rq.path2, sp2, 0);
        with_orig(sp2, rq.path2 + slen(rq.path2) + 1);
        rdir[0] = 0;
        st = c_open(sp, 0x00110080UL, 1, 0, 0, 0);
        if (st) {
            rq.status = ierr(st);
            break;
        }
        n = to16(sp2, ub, 280);
        cr_zero(BODY, 32 + 20);
        for (h = 0; h < n; h++)
            put16(BODY + 32 + 20 + 2 * h, ub[h]);
        put32(BODY + 32 + 16, 2 * n);
#ifdef FAPI32
        BODY[32] = rq.mask & 1;         /* Ziel ersetzen                 */
#endif
        st = setinfo(10, 20 + 2 * n);
        c_close();
        if (st)
            rq.status = ierr(st);
        h = 0;
        lcnt = LNO;
        break;
    case UFSOP_SPACE:
#ifdef FAPI32
        rdir[0] = 0;
        rq.pos = 0x7FFFFFFFUL;
        if (c_open(0, 0x00100081UL, 1, 1, 0, 0) == 0) {
            cr_zero(BODY, 40);
            BODY[0] = 41;
            BODY[2] = 2;            /* Dateisystem                    */
            BODY[3] = 3;            /* FileFsSizeInformation          */
            put32(BODY + 4, 24);
            cr_cpy(BODY + 24, fid, 16);
            if (smb(0x10, 41) == S_OK) {
                u8 *b = rx + get16(RB + 2);
                rq.h = fs_kb(b, get32(b + 16) * get32(b + 20));
                rq.size = fs_kb(b + 8, get32(b + 16) * get32(b + 20));
                rq.pos = rq.size >> 21 ? 0x7FFFFFFFUL : rq.size << 10;
            }
            c_close();
        }
#else
        rq.size = srv_space(&rq.pos);
#endif
        break;
    case UFSOP_SETINFO:
#ifdef FAPI32
        n = hget(rq.h);                 /* offen: Schreibzeit gehoert dazu */
#else
        n = 0;
#endif
        kpath(rq.path, sp, 0);
        rdir[0] = 0;
        st = n ? S_OK : c_open(sp, 0x00100180UL, 1, 0, 0, 0);
        if (st) {
            rq.status = ierr(st);
            break;
        }
        cr_zero(BODY, 32 + 40);
        if (rq.mask & 2)
            fat2ft(rq.date, rq.time, BODY + 32 + 16);
        if (rq.mask & 1)
            put32(BODY + 32 + 32, rq.attr ? (u32)(rq.attr & 0x27) : 0x80);
        st = setinfo(4, 40);
        if (n) {                        /* FileNetworkOpenInformation    */
            cr_zero(BODY, 40);
            BODY[0] = 41;
            BODY[2] = 1;
            BODY[3] = 34;
            put32(BODY + 4, 56);
            cr_cpy(BODY + 24, fid, 16);
            if (!st && (st = smb(0x10, 41)) == S_OK) {
                u8 *b = rx + get16(RB + 2);
                info(b + 16, b + 40, get16(b + 48));
            }
        } else if (c_close() == S_OK)
            info(RB + 24, RB + 48, get16(RB + 56));
        if (st)
            rq.status = ierr(st);
        lcnt = LNO;
        break;
    case UFSOP_LABEL:
        for (n = 0; n < 11 && share[n]; n++)
            sp[n] = up(share[n]);
        sp[n] = 0;
        rq.len = 12;
        break;
    case UFSOP_NAMEPATH:
        kpath(rq.path, sp + 1, rq.shortn ? 1 : 2);
        sp[0] = '\\';
        rq.len = FAPI_PATHLEN > IFS_PATHLEN ? IFS_PATHLEN : FAPI_PATHLEN;
        break;
    case UFSOP_LOCK:                    /* Bereichssperre (SMB2 LOCK)     */
        if (!hget(rq.h)) {
            rq.status = IFS_ERR;
            break;
        }
        cr_zero(BODY, 48);
        BODY[0] = 48;
        BODY[2] = 1;                    /* eine Sperre                    */
        cr_cpy(BODY + 8, fid, 16);
        put32(BODY + 24, rq.pos);
        put32(BODY + 32, rq.size);
        put32(BODY + 40, rq.mask & LOCK_UNLOCK ? 4UL :          /* UNLOCK */
              (rq.mask & LOCK_SHARED ? 1UL : 2UL) | 0x10UL);    /* sofort */
        st = smb(C_LOCK, 48);
        if (st == 0xC000007EUL)         /* RANGE_NOT_LOCKED               */
            rq.status = IFS_LOCKED;
        else if (st)
            rq.status = ierr(st);
        break;
    case UFSOP_SYNC:                    /* geschrieben ist schon (w_drain) */
        if (rq.h && rq.h <= 32) {
            rq.status = werr[(unsigned)rq.h - 1];
            werr[(unsigned)rq.h - 1] = 0;
        }
        break;
    case UFSOP_TRUNC:
        if (!hget(rq.h)) {
            rq.status = IFS_ERR;
            break;
        }
        cr_zero(BODY, 40);
        put32(BODY + 32, rq.size);
        st = setinfo(20, 8);
        if (st)
            rq.status = ierr(st);
        break;
    default:
        rq.status = IFS_ERR;
    }
}

/* Wiederverbinden: Sitzung und Freigabe neu, offene Dateien wieder
   oeffnen (Pfad und Zugriff je Handle im Segment hseg) -> 0 ok */
static int reconnect(void)
{
    static char pp[FAPI_PATHLEN];
    unsigned i, k;
    u32 st;
    char __far *q;
    lcnt = LNO;
    if (sconnect())
        return 1;
    rdir[0] = 0;
    for (i = 0; i < 32; i++) {
        if (hu[i] != 1)                 /* frei oder schon verloren       */
            continue;
        q = (char __far *)MK_FP(hseg, i * HREC);
        for (k = 0; k < FAPI_PATHLEN - 1 && q[k]; k++)
            pp[k] = q[k];
        pp[k] = 0;
        c_share = hsh[i];
        st = c_open(pp, hacc[i] ? 0x0012019FUL : 0x00120089UL, 1, 0x40, 0, 0);
        c_share = 7;
        if (st) {
            hu[i] = 2;                  /* nicht wieder da: Fehler je Zugriff */
            continue;
        }
        cr_cpy(hf[i], fid, 16);
    }
    lost = 0;
    recon = UFSI_RECON;
    return 0;
}

/* alles Angenommene schreiben, ohne dass ein Auftrag wartet. Geht es nicht,
   bleibt es liegen: der naechste Auftrag oder die naechste Frist versucht es
   wieder, erst der Auftrag gibt auf */
static void w_idle(void)
{
    if (!wb_n)
        return;
    rq0.op = UFSOP_IDLE;                /* keine Daten zu retten          */
    lost = wdead;
    if ((lost || w_drain()) && (reconnect() || w_drain()))
        wdead = 1;
}

#ifdef FAPI32
/* eine Weile kein Auftrag: Speicher zurueckgeben */
static void ra_idle(void)
{
    unsigned k, now = (unsigned)DosQTicks();
    for (k = 0; k < RA_N; k++)
        if (ra[k].state == RS_HERE) {
            if (now - ra[k].t < RA_OLD)
                return;
            ra[k].state = RS_FREE;
        }
    if (wb_n)
        return;
    for (k = 0; k < RA_N; k += 4)
        if (RSEG(k)) {
            DosFreeSeg(RSEG(k));
            RSEG(k) = 0;
        }
    ra_held = 0;
}
#endif

static void serve(void)
{
    static unsigned weg, wann;          /* Server weg: nicht je Auftrag
                                           neu auf ihn warten             */
    static struct fapi_meminfo mi;
    unsigned k;
    DosMemInfo(&mi);
#ifdef FAPI32                           /* so viel, wie der Empfangspuffer der
                                           Verbindung fasst (net/sock.c); beim
                                           Schreiben muss ein CLOSE alles in
                                           30 s beim Server haben         */
    ra_max = mi.total_kb32 >= 120000UL ? 30 : mi.total_kb32 >= 60000UL ? 8 : 2;
    wb_max = ra_max < 16 ? ra_max : 16;
#else
    ra_max = mi.total_kb32 >= 64000UL ? RA_N : mi.total_kb32 >= 32000UL ? 12 : 3;
    wb_max = ra_max < WB_N ? ra_max : WB_N;
#endif
    for (;;) {
        rq.n = pj ? PTMO : 1;           /* Drucker: Frist fuer den Auftrag */
#ifdef FAPI32
        if (fapi_call(FAPI_UFS, pj || ra_held ? UFS_GETT : UFS_GET, (unsigned)&rq,
#else
        if (fapi_call(FAPI_UFS, pj || wb_n ? UFS_GETT : UFS_GET, (unsigned)&rq,
#endif
                      (unsigned)(BODY + 48)))
            break;
        if (rq.op == UFSOP_IDLE) {      /* lange nichts: Auftrag drucken  */
            prn_end();
            w_idle();
#ifdef FAPI32
            ra_idle();
#endif
            continue;
        }
        if (rq.op == UFSOP_QUIT) {
            prn_end();
            w_idle();
            break;
        }
        cr_cpy(&rq0, &rq, sizeof(rq));
        lost = 0;
        /* Daten retten: sconnect braucht tx, und verschluesselt wird an Ort
           und Stelle - dann muss es vor dem Senden sein (op, prn_begin
           rettet selbst) */
        kept = 0;
        if (encr && (srv & 0x80))
            keep();
        op();
        if (lost) {                     /* Verbindung weg: neu und einmal wiederholen */
            keep();
            if (weg && DosQTicks() - wann < 500)
                k = 1;
            else {
                k = weg = reconnect() != 0;
                wann = DosQTicks();
            }
            if (!k) {
                cr_cpy(&rq, &rq0, sizeof(rq));
                unkeep();
                op();
                if (lost) {             /* schon wieder weg               */
                    w_fail();
                    rq.len = 0;
                    if (rq0.op != UFSOP_CLOSE)
                        rq.status = IFS_LINK;
                }
                if (rq0.op == UFSOP_CLOSE && rq0.h && rq0.h <= 32)
                    hu[(unsigned)rq0.h - 1] = 0;
            } else {
                w_fail();
                cr_cpy(&rq, &rq0, sizeof(rq));
                rq.status = IFS_LINK;
                rq.len = 0;
                if (rq.op == UFSOP_CLOSE && rq.h && rq.h <= 32) {
                    hu[(unsigned)rq.h - 1] = 0; /* Server weg: Handle ist ohnehin zu */
                    rq.status = 0;
                }
            }
        }
        if (rq0.op == UFSOP_CLOSE && rq0.h && rq0.h <= 32) {
            k = (unsigned)rq0.h - 1;
            if (werr[k]) {
                rq.status = werr[k];
                rq.mask = UFS_LOST;
            }
            werr[k] = 0;
        }
        rq.shortn = dialect << 4 | recon | (encr ? UFSI_ENCR : 0) | (signing ? UFSI_SIGN : 0) |
                    (salg & UFSI_GMAC);
        recon = 0;
        if (rq.op == UFSOP_READDIR && !rq.status)
            fapi_call(FAPI_UFS, UFS_PUT, (unsigned)&rq, (unsigned)&ide);
        else if ((rq.op == UFSOP_LABEL || rq.op == UFSOP_NAMEPATH) && !rq.status)
            fapi_call(FAPI_UFS, UFS_PUT, (unsigned)&rq, (unsigned)sp);
        else if (rq.op == UFSOP_READ && !rq.status && h)
            fapi_call(FAPI_UFS, UFS_PUT, (unsigned)&rq, (unsigned)(rx + h));
        else {
            if (rq.op != UFSOP_WRITE)
                rq.len = 0;
            fapi_call(FAPI_UFS, UFS_PUT, (unsigned)&rq, 0);
        }
        if (rq.op == UFSOP_READ && !rq.status && rq.len == CHUNK && !lost)
            ra_more();                  /* solange das Programm schreibt  */
        if (wb_n && !wdead && w_push(0))
            wdead = 1;                  /* solange es das Naechste holt   */
    }
}

/* Verbindung aufbauen: Socket, NEGOTIATE, Anmeldung, TREE_CONNECT -> 0
   oder Meldung. Auch zum Wiederverbinden (alter Socket wird geschlossen). */
static const char *sconnect(void)
{
    unsigned k, n;
    u32 st;
    if (sock != 0xFFFF)
        DosClose(sock);
    sock = 0xFFFF;
    msgid = 0;
    cred = 1;
    ra_reset();
    wdead = 0;
    for (k = 0; k < wb_max; k++)        /* Unbestaetigtes noch einmal     */
        if (wb[k].state == WS_SENT)
            wb[k].state = WS_HAVE;
    signing = 0;
    dialect = 0;
    cipher = 0;
    salg = 1;
    encr = 0;
    nctr = 0;
    cr_zero(pih, 64);
    tls_random(npre, 8);
    cr_zero(sess, 8);
    cr_zero(tree, 4);
    so.family = AF_INET6;
    so.type = SOCK_STREAM;
    sock = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(sock)) {
        sock = 0xFFFF;
        return "Kein Netz (TCPIP.SYS fehlt) oder kein Socket frei.";
    }
    io.addr.len = 28;
    io.addr.family = AF_INET6;
    io.addr.port = htons(port);
    for (k = 0; k < 16; k++)
        io.addr.a6[k] = ad[k];
    io.h = sock;
    io.timeout = srv ? 10000u : TMO;
    if (DosNet(NET_CONNECT, &io, sizeof(io)))
        return "Verbinden fehlgeschlagen (Port 445).";

    /* NEGOTIATE: 2.0.2, 2.1, 3.0, 3.0.2, 3.1.1; Kontexte fuer 3.1.1 ab
       Offset 112: Vorab-Pruefsumme SHA-512 mit Salz, Verschluesselung
       AES-128-GCM/-CCM vor AES-256-GCM/-CCM (128 ist auf dem 386 schneller),
       Signatur AES-GMAC vor AES-CMAC */
    cr_zero(BODY, 136);
    BODY[0] = 36;
    BODY[2] = 5;
    BODY[4] = 1;                        /* signieren moeglich            */
    BODY[8] = 0x40;                     /* Capabilities: ENCRYPTION      */
    tls_random(cgd, 16);                /* ClientGuid                    */
    cr_cpy(BODY + 12, cgd, 16);
    put32(BODY + 28, 64 + 48);          /* NegotiateContextOffset        */
    BODY[32] = 3;
    put16(BODY + 36, 0x0202);
    put16(BODY + 38, 0x0210);
    put16(BODY + 40, 0x0300);
    put16(BODY + 42, 0x0302);
    put16(BODY + 44, 0x0311);
    BODY[48] = 1;                       /* PREAUTH_INTEGRITY_CAPABILITIES */
    BODY[50] = 38;
    BODY[56] = 1;                       /* ein Verfahren                 */
    BODY[58] = 32;                      /* Salz                          */
    BODY[60] = 1;                       /* SHA-512                       */
    tls_random(BODY + 62, 32);
    BODY[96] = 2;                       /* ENCRYPTION_CAPABILITIES       */
    BODY[98] = 10;
    BODY[104] = 4;
    BODY[106] = 2;                      /* AES-128-GCM                   */
    BODY[108] = 1;                      /* AES-128-CCM                   */
    BODY[110] = 4;                      /* AES-256-GCM                   */
    BODY[112] = 3;                      /* AES-256-CCM                   */
    BODY[120] = 8;                      /* SIGNING_CAPABILITIES          */
    BODY[122] = 6;
    BODY[128] = 2;
    BODY[130] = 2;                      /* AES-GMAC                      */
    BODY[132] = 1;                      /* AES-CMAC                      */
    if (smb2only) {                     /* nur 2.0.2/2.1, keine Kontexte */
        BODY[2] = 2;
        put32(BODY + 28, 0);
        BODY[32] = 0;
        st = smb(C_NEG, 40);
    } else
        st = smb(C_NEG, 134);
    if (st != S_OK)
        return "Server spricht kein SMB2/SMB3.";
    dialect = get16(RB + 4);
    signing = (get16(RB + 2) & 2) != 0;
    cr_cpy(vneg, RB + 24, 4);           /* fuer VALIDATE_NEGOTIATE       */
    cr_cpy(vneg + 4, RB + 8, 16);
    cr_cpy(vneg + 20, RB + 2, 2);
    cr_cpy(vneg + 22, RB + 4, 2);
    if (dialect == 0x0300 || dialect == 0x0302) {
        if (get32(RB + 24) & 0x40)      /* Server kann verschluesseln    */
            cipher = 1;
    } else if (dialect == 0x0311) {     /* Kontexte der Antwort          */
        unsigned nc = get16(RB + 6), o = (unsigned)get32(RB + 60), hs = 0;
        while (nc-- && in_rx(o, 8)) {
            unsigned ty = get16(rx + o), dl = get16(rx + o + 2);
            if (!in_rx(o + 8, dl))
                break;
            if (ty == 1 && dl >= 6 && get16(rx + o + 8) == 1 && get16(rx + o + 12) == 1)
                hs = 1;                 /* SHA-512 bestaetigt            */
            if (ty == 2 && dl >= 4 && get16(rx + o + 8) == 1) {
                k = get16(rx + o + 10);
                cipher = k >= 1 && k <= 4 ? k : 0;
            }
            if (ty == 8 && dl >= 4 && get16(rx + o + 8) == 1 && get16(rx + o + 10) == 2)
                salg = 2;
            o = (o + 8 + dl + 7) & ~7u;
        }
        if (!hs)
            return "SMB 3.1.1 ohne SHA-512-Vorabpr\x81" "fung.";
    }
    if (!srv && !view)
        out("Verbunden mit ");
    if (!srv && !view)
        out(host);
    net_ntop(ad, line);
    if (!srv && !view && !same(host, line)) {
        out(" (");
        out(line);
        out(")");
    }
    if (!srv && !view)
        out(", SMB ");
    ts[0] = (char)('0' + (dialect >> 8));
    ts[1] = '.';
    ts[2] = (char)('0' + ((dialect >> 4) & 15));
    ts[3] = (dialect & 15) ? '.' : 0;
    ts[4] = (char)('0' + (dialect & 15));
    ts[5] = 0;
    if (!srv && !view) {
        out(ts);
        out(!signing ? "" : salg == 2 && dialect == 0x0311 ? ", signiert (GMAC)" : ", signiert");
        out(".\r\n");
    }
    if (kerb ? klogin() : login())
        return kerb ? kmsg : "Anmeldung abgelehnt (Benutzer/Kennwort?).";
    k = get16(RB + 2);                  /* SessionFlags (Gast, ENCRYPT_DATA) */
    /* wer sich ausweist, will nicht als Gast enden: dann ist nichts signiert,
       und jeder koennte sich als der Server ausgeben */
    if ((k & 3) && (kerb || (user[0] && pass[0])))
        return "Server l\x84sst nur als Gast zu (ohne Benutzer verbinden).";
    if (dialect < 0x0300 && !(k & 3) && (kerb || user[0]) && !smb2only)
        signing = 1;                    /* auch SMB 2.x, ausser /NOSIGN   */
    if (dialect >= 0x0300 && !(k & 3)) {
        /* Schluessel ableiten ([MS-SMB2] 3.2.5.3.1); als angemeldeter
           Benutzer immer signieren */
        if (dialect == 0x0311) {        /* AES-256: ganzer Schluessel, L 256 */
            const u8 *ck = cipher >= 3 ? fsk : skey;
            unsigned ckl = cipher >= 3 ? fskl : 16;
            smb_kdf(skey, 16, "SMBSigningKey", 14, pih, 64, sgk, 16);
            smb_kdf(ck, ckl, "SMBC2SCipherKey", 16, pih, 64, enk, C_KL);
            smb_kdf(ck, ckl, "SMBS2CCipherKey", 16, pih, 64, dek, C_KL);
        } else {
            smb_kdf(skey, 16, "SMB2AESCMAC", 12, (const u8 *)"SmbSign", 8, sgk, 16);
            smb_kdf(skey, 16, "SMB2AESCCM", 11, (const u8 *)"ServerIn ", 10, enk, 16);
            smb_kdf(skey, 16, "SMB2AESCCM", 11, (const u8 *)"ServerOut", 10, dek, 16);
        }
        signing = 1;
        /* letzte SESSION_SETUP-Antwort: bei 3.1.1 muss sie signiert sein */
        if (rx[16] & 8 ? !sig_ok() : dialect == 0x0311)
            return "Signatur des Servers falsch (Anmeldung).";
        if (k & 4) {
            if (!cipher)
                return "Server verlangt Verschluesselung, gemeinsames Verfahren fehlt.";
            encr = 1;
        }
    } else if (k & 4)
        return "Server verlangt Verschluesselung (erst ab SMB 3).";
    else if (signing && (rx[16] & 8) && !sig_ok())
        return "Signatur des Servers falsch (Anmeldung).";

    /* TREE_CONNECT \\Rechner\Freigabe */
    scopy(line, "\\\\", sizeof(line));
    scopy(line + 2, host, sizeof(line) - 2);
    n = slen(line);
    line[n++] = '\\';
    scopy(line + n, share, sizeof(line) - n);
    n = to16(line, ub, 200);
    cr_zero(BODY, 8);
    BODY[0] = 9;
    put16(BODY + 4, 64 + 8);
    put16(BODY + 6, 2 * n);
    for (k = 0; k < n; k++)
        put16(BODY + 8 + 2 * k, ub[k]);
    st = smb(C_TREE, 8 + 2 * n);
    if (st != S_OK)
        return st == 0xC00000CCUL ? "Freigabe gibt es nicht." :
               st == 0xC0000022UL ? "Zugriff auf die Freigabe verweigert." :
                                    "Freigabe nicht verbunden.";
    cr_cpy(tree, rx + 36, 4);
    if (get32(RB + 4) & 0x8000UL) {     /* Freigabe: ENCRYPT_DATA        */
        if (!cipher || dialect < 0x0300)
            return "Freigabe verlangt Verschluesselung, nicht moeglich.";
        encr = 1;
    }
    if (signing && (dialect == 0x0300 || dialect == 0x0302)) {
        /* FSCTL_VALIDATE_NEGOTIATE_INFO: signierte Antwort muss zur
           NEGOTIATE-Antwort passen (gegen Herabstufen) */
        cr_zero(BODY, 56 + 34);
        BODY[0] = 57;
        put32(BODY + 4, 0x00140204UL);
        for (k = 8; k < 24; k++)
            BODY[k] = 0xFF;             /* FileId: keine                 */
        BODY[24] = 64 + 56;             /* InputOffset                   */
        BODY[28] = 34;                  /* InputCount                    */
        BODY[44] = 24;                  /* MaxOutputResponse             */
        BODY[48] = 1;                   /* SMB2_0_IOCTL_IS_FSCTL         */
        BODY[56] = 0x40;                /* Capabilities wie NEGOTIATE    */
        cr_cpy(BODY + 60, cgd, 16);
        BODY[76] = 1;                   /* SecurityMode                  */
        BODY[78] = 5;
        put16(BODY + 80, 0x0202);
        put16(BODY + 82, 0x0210);
        put16(BODY + 84, 0x0300);
        put16(BODY + 86, 0x0302);
        put16(BODY + 88, 0x0311);
        st = smb(C_IOCTL, 56 + 34);
        k = (unsigned)get32(RB + 32);
        n = 1;
        if (st == S_OK && get32(RB + 36) >= 24 && in_rx(k, 24))
            for (n = 0; n < 24; n++)
                if (rx[k + n] != vneg[n])
                    break;
        if (n < 24)
            return "Aushandlung verfaelscht (VALIDATE_NEGOTIATE).";
    }
    if (encr && !srv && !view) {
        out(cipher >= 3 ? "Verschluesselt mit AES-256-" : "Verschluesselt mit AES-128-");
        out(C_GCM ? "GCM.\r\n" : "CCM.\r\n");
    }
    return 0;
}


static void die(const char *m, unsigned rc)
{
    if (pwf[0]) {                       /* NET liest die Meldung hier     */
        unsigned h = DosCreate(pwf);
        if (!FAPI_FAILED(h)) {
            DosWrite(h, "!", 1);
            DosWrite(h, m, slen(m));
            DosClose(h);
        }
    }
    if (!srv) {                         /* als Dienst still (NET meldet)  */
        out("smbcli: ");
        out(m);
        out("\r\n");
    }
    if (sock != 0xFFFF)
        DosClose(sock);
    DosExit(rc);
}

void main(void)
{
    char *a, *p;
    unsigned k, n;

    DosGetArgs(args);
    tz_init();
    for (a = skip(args); *a; a = next_word(a)) {
        if (*a == '-' && a[1] == 'U' && a[2] <= ' ') {
            a = next_word(a);
            word(a, line, sizeof(line));
            for (p = line; *p && *p != '%'; p++)
                ;
            if (*p) {
                *p++ = 0;
                scopy(pass, p, sizeof(pass));
                havepass = 1;
            }
            scopy(user, line, sizeof(user));
        } else if (*a == '-' && a[1] == 'W' && a[2] <= ' ') {
            a = next_word(a);
            word(a, dom, sizeof(dom));
        } else if (*a == '-' && a[1] == 'p' && a[2] <= ' ') {
            a = next_word(a);
            for (port = 0; *a >= '0' && *a <= '9'; a++)
                port = port * 10 + (*a - '0');
        } else if (*a == '-' && a[1] == 'c' && a[2] <= ' ') {
            a = next_word(a);
            p = cmds;
            if (*a == '"') {
                a++;
                while (*a && *a != '"' && p < cmds + sizeof(cmds) - 1)
                    *p++ = *a++;
            } else
                while (*a > ' ' && p < cmds + sizeof(cmds) - 1)
                    *p++ = *a++;
            *p = 0;
        } else if (*a == '-' && a[1] == 'P' && a[2] <= ' ') {
            a = next_word(a);
            word(a, pwf, sizeof(pwf));
        } else if (*a == '-' && a[1] == '-' && a[2] == 'v')    /* --view (NET VIEW) */
            view = 1;
        else if ((*a == '/' || *a == '-') && up(a[1]) == 'A' && up(a[2]) == 'L')
            vall = 1;
        else if (*a == '-' && a[1] == '-' && a[2] == 's') {   /* --serve X: */
            a = next_word(a);
            srv = (unsigned)(up(*a) - 'A' + 1);
            if (up(a[0]) == 'L' && up(a[1]) == 'P' && up(a[2]) == 'T' &&
                a[3] >= '1' && a[3] <= '3')
                srv = 0x80 + (unsigned)(a[3] - '1') + 1;    /* Drucker   */
            else if (srv < 3 || srv > 26 || a[1] != ':')
                srv = 0xFFFF;
        } else if (*a == '-' && a[1] == 'k' && a[2] <= ' ')
            kerb = 1;
        else if (*a == '-' && a[1] == 'm' && a[2] <= ' ') {   /* -m SMB2   */
            a = next_word(a);
            smb2only = up(a[0]) == 'S' && up(a[1]) == 'M' && up(a[2]) == 'B' && a[3] == '2';
        } else if (*a == '-' && a[1] == '4' && a[2] <= ' ')
            net_fam = AF_INET;
        else if (*a == '-' && a[1] == '6' && a[2] <= ' ')
            net_fam = AF_INET6;
        else if ((*a == '\\' && a[1] == '\\') ||
                 (*a == '"' && a[1] == '\\' && a[2] == '\\')) {
            word(a, line, sizeof(line));
            for (k = 2; (line[k - 2] = line[k]) != 0; k++)
                ;
            for (p = line; *p && *p != '\\' && *p != '/'; p++)
                ;
            if (*p)
                *p++ = 0;
            scopy(host, line, sizeof(host));
            scopy(share, p, sizeof(share));
        } else {
            out("SMBCLI \\\\Rechner\\Freigabe [-U Benutzer[%Kennwort]] [-W Dom\x84ne]\r\n"
                "       [-k] [-c \"Befehl; Befehl\"] [-p Port] [-4|-6] [-m SMB2]\r\n");
            DosExit(2);
        }
    }
    if (pwf[0]) {                       /* Kennwort aus der Datei, dann weg */
        unsigned h = DosOpen(pwf);
        if (!FAPI_FAILED(h)) {
            n = DosRead(h, pass, sizeof(pass) - 1);
            DosClose(h);
            pass[FAPI_FAILED(n) ? 0 : n] = 0;
            havepass = 1;
        }
        DosDelete(pwf);
    }
    if (srv) {                          /* losgeloest: keine Handles der  */
        DosClose(STDIN);                /* Sitzung offen halten (sonst    */
        DosClose(STDOUT);               /* bliebe eine Umleitung von NET  */
        DosClose(STDERR);               /* belegt)                        */
    }
    if (srv == 0xFFFF)
        die("--serve braucht ein Laufwerk C: bis Z: oder LPT1: bis LPT3:.", 2);
    if (view)
        scopy(share, "IPC$", sizeof(share));
    if (!host[0] || !share[0])
        die("\\\\Rechner\\Freigabe fehlt (SMBCLI /? zeigt die Schalter).", 2);
    if (!kerb && user[0] && !havepass && get_line("Kennwort: ", pass, sizeof(pass), 0))
        die("Kennwort fehlt.", 2);

    if (net_lookup(host, ad))
        die("Rechner nicht gefunden.", 4);
    if (srv && !view) {                 /* vor der Anmeldung: Ticket (klogin) */
        lsegs[0] = DosAllocSeg(0);
#ifdef FAPI32
        hseg = DosAllocSeg(KOFF);
#else
        hseg = DosAllocSeg(KOFF + sizeof(struct kcred));
#endif
        if (FAPI_FAILED(lsegs[0]) || FAPI_FAILED(hseg))
            die("Zu wenig Speicher.", 4);
    }
    if ((p = (char *)sconnect()) != 0)
        die(p, 4);

    if (view)
        c_view();
    else if (srv) {                     /* NET USE: Laufwerk anmelden     */
        lcnt = LNO;
        rg.drive = srv - 1;
        scopy(rg.name, line, sizeof(rg.name));
        k = fapi_call(FAPI_UFS, UFS_REG, (unsigned)&rg, 0);
        if (k)
            die(k == FAPI_ERR_EXIST ? (srv & 0x80 ? "Drucker ist schon umgeleitet." :
                                       "Laufwerk ist schon belegt.") :
                                      "Kein Platz f\x81r ein weiteres Netzlaufwerk.", 4);
        if (pwf[0]) {                   /* leere Datei = verbunden        */
            unsigned h = DosCreate(pwf);
            if (!FAPI_FAILED(h))
                DosClose(h);
        }
        pwf[0] = 0;
        serve();
    } else if (cmds[0]) {                      /* -c "a; b"                     */
        for (p = cmds; *p; ) {
            char *e = p;
            while (*e && *e != ';')
                e++;
            k = *e;
            *e = 0;
            scopy(line, p, sizeof(line));
            if (run(line))
                break;
            p = k ? e + 1 : e;
        }
    } else
        for (;;) {
            scopy(ts, "smb:\\", sizeof(ts));
            n = slen(ts);
            scopy(ts + n, rdir, sizeof(ts) - n - 2);
            n = slen(ts);
            ts[n] = '>';
            ts[n + 1] = ' ';
            ts[n + 2] = 0;
            if (get_line(ts, line, sizeof(line), 1) || run(line))
                break;
        }

    cr_zero(BODY, 4);                   /* abmelden                      */
    BODY[0] = 4;
    smb(C_TDIS, 4);
    tree[0] = tree[1] = tree[2] = tree[3] = 0;
    smb(C_LOGOFF, 4);
    DosClose(sock);
    DosExit(failed ? 1 : 0);
}

