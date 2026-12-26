# The parts of OpenOSV that 360Editor uses, built as one static library.
file(GLOB OPENOSV_SOURCES CONFIGURE_DEPENDS
  src/osv/core/*.cpp src/osv/container/*.cpp src/osv/meta/*.cpp src/osv/geom/*.cpp)
set(PROJECT_VERSION 0.6.5)
set(PROJECT_VERSION_MAJOR 0)
set(PROJECT_VERSION_MINOR 6)
set(PROJECT_VERSION_PATCH 5)
configure_file(include/osv/core/Version.h.in generated/osv/core/Version.h @ONLY)
add_library(openosv STATIC ${OPENOSV_SOURCES})
target_include_directories(openosv SYSTEM PUBLIC include "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(openosv PUBLIC nlohmann_json::nlohmann_json PRIVATE spdlog::spdlog)
target_compile_features(openosv PUBLIC cxx_std_20)
set_target_properties(openosv PROPERTIES AUTOMOC OFF POSITION_INDEPENDENT_CODE ON)
