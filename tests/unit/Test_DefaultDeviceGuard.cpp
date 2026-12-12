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

TEST(DefaultDeviceGuard, NoSavedIdAndNoFallbackKeepsCurrent) {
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

// Windows itself makes a newly installed virtual device the default; with nothing saved, the router must not
// remember the virtual device as "the user's own default" (closing it would leave Windows on a silent device).
TEST(DefaultDeviceGuard, VirtualDefaultWithNothingSavedFallsBackToAPhysicalDevice) {
    EXPECT_TRUE(chooseOriginalDefault(L"V", L"V", L"", L"P") == L"P");
    EXPECT_TRUE(chooseOriginalDefault(L"V", L"V", L"A", L"P") == L"A"); // a saved id still wins
    EXPECT_TRUE(chooseOriginalDefault(L"A", L"V", L"", L"P") == L"A");  // a real default is kept
}

// A restore that Windows refused must keep the saved id so the next run can try again.
TEST(DefaultDeviceGuard, FailedRestoreKeepsTheSavedFile) {
    const auto dir = std::filesystem::temp_directory_path() / "maxxdsp_guard_test3";
    std::filesystem::remove_all(dir);
    const auto f = dir / "default_device.txt";
    saveOriginalDefault(f, L"A");

    EXPECT_FALSE(restoreOriginalDefault(f, L"A", [](const std::wstring&) { return false; }));
    EXPECT_TRUE(loadOriginalDefault(f) == L"A");

    std::wstring seen;
    EXPECT_TRUE(restoreOriginalDefault(f, L"A", [&](const std::wstring& id) { seen = id; return true; }));
    EXPECT_TRUE(seen == L"A");
    EXPECT_FALSE(std::filesystem::exists(f));

    EXPECT_TRUE(restoreOriginalDefault(f, L"", [](const std::wstring&) { return false; })); // nothing to restore
    std::filesystem::remove_all(dir);
}
