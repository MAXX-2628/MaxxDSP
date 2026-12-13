#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/IngestDevice.hpp"

using namespace maxxdsp::tools;

TEST(IngestDevice, FindsDriverByName) {
    EXPECT_EQ(findIngestIndex({L"Speakers (Realtek(R) Audio)", L"MaxxDSP Audio Device"}), static_cast<size_t>(1));
}

TEST(IngestDevice, DriverBeatsSteamEvenWhenLater) {
    EXPECT_EQ(findIngestIndex({L"Steam Streaming Speakers", L"MaxxDSP Audio Device"}), static_cast<size_t>(1));
}

TEST(IngestDevice, SteamIsTheFallback) {
    EXPECT_EQ(findIngestIndex({L"Speakers", L"Steam Streaming Speakers"}), static_cast<size_t>(1));
}

TEST(IngestDevice, NoneGivesNpos) {
    EXPECT_EQ(findIngestIndex({L"Speakers", L"Headphones"}), SIZE_MAX);
    EXPECT_EQ(findIngestIndex({}), SIZE_MAX);
}

TEST(IngestDevice, MatchIsCaseInsensitive) {
    EXPECT_EQ(findIngestIndex({L"maxxdsp audio device"}), static_cast<size_t>(0));
    EXPECT_TRUE(isDriverName(L"MAXXDSP AUDIO DEVICE (2)"));
    EXPECT_FALSE(isDriverName(L"Steam Streaming Speakers"));
}

// With no virtual device the router captures the Windows default device. Playing back into that same device
// re-captures its own output: a growing low-frequency rumble.
TEST(IngestDevice, OutputOnTheCapturedDefaultDeviceFeedsBack) {
    EXPECT_TRUE(wouldFeedBack(false, L"realtek", L"realtek", L"realtek"));
    EXPECT_TRUE(wouldFeedBack(false, L"realtek", L"usb", L"realtek"));
    EXPECT_TRUE(wouldFeedBack(false, L"realtek", L"realtek", L"usb"));
}

TEST(IngestDevice, OutputsAwayFromTheCapturedDeviceAreSafe) {
    EXPECT_FALSE(wouldFeedBack(false, L"realtek", L"usb", L"hdmi"));
}

TEST(IngestDevice, ADedicatedIngestDeviceNeverFeedsBack) {
    EXPECT_FALSE(wouldFeedBack(true, L"realtek", L"realtek", L"realtek"));
}

TEST(IngestDevice, NoKnownDefaultIsNotAFeedbackLoop) {
    EXPECT_FALSE(wouldFeedBack(false, L"", L"realtek", L"realtek"));
}
