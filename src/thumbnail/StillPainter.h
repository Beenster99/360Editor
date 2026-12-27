// Draws single moments of clips, with the same renderer as an export. Keeps what it needed last, so that turning the
// view is quick. Create it, use it and destroy it on one thread.
#pragma once

#include "export/ExportJob.h"
#include "export/FrameRenderer.h"
#include "titles/Title.h"

#include <QImage>
#include <map>

namespace e360 {

struct Still {
    ExportPart part;   // the clip and its looks; its camera and its changes are not used
    double time = 0;   // seconds of the clip
    CameraPose pose;
    std::vector<Title> words;
    QSize size;        // even numbers
    bool rough = false;  // from the small file beside the clip if there is one, at the nearest moment that is quick to find
};

class StillPainter {
public:
    explicit StillPainter(QOffscreenSurface* surface) : m_surface(surface) {}
    // A null image with `error` set if it can't be done. `time` becomes that of the picture found.
    QImage draw(Still& still, std::string& error);
    // Gives back the memory for pictures of this size.
    void forget(QSize size) { m_renderers.erase({size.width(), size.height()}); }

private:
    struct Source {
        std::filesystem::path file;
        bool swapped = false;
        std::unique_ptr<ClipReader> reader;
        std::shared_ptr<const ClipInfo> info;
        double asked = -1;
        std::optional<FrameSet> frame;
    };
    Source* read(const Still& still, std::string& error);

    QOffscreenSurface* m_surface;
    std::map<std::pair<int, int>, std::unique_ptr<FrameRenderer>> m_renderers;
    Source m_fine, m_rough;
};

}  // namespace e360
