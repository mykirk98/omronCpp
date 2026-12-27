file(GLOB INSPECTION_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionInspection STATIC ${INSPECTION_SOURCES})
target_include_directories(visionInspection PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# Named one by one because OpenCV_LIBS holds every module that was looked for,
# including those that only other folders may use.
target_link_libraries(visionInspection PUBLIC opencv_core opencv_imgproc)
