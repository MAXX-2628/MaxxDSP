#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include "../../src/device/WasapiCaptureClient.hpp"
#include "../../src/audio_core/RingBuffer.hpp"
#include "../../src/routing/RoutingGraph.hpp"
#include "../../src/dsp/PeakRmsDetector.hpp"
#include "../../src/dsp/Crossover.hpp"
#include "../../src/config/ProfileManager.hpp"

#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <atomic>
#include <cmath>
#include <numbers>
#include <vector>
#include <conio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace maxxdsp;

enum class AuditionMode : uint8_t {
    FullRecombined = 0, // Highs + Lows through 4th-order Linkwitz-Riley
    SubwooferOnly  = 1, // Only frequencies below crossover (Deep Sub Bass)
    SatellitesOnly = 2, // Only frequencies above crossover (Mids + Highs)
    Bypass         = 3  // Raw unprocessed signal
};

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

    device::DeviceEnumerator enumerator;
    auto devices = enumerator.enumerateRenderDevices(device::EndpointState::Active);

    if (devices.empty()) {
        std::cerr << "[ERROR] No active audio output devices found.\n";
        return 1;
    }

    auto defaultDev = enumerator.getDefaultRenderDevice();
    const float sampleRate = static_cast<float>(defaultDev.sampleRate > 0 ? defaultDev.sampleRate : 48000);

    // Statically preallocated real-time buffers (MAX 4096 frames = ~85ms buffer)
    constexpr size_t MAX_REALTIME_FRAMES = 4096;
    std::vector<float> preallocInL(MAX_REALTIME_FRAMES, 0.0f);
    std::vector<float> preallocInR(MAX_REALTIME_FRAMES, 0.0f);
    std::vector<float> preallocLowL(MAX_REALTIME_FRAMES, 0.0f);
    std::vector<float> preallocLowR(MAX_REALTIME_FRAMES, 0.0f);
    std::vector<float> preallocHighL(MAX_REALTIME_FRAMES, 0.0f);
    std::vector<float> preallocHighR(MAX_REALTIME_FRAMES, 0.0f);
    std::vector<float> preallocCaptureStaging(MAX_REALTIME_FRAMES * 2, 0.0f);

    // DSP Crossover & Limiter
    dsp::LinkwitzRileyCrossover crossoverL;
    dsp::LinkwitzRileyCrossover crossoverR;
    crossoverL.configure(sampleRate, 80.0f, dsp::CrossoverOrder::FourthOrder);
    crossoverR.configure(sampleRate, 80.0f, dsp::CrossoverOrder::FourthOrder);

    dsp::PeakLimiter limiter;
    limiter.configure(sampleRate, -0.1f, 0.0f, 30.0f);

    dsp::PeakRmsDetector meterSat;
    dsp::PeakRmsDetector meterSub;
    dsp::PeakRmsDetector meterOut;
    meterSat.configure(sampleRate);
    meterSub.configure(sampleRate);
    meterOut.configure(sampleRate);

    // Shared Atomic Parameters
    std::atomic<float> crossoverFreq{80.0f};
    std::atomic<float> masterGainDb{0.0f};
    std::atomic<bool> limiterEnabled{true};
    std::atomic<bool> isMuted{false};
    std::atomic<uint8_t> auditionMode{static_cast<uint8_t>(AuditionMode::FullRecombined)};
    std::atomic<uint8_t> soundSource{0}; // 0 = Clean Synth Groove, 1 = Sine Sweep, 2 = Windows Loopback

    // SPSC Ring buffer for Windows Loopback mode
    audio::SpscRingBuffer<float> loopbackRing(65536);

    // Capture Client
    device::WasapiCaptureClient capture;
    capture.initializeLoopback();
    capture.setCaptureCallback([&](const float* data, uint32_t frames, uint32_t ch) {
        if (soundSource.load(std::memory_order_relaxed) == 2) {
            loopbackRing.write(data, frames * ch);
        }
    });

    // Playback Client
    device::WasapiPlaybackClient playback;
    if (!playback.initialize()) {
        std::cerr << "[ERROR] Could not initialize playback endpoint.\n";
        return 1;
    }

    std::atomic<uint64_t> synthPhase{0};

    playback.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        if (isMuted.load(std::memory_order_relaxed)) {
            std::fill_n(output, frameCount * chCount, 0.0f);
            return;
        }

        const uint32_t frames = std::min(frameCount, static_cast<uint32_t>(MAX_REALTIME_FRAMES));
        const uint8_t src = soundSource.load(std::memory_order_relaxed);
        const auto mode = static_cast<AuditionMode>(auditionMode.load(std::memory_order_relaxed));
        const float xoverHz = crossoverFreq.load(std::memory_order_relaxed);

        // Update crossover frequency
        crossoverL.configure(sampleRate, xoverHz, dsp::CrossoverOrder::FourthOrder);
        crossoverR.configure(sampleRate, xoverHz, dsp::CrossoverOrder::FourthOrder);

        // Step 1: Ingest Audio
        if (src == 0) {
            // Clean Musical Synth Groove:
            // Deep Sub-Bass (55 Hz, A1) + Soft Warm Mid Chords (220 Hz + 330 Hz, A3 + E4)
            uint64_t start = synthPhase.load(std::memory_order_relaxed);
            constexpr float pi2 = 2.0f * static_cast<float>(std::numbers::pi);

            for (uint32_t f = 0; f < frames; ++f) {
                float t = static_cast<float>(start + f) / sampleRate;

                // Pulsing sub bass note (55 Hz)
                float bassEnv = 0.5f + 0.5f * std::sin(pi2 * 1.5f * t); // 1.5 Hz pulse
                float bass = 0.35f * bassEnv * std::sin(pi2 * 55.0f * t);

                // Warm chord pad
                float chord = 0.12f * std::sin(pi2 * 220.0f * t) + 0.08f * std::sin(pi2 * 329.63f * t);

                float sample = bass + chord;
                preallocInL[f] = sample;
                preallocInR[f] = sample;
            }
            synthPhase.fetch_add(frames, std::memory_order_relaxed);

        } else if (src == 1) {
            // Smooth Sine Sweep (20 Hz -> 500 Hz repeated every 4 seconds)
            uint64_t start = synthPhase.load(std::memory_order_relaxed);
            constexpr float pi2 = 2.0f * static_cast<float>(std::numbers::pi);

            for (uint32_t f = 0; f < frames; ++f) {
                float t = static_cast<float>((start + f) % static_cast<uint64_t>(sampleRate * 4.0f)) / sampleRate;
                float progress = t / 4.0f;
                float curFreq = 20.0f + progress * 480.0f; // 20 Hz to 500 Hz
                float sample = 0.30f * std::sin(pi2 * curFreq * t);
                preallocInL[f] = sample;
                preallocInR[f] = sample;
            }
            synthPhase.fetch_add(frames, std::memory_order_relaxed);

        } else {
            // Windows Loopback Mode (Caution: Feedback prevention)
            const size_t neededSamples = frames * 2;
            size_t readCount = loopbackRing.read(preallocCaptureStaging.data(), neededSamples);
            if (readCount < neededSamples) {
                std::fill(preallocCaptureStaging.begin() + readCount, preallocCaptureStaging.begin() + neededSamples, 0.0f);
            }
            for (uint32_t f = 0; f < frames; ++f) {
                preallocInL[f] = preallocCaptureStaging[f * 2 + 0];
                preallocInR[f] = preallocCaptureStaging[f * 2 + 1];
            }
        }

        // Step 2: Crossover Processing
        crossoverL.processBlock(preallocInL.data(), preallocLowL.data(), preallocHighL.data(), frames);
        crossoverR.processBlock(preallocInR.data(), preallocLowR.data(), preallocHighR.data(), frames);

        // Step 3: Audition Mode Mixing
        float* finalL = preallocInL.data();
        float* finalR = preallocInR.data();

        if (mode == AuditionMode::FullRecombined) {
            for (uint32_t f = 0; f < frames; ++f) {
                finalL[f] = preallocLowL[f] + preallocHighL[f];
                finalR[f] = preallocLowR[f] + preallocHighR[f];
            }
        } else if (mode == AuditionMode::SubwooferOnly) {
            // Hear ONLY deep sub frequencies
            finalL = preallocLowL.data();
            finalR = preallocLowR.data();
        } else if (mode == AuditionMode::SatellitesOnly) {
            // Hear ONLY satellites / mids & highs
            finalL = preallocHighL.data();
            finalR = preallocHighR.data();
        } else {
            // Bypass mode: finalL and finalR remain untouched preallocIn
        }

        // Metering
        meterSub.processBlock(preallocLowL.data(), frames);
        meterSat.processBlock(preallocHighL.data(), frames);

        // Step 4: Limiter & Master Gain
        const float linearGain = std::pow(10.0f, masterGainDb.load(std::memory_order_relaxed) / 20.0f);
        const bool useLimiter = limiterEnabled.load(std::memory_order_relaxed);

        for (uint32_t f = 0; f < frames; ++f) {
            float outL = finalL[f] * linearGain;
            float outR = finalR[f] * linearGain;

            if (useLimiter) {
                outL = limiter.processSample(outL);
                outR = limiter.processSample(outR);
            }

            for (uint32_t c = 0; c < chCount; ++c) {
                output[f * chCount + c] = (c == 0) ? outL : outR;
            }
        }

        meterOut.processBlock(output, frames * chCount);
    });

    playback.start();
    capture.start();

    bool running = true;
    std::string statusMsg = "Studio Synth Mode active. Clean, stutter-free audio streaming.";

    while (running) {
        if (_kbhit()) {
            int key = _getch();
            if (key == 'q' || key == 'Q' || key == 27) {
                running = false;
                break;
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
            } else if (key == 'a' || key == 'A') {
                uint8_t m = (auditionMode.load() + 1) % 4;
                auditionMode.store(m);
                if (m == 0) statusMsg = "Audition: [FULL 2.1 RECOMBINED] (Flat Linkwitz-Riley 4th Order)";
                else if (m == 1) statusMsg = "Audition: [SUBWOOFER ONLY] (Isolating frequencies below " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz)";
                else if (m == 2) statusMsg = "Audition: [SATELLITES ONLY] (Isolating frequencies above " + std::to_string(static_cast<int>(crossoverFreq.load())) + " Hz)";
                else statusMsg = "Audition: [BYPASS] (Raw input signal)";
            } else if (key == 't' || key == 'T') {
                uint8_t s = (soundSource.load() + 1) % 3;
                soundSource.store(s);
                if (s == 0) statusMsg = "Source: Clean Synth Groove (55 Hz Bass + Warm Chords)";
                else if (s == 1) statusMsg = "Source: Sine Sweep (20 Hz - 500 Hz Continuous)";
                else statusMsg = "Source: Windows Audio Loopback (Play music on your PC)";
            } else if (key == 'l' || key == 'L') {
                bool l = !limiterEnabled.load();
                limiterEnabled.store(l);
                statusMsg = l ? "Peak Limiter: ENABLED (-0.1 dBFS ceiling)" : "Peak Limiter: DISABLED";
            } else if (key == 'm' || key == 'M') {
                bool m = !isMuted.load();
                isMuted.store(m);
                statusMsg = m ? "Audio MUTED" : "Audio UNMUTED";
            } else if (key == 72) { // Up arrow
                float g = masterGainDb.load() + 1.0f;
                if (g > 6.0f) g = 6.0f;
                masterGainDb.store(g);
                statusMsg = "Master Gain: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 80) { // Down arrow
                float g = masterGainDb.load() - 1.0f;
                if (g < -40.0f) g = -40.0f;
                masterGainDb.store(g);
                statusMsg = "Master Gain: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 's' || key == 'S') {
                auto profile = config::ProfileManager::makePresetBassManaged2Point1(crossoverFreq.load());
                profile.masterGainDb = masterGainDb.load();
                profile.limiterEnabled = limiterEnabled.load();
                auto path = config::ProfileManager::getProfilesDirectory() / "TunedProfile.json";
                if (config::ProfileManager::saveToFile(path, profile)) {
                    statusMsg = "Saved profile to: " + path.string();
                }
            }
        }

        // Live Dashboard Rendering
        std::cout << "\x1b[H";
        std::cout << "========================================================================\n";
        std::cout << "         MaxxDSP Real-Time Interactive Audio Tuner & DSP Console        \n";
        std::cout << "========================================================================\n\n";

        std::wcout << L"Endpoint : " << defaultDev.friendlyName << L" (" << static_cast<int>(sampleRate) << L" Hz)\n";

        const uint8_t src = soundSource.load();
        std::cout << "Source   : ";
        if (src == 0) std::cout << "[1. CLEAN SYNTH GROOVE (55 Hz Bass + Chords)]\n";
        else if (src == 1) std::cout << "[2. CONTINUOUS SINE SWEEP (20 Hz - 500 Hz)]\n";
        else std::cout << "[3. WINDOWS AUDIO LOOPBACK]\n";

        const uint8_t mode = auditionMode.load();
        std::cout << "Audition : ";
        if (mode == 0) std::cout << "[FULL 2.1 RECOMBINED] (Flat LR4 Sum)\n";
        else if (mode == 1) std::cout << "[SUBWOOFER ONLY]  <-- Listening to only Low-Pass Bass!\n";
        else if (mode == 2) std::cout << "[SATELLITES ONLY] <-- Listening to only High-Pass Mids/Treble!\n";
        else std::cout << "[RAW BYPASS]\n";

        std::cout << "Crossover: " << std::fixed << std::setprecision(0) << crossoverFreq.load()
                  << " Hz (Linkwitz-Riley 4th Order, 24 dB/octave slope)\n";
        std::cout << "Limiter  : " << (limiterEnabled.load() ? "[ACTIVE -0.1 dBFS]" : "[OFF]") << "\n";
        std::cout << "Volume   : " << std::fixed << std::setprecision(1) << masterGainDb.load() << " dB "
                  << (isMuted.load() ? "[MUTED]" : "") << "\n\n";

        // Level Meters
        float dbSub = meterSub.peakDb();
        float dbSat = meterSat.peakDb();
        float dbOut = meterOut.peakDb();

        std::cout << "--- REAL-TIME FILTER BAND METERS ---\n";
        std::cout << "  Sub Bass  (<" << std::setw(3) << static_cast<int>(crossoverFreq.load()) << "Hz) [" << makeVuBar(dbSub) << "] "
                  << std::setw(5) << std::fixed << std::setprecision(1) << dbSub << " dBFS\n";
        std::cout << "  Satellites(>" << std::setw(3) << static_cast<int>(crossoverFreq.load()) << "Hz) [" << makeVuBar(dbSat) << "] "
                  << std::setw(5) << std::fixed << std::setprecision(1) << dbSat << " dBFS\n";
        std::cout << "  Master Out        [" << makeVuBar(dbOut) << "] "
                  << std::setw(5) << std::fixed << std::setprecision(1) << dbOut << " dBFS\n\n";

        std::cout << "--- FINE-TUNING HOTKEYS ---\n";
        std::cout << "  [A]        : Cycle Audition Mode (Full / Sub Only / Satellites Only / Bypass)\n";
        std::cout << "  [+] / [-]  : Adjust Crossover Cutoff (" << static_cast<int>(crossoverFreq.load()) << " Hz)\n";
        std::cout << "  [T]        : Cycle Source (Synth Groove -> Sine Sweep -> Windows Audio)\n";
        std::cout << "  [L]        : Toggle Peak Limiter\n";
        std::cout << "  [Up]/[Down]: Adjust Volume\n";
        std::cout << "  [M]        : Toggle Mute\n";
        std::cout << "  [S]        : Save Profile\n";
        std::cout << "  [Q]        : Quit\n\n";

        std::cout << ">> " << statusMsg << std::string(35, ' ') << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(75));
    }

    std::cout << "\nStopping audio engine...\n";
    capture.stop();
    playback.stop();
    std::cout << "[OK] Live Tuner closed cleanly.\n";

    return 0;
}
