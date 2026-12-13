#pragma once
// The dropdown of the control window: a flat face plus a popup list that opens with a curtain reveal, a fade, a
// highlight that glides between rows and eased scrolling. Include after UiKit.hpp (and <dwmapi.h>).
//
// How it stays smooth:
//   * Every animation reads the clock (Tween), so a slow frame lands where the time says and the motion keeps its length.
//   * Frames are paced by the display: a small thread waits for DWM's next composition (DwmFlush) and posts one message
//     per refresh, so frames arrive at the monitor's rate (60 fps on a 60 Hz screen) without a 15 ms timer's jitter.
//   * The popup is a layered window rendered into a bitmap once per frame and handed to DWM (UpdateLayeredWindow).
//     Nothing is repainted by Windows, nothing flickers, and the list never takes focus from the face.
//   * The control answers the CB_* messages the window used with the system combo box, so callers did not change.

#include "DropMotion.hpp"

#include <condition_variable>
#include <cwctype>
#include <mutex>
#include <thread>

namespace maxxdsp::tools::ui {

constexpr wchar_t kDropClass[] = L"MaxxDrop";
constexpr wchar_t kDropListClass[] = L"MaxxDropList";
constexpr UINT kFrameMsg = WM_APP + 40;
constexpr int kDropMaxRows = 8, kDropItemH = 30, kDropPad = 4;   // 96-dpi units
constexpr int kDropFaceH = 26;
constexpr double kOpenMs = 170.0, kCloseMs = 120.0, kGlideMs = 140.0, kScrollMs = 150.0, kFaceHotMs = 120.0;

inline double nowMs() {
    static const double perMs = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return static_cast<double>(f.QuadPart) / 1000.0; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / perMs;
}

// Frame pacing numbers of the last animation, for the self-test.
struct DropStats {
    int frames = 0;
    double maxGapMs = 0.0, lastMs = 0.0, spanMs = 0.0, firstMs = 0.0;
    void frame(double t) {
        if (frames == 0) firstMs = t;
        else maxGapMs = std::max(maxGapMs, t - lastMs);
        lastMs = t;
        spanMs = t - firstMs;
        ++frames;
    }
};
inline DropStats g_dropStats;

// One message per display refresh to every window that is animating. With no subscriber the thread sleeps.
class FrameClock {
public:
    static FrameClock& get() { static FrameClock c; return c; }
    ~FrameClock() { shutdown(); }

    void subscribe(HWND h) {
        std::lock_guard<std::mutex> lk(m_);
        for (const Sub& s : subs_) if (s.h == h) return;
        subs_.push_back({h, false});
        if (!th_.joinable()) th_ = std::thread([this] { loop(); });
        cv_.notify_all();
    }
    void unsubscribe(HWND h) {
        std::lock_guard<std::mutex> lk(m_);
        subs_.erase(std::remove_if(subs_.begin(), subs_.end(), [h](const Sub& s) { return s.h == h; }), subs_.end());
    }
    void ack(HWND h) {
        std::lock_guard<std::mutex> lk(m_);
        for (Sub& s : subs_) if (s.h == h) s.pending = false;
    }
    void shutdown() {
        {
            std::lock_guard<std::mutex> lk(m_);
            stop_ = true;
            cv_.notify_all();
        }
        if (th_.joinable()) th_.join();
    }

private:
    struct Sub { HWND h; bool pending; };
    void loop() {
        for (;;) {
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [this] { return stop_ || !subs_.empty(); });
                if (stop_) return;
            }
            const double t0 = nowMs();
            DwmFlush();
            if (nowMs() - t0 < 2.0) Sleep(8);   // composition is off or remote: DwmFlush did not wait, so wait ourselves
            std::lock_guard<std::mutex> lk(m_);
            for (Sub& s : subs_)
                if (!s.pending) { s.pending = true; PostMessageW(s.h, kFrameMsg, 0, 0); }   // a busy window skips frames; time-based motion does not care
        }
    }
    std::mutex m_;
    std::condition_variable cv_;
    std::vector<Sub> subs_;
    std::thread th_;
    bool stop_ = false;
};

struct DropItem { std::wstring text; int data = 0; };

struct DropState {
    std::vector<DropItem> items;
    int sel = -1;                 // the chosen item
    int hot = -1;                 // the highlighted row while the list is open
    int first = 0;                // first row in view (scroll target)
    bool open = false, focus = false, faceHot = false, pressOpened = false, byKey = false, subscribed = false;
    POINT mouse{-1, -1};          // last pointer position, screen coordinates
    Tween openT, hotY, hotA, scrollY, faceHotT;
    HWND popup = nullptr;
    HBITMAP dib = nullptr;
    HDC mem = nullptr;
    HGDIOBJ oldBmp = nullptr;
    void* bits = nullptr;
    int sx = 0, sy = 0, sw = 0, sh = 0;   // the list's screen rectangle
    bool up = false;                       // opens upward when there is no room below
    std::wstring typed;
    double typedAt = 0.0;
};

inline DropState* dropOf(HWND h) { return reinterpret_cast<DropState*>(GetWindowLongPtrW(h, GWLP_USERDATA)); }
inline int dropCount(const DropState& st) { return static_cast<int>(st.items.size()); }
inline int dropRows(const DropState& st) { return dropVisibleRows(dropCount(st), kDropMaxRows); }

// ---- face ----
inline void dropPaintFace(HWND h, HDC dc) {
    using namespace Gdiplus;
    const DropState* st = dropOf(h);
    if (!st) return;
    RECT rc;
    GetClientRect(h, &rc);
    MemDc m(dc, rc.right, rc.bottom);
    fillRect(m.dc, 0, 0, m.w, m.h, kCard);
    Graphics g(m.dc);
    setup(g);
    const double t = nowMs();
    const bool on = IsWindowEnabled(h) != FALSE;
    const REAL w = static_cast<REAL>(m.w), hh = static_cast<REAL>(m.h);
    const RectF r(0.5f, 0.5f, w - 1.0f, hh - 1.0f);
    const float hot = on ? st->faceHotT.value(t) : 0.0f, open = st->openT.value(t);
    auto mix = [](COLORREF a, COLORREF b, float k) {
        return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * k, GetGValue(a) + (GetGValue(b) - GetGValue(a)) * k, GetBValue(a) + (GetBValue(b) - GetBValue(a)) * k);
    };
    SolidBrush bg(col(mix(kRaised, kTrack, hot)));
    fillRound(g, r, static_cast<REAL>(S(6)), bg);
    const bool ring = st->focus || st->open;
    strokeRound(g, r, static_cast<REAL>(S(6)), ring ? kPaper : kLine, 1.0f, ring ? 200 : 255);
    wchar_t txt[256] = {};
    GetWindowTextW(h, txt, 256);
    const REAL chevW = static_cast<REAL>(S(28));
    StringFormat sf(StringFormatFlagsNoWrap);
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    const Font f = mkFont(S(12));
    SolidBrush tb(col(on ? kText : kMuted));
    g.DrawString(txt, -1, &f, RectF(static_cast<REAL>(S(8)), 0, w - chevW - static_cast<REAL>(S(8)), hh), &sf, &tb);
    // chevron: turns upside down as the list opens
    const REAL cx = w - static_cast<REAL>(S(16)), cy = hh / 2.0f, a = static_cast<REAL>(S(4));
    g.TranslateTransform(cx, cy);
    g.RotateTransform(180.0f * open);
    Pen pen(col(on ? (ring ? kPaper : kMuted) : kTrack), 1.6f);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    const PointF pts[3] = {PointF(-a, -a * 0.5f), PointF(0, a * 0.5f), PointF(a, -a * 0.5f)};
    g.DrawLines(&pen, pts, 3);
    m.blit();
}

// ---- popup ----
inline int dropItemH() { return S(kDropItemH); }
inline int dropPad() { return S(kDropPad); }

// Which row is under a screen point (-1: none), counting the current scroll position.
inline int dropRowAt(const DropState& st, POINT p, double t) {
    if (p.x < st.sx || p.x >= st.sx + st.sw || p.y < st.sy || p.y >= st.sy + st.sh) return -1;
    const float row = static_cast<float>(p.y - st.sy - dropPad()) / static_cast<float>(dropItemH()) + st.scrollY.value(t);
    if (row < 0.0f) return -1;
    const int i = static_cast<int>(row);
    return i < dropCount(st) ? i : -1;
}

inline void dropRender(DropState& st, double t) {
    using namespace Gdiplus;
    if (!st.popup || !st.mem || !st.bits) return;
    Bitmap bmp(st.sw, st.sh, st.sw * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(st.bits));
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);   // grayscale: ClearType is not valid on a transparent surface
    g.Clear(Color(0, 0, 0, 0));
    const float p = st.openT.value(t);
    const REAL W = static_cast<REAL>(st.sw), H = static_cast<REAL>(st.sh), ih = static_cast<REAL>(dropItemH()), pad = static_cast<REAL>(dropPad());
    const REAL hv = std::max(2.0f, H * p);   // the curtain: the panel grows from the face and uncovers the rows
    const RectF panel(0.5f, st.up ? H - hv + 0.5f : 0.5f, W - 1.0f, hv - 1.0f);
    GraphicsPath path;
    roundPath(path, panel, static_cast<REAL>(S(8)));
    SolidBrush bg(col(kRaised));
    g.FillPath(&bg, &path);
    const GraphicsState saved = g.Save();
    g.SetClip(&path, CombineModeIntersect);
    const float scroll = st.scrollY.value(t), hotY = st.hotY.value(t), hotA = st.hotA.value(t);
    if (hotA > 0.01f) {
        SolidBrush pill(col(kTrack, static_cast<BYTE>(255.0f * std::min(1.0f, hotA))));
        fillRound(g, RectF(pad, pad + (hotY - scroll) * ih, W - 2 * pad, ih), static_cast<REAL>(S(6)), pill);
    }
    const int n = dropCount(st), rows = dropRows(st);
    const REAL gutter = n > rows ? static_cast<REAL>(S(10)) : 0.0f;
    const Font font = mkFont(S(12));
    StringFormat sf(StringFormatFlagsNoWrap);
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    SolidBrush text(col(kText)), mark(col(kPaper));
    if (n == 0) {
        drawText(g, L"No items", RectF(pad + static_cast<REAL>(S(12)), pad, W, ih), font, kMuted);
    }
    for (int i = std::max(0, static_cast<int>(std::floor(scroll))); i < n && i <= static_cast<int>(std::ceil(scroll)) + rows; ++i) {
        const REAL y = pad + (static_cast<REAL>(i) - scroll) * ih;
        if (y > H || y + ih < 0) continue;
        if (i == st.sel) fillRound(g, RectF(pad + static_cast<REAL>(S(4)), y + ih * 0.3f, static_cast<REAL>(S(3)), ih * 0.4f), 1.5f, mark);
        g.DrawString(st.items[static_cast<size_t>(i)].text.c_str(), -1, &font,
                     RectF(pad + static_cast<REAL>(S(16)), y, W - 2 * pad - static_cast<REAL>(S(16)) - gutter, ih), &sf, &text);
    }
    if (n > rows) {   // a thin scroll thumb
        const REAL trackH = H - 2 * pad, thumbH = std::max(static_cast<REAL>(S(16)), trackH * static_cast<REAL>(rows) / static_cast<REAL>(n));
        const REAL k = (n - rows) > 0 ? std::clamp(scroll / static_cast<REAL>(n - rows), 0.0f, 1.0f) : 0.0f;
        SolidBrush thumb(col(kMuted, 150));
        fillRound(g, RectF(W - static_cast<REAL>(S(8)), pad + (trackH - thumbH) * k, static_cast<REAL>(S(3)), thumbH), 1.5f, thumb);
    }
    g.Restore(saved);
    strokeRound(g, panel, static_cast<REAL>(S(8)), kLine);
    GdiFlush();
    POINT dst{st.sx, st.sy}, src{0, 0};
    SIZE sz{st.sw, st.sh};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, static_cast<BYTE>(255.0f * std::clamp(p * 2.2f, 0.0f, 1.0f)), AC_SRC_ALPHA};
    UpdateLayeredWindow(st.popup, nullptr, &dst, &sz, st.mem, &src, 0, &bf, ULW_ALPHA);
}

inline LRESULT CALLBACK dropListProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;   // the face has the mouse captured; the list never takes input
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

inline void dropFreeSurface(DropState& st) {
    if (st.mem) { SelectObject(st.mem, st.oldBmp); DeleteDC(st.mem); st.mem = nullptr; }
    if (st.dib) { DeleteObject(st.dib); st.dib = nullptr; }
    st.bits = nullptr;
}
inline void dropHide(DropState& st) {
    if (st.popup) ShowWindow(st.popup, SW_HIDE);
    dropFreeSurface(st);
}

// Starts frames for this control if it is not getting them already, and draws one right now.
inline void dropWake(HWND h, DropState& st) {
    if (st.subscribed) return;   // the display's next frame picks the change up
    st.subscribed = true;
    g_dropStats = DropStats{};
    FrameClock::get().subscribe(h);
    PostMessageW(h, kFrameMsg, 0, 0);
}
inline void dropRepaintFace(HWND h) { RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW); }

// One display frame: advance nothing (the tweens read the clock), just draw what the clock says, then go idle when still.
inline void dropFrame(HWND h, DropState& st) {
    FrameClock::get().ack(h);
    const double t = nowMs();
    if (st.subscribed) g_dropStats.frame(t);
    if (st.open && !st.byKey && !st.scrollY.done(t)) {   // a scroll moves rows under a still pointer (a pointer that merely rests there does not pick a row)
        const int row = dropRowAt(st, st.mouse, t);
        if (row != st.hot && row >= 0) {
            st.hot = row;
            if (st.hotA.value(t) < 0.05f) st.hotY.jump(static_cast<float>(row));
            else st.hotY.go(t, static_cast<float>(row), kGlideMs);
            st.hotA.go(t, 1.0f, kGlideMs);
        }
    }
    if (st.popup && st.mem) dropRender(st, t);
    dropRepaintFace(h);
    const bool moving = !st.openT.done(t) || !st.hotY.done(t) || !st.hotA.done(t) || !st.scrollY.done(t) || !st.faceHotT.done(t);
    if (!moving) {
        if (st.subscribed) { st.subscribed = false; FrameClock::get().unsubscribe(h); }
        if (!st.open) dropHide(st);
    }
}

inline void dropNotify(HWND h, UINT code) {
    SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), code), reinterpret_cast<LPARAM>(h));
}
inline void dropSetSelection(HWND h, DropState& st, int i) {
    st.sel = (i >= 0 && i < dropCount(st)) ? i : -1;
    SetWindowTextW(h, st.sel >= 0 ? st.items[static_cast<size_t>(st.sel)].text.c_str() : L"");   // also what a screen reader reads
    InvalidateRect(h, nullptr, FALSE);
}

inline void dropOpen(HWND h, DropState& st) {
    using namespace Gdiplus;
    if (st.open || dropCount(st) == 0 || !IsWindowEnabled(h)) return;
    const double t = nowMs();
    RECT fr;
    GetWindowRect(h, &fr);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    const int rows = dropRows(st);
    const int fullH = rows * dropItemH() + 2 * dropPad(), gap = S(4);
    const int below = mi.rcWork.bottom - fr.bottom - gap, above = fr.top - mi.rcWork.top - gap;
    const bool up = below < fullH && above > below;
    const int newW = fr.right - fr.left;
    if (st.dib && (st.sw != newW || st.sh != fullH)) dropFreeSurface(st);
    st.sw = newW;
    st.sh = fullH;
    st.sx = fr.left;
    st.up = up;
    st.sy = up ? fr.top - gap - fullH : fr.bottom + gap;
    if (!st.dib) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = st.sw;
        bi.bmiHeader.biHeight = -st.sh;   // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        st.dib = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &st.bits, nullptr, 0);
        st.mem = CreateCompatibleDC(nullptr);
        st.oldBmp = SelectObject(st.mem, st.dib);
    }
    if (!st.popup)
        st.popup = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TRANSPARENT, kDropListClass, L"",
                                   WS_POPUP, st.sx, st.sy, st.sw, st.sh, GetAncestor(h, GA_ROOT), nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!st.popup || !st.dib) return;
    st.open = true;
    st.byKey = false;
    st.hot = st.sel;
    st.first = dropFirstRow(st.first, st.sel, rows, dropCount(st));
    st.scrollY.jump(static_cast<float>(st.first));
    st.hotY.jump(static_cast<float>(std::max(0, st.sel)));
    st.hotA.jump(st.sel >= 0 ? 1.0f : 0.0f);
    st.openT.go(t, 1.0f, kOpenMs);
    GetCursorPos(&st.mouse);
    dropRender(st, t);   // first frame before it is shown, so it never flashes empty
    ShowWindow(st.popup, SW_SHOWNOACTIVATE);
    SetCapture(h);
    dropWake(h, st);
}
inline void dropClose(HWND h, DropState& st) {
    if (!st.open) return;
    st.open = false;
    st.pressOpened = false;
    st.openT.go(nowMs(), 0.0f, kCloseMs);
    if (GetCapture() == h) ReleaseCapture();
    dropWake(h, st);
}
inline void dropCommit(HWND h, DropState& st, int i) {
    if (i >= 0 && i < dropCount(st)) {
        const bool changed = i != st.sel;
        dropSetSelection(h, st, i);
        dropClose(h, st);
        if (changed) dropNotify(h, CBN_SELCHANGE);
        else dropNotify(h, CBN_SELENDOK);
    } else {
        dropClose(h, st);
    }
}

// Moves the highlight (open) to row i, scrolling just enough to show it.
inline void dropHighlight(HWND h, DropState& st, int i, bool fromKey) {
    const double t = nowMs();
    st.byKey = fromKey;
    if (i == st.hot) return;
    st.hot = i;
    if (i < 0) { st.hotA.go(t, 0.0f, kGlideMs); dropWake(h, st); return; }
    if (st.hotA.value(t) < 0.05f) st.hotY.jump(static_cast<float>(i));
    else st.hotY.go(t, static_cast<float>(i), kGlideMs);
    st.hotA.go(t, 1.0f, kGlideMs);
    const int first = dropFirstRow(st.first, i, dropRows(st), dropCount(st));
    if (first != st.first) { st.first = first; st.scrollY.go(t, static_cast<float>(first), kScrollMs); }
    dropWake(h, st);
}

inline int dropTypeAhead(DropState& st, wchar_t ch, int from) {
    const double t = nowMs();
    if (t - st.typedAt > 900.0) st.typed.clear();
    st.typedAt = t;
    st.typed.push_back(static_cast<wchar_t>(std::towlower(ch)));
    const int n = dropCount(st);
    // Repeating one letter walks through the items that start with it; a longer prefix narrows the search.
    const bool same = st.typed.size() > 1 && std::all_of(st.typed.begin(), st.typed.end(), [&](wchar_t c) { return c == st.typed[0]; });
    const std::wstring key = same ? st.typed.substr(0, 1) : st.typed;
    for (int k = 0; k < n; ++k) {
        const int i = ((same || st.typed.size() == 1 ? from + 1 : from) + k + n) % n;
        std::wstring s = st.items[static_cast<size_t>(i)].text;
        std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (s.compare(0, key.size(), key) == 0) return i;
    }
    return -1;
}

inline void dropMouse(HWND h, DropState& st, LPARAM l) {
    POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
    ClientToScreen(h, &p);
    // Windows sends a move for a resting pointer when the list appears or a key is pressed: that is not the user choosing a row.
    const bool moved = p.x != st.mouse.x || p.y != st.mouse.y;
    st.mouse = p;
    if (!st.open || !moved) return;
    st.byKey = false;
    const int row = dropRowAt(st, p, nowMs());
    if (row >= 0) dropHighlight(h, st, row, false);   // outside the list the highlight stays where it was
}

inline LRESULT CALLBACK dropProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    DropState* st = dropOf(h);
    switch (m) {
        case WM_NCCREATE: SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new DropState)); return DefWindowProcW(h, m, w, l);
        case WM_NCDESTROY:
            if (st) {
                FrameClock::get().unsubscribe(h);
                if (st->popup) DestroyWindow(st->popup);
                dropFreeSurface(*st);
                delete st;
            }
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            return DefWindowProcW(h, m, w, l);
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); dropPaintFace(h, dc); EndPaint(h, &ps); return 0; }
        case WM_PRINTCLIENT: dropPaintFace(h, reinterpret_cast<HDC>(w)); return 0;
        case WM_SETFONT: return 0;   // drawn with the kit's own font
        case kFrameMsg: if (st) dropFrame(h, *st); return 0;

        // -- the CB_* messages of the system combo box that the window uses --
        case CB_RESETCONTENT: if (st) { st->items.clear(); st->hot = -1; st->first = 0; dropSetSelection(h, *st, -1); } return 0;
        case CB_ADDSTRING:
            if (!st) return CB_ERR;
            st->items.push_back({reinterpret_cast<const wchar_t*>(l), 0});
            return static_cast<LRESULT>(st->items.size() - 1);
        case CB_SETITEMDATA: if (!st || w >= st->items.size()) return CB_ERR; st->items[w].data = static_cast<int>(l); return 0;
        case CB_GETITEMDATA: if (!st || w >= st->items.size()) return CB_ERR; return st->items[w].data;
        case CB_GETCOUNT: return st ? static_cast<LRESULT>(st->items.size()) : 0;
        case CB_GETCURSEL: return st ? st->sel : CB_ERR;
        case CB_SETCURSEL:
            if (!st) return CB_ERR;
            dropSetSelection(h, *st, static_cast<int>(static_cast<INT_PTR>(w)));
            if (st->open) dropHighlight(h, *st, st->sel, true);
            return st->sel >= 0 ? st->sel : CB_ERR;
        case CB_GETDROPPEDSTATE: return st && st->open;
        case CB_SHOWDROPDOWN: if (st) { if (w) dropOpen(h, *st); else dropClose(h, *st); } return TRUE;

        // -- pointer --
        case WM_MOUSEMOVE:
            if (!st) return 0;
            dropMouse(h, *st, l);
            if (!st->faceHot && IsWindowEnabled(h)) {
                st->faceHot = true;
                st->faceHotT.go(nowMs(), 1.0f, kFaceHotMs);
                TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0};
                TrackMouseEvent(&te);
                dropWake(h, *st);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (st && st->faceHot) { st->faceHot = false; st->faceHotT.go(nowMs(), 0.0f, kFaceHotMs); dropWake(h, *st); }
            return 0;
        case WM_LBUTTONDOWN:
            if (!st || !IsWindowEnabled(h)) return 0;
            SetFocus(h);
            if (!st->open) { dropOpen(h, *st); st->pressOpened = st->open; return 0; }
            dropMouse(h, *st, l);
            {
                const int row = dropRowAt(*st, st->mouse, nowMs());
                if (row >= 0) dropCommit(h, *st, row);
                else dropClose(h, *st);   // on the face (toggles) or anywhere outside
            }
            return 0;
        case WM_LBUTTONUP:
            // Press on the face, drag to a row and let go: picks it, like the system combo box. A plain click stays open.
            if (st && st->open && st->pressOpened) {
                st->pressOpened = false;
                dropMouse(h, *st, l);
                const int row = dropRowAt(*st, st->mouse, nowMs());
                if (row >= 0) dropCommit(h, *st, row);
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (st && st->open && dropCount(*st) > dropRows(*st)) {
                const int notches = GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA;
                const int maxFirst = dropCount(*st) - dropRows(*st);
                st->first = std::clamp(st->first - notches * 2, 0, maxFirst);
                st->scrollY.go(nowMs(), static_cast<float>(st->first), kScrollMs);
                st->byKey = false;
                dropWake(h, *st);
                return 0;
            }
            break;
        case WM_CAPTURECHANGED: case WM_CANCELMODE: if (st && st->open) dropClose(h, *st); return 0;

        // -- keyboard --
        case WM_GETDLGCODE: return st && st->open ? DLGC_WANTALLKEYS : (DLGC_WANTARROWS | DLGC_WANTCHARS);
        case WM_SETFOCUS: if (st) { st->focus = true; InvalidateRect(h, nullptr, FALSE); } return 0;
        case WM_KILLFOCUS:
            if (st) { st->focus = false; dropClose(h, *st); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        case WM_ENABLE:
            if (st && !w) dropClose(h, *st);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_KEYDOWN: {
            if (!st) break;
            const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            const int n = dropCount(*st), rows = dropRows(*st);
            if (!st->open) {
                if (w == VK_F4 || w == VK_SPACE || (alt && (w == VK_DOWN || w == VK_UP))) { dropOpen(h, *st); return 0; }
                int to = -2;
                if (w == VK_DOWN || w == VK_RIGHT) to = stepSelection(st->sel, +1, n);
                else if (w == VK_UP || w == VK_LEFT) to = stepSelection(st->sel, -1, n);
                else if (w == VK_HOME) to = n > 0 ? 0 : -1;
                else if (w == VK_END) to = n - 1;
                if (to == -2) break;
                if (to >= 0 && to != st->sel) { dropSetSelection(h, *st, to); dropNotify(h, CBN_SELCHANGE); }
                return 0;
            }
            switch (w) {
                case VK_ESCAPE: dropClose(h, *st); return 0;
                case VK_F4: dropClose(h, *st); return 0;
                case VK_RETURN: case VK_SPACE: dropCommit(h, *st, st->hot); return 0;
                case VK_DOWN: dropHighlight(h, *st, stepSelection(st->hot, +1, n), true); return 0;
                case VK_UP:
                    if (alt) dropClose(h, *st);
                    else dropHighlight(h, *st, stepSelection(st->hot, -1, n), true);
                    return 0;
                case VK_NEXT: dropHighlight(h, *st, stepSelection(st->hot, +rows, n), true); return 0;
                case VK_PRIOR: dropHighlight(h, *st, stepSelection(st->hot, -rows, n), true); return 0;
                case VK_HOME: dropHighlight(h, *st, n > 0 ? 0 : -1, true); return 0;
                case VK_END: dropHighlight(h, *st, n - 1, true); return 0;
                case VK_TAB: {
                    dropClose(h, *st);
                    if (HWND next = GetNextDlgTabItem(GetParent(h), h, (GetKeyState(VK_SHIFT) & 0x8000) != 0)) SetFocus(next);
                    return 0;
                }
                default: break;
            }
            break;
        }
        case WM_CHAR:
            if (st && w >= 0x20 && dropCount(*st) > 0) {
                const int i = dropTypeAhead(*st, static_cast<wchar_t>(w), st->open ? st->hot : st->sel);
                if (i >= 0) {
                    if (st->open) dropHighlight(h, *st, i, true);
                    else if (i != st->sel) { dropSetSelection(h, *st, i); dropNotify(h, CBN_SELCHANGE); }
                }
                return 0;
            }
            break;
        default: break;
    }
    return DefWindowProcW(h, m, w, l);
}

inline void registerDrop(HINSTANCE hi) {
    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32649));   // IDC_HAND
    wc.lpfnWndProc = &dropProc;
    wc.lpszClassName = kDropClass;
    RegisterClassExW(&wc);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));   // IDC_ARROW
    wc.lpfnWndProc = &dropListProc;
    wc.lpszClassName = kDropListClass;
    RegisterClassExW(&wc);
}

} // namespace maxxdsp::tools::ui
