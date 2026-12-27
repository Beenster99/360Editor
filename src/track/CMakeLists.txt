# Finds a subject the person points at and follows it through the clip.
add_library(e360_subject STATIC SphereWindow.h SphereWindow.cpp SubjectModel.h SubjectModel.cpp
  SubjectTracker.h SubjectTracker.cpp)
target_include_directories(e360_subject PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_subject PUBLIC e360_media e360_render PRIVATE onnxruntime)

qt_add_library(e360_track STATIC Tracker.h Tracker.cpp TrackTest.h TrackTest.cpp)
target_link_libraries(e360_track PUBLIC e360_subject e360_project)
