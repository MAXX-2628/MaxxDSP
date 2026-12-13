#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/DropMotion.hpp"

using namespace maxxdsp::tools;

TEST(DropMotion, EasingStartsAtZeroEndsAtOneAndNeverGoesBackwards) {
    EXPECT_NEAR(easeOutCubic(0.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(easeOutCubic(1.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(easeOutCubic(-3.0f), 0.0f, 1e-6f);   // out-of-range input is clamped, not extrapolated
    EXPECT_NEAR(easeOutCubic(7.0f), 1.0f, 1e-6f);
    float prev = 0.0f;
    for (int i = 1; i <= 100; ++i) {
        const float v = easeOutCubic(static_cast<float>(i) / 100.0f);
        EXPECT_TRUE(v >= prev);
        prev = v;
    }
    EXPECT_TRUE(easeOutCubic(0.5f) > 0.5f);   // "out": most of the travel happens early, then it settles
}

TEST(DropMotion, TweenFollowsTheClockNotTheFrameCount) {
    Tween t;
    t.go(1000.0, 1.0f, 200.0);
    EXPECT_NEAR(t.value(1000.0), 0.0f, 1e-6f);
    EXPECT_NEAR(t.value(1200.0), 1.0f, 1e-6f);
    EXPECT_NEAR(t.value(9999.0), 1.0f, 1e-6f);
    EXPECT_NEAR(t.value(1100.0), easeOutCubic(0.5f), 1e-5f);   // a late frame lands where the time says, so a slow frame never slows the motion
    EXPECT_FALSE(t.done(1199.0));
    EXPECT_TRUE(t.done(1200.0));
}

TEST(DropMotion, ReversingMidFlightContinuesFromWhereItIsSoNothingJumps) {
    Tween t;
    t.go(0.0, 1.0f, 200.0);
    const float at = t.value(60.0);
    EXPECT_TRUE(at > 0.0f && at < 1.0f);
    t.go(60.0, 0.0, 200.0);   // closed again before it finished opening
    EXPECT_NEAR(t.value(60.0), at, 1e-6f);
    EXPECT_NEAR(t.value(260.0), 0.0f, 1e-6f);
    EXPECT_TRUE(t.value(100.0) < at);   // and it heads back, monotonically
}

TEST(DropMotion, ZeroDurationJumpsStraightToTheTarget) {
    Tween t;
    t.go(5.0, 1.0f, 0.0);
    EXPECT_NEAR(t.value(5.0), 1.0f, 1e-6f);
    EXPECT_TRUE(t.done(5.0));
}

TEST(DropMotion, ListShowsAtMostMaxRowsAndAtLeastOne) {
    EXPECT_EQ(dropVisibleRows(3, 8), 3);
    EXPECT_EQ(dropVisibleRows(30, 8), 8);
    EXPECT_EQ(dropVisibleRows(0, 8), 1);   // an empty list still draws a row (its "no items" line)
}

TEST(DropMotion, ScrollKeepsTheSelectionInViewAndNeverOverscrolls) {
    // 20 items, 8 visible: first row can be 0..12
    EXPECT_EQ(dropFirstRow(0, 3, 8, 20), 0);     // already visible: unchanged
    EXPECT_EQ(dropFirstRow(0, 10, 8, 20), 3);    // selection below the window: scroll just enough to show it at the bottom
    EXPECT_EQ(dropFirstRow(12, 2, 8, 20), 2);    // selection above the window: scroll up to it
    EXPECT_EQ(dropFirstRow(5, 19, 8, 20), 12);   // the last item never scrolls past the end
    EXPECT_EQ(dropFirstRow(50, 0, 8, 20), 0);    // a stale first row is clamped
    EXPECT_EQ(dropFirstRow(4, -1, 8, 20), 4);    // no selection: leave the view alone
    EXPECT_EQ(dropFirstRow(2, 1, 8, 3), 0);      // list shorter than the window: always from the top
}

TEST(DropMotion, ArrowKeysClampAtTheEndsInsteadOfWrapping) {
    EXPECT_EQ(stepSelection(0, +1, 5), 1);
    EXPECT_EQ(stepSelection(4, +1, 5), 4);
    EXPECT_EQ(stepSelection(0, -1, 5), 0);
    EXPECT_EQ(stepSelection(-1, +1, 5), 0);    // nothing selected: Down picks the first
    EXPECT_EQ(stepSelection(-1, -1, 5), 4);    // nothing selected: Up picks the last
    EXPECT_EQ(stepSelection(2, +100, 5), 4);   // PageDown / End style jumps
    EXPECT_EQ(stepSelection(2, -100, 5), 0);
    EXPECT_EQ(stepSelection(0, +1, 0), -1);    // empty list
}
