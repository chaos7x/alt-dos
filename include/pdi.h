/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS Druck-DDI 1.1 (docs/DDI.md "Drucker - Druck-DDI").
 *
 * Ein Druckmodul (*.PDR in \DOS\SYSTEM) ist eine NE-DLL ohne Daten-
 * segment, geladen mit DosLoadModule; einziger Einsprung PDIENTRY (fern,
 * pascal) mit einer struct pdi_req. Die GUI rastert die Seite selbst
 * (GDI wie am Bildschirm) und reicht nur Rasterzeilen weiter; das Modul
 * setzt sie in die Sprache des Druckers um und schreibt in den Puffer
 * der GUI. Anschluss, Spooler, Abbrechen und WIN.INI bleiben in der GUI.
 *
 * Regeln wie bei allen DDI: nichts aendert seine Bedeutung, Neues nur
 * hinten (Befehle, Felder, Bits), size sagt, wie viel der Aufrufer kennt.
 * Das Modul haelt keinen Zustand ausser im Arbeitsbereich des Auftrags
 * (work, Groesse aus PDI_INFO, von der GUI genullt) - mehrere Auftraege
 * gleichzeitig gehen so von selbst. Module sind 286-Code (5.x).
 */
#ifndef PDI_H
#define PDI_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define PDI_VER_MAJ   1
#define PDI_VER_MIN   1          /* 1.1 (26.12.2026): res[], PDI_MORE, PDC_PORTRAIT/FANFOLD */
#define PDI_VERSION   ((PDI_VER_MAJ << 8) | PDI_VER_MIN)
#define PDI_ENTRY     "PDIENTRY"        /* Name des Einsprungs           */

/* Befehle (pdi_req.cmd) */
#define PDI_INFO      0     /* dev = Geraet 0..; out <- struct pdi_info  */
#define PDI_START     1     /* Auftrag beginnt (job), Kopf ausgeben      */
#define PDI_PAGE      2     /* Seite beginnt, Rasterzeilen folgen (job)  */
#define PDI_ROWS      3     /* n Zeilen ab y, Ebenen row[0..planes-1]    */
#define PDI_ENDPAGE   4     /* Seite fertig                              */
#define PDI_END       5     /* Auftrag fertig (Schluss ausgeben)         */
#define PDI_ABORT     6     /* Auftrag abgebrochen (nichts mehr schreiben) */
#define PDI_ESCAPE    7     /* esc, in/inlen -> rc (siehe PDIR_*)         */

/* Rueckgabe von PDIENTRY */
#define PDI_OK        0
#define PDI_ERR_CMD   1     /* Befehl/Escape unbekannt                   */
#define PDI_ERR_PARM  2     /* Geraet, Groesse, Ebenen passen nicht      */
#define PDI_ERR_SPACE 3     /* Ausgabepuffer zu klein                    */
#define PDI_MORE      4     /* 1.1: PDI_ROWS/PDI_ENDPAGE noch nicht fertig -
                               Ausgabe abholen, denselben Aufruf wiederholen
                               (y, n, row gleich), bis PDI_OK kommt      */

/* PDI_ESCAPE: rc */
#define PDIR_RAW      1     /* GUI haengt die Daten roh an (PASSTHROUGH) */

/* Platz: die GUI gibt vor jedem Befehl mindestens PDI_OUTMIN Byte; eine
   Zeile bis PDI_BPRMAX Byte (4096 Punkte) passt in jeder Sprache hinein */
#define PDI_OUTMIN    4096
#define PDI_BPRMAX    512

/* Faehigkeiten eines Geraets (pdi_info.caps) */
#define PDC_COLOR     0x0001    /* druckt immer farbig (Ebenen C, M, Y)  */
#define PDC_COLOROPT  0x0002    /* Farbe waehlbar (WIN.INI Color=, dmColor) */
#define PDC_PS        0x0004    /* PostScript: EPSPRINTING, POSTSCRIPT_* */
#define PDC_COPIES    0x0008    /* Kopien im Drucker (sonst wiederholt die GUI die Seite) */
#define PDC_PORTRAIT  0x0010    /* 1.1: druckt nur hoch - die GUI dreht Querseiten;
                                   job und Zeilen kommen dann als Hochformat */
#define PDC_FANFOLD   0x0020    /* 1.1: Endlospapier 8 1/2 x 12 Zoll (paper 40) */

struct pdi_info {
    unsigned short version;     /* PDI_VERSION des Moduls                */
    unsigned short size;        /* Byte dieser Struktur, die das Modul kennt */
    unsigned short ndev;        /* Geraete im Modul                      */
    unsigned short work;        /* Arbeitsbereich je Auftrag (Byte)      */
    unsigned short caps;        /* PDC_* dieses Geraets                  */
    unsigned short dpi;         /* hoechste Aufloesung                   */
    unsigned short defdpi;      /* Vorgabe ohne WIN.INI                  */
    char           name[32];    /* Geraetename ("AT-DOS Laserdrucker")   */
    char           tech[16];    /* GETTECHNOLOGY ("PCL", "PostScript")   */
    unsigned short res[4];      /* 1.1: Aufloesungen, hoechste zuerst, 0 =
                                   Ende; res[0] = 0: 300, 150, 75        */
};

/* Einstellungen und Masse eines Auftrags (bei jedem Befehl aktuell -
   ResetDC kann zwischen den Seiten umstellen) */
struct pdi_job {
    unsigned short size;
    unsigned short dpi;         /* eine aus res[] bzw. 75, 150, 300      */
    unsigned short paper;       /* DMPAPER_*: 9 A4, 1 Letter, 40 (PDC_FANFOLD) */
    unsigned short orient;      /* 1 hoch, 2 quer                        */
    unsigned short copies;
    unsigned short color;       /* Seite farbig: Ebenen C, M, Y          */
    unsigned short pw, ph;      /* Papier in Punkten (Aufloesung)        */
    unsigned short ox, oy;      /* Rand links/oben in Punkten            */
    unsigned short w, h;        /* bedruckbar in Punkten                 */
    unsigned short port;        /* Ausgabe an LPT/COM (nicht Datei)      */
    char           title[40];   /* Dokumentname                          */
};

struct pdi_req {
    unsigned short cmd;         /* PDI_*                                 */
    unsigned short size;        /* sizeof(struct pdi_req) des Aufrufers  */
    unsigned short dev;         /* Geraet im Modul                       */
    unsigned short rc;          /* <- PDI_ESCAPE: Wert fuer das Programm */
    void __far    *work;        /* Arbeitsbereich des Auftrags           */
    const struct pdi_job __far *job;
    unsigned char __far *out;   /* Ausgabepuffer der GUI                 */
    unsigned short outmax;      /* dessen Groesse                        */
    unsigned short outn;        /* <- geschriebene Byte                  */
    unsigned short y, n;        /* PDI_ROWS: erste Zeile, Anzahl         */
    unsigned short bpr;         /* Byte je Zeile und Ebene               */
    unsigned short planes;      /* 1 = schwarz, 3 = C, M, Y              */
    const unsigned char __far *row[4];  /* je Ebene: 1 = Punkt, Fuellbits 0 */
    unsigned short esc;         /* PDI_ESCAPE: Nummer (Windows 3.1)      */
    unsigned short inlen;       /* Laenge der Daten                      */
    const void __far *in;       /* Daten des Escapes                     */
};

typedef short (__far __pascal *PDIFN)(struct pdi_req __far *r);

#pragma pack(pop)

#endif
