# Only macOS makes an app bundle of it, and it is a plain executable elsewhere.
qt_add_executable(VisionInspector MACOSX_BUNDLE main.cpp VisionInspector.icns)
set_target_properties(VisionInspector PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")
set_source_files_properties(VisionInspector.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_link_libraries(VisionInspector PRIVATE visionStorage visionSystem visionLight visionScreen visionScreenplugin)

# Both files define the function in CameraWiring.h, whose result tells main.cpp whether the program can use cameras.
if(TARGET visionCamera)
    target_sources(VisionInspector PRIVATE CameraWiring.cpp)
    target_link_libraries(VisionInspector PRIVATE visionCamera)
else()
    target_sources(VisionInspector PRIVATE NoCameraWiring.cpp)
endif()
