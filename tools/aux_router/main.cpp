#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include "../../src/device/WasapiCaptureClient.hpp"
#include "../../src/audio_core/RingBuffer.hpp"
#include "../../src/dsp/Crossover.hpp"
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

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: maxxdsp_aux_router.exe [options]\n";
            std::cout << "  --aux1 <1-N>           Select AUX 1 (Stereo Speakers) device index\n";
            std::cout << "  --aux2 <1-N>           Select AUX 2 (Subwoofer Bass Only) device index\n";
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
        // Smart default for AUX 1: Prefer Realtek HD Audio (analog 3.5mm jack) or current default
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
        // Smart default for AUX 2: Second physical output (LG TV, second jack, or fallback)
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
    std::wcout << L"  AUX 1 (Speakers Satellites) : [" << chosenAux1 << L"] "
               << allDevices[physicalIndices[chosenAux1 - 1]].friendlyName << L"\n";
    std::wcout << L"  AUX 2 (Woofer Sub BASS ONLY): [" << chosenAux2 << L"] "
               << allDevices[physicalIndices[chosenAux2 - 1]].friendlyName << L"\n\n";

    if (!autostart) {
        std::cout << "Press [Enter] to start, or [C] to customize device selection: ";
        int keyChoice = _getch();
        std::cout << "\n\n";

        if (keyChoice == 'c' || keyChoice == 'C') {
            std::cout << "Enter number (1-" << physicalIndices.size() << ") for AUX 1 (Speakers): ";
            std::cin >> chosenAux1;
            std::cout << "Enter number (1-" << physicalIndices.size() << ") for AUX 2 (Woofer Bass Only): ";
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
    std::atomic<float> crossoverFreq{80.0f}; // 80 Hz Linkwitz-Riley cutoff
    std::atomic<bool> crossoverActive{true};
    std::atomic<bool> aux1Muted{false};
    std::atomic<bool> aux2Muted{false};
    std::atomic<float> aux1GainDb{0.0f};
    std::atomic<float> aux2GainDb{0.0f};
    std::atomic<bool> useTestTone{initialSynth};
    std::atomic<uint8_t> monitorMode{0}; // 0 = Standard Dual AUX, 1 = Solo Woofer on AUX 1, 2 = Solo Satellites, 3 = Recombined 2.1
    std::atomic<uint64_t> totalInputFrames{0};

    // Filters & Limiters
    dsp::LinkwitzRileyCrossover crossoverL;
    dsp::LinkwitzRileyCrossover crossoverR;
    crossoverL.configure(sampleRate, 80.0f, dsp::CrossoverOrder::FourthOrder);
    crossoverR.configure(sampleRate, 80.0f, dsp::CrossoverOrder::FourthOrder);

    dsp::PeakLimiter limiterAux1;
    dsp::PeakLimiter limiterAux2;
    limiterAux1.configure(sampleRate, -0.1f, 0.0f, 25.0f);
    limiterAux2.configure(sampleRate, -0.1f, 0.0f, 25.0f);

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
        const float xover = crossoverFreq.load(std::memory_order_relaxed);
        const bool active = crossoverActive.load(std::memory_order_relaxed);
        const uint8_t mon = monitorMode.load(std::memory_order_relaxed);

        meterIn.processBlock(inInterleaved, frames * 2);
        totalInputFrames.fetch_add(frames, std::memory_order_relaxed);

        crossoverL.configure(sampleRate, xover, dsp::CrossoverOrder::FourthOrder);
        crossoverR.configure(sampleRate, xover, dsp::CrossoverOrder::FourthOrder);

        // De-interleave
        for (uint32_t f = 0; f < frames; ++f) {
            bufInL[f] = inInterleaved[f * 2 + 0];
            bufInR[f] = inInterleaved[f * 2 + 1];
        }

        if (active) {
            // Split audio via Linkwitz-Riley 4th order (24 dB/octave)
            crossoverL.processBlock(bufInL.data(), bufLowL.data(), bufHighL.data(), frames);
            crossoverR.processBlock(bufInR.data(), bufLowR.data(), bufHighR.data(), frames);
        } else {
            // Bypass mode: full range to both
            std::copy_n(bufInL.data(), frames, bufHighL.data());
            std::copy_n(bufInR.data(), frames, bufHighR.data());
            std::copy_n(bufInL.data(), frames, bufLowL.data());
            std::copy_n(bufInR.data(), frames, bufLowR.data());
        }

        // Satellites (Stereo Highs & Mids)
        for (uint32_t f = 0; f < frames; ++f) {
            bufSatInterleaved[f * 2 + 0] = bufHighL[f];
            bufSatInterleaved[f * 2 + 1] = bufHighR[f];
        }

        // Subwoofer (Mono Bass < Crossover Cutoff)
        for (uint32_t f = 0; f < frames; ++f) {
            float monoBass = 0.5f * (bufLowL[f] + bufLowR[f]);
            bufWooferInterleaved[f * 2 + 0] = monoBass;
            bufWooferInterleaved[f * 2 + 1] = monoBass;
        }

        // Dispatch based on monitor mode
        if (mon == 1) {
            // Solo Woofer on AUX 1 (User hears BASS ONLY directly on their primary speakers!)
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux1Dispatch.data());
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else if (mon == 2) {
            // Solo Satellites on AUX 1
            std::copy_n(bufSatInterleaved.data(), frames * 2, bufAux1Dispatch.data());
            std::fill_n(bufAux2Dispatch.data(), frames * 2, 0.0f);
        } else if (mon == 3) {
            // Recombined Full 2.1 on AUX 1
            for (uint32_t s = 0; s < frames * 2; ++s) {
                bufAux1Dispatch[s] = bufSatInterleaved[s] + bufWooferInterleaved[s];
            }
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
        } else {
            // Standard Dual Hardware Routing (AUX 1 = Highs Satellites, AUX 2 = Subwoofer BASS ONLY)
            std::copy_n(bufSatInterleaved.data(), frames * 2, bufAux1Dispatch.data());
            std::copy_n(bufWooferInterleaved.data(), frames * 2, bufAux2Dispatch.data());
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

    // AUX 1 Playback Worker Callback (Satellites)
    std::vector<float> renderStagingAux1(MAX_BLOCK * 2, 0.0f);
    clientAux1.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        if (aux1Muted.load(std::memory_order_relaxed)) {
            std::fill_n(output, frameCount * chCount, 0.0f);
            return;
        }

        const size_t needed = frameCount * chCount;
        size_t read = ringAux1.read(renderStagingAux1.data(), needed);
        if (read < needed) {
            std::fill(renderStagingAux1.begin() + read, renderStagingAux1.begin() + needed, 0.0f);
        }

        float g = std::pow(10.0f, aux1GainDb.load(std::memory_order_relaxed) / 20.0f);
        for (size_t s = 0; s < needed; ++s) {
            output[s] = limiterAux1.processSample(renderStagingAux1[s] * g);
        }
    });

    // AUX 2 Playback Worker Callback (Woofer Bass Only)
    std::vector<float> renderStagingAux2(MAX_BLOCK * 2, 0.0f);
    clientAux2.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        if (aux2Muted.load(std::memory_order_relaxed)) {
            std::fill_n(output, frameCount * chCount, 0.0f);
            return;
        }

        const size_t needed = frameCount * chCount;
        size_t read = ringAux2.read(renderStagingAux2.data(), needed);
        if (read < needed) {
            std::fill(renderStagingAux2.begin() + read, renderStagingAux2.begin() + needed, 0.0f);
        }

        float g = std::pow(10.0f, aux2GainDb.load(std::memory_order_relaxed) / 20.0f);
        for (size_t s = 0; s < needed; ++s) {
            output[s] = limiterAux2.processSample(renderStagingAux2[s] * g);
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
            if (key == 'q' || key == 'Q' || key == 27) {
                running = false;
                break;
            } else if (key == '2') {
                monitorMode.store(1);
                statusMsg = "Monitor: [SOLO WOOFER BASS] (Sub frequencies < " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz in AUX 1!)";
            } else if (key == '1') {
                monitorMode.store(2);
                statusMsg = "Monitor: [SOLO SATELLITES] (Highs & Mids > " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz)";
            } else if (key == '0') {
                monitorMode.store(3);
                statusMsg = "Monitor: [FULL 2.1 RECOMBINED] (Satellites + Woofer)";
            } else if (key == 'd' || key == 'D') {
                monitorMode.store(0);
                statusMsg = "Mode: [STANDARD INDEPENDENT DUAL AUX] (AUX 1 = Satellites, AUX 2 = Woofer)";
            } else if (key == '+' || key == '=') {
                float f = crossoverFreq.load() + 5.0f;
                if (f > 250.0f) f = 250.0f;
                crossoverFreq.store(f);
                statusMsg = "Crossover frequency set to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == '-' || key == '_') {
                float f = crossoverFreq.load() - 5.0f;
                if (f < 40.0f) f = 40.0f;
                crossoverFreq.store(f);
                statusMsg = "Crossover frequency set to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == 'b' || key == 'B') {
                bool b = !crossoverActive.load();
                crossoverActive.store(b);
                statusMsg = b ? "Crossover ACTIVE (Speakers = Highs, Woofer = Bass Only)" : "Crossover BYPASSED (Full Range to both)";
            } else if (key == 't' || key == 'T') {
                bool t = !useTestTone.load();
                useTestTone.store(t);
                statusMsg = t ? "Source: Dual-Tone Synth (50 Hz Sub + 800 Hz Highs)" : "Source: Live Windows Audio Loopback Capture";
            } else if (key == 'w' || key == 'W') {
                float g = aux2GainDb.load() + 1.0f;
                if (g > 12.0f) g = 12.0f;
                aux2GainDb.store(g);
                statusMsg = "Woofer Bass Trim: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 's' || key == 'S') {
                float g = aux2GainDb.load() - 1.0f;
                if (g < -24.0f) g = -24.0f;
                aux2GainDb.store(g);
                statusMsg = "Woofer Bass Trim: " + std::to_string(static_cast<int>(g)) + " dB";
            }
        }

        // Live Dashboard
        std::cout << "\x1b[H";
        std::cout << "========================================================================\n";
        std::cout << "        MaxxDSP AUX Splitter: Stereo Speakers + Bass-Only Woofer        \n";
        std::cout << "========================================================================\n\n";

        std::wcout << L"AUX 1 (Satellites) : [" << chosenAux1 << L"] " << allDevices[aux1RawIdx].friendlyName
                   << L" " << (aux1Muted.load() ? L"[MUTED]" : L"[ACTIVE]") << L"\n";
        std::wcout << L"AUX 2 (Woofer Bass): [" << chosenAux2 << L"] " << allDevices[aux2RawIdx].friendlyName
                   << L" " << (aux2Muted.load() ? L"[MUTED]" : L"[ACTIVE]") << L"\n\n";

        std::cout << "Input Source       : " << (useTestTone.load() ? "[SYNTH DUAL-TONE: 50Hz + 800Hz]" : "[WINDOWS AUDIO INGEST: MaxxDSP Audio Device]") << "\n";
        std::cout << "Crossover Cutoff   : " << std::fixed << std::setprecision(0) << crossoverFreq.load()
                  << " Hz (Linkwitz-Riley 24 dB/octave) " << (crossoverActive.load() ? "[SPLIT ACTIVE]" : "[BYPASS]") << "\n";
        std::cout << "Woofer Bass Trim   : " << std::fixed << std::setprecision(1) << aux2GainDb.load() << " dB\n";
        std::cout << "Total Frames In    : " << totalInputFrames.load() << "\n\n";

        // Live Meters
        float dbIn   = meterIn.peakDb();
        float dbAux1 = meterAux1.peakDb();
        float dbAux2 = meterAux2.peakDb();

        std::cout << "--- REAL-TIME AUDIO STREAM METERS ---\n";
        std::cout << "  INPUT: Windows Audio Ingest     ["
                  << makeVuBar(dbIn)   << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbIn   << " dBFS\n";
        std::cout << "  AUX 1: Stereo Speakers (Highs)  ["
                  << makeVuBar(dbAux1) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux1 << " dBFS\n";
        std::cout << "  AUX 2: Woofer (BASS ONLY)       ["
                  << makeVuBar(dbAux2) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux2 << " dBFS\n\n";

        std::cout << "--- INSTANT LIVE CONTROLS ---\n";
        std::cout << "  [2]        : Solo Woofer (Hear BASS ONLY in your current speakers!)\n";
        std::cout << "  [1]        : Solo Satellites (Hear Highs & Mids only)\n";
        std::cout << "  [0]        : Recombined 2.1 (Full sound)\n";
        std::cout << "  [D]        : Dual-Hardware Mode (AUX 1 to Device 1, AUX 2 to Device 2)\n";
        std::cout << "  [+] / [-]  : Adjust Crossover Cutoff (" << static_cast<int>(crossoverFreq.load()) << " Hz)\n";
        std::cout << "  [W] / [S]  : Trim Woofer Bass Gain (+/- dB)\n";
        std::cout << "  [B]        : Toggle Crossover Split (Active vs Full-Range Bypass)\n";
        std::cout << "  [T]        : Toggle 50Hz + 800Hz Test Tone vs Windows PC Audio\n";
        std::cout << "  [Q]        : Quit Router & Restore Windows Default Device\n\n";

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