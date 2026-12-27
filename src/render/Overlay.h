// A picture that lies over the video, such as a title.
#pragma once

#include <QImage>
#include <QRectF>
#include <memory>

namespace e360 {

struct Overlay {
    std::shared_ptr<const QImage> image;  // premultiplied RGBA. The same address always means the same picture.
    QRectF place;                         // in parts of the frame, from the top left
    double strength = 1;
    bool operator==(const Overlay&) const = default;
};

}  // namespace e360
