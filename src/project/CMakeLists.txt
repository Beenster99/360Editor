# The edit: camera moves, trim, undo and project files.
qt_add_library(e360_project STATIC
  CameraTrack.h CameraTrack.cpp ReadyMove.h ReadyMove.cpp Follow.h Follow.cpp ProjectState.h ProjectState.cpp Library.h Library.cpp MediaShelf.h MediaShelf.cpp Project.h Project.cpp ProjectTitles.cpp Music.h Music.cpp Thumbnail.h Publish.h ProjectChapters.cpp ProjectMusic.cpp ProjectWords.cpp ProjectPlan.cpp ProjectDrop.cpp ProjectTracks.cpp ProjectClip.cpp Recent.h Recent.cpp Recovery.h Recovery.cpp)
target_include_directories(e360_project PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_project PUBLIC e360_player e360_render e360_titles e360_gps Qt6::Core)
