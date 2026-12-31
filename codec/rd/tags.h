/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * tags.h - Kennungen der Behaelter (biCompression, wFormatTag) -> Format des
 * Codec-Dienstes, fuer AVI.RDR und MKV.RDR (docs/MEDIEN.md). Braucht u8, u32,
 * RD_FAR und ID (= CODEC_ID).
 */
/* je Gruppe: Format, dann alles, was dasselbe ist; je 4 Zeichen, klein */
#define VGRP \
    "div3div4div5div6mp43mpg3ap41col1col0dvx3|mp42div2|mp41mpg4|" \
    "mrlerle |crammsvcwham|cvid|dib rgb raw |" \
    "mp4vfmp4divxdx50xvidmp4sm4s2zmp4div1blz0ump4wv1fsedgrmp43iv2wawvffdsfvfwdcodmvxm" \
    "pm4vsmp4dxgmvidmm4t3geoxg264hdx4dm4vdmk2dym4digiephvem4am4ccsn40vspxuldxgeovsipp" \
    "sm4vxvixdrexqmp4plv1glv4gmp4mnm4gtm4|" \
    "h264x264avc1davcsmv2vsshq264v264gavcumsvtshdinmc|hevch265x265hvc1hev1hm10|" \
    "h263x263t263l263vx1kzygom263lsvmu263vsm4|i263|flv1s263|" \
    "mpg1pim1bw10xmpg|mpg2mpegdvr mmeslmp2slifem2vm701m702m703m704m705mpgvpim2vcr2|" \
    "wmv2gxve|wvc1wmva|" \
    "mjpgmsc2ljpgdmb1mjpajr24jpgljpegijpgacdvqivgslmjcjpgijlvmvjpavi1avi2mtsjzjpgmmjp|" \
    "dvsddvhddvh1dvsldv25dv50cdvccdvhcdv5dvc dvcsdvispdvcsl25sldvavd1dvcpdvppdv5pdv5ndvhqdvhp|" \
    "iv31iv32|vp3 vp31vp30|vp4 vp40|vp5 vp50|vp6 vp60vp61vp62|vp6fflv4|vp7 vp70vp71|vp8 vp80|" \
    "vp9 vp90|hfyu|mjp2mj2cljpcljp2j2kllj2clj2kipj2avj2|mpngpng1png |" \
    "rpzaazpr|qpegq1.0q1.1|aascaas4|" \
    "rawvi420yuy2y422v422yunvuynvuynyuyv12vu12vuyyuvsyuv2p422yv12yv16yv24uyvyvyuyiyuvy800y8  hdyc" \
    "yvu9nv12nv21y41by42byuv9yvyuyuyvi422i444|" \
    "hap1hap5hapyhapahapmhap7haph|shq0shq1shq2shq3shq4shq5shq7shq9|601n601pdtntdtpa|" \
    "m101m102|wnv1yuv8|flicaflc|rscciscc|012va12v|mjlsjls |avrpsuds|" \
    "magym8rgm8ram8g0m8y0m8y2m8y4m8yam0ram0rgm0g0m0y0m0y2m0y4m2ram2rgm4ram4rgm0r0|" \
    "shr0shr1shr2shr3shr4shr5shr6shr7|dxd3dxdi|g2m2g2m3g2m4g2m5|nlc1nclc|cavsavs2|" \
    "utvdulraulrguly0uly2uly4ulh0ulh2ulh4uqy0uqy2uqrauqrgumy2umh2umy4umh4umraumrg|"

static u32 lower(u32 c)
{
    u8 RD_FAR *p = (u8 RD_FAR *)&c;
    unsigned i;
    for (i = 0; i < 4; i++)
        if (p[i] >= 'A' && p[i] <= 'Z')
            p[i] += 32;
        else if (!p[i])
            p[i] = ' ';
    return c;
}
static u32 vfour(u32 c)
{
    const char RD_FAR *p = VGRP;
    u32 g = 0, w;
    if (!c || c == 3)                   /* BI_RGB, BI_BITFIELDS              */
        return ID('d','i','b',' ');
    if (c == 1 || c == 2)
        return ID('m','r','l','e');
    if (c == 0x10000001UL)
        return ID('m','p','g','1');
    if (c == 0x10000002UL)
        return ID('m','p','g','2');
    c = lower(c);
    while (*p) {
        if (*p == '|') {
            p++;
            g = 0;
            continue;
        }
        w = ID(p[0], p[1], p[2], p[3]);
        if (!g)
            g = w;
        if (w == c)
            return g;
        p += 4;
    }
    return c;
}
/* wFormatTag; 0 = unbekannt */
static u32 wtag(unsigned tag)
{
    switch (tag) {
    case 1: case 3: return ID('p','c','m',' ');
    case 2:         return ID('m','s','a','d');
    case 6:         return ID('a','l','a','w');
    case 7:         return ID('u','l','a','w');
    case 0x0A:      return ID('w','m','a','v');
    case 0x11:      return ID('i','m','a','w');
    case 0x20:      return ID('y','a','m','a');
    case 0x22:      return ID('t','s','p','c');
    case 0x31:      return ID('g','s','m','s');
    case 0x42:      return ID('g','7','2','3');
    case 0x45:      return ID('g','7','2','6');
    case 0x50:      return ID('m','p','2',' ');
    case 0x55:      return ID('m','p','3',' ');
    case 0x75:      return ID('m','e','t','a');
    case 0xFF: case 0x706D: case 0x1610: case 0xA106:
                    return ID('a','a','c',' ');
    case 0x130:     return ID('s','i','p','r');
    case 0x160:     return ID('w','m','a','1');
    case 0x161:     return ID('w','m','a','2');
    case 0x162:     return ID('w','m','a','p');
    case 0x163:     return ID('w','m','a','l');
    case 0x200:     return ID('c','t','a','d');
    case 0x270:     return ID('a','t','r','3');
    case 0x401:     return ID('i','m','c',' ');
    case 0x402:     return ID('i','a','c',' ');
    case 0x2000:    return ID('a','c','3',' ');
    case 0x2001:    return ID('d','t','s',' ');
    case 0x5756:    return ID('w','v','p','k');
    case 0x674F: case 0x6750: case 0x6751: case 0x676F: case 0x6770: case 0x6771:
                    return 0;           /* Vorbis ohne seine Koepfe          */
    case 0x77A1:    return ID('t','t','a','1');
    case 0xA109:    return ID('s','p','x',' ');
    case 0xF1AC:    return ID('f','l','a','c');
    }
    return 0;
}
