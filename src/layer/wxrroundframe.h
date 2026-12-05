/* Apply the shape at the top-level HWND, after either DXGI or GDI rendering. */
#include "wxrroundedge.h"
typedef struct ShRoundFrame {
  BOOL applying, installed, soft; ShEdge edge;
  int width, height, diameter;
} ShRoundFrame;

static void sh_round_native_frame(HWND h,BOOL custom)
{
  typedef HRESULT (WINAPI *Attribute)(HWND,DWORD,const void *,DWORD);
  static Attribute attr;
  int policy=custom ? 1 : 2; /* DWMWA_NCRENDERING_POLICY, not DWM composition */
  BOOL previous=GetPropW(h,L"WXR.RoundEdgeActive")!=NULL;
  if(custom==previous) return;
  if(!attr) attr=(Attribute)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),"DwmSetWindowAttribute");
  if(!attr || FAILED(attr(h,2,&policy,sizeof policy))) return;
  if(custom) {
    SetPropW(h,L"WXR.RoundEdgeActive",(HANDLE)1);
    RemovePropW(h,L"WXR.CaptionGlassTop");
  }else{
    RemovePropW(h,L"WXR.RoundEdgeActive");
    PostMessageW(h,WM_APP+0x274,0,0);
  }
}
static void sh_round_frame_update(HWND h, ShRoundFrame *state)
{
  LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
  RECT bounds;
  HDC dc;
  int width, height, diameter, dpi = 96;
  HRGN region;
  BOOL soft=FALSE, eligible=FALSE, aero=FALSE;
  typedef HRESULT (WINAPI *QueryComposition)(BOOL *);
  static QueryComposition query;
  DWORD colors[4];
  if (state->applying) return;
  if (IsIconic(h) || !IsWindowVisible(h)) {
    RemovePropW(h,L"WXR.RoundEdgeSample");
    if(state->edge.overlay) ShowWindow(state->edge.overlay,SW_HIDE);
    return;
  }
  if ((style & (WS_CHILD | WS_POPUP)) ||
      ((style & WS_CAPTION) != WS_CAPTION && !GetPropW(h,L"WXR.CustomCaption")) || IsZoomed(h)) {
    RemovePropW(h,L"WXR.RoundEdgeSample");
    if(state->edge.overlay) ShowWindow(state->edge.overlay,SW_HIDE);
    sh_round_native_frame(h,FALSE);
    if (state->installed) {
      state->applying = TRUE;
      if (SetWindowRgn(h, NULL, TRUE)) state->installed = FALSE;
      state->applying = FALSE;
    }
    return;
  }
  if (!GetWindowRect(h, &bounds)) return;
  width = bounds.right - bounds.left;
  height = bounds.bottom - bounds.top;
  if (width <= 0 || height <= 0) return;
  dc = GetDC(NULL);
  if (dc) {
    int current = GetDeviceCaps(dc, LOGPIXELSX);
    if (current > 0) dpi = current;
    ReleaseDC(NULL, dc);
  }
  diameter = MulDiv(16, dpi, 96); /* 8 DIP corner radius */
  if (diameter > width) diameter = width;
  if (diameter > height) diameter = height;
  if(!query) query=(QueryComposition)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),"DwmIsCompositionEnabled");
  if(query && SUCCEEDED(query(&aero)) && aero && diameter>=4 && diameter<=64 && GetPropW(h,L"WXR.CustomCaption")){
    HIGHCONTRASTW hc={sizeof hc};
    eligible=!(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof hc,&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON));
  }
  if(eligible){
    HWND close=GetDlgItem(h,0x5c12);
    ULONG_PTR paint=(ULONG_PTR)GetPropW(close,L"WXR.CaptionBackground");
    SetPropW(h,L"WXR.RoundEdgeSample",(HANDLE)(ULONG_PTR)((diameter+1)/2));
    memcpy(colors,state->edge.color,sizeof colors);
    if(paint){
      COLORREF b=(COLORREF)(paint-1);
      colors[1]=((DWORD)GetRValue(b)<<16)|((DWORD)GetGValue(b)<<8)|GetBValue(b);
    }
    soft=state->edge.color_valid && paint!=0;
    state->applying=TRUE;
    if(!sh_edge_draw(h,&state->edge,bounds,(diameter+1)/2,dpi,soft,colors)){
      soft=FALSE;
      if(state->edge.overlay) ShowWindow(state->edge.overlay,SW_HIDE);
      sh_round_native_frame(h,FALSE);
    }else sh_round_native_frame(h,TRUE);
    state->applying=FALSE;
  }else{
    RemovePropW(h,L"WXR.RoundEdgeSample");
    if(state->edge.overlay) ShowWindow(state->edge.overlay,SW_HIDE);
    sh_round_native_frame(h,FALSE);
  }
  if (state->installed && width == state->width && height == state->height &&
      diameter == state->diameter && soft==state->soft) return;
  /* The translucent layer owns partial coverage; the main HWND keeps
     only fully covered pixels. Non-Aero uses the old region. */
  region=soft ? sh_edge_opaque_region(width,height,(diameter+1)/2) :
                CreateRoundRectRgn(0,0,width+1,height+1,diameter,diameter);
  if (!region) return;
  state->applying = TRUE; /* SetWindowRgn sends WM_WINDOWPOSCHANGED synchronously. */
  if (SetWindowRgn(h, region, IsWindowVisible(h))) {
    state->installed = TRUE; state->soft=soft;
    state->width = width;
    state->height = height;
    state->diameter = diameter;
  } else DeleteObject(region); /* on success the OS owns it */
  state->applying = FALSE;
}

static LRESULT CALLBACK sh_round_frame_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                             UINT_PTR id, DWORD_PTR ref)
{
  ShRoundFrame *state = (ShRoundFrame *)ref;
  if (msg == WM_NCDESTROY) {
    RemovePropW(h,L"WXR.RoundFrame");
    RemovePropW(h,L"WXR.RoundEdgeSample");
    RemoveWindowSubclass(h,sh_round_frame_proc,id);
    if(state->edge.overlay) DestroyWindow(state->edge.overlay);
    free(state);
  } else if(msg==SH_EDGE_UPDATE) {
    state->edge.queued=FALSE;
    sh_round_frame_update(h,state);
    return 0;
  } else if (msg == WM_SIZE || msg==WM_ACTIVATE || msg==WM_DWMCOMPOSITIONCHANGED ||
             msg==WM_SHOWWINDOW || (msg == WM_STYLECHANGED && (int)wp == GWL_STYLE) ||
             msg == WM_DPICHANGED || msg == WM_SETTINGCHANGE ||
             (msg == WM_WINDOWPOSCHANGED &&
              ((((const WINDOWPOS *)lp)->flags & (SWP_SHOWWINDOW|SWP_HIDEWINDOW)) ||
               (((const WINDOWPOS *)lp)->flags & (SWP_NOSIZE|SWP_NOMOVE))!=(SWP_NOSIZE|SWP_NOMOVE)))) {
    sh_round_frame_update(h, state);
  }
  return DefSubclassProc(h, msg, wp, lp);
}

/* Called from the compositor after copying just four samples out of its
   own back buffer, never from a desktop capture. */
__declspec(dllexport) void WINAPI WxrFrameEdgeColors(HWND host,const DWORD *colors)
{
  ShRoundFrame *state;
  if(!host || !colors || GetWindowThreadProcessId(host,NULL)!=GetCurrentThreadId()) return;
  state=(ShRoundFrame *)GetPropW(host,L"WXR.RoundFrame");
  if(!state || !GetPropW(host,L"WXR.RoundEdgeSample")) return;
  if(state->edge.color_valid && !memcmp(state->edge.color,colors,sizeof state->edge.color)) return;
  memcpy(state->edge.color,colors,sizeof state->edge.color);
  state->edge.color_valid=TRUE;
  if(!state->edge.queued) state->edge.queued=PostMessageW(host,SH_EDGE_UPDATE,0,0);
}

static void sh_round_frame_attach(HWND h)
{
  ShRoundFrame *state;

  HRGN existing;
  int region_type;
  if (GetPropW(h, L"WXR.RoundFrame")) return;
  existing = CreateRectRgn(0, 0, 0, 0);
  if (!existing) return;
  region_type = GetWindowRgn(h, existing);
  DeleteObject(existing);
  if (region_type != ERROR) return; /* preserve any shape already supplied by the app */
  state = (ShRoundFrame *)calloc(1, sizeof *state);
  if (!state) return;
  if (!SetPropW(h, L"WXR.RoundFrame", (HANDLE)state) ||
      !SetWindowSubclass(h, sh_round_frame_proc, 1, (DWORD_PTR)state)) {
    RemovePropW(h, L"WXR.RoundFrame");
    free(state);
    return;
  }
  sh_round_frame_update(h, state);
}
