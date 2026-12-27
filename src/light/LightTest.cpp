#include "light/LightTest.h"

#include "light/LightCopy.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>

namespace e360 {
namespace {

QString measure(const std::filesystem::path& file, const std::filesystem::path& lightOf) {
    QElapsedTimer t;
    t.start();
    ReaderOptions options;
    options.keepOnCard = true;
    options.lightOf = lightOf;
    std::string error;
    const auto reader = ClipReader::open(file, options, error);
    if (!reader) return QString::fromStdString(error) + "\n";
    const qint64 opened = t.elapsed();
    int frames = 0;
    bool onCard = false;
    for (t.start(); t.elapsed() < 4000; ++frames) {
        const auto f = reader->next();
        if (!f) break;
        onCard = f->picture[0]->gpu() != nullptr;
    }
    const double rate = frames / std::max(1e-3, double(t.nsecsElapsed()) / 1e9);
    // What dragging the playhead asks for, and what letting go of it does.
    double wait[2] = {};
    constexpr int kSeeks = 12;
    for (int exact = 0; exact < 2; ++exact)
        for (int i = 0; i < kSeeks; ++i) {
            t.start();
            reader->seek(reader->info().duration * ((i * 7) % kSeeks + 0.5) / kSeeks, exact);
            reader->next();
            wait[exact] += double(t.nsecsElapsed()) / 1e6 / kSeeks;
        }
    return QString("%1 x %2 %3, opens in %4 ms, %5 frames a second (clip needs %6), pictures %7, dragging %8 ms, exact place %9 ms\n")
        .arg(reader->info().width).arg(reader->info().height).arg(QString::fromStdString(reader->info().videoCodec)).arg(opened)
        .arg(rate, 0, 'f', 1).arg(reader->info().fps, 0, 'f', 2).arg(onCard ? "on the graphics card" : "in memory")
        .arg(wait[0], 0, 'f', 0).arg(wait[1], 0, 'f', 0);
}

}  // namespace

int runLightTest(const QString& name, const QString& reportPath) {
    const std::filesystem::path clip(name.toStdU16String());
    const QTemporaryDir folder;
    const std::filesystem::path copy(folder.filePath("copy.mov").toStdU16String());
    QOffscreenSurface surface;
    surface.create();
    WorkGate gate;
    QElapsedTimer t;
    t.start();
    LightCopyResult r;
    const std::unique_ptr<QThread> making(QThread::create([&] { r = makeLightCopy(clip, copy, &surface, gate, [](double) {}); }));
    making->start();
    making->wait();
    const double took = double(t.elapsed()) / 1000;
    QString text = "360Editor " + QCoreApplication::applicationVersion() + " light copy test\n";
    if (r.ok) {
        const auto size = double(QFileInfo(folder.filePath("copy.mov")).size()) / 1e6;
        text += QString("Made in %1 s, %2 frames a second, by %3. %4 pictures stayed on the graphics card. %5 MB, the clip is %6 MB.\n")
                    .arg(took, 0, 'f', 1).arg(double(r.frames) / std::max(took, 1e-3), 0, 'f', 1).arg(QString::fromStdString(r.encoder)).arg(r.direct)
                    .arg(size, 0, 'f', 0).arg(double(QFileInfo(name).size()) / 1e6, 0, 'f', 0);
        text += "Light copy: " + measure(copy, clip);
        text += "Original:   " + measure(clip, {});
    } else {
        text += "Failed: " + QString::fromStdString(r.error) + "\n";
    }
    QFile out(reportPath);
    if (!out.open(QIODevice::WriteOnly) || out.write(text.toUtf8()) < 0) return 1;
    return r.ok ? 0 : 1;
}

}  // namespace e360
