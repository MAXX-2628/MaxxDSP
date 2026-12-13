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

namespace {
struct Ep { std::wstring id, friendlyName; };
std::vector<std::wstring> ids(const std::vector<Ep>& v) { std::vector<std::wstring> r; for (auto& e : v) r.push_back(e.id); return r; }
}

TEST(IngestDevice, MergeShowsANewlyPluggedDevice) {
    const std::vector<Ep> old{{L"a", L"Speakers"}}, fresh{{L"a", L"Speakers"}, {L"b", L"USB DAC"}};
    EXPECT_TRUE(ids(mergeDevices(fresh, old, {L"a"})) == (std::vector<std::wstring>{L"a", L"b"}));
}

TEST(IngestDevice, MergeKeepsAnUnpluggedDeviceThatIsInUse) {
    const std::vector<Ep> old{{L"a", L"Speakers"}, {L"b", L"USB DAC"}}, fresh{{L"a", L"Speakers"}};
    EXPECT_TRUE(ids(mergeDevices(fresh, old, {L"a", L"b"})) == (std::vector<std::wstring>{L"a", L"b"}));
}

TEST(IngestDevice, MergeDropsAnUnpluggedDeviceThatIsNotInUse) {
    const std::vector<Ep> old{{L"a", L"Speakers"}, {L"b", L"USB DAC"}}, fresh{{L"a", L"Speakers"}};
    EXPECT_TRUE(ids(mergeDevices(fresh, old, {L"a", L""})) == (std::vector<std::wstring>{L"a"}));
}

TEST(IngestDevice, PhysicalOutputsExcludeTheIngestDeviceAndSteamMic) {
    EXPECT_TRUE(isPhysicalOutput(L"a", L"Speakers", L"ingest"));
    EXPECT_FALSE(isPhysicalOutput(L"ingest", L"MaxxDSP Audio Device", L"ingest"));
    EXPECT_FALSE(isPhysicalOutput(L"m", L"Steam Streaming Microphone", L""));
    EXPECT_TRUE(isPhysicalOutput(L"a", L"Speakers", L""));
}
