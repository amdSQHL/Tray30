#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <cmath>
#include <dwrite_1.h>
#include <initguid.h>
#include <stdio.h>
#include <uiautomation.h>
#include <wchar.h>
#include <windows.h>

template <class T> struct Ptr
{
    T *p = nullptr;
    ~Ptr()
    {
        if (p)
            p->Release();
    }
    T *operator->()
    {
        return p;
    }
};
const wchar_t *cls = L"Clock30Lite.Panel.1";
HWND panel, bar;
RECT area, button;
COLORREF bg;
bool preview = false;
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
bool locate(RECT &r)
{
    bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    RECT br;
    if (!bar || !GetWindowRect(bar, &br))
        return false;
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
        BSTR s = nullptr;
        e->get_CurrentName(&s);
        bool match = s && (wcschr(s, L':') || wcsstr(s, L"时钟") || wcsstr(s, L"Clock"));
        SysFreeString(s);
        if (match && SUCCEEDED(e->get_CurrentBoundingRectangle(&r)) && r.right - r.left >= 36 &&
            r.right - r.left < 400 && r.top >= br.top && r.bottom <= br.bottom && r.right <= br.right &&
            r.left >= br.left && r.bottom - r.top >= 30)
            return true;
    }
    return false;
}
bool visible()
{
    POINT p = {(area.left + area.right) / 2, (area.top + area.bottom) / 2};
    HWND w = WindowFromPoint(p);
    return w == panel || (w && GetAncestor(w, GA_ROOT) == bar);
}
// The panel stays click-through. Only sample button state over the clock.
enum class Interaction
{
    Normal,
    Hover,
    Pressed
};
Interaction interaction = Interaction::Normal;

void updatePointer()
{
    POINT pt{};
    bool over = IsWindowVisible(panel) && GetCursorPos(&pt) && PtInRect(&button, pt);
    bool pressed = over && (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000);
    auto next = pressed ? Interaction::Pressed : over ? Interaction::Hover : Interaction::Normal;
    if (next != interaction)
    {
        interaction = next;
        InvalidateRect(panel, nullptr, FALSE);
    }
    SetTimer(panel, 4, over ? 32 : 150, nullptr);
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
    void draw(IDWriteBitmapRenderTarget *rt, float right, float baseline, COLORREF color)
    {
        rt->DrawGlyphRun(right - width, baseline, DWRITE_MEASURING_MODE_NATURAL, &run, style->params.p, color, nullptr);
    }
};
TextLine clockLine, calendarLine;
int rightPad, timePad;

// Check the narrow strip immediately left of the clock before widening it.
// Keep the sample in memory only and leave neighboring tray icons untouched.
int freeSpace(RECT r, int wanted)
{
    if (wanted <= 0)
        return 0;
    int h = r.bottom - r.top;
    HDC screen = GetDC(nullptr), copy = CreateCompatibleDC(screen);
    HBITMAP bits = CreateCompatibleBitmap(screen, wanted, h);
    auto old = SelectObject(copy, bits);
    int safe = 0;
    if (BitBlt(copy, 0, 0, wanted, h, screen, r.left - wanted, r.top, SRCCOPY))
    {
        for (int x = wanted - 1; x >= 0; --x)
        {
            bool clear = true;
            for (int y = 0; y < h; y++)
            {
                COLORREF v = GetPixel(copy, x, y);
                if (v == CLR_INVALID || abs(int(GetRValue(v)) - GetRValue(bg)) > 30 ||
                    abs(int(GetGValue(v)) - GetGValue(bg)) > 30 || abs(int(GetBValue(v)) - GetBValue(bg)) > 30)
                {
                    clear = false;
                    break;
                }
            }
            if (!clear)
                break;
            ++safe;
        }
    }
    SelectObject(copy, old);
    DeleteObject(bits);
    DeleteDC(copy);
    ReleaseDC(nullptr, screen);
    return safe;
}

void layout(RECT &r, int dpi)
{
    float em = 12.f * dpi / 96.f;
    clockLine.set(txt, em);
    calendarLine.set(dateText, em);
    // Keep fractional glyph positions but snap the right edge to a device pixel.
    timePad = rightPad = MulDiv(10, dpi, 288);
    // Leave the original top separator and outer taskbar margins exposed.
    int inset = MulDiv(4, dpi, 96);
    r.top += inset;
    r.bottom -= inset;
    int width = r.right - r.left;
    int need = int(ceilf(calendarLine.width)) + rightPad + MulDiv(1, dpi, 96) - width;
    int limit = MulDiv(12, dpi, 96);
    if (need > limit)
        need = limit;
    static RECT last{};
    static int spare = 0;
    if (!EqualRect(&r, &last) || !IsWindowVisible(panel))
    {
        spare = freeSpace(r, need);
        last = r;
    }
    if (need > 0)
    {
        r.left -= spare < need ? spare : need;
        // A wider button has a slightly different trailing inset in Explorer.
        if (spare > 0)
            timePad = rightPad = MulDiv(8, dpi, 288);
    }
    int available = r.right - r.left;
    if (calendarLine.width + rightPad + 1 > available)
        rightPad = 1;
    // A compact taskbar may have no free space. Keep full-sized, unscaled
    // glyphs and use a shorter year before resorting to month/day.
    if (calendarLine.width + rightPad + 1 > available)
        calendarLine.set(dateText + 2, em);
    if (calendarLine.width + rightPad + 1 > available)
        calendarLine.set(dateText + 5, em);
}

void paintClock(HDC dc, RECT rc, int dpi)
{
    Ptr<IDWriteBitmapRenderTarget> rt;
    if (FAILED(style->interop->CreateBitmapRenderTarget(dc, rc.right, rc.bottom, &rt.p)))
        return;
    Ptr<IDWriteBitmapRenderTarget1> aa;
    if (SUCCEEDED(rt->QueryInterface(__uuidof(IDWriteBitmapRenderTarget1), reinterpret_cast<void **>(&aa.p))))
        aa->SetTextAntialiasMode(DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->SetPixelsPerDip(1);
    HDC target = rt->GetMemoryDC();
    const bool light = GetRValue(bg) * 299 + GetGValue(bg) * 587 + GetBValue(bg) * 114 > 135000;
    bool down = interaction == Interaction::Pressed;
    auto brush = CreateSolidBrush(bg);
    FillRect(target, &rc, brush);
    DeleteObject(brush);
    if (interaction != Interaction::Normal)
    {
        int alpha = down ? 10 : 15;
        auto tint = [&](int c) { return (c * (255 - alpha) + (light ? 0 : 255) * alpha) / 255; };
        auto fill = CreateSolidBrush(RGB(tint(GetRValue(bg)), tint(GetGValue(bg)), tint(GetBValue(bg))));
        auto prev = SelectObject(target, fill);
        auto pen = SelectObject(target, GetStockObject(NULL_PEN));
        int diameter = MulDiv(8, dpi, 96);
        // The right-hand corner belongs to the native clock/notification group.
        RoundRect(target, 0, 0, rc.right + diameter / 2 + 1, rc.bottom + 1, diameter, diameter);
        SelectObject(target, pen);
        SelectObject(target, prev);
        DeleteObject(fill);
    }
    int c = light ? (down ? 92 : 24) : (down ? 207 : 255);
    float mid = rc.bottom / 2.f;
    clockLine.draw(rt.p, rc.right - timePad, mid - MulDiv(4, dpi, 96), RGB(c, c, c));
    calendarLine.draw(rt.p, rc.right - rightPad, mid + MulDiv(12, dpi, 96), RGB(c, c, c));
    BitBlt(dc, 0, 0, rc.right, rc.bottom, target, 0, 0, SRCCOPY);
}
void refresh()
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (preview)
    {
        t.wHour = 5;
        t.wMinute = 59;
    }
    if (t.wHour >= 6)
    {
        DestroyWindow(panel);
        return;
    }
    KillTimer(panel, 1);
    SetTimer(panel, 1, 60000 - t.wSecond * 1000 - t.wMilliseconds + 15, nullptr);
    formatClock(t);
#ifdef TRAY30_COMPARE
    GetLocalTime(&t);
    formatClock(t);
#endif
    RECT next{};
    if (!locate(next))
    {
        ShowWindow(panel, SW_HIDE);
        SetTimer(panel, 1, 10000, nullptr);
        return;
    }

    if (GetWindow(panel, GW_OWNER) != bar)
        SetWindowLongPtrW(panel, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(bar));
    button = area = next;
    if (!visible())
    {
        ShowWindow(panel, SW_HIDE);
        return;
    }
    if (!IsWindowVisible(panel))
    {
        HDC screen = GetDC(nullptr);
        bg = GetPixel(screen, area.left + 2, area.top + MulDiv(3, GetDpiForWindow(bar), 96));
        ReleaseDC(nullptr, screen);
        if (bg == CLR_INVALID)
            bg = RGB(32, 32, 32);
    }
    layout(area, GetDpiForWindow(bar));
    SetWindowPos(panel, HWND_TOPMOST, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    updatePointer();
    RedrawWindow(panel, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}
void CALLBACK eventHook(HWINEVENTHOOK, DWORD event, HWND w, LONG obj, LONG, DWORD, DWORD)
{
    if (event != EVENT_SYSTEM_FOREGROUND && (obj != OBJID_WINDOW || w != bar))
        return;
    // Explorer raises its own topmost window on both button-down and release.
    // Never hide while the tray is still underneath the overlay.
    if (visible() && IsWindowVisible(panel))
    {
        if (w == bar)
            SetWindowPos(panel, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        updatePointer();
        if (event == EVENT_SYSTEM_FOREGROUND)
            return;
    }
    else if (!visible())
    {
        ShowWindow(panel, SW_HIDE);
    }
    SetTimer(panel, 2, 100, nullptr);
}
LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == restartMsg || m == WM_DISPLAYCHANGE || m == WM_SETTINGCHANGE || m == WM_TIMECHANGE ||
        m == WM_POWERBROADCAST || m == WM_DPICHANGED)
    {
        if (m == restartMsg || m == WM_DISPLAYCHANGE)
            ShowWindow(w, SW_HIDE);
        SetTimer(w, 2, 120, nullptr);
        return TRUE;
    }
    switch (m)
    {
    case WM_TIMER:
        if (wp == 4)
        {
            if (IsWindowVisible(w))
                updatePointer();
            else
                KillTimer(w, 4);
            return 0;
        }
        KillTimer(w, wp);
        if (wp == 3)
            DestroyWindow(w);
        else
            refresh();
        return 0;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        paintClock(dc, rc, GetDpiForWindow(w));
        EndPaint(w, &ps);
        return 0;
    }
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
    SetLayeredWindowAttributes(panel, 0, 255, LWA_ALPHA);
    DWORD pid = 0;
    bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (bar)
        GetWindowThreadProcessId(bar, &pid);
    auto fg = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, eventHook, 0, 0,
                              WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    auto move = pid ? SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, eventHook, pid,
                                      0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS)
                    : nullptr;
    if (preview)
        SetTimer(panel, 3, 12000, nullptr);
    refresh();
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (move)
        UnhookWinEvent(move);
    if (fg)
        UnhookWinEvent(fg);
    CloseHandle(lock);
    return 0;
}
