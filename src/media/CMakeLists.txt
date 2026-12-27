# Everything that touches files: probing, lens model, decoding. No Qt here, so it is testable alone.
add_library(e360_media STATIC
  SphereModel.h SphereModel.cpp
  ClipReader.h ClipReader.cpp PhotoFile.h PhotoFile.cpp
  SoundFile.h SoundFile.cpp
  Pace.h SoundPacer.h SoundPacer.cpp
  GpuPool.h GpuPool.cpp
  Stabilizer.h Stabilizer.cpp)
target_include_directories(e360_media PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_media PUBLIC ffmpeg openosv)
if(WIN32)
  target_link_libraries(e360_media PUBLIC d3d11 dxgi)
endif()
