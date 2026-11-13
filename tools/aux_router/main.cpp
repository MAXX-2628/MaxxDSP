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
#include "../../src/config/ProfileManager.hpp"

#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>
#include <cmath>
#include <numbers>
#include <conio.h>

using namespace maxxdsp;

static std::string makeVuBar(float db, int maxChars = 20) {
    if (db <= -60.0f) return std::string(maxChars, ' ');
    float clamped = std::clamp(db, -60.0f, 0.0f);
    int filled = static_cast<int>(((clamped + 60.0f) / 60.0f) * maxChars);
    filled = std::clamp(filled, 0, maxChars);
    return std::string(filled, '=') + std::string(maxChars - filled, ' ');
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    GetConsoleMode(hOut, &dwMode);
    SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

    std::cout << "========================================================================\n";
    std::cout << "        MaxxDSP AUX Splitter: Stereo Speakers + Bass-Only Woofer        \n";
    std::cout << "========================================================================\n\n";

    device::DeviceEnumerator enumerator;
    auto devices = enumerator.enumerateRenderDevices(device::EndpointState::Active);

    if (devices.size() < 2) {
        std::cout << "[INFO] Found " << devices.size() << " audio device. Multi-AUX requires at least 2 endpoints for separate physical devices.\n";
    }

    std::cout << "Available Physical Audio Endpoints:\n";
    for (size_t i = 0; i < devices.size(); ++i) {
        std::wcout << L"  [" << i << L"] " << devices[i].friendlyName;
        if (devices[i].isDefaultPlayback) std::wcout << L" *** (DEFAULT) ***";
        std::wcout << L"\n";
    }
    std::cout << "\n";

    // Automatic Device Assignment defaults
    size_t aux1Idx = 0;
    size_t aux2Idx = (devices.size() > 1) ? 1 : 0;
    size_t captureIdx = 0;

    // Pick default playback as AUX 1 (Stereo Speakers)
    for (size_t i = 0; i < devices.size(); ++i) {
        if (devices[i].isDefaultPlayback) {
            aux1Idx = i;
            break;
        }
    }

    // Pick secondary device as AUX 2 (Woofer - Bass Only)
    for (size_t i = 0; i < devices.size(); ++i) {
        if (i != aux1Idx) {
            aux2Idx = i;
            break;
        }
    }

    // Let user pick or accept defaults if interactive
    std::cout << "Default Configuration:\n";
    std::wcout << L"  AUX 1 (Stereo Speakers - High-Pass Satellites) : [" << aux1Idx << L"] " << devices[aux1Idx].friendlyName << L"\n";
    std::wcout << L"  AUX 2 (Woofer - Low-Pass BASS ONLY)             : [" << aux2Idx << L"] " << devices[aux2Idx].friendlyName << L"\n\n";

    std::cout << "Press [Enter] to use this configuration, or press [C] to customize device selection: ";
    int choiceKey = _getch();
    std::cout << "\n\n";

    if (choiceKey == 'c' || choiceKey == 'C') {
        std::cout << "Enter index for AUX 1 (Stereo Speakers): ";
        std::cin >> aux1Idx;
        std::cout << "Enter index for AUX 2 (Woofer Bass Only): ";
        std::cin >> aux2Idx;
        if (aux1Idx >= devices.size()) aux1Idx = 0;
        if (aux2Idx >= devices.size()) aux2Idx = (devices.size() > 1) ? 1 : 0;
    }

    const float sampleRate = static_cast<float>(devices[aux1Idx].sampleRate > 0 ? devices[aux1Idx].sampleRate : 48000);

    // Initialize AUX 1 Client (Stereo Speakers)
    device::WasapiPlaybackClient clientAux1;
    if (!clientAux1.initialize(devices[aux1Idx].id)) {
        std::cerr << "[ERROR] Could not initialize AUX 1 device.\n";
        return 1;
    }

    // Initialize AUX 2 Client (Woofer)
    device::WasapiPlaybackClient clientAux2;
    if (!clientAux2.initialize(devices[aux2Idx].id)) {
        std::cerr << "[ERROR] Could not initialize AUX 2 device.\n";
        return 1;
    }

    // Shared Parameters
    std::atomic<float> crossoverFreq{80.0f}; // 80 Hz standard subwoofer cutoff
    std::atomic<bool> crossoverActive{true};
    std::atomic<bool> aux1Muted{false};
    std::atomic<bool> aux2Muted{false};
    std::atomic<float> aux1GainDb{0.0f};
    std::atomic<float> aux2GainDb{0.0f}; // Woofer trim
    std::atomic<bool> useTestTone{false}; // false = Windows Loopback, true = Dual Tone Test Synth

    // Crossover Filters: 4th-Order Linkwitz-Riley (24 dB/octave)
    dsp::LinkwitzRileyCrossover crossoverL;
    dsp::LinkwitzRileyCrossover crossoverR;
    crossoverL.configure(sampleRate, 80.0f, dsp::CrossoverOrder::FourthOrder);
    crossoverR.configure(sampleRate, 80.0f, dsp::CrossoverOrder::FourthOrder);

    // Limiters
    dsp::PeakLimiter limiterAux1;
    dsp::PeakLimiter limiterAux2;
    limiterAux1.configure(sampleRate, -0.1f, 0.0f, 25.0f);
    limiterAux2.configure(sampleRate, -0.1f, 0.0f, 25.0f);

    // Meters
    dsp::PeakRmsDetector meterAux1;
    dsp::PeakRmsDetector meterAux2;
    meterAux1.configure(sampleRate);
    meterAux2.configure(sampleRate);

    // Preallocated lock-free SPSC ring buffers per AUX path
    audio::SpscRingBuffer<float> ringAux1(65536);
    audio::SpscRingBuffer<float> ringAux2(65536);

    // Preallocated non-heap working buffers
    constexpr size_t MAX_BLOCK = 2048;
    std::vector<float> bufInL(MAX_BLOCK, 0.0f);
    std::vector<float> bufInR(MAX_BLOCK, 0.0f);
    std::vector<float> bufLowL(MAX_BLOCK, 0.0f);
    std::vector<float> bufLowR(MAX_BLOCK, 0.0f);
    std::vector<float> bufHighL(MAX_BLOCK, 0.0f);
    std::vector<float> bufHighR(MAX_BLOCK, 0.0f);
    std::vector<float> bufAux1Interleaved(MAX_BLOCK * 2, 0.0f);
    std::vector<float> bufAux2Interleaved(MAX_BLOCK * 2, 0.0f);

    // Capture Client (Captures from Default or specified endpoint)
    device::WasapiCaptureClient capture;
    capture.initializeLoopback(devices[captureIdx].id);

    std::atomic<uint64_t> synthPhase{0};

    auto processAudioBlock = [&](const float* inInterleaved, uint32_t frameCount) {
        const uint32_t frames = std::min(frameCount, static_cast<uint32_t>(MAX_BLOCK));
        const float xover = crossoverFreq.load(std::memory_order_relaxed);
        const bool active = crossoverActive.load(std::memory_order_relaxed);

        crossoverL.configure(sampleRate, xover, dsp::CrossoverOrder::FourthOrder);
        crossoverR.configure(sampleRate, xover, dsp::CrossoverOrder::FourthOrder);

        // De-interleave
        for (uint32_t f = 0; f < frames; ++f) {
            bufInL[f] = inInterleaved[f * 2 + 0];
            bufInR[f] = inInterleaved[f * 2 + 1];
        }

        if (active) {
            // Split through 4th-order Linkwitz-Riley crossover
            crossoverL.processBlock(bufInL.data(), bufLowL.data(), bufHighL.data(), frames);
            crossoverR.processBlock(bufInR.data(), bufLowR.data(), bufHighR.data(), frames);
        } else {
            // Bypass mode: full range to both
            std::copy_n(bufInL.data(), frames, bufHighL.data());
            std::copy_n(bufInR.data(), frames, bufHighR.data());
            std::copy_n(bufInL.data(), frames, bufLowL.data());
            std::copy_n(bufInR.data(), frames, bufLowR.data());
        }

        // AUX 1: High-Pass Satellites (Stereo Speakers)
        for (uint32_t f = 0; f < frames; ++f) {
            bufAux1Interleaved[f * 2 + 0] = bufHighL[f];
            bufAux1Interleaved[f * 2 + 1] = bufHighR[f];
        }
        ringAux1.write(bufAux1Interleaved.data(), frames * 2);

        // AUX 2: Low-Pass Subwoofer (BASS ONLY)
        // Extract mono bass: 0.5 * (LowL + LowR)
        for (uint32_t f = 0; f < frames; ++f) {
            float monoBass = 0.5f * (bufLowL[f] + bufLowR[f]);
            bufAux2Interleaved[f * 2 + 0] = monoBass;
            bufAux2Interleaved[f * 2 + 1] = monoBass; // Dual-mono to left and right pins of woofer
        }
        ringAux2.write(bufAux2Interleaved.data(), frames * 2);

        // Metering
        meterAux1.processBlock(bufAux1Interleaved.data(), frames * 2);
        meterAux2.processBlock(bufAux2Interleaved.data(), frames * 2);
    };

    // Capture Callback
    capture.setCaptureCallback([&](const float* data, uint32_t frames, uint32_t /*ch*/) {
        if (!useTestTone.load(std::memory_order_relaxed)) {
            processAudioBlock(data, frames);
        }
    });

    // AUX 1 Playback Worker Callback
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

    // AUX 2 Playback Worker Callback (Woofer)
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

    // Test tone generator background worker (when in Synth mode)
    std::thread synthThread([&]() {
        std::vector<float> synthBlock(512 * 2, 0.0f);
        constexpr float pi2 = 2.0f * static_cast<float>(std::numbers::pi);

        while (clientAux1.isRunning() || clientAux2.isRunning()) {
            if (useTestTone.load(std::memory_order_relaxed)) {
                uint64_t start = synthPhase.fetch_add(512, std::memory_order_relaxed);

                for (uint32_t f = 0; f < 512; ++f) {
                    float t = static_cast<float>(start + f) / sampleRate;

                    // Deep Sub Bass: 50 Hz
                    float subBass = 0.40f * std::sin(pi2 * 50.0f * t);

                    // High Satellites: 800 Hz
                    float satHigh = 0.20f * std::sin(pi2 * 800.0f * t);

                    synthBlock[f * 2 + 0] = subBass + satHigh;
                    synthBlock[f * 2 + 1] = subBass + satHigh;
                }
                processAudioBlock(synthBlock.data(), 512);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    });

    clientAux1.start();
    clientAux2.start();
    capture.start();

    std::cout << "\x1b[2J\x1b[H"; // Clear screen
    std::string statusMsg = "System active. Play music on PC or press [T] to toggle the dual-tone test synth.";

    bool running = true;
    while (running) {
        if (_kbhit()) {
            int key = _getch();
            if (key == 'q' || key == 'Q' || key == 27) {
                running = false;
                break;
            } else if (key == '1') {
                bool m = !aux1Muted.load();
                aux1Muted.store(m);
                statusMsg = m ? "AUX 1 (Stereo Speakers) MUTED" : "AUX 1 (Stereo Speakers) UNMUTED";
            } else if (key == '2') {
                bool m = !aux2Muted.load();
                aux2Muted.store(m);
                statusMsg = m ? "AUX 2 (Woofer - Bass Only) MUTED" : "AUX 2 (Woofer - Bass Only) UNMUTED";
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
                // Increase Woofer volume trim
                float g = aux2GainDb.load() + 1.0f;
                if (g > 12.0f) g = 12.0f;
                aux2GainDb.store(g);
                statusMsg = "Woofer Bass Trim: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 's' || key == 'S') {
                // Decrease Woofer volume trim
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

        std::wcout << L"AUX 1 (Satellites) : [" << aux1Idx << L"] " << devices[aux1Idx].friendlyName
                   << L" " << (aux1Muted.load() ? L"[MUTED]" : L"[ACTIVE]") << L"\n";
        std::wcout << L"AUX 2 (Woofer Bass): [" << aux2Idx << L"] " << devices[aux2Idx].friendlyName
                   << L" " << (aux2Muted.load() ? L"[MUTED]" : L"[ACTIVE]") << L"\n\n";

        std::cout << "Input Source       : " << (useTestTone.load() ? "[SYNTH DUAL-TONE: 50Hz + 800Hz]" : "[WINDOWS AUDIO INGEST]") << "\n";
        std::cout << "Crossover Cutoff   : " << std::fixed << std::setprecision(0) << crossoverFreq.load()
                  << " Hz (Linkwitz-Riley 24 dB/octave) " << (crossoverActive.load() ? "[SPLIT ACTIVE]" : "[BYPASS]") << "\n";
        std::cout << "Woofer Bass Trim   : " << std::fixed << std::setprecision(1) << aux2GainDb.load() << " dB\n\n";

        // Live Meters
        float dbAux1 = meterAux1.peakDb();
        float dbAux2 = meterAux2.peakDb();

        std::cout << "--- REAL-TIME PHYSICAL OUTPUT METERS ---\n";
        std::cout << "  AUX 1: Stereo Speakers (Highs >" << std::setw(3) << static_cast<int>(crossoverFreq.load()) << "Hz) ["
                  << makeVuBar(dbAux1) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux1 << " dBFS\n";
        std::cout << "  AUX 2: Woofer (BASS ONLY <" << std::setw(3) << static_cast<int>(crossoverFreq.load()) << "Hz)      ["
                  << makeVuBar(dbAux2) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbAux2 << " dBFS\n\n";

        std::cout << "--- INSTANT LIVE CONTROLS ---\n";
        std::cout << "  [1]        : Toggle AUX 1 Mute (Hear ONLY the Woofer!)\n";
        std::cout << "  [2]        : Toggle AUX 2 Mute (Hear ONLY the Stereo Speakers!)\n";
        std::cout << "  [+] / [-]  : Adjust Crossover Cutoff (" << static_cast<int>(crossoverFreq.load()) << " Hz)\n";
        std::cout << "  [W] / [S]  : Trim Woofer Bass Gain (+/- dB)\n";
        std::cout << "  [B]        : Toggle Crossover Split (Active vs Full-Range Bypass)\n";
        std::cout << "  [T]        : Toggle 50Hz + 800Hz Test Tone vs Windows PC Audio\n";
        std::cout << "  [Q]        : Quit Router\n\n";

        std::cout << ">> " << statusMsg << std::string(35, ' ') << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    std::cout << "\nStopping AUX router...\n";
    capture.stop();
    clientAux1.stop();
    clientAux2.stop();
    if (synthThread.joinable()) synthThread.join();

    std::cout << "[OK] Stopped cleanly.\n";
    return 0;
}
