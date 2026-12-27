#include "assistant/Looker.h"

#include "thumbnail/StillPainter.h"

#include <QBuffer>
#include <QImageWriter>
#include <QOffscreenSurface>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <map>

namespace e360 {

void markDirections(QImage& scene) {
    QPainter p(&scene);
    const double w = scene.width(), h = scene.height();
    QFont font;
    font.setPixelSize(std::max(9, int(h / 32)));
    font.setBold(true);
    p.setFont(font);
    const auto label = [&](QPointF at, const QString& text) {
        const QSizeF size = p.fontMetrics().size(0, text);
        const QRectF box(std::clamp(at.x(), 0.0, w - size.width() - 4), std::clamp(at.y(), 0.0, h - size.height()), size.width() + 4, size.height());
        p.fillRect(box, QColor(0, 0, 0, 170));
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, text);
    };
    const auto signedText = [](int v) { return v > 0 ? '+' + QString::number(v) : QString::number(v); };
    for (int pan = -135; pan <= 135; pan += 45) {
        const double x = (pan + 180) / 360.0 * w;
        p.setPen(QPen(QColor(255, 255, 255, pan ? 60 : 130), 1));
        p.drawLine(QPointF(x, 0), QPointF(x, h));
        label({x + 2, 0}, signedText(pan));
    }
    for (int tilt = 45; tilt >= -45; tilt -= 45) {
        const double y = (90 - tilt) / 180.0 * h;
        p.setPen(QPen(QColor(255, 255, 255, tilt ? 60 : 130), 1));
        p.drawLine(QPointF(0, y), QPointF(w, y));
        label({0, y + 2}, signedText(tilt));
    }
}

Looker::Looker(QObject* parent) : QObject(parent) {
#ifndef Q_OS_WIN
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->create();
#endif
}

Looker::~Looker() {
    stop();
    if (m_thread.joinable()) m_thread.join();
}

void Looker::stop() {
    ++m_round;
    m_busy = false;
    if (m_cancel) *m_cancel = true;
}

void Looker::look(std::vector<Look> looks, QSize size, std::function<void(double)> progress, std::function<void(const Pictures&, const QString&)> ready) {
    stop();
    if (m_thread.joinable()) m_thread.join();
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_busy = true;
    const int round = m_round;
    m_thread = std::thread([this, looks = std::move(looks), size, progress = std::move(progress), ready = std::move(ready), cancel = m_cancel, round] {
        Pictures pictures;
        std::string error;
        {
            StillPainter painter(m_surface.get());
            std::map<std::filesystem::path, std::shared_ptr<const Stabilizer>> motion;
            for (size_t i = 0; i < looks.size() && !*cancel; ++i) {
                const Look& look = looks[i];
                Still still{look.part, look.time, look.view, {}, size, true};
                if (!look.finished) still.part.effects = {}, still.part.framing = {};
                else if (look.part.camera) still.pose = look.part.camera(look.time);
                still.part.start = look.time;  // so that the small file is searched for this very moment too
                if (look.whole) still.pose = {0, 0, 0, 90, kWholeSphere};
                else still.size = {size.height() * 16 / 9 / 2 * 2, size.height()};
                if (!still.part.stabilizer && look.camera) {
                    const auto [known, fresh] = motion.try_emplace(look.part.clip);
                    std::string why;  // a clip without motion data is looked at as it is
                    if (fresh) known->second = Stabilizer::load(look.part.clip, *look.camera, why);
                    still.part.stabilizer = known->second;
                }
                QByteArray bytes;
                if (QImage picture = painter.draw(still, error); !picture.isNull()) {
                    picture = picture.convertToFormat(QImage::Format_RGB888);
                    if (look.whole) markDirections(picture);
                    QBuffer buffer(&bytes);
                    buffer.open(QIODevice::WriteOnly);
                    QImageWriter writer(&buffer, "jpeg");
                    writer.setQuality(80);
                    if (!writer.write(picture)) bytes.clear();
                }
                pictures.push_back(std::move(bytes));
                QMetaObject::invokeMethod(this, [this, round, progress, done = double(i + 1) / double(looks.size())] { if (round == m_round && progress) progress(done); }, Qt::QueuedConnection);
            }
        }
        if (*cancel) return;
        const bool any = std::any_of(pictures.begin(), pictures.end(), [](const QByteArray& p) { return !p.isEmpty(); });
        QMetaObject::invokeMethod(this, [this, round, ready, pictures = std::move(pictures), why = any || looks.empty() ? QString() : QString::fromStdString(error)] {
            if (round != m_round) return;
            m_busy = false;
            ready(pictures, why);
        }, Qt::QueuedConnection);
    });
}

}  // namespace e360
