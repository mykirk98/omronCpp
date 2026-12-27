file(GLOB QML_TEST_SOURCES CONFIGURE_DEPENDS *.h *.cpp)
file(GLOB QML_TEST_FILES CONFIGURE_DEPENDS tst_*.qml)

qt_add_executable(vision_qml_tests ${QML_TEST_SOURCES})
# The tests save pictures of what they show, for a person to look at.
target_compile_definitions(vision_qml_tests PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    SCREENSHOT_FOLDER="${CMAKE_BINARY_DIR}/screenshots")
target_link_libraries(vision_qml_tests PRIVATE visionScreen visionScreenplugin visionTestSupport Qt6::QuickTest)

# Each file is a test of its own, so they run at the same time and each has its own time limit.
foreach(QML_TEST_FILE IN LISTS QML_TEST_FILES)
    get_filename_component(QML_TEST_NAME "${QML_TEST_FILE}" NAME_WE)
    add_test(NAME "vision_qml_tests.${QML_TEST_NAME}" COMMAND vision_qml_tests -input "${QML_TEST_FILE}")
    set_tests_properties("vision_qml_tests.${QML_TEST_NAME}" PROPERTIES TIMEOUT 120)
endforeach()
