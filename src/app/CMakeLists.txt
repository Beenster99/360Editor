# The player is a library so tests can drive it without a window.
qt_add_library(e360_player STATIC Player.h Player.cpp DecodeThread.h DecodeThread.cpp AudioOut.h AudioOut.cpp
  PlayClock.h SpeedTest.h SpeedTest.cpp)
target_include_directories(e360_player PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_player PUBLIC e360_media e360_clean e360_render Qt6::Core Qt6::Multimedia)

# What happened in each run, for when something goes wrong.
qt_add_library(e360_journal STATIC Journal.h Journal.cpp)
target_include_directories(e360_journal PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_journal PUBLIC Qt6::Core PRIVATE ${CMAKE_DL_LIBS})

# Everything behind the window, for the app and for the tests of the whole.
qt_add_library(e360_session STATIC Session.h Session.cpp Handoff.cpp FirstSteps.h FirstSteps.cpp ShadowMarker.h ShadowMarker.cpp MomentViewer.h MomentViewer.cpp ToolTest.h ToolTest.cpp)
target_link_libraries(e360_session PUBLIC e360_player e360_project e360_render e360_track e360_speech e360_reframe e360_words e360_slow e360_highlights e360_beat e360_color e360_export e360_thumbnail e360_publish e360_light Qt6::Quick)
target_link_libraries(e360_session PUBLIC e360_assistant e360_settings e360_gps_overlay e360_journal PRIVATE Qt6::GuiPrivate)

qt_add_executable(360Editor WIN32 main.cpp Help.h Help.cpp)
target_compile_definitions(360Editor PRIVATE E360_VERSION="${PROJECT_VERSION}")
# Each release's program carries its version in its name.
set_target_properties(360Editor PROPERTIES OUTPUT_NAME "360Editor-v${PROJECT_VERSION}")
target_link_libraries(360Editor PRIVATE e360_session Qt6::Quick Qt6::QuickControls2)
if(MSVC)
  # Symbols of their own, kept with each build, turn the places in a crash report into lines of code.
  target_link_options(360Editor PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()

e360_needs_tracker(360Editor)

# The window's files and the help pages, for the app and for the test that uses the window.
function(e360_add_window target)
  file(GLOB ui CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/app/qml/*.qml")
  qt_add_resources(${target} "ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/app/qml"
    FILES ${ui} "${CMAKE_SOURCE_DIR}/src/app/qml/qmldir")
  qt_add_resources(${target} "export_ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/export/qml"
    FILES "${CMAKE_SOURCE_DIR}/src/export/qml/ExportDialog.qml" "${CMAKE_SOURCE_DIR}/src/export/qml/ExportQueue.qml" "${CMAKE_SOURCE_DIR}/src/export/qml/PhotoDialog.qml")
  qt_add_resources(${target} "publish_ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/publish/qml"
    FILES "${CMAKE_SOURCE_DIR}/src/publish/qml/PublishDialog.qml" "${CMAKE_SOURCE_DIR}/src/publish/qml/ChapterPopup.qml")
  file(GLOB ai_ui CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/assistant/qml/*.qml")
  qt_add_resources(${target} "assistant_ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/assistant/qml" FILES ${ai_ui})
  qt_add_resources(${target} "youtube_ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/youtube/qml"
    FILES "${CMAKE_SOURCE_DIR}/src/youtube/qml/ChannelPanel.qml" "${CMAKE_SOURCE_DIR}/src/youtube/qml/UploadDialog.qml")
  qt_add_resources(${target} "settings_ui" PREFIX "/ui" BASE "${CMAKE_SOURCE_DIR}/src/settings/qml"
    FILES "${CMAKE_SOURCE_DIR}/src/settings/qml/AppSettingsDialog.qml")
  file(GLOB samples CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/app/library/*.jpg")
  qt_add_resources(${target} "library" PREFIX "/library" BASE "${CMAKE_SOURCE_DIR}/src/app/library" FILES ${samples})
  file(GLOB pages CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/help/*.md" "${CMAKE_SOURCE_DIR}/help/pictures/*")
  qt_add_resources(${target} "help" PREFIX "/help" BASE "${CMAKE_SOURCE_DIR}/help"
    FILES ${pages} "${CMAKE_SOURCE_DIR}/help/contents.txt")
  qt_add_resources(${target} "notes" PREFIX "/help" BASE "${CMAKE_SOURCE_DIR}/packaging"
    FILES "${CMAKE_SOURCE_DIR}/packaging/RELEASE_NOTES.md")
endfunction()
e360_add_window(360Editor)
if(WIN32)
  configure_file("${CMAKE_SOURCE_DIR}/packaging/app.rc.in" app.rc @ONLY)
  target_sources(360Editor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
endif()
