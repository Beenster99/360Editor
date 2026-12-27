# Getting the finished video onto a website: its details, the check, and the folder with everything in it.
qt_add_library(e360_publish STATIC Details.h Details.cpp Publisher.h Publisher.cpp)
target_include_directories(e360_publish PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_publish PUBLIC e360_project e360_export e360_thumbnail e360_words e360_youtube)
