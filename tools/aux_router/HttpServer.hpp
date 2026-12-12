#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <vector>
#include <sstream>
#include <iostream>
#include <mutex>

#pragma comment(lib, "ws2_32.lib")

namespace maxxdsp::net {

struct HttpRequest {
    std::string method;
    std::string path;
    std::string query;
    std::string body;
};

struct HttpResponse {
    int statusCode = 200;
    std::string contentType = "application/json";
    std::string body;
};

using RequestHandler = std::function<HttpResponse(const HttpRequest&)>;

class HttpServer {
public:
    HttpServer() = default;
    ~HttpServer() {
        stop();
    }

    bool start(uint16_t port, RequestHandler handler) {
        m_handler = std::move(handler);

        WSADATA wsaData;
        int res = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (res != 0) {
            std::cerr << "[HTTP] WSAStartup failed: " << res << "\n";
            return false;
        }
        m_wsaInitialized = true;

        m_listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (m_listenSocket == INVALID_SOCKET) {
            std::cerr << "[HTTP] socket() failed: " << WSAGetLastError() << "\n";
            return false;
        }

        BOOL opt = TRUE;
        setsockopt(m_listenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

        sockaddr_in service{};
        service.sin_family = AF_INET;
        service.sin_addr.s_addr = htonl(INADDR_ANY);
        service.sin_port = htons(port);

        if (bind(m_listenSocket, reinterpret_cast<SOCKADDR*>(&service), sizeof(service)) == SOCKET_ERROR) {
            std::cerr << "[HTTP] bind() to port " << port << " failed: " << WSAGetLastError() << "\n";
            closesocket(m_listenSocket);
            m_listenSocket = INVALID_SOCKET;
            return false;
        }

        if (listen(m_listenSocket, 16) == SOCKET_ERROR) {
            std::cerr << "[HTTP] listen() failed: " << WSAGetLastError() << "\n";
            closesocket(m_listenSocket);
            m_listenSocket = INVALID_SOCKET;
            return false;
        }

        m_port = port;
        m_running.store(true);
        m_serverThread = std::thread(&HttpServer::serverLoop, this);
        return true;
    }

    void stop() {
        m_running.store(false);
        if (m_listenSocket != INVALID_SOCKET) {
            closesocket(m_listenSocket);
            m_listenSocket = INVALID_SOCKET;
        }
        if (m_serverThread.joinable()) {
            m_serverThread.join();
        }
        if (m_wsaInitialized) {
            WSACleanup();
            m_wsaInitialized = false;
        }
    }

    uint16_t port() const noexcept { return m_port; }

private:
    void serverLoop() {
        while (m_running.load()) {
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(m_listenSocket, &readSet);

            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 100000; // 100ms timeout

            int sel = select(0, &readSet, nullptr, nullptr, &tv);
            if (sel <= 0) {
                continue;
            }

            sockaddr_in clientAddr{};
            int clientAddrLen = sizeof(clientAddr);
            SOCKET clientSocket = accept(m_listenSocket, reinterpret_cast<SOCKADDR*>(&clientAddr), &clientAddrLen);
            if (clientSocket == INVALID_SOCKET) {
                continue;
            }

            // Set socket timeout so slow clients don't block the thread
            DWORD timeoutMs = 1000;
            setsockopt(clientSocket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
            setsockopt(clientSocket, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

            handleClient(clientSocket);
        }
    }

    void handleClient(SOCKET sock) {
        char buffer[8192];
        int bytesRead = recv(sock, buffer, sizeof(buffer) - 1, 0);
        if (bytesRead <= 0) {
            closesocket(sock);
            return;
        }
        buffer[bytesRead] = '\0';

        std::string raw(buffer, bytesRead);
        std::istringstream stream(raw);
        std::string requestLine;
        std::getline(stream, requestLine);

        // Strip CR
        if (!requestLine.empty() && requestLine.back() == '\r') {
            requestLine.pop_back();
        }

        std::istringstream reqLineStream(requestLine);
        HttpRequest req;
        std::string fullUrl;
        reqLineStream >> req.method >> fullUrl;

        if (req.method == "OPTIONS") {
            // Handle pre-flight CORS
            std::string resp = "HTTP/1.1 204 No Content\r\n"
                               "Access-Control-Allow-Origin: *\r\n"
                               "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                               "Access-Control-Allow-Headers: Content-Type\r\n"
                               "Connection: close\r\n\r\n";
            send(sock, resp.c_str(), static_cast<int>(resp.size()), 0);
            closesocket(sock);
            return;
        }

        size_t qPos = fullUrl.find('?');
        if (qPos != std::string::npos) {
            req.path = fullUrl.substr(0, qPos);
            req.query = fullUrl.substr(qPos + 1);
        } else {
            req.path = fullUrl;
        }

        // Locate start of body
        size_t headerEnd = raw.find("\r\n\r\n");
        if (headerEnd != std::string::npos) {
            req.body = raw.substr(headerEnd + 4);
        }

        HttpResponse res;
        if (m_handler) {
            try {
                res = m_handler(req);
            } catch (const std::exception&) { // e.g. std::stof on a malformed parameter must not kill the process
                res.statusCode = 400;
                res.body = "{\"error\": \"Bad Request\"}";
            }
        } else {
            res.statusCode = 404;
            res.body = "{\"error\": \"Not Found\"}";
        }

        std::string statusText = (res.statusCode == 200) ? "OK" :
                                 (res.statusCode == 204) ? "No Content" :
                                 (res.statusCode == 400) ? "Bad Request" :
                                 (res.statusCode == 404) ? "Not Found" : "Internal Error";

        std::ostringstream responseStream;
        responseStream << "HTTP/1.1 " << res.statusCode << " " << statusText << "\r\n";
        responseStream << "Content-Type: " << res.contentType << "\r\n";
        responseStream << "Content-Length: " << res.body.size() << "\r\n";
        responseStream << "Access-Control-Allow-Origin: *\r\n";
        responseStream << "Connection: close\r\n\r\n";
        responseStream << res.body;

        std::string responseStr = responseStream.str();
        send(sock, responseStr.c_str(), static_cast<int>(responseStr.size()), 0);
        closesocket(sock);
    }

    std::atomic<bool> m_running{false};
    bool m_wsaInitialized{false};
    SOCKET m_listenSocket{INVALID_SOCKET};
    uint16_t m_port{8080};
    RequestHandler m_handler;
    std::thread m_serverThread;
};

} // namespace maxxdsp::net
