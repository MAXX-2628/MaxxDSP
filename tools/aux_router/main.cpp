#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include "../../src/device/WasapiCaptureClient.hpp"
#include "../../src/audio_core/RingBuffer.hpp"
#include "../../src/dsp/Crossover.hpp"
#include "../../src/dsp/BiquadFilter.hpp"
#include "../../src/dsp/Limiter.hpp"
#include "../../src/dsp/PeakRmsDetector.hpp"

#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>
#include <cmath>
#include <numbers>
#include <string>
#include <conio.h>

using namespace maxxdsp;

static std::string makeVuBar(float db, int maxChars = 20) {
    if (db <= -60.0f) return std::string(maxChars, ' ');
    float clamped = std::clamp(db, -60.0f, 0.0f);
    int filled = static_cast<int>(((clamped + 60.0f) / 60.0f) * maxChars);
    filled = std::clamp(filled, 0, maxChars);
    return std::string(filled, '=') + std::string(maxChars - filled, ' ');
}

// Global cleanup handler for unexpected shutdown / Ctrl+C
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
    int initialMode = 0; // 0 = 2.1 Mode, 1 = Split-Stereo, 2 = Dual-Hardware
    float initialCrossover = 120.0f; // 120 Hz default covers kick & bass smoothly
    float initialWooferGain = 6.0f;  // +6 dB default baseline for rich, full bass

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: maxxdsp_aux_router.exe [options]\n";
            std::cout << "  --aux1 <1-N>           Select AUX 1 (Stereo Speakers) device index\n";
            std::cout << "  --aux2 <1-N>           Select AUX 2 (Subwoofer Bass Only) device index\n";
            std::cout << "  --mode <1|2|3>         1 = 2.1 Mode (Together), 2 = Split-Stereo, 3 = Dual-Hardware\n";
            std::cout << "  --freq <Hz>            Initial crossover cutoff frequency (30 - 400 Hz)\n";
            std::cout << "  --gain <dB>            Initial woofer bass volume gain (-40 to +30 dB)\n";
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
        } else if (arg == "--freq" && i + 1 < argc) {
            initialCrossover = std::stof(argv[++i]);
        } else if (arg == "--gain" && i + 1 < argc) {
            initialWooferGain = std::stof(argv[++i]);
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

    const float sampleRate = static_cast<float>(
        allDevices[aux1RawIdx].sampleRate > 0 ? allDevices[aux1RawIdx].sampleRate : 48000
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

    // Initialize Capture Client on MaxxDSP Audio Device (or default if not found)
    device::WasapiCaptureClient capture;
    std::wstring captureDeviceId = (ingestDeviceIdx != SIZE_MAX) ? allDevices[ingestDeviceIdx].id : L"";
    if (!capture.initializeLoopback(captureDeviceId)) {
        std::cerr << "[ERROR] Could not initialize WASAPI loopback capture.\n";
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
    std::atomic<float> wooferLpFreq{std::clamp(initialCrossover, 30.0f, 400.0f)}; // Woofer Low-Pass Cutoff (Hz)
    std::atomic<float> satelliteHpFreq{80.0f}; // Satellite High-Pass Cutoff (Hz)
    std::atomic<bool> satelliteHpBypass{true}; // Default TRUE = Full Range Satellites (NO MISSING FREQUENCIES!)
    std::atomic<bool> crossoverActive{true};
    std::atomic<bool> lrFourthOrder{true}; // true = 24 dB/oct, false = 12 dB/oct
    std::atomic<bool> antiRumbleActive{true}; // Subsonic Anti-Rumble High-Pass Filter (Eliminates mud & driver flapping)
    std::atomic<float> antiRumbleFreq{30.0f};  // 30 Hz Butterworth 24 dB/oct HPF
    std::atomic<bool> aux1Muted{false};
    std::atomic<bool> aux2Muted{false};
    std::atomic<float> aux1GainDb{0.0f}; // Satellites gain
    std::atomic<float> aux2GainDb{std::clamp(initialWooferGain, -40.0f, 30.0f)}; // Woofer Bass gain trim (-40 dB to +30 dB)
    std::atomic<float> bassBoostDb{0.0f}; // 0 dB, +6 dB, +12 dB, +18 dB sub-bass punch
    std::atomic<float> bassBoostFreq{60.0f}; // Sub-bass punch center frequency (Hz)
    std::atomic<bool> phaseInvert{false}; // Subwoofer phase inversion (0° vs 180°)
    std::atomic<bool> useTestTone{initialSynth};
    std::atomic<uint8_t> routingMode{static_cast<uint8_t>(initialMode)};
    std::atomic<uint64_t> totalInputFrames{0};

    // Filters & Limiters
    dsp::LinkwitzRileyCrossover crossoverL;
    dsp::LinkwitzRileyCrossover crossoverR;

    // Subsonic Anti-Rumble Filter (24 dB/octave HPF cascade)
    dsp::BiquadFilter subsonicFilter1;
    dsp::BiquadFilter subsonicFilter2;
    auto updateSubsonicFilter = [&]() {
        float f = antiRumbleFreq.load(std::memory_order_relaxed);
        auto coeffs = dsp::BiquadCoefficients::makeFilter(dsp::FilterType::Highpass, sampleRate, f, 0.70710678f);
        subsonicFilter1.setCoefficients(coeffs);
        subsonicFilter2.setCoefficients(coeffs);
    };
    updateSubsonicFilter();

    // Parametric Sub-Bass Punch Filter
    dsp::BiquadFilter bassPunchFilter;
    auto updateBassPunch = [&]() {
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

    // Ring buffers (SPSC - Single Producer, Single Consumer)
    audio::SpscRingBuffer<float> ringAux1(65536);
    audio::SpscRingBuffer<float> ringAux2(65536);

    // Pre-fill ring buffers with a 40ms safety cushion (3840 samples) to prevent buffer underrun chatter
    std::vector<float> prefillCushion(3840, 0.0f);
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

    auto processAudioBlock = [&](const float* inInterleaved, uint32_t frameCount) {
        const uint32_t frames = std::min(frameCount, static_cast<uint32_t>(MAX_BLOCK));
        const float wLp = wooferLpFreq.load(std::memory_order_relaxed);
        const float sHp = satelliteHpFreq.load(std::memory_order_relaxed);
        const bool active = crossoverActive.load(std::memory_order_relaxed);
        const bool satBypass = satelliteHpBypass.load(std::memory_order_relaxed) || !active;
        const bool wooferBypass = !active;
        const bool order4 = lrFourthOrder.load(std::memory_order_relaxed);
        const uint8_t mode = routingMode.load(std::memory_order_relaxed);
        const bool invert = phaseInvert.load(std::memory_order_relaxed);
        const float punchDb = bassBoostDb.load(std::memory_order_relaxed);
        const bool enableRumbleFilter = antiRumbleActive.load(std::memory_order_relaxed);

        const float satGain = aux1Muted.load(std::memory_order_relaxed) ? 0.0f :
            std::pow(10.0f, aux1GainDb.load(std::memory_order_relaxed) / 20.0f);

        // Woofer gain: full dynamic range up to +30 dB
        const float wooferGain = aux2Muted.load(std::memory_order_relaxed) ? 0.0f :
            std::pow(10.0f, aux2GainDb.load(std::memory_order_relaxed) / 20.0f);

        meterIn.processBlock(inInterleaved, frames * 2);
        totalInputFrames.fetch_add(frames, std::memory_order_relaxed);

        auto orderEnum = order4 ? dsp::CrossoverOrder::FourthOrder : dsp::CrossoverOrder::SecondOrder;
        crossoverL.configureAsymmetric(sampleRate, wLp, sHp, orderEnum, satBypass, wooferBypass);
        crossoverR.configureAsymmetric(sampleRate, wLp, sHp, orderEnum, satBypass, wooferBypass);

        // De-interleave
        for (uint32_t f = 0; f < frames; ++f) {
            bufInL[f] = inInterleaved[f * 2 + 0];
            bufInR[f] = inInterleaved[f * 2 + 1];
        }

        crossoverL.processBlock(bufInL.data(), bufLowL.data(), bufHighL.data(), frames);
        crossoverR.processBlock(bufInR.data(), bufLowR.data(), bufHighR.data(), frames);

        // Acoustic mono bass sum without -6dB attenuation drop
        // Full acoustic power + Anti-Rumble filter + phase control + sub-bass punch
        for (uint32_t f = 0; f < frames; ++f) {
            float satL = bufHighL[f] * satGain;
            float satR = bufHighR[f] * satGain;

            // Acoustic sum: 0.7071 * (LowL + LowR) for equal acoustic energy
            float monoBass = 0.7071f * (bufLowL[f] + bufLowR[f]) * wooferGain;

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

            bufSatInterleaved[f * 2 + 0] = satL;
            bufSatInterleaved[f * 2 + 1] = satR;
            bufWooferInterleaved[f * 2 + 0] = monoBass;
            bufWooferInterleaved[f * 2 + 1] = monoBass;
        }

        // Dispatch based on Routing Mode
        if (mode == 0) {
            // Mode 1: 2.1 Mode (Satellites + Woofer BOTH PLAY SIMULTANEOUSLY on main speakers!)
            // Dynamic headroom compensation prevents limiter chattering when bass is heavily boosted
            const float totalHeadroom = 1.0f + 0.35f * std::max(0.0f, wooferGain - 1.0f);
            const float invHeadroom = 1.0f / totalHeadroom;
            for (uint32_t s = 0; s < frames * 2; ++s) {
                float mixed = (bufSatInterleaved[s] + bufWooferInterleaved[s]) * invHeadroom;
                // Soft saturation curve rounds off transients smoothly, eliminating harsh square-wave buzz
                bufAux1Dispatch[s] = std::tanh(mixed * 0.95f) / 0.95f;
            }
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else if (mode == 1) {
            // Mode 2: Split Stereo Single Jack (Left = Satellites, Right = Woofer Bass Only)
            for (uint32_t f = 0; f < frames; ++f) {
                float satMono = 0.5f * (bufSatInterleaved[f * 2 + 0] + bufSatInterleaved[f * 2 + 1]);
                bufAux1Dispatch[f * 2 + 0] = std::tanh(satMono * 0.95f) / 0.95f;
                bufAux1Dispatch[f * 2 + 1] = std::tanh(bufWooferInterleaved[f * 2 + 0] * 0.95f) / 0.95f;
            }
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else if (mode == 2) {
            // Mode 3: Dual-Hardware Endpoints (AUX 1 = Satellites, AUX 2 = Woofer Bass Only)
            std::copy_n(bufSatInterleaved.data(), frames * 2, bufAux1Dispatch.data());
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

        ringAux1.write(bufAux1Dispatch.data(), frames * 2);
        ringAux2.write(bufAux2Dispatch.data(), frames * 2);

        meterAux1.processBlock(bufAux1Dispatch.data(), frames * 2);
        meterAux2.processBlock(bufAux2Dispatch.data(), frames * 2);
    };

    // Capture Callback from Windows
    capture.setCaptureCallback([&](const float* data, uint32_t frames, uint32_t /*ch*/) {
        if (!useTestTone.load(std::memory_order_relaxed)) {
            processAudioBlock(data, frames);
        }
    });

    // AUX 1 Playback Worker Callback
    std::vector<float> renderStagingAux1(MAX_BLOCK * 2, 0.0f);
    clientAux1.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        const size_t needed = frameCount * chCount;
        if (ringAux1.availableToRead() < needed) {
            std::fill_n(output, needed, 0.0f);
            return;
        }
        ringAux1.read(renderStagingAux1.data(), needed);
        for (size_t s = 0; s < needed; ++s) {
            output[s] = limiterAux1.processSample(renderStagingAux1[s]);
        }
    });

    // AUX 2 Playback Worker Callback (Woofer Bass Only)
    std::vector<float> renderStagingAux2(MAX_BLOCK * 2, 0.0f);
    clientAux2.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        const size_t needed = frameCount * chCount;
        if (ringAux2.availableToRead() < needed) {
            std::fill_n(output, needed, 0.0f);
            return;
        }
        ringAux2.read(renderStagingAux2.data(), needed);
        for (size_t s = 0; s < needed; ++s) {
            output[s] = limiterAux2.processSample(renderStagingAux2[s]);
        }
    });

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

    std::cout << "\x1b[2J\x1b[H";
    std::string statusMsg = initialSynth ? "Source: Dual-Tone Synth (50 Hz Sub + 800 Hz Highs)" : "System active. Play YouTube/Spotify or press [T] to toggle the dual-tone test synth.";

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
                } else if (ext == 75) { // Left Arrow -> Lower Woofer Cutoff Freq (-5 Hz)
                    float f = wooferLpFreq.load() - 5.0f;
                    if (f < 30.0f) f = 30.0f;
                    wooferLpFreq.store(f);
                    statusMsg = "Woofer Cutoff Frequency set to " + std::to_string(static_cast<int>(f)) + " Hz";
                } else if (ext == 77) { // Right Arrow -> Raise Woofer Cutoff Freq (+5 Hz)
                    float f = wooferLpFreq.load() + 5.0f;
                    if (f > 400.0f) f = 400.0f;
                    wooferLpFreq.store(f);
                    statusMsg = "Woofer Cutoff Frequency set to " + std::to_string(static_cast<int>(f)) + " Hz";
                }
            } else if (key == 'q' || key == 'Q' || key == 27) {
                running = false;
                break;
            } else if (key == '1') {
                routingMode.store(0);
                statusMsg = "Routing: [2.1 MODE] (Satellites + Woofer playing together on your speakers!)";
            } else if (key == '2') {
                routingMode.store(1);
                statusMsg = "Routing: [SPLIT-STEREO] (Left = Satellites, Right = Woofer Bass Only)";
            } else if (key == '3') {
                routingMode.store(2);
                statusMsg = "Routing: [DUAL HARDWARE] (AUX 1 = Satellites, AUX 2 = Woofer Device)";
            } else if (key == '4') {
                routingMode.store(3);
                statusMsg = "Routing: [SOLO WOOFER] (Hear BASS ONLY < " + std::to_string(static_cast<int>(wooferLpFreq.load())) + " Hz)";
            } else if (key == '5') {
                routingMode.store(4);
                statusMsg = "Routing: [SOLO SATELLITES] (Hear Highs & Mids only)";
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
                std::cout << "\n\nEnter Woofer Low-Pass Cutoff in Hz (30 to 400): ";
                float newFreq = 0.0f;
                if (std::cin >> newFreq) {
                    newFreq = std::clamp(newFreq, 30.0f, 400.0f);
                    wooferLpFreq.store(newFreq);
                    statusMsg = "Woofer Cutoff Frequency set to " + std::to_string(static_cast<int>(newFreq)) + " Hz";
                }
                std::cout << "\x1b[2J\x1b[H";
            } else if (key == 'h' || key == 'H') {
                bool hp = !satelliteHpBypass.load();
                satelliteHpBypass.store(hp);
                statusMsg = hp ? "Satellite High-Pass: [BYPASSED / FULL RANGE (No Missing Frequencies!)]" :
                                 "Satellite High-Pass: [ACTIVE (Cutoff at " + std::to_string(static_cast<int>(satelliteHpFreq.load())) + " Hz)]";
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
                bool o4 = !lrFourthOrder.load();
                lrFourthOrder.store(o4);
                statusMsg = o4 ? "Crossover Slope: [24 dB/oct Linkwitz-Riley 4th Order]" : "Crossover Slope: [12 dB/oct Linkwitz-Riley 2nd Order]";
            } else if (key == 'm' || key == 'M') {
                bool m = !aux2Muted.load();
                aux2Muted.store(m);
                statusMsg = m ? "Woofer Bass [MUTED]" : "Woofer Bass [UNMUTED]";
            } else if (key == 'r' || key == 'R') {
                aux2GainDb.store(6.0f);
                bassBoostDb.store(0.0f);
                updateBassPunch();
                satelliteHpBypass.store(true);
                wooferLpFreq.store(120.0f);
                antiRumbleActive.store(true);
                antiRumbleFreq.store(30.0f);
                updateSubsonicFilter();
                phaseInvert.store(false);
                aux2Muted.store(false);
                statusMsg = "Woofer Volume reset to +6 dB (Tight Anti-Rumble, Full-Range Satellites, 120 Hz Woofer)";
            } else if (key == '+' || key == '=') {
                float f = wooferLpFreq.load() + 5.0f;
                if (f > 400.0f) f = 400.0f;
                wooferLpFreq.store(f);
                statusMsg = "Woofer Cutoff Frequency set to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == '-' || key == '_') {
                float f = wooferLpFreq.load() - 5.0f;
                if (f < 30.0f) f = 30.0f;
                wooferLpFreq.store(f);
                statusMsg = "Woofer Cutoff Frequency set to " + std::to_string(static_cast<int>(f)) + " Hz";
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
        if (currMode == 0) modeDesc = "2.1 MODE (Satellites + Woofer Play Together on Main Output)";
        else if (currMode == 1) modeDesc = "SPLIT-STEREO (Left = Satellites, Right = Woofer Bass Only)";
        else if (currMode == 2) modeDesc = "DUAL HARDWARE (AUX 1 = Satellites, AUX 2 = Woofer Device)";
        else if (currMode == 3) modeDesc = "SOLO WOOFER (BASS ONLY)";
        else modeDesc = "SOLO SATELLITES (HIGHS ONLY)";

        std::cout << "Routing Mode         : [" << modeDesc << "]\n";
        std::wcout << L"AUX 1 (Main Output)  : [" << chosenAux1 << L"] " << allDevices[aux1RawIdx].friendlyName << L"\n";
        std::wcout << L"AUX 2 (Sub Output)   : [" << chosenAux2 << L"] " << allDevices[aux2RawIdx].friendlyName << L"\n\n";

        float gLin = std::pow(10.0f, aux2GainDb.load() / 20.0f);
        int wooferPercent = aux2Muted.load() ? 0 : static_cast<int>(gLin * 100.0f);

        std::cout << "Input Source         : " << (useTestTone.load() ? "[SYNTH DUAL-TONE: 50Hz + 800Hz]" : "[WINDOWS PC AUDIO INGEST]") << "\n";
        std::cout << "ANTI-RUMBLE FILTER   : ["
                  << (antiRumbleActive.load() ? ("ACTIVE: " + std::to_string(static_cast<int>(antiRumbleFreq.load())) + " Hz Subsonic (Tight & Punchy)") : "OFF / BYPASSED (Can Rumble)")
                  << "]  <-- Toggle: [U]\n";
        std::cout << "WOOFER LOW-PASS FREQ : [" << std::fixed << std::setprecision(0) << wooferLpFreq.load()
                  << " Hz] (" << (lrFourthOrder.load() ? "24 dB/oct Sharp" : "12 dB/oct Smooth") << ")"
                  << "        <-- Adjust: [+] / [-] / [F] / [Arrows]\n";
        std::cout << "SATELLITE HIGH-PASS  : ["
                  << (satelliteHpBypass.load() ? "BYPASSED (Full Range: NO Missing Frequencies!)" : "ACTIVE (Cutoff at " + std::to_string(static_cast<int>(satelliteHpFreq.load())) + " Hz)")
                  << "]  <-- Toggle: [H]\n";
        std::cout << "WOOFER BASS VOLUME   : [" << std::setw(4) << wooferPercent << "%] ("
                  << std::showpos << std::fixed << std::setprecision(1) << aux2GainDb.load() << std::noshowpos << " dB) "
                  << (aux2Muted.load() ? "[MUTED]" : "[ACTIVE]")
                  << "        <-- Adjust: [W] / [S] / [V] / [Arrows]\n";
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
        std::cout << "  AUX 1: Main (Speakers + Bass)     ["
                  << makeVuBar(dbAux1) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux1 << " dBFS\n";
        std::cout << "  AUX 2: Woofer (BASS ONLY)         ["
                  << makeVuBar(dbAux2) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux2 << " dBFS\n\n";

        std::cout << "--- INSTANT LIVE SHORTCUTS ---\n";
        std::cout << "  [U]              : TOGGLE Anti-Rumble Filter (30Hz Tight -> 25Hz -> 35Hz -> OFF)\n";
        std::cout << "  [H]              : TOGGLE Satellite High-Pass (FULL RANGE vs CUTOFF - fixes missing notes!)\n";
        std::cout << "  [+] / [Right]    : RAISE Woofer Low-Pass Cutoff Frequency (+5 Hz)\n";
        std::cout << "  [-] / [Left]     : LOWER Woofer Low-Pass Cutoff Frequency (-5 Hz)\n";
        std::cout << "  [F]              : TYPE exact Woofer Cutoff Frequency (e.g. 100 Hz, 120 Hz, 140 Hz)\n";
        std::cout << "  [W] / [Up]       : INCREASE Woofer Volume (+2 dB up to +30 dB)\n";
        std::cout << "  [S] / [Down]     : DECREASE Woofer Volume (-2 dB)\n";
        std::cout << "  [V]              : TYPE exact Woofer Volume (e.g. +8 dB or +15 dB)\n";
        std::cout << "  [B]              : Cycle Sub-Bass Punch Boost (Flat -> +6dB -> +12dB -> +18dB)\n";
        std::cout << "  [P]              : Invert Subwoofer Phase (0° vs 180° - fixes thin/boomy bass!)\n";
        std::cout << "  [O]              : Toggle Crossover Slope (24 dB/oct Sharp vs 12 dB/oct Smooth)\n";
        std::cout << "  [M]              : MUTE / UNMUTE Woofer Bass\n";
        std::cout << "  [R]              : RESET to Defaults (Tight Anti-Rumble, 120 Hz, +6 dB)\n";
        std::cout << "  [1] / [2] / [3]  : Switch 2.1 Mode / Split-Stereo / Dual-Hardware\n";
        std::cout << "  [4] / [5]        : Solo Woofer (Bass Only) / Solo Satellites (Highs Only)\n";
        std::cout << "  [C]              : Toggle Crossover Active vs Full-Range Bypass\n";
        std::cout << "  [T]              : Toggle 50Hz + 800Hz Test Synth Tone\n";
        std::cout << "  [Q]              : Quit Router & Restore Windows Default Device\n\n";

        std::cout << ">> " << statusMsg << std::string(30, ' ') << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    std::cout << "\nStopping AUX router...\n";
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