#include "NamedPipeServer.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <thread>
#include <vector>
#include <iostream>

namespace maxxdsp::service {

struct NamedPipeServer::Impl {
    std::wstring pipeName;
    CommandHandler handler;

    HANDLE stopEvent = nullptr;
    std::thread serverThread;
    std::atomic<bool> running{false};

    explicit Impl(std::wstring name) : pipeName(std::move(name)) {
        stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }

    ~Impl() {
        stop();
        if (stopEvent) {
            CloseHandle(stopEvent);
            stopEvent = nullptr;
        }
    }

    bool start() {
        if (running.load()) return true;

        ResetEvent(stopEvent);
        running.store(true);

        serverThread = std::thread([this]() { serverWorker(); });
        return true;
    }

    void stop() {
        if (!running.load()) return;

        running.store(false);
        if (stopEvent) {
            SetEvent(stopEvent);
        }

        // Unblock any pending ConnectNamedPipe by attempting a dummy connection
        HANDLE dummy = CreateFileW(
            pipeName.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if (dummy != INVALID_HANDLE_VALUE) {
            CloseHandle(dummy);
        }

        if (serverThread.joinable()) {
            serverThread.join();
        }
    }

    void serverWorker() {
        constexpr DWORD bufferSize = 64 * 1024; // 64 KB

        while (running.load(std::memory_order_relaxed)) {
            HANDLE pipeHandle = CreateNamedPipeW(
                pipeName.c_str(),
                PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                PIPE_UNLIMITED_INSTANCES,
                bufferSize,
                bufferSize,
                5000,
                nullptr
            );

            if (pipeHandle == INVALID_HANDLE_VALUE) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }

            OVERLAPPED ovConnect{};
            ovConnect.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

            BOOL connected = ConnectNamedPipe(pipeHandle, &ovConnect);
            if (!connected && GetLastError() == ERROR_IO_PENDING) {
                HANDLE waitHandles[2] = { stopEvent, ovConnect.hEvent };
                DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);

                if (waitRes == WAIT_OBJECT_0) {
                    // Shutdown signaled
                    CancelIo(pipeHandle);
                    CloseHandle(ovConnect.hEvent);
                    CloseHandle(pipeHandle);
                    break;
                }
                connected = TRUE;
            } else if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) {
                connected = TRUE;
            }

            CloseHandle(ovConnect.hEvent);

            if (connected && running.load(std::memory_order_relaxed)) {
                handleClientSession(pipeHandle);
            }

            DisconnectNamedPipe(pipeHandle);
            CloseHandle(pipeHandle);
        }
    }

    void handleClientSession(HANDLE pipeHandle) {
        std::vector<uint8_t> buffer(64 * 1024);

        while (running.load(std::memory_order_relaxed)) {
            OVERLAPPED ovRead{};
            ovRead.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

            DWORD bytesRead = 0;
            BOOL ok = ReadFile(pipeHandle, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead, &ovRead);

            if (!ok && GetLastError() == ERROR_IO_PENDING) {
                HANDLE waitHandles[2] = { stopEvent, ovRead.hEvent };
                DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);

                if (waitRes == WAIT_OBJECT_0) {
                    CancelIo(pipeHandle);
                    CloseHandle(ovRead.hEvent);
                    break;
                }

                ok = GetOverlappedResult(pipeHandle, &ovRead, &bytesRead, FALSE);
            }

            CloseHandle(ovRead.hEvent);

            if (!ok || bytesRead < sizeof(IpcHeader)) {
                // Client disconnected or pipe broke
                break;
            }

            const auto* hdr = reinterpret_cast<const IpcHeader*>(buffer.data());
            if (hdr->magic != IPC_MAGIC) {
                break;
            }

            IpcMessage request;
            request.header = *hdr;
            if (bytesRead > sizeof(IpcHeader)) {
                request.payload.assign(
                    reinterpret_cast<const char*>(buffer.data() + sizeof(IpcHeader)),
                    bytesRead - sizeof(IpcHeader)
                );
            }

            IpcMessage response;
            if (handler) {
                response = handler(request);
            } else {
                response = IpcMessage::makeResponse(false, "{\"error\": \"No handler registered\"}");
            }

            // Send response back
            std::vector<uint8_t> outBuffer(sizeof(IpcHeader) + response.payload.size());
            std::memcpy(outBuffer.data(), &response.header, sizeof(IpcHeader));
            if (!response.payload.empty()) {
                std::memcpy(outBuffer.data() + sizeof(IpcHeader), response.payload.data(), response.payload.size());
            }

            OVERLAPPED ovWrite{};
            ovWrite.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

            DWORD bytesWritten = 0;
            WriteFile(pipeHandle, outBuffer.data(), static_cast<DWORD>(outBuffer.size()), &bytesWritten, &ovWrite);
            WaitForSingleObject(ovWrite.hEvent, 5000);
            CloseHandle(ovWrite.hEvent);
        }
    }
};

NamedPipeServer::NamedPipeServer(std::wstring pipeName)
    : m_impl(std::make_unique<Impl>(std::move(pipeName))) {}

NamedPipeServer::~NamedPipeServer() = default;

void NamedPipeServer::setCommandHandler(CommandHandler handler) noexcept {
    m_impl->handler = std::move(handler);
}

bool NamedPipeServer::start() {
    return m_impl->start();
}

void NamedPipeServer::stop() {
    m_impl->stop();
}

bool NamedPipeServer::isRunning() const noexcept {
    return m_impl->running.load();
}

const std::wstring& NamedPipeServer::pipeName() const noexcept {
    return m_impl->pipeName;
}

} // namespace maxxdsp::service
