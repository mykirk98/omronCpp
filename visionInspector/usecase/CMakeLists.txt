file(GLOB USECASE_SOURCES CONFIGURE_DEPENDS *.h *.cpp)

add_library(visionUsecase STATIC ${USECASE_SOURCES})
target_include_directories(visionUsecase PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(visionUsecase PUBLIC visionInspection)
