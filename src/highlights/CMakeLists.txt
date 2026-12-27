# Finds the best moments of long clips.
add_library(e360_scout STATIC Scout.h Scout.cpp Picker.h Picker.cpp)
target_link_libraries(e360_scout PUBLIC e360_lookout e360_speech_finder e360_speech)

qt_add_library(e360_highlights STATIC Highlights.h Highlights.cpp HighlightTest.h HighlightTest.cpp)
target_link_libraries(e360_highlights PUBLIC e360_scout)
