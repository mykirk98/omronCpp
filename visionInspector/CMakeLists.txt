# The inspection program. Built from the repository root only, which also sets
# the C++ standard and provides GoogleTest.
#
# Each folder below is one target, and the folder is that target's include path.
# A folder collects its own source files, so adding a file changes no CMake file.
find_package(OpenCV REQUIRED COMPONENTS core imgproc)

add_subdirectory(inspection)
add_subdirectory(usecase)
add_subdirectory(tests/support)
add_subdirectory(tests/unit)
