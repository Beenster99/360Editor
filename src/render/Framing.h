// How a section is framed in one picture shape, on top of its camera. So one edit can be exported wide and tall, each with
// the important things in the picture.
#pragma once

namespace e360 {

struct Framing {
    double pan = 0, tilt = 0;  // 360 footage: degrees to the right and up, as seen in the picture
    double zoom = 1;           // 2 is twice as close
    bool fill = false;         // ordinary footage: fills the shape and loses the edges, instead of leaving bars
    double x = 0, y = 0;       // which part is left then, from -1 (left, bottom) to 1
    bool operator==(const Framing&) const = default;
};

}  // namespace e360
