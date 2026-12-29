file(GLOB CAMERA_USECASE_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionCameraUsecase STATIC ${CAMERA_USECASE_SOURCES})
target_include_directories(visionCameraUsecase PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(visionCameraUsecase PUBLIC visionUsecase)
