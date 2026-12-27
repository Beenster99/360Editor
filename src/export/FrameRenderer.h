// Draws frames without a window, using the preview's shader, and hands them back ready for an encoder.
// Create it, use it and destroy it on one thread.
#pragma once

#include "export/VideoWriter.h"
#include "render/Overlay.h"

#include <QByteArray>
#include <QImage>
#include <memory>
#include <string>
#include <vector>

class QOffscreenSurface;

namespace e360 {

struct Layer;
struct Mix;

class FrameRenderer {
public:
    // Width and height must be even. `surface` is only needed where the renderer is OpenGL, and must
    // come from the GUI thread. Returns nullptr with `error` set to a sentence fit to show a person.
    static std::unique_ptr<FrameRenderer> create(int width, int height, PixelLayout layout, QOffscreenSurface* surface,
                                                 std::string& error);
    ~FrameRenderer();

    // Fills `pixels` with BT.709 limited range colours in the layout asked for, rows from the top without gaps.
    // `other` is the neighbouring section's picture, or null when the mix needs none.
    // `overlays` lie on top of both.
    bool draw(const Layer& own, const Layer* other, const Mix& mix, const std::vector<Overlay>& overlays, QByteArray& pixels, std::string& error);
    // The same picture as an image in full colour, for a still.
    bool drawStill(const Layer& layer, const std::vector<Overlay>& overlays, QImage& image, std::string& error);
    // How many pictures were drawn without leaving the graphics card.
    int64_t directPictures() const;

private:
    FrameRenderer();
    // Leaves the finished picture in the view texture. Ends the frame itself when it fails.
    bool paint(const Layer& own, const Layer* other, const Mix& mix, const std::vector<Overlay>& overlays, std::string& error);
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
