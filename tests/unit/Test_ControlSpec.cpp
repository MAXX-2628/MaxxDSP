#include "../framework/TestFramework.hpp"
#include "../../src/routing/ModuleChain.hpp"
#include "../../tools/aux_router/ControlSpec.hpp"

#include <cmath>

using namespace maxxdsp::tools;

TEST(ControlSpec, TableOrderMatchesEnum) {
    for (int i = 0; i < static_cast<int>(Ctl::Count); ++i) {
        const Spec& s = spec(static_cast<Ctl>(i));
        EXPECT_TRUE(s.id == static_cast<Ctl>(i));
        EXPECT_TRUE(s.min < s.max);
        EXPECT_TRUE(s.step > 0.0f);
        EXPECT_TRUE(s.def >= s.min && s.def <= s.max);
    }
}

TEST(ControlSpec, ModuleRangesMatchModuleChain) {
    using maxxdsp::routing::ModuleChain;
    ModuleChain m(48000.0f);
    struct Case { Ctl c; void (*set)(ModuleChain&, float); float (*get)(const ModuleChain&); };
    const Case cases[] = {
        {Ctl::DynBassFreq, [](ModuleChain& m, float v) { m.setDynamicBass(v, m.dynamicBassIntensity()); },
                           [](const ModuleChain& m) { return m.dynamicBassFreq(); }},
        {Ctl::DynBassIntensity, [](ModuleChain& m, float v) { m.setDynamicBass(m.dynamicBassFreq(), v); },
                                [](const ModuleChain& m) { return m.dynamicBassIntensity(); }},
        {Ctl::CompThreshold, [](ModuleChain& m, float v) { m.setCompressor(v, m.compRatio(), m.compAttack(), m.compRelease(), m.compMakeup()); },
                             [](const ModuleChain& m) { return m.compThreshold(); }},
        {Ctl::CompRatio, [](ModuleChain& m, float v) { m.setCompressor(m.compThreshold(), v, m.compAttack(), m.compRelease(), m.compMakeup()); },
                         [](const ModuleChain& m) { return m.compRatio(); }},
        {Ctl::CompAttack, [](ModuleChain& m, float v) { m.setCompressor(m.compThreshold(), m.compRatio(), v, m.compRelease(), m.compMakeup()); },
                          [](const ModuleChain& m) { return m.compAttack(); }},
        {Ctl::CompRelease, [](ModuleChain& m, float v) { m.setCompressor(m.compThreshold(), m.compRatio(), m.compAttack(), v, m.compMakeup()); },
                           [](const ModuleChain& m) { return m.compRelease(); }},
        {Ctl::CompMakeup, [](ModuleChain& m, float v) { m.setCompressor(m.compThreshold(), m.compRatio(), m.compAttack(), m.compRelease(), v); },
                          [](const ModuleChain& m) { return m.compMakeup(); }},
        {Ctl::ConvWetDry, [](ModuleChain& m, float v) { m.setConvolverWetDry(v); },
                          [](const ModuleChain& m) { return m.convolverWetDry(); }},
    };
    for (const auto& k : cases) {
        const Spec& s = spec(k.c);
        k.set(m, s.min - 1000.0f);
        EXPECT_NEAR(k.get(m), s.min, 1e-4f);
        k.set(m, s.max + 1000.0f);
        EXPECT_NEAR(k.get(m), s.max, 1e-4f);
    }
    for (size_t b = 0; b < 10; ++b) {
        const Spec& s = spec(eqBand(b));
        m.setEqBandGain(b, s.min - 1000.0f);
        EXPECT_NEAR(m.eqBandGain(b), s.min, 1e-4f);
        m.setEqBandGain(b, s.max + 1000.0f);
        EXPECT_NEAR(m.eqBandGain(b), s.max, 1e-4f);
    }
    m.restoreDefaults();
    EXPECT_NEAR(m.dynamicBassFreq(), spec(Ctl::DynBassFreq).def, 1e-4f);
    EXPECT_NEAR(m.dynamicBassIntensity(), spec(Ctl::DynBassIntensity).def, 1e-4f);
    EXPECT_NEAR(m.compThreshold(), spec(Ctl::CompThreshold).def, 1e-4f);
    EXPECT_NEAR(m.compRatio(), spec(Ctl::CompRatio).def, 1e-4f);
    EXPECT_NEAR(m.compAttack(), spec(Ctl::CompAttack).def, 1e-4f);
    EXPECT_NEAR(m.compRelease(), spec(Ctl::CompRelease).def, 1e-4f);
    EXPECT_NEAR(m.compMakeup(), spec(Ctl::CompMakeup).def, 1e-4f);
    EXPECT_NEAR(m.convolverWetDry(), spec(Ctl::ConvWetDry).def, 1e-4f);
    EXPECT_NEAR(m.eqBandGain(0), spec(Ctl::EqBand0).def, 1e-4f);
}

TEST(ControlSpec, ClampValueClampsAndRejectsNonFinite) {
    EXPECT_NEAR(clampValue(Ctl::Crossover, 5.0f), 30.0f, 1e-6f);
    EXPECT_NEAR(clampValue(Ctl::Crossover, 9999.0f), 400.0f, 1e-6f);
    EXPECT_NEAR(clampValue(Ctl::Crossover, NAN), 100.0f, 1e-6f);
    EXPECT_NEAR(clampValue(Ctl::Crossover, INFINITY), 100.0f, 1e-6f);
}

TEST(ControlSpec, SliderMappingRoundTrips) {
    for (int i = 0; i < static_cast<int>(Ctl::Count); ++i) {
        const Ctl c = static_cast<Ctl>(i);
        const Spec& s = spec(c);
        EXPECT_NEAR(valueFromPos(c, sliderPos(c, s.def)), s.def, s.step * 0.51f);
        EXPECT_EQ(sliderPos(c, s.min), 0);
        EXPECT_EQ(sliderPos(c, s.max), sliderMax(c));
    }
}

TEST(ControlSpec, FormatsValuesWithUnits) {
    EXPECT_EQ(formatValue(Ctl::Crossover, 100.0f), std::string("100 Hz"));
    EXPECT_EQ(formatValue(Ctl::WooferGain, 6.0f), std::string("+6.0 dB"));
    EXPECT_EQ(formatValue(Ctl::WooferGain, -3.5f), std::string("-3.5 dB"));
    EXPECT_EQ(formatValue(Ctl::DynBassIntensity, 0.45f), std::string("45 %"));
    EXPECT_EQ(formatValue(Ctl::CompRatio, 3.0f), std::string("3.0 : 1"));
}

TEST(ControlSpec, MeterFractionAndDpi) {
    EXPECT_NEAR(meterFraction(-60.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(meterFraction(0.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(meterFraction(-30.0f), 0.5f, 1e-6f);
    EXPECT_NEAR(meterFraction(-200.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(meterFraction(6.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(meterFraction(NAN), 0.0f, 1e-6f);
    EXPECT_EQ(scaleDpi(100, 96), 100);
    EXPECT_EQ(scaleDpi(100, 144), 150);
    EXPECT_EQ(scaleDpi(101, 120), 126);
}

TEST(ControlSpec, VerticalMappingIsInverted) {
    const Ctl c = Ctl::EqBand0;
    EXPECT_EQ(trackbarPosVertical(c, 15.0f), 0);
    EXPECT_EQ(trackbarPosVertical(c, -15.0f), sliderMax(c));
    for (float v : {-15.0f, -0.5f, 0.0f, 7.5f, 15.0f}) {
        EXPECT_NEAR(valueFromTrackbarVertical(c, trackbarPosVertical(c, v)), v, 1e-4f);
    }
}

TEST(ControlSpec, CompPresetsStayInsideRanges) {
    EXPECT_EQ(kCompPresets.size(), static_cast<size_t>(3));
    EXPECT_EQ(std::string(kCompPresets[0].name), std::string("Mix Glue"));
    EXPECT_EQ(std::string(kCompPresets[1].name), std::string("Punchy Slam"));
    EXPECT_EQ(std::string(kCompPresets[2].name), std::string("Gentle Leveler"));
    EXPECT_NEAR(kCompPresets[1].makeup, 3.5f, 1e-6f);
    for (const auto& p : kCompPresets) {
        EXPECT_NEAR(clampValue(Ctl::CompThreshold, p.threshold), p.threshold, 1e-6f);
        EXPECT_NEAR(clampValue(Ctl::CompRatio, p.ratio), p.ratio, 1e-6f);
        EXPECT_NEAR(clampValue(Ctl::CompAttack, p.attack), p.attack, 1e-6f);
        EXPECT_NEAR(clampValue(Ctl::CompRelease, p.release), p.release, 1e-6f);
        EXPECT_NEAR(clampValue(Ctl::CompMakeup, p.makeup), p.makeup, 1e-6f);
    }
}

TEST(ControlSpec, NudgeMovesOneStepAndStopsAtTheEnds) {
    EXPECT_NEAR(nudged(Ctl::Crossover, 100.0f, +1), 101.0f, 1e-4f);
    EXPECT_NEAR(nudged(Ctl::Crossover, 100.0f, -1), 99.0f, 1e-4f);
    EXPECT_NEAR(nudged(Ctl::Crossover, 400.0f, +1), 400.0f, 1e-4f);
    EXPECT_NEAR(nudged(Ctl::Crossover, 30.0f, -1), 30.0f, 1e-4f);
    EXPECT_NEAR(nudged(Ctl::MasterGain, 0.0f, +1), 0.5f, 1e-4f);
    EXPECT_NEAR(nudged(Ctl::DynBassIntensity, 0.45f, +1), 0.46f, 1e-4f);
}

TEST(ControlSpec, NudgeSnapsAnOffGridValueAndIgnoresNaN) {
    EXPECT_NEAR(nudged(Ctl::Crossover, 100.4f, +1), 101.0f, 1e-4f);
    EXPECT_NEAR(nudged(Ctl::Crossover, std::nanf(""), +1), 101.0f, 1e-4f); // NaN counts as the default (100)
}

TEST(ControlSpec, DelayRange) {
    for (Ctl c : {Ctl::Aux1Delay, Ctl::Aux2Delay}) {
        const Spec& s = spec(c);
        EXPECT_NEAR(s.min, 0.0f, 1e-6f);
        EXPECT_NEAR(s.max, 100.0f, 1e-6f);
        EXPECT_NEAR(s.step, 0.5f, 1e-6f);
        EXPECT_NEAR(s.def, 0.0f, 1e-6f);
        EXPECT_EQ(sliderMax(c), 200);
    }
    EXPECT_NEAR(clampValue(Ctl::Aux2Delay, 250.0f), 100.0f, 1e-6f);
    EXPECT_NEAR(clampValue(Ctl::Aux1Delay, -5.0f), 0.0f, 1e-6f);
    EXPECT_EQ(formatValue(Ctl::Aux1Delay, 12.5f), std::string("12.5 ms"));
}
