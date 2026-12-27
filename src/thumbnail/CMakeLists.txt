# The picture that stands for the finished video: choosing the moment, words on it, and the file.
qt_add_library(e360_thumbnail STATIC FrameScore.h FrameScore.cpp StillPainter.h StillPainter.cpp
  PictureItem.h ThumbnailMaker.h ThumbnailMaker.cpp)
target_include_directories(e360_thumbnail PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_thumbnail PUBLIC e360_project e360_export Qt6::Quick)
