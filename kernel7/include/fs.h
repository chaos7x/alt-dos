/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Datentraeger, Dateisysteme und der gemeinsame Seiten-Cache
 *
 * Alles, was von der Platte kommt, liegt genau einmal im RAM: in Seiten des
 * Caches. Lesen, Programmcode in Ring 3 und die Verwaltungsdaten des
 * Dateisystems benutzen dieselben Seiten (docs/KERNEL-7X.md, "RAM und
 * Prozessorlast"). Seiten ohne Benutzer sind freier Speicher, der nur noch
 * etwas weiss: page_alloc nimmt sie zurueck, die aeltesten zuerst. */
#ifndef FS_H
#define FS_H

#include "sched.h"

/* --- blk.c: Platten und Laufwerke --------------------------------------- */

struct blkdev {
    /* n Sektoren ab lba; Sektor i liegt in Seite pg[(sec + i) / 8]. [T]
     * 0 oder NK_E_IO */
    int (*read)(struct blkdev *b, uint32_t lba, uint32_t n,
                void *const *pg, uint32_t sec);
    uint32_t sectors;                   /* zu 512 Byte */
    char name[8];
};

struct volume;
struct vnode;

/* was ein Dateisystem ueber einen Eintrag weiss */
struct fsnode {
    uint32_t id;                        /* eindeutig im Laufwerk */
    uint32_t start;                     /* gehoert dem Dateisystem */
    uint32_t size;
    uint32_t attr;                      /* NKA_* */
    uint32_t mtime;                     /* Sekunden seit 1970, Ortszeit */
};

/* Alle Aufrufe unter volume.lock; 0 oder NK_E_* */
struct fs_ops {
    const char *name;
    int (*mount)(struct volume *v);     /* prueft und fuellt v */
    int (*lookup)(struct vnode *dir, const char *name, uint32_t len,
                  struct fsnode *out);
    /* naechster Eintrag ab *pos (Anfang 0); name fasst FS_NAME */
    int (*readdir)(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                   char *name);
    /* n Seiten ab Seite idx, hinter dem Dateiende Nullen */
    int (*read)(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg);
};
#define FS_NAME 768                     /* 255 Zeichen UTF-8 */

struct volume {
    struct mutex lock;
    struct blkdev *dev;
    uint32_t start, sectors;            /* Lage auf der Platte */
    const struct fs_ops *fs;
    void *priv;
    struct vnode *meta;                 /* das Laufwerk roh, als Cache */
    struct vnode *root;
    uint32_t total_kb;                  /* fuer Daten */
    char label[12];
    char letter;
};

extern struct volume *volumes[26];
void blk_init(void);                    /* [T] Platten suchen, einhaengen */
void blk_add(struct blkdev *b);         /* Treiber: Platte gefunden */

/* --- cache.c ------------------------------------------------------------ */

struct vnode {                          /* Datei oder Verzeichnis */
    struct vnode *hnext;
    struct volume *vol;
    uint32_t refs, pages;               /* Benutzer, Seiten im Cache */
    struct fsnode n;
    uint32_t ahead;                     /* hier ginge es der Reihe nach */
    uint32_t pos_i, pos_c;              /* Merker des Dateisystems */
};
#define ID_META 0xFFFFFFFFUL
#define ID_ROOT 0xFFFFFFFEUL

struct cpage {
    struct cpage *hnext;
    struct list lru;                    /* nur mit refs == 0 */
    struct vnode *vn;
    uint32_t idx;
    uint32_t phys;
    uint32_t refs;
};

struct vnode *vnode_get(struct volume *v, const struct fsnode *n); /* 0: RAM */
void vnode_ref(struct vnode *vn);
void vnode_put(struct vnode *vn);

/* Seite idx der Datei, notfalls von der Platte. [T] 0 oder NK_E_* */
int  cache_get(struct vnode *vn, uint32_t idx, struct cpage **out);
void cache_put(struct cpage *p);
void cache_put_idx(struct vnode *vn, uint32_t idx);     /* gehaltene Seite */
int  cache_reclaim(void);               /* fuer page_alloc; 1 = eine frei */
uint32_t cache_idle(void);              /* Seiten, die reclaim holen kann */
uint32_t cache_pages(void);

/* "C:\DIR\DATEI" oder mit /, UTF-8, immer ab dem Laufwerk. [T] */
int  path_open(const char *path, uint32_t len, struct vnode **out);

/* --- fat.c, utf.c ------------------------------------------------------- */

extern const struct fs_ops fat_ops;

uint16_t cp437_uni(uint8_t c);
uint32_t utf8_put(char *d, uint16_t u);                 /* 1-3 Byte */
/* ein Zeichen; *len faellt um das Gelesene. Ungueltiges: FFFDh */
uint16_t utf8_get(const char **s, uint32_t *len);
uint16_t uni_up(uint16_t u);            /* Grossbuchstabe, soweit einfach */

/* --- Treiber ------------------------------------------------------------ */

void ide_init(void);                    /* [T] */
void kbd_init(void);
extern struct waitobj kbd_ready;        /* gesetzt, solange etwas da ist */
extern struct kobj *const kbd_break;    /* Ereignis: Strg+C */
uint32_t kbd_read(uint16_t *d, uint32_t n);     /* wartet nicht */

#endif
