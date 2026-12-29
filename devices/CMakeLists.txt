cmake_minimum_required(VERSION 3.25)

# Built from the repository root, or on its own from this directory.
project(devices LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# clang-tidy reads the compile flags from build/compile_commands.json.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(WITHOUT_CAMERA_SDK "Build as if the camera SDK were not installed" OFF)

# Sentech SDK (StApi + GenICam). The directory layout follows the SDK's own
# sample build: <SDK>/Sample/C++/CMakeLists.txt.in
if(APPLE)
    set(SENTECH_SDK_ROOT "/Library/Frameworks/SentechSDK.framework" CACHE PATH "Sentech SDK root directory")
    set(SENTECH_INCLUDE_DIR "${SENTECH_SDK_ROOT}/Headers")
    set(SENTECH_LIBRARY_DIR "${SENTECH_SDK_ROOT}/Libraries")
elseif(UNIX)
    set(SENTECH_SDK_ROOT "$ENV{STAPI_ROOT_PATH}" CACHE PATH "Sentech SDK root directory")
    set(SENTECH_INCLUDE_DIR "${SENTECH_SDK_ROOT}/include")
    set(SENTECH_LIBRARY_DIR "${SENTECH_SDK_ROOT}/lib")
else()
    message(FATAL_ERROR "Only macOS and Linux are configured in this file.")
endif()

# One library per folder. The folder is also the include path of its library, so
# the light code cannot include the camera code.
add_library(deviceLight STATIC
    light/LCP100DC.cpp
    light/LCP24100SS.cpp
    light/LightFactory.cpp
    light/LightManager.cpp
    light/SerialPort.cpp
)
target_include_directories(deviceLight PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/light")

# Without the SDK, only what does not need it is built: there is no deviceCamera
# target, and the code below checks for that target.
if(WITHOUT_CAMERA_SDK)
    message(STATUS "Skipping the camera code, its tests and captureConsole: WITHOUT_CAMERA_SDK is ON.")
elseif(NOT EXISTS "${SENTECH_INCLUDE_DIR}/StApi/StApi_TL.h")
    message(WARNING
        "Skipping the camera code, its tests and captureConsole: "
        "Sentech SDK not found at '${SENTECH_SDK_ROOT}'. "
        "To build them, install it, or pass -DSENTECH_SDK_ROOT=<path>.")
else()
    foreach(lib StApi_TL StApi_IP)
        find_library(SENTECH_${lib}_LIBRARY ${lib}
            PATHS "${SENTECH_LIBRARY_DIR}" NO_DEFAULT_PATH REQUIRED)
    endforeach()
    foreach(lib GCBase GenApi)
        find_library(SENTECH_${lib}_LIBRARY ${lib}
            PATHS "${SENTECH_LIBRARY_DIR}/GenICam" NO_DEFAULT_PATH REQUIRED)
    endforeach()

    add_library(Sentech::StApi INTERFACE IMPORTED)
    target_include_directories(Sentech::StApi INTERFACE
        "${SENTECH_INCLUDE_DIR}/StApi"
        "${SENTECH_INCLUDE_DIR}/GenICam")
    target_link_libraries(Sentech::StApi INTERFACE
        "${SENTECH_StApi_TL_LIBRARY}"
        "${SENTECH_StApi_IP_LIBRARY}"
        "${SENTECH_GCBase_LIBRARY}"
        "${SENTECH_GenApi_LIBRARY}")
    if(UNIX AND NOT APPLE)
        # RPATH instead of RUNPATH, so the path also applies to the SDK's own
        # dependencies (same flag as the SDK samples).
        target_link_options(Sentech::StApi INTERFACE -Wl,--disable-new-dtags)
    endif()

    # libStApi_TL carries no search path of its own, so the GenICam libraries it
    # depends on are found through the RPATH of each executable.
    set(CMAKE_BUILD_RPATH "${SENTECH_LIBRARY_DIR};${SENTECH_LIBRARY_DIR}/GenICam")

    find_package(OpenCV REQUIRED COMPONENTS core imgproc)
    find_package(Threads REQUIRED)
    include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Spdlog.cmake")

    add_library(deviceCamera STATIC
        camera/CameraConnection.cpp
        camera/CameraHub.cpp
        camera/GigECamera.cpp
        camera/GigEManager.cpp
        camera/GigEUtil.cpp
        camera/ImageProcess.cpp
        camera/ImageSaverThreadPool.cpp
        camera/LinkSpeed.cpp
        camera/NodeMapUtil.cpp
    )
    target_include_directories(deviceCamera PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/camera")
    target_include_directories(deviceCamera SYSTEM PUBLIC ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(deviceCamera PUBLIC
        Sentech::StApi
        ${OpenCV_LIBS}
        spdlog::spdlog
        Threads::Threads)

    add_executable(captureConsole
        app/HomePath.cpp
        app/main.cpp)
    target_link_libraries(captureConsole PRIVATE deviceCamera)
endif()

# Tests: GoogleTest, run through CTest.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/GoogleTest.cmake")

enable_testing()
include(GoogleTest)

add_executable(unit_tests
    app/HomePath.cpp
    tests/unit/app/HomePath_test.cpp
    tests/unit/light/LightFactory_test.cpp)
target_include_directories(unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/app")
target_link_libraries(unit_tests PRIVATE deviceLight GTest::gmock_main)
if(TARGET deviceCamera)
    target_sources(unit_tests PRIVATE
        tests/unit/camera/CameraConnection_test.cpp
        tests/unit/camera/CameraHub_test.cpp
        tests/unit/camera/CapturedLog.cpp
        tests/unit/camera/FakeCamera.cpp
        tests/unit/camera/FakeSystem.cpp
        tests/unit/camera/GigECamera_test.cpp
        tests/unit/camera/GigEManager_test.cpp
        tests/unit/camera/GigEUtil_test.cpp
        tests/unit/camera/ImageFolder.cpp
        tests/unit/camera/ImageProcess_test.cpp
        tests/unit/camera/ImageSaverThreadPool_test.cpp
        tests/unit/camera/LinkSpeed_test.cpp
        tests/unit/camera/NodeMapUtil_test.cpp)
    target_link_libraries(unit_tests PRIVATE deviceCamera)
endif()
gtest_discover_tests(unit_tests PROPERTIES TIMEOUT 30)

# These tests talk to a serial device that the operating system simulates.
add_executable(integration_tests
    tests/integration/light/FakeSerialDevice.cpp
    tests/integration/light/LCP100DCAdapter_test.cpp
    tests/integration/light/LCP100DC_test.cpp
    tests/integration/light/LCP24100SSAdapter_test.cpp
    tests/integration/light/LCP24100SS_test.cpp
    tests/integration/light/SerialPort_test.cpp)
target_link_libraries(integration_tests PRIVATE deviceLight GTest::gmock_main)
gtest_discover_tests(integration_tests PROPERTIES TIMEOUT 30)
