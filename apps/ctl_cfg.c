/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_cfg.c - einzelne Zeilen der CONFIG.SYS lesen und aendern, per
 * #include nach ctl_util.c (task_control.c, task_ctlsys.c):
 *   cfg_load() -> cfg_get()/cfg_put()... -> cfg_save()
 * Alles andere in der Datei bleibt Byte fuer Byte, die alte Fassung wird
 * CONFIG.BAK. Dateien ueber 60 KB bleiben unberuehrt; waechst sie ueber die
 * 16 KB, die der Kernel liest (CFG_MAX), wird nichts geschrieben. Mit
 * anderem cfg_path (CTLSYS: AUTOEXEC.CMD) ebenso, Sicherung X.BAK.
 */
#define CFG_OK      0
#define CFG_EBIG    1                   /* waere groesser als 16 KB       */
#define CFG_EWRITE  2                   /* CONFIG.SYS nicht geschrieben   */
#define CFG_EBAK    3                   /* CONFIG.BAK nicht geschrieben   */
#define CFG_KMAX    16384U
static char cfg_path[20] = "C:\\CONFIG.SYS";
static WORD cfg_seg, cfg_n, cfg_n0;
static BYTE cfg_dirty, cfg_nobak;
#ifdef FAPI32
#define CFGB ((char *)cfg_seg)          /* dort die Adresse               */
#else
#define CFGB ((char __far *)((unsigned long)cfg_seg << 16))
#endif

static void cfg_free(void)
{
    if (cfg_seg)
        DosFreeSeg(cfg_seg);
    cfg_seg = 0;
}
static short cfg_load(void)
{
    char __far *b;
    WORD h, i, r;
    cfg_free();
    cfg_n = 0;
    cfg_dirty = cfg_nobak = 0;
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", tmp, sizeof(tmp))) && tmp[1] == ':')
        cfg_path[0] = tmp[0];
    h = DosAllocSeg(0);
    if (FAPI_FAILED(h))
        return 0;
    cfg_seg = h;
    b = CFGB;
    h = DosOpen(cfg_path);
    if (!FAPI_FAILED(h)) {
        for (;;) {                      /* ueber DS-Puffer lesen          */
            r = DosRead(h, tmp, 256);
            if (!r)
                break;
            if (FAPI_FAILED(r) || cfg_n > 61440U) {
                DosClose(h);
                cfg_free();
                return 0;
            }
            for (i = 0; i < r; i++)
                b[cfg_n + i] = tmp[i];
            cfg_n += r;
        }
        DosClose(h);
    } else if (h != FAPI_ERROR) {
        cfg_free();                     /* gibt es, ist aber gesperrt     */
        return 0;
    }
    cfg_n0 = cfg_n;
    return 1;
}

#ifndef CFG_NO_LINE                     /* CFGEDIT erkennt Zeilen selbst  */
/* Beginnt die Zeile ab i mit dem Schluesselwort? Leerzeichen in key steht
   fuer beliebig viele ("SET LANG"). -> Stelle hinter dem "=", sonst 0 */
static WORD cfg_kw(WORD i, WORD e, const char *key)
{
    char __far *b = CFGB;
    while (i < e && (b[i] == ' ' || b[i] == '\t'))
        i++;
    for (; *key; key++) {
        if (*key == ' ') {
            if (i >= e || b[i] != ' ')
                return 0;
            while (i < e && b[i] == ' ')
                i++;
        } else if (i >= e || upc(b[i++]) != *key)
            return 0;
    }
    while (i < e && b[i] == ' ')
        i++;
    return i < e && b[i] == '=' ? i + 1 : 0;
}
#endif
static WORD cfg_eol(WORD i)
{
    char __far *b = CFGB;
    while (i < cfg_n && b[i] != '\r' && b[i] != '\n')
        i++;
    return i;
}
static WORD cfg_next(WORD e)            /* Zeilenende -> naechste Zeile   */
{
    char __far *b = CFGB;
    if (e < cfg_n && b[e] == '\r')
        e++;
    if (e < cfg_n && b[e] == '\n')
        e++;
    return e;
}
#ifndef CFG_NO_PUT                      /* DISKMAN braucht nur die Zeilen */
/* letzte Zeile mit key (die gilt); *s..*e ohne Zeilenende -> Wert oder 0 */
static WORD cfg_find(const char *key, WORD *s, WORD *e)
{
    WORD i, z, v, f = 0;
    for (i = 0; i < cfg_n; i = cfg_next(z)) {
        z = cfg_eol(i);
        if ((v = cfg_kw(i, z, key)) != 0) {
            f = v;
            *s = i;
            *e = z;
        }
    }
    return f;
}
#endif
#ifndef CFG_RDONLY                      /* SYSINFO liest nur            */
static short cfg_out(const char *path)
{
    char __far *b = CFGB;
    WORD h = DosCreate(path), i, k, j;
    if (FAPI_FAILED(h))
        return 0;
    for (i = 0; i < cfg_n; i += k) {    /* ueber DS-Puffer                */
        k = cfg_n - i > 256 ? 256 : cfg_n - i;
        for (j = 0; j < k; j++)
            tmp[j] = b[i + j];
        if (DosWrite(h, tmp, k) != k) {
            DosClose(h);
            return 0;
        }
    }
    return !FAPI_FAILED(DosClose(h));
}
/* s..e -> t; t darf nicht tmp sein. Vor der ersten Aenderung die Datei als
   CONFIG.BAK ablegen */
static void cfg_repl(WORD s, WORD e, const char *t)
{
    static char bak[20];
    char __far *b = CFGB;
    WORD k = slen(t), i, rest = cfg_n - e;
    for (i = 0; (bak[i] = cfg_path[i]) != '.'; i++)
        ;
    bak[i + 1] = 'B', bak[i + 2] = 'A', bak[i + 3] = 'K';
    if (!cfg_dirty && cfg_n0 && !cfg_out(bak))
        cfg_nobak = 1;
    if (k > e - s) {
        for (i = rest; i-- > 0; )
            b[s + k + i] = b[e + i];
    } else if (k < e - s) {
        for (i = 0; i < rest; i++)
            b[s + k + i] = b[e + i];
    }
    for (i = 0; i < k; i++)
        b[s + i] = t[i];
    cfg_n = s + k + rest;
    cfg_dirty = 1;
}
#ifndef CFG_NO_PUT
static void cfg_line(WORD s, WORD e, const char *t)     /* nur bei Aenderung */
{
    WORD i;
    for (i = 0; i < e - s && t[i] == CFGB[s + i]; i++)
        ;
    if (i < e - s || t[i])
        cfg_repl(s, e, t);
}
/* Zeile setzen: vorhandene ersetzen, sonst hinter das letzte Beispiel
   "REM key=" oder ans Ende. t = 0: alle Zeilen mit key entfernen */
static void cfg_put(const char *key, const char *t)
{
    WORD i, z, s, e;
    if (!t) {
        while (cfg_find(key, &s, &e))
            cfg_repl(s, cfg_next(e), "");
        return;
    }
    if (cfg_find(key, &s, &e)) {
        cfg_line(s, e, t);
        return;
    }
    s = 0;
    for (i = 0; i < cfg_n; i = cfg_next(z)) {
        char __far *b = CFGB + i;
        z = cfg_eol(i);
        if (z - i > 4 && upc(b[0]) == 'R' && upc(b[1]) == 'E' && upc(b[2]) == 'M' &&
            b[3] == ' ' && cfg_kw(i + 4, z, key))
            s = cfg_next(z);
    }
    if (!s)
        s = cfg_n;
    if (s && CFGB[s - 1] != '\n') {
        cfg_repl(s, s, "\r\n");
        s += 2;
    }
    cfg_repl(s, s, t);
    s += slen(t);
    cfg_repl(s, s, "\r\n");
}
#endif

#ifndef CFG_NO_LINE
static short cfg_save(void)             /* CFG_*, gibt den Puffer frei    */
{
    short r = CFG_OK;
    if (cfg_dirty) {
        if (cfg_n > CFG_KMAX && cfg_n > cfg_n0)
            r = CFG_EBIG;
        else if (cfg_nobak)
            r = CFG_EBAK;
        else if (!cfg_out(cfg_path))
            r = CFG_EWRITE;
    }
    cfg_free();
    return r;
}
#endif
#endif
