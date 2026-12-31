/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: gemeinsame Teile von mmsystem.c (Wave, sndPlaySound),
 * mmio.c, mmmidi.c (midiOut, FM, Sequenzer) und mci.c.
 */
#ifndef MM_H
#define MM_H
#include "gui.h"


#define MMSYSERR_NOERROR        0
#define MMSYSERR_ERROR          1
#define MMSYSERR_BADDEVICEID    2
#define MMSYSERR_ALLOCATED      4
#define MMSYSERR_INVALHANDLE    5
#define MMSYSERR_NODRIVER       6
#define MMSYSERR_NOMEM          7
#define MMSYSERR_NOTSUPPORTED   8
#define MMSYSERR_INVALFLAG      10
#define MMSYSERR_INVALPARAM     11
#define WAVERR_BADFORMAT        32
#define WAVERR_STILLPLAYING     33
#define WAVERR_UNPREPARED       34

#define WHDR_DONE       0x01
#define WHDR_PREPARED   0x02
#define WHDR_BEGINLOOP  0x04
#define WHDR_ENDLOOP    0x08
#define WHDR_INQUEUE    0x10

#define WAVE_FORMAT_QUERY   0x0001
#define CALLBACK_TYPEMASK   0x00070000UL
#define CALLBACK_WINDOW     0x00010000UL
#define CALLBACK_TASK       0x00020000UL
#define CALLBACK_FUNCTION   0x00030000UL

#define MM_WOM_OPEN     0x3BB
#define MM_WOM_CLOSE    0x3BC
#define MM_WOM_DONE     0x3BD

#define SND_ASYNC       0x0001
#define SND_NODEFAULT   0x0002
#define SND_MEMORY      0x0004
#define SND_LOOP        0x0008
#define SND_NOSTOP      0x0010

#define HWO             0x0B01          /* das eine Wave-Geraet          */
#define NCB             24              /* Funktionsrueckrufe, die warten */
#define SBUF            4096            /* Lesepuffer fuer sndPlaySound  */
#define HWI             0x0B02          /* das eine Aufnahmegeraet       */
#define NWID            8               /* fertige Aufnahmepuffer        */
#define MM_WIM_OPEN     0x3BE
#define MM_WIM_CLOSE    0x3BF
#define MM_WIM_DATA     0x3C0

typedef struct wavehdr {
    char FAR *lpData;
    DWORD dwBufferLength, dwBytesRecorded, dwUser, dwFlags, dwLoops;
    struct wavehdr FAR *lpNext;
    DWORD reserved;                     /* hier: Takt, ab dem er fertig ist */
} WAVEHDR;
typedef WAVEHDR FAR *LPWAVEHDR;
typedef struct {
    WORD  wFormatTag, nChannels;
    DWORD nSamplesPerSec, nAvgBytesPerSec;
    WORD  nBlockAlign, wBitsPerSample;
} PCMWAVEFORMAT;

typedef struct {                        /* WAVEFORMATEX samt Anhang      */
    PCMWAVEFORMAT f;
    WORD  cb;
    BYTE  x[32];
} WAVEFMT;
#define WAVEFMTN(p) ((p)->f.wFormatTag == 1 ? 16 : 18 + ((p)->cb < 32 ? (p)->cb : 32))

/* MCI waveaudio (Besitzer 3): geladene Datei, Stellen in Byte der Daten.
   Je offenem Geraet einmal (mci.c): S->w gehoert dem, das am Zug ist */
struct mwst {
    BYTE  done;                         /* Wiedergabe am Ende angekommen  */
    BYTE  ron, rend, rtmp;              /* nimmt auf, TO erreicht, Datei = Zwischendatei */
    WORD  fh;
    WAVEFMT x;
    DWORD dstart, dlen;
    DWORD pos;                          /* Stelle, wenn angehalten        */
    DWORD base, to;                     /* Start und Ende der Wiedergabe  */
    WORD  rfh;                          /* Aufnahme                       */
    DWORD rlen, rto;                    /* Byte der Daten                 */
    PCMWAVEFORMAT rf;                   /* Format fuer die naechste Aufnahme */
    char  rpath[264];
};
#define mw_done w.done
#define mw_fh   w.fh
#define mw_x    w.x
#define mw_f    w.x.f
#define mw_dstart w.dstart
#define mw_dlen w.dlen
#define mw_pos  w.pos
#define mw_base w.base
#define mw_to   w.to
#define mr_on   w.ron
#define mr_end  w.rend
#define mr_tmp  w.rtmp
#define mr_fh   w.rfh
#define mr_len  w.rlen
#define mr_to   w.rto
#define mr_f    w.rf
#define mr_path w.rpath
/* MCI sequencer, ebenso (mmmidi.c) */
#define NTRK    32
struct trk { WORD pos, end; DWORD next; BYTE rs, done; };
struct sqst {
    WORD  fsel;                         /* Datei                          */
    WORD  fsize;
    WORD  div;                          /* Ticks je Viertel               */
    BYTE  smpte;                        /* div = Ticks je Sekunde         */
    DWORD lenus;                        /* Laenge in Mikrosekunden        */
    BYTE  ntrk, play, ended;
    struct trk t[NTRK];
    DWORD tick, us, tempo;              /* Stand der Auswertung           */
    DWORD t0;                           /* timeGetTime bei Stelle 0       */
    DWORD pos;                          /* Stelle (ms), wenn angehalten   */
    DWORD to;                           /* Ende der Wiedergabe (ms)       */
};

struct mmcb { BYTE t; DWORD fn; WORD h, msg; DWORD inst, p1, p2; };
struct mmst {
    /* Strom zur Karte: 0 frei, 1 waveOut, 2 sndPlaySound */
    BYTE  owner;
    WORD  rate;
    BYTE  ch, bits;
    WORD  align;
    DWORD bps;                          /* Bytes je Sekunde (zur Karte)  */
    DWORD cap;                          /* Vorrat im Treiber             */
    DWORD backlog;                      /* geschaetzt noch nicht gespielt */
    DWORD rem;                          /* Rest unter einem Takt (Byte*100) */
    WORD  last;                         /* DosQTicks beim letzten Pumpen */
    /* verdichtet (6.9, mmdec.c): written zaehlt Byte des Rufers, pcmw die
       zur Karte, backlog und bps gelten immer fuer die Karte */
    BYTE  dec;                          /* Strom laeuft ueber den Dekoder */
    WORD  pend;                         /* fertiger Ton, der noch wartet  */
    WORD  cin;                          /* Eingabe, noch nicht dekodiert  */
    DWORD pcmw;
    DWORD cbps;                         /* Byte je Sekunde beim Rufer     */
    /* waveOut */
    BYTE  wo_open, paused;
    int   wo_task;
    DWORD cb, inst, woflags;
    LPWAVEHDR head, tail, wr;           /* Schlange, gerade geschrieben  */
    DWORD wpos, loops;
    LPWAVEHDR loopstart;
    DWORD written;
    /* sndPlaySound */
    BYTE  snd, sloop, smem;
    WORD  fh;
    DWORD dstart, dlen, dleft;
    const BYTE FAR *mp;                 /* SND_MEMORY: Daten             */
    int   smtask;                       /* ... gehoeren diesem Programm  */
    WORD  bpos, blen;
    DWORD seekpos;
    char  path[264];
    char  prof[264];
    struct mwst w;                      /* MCI waveaudio: Geraet am Zug   */
    /* waveIn (6.6): Schlange der Puffer, fertige warten auf MM_WIM_DATA */
    BYTE  wi_open, wi_run, wi_dn;
    int   wi_task;
    DWORD wi_cb, wi_inst, wi_flags;
    LPWAVEHDR wi_head, wi_tail;
    LPWAVEHDR wi_dq[NWID];
    DWORD wi_bytes;                     /* aufgenommen (waveInGetPosition) */
    PCMWAVEFORMAT wi_f;
    /* MCI waveaudio nimmt auf (record): ueber waveIn in eine Zwischendatei */
    BYTE  wi_mci;                       /* waveIn gehoert MCI            */
    WORD  mr_sel;
    WAVEHDR mr_h[2];
    /* midiIn (6.8, midiin.c) */
    BYTE  mi_open, mi_run;
    int   mi_task;
    DWORD mi_t0;                        /* timeGetTime bei midiInStart   */
    struct mmcb q[NCB];
    BYTE  qn;
    BYTE  buf[SBUF];
};
extern WORD mm_sel;
#define S ((struct mmst FAR *)MKFP(mm_sel, 0))


#define MM_MOM_OPEN     0x3C7
#define MM_MOM_CLOSE    0x3C8
#define MM_MOM_DONE     0x3C9
#define MM_MCINOTIFY    0x3B9

/* mmsystem.c */
int   mm_init(void);
void  mm_lock(void);                    /* Tonthread: gemeinsamer Zustand */
void  mm_unlock(void);
WORD  mm_lkfree(void);                  /* MCI_WAIT: Sperre abgeben ...  */
void  mm_lkback(WORD depth);             /* ... und wiedernehmen          */
WORD  mm_qticks(void);
WORD  mm_caps(void);
WORD  mm_errtext(WORD e, LPSTR buf, WORD n);
void  mm_cbfire(DWORD cb, DWORD flags, int t, WORD h, WORD msg, DWORD inst, DWORD p1);
void  mm_cbcall(DWORD fn, WORD h, WORD msg, DWORD inst, DWORD p1, DWORD p2, int t);
void  mm_cbopen(DWORD cb, DWORD flags, WORD h, WORD msg, DWORD inst);
WORD  mw_load(LPCSTR path);
void  mw_unload(void);
WORD  mw_play(DWORD from, DWORD to);
void  mw_halt(void);
DWORD mw_where(void);
void  mw_seek(DWORD b);
DWORD API timeGetTime(void);
int   mw_playing(void);
WORD  mr_record(DWORD to);              /* MCI record: anhaengen bzw. neu */
void  mr_stop(void);
void  mr_new(void);                     /* "open new": leere Aufnahme    */
void  mr_discard(void);                 /* Zwischendatei weg             */
WORD  mr_save(LPCSTR path, LPCSTR von);  /* von = geladene Datei          */
void  mw_swap(struct mwst FAR *alt, struct mwst FAR *neu);
WORD  mm_fmtchk(const PCMWAVEFORMAT FAR *f); /* 0 = PCM, das die Karte kann */
WORD  API waveInGetNumDevs(void);
/* Strom zur Karte fuer avi.c (Besitzer 4) */
int   mm_stopen(const WAVEFMT FAR *f, BYTE who);
void  mm_stclose(void);
void  mm_stclock(void);
WORD  mm_stwrite(WORD sel, WORD off, WORD n);
WORD  mm_fmtany(const WAVEFMT FAR *f);  /* 0 = PCM oder ein Dekoder da   */
DWORD mm_stms(void);                    /* gespielt seit mm_stopen       */
int   mm_stidle(void);                  /* keine Daten mehr: verklungen? */
/* mmdec.c: Dekoder (WAVEDEC.DLL), immer mit der Sperre */
WORD  dec_can(const WAVEFMT FAR *f);
DWORD dec_avg(const WAVEFMT FAR *f);     /* Byte je Sekunde               */
WORD  dec_open(const WAVEFMT FAR *f);
WORD  dec_put(WORD sel, WORD off, WORD n);
WORD  dec_get(WORD FAR *sel, WORD FAR *off);
void  dec_take(WORD n);
void  dec_op(WORD fn);                  /* WD_LAST, WD_FLUSH             */
void  dec_drop(void);                   /* Dekoder weg, wenn er nicht spielt */
/* avi.c: AVI-Wiedergabe fuer MCI avivideo (eine Datei zur Zeit) */
WORD  av_open(LPCSTR path, DWORD style, int use_style, HWND parent);
void  av_close(void);
void  av_use(WORD s);                  /* Film waehlen (mdev.av)         */
WORD  av_cur(void);
int   av_feed(void);                    /* Tonthread: Ton nachschieben   */
void  av_tick(void);                    /* Hauptschleife: Bild zeigen    */
DWORD av_frames(void);
DWORD av_usf(void);                     /* Mikrosekunden je Bild         */
int   av_playing(void);
DWORD av_where(void);
HWND  av_hwnd(void);
WORD  av_hpal(void);
void  av_size(WORD FAR *w, WORD FAR *h);
WORD  av_play(DWORD from, DWORD to, int loop);
void  av_halt(void);
void  av_seek(DWORD f);
void  av_window(HWND h);
void  av_state(short cmd);
void  av_text(LPCSTR t);
void  av_mute(int on);
void  av_put(WORD what, const RECT FAR *r);
void  av_rect(WORD what, RECT FAR *r);
void  av_update(HDC hd, const RECT FAR *r);
void  av_step(long n);
/* mmmidi.c */
WORD  md_ndev(void);
WORD  md_open(WORD dev, BYTE who);
void  md_close(void);
void  md_short(DWORD m);
void  md_reset(void);
WORD  sq_load(LPCSTR path);
void  sq_unload(void);
DWORD sq_length(void);
WORD  sq_play(DWORD from, DWORD to);
void  sq_halt(void);
DWORD sq_where(void);
void  sq_seek(DWORD ms);
int   sq_playing(void);
int   sq_pump(void);                    /* 1 = gerade am Ende angekommen */
void  sq_swap(struct sqst FAR *alt, struct sqst FAR *neu);
int   sq_ended(void);                   /* seit der letzten Frage am Ende */
void  md_task_end(int t);
void  md_task_move(int t, int p);
WORD  mi_start(void);                   /* MIDI-Eingang: Anschluss auf/zu */
void  mi_stop(void);
void  mi_feed(void);                    /* Tonthread: Bytes abholen       */
int   mi_get(BYTE FAR *b, DWORD FAR *t); /* ... und herausnehmen (t: ms)  */
void  mi_pump(void);                    /* midiin.c: Nachrichten daraus   */
/* mci.c */
void  mci_poll(void);
void  mci_task_end(int t);
/* mmio.c */
void  mmio_task_end(int t);

#define MCIERR_BASE                 256
#define MCIERR_INVALID_DEVICE_ID    (MCIERR_BASE + 1)
#define MCIERR_UNRECOGNIZED_KEYWORD (MCIERR_BASE + 3)
#define MCIERR_UNRECOGNIZED_COMMAND (MCIERR_BASE + 5)
#define MCIERR_HARDWARE             (MCIERR_BASE + 6)
#define MCIERR_INVALID_DEVICE_NAME  (MCIERR_BASE + 7)
#define MCIERR_OUT_OF_MEMORY        (MCIERR_BASE + 8)
#define MCIERR_DEVICE_OPEN          (MCIERR_BASE + 9)
#define MCIERR_MISSING_COMMAND_STRING (MCIERR_BASE + 11)
#define MCIERR_PARAM_OVERFLOW       (MCIERR_BASE + 12)
#define MCIERR_MISSING_STRING_ARGUMENT (MCIERR_BASE + 13)
#define MCIERR_BAD_INTEGER          (MCIERR_BASE + 14)
#define MCIERR_MISSING_PARAMETER    (MCIERR_BASE + 17)
#define MCIERR_UNSUPPORTED_FUNCTION (MCIERR_BASE + 18)
#define MCIERR_FILE_NOT_FOUND       (MCIERR_BASE + 19)
#define MCIERR_DEVICE_NOT_READY     (MCIERR_BASE + 20)
#define MCIERR_INTERNAL             (MCIERR_BASE + 21)
#define MCIERR_CANNOT_USE_ALL       (MCIERR_BASE + 23)
#define MCIERR_EXTENSION_NOT_FOUND  (MCIERR_BASE + 25)
#define MCIERR_OUTOFRANGE           (MCIERR_BASE + 26)
#define MCIERR_FLAGS_NOT_COMPATIBLE (MCIERR_BASE + 28)
#define MCIERR_DEVICE_TYPE_REQUIRED (MCIERR_BASE + 31)
#define MCIERR_DUPLICATE_ALIAS      (MCIERR_BASE + 33)
#define MCIERR_BAD_CONSTANT         (MCIERR_BASE + 34)
#define MCIERR_MISSING_DEVICE_NAME  (MCIERR_BASE + 36)
#define MCIERR_BAD_TIME_FORMAT      (MCIERR_BASE + 37)
#define MCIERR_NO_CLOSING_QUOTE     (MCIERR_BASE + 38)
#define MCIERR_INVALID_FILE         (MCIERR_BASE + 40)
#define MCIERR_NULL_PARAMETER_BLOCK (MCIERR_BASE + 41)
#define MCIERR_NONAPPLICABLE_FUNCTION (MCIERR_BASE + 46)
#define MCIERR_FILE_NOT_SAVED       (MCIERR_BASE + 30)
#define MCIERR_WAVE_INPUTSINUSE     (MCIERR_BASE + 66)
#define MCIERR_WAVE_INPUTSUNSUITABLE (MCIERR_BASE + 72)
#define MCIERR_FILENAME_REQUIRED    (MCIERR_BASE + 48)
#define MCIERR_EXTRA_CHARACTERS     (MCIERR_BASE + 49)
#define MCIERR_DEVICE_NOT_INSTALLED (MCIERR_BASE + 50)
#define MCIERR_NO_INTEGER           (MCIERR_BASE + 56)
#define MCIERR_WAVE_OUTPUTSINUSE    (MCIERR_BASE + 64)
#define MCIERR_SEQ_PORT_INUSE       (MCIERR_BASE + 80)
#define MCIERR_SEQ_PORT_NONEXISTENT (MCIERR_BASE + 82)
#define MCIERR_AVI_NOCODEC          (MCIERR_BASE + 256 + 1)  /* eigener Treiberfehler */
#endif
