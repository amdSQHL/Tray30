#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <cmath>
#include <new>
#include <windows.h>
#include <dwmapi.h>
#include <dwrite_1.h>
#include <initguid.h>
#include <stdio.h>
#include <uiautomation.h>
#include <wchar.h>
#include <windows.h>

template <class T> struct Ptr
{
    T *p = nullptr;
    void reset(T *next = nullptr)
    {
        if (p)
            p->Release();
        p = next;
    }
    ~Ptr() { reset(); }
    Ptr() = default;
    Ptr(const Ptr &) = delete;
    Ptr &operator=(const Ptr &) = delete;
    T *operator->()
    {
        return p;
    }
};
const wchar_t *cls = L"Clock30Lite.Panel.1";
HWND panel, bar;
RECT button;
bool preview = false;
bool shown = false;
bool displayOff = false;
Ptr<IUIAutomationElement> *clockElement;
UINT restartMsg;
wchar_t txt[20], dateText[32];
void formatClock(SYSTEMTIME t)
{
    int h = t.wHour;
    if (h < 6)
    {
        // Treat local calendar fields as a civil date, independent of DST.
        FILETIME ft;
        SystemTimeToFileTime(&t, &ft);
        ULARGE_INTEGER v;
        v.LowPart = ft.dwLowDateTime;
        v.HighPart = ft.dwHighDateTime;
        v.QuadPart -= 864000000000ULL;
        ft.dwLowDateTime = v.LowPart;
        ft.dwHighDateTime = v.HighPart;
        FileTimeToSystemTime(&ft, &t);
        h += 24;
    }
    swprintf(txt, 20, L"%02d:%02d", h, t.wMinute);
    swprintf(dateText, 32, L"%d/%d/%d", t.wYear, t.wMonth, t.wDay);
}
bool readClock(IUIAutomationElement *e, const RECT &br, RECT &r)
{
    BSTR s = nullptr;
    HRESULT hr = e->get_CurrentName(&s);
    bool match = SUCCEEDED(hr) && s && (wcschr(s, L':') || wcsstr(s, L"时钟") || wcsstr(s, L"Clock"));
    SysFreeString(s);
    return match && SUCCEEDED(e->get_CurrentBoundingRectangle(&r)) && r.right - r.left >= 36 &&
           r.right - r.left < 400 && r.top >= br.top && r.bottom <= br.bottom && r.right <= br.right &&
           r.left >= br.left && r.bottom - r.top >= 30;
}
bool locate(RECT &r)
{
    HWND current = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (current != bar)
        clockElement->reset();
    bar = current;
    RECT br;
    if (!bar || !GetWindowRect(bar, &br))
        return false;
    // Keep only the element identity. Never reuse a rectangle from a previous minute.
    if (clockElement->p && readClock(clockElement->p, br, r))
        return true;
    clockElement->reset();
    Ptr<IUIAutomation> a;
    Ptr<IUIAutomationElement> root;
    Ptr<IUIAutomationCondition> c;
    Ptr<IUIAutomationElementArray> list;
    if (FAILED(
            CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, (void **)&a.p)) ||
        FAILED(a->ElementFromHandle(bar, &root.p)) || !root.p)
        return false;
    VARIANT v{};
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(L"SystemTray.OmniButton");
    HRESULT hr = a->CreatePropertyCondition(UIA_ClassNamePropertyId, v, &c.p);
    VariantClear(&v);
    if (FAILED(hr) || FAILED(root->FindAll(TreeScope_Descendants, c.p, &list.p)) || !list.p)
        return false;
    int n = 0;
    list->get_Length(&n);
    for (int i = 0; i < n; i++)
    {
        Ptr<IUIAutomationElement> e;
        if (FAILED(list->GetElement(i, &e.p)) || !e.p)
            continue;
        if (readClock(e.p, br, r))
        {
            clockElement->reset(e.p);
            e.p = nullptr;
            return true;
        }
    }
    return false;
}
bool visible()
{
    POINT p = {(button.left + button.right) / 2, (button.top + button.bottom) / 2};
    HWND w = WindowFromPoint(p);
    return w == panel || (w && GetAncestor(w, GA_ROOT) == bar);
}
// Use a private, high-resolution timer only during a clock press. Avoid
// changing the process or system timer resolution. Older systems fall back
// to a window timer.
HANDLE dragTimer=nullptr;
void cancelDragTimer()
{
    if (dragTimer) CancelWaitableTimer(dragTimer);
    KillTimer(panel,7);
}
bool startDragTimer()
{
    if (dragTimer)
    {
        LARGE_INTEGER due{};
        due.QuadPart=-50000; // relative 5 ms
        if (SetWaitableTimer(dragTimer,&due,5,nullptr,nullptr,FALSE)) return true;
    }
    return SetTimer(panel,7,15,nullptr)!=0;
}
void stopTracking();
void hideClock()
{
    stopTracking();
    KillTimer(panel,4);
    KillTimer(panel,5);
    KillTimer(panel,6);
    ShowWindow(panel,SW_HIDE);
}

// DirectWrite uses fractional advances. Rounding each glyph to a pixel
// changes the spacing of a ten-character date by several pixels.
struct Typography
{
    Ptr<IDWriteFactory> factory;
    Ptr<IDWriteGdiInterop> interop;
    Ptr<IDWriteRenderingParams> params;
    Ptr<IDWriteFontFace> face;
    DWRITE_FONT_METRICS metrics{};
    bool init()
    {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown **>(&factory.p))))
            return false;
        Ptr<IDWriteFontCollection> collection;
        Ptr<IDWriteFontFamily> family;
        Ptr<IDWriteFont> font;
        UINT32 i = 0;
        BOOL found = FALSE;
        if (FAILED(factory->GetGdiInterop(&interop.p)) || FAILED(factory->CreateRenderingParams(&params.p)) ||
            FAILED(factory->GetSystemFontCollection(&collection.p)) ||
            FAILED(collection->FindFamilyName(L"Segoe UI", &i, &found)) || !found ||
            FAILED(collection->GetFontFamily(i, &family.p)) ||
            FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL, &font.p)) ||
            FAILED(font->CreateFontFace(&face.p)))
            return false;
        face->GetMetrics(&metrics);
        return metrics.designUnitsPerEm != 0;
    }
};
Typography *style;
struct TextLine
{
    UINT16 ids[32]{};
    FLOAT advances[32]{};
    DWRITE_GLYPH_RUN run{};
    float width = 0;
    void set(const wchar_t *text, float em)
    {
        UINT32 codes[32]{};
        UINT32 n = lstrlenW(text);
        for (UINT32 i = 0; i < n; i++)
            codes[i] = text[i];
        auto face = style->face.p;
        face->GetGlyphIndices(codes, n, ids);
        DWRITE_GLYPH_METRICS gm[32]{};
        face->GetDesignGlyphMetrics(ids, n, gm, FALSE);
        width = 0;
        for (UINT32 i = 0; i < n; i++)
        {
            advances[i] = em * gm[i].advanceWidth / style->metrics.designUnitsPerEm;
            width += advances[i];
        }
        run = {face, em, n, ids, advances, nullptr, FALSE, 0};
    }
    bool draw(IDWriteBitmapRenderTarget *rt, float right, float baseline, COLORREF color)
    {
        return SUCCEEDED(rt->DrawGlyphRun(right - width, baseline, DWRITE_MEASURING_MODE_NATURAL, &run, style->params.p, color, nullptr));
    }
};
struct NativeRows
{
    RECT time{}, date{};
    bool seconds = false;
    int hour = -1;
};

bool parseTime(const wchar_t *s, NativeRows &rows)
{
    if (!s) return false;
    int n = lstrlenW(s);
    if (n < 4 || n > 8) return false;
    int i = s[1] == L':' ? 1 : 2;
    if (s[i] != L':' || (n != i + 3 && n != i + 6)) return false;
    rows.seconds = n == i + 6;
    for (int k = 0; k < n; ++k)
    {
        if (k == i || k == i + 3) { if (s[k] != L':') return false; }
        else if (s[k] < L'0' || s[k] > L'9') return false;
    }
    rows.hour = i == 1 ? s[0]-L'0' : (s[0]-L'0')*10+s[1]-L'0';
    return rows.hour < 24 && s[i+1] < L'6' && (!rows.seconds || s[i+4] < L'6');
}

bool getRows(NativeRows &rows)
{
    Ptr<IUIAutomation> a;
    Ptr<IUIAutomationTreeWalker> walk;
    Ptr<IUIAutomationElement> first, second;
    if (!clockElement->p ||
        FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, (void **)&a.p)) ||
        FAILED(a->get_RawViewWalker(&walk.p)) || !walk.p ||
        FAILED(walk->GetFirstChildElement(clockElement->p, &first.p)) || !first.p ||
        FAILED(walk->GetNextSiblingElement(first.p, &second.p)) || !second.p) return false;
    auto row = [](IUIAutomationElement *e, RECT &r) {
        CONTROLTYPEID kind = 0;
        return SUCCEEDED(e->get_CurrentControlType(&kind)) && kind == UIA_TextControlTypeId &&
            SUCCEEDED(e->get_CurrentBoundingRectangle(&r)) && r.left >= button.left &&
            r.right <= button.right && r.top >= button.top && r.bottom <= button.bottom &&
            r.right-r.left >= 20 && r.bottom-r.top >= 10;
    };
    if (!row(first.p, rows.time) || !row(second.p, rows.date) || rows.time.bottom > rows.date.top+1)
        return false;
    BSTR s = nullptr;
    bool valid = SUCCEEDED(first->get_CurrentName(&s)) && parseTime(s, rows);
    SysFreeString(s);
    return valid;
}

struct Surface
{
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    DWORD *pixels = nullptr;
    bool init(int w, int h)
    {
        dc=CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bmp = CreateDIBSection(dc,&bi,DIB_RGB_COLORS,(void**)&pixels,nullptr,0);
        if (!dc || !bmp || !pixels) return false;
        old = SelectObject(dc,bmp);
        return old != nullptr;
    }
    ~Surface()
    {
        if (old) SelectObject(dc,old);
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
    }
};

int brightness(DWORD v)
{
    return int(((v>>16)&255)*299 + ((v>>8)&255)*587 + (v&255)*114)/1000;
}

// Recompose from the original glyphs, never from an already tinted frame.
static int blendChannel(int pixel,int base,int ink,int bg,int fg)
{
    if (base==ink) return bg;
    int value=bg+int(std::lround(double(pixel-base)*(fg-bg)/(ink-base)));
    return value<0?0:value>255?255:value;
}

struct Layer
{
    RECT rect{};
    DWORD initial=0, current=0;
    int suffixLeft=0,suffixWidth=0,rowHeight=0;
    int foreground=255;
    bool clockCapture=false;
    bool inside=false;
    HWND captureWindow=nullptr;
    DWORD pressedBg=0;
    int pressedFg=0;
    DWORD *ink=nullptr;
    ~Layer(){delete[] ink;}
    bool commit(HDC dc)
    {
        POINT dest{rect.left, rect.top}, src{};
        SIZE size{rect.right-rect.left,rect.bottom-rect.top};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        return UpdateLayeredWindow(panel,nullptr,&dest,&size,dc,&src,0,&blend,ULW_ALPHA);
    }
    // The screen read can take more than a frame. Submit the native press
    // response first, then use the real minute pixels for theme correction.
    void capture(bool down, HWND source)
    {
        if (!ink) return;
        bool light=brightness(initial)>135;
        if (!down)
        {
            cancelDragTimer();
            captureWindow=nullptr;
            if (clockCapture) recolor(current,light?24:255);
            clockCapture=false;
            return;
        }
        if (GetAncestor(source,GA_ROOT)!=bar) return;
        DWORD pos=GetMessagePos();
        POINT point{(SHORT)LOWORD(pos),(SHORT)HIWORD(pos)};
        if (!PtInRect(&button,point)) GetCursorPos(&point);
        wchar_t active[96]{};
        GetClassNameW(GetForegroundWindow(),active,96);
        // CoreWindow can also be an unrelated flyout. Suppress only the
        // prediction during dismissal, never the native color measurement.
        bool predict=wcscmp(active,L"Windows.UI.Core.CoreWindow")!=0;
        clockCapture=PtInRect(&button,point)!=FALSE;
        if (!clockCapture) { stopTracking(); return; }
        inside=true;
        captureWindow=source;
        pressedBg=current;
        pressedFg=light?92:205;
        if (!startDragTimer())
        {
            stopTracking();
            return;
        }
        // After dismissal, Windows can leave the pointer over a non-hovered
        // clock. Only anticipate dimming when the hover tint is present.
        int tint=brightness(current)-brightness(initial);
        if (predict && (light ? tint<=-3 : tint>=3))
            recolor(current,pressedFg);
    }
    void track()
    {
        if (!clockCapture) { cancelDragTimer(); return; }
        GUITHREADINFO info{};
        info.cbSize=sizeof(info);
        DWORD tid=GetWindowThreadProcessId(captureWindow,nullptr);
        if (!tid || !GetGUIThreadInfo(tid,&info) || info.hwndCapture!=captureWindow ||
            !IsWindowVisible(panel) || displayOff)
        {
            capture(false,nullptr);
            return;
        }
        POINT p{};
        if (!GetCursorPos(&p)) return;
        bool over=PtInRect(&button,p)!=FALSE;
        if (over==inside) return;
        inside=over;
        // Only on a boundary crossing: predict the first frame, then sample
        // the native minute after the compositor has updated.
        if (over) recolor(pressedBg,pressedFg);
        else recolor(initial,brightness(initial)>135?24:255);
        KillTimer(panel,6);
        SetTimer(panel,5,16,nullptr);
    }
    void sync(bool sampleInk=false)
    {
        if (!ink || displayOff || !IsWindowVisible(panel) || !visible()) return;
        int w=rect.right-rect.left;
        HDC dc=GetDC(nullptr);
        if (!dc) return;
        // The colon and minutes remain native and transparent in our layer.
        // Only a click needs the glyph sample. Idle checks still read one pixel.
        int next=foreground;
        COLORREF c=CLR_INVALID;
        Surface probe;
        if (sampleInk && clockCapture && suffixWidth>0 && rowHeight>0 && probe.init(suffixWidth,rowHeight) &&
            BitBlt(probe.dc,0,0,suffixWidth,rowHeight,dc,rect.left+suffixLeft,rect.top,SRCCOPY) &&
            GdiFlush())
        {
            DWORD base=probe.pixels[suffixWidth/2];
            c=RGB((base>>16)&255,(base>>8)&255,base&255);
            bool light=brightness(initial)>135;
            int peak=brightness(base);
            for (int i=0;i<suffixWidth*rowHeight;++i)
            {
                int v=brightness(probe.pixels[i]);
                if (light ? v<peak : v>peak) peak=v;
            }
            if (abs(peak-brightness(base))>=55)
                next=peak;
            if (inside && (light ? peak>45 : peak<235) && abs(peak-brightness(base))>=55)
            {
                pressedBg=base&0xffffff;
                pressedFg=peak;
            }
        }
        else c=GetPixel(dc,rect.left+w/2,rect.top);
        ReleaseDC(nullptr,dc);
        if (c==CLR_INVALID) return;
        DWORD bg=RGB(GetBValue(c),GetGValue(c),GetRValue(c));
        recolor(bg,next);
    }
    void recolor(DWORD bg,int next)
    {
        if ((bg==current && next==foreground) || abs(brightness(bg)-brightness(initial))>35) return;
        int w=rect.right-rect.left,h=rect.bottom-rect.top;
        Surface out;
        if (!out.init(w,h)) return;
        int fg=brightness(initial)>135?24:255;
        for(int i=0;i<w*h;++i)
        {
            if (!ink[i]) {out.pixels[i]=0; continue;}
            DWORD v=0xff000000;
            for(int shift=0;shift<24;shift+=8)
            {
                int a=(initial>>shift)&255, b=(bg>>shift)&255, p=(ink[i]>>shift)&255;
                v|=DWORD(blendChannel(p,a,fg,b,next))<<shift;
            }
            out.pixels[i]=v;
        }
        if (commit(out.dc)) { current=bg; foreground=next; }
    }
} layer;

void stopTracking()
{
    cancelDragTimer();
    layer.clockCapture=false;
    layer.captureWindow=nullptr;
}

void checkActivity()
{
    static DWORD sampled=0;
    LASTINPUTINFO info{sizeof(info),0};
    if (!GetLastInputInfo(&info) || info.dwTime==sampled) return;
    // No cursor coordinates or key states. Wait for the native fade to settle.
    if (GetTickCount()-info.dwTime<120) return;
    sampled=info.dwTime;
    // A drag can stop inside the same button after crossing a XAML child.
    // Recheck native ink once after input settles, never on every track tick.
    layer.sync(layer.clockCapture);
}

// The source bitmap never leaves this function. Keep only the old glyph
// footprints and the new ink; all other pixels are fully transparent.
bool renderText(NativeRows rows, int dpi)
{
    RECT r{button.left,rows.time.top,button.right,rows.date.bottom};
    int w = r.right-r.left, h = r.bottom-r.top;
    if (w<32 || w>400 || h<20 || h>240 || dpi<72 || dpi>480) return false;
    OffsetRect(&rows.time,-r.left,-r.top);
    OffsetRect(&rows.date,-r.left,-r.top);
    int split = rows.date.top;
    float em = 12.f*dpi/96.f;
    TextLine suffix, hours, date;
    suffix.set(rows.seconds ? L":00:00" : L":00",em);
    wchar_t digits[] = {txt[0],txt[1],0};
    hours.set(digits,em);
    date.set(dateText,em);
    int pad = MulDiv(2,dpi,96);
    float available = float(rows.date.right-pad);
    if (date.width > available)
    {
        auto value = available < date.width * 0.80f ? dateText+2 : dateText;
        date.set(value,em);
        if (date.width > available) date.set(value,em * available/date.width);
    }
    if (date.width > available+0.5f || available <= 0) return false;
    float boundary = rows.time.right-suffix.width;
    int stop = int(std::round(boundary));
    int start = int(std::floor(boundary-hours.width))-1;
    if (start < 0 || stop >= w || stop <= start || split<1 || split>=h) return false;

    bool reuse = IsWindowVisible(panel) && layer.ink && EqualRect(&r,&layer.rect);
    Surface native, output;
    if (!native.init(w,h) || !output.init(w,h)) return false;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    bool captured = BitBlt(native.dc,0,0,w,h,screen,r.left,r.top,SRCCOPY);
    ReleaseDC(nullptr,screen);
    if (!captured || !GdiFlush()) return false;
    DWORD bg = native.pixels[w/2] & 0xffffff;
    int level = brightness(bg);
    Ptr<IDWriteBitmapRenderTarget> rt;
    if (FAILED(style->interop->CreateBitmapRenderTarget(output.dc,w,h,&rt.p))) return false;
    Ptr<IDWriteBitmapRenderTarget1> aa;
    if (SUCCEEDED(rt->QueryInterface(__uuidof(IDWriteBitmapRenderTarget1), (void**)&aa.p)))
        aa->SetTextAntialiasMode(DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->SetPixelsPerDip(1);
    HDC canvas = rt->GetMemoryDC();
    RECT rc{0,0,w,h};
    SetDCBrushColor(canvas,RGB((bg>>16)&255,(bg>>8)&255,bg&255));
    if (!FillRect(canvas,&rc,(HBRUSH)GetStockObject(DC_BRUSH))) return false;
    COLORREF ink = level > 135 ? RGB(24,24,24) : RGB(255,255,255);
    int base = (button.top+button.bottom)/2-r.top;
    if (!hours.draw(rt.p,boundary,base-MulDiv(4,dpi,96),ink) ||
        !date.draw(rt.p,float(rows.date.right),base+MulDiv(12,dpi,96),ink)) return false;
    if (!BitBlt(output.dc,0,0,w,h,canvas,0,0,SRCCOPY) || !GdiFlush()) return false;
    int oldHour=0,oldDate=0,newHour=0,newDate=0;
    for (int y=0;y<h;++y)
    for (int x=0;x<w;++x)
    {
        int i=y*w+x;
        DWORD &v=output.pixels[i];
        bool top=y<split;
        if ((top && (x<start || x>=stop)) || (!top && (x<1 || x>=rows.date.right+1)))
        {
            v=0;
            continue;
        }
        int contrast=abs(brightness(native.pixels[i])-level);
        if (contrast>70) ++(top ? oldHour : oldDate);
        if (abs(brightness(v)-level)>70) ++(top ? newHour : newDate);
        // The native units digit can change a frame before the hour callback.
        // Keep that narrow cell covered until the atomic bitmap swap.
        bool units=top && x>=stop-int(ceilf(em*0.56f))-1 &&
            y>=base-MulDiv(14,dpi,96) && y<=base-MulDiv(3,dpi,96);
        if (contrast>4 || (v&0xffffff)!=bg || units || (reuse && layer.ink[i])) v|=0xff000000;
        else v=0;
    }
    if (oldHour<4 || oldDate<8 || newHour<6 || newDate<8 ||
        oldHour>int(em*em*1.4f) || oldDate>w*(h-split)/2) return false;
    DWORD *pixels=new(std::nothrow) DWORD[w*h];
    if (!pixels) return false;
    memcpy(pixels,output.pixels,w*h*sizeof(DWORD));
    delete[] layer.ink;
    layer.ink=pixels;
    layer.rect=r;
    layer.current=layer.initial=bg;
    layer.foreground=level>135?24:255;
    layer.suffixLeft=stop;
    layer.suffixWidth=rows.time.right-stop;
    layer.rowHeight=split;
    if (!layer.commit(output.dc) ||
        !SetWindowPos(panel,HWND_TOPMOST,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_SHOWWINDOW))
        return false;
    SetTimer(panel,4,500,nullptr);
    return true;
}

void refresh(bool minuteTick = false)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    int actual = t.wHour;
    if (preview) t.wHour = 5;
    if (t.wHour >= 6) { DestroyWindow(panel); return; }
    KillTimer(panel,1);
    if (displayOff)
    {
        if (!preview)
            SetTimer(panel,1,((6-t.wHour)*3600-t.wMinute*60-t.wSecond)*1000-t.wMilliseconds+15,nullptr);
        return;
    }
    UINT wait = 60000 - t.wSecond*1000 - t.wMilliseconds;
    SetTimer(panel,1,wait + (t.wMinute==59 ? 15 : 750),nullptr);
    formatClock(t);
    static int failures=0;
    auto retry=[]() {
        hideClock();
        if (++failures<=2 && IsWindow(panel)) SetTimer(panel,2,1800,nullptr);
    };
    RECT next{};
    if (!locate(next)) { retry(); return; }
    if (GetWindow(panel,GW_OWNER)!=bar)
        SetWindowLongPtrW(panel,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(bar));
    static int displayed=-1, lastDpi=0;
    static wchar_t lastDate[32]{};
    static NativeRows previous{};
    int dpi=GetDpiForWindow(bar);
    bool same=minuteTick && IsWindowVisible(panel) && displayed==actual && lastDpi==dpi &&
              EqualRect(&button,&next) && !wcscmp(dateText,lastDate);
    button=next;
    if (!visible()) { hideClock(); return; }
    if (same) return;
    NativeRows rows;
    if (!getRows(rows) || rows.hour!=actual)
    {
        // Explorer can publish the new minute slightly after our hour timer.
        // Keep the existing glyphs during a bounded wait for the native row.
        if (t.wMinute==0 && t.wSecond==0 && displayed==actual-1 && displayed>=0 &&
            IsWindowVisible(panel) && lastDpi==dpi && !wcscmp(dateText,lastDate) &&
            SetTimer(panel,2,50,nullptr)) return;
        retry();
        return;
    }
    if (IsWindowVisible(panel) && displayed==actual && lastDpi==dpi &&
        !wcscmp(dateText,lastDate) && EqualRect(&previous.time,&rows.time) &&
        EqualRect(&previous.date,&rows.date) && previous.seconds==rows.seconds)
        return;
    if (IsWindowVisible(panel) && (!EqualRect(&previous.time,&rows.time) ||
        !EqualRect(&previous.date,&rows.date) || previous.seconds!=rows.seconds || lastDpi!=dpi))
    { hideClock(); DwmFlush(); }
    if (!visible() || !renderText(rows,dpi)) { retry(); return; }
    previous=rows;
    failures=0;
    shown=true;
    displayed=actual;
    lastDpi=dpi;
    wcscpy(lastDate,dateText);
}
// Show Desktop can put Shell_TrayWnd above its visible owned panel.
// Only repair reversed order. Never activate or move the taskbar itself.
int orderChecks=0;
void restoreClockOrder()
{
    if (displayOff || !bar || !IsWindowVisible(panel) || !visible()) return;
    HWND h=GetTopWindow(nullptr);
    for (int i=0; h && i<256; ++i, h=GetWindow(h,GW_HWNDNEXT))
    {
        if (h==panel) return;
        if (h==bar)
        {
            SetWindowPos(panel,HWND_TOPMOST,0,0,0,0,
                         SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
            return;
        }
    }
}

void CALLBACK eventHook(HWINEVENTHOOK, DWORD event, HWND w, LONG obj, LONG, DWORD, DWORD)
{
    if (displayOff) return;
    if (event==EVENT_SYSTEM_CAPTURESTART || event==EVENT_SYSTEM_CAPTUREEND || (event==EVENT_SYSTEM_FOREGROUND && w==bar))
    {
        if (IsWindowVisible(panel))
        {
            KillTimer(panel,6);
            if (event!=EVENT_SYSTEM_FOREGROUND) layer.capture(event==EVENT_SYSTEM_CAPTURESTART,w);
            SetTimer(panel,5,16,nullptr);
        }
        if (event!=EVENT_SYSTEM_FOREGROUND) return;
    }
    if (event != EVENT_SYSTEM_FOREGROUND && (obj != OBJID_WINDOW || w != bar))
        return;
    // Desktop transitions can finish after the foreground notification.
    if (event==EVENT_SYSTEM_FOREGROUND)
    {
        static bool wasDesktop=false;
        wchar_t name[64]{};
        GetClassNameW(w,name,64);
        bool desktop=w==GetShellWindow() || !wcscmp(name,L"WorkerW") || !wcscmp(name,L"Progman");
        if (desktop || wasDesktop)
        {
            orderChecks=4;
            SetTimer(panel,8,16,nullptr);
        }
        wasDesktop=desktop;
    }
    // Never hide while the tray is still underneath the overlay.
    if (visible() && IsWindowVisible(panel))
    {
        restoreClockOrder();

        if (event == EVENT_SYSTEM_FOREGROUND)
            return;
    }
    else if (!visible())
    {
        hideClock();
    }
    SetTimer(panel, 2, 100, nullptr);
}
LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_POWERBROADCAST && wp == PBT_POWERSETTINGCHANGE && lp)
    {
        auto power = reinterpret_cast<const POWERBROADCAST_SETTING *>(lp);
        if (IsEqualGUID(power->PowerSetting, GUID_SESSION_DISPLAY_STATUS) && power->DataLength == sizeof(DWORD))
        {
            DWORD state;
            memcpy(&state, power->Data, sizeof(state));
            displayOff = state == 0;
            if (displayOff) hideClock();
        }
    }
    if (m == restartMsg || m == WM_DISPLAYCHANGE || m == WM_SETTINGCHANGE || m == WM_TIMECHANGE ||
        m == WM_POWERBROADCAST || m == WM_DPICHANGED)
    {
        if (m == restartMsg || m == WM_DISPLAYCHANGE || m == WM_DPICHANGED || m == WM_SETTINGCHANGE)
        {
            hideClock();
            clockElement->reset();
        }
        SetTimer(w, 2, 120, nullptr);
        return TRUE;
    }
    switch (m)
    {
    case WM_TIMER:
        if (wp==7) { layer.track(); return 0; }
        if (wp==4) { checkActivity(); return 0; }
        KillTimer(w, wp);
        if (wp==8)
        {
            restoreClockOrder();
            if (!displayOff && orderChecks>0)
                SetTimer(panel,8,--orderChecks ? 16 : 120,nullptr);
            return 0;
        }
        if (wp==5) { layer.sync(true); if (IsWindowVisible(panel)) SetTimer(panel,6,100,nullptr); return 0; }
        if (wp==6) { layer.sync(true); return 0; }
        if (wp == 3)
            DestroyWindow(w);
        else
            refresh(wp == 1);
        return 0;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
int WINAPI wWinMain(HINSTANCE h, HINSTANCE, LPWSTR args, int)
{
    args[wcscspn(args, L" \t")] = 0;
    if (!wcscmp(args, L"/test"))
    {
        if (blendChannel(255,28,255,37,205)!=205 || blendChannel(28,28,255,37,205)!=37 ||
            blendChannel(24,240,24,230,92)!=92 || blendChannel(240,240,24,230,92)!=230)
            return 9;
        for (int i=28;i<=255;i++)
            if (blendChannel(i,28,255,28,255)!=i) return 10;
        NativeRows rows;
        if (!parseTime(L"5:03",rows) || rows.hour!=5 || !parseTime(L"00:14:59",rows) ||
            !rows.seconds || parseTime(L"7:66",rows) || parseTime(L"12:01 PM",rows) ||
            parseTime(L"24:01",rows) || parseTime(L"01:00:60",rows)) return 6;
        for (int i = 0; i < 1440; i++)
        {
            SYSTEMTIME day{2026, 5, 0, 1, WORD(i / 60), WORD(i % 60), 0, 0};
            formatClock(day);
            wchar_t expected[20];
            swprintf(expected, 20, L"%02d:%02d", (i / 60 + 18) % 24 + 6, i % 60);
            if (wcscmp(txt, expected) || wcscmp(dateText, i < 360 ? L"2026/4/30" : L"2026/5/1"))
                return 4;
        }
        SYSTEMTIME t{2027, 1, 0, 1, 0, 0, 0, 0};
        formatClock(t);
        if (wcscmp(txt, L"24:00") || wcscmp(dateText, L"2026/12/31"))
            return 1;
        t = {2024, 3, 0, 1, 5, 59, 0, 0};
        formatClock(t);
        if (wcscmp(txt, L"29:59") || wcscmp(dateText, L"2024/2/29"))
            return 2;
        t.wHour = 6;
        t.wMinute = 0;
        formatClock(t);
        return wcscmp(txt, L"06:00") || wcscmp(dateText, L"2024/3/1");
    }
    preview = !wcscmp(args, L"/preview");
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (!preview && t.wHour >= 6)
        return 0;
    HANDLE lock = CreateMutexW(nullptr, FALSE, L"Local\\Clock30Lite.Worker.1");
    if (!lock || GetLastError() == ERROR_ALREADY_EXISTS)
        return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct Apartment
    {
        ~Apartment()
        {
            CoUninitialize();
        }
    } apartment;
    Ptr<IUIAutomationElement> cache;
    clockElement = &cache;
    Typography typography;
    style = &typography;
    if (!style->init())
        return 5;
    restartMsg = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = h;
    wc.lpszClassName = cls;
    RegisterClassW(&wc);
    bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    panel = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST,
                            cls, L"", WS_POPUP, 0, 0, 0, 0, bar, nullptr, h, nullptr);
    if (!panel)
        return 3;

    auto power = RegisterPowerSettingNotification(panel, &GUID_SESSION_DISPLAY_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
    DWORD pid = 0;
    bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (bar)
        GetWindowThreadProcessId(bar, &pid);
    auto fg = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, eventHook, 0, 0,
                              WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    auto capture=pid ? SetWinEventHook(EVENT_SYSTEM_CAPTURESTART,EVENT_SYSTEM_CAPTUREEND,nullptr,eventHook,pid,
                                     0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS) : nullptr;
    auto move = pid ? SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, eventHook, pid,
                                      0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS)
                    : nullptr;
    if (preview && !SetTimer(panel, 3, 12000, nullptr))
        return 7;
    constexpr DWORD highResolution=0x2; // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
    dragTimer=CreateWaitableTimerExW(nullptr,nullptr,highResolution,TIMER_MODIFY_STATE|SYNCHRONIZE);
    refresh();
    MSG msg{};
    bool running=true;
    while (running)
    {
        DWORD count=dragTimer ? 1 : 0;
        DWORD result=MsgWaitForMultipleObjectsEx(count,dragTimer ? &dragTimer : nullptr,
                                                 INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (result==WAIT_FAILED) break;
        if (count && result==WAIT_OBJECT_0) layer.track();
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))
        {
            if (msg.message==WM_QUIT) { running=false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (dragTimer) { CloseHandle(dragTimer); dragTimer=nullptr; }
    if (power)
        UnregisterPowerSettingNotification(power);
    if (move)
        UnhookWinEvent(move);
    if (capture)
        UnhookWinEvent(capture);
    if (fg)
        UnhookWinEvent(fg);
    CloseHandle(lock);
    return preview && !shown ? 8 : 0;
}
