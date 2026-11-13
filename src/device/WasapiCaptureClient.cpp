#include "WasapiCaptureClient.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <wrl/client.h>
#include <atomic>
#include <thread>
#include <vector>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace maxxdsp::device {

struct WasapiCaptureClient::Impl {
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> audioClient;
    ComPtr<IAudioCaptureClient> captureClient;

    WAVEFORMATEX* mixFormat = nullptr;
    bool isFloat = true;
    uint32_t sampleRate = 48000;
    uint32_t channels = 2;

    HANDLE bufferReadyEvent = nullptr;
    HANDLE stopEvent = nullptr;
    std::thread captureThread;
    std::atomic<bool> running{false};
    std::atomic<uint64_t> totalFramesCaptured{0};

    AudioCaptureCallback captureCallback;
    std::vector<float> stagingFloatBuffer;

    ~Impl() {
        stop();
        if (mixFormat) {
            CoTaskMemFree(mixFormat);
            mixFormat = nullptr;
        }
        if (bufferReadyEvent) {
            CloseHandle(bufferReadyEvent);
            bufferReadyEvent = nullptr;
        }
        if (stopEvent) {
            CloseHandle(stopEvent);
            stopEvent = nullptr;
        }
    }

    bool initializeLoopback(const std::wstring& deviceId) {
        stop();

        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        (void)hr;

        ComPtr<IMMDeviceEnumerator> enumerator;
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (FAILED(hr) || !enumerator) return false;

        if (deviceId.empty()) {
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        } else {
            hr = enumerator->GetDevice(deviceId.c_str(), &device);
        }
        if (FAILED(hr) || !device) return false;

        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &audioClient);
        if (FAILED(hr) || !audioClient) return false;

        if (mixFormat) {
            CoTaskMemFree(mixFormat);
            mixFormat = nullptr;
        }

        hr = audioClient->GetMixFormat(&mixFormat);
        if (FAILED(hr) || !mixFormat) return false;

        sampleRate = mixFormat->nSamplesPerSec;
        channels = mixFormat->nChannels;

        if (mixFormat->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
            isFloat = true;
        } else if (mixFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            auto* pEx = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mixFormat);
            isFloat = (pEx->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
        } else {
            isFloat = false;
        }

        // Loopback mode requires AUDCLNT_STREAMFLAGS_LOOPBACK
        hr = audioClient->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
            100000, // 10ms
            0,
            mixFormat,
            nullptr
        );
        if (FAILED(hr)) return false;

        if (!bufferReadyEvent) {
            bufferReadyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        }
        if (!stopEvent) {
            stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        }

        hr = audioClient->SetEventHandle(bufferReadyEvent);
        if (FAILED(hr)) return false;

        hr = audioClient->GetService(__uuidof(IAudioCaptureClient), &captureClient);
        if (FAILED(hr) || !captureClient) return false;

        return true;
    }

    bool start() {
        if (running.load()) return true;
        if (!audioClient || !captureClient || !bufferReadyEvent) return false;

        ResetEvent(stopEvent);

        HRESULT hr = audioClient->Start();
        if (FAILED(hr)) return false;

        running.store(true);
        captureThread = std::thread([this]() { captureThreadWorker(); });
        return true;
    }

    void stop() {
        if (!running.load()) return;

        running.store(false);
        if (stopEvent) {
            SetEvent(stopEvent);
        }

        if (captureThread.joinable()) {
            captureThread.join();
        }

        if (audioClient) {
            audioClient->Stop();
            audioClient->Reset();
        }
    }

    void captureThreadWorker() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);

        DWORD taskIndex = 0;
        HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

        HANDLE waitHandles[2] = { stopEvent, bufferReadyEvent };

        while (running.load(std::memory_order_relaxed)) {
            DWORD waitResult = WaitForMultipleObjects(2, waitHandles, FALSE, 50);

            if (waitResult == WAIT_OBJECT_0) {
                break;
            }

            // Drain all available capture packets
            UINT32 nextPacketSize = 0;
            HRESULT hr = captureClient->GetNextPacketSize(&nextPacketSize);

            while (SUCCEEDED(hr) && nextPacketSize > 0) {
                BYTE* pData = nullptr;
                UINT32 numFramesRead = 0;
                DWORD flags = 0;

                hr = captureClient->GetBuffer(&pData, &numFramesRead, &flags, nullptr, nullptr);
                if (FAILED(hr) || !pData) break;

                const uint32_t totalSamples = numFramesRead * channels;
                if (stagingFloatBuffer.size() < totalSamples) {
                    stagingFloatBuffer.resize(totalSamples);
                }

                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                    std::fill_n(stagingFloatBuffer.data(), totalSamples, 0.0f);
                } else if (isFloat) {
                    const float* src = reinterpret_cast<const float*>(pData);
                    std::copy_n(src, totalSamples, stagingFloatBuffer.data());
                } else if (mixFormat->wBitsPerSample == 16) {
                    const int16_t* src = reinterpret_cast<const int16_t*>(pData);
                    for (uint32_t s = 0; s < totalSamples; ++s) {
                        stagingFloatBuffer[s] = static_cast<float>(src[s]) / 32768.0f;
                    }
                } else {
                    std::fill_n(stagingFloatBuffer.data(), totalSamples, 0.0f);
                }

                if (captureCallback) {
                    captureCallback(stagingFloatBuffer.data(), numFramesRead, channels);
                }

                totalFramesCaptured.fetch_add(numFramesRead, std::memory_order_relaxed);

                captureClient->ReleaseBuffer(numFramesRead);
                hr = captureClient->GetNextPacketSize(&nextPacketSize);
            }
        }

        if (mmcssHandle) {
            AvRevertMmThreadCharacteristics(mmcssHandle);
        }

        CoUninitialize();
    }
};

WasapiCaptureClient::WasapiCaptureClient() : m_impl(std::make_unique<Impl>()) {}
WasapiCaptureClient::~WasapiCaptureClient() = default;

bool WasapiCaptureClient::initializeLoopback(const std::wstring& deviceId) {
    return m_impl->initializeLoopback(deviceId);
}

void WasapiCaptureClient::setCaptureCallback(AudioCaptureCallback callback) noexcept {
    m_impl->captureCallback = std::move(callback);
}

bool WasapiCaptureClient::start() {
    return m_impl->start();
}

void WasapiCaptureClient::stop() {
    m_impl->stop();
}

bool WasapiCaptureClient::isRunning() const noexcept {
    return m_impl->running.load();
}

uint32_t WasapiCaptureClient::sampleRate() const noexcept {
    return m_impl->sampleRate;
}

uint32_t WasapiCaptureClient::channelCount() const noexcept {
    return m_impl->channels;
}

uint64_t WasapiCaptureClient::capturedFrameCount() const noexcept {
    return m_impl->totalFramesCaptured.load();
}

} // namespace maxxdsp::device
