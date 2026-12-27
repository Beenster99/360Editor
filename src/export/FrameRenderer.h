// Draws frames without a window, using the preview's shader, and hands them back ready for an encoder.
// Create it, use it and destroy it on one thread.
#pragma once

#include "color/Cube.h"
#include "export/VideoWriter.h"
#include "media/ClipReader.h"
#include "render/ViewUniforms.h"

#include <QByteArray>
#include <memory>
#include <string>

class QOffscreenSurface;

namespace e360 {

class FrameRenderer {
public:
    // Width and height must be even. `surface` is only needed where the renderer is OpenGL, and must
    // come from the GUI thread. Returns nullptr with `error` set to a sentence fit to show a person.
    static std::unique_ptr<FrameRenderer> create(int width, int height, PixelLayout layout, QOffscreenSurface* surface,
                                                 std::string& error);
    ~FrameRenderer();

    // Fills `pixels` with BT.709 limited range colours in the layout asked for, rows from the top without gaps.
    bool draw(const ClipInfo& clip, const FrameSet& frames, const CameraPose& pose, const Rotation& bodyFromView,
              const JoinSettings& join, QByteArray& pixels, std::string& error);
    // For every picture from here on. Null for the clip's own colours.
    void setLook(std::shared_ptr<const Cube> cube);
    // Must be called before the first picture of another clip.
    void changeClip();
    // How many pictures were drawn without leaving the graphics card.
    int64_t directPictures() const;

private:
    FrameRenderer();
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
