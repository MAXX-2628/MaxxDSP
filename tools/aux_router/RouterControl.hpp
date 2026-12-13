#pragma once

#include "ControlSpec.hpp"

#include <array>
#include <string>
#include <vector>

namespace maxxdsp::tools {

enum class Toggle : int {
    Aux1Mute, Aux2Mute, SatHp, Phase, TestTone, AntiRumble, Eq, DynBass, Comp, Convolver, Count
};

// What the output-timing part of the window shows.
struct DelayStatus {
    bool clickTestOn = false;
    bool measuring = false;
    std::string message;   // result or failure of the last Measure / the starting delay; empty = nothing to say
};

struct DeviceInfo {
    int idx = 0; // 1-based, same numbering as the console list
    std::string name;
    bool isDefault = false;
};

// Everything the window shows: all values, switches, choices and live meters (peak dB).
struct Snapshot {
    std::array<float, static_cast<size_t>(Ctl::Count)> values{};
    bool aux1Muted = false, aux2Muted = false, satHpBypass = true, phaseInvert = false, useTestTone = false,
         antiRumbleActive = true, eqEnabled = true, dynBassEnabled = true, compEnabled = true, convolverEnabled = false;
    int routingMode = 0, wooferSlopeOrder = 4, wooferProfile = 1, convolverProfile = 0;
    float meterIn = -100.0f, meterAux1 = -100.0f, meterAux2 = -100.0f, meterCompGr = 0.0f;
    int aux1Idx = 1, aux2Idx = 1;
    bool driverInstalled = false; // the MaxxDSP virtual audio device is the router's input
    float sampleRate = 48000.0f;  // of the input the spectrum reads
    DelayStatus delay;
};

inline float snapshotValue(const Snapshot& s, Ctl c) { return s.values[static_cast<size_t>(c)]; }

inline bool snapshotToggle(const Snapshot& s, Toggle t) {
    switch (t) {
        case Toggle::Aux1Mute: return s.aux1Muted;
        case Toggle::Aux2Mute: return s.aux2Muted;
        case Toggle::SatHp: return s.satHpBypass;
        case Toggle::Phase: return s.phaseInvert;
        case Toggle::TestTone: return s.useTestTone;
        case Toggle::AntiRumble: return s.antiRumbleActive;
        case Toggle::Eq: return s.eqEnabled;
        case Toggle::DynBass: return s.dynBassEnabled;
        case Toggle::Comp: return s.compEnabled;
        case Toggle::Convolver: return s.convolverEnabled;
        default: return false;
    }
}

// What the window talks to. One implementation (EngineControl) drives the real router.
struct RouterControl {
    virtual ~RouterControl() = default;
    virtual Snapshot status() = 0;
    virtual void setValue(Ctl c, float v) = 0;     // clamps with ControlSpec; non-finite is ignored
    virtual void setToggle(Toggle t, bool on) = 0;
    virtual void setRoutingMode(int mode) = 0;     // 0..4
    virtual void setWooferSlope(int order) = 0;    // 2, 4 or 8
    virtual void setWooferProfile(int profile) = 0; // 0..4
    virtual void setConvolverProfile(int profile) = 0; // 0..3
    virtual void loadEqPreset(const std::string& id) = 0; // flat|master|bass|clarity|club
    virtual void solo(int aux) = 0;                // 1 or 2
    virtual void unmuteAll() = 0;
    virtual void reset() = 0;
    virtual std::vector<DeviceInfo> devices() = 0;
    virtual void recentInput(float* dst, size_t n) = 0;  // newest n mono input samples, oldest first (silence if none)
    virtual void setDevices(std::vector<DeviceInfo> d) = 0; // hot-plug: the router found a new list; the window follows
    virtual void selectDevices(int aux1, int aux2) = 0; // 1-based; invalid indices are ignored
    virtual void setClickTest(bool on) = 0;        // click through both outputs so the delay can be matched by ear
    virtual void startMeasure() = 0;               // play clicks, record them with the microphone, set the delays
};

} // namespace maxxdsp::tools
