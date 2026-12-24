cmake_minimum_required(VERSION 3.16)
project(asio_dedicated_server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Asio and Boost.System are header-only, so only the Boost headers are needed.
find_package(Boost 1.70 REQUIRED)
find_package(Threads REQUIRED)

add_library(common INTERFACE)
target_link_libraries(common INTERFACE Boost::boost Threads::Threads)
if(MSVC)
  target_compile_options(common INTERFACE /W3)
else()
  target_compile_options(common INTERFACE -Wall -Wextra)
endif()
if(WIN32)
  # Target Windows 10+, and link Winsock explicitly for non-MSVC toolchains.
  target_compile_definitions(common INTERFACE _WIN32_WINNT=0x0A00 NOMINMAX)
  target_link_libraries(common INTERFACE ws2_32 mswsock)
endif()

add_executable(server src/main.cpp src/session.cpp src/world.cpp)
target_link_libraries(server PRIVATE common)

add_executable(client src/client.cpp)
target_link_libraries(client PRIVATE common)
