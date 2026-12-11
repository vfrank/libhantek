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
    src/hantek.c
    src/transport_usb.c
    src/protocol.c
    src/hardware.c
    src/calibration.c
    src/config.c
    src/acquisition.c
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

target_include_directories(reset PRIVATE
    src
)

target_link_libraries(reset PRIVATE
    hantek
    PkgConfig::LIBUSB
)

add_executable(capture
    examples/capture.c
)

target_include_directories(capture PRIVATE
   src
)

target_link_libraries(capture PRIVATE
    hantek
    PkgConfig::LIBUSB
    m
)

target_compile_options(capture PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_include_directories(test_transport PRIVATE
    src
)

target_link_libraries(test_transport PRIVATE
    hantek
    PkgConfig::LIBUSB
)

enable_testing()

add_executable(test_protocol
    tests/test_protocol.c
    src/transport_mock.c
)

target_include_directories(test_protocol PRIVATE src)

target_link_libraries(test_protocol PRIVATE hantek)

target_compile_options(test_protocol PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_test(
    NAME protocol
    COMMAND test_protocol
)

add_executable(test_configure
    tests/test_configure.c
    src/transport_mock.c
)

target_include_directories(test_configure PRIVATE src)

target_link_libraries(test_configure PRIVATE hantek)

target_compile_options(test_configure PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_test(
    NAME configure
    COMMAND test_configure
)

add_executable(test_acquisition
    tests/test_acquisition.c
    src/transport_mock.c
)

target_include_directories(test_acquisition PRIVATE
    src
)

target_link_libraries(test_acquisition PRIVATE
    hantek
)

target_compile_options(test_acquisition PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_test(
    NAME test_acquisition
    COMMAND test_acquisition
)

add_executable(test_device
    tests/test_device.c
)

target_link_libraries(test_device PRIVATE hantek)

target_compile_options(test_device PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_test(NAME test_device COMMAND test_device)

add_executable(test_open
    examples/test_open.c
)

target_link_libraries(test_open PRIVATE hantek)

target_compile_options(test_open PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_executable(simple_capture
    examples/simple_capture.c
)

target_link_libraries(simple_capture PRIVATE hantek)

target_compile_options(simple_capture PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

