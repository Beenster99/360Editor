# Cleaning up a clip's sound: wind, and everything that isn't a voice.
add_library(e360_clean STATIC SoundCleaner.h SoundCleaner.cpp WindFilter.h WindFilter.cpp)
target_include_directories(e360_clean PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_clean PRIVATE ffmpeg onnxruntime)
