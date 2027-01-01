cmake_minimum_required(VERSION 3.16)
project(libhantek_package_consumer LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(libhantek 0.1 CONFIG REQUIRED)

add_executable(package_consumer main.c)
target_link_libraries(package_consumer PRIVATE libhantek::hantek)
target_compile_options(package_consumer PRIVATE -Wall -Wextra -Wpedantic)

enable_testing()
add_test(NAME package_consumer COMMAND package_consumer)
