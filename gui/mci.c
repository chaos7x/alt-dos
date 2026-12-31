/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: Media Control Interface (MCI) wie Windows 3.1.
 *
 * Zwei Geraetearten, beide in der GUI selbst statt als MCI-Treiber:
 * waveaudio (WAV-Dateien ueber die Wiedergabe in mmsystem.c) und
 * sequencer (MIDI-Dateien ueber den Sequenzer in mmmidi.c). Je Art
 * spielt eine zur Zeit, offen sein duerfen mehrere. mciSendCommand mit den Befehlen, die
 * Medienwiedergabe und eigene Programme brauchen (OPEN, CLOSE, PLAY, STOP,
 * PAUSE, RESUME, SEEK, STATUS, SET, GETDEVCAPS, INFO, SYSINFO, SOUND),
 * mciSendString mit derselben Befehlssprache als Text, Benachrichtigung
 * ueber MM_MCINOTIFY, MCI_WAIT. waveaudio nimmt seit 6.6 auch auf (RECORD,
 * SAVE, "open new", Format ueber SET; mmsystem.c mr_*). cdaudio (6.6)
 * spielt Audio-CDs ueber NKD_CDAUDIO: der Ton laeuft im Laufwerk, hier
 * nur TOC, Zeitformate (ms, MSF, TMSF), Zustand aus dem Unterkanal Q.
 *
 * Texte und Schluesselwoerter stehen in fernen Tabellen (DGROUP knapp).
 */
#include "mm.h"

#define MCI_OPEN        0x0803
#define MCI_CLOSE       0x0804
#define MCI_PLAY        0x0806
#define MCI_SEEK        0x0807
#define MCI_STOP        0x0808
#define MCI_PAUSE       0x0809
#define MCI_INFO        0x080A
#define MCI_GETDEVCAPS  0x080B
#define MCI_SET         0x080D
#define MCI_STATUS      0x0814
#define MCI_SYSINFO     0x0810
#define MCI_BREAK       0x0811
#define MCI_SOUND       0x0812
#define MCI_RESUME      0x0855
#define MCI_RECORD      0x080F
#define MCI_SAVE        0x0813
#define MCI_SAVE_FILE   0x00000100UL
/* digitale Videos (avivideo, Befehle von MCIAVI) */
#define MCI_STEP        0x080E
#define MCI_CUE         0x0830
#define MCI_REALIZE     0x0840
#define MCI_WINDOW      0x0841
#define MCI_PUT         0x0842
#define MCI_WHERE       0x0843
#define MCI_UPDATE      0x0854
#define MCI_SETAUDIO    0x0873
#define MCI_DGV_OPEN_WS       0x00010000UL
#define MCI_DGV_OPEN_PARENT   0x00020000UL
#define MCI_DGV_PLAY_REPEAT   0x00010000UL
#define MCI_DGV_PLAY_REVERSE  0x00020000UL
#define MCI_AVI_PLAY_WINDOW   0x01000000UL
#define MCI_AVI_PLAY_FULLSCREEN 0x02000000UL
#define MCI_DGV_STEP_REVERSE  0x00010000UL
#define MCI_DGV_STEP_FRAMES   0x00020000UL
#define MCI_DGV_WINDOW_HWND   0x00010000UL
#define MCI_DGV_WINDOW_STATE  0x00040000UL
#define MCI_DGV_WINDOW_TEXT   0x00080000UL
#define MCI_DGV_RECT          0x00010000UL
#define MCI_DGV_PUT_SOURCE    0x00020000UL
#define MCI_DGV_PUT_DESTINATION 0x00040000UL
#define MCI_DGV_PUT_WINDOW    0x00200000UL
#define MCI_DGV_UPDATE_HDC    0x00020000UL
#define MCI_SET_AUDIO         0x00000800UL
#define MCI_SET_ON            0x00002000UL
#define MCI_SET_OFF           0x00004000UL
#define MCI_DEVTYPE_DIGITAL_VIDEO 515
#define MCI_FORMAT_FRAMES     3
#define MCI_MODE_RECORD 527
#define MCI_WAVE_SET_FORMATTAG       0x00010000UL
#define MCI_WAVE_SET_CHANNELS        0x00020000UL
#define MCI_WAVE_SET_SAMPLESPERSEC   0x00040000UL
#define MCI_WAVE_SET_AVGBYTESPERSEC  0x00080000UL
#define MCI_WAVE_SET_BLOCKALIGN      0x00100000UL
#define MCI_WAVE_SET_BITSPERSAMPLE   0x00200000UL

#define MCI_NOTIFY      0x00000001UL
#define MCI_WAIT        0x00000002UL
#define MCI_FROM        0x00000004UL
#define MCI_TO          0x00000008UL
#define MCI_TRACK       0x00000010UL
#define MCI_OPEN_SHAREABLE 0x00000100UL
#define MCI_OPEN_ELEMENT   0x00000200UL
#define MCI_OPEN_ALIAS     0x00000400UL
#define MCI_OPEN_ELEMENT_ID 0x00000800UL
#define MCI_OPEN_TYPE_ID   0x00001000UL
#define MCI_OPEN_TYPE      0x00002000UL
#define MCI_SEEK_TO_START  0x00000100UL
#define MCI_SEEK_TO_END    0x00000200UL
#define MCI_STATUS_ITEM    0x00000100UL
#define MCI_STATUS_START   0x00000200UL
#define MCI_GETDEVCAPS_ITEM 0x00000100UL
#define MCI_INFO_PRODUCT   0x00000100UL
#define MCI_INFO_FILE      0x00000200UL
#define MCI_SYSINFO_QUANTITY 0x00000100UL
#define MCI_SYSINFO_OPEN     0x00000200UL
#define MCI_SYSINFO_NAME     0x00000400UL
#define MCI_SYSINFO_INSTALLNAME 0x00000800UL
#define MCI_SET_TIME_FORMAT  0x00000400UL
#define MCI_SOUND_NAME       0x00000100UL

#define MCI_ALL_DEVICE_ID  0xFFFF
#define MCI_NOTIFY_SUCCESSFUL 1
#define MCI_NOTIFY_SUPERSEDED 2
#define MCI_NOTIFY_ABORTED    4
#define MCI_NOTIFY_FAILURE    8

#define MCI_MODE_NOT_READY 524
#define MCI_MODE_STOP      525
#define MCI_MODE_PLAY      526
#define MCI_MODE_PAUSE     529
#define MCI_MODE_OPEN      530
#define MCI_DEVTYPE_WAVEFORM_AUDIO 522
#define MCI_DEVTYPE_SEQUENCER      523
#define MCI_DEVTYPE_CD_AUDIO       516
#define MCI_FORMAT_MSF          2
#define MCI_FORMAT_TMSF         10
#define MCI_SET_DOOR_OPEN       0x00000100UL
#define MCI_SET_DOOR_CLOSED     0x00000200UL
#define MCI_INFO_MEDIA_UPC      0x00000400UL
#define MCI_INFO_MEDIA_IDENTITY 0x00000800UL
#define MCI_CDA_TRACK_AUDIO     1088
#define MCI_CDA_TRACK_OTHER     1089
#define MCI_FORMAT_MILLISECONDS 0
#define MCI_FORMAT_BYTES        8
#define MCI_FORMAT_SAMPLES      9

#define NMCI    8
#define MPATH   264                     /* Dateiname samt Verzeichnis    */
#define T_WAVE  1
#define T_SEQ   2
#define T_CD    3
#define T_AVI   4
struct mdev {
    BYTE  used, type, mode, autoclose;  /* mode: 0 Halt, 1 Spielt, 2 Pause,
                                           3 nimmt auf                   */
    BYTE  loaded;
    int   task;
    WORD  tfmt;
    WORD  nwnd;                         /* Fenster fuer Benachrichtigung  */
    BYTE  pend;                         /* PLAY wartet auf Benachrichtigung */
    BYTE  rep;                          /* avivideo: play repeat          */
    WORD  av;                           /* avivideo: sein Film (av_use)   */
    DWORD to;                           /* Ende (intern)                 */
    char  alias[32];
    char  elem[MPATH];
};
/* Audio-CD (eine zur Zeit, alle offenen cdaudio teilen sie) */
struct cdst {
    struct fapi_cdaudio q;              /* Auftrag an den Kernel (DS = mci_sel) */
    BYTE  buf[808];                     /* TOC, Unterkanal                */
    BYTE  drv;                          /* Laufwerk 0.., 0xFF keins       */
    BYTE  ok, first, last;              /* TOC gelesen, Spuren            */
    BYTE  ast;                          /* Zustand aus STATUS (11h spielt) */
    WORD  tick, ptick;                  /* letzte Abfrage, letztes PLAY   */
    DWORD apos;                         /* Stelle aus STATUS              */
    DWORD cpos;                         /* Stelle nach STOP/SEEK/Pause    */
    DWORD lead;                         /* Ende der CD (LBA)              */
    DWORD st[100];                      /* Anfang je Spur (LBA)           */
    BYTE  ctl[100];                     /* ADR/Control je Spur            */
};
struct mcist {
    struct mdev d[NMCI];
    char  cmd[512];                     /* mciSendString: Arbeitskopie   */
    char  tok[16][MPATH];
    WORD  ntok;
    char  out[128];
    char  tmp[3 * MPATH + 8];            /* phrase() */
    DWORD parms[12];                    /* auch MCI_WAVE_SET_PARMS (44 Byte) */
    WORD  cdfmt;                        /* STATUS: Ausgabe als MSF (2), TMSF (10) */
    struct cdst cd;
    WORD  wcur, qcur;                   /* Nummer am Zug: waveaudio,     */
    WORD  wbusy, qbusy;                 /* sequencer; verdraengt, waehrend
                                           es spielt oder aufnimmt       */
    struct sqst q[NMCI];
};
static WORD mci_sel;
static WORD mcw_sel;                    /* waveaudio: Stand je Geraet    */
#define WS(id) ((struct mwst FAR *)MKFP(mcw_sel, ((id) - 1) * sizeof(struct mwst)))
#define C ((struct mcist FAR *)MKFP(mci_sel, 0))
#define DEV(id) (&C->d[(id) - 1])

short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
BOOL  API sndPlaySound(LPCSTR name, WORD fl);

/* ---- ferne Texte ---------------------------------------------------------- */
static const char __far s_types[] = "waveaudio\0sequencer\0cdaudio\0avivideo\0";
static const char __far s_inst[] = "WaveAudio\0Sequencer\0CDAudio\0AVIVideo\0";
static const char __far s_prod[] = "Klang (Wave)\0MIDI-Sequenzer\0CD-Audio\0Video (AVI)\0";
static const char __far s_cmds[] =
    "open\0close\0play\0stop\0pause\0resume\0seek\0status\0set\0capability\0"
    "info\0sysinfo\0break\0sound\0record\0save\0"
    "step\0cue\0realize\0window\0put\0where\0update\0setaudio\0";
static const WORD __far cmd_msg[] = {
    MCI_OPEN, MCI_CLOSE, MCI_PLAY, MCI_STOP, MCI_PAUSE, MCI_RESUME, MCI_SEEK,
    MCI_STATUS, MCI_SET, MCI_GETDEVCAPS, MCI_INFO, MCI_SYSINFO, MCI_BREAK, MCI_SOUND,
    MCI_RECORD, MCI_SAVE,
    MCI_STEP, MCI_CUE, MCI_REALIZE, MCI_WINDOW, MCI_PUT, MCI_WHERE, MCI_UPDATE, MCI_SETAUDIO
};
/* Status-Woerter (auch zweiteilig) -> Nummer */
static const char __far s_items[] =
    "length\0position\0number of tracks\0mode\0media present\0time format\0"
    "ready\0current track\0start position\0"
    "format tag\0channels\0samplespersec\0bytespersec\0alignment\0bitspersample\0"
    "type\0window handle\0speed\0frame rate\0palette handle\0";
/* set: Wave-Format (MCI_WAVE_SET_*, gleiche Reihenfolge) */
static const char __far s_wset[] =
    "format tag\0channels\0samplespersec\0bytespersec\0alignment\0bitspersample\0";
static const char __far s_caps[] =
    "can record\0has audio\0has video\0device type\0uses files\0compound device\0"
    "can eject\0can play\0can save\0";
static const char __far s_modes[] = "not ready\0stopped\0playing\0recording\0seeking\0paused\0open\0";
static const char __far s_fmts[] = "milliseconds\0ms\0bytes\0samples\0msf\0tmsf\0frames\0";
/* window state: Woerter -> SW_* (Index der Tabelle s_swv) */
static const char __far s_show[] = "hide\0normal\0show normal\0minimized\0maximized\0"
    "no activate\0show\0minimize\0maximize\0restore\0iconic\0no action\0";
static const BYTE __far s_swv[] = { 0, 1, 1, 2, 3, 4, 5, 6, 3, 9, 7, 8 };
static const char __far s_wins[] = "child\0popup\0overlapped\0";
static const char __far s_avi[] = "avi";
static const char __far s_bool[] = "false\0true\0";
static const char __far s_cdtt[] = "audio\0other\0";
static const char __far s_kw[] = "notify\0wait\0quantity\0open\0name\0installname\0type\0alias\0shareable\0from\0to\0start\0end\0time\0format\0audio\0file\0product\0all\0insert\0overwrite\0pcm\0new\0track\0door\0closed\0identity\0upc\0"
    "handle\0default\0state\0text\0destination\0source\0at\0hdc\0by\0reverse\0repeat\0"
    "fullscreen\0window\0on\0off\0style\0parent\0video\0";
enum { K_NOTIFY, K_WAIT, K_QUANTITY, K_OPEN, K_NAME, K_INSTALLNAME, K_TYPE, K_ALIAS, K_SHAREABLE, K_FROM, K_TO, K_START, K_END, K_TIME, K_FORMAT, K_AUDIO, K_FILE, K_PRODUCT, K_ALL, K_INSERT, K_OVERWRITE, K_PCM, K_NEW, K_TRACK, K_DOOR, K_CLOSED, K_IDENTITY, K_UPC,
       K_HANDLE, K_DEFAULT, K_STATE, K_TEXT, K_DEST, K_SOURCE, K_AT, K_HDC, K_BY, K_REVERSE, K_REPEAT,
       K_FULLSCREEN, K_WINDOW, K_ON, K_OFF, K_STYLE, K_PARENT, K_VIDEO };
static const char __far s_mciext[] = "mci extensions";
static const char __far s_wav[] = "wav";
static const char __far s_mid[] = "mid";
static const char __far s_rmi[] = "rmi";
static const char __far s_mci[] = "MCI";
static const char __far s_sysdef[] = "SystemDefault";
static const char __far s_empty[] = "";


struct etext { WORD e; const char __far *t; };
static const char __far e00[] = "Ung\xFCltige Ger\xE4tekennung.";
static const char __far e01[] = "Unbekanntes Schl\xFCsselwort.";
static const char __far e02[] = "Unbekannter Befehl.";
static const char __far e03[] = "Fehler im Ger\xE4t oder Treiber.";
static const char __far e04[] = "Ung\xFCltiger Ger\xE4tename.";
static const char __far e05[] = "Nicht gen\xFCgend Arbeitsspeicher.";
static const char __far e06[] = "Das Ger\xE4t ist bereits ge\xF6" "ffnet.";
static const char __far e07[] = "Es fehlt ein Wert.";
static const char __far e08[] = "Die Funktion wird nicht unterst\xFCtzt.";
static const char __far e09[] = "Die Datei wurde nicht gefunden.";
static const char __far e10[] = "Ung\xFCltige oder besch\xE4" "digte Datei.";
static const char __far e11[] = "Die Dateierweiterung ist keinem Ger\xE4t zugeordnet.";
static const char __far e12[] = "Ger\xE4tetyp angeben.";
static const char __far e13[] = "Der Wert liegt au\xDF" "erhalb des Bereichs.";
static const char __far e14[] = "Ung\xFCltiges Zeitformat.";
static const char __far e15[] = "Der Ger\xE4tename fehlt.";
static const char __far e16[] = "Der Wave-Ausgang wird schon benutzt.";
static const char __far e17[] = "Der MIDI-Ausgang wird schon benutzt.";
static const char __far e18[] = "Kein MIDI-Ausgang vorhanden.";
static const char __far e19[] = "Der Alias wird schon benutzt.";
static const char __far e20[] = "Eine Zahl wurde erwartet.";
static const char __far e21[] = "Das Ger\xE4t ist nicht installiert.";
static const char __far e22[] = "Unbekannter MCI-Fehler.";
static const char __far e23[] = "Der Wave-Eingang wird schon benutzt.";
static const char __far e24[] = "Die Datei wurde nicht gespeichert.";
static const char __far e25[] = "Kein Wave-Eingang f\xFCr dieses Format.";
static const char __far e26[] = "F\xFCr dieses Videoformat gibt es keinen Dekompressor.";
static const struct etext __far etab[] = {
    { MCIERR_INVALID_DEVICE_ID, e00 }, { MCIERR_UNRECOGNIZED_KEYWORD, e01 },
    { MCIERR_UNRECOGNIZED_COMMAND, e02 }, { MCIERR_HARDWARE, e03 },
    { MCIERR_INVALID_DEVICE_NAME, e04 }, { MCIERR_OUT_OF_MEMORY, e05 },
    { MCIERR_DEVICE_OPEN, e06 }, { MCIERR_MISSING_PARAMETER, e07 },
    { MCIERR_UNSUPPORTED_FUNCTION, e08 }, { MCIERR_FILE_NOT_FOUND, e09 },
    { MCIERR_INVALID_FILE, e10 }, { MCIERR_EXTENSION_NOT_FOUND, e11 },
    { MCIERR_DEVICE_TYPE_REQUIRED, e12 }, { MCIERR_OUTOFRANGE, e13 },
    { MCIERR_BAD_TIME_FORMAT, e14 }, { MCIERR_MISSING_DEVICE_NAME, e15 },
    { MCIERR_WAVE_OUTPUTSINUSE, e16 }, { MCIERR_SEQ_PORT_INUSE, e17 },
    { MCIERR_SEQ_PORT_NONEXISTENT, e18 }, { MCIERR_DUPLICATE_ALIAS, e19 },
    { MCIERR_BAD_INTEGER, e20 }, { MCIERR_DEVICE_NOT_INSTALLED, e21 },
    { MCIERR_WAVE_INPUTSINUSE, e23 }, { MCIERR_FILE_NOT_SAVED, e24 },
    { MCIERR_WAVE_INPUTSUNSUITABLE, e25 }, { MCIERR_AVI_NOCODEC, e26 },
    { 0, e22 }
};

static int lc(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char FAR *a, const char FAR *b)
{
    while (*a && lc(*a) == lc(*b))
        a++, b++;
    return !*a && !*b;
}
/* Index von w in einer Liste "a\0b\0\0" -> -1 */
static int kwfind(const char __far *t, const char FAR *w)
{
    int i = 0;
    while (*t) {
        if (ieq(t, w))
            return i;
        while (*t)
            t++;
        t++;
        i++;
    }
    return -1;
}
static const char __far *kwget(const char __far *t, int i)
{
    while (i-- > 0) {
        while (*t)
            t++;
        t++;
    }
    return t;
}

static int mci_init(void)
{
    if (!mci_sel) {
        if (!mm_init())
            return 0;
        mci_sel = seg_new(sizeof(struct mcist));
        if (!mci_sel)
            return 0;
        if ((mcw_sel = seg_new(NMCI * sizeof(struct mwst))) == 0) {
            seg_del(mci_sel);
            mci_sel = 0;
            return 0;
        }
        fmemset(C, 0, sizeof(struct mcist));
        fmemset(WS(1), 0, NMCI * sizeof(struct mwst));
    }
    return 1;
}
static void notify(WORD id, WORD wnd, WORD code)
{
    if (wnd)
        post_msg(wnd, MM_MCINOTIFY, code, id);
}

/* ---- Zeit: intern Wave = Byte der Daten, Sequenzer = ms ----------------- */
static DWORD bps(void)
{
    return S->mw_f.wFormatTag > 1 ? S->mw_f.nAvgBytesPerSec :   /* verdichtet */
           (DWORD)S->mw_f.nSamplesPerSec * S->mw_f.nBlockAlign;
}
/* Werte <-> Byte: verdichtet ueber die mittlere Rate (/ 4: passt so in 32 Bit) */
static DWORD smp(DWORD v, DWORD von, DWORD nach)
{
    return von > 3 ? (v / von) * nach + (v % von) * (nach >> 2) / (von >> 2) : 0;
}
/* den Film dieses Geraets waehlen (avi.c kennt mehrere) */
static void avu(struct mdev FAR *d)
{
    if (d->type == T_AVI)
        av_use(d->av);
}
/* Mehrere Dateien einer Art duerfen offen sein, wie unter Windows. Der
   Zustand in S->w bzw. im Sequenzer gehoert dem Geraet am Zug (wcur, qcur);
   turn() holt das gefragte heran und legt den Stand des anderen beiseite.
   Spielt oder nimmt das andere gerade auf, bleibt die Karte so lange
   belegt (Besitzer 5) und turn_back() setzt es am Ende des Befehls wieder
   ein. Alles unter der Sperre: der Tonthread sieht nur das spielende. */
static void turn(WORD id)
{
    struct mdev FAR *d = DEV(id);
    if (d->type == T_WAVE && C->wcur != id) {
        if (C->wcur)
            mci_poll();                 /* eben zu Ende? gleich melden   */
        if (S->owner == 3 || S->mr_on) {
            C->wbusy = C->wcur;
            if (S->owner == 3)
                S->owner = 5;
        }
        mw_swap(C->wcur ? WS(C->wcur) : 0, WS(id));
        C->wcur = id;
    } else if (d->type == T_SEQ && C->qcur != id) {
        if (C->qcur)
            mci_poll();
        if (sq_playing())
            C->qbusy = C->qcur;
        sq_swap(C->qcur ? &C->q[C->qcur - 1] : 0, &C->q[id - 1]);
        C->qcur = id;
    }
}
static void turn_back(void)
{
    if (!mci_sel)
        return;
    if (C->wbusy) {
        mw_swap(C->wcur ? WS(C->wcur) : 0, WS(C->wbusy));
        C->wcur = C->wbusy;
        C->wbusy = 0;
        if (S->owner == 5)
            S->owner = 3;
    }
    if (C->qbusy) {
        sq_swap(C->qcur ? &C->q[C->qcur - 1] : 0, &C->q[C->qbusy - 1]);
        C->qcur = C->qbusy;
        C->qbusy = 0;
    }
}
static DWORD to_int(struct mdev FAR *d, DWORD v)
{
    DWORD b = bps();
    avu(d);
    if (d->type == T_AVI)               /* intern Bilder                 */
        return d->tfmt == MCI_FORMAT_FRAMES ? v :
               (v / av_usf()) * 1000 + (v % av_usf()) * 1000 / av_usf();
    if (d->type != T_WAVE)
        return v;
    if (d->tfmt == MCI_FORMAT_BYTES)
        return v;
    if (d->tfmt == MCI_FORMAT_SAMPLES)
        return S->mw_f.wFormatTag > 1 ? smp(v, S->mw_f.nSamplesPerSec, b) : v * S->mw_f.nBlockAlign;
    return (v / 1000) * b + (v % 1000) * b / 1000;
}
static DWORD from_int(struct mdev FAR *d, DWORD v)
{
    DWORD b = bps();
    avu(d);
    if (d->type == T_AVI)
        return d->tfmt == MCI_FORMAT_FRAMES ? v :
               (v / 1000) * av_usf() + ((v % 1000) * av_usf() + 500) / 1000;
    if (d->type != T_WAVE)
        return v;
    if (d->tfmt == MCI_FORMAT_BYTES)
        return v;
    if (d->tfmt == MCI_FORMAT_SAMPLES)
        return S->mw_f.wFormatTag > 1 ? smp(v, b, S->mw_f.nSamplesPerSec) :
               S->mw_f.nBlockAlign ? v / S->mw_f.nBlockAlign : 0;
    return b ? (v / b) * 1000 + ((v % b) * 1000 + b / 2) / b : 0;
}
static DWORD d_len(struct mdev FAR *d)
{
    if (!d->loaded)
        return 0;
    avu(d);
    if (d->type == T_AVI)
        return av_frames();
    if (d->mode == 3)
        return S->mr_len;
    return d->type == T_WAVE ? S->mw_dlen : sq_length();
}
static DWORD d_pos(struct mdev FAR *d)
{
    if (!d->loaded)
        return 0;
    avu(d);
    if (d->type == T_AVI)
        return av_where();
    if (d->mode == 3)
        return S->mr_len;
    return d->type == T_WAVE ? mw_where() : sq_where();
}
static void d_halt(struct mdev FAR *d)
{
    if (d->type == T_CD)                /* CD spielt nach CLOSE weiter    */
        return;                         /* (wie MCICDA)                   */
    avu(d);
    if (d->type == T_AVI)
        av_halt();
    else if (d->type == T_WAVE && d->mode == 3) {
        mr_stop();
        d->mode = 0;
    } else if (d->type == T_WAVE)
        mw_halt();
    else
        sq_halt();
}
static void d_abort(WORD id, WORD code)
{
    struct mdev FAR *d = DEV(id);
    if (d->pend) {
        d->pend = 0;
        notify(id, d->nwnd, code);
    }
}
static void d_close(WORD id)
{
    struct mdev FAR *d = DEV(id);
    turn(id);
    if (d->loaded)
        d_halt(d);
    d_abort(id, MCI_NOTIFY_ABORTED);
    if (d->loaded && d->type != T_CD) {
        if (d->type == T_WAVE) {
            mr_discard();               /* Zwischendatei der Aufnahme    */
            mw_unload();
        } else if (d->type == T_AVI) {
            avu(d);
            av_close();
            d->av = 0;
        } else
            sq_unload();
    }
    if (C->wcur == id)                  /* nichts mehr aufzuheben        */
        C->wcur = 0;
    if (C->qcur == id)
        C->qcur = 0;
    d->used = 0;
    turn_back();
}

/* Typ aus der Endung (WIN.INI [mci extensions], sonst wav/mid/rmi) */
static int type_of_file(LPCSTR f)
{
    const char FAR *e = 0, FAR *p;
    for (p = f; *p; p++)
        if (*p == '.')
            e = p + 1;
        else if (*p == '\\')
            e = 0;
    if (!e)
        return 0;
    fstrncpy(C->tmp, e, 8);
    GetProfileString(s_mciext, C->tmp, s_empty, C->out, sizeof(C->out));
    if (C->out[0])
        return kwfind(s_types, C->out) + 1;
    if (ieq(e, s_wav))
        return T_WAVE;
    if (ieq(e, s_mid) || ieq(e, s_rmi))
        return T_SEQ;
    if (ieq(e, s_avi))
        return T_AVI;
    return 0;
}

/* ---- cdaudio --------------------------------------------------------------
   Stellen intern als LBA (Block 0 = MSF 00:02:00), Zeitformate wie MCICDA:
   ms und MSF zaehlen ab 00:00:00 der CD, TMSF ab dem Anfang der Spur;
   Laengen in TMSF kommen als MSF. */
#define CD (&C->cd)
static WORD cd_call(WORD fn, DWORD a, DWORD b, WORD len)
{
    struct cdst FAR *c = CD;
    c->q.a = a;
    c->q.b = b;
    c->q.len = len;
    c->q.buf = (WORD)(DWORD)(void FAR *)c->buf;
    return fapi_sel(NKD_CDAUDIO, mci_sel, c->drv, fn, (WORD)(DWORD)(void FAR *)&c->q);
}
static DWORD be32(BYTE FAR *b)
{
    return (DWORD)b[0] << 24 | (DWORD)b[1] << 16 | (WORD)b[2] << 8 | b[3];
}
static int cd_toc(void)
{
    struct cdst FAR *c = CD;
    BYTE FAR *e;
    WORD n, t;
    c->ok = 0;
    if (c->drv == 0xFF || NK_FAILED(cd_call(CDA_TOC, 0, 0, sizeof(c->buf))))
        return 0;
    n = c->q.len;
    c->first = c->buf[2];
    c->last = c->buf[3];
    if (n < 12 || !c->first || c->last < c->first || c->last - c->first > 98)
        return 0;
    c->lead = 0;
    for (e = c->buf + 4; e + 8 <= c->buf + n; e += 8) {
        t = e[2];
        if (t == 0xAA)
            c->lead = be32(e + 4);
        else if (t >= c->first && t <= c->last) {
            c->st[t - c->first] = be32(e + 4);
            c->ctl[t - c->first] = e[1];
        }
    }
    if (!c->lead)
        return 0;
    c->ok = 1;
    c->cpos = c->st[0];
    return 1;
}
/* Unterkanal Q abfragen (hoechstens alle 250 ms, force: sofort) */
static void cd_stat(int force)
{
    struct cdst FAR *c = CD;
    WORD t = mm_qticks(), r;
    if (!force && (WORD)(t - c->tick) < 25)
        return;
    c->tick = t;
    r = cd_call(CDA_STATUS, 0, 0, 16);
    if (NK_FAILED(r)) {
        c->ast = 0;
        if (r == NK_E_NOTREADY)     /* CD heraus                     */
            c->ok = 0;
        return;
    }
    if (!c->ok)                         /* neue CD                       */
        cd_toc();
    c->ast = c->buf[1];
    c->apos = be32(c->buf + 8);
}
static int cd_track(DWORD l)            /* -> Index der Spur              */
{
    struct cdst FAR *c = CD;
    int i = c->last - c->first;
    while (i > 0 && c->st[i] > l)
        i--;
    return i;
}
static DWORD cd_tend(int i)
{
    struct cdst FAR *c = CD;
    return i < c->last - c->first ? c->st[i + 1] : c->lead;
}
static DWORD cd_pos(void)
{
    struct cdst FAR *c = CD;
    cd_stat(0);
    if (c->ast == 0x11 || c->ast == 0x12)
        c->cpos = c->apos;
    return c->cpos;
}
static DWORD cd_msf(DWORD f)
{
    return (f / 4500) | ((f / 75 % 60) << 8) | ((f % 75) << 16);
}
static DWORD cd_unmsf(DWORD v)
{
    return (BYTE)v * 4500UL + (BYTE)(v >> 8) * 75UL + (BYTE)(v >> 16);
}
static DWORD cd_out(struct mdev FAR *d, DWORD l)        /* Stelle        */
{
    struct cdst FAR *c = CD;
    int i;
    if (d->tfmt == MCI_FORMAT_MILLISECONDS)
        return (l + 150) * 40 / 3;
    if (d->tfmt == MCI_FORMAT_TMSF) {
        i = cd_track(l);
        return (BYTE)(i + c->first) | cd_msf(l - c->st[i]) << 8;
    }
    return cd_msf(l + 150);
}
static DWORD cd_lout(struct mdev FAR *d, DWORD n)       /* Laenge        */
{
    return d->tfmt == MCI_FORMAT_MILLISECONDS ? n * 40 / 3 : cd_msf(n);
}
static int cd_in(struct mdev FAR *d, DWORD v, DWORD FAR *l)
{
    struct cdst FAR *c = CD;
    DWORD f;
    WORD t;
    if (d->tfmt == MCI_FORMAT_TMSF) {
        t = (BYTE)v;
        if (t < c->first || t > c->last)
            return 0;
        f = c->st[t - c->first] + cd_unmsf(v >> 8);
    } else {
        f = d->tfmt == MCI_FORMAT_MILLISECONDS ? v * 3 / 40 : cd_unmsf(v);
        f = f >= 150 ? f - 150 : 0;
    }
    if (f > c->lead)
        return 0;
    *l = f;
    return 1;
}
/* Laufwerk fuer "open": Element "X:" oder das erste CD-Laufwerk */
static int cd_find(LPCSTR el)
{
    struct cdst FAR *c = CD;
    WORD r, k;
    for (k = 0; k < NMCI; k++)          /* schon offen: dieselbe CD       */
        if (C->d[k].used && C->d[k].type == T_CD)
            return !el || !el[0] || lc(el[0]) - 'a' == c->drv;
    for (k = 2; k < 26; k++) {
        if (el && el[0] && el[1] == ':')
            k = lc(el[0]) - 'a';
        c->drv = (BYTE)k;
        r = cd_call(CDA_STATUS, 0, 0, 16);
        if (!NK_FAILED(r) || r == NK_E_NOTREADY)
            return 1;
        if (r == NK_ERROR && !NK_FAILED(cd_call(CDA_TOC, 0, 0, 4)))
            return 1;                   /* ohne Unterkanal (QEMU)         */
        if (el && el[0] && el[1] == ':')
            break;
    }
    c->drv = 0xFF;
    return 0;
}

static DWORD cd_cmd(WORD id, WORD msg, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d = DEV(id);
    struct cdst FAR *c = CD;
    DWORD from, to, v = 0, cb = p ? p[0] : 0;
    WORD it;
    int i;

    if (!p && (msg == MCI_STATUS || msg == MCI_SET || msg == MCI_GETDEVCAPS ||
               msg == MCI_INFO || msg == MCI_SEEK))
        return MCIERR_NULL_PARAMETER_BLOCK;
    switch (msg) {
    case MCI_CLOSE:
        d_close(id);
        break;
    case MCI_PLAY:
        if (!c->ok && !cd_toc())
            return MCIERR_DEVICE_NOT_READY;
        from = cd_pos();
        if (from >= c->lead)
            from = c->st[0];
        to = c->lead;
        if (p && (fl & MCI_FROM) && !cd_in(d, p[1], &from))
            return MCIERR_OUTOFRANGE;
        if (p && (fl & MCI_TO) && !cd_in(d, p[2], &to))
            return MCIERR_OUTOFRANGE;
        if (from >= to)
            return MCIERR_OUTOFRANGE;
        d_abort(id, MCI_NOTIFY_SUPERSEDED);
        if (NK_FAILED(cd_call(CDA_PLAY, from, to, 0)))
            return MCIERR_HARDWARE;
        d->mode = 1;
        d->to = to;
        c->cpos = from;
        c->ptick = c->tick = mm_qticks();
        c->ast = 0x11;
        if (p && (fl & MCI_NOTIFY)) {
            d->pend = 1;
            d->nwnd = LOWORD(cb);
        }
        if (fl & MCI_WAIT)
            while (d->mode == 1) {
                WORD k = mm_lkfree();
                mm_pump();
                DosSleep(50);
                mm_lkback(k);
                mci_poll();
            }
        return 0;
    case MCI_STOP:
    case MCI_PAUSE:
        if (!c->ok)
            return MCIERR_DEVICE_NOT_READY;
        cd_stat(1);
        if (c->ast == 0x11 || c->ast == 0x12)
            c->cpos = c->apos;
        cd_call(msg == MCI_STOP ? CDA_STOP : CDA_PAUSE, 0, 0, 0);
        c->ast = msg == MCI_STOP ? 0x15 : 0x12;
        d->mode = msg == MCI_PAUSE && d->mode == 1 ? 2 : 0;
        d_abort(id, MCI_NOTIFY_ABORTED);
        break;
    case MCI_RESUME:
        if (d->mode == 2) {
            if (NK_FAILED(cd_call(CDA_RESUME, 0, 0, 0)))
                return MCIERR_HARDWARE;
            d->mode = 1;
            c->ptick = mm_qticks();
        }
        break;
    case MCI_SEEK:
        if (!c->ok && !cd_toc())
            return MCIERR_DEVICE_NOT_READY;
        to = (fl & MCI_SEEK_TO_START) ? c->st[0] : (fl & MCI_SEEK_TO_END) ? c->lead : c->cpos;
        if ((fl & MCI_TO) && !cd_in(d, p[1], &to))
            return MCIERR_OUTOFRANGE;
        if (d->mode)
            cd_call(CDA_STOP, 0, 0, 0);
        d_abort(id, MCI_NOTIFY_ABORTED);
        d->mode = 0;
        c->ast = 0x15;
        c->cpos = to;
        break;
    case MCI_STATUS:
        if (!(fl & MCI_STATUS_ITEM))
            return MCIERR_MISSING_PARAMETER;
        it = (WORD)p[2];
        C->cdfmt = 0;
        if (!c->ok)
            cd_toc();
        if ((it == 1 || it == 2 || it == 3 || it == 8 || it == 0x4001) && !c->ok)
            return MCIERR_DEVICE_NOT_READY;
        i = -1;
        if (fl & MCI_TRACK) {
            if ((WORD)p[3] < c->first || (WORD)p[3] > c->last)
                return MCIERR_OUTOFRANGE;
            i = (WORD)p[3] - c->first;
        }
        switch (it) {
        case 1:
            v = cd_lout(d, i >= 0 ? cd_tend(i) - c->st[i] : c->lead - c->st[0]);
            C->cdfmt = d->tfmt == MCI_FORMAT_MILLISECONDS ? 0 : MCI_FORMAT_MSF;
            break;
        case 2:
            v = cd_out(d, (fl & MCI_STATUS_START) ? c->st[0] : i >= 0 ? c->st[i] : cd_pos());
            C->cdfmt = d->tfmt;
            break;
        case 3: v = c->last - c->first + 1; break;
        case 4:
            cd_stat(0);
            v = !c->ok ? MCI_MODE_OPEN : c->ast == 0x11 ? MCI_MODE_PLAY :
                c->ast == 0x12 ? MCI_MODE_PAUSE : MCI_MODE_STOP;
            break;
        case 5: cd_stat(0); v = c->ok; break;
        case 6: v = d->tfmt; break;
        case 7: v = c->ok; break;
        case 8: v = c->first + cd_track(cd_pos()); break;
        case 0x4001:
            if (i < 0)
                return MCIERR_MISSING_PARAMETER;
            v = (c->ctl[i] & 4) ? MCI_CDA_TRACK_OTHER : MCI_CDA_TRACK_AUDIO;
            break;
        default:
            return MCIERR_UNSUPPORTED_FUNCTION;
        }
        p[1] = v;
        break;
    case MCI_SET:
        if (fl & MCI_SET_TIME_FORMAT) {
            WORD f = (WORD)p[1];
            if (f != MCI_FORMAT_MILLISECONDS && f != MCI_FORMAT_MSF && f != MCI_FORMAT_TMSF)
                return MCIERR_BAD_TIME_FORMAT;
            d->tfmt = f;
        }
        if (fl & MCI_SET_DOOR_OPEN) {
            if (NK_FAILED(fapi_call(FAPI_EJECT, c->drv, 0, 0)))
                return MCIERR_HARDWARE;
            c->ok = 0;
            d->mode = 0;
        }
        if (fl & MCI_SET_DOOR_CLOSED) {
            cd_call(CDA_CLOSE, 0, 0, 0);
            c->ok = 0;
        }
        break;
    case MCI_GETDEVCAPS:
        if (!(fl & MCI_GETDEVCAPS_ITEM))
            return MCIERR_MISSING_PARAMETER;
        it = (WORD)p[2];
        p[1] = it == 2 || it == 7 || it == 8 ? 1 : it == 4 ? MCI_DEVTYPE_CD_AUDIO : 0;
        break;
    case MCI_INFO: {
        LPSTR r = (LPSTR)p[1];
        WORD n = (WORD)p[2];
        if (!r || !n)
            return MCIERR_PARAM_OVERFLOW;
        if (fl & MCI_INFO_MEDIA_UPC)
            return MCIERR_UNSUPPORTED_FUNCTION;
        if (fl & MCI_INFO_MEDIA_IDENTITY) {     /* Kennung aus der TOC    */
            if (!c->ok && !cd_toc())
                return MCIERR_DEVICE_NOT_READY;
            v = c->lead;
            for (i = 0; i <= c->last - c->first; i++)
                v += cd_unmsf(cd_msf(c->st[i] + 150)) << (i & 7);
            for (i = 0; i < 8; i++) {
                it = (WORD)(v >> (28 - 4 * i)) & 15;
                C->tmp[i] = (char)(it < 10 ? '0' + it : 'A' - 10 + it);
            }
            C->tmp[8] = 0;
            fstrncpy(r, C->tmp, n);
        } else
            fstrncpy(r, kwget(s_prod, T_CD - 1), n);
        break;
    }
    case MCI_BREAK:
        break;
    default:
        return MCIERR_UNSUPPORTED_FUNCTION;
    }
    if ((fl & MCI_NOTIFY) && p)
        notify(id, LOWORD(cb), MCI_NOTIFY_SUCCESSFUL);
    return 0;
}

static DWORD m_open(DWORD fl, DWORD FAR *p)
{
    WORD k, type = 0;
    DWORD r;
    struct mdev FAR *d;
    LPCSTR ty = (LPCSTR)p[2], el = (LPCSTR)p[3], al = (LPCSTR)p[4];
    if (fl & MCI_OPEN_ELEMENT_ID)
        return MCIERR_UNSUPPORTED_FUNCTION;
    if (fl & MCI_OPEN_TYPE_ID) {
        WORD t = LOWORD((DWORD)ty);
        type = t == MCI_DEVTYPE_WAVEFORM_AUDIO ? T_WAVE : t == MCI_DEVTYPE_SEQUENCER ? T_SEQ :
               t == MCI_DEVTYPE_CD_AUDIO ? T_CD : t == MCI_DEVTYPE_DIGITAL_VIDEO ? T_AVI : 0;
        if (!type)
            return MCIERR_DEVICE_NOT_INSTALLED;
    } else if (fl & MCI_OPEN_TYPE) {
        int i = ty ? kwfind(s_types, ty) : -1;
        if (i < 0) {
            /* ohne Typ-Namen: vielleicht eine Datei */
            if (ty && !(fl & MCI_OPEN_ELEMENT) && (type = type_of_file(ty)) != 0) {
                el = ty;
                fl |= MCI_OPEN_ELEMENT;
            } else
                return MCIERR_INVALID_DEVICE_NAME;
        } else
            type = i + 1;
    } else if ((fl & MCI_OPEN_ELEMENT) && el) {
        type = type_of_file(el);
        if (!type)
            return MCIERR_EXTENSION_NOT_FOUND;
    } else
        return MCIERR_MISSING_PARAMETER;
    if ((fl & MCI_OPEN_ALIAS) && al)    /* wie Windows: je Programm      */
        for (k = 0; k < NMCI; k++)
            if (C->d[k].used && C->d[k].task == own_task() && ieq(C->d[k].alias, al))
                return MCIERR_DUPLICATE_ALIAS;
    for (k = 0; k < NMCI && C->d[k].used; k++)
        ;
    if (k == NMCI)
        return MCIERR_OUT_OF_MEMORY;
    d = &C->d[k];
    fmemset(d, 0, sizeof(*d));
    d->type = (BYTE)type;
    d->task = own_task();
    if (type == T_WAVE) {
        fmemset(WS(k + 1), 0, sizeof(struct mwst));
        fmemcpy(&WS(k + 1)->rf, &S->mr_f, sizeof(PCMWAVEFORMAT));
    } else if (type == T_SEQ)
        fmemset(&C->q[k], 0, sizeof(struct sqst));
    turn(k + 1);
    if (type == T_CD) {                 /* "open cdaudio", "open d: type cdaudio" */
        if (!cd_find((fl & MCI_OPEN_ELEMENT) ? el : 0))
            return MCIERR_DEVICE_NOT_INSTALLED;
        cd_toc();                       /* ohne CD: spaeter              */
        d->loaded = 1;
        d->tfmt = MCI_FORMAT_MSF;
        el = 0;
        fl &= ~MCI_OPEN_ELEMENT;
    } else if ((fl & MCI_OPEN_ELEMENT) && el && type == T_WAVE && ieq(el, kwget(s_kw, K_NEW))) {
        mr_new();                       /* "open new type waveaudio"     */
        d->loaded = 1;
    } else if ((fl & MCI_OPEN_ELEMENT) && el && *el) {
        full_path(el, d->elem, sizeof(d->elem));
        r = type == T_WAVE ? mw_load(d->elem) :
            type == T_AVI ? av_open(d->elem, p[5], (fl & MCI_DGV_OPEN_WS) != 0,
                                    (fl & MCI_DGV_OPEN_PARENT) ? LOWORD(p[6]) : 0) :
            sq_load(d->elem);
        if (r) {
            if (C->wcur == k + 1)
                C->wcur = 0;
            if (C->qcur == k + 1)
                C->qcur = 0;
            return r;
        }
        d->loaded = 1;
        if (type == T_AVI) {
            d->tfmt = MCI_FORMAT_FRAMES;
            d->av = av_cur();
        }
    }
    if ((fl & MCI_OPEN_ALIAS) && al)
        fstrncpy(d->alias, al, sizeof(d->alias));
    else if ((fl & MCI_OPEN_ELEMENT) && el)
        fstrncpy(d->alias, el, sizeof(d->alias));
    else
        fstrncpy(d->alias, kwget(s_types, type - 1), sizeof(d->alias));
    d->used = 1;
    *((WORD FAR *)&p[1]) = k + 1;               /* wDeviceID            */
    return 0;
}

static DWORD m_play(WORD id, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d = DEV(id);
    DWORD from, to, len;
    WORD r;
    if (!d->loaded)
        return MCIERR_FILENAME_REQUIRED;
    if (d->mode == 3)                           /* Aufnahme zuerst beenden */
        d_halt(d);
    len = d_len(d);
    from = (fl & MCI_FROM) ? to_int(d, p[1]) : d_pos(d);
    to = (fl & MCI_TO) ? to_int(d, p[2]) : len;
    if (from > len || to > len || ((fl & MCI_FROM) && from > to))
        return MCIERR_OUTOFRANGE;
    if (from >= len && !(fl & MCI_FROM))
        from = 0;                               /* am Ende: von vorn     */
    if (d->type == T_WAVE && !len) {            /* leer: schon fertig    */
        if (fl & MCI_NOTIFY)
            notify(id, LOWORD(p[0]), MCI_NOTIFY_SUCCESSFUL);
        return 0;
    }
    /* wie Windows 3.1: FROM/TO bricht ab, sonst loest nur NOTIFY die
       wartende Meldung ab */
    if (fl & (MCI_FROM | MCI_TO))
        d_abort(id, MCI_NOTIFY_ABORTED);
    else if (fl & MCI_NOTIFY)
        d_abort(id, MCI_NOTIFY_SUPERSEDED);
    if (d->type == T_AVI && (fl & MCI_DGV_PLAY_REVERSE))
        return MCIERR_UNSUPPORTED_FUNCTION;
    avu(d);
    r = d->type == T_WAVE ? mw_play(from, to) :
        d->type == T_AVI ? av_play(from, to, (fl & MCI_DGV_PLAY_REPEAT) != 0) : sq_play(from, to);
    if (r)
        return r;
    d->mode = 1;
    d->to = to;
    d->rep = (fl & MCI_DGV_PLAY_REPEAT) != 0;
    if (fl & MCI_NOTIFY) {
        d->pend = 1;
        d->nwnd = LOWORD(p[0]);
    }
    if (fl & MCI_WAIT) {
        while (d->mode == 1 && (d->type == T_WAVE ? mw_playing() :
                                d->type == T_AVI ? av_playing() : sq_playing())) {
            WORD k = mm_lkfree();
            mm_pump();
            DosSleep(10);
            mm_lkback(k);
            avu(d);
        }
        mci_poll();
    }
    return 0;
}

static DWORD m_status(WORD id, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d = DEV(id);
    DWORD v;
    if (!(fl & MCI_STATUS_ITEM))
        return MCIERR_MISSING_PARAMETER;
    if ((fl & MCI_TRACK) && d->type == T_WAVE && p[3] != 1)
        return MCIERR_OUTOFRANGE;               /* nur eine Spur          */
    switch ((WORD)p[2]) {
    case 1: v = from_int(d, d_len(d)); break;               /* LENGTH     */
    case 2: v = (fl & MCI_STATUS_START) ? 0 : from_int(d, d_pos(d)); break;
    case 3: v = 1; break;                                   /* Spuren     */
    case 4: v = !d->loaded ? (d->type == T_WAVE ? MCI_MODE_STOP : MCI_MODE_NOT_READY) :
                d->mode == 1 ? MCI_MODE_PLAY : d->mode == 2 ? MCI_MODE_PAUSE :
                d->mode == 3 ? MCI_MODE_RECORD : MCI_MODE_STOP;
            break;
    case 5: v = d->loaded; break;                           /* Medium da  */
    case 6: v = d->tfmt; break;
    case 7: v = 1; break;                                   /* bereit     */
    case 8: v = 1; break;                                   /* Spur       */
    case 0x4001: v = d->type == T_WAVE ? S->mw_f.wFormatTag :
                     d->type == T_AVI ? av_hwnd() : 0; break;   /* Fenster */
    case 0x4002: v = d->type == T_WAVE ? S->mw_f.nChannels : 0; break;
    case 0x4003: v = d->type == T_WAVE ? S->mw_f.nSamplesPerSec :
                     d->type == T_AVI ? 1000 : 0; break;        /* speed  */
    case 0x4004: v = d->type == T_WAVE ? S->mw_f.nAvgBytesPerSec :
                     d->type == T_AVI ? av_hpal() : 0; break;   /* Palette */
    case 0x4005: v = d->type == T_WAVE ? S->mw_f.nBlockAlign : 0; break;
    case 0x4006: v = d->type == T_WAVE ? S->mw_f.wBitsPerSample : 0; break;
    case 0x400E:                                            /* Bildrate   */
        v = d->type == T_AVI ? 1000000000UL / av_usf() : 0;  /* * 1000     */
        break;
    default: v = 0; break;
    }
    p[1] = v;
    return 0;
}

static DWORD m_caps(WORD id, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d = DEV(id);
    DWORD v = 0;
    if (!(fl & MCI_GETDEVCAPS_ITEM))
        return MCIERR_MISSING_PARAMETER;
    switch ((WORD)p[2]) {
    case 2: case 5: case 6: case 8: v = 1; break;
    case 3: v = d->type == T_AVI; break;                    /* has video  */
    case 1: v = d->type == T_WAVE && waveInGetNumDevs(); break;   /* can record */
    case 9: v = d->type == T_WAVE; break;                   /* can save   */
    case 4: v = d->type == T_WAVE ? MCI_DEVTYPE_WAVEFORM_AUDIO :
                d->type == T_AVI ? MCI_DEVTYPE_DIGITAL_VIDEO : MCI_DEVTYPE_SEQUENCER; break;
    case 0x4002: v = d->type == T_WAVE || d->type == T_AVI ? 1 : 0; break;  /* Ausgaenge, strecken */
    case 0x4001: v = d->type == T_WAVE ? waveInGetNumDevs() : 0; break;  /* Eingaenge */
    }
    p[1] = v;
    return 0;
}

static DWORD m_info(WORD id, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d = DEV(id);
    LPSTR r = (LPSTR)p[1];
    WORD n = (WORD)p[2];
    if (!r || !n)
        return MCIERR_PARAM_OVERFLOW;
    if (fl & MCI_INFO_FILE)
        fstrncpy(r, d->elem, n);
    else
        fstrncpy(r, kwget(s_prod, d->type - 1), n);
    return 0;
}

static DWORD m_sysinfo(WORD id, DWORD fl, DWORD FAR *p)
{
    LPSTR r = (LPSTR)p[1];
    WORD n = (WORD)p[2], k, cnt = 0, want = (WORD)p[3];
    WORD ty = (WORD)p[4];
    int t = ty == MCI_DEVTYPE_WAVEFORM_AUDIO ? T_WAVE : ty == MCI_DEVTYPE_SEQUENCER ? T_SEQ :
            ty == MCI_DEVTYPE_CD_AUDIO ? T_CD : ty == MCI_DEVTYPE_DIGITAL_VIDEO ? T_AVI : 0;
    if (!r)
        return MCIERR_PARAM_OVERFLOW;
    /* Name in [mci] eines offenen Geraets */
    if ((fl & MCI_SYSINFO_INSTALLNAME) && id && id <= NMCI && DEV(id)->used) {
        fstrncpy(r, kwget(s_inst, DEV(id)->type - 1), n);
        return 0;
    }
    if (fl & MCI_SYSINFO_QUANTITY) {
        if (fl & MCI_SYSINFO_OPEN) {
            for (k = 0; k < NMCI; k++)
                if (C->d[k].used && (!t || C->d[k].type == t))
                    cnt++;
        } else
            cnt = t ? 1 : 4;
        *(DWORD FAR *)r = cnt;
        return 0;
    }
    if (fl & (MCI_SYSINFO_NAME | MCI_SYSINFO_INSTALLNAME)) {
        if (fl & MCI_SYSINFO_OPEN) {
            for (k = 0; k < NMCI; k++)
                if (C->d[k].used && (!t || C->d[k].type == t) && ++cnt == want) {
                    fstrncpy(r, C->d[k].alias, n);
                    return 0;
                }
            return MCIERR_OUTOFRANGE;
        }
        if (t && want <= 1) {
            fstrncpy(r, kwget((fl & MCI_SYSINFO_INSTALLNAME) ? s_inst : s_types, t - 1), n);
            return 0;
        }
        if (!t && want >= 1 && want <= 4) {
            fstrncpy(r, kwget((fl & MCI_SYSINFO_INSTALLNAME) ? s_inst : s_types, want - 1), n);
            return 0;
        }
        return MCIERR_OUTOFRANGE;
    }
    return MCIERR_MISSING_PARAMETER;
}

/* Befehle digitaler Videos (avivideo): Rechtecke als x, y, Breite, Hoehe */
static DWORD avi_cmd(WORD id, WORD msg, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d = DEV(id);
    WORD FAR *w = (WORD FAR *)p;
    WORD what = (fl & MCI_DGV_PUT_SOURCE) ? 1 : (fl & MCI_DGV_PUT_WINDOW) ? 3 : 2;
    switch (msg) {
    case MCI_STEP: {
        long n = (p && (fl & MCI_DGV_STEP_FRAMES)) ? (long)p[1] : 1;
        if (fl & MCI_DGV_STEP_REVERSE)
            n = -n;
        d_abort(id, MCI_NOTIFY_ABORTED);
        av_step(n);
        d->mode = 0;
        break;
    }
    case MCI_WINDOW:
        if (fl & MCI_DGV_WINDOW_HWND)
            av_window(w[2]);
        if (fl & MCI_DGV_WINDOW_STATE)
            av_state((short)w[4]);
        if ((fl & MCI_DGV_WINDOW_TEXT) && p[3])
            av_text((LPCSTR)p[3]);
        break;
    case MCI_PUT:
        av_put(what, (fl & MCI_DGV_RECT) ? (const RECT FAR *)&w[2] : 0);
        break;
    case MCI_WHERE:
        av_rect(what, (RECT FAR *)&w[2]);
        break;
    case MCI_UPDATE:
        if (!(fl & MCI_DGV_UPDATE_HDC))
            return MCIERR_MISSING_PARAMETER;
        av_update(w[6], (fl & MCI_DGV_RECT) ? (const RECT FAR *)&w[2] : 0);
        break;
    case MCI_SETAUDIO:
        if (fl & (MCI_SET_ON | MCI_SET_OFF))
            av_mute((fl & MCI_SET_OFF) != 0);
        break;
    }
    return 0;
}

static DWORD mci_cmd1(WORD id, WORD msg, DWORD fl, DWORD FAR *p)
{
    struct mdev FAR *d;
    DWORD r = 0, cb = p ? p[0] : 0;
    if (!mci_init())
        return MCIERR_OUT_OF_MEMORY;
    if (msg == MCI_OPEN) {
        if (!p)
            return MCIERR_NULL_PARAMETER_BLOCK;
        r = m_open(fl, p);
        if (!r && (fl & MCI_NOTIFY))
            notify(*((WORD FAR *)&p[1]), LOWORD(cb), MCI_NOTIFY_SUCCESSFUL);
        return r;
    }
    if (msg == MCI_SYSINFO)
        return p ? m_sysinfo(id, fl, p) : MCIERR_NULL_PARAMETER_BLOCK;
    if (msg == MCI_SOUND) {
        sndPlaySound((fl & MCI_SOUND_NAME) && p ? (LPCSTR)p[1] : s_sysdef,
                     (fl & MCI_WAIT) ? 0 : 1);
        return 0;
    }
    if (id == MCI_ALL_DEVICE_ID) {
        WORD k;
        if (msg != MCI_CLOSE)
            return MCIERR_CANNOT_USE_ALL;
        for (k = 0; k < NMCI; k++)
            if (C->d[k].used && C->d[k].task == own_task())
                d_close(k + 1);
        return 0;
    }
    if (!id || id > NMCI || !DEV(id)->used)
        return MCIERR_INVALID_DEVICE_ID;
    if (msg < 0x0800)                   /* DRV_QUERYCONFIGURE & Co.: der */
        return 0;                       /* Treiber hat keinen Dialog     */
    d = DEV(id);
    turn(id);
    avu(d);
    if (d->type == T_CD)
        return cd_cmd(id, msg, fl, p);
    if (!p && msg != MCI_CLOSE && msg != MCI_STOP && msg != MCI_PAUSE &&
        msg != MCI_RESUME && msg != MCI_PLAY && msg != MCI_BREAK && msg != MCI_RECORD &&
        msg != MCI_STEP && msg != MCI_CUE && msg != MCI_REALIZE && msg != MCI_SETAUDIO)
        return MCIERR_NULL_PARAMETER_BLOCK;
    switch (msg) {
    case MCI_CLOSE:
        d_close(id);
        break;
    case MCI_PLAY:
        if (!p) {
            fmemset(C->parms, 0, sizeof(C->parms));
            p = C->parms;
        }
        return m_play(id, fl, p);
    case MCI_STOP:
        if (d->loaded)                          /* sonst traefe es andere */
            d_halt(d);
        d->mode = 0;
        d_abort(id, MCI_NOTIFY_ABORTED);
        break;
    case MCI_RECORD: {
        DWORD to = 0;
        if (d->type != T_WAVE)
            return MCIERR_UNSUPPORTED_FUNCTION;
        if (p && (fl & MCI_TO))
            to = to_int(d, p[2]);
        d_abort(id, MCI_NOTIFY_SUPERSEDED);
        if (d->mode != 3)
            d_halt(d);
        r = mr_record(to);
        if (r)
            return r;
        d->loaded = 1;
        d->mode = 3;
        if (p && (fl & MCI_NOTIFY)) {
            d->pend = 1;
            d->nwnd = LOWORD(p[0]);
        }
        if (fl & MCI_WAIT) {                    /* nur mit TO sinnvoll    */
            while (d->mode == 3 && to) {
                WORD k = mm_lkfree();
                mm_pump();
                DosSleep(10);
                mm_lkback(k);
            }
        }
        return 0;
    }
    case MCI_SAVE:
        if (d->type != T_WAVE)
            return MCIERR_UNSUPPORTED_FUNCTION;
        if (!(fl & MCI_SAVE_FILE) || !p[1])
            return MCIERR_MISSING_PARAMETER;
        d_halt(d);
        d->mode = 0;
        full_path((LPCSTR)p[1], C->tmp, sizeof(C->tmp));
        r = mr_save(C->tmp, d->elem);
        if (!r)
            fstrncpy(d->elem, C->tmp, sizeof(d->elem));
        break;
    case MCI_PAUSE:
        if (d->loaded)
            d_halt(d);
        if (d->mode == 1)
            d->mode = 2;
        if (p && (fl & MCI_NOTIFY))
            d_abort(id, MCI_NOTIFY_SUPERSEDED);
        break;
    case MCI_CUE:
        if (d->type == T_WAVE)                  /* "cue output": nichts   */
            break;                              /* vorzubereiten          */
    case MCI_STEP: case MCI_REALIZE: case MCI_WINDOW: case MCI_PUT:
    case MCI_WHERE: case MCI_UPDATE: case MCI_SETAUDIO:
        if (d->type != T_AVI)
            return MCIERR_UNSUPPORTED_FUNCTION;
        r = avi_cmd(id, msg, fl, p);
        break;
    case MCI_RESUME:
        if (d->mode == 2) {
            r = d->type == T_WAVE ? mw_play(mw_where(), d->to) :
                d->type == T_AVI ? av_play(av_where(), d->to, d->rep) : sq_play(sq_where(), d->to);
            if (!r)
                d->mode = 1;
        }
        break;
    case MCI_SEEK: {
        DWORD to;
        if (!d->loaded)
            return MCIERR_FILENAME_REQUIRED;
        to = (fl & MCI_SEEK_TO_START) ? 0 : (fl & MCI_SEEK_TO_END) ? d_len(d) :
             (fl & MCI_TO) ? to_int(d, p[1]) : d_pos(d);
        if (to > d_len(d))
            return MCIERR_OUTOFRANGE;
        d_abort(id, MCI_NOTIFY_ABORTED);
        if (d->type == T_WAVE)
            mw_seek(to);
        else if (d->type == T_AVI)
            av_seek(to);
        else
            sq_seek(to);
        d->mode = 0;
        break;
    }
    case MCI_STATUS:
        r = m_status(id, fl, p);
        break;
    case MCI_SET:
        if (fl & MCI_SET_TIME_FORMAT) {
            WORD f = (WORD)p[1];
            if (f != MCI_FORMAT_MILLISECONDS &&
                !(d->type == T_WAVE && (f == MCI_FORMAT_BYTES || f == MCI_FORMAT_SAMPLES)) &&
                !(d->type == T_AVI && f == MCI_FORMAT_FRAMES))
                return MCIERR_BAD_TIME_FORMAT;
            d->tfmt = f;
        }
        if ((fl & MCI_SET_AUDIO) && d->type == T_AVI) {        /* audio all on/off */
            if (fl & (MCI_SET_ON | MCI_SET_OFF))
                av_mute((fl & MCI_SET_OFF) != 0);
            break;
        }
        if ((fl & (MCI_SET_AUDIO | MCI_SET_DOOR_OPEN | MCI_SET_DOOR_CLOSED)) && d->type != T_AVI)
            return MCIERR_UNSUPPORTED_FUNCTION;
        if (fl & 0x003F0000UL) {               /* Wave-Format             */
            WORD FAR *w = (WORD FAR *)p;
            if (d->type != T_WAVE || d->mode == 3)
                return MCIERR_NONAPPLICABLE_FUNCTION;
            if ((fl & MCI_WAVE_SET_FORMATTAG) && w[10] != 1)
                return MCIERR_OUTOFRANGE;
            if (fl & MCI_WAVE_SET_CHANNELS) S->mr_f.nChannels = w[12];
            if (fl & MCI_WAVE_SET_SAMPLESPERSEC) S->mr_f.nSamplesPerSec = p[7];
            if (fl & MCI_WAVE_SET_BITSPERSAMPLE) S->mr_f.wBitsPerSample = w[20];
            S->mr_f.wFormatTag = 1;
            if (mm_fmtchk(&S->mr_f))
                return MCIERR_OUTOFRANGE;
            if (!S->mw_dlen)                    /* noch leer: gilt gleich  */
                mr_new();
        }
        break;
    case MCI_GETDEVCAPS:
        r = m_caps(id, fl, p);
        break;
    case MCI_INFO:
        r = m_info(id, fl, p);
        break;
    case MCI_BREAK:
        break;
    default:
        return MCIERR_UNSUPPORTED_FUNCTION;
    }
    if (!r && (fl & MCI_NOTIFY) && p && msg != MCI_PLAY)
        notify(id, LOWORD(cb), MCI_NOTIFY_SUCCESSFUL);
    return r;
}

static DWORD mci_cmd(WORD id, WORD msg, DWORD fl, DWORD FAR *p)
{
    DWORD r = mci_cmd1(id, msg, fl, p);
    turn_back();
    return r;
}

static DWORD mciSendCommand_u(WORD id, WORD msg, DWORD fl, DWORD parm)
{
    return mci_cmd(id, msg, fl, (DWORD FAR *)parm);
}
DWORD API mciSendCommand(WORD id, WORD msg, DWORD fl, DWORD parm)
{
    DWORD r;
    mm_lock();
    r = mciSendCommand_u(id, msg, fl, parm);
    mm_unlock();
    return r;
}

/* aus mm_pump: zu Ende gespielt? */
void mci_poll(void)
{
    WORD k;
    int sqe;
    if (!mci_sel)
        return;
    sqe = sq_ended();
    for (k = 0; k < NMCI; k++) {
        struct mdev FAR *d = &C->d[k];
        if (d->used && d->mode == 3 && S->mr_end) {    /* TO erreicht,  */
            BYTE full = S->mr_end == 2;                /* Platte voll   */
            mr_stop();
            d->mode = 0;
            if (d->pend) {
                d->pend = 0;
                notify(k + 1, d->nwnd, full ? MCI_NOTIFY_FAILURE : MCI_NOTIFY_SUCCESSFUL);
            }
            continue;
        }
        if (!d->used || d->mode != 1)
            continue;
        if (d->type == T_CD) {              /* Laufwerk fertig?          */
            struct cdst FAR *c = CD;
            cd_stat(0);
            if (c->ast == 0x11 || c->ast == 0x12 ||
                (c->ast != 0x13 && c->ast != 0x14 && (WORD)(mm_qticks() - c->ptick) < 300))
                continue;
            c->cpos = c->ast == 0x13 ? d->to : c->apos;
            d->mode = 0;
            if (d->pend) {
                d->pend = 0;
                notify(k + 1, d->nwnd, c->ast == 0x14 ? MCI_NOTIFY_FAILURE : MCI_NOTIFY_SUCCESSFUL);
            }
            continue;
        }
        if (d->type == T_SEQ && !sqe && !sq_playing()) {
            d->mode = 0;                    /* midiOutOpen nahm die Karte */
            d_abort(k + 1, MCI_NOTIFY_ABORTED);
            continue;
        }
        avu(d);
        if (d->type == T_AVI ? av_playing() : d->type == T_WAVE ? (mw_playing() || !S->mw_done) : !sqe)
            continue;
        if (d->type == T_WAVE)
            S->mw_done = 0;
        d->mode = 0;
        if (d->pend) {
            d->pend = 0;
            notify(k + 1, d->nwnd, MCI_NOTIFY_SUCCESSFUL);
        }
        if (d->autoclose)
            d_close(k + 1);
    }
}
void mci_task_end(int t)
{
    WORD k;
    if (!mci_sel)
        return;
    for (k = 0; k < NMCI; k++)
        if (C->d[k].used && C->d[k].task == t) {
            C->d[k].pend = 0;
            d_close(k + 1);
        }
}

WORD API mciGetDeviceID(LPCSTR name)
{
    WORD k;
    if (!mci_sel || !name)
        return 0;
    if (ieq(name, kwget(s_kw, K_ALL)))
        return MCI_ALL_DEVICE_ID;
    /* Namen gelten wie unter Windows je Programm: zwei Programme
     * duerfen denselben Alias benutzen (z. B. zwei Medienwiedergaben) */
    for (k = 0; k < NMCI; k++)
        if (C->d[k].used && C->d[k].task == own_task() &&
            (ieq(C->d[k].alias, name) || ieq(C->d[k].elem, name)))
            return k + 1;
    return 0;
}

BOOL API mciGetErrorString(DWORD err, LPSTR buf, WORD n)
{
    WORD i;
    if (!buf || !n)
        return 0;
    if ((WORD)err < MCIERR_BASE)
        return !mm_errtext((WORD)err, buf, n);
    for (i = 0; etab[i].e && etab[i].e != (WORD)err; i++)
        ;
    fstrncpy(buf, etab[i].t, n);
    return etab[i].e != 0;
}

/* ---- mciSendString --------------------------------------------------------- */
static void split(void)
{
    char FAR *s = C->cmd;
    C->ntok = 0;
    for (;;) {
        WORD n = 0;
        char q = 0;
        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s || C->ntok == 16)
            break;
        if (*s == '"')
            q = *s++;
        while (*s && (q ? *s != q : (*s != ' ' && *s != '\t'))) {
            if (n < MPATH - 1)
                C->tok[C->ntok][n++] = *s;
            s++;
        }
        if (q && *s)
            s++;
        C->tok[C->ntok++][n] = 0;
    }
}
static int tokis(WORD i, int k) { return i < C->ntok && ieq(C->tok[i], kwget(s_kw, k)); }
static int num(WORD i, DWORD FAR *v)
{
    const char FAR *s;
    DWORD x = 0;
    WORD f = 0, sh = 0;
    if (i >= C->ntok)
        return 0;
    s = C->tok[i];
    if (!*s)
        return 0;
    for (; *s; s++) {                   /* auch MSF/TMSF "1:02:03": je    */
        if (*s == ':' && sh < 24) {     /* Feld ein Byte                  */
            x |= (DWORD)(BYTE)f << sh;
            sh += 8;
            f = 0;
            continue;
        }
        if (*s < '0' || *s > '9')
            return 0;
        if (sh)
            f = f * 10 + (*s - '0');
        else
            x = x * 10 + (*s - '0');
    }
    if (sh)
        x |= (DWORD)(BYTE)f << sh;
    *v = x;
    return 1;
}
static void put_num(LPSTR r, WORD n, DWORD v)
{
    char b[12];
    int i = 11;
    b[11] = 0;
    do {
        b[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v && i);
    fstrncpy(r, b + i, n);
}
/* Woerter ab i zu einem Ausdruck zusammenfassen (bis 3) und in t suchen */
static int phrase(const char __far *t, WORD i)
{
    WORD w, k;
    for (w = 3; w >= 1; w--) {
        if (i + w > C->ntok)
            continue;
        C->tmp[0] = 0;
        for (k = 0; k < w; k++) {
            WORD l = fstrlen(C->tmp);
            if (k)
                C->tmp[l++] = ' ';
            fstrncpy(C->tmp + l, C->tok[i + k], sizeof(C->tmp) - l);
        }
        if ((k = kwfind(t, C->tmp)) != (WORD)-1)
            return k;
    }
    return -1;
}

static WORD mcs_auto;                   /* von mciSendString1 geoeffnet  */
static DWORD mciSendString1(LPCSTR cmd, LPSTR ret, WORD rn, WORD wnd)
{
    int c, x;
    WORD id, i = 2, msg;
    DWORD fl = 0, r, v;
    DWORD FAR *p;
    if (ret && rn)
        ret[0] = 0;
    if (!cmd || !mci_init())
        return MCIERR_OUT_OF_MEMORY;
    fstrncpy(C->cmd, cmd, sizeof(C->cmd));
    split();
    if (!C->ntok)
        return MCIERR_MISSING_COMMAND_STRING;
    if (C->ntok < 2)
        return MCIERR_MISSING_DEVICE_NAME;
    c = kwfind(s_cmds, C->tok[0]);
    if (c < 0)
        return MCIERR_UNRECOGNIZED_COMMAND;
    msg = cmd_msg[c];
    p = C->parms;
    fmemset(p, 0, sizeof(C->parms));
    p[0] = wnd;
    /* nachgestellte notify/wait gelten fuer jeden Befehl */
    while (C->ntok > 2 && (tokis(C->ntok - 1, K_NOTIFY) || tokis(C->ntok - 1, K_WAIT))) {
        fl |= tokis(C->ntok - 1, K_NOTIFY) ? MCI_NOTIFY : MCI_WAIT;
        C->ntok--;
    }
    if (msg == MCI_SOUND) {
        p[1] = (DWORD)(LPCSTR)C->tok[1];
        return mci_cmd(0, msg, fl | MCI_SOUND_NAME, p);
    }
    if (msg == MCI_SYSINFO) {
        x = kwfind(s_types, C->tok[1]);
        p[4] = x == 0 ? MCI_DEVTYPE_WAVEFORM_AUDIO : x == 1 ? MCI_DEVTYPE_SEQUENCER :
               x == 2 ? MCI_DEVTYPE_CD_AUDIO : x == 3 ? MCI_DEVTYPE_DIGITAL_VIDEO : 0;
        if (x < 0 && !tokis(1, K_ALL))
            return MCIERR_INVALID_DEVICE_NAME;
        p[1] = (DWORD)(LPSTR)C->out;
        p[2] = sizeof(C->out);
        for (; i < C->ntok; i++)
            if (tokis(i, K_QUANTITY)) fl |= MCI_SYSINFO_QUANTITY;
            else if (tokis(i, K_OPEN)) fl |= MCI_SYSINFO_OPEN;
            else if (tokis(i, K_NAME) && num(i + 1, &v)) fl |= MCI_SYSINFO_NAME, p[3] = v, i++;
            else if (tokis(i, K_INSTALLNAME)) fl |= MCI_SYSINFO_INSTALLNAME, p[3] = 1;
            else return MCIERR_UNRECOGNIZED_KEYWORD;
        r = mci_cmd(MCI_ALL_DEVICE_ID, msg, fl, p);
        if (!r && ret && rn) {
            if (fl & MCI_SYSINFO_QUANTITY)
                put_num(ret, rn, *(DWORD FAR *)C->out);
            else
                fstrncpy(ret, C->out, rn);
        }
        return r;
    }
    if (msg == MCI_OPEN) {
        /* Geraet: Typ, Datei oder Typ!Datei */
        char FAR *bang = 0, FAR *s;
        for (s = C->tok[1]; *s; s++)
            if (*s == '!')
                bang = s;
        if (bang) {
            *bang = 0;
            p[2] = (DWORD)(LPCSTR)C->tok[1];
            p[3] = (DWORD)(LPCSTR)(bang + 1);
            fl |= MCI_OPEN_TYPE | MCI_OPEN_ELEMENT;
        } else if (kwfind(s_types, C->tok[1]) >= 0) {
            p[2] = (DWORD)(LPCSTR)C->tok[1];
            fl |= MCI_OPEN_TYPE;
        } else {
            p[3] = (DWORD)(LPCSTR)C->tok[1];
            fl |= MCI_OPEN_ELEMENT;
        }
        for (; i < C->ntok; i++)
            if (tokis(i, K_TYPE) && i + 1 < C->ntok) {
                p[2] = (DWORD)(LPCSTR)C->tok[++i];
                fl |= MCI_OPEN_TYPE;
            } else if (tokis(i, K_ALIAS) && i + 1 < C->ntok) {
                p[4] = (DWORD)(LPCSTR)C->tok[++i];
                fl |= MCI_OPEN_ALIAS;
            } else if (tokis(i, K_SHAREABLE))
                fl |= MCI_OPEN_SHAREABLE;
            else if (tokis(i, K_STYLE) && i + 1 < C->ntok) {    /* avivideo */
                x = kwfind(s_wins, C->tok[++i]);
                if (x < 0 && !num(i, &v))
                    return MCIERR_BAD_INTEGER;
                p[5] = x == 0 ? 0x40000000UL : x == 1 ? 0x80000000UL :
                       x == 2 ? 0x00CF0000UL : v;
                fl |= MCI_DGV_OPEN_WS;
            } else if (tokis(i, K_PARENT) && num(i + 1, &v)) {
                p[6] = v;
                fl |= MCI_DGV_OPEN_PARENT;
                i++;
            } else
                return MCIERR_UNRECOGNIZED_KEYWORD;
        r = mci_cmd(0, msg, fl, p);
        if (r == MCIERR_EXTENSION_NOT_FOUND)    /* als Text heisst es so  */
            r = MCIERR_INVALID_DEVICE_NAME;
        if (!r && ret && rn)
            put_num(ret, rn, *((WORD FAR *)&p[1]));
        return r;
    }
    /* Geraet suchen, sonst als Datei selbst oeffnen (wird danach zu) */
    id = mciGetDeviceID(C->tok[1]);
    if (!id) {
        /* auch "status cdaudio mode", "capability waveaudio can play" */
        int dt = kwfind(s_types, C->tok[1]) >= 0;
        if (!dt && !type_of_file(C->tok[1]))
            return MCIERR_INVALID_DEVICE_NAME;
        C->parms[dt ? 2 : 3] = (DWORD)(LPCSTR)C->tok[1];
        r = mci_cmd(0, MCI_OPEN, dt ? MCI_OPEN_TYPE : MCI_OPEN_ELEMENT, C->parms);
        if (r)
            return r;
        id = *((WORD FAR *)&C->parms[1]);
        DEV(id)->autoclose = 1;
        mcs_auto = id;
        fmemset(p, 0, sizeof(C->parms));
        p[0] = wnd;
    }
    switch (msg) {
    case MCI_PLAY:
        for (; i < C->ntok; i++)
            if (tokis(i, K_FROM) || tokis(i, K_TO)) {
                x = tokis(i, K_FROM) ? 1 : 2;
                if (!num(++i, &v))
                    return MCIERR_BAD_INTEGER;
                p[x] = v;
                fl |= x == 1 ? MCI_FROM : MCI_TO;
            }
            else if (tokis(i, K_REPEAT)) fl |= MCI_DGV_PLAY_REPEAT;
            else if (tokis(i, K_REVERSE)) fl |= MCI_DGV_PLAY_REVERSE;
            else if (tokis(i, K_FULLSCREEN)) fl |= MCI_AVI_PLAY_FULLSCREEN;
            else if (tokis(i, K_WINDOW)) fl |= MCI_AVI_PLAY_WINDOW;
            else return MCIERR_UNRECOGNIZED_KEYWORD;
        break;
    case MCI_STEP:
        for (; i < C->ntok; i++)
            if (tokis(i, K_BY) && num(i + 1, &v)) p[1] = v, fl |= MCI_DGV_STEP_FRAMES, i++;
            else if (tokis(i, K_REVERSE)) fl |= MCI_DGV_STEP_REVERSE;
            else return MCIERR_UNRECOGNIZED_KEYWORD;
        break;
    case MCI_CUE:
    case MCI_REALIZE:
        break;                                  /* Zusaetze ohne Wirkung  */
    case MCI_SETAUDIO:
        for (; i < C->ntok; i++)
            if (tokis(i, K_ON)) fl |= MCI_SET_ON;
            else if (tokis(i, K_OFF)) fl |= MCI_SET_OFF;
        break;
    case MCI_WINDOW: {
        WORD FAR *w = (WORD FAR *)p;
        for (; i < C->ntok; i++)
            if (tokis(i, K_HANDLE) && tokis(i + 1, K_DEFAULT)) w[2] = 0, fl |= MCI_DGV_WINDOW_HWND, i++;
            else if (tokis(i, K_HANDLE) && num(i + 1, &v)) w[2] = (WORD)v, fl |= MCI_DGV_WINDOW_HWND, i++;
            else if (tokis(i, K_STATE) && (x = phrase(s_show, i + 1)) >= 0) {
                w[4] = s_swv[x];
                fl |= MCI_DGV_WINDOW_STATE;
                while (i + 1 < C->ntok && !tokis(i + 1, K_TEXT) && !tokis(i + 1, K_HANDLE))
                    i++;
            } else if (tokis(i, K_TEXT) && i + 1 < C->ntok)
                p[3] = (DWORD)(LPCSTR)C->tok[++i], fl |= MCI_DGV_WINDOW_TEXT;
            else return MCIERR_UNRECOGNIZED_KEYWORD;
        break;
    }
    case MCI_PUT:
    case MCI_WHERE:
    case MCI_UPDATE: {
        WORD FAR *w = (WORD FAR *)p;
        for (; i < C->ntok; i++)
            if (tokis(i, K_DEST) || tokis(i, K_VIDEO)) fl |= MCI_DGV_PUT_DESTINATION;
            else if (tokis(i, K_SOURCE)) fl |= MCI_DGV_PUT_SOURCE;
            else if (tokis(i, K_WINDOW)) fl |= MCI_DGV_PUT_WINDOW;
            else if (tokis(i, K_HDC) && num(i + 1, &v)) w[6] = (WORD)v, fl |= MCI_DGV_UPDATE_HDC, i++;
            else if (tokis(i, K_AT) && i + 4 < C->ntok) {
                for (x = 0; x < 4; x++)
                    if (!num(i + 1 + x, &v))
                        return MCIERR_BAD_INTEGER;
                    else
                        w[2 + x] = (WORD)v;
                fl |= MCI_DGV_RECT;
                i += 4;
            } else return MCIERR_UNRECOGNIZED_KEYWORD;
        break;
    }
    case MCI_SEEK:
        if (tokis(i, K_TO) && tokis(i + 1, K_START)) fl |= MCI_SEEK_TO_START;
        else if (tokis(i, K_TO) && tokis(i + 1, K_END)) fl |= MCI_SEEK_TO_END;
        else if (tokis(i, K_TO) && num(i + 1, &v)) p[1] = v, fl |= MCI_TO;
        else if (tokis(i, K_TO)) return MCIERR_BAD_INTEGER;
        else return MCIERR_MISSING_PARAMETER;
        break;
    case MCI_STATUS:
        if (i >= C->ntok)
            return MCIERR_MISSING_PARAMETER;
        x = phrase(s_items, i);
        if (x < 0)
            return MCIERR_UNRECOGNIZED_KEYWORD;
        fl |= MCI_STATUS_ITEM;
        p[2] = x <= 7 ? x + 1 : x == 15 || x == 16 ? 0x4001 : x == 17 ? 0x4003 :
               x == 18 ? 0x400E : x == 19 ? 0x4004 : x >= 9 ? 0x4001 + (x - 9) : 2;
        if (x == 8)
            fl |= MCI_STATUS_START;
        for (i++; i < C->ntok; i++)             /* "... track n" (CD)     */
            if (tokis(i, K_TRACK) && num(i + 1, &v)) p[3] = v, fl |= MCI_TRACK, i++;
        break;
    case MCI_GETDEVCAPS:
        x = phrase(s_caps, i);
        if (x < 0)
            return MCIERR_BAD_CONSTANT;
        fl |= MCI_GETDEVCAPS_ITEM;
        p[2] = x + 1;
        break;
    case MCI_SET:
        if (tokis(i, K_TIME) && tokis(i + 1, K_FORMAT) && i + 2 < C->ntok) {
            x = kwfind(s_fmts, C->tok[i + 2]);
            if (x < 0)
                return MCIERR_BAD_CONSTANT;
            p[1] = x <= 1 ? MCI_FORMAT_MILLISECONDS : x == 2 ? MCI_FORMAT_BYTES :
                   x == 3 ? MCI_FORMAT_SAMPLES : x == 4 ? MCI_FORMAT_MSF :
                   x == 5 ? MCI_FORMAT_TMSF : MCI_FORMAT_FRAMES;
            fl |= MCI_SET_TIME_FORMAT;
        } else if (tokis(i, K_DOOR) && tokis(i + 1, K_OPEN))
            fl |= MCI_SET_DOOR_OPEN;
        else if (tokis(i, K_DOOR) && tokis(i + 1, K_CLOSED))
            fl |= MCI_SET_DOOR_CLOSED;
        else if (tokis(i, K_AUDIO)) {           /* audio [all] on|off     */
            for (; i < C->ntok; i++)
                if (tokis(i, K_ON)) fl |= MCI_SET_AUDIO | MCI_SET_ON;
                else if (tokis(i, K_OFF)) fl |= MCI_SET_AUDIO | MCI_SET_OFF;
        }
        else {                                  /* Wave-Format, mehrere   */
            WORD FAR *w = (WORD FAR *)p;
            if (i >= C->ntok)
                return MCIERR_MISSING_PARAMETER;
            while (i < C->ntok) {
                x = phrase(s_wset, i);
                if (x < 0)
                    return MCIERR_UNRECOGNIZED_KEYWORD;
                i += x == 0 ? 2 : 1;
                if (x == 0 && tokis(i, K_PCM))
                    v = 1;
                else if (!num(i, &v))
                    return MCIERR_BAD_INTEGER;
                i++;
                fl |= MCI_WAVE_SET_FORMATTAG << x;
                if (x == 0) w[10] = (WORD)v;
                else if (x == 1) w[12] = (WORD)v;
                else if (x == 2) p[7] = v;
                else if (x == 3) p[8] = v;
                else if (x == 4) w[18] = (WORD)v;
                else w[20] = (WORD)v;
            }
        }
        break;
    case MCI_RECORD:
        for (; i < C->ntok; i++)
            if (tokis(i, K_FROM) || tokis(i, K_TO)) {
                x = tokis(i, K_FROM) ? 1 : 2;
                if (!num(++i, &v))
                    return MCIERR_BAD_INTEGER;
                p[x] = v;
                fl |= x == 1 ? MCI_FROM : MCI_TO;
            }
            else if (!tokis(i, K_INSERT) && !tokis(i, K_OVERWRITE))
                return MCIERR_UNRECOGNIZED_KEYWORD;
        break;
    case MCI_SAVE:
        if (i >= C->ntok)
            return MCIERR_MISSING_PARAMETER;
        p[1] = (DWORD)(LPCSTR)C->tok[i];
        fl |= MCI_SAVE_FILE;
        break;
    case MCI_INFO:
        p[1] = (DWORD)(LPSTR)C->out;
        p[2] = sizeof(C->out);
        if (tokis(i, K_FILE)) fl |= MCI_INFO_FILE;
        else if (tokis(i, K_PRODUCT)) fl |= MCI_INFO_PRODUCT;
        else if (tokis(i, K_IDENTITY)) fl |= MCI_INFO_MEDIA_IDENTITY;
        else if (tokis(i, K_UPC)) fl |= MCI_INFO_MEDIA_UPC;
        else return MCIERR_MISSING_PARAMETER;
        break;
    default:
        if (i < C->ntok)
            return MCIERR_UNRECOGNIZED_KEYWORD;
    }
    C->cdfmt = 0;
    r = mci_cmd(id, msg, fl, p);
    if (r == MCIERR_BAD_TIME_FORMAT)
        r = MCIERR_BAD_CONSTANT;                /* als Text heisst es so  */
    if (r || !ret || !rn)
        return r;
    if (msg == MCI_INFO)
        fstrncpy(ret, C->out, rn);
    else if (msg == MCI_STATUS) {
        v = p[1];
        if (p[2] == 4)
            fstrncpy(ret, kwget(s_modes, (WORD)v - MCI_MODE_NOT_READY), rn);
        else if (p[2] == 5 || p[2] == 7)
            fstrncpy(ret, kwget(s_bool, v != 0), rn);
        else if (p[2] == 6)
            fstrncpy(ret, kwget(s_fmts, v == MCI_FORMAT_BYTES ? 2 : v == MCI_FORMAT_SAMPLES ? 3 :
                                        v == MCI_FORMAT_MSF ? 4 : v == MCI_FORMAT_TMSF ? 5 :
                                        v == MCI_FORMAT_FRAMES ? 6 : 0), rn);
        else if (C->cdfmt) {                    /* "mm:ss:ff", "tt:mm:ss:ff" */
            WORD k, n = C->cdfmt == MCI_FORMAT_TMSF ? 4 : 3, b;
            char FAR *o = C->tmp;
            for (k = 0; k < n; k++) {
                b = (BYTE)(v >> (8 * k));
                if (k)
                    *o++ = ':';
                *o++ = (char)('0' + b / 10 % 10);
                *o++ = (char)('0' + b % 10);
            }
            *o = 0;
            fstrncpy(ret, C->tmp, rn);
        } else if (p[2] == 0x4001 && (v == MCI_CDA_TRACK_AUDIO || v == MCI_CDA_TRACK_OTHER))
            fstrncpy(ret, kwget(s_cdtt, v == MCI_CDA_TRACK_OTHER), rn);
        else if (x == 9 && v == 1)              /* format tag             */
            fstrncpy(ret, kwget(s_kw, K_PCM), rn);
        else
            put_num(ret, rn, v);
    } else if (msg == MCI_GETDEVCAPS) {
        if (p[2] == 4)
            fstrncpy(ret, kwget(s_types, p[1] == MCI_DEVTYPE_SEQUENCER ? 1 :
                                         p[1] == MCI_DEVTYPE_CD_AUDIO ? 2 :
                                         p[1] == MCI_DEVTYPE_DIGITAL_VIDEO ? 3 : 0), rn);
        else
            fstrncpy(ret, kwget(s_bool, p[1] != 0), rn);
    } else if (msg == MCI_WHERE) {              /* "x y Breite Hoehe"     */
        WORD FAR *w = (WORD FAR *)p, k, l = 0;
        for (k = 0; k < 4 && l + 7 < rn; k++) {
            if (k)
                ret[l++] = ' ';
            put_num(ret + l, rn - l, w[2 + k]);
            l = fstrlen(ret);
        }
    }
    return 0;
}
static DWORD mciSendString_u(LPCSTR cmd, LPSTR ret, WORD rn, WORD wnd)
{
    DWORD r;
    mcs_auto = 0;
    r = mciSendString1(cmd, ret, rn, wnd);
    /* selbst geoeffnet und nicht am Spielen: gleich wieder zu */
    if (mcs_auto && DEV(mcs_auto)->used && DEV(mcs_auto)->mode != 1 && DEV(mcs_auto)->mode != 3)
        d_close(mcs_auto);
    return r;
}
DWORD API mciSendString(LPCSTR cmd, LPSTR ret, WORD rn, WORD wnd)
{
    DWORD r;
    mm_lock();
    r = mciSendString_u(cmd, ret, rn, wnd);
    mm_unlock();
    return r;
}

BOOL API mciExecute(LPCSTR cmd)
{
    DWORD r = mciSendString(cmd, 0, 0, 0);
    if (r) {
        mciGetErrorString(r, C->tmp, sizeof(C->tmp));
        MessageBox(0, C->tmp, s_mci, 0x30);
        return 0;
    }
    return 1;
}
BOOL  API mciSetYieldProc(WORD id, DWORD proc, DWORD data) { (void)id; (void)proc; (void)data; return 1; }
DWORD API mciGetYieldProc(WORD id, DWORD FAR *data) { (void)id; if (data) *data = 0; return 0; }
WORD  API mciGetCreatorTask(WORD id)
{
    return mci_sel && id && id <= NMCI && DEV(id)->used ? th_sel(DEV(id)->task + 1) : 0;
}
