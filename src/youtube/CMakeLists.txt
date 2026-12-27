# The person's own YouTube channel: signing in, and sending finished videos to it.
qt_add_library(e360_youtube STATIC Account.h Account.cpp Uploader.h Uploader.cpp)
target_include_directories(e360_youtube PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_youtube PUBLIC e360_keys Qt6::Gui Qt6::Network)
