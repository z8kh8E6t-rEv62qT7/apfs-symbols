cmake_minimum_required(VERSION 3.20)

project(apfs_poc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(apfs-poc
    src/main.cpp
    src/command.cpp
    src/json.cpp
    src/probe.cpp
)

target_compile_options(apfs-poc PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(apfs-poc PRIVATE
    "-framework CoreFoundation"
    "-framework IOKit"
)
