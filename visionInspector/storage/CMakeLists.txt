file(GLOB STORAGE_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionStorage STATIC ${STORAGE_SOURCES})
target_include_directories(visionStorage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# The file formats stay inside, so no header of this folder names OpenCV's codecs or Qt.
target_link_libraries(visionStorage
    PUBLIC visionUsecase visionCameraUsecase
    PRIVATE opencv_imgcodecs Qt6::Core)
