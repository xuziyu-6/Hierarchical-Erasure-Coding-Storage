cmake_minimum_required(VERSION 3.16)
project(agent_memory_ec_simgrid LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 直接手动指定 SimGrid 头文件和库
include_directories(
  ${CMAKE_CURRENT_SOURCE_DIR}/src/cpp
  /usr/include
)

link_directories(
  /usr/lib/x86_64-linux-gnu
)

add_executable(agent_memory_ec_sim
  src/cpp/main.cpp
  src/cpp/layout_loader.cpp
  src/cpp/rs_codec.cpp
  src/cpp/storage_node.cpp
  src/cpp/coordinator.cpp
  src/cpp/client.cpp
  src/cpp/failure_manager.cpp
  src/cpp/stats.cpp
)

target_link_libraries(agent_memory_ec_sim
  simgrid
)