#include "../framework/TestFramework.hpp"
#include "../../src/service/IpcProtocol.hpp"
#include "../../src/service/NamedPipeServer.hpp"
#include "../../src/service/NamedPipeClient.hpp"
#include "../../src/service/ServiceDispatcher.hpp"
#include <thread>
#include <chrono>

using namespace maxxdsp::service;

TEST(IpcProtocol, MessageFramingAndValidation) {
    auto req = IpcMessage::makeRequest(CommandType::Ping, "{\"test\": 123}");
    EXPECT_TRUE(req.isValid());
    EXPECT_EQ(req.header.magic, IPC_MAGIC);
    EXPECT_EQ(req.header.version, IPC_VERSION);
    EXPECT_EQ(req.header.commandType, static_cast<uint16_t>(CommandType::Ping));
    EXPECT_EQ(req.payload, "{\"test\": 123}");

    auto resp = IpcMessage::makeResponse(true, "{\"ok\": true}");
    EXPECT_TRUE(resp.isValid());
    EXPECT_EQ(resp.header.commandType, static_cast<uint16_t>(CommandType::ResponseOk));
}

TEST(NamedPipeIpc, ClientServerRoundTrip) {
    const std::wstring testPipe = LR"(\\.\pipe\MaxxDSP_UnitTest_Pipe)";

    ServiceDispatcher dispatcher(testPipe);
    bool started = dispatcher.start();
    EXPECT_TRUE(started);
    EXPECT_TRUE(dispatcher.isRunning());

    // Connect client
    NamedPipeClient client(testPipe);
    bool connOk = client.connect(2000);
    EXPECT_TRUE(connOk);
    EXPECT_TRUE(client.isConnected());

    // 1. Test Ping
    auto pingReq = IpcMessage::makeRequest(CommandType::Ping);
    auto pingResp = client.sendRequest(pingReq);
    EXPECT_EQ(pingResp.header.commandType, static_cast<uint16_t>(CommandType::ResponseOk));
    EXPECT_TRUE(pingResp.payload.find("pong") != std::string::npos);

    // 2. Test GetDevices
    auto devReq = IpcMessage::makeRequest(CommandType::GetDevices);
    auto devResp = client.sendRequest(devReq);
    EXPECT_EQ(devResp.header.commandType, static_cast<uint16_t>(CommandType::ResponseOk));
    EXPECT_TRUE(devResp.payload.find("devices") != std::string::npos);

    // 3. Test SetOutputGain
    auto gainReq = IpcMessage::makeRequest(CommandType::SetOutputGain, "{\"index\": 0, \"gain\": 0.75}");
    auto gainResp = client.sendRequest(gainReq);
    EXPECT_EQ(gainResp.header.commandType, static_cast<uint16_t>(CommandType::ResponseOk));

    // 4. Test GetEngineStatus
    auto statusReq = IpcMessage::makeRequest(CommandType::GetEngineStatus);
    auto statusResp = client.sendRequest(statusReq);
    EXPECT_EQ(statusResp.header.commandType, static_cast<uint16_t>(CommandType::ResponseOk));
    EXPECT_TRUE(statusResp.payload.find("routes") != std::string::npos);

    client.disconnect();
    EXPECT_FALSE(client.isConnected());

    dispatcher.stop();
    EXPECT_FALSE(dispatcher.isRunning());
}
