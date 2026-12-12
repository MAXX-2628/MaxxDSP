#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>

#include "ControlWindow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace maxxdsp::tools {

namespace {

constexpr wchar_t kMainClass[] = L"MaxxDspControlWindow";
constexpr wchar_t kPageClass[] = L"MaxxDspControlPage";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 50;
constexpr int kClientW = 900;   // client area at 100% scale
constexpr int kClientH = 640;
constexpr int kHeaderH = 64;
constexpr int kMargin = 12;
constexpr int kTabCount = 5;
const wchar_t* const kTabNames[kTabCount] = {L"Routing", L"EQ", L"Dynamic Bass", L"Compressor", L"Convolver"};

[[maybe_unused]] std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

class Win {
public:
    Win(RouterControl& rc, std::function<bool()> tick, const WindowOptions& opt)
        : rc_(rc), tick_(std::move(tick)), opt_(opt) {}

    int run() {
        INITCOMMONCONTROLSEX icc{sizeof icc, ICC_BAR_CLASSES | ICC_TAB_CLASSES | ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&icc);
        registerClasses();

        hwnd_ = CreateWindowExW(0, kMainClass, L"MaxxDSP",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr,
                                GetModuleHandleW(nullptr), this);
        if (!hwnd_) return 1;
        applyDpi(currentDpi());
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        SetTimer(hwnd_, kTimerId, kTimerMs, nullptr);

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwnd_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return exitCode_;
    }

private:
    RouterControl& rc_;
    std::function<bool()> tick_;
    WindowOptions opt_;
    HWND hwnd_ = nullptr, tab_ = nullptr;
    std::array<HWND, kTabCount> pages_{};
    HFONT font_ = nullptr;
    int dpi_ = 96;
    int exitCode_ = 0;
    Snapshot last_{};

    int px(int v) const { return scaleDpi(v, dpi_); }
    int currentDpi() const { return opt_.dpiOverride > 0 ? opt_.dpiOverride : static_cast<int>(GetDpiForWindow(hwnd_)); }

    static void registerClasses() {
        HINSTANCE hi = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = &Win::mainProc;
        wc.hInstance = hi;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
        wc.lpszClassName = kMainClass;
        RegisterClassExW(&wc);
        WNDCLASSEXW pc{sizeof pc};
        pc.lpfnWndProc = &Win::pageProc;
        pc.hInstance = hi;
        pc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        pc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW + 1));
        pc.lpszClassName = kPageClass;
        RegisterClassExW(&pc);
    }

    // (Re)builds fonts, window size and every child control for the given DPI.
    void applyDpi(int dpi) {
        dpi_ = std::max(96, dpi);
        if (font_) DeleteObject(font_);
        NONCLIENTMETRICSW ncm{sizeof ncm};
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, static_cast<UINT>(dpi_));
        font_ = CreateFontIndirectW(&ncm.lfMessageFont);

        RECT r{0, 0, px(kClientW), px(kClientH)};
        AdjustWindowRectExForDpi(&r, static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE)), FALSE, 0,
                                 static_cast<UINT>(dpi_));
        SetWindowPos(hwnd_, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        buildLayout();
    }

    void buildLayout() {
        const int sel = tab_ ? TabCtrl_GetCurSel(tab_) : 0;
        for (HWND p : pages_) if (p) DestroyWindow(p);
        if (tab_) DestroyWindow(tab_);
        pages_.fill(nullptr);

        tab_ = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
                               px(kMargin), px(kHeaderH), px(kClientW - 2 * kMargin), px(kClientH - kHeaderH - kMargin),
                               hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(tab_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        for (int i = 0; i < kTabCount; ++i) {
            TCITEMW item{};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<wchar_t*>(kTabNames[i]);
            SendMessageW(tab_, TCM_INSERTITEMW, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&item));
        }
        RECT body{};
        GetWindowRect(tab_, &body);
        MapWindowPoints(nullptr, hwnd_, reinterpret_cast<POINT*>(&body), 2);
        TabCtrl_AdjustRect(tab_, FALSE, &body);
        for (int i = 0; i < kTabCount; ++i) {
            pages_[static_cast<size_t>(i)] = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"", WS_CHILD | WS_CLIPCHILDREN,
                                           body.left, body.top, body.right - body.left, body.bottom - body.top,
                                           hwnd_, nullptr, GetModuleHandleW(nullptr), this);
        }
        buildRoutingPage(pages_[0]);
        buildEqPage(pages_[1]);
        buildDynBassPage(pages_[2]);
        buildCompressorPage(pages_[3]);
        buildConvolverPage(pages_[4]);
        selectTab(std::clamp(sel, 0, kTabCount - 1));
        refresh();
    }

    // Page contents are added by the tasks that own them; each takes the page window and fills it.
    void buildRoutingPage(HWND) {}
    void buildEqPage(HWND) {}
    void buildDynBassPage(HWND) {}
    void buildCompressorPage(HWND) {}
    void buildConvolverPage(HWND) {}

    void selectTab(int i) {
        TabCtrl_SetCurSel(tab_, i);
        for (int k = 0; k < kTabCount; ++k) ShowWindow(pages_[static_cast<size_t>(k)], k == i ? SW_SHOW : SW_HIDE);
    }

    void refresh() {
        last_ = rc_.status();
        refreshControls(last_);
        RECT h{0, 0, px(kClientW), px(kHeaderH)};
        InvalidateRect(hwnd_, &h, FALSE);
    }
    void refreshControls(const Snapshot&) {}

    // ---- header: four meters, double-buffered ----
    void paintHeader(HDC hdc) {
        RECT client;
        GetClientRect(hwnd_, &client);
        RECT hr{0, 0, client.right, px(kHeaderH)};
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, hr.right, hr.bottom);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);
        FillRect(mem, &hr, GetSysColorBrush(COLOR_BTNFACE));
        HGDIOBJ oldFont = SelectObject(mem, font_);
        SetBkMode(mem, TRANSPARENT);

        struct M { const wchar_t* name; float db; };
        const M meters[3] = {{L"In", last_.meterIn}, {L"AUX 1", last_.meterAux1}, {L"AUX 2", last_.meterAux2}};
        const int slotW = px((kClientW - 2 * kMargin) / 4);
        for (int i = 0; i < 3; ++i) {
            const int x = px(kMargin) + i * slotW;
            drawMeter(mem, x, px(14), slotW - px(14), px(18), meters[i].name, meters[i].db);
        }
        // Compressor gain reduction as text (0 dB = no reduction).
        const int x = px(kMargin) + 3 * slotW;
        wchar_t buf[48];
        std::swprintf(buf, 48, L"Comp GR  %.1f dB", static_cast<double>(std::min(0.0f, last_.meterCompGr)));
        RECT tr{x, px(14), x + slotW, px(32)};
        DrawTextW(mem, buf, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        BitBlt(hdc, 0, 0, hr.right, hr.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldFont);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
    }

    void drawMeter(HDC dc, int x, int y, int w, int h, const wchar_t* name, float db) {
        const int labelW = px(46), valueW = px(58);
        RECT lr{x, y, x + labelW, y + h};
        DrawTextW(dc, name, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT bar{x + labelW, y, x + w - valueW, y + h};
        HBRUSH back = CreateSolidBrush(RGB(60, 60, 60));
        FillRect(dc, &bar, back);
        DeleteObject(back);
        const float f = meterFraction(db);
        RECT fill = bar;
        fill.right = bar.left + static_cast<int>(static_cast<float>(bar.right - bar.left) * f);
        const COLORREF c = db > -3.0f ? RGB(220, 60, 50) : (db > -12.0f ? RGB(230, 190, 40) : RGB(60, 180, 90));
        HBRUSH fb = CreateSolidBrush(c);
        FillRect(dc, &fill, fb);
        DeleteObject(fb);
        wchar_t buf[24];
        if (std::isfinite(db) && db > -99.0f) std::swprintf(buf, 24, L"%.1f dB", static_cast<double>(db));
        else std::swprintf(buf, 24, L"-inf");
        RECT vr{x + w - valueW + px(4), y, x + w, y + h};
        DrawTextW(dc, buf, -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    // ---- window procedures ----
    static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        Win* self = nullptr;
        if (m == WM_NCCREATE) {
            self = static_cast<Win*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->hwnd_ = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<Win*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        return self ? self->onMessage(h, m, w, l) : DefWindowProcW(h, m, w, l);
    }

    // Pages only host controls: their notifications are handled by the main window.
    static LRESULT CALLBACK pageProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        switch (m) {
            case WM_COMMAND: case WM_HSCROLL: case WM_VSCROLL: case WM_NOTIFY: case WM_DRAWITEM:
                return SendMessageW(GetParent(h), m, w, l);
            case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN:
                SetBkMode(reinterpret_cast<HDC>(w), TRANSPARENT);
                return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
            default: return DefWindowProcW(h, m, w, l);
        }
    }

    LRESULT onMessage(HWND h, UINT m, WPARAM w, LPARAM l) {
        switch (m) {
            case WM_TIMER:
                if (w == kTimerId) {
                    if (tick_ && !tick_()) { PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
                    refresh();
                }
                return 0;
            case WM_ERASEBKGND: {
                // Everything below the header is covered by the tab control; clear only the strip of the header.
                RECT r;
                GetClientRect(h, &r);
                r.top = px(kHeaderH);
                FillRect(reinterpret_cast<HDC>(w), &r, GetSysColorBrush(COLOR_BTNFACE));
                return 1;
            }
            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(h, &ps);
                paintHeader(dc);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_NOTIFY: {
                auto* nh = reinterpret_cast<NMHDR*>(l);
                if (nh->hwndFrom == tab_ && nh->code == TCN_SELCHANGE) selectTab(TabCtrl_GetCurSel(tab_));
                return 0;
            }
            case WM_DPICHANGED: {
                const RECT* r = reinterpret_cast<RECT*>(l);
                SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
                if (opt_.dpiOverride <= 0) applyDpi(HIWORD(w));
                return 0;
            }
            case WM_CLOSE:
                KillTimer(h, kTimerId);
                DestroyWindow(h);
                return 0;
            case WM_DESTROY:
                if (font_) { DeleteObject(font_); font_ = nullptr; }
                PostQuitMessage(0);
                return 0;
            default:
                return DefWindowProcW(h, m, w, l);
        }
    }
};

} // namespace

int runControlWindow(RouterControl& rc, std::function<bool()> onTick, const WindowOptions& opt) {
    Win w(rc, std::move(onTick), opt);
    return w.run();
}

} // namespace maxxdsp::tools
