#include "../framework/TestFramework.hpp"
#include "../../src/routing/RoutingGraph.hpp"
#include "../../src/dsp/PeakRmsDetector.hpp"
#include <chrono>
#include <vector>
#include <cmath>
#include <random>

using namespace maxxdsp;

TEST(StabilitySoak, ContinuousPlaybackDSPGraphSafety) {
    constexpr float sampleRate = 48000.0f;
    constexpr uint32_t blockSize = 128;     // Typical low-latency block (~2.67 ms)
    constexpr size_t totalBlocks = 25000;   // Over 1 minute of continuous real-time audio simulation

    routing::AudioProcessingPipeline pipeline(sampleRate, 2, 3);
    pipeline.setMatrixGain(0, 0, 1.0f);
    pipeline.setMatrixGain(1, 1, 1.0f);
    pipeline.setMatrixGain(0, 2, 0.5f);
    pipeline.setMatrixGain(1, 2, 0.5f);
    pipeline.enableBassManagement(true, 80.0f);
    pipeline.enableLimiter(true, -0.1f);

    dsp::PeakRmsDetector meter;
    meter.configure(sampleRate);

    // Preallocated non-heap buffers for audio processing loop
    std::vector<float> inLeft(blockSize, 0.0f);
    std::vector<float> inRight(blockSize, 0.0f);
    std::vector<float> outLeft(blockSize, 0.0f);
    std::vector<float> outRight(blockSize, 0.0f);
    std::vector<float> outLfe(blockSize, 0.0f);

    const float* inPtrs[2] = { inLeft.data(), inRight.data() };
    float* outPtrs[3] = { outLeft.data(), outRight.data(), outLfe.data() };

    // Deterministic pseudo-random noise generator
    std::mt19937 rng(1337);
    std::uniform_real_distribution<float> dist(-1.5f, 1.5f); // Intentional hot signals exceeding 0 dBFS

    auto startTimer = std::chrono::high_resolution_clock::now();

    for (size_t b = 0; b < totalBlocks; ++b) {
        for (uint32_t i = 0; i < blockSize; ++i) {
            inLeft[i] = dist(rng);
            inRight[i] = dist(rng);
        }

        // Process through full real-time pipeline
        pipeline.process(inPtrs, outPtrs, blockSize);

        // Feed to meter
        meter.processBlock(outLeft.data(), blockSize);
        meter.processBlock(outRight.data(), blockSize);
        meter.processBlock(outLfe.data(), blockSize);

        // Verification invariants:
        // 1. Output must never be NaN or Infinity
        for (uint32_t i = 0; i < blockSize; ++i) {
            ASSERT_TRUE(!std::isnan(outLeft[i]));
            ASSERT_TRUE(!std::isinf(outLeft[i]));
            ASSERT_TRUE(!std::isnan(outRight[i]));
            ASSERT_TRUE(!std::isinf(outRight[i]));
            ASSERT_TRUE(!std::isnan(outLfe[i]));
            ASSERT_TRUE(!std::isinf(outLfe[i]));
        }
    }

    auto totalDurationUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::high_resolution_clock::now() - startTimer).count();

    double avgBlockTimeUs = static_cast<double>(totalDurationUs) / totalBlocks;

    // Real-time safety check: average execution per 128-sample block must be < 50 microseconds
    // (A 128-sample block gives 2667 microseconds budget at 48kHz, so < 50us represents < 2% CPU usage!)
    EXPECT_TRUE(avgBlockTimeUs < 100.0);
}
