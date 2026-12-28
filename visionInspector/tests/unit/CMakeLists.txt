include(GoogleTest)

# Relative paths, so the filter sees only the folders below this one.
file(GLOB_RECURSE UNIT_TEST_SOURCES
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    CONFIGURE_DEPENDS *_test.cpp)
# The tests of the screen need Qt, so that folder builds its own executable.
list(FILTER UNIT_TEST_SOURCES EXCLUDE REGEX "^screen/")

add_executable(vision_unit_tests ${UNIT_TEST_SOURCES})
target_link_libraries(vision_unit_tests PRIVATE visionStorage visionSystem visionLight visionTestSupport GTest::gmock_main)
# The limit is there to end a test that hangs, not one that is slow on a busy computer.
gtest_discover_tests(vision_unit_tests PROPERTIES TIMEOUT 120)
