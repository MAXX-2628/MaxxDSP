#pragma once

#include <algorithm>

// The arithmetic behind the custom dropdown: easing, a tween that follows the clock, scrolling and arrow keys.
// No Windows types, so it is unit-tested. Time is in milliseconds from any steady clock.

namespace maxxdsp::tools {

// Fast start, long soft landing; input is clamped to 0..1.
inline float easeOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const float u = 1.0f - t;
    return 1.0f - u * u * u;
}

// A value moving to a target over a fixed time. It reads the clock, never counts frames, so a slow frame lands where
// the time says it should and the motion keeps its duration. go() starts from where the value is *now*, so reversing
// an animation half way (open, then close) continues smoothly instead of jumping.
struct Tween {
    float from = 0.0f, to = 0.0f;
    double start = 0.0, duration = 0.0;

    float value(double now) const {
        if (duration <= 0.0 || now >= start + duration) return to;
        if (now <= start) return from;
        return from + (to - from) * easeOutCubic(static_cast<float>((now - start) / duration));
    }
    bool done(double now) const { return duration <= 0.0 || now >= start + duration; }
    void go(double now, float target, double durationMs) {
        from = value(now);
        to = target;
        start = now;
        duration = durationMs;
    }
    void jump(float v) { from = to = v; duration = 0.0; }
};

// Rows the list shows at once (at least one, so an empty list still has room for its "no items" line).
inline int dropVisibleRows(int count, int maxRows) { return std::max(1, std::min(count, maxRows)); }

// The first visible row after the selection moved: just enough scrolling to show it, never past the end.
inline int dropFirstRow(int first, int sel, int rows, int count) {
    const int maxFirst = std::max(0, count - rows);
    first = std::clamp(first, 0, maxFirst);
    if (sel < 0 || sel >= count) return first;
    if (sel < first) first = sel;
    else if (sel >= first + rows) first = sel - rows + 1;
    return std::clamp(first, 0, maxFirst);
}

// Arrow / Page / Home / End: clamps at the ends. With nothing selected, forward picks the first and back the last.
inline int stepSelection(int cur, int delta, int count) {
    if (count <= 0) return -1;
    if (cur < 0 || cur >= count) return delta >= 0 ? 0 : count - 1;
    return std::clamp(cur + delta, 0, count - 1);
}

} // namespace maxxdsp::tools
