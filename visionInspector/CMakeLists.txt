# The inspection program. Built from the repository root only, which also sets
# the C++ standard and provides GoogleTest and spdlog.
#
# Each folder below is one target, and the folder is that target's include path.
# A folder collects its own source files, so adding a file changes no CMake file.
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)
find_package(Qt6 REQUIRED COMPONENTS Core Quick QuickTest)

add_subdirectory(inspection)
add_subdirectory(usecase)
add_subdirectory(cameraUsecase)
add_subdirectory(storage)
add_subdirectory(system)
add_subdirectory(light)
# devices/ makes deviceCamera only when the camera SDK is there.
if(TARGET deviceCamera)
    add_subdirectory(camera)
endif()
add_subdirectory(tests/support)
add_subdirectory(tests/unit)
add_subdirectory(tests/integration)

# This turns on Qt's code generators for every folder that follows, so the
# folders that do not use them stay above. The language is that of the window,
# and macOS shows its own dialogs in the program in the same one.
qt_standard_project_setup(REQUIRES 6.8 I18N_SOURCE_LANGUAGE ko)
# qmllint finds the module only in a folder path that ends in the module's name.
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml")
add_subdirectory(screen)
add_subdirectory(app)
add_subdirectory(tests/unit/screen)
add_subdirectory(tests/integration/screen)
