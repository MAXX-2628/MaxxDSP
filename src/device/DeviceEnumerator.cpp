#include "DeviceEnumerator.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <iostream>

using Microsoft::WRL::ComPtr;

namespace maxxdsp::device {

struct DeviceEnumerator::Impl {
    bool comInitialized = false;

    Impl() {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        comInitialized = SUCCEEDED(hr);
    }

    ~Impl() {
        if (comInitialized) {
            CoUninitialize();
        }
    }

    ComPtr<IMMDeviceEnumerator> getEnumerator() {
        ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT hr = CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            IID_PPV_ARGS(&enumerator)
        );
        if (FAILED(hr)) {
            return nullptr;
        }
        return enumerator;
    }

    AudioDeviceInfo extractDeviceInfo(IMMDevice* device, const std::wstring& defaultId) {
        AudioDeviceInfo info;
        if (!device) return info;

        LPWSTR deviceId = nullptr;
        if (SUCCEEDED(device->GetId(&deviceId)) && deviceId) {
            info.id = deviceId;
            CoTaskMemFree(deviceId);
        }

        info.isDefaultPlayback = (!defaultId.empty() && info.id == defaultId);

        DWORD state = 0;
        if (SUCCEEDED(device->GetState(&state))) {
            info.state = static_cast<EndpointState>(state);
        }

        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv))) {
                if (pv.vt == VT_LPWSTR && pv.pwszVal) {
                    info.friendlyName = pv.pwszVal;
                }
                PropVariantClear(&pv);
            }

            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_DeviceDesc, &pv))) {
                if (pv.vt == VT_LPWSTR && pv.pwszVal) {
                    info.description = pv.pwszVal;
                }
                PropVariantClear(&pv);
            }
        }

        // Query Mix Format
        ComPtr<IAudioClient> audioClient;
        if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &audioClient)) && audioClient) {
            WAVEFORMATEX* mixFormat = nullptr;
            if (SUCCEEDED(audioClient->GetMixFormat(&mixFormat)) && mixFormat) {
                info.sampleRate = mixFormat->nSamplesPerSec;
                info.channelCount = mixFormat->nChannels;
                info.bitDepth = mixFormat->wBitsPerSample;
                CoTaskMemFree(mixFormat);
            }
        }

        return info;
    }
};

DeviceEnumerator::DeviceEnumerator() : m_impl(std::make_unique<Impl>()) {}
DeviceEnumerator::~DeviceEnumerator() = default;

std::vector<AudioDeviceInfo> DeviceEnumerator::enumerateRenderDevices(EndpointState stateMask) {
    std::vector<AudioDeviceInfo> results;
    auto enumerator = m_impl->getEnumerator();
    if (!enumerator) return results;

    std::wstring defaultId;
    ComPtr<IMMDevice> defaultDevice;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &defaultDevice)) && defaultDevice) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(defaultDevice->GetId(&id)) && id) {
            defaultId = id;
            CoTaskMemFree(id);
        }
    }

    ComPtr<IMMDeviceCollection> collection;
    HRESULT hr = enumerator->EnumAudioEndpoints(eRender, static_cast<DWORD>(stateMask), &collection);
    if (FAILED(hr) || !collection) return results;

    UINT count = 0;
    collection->GetCount(&count);

    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> dev;
        if (SUCCEEDED(collection->Item(i, &dev)) && dev) {
            results.push_back(m_impl->extractDeviceInfo(dev.Get(), defaultId));
        }
    }

    return results;
}

AudioDeviceInfo DeviceEnumerator::getDefaultRenderDevice() {
    AudioDeviceInfo info;
    auto enumerator = m_impl->getEnumerator();
    if (!enumerator) return info;

    ComPtr<IMMDevice> defaultDevice;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &defaultDevice)) && defaultDevice) {
        LPWSTR id = nullptr;
        std::wstring defaultId;
        if (SUCCEEDED(defaultDevice->GetId(&id)) && id) {
            defaultId = id;
            CoTaskMemFree(id);
        }
        info = m_impl->extractDeviceInfo(defaultDevice.Get(), defaultId);
    }
    return info;
}

} // namespace maxxdsp::device
