// Turns decoded pictures into the two textures view.frag samples: luma, and colour at half size.
#pragma once

#include "media/ClipReader.h"

#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class PictureTextures {
public:
    explicit PictureTextures(QRhi* rhi);
    ~PictureTextures();

    enum class Route {
        Direct,  // stayed on the graphics card
        Memory,  // went through system memory
        Failed   // the textures still hold what they held before
    };
    // Loads `picture`. Call between beginFrame and beginPass. `replaced` is set to true, and otherwise left
    // alone, when luma() and chroma() are new objects that need binding again.
    Route load(const Picture& picture, QRhiResourceUpdateBatch* batch, bool& replaced);

    // Never null, even before the first picture.
    QRhiTexture* luma() const { return m_plane[0].get(); }
    QRhiTexture* chroma() const { return m_plane[1].get(); }

private:
    bool loadDirect(const Picture& picture, bool& replaced);
    bool ensure(int i, QRhiTexture::Format format, QSize size);

    QRhi* m_rhi;
    struct Direct;  // Direct3D objects behind the two planes while pictures come straight from the card
    std::unique_ptr<Direct> m_direct;
    std::unique_ptr<QRhiTexture> m_plane[2];
};

}  // namespace e360
