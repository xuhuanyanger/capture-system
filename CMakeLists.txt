cmake_minimum_required(VERSION 3.20)
project(capture_system LANGUAGES C)

option(BUILD_CAPTURE_RUNTIME "Build the C++ simulation runtime" ON)
if(BUILD_CAPTURE_RUNTIME)
    enable_language(CXX)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/config/protocol/simulation.json")
    file(READ "${PROJECT_SOURCE_DIR}/config/protocol/simulation.json" SIMULATION_PROTOCOL)
    string(JSON SIMULATION_FORMAT GET "${SIMULATION_PROTOCOL}" format)
    string(JSON FRAME_RECORD_FILE GET "${SIMULATION_PROTOCOL}" frame_record_file)
    string(JSON MANIFEST_FILE GET "${SIMULATION_PROTOCOL}" manifest_file)
    string(JSON SIMULATION_COMPLETE_FILE GET "${SIMULATION_PROTOCOL}" simulation_complete_file)
    configure_file(cmake/templates/runtime_protocol.h.in
        "${CMAKE_BINARY_DIR}/generated/common/runtime_protocol.h" @ONLY)
    find_package(Threads REQUIRED)
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
endif()

option(BUILD_SHARED_LIBS "Build capture libraries as shared libraries" OFF)
option(BUILD_MPP_ENCODER "Build Rockchip MPP dependency and hardware validation tools" OFF)
option(BUILD_BLUETOOTH_PROVISIONER "Build the BlueZ Wi-Fi provisioning service" OFF)
if(BUILD_MPP_ENCODER)
    if(NOT BUILD_CAPTURE_RUNTIME)
        message(FATAL_ERROR "BUILD_MPP_ENCODER requires BUILD_CAPTURE_RUNTIME=ON")
    endif()
    include(cmake/dependencies/rockchip_mpp.cmake)
endif()
if(BUILD_BLUETOOTH_PROVISIONER)
    if(NOT BUILD_CAPTURE_RUNTIME)
        message(FATAL_ERROR "BUILD_BLUETOOTH_PROVISIONER requires BUILD_CAPTURE_RUNTIME=ON")
    endif()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
endif()

set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

include(CTest)
option(BUILD_WIFI_TIME_TOOLS "Build Linux Wi-Fi timing diagnostics" OFF)
option(BUILD_IMU_SAMPLE_TESTS "Build IMU sample tests (legacy option)" OFF)
if(BUILD_IMU_SAMPLE_TESTS)
    enable_testing()
endif()
if(BUILD_WIFI_TIME_TOOLS)
    add_subdirectory(tools/debug/wifi_time)
endif()
add_subdirectory(src)
if(BUILD_TESTING OR BUILD_IMU_SAMPLE_TESTS)
    add_subdirectory(tests/unit/imu_manager)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME config_example COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tools/selfcheck/validate_config.py"
        "${PROJECT_SOURCE_DIR}/config/examples/capture.example.json" --allow-incomplete)
    add_test(NAME config_validator COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/unit/common/test_config_validation.py")
endif()

if(BUILD_CAPTURE_RUNTIME AND BUILD_TESTING)
    add_subdirectory(tests/unit/runtime)
    add_subdirectory(tests/unit/camera_manager)
    add_test(NAME capture_runtime_integration COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/integration/test_capture_runtime.py"
        "$<TARGET_FILE:capture-service>")
    set_tests_properties(capture_runtime_integration PROPERTIES TIMEOUT 30)
endif()

if(BUILD_MPP_ENCODER AND BUILD_TESTING)
    add_subdirectory(tests/unit/encoder)
    add_test(NAME board_video_cli COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/integration/test_board_cli.py"
        "$<TARGET_FILE:capture-video>")
endif()

if(BUILD_BLUETOOTH_PROVISIONER)
    if(BUILD_TESTING)
        add_subdirectory(tests/unit/bluetooth_manager)
    endif()
endif()
