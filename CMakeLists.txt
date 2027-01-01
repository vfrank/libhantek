cmake_minimum_required(VERSION 3.16)

project(libhantek VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(PkgConfig REQUIRED)

pkg_check_modules(
    LIBHANTEK_LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0
)

add_library(hantek STATIC
    src/hantek.c
    src/hantek_error.c
    src/transport_usb.c
    src/protocol.c
    src/hardware.c
    src/calibration.c
    src/config.c
    src/acquisition.c
    src/scaling.c
    src/statistics.c
    src/vertical_calibration.c
    src/calibration_csv.c
    src/zero_measurement.c
    src/zero_correction.c
    src/zero_csv.c
    src/calibration_fingerprint.c
)

# Use the same target name in this project and in external consumers.
add_library(libhantek::hantek ALIAS hantek)

target_include_directories(hantek
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/libhantek>
    PRIVATE src
)

target_link_libraries(hantek
    PRIVATE PkgConfig::LIBHANTEK_LIBUSB
    m
)

target_compile_options(hantek PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

# Install only the public library API; examples and tests are not installed.
set(LIBHANTEK_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/libhantek")

install(TARGETS hantek
    EXPORT libhantekTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)

install(FILES
    include/hantek.h
    include/hantek_types.h
    include/hantek_error.h
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/libhantek"
)

configure_package_config_file(
    cmake/libhantekConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/libhantekConfig.cmake"
    INSTALL_DESTINATION "${LIBHANTEK_CMAKE_INSTALL_DIR}"
)

# While the library is at version 0.x, don't imply compatibility
# across minor versions.
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/libhantekConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMinorVersion
)

install(EXPORT libhantekTargets
    FILE libhantekTargets.cmake
    NAMESPACE libhantek::
    DESTINATION "${LIBHANTEK_CMAKE_INSTALL_DIR}"
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/libhantekConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/libhantekConfigVersion.cmake"
    DESTINATION "${LIBHANTEK_CMAKE_INSTALL_DIR}"
)

# Development builds can be consumed without installing anything:
# -Dlibhantek_DIR=/path/to/libhantek/build
export(EXPORT libhantekTargets
    FILE "${CMAKE_CURRENT_BINARY_DIR}/libhantekTargets.cmake"
    NAMESPACE libhantek::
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
    PkgConfig::LIBHANTEK_LIBUSB
)

add_executable(capture
    examples/capture.c
)

target_include_directories(capture PRIVATE
   src
)

target_link_libraries(capture PRIVATE
    hantek
    PkgConfig::LIBHANTEK_LIBUSB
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
    PkgConfig::LIBHANTEK_LIBUSB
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
target_sources(test_device PRIVATE
    tests/device_fixture.c
    src/transport_mock.c
)
target_include_directories(test_device PRIVATE src)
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

target_link_libraries(simple_capture PRIVATE hantek m)

target_compile_options(simple_capture PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_executable(test_scaling
    tests/test_scaling.c
)

target_include_directories(test_scaling PRIVATE src)

target_link_libraries(test_scaling PRIVATE hantek m)

target_compile_options(test_scaling PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

add_test(NAME test_scaling COMMAND test_scaling)

add_executable(characterize_offset
    examples/characterize_offset.c
)

target_link_libraries(characterize_offset
    PRIVATE hantek m
)

target_compile_options(characterize_offset
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(test_vertical_calibration
    tests/test_vertical_calibration.c
)

target_include_directories(test_vertical_calibration
    PRIVATE src
)

target_link_libraries(test_vertical_calibration
    PRIVATE hantek m
)

target_compile_options(test_vertical_calibration
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME vertical_calibration
    COMMAND test_vertical_calibration
)

add_executable(test_calibration_csv
    tests/test_calibration_csv.c
)

target_include_directories(test_calibration_csv
    PRIVATE src
)

target_link_libraries(test_calibration_csv
    PRIVATE hantek m
)

target_compile_options(test_calibration_csv
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME calibration_csv
    COMMAND test_calibration_csv
)

add_executable(check_calibration
    examples/check_calibration.c
)

target_include_directories(check_calibration
    PRIVATE src
)

target_link_libraries(check_calibration
    PRIVATE hantek m
)

target_compile_options(check_calibration
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(validate_offset
    examples/validate_offset.c
)

target_link_libraries(validate_offset
    PRIVATE hantek m
)

target_compile_options(validate_offset
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(validate_offset_full
    examples/validate_offset_full.c
)

target_include_directories(validate_offset_full
    PRIVATE src
)

target_link_libraries(validate_offset_full
    PRIVATE hantek m
)

target_compile_options(validate_offset_full
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(characterize_drift
    examples/characterize_drift.c
)

target_link_libraries(characterize_drift
    PRIVATE hantek m
)

target_compile_options(characterize_drift
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(test_zero_correction
    tests/test_zero_correction.c
)

target_include_directories(test_zero_correction
    PRIVATE src
)

target_link_libraries(test_zero_correction
    PRIVATE hantek m
)

target_compile_options(test_zero_correction
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME zero_correction
    COMMAND test_zero_correction
)

add_executable(validate_zero
    examples/validate_zero.c
)

target_link_libraries(validate_zero
    PRIVATE hantek m
)

target_compile_options(validate_zero
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(test_statistics
    tests/test_statistics.c
)

target_include_directories(test_statistics
    PRIVATE src
)

target_link_libraries(test_statistics
    PRIVATE hantek m
)

target_compile_options(test_statistics
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME statistics
    COMMAND test_statistics
)

add_executable(test_zero_measurement
    tests/test_zero_measurement.c
)

target_include_directories(test_zero_measurement
    PRIVATE src
)

target_link_libraries(test_zero_measurement PRIVATE hantek m)

target_compile_options(test_zero_measurement
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME zero_measurement
    COMMAND test_zero_measurement
)

add_executable(quick_zero examples/quick_zero.c)
target_link_libraries(quick_zero PRIVATE hantek m)
target_compile_options(quick_zero PRIVATE -Wall -Wextra -Wpedantic)

add_executable(validate_quick_zero examples/validate_quick_zero.c)
target_link_libraries(validate_quick_zero PRIVATE hantek m)
target_compile_options(validate_quick_zero PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(validate_quick_zero PRIVATE src)

add_executable(test_zero_csv tests/test_zero_csv.c)
target_include_directories(test_zero_csv PRIVATE src)
target_link_libraries(test_zero_csv PRIVATE hantek m)
target_compile_options(test_zero_csv PRIVATE -Wall -Wextra -Wpedantic)
add_test( NAME test_zero_csv COMMAND test_zero_csv)

add_executable(validate_zero_persistence examples/validate_zero_persistence.c)
target_include_directories(validate_zero_persistence PRIVATE src)
target_link_libraries(validate_zero_persistence PRIVATE hantek m)
target_compile_options(validate_zero_persistence PRIVATE -Wall -Wextra -Wpedantic)

add_executable(test_calibration_fingerprint tests/test_calibration_fingerprint.c)
target_include_directories(test_calibration_fingerprint PRIVATE src)
target_link_libraries(test_calibration_fingerprint PRIVATE hantek m)
target_compile_options(test_calibration_fingerprint PRIVATE -Wall -Wextra -Wpedantic)
add_test( NAME calibration_fingerprint COMMAND test_calibration_fingerprint)

add_executable(test_error tests/test_error.c)
target_link_libraries(test_error PRIVATE hantek)
target_compile_options(test_error PRIVATE -Wall -Wextra -Wpedantic)
add_test( NAME error COMMAND test_error)

add_executable(characterize_zero
    examples/characterize_zero.c
)
target_include_directories(characterize_zero
    PRIVATE src
)
target_link_libraries(characterize_zero
    PRIVATE hantek m
)
target_compile_options(characterize_zero
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(full_zero examples/full_zero.c)

target_link_libraries(full_zero PRIVATE hantek m)

target_compile_options(full_zero
    PRIVATE -Wall -Wextra -Wpedantic
)

add_executable(validate_full_zero
    examples/validate_full_zero.c
)

target_link_libraries(validate_full_zero
    PRIVATE hantek m
)

target_compile_options(validate_full_zero
    PRIVATE -Wall -Wextra -Wpedantic
)

