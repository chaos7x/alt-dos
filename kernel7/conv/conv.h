/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln: was die Dateisysteme (fat.c, hpfs.c, ext.c, ntfs.c) fuer
 * AUTOCONV.EXE zusaetzlich koennen, nur mit -DCONVERT uebersetzt. Erklaerung: conv.c.
 * Sektoren zaehlen ab Laufwerksanfang. */
#ifndef CONV_H
#define CONV_H
#include "fs.h"

struct cv_ops {
    /* meldet alles, was belegt ist, mit cv_used; 0 oder NK_E_* */
    int (*used)(struct volume *v);
    /* Sektor sec der Datei; 0 = steht nicht als Sektor da (Luecke, gepackt, im Satz) */
    uint32_t (*map)(struct vnode *vn, uint32_t sec, uint32_t *run);
    /* Sektoren je Cluster, *base = Anfang des ersten */
    uint32_t (*unit)(struct volume *v, uint32_t *base);
};
extern const struct cv_ops fat_cv, hpfs_cv, ext_cv, ntfs_cv;

void cv_used(uint32_t sec, uint32_t n);
/* fuer die Suche nach freiem Platz: liegt dort noch etwas vom alten Dateisystem? */
int  cv_busy(uint32_t sec, uint32_t n);
uint32_t cv_busy32(uint32_t sec, uint32_t shift);       /* fuer 32 Cluster, je ein Bit */
void cv_mark(uint32_t sec, uint32_t n);                 /* jetzt belegt vom neuen */

/* Die Datei cv_dst bekommt gerade ihre Cluster. cv_next: am liebsten die ab dem gelieferten
 * Sektor, dort steht der Inhalt schon (0 = egal wo), hoechstens *n am Stueck. cv_got: es sind
 * n Cluster ab sec geworden; war das nicht der Wunsch, wird der Inhalt kopiert */
extern struct vnode *cv_dst;
uint32_t cv_next(uint32_t *n);
int  cv_got(uint32_t sec, uint32_t n, int same);

/* Was beim Lesen auffiel und das Umwandeln nicht mitnimmt */
#define CV_LINK    1                    /* Verweis auf eine andere Datei */
#define CV_SPECIAL 2                    /* Geraet und dergleichen */
#define CV_ATTR    4                    /* erweiterte Attribute, Rechte, weitere Inhalte */
#define CV_NAMES   8                    /* hat mehrere Namen */
extern uint32_t cv_seen;
#endif
