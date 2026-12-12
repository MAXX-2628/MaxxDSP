#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/DefaultDeviceGuard.hpp"

#include <filesystem>
#include <fstream>

using namespace maxxdsp::tools;

TEST(DefaultDeviceGuard, KeepsCurrentDefaultNormally) {
    EXPECT_TRUE(chooseOriginalDefault(L"A", L"V", L"") == L"A");
    EXPECT_TRUE(chooseOriginalDefault(L"A", L"V", L"stale") == L"A");
}

TEST(DefaultDeviceGuard, RecoversFromCrashLeftover) {
    EXPECT_TRUE(chooseOriginalDefault(L"V", L"V", L"A") == L"A");
}

TEST(DefaultDeviceGuard, NoSavedIdKeepsCurrent) {
    EXPECT_TRUE(chooseOriginalDefault(L"V", L"V", L"") == L"V");
    EXPECT_TRUE(chooseOriginalDefault(L"A", L"", L"B") == L"A"); // no driver present at all
}

TEST(DefaultDeviceGuard, FileRoundTrip) {
    const auto dir = std::filesystem::temp_directory_path() / "maxxdsp_guard_test";
    std::filesystem::remove_all(dir);
    const auto f = dir / "sub" / "default_device.txt";
    saveOriginalDefault(f, L"{0.0.0.00000000}.{abc-123}");
    EXPECT_TRUE(loadOriginalDefault(f) == L"{0.0.0.00000000}.{abc-123}");
    clearOriginalDefault(f);
    EXPECT_FALSE(std::filesystem::exists(f));
    EXPECT_TRUE(loadOriginalDefault(f).empty());
    std::filesystem::remove_all(dir);
}

TEST(DefaultDeviceGuard, MissingOrEmptyFileGivesEmpty) {
    const auto dir = std::filesystem::temp_directory_path() / "maxxdsp_guard_test2";
    std::filesystem::create_directories(dir);
    EXPECT_TRUE(loadOriginalDefault(dir / "nope.txt").empty());
    { std::ofstream(dir / "empty.txt"); }
    EXPECT_TRUE(loadOriginalDefault(dir / "empty.txt").empty());
    clearOriginalDefault(dir / "nope.txt"); // must not throw
    std::filesystem::remove_all(dir);
}
