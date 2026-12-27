# Makes frames in between for slow motion.
add_library(e360_slow STATIC ExtraFrames.h ExtraFrames.cpp)
target_include_directories(e360_slow PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_slow PUBLIC e360_render PRIVATE onnxruntime)
