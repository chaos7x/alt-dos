/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * FX - Programmformat fuer FAPI-Anwendungen (AT-DOS 5.0)
 *
 * Aufbau einer .EXE-Datei:
 *
 *   0000h  MZ-Kopf (64 Byte), e_lfanew bei 3Ch zeigt auf den FX-Kopf
 *   0040h  DOS-Stub: gibt unter Real-Mode-DOS eine Meldung aus und endet;
 *          gebundene Programme haben stattdessen den FAPI-Stub (stub/),
 *          der sie unter MS-DOS ausfuehrt
 *   e_lfanew  FX-Kopf (struct fx_header), Signatur "CH"
 *   image_off Programmabbild (Code und Daten, ein Segment, ab Offset 0)
 *   res_off   Ressourcenteil (nur mit FX_FLAG_RES, seit 6.6/5.6):
 *             hinter dem Abbild, vom Lader nicht gelesen
 *
 * Die Signatur folgt dem Vorbild von MZ (Mark Zbikowski): das Kuerzel des
 * Entwicklers, hier CH fuer chaos7x.
 *
 * Version 1 (Treiber): der Lader legt ein Segment der Groesse
 * image + bss + stack an, kopiert das Abbild an den Anfang, nullt den Rest
 * und setzt SP ans Segmentende. Version 2 (Programme, seit 6.6 auch die
 * IFS-Module): Code und Daten getrennt; laeuft dasselbe Programm schon,
 * wird sein Codesegment geteilt (wie bei OS/2), jede Instanz hat ihr
 * eigenes Datensegment. Treiber/IFS als Version 2 (FX_FLAG_DRIVER): Code
 * in eigenen Seiten, der Kopf "DRV1" steht am Anfang des Codes, ITEXT
 * hinter dem Code (dcrt0.asm mit -DFX2).
 */
#ifndef FX_H
#define FX_H

#define FX_LOADMAX  0xFF00U         /* so viel einer Datei liest der Lader; was
                                       dahinter liegt, duerfen nur Symbole
                                       sein (FX_FLAG_RES, seit 6.7)      */

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define FX_SIG0     'C'
#define FX_SIG1     'H'
#define FX_VERSION  1               /* ein Segment (Treiber)             */
#define FX_VERSION2 2               /* Programme, IFS-Module: Code und
                                       Daten getrennt, Code (Programme)
                                       zwischen Instanzen geteilt        */

#define FX_FLAG_DRIVER  0x0001      /* Geraetetreiber (Ring 0), kein Programm */
#define FX_FLAG_LONGNAMES 0x0002    /* kann lange Namen (wie OS/2 1.2): sonst
                                       liefern DosFindEntry/DosQCurDir 8.3 */
#define FX_FLAG_DOS     0x0004      /* gebunden (mkfx --bind): der MZ-Stub
                                       uebersetzt die FAPI unter MS-DOS */
#define FX_FLAG_GAP     0x0008      /* Treiber (V1) mit Startcode hinter dem
                                       BSS (ITEXT, docs/INIT-SEGMENT.md): im
                                       Abbild fehlen bei entry bss_size Null-
                                       Bytes, der Lader setzt sie ein     */
#define FX_FLAG_GUI     0x0010      /* Programm der Oberflaeche (eigene
                                       Schnittstelle, docs/GUI-NATIV.md):
                                       GUI.EXE startet es losgeloest ohne
                                       eigene Sitzung                     */
#define FX_FLAG_RES     0x0020      /* Version 2: res_off gilt (Ressourcen-
                                       teil mit Symbolen, struct fx_res)  */
#define FX_FLAG_GUITEXT 0x0040      /* mit FX_FLAG_GUI (mkfx --text): kann ohne
                                       Oberflaeche auch Textmodus, CMD
                                       startet sie dafuer nicht (6.9)     */

struct fx_header {
    char           sig[2];          /* "CH"                             */
    unsigned short version;         /* FX_VERSION                       */
    unsigned short image_off;       /* Dateioffset des Abbilds          */
    unsigned short image_size;      /* Bytes                            */
    unsigned short bss_size;        /* Bytes, vom Lader genullt         */
    unsigned short stack_size;      /* Bytes                            */
    unsigned short entry;           /* IP beim Start                    */
    unsigned short flags;           /* FX_FLAG_*                        */
    /* ab Version 2: Abbild = Code (code_size Bytes, Vielfaches von 16) +
       initialisierte Daten; Datensegment = Daten + bss_size + stack_size,
       beide Segmente ab Offset 0, entry im Code */
    unsigned short code_size;
    /* mit FX_FLAG_RES (Version 2, seit 6.7 auch Treiber der Version 1 -
       code_size ist dort 0): Dateioffset des Ressourcenteils (hinter
       dem Abbild, Paragraph); aeltere Dateien haben hier Nullen (Kopf wird
       auf den naechsten Paragraphen aufgefuellt), aeltere Lader lesen es
       nicht */
    unsigned long  res_off;
};

/* Ressourcenteil (6.6/5.6, wie die Ressourcen einer NE-Datei, nur kleiner):
   bei res_off "RS", Anzahl, dahinter die Eintraege. Der Programm-Manager
   und ExtractIcon (gui/icon.c) holen so die Symbole aus dem Programm statt
   aus einzelnen .ICO-Dateien; der Lader kuemmert sich nicht darum. */
#define FX_RES_SIG      0x5352      /* "RS"                              */
#define FXR_ICON        1           /* ganze .ICO-Datei; der n-te Eintrag
                                       dieses Typs = Symbol n (ExtractIcon) */
#define FXR_LANG        2           /* uebersetzte Texte (6.7, docs/MEHRSPRACHIG.md):
                                       id = Sprachkuerzel ('E' | 'N' << 8);
                                       Liste {Offset im Abbild, Laenge, Bytes},
                                       Ende Offset FFFFh. Der Lader setzt sie
                                       bei LANG=EN ein, bevor das Programm
                                       laeuft; keine laenger als das Original */
struct fx_res {
    unsigned short sig;             /* FX_RES_SIG                       */
    unsigned short count;           /* Eintraege                        */
};
struct fx_res_ent {
    unsigned short type;            /* FXR_*                            */
    unsigned short id;              /* Kennung (Symbole: laufende Nummer) */
    unsigned long  off;             /* ab Anfang des Ressourcenteils    */
    unsigned long  len;             /* Bytes                            */
};

#pragma pack(pop)

#endif
