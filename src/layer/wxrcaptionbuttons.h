/* Separate child controls keep hit targets and accessibility independent of
   the CoreWindow swap chain. Commands still use the frame's system menu. */
enum { SH_CAP_MIN = 0x5c10, SH_CAP_MAX, SH_CAP_CLOSE };
#define SH_CAP_MICA_CHANGED (WM_APP + 0x278)

static void sh_cap_invalidate(HWND host)
{
  for(int id=SH_CAP_MIN;id<=SH_CAP_CLOSE;id++){
    HWND b=GetDlgItem(host,id);
    if(b) InvalidateRect(b,NULL,FALSE);
  }
}
typedef BOOL (WINAPI *ShCapMicaPaint)(HWND,HWND,HDC,const RECT *);
static ShCapMicaPaint sh_cap_mica_painter(void)
{
  typedef BOOL (WINAPI *EnumMods)(HANDLE,HMODULE *,DWORD,DWORD *);
  static ShCapMicaPaint paint;
  static DWORD last;
  DWORD now=GetTickCount();
  if(!paint && (!last || now-last>=250)){
    HMODULE mods[256]; DWORD bytes=0,i;
    EnumMods enumerate=(EnumMods)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"K32EnumProcessModules");
    last=now?now:1;
    if(enumerate && enumerate(GetCurrentProcess(),mods,sizeof mods,&bytes))
      for(i=0;i<bytes/sizeof mods[0] && i<ARRAYSIZE(mods);i++)
        if((paint=(ShCapMicaPaint)GetProcAddress(mods[i],"WxrDcomp_PaintCaptionGap"))) break;
  }
  return paint;
}
/* Paint the identical screen-space wallpaper material used by CoreWindow.
   Tint in-place for hover/pressed, and sample the finished close button's
   actual corner colour for the antialiased rim. */
static BOOL sh_cap_mica_fill(HWND host,HWND content,HWND button,HDC dc,const RECT *r,
                             COLORREF tint,int alpha,COLORREF *corner)
{
  ShCapMicaPaint paint=sh_cap_mica_painter();
  const int w=r->right-r->left,h=r->bottom-r->top;
  POINT origin={0,0};
  RECT mapped=*r;
  BITMAPINFO info={0};
  HDC mem=NULL;
  HBITMAP bitmap=NULL;
  HGDIOBJ old=NULL;
  DWORD *pixels=NULL;
  BOOL ok=FALSE;
  if(!paint || !content || w<=0 || h<=0 || w>512 || h>128) return FALSE;
  MapWindowPoints(button,host,&origin,1);
  OffsetRect(&mapped,origin.x,origin.y);
  mem=CreateCompatibleDC(dc);
  if(!mem) return FALSE;
  info.bmiHeader.biSize=sizeof info.bmiHeader;info.bmiHeader.biWidth=w;
  info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
  bitmap=CreateDIBSection(mem,&info,DIB_RGB_COLORS,(void **)&pixels,NULL,0);
  if(!bitmap || !pixels) goto done;
  old=SelectObject(mem,bitmap);
  if(!old || old==HGDI_ERROR){old=NULL;goto done;}
  SetViewportOrgEx(mem,-mapped.left,-mapped.top,NULL);
  if(!paint(content,host,mem,&mapped)) goto done;
  GdiFlush();
  if(alpha){
    int inv=255-alpha;
    for(int i=0;i<w*h;i++){
      DWORD p=pixels[i];
      unsigned red=(((p>>16)&255)*inv+GetRValue(tint)*alpha+127)/255;
      unsigned green=(((p>>8)&255)*inv+GetGValue(tint)*alpha+127)/255;
      unsigned blue=((p&255)*inv+GetBValue(tint)*alpha+127)/255;
      pixels[i]=0xff000000u|(red<<16)|(green<<8)|blue;
    }
  }
  {
    DWORD p=pixels[w-1]; *corner=RGB((p>>16)&255,(p>>8)&255,p&255);
  }
  SetViewportOrgEx(mem,0,0,NULL);
  ok=BitBlt(dc,r->left,r->top,w,h,mem,0,0,SRCCOPY);
done:
  if(old) SelectObject(mem,old);
  if(bitmap) DeleteObject(bitmap);
  DeleteDC(mem);
  return ok;
}

static LRESULT CALLBACK sh_cap_button_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                           UINT_PTR id, DWORD_PTR ref)
{
  (void)ref;
  if (msg == WM_ERASEBKGND) return 1;
  if(msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK)
    SetPropW(h,L"WXR.CaptionMouseFocus",(HANDLE)1);
  if(msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN || msg==WM_KILLFOCUS)
    if(RemovePropW(h,L"WXR.CaptionMouseFocus")) InvalidateRect(h,NULL,FALSE);
  if (msg == WM_MOUSEMOVE && !GetPropW(h,L"WXR.CaptionHot")) {
    TRACKMOUSEEVENT track = {sizeof track, TME_LEAVE, h, 0};
    if (TrackMouseEvent(&track)) {
      SetPropW(h,L"WXR.CaptionHot",(HANDLE)1);
      InvalidateRect(h,NULL,FALSE);
    }
  } else if (msg == WM_MOUSELEAVE || msg == WM_ENABLE) {
    RemovePropW(h,L"WXR.CaptionHot");
    InvalidateRect(h,NULL,FALSE);
  } else if (msg == WM_NCDESTROY) {
    RemovePropW(h,L"WXR.CaptionHot");
    RemovePropW(h,L"WXR.CaptionBackground");
    RemovePropW(h,L"WXR.CaptionMouseFocus");
    RemoveWindowSubclass(h,sh_cap_button_proc,id);
  }
  return DefSubclassProc(h,msg,wp,lp);
}

static BOOL sh_cap_create(HWND h)
{
  static const WCHAR *labels[] = {L"Minimize",L"Maximize",L"Close"};
  int i;
  if (GetDlgItem(h,SH_CAP_CLOSE)) return TRUE;
  for (i=0;i<3;i++) {
    HWND button = CreateWindowExW(0,L"BUTTON",labels[i],WS_CHILD|WS_CLIPSIBLINGS|BS_OWNERDRAW,
                                 0,0,0,0,h,(HMENU)(INT_PTR)(SH_CAP_MIN+i),g_wxr_self,NULL);
    if (!button || !SetPropW(button,L"WXR.NativeCaptionButton",(HANDLE)1) ||
        !SetWindowSubclass(button,sh_cap_button_proc,1,0)) {
      if (button) DestroyWindow(button);
      while (i>0) DestroyWindow(GetDlgItem(h,SH_CAP_MIN+--i));
      return FALSE;
    }
  }
  return TRUE;
}

static void sh_cap_layout(HWND h, BOOL show)
{
  RECT rc;
  const float s=wa_scale(h);
  int width=(int)(46*s+0.5f), height=(int)(32*s+0.5f), i;
  if (!GetClientRect(h,&rc)) return;
  for (i=0;i<3;i++) {
    HWND button=GetDlgItem(h,SH_CAP_MIN+i);
    if (!button) continue;
    if (!show) { ShowWindow(button,SW_HIDE); continue; }
    if (i==1) {
      WCHAR old[16];
      const WCHAR *label=IsZoomed(h)?L"Restore":L"Maximize";
      GetWindowTextW(button,old,ARRAYSIZE(old));
      if (lstrcmpW(old,label)) SetWindowTextW(button,label);
    }
    SetWindowPos(button,HWND_TOP,max(0,rc.right-(3-i)*width),0,width,height,
                 SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(button,NULL,FALSE);
  }
}

static BOOL sh_cap_hit(HWND h, LPARAM screen)
{
  POINT pt={(short)LOWORD(screen),(short)HIWORD(screen)};
  int i;
  for (i=SH_CAP_MIN;i<=SH_CAP_CLOSE;i++) {
    HWND b=GetDlgItem(h,i); RECT r;
    if (b && IsWindowVisible(b) && GetWindowRect(b,&r) && PtInRect(&r,pt)) return TRUE;
  }
  return FALSE;
}

static void sh_cap_stroke(HDC dc,int x1,int y1,int x2,int y2)
{
  MoveToEx(dc,x1,y1,NULL); LineTo(dc,x2,y2);
}

static BOOL sh_cap_draw(HWND h, HWND content, const DRAWITEMSTRUCT *draw)
{
  RECT r;
  COLORREF fg,bg;
  HBRUSH brush;
  HPEN pen;
  HGDIOBJ oldpen,oldbrush;
  int x,y,a,b,id;
  float scale;
  BOOL pressed,hot,dark,active,high;
  HIGHCONTRASTW contrast={sizeof contrast};
  if (!draw || draw->CtlType!=ODT_BUTTON || draw->CtlID<SH_CAP_MIN ||
      draw->CtlID>SH_CAP_CLOSE || draw->hwndItem!=GetDlgItem(h,draw->CtlID)) return FALSE;
  id=(int)draw->CtlID;
  r=draw->rcItem;
  pressed=(draw->itemState&ODS_SELECTED)!=0;
  hot=pressed || GetPropW(draw->hwndItem,L"WXR.CaptionHot")!=NULL;
  dark=GetPropW(h,L"wxr.darkmode")== (HANDLE)2 ||
       (content && GetPropW(content,L"wxr.darkmode")== (HANDLE)2);
  active=GetForegroundWindow()==h;
  high=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof contrast,&contrast,0) &&
       (contrast.dwFlags&HCF_HIGHCONTRASTON);
  bg=high?GetSysColor(hot?COLOR_HIGHLIGHT:COLOR_WINDOW):
       hot && id==SH_CAP_CLOSE ? (pressed?RGB(181,24,35):RGB(196,43,28)):
       dark ? (pressed?RGB(67,67,67):hot?RGB(54,54,54):RGB(32,32,32)):
       (pressed?RGB(218,218,218):hot?RGB(229,229,229):RGB(243,243,243));
  fg=high?GetSysColor(hot?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT):
       hot && id==SH_CAP_CLOSE ? RGB(255,255,255):
       dark ? (active?RGB(255,255,255):RGB(170,170,170)):
       (active?RGB(24,24,24):RGB(108,108,108));
  {
    COLORREF corner=bg;
    const BOOL red=hot && id==SH_CAP_CLOSE;
    BOOL mica=!high && !red && sh_cap_mica_fill(h,content,draw->hwndItem,draw->hDC,&r,
                                               dark?RGB(255,255,255):RGB(0,0,0),
                                               pressed?32:hot?18:0,&corner);
    if(!mica){
      corner=bg;
      brush=CreateSolidBrush(bg);
      FillRect(draw->hDC,&r,brush?brush:GetSysColorBrush(COLOR_WINDOW));
      if(brush) DeleteObject(brush);
    }
    if(id==SH_CAP_CLOSE && GetPropW(draw->hwndItem,L"WXR.CaptionBackground")!=(HANDLE)(ULONG_PTR)(corner+1)){
      if(SetPropW(draw->hwndItem,L"WXR.CaptionBackground",(HANDLE)(ULONG_PTR)(corner+1)))
        PostMessageW(h,SH_EDGE_UPDATE,0,0);
    }
  }
  scale=wa_scale(h); a=max(3,(int)(5*scale+0.5f)); b=max(2,(int)(2*scale+0.5f));
  x=(r.left+r.right)/2; y=(r.top+r.bottom)/2;
  pen=CreatePen(PS_SOLID,max(1,(int)(scale+0.5f)),fg);
  if (!pen) return TRUE;
  oldpen=SelectObject(draw->hDC,pen);
  oldbrush=SelectObject(draw->hDC,GetStockObject(NULL_BRUSH));
  if (id==SH_CAP_MIN) sh_cap_stroke(draw->hDC,x-a,y,x+a+1,y);
  else if (id==SH_CAP_CLOSE) {
    sh_cap_stroke(draw->hDC,x-a,y-a,x+a+1,y+a+1);
    sh_cap_stroke(draw->hDC,x+a,y-a,x-a-1,y+a+1);
  } else if (IsZoomed(h)) {
    sh_cap_stroke(draw->hDC,x-a+b,y-a+b,x-a+b,y-a);
    sh_cap_stroke(draw->hDC,x-a+b,y-a,x+a+1,y-a);
    sh_cap_stroke(draw->hDC,x+a,y-a,x+a,y+a-b+1);
    sh_cap_stroke(draw->hDC,x+a,y+a-b,x+a-b-1,y+a-b);
    Rectangle(draw->hDC,x-a,y-a+b,x+a-b+1,y+a+1);
  } else Rectangle(draw->hDC,x-a,y-a,x+a+1,y+a+1);
  SelectObject(draw->hDC,oldbrush); SelectObject(draw->hDC,oldpen); DeleteObject(pen);
  if ((draw->itemState&ODS_FOCUS) && !(draw->itemState&ODS_NOFOCUSRECT) &&
      !pressed && !GetPropW(draw->hwndItem,L"WXR.CaptionMouseFocus")) {
    InflateRect(&r,-3,-3);
    brush=CreateSolidBrush(fg);
    if(brush){FrameRect(draw->hDC,&r,brush);DeleteObject(brush);}
  }
  return TRUE;
}
