include(GoogleTest)

# Relative paths, so the filter sees only the folders below this one.
file(GLOB_RECURSE INTEGRATION_TEST_SOURCES
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    CONFIGURE_DEPENDS *_test.cpp)
# The tests of the screen need Qt, so that folder builds its own executable.
list(FILTER INTEGRATION_TEST_SOURCES EXCLUDE REGEX "^screen/")

add_executable(vision_integration_tests ${INTEGRATION_TEST_SOURCES})
target_link_libraries(vision_integration_tests PRIVATE visionStorage visionLight visionTestSupport GTest::gmock_main)
# app/Launch_test.cpp starts the program itself, which can use cameras only when the camera code was built.
target_compile_definitions(vision_integration_tests PRIVATE
    VISION_INSPECTOR_FILE="$<TARGET_FILE:VisionInspector>"
    CAMERA_SDK_TEXT="$<IF:$<TARGET_EXISTS:deviceCamera>,true,false>")
add_dependencies(vision_integration_tests VisionInspector)
# The limit is there to end a test that hangs, not one that is slow on a busy computer.
gtest_discover_tests(vision_integration_tests TEST_FILTER "-CMetalNutAcceptanceTest.*:CMetalNutDatasetModeTest.*" PROPERTIES TIMEOUT 120)

# The suites that need the MVTec AD dataset. Each has one entry for all its tests,
# because each process makes the same reference again. They use every processor
# core, so nothing else runs meanwhile.
foreach(DATASET_SUITE CMetalNutAcceptanceTest CMetalNutDatasetModeTest)
    add_test(NAME ${DATASET_SUITE} COMMAND vision_integration_tests "--gtest_filter=${DATASET_SUITE}.*")
    set_tests_properties(${DATASET_SUITE} PROPERTIES
        TIMEOUT 600
        RUN_SERIAL TRUE
        SKIP_REGULAR_EXPRESSION "\\[  SKIPPED \\]")
endforeach()
