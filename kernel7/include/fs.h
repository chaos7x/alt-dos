/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Datentraeger, Dateisysteme und der gemeinsame Seiten-Cache
 *
 * Alles, was von der Platte kommt, liegt genau einmal im RAM: in Seiten des
 * Caches. Lesen, Programmcode in Ring 3 und die Verwaltungsdaten des
 * Dateisystems benutzen dieselben Seiten (docs/KERNEL-7X.md, "RAM und
 * Prozessorlast"). Seiten ohne Benutzer sind freier Speicher, der nur noch
 * etwas weiss: page_alloc nimmt sie zurueck, die aeltesten zuerst.
 *
 * Geaenderte Seiten bleiben, bis sie geschrieben sind; wie viele es sein
 * duerfen, ist begrenzt (cache_limit). Reihenfolge der Sperren: file.lock,
 * vm.lock, volume.lock, Kanal. Unter volume.lock also nie auf Speicher eines
 * Programms zugreifen: der Seitenfehler braucht vm.lock. */
#ifndef FS_H
#define FS_H

#include "bootinfo.h"
#include "sched.h"

/* --- blk.c: Platten und Laufwerke --------------------------------------- */

struct blkdev {
    /* n Sektoren ab lba; Sektor i liegt in Seite pg[(sec + i) / 8]. [T]
     * 0 oder NK_E_IO */
    int (*read)(struct blkdev *b, uint64_t lba, uint32_t n,
                void *const *pg, uint32_t sec);
    int (*write)(struct blkdev *b, uint64_t lba, uint32_t n,
                 void *const *pg, uint32_t sec);
    int (*flush)(struct blkdev *b);     /* bis hier alles auf dem Medium */
    uint64_t sectors;                   /* zu 512 Byte */
    char name[12];
    uint8_t ro;                         /* nimmt nichts an */
    uint8_t ss;                         /* Sektoren der Platte: 512 << ss Byte. Alle Nummern
                                         * hier zaehlen trotzdem zu 512 */
    volatile uint8_t quiet;             /* Lesefehler nicht melden: der Rufer tut es */
    uint8_t kind;                       /* BK_* */
    uint8_t spt, heads;                 /* Disketten */
    /* Wechselmedien (sonst 0): liegt etwas darin? 0 oder NK_E_NOMEDIA. Ist es
     * vielleicht ein anderes, steht danach (oder nach einem Fehler von read
     * und write) changed auf 1; bis der Rufer es loescht, lesen und schreiben
     * die Treiber nichts mehr. sectors, spt, heads und ro gelten danach. [T] */
    int (*media)(struct blkdev *b);
    volatile uint8_t changed;
    /* USB (sonst 0): nach blk_unplug, sobald niemand mehr auf b zeigt. Bei
     * solchen Platten heisst changed: fuer immer weg. */
    void (*release)(struct blkdev *b);
    void (*eject)(struct blkdev *b);    /* [T] auswerfen, danach changed; 0 = geht nicht */
    uint16_t vols;                      /* struct volume, die darauf zeigen */
    struct dev *dev;                    /* Eintrag im Verzeichnis (dev.h) */
};
#define BK_DISK   0
#define BK_FLOPPY 1
#define BK_CD     2                     /* Bloecke zu 2048 Byte, nur lesbar */
#define BK_SERVED 3                     /* kein Geraet: ein Programm (ufs.c) */

struct volume;
struct vnode;

/* was ein Dateisystem ueber einen Eintrag weiss */
struct fsnode {
    uint32_t id;                        /* eindeutig im Laufwerk */
    uint32_t start, extra;              /* gehoeren dem Dateisystem */
    uint32_t size;
    uint32_t attr;                      /* NKA_* */
    uint32_t mtime;                     /* Sekunden seit 1970, Ortszeit */
};

/* Alle Aufrufe unter volume.lock; 0 oder NK_E_* */
struct fs_ops {
    const char *name;
    int (*mount)(struct volume *v);     /* prueft und fuellt v */
    void (*unmount)(struct volume *v);  /* nach commit und clean */
    int (*lookup)(struct vnode *dir, const char *name, uint32_t len,
                  struct fsnode *out);
    /* naechster Eintrag ab *pos (Anfang 0); name fasst FS_NAME */
    int (*readdir)(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                   char *name);
    /* n Seiten ab Seite idx, hinter dem Dateiende Nullen */
    int (*read)(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg);

    /* Schreiben. prepare gehoert vor jede Aenderung. */
    int (*prepare)(struct volume *v);
    int (*write)(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg);
    int (*extend)(struct vnode *vn, uint32_t size);     /* belegt Platz */
    int (*truncate)(struct vnode *vn, uint32_t size);
    int (*create)(struct vnode *dir, const char *name, uint32_t len,
                  uint32_t attr, struct fsnode *out);
    /* der Rufer hat geprueft und nimmt vn danach mit vnode_kill weg */
    int (*remove)(struct vnode *dir, struct vnode *vn);
    /* ziel: diese Datei ersetzen (verschwindet wie bei remove), oder 0 */
    int (*rename)(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                  const char *name, uint32_t len, struct vnode *ziel);
    /* Alles Geaenderte auf die Platte, in einer Reihenfolge, die jederzeit
     * abbrechen darf; auch mehrfach. NK_E_NOMEM: der Rest beim naechsten */
    int (*commit)(struct volume *v);
    void (*clean)(struct volume *v);    /* Laufwerk als sauber kennzeichnen */
    int (*space)(struct volume *v, uint32_t *free_kb);
    int (*label)(struct volume *v, const char *name);   /* CP437, "" = keine */
    /* Seriennummer dessen, was jetzt im Laufwerk liegt, am Cache vorbei;
     * page: eine Seite zum Benutzen */
    int (*ident)(struct volume *v, void *page, uint32_t *serial);
    /* 0 = braucht es nicht. open: vor jedem Oeffnen, darf vn->n erneuern;
     * setinfo: sofort statt mit dem naechsten commit, NKI_ATTR | NKI_TIME */
    int (*open)(struct vnode *vn, uint32_t flags);
    int (*setinfo)(struct vnode *vn, uint32_t what, uint32_t attr, uint32_t mtime);
    /* 0 = Dateien haben keine Luecken. Sonst vor dem Aendern mitten in der
     * Datei: belegt, was in ihren Seiten von at bis end fehlt */
    int (*fill)(struct vnode *vn, uint32_t at, uint32_t end);
};
#define FS_NAME 768                     /* 255 Zeichen UTF-8 */

struct volume {
    struct mutex lock;
    struct blkdev *dev;
    uint64_t start;                     /* Lage auf der Platte */
    uint32_t sectors;                   /* hoechstens 2 TB, mehr kann FAT nicht;
                                         * bei ganzen Platten gilt dev->sectors */
    const struct fs_ops *fs;
    void *priv;
    struct vnode *meta;                 /* das Laufwerk roh, als Cache */
    struct vnode *root;
    struct list dirty, mdirty;          /* geaenderte Seiten: Daten, meta */
    struct list changed;                /* vnodes mit neuen Angaben */
    uint8_t busy;                       /* der Schreib-Thread ist dran */
    uint8_t flushing;
    uint8_t failed;                     /* Schreibfehler: nichts mehr */
    uint8_t badrun;                     /* Seiten nacheinander gescheitert */
    uint32_t lost, told;                /* verlorene Seiten, davon gemeldet */
    uint32_t total_kb;                  /* fuer Daten */
    char type[8];                       /* "FAT16"; "" = nicht formatiert */
    char label[12];                     /* CP437 */
    uint32_t serial;
    uint8_t ptype, spt;                 /* aus der Partitionstabelle */
    uint16_t heads;
    uint8_t dirty_mount;                /* war nicht sauber abgemeldet */
    char letter;
    uint8_t ro;                         /* das Dateisystem nur lesen */
    uint8_t gpt;                        /* steht in einer GUID-Tabelle */
    uint8_t locked;                     /* VL_*: gerade nicht eingehaengt */
    struct volume *old;                 /* blk.c: nicht mehr in volumes[] ... */
    uint64_t since;                     /* ... seit (hal_clock) */
};
#define VL_LOCKED 1                     /* mit NKF_VOLUME | NKF_WRITE offen */
#define VL_GONE   3                     /* Partition geloescht, nicht mehr in volumes[] */
#define VL_FREE   2                     /* geschlossen oder nicht formatiert: der
                                         * naechste, der es braucht, haengt es ein */

extern struct volume *volumes[26];
extern uint32_t boot_serial;            /* Startlaufwerk, wird C: */
extern uint8_t boot_cd;                 /* ... ist eine CD */
void blk_init(void);                    /* [T] Platten suchen, einhaengen */
void blk_add(struct blkdev *b);         /* Treiber: Laufwerk gefunden */
/* USB: im Betrieb anmelden und wieder abmelden. b->release ist gesetzt */
void blk_plug(struct blkdev *b, const char *what);      /* [T] */
int  blk_eject(struct volume *v);       /* [T] sichern, alle Buchstaben abmelden, auswerfen */
void blk_unplug(struct blkdev *b);      /* [T] b->changed ist gesetzt */
void blk_tidy(void);                    /* [T] ab und zu: Reste aufraeumen */
/* [I] +1/-1: da kommt vielleicht noch eine Platte, etwa die, von der gestartet
 * wurde */
void blk_pending(int d);
void blk_hold(struct blkdev *b, int d); /* [T] +1/-1: b wird noch gebraucht */
extern void (*blk_bye)(void);           /* [T] vor dem Ausschalten, 0 = nichts */
extern uint8_t quiet;                   /* der Start ist vorbei: keine Meldungen
                                         * mehr zwischen die der Programme */
extern struct boot_geo boot_geo[4];
struct nk_diskinfo;
int  blk_attach(struct volume *v);       /* [T] Buchstabe v->letter; NK_E_EXISTS */
int  blk_info(uint32_t nr, struct nk_diskinfo *d);
/* Die ganze Platte als struct volume mit fs == 0: nicht in volumes[], ohne
 * Cache (vol_read, vol_write) */
int  blk_open(const char *name, uint32_t len, uint32_t flags, struct vnode **out);
/* [T] Partitionen neu einlesen, d von blk_open; 0 oder NK_E_* */
int  blk_rescan(struct volume *d);
uint32_t blk_nr(const struct blkdev *b);        /* ~0 = keine Festplatte */
uint32_t blk_vols(const struct dev *d); /* [T] Laufwerke darauf, Bit 0 = A: */

/* --- cache.c ------------------------------------------------------------ */

struct vnode {                          /* Datei oder Verzeichnis */
    struct vnode *hnext;
    struct volume *vol;
    uint32_t refs, pages;               /* Benutzer, Seiten im Cache */
    struct fsnode n;
    uint32_t ahead;                     /* hier ginge es der Reihe nach */
    /* Merker des Dateisystems: zuletzt benutzte Stelle und das Ende. Beim
     * Anhaengen wandert das Ende, waehrend dahinter geschrieben wird. */
    uint32_t pos_i, pos_c, end_i, end_c;
    struct list chg;                    /* in vol->changed, haelt Verweis */
    uint8_t changed;
    /* Nutzer (Handles, Programme). Zaehlen unter volume.lock hoch */
    uint32_t opens, writers, execs;
};
#define ID_META 0xFFFFFFFFUL
#define ID_ROOT 0xFFFFFFFEUL

struct cpage {
    struct cpage *hnext;
    struct list lru;                    /* dirty: vol->(m)dirty, sonst nur
                                         * mit refs == 0 */
    struct vnode *vn;
    uint32_t idx;
    uint32_t phys;
    uint32_t refs;
    uint8_t dirty;                      /* 1 Bit je Sektor, Daten: 255 */
    uint8_t bad;                        /* ebenso: nicht lesbar (cache_sector) */
};

struct vnode *vnode_get(struct volume *v, const struct fsnode *n); /* 0: RAM */
void vnode_ref(struct vnode *vn);
void vnode_put(struct vnode *vn);

/* Seite idx der Datei, notfalls von der Platte. [T] 0 oder NK_E_* */
struct cpage *cache_peek(struct vnode *vn, uint32_t idx);        /* 0 = nicht da */
int  cache_get(struct vnode *vn, uint32_t idx, struct cpage **out);
/* Seite mit Sektor sec des Laufwerks; ein defekter daneben stoert nicht [T] */
int  cache_sector(struct volume *v, uint32_t sec, struct cpage **out);
void cache_put(struct cpage *p);
void cache_put_idx(struct vnode *vn, uint32_t idx);     /* gehaltene Seite */
void cache_dirty(struct cpage *p, uint8_t mask);        /* [I] gehalten */
void cache_clean(struct cpage *p, uint8_t mask);        /* [I] */
/* unter volume.lock: geaenderte Datenseiten schreiben; 0 oder NK_E_* */
int  cache_flush(struct volume *v);
int  cache_flush_some(struct volume *v);        /* ein Stueck; 1 = mehr da */
void cache_discard(struct volume *v);   /* nach einem Schreibfehler */
void cache_drop(struct vnode *vn, uint32_t from);       /* Seiten vergessen */
int  cache_zero(struct vnode *vn, uint32_t idx, struct cpage **out);
                                        /* statt lesen: Nullen */
int  cache_relief(void);                /* [T] 1 = etwas wurde frei */
extern uint32_t cache_lost;             /* insgesamt << 8 | letzter Buchstabe */
uint32_t cache_ndirty(void);
uint32_t cache_limit(void);             /* mehr darf nicht warten */
int  cache_reclaim(void);               /* fuer page_alloc; 1 = eine frei */
uint32_t cache_idle(void);              /* Seiten, die reclaim holen kann */
uint32_t cache_pages(void);
void cache_patch(struct volume *v, uint32_t sec, const void *data);
int  cache_forget(struct volume *v);    /* 0 = alle Seiten sind weg */
int  vnode_open(const struct volume *v);        /* hat jemand etwas offen? */
int  vnode_left(const struct volume *v);        /* ist noch etwas im Speicher? */
extern uint32_t cache_hits, cache_misses;

void vnode_changed(struct vnode *vn);   /* unter volume.lock */
void vnode_same(struct vnode *vn);      /* steht im Verzeichnis */
int  vnode_peek(const struct volume *v, uint32_t id, struct fsnode *n);
struct vnode *vnode_find(const struct volume *v, uint32_t id);  /* mit Verweis */
void vnode_rekey(struct vnode *vn, uint32_t id);
void vnode_kill(struct vnode *vn);      /* geloescht; nimmt den Verweis */

/* --- file.c: Pfade und Dateien ------------------------------------------ */

/* "C:\DIR\DATEI" oder mit /, UTF-8, immer ab dem Laufwerk. [T]
 * flags: NKF_*, F_EXEC fuer Programme. Ende mit file_close(vn, flags). */
#define F_EXEC 0x10000UL
int  path_open(const char *path, uint32_t len, uint32_t flags,
               struct vnode **out);
void file_use(struct vnode *vn, uint32_t flags);        /* [I] noch einer */
void file_close(struct vnode *vn, uint32_t flags);      /* [I] */
int  path_remove(const char *path, uint32_t len);
int  path_rename(const char *a, uint32_t alen, const char *b, uint32_t blen,
                 int replace);
/* buf im Programm; *pos wandert mit. Ergebnis Laenge oder NK_E_* */
int32_t file_write(struct vnode *vn, uint32_t buf, uint32_t len,
                   uint32_t *pos, int append);
int  file_resize(struct vnode *vn, uint32_t size);
int  vol_sync(struct volume *v);        /* 0 = alle */
int  vol_settle(struct volume *v);      /* Diskette, Netz: sofort schreiben */
int  vol_remove(struct volume *v);      /* unter v->lock; danach VL_GONE */
int  vol_enter(struct volume *v);       /* [T] sperren; Fehler: nicht gesperrt */
int  vol_open(const char *path, uint32_t len, uint32_t flags,
              struct vnode **out);      /* NKF_VOLUME */
/* Sektoren des Laufwerks, buf im Programm; Laenge oder NK_E_* */
int32_t vol_read(struct volume *v, uint32_t buf, uint32_t len, uint64_t pos);
int32_t vol_write(struct volume *v, uint32_t buf, uint32_t len, uint64_t pos);
void vol_wake(struct volume *v);        /* [I] es gibt etwas zu schreiben */
void file_init(void);                   /* [T] Schreib-Thread */
void file_shutdown(int how);            /* [I] NKD_*, erst schreiben */
uint32_t now(void);                     /* Sekunden seit 1970, Ortszeit */
void set_time(uint32_t t);

/* --- ufs.c: Laufwerke, die ein Programm bedient (nkapi.h) ---------------- */

struct nk_fsreg;
int  prn_ctl(uint32_t n, uint32_t what, struct nk_fsreg *r);    /* NKFS_LPT + n */
struct kobj *ufs_attach(uint32_t letter, const struct nk_fsreg *r, int32_t *err);
void ufs_close(struct kobj *k);         /* [I] letzter Verweis des Dienstes */
int  ufs_get(struct kobj *k, uint32_t rq, uint32_t buf, uint32_t ms);
int  ufs_put(struct kobj *k, uint32_t rq, uint32_t buf);
int  ufs_info(struct volume *v, struct nk_fsreg *r);
int  ufs_stop(struct volume *v);
void ufs_reap(void);                    /* [T] verlassene aufraeumen */

/* --- fs.c und die Dateisysteme, utf.c ------------------------------------- */

extern const struct fs_ops fat_ops, iso_ops, hpfs_ops, ext_ops, exfat_ops,
                           ntfs_ops;
/* Statt v->fs->mount: erkennt das Dateisystem und setzt v->fs. NK_E_FORMAT =
 * keins, das AT-DOS kennt */
int  fs_mount(struct volume *v);
int  fs_blank(struct volume *v);        /* neue Partition fuer HPFS oder ext */
void fs_tidy(int fmt);                  /* alle Partitionen sind bekannt */
/* Sektor s des Laufwerks aus dem Cache, 0 = m->err. Haelt die Seite fest, der
 * Zeiger gilt bis zum naechsten Aufruf. fs_sector_w: um n Sektoren darin (in einer
 * Seite) zu aendern. Am Ende m->pg mit cache_put loslassen. */
struct metapos {
    struct cpage *pg;
    uint32_t idx;
    int err;
};
const uint8_t *fs_sector(struct volume *v, struct metapos *m, uint32_t s);
uint8_t *fs_sector_w(struct volume *v, struct metapos *m, uint32_t s, uint32_t n);
/* fuer fs_ops.read: nach got gelesenen Sektoren den Rest der n Seiten nullen */
void fs_tail(struct vnode *vn, uint32_t idx, uint32_t n, uint32_t got, void *const *pg);
/* Datum und Zeit wie in einem FAT-Eintrag -> Sekunden seit 1970 */
uint32_t unix_time(uint32_t d, uint32_t t);
extern const uint16_t tage[12];         /* vor dem Monat, ohne Schalttag */
/* Weltzeit <-> Ortszeit, Sekunden seit 1970; summer_time: gilt da Sommerzeit? */
uint32_t local_time(uint32_t u);
uint32_t utc_time(uint32_t l);
int  summer_time(uint32_t u);

uint16_t cp437_uni(uint8_t c);
uint8_t  uni_cp437(uint16_t u);         /* 0: gibt es dort nicht */
uint32_t utf8_put(char *d, uint16_t u);                 /* 1-3 Byte */
/* ein Zeichen; *len faellt um das Gelesene. Ungueltiges: FFFDh */
uint16_t utf8_get(const char **s, uint32_t *len);
uint16_t uni_up(uint16_t u);            /* Grossbuchstabe, soweit einfach */

/* --- Treiber ------------------------------------------------------------ */

void ide_init(void);                    /* [T] */
void floppy_init(void);                 /* [T] */
int  pci_init(void);                    /* [T] VirtIO, AHCI; 0 = nichts da */
void kbd_init(void);
void kbd_locks(uint8_t bda);            /* Num und Feststell vom BIOS */
uint32_t kbd_mods(void);                /* NKM_* */
void kbd_event(uint8_t code, int up);   /* [I] Taste von USB */
extern uint8_t kbd_rate;                /* NK_KEYRATE */
void kbd_set_rate(uint8_t r);
uint8_t kbd_leds(void);                 /* wie beim 8042 */
extern void (*kbd_ledhook)(void);       /* [I] sie haben sich geaendert */

#endif
