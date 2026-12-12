// maxxdsp_driver_selftest: plays a 1 kHz tone to a named render device, captures it back by WASAPI loopback
// and checks it arrived. Used to prove the MaxxDSP virtual audio device (or any device) end to end.
//
//   maxxdsp_driver_selftest [--device <name substring>] [--rate <Hz>] [--seconds <n>] [--level-db <dBFS>]
//
// Exit codes: 0 = SELFTEST OK, 1 = SELFTEST FAIL, 2 = SELFTEST NO DEVICE.

#include "Tone.hpp"
#include "device/DeviceEnumerator.hpp"
#include "device/WasapiCaptureClient.hpp"
#include "device/WasapiPlaybackClient.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace maxxdsp;

namespace {

std::string narrow(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s.push_back(c < 128 ? static_cast<char>(c) : '?');
    return s;
}

bool containsNoCase(const std::wstring& hay, const std::wstring& needle) {
    auto lower = [](std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
        return s;
    };
    return lower(hay).find(lower(needle)) != std::wstring::npos;
}

int fail(const std::string& reason) {
    std::printf("SELFTEST FAIL: %s\n", reason.c_str());
    return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    std::wstring name = L"MaxxDSP Audio Device";
    unsigned rate = 48000;
    double seconds = 3.0, levelDb = -30.0;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (a == L"--device" && hasValue) name = argv[++i];
        else if (a == L"--rate" && hasValue) rate = static_cast<unsigned>(std::wcstoul(argv[++i], nullptr, 10));
        else if (a == L"--seconds" && hasValue) seconds = std::wcstod(argv[++i], nullptr);
        else if (a == L"--level-db" && hasValue) levelDb = std::wcstod(argv[++i], nullptr);
        else {
            std::printf("usage: maxxdsp_driver_selftest [--device <name>] [--rate <Hz>] [--seconds <n>] [--level-db <dBFS>]\n");
            return a == L"--help" ? 0 : 1;
        }
    }
    if (rate < 8000 || rate > 192000 || seconds < 1.0 || seconds > 60.0 || levelDb > 0.0 || levelDb < -90.0)
        return fail("argument out of range (rate 8000-192000, seconds 1-60, level-db -90..0)");

    device::DeviceEnumerator enumerator;
    std::wstring deviceId;
    for (const auto& d : enumerator.enumerateRenderDevices()) {
        if (containsNoCase(d.friendlyName, name)) {
            deviceId = d.id;
            break;
        }
    }
    if (deviceId.empty()) {
        std::printf("SELFTEST NO DEVICE: %s\n", narrow(name).c_str());
        return 2;
    }

    // Capture first so the first tone samples are not lost.
    device::WasapiCaptureClient capture;
    std::mutex mu;
    std::vector<float> mono;
    if (!capture.initializeLoopback(deviceId)) return fail("could not open loopback capture on the device");
    capture.setCaptureCallback([&](const float* in, uint32_t frames, uint32_t channels) {
        if (!in || channels == 0) return;
        std::lock_guard<std::mutex> lock(mu);
        for (uint32_t f = 0; f < frames; ++f) mono.push_back(in[static_cast<size_t>(f) * channels]);
    });

    device::WasapiPlaybackClient playback;
    if (!playback.initialize(deviceId, rate)) return fail("could not open the device for playback");
    const double amp = std::pow(10.0, levelDb / 20.0);
    const double step = 2.0 * 3.14159265358979323846 * 1000.0 / static_cast<double>(playback.sampleRate());
    double phase = 0.0;
    playback.setRenderCallback([&](float* out, uint32_t frames, uint32_t channels) {
        for (uint32_t f = 0; f < frames; ++f) {
            const float v = static_cast<float>(amp * std::sin(phase));
            phase += step;
            if (phase > 2.0 * 3.14159265358979323846) phase -= 2.0 * 3.14159265358979323846;
            for (uint32_t c = 0; c < channels; ++c) out[static_cast<size_t>(f) * channels + c] = v;
        }
    });

    if (!capture.start()) return fail("loopback capture did not start");
    if (!playback.start()) {
        capture.stop();
        return fail("playback did not start");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<long long>(seconds * 1000.0)));
    playback.stop();
    capture.stop();

    const float capRate = static_cast<float>(capture.sampleRate());
    std::vector<float> heard;
    {
        std::lock_guard<std::mutex> lock(mu);
        // Drop the first 0.5 s (stream start-up) so the measurement sees steady tone.
        const size_t skip = std::min(mono.size(), static_cast<size_t>(capRate * 0.5f));
        heard.assign(mono.begin() + static_cast<std::ptrdiff_t>(skip), mono.end());
    }
    if (heard.size() < static_cast<size_t>(capRate * 0.5f)) return fail("captured less than half a second of audio");

    const float at1k = tools::toneLevelDb(heard, capRate, 1000.0f);
    const float at2k3 = tools::toneLevelDb(heard, capRate, 2300.0f);
    if (std::fabs(at1k - static_cast<float>(levelDb)) > 6.0f) {
        char msg[160];
        std::snprintf(msg, sizeof msg, "1 kHz level %.1f dBFS is not within 6 dB of the expected %.1f dBFS", at1k, levelDb);
        return fail(msg);
    }
    if (at1k - at2k3 < 30.0f) {
        char msg[160];
        std::snprintf(msg, sizeof msg, "1 kHz is only %.1f dB above 2.3 kHz (need 30 dB): not a clean tone", at1k - at2k3);
        return fail(msg);
    }
    std::printf("SELFTEST OK: %.1f dBFS at 1 kHz (rate %u)\n", at1k, static_cast<unsigned>(capRate));
    return 0;
}
