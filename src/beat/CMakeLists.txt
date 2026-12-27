# Finds the beat of music, and puts cuts and camera moves on it.
add_library(e360_beat_finder STATIC BeatFinder.h BeatFinder.cpp BeatFit.h BeatFit.cpp)
target_include_directories(e360_beat_finder PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_beat_finder PUBLIC e360_player PRIVATE ffmpeg onnxruntime)

qt_add_library(e360_beat STATIC Rhythm.h Rhythm.cpp)
target_link_libraries(e360_beat PUBLIC e360_beat_finder e360_project)
qt_add_resources(e360_beat "beat" PREFIX "/beat" BASE "${CMAKE_SOURCE_DIR}/third_party/beat_this"
  FILES "${CMAKE_SOURCE_DIR}/third_party/beat_this/beat_this_small.onnx")
