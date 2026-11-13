#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include "../../src/device/WasapiCaptureClient.hpp"
#include "../../src/audio_core/RingBuffer.hpp"
#include "../../src/routing/RoutingGraph.hpp"
#include "../../src/dsp/PeakRmsDetector.hpp"
#include "../../src/config/ProfileManager.hpp"

#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <atomic>
#include <cmath>
#include <numbers>
#include <conio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace maxxdsp;

static std::string makeVuBar(float db, int maxChars = 24) {
    if (db <= -60.0f) return std::string(maxChars, ' ');
    float clamped = std::clamp(db, -60.0f, 0.0f);
    int filled = static_cast<int>(((clamped + 60.0f) / 60.0f) * maxChars);
    filled = std::clamp(filled, 0, maxChars);
    std::string bar = std::string(filled, '=') + std::string(maxChars - filled, ' ');
    return bar;
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    // Enable UTF-8 / ANSI support in console
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    GetConsoleMode(hOut, &dwMode);
    SetConsoleMode(hOut, dwMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

    std::cout << "\x1b[2J\x1b[H"; // Clear screen
    std::cout << "========================================================================\n";
    std::cout << "         MaxxDSP Real-Time Interactive Audio Tuner & DSP Console        \n";
    std::cout << "========================================================================\n\n";

    device::DeviceEnumerator enumerator;
    auto defaultDev = enumerator.getDefaultRenderDevice();

    std::wcout << L"Active Playback Endpoint: " << defaultDev.friendlyName << L"\n";
    std::cout << "Format: " << defaultDev.sampleRate << " Hz, " << defaultDev.channelCount << " Channels\n\n";

    const float sampleRate = static_cast<float>(defaultDev.sampleRate > 0 ? defaultDev.sampleRate : 48000);

    // Tuning Parameters
    std::atomic<float> crossoverFreq{80.0f};
    std::atomic<bool> bassMgmtEnabled{true};
    std::atomic<float> masterGainDb{0.0f};
    std::atomic<bool> limiterEnabled{true};
    std::atomic<bool> isMuted{false};
    std::atomic<bool> playTestTone{false}; // false = loopback Windows audio, true = built-in test tone

    // Real-Time DSP Pipeline
    routing::AudioProcessingPipeline pipeline(sampleRate, 2, 3);
    pipeline.setMatrixGain(0, 0, 1.0f);
    pipeline.setMatrixGain(1, 1, 1.0f);
    pipeline.setMatrixGain(0, 2, 0.5f);
    pipeline.setMatrixGain(1, 2, 0.5f);
    pipeline.enableBassManagement(true, 80.0f);
    pipeline.enableLimiter(true, -0.1f);

    // Ballistics Meters
    dsp::PeakRmsDetector meterLeft;
    dsp::PeakRmsDetector meterRight;
    dsp::PeakRmsDetector meterSub;
    meterLeft.configure(sampleRate);
    meterRight.configure(sampleRate);
    meterSub.configure(sampleRate);

    // Lock-Free SPSC Audio Transfer Buffer
    audio::SpscRingBuffer<float> captureRing(32768);

    // Capture Client (Loopback)
    device::WasapiCaptureClient capture;
    capture.initializeLoopback();
    capture.setCaptureCallback([&](const float* data, uint32_t frames, uint32_t ch) {
        if (!playTestTone.load(std::memory_order_relaxed)) {
            captureRing.write(data, frames * ch);
        }
    });

    // Playback Client
    device::WasapiPlaybackClient playback;
    playback.initialize();

    std::vector<float> planarInL(2048, 0.0f);
    std::vector<float> planarInR(2048, 0.0f);
    std::vector<float> planarOutL(2048, 0.0f);
    std::vector<float> planarOutR(2048, 0.0f);
    std::vector<float> planarOutSub(2048, 0.0f);

    const float* inPtrs[2] = { planarInL.data(), planarInR.data() };
    float* outPtrs[3] = { planarOutL.data(), planarOutR.data(), planarOutSub.data() };

    std::atomic<uint64_t> toneFrameCounter{0};

    playback.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        if (isMuted.load(std::memory_order_relaxed)) {
            std::fill_n(output, frameCount * chCount, 0.0f);
            return;
        }

        const uint32_t needed = frameCount * chCount;
        if (planarInL.size() < frameCount) {
            planarInL.resize(frameCount, 0.0f);
            planarInR.resize(frameCount, 0.0f);
            planarOutL.resize(frameCount, 0.0f);
            planarOutR.resize(frameCount, 0.0f);
            planarOutSub.resize(frameCount, 0.0f);
        }

        if (playTestTone.load(std::memory_order_relaxed)) {
            // Generate composite tone: 60 Hz Sub Bass + 1000 Hz Midrange
            uint64_t startFrame = toneFrameCounter.load(std::memory_order_relaxed);
            constexpr float pi2 = 2.0f * static_cast<float>(std::numbers::pi);
            for (uint32_t f = 0; f < frameCount; ++f) {
                float t = static_cast<float>(startFrame + f) / sampleRate;
                float bass = 0.35f * std::sin(pi2 * 60.0f * t);
                float mid  = 0.20f * std::sin(pi2 * 1000.0f * t);
                float sample = bass + mid;
                planarInL[f] = sample;
                planarInR[f] = sample;
            }
            toneFrameCounter.fetch_add(frameCount, std::memory_order_relaxed);
        } else {
            // Read from capture ring buffer
            std::vector<float> captured(needed, 0.0f);
            size_t readSamples = captureRing.read(captured.data(), needed);
            if (readSamples < needed) {
                std::fill(captured.begin() + readSamples, captured.end(), 0.0f);
            }
            for (uint32_t f = 0; f < frameCount; ++f) {
                planarInL[f] = captured[f * 2 + 0];
                planarInR[f] = captured[f * 2 + 1];
            }
        }

        // Process through DSP pipeline
        pipeline.enableBassManagement(bassMgmtEnabled.load(std::memory_order_relaxed), crossoverFreq.load(std::memory_order_relaxed));
        pipeline.enableLimiter(limiterEnabled.load(std::memory_order_relaxed), -0.1f);

        pipeline.process(inPtrs, outPtrs, frameCount);

        // Metering
        meterLeft.processBlock(planarOutL.data(), frameCount);
        meterRight.processBlock(planarOutR.data(), frameCount);
        meterSub.processBlock(planarOutSub.data(), frameCount);

        // Master Gain
        float linearGain = std::pow(10.0f, masterGainDb.load(std::memory_order_relaxed) / 20.0f);

        // Interleave to output
        for (uint32_t f = 0; f < frameCount; ++f) {
            output[f * chCount + 0] = planarOutL[f] * linearGain;
            output[f * chCount + 1] = planarOutR[f] * linearGain;
        }
    });

    capture.start();
    playback.start();

    std::cout << "Audio Engine is RUNNING!\n";
    std::cout << "Play music on your PC (Spotify/YouTube/Browser) OR press [T] to toggle the test tone.\n\n";

    bool running = true;
    std::string statusMessage = "System ready. Use hotkeys below to fine-tune.";

    while (running) {
        if (_kbhit()) {
            int key = _getch();
            if (key == 'q' || key == 'Q' || key == 27) { // 27 = Escape
                running = false;
                break;
            } else if (key == '+' || key == '=') {
                float f = crossoverFreq.load() + 5.0f;
                if (f > 250.0f) f = 250.0f;
                crossoverFreq.store(f);
                statusMessage = "Crossover frequency increased to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == '-' || key == '_') {
                float f = crossoverFreq.load() - 5.0f;
                if (f < 40.0f) f = 40.0f;
                crossoverFreq.store(f);
                statusMessage = "Crossover frequency decreased to " + std::to_string(static_cast<int>(f)) + " Hz";
            } else if (key == 'b' || key == 'B') {
                bool b = !bassMgmtEnabled.load();
                bassMgmtEnabled.store(b);
                statusMessage = b ? "Bass Management: ENABLED (Linkwitz-Riley 4th Order)" : "Bass Management: BYPASSED (Full Range Stereo)";
            } else if (key == 'l' || key == 'L') {
                bool l = !limiterEnabled.load();
                limiterEnabled.store(l);
                statusMessage = l ? "Peak Limiter: ENABLED (-0.1 dBFS ceiling)" : "Peak Limiter: DISABLED";
            } else if (key == 'm' || key == 'M') {
                bool m = !isMuted.load();
                isMuted.store(m);
                statusMessage = m ? "Audio MUTED" : "Audio UNMUTED";
            } else if (key == 't' || key == 'T') {
                bool t = !playTestTone.load();
                playTestTone.store(t);
                statusMessage = t ? "Source: Built-in Dual-Tone (60 Hz Sub + 1 kHz Mid)" : "Source: Windows Audio Loopback Capture";
            } else if (key == 72) { // Up Arrow
                float g = masterGainDb.load() + 1.0f;
                if (g > 6.0f) g = 6.0f;
                masterGainDb.store(g);
                statusMessage = "Master Gain: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 80) { // Down Arrow
                float g = masterGainDb.load() - 1.0f;
                if (g < -40.0f) g = -40.0f;
                masterGainDb.store(g);
                statusMessage = "Master Gain: " + std::to_string(static_cast<int>(g)) + " dB";
            } else if (key == 's' || key == 'S') {
                auto profile = config::ProfileManager::makePresetBassManaged2Point1(crossoverFreq.load());
                profile.masterGainDb = masterGainDb.load();
                profile.limiterEnabled = limiterEnabled.load();
                profile.bassManagementEnabled = bassMgmtEnabled.load();
                auto path = config::ProfileManager::getProfilesDirectory() / "TunedProfile.json";
                if (config::ProfileManager::saveToFile(path, profile)) {
                    statusMessage = "Successfully saved tuned profile to: " + path.string();
                } else {
                    statusMessage = "Failed to save profile.";
                }
            }
        }

        // Render Live UI Dashboard
        std::cout << "\x1b[H"; // Cursor home
        std::cout << "========================================================================\n";
        std::cout << "         MaxxDSP Real-Time Interactive Audio Tuner & DSP Console        \n";
        std::cout << "========================================================================\n\n";

        std::cout << "Source         : " << (playTestTone.load() ? "[TEST TONE: 60Hz + 1kHz]" : "[WINDOWS AUDIO LOOPBACK]") << "\n";
        std::cout << "Bass Crossover : " << (bassMgmtEnabled.load() ? "[ACTIVE]" : "[BYPASS]")
                  << " @ " << std::fixed << std::setprecision(0) << crossoverFreq.load() << " Hz (Linkwitz-Riley 24 dB/oct)\n";
        std::cout << "Peak Limiter   : " << (limiterEnabled.load() ? "[ACTIVE -0.1 dBFS]" : "[OFF]") << "\n";
        std::cout << "Master Gain    : " << std::fixed << std::setprecision(1) << masterGainDb.load() << " dB "
                  << (isMuted.load() ? "[MUTED]" : "") << "\n\n";

        // Real-Time VU Meters
        float dbL = meterLeft.peakDb();
        float dbR = meterRight.peakDb();
        float dbSub = meterSub.peakDb();

        std::cout << "--- REAL-TIME AUDIO LEVEL METERS ---\n";
        std::cout << "  Left   [-60dB] [" << makeVuBar(dbL) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbL << " dBFS\n";
        std::cout << "  Right  [-60dB] [" << makeVuBar(dbR) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbR << " dBFS\n";
        std::cout << "  Sub/LFE[-60dB] [" << makeVuBar(dbSub) << "] " << std::setw(5) << std::fixed << std::setprecision(1) << dbSub << " dBFS\n\n";

        std::cout << "--- LIVE CONTROLS (Press key to adjust instantly) ---\n";
        std::cout << "  [+] / [-]  : Adjust Subwoofer Crossover (" << static_cast<int>(crossoverFreq.load()) << " Hz)\n";
        std::cout << "  [B]        : Toggle Bass Management Crossover (ON/OFF)\n";
        std::cout << "  [L]        : Toggle Brickwall Peak Limiter (ON/OFF)\n";
        std::cout << "  [Up]/[Down]: Adjust Master Volume (" << std::fixed << std::setprecision(1) << masterGainDb.load() << " dB)\n";
        std::cout << "  [T]        : Toggle Internal Dual-Tone vs. PC Audio\n";
        std::cout << "  [M]        : Toggle Mute\n";
        std::cout << "  [S]        : Save Current Tuned Configuration to File\n";
        std::cout << "  [Q]        : Quit Tuner\n\n";

        std::cout << ">> " << statusMessage << std::string(30, ' ') << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    std::cout << "\nStopping audio engine...\n";
    capture.stop();
    playback.stop();
    std::cout << "[OK] Live Tuner closed cleanly.\n";

    return 0;
}
