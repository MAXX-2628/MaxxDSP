#include "../../src/service/NamedPipeClient.hpp"
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    std::cout << "============================================================\n";
    std::cout << "               MaxxDSP IPC Control Client                   \n";
    std::cout << "============================================================\n\n";

    maxxdsp::service::NamedPipeClient client;
    std::cout << "Connecting to MaxxDSP Named Pipe Server (\\\\.\\pipe\\MaxxDSP_Control)...\n";

    if (!client.connect(2000)) {
        std::cerr << "[ERROR] Could not connect to MaxxDSP service. Is the service host running?\n";
        return 1;
    }
    std::cout << "[OK] Connected to MaxxDSP Service!\n\n";

    std::string command = "status";
    if (argc > 1) {
        command = argv[1];
    }

    maxxdsp::service::IpcMessage req;

    if (command == "ping") {
        req = maxxdsp::service::IpcMessage::makeRequest(maxxdsp::service::CommandType::Ping);
    } else if (command == "devices") {
        req = maxxdsp::service::IpcMessage::makeRequest(maxxdsp::service::CommandType::GetDevices);
    } else if (command == "status") {
        req = maxxdsp::service::IpcMessage::makeRequest(maxxdsp::service::CommandType::GetEngineStatus);
    } else if (command == "gain" && argc >= 4) {
        std::string payload = std::string("{\"index\": ") + argv[2] + ", \"gain\": " + argv[3] + "}";
        req = maxxdsp::service::IpcMessage::makeRequest(maxxdsp::service::CommandType::SetOutputGain, payload);
    } else if (command == "mute" && argc >= 4) {
        std::string payload = std::string("{\"index\": ") + argv[2] + ", \"mute\": " + (std::string(argv[3]) == "1" ? "true" : "false") + "}";
        req = maxxdsp::service::IpcMessage::makeRequest(maxxdsp::service::CommandType::SetOutputMute, payload);
    } else {
        std::cout << "Unknown command '" << command << "'. Defaulting to 'status'.\n";
        req = maxxdsp::service::IpcMessage::makeRequest(maxxdsp::service::CommandType::GetEngineStatus);
    }

    std::cout << "Sending Request (Type: 0x" << std::hex << req.header.commandType << std::dec << ")...\n";
    auto resp = client.sendRequest(req);

    std::cout << "Response Received (Length: " << resp.payload.size() << " bytes):\n";
    std::cout << resp.payload << "\n\n";

    client.disconnect();
    return 0;
}
