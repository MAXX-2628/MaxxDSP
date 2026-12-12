#include "EngineControl.hpp"

#include <stdexcept>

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

void EngineControl::setRoutingMode(int) { throw std::logic_error("Task 3"); }
void EngineControl::setWooferSlope(int) { throw std::logic_error("Task 3"); }
void EngineControl::setWooferProfile(int) { throw std::logic_error("Task 3"); }
void EngineControl::setConvolverProfile(int) { throw std::logic_error("Task 3"); }
void EngineControl::loadEqPreset(const std::string&) { throw std::logic_error("Task 3"); }
void EngineControl::solo(int) { throw std::logic_error("Task 3"); }
void EngineControl::unmuteAll() { throw std::logic_error("Task 3"); }
void EngineControl::reset() { throw std::logic_error("Task 3"); }
void EngineControl::selectDevices(int, int) { throw std::logic_error("Task 3"); }

} // namespace maxxdsp::tools
