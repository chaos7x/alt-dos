/* SPDX-License-Identifier: GPL-2.0-or-later
   winexec.c: Wann erfaehrt der Aufrufer von WinExec, dass das neue Programm
   aktiv ist? Win16-Programm fuer AT-DOS und Windows 3.11:
     wcl -bt=windows -ms -zW -l=windows -fe=WE.EXE winexec.c
     GUI C:\WE.EXE D  bzw.  WIN C:\WE.EXE D   (im Stamm; schreibt WE.LOG)
   Soll (Windows 3.11, 31.12.2026): zwischen "WinExec" und "zurueck" stehen
   0086, 0006, 001C (beide Fenster, Reihenfolge frei) und 0008, danach nichts.
   Dient der falschen Meldung von PowerPoint 4 nach der Kurzuebersicht. */
#include <windows.h>
#include <string.h>
static char b[6000]; static int n; static int kind; static HWND own;
static void ad(LPCSTR s){ while(*s&&n<5990)b[n++]=*s++; }
static char z[80];
long FAR PASCAL __export WP(HWND h,UINT m,WPARAM w,LPARAM l)
{
    if(!kind&&(m==6||m==7||m==8||m==0x1C||m==0x86)){wsprintf(z,"  %s %04X %u %s\r\n",(LPSTR)(h==own?"Dlg ":"Haupt"),m,w,(LPSTR)(InSendMessage()?"gesendet":"direkt"));ad(z);}
    if(m==WM_TIMER){KillTimer(h,1);PostQuitMessage(0);return 0;}
    return DefWindowProc(h,m,w,l);
}
static void pump(int k){MSG g;int i;for(i=0;i<k;i++){while(PeekMessage(&g,0,0,0,1)){DispatchMessage(&g);}Yield();}}
int PASCAL WinMain(HINSTANCE hi,HINSTANCE p,LPSTR c,int s)
{
    WNDCLASS k; HWND h; MSG g; WORD r; HFILE f;
    static char cn[8]; 
    kind=c[0]=='K'; memset(&k,0,sizeof k); k.lpfnWndProc=(WNDPROC)WP;k.hInstance=hi;k.lpszClassName=kind?"WEK":"WEP";
    k.hCursor=LoadCursor(0,IDC_ARROW);k.hbrBackground=COLOR_WINDOW+1; RegisterClass(&k);
    h=CreateWindow(k.lpszClassName,kind?"Kind":"Eltern",WS_OVERLAPPEDWINDOW,10,10,300,200,0,0,hi,0);
    ShowWindow(h,SW_SHOW);UpdateWindow(h);
    if(kind){SetTimer(h,1,3000,0);while(GetMessage(&g,0,0,0))DispatchMessage(&g);return 0;}
    pump(20);
    if(c[0]=='D'){own=CreateWindow("WEP","Dlg",WS_POPUP|WS_CAPTION|WS_VISIBLE,40,40,200,100,h,0,hi,0);pump(20);}
    ad("WinExec\r\n"); r=WinExec("WE.EXE K",SW_SHOW); wsprintf(z,"zurueck %d\r\n",r>32);ad(z);
    SetErrorMode(0); ad("SetErrorMode\r\n"); 
    pump(50); ad("Schluss\r\n");
    f=_lcreat("WE.LOG",0);_lwrite(f,b,n);_lclose(f);
    SetTimer(h,1,5000,0);while(GetMessage(&g,0,0,0))DispatchMessage(&g);
    ExitWindows(0,0); return 0;
}
