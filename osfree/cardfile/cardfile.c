/*!

   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: BSD-3-Clause

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): Sortieren,
   Dateiformat wie Windows 3.1 (Q99340), Karte nach Listenplatz.
*/

/* cardfile.c */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include "cardfile.h"

CardNode *firstcard = NULL;
CardNode *lastcard  = NULL;
CardNode *topcard   = NULL;

/*--------------------------------------------------------------------*/
CardNode* CreateCardNode(const char *index, const char *text)
{
    CardNode *node = (CardNode*) malloc(sizeof(CardNode));
    int len;
    if (!node) return NULL;
    memset(node, 0, sizeof(CardNode));

    /* Безопасное копирование индекса (C89) */
    len = strlen(index);
    if (len > MAX_INDEX_LEN) len = MAX_INDEX_LEN;
    memcpy(node->data.index, index, len);
    node->data.index[len] = '\0';

    if (text) {
        len = strlen(text);
        node->data.text = (char*) malloc(len + 1);
        if (node->data.text) {
            memcpy(node->data.text, text, len);
            node->data.text[len] = '\0';
            node->data.textlen = len;
        } else {
            node->data.textlen = 0;
        }
    } else {
        node->data.text = NULL;
        node->data.textlen = 0;
    }
    return node;
}

/*--------------------------------------------------------------------*/
void FreeCardNode(CardNode *node)
{
    if (node) {
        if (node->data.text) free(node->data.text);
        free(node);
    }
}

/*--------------------------------------------------------------------*/
int CompareCards(const Card *a, const Card *b)
{
    char a_up[MAX_INDEX_LEN+1], b_up[MAX_INDEX_LEN+1];
    int i;
    for (i = 0; i <= MAX_INDEX_LEN; i++) {
        a_up[i] = (char)toupper((unsigned char)a->index[i]);
        b_up[i] = (char)toupper((unsigned char)b->index[i]);
    }
    {
        int cmp = lstrcmp(a_up, b_up);
        if (cmp != 0) return cmp;
    }
    return lstrcmp(a->index, b->index);
}

/*--------------------------------------------------------------------*/
int CompareCardWithStr(const Card *a, const char *str)
{
    Card tmp;
    memset(&tmp, 0, sizeof(tmp));
    {
        int len = strlen(str);
        if (len > MAX_INDEX_LEN) len = MAX_INDEX_LEN;
        memcpy(tmp.index, str, len);
        tmp.index[len] = '\0';
    }
    return CompareCards(a, &tmp);
}

/*--------------------------------------------------------------------*/
BOOL CardIndexEqual(const Card *a, const char *str)
{
    return (CompareCardWithStr(a, str) == 0);
}

/*--------------------------------------------------------------------*/
void InsertCardSorted(CardNode **nodePtr)
{
    CardNode *node = *nodePtr, *cur = firstcard;
    if (!firstcard) {
        firstcard = lastcard = topcard = node;
        node->prev = node->next = node;
        return;
    }
    do {
        if (CompareCards(&node->data, &cur->data) < 0)
            break;
        cur = cur->next;
    } while (cur != firstcard);
    if (cur == firstcard) {                 /* ganz vorn oder ganz hinten */
        if (CompareCards(&node->data, &cur->data) < 0)
            firstcard = node;
        else
            lastcard = node;
    }
    node->next = cur;
    node->prev = cur->prev;
    cur->prev->next = node;
    cur->prev = node;
    topcard = node;
}

/* Karte am Listenplatz n und umgekehrt (Namen koennen doppelt sein) */
CardNode* CardAt(int n)
{
    CardNode *cur = firstcard;
    if (!cur) return NULL;
    while (n-- > 0) {
        cur = cur->next;
        if (cur == firstcard) return NULL;
    }
    return cur;
}

int CardPos(CardNode *node)
{
    CardNode *cur = firstcard;
    int n = 0;
    if (!cur || !node) return -1;
    do {
        if (cur == node) return n;
        n++;
        cur = cur->next;
    } while (cur != firstcard);
    return -1;
}

/*--------------------------------------------------------------------*/
void RemoveCardNode(CardNode *node)
{
    if (!node || !firstcard) return;
    if (node == firstcard && node == lastcard) {
        firstcard = lastcard = topcard = NULL;
    } else {
        if (node == firstcard) firstcard = node->next;
        if (node == lastcard)  lastcard  = node->prev;
        if (topcard == node)   topcard   = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
    }
    node->prev = node->next = NULL;
}

/*--------------------------------------------------------------------*/
CardNode* FindCardByIndex(const char *index)
{
    CardNode *cur = firstcard;
    if (!cur) return NULL;
    do {
        if (CardIndexEqual(&cur->data, index)) return cur;
        cur = cur->next;
    } while (cur != firstcard);
    return NULL;
}

/*--------------------------------------------------------------------*/
CardNode* FindCardByText(CardNode *start, const char *substr)
{
    CardNode *cur = start ? start : firstcard;
    if (!cur || !substr || !*substr) return NULL;
    do {
        if (cur->data.text && strstr(cur->data.text, substr))
            return cur;
        cur = cur->next;
    } while (cur != (start ? start : firstcard));
    return NULL;
}

/*--------------------------------------------------------------------*/
CardNode* GetRelativeCard(int offset)
{
    CardNode *cur = topcard;
    if (!cur) return NULL;
    if (offset > 0) while (offset--) cur = cur->next;
    else if (offset < 0) while (offset++) cur = cur->prev;
    return cur;
}

/*--------------------------------------------------------------------*/
void MoveTopCard(int offset)
{
    if (!topcard) return;
    if (offset > 0) while (offset--) topcard = topcard->next;
    else if (offset < 0) while (offset++) topcard = topcard->prev;
}

/*--------------------------------------------------------------------*/
void DeleteAllCards(void)
{
    CardNode *cur, *nxt;
    if (!firstcard) return;
    cur = firstcard;
    do {
        nxt = cur->next;
        FreeCardNode(cur);
        cur = nxt;
    } while (cur != firstcard);
    firstcard = lastcard = topcard = NULL;
}

/* ======== .CRD wie Windows 3.1 (Microsoft Q99340) ========
   "MGC", Zahl der Karten (WORD) - oder "RRG", letzte Objektnummer (DWORD),
   Zahl der Karten; je Karte 52 Byte Stichwort, Kartendaten ohne Bild:
   WORD 0, WORD Textlaenge, Text. */
/* 1 = ok, 0 = keine Kartei oder Lesefehler, -1 = Karten mit Bild/Objekt.
   Vorhandene Karten bleiben (Zusammenfuehren); bei Fehler kommt keine dazu */
int LoadCards(const char *filename)
{
    HFILE hf;
    OFSTRUCT of;
    BYTE  sig[3], ent[INDEX_ENTRY_SIZE];
    WORD  numcards, i, w[2], n;
    LONG  base = 5;
    CardNode *neu = NULL, *node;
    int   ret = 0;

    hf = OpenFile(filename, &of, OF_READ);
    if (hf == HFILE_ERROR) return 0;
    if (_lread(hf, sig, 3) != 3) goto ende;
    if (memcmp(sig, "RRG", 3) == 0) {
        base = 9;
        _llseek(hf, 7L, 0);
    } else if (memcmp(sig, "MGC", 3) != 0)
        goto ende;
    if (_lread(hf, &numcards, 2) != 2) goto ende;

    for (i = 0; i < numcards; i++) {
        _llseek(hf, base + (LONG)i * INDEX_ENTRY_SIZE, 0);
        if (_lread(hf, ent, INDEX_ENTRY_SIZE) != INDEX_ENTRY_SIZE) goto ende;
        ent[INDEX_NULL_OFFSET] = 0;
        _llseek(hf, *(LONG *)(ent + INDEX_RESERVED), 0);
        if (_lread(hf, w, 4) != 4) goto ende;
        if (w[0]) { ret = -1; goto ende; }
        n = w[1];
        if (n > MAX_CARD_TEXT) goto ende;
        node = CreateCardNode((char *)ent + INDEX_TEXT_OFFSET, NULL);
        if (!node) goto ende;
        node->next = neu;
        neu = node;
        if (n) {
            node->data.text = (char *) malloc(n + 1);
            if (!node->data.text || _lread(hf, node->data.text, n) != n) goto ende;
            node->data.text[n] = 0;
            node->data.textlen = n;
        }
    }
    ret = 1;
ende:
    _lclose(hf);
    while (neu) {
        node = neu;
        neu = node->next;
        if (ret == 1) {
            CardNode *p = node;
            InsertCardSorted(&p);
        } else
            FreeCardNode(node);
    }
    if (ret == 1 && firstcard) topcard = firstcard;
    return ret;
}

BOOL SaveCards(const char *filename)
{
    HFILE hf;
    OFSTRUCT of;
    WORD  numcards = 0, w[2];
    LONG  pos;
    BYTE  ent[INDEX_ENTRY_SIZE];
    CardNode *cur = firstcard;
    BOOL  ok = TRUE;

    if (cur)
        do { numcards++; cur = cur->next; } while (cur != firstcard);
    hf = OpenFile(filename, &of, OF_CREATE | OF_WRITE);
    if (hf == HFILE_ERROR) return FALSE;
    ok &= _lwrite(hf, "MGC", 3) == 3;
    ok &= _lwrite(hf, &numcards, 2) == 2;
    if (cur) {
        pos = 5 + (LONG)numcards * INDEX_ENTRY_SIZE;
        do {
            memset(ent, 0, sizeof(ent));
            *(LONG *)(ent + INDEX_RESERVED) = pos;
            memcpy(ent + INDEX_TEXT_OFFSET, cur->data.index, strlen(cur->data.index));
            ok &= _lwrite(hf, ent, sizeof(ent)) == sizeof(ent);
            pos += 4 + cur->data.textlen;
            cur = cur->next;
        } while (cur != firstcard);
        do {
            w[0] = 0;
            w[1] = cur->data.textlen;
            ok &= _lwrite(hf, w, 4) == 4;
            if (w[1])
                ok &= _lwrite(hf, cur->data.text, w[1]) == w[1];
            cur = cur->next;
        } while (cur != firstcard);
    }
    if (_lclose(hf) == HFILE_ERROR) ok = FALSE;
    return ok;
}
