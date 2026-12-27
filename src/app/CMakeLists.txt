# The player is a library so tests can drive it without a window.
qt_add_library(e360_player STATIC Player.h Player.cpp AudioOut.h AudioOut.cpp
  PlayClock.h SpeedTest.h SpeedTest.cpp)
target_include_directories(e360_player PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_player PUBLIC e360_media e360_render Qt6::Core Qt6::Multimedia)

qt_add_executable(360Editor WIN32 main.cpp Help.h Help.cpp)
target_compile_definitions(360Editor PRIVATE E360_VERSION="${PROJECT_VERSION}")
# Each release's program carries its version in its name.
set_target_properties(360Editor PROPERTIES OUTPUT_NAME "360Editor-v${PROJECT_VERSION}")
target_link_libraries(360Editor PRIVATE e360_player e360_project e360_render e360_track e360_export Qt6::Quick Qt6::QuickControls2)

e360_needs_tracker(360Editor)

qt_add_resources(360Editor "ui" PREFIX "/ui" BASE qml
  FILES qml/Main.qml qml/Theme.qml qml/ViewPanel.qml qml/Transport.qml qml/HelpWindow.qml qml/LabelledSlider.qml qml/StabilizePanel.qml qml/JoinPanel.qml qml/TrackPanel.qml qml/TrackOverlay.qml
        qml/KeyframeStrip.qml qml/ProjectDialogs.qml qml/ViewPresets.qml qml/qmldir)
qt_add_resources(360Editor "export_ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/export/qml"
  FILES "${CMAKE_SOURCE_DIR}/src/export/qml/ExportDialog.qml")
file(GLOB E360_HELP CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/help/*.md")
qt_add_resources(360Editor "help" PREFIX "/help" BASE "${CMAKE_SOURCE_DIR}/help" FILES ${E360_HELP})
qt_add_resources(360Editor "notes" PREFIX "/help" BASE "${CMAKE_SOURCE_DIR}/packaging"
  FILES "${CMAKE_SOURCE_DIR}/packaging/RELEASE_NOTES.md")
if(WIN32)
  configure_file("${CMAKE_SOURCE_DIR}/packaging/app.rc.in" app.rc @ONLY)
  target_sources(360Editor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
endif()
