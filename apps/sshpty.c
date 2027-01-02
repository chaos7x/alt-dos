/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Textsitzung ueber SSH (6.9): Der Befehl laeuft in einer eigenen Sitzung
 * im Hintergrund (EXEC_WINDOW, wie das Konsolenfenster der Oberflaeche).
 * Hier wird ihr Bildschirm mit dem verglichen, was der Kunde schon sieht,
 * und nur der Unterschied als Folgen fuer xterm geschickt; seine Tasten
 * gehen mit VW_KEY in die Sitzung. So laufen auch EDIT, FM und die
 * DOS-Box im Textmodus, ohne von SSH zu wissen.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "ssh.h"
#include "sshsrv.h"
#include "sshio.h"
#include "sshcfg.h"

#define VioWin(sub, s, p) fapi_call(FAPI_VIOWIN, (sub), (s), (unsigned short)(p))
#define VS      8000U                   /* 80 x 50 Zellen                 */
#define LEER    0x0720U

unsigned pt_rows = 24, pt_cols = 80;
unsigned char pt_new;

static unsigned short __far *scr, __far *old;   /* jetzt / beim Kunden    */
static unsigned ses;
static struct fapi_viosnap v;

/* ---- Ausgabe -------------------------------------------------------------- */
#define ob      ((char *)io_buf)
#define OBN     1400
static unsigned on;
static int oerr;
static int ca;                          /* Farbe beim Kunden, -1 = ?      */
static unsigned cr, cc;                 /* sein Cursor (Zeile FFFF = ?)   */
static unsigned char chid;
static unsigned voff;                   /* erste sichtbare Zeile          */

static void oflush(void)
{
    if (on && !oerr && ssh_write((unsigned char *)ob, on))
        oerr = 1;
    on = 0;
}

static void oc(char c)
{
    ob[on++] = c;
    if (on > OBN - 8)
        oflush();
}

static void os(const char *s)
{
    while (*s)
        oc(*s++);
}

static void onum(unsigned n)
{
    if (n >= 100)
        oc((char)('0' + n / 100));
    if (n >= 10)
        oc((char)('0' + n / 10 % 10));
    oc((char)('0' + n % 10));
}

static void go(unsigned r, unsigned c)
{
    if (r == cr && c == cc)
        return;
    if (r == cr && c == 0)
        oc('\r');
    else {
        os("\033[");
        onum(r + 1);
        oc(';');
        onum(c + 1);
        oc('H');
    }
    cr = r;
    cc = c;
}

/* Farben der VGA -> xterm; 07h (grau auf schwarz) sind die Farben, die der
   Kunde in seinem Fenster eingestellt hat */
static void attr(unsigned a)
{
    static const char map[] = "04261537";
    if ((int)a == ca)
        return;
    ca = (int)a;
    os("\033[0");
    if ((a & 15) != 7) {
        oc(';');
        oc((char)(a & 8 ? '9' : '3'));
        oc(map[a & 7]);
    } else if (a >> 4)
        os(";37");
    if (a >> 4) {
        if (a & 0x80)
            os(";10");
        else
            os(";4");
        oc(map[(a >> 4) & 7]);
    }
    oc('m');
}

static void fresh(void)                 /* alles neu zeichnen             */
{
    unsigned i;
    for (i = 0; i < VS / 2; i++)
        old[i] = LEER;
    os("\033[0m\033[r\033[?7l\033[H\033[2J");
    ca = 7;
    cr = cc = 0;
    voff = 0;
}

static void line(unsigned r)
{
    unsigned short __far *n = scr + (r + voff) * 80, __far *o = old + r * 80;
    unsigned c = 0, e = pt_cols < 80 ? pt_cols : 80, last, k, w;
    while (e && n[e - 1] == o[e - 1])
        e--;
    if (!e)
        return;
    for (last = 80; last && n[last - 1] == LEER; last--)
        ;                               /* ab hier leer: ESC [ K          */
    while (c < e) {
        if (n[c] == o[c]) {
            c++;
            continue;
        }
        if (c >= last) {
            go(r, c);
            attr(7);
            os("\033[K");
            break;
        }
        if (cr == r && c > cc && c - cc < 5)    /* kurze Luecke: mitschicken */
            c = cc;
        go(r, c);
        w = n[c];
        attr(w >> 8);
        k = (unsigned)(cs_put(ob + on, w & 0xFF) - (ob + on));
        on += k;
        if (on > OBN - 8)
            oflush();
        c++;
        cc++;
        if (cc >= pt_cols || cc >= 80)
            cr = 0xFFFF;                /* am Rand: Terminals uneins      */
    }
    for (c = 0; c < 80; c++)
        o[c] = n[c];
}

/* -> 1 = es gab etwas zu zeigen */
static int draw(void)
{
    unsigned r, i, h = v.rows, any = on, vo;
    if (v.gfx)
        return 0;
    if (h > pt_rows)
        h = pt_rows;
    vo = 0;                             /* Fenster zu klein: dem Cursor   */
    if (v.row >= h)                     /* nach                           */
        vo = v.row - h + 1;
    if (v.scrolled && !vo && !voff && h == v.rows && v.scrolled < h) {
        if (pt_rows > h) {              /* nur der Bereich der Sitzung    */
            os("\033[1;");
            onum(h);
            oc('r');
            cr = 0xFFFF;
        }
        attr(7);
        go(h - 1, 0);
        for (i = 0; i < v.scrolled; i++)
            oc('\n');
        if (pt_rows > h) {
            os("\033[r");
            cr = 0xFFFF;
        }
        i = v.scrolled * 80;
        for (r = 0; r < (h - v.scrolled) * 80; r++)
            old[r] = old[r + i];
        for (; r < h * 80; r++)
            old[r] = LEER;
    }
    voff = vo;
    for (r = 0; r < h; r++)
        line(r);
    if (v.hidecur || v.row - voff >= h) {
        if (!chid)
            os("\033[?25l");
        chid = 1;
    } else {
        go(v.row - voff, v.col < pt_cols ? v.col : pt_cols - 1);
        if (chid)
            os("\033[?25h");
        chid = 0;
    }
    r = on != any || any;
    oflush();
    return (int)r;
}

/* ---- Tasten --------------------------------------------------------------- */
/* Scancodes der Zeichen 20h-7Eh auf der US-Tastatur                        */
static const unsigned char sc[95] = {
    0x39, 0x02, 0x28, 0x04, 0x05, 0x06, 0x08, 0x28, 0x0A, 0x0B, 0x09, 0x0D, 0x33, 0x0C, 0x34, 0x35,
    0x0B, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x27, 0x27, 0x33, 0x0D, 0x34, 0x35,
    0x03, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18,
    0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x1A, 0x2B, 0x1B, 0x07, 0x0C,
    0x29, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18,
    0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x1A, 0x2B, 0x1B, 0x29
};
/* Sondertasten: Pos1 hoch BildA | links rechts | Ende runter BildB Einf Entf */
enum { KHOME, KUP, KPGUP, KLEFT, KRIGHT, KEND, KDOWN, KPGDN, KINS, KDEL };
static const unsigned char kn[10] = { 0x47, 0x48, 0x49, 0x4B, 0x4D, 0x4F, 0x50, 0x51, 0x52, 0x53 };
static const unsigned char ks[10] = { 0x77, 0x8D, 0x84, 0x73, 0x74, 0x75, 0x91, 0x76, 0x92, 0x93 };
static const unsigned char ka[10] = { 0x97, 0x98, 0x99, 0x9B, 0x9D, 0x9F, 0xA0, 0xA1, 0xA2, 0xA3 };

static unsigned pend[2], pn;            /* fertige Tasten, noch nicht los */

static void ext(unsigned k, unsigned mod)
{
    pend[pn++] = (unsigned)(mod & 4 ? ks[k] : mod & 2 ? ka[k] : kn[k]) << 8;
}

static void fkey(unsigned n, unsigned mod)      /* 1-12                   */
{
    unsigned s;
    if (n <= 10)
        s = (mod & 4 ? 0x5E : mod & 2 ? 0x68 : mod & 1 ? 0x54 : 0x3B) + n - 1;
    else
        s = (mod & 4 ? 0x89 : mod & 2 ? 0x8B : mod & 1 ? 0x87 : 0x85) + n - 11;
    pend[pn++] = s << 8;
}

/* ein Zeichen (Codepage) als Taste; alt: Alt gehalten */
static void chr(unsigned c, int alt)
{
    unsigned s = 0;
    if (c == 13)
        s = 0x1C;
    else if (c == 10) {
        s = 0x1C;
        c = 13;
    } else if (c == 9)
        s = 0x0F;
    else if (c == 8 || c == 127) {
        s = 0x0E;
        c = 8;
    } else if (c == 27)
        s = 0x01;
    else if (c && c < 27)
        s = sc['a' - 33 + c];
    else if (c >= 32 && c < 127)
        s = sc[c - 32];
    else if (c == 28)
        s = 0x2B;
    else if (c == 29)
        s = 0x1B;
    else if (!c)
        return;
    if (alt) {
        if (s >= 0x02 && s <= 0x0D)     /* Alt+1 ... Alt+=                */
            s += 0x76;
        c = 0;
    }
    pend[pn++] = s << 8 | c;
}

/* Eingang auswerten: naechste Taste -> Zahl der verbrauchten Byte, 0 =
   Folge noch nicht ganz da */
static unsigned key(int late)
{
    int c = io_peek(0), d;
    unsigned i, a = 0, b = 0, n = 0, m;
    unsigned long u;
    if (c < 0)
        return 0;
    if (c == 27) {
        d = io_peek(1);
        if (d < 0) {
            if (!late)
                return 0;
            chr(27, 0);
            return 1;
        }
        if (d == 'O' || d == '[') {
            c = io_peek(2);
            if (c < 0) {
                if (!late)
                    return 0;
                chr((unsigned)d, 1);
                return 2;
            }
            for (i = 2; (c = io_peek(i)) >= 0 && i < 24; i++) {
                if (c >= '0' && c <= '9') {
                    if (n)
                        b = b * 10 + c - '0';
                    else
                        a = a * 10 + c - '0';
                } else if (c == ';')
                    n++;
                else if (c >= 0x40)
                    break;
            }
            if (c < 0)
                return late ? i : 0;
            i++;
            m = b ? b - 1 : 0;          /* 1 Umschalt, 2 Alt, 4 Strg      */
            switch (c) {
            case 'A': ext(KUP, m); break;
            case 'B': ext(KDOWN, m); break;
            case 'C': ext(KRIGHT, m); break;
            case 'D': ext(KLEFT, m); break;
            case 'H': ext(KHOME, m); break;
            case 'F': ext(KEND, m); break;
            case 'Z': pend[pn++] = 0x0F00; break;
            case 'P': case 'Q': case 'R': case 'S':
                fkey((unsigned)c - 'P' + 1, m);
                break;
            case '~':
                switch (a) {
                case 1: case 7: ext(KHOME, m); break;
                case 2: ext(KINS, m); break;
                case 3: ext(KDEL, m); break;
                case 4: case 8: ext(KEND, m); break;
                case 5: ext(KPGUP, m); break;
                case 6: ext(KPGDN, m); break;
                default:
                    if (a >= 11 && a <= 15) fkey(a - 10, m);
                    else if (a >= 17 && a <= 21) fkey(a - 11, m);
                    else if (a == 23 || a == 24) fkey(a - 12, m);
                }
                break;
            }
            return i;
        }
        if (d < 0x80) {
            chr((unsigned)d, 1);
            return 2;
        }
        return 1;
    }
    if (c < 0x80) {
        chr((unsigned)c, 0);
        return 1;
    }
    n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    u = (unsigned)c & (0x3F >> n);
    for (i = 1; i <= n; i++) {
        d = io_peek(i);
        if (d < 0)
            return late ? i : 0;
        if ((d & 0xC0) != 0x80)
            return i;
        u = u << 6 | (unsigned)(d & 0x3F);
    }
    if (n && (d = cs_from(u)) > 0)
        chr((unsigned)d, 0);
    return i;
}

static void keys(void)
{
    static unsigned t0, half;
    unsigned n;
    for (;;) {
        while (pn) {
            /* Strg+C (VW_BREAK) wirkt wie an der Tastatur                */
            n = VioWin(VW_KEY, ses, pend[0]);
            if (n == FAPI_ERR_AGAIN)
                return;                 /* Ring voll: spaeter             */
            pend[0] = pend[1];
            pn--;
        }
        n = key(half && (unsigned)(DosQTicks() - t0) >= 10);
        if (!n) {
            if (!half && io_have()) {   /* Esc allein: 0,1 s warten       */
                half = 1;
                t0 = DosQTicks();
            }
            if (!io_have())
                half = 0;
            return;
        }
        half = 0;
        io_get(0, n);
    }
}

/* ---- Sitzung -------------------------------------------------------------- */
/* Tasks der Sitzung beenden, Kinder zuerst */
static void kill_all(void)
{
    static struct fapi_proc p;
    static unsigned char use[96], par[96];
    unsigned t, n, k, any, pass;
    for (pass = 0; pass < 8; pass++) {
        for (n = 0; n < 96; n++) {
            if (FAPI_FAILED(DosProc(PROC_INFO, n, &p)))
                break;
            use[n] = p.state && p.session == (unsigned char)ses;
            par[n] = p.parent;
        }
        any = 0;
        for (t = 0; t < n; t++) {
            if (!use[t])
                continue;
            any = 1;
            for (k = 0; k < n && !(use[k] && par[k] == (unsigned char)t); k++)
                ;
            if (k == n)
                DosProc(PROC_KILL, t, &p);
        }
        if (!any)
            return;
        DosSleep(50);
    }
}

extern unsigned run_err;                /* task_sshsrv.c                  */
int pty_run(const char *cmd)
{
    unsigned r, sel, wait = 20, still = 0;
    sel = DosAllocSeg(2 * VS);
    if (FAPI_FAILED(sel)) {
        run_err = sel;
        return -1;
    }
    scr = (unsigned short __far *)((unsigned long)sel << 16);
    old = scr + VS / 2;
    r = DosExecPgm(cmd, EXEC_WINDOW | EXEC_REMOTE);
    if (!(r & 0x8000) || FAPI_FAILED(r)) {
        run_err = r;
        DosFreeSeg(sel);
        return -1;
    }
    ses = r & 0xFF;
    if (pt_rows >= 41)                  /* 43 oder 50 Zeilen, ohne die    */
        VioWin(VW_LINES, ses, pt_rows >= 48 ? 50 : 43);     /* Leisten    */
    v.bufo = 0;
    v.bufs = sel;
    on = pn = oerr = chid = 0;
    pt_new = 1;
    for (;;) {
        if (VioWin(VW_SNAP, ses, &v))
            break;                      /* Programm zu Ende               */
        if (pt_new) {
            pt_new = 0;
            if (!pt_rows)
                pt_rows = 24;
            if (!pt_cols)
                pt_cols = 80;
            fresh();
        }
        if (draw())
            still = 0;
        else if (still < 200)
            still++;
        if (oerr)
            break;
        r = io_have();
        wait = still < 10 ? 20 : still < 60 ? 40 : 100;
        if (io_poll(wait) || io_end > 1)
            break;
        if (io_have() != r)
            still = 0;
        keys();
    }
    kill_all();
    if (!oerr && io_end < 2) {          /* Zeile unter dem Bild           */
        r = v.rows < pt_rows ? v.rows : pt_rows;
        attr(7);
        for (; r > 1; r--)
            for (sel = 0; sel < 80; sel++)
                if (old[(r - 1) * 80 + sel] != LEER)
                    goto da;
da:     sel = v.bufs;
        os("\033[?7h\033[?25h\033[0m");
        cr = 0xFFFF;
        go(r - 1, 0);
        os("\r\n");
        oflush();
    }
    DosFreeSeg(sel);
    return 0;
}
