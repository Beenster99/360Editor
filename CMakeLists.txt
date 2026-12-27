cmake_minimum_required(VERSION 3.24)
project(360Editor VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
  add_compile_options(/utf-8 /W3 /permissive- /Zc:__cplusplus /MP)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
endif()

option(E360_BUILD_TESTS "Build the tests" ON)

include(cmake/Dependencies.cmake)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Multimedia ShaderTools Test)
qt_standard_project_setup(REQUIRES 6.8)

add_subdirectory(third_party/openosv)
add_subdirectory(src/media)
add_subdirectory(src/render)
add_subdirectory(src/project)
add_subdirectory(src/app)
add_subdirectory(src/export)

if(E360_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
