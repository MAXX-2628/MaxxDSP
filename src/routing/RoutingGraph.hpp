#pragma once

#include "ChannelMatrix.hpp"
#include "MixBus.hpp"
#include "../dsp/Crossover.hpp"
#include "../dsp/Limiter.hpp"
#include "../audio_core/AudioBuffer.hpp"
#include <memory>
#include <atomic>

namespace maxxdsp::routing {

class AudioProcessingPipeline {
public:
    AudioProcessingPipeline(float sampleRate, uint32_t numInputs, uint32_t numOutputs)
        : m_sampleRate(sampleRate), m_numInputs(numInputs), m_numOutputs(numOutputs) {
        m_matrix.resize(numInputs, numOutputs);
        m_matrix.setIdentity();

        m_crossover.configure(sampleRate, 80.0f); // Default 80 Hz subwoofer crossover
        m_limiter.configure(sampleRate, -0.1f);
    }

    void setMatrixGain(uint32_t in, uint32_t out, float gain) noexcept {
        m_matrix.setGain(in, out, gain);
    }

    void enableBassManagement(bool enable, float crossoverFreq = 80.0f) {
        m_bassManagementEnabled = enable;
        if (enable) {
            m_crossover.configure(m_sampleRate, crossoverFreq);
        }
    }

    void enableLimiter(bool enable, float thresholdDb = -0.1f) {
        m_limiterEnabled = enable;
        if (enable) {
            m_limiter.configure(m_sampleRate, thresholdDb);
        }
    }

    // Process planar inputs to planar outputs
    void process(const float* const* inputs, float* const* outputs, uint32_t frameCount) noexcept {
        // Step 1: Matrix routing
        m_matrix.processBlock(inputs, outputs, frameCount);

        // Step 2: Bass management (if stereo input -> 2.1 output)
        if (m_bassManagementEnabled && m_numInputs >= 2 && m_numOutputs >= 3) {
            float* fl = outputs[0];
            float* fr = outputs[1];
            float* lfe = outputs[2];

            if (fl && fr && lfe) {
                for (uint32_t f = 0; f < frameCount; ++f) {
                    float lowL = 0.0f, highL = 0.0f;
                    float lowR = 0.0f, highR = 0.0f;

                    m_crossover.processSample(fl[f], lowL, highL);
                    m_crossover.processSample(fr[f], lowR, highR);

                    // Highs stay with satellites
                    fl[f] = highL;
                    fr[f] = highR;
                    // Lows sum into LFE channel
                    lfe[f] = (lowL + lowR) * 0.5f;
                }
            }
        }

        // Step 3: Limiter on all active output channels
        if (m_limiterEnabled) {
            for (uint32_t out = 0; out < m_numOutputs; ++out) {
                if (outputs[out]) {
                    m_limiter.processBlock(outputs[out], frameCount);
                }
            }
        }
    }

private:
    float m_sampleRate;
    uint32_t m_numInputs;
    uint32_t m_numOutputs;
    ChannelMatrix m_matrix;
    dsp::LinkwitzRileyCrossover m_crossover;
    dsp::PeakLimiter m_limiter;
    bool m_bassManagementEnabled = false;
    bool m_limiterEnabled = true;
};

} // namespace maxxdsp::routing
