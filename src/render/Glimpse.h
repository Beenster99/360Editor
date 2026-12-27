// Draws a clip's pictures small, in any view, and reads the result back for the processor to look at.
#pragma once

#include "render/PictureTextures.h"
#include "render/ViewUniforms.h"

#include <functional>
#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class Glimpse {
public:
    Glimpse(QRhi* rhi, QSize size);
    ~Glimpse();
    explicit operator bool() const;  // false when it can't be made, or stopped working

    // Rows of RGBA pixels. The first is the lowest, or the highest with `rowsDown`.
    using Seen = std::function<void(const uint8_t* pixels, bool rowsDown)>;
    // Call before beginPass. Uses up `updates`, unless this returns false. `seen` is called on the thread that draws, once the
    // read-back is done: when an offscreen frame ends, or a frame or two later on screen. Not while waiting().
    bool draw(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* updates, const std::unique_ptr<PictureTextures> (&from)[2],
              const ViewUniforms& view, Seen seen);
    bool waiting() const;
    void forget();   // an answer on its way has become useless
    void replaced();  // the pictures have new textures

private:
    struct Impl;
    std::shared_ptr<Impl> d;  // a read-back can outlive us
};

}  // namespace e360
