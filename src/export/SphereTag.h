// Marks a finished video file as a 360 video, for players and websites that look for it.
#pragma once

#include <filesystem>

namespace e360 {

// Adds the "Spherical Video V1" note, which YouTube, VLC and most others read. FFmpeg writes only the newer V2 one, and
// that not into a .mov. The file must end with its index, as FFmpeg leaves it. False if it was left as it was.
bool tagAsSphere(const std::filesystem::path& file);

}  // namespace e360
