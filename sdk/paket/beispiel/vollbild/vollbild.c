/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * VOLLBILD - Textbild ueber alle Zeilen, Tastatur und Maus
 *
 * Linke Maustaste malt, rechte loescht, Pfeiltasten bewegen die Marke,
 * Leertaste malt an der Marke, C leert das Bild, Esc beendet. Endet das
 * Programm, stellt der Kernel den alten Bildschirm von selbst wieder her.
 */
#include "fapi.h"
#include "util.h"

#define FARBE   0x1F                    /* weiss auf blau                 */
#define LEISTE  0x70                    /* schwarz auf grau               */

static unsigned zeilen, zeile = 5, spalte = 10;
static char leer[81];

static void leiste(void)
{
    VioWrtStrAtt(0, 0, leer, LEISTE);
    VioWrtStrAtt(0, 1, "VOLLBILD   Maus links malt, rechts l\x94scht   Leertaste malt   C leert   Esc Ende",
                 LEISTE);
}

static void leeren(void)
{
    unsigned z;
    for (z = 1; z < zeilen; z++)
        VioWrtStrAtt(z, 0, leer, FARBE);
    leiste();
}

static void punkt(unsigned z, unsigned s, int an)
{
    if (z >= 1 && z < zeilen && s < 80)
        VioWrtStrAtt(z, s, an ? "\xDB" : " ", FARBE);
}

/* eine Taste auswerten -> 0 = Ende */
static int taste(void)
{
    unsigned k = KbdCharIn();           /* Zeichen | Scancode << 8        */
    unsigned char c = (unsigned char)k, sc = (unsigned char)(k >> 8);

    if (KEY_EXT(c, sc)) {               /* Pfeil- und Funktionstasten     */
        if (sc == 0x48 && zeile > 1) zeile--;
        if (sc == 0x50 && zeile + 1 < zeilen) zeile++;
        if (sc == 0x4B && spalte) spalte--;
        if (sc == 0x4D && spalte < 79) spalte++;
    } else if (c == 27)
        return 0;
    else if (c == ' ')
        punkt(zeile, spalte, 1);
    else if (up(c) == 'C')
        leeren();
    VioSetCurPos(zeile, spalte);
    return 1;
}

void main(void)
{
    static struct fapi_mouevent ev;
    unsigned i, maus;

    for (i = 0; i < 80; i++)
        leer[i] = ' ';
    zeilen = VioSetMode(1);             /* 25, 43 oder 50 - nie annehmen  */
    leeren();
    VioSetCurPos(zeile, spalte);
    maus = MouOpen();                   /* Anzahl Tasten, 0 = keine Maus  */
    if (maus)
        MouShowPtr(1);
    for (;;) {
        /* ohne Maus wartet KbdCharIn selbst, sonst beide abfragen und
           dazwischen schlafen - nie in einer leeren Schleife drehen */
        if (!maus || KbdPeek()) {
            if (!taste())
                break;
            continue;
        }
        if (MouReadEvent(&ev, 0) == 0) {
            if (ev.row != 0xFF && (ev.buttons & (MOU_LEFT | MOU_RIGHT)))
                punkt(ev.row, ev.col, ev.buttons & MOU_LEFT);
            continue;
        }
        DosSleep(20);
    }
    VioSetMode(0);
}
