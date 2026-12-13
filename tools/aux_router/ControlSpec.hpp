#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

namespace maxxdsp::tools {

// Every numeric control of the AUX router window. The ranges are the single source of truth:
// EngineControl clamps with them and the window builds its sliders from them.
enum class Ctl : int {
    Crossover, WooferKneeQ, WooferEqGain, WooferEqFreq, WooferEqQ, WooferGain,
    Aux1Gain, Aux1Bass, Aux1Treble, MasterGain, AntiRumbleFreq, BassBoost,
    DynBassFreq, DynBassIntensity,
    CompThreshold, CompRatio, CompAttack, CompRelease, CompMakeup,
    ConvWetDry,
    EqBand0, EqBand1, EqBand2, EqBand3, EqBand4, EqBand5, EqBand6, EqBand7, EqBand8, EqBand9,
    Aux1Delay, Aux2Delay,
    Count
};

constexpr Ctl eqBand(size_t i) { return static_cast<Ctl>(static_cast<int>(Ctl::EqBand0) + static_cast<int>(i)); }

struct Spec {
    Ctl id;
    const char* label;
    float min, max, step;
    const char* unit; // "dB", "Hz", "ms", "%" (value shown x100), ":1", or ""
    float def;
};

inline const std::array<Spec, static_cast<size_t>(Ctl::Count)>& specTable() {
    static const std::array<Spec, static_cast<size_t>(Ctl::Count)> t = {{
        {Ctl::Crossover, "Crossover", 30.0f, 400.0f, 1.0f, "Hz", 100.0f},
        {Ctl::WooferKneeQ, "Knee Q", 0.3f, 2.5f, 0.01f, "", 0.7071f},
        {Ctl::WooferEqGain, "Woofer EQ gain", -18.0f, 18.0f, 0.5f, "dB", 6.0f},
        {Ctl::WooferEqFreq, "Woofer EQ freq", 20.0f, 200.0f, 1.0f, "Hz", 75.0f},
        {Ctl::WooferEqQ, "Woofer EQ Q", 0.2f, 4.0f, 0.05f, "", 0.7071f},
        {Ctl::WooferGain, "Woofer gain", -40.0f, 30.0f, 0.5f, "dB", 6.0f},
        {Ctl::Aux1Gain, "AUX 1 gain", -40.0f, 12.0f, 0.5f, "dB", 0.0f},
        {Ctl::Aux1Bass, "AUX 1 bass", -12.0f, 12.0f, 0.5f, "dB", 0.0f},
        {Ctl::Aux1Treble, "AUX 1 treble", -12.0f, 12.0f, 0.5f, "dB", 0.0f},
        {Ctl::MasterGain, "Master gain", -40.0f, 6.0f, 0.5f, "dB", 0.0f},
        {Ctl::AntiRumbleFreq, "Anti-rumble", 10.0f, 80.0f, 1.0f, "Hz", 30.0f},
        {Ctl::BassBoost, "Bass punch", 0.0f, 18.0f, 0.5f, "dB", 0.0f},
        {Ctl::DynBassFreq, "Frequency", 40.0f, 160.0f, 1.0f, "Hz", 75.0f},
        {Ctl::DynBassIntensity, "Intensity", 0.0f, 1.0f, 0.01f, "%", 0.45f},
        {Ctl::CompThreshold, "Threshold", -40.0f, 0.0f, 0.5f, "dB", -16.0f},
        {Ctl::CompRatio, "Ratio", 1.0f, 10.0f, 0.1f, ":1", 3.0f},
        {Ctl::CompAttack, "Attack", 0.5f, 50.0f, 0.5f, "ms", 12.0f},
        {Ctl::CompRelease, "Release", 20.0f, 500.0f, 5.0f, "ms", 140.0f},
        {Ctl::CompMakeup, "Makeup", 0.0f, 18.0f, 0.5f, "dB", 2.5f},
        {Ctl::ConvWetDry, "Wet / dry", 0.0f, 1.0f, 0.01f, "%", 0.20f},
        {Ctl::EqBand0, "31 Hz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand1, "63 Hz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand2, "125 Hz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand3, "250 Hz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand4, "500 Hz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand5, "1 kHz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand6, "2 kHz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand7, "4 kHz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand8, "8 kHz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::EqBand9, "16 kHz", -15.0f, 15.0f, 0.5f, "dB", 0.0f},
        {Ctl::Aux1Delay, "AUX 1 delay", 0.0f, 100.0f, 0.5f, "ms", 0.0f},
        {Ctl::Aux2Delay, "AUX 2 delay", 0.0f, 100.0f, 0.5f, "ms", 0.0f},
    }};
    return t;
}

inline const Spec& spec(Ctl c) { return specTable()[static_cast<size_t>(c)]; }

// Clamps into the control's range; NaN/inf fall back to the default (never reach a filter).
inline float clampValue(Ctl c, float v) {
    const Spec& s = spec(c);
    if (!std::isfinite(v)) return s.def;
    return std::clamp(v, s.min, s.max);
}

inline std::string formatValue(Ctl c, float v) {
    const Spec& s = spec(c);
    const std::string_view unit = s.unit;
    char buf[48];
    if (unit == "%") {
        std::snprintf(buf, sizeof buf, "%.0f %%", static_cast<double>(v) * 100.0);
        return buf;
    }
    const int decimals = s.step >= 1.0f ? 0 : (s.step >= 0.1f ? 1 : 2);
    const char* sign = (unit == "dB" && v > 0.0f) ? "+" : "";
    if (unit == ":1") {
        std::snprintf(buf, sizeof buf, "%.*f : 1", decimals, static_cast<double>(v));
    } else if (unit.empty()) {
        std::snprintf(buf, sizeof buf, "%.*f", decimals, static_cast<double>(v));
    } else {
        std::snprintf(buf, sizeof buf, "%s%.*f %s", sign, decimals, static_cast<double>(v), s.unit);
    }
    return buf;
}

inline int sliderMax(Ctl c) {
    const Spec& s = spec(c);
    return static_cast<int>(std::lround((s.max - s.min) / s.step));
}

inline int sliderPos(Ctl c, float v) {
    const Spec& s = spec(c);
    const float cv = clampValue(c, v);
    return std::clamp(static_cast<int>(std::lround((cv - s.min) / s.step)), 0, sliderMax(c));
}

inline float valueFromPos(Ctl c, int pos) {
    const Spec& s = spec(c);
    return clampValue(c, s.min + static_cast<float>(std::clamp(pos, 0, sliderMax(c))) * s.step);
}

// One slider step up (+1) or down (-1) from v, snapped to the control's grid and held inside its range.
inline float nudged(Ctl c, float v, int dir) { return valueFromPos(c, sliderPos(c, v) + (dir < 0 ? -1 : 1)); }

struct CompPreset { const char* name; float threshold, ratio, attack, release, makeup; };
inline constexpr std::array<CompPreset, 3> kCompPresets = {{
    {"Mix Glue", -14.0f, 2.5f, 30.0f, 100.0f, 1.8f},
    {"Punchy Slam", -18.0f, 4.0f, 10.0f, 150.0f, 3.5f},
    {"Gentle Leveler", -10.0f, 1.8f, 40.0f, 200.0f, 1.0f},
}};

// A vertical trackbar has position 0 at the top, so the maximum value must map to position 0.
inline int trackbarPosVertical(Ctl c, float v) { return sliderMax(c) - sliderPos(c, v); }
inline float valueFromTrackbarVertical(Ctl c, int pos) { return valueFromPos(c, sliderMax(c) - std::clamp(pos, 0, sliderMax(c))); }

// -60 dB (or silence / NaN) = empty bar, 0 dB and above = full bar.
inline float meterFraction(float db) {
    if (!std::isfinite(db)) return 0.0f;
    return std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
}

inline int scaleDpi(int px, int dpi) {
    return static_cast<int>(std::lround(static_cast<double>(px) * dpi / 96.0));
}

} // namespace maxxdsp::tools
