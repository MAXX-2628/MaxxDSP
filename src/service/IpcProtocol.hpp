#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <string_view>

namespace maxxdsp::service {

inline constexpr uint32_t IPC_MAGIC = 0x4D584450; // "MXDP"
inline constexpr uint16_t IPC_VERSION = 1;
inline constexpr std::wstring_view DEFAULT_PIPE_NAME = LR"(\\.\pipe\MaxxDSP_Control)";

enum class CommandType : uint16_t {
    Ping             = 0x0001,
    GetDevices       = 0x0002,
    GetEngineStatus  = 0x0003,
    StartEngine      = 0x0004,
    StopEngine       = 0x0005,
    SetOutputGain    = 0x0006,
    SetOutputMute    = 0x0007,
    SetDspConfig     = 0x0008,
    SaveProfile      = 0x0009,
    LoadProfile      = 0x000A,
    ResponseOk       = 0x8001,
    ResponseError    = 0x8002
};

#pragma pack(push, 1)
struct IpcHeader {
    uint32_t magic = IPC_MAGIC;
    uint16_t version = IPC_VERSION;
    uint16_t commandType = 0;
    uint32_t payloadLength = 0;
};
#pragma pack(pop)

struct IpcMessage {
    IpcHeader header;
    std::string payload;

    static IpcMessage makeRequest(CommandType type, std::string jsonPayload = "{}") {
        IpcMessage msg;
        msg.header.magic = IPC_MAGIC;
        msg.header.version = IPC_VERSION;
        msg.header.commandType = static_cast<uint16_t>(type);
        msg.header.payloadLength = static_cast<uint32_t>(jsonPayload.size());
        msg.payload = std::move(jsonPayload);
        return msg;
    }

    static IpcMessage makeResponse(bool success, std::string jsonPayload) {
        IpcMessage msg;
        msg.header.magic = IPC_MAGIC;
        msg.header.version = IPC_VERSION;
        msg.header.commandType = static_cast<uint16_t>(success ? CommandType::ResponseOk : CommandType::ResponseError);
        msg.header.payloadLength = static_cast<uint32_t>(jsonPayload.size());
        msg.payload = std::move(jsonPayload);
        return msg;
    }

    [[nodiscard]] bool isValid() const noexcept {
        return header.magic == IPC_MAGIC &&
               header.version == IPC_VERSION &&
               header.payloadLength == payloadLength() &&
               header.payloadLength < (10 * 1024 * 1024); // 10MB limit
    }

    [[nodiscard]] size_t payloadLength() const noexcept {
        return payload.size();
    }
};

} // namespace maxxdsp::service
