/* SPDX-License-Identifier: GPL-2.0-or-later */
/* codreg.c - Codec-Dienst: welche Dateileser und Dekoder es gibt, siehe
   codstr.h. Auch in MSACM.DLL (SS ungleich DS: keine Adressen lokaler
   Variablen). */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "codstr.h"
#include "util.h"

char cs_mod_path[FAPI_PATHLEN];
/* ---- Welche Module gibt es ---------------------------------------------- */
struct cs_mod cs_mods[CS_NMOD];
unsigned cs_nmod;
static const char *const stock[] = {
    "READER MP4.RDR MP4 M4V MOV QT 3GP 3G2 F4V",  /* vor AUDIO.RDR (MP4)      */
    "READER MKV.RDR MKV WEBM MKA MK3D",
    "READER ASF.RDR WMV ASF WM WMA",    /* beide geben reinen Ton, den       */
    "READER OGV.RDR OGV OGM OGX OGG OGA SPX",   /* AUDIO.RDR kennt, weiter   */
    "READER AUDIO.RDR MP3 MP2 MPA M4A M4B MP4 AAC FLAC FLA OGG OGA "
    "OPUS OPU AIF AIFF AIFC WMA ASF",
    "READER TS.RDR TS M2TS MTS M2T TP TRP MPG",
    "READER MPEG.RDR MPG MPEG MPE M1V DAT VOB M2V M2P VRO",
    "READER FLV.RDR FLV",
    "READER MXF.RDR MXF",
    "READER RM.RDR RM RMVB RV RA",
    "READER APEMPC.RDR APE APL MAC MPC MP+ MPP",
    "DECODER MPEG1.COD mpg1",
    "READER AVI.RDR AVI DIVX",
    "DECODER MSMPEG4.COD div3 mp42",
    "DECODER OLDVID.COD cvid cram mrle dib",
    "DECODER MP3.COD mp3 mp2 mp1",
    "DECODER WAVE.COD msad imaw alaw ulaw pcm pcmb",
    "DECODER AV.COD aac alac flac vorb opus wma1 wma2 ac3",
    /* Bilder aus libavcodec (codec/avv/module.txt). Nur auf der Setup-CD bzw.
       im getrennten Paket; was fehlt, uebergeht medlib.c */
    "DECODER AVMPEG.COD mp4v mpg2 h263 i263 h261 flv1 wmv1 wmv2 rv10 rv20 svq1 mp41",
    "DECODER AVVPX.COD vp9 vp8 theo vp3 vp4 vp5 vp6 vp6a vp6f vp7",
    "DECODER AVPRO.COD pror dnxh dvsd mjpg mjp2 v210 r210 rawv hap1",
    "DECODER AVLOSS.COD ffv1 hfyu ffvh utvd lags mpng",
    "DECODER AVSCRN.COD rle zmbv cscd tscc tsc2 zlib mszh fsv1 fsv2 fmvc vmnc aasc",
    "DECODER AVOLD.COD rt21 iv31 iv41 iv50 rpza smc 8bps qpeg duck tm20 asv1 asv2",
    "DECODER AVH264.COD h264 svq3",
    "DECODER AVHEVC.COD hevc",
    "DECODER AVVC1.COD wvc1 wmv3 rv30 rv40 rv60",
    "DECODER AVVVC.COD vvc",
    "DECODER AVRAR1.COD mjpb tr20 amvf sp54 cyuv cljr ulti vcr1 wnv1 xxan flic mjls",
    "DECODER AVRAR2.COD icod drac shq0 chqx cuvc 601n m101 v410 v308 v408 xtor yuv4",
    "DECODER AVRAR3.COD kgv1 rscc spv1 srgc wcmv tdsc mss1 msa1 mts2 mvha mwsc rasc",
    "DECODER AVRAR4.COD kmvc lscr loco zeco vble ylc0 lm20 mv30 aura aur2 y216 mvdv",
    "DECODER AVRAR5.COD qdrw bt20 012v gif y41p tiff avrn avrp avui",
    "DECODER AVEXTRA.COD cfhd fps1 magy shr0 cllc dxd3 ficv g2m2 nlc1 pxlt mss2 cavs",
    "DECODER AVAAC.COD aach adts latm", /* vor AVSND.COD: HE-AAC ganz        */
    "DECODER AVSND.COD adts latm dts trhd mlp spx nell aswf amrn amrw tta1 wvpk wmav",
    "DECODER AVSNDO.COD cook sipr atr3 ra14 ra28 qdm2 qdmc mac3 mac6 agsm",
    "DECODER AVSNDW.COD imc iac meta yama imaq tspc gsms g723",
    "DECODER AVSNDL.COD ape mpc7 mpc8 ralf",
    "DECODER AVSNDX.COD eac3 wmap wmal"
};

void cs_path(char *out, const char *file)
{
    const char *p;
    for (p = file; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':') {
            scopy(out, file, FAPI_PATHLEN);
            return;
        }
    if (FAPI_FAILED(DosGetEnv("COMSPEC", out, FAPI_PATHLEN)) || out[1] != ':')
        out[0] = 'C';
    out[1] = 0;
    scat(out, ":\\DOS\\SYSTEM\\", FAPI_PATHLEN);
    scat(out, file, FAPI_PATHLEN);
}

const char *cs_tok(const char *p, char *out, unsigned n)
{
    unsigned i = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    for (; *p && *p != ' ' && *p != '\t'; p++)
        if (i + 1 < n)
            out[i++] = *p;
    out[i] = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}
static void add(const char *line, char own)
{
    struct cs_mod *m = &cs_mods[cs_nmod];
    static char w[12];
    unsigned i;
    if (cs_nmod == CS_NMOD)
        return;
    line = cs_tok(line, w, sizeof(w));
    m->kind = same(w, "READER") ? 'R' : same(w, "DECODER") ? 'D' : 0;
    if (!m->kind)
        return;
    line = cs_tok(line, m->file, sizeof(m->file));
    if (!m->file[0])
        return;
    for (i = 0; i < cs_nmod; i++)       /* die erste Zeile gilt              */
        if (cs_mods[i].kind == m->kind && same(cs_mods[i].file, m->file))
            return;
    m->what = line;                     /* in stock oder im Puffer der INI   */
    m->own = own;
    cs_nmod++;
}
void cs_list(void)
{
    static char b[2048];                /* cs_mods zeigt hinein              */
    unsigned h, n, i, a;
    cs_nmod = 0;
    cs_path(cs_mod_path, "CODECS.INI");
    h = DosOpen(cs_mod_path);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, b, sizeof(b) - 1);
        DosClose(h);
        if (FAPI_FAILED(n))
            n = 0;
        for (i = a = 0; i <= n; i++)
            if (i == n || b[i] == '\n' || b[i] == '\r') {
                b[i] = 0;
                add(b + a, 1);          /* Kommentare haben kein Schluesselwort */
                a = i + 1;
            }
    }
    for (i = 0; i < sizeof(stock) / sizeof(stock[0]); i++)
        add(stock[i], 0);
}

int cs_has(const char *list, const char *w)
{
    static char t[16];
    while (*list) {
        list = cs_tok(list, t, sizeof(t));
        if (same(t, w))
            return 1;
    }
    return 0;
}
const char *cs_ext(const char *name)
{
    const char *e = "";
    for (; *name; name++)
        if (*name == '.')
            e = name + 1;
        else if (*name == '\\' || *name == '/')
            e = "";
    return e;
}
void cs_exts(char *out, unsigned n)
{
    unsigned i;
    const char *l;
    static char t[12];
    out[0] = 0;
    cs_list();
    for (i = 0; i < cs_nmod; i++)
        for (l = cs_mods[i].kind == 'R' ? cs_mods[i].what : ""; *l; ) {
            l = cs_tok(l, t, sizeof(t));
            scat(out, out[0] ? ";*." : "*.", n);
            scat(out, t, n);
        }
}
int cs_known(const char *name)
{
    unsigned i;
    const char *e = cs_ext(name);
    if (!*e)
        return 0;
    cs_list();
    for (i = 0; i < cs_nmod; i++)
        if (cs_mods[i].kind == 'R' && cs_has(cs_mods[i].what, e))
            return 1;
    return 0;
}
