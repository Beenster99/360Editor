// Takes the noise out of a picture. Pictures of a clip that follow each other show the same things with other noise, so what
// the ones before showed is moved to where it is now and averaged; where that doesn't fit, similar pixels nearby help out.
// The picture may come from any view, also one that moves.
#pragma once

#include "render/Layer.h"

#include <QSize>
#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class CleanPass {
public:
    explicit CleanPass(QRhi* rhi);
    ~CleanPass();

    // `noisy` will hold the layer's picture, drawn in its view. Drawing the same one again is fine: it counts once.
    // False if there is no room.
    bool prepare(const Layer& layer, QRhiTexture* noisy, QRhiResourceUpdateBatch* batch);
    void run(QRhiCommandBuffer* cb);
    QRhiTexture* result() const;
    void forget();  // the next picture has nothing to do with the last one

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
