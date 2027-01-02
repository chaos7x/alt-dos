/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: Klang und Video, innen */
#ifndef MEDIA_H
#define MEDIA_H
#include "gi.h"
#include "pcm.h"

struct wav {
    int32_t file;                       /* dec: Leseende der Leitung */
    uint32_t from, len, at;             /* dec: len geschaetzt, at ab dem letzten Sprung */
    struct nk_sndfmt f;
    uint8_t loop, dec;
    char path[FAPI_PATHLEN * 2], prog[80];      /* nur dec */
    const char *env;
    uint32_t nenv;
};
/* snddec.c: Dateien, die einen Dekoder brauchen */
int  wav_open(struct wav *w, const char *path);         /* file ist offen; 0 = nichts zu spielen */
int  dec_open(struct wav *w, const char *path, uint32_t ms);
void dec_rest(struct wav *w);           /* Dekoder beenden, bis dec_seek */
int  dec_seek(struct wav *w, uint32_t ms);
uint32_t wav_fill(void *w, uint8_t *b, uint32_t n);     /* fuer pcm_start */
int  wav_parse(struct wav *w);          /* file ist offen; 0 = kein WAV mit PCM */
int  file_at(int32_t h, uint32_t at, void *p, uint32_t n);      /* 1 = alles gelesen */

/* MIDI (midi.c), Zeiten in ms, Ergebnis 0 oder MCIERR_* */
unsigned sq_open(const char *path);
void sq_close(void);
unsigned sq_play(uint32_t from, uint32_t to);
void sq_halt(void);
uint32_t sq_where(void);
uint32_t sq_length(void);
int  sq_playing(void);

/* Video (avi.c), ebenso */
unsigned av_open(const char *path, const char *title);
void av_close(void);
unsigned av_play(uint32_t from, uint32_t to);
void av_halt(void);
uint32_t av_where(void);
uint32_t av_length(void);
int  av_playing(void);
void av_show(uint32_t ms);              /* dieses Bild zeigen */
void av_tick(void);
uint32_t av_us(void);                   /* Mikrosekunden je Bild */
HWND av_window(void);

/* Nummern wie MMSYSTEM */
#define MCIERR_INVALID_DEVICE_ID    0x101
#define MCIERR_UNRECOGNIZED_KEYWORD 0x103
#define MCIERR_UNRECOGNIZED_COMMAND 0x105
#define MCIERR_HARDWARE             0x106
#define MCIERR_INVALID_DEVICE_NAME  0x107
#define MCIERR_OUT_OF_MEMORY        0x108
#define MCIERR_DEVICE_OPEN          0x109
#define MCIERR_BAD_INTEGER          0x10E
#define MCIERR_MISSING_PARAMETER    0x111
#define MCIERR_UNSUPPORTED_FUNCTION 0x112
#define MCIERR_FILE_NOT_FOUND       0x113
#define MCIERR_DEVICE_NOT_READY     0x114
#define MCIERR_EXTENSION_NOT_FOUND  0x119
#define MCIERR_FILE_NOT_SAVED       0x11E
#define MCIERR_OUTOFRANGE           0x11A
#define MCIERR_DUPLICATE_ALIAS      0x121
#define MCIERR_MISSING_DEVICE_NAME  0x124
#define MCIERR_BAD_TIME_FORMAT      0x125
#define MCIERR_INVALID_FILE         0x128
#define MCIERR_DEVICE_NOT_INSTALLED 0x132
#define MCIERR_WAVE_INPUTSINUSE     0x142
#define MCIERR_WAVE_OUTPUTSUNSUITABLE 0x146
#define MCIERR_WAVE_INPUTSUNSUITABLE 0x148
#define MCIERR_SEQ_PORT_INUSE       0x150
#define MCIERR_SEQ_PORT_NONEXISTENT 0x152
#define MCIERR_AVI_NOCODEC          0x201
#endif
