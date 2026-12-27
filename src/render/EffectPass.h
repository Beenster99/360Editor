// Puts a section's effects on its picture: the picture is drawn into a texture of its own, blurred copies are made of it
// where an effect needs them, and effects.frag makes the result out of those. Sizes follow the picture's shorter side,
// so that the preview and an export of any size look the same.
#pragma once

#include "render/Effects.h"

#include <QSize>
#include <functional>
#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class EffectPass {
public:
    explicit EffectPass(QRhi* rhi);
    ~EffectPass();

    // `time` is that of the picture in its clip; grain changes with it. False if there is no room for this size.
    bool prepare(const EffectSettings& settings, QSize size, double time, QRhiResourceUpdateBatch* batch);
    QRhiRenderPassDescriptor* target() const;  // of the picture without effects; there once prepare() has worked
    // `picture` draws that, inside a pass. Uses up `batch`.
    void run(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch, const std::function<void()>& picture);

    // For a pipeline that ends with effects.frag, at any time.
    QRhiShaderResourceBindings* result() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
