// Draws the pictures of one clip through its camera, into whatever is being drawn. The preview and the export each have
// two, for the moments when two sections show at once.
#pragma once

#include "render/BetweenPass.h"
#include "render/EffectPass.h"
#include "render/JoinPass.h"
#include "render/Layer.h"
#include "render/LookTexture.h"
#include "render/PictureTextures.h"
#include "render/ShadowPass.h"

#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

// Draw layers over one another into one kind of target: one as it is, or one that had effects.
struct LayerPipelines {
    std::unique_ptr<QRhiGraphicsPipeline> plain, effects;
    explicit operator bool() const { return plain && effects; }
};

class LayerPainter {
public:
    explicit LayerPainter(QRhi* rhi);

    // In this order, before the pass in which it is drawn.
    // Loads what changed. False when a picture could not be loaded; what was there before stays.
    bool load(const Layer& layer, QRhiResourceUpdateBatch* batch);
    // Compares the lenses where they meet, and looks at the shadow that is to go. When true, `batch` is used up. See JoinPass.
    bool compare(const Layer& layer, QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch);
    // For a layer in between two frames: draws both, to be mixed by finishBetween once the frame has ended. When true,
    // `batch` is used up. If the second one is false, the layer's own frame is drawn as it is.
    bool startBetween(const Layer& layer, QSize size, QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch);
    bool finishBetween(const Layer& layer, QRhiResourceUpdateBatch* batch);
    void aim(const Layer& layer, QSize size, QRhiResourceUpdateBatch* batch);

    // Puts the effects on, if there are any. When true, `batch` is used up.
    bool applyEffects(const Layer& layer, QSize size, QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch);

    // Both empty if they can't be made.
    static LayerPipelines pipelines(QRhi* rhi, LayerPainter& any, QRhiRenderPassDescriptor* target, int samples);
    // Inside the pass: covers what is there by `strength`, from the left edge up to `part` of the width.
    void draw(QRhiCommandBuffer* cb, const LayerPipelines& pipelines, QSize size, double strength, double part);

    const ClipInfo* clip() const { return m_clip.get(); }
    void forget();  // the next pictures are of another clip
    // When something was found that changes how the picture is drawn.
    void onFound(std::function<void()> call) { m_join.changed = call, m_shadow.changed = std::move(call); }
    // How many pictures were loaded, by the way they took, since the last call.
    std::pair<int, int> takeRoutes() { return {std::exchange(m_direct, 0), std::exchange(m_memory, 0)}; }

private:
    static std::unique_ptr<QRhiGraphicsPipeline> pipeline(QRhi* rhi, QRhiShaderResourceBindings* bindings, const char* fragment,
                                                          QRhiRenderPassDescriptor* target, int samples);
    void draw(QRhiCommandBuffer* cb, QRhiGraphicsPipeline* pipeline, QRhiShaderResourceBindings* bindings, QSize size, double strength, double part);
    bool bind();
    QRhi* m_rhi;
    std::unique_ptr<PictureTextures> m_source[2];  // one for each lens
    JoinPass m_join;
    ShadowPass m_shadow;
    LookTexture m_look;
    EffectPass m_effects;
    std::unique_ptr<QRhiGraphicsPipeline> m_first;  // draws the picture that gets the effects
    bool m_changed = false;  // it has them now
    std::unique_ptr<LayerPainter> m_after;  // the next frame, for the ones in between
    std::unique_ptr<BetweenPass> m_between;
    std::unique_ptr<QRhiGraphicsPipeline> m_end, m_mixed;  // draw one of the two frames, and the one made out of them
    bool m_made = false;  // it is there now
    std::unique_ptr<QRhiBuffer> m_correction, m_view;
    std::unique_ptr<QRhiSampler> m_smooth, m_wrap;
    std::unique_ptr<QRhiShaderResourceBindings> m_bindings;
    std::shared_ptr<const ClipInfo> m_clip;
    std::shared_ptr<const Picture> m_loaded[2];  // held, so that a new picture can't turn up at the same address
    bool m_replaced = true;
    int m_direct = 0, m_memory = 0;
};

// Loads and draws one or two layers, each time giving a clip to the painter that already holds it.
class LayerPair {
public:
    explicit LayerPair(QRhi* rhi) : m_painter{LayerPainter(rhi), LayerPainter(rhi)} {}
    LayerPainter& operator[](int i) { return m_painter[i]; }
    // The painter for `own`; the other one is for its neighbour.
    int choose(const Layer& own, const Layer* other) const {
        if (own.clip.get() == m_painter[1].clip()) return 1;
        if (own.clip.get() == m_painter[0].clip()) return 0;
        return other && other->clip.get() == m_painter[0].clip() ? 1 : 0;
    }
    // Inside a pass that was cleared to black or white, as the mix asks.
    void draw(QRhiCommandBuffer* cb, const LayerPipelines& pipelines, QSize size, int own, bool two, const Mix& mix);

private:
    LayerPainter m_painter[2];
};

}  // namespace e360
