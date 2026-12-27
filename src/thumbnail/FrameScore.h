// Which moments of a video make a good still. Plain sums over small pictures.
#pragma once

#include <QImage>
#include <vector>

namespace e360 {

// What can be measured in one picture.
struct FrameLooks {
    double sharp = 0;     // how much fine detail there is
    double colourful = 0;
    double contrast = 0;  // between light and dark parts
    double lost = 0;      // the part of the picture that is nearly black or burnt out, 0 to 1
};
FrameLooks looksOf(const QImage& picture);

// The best `count` of these moments, best first. Each is compared with the others of the same video, so a dull day still has
// good moments. No two are closer than `apart` seconds.
std::vector<size_t> bestFrames(const std::vector<FrameLooks>& looks, const std::vector<double>& seconds, size_t count, double apart);

}  // namespace e360
