# What the tests of several folders share.
file(GLOB TEST_SUPPORT_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionTestSupport STATIC ${TEST_SUPPORT_SOURCES})
target_include_directories(visionTestSupport PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(visionTestSupport PUBLIC visionInspection GTest::gtest)
