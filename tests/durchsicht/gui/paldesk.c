/* SPDX-License-Identifier: GPL-2.0-or-later
   paldesk.c: Desktop beim Realisieren einer Palette (256 Farben). Das Fenster
   realisiert nach 3 s eine Palette (Argument: Zahl der Farben, Vorgabe 100)
   und gibt 6 s lang nicht ab; der Desktop muss dabei seine Farbe behalten.
     wcl -bt=windows -ms -zW -l=windows -fe=PT.EXE paldesk.c
   PT.LOG: Farben von 8x8 Punkten rechts unten; Soll (Windows 3.11 mit
   SVGA256.DRV): vorher, danach und spaeter gleich. Auf AT-DOS dazu das Bild
   ablichten, solange das Programm nicht abgibt.                            */
#include <windows.h>
#include <stdlib.h>
long FAR PASCAL __export WP(HWND h,UINT m,WPARAM w,LPARAM l){return DefWindowProc(h,m,w,l);}
static HFILE lf;
static void lies(LPSTR t)               /* 8x8 Punkte des Desktops rechts unten */
{
    static DWORD c[64]; static int z[64]; char b[60]; int i,x,y,n=0; HDC d=GetDC(0); DWORD v;
    for(y=0;y<8;y++) for(x=0;x<8;x++){ v=GetPixel(d,GetSystemMetrics(0)-40+x,GetSystemMetrics(1)-40+y);
        for(i=0;i<n&&c[i]!=v;i++); if(i==n){c[n]=v;z[n++]=0;} z[i]++; }
    ReleaseDC(0,d); _lwrite(lf,t,lstrlen(t));
    for(i=0;i<n;i++){wsprintf(b," %06lX x%d",c[i],z[i]);_lwrite(lf,b,lstrlen(b));}
    _lwrite(lf,"\r\n",2);
}
int PASCAL WinMain(HINSTANCE hi,HINSTANCE p,LPSTR c,int s)
{
    WNDCLASS k; HWND h; MSG g; HDC d; DWORD t; int i,n=0; HPALETTE q,o;
    static struct { WORD v,n; PALETTEENTRY e[256]; } lp;
    while(*c>='0'&&*c<='9') n=n*10+*c++-'0';
    if(n<1||n>256) n=100;
    k.style=0;k.cbClsExtra=k.cbWndExtra=0;k.hIcon=0;k.lpszMenuName=0;
    k.lpfnWndProc=(WNDPROC)WP;k.hInstance=hi;k.lpszClassName="PT";k.hCursor=LoadCursor(0,IDC_ARROW);k.hbrBackground=GetStockObject(WHITE_BRUSH);
    RegisterClass(&k);
    h=CreateWindow("PT","Palette",WS_OVERLAPPEDWINDOW,200,150,240,150,0,0,hi,0); ShowWindow(h,SW_SHOW);UpdateWindow(h);
    lp.v=0x300;lp.n=n; for(i=0;i<n;i++){lp.e[i].peRed=190+i%60;lp.e[i].peGreen=231-i/8;lp.e[i].peBlue=i/4;lp.e[i].peFlags=0;}
    q=CreatePalette((LPLOGPALETTE)&lp);
    t=GetTickCount(); while(GetTickCount()-t<3000) while(PeekMessage(&g,0,0,0,1)) DispatchMessage(&g);
    lf=_lcreat("PT.LOG",0); lies("vorher ");
    d=GetDC(h);o=SelectPalette(d,q,0);i=RealizePalette(d); lies("danach ");
    t=GetTickCount(); while(GetTickCount()-t<6000) ;
    SelectPalette(d,o,0);ReleaseDC(h,d);
    t=GetTickCount(); while(GetTickCount()-t<1000) while(PeekMessage(&g,0,0,0,1)) DispatchMessage(&g);
    lies("spaeter"); {char b[20];wsprintf(b,"Realize %d\r\n",i);_lwrite(lf,b,lstrlen(b));} _lclose(lf);
    while(GetMessage(&g,0,0,0)) DispatchMessage(&g);
    return 0;
}
