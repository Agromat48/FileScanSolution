```markdown
# FileScanSolution

Консольные приложения для проверки файлов на вредоносные паттерны.
Написано на C++17 для Windows, сборка через CMake.

## Приложения

- **server** — TCP-сервер, проверяет файлы по паттернам из конфига и ведёт статистику
- **client** — отправляет файл серверу и выводит результат проверки
- **stats_tool** — запрашивает статистику у сервера через Named Pipe

## Технологии

| Задача | Решение |
|---|---|
| Сеть (клиент ↔ сервер) | WinSock2 (системная библиотека) |
| IPC (сервер ↔ утилита) | Windows Named Pipe |
| Формат конфига и статистики | JSON (nlohmann::json) |
| Сборка | CMake |
| Стандарт | C++17 |

## Структура проекта

```
FileScanSolution/
  external/
    json.hpp        # nlohmann::json (single header)
  server.cpp        # TCP-сервер
  client.cpp        # TCP-клиент
  stats_tool.cpp    # утилита статистики
  CMakeLists.txt    # сборка
  config.json       # паттерны для проверки
```

## Зависимости

- Windows (WinSock2, Named Pipe)
- CMake 3.15+
- MSVC с поддержкой C++17
- [nlohmann::json](https://github.com/nlohmann/json) — положи `json.hpp` в папку `external/`

## Сборка

Открой папку проекта в Visual Studio — она автоматически подхватит CMakeLists.txt.

Или через командную строку (Developer Command Prompt):

```bat
mkdir build
cd build
cmake .. -G "NMake Makefiles"
cmake --build .
```

## Запуск

### 1. Запусти сервер
```bat
server.exe config.json 9000
```

### 2. Отправь файл на проверку
```bat
client.exe myfile.txt 9000
```

Пример вывода:
```
Result: INFECTED
Total matches: 2
Detected patterns:
  - TestVirus: 1 match(es)
  - MalwareSample: 1 match(es)
```

### 3. Посмотри статистику
```bat
stats_tool.exe
```

Пример вывода:
```
=== Threat Detection Statistics ===
Files checked: 5
Detected patterns:
  - TestVirus: 3 detection(s)
  - MalwareSample: 1 detection(s)
```

## Формат config.json

```json
{
  "patterns": [
    { "name": "EICAR",         "value": "X5O!P%@AP" },
    { "name": "TestVirus",     "value": "virus" },
    { "name": "MalwareSample", "value": "malware" }
  ]
}
```

## Протокол клиент ↔ сервер

- Клиент → Сервер: `[4 байта длины, big-endian]` + `[содержимое файла]`
- Сервер → Клиент: `[4 байта длины, big-endian]` + `[JSON-результат]`

## Завершение сервера

Нажми `Ctrl+C` — сервер аккуратно закроет все соединения и дождётся завершения всех потоков.
```