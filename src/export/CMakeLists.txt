# Writes a reframed clip to a video file. Draws with the preview's own shader, so the two match.
qt_add_library(e360_export STATIC
  FrameRenderer.h FrameRenderer.cpp VideoWriter.h VideoWriter.cpp SphereTag.h SphereTag.cpp Handoff.h Handoff.cpp
  ExportJob.h ExportJob.cpp Exporter.h Exporter.cpp
  PhotoJob.h PhotoJob.cpp PhotoExporter.h PhotoExporter.cpp)
target_include_directories(e360_export PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_export PUBLIC e360_player PRIVATE Qt6::GuiPrivate)
qt_add_shaders(e360_export "e360_export_shaders" PREFIX "/e360" BASE shaders
  GLSL "330,300es" HLSL 50 MSL 12
  FILES shaders/yuv.frag)
