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
        aux1Gain{0.0f}, aux1Bass{0.0f}, aux1Treble{0.0f}, master{0.0f}, rumbleFreq{30.0f}, punch{0.0f},
        aux1Delay{0.0f}, aux2Delay{0.0f};
    std::atomic<bool> aux1Muted{false}, aux2Muted{false}, satHp{true}, phase{false}, tone{false}, rumble{true};
    std::atomic<int> slope{4}, profile{1}, target1{-1}, target2{-1};
    std::atomic<uint8_t> mode{0};
    std::atomic<bool> reconfig{false};
    maxxdsp::routing::ModuleChain modules{48000.0f};
    std::mutex mtx;
    std::atomic<int> nWoofer{0}, nRumble{0}, nPunch{0}, nTone{0};
    std::array<float, 3> meterVals{-12.0f, -20.0f, -30.0f};
    std::atomic<bool> driver{false};
    EngineControl ctl;

    explicit Rig(std::vector<DeviceInfo> devs = {}, DelayTools tools = {})
        : ctl(EngineRefs{crossover, kneeQ, eqGain, eqFreq, eqQ, wooferGain, aux1Gain, aux1Bass, aux1Treble, master,
                         rumbleFreq, punch, aux1Delay, aux2Delay, aux1Muted, aux2Muted, satHp, phase, tone, rumble, slope, profile, mode,
                         target1, target2, reconfig, modules, mtx,
                         [this] { ++nWoofer; }, [this] { ++nRumble; }, [this] { ++nPunch; }, [this] { ++nTone; },
                         [this] { return meterVals; }, [] { return 1; }, [] { return 2; }, std::move(devs),
                         [this] { return driver.load(); }, {}, 48000.0f, std::move(tools)}) {}
};

} // namespace

TEST(EngineControl, StatusReportsDriverState) {
    Rig r;
    EXPECT_FALSE(r.ctl.status().driverInstalled);
    r.driver = true;
    EXPECT_TRUE(r.ctl.status().driverInstalled);
}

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

TEST(EngineControl, RoutingModeClampsToFiveModes) {
    Rig r;
    r.ctl.setRoutingMode(9);
    EXPECT_EQ(r.ctl.status().routingMode, 4);
    r.ctl.setRoutingMode(-3);
    EXPECT_EQ(r.ctl.status().routingMode, 0);
}

TEST(EngineControl, SlopeAcceptsOnlyValidOrders) {
    Rig r;
    r.ctl.setWooferSlope(8);
    EXPECT_EQ(r.ctl.status().wooferSlopeOrder, 8);
    EXPECT_EQ(r.nWoofer.load(), 1);
    r.ctl.setWooferSlope(3);
    EXPECT_EQ(r.ctl.status().wooferSlopeOrder, 8);
    EXPECT_EQ(r.nWoofer.load(), 1);
}

TEST(EngineControl, WooferProfilesLoadPresetEq) {
    Rig r;
    r.ctl.setWooferProfile(3);
    Snapshot s = r.ctl.status();
    EXPECT_EQ(s.wooferProfile, 3);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqGain), 9.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqFreq), 42.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqQ), 1.0f, 1e-6f);
    r.ctl.setWooferProfile(4); // custom keeps the current EQ
    s = r.ctl.status();
    EXPECT_EQ(s.wooferProfile, 4);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqGain), 9.0f, 1e-6f);
    r.ctl.setWooferProfile(0);
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::WooferEqGain), 0.0f, 1e-6f);
    EXPECT_EQ(r.nWoofer.load(), 3);
}

TEST(EngineControl, SoloAndUnmuteAll) {
    Rig r;
    r.ctl.solo(1);
    Snapshot s = r.ctl.status();
    EXPECT_FALSE(s.aux1Muted);
    EXPECT_TRUE(s.aux2Muted);
    r.ctl.solo(2);
    s = r.ctl.status();
    EXPECT_TRUE(s.aux1Muted);
    EXPECT_FALSE(s.aux2Muted);
    r.ctl.solo(1);
    r.ctl.unmuteAll();
    s = r.ctl.status();
    EXPECT_FALSE(s.aux1Muted);
    EXPECT_FALSE(s.aux2Muted);
}

TEST(EngineControl, EqPresetLoadsBandsAndUnknownIsFlat) {
    Rig r;
    r.ctl.loadEqPreset("club");
    Snapshot s = r.ctl.status();
    EXPECT_NEAR(snapshotValue(s, eqBand(0)), 6.0f, 1e-5f);
    EXPECT_NEAR(snapshotValue(s, eqBand(9)), 4.5f, 1e-5f);
    r.ctl.loadEqPreset("nonsense");
    s = r.ctl.status();
    for (size_t b = 0; b < 10; ++b) EXPECT_NEAR(snapshotValue(s, eqBand(b)), 0.0f, 1e-5f);
}

TEST(EngineControl, ConvolverProfileClamps) {
    Rig r;
    r.ctl.setConvolverProfile(2);
    EXPECT_EQ(r.ctl.status().convolverProfile, 2);
    r.ctl.setConvolverProfile(77);
    EXPECT_EQ(r.ctl.status().convolverProfile, 3);
}

TEST(EngineControl, ResetRestoresDefaultsAndModules) {
    Rig r;
    r.ctl.setValue(Ctl::Crossover, 200.0f);
    r.ctl.setValue(Ctl::WooferGain, -10.0f);
    r.ctl.setValue(Ctl::Aux1Gain, -5.0f);
    r.ctl.setValue(Ctl::Aux1Bass, 5.0f);
    r.ctl.setValue(Ctl::BassBoost, 9.0f);
    r.ctl.setValue(Ctl::CompRatio, 8.0f);
    r.ctl.setValue(eqBand(2), 7.0f);
    r.ctl.setValue(Ctl::MasterGain, -12.0f);
    r.ctl.setToggle(Toggle::Convolver, true);
    r.ctl.setToggle(Toggle::Phase, true);
    r.ctl.setToggle(Toggle::Aux1Mute, true);
    r.ctl.setToggle(Toggle::Aux2Mute, true);
    r.ctl.setWooferSlope(8);
    r.ctl.setRoutingMode(3);
    const int w = r.nWoofer, ru = r.nRumble, p = r.nPunch, t = r.nTone;
    r.ctl.reset();
    const Snapshot s = r.ctl.status();
    EXPECT_NEAR(snapshotValue(s, Ctl::Crossover), 100.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferGain), 6.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::Aux1Gain), 0.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::Aux1Bass), 0.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::BassBoost), 0.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqGain), 6.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqFreq), 75.0f, 1e-6f);
    EXPECT_NEAR(snapshotValue(s, Ctl::WooferEqQ), 0.707f, 1e-3f);
    EXPECT_NEAR(snapshotValue(s, Ctl::AntiRumbleFreq), 30.0f, 1e-6f);
    EXPECT_EQ(s.wooferSlopeOrder, 4);
    EXPECT_EQ(s.wooferProfile, 1);
    EXPECT_TRUE(s.satHpBypass);
    EXPECT_TRUE(s.antiRumbleActive);
    EXPECT_FALSE(s.phaseInvert);
    EXPECT_FALSE(s.aux1Muted);
    EXPECT_FALSE(s.aux2Muted);
    EXPECT_NEAR(r.modules.compRatio(), 3.0f, 1e-5f);
    EXPECT_NEAR(r.modules.eqBandGain(2), 0.0f, 1e-5f);
    EXPECT_FALSE(r.modules.convolverEnabled());
    // untouched by reset, as before
    EXPECT_NEAR(snapshotValue(s, Ctl::MasterGain), -12.0f, 1e-6f);
    EXPECT_EQ(s.routingMode, 3);
    EXPECT_TRUE(r.nWoofer > w && r.nRumble > ru && r.nPunch > p && r.nTone > t);
}

TEST(EngineControl, SelectDevicesValidatesIndices) {
    Rig r({{1, "Speakers", true}, {2, "Headset", false}});
    EXPECT_EQ(r.ctl.devices().size(), static_cast<size_t>(2));
    r.ctl.selectDevices(0, 2);
    r.ctl.selectDevices(1, 3);
    EXPECT_FALSE(r.reconfig.load());
    EXPECT_EQ(r.target1.load(), -1);
    r.ctl.selectDevices(1, 2);
    EXPECT_TRUE(r.reconfig.load());
    EXPECT_EQ(r.target1.load(), 1);
    EXPECT_EQ(r.target2.load(), 2);
    r.reconfig.store(false);
    r.ctl.selectDevices(2, 2);
    EXPECT_TRUE(r.reconfig.load());
    EXPECT_EQ(r.target1.load(), 2);
}

TEST(EngineControl, SetDevicesReplacesTheList) {
    Rig r({{1, "Speakers", true}});
    r.ctl.setDevices({{1, "Speakers", true}, {2, "USB DAC", false}});
    EXPECT_EQ(r.ctl.devices().size(), static_cast<size_t>(2));
    EXPECT_EQ(r.ctl.devices()[1].name, std::string("USB DAC"));
    r.ctl.selectDevices(1, 2); // a device that just appeared is selectable
    EXPECT_TRUE(r.reconfig.load());
}

TEST(EngineControl, RecentInputIsSilenceWithoutATapAndTheRateIsReported) {
    Rig r;
    float buf[4] = {1, 1, 1, 1};
    r.ctl.recentInput(buf, 4);
    for (float v : buf) EXPECT_NEAR(v, 0.0f, 1e-9f);
    EXPECT_NEAR(r.ctl.status().sampleRate, 48000.0f, 1e-3f);
}

TEST(EngineControl, DelayValuesClampAndReport) {
    Rig r;
    r.ctl.setValue(Ctl::Aux2Delay, 18.0f);
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::Aux2Delay), 18.0f, 1e-4f);
    r.ctl.setValue(Ctl::Aux1Delay, 500.0f);
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::Aux1Delay), 100.0f, 1e-4f);
    r.ctl.setValue(Ctl::Aux1Delay, NAN);   // ignored
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::Aux1Delay), 100.0f, 1e-4f);
}

TEST(EngineControl, ResetClearsDelays) {
    Rig r;
    r.ctl.setValue(Ctl::Aux1Delay, 30.0f);
    r.ctl.setValue(Ctl::Aux2Delay, 30.0f);
    r.ctl.reset();
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::Aux1Delay), 0.0f, 1e-4f);
    EXPECT_NEAR(snapshotValue(r.ctl.status(), Ctl::Aux2Delay), 0.0f, 1e-4f);
}

TEST(EngineControl, ClickTestAndMeasureForward) {
    int clickCalls = 0, measureCalls = 0;
    bool lastClick = false;
    DelayTools t;
    t.clickTest = [&](bool on) { ++clickCalls; lastClick = on; };
    t.measure = [&] { ++measureCalls; };
    t.status = [] { DelayStatus s; s.clickTestOn = true; s.measuring = true; s.message = "hello"; return s; };
    Rig r({}, std::move(t));
    r.ctl.setClickTest(true);
    EXPECT_EQ(clickCalls, 1);
    EXPECT_TRUE(lastClick);
    r.ctl.startMeasure();
    EXPECT_EQ(measureCalls, 1);
    const Snapshot s = r.ctl.status();
    EXPECT_TRUE(s.delay.clickTestOn);
    EXPECT_TRUE(s.delay.measuring);
    EXPECT_EQ(s.delay.message, std::string("hello"));
}

TEST(EngineControl, DelayToolsOptional) {
    Rig r;
    r.ctl.setClickTest(true);   // nothing to forward to: must not crash
    r.ctl.startMeasure();
    const Snapshot s = r.ctl.status();
    EXPECT_FALSE(s.delay.clickTestOn);
    EXPECT_FALSE(s.delay.measuring);
    EXPECT_TRUE(s.delay.message.empty());
}
