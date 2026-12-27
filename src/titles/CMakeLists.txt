# Words over the picture, drawn on the processor. Showing them is e360_render's work.
qt_add_library(e360_titles STATIC Title.h Title.cpp)
target_include_directories(e360_titles PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_titles PUBLIC Qt6::Gui)
