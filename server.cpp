// server.cpp идея:
//   - Читает паттерны из JSON-конфига при старте
//   - Для каждого подключившегося клиента делает отдельный поток
//   - Ведёт глобальную статистику обнаружений
//   - При Ctrl+C завершает все потоки и закрывает соединения

#define _WIN32_WINNT 0x0601

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <thread>
#include <mutex>
#include <atomic>

#include "json.hpp"

#pragma comment(lib, "Ws2_32.lib")

using json = nlohmann::json;

struct Pattern {
    std::string name;
    std::string value;
};

static std::vector<Pattern> g_patterns;

static std::mutex g_statsMutex;
static unsigned long long g_filesChecked = 0;
static std::unordered_map<std::string, unsigned long long> g_patternCounters;

static std::atomic<bool> g_running(true);

static SOCKET g_listenSocket = INVALID_SOCKET;

static const char* PIPE_NAME = "\\\\.\\pipe\\ThreatStatsPipe";

// Читаем config.json и заполням g_patterns
bool loadConfig(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "Cannot open config: " << path << std::endl;
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    try {
        json j = json::parse(text);
        for (const auto& item : j["patterns"]) {
            Pattern p;
            p.name = item.value("name", "");
            p.value = item.value("value", "");
            if (!p.name.empty() && !p.value.empty())
                g_patterns.push_back(std::move(p));
        }
    }
    catch (...) {
        std::cerr << "Failed to parse config" << std::endl;
        return false;
    }
    return !g_patterns.empty();
}

// Ищем все вхождения каждого паттерна в тексте файла
std::unordered_map<std::string, int> scanContent(const std::string& content) {
    std::unordered_map<std::string, int> counts;
    for (const auto& p : g_patterns) {
        std::size_t pos = 0;
        int c = 0;
        while ((pos = content.find(p.value, pos)) != std::string::npos) {
            ++c;
            pos += p.value.length();
        }
        if (c > 0) counts[p.name] = c;
    }
    return counts;
}

// Читаем/пишем в цикле до тех пор, пока не получим ровно total байт
bool recvAll(SOCKET s, char* buf, int total) {
    int done = 0;
    while (done < total) {
        int n = ::recv(s, buf + done, total - done, 0);
        if (n <= 0) return false;
        done += n;
    }
    return true;
}

// Отправляет ровно total байт в сокет
bool sendAll(SOCKET s, const char* buf, int total) {
    int done = 0;
    while (done < total) {
        int n = ::send(s, buf + done, total - done, 0);
        if (n == SOCKET_ERROR) return false;
        done += n;
    }
    return true;
}

// Обрабатываем каждого в отдельном потоке
void handleClient(SOCKET sock) {
    uint32_t netLen = 0;
    if (!recvAll(sock, reinterpret_cast<char*>(&netLen), sizeof(netLen))) {
        closesocket(sock); return;
    }

    uint32_t len = ntohl(netLen);
    if (len == 0 || len > 100 * 1024 * 1024) {
        closesocket(sock); return;
    }

    std::string content(len, '\0');
    if (!recvAll(sock, &content[0], static_cast<int>(len))) {
        closesocket(sock); return;
    }

    auto counts = scanContent(content);

    {
        std::lock_guard<std::mutex> lock(g_statsMutex);
        ++g_filesChecked;
        for (const auto& kv : counts)
            g_patternCounters[kv.first] += kv.second;
    }

    int totalMatches = 0;
    for (const auto& kv : counts) totalMatches += kv.second;

    json resp;
    resp["infected"] = (totalMatches > 0);
    resp["total_matches"] = totalMatches;
    resp["matches"] = json::array();
    for (const auto& kv : counts) {
        json item;
        item["name"] = kv.first;
        item["count"] = kv.second;
        resp["matches"].push_back(item);
    }

    std::string body = resp.dump();
    uint32_t bodyLen = htonl(static_cast<uint32_t>(body.size()));
    sendAll(sock, reinterpret_cast<const char*>(&bodyLen), sizeof(bodyLen));
    sendAll(sock, body.data(), static_cast<int>(body.size()));

    closesocket(sock);
}

// Ждём подключения утилиты через Named Pipe и отдаём ей статистику в JSON
void statsPipeWorker() {
    while (g_running) {
        HANDLE hPipe = CreateNamedPipeA(
            PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            4096, 4096, 0, nullptr);

        if (hPipe == INVALID_HANDLE_VALUE) return;

        BOOL ok = ConnectNamedPipe(hPipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (!ok) { 
            CloseHandle(hPipe);
            continue;
        }

        char buf[256]; DWORD rd = 0;
        ReadFile(hPipe, buf, sizeof(buf), &rd, nullptr);

        json stats;
        {
            std::lock_guard<std::mutex> lock(g_statsMutex);
            stats["files_checked"] = g_filesChecked;
            stats["patterns"] = json::array();
            for (const auto& kv : g_patternCounters) {
                json item;
                item["name"] = kv.first;
                item["count"] = kv.second;
                stats["patterns"].push_back(item);
            }
        }

        std::string s = stats.dump(2);
        DWORD wr = 0;
        WriteFile(hPipe, s.data(), static_cast<DWORD>(s.size()), &wr, nullptr);
        FlushFileBuffers(hPipe);
        DisconnectNamedPipe(hPipe);
        CloseHandle(hPipe);
    }
}

// Обработчик сигналов завершения (Ctrl+C, закрытие консоли и тд)
BOOL WINAPI ConsoleHandler(DWORD sig) {
    if (sig == CTRL_C_EVENT || sig == CTRL_CLOSE_EVENT ||
        sig == CTRL_BREAK_EVENT || sig == CTRL_SHUTDOWN_EVENT) {
        g_running = false;
        if (g_listenSocket != INVALID_SOCKET)
            closesocket(g_listenSocket);
        return TRUE;
    }
    return FALSE;
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: server <config.json> <port>" << std::endl;
        return 1;
    }

    if (!loadConfig(argv[1])) return 1;

    SetConsoleCtrlHandler(ConsoleHandler, TRUE);

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "WSAStartup failed" << std::endl;
        return 1;
    }

    g_listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listenSocket == INVALID_SOCKET) {
        WSACleanup(); return 1;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(static_cast<u_short>(std::stoi(argv[2])));

    if (bind(g_listenSocket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "bind() failed: " << WSAGetLastError() << std::endl;
        closesocket(g_listenSocket); WSACleanup(); return 1;
    }

    listen(g_listenSocket, SOMAXCONN);
    std::cout << "Server listening on port " << argv[2] << std::endl;

    std::thread statsThread(statsPipeWorker);

    std::vector<std::thread> workers;
    while (g_running) {
        sockaddr_in ca{}; int cl = sizeof(ca);
        SOCKET clientSock = accept(g_listenSocket,
            reinterpret_cast<sockaddr*>(&ca), &cl);
        if (clientSock == INVALID_SOCKET) {
            if (!g_running) break;
            continue;
        }
        workers.emplace_back(handleClient, clientSock);
    }

    for (auto& t : workers)
        if (t.joinable()) t.join();

    g_running = false;
    if (statsThread.joinable()) statsThread.join();

    closesocket(g_listenSocket);
    WSACleanup();
    return 0;
}
