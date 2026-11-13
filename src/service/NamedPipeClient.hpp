#pragma once

#include "IpcProtocol.hpp"
#include <string>
#include <memory>

namespace maxxdsp::service {

class NamedPipeClient {
public:
    explicit NamedPipeClient(std::wstring pipeName = std::wstring(DEFAULT_PIPE_NAME));
    ~NamedPipeClient();

    // Connect to the MaxxDSP Named Pipe server
    bool connect(uint32_t timeoutMs = 3000);

    // Send a synchronous request and await response
    [[nodiscard]] IpcMessage sendRequest(const IpcMessage& request, uint32_t timeoutMs = 5000);

    // Disconnect from server
    void disconnect();

    [[nodiscard]] bool isConnected() const noexcept;
    [[nodiscard]] const std::wstring& pipeName() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace maxxdsp::service
