#include "../../src/device/DeviceEnumerator.hpp"
#include "../../src/routing/AudioRouterEngine.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <iomanip>

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    std::cout << "============================================================\n";
    std::cout << "        MaxxDSP Real-Time Multi-Output Audio Router         \n";
    std::cout << "============================================================\n\n";

    maxxdsp::device::DeviceEnumerator enumerator;
    auto devices = enumerator.enumerateRenderDevices(maxxdsp::device::EndpointState::Active);

    if (devices.empty()) {
        std::cerr << "[ERROR] No active audio output devices found.\n";
        return 1;
    }

    std::wcout << L"Available Physical Outputs:\n";
    for (size_t i = 0; i < devices.size(); ++i) {
        std::wcout << L"  [" << i << L"] " << devices[i].friendlyName;
        if (devices[i].isDefaultPlayback) std::wcout << L" (DEFAULT)";
        std::wcout << L"\n";
    }
    std::cout << "\n";

    maxxdsp::routing::AudioRouterEngine router;

    // Step 1: Set capture source to Default Loopback
    std::cout << "Configuring WASAPI Loopback Capture on Default Device...\n";
    if (!router.setCaptureSource()) {
        std::cerr << "[ERROR] Failed to initialize loopback capture.\n";
        return 1;
    }

    // Step 2: Add primary output (Default Device)
    std::cout << "Adding Route 1: Default Playback Endpoint...\n";
    if (!router.addOutput(L"", "Main Output")) {
        std::cerr << "[ERROR] Failed to add primary output route.\n";
        return 1;
    }

    // Step 3: If a second device is available, add it as a secondary multi-output branch!
    if (devices.size() > 1) {
        size_t secIdx = 0;
        for (size_t i = 0; i < devices.size(); ++i) {
            if (!devices[i].isDefaultPlayback) {
                secIdx = i;
                break;
            }
        }
        std::wcout << L"Adding Route 2 (Multi-Output Fan-Out): " << devices[secIdx].friendlyName << L"...\n";
        router.addOutput(devices[secIdx].id, "Secondary Output");
    }

    // Step 4: Configure DSP Pipeline (Bass management + Limiter)
    std::cout << "Enabling DSP Pipeline:\n";
    std::cout << "  - Linkwitz-Riley 4th Order Subwoofer Crossover (80 Hz)\n";
    std::cout << "  - Zero-Latency Peak Brickwall Limiter (-0.1 dBFS)\n\n";
    router.enableBassManagement(true, 80.0f);
    router.enableLimiter(true, -0.1f);

    // Step 5: Start routing
    std::cout << "Starting Audio Router Engine...\n";
    if (!router.start()) {
        std::cerr << "[ERROR] Failed to start router engine.\n";
        return 1;
    }

    std::cout << "[RUNNING] Audio Router is active! Streaming audio in real time.\n";
    std::cout << "Collecting live telemetry (running for 3 seconds)...\n\n";

    for (int sec = 1; sec <= 3; ++sec) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        auto stats = router.getOutputStats();

        std::cout << "--- Telemetry Snapshot (T+" << sec << "s) ---\n";
        for (size_t i = 0; i < stats.size(); ++i) {
            const auto& s = stats[i];
            std::cout << "  Route [" << i << "] (" << s.routeName << "):\n";
            std::cout << "    Format     : " << s.sampleRate << " Hz, " << s.channelCount << " ch\n";
            std::cout << "    Watermark  : " << s.ringBufferWatermark << " / " << s.ringBufferCapacity
                      << " samples (" << std::fixed << std::setprecision(1) << s.watermarkPercent << "%)\n";
            std::cout << "    Frames Read: " << s.framesRead << " | Written: " << s.framesWritten << "\n";
            std::cout << "    Dropouts   : " << s.underrunCount << " underruns, " << s.overrunCount << " overruns\n";
        }
        std::cout << "\n";
    }

    router.stop();
    std::cout << "[OK] Audio Router stopped cleanly.\n";

    return 0;
}
