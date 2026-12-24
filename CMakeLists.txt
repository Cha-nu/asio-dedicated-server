cmake_minimum_required(VERSION 3.16)
project(asio_dedicated_server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Boost 1.70 REQUIRED COMPONENTS system)
find_package(Threads REQUIRED)

add_compile_options(-Wall -Wextra)

add_executable(server src/main.cpp src/session.cpp src/world.cpp)
target_link_libraries(server PRIVATE Boost::system Threads::Threads)

add_executable(client src/client.cpp)
target_link_libraries(client PRIVATE Boost::system Threads::Threads)
