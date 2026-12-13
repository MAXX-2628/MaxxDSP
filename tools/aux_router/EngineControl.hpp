#pragma once

#include "RouterControl.hpp"
#include "../../src/routing/ModuleChain.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>

namespace maxxdsp::tools {

// References to the router's own state. EngineControl owns nothing: main() keeps the atomics.
// Actions and state that live in main() because they need the audio devices; all optional.
struct DelayTools {
    std::function<void(bool)> clickTest;
    std::function<void()> measure;
    std::function<DelayStatus()> status;
};

struct EngineRefs {
    std::atomic<float>& crossoverFreq;
    std::atomic<float>& wooferKneeQ;
    std::atomic<float>& wooferEqGainDb;
    std::atomic<float>& wooferEqFreq;
    std::atomic<float>& wooferEqQ;
    std::atomic<float>& aux2GainDb;
    std::atomic<float>& aux1GainDb;
    std::atomic<float>& aux1BassDb;
    std::atomic<float>& aux1TrebleDb;
    std::atomic<float>& masterGainDb;
    std::atomic<float>& antiRumbleFreq;
    std::atomic<float>& bassBoostDb;
    std::atomic<float>& aux1DelayMs;
    std::atomic<float>& aux2DelayMs;
    std::atomic<bool>& aux1Muted;
    std::atomic<bool>& aux2Muted;
    std::atomic<bool>& satelliteHpBypass;
    std::atomic<bool>& phaseInvert;
    std::atomic<bool>& useTestTone;
    std::atomic<bool>& antiRumbleActive;
    std::atomic<int>& wooferSlopeOrder;
    std::atomic<int>& wooferCurveProfile;
    std::atomic<uint8_t>& routingMode;
    std::atomic<int>& targetAux1;
    std::atomic<int>& targetAux2;
    std::atomic<bool>& reconfigRequested;
    routing::ModuleChain& modules;
    std::mutex& dspMutex;
    std::function<void()> updateWooferFilters, updateSubsonicFilter, updateBassPunch, updateAux1ToneFilters;
    std::function<std::array<float, 3>()> meters; // input, AUX 1, AUX 2 peak dB
    std::function<int()> chosenAux1, chosenAux2;
    std::vector<DeviceInfo> deviceList;
    std::function<bool()> driverInstalled; // optional; empty = not installed
    std::function<void(float*, size_t)> readInput;   // optional: the newest n input samples (mono), for the spectrum
    float sampleRate = 48000.0f;
    DelayTools delayTools;                           // optional: click test and Measure
};

class EngineControl final : public RouterControl {
public:
    explicit EngineControl(EngineRefs refs) : r_(std::move(refs)) {}

    Snapshot status() override;
    void setValue(Ctl c, float v) override;
    void setToggle(Toggle t, bool on) override;
    void setRoutingMode(int mode) override;
    void setWooferSlope(int order) override;
    void setWooferProfile(int profile) override;
    void setConvolverProfile(int profile) override;
    void loadEqPreset(const std::string& id) override;
    void solo(int aux) override;
    void unmuteAll() override;
    void reset() override;
    std::vector<DeviceInfo> devices() override { return r_.deviceList; }
    void setDevices(std::vector<DeviceInfo> d) override { r_.deviceList = std::move(d); }
    void recentInput(float* dst, size_t n) override {
        if (r_.readInput) r_.readInput(dst, n);
        else std::fill(dst, dst + n, 0.0f);
    }
    void selectDevices(int aux1, int aux2) override;
    void setClickTest(bool on) override { if (r_.delayTools.clickTest) r_.delayTools.clickTest(on); }
    void startMeasure() override { if (r_.delayTools.measure) r_.delayTools.measure(); }

private:
    EngineRefs r_;
};

} // namespace maxxdsp::tools
