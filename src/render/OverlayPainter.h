// Draws overlays on top of what is already in the picture. For the preview and the export alike.
#pragma once

#include "render/Overlay.h"

#include <rhi/qrhi.h>
#include <vector>

namespace e360 {

class OverlayPainter {
public:
    // Null if the graphics card can't do it.
    static std::unique_ptr<OverlayPainter> create(QRhi* rhi, QRhiRenderPassDescriptor* target, int samples);
    // Before the pass. False when there was no room for a picture.
    bool load(const std::vector<Overlay>& overlays, QRhiResourceUpdateBatch* batch);
    // Inside it.
    void draw(QRhiCommandBuffer* cb, QSize size);

private:
    struct Item {
        std::shared_ptr<const QImage> image;
        std::unique_ptr<QRhiTexture> texture;
        std::unique_ptr<QRhiBuffer> uniforms;
        std::unique_ptr<QRhiShaderResourceBindings> bindings;
        bool used = false;
    };
    std::unique_ptr<Item> make(const std::shared_ptr<const QImage>& image, QRhiResourceUpdateBatch* batch);
    QRhi* m_rhi = nullptr;
    std::unique_ptr<QRhiSampler> m_smooth;
    std::unique_ptr<Item> m_layout;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    std::vector<std::unique_ptr<Item>> m_items;
    std::vector<Item*> m_order;
};

}  // namespace e360
