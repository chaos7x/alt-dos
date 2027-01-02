/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * medlib.h - Medien-Bibliothek (6.10, docs/MEDIEN.md): ein Film oder
 * Musikstueck mit allen Spuren, gemeinsamer Uhr, bildgenauem Springen und
 * Einzelbild. Sie sitzt auf dem Codec-Dienst (codreg.c, *.RDR, *.COD) und
 * weiss nichts von der Oberflaeche: fertige Bilder meldet sie ueber show.
 *
 * Den Speicher gibt das Programm: je Film eine struct md (nah, genullt),
 * mehrere zugleich sind moeglich. Alle Aufrufe kommen aus einem Thread des
 * Programms; show ruft die Bibliothek aus ihrem Bildthread.
 */
#ifndef MEDLIB_H
#define MEDLIB_H
#include "codstr.h"

#define MD_NBUF     3                   /* Bilder: eins sichtbar, zwei voraus;
                                           sehr grosse nur zwei (nbuf)       */
#define MD_NSEL     320                 /* Segmente aller Bilder             */
#define MD_NCH      128                 /* Bloecke zu 32 KB je Warteschlange */
#define MD_NRING    16

/* Bild im Format des Bildschirms: Zeilen von oben, je rps in einem gemeinsamen
   Segment (DosAllocShrSeg) - so kann es ein anderer Prozess zeichnen */
struct md_pic {
    unsigned      w, h, fmt;            /* CVF_*                             */
    unsigned      pitch, rps, nseg;     /* Byte je Zeile; Zeilen je Segment  */
    unsigned      cur;                  /* dieses Bild zeigen                */
    unsigned      nbuf;                 /* so viele Bilder gibt es           */
    unsigned      sel[MD_NSEL];         /* Bild * nseg + Segment             */
};

/* Warteschlange einer Spur: Stuecke mit Kopf in Bloecken, die bei Bedarf
   entstehen. Nur ein Thread schreibt, nur einer liest */
struct md_q {
    unsigned      seg[MD_NCH];
    volatile unsigned fill[MD_NCH];
    volatile unsigned char w, r, eof;
    unsigned      off;                  /* Leser: Stelle im Block r          */
};

/* Uhr: ms seit dem Anfang des Films. Vorgabe ist der Ton, ohne Ton die Uhr des
   Rechners; ein Programm kann eine eigene einsetzen (clock), z. B. fuer einen
   Takt von aussen */
struct md;
typedef unsigned long (*MDCLOCK)(struct md *m);
typedef void (*MDSHOW)(struct md *m);   /* pic.cur und cur sind neu          */

/* Quelle, die nicht aus Spuren mit Dekoder besteht (MIDI, Audio-CD): Das Programm
   nennt in md.exts, welche es mitbringt. Stelle, Zustand, Springen und Pause gehen
   ueber dieselben Aufrufe wie bei Filmen, dahinter stehen diese */
struct md_ext {
    const char *what;                   /* Endungen fuer den Dialog, "" = keine */
    /* 0, Fehler oder CS_UNKNOWN = gehoert mir nicht; setzt total, items, chan */
    unsigned (*open)(struct md *m, const char *path);
    void     (*close)(struct md *m);
    /* an die Stelle ms (in md.item), play = 0: dort stehenbleiben */
    unsigned (*run)(struct md *m, unsigned long ms, unsigned play);
    void     (*pause)(struct md *m);    /* md.base ist schon die Stelle      */
    unsigned long (*where)(struct md *m);
    unsigned (*poll)(struct md *m);     /* 1 = zu Ende gespielt              */
};
extern const struct md_ext md_midi;     /* medmidi.c: .MID, .RMI             */
extern const struct md_ext md_cd;       /* medcd.c: Pfad "cdda:" bzw. "cdda:D" */
extern const char *md_midimap;          /* Pfad der MIDIMAP.INI, 0 = ohne    */

struct md {
    /* ---- setzt das Programm, danach md_open ---- */
    MDSHOW        show;                 /* 0: Bilder nicht dekodieren        */
    MDCLOCK       clock;                /* 0: Vorgabe                        */
    void         *user;
    const struct md_ext *const *exts;   /* weitere Quellen, Ende 0; 0 = keine */
    unsigned      fmt;                  /* CVF_*: Format der Bilder          */
    unsigned      maxw, maxh;           /* Bild hoechstens so gross, 0 = wie im
                                           Film (Vorschau; Player: Schirm)   */
    unsigned      aopt;                 /* CO_*: Ton halbiert, mono          */
    const char   *dec;                  /* dieser Tondekoder statt des
                                           angemeldeten, sonst 0             */
    unsigned char measure;              /* nur Ton, ohne Karte und so schnell es
                                           geht: ticks, smp                  */
    unsigned char mute;                 /* Tonspur nicht oeffnen             */
    unsigned char nearkey;              /* md_goto: das vollstaendige Bild davor
                                           genuegt (Vorschau), das geht schnell;
                                           liest langsam, solange ein anderer
                                           Film laeuft                       */
    unsigned      run;                  /* Marke "hier laeuft ein Film"      */
    /* ---- fuer das Programm zum Lesen ---- */
    unsigned char state;                /* MDS_*                             */
    unsigned char seek;                 /* kann springen                     */
    unsigned char hasv, hasa;
    unsigned char chan;                 /* AUDMIX_*: Regler fuer diese Quelle */
    unsigned char items, item, first;   /* Stuecke (CD: Spuren): letztes, das
                                           gespielte, erstes; 0 = nur eins. total
                                           und Stelle gelten dann je Stueck  */
    unsigned      err;                  /* CB_*, CS_* oder MDE_*             */
    unsigned      verr, aerr;           /* warum Bild bzw. Ton fehlt, obwohl der
                                           Film eine solche Spur hat         */
    unsigned long total;                /* ms, 0 unbekannt                   */
    unsigned long frames;               /* Bilder, 0 = kein Bild             */
    volatile unsigned long cur;         /* sichtbares Bild                   */
    volatile unsigned long dropped;     /* ausgelassene Bilder               */
    unsigned      ntracks;
    struct rdr_track vt, at;            /* die gespielten Spuren             */
    struct md_pic pic;
    volatile unsigned char heard;       /* erstes Stueck Ton ist dekodiert: aa.req
                                           nennt rate, chans, bitrate        */
    volatile unsigned gaps;             /* der Ring lief leer                */
    unsigned long ticks, smp;           /* Tondekoder: 1/100 s, Werte je Kanal */
    unsigned long zz[2];                /* Ablage (DosSetFilePtrL)           */
    unsigned long fkb;                  /* Datei in KB (auch ueber 4 GB)     */
    char          rname[32];            /* Name des Dateilesers, leer bei exts */
    unsigned char rmod, vmod, amod;     /* Leser, Bild-, Tondekoder: Platz in
                                           cs_mods (codstr.h)                */
    /* ---- innen ---- */
    const struct md_ext *x;             /* diese Quelle spielt               */
    unsigned      file, rst, tmp;
    struct cs_rdr rd;
    struct rdr_req rq;
    struct cb_ctx va, aa;               /* Dekoder Bild, Ton                 */
    unsigned      vno, ano;             /* Spurnummern                       */
    unsigned      vkb;                  /* so viel Bild voraus lesen         */
    struct md_q   vq, aq;
    volatile unsigned char halt, halta, playing, steps;
    unsigned char gap, back;            /* naechstes Stueck mit CP_GAP; Schritte
                                           zurueck, die noch warten          */
    volatile unsigned char live[5];     /* laufende Threads                  */
    volatile unsigned char vready, vend, aend, sound;
    unsigned long target, base;         /* Bild; ms                          */
    unsigned long atarget, apos;        /* Ton: gewuenschter Wert, Stelle der
                                           Datei (Leser 1.0)                 */
    unsigned long sys0;                 /* Uhr des Rechners: ms bei syst     */
    unsigned      syst;
    /* Ton, wie frueher codstr.c */
    volatile unsigned char rhead, rtail, rend;
    unsigned short roff[MD_NRING], rlen[MD_NRING], rpos;
    struct fapi_audfmt rfmt[MD_NRING];
    volatile unsigned long played;
    volatile long left;
    volatile unsigned lt, lrate;
#ifdef FAPI32                           /* 7.x: Werte an die Karte, davon gehoert */
    volatile unsigned long put, heardms, ms0;
    unsigned char stk[2][16384], stka[16384], stkw[16384], stks[16384]
        __attribute__((aligned(16)));
#else
    struct fapi_thread th[5];
    unsigned char stk[2][3072], stka[4096], stkw[2048], stks[1536];
#endif
    volatile unsigned char pin, pout;   /* umgerechnete Bilder: fertig, gezeigt
                                           (zaehlen durch)                   */
    volatile unsigned char vdone;       /* es kommt keins mehr               */
    volatile unsigned char turn;        /* zaehlt: der Dekoder ist dran      */
    unsigned char pb0;                  /* Puffer des naechsten zu zeigenden */
    volatile unsigned long prn[MD_NBUF];/* Bildnummer je Puffer              */
    volatile unsigned shown;            /* DosQTicks des letzten Bildes      */
};
#define MDS_EMPTY   0
#define MDS_STOP    1                   /* offen, steht am Anfang            */
#define MDS_PLAY    2
#define MDS_PAUSE   3
#define MDS_END     4                   /* zu Ende gespielt                  */
#define MDE_NOAUD   32                  /* Soundkarte fehlt oder ist belegt  */
#define MDE_SIZE    33                  /* Bild zu gross                     */
#define MDE_NOCD    35                  /* kein CD-Laufwerk oder keine Audio-CD */
#define MDE_NONE    34                  /* nichts davon ist zu spielen       */

unsigned md_open(struct md *m, const char *path);       /* 0 oder CB_*, CS_*, MDE_* */
void md_close(struct md *m);
unsigned md_play(struct md *m);
void md_pause(struct md *m);
unsigned md_seek(struct md *m, unsigned long ms);
unsigned md_goto(struct md *m, unsigned long frame);    /* genau dieses Bild */
unsigned md_item(struct md *m, unsigned n);             /* Stueck n waehlen */
void md_step(struct md *m, int n);      /* hoechstens +-1000 Bilder, haelt an */
unsigned md_poll(struct md *m);         /* regelmaessig rufen: MDS_*         */
unsigned long md_ms(struct md *m);      /* Stelle                            */
unsigned md_format(struct md *m, unsigned fmt);         /* Bildschirm umgestellt */
unsigned long md_fms(struct md *m, unsigned long frame);        /* Bild -> ms */
unsigned long md_msf(struct md *m, unsigned long ms);           /* und zurueck */
/* Timecode: der des Films, ohne ihn ab 00:00:00:00. "hh:mm:ss:bb", bei
   Drop-Frame mit ; vor dem Bild */
void md_tctext(struct md *m, unsigned long frame, char *out);
int  md_tcframe(struct md *m, const char *s, unsigned long *frame);     /* 1 = gut */

/* ---- fuer Quellen (md_ext): Threads des Films, t = 0-4 ---- */
int  md_start(struct md *m, unsigned t, void (*fn)(void), void *sp);
struct md *md_booted(void);             /* als erstes im Thread              */
void md_prty(unsigned cls, int delta);
void md_leave(struct md *m, unsigned t);        /* Ende des Threads          */
void md_halt(struct md *m);             /* alle beenden, sie sehen md.halt   */
#endif
