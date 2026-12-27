# Secrets of the person's own accounts, kept where Windows keeps passwords.
qt_add_library(e360_keys STATIC KeyStore.h KeyStore.cpp)
target_include_directories(e360_keys PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_keys PUBLIC Qt6::Core)
if(WIN32)
  target_link_libraries(e360_keys PRIVATE advapi32)
endif()
