/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI16: die Aufrufe der 6.x (include/fapi_abi.h) auf der FAPI32.
 *
 * Die Strukturen sind dieselben. Umgesetzt werden nahe Zeiger, Selektoren, die
 * Fehlernummern und, wo die 6.x lange Namen versteckt, diese. Was es in der FAPI32
 * nicht gibt, meldet FAPI_ERROR wie ein Kernel, der den Aufruf nicht kennt. */
#include "f16.h"

extern unsigned f16_flags;
extern char f16_args[];
#define E16         0xFFFFu
#define LONGN       (f16_flags & FX_FLAG_LONGNAMES)

unsigned err16(unsigned r)
{
    static const struct { u16 os2; u8 fapi; } t[] = {
        { 19, 0xFE }, { 112, 0xFD }, { 8, 0xFD }, { 4, 0xFD }, { 80, 0xFC }, { 5, 0xFB }, { 32, 0xFA },
        { 16, 0xFA }, { 21, 0xF9 }, { 1231, 0xF7 }, { 640, 0xF6 }, { 1237, 0xF5 }, { 1236, 0xF4 },
        { 464, 0xF3 }, { 33, 0xF2 }, { 95, 0xF1 }, { 29, 0xF0 },
    };
    unsigned i;
    if (!FAPI_FAILED(r))
        return r;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (FAPI_ERRNO(r) == t[i].os2)
            return 0xFF00u | t[i].fapi;
    return E16;
}

u8 *near_ptr(struct fr *f, unsigned o, unsigned n)
{
    return far_ptr(USR(f)->ds << 16 | (o & 0xFFFF), n);
}

/* --- mehrere Threads: einer zur Zeit in diesen Aufrufen, ausser er wartet --- */

int32_t big_mtx = -1;
u8 multi;
void big_lock(void)
{
    if (multi) {
        if (big_mtx < 0)
            big_mtx = nk2(NK_CREATE, NKO_MUTEX, 0);
        nk_wait1(big_mtx, NK_FOREVER);
    }
}
void big_unlock(void)
{
    if (multi)
        nk2(NK_SIGNAL, big_mtx, 1);
}

/* --- Signale --- */

static struct { u16 cs, ip, ds; } sig;
static struct fr *top;                  /* laufender Aufruf des ersten Threads */

static u8 nest;                         /* laufende Handler */
static volatile u8 pend;                /* kam in einem anderen Thread an */

/* Nur der erste Thread bekommt Signale; er steckt gerade in einem Aufruf */
int sig_run(void)
{
    unsigned s = pend;
    struct fr *alt = top;
    pend = 0;
    if (!s || !sig.ip || !top)
        return 0;
    big_unlock();                       /* der Handler ruft selbst auf */
    nest++;
    f16_run(&thr0, sig.cs, sig.ip, top->ss, (top->sp - 8) & 0xFFFE, sig.ds, s);
    nest--;
    big_lock();
    top = alt;
    cur = &thr0;
    return 1;
}
static void on_sig(unsigned s)
{
    pend = (u8)s;
    if (!multi)
        sig_run();
    else
        thr_wake(&thr0);
}

static unsigned exec(const char *c, unsigned mode)
{
    static const u8 t[][2] = { { 2, 1 }, { 3, 1 }, { 8, 2 }, { 89, 4 }, { 126, 5 } };
    unsigned r, i;
    if (mode & (EXEC_ENV | EXEC_REMOTE))
        return EXEC_ENV & mode ? 6 : E16;               /* EXEC_ERR_ENV */
    r = DosExecPgm(c, mode);
    if (!FAPI_FAILED(r))
        return r;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (FAPI_ERRNO(r) == t[i][0])
            return t[i][1];
    return 3;                                           /* EXEC_ERR_FORMAT */
}

static unsigned find(u8 *p, unsigned nr, const char *dir)
{
    struct fapi_dirent_s e;
    unsigned kurz = nr & FIND_SNAME, r;
    r = DosFindEntry((struct fapi_dirent *)&e, (nr & 0x3FFF) | FIND_SNAME, dir);
    if (r)
        return err16(r);
    if (!LONGN && !(nr & (FIND_LNAME | FIND_SNAME)) && e.sname[0])
        memcpy(e.name, e.sname, 13);
    memcpy(p, &e, kurz ? sizeof(struct fapi_dirent_s) : sizeof(struct fapi_dirent));
    return 0;
}

static unsigned curdir(u8 *p, unsigned d, unsigned room)
{
    char b[FAPI_CURDIRLEN];
    unsigned r = d & 0xFF ? DosQCurDirD((d & 0xFF) - 1, b) : DosQCurDir(b), n = lib_len(b) + 1;
    if (r)
        return err16(r);
    if (n > (LONGN || d & CURDIR_LNAME ? FAPI_CURDIRLEN : 130) || n > room)
        return E16;
    memcpy(p, b, n);
    return 0;
}

/* dieselbe Struktur, nur ist der Zeiger darin hier breiter */
struct sockio16 { u16 h, buf, len, flags, timeout; struct fapi_sockaddr addr; } __attribute__((packed));
struct cda16 { u32 a, b; u16 len, buf; } __attribute__((packed));

static unsigned net(struct fr *f, unsigned fn, unsigned o, unsigned n)
{
    struct sockio16 *s;
    struct fapi_sockio x;
    unsigned r;
    if (fn < NET_BIND || fn > NET_GETOPT)
        return near_ptr(f, o, n) ? err16(DosNet(fn, near_ptr(f, o, n), n)) : E16;
    s = (struct sockio16 *)near_ptr(f, o, 10);
    if (!s)
        return E16;
    n = near_ptr(f, o, sizeof *s) ? sizeof x : sizeof x - sizeof x.addr;
    memset(&x, 0, sizeof x);
    x.h = s->h;
    x.len = s->len;
    x.flags = s->flags;
    x.timeout = s->timeout;
    if (n == sizeof x)
        x.addr = s->addr;
    if (fn == NET_SEND || fn == NET_SENDTO || fn == NET_RECV || fn == NET_RECVFROM) {
        x.buf = (u32)near_ptr(f, s->buf, s->len);
        if (!x.buf)
            return E16;
    }
    r = err16(DosNet(fn, &x, sizeof x));
    if (n == sizeof x)
        s->addr = x.addr;
    return r;
}

static unsigned audio(struct fr *f, unsigned fn, unsigned c, unsigned d)
{
    void *p = near_ptr(f, c, 1);
    switch (fn) {
    case AUD_OPEN:      return AudOpen(p);
    case AUD_WRITE:     p = near_ptr(f, c, d); return p ? AudWrite(p, d) : E16;
    case AUD_DRAIN:     return AudDrain();
    case AUD_CLOSE:     return AudClose();
    case AUD_MIXER:     return AudMixer(c, d);
    case AUD_INFO:      return AudInfo(p);
    case AUD_CAPS:      return AudCaps();
    case AUD_RECOPEN:   return AudRecOpen(p);
    case AUD_READ:      p = near_ptr(f, c, d); return p ? AudRead(p, d) : E16;
    case AUD_RECCLOSE:  return AudRecClose();
    case AUD_MIDIINOPEN:  return AudMidiInOpen();
    case AUD_MIDIREAD:  p = near_ptr(f, c, d); return p ? AudMidiRead(p, d) : E16;
    case AUD_MIDIINCLOSE: return AudMidiInClose();
    case AUD_FMOPEN:    return FmOpen();
    case AUD_FMWRITE:   p = near_ptr(f, c, d * 4); return p ? FmWrite(p, d) : E16;
    case AUD_FMCLOSE:   return FmClose();
    case AUD_MIDIOPEN:  return MidiOpen();
    case AUD_MIDIWRITE: p = near_ptr(f, c, d); return p ? MidiWrite(p, d) : E16;
    case AUD_MIDICLOSE: return MidiClose();
    }
    return FAPI_ERROR;
}

static unsigned fhinfo(unsigned h, struct fapi_fhinfo *q, unsigned set)
{
    struct nk_fileinfo i;
    unsigned t, r;
    if (set) {
        memset(&i, 0, sizeof i);
        i.attr = q->attr & 0x27;
        i.mtime = q->mask & 2 ? lib_unix(q->date, q->time) : 0;
        return lib_err(nk3(NK_SETINFO, h, &i, (q->mask & 1 ? NKI_ATTR : 0) | (q->mask & 2 ? NKI_TIME : 0)));
    }
    r = lib_err(nk2(NK_FILEINFO, h, &i));
    if (!r) {
        t = lib_fat(i.mtime);
        q->attr = (u16)i.attr;
        q->date = (u16)(t >> 16);
        q->time = (u16)t;
        q->size = i.size_lo;
    }
    return r;
}

static unsigned seek(unsigned h, u32 *p, unsigned how)
{
    struct nk_fileinfo i;
    if (how) {
        if (nk2(NK_FILEINFO, h, &i))
            return E16;
        *p += how == 1 ? i.pos_lo : i.size_lo;
    }
    return DosSeek(h, (unsigned long *)p);
}

static u16 vbuf;                        /* Selektor auf den Bildpuffer */

static unsigned call(struct fr *f, unsigned fn, unsigned b, unsigned c, unsigned d)
{
    /* nahe Zeiger; ohne Laenge genuegt, dass sie im Segment beginnen */
#define PB(n)   near_ptr(f, b, n)
#define PC(n)   near_ptr(f, c, n)
#define PD(n)   near_ptr(f, d, n)
#define NEED(p) do { if (!(p)) return E16; } while (0)
    void *p;
    unsigned r, i;
    unsigned hh[2];

    switch (fn) {
    case FAPI_GETVERSION:   return FAPI_VERSION;
    case FAPI_VIOWRTSTR:    return VioWrtStr(c >> 8, c & 0xFF, (char *)PB(1));
    case FAPI_VIOWRTSTRATT: return VioWrtStrAtt(c >> 8, c & 0xFF, (char *)PB(1), d & 0xFF);
    case FAPI_YIELD:        return DosYield();
    case FAPI_EXIT:         DosExit(b);
    case FAPI_SLEEP:        return DosSleep(b);
    case FAPI_MEMINFO: {
        struct fapi_meminfo m;
        c = c < MEMINFO_V60 ? 10 : c < sizeof m ? c : sizeof m;
        NEED(p = PB(c));
        r = DosMemInfo(&m);
        memcpy(p, &m, c);
        return r;
    }
    case FAPI_ALLOCSEG:     r = seg_alloc(b ? b : 0x10000); return r ? r : E16;
    case FAPI_FREESEG:
        if (gui_shr && gui_shr((u16)b))
            return 0;
        return seg_free((u16)b) ? 0 : E16;
    case FAPI_MODULE:       return f16_mod(b, c, d, f);
    case FAPI_SEGCTL:       return seg_ctl(b, c, (struct fapi_w32mem *)PD(10));
    case FAPI_KBDCHARIN:    return KbdCharIn();
    case FAPI_KBDPEEK:      return KbdPeek();
    case FAPI_VIOWRTTTY:    NEED(p = PB(c)); return VioWrtTTY(p, c);
    case FAPI_VIOCLS:       return VioCls();
    case FAPI_EXECPGM:      return exec((char *)PB(1), c);
    case FAPI_GETARGS:
        i = lib_len(f16_args) + 1;
        i = i > 128 ? 128 : i;
        NEED(p = PB(i));
        memcpy(p, f16_args, i);
        ((char *)p)[i - 1] = 0;
        return 0;
    case FAPI_OPEN:
        return c & OPEN_RW ? DosOpenRW((char *)PB(1)) : DosOpen((char *)PB(1));
    case FAPI_READ:         NEED(p = PC(d)); return DosRead(b, p, d);
    case FAPI_WRITE:        NEED(p = PC(d)); return DosWrite(b, p, d);
    case FAPI_CLOSE:        return DosClose(b);
    case FAPI_FINDENTRY:
        NEED(p = PB(c & FIND_SNAME ? sizeof(struct fapi_dirent_s) : sizeof(struct fapi_dirent)));
        return find(p, c, d ? (char *)PD(1) : 0);
    case FAPI_CHDIR:        return DosChDir((char *)PB(1));
    case FAPI_QCURDIR:      return curdir(PB(1), c, seg[USR(f)->ds >> 3 & 0x1FFF].size - b);
    case FAPI_SELECTDISK:   return DosSelectDisk(b);
    case FAPI_QCURDISK:     return DosQCurDisk();
    case FAPI_CREATE:       return c & 1 ? DosAppend((char *)PB(1)) : DosCreate((char *)PB(1));
    case FAPI_DELETE:       return DosDelete((char *)PB(1));
    case FAPI_MKDIR:        return DosMkDir((char *)PB(1));
    case FAPI_RMDIR:        return DosRmDir((char *)PB(1));
    case FAPI_MOVE:         return DosMove((char *)PB(1), (char *)PC(1));
    case FAPI_SHUTDOWN:     return DosShutdown(b);
    case FAPI_SETSIGHANDLER:
        sig.ip = c & SIG_BREAK ? (u16)b : 0;
        sig.cs = USR(f)->cs;
        sig.ds = (u16)USR(f)->ds;
        return DosSetSigHandler(sig.ip || c & SIG_IGNORE ? on_sig : 0, SIG_BREAK);
    case FAPI_SIGRETURN:    if (cur == &thr0 && nest) {
                                big_unlock();
                                f16_back(&thr0, 0);
                            }
                            return 0;
    case FAPI_GETENV:       NEED(p = PC(d)); return DosGetEnv((char *)PB(1), p, d);
    case FAPI_SETENV:       return DosSetEnv((char *)PB(1));
    case FAPI_ENVENTRY:     NEED(p = PC(d)); return DosEnvEntry(b, p, d);
    case FAPI_GETDATETIME:  NEED(p = PB(4)); return DosGetDateTime(p);
    case FAPI_SETDATETIME:  NEED(p = PB(4)); return DosSetDateTime(p);
    case FAPI_DUP2:         return DosDup2(b, c);
    case FAPI_DUP:          return c ? E16 : DosDup(b);
    case FAPI_PIPE:
        NEED(p = PB(4));
        r = DosPipe(hh);
        ((u16 *)p)[0] = (u16)hh[0];
        ((u16 *)p)[1] = (u16)hh[1];
        return r;
    case FAPI_QHANDTYPE:    return DosQHandType(b);
    case FAPI_OPENDRIVE:    return DosOpenDrive(b, c);
    case FAPI_DISKINFO:     NEED(p = PC(sizeof(struct fapi_diskinfo))); return DosDiskInfo(b, p);
    case FAPI_OPENDISK:     return DosOpenDisk(b, c);
    case FAPI_COMCTL:       NEED(p = PC(sizeof(struct fapi_comcfg))); return DosComCtl(b, p, d);
    case FAPI_SYSINFO:      NEED(p = PB(sizeof(struct fapi_sysinfo))); return DosSysInfo(p);
    case FAPI_VIOSETANSI:   return b == 2 ? 0 : FAPI_ERROR;
    case FAPI_AUDIO:        return audio(f, b, c, d);
    case FAPI_QTICKS:       return DosQTicks() & 0xFFFF;
    case FAPI_BUSINFO:      NEED(p = PD(1)); return DosBusInfo(b, c, p);
    case FAPI_NEWSIZE:      NEED(p = PC(4)); return DosNewSize(b, p);
    case FAPI_PROC:
        p = PD(b == PROC_INFO3 ? sizeof(struct fapi_proc3) : b == PROC_INFO2 ? sizeof(struct fapi_proc2) :
               b == PROC_INFO ? sizeof(struct fapi_proc) : 0);
        NEED(p);
        return DosProc(b, c, p);
    case FAPI_EJECT:        return DosEject(b);
    case FAPI_CODEPAGE:     return !b ? DosGetCp() : b == 0xFFFF ? (c ? 0 : DosCpList(0)) : DosSetCp(b);
    case FAPI_DRIVER:
        switch (b) {
        case DRVL_INFO:     NEED(p = PD(sizeof(struct fapi_drvinfo))); return DosDrvInfo(c, p);
        case DRVL_DDI:      NEED(p = PD(44)); return DosDrvDdi(c, p);
        case DRVL_RESCAN:   return DosRescanDisk(c);
        }
        return FAPI_ERROR;
    case FAPI_NET:          return net(f, b, c, d);
    case FAPI_RANDOM:       NEED(p = PB(c)); return DosRandom(p, c);
    case FAPI_KBDRATE:      return KbdRate(b);
    case FAPI_BEEP:         return DosBeep(b, c);
    case FAPI_SETTITLE:     return lib_title((char *)(b ? PB(1) : 0));
    case FAPI_CDAUDIO: {
        struct cda16 *q = (struct cda16 *)PD(sizeof *q);
        struct fapi_cdaudio x;
        NEED(q);
        x.a = q->a;
        x.b = q->b;
        x.len = q->len;
        x.buf = (u32)near_ptr(f, q->buf, q->len);
        if ((c == CDA_TOC || c == CDA_STATUS) && !x.buf)
            return E16;
        r = DosCdAudio(b, c, &x);
        q->len = x.len;
        return r;
    }
    case FAPI_SEEK:         NEED(p = PC(4)); return seek(b, p, d);
    case FAPI_QFSINFO:      NEED(p = PC(sizeof(struct fapi_fsinfo))); return DosQFSInfo(b & 0xFF, p);
    case FAPI_FREESPACE: {
        unsigned long v[2];
        NEED(p = PC(b & (FREESPACE_KB | FREESPACE_GEO) ? 8 : 4));
        r = DosFreeSpaceKB(b & 0xFF, v);
        if (!r)
            memcpy(p, v, b & (FREESPACE_KB | FREESPACE_GEO) ? 8 : 4);
        if (!r && b & FREESPACE_GEO) {
            struct nk_volinfo i2;
            NEED(p = PC(14));
            nk2(NK_VOLINFO, 'A' + (b & 0xFF), &i2);
            ((u32 *)p)[2] = i2.total_kb;        /* Cluster nennt der Kernel nicht: */
            ((u16 *)p)[6] = 0;                  /* "kein FAT" */
        }
        return r;
    }
    case FAPI_QCHILDRC:     return b ? DosQChildEnd() : DosQChildRC();
    case FAPI_SETFINFO:     NEED(p = PC(sizeof(struct fapi_finfo))); return DosSetFInfo((char *)PB(1), p);
    case FAPI_FHINFO:       NEED(p = PC(sizeof(struct fapi_fhinfo))); return fhinfo(b, p, d);
    case FAPI_LABEL:        return DosLabel(b, (void *)PC(1), d ? (char *)PD(1) : 0);
    case FAPI_VIOSETMODE:   return VioSetMode(b & 1);
    case FAPI_VIOSETCURPOS:
        return b == 0xFFFE ? VioSetCurPos(0xFF, 0xFE) : VioSetCurPos(b >> 8, b & 0xFF);
    case FAPI_KBDGETLAYOUT:             /* der Kernel hat nur die deutsche */
        NEED(p = PB(4));
        memcpy(p, "GR\0", 4);
        return 0;
    case FAPI_KBDSHIFT:     return KbdShift();
    case FAPI_VIOSETLINES:  return b && b != 25 ? FAPI_ERROR : 25;
    case FAPI_VIOGETROWS:   return VioGetRows();
    case FAPI_MOUOPEN:      return 0;
    case FAPI_VIOGETBUF:
        if (!vbuf)
            vbuf = seg_new(VioGetBuf(), 8000, SK_ALIAS);
        return vbuf ? vbuf : E16;
    case FAPI_VIOSHOWBUF:   return VioShowBuf(b, c);
    case FAPI_CACHEINFO: {
        struct fapi_cacheinfo ci;
        NEED(p = PB(c ? c : CACHEINFO_V50));
        r = lib_cacheinfo(&ci, sizeof ci);
        memcpy(p, &ci, !c ? CACHEINFO_V50 : c < sizeof ci ? c : sizeof ci);
        return r;
    }
    case FAPI_BUFRESET:     r = DosBufReset(b == 0xFFFF ? BUFR_ALL : b); return r;
    case FAPI_CWAIT:        NEED(p = PB(sizeof(struct fapi_cwait))); return DosCWait(p, c);
    case FAPI_SEM: case FAPI_SHRSEG: case FAPI_THREAD: case FAPI_QUEUE: case FAPI_PRTY: case FAPI_TIMER:
    case FAPI_NPIPE:
        return f16_ipc(fn, b, c, d, f);
    }
    return FAPI_ERROR;
}

/* Diese warten womoeglich lange; die anderen Threads laufen solange weiter */
static int waits(unsigned fn, unsigned b, unsigned c)
{
    switch (fn) {
    case FAPI_SLEEP: case FAPI_KBDCHARIN: case FAPI_CWAIT: case FAPI_YIELD: case FAPI_NET:
    case FAPI_BEEP:
        return 1;
    case FAPI_AUDIO:
        return b == AUD_WRITE || b == AUD_DRAIN || b == AUD_READ;
    case FAPI_EXECPGM:
        return (c & 0xFF) == EXEC_SYNC;
    case FAPI_READ: case FAPI_WRITE:
        return DosQHandType(b) != HT_FILE;
    }
    return 0;
}

static u16 clean(u32 s) { return seg_ok(s) ? (u16)s : 0; }

void f16_call(struct fr *f, struct thr *t) __asm__("f16_call");
void f16_call(struct fr *f, struct thr *t)
{
    struct user *u;
    struct fr *alt = top;
    unsigned fn, b, c, d, r;
    int w;

    big_lock();
    cur = t;
    if (t == &thr0)
        top = f;
    else if (t->state & TS_STOP)
        thr_hold();
    f->ss &= 0xFFFF;
    u = USR(f);
    u->ds &= 0xFFFF;
    fn = u->eax & 0xFFFF;
    b = u->ebx & 0xFFFF;
    c = u->ecx & 0xFFFF;
    d = f->edx & 0xFFFF;
    w = multi && waits(fn, b, c);
    if (w) {
        t->state |= TS_CALL;
        big_unlock();
    }
    r = call(f, fn, b, c, d);
    if (w) {
        big_lock();
        cur = t;
        t->state &= ~TS_CALL;
        if (t->state & TS_STOP)
            thr_hold();
    }
    if (pend && t == &thr0)
        sig_run();
    if (FAPI_FAILED(r))
        r = err16(r);
    u->eax = (u->eax & 0xFFFF0000) | (r & 0xFFFF);
    if (t == &thr0)
        top = alt;
    /* ein Selektor, den der Aufruf freigab, liesse sich nicht wieder laden */
    f->es = clean(f->es);
    f->fs = clean(f->fs);
    f->gs = clean(f->gs);
    if (multi)
        big_unlock();
}
