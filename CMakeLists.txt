cmake_minimum_required(VERSION 3.16)

project(libhantek VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)

pkg_check_modules(
    LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0
)

add_library(hantek STATIC
    src/transport_usb.c
    src/protocol.c
    src/hardware.c
    src/calibration.c
    src/config.c
)

target_include_directories(hantek
    PUBLIC include
    PRIVATE src
)

target_link_libraries(hantek
    PRIVATE PkgConfig::LIBUSB
    m
)

target_compile_options(hantek PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_executable(test_transport
    examples/test_transport.c
)

add_executable(reset
    examples/reset.c
)

target_include_directories(test_transport PRIVATE
    src
)

target_include_directories(reset PRIVATE
    src
)

target_link_libraries(test_transport PRIVATE
    hantek
    PkgConfig::LIBUSB
)

target_link_libraries(reset PRIVATE
    hantek
    PkgConfig::LIBUSB
)

