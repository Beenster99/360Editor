// Small pictures of moments of the clips, for an AI to look at. 360 footage goes as the whole scene, with the
// directions written on it, so that the answer can say where to point the view. Works on a thread of its own.
#pragma once

#include "export/ExportJob.h"

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QSize>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

class QOffscreenSurface;

namespace e360 {

struct Look {
    ExportPart part;    // the clip and its colours; its camera, framing and effects only count when `finished`
    double time = 0;    // seconds of the clip
    bool whole = true;  // the whole scene of a 360 clip, with the directions on it
    std::optional<CameraModel> camera;  // to read the motion from, when `part` has no stabilizer
    CameraPose view;        // when not `whole`
    bool finished = false;  // when not `whole`: as the finished video shows it
};

class Looker : public QObject {
    Q_OBJECT

public:
    // Both cost a whole number of the service's 28-pixel patches.
    static constexpr QSize kLarge{896, 448}, kSmall{560, 280};
    using Pictures = std::vector<QByteArray>;  // JPEG, one for each look; empty where none could be made

    explicit Looker(QObject* parent = nullptr);
    ~Looker() override;
    bool busy() const { return m_busy; }
    // Nothing is called after stop(). `ready` gets the pictures in order.
    void look(std::vector<Look> looks, QSize size, std::function<void(double)> progress, std::function<void(const Pictures&, const QString& error)> ready);
    void stop();

private:
    std::unique_ptr<QOffscreenSurface> m_surface;
    std::thread m_thread;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    int m_round = 0;
    bool m_busy = false;
};

// Writes the directions on a picture of the whole scene: pan along the top, tilt at the side.
void markDirections(QImage& scene);

}  // namespace e360
