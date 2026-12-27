# Smaller versions of large clips, for smooth editing.
qt_add_library(e360_light STATIC LightCopy.h LightCopy.cpp LightCopies.h LightCopies.cpp LightTest.h LightTest.cpp)
target_include_directories(e360_light PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_light PUBLIC e360_player e360_project e360_export PRIVATE Qt6::GuiPrivate)
qt_add_shaders(e360_light "e360_light_shaders" PREFIX "/e360" BASE shaders
  GLSL "330,300es" HLSL 50 MSL 12
  FILES shaders/shrink.frag)
