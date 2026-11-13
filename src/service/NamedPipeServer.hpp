#pragma once

#include "IpcProtocol.hpp"
#include <string>
#include <memory>
#include <functional>

namespace maxxdsp::service {

using CommandHandler = std::function<IpcMessage(const IpcMessage& request)>;

class NamedPipeServer {
public:
    explicit NamedPipeServer(std::wstring pipeName = std::wstring(DEFAULT_PIPE_NAME));
    ~NamedPipeServer();

    // Register handler invoked for each incoming IPC message
    void setCommandHandler(CommandHandler handler) noexcept;

    // Start listening for client connections
    bool start();

    // Stop server and disconnect clients
    void stop();

    [[nodiscard]] bool isRunning() const noexcept;
    [[nodiscard]] const std::wstring& pipeName() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace maxxdsp::service
