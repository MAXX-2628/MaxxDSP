#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>

#include <algorithm>
using std::min;   // GDI+ headers call min/max unqualified
using std::max;
#include <gdiplus.h>

#include "ControlWindow.hpp"
#include "Spectrum.hpp"
#include "UiKit.hpp"
#include "DropDown.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace maxxdsp::tools {

namespace {

using namespace ui;

constexpr wchar_t kMainClass[] = L"MaxxDspControlWindow";
constexpr wchar_t kPageClass[] = L"MaxxDspControlPage";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 33;   // ~30 frames a second for the spectrum
constexpr UINT kSmokeMsg = WM_APP + 1;
constexpr UINT kShotMsg = WM_APP + 2;
// Layout (client area at 100% scale): a dashboard on top (header row with the meters, then the spectrum),
// an always-visible strip panel on the left (AUX 1, AUX 2, Master) and four tabs on the right.
constexpr int kClientW = 1100;
constexpr int kClientH = 672;
constexpr int kHeaderH = 44;      // logo, meters, driver chip
constexpr int kVizY = 48, kVizH = 124;
constexpr int kBodyTop = 184;
constexpr int kTabStripH = 34;
constexpr int kMargin = 12;
constexpr int kSideW = 340;
constexpr int kTabX = kMargin + kSideW + kMargin;
constexpr int kPageY = kBodyTop + kTabStripH + 8;
constexpr int kTabsId = 5000;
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
        Gdiplus::GdiplusStartupInput gin;
        if (Gdiplus::GdiplusStartup(&gdip_, &gin, nullptr) != Gdiplus::Ok) return 1;
        registerClasses();
        registerKit(GetModuleHandleW(nullptr));
        registerDrop(GetModuleHandleW(nullptr));

        hwnd_ = CreateWindowExW(0, kMainClass, L"MaxxDSP",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr,
                                GetModuleHandleW(nullptr), this);
        if (!hwnd_) { Gdiplus::GdiplusShutdown(gdip_); return 1; }
        // Dark title bar (Windows 10 2004+ / 11); older Windows ignores these and keeps its light one.
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof dark);
        const COLORREF capCol = kBg, capText = kText;
        DwmSetWindowAttribute(hwnd_, 35, &capCol, sizeof capCol);
        DwmSetWindowAttribute(hwnd_, 36, &capText, sizeof capText);
        applyDpi(currentDpi());
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        SetTimer(hwnd_, kTimerId, kTimerMs, nullptr);
        if (opt_.smoke) PostMessageW(hwnd_, kSmokeMsg, 0, 0);
        if (!opt_.shotPath.empty()) PostMessageW(hwnd_, kShotMsg, 0, 0);

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwnd_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        FrameClock::get().shutdown();
        Gdiplus::GdiplusShutdown(gdip_);
        return exitCode_;
    }

private:
    ULONG_PTR gdip_ = 0;
    SpectrumAnalyzer analyzer_;
    std::vector<float> inBuf_ = std::vector<float>(kFftSize);
    // A rounded panel drawn behind the controls of one parent window (the main window or a tab page).
    struct Card { HWND parent; RECT r; std::wstring title; bool violet; };
    std::vector<Card> cards_;
    HWND hover_ = nullptr;   // the owner-drawn button under the mouse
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
        kClickTest = 3110, kMeasure,
        kEqPresetBase = 3200, // + index into kEqPresets
        kCompPresetBase = 3300, // + index into kCompPresets
        kNudgeDownBase = 4000, kNudgeUpBase = 4100, kResetCtlBase = 4200 // + int(Ctl): the -, + and reset buttons of a slider
    };
    struct Binding { enum Kind { Slider, Check, Combo } kind; int id; HWND h; HWND label; };
    std::vector<Binding> bindings_;
    std::vector<HWND> side_;   // the strip panel's controls (children of the main window)
    std::vector<DeviceInfo> shownDevices_;   // the output list the two device pickers currently show
    HWND draggingSlider_ = nullptr;
    HWND delayNote_ = nullptr;           // the result line under the output-timing controls
    std::wstring delayNoteShown_;
    inline static HBRUSH bgBrush_ = nullptr, cardBrush_ = nullptr;   // flat window / panel colours, shared by every control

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
    // A titled panel behind the controls placed inside it (drawn by the parent window; not a control).
    // `violet` tints the title marker for the woofer side of the signal path.
    void addGroup(HWND page, const wchar_t* title, int x, int y, int w, int h, bool violet = false) {
        cards_.push_back({page, RECT{px(x), px(y), px(x + w), px(y + h)}, title, violet});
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
        SetWindowSubclass(tb, sliderSubProc, 1, 0);
        SendMessageW(tb, TBM_SETRANGE, TRUE, MAKELPARAM(0, sliderMax(c)));
        SendMessageW(tb, TBM_SETPAGESIZE, 0, std::max(1, sliderMax(c) / 10));
        addStepButtons(page, c, x + labelW + 2 * kGap + sliderW, y, kBtnW, kGap);
        HWND val = make(page, L"STATIC", L"", SS_RIGHT | SS_CENTERIMAGE, x + w - kValueW, y, kValueW, 22, -1);
        bindings_.push_back({Binding::Slider, static_cast<int>(c), tb, val});
    }
    void addStepButtons(HWND page, Ctl c, int x, int y, int bw, int gap) {
        const int i = static_cast<int>(c);
        make(page, L"BUTTON", L"−", BS_OWNERDRAW, x, y, bw, 22, kNudgeDownBase + i);
        make(page, L"BUTTON", L"+", BS_OWNERDRAW, x + bw + gap, y, bw, 22, kNudgeUpBase + i);
        make(page, L"BUTTON", L"↺", BS_OWNERDRAW, x + 2 * (bw + gap), y, bw, 22, kResetCtlBase + i);
    }
    void addCheck(HWND page, Toggle t, const wchar_t* text, int x, int y, int w) {
        HWND b = make(page, kToggleClass, text, WS_TABSTOP, x, y, w, 24, kCheckBase + static_cast<int>(t));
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
        HWND cb = make(page, kDropClass, L"", WS_TABSTOP, x, y, w, kDropFaceH, id);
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
        return make(page, L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, x, y, w, 28, id);
    }

    static bool isVertical(HWND tb) { return (GetWindowLongPtrW(tb, GWL_STYLE) & TBS_VERT) != 0; }

    // A tall trackbar with its value above and its name below (EQ bands).
    void addVerticalSlider(HWND page, Ctl c, int x, int y, int h) {
        const Spec& s = spec(c);
        HWND val = make(page, L"STATIC", L"", SS_CENTER, x, y, 58, 20, -1);
        HWND tb = make(page, TRACKBAR_CLASSW, L"", TBS_VERT | TBS_NOTICKS | WS_TABSTOP, x + 12, y + 22, 34, h - 48,
                       kSliderBase + static_cast<int>(c));
        SetWindowSubclass(tb, sliderSubProc, 1, 0);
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
        wc.hbrBackground = nullptr;   // painted in WM_ERASEBKGND
        wc.hIcon = static_cast<HICON>(LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
        wc.hIconSm = static_cast<HICON>(LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        wc.lpszClassName = kMainClass;
        RegisterClassExW(&wc);
        WNDCLASSEXW pc{sizeof pc};
        pc.lpfnWndProc = &Win::pageProc;
        pc.hInstance = hi;
        pc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        pc.hbrBackground = nullptr;
        pc.lpszClassName = kPageClass;
        RegisterClassExW(&pc);
    }

    // (Re)builds fonts, window size and every child control for the given DPI.
    void applyDpi(int dpi) {
        dpi_ = std::max(96, dpi);
        g_dpi = dpi_;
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
        cards_.clear();
        draggingSlider_ = nullptr;
        hover_ = nullptr;
        for (HWND p : pages_) if (p) DestroyWindow(p);
        for (HWND c : side_) DestroyWindow(c);
        side_.clear();
        if (tab_) DestroyWindow(tab_);
        pages_.fill(nullptr);
        if (!bgBrush_) { bgBrush_ = CreateSolidBrush(kBg); cardBrush_ = CreateSolidBrush(kCard); }

        buildStripPanel();
        const std::vector<std::wstring> names(std::begin(kTabNames), std::end(kTabNames));
        tab_ = CreateWindowExW(0, kTabsClass, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(kTabX), px(kBodyTop),
                               px(2 * kTabPad + kTabCount * kTabPillW + 2), px(kTabStripH), hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTabsId)), GetModuleHandleW(nullptr),
                               const_cast<std::vector<std::wstring>*>(&names));
        for (int i = 0; i < kTabCount; ++i) {
            pages_[static_cast<size_t>(i)] = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"", WS_CHILD | WS_CLIPCHILDREN,
                                           px(kTabX), px(kPageY), px(kClientW - kTabX - kMargin), px(kClientH - kPageY - kMargin),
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
        addLabel(m, L"Output", ix, gy + 26, 48);
        addCombo(m, kAux1Dev, outs, ix + 50, gy + 26, iw - 50);
        addSlider(m, Ctl::Aux1Gain, ix, gy + 62, iw, labelW, L"Gain");
        addSlider(m, Ctl::Aux1Bass, ix, gy + 96, iw, labelW, L"Bass");
        addSlider(m, Ctl::Aux1Treble, ix, gy + 130, iw, labelW, L"Treble");
        addCheck(m, Toggle::Aux1Mute, L"Mute", ix, gy + 168, 80);
        addButton(m, kSolo1, L"Solo", ix + 90, gy + 166, 90);

        gy += 218;
        addGroup(m, L"AUX 2 - Woofer", gx, gy, kSideW, 140, true);
        addLabel(m, L"Output", ix, gy + 26, 48);
        addCombo(m, kAux2Dev, outs, ix + 50, gy + 26, iw - 50);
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

        // Each output is its own device with its own delay; this lines them up in time (voices smear when they are not).
        addGroup(p, L"Output timing", gx, 280, gw, 140);
        addSlider(p, Ctl::Aux1Delay, ix, 306, iw, 110);
        addSlider(p, Ctl::Aux2Delay, ix, 340, iw, 110);
        addButton(p, kClickTest, L"Test click", ix, 376, 130);
        addButton(p, kMeasure, L"Measure", ix + 140, 376, 130);
        delayNote_ = make(p, L"STATIC", L"", SS_LEFT, ix + 282, 372, iw - 282, 38, -1);   // two lines of result text
    }
    void buildWooferPage(HWND p) {
        const int gx = 6, gw = 700, ix = gx + 12, iw = gw - 24;
        addGroup(p, L"Woofer voicing", gx, 6, gw, 202, true);
        addLabel(p, L"Woofer curve", ix, 32, 110);
        addCombo(p, kProfileCombo, {{L"Harman Cinema", 1}, {L"Punch Slam", 2}, {L"Deep Sub 808", 3}, {L"Studio Flat", 0}, {L"Custom", 4}},
                 ix + 112, 32, 220);
        addSlider(p, Ctl::WooferEqGain, ix, 68, iw, 110);
        addSlider(p, Ctl::WooferEqFreq, ix, 102, iw, 110);
        addSlider(p, Ctl::WooferEqQ, ix, 136, iw, 110);
        addSlider(p, Ctl::WooferKneeQ, ix, 170, iw, 110);

        addGroup(p, L"Punch and protection", gx, 218, gw, 132, true);
        addSlider(p, Ctl::BassBoost, ix, 244, iw, 110);
        addCheck(p, Toggle::AntiRumble, L"Anti-rumble high-pass on the woofer", ix, 278, iw);
        addSlider(p, Ctl::AntiRumbleFreq, ix, 308, iw, 110);
    }
    void buildEqPage(HWND p) {
        addGroup(p, L"Equalizer - 10 band", 6, 6, 700, 424);
        addCheck(p, Toggle::Eq, L"Equalizer enabled", 18, 32, 300);
        int x = 18;
        for (size_t i = 0; i < std::size(kEqPresets); ++i) {
            addButton(p, kEqPresetBase + static_cast<int>(i), kEqPresets[i].name, x, 66, 120);
            x += 126;
        }
        for (size_t b = 0; b < 10; ++b) addVerticalSlider(p, eqBand(b), 18 + static_cast<int>(b) * 66, 108, 288);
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
        invalidateDashboard();
    }
    void invalidateDashboard() {
        const RECT h{0, 0, px(kClientW), px(kBodyTop - 4)};
        InvalidateRect(hwnd_, &h, FALSE);
    }
    // One frame of the spectrum: read the newest input, analyse, repaint the dashboard.
    void updateSpectrum() {
        rc_.recentInput(inBuf_.data(), kFftSize);
        analyzer_.setSampleRate(last_.sampleRate);
        analyzer_.process(inBuf_.data());
        invalidateDashboard();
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
        // Output timing: the click button says what it will do, Measure waits for a running measurement, and the
        // result line follows the engine (kept in delayNoteShown_: it is longer than setText compares).
        if (HWND b = GetDlgItem(pages_[0], kClickTest)) setText(b, s.delay.clickTestOn ? L"Stop click" : L"Test click");
        if (HWND b = GetDlgItem(pages_[0], kMeasure)) {
            const BOOL want = !s.delay.measuring;
            if ((IsWindowEnabled(b) != FALSE) != (want != FALSE)) EnableWindow(b, want);
        }
        if (delayNote_) {
            const std::wstring note = widen(s.delay.message);
            if (note != delayNoteShown_) { delayNoteShown_ = note; SetWindowTextW(delayNote_, note.c_str()); }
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
                case kClickTest: rc_.setClickTest(!rc_.status().delay.clickTestOn); refresh(); break;
                case kMeasure: rc_.startMeasure(); refresh(); break;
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
    // Pixels of a control as they are on screen now, against a fresh paint of it; returns how many differ.
    static int sliderPixelsDiffer(HWND tb) {
        RECT rc;
        GetClientRect(tb, &rc);
        HDC dc = GetDC(tb);
        auto grab = [&](bool fresh) {
            MemDc m(dc, rc.right, rc.bottom);
            if (fresh) SendMessageW(tb, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(m.dc), PRF_CLIENT | PRF_ERASEBKGND);
            else BitBlt(m.dc, 0, 0, m.w, m.h, dc, 0, 0, SRCCOPY);
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof bi.bmiHeader, m.w, -m.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            std::vector<uint32_t> px(static_cast<size_t>(m.w) * static_cast<size_t>(m.h));
            SelectObject(m.dc, m.old);   // GetDIBits needs the bitmap deselected
            GetDIBits(m.dc, m.bmp, 0, static_cast<UINT>(m.h), px.data(), &bi, DIB_RGB_COLORS);
            SelectObject(m.dc, m.bmp);
            return px;
        };
        const auto shown = grab(false), fresh = grab(true);
        ReleaseDC(tb, dc);
        int n = 0;
        for (size_t i = 0; i < shown.size(); ++i) n += (shown[i] & 0xFFFFFF) != (fresh[i] & 0xFFFFFF);
        return n;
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
                if (!group) boxes.emplace_back(r, name + " '" + widenBack(txt) + "'");
                const int len = static_cast<int>(wcslen(txt));
                const bool toggle = k == kToggleClass;
                if (len == 0 || (k != L"Static" && k != L"Button" && !toggle)) continue;
                SIZE sz{};
                GetTextExtentPoint32W(dc, txt, len, &sz);
                const int pad = k == L"Static" ? 0 : (toggle ? px(46) : (len <= 2 ? px(6) : px(16)));   // switch + gap; 1-2 glyph buttons: - + reset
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
        // 2a. moving a slider must not leave anything of the old knob behind (the knob and its halo are wider than the
        // thumb rectangle Windows repaints, which used to leave traces): what is on screen equals a fresh paint.
        for (Ctl c : {Ctl::Aux1Gain, Ctl::WooferGain}) {
            HWND tb = findControl(c);
            if (!tb) continue;
            smokeSetSlider(c, sliderMax(c) / 5);
            pump(80);
            smokeSetSlider(c, sliderMax(c) * 3 / 4);
            pump(80);
            smokeSetSlider(c, sliderMax(c) / 3);
            pump(80);
            expect(sliderPixelsDiffer(tb) == 0, std::string("slider ") + spec(c).label + " left traces of its old knob on screen");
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
            // The open animation must run at the display's pace: a frame per refresh, no long gaps.
            // (170 ms at 60 Hz is ~10 frames; the bounds are loose so a loaded machine does not fail the self-test.)
            std::printf("DROPDOWN open: %d frames over %.0f ms, longest gap %.1f ms\n", g_dropStats.frames, g_dropStats.spanMs, g_dropStats.maxGapMs);
            expect(g_dropStats.frames >= 6, "the dropdown opened in fewer than 6 frames: it is not animating smoothly");
            expect(g_dropStats.maxGapMs < 100.0, "the dropdown animation stalled for over 100 ms");
            SendMessageW(cb, CB_SHOWDROPDOWN, FALSE, 0);
            pump(200);
            expect(static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0)) == engineSel, "a closed dropdown did not return to the engine's value");
            expect(dropOf(cb) && !IsWindowVisible(dropOf(cb)->popup), "the dropdown list stayed on screen after closing");

            // Keyboard: Down + Enter picks the next item and tells the engine; Escape leaves the choice alone.
            const int orig = snap().routingMode;
            const int dir = orig >= 4 ? -1 : +1;
            SendMessageW(cb, CB_SHOWDROPDOWN, TRUE, 0);
            pump(250);
            SendMessageW(cb, WM_KEYDOWN, dir > 0 ? VK_DOWN : VK_UP, 0);
            SendMessageW(cb, WM_KEYDOWN, VK_RETURN, 0);
            pump(250);
            expect(snap().routingMode == orig + dir, "Down + Enter in the open dropdown did not choose the next item");
            expect(SendMessageW(cb, CB_GETDROPPEDSTATE, 0, 0) == 0, "Enter did not close the dropdown");
            SendMessageW(cb, CB_SHOWDROPDOWN, TRUE, 0);
            pump(250);
            SendMessageW(cb, WM_KEYDOWN, dir > 0 ? VK_UP : VK_DOWN, 0);
            SendMessageW(cb, WM_KEYDOWN, VK_ESCAPE, 0);
            pump(250);
            expect(snap().routingMode == orig + dir, "Escape in the open dropdown changed the choice");
            // Mouse: a real click on a row (the face has the pointer captured, so the click arrives on it).
            SendMessageW(cb, CB_SHOWDROPDOWN, TRUE, 0);
            pump(250);
            if (const DropState* ds = dropOf(cb)) {
                POINT pt{ds->sx + ds->sw / 2, ds->sy + dropPad() + dropItemH() * 2 + dropItemH() / 2};   // the third row
                ScreenToClient(cb, &pt);
                SendMessageW(cb, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pt.x, pt.y));
                pump(250);
                expect(snap().routingMode == 2, "clicking the third row did not choose it");
            }
            smokeSelectCombo(kModeCombo, orig);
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

        // output timing: Test click starts and stops; Measure is there and answers (the self-test skips the microphone)
        expect(smokeClick(kClickTest), "Test click button");
        expect(snap().delay.clickTestOn, "Test click starts");
        expect(smokeClick(kClickTest), "Test click button (stop)");
        expect(!snap().delay.clickTestOn, "Test click stops");
        expect(smokeClick(kMeasure), "Measure button");
        expect(!snap().delay.message.empty(), "Measure says something");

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

    // ---- --ui-shot: render the window to PNG files so its look can be checked without a person at the screen ----
    bool savePng(const std::wstring& path) {
        RECT r;
        GetWindowRect(hwnd_, &r);
        const int w = r.right - r.left, h = r.bottom - r.top;
        HDC sdc = GetDC(nullptr);
        HDC dc = CreateCompatibleDC(sdc);
        HBITMAP bmp = CreateCompatibleBitmap(sdc, w, h);
        HGDIOBJ old = SelectObject(dc, bmp);
        PrintWindow(hwnd_, dc, 2 /* PW_RENDERFULLCONTENT */);
        SelectObject(dc, old);
        Gdiplus::Bitmap img(bmp, nullptr);
        const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
        const bool ok = img.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
        DeleteObject(bmp);
        DeleteDC(dc);
        ReleaseDC(nullptr, sdc);
        return ok;
    }
    void runShots() {
        rc_.setToggle(Toggle::TestTone, true);   // a 50 Hz + 800 Hz tone, so the spectrum has something to show
        pump(2000);
        for (int t = 0; t < kTabCount; ++t) {
            selectTab(t);
            pump(400);
            const std::wstring f = opt_.shotPath + L"_" + std::to_wstring(t) + L".png";
            if (!savePng(f)) { std::printf("SHOT FAIL: %ls\n", f.c_str()); exitCode_ = 1; }
        }
        // The open list is its own window, so it is not in PrintWindow's picture: grab it from the screen instead,
        // once part way through the open animation and once settled.
        selectTab(0);
        pump(300);
        if (HWND cb = findBinding(Binding::Combo, kModeCombo)) {
            SendMessageW(cb, CB_SHOWDROPDOWN, TRUE, 0);
            pump(50);
            savePngScreen(opt_.shotPath + L"_open_mid.png");
            pump(400);
            if (const DropState* ds = dropOf(cb)) {   // point at the fourth row, as a hand would
                POINT pt{ds->sx + ds->sw / 2, ds->sy + dropPad() + dropItemH() * 3 + dropItemH() / 2};
                ScreenToClient(cb, &pt);
                SendMessageW(cb, WM_MOUSEMOVE, 0, MAKELPARAM(pt.x, pt.y));
                pump(300);
            }
            savePngScreen(opt_.shotPath + L"_open.png");
            SendMessageW(cb, CB_SHOWDROPDOWN, FALSE, 0);
            pump(300);
        }
        rc_.setToggle(Toggle::TestTone, false);
    }
    // The main window's rectangle plus the room a dropdown list needs below it, taken from the screen (layered windows included).
    bool savePngScreen(const std::wstring& path) {
        RECT r;
        GetWindowRect(hwnd_, &r);
        const int w = r.right - r.left, h = r.bottom - r.top;
        HDC sdc = GetDC(nullptr);
        HDC dc = CreateCompatibleDC(sdc);
        HBITMAP bmp = CreateCompatibleBitmap(sdc, w, h);
        HGDIOBJ old = SelectObject(dc, bmp);
        BitBlt(dc, 0, 0, w, h, sdc, r.left, r.top, SRCCOPY | CAPTUREBLT);
        SelectObject(dc, old);
        Gdiplus::Bitmap img(bmp, nullptr);
        const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
        const bool ok = img.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
        DeleteObject(bmp);
        DeleteDC(dc);
        ReleaseDC(nullptr, sdc);
        return ok;
    }

    // ---- dashboard: logo, four meters, driver chip and the spectrum, drawn off-screen then blitted ----
    using F = Gdiplus::REAL;
    F P(int v) const { return static_cast<F>(px(v)); }

    void drawMeter(Gdiplus::Graphics& g, F x, F y, const wchar_t* name, float db, bool isGr) {
        using namespace Gdiplus;
        drawText(g, name, RectF(x, y - P(8), P(40), P(22)), mkFont(px(11), true), kMuted);
        const RectF bar(x + P(40), y - P(3), P(70), P(6));
        SolidBrush back(col(kTrack));
        fillRound(g, bar, P(3), back);
        const float f = isGr ? std::clamp(-db / 18.0f, 0.0f, 1.0f) : meterFraction(db);
        if (f > 0.0f) {
            // Flat: paper while it is comfortable, amber when it gets hot, vermilion at the clip. Gain reduction is vermilion.
            const COLORREF c = isGr ? kVermilion : (f > 0.92f ? kVermilion : (f > 0.72f ? kAmber : kPaper));
            SolidBrush br(col(c));
            fillRound(g, RectF(bar.X, bar.Y, std::max(bar.Height, bar.Width * f), bar.Height), P(3), br);
        }
        wchar_t buf[24];
        if (std::isfinite(db) && db > -99.0f) std::swprintf(buf, 24, L"%.1f dB", static_cast<double>(isGr ? std::min(0.0f, db) : db));
        else std::swprintf(buf, 24, L"-inf");
        drawText(g, buf, RectF(x + P(114), y - P(8), P(52), P(22)), mkFont(px(11)), kText, StringAlignmentFar);
    }

    void paintDashboard(HDC hdc) {
        using namespace Gdiplus;
        RECT cl;
        GetClientRect(hwnd_, &cl);
        MemDc m(hdc, cl.right, px(kBodyTop - 4));
        fillRect(m.dc, 0, 0, m.w, m.h, kBg);
        Graphics g(m.dc);
        setup(g);

        // wordmark
        const Font logo = mkFont(px(20), true);
        StringFormat sf(StringFormatFlagsNoWrap);
        sf.SetLineAlignment(StringAlignmentCenter);
        const RectF lr(P(kMargin), 0, P(140), P(kHeaderH));
        const REAL maxxW = textWidth(g, L"MAXX", logo);
        SolidBrush lg(col(kPaper));
        g.DrawString(L"MAXX", -1, &logo, lr, &sf, &lg);
        drawText(g, L"DSP", RectF(lr.X + maxxW, lr.Y, P(80), lr.Height), logo, kVermilion);

        // meters
        const REAL my = P(kHeaderH) / 2.0f;
        drawMeter(g, P(140), my, L"IN", last_.meterIn, false);
        drawMeter(g, P(140 + 176), my, L"AUX 1", last_.meterAux1, false);
        drawMeter(g, P(140 + 2 * 176), my, L"AUX 2", last_.meterAux2, false);
        drawMeter(g, P(140 + 3 * 176), my, L"COMP", last_.meterCompGr, true);

        // driver chip: the router listens to our virtual device (green) or just to whatever Windows is playing (amber)
        const bool drv = last_.driverInstalled;
        const std::wstring chip = drv ? L"Driver installed" : L"No driver · default device";
        const Font cf = mkFont(px(12));
        const REAL cw = textWidth(g, chip, cf) + P(48), ch = P(26);
        const RectF cr(static_cast<REAL>(cl.right) - P(kMargin) - cw, (P(kHeaderH) - ch) / 2.0f, cw, ch);
        SolidBrush cb(col(kCard));
        fillRound(g, cr, ch / 2.0f, cb);
        strokeRound(g, cr, ch / 2.0f, kLine);
        SolidBrush glow(col(drv ? kGreen : kAmber, 60)), dot(col(drv ? kGreen : kAmber));
        g.FillEllipse(&glow, cr.X + P(7), cr.Y + ch / 2 - P(7), P(14), P(14));
        g.FillEllipse(&dot, cr.X + P(10), cr.Y + ch / 2 - P(4), P(8), P(8));
        drawText(g, chip, RectF(cr.X + P(26), cr.Y, cw - P(30), ch), cf, kText);

        paintSpectrum(g, cl.right);
        m.blit();
    }

    void paintSpectrum(Gdiplus::Graphics& g, int clientW) {
        using namespace Gdiplus;
        const RectF card(P(kMargin), P(kVizY), static_cast<REAL>(clientW) - 2 * P(kMargin), P(kVizH));
        SolidBrush cb(col(kCard));
        fillRound(g, card, P(10), cb);
        strokeRound(g, card, P(10), kLine);
        const REAL x0 = card.X + P(12), cw = card.Width - P(24);
        const REAL y0 = card.Y + P(26), y1 = card.Y + card.Height - P(20), chartH = y1 - y0;
        // faint grid
        Pen grid(col(kPaper, 14), 1.0f);
        for (int i = 0; i <= 4; ++i) g.DrawLine(&grid, x0, y0 + chartH * static_cast<REAL>(i) / 4.0f, x0 + cw, y0 + chartH * static_cast<REAL>(i) / 4.0f);

        const REAL xc = x0 + cw * bandPosition(snapshotValue(last_, Ctl::Crossover));
        const REAL bw = cw / static_cast<REAL>(kSpectrumBands);
        const auto& lv = analyzer_.levels();
        const auto& pk = analyzer_.peaks();
        float loud = 0.0f;
        for (size_t i = 0; i < kSpectrumBands; ++i) {
            loud = std::max(loud, lv[i]);
            const REAL bx = x0 + static_cast<REAL>(i) * bw;
            const bool woofer = bx + bw / 2 < xc;
            const REAL h = std::max(lv[i] > 0.0f ? P(2) : 0.0f, lv[i] * chartH);
            if (h > 0.0f) {
                const RectF bar(bx + P(1), y1 - h, bw - P(2), h);
                SolidBrush br(col(woofer ? kVermilion : kPaperDim));
                fillRound(g, bar, P(2), br);
            }
            if (pk[i] > 0.03f) {
                SolidBrush cap(col(kText, 215));
                g.FillRectangle(&cap, bx + P(1), y1 - pk[i] * chartH - P(3), bw - P(2), P(2));
            }
        }
        if (loud < 0.01f) drawText(g, L"Waiting for audio…", RectF(x0, y0, cw, chartH), mkFont(px(12)), kMuted, StringAlignmentCenter);

        // crossover marker
        Pen dash(col(kPaper, 120), 1.0f);
        dash.SetDashStyle(DashStyleDash);
        g.DrawLine(&dash, xc, y0 - P(4), xc, y1);
        wchar_t tag[24];
        std::swprintf(tag, 24, L"%.0f Hz", static_cast<double>(snapshotValue(last_, Ctl::Crossover)));
        const Font tf = mkFont(px(11), true);
        const REAL tw = textWidth(g, tag, tf) + P(14);
        const RectF tr(xc - tw / 2, card.Y + P(5), tw, P(17));
        SolidBrush tb(col(kRaised));
        fillRound(g, tr, P(8), tb);
        drawText(g, tag, tr, tf, kText, StringAlignmentCenter);
        // zone names, and frequency marks along the bottom
        const Font zf = mkFont(px(10), true);
        if (xc - x0 > P(210)) drawText(g, L"WOOFER · AUX 2", RectF(x0, card.Y + P(5), P(160), P(17)), zf, kVermilion);
        drawText(g, L"SATELLITES · AUX 1", RectF(x0 + cw - P(170), card.Y + P(5), P(170), P(17)), zf, kPaper, StringAlignmentFar);
        const struct { float hz; const wchar_t* t; } marks[] = {{50, L"50"}, {100, L"100"}, {200, L"200"}, {500, L"500"}, {1000, L"1k"},
                                                                {2000, L"2k"}, {5000, L"5k"}, {10000, L"10k"}};
        for (const auto& mk : marks)
            drawText(g, mk.t, RectF(x0 + cw * bandPosition(mk.hz) - P(20), y1 + P(2), P(40), P(16)), mkFont(px(10)), kMuted, StringAlignmentCenter);
    }

    // ---- panels behind the controls ----
    void drawCard(Gdiplus::Graphics& g, const Card& c) {
        using namespace Gdiplus;
        const RectF r(static_cast<REAL>(c.r.left) + 0.5f, static_cast<REAL>(c.r.top) + 0.5f, static_cast<REAL>(c.r.right - c.r.left) - 1.0f,
                      static_cast<REAL>(c.r.bottom - c.r.top) - 1.0f);
        SolidBrush fill(col(kCard));
        fillRound(g, r, P(10), fill);
        strokeRound(g, r, P(10), kLine);
        const RectF mk(r.X + P(12), r.Y + P(11), P(8), P(8));
        SolidBrush mb(col(c.violet ? kVermilion : kPaper));
        fillRound(g, mk, P(2), mb);
        std::wstring t = c.title;
        std::transform(t.begin(), t.end(), t.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towupper(ch)); });
        drawText(g, t, RectF(r.X + P(26), r.Y + P(4), r.Width - P(30), P(22)), mkFont(px(11), true), kMuted);
    }
    // Paints `area` (parent client coordinates) of a window: flat background plus the panels that belong to it.
    void eraseWithCards(HDC dc, HWND parent, RECT area) {
        if (area.right <= area.left || area.bottom <= area.top) return;
        MemDc m(dc, area.right - area.left, area.bottom - area.top);
        fillRect(m.dc, 0, 0, m.w, m.h, kBg);
        Gdiplus::Graphics g(m.dc);
        setup(g);
        g.TranslateTransform(-static_cast<F>(area.left), -static_cast<F>(area.top));
        for (const auto& c : cards_) if (c.parent == parent) drawCard(g, c);
        m.blit(area.left, area.top);
    }

    // ---- owner-drawn buttons: pills (and small rounded squares for - + reset) ----
    bool isActiveButton(int id) const {
        if (id == kSolo1) return last_.aux2Muted && !last_.aux1Muted;
        if (id == kSolo2) return last_.aux1Muted && !last_.aux2Muted;
        if (id == kClickTest) return last_.delay.clickTestOn;
        return false;
    }
    void drawButton(const DRAWITEMSTRUCT* di) {
        using namespace Gdiplus;
        const int w = di->rcItem.right - di->rcItem.left, h = di->rcItem.bottom - di->rcItem.top;
        MemDc m(di->hDC, w, h);
        fillRect(m.dc, 0, 0, w, h, kCard);
        Graphics g(m.dc);
        setup(g);
        const int id = static_cast<int>(di->CtlID);
        const bool step = id >= kNudgeDownBase && id < kResetCtlBase + static_cast<int>(Ctl::Count);
        const bool pressed = (di->itemState & ODS_SELECTED) != 0, off = (di->itemState & ODS_DISABLED) != 0;
        const bool hot = hover_ == di->hwndItem, active = isActiveButton(id);
        const RectF r(0.5f, 0.5f, static_cast<REAL>(w) - 1.0f, static_cast<REAL>(h) - 1.0f);
        const REAL rad = step ? P(6) : r.Height / 2.0f;
        if (active) {
            SolidBrush br(col(kPaper));
            fillRound(g, r, rad, br);
        } else {
            SolidBrush br(col(pressed ? kLine : (hot && !off ? kTrack : kRaised)));
            fillRound(g, r, rad, br);
            strokeRound(g, r, rad, hot && !off ? kMuted : kLine);
        }
        if ((di->itemState & ODS_FOCUS) && !(di->itemState & ODS_NOFOCUSRECT))
            strokeRound(g, RectF(r.X + 1.5f, r.Y + 1.5f, r.Width - 3, r.Height - 3), rad, active ? kBg : kPaper, 1.5f, 220);
        wchar_t txt[80] = {};
        GetWindowTextW(di->hwndItem, txt, 80);
        const Font sym(L"Segoe UI Symbol", static_cast<REAL>(px(13)), FontStyleRegular, UnitPixel), plain = mkFont(px(13), active);
        const Font& f = step ? sym : plain;
        drawText(g, txt, RectF(0, 0, static_cast<REAL>(w), static_cast<REAL>(h)), f, active ? kBg : (off ? kTrack : kText), StringAlignmentCenter);
        m.blit(di->rcItem.left, di->rcItem.top);
    }
    // The mouse is polled (cheap at 30 Hz) instead of subclassing every button for WM_MOUSEMOVE.
    void trackHover() {
        POINT pt;
        GetCursorPos(&pt);
        HWND under = WindowFromPoint(pt), now = nullptr;
        wchar_t cls[16] = {};
        if (under && GetAncestor(under, GA_ROOT) == hwnd_ && GetClassNameW(under, cls, 16) && std::wstring(cls) == L"Button" &&
            (GetWindowLongPtrW(under, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW)
            now = under;
        if (now == hover_) return;
        const HWND old = hover_;
        hover_ = now;
        if (old) InvalidateRect(old, nullptr, FALSE);
        if (now) InvalidateRect(now, nullptr, FALSE);
    }

    // Slider colours: the woofer's controls are vermilion, the rest paper; symmetric ranges fill from the middle.
    LRESULT drawSlider(NMCUSTOMDRAW* cd) {
        const int id = GetDlgCtrlID(cd->hdr.hwndFrom) - kSliderBase;
        if (id < 0 || id >= static_cast<int>(Ctl::Count)) return CDRF_DODEFAULT;
        if (cd->dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
        const Ctl c = static_cast<Ctl>(id);
        const bool wf = c == Ctl::Crossover || c == Ctl::WooferKneeQ || c == Ctl::WooferEqGain || c == Ctl::WooferEqFreq || c == Ctl::WooferEqQ ||
                        c == Ctl::WooferGain || c == Ctl::BassBoost || c == Ctl::AntiRumbleFreq || c == Ctl::DynBassFreq || c == Ctl::DynBassIntensity;
        const Spec& s = spec(c);
        paintSlider(cd->hdr.hwndFrom, cd->hdc, wf ? kVermilion : kPaper, wf ? kVermilion : kPaper, s.min == -s.max);
        return CDRF_SKIPDEFAULT;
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

    // Colours for the standard controls (labels, value text, the dropdown list), shared by the main window and the pages.
    static bool ctlColor(UINT m, WPARAM w, LPARAM l, LRESULT& out) {
        const HDC dc = reinterpret_cast<HDC>(w);
        if (m == WM_CTLCOLORSTATIC) {
            // Left-aligned labels are muted, values and centred captions are bright.
            const bool label = (GetWindowLongPtrW(reinterpret_cast<HWND>(l), GWL_STYLE) & SS_TYPEMASK) == SS_LEFT;
            SetTextColor(dc, label ? kMuted : kText);
            SetBkColor(dc, kCard);
            out = reinterpret_cast<LRESULT>(cardBrush_);
            return true;
        }
        if (m == WM_CTLCOLORLISTBOX || m == WM_CTLCOLOREDIT) {
            static HBRUSH raised = CreateSolidBrush(kRaised);
            SetTextColor(dc, kText);
            SetBkColor(dc, kRaised);
            out = reinterpret_cast<LRESULT>(raised);
            return true;
        }
        return false;
    }

    // Pages only host controls: their notifications are handled by the main window.
    static LRESULT CALLBACK pageProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        Win* self = nullptr;
        if (m == WM_NCCREATE) {
            self = static_cast<Win*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<Win*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        LRESULT out = 0;
        switch (m) {
            case WM_COMMAND: case WM_HSCROLL: case WM_VSCROLL: case WM_NOTIFY: case WM_DRAWITEM:
                return SendMessageW(GetParent(h), m, w, l);
            case WM_CTLCOLORSTATIC: case WM_CTLCOLORLISTBOX: case WM_CTLCOLOREDIT:
                if (ctlColor(m, w, l, out)) return out;
                return DefWindowProcW(h, m, w, l);
            case WM_ERASEBKGND: case WM_PRINTCLIENT: {
                RECT r;
                GetClientRect(h, &r);
                if (self) self->eraseWithCards(reinterpret_cast<HDC>(w), h, r);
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
            case kShotMsg:
                runShots();
                if (IsWindow(h)) PostMessageW(h, WM_CLOSE, 0, 0);
                return 0;
            case WM_TIMER:
                if (w == kTimerId) {
                    if (tick_ && !tick_()) { PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
                    refresh();
                    updateSpectrum();
                    trackHover();
                }
                return 0;
            case WM_ERASEBKGND: case WM_PRINTCLIENT: {
                // Everything below the dashboard: flat background plus the strip panel's cards (the dashboard paints itself).
                RECT r;
                GetClientRect(h, &r);
                r.top = px(kBodyTop - 4);
                eraseWithCards(reinterpret_cast<HDC>(w), h, r);
                if (m == WM_PRINTCLIENT) paintDashboard(reinterpret_cast<HDC>(w));
                return 1;
            }
            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(h, &ps);
                paintDashboard(dc);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_CTLCOLORSTATIC: case WM_CTLCOLORLISTBOX: case WM_CTLCOLOREDIT: {
                LRESULT out = 0;
                return ctlColor(m, w, l, out) ? out : DefWindowProcW(h, m, w, l);
            }
            case WM_DRAWITEM:
                if (w != 0) { drawButton(reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE; }
                return DefWindowProcW(h, m, w, l);
            case WM_HSCROLL: case WM_VSCROLL:
                onSlider(reinterpret_cast<HWND>(l), w);
                return 0;
            case WM_COMMAND:
                onCommand(w, l);
                return 0;
            case WM_NOTIFY: {
                auto* nh = reinterpret_cast<NMHDR*>(l);
                if (nh->code == NM_CUSTOMDRAW) return drawSlider(reinterpret_cast<NMCUSTOMDRAW*>(l));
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
