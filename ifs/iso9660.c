/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ISO9660.IFS - nachladbares Dateisystem fuer CD-ROMs (ISO 9660), nur lesend
 *
 * CONFIG.SYS:  IFS=ISO9660.IFS
 *
 * Ein IFS-Modul ist aufgebaut wie ein Geraetetreiber (dcrt0.asm, Ring 0).
 * Der Kernel ruft es mit struct ifs_req (include/ifsmod.h) auf; Bloecke
 * (2048 Byte) liest es ueber DevHlp DH_BLKREAD in den DMA-Puffer des
 * Kernels. Vor jedem Oeffnen und jeder Verzeichnisliste prueft der Kernel
 * den Datentraeger neu (IFSM_MOUNT) - CDs werden gewechselt.
 *
 * Unterstuetzt: Primary Volume Descriptor, Verzeichnisse beliebiger Tiefe,
 * Namen ohne Versionsnummer (";1") und ohne Schlusspunkt; Joliet (Windows
 * 95: Supplementary Volume Descriptor mit UCS-2-Namen bis 64 Zeichen) -
 * gibt es ihn, gilt sein Verzeichnisbaum: lange Namen in Originalschreibung
 * (UCS-2 -> CP437, Unbekanntes als '_'), dazu je Eintrag ein 8.3-Ersatzname
 * fuer Programme ohne FX_FLAG_LONGNAMES (NAME~n.EXT, n = Nummer des
 * Eintrags im Verzeichnis, also eindeutig und bei jedem Lesen gleich).
 * Pfade duerfen beide Namen mischen. Ohne Joliet: ISO 9660:1999 (Enhanced
 * Volume Descriptor, Version 2, Namen bis 207 Byte) oder Rock Ridge (Unix-
 * CDs: Namen in den NM-Eintraegen des System Use Area, auch ueber Fort-
 * setzungsbloecke CE, verlegte tiefe Verzeichnisse ueber CL/RE). Solche
 * Namen sind Bytes - gueltiges UTF-8 wird als UTF-8 gelesen, sonst
 * Latin-1, beides nach CP437. Vorrang: Joliet, 9660:1999, Rock Ridge,
 * nur ISO. Rechte, Zeiten und Links aus Rock Ridge werden nicht benutzt.
 * Dateien in mehreren Extents (sehr selten) werden nicht gelesen.
 *
 * Audio-CDs (6.7): beginnt die CD mit einer Audiospur und hat kein ISO 9660,
 * steht im Stamm je Audiospur eine Datei "Spur01.WAV" (wie cdfs unter
 * Linux): 44 Byte WAV-Kopf, dahinter der Ton roh (READ CD ueber DH_CDDA),
 * 44,1 kHz, 16 Bit, stereo. Die Nummer ist die der Spur, Datenspuren
 * fehlen. CDs mit ISO 9660 und Audiospuren (Spiele) zeigen nur ihre
 * Dateien.
 *
 * Gebaut mit -zu wie die Treiber: SS ist der Kernelstack, also keine
 * Adressen lokaler Variablen weitergeben.
 */
#include "../drivers/drvlib.h"
#include "../include/ifsmod.h"

#define IREQ ((struct ifs_req __far *)MK_FP(req_sel, req_off))

/* n Bytes von src nach dst (beide far) */
void far_cpy(void __far *dst, const void __far *src, unsigned n);
#pragma aux far_cpy = "push ds" "mov ds,dx" "shr cx,1" "rep movsw" "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__di __si __cx];

static unsigned      dmasel;            /* DMA-Puffer des Kernels (2048 Byte) */

/* Zustand je Blockgeraet (6.2, Big Lock): der Kernel ruft das Modul je
   Laufwerk unter dessen Laufwerkssperre - zwei CDs (oder CD und ISO-Loop)
   arbeiten gleichzeitig, ein Auftrag kann beim Lesen schlafen, waehrend
   ein anderer fuer ein anderes Geraet laeuft. Alles, was ueber einen
   Lesezugriff lebt, steht deshalb hier; S zeigt auf den Zustand des
   laufenden Auftrags und wird nach jedem Lesen (rd) neu gesetzt. */
#define NSLOT 4                         /* gleichzeitig benutzte Geraete  */
struct cur;
struct st {
    unsigned      dev;                  /* Blockgeraet, FFFFh = frei      */
    unsigned char busy;                 /* Auftrag laeuft (evtl. schlafend) */
    unsigned char ok;                   /* eingehaengt (mount gelungen)    */
    unsigned      age;                  /* zuletzt benutzt (Zaehler)       */
    unsigned long root_ext, root_len;
    unsigned char joliet;               /* Baum aus dem Joliet-Deskriptor  */
    unsigned char lng;                  /* lange Namen (Joliet, 1999, RR)  */
    unsigned char bytes;                /* Namen als Bytes (1999, RR)      */
    unsigned char rr;                   /* Rock Ridge (SUSP im PVD-Baum)   */
    unsigned char sp_skip;              /* SUSP: Bytes vor dem System Use  */
    char          volid[12];            /* Bezeichnung (aus dem PVD)       */
    struct {                            /* gefundener Verzeichniseintrag   */
        char          name[IFS_NAMELEN];
        char          alias[13];        /* 8.3-Ersatzname, "" = name ist 8.3 */
        unsigned long ext, size;
        unsigned char flags;            /* 02h Verzeichnis, 01h versteckt  */
        unsigned      date, time;       /* FAT-Format                      */
    } ent;
    unsigned short uname[IFS_NAMELEN];  /* Joliet-/UTF-8-Name als UCS-2    */
    unsigned char ent_lossy;
    unsigned char raw[256];             /* Name als Bytes (1999, RR)       */
    unsigned      rlen;
    unsigned char rr_nm, rr_re;         /* Rock Ridge: laufender Eintrag   */
    unsigned long ce_blk, cl_loc;
    unsigned      ce_off, ce_len;
    unsigned      ent_idx;
    char          want[13], cand[13], eb[13], nm[IFS_NAMELEN];
    char          fa_sv[IFS_NAMELEN], fa_b[13];         /* fill_alias      */
    unsigned char cdda;                 /* Audio-CD: Spuren in trk[]       */
    char          np_out[IFS_PATHLEN], np_comp[IFS_PATHLEN];  /* namepath  */
    unsigned      sig;                  /* Pruefsumme des PVD: dieselbe CD? */
    unsigned long o_ext, o_len;         /* ... und derselbe Stamm          */
    char          wp[IFS_PATHLEN];      /* zuletzt gefundenes Verzeichnis  */
    unsigned      wp_n;                 /* ... Laenge, 0 = keins gemerkt   */
    struct cur   *c;                    /* Lesemarke dieses READDIR        */
    unsigned long wp_ext, wp_len;
};
static struct st st_tab[NSLOT];
static struct st *S;

/* Lesemarken fuer READDIR (6.8): der Kernel fragt nach Eintrag 0, 1, 2 ...,
   ohne Marke fing jede Frage vorn im Verzeichnis an (bei 600 Dateien 600mal,
   das 8.3-Ersatznamen-Zaehlen noch einmal so oft). Die Marke steht auf dem
   zuletzt gelieferten Eintrag n; Eintraege davor sind gezaehlt:
   grund[] sind die letzten Grundformen (basis) mit ihrer Haeufigkeit,
   sieb[] ein Bloom-Filter ueber alle - sagt es "nie gesehen", ist der
   Eintrag sicher der erste mit dieser Grundform. Im Zweifel zaehlt
   fill_alias wie frueher von vorn. Zwei Marken, damit sich zwei Boxen
   (oder DIR und XCOPY) nicht gegenseitig verdraengen. */
#define NCUR    2
#define NGRUND  8
#define SIEB    1024                    /* Byte, Zweierpotenz             */
struct cur {
    unsigned      dev;                  /* FFFFh = frei                   */
    unsigned char busy;                 /* Auftrag benutzt sie (schlaeft)  */
    unsigned      age;
    unsigned long ext, len;             /* Verzeichnis                    */
    unsigned long blk;                  /* Block und Stelle darin         */
    unsigned      off;
    unsigned      n;                    /* Nummer des Eintrags dort       */
    unsigned      noted;                /* so viele Eintraege sind gezaehlt */
    unsigned      hand;                 /* naechster Platz in grund[]     */
    struct {
        char      b[13];
        unsigned  cnt;                  /* 0 = Platz frei                 */
    } grund[NGRUND];
    unsigned char sieb[SIEB];
};
static struct cur cur_tab[NCUR];
/* Audio-CD: Anfang je Spur (Rahmen) in den ersten 404 Byte von uname, das
   dann niemand braucht; T_DATA = Datenspur, dahinter der Auslauf */
#define trk       ((unsigned long *)uname)
#define T_DATA    0x80000000UL
#define acd       (S->cdda)
static unsigned clock_;
#define root_ext  (S->root_ext)
#define root_len  (S->root_len)
#define joliet    (S->joliet)
#define lng       (S->lng)
#define bytes     (S->bytes)
#define rr        (S->rr)
#define sp_skip   (S->sp_skip)
#define volid     (S->volid)
#define ent       (S->ent)
#define uname     (S->uname)
#define ent_lossy (S->ent_lossy)
#define raw       (S->raw)
#define rlen      (S->rlen)
#define rr_nm     (S->rr_nm)
#define rr_re     (S->rr_re)
#define ce_blk    (S->ce_blk)
#define cl_loc    (S->cl_loc)
#define ce_off    (S->ce_off)
#define ce_len    (S->ce_len)
#define ent_idx   (S->ent_idx)
#define want      (S->want)
#define cand      (S->cand)
#define eb        (S->eb)
#define nm        (S->nm)

static unsigned char __far *blk(void)
{
    return MK_FP(dmasel, 0);
}

/* Block lesen - Schlafpunkt: danach gilt wieder der eigene Zustand */
static int rd(unsigned dev, unsigned long lba)
{
    struct st *me = S;
    int r = devhlp(DH_BLKREAD, (unsigned)(lba >> 16), dev, (unsigned)lba) ? -1 : 0;
    S = me;
    return r;
}

static unsigned long le32(unsigned char __far *p)
{
    return (p[0] | ((unsigned)p[1] << 8)) |
           ((unsigned long)(p[2] | ((unsigned)p[3] << 8)) << 16);
}

static char up(char c)
{
    unsigned char u = (unsigned char)c;
    if (u >= 'a' && u <= 'z')
        return (char)(u - 32);
    if (u == 0x84) return (char)0x8E;   /* CP437: ae oe ue              */
    if (u == 0x94) return (char)0x99;
    if (u == 0x81) return (char)0x9A;
    return c;
}

/* CP437 80h-FFh -> Unicode (ganze Codepage) */
static const unsigned short cp_uni[128] = {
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

/* Tabelle der aktiven Codepage (CHCP), beim Einhaengen geholt; 0 = 437 */
static unsigned short __far *ctab;

static unsigned char uni2cp(unsigned u)
{
    unsigned i;
    if (u < 0x80)
        return (unsigned char)u;
    for (i = 0; i < 128; i++)
        if ((ctab ? ctab[i] : cp_uni[i]) == u)
            return (unsigned char)(0x80 + i);
    return 0;
}

/* Joliet-Name des letzten take() als UCS-2; ent_lossy: hat '_' fuer
   Zeichen ausserhalb CP437 -> dem Kernel melden (DH_UNINOTE), damit eine
   Kopie auf FAT das Original bekommt (Unicode Stufe 1) */

static int ok83(unsigned char c)        /* in 8.3-Namen erlaubt         */
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80 ||
           c == '$' || c == '%' || c == '\'' || c == '-' || c == '_' ||
           c == '@' || c == '~' || c == '!' || c == '(' || c == ')' ||
           c == '{' || c == '}' || c == '^' || c == '#' || c == '&';
}

/* Grundform fuer den 8.3-Ersatznamen (wie Windows 95): bis 6 erlaubte
   Zeichen vor dem letzten Punkt, "." und bis 3 danach. Ist der Name schon
   8.3, steht er gross in b und das Ergebnis ist 1. */
static int basis(const char *n, char *b)
{
    unsigned len, dot = 0xFFFF, i, k = 0, e = 0, valid = 1;

    for (len = 0; n[len]; len++)
        if (n[len] == '.')
            dot = len;
    for (i = 0; i < len; i++)
        if (n[i] == '.' ? i != dot : !ok83((unsigned char)up(n[i])))
            valid = 0;
    if (dot == 0xFFFF ? len > 8 : (dot > 8 || len - dot - 1 > 3 || dot == 0))
        valid = 0;
    if (valid) {
        for (i = 0; i < len; i++)
            b[i] = up(n[i]);
        b[len] = 0;
        return 1;
    }
    for (i = 0; i < len && i != dot && k < 6; i++)
        if (ok83((unsigned char)up(n[i])))
            b[k++] = up(n[i]);
    if (dot != 0xFFFF) {
        b[k++] = '.';
        for (i = dot + 1; i < len && e < 3; i++)
            if (ok83((unsigned char)up(n[i])))
                b[k++] = up(n[i]), e++;
        if (!e)
            k--;
    }
    b[k] = 0;
    return 0;
}

/* Ersatzname aus Grundform und Zaehler: STAMM~k.EXT (8 Zeichen vorn) */
static void alias_of(const char *b, unsigned cnt, char *a)
{
    static char sfx[7];
    unsigned i = 6, s, k, o = 0;

    sfx[6] = 0;
    do {
        sfx[--i] = (char)('0' + cnt % 10);
        cnt /= 10;
    } while (cnt && i > 1);
    sfx[--i] = '~';
    s = 6 - i;
    for (k = 0; b[k] && b[k] != '.' && o < 8 - s; k++)
        a[o++] = b[k];
    while (b[k] && b[k] != '.')
        k++;
    for (; sfx[i]; i++)
        a[o++] = sfx[i];
    while (b[k])
        a[o++] = b[k++];
    a[o] = 0;
}

static int strcmp_n(const char *a, const char *b)  /* 0 = gleich */
{
    while (*a && *a == *b)
        a++, b++;
    return *a != *b;
}

static const char *ext_of(const char *s)
{
    const char *e = "";
    for (; *s; s++)
        if (*s == '.')
            e = s;
    return e;
}

/* ---- Audio-CD ---------------------------------------------------------- */
#define WAVHDR  44

/* l * 2352 ohne Laufzeitbibliothek: 2048 + 256 + 32 + 16 */
static unsigned long f2b(unsigned long l)
{
    return (l << 11) + (l << 8) + (l << 5) + (l << 4);
}

/* b / 2352 in zwei 16-Bit-Schritten (auch 286) */
unsigned long b2f(unsigned long b);
#pragma aux b2f = "mov cx,2352" "mov bx,ax" "mov ax,dx" "xor dx,dx" "div cx" \
    "xchg ax,bx" "div cx" "mov dx,bx" __parm [__dx __ax] __value [__dx __ax] \
    __modify [__bx __cx];

/* TOC lesen; 0 = CD beginnt mit einer Audiospur */
static int cdda_mount(unsigned dev)
{
    static const char vn[] = "AUDIO-CD";
    struct st *me = S;
    unsigned char __far *b;
    unsigned k, n;
    unsigned long v;

    k = devhlp(DH_CDDA, 0, dev | CDDA_TOC, 0);
    S = me;
    acd = 0;
    if (k)
        return -1;
    b = blk();
    n = b[3] - b[2] + 1;                /* 1 bis 99, prueft der Kernel     */
    if (b[4 + 1] & 4)
        return -1;                      /* Datenspur zuerst                */
    acd = b[2];                         /* Nummer der ersten Spur          */
    for (k = 0, b += 4; k <= n; k++, b += 8) {
        v = ((unsigned long)((b[4] << 8) | b[5]) << 16) | ((b[6] << 8) | b[7]);
        trk[k] = v | (b[1] & 4 && k < n ? T_DATA : 0);
    }
    trk[k] = 0xFFFFFFFFUL;              /* Ende                            */
    for (k = 0; (volid[k] = vn[k]) != 0; k++)
        ;
    joliet = bytes = rr = 0;
    lng = 1;                            /* "Spur01.WAV" + 8.3 "SPUR01.WAV" */
    ent_lossy = 0;
    root_ext = root_len = 0;
    return 0;
}

/* k-te Spur der CD nach ent; 0 ok, 1 Datenspur, -1 keine mehr */
static int cdda_ent(unsigned k)
{
    static const char fn[] = "Spur00.WAV";
    unsigned long a = trk[k], e = trk[k + 1];
    unsigned i, t = acd + k;

    if (e == 0xFFFFFFFFUL)              /* a ist schon der Auslauf         */
        return -1;
    if (a & T_DATA)
        return 1;
    /* CD-Extra: vor der Datensitzung liegen Aus-, Ein- und Vorlauf
       (6750 + 4500 + 150 Rahmen), die sich nicht lesen lassen */
    if (e & T_DATA) {
        e &= ~T_DATA;
        if (e - a > 11400)
            e -= 11400;
    }
    if (e < a)
        e = a;
    for (i = 0; (ent.name[i] = fn[i]) != 0; i++)
        ;
    for (i = 0; t >= 10; t -= 10)
        i++;
    ent.name[4] = (char)('0' + i);
    ent.name[5] = (char)('0' + t);
    ent.alias[0] = 0;
    ent.ext = a;
    ent.size = f2b(e - a) + WAVHDR;
    ent.flags = 0;
    ent.date = 0x21;                    /* 01.01.1980: die CD nennt keins  */
    ent.time = 0;
    return 0;
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/* Lesen aus einer Spur: fsdata = erster Rahmen, first = 1 */
static void cdda_read(struct ifs_req __far *r, unsigned len)
{
    static const unsigned char hd[WAVHDR] = {
        'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ', 16, 0, 0, 0,
        1, 0, 2, 0,                     /* PCM, 2 Kanaele                  */
        0x44, 0xAC, 0, 0,               /* 44100 Hz                        */
        0x10, 0xB1, 2, 0,               /* 176400 Byte je Sekunde          */
        4, 0, 16, 0,
        'd', 'a', 't', 'a', 0, 0, 0, 0
    };
    unsigned long pos = r->pos, size = r->f.size, q, f;
    unsigned done = 0, o, n, k;
    struct st *me = S;

    while (done < len) {
        if (pos < WAVHDR) {             /* raw: bei Audio-CDs frei         */
            for (k = 0; k < WAVHDR; k++)
                raw[k] = hd[k];
            put32(raw + 4, size - 8);
            put32(raw + 40, size - WAVHDR);
            n = WAVHDR - (unsigned)pos;
            if (n > len - done)
                n = len - done;
            far_cpy(MK_FP(r->sel, r->off + done), (void __far *)(raw + (unsigned)pos), n);
        } else {
            q = b2f(pos - WAVHDR);
            o = (unsigned)(pos - WAVHDR) - (unsigned)q * CDA_FRAME;
            f = r->f.fsdata + q;
            q = size - pos;             /* Rahmen bis zum Ende der Spur    */
            k = r->dev;
            k |= q >= 16UL * CDA_FRAME ? 15 << 8 : (unsigned)q / CDA_FRAME << 8;
            if (o >= CDA_FRAME / 2) {
                o -= CDA_FRAME / 2;
                k |= CDDA_HALF;
            }
            k = devhlp(DH_CDDA, (unsigned)(f >> 16), k, (unsigned)f);
            S = me;
            if (k) {
                r->status = done ? 0 : 1;   /* Teilergebnis zaehlt         */
                r->result = done;
                return;
            }
            n = CDA_FRAME / 2 - o;
            if (n > len - done)
                n = len - done;
            far_cpy(MK_FP(r->sel, r->off + done), blk() + o, n);
        }
        done += n;
        pos += n;
    }
    r->result = done;
    r->status = 0;
}

/* Primary Volume Descriptor suchen, sonst Audio-CD; 0 = ok */
static int mount_vd(unsigned dev)
{
    unsigned long lba;
    unsigned char __far *b;
    int found = 0;
    unsigned k;

    unsigned long ev_ext = 0, ev_len = 0;
    unsigned o;

    if (acd && cdda_mount(dev) == 0)    /* war eine Audio-CD: die TOC      */
        return 0;                       /* genuegt (Block 16 gaebe Fehler) */
    joliet = lng = bytes = rr = sp_skip = 0;
    for (lba = 16; lba < 48; lba++) {
        if (rd(dev, lba))
            return lba == 16 ? cdda_mount(dev) : -1;
        b = blk();
        if (b[1] != 'C' || b[2] != 'D' || b[3] != '0' || b[4] != '0' || b[5] != '1')
            break;
        if (b[0] == 1 && !found) {      /* Primary                       */
            if (!joliet) {
                root_ext = le32(b + 156 + 2);
                root_len = le32(b + 156 + 10);
            }
            for (k = 0; k < 11 && b[40 + k] >= ' '; k++)
                volid[k] = (char)b[40 + k];
            while (k > 0 && volid[k - 1] == ' ')
                k--;
            volid[k] = 0;
            for (k = 0, o = 1; k < 896; k += 2)     /* samt Datum der CD */
                o = ((o << 1) | (o >> 15)) + *(unsigned __far *)(b + k);
            S->sig = o ? o : 1;
            found = 1;
        } else if (b[0] == 2 && b[88] == '%' && b[89] == '/' &&
                   (b[90] == '@' || b[90] == 'C' || b[90] == 'E')) {
            root_ext = le32(b + 156 + 2);       /* Joliet: UCS-2-Baum    */
            root_len = le32(b + 156 + 10);
            joliet = 1;
        } else if (b[0] == 2 && b[6] == 2) {    /* ISO 9660:1999 (EVD)   */
            ev_ext = le32(b + 156 + 2);
            ev_len = le32(b + 156 + 10);
        } else if (b[0] == 255)
            break;
    }
    if (!found)
        return cdda_mount(dev);
    if (joliet) {
        lng = 1;
        return 0;
    }
    if (ev_ext) {
        root_ext = ev_ext;
        root_len = ev_len;
        lng = bytes = 1;
        return 0;
    }
    /* Rock Ridge: "." des Stamms beginnt sein System Use mit SP BE EF */
    if (rd(dev, root_ext))
        return -1;
    b = blk();
    o = 34;                             /* 33 + Namenslaenge 1 (ungerade) */
    if (b[0] >= o + 7 && b[o] == 'S' && b[o + 1] == 'P' &&
        b[o + 4] == 0xBE && b[o + 5] == 0xEF) {
        sp_skip = b[o + 6];
        rr = lng = bytes = 1;
    }
    return 0;
}

/* Einhaengen: der Kernel ruft es vor jedem Oeffnen und jeder Liste. Ist es
   noch dieselbe CD, gelten Lesemarken und gemerktes Verzeichnis weiter */
static int mount(unsigned dev)
{
    unsigned alt = S->sig, k;
    int r;

    S->sig = 0;                         /* Audio-CD, Fehler: keine        */
    r = mount_vd(dev);
    if (!alt || alt != S->sig || r || S->o_ext != root_ext || S->o_len != root_len) {
        S->wp_n = 0;
        for (k = 0; k < NCUR; k++)
            if (cur_tab[k].dev == dev)
                cur_tab[k].dev = 0xFFFF;
        S->o_ext = root_ext;
        S->o_len = root_len;
    }
    return r;
}

/* Name aus Bytes (ISO 9660:1999, Rock Ridge): gueltiges UTF-8 als UTF-8,
   sonst Latin-1; nach CP437 wie bei Joliet */

static unsigned name_bytes(void)
{
    unsigned i = 0, k = 0, c, b;
    ent_lossy = 0;
    while (i < rlen && k < IFS_NAMELEN - 1) {
        c = raw[i];
        if (c >= 0xC2 && c <= 0xDF && i + 1 < rlen && (raw[i + 1] & 0xC0) == 0x80) {
            c = ((c & 0x1F) << 6) | (raw[i + 1] & 0x3F);
            i += 2;
        } else if (c >= 0xE0 && c <= 0xEF && i + 2 < rlen &&
                   (raw[i + 1] & 0xC0) == 0x80 && (raw[i + 2] & 0xC0) == 0x80) {
            c = ((c & 0x0F) << 12) | ((raw[i + 1] & 0x3F) << 6) | (raw[i + 2] & 0x3F);
            i += 3;
            if (c < 0x800)
                c = '_';                /* ueberlange Form              */
        } else if (c >= 0xF0 && c <= 0xF4 && i + 3 < rlen &&
                   (raw[i + 1] & 0xC0) == 0x80) {
            c = 0xFFFD;                 /* ausserhalb UCS-2              */
            i += 4;
        } else
            i++;                        /* ASCII oder Latin-1            */
        if (c == ';' && !rr)
            break;                      /* 1999: Versionsnummer          */
        uname[k] = (unsigned short)(c == 0xFFFD ? '_' : c);
        b = c < ' ' ? 0 : uni2cp(c);
        if (!b)
            ent_lossy = 1;
        ent.name[k++] = b ? (char)b : '_';
    }
    return k;
}

/* Rock Ridge: Zustand des laufenden Eintrags */

/* SUSP-Eintraege eines System Use Area auswerten */
static void su_parse(unsigned char __far *p, unsigned n)
{
    unsigned l, k;
    while (n >= 4) {
        l = p[2];
        if (l < 4 || l > n)
            break;
        if (p[0] == 'N' && p[1] == 'M' && l >= 5 && !(p[4] & 6)) {
            for (k = 5; k < l && rlen < sizeof(raw); k++)
                raw[rlen++] = p[k];
            rr_nm = 1;
        } else if (p[0] == 'C' && p[1] == 'E' && l >= 28) {
            ce_blk = le32(p + 4);
            ce_off = (unsigned)le32(p + 12);
            ce_len = (unsigned)le32(p + 20);
        } else if (p[0] == 'R' && p[1] == 'E')
            rr_re = 1;
        else if (p[0] == 'C' && p[1] == 'L' && l >= 12)
            cl_loc = le32(p + 4);
        else if (p[0] == 'S' && p[1] == 'T')
            break;
        p += l;
        n -= l;
    }
}

/* Eintrag in ent uebernehmen */
static void take(unsigned char __far *r)
{
    unsigned nl = r[32], k, y, i, c;

    k = 0;
    if (bytes && !rr) {                 /* ISO 9660:1999                 */
        for (rlen = 0; rlen < nl && rlen < sizeof(raw); rlen++)
            raw[rlen] = r[33 + rlen];
        k = name_bytes();
    } else if (joliet) {                       /* UCS-2, gross zuerst           */
        ent_lossy = 0;
        for (i = 0; i + 1 < nl && k < IFS_NAMELEN - 1; i += 2) {
            unsigned b;
            c = (r[33 + i] << 8) | r[34 + i];
            if (c == ';')
                break;
            uname[k] = (unsigned short)c;
            b = c < ' ' ? 0 : uni2cp(c);
            if (!b)
                ent_lossy = 1;
            ent.name[k++] = b ? (char)b : '_';
        }
    } else
        for (k = 0; k < nl && k < IFS_NAMELEN - 1 && r[33 + k] != ';'; k++)
            ent.name[k] = up((char)r[33 + k]);
    while (k > 0 && ent.name[k - 1] == '.')
        k--;                            /* "README." -> "README"        */
    ent.name[k] = 0;
    ent.alias[0] = 0;
    ent.ext = le32(r + 2);
    ent.size = le32(r + 10);
    ent.flags = r[25];
    y = r[18] < 80 ? 0 : r[18] - 80;    /* Jahre seit 1900 -> seit 1980  */
    ent.date = (y << 9) | ((r[19] & 15) << 5) | (r[20] & 31);
    ent.time = ((r[21] & 31) << 11) | ((r[22] & 63) << 5) | ((r[23] & 63) >> 1);
    if (rr) {                           /* System Use hinter dem Namen   */
        i = 33 + nl + !(nl & 1) + sp_skip;
        rlen = 0;
        rr_nm = rr_re = 0;
        ce_len = 0;
        cl_loc = 0;
        if (i < r[0])
            su_parse(r + i, r[0] - i);
    }
}

/* Eintrag bei off im Block lba nach ent; bei Rock Ridge Fortsetzungen
   (CE) und verlegte Verzeichnisse (CL) nachlesen, danach den Verzeich-
   nisblock wieder in den Puffer. 0 = ok, 1 = auslassen (RE), -1 = Fehler */
static int getent(unsigned dev, unsigned long lba, unsigned off)
{
    unsigned n, reread = 0, co, cn;
    take(blk() + off);
    if (!rr)
        return 0;
    for (n = 0; ce_len && n < 4; n++) {
        co = ce_off;
        cn = ce_len;
        ce_len = 0;
        if (co >= 2048 || cn > 2048 - co)
            break;
        reread = 1;
        if (rd(dev, ce_blk))
            break;
        su_parse(blk() + co, cn);
    }
    if (cl_loc) {                       /* tiefes Verzeichnis, verlegt   */
        reread = 1;
        if (rd(dev, cl_loc) == 0) {
            ent.ext = cl_loc;
            ent.size = le32(blk() + 10);    /* aus seinem "."-Eintrag    */
            ent.flags |= 2;
        }
    }
    if (reread && rd(dev, lba))
        return -1;
    if (rr_nm) {
        n = name_bytes();
        ent.name[n] = 0;
    } else
        ent_lossy = 0;
    return rr_re;
}

/* gefundener Eintrag geht an den Kernel: Original des Joliet-Namens melden */
static void uni_tell(void)
{
    unsigned n;
    if (!lng || !ent_lossy)
        return;
    for (n = 0; ent.name[n]; n++)
        ;
    devhlp(DH_UNINOTE, n, (unsigned)ent.name, (unsigned)uname);
}

/* ---- Lesemarken --------------------------------------------------------- */

/* Marke fuer das Verzeichnis holen, sonst eine freie bzw. die aelteste
   neu ansetzen; 0 = alle in Arbeit (dann geht es ohne) */
static struct cur *cur_get(unsigned dev, unsigned long ext, unsigned long len)
{
    struct cur *c, *best = 0;
    unsigned i;

    for (i = 0; i < NCUR; i++) {
        c = &cur_tab[i];
        if (c->busy)
            continue;
        if (c->dev == dev && c->ext == ext && c->len == len) {
            c->age = ++clock_;
            return c;
        }
        if (!best || c->dev == 0xFFFF ||
            (best->dev != 0xFFFF &&
             (unsigned)(clock_ - c->age) > (unsigned)(clock_ - best->age)))
            best = c;
    }
    if (best) {
        best->dev = dev;
        best->ext = ext;
        best->len = len;
        best->age = ++clock_;
        best->noted = 0xFFFF;           /* cur_zero ist noch noetig       */
    }
    return best;
}

static void cur_zero(struct cur *c)     /* wieder vorn anfangen           */
{
    unsigned i;
    c->blk = 0;
    c->off = c->n = c->noted = c->hand = 0;
    for (i = 0; i < NGRUND; i++)
        c->grund[i].cnt = 0;
    for (i = 0; i < SIEB; i++)
        c->sieb[i] = 0;
}

/* Grundform b im Sieb: 1 = (vielleicht) schon gesehen; set traegt sie ein */
static int sieb(struct cur *c, const char *b, int set)
{
    unsigned h = 5381, g = 0, k;
    unsigned char m, l;
    for (; *b; b++) {
        k = (unsigned char)*b;
        h = ((h << 5) + h) ^ k;
        g = (g << 5) - g + k;
    }
    h ^= h >> 13;
    g ^= g >> 13;
    m = (unsigned char)(1 << (h & 7));
    l = (unsigned char)(1 << (g & 7));
    h = (h >> 3) & (SIEB - 1);
    g = (g >> 3) & (SIEB - 1);
    k = (c->sieb[h] & m) && (c->sieb[g] & l);
    if (set) {
        c->sieb[h] |= m;
        c->sieb[g] |= l;
    }
    return k;
}

/* wie oft kam b bisher? FFFFh = unbekannt */
static unsigned cur_cnt(struct cur *c, const char *b)
{
    unsigned i;
    for (i = 0; i < NGRUND; i++)
        if (c->grund[i].cnt && !strcmp_n(c->grund[i].b, b))
            return c->grund[i].cnt;
    return sieb(c, b, 0) ? 0xFFFF : 0;
}

static void cur_set(struct cur *c, const char *b, unsigned cnt)
{
    unsigned i, k;
    for (i = 0; i < NGRUND; i++)
        if (c->grund[i].cnt && !strcmp_n(c->grund[i].b, b)) {
            c->grund[i].cnt = cnt;
            return;
        }
    i = c->hand;
    c->hand = (i + 1) & (NGRUND - 1);
    for (k = 0; (c->grund[i].b[k] = b[k]) != 0; k++)
        ;
    c->grund[i].cnt = cnt;
}

/* Eintrag in ent (Nummer c->n) ist erledigt: mitzaehlen */
static void cur_note(struct cur *c)
{
    unsigned k;
    if (c->n < c->noted)
        return;
    c->noted = c->n + 1;
    if (!lng || basis(ent.name, eb))
        return;
    k = cur_cnt(c, eb);
    if (k != 0xFFFF)
        cur_set(c, eb, k + 1);
    sieb(c, eb, 1);
}

/* Verzeichnis (ext, len) durchgehen:
   SC_NAME  sucht den Namen (lang, ohne Gross/klein, oder 8.3-Ersatzname),
   SC_INDEX den Eintrag Nummer n (ab der Lesemarke S->c, wenn sie passt),
   SC_COUNT zaehlt die Eintraege vor Nummer n mit Grundform want (-> Anzahl).
   0 = gefunden (in ent, Nummer in ent_idx) */
#define SC_NAME  0
#define SC_INDEX 1
#define SC_COUNT 2

static int scan(unsigned dev, unsigned long ext, unsigned long len,
                const char __far *name, unsigned nlen, unsigned n, int mode)
{
    unsigned long i, nblk = (len + 2047) >> 11;
    unsigned char __far *b;
    unsigned off, rl, k, count = 0, t = 0xFFFF, kw = 0, hits = 0, from = 0;
    struct cur *c = mode == SC_INDEX ? S->c : 0;

    if (mode == SC_NAME) {              /* "STAMM~k.EXT"?                */
        for (k = 0; k < nlen && k < IFS_NAMELEN - 1; k++)
            nm[k] = up(name[k]);
        nm[k] = 0;
        for (k = 0; nm[k] && nm[k] != '.'; k++)
            if (nm[k] == '~')
                t = k;
        if (lng && t != 0xFFFF && nm[t + 1] >= '1' && nm[t + 1] <= '9') {
            for (k = t + 1; nm[k] >= '0' && nm[k] <= '9'; k++)
                kw = kw * 10 + (nm[k] - '0');
            if (nm[k] && nm[k] != '.')
                kw = 0;
        }
        cand[0] = 0;
    }
    if (acd) {                          /* Audio-CD: Spuren statt Bloecke  */
        for (off = 0; (k = cdda_ent(off)) != 0xFFFF; off++) {
            if (k)
                continue;
            if (mode == SC_INDEX) {
                if (count++ == n) {
                    ent_idx = n;
                    return 0;
                }
                continue;
            }
            for (k = 0; k < nlen && up(ent.name[k]) == nm[k]; k++)
                ;
            if (mode == SC_NAME && k == nlen && ent.name[k] == 0) {
                ent_idx = count;
                return 0;
            }
            count++;
        }
        return mode == SC_COUNT ? 0 : -1;   /* Namen sind 8.3              */
    }
    i = 0;
    if (c) {
        if (c->noted == 0xFFFF || n < c->n)
            cur_zero(c);
        i = c->blk;
        from = c->off;
        count = c->n;
    }
    for (; i < nblk; i++, from = 0) {
        if (rd(dev, ext + i))
            return -1;
        b = blk();
        for (off = from; off < 2048; off += rl) {
            rl = b[off];
            if (rl == 0 || off + rl > 2048)
                break;                  /* Rest des Blocks ist Fuellung  */
            if (rl < 34 || b[off + 32] == 0)
                continue;
            if (b[off + 32] == 1 && b[off + 33] <= 1)
                continue;               /* "." und ".."                  */
            if (b[off + 25] & 0x04)
                continue;               /* zugeordnete Datei             */
            if ((k = getent(dev, ext + i, off)) != 0) {
                if (k == 1)
                    continue;           /* RR: verlegt (RE)              */
                return -1;
            }
            if (rr && ext == root_ext && !strcmp_n(ent.name, "rr_moved"))
                ent.flags |= 1;         /* wie -hide-rr-moved: versteckt */
            if (mode == SC_INDEX) {
                if (c) {
                    c->blk = i;
                    c->off = off;
                    c->n = count;
                }
                if (count++ == n) {
                    ent_idx = n;
                    uni_tell();
                    return 0;
                }
                if (c)
                    cur_note(c);
                continue;
            }
            if (mode == SC_COUNT) {
                if (count++ >= n)
                    return hits;
                if (!basis(ent.name, eb) && !strcmp_n(eb, want))
                    hits++;
                continue;
            }
            for (k = 0; k < nlen && up(ent.name[k]) == nm[k]; k++)
                ;
            if (k == nlen && ent.name[k] == 0) {
                ent_idx = count;
                uni_tell();
                return 0;
            }
            if (kw && !basis(ent.name, eb)) {
                /* Ersatzname: Stamm (vor ~) und Endung muessen passen */
                for (k = 0; k < t && eb[k] == nm[k]; k++)
                    ;
                if (k == t && !strcmp_n(ext_of(eb), ext_of(nm)) &&
                    (!cand[0] || !strcmp_n(eb, cand))) {
                    if (!cand[0])
                        for (k = 0; (cand[k] = eb[k]) != 0; k++)
                            ;
                    if (++hits == kw) {
                        ent_idx = count;
                        uni_tell();
                        return 0;
                    }
                }
            }
            count++;
        }
    }
    return mode == SC_COUNT ? (int)hits : -1;
}

/* 8.3-Ersatzname des gefundenen Eintrags (ent, ent_idx) bilden */
static void fill_alias(unsigned dev, unsigned long ext, unsigned long len)
{
    char *sv = S->fa_sv, *b = S->fa_b;
    struct cur *c = S->c;               /* 0 = nicht aus READDIR          */
    unsigned k, cnt;
    unsigned long e2 = ent.ext, s2 = ent.size;
    unsigned char f2 = ent.flags;
    unsigned d2 = ent.date, t2 = ent.time;

    ent.alias[0] = 0;
    if (!lng)
        return;
    if (basis(ent.name, b)) {           /* schon 8.3: nur Schreibung     */
        for (k = 0; b[k] && b[k] == ent.name[k]; k++)
            ;
        if (b[k] || ent.name[k])
            for (k = 0; (ent.alias[k] = b[k]) != 0; k++)
                ;
        return;
    }
    if (c && c->noted == ent_idx) {     /* alle davor sind gezaehlt       */
        cnt = cur_cnt(c, b);
        if (cnt != 0xFFFF) {
            alias_of(b, cnt + 1, ent.alias);
            return;
        }
    }
    for (k = 0; (sv[k] = ent.name[k]) != 0; k++)
        ;
    for (k = 0; (want[k] = b[k]) != 0; k++)
        ;
    cnt = (unsigned)scan(dev, ext, len, 0, 0, ent_idx, SC_COUNT) + 1;
    for (k = 0; (ent.name[k] = sv[k]) != 0; k++)
        ;
    ent.ext = e2; ent.size = s2; ent.flags = f2; ent.date = d2; ent.time = t2;
    if (c && c->noted == ent_idx && cnt > 1)
        cur_set(c, b, cnt - 1);         /* fuer die naechsten merken      */
    alias_of(b, cnt, ent.alias);
}

/* kanonischen Pfad ablaufen; Stamm: ent.flags = 2. Das letzte Verzeichnis
   bleibt gemerkt (wp): dieselbe Liste oder eine Datei darin faengt dort an */
static int walk(unsigned dev, const char __far *path)
{
    const char __far *p = path, __far *q;
    unsigned k;

    ent.name[0] = 0;
    ent.ext = root_ext;
    ent.size = root_len;
    ent.flags = 2;
    ent.date = ent.time = 0;
    for (k = 0; k < S->wp_n && path[k] == S->wp[k]; k++)
        ;
    if (k && k == S->wp_n && (path[k] == 0 || path[k] == '\\')) {
        ent.ext = S->wp_ext;
        ent.size = S->wp_len;
        p += k;
    }
    while (*p == '\\')
        p++;
    while (*p) {
        for (q = p; *q && *q != '\\'; q++)
            ;
        if (!(ent.flags & 2))
            return -1;
        if (scan(dev, ent.ext, ent.size, p, (unsigned)(q - p), 0, SC_NAME))
            return -1;
        p = q;
        if ((ent.flags & 2) && (unsigned)(p - path) < IFS_PATHLEN) {
            S->wp_n = (unsigned)(p - path);
            for (k = 0; k < S->wp_n; k++)
                S->wp[k] = path[k];
            S->wp_ext = ent.ext;
            S->wp_len = ent.size;
        }
        while (*p == '\\')
            p++;
    }
    return 0;
}

/* Pfad Teil fuer Teil in die Schreibung der CD umsetzen (n = 1: 8.3) */
static void namepath(struct ifs_req __far *r)
{
    char *out = S->np_out, *comp = S->np_comp;
    const char __far *p = r->path, __far *q;
    const char *src;
    unsigned o = 0, k;
    unsigned long pe, pl;

    ent.ext = root_ext;
    ent.size = root_len;
    ent.flags = 2;
    while (*p == '\\')
        p++;
    while (*p) {
        for (q = p, k = 0; *q && *q != '\\'; q++)
            comp[k++] = *q;
        comp[k] = 0;
        if (!(ent.flags & 2))
            return;
        pe = ent.ext;
        pl = ent.size;
        if (scan(r->dev, pe, pl, (const char __far *)comp, k, 0, SC_NAME))
            return;
        if (r->n)
            fill_alias(r->dev, pe, pl);
        src = (r->n && ent.alias[0]) ? ent.alias : ent.name;
        if (o + 1 >= IFS_PATHLEN)
            return;
        out[o++] = '\\';
        for (k = 0; src[k] && o < IFS_PATHLEN - 1; k++)
            out[o++] = src[k];
        p = q;
        while (*p == '\\')
            p++;
    }
    out[o] = 0;
    for (k = 0; k <= o; k++)
        r->path[k] = out[k];
    r->status = 0;
}

static void do_read(struct ifs_req __far *r)
{
    unsigned long pos = r->pos, size = r->f.size;
    unsigned len = r->len, done = 0, o, n;

    r->result = 0;
    if (pos >= size) {
        r->status = 0;
        return;
    }
    if (size - pos < len)
        len = (unsigned)(size - pos);
    if (r->f.first) {
        cdda_read(r, len);
        return;
    }
    while (done < len) {
        if (rd(r->dev | 0x0F00, r->f.fsdata + (pos >> 11))) {
            r->status = done ? 0 : 1;   /* Teilergebnis zaehlt        */
            r->result = done;
            return;
        }
        o = (unsigned)pos & 2047;
        n = 2048 - o;
        if (n > len - done)
            n = len - done;
        far_cpy(MK_FP(r->sel, r->off + done), blk() + o, n);
        done += n;
        pos += n;
    }
    r->result = done;
    r->status = 0;
}

/* Platz fuer ein Geraet: seiner, sonst ein freier, sonst der am laengsten
   unbenutzte, der gerade nicht arbeitet (dessen Zustand ist dann weg:
   ok = 0, der naechste Auftrag haengt neu ein). 0 = keiner frei */
static struct st *slot(unsigned dev)
{
    struct st *p, *best = 0;
    unsigned i;
    for (i = 0; i < NSLOT; i++)
        if (st_tab[i].dev == dev) {
            st_tab[i].age = ++clock_;
            return &st_tab[i];
        }
    for (i = 0; i < NSLOT; i++) {
        p = &st_tab[i];
        if (p->busy)
            continue;
        if (p->dev == 0xFFFF) {
            best = p;
            break;
        }
        if (!best || (unsigned)(clock_ - p->age) > (unsigned)(clock_ - best->age))
            best = p;
    }
    if (best) {
        best->dev = dev;
        best->ok = 0;
        best->cdda = 0;
        best->sig = best->wp_n = 0;
        best->age = ++clock_;
    }
    return best;
}

static void request(void)
{
    struct ifs_req __far *r = IREQ;
    unsigned k;

    r->status = 1;
    S = slot(r->dev);
    if (!S)
        return;                         /* alle Plaetze arbeiten gerade   */
    S->busy = 1;
    /* aktive Codepage bei jedem Aufruf holen - CHCP gilt sofort, auch
       fuer eine schon eingehaengte CD */
    k = devhlp(DH_CPTAB, 0, 0, 0);
    ctab = k ? MK_FP(k, devhlp(DH_CPTAB, 0, 1, 0)) : 0;
    if (r->cmd != IFSM_MOUNT && r->cmd != IFSM_READ && !S->ok &&
        !(S->ok = mount(r->dev) == 0)) {
        S->busy = 0;                    /* Platz war vergeben: neu einhaengen */
        return;
    }
    switch (r->cmd) {
    case IFSM_MOUNT:
        S->ok = mount(r->dev) == 0;
        if (S->ok)
            r->status = 0;
        break;
    case IFSM_OPEN:
        if (walk(r->dev, r->path) || (ent.flags & 2))
            break;
        r->f.attr = ATTR_RO | ((ent.flags & 1) ? ATTR_HIDDEN : 0);
        r->f.first = acd != 0;
        r->f.size = ent.size;
        r->f.fsdata = ent.ext;
        r->f.cache_clus = 0;
        r->f.cache_pos = 0;
        r->status = 0;
        break;
    case IFSM_READ:
        do_read(r);
        break;
    case IFSM_READDIR: {
        unsigned long pe, pl;
        if (walk(r->dev, r->path) || !(ent.flags & 2))
            break;
        pe = ent.ext;
        pl = ent.size;
        S->c = acd ? 0 : cur_get(r->dev, pe, pl);
        if (S->c)
            S->c->busy = 1;
        if ((k = scan(r->dev, pe, pl, 0, 0, r->n, SC_INDEX)) == 0)
            fill_alias(r->dev, pe, pl);
        if (S->c)
            S->c->busy = 0;
        S->c = 0;
        if (k)
            break;
        for (k = 0; ent.name[k]; k++)
            r->de.name[k] = ent.name[k];
        r->de.name[k] = 0;
        for (k = 0; ent.alias[k]; k++)
            r->de.sname[k] = ent.alias[k];
        r->de.sname[k] = 0;
        r->de.attr = (unsigned char)(ATTR_RO | ((ent.flags & 2) ? ATTR_DIR : 0) |
                                     ((ent.flags & 1) ? ATTR_HIDDEN : 0));
        r->de.size = (ent.flags & 2) ? 0 : ent.size;
        r->de.date = ent.date;
        r->de.time = ent.time;
        r->status = 0;
        break;
    }
    case IFSM_ISDIR:
        if (walk(r->dev, r->path) == 0 && (ent.flags & 2))
            r->status = 0;
        break;
    case IFSM_LABEL:                    /* Bezeichnung -> de.name        */
        for (k = 0; volid[k]; k++)
            r->de.name[k] = volid[k];
        r->de.name[k] = 0;
        r->status = 0;
        break;
    case IFSM_NAMEPATH:                 /* path -> Namen vom Datentraeger */
        namepath(r);
        break;
    }
    S->busy = 0;
}

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;

    if (r->cmd == DRV_INIT) {
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        dmasel = r->buf_sel;
        for (k = 0; k < NSLOT; k++)
            st_tab[k].dev = 0xFFFF;
        for (k = 0; k < NCUR; k++)
            cur_tab[k].dev = 0xFFFF;
        r->units = IFS_CLASS_CD;
        r->status = DRV_OK;
        dputs("  ISO 9660, Joliet, ISO 9660:1999 und Rock Ridge f\x81r CD-ROMs, nur lesend\n");
        return;
    }
    request();
}
