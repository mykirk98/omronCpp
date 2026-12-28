file(GLOB LIGHT_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionLight STATIC ${LIGHT_SOURCES})
target_include_directories(visionLight PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(visionLight PUBLIC visionUsecase)
