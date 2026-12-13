#include "EngineControl.hpp"

#include <algorithm>

namespace maxxdsp::tools {

namespace {
constexpr auto kRelaxed = std::memory_order_relaxed;
}

Snapshot EngineControl::status() {
    Snapshot s;
    auto put = [&](Ctl c, float v) { s.values[static_cast<size_t>(c)] = v; };
    put(Ctl::Crossover, r_.crossoverFreq.load(kRelaxed));
    put(Ctl::WooferKneeQ, r_.wooferKneeQ.load(kRelaxed));
    put(Ctl::WooferEqGain, r_.wooferEqGainDb.load(kRelaxed));
    put(Ctl::WooferEqFreq, r_.wooferEqFreq.load(kRelaxed));
    put(Ctl::WooferEqQ, r_.wooferEqQ.load(kRelaxed));
    put(Ctl::WooferGain, r_.aux2GainDb.load(kRelaxed));
    put(Ctl::Aux1Gain, r_.aux1GainDb.load(kRelaxed));
    put(Ctl::Aux1Bass, r_.aux1BassDb.load(kRelaxed));
    put(Ctl::Aux1Treble, r_.aux1TrebleDb.load(kRelaxed));
    put(Ctl::MasterGain, r_.masterGainDb.load(kRelaxed));
    put(Ctl::AntiRumbleFreq, r_.antiRumbleFreq.load(kRelaxed));
    put(Ctl::BassBoost, r_.bassBoostDb.load(kRelaxed));
    put(Ctl::Aux1Delay, r_.aux1DelayMs.load(kRelaxed));
    put(Ctl::Aux2Delay, r_.aux2DelayMs.load(kRelaxed));
    s.aux1Muted = r_.aux1Muted.load(kRelaxed);
    s.aux2Muted = r_.aux2Muted.load(kRelaxed);
    s.satHpBypass = r_.satelliteHpBypass.load(kRelaxed);
    s.phaseInvert = r_.phaseInvert.load(kRelaxed);
    s.useTestTone = r_.useTestTone.load(kRelaxed);
    s.antiRumbleActive = r_.antiRumbleActive.load(kRelaxed);
    s.routingMode = r_.routingMode.load(kRelaxed);
    s.wooferSlopeOrder = r_.wooferSlopeOrder.load(kRelaxed);
    s.wooferProfile = r_.wooferCurveProfile.load(kRelaxed);
    {
        std::lock_guard<std::mutex> lk(r_.dspMutex);
        for (size_t b = 0; b < 10; ++b) put(eqBand(b), r_.modules.eqBandGain(b));
        put(Ctl::DynBassFreq, r_.modules.dynamicBassFreq());
        put(Ctl::DynBassIntensity, r_.modules.dynamicBassIntensity());
        put(Ctl::CompThreshold, r_.modules.compThreshold());
        put(Ctl::CompRatio, r_.modules.compRatio());
        put(Ctl::CompAttack, r_.modules.compAttack());
        put(Ctl::CompRelease, r_.modules.compRelease());
        put(Ctl::CompMakeup, r_.modules.compMakeup());
        put(Ctl::ConvWetDry, r_.modules.convolverWetDry());
        s.eqEnabled = r_.modules.eqEnabled();
        s.dynBassEnabled = r_.modules.dynamicBassEnabled();
        s.compEnabled = r_.modules.compressorEnabled();
        s.convolverEnabled = r_.modules.convolverEnabled();
        s.convolverProfile = r_.modules.convolverProfile();
        s.meterCompGr = r_.modules.gainReductionDb();
    }
    if (r_.meters) {
        const auto m = r_.meters();
        s.meterIn = m[0]; s.meterAux1 = m[1]; s.meterAux2 = m[2];
    }
    if (r_.driverInstalled) s.driverInstalled = r_.driverInstalled();
    s.sampleRate = r_.sampleRate;
    if (r_.delayTools.status) s.delay = r_.delayTools.status();
    if (r_.chosenAux1) s.aux1Idx = r_.chosenAux1();
    if (r_.chosenAux2) s.aux2Idx = r_.chosenAux2();
    return s;
}

void EngineControl::setValue(Ctl c, float raw) {
    if (!std::isfinite(raw) || c >= Ctl::Count) return;
    const float v = clampValue(c, raw);
    switch (c) {
        case Ctl::Crossover: r_.crossoverFreq.store(v); r_.updateWooferFilters(); break;
        case Ctl::WooferKneeQ: r_.wooferKneeQ.store(v); r_.updateWooferFilters(); break;
        case Ctl::WooferEqGain: r_.wooferEqGainDb.store(v); r_.updateWooferFilters(); break;
        case Ctl::WooferEqFreq: r_.wooferEqFreq.store(v); r_.updateWooferFilters(); break;
        case Ctl::WooferEqQ: r_.wooferEqQ.store(v); r_.updateWooferFilters(); break;
        case Ctl::WooferGain: r_.aux2GainDb.store(v); r_.aux2Muted.store(false); break;
        case Ctl::Aux1Gain: r_.aux1GainDb.store(v); r_.aux1Muted.store(false); break;
        case Ctl::Aux1Bass: r_.aux1BassDb.store(v); r_.updateAux1ToneFilters(); break;
        case Ctl::Aux1Treble: r_.aux1TrebleDb.store(v); r_.updateAux1ToneFilters(); break;
        case Ctl::MasterGain: r_.masterGainDb.store(v); break;
        case Ctl::AntiRumbleFreq: r_.antiRumbleFreq.store(v); r_.updateSubsonicFilter(); break;
        case Ctl::BassBoost: r_.bassBoostDb.store(v); r_.updateBassPunch(); break;
        case Ctl::Aux1Delay: r_.aux1DelayMs.store(v); break;
        case Ctl::Aux2Delay: r_.aux2DelayMs.store(v); break;
        default: break;
    }
    // Module controls: one ModuleChain setter under the lock, nothing else (audio thread shares it).
    std::lock_guard<std::mutex> lk(r_.dspMutex);
    auto& m = r_.modules;
    switch (c) {
        case Ctl::DynBassFreq: m.setDynamicBass(v, m.dynamicBassIntensity()); break;
        case Ctl::DynBassIntensity: m.setDynamicBass(m.dynamicBassFreq(), v); break;
        case Ctl::CompThreshold: m.setCompressor(v, m.compRatio(), m.compAttack(), m.compRelease(), m.compMakeup()); break;
        case Ctl::CompRatio: m.setCompressor(m.compThreshold(), v, m.compAttack(), m.compRelease(), m.compMakeup()); break;
        case Ctl::CompAttack: m.setCompressor(m.compThreshold(), m.compRatio(), v, m.compRelease(), m.compMakeup()); break;
        case Ctl::CompRelease: m.setCompressor(m.compThreshold(), m.compRatio(), m.compAttack(), v, m.compMakeup()); break;
        case Ctl::CompMakeup: m.setCompressor(m.compThreshold(), m.compRatio(), m.compAttack(), m.compRelease(), v); break;
        case Ctl::ConvWetDry: m.setConvolverWetDry(v); break;
        default:
            if (c >= Ctl::EqBand0 && c <= Ctl::EqBand9) {
                m.setEqBandGain(static_cast<size_t>(c) - static_cast<size_t>(Ctl::EqBand0), v);
            }
            break;
    }
}

void EngineControl::setToggle(Toggle t, bool on) {
    switch (t) {
        case Toggle::Aux1Mute: r_.aux1Muted.store(on); break;
        case Toggle::Aux2Mute: r_.aux2Muted.store(on); break;
        case Toggle::SatHp: r_.satelliteHpBypass.store(on); break;
        case Toggle::Phase: r_.phaseInvert.store(on); break;
        case Toggle::TestTone: r_.useTestTone.store(on); break;
        case Toggle::AntiRumble: r_.antiRumbleActive.store(on); r_.updateSubsonicFilter(); break;
        case Toggle::Eq: { std::lock_guard<std::mutex> lk(r_.dspMutex); r_.modules.setEqEnabled(on); break; }
        case Toggle::DynBass: { std::lock_guard<std::mutex> lk(r_.dspMutex); r_.modules.setDynamicBassEnabled(on); break; }
        case Toggle::Comp: { std::lock_guard<std::mutex> lk(r_.dspMutex); r_.modules.setCompressorEnabled(on); break; }
        case Toggle::Convolver: { std::lock_guard<std::mutex> lk(r_.dspMutex); r_.modules.setConvolverEnabled(on); break; }
        default: break;
    }
}

void EngineControl::setRoutingMode(int mode) {
    r_.routingMode.store(static_cast<uint8_t>(std::clamp(mode, 0, 4)));
}

void EngineControl::setWooferSlope(int order) {
    if (order != 2 && order != 4 && order != 8) return;
    r_.wooferSlopeOrder.store(order);
    r_.updateWooferFilters();
}

void EngineControl::setWooferProfile(int profile) {
    const int p = std::clamp(profile, 0, 4);
    r_.wooferCurveProfile.store(p);
    switch (p) {
        case 0: r_.wooferEqGainDb.store(0.0f); break; // Studio Flat
        case 1: r_.wooferEqGainDb.store(6.0f); r_.wooferEqFreq.store(75.0f); r_.wooferEqQ.store(0.707f); break; // Harman Cinema
        case 2: r_.wooferEqGainDb.store(8.0f); r_.wooferEqFreq.store(60.0f); r_.wooferEqQ.store(1.2f); break; // Punch Slam
        case 3: r_.wooferEqGainDb.store(9.0f); r_.wooferEqFreq.store(42.0f); r_.wooferEqQ.store(1.0f); break; // Deep Sub 808
        default: break; // Custom keeps the current EQ
    }
    r_.updateWooferFilters();
}

void EngineControl::setConvolverProfile(int profile) {
    std::lock_guard<std::mutex> lk(r_.dspMutex);
    r_.modules.setConvolverProfile(profile);
}

void EngineControl::loadEqPreset(const std::string& id) {
    std::lock_guard<std::mutex> lk(r_.dspMutex);
    r_.modules.loadEqPreset(id);
}

void EngineControl::solo(int aux) {
    r_.aux1Muted.store(aux != 1);
    r_.aux2Muted.store(aux == 1);
}

void EngineControl::unmuteAll() {
    r_.aux1Muted.store(false);
    r_.aux2Muted.store(false);
}

void EngineControl::reset() {
    {
        std::lock_guard<std::mutex> lk(r_.dspMutex);
        r_.modules.restoreDefaults();
    }
    r_.aux1GainDb.store(0.0f);
    r_.aux1BassDb.store(0.0f);
    r_.aux1TrebleDb.store(0.0f);
    r_.updateAux1ToneFilters();
    r_.aux1Muted.store(false);
    r_.aux2GainDb.store(6.0f);
    r_.bassBoostDb.store(0.0f);
    r_.updateBassPunch();
    r_.satelliteHpBypass.store(true);
    r_.crossoverFreq.store(100.0f);
    r_.wooferSlopeOrder.store(4);
    r_.wooferKneeQ.store(0.7071f);
    r_.wooferCurveProfile.store(1);
    r_.wooferEqGainDb.store(6.0f);
    r_.wooferEqFreq.store(75.0f);
    r_.wooferEqQ.store(0.707f);
    r_.updateWooferFilters();
    r_.antiRumbleActive.store(true);
    r_.antiRumbleFreq.store(30.0f);
    r_.updateSubsonicFilter();
    r_.phaseInvert.store(false);
    r_.aux2Muted.store(false);
    r_.aux1DelayMs.store(0.0f);
    r_.aux2DelayMs.store(0.0f);
}

void EngineControl::selectDevices(int aux1, int aux2) {
    const int n = static_cast<int>(r_.deviceList.size());
    if (aux1 < 1 || aux1 > n || aux2 < 1 || aux2 > n) return;
    r_.targetAux1.store(aux1);
    r_.targetAux2.store(aux2);
    r_.reconfigRequested.store(true);
}

} // namespace maxxdsp::tools
