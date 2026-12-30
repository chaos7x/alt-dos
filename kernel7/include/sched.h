/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Threads, Zeitgeber und Warten (docs/KERNEL7-START.md)
 *
 * Zusammenhang, in dem ein Aufruf erlaubt ist:
 *   [T]  nur aus einem Thread mit Interrupts an und ohne preempt_disable
 *   [I]  auch aus Interrupts und Zeitgebern
 */
#ifndef SCHED_H
#define SCHED_H

#include "kern.h"
#include "hal.h"
#include "list.h"

/* Prioritaeten: hoeher geht vor. 0 gehoert dem Leerlauf. Ab PRIO_RT ist
 * Echtzeit (Ton): Vorrang vor allem Normalen, aber mit Bremse. */
#define NPRIO        32
#define PRIO_LOW     4
#define PRIO_NORMAL  8
#define PRIO_HIGH    12
#define PRIO_RT      16

/* Kopf jedes Kernelobjekts, das hinter einem Handle stehen kann (kobj.c) */
enum { KO_CONSOLE, KO_SYNC, KO_THREAD, KO_PROC, KO_FILE, KO_PIPER, KO_PIPEW,
       KO_NULL, KO_SCREEN, KO_SOCK, KO_FS, KO_DISPLAY, KO_VIEW, KO_PORT,
       KO_SERIAL, KO_PARALLEL, KO_SOUND };
struct kobj {
    uint32_t refs;
    uint8_t kind;                       /* KO_* */
    struct waitobj *wo;                 /* 0: darauf kann man nicht warten */
};
void kobj_put(struct kobj *k);          /* [I] letzter Verweis: frei */

/* --- timer.c ------------------------------------------------------------ */

/* fn laeuft im Interrupt, Interrupts aus: kurz halten, nie warten */
struct timer {
    struct list node;                   /* next == 0: laeuft nicht */
    uint64_t when;                      /* Zeitpunkt nach hal_clock() */
    void (*fn)(struct timer *);
};

void timer_set(struct timer *t, uint64_t when);     /* [I] auch umstellen */
void timer_cancel(struct timer *t);                 /* [I] */
void timer_irq(void);                   /* von der HAL */

/* --- wait.c: worauf ein Thread warten kann ------------------------------ */

enum { WO_MANUAL, WO_AUTO, WO_SEM, WO_MUTEX };

struct waitobj {
    uint8_t type;                       /* WO_* */
    uint8_t abandoned;                  /* Mutex: Besitzer endete damit */
    int32_t count;                      /* Ereignis 0/1, Zaehler, Tiefe */
    struct list waiters;                /* struct waitblk.node */
};

struct mutex {
    struct waitobj o;                   /* muss vorn stehen */
    struct thread *owner;
    struct list held;                   /* in owner->held */
};

/* fuer einen, den schon jemand nehmen kann, bevor sein Treiber laeuft */
#define MUTEX_INIT(m) { .o = { .type = WO_MUTEX, .waiters = { &(m).o.waiters, &(m).o.waiters } } }

/* ein wartender Thread an einem Objekt; liegt auf seinem Stapel */
struct waitblk {
    struct list node;
    struct thread *thread;
    struct waitobj *obj;
};

#define WAIT_MAX        64
#define WAIT_FOREVER    0xFFFFFFFFUL
#define WAIT_TIMEOUT    (-1)
#define WAIT_KILLED     (-2)            /* nur wait_user */
#define WAIT_ABANDONED  0x80            /* + Nummer: Mutex war verwaist */

void event_init(struct waitobj *o, int type, int set);  /* WO_MANUAL/AUTO */
void event_set(struct waitobj *o);                  /* [I] */
void event_reset(struct waitobj *o);                /* [I] */
void sem_init(struct waitobj *o, int32_t count);
void sem_post(struct waitobj *o, int32_t n);        /* [I] */
void mutex_init(struct mutex *m);
int  mutex_lock(struct mutex *m);                   /* [T] 0 oder ABANDONED */
void mutex_unlock(struct mutex *m);                 /* nur der Besitzer */

/* [T] Auf eines (all = 0) oder alle Objekte zugleich warten, hoechstens ms
 * Millisekunden (0 = nur nachsehen, dann auch [I]). Ergebnis: Nummer des
 * Objekts (bei "alle" 0), dazu WAIT_ABANDONED, oder WAIT_TIMEOUT. Bei
 * "alle" wird nichts genommen, bevor alle frei sind; dasselbe Objekt darf
 * dort nicht zweimal stehen. */
int  wait_many(struct waitobj *const *obj, unsigned n, int all, uint32_t ms);
/* fuer Kernelaufrufe: endet auch, wenn der Prozess beendet wird */
int  wait_user(struct waitobj *const *obj, unsigned n, int all, uint32_t ms);
void wait_interrupt(struct thread *t);  /* Interrupts aus */
int  wait_one(struct waitobj *o, uint32_t ms);

/* --- sched.c ------------------------------------------------------------ */

enum { T_READY, T_RUN, T_WAIT, T_DEAD };

struct process;

struct thread {
    struct kobj k;                      /* muss vorn stehen */
    uint32_t sp;                        /* Stapelzeiger, solange er ruht */
    void *stack;                        /* unterste Adresse */
    struct list run;                    /* in der Warteschlange */
    uint8_t state;
    uint8_t prio;                       /* wirksam: mit Erbe und Bremse */
    uint8_t base;                       /* eingestellt */
    uint8_t fresh;                      /* seit der letzten Scheibe neu */
    uint8_t braked;                     /* Echtzeit: Anteil verbraucht */
    uint8_t wait_all;
    uint8_t nwb;                        /* gerade erwartete Objekte */
    uint8_t killable;                   /* wartet in einem Kernelaufruf */
    struct waitblk *wb;
    int wait_rc;
    struct timer tmo;                   /* Frist des Wartens */
    struct list held;                   /* gehaltene Mutexe */
    struct waitobj done;                /* gesetzt, wenn er geendet hat */
    struct timer rt_tmr;                /* Ende der Bremse */
    uint64_t rt_win, rt_in;             /* Abschnitt, letzter Einsatz */
    uint32_t rt_used;
    struct process *proc;               /* 0: Kernel-Thread */
    struct list plink;                  /* in proc->threads */
    uint8_t v86;                        /* NK_VCPU laeuft: 1 Real, 2 Protected Mode */
    void *fpu;                          /* Ablage, ab dem ersten Gebrauch */
    const char *name;
    void (*fn)(void *);
    void *arg;
    struct dev *dev;                    /* dessen Treiber er gerade startet (dev.h) */
};

extern struct thread *current;
extern uint32_t sched_switches, sched_threads;

/* Ergebnis 0: kein Speicher. Der Verweis gehoert dem Rufer: warten mit
 * wait_one(&t->done, ...), am Ende thread_put. */
struct thread *thread_create(void (*fn)(void *), void *arg, int prio,
                             const char *name);     /* [T] */
struct thread *thread_create_in(struct process *p, void (*fn)(void *),
                                void *arg, int prio, const char *name);
static inline void thread_put(struct thread *t) { kobj_put(&t->k); }
void thread_exit(void) __noreturn;                  /* [T] */
void thread_yield(void);                            /* [T] */
void thread_sleep(uint32_t ms);                     /* [T] */
void thread_set_prio(struct thread *t, int prio);   /* [I] */

/* kurze Abschnitte, in denen kein anderer Thread laufen darf; Interrupts
 * bleiben an. Schachtelbar, darin nie warten. */
void preempt_disable(void);
void preempt_enable(void);

/* fuer wait.c und die HAL; Interrupts sind aus */
void sched_irq_exit(void);
void sched_ready(struct thread *t);
void sched_block(uint32_t irqs);        /* state ist gesetzt */
void sched_charge(void);                /* Interrupts aus */
void sched_reprio(struct thread *t);
void sched_end(uint32_t irqs);          /* Umschalten, wenn noetig; Ende */
void mutex_abandon_all(struct thread *t);

#endif
