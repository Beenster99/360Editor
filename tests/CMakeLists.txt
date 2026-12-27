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
target_link_libraries(test_export PRIVATE e360_export Qt6::Test)
add_test(NAME export COMMAND test_export "${E360_TEST_CLIP}" "${E360_MOTION_CLIP}")
set_tests_properties(export PROPERTIES FIXTURES_REQUIRED "clip;motion")

add_executable(test_sound test_sound.cpp)
target_link_libraries(test_sound PRIVATE e360_player)
add_test(NAME sound COMMAND test_sound)

if(WIN32)
  qt_add_executable(test_card test_card.cpp)
  target_link_libraries(test_card PRIVATE e360_render Qt6::Test)
  add_test(NAME card COMMAND test_card "${E360_TEST_CLIP}")
  set_tests_properties(card PROPERTIES FIXTURES_REQUIRED clip)
endif()
