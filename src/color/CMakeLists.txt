# What changes a clip's colours. e360_look is the maths and the renderer uses it; e360_color is what the window talks to.
qt_add_library(e360_look STATIC Cube.h Cube.cpp Look.h Look.cpp Match.h Match.cpp Profile.h Profile.cpp)
target_include_directories(e360_look PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_look PUBLIC Qt6::Core)
qt_add_resources(e360_look "color" PREFIX "/color" FILES dlogm.bin)

qt_add_library(e360_color STATIC Colors.h Colors.cpp)
set_target_properties(e360_color PROPERTIES AUTOMOC ON)
target_link_libraries(e360_color PUBLIC e360_look e360_project)
