#define _UNICODE
#define _WIN32_WINNT 0x0A00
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
RECT area;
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
    bool over = IsWindowVisible(panel) && GetCursorPos(&pt) && PtInRect(&area, pt);
    bool pressed = over && (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000);
    auto next = pressed ? Interaction::Pressed : over ? Interaction::Hover : Interaction::Normal;
    if (next != interaction)
    {
        interaction = next;
        InvalidateRect(panel, nullptr, FALSE);
    }
    SetTimer(panel, 4, over ? 32 : 150, nullptr);
}

void drawLine(HDC dc, RECT line, const wchar_t *text)
{
    SIZE sz{};
    int n = lstrlenW(text);
    GetTextExtentPoint32W(dc, text, n, &sz);
    int width = line.right - line.left;
    // The variable font has proportional digits. Use tabular spacing
    // for the calendar row when there is room, retaining right alignment.
    if (wcschr(text, L'/') && sz.cx < width && n < 32)
    {
        int dx[32]{};
        int extra = width - sz.cx;
        int used = 0;
        int digitWidth = 0;
        GetCharWidth32W(dc, L'0', L'0', &digitWidth);
        for (int i = 0; i < n; ++i)
        {
            SIZE glyph{};
            GetTextExtentPoint32W(dc, text + i, 1, &glyph);
            dx[i] = glyph.cx;
            if (i < n - 1 && text[i] != L'/' && dx[i] < digitWidth && extra > 0)
            {
                int pad = digitWidth - dx[i];
                if (pad > extra)
                    pad = extra;
                dx[i] += pad;
                extra -= pad;
            }
            if (i == 4 && text[i] == L'/' && extra > 0)
            {
                ++dx[i];
                --extra;
            }
            used += dx[i];
        }
        if (used <= width)
        {
            ExtTextOutW(dc, line.right - used, line.top + (line.bottom - line.top - sz.cy) / 2, 0, nullptr, text, n,
                        dx);
            return;
        }
    }
    int state = SaveDC(dc);
    // Keep the same baseline and height even if yesterday has more digits.
    if (sz.cx > width && width > 0)
    {
        SetGraphicsMode(dc, GM_ADVANCED);
        XFORM scale = {float(width) / sz.cx, 0, 0, 1, float(line.left), 0};
        SetWorldTransform(dc, &scale);
        line.left = 0;
        line.right = sz.cx;
    }
    DrawTextW(dc, text, n, &line, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
    RestoreDC(dc, state);
}

void paintClock(HDC dc, RECT rc, int dpi)
{
    const int mid = rc.bottom / 2, gap = MulDiv(8, dpi, 96);
    const bool light = GetRValue(bg) * 299 + GetGValue(bg) * 587 + GetBValue(bg) * 114 > 135000;
    const bool down = interaction == Interaction::Pressed;
    auto brush = CreateSolidBrush(bg);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    if (interaction != Interaction::Normal)
    {
        int alpha = down ? 10 : 16;
        auto tint = [&](int c) { return (c * (255 - alpha) + (light ? 0 : 255) * alpha) / 255; };
        auto fill = CreateSolidBrush(RGB(tint(GetRValue(bg)), tint(GetGValue(bg)), tint(GetBValue(bg))));
        auto prev = SelectObject(dc, fill);
        auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
        int inset = MulDiv(4, dpi, 96);
        RoundRect(dc, 0, inset, rc.right + 1, rc.bottom - inset + 1, gap, gap);
        SelectObject(dc, pen);
        SelectObject(dc, prev);
        DeleteObject(fill);
    }
    SetBkMode(dc, TRANSPARENT);
    int c = light ? (down ? 92 : 24) : (down ? 207 : 255);
    SetTextColor(dc, RGB(c, c, c));
    auto font = CreateFontW(-MulDiv(12, dpi, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                            ANTIALIASED_QUALITY, 0, L"Segoe UI Variable Text");
    auto old = SelectObject(dc, font);
    rc.left += MulDiv(2, dpi, 96);
    rc.right -= MulDiv(4, dpi, 96);
    int base = mid - 1;
    drawLine(dc, {rc.left, base - gap * 2, rc.right + 1, base}, txt);
    drawLine(dc, {rc.left, base, rc.right, base + gap * 2}, dateText);
    SelectObject(dc, old);
    DeleteObject(font);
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
    area = next;
    if (!visible())
    {
        ShowWindow(panel, SW_HIDE);
        return;
    }
    if (!IsWindowVisible(panel))
    {
        HDC screen = GetDC(nullptr);
        bg = GetPixel(screen, area.left + 2, area.top + 3);
        ReleaseDC(nullptr, screen);
        if (bg == CLR_INVALID)
            bg = RGB(32, 32, 32);
    }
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
        HDC buffer = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        auto old = SelectObject(buffer, bitmap);
        paintClock(buffer, rc, GetDpiForWindow(w));
        BitBlt(dc, 0, 0, rc.right, rc.bottom, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, old);
        DeleteObject(bitmap);
        DeleteDC(buffer);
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
    CoUninitialize();
    CloseHandle(lock);
    return 0;
}
