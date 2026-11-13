#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include <iostream>
#include <cmath>
#include <numbers>
#include <thread>
#include <chrono>
#include <string>

int main(int argc, char* argv[]) {
    std::cout << "============================================================\n";
    std::cout << "          MaxxDSP WASAPI Physical Playback Probe            \n";
    std::cout << "============================================================\n\n";

    maxxdsp::device::DeviceEnumerator enumerator;
    auto devices = enumerator.enumerateRenderDevices(maxxdsp::device::EndpointState::Active);
    auto def = enumerator.getDefaultRenderDevice();

    size_t targetIdx = SIZE_MAX;

    if (argc > 1) {
        try {
            int argNum = std::stoi(argv[1]);
            if (argNum >= 1 && argNum <= static_cast<int>(devices.size())) {
                targetIdx = static_cast<size_t>(argNum - 1);
            }
        } catch (...) {}
    }

    if (targetIdx == SIZE_MAX) {
        // Default to system default device
        for (size_t i = 0; i < devices.size(); ++i) {
            if (devices[i].id == def.id) {
                targetIdx = i;
                break;
            }
        }
        if (targetIdx == SIZE_MAX && !devices.empty()) {
            targetIdx = 0;
        }
    }

    std::cout << "Available Audio Render Devices:\n";
    for (size_t i = 0; i < devices.size(); ++i) {
        std::wcout << L"  [" << (i + 1) << L"] " << devices[i].friendlyName;
        if (devices[i].id == def.id) std::wcout << L" *** (DEFAULT) ***";
        if (i == targetIdx) std::wcout << L" <-- [TARGET]";
        std::wcout << L"\n";
    }
    std::cout << "\n";

    if (devices.empty()) {
        std::cerr << "[ERROR] No audio playback devices found.\n";
        return 1;
    }

    const auto& chosen = devices[targetIdx];
    std::wcout << L"Testing Target Output Device: " << chosen.friendlyName << L"\n";
    std::wcout << L"  Sample Rate: " << chosen.sampleRate << L" Hz\n";
    std::wcout << L"  Channels   : " << chosen.channelCount << L"\n\n";

    maxxdsp::device::WasapiPlaybackClient player;
    if (!player.initialize(chosen.id)) {
        std::cerr << "[ERROR] Failed to initialize WASAPI Playback Client on target device.\n";
        return 1;
    }

    std::cout << "Initialized WASAPI Stream:\n";
    std::cout << "  Negotiated Sample Rate: " << player.sampleRate() << " Hz\n";
    std::cout << "  Negotiated Channels   : " << player.channelCount() << "\n";
    std::cout << "  Buffer Size (frames)  : " << player.bufferFrameCount() << " ("
              << (player.bufferFrameCount() * 1000.0 / player.sampleRate()) << " ms)\n\n";

    // Synthetic tone generator state: 440 Hz Sine Wave at -12 dBFS (~0.25 amplitude)
    const float sampleRate = static_cast<float>(player.sampleRate());
    const float targetFreq = 440.0f;
    const float omega = 2.0f * static_cast<float>(std::numbers::pi) * (targetFreq / sampleRate);
    const float amplitude = 0.25f; // -12 dBFS

    std::atomic<uint64_t> totalFramesRendered{0};

    player.setRenderCallback([&](float* output, uint32_t frameCount, uint32_t chCount) {
        uint64_t startFrame = totalFramesRendered.load(std::memory_order_relaxed);
        for (uint32_t f = 0; f < frameCount; ++f) {
            uint64_t frameIdx = startFrame + f;
            float sample = amplitude * std::sin(omega * static_cast<float>(frameIdx));

            for (uint32_t c = 0; c < chCount; ++c) {
                output[f * chCount + c] = sample;
            }
        }
        totalFramesRendered.fetch_add(frameCount, std::memory_order_relaxed);
    });

    std::cout << "Starting audio playback (1.5 seconds reference test tone)...\n";
    if (!player.start()) {
        std::cerr << "[ERROR] Failed to start WASAPI playback.\n";
        return 1;
    }

    // Run for 1.5 seconds
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));

    player.stop();

    std::cout << "[OK] Playback completed successfully!\n";
    std::cout << "  Total Frames Rendered: " << totalFramesRendered.load() << "\n";
    std::cout << "  Underrun Count       : " << player.underrunCount() << "\n\n";

    return 0;
}