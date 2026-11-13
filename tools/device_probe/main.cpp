#include "../../src/device/DeviceEnumerator.hpp"
#include <iostream>
#include <iomanip>

int main() {
    std::wcout << L"============================================================\n";
    std::wcout << L"            MaxxDSP Windows Audio Endpoint Probe            \n";
    std::wcout << L"============================================================\n\n";

    maxxdsp::device::DeviceEnumerator enumerator;
    auto devices = enumerator.enumerateRenderDevices(maxxdsp::device::EndpointState::All);

    std::wcout << L"Found " << devices.size() << L" total render endpoints (Active/Unplugged/Disabled):\n\n";

    for (size_t i = 0; i < devices.size(); ++i) {
        const auto& dev = devices[i];
        std::wcout << L"[" << (i + 1) << L"] " << dev.friendlyName;
        if (dev.isDefaultPlayback) {
            std::wcout << L"  *** [DEFAULT PLAYBACK DEVICE] ***";
        }
        std::wcout << L" (State: ";
        switch (dev.state) {
            case maxxdsp::device::EndpointState::Active: std::wcout << L"ACTIVE"; break;
            case maxxdsp::device::EndpointState::Disabled: std::wcout << L"DISABLED"; break;
            case maxxdsp::device::EndpointState::NotPresent: std::wcout << L"NOT PRESENT"; break;
            case maxxdsp::device::EndpointState::Unplugged: std::wcout << L"UNPLUGGED"; break;
            default: std::wcout << L"UNKNOWN"; break;
        }
        std::wcout << L")\n";
        std::wcout << L"    ID         : " << dev.id << L"\n";
        std::wcout << L"    Sample Rate: " << dev.sampleRate << L" Hz\n";
        std::wcout << L"    Channels   : " << dev.channelCount << L"\n";
        std::wcout << L"    Bit Depth  : " << dev.bitDepth << L"-bit\n\n";
    }

    return 0;
}
