#include "NamedPipeClient.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vector>
#include <cstring>
#include <chrono>
#include <thread>

namespace maxxdsp::service {

struct NamedPipeClient::Impl {
    std::wstring pipeName;
    HANDLE pipeHandle = INVALID_HANDLE_VALUE;

    explicit Impl(std::wstring name) : pipeName(std::move(name)) {}

    ~Impl() {
        disconnect();
    }

    bool connect(uint32_t timeoutMs) {
        disconnect();

        auto startTime = std::chrono::steady_clock::now();

        while (true) {
            pipeHandle = CreateFileW(
                pipeName.c_str(),
                GENERIC_READ | GENERIC_WRITE,
                0,
                nullptr,
                OPEN_EXISTING,
                0,
                nullptr
            );

            if (pipeHandle != INVALID_HANDLE_VALUE) {
                DWORD mode = PIPE_READMODE_MESSAGE;
                SetNamedPipeHandleState(pipeHandle, &mode, nullptr, nullptr);
                return true;
            }

            if (GetLastError() != ERROR_PIPE_BUSY) {
                // Pipe not created yet or invalid
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - startTime).count();
                if (elapsed >= timeoutMs) {
                    return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }

            // Pipe is busy; wait for it
            if (!WaitNamedPipeW(pipeName.c_str(), 1000)) {
                return false;
            }
        }
    }

    void disconnect() {
        if (pipeHandle != INVALID_HANDLE_VALUE) {
            CloseHandle(pipeHandle);
            pipeHandle = INVALID_HANDLE_VALUE;
        }
    }

    IpcMessage sendRequest(const IpcMessage& request, uint32_t timeoutMs) {
        (void)timeoutMs;
        if (pipeHandle == INVALID_HANDLE_VALUE) {
            return IpcMessage::makeResponse(false, "{\"error\": \"Not connected to MaxxDSP service\"}");
        }

        // Prepare packet
        std::vector<uint8_t> buffer(sizeof(IpcHeader) + request.payload.size());
        std::memcpy(buffer.data(), &request.header, sizeof(IpcHeader));
        if (!request.payload.empty()) {
            std::memcpy(buffer.data() + sizeof(IpcHeader), request.payload.data(), request.payload.size());
        }

        DWORD bytesWritten = 0;
        BOOL writeOk = WriteFile(pipeHandle, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesWritten, nullptr);
        if (!writeOk || bytesWritten != buffer.size()) {
            disconnect();
            return IpcMessage::makeResponse(false, "{\"error\": \"Failed to write to pipe\"}");
        }

        // Read response
        std::vector<uint8_t> inBuffer(64 * 1024);
        DWORD bytesRead = 0;
        BOOL readOk = ReadFile(pipeHandle, inBuffer.data(), static_cast<DWORD>(inBuffer.size()), &bytesRead, nullptr);
        if (!readOk || bytesRead < sizeof(IpcHeader)) {
            disconnect();
            return IpcMessage::makeResponse(false, "{\"error\": \"Failed to read response from pipe\"}");
        }

        const auto* hdr = reinterpret_cast<const IpcHeader*>(inBuffer.data());
        IpcMessage response;
        response.header = *hdr;
        if (bytesRead > sizeof(IpcHeader)) {
            response.payload.assign(
                reinterpret_cast<const char*>(inBuffer.data() + sizeof(IpcHeader)),
                bytesRead - sizeof(IpcHeader)
            );
        }

        return response;
    }
};

NamedPipeClient::NamedPipeClient(std::wstring pipeName)
    : m_impl(std::make_unique<Impl>(std::move(pipeName))) {}

NamedPipeClient::~NamedPipeClient() = default;

bool NamedPipeClient::connect(uint32_t timeoutMs) {
    return m_impl->connect(timeoutMs);
}

IpcMessage NamedPipeClient::sendRequest(const IpcMessage& request, uint32_t timeoutMs) {
    return m_impl->sendRequest(request, timeoutMs);
}

void NamedPipeClient::disconnect() {
    m_impl->disconnect();
}

bool NamedPipeClient::isConnected() const noexcept {
    return m_impl->pipeHandle != INVALID_HANDLE_VALUE;
}

const std::wstring& NamedPipeClient::pipeName() const noexcept {
    return m_impl->pipeName;
}

} // namespace maxxdsp::service
