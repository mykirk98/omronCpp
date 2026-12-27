include(GoogleTest)

file(GLOB SCREEN_TEST_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

qt_add_executable(vision_screen_tests ${SCREEN_TEST_SOURCES})
# ScreenTestMain.cpp has the main function, so gmock_main is not linked.
target_link_libraries(vision_screen_tests PRIVATE visionScreen visionTestSupport GTest::gmock)
gtest_discover_tests(vision_screen_tests PROPERTIES TIMEOUT 30)
