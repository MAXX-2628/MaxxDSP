#include "AudioRouterEngine.hpp"
#include <algorithm>
#include <cmath>

namespace maxxdsp::routing {

AudioRouterEngine::AudioRouterEngine() {
    m_capture = std::make_unique<device::WasapiCaptureClient>();
    m_pipeline = std::make_unique<AudioProcessingPipeline>(48000.0f, 2, 2);

    constexpr uint32_t maxFrames = 4096;
    m_planarInput.allocate(8, maxFrames);
    m_planarOutput.allocate(8, maxFrames);
    m_interleavedOutputBuffer.resize(8 * maxFrames, 0.0f);
}

AudioRouterEngine::~AudioRouterEngine() {
    stop();
}

bool AudioRouterEngine::setCaptureSource(const std::wstring& deviceId) {
    stop();
    if (!m_capture->initializeLoopback(deviceId)) {
        return false;
    }

    m_captureChannels = m_capture->channelCount();
    m_captureSampleRate = m_capture->sampleRate();

    m_pipeline = std::make_unique<AudioProcessingPipeline>(
        static_cast<float>(m_captureSampleRate),
        m_captureChannels,
        m_captureChannels
    );

    m_capture->setCaptureCallback([this](const float* input, uint32_t frames, uint32_t ch) {
        onAudioCaptured(input, frames, ch);
    });

    return true;
}

bool AudioRouterEngine::addOutput(const std::wstring& deviceId, const std::string& routeName) {
    auto worker = std::make_unique<OutputWorker>();
    worker->deviceId = deviceId;
    worker->routeName = routeName;
    worker->client = std::make_unique<device::WasapiPlaybackClient>();

    if (!worker->client->initialize(deviceId, m_captureSampleRate)) {
        return false;
    }

    const uint32_t outChannels = worker->client->channelCount();
    // Capacity for ~350ms of audio buffer: 16384 frames * channels
    const size_t ringCapacity = 16384 * outChannels;
    worker->ringBuffer = std::make_unique<audio::SpscRingBuffer<float>>(ringCapacity);

    OutputWorker* pWorker = worker.get();

    worker->client->setRenderCallback([pWorker, outChannels](float* output, uint32_t frames, uint32_t chCount) {
        const size_t neededSamples = frames * chCount;
        const size_t readSamples = pWorker->ringBuffer->read(output, neededSamples);

        pWorker->framesRead.fetch_add(readSamples / chCount, std::memory_order_relaxed);

        if (readSamples < neededSamples) {
            // Buffer underrun: fill remainder with silence
            std::fill_n(output + readSamples, neededSamples - readSamples, 0.0f);
            pWorker->underrunCount.fetch_add(1, std::memory_order_relaxed);
        }

        const bool isMuted = pWorker->muted.load(std::memory_order_relaxed);
        if (isMuted) {
            std::fill_n(output, neededSamples, 0.0f);
            return;
        }

        const float g = pWorker->gain.load(std::memory_order_relaxed);
        if (std::abs(g - 1.0f) > 1.0e-5f) {
            for (size_t s = 0; s < neededSamples; ++s) {
                output[s] *= g;
            }
        }
    });

    m_outputs.push_back(std::move(worker));
    return true;
}

void AudioRouterEngine::clearOutputs() {
    stop();
    m_outputs.clear();
}

bool AudioRouterEngine::start() {
    if (m_running.load()) return true;

    for (auto& out : m_outputs) {
        if (!out->client->start()) {
            stop();
            return false;
        }
    }

    if (!m_capture->start()) {
        stop();
        return false;
    }

    m_running.store(true);
    return true;
}

void AudioRouterEngine::stop() {
    if (!m_running.load()) return;

    m_running.store(false);
    m_capture->stop();

    for (auto& out : m_outputs) {
        out->client->stop();
    }
}

bool AudioRouterEngine::isRunning() const noexcept {
    return m_running.load();
}

void AudioRouterEngine::setOutputGain(size_t outputIndex, float linearGain) noexcept {
    if (outputIndex < m_outputs.size()) {
        m_outputs[outputIndex]->gain.store(std::max(0.0f, linearGain), std::memory_order_relaxed);
    }
}

void AudioRouterEngine::setOutputMute(size_t outputIndex, bool mute) noexcept {
    if (outputIndex < m_outputs.size()) {
        m_outputs[outputIndex]->muted.store(mute, std::memory_order_relaxed);
    }
}

void AudioRouterEngine::enableBassManagement(bool enable, float crossoverHz) {
    if (m_pipeline) {
        m_pipeline->enableBassManagement(enable, crossoverHz);
    }
}

void AudioRouterEngine::enableLimiter(bool enable, float thresholdDb) {
    if (m_pipeline) {
        m_pipeline->enableLimiter(enable, thresholdDb);
    }
}

void AudioRouterEngine::setMatrixGain(uint32_t inChannel, uint32_t outChannel, float gain) noexcept {
    if (m_pipeline) {
        m_pipeline->setMatrixGain(inChannel, outChannel, gain);
    }
}

std::vector<OutputRouteStats> AudioRouterEngine::getOutputStats() const {
    std::vector<OutputRouteStats> stats;
    stats.reserve(m_outputs.size());

    for (const auto& out : m_outputs) {
        OutputRouteStats s;
        s.deviceId = out->deviceId;
        s.routeName = out->routeName;
        s.sampleRate = out->client->sampleRate();
        s.channelCount = out->client->channelCount();
        s.ringBufferWatermark = out->ringBuffer ? out->ringBuffer->availableToRead() : 0;
        s.ringBufferCapacity = out->ringBuffer ? out->ringBuffer->capacity() : 0;
        s.watermarkPercent = (s.ringBufferCapacity > 0)
            ? (static_cast<float>(s.ringBufferWatermark) / static_cast<float>(s.ringBufferCapacity) * 100.0f)
            : 0.0f;
        s.framesWritten = out->framesWritten.load(std::memory_order_relaxed);
        s.framesRead = out->framesRead.load(std::memory_order_relaxed);
        s.underrunCount = out->underrunCount.load(std::memory_order_relaxed);
        s.overrunCount = out->overrunCount.load(std::memory_order_relaxed);
        s.gain = out->gain.load(std::memory_order_relaxed);
        s.isMuted = out->muted.load(std::memory_order_relaxed);

        stats.push_back(s);
    }

    return stats;
}

void AudioRouterEngine::onAudioCaptured(const float* interleavedInput, uint32_t frameCount, uint32_t channels) {
    if (!m_running.load(std::memory_order_relaxed) || frameCount == 0) return;

    const uint32_t chans = std::min(channels, m_planarInput.channelCount());
    const uint32_t frames = std::min(frameCount, m_planarInput.frameCount());

    // Step 1: Unpack interleaved -> planar
    for (uint32_t c = 0; c < chans; ++c) {
        float* dst = m_planarInput.channelData(c);
        for (uint32_t f = 0; f < frames; ++f) {
            dst[f] = interleavedInput[f * channels + c];
        }
    }

    // Step 2: Run real-time DSP pipeline (Matrix + LR4 Crossover + Limiter)
    const float* const inPtrs[8] = {
        m_planarInput.channelData(0), m_planarInput.channelData(1),
        m_planarInput.channelData(2), m_planarInput.channelData(3),
        m_planarInput.channelData(4), m_planarInput.channelData(5),
        m_planarInput.channelData(6), m_planarInput.channelData(7)
    };
    float* const outPtrs[8] = {
        m_planarOutput.channelData(0), m_planarOutput.channelData(1),
        m_planarOutput.channelData(2), m_planarOutput.channelData(3),
        m_planarOutput.channelData(4), m_planarOutput.channelData(5),
        m_planarOutput.channelData(6), m_planarOutput.channelData(7)
    };

    m_pipeline->process(inPtrs, outPtrs, frames);

    // Step 3: Broadcast to all active output workers
    for (auto& outWorker : m_outputs) {
        const uint32_t outChans = outWorker->client->channelCount();
        const uint32_t totalSamples = frames * outChans;

        // Pack planar -> interleaved for this worker's channel count
        for (uint32_t f = 0; f < frames; ++f) {
            for (uint32_t c = 0; c < outChans; ++c) {
                float sample = (c < m_planarOutput.channelCount()) ? m_planarOutput.channelData(c)[f] : 0.0f;
                m_interleavedOutputBuffer[f * outChans + c] = sample;
            }
        }

        // Lock-free write to worker ring buffer
        size_t written = outWorker->ringBuffer->write(m_interleavedOutputBuffer.data(), totalSamples);
        outWorker->framesWritten.fetch_add(written / outChans, std::memory_order_relaxed);

        if (written < totalSamples) {
            outWorker->overrunCount.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

} // namespace maxxdsp::routing
