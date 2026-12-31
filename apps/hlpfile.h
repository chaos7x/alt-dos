/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * hlpfile.h - Hilfedateien von Windows 3.1 lesen (WINHELP.EXE, docs/WINHELP.md)
 *
 * Eine Datei zur Zeit. Die Datei bleibt offen; |TOPIC wird blockweise
 * entpackt (Zwischenspeicher), alles Gelesene liegt in eigenen Segmenten.
 * Positionen: "pos" = TOPICPOS (Block << 14 | Abstand + 12) eines
 * Verweissatzes, "off" = TOPICOFFSET (Block << 15 | Zeichen davor) wie in
 * |CONTEXT, |KWDATA, |CTXOMAP und Spruengen.
 */
#ifndef HLPFILE_H
#define HLPFILE_H

typedef unsigned char  HB;
typedef unsigned short HW;
typedef unsigned long  HD;
typedef unsigned       HN;        /* Laenge im Speicher (7.x: ueber 64 KB)  */
typedef unsigned       HS;        /* Selektor, Handle, Ergebnis (32 Bit: Adresse) */

#ifndef MK_FP
#ifdef FAPI32
#define MK_FP(s, o) ((void *)((s) + (HW)(o)))
#else
#define MK_FP(s, o) ((void __far *)(((HD)(s) << 16) | (HW)(o)))
#endif
#endif

#define HLP_NONE 0xFFFFFFFFUL

/* Datensaetze in |TOPIC */
#define TL_DISPLAY30 0x01
#define TL_TOPICHDR  0x02
#define TL_DISPLAY   0x20
#define TL_TABLE     0x23

#pragma pack(push, 1)
/* Kopf eines Verweissatzes (TOPICLINK), 21 Byte */
struct hlplink {
    HD size;            /* Satz + LinkData1 + LinkData2 (gepackt)           */
    HD len2;            /* LinkData2 entpackt                                */
    HD prev, next;      /* TOPICPOS                                          */
    HD len1;            /* Kopf + LinkData1                                  */
    HB type;
};

/* Schrift (altes Format von |FONT, 11 Byte) */
struct hlpfont {
    HB attr;            /* 1 fett, 2 kursiv, 4 unterstr., 8 durchgestr.,
                           10h doppelt unterstr., 20h Kapitaelchen            */
    HB hp;              /* Groesse in halben Punkten                            */
    HB family;          /* 1 modern, 2 roman, 3 swiss, 4 script, 5 deko       */
    HW face;
    HB fg[3], bg[3];
};
#pragma pack(pop)

struct hlpinfo {
    char title[80];
    char name[80];      /* Dateiname (OEM, wie geoeffnet)                     */
    HD contents;        /* Inhaltsthema (off)                                */
    HW minor;           /* 21 = 3.1                                          */
    HW nfont;
    HW nface, facelen;
    HB has_ctx, has_kw, has_ttl;
    HS macro_sel;       /* Makros aus |SYSTEM: mit ';' getrennt, 0 am Ende    */
    HW nwin;            /* Fensterdefinitionen (|SYSTEM 6)                    */
};
extern struct hlpinfo hlp;

/* 0 = geoeffnet; sonst Fehlertext */
const char *hlp_open(const char *oemname);
void hlp_close(void);
int  hlp_isopen(void);

/* Schrift i (0..nfont-1) und Schriftname */
const struct hlpfont __far *hlp_font(HW i);
const char __far *hlp_face(HW i);

/* Verweissatz an pos: Zeiger bis zum naechsten Aufruf gueltig, 0 = Fehler */
HB __far *hlp_link(HD pos);
/* LinkData2 des Satzes entpackt (Phrasen) -> Laenge; Puffer bis zum naechsten
   Aufruf gueltig */
HW hlp_text(HB __far *link, char __far **text);

/* Themenoffset -> Kopf des Themas (pos) und Satz, in dem off liegt */
int  hlp_find(HD off, HD *topic, HD *para);
/* Kontextname, Hash, Kontextnummer -> Themenoffset (HLP_NONE = unbekannt) */
HD   hlp_hash(const char __far *name);
HD   hlp_ctx(HD hash);
HD   hlp_map(HD id);
/* Titel des Themas mit Offset off (aus |TTLBTREE oder dem Themenkopf) */
void hlp_title(HD off, char *buf, HW n);

/* Stichwoerter: Aufzaehlen (Rueckruf -> 0 = weiter), Treffer lesen */
typedef int (*hlp_kwfn)(const char __far *key, HW count, HD data, void *arg);
void hlp_kw_enum(hlp_kwfn fn, void *arg);
void hlp_kw_enum_at(const char *key, HW back, hlp_kwfn fn, void *arg);
HD   hlp_kw_topic(HD data, HW i);          /* i-ter Themenoffset           */
/* Stichwort suchen (ohne Gross/klein; partial: Anfang genuegt) -> Anzahl */
HW   hlp_kw_find(const char *key, int partial, HD *data);

/* gepackte Zahlen in LinkData1 */
HW   hlp_uword(HB __far **p);
short hlp_sword(HB __far **p);
long hlp_slong(HB __far **p);
HD   hlp_ulong(HB __far **p);

/* Bild |bmN bzw. eingebettet: Datei name (z. B. "|bm3") in einen Puffer
   lesen -> Segment mit Daten, Laenge; 0 = nicht da */
HS   hlp_readfile(const char *name, HD *len);

HN   hlp_lz77(const HB __far *s, HN n, HB __far *d, HN max);

#endif
