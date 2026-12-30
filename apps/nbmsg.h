/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Mailslots und Nachrichtendienst des Dienstes NETBIOS.EXE (6.9, nur von
 * task_netbios.c eingebunden; docs/NETBIOS-BOX.md "Mailslots und
 * Nachrichten"). Auftraege kommen als NCB-Befehl 5Ah (include/nbmail.h).
 *
 * Mailslots gehoeren einem Kunden (Box oder Programm). Eine Nachricht aus
 * dem Netz (Datagramm mit SMB TRANSACTION) oder von hier geht an alle
 * Mailslots dieses Namens, deren Besitzer den Zielnamen hat; Namen des
 * Rechners gelten fuer alle.
 *
 * Kurznachrichten (NET SEND, WinPopup) kommen auf zwei Wegen: an einen
 * Namen als Sitzung mit NAME<03> (SMB D0h, laengere als D5h/D7h/D6h), an
 * eine Arbeitsgruppe als Datagramm an \MAILSLOT\MESSNGR. Beides landet als
 * "Von\0An\0Text\0" im Mailslot MESSNGR. Liest dort niemand, hebt der Dienst
 * die Nachricht auf und startet POPUP.EXE.
 *
 * Nachgemessen am Original (WINPOPUP von WfW 3.11 im Mitschnitt).
 */

#define T_SMBHDR    32
#define MSEG_SIZE   0x7000              /* Segment fuer alle Nachrichten  */
#define MSTAGE      2048                /* [0]: Nachricht im Durchgang    */
#define NMC         2                   /* Sitzungen mit NAME<03>         */
#define MARENA      (MSTAGE + NMC * MSTAGE)
#define NMSL        13                  /* Mailslots; 0 = Dienst selbst   */
#define NMMSG       40                  /* aufgehobene Nachrichten        */
#define NMQUEUE     16                  /* davon hoechstens fuer POPUP    */
#define NALIAS      4                   /* weitere Namen (NET NAME)       */
#define DGMAX       512                 /* SMB in einem Datagramm         */

static struct msl {
    unsigned char  used, box;
    unsigned       msgmax, size, bytes, n;
    char           name[40];
} ml[NMSL];
static struct mmsg {
    unsigned char  sl;                  /* Mailslot + 1, 0 = frei         */
    unsigned char  prio;
    unsigned       off, len, seq;
} mm[NMMSG];
static struct mconn {                   /* Sitzung mit einem Absender     */
    unsigned char  used;
    unsigned       h, len, t0;          /* len: bisher in der Ablage      */
} mc[NMC];
static unsigned char __far *mseg;
static unsigned mseq;
static int msg_on = 1;                  /* /NOMSG: kein Nachrichtendienst */
static unsigned msg_gen;                /* Nummer der laufenden mehrteiligen */
static unsigned char hname[16];         /* NAME<03> des Rechners          */
static unsigned char wgrp[16];          /* Arbeitsgruppe<00>              */
static char pop_cmd[] = "C:\\DOS\\POPUP.EXE /AUTO";    /* Laufwerk: msg_init */
static unsigned pop_t;
static unsigned char pop_on;
static unsigned lsum, lsum_t;           /* letzte Nachricht (Dubletten)   */
static char mname[64];                  /* zweiter Puffer des Auftrags    */

/* Quelle einer Nachricht: Kunde (id, lin) oder Ablage (f) */
struct msrc {
    unsigned       id;
    unsigned long  lin;
    unsigned char __far *f;
};

static void pwle(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static int m_seg(void)
{
    unsigned r;
    if (mseg)
        return 1;
    r = DosAllocSeg(MSEG_SIZE);
    if (FAPI_FAILED(r))
        return 0;
    mseg = (unsigned char __far *)MK_FP(r, 0);
    return 1;
}

/* n Byte ab o der Quelle nach d (nah) */
static void m_get(struct msrc *s, unsigned o, unsigned char *d, unsigned n)
{
    if (s->f) {
        while (n--)
            *d++ = s->f[o++];
    } else
        xfer(s->id, s->lin + o, d, n, 0);
}

/* Name aus Text: gross, mit Leerzeichen aufgefuellt, letztes Byte t */
static void m_nbname(const char *s, unsigned len, unsigned char *n, unsigned t)
{
    unsigned k;
    for (k = 0; k < 15; k++)
        n[k] = (unsigned char)(k < len && s[k] ? up(s[k]) : (len = 0, ' '));
    n[15] = (unsigned char)t;
}

static int m_isname(const char *a, const char *b)   /* ohne Gross/klein  */
{
    for (; *a && up(*a) == up(*b); a++, b++)
        ;
    return !*a && !*b;
}

/* ---- Aufgehobene Nachrichten -------------------------------------------- */
static void mm_free(unsigned i)
{
    struct msl *s = &ml[mm[i].sl - 1];
    s->bytes -= mm[i].len;
    s->n--;
    mm[i].sl = 0;
}

/* naechste Nachricht des Mailslots: hoechster Vorrang, aelteste zuerst */
static unsigned mm_first(unsigned sl)
{
    unsigned i, b = NMMSG;
    for (i = 0; i < NMMSG; i++)
        if (mm[i].sl == sl + 1 &&
            (b == NMMSG || mm[i].prio > mm[b].prio ||
             (mm[i].prio == mm[b].prio && (short)(mm[i].seq - mm[b].seq) < 0)))
            b = i;
    return b;
}

static unsigned mm_new(unsigned sl, struct msrc *s, unsigned len, unsigned prio)
{
    unsigned i, j, o, k, n, moved;
    if (!m_seg() || len > ml[sl].msgmax || ml[sl].bytes > ml[sl].size ||
        len > ml[sl].size - ml[sl].bytes)
        return 0;
    for (i = 0; i < NMMSG && mm[i].sl; i++)
        ;
    if (i == NMMSG)
        return 0;
    o = MARENA;
    do {                                /* erste Luecke                   */
        for (moved = 0, j = 0; j < NMMSG; j++)
            if (mm[j].sl && o < mm[j].off + mm[j].len &&
                mm[j].off < (unsigned long)o + len) {
                o = mm[j].off + mm[j].len;
                moved = 1;
            }
    } while (moved);
    if ((unsigned long)o + len > MSEG_SIZE)
        return 0;
    for (k = 0; k < len; k += n) {
        n = len - k > sizeof(dbuf) ? sizeof(dbuf) : len - k;
        m_get(s, k, dbuf, n);
        for (j = 0; j < n; j++)
            mseg[o + k + j] = dbuf[j];
    }
    mm[i].off = o;
    mm[i].len = len;
    mm[i].prio = (unsigned char)prio;
    mm[i].seq = ++mseq;
    mm[i].sl = (unsigned char)(sl + 1);
    ml[sl].bytes += len;
    ml[sl].n++;
    return 1;
}

static void ml_drop(unsigned sl)
{
    unsigned i;
    for (i = 0; i < NMMSG; i++)
        if (mm[i].sl == sl + 1)
            mm_free(i);
    ml[sl].used = 0;
}

/* Mailslots einer Box bzw. eines Programms weg */
static void ml_box_end(unsigned b)
{
    unsigned i;
    for (i = 1; i < NMSL; i++)
        if (ml[i].used && ml[i].box == (unsigned char)b)
            ml_drop(i);
}

static struct msl *ml_get(unsigned b, unsigned h)
{
    if (h == 0 || h >= NMSL || !ml[h].used || ml[h].box != (unsigned char)b)
        return 0;
    return &ml[h];
}

/* naechste Nachricht von sl in den Puffer des NCB n (Auftrag id) */
static void ml_give(unsigned char *n, unsigned id, unsigned sl, int peek)
{
    unsigned i = mm_first(sl), len, k, c, j;
    len = mm[i].len;
    pwle(n + NBM_ERR, 0);
    pwle(n + NBM_P0, len);
    if (w16(n + NCB_LEN) < len) {
        pwle(n + NBM_ERR, NBME_BUFSIZE);
        pwle(n + NBM_P1, len);
        pwle(n + NCB_LEN, 0);
        pwle(n + NBM_P0, 0);
        return;
    }
    pwle(n + NCB_LEN, len);
    for (k = 0; k < len; k += c) {
        c = len - k > sizeof(dbuf) ? sizeof(dbuf) : len - k;
        for (j = 0; j < c; j++)
            dbuf[j] = mseg[mm[i].off + k + j];
        xfer(id, nlin(n, NCB_BUF) + k, dbuf, c, 1);
    }
    if (!peek)
        mm_free(i);
    k = mm_first(sl);
    pwle(n + NBM_P1, k < NMMSG ? mm[k].len : 0xFFFF);
    pwle(n + NBM_P2, k < NMMSG ? mm[k].prio : 0);
}

/* wartende READs bedienen, abgelaufene beenden */
static void ml_pump(void)
{
    unsigned i, sl;
    for (i = 0; i < NPEND; i++) {
        if (!pd[i].used || pd[i].cmd != NBM_CMD)
            continue;
        sl = w16(pd[i].ncb + NBM_P0);
        if (!ml_get(pd[i].box, sl)) {
            pwle(pd[i].ncb + NBM_ERR, NBME_HANDLE);
            pwle(pd[i].ncb + NCB_LEN, 0);
        } else if (mm_first(sl) < NMMSG)
            ml_give(pd[i].ncb, pd[i].id, sl, 0);
        else if (pd[i].off != 0xFFFFFFFFUL && (long)(DosQTicks() - pd[i].off) >= 0) {
            pwle(pd[i].ncb + NBM_ERR, NBME_TIMEOUT);
            pwle(pd[i].ncb + NCB_LEN, 0);
        } else
            continue;
        pend_fin(&pd[i], R_OK);
    }
}

/* ---- POPUP.EXE bei Bedarf ----------------------------------------------- */
/* Es holt sich die aufgehobenen Nachrichten, sobald es seinen Mailslot
   anlegt; klappt der Start nicht, hoechstens alle 10 s neu */
static void pop_poll(void)
{
    if (!ml[0].n || (pop_on && (unsigned)DosQTicks() - pop_t < 1000))
        return;
    pop_on = 1;
    pop_t = (unsigned)DosQTicks();
    DosExecPgm(pop_cmd, EXEC_DETACH);
}

/* Nachricht an alle Mailslots name (nur Name hinter \MAILSLOT\), deren
   Besitzer dst hat (0 = alle) -> Anzahl; keep: Kurznachrichten aufheben */
static unsigned ml_deliver(const char *name, const unsigned char *dst,
                           struct msrc *s, unsigned len, unsigned prio)
{
    unsigned i, n = 0, hit = 0;
    int host = !dst || nm_find(HOSTBOX, dst);
    for (i = 1; i < NMSL; i++)
        if (ml[i].used && m_isname(ml[i].name, name) &&
            (host || nm_find(ml[i].box, dst))) {
            hit = 1;
            n += mm_new(i, s, len, prio);
        }
    if (!hit && host && msg_on && m_isname(name, "MESSNGR") && ml[0].n < NMQUEUE)
        n = mm_new(0, s, len, prio);
    if (n) {
        ml_pump();
        pop_poll();
    }
    return hit || n;
}

/* "\\X\MAILSLOT\NAME" bzw. ohne Rechner -> Name, Rechner in srv und sl */
static char *ml_split(char *p, char **srv, unsigned *sl)
{
    static const char m[] = "\\MAILSLOT\\";
    unsigned k;
    *srv = 0;
    *sl = 0;
    if (p[0] == '\\' && p[1] == '\\') {
        *srv = p += 2;
        while (*p && *p != '\\')
            p++;
        *sl = (unsigned)(p - *srv);
        if (!*sl || *sl > 15)
            return 0;
    }
    for (k = 0; m[k]; k++)
        if (up(p[k]) != m[k])
            return 0;
    p += k;
    k = slen(p);
    return k && k < sizeof(ml[0].name) ? p : 0;
}

/* ---- Datagramme mit SMB (Mailslot-Schreiben) ----------------------------- */
/* Datagramm von UDP 138 an dst: Mailslot? (d, len = Nutzdaten) */
static void ml_dgram(const unsigned char *dst, const unsigned char *d, unsigned len)
{
    static char rname[64];              /* mname gehoert dem Auftrag      */
    struct msrc s;
    unsigned o, dl, i, sum;
    char *nm, *srv;
    unsigned sl;
    if (len < T_SMBHDR + 37 || d[0] != 0xFF || d[1] != 'S' || d[2] != 'M' ||
        d[3] != 'B' || d[4] != 0x25 || d[T_SMBHDR] != 17 || w16(d + T_SMBHDR + 29) != 1)
        return;
    dl = w16(d + T_SMBHDR + 23);        /* DataCount, DataOffset          */
    o = w16(d + T_SMBHDR + 25);
    if (o > len || dl > len - o)
        return;
    for (i = 0; T_SMBHDR + 37 + i < len && i < sizeof(rname) - 1 &&
                d[T_SMBHDR + 37 + i]; i++)
        rname[i] = (char)d[T_SMBHDR + 37 + i];
    rname[i] = 0;
    if (!(nm = ml_split(rname, &srv, &sl)) || !m_seg())
        return;
    /* Windows schickt dieselbe Nachricht ueber jedes Protokoll einmal */
    for (sum = dl, i = 0; i < dl; i++)
        sum = (sum << 1 | sum >> 15) ^ d[o + i];
    if (m_isname(nm, "MESSNGR")) {
        if (sum == lsum && (unsigned)DosQTicks() - lsum_t < 500)
            return;
        lsum = sum;
        lsum_t = (unsigned)DosQTicks();
    }
    for (i = 0; i < dl; i++)
        mseg[i] = d[o + i];
    s.f = mseg;
    ml_deliver(nm, dst, &s, dl, w16(d + T_SMBHDR + 31) & 0xFF);
}

/* SMB-Kopf mit Befehl cmd nach p, wc Worte (genullt) -> hinter den Worten */
static unsigned char *smb_hdr(unsigned char *p, unsigned cmd, unsigned wc)
{
    unsigned k;
    for (k = 0; k < T_SMBHDR + 1 + 2 * wc; k++)
        p[k] = 0;
    p[0] = 0xFF;
    p[1] = 'S';
    p[2] = 'M';
    p[3] = 'B';
    p[4] = (unsigned char)cmd;
    p[T_SMBHDR] = (unsigned char)wc;
    return p + T_SMBHDR + 1 + 2 * wc;
}

/* Mailslot-Datagramm an dst (Gruppe: Rundruf) -> 0 oder NBME_* */
static unsigned ml_send(const unsigned char *dst, const unsigned char *ip,
                        int group, const char *name, struct msrc *s,
                        unsigned len, unsigned prio, unsigned cls)
{
    static const char m[] = "\\MAILSLOT\\";
    unsigned char *p, *w, *b;
    unsigned i, nl = slen(name) + 11, tot = T_SMBHDR + 1 + 34 + 2 + nl;
    if (tot + len > DGMAX)
        return NBME_BUFSIZE;
    p = obuf;
    p[0] = (unsigned char)(group ? 0x11 : 0x10);
    p[1] = 0x02;
    if (!++dgid)
        dgid++;
    pb16(p + 2, dgid);
    for (i = 0; i < 4; i++)
        p[4 + i] = myip[i];
    pb16(p + 8, 138);
    pb16(p + 10, 68 + tot + len);
    pb16(p + 12, 0);
    p = put_name(p + 14, hname);
    p[-2] = 'A';                        /* Absender: NAME<00>             */
    p[-3] = 'A';
    p = put_name(p, dst);
    w = p + T_SMBHDR + 1;
    b = smb_hdr(p, 0x25, 17);
    pwle(w + 2, len);                   /* TotalDataCount                 */
    pwle(w + 10, 2);                    /* keine Antwort                  */
    pwle(w + 20, tot);                  /* ParameterOffset                */
    pwle(w + 22, len);
    pwle(w + 24, tot);
    w[26] = 3;                          /* Setup: Schreiben, Vorrang,     */
    pwle(w + 28, 1);                    /* Klasse                         */
    pwle(w + 30, prio);
    pwle(w + 32, cls);
    pwle(b, nl + len);
    b += 2;
    for (i = 0; m[i]; i++)
        *b++ = m[i];
    for (i = 0; name[i]; i++)
        *b++ = (unsigned char)up(name[i]);
    *b++ = 0;
    m_get(s, 0, b, len);
    send_to(group ? bcast : ip, 138, obuf, (unsigned)(b + len - obuf));
    return 0;
}

/* ---- Sitzungen mit NAME<03> (SMB D0h, D5h-D7h) --------------------------- */
static int mc_isname(const unsigned char *cn)   /* einer unserer Namen?   */
{
    struct nm *e;
    return msg_on && cn[15] == 0x03 && (e = nm_find(HOSTBOX, cn)) != 0 && !e->group;
}

/* Anruf angenommen (ss_accept): Platz merken -> 0 = keiner frei */
static int mc_new(unsigned h)
{
    unsigned i;
    if (!m_seg())
        return 0;
    for (i = 0; i < NMC && mc[i].used; i++)
        ;
    if (i == NMC)
        return 0;
    mc[i].used = 1;
    mc[i].h = h;
    mc[i].len = 0;
    mc[i].t0 = (unsigned)DosQTicks();
    return 1;
}

static void mc_end(struct mconn *c)
{
    DosClose(c->h);
    c->used = 0;
}

/* Text an die Ablage der Sitzung (zu Langes faellt weg); 14h ist im
   Nachrichtendienst der Zeilenwechsel */
static void mc_put(struct mconn *c, const unsigned char *p, unsigned n, int text)
{
    unsigned char __far *f = mseg + MSTAGE + (unsigned)(c - mc) * MSTAGE;
    while (n-- && c->len < NBM_MSGMAX - 1) {
        unsigned char ch = *p++;
        if (text && !ch)
            break;
        f[c->len++] = text && ch == 0x14 ? '\n' : ch;
    }
}

static void mc_done(struct mconn *c)
{
    struct msrc s;
    s.f = mseg + MSTAGE + (unsigned)(c - mc) * MSTAGE;
    s.f[c->len++] = 0;
    ml_deliver("MESSNGR", 0, &s, c->len, 1);
    c->len = 0;
}

/* Feld "04h Name 00h" bei *o -> in die Ablage (samt 0) */
static int mc_field(struct mconn *c, unsigned *o, unsigned len)
{
    unsigned a = *o;
    if (a >= len || rbuf[a++] != 0x04)
        return 0;
    for (*o = a; *o < len && rbuf[*o]; ++*o)
        ;
    if (*o >= len)
        return 0;
    ++*o;
    mc_put(c, rbuf + a, *o - a, 0);
    return 1;
}

/* Sitzung lesbar: einen SMB lesen und beantworten */
static void mc_rx(struct mconn *c)
{
    unsigned len, o, k, cmd, wc, ok = 1;
    unsigned char *p;
    if (recv_all(c->h, rbuf, 4, 2000) != 4)
        goto end;
    if (rbuf[0] == 0x85)
        return;
    len = b16(rbuf + 2);
    if (rbuf[0] || rbuf[1] || len < T_SMBHDR + 3 || len > sizeof(rbuf) ||
        recv_all(c->h, rbuf, len, 3000) != len || rbuf[0] != 0xFF ||
        rbuf[1] != 'S' || rbuf[2] != 'M' || rbuf[3] != 'B')
        goto end;
    c->t0 = (unsigned)DosQTicks();
    cmd = rbuf[4];
    wc = rbuf[T_SMBHDR];
    o = T_SMBHDR + 1 + 2 * wc + 2;
    if (o > len)
        goto end;
    if (cmd == 0xD0 || cmd == 0xD5) {   /* ganz bzw. Anfang: Von, An      */
        c->len = 0;
        ok = mc_field(c, &o, len) && mc_field(c, &o, len);
        if (cmd == 0xD5)
            ++msg_gen;
    } else if (cmd != 0xD6 && cmd != 0xD7)
        ok = 0;
    if (ok && (cmd == 0xD0 || cmd == 0xD7)) {   /* 01h, Laenge, Text      */
        if (o + 3 > len || rbuf[o] != 0x01)
            ok = 0;
        else {
            k = w16(rbuf + o + 1);
            o += 3;
            mc_put(c, rbuf + o, k > len - o ? len - o : k, 1);
        }
    }
    /* Antwort: Kopf wie gefragt */
    for (k = 0; k < T_SMBHDR; k++)
        tbuf[4 + k] = rbuf[k];
    p = tbuf + 4 + T_SMBHDR;
    tbuf[4 + 9] |= 0x80;
    pwle(tbuf + 4 + 5, ok ? 0 : 2);     /* ERRSRV, ERRerror               */
    pwle(tbuf + 4 + 7, ok ? 0 : 1);
    if (ok && cmd == 0xD5) {
        *p++ = 1;
        pwle(p, msg_gen);
        p += 2;
    } else
        *p++ = 0;
    pwle(p, 0);
    p += 2;
    ss_hdr(tbuf, 0x00, (unsigned)(p - tbuf) - 4);
    if (!send_all(c->h, tbuf, (unsigned)(p - tbuf)))
        ok = 0;
    if (ok && (cmd == 0xD0 || cmd == 0xD6))
        mc_done(c);
    if (ok)
        return;
end:
    mc_end(c);
}

/* fuer net_poll: Socket der Sitzung i, NOH = frei, FFFEh = Ende */
static unsigned mc_h(unsigned i)
{
    return i >= NMC ? 0xFFFE : mc[i].used ? mc[i].h : NOH;
}

static void mc_rxi(unsigned i)
{
    if (mc[i].used)
        mc_rx(&mc[i]);
}

/* Zeitablauf: stille Sitzungen schliessen */
static void mc_tick(void)
{
    unsigned i;
    for (i = 0; i < NMC; i++)
        if (mc[i].used && (unsigned)DosQTicks() - mc[i].t0 > 3000)
            mc_end(&mc[i]);
}

/* Einen SMB der Nachrichten senden (len Byte ab tbuf + 4) und Antwort
   lesen -> 0, NBME_* ; Wort 0 der Antwort in *gid */
static unsigned ms_xchg(unsigned h, unsigned len, unsigned *gid)
{
    unsigned n;
    ss_hdr(tbuf, 0x00, len);
    if (!send_all(h, tbuf, len + 4))
        return NBME_SENDERR;
    do {
        if (recv_all(h, tbuf, 4, 8000) != 4)
            return NBME_SENDERR;
    } while (tbuf[0] == 0x85);
    n = b16(tbuf + 2);
    if (tbuf[0] || n < T_SMBHDR + 1 || n > sizeof(tbuf) ||
        recv_all(h, tbuf, n, 5000) != n)
        return NBME_SENDERR;
    if (tbuf[5])                        /* nur die Klasse zaehlt: WinPopup */
        return NBME_REFUSED;            /* (WfW) meldet Erfolg mit Nummer 54h */
    if (gid && n >= T_SMBHDR + 3)
        *gid = w16(tbuf + T_SMBHDR + 1);
    return 0;
}

static unsigned char *ms_str(unsigned char *p, const unsigned char *n)
{
    unsigned k;
    *p++ = 0x04;
    for (k = 0; k < 15 && n[k] != ' '; k++)
        *p++ = n[k];
    *p++ = 0;
    return p;
}

/* Kurznachricht als Sitzung an to (NAME<03>, Adresse ip); Text ab o in
   der Ablage */
static unsigned ms_session(const unsigned char *to, const unsigned char *ip,
                           const unsigned char *from, unsigned o, unsigned len)
{
    static struct fapi_socket so;
    static struct fapi_sockio io;
    unsigned char *p, *b;
    unsigned h, k, r, n, gid = 0, one;
    so.family = AF_INET;
    so.type = SOCK_STREAM;
    h = DosNet(NET_SOCKET, &so, sizeof(so));
    if (FAPI_FAILED(h))
        return NBME_MEMORY;
    io.h = h;
    io.addr.len = 16;
    io.addr.family = AF_INET;
    io.addr.port = htons(139);
    for (k = 0; k < 4; k++)
        io.addr.a4[k] = ip[k];
    io.timeout = 6000;
    if (DosNet(NET_CONNECT, &io, sizeof(io))) {
        DosClose(h);
        return NBME_REFUSED;
    }
    ss_hdr(tbuf, 0x81, 68);
    put_name(put_name(tbuf + 4, to), hname);
    if (!send_all(h, tbuf, 72) || recv_all(h, tbuf, 4, 6000) != 4) {
        DosClose(h);
        return NBME_SENDERR;
    }
    if (tbuf[0] != 0x82) {
        DosClose(h);
        return NBME_REFUSED;
    }
    r = 0;
    one = len <= 128;
    if (!one) {                         /* mehrteilig: Anfang             */
        b = smb_hdr(tbuf + 4, 0xD5, 0);
        p = ms_str(ms_str(b + 2, from), to);
        pwle(b, (unsigned)(p - b) - 2);
        r = ms_xchg(h, (unsigned)(p - tbuf) - 4, &gid);
    }
    do {
        if (r)
            break;
        if (one) {
            b = smb_hdr(tbuf + 4, 0xD0, 0);
            p = ms_str(ms_str(b + 2, from), to);
        } else {
            b = smb_hdr(tbuf + 4, 0xD7, 1);
            pwle(b - 2, gid);
            p = b + 2;
        }
        n = len > 128 ? 128 : len;
        *p++ = 0x01;
        pwle(p, n);
        p += 2;
        for (k = 0; k < n; k++)
            *p++ = mseg[o + k];
        o += n;
        len -= n;
        pwle(b, (unsigned)(p - b) - 2);
        r = ms_xchg(h, (unsigned)(p - tbuf) - 4, 0);
    } while (len);
    if (!r && !one) {
        b = smb_hdr(tbuf + 4, 0xD6, 1);
        pwle(b - 2, gid);
        pwle(b, 0);
        r = ms_xchg(h, (unsigned)(b - tbuf) - 4 + 2, 0);
    }
    DosClose(h);
    return r;
}

/* ---- NBM_WRITE, NBM_SEND ------------------------------------------------- */
static unsigned m_write(struct msrc *s, unsigned len, unsigned prio, unsigned cls)
{
    unsigned char dst[16], ip[4];
    char *nm, *srv;
    unsigned sl, grp = 1, here = 1, r = 0;
    struct nm *e = 0;
    if (!(nm = ml_split(mname, &srv, &sl)))
        return NBME_NAME;
    if (srv && !(sl == 1 && srv[0] == '.')) {
        if (sl == 1 && srv[0] == '*')
            m_nbname((char *)wgrp, 15, dst, 0);
        else {
            if (srv[sl - 1] == '*')     /* NAME*: Domaene                 */
                sl--;
            m_nbname(srv, sl, dst, 0);
        }
        e = nm_find(HOSTBOX, dst);
        here = e != 0;
        if (!e && !resolve(dst, ip, &grp))
            return NBME_BADNET;
        if (!e || e->group)
            r = ml_send(dst, ip, e != 0 || grp, nm, s, len, prio, cls);
    }
    if (here && !ml_deliver(nm, e ? dst : 0, s, len, prio) && !(e && e->group))
        r = NBME_NOSLOT;
    return r;
}

/* Kurznachricht: Empfaenger in mname, Text (len) -> NBME_* */
static unsigned m_send(struct msrc *s, unsigned len)
{
    unsigned char to[16], from[16], ip[4];
    unsigned k, o, n = slen(mname), grp = 0, r, tl;
    struct msrc a;
    struct nm *e;
    if (!msg_on)
        return NBME_NOMSG;
    if (!m_seg())
        return NBME_MEMORY;
    if (!n || n > 16 || !len)
        return NBME_PARAM;
    /* Absender: der angemeldete Benutzer wie WinPopup, sonst der Rechner */
    for (k = 0; k < NNM; k++)
        if (nm[k].used && nm[k].box == HOSTBOX && nm[k].n[15] == 0x03 &&
            !same16(nm[k].n, hname))
            break;
    m_nbname((char *)(k < NNM ? nm[k].n : hname), 15, from, 3);
    if (mname[n - 1] == '*') {          /* Gruppe                         */
        m_nbname(n == 1 ? (char *)wgrp : mname, n == 1 ? 15 : n - 1, to, 0);
        grp = 1;
    } else
        m_nbname(mname, n, to, 3);
    /* Ablage: Von 0 An 0 Text 0 */
    a.f = mseg;
    for (o = 0, k = 0; k < 15 && from[k] != ' '; k++)
        mseg[o++] = from[k];
    mseg[o++] = 0;
    for (k = 0; k < 15 && to[k] != ' '; k++)
        mseg[o++] = to[k];
    mseg[o++] = 0;
    if (o + len + 1 > NBM_MSGMAX)
        return NBME_BUFSIZE;
    for (k = 0, tl = o; k < len; k += n) {
        n = len - k > sizeof(dbuf) ? sizeof(dbuf) : len - k;
        m_get(s, k, dbuf, n);
        for (r = 0; r < n && dbuf[r]; r++)
            mseg[tl++] = dbuf[r];
        if (r < n)
            break;
    }
    mseg[tl++] = 0;
    if (grp)
        return ml_send(to, bcast, 1, "MESSNGR", &a, tl, 1, 2);
    if ((e = nm_find(HOSTBOX, to)) != 0)    /* an uns selbst              */
        return ml_deliver("MESSNGR", 0, &a, tl, 1) ? 0 : NBME_REFUSED;
    /* resolve() nimmt nebenher Nachrichten an und benutzt dafuer dieselbe
       Ablage: den Text danach noch einmal holen */
    if (!resolve(to, ip, &grp) || grp)
        return NBME_NONAME;
    for (k = 0; k < len; k += n) {
        n = len - k > sizeof(dbuf) ? sizeof(dbuf) : len - k;
        m_get(s, k, dbuf, n);
        for (r = 0; r < n; r++)
            mseg[k + r] = dbuf[r];
    }
    return ms_session(to, ip, from, 0, tl - o - 1);
}

/* ---- Namen --------------------------------------------------------------- */
static unsigned host_name(const unsigned char *n, int group)
{
    unsigned i;
    struct nm *e;
    if ((e = nm_find(-1, n)) != 0 && !(e->group && group))
        return NBME_DUPNAME;
    for (i = 0; i < NNM && nm[i].used; i++)
        ;
    if (i == NNM)
        return NBME_MANYNAMES;
    if (!e && nb_reg(n, group, OP_REG))
        return NBME_NAMEUSED;
    xcopy16(nm[i].n, n);
    nm[i].box = HOSTBOX;
    nm[i].num = 1;
    nm[i].group = (unsigned char)group;
    nm[i].used = 1;
    return 0;
}

static unsigned m_alias(int add)
{
    unsigned char n[16];
    unsigned i, c = 0;
    struct nm *e;
    if (!msg_on)
        return NBME_NOMSG;
    if (!mname[0] || slen(mname) > 15 || mname[0] == '*')
        return NBME_PARAM;
    m_nbname(mname, 15, n, 3);
    e = nm_find(HOSTBOX, n);
    if (!add) {
        if (!e)
            return NBME_NOTLOCAL;
        if (same16(n, hname))
            return NBME_DELCOMP;
        nm_del(e);
        return 0;
    }
    if (e)
        return NBME_DUPNAME;
    for (i = 0; i < NNM; i++)
        if (nm[i].used && nm[i].box == HOSTBOX && nm[i].n[15] == 0x03)
            c++;
    if (c > NALIAS)
        return NBME_MANYNAMES;
    return host_name(n, 0);
}

static void m_names(unsigned char *n)
{
    unsigned i, k, c = 0;
    unsigned char *p = abuf;
    for (i = 0; i < NNM && c < 8; i++) {
        if (!nm[i].used || nm[i].box != HOSTBOX ||
            (nm[i].n[15] != 0x03 && !nm[i].group))
            continue;
        for (k = 0; k < 15; k++)
            p[k] = nm[i].n[k];
        p[15] = (unsigned char)(nm[i].group ? 2 : same16(nm[i].n, hname) ? 0 : 1);
        p += 16;
        c++;
    }
    pwle(n + NBM_P0, c);
    pwle(n + NBM_P1, msg_on);
    put_box((unsigned)(p - abuf));
}

/* Dienst angemeldet: Namen fuer Nachrichten (hn = NAME<00>) */
static void msg_init(const unsigned char *hn, const char *grp)
{
    static char c[64];
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", c, sizeof(c))) && c[1] == ':')
        pop_cmd[0] = c[0];
    ml[0].used = 1;                     /* 0: hebt auf, bis POPUP kommt   */
    ml[0].box = HOSTBOX;
    ml[0].msgmax = NBM_MSGMAX;
    ml[0].size = 16384;
    scopy(ml[0].name, "MESSNGR", sizeof(ml[0].name));
    m_nbname((const char *)hn, 15, hname, 3);
    m_nbname(grp[0] ? grp : "WORKGROUP", 15, wgrp, 0);
    if (!msg_on || hn[0] == ' ')
        return;
    host_name(hname, 0);
    host_name(wgrp, 1);
}

/* ---- Auftrag 5Ah --------------------------------------------------------- */
static unsigned m_do(unsigned b)
{
    unsigned char *n = q.ncb;
    unsigned sub = n[NCB_NUM], i, k, r = 0, len;
    struct msl *s;
    struct msrc src;
    char *nm, *srv;
    if (*(unsigned long *)(n + NBM_SIG) != NBM_MAGIC || sub < 1 || sub > NBM_LAST)
        return R_BADCMD;
    src.id = q.id;
    src.lin = nlin(n, NCB_BUF);
    src.f = 0;
    len = w16(n + NCB_LEN);
    mname[0] = 0;
    if (sub == NBM_MAKE || sub == NBM_WRITE || sub == NBM_SEND || sub == NBM_ALIAS) {
        k = w16(n + NCB_CALL);          /* zweiter Puffer: Name           */
        if (k > sizeof(mname) - 1)
            k = sizeof(mname) - 1;
        xfer(q.id, nlin(n, NCB_CALL + 2), (unsigned char *)mname, k, 0);
        mname[k] = 0;
    }
    s = ml_get(b, w16(n + NBM_P0));
    i = s ? (unsigned)(s - ml) : 0;
    pwle(n + NBM_ERR, 0);
    switch (sub) {
    case NBM_MAKE:
        nm = ml_split(mname, &srv, &k);
        if (!nm || srv) {
            r = NBME_NAME;
            break;
        }
        for (i = 1; i < NMSL; i++) {    /* Programme teilen sich die Namen */
            if (ml[i].used && ml[i].box > WCLI && !w_alive(ml[i].box - WCLI))
                ml_drop(i);
            if (ml[i].used && m_isname(ml[i].name, nm) &&
                (ml[i].box == (unsigned char)b || (b >= WCLI && ml[i].box >= WCLI)))
                r = NBME_EXISTS;
        }
        if (r)
            break;
        for (i = 1; i < NMSL && ml[i].used; i++)
            ;
        if (i == NMSL || !m_seg()) {
            r = NBME_MEMORY;
            break;
        }
        s = &ml[i];
        s->used = 1;
        s->box = (unsigned char)b;
        s->msgmax = w16(n + NBM_P1);
        s->size = w16(n + NBM_P2);
        if (s->size < s->msgmax)
            s->size = s->msgmax;
        if (s->size < 4096)
            s->size = 4096;
        s->bytes = s->n = 0;
        scopy(s->name, nm, sizeof(s->name));
        if (b >= WCLI && m_isname(nm, "MESSNGR")) {     /* aufgehobene    */
            for (k = 0; k < NMMSG; k++)
                if (mm[k].sl == 1 && mm[k].len <= s->msgmax) {
                    mm[k].sl = (unsigned char)(i + 1);
                    ml[0].n--;
                    ml[0].bytes -= mm[k].len;
                    s->n++;
                    s->bytes += mm[k].len;
                }
            pop_on = 0;
        }
        pwle(n + NBM_P0, i);
        break;
    case NBM_DELETE:
        if (!s)
            r = NBME_HANDLE;
        else {
            ml_drop(i);
            ml_pump();                  /* wartende READs beenden         */
        }
        break;
    case NBM_INFO:
        if (!s) {
            r = NBME_HANDLE;
            break;
        }
        k = mm_first(i);
        pwle(n + NBM_P0, s->msgmax);
        pwle(n + NBM_P1, s->size);
        pwle(n + NBM_P2, k < NMMSG ? mm[k].len : 0xFFFF);
        pwle(n + NBM_P3, k < NMMSG ? mm[k].prio : 0);
        pwle(n + NBM_P4, s->n);
        break;
    case NBM_PEEK:
    case NBM_READ:
        if (!s) {
            r = NBME_HANDLE;
            break;
        }
        if (mm_first(i) < NMMSG) {
            ml_give(n, q.id, i, sub == NBM_PEEK);
            return R_OK;
        }
        if (sub == NBM_PEEK) {          /* nichts da: 0 Byte              */
            pwle(n + NBM_P0, 0);
            pwle(n + NBM_P1, 0xFFFF);
            pwle(n + NBM_P2, 0);
            pwle(n + NCB_LEN, 0);
            break;
        }
        if (!(w16(n + NBM_P4) | w16(n + NBM_P5))) {
            r = NBME_TIMEOUT;
            break;
        }
        r = pend_add(b, NBM_CMD);
        if (r != R_PEND)
            return r;
        for (i = 0; i < NPEND && !(pd[i].used && pd[i].id == q.id); i++)
            ;
        pd[i].num = 0;                  /* keine Namensnummer             */
        pd[i].off = *(unsigned long *)(n + NBM_P4);
        if (pd[i].off != 0xFFFFFFFFUL)  /* ms -> Takte (10 ms)            */
            pd[i].off = DosQTicks() + ms_ticks(pd[i].off);
        return R_PEND;
    case NBM_WRITE:
        r = m_write(&src, len, w16(n + NBM_P3), w16(n + NBM_P2));
        break;
    case NBM_SEND:
        r = m_send(&src, len);
        break;
    case NBM_NAMES:
        m_names(n);
        break;
    case NBM_ALIAS:
        r = m_alias(w16(n + NBM_P1) == 1);
        break;
    }
    pwle(n + NBM_ERR, r);
    if (r && (sub == NBM_READ || sub == NBM_PEEK))
        pwle(n + NCB_LEN, 0);
    return R_OK;
}
