#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "HttpServer.hpp"
#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include "../../src/device/WasapiCaptureClient.hpp"
#include "../../src/audio_core/RingBuffer.hpp"
#include "../../src/audio_core/Resampler.hpp"
#include "../../src/dsp/Crossover.hpp"
#include "../../src/dsp/BiquadFilter.hpp"
#include "../../src/dsp/Limiter.hpp"
#include "../../src/dsp/PeakRmsDetector.hpp"
#include "../../src/routing/ModuleChain.hpp"
#include "RouterSettings.hpp"
#include "QueryParam.hpp"

#include <iostream>
#include <iomanip>
#include <fstream>
#include <sstream>
#include <thread>
#include <chrono>
#include <atomic>
#include <mutex>
#include <vector>
#include <cmath>
#include <numbers>
#include <string>
#include <conio.h>

using namespace maxxdsp;

static std::string loadWebUiHtml() {
    std::vector<std::string> paths = {
        "tools/aux_router/web/index.html",
        "../tools/aux_router/web/index.html",
        "web/index.html",
        "../../tools/aux_router/web/index.html"
    };
    for (const auto& path : paths) {
        std::ifstream file(path);
        if (file.is_open()) {
            std::stringstream ss;
            ss << file.rdbuf();
            return ss.str();
        }
    }
    return "<!DOCTYPE html><html><body style='background:#111;color:#fff;'><h1>MaxxDSP Studio</h1><p>index.html not found</p></body></html>";
}

static std::string makeVuBar(float db, int maxChars = 20) {
    if (db <= -60.0f) return std::string(maxChars, ' ');
    float clamped = std::clamp(db, -60.0f, 0.0f);
    int filled = static_cast<int>(((clamped + 60.0f) / 60.0f) * maxChars);
    filled = std::clamp(filled, 0, maxChars);
    return std::string(filled, '=') + std::string(maxChars - filled, ' ');
}

// Global cleanup handler for unexpected shutdown / Ctrl+C
static std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

static std::wstring g_originalDefaultDeviceId;
static device::DeviceEnumerator* g_pEnumerator = nullptr;

static BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    (void)ctrlType;
    if (g_pEnumerator && !g_originalDefaultDeviceId.empty()) {
        g_pEnumerator->setDefaultPlaybackEndpoint(g_originalDefaultDeviceId);
    }
    return FALSE;
}

int main(int argc, char* argv[]) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    GetConsoleMode(hOut, &dwMode);
    SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

    std::cout << "========================================================================\n";
    std::cout << "        MaxxDSP AUX Splitter: Stereo Speakers + Bass-Only Woofer        \n";
    std::cout << "========================================================================\n\n";

    device::DeviceEnumerator enumerator;
    g_pEnumerator = &enumerator;
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

    auto allDevices = enumerator.enumerateRenderDevices(device::EndpointState::Active);
    auto defaultDev = enumerator.getDefaultRenderDevice();
    g_originalDefaultDeviceId = defaultDev.id;

    // 1. Locate Virtual Ingest Device (MaxxDSP Audio Device)
    size_t ingestDeviceIdx = SIZE_MAX;
    for (size_t i = 0; i < allDevices.size(); ++i) {
        if (allDevices[i].friendlyName.find(L"MaxxDSP") != std::wstring::npos ||
            allDevices[i].friendlyName.find(L"Steam Streaming Speakers") != std::wstring::npos) {
            ingestDeviceIdx = i;
            break;
        }
    }

    if (ingestDeviceIdx == SIZE_MAX) {
        std::cerr << "[WARNING] MaxxDSP Audio Device endpoint not detected!\n";
        std::cerr << "Capturing from system default device instead.\n\n";
    }

    // 2. Filter out virtual devices to list only physical endpoints
    std::vector<size_t> physicalIndices;
    for (size_t i = 0; i < allDevices.size(); ++i) {
        if (i == ingestDeviceIdx) continue;
        if (allDevices[i].friendlyName.find(L"Steam Streaming Microphone") != std::wstring::npos) continue;
        physicalIndices.push_back(i);
    }

    if (physicalIndices.empty()) {
        std::cerr << "[ERROR] No physical output devices detected.\n";
        return 1;
    }

    std::cout << "Available Physical Playback Endpoints:\n";
    for (size_t p = 0; p < physicalIndices.size(); ++p) {
        size_t rawIdx = physicalIndices[p];
        std::wcout << L"  [" << (p + 1) << L"] " << allDevices[rawIdx].friendlyName;
        if (allDevices[rawIdx].id == defaultDev.id) {
            std::wcout << L" *** (CURRENT DEFAULT) ***";
        }
        std::wcout << L"\n";
    }
    std::cout << "\n";

    // Parse command line or assign smart defaults
    int chosenAux1 = -1;
    int chosenAux2 = -1;
    bool autoSwitchDefault = true;
    bool autostart = false;
    bool initialSynth = false;
    int runSeconds = 0;
    int initialMode = 0; // 0 = Dual-Hardware Split, 1 = Split-Stereo, 2 = 2.1 Blend
    float initialCrossover = 100.0f; // 100 Hz default clean split (Satellites > 100 Hz, Woofer < 100 Hz)
    float initialWooferGain = 6.0f;  // +6 dB default baseline for rich, full bass
    bool freqFlag = false, gainFlag = false, modeFlag = false; // explicit CLI flags beat saved settings
    bool noGui = false;
    uint16_t httpPort = 8080;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: maxxdsp_aux_router.exe [options]\n";
            std::cout << "  --aux1 <1-N>           Select AUX 1 (Stereo Speakers: Highs Only) device index\n";
            std::cout << "  --aux2 <1-N>           Select AUX 2 (Subwoofer: Bass Only) device index\n";
            std::cout << "  --mode <1|2|3>         1 = Dual-Hardware Split (Default), 2 = Split-Stereo, 3 = 2.1 Blend\n";
            std::cout << "  --freq <Hz>            Initial crossover cutoff frequency (30 - 400 Hz, default 100 Hz)\n";
            std::cout << "  --gain <dB>            Initial woofer bass volume gain (-40 to +30 dB)\n";
            std::cout << "  --no-gui               Run in headless console mode without opening the Studio UI\n";
            std::cout << "  --port <port>          HTTP server port for Studio Control Center (default: 8080)\n";
            std::cout << "  --no-switch-default    Do not change Windows default playback device\n";
            std::cout << "  --autostart            Start immediately without confirmation prompt\n";
            std::cout << "  --synth                Start in 50Hz+800Hz test tone synth mode\n";
            std::cout << "  --seconds <N>          Run for N seconds then exit cleanly\n";
            return 0;
        } else if (arg == "--aux1" && i + 1 < argc) {
            chosenAux1 = std::stoi(argv[++i]);
            autostart = true;
        } else if (arg == "--aux2" && i + 1 < argc) {
            chosenAux2 = std::stoi(argv[++i]);
            autostart = true;
        } else if (arg == "--mode" && i + 1 < argc) {
            int m = std::stoi(argv[++i]);
            initialMode = (m >= 1 && m <= 3) ? (m - 1) : 0;
            modeFlag = true;
        } else if (arg == "--freq" && i + 1 < argc) {
            initialCrossover = std::stof(argv[++i]);
            freqFlag = true;
        } else if (arg == "--gain" && i + 1 < argc) {
            initialWooferGain = std::stof(argv[++i]);
            gainFlag = true;
        } else if (arg == "--no-gui") {
            noGui = true;
        } else if (arg == "--port" && i + 1 < argc) {
            httpPort = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--no-switch-default") {
            autoSwitchDefault = false;
        } else if (arg == "--autostart") {
            autostart = true;
        } else if (arg == "--synth") {
            initialSynth = true;
            autostart = true;
        } else if (arg == "--seconds" && i + 1 < argc) {
            runSeconds = std::stoi(argv[++i]);
            autostart = true;
        }
    }

    // Saved settings (%APPDATA%\MaxxDSP\aux_router.json). Read here so the remembered output devices can be
    // chosen below; the rest is applied once the DSP objects exist. Explicit --aux1/--aux2 beat saved devices.
    const auto settingsPath = tools::RouterSettings::defaultPath();
    tools::RouterSettings saved;
    const bool haveSaved = tools::RouterSettings::load(settingsPath, saved);
    auto pickSavedDevice = [&](const std::string& savedId) -> int {
        if (savedId.empty()) return -1;
        for (size_t p = 0; p < physicalIndices.size(); ++p) {
            if (wideToUtf8(allDevices[physicalIndices[p]].id) == savedId) return static_cast<int>(p + 1);
        }
        return -1; // device unplugged or renamed: fall back to the automatic choice
    };
    if (haveSaved) {
        if (chosenAux1 < 1) chosenAux1 = pickSavedDevice(saved.aux1DeviceId);
        if (chosenAux2 < 1) chosenAux2 = pickSavedDevice(saved.aux2DeviceId);
    }

    if (chosenAux1 < 1 || chosenAux1 > static_cast<int>(physicalIndices.size())) {
        chosenAux1 = 1;
        for (size_t p = 0; p < physicalIndices.size(); ++p) {
            size_t rawIdx = physicalIndices[p];
            if (allDevices[rawIdx].friendlyName.find(L"Realtek HD Audio") != std::wstring::npos) {
                chosenAux1 = static_cast<int>(p + 1);
                break;
            }
        }
    }

    if (chosenAux2 < 1 || chosenAux2 > static_cast<int>(physicalIndices.size())) {
        chosenAux2 = (physicalIndices.size() > 1) ? 2 : chosenAux1;
        for (size_t p = 0; p < physicalIndices.size(); ++p) {
            int pNum = static_cast<int>(p + 1);
            if (pNum != chosenAux1) {
                chosenAux2 = pNum;
                break;
            }
        }
    }

    std::cout << "Current Assignment:\n";
    std::wcout << L"  AUX 1 (Primary Speakers)    : [" << chosenAux1 << L"] "
               << allDevices[physicalIndices[chosenAux1 - 1]].friendlyName << L"\n";
    std::wcout << L"  AUX 2 (Secondary/Sub Output): [" << chosenAux2 << L"] "
               << allDevices[physicalIndices[chosenAux2 - 1]].friendlyName << L"\n\n";

    if (!autostart) {
        std::cout << "Press [Enter] to start, or [C] to customize device selection: ";
        int keyChoice = _getch();
        std::cout << "\n\n";

        if (keyChoice == 'c' || keyChoice == 'C') {
            std::cout << "Enter number (1-" << physicalIndices.size() << ") for AUX 1 (Primary): ";
            std::cin >> chosenAux1;
            std::cout << "Enter number (1-" << physicalIndices.size() << ") for AUX 2 (Secondary): ";
            std::cin >> chosenAux2;

            if (chosenAux1 < 1 || chosenAux1 > static_cast<int>(physicalIndices.size())) chosenAux1 = 1;
            if (chosenAux2 < 1 || chosenAux2 > static_cast<int>(physicalIndices.size())) chosenAux2 = 1;
        }
    }

    size_t aux1RawIdx = physicalIndices[chosenAux1 - 1];
    size_t aux2RawIdx = physicalIndices[chosenAux2 - 1];

    // Initialize Capture Client on MaxxDSP Audio Device (or default if not found)
    device::WasapiCaptureClient capture;
    std::wstring captureDeviceId = (ingestDeviceIdx != SIZE_MAX) ? allDevices[ingestDeviceIdx].id : L"";
    if (!capture.initializeLoopback(captureDeviceId)) {
        std::cerr << "[ERROR] Could not initialize WASAPI loopback capture.\n";
        return 1;
    }

    // Capture device defines the master pipeline and DSP sample rate
    const float sampleRate = static_cast<float>(
        capture.sampleRate() > 0 ? capture.sampleRate() :
        (allDevices[aux1RawIdx].sampleRate > 0 ? allDevices[aux1RawIdx].sampleRate : 48000)
    );

    // Initialize AUX 1 Client
    device::WasapiPlaybackClient clientAux1;
    if (!clientAux1.initialize(allDevices[aux1RawIdx].id)) {
        std::cerr << "[ERROR] Could not initialize AUX 1 device: ";
        std::wcout << allDevices[aux1RawIdx].friendlyName << L"\n";
        return 1;
    }

    // Initialize AUX 2 Client
    device::WasapiPlaybackClient clientAux2;
    if (!clientAux2.initialize(allDevices[aux2RawIdx].id)) {
        std::cerr << "[ERROR] Could not initialize AUX 2 device: ";
        std::wcout << allDevices[aux2RawIdx].friendlyName << L"\n";
        return 1;
    }

    // Switch Windows default audio device to MaxxDSP Audio Device
    if (autoSwitchDefault && ingestDeviceIdx != SIZE_MAX) {
        if (enumerator.setDefaultPlaybackEndpoint(allDevices[ingestDeviceIdx].id)) {
            std::wcout << L"[OK] Switched Windows Default Audio Device to: "
                       << allDevices[ingestDeviceIdx].friendlyName << L"\n";
            std::cout << "     All Windows media & games now stream directly into MaxxDSP!\n\n";
        }
    }

    // DSP Parameters
    std::atomic<float> crossoverFreq{std::clamp(initialCrossover, 30.0f, 400.0f)}; // Crossover Cutoff (Hz)
    std::atomic<bool> satelliteHpBypass{true}; // Default TRUE = Full-Range Normal Output on AUX 1 (Bass + Treble)
    std::atomic<bool> crossoverActive{true};
    std::atomic<bool> lrFourthOrder{true}; // true = 24 dB/oct, false = 12 dB/oct
    std::atomic<bool> antiRumbleActive{true}; // Subsonic Anti-Rumble High-Pass Filter (Eliminates mud & driver flapping)
    std::atomic<float> antiRumbleFreq{30.0f};  // 30 Hz Butterworth 24 dB/oct HPF
    std::atomic<bool> aux1Muted{false};
    std::atomic<bool> aux2Muted{false};
    std::atomic<float> aux1GainDb{0.0f}; // Satellites gain
    std::atomic<float> aux1BassDb{0.0f}; // AUX 1 Bass tone control (-12 dB to +12 dB @ 100 Hz)
    std::atomic<float> aux1TrebleDb{0.0f}; // AUX 1 Treble tone control (-12 dB to +12 dB @ 8000 Hz)
    std::atomic<float> aux2GainDb{std::clamp(initialWooferGain, -40.0f, 30.0f)}; // Woofer Bass gain trim (-40 dB to +30 dB)
    std::atomic<float> masterGainDb{0.0f}; // Master Volume trim (-40 dB to +6 dB)
    std::atomic<float> bassBoostDb{0.0f}; // 0 dB, +6 dB, +12 dB, +18 dB sub-bass punch
    std::atomic<float> bassBoostFreq{60.0f}; // Sub-bass punch center frequency (Hz)
    std::atomic<bool> phaseInvert{false}; // Subwoofer phase inversion (0° vs 180°)
    std::atomic<bool> useTestTone{initialSynth};
    std::atomic<uint8_t> routingMode{static_cast<uint8_t>(initialMode)};
    std::atomic<uint64_t> totalInputFrames{0};
    std::atomic<uint32_t> aux1Starves{0}; // playback found too little buffered audio
    std::atomic<uint32_t> aux2Starves{0};
    std::atomic<uint32_t> ringOverruns{0}; // capture side had to drop audio because a ring was full

    // Guards filter coefficients/state: the HTTP thread retunes them while the audio thread runs them.
    std::mutex dspMutex;

    // Filters & Limiters
    dsp::LinkwitzRileyCrossover crossoverL;
    dsp::LinkwitzRileyCrossover crossoverR;

    // Woofer Curve Shaping Parameters
    std::atomic<int> wooferSlopeOrder{4}; // 2 = 12 dB/oct, 4 = 24 dB/oct, 8 = 48 dB/oct (Brickwall)
    std::atomic<float> wooferKneeQ{0.7071f}; // 0.5 (Critically Damped) to 1.4 (Punchy Knee)
    std::atomic<int> wooferCurveProfile{1}; // 0 = Flat, 1 = Harman Tilt, 2 = Punch Peak (60Hz), 3 = Deep Sub (40Hz), 4 = Custom
    std::atomic<float> wooferEqGainDb{6.0f}; // Curve boost/cut (-18 dB to +18 dB)
    std::atomic<float> wooferEqFreq{75.0f};  // Curve center freq (20 Hz to 200 Hz)
    std::atomic<float> wooferEqQ{0.707f};   // Curve bandwidth / Q (0.2 to 4.0)

    // User-facing EQ / Dynamic Bass / Convolver / Compressor (all access under dspMutex)
    routing::ModuleChain modules(sampleRate);

    // Saved settings (%APPDATA%\MaxxDSP\aux_router.json): applied here, before any filter is first configured.
    // Values are clamped to the same ranges the /api/control handler uses; explicit CLI flags win.
    {
        const tools::RouterSettings& s = saved;
        if (haveSaved) {
            if (!freqFlag) crossoverFreq.store(std::clamp(s.crossoverFreq, 30.0f, 400.0f));
            if (!gainFlag) aux2GainDb.store(std::clamp(s.aux2GainDb, -40.0f, 30.0f));
            if (!modeFlag) routingMode.store(static_cast<uint8_t>(std::clamp(s.routingMode, 0, 4)));
            aux1GainDb.store(std::clamp(s.aux1GainDb, -40.0f, 12.0f));
            aux1BassDb.store(std::clamp(s.aux1BassDb, -12.0f, 12.0f));
            aux1TrebleDb.store(std::clamp(s.aux1TrebleDb, -12.0f, 12.0f));
            masterGainDb.store(std::clamp(s.masterGainDb, -40.0f, 6.0f));
            bassBoostDb.store(std::clamp(s.bassBoostDb, 0.0f, 18.0f));
            bassBoostFreq.store(std::clamp(s.bassBoostFreq, 30.0f, 120.0f));
            phaseInvert.store(s.phaseInvert);
            satelliteHpBypass.store(s.satHpBypass);
            if (s.wooferSlopeOrder == 2 || s.wooferSlopeOrder == 4 || s.wooferSlopeOrder == 8) wooferSlopeOrder.store(s.wooferSlopeOrder);
            wooferKneeQ.store(std::clamp(s.wooferKneeQ, 0.3f, 2.5f));
            wooferCurveProfile.store(std::clamp(s.wooferCurveProfile, 0, 4));
            wooferEqGainDb.store(std::clamp(s.wooferEqGainDb, -18.0f, 18.0f));
            wooferEqFreq.store(std::clamp(s.wooferEqFreq, 20.0f, 200.0f));
            wooferEqQ.store(std::clamp(s.wooferEqQ, 0.2f, 4.0f));
            antiRumbleActive.store(s.antiRumbleActive);
            antiRumbleFreq.store(std::clamp(s.antiRumbleFreq, 10.0f, 80.0f));

            modules.setEqEnabled(s.eqEnabled);
            for (size_t i = 0; i < 10; ++i) modules.setEqBandGain(i, s.eqBands[i]);
            modules.setDynamicBassEnabled(s.dynamicBassEnabled);
            modules.setDynamicBass(s.dynamicBassFreq, s.dynamicBassIntensity);
            modules.setCompressorEnabled(s.compEnabled);
            modules.setCompressor(s.compThreshold, s.compRatio, s.compAttack, s.compRelease, s.compMakeup);
            modules.setConvolverEnabled(s.convolverEnabled);
            modules.setConvolverProfile(s.convolverProfile);
            modules.setConvolverWetDry(s.convolverWetDry);
            std::cout << "[OK] Restored saved settings from " << settingsPath.string() << "\n";
        }
    }

    // Woofer Low-Pass Filter Cascade (Supports 12 dB, 24 dB, and 48 dB/octave)
    dsp::BiquadFilter wooferLp1;
    dsp::BiquadFilter wooferLp2;
    dsp::BiquadFilter wooferLp3;
    dsp::BiquadFilter wooferLp4;

    // Woofer Curve EQ Filter (Harman Low-Shelf or Peaking Parametric)
    dsp::BiquadFilter wooferEqFilter;

    auto updateWooferFilters = [&]() {
        std::lock_guard<std::mutex> lk(dspMutex);
        float fc = crossoverFreq.load(std::memory_order_relaxed);
        float q = wooferKneeQ.load(std::memory_order_relaxed);
        auto lpCoeffs = dsp::BiquadCoefficients::makeFilter(dsp::FilterType::Lowpass, sampleRate, fc, q);
        wooferLp1.setCoefficients(lpCoeffs);
        wooferLp2.setCoefficients(lpCoeffs);
        wooferLp3.setCoefficients(lpCoeffs);
        wooferLp4.setCoefficients(lpCoeffs);

        int profile = wooferCurveProfile.load(std::memory_order_relaxed);
        float eqGain = wooferEqGainDb.load(std::memory_order_relaxed);
        float eqF = wooferEqFreq.load(std::memory_order_relaxed);
        float eqQ = wooferEqQ.load(std::memory_order_relaxed);

        if (profile == 0 || std::abs(eqGain) < 0.05f) {
            wooferEqFilter.reset();
            dsp::BiquadCoefficients unity;
            unity.b0 = 1.0f; unity.b1 = 0.0f; unity.b2 = 0.0f;
            unity.a1 = 0.0f; unity.a2 = 0.0f;
            wooferEqFilter.setCoefficients(unity);
        } else {
            dsp::FilterType ftype = (profile == 1) ? dsp::FilterType::LowShelf : dsp::FilterType::Peaking;
            wooferEqFilter.setCoefficients(
                dsp::BiquadCoefficients::makeFilter(ftype, sampleRate, eqF, eqQ, eqGain)
            );
        }
    };
    updateWooferFilters();

    // Subsonic Anti-Rumble Filter (24 dB/octave HPF cascade)
    dsp::BiquadFilter subsonicFilter1;
    dsp::BiquadFilter subsonicFilter2;
    auto updateSubsonicFilter = [&]() {
        std::lock_guard<std::mutex> lk(dspMutex);
        float f = antiRumbleFreq.load(std::memory_order_relaxed);
        auto coeffs = dsp::BiquadCoefficients::makeFilter(dsp::FilterType::Highpass, sampleRate, f, 0.70710678f);
        subsonicFilter1.setCoefficients(coeffs);
        subsonicFilter2.setCoefficients(coeffs);
    };
    updateSubsonicFilter();

    // Parametric Sub-Bass Punch Filter
    dsp::BiquadFilter bassPunchFilter;
    auto updateBassPunch = [&]() {
        std::lock_guard<std::mutex> lk(dspMutex);
        float boost = bassBoostDb.load(std::memory_order_relaxed);
        float freq = bassBoostFreq.load(std::memory_order_relaxed);
        if (boost > 0.01f) {
            bassPunchFilter.setCoefficients(
                dsp::BiquadCoefficients::makeFilter(dsp::FilterType::LowShelf, sampleRate, freq, 0.707f, boost)
            );
        } else {
            bassPunchFilter.reset();
        }
    };
    updateBassPunch();

    // AUX 1 Bass & Treble Tone Filters (Full-Range normal output shaping)
    dsp::BiquadFilter aux1BassFilterL;
    dsp::BiquadFilter aux1BassFilterR;
    dsp::BiquadFilter aux1TrebleFilterL;
    dsp::BiquadFilter aux1TrebleFilterR;

    auto updateAux1ToneFilters = [&]() {
        std::lock_guard<std::mutex> lk(dspMutex);
        float b = aux1BassDb.load(std::memory_order_relaxed);
        float t = aux1TrebleDb.load(std::memory_order_relaxed);

        if (std::abs(b) > 0.05f) {
            auto bCoeffs = dsp::BiquadCoefficients::makeFilter(dsp::FilterType::LowShelf, sampleRate, 100.0f, 0.7071f, b);
            aux1BassFilterL.setCoefficients(bCoeffs);
            aux1BassFilterR.setCoefficients(bCoeffs);
        } else {
            dsp::BiquadCoefficients unity;
            unity.b0 = 1.0f; unity.b1 = 0.0f; unity.b2 = 0.0f;
            unity.a1 = 0.0f; unity.a2 = 0.0f;
            aux1BassFilterL.setCoefficients(unity);
            aux1BassFilterR.setCoefficients(unity);
        }

        if (std::abs(t) > 0.05f) {
            auto tCoeffs = dsp::BiquadCoefficients::makeFilter(dsp::FilterType::HighShelf, sampleRate, 8000.0f, 0.7071f, t);
            aux1TrebleFilterL.setCoefficients(tCoeffs);
            aux1TrebleFilterR.setCoefficients(tCoeffs);
        } else {
            dsp::BiquadCoefficients unity;
            unity.b0 = 1.0f; unity.b1 = 0.0f; unity.b2 = 0.0f;
            unity.a1 = 0.0f; unity.a2 = 0.0f;
            aux1TrebleFilterL.setCoefficients(unity);
            aux1TrebleFilterR.setCoefficients(unity);
        }
    };
    updateAux1ToneFilters();

    // Limiters: 90ms release on satellites and 150ms on woofer prevents waveform ripple and limiter chatter
    dsp::PeakLimiter limiterAux1;
    dsp::PeakLimiter limiterAux2;
    limiterAux1.configure(sampleRate, -0.1f, 0.0f, 90.0f);
    limiterAux2.configure(sampleRate, -0.1f, 0.0f, 150.0f);

    // Live VU Detectors
    dsp::PeakRmsDetector meterIn;
    dsp::PeakRmsDetector meterAux1;
    dsp::PeakRmsDetector meterAux2;
    meterIn.configure(sampleRate);
    meterAux1.configure(sampleRate);
    meterAux2.configure(sampleRate);

    // Resamplers for arbitrary endpoint sample rates (e.g. 48kHz -> 192kHz Realtek Audio)
    audio::FractionalResampler resamplerAux1;
    audio::FractionalResampler resamplerAux2;
    resamplerAux1.configure(static_cast<uint32_t>(sampleRate), clientAux1.sampleRate(), 2);
    resamplerAux2.configure(static_cast<uint32_t>(sampleRate), clientAux2.sampleRate(), 2);

    // Ring buffers (SPSC - Single Producer, Single Consumer) with 131,072 power-of-two capacity
    audio::SpscRingBuffer<float> ringAux1(131072);
    audio::SpscRingBuffer<float> ringAux2(131072);

    // Pre-fill ring buffers with an 80ms safety cushion (7680 samples) to prevent buffer underrun chatter
    std::vector<float> prefillCushion(7680, 0.0f);
    ringAux1.write(prefillCushion.data(), prefillCushion.size());
    ringAux2.write(prefillCushion.data(), prefillCushion.size());

    // Working audio block memory
    constexpr size_t MAX_BLOCK = 2048;
    std::vector<float> bufInL(MAX_BLOCK, 0.0f);
    std::vector<float> bufInR(MAX_BLOCK, 0.0f);
    std::vector<float> bufLowL(MAX_BLOCK, 0.0f);
    std::vector<float> bufLowR(MAX_BLOCK, 0.0f);
    std::vector<float> bufHighL(MAX_BLOCK, 0.0f);
    std::vector<float> bufHighR(MAX_BLOCK, 0.0f);
    std::vector<float> bufSatInterleaved(MAX_BLOCK * 2, 0.0f);
    std::vector<float> bufWooferInterleaved(MAX_BLOCK * 2, 0.0f);
    std::vector<float> bufAux1Dispatch(MAX_BLOCK * 2, 0.0f);
    std::vector<float> bufAux2Dispatch(MAX_BLOCK * 2, 0.0f);

    auto processChunk = [&](const float* inInterleaved, uint32_t frames) {
        std::lock_guard<std::mutex> lk(dspMutex);
        const float fc = crossoverFreq.load(std::memory_order_relaxed);
        const bool active = crossoverActive.load(std::memory_order_relaxed);
        const bool satBypass = satelliteHpBypass.load(std::memory_order_relaxed) || !active;
        const bool wooferBypass = !active;
        const bool order4 = lrFourthOrder.load(std::memory_order_relaxed);
        const uint8_t mode = routingMode.load(std::memory_order_relaxed);
        const bool invert = phaseInvert.load(std::memory_order_relaxed);
        const float punchDb = bassBoostDb.load(std::memory_order_relaxed);
        const bool enableRumbleFilter = antiRumbleActive.load(std::memory_order_relaxed);

        const float masterGain = std::pow(10.0f, masterGainDb.load(std::memory_order_relaxed) / 20.0f);
        const float satGain = aux1Muted.load(std::memory_order_relaxed) ? 0.0f :
            std::pow(10.0f, aux1GainDb.load(std::memory_order_relaxed) / 20.0f) * masterGain;

        // Woofer gain: full dynamic range up to +30 dB
        const float wooferGain = aux2Muted.load(std::memory_order_relaxed) ? 0.0f :
            std::pow(10.0f, aux2GainDb.load(std::memory_order_relaxed) / 20.0f) * masterGain;

        meterIn.processBlock(inInterleaved, frames * 2);
        totalInputFrames.fetch_add(frames, std::memory_order_relaxed);

        auto orderEnum = order4 ? dsp::CrossoverOrder::FourthOrder : dsp::CrossoverOrder::SecondOrder;
        crossoverL.configureAsymmetric(sampleRate, fc, fc, orderEnum, satBypass, wooferBypass);
        crossoverR.configureAsymmetric(sampleRate, fc, fc, orderEnum, satBypass, wooferBypass);

        // De-interleave
        for (uint32_t f = 0; f < frames; ++f) {
            bufInL[f] = inInterleaved[f * 2 + 0];
            bufInR[f] = inInterleaved[f * 2 + 1];
            modules.processInput(bufInL[f], bufInR[f]); // EQ -> Dynamic Bass -> Convolver (meterIn above stays raw)
        }

        crossoverL.processBlock(bufInL.data(), bufLowL.data(), bufHighL.data(), frames);
        crossoverR.processBlock(bufInR.data(), bufLowR.data(), bufHighR.data(), frames);

        // Acoustic mono bass sum without -6dB attenuation drop
        // Full acoustic power + Woofer Curve Low-Pass (Slope & Knee Q) + Curve EQ + Anti-Rumble + phase control + sub-bass punch
        const int slope = wooferSlopeOrder.load(std::memory_order_relaxed);
        for (uint32_t f = 0; f < frames; ++f) {
            float satL = bufHighL[f] * satGain;
            float satR = bufHighR[f] * satGain;

            // AUX 1 Full-Range Tone Control (Bass & Treble Shaping)
            satL = aux1BassFilterL.processSample(satL);
            satR = aux1BassFilterR.processSample(satR);
            satL = aux1TrebleFilterL.processSample(satL);
            satR = aux1TrebleFilterR.processSample(satR);
            modules.processAux1(satL, satR);

            // Acoustic sum: 0.7071 * (InL + InR) for equal acoustic energy
            float monoBass = 0.7071f * (bufInL[f] + bufInR[f]) * wooferGain;

            // Woofer Low-Pass Cascade Shaping (Slope & Knee Q)
            if (active) {
                monoBass = wooferLp1.processSample(monoBass);
                if (slope >= 4) {
                    monoBass = wooferLp2.processSample(monoBass);
                }
                if (slope >= 8) {
                    monoBass = wooferLp4.processSample(wooferLp3.processSample(monoBass));
                }
            }

            // Woofer Curve EQ Shaper (Harman Tilt or Parametric Peak)
            monoBass = wooferEqFilter.processSample(monoBass);

            // Subsonic Anti-Rumble Filter: cuts off muddy infrasonic flapping (<30 Hz)
            if (enableRumbleFilter) {
                monoBass = subsonicFilter2.processSample(subsonicFilter1.processSample(monoBass));
            }

            // Punch Boost
            if (punchDb > 0.01f) {
                monoBass = bassPunchFilter.processSample(monoBass);
            }

            // Phase Alignment
            if (invert) {
                monoBass = -monoBass;
            }

            monoBass = modules.processWoofer(monoBass);

            bufSatInterleaved[f * 2 + 0] = satL;
            bufSatInterleaved[f * 2 + 1] = satR;
            bufWooferInterleaved[f * 2 + 0] = monoBass;
            bufWooferInterleaved[f * 2 + 1] = monoBass;
        }

        // Dispatch based on Routing Mode
        if (mode == 0) {
            // Mode 1: Dual-Hardware Clean Split (AUX 1 = Satellites Highs Only, AUX 2 = Woofer Bass Only)
            std::copy_n(bufSatInterleaved.data(), frames * 2, bufAux1Dispatch.data());
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else if (mode == 1) {
            // Mode 2: Split Stereo Single Jack (Left = Satellites Highs Only, Right = Woofer Bass Only)
            for (uint32_t f = 0; f < frames; ++f) {
                float satMono = 0.5f * (bufSatInterleaved[f * 2 + 0] + bufSatInterleaved[f * 2 + 1]);
                bufAux1Dispatch[f * 2 + 0] = std::tanh(satMono * 0.95f) / 0.95f;
                bufAux1Dispatch[f * 2 + 1] = std::tanh(bufWooferInterleaved[f * 2 + 0] * 0.95f) / 0.95f;
            }
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else if (mode == 2) {
            // Mode 3: 2.1 Blend Mode (Satellites + Woofer blended on AUX 1)
            const float totalHeadroom = 1.0f + 0.35f * std::max(0.0f, wooferGain - 1.0f);
            const float invHeadroom = 1.0f / totalHeadroom;
            for (uint32_t s = 0; s < frames * 2; ++s) {
                float mixed = (bufSatInterleaved[s] + bufWooferInterleaved[s]) * invHeadroom;
                // Soft saturation curve rounds off transients smoothly, eliminating harsh square-wave buzz
                bufAux1Dispatch[s] = std::tanh(mixed * 0.95f) / 0.95f;
            }
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else if (mode == 3) {
            // Mode 4: Solo Woofer (BASS ONLY)
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux1Dispatch.data());
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else {
            // Mode 5: Solo Satellites (HIGHS ONLY)
            std::copy_n(bufSatInterleaved.data(), frames * 2, bufAux1Dispatch.data());
            std::fill_n(bufAux2Dispatch.data(), frames * 2, 0.0f);
        }

        if (ringAux1.write(bufAux1Dispatch.data(), frames * 2) < frames * 2 ||
            ringAux2.write(bufAux2Dispatch.data(), frames * 2) < frames * 2) {
            ringOverruns.fetch_add(1, std::memory_order_relaxed);
        }

        meterAux1.processBlock(bufAux1Dispatch.data(), frames * 2);
        meterAux2.processBlock(bufAux2Dispatch.data(), frames * 2);
    };

    // Capture packets can exceed MAX_BLOCK (e.g. bursts at 192 kHz): process them in chunks, never truncate.
    auto processAudioBlock = [&](const float* in, uint32_t frameCount) {
        for (uint32_t done = 0; done < frameCount; done += static_cast<uint32_t>(MAX_BLOCK)) {
            processChunk(in + static_cast<size_t>(done) * 2,
                         std::min(frameCount - done, static_cast<uint32_t>(MAX_BLOCK)));
        }
    };

    // Capture Callback from Windows
    capture.setCaptureCallback([&](const float* data, uint32_t frames, uint32_t /*ch*/) {
        if (!useTestTone.load(std::memory_order_relaxed)) {
            processAudioBlock(data, frames);
        }
    });

    // Playback callback shared by both AUX endpoints: ring read -> resample (+ clock-drift trim) -> limiter.
    // Same-rate endpoints take the same path; with no drift to trim the resampler is a bit-exact copy.
    constexpr size_t CUSHION_SAMPLES = 7680;  // 80 ms @ 48 kHz stereo; also the drift-control target
    constexpr size_t DRIFT_DEADBAND  = 2000;  // cushion wander tolerated before the speed is trimmed
    auto makeRender = [&](device::WasapiPlaybackClient& client, audio::SpscRingBuffer<float>& ring,
                          audio::FractionalResampler& resampler, dsp::PeakLimiter& limiter,
                          std::atomic<uint32_t>& starves) {
        return [&, inBuf = std::vector<float>(65536), outBuf = std::vector<float>(65536), rebuffering = true]
               (float* output, uint32_t frameCount, uint32_t chCount) mutable {
            const size_t outSamples = static_cast<size_t>(frameCount) * chCount;
            const double ratio = static_cast<double>(static_cast<uint32_t>(sampleRate)) / client.sampleRate();
            const size_t inFramesNeeded = static_cast<size_t>(std::ceil(frameCount * ratio)) + 4;
            const size_t inSamples = inFramesNeeded * chCount;
            const size_t avail = ring.availableToRead();

            // After a starve stay silent until the cushion is rebuilt, otherwise it keeps stuttering at the edge.
            if (rebuffering) {
                if (avail < std::max(CUSHION_SAMPLES, inSamples)) { std::fill_n(output, outSamples, 0.0f); return; }
                rebuffering = false;
            }
            if (avail < inSamples) {
                rebuffering = true;
                starves.fetch_add(1, std::memory_order_relaxed);
                std::fill_n(output, outSamples, 0.0f);
                return;
            }

            // Proportional clock-drift trim around the cushion target (max +-0.08%): buffer fill steers the speed.
            const double err = static_cast<double>(avail) - static_cast<double>(CUSHION_SAMPLES);
            const double excess = std::max(0.0, std::abs(err) - static_cast<double>(DRIFT_DEADBAND));
            const double drift = std::clamp(std::copysign(excess, err) * 1.0e-7, -0.0008, 0.0008);

            if (inSamples > inBuf.size()) inBuf.resize(inSamples * 2);   // only if an unusually large block shows up
            if (outSamples > outBuf.size()) outBuf.resize(outSamples * 2);
            ring.peek(inBuf.data(), inSamples);
            const size_t consumed = resampler.process(inBuf.data(), inFramesNeeded, outBuf.data(), frameCount, drift);
            ring.discard(consumed * chCount);

            for (size_t i = 0; i < outSamples; ++i) output[i] = limiter.processSample(outBuf[i]);
        };
    };
    clientAux1.setRenderCallback(makeRender(clientAux1, ringAux1, resamplerAux1, limiterAux1, aux1Starves));
    clientAux2.setRenderCallback(makeRender(clientAux2, ringAux2, resamplerAux2, limiterAux2, aux2Starves));

    // Start all audio pipelines
    clientAux1.start();
    clientAux2.start();
    capture.start();

    // Test Synth Generator (50 Hz Sub-bass + 800 Hz High tone)
    std::atomic<uint64_t> synthPhase{0};
    std::atomic<bool> synthRunning{true};
    std::thread synthThread([&]() {
        std::vector<float> synthBlock(512 * 2, 0.0f);
        constexpr float pi2 = 2.0f * static_cast<float>(std::numbers::pi);

        while (synthRunning.load(std::memory_order_relaxed)) {
            if (useTestTone.load(std::memory_order_relaxed)) {
                uint64_t start = synthPhase.fetch_add(512, std::memory_order_relaxed);

                for (uint32_t f = 0; f < 512; ++f) {
                    float t = static_cast<float>(start + f) / sampleRate;
                    float subBass = 0.40f * std::sin(pi2 * 50.0f * t);
                    float satHigh = 0.20f * std::sin(pi2 * 800.0f * t);

                    synthBlock[f * 2 + 0] = subBass + satHigh;
                    synthBlock[f * 2 + 1] = subBass + satHigh;
                }
                processAudioBlock(synthBlock.data(), 512);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });

    // Dynamic endpoint reconfiguration requests from UI
    std::atomic<bool> reconfigRequested{false};
    std::atomic<int> targetAux1{-1};
    std::atomic<int> targetAux2{-1};

    // Embedded HTTP Server for Studio Control Center UI
    maxxdsp::net::HttpServer server;
    bool serverRunning = server.start(httpPort, [&](const maxxdsp::net::HttpRequest& req) -> maxxdsp::net::HttpResponse {
        maxxdsp::net::HttpResponse res;
        if (req.path == "/" || req.path == "/index.html") {
            res.contentType = "text/html; charset=utf-8";
            res.body = loadWebUiHtml();
            return res;
        }

        if (req.path == "/api/devices") {
            std::ostringstream json;
            json << "{\"ingest\":\"MaxxDSP Audio Device\","
                 << "\"aux1Idx\":" << chosenAux1 << ","
                 << "\"aux2Idx\":" << chosenAux2 << ","
                 << "\"devices\":[";
            for (size_t p = 0; p < physicalIndices.size(); ++p) {
                if (p > 0) json << ",";
                size_t rawIdx = physicalIndices[p];
                std::wstring wName = allDevices[rawIdx].friendlyName;
                int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wName.c_str(), -1, nullptr, 0, nullptr, nullptr);
                std::string name(utf8Len > 1 ? utf8Len - 1 : 0, '\0');
                if (utf8Len > 1) {
                    WideCharToMultiByte(CP_UTF8, 0, wName.c_str(), -1, name.data(), utf8Len, nullptr, nullptr);
                }
                for (size_t pos = 0; (pos = name.find('\"', pos)) != std::string::npos; pos += 2) {
                    name.replace(pos, 1, "\\\"");
                }
                json << "{\"idx\":" << (p + 1)
                     << ",\"name\":\"" << name << "\""
                     << ",\"isDefault\":" << (allDevices[rawIdx].id == defaultDev.id ? "true" : "false")
                     << "}";
            }
            json << "]}";
            res.contentType = "application/json";
            res.body = json.str();
            return res;
        }

        if (req.path == "/api/status") {
            std::ostringstream mod;
            {
                std::lock_guard<std::mutex> lk(dspMutex);
                auto b = [](bool v) { return v ? "true" : "false"; };
                mod << ",\"eqEnabled\":" << b(modules.eqEnabled()) << ",\"eqBands\":[";
                for (size_t i = 0; i < 10; ++i) mod << (i ? "," : "") << modules.eqBandGain(i);
                mod << "],\"dynamicBassEnabled\":" << b(modules.dynamicBassEnabled())
                    << ",\"dynamicBassIntensity\":" << modules.dynamicBassIntensity()
                    << ",\"dynamicBassFreq\":" << modules.dynamicBassFreq()
                    << ",\"compEnabled\":" << b(modules.compressorEnabled())
                    << ",\"compThreshold\":" << modules.compThreshold()
                    << ",\"compRatio\":" << modules.compRatio()
                    << ",\"compAttack\":" << modules.compAttack()
                    << ",\"compRelease\":" << modules.compRelease()
                    << ",\"compMakeup\":" << modules.compMakeup()
                    << ",\"meterCompGr\":" << modules.gainReductionDb()
                    << ",\"convolverEnabled\":" << b(modules.convolverEnabled())
                    << ",\"convolverProfile\":" << modules.convolverProfile()
                    << ",\"convolverWetDry\":" << modules.convolverWetDry();
            }
            std::ostringstream json;
            json << "{\"apiVersion\":1,\"engine\":\"cpp-router\""
                 << ",\"crossoverFreq\":" << crossoverFreq.load(std::memory_order_relaxed)
                 << ",\"satHpBypass\":" << (satelliteHpBypass.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"crossoverActive\":" << (crossoverActive.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"lrFourthOrder\":" << (lrFourthOrder.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"antiRumbleActive\":" << (antiRumbleActive.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"antiRumbleFreq\":" << antiRumbleFreq.load(std::memory_order_relaxed)
                 << ",\"bassBoostDb\":" << bassBoostDb.load(std::memory_order_relaxed)
                 << ",\"aux1GainDb\":" << aux1GainDb.load(std::memory_order_relaxed)
                 << ",\"aux1BassDb\":" << aux1BassDb.load(std::memory_order_relaxed)
                 << ",\"aux1TrebleDb\":" << aux1TrebleDb.load(std::memory_order_relaxed)
                 << ",\"aux2GainDb\":" << aux2GainDb.load(std::memory_order_relaxed)
                 << ",\"masterGainDb\":" << masterGainDb.load(std::memory_order_relaxed)
                 << ",\"aux1Muted\":" << (aux1Muted.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"aux2Muted\":" << (aux2Muted.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"masterRate\":" << static_cast<uint32_t>(sampleRate)
                 << ",\"aux1SampleRate\":" << clientAux1.sampleRate()
                 << ",\"aux2SampleRate\":" << clientAux2.sampleRate()
                 << ",\"aux1Underruns\":" << clientAux1.underrunCount()
                 << ",\"aux2Underruns\":" << clientAux2.underrunCount()
                 << ",\"aux1Starves\":" << aux1Starves.load(std::memory_order_relaxed)
                 << ",\"aux2Starves\":" << aux2Starves.load(std::memory_order_relaxed)
                 << ",\"ringOverruns\":" << ringOverruns.load(std::memory_order_relaxed)
                 << ",\"phaseInvert\":" << (phaseInvert.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"useTestTone\":" << (useTestTone.load(std::memory_order_relaxed) ? "true" : "false")
                 << ",\"routingMode\":" << static_cast<int>(routingMode.load(std::memory_order_relaxed))
                 << ",\"wooferSlopeOrder\":" << wooferSlopeOrder.load(std::memory_order_relaxed)
                 << ",\"wooferKneeQ\":" << wooferKneeQ.load(std::memory_order_relaxed)
                 << ",\"wooferCurveProfile\":" << wooferCurveProfile.load(std::memory_order_relaxed)
                 << ",\"wooferEqGainDb\":" << wooferEqGainDb.load(std::memory_order_relaxed)
                 << ",\"wooferEqFreq\":" << wooferEqFreq.load(std::memory_order_relaxed)
                 << ",\"wooferEqQ\":" << wooferEqQ.load(std::memory_order_relaxed)
                 << ",\"meterIn\":" << meterIn.peakDb()
                 << ",\"meterAux1\":" << meterAux1.peakDb()
                 << ",\"meterAux2\":" << meterAux2.peakDb()
                 << mod.str()
                 << "}";
            res.contentType = "application/json";
            res.body = json.str();
            return res;
        }

        if (req.path == "/api/control") {
            auto parseParam = [&](const std::string& key) -> std::string {
                return tools::queryParam(req.query.empty() ? req.body : req.query, key);
            };

            // All-or-nothing: a bad or non-finite number rejects the whole request (HttpServer turns the
            // throw into HTTP 400) before any control in it is applied.
            if (!tools::controlRequestIsValid(req.query.empty() ? req.body : req.query)) {
                throw std::invalid_argument("invalid control value");
            }

            std::string cXover = parseParam("crossoverFreq");
            if (!cXover.empty()) {
                float f = std::clamp(std::stof(cXover), 30.0f, 400.0f);
                crossoverFreq.store(f);
                updateWooferFilters();
            }

            std::string cSlope = parseParam("wooferSlope");
            if (!cSlope.empty()) {
                int s = std::stoi(cSlope);
                if (s == 2 || s == 4 || s == 8) {
                    wooferSlopeOrder.store(s);
                    updateWooferFilters();
                }
            }

            std::string cKneeQ = parseParam("wooferKneeQ");
            if (!cKneeQ.empty()) {
                float q = std::clamp(std::stof(cKneeQ), 0.3f, 2.5f);
                wooferKneeQ.store(q);
                updateWooferFilters();
            }

            std::string cProfile = parseParam("wooferProfile");
            if (!cProfile.empty()) {
                int p = std::clamp(std::stoi(cProfile), 0, 4);
                wooferCurveProfile.store(p);
                if (p == 0) { // Flat
                    wooferEqGainDb.store(0.0f);
                } else if (p == 1) { // Harman Cinema Tilt
                    wooferEqGainDb.store(6.0f);
                    wooferEqFreq.store(75.0f);
                    wooferEqQ.store(0.707f);
                } else if (p == 2) { // Punch Slam
                    wooferEqGainDb.store(8.0f);
                    wooferEqFreq.store(60.0f);
                    wooferEqQ.store(1.2f);
                } else if (p == 3) { // Deep Sub 808
                    wooferEqGainDb.store(9.0f);
                    wooferEqFreq.store(42.0f);
                    wooferEqQ.store(1.0f);
                }
                updateWooferFilters();
            }

            std::string cEqGain = parseParam("wooferEqGain");
            if (!cEqGain.empty()) {
                float g = std::clamp(std::stof(cEqGain), -18.0f, 18.0f);
                wooferEqGainDb.store(g);
                updateWooferFilters();
            }

            std::string cEqFreq = parseParam("wooferEqFreq");
            if (!cEqFreq.empty()) {
                float f = std::clamp(std::stof(cEqFreq), 20.0f, 200.0f);
                wooferEqFreq.store(f);
                updateWooferFilters();
            }

            std::string cEqQ = parseParam("wooferEqQ");
            if (!cEqQ.empty()) {
                float q = std::clamp(std::stof(cEqQ), 0.2f, 4.0f);
                wooferEqQ.store(q);
                updateWooferFilters();
            }

            std::string cWooferGain = parseParam("wooferGainDb");
            if (!cWooferGain.empty()) {
                float g = std::clamp(std::stof(cWooferGain), -40.0f, 30.0f);
                aux2GainDb.store(g);
                aux2Muted.store(false);
            }

            std::string cAux1Gain = parseParam("aux1GainDb");
            if (!cAux1Gain.empty()) {
                float g = std::clamp(std::stof(cAux1Gain), -40.0f, 12.0f);
                aux1GainDb.store(g);
                aux1Muted.store(false);
            }

            std::string cAux1Bass = parseParam("aux1BassDb");
            if (!cAux1Bass.empty()) {
                float b = std::clamp(std::stof(cAux1Bass), -12.0f, 12.0f);
                aux1BassDb.store(b);
                updateAux1ToneFilters();
            }

            std::string cAux1Treble = parseParam("aux1TrebleDb");
            if (!cAux1Treble.empty()) {
                float t = std::clamp(std::stof(cAux1Treble), -12.0f, 12.0f);
                aux1TrebleDb.store(t);
                updateAux1ToneFilters();
            }

            std::string cMasterGain = parseParam("masterGainDb");
            if (!cMasterGain.empty()) {
                float g = std::clamp(std::stof(cMasterGain), -40.0f, 6.0f);
                masterGainDb.store(g);
            }

            if (!parseParam("toggleAux1Mute").empty()) {
                aux1Muted.store(!aux1Muted.load());
            }

            if (!parseParam("toggleAux2Mute").empty() || !parseParam("toggleWooferMute").empty()) {
                aux2Muted.store(!aux2Muted.load());
            }

            if (!parseParam("soloAux1").empty()) {
                aux1Muted.store(false);
                aux2Muted.store(true);
            }

            if (!parseParam("soloAux2").empty()) {
                aux1Muted.store(true);
                aux2Muted.store(false);
            }

            if (!parseParam("unmuteAll").empty()) {
                aux1Muted.store(false);
                aux2Muted.store(false);
            }

            std::string cMode = parseParam("routingMode");
            if (!cMode.empty()) {
                uint8_t m = static_cast<uint8_t>(std::clamp(std::stoi(cMode), 0, 4));
                routingMode.store(m);
            }

            if (!parseParam("toggleSatHp").empty()) {
                satelliteHpBypass.store(!satelliteHpBypass.load());
            }

            if (!parseParam("toggleSlope").empty()) {
                int s = wooferSlopeOrder.load();
                s = (s == 2) ? 4 : (s == 4) ? 8 : 2;
                wooferSlopeOrder.store(s);
                updateWooferFilters();
            }

            if (!parseParam("togglePhase").empty()) {
                phaseInvert.store(!phaseInvert.load());
            }

            if (!parseParam("toggleTestTone").empty()) {
                useTestTone.store(!useTestTone.load());
            }

            std::string cRumble = parseParam("antiRumbleFreq");
            if (!cRumble.empty()) {
                float f = std::stof(cRumble);
                if (f <= 1.0f) {
                    antiRumbleActive.store(false);
                } else {
                    antiRumbleActive.store(true);
                    antiRumbleFreq.store(f);
                    updateSubsonicFilter();
                }
            }

            std::string cPunch = parseParam("bassBoostDb");
            if (!cPunch.empty()) {
                float b = std::clamp(std::stof(cPunch), 0.0f, 18.0f);
                bassBoostDb.store(b);
                updateBassPunch();
            }

            // --- EQ / Dynamic Bass / Compressor / Convolver (field names shared with the Rust server) ---
            // Parse everything first (std::sto* throws -> HttpServer answers 400 before anything is applied).
            {
                float bandVal[10] = {};
                bool bandSet[10] = {};
                for (int i = 0; i < 10; ++i) {
                    const std::string s = parseParam("eqBand" + std::to_string(i));
                    if (!s.empty()) { bandVal[i] = std::stof(s); bandSet[i] = true; }
                }
                const std::string cPreset = parseParam("eqPreset");
                const std::string cDbFreq = parseParam("dynamicBassFreq");
                const std::string cDbInt = parseParam("dynamicBassIntensity");
                const std::string cThr = parseParam("compThreshold");
                const std::string cRat = parseParam("compRatio");
                const std::string cAtk = parseParam("compAttack");
                const std::string cRel = parseParam("compRelease");
                const std::string cMk = parseParam("compMakeup");
                const std::string cProf = parseParam("convolverProfile");
                const std::string cWet = parseParam("convolverWetDry");
                const float dbFreq = cDbFreq.empty() ? 0.0f : std::stof(cDbFreq);
                const float dbInt = cDbInt.empty() ? 0.0f : std::stof(cDbInt);
                const float thr = cThr.empty() ? 0.0f : std::stof(cThr);
                const float rat = cRat.empty() ? 0.0f : std::stof(cRat);
                const float atk = cAtk.empty() ? 0.0f : std::stof(cAtk);
                const float rel = cRel.empty() ? 0.0f : std::stof(cRel);
                const float mk = cMk.empty() ? 0.0f : std::stof(cMk);
                const int prof = cProf.empty() ? 0 : std::stoi(cProf);
                const float wet = cWet.empty() ? 0.0f : std::stof(cWet);

                std::lock_guard<std::mutex> lk(dspMutex);
                if (!parseParam("toggleEq").empty()) modules.setEqEnabled(!modules.eqEnabled());
                if (!cPreset.empty()) modules.loadEqPreset(cPreset);
                for (size_t i = 0; i < 10; ++i) if (bandSet[i]) modules.setEqBandGain(i, bandVal[i]);

                if (!parseParam("toggleDynamicBass").empty()) modules.setDynamicBassEnabled(!modules.dynamicBassEnabled());
                if (!cDbFreq.empty() || !cDbInt.empty()) {
                    modules.setDynamicBass(cDbFreq.empty() ? modules.dynamicBassFreq() : dbFreq,
                                           cDbInt.empty() ? modules.dynamicBassIntensity() : dbInt);
                }

                if (!parseParam("toggleComp").empty()) modules.setCompressorEnabled(!modules.compressorEnabled());
                if (!cThr.empty() || !cRat.empty() || !cAtk.empty() || !cRel.empty() || !cMk.empty()) {
                    modules.setCompressor(cThr.empty() ? modules.compThreshold() : thr,
                                          cRat.empty() ? modules.compRatio() : rat,
                                          cAtk.empty() ? modules.compAttack() : atk,
                                          cRel.empty() ? modules.compRelease() : rel,
                                          cMk.empty() ? modules.compMakeup() : mk);
                }

                if (!parseParam("toggleConvolver").empty()) modules.setConvolverEnabled(!modules.convolverEnabled());
                if (!cProf.empty()) modules.setConvolverProfile(prof);
                if (!cWet.empty()) modules.setConvolverWetDry(wet);
            }

            if (!parseParam("reset").empty()) {
                {
                    std::lock_guard<std::mutex> lk(dspMutex);
                    modules.restoreDefaults();
                }
                aux1GainDb.store(0.0f);
                aux1BassDb.store(0.0f);
                aux1TrebleDb.store(0.0f);
                updateAux1ToneFilters();
                aux1Muted.store(false);
                aux2GainDb.store(6.0f);
                bassBoostDb.store(0.0f);
                updateBassPunch();
                satelliteHpBypass.store(true);
                crossoverFreq.store(100.0f);
                wooferSlopeOrder.store(4);
                wooferKneeQ.store(0.7071f);
                wooferCurveProfile.store(1);
                wooferEqGainDb.store(6.0f);
                wooferEqFreq.store(75.0f);
                wooferEqQ.store(0.707f);
                updateWooferFilters();
                antiRumbleActive.store(true);
                antiRumbleFreq.store(30.0f);
                updateSubsonicFilter();
                phaseInvert.store(false);
                aux2Muted.store(false);
            }

            res.body = "{\"status\":\"ok\"}";
            return res;
        }

        if (req.path == "/api/switch_devices") {
            auto parseParam = [&](const std::string& key) -> std::string {
                return tools::queryParam(req.query, key);
            };

            std::string s1 = parseParam("aux1");
            std::string s2 = parseParam("aux2");
            if (!s1.empty() && !s2.empty()) {
                targetAux1.store(std::stoi(s1));
                targetAux2.store(std::stoi(s2));
                reconfigRequested.store(true);
            }
            res.body = "{\"status\":\"switch_scheduled\"}";
            return res;
        }

        res.statusCode = 404;
        res.body = "{\"error\":\"Not Found\"}";
        return res;
    });

    if (serverRunning && !noGui && runSeconds == 0) {
        std::wstring edgeCmd = L"--app=http://localhost:" + std::to_wstring(httpPort) + L" --window-size=1180,820";
        HINSTANCE hInst = ShellExecuteW(NULL, L"open", L"msedge.exe", edgeCmd.c_str(), NULL, SW_SHOWNORMAL);
        if ((INT_PTR)hInst <= 32) {
            std::wstring url = L"http://localhost:" + std::to_wstring(httpPort);
            ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
        }
    }

    std::cout << "\x1b[2J\x1b[H";
    std::string statusMsg = initialSynth ? "Source: Dual-Tone Synth (50 Hz Sub + 800 Hz Highs)" : "System active. Play YouTube/Spotify or press [T] to toggle the dual-tone test synth.";

    // Snapshot of every persisted value (mutes, test tone and device choice are deliberately left out).
    auto captureSettings = [&]() {
        tools::RouterSettings s;
        s.aux1GainDb = aux1GainDb.load(); s.aux1BassDb = aux1BassDb.load(); s.aux1TrebleDb = aux1TrebleDb.load();
        s.aux2GainDb = aux2GainDb.load(); s.masterGainDb = masterGainDb.load();
        s.bassBoostDb = bassBoostDb.load(); s.bassBoostFreq = bassBoostFreq.load();
        s.phaseInvert = phaseInvert.load(); s.routingMode = routingMode.load();
        s.satHpBypass = satelliteHpBypass.load(); s.wooferSlopeOrder = wooferSlopeOrder.load();
        s.wooferKneeQ = wooferKneeQ.load(); s.wooferCurveProfile = wooferCurveProfile.load();
        s.wooferEqGainDb = wooferEqGainDb.load(); s.wooferEqFreq = wooferEqFreq.load(); s.wooferEqQ = wooferEqQ.load();
        s.antiRumbleActive = antiRumbleActive.load(); s.antiRumbleFreq = antiRumbleFreq.load();
        s.crossoverFreq = crossoverFreq.load();
        std::lock_guard<std::mutex> lk(dspMutex);
        s.eqEnabled = modules.eqEnabled();
        for (size_t i = 0; i < 10; ++i) s.eqBands[i] = modules.eqBandGain(i);
        s.dynamicBassEnabled = modules.dynamicBassEnabled(); s.dynamicBassFreq = modules.dynamicBassFreq();
        s.dynamicBassIntensity = modules.dynamicBassIntensity();
        s.compEnabled = modules.compressorEnabled(); s.compThreshold = modules.compThreshold();
        s.compRatio = modules.compRatio(); s.compAttack = modules.compAttack();
        s.compRelease = modules.compRelease(); s.compMakeup = modules.compMakeup();
        s.convolverEnabled = modules.convolverEnabled(); s.convolverProfile = modules.convolverProfile();
        s.convolverWetDry = modules.convolverWetDry();
        s.aux1DeviceId = wideToUtf8(allDevices[aux1RawIdx].id);
        s.aux2DeviceId = wideToUtf8(allDevices[aux2RawIdx].id);
        return s;
    };
    // Autosave: poll for changes; write once the values have been steady for ~1 s (covers HTTP and hotkeys alike).
    std::string lastSavedJson = captureSettings().toJson();
    std::string lastSeenJson = lastSavedJson;
    auto lastChange = std::chrono::steady_clock::now();
    auto nextPoll = lastChange;

    auto startTime = std::chrono::steady_clock::now();
    bool running = true;
    while (running) {
        if (runSeconds > 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - startTime).count();
            if (elapsed >= runSeconds) {
                running = false;
                break;
            }
        }

        {
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextPoll) {
                nextPoll = now + std::chrono::milliseconds(250);
                const std::string cur = captureSettings().toJson();
                if (cur != lastSeenJson) { lastSeenJson = cur; lastChange = now; }
                if (cur != lastSavedJson && now - lastChange >= std::chrono::seconds(1)) {
                    if (captureSettings().save(settingsPath)) lastSavedJson = cur;
                    else lastChange = now + std::chrono::seconds(10); // don't hammer a failing disk
                }
            }
        }

        // Handle dynamic device switching from UI
        if (reconfigRequested.load(std::memory_order_relaxed)) {
            int newA1 = targetAux1.load();
            int newA2 = targetAux2.load();
            if (newA1 >= 1 && newA1 <= static_cast<int>(physicalIndices.size()) &&
                newA2 >= 1 && newA2 <= static_cast<int>(physicalIndices.size())) {
                clientAux1.stop();
                clientAux2.stop();

                chosenAux1 = newA1;
                chosenAux2 = newA2;
                aux1RawIdx = physicalIndices[chosenAux1 - 1];
                aux2RawIdx = physicalIndices[chosenAux2 - 1];

                clientAux1.initialize(allDevices[aux1RawIdx].id);
                clientAux2.initialize(allDevices[aux2RawIdx].id);

                resamplerAux1.configure(static_cast<uint32_t>(sampleRate), clientAux1.sampleRate(), 2);
                resamplerAux2.configure(static_cast<uint32_t>(sampleRate), clientAux2.sampleRate(), 2);

                ringAux1.reset();
                ringAux2.reset();
                ringAux1.write(prefillCushion.data(), prefillCushion.size());
                ringAux2.write(prefillCushion.data(), prefillCushion.size());

                clientAux1.start();
                clientAux2.start();
                statusMsg = "Hardware Switched to AUX 1: [" + std::to_string(chosenAux1) + "] | AUX 2: [" + std::to_string(chosenAux2) + "]";
            }
            reconfigRequested.store(false);
        }

        if (_kbhit()) {
            int key = _getch();
            if (key == 0 || key == 224) {
                // Extended keys (Arrow keys)
                int ext = _getch();
                if (ext == 72) { // Up Arrow -> Increase Woofer Bass Gain (+2 dB)
                    float g = aux2GainDb.load() + 2.0f;
                    if (g > 30.0f) g = 30.0f;
                    aux2GainDb.store(g);
                    aux2Muted.store(false);
                    statusMsg = "Woofer Bass Volume: " + std::to_string(static_cast<int>(g)) + " dB";
                } else if (ext == 80) { // Down Arrow -> Decrease Woofer Bass Gain (-2 dB)
                    float g = aux2GainDb.load() - 2.0f;
                    if (g < -40.0f) g = -40.0f;
                    aux2GainDb.store(g);
                    statusMsg = "Woofer Bass Volume: " + std::to_string(static_cast<int>(g)) + " dB";
                } else if (ext == 75) { // Left Arrow -> Lower Crossover Cutoff Freq (-5 Hz)
                    float f = crossoverFreq.load() - 5.0f;
                    if (f < 30.0f) f = 30.0f;
                    crossoverFreq.store(f);
                    statusMsg = "Crossover Cutoff set to " + std::to_string(static_cast<int>(f)) + " Hz (Satellites > " + std::to_string(static_cast<int>(f)) + " Hz, Woofer < " + std::to_string(static_cast<int>(f)) + " Hz)";
                } else if (ext == 77) { // Right Arrow -> Raise Crossover Cutoff Freq (+5 Hz)
                    float f = crossoverFreq.load() + 5.0f;
                    if (f > 400.0f) f = 400.0f;
                    crossoverFreq.store(f);
                    statusMsg = "Crossover Cutoff set to " + std::to_string(static_cast<int>(f)) + " Hz (Satellites > " + std::to_string(static_cast<int>(f)) + " Hz, Woofer < " + std::to_string(static_cast<int>(f)) + " Hz)";
                }
            } else if (key == 'q' || key == 'Q' || key == 27) {
                running = false;
                break;
            } else if (key == '1') {
                routingMode.store(0);
                statusMsg = "Routing: [DUAL HARDWARE SPLIT] (AUX 1 = Satellites Highs Only, AUX 2 = Woofer Bass Only)";
            } else if (key == '2') {
                routingMode.store(1);
                statusMsg = "Routing: [SPLIT-STEREO SINGLE JACK] (Left = Satellites Highs Only, Right = Woofer Bass Only)";
            } else if (key == '3') {
                routingMode.store(2);
                statusMsg = "Routing: [2.1 BLEND] (Satellites + Woofer blended on AUX 1)";
            } else if (key == '4') {
                routingMode.store(3);
                statusMsg = "Routing: [SOLO WOOFER] (Hear BASS ONLY < " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz)";
            } else if (key == '5') {
                routingMode.store(4);
                statusMsg = "Routing: [SOLO SATELLITES] (Hear HIGHS ONLY > " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz)";
            } else if (key == 'w' || key == 'W') {
                float g = aux2GainDb.load() + 2.0f;
                if (g > 30.0f) g = 30.0f;
                aux2GainDb.store(g);
                aux2Muted.store(false);
                statusMsg = "Woofer Bass Volume: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 's' || key == 'S') {
                float g = aux2GainDb.load() - 2.0f;
                if (g < -40.0f) g = -40.0f;
                aux2GainDb.store(g);
                statusMsg = "Woofer Bass Volume: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 'v' || key == 'V') {
                std::cout << "\n\nEnter Woofer Gain in dB (-40 to +30): ";
                float newGain = 0.0f;
                if (std::cin >> newGain) {
                    newGain = std::clamp(newGain, -40.0f, 30.0f);
                    aux2GainDb.store(newGain);
                    aux2Muted.store(false);
                    statusMsg = "Woofer Bass Volume set to " + std::to_string(static_cast<int>(newGain)) + " dB";
                }
                std::cout << "\x1b[2J\x1b[H";
            } else if (key == 'f' || key == 'F') {
                std::cout << "\n\nEnter Crossover Cutoff Frequency in Hz (30 to 400): ";
                float newFreq = 0.0f;
                if (std::cin >> newFreq) {
                    newFreq = std::clamp(newFreq, 30.0f, 400.0f);
                    crossoverFreq.store(newFreq);
                    statusMsg = "Crossover Cutoff set to " + std::to_string(static_cast<int>(newFreq)) + " Hz";
                }
                std::cout << "\x1b[2J\x1b[H";
            } else if (key == 'h' || key == 'H') {
                bool hp = !satelliteHpBypass.load();
                satelliteHpBypass.store(hp);
                statusMsg = hp ? "Satellite High-Pass: [BYPASSED / FULL RANGE (Bass included on satellites)]" :
                                 "Satellite High-Pass: [ACTIVE: NO BASS ON SATELLITES (Cutoff at " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz)]";
            } else if (key == 'u' || key == 'U') {
                // Cycle Anti-Rumble Subsonic Filter: 30 Hz -> 25 Hz -> 35 Hz -> OFF -> 30 Hz
                if (!antiRumbleActive.load()) {
                    antiRumbleActive.store(true);
                    antiRumbleFreq.store(30.0f);
                    updateSubsonicFilter();
                    statusMsg = "Anti-Rumble Filter: [ACTIVE: 30 Hz Cutoff (Tight, Clean & Punchy)]";
                } else {
                    float f = antiRumbleFreq.load();
                    if (f < 28.0f) {
                        antiRumbleFreq.store(35.0f);
                        updateSubsonicFilter();
                        statusMsg = "Anti-Rumble Filter: [ACTIVE: 35 Hz Cutoff (Maximum Tightness / No Flapping)]";
                    } else if (f < 32.0f) {
                        antiRumbleFreq.store(25.0f);
                        updateSubsonicFilter();
                        statusMsg = "Anti-Rumble Filter: [ACTIVE: 25 Hz Cutoff (Deep & Clean)]";
                    } else {
                        antiRumbleActive.store(false);
                        statusMsg = "Anti-Rumble Filter: [OFF / BYPASSED (Can Rumble)]";
                    }
                }
            } else if (key == 'b' || key == 'B') {
                // Cycle Sub-Bass Punch: 0dB -> +6dB -> +12dB -> +18dB -> 0dB
                float cur = bassBoostDb.load();
                if (cur < 5.0f) bassBoostDb.store(6.0f);
                else if (cur < 11.0f) bassBoostDb.store(12.0f);
                else if (cur < 17.0f) bassBoostDb.store(18.0f);
                else bassBoostDb.store(0.0f);
                updateBassPunch();
                statusMsg = "Sub-Bass Punch Boost: +" + std::to_string(static_cast<int>(bassBoostDb.load())) + " dB @ 60 Hz";
            } else if (key == 'p' || key == 'P') {
                bool inv = !phaseInvert.load();
                phaseInvert.store(inv);
                statusMsg = inv ? "Subwoofer Phase: [INVERTED 180°] (Acoustic cancellation resolved)" : "Subwoofer Phase: [NORMAL 0°]";
            } else if (key == 'o' || key == 'O') {
                int s = wooferSlopeOrder.load();
                s = (s == 2) ? 4 : (s == 4) ? 8 : 2;
                wooferSlopeOrder.store(s);
                updateWooferFilters();
                statusMsg = "Woofer Roll-Off Slope: [" + std::to_string(s * 6) + " dB/octave " +
                            (s == 2 ? "Smooth 2nd Order" : s == 4 ? "Standard LR4" : "Brickwall 8th Order") + "]";
            } else if (key == 'k' || key == 'K') {
                float q = wooferKneeQ.load();
                if (q < 0.6f) q = 0.7071f;
                else if (q < 0.85f) q = 1.0f;
                else if (q < 1.15f) q = 1.35f;
                else q = 0.5f;
                wooferKneeQ.store(q);
                updateWooferFilters();
                statusMsg = "Woofer Knee Resonance Q set to " + std::to_string(q).substr(0, 4) +
                            (q >= 1.2f ? " [Max Slam Knee]" : q >= 0.9f ? " [Punchy Knee]" : q >= 0.6f ? " [Smooth Butterworth]" : " [Critically Damped]");
            } else if (key == 'e' || key == 'E') {
                int p = (wooferCurveProfile.load() + 1) % 4;
                wooferCurveProfile.store(p);
                if (p == 0) {
                    wooferEqGainDb.store(0.0f);
                    statusMsg = "Woofer Curve Profile: [STUDIO FLAT]";
                } else if (p == 1) {
                    wooferEqGainDb.store(6.0f); wooferEqFreq.store(75.0f); wooferEqQ.store(0.707f);
                    statusMsg = "Woofer Curve Profile: [HARMAN CINEMA BASS TILT (+6 dB @ 75 Hz)]";
                } else if (p == 2) {
                    wooferEqGainDb.store(8.0f); wooferEqFreq.store(60.0f); wooferEqQ.store(1.2f);
                    statusMsg = "Woofer Curve Profile: [PUNCH SLAM (+8 dB @ 60 Hz)]";
                } else if (p == 3) {
                    wooferEqGainDb.store(9.0f); wooferEqFreq.store(42.0f); wooferEqQ.store(1.0f);
                    statusMsg = "Woofer Curve Profile: [DEEP SUB 808 (+9 dB @ 42 Hz)]";
                }
                updateWooferFilters();
            } else if (key == 'm' || key == 'M') {
                bool m = !aux2Muted.load();
                aux2Muted.store(m);
                statusMsg = m ? "Woofer Bass [MUTED]" : "Woofer Bass [UNMUTED]";
            } else if (key == 'r' || key == 'R') {
                aux1GainDb.store(0.0f);
                aux1BassDb.store(0.0f);
                aux1TrebleDb.store(0.0f);
                updateAux1ToneFilters();
                aux1Muted.store(false);
                aux2GainDb.store(6.0f);
                bassBoostDb.store(0.0f);
                updateBassPunch();
                satelliteHpBypass.store(true);
                crossoverFreq.store(100.0f);
                wooferSlopeOrder.store(4);
                wooferKneeQ.store(0.7071f);
                wooferCurveProfile.store(1);
                wooferEqGainDb.store(6.0f);
                wooferEqFreq.store(75.0f);
                wooferEqQ.store(0.707f);
                updateWooferFilters();
                antiRumbleActive.store(true);
                antiRumbleFreq.store(30.0f);
                updateSubsonicFilter();
                phaseInvert.store(false);
                aux2Muted.store(false);
                statusMsg = "Defaults Restored: Dual Split (100 Hz, AUX 1 Full-Range Normal Bass+Treble, AUX 2 Sub, Harman Bass Curve)";
            } else if (key == '+' || key == '=') {
                float f = crossoverFreq.load() + 5.0f;
                if (f > 400.0f) f = 400.0f;
                crossoverFreq.store(f);
                updateWooferFilters();
                statusMsg = "Crossover Cutoff set to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == '-' || key == '_') {
                float f = crossoverFreq.load() - 5.0f;
                if (f < 30.0f) f = 30.0f;
                crossoverFreq.store(f);
                updateWooferFilters();
                statusMsg = "Crossover Cutoff set to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == 'c' || key == 'C') {
                bool b = !crossoverActive.load();
                crossoverActive.store(b);
                statusMsg = b ? "Crossover Filters [ACTIVE]" : "Crossover Filters [BYPASSED (Full Range)]";
            } else if (key == 't' || key == 'T') {
                bool t = !useTestTone.load();
                useTestTone.store(t);
                statusMsg = t ? "Source: Dual-Tone Synth (50 Hz Sub + 800 Hz Highs)" : "Source: Live Windows Audio Loopback Capture";
            }
        }

        // Live Dashboard
        std::cout << "\x1b[H";
        std::cout << "========================================================================\n";
        std::cout << "        MaxxDSP AUX Splitter: Stereo Speakers + Bass-Only Woofer        \n";
        std::cout << "========================================================================\n\n";

        uint8_t currMode = routingMode.load();
        std::string modeDesc;
        if (currMode == 0) modeDesc = "DUAL HARDWARE SPLIT (AUX 1 = Satellites Highs Only, AUX 2 = Woofer Bass Only)";
        else if (currMode == 1) modeDesc = "SPLIT-STEREO SINGLE JACK (Left = Satellites Highs, Right = Woofer Bass Only)";
        else if (currMode == 2) modeDesc = "2.1 BLEND (Satellites + Woofer Blended on AUX 1)";
        else if (currMode == 3) modeDesc = "SOLO WOOFER (BASS ONLY)";
        else modeDesc = "SOLO SATELLITES (HIGHS ONLY)";

        std::cout << "Routing Mode         : [" << modeDesc << "]\n";
        std::wcout << L"AUX 1 (Speakers)     : [" << chosenAux1 << L"] " << allDevices[aux1RawIdx].friendlyName
                   << (satelliteHpBypass.load() ? L" [FULL RANGE NORMAL OUTPUT (BASS + TREBLE)]\n" : L" [HIGHS & MIDS ONLY]\n");
        std::wcout << L"AUX 2 (Subwoofer)    : [" << chosenAux2 << L"] " << allDevices[aux2RawIdx].friendlyName << L" [BASS ONLY]\n\n";

        float gLin = std::pow(10.0f, aux2GainDb.load() / 20.0f);
        int wooferPercent = aux2Muted.load() ? 0 : static_cast<int>(gLin * 100.0f);
        float curFc = crossoverFreq.load();
        int curSlope = wooferSlopeOrder.load();
        int curProf = wooferCurveProfile.load();
        std::string profName = (curProf == 0) ? "STUDIO FLAT (Reference)" :
                               (curProf == 1) ? "HARMAN CINEMA TILT (+6dB @ 75Hz)" :
                               (curProf == 2) ? "PUNCH SLAM (+8dB @ 60Hz)" :
                               (curProf == 3) ? "DEEP SUB 808 (+9dB @ 42Hz)" : "CUSTOM PARAMETRIC";

        std::cout << "Input Source         : " << (useTestTone.load() ? "[SYNTH DUAL-TONE: 50Hz Sub + 800Hz Highs]" : "[WINDOWS PC AUDIO INGEST]") << "\n";
        std::cout << "CROSSOVER FREQUENCY  : [" << std::fixed << std::setprecision(0) << curFc
                  << " Hz] (" << (curSlope * 6) << " dB/oct " << (curSlope == 2 ? "Smooth LR2" : curSlope == 4 ? "Standard LR4" : "Brickwall LR8") << ")"
                  << "        <-- Adjust: [+] / [-] / [F] / [Left/Right]\n";
        std::cout << "SATELLITE HIGH-PASS  : ["
                  << (satelliteHpBypass.load() ? "BYPASSED (Full Range: Bass plays on satellites)" : "ACTIVE: NO BASS ON SATELLITES (Cutoff > " + std::to_string(static_cast<int>(curFc)) + " Hz)")
                  << "]  <-- Toggle: [H]\n";
        std::cout << "WOOFER CURVE PROFILE : [" << profName << "]  <-- Cycle: [E]\n";
        std::cout << "WOOFER ROLL-OFF SLOPE: [" << (curSlope * 6) << " dB/oct "
                  << (curSlope == 2 ? "Smooth 2nd Order" : curSlope == 4 ? "Standard LR4" : "Brickwall 8th Order")
                  << "]            <-- Cycle: [O]\n";
        std::cout << "WOOFER KNEE Q (PEAK) : [Q = " << std::fixed << std::setprecision(2) << wooferKneeQ.load()
                  << " (" << (wooferKneeQ.load() >= 1.2f ? "Max Slam Knee" : wooferKneeQ.load() >= 0.9f ? "Punchy Knee" : wooferKneeQ.load() >= 0.6f ? "Smooth" : "Critically Damped") << ")]"
                  << "                 <-- Cycle: [K]\n";
        std::cout << "ANTI-RUMBLE FILTER   : ["
                  << (antiRumbleActive.load() ? ("ACTIVE: " + std::to_string(static_cast<int>(antiRumbleFreq.load())) + " Hz Subsonic (Tight & Punchy)") : "OFF / BYPASSED")
                  << "]  <-- Toggle: [U]\n";
        std::cout << "WOOFER BASS VOLUME   : [" << std::setw(4) << wooferPercent << "%] ("
                  << std::showpos << std::fixed << std::setprecision(1) << aux2GainDb.load() << std::noshowpos << " dB) "
                  << (aux2Muted.load() ? "[MUTED]" : "[ACTIVE]")
                  << "        <-- Adjust: [W] / [S] / [V] / [Up/Down]\n";
        std::cout << "Sub-Bass Punch Boost : [+" << static_cast<int>(bassBoostDb.load()) << " dB @ 60 Hz] "
                  << (bassBoostDb.load() > 0.01f ? "[BOOST ACTIVE]" : "[FLAT]")
                  << "               <-- Cycle: [B]\n";
        std::cout << "Woofer Phase Angle   : [" << (phaseInvert.load() ? "180° INVERTED (Acoustic Invert)" : "0° NORMAL") << "]"
                  << "                  <-- Invert: [P]\n\n";

        // Live Meters
        float dbIn   = meterIn.peakDb();
        float dbAux1 = meterAux1.peakDb();
        float dbAux2 = meterAux2.peakDb();

        std::cout << "--- REAL-TIME AUDIO STREAM METERS ---\n";
        std::cout << "  INPUT: Windows Audio Ingest       ["
                  << makeVuBar(dbIn)   << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbIn   << " dBFS\n";
        std::cout << "  AUX 1: Speakers (" << (satelliteHpBypass.load() ? "FULL-RANGE" : "HIGHS") << ")      ["
                  << makeVuBar(dbAux1) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux1 << " dBFS\n";
        std::cout << "  AUX 2: Woofer (BASS ONLY)         ["
                  << makeVuBar(dbAux2) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux2 << " dBFS\n\n";

        std::cout << "--- STUDIO DESKTOP & WEB CONTROL CENTER ---\n";
        std::cout << "  App Window / Web URL: http://localhost:" << httpPort << "/\n\n";

        std::cout << "--- INSTANT LIVE SHORTCUTS ---\n";
        std::cout << "  [1] / [2] / [3]  : Mode: 1=Dual Split (Satellites Highs, Woofer Bass) | 2=Split-Stereo | 3=2.1 Blend\n";
        std::cout << "  [4] / [5]        : Solo Woofer (Bass Only) / Solo Satellites (Highs Only)\n";
        std::cout << "  [+] / [Right]    : RAISE Crossover Cutoff Frequency (+5 Hz)\n";
        std::cout << "  [-] / [Left]     : LOWER Crossover Cutoff Frequency (-5 Hz)\n";
        std::cout << "  [F]              : TYPE exact Crossover Cutoff Frequency (e.g. 100 Hz)\n";
        std::cout << "  [E]              : CYCLE Woofer Curve Profile (Harman Tilt -> Punch Slam -> Deep Sub -> Flat)\n";
        std::cout << "  [O]              : CYCLE Woofer Roll-Off Slope (12 dB/oct -> 24 dB/oct -> 48 dB/oct)\n";
        std::cout << "  [K]              : CYCLE Woofer Knee Resonance Q (Smooth 0.71 -> Punchy 1.0 -> Slam 1.35)\n";
        std::cout << "  [H]              : TOGGLE Satellite High-Pass (Default: ACTIVE - No bass on satellites)\n";
        std::cout << "  [W] / [Up]       : INCREASE Woofer Volume (+2 dB up to +30 dB)\n";
        std::cout << "  [S] / [Down]     : DECREASE Woofer Volume (-2 dB)\n";
        std::cout << "  [V]              : TYPE exact Woofer Volume (e.g. +8 dB or +15 dB)\n";
        std::cout << "  [U]              : TOGGLE Anti-Rumble Filter (30Hz Tight -> 25Hz -> 35Hz -> OFF)\n";
        std::cout << "  [B]              : Cycle Sub-Bass Punch Boost (Flat -> +6dB -> +12dB -> +18dB)\n";
        std::cout << "  [P]              : Invert Subwoofer Phase (0° vs 180° - fixes phase cancellation)\n";
        std::cout << "  [M]              : MUTE / UNMUTE Woofer Bass\n";
        std::cout << "  [R]              : RESET to Defaults (Dual Split, 100 Hz, Satellites Highs Only, +6 dB)\n";
        std::cout << "  [C]              : Toggle Crossover Active vs Full-Range Bypass\n";
        std::cout << "  [T]              : Toggle 50Hz + 800Hz Test Synth Tone\n";
        std::cout << "  [Q]              : Quit Router & Restore Windows Default Device\n\n";

        std::cout << ">> " << statusMsg << std::string(30, ' ') << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    std::cout << "\nStopping AUX router...\n";
    (void)captureSettings().save(settingsPath); // final write on clean exit
    server.stop();
    synthRunning.store(false);
    capture.stop();
    clientAux1.stop();
    clientAux2.stop();
    if (synthThread.joinable()) synthThread.join();

    // Restore Windows original default audio device
    if (!g_originalDefaultDeviceId.empty()) {
        std::cout << "Restoring Windows default audio endpoint...\n";
        enumerator.setDefaultPlaybackEndpoint(g_originalDefaultDeviceId);
        std::cout << "[OK] Windows default audio endpoint restored.\n";
    }

    std::cout << "[OK] MaxxDSP stopped cleanly.\n";
    return 0;
}