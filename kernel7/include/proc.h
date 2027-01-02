/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Kernelobjekte, Adressraeume, Prozesse */
#ifndef PROC_H
#define PROC_H

#include "sched.h"
#include "nkapi.h"

/* --- kobj.c: Objekte hinter Handles ------------------------------------- */

struct ksync {                          /* Ereignis, Zaehler, Mutex */
    struct kobj k;
    struct mutex m;                     /* m.o gilt fuer alle Arten */
    struct list brk;                    /* Strg+C: in der Liste; sonst 0 */
};

void         kobj_get(struct kobj *k);
struct ksync *ksync_new(int type, int32_t start);       /* 0: kein Speicher */
extern struct kobj nulldev;

/* --- cons.c: Sitzungen -------------------------------------------------- */

struct console;                         /* beginnt mit struct kobj */
extern struct console cons_first;
extern struct kobj screen;              /* fuer den Konsolendienst */
struct console *cons_new(uint32_t kind);        /* [T] NKC_*; 0: kein Speicher */
void     cons_free(struct console *c);  /* von kobj_put */
int      cons_attach(struct console *c, const char *name);
void     cons_detach(struct console *c, const void *owner);
void     cons_next(int dir);            /* [I] */
void     cons_sys_key(uint32_t e);      /* [I] NKE_* */
int      cons_session(uint32_t nr, struct nk_session *s);
int      cons_show(struct console *c, uint32_t id);
int      cons_kill(uint32_t id);
void     cons_bar(unsigned i, const uint16_t *c);
uint32_t cons_events(void);
uint32_t cons_nr(const struct console *c);
void     cons_key(uint16_t k);          /* [I] */
void     cons_break(void);              /* [I] */
void     cons_add_break(struct console *c, struct ksync *s);
int32_t  cons_read(struct console *c, uint16_t *d, uint32_t n);
struct waitobj *cons_ready(struct console *c);
int      cons_full(struct console *c, const void *owner, int on, int raw);
int      cons_raw(void);                        /* vorn gilt NKC_RAW */
void     cons_rawkey(uint16_t k, uint16_t code);        /* [I] */
void     cons_info(struct console *c, struct nk_coninfo *i);
void     cons_title(struct console *c, const char *t);
void     cons_cursor(struct console *c, uint32_t row, uint32_t col, int hidden);
int32_t  cons_image(struct console *c, const void *owner, const struct nk_picture *im);
uint32_t cons_look(struct console *c, uint32_t pos, uint16_t *z, uint32_t n);
void     cons_cells(struct console *c, uint32_t pos, const uint16_t *z,
                    uint32_t n);
void     cons_flush(void);
void     cons_print(struct console *c, const char *s, size_t n,
                    uint32_t color);    /* 0 = wie immer */

struct kobj *cons_view(struct console *c, int32_t *err);        /* [T] */
void     cons_view_close(struct kobj *k);
void     cons_view_get(struct kobj *k, struct nk_view *h);
void     cons_view_row(struct kobj *k, unsigned r, uint16_t *d);
int      cons_view_key(struct kobj *k, uint16_t key);  /* 0 = kein Platz */
int      cons_gfx(struct console *c);   /* 0 oder NK_E_BUSY */
void     cons_gfx_end(void);
int      cons_gfx_front(void);          /* [I] */
void     cons_hidden(void);             /* [I] */
void     cons_hold(void);               /* [T] */
void     cons_release(int points);

/* display.c: nur aufrufen, solange es eine Anzeige gibt */
struct kobj *disp_open(int32_t *err);   /* [T] err NK_E_NOTFOUND: keine Karte */
void     disp_close(struct kobj *k);
int32_t  disp_read(struct kobj *k, uint32_t buf, uint32_t len);
int32_t  disp_ctl(struct kobj *k, const uint32_t *a);
void     disp_show(int on);             /* [I] von cons.c */
void     disp_input(const struct nk_input *e);  /* [I] */
extern uint8_t disp_there;              /* display.c ist noch im Speicher */

/* port.c */
struct kobj *port_new(uint32_t name, uint32_t len, int32_t *err);
int32_t  port_connect(uint32_t name, uint32_t len, struct kobj **e, uint32_t who);
int32_t  port_accept(struct kobj *k, struct kobj **e);
void     port_close(struct kobj *k);
struct kobj *serial_open(uint32_t n, int32_t *err);     /* drivers/serial.c */
int  serial_there(uint16_t port);
void     serial_close(struct kobj *k);
int32_t  serial_read(struct kobj *k, uint32_t buf, uint32_t len, int nowait);
int32_t  serial_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait);
int32_t  serial_ctl(struct kobj *k, uint32_t p, uint32_t set);
struct kobj *lpt_open(uint32_t n, int32_t *err);        /* drivers/parport.c */
int  parport_there(uint16_t port);
void     lpt_close(struct kobj *k);
int32_t  lpt_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait);

/* sound.c: nur aufrufen, solange es eine Karte gibt */
extern uint8_t snd_there;
struct kobj *snd_open(uint32_t art, int32_t *err);
void     snd_close(struct kobj *k);
int32_t  snd_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait);
int32_t  snd_read(struct kobj *k, uint32_t buf, uint32_t len, int nowait);
int32_t  snd_ctl(struct kobj *k, const uint32_t *a);
/* fuer cdaudio.c: Strom mit 44100 Hz, 16 Bit, stereo. snd_feed wartet, bis alles aus den
 * Seiten untergebracht ist, snd_finish, bis alles zu hoeren war; beide enden bei *quit,
 * sofort nach snd_poke */
void     snd_levels(const uint8_t *v); /* beim Start, nur wenn snd_there */
struct kobj *snd_open_cd(int *err);
void     snd_feed(struct kobj *k, const uint32_t *page, uint32_t len, volatile uint8_t *quit);
void     snd_finish(struct kobj *k, volatile uint8_t *quit);
void     snd_poke(struct kobj *k);
void     snd_hold(struct kobj *k, int on);              /* anhalten */
uint32_t snd_heard(struct kobj *k);     /* Byte, die zu hoeren waren */

/* pipe.c */
int     pipe_new(struct kobj **r, struct kobj **w);
void    pipe_close(struct kobj *k);     /* letzter Verweis auf ein Ende */
int32_t pipe_read(struct kobj *k, uint32_t buf, uint32_t len);
int32_t pipe_write(struct kobj *k, uint32_t buf, uint32_t len);
int32_t pipe_try(struct kobj *k, uint32_t buf, uint32_t len);

struct vnode;
struct file {                           /* geoeffnete Datei */
    struct kobj k;
    struct vnode *vn;
    uint32_t flags;                     /* NKF_* */
    struct mutex lock;                  /* Stelle; darf beim Lesen warten */
    uint32_t pos;                       /* Verzeichnis: Eintrag */
};

/* Handle-Tabelle je Prozess: beginnt klein, waechst bis HANDLE_MAX */
#define HANDLE_MIN   8
#define HANDLE_MAX   504
struct handles {
    struct kobj **tab;
    uint32_t n;
};
int32_t      handle_new(struct handles *h, struct kobj *k);  /* nimmt den
                                         * Verweis nur bei Erfolg */
int          handle_set(struct handles *h, uint32_t nr, struct kobj *k);
int32_t      handle_put(struct handles *h, uint32_t nr, struct kobj *k);
                                        /* Platz frei machen und belegen */
struct kobj *handle_get(struct handles *h, int32_t nr);  /* mit Verweis */
int          handle_close(struct handles *h, int32_t nr);
void         handle_close_all(struct handles *h);

/* --- vm.c: Adressraum --------------------------------------------------- */

#define USER_LO     0x00010000UL        /* darunter faengt Nullzeiger ab */
#define USER_HI     0x7FFF0000UL
#define USER_STACK  0x00100000UL        /* reserviert, nicht belegt */

struct region {
    struct list node;                   /* nach Adresse geordnet */
    uint32_t lo, hi;                    /* [lo, hi), ganze Seiten */
    uint32_t prot;                      /* NKP_* */
    const char *src;                    /* Abbild ab lo: im Kernel */
    struct vnode *vn;                   /* oder in einer Datei ... */
    uint32_t pg;                        /* ... ab dieser Seite */
    uint32_t dev;                       /* HP_DEV, HP_WC: pg = Adresse der
                                         * Karte >> 12 */
    uint32_t srclen;                    /* dahinter Nullen */
    struct shm *shm;                    /* geteilt, ab Seite pg */
};

struct vm {
    struct hal_as as;
    uint32_t lo;                        /* ab hier gueltig, sonst USER_LO */
    struct list regions;
    struct mutex lock;
    uint32_t *alias;                    /* DOS-Box: was vm_alias ab VM_ALIAS_LO
                                         * zeigt, je Seite die Quelle oder 1 */
};

int      vm_init(struct vm *vm);
void     vm_destroy(struct vm *vm);
int      vm_add(struct vm *vm, uint32_t lo, uint32_t len, uint32_t prot,
                const char *src, struct vnode *vn, uint32_t pg,
                uint32_t srclen);
int32_t  vm_alloc(struct vm *vm, uint32_t addr, uint32_t len, uint32_t prot);
/* NKP_SHARE: neuer geteilter Speicher (from 0) oder der ab at von from */
int32_t  vm_share(struct vm *vm, uint32_t addr, uint32_t len, uint32_t prot,
                  struct vm *from, uint32_t at);
/* Speicher einer Karte zeigen, phys und len auf Seiten; dev: HP_DEV, HP_WC */
int32_t  vm_device(struct vm *vm, uint32_t phys, uint32_t len, uint32_t dev);
int      vm_free(struct vm *vm, uint32_t addr, uint32_t len);
int      vm_protect(struct vm *vm, uint32_t addr, uint32_t len, uint32_t prot);
void     vm_count(struct vm *vm, struct nk_procstat *s);
#define VM_ALIAS_LO 0xA0000UL
#define VM_NALIAS   112                 /* bis 10FFFFh */
int      vm_alias(struct vm *vm, uint32_t at, uint32_t from, uint32_t n);
int      vm_fault(struct vm *vm, uint32_t addr, int write);
                                        /* 0 oder NK_E_PTR, _NOMEM, _IO */

/* Speicher des laufenden Programms; 0 oder NK_E_PTR. [T] */
int      copy_in(void *d, uint32_t user, uint32_t n);
int      copy_out(uint32_t user, const void *s, uint32_t n);

/* --- proc.c ------------------------------------------------------------- */

struct process {
    struct kobj k;                      /* ein Verweis fuer alle Threads */
    struct vm vm;
    struct handles h;
    struct list threads;                /* struct thread.plink */
    uint32_t nthreads;
    uint32_t filter[2];                 /* erlaubte Aufrufe, 1 Bit je */
    uint32_t id, parent;
    struct vcpu *vcpu;                  /* NK_VCPU oder 0 (x86/v86.c) */
    uint8_t dying;                      /* Threads enden vor Ring 3 */
    struct list all;
    struct process *master;             /* endet er, endet dieser auch */
    struct nk_procinfo info;
    struct waitobj done;
    struct console *con;                /* Sitzung oder 0 */
    uint64_t cpu, started;              /* hal_cycles, hal_clock */
    uint8_t fixed;                      /* von aussen nicht zu beenden */
    char *args;                         /* hoechstens NK_ARGSHOW, oder 0 */
    char name[16];
};
extern uint32_t nprocs;

struct start {                          /* Angaben im Kernelspeicher */
    const char *name;                   /* Pfad oder Programm im Kernel */
    uint32_t name_len;
    const char *args;
    uint32_t args_len;
    const char *env;
    uint32_t env_len;
    int tied;
    int prio;                           /* 0: normal */
    int fixed;
    struct console *con;
    struct kobj *std[NK_NSTD];
    uint64_t filter;
    const void *image;                  /* statt der Datei: schon geladen */
    uint32_t image_size;
};

int32_t proc_start(const struct start *s, struct process **out);
int     proc_thread(struct process *p, uint32_t ip, uint32_t sp, uint32_t arg,
                    int prio, struct thread **out);
void    proc_end(struct process *p, uint32_t state, int32_t rc);
void    proc_end_session(const struct console *c);      /* Interrupts aus */
void    proc_leave(void) __noreturn;    /* der laufende Thread endet */
void    proc_fault(uint32_t vec, uint32_t ip, uint32_t addr, int write);

struct process *proc_find(uint32_t id); /* mit Verweis oder 0 */
int32_t proc_next(uint32_t id, struct nk_procstat *s);  /* [T] */
extern uint32_t freed_pages;
void    proc_free_programs(void);       /* die mitgeladenen; keins laeuft */

struct program { const char *name; const char *lo, *hi; };
extern const struct program programs[];     /* progs.asm, name 0 = Ende */

/* config.c - CONFIG.SYS */
struct bootcfg {
    int step;                           /* F8: jede Zeile fragen */
    uint8_t notstart;                   /* F5 */
    uint8_t check_set;                  /* AUTOCHECK= stand da: nur diese */
    uint32_t check;                     /* Laufwerke, Bit 0 = A: */
    char shell[128];                    /* PROTSHELL=, CP437 */
};
int         config_sys(struct bootcfg *c);      /* [T] 0 = kein Speicher */
const char *config_run(unsigned i);
void        config_check(const struct bootcfg *c);      /* [T] AUTOCHK.EXE */
/* main.c: Programm aus dem Speicher (Seitengrenze), Rueckgabewert oder NK_E_* */
int32_t     run_image(const char *name, const char *args, const void *lo,
                      uint32_t size);
extern char *boot_env;                  /* Umgebung der ersten Programme */
extern uint32_t boot_env_len;

/* syscall.c */
int32_t syscall(uint32_t nr, const uint32_t a[5]);

#endif
