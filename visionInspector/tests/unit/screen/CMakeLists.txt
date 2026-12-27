include(GoogleTest)

file(GLOB SCREEN_TEST_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

qt_add_executable(vision_screen_tests ${SCREEN_TEST_SOURCES})
# visionScreenplugin registers the types that `import VisionInspector` gives.
# ScreenTestMain.cpp has the main function, so gmock_main is not linked.
target_link_libraries(vision_screen_tests PRIVATE visionScreen visionScreenplugin visionTestSupport GTest::gmock)
# The limit is there to end a test that hangs, not one that is slow on a busy computer.
gtest_discover_tests(vision_screen_tests PROPERTIES TIMEOUT 120)
