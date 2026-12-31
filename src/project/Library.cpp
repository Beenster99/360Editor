#include "project/Library.h"

#include "media/PhotoFile.h"
#include "render/SphereWindow.h"

#include <QBuffer>
#include <QFileInfo>
#include <QPainter>
#include <QTransform>

namespace e360 {
namespace {

constexpr int kWide = 192, kHigh = 108;

std::filesystem::path toPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

QString drawPicture(ClipReader* reader);

ClipFacts look(const QString& clip) {
    ClipFacts f;
    f.known = true;
    ReaderOptions options;
    options.hardware = false;  // the graphics card has better things to do
    std::string error;
    const auto reader = ClipReader::open(toPath(clip), options, error);
    if (!reader) {
        f.error = QString::fromStdString(error);
        return f;
    }
    const ClipInfo& c = reader->info();
    f.duration = c.duration;
    f.fps = c.fps;
    f.width = c.width;
    f.height = c.height;
    f.pixels = int64_t(c.width) * c.height * (c.sphere && !c.sphere->sideBySide ? 2 : 1);
    f.is360 = c.projection != Projection::Flat;
    f.hasAudio = c.hasAudio;
    if (c.sphere) f.camera = c.sphere->camera;
    f.filmed = c.filmed;
    f.stamp = c.stamp;
    // Opening a photo reads all of it, which is too slow to do twice.
    if (c.photo && c.path != kEmptyClip) f.picture = drawPicture(reader.get());
    return f;
}

QString drawPicture(const QString& clip) {
    ReaderOptions options;
    options.hardware = false;
    std::string unused;
    // The preview file shows the same and is far quicker to decode.
    std::unique_ptr<ClipReader> reader;
    if (const auto proxy = findProxy(toPath(clip))) reader = ClipReader::open(*proxy, options, unused);
    if (!reader) reader = ClipReader::open(toPath(clip), options, unused);
    return drawPicture(reader.get());
}

QString drawPicture(ClipReader* reader) {
    if (!reader || !reader->seek(reader->info().duration * 0.1, false)) return {};
    const auto frames = reader->next();
    std::vector<uint8_t> rgb;
    if (!frames || !drawSmall(reader->info(), *frames, kNoRotation, 100, kWide, rgb)) return {};
    const ClipInfo& info = reader->info();
    QImage image(rgb.data(), kWide, kWide, kWide * 3, QImage::Format_RGB888);
    if (info.projection != Projection::Flat) {
        image = image.copy(0, (kWide - kHigh) / 2, kWide, kHigh);
    } else {
        // Out of the square and into its own shape, the right way up, with black beside it where it doesn't fill.
        QSizeF shape(info.width * info.pixelAspect, info.height);
        if (info.rotation % 180) shape.transpose();
        const QImage upright = image.transformed(QTransform().rotate(info.rotation));
        const QSize inside = shape.scaled(kWide, kHigh, Qt::KeepAspectRatio).toSize();
        QImage out(kWide, kHigh, QImage::Format_RGB888);
        out.fill(Qt::black);
        QPainter(&out).drawImage((kWide - inside.width()) / 2, (kHigh - inside.height()) / 2,
                                 upright.scaled(inside, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        image = out;
    }
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return {};
    return "data:image/png;base64," + QString::fromLatin1(png.toBase64());
}

}  // namespace

Library::Library(QObject* parent) : QObject(parent) { m_pool.setMaxThreadCount(1); }

Library::~Library() {
    m_pool.clear();
    m_pool.waitForDone();
}

const ClipFacts& Library::facts(const QString& clip) const {
    static const ClipFacts none, empty = look(QString::fromStdU16String(kEmptyClip.u16string()));
    if (clip == QString::fromStdU16String(kEmptyClip.u16string())) return empty;
    const auto it = m_facts.find(clip);
    return it == m_facts.end() ? none : it->second;
}

void Library::keep(const QStringList& clips) {
    std::erase_if(m_facts, [&](const auto& f) { return !clips.contains(f.first); });
    for (const QString& c : clips)
        if (m_facts.try_emplace(c).second) read(c);
}

void Library::read(const QString& clip) {
    // Lengths come first, because the timeline needs them. Pictures can wait.
    m_pool.start([this, clip] {
        const ClipFacts found = look(clip);
        QMetaObject::invokeMethod(this, [this, clip, found] {
            const auto it = m_facts.find(clip);
            if (it == m_facts.end() || it->second.known) return;
            it->second = found;
            emit changed();
            if (!found.error.isEmpty() || !found.picture.isEmpty()) return;
            m_pool.start([this, clip] {
                const QString picture = drawPicture(clip);
                QMetaObject::invokeMethod(this, [this, clip, picture] {
                    const auto kept = m_facts.find(clip);
                    if (kept == m_facts.end()) return;
                    kept->second.picture = picture;
                    emit changed();
                }, Qt::QueuedConnection);
            });
        }, Qt::QueuedConnection);
    }, 1);
}

}  // namespace e360
