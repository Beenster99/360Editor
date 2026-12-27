#include "thumbnail/StillPainter.h"

#include "render/Layer.h"

#include <algorithm>

namespace e360 {

StillPainter::Source* StillPainter::read(const Still& still, std::string& error) {
    Source& s = still.rough ? m_rough : m_fine;
    std::filesystem::path file = still.part.clip;
    if (still.rough)
        if (const auto small = findProxy(file)) file = *small;
    const bool swapped = still.part.reader.sphere.swapLenses;
    if (!s.reader || s.file != file || s.swapped != swapped) {
        s = {};
        ReaderOptions how = still.part.reader;
        how.keepOnCard = true;
        s.reader = ClipReader::open(file, how, error);
        if (!s.reader) return nullptr;
        s.file = file;
        s.swapped = swapped;
        s.info = std::make_shared<ClipInfo>(s.reader->info());
    }
    if (!s.frame || s.asked != still.time) {
        const double last = std::max(0.0, s.info->duration - 1 / std::max(1.0, s.info->fps));
        const double at = std::clamp(still.time, 0.0, last);
        s.frame.reset();
        if (s.reader->seek(at, !still.rough)) s.frame = s.reader->next();
        // The keyframe before may lie outside the section.
        if (still.rough && s.frame && s.frame->time < still.part.start - 0.5 / std::max(1.0, s.info->fps) && s.reader->seek(at, true)) s.frame = s.reader->next();
        // Pictures may end a little before the clip says it does.
        if (!s.frame && s.reader->seek(std::max(0.0, at - 0.5), false))
            for (auto f = s.reader->next(); f; f = s.reader->next()) s.frame = std::move(f);
        s.reader->takeAudio(s.asked);  // not needed, and it would pile up
        s.asked = still.time;
        if (!s.frame) {
            error = "No picture could be read from this moment of the clip.";
            return nullptr;
        }
    }
    return &s;
}

QImage StillPainter::draw(Still& still, std::string& error) {
    const Source* s = read(still, error);
    if (!s) return {};
    auto& renderer = m_renderers[{still.size.width(), still.size.height()}];
    if (!renderer) renderer = FrameRenderer::create(still.size.width(), still.size.height(), PixelLayout::Nv12, m_surface, error);
    if (!renderer) return {};
    const FrameSet& frame = *s->frame;
    Layer layer;
    layer.clip = s->info;
    layer.frames = frame;
    layer.pose = still.pose;
    if (still.part.stabilizer) layer.bodyFromView = still.part.stabilizer->bodyFromView(frame.time, still.part.stabilize);
    layer.join = still.part.join;
    layer.look = still.part.look;
    // For 360 footage the pose has it already.
    if (s->info->projection == Projection::Flat) layer.framing = still.part.framing;
    layer.effects = still.part.effects;
    layer.shadow = shadowAt(still.part.shadows, still.part.shadowStrength, still.part.stabilizer.get(), frame.time);
    std::vector<Overlay> words;
    for (const Title& t : still.words)
        if (Overlay o = drawTitle(t, still.size); o.image) words.push_back(std::move(o));
    QImage image;
    if (!renderer->drawStill(layer, words, image, error)) return {};
    still.time = frame.time;
    return image;
}

}  // namespace e360
