#pragma once

#include <string>
#include <memory>
#include <functional>
#include <cstdint>

namespace maxxdsp::device {

// Real-time audio render callback: invoked on the MMCST Pro Audio thread.
// MUST NOT allocate memory, perform file I/O, or block on locks.
using AudioRenderCallback = std::function<void(float* interleavedOutput, uint32_t frameCount, uint32_t channelCount)>;

class WasapiPlaybackClient {
public:
    WasapiPlaybackClient();
    ~WasapiPlaybackClient();

    // Initialize playback client on the specified endpoint (empty string for default)
    bool initialize(const std::wstring& deviceId = L"", uint32_t desiredSampleRate = 48000);

    // Set callback invoked by the real-time WASAPI audio thread
    void setRenderCallback(AudioRenderCallback callback) noexcept;

    // Start playback stream
    bool start();

    // Stop playback stream
    void stop();

    [[nodiscard]] bool isRunning() const noexcept;
    [[nodiscard]] uint32_t sampleRate() const noexcept;
    [[nodiscard]] uint32_t channelCount() const noexcept;
    [[nodiscard]] uint32_t bufferFrameCount() const noexcept;
    [[nodiscard]] uint64_t underrunCount() const noexcept;
    // What the device reports as its delay (GetStreamLatency plus one buffer), in ms; 0 before initialize().
    // Some devices (Bluetooth especially) under-report, so treat it as a starting guess.
    [[nodiscard]] double reportedLatencyMs() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace maxxdsp::device
