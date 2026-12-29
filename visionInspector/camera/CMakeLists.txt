file(GLOB CAMERA_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionCamera STATIC ${CAMERA_SOURCES})
target_include_directories(visionCamera PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# The camera code stays inside, so the program cannot include it or the headers of the camera SDK.
target_link_libraries(visionCamera
    PUBLIC visionCameraUsecase
    PRIVATE deviceCamera)
