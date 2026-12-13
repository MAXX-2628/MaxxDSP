#pragma once
// The look of the control window: dark colours, GDI+ helpers and the few controls Windows has no modern version of
// (toggle switch, pill tabs, slider painting). Include after <windows.h>, <algorithm> and <gdiplus.h>.

#include <cmath>
#include <string>
#include <vector>

namespace maxxdsp::tools::ui {

// Three colours, the ones of the logo: warm ink, paper and vermilion. Paper stands for AUX 1 and for every neutral
// control, vermilion for AUX 2 (the woofer), the way the two halves of the logo's M do. Everything is flat.
// Green and amber are only for status (driver found, meter getting hot); both are muted so they stay out of the way.
constexpr COLORREF kBg = RGB(21, 23, 26), kCard = RGB(30, 32, 36), kRaised = RGB(41, 44, 49), kLine = RGB(55, 58, 64),
                   kTrack = RGB(60, 63, 70), kText = RGB(236, 231, 219), kMuted = RGB(152, 149, 140),
                   kPaper = kText, kPaperDim = RGB(170, 166, 156), kVermilion = RGB(228, 87, 46),
                   kGreen = RGB(116, 176, 132), kAmber = RGB(216, 165, 62);

inline int g_dpi = 96;   // the window's DPI, set by applyDpi
inline int S(int v) { return static_cast<int>(std::lround(static_cast<double>(v) * g_dpi / 96.0)); }

inline Gdiplus::Color col(COLORREF c, BYTE a = 255) { return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

inline void setup(Gdiplus::Graphics& g) {
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);   // always on an opaque buffer
}

inline void roundPath(Gdiplus::GraphicsPath& p, Gdiplus::RectF r, Gdiplus::REAL radius) {
    const Gdiplus::REAL d = std::min(radius * 2.0f, std::min(r.Width, r.Height));
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
inline void fillRound(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::REAL radius, const Gdiplus::Brush& b) {
    Gdiplus::GraphicsPath p;
    roundPath(p, r, radius);
    g.FillPath(&b, &p);
}
inline void strokeRound(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::REAL radius, COLORREF c, Gdiplus::REAL width = 1.0f, BYTE a = 255) {
    Gdiplus::GraphicsPath p;
    roundPath(p, r, radius);
    Gdiplus::Pen pen(col(c, a), width);
    g.DrawPath(&pen, &p);
}

inline Gdiplus::Font mkFont(int px, bool bold = false) {
    return Gdiplus::Font(L"Segoe UI", static_cast<Gdiplus::REAL>(px), bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
}
inline void drawText(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::RectF r, const Gdiplus::Font& f, COLORREF c,
                     Gdiplus::StringAlignment h = Gdiplus::StringAlignmentNear, Gdiplus::StringAlignment v = Gdiplus::StringAlignmentCenter) {
    Gdiplus::StringFormat sf(Gdiplus::StringFormatFlagsNoWrap);
    sf.SetAlignment(h);
    sf.SetLineAlignment(v);
    Gdiplus::SolidBrush b(col(c));
    g.DrawString(s.c_str(), -1, &f, r, &sf, &b);
}
inline Gdiplus::REAL textWidth(Gdiplus::Graphics& g, const std::wstring& s, const Gdiplus::Font& f) {
    Gdiplus::RectF box;
    g.MeasureString(s.c_str(), -1, &f, Gdiplus::PointF(0, 0), Gdiplus::StringFormat::GenericTypographic(), &box);
    return box.Width;
}
inline void fillRect(HDC dc, int x, int y, int w, int h, COLORREF c) {
    const RECT r{x, y, x + w, y + h};
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

// An off-screen bitmap: draw into .dc, then blit() to the target in one go (no flicker).
struct MemDc {
    HDC dc, target;
    HBITMAP bmp;
    HGDIOBJ old;
    int w, h;
    MemDc(HDC t, int width, int height) : target(t), w(std::max(1, width)), h(std::max(1, height)) {
        dc = CreateCompatibleDC(t);
        bmp = CreateCompatibleBitmap(t, w, h);
        old = SelectObject(dc, bmp);
    }
    ~MemDc() { SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
    MemDc(const MemDc&) = delete;
    MemDc& operator=(const MemDc&) = delete;
    void blit(int x = 0, int y = 0) const { BitBlt(target, x, y, w, h, dc, 0, 0, SRCCOPY); }
};

// ---- toggle switch: a window class that answers the same messages as a checkbox (BM_GETCHECK / BM_SETCHECK / BM_CLICK) ----
constexpr wchar_t kToggleClass[] = L"MaxxToggle";
struct ToggleState { bool on = false, focus = false; };

inline void paintToggle(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    const auto* st = reinterpret_cast<ToggleState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!st) return;
    MemDc m(dc, rc.right, rc.bottom);
    fillRect(m.dc, 0, 0, m.w, m.h, kCard);
    Gdiplus::Graphics g(m.dc);
    setup(g);
    const bool enabled = IsWindowEnabled(h) != FALSE;
    const Gdiplus::REAL tw = static_cast<Gdiplus::REAL>(S(32)), th = static_cast<Gdiplus::REAL>(S(18));
    const Gdiplus::RectF track(static_cast<Gdiplus::REAL>(S(2)), (static_cast<Gdiplus::REAL>(m.h) - th) / 2.0f, tw, th);
    if (st->on) {
        Gdiplus::SolidBrush br(col(kPaper, enabled ? 255 : 110));
        fillRound(g, track, th / 2.0f, br);
    } else {
        Gdiplus::SolidBrush br(col(kTrack));
        fillRound(g, track, th / 2.0f, br);
    }
    if (st->focus) strokeRound(g, Gdiplus::RectF(track.X - 2, track.Y - 2, track.Width + 4, track.Height + 4), th / 2.0f + 2, kPaper, 1.5f, 200);
    const Gdiplus::REAL d = th - static_cast<Gdiplus::REAL>(S(6));
    const Gdiplus::REAL kx = st->on ? track.X + tw - d - static_cast<Gdiplus::REAL>(S(3)) : track.X + static_cast<Gdiplus::REAL>(S(3));
    Gdiplus::SolidBrush knob(col(st->on ? kBg : RGB(150, 147, 138)));   // ink on the paper track, grey on the dark one
    g.FillEllipse(&knob, kx, track.Y + static_cast<Gdiplus::REAL>(S(3)), d, d);
    wchar_t txt[160] = {};
    GetWindowTextW(h, txt, 160);
    drawText(g, txt, Gdiplus::RectF(tw + static_cast<Gdiplus::REAL>(S(12)), 0, static_cast<Gdiplus::REAL>(m.w) - tw - static_cast<Gdiplus::REAL>(S(12)), static_cast<Gdiplus::REAL>(m.h)),
             mkFont(S(13)), enabled ? kText : kMuted);
    m.blit();
}
inline void flipToggle(HWND h) {
    auto* st = reinterpret_cast<ToggleState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!st) return;
    st->on = !st->on;
    InvalidateRect(h, nullptr, FALSE);
    SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), BN_CLICKED), reinterpret_cast<LPARAM>(h));
}
inline LRESULT CALLBACK toggleProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = reinterpret_cast<ToggleState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
        case WM_NCCREATE: SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new ToggleState)); return DefWindowProcW(h, m, w, l);
        case WM_NCDESTROY: delete st; SetWindowLongPtrW(h, GWLP_USERDATA, 0); return DefWindowProcW(h, m, w, l);
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paintToggle(h, dc); EndPaint(h, &ps); return 0; }
        case WM_PRINTCLIENT: paintToggle(h, reinterpret_cast<HDC>(w)); return 0;
        case WM_GETDLGCODE: return DLGC_BUTTON;
        case BM_GETCHECK: return st && st->on ? BST_CHECKED : BST_UNCHECKED;
        case BM_SETCHECK:
            if (st && st->on != (w == BST_CHECKED)) { st->on = (w == BST_CHECKED); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        case BM_CLICK: flipToggle(h); return 0;
        case WM_LBUTTONDOWN: SetFocus(h); flipToggle(h); return 0;
        case WM_KEYDOWN: if (w == VK_SPACE) { flipToggle(h); return 0; } break;
        case WM_SETFOCUS: case WM_KILLFOCUS:
            if (st) { st->focus = (m == WM_SETFOCUS); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        case WM_ENABLE: InvalidateRect(h, nullptr, FALSE); return 0;
        default: break;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- pill tabs: answers TCM_GETCURSEL / TCM_SETCURSEL and sends TCN_SELCHANGE like a tab control ----
constexpr wchar_t kTabsClass[] = L"MaxxTabs";
struct TabsState { std::vector<std::wstring> names; int sel = 0, hot = -1; bool focus = false; };
constexpr int kTabPillW = 112, kTabPad = 3;   // 96-dpi units

inline int tabAt(const TabsState& st, int x) {
    const int i = (x - S(kTabPad)) / S(kTabPillW);
    return (x >= S(kTabPad) && i >= 0 && i < static_cast<int>(st.names.size())) ? i : -1;
}
inline void paintTabs(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    const auto* st = reinterpret_cast<TabsState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!st) return;
    MemDc m(dc, rc.right, rc.bottom);
    fillRect(m.dc, 0, 0, m.w, m.h, kBg);
    Gdiplus::Graphics g(m.dc);
    setup(g);
    const Gdiplus::REAL n = static_cast<Gdiplus::REAL>(st->names.size()), pw = static_cast<Gdiplus::REAL>(S(kTabPillW)), pad = static_cast<Gdiplus::REAL>(S(kTabPad));
    const Gdiplus::RectF box(0.5f, 0.5f, n * pw + 2 * pad, static_cast<Gdiplus::REAL>(m.h) - 1.0f);
    Gdiplus::SolidBrush bg(col(kCard));
    fillRound(g, box, box.Height / 2.0f, bg);
    strokeRound(g, box, box.Height / 2.0f, st->focus ? kPaper : kLine, 1.0f, st->focus ? 200 : 255);
    for (int i = 0; i < static_cast<int>(st->names.size()); ++i) {
        const Gdiplus::RectF pill(pad + static_cast<Gdiplus::REAL>(i) * pw + 1, pad + 1, pw - 2, box.Height - 2 * pad - 1);
        const bool sel = i == st->sel;
        if (sel) {
            Gdiplus::SolidBrush b(col(kRaised));
            fillRound(g, pill, pill.Height / 2.0f, b);
            Gdiplus::SolidBrush bar(col(kPaper));
            g.FillRectangle(&bar, pill.X + pill.Width * 0.3f, pill.Y + pill.Height - 4, pill.Width * 0.4f, 2.0f);
        }
        drawText(g, st->names[static_cast<size_t>(i)], pill, mkFont(S(13), sel), sel || i == st->hot ? kText : kMuted, Gdiplus::StringAlignmentCenter);
    }
    m.blit();
}
inline void tabSelect(HWND h, TabsState& st, int i) {
    if (i < 0 || i >= static_cast<int>(st.names.size()) || i == st.sel) return;
    st.sel = i;
    InvalidateRect(h, nullptr, FALSE);
    NMHDR nm{h, static_cast<UINT_PTR>(GetDlgCtrlID(h)), TCN_SELCHANGE};
    SendMessageW(GetParent(h), WM_NOTIFY, static_cast<WPARAM>(nm.idFrom), reinterpret_cast<LPARAM>(&nm));
}
inline LRESULT CALLBACK tabsProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = reinterpret_cast<TabsState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
        case WM_NCCREATE: {
            auto* t = new TabsState;
            if (auto* names = static_cast<const std::vector<std::wstring>*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams)) t->names = *names;
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(t));
            return DefWindowProcW(h, m, w, l);
        }
        case WM_NCDESTROY: delete st; SetWindowLongPtrW(h, GWLP_USERDATA, 0); return DefWindowProcW(h, m, w, l);
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paintTabs(h, dc); EndPaint(h, &ps); return 0; }
        case WM_PRINTCLIENT: paintTabs(h, reinterpret_cast<HDC>(w)); return 0;
        case TCM_GETCURSEL: return st ? st->sel : -1;
        case TCM_SETCURSEL: {
            if (!st || w >= st->names.size()) return -1;
            const int prev = st->sel;
            st->sel = static_cast<int>(w);
            InvalidateRect(h, nullptr, FALSE);
            return prev;
        }
        case WM_GETDLGCODE: return DLGC_WANTARROWS;
        case WM_LBUTTONDOWN: if (st) { SetFocus(h); tabSelect(h, *st, tabAt(*st, static_cast<short>(LOWORD(l)))); } return 0;
        case WM_MOUSEMOVE:
            if (st) {
                const int i = tabAt(*st, static_cast<short>(LOWORD(l)));
                if (i != st->hot) {
                    st->hot = i;
                    InvalidateRect(h, nullptr, FALSE);
                    TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0};
                    TrackMouseEvent(&te);
                }
            }
            return 0;
        case WM_MOUSELEAVE: if (st && st->hot != -1) { st->hot = -1; InvalidateRect(h, nullptr, FALSE); } return 0;
        case WM_KEYDOWN:
            if (st && w == VK_LEFT) { tabSelect(h, *st, st->sel - 1); return 0; }
            if (st && w == VK_RIGHT) { tabSelect(h, *st, st->sel + 1); return 0; }
            break;
        case WM_SETFOCUS: case WM_KILLFOCUS:
            if (st) { st->focus = (m == WM_SETFOCUS); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        default: break;
    }
    return DefWindowProcW(h, m, w, l);
}

inline void registerKit(HINSTANCE hi) {
    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32649));   // IDC_HAND
    wc.lpfnWndProc = &toggleProc;
    wc.lpszClassName = kToggleClass;
    RegisterClassExW(&wc);
    wc.lpfnWndProc = &tabsProc;
    wc.lpszClassName = kTabsClass;
    RegisterClassExW(&wc);
}

// ---- slider: thin track filled with the accent gradient, round white knob. Paints the whole trackbar. ----
inline void paintSlider(HWND tb, HDC dc, COLORREF c1, COLORREF c2, bool bipolar) {
    using namespace Gdiplus;
    RECT rc;
    GetClientRect(tb, &rc);
    MemDc m(dc, rc.right, rc.bottom);
    fillRect(m.dc, 0, 0, m.w, m.h, kCard);
    Graphics g(m.dc);
    setup(g);
    const bool vert = (GetWindowLongPtrW(tb, GWL_STYLE) & TBS_VERT) != 0, on = IsWindowEnabled(tb) != FALSE;
    RECT th{};
    SendMessageW(tb, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&th));
    const REAL thick = static_cast<REAL>(S(4));
    // Track end points are where the system keeps the centre of its thumb at the minimum and the maximum.
    const REAL a0 = static_cast<REAL>((vert ? th.bottom - th.top : th.right - th.left) / 2);
    const REAL a1 = static_cast<REAL>(vert ? m.h : m.w) - a0;
    const REAL cx = static_cast<REAL>((th.left + th.right) / 2), cy = static_cast<REAL>((th.top + th.bottom) / 2);
    const REAL pos = vert ? cy : cx, mid = (a0 + a1) / 2.0f;
    const REAL cross = static_cast<REAL>(vert ? m.w : m.h) / 2.0f;
    auto rect = [&](REAL from, REAL to) { return vert ? RectF(cross - thick / 2, from, thick, to - from) : RectF(from, cross - thick / 2, to - from, thick); };
    SolidBrush trackBr(col(kTrack));
    fillRound(g, rect(a0, a1), thick / 2, trackBr);
    // Vertical sliders have the maximum at the top, so the "from the minimum" side is the bottom.
    REAL f0 = vert ? pos : a0, f1 = vert ? a1 : pos;
    if (bipolar) { f0 = std::min(pos, mid); f1 = std::max(pos, mid); }
    if (f1 - f0 > 0.5f) {
        const RectF fill = rect(f0, f1), whole = rect(a0, a1);
        (void)whole; (void)c2;   // flat: one accent per slider
        SolidBrush br(col(c1, on ? 255 : 90));
        fillRound(g, fill, thick / 2, br);
    }
    const REAL d = static_cast<REAL>(S(14));
    const RectF knob(vert ? cross - d / 2 : pos - d / 2, vert ? pos - d / 2 : cross - d / 2, d, d);
    SolidBrush halo(col(kPaper, on ? 30 : 0));
    g.FillEllipse(&halo, knob.X - 3, knob.Y - 3, d + 6, d + 6);
    SolidBrush kb(col(on ? kPaper : RGB(120, 118, 112)));
    g.FillEllipse(&kb, knob);
    if (GetFocus() == tb) {
        Pen ring(col(kPaper, 190), 1.5f);
        g.DrawEllipse(&ring, knob.X - 2.5f, knob.Y - 2.5f, d + 5, d + 5);
    }
    m.blit();
}

// A trackbar repaints only its thumb rectangle when the thumb moves, but the knob, its halo and the focus ring are drawn
// wider than that, so the old ones stayed on screen as traces. Repaint the whole control after anything that can move
// the thumb or change how it looks.
inline LRESULT CALLBACK sliderSubProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    const LRESULT r = DefSubclassProc(h, m, w, l);
    switch (m) {
        case TBM_SETPOS: case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
        case WM_KEYDOWN: case WM_KEYUP: case WM_MOUSEWHEEL: case WM_CAPTURECHANGED:
            InvalidateRect(h, nullptr, FALSE);
            break;
        case WM_MOUSEMOVE:
            if (w & MK_LBUTTON) InvalidateRect(h, nullptr, FALSE);   // dragging
            break;
        default: break;
    }
    return r;
}

} // namespace maxxdsp::tools::ui
