// Makes the picture in between two frames. Both are drawn through the same camera first, so that only what happens in the
// scene is left to guess, not how the view or the camera moved. A MotionFinder looks at small copies of them, and
// between.frag bends the full-size ones to the moment asked for.
#pragma once

#include "render/InBetween.h"

#include <functional>
#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class BetweenPass {
public:
    explicit BetweenPass(QRhi* rhi);
    ~BetweenPass();

    // The size of the small copies for a picture of this size.
    static QSize smallSize(QSize full);

    // False if there is no room for this size.
    bool prepare(QSize size, QRhiResourceUpdateBatch* batch);
    QRhiRenderPassDescriptor* target() const;  // of the two pictures; there once prepare() has worked
    // `before` and `after` draw them, each inside a pass. Uses up `batch`. The small copies are there when the frame ends.
    void run(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch, const std::function<void()>& before, const std::function<void()>& after);
    // Call after that. False when nothing could be found; draw one of the two frames instead.
    bool find(const InBetween& between, QRhiResourceUpdateBatch* batch);

    // For a pipeline that ends with between.frag, once find() has worked.
    QRhiShaderResourceBindings* result() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
