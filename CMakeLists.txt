cmake_minimum_required(VERSION 3.15)
project(FileScanSolution CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include_directories(${CMAKE_SOURCE_DIR}/external)

# Три исполняемых файла: сервер, клиент и утилита статистики
add_executable(server server.cpp)
add_executable(client client.cpp)
add_executable(stats_tool stats_tool.cpp)

if (WIN32)
  target_link_libraries(server ws2_32)
  target_link_libraries(client ws2_32)
endif()
