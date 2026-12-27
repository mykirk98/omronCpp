cmake_minimum_required(VERSION 3.25)

project(omronCpp LANGUAGES CXX)

# CMake does not optimize unless a build type is given.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type, such as Debug or RelWithDebInfo" FORCE)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# clang-tidy reads the compile flags from build/compile_commands.json.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(WITHOUT_CAMERA_SDK "Build as if the camera SDK were not installed" OFF)

enable_testing()
include(cmake/GoogleTest.cmake)
# Here as well, because devices/ needs it only where the camera SDK is installed.
include(cmake/Spdlog.cmake)

add_subdirectory(devices)
add_subdirectory(visionInspector)
