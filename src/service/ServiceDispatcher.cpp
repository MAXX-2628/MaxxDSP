#include "ServiceDispatcher.hpp"
#include "../config/ProfileManager.hpp"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sstream>
#include <iomanip>
#include <regex>

namespace maxxdsp::service {

static std::string wideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), out.data(), size, nullptr, nullptr);
    return out;
}

// Helper to extract a double value from simple JSON string: "key": 123.45
static double extractJsonNumber(const std::string& json, const std::string& key, double defaultVal = 0.0) {
    std::regex reg("\"" + key + "\"\\s*:\\s*([+-]?[0-9]*\\.?[0-9]+)");
    std::smatch match;
    if (std::regex_search(json, match, reg) && match.size() > 1) {
        try {
            return std::stod(match[1].str());
        } catch (...) {}
    }
    return defaultVal;
}

// Helper to extract a bool from simple JSON: "key": true/false
static bool extractJsonBool(const std::string& json, const std::string& key, bool defaultVal = false) {
    std::regex reg("\"" + key + "\"\\s*:\\s*(true|false)", std::regex::icase);
    std::smatch match;
    if (std::regex_search(json, match, reg) && match.size() > 1) {
        std::string val = match[1].str();
        return (val == "true" || val == "TRUE");
    }
    return defaultVal;
}

ServiceDispatcher::ServiceDispatcher(std::wstring pipeName)
    : m_pipeName(std::move(pipeName)) {
    m_server = std::make_unique<NamedPipeServer>(m_pipeName);
    m_router = std::make_unique<routing::AudioRouterEngine>();
    m_enumerator = std::make_unique<device::DeviceEnumerator>();

    m_server->setCommandHandler([this](const IpcMessage& req) {
        return handleCommand(req);
    });
}

ServiceDispatcher::~ServiceDispatcher() {
    stop();
}

bool ServiceDispatcher::start() {
    // Default audio routing initialization
    m_router->setCaptureSource();
    m_router->addOutput(L"", "Default Output");
    m_router->enableBassManagement(true, 80.0f);
    m_router->enableLimiter(true, -0.1f);
    m_router->start();

    return m_server->start();
}

void ServiceDispatcher::stop() {
    m_server->stop();
    m_router->stop();
}

bool ServiceDispatcher::isRunning() const noexcept {
    return m_server->isRunning();
}

routing::AudioRouterEngine& ServiceDispatcher::router() noexcept {
    return *m_router;
}

IpcMessage ServiceDispatcher::handleCommand(const IpcMessage& request) {
    const auto cmd = static_cast<CommandType>(request.header.commandType);

    switch (cmd) {
        case CommandType::Ping: {
            return IpcMessage::makeResponse(true, "{\"status\": \"pong\", \"version\": 1}");
        }

        case CommandType::GetDevices: {
            auto devices = m_enumerator->enumerateRenderDevices(device::EndpointState::Active);
            std::ostringstream ss;
            ss << "{\"devices\": [";
            for (size_t i = 0; i < devices.size(); ++i) {
                const auto& d = devices[i];
                std::string friendly = wideToUtf8(d.friendlyName);
                std::string idStr = wideToUtf8(d.id);

                ss << "{";
                ss << "\"index\": " << i << ", ";
                ss << "\"name\": \"" << friendly << "\", ";
                ss << "\"isDefault\": " << (d.isDefaultPlayback ? "true" : "false") << ", ";
                ss << "\"sampleRate\": " << d.sampleRate << ", ";
                ss << "\"channels\": " << d.channelCount << ", ";
                ss << "\"bitDepth\": " << d.bitDepth;
                ss << "}";
                if (i + 1 < devices.size()) ss << ", ";
            }
            ss << "]}";
            return IpcMessage::makeResponse(true, ss.str());
        }

        case CommandType::GetEngineStatus: {
            auto stats = m_router->getOutputStats();
            std::ostringstream ss;
            ss << "{";
            ss << "\"running\": " << (m_router->isRunning() ? "true" : "false") << ", ";
            ss << "\"routes\": [";
            for (size_t i = 0; i < stats.size(); ++i) {
                const auto& s = stats[i];
                ss << "{";
                ss << "\"index\": " << i << ", ";
                ss << "\"name\": \"" << s.routeName << "\", ";
                ss << "\"sampleRate\": " << s.sampleRate << ", ";
                ss << "\"channels\": " << s.channelCount << ", ";
                ss << "\"watermarkPercent\": " << std::fixed << std::setprecision(1) << s.watermarkPercent << ", ";
                ss << "\"framesRead\": " << s.framesRead << ", ";
                ss << "\"framesWritten\": " << s.framesWritten << ", ";
                ss << "\"underruns\": " << s.underrunCount << ", ";
                ss << "\"overruns\": " << s.overrunCount << ", ";
                ss << "\"gain\": " << s.gain << ", ";
                ss << "\"muted\": " << (s.isMuted ? "true" : "false");
                ss << "}";
                if (i + 1 < stats.size()) ss << ", ";
            }
            ss << "]}";
            return IpcMessage::makeResponse(true, ss.str());
        }

        case CommandType::StartEngine: {
            bool ok = m_router->start();
            return IpcMessage::makeResponse(ok, ok ? "{\"status\": \"started\"}" : "{\"error\": \"Failed to start\"}");
        }

        case CommandType::StopEngine: {
            m_router->stop();
            return IpcMessage::makeResponse(true, "{\"status\": \"stopped\"}");
        }

        case CommandType::SetOutputGain: {
            size_t idx = static_cast<size_t>(extractJsonNumber(request.payload, "index", 0.0));
            float gain = static_cast<float>(extractJsonNumber(request.payload, "gain", 1.0));
            m_router->setOutputGain(idx, gain);
            return IpcMessage::makeResponse(true, "{\"status\": \"ok\"}");
        }

        case CommandType::SetOutputMute: {
            size_t idx = static_cast<size_t>(extractJsonNumber(request.payload, "index", 0.0));
            bool mute = extractJsonBool(request.payload, "mute", false);
            m_router->setOutputMute(idx, mute);
            return IpcMessage::makeResponse(true, "{\"status\": \"ok\"}");
        }

        case CommandType::SetDspConfig: {
            bool bassMgmt = extractJsonBool(request.payload, "bassManagement", true);
            float crossHz = static_cast<float>(extractJsonNumber(request.payload, "crossoverHz", 80.0));
            bool limiter = extractJsonBool(request.payload, "limiter", true);
            float threshold = static_cast<float>(extractJsonNumber(request.payload, "limiterThresholdDb", -0.1));

            m_router->enableBassManagement(bassMgmt, crossHz);
            m_router->enableLimiter(limiter, threshold);
            return IpcMessage::makeResponse(true, "{\"status\": \"ok\"}");
        }

        case CommandType::SaveProfile: {
            std::string name = "Default";
            std::regex reg("\"name\"\\s*:\\s*\"([^\"]*)\"");
            std::smatch match;
            if (std::regex_search(request.payload, match, reg) && match.size() > 1) {
                name = match[1].str();
            }

            config::ProfileConfig profile = config::ProfileManager::makePresetBassManaged2Point1();
            profile.name = name;

            auto filePath = config::ProfileManager::getProfilesDirectory() / (name + ".json");
            bool saved = config::ProfileManager::saveToFile(filePath, profile);

            return IpcMessage::makeResponse(saved, saved ? "{\"status\": \"saved\"}" : "{\"error\": \"Failed to save profile\"}");
        }

        case CommandType::LoadProfile: {
            std::string name = "Default";
            std::regex reg("\"name\"\\s*:\\s*\"([^\"]*)\"");
            std::smatch match;
            if (std::regex_search(request.payload, match, reg) && match.size() > 1) {
                name = match[1].str();
            }

            auto filePath = config::ProfileManager::getProfilesDirectory() / (name + ".json");
            config::ProfileConfig profile;
            bool loaded = config::ProfileManager::loadFromFile(filePath, profile);

            if (loaded) {
                m_router->enableBassManagement(profile.bassManagementEnabled, profile.crossoverFrequency);
                m_router->enableLimiter(profile.limiterEnabled, profile.limiterThresholdDb);
                return IpcMessage::makeResponse(true, "{\"status\": \"loaded\", \"profile\": \"" + name + "\"}");
            }
            return IpcMessage::makeResponse(false, "{\"error\": \"Profile not found or invalid\"}");
        }

        default:
            return IpcMessage::makeResponse(false, "{\"error\": \"Unknown command\"}");
    }
}

} // namespace maxxdsp::service
