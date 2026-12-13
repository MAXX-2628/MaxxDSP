#include "WasapiPlaybackClient.hpp"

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
#include <iostream>

using Microsoft::WRL::ComPtr;

namespace maxxdsp::device {

struct WasapiPlaybackClient::Impl {
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> audioClient;
    ComPtr<IAudioRenderClient> renderClient;

    WAVEFORMATEX* mixFormat = nullptr;
    bool isFloat = true;
    uint32_t sampleRate = 48000;
    uint32_t channels = 2;
    uint32_t bufferFrameCount = 0;

    HANDLE bufferReadyEvent = nullptr;
    HANDLE stopEvent = nullptr;
    std::thread renderThread;
    std::atomic<bool> running{false};
    std::atomic<uint64_t> underrunCount{0};

    AudioRenderCallback renderCallback;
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

    bool initialize(const std::wstring& deviceId, uint32_t desiredSampleRate) {
        (void)desiredSampleRate;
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

        REFERENCE_TIME defaultPeriod = 0, minPeriod = 0;
        audioClient->GetDevicePeriod(&defaultPeriod, &minPeriod);
        REFERENCE_TIME requestedPeriod = defaultPeriod > 0 ? defaultPeriod : 100000; // ~10ms

        hr = audioClient->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
            requestedPeriod,
            0,
            mixFormat,
            nullptr
        );
        if (FAILED(hr)) return false;

        hr = audioClient->GetBufferSize(&bufferFrameCount);
        if (FAILED(hr) || bufferFrameCount == 0) return false;

        if (!bufferReadyEvent) {
            bufferReadyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        }
        if (!stopEvent) {
            stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        }

        hr = audioClient->SetEventHandle(bufferReadyEvent);
        if (FAILED(hr)) return false;

        hr = audioClient->GetService(__uuidof(IAudioRenderClient), &renderClient);
        if (FAILED(hr) || !renderClient) return false;

        stagingFloatBuffer.resize(bufferFrameCount * channels, 0.0f);
        return true;
    }

    bool start() {
        if (running.load()) return true;
        if (!audioClient || !renderClient || !bufferReadyEvent) return false;

        ResetEvent(stopEvent);

        // Pre-fill initial buffer with silence
        BYTE* pData = nullptr;
        HRESULT hr = renderClient->GetBuffer(bufferFrameCount, &pData);
        if (SUCCEEDED(hr) && pData) {
            renderClient->ReleaseBuffer(bufferFrameCount, AUDCLNT_BUFFERFLAGS_SILENT);
        }

        hr = audioClient->Start();
        if (FAILED(hr)) return false;

        running.store(true);
        renderThread = std::thread([this]() { audioThreadWorker(); });
        return true;
    }

    void stop() {
        if (!running.load()) return;

        running.store(false);
        if (stopEvent) {
            SetEvent(stopEvent);
        }

        if (renderThread.joinable()) {
            renderThread.join();
        }

        if (audioClient) {
            audioClient->Stop();
            audioClient->Reset();
        }
    }

    void audioThreadWorker() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);

        DWORD taskIndex = 0;
        HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

        HANDLE waitHandles[2] = { stopEvent, bufferReadyEvent };

        while (running.load(std::memory_order_relaxed)) {
            DWORD waitResult = WaitForMultipleObjects(2, waitHandles, FALSE, 2000);

            if (waitResult == WAIT_OBJECT_0) {
                // stopEvent signaled
                break;
            }

            if (waitResult == WAIT_OBJECT_0 + 1) {
                // bufferReadyEvent signaled
                UINT32 paddingFrames = 0;
                HRESULT hr = audioClient->GetCurrentPadding(&paddingFrames);
                if (FAILED(hr)) continue;

                if (paddingFrames >= bufferFrameCount) {
                    continue;
                }

                UINT32 availableFrames = bufferFrameCount - paddingFrames;
                if (availableFrames == 0) continue;

                BYTE* pData = nullptr;
                hr = renderClient->GetBuffer(availableFrames, &pData);
                if (FAILED(hr) || !pData) {
                    underrunCount.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }

                if (renderCallback) {
                    const uint32_t totalSamples = availableFrames * channels;
                    std::fill_n(stagingFloatBuffer.data(), totalSamples, 0.0f);

                    renderCallback(stagingFloatBuffer.data(), availableFrames, channels);

                    if (isFloat) {
                        float* dst = reinterpret_cast<float*>(pData);
                        std::copy_n(stagingFloatBuffer.data(), totalSamples, dst);
                    } else if (mixFormat->wBitsPerSample == 16) {
                        int16_t* dst = reinterpret_cast<int16_t*>(pData);
                        for (uint32_t s = 0; s < totalSamples; ++s) {
                            float val = std::clamp(stagingFloatBuffer[s], -1.0f, 1.0f);
                            dst[s] = static_cast<int16_t>(val * 32767.0f);
                        }
                    } else {
                        // Silent fallback for unsupported int depth
                        std::fill_n(pData, availableFrames * mixFormat->nBlockAlign, static_cast<BYTE>(0));
                    }
                    renderClient->ReleaseBuffer(availableFrames, 0);
                } else {
                    renderClient->ReleaseBuffer(availableFrames, AUDCLNT_BUFFERFLAGS_SILENT);
                }
            }
        }

        if (mmcssHandle) {
            AvRevertMmThreadCharacteristics(mmcssHandle);
        }

        CoUninitialize();
    }
};

WasapiPlaybackClient::WasapiPlaybackClient() : m_impl(std::make_unique<Impl>()) {}
WasapiPlaybackClient::~WasapiPlaybackClient() = default;

bool WasapiPlaybackClient::initialize(const std::wstring& deviceId, uint32_t desiredSampleRate) {
    return m_impl->initialize(deviceId, desiredSampleRate);
}

void WasapiPlaybackClient::setRenderCallback(AudioRenderCallback callback) noexcept {
    m_impl->renderCallback = std::move(callback);
}

bool WasapiPlaybackClient::start() {
    return m_impl->start();
}

void WasapiPlaybackClient::stop() {
    m_impl->stop();
}

bool WasapiPlaybackClient::isRunning() const noexcept {
    return m_impl->running.load();
}

uint32_t WasapiPlaybackClient::sampleRate() const noexcept {
    return m_impl->sampleRate;
}

uint32_t WasapiPlaybackClient::channelCount() const noexcept {
    return m_impl->channels;
}

uint32_t WasapiPlaybackClient::bufferFrameCount() const noexcept {
    return m_impl->bufferFrameCount;
}

uint64_t WasapiPlaybackClient::underrunCount() const noexcept {
    return m_impl->underrunCount.load();
}

double WasapiPlaybackClient::reportedLatencyMs() const noexcept {
    if (!m_impl->audioClient || m_impl->bufferFrameCount == 0 || m_impl->sampleRate == 0) return 0.0;
    REFERENCE_TIME streamLatency = 0;   // 100 ns units
    if (FAILED(m_impl->audioClient->GetStreamLatency(&streamLatency))) streamLatency = 0;
    return static_cast<double>(streamLatency) / 10000.0 +
           1000.0 * static_cast<double>(m_impl->bufferFrameCount) / static_cast<double>(m_impl->sampleRate);
}

} // namespace maxxdsp::device
