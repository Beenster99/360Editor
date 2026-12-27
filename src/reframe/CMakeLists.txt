# Finds who and what is around the camera and suggests camera moves.
add_library(e360_lookout STATIC ThingFinder.h ThingFinder.cpp Lookout.h Lookout.cpp Chooser.h Chooser.cpp Travel.h Travel.cpp)
target_include_directories(e360_lookout PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_lookout PUBLIC e360_subject e360_project PRIVATE onnxruntime)

qt_add_library(e360_reframe STATIC AutoReframe.h AutoReframe.cpp TravelView.h TravelView.cpp)
target_link_libraries(e360_reframe PUBLIC e360_lookout e360_speech)
