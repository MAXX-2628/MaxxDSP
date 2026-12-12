#pragma once

#include "../dsp/Compressor.hpp"
#include "../dsp/Convolver.hpp"
#include "../dsp/DynamicBass.hpp"
#include "../dsp/ParametricEq.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace maxxdsp::routing {

// The four user-facing DSP modules for the AUX router. The dsp classes are mono, so EQ,
// Dynamic Bass and Convolver exist once per channel; the compressor runs linked-stereo on
// AUX 1 and as a separate mono instance on the woofer. Not thread-safe: the caller locks.
class ModuleChain {
public:
    explicit ModuleChain(float sampleRate)
        : m_eq{dsp::ParametricEq(sampleRate), dsp::ParametricEq(sampleRate)},
          m_bass{dsp::DynamicBass(sampleRate), dsp::DynamicBass(sampleRate)},
          m_conv{dsp::Convolver(sampleRate), dsp::Convolver(sampleRate)},
          m_compAux1(sampleRate),
          m_compWoofer(sampleRate) {
        restoreDefaults();
    }

    // First-launch defaults (design spec). Used by the constructor and the UI's "Reset Defaults".
    void restoreDefaults() {
        loadEqPreset("flat");
        setEqEnabled(true);
        setDynamicBassEnabled(true);
        setDynamicBass(75.0f, 0.45f);
        setConvolverEnabled(false);
        setConvolverProfile(0);
        setConvolverWetDry(0.20f);
        setCompressorEnabled(true);
        setCompressor(-16.0f, 3.0f, 12.0f, 140.0f, 2.5f);
    }

    // --- EQ ---
    void setEqEnabled(bool on) { m_eqOn = on; for (auto& e : m_eq) e.setEnabled(on); }
    [[nodiscard]] bool eqEnabled() const noexcept { return m_eqOn; }

    void setEqBandGain(size_t band, float db) {
        if (band >= dsp::NUM_EQ_BANDS || !std::isfinite(db)) return;
        m_eqGain[band] = std::clamp(db, -15.0f, 15.0f);
        for (auto& e : m_eq) e.setBandGain(band, m_eqGain[band]);
    }
    [[nodiscard]] float eqBandGain(size_t band) const noexcept {
        return band < dsp::NUM_EQ_BANDS ? m_eqGain[band] : 0.0f;
    }

    void loadEqPreset(std::string_view id) {
        std::string_view name;
        if (id == "master") name = "Studio Master";
        else if (id == "bass") name = "Bass Punch";
        else if (id == "clarity") name = "Vocal Clarity";
        else if (id == "club") name = "Electronic Club";
        // anything else (incl. "flat") hits loadPreset's flat branch
        for (auto& e : m_eq) e.loadPreset(name);
        for (size_t b = 0; b < dsp::NUM_EQ_BANDS; ++b) m_eqGain[b] = m_eq[0].getBand(b).gainDb;
    }

    // --- Dynamic Bass ---
    void setDynamicBassEnabled(bool on) { m_bassOn = on; for (auto& b : m_bass) b.setEnabled(on); }
    void setDynamicBass(float freqHz, float intensity) {
        m_bassFreq = std::clamp(keep(freqHz, m_bassFreq), 40.0f, 160.0f);
        m_bassIntensity = std::clamp(keep(intensity, m_bassIntensity), 0.0f, 1.0f);
        for (auto& b : m_bass) b.setParameters(m_bassFreq, m_bassIntensity);
    }
    [[nodiscard]] bool dynamicBassEnabled() const noexcept { return m_bassOn; }
    [[nodiscard]] float dynamicBassFreq() const noexcept { return m_bassFreq; }
    [[nodiscard]] float dynamicBassIntensity() const noexcept { return m_bassIntensity; }

    // --- Convolver ---
    void setConvolverEnabled(bool on) { m_convOn = on; for (auto& c : m_conv) c.setEnabled(on); }
    void setConvolverProfile(int profile) {
        m_convProfile = std::clamp(profile, 0, 3);
        for (auto& c : m_conv) c.setProfile(m_convProfile);
    }
    void setConvolverWetDry(float wet) {
        m_convWet = std::clamp(keep(wet, m_convWet), 0.0f, 1.0f);
        for (auto& c : m_conv) c.setWetDry(m_convWet);
    }
    [[nodiscard]] bool convolverEnabled() const noexcept { return m_convOn; }
    [[nodiscard]] int convolverProfile() const noexcept { return m_convProfile; }
    [[nodiscard]] float convolverWetDry() const noexcept { return m_convWet; }

    // --- Compressor ---
    void setCompressorEnabled(bool on) {
        m_compOn = on;
        m_compAux1.setEnabled(on);
        m_compWoofer.setEnabled(on);
    }
    void setCompressor(float thresholdDb, float ratio, float attackMs, float releaseMs, float makeupDb) {
        m_compThreshold = std::clamp(keep(thresholdDb, m_compThreshold), -40.0f, 0.0f);
        m_compRatio = std::clamp(keep(ratio, m_compRatio), 1.0f, 10.0f);
        m_compAttack = std::clamp(keep(attackMs, m_compAttack), 0.5f, 50.0f);
        m_compRelease = std::clamp(keep(releaseMs, m_compRelease), 20.0f, 500.0f);
        m_compMakeup = std::clamp(keep(makeupDb, m_compMakeup), 0.0f, 18.0f);
        m_compAux1.configure(m_compThreshold, m_compRatio, m_compAttack, m_compRelease, 6.0f, m_compMakeup);
        m_compWoofer.configure(m_compThreshold, m_compRatio, m_compAttack, m_compRelease, 6.0f, m_compMakeup);
    }
    [[nodiscard]] bool compressorEnabled() const noexcept { return m_compOn; }
    [[nodiscard]] float compThreshold() const noexcept { return m_compThreshold; }
    [[nodiscard]] float compRatio() const noexcept { return m_compRatio; }
    [[nodiscard]] float compAttack() const noexcept { return m_compAttack; }
    [[nodiscard]] float compRelease() const noexcept { return m_compRelease; }
    [[nodiscard]] float compMakeup() const noexcept { return m_compMakeup; }

    // --- Processing (per sample) ---
    void processInput(float& l, float& r) noexcept {
        l = m_conv[0].processSample(m_bass[0].processSample(m_eq[0].processSample(l)));
        r = m_conv[1].processSample(m_bass[1].processSample(m_eq[1].processSample(r)));
    }
    void processAux1(float& l, float& r) noexcept { m_compAux1.processStereo(l, r); }
    [[nodiscard]] float processWoofer(float mono) noexcept { return m_compWoofer.processSample(mono); }

    // The more negative (stronger) of the two compressors, for the meter.
    [[nodiscard]] float gainReductionDb() const noexcept {
        return std::min(m_compAux1.getGainReductionDb(), m_compWoofer.getGainReductionDb());
    }

private:
    // NaN/inf must never reach a filter or envelope state: one poisons it permanently.
    static float keep(float v, float current) noexcept { return std::isfinite(v) ? v : current; }

    std::array<dsp::ParametricEq, 2> m_eq;
    std::array<dsp::DynamicBass, 2> m_bass;
    std::array<dsp::Convolver, 2> m_conv;
    dsp::Compressor m_compAux1;
    dsp::Compressor m_compWoofer;

    bool m_eqOn = true;
    std::array<float, dsp::NUM_EQ_BANDS> m_eqGain{};
    bool m_bassOn = true;
    float m_bassFreq = 75.0f;
    float m_bassIntensity = 0.45f;
    bool m_convOn = false;
    int m_convProfile = 0;
    float m_convWet = 0.20f;
    bool m_compOn = true;
    float m_compThreshold = -16.0f;
    float m_compRatio = 3.0f;
    float m_compAttack = 12.0f;
    float m_compRelease = 140.0f;
    float m_compMakeup = 2.5f;
};

} // namespace maxxdsp::routing
