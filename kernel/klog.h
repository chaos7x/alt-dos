/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS - Protokoll des Kernels (klog.c, DMESG) */
#ifndef KLOG_H
#define KLOG_H

/* Stufen wie Linux; im Ring steht am Zeilenanfang '[' fuer INFO, sonst
   das Byte 10h + Stufe an seiner Stelle (DMESG, PROCFS und panic.c setzen
   es zurueck) - so kostet die Stufe keinen Platz */
#define KL_CRIT     2
#define KL_ERR      3
#define KL_WARN     4
#define KL_NOTICE   5
#define KL_INFO     6
#define KL_DEBUG    7
#define KL_ISLVL(c) (((c) & 0xF8) == 0x10)

extern unsigned klog_sz;                /* Groesse des Rings (2^n)        */
extern unsigned char klog_lvl;          /* Stufe der naechsten Zeile, danach
                                           wieder KL_INFO                 */
void     __far klog(unsigned sel, unsigned off, unsigned n);
unsigned __far klog_read(unsigned usel, unsigned buf, unsigned len, unsigned pos);
/* nur ins Protokoll: %s nah, %S fern, %c %u %x %lu %lx %08lx, %% */
void     __far klf(unsigned lvl, const char __far *f, ...);
#define KL(lvl, s, ...) do { static const char __based(__segname("_CODE")) f_[] = s; \
                             klf(lvl, f_, __VA_ARGS__); } while (0)
struct drv_req;
void     __far klog_disk(int d, struct drv_req *r);     /* Auftrag misslang */
void     __far klog_init(void);         /* Ring anlegen (nach mem_init)   */
void     __far klog_boot(void);         /* Rechner: BIOS-Karte, CPU, RAM  */
void     __far klog_pci(void);
void     __far klog_vols(void);         /* Platten, Laufwerke, Cache      */
#endif
