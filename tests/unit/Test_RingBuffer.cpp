#include "../framework/TestFramework.hpp"
#include "../../src/audio_core/RingBuffer.hpp"
#include <thread>
#include <vector>

using namespace maxxdsp::audio;

TEST(RingBuffer, CapacityPowerOfTwo) {
    SpscRingBuffer<float> rb(100);
    EXPECT_EQ(rb.capacity(), 128ULL);
    EXPECT_EQ(rb.availableToRead(), 0ULL);
    EXPECT_EQ(rb.availableToWrite(), 128ULL);
}

TEST(RingBuffer, BasicWriteAndRead) {
    SpscRingBuffer<float> rb(64);
    std::vector<float> input = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    size_t written = rb.write(input.data(), input.size());
    EXPECT_EQ(written, 5ULL);
    EXPECT_EQ(rb.availableToRead(), 5ULL);

    std::vector<float> output(5, 0.0f);
    size_t readCount = rb.read(output.data(), 5);
    EXPECT_EQ(readCount, 5ULL);
    EXPECT_EQ(rb.availableToRead(), 0ULL);

    for (size_t i = 0; i < input.size(); ++i) {
        EXPECT_EQ(output[i], input[i]);
    }
}

TEST(RingBuffer, ConcurrencyStressSPSC) {
    constexpr size_t totalItems = 100000;
    SpscRingBuffer<uint32_t> rb(2048);

    std::thread producer([&]() {
        uint32_t item = 1;
        while (item <= totalItems) {
            uint32_t chunk[32];
            size_t chunkSize = 0;
            while (chunkSize < 32 && item <= totalItems) {
                chunk[chunkSize++] = item++;
            }
            size_t written = 0;
            while (written < chunkSize) {
                written += rb.write(chunk + written, chunkSize - written);
            }
        }
    });

    std::vector<uint32_t> received;
    received.reserve(totalItems);

    std::thread consumer([&]() {
        while (received.size() < totalItems) {
            uint32_t chunk[64];
            size_t readCount = rb.read(chunk, 64);
            for (size_t i = 0; i < readCount; ++i) {
                received.push_back(chunk[i]);
            }
        }
    });

    producer.join();
    consumer.join();

    EXPECT_EQ(received.size(), totalItems);
    for (size_t i = 0; i < totalItems; ++i) {
        if (received[i] != static_cast<uint32_t>(i + 1)) {
            EXPECT_EQ(received[i], static_cast<uint32_t>(i + 1));
            break;
        }
    }
}
