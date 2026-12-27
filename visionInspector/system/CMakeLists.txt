file(GLOB SYSTEM_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionSystem STATIC ${SYSTEM_SOURCES})
target_include_directories(visionSystem PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(visionSystem PUBLIC visionUsecase spdlog::spdlog)
