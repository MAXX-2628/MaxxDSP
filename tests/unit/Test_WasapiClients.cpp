#include "../framework/TestFramework.hpp"
#include "../../src/device/WasapiPlaybackClient.hpp"
#include "../../src/device/WasapiCaptureClient.hpp"
#include <thread>
#include <chrono>

using namespace maxxdsp::device;

TEST(WasapiPlaybackClient, InitializeAndStreamLifecycle) {
    WasapiPlaybackClient player;
    bool initOk = player.initialize();
    EXPECT_TRUE(initOk);

    EXPECT_TRUE(player.sampleRate() >= 44100);
    EXPECT_TRUE(player.channelCount() >= 2);
    EXPECT_TRUE(player.bufferFrameCount() > 0);
    EXPECT_FALSE(player.isRunning());

    // Stream silence for 100ms
    bool started = player.start();
    EXPECT_TRUE(started);
    EXPECT_TRUE(player.isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    player.stop();
    EXPECT_FALSE(player.isRunning());
    EXPECT_EQ(player.underrunCount(), 0ULL);
}

TEST(WasapiCaptureClient, InitializeLoopbackLifecycle) {
    WasapiCaptureClient capture;
    bool initOk = capture.initializeLoopback();
    EXPECT_TRUE(initOk);

    EXPECT_TRUE(capture.sampleRate() >= 44100);
    EXPECT_TRUE(capture.channelCount() >= 2);
    EXPECT_FALSE(capture.isRunning());

    bool started = capture.start();
    EXPECT_TRUE(started);
    EXPECT_TRUE(capture.isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    capture.stop();
    EXPECT_FALSE(capture.isRunning());
}

TEST(WasapiCaptureClient, MicrophoneWithBogusDeviceFailsCleanly) {
    WasapiCaptureClient mic;
    EXPECT_FALSE(mic.initializeMicrophone(L"{0.0.1.00000000}.{no-such-microphone}"));
    EXPECT_FALSE(mic.isRunning());
}

TEST(WasapiPlaybackClient, ReportedLatencyIsZeroBeforeInitialize) {
    WasapiPlaybackClient player;
    EXPECT_NEAR(player.reportedLatencyMs(), 0.0, 1e-9);
}
