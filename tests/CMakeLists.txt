# Every test is given the still clip, then the moving one.
# test_media checks reading and geometry against a synthetic clip written by tools/make_test_osv.py.
# Point E360_TEST_CLIP at a clip made elsewhere if Python with numpy and an x265 ffmpeg are missing.
set(E360_TEST_CLIP "${CMAKE_CURRENT_BINARY_DIR}/synthetic.osv" CACHE FILEPATH "Synthetic .osv for the tests")
add_executable(test_media test_media.cpp)
target_link_libraries(test_media PRIVATE e360_media)
find_package(Python3 COMPONENTS Interpreter QUIET)
add_test(NAME make_clip COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/make_test_osv.py" "${E360_TEST_CLIP}")
set_tests_properties(make_clip PROPERTIES FIXTURES_SETUP clip)
# The same scene seen by a camera that turns and shakes.
set(E360_MOTION_CLIP "${CMAKE_CURRENT_BINARY_DIR}/motion.osv" CACHE FILEPATH "Synthetic .osv with motion data")
add_test(NAME make_motion_clip COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/make_test_osv.py"
         "${E360_MOTION_CLIP}" --motion --size 480 --seconds 2)
set_tests_properties(make_motion_clip PROPERTIES FIXTURES_SETUP motion)
add_executable(test_stabilizer test_stabilizer.cpp)
target_link_libraries(test_stabilizer PRIVATE e360_media)
add_test(NAME stabilizer COMMAND test_stabilizer "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(stabilizer PROPERTIES FIXTURES_REQUIRED "motion;clip")

add_test(NAME media COMMAND test_media "${E360_TEST_CLIP}")
set_tests_properties(media PROPERTIES FIXTURES_REQUIRED clip)

# Draws the clip through the real preview and plays it with the real player. Needs a display (xvfb will do).
qt_add_executable(test_app test_app.cpp)
target_link_libraries(test_app PRIVATE e360_player e360_render Qt6::Test)
add_test(NAME app COMMAND test_app "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(app PROPERTIES FIXTURES_REQUIRED "clip;motion")

# Keyframes, trim, undo and project files, on their own and with the real player. Needs a display too.
qt_add_executable(test_project test_project.cpp)
target_link_libraries(test_project PRIVATE e360_project Qt6::Test)
add_test(NAME project COMMAND test_project "${E360_TEST_CLIP}")
set_tests_properties(project PROPERTIES FIXTURES_REQUIRED clip)

# Exports with the real renderer and reads the file back.
qt_add_executable(test_export test_export.cpp)
target_link_libraries(test_export PRIVATE e360_titles e360_export Qt6::Test)
add_test(NAME export COMMAND test_export "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(export PROPERTIES FIXTURES_REQUIRED "clip;motion")

# A scene close enough for the two lenses to disagree about it, drawn with the real renderer.
set(E360_ROOM_CLIP "${CMAKE_CURRENT_BINARY_DIR}/room.osv" CACHE FILEPATH "Synthetic .osv with close surroundings")
add_test(NAME make_room_clip COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/make_test_osv.py"
         "${E360_ROOM_CLIP}" --room --size 1280 --seconds 0.5)
set_tests_properties(make_room_clip PROPERTIES FIXTURES_SETUP room)
qt_add_executable(test_join test_join.cpp)
target_link_libraries(test_join PRIVATE e360_export)
add_test(NAME join COMMAND test_join "${E360_ROOM_CLIP}")
set_tests_properties(join PROPERTIES FIXTURES_REQUIRED room)

add_executable(test_sound test_sound.cpp)
target_link_libraries(test_sound PRIVATE e360_player)
add_test(NAME sound COMMAND test_sound)

if(WIN32)
  qt_add_executable(test_card test_card.cpp)
  target_link_libraries(test_card PRIVATE e360_render Qt6::Test)
  add_test(NAME card COMMAND test_card "${E360_TEST_CLIP}")
  set_tests_properties(card PROPERTIES FIXTURES_REQUIRED clip)
endif()

# The tracker with the real model, which tools/get_tracker.py makes. See docs/ARCHITECTURE.md.
set(E360_SUBJECT_CLIP "${CMAKE_CURRENT_BINARY_DIR}/subject.osv" CACHE FILEPATH "Synthetic .osv with a ball to track")
add_test(NAME make_subject_clip COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/make_test_osv.py"
         "${E360_SUBJECT_CLIP}" --subject --size 640 --seconds 4 --fps 12)
set_tests_properties(make_subject_clip PROPERTIES FIXTURES_SETUP subject)
add_executable(test_tracker test_tracker.cpp)
target_link_libraries(test_tracker PRIVATE e360_subject)
e360_needs_tracker(test_tracker)
add_test(NAME tracker COMMAND test_tracker "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")
set_tests_properties(tracker PROPERTIES FIXTURES_REQUIRED subject)
qt_add_executable(test_follow test_follow.cpp)
target_link_libraries(test_follow PRIVATE e360_track Qt6::Test)
e360_needs_tracker(test_follow)
add_test(NAME follow COMMAND test_follow "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")
set_tests_properties(follow PROPERTIES FIXTURES_REQUIRED "clip;subject")

# Looks, LUTs and matching on their own, then through the real preview and export.
qt_add_executable(test_color test_color.cpp)
target_link_libraries(test_color PRIVATE e360_color e360_export Qt6::Test)
add_test(NAME color COMMAND test_color "${E360_TEST_CLIP}")
set_tests_properties(color PROPERTIES FIXTURES_REQUIRED clip)

# The whole window, used with a mouse. Needs a display.
qt_add_executable(test_panels test_panels.cpp "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_link_libraries(test_panels PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(test_panels)
e360_add_window(test_panels)
add_test(NAME panels COMMAND test_panels "${E360_TEST_CLIP}")
set_tests_properties(panels PROPERTIES FIXTURES_REQUIRED clip)

qt_add_executable(test_window test_window.cpp "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_link_libraries(test_window PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(test_window)
e360_add_window(test_window)
add_test(NAME window COMMAND test_window "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")
set_tests_properties(window PROPERTIES FIXTURES_REQUIRED "clip;motion")

# Takes the pictures for the help. Built and run by hand: see docs/ARCHITECTURE.md.
qt_add_executable(help_pictures EXCLUDE_FROM_ALL help_pictures.cpp "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_link_libraries(help_pictures PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(help_pictures)
e360_add_window(help_pictures)

# Takes the pictures of the transition and effect libraries. Built and run by hand: see docs/ARCHITECTURE.md.
qt_add_executable(library_pictures EXCLUDE_FROM_ALL library_pictures.cpp)
target_link_libraries(library_pictures PRIVATE e360_session Qt6::Quick Qt6::Test)
e360_needs_tracker(library_pictures)

# Several clips on one timeline, with everything behind the window joined up. Needs a display.
qt_add_executable(test_timeline test_timeline.cpp)
target_link_libraries(test_timeline PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_timeline)
add_test(NAME timeline COMMAND test_timeline "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(timeline PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The sound of a clip on a row of its own. It makes its own clips. Needs a display.
qt_add_executable(test_split_sound test_split_sound.cpp)
target_link_libraries(test_split_sound PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_split_sound)
add_test(NAME split_sound COMMAND test_split_sound)

# The tracks of the timeline: in the project, and in the window with a mouse. Both need a display.
qt_add_executable(test_tracks test_tracks.cpp)
target_link_libraries(test_tracks PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_tracks)
add_test(NAME tracks COMMAND test_tracks)
qt_add_executable(test_track_rows test_track_rows.cpp "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_link_libraries(test_track_rows PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(test_track_rows)
e360_add_window(test_track_rows)
add_test(NAME track_rows COMMAND test_track_rows "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(track_rows PROPERTIES FIXTURES_REQUIRED "clip;motion")

# Speech in noise, and the view that turns to it. Needs a display.
qt_add_executable(test_speech test_speech.cpp)
target_compile_definitions(test_speech PRIVATE E360_SPEECH_SOUND="${CMAKE_CURRENT_SOURCE_DIR}/data/speech.flac"
  E360_TWO_VOICES="${CMAKE_CURRENT_SOURCE_DIR}/data/two-voices.flac")
target_link_libraries(test_speech PRIVATE e360_speech Qt6::Test)
e360_needs_tracker(test_speech)
add_test(NAME speech COMMAND test_speech "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")
set_tests_properties(speech PROPERTIES FIXTURES_REQUIRED clip)

# Effects on a section's picture: one by one, in a transition, in the preview and in an export. Needs a display.
qt_add_executable(test_effects test_effects.cpp)
target_link_libraries(test_effects PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_effects)
add_test(NAME effects COMMAND test_effects "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(effects PROPERTIES FIXTURES_REQUIRED "clip;motion")

# What moving the view does to the picture, ready-made moves, and finding the direction of travel. Needs a display.
set(E360_RIDE_CLIP "${CMAKE_CURRENT_BINARY_DIR}/ride.osv" CACHE FILEPATH "Synthetic .osv that travels along a road")
add_test(NAME make_ride_clip COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tools/make_test_osv.py"
         "${E360_RIDE_CLIP}" --ride --size 640 --seconds 3 --fps 24)
set_tests_properties(make_ride_clip PROPERTIES FIXTURES_SETUP ride)
qt_add_executable(test_moves test_moves.cpp)
target_link_libraries(test_moves PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_moves)
add_test(NAME moves COMMAND test_moves "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "-" "-" "-" "${E360_RIDE_CLIP}")
set_tests_properties(moves PROPERTIES FIXTURES_REQUIRED "clip;motion;ride")

# Rides from GPS files, lining them up with clips, and the gauges in the preview and an export. Needs a display.
qt_add_executable(test_gps test_gps.cpp)
target_link_libraries(test_gps PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_gps)
add_test(NAME gps COMMAND test_gps "${E360_TEST_CLIP}")
set_tests_properties(gps PROPERTIES FIXTURES_REQUIRED clip)

# Suggested camera moves, with the real model from tools/get_tracker.py. Needs a display.
qt_add_executable(test_reframe test_reframe.cpp)
target_compile_definitions(test_reframe PRIVATE E360_STREET_PHOTO="${CMAKE_CURRENT_SOURCE_DIR}/data/street.jpg")
target_link_libraries(test_reframe PRIVATE e360_reframe Qt6::Test)
e360_needs_tracker(test_reframe)
add_test(NAME reframe COMMAND test_reframe "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")
set_tests_properties(reframe PROPERTIES FIXTURES_REQUIRED clip)

# Wind and noise in the sound, with the real model from tools/get_tracker.py. Needs a display.
qt_add_executable(test_clean test_clean.cpp)
target_compile_definitions(test_clean PRIVATE E360_SPEECH_SOUND="${CMAKE_CURRENT_SOURCE_DIR}/data/speech.flac")
target_link_libraries(test_clean PRIVATE e360_project e360_export Qt6::Test)
e360_needs_tracker(test_clean)
add_test(NAME clean COMMAND test_clean "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")

# Taking out picture noise, for views that rest and move.
qt_add_executable(test_noise test_noise.cpp)
target_link_libraries(test_noise PRIVATE e360_export)
add_test(NAME noise COMMAND test_noise)

# Taking a shadow out of the picture.
qt_add_executable(test_shadow test_shadow.cpp)
target_link_libraries(test_shadow PRIVATE e360_export)
add_test(NAME shadow COMMAND test_shadow)

# What is said: captions, cutting by words, and the speech reader, which E360_WORDS_DIR points at. Needs a display.
qt_add_executable(test_words test_words.cpp)
target_compile_definitions(test_words PRIVATE E360_SPEECH_SOUND="${CMAKE_CURRENT_SOURCE_DIR}/data/speech.flac")
target_link_libraries(test_words PRIVATE e360_words Qt6::Test)
e360_needs_tracker(test_words)
add_test(NAME words COMMAND test_words "${E360_TEST_CLIP}")
set_tests_properties(words PROPERTIES FIXTURES_REQUIRED clip)

# What goes to YouTube beside the video: the rules, chapters, templates, and the folder. Needs a display.
qt_add_executable(test_publish test_publish.cpp)
target_link_libraries(test_publish PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_publish)
add_test(NAME publish COMMAND test_publish "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(publish PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The media base: what is imported, and how it is sorted and narrowed down. Needs a display.
qt_add_executable(test_shelf test_shelf.cpp)
target_link_libraries(test_shelf PRIVATE e360_project Qt6::Test)
add_test(NAME shelf COMMAND test_shelf "${E360_TEST_CLIP}")
set_tests_properties(shelf PROPERTIES FIXTURES_REQUIRED clip)

# Photos, from reading them to a batch of files. Needs a display.
qt_add_executable(test_photos test_photos.cpp)
target_link_libraries(test_photos PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_photos)
add_test(NAME photos COMMAND test_photos "${E360_TEST_CLIP}")
set_tests_properties(photos PROPERTIES FIXTURES_REQUIRED clip)

# Light copies of large clips: made, played, and never exported. Needs a display.
qt_add_executable(test_light test_light.cpp)
target_link_libraries(test_light PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_light)
add_test(NAME light COMMAND test_light "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(light PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The best moments of long clips, with the real models. Needs a display.
qt_add_executable(test_highlights test_highlights.cpp)
target_link_libraries(test_highlights PRIVATE e360_highlights Qt6::Test)
e360_needs_tracker(test_highlights)
add_test(NAME highlights COMMAND test_highlights "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "${E360_SUBJECT_CLIP}" "${E360_TRACKER_DIR}")
set_tests_properties(highlights PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The beat of music, and cuts and camera moves that land on it. Needs a display.
qt_add_executable(test_beat test_beat.cpp)
target_link_libraries(test_beat PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_beat)
add_test(NAME beat COMMAND test_beat "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(beat PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The thumbnail: its picture, words, styles and file. Needs a display.
qt_add_executable(test_thumbnail test_thumbnail.cpp)
target_link_libraries(test_thumbnail PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_thumbnail)
add_test(NAME thumbnail COMMAND test_thumbnail "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(thumbnail PROPERTIES FIXTURES_REQUIRED "clip;motion")

# Frames made for slow motion, with the real model from tools/get_tracker.py: against real ones, and in an export.
qt_add_executable(test_slow test_slow.cpp)
target_link_libraries(test_slow PRIVATE e360_slow e360_export Qt6::GuiPrivate Qt6::Test)
e360_needs_tracker(test_slow)
add_test(NAME slow COMMAND test_slow "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}" "-" "${E360_TRACKER_DIR}" "-" "${E360_RIDE_CLIP}")
set_tests_properties(slow PROPERTIES FIXTURES_REQUIRED ride)

# The AI features, with a stand-in for the services: nothing goes to the internet. Needs a display.
qt_add_executable(test_assistant test_assistant.cpp FakeServer.h)
target_compile_definitions(test_assistant PRIVATE E360_SPEECH_SOUND="${CMAKE_CURRENT_SOURCE_DIR}/data/speech.flac")
target_link_libraries(test_assistant PRIVATE e360_session Qt6::Test)
e360_needs_tracker(test_assistant)
add_test(NAME assistant COMMAND test_assistant "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(assistant PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The panel for them in the real window.
qt_add_executable(test_ai_window test_ai_window.cpp FakeServer.h "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_compile_definitions(test_ai_window PRIVATE E360_SPEECH_SOUND="${CMAKE_CURRENT_SOURCE_DIR}/data/speech.flac")
target_link_libraries(test_ai_window PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(test_ai_window)
e360_add_window(test_ai_window)
add_test(NAME ai_window COMMAND test_ai_window "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(ai_window PROPERTIES FIXTURES_REQUIRED "clip;motion")

# The settings of the program: kept, handed on to the parts they are for, and used in the real window. Needs a display.
qt_add_executable(test_settings test_settings.cpp "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_link_libraries(test_settings PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(test_settings)
e360_add_window(test_settings)
add_test(NAME settings COMMAND test_settings "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(settings PROPERTIES FIXTURES_REQUIRED "clip;motion")

qt_add_executable(test_youtube test_youtube.cpp)
target_link_libraries(test_youtube PRIVATE e360_youtube Qt6::Test)
add_test(NAME youtube COMMAND test_youtube)

# What is left of a run that crashed.
qt_add_executable(test_journal test_journal.cpp)
target_link_libraries(test_journal PRIVATE e360_journal)
add_test(NAME journal COMMAND test_journal)

# Everything at once in no particular order, in the real window. See the top of the file for how to repeat a run. Needs a display.
qt_add_executable(test_stress test_stress.cpp "${CMAKE_SOURCE_DIR}/src/app/Help.h" "${CMAKE_SOURCE_DIR}/src/app/Help.cpp")
target_link_libraries(test_stress PRIVATE e360_session Qt6::Quick Qt6::QuickControls2 Qt6::Test)
e360_needs_tracker(test_stress)
e360_add_window(test_stress)
add_test(NAME stress COMMAND test_stress "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(stress PROPERTIES FIXTURES_REQUIRED "clip;motion")
