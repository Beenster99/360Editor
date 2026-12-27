#include "export/PhotoJob.h"

#include "export/FrameRenderer.h"
#include "media/PhotoFile.h"
#include "render/Layer.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImageWriter>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <optional>
#include <thread>

namespace e360 {
namespace {

constexpr int kMostDrawn = 8192;  // pixels a side. Read-back needs twice that, which is all a graphics card allows.

QString tr(const char* text) { return QCoreApplication::translate("PhotoJob", text); }
QString toQString(const std::filesystem::path& p) { return QString::fromStdU16String(p.u16string()); }

// Calls row(y) for every y, on all processors.
template <class F> void eachRow(int rows, F&& row) {
    const int workers = std::clamp(int(std::thread::hardware_concurrency()), 1, 32);
    std::vector<std::thread> threads;
    for (int w = 0; w < workers; ++w)
        threads.emplace_back([&, w] { for (int y = int(int64_t(rows) * w / workers), end = int(int64_t(rows) * (w + 1) / workers); y < end; ++y) row(y); });
    for (auto& t : threads) t.join();
}

uchar byteOf(float v) { return uchar(std::clamp(v * 255 + 0.5f, 0.0f, 255.0f)); }

// From what FrameRenderer makes in P210, drawn `fine` times as large in each direction, which smooths edges and gives
// every pixel a colour of its own.
QImage fromP210(const QByteArray& pixels, QSize drawn, int fine) {
    QImage out(drawn / fine, QImage::Format_RGB888);
    if (out.isNull()) return out;
    const auto* data = reinterpret_cast<const uint8_t*>(pixels.constData());
    const size_t stride = size_t(drawn.width()) * 2;
    const auto value = [](const uint8_t* row, int x) { return float((row[x * 2] | row[x * 2 + 1] << 8) >> 6); };
    uchar* const first = out.bits();
    const auto step = out.bytesPerLine();
    const int lastPair = drawn.width() / 2 - 1;
    eachRow(out.height(), [&](int y) {
        uchar* to = first + y * step;
        const uint8_t *luma[2], *chroma[2];
        for (int i = 0; i < 2; ++i) {
            const size_t row = size_t(y * fine + std::min(i, fine - 1));
            luma[i] = data + row * stride;
            chroma[i] = data + (size_t(drawn.height()) + row) * stride;
        }
        for (int x = 0; x < out.width(); ++x) {
            const int left = x * fine, right = left + fine - 1;
            const float l = (value(luma[0], left) + value(luma[0], right) + value(luma[1], left) + value(luma[1], right)) / 4;
            // Colour samples sit on every other column.
            const float at = float(left + right) / 4;
            const int pair = int(at), next = std::min(pair + 1, lastPair);
            const float part = at - float(pair);
            const auto color = [&](int c) {
                return std::lerp(value(chroma[0], pair * 2 + c) + value(chroma[1], pair * 2 + c), value(chroma[0], next * 2 + c) + value(chroma[1], next * 2 + c), part) / 2;
            };
            const float yy = (l - 64) / 876, cb = (color(0) - 512) / 896, cr = (color(1) - 512) / 896;
            *to++ = byteOf(yy + 1.5748f * cr);
            *to++ = byteOf(yy - 0.18732f * cb - 0.46812f * cr);
            *to++ = byteOf(yy + 1.8556f * cb);
        }
    });
    return out;
}

// The whole photo as it is in the file, through its look.
QImage recoloured(const Picture& p, const Cube* look) {
    QImage out(p.width(), p.height(), QImage::Format_RGB888);
    if (out.isNull()) return out;
    uchar* const first = out.bits();
    const auto step = out.bytesPerLine();
    const int w = (p.width() + 1) / 2, h = (p.height() + 1) / 2;
    eachRow(out.height(), [&](int y) {
        uchar* to = first + y * step;
        const uint8_t* luma = p.plane(0) + ptrdiff_t(y) * p.stride(0);
        // Colour samples sit in the middle of four pixels.
        const int row = y / 2, other = std::clamp(row + (y % 2 ? 1 : -1), 0, h - 1);
        const uint8_t *near = p.plane(1) + ptrdiff_t(row) * p.stride(1), *far = p.plane(1) + ptrdiff_t(other) * p.stride(1);
        for (int x = 0; x < out.width(); ++x) {
            const int a = x / 2, b = std::clamp(a + (x % 2 ? 1 : -1), 0, w - 1);
            const auto color = [&](int c) { return float(9 * near[a * 2 + c] + 3 * near[b * 2 + c] + 3 * far[a * 2 + c] + far[b * 2 + c]) / 16 / 255 - 128 / 255.0f; };
            const float yy = luma[x] / 255.0f, cb = color(0), cr = color(1);
            Rgb rgb{yy + 1.402f * cr, yy - 0.344136f * cb - 0.714136f * cr, yy + 1.772f * cb};
            if (look) {
                for (float& v : rgb) v = std::clamp(v, 0.0f, 1.0f);
                rgb = look->at(rgb);
            }
            for (float v : rgb) *to++ = byteOf(v);
        }
    });
    return out;
}

struct Worker {
    const PhotoSettings& s;
    QOffscreenSurface* surface;
    std::unique_ptr<FrameRenderer> renderer;
    QSize rendererSize;

    QImage view(const PhotoPart& photo, const Photo& loaded, QString& error) {
        auto clip = std::make_shared<ClipInfo>();
        clip->path = photo.file;
        clip->photo = true;
        clip->projection = loaded.is360 ? Projection::Equirect : Projection::Flat;
        clip->width = loaded.width;
        clip->height = loaded.height;
        clip->rotation = loaded.rotation;
        QSizeF shape(s.aspect, 1);
        double shorter = s.lines;
        if (!loaded.is360) {
            shape = QSizeF(loaded.width, loaded.height);
            if (loaded.rotation % 180) shape.transpose();
            shorter = std::min(shorter, std::min(shape.width(), shape.height()));
        }
        shape *= shorter / std::min(shape.width(), shape.height());
        if (const double longer = std::max(shape.width(), shape.height()); longer > kMostDrawn) shape *= kMostDrawn / longer;
        const auto even = [](double v) { return std::max(2, int(std::lround(v / 2)) * 2); };
        const QSize size(even(shape.width()), even(shape.height()));
        const int fine = std::max(size.width(), size.height()) * 2 <= kMostDrawn ? 2 : 1;
        std::string why;
        if (!renderer || rendererSize != size * fine) {
            renderer.reset();  // makes room first
            renderer = FrameRenderer::create(size.width() * fine, size.height() * fine, PixelLayout::P210, surface, why);
            rendererSize = size * fine;
        }
        QByteArray pixels;
        const Layer layer{std::move(clip), {0, {loaded.picture, nullptr}}, photo.pose, kNoRotation, {}, photo.look, photo.effects, {}, photo.shadow};
        if (!renderer || !renderer->draw(layer, nullptr, Mix{}, {}, pixels, why)) {
            renderer.reset();
            error = QString::fromStdString(why);
            return {};
        }
        return fromP210(pixels, size * fine, fine);
    }

    // The finished file, or nothing with `error` set.
    QByteArray make(const PhotoPart& photo, QString& error) {
        std::string why;
        const auto loaded = loadPhoto(photo.file, why);
        if (!loaded) {
            error = QString::fromStdString(why);
            return {};
        }
        if (s.sphere && !photo.look && !s.png && loaded->codec == "mjpeg") {
            // Nothing to change, so nothing should be lost by packing it again.
            if (QFile original(toQString(photo.file)); original.open(QIODevice::ReadOnly)) return original.readAll();
        }
        const QImage image = s.sphere ? recoloured(*loaded->picture, photo.look.get()) : view(photo, *loaded, error);
        if (image.isNull()) {
            if (error.isEmpty()) error = tr("There is not enough memory for this photo.");
            return {};
        }
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        QImageWriter writer(&buffer, s.png ? "png" : "jpg");
        if (!s.png) writer.setQuality(s.quality);
        if (!writer.write(image)) {
            error = writer.errorString();
            return {};
        }
        if (s.png) return bytes;
        const auto done = withInfo({bytes.begin(), bytes.end()}, takenInfo(photo.file), image.width(), image.height(), s.sphere);
        return QByteArray(reinterpret_cast<const char*>(done.data()), qsizetype(done.size()));
    }

    std::filesystem::path freeName(const std::filesystem::path& photo) const {
        const std::u16string end = s.png ? u".png" : u".jpg", kind = s.sphere ? u" 360" : u" reframed", base = photo.stem().u16string() + kind;
        std::error_code ec;
        auto name = s.folder / (base + end);
        for (int i = 2; std::filesystem::exists(name, ec); ++i) name = s.folder / (base + u" " + QString::number(i).toStdU16String() + end);
        return name;
    }
};

}  // namespace

PhotoResult runPhotos(const PhotoSettings& s, QOffscreenSurface* surface, const std::atomic<bool>& cancel, const PhotoProgress& progress) {
    PhotoResult result;
    std::error_code ec;
    std::filesystem::create_directories(s.folder, ec);
    Worker worker{s, surface, nullptr, {}};
    const int total = int(s.photos.size());
    progress(0, total);
    for (int i = 0; i < total; ++i) {
        if (cancel) {
            result.cancelled = true;
            return result;
        }
        const PhotoPart& photo = s.photos[size_t(i)];
        QString error;
        if (const QByteArray bytes = worker.make(photo, error); !bytes.isEmpty()) {
            const auto name = worker.freeName(photo.file);
            QSaveFile out(toQString(name));  // so that a file with this name is always complete
            if (out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) {
                if (++result.written == 1) result.first = name;
            } else {
                error = out.errorString();
            }
        }
        if (!error.isEmpty()) result.problems << toQString(photo.file.filename()) + ": " + error;
        progress(i + 1, total);
    }
    return result;
}

}  // namespace e360
