// maxxdsp_driver_selftest: plays a 1 kHz tone to a named render device, captures it back by WASAPI loopback
// and checks it arrived. Used to prove the MaxxDSP virtual audio device (or any device) end to end.
//
//   maxxdsp_driver_selftest [--device <name substring>] [--rate <Hz>] [--seconds <n>] [--level-db <dBFS>]
//
// Exit codes: 0 = SELFTEST OK, 1 = SELFTEST FAIL, 2 = SELFTEST NO DEVICE.
// Other modes: --formats, --exclusive <Hz> [--format 16|24|float], --print-default, --set-default.

#define NOMINMAX
#include "Tone.hpp"
#include "device/DeviceEnumerator.hpp"
#include "device/WasapiCaptureClient.hpp"
#include "device/WasapiPlaybackClient.hpp"

#include <audioclient.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <string>
#include <chrono>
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

// Asks the device, in exclusive mode, whether it takes stereo PCM at each rate/format the driver promises.
// Exclusive mode talks to the driver's own format list, not the shared-mode mixer, so every rate is a real test.
struct Fmt {
    const char* key; // --format value
    const char* label;
    WORD bits, valid;
    bool isFloat;
};
const Fmt kFormats[] = {{"16", "16-bit", 16, 16, false}, {"24", "24-bit", 32, 24, false}, {"float", "32-bit float", 32, 32, true}};
const DWORD kRates[] = {44100, 48000, 96000};

WAVEFORMATEXTENSIBLE makeFormat(const Fmt& f, DWORD rate) {
    WAVEFORMATEXTENSIBLE w{};
    w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    w.Format.nChannels = 2;
    w.Format.nSamplesPerSec = rate;
    w.Format.wBitsPerSample = f.bits;
    w.Format.nBlockAlign = static_cast<WORD>(2 * f.bits / 8);
    w.Format.nAvgBytesPerSec = rate * w.Format.nBlockAlign;
    w.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    w.Samples.wValidBitsPerSample = f.valid;
    w.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    w.SubFormat = f.isFloat ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
    return w;
}

bool openClient(const std::wstring& deviceId, Microsoft::WRL::ComPtr<IAudioClient>& client) {
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> mm;
    Microsoft::WRL::ComPtr<IMMDevice> dev;
    return SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&mm))) &&
           SUCCEEDED(mm->GetDevice(deviceId.c_str(), &dev)) &&
           SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client));
}

// Plays silence straight into the driver at one rate/format (exclusive mode, so the driver really runs at that
// rate) and checks the driver consumes frames at about the device clock.
int streamExclusive(const std::wstring& deviceId, DWORD rate, const std::string& formatKey, double seconds) {
    const Fmt* fmt = nullptr;
    for (const Fmt& f : kFormats)
        if (formatKey == f.key) fmt = &f;
    if (!fmt) return fail("--format must be 16, 24 or float");
    Microsoft::WRL::ComPtr<IAudioClient> client;
    if (!openClient(deviceId, client)) return fail("could not open the device");

    WAVEFORMATEXTENSIBLE w = makeFormat(*fmt, rate);
    REFERENCE_TIME period = 0;
    if (FAILED(client->GetDevicePeriod(nullptr, &period))) return fail("could not read the device period");
    period = (std::max)(period, static_cast<REFERENCE_TIME>(2000000)); // 200 ms: polling with coarse Windows timers must not underrun
    HRESULT hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, period, period, &w.Format, nullptr);
    if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) { // the usual exclusive-mode dance: re-ask with an aligned size
        UINT32 frames = 0;
        client->GetBufferSize(&frames);
        client.Reset();
        if (!openClient(deviceId, client)) return fail("could not reopen the device");
        period = static_cast<REFERENCE_TIME>(10000000.0 * frames / rate + 0.5);
        hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, period, period, &w.Format, nullptr);
    }
    if (FAILED(hr)) {
        char msg[96];
        std::snprintf(msg, sizeof msg, "the driver refused %lu Hz %s (0x%08lX)", static_cast<unsigned long>(rate),
                      fmt->label, static_cast<unsigned long>(hr));
        return fail(msg);
    }
    UINT32 bufFrames = 0;
    Microsoft::WRL::ComPtr<IAudioRenderClient> render;
    if (FAILED(client->GetBufferSize(&bufFrames)) || FAILED(client->GetService(IID_PPV_ARGS(&render))))
        return fail("could not get the render service");

    unsigned long long written = 0;
    BYTE* data = nullptr;
    if (FAILED(render->GetBuffer(bufFrames, &data)) || FAILED(render->ReleaseBuffer(bufFrames, AUDCLNT_BUFFERFLAGS_SILENT)))
        return fail("could not prime the buffer");
    written += bufFrames;
    if (FAILED(client->Start())) return fail("the stream did not start");
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long long>(seconds * 1000.0));
    while (std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        UINT32 padding = 0;
        if (FAILED(client->GetCurrentPadding(&padding))) return fail("lost the stream");
        const UINT32 room = bufFrames - padding;
        if (room == 0) continue;
        if (FAILED(render->GetBuffer(room, &data)) || FAILED(render->ReleaseBuffer(room, AUDCLNT_BUFFERFLAGS_SILENT)))
            return fail("could not write to the stream");
        written += room;
    }
    client->Stop();
    // The driver drains at the device clock, so what we could write is the buffer plus seconds * rate (+/- slack).
    const double expected = seconds * rate + bufFrames;
    if (static_cast<double>(written) < expected * 0.9 || static_cast<double>(written) > expected * 1.1) {
        char msg[120];
        std::snprintf(msg, sizeof msg, "the device clock ran at %.0f%% of %lu Hz", 100.0 * static_cast<double>(written) / expected,
                      static_cast<unsigned long>(rate));
        return fail(msg);
    }
    std::printf("EXCLUSIVE OK: %lu Hz %s, %llu frames consumed\n", static_cast<unsigned long>(rate), fmt->label, written);
    return 0;
}

int probeFormats(const std::wstring& deviceId) {
    Microsoft::WRL::ComPtr<IAudioClient> client;
    if (!openClient(deviceId, client)) return fail("could not open the device to probe formats");
    int bad = 0;
    for (const Fmt& f : kFormats) {
        for (DWORD r : kRates) {
            const WAVEFORMATEXTENSIBLE w = makeFormat(f, r);
            const bool ok = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &w.Format, nullptr) == S_OK;
            std::printf("  %-12s %6lu Hz: %s\n", f.label, static_cast<unsigned long>(r), ok ? "yes" : "NO");
            if (!ok) ++bad;
        }
    }
    if (bad) {
        std::printf("FORMATS FAIL: %d of 9 formats are not accepted\n", bad);
        return 1;
    }
    std::printf("FORMATS OK: 16/24-bit PCM and 32-bit float at 44100, 48000, 96000 Hz\n");
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    enum class Mode { Tone, Formats, PrintDefault, SetDefault, Exclusive } mode = Mode::Tone;
    std::string formatKey = "16";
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
        else if (a == L"--formats") mode = Mode::Formats;
        else if (a == L"--exclusive" && hasValue) { mode = Mode::Exclusive; rate = static_cast<unsigned>(std::wcstoul(argv[++i], nullptr, 10)); }
        else if (a == L"--format" && hasValue) formatKey = narrow(argv[++i]);
        else if (a == L"--print-default") mode = Mode::PrintDefault;
        else if (a == L"--set-default") mode = Mode::SetDefault;
        else {
            std::printf("usage: maxxdsp_driver_selftest [--device <name>] [--rate <Hz>] [--seconds <n>] [--level-db <dBFS>]\n"
                        "       maxxdsp_driver_selftest --formats | --print-default | --set-default [--device <name>]\n");
            return a == L"--help" ? 0 : 1;
        }
    }
    if (rate < 8000 || rate > 192000 || seconds < 1.0 || seconds > 60.0 || levelDb > 0.0 || levelDb < -90.0)
        return fail("argument out of range (rate 8000-192000, seconds 1-60, level-db -90..0)");

    device::DeviceEnumerator enumerator;
    if (mode == Mode::PrintDefault) { // for the install test: which device Windows is using right now
        std::printf("DEFAULT: %s\n", narrow(enumerator.getDefaultRenderDevice().friendlyName).c_str());
        return 0;
    }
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

    if (mode == Mode::Formats) return probeFormats(deviceId);
    if (mode == Mode::Exclusive) return streamExclusive(deviceId, rate, formatKey, seconds);
    if (mode == Mode::SetDefault) {
        if (!enumerator.setDefaultPlaybackEndpoint(deviceId)) return fail("could not set the default device");
        std::printf("SET-DEFAULT OK: %s\n", narrow(name).c_str());
        return 0;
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
