/* WXR decorated top level: a click-through alpha companion paints only
   the shadow and partly covered edge pixels. The HWND still presents
   its normal, opaque DXGI client. */
#include <math.h>
#define SH_EDGE_UPDATE (WM_APP + 0x277)
typedef struct ShEdge {
  HWND overlay;
  int width,height,radius,pad,alpha;
  DWORD color[4], painted[4];
  BOOL queued, color_valid, ready;
} ShEdge;

/* Pixel coordinates are measured from the nearest outer corner. */
static BYTE sh_edge_coverage(int x,int y,int radius)
{
  int i,j,n=0, rr=64*radius*radius*4;
  if (x>=radius || y>=radius) return 255;
  if (x<0 || y<0) return 0;
  for(j=0;j<8;j++) for(i=0;i<8;i++){
    int dx=16*(radius-x)-2*i-1,dy=16*(radius-y)-2*j-1;
    n+=dx*dx+dy*dy<=rr;
  }
  return (BYTE)((n*255+32)/64);
}
static HRGN sh_edge_opaque_region(int w,int h,int r)
{
  HRGN result=CreateRectRgn(0,r,w,h-r), strip=CreateRectRgn(0,0,0,0);
  int y,x; BOOL ok=FALSE;
  if (!result || !strip) goto done;
  for(y=0;y<r;y++){
    for(x=0;x<r && sh_edge_coverage(x,y,r)!=255;x++);
    if(!SetRectRgn(strip,x,y,w-x,y+1) || CombineRgn(result,result,strip,RGN_OR)==ERROR ||
       !SetRectRgn(strip,x,h-1-y,w-x,h-y) || CombineRgn(result,result,strip,RGN_OR)==ERROR) goto done;
  }
  ok=TRUE;
done:
  if(strip) DeleteObject(strip);
  if(!ok && result){DeleteObject(result);result=NULL;}
  return result;
}
static LRESULT CALLBACK sh_edge_proc(HWND h,UINT m,WPARAM w,LPARAM l)
{
  if(m==WM_NCHITTEST) return HTTRANSPARENT;
  if(m==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  return DefWindowProcW(h,m,w,l);
}
static HWND sh_edge_overlay(HWND h)
{
  WNDCLASSW wc={0};
  HINSTANCE module=g_wxr_self ? g_wxr_self : GetModuleHandleW(NULL);
  wc.lpfnWndProc=sh_edge_proc; wc.hInstance=module; wc.lpszClassName=L"WXR.RoundEdge";
  if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return NULL;
  return CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
      wc.lpszClassName,L"",WS_POPUP,0,0,0,0,h,NULL,module,NULL);
}
static DWORD sh_edge_pixel(int x,int y,int w,int h,int r,int pad,int opacity,const DWORD *colors,BOOL edge)
{
  int xside=x>=w/2,yside=y>=h/2, xx=xside?w-1-x:x, yy=yside?h-1-y:y, shadow=0, a=0;
  DWORD rgb=0;
  if(xx>=0 && yy>=0){
    if(xx>=r || yy>=r) return 0; /* never paint over the app */
    if(!edge) return 0;
    a=sh_edge_coverage(xx,yy,r);
    if(a==255) return 0; /* opaque region is rendered by WXR */
    rgb=colors[2*yside+xside];
  }
  /* Rounded-box distance to the shadow caster. Shadow is shifted down. */
  {
    int sy=y-pad/5, my=min(sy,h-1-sy), qx=r-xx, qy=r-my;
    int px=max(qx,0),py=max(qy,0);
    double dist=sqrt((double)px*px+(double)py*py)+min(max(qx,qy),0)-r;
    double fade=1.0-max(0.0,dist)/(pad-pad/5.0);
    if(fade>0.0) shadow=(int)(opacity*fade*fade+0.5);
  }
  return ((DWORD)(a+(shadow*(255-a)+127)/255)<<24) |
      (((((rgb>>16)&255)*a+127)/255)<<16) |
      (((((rgb>>8)&255)*a+127)/255)<<8) | (((rgb&255)*a+127)/255);
}
/* Render only when size, activation or edge colour changes. Move reuses
   the layered bitmap. The central client never takes this software path. */
static BOOL sh_edge_draw(HWND host,ShEdge *e,RECT bounds,int radius,int dpi,BOOL use_edge,const DWORD *colors)
{
  const int w=bounds.right-bounds.left,h=bounds.bottom-bounds.top;
  const int pad=max(12,MulDiv(20,dpi,96));
  const int opacity=GetAncestor(GetForegroundWindow(),GA_ROOTOWNER)==host ? 62 : 32;
  int tw=w+2*pad,th=h+2*pad,j,i;
  BITMAPINFO info={0}; DWORD *pixels=NULL; HDC dc=NULL; HBITMAP dib=NULL; HGDIOBJ old=NULL; BOOL ok=FALSE;
  POINT dst={bounds.left-pad,bounds.top-pad},src={0,0}; SIZE size={tw,th};
  BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
  if(w<=0 || h<=0 || (UINT64)tw*th>16000000) return FALSE;
  if(!e->overlay && !(e->overlay=sh_edge_overlay(host))) return FALSE;
  if(e->width==w && e->height==h && e->radius==radius && e->pad==pad && e->alpha==opacity &&
     e->ready==use_edge && (!use_edge || !memcmp(e->painted,colors,sizeof e->painted))){
    if(!UpdateLayeredWindow(e->overlay,NULL,&dst,NULL,NULL,NULL,0,NULL,0)) return FALSE;
    ShowWindow(e->overlay,SW_SHOWNOACTIVATE);
    return TRUE;
  }
  info.bmiHeader.biSize=sizeof info.bmiHeader; info.bmiHeader.biWidth=tw;
  info.bmiHeader.biHeight=-th; info.bmiHeader.biPlanes=1;
  info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
  dc=CreateCompatibleDC(NULL);
  if(!dc) goto done;
  dib=CreateDIBSection(dc,&info,DIB_RGB_COLORS,(void **)&pixels,NULL,0);
  if(!dib || !pixels) goto done;
  old=SelectObject(dc,dib);
  if(!old || old==HGDI_ERROR){old=NULL;goto done;}
  memset(pixels,0,(size_t)tw*th*4);
  for(j=0;j<th;j++){
    DWORD *row=pixels+(size_t)j*tw;
    int in_band=j<pad+radius || j>=pad+h-radius;
    for(i=0;i<tw;i++){
      if(!in_band && i==pad) i=pad+w;
      row[i]=sh_edge_pixel(i-pad,j-pad,w,h,radius,pad,opacity,colors,use_edge);
    }
  }
  ok=UpdateLayeredWindow(e->overlay,NULL,&dst,&size,dc,&src,0,&blend,ULW_ALPHA);
  if(ok){
    e->width=w;e->height=h;e->radius=radius;e->pad=pad;e->alpha=opacity;e->ready=use_edge;
    memcpy(e->painted,colors,sizeof e->painted);
    ShowWindow(e->overlay,SW_SHOWNOACTIVATE);
  }
done:
  if(old) SelectObject(dc,old);
  if(dib) DeleteObject(dib);
  if(dc) DeleteDC(dc);
  return ok;
}
