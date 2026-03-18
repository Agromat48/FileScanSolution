// stats_tool.cpp утилита для отображения статистики обнаруженных угроз.

#include <windows.h>
#include <iostream>
#include <string>

#include "json.hpp"

using json = nlohmann::json;

static const char* PIPE_NAME = "\\\\.\\pipe\\ThreatStatsPipe";

int main() {
    // Подключение к Named Pipe
    HANDLE hPipe = CreateFileA(
        PIPE_NAME,
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr);

    if (hPipe == INVALID_HANDLE_VALUE) {
        std::cerr << "Cannot connect to server pipe. " << "Is server running? GLE=" << GetLastError() << std::endl;
        return 1;
    }

    // Отправка запроса
    const char* request = "GET\n";
    DWORD bytesWritten = 0;
    if (!WriteFile(hPipe, request, static_cast<DWORD>(strlen(request)),
        &bytesWritten, nullptr)) {
        std::cerr << "Failed to send request. GLE=" << GetLastError() << std::endl;
        CloseHandle(hPipe);
        return 1;
    }

    FlushFileBuffers(hPipe);

    // Получение статистики
    std::string resp;
    char buf[512];
    DWORD bytesRead = 0;
    while (ReadFile(hPipe, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0) {
        resp.append(buf, buf + bytesRead);
    }

    CloseHandle(hPipe);

    if (resp.empty()) {
        std::cerr << "Empty response from server" << std::endl;
        return 1;
    }

    // Вывод статистики
    try {
        json j = json::parse(resp);

        unsigned long long filesChecked = j.value("files_checked", 0ULL);
        std::cout << "=== Threat Detection Statistics ===" << std::endl;
        std::cout << "Files checked: " << filesChecked << std::endl;

        if (j.contains("patterns") && j["patterns"].is_array()) {
            std::cout << "Detected patterns:" << std::endl;

            if (j["patterns"].empty()) {
                std::cout << "  (none)" << std::endl;
            }
            else {
                for (const auto& item : j["patterns"]) {
                    std::cout << "  - " << item.value("name", "unknown")
                        << ": " << item.value("count", 0ULL)
                        << " detection(s)" << std::endl;
                }
            }
        }
    }
    catch (...) {
        std::cerr << "Failed to parse statistics JSON" << std::endl;
        return 1;
    }

    return 0;
}
