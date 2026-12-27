include(FetchContent)
set(FETCHCONTENT_QUIET ON)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d)
FetchContent_Declare(spdlog
  GIT_REPOSITORY https://github.com/gabime/spdlog.git GIT_TAG v1.15.3 GIT_SHALLOW ON)
FetchContent_MakeAvailable(nlohmann_json spdlog)

# FFmpeg: set FFMPEG_ROOT to an unpacked "shared" build on Windows. Elsewhere pkg-config finds it.
# Only LGPL builds may ship with a release.
add_library(ffmpeg INTERFACE)
set(FFMPEG_ROOT "" CACHE PATH "Unpacked FFmpeg shared build (include, lib, bin)")
if(FFMPEG_ROOT)
  target_include_directories(ffmpeg SYSTEM INTERFACE "${FFMPEG_ROOT}/include")
  foreach(lib avformat avcodec swscale swresample avutil)
    find_library(FFMPEG_${lib} NAMES ${lib} PATHS "${FFMPEG_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)
    target_link_libraries(ffmpeg INTERFACE "${FFMPEG_${lib}}")
  endforeach()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(FFMPEG_PC REQUIRED IMPORTED_TARGET
    libavformat libavcodec libswscale libswresample libavutil)
  target_link_libraries(ffmpeg INTERFACE PkgConfig::FFMPEG_PC)
endif()

# ONNX Runtime runs the tracker's model. Windows uses the DirectML build, which works on any graphics card.
# FetchContent only unpacks these: there is nothing in them to build.
if(WIN32)
  set(ORT_URL https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime.directml/1.24.4/microsoft.ml.onnxruntime.directml.1.24.4.nupkg)
  set(ORT_HASH 57e9f11b73437bef7a309496135d4c1f96b1a8e9ddba60013fa27bfc1d788681)
  FetchContent_Declare(directml
    URL https://api.nuget.org/v3-flatcontainer/microsoft.ai.directml/1.15.4/microsoft.ai.directml.1.15.4.nupkg
    URL_HASH SHA256=4e7cb7ddce8cf837a7a75dc029209b520ca0101470fcdf275c1f49736a3615b9 DOWNLOAD_NAME directml.zip)
  FetchContent_MakeAvailable(directml)
else()
  set(ORT_URL https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.24.4/microsoft.ml.onnxruntime.1.24.4.nupkg)
  set(ORT_HASH 4b978d5065b85e7004b6c6f60ca494bd978fbe6836cbf0a0b52d82b61ab99638)
endif()
FetchContent_Declare(onnxruntime_files URL ${ORT_URL} URL_HASH SHA256=${ORT_HASH} DOWNLOAD_NAME onnxruntime.zip)
FetchContent_MakeAvailable(onnxruntime_files)
add_library(onnxruntime SHARED IMPORTED GLOBAL)
target_include_directories(onnxruntime SYSTEM INTERFACE "${onnxruntime_files_SOURCE_DIR}/build/native/include")
if(WIN32)
  set(ORT_DIR "${onnxruntime_files_SOURCE_DIR}/runtimes/win-x64/native")
  set_target_properties(onnxruntime PROPERTIES
    IMPORTED_LOCATION "${ORT_DIR}/onnxruntime.dll" IMPORTED_IMPLIB "${ORT_DIR}/onnxruntime.lib")
  set(E360_TRACKER_DLLS "${ORT_DIR}/onnxruntime.dll" "${directml_SOURCE_DIR}/bin/x64-win/DirectML.dll")
else()
  set(ORT_DIR "${onnxruntime_files_SOURCE_DIR}/runtimes/linux-x64/native")
  file(CREATE_LINK libonnxruntime.so "${ORT_DIR}/libonnxruntime.so.1" SYMBOLIC)  # the name programs look for
  set_target_properties(onnxruntime PROPERTIES IMPORTED_LOCATION "${ORT_DIR}/libonnxruntime.so.1")
endif()
# Windows has an old onnxruntime.dll of its own, which it would load if ours were not beside the program.
function(e360_needs_tracker target)
  if(WIN32)
    add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${E360_TRACKER_DLLS} "$<TARGET_FILE_DIR:${target}>")
  endif()
endfunction()
