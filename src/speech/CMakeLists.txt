# Finds speech in a clip and turns the view to whoever speaks.
add_library(e360_speech_finder STATIC SpeechFinder.h SpeechFinder.cpp RumbleFilter.h VoicePrint.h VoicePrint.cpp Speakers.h Speakers.cpp Microphones.h Microphones.cpp)
target_include_directories(e360_speech_finder PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_speech_finder PRIVATE ffmpeg onnxruntime)

qt_add_library(e360_speech STATIC Director.h Director.cpp VoiceSwitch.h VoiceSwitch.cpp SpeechTest.h SpeechTest.cpp)
target_link_libraries(e360_speech PUBLIC e360_speech_finder e360_project)
qt_add_resources(e360_speech "speech" PREFIX "/speech" BASE "${CMAKE_SOURCE_DIR}/third_party/silero"
  FILES "${CMAKE_SOURCE_DIR}/third_party/silero/silero_vad_16k.onnx")
