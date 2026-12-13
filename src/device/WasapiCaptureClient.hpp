#pragma once

#include <string>
#include <memory>
#include <functional>
#include <cstdint>

namespace maxxdsp::device {

// Real-time audio capture callback: invoked on the MMCST Pro Audio thread when new captured audio packets arrive.
using AudioCaptureCallback = std::function<void(const float* interleavedInput, uint32_t frameCount, uint32_t channelCount)>;

class WasapiCaptureClient {
public:
    WasapiCaptureClient();
    ~WasapiCaptureClient();

    // Initialize loopback capture on the specified render endpoint (empty string for default)
    bool initializeLoopback(const std::wstring& deviceId = L"");

    // Record from a microphone (empty string for the default capture device); same callback and start/stop as loopback
    bool initializeMicrophone(const std::wstring& deviceId = L"");

    // Set callback invoked when audio packets are captured
    void setCaptureCallback(AudioCaptureCallback callback) noexcept;

    // Start loopback capture stream
    bool start();

    // Stop capture stream
    void stop();

    [[nodiscard]] bool isRunning() const noexcept;
    [[nodiscard]] uint32_t sampleRate() const noexcept;
    [[nodiscard]] uint32_t channelCount() const noexcept;
    [[nodiscard]] uint64_t capturedFrameCount() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace maxxdsp::device
