// client.cpp клиент для отправки файла на проверку серверу.

#define _WIN32_WINNT 0x0601

#include <winsock2.h>
#include <ws2tcpip.h>

#include <iostream>
#include <fstream>
#include <string>

#include "json.hpp"

#pragma comment(lib, "Ws2_32.lib")

using json = nlohmann::json;

bool recvAll(SOCKET s, char* buf, int total) {
    int done = 0;
    while (done < total) {
        int n = ::recv(s, buf + done, total - done, 0);
        if (n <= 0) return false;
        done += n;
    }
    return true;
}

bool sendAll(SOCKET s, const char* buf, int total) {
    int done = 0;
    while (done < total) {
        int n = ::send(s, buf + done, total - done, 0);
        if (n == SOCKET_ERROR) return false;
        done += n;
    }
    return true;
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: client <file_path> <port>" << std::endl;
        return 1;
    }

    std::string filePath = argv[1];
    int port = std::stoi(argv[2]);

    std::ifstream in(filePath, std::ios::binary);
    if (!in) {
        std::cerr << "Cannot open file: " << filePath << std::endl;
        return 1;
    }
    std::string content((std::istreambuf_iterator<char>(in)),
        std::istreambuf_iterator<char>());

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "WSAStartup failed" << std::endl;
        return 1;
    }

    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) {
        WSACleanup(); return 1;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "Cannot connect to server: " << WSAGetLastError() << std::endl;
        closesocket(sock); WSACleanup(); return 1;
    }

    uint32_t netLen = htonl(static_cast<uint32_t>(content.size()));
    if (!sendAll(sock, reinterpret_cast<const char*>(&netLen), sizeof(netLen)) ||
        !sendAll(sock, content.data(), static_cast<int>(content.size()))) {
        std::cerr << "Failed to send file" << std::endl;
        closesocket(sock); WSACleanup(); return 1;
    }

    uint32_t netRespLen = 0;
    if (!recvAll(sock, reinterpret_cast<char*>(&netRespLen), sizeof(netRespLen))) {
        std::cerr << "Failed to receive response" << std::endl;
        closesocket(sock); WSACleanup(); return 1;
    }
    uint32_t respLen = ntohl(netRespLen);

    std::string body(respLen, '\0');
    if (!recvAll(sock, &body[0], static_cast<int>(respLen))) {
        std::cerr << "Failed to receive response body" << std::endl;
        closesocket(sock); WSACleanup(); return 1;
    }

    closesocket(sock);
    WSACleanup();

    try {
        json j = json::parse(body);
        bool infected = j.value("infected", false);
        int totalMatches = j.value("total_matches", 0);

        std::cout << "Result: " << (infected ? "INFECTED" : "CLEAN") << std::endl;
        std::cout << "Total matches: " << totalMatches << std::endl;

        if (infected && j.contains("matches")) {
            std::cout << "Detected patterns:" << std::endl;
            for (const auto& item : j["matches"]) {
                std::cout << "  - " << item.value("name", "")
                    << ": " << item.value("count", 0)
                    << " match(es)" << std::endl;
            }
        }
    }
    catch (...) {
        std::cerr << "Failed to parse server response" << std::endl;
        return 1;
    }

    return 0;
}
