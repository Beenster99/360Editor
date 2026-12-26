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
