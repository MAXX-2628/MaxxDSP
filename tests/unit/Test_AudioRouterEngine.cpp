#include "../framework/TestFramework.hpp"
#include "../../src/routing/AudioRouterEngine.hpp"
#include <thread>
#include <chrono>

using namespace maxxdsp::routing;

TEST(AudioRouterEngine, LifecycleAndMultiOutput) {
    AudioRouterEngine router;

    bool capOk = router.setCaptureSource();
    EXPECT_TRUE(capOk);

    bool outOk = router.addOutput(L"", "Primary");
    EXPECT_TRUE(outOk);

    router.enableBassManagement(true, 80.0f);
    router.enableLimiter(true, -0.1f);
    router.setOutputGain(0, 0.9f);
    router.setOutputMute(0, false);

    bool started = router.start();
    EXPECT_TRUE(started);
    EXPECT_TRUE(router.isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    auto stats = router.getOutputStats();
    EXPECT_EQ(stats.size(), 1ULL);
    EXPECT_EQ(stats[0].routeName, "Primary");
    EXPECT_TRUE(stats[0].sampleRate >= 44100);
    EXPECT_TRUE(stats[0].channelCount >= 2);
    EXPECT_NEAR(stats[0].gain, 0.9f, 1e-4f);
    EXPECT_FALSE(stats[0].isMuted);

    router.stop();
    EXPECT_FALSE(router.isRunning());
}
