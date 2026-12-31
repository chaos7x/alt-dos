/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MOUCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 4): Mou*
 * auf die Maus-FAPI (NKD_MOUOPEN, NKD_MOUREADEVENT, NKD_MOUSHOWPTR).
 * Zeile/Spalte sind Textzellen der Sitzung wie bei der FAPI. Die FAPI
 * meldet Tastenzustand und Stelle; die Ereignisbits von OS/2 (bewegt mit
 * Taste n gedrueckt ...) entstehen hier aus dem Vergleich mit dem letzten
 * Ereignis. Ein vorausgelesenes Ereignis haelt MouGetNumQueEl.
 */
#include "os2dll.h"

const char os2_mod[] = "MOUCALLS";

#define ERROR_MOUSE_NO_DEVICE   385
#define ERROR_MOUSE_INV_HANDLE  386
#define ERROR_MOUSE_INV_PARMS   387

static unsigned opened, nbtn, mask = 0x7F, lrow, lcol, lbtn, have;
static struct fapi_mouevtime ev, pend;

USHORT API MOUOPEN(PSZ drv, PUSHORT h)
{
    (void)drv;
    nbtn = F(NKD_MOUOPEN, 0, 0, 0);
    if (!nbtn || nbtn >= NK_E_FIRST) {
        *h = 0;
        return ERROR_MOUSE_NO_DEVICE;
    }
    opened = 1;
    have = 0;
    *h = 1;
    return NO_ERROR;
}

USHORT API MOUCLOSE(USHORT h)
{
    if (h != 1 || !opened)
        return ERROR_MOUSE_INV_HANDLE;
    F(NKD_MOUSHOWPTR, 0, 0, 0);
    opened = 0;
    return NO_ERROR;
}

#define CHK() if (h != 1 || !opened) return ERROR_MOUSE_INV_HANDLE

USHORT API MOUGETNUMBUTTONS(PUSHORT n, USHORT h)  { CHK(); *n = nbtn; return 0; }
USHORT API MOUGETNUMMICKEYS(PUSHORT n, USHORT h)  { CHK(); *n = 8; return 0; }
USHORT API MOUGETDEVSTATUS(PUSHORT s, USHORT h)   { CHK(); *s = 0; return 0; }
USHORT API MOUSETDEVSTATUS(PUSHORT s, USHORT h)   { CHK(); (void)s; return 0; }
USHORT API MOUGETEVENTMASK(PUSHORT m, USHORT h)   { CHK(); *m = mask; return 0; }
USHORT API MOUSETEVENTMASK(PUSHORT m, USHORT h)   { CHK(); mask = *m; return 0; }
USHORT API MOUSYNCH(USHORT w)                      { (void)w; return NO_ERROR; }

USHORT API MOUDRAWPTR(USHORT h)
{
    CHK();
    F(NKD_MOUSHOWPTR, 1, 0, 0);
    return NO_ERROR;
}

/* Rechteck wird nicht ausgewertet: der Zeiger verschwindet ganz */
USHORT API MOUREMOVEPTR(PVOID rect, USHORT h)
{
    (void)rect;
    CHK();
    F(NKD_MOUSHOWPTR, 0, 0, 0);
    return NO_ERROR;
}

USHORT API MOUGETPTRPOS(PUSHORT pos, USHORT h)
{
    struct fapi_mouevtime z;            /* neuestes, bleibt in der Schlange */
    CHK();
    if (FS(NKD_MOUREADEVENT, LOC(&z), MOU_TIME | MOU_PEEK, 0) == 0 && z.e.row != 0xFF) {
        pos[0] = z.e.row;
        pos[1] = z.e.col;
    } else if (have && pend.e.row != 0xFF) {
        pos[0] = pend.e.row;
        pos[1] = pend.e.col;
    } else {
        pos[0] = lrow;
        pos[1] = lcol;
    }
    return NO_ERROR;
}

USHORT API MOUSETPTRPOS(PUSHORT pos, USHORT h)
{
    CHK();
    lrow = pos[0];                      /* die FAPI setzt den Zeiger nicht */
    lcol = pos[1];
    return NO_ERROR;
}

USHORT API MOUGETSCALEFACT(PUSHORT s, USHORT h)
{
    CHK();
    s[0] = 16;
    s[1] = 8;
    return NO_ERROR;
}

USHORT API MOUSETSCALEFACT(PUSHORT s, USHORT h) { CHK(); (void)s; return 0; }

/* ein Ereignis der FAPI holen (ins eigene ev) -> 1 da */
static int fetch(unsigned wait)
{
    unsigned i;
    if (have) {
        have = 0;
        for (i = 0; i < sizeof(ev); i++)
            ((char *)&ev)[i] = ((char *)&pend)[i];
        return 1;
    }
    return F(NKD_MOUREADEVENT, OWN(&ev), MOU_TIME | (wait ? MOU_WAIT : 0), 0) == 0;
}

USHORT API MOUGETNUMQUEEL(PUSHORT q, USHORT h)
{
    unsigned i;
    CHK();
    if (!have && fetch(0)) {
        for (i = 0; i < sizeof(ev); i++)
            ((char *)&pend)[i] = ((char *)&ev)[i];
        have = 1;
    }
    q[0] = have;
    q[1] = 16;
    return NO_ERROR;
}

USHORT API MOUFLUSHQUE(USHORT h)
{
    CHK();
    have = 0;
    while (fetch(0))
        ;
    return NO_ERROR;
}

/* MOUEVENTINFO: fs, Zeit (ms), Zeile, Spalte; *wait 1 = warten */
USHORT API MOUREADEVENTQUE(PUSHORT e, PUSHORT wait, USHORT h)
{
    unsigned fs, moved, b, neu, los;
    unsigned long t;
    CHK();
    if (*wait > 1)
        return ERROR_MOUSE_INV_PARMS;
    for (;;) {
        if (!fetch(*wait)) {
            e[0] = e[1] = e[2] = e[3] = e[4] = 0;
            return NO_ERROR;
        }
        if (ev.e.row == 0xFF)           /* Titel-/Statusleiste             */
            continue;
        b = ev.e.buttons;
        moved = ev.e.row != lrow || ev.e.col != lcol;
        fs = 0;
        neu = b & ~lbtn;                /* gerade gedrueckt: Druck, auch wenn
                                           die Maus sich dabei bewegte     */
        los = lbtn & ~b;
        if (b & MOU_LEFT)   fs |= moved && !(neu & MOU_LEFT)   ? 0x02 : 0x04;
        if (b & MOU_RIGHT)  fs |= moved && !(neu & MOU_RIGHT)  ? 0x08 : 0x10;
        if (b & MOU_MIDDLE) fs |= moved && !(neu & MOU_MIDDLE) ? 0x20 : 0x40;
        if (!b && moved)
            fs = 0x01;
        lrow = ev.e.row;
        lcol = ev.e.col;
        if (!fs && b == lbtn)
            continue;                   /* nichts Neues                    */
        lbtn = b;
        if (fs && !(fs & mask)) {
            if (!los)
                continue;
            fs = 0;                     /* losgelassen kommt immer an      */
        }
        t = ((unsigned long)ev.time << 3) + ((unsigned long)ev.time << 1);
        e[0] = fs;
        e[1] = (unsigned)t;
        e[2] = (unsigned)(t >> 16);
        e[3] = lrow;
        e[4] = lcol;
        return NO_ERROR;
    }
}

/* der Zeiger im Text ist immer die umgekehrte Zelle; eine eigene Form wird
   angenommen, abgefragt kommt die von OS/2 */
USHORT API MOUSETPTRSHAPE(PVOID m, PUSHORT p, USHORT h)
{
    CHK();
    (void)m; (void)p;
    return 0;
}

USHORT API MOUGETPTRSHAPE(PUSHORT m, PUSHORT p, USHORT h)
{
    CHK();
    if (p[0] < 4) {
        p[0] = 4;
        return ERROR_MOUSE_INV_PARMS;
    }
    m[0] = 0xFFFF;                      /* AND, XOR                        */
    m[1] = 0x7700;
    p[0] = 4;                           /* Laenge, Breite, Hoehe, Treffer  */
    p[1] = p[2] = 1;
    p[3] = p[4] = 0;
    return 0;
}
