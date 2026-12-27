# Writes down what is said, makes captions from it and cuts the video by its words.
add_library(e360_speech_reader STATIC SpeechReader.h SpeechReader.cpp Words.h Words.cpp)
target_include_directories(e360_speech_reader PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_speech_reader PUBLIC e360_speech_finder PRIVATE onnxruntime)

qt_add_library(e360_words STATIC ReaderFiles.h ReaderFiles.cpp Transcript.h Transcript.cpp SubtitleTest.h SubtitleTest.cpp)
target_link_libraries(e360_words PUBLIC e360_speech_reader e360_speech e360_project Qt6::Network)
