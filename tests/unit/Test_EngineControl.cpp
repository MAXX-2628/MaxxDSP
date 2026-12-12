#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/EngineControl.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <random>
#include <thread>

using namespace maxxdsp::tools;

namespace {

struct Rig {
    std::atomic<float> crossover{100.0f}, kneeQ{0.7071f}, eqGain{6.0f}, eqFreq{75.0f}, eqQ{0.707f}, wooferGain{6.0f},
        aux1Gain{0.0f}, aux1Bass{0.0f}, aux1Treble{0.0f}, master{0.0f}, rumbleFreq{30.0f}, punch{0.0f};
    std::atomic<bool> aux1Muted{false}, aux2Muted{false}, satHp{true}, phase{false}, tone{false}, rumble{true};
    std::atomic<int> slope{4}, profile{1}, target1{-1}, target2{-1};
    std::atomic<uint8_t> mode{0};
    std::atomic<bool> reconfig{false};
    maxxdsp::routing::ModuleChain modules{48000.0f};
    std::mutex mtx;
    std::atomic<int> nWoofer{0}, nRumble{0}, nPunch{0}, nTone{0};
    std::array<float, 3> meterVals{-12.0f, -20.0f, -30.0f};
    EngineControl ctl;

    explicit Rig(std::vector<DeviceInfo> devs = {})
        : ctl(EngineRefs{crossover, kneeQ, eqGain, eqFreq, eqQ, wooferGain, aux1Gain, aux1Bass, aux1Treble, master,
                         rumbleFreq, punch, aux1Muted, aux2Muted, satHp, phase, tone, rumble, slope, profile, mode,
                         target1, target2, reconfig, modules, mtx,
                         [this] { ++nWoofer; }, [this] { ++nRumble; }, [this] { ++nPunch; }, [this] { ++nTone; },
                         [this] { return meterVals; }, [] { return 1; }, [] { return 2; }, std::move(devs)}) {}
};

} // namespace

TEST(EngineControl, SetValueClampsToSpecRange) {
    Rig r;
    r.ctl.setValue(Ctl::Crossover, 5.0f);
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::Crossover), 30.0f, 1e-6f);
    EXPECT_EQ(r.nWoofer.load(), 1);
    r.ctl.setValue(Ctl::MasterGain, 99.0f);
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::MasterGain), 6.0f, 1e-6f);
}

TEST(EngineControl, IgnoresNonFiniteValues) {
    Rig r;
    r.ctl.setValue(Ctl::CompRatio, NAN);
    r.ctl.setValue(Ctl::Aux1Gain, INFINITY);
    const Snapshot s = r.ctl.status();
    EXPECT_NEAR(snapshotValue(s, Ctl::CompRatio), 3.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::Aux1Gain), 0.0f, 1e-6f);
    EXPECT_TRUE(std::isfinite(r.modules.compRatio()));
}

TEST(EngineControl, WooferGainUnmutesWoofer) {
    Rig r;
    r.ctl.setToggle(Toggle::Aux2Mute, true);
    r.ctl.setValue(Ctl::WooferGain, 3.0f);
    const Snapshot s = r.ctl.status();
    EXPECT_FALSE(s.aux2Muted);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferGain), 3.0f, 1e-6f);
}

TEST(EngineControl, Aux1GainUnmutesAux1) {
    Rig r;
    r.ctl.setToggle(Toggle::Aux1Mute, true);
    r.ctl.setValue(Ctl::Aux1Gain, -6.0f);
    const Snapshot s = r.ctl.status();
    EXPECT_FALSE(s.aux1Muted);
    EXPECT_NEAR(snapshotValue(s, Ctl::Aux1Gain), -6.0f, 1e-6f);
}

TEST(EngineControl, ToneControlsRebuildFilters) {
    Rig r;
    r.ctl.setValue(Ctl::Aux1Bass, 4.0f);
    EXPECT_EQ(r.nTone.load(), 1);
    r.ctl.setValue(Ctl::Aux1Treble, -3.0f);
    EXPECT_EQ(r.nTone.load(), 2);
    r.ctl.setValue(Ctl::BassBoost, 6.0f);
    EXPECT_EQ(r.nPunch.load(), 1);
    r.ctl.setValue(Ctl::AntiRumbleFreq, 40.0f);
    EXPECT_EQ(r.nRumble.load(), 1);
}

TEST(EngineControl, ModuleControlsReachModuleChain) {
    Rig r;
    r.ctl.setValue(eqBand(3), 4.5f);
    r.ctl.setValue(Ctl::DynBassFreq, 90.0f);
    r.ctl.setValue(Ctl::DynBassIntensity, 0.6f);
    r.ctl.setValue(Ctl::CompThreshold, -20.0f);
    r.ctl.setValue(Ctl::CompMakeup, 5.0f);
    r.ctl.setValue(Ctl::ConvWetDry, 0.7f);
    EXPECT_NEAR(r.modules.eqBandGain(3), 4.5f, 1e-5f);
    EXPECT_NEAR(r.modules.dynamicBassFreq(), 90.0f, 1e-5f);
    EXPECT_NEAR(r.modules.dynamicBassIntensity(), 0.6f, 1e-5f);
    EXPECT_NEAR(r.modules.compThreshold(), -20.0f, 1e-5f);
    EXPECT_NEAR(r.modules.compMakeup(), 5.0f, 1e-5f);
    EXPECT_NEAR(r.modules.convolverWetDry(), 0.7f, 1e-5f);
    r.ctl.setToggle(Toggle::Comp, false);
    EXPECT_FALSE(r.modules.compressorEnabled());
    EXPECT_FALSE(r.ctl.status().compEnabled);
}

TEST(EngineControl, CompressorSetterKeepsOtherFields) {
    Rig r;
    r.ctl.setValue(Ctl::CompAttack, 30.0f);
    EXPECT_NEAR(r.modules.compAttack(), 30.0f, 1e-5f);
    EXPECT_NEAR(r.modules.compThreshold(), -16.0f, 1e-5f);
    EXPECT_NEAR(r.modules.compRatio(), 3.0f, 1e-5f);
    EXPECT_NEAR(r.modules.compRelease(), 140.0f, 1e-5f);
    EXPECT_NEAR(r.modules.compMakeup(), 2.5f, 1e-5f);
}

TEST(EngineControl, StatusReportsMetersAndModuleState) {
    Rig r;
    const Snapshot s = r.ctl.status();
    EXPECT_NEAR(s.meterIn, -12.0f, 1e-6f);
    EXPECT_NEAR(s.meterAux1, -20.0f, 1e-6f);
    EXPECT_NEAR(s.meterAux2, -30.0f, 1e-6f);
    EXPECT_TRUE(s.meterCompGr <= 0.0f);
    EXPECT_EQ(s.aux1Idx, 1);
    EXPECT_EQ(s.aux2Idx, 2);
    EXPECT_TRUE(s.eqEnabled);
    EXPECT_FALSE(s.convolverEnabled);
}

TEST(EngineControl, ConcurrentSetAndStatusIsSafe) {
    Rig r;
    std::atomic<bool> stop{false};
    std::atomic<bool> inRange{true};
    auto worker = [&](unsigned seed) {
        std::mt19937 rng(seed);
        std::uniform_real_distribution<float> d(-100.0f, 600.0f);
        while (!stop.load()) {
            const Ctl c = static_cast<Ctl>(rng() % static_cast<unsigned>(Ctl::Count));
            r.ctl.setValue(c, d(rng));
            const Snapshot s = r.ctl.status();
            for (int i = 0; i < static_cast<int>(Ctl::Count); ++i) {
                const Spec& sp = spec(static_cast<Ctl>(i));
                const float v = s.values[static_cast<size_t>(i)];
                if (!(v >= sp.min - 1e-3f && v <= sp.max + 1e-3f)) inRange.store(false);
            }
        }
    };
    std::vector<std::thread> th;
    for (unsigned i = 0; i < 4; ++i) th.emplace_back(worker, 100 + i);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    stop.store(true);
    for (auto& t : th) t.join();
    EXPECT_TRUE(inRange.load());
}

TEST(RouterControlSnapshot, SnapshotAccessorsMatchFields) {
    Snapshot s;
    s.values[static_cast<size_t>(Ctl::Crossover)] = 123.0f;
    s.phaseInvert = true;
    EXPECT_NEAR(snapshotValue(s, Ctl::Crossover), 123.0f, 1e-6f);
    EXPECT_TRUE(snapshotToggle(s, Toggle::Phase));
    EXPECT_FALSE(snapshotToggle(s, Toggle::Aux1Mute));
}
