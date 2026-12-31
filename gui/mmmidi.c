/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: MIDI-Ausgabe (midiOut*) und der Sequenzer fuer
 * MCI (Standard-MIDI-Dateien, mci.c).
 *
 * Geraete wie Windows 3.1 mit einer Sound Blaster: ein MIDI-Anschluss
 * (MPU-401 bzw. die Wavetable der AWE, AUD_MIDI* - der Treiber entscheidet)
 * und die FM-Synthese (OPL, AUD_FM*). Fuer FM spielt die GUI selbst: die
 * Klangfamilien, das Schlagzeug und die Stimmenverwaltung stammen aus
 * PLAY.EXE (apps/midiplay.h), hier mit dem Zustand in einem eigenen
 * Segment. Der MIDI-Mapper (Geraet -1) nimmt das erste vorhandene, solange
 * in der Systemsteuerung nichts eingestellt ist (CTLMIDI, midimap.c); sonst
 * verteilt map_msg die Kanaele auf beide Geraete und setzt Klaenge, Laut-
 * staerken und Tasten um.
 *
 * Der Kernel gibt je AT-DOS-Task einen MIDI- und einen FM-Platz her - die
 * GUI ist ein Task: ein Programm (oder der Sequenzer) zur Zeit.
 *
 * Sequenzer: Datei bis knapp 64 KB in einem Segment, Spuren zusammengefuehrt,
 * Tempo-Wechsel, Zeit in Mikrosekunden. Gespielt wird aus mm_pump nach
 * timeGetTime; Springen spielt die Datei stumm bis zur Stelle durch
 * (Programme und Regler gehen dabei hinaus, Noten nicht).
 */
#include "mm.h"
#include "midimap.h"
BOOL API IsWindow(HWND h);

#define HMO     0x0D01
#define MHDR_DONE       0x01
#define MHDR_PREPARED   0x02
#define MHDR_INQUEUE    0x04
#define MIDIERR_NOTREADY 67

typedef struct midihdr {
    char FAR *lpData;
    DWORD dwBufferLength, dwBytesRecorded, dwUser, dwFlags;
    struct midihdr FAR *lpNext;
    DWORD reserved;
} MIDIHDR;

/* Patch aus PLAY: Modulator/Traeger 20h, 40h, 60h, 80h, E0h, dazu C0h */
struct patch {
    BYTE m20, c20, m40, c40, m60, c60, m80, c80, me0, ce0, c0;
};
static const struct patch __far fam[16] = {
    { 0x01, 0x01, 0x1C, 0x00, 0xF3, 0xF2, 0x34, 0x45, 0, 0, 0x0A },
    { 0x07, 0x01, 0x22, 0x00, 0xF5, 0xF5, 0x25, 0x35, 0, 0, 0x06 },
    { 0x21, 0x21, 0x14, 0x00, 0xF0, 0xF0, 0x06, 0x06, 0, 0, 0x01 },
    { 0x01, 0x01, 0x1A, 0x00, 0xF4, 0xF3, 0x55, 0x46, 1, 0, 0x0C },
    { 0x01, 0x01, 0x14, 0x00, 0xF5, 0xF4, 0x45, 0x65, 0, 0, 0x0A },
    { 0x21, 0x21, 0x1E, 0x00, 0x71, 0x61, 0x14, 0x15, 0, 0, 0x0E },
    { 0x22, 0x21, 0x1C, 0x00, 0x61, 0x52, 0x14, 0x16, 0, 0, 0x0C },
    { 0x21, 0x21, 0x16, 0x00, 0x91, 0x81, 0x13, 0x16, 0, 0, 0x0C },
    { 0x22, 0x21, 0x18, 0x00, 0x82, 0x71, 0x15, 0x16, 1, 0, 0x0E },
    { 0x22, 0x21, 0x2A, 0x00, 0x82, 0x71, 0x08, 0x07, 0, 0, 0x0E },
    { 0x21, 0x21, 0x10, 0x00, 0xF1, 0xF1, 0x05, 0x07, 2, 0, 0x0E },
    { 0x21, 0x22, 0x1C, 0x00, 0x41, 0x31, 0x23, 0x24, 0, 0, 0x0C },
    { 0x23, 0x21, 0x1A, 0x00, 0x51, 0x41, 0x25, 0x26, 1, 1, 0x0E },
    { 0x01, 0x03, 0x18, 0x00, 0xF4, 0xF3, 0x45, 0x56, 1, 0, 0x0C },
    { 0x00, 0x01, 0x10, 0x00, 0xF6, 0xF5, 0x58, 0x47, 0, 0, 0x08 },
    { 0x0E, 0x01, 0x10, 0x00, 0xF4, 0xF4, 0x36, 0x47, 3, 0, 0x0E }
};
static const struct patch __far drum[5] = {
    { 0x00, 0x00, 0x0B, 0x00, 0xF8, 0xF6, 0x67, 0x67, 0, 0, 0x08 },
    { 0x0F, 0x01, 0x00, 0x00, 0xF8, 0xF8, 0x87, 0x78, 0, 0, 0x0E },
    { 0x0F, 0x0F, 0x00, 0x08, 0xFA, 0xFA, 0xA9, 0xAA, 0, 0, 0x0E },
    { 0x01, 0x01, 0x0E, 0x00, 0xF8, 0xF6, 0x56, 0x56, 0, 0, 0x08 },
    { 0x0E, 0x0F, 0x00, 0x04, 0xF2, 0xF2, 0x63, 0x64, 0, 0, 0x0E }
};
static const char __far s_busy[] = "Das MIDI-Ger\xE4t ist noch besch\xE4" "ftigt.";
static const char __far s_unprep[] = "Der Puffer ist nicht vorbereitet.";
static const char __far s_still[] = "Es wird noch abgespielt.";
static const char __far s_nomap[] = "Die aktuelle MIDI-Einrichtung fehlt.";
static const char __far s_nodev[] = "Ein MIDI-Ger\xE4t der Einrichtung ist nicht installiert.";
static const char __far s_map[] = "MIDI-Mapper";
static const char __far s_port[] = "AT-DOS MIDI-Anschluss";
static const char __far s_fm[] = "AT-DOS FM-Synthese";
static const BYTE __far opoff[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };
/* F-Nummer | Block << 10 je MIDI-Note (wie PLAY) */
static const WORD __far fntab[128] = {
    0x00AC, 0x00B7, 0x00C2, 0x00CD, 0x00D9, 0x00E6, 0x00F4, 0x0102,
    0x0112, 0x0122, 0x0133, 0x0146, 0x0159, 0x016D, 0x0183, 0x019A,
    0x01B3, 0x01CC, 0x01E8, 0x0205, 0x0223, 0x0244, 0x0267, 0x028B,
    0x02B2, 0x02DB, 0x0306, 0x0334, 0x0365, 0x0399, 0x03CF, 0x0605,
    0x0623, 0x0644, 0x0667, 0x068B, 0x06B2, 0x06DB, 0x0706, 0x0734,
    0x0765, 0x0799, 0x07CF, 0x0A05, 0x0A23, 0x0A44, 0x0A67, 0x0A8B,
    0x0AB2, 0x0ADB, 0x0B06, 0x0B34, 0x0B65, 0x0B99, 0x0BCF, 0x0E05,
    0x0E23, 0x0E44, 0x0E67, 0x0E8B, 0x0EB2, 0x0EDB, 0x0F06, 0x0F34,
    0x0F65, 0x0F99, 0x0FCF, 0x1205, 0x1223, 0x1244, 0x1267, 0x128B,
    0x12B2, 0x12DB, 0x1306, 0x1334, 0x1365, 0x1399, 0x13CF, 0x1605,
    0x1623, 0x1644, 0x1667, 0x168B, 0x16B2, 0x16DB, 0x1706, 0x1734,
    0x1765, 0x1799, 0x17CF, 0x1A05, 0x1A23, 0x1A44, 0x1A67, 0x1A8B,
    0x1AB2, 0x1ADB, 0x1B06, 0x1B34, 0x1B65, 0x1B99, 0x1BCF, 0x1E05,
    0x1E23, 0x1E44, 0x1E67, 0x1E8B, 0x1EB2, 0x1EDB, 0x1F06, 0x1F34,
    0x1F65, 0x1F99, 0x1FCF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF,
    0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF
};

struct mdst {
    /* Ausgabe */
    BYTE  who;                          /* 0 zu, 1 Programm, 2 Sequenzer  */
    BYTE  kind;                         /* 1 MIDI-Anschluss | 2 FM        */
    WORD  map;                          /* Mapper: Tabellen, 0 = direkt   */
    WORD  dev;                          /* geoeffnet als (FFFFh = Mapper) */
    BYTE  opl3, nvc;
    int   task;
    DWORD cb, inst, flags;
    BYTE  rs;                           /* laufender Status (ShortMsg)    */
    struct fapi_fmreg fmq[64];
    WORD  fmn;
    struct { BYTE on, ch, note; WORD age; } vc[18];
    WORD  age;
    BYTE  prog[16], vol[16];
    BYTE  mb[256];
    WORD  mbn;
    struct sqst q;                      /* Sequenzer: Geraet am Zug       */
    char  path[264];
    BYTE  caps[52];
};
static WORD md_sel;
#define M ((struct mdst FAR *)MKFP(md_sel, 0))
#define MP ((struct midimap FAR *)MKFP(M->map, 0))

static int md_init(void)
{
    if (!md_sel) {
        if (!mm_init())                 /* (startet auch den Tonthread)  */
            return 0;
        md_sel = seg_new(sizeof(struct mdst));
        if (!md_sel)
            return 0;
        fmemset(M, 0, sizeof(struct mdst));
    }
    return 1;
}

/* Geraete: 0 = Anschluss (wenn da), dann FM */
static BYTE dev_kind(WORD dev)
{
    WORD c = mm_caps();
    BYTE k[2], n = 0;
    if (c & AUDCAP_MPU401) k[n++] = 1;
    if (c & (AUDCAP_OPL2 | AUDCAP_OPL3)) k[n++] = 2;
    if (dev == 0xFFFF)
        dev = 0;
    return dev < n ? k[dev] : 0;
}
static BYTE have(void)                  /* 1 Anschluss | 2 FM            */
{
    WORD c = mm_caps();
    return (BYTE)(((c & AUDCAP_MPU401) ? 1 : 0) | ((c & (AUDCAP_OPL2 | AUDCAP_OPL3)) ? 2 : 0));
}
WORD md_ndev(void)
{
    WORD c = mm_caps(), n = 0;
    if (c & AUDCAP_MPU401) n++;
    if (c & (AUDCAP_OPL2 | AUDCAP_OPL3)) n++;
    return n;
}

/* ---- FM ---------------------------------------------------------------- */
static void fm_flush(void)
{
    if (M->fmn)
        fapi_sel(NKD_AUDIO, md_sel, AUD_FMWRITE, OFFOF(M->fmq), M->fmn);
    M->fmn = 0;
}
static void fm(WORD reg, BYTE val)
{
    M->fmq[M->fmn].reg = reg;
    M->fmq[M->fmn].val = val;
    if (++M->fmn == 64)
        fm_flush();
}
#define fnum(n) fntab[(n) & 127]
static void voice_off(WORD v)
{
    WORD b = v >= 9 ? 0x100 : 0;
    fm(b | (0xB0 + v % 9), (BYTE)((fnum(M->vc[v].note) >> 8) & 0x1F));
    M->vc[v].on = 0;
}
static void fm_noteon(BYTE ch, BYTE note, BYTE vel)
{
    const struct patch __far *p;
    WORD v, best = 0, b, c, o, att, f;
    BYTE n = note;
    if (ch == 9) {
        if (note == 35 || note == 36)       p = &drum[0], n = 36;
        else if (note >= 37 && note <= 40)  p = &drum[1], n = 60;
        else if (note == 42 || note == 44 || note == 46) p = &drum[2], n = 84;
        else if (note == 49 || note == 51 || note == 52 || note == 53 ||
                 note == 55 || note == 57 || note == 59) p = &drum[4], n = 90;
        else                                 p = &drum[3];
    } else
        p = &fam[M->prog[ch] >> 3];
    for (v = 0; v < M->nvc; v++)
        if (!M->vc[v].on)
            break;
    if (v == M->nvc) {
        for (v = 1; v < M->nvc; v++)
            if ((WORD)(M->age - M->vc[v].age) > (WORD)(M->age - M->vc[best].age))
                best = v;
        v = best;
        voice_off(v);
    }
    b = v >= 9 ? 0x100 : 0;
    c = v % 9;
    o = opoff[c];
    att = (127 - (WORD)(((WORD)vel * M->vol[ch]) >> 7)) >> 2;
    fm(b | (0x20 + o), p->m20);
    fm(b | (0x23 + o), p->c20);
    fm(b | (0x40 + o), (p->c0 & 1) ? (BYTE)((p->m40 & 0x3F) + att > 63 ? 63 : p->m40 + att) : p->m40);
    fm(b | (0x43 + o), (BYTE)((p->c40 & 0x3F) + att > 63 ? 63 | (p->c40 & 0xC0) : p->c40 + att));
    fm(b | (0x60 + o), p->m60);
    fm(b | (0x63 + o), p->c60);
    fm(b | (0x80 + o), p->m80);
    fm(b | (0x83 + o), p->c80);
    fm(b | (0xE0 + o), p->me0);
    fm(b | (0xE3 + o), p->ce0);
    fm(b | (0xC0 + c), (BYTE)(p->c0 | (M->opl3 ? 0x30 : 0)));
    f = fnum(n & 127);
    fm(b | (0xA0 + c), (BYTE)f);
    fm(b | (0xB0 + c), (BYTE)(0x20 | ((f >> 8) & 0x1F)));
    M->vc[v].on = 1;
    M->vc[v].ch = ch;
    M->vc[v].note = n;
    M->vc[v].age = ++M->age;
}
static void fm_noteoff(BYTE ch, BYTE note)
{
    WORD v;
    if (ch == 9)
        return;
    for (v = 0; v < M->nvc; v++)
        if (M->vc[v].on && M->vc[v].ch == ch && M->vc[v].note == note) {
            voice_off(v);
            return;
        }
}
static void fm_alloff(BYTE ch)
{
    WORD v;
    for (v = 0; v < M->nvc; v++)
        if (M->vc[v].on && (ch == 0xFF || M->vc[v].ch == ch))
            voice_off(v);
}
static void fm_msg(BYTE st, BYTE d1, BYTE d2)
{
    BYTE ch = st & 15;
    switch (st & 0xF0) {
    case 0x90:
        if (d2) { fm_noteon(ch, d1, d2); break; }
        /* Anschlag 0 = los */
    case 0x80:
        fm_noteoff(ch, d1);
        break;
    case 0xB0:
        if (d1 == 7)
            M->vol[ch] = d2;
        else if (d1 == 121)
            M->vol[ch] = 100;
        else if (d1 >= 120)
            fm_alloff(ch);
        break;
    case 0xC0:
        M->prog[ch] = d1;
        break;
    }
}

/* ---- Ausgabe ------------------------------------------------------------ */
static void mpu_flush(void)
{
    if (M->mbn)
        fapi_sel(NKD_AUDIO, md_sel, AUD_MIDIWRITE, OFFOF(M->mb), M->mbn);
    M->mbn = 0;
}
static void mpu_byte(BYTE b)
{
    M->mb[M->mbn++] = b;
    if (M->mbn == sizeof(M->mb))
        mpu_flush();
}
static void dev_msg(BYTE k, BYTE st, BYTE d1, BYTE d2)
{
    if (k == 1) {
        mpu_byte(st);
        mpu_byte(d1);
        if ((st & 0xE0) != 0xC0)
            mpu_byte(d2);
    } else
        fm_msg(st, d1, d2);
}
static BYTE scale(BYTE v, BYTE pct)
{
    WORD w = (WORD)v * pct / 100;
    return (BYTE)(w > 127 ? 127 : w);
}
static void map_msg(BYTE st, BYTE d1, BYTE d2)
{
    BYTE c = st & 15, k = MP->dev[c], pm = MP->pm[c], to, p, km;
    if (!(k & M->kind))                 /* Kanal aus, Geraet fehlt       */
        return;
    to = MP->ch[c];
    st &= 0xF0;
    if (pm != 0xFF) {
        p = MP->cprog[c];
        if (st == 0xC0) {
            km = MP->key[pm][p];
            MP->cprog[c] = p = d1;
            if (km != MP->key[pm][p])   /* andere Tasten: nichts haengt  */
                dev_msg(k, (BYTE)(0xB0 | to), 123, 0);
            dev_msg(k, (BYTE)(0xC0 | to), MP->prog[pm][p], 0);
            if (MP->vol[pm][p] != MP->avol[c]) {
                MP->avol[c] = MP->vol[pm][p];
                dev_msg(k, (BYTE)(0xB0 | to), 7, scale(MP->cvol[c], MP->avol[c]));
            }
            return;
        }
        if (st == 0xB0 && d1 == 7) {
            MP->cvol[c] = d2;
            d2 = scale(d2, MP->vol[pm][p]);
        } else if (st <= 0xA0 && (km = MP->key[pm][p]) != 0xFF)
            d1 = MP->km[km][d1 & 127];
    }
    dev_msg(k, (BYTE)(st | to), d1, d2);
}
static void out_msg(BYTE st, BYTE d1, BYTE d2)
{
    if (M->map)
        map_msg(st, d1, d2);
    else
        dev_msg(M->kind, st, d1, d2);
}
static void out_flush(void)
{
    if (M->kind & 1)
        mpu_flush();
    if (M->kind & 2)
        fm_flush();
}

WORD md_open(WORD dev, BYTE who)
{
    WORD k, r, i;
    if (!md_init())
        return MMSYSERR_NOMEM;
    if (M->who)
        return MMSYSERR_ALLOCATED;
    k = dev_kind(dev);
    if (!k)
        return md_ndev() ? MMSYSERR_BADDEVICEID : MMSYSERR_NODRIVER;
    M->map = dev == 0xFFFF ? mm_mapload() : 0;
    if (M->map) {
        r = MP->used & have();
        if (r)
            k = r;
        else {                          /* andere Karte als eingestellt  */
            seg_del(M->map);
            M->map = 0;
        }
    }
    M->dev = dev;
    r = 0;
    if (k & 1)
        r = fapi_call(NKD_AUDIO, AUD_MIDIOPEN, 0, 0);
    if (!NK_FAILED(r) && (k & 2)) {
        r = fapi_call(NKD_AUDIO, AUD_FMOPEN, 0, 0);
        if (NK_FAILED(r) && (k & 1))
            fapi_call(NKD_AUDIO, AUD_MIDICLOSE, 0, 0);
    }
    if (NK_FAILED(r)) {
        if (M->map)
            seg_del(M->map);
        M->map = 0;
        return r == NK_E_INUSE ? MMSYSERR_ALLOCATED : MMSYSERR_NODRIVER;
    }
    M->who = who;
    M->kind = (BYTE)k;
    M->rs = 0;
    M->fmn = M->mbn = 0;
    for (i = 0; i < 16; i++) {
        M->prog[i] = 0;
        M->vol[i] = 100;
    }
    if (k & 2) {
        M->opl3 = (mm_caps() & AUDCAP_OPL3) != 0;
        M->nvc = M->opl3 ? 18 : 9;
        for (i = 0; i < 18; i++)
            M->vc[i].on = 0;
        if (M->opl3)
            fm(0x105, 1);
        fm(0x01, 0x20);
        fm_flush();
    }
    return 0;
}
void md_reset(void)
{
    BYTE c;
    if (!md_sel || !M->who)
        return;
    if (M->kind & 2)
        fm_alloff(0xFF);
    if (M->kind & 1)
        for (c = 0; c < 16; c++) {
            dev_msg(1, (BYTE)(0xB0 | c), 123, 0);   /* alle Noten aus    */
            dev_msg(1, (BYTE)(0xB0 | c), 121, 0);   /* Regler zurueck    */
        }
    out_flush();
}
void md_close(void)
{
    if (!md_sel || !M->who)
        return;
    md_reset();
    if (M->kind & 1)
        fapi_call(NKD_AUDIO, AUD_MIDICLOSE, 0, 0);
    if (M->kind & 2)
        fapi_call(NKD_AUDIO, AUD_FMCLOSE, 0, 0);
    if (M->map)
        seg_del(M->map);
    M->map = 0;
    M->who = 0;
}
void md_short(DWORD m)
{
    BYTE st = (BYTE)m, d1 = (BYTE)(m >> 8), d2 = (BYTE)(m >> 16);
    if (!md_sel || !M->who)
        return;
    if (st < 0x80) {                    /* laufender Status            */
        d2 = d1; d1 = st; st = M->rs;
        if (st < 0x80)
            return;
    }
    if (st >= 0xF0) {                   /* System: nur an den Anschluss */
        if (M->kind & 1) {
            mpu_byte(st);
            if (st >= 0xF1 && st <= 0xF3)       /* F1/F3 ein, F2 zwei Byte */
                mpu_byte(d1);
            if (st == 0xF2)
                mpu_byte(d2);
            mpu_flush();
        }
        return;
    }
    M->rs = st;
    out_msg(st, d1, d2);
    out_flush();
}

/* ---- midiOut ------------------------------------------------------------ */
static int mo_ok(WORD h) { return md_sel && M->who == 1 && h == HMO; }

WORD API midiOutGetNumDevs(void) { return md_ndev(); }
WORD API midiOutGetDevCaps(WORD dev, void FAR *p, WORD sz)
{
    BYTE FAR *c;
    BYTE k = dev_kind(dev);
    if (!k)
        return md_ndev() ? MMSYSERR_BADDEVICEID : MMSYSERR_NODRIVER;
    if (!md_init())
        return MMSYSERR_NOMEM;
    c = M->caps;
    fmemset(c, 0, 50);
    c[0] = 2; c[2] = k == 1 ? 3 : 2;            /* wMid, wPid (Creative)  */
    c[4] = 0x0A; c[5] = 3;
    if (dev == 0xFFFF) {
        fstrncpy((char FAR *)&c[6], s_map, 32);
        c[38] = 5;                              /* MOD_MAPPER             */
    } else if (k == 1) {
        fstrncpy((char FAR *)&c[6], s_port, 32);
        c[38] = 1;                              /* MOD_MIDIPORT           */
    } else {
        fstrncpy((char FAR *)&c[6], s_fm, 32);
        c[38] = 4;                              /* MOD_FMSYNTH            */
        c[40] = (mm_caps() & AUDCAP_OPL3) ? 18 : 9;
        c[42] = c[40];
    }
    *(WORD FAR *)&c[44] = 0xFFFF;
    fmemcpy(p, c, sz < 50 ? sz : 50);
    return 0;
}
WORD API midiOutGetErrorText(WORD e, LPSTR buf, WORD n)
{
    if (e >= 64 && e <= 68 && buf && n) {       /* MIDIERR_BASE + 0..4   */
        fstrncpy(buf, e == 64 ? s_unprep : e == 65 ? s_still : e == 66 ? s_nomap :
                      e == MIDIERR_NOTREADY ? s_busy : s_nodev, n);
        return 0;
    }
    if (e >= 32)                                /* WAVERR_* nicht hier    */
        e = 0xFFFF;
    return mm_errtext(e, buf, n);
}
static WORD midiOutOpen_u(WORD FAR *ph, WORD dev, DWORD cb, DWORD inst, DWORD flags)
{
    WORD r;
    if ((flags & CALLBACK_TYPEMASK) == CALLBACK_WINDOW && !IsWindow(LOWORD(cb)))
        return MMSYSERR_INVALPARAM;
    if (md_sel && M->who == 2)          /* Sequenzer haelt ihn: mci_poll */
        sq_halt();                      /* meldet es                     */
    if ((r = md_open(dev, 1)) != 0)
        return r;
    M->task = cur_task;
    M->cb = (flags & CALLBACK_TYPEMASK) ? cb : 0;
    M->inst = inst;
    M->flags = flags;
    if (ph)
        *ph = HMO;
    mm_cbopen(M->cb, flags, HMO, MM_MOM_OPEN, inst);
    return 0;
}
WORD API midiOutOpen(WORD FAR *ph, WORD dev, DWORD cb, DWORD inst, DWORD flags)
{
    WORD r;
    mm_lock();
    r = midiOutOpen_u(ph, dev, cb, inst, flags);
    mm_unlock();
    return r;
}
static WORD midiOutClose_u(WORD h)
{
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    md_close();
    mm_cbopen(M->cb, M->flags, HMO, MM_MOM_CLOSE, M->inst);
    return 0;
}
WORD API midiOutClose(WORD h)
{
    WORD r;
    mm_lock();
    r = midiOutClose_u(h);
    mm_unlock();
    return r;
}
WORD API midiOutPrepareHeader(WORD h, MIDIHDR FAR *m, WORD sz)
{
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!m || sz < sizeof(MIDIHDR))
        return MMSYSERR_INVALPARAM;
    m->dwFlags |= MHDR_PREPARED;
    return 0;
}
WORD API midiOutUnprepareHeader(WORD h, MIDIHDR FAR *m, WORD sz)
{
    (void)sz;
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!m)
        return MMSYSERR_INVALPARAM;
    m->dwFlags &= ~MHDR_PREPARED;
    return 0;
}
static WORD midiOutShortMsg_u(WORD h, DWORD m)
{
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    md_short(m);
    return 0;
}
WORD API midiOutShortMsg(WORD h, DWORD m)
{
    WORD r;
    mm_lock();
    r = midiOutShortMsg_u(h, m);
    mm_unlock();
    return r;
}
/* System-Exklusiv u. a.: gleich hinaus, dann fertig melden */
static WORD midiOutLongMsg_u(WORD h, MIDIHDR FAR *m, WORD sz)
{
    DWORD i;
    (void)sz;
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!m)
        return MMSYSERR_INVALPARAM;
    if (!(m->dwFlags & MHDR_PREPARED))
        return 64;                      /* MIDIERR_UNPREPARED          */
    if (M->kind & 1) {
        const BYTE FAR *b = (const BYTE FAR *)m->lpData;
        for (i = 0; i < m->dwBufferLength && OFFOF(b) + (WORD)i >= OFFOF(b); i++)
            mpu_byte(b[(WORD)i]);
        mpu_flush();
    }
    m->dwFlags |= MHDR_DONE;
    mm_cbfire(M->cb, M->flags, M->task, HMO, MM_MOM_DONE, M->inst, (DWORD)m);
    return 0;
}
WORD API midiOutLongMsg(WORD h, MIDIHDR FAR *m, WORD sz)
{
    WORD r;
    mm_lock();
    r = midiOutLongMsg_u(h, m, sz);
    mm_unlock();
    return r;
}
static WORD midiOutReset_u(WORD h)
{
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    md_reset();
    return 0;
}
WORD API midiOutReset(WORD h)
{
    WORD r;
    mm_lock();
    r = midiOutReset_u(h);
    mm_unlock();
    return r;
}
WORD API midiOutGetVolume(WORD dev, DWORD FAR *v) { (void)dev; (void)v; return MMSYSERR_NOTSUPPORTED; }
WORD API midiOutSetVolume(WORD dev, DWORD v) { (void)dev; (void)v; return MMSYSERR_NOTSUPPORTED; }
WORD API midiOutCachePatches(WORD h, WORD b, WORD FAR *p, WORD f) { (void)h; (void)b; (void)p; (void)f; return 0; }
WORD API midiOutCacheDrumPatches(WORD h, WORD b, WORD FAR *p, WORD f) { (void)h; (void)b; (void)p; (void)f; return 0; }
WORD API midiOutGetID(WORD h, WORD FAR *id)
{
    if (!mo_ok(h))
        return MMSYSERR_INVALHANDLE;
    *id = M->dev;
    return 0;
}
DWORD API midiOutMessage(WORD h, WORD m, DWORD a, DWORD b) { (void)h; (void)m; (void)a; (void)b; return MMSYSERR_NOTSUPPORTED; }

void md_task_end(int t)
{
    if (!md_sel)
        return;
    if (M->who == 1 && M->task == t)
        md_close();
}

void md_task_move(int t, int p)
{
    if (md_sel && M->task == t)
        M->task = p;
}

/* ---- Eingang: Bytes vom Treiber mit Zeit (Nachrichten: midiin.c) --------- */
#define NMI     1024
struct mist { WORD h, t; BYTE b[NMI]; DWORD ms[NMI]; BYTE raw[256]; };
static WORD mi_sel;
#define I ((struct mist FAR *)MKFP(mi_sel, 0))

WORD mi_start(void)
{
    WORD r;
    if ((mi_sel = seg_new(sizeof(struct mist))) == 0)
        return MMSYSERR_NOMEM;
    I->h = I->t = 0;
    r = fapi_call(NKD_AUDIO, AUD_MIDIINOPEN, 0, 0);
    if (!NK_FAILED(r))
        return 0;
    seg_del(mi_sel);
    mi_sel = 0;
    return r == NK_E_INUSE ? MMSYSERR_ALLOCATED : MMSYSERR_NODRIVER;
}
void mi_stop(void)
{
    S->mi_open = S->mi_run = 0;
    if (!mi_sel)
        return;
    fapi_call(NKD_AUDIO, AUD_MIDIINCLOSE, 0, 0);
    seg_del(mi_sel);
    mi_sel = 0;
}
void mi_feed(void)
{
    WORD n, k, x;
    DWORD ms;
    if (!mi_sel)
        return;
    n = (I->t + NMI - 1 - I->h) % NMI;          /* Platz im Ring        */
    if (n > sizeof(I->raw))
        n = sizeof(I->raw);
    if (!n)
        return;                                 /* wartet im Treiber    */
    n = fapi_sel(NKD_AUDIO, mi_sel, AUD_MIDIREAD, OFFOF(I->raw), n);
    if (NK_FAILED(n) || !n)
        return;
    ms = timeGetTime();
    for (k = 0, x = I->h; k < n; k++, x = (x + 1) % NMI) {
        I->b[x] = I->raw[k];
        I->ms[x] = ms;
    }
    I->h = x;
}
int mi_get(BYTE FAR *b, DWORD FAR *t)
{
    WORD x;
    if (!mi_sel || (x = I->t) == I->h)
        return 0;
    *b = I->b[x];
    *t = I->ms[x];
    I->t = (x + 1) % NMI;
    return 1;
}

/* ---- Sequenzer ----------------------------------------------------------- */
#define FB(o)   (((BYTE FAR *)MKFP(M->q.fsel, 0))[o])

static DWORD vlq(struct trk FAR *k)
{
    DWORD v = 0;
    BYTE b;
    do {
        if (k->pos >= k->end)
            return v;
        b = FB(k->pos++);
        v = (v << 7) | (b & 0x7F);
    } while (b & 0x80);
    return v & 0x0FFFFFFFUL;            /* mehr als vier Byte: kaputt    */
}
/* Daten eines Ereignisses ueberspringen, nie ueber die Spur hinaus */
static void skip(struct trk FAR *k, DWORD n)
{
    k->pos = n < (DWORD)(k->end - k->pos) ? k->pos + (WORD)n : k->end;
}
static DWORD be32(WORD o)
{
    return ((DWORD)FB(o) << 24) | ((DWORD)FB(o + 1) << 16) | ((WORD)FB(o + 2) << 8) | FB(o + 3);
}
/* Stand auf den Anfang */
static void sq_rewind(void)
{
    WORD i, o = 14;
    M->q.ntrk = 0;
    for (i = 0; o + 8 <= M->q.fsize && M->q.ntrk < NTRK; i++) {
        DWORD len = be32(o + 4);
        struct trk FAR *k;
        if (o + 8 + len > M->q.fsize)
            len = M->q.fsize - o - 8;
        if (be32(o) == 0x4D54726BUL) {          /* "MTrk" */
            k = &M->q.t[M->q.ntrk++];
            k->pos = o + 8;
            k->end = (WORD)(o + 8 + len);
            k->rs = 0;
            k->done = 0;
            k->next = vlq(k);
        }
        o += 8 + (WORD)len;
    }
    M->q.tick = M->q.us = 0;
    M->q.tempo = M->q.smpte ? 1000000UL : 500000UL;
    M->q.ended = 0;
}
/* naechstes Ereignis auswerten; -> 0 Ende. out: Noten ausgeben */
static int sq_step(int out)
{
    struct trk FAR *k = 0;
    WORD i;
    BYTE st, d1, d2;
    DWORD dt;
    for (i = 0; i < M->q.ntrk; i++)
        if (!M->q.t[i].done && (!k || M->q.t[i].next < k->next))
            k = &M->q.t[i];
    if (!k)
        return 0;
    dt = k->next - M->q.tick;
    M->q.us += dt * (M->q.tempo / M->q.div) + dt * (M->q.tempo % M->q.div) / M->q.div;
    M->q.tick = k->next;
    if (k->pos >= k->end) {
        k->done = 1;
        return 1;
    }
    st = FB(k->pos);
    if (st & 0x80)
        k->pos++;
    else
        st = k->rs;
    if (st == 0xFF) {                           /* Meta                 */
        BYTE ty = k->pos < k->end ? FB(k->pos++) : 0x2F;
        DWORD len = vlq(k);
        if (ty == 0x51 && len >= 3 && len <= (DWORD)(k->end - k->pos) && !M->q.smpte)
            M->q.tempo = ((DWORD)FB(k->pos) << 16) | ((WORD)FB(k->pos + 1) << 8) | FB(k->pos + 2);
        if (ty == 0x2F)
            k->done = 1;
        skip(k, len);
    } else if (st == 0xF0 || st == 0xF7) {      /* System-Exklusiv      */
        DWORD len = vlq(k);
        skip(k, len);
    } else if (st >= 0x80) {
        k->rs = st;
        d1 = FB(k->pos++) & 0x7F;
        d2 = 0;
        if ((st & 0xE0) != 0xC0)
            d2 = FB(k->pos++) & 0x7F;
        if (out && M->who == 2) {
            if (out == 2 && ((st & 0xF0) == 0x90 || (st & 0xF0) == 0x80))
                ;                               /* springen: keine Noten */
            else
                out_msg(st, d1, d2);
        }
    } else {
        k->done = 1;                            /* kaputt               */
        return 1;
    }
    if (!k->done && k->pos < k->end)
        k->next += vlq(k);
    else
        k->done = 1;
    return 1;
}
/* Zeit des naechsten Ereignisses in us (ohne es auszuwerten) */
static DWORD sq_nextus(void)
{
    DWORD best = 0xFFFFFFFFUL, dt;
    WORD i;
    for (i = 0; i < M->q.ntrk; i++)
        if (!M->q.t[i].done && M->q.t[i].next < best)
            best = M->q.t[i].next;
    if (best == 0xFFFFFFFFUL)
        return best;
    dt = best - M->q.tick;
    return M->q.us + dt * (M->q.tempo / M->q.div) + dt * (M->q.tempo % M->q.div) / M->q.div;
}

WORD sq_load(LPCSTR path)
{
    WORD h, n;
    if (!md_init())
        return MCIERR_OUT_OF_MEMORY;
    sq_unload();
    fstrncpy(M->path, path, sizeof(M->path));
    h = fapi_sel(NK_OPEN, md_sel, OFFOF(M->path), 0, 0);
    if (NK_FAILED(h))
        return MCIERR_FILE_NOT_FOUND;
    M->q.fsel = seg_new(0);                       /* 64 KB              */
    if (!M->q.fsel) {
        DosClose(h);
        return MCIERR_OUT_OF_MEMORY;
    }
    for (n = 0; n < 0xFFF0U; ) {
        WORD r = fapi_sel(NK_READ, M->q.fsel, h, n, 0xFFF0U - n < 0x4000 ? 0xFFF0U - n : 0x4000);
        if (NK_FAILED(r) || !r)
            break;
        n += r;
    }
    DosClose(h);
    if (n > 64 && be32(0) == 0x52494646UL) {   /* RIFF RMID: MThd suchen */
        WORD o;
        for (o = 12; o + 4 < 256 && o + 4 < n; o++)
            if (be32(o) == 0x4D546864UL) {
                fmemmove(MKFP(M->q.fsel, 0), MKFP(M->q.fsel, o), n - o);
                n -= o;
                break;
            }
    }
    if (NK_FAILED(n) || n < 22 || be32(0) != 0x4D546864UL) {   /* "MThd" */
        sq_unload();
        return MCIERR_INVALID_FILE;
    }
    M->q.fsize = n;
    M->q.div = ((WORD)FB(12) << 8) | FB(13);
    if (M->q.div & 0x8000) {                      /* SMPTE: Ticks je s    */
        WORD fps = 256 - (M->q.div >> 8);
        /* Tempo 1 s je "Viertel": div = Ticks je Sekunde */
        M->q.div = fps * (M->q.div & 0xFF);
        M->q.smpte = 1;                         /* Tempo-Ereignisse zaehlen
                                                   hier nicht          */
    } else
        M->q.smpte = 0;
    if (!M->q.div)
        M->q.div = 96;
    /* Laenge: einmal durchrechnen */
    sq_rewind();
    while (sq_step(0))
        ;
    M->q.lenus = M->q.us;
    sq_rewind();
    M->q.pos = 0;
    return 0;
}
/* ein anderes Geraet kommt an die Reihe (mci.c) */
void sq_swap(struct sqst FAR *alt, struct sqst FAR *neu)
{
    if (!md_init())
        return;
    if (alt)
        fmemcpy(alt, &M->q, sizeof(struct sqst));
    fmemcpy(&M->q, neu, sizeof(struct sqst));
}
void sq_unload(void)
{
    if (!md_sel)
        return;
    sq_halt();
    if (M->q.fsel)
        seg_del(M->q.fsel);
    M->q.fsel = 0;
    M->q.fsize = 0;
}
DWORD sq_length(void) { return md_sel && M->q.fsel ? M->q.lenus / 1000 : 0; }
int sq_playing(void) { return md_sel && M->q.play; }
WORD sq_play(DWORD from, DWORD to)
{
    WORD r;
    if (!md_sel || !M->q.fsel)
        return MCIERR_FILE_NOT_FOUND;
    sq_halt();
    if (M->who)
        return MCIERR_SEQ_PORT_INUSE;
    if ((r = md_open(0xFFFF, 2)) != 0)
        return r == MMSYSERR_ALLOCATED ? MCIERR_SEQ_PORT_INUSE : MCIERR_SEQ_PORT_NONEXISTENT;
    if (to > sq_length())
        to = sq_length();
    if (from > to)
        from = to;
    /* bis zur Stelle stumm durchspielen: Programme/Regler gehen hinaus */
    sq_rewind();
    while (sq_nextus() / 1000 < from && sq_step(2))
        ;
    out_flush();
    M->q.t0 = timeGetTime() - from;
    M->q.to = to;
    M->q.play = 1;
    M->q.ended = 0;
    sq_pump();
    return 0;
}
DWORD sq_where(void)
{
    DWORD p;
    if (!md_sel)
        return 0;
    if (!M->q.play)
        return M->q.pos;
    p = timeGetTime() - M->q.t0;
    return p > M->q.to ? M->q.to : p;
}
void sq_halt(void)
{
    if (!md_sel || !M->q.play)
        return;
    M->q.pos = sq_where();
    M->q.play = 0;
    md_close();
}
/* aus mm_pump: faellige Ereignisse spielen; 1 = eben am Ende */
int sq_pump(void)
{
    DWORD now, nx;
    if (!md_sel || !M->q.play)
        return 0;
    now = timeGetTime() - M->q.t0;
    while ((nx = sq_nextus()) != 0xFFFFFFFFUL && nx / 1000 <= now && nx / 1000 <= M->q.to)
        sq_step(1);
    out_flush();
    if (now < M->q.to)
        return 0;
    M->q.pos = M->q.to;
    M->q.play = 0;
    M->q.ended = 1;
    md_close();
    return 1;
}
void sq_seek(DWORD ms)
{
    if (!md_sel)
        return;
    sq_halt();
    M->q.pos = ms > sq_length() ? sq_length() : ms;
}
int sq_ended(void)
{
    int e;
    if (!md_sel)
        return 0;
    e = M->q.ended;
    M->q.ended = 0;
    return e;
}
