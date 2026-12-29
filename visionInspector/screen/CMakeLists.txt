file(GLOB SCREEN_SOURCES CONFIGURE_DEPENDS *.h *.cpp)
file(GLOB SCREEN_QML_FILES
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    CONFIGURE_DEPENDS qml/*.qml)

# Put the QML files at the top of the module, not in a folder named qml.
foreach(QML_FILE IN LISTS SCREEN_QML_FILES)
    get_filename_component(QML_FILE_NAME "${QML_FILE}" NAME)
    set_source_files_properties("${QML_FILE}" PROPERTIES QT_RESOURCE_ALIAS "${QML_FILE_NAME}")
endforeach()
# Theme.qml is one object for all files. Qt wants to be told so here as well.
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_library(visionScreen STATIC)
# An executable that shows the QML files also links visionScreenplugin, which this makes.
qt_add_qml_module(visionScreen
    URI VisionInspector
    VERSION 1.0
    SOURCES ${SCREEN_SOURCES}
    QML_FILES ${SCREEN_QML_FILES})
# Run moc again after every configure. Make only watches the files of the last run, so a class with Q_OBJECT that is added later would get no generated code.
file(REMOVE "${CMAKE_CURRENT_BINARY_DIR}/visionScreen_autogen/timestamp")
target_include_directories(visionScreen PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(visionScreen PUBLIC visionUsecase visionCameraUsecase Qt6::Quick)
