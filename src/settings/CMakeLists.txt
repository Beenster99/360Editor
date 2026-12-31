# What the person chose for the whole program, whichever project is open, and what this computer has to offer.
qt_add_library(e360_settings STATIC AppSettings.h AppSettings.cpp Machine.h Machine.cpp)
target_include_directories(e360_settings PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_settings PUBLIC Qt6::Core)
if(WIN32)
  target_link_libraries(e360_settings PRIVATE dxgi psapi)
endif()
