# What an AI service on the internet can help with, using the person's own key. Everything else works without it.
qt_add_library(e360_assistant STATIC KeyStore.h KeyStore.cpp Claude.h Claude.cpp Looker.h Looker.cpp EditPlan.h EditPlan.cpp Briefing.h Briefing.cpp
  Account.h Account.cpp WordEdit.h WordEdit.cpp SceneSearch.h SceneSearch.cpp Writer.h Writer.cpp
  Voice.h Voice.cpp)
target_link_libraries(e360_assistant PUBLIC e360_project e360_thumbnail e360_words e360_publish Qt6::Network)
if(WIN32)
  target_link_libraries(e360_assistant PRIVATE advapi32)
endif()
