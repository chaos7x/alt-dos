/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - gemeinsam fuer die Teile von PROCFS.BIN (procfs.c, procsys.c):
 * alles im Segment PTEXT (Selektor KPROCFS), nahe Aufrufe untereinander.
 * Als letztes Include (zieht k2.h).
 */
#ifndef PROCFS_H
#define PROCFS_H
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "gpt.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "task.h"
#include "k2.h"

/* Texte im Codesegment, gelesen ueber CS bzw. KPROCFS (DGROUP ist knapp) */
#define KS      __based(__segname("_CODE"))
#define PF(s, ...) do { static const char KS f_[] = s; pf(f_, __VA_ARGS__); } while (0)
#define P0(s)   do { static const char KS f_[] = s; pf(f_); } while (0)
#define K       ((struct kst __far *)MK_FP(kst_sel, 0))
/* Fernzeiger auf einen Text im Codesegment: ueber einen __based-Zeiger
   (Parameter, ?:) laese Watcom aus DS */
#define CSP(a)  ((const char __far *)MK_FP(KPROCFS, (unsigned)(a)))

extern int current, klock, sys_drive;
extern unsigned alloc_units;
extern unsigned short irq_hcs[48], bios_ports[7], fpu_ok;
extern unsigned char cpu_386;
extern struct ifs_driver pfs_driver;
extern signed char join_drv[NVOL], subst_drv[NDRIVE];
extern int aud_drv;                     /* audio.c, -1 = keiner           */
extern unsigned di_sel;                 /* apm.c: struct drv_info je Treiber */
#define DI(d)   ((struct drv_info __far *)MK_FP(di_sel, (d) * sizeof(struct drv_info)))

/* Eintrag: Verzeichnis dir, darin Name n; sub != 0 ist ein Verzeichnis,
   sonst erzeugt f(t) den Inhalt (t = Prozess bzw. Thread oder -1;
   wer kein t braucht, ist f(void)); w != 0: beschreibbar mit einer Zahl
   (P:\\SYS), -> 0 oder IFS_DENIED (ungueltiger Wert) */
struct pent {
    char          n[20];
    unsigned char dir, sub;
    void        (*f)();
    int         (*w)(unsigned v);
};
enum { D_NONE, D_ROOT, D_PID, D_NET, D_SYS, D_SKERN, D_SFS, D_SVM, D_IPC, D_BUS,
       D_BPCI, D_BUSB, D_BINP, D_TTY, D_TTYDRV, D_DRIVER, D_ASOUND, D_TASK, D_TID,
       D_FS, D_CIFS,
       D_SDEV, D_SCD, D_SNET, D_SIP4, D_SRND };

/* procfs.c */
void ch(char c);
int  full(void);                        /* Fenster voll, aufhoeren        */
void __far pf(const char __far *f, ...);
unsigned long ddiv(unsigned long v, unsigned dv, unsigned *r);
unsigned long dbase(int i);             /* physische Basis eines GDT-Eintrags */
void ipaddr(const unsigned char *a);
void macaddr(const unsigned char *m);
int  alive(int t);
void sec(unsigned long tk);
const char __far *tname(int t);
#ifdef CPU386
int  cpuid(unsigned long *q);
#endif
void p_maps(int t);
struct pmem { unsigned long sz, in, out, shr; unsigned n; };
void pmem(int t, struct pmem *m);       /* Speicher eines Prozesses (Seiten) */
char statech(int t);                    /* R, S, D, T wie Linux           */
unsigned long epoch(unsigned long st);  /* Uhr (FAT-Format) -> seit 1970  */

/* procsys.c */
void g_iomem(void), g_ioports(void), g_dma(void), g_pci(void), g_bpci(void);
void g_busb(void), g_binp(void), g_devices(void), g_partitions(void);
void g_cmdline(void), g_apm(void), g_buddy(void), g_mtrr(void), g_fb(void);
void g_serial(void), g_rtc(void), g_cards(void), g_shm(void), g_sem(void);
void g_msg(void), g_pipes(void), g_ostype(void), g_osrel(void), g_osver(void);
void g_host(void), g_domain(void), g_pidmax(void), g_filenr(void);
void g_swappy(void);
int  w_swappy(unsigned v);
void g_filemax(void), g_shmmni(void), g_msgmni(void), g_shmmax(void);
void n_dev(void), n_inet(void), n_inet6(void), n_tcp(void), n_tcp6(void);
void n_udp(void), n_udp6(void), n_sockets(void), n_arp(void), n_ndisc(void);
void n_route(void), n_pnp(void), n_sockstat(void);
void n_snmp(void), n_snmp6(void), n_netstat(void), n_tcpinfo(void);
void g_cifs(void), g_cifsst(void);
void p_stat(int t), p_statm(int t), p_comm(int t), p_limits(int t), p_root(int t);
void p_wchan(int t);
/* seit 01.01.2027 (Abgleich mit Linux) */
void g_consoles(void), g_cdinfo(void), g_ttl(void), g_zero(void), g_ports(void);
void g_bootid(void), g_uuid(void), g_ttydrv(void);
void n_route6(void), n_sockst6(void), n_fw(void);
void p_exe(int t), p_io(int t), p_tio(int t), p_sched(int t), p_smaps(int t);
void p_childr(int t);
#endif
