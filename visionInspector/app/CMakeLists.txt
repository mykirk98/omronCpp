# Only macOS makes an app bundle of it, and it is a plain executable elsewhere.
qt_add_executable(VisionInspector MACOSX_BUNDLE main.cpp)
set_target_properties(VisionInspector PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")
target_link_libraries(VisionInspector PRIVATE visionStorage visionSystem visionScreen visionScreenplugin)
