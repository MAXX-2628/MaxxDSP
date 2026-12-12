// maxxdsp_devinst: create / update / remove the root-enumerated MaxxDSP virtual audio device.
//
//   maxxdsp_devinst install <inf> <hardware-id>   (idempotent: exactly one device exists afterwards)
//   maxxdsp_devinst remove  <hardware-id>         (removes every device with that hardware id)
//
// Needed because "pnputil /add-device" exists only on Windows 11, and "pnputil /add-driver /install" never
// creates a device node. Prints "OK ..." and exits 0, or "FAIL ..." and exits 1. Needs administrator rights.

#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <cwchar>
#include <string>
#include <vector>

namespace {

const GUID kMediaClass = {0x4d36e96c, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

int fail(const wchar_t* what) {
    std::wprintf(L"FAIL %ls (error 0x%08lX)\n", what, GetLastError());
    return 1;
}

bool equalNoCase(const wchar_t* a, const wchar_t* b) { return _wcsicmp(a, b) == 0; }

// True when the device's REG_MULTI_SZ hardware id list contains hwid.
bool hasHardwareId(HDEVINFO set, SP_DEVINFO_DATA& dev, const wchar_t* hwid) {
    DWORD size = 0;
    SetupDiGetDeviceRegistryPropertyW(set, &dev, SPDRP_HARDWAREID, nullptr, nullptr, 0, &size);
    if (size == 0) return false;
    std::vector<wchar_t> buf(size / sizeof(wchar_t) + 2, L'\0');
    if (!SetupDiGetDeviceRegistryPropertyW(set, &dev, SPDRP_HARDWAREID, nullptr, reinterpret_cast<PBYTE>(buf.data()),
                                           size, nullptr))
        return false;
    for (const wchar_t* p = buf.data(); *p; p += std::wcslen(p) + 1)
        if (equalNoCase(p, hwid)) return true;
    return false;
}

// Calls fn(set, dev) for every root-enumerated device of any class (present or not) carrying hwid; returns how
// many matched. Any class, because a node whose driver install failed loses its class but still owns the id.
template <typename Fn>
int forEachDevice(const wchar_t* hwid, Fn fn) {
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, L"ROOT", nullptr, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) return -1;
    int matched = 0;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        if (!hasHardwareId(set, dev, hwid)) continue;
        ++matched;
        fn(set, dev);
    }
    SetupDiDestroyDeviceInfoList(set);
    return matched;
}

bool removeDevice(HDEVINFO set, SP_DEVINFO_DATA& dev) {
    return SetupDiCallClassInstaller(DIF_REMOVE, set, &dev) != FALSE;
}

bool createNode(const wchar_t* hwid) {
    HDEVINFO set = SetupDiCreateDeviceInfoList(&kMediaClass, nullptr);
    if (set == INVALID_HANDLE_VALUE) return false;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    bool ok = SetupDiCreateDeviceInfoW(set, L"MEDIA", &kMediaClass, nullptr, nullptr, DICD_GENERATE_ID, &dev) != FALSE;
    if (ok) {
        std::wstring multi(hwid);
        multi.push_back(L'\0');
        multi.push_back(L'\0'); // REG_MULTI_SZ ends with an extra terminator
        ok = SetupDiSetDeviceRegistryPropertyW(set, &dev, SPDRP_HARDWAREID, reinterpret_cast<const BYTE*>(multi.c_str()),
                                               static_cast<DWORD>(multi.size() * sizeof(wchar_t))) != FALSE;
    }
    if (ok) ok = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &dev) != FALSE;
    const DWORD err = GetLastError();
    SetupDiDestroyDeviceInfoList(set);
    SetLastError(err);
    return ok;
}

int install(const wchar_t* infArg, const wchar_t* hwid) {
    wchar_t inf[MAX_PATH * 2];
    if (!GetFullPathNameW(infArg, static_cast<DWORD>(sizeof(inf) / sizeof(inf[0])), inf, nullptr)) return fail(L"bad INF path");
    if (GetFileAttributesW(inf) == INVALID_FILE_ATTRIBUTES) return fail(L"INF not found");

    const int existing = forEachDevice(hwid, [](HDEVINFO, SP_DEVINFO_DATA&) {});
    if (existing < 0) return fail(L"could not enumerate devices");
    bool created = false;
    if (existing == 0) {
        if (!createNode(hwid)) return fail(L"could not create the device node (administrator rights?)");
        created = true;
    }

    BOOL reboot = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, hwid, inf, INSTALLFLAG_FORCE, &reboot)) {
        const DWORD err = GetLastError();
        if (created) forEachDevice(hwid, removeDevice); // never leave an empty device behind
        SetLastError(err);
        return fail(L"driver install failed (unsigned driver or test-signing off?)");
    }
    std::wprintf(L"OK installed %ls%ls\n", hwid, reboot ? L" (reboot recommended)" : L"");
    return 0;
}

int removeAll(const wchar_t* hwid) {
    bool failed = false;
    const int n = forEachDevice(hwid, [&](HDEVINFO set, SP_DEVINFO_DATA& dev) {
        if (!removeDevice(set, dev)) failed = true;
    });
    if (n < 0 || failed) return fail(L"could not remove the device");
    std::wprintf(L"OK removed %d device(s)\n", n);
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 4 && equalNoCase(argv[1], L"install")) return install(argv[2], argv[3]);
    if (argc == 3 && equalNoCase(argv[1], L"remove")) return removeAll(argv[2]);
    std::wprintf(L"usage: maxxdsp_devinst install <inf> <hardware-id> | remove <hardware-id>\n");
    return 1;
}
