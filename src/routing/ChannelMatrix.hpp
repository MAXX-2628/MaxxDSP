#pragma once

#include <vector>
#include <cstdint>
#include <algorithm>
#include <span>
#include <cmath>

namespace maxxdsp::routing {

class ChannelMatrix {
public:
    ChannelMatrix() = default;

    ChannelMatrix(uint32_t numInputs, uint32_t numOutputs) {
        resize(numInputs, numOutputs);
    }

    void resize(uint32_t numInputs, uint32_t numOutputs) {
        m_numInputs = numInputs;
        m_numOutputs = numOutputs;
        m_gains.assign(numInputs * numOutputs, 0.0f);
    }

    [[nodiscard]] constexpr uint32_t inputCount() const noexcept { return m_numInputs; }
    [[nodiscard]] constexpr uint32_t outputCount() const noexcept { return m_numOutputs; }

    void setGain(uint32_t inChannel, uint32_t outChannel, float gain) noexcept {
        if (inChannel < m_numInputs && outChannel < m_numOutputs) {
            m_gains[outChannel * m_numInputs + inChannel] = gain;
        }
    }

    [[nodiscard]] float getGain(uint32_t inChannel, uint32_t outChannel) const noexcept {
        if (inChannel < m_numInputs && outChannel < m_numOutputs) {
            return m_gains[outChannel * m_numInputs + inChannel];
        }
        return 0.0f;
    }

    void setIdentity() noexcept {
        std::fill(m_gains.begin(), m_gains.end(), 0.0f);
        const uint32_t diag = std::min(m_numInputs, m_numOutputs);
        for (uint32_t i = 0; i < diag; ++i) {
            setGain(i, i, 1.0f);
        }
    }

    // Configure standard stereo-to-mono downmix: Out0 = 0.5 * In0 + 0.5 * In1
    void setStereoToMono() noexcept {
        resize(2, 1);
        setGain(0, 0, 0.5f);
        setGain(1, 0, 0.5f);
    }

    // Configure stereo to 2.1 mapping:
    // Out 0 (FL) = In 0 (FL)
    // Out 1 (FR) = In 1 (FR)
    // Out 2 (LFE) = 0.5 * In 0 + 0.5 * In 1
    void setStereoTo2Point1() noexcept {
        resize(2, 3);
        setGain(0, 0, 1.0f);
        setGain(1, 1, 1.0f);
        setGain(0, 2, 0.5f);
        setGain(1, 2, 0.5f);
    }

    // Process a block: input planar buffers -> output planar buffers
    // Real-time safe: no memory allocation
    void processBlock(const float* const* inputs, float* const* outputs, uint32_t frameCount) const noexcept {
        for (uint32_t out = 0; out < m_numOutputs; ++out) {
            float* outBuf = outputs[out];
            if (!outBuf) continue;

            // Zero out destination channel first
            std::fill_n(outBuf, frameCount, 0.0f);

            for (uint32_t in = 0; in < m_numInputs; ++in) {
                const float gain = getGain(in, out);
                if (std::abs(gain) < 1.0e-6f) continue;

                const float* inBuf = inputs[in];
                if (!inBuf) continue;

                for (uint32_t f = 0; f < frameCount; ++f) {
                    outBuf[f] += inBuf[f] * gain;
                }
            }
        }
    }

private:
    uint32_t m_numInputs = 0;
    uint32_t m_numOutputs = 0;
    std::vector<float> m_gains; // Row-major: [outChannel * m_numInputs + inChannel]
};

} // namespace maxxdsp::routing
