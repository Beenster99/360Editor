# Speed, route and elevation from a GPS file. e360_gps reads files and draws; e360_gps_overlay is what the window talks to.
qt_add_library(e360_gps STATIC GpsTrack.h GpsTrack.cpp FitFile.h FitFile.cpp ClipClock.h ClipClock.cpp GpsLook.h Gauges.h Gauges.cpp)
target_include_directories(e360_gps PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_gps PUBLIC Qt6::Gui)

qt_add_library(e360_gps_overlay STATIC GpsOverlay.h GpsOverlay.cpp)
set_target_properties(e360_gps_overlay PROPERTIES AUTOMOC ON)
target_link_libraries(e360_gps_overlay PUBLIC e360_gps e360_project)
