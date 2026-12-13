#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vsstyle.h>

#include "ControlWindow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace maxxdsp::tools {

namespace {

constexpr wchar_t kMainClass[] = L"MaxxDspControlWindow";
constexpr wchar_t kPageClass[] = L"MaxxDspControlPage";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 50;
constexpr UINT kSmokeMsg = WM_APP + 1;
// Layout (client area at 100% scale): a header with the meters, an always-visible strip panel on the left
// (AUX 1, AUX 2, Master) and four tabs on the right.
constexpr int kClientW = 1100;
constexpr int kClientH = 580;
constexpr int kHeaderH = 56;
constexpr int kBodyTop = 60;
constexpr int kMargin = 12;
constexpr int kSideW = 340;
constexpr int kTabX = kMargin + kSideW + kMargin;
constexpr int kTabCount = 4;
const wchar_t* const kTabNames[kTabCount] = {L"Routing", L"Woofer", L"EQ", L"Effects"};

struct EqPreset { const wchar_t* name; const char* id; };
constexpr EqPreset kEqPresets[] = {{L"Flat", "flat"}, {L"Studio Master", "master"}, {L"Bass Punch", "bass"},
                                   {L"Vocal Clarity", "clarity"}, {L"Electronic Club", "club"}};

std::wstring widen(const std::string& s) {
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
        if (opt_.smoke) PostMessageW(hwnd_, kSmokeMsg, 0, 0);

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

    // ---- control ids and bindings (shared by every page, and by the smoke driver) ----
    enum Id : int {
        kSliderBase = 1000,   // + int(Ctl)
        kCheckBase = 2000,    // + int(Toggle)
        kModeCombo = 3001, kSlopeCombo, kProfileCombo, kAux1Dev, kAux2Dev, kConvProfileCombo,
        kSolo1 = 3101, kSolo2, kUnmute, kReset, kDynQuick,
        kEqPresetBase = 3200, // + index into kEqPresets
        kCompPresetBase = 3300, // + index into kCompPresets
        kNudgeDownBase = 4000, kNudgeUpBase = 4100, kResetCtlBase = 4200 // + int(Ctl): the -, + and reset buttons of a slider
    };
    struct Binding { enum Kind { Slider, Check, Combo } kind; int id; HWND h; HWND label; };
    std::vector<Binding> bindings_;
    std::vector<HWND> side_;   // the strip panel's controls (children of the main window)
    std::vector<DeviceInfo> shownDevices_;   // the output list the two device pickers currently show
    HWND draggingSlider_ = nullptr;
    inline static HBRUSH pageBrush_ = nullptr; // the visual-style colour of a tab body, so pages blend in

    void makePageBrush() {
        if (pageBrush_) { DeleteObject(pageBrush_); pageBrush_ = nullptr; }
        HTHEME th = OpenThemeData(tab_, L"TAB");
        if (!th) return;
        HDC sdc = GetDC(hwnd_);
        HDC mem = CreateCompatibleDC(sdc);
        HBITMAP bm = CreateCompatibleBitmap(sdc, 40, 40);
        HGDIOBJ old = SelectObject(mem, bm);
        RECT r{0, 0, 40, 40};
        if (SUCCEEDED(DrawThemeBackground(th, mem, TABP_BODY, 0, &r, nullptr))) pageBrush_ = CreateSolidBrush(GetPixel(mem, 20, 20));
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        ReleaseDC(hwnd_, sdc);
        CloseThemeData(th);
    }

    int px(int v) const { return scaleDpi(v, dpi_); }

    HWND make(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(w), px(h), parent,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        if (parent == hwnd_) side_.push_back(c);   // controls on the main window itself are rebuilt with the layout
        return c;
    }
    void addLabel(HWND page, const std::wstring& text, int x, int y, int w) {
        make(page, L"STATIC", text.c_str(), SS_LEFT | SS_CENTERIMAGE, x, y, w, 22, -1);
    }
    // A titled frame; create it before the controls that sit inside it.
    void addGroup(HWND page, const wchar_t* title, int x, int y, int w, int h) {
        make(page, L"BUTTON", title, BS_GROUPBOX | WS_CLIPSIBLINGS, x, y, w, h, -1);
    }
    // Label + trackbar + value text for one numeric control; the range comes from ControlSpec. `name` replaces the
    // spec's label (the strips use short ones); the value text takes the right-hand 64 px.
    // Row: label | slider | - + reset | value. The three small buttons nudge one step down/up or restore the default.
    void addSlider(HWND page, Ctl c, int x, int y, int w, int labelW = 116, const wchar_t* name = nullptr) {
        const Spec& s = spec(c);
        constexpr int kValueW = 64, kBtnW = 24, kGap = 2;   // 2 px gaps survive DPI rounding
        constexpr int kBtnBlock = 3 * kBtnW + 2 * kGap;
        const int sliderW = w - labelW - 3 * kGap - kBtnBlock - kValueW;
        addLabel(page, name ? std::wstring(name) : widen(s.label), x, y, labelW);
        HWND tb = make(page, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, x + labelW + kGap, y,
                       sliderW, 24, kSliderBase + static_cast<int>(c));
        SendMessageW(tb, TBM_SETRANGE, TRUE, MAKELPARAM(0, sliderMax(c)));
        SendMessageW(tb, TBM_SETPAGESIZE, 0, std::max(1, sliderMax(c) / 10));
        addStepButtons(page, c, x + labelW + 2 * kGap + sliderW, y, kBtnW, kGap);
        HWND val = make(page, L"STATIC", L"", SS_RIGHT | SS_CENTERIMAGE, x + w - kValueW, y, kValueW, 22, -1);
        bindings_.push_back({Binding::Slider, static_cast<int>(c), tb, val});
    }
    void addStepButtons(HWND page, Ctl c, int x, int y, int bw, int gap) {
        const int i = static_cast<int>(c);
        make(page, L"BUTTON", L"−", BS_PUSHBUTTON, x, y, bw, 22, kNudgeDownBase + i);
        make(page, L"BUTTON", L"+", BS_PUSHBUTTON, x + bw + gap, y, bw, 22, kNudgeUpBase + i);
        make(page, L"BUTTON", L"↺", BS_PUSHBUTTON, x + 2 * (bw + gap), y, bw, 22, kResetCtlBase + i);
    }
    void addCheck(HWND page, Toggle t, const wchar_t* text, int x, int y, int w) {
        HWND b = make(page, L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, w, 22, kCheckBase + static_cast<int>(t));
        bindings_.push_back({Binding::Check, static_cast<int>(t), b, nullptr});
    }
    // items[i] shows items[i].first and carries items[i].second as its data value.
    static void fillCombo(HWND cb, const std::vector<std::pair<std::wstring, int>>& items) {
        SendMessageW(cb, CB_RESETCONTENT, 0, 0);
        for (const auto& it : items) {
            const LRESULT i = SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(it.first.c_str()));
            SendMessageW(cb, CB_SETITEMDATA, static_cast<WPARAM>(i), it.second);
        }
    }
    void addCombo(HWND page, int id, const std::vector<std::pair<std::wstring, int>>& items, int x, int y, int w) {
        HWND cb = make(page, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, x, y, w, 220, id);
        fillCombo(cb, items);
        bindings_.push_back({Binding::Combo, id, cb, nullptr});
    }
    static std::vector<std::pair<std::wstring, int>> deviceItems(const std::vector<DeviceInfo>& devs) {
        std::vector<std::pair<std::wstring, int>> outs;
        for (const auto& d : devs) outs.emplace_back(widen(d.name) + (d.isDefault ? L" (default)" : L""), d.idx);
        return outs;
    }
    static bool sameDevices(const std::vector<DeviceInfo>& a, const std::vector<DeviceInfo>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i].idx != b[i].idx || a[i].name != b[i].name || a[i].isDefault != b[i].isDefault) return false;
        return true;
    }
    // The router re-scans for plugged / unplugged outputs; follow its list without a restart. An open dropdown is
    // left alone (changing its items under the user's mouse is what makes it hard to pick) and is updated once closed.
    void syncDevices() {
        const auto now = rc_.devices();
        if (sameDevices(now, shownDevices_)) return;
        const HWND c1 = findBinding(Binding::Combo, kAux1Dev), c2 = findBinding(Binding::Combo, kAux2Dev);
        if (!c1 || !c2 || SendMessageW(c1, CB_GETDROPPEDSTATE, 0, 0) || SendMessageW(c2, CB_GETDROPPEDSTATE, 0, 0)) return;
        const auto items = deviceItems(now);
        fillCombo(c1, items);
        fillCombo(c2, items);
        shownDevices_ = now;
    }
    HWND addButton(HWND page, int id, const wchar_t* text, int x, int y, int w) {
        return make(page, L"BUTTON", text, BS_PUSHBUTTON | WS_TABSTOP, x, y, w, 26, id);
    }

    static bool isVertical(HWND tb) { return (GetWindowLongPtrW(tb, GWL_STYLE) & TBS_VERT) != 0; }

    // A tall trackbar with its value above and its name below (EQ bands).
    void addVerticalSlider(HWND page, Ctl c, int x, int y, int h) {
        const Spec& s = spec(c);
        HWND val = make(page, L"STATIC", L"", SS_CENTER, x, y, 58, 20, -1);
        HWND tb = make(page, TRACKBAR_CLASSW, L"", TBS_VERT | TBS_NOTICKS | WS_TABSTOP, x + 12, y + 22, 34, h - 48,
                       kSliderBase + static_cast<int>(c));
        SendMessageW(tb, TBM_SETRANGE, TRUE, MAKELPARAM(0, sliderMax(c)));
        SendMessageW(tb, TBM_SETPAGESIZE, 0, std::max(1, sliderMax(c) / 10));
        make(page, L"STATIC", widen(s.label).c_str(), SS_CENTER, x, y + h - 22, 58, 20, -1);
        addStepButtons(page, c, x, y + h + 2, 18, 2);
        bindings_.push_back({Binding::Slider, static_cast<int>(c), tb, val});
    }

    HWND findControl(Ctl c) const { return findBinding(Binding::Slider, static_cast<int>(c)); }
    HWND findControl(Toggle t) const { return findBinding(Binding::Check, static_cast<int>(t)); }
    HWND findBinding(Binding::Kind k, int id) const {
        for (const auto& b : bindings_) if (b.kind == k && b.id == id) return b.h;
        return nullptr;
    }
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
        bindings_.clear();
        draggingSlider_ = nullptr;
        for (HWND p : pages_) if (p) DestroyWindow(p);
        for (HWND c : side_) DestroyWindow(c);
        side_.clear();
        if (tab_) DestroyWindow(tab_);
        pages_.fill(nullptr);

        buildStripPanel();
        tab_ = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
                               px(kTabX), px(kBodyTop), px(kClientW - kTabX - kMargin), px(kClientH - kBodyTop - kMargin),
                               hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(tab_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        for (int i = 0; i < kTabCount; ++i) {
            TCITEMW item{};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<wchar_t*>(kTabNames[i]);
            SendMessageW(tab_, TCM_INSERTITEMW, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&item));
        }
        makePageBrush();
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
        buildWooferPage(pages_[1]);
        buildEqPage(pages_[2]);
        buildEffectsPage(pages_[3]);
        selectTab(std::clamp(sel, 0, kTabCount - 1));
        refresh();
    }

    // Page contents are added by the tasks that own them; each takes the page window and fills it.
    // Left panel, always visible: one box per output (device, gain, mute, solo) and the master box.
    // Coordinates are at 100 % scale on the main window; every box is kSideW wide with 12 px inside.
    void buildStripPanel() {
        const HWND m = hwnd_;
        const int gx = kMargin, ix = gx + 12, iw = kSideW - 24, labelW = 56;
        shownDevices_ = rc_.devices();
        const auto outs = deviceItems(shownDevices_);

        int gy = kBodyTop;
        addGroup(m, L"AUX 1 - Satellites", gx, gy, kSideW, 208);
        addLabel(m, L"Output", ix, gy + 26, labelW);
        addCombo(m, kAux1Dev, outs, ix + labelW + 2, gy + 26, iw - labelW - 2);
        addSlider(m, Ctl::Aux1Gain, ix, gy + 62, iw, labelW, L"Gain");
        addSlider(m, Ctl::Aux1Bass, ix, gy + 96, iw, labelW, L"Bass");
        addSlider(m, Ctl::Aux1Treble, ix, gy + 130, iw, labelW, L"Treble");
        addCheck(m, Toggle::Aux1Mute, L"Mute", ix, gy + 168, 80);
        addButton(m, kSolo1, L"Solo", ix + 90, gy + 166, 90);

        gy += 218;
        addGroup(m, L"AUX 2 - Woofer", gx, gy, kSideW, 140);
        addLabel(m, L"Output", ix, gy + 26, labelW);
        addCombo(m, kAux2Dev, outs, ix + labelW + 2, gy + 26, iw - labelW - 2);
        addSlider(m, Ctl::WooferGain, ix, gy + 62, iw, labelW, L"Gain");
        addCheck(m, Toggle::Aux2Mute, L"Mute", ix, gy + 102, 80);
        addButton(m, kSolo2, L"Solo", ix + 90, gy + 100, 90);

        gy += 150;
        addGroup(m, L"Master", gx, gy, kSideW, 104);
        addSlider(m, Ctl::MasterGain, ix, gy + 26, iw, labelW, L"Gain");
        addButton(m, kUnmute, L"Unmute all", ix, gy + 64, 130);
        addButton(m, kReset, L"Reset defaults", ix + 140, gy + 64, 150);
    }

    void buildRoutingPage(HWND p) {
        const int gx = 6, gw = 700, ix = gx + 12, iw = gw - 24;
        addGroup(p, L"Split", gx, 6, gw, 136);
        addLabel(p, L"Mode", ix, 32, 110);
        addCombo(p, kModeCombo, {{L"Dual split (AUX 1 highs, AUX 2 bass)", 0}, {L"Split stereo (L highs, R bass)", 1},
                                 {L"2.1 blend on AUX 1", 2}, {L"Solo woofer (bass only)", 3}, {L"Solo satellites (highs only)", 4}},
                 ix + 112, 32, iw - 112);
        addSlider(p, Ctl::Crossover, ix, 68, iw, 110);
        addLabel(p, L"Slope", ix, 102, 110);
        addCombo(p, kSlopeCombo, {{L"12 dB/oct", 2}, {L"24 dB/oct", 4}, {L"48 dB/oct", 8}}, ix + 112, 102, 160);

        addGroup(p, L"Options", gx, 152, gw, 118);
        addCheck(p, Toggle::Phase, L"Invert woofer phase", ix, 178, iw);
        addCheck(p, Toggle::SatHp, L"AUX 1 full range (no high-pass)", ix, 206, iw);
        addCheck(p, Toggle::TestTone, L"Test tone (50 Hz + 800 Hz)", ix, 234, iw);
    }
    void buildWooferPage(HWND p) {
        const int gx = 6, gw = 700, ix = gx + 12, iw = gw - 24;
        addGroup(p, L"Woofer voicing", gx, 6, gw, 202);
        addLabel(p, L"Woofer curve", ix, 32, 110);
        addCombo(p, kProfileCombo, {{L"Harman Cinema", 1}, {L"Punch Slam", 2}, {L"Deep Sub 808", 3}, {L"Studio Flat", 0}, {L"Custom", 4}},
                 ix + 112, 32, 220);
        addSlider(p, Ctl::WooferEqGain, ix, 68, iw, 110);
        addSlider(p, Ctl::WooferEqFreq, ix, 102, iw, 110);
        addSlider(p, Ctl::WooferEqQ, ix, 136, iw, 110);
        addSlider(p, Ctl::WooferKneeQ, ix, 170, iw, 110);

        addGroup(p, L"Punch and protection", gx, 218, gw, 132);
        addSlider(p, Ctl::BassBoost, ix, 244, iw, 110);
        addCheck(p, Toggle::AntiRumble, L"Anti-rumble high-pass on the woofer", ix, 278, iw);
        addSlider(p, Ctl::AntiRumbleFreq, ix, 308, iw, 110);
    }
    void buildEqPage(HWND p) {
        addCheck(p, Toggle::Eq, L"Equalizer enabled", 12, 10, 300);
        int x = 12;
        for (size_t i = 0; i < std::size(kEqPresets); ++i) {
            addButton(p, kEqPresetBase + static_cast<int>(i), kEqPresets[i].name, x, 40, 120);
            x += 126;
        }
        for (size_t b = 0; b < 10; ++b) addVerticalSlider(p, eqBand(b), 12 + static_cast<int>(b) * 66, 84, 330);
    }
    // Dynamic Bass, Compressor and Convolver side by side: each box carries its own enable checkbox.
    void buildEffectsPage(HWND p) {
        const int cx = 6, cw = 360, cix = cx + 12, ciw = cw - 24;   // left column: Compressor
        addGroup(p, L"Compressor", cx, 6, cw, 272);
        addCheck(p, Toggle::Comp, L"Compressor enabled", cix, 28, ciw);
        int y = 62;
        for (Ctl c : {Ctl::CompThreshold, Ctl::CompRatio, Ctl::CompAttack, Ctl::CompRelease, Ctl::CompMakeup}) {
            addSlider(p, c, cix, y, ciw, 76);
            y += 34;
        }
        for (size_t i = 0; i < kCompPresets.size(); ++i) {
            addButton(p, kCompPresetBase + static_cast<int>(i), widen(kCompPresets[i].name).c_str(),
                      cix + static_cast<int>(i) * 114, y + 6, 108);
        }

        const int rx = 376, rw = 326, rix = rx + 12, riw = rw - 24;   // right column: Dynamic Bass, Convolver
        addGroup(p, L"Dynamic Bass", rx, 6, rw, 168);
        addCheck(p, Toggle::DynBass, L"Dynamic Bass enabled", rix, 28, riw);
        addSlider(p, Ctl::DynBassFreq, rix, 62, riw, 64);
        addSlider(p, Ctl::DynBassIntensity, rix, 96, riw, 64);
        addButton(p, kDynQuick, L"Studio Punch (80 Hz + 45 %)", rix, 132, riw);

        addGroup(p, L"Convolver", rx, 184, rw, 132);
        addCheck(p, Toggle::Convolver, L"Convolver enabled", rix, 206, riw);
        addLabel(p, L"Room", rix, 240, 46);
        addCombo(p, kConvProfileCombo,
                 {{L"Neutral reference", 0}, {L"Warm studio room", 1}, {L"Cinema spatial space", 2}, {L"Subwoofer room match", 3}},
                 rix + 48, 240, riw - 48);
        addSlider(p, Ctl::ConvWetDry, rix, 274, riw, 64);
    }

    void selectTab(int i) {
        TabCtrl_SetCurSel(tab_, i);
        for (int k = 0; k < kTabCount; ++k) ShowWindow(pages_[static_cast<size_t>(k)], k == i ? SW_SHOW : SW_HIDE);
    }

    void refresh() {
        syncDevices();
        last_ = rc_.status();
        refreshControls(last_);
        RECT h{0, 0, px(kClientW), px(kHeaderH)};
        InvalidateRect(hwnd_, &h, FALSE);
    }
    // Copies engine state into the controls. Never calls the engine, so it cannot feed back; a slider that
    // is being dragged keeps the user's position.
    void refreshControls(const Snapshot& s) {
        // The Studio Flat curve bypasses the woofer EQ, so its sliders would move without changing the sound.
        for (Ctl c : {Ctl::WooferEqGain, Ctl::WooferEqFreq, Ctl::WooferEqQ}) {
            if (HWND tb = findControl(c)) {
                const BOOL want = s.wooferProfile != 0;
                if ((IsWindowEnabled(tb) != FALSE) != (want != FALSE)) {
                    EnableWindow(tb, want);
                    for (int base : {kNudgeDownBase, kNudgeUpBase, kResetCtlBase})
                        EnableWindow(GetDlgItem(GetParent(tb), base + static_cast<int>(c)), want);
                }
            }
        }
        for (const auto& b : bindings_) {
            switch (b.kind) {
                case Binding::Slider: {
                    const Ctl c = static_cast<Ctl>(b.id);
                    const float v = snapshotValue(s, c);
                    if (b.h != draggingSlider_) {
                        const int pos = isVertical(b.h) ? trackbarPosVertical(c, v) : sliderPos(c, v);
                        if (static_cast<int>(SendMessageW(b.h, TBM_GETPOS, 0, 0)) != pos) SendMessageW(b.h, TBM_SETPOS, TRUE, pos);
                        setText(b.label, widen(formatValue(c, v)));
                    }
                    break;
                }
                case Binding::Check: {
                    const bool on = snapshotToggle(s, static_cast<Toggle>(b.id));
                    if ((SendMessageW(b.h, BM_GETCHECK, 0, 0) == BST_CHECKED) != on)
                        SendMessageW(b.h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
                    break;
                }
                case Binding::Combo: {
                    // While the list is open the highlight is the user's; resetting it every 50 ms made picking hard.
                    if (SendMessageW(b.h, CB_GETDROPPEDSTATE, 0, 0)) break;
                    const int want = comboWanted(b.id, s);
                    if (want < 0) break;
                    const int n = static_cast<int>(SendMessageW(b.h, CB_GETCOUNT, 0, 0));
                    for (int i = 0; i < n; ++i) {
                        if (static_cast<int>(SendMessageW(b.h, CB_GETITEMDATA, static_cast<WPARAM>(i), 0)) == want) {
                            if (static_cast<int>(SendMessageW(b.h, CB_GETCURSEL, 0, 0)) != i) SendMessageW(b.h, CB_SETCURSEL, static_cast<WPARAM>(i), 0);
                            break;
                        }
                    }
                    break;
                }
            }
        }
    }
    static void setText(HWND h, const std::wstring& t) {
        wchar_t cur[64] = {};
        GetWindowTextW(h, cur, 64);
        if (t != cur) SetWindowTextW(h, t.c_str());
    }
    // The itemdata the combo should show for the current engine state (-1 = not engine-driven).
    int comboWanted(int id, const Snapshot& s) const {
        switch (id) {
            case kModeCombo: return s.routingMode;
            case kSlopeCombo: return s.wooferSlopeOrder;
            case kProfileCombo: return s.wooferProfile;
            case kConvProfileCombo: return s.convolverProfile;
            case kAux1Dev: return s.aux1Idx;
            case kAux2Dev: return s.aux2Idx;
            default: return -1;
        }
    }

    // ---- user input ----
    void onSlider(HWND tb, WPARAM w) {
        const int id = GetDlgCtrlID(tb) - kSliderBase;
        if (id < 0 || id >= static_cast<int>(Ctl::Count)) return;
        const Ctl c = static_cast<Ctl>(id);
        const WORD code = LOWORD(w);
        if (code == TB_THUMBTRACK) draggingSlider_ = tb;
        const int pos = static_cast<int>(SendMessageW(tb, TBM_GETPOS, 0, 0));
        const float v = isVertical(tb) ? valueFromTrackbarVertical(c, pos) : valueFromPos(c, pos);
        rc_.setValue(c, v);
        for (const auto& b : bindings_) if (b.h == tb) setText(b.label, widen(formatValue(c, v)));
        if (code == TB_ENDTRACK) draggingSlider_ = nullptr;
    }
    int comboData(int id) const {
        const HWND cb = findBinding(Binding::Combo, id);
        const LRESULT i = SendMessageW(cb, CB_GETCURSEL, 0, 0);
        return i < 0 ? -1 : static_cast<int>(SendMessageW(cb, CB_GETITEMDATA, static_cast<WPARAM>(i), 0));
    }
    void onCommand(WPARAM w, LPARAM l) {
        const int id = LOWORD(w), code = HIWORD(w);
        if (code == BN_CLICKED && id >= kNudgeDownBase && id < kResetCtlBase + static_cast<int>(Ctl::Count)) {
            const int base = id >= kResetCtlBase ? kResetCtlBase : (id >= kNudgeUpBase ? kNudgeUpBase : kNudgeDownBase);
            const int ci = id - base;
            if (ci >= 0 && ci < static_cast<int>(Ctl::Count)) {
                const Ctl c = static_cast<Ctl>(ci);
                if (base == kResetCtlBase) rc_.setValue(c, spec(c).def);
                else rc_.setValue(c, nudged(c, snapshotValue(rc_.status(), c), base == kNudgeUpBase ? +1 : -1));
                refresh();
            }
            return;
        }
        if (id >= kCheckBase && id < kCheckBase + static_cast<int>(Toggle::Count) && code == BN_CLICKED) {
            rc_.setToggle(static_cast<Toggle>(id - kCheckBase), SendMessageW(reinterpret_cast<HWND>(l), BM_GETCHECK, 0, 0) == BST_CHECKED);
            return;
        }
        if (code == CBN_SELCHANGE) {
            const int v = comboData(id);
            if (v < 0) return;
            switch (id) {
                case kModeCombo: rc_.setRoutingMode(v); break;
                case kSlopeCombo: rc_.setWooferSlope(v); break;
                case kProfileCombo: rc_.setWooferProfile(v); break;
                case kConvProfileCombo: rc_.setConvolverProfile(v); break;
                case kAux1Dev: case kAux2Dev: {
                    // The engine switches on its next tick; refresh() then shows the device it really chose.
                    const int a1 = comboData(kAux1Dev), a2 = comboData(kAux2Dev);
                    if (a1 > 0 && a2 > 0) rc_.selectDevices(a1, a2);
                    break;
                }
                default: break;
            }
            return;
        }
        if (code == BN_CLICKED) {
            switch (id) {
                case kSolo1: rc_.solo(1); break;
                case kSolo2: rc_.solo(2); break;
                case kUnmute: rc_.unmuteAll(); break;
                case kReset:
                    if (opt_.smoke || MessageBoxW(hwnd_, L"Reset every control to its default?", L"MaxxDSP",
                                                  MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        rc_.reset();
                    }
                    break;
                case kDynQuick:
                    rc_.setValue(Ctl::DynBassFreq, 80.0f);
                    rc_.setValue(Ctl::DynBassIntensity, 0.45f);
                    break;
                default:
                    if (id >= kCompPresetBase && id < kCompPresetBase + static_cast<int>(kCompPresets.size())) {
                        const CompPreset& p = kCompPresets[static_cast<size_t>(id - kCompPresetBase)];
                        rc_.setValue(Ctl::CompThreshold, p.threshold);
                        rc_.setValue(Ctl::CompRatio, p.ratio);
                        rc_.setValue(Ctl::CompAttack, p.attack);
                        rc_.setValue(Ctl::CompRelease, p.release);
                        rc_.setValue(Ctl::CompMakeup, p.makeup);
                    }
                    if (id >= kEqPresetBase && id < kEqPresetBase + static_cast<int>(std::size(kEqPresets)))
                        rc_.loadEqPreset(kEqPresets[id - kEqPresetBase].id);
                    break;
            }
        }
    }

    // ---- --ui-smoke: drives every control through real window messages and checks the engine's answer ----
    int smokeChecks_ = 0;
    int endSessionCalls_ = 0;
    std::vector<std::string> smokeFails_;
    std::vector<std::pair<int, int>> smokeTouched_; // (Binding::Kind, id) of every binding exercised

    void expect(bool ok, const std::string& what) {
        ++smokeChecks_;
        if (!ok) smokeFails_.push_back(what);
    }
    void touch(Binding::Kind k, int id) { smokeTouched_.emplace_back(static_cast<int>(k), id); }
    // Lets the window's own timer (and so the engine tick) run for ms milliseconds.
    void pump(int ms) {
        const DWORD end = GetTickCount() + static_cast<DWORD>(ms);
        while (IsWindow(hwnd_) && static_cast<int>(end - GetTickCount()) > 0) {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
    }
    void smokeSetSlider(Ctl c, int pos) {
        HWND tb = findControl(c);
        if (!tb) return;
        SendMessageW(tb, TBM_SETPOS, TRUE, isVertical(tb) ? sliderMax(c) - pos : pos);
        SendMessageW(hwnd_, WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 0), reinterpret_cast<LPARAM>(tb));
        touch(Binding::Slider, static_cast<int>(c));
    }
    bool smokeSelectCombo(int id, int data) {
        HWND cb = findBinding(Binding::Combo, id);
        if (!cb) return false;
        const int n = static_cast<int>(SendMessageW(cb, CB_GETCOUNT, 0, 0));
        for (int i = 0; i < n; ++i) {
            if (static_cast<int>(SendMessageW(cb, CB_GETITEMDATA, static_cast<WPARAM>(i), 0)) == data) {
                SendMessageW(cb, CB_SETCURSEL, static_cast<WPARAM>(i), 0);
                SendMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), reinterpret_cast<LPARAM>(cb));
                touch(Binding::Combo, id);
                return true;
            }
        }
        return false;
    }
    bool smokeClick(int id) {
        HWND b = GetDlgItem(hwnd_, id);   // the strip panel lives on the main window
        for (HWND p : pages_) if (!b) b = GetDlgItem(p, id);
        if (!b) return false;
        SendMessageW(b, BM_CLICK, 0, 0);
        return true;
    }
    Snapshot snap() { return rc_.status(); }
    bool closeTo(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

    // Every child of every page must lie inside its page, and its text must fit its box.
    void smokeLayout(int dpi) {
        applyDpi(dpi);
        const std::string tag = "@" + std::to_string(dpi) + "dpi ";
        // The intended client size, not the real one: Windows caps a window at the screen size, and a 192 % window
        // is taller than a 1080p screen.
        const RECT cr{0, 0, px(kClientW), px(kClientH)};
        HDC dc = GetDC(hwnd_);
        HGDIOBJ oldFont = SelectObject(dc, font_);
        // Every child of `parent` must lie inside `pr`, its text must fit its box, and no two boxes of one
        // parent may overlap (group frames are the one allowed container).
        auto checkChildren = [&](HWND parent, const RECT& pr, const std::string& where) {
            std::vector<std::pair<RECT, std::string>> boxes;
            for (HWND c = GetWindow(parent, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
                if (c == tab_ || std::find(pages_.begin(), pages_.end(), c) != pages_.end()) continue;
                RECT r;
                GetWindowRect(c, &r);
                MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&r), 2);
                wchar_t cls[32] = {}, txt[160] = {};
                GetClassNameW(c, cls, 32);
                GetWindowTextW(c, txt, 160);
                const std::string name = tag + where + " control id " + std::to_string(GetDlgCtrlID(c));
                expect(r.left >= 0 && r.top >= 0 && r.right <= pr.right && r.bottom <= pr.bottom, name + " is clipped by its parent");
                const std::wstring k = cls;
                const LONG style = static_cast<LONG>(GetWindowLongPtrW(c, GWL_STYLE)) & BS_TYPEMASK;
                const bool group = k == L"Button" && style == BS_GROUPBOX;
                const bool combo = k == L"ComboBox";
                if (!group && !combo) boxes.emplace_back(r, name + " '" + widenBack(txt) + "'");
                const int len = static_cast<int>(wcslen(txt));
                if (len == 0 || (k != L"Static" && k != L"Button")) continue;
                SIZE sz{};
                GetTextExtentPoint32W(dc, txt, len, &sz);
                const bool box = k == L"Button" && (style == BS_AUTOCHECKBOX || style == BS_CHECKBOX);
                const int pad = k == L"Static" ? 0 : (box ? px(22) : (len <= 2 ? px(6) : px(16)));   // 1-2 glyph buttons: - + reset
                expect(sz.cx + pad <= r.right - r.left, name + " text '" + std::string(widenBack(txt)) + "' does not fit");
            }
            for (size_t a = 0; a < boxes.size(); ++a)
                for (size_t b = a + 1; b < boxes.size(); ++b) {
                    RECT x;
                    expect(!IntersectRect(&x, &boxes[a].first, &boxes[b].first), boxes[a].second + " overlaps " + boxes[b].second);
                }
        };
        checkChildren(hwnd_, cr, "strip panel");
        for (int pi = 0; pi < kTabCount; ++pi) {
            const HWND page = pages_[static_cast<size_t>(pi)];
            RECT pr;
            GetClientRect(page, &pr);
            RECT pw;
            GetWindowRect(page, &pw);
            MapWindowPoints(nullptr, hwnd_, reinterpret_cast<POINT*>(&pw), 2);
            expect(pw.left >= 0 && pw.top >= 0 && pw.right <= cr.right && pw.bottom <= cr.bottom, tag + "page " + std::to_string(pi) + " outside window");
            checkChildren(page, pr, "tab " + std::to_string(pi));
        }
        SelectObject(dc, oldFont);
        ReleaseDC(hwnd_, dc);
    }
    static std::string widenBack(const wchar_t* w) {
        char b[200] = {};
        WideCharToMultiByte(CP_UTF8, 0, w, -1, b, 199, nullptr, nullptr);
        return b;
    }

    void runSmoke() {
        refresh();
        const int startDpi = currentDpi();

        // 1. every slider: move it to a position that is not the default, see the engine follow
        for (int i = 0; i < static_cast<int>(Ctl::Count); ++i) {
            const Ctl c = static_cast<Ctl>(i);
            const Spec& s = spec(c);
            int pos = sliderMax(c) / 4;
            if (pos == sliderPos(c, s.def)) pos = sliderMax(c) * 3 / 4;
            if (!findControl(c)) { expect(false, std::string("no slider for ") + s.label); continue; }
            smokeSetSlider(c, pos);
            const float want = valueFromPos(c, pos);
            expect(closeTo(snapshotValue(snap(), c), want, s.step), std::string("slider ") + s.label + " did not reach the engine");
        }
        // 2. every checkbox: click on, then back
        for (int i = 0; i < static_cast<int>(Toggle::Count); ++i) {
            const Toggle t = static_cast<Toggle>(i);
            HWND cb = findControl(t);
            if (!cb) { expect(false, "no checkbox for toggle " + std::to_string(i)); continue; }
            refresh();
            const bool before = snapshotToggle(snap(), t);
            SendMessageW(cb, BM_CLICK, 0, 0);
            expect(snapshotToggle(snap(), t) == !before, "checkbox " + std::to_string(i) + " did not flip the engine");
            SendMessageW(cb, BM_CLICK, 0, 0);
            expect(snapshotToggle(snap(), t) == before, "checkbox " + std::to_string(i) + " did not flip back");
            touch(Binding::Check, i);
        }
        // 2b. every slider's -, + and reset buttons
        for (int i = 0; i < static_cast<int>(Ctl::Count); ++i) {
            const Ctl c = static_cast<Ctl>(i);
            const Spec& s = spec(c);
            const std::string nm = s.label;
            smokeSetSlider(c, sliderMax(c) / 2);
            const float v0 = snapshotValue(snap(), c);
            expect(smokeClick(kNudgeUpBase + i), "no + button for " + nm);
            expect(closeTo(snapshotValue(snap(), c), nudged(c, v0, +1), s.step * 0.01f + 1e-5f), "+ did not raise " + nm + " by one step");
            expect(smokeClick(kNudgeDownBase + i), "no - button for " + nm);
            expect(closeTo(snapshotValue(snap(), c), v0, s.step * 0.01f + 1e-5f), "- did not lower " + nm + " by one step");
            expect(smokeClick(kResetCtlBase + i), "no reset button for " + nm);
            expect(closeTo(snapshotValue(snap(), c), clampValue(c, s.def), s.step * 0.5f), "reset did not restore the default of " + nm);
        }
        // An open dropdown keeps the user's highlight: the 50 ms refresh used to snap it back to the engine's value.
        {
            HWND cb = findBinding(Binding::Combo, kModeCombo);
            refresh();
            const int engineSel = static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0));
            const int other = engineSel == 3 ? 2 : 3;
            SendMessageW(cb, CB_SHOWDROPDOWN, TRUE, 0);
            SendMessageW(cb, CB_SETCURSEL, static_cast<WPARAM>(other), 0);
            pump(300);
            expect(static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0)) == other, "an open dropdown lost the user's highlight to the periodic refresh");
            SendMessageW(cb, CB_SHOWDROPDOWN, FALSE, 0);
            pump(200);
            expect(static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0)) == engineSel, "a closed dropdown did not return to the engine's value");
        }
        // 3. combos and buttons
        for (int m = 0; m < 5; ++m) {
            expect(smokeSelectCombo(kModeCombo, m) && snap().routingMode == m, "routing mode " + std::to_string(m));
        }
        for (int o : {2, 4, 8}) expect(smokeSelectCombo(kSlopeCombo, o) && snap().wooferSlopeOrder == o, "slope " + std::to_string(o));
        for (int p : {1, 2, 3, 0, 4}) expect(smokeSelectCombo(kProfileCombo, p) && snap().wooferProfile == p, "woofer curve " + std::to_string(p));
        // Studio Flat bypasses the woofer EQ, so its three sliders must not pretend to work.
        for (int p : {0, 1}) {
            smokeSelectCombo(kProfileCombo, p);
            refresh();
            for (Ctl c : {Ctl::WooferEqGain, Ctl::WooferEqFreq, Ctl::WooferEqQ})
                expect((IsWindowEnabled(findControl(c)) != FALSE) == (p != 0), std::string("woofer EQ slider ") + spec(c).label + " enabled state with curve " + std::to_string(p));
        }
        // Logoff / shutdown: the window must save and restore through the hook, and only when the session really ends.
        {
            const int before = endSessionCalls_;
            SendMessageW(hwnd_, WM_ENDSESSION, FALSE, 0);
            expect(endSessionCalls_ == before, "WM_ENDSESSION(FALSE) must not run the end-of-session hook");
            expect(SendMessageW(hwnd_, WM_QUERYENDSESSION, 0, 0) != 0, "WM_QUERYENDSESSION must allow the session to end");
            SendMessageW(hwnd_, WM_ENDSESSION, TRUE, ENDSESSION_LOGOFF);
            expect(endSessionCalls_ == before + 1, "WM_ENDSESSION(TRUE) did not run the end-of-session hook");
        }
        smokeSelectCombo(kProfileCombo, 3);
        expect(closeTo(snapshotValue(snap(), Ctl::WooferEqFreq), 42.0f, 0.5f), "Deep Sub curve did not load its EQ");
        for (int p = 0; p < 4; ++p) expect(smokeSelectCombo(kConvProfileCombo, p) && snap().convolverProfile == p, "convolver profile " + std::to_string(p));

        expect(smokeClick(kEqPresetBase + 4), "Electronic Club button");
        expect(closeTo(snapshotValue(snap(), Ctl::EqBand0), 6.0f, 0.01f), "Electronic Club preset did not reach the EQ");
        expect(smokeClick(kEqPresetBase), "Flat button");
        expect(closeTo(snapshotValue(snap(), Ctl::EqBand0), 0.0f, 0.01f), "Flat preset did not clear the EQ");
        for (size_t i = 0; i < kCompPresets.size(); ++i) {
            const CompPreset& p = kCompPresets[i];
            expect(smokeClick(kCompPresetBase + static_cast<int>(i)), std::string("compressor preset button ") + p.name);
            const Snapshot s = snap();
            expect(closeTo(snapshotValue(s, Ctl::CompThreshold), p.threshold, 0.01f) && closeTo(snapshotValue(s, Ctl::CompRatio), p.ratio, 0.01f) &&
                       closeTo(snapshotValue(s, Ctl::CompAttack), p.attack, 0.01f) && closeTo(snapshotValue(s, Ctl::CompRelease), p.release, 0.01f) &&
                       closeTo(snapshotValue(s, Ctl::CompMakeup), p.makeup, 0.01f),
                   std::string("compressor preset ") + p.name);
        }
        expect(smokeClick(kDynQuick), "Studio Punch button");
        expect(closeTo(snapshotValue(snap(), Ctl::DynBassFreq), 80.0f, 0.5f) && closeTo(snapshotValue(snap(), Ctl::DynBassIntensity), 0.45f, 0.01f), "Studio Punch values");

        expect(smokeClick(kSolo1), "Solo AUX 1 button");
        expect(!snapshotToggle(snap(), Toggle::Aux1Mute) && snapshotToggle(snap(), Toggle::Aux2Mute), "Solo AUX 1");
        expect(smokeClick(kSolo2), "Solo AUX 2 button");
        expect(snapshotToggle(snap(), Toggle::Aux1Mute) && !snapshotToggle(snap(), Toggle::Aux2Mute), "Solo AUX 2");
        expect(smokeClick(kUnmute), "Unmute button");
        expect(!snapshotToggle(snap(), Toggle::Aux1Mute) && !snapshotToggle(snap(), Toggle::Aux2Mute), "Unmute all");

        smokeSetSlider(Ctl::Crossover, sliderMax(Ctl::Crossover) / 2);
        expect(smokeClick(kReset), "Reset button");
        {
            const Snapshot s = snap();
            expect(closeTo(snapshotValue(s, Ctl::Crossover), 100.0f, 0.5f) && closeTo(snapshotValue(s, Ctl::WooferEqGain), 6.0f, 0.5f) &&
                       closeTo(snapshotValue(s, Ctl::Aux1Gain), 0.0f, 0.5f) && closeTo(snapshotValue(s, Ctl::CompThreshold), spec(Ctl::CompThreshold).def, 0.5f) &&
                       s.wooferSlopeOrder == 4 && s.wooferProfile == 1,
                   "Reset defaults did not restore the defaults");
        }
        // device pickers: choosing a device for both outputs reaches the engine on its next tick
        const auto devs = rc_.devices();
        if (!devs.empty()) {
            const int d = devs.front().idx;
            expect(smokeSelectCombo(kAux1Dev, d) && smokeSelectCombo(kAux2Dev, d), "device combos hold the device");
            pump(1500);
            expect(snap().aux1Idx == d && snap().aux2Idx == d, "device selection did not reach the engine");
        }
        // hot-plug: a device the router discovers shows up in both pickers without a restart, and goes again
        {
            const auto before = rc_.devices();
            auto more = before;
            more.push_back({static_cast<int>(before.size()) + 1, "Smoke USB DAC", false});
            rc_.setDevices(more);
            pump(200);
            const size_t want = more.size();
            expect(static_cast<size_t>(SendMessageW(findBinding(Binding::Combo, kAux1Dev), CB_GETCOUNT, 0, 0)) == want, "a plugged-in device is missing from the AUX 1 list");
            expect(static_cast<size_t>(SendMessageW(findBinding(Binding::Combo, kAux2Dev), CB_GETCOUNT, 0, 0)) == want, "a plugged-in device is missing from the AUX 2 list");
            rc_.setDevices(before);
            pump(200);
            expect(static_cast<size_t>(SendMessageW(findBinding(Binding::Combo, kAux1Dev), CB_GETCOUNT, 0, 0)) == before.size(), "an unplugged device stayed in the AUX 1 list");
        }
        // every control the window built was exercised by the steps above
        for (const auto& b : bindings_) {
            const bool hit = std::find(smokeTouched_.begin(), smokeTouched_.end(), std::make_pair(static_cast<int>(b.kind), b.id)) != smokeTouched_.end();
            expect(hit || (devs.empty() && (b.id == kAux1Dev || b.id == kAux2Dev)), "dead control: binding kind " + std::to_string(static_cast<int>(b.kind)) + " id " + std::to_string(b.id));
        }
        // 4. nothing is clipped at the common Windows scale factors
        for (int dpi : {96, 120, 144, 192}) smokeLayout(dpi);
        applyDpi(startDpi);

        if (smokeFails_.empty()) {
            std::printf("SMOKE OK: %d checks\n", smokeChecks_);
        } else {
            for (const auto& f : smokeFails_) std::printf("SMOKE FAIL: %s\n", f.c_str());
            std::printf("SMOKE FAIL: %zu of %d checks failed\n", smokeFails_.size(), smokeChecks_);
            exitCode_ = 1;
        }
        std::fflush(stdout);
    }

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
            drawMeter(mem, x, px(8), slotW - px(14), px(18), meters[i].name, meters[i].db);
        }
        // Compressor gain reduction as text (0 dB = no reduction).
        const int x = px(kMargin) + 3 * slotW;
        wchar_t buf[48];
        std::swprintf(buf, 48, L"Comp GR  %.1f dB", static_cast<double>(std::min(0.0f, last_.meterCompGr)));
        RECT tr{x, px(8), x + slotW, px(26)};
        DrawTextW(mem, buf, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        // Which input the router listens to: our virtual device (green dot) or just whatever Windows is playing.
        const bool drv = last_.driverInstalled;
        HBRUSH dot = CreateSolidBrush(drv ? RGB(60, 180, 90) : RGB(220, 160, 30));
        HGDIOBJ oldBrush = SelectObject(mem, dot);
        HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
        Ellipse(mem, px(kMargin), px(33), px(kMargin) + px(10), px(43));
        SelectObject(mem, oldPen);
        SelectObject(mem, oldBrush);
        DeleteObject(dot);
        RECT dr{px(kMargin + 18), px(30), px(kClientW - kMargin), px(48)};
        DrawTextW(mem, drv ? L"Driver: installed"
                           : L"Driver: not installed - capturing the Windows default device",
                  -1, &dr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        // A hairline under the header separates it from the panels.
        RECT line{0, hr.bottom - 1, hr.right, hr.bottom};
        FillRect(mem, &line, GetSysColorBrush(COLOR_3DSHADOW));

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
                return reinterpret_cast<LRESULT>(pageBrush_ ? pageBrush_ : GetSysColorBrush(COLOR_WINDOW));
            case WM_ERASEBKGND: {
                RECT r;
                GetClientRect(h, &r);
                FillRect(reinterpret_cast<HDC>(w), &r, pageBrush_ ? pageBrush_ : GetSysColorBrush(COLOR_WINDOW));
                return 1;
            }
            default: return DefWindowProcW(h, m, w, l);
        }
    }

    LRESULT onMessage(HWND h, UINT m, WPARAM w, LPARAM l) {
        switch (m) {
            case kSmokeMsg:
                runSmoke();
                if (IsWindow(h)) PostMessageW(h, WM_CLOSE, 0, 0);
                return 0;
            case WM_TIMER:
                if (w == kTimerId) {
                    if (tick_ && !tick_()) { PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
                    refresh();
                }
                return 0;
            case WM_ERASEBKGND: {
                // The strip panel sits straight on the main window, so clear everything below the header.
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
            case WM_HSCROLL: case WM_VSCROLL:
                onSlider(reinterpret_cast<HWND>(l), w);
                return 0;
            case WM_COMMAND:
                onCommand(w, l);
                return 0;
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
            case WM_QUERYENDSESSION:
                return TRUE;
            case WM_ENDSESSION:
                if (w) {
                    ++endSessionCalls_;
                    if (opt_.onEndSession) opt_.onEndSession();
                }
                return 0;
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
