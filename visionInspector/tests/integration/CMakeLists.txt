include(GoogleTest)

# Relative paths, so the filter sees only the folders below this one.
file(GLOB_RECURSE INTEGRATION_TEST_SOURCES
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    CONFIGURE_DEPENDS *_test.cpp)
# The tests of the screen need Qt, so that folder builds its own executable.
list(FILTER INTEGRATION_TEST_SOURCES EXCLUDE REGEX "^screen/")

add_executable(vision_integration_tests ${INTEGRATION_TEST_SOURCES})
target_link_libraries(vision_integration_tests PRIVATE visionStorage visionTestSupport GTest::gmock_main)
# The limit is there to end a test that hangs, not one that is slow on a busy computer.
gtest_discover_tests(vision_integration_tests TEST_FILTER "-CMetalNutAcceptanceTest.*" PROPERTIES TIMEOUT 120)

# One entry for all tests of this suite, because each process makes the same
# reference again. It uses every processor core, so nothing else runs meanwhile.
add_test(NAME CMetalNutAcceptanceTest COMMAND vision_integration_tests "--gtest_filter=CMetalNutAcceptanceTest.*")
set_tests_properties(CMetalNutAcceptanceTest PROPERTIES
    TIMEOUT 600
    RUN_SERIAL TRUE
    SKIP_REGULAR_EXPRESSION "\\[  SKIPPED \\]")
