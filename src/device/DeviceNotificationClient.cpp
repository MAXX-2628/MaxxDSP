#include "DeviceNotificationClient.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <mutex>
#include <iostream>

using Microsoft::WRL::ComPtr;

namespace maxxdsp::device {

class NotificationClientInternal : public IMMNotificationClient {
public:
    explicit NotificationClientInternal(DeviceChangeCallback callback)
        : m_callback(std::move(callback)) {}

    // IUnknown
    ULONG STDMETHODCALLTYPE AddRef() override {
        return InterlockedIncrement(&m_refCount);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = InterlockedDecrement(&m_refCount);
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppvObject = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    // IMMNotificationClient methods
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR pwstrDeviceId, DWORD /*dwNewState*/) override {
        notify(DeviceEvent::DeviceStateChanged, pwstrDeviceId);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR pwstrDeviceId) override {
        notify(DeviceEvent::DeviceAdded, pwstrDeviceId);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
        notify(DeviceEvent::DeviceRemoved, pwstrDeviceId);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole /*role*/, LPCWSTR pwstrDefaultDeviceId) override {
        if (flow == eRender && pwstrDefaultDeviceId) {
            notify(DeviceEvent::DefaultDeviceChanged, pwstrDefaultDeviceId);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR /*pwstrDeviceId*/, const PROPERTYKEY /*key*/) override {
        return S_OK;
    }

    void setCallback(DeviceChangeCallback callback) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_callback = std::move(callback);
    }

private:
    LONG m_refCount = 1;
    std::mutex m_mutex;
    DeviceChangeCallback m_callback;

    void notify(DeviceEvent event, LPCWSTR devId) {
        std::wstring idStr = devId ? devId : L"";
        DeviceChangeCallback cb;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            cb = m_callback;
        }
        if (cb) {
            cb(event, idStr);
        }
    }
};

struct DeviceNotificationClient::Impl {
    ComPtr<IMMDeviceEnumerator> enumerator;
    NotificationClientInternal* notificationClient = nullptr;
    bool registered = false;

    Impl() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            IID_PPV_ARGS(&enumerator)
        );
    }

    ~Impl() {
        unregister();
    }

    bool registerCallback(DeviceChangeCallback callback) {
        if (!enumerator) return false;
        unregister();

        notificationClient = new NotificationClientInternal(std::move(callback));
        HRESULT hr = enumerator->RegisterEndpointNotificationCallback(notificationClient);
        registered = SUCCEEDED(hr);

        if (!registered) {
            notificationClient->Release();
            notificationClient = nullptr;
        }

        return registered;
    }

    void unregister() {
        if (registered && enumerator && notificationClient) {
            enumerator->UnregisterEndpointNotificationCallback(notificationClient);
            notificationClient->Release();
            notificationClient = nullptr;
            registered = false;
        }
    }
};

DeviceNotificationClient::DeviceNotificationClient() : m_impl(std::make_unique<Impl>()) {}
DeviceNotificationClient::~DeviceNotificationClient() = default;

bool DeviceNotificationClient::registerCallback(DeviceChangeCallback callback) {
    return m_impl->registerCallback(std::move(callback));
}

void DeviceNotificationClient::unregisterCallback() {
    m_impl->unregister();
}

bool DeviceNotificationClient::isRegistered() const noexcept {
    return m_impl->registered;
}

} // namespace maxxdsp::device
