#include "../framework/TestFramework.hpp"
#include "../../src/device/DeviceEnumerator.hpp"

using namespace maxxdsp::device;

TEST(DeviceEnumerator, EnumerateActiveDevices) {
    DeviceEnumerator enumerator;
    auto devices = enumerator.enumerateRenderDevices(EndpointState::Active);

    // Active render devices should be present on any standard Windows audio system
    EXPECT_TRUE(!devices.empty());

    bool foundDefault = false;
    for (const auto& dev : devices) {
        EXPECT_TRUE(!dev.id.empty());
        EXPECT_TRUE(!dev.friendlyName.empty());
        if (dev.isDefaultPlayback) {
            foundDefault = true;
        }
    }
    EXPECT_TRUE(foundDefault);
}

TEST(DeviceEnumerator, GetDefaultDevice) {
    DeviceEnumerator enumerator;
    auto def = enumerator.getDefaultRenderDevice();
    EXPECT_TRUE(!def.id.empty());
    EXPECT_TRUE(!def.friendlyName.empty());
    EXPECT_TRUE(def.isDefaultPlayback);
    EXPECT_TRUE(def.sampleRate > 0);
    EXPECT_TRUE(def.channelCount > 0);
}
