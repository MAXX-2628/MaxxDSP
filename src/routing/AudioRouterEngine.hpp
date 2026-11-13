#pragma once

#include "../device/WasapiCaptureClient.hpp"
#include "../device/WasapiPlaybackClient.hpp"
#include "../audio_core/AudioBuffer.hpp"
#include "../audio_core/RingBuffer.hpp"
#include "RoutingGraph.hpp"
#include <string>
#include <vector>
#include <memory>
#include <atomic>

namespace maxxdsp::routing {

struct OutputRouteStats {
    std::wstring deviceId;
    std::string routeName;
    uint32_t sampleRate = 0;
    uint32_t channelCount = 0;
    size_t ringBufferWatermark = 0;
    size_t ringBufferCapacity = 0;
    float watermarkPercent = 0.0f;
    uint64_t framesWritten = 0;
    uint64_t framesRead = 0;
    uint64_t underrunCount = 0;
    uint64_t overrunCount = 0;
    float gain = 1.0f;
    bool isMuted = false;
};

class AudioRouterEngine {
public:
    AudioRouterEngine();
    ~AudioRouterEngine();

    // Configure the capture source (loopback from render device)
    bool setCaptureSource(const std::wstring& deviceId = L"");

    // Add physical output endpoint
    bool addOutput(const std::wstring& deviceId = L"", const std::string& routeName = "Output");

    // Clear all outputs
    void clearOutputs();

    // Start all capture and playback pipelines
    bool start();

    // Stop all pipelines
    void stop();

    [[nodiscard]] bool isRunning() const noexcept;

    // Output routing controls
    void setOutputGain(size_t outputIndex, float linearGain) noexcept;
    void setOutputMute(size_t outputIndex, bool mute) noexcept;

    // DSP controls
    void enableBassManagement(bool enable, float crossoverHz = 80.0f);
    void enableLimiter(bool enable, float thresholdDb = -0.1f);
    void setMatrixGain(uint32_t inChannel, uint32_t outChannel, float gain) noexcept;

    // Telemetry
    [[nodiscard]] std::vector<OutputRouteStats> getOutputStats() const;

private:
    struct OutputWorker {
        std::wstring deviceId;
        std::string routeName;
        std::unique_ptr<device::WasapiPlaybackClient> client;
        std::unique_ptr<audio::SpscRingBuffer<float>> ringBuffer;
        std::atomic<float> gain{1.0f};
        std::atomic<bool> muted{false};
        std::atomic<uint64_t> framesWritten{0};
        std::atomic<uint64_t> framesRead{0};
        std::atomic<uint64_t> underrunCount{0};
        std::atomic<uint64_t> overrunCount{0};
    };

    std::unique_ptr<device::WasapiCaptureClient> m_capture;
    std::vector<std::unique_ptr<OutputWorker>> m_outputs;
    std::unique_ptr<AudioProcessingPipeline> m_pipeline;

    uint32_t m_captureChannels = 2;
    uint32_t m_captureSampleRate = 48000;
    std::atomic<bool> m_running{false};

    // Preallocated planar staging buffers (real-time safe)
    audio::AudioBuffer m_planarInput;
    audio::AudioBuffer m_planarOutput;
    std::vector<float> m_interleavedOutputBuffer;

    void onAudioCaptured(const float* interleavedInput, uint32_t frameCount, uint32_t channels);
};

} // namespace maxxdsp::routing
