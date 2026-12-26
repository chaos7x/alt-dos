/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - native API, gemeinsam fuer Kernel und Subsysteme
 *
 * Neutral: kein Name, kein Fehler und keine Regel gehoert Win32, FAPI oder
 * POSIX (docs/KERNEL-7X.md, "Schichten"). Programme rufen sie nicht selbst,
 * nur die Bibliotheken der Subsysteme.
 *
 * VERSUCH: Nummern und Strukturen sind noch NICHT festgeschrieben.
 *
 * Aufruf: INT C0h, EAX = Nummer, EBX ECX EDX ESI EDI = Argumente. Ergebnis in
 * EAX, alle anderen Register bleiben. Negativ (-1 bis -4095) = NK_E_*.
 * Nummer: Bits 13:12 waehlen die Tabelle (bisher nur 0), 11:0 den Platz. */
#ifndef NKAPI_H
#define NKAPI_H

#include <stdint.h>

#define NK_VECTOR       0xC0

/*                      Nr     EBX, ECX, ...                    Ergebnis    */
#define NK_EXIT          0  /* rc                               -           */
#define NK_WRITE         1  /* Handle, Puffer, Laenge           Laenge      */
#define NK_CLOSE         2  /* Handle                           0           */
#define NK_CREATE        3  /* NKO_*, Anfangswert               Handle      */
#define NK_SIGNAL        4  /* Handle, Anzahl (nur Zaehler)     0           */
#define NK_RESET         5  /* Handle (Ereignis)                0           */
#define NK_WAIT          6  /* Handles, Anzahl, NKW_*, ms       siehe unten */
#define NK_PROC_START    7  /* struct nk_start *                Handle      */
#define NK_PROC_KILL     8  /* Handle, rc                       0           */
#define NK_PROC_INFO     9  /* Handle, struct nk_procinfo *     0           */
#define NK_THREAD_START 10  /* Einsprung, Stapelende, Argument, Prio  Handle */
#define NK_THREAD_EXIT  11  /* -                                -           */
#define NK_YIELD        12  /* -                                0           */
#define NK_MEM_ALLOC    13  /* Adresse oder 0, Groesse, NKP_*   Adresse     */
#define NK_MEM_FREE     14  /* Adresse, Groesse                 0           */
#define NK_MEM_PROTECT  15  /* Adresse, Groesse, NKP_*          0           */
#define NK_CLOCK        16  /* uint64_t * (Mikrosekunden)       0           */
#define NK_FILTER       17  /* Maske erlaubter Aufrufe          0           */
#define NK_SYSINFO      18  /* struct nk_sysinfo *              0           */
#define NK_NCALLS       19

/* NK_CREATE */
#define NKO_EVENT        0  /* bleibt gesetzt bis NK_RESET */
#define NKO_EVENT_AUTO   1  /* weckt einen, ist dann wieder aus */
#define NKO_SEM          2
#define NKO_MUTEX        3  /* Freigabe mit NK_SIGNAL */

/* NK_WAIT: auf 0 bis 64 Handles (0 = nur schlafen). Ergebnis: Nummer in der
 * Liste, + NK_ABANDONED bei verwaistem Mutex, oder NK_E_TIMEOUT. */
#define NKW_ANY          0
#define NKW_ALL          1
#define NK_FOREVER       0xFFFFFFFFUL
#define NK_ABANDONED     0x80

/* Rechte je Seite; 0 = nur reserviert. Speicher belegt erst der Zugriff. */
#define NKP_R            1
#define NKP_W            2
#define NKP_X            4  /* ohne NX-Bit nur zur Kenntnis */

#define NK_NSTD          3
struct nk_start {
    const char *name;       /* bisher: Name eines mitgeladenen Programms */
    uint32_t    name_len;
    const char *args;
    uint32_t    args_len;   /* bis NK_ARGMAX */
    int32_t     std[NK_NSTD];   /* werden Handle 0-2 des neuen, -1 = keins */
    uint32_t    filter;     /* wird mit dem eigenen Filter verknuepft */
};
#define NK_ARGMAX        512
#define NK_ALLCALLS      0xFFFFFFFFUL

struct nk_procinfo {
    uint32_t state;         /* NKS_* */
    int32_t  rc;
    uint32_t fault;         /* bei NKS_FAULT: Ausnahme, bei Speichermangel */
    uint32_t fault_addr;    /* NK_FAULT_NOMEM; Adresse bei Seitenfehler */
    uint32_t fault_ip;
};
#define NKS_RUN          0
#define NKS_EXIT         1
#define NKS_KILLED       2
#define NKS_FAULT        3
#define NK_FAULT_NOMEM   0x100

struct nk_sysinfo {
    uint32_t free_pages, threads, procs, switches;
};

#define NK_E_NOCALL     (-1)    /* Nummer nicht belegt */
#define NK_E_ARG        (-2)
#define NK_E_PTR        (-3)    /* Zeiger zeigt nicht auf eigenen Speicher */
#define NK_E_HANDLE     (-4)    /* kein oder falsches Handle */
#define NK_E_NOMEM      (-5)
#define NK_E_TIMEOUT    (-6)
#define NK_E_NOTFOUND   (-7)
#define NK_E_FORMAT     (-8)    /* kein ausfuehrbares Programm */
#define NK_E_DENIED     (-9)
#define NK_E_INTR       (-10)

#endif
